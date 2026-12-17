/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_bay.cpp Lay-bys: a drive-through bus or truck stop whose road widens into the pavement, where a loading vehicle stands clear of its lane, and its drawing. */

#include "stdafx.h"
#include "road_bay.h"
#include "road_light.h"
#include "network/network.h"
#include "company_func.h"
#include "core/checksum_func.hpp"
#include "date_func.h"
#include "gfx_func.h"
#include "landscape.h"
#include "infrastructure_func.h"
#include "newgrf_roadstop.h"
#include "newgrf_roadtype.h"
#include "road.h"
#include "road_func.h"
#include "road_map.h"
#include "roadveh.h"
#include "sprite.h"
#include "station_map.h"
#include "tile_cmd.h"
#include "viewport_func.h"
#include "zoom_func.h"

#include "table/sprites.h"

#include "safeguards.h"

LayByStats _layby_stats;

/* Lay-by geometry in world units, measured with peeps_bays (DESIGN.md Roads and town streets, Bus bays). tools/roadset/bay_mockup.py draws the same. */
static constexpr int LEAD_UNITS = 6;          ///< Along a straight road beside a stop, how far its taper reaches, and the shift with it.
static constexpr int SQUARE_RAMP_UNITS = 4;   ///< Along a stop tile whose bay ends square, how far the shift eases in.
static constexpr int LANE_MIDDLE = 7;         ///< Across a road, the place between the two lanes' vehicles.
static constexpr int LANE_OFFSET = 2;         ///< Across a road, how far each lane's vehicles run from LANE_MIDDLE.
static constexpr int SHIFT_LOW = 3;           ///< How far a vehicle is drawn moved toward the north kerb (low x or y).
static constexpr int SHIFT_HIGH = 3;          ///< How far a vehicle is drawn moved toward the south kerb (high x or y).
static constexpr int FULL = 16;               ///< A full shift, the scale of the easing fractions.
static constexpr int FURNITURE_DEPTH = 2;     ///< Across a stop tile, how deep the furniture's sort box reaches in from each edge.
/** How far ahead of where a road vehicle part is its front reaches, as this mod's vehicle sets draw it. */
static constexpr int PART_FRONT = 4;
/** Behind a vehicle in a lay-by, how close one coming along its lane must be to stop it pulling out. */
static constexpr int GAP_UNITS = 16;
/** How far the rear of a vehicle in a lay-by may stick out past its entry into the taper there, so 1 tile holds 2 buses. */
static constexpr int TAPER_SLACK = 2;

/** The road_lights.grf lay-by sprites of one axis, as tools/roadset/light_sprites.py orders them. */
enum LayBySprite : uint8_t {
	LBS_STOP_LOW = 0,    ///< A stop tile's widening on its north side.
	LBS_STOP_HIGH = 1,   ///< ... on its south side.
	LBS_LEAD = 2,        ///< Plus 2 for a stop at the road's south end, plus 1 for the south side: a road's taper beside a stop.
	LBS_BACK = 6,        ///< The stop's furniture on the north side, behind the road.
	LBS_FRONT = 7,       ///< ... on the south side, in front of it.
	LBS_PER_AXIS = 8,
};

/** The lay-by sprite @p offset of @p axis in the look of stop type @p type. */
static SpriteID LayByAxisSprite(RoadStopType type, Axis axis, uint offset)
{
	const SpriteID base = type == RoadStopType::Bus ? SPR_BUS_BAYS : SPR_TRUCK_BAYS;
	return base + to_underlying(axis) * LBS_PER_AXIS + offset;
}

/** The step from a tile to the next one along @p axis, toward its high x or y. */
static TileIndexDiff AlongStep(Axis axis)
{
	return axis == Axis::X ? TileDiffXY(1, 0) : TileDiffXY(0, 1);
}

/** Whether a tile is a lay-by: a drive-through bus or truck stop with default graphics on a road, not a tramway alone, and no yard. */
bool IsLayByTile(TileIndex tile)
{
	if (!IsStationRoadStopTile(tile) || !IsDriveThroughStopTile(tile) || IsRoadYardTile(tile)) return false;
	return GetRoadTypeRoad(tile) != INVALID_ROADTYPE && GetRoadStopSpec(tile) == nullptr;
}

/** Whether @p next is a lay-by stop on @p axis whose kerbs meet those of @p tile, a lead road or another lay-by stop. */
static bool BayMeets(TileIndex tile, TileIndex next, Axis axis)
{
	return IsValidTile(next) && IsLayByTile(next) && GetDriveThroughStopAxis(next) == axis && GetTileMaxZ(next) == GetTileMaxZ(tile);
}

/** Whether lay-by stop @p next continues the lay-by of @p tile: its kerbs meet, and it is the same station's stop of the same type. */
static bool SameLayByNext(TileIndex tile, TileIndex next, Axis axis)
{
	return BayMeets(tile, next, axis) && GetStationIndex(next) == GetStationIndex(tile) && GetRoadStopType(next) == GetRoadStopType(tile);
}

/** Whether @p next is a straight paved road along @p axis that carries the taper of the lay-by stop @p tile. */
static bool LeadMeets(TileIndex tile, TileIndex next, Axis axis)
{
	return IsValidTile(next) && LayByLeadAxis(next) == axis && GetTileMaxZ(next) == GetTileMaxZ(tile);
}

/** Whether the lay-by stop tiles @p tile and @p other lie in one lay-by: one stop's tiles of one type in a row, kerbs meeting. */
static bool InSameLayBy(TileIndex tile, TileIndex other, Axis axis)
{
	if (tile == other) return true;
	if (other == INVALID_TILE) return false;
	const TileIndexDiff step = AlongStep(axis);
	for (TileIndexDiff dir : {-step, step}) {
		for (TileIndex t = tile; SameLayByNext(t, t + dir, axis);) {
			t += dir;
			if (t == other) return true;
		}
	}
	return false;
}

/** The number of tiles of the lay-by holding @p tile behind it along @p dir, and in all. */
static std::pair<int, int> LayByTiles(TileIndex tile, DiagDirection dir)
{
	const Axis axis = DiagDirToAxis(dir);
	const TileIndexDiff ahead = TileOffsByDiagDir(dir);
	int behind = 0;
	for (TileIndex t = tile; SameLayByNext(t, t - ahead, axis); t -= ahead) behind++;
	int after = 0;
	for (TileIndex t = tile; SameLayByNext(t, t + ahead, axis); t += ahead) after++;
	return {behind, behind + 1 + after};
}

/** How far a vehicle's rear may lie before the entry of the lay-by holding @p tile, @p behind tiles back along @p dir: into the taper there, if any. */
static int EntrySlack(TileIndex tile, DiagDirection dir, int behind)
{
	const TileIndexDiff ahead = TileOffsByDiagDir(dir);
	const TileIndex first = tile - behind * ahead;
	return LeadMeets(first, first - ahead, DiagDirToAxis(dir)) ? TAPER_SLACK : 0;
}

/** Where a point lies along a vehicle's way heading @p dir, growing the way it drives. */
static int Along(DiagDirection dir, int x, int y)
{
	switch (dir) {
		case DiagDirection::NE: return -x;
		case DiagDirection::SE: return y;
		case DiagDirection::SW: return x;
		case DiagDirection::NW: return -y;
		default: NOT_REACHED();
	}
}

/** Where a point lies across a vehicle's way heading @p dir, which is the same for every vehicle in one lane. */
static int Across(DiagDirection dir, int x, int y)
{
	return DiagDirToAxis(dir) == Axis::X ? y : x;
}

/**
 * Whether all of a vehicle standing on a lay-by stop tile lies within that lay-by, its rear at most TAPER_SLACK into a taper. Its parts trail
 * it along the lay-by's straight road by their lengths, so its rear is its total length behind its front.
 */
static bool FitsInLayBy(const RoadVehicle *front)
{
	if (!IsDiagonalDirection(front->direction)) return false;
	const DiagDirection dir = DirToDiagDir(front->direction);
	if (GetDriveThroughStopAxis(front->tile) != DiagDirToAxis(dir)) return false;
	for (const RoadVehicle *u = front; u != nullptr; u = u->Next()) {
		if (u->direction != front->direction) return false;
	}
	const auto [behind, tiles] = LayByTiles(front->tile, dir);
	/* Where the front lies past the tile's entry, as its frame counts along a straight road. */
	const int on_tile = TILE_UNIT_MASK & (Along(dir, front->x_pos, front->y_pos) + (dir == DiagDirection::NE || dir == DiagDirection::NW ? TILE_UNIT_MASK : 0));
	const int front_at = behind * static_cast<int>(TILE_SIZE) + on_tile + PART_FRONT;
	return front_at - front->gcache.cached_total_length >= -EntrySlack(front->tile, dir, behind) && front_at <= tiles * static_cast<int>(TILE_SIZE) - 1;
}

/** Whether a vehicle like @p front loads at the lay-by stop @p tile: a bus at a bus stop, a truck at a truck stop. */
static bool StopTakesVehicle(TileIndex tile, const RoadVehicle *front)
{
	return GetRoadStopType(tile) == (front->IsBus() ? RoadStopType::Bus : RoadStopType::Truck);
}

/** Whether a road vehicle stops at the lay-by stop @p tile: its order stops it there, it may use the stop and the stop takes its kind. */
bool CallsAtLayBy(const RoadVehicle *front, TileIndex tile)
{
	if (!StopTakesVehicle(tile, front)) return false;
	return front->current_order.ShouldStopAtStation(front, GetStationIndex(tile), false) && IsInfraTileUsageAllowed(VehicleType::Road, front->owner, tile);
}

/** Whether the searching vehicle stops at a lay-by of @p station at @p tile for vehicles of its kind. The order's answer is kept for one station. */
bool LayByCaller::CallsAt(StationID station, TileIndex tile, bool bus)
{
	if (bus != this->front->IsBus()) return false;
	if (station != this->checked) {
		this->checked = station;
		this->calls = this->front->current_order.ShouldStopAtStation(this->front, station, false);
	}
	return this->calls && IsInfraTileUsageAllowed(VehicleType::Road, this->front->owner, tile);
}

/** Whether the searching vehicle drives past @p other, the front of a vehicle standing in a lay-by, since it does not stop there. */
bool LayByCaller::Passes(const RoadVehicle *other)
{
	if (this->CallsAt(other->layby_station, other->tile, GetRoadStopType(other->tile) == RoadStopType::Bus)) return false;
	/* A search runs each tick of a pass, so a pass counts once, unless a while went by since. */
	const uint64_t now = _scaled_tick_counter;
	auto [it, added] = _layby_stats.last_passed.try_emplace(this->front->index, other->index, now);
	if (added || it->second.first != other->index || now > it->second.second + TILE_SIZE) _layby_stats.passes++;
	it->second = {other->index, now};
	return true;
}

/**
 * Notes whether a vehicle that stops to load on a drive-through stop stands in its lay-by. Only a vehicle that fits
 * wholly inside does, else it loads in the lane and holds up the traffic behind it.
 * @param front The vehicle.
 * @param queued Whether it stopped behind another vehicle rather than at the stop's end.
 */
void EnterLayBy(RoadVehicle *front, bool queued)
{
	front->layby_wait = 0;
	front->layby_station = StationID::Invalid();
	if (!IsLayByTile(front->tile) || RoadTypeIsTram(front->roadtype)) return;
	const bool fits = FitsInLayBy(front);
	UpdateStateChecksum((static_cast<uint64_t>(front->index.base()) << 32) | 0x4C00 | (fits ? 1 : 0));
	if (!fits) {
		_layby_stats.in_lane++;
		return;
	}
	front->layby_station = GetStationIndex(front->tile);
	_layby_stats.entered++;
	if (queued) _layby_stats.queued++;
}

/**
 * Whether anything in the lane beside a vehicle in a lay-by, or coming along it close behind, keeps it from pulling
 * out. Another vehicle in a lay-by is off the lane, and one standing behind waits for it once it is out.
 */
static bool LayByGapClear(const RoadVehicle *front)
{
	const DiagDirection dir = DirToDiagDir(front->direction);
	const int across = Across(dir, front->x_pos, front->y_pos);
	const int front_at = Along(dir, front->x_pos, front->y_pos) + PART_FRONT;
	const int rear_at = front_at - front->gcache.cached_total_length;
	const RoadTypeCollisionMode collision_mode = GetRoadTypeInfo(front->roadtype)->collision_mode;
	const uint reach = GAP_UNITS + front->gcache.cached_total_length + TILE_SIZE;
	for (const RoadVehicle *u : VehiclesNearTileXY<VehicleType::Road>(front->x_pos, front->y_pos, reach)) {
		if (u->IsInDepot() || u->First() == front || u->direction != front->direction) continue;
		if (Across(dir, u->x_pos, u->y_pos) != across || abs(u->z_pos - front->z_pos) >= 6) continue;
		if (!_collision_mode_roadtypes[collision_mode].Test(u->roadtype)) continue;
		const RoadVehicle *other = u->First();
		if (other->layby_station != StationID::Invalid()) continue;
		const int u_front = Along(dir, u->x_pos, u->y_pos) + PART_FRONT;
		const int u_rear = u_front - u->gcache.cached_veh_length;
		if (u_front > rear_at && u_rear < front_at) return false;
		if (u_front <= rear_at && rear_at - u_front < GAP_UNITS && other->cur_speed > 0) return false;
	}
	return true;
}

/**
 * Pulls a vehicle that is done in its lay-by out into its lane, once its lane has a gap or once it has waited
 * LAYBY_GIVE_WAY_TICKS, when traffic behind gives way to it.
 * @return Whether it is out and may drive on.
 */
bool PullOutOfLayBy(RoadVehicle *front)
{
	const bool gave_way = front->layby_wait >= LAYBY_GIVE_WAY_TICKS;
	if (!gave_way && !LayByGapClear(front)) {
		front->layby_wait++;
		return false;
	}
	UpdateStateChecksum((static_cast<uint64_t>(front->index.base()) << 32) | 0x4D00 | front->layby_wait);
	_layby_stats.merges++;
	_layby_stats.merge_ticks += front->layby_wait;
	_layby_stats.merge_longest = std::max<uint32_t>(_layby_stats.merge_longest, front->layby_wait);
	if (gave_way) _layby_stats.gave_way++;
	front->layby_station = StationID::Invalid();
	front->layby_wait = 0;
	/* One that stood behind another pulls straight into the lane, so it is drawn there, not through the one ahead. */
	bool at_end = false;
	const std::optional<Trackdir> td = PartTrackdir(front);
	if (IsLayByTile(front->tile) && td.has_value() && front->frame == DriveThroughStopFrame(front, front->tile, *td)) {
		const auto [behind, tiles] = LayByTiles(front->tile, DirToDiagDir(front->direction));
		at_end = behind + 1 == tiles;
	}
	if (!at_end) front->bay_tile = INVALID_TILE;
	return true;
}

/**
 * Moves a road vehicle part's sort box into the lay-by with its sprite, so a vehicle passing in the lane sorts in front of
 * it or behind it. The box keeps clear of the furniture's box, since overlapping boxes sort by their middles.
 */
void ShiftLayByBounds(SpriteBounds &bounds, LayByShift shift, int x_pos, int y_pos)
{
	auto move = [](int8_t &origin, uint8_t &extent, int8_t &offset, int shift, int pos) {
		if (shift == 0) return;
		const int from = (pos & TILE_UNIT_MASK) + origin;
		const int low = std::max(from + shift, FURNITURE_DEPTH);
		const int high = std::max(std::min(from + extent - 1 + shift, (int)TILE_SIZE - 1 - FURNITURE_DEPTH), low);
		origin += low - from;
		offset += shift - (low - from);
		extent = high - low + 1;
	};
	move(bounds.origin.x, bounds.extent.x, bounds.offset.x, shift.x, x_pos);
	move(bounds.origin.y, bounds.extent.y, bounds.offset.y, shift.y, y_pos);
}

/** The lay-by furniture sprite @p offset past @p base, drawn in its owner's company colour. */
static constexpr PalSpriteID Furniture(SpriteID base, uint offset)
{
	return {(base + offset) | (1U << PALETTE_MODIFIER_COLOUR), PAL_NONE};
}

/** The layout of a lay-by stop of @p type on @p axis: OpenTTD's paved road with road_lights.grf's furniture on the pavement the widening leaves. */
static const DrawTileSprites *LayByLayout(RoadStopType type, Axis axis)
{
	static const DrawTileSeqStruct seq[2][2][2] = {
		{
			{{0, 0, 0, 16, FURNITURE_DEPTH, 16, Furniture(SPR_BUS_BAYS, LBS_BACK)}, {0, TILE_SIZE - FURNITURE_DEPTH, 0, 16, FURNITURE_DEPTH, 16, Furniture(SPR_BUS_BAYS, LBS_FRONT)}},
			{{0, 0, 0, FURNITURE_DEPTH, 16, 16, Furniture(SPR_BUS_BAYS, LBS_PER_AXIS + LBS_BACK)}, {TILE_SIZE - FURNITURE_DEPTH, 0, 0, FURNITURE_DEPTH, 16, 16, Furniture(SPR_BUS_BAYS, LBS_PER_AXIS + LBS_FRONT)}},
		},
		{
			{{0, 0, 0, 16, FURNITURE_DEPTH, 16, Furniture(SPR_TRUCK_BAYS, LBS_BACK)}, {0, TILE_SIZE - FURNITURE_DEPTH, 0, 16, FURNITURE_DEPTH, 16, Furniture(SPR_TRUCK_BAYS, LBS_FRONT)}},
			{{0, 0, 0, FURNITURE_DEPTH, 16, 16, Furniture(SPR_TRUCK_BAYS, LBS_PER_AXIS + LBS_BACK)}, {TILE_SIZE - FURNITURE_DEPTH, 0, 0, FURNITURE_DEPTH, 16, 16, Furniture(SPR_TRUCK_BAYS, LBS_PER_AXIS + LBS_FRONT)}},
		},
	};
	static const DrawTileSpriteSpan layouts[2][2] = {
		{{{SPR_ROAD_PAVED_STRAIGHT_X, PAL_NONE}, seq[0][0]}, {{SPR_ROAD_PAVED_STRAIGHT_Y, PAL_NONE}, seq[0][1]}},
		{{{SPR_ROAD_PAVED_STRAIGHT_X, PAL_NONE}, seq[1][0]}, {{SPR_ROAD_PAVED_STRAIGHT_Y, PAL_NONE}, seq[1][1]}},
	};
	return &layouts[type == RoadStopType::Bus ? 0 : 1][to_underlying(axis)];
}

/** The layout a lay-by stop tile is drawn with. */
const DrawTileSprites *LayByLayout(TileIndex tile)
{
	return LayByLayout(GetRoadStopType(tile), GetDriveThroughStopAxis(tile));
}

/** Draws a paved straight road along @p axis at @p x, @p y in a window, on road type @p rti, as the map draws a lay-by or yard stop's road. */
void DrawPavedRoadPicture(int x, int y, const RoadTypeInfo *rti, Axis axis)
{
	DrawSprite(axis == Axis::X ? SPR_ROAD_PAVED_STRAIGHT_X : SPR_ROAD_PAVED_STRAIGHT_Y, PAL_NONE, x, y);
	if (!rti->UsesOverlay()) return;
	const uint road_offset = axis == Axis::X ? 1 : 0;
	const SpriteID ground = GetCustomRoadSprite(rti, INVALID_TILE, RoadSpriteType::Ground);
	DrawSprite(ground + road_offset, PAL_NONE, x, y);
	const SpriteID overlay = GetCustomRoadSprite(rti, INVALID_TILE, RoadSpriteType::Overlay);
	if (overlay != 0) DrawSprite(overlay + road_offset, PAL_NONE, x, y);
}

/**
 * Draws a lone 1-tile lay-by on a straight road for the stop window, with the road either side and its tapers. The
 * button clips the road tiles either side to their corners, and the furniture takes the local company's colour.
 * @param x Where the stop tile's top corner goes.
 * @param y Where the stop tile's top corner goes.
 * @param type The stop's type, bus or truck.
 * @param rt The road type the stop is built on.
 * @param axis The axis of the road through the stop.
 */
void DrawLayByPicture(int x, int y, RoadStopType type, RoadType rt, Axis axis)
{
	const RoadTypeInfo *rti = GetRoadTypeInfo(rt);
	const Point step = RemapCoords(axis == Axis::X ? TILE_SIZE : 0, axis == Axis::Y ? TILE_SIZE : 0, 0);
	const int step_x = UnScaleGUI(step.x);
	const int step_y = UnScaleGUI(step.y);
	/* A road's taper sprites depend on which of its ends meets the stop: the road before the stop meets it at its high end. */
	for (uint end = 0; end < 2; end++) {
		const int sign = end == 0 ? -1 : 1;
		const int lead_x = x + sign * step_x;
		const int lead_y = y + sign * step_y;
		const uint taper = LBS_LEAD + (end == 0 ? 2 : 0);
		DrawPavedRoadPicture(lead_x, lead_y, rti, axis);
		DrawSprite(LayByAxisSprite(type, axis, taper), PAL_NONE, lead_x, lead_y);
		DrawSprite(LayByAxisSprite(type, axis, taper + 1), PAL_NONE, lead_x, lead_y);
	}
	DrawPavedRoadPicture(x, y, rti, axis);
	DrawSprite(LayByAxisSprite(type, axis, LBS_STOP_LOW), PAL_NONE, x, y);
	DrawSprite(LayByAxisSprite(type, axis, LBS_STOP_HIGH), PAL_NONE, x, y);
	DrawRailTileSeqInGUI(x, y, LayByLayout(type, axis), 0, 0, GetCompanyPalette(_local_company));
}

/** Draws a lay-by stop's widening on both sides, over its road and under every vehicle. */
void DrawLayByGround(const TileInfo *ti)
{
	const Axis axis = GetDriveThroughStopAxis(ti->tile);
	const RoadStopType type = GetRoadStopType(ti->tile);
	DrawGroundSprite(LayByAxisSprite(type, axis, LBS_STOP_LOW), PAL_NONE);
	DrawGroundSprite(LayByAxisSprite(type, axis, LBS_STOP_HIGH), PAL_NONE);
}

/** Draws the taper of each lay-by stop beside a straight road along it, for both sides, in that stop's look. */
void DrawLayByLeads(const TileInfo *ti, RoadBits road)
{
	if (road != ROAD_X && road != ROAD_Y) return;
	const Axis axis = LayByLeadAxis(ti->tile);
	if (axis == Axis::Invalid) return;
	const TileIndexDiff step = AlongStep(axis);
	for (uint end = 0; end < 2; end++) {
		const TileIndex stop = ti->tile + (end == 0 ? -step : step);
		if (!BayMeets(ti->tile, stop, axis)) continue;
		const RoadStopType type = GetRoadStopType(stop);
		DrawGroundSprite(LayByAxisSprite(type, axis, LBS_LEAD + 2 * end), PAL_NONE);
		DrawGroundSprite(LayByAxisSprite(type, axis, LBS_LEAD + 2 * end + 1), PAL_NONE);
	}
}

/** Redraws the roads along a drive-through stop that was built or removed, whose tapers come and go with it. */
void MarkLayByNeighboursDirty(TileIndex tile)
{
	for (TileIndexDiff step : {TileDiffXY(1, 0), TileDiffXY(0, 1)}) {
		for (TileIndex next : {tile + step, tile - step}) {
			if (IsValidTile(next) && IsNormalRoadTile(next)) MarkTileDirtyByTile(next);
		}
	}
}

/**
 * Whether the vehicle @p front is drawn in the lay-by of stop @p tile: while it stands there, while it drives in to
 * stop there and its length fits the lay-by, and after it pulls out until past the taper. A vehicle that loads in the
 * lane is drawn in the lane. A vehicle drives through another company's stop it is not allowed to use, and through another stop
 * of the station it just left.
 */
static bool StopsInBay(RoadVehicle *front, TileIndex tile, Axis axis)
{
	const StationID station = GetStationIndex(tile);
	if (front->layby_station != StationID::Invalid()) {
		if (front->layby_station != station) return false;
		front->bay_tile = tile;
		return true;
	}
	if (front->current_order.IsType(OT_LOADING)) {
		front->bay_tile = INVALID_TILE;
		return false;
	}
	if (CallsAtLayBy(front, tile)) {
		/* Whether a vehicle stopping at the lay-by's end fits depends on its length alone, not on what stands there now. */
		const DiagDirection heading = DirToDiagDir(front->direction);
		const DiagDirection dir = IsDiagonalDirection(front->direction) && DiagDirToAxis(heading) == axis ? heading : AxisToDiagDir(axis);
		const auto [behind, tiles] = LayByTiles(tile, dir);
		const TileIndex end = tile + (tiles - 1 - behind) * TileOffsByDiagDir(dir);
		const int stop_frame = DriveThroughStopFrame(front, end, DiagDirToDiagTrackdir(dir));
		const int room = (tiles - 1) * static_cast<int>(TILE_SIZE) + stop_frame + PART_FRONT + EntrySlack(tile, dir, behind);
		if (front->gcache.cached_total_length > room) return false;
		front->bay_tile = tile;
		return true;
	}
	return front->last_station_visited == station && InSameLayBy(tile, front->bay_tile, axis);
}

/**
 * How far into the widening a vehicle is drawn, in 16ths of the full shift, at @p along units into a lay-by stop tile
 * along its axis. A lay-by that goes on into another tile of the same stop or a taper keeps it full, else it eases in
 * from its square end.
 */
static int StopTileShare(TileIndex tile, Axis axis, int along)
{
	const TileIndexDiff step = AlongStep(axis);
	int share = FULL;
	for (uint end = 0; end < 2; end++) {
		const TileIndex next = tile + (end == 0 ? -step : step);
		if (SameLayByNext(tile, next, axis) || LeadMeets(tile, next, axis)) continue;
		const int to_edge = end == 0 ? along : TILE_UNIT_MASK - along;
		share = std::min(share, to_edge * FULL / SQUARE_RAMP_UNITS);
	}
	return std::clamp(share, 0, FULL);
}

/**
 * The shift a road vehicle part is drawn with: a vehicle in a lay-by moved toward its lane's kerb on the stop's tiles.
 * It eases in and out over the tapers beside them or the last units before a square end. Trams and vehicles passing
 * through draw where they are.
 */
LayByShift GetLayByShift(RoadVehicle *part)
{
	const TileIndex tile = part->tile;
	const bool on_stop = IsTileType(tile, TileType::Station);
	if (!on_stop && !IsTileType(tile, TileType::Road)) return {};
	if (part->state == RVSB_IN_DEPOT || part->state == RVSB_WORMHOLE) return {};
	RoadVehicle *front = part->First();
	if (RoadTypeIsTram(front->roadtype)) return {};

	Axis axis;
	int along;
	int share;
	if (on_stop) {
		if (!IsLayByTile(tile) || !StopTakesVehicle(tile, front)) return {};
		axis = GetDriveThroughStopAxis(tile);
		along = (axis == Axis::X ? part->x_pos : part->y_pos) & TILE_UNIT_MASK;
		if (!StopsInBay(front, tile, axis)) return {};
		share = StopTileShare(tile, axis, along);
	} else {
		if (!IsNormalRoadTile(tile)) return {};
		const RoadBits road = GetRoadBits(tile, RoadTramType::Road);
		if (road != ROAD_X && road != ROAD_Y) return {};
		axis = road == ROAD_X ? Axis::X : Axis::Y;
		along = (axis == Axis::X ? part->x_pos : part->y_pos) & TILE_UNIT_MASK;
		/* The half nearer the stop, whose taper this is. */
		const bool high = along >= (int)TILE_SIZE / 2;
		const TileIndex next = tile + (high ? AlongStep(axis) : -AlongStep(axis));
		/* The lay-by test first: it rejects almost every straight road with a cheap tile type check. */
		if (!BayMeets(tile, next, axis) || !StopTakesVehicle(next, front) || LayByLeadAxis(tile) != axis || !StopsInBay(front, next, axis)) return {};
		const int to_edge = high ? TILE_UNIT_MASK - along : along;
		share = std::clamp((LEAD_UNITS - to_edge) * FULL / LEAD_UNITS, 0, FULL);
	}
	if (share == 0) return {};

	const int across = (axis == Axis::X ? part->y_pos : part->x_pos) & TILE_UNIT_MASK;
	/* A vehicle turning back crosses between the lanes, so the shift follows it across. */
	const int lane = std::clamp(across - LANE_MIDDLE, -LANE_OFFSET, LANE_OFFSET);
	const int depth = lane < 0 ? SHIFT_LOW : SHIFT_HIGH;
	const int full = FULL * LANE_OFFSET;
	/* Rounded to the nearest unit, away from the middle on a tie. */
	const int units = (lane * depth * share + (lane < 0 ? -full / 2 : full / 2)) / full;
	LayByShift shift;
	if (axis == Axis::X) {
		shift.y = static_cast<int8_t>(units);
	} else {
		shift.x = static_cast<int8_t>(units);
	}
	return shift;
}

/** Draws every road vehicle with the shift its place gives it, for a game just loaded, whose loader draws vehicles without. */
void UpdateLayByShifts()
{
	if (IsHeadless()) return;
	for (RoadVehicle *v : RoadVehicle::Iterate()) {
		if (v->IsFrontEngine() && v->layby_station != StationID::Invalid()) v->bay_tile = v->tile;
	}
	for (RoadVehicle *v : RoadVehicle::Iterate()) v->UpdateViewport(true, false);
}
