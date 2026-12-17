/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file roadveh_cmd.cpp Handling of road vehicles. */

#include "stdafx.h"
#include "roadveh.h"
#include "motorway.h"
#include "command_func.h"
#include "error_func.h"
#include "news_func.h"
#include "station_base.h"
#include "company_func.h"
#include "articulated_vehicles.h"
#include "newgrf_sound.h"
#include "pathfinder/yapf/yapf.h"
#include "strings_func.h"
#include "tunnelbridge.h"
#include "tunnelbridge_map.h"
#include "date_func.h"
#include "vehicle_func.h"
#include "sound_func.h"
#include "ai/ai.hpp"
#include "game/game.hpp"
#include "depot_map.h"
#include "effectvehicle_func.h"
#include "roadstop_base.h"
#include "core/random_func.hpp"
#include "company_base.h"
#include "core/backup_type.hpp"
#include "infrastructure_func.h"
#include "newgrf.h"
#include "zoom_func.h"
#include "framerate_type.h"
#include "scope_info.h"
#include "string_func.h"
#include "core/checksum_func.hpp"
#include "newgrf_roadstop.h"
#include "road_cmd.h"
#include "newgrf_roadstop.h"
#include "tile_cmd.h"
#include "road_light.h"
#include "peeps/peep.h"
#include "peeps/peep_line.h"
#include "road_yard.h"
#include "peeps/peep_van.h"
#include "script/api/script_event_types.hpp"

#include "table/strings.h"

#include "safeguards.h"

static const uint16_t _roadveh_images[] = {
	0xCD4, 0xCDC, 0xCE4, 0xCEC, 0xCF4, 0xCFC, 0xD0C, 0xD14,
	0xD24, 0xD1C, 0xD2C, 0xD04, 0xD1C, 0xD24, 0xD6C, 0xD74,
	0xD7C, 0xC14, 0xC1C, 0xC24, 0xC2C, 0xC34, 0xC3C, 0xC4C,
	0xC54, 0xC64, 0xC5C, 0xC6C, 0xC44, 0xC5C, 0xC64, 0xCAC,
	0xCB4, 0xCBC, 0xD94, 0xD9C, 0xDA4, 0xDAC, 0xDB4, 0xDBC,
	0xDCC, 0xDD4, 0xDE4, 0xDDC, 0xDEC, 0xDC4, 0xDDC, 0xDE4,
	0xE2C, 0xE34, 0xE3C, 0xC14, 0xC1C, 0xC2C, 0xC3C, 0xC4C,
	0xC5C, 0xC64, 0xC6C, 0xC74, 0xC84, 0xC94, 0xCA4
};

static const uint16_t _roadveh_full_adder[] = {
	 0,  88,   0,   0,   0,   0,  48,  48,
	48,  48,   0,   0,  64,  64,   0,  16,
	16,   0,  88,   0,   0,   0,   0,  48,
	48,  48,  48,   0,   0,  64,  64,   0,
	16,  16,   0,  88,   0,   0,   0,   0,
	48,  48,  48,  48,   0,   0,  64,  64,
	 0,  16,  16,   0,   8,   8,   8,   8,
	 0,   0,   0,   8,   8,   8,   8
};
static_assert(lengthof(_roadveh_images) == lengthof(_roadveh_full_adder));

/** @copydoc IsValidImageIndex */
template <>
bool IsValidImageIndex<VehicleType::Road>(uint8_t image_index)
{
	return image_index < lengthof(_roadveh_images);
}

/** Track direction to use when reversing for each diagonal direction. */
static constexpr DiagDirectionIndexArray<Trackdir> _road_reverse_table{
	TRACKDIR_RVREV_NE, TRACKDIR_RVREV_SE, TRACKDIR_RVREV_SW, TRACKDIR_RVREV_NW
};

/**
 * Check whether a roadvehicle is a bus
 * @return true if bus
 */
bool RoadVehicle::IsBus() const
{
	assert(this->IsFrontEngine());
	return IsCargoInClass(this->cargo_type, CargoClass::Passengers);
}

/**
 * Get the width of a road vehicle image in the GUI.
 * @param offset Additional offset for positioning the sprite; set to nullptr if not needed
 * @return Width in pixels
 */
int RoadVehicle::GetDisplayImageWidth(Point *offset) const
{
	int reference_width = ROADVEHINFO_DEFAULT_VEHICLE_WIDTH;

	if (offset != nullptr) {
		offset->x = ScaleSpriteTrad(reference_width) / 2;
		offset->y = 0;
	}
	return ScaleSpriteTrad(this->gcache.cached_veh_length * reference_width / VEHICLE_LENGTH);
}

static void GetRoadVehIcon(EngineID engine, EngineImageType image_type, VehicleSpriteSeq *result)
{
	const Engine *e = Engine::Get(engine);
	uint8_t spritenum = e->VehInfo<RoadVehicleInfo>().image_index;

	if (IsCustomVehicleSpriteNum(spritenum)) {
		GetCustomVehicleIcon(engine, Direction::W, image_type, result);
		if (result->IsValid()) return;

		spritenum = e->original_image_index;
	}

	assert(IsValidImageIndex<VehicleType::Road>(spritenum));
	result->Set(to_underlying(Direction::W) + _roadveh_images[spritenum]);
}

void RoadVehicle::GetImage(Direction direction, EngineImageType image_type, VehicleSpriteSeq *result) const
{
	uint8_t spritenum = this->spritenum;

	if (IsCustomVehicleSpriteNum(spritenum)) {
		if (spritenum == CUSTOM_VEHICLE_SPRITENUM_REVERSED) direction = ReverseDir(direction);
		GetCustomVehicleSprite(this, direction, image_type, result);
		if (result->IsValid()) return;

		spritenum = this->GetEngine()->original_image_index;
	}

	assert(IsValidImageIndex<VehicleType::Road>(spritenum));
	SpriteID sprite = to_underlying(direction) + _roadveh_images[spritenum];

	if (this->cargo.StoredCount() >= this->cargo_cap / 2U) sprite += _roadveh_full_adder[spritenum];

	result->Set(sprite);
}

/**
 * Draw a road vehicle engine.
 * @param left Left edge to draw within.
 * @param right Right edge to draw within.
 * @param preferred_x Preferred position of the engine.
 * @param y Vertical position of the engine.
 * @param engine Engine to draw
 * @param pal Palette to use.
 * @param image_type Context where the image is being drawn.
 */
void DrawRoadVehEngine(int left, int right, int preferred_x, int y, EngineID engine, PaletteID pal, EngineImageType image_type)
{
	VehicleSpriteSeq seq;
	GetRoadVehIcon(engine, image_type, &seq);

	Rect16 rect = seq.GetBounds();
	preferred_x = SoftClamp(preferred_x,
			left - UnScaleGUI(rect.left),
			right - UnScaleGUI(rect.right));

	seq.Draw(preferred_x, y, pal, pal == PALETTE_CRASH);
}

/**
 * Get the size of the sprite of a road vehicle sprite heading west (used for lists).
 * @param engine The engine to get the sprite from.
 * @param[out] width The width of the sprite.
 * @param[out] height The height of the sprite.
 * @param[out] xoffs Number of pixels to shift the sprite to the right.
 * @param[out] yoffs Number of pixels to shift the sprite downwards.
 * @param image_type Context the sprite is used in.
 */
void GetRoadVehSpriteSize(EngineID engine, uint &width, uint &height, int &xoffs, int &yoffs, EngineImageType image_type)
{
	VehicleSpriteSeq seq;
	GetRoadVehIcon(engine, image_type, &seq);

	Rect rect = ConvertRect<Rect16, Rect>(seq.GetBounds());

	width  = UnScaleGUI(rect.Width());
	height = UnScaleGUI(rect.Height());
	xoffs  = UnScaleGUI(rect.left);
	yoffs  = UnScaleGUI(rect.top);
}

/**
 * Get length of a road vehicle.
 * @param v Road vehicle to query length.
 * @return Length of the given road vehicle.
 */
static uint GetRoadVehLength(const RoadVehicle *v)
{
	const Engine *e = v->GetEngine();
	uint length = VEHICLE_LENGTH;

	uint16_t veh_len = CALLBACK_FAILED;
	if (e->GetGRF() != nullptr && e->GetGRF()->grf_version >= 8) {
		/* Use callback 36 */
		veh_len = GetVehicleProperty(v, PROP_ROADVEH_SHORTEN_FACTOR, CALLBACK_FAILED);
		if (veh_len != CALLBACK_FAILED && veh_len >= VEHICLE_LENGTH) ErrorUnknownCallbackResult(e->GetGRFID(), CBID_VEHICLE_LENGTH, veh_len);
	} else {
		/* Use callback 11 */
		veh_len = GetVehicleCallback(CBID_VEHICLE_LENGTH, 0, 0, v->engine_type, v);
	}
	if (veh_len == CALLBACK_FAILED) veh_len = e->VehInfo<RoadVehicleInfo>().shorten_factor;
	if (veh_len != 0) {
		length -= Clamp(veh_len, 0, VEHICLE_LENGTH - 1);
	}

	return length;
}

/**
 * Update the cache of a road vehicle.
 * @param v Road vehicle needing an update of its cache.
 * @param same_length should length of vehicles stay the same?
 * @pre \a v must be first road vehicle.
 */
void RoadVehUpdateCache(RoadVehicle *v, bool same_length)
{
	assert(v->type == VehicleType::Road);
	assert(v->IsFrontEngine());

	v->InvalidateNewGRFCacheOfChain();

	const uint16_t old_total_length = v->gcache.cached_total_length;
	v->gcache.cached_total_length = 0;

	Vehicle *last_vis_effect = v;
	for (RoadVehicle *u = v; u != nullptr; u = u->Next()) {
		/* Check the v->first cache. */
		assert(u->First() == v);

		/* Update the 'first engine' */
		u->gcache.first_engine = (v == u) ? EngineID::Invalid() : v->engine_type;

		/* Update the length of the vehicle. */
		uint veh_len = GetRoadVehLength(u);
		/* Verify length hasn't changed. */
		if (same_length && veh_len != u->gcache.cached_veh_length) VehicleLengthChanged(u);

		u->gcache.cached_veh_length = veh_len;
		v->gcache.cached_total_length += u->gcache.cached_veh_length;

		/* Update visual effect */
		u->UpdateVisualEffect();
		ClrBit(u->vcache.cached_veh_flags, VCF_LAST_VISUAL_EFFECT);
		if (!(HasBit(u->vcache.cached_vis_effect, VE_ADVANCED_EFFECT) && GB(u->vcache.cached_vis_effect, 0, VE_ADVANCED_EFFECT) == 0 /* VisualEffectSpawnModel::None */)) last_vis_effect = u;

		/* Update cargo aging period. */
		if (unlikely(v->GetGRFID() == GrfID{"\x44\x45\x06\x02"})) {
			/* skip callback for known bad GRFs */
			u->vcache.cached_cargo_age_period = EngInfo(u->engine_type)->cargo_age_period;
		} else {
			u->vcache.cached_cargo_age_period = GetVehicleProperty(u, PROP_ROADVEH_CARGO_AGE_PERIOD, EngInfo(u->engine_type)->cargo_age_period);
		}
	}
	SetBit(last_vis_effect->vcache.cached_veh_flags, VCF_LAST_VISUAL_EFFECT);

	uint max_speed = GetVehicleProperty(v, PROP_ROADVEH_SPEED, 0);
	v->vcache.cached_max_speed = (max_speed != 0) ? max_speed * 4 : RoadVehInfo(v->engine_type)->max_speed;

	if (same_length && old_total_length != v->gcache.cached_total_length) {
		if (IsInsideMM(v->state, RVSB_IN_DT_ROAD_STOP, RVSB_IN_DT_ROAD_STOP_END)) {
			RoadStop *rs = RoadStop::GetByTile(v->tile, GetRoadStopType(v->tile));
			rs->GetEntry(v).AdjustOccupation((int)v->gcache.cached_total_length - (int)old_total_length);
		}
	}
}

/**
 * Build a road vehicle.
 * @param tile     tile of the depot where road vehicle is built.
 * @param flags    type of operation.
 * @param e        the engine to build.
 * @param[out] ret the vehicle that has been built.
 * @return the cost of this operation or an error.
 */
CommandCost CmdBuildRoadVehicle(TileIndex tile, DoCommandFlags flags, const Engine *e, Vehicle **ret)
{
	/* Check that the vehicle can drive on the road in question */
	RoadType rt = e->VehInfo<RoadVehicleInfo>().roadtype;
	const RoadTypeInfo *rti = GetRoadTypeInfo(rt);
	if (!HasTileAnyRoadType(tile, rti->powered_roadtypes)) return CommandCost(STR_ERROR_DEPOT_WRONG_DEPOT_TYPE);

	if (flags.Test(DoCommandFlag::Execute)) {
		const RoadVehicleInfo *rvi = &e->VehInfo<RoadVehicleInfo>();

		RoadVehicle *v = RoadVehicle::Create();
		*ret = v;
		v->direction = DiagDirToDir(GetRoadDepotDirection(tile));
		v->owner = _current_company;

		v->tile = tile;
		int x = TileX(tile) * TILE_SIZE + TILE_SIZE / 2;
		int y = TileY(tile) * TILE_SIZE + TILE_SIZE / 2;
		v->x_pos = x;
		v->y_pos = y;
		v->z_pos = GetSlopePixelZ(x, y, true);

		v->state = RVSB_IN_DEPOT;
		v->vehstatus = {VehState::Hidden, VehState::Stopped, VehState::DefaultPalette};

		v->spritenum = rvi->image_index;
		v->cargo_type = e->GetDefaultCargoType();
		assert(IsValidCargoType(v->cargo_type));
		v->cargo_cap = rvi->capacity;
		v->refit_cap = 0;

		v->last_station_visited = StationID::Invalid();
		v->last_loading_station = StationID::Invalid();
		v->engine_type = e->index;
		v->gcache.first_engine = EngineID::Invalid(); // needs to be set before first callback

		v->reliability = e->reliability;
		v->reliability_spd_dec = e->reliability_spd_dec;
		v->breakdown_chance_factor = 128;
		v->max_age = e->GetLifeLengthInDays();

		v->date_of_last_service = EconTime::CurDate();
		v->date_of_last_service_newgrf = CalTime::CurDate();
		v->build_year = CalTime::CurYear();

		v->sprite_seq.Set(SPR_IMG_QUERY);
		v->random_bits = Random();
		v->SetFrontEngine();

		v->roadtype = rt;
		v->compatible_roadtypes = rti->powered_roadtypes;
		v->gcache.cached_veh_length = VEHICLE_LENGTH;

		if (e->flags.Test(EngineFlag::ExclusivePreview)) v->vehicle_flags.Set(VehicleFlag::BuiltAsPrototype);
		v->SetServiceIntervalIsPercent(Company::Get(_current_company)->settings.vehicle.servint_ispercent);
		v->vehicle_flags.Set(VehicleFlag::AutomateTimetable, Company::Get(_current_company)->settings.vehicle.auto_timetable_by_default);
		v->vehicle_flags.Set(VehicleFlag::TimetableSeparation, Company::Get(_current_company)->settings.vehicle.auto_separation_by_default);

		AddArticulatedParts(v);
		v->SetServiceInterval(DefaultServiceInterval(Company::Get(v->owner), v));
		v->InvalidateNewGRFCacheOfChain();

		/* Call various callbacks after the whole consist has been constructed */
		for (RoadVehicle *u = v; u != nullptr; u = u->Next()) {
			u->cargo_cap = u->GetEngine()->DetermineCapacity(u);
			u->refit_cap = 0;
			v->InvalidateNewGRFCache();
			u->InvalidateNewGRFCache();
		}
		RoadVehUpdateCache(v);
		/* Under both models, as a load does: the speed cap reads the track speed, which only this fills. */
		v->CargoChanged();

		v->UpdatePosition();

		CheckConsistencyOfArticulatedVehicle(v);

		InvalidateVehicleTickCaches();
	}

	return CommandCost();
}

static FindDepotData FindClosestRoadDepot(const RoadVehicle *v, int max_distance)
{
	if (IsRoadDepotTile(v->tile)) return FindDepotData(v->tile, 0);

	return YapfRoadVehicleFindNearestDepot(v, max_distance);
}

/**
 * Whether a tile's road runs one way: set so, cached so from its neighbours, or a dual carriageway of half-tile
 * pieces.
 */
inline bool IsOneWayRoadTile(TileIndex tile)
{
	return MayHaveRoad(tile) && (GetRoadCachedOneWayState(tile) != RCOWS_NORMAL || GetRoadHalfPieceOneWayTrackdirs(tile).has_value());
}

/** Whether @p tile holds pieces driven on their own tables, all but a lone piece, which drives as a stock corner. */
static bool IsHalfPieceDrivenTile(TileIndex tile)
{
	return IsRoadHalfPieceTile(tile) && !IsLoneRoadHalfPieceTile(tile);
}

/** Whether a road vehicle part drives along a half-tile piece and does not turn back on it. */
static bool IsHalfPieceDriveState(const RoadVehicle *v)
{
	if (v->state > RVSB_TRACKDIR_MASK || IsReversingRoadTrackdir(static_cast<Trackdir>(v->state)) || !IsHalfPieceDrivenTile(v->tile)) return false;
	/* A junction tile also holds a straight or its extra track, driven as the stock road's. */
	return HasBit(GetRoadHalfPieces(v->tile), TrackdirToTrack(static_cast<Trackdir>(v->state)));
}

/**
 * Whether a road vehicle part drives a junction's extra track (DESIGN.md Diagonal roads, Junctions), and how hard it
 * turns: 135 degrees on a mixed tile, 90 on a V tile.
 * @return 0 off the extra track, else the turn's angle in degrees.
 */
static uint JunctionTurnAngle(const RoadVehicle *v)
{
	if (v->state > RVSB_TRACKDIR_MASK || IsReversingRoadTrackdir(static_cast<Trackdir>(v->state))) return 0;
	if (!IsRoadHalfPieceJunctionTurn(v->tile, TrackdirToTrack(static_cast<Trackdir>(v->state)))) return 0;
	return IsRoadHalfPieceMixedTile(v->tile) ? 135 : 90;
}

/**
 * Whether a piece can spread its bend into road tile @p tile driven toward @p heading: a normal road tile beside it on
 * that axis holds pieces. Every step on a straight road asks, so this cheap test runs before GetRoadStraightBends.
 */
static bool MayHaveStraightBends(TileIndex tile, DiagDirection heading)
{
	if (!IsNormalRoadTile(tile)) return false;
	/* A normal road tile never lies on the map's void rim, so both neighbours are on the map. */
	const TileIndexDiff diff = TileOffsByDiagDir(heading);
	for (const TileIndex beyond : {TileAdd(tile, diff), TileAdd(tile, -diff)}) {
		if (IsTileType(beyond, TileType::Road) && IsNormalRoad(beyond) && HasRoadHalfPieces(beyond)) return true;
	}
	return false;
}

/**
 * Whether a road vehicle part bends along a straight road with a piece's run: on a half a piece's bend spreads into, or
 * just off a piece, where it still turns onto the road's heading.
 */
static bool IsBendingOffHalfPiece(const RoadVehicle *v)
{
	if (v->state > RVSB_TRACKDIR_MASK || !IsDiagonalTrackdir(static_cast<Trackdir>(v->state))) return false;
	if (MayHaveStraightBends(v->tile, TrackdirToExitdir(static_cast<Trackdir>(v->state)))) {
		const RoadStraightBends bends = GetRoadStraightBends(v->tile);
		if (std::ranges::any_of(bends, [](Track across) { return across != INVALID_TRACK; })) return true;
	}
	if (v->frame > 2) return false;
	const DiagDirection heading = TrackdirToExitdir(static_cast<Trackdir>(v->state));
	const TileIndex behind = TileAddByDiagDir(v->tile, ReverseDiagDir(heading));
	if (!IsValidTile(behind) || !IsHalfPieceDrivenTile(behind)) return false;
	return (GetRoadHalfPieces(behind) & RoadHalfPiecesMeeting(DiagDirToRoadBits(heading))) != TRACK_BIT_NONE;
}

/**
 * Whether a road vehicle part drives a piece that bends no more than a run's ends do, so no curve slows it: not a lone
 * piece or a lone pair's piece, each a stock corner, nor one meeting a piece at a right angle.
 */
static bool IsHalfPieceRunDriveState(const RoadVehicle *v)
{
	if (!IsHalfPieceDriveState(v)) return false;
	const Track track = TrackdirToTrack(static_cast<Trackdir>(v->state));
	if (GetRoadPieceEnds(v->tile, track)[0] == RoadPieceEnd::StockCorner) return false;
	for (DiagDirection edge : ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER]) {
		if (RoadHalfPieceTurnsAcross(v->tile, edge)) return false;
	}
	return true;
}

inline bool IsOneWaySideJunctionRoadTile(TileIndex tile)
{
	if (!MayHaveRoad(tile)) return false;
	const RoadCachedOneWayState rcows = GetRoadCachedOneWayState(tile);
	return rcows == RCOWS_SIDE_JUNCTION || rcows == RCOWS_SIDE_JUNCTION_NO_EXIT || rcows == RCOWS_SIDE_JUNCTION_FAR || rcows == RCOWS_SIDE_JUNCTION_FAR_NO_EXIT;
}

/**
 * Whether a part in state @p state can turn back toward @p dir on one-way tile @p tile. On a junction tile only its own
 * element counts, as YAPF plans it (GetRoadHalfPieceTurnBackTrackdirs).
 */
static bool MayReverseOnOneWayRoadTile(TileIndex tile, DiagDirection dir, uint8_t state)
{
	/* A dual carriageway turns across its median only under its cap, where YAPF plans the turn. */
	if (IsRoadHalfPiecePairTile(tile)) return RoadHalfPiecePairTurnsAt(tile, dir);
	if (state <= RVSB_TRACKDIR_MASK && !IsReversingRoadTrackdir(static_cast<Trackdir>(state))) {
		const std::optional<TrackdirBits> back = GetRoadHalfPieceTurnBackTrackdirs(tile, static_cast<Trackdir>(state));
		if (back.has_value()) return *back != TRACKDIR_BIT_NONE;
	}
	return GetTileTrackdirBits(tile, TransportType::Road, RoadTramType::Road) & DiagdirReachesTrackdirs(ReverseDiagDir(dir));
}

/**
 * Whether a tram may turn back by swinging through the tile it reaches, which needs the track there to go straight
 * on or to end.
 * @param tile Tile the tram reaches.
 * @param enterdir Direction the tram reaches it in.
 * @return Whether the tram may turn.
 */
static bool TramMayTurnInto(TileIndex tile, DiagDirection enterdir)
{
	RoadBits rb = GetAnyRoadBits(tile, RoadTramType::Tram);
	RoadBits straight = AxisToRoadBits(DiagDirToAxis(enterdir));
	return rb.All(straight) || rb == DiagDirToRoadBits(enterdir);
}

RoadVehTurnStats _road_veh_turn_stats;

/** What a turn at a stop costs over driving on, besides the setting's penalty: a bus took 20 ticks longer leaving a stop to turn than to drive on, about a tile. */
static constexpr int ROAD_TURN_COST = YAPF_TILE_LENGTH;

/** Whether front @p v can drive a turn back at the far edge of @p tile, as ChooseRoadVehTrackdir lets one: a tram turns into the tile ahead. */
static bool MayTurnAtEdge(const RoadVehicle *v, TileIndex tile)
{
	if (v->overtaking != 0) return false;
	if (!RoadTypeIsTram(v->roadtype)) return !IsOneWayRoadTile(tile);
	const DiagDirection exitdir = TrackdirToExitdir(v->GetVehicleTrackdir());
	const TileIndex ahead = TileAddByDiagDir(tile, exitdir);
	return IsValidTile(ahead) && TramMayTurnInto(ahead, exitdir);
}

bool PlansSceneTurn(const RoadVehicle *v, TileIndex tile)
{
	/* A light grants no turn the front cannot drive, and that owner's turn waits for a tile past J. */
	if (v->reverse_ctr != 0 && !HasBit(v->rvflags, RVF_SCENE_LINE_LET_IN) && MayTurnAtEdge(v, tile)) return true;
	const RoadVehPathCache *cache = v->cached_path.get();
	return cache != nullptr && !cache->empty() && cache->front_tile() == tile && IsReversingRoadTrackdir(cache->front_td());
}

/** Whether nothing about a vehicle on a drive-through stop or road waypoint, or about the road there, keeps it from turning on that tile. */
static bool MayTurnOnTile(const RoadVehicle *v)
{
	const TileIndex tile = v->tile;
	if (IsOneWayRoadTile(tile) || GetDriveThroughStopDisallowedRoadDirections(tile) != DRD_NONE) return false;
	if (v->vehstatus.Any({VehState::Stopped, VehState::Crashed}) || v->overtaking != 0) return false;
	if (v->state <= RVSB_TRACKDIR_MASK && IsReversingRoadTrackdir(static_cast<Trackdir>(v->state))) return false;
	/* Let past its scene line, a front holds the way through J the light granted, which a turn here would cut across. */
	if (HasBit(v->rvflags, RVF_SCENE_LINE_LET_IN)) return false;
	for (const RoadVehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->state == RVSB_WORMHOLE || u->IsInDepot()) return false;
	}
	/* A tram that may not turn will plan a depot behind it and drive on. */
	return MayTurnAtEdge(v, tile);
}

/**
 * Whether a vehicle whose order just advanced may turn on its tile: a drive-through stop of the station it just left
 * or passed, or a road waypoint it passed, on a two-way road, unless its next order is that same place.
 * @param v Front of the vehicle.
 * @param order_type_before Type of the order before it advanced.
 * @param order_dest_before Destination of the order before it advanced.
 * @return Whether the vehicle may turn there.
 */
static bool MayTurnAtStop(const RoadVehicle *v, OrderType order_type_before, DestinationID order_dest_before)
{
	const TileIndex tile = v->tile;
	if (!IsDriveThroughStopTile(tile)) return false;
	const StationID here = GetStationIndex(tile);
	const bool left_here = order_type_before == OT_NOTHING && v->last_station_visited == here && !IsRoadWaypoint(tile);
	const bool passed_here = (order_type_before == OT_GOTO_STATION || order_type_before == OT_GOTO_WAYPOINT) && order_dest_before == here;
	if (!left_here && !passed_here) return false;
	if ((v->current_order.IsType(OT_GOTO_STATION) || v->current_order.IsType(OT_GOTO_WAYPOINT)) && v->current_order.GetDestination() == here) return false;
	return MayTurnOnTile(v);
}

/** What turning at a stop costs a road vehicle's depot search, which counts tiles, over driving on. */
static int StopTurnCost()
{
	return ROAD_TURN_COST + _settings_game.pf.yapf.road_reverse_penalty;
}

/** What a company van's turn on a junction costs in the pathfinder over driving on: crossing it again and the turn, the 2 tiles VanCourse::DriveTo counts. */
int PeepVanTurnCost()
{
	return YAPF_TILE_LENGTH + ROAD_TURN_COST;
}

/** The trackdir a road vehicle heading out of its tile toward @p heading turns round on, in that tile. */
Trackdir RoadVehTurnTrackdir(DiagDirection heading)
{
	return _road_reverse_table[heading];
}

ClosestDepot RoadVehicle::FindClosestDepot() const
{
	/* Sent from the stop it is leaving, it can turn there for the depot (CheckRoadVehTurnAtStop), so a depot behind it counts too. */
	const bool leaving_stop = this->current_order.IsAnyLoadingType() || this->current_order.IsType(OT_LEAVESTATION);
	const TileIndex tile = this->tile;
	const bool may_turn = leaving_stop && IsDriveThroughStopTile(tile) && !IsRoadWaypoint(tile) && GetStationIndex(tile) == this->last_station_visited && MayTurnOnTile(this);
	const FindDepotData rfdd = may_turn ? YapfRoadVehicleFindNearestDepotTwoWay(this, StopTurnCost()) : FindClosestRoadDepot(this, 0);
	if (rfdd.best_length == UINT_MAX) return ClosestDepot();

	return ClosestDepot(rfdd.tile, GetDepotIndex(rfdd.tile));
}

/**
 * Turns a road vehicle at the drive-through stop or waypoint where its order advanced or it was sent to a depot while
 * loading or leaving, when its best way to its next destination starts behind it, as rail weighs reversing at its origin.
 * @param v Front of the vehicle.
 * @param order_type_before Type of the order before it advanced.
 * @param order_dest_before Destination of the order before it advanced.
 */
void CheckRoadVehTurnAtStop(RoadVehicle *v, OrderType order_type_before, DestinationID order_dest_before)
{
	if (v->dest_tile == INVALID_TILE || !MayTurnAtStop(v, order_type_before, order_dest_before)) return;

	/* Heading in, a yard leads only to its dead end, so there is nothing to weigh. */
	const bool reverse = IsYardInbound(v) || YapfRoadVehicleCheckReverse(v, ROAD_TURN_COST, _settings_game.pf.yapf.road_reverse_penalty);
	UpdateStateChecksum((((uint64_t)v->index.base()) << 32) | 0x5200 | reverse);
	_road_veh_turn_stats.checks++;
	if (!reverse) return;

	_road_veh_turn_stats.chosen++;
	/* The pathfinder never caches a reversing trackdir, so this entry tells RoadFindPathToDest to turn on this tile. */
	RoadVehPathCache &path_cache = v->GetOrCreatePathCache();
	path_cache.clear();
	const DiagDirection exitdir = TrackdirToExitdir(v->GetVehicleTrackdir());
	path_cache.push_front(v->tile, _road_reverse_table[exitdir]);
}

/**
 * Turns a company van that just left a stop on plain two-way road (IsPeepVanStopTurnTile) when its best way to its next stop starts
 * behind it, as the round planner times the leg. Its pathfinder weighs junction turns ahead of it by itself.
 * @param v The van.
 */
void CheckPeepVanTurnAtStop(RoadVehicle *v)
{
	if (v->dest_tile == INVALID_TILE || !IsPeepVanStopTurnTile(v->tile) || v->overtaking != 0 || v->state > RVSB_TRACKDIR_MASK) return;
	if (IsReversingRoadTrackdir(static_cast<Trackdir>(v->state))) return;
	/* Let past its scene line, as at a stop (MayTurnOnTile). */
	if (HasBit(v->rvflags, RVF_SCENE_LINE_LET_IN)) return;

	const bool reverse = YapfRoadVehicleCheckReverse(v, 0, PeepVanTurnCost());
	UpdateStateChecksum((((uint64_t)v->index.base()) << 32) | 0x5600 | reverse);
	if (!reverse) return;

	RoadVehPathCache &path_cache = v->GetOrCreatePathCache();
	path_cache.clear();
	path_cache.push_front(v->tile, _road_reverse_table[TrackdirToExitdir(v->GetVehicleTrackdir())]);
}

/**
 * Turn a roadvehicle around.
 * @param flags operation to perform
 * @param veh_id vehicle ID to turn
 * @return the cost of this operation or an error
 */
CommandCost CmdTurnRoadVeh(DoCommandFlags flags, VehicleID veh_id)
{
	RoadVehicle *v = RoadVehicle::GetIfValid(veh_id);
	if (v == nullptr || v->IsCompanyVan()) return CMD_ERROR;

	if (!v->IsPrimaryVehicle()) return CMD_ERROR;

	CommandCost ret = CheckVehicleControlAllowed(v);
	if (ret.Failed()) return ret;

	if (v->vehstatus.Any({VehState::Stopped, VehState::Crashed}) ||
			v->overtaking != 0 ||
			HasBit(v->rvflags, RVF_SCENE_LINE_LET_IN) ||
			v->state == RVSB_WORMHOLE ||
			v->IsInDepot() ||
			v->current_order.IsType(OT_LOADING)) {
		return CMD_ERROR;
	}

	if (IsOneWayRoadTile(v->tile)) return CMD_ERROR;

	if (IsTileType(v->tile, TileType::TunnelBridge) && DirToDiagDir(v->direction) == GetTunnelBridgeDirection(v->tile)) return CMD_ERROR;

	if (flags.Test(DoCommandFlag::Execute)) {
		/* Ticks to reach a turning spot, ignoring other vehicles: the drive that took 180 ticks at stock pace. */
		v->reverse_ctr = DriveTicks(VehicleType::Road, 180);
		_road_veh_turn_stats.buttons++;

		/* Unbunching data is no longer valid. */
		v->ResetDepotUnbunching();
	}

	return CommandCost();
}


void RoadVehicle::MarkDirty()
{
	for (RoadVehicle *v = this; v != nullptr; v = v->Next()) {
		v->colourmap = PAL_NONE;
		v->InvalidateImageCache();
		v->UpdateViewport(true, false);
	}
	this->CargoChanged();
}

void RoadVehicle::UpdateDeltaXY()
{
	/* Set common defaults. */
	this->bounds = {{-1, -1, 0}, {3, 3, 6}, {}};

	if (!IsDiagonalDirection(this->direction)) {
		static const DiagDirectionIndexArray<Point> _sign_table{{{
			/* x, y */
			{-1, -1}, // Direction::N
			{-1,  1}, // Direction::E
			{ 1,  1}, // Direction::S
			{ 1, -1}, // Direction::W
		}}};

		int half_shorten = (VEHICLE_LENGTH - this->gcache.cached_veh_length) / 2;

		/* For all straight directions, move the bound box to the centre of the vehicle, but keep the size. */
		this->bounds.offset.x -= half_shorten * _sign_table[DirToDiagDir(this->direction)].x;
		this->bounds.offset.y -= half_shorten * _sign_table[DirToDiagDir(this->direction)].y;
	} else {
		/* Unlike trains, road vehicles do not have their offsets moved to the centre. */
		switch (this->direction) {
				/* Shorten southern corner of the bounding box according the vehicle length. */
			case Direction::NE:
				this->bounds.origin.x = -3;
				this->bounds.extent.x = this->gcache.cached_veh_length;
				this->bounds.offset.x = 1;
				break;

			case Direction::NW:
				this->bounds.origin.y = -3;
				this->bounds.extent.y = this->gcache.cached_veh_length;
				this->bounds.offset.y = 1;
				break;

				/* Move northern corner of the bounding box down according to vehicle length. */
			case Direction::SW:
				this->bounds.origin.x = -3 + (VEHICLE_LENGTH - this->gcache.cached_veh_length);
				this->bounds.extent.x = this->gcache.cached_veh_length;
				this->bounds.offset.x = 1 - (VEHICLE_LENGTH - this->gcache.cached_veh_length);
				break;

			case Direction::SE:
				this->bounds.origin.y = -3 + (VEHICLE_LENGTH - this->gcache.cached_veh_length);
				this->bounds.extent.y = this->gcache.cached_veh_length;
				this->bounds.offset.y = 1 - (VEHICLE_LENGTH - this->gcache.cached_veh_length);
				break;

			default:
				NOT_REACHED();
		}
	}
	ShiftLayByBounds(this->bounds, this->bay_shift, this->x_pos, this->y_pos);
	this->bounds.origin.x += this->peel_drift.x;
	this->bounds.origin.y += this->peel_drift.y;
}

static int StraightRoadLaneAcross(DiagDirection dir);

/** How far a road vehicle part is drawn drifted across a long peel's taper. */
static LayByShift GetPeelDrift(const RoadVehicle *part)
{
	if (part->state > RVSB_TRACKDIR_MASK || RoadTypeIsTram(part->roadtype)) return {};
	const Trackdir trackdir = static_cast<Trackdir>(part->state);
	if (IsReversingRoadTrackdir(trackdir)) return {};
	const Point drift = MotorwayPeelDrift(part->tile, part->x_pos, part->y_pos, !IsDiagonalTrackdir(trackdir), &StraightRoadLaneAcross);
	return {static_cast<int8_t>(drift.x), static_cast<int8_t>(drift.y)};
}

/**
 * Moves the drawn sprite and its sort box into a lay-by or out of it, or across a long peel's taper.
 * @return Whether the drawn place moved, so the viewport must update even with the same sprite.
 */
bool RoadVehicle::UpdateBayShift()
{
	const LayByShift shift = GetLayByShift(this);
	const LayByShift drift = GetPeelDrift(this);
	if (shift == this->bay_shift && drift == this->peel_drift) return false;
	this->bay_shift = shift;
	this->peel_drift = drift;
	this->UpdateDeltaXY();
	return true;
}

/**
 * Calculates the maximum speed of the vehicle, taking into account speed reductions following critical breakdowns
 * @return Maximum speed of the vehicle.
 */
int RoadVehicle::GetEffectiveMaxSpeed() const
{
	int max_speed = this->vcache.cached_max_speed;

	if (this->critical_breakdown_count == 0) return max_speed;

	for (uint i = 0; i < this->critical_breakdown_count; i++) {
		max_speed = std::min(max_speed - (max_speed / 3) + 1, max_speed);
	}

	/* clamp speed to be no less than lower of 5mph and 1/8 of base speed */
	return std::max<uint16_t>(max_speed, std::min<uint16_t>(10, (this->vcache.cached_max_speed + 7) >> 3));
}

/**
 * Calculates the maximum speed of the vehicle under its current conditions.
 * @return Maximum speed of the vehicle.
 */
inline int RoadVehicle::GetCurrentMaxSpeed() const
{
	int max_speed = std::min<int>(this->GetEffectiveMaxSpeed(), this->gcache.cached_max_track_speed);

	/* Limit speed to 50% while reversing, 7/8 in curves (DESIGN.md Curves and slopes). */
	for (const RoadVehicle *u = this; u != nullptr; u = u->Next()) {
		if (_settings_game.vehicle.roadveh_acceleration_model == AccelerationModel::Realistic) {
			if (this->state <= RVSB_TRACKDIR_MASK && IsReversingRoadTrackdir((Trackdir)this->state)) {
				max_speed = std::min(max_speed, this->gcache.cached_max_track_speed / 2);
			} else if (const uint junction_turn = JunctionTurnAngle(u); junction_turn != 0) {
				/* A junction's turn bends at least as a corner does, a 135 degree one harder. */
				if (_settings_game.vehicle.slow_road_vehicles_in_curves) {
					max_speed = std::min(max_speed, this->gcache.cached_max_track_speed * (junction_turn > 90 ? 5 : 7) / 8);
				}
			} else if (!IsDiagonalDirection(u->direction)) {
				// Are we in a curve and should slow down?
				if (_settings_game.vehicle.slow_road_vehicles_in_curves && !IsMotorwayPeelTurn(u->tile) && !IsHalfPieceRunDriveState(u) && !IsBendingOffHalfPiece(u)) {
					max_speed = std::min(max_speed, this->gcache.cached_max_track_speed * 7 / 8);
				}
			}
		}

		/* Vehicle is on the middle part of a bridge. */
		if (u->state == RVSB_WORMHOLE && !u->vehstatus.Test(VehState::Hidden)) {
			max_speed = std::min(max_speed, GetBridgeSpec(GetBridgeType(u->tile))->speed * 2);
		}
	}

	return std::min(max_speed, this->current_order.GetMaxSpeed() * 2);
}

/**
 * Delete last vehicle of a chain road vehicles.
 * @param v First roadvehicle.
 */
static void DeleteLastRoadVeh(RoadVehicle *v)
{
	RoadVehicle *first = v->First();
	Vehicle *u = v;
	for (; v->Next() != nullptr; v = v->Next()) u = v;
	u->SetNext(nullptr);
	v->last_station_visited = first->last_station_visited; // for PreDestructor

	delete v;
}

static void RoadVehSetRandomDirection(RoadVehicle *v)
{
	static const DirDiff delta[] = {
		DirDiff::Left45, DirDiff::Same, DirDiff::Same, DirDiff::Right45
	};

	do {
		uint32_t r = Random();

		v->direction = ChangeDir(v->direction, delta[r & 3]);
		v->UpdateViewport(true, true);
	} while ((v = v->Next()) != nullptr);
}

/**
 * Road vehicle chain has crashed.
 * @param v First roadvehicle.
 * @return whether the chain still exists.
 */
static bool RoadVehIsCrashed(RoadVehicle *v)
{
	v->crashed_ctr++;
	if (v->crashed_ctr == 2) {
		CreateEffectVehicleRel(v, 4, 4, 8, EV_EXPLOSION_LARGE);
	} else if (v->crashed_ctr <= 45) {
		if ((v->tick_counter & 7) == 0) RoadVehSetRandomDirection(v);
	} else if (v->crashed_ctr >= 2220 && !(v->tick_counter & 0x1F)) {
		bool ret = v->Next() != nullptr;
		DeleteLastRoadVeh(v);
		return ret;
	}

	return true;
}

uint RoadVehicle::Crash(bool flooded)
{
	uint victims = this->GroundVehicleBase::Crash(flooded);
	if (this->IsFrontEngine()) {
		victims += 1; // driver

		/* If we're in a drive through road stop we ought to leave it */
		if (IsInsideMM(this->state, RVSB_IN_DT_ROAD_STOP, RVSB_IN_DT_ROAD_STOP_END)) {
			RoadStop::GetByTile(this->tile, GetRoadStopType(this->tile))->Leave(this);
			this->state &= RVSB_ROAD_STOP_TRACKDIR_MASK;
		}
	}
	this->crashed_ctr = flooded ? 2000 : 1; // max 2220, disappear pretty fast when flooded
	return victims;
}

static void RoadVehCrash(RoadVehicle *v)
{
	uint victims = v->Crash();

	AI::NewEvent(v->owner, new ScriptEventVehicleCrashed(v->index, v->tile, ScriptEventVehicleCrashed::CRASH_RV_LEVEL_CROSSING, victims, v->owner));
	Game::NewEvent(new ScriptEventVehicleCrashed(v->index, v->tile, ScriptEventVehicleCrashed::CRASH_RV_LEVEL_CROSSING, victims, v->owner));

	EncodedString headline = (victims == 1)
		? GetEncodedString(STR_NEWS_ROAD_VEHICLE_CRASH_DRIVER)
		: GetEncodedString(STR_NEWS_ROAD_VEHICLE_CRASH, victims);
	NewsType newstype = v->owner == _local_company ? NewsType::Accident : NewsType::AccidentOther;

	AddTileNewsItem(std::move(headline), newstype, v->tile);

	ModifyStationRatingAround(v->tile, v->owner, -160, 22);
	if (_settings_client.sound.disaster) SndPlayVehicleFx(SND_12_EXPLOSION, v);
}

static bool RoadVehCheckTrainCrash(RoadVehicle *v)
{
	if (!HasBit(v->rvflags, RVF_ON_LEVEL_CROSSING)) return false;
	if (_roadtypes_non_train_colliding.Test(v->roadtype)) return false;

	bool still_on_level_crossing = false;

	for (RoadVehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->state == RVSB_WORMHOLE) continue;

		TileIndex tile = u->tile;

		if (!IsLevelCrossingTile(tile)) continue;

		still_on_level_crossing = true;

		bool crashed = false;
		for (const Vehicle *t : VehiclesNearTileXY(v->x_pos, v->y_pos, 4, VehicleType::Train)) {
			if (abs(t->z_pos - u->z_pos) <= 6) crashed = true;
		}

		/* A train never hits a van (DESIGN.md Drivers and company vans). */
		if (crashed && !v->IsCompanyVan()) {
			RoadVehCrash(v);
			return true;
		}
	}

	if (!still_on_level_crossing) {
		ClrBit(v->rvflags, RVF_ON_LEVEL_CROSSING);
	}

	return false;
}

TileIndex RoadVehicle::GetOrderStationLocation(StationID station)
{
	if (station == this->last_station_visited) this->last_station_visited = StationID::Invalid();

	const Station *st = Station::Get(station);
	if (!CanVehicleUseStation(this, st)) {
		/* There is no stop left at the station, so don't even TRY to go there */
		this->IncrementRealOrderIndex();
		return {};
	}

	return st->xy;
}

static void StartRoadVehSound(const RoadVehicle *v)
{
	if (!PlayVehicleSound(v, VSE_START)) {
		SoundID s = RoadVehInfo(v->engine_type)->sfx;
		if (s == SND_19_DEPARTURE_OLD_RV_1 && (v->tick_counter & 3) == 0) {
			s = SND_1A_DEPARTURE_OLD_RV_2;
		}
		SndPlayVehicleFx(s, v);
	}
}

struct RoadVehFindData {
	int x;
	int y;
	const RoadVehicle *veh;
	RoadVehicle *best;
	uint best_diff;
	Direction dir;
	RoadTypeCollisionMode collision_mode;
	LayByCaller caller;
	bool on_piece;
};

static void FindClosestBlockingRoadVeh(RoadVehicle *v, RoadVehFindData *rvf)
{
	static constexpr DirectionIndexArray<int8_t> dist_x{-4, -8, -4, -1, 4, 8, 4, 1};
	static constexpr DirectionIndexArray<int8_t> dist_y{-4, -1, 4, 8, 4, 1, -4, -8};
	/* Along a piece a vehicle faces a corner direction for good, so it looks as far ahead as on a straight road. */
	static constexpr DirectionIndexArray<int8_t> piece_dist_x{-6, -8, -6, -1, 6, 8, 6, 1};
	static constexpr DirectionIndexArray<int8_t> piece_dist_y{-6, -1, 6, 8, 6, 1, -6, -8};

	int x_diff = v->x_pos - rvf->x;
	int y_diff = v->y_pos - rvf->y;

	/* Not a close Road vehicle when it's not a road vehicle, in the depot, or ourself. */
	if (v->IsInDepot() || rvf->veh->First() == v->First()) return;

	if (!_collision_mode_roadtypes[rvf->collision_mode].Test(v->roadtype)) return;

	/* Not close when at a different height or when going in a different direction. */
	if (abs(v->z_pos - rvf->veh->z_pos) >= 6 || v->direction != rvf->dir) return;

	/* We 'return' the closest vehicle, in distance and then VehicleID as tie-breaker. */
	uint diff = abs(x_diff) + abs(y_diff);
	if (diff > rvf->best_diff || (diff == rvf->best_diff && v->index > rvf->best->index)) return;

	auto IsCloseOnAxis = [](int dist, int diff) {
		if (dist < 0) return diff > dist && diff <= 0;
		return diff < dist && diff >= 0;
	};

	const DirectionIndexArray<int8_t> &reach_x = rvf->on_piece ? piece_dist_x : dist_x;
	const DirectionIndexArray<int8_t> &reach_y = rvf->on_piece ? piece_dist_y : dist_y;
	if (IsCloseOnAxis(reach_x[v->direction], x_diff) && IsCloseOnAxis(reach_y[v->direction], y_diff)) {
		/* A vehicle standing in a lay-by is clear of the lane, so only vehicles calling there queue behind it. */
		const RoadVehicle *other = v->First();
		if (other->layby_station != StationID::Invalid() && IsLayByTile(other->tile) && rvf->caller.Passes(other)) return;
		rvf->best = v;
		rvf->best_diff = diff;
	}
}

/** Ticks a road vehicle stands blocked before it drives through the one ahead, as stock. */
static constexpr uint16_t ROAD_BLOCKED_BACKSTOP_TICKS = 1480;

/**
 * Blocked retries a road vehicle makes in @p ticks standing. It retries a step only once it regains speed. On the original
 * model that takes VEHICLE_SPEED_UP_DIVISOR times the stock ticks. On the realistic model its kick-off speed retries each tick.
 */
uint16_t RoadBlockedRetries(uint16_t ticks)
{
	if (_settings_game.vehicle.roadveh_acceleration_model != AccelerationModel::Original) return ticks;
	return ticks / VEHICLE_SPEED_UP_DIVISOR;
}

/**
 * Whether front @p v drives in a light's queue: on a lit tile, toward a lit junction scene's stop line on its tile, or
 * toward a lit tile's edge. A turn its owner asked for waits there with it, behind the vehicles held ahead.
 */
static bool InRoadLightQueue(const RoadVehicle *v)
{
	if (IsRoadLightTile(v->tile)) return true;
	const std::optional<Trackdir> td = PartTrackdir(v);
	if (!td.has_value() || IsReversingRoadTrackdir(*td)) return false;
	const DiagDirection heading = TrackdirToExitdir(*td);
	if (SceneHoldLineOn(v->tile, heading).has_value()) return true;
	const TileIndex next = TileBeside(v->tile, heading);
	return next != INVALID_TILE && RoadLightStopAt(next, heading).has_value();
}

/**
 * Whether no part of front @p v stands on a lit tile or heads into one behind the front, so it waits in a queue, not
 * inside a junction, where its blocked backstop must still break a jam between two lights' queues.
 */
static bool ClearOfLitTiles(const RoadVehicle *v)
{
	if (HasBit(v->rvflags, RVF_SCENE_LINE_LET_IN)) return false;
	for (const RoadVehicle *u = v; u != nullptr; u = u->Next()) {
		if (IsRoadLightTile(u->tile)) return false;
		if (u == v || u->tile == v->tile) continue;
		const std::optional<Trackdir> td = PartTrackdir(u);
		if (!td.has_value() || IsReversingRoadTrackdir(*td)) continue;
		const TileIndex next = TileBeside(u->tile, TrackdirToExitdir(*td));
		if (next != INVALID_TILE && IsRoadLightTile(next)) return false;
	}
	return true;
}

/** Whether front @p v stands held by a light, or blocked behind one so held, and neither stopped by its owner nor broken down. */
static bool HeldInLightQueue(const RoadVehicle *v)
{
	return HasBit(v->rvflags, RVF_LIGHT_HELD) && v->cur_speed == 0 && !v->vehstatus.Any({VehState::Stopped, VehState::Crashed}) && v->breakdown_ctr != 1;
}

/** Blocked retries between two reports that a vehicle holds another up (OnLineVehicleHoldsUp). */
static constexpr uint16_t HELD_UP_RETRIES = 8;

static RoadVehicle *RoadVehFindCloseTo(RoadVehicle *v, int x, int y, Direction dir, bool update_blocked_ctr = true, bool turn_start = false)
{
	RoadTypeCollisionMode collision_mode = GetRoadTypeInfo(v->roadtype)->collision_mode;
	if (collision_mode == RTCM_NONE) return nullptr;

	RoadVehicle *front = v->First();
	/* An owner's turn keeps reverse_ctr until it starts, but its first frame meets others as stock's does, or two turn on one spot. */
	if (front->reverse_ctr != 0 && !turn_start && !InRoadLightQueue(front)) return nullptr;

	RoadVehFindData rvf{x, y, v, nullptr, UINT_MAX, dir, collision_mode, LayByCaller(front), IsHalfPieceDriveState(v)};

	if (front->state == RVSB_WORMHOLE) {
		for (RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(v->tile)) {
			FindClosestBlockingRoadVeh(u, &rvf);
		}
		for (RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(GetOtherTunnelBridgeEnd(v->tile))) {
			FindClosestBlockingRoadVeh(u, &rvf);
		}
	} else {
		for (RoadVehicle *u : VehiclesNearTileXY<VehicleType::Road>(x, y, 8)) {
			FindClosestBlockingRoadVeh(u, &rvf);
		}
	}

	/* This code protects a roadvehicle from being blocked for ever
	 * If a road vehicle is blocked for more than ROAD_BLOCKED_BACKSTOP_TICKS, it will
	 * drive just through it. The ultimate backup-code of TTD.
	 * It can be disabled. */
	if (rvf.best_diff == UINT_MAX) {
		front->blocked_ctr = 0;
		return nullptr;
	}

	const uint16_t backstop = RoadBlockedRetries(ROAD_BLOCKED_BACKSTOP_TICKS);
	/* The light's backstop moves a front it holds, so the queue behind it never drives through it on its own. */
	if (update_blocked_ctr) {
		/* One on a level crossing drives through to clear the rails, as below. */
		if (HeldInLightQueue(rvf.best->First()) && ClearOfLitTiles(front) && !front->IsRoadVehicleOnLevelCrossing()) {
			SetBit(front->rvflags, RVF_LIGHT_HELD);
			/* Back to the parked count each held tick, so it still reads as blocked and parked (breakdowns, the counts, the
			 * light), but a front whose own hold flickers while it waits behind one inside J never lets it reach the backstop. */
			front->blocked_ctr = std::min<uint16_t>(front->blocked_ctr + 1, RoadBlockedRetries(STUCK_INSIDE_TICKS));
			return rvf.best;
		}
	}

	if (update_blocked_ctr && front->blocked_ctr == backstop) {
		_road_light_stats.backstops++;
		_road_light_stats.backstop_tiles[front->tile]++;
	}
	if (update_blocked_ctr && ++front->blocked_ctr > backstop && (!_settings_game.vehicle.roadveh_cant_quantum_tunnel)) return nullptr;

	RoadVehicle *rv = rvf.best;
	if (update_blocked_ctr && rv != nullptr) {
		const RoadVehicle *other = rv->First();
		if (other->current_order.IsType(OT_LOADING) && IsLayByTile(other->tile) && other->layby_station == StationID::Invalid() && !CallsAtLayBy(front, other->tile)) {
			_layby_stats.lane_blocks++;
		}
		if (front->blocked_ctr % HELD_UP_RETRIES == 0) OnLineVehicleHoldsUp(other, front);
	}
	if (rv != nullptr && front->IsRoadVehicleOnLevelCrossing() && (rv->First()->cur_speed == 0 || rv->First()->IsRoadVehicleStopped())) return nullptr;

	return rv;
}

/** Tell the line of the vehicle with the latest departure in the bays of the stop on @p tile that @p v waits for a bay. */
static void ReportBaysFull(const RoadVehicle *v, TileIndex tile)
{
	if (!IsBayRoadStopTile(tile)) return;
	const RoadVehicle *last = nullptr;
	StateTicks last_leaves{0};
	for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(tile)) {
		if (!u->IsFrontEngine()) continue;
		const std::optional<StateTicks> leaves = LineDepartureWaited(u);
		if (!leaves.has_value() || (last != nullptr && *leaves <= last_leaves)) continue;
		last = u;
		last_leaves = *leaves;
	}
	if (last != nullptr) OnLineVehicleHoldsUp(last, v);
}

/**
 * A road vehicle arrives at a station. If it is the first time, create a news item.
 * @param v  Road vehicle that arrived.
 * @param st Station where the road vehicle arrived.
 */
static void RoadVehArrivesAt(const RoadVehicle *v, Station *st)
{
	if (v->IsBus()) {
		/* Check if station was ever visited before */
		if (!st->had_vehicle_of_type.Test(StationVehicleType::Bus)) {
			st->had_vehicle_of_type.Set(StationVehicleType::Bus);
			AddVehicleNewsItem(
				GetEncodedString(RoadTypeIsRoad(v->roadtype) ? STR_NEWS_FIRST_BUS_ARRIVAL : STR_NEWS_FIRST_PASSENGER_TRAM_ARRIVAL, st->index),
				(v->owner == _local_company) ? NewsType::ArrivalCompany : NewsType::ArrivalOther,
				v->index,
				st->index
			);
			AI::NewEvent(v->owner, new ScriptEventStationFirstVehicle(st->index, v->index));
			Game::NewEvent(new ScriptEventStationFirstVehicle(st->index, v->index));
		}
	} else {
		/* Check if station was ever visited before */
		if (!st->had_vehicle_of_type.Test(StationVehicleType::Truck)) {
			st->had_vehicle_of_type.Set(StationVehicleType::Truck);
			AddVehicleNewsItem(
				GetEncodedString(RoadTypeIsRoad(v->roadtype) ? STR_NEWS_FIRST_TRUCK_ARRIVAL : STR_NEWS_FIRST_CARGO_TRAM_ARRIVAL, st->index),
				(v->owner == _local_company) ? NewsType::ArrivalCompany : NewsType::ArrivalOther,
				v->index,
				st->index
			);
			AI::NewEvent(v->owner, new ScriptEventStationFirstVehicle(st->index, v->index));
			Game::NewEvent(new ScriptEventStationFirstVehicle(st->index, v->index));
		}
	}
}

/**
 * This function looks at the vehicle and updates its speed (cur_speed
 * and subspeed) variables. Furthermore, it returns the distance that
 * the vehicle can drive this tick. #Vehicle::GetAdvanceDistance() determines
 * the distance to drive before moving a step on the map.
 * @param max_speed maximum speed as from GetCurrentMaxSpeed()
 * @return distance to drive.
 */
int RoadVehicle::UpdateSpeed(int max_speed, int stop_cap, int braking)
{
	const int subspeed_before = (this->cur_speed << 8) + this->subspeed;
	const bool over_cap = this->cur_speed > stop_cap;
	if (!over_cap) max_speed = std::min(max_speed, stop_cap);

	int advance;
	switch (_settings_game.vehicle.roadveh_acceleration_model) {
		default: NOT_REACHED();
		case AccelerationModel::Original: {
			int acceleration = this->overtaking != 0 ? 512 : 256;
			advance = this->DoUpdateSpeed({ acceleration, acceleration }, 0, max_speed, max_speed, false);
			break;
		}

		case AccelerationModel::Realistic: {
			GroundVehicleAcceleration acceleration = this->GetAcceleration();
			if (this->overtaking != 0) acceleration.acceleration += 256;
			advance = this->DoUpdateSpeed(acceleration, this->GetAccelerationStatus() == AS_BRAKE ? 0 : 4, max_speed, max_speed, false);
			break;
		}
	}
	if (!over_cap) return advance;

	/* Up to twice the braking catches a vehicle up with the cap after a stop appeared closer than it could brake for. */
	const int subspeed_after = (this->cur_speed << 8) + this->subspeed;
	const int subspeed_braked = std::min(subspeed_after, std::max(stop_cap << 8, subspeed_before - 2 * braking));
	advance += this->GetAdvanceSpeed(subspeed_braked >> 8) - this->GetAdvanceSpeed(this->cur_speed);
	this->cur_speed = subspeed_braked >> 8;
	this->subspeed = static_cast<uint8_t>(subspeed_braked);
	return advance;
}

/** The facing a road vehicle facing @p facing turns to on a step of @p dx, @p dy: at most 45 degrees toward the step's way. */
static Direction RoadVehSlideFacing(Direction facing, int dx, int dy)
{
	static const Direction _roadveh_new_dir[] = {
		Direction::N, Direction::NW, Direction::W, Direction::Invalid,
		Direction::NE, Direction::N, Direction::SW, Direction::Invalid,
		Direction::E, Direction::SE, Direction::S
	};

	dx += 1;
	dy += 1;
	if ((uint)dx > 2 || (uint)dy > 2) return facing;
	const Direction new_dir = _roadveh_new_dir[dy * 4 + dx];
	if (new_dir == facing) return facing;
	return ChangeDir(facing, LimitDirDiff(DirDifference(new_dir, facing)));
}

static Direction RoadVehGetSlidingDirection(const RoadVehicle *v, int x, int y)
{
	return RoadVehSlideFacing(v->direction, x - v->x_pos, y - v->y_pos);
}

struct OvertakeData {
	const RoadVehicle *u;
	const RoadVehicle *v;
	TileIndex tile;
	Trackdir trackdir;
	int tunnelbridge_min;
	int tunnelbridge_max;
	RoadTypeCollisionMode collision_mode;
};

static bool EnumFindVehBlockingOvertake(const RoadVehicle *v, const OvertakeData *od)
{
	if (v->First() == od->u || v->First() == od->v) return false;
	if (!_collision_mode_roadtypes[od->collision_mode].Test(v->roadtype)) return false;
	if (v->overtaking != 0 || v->direction != od->v->direction) return true;

	/* Check if other vehicle is behind */
	switch (DirToDiagDir(v->direction)) {
		case DiagDirection::NE:
			if (v->x_pos > od->v->x_pos) return false;
			break;
		case DiagDirection::SE:
			if (v->y_pos < od->v->y_pos) return false;
			break;
		case DiagDirection::SW:
			if (v->x_pos < od->v->x_pos) return false;
			break;
		case DiagDirection::NW:
			if (v->y_pos > od->v->y_pos) return false;
			break;
		default:
			NOT_REACHED();
	}
	return true;
}

static bool EnumFindVehBlockingOvertakeTunnelBridge(const RoadVehicle *v, const OvertakeData *od)
{
	switch (DiagDirToAxis(DirToDiagDir(v->direction))) {
		case Axis::X:
			if (v->x_pos < od->tunnelbridge_min || v->x_pos > od->tunnelbridge_max) return false;
			break;
		case Axis::Y:
			if (v->y_pos < od->tunnelbridge_min || v->y_pos > od->tunnelbridge_max) return false;
			break;
		default:
			NOT_REACHED();
	}
	return EnumFindVehBlockingOvertake(v, od);
}

static bool EnumFindVehBlockingOvertakeBehind(const RoadVehicle *v, const OvertakeData *od)
{
	if (v->First() == od->u || v->First() == od->v) return false;
	if (!_collision_mode_roadtypes[od->collision_mode].Test(v->roadtype)) return false;
	if (v->overtaking != 0 && TileVirtXY(v->x_pos, v->y_pos) == od->tile) return true;
	return false;
}

static bool CheckRoadInfraUnsuitableForOvertaking(OvertakeData *od)
{
	if (!HasTileAnyRoadType(od->tile, od->v->compatible_roadtypes)) return true;
	TrackStatus ts = GetTileTrackStatus(od->tile, TransportType::Road, ((od->v->roadtype + 1) << 8) | to_underlying(GetRoadTramType(od->v->roadtype)));
	TrackBits trackbits = TrackdirBitsToTrackBits(ts.trackdirs);

	/* Track does not continue along overtaking direction || levelcrossing is barred */
	if (!HasBit(ts.trackdirs, od->trackdir) || (ts.signals != TRACKDIR_BIT_NONE)) return true;
	/* A vehicle overtaking through a lit crossing would ask the light for the lane it is not in. */
	if (IsRoadLightTile(od->tile)) return true;
	/* Track has junction */
	if (trackbits & ~TRACK_BIT_CROSS) {
		RoadCachedOneWayState rcows = GetRoadCachedOneWayState(od->tile);
		/* Traffic leaving or joining at a fast-lane junction crosses the overtaking lane. */
		if (rcows == RCOWS_SIDE_JUNCTION_FAR || rcows == RCOWS_SIDE_JUNCTION_FAR_NO_EXIT) return true;
		if (rcows == RCOWS_SIDE_JUNCTION) {
			const RoadVehPathCache *pc = od->v->cached_path.get();
			if (pc != nullptr && !pc->empty() && pc->front_tile() == od->tile && !IsStraightRoadTrackdir(pc->front_td())) {
				/* cached path indicates that we are turning here, do not overtake */
				return true;
			}
		} else {
			return rcows == RCOWS_NORMAL || rcows == RCOWS_NO_ACCESS;
		}
	}

	return false;
}

/**
 * Check if overtaking is possible on a piece of track
 *
 * @param od Information about the tile and the involved vehicles
 * @return true if we have to abort overtaking
 */
static bool CheckRoadBlockedForOvertaking(const OvertakeData *od)
{
	/* Are there more vehicles on the tile except the two vehicles involved in overtaking */
	return HasVehicleOnTile<VehicleType::Road>(od->tile, [&](const RoadVehicle *v) {
		return EnumFindVehBlockingOvertake(v, od);
	});
}

/**
 * Check if overtaking is possible on a piece of track
 *
 * @param od Information about the tile and the involved vehicles
 * @return true if we have to abort overtaking
 */
static bool IsNonOvertakingStationTile(TileIndex tile, DiagDirection diag_dir)
{
	if (!IsTileType(tile, TileType::Station) || IsRoadWaypoint(tile)) return false;
	if (!IsDriveThroughStopTile(tile)) return true;
	const DiagDirectionIndexArray<DisallowedRoadDirections> diagdir_to_drd = { DRD_NORTHBOUND, DRD_NORTHBOUND, DRD_SOUTHBOUND, DRD_SOUTHBOUND };
	return GetDriveThroughStopDisallowedRoadDirections(tile) != diagdir_to_drd[diag_dir];
}

inline bool IsValidRoadVehStateForOvertake(const RoadVehicle *v)
{
	if (v->state == RVSB_IN_DEPOT) return false;
	if (v->state < TRACKDIR_END && !(IsValidTrackdir((Trackdir)v->state) && IsDiagonalTrackdir((Trackdir)v->state))) return false;
	return true;
}

static bool CheckTunnelBridgeBlockedForOvertaking(OvertakeData *od, TileIndex behind_end, TileIndex ahead_end, TileIndex pos, int ahead_extent, int behind_extent)
{
	switch (DirToDiagDir(od->v->direction)) {
		case DiagDirection::NE:
			od->tunnelbridge_min = (TileX(pos) - ahead_extent) * TILE_SIZE;
			od->tunnelbridge_max = ((TileX(pos) + behind_extent) * TILE_SIZE) + TILE_UNIT_MASK;
			break;
		case DiagDirection::SE:
			od->tunnelbridge_min = (TileY(pos) - behind_extent) * TILE_SIZE;
			od->tunnelbridge_max = ((TileY(pos) + ahead_extent) * TILE_SIZE) + TILE_UNIT_MASK;
			break;
		case DiagDirection::SW:
			od->tunnelbridge_min = (TileX(pos) - behind_extent) * TILE_SIZE;
			od->tunnelbridge_max = ((TileX(pos) + ahead_extent) * TILE_SIZE) + TILE_UNIT_MASK;
			break;
		case DiagDirection::NW:
			od->tunnelbridge_min = (TileY(pos) - ahead_extent) * TILE_SIZE;
			od->tunnelbridge_max = ((TileY(pos) + behind_extent) * TILE_SIZE) + TILE_UNIT_MASK;
			break;
		default:
			NOT_REACHED();
	}

	auto handler = [&](const RoadVehicle *v) {
		return EnumFindVehBlockingOvertakeTunnelBridge(v, od);
	};
	if (HasVehicleOnTile<VehicleType::Road>(behind_end, handler)) return true;
	if (HasVehicleOnTile<VehicleType::Road>(ahead_end, handler)) return true;
	return false;
}

/**
 * The way a run of half-tile pieces goes on across the tile edge ahead of a piece's way,
 * and keeps its direction of travel.
 * @param tile A tile with half-tile pieces.
 * @param td The way driven on @p tile.
 * @param[out] next The tile ahead.
 * @return The way on @p next, or INVALID_TRACKDIR where no piece there goes on straight.
 */
static Trackdir HalfPieceRunAhead(TileIndex tile, Trackdir td, TileIndex &next)
{
	const DiagDirection exit = TrackdirToExitdir(td);
	next = TileAddByDiagDir(tile, exit);
	if (!IsValidTile(next) || !IsRoadHalfPieceTile(next)) return INVALID_TRACKDIR;
	const TrackBits meeting = GetRoadHalfPieces(next) & RoadHalfPiecesMeeting(DiagDirToRoadBits(ReverseDiagDir(exit)));
	if (meeting == TRACK_BIT_NONE) return INVALID_TRACKDIR;
	const Trackdir next_td = TrackEnterdirToTrackdir(FindFirstTrack(meeting), exit);
	if (TrackdirToDirection(next_td) != TrackdirToDirection(td)) return INVALID_TRACKDIR;
	return next_td;
}

static bool MoveHalfPieceFramesAcross(RoadVehicle *v, uint8_t overtaking, bool apply);

/** Whether a light's tile lies within @p radius tiles of @p tile along both axes, on an axis @p ahead moves along only on the side it points to. */
static bool RoadLightWithin(TileIndex tile, uint radius, TileIndexDiffC ahead = {0, 0})
{
	if (_road_lights.empty()) return false;
	auto low = [radius](uint at, int16_t way) { return way > 0 ? at : at - std::min(at, radius); };
	auto high = [radius](uint at, int16_t way, uint max) { return way < 0 ? at : std::min(at + radius, max); };
	const uint x_min = low(TileX(tile), ahead.x);
	const uint x_max = high(TileX(tile), ahead.x, Map::MaxX());
	const uint y_max = high(TileY(tile), ahead.y, Map::MaxY());
	for (uint row = low(TileY(tile), ahead.y); row <= y_max; row++) {
		const auto it = _road_lights.lower_bound(TileXY(x_min, row));
		if (it != _road_lights.end() && it->first <= TileXY(x_max, row)) return true;
	}
	return false;
}

/** The road trackdirs of @p tile that road vehicle @p v may drive, by its own road type. */
static TrackStatus RoadVehTrackStatus(const RoadVehicle *v, TileIndex tile)
{
	return GetTileTrackStatus(tile, TransportType::Road, ((v->roadtype + 1) << 8) | to_underlying(GetRoadTramType(v->roadtype)));
}

/** Whether the run of an overtake on @p tile meets a turn there: a bend, or a junction it may turn at. */
static bool OvertakeRunTurns(const RoadVehicle *v, TileIndex tile, Trackdir trackdir)
{
	const TrackStatus ts = RoadVehTrackStatus(v, tile);
	if (!HasBit(ts.trackdirs, trackdir)) return true;
	return IsNormalRoadTile(tile) && GetAllRoadBits(tile).Count() >= 3;
}

/**
 * Whether front @p v must not start overtaking @p u, as the overtake could still run when it asks a light, which refuses
 * an overtaker in the oncoming lane for good (DESIGN.md Diagonal roads). The run is the distance before the timeout lets
 * it end. A lit tile on it or one tile past it, where an arm's scene line or the junction before J stands, refuses, and
 * so does a light near a turn on it, where it drives on until a straight or asks before J.
 */
static bool OvertakeNearsLight(const RoadVehicle *v, const RoadVehicle *u)
{
	if (HasBit(v->rvflags, RVF_LIGHT_HELD) || HasBit(u->First()->rvflags, RVF_LIGHT_HELD)) return true;
	if (_road_lights.empty()) return false;
	const uint threshold = v->GetOvertakingCounterThreshold();
	const uint start_ctr = (u->cur_speed == 0 || u->IsRoadVehicleStopped()) ? RV_OVERTAKE_TIMEOUT / 2 : 0;
	const int run = threshold - std::min(start_ctr, threshold);
	const int tile_size = TILE_SIZE;
	/* A piece run bends with its pieces, so it takes the box ahead of v, a tile past the run. */
	if (IsHalfPieceDriveState(v) || !IsDiagonalDirection(v->direction)) return RoadLightWithin(v->tile, CeilDiv(run, tile_size) + 1, TileIndexDiffCByDir(v->direction));

	const DiagDirection dir = DirToDiagDir(v->direction);
	const Trackdir trackdir = DiagDirToDiagTrackdir(dir);
	const int along = ((DiagDirToAxis(dir) == Axis::X) ? v->x_pos : v->y_pos) & 0xF;
	const int done = (dir == DiagDirection::SW || dir == DiagDirection::SE) ? along : tile_size - 1 - along;
	/* Pixels of the run past the tile v stands on, and the last tile ahead it reaches. */
	const int run_past = run - (tile_size - done);
	const int run_tiles = run_past > 0 ? CeilDiv(run_past, tile_size) : 0;
	TileIndex tile = v->tile;
	int ahead = 0;
	if (v->state == RVSB_WORMHOLE) {
		/* Inside a tunnel or bridge the walk starts at its exit, as far ahead as v stands from it. */
		const TileIndex other_end = GetOtherTunnelBridgeEnd(v->tile);
		const TileIndex exit = GetTunnelBridgeDirection(v->tile) == dir ? other_end : v->tile;
		ahead = DistanceManhattan(TileVirtXY(v->x_pos, v->y_pos), exit);
		tile = exit;
	}
	for (; ahead <= run_tiles + 1; ahead++) {
		if (IsRoadLightTile(tile)) return true;
		if (ahead <= run_tiles && OvertakeRunTurns(v, tile, trackdir)) return RoadLightWithin(tile, 3);
		if (IsTileType(tile, TileType::TunnelBridge) && GetTunnelBridgeDirection(tile) == dir) {
			const TileIndex other_end = GetOtherTunnelBridgeEnd(tile);
			ahead += DistanceManhattan(tile, other_end) - 1;
			tile = other_end;
			continue;
		}
		const TileIndex next = TileBeside(tile, dir);
		if (next == INVALID_TILE) return false;
		tile = next;
	}
	return false;
}

/**
 * Whether a piece tile on an overtaking run lets the overtaking vehicle drive @p td there with nothing in its way.
 */
static bool HalfPieceTileOpenForOvertaking(const OvertakeData &od, TileIndex tile, Trackdir td)
{
	/* Traffic turns across a junction tile, so as at a stock junction nobody overtakes there. */
	if (!HasTileAnyRoadType(tile, od.v->compatible_roadtypes) || IsRoadLightTile(tile) || IsRoadHalfPieceJunctionTile(tile)) return false;
	const TrackStatus ts = RoadVehTrackStatus(od.v, tile);
	if (!HasBit(ts.trackdirs, td)) return false;
	/* A pair's other piece is the other carriageway. On a carriageway past the vehicle's own tile, all traffic runs
	 * its way. */
	const bool pair = IsRoadHalfPiecePairTile(tile);
	if (tile != od.v->tile && GetRoadHalfPieceOneWayTrackdirs(tile).has_value()) return true;
	const Track track = TrackdirToTrack(td);
	return !HasVehicleOnTile<VehicleType::Road>(tile, [&](const RoadVehicle *w) {
		if (pair && w->state <= RVSB_TRACKDIR_MASK && TrackdirToTrack(static_cast<Trackdir>(w->state)) != track) return false;
		return EnumFindVehBlockingOvertake(w, &od);
	});
}

/**
 * Overtaking along a run of half-tile pieces (DESIGN.md Diagonal roads), in the lane of the way back. The run must
 * go on straight for the length checked, with nothing in the way on two-way pieces and nothing overtaking just
 * behind.
 * @param v The vehicle wanting to overtake, wholly on pieces.
 * @param u The vehicle ahead of it.
 */
static void RoadVehCheckOvertakeHalfPiece(RoadVehicle *v, RoadVehicle *u)
{
	if (v->direction == ReverseDir(u->Last()->direction)) return;
	if (!_settings_game.vehicle.roadveh_articulated_overtaking && v->HasArticulatedPart()) return;
	if (v->breakdown_ctr != 0 || v->GetOvertakingCounterThreshold() > 255) return;
	for (const RoadVehicle *w = v; w != nullptr; w = w->Next()) {
		if (w->direction != v->direction || !IsHalfPieceDriveState(w)) return;
	}

	const int u_speed = (_settings_game.vehicle.roadveh_acceleration_model == AccelerationModel::Original || u->GetAcceleration().acceleration > 0) ? u->GetCurrentMaxSpeed() : u->cur_speed;
	if (u_speed >= v->GetCurrentMaxSpeed() && !u->vehstatus.Test(VehState::Stopped) && u->cur_speed != 0) return;

	OvertakeData od{};
	od.v = v;
	od.u = u;
	od.collision_mode = GetRoadTypeInfo(v->roadtype)->collision_mode;

	/* A piece holds 5 to 11 frames, so a run covers about 8 units a tile. */
	TileIndex tile = v->tile;
	Trackdir td = static_cast<Trackdir>(v->state);
	for (int tile_count = 2 + CeilDiv(v->gcache.cached_total_length, 8); tile_count > 0; tile_count--) {
		od.tile = tile;
		od.trackdir = td;
		if (!HalfPieceTileOpenForOvertaking(od, tile, td)) return;
		if (tile_count == 1) break;
		TileIndex next;
		td = HalfPieceRunAhead(tile, td, next);
		if (td == INVALID_TRACKDIR) return;
		tile = next;
	}

	for (const RoadVehicle *w = v->Next(); w != nullptr; w = w->Next()) {
		if (w->tile == w->Previous()->tile) continue;
		od.tile = w->tile;
		od.trackdir = static_cast<Trackdir>(w->state);
		if (!HalfPieceTileOpenForOvertaking(od, w->tile, od.trackdir)) return;
	}

	const RoadVehicle *last = v->Last();
	od.tile = TileAddByDiagDir(last->tile, TrackdirToExitdir(ReverseTrackdir(static_cast<Trackdir>(last->state))));
	if (IsValidTile(od.tile) && HasVehicleOnTile<VehicleType::Road>(od.tile, [&](const RoadVehicle *w) { return EnumFindVehBlockingOvertakeBehind(w, &od); })) return;

	if (!MoveHalfPieceFramesAcross(v, RVSB_DRIVE_SIDE, false)) return;
	if (OvertakeNearsLight(v, u)) return;

	/* When the vehicle in front is stopped, the overtake gets only half the time it gets when that vehicle is moving. */
	v->overtaking_ctr = (u->cur_speed == 0 || u->IsRoadVehicleStopped()) ? RV_OVERTAKE_TIMEOUT / 2 : 0;
	v->SetRoadVehicleOvertaking(RVSB_DRIVE_SIDE);
}

static void RoadVehCheckOvertake(RoadVehicle *v, RoadVehicle *u)
{
	/* Trams can't overtake other trams */
	if (RoadTypeIsTram(v->roadtype)) return;
	/* A front a light let in drives the lane it was let in by (LockScenePlan). */
	if (HasBit(v->rvflags, RVF_SCENE_LINE_LET_IN)) return;

	if (v->IsCompanyVan() && PeepVanKeepsLane(v)) return;

	if (IsHalfPieceDriveState(v)) {
		RoadVehCheckOvertakeHalfPiece(v, u);
		return;
	}

	/* Other vehicle is facing the opposite direction || direction is not a diagonal direction */
	if (v->direction == ReverseDir(u->Last()->direction) || !IsDiagonalDirection(v->direction)) return;

	if (!IsValidRoadVehStateForOvertake(v)) return;

	/* Don't overtake in stations */
	if (IsNonOvertakingStationTile(u->tile, DirToDiagDir(u->direction))) return;

	/* If not permitted, articulated road vehicles can't overtake anything. */
	if (!_settings_game.vehicle.roadveh_articulated_overtaking && v->HasArticulatedPart()) return;

	/* Don't overtake if the vehicle is broken or about to break down */
	if (v->breakdown_ctr != 0) return;

	/* Vehicles chain is too long to overtake */
	if (v->GetOvertakingCounterThreshold() > 255) return;

	for (RoadVehicle *w = v; w != nullptr; w = w->Next()) {
		if (!IsValidRoadVehStateForOvertake(w)) return;

		/* Don't overtake in stations */
		if (IsNonOvertakingStationTile(w->tile, DirToDiagDir(w->direction))) return;

		/* Don't overtake if vehicle parts not all in same direction */
		if (w->direction != v->direction) return;

		/* Check if vehicle is in a road stop, depot, or not on a straight road */
		if ((w->state >= RVSB_IN_ROAD_STOP || !IsStraightRoadTrackdir((Trackdir)(w->state & RVSB_TRACKDIR_MASK))) &&
				!IsInsideMM(w->state, RVSB_IN_DT_ROAD_STOP, RVSB_IN_DT_ROAD_STOP_END) && w->state != RVSB_WORMHOLE) {
			return;
		}
	}

	/* Can't overtake a vehicle that is moving faster than us. If the vehicle in front is
	 * accelerating, take the maximum speed for the comparison, else the current speed.
	 * Original acceleration always accelerates, so always use the maximum speed. */
	int u_speed = (_settings_game.vehicle.roadveh_acceleration_model == AccelerationModel::Original || u->GetAcceleration().acceleration > 0) ? u->GetCurrentMaxSpeed() : u->cur_speed;
	if (u_speed >= v->GetCurrentMaxSpeed() &&
			!u->vehstatus.Test(VehState::Stopped) &&
			u->cur_speed != 0) {
		return;
	}

	OvertakeData od;
	od.v = v;
	od.u = u;
	od.trackdir = DiagDirToDiagTrackdir(DirToDiagDir(v->direction));
	od.collision_mode = GetRoadTypeInfo(v->roadtype)->collision_mode;

	/* Are the current and the next tile suitable for overtaking?
	 *  - Does the track continue along od.trackdir
	 *  - No junctions
	 *  - No barred levelcrossing
	 *  - No other vehicles in the way
	 */
	int tile_count = 1 + CeilDiv(v->gcache.cached_total_length, TILE_SIZE);
	TileIndex check_tile = v->tile;
	DiagDirection dir = DirToDiagDir(v->direction);
	TileIndexDiff check_tile_diff = TileOffsByDiagDir(DirToDiagDir(v->direction));
	TileIndex behind_check_tile = v->tile - check_tile_diff;

	int tile_offset = ((DiagDirToAxis(DirToDiagDir(v->direction)) == Axis::X) ? v->x_pos : v->y_pos) & 0xF;
	int tile_ahead_margin = ((dir == DiagDirection::SE || dir == DiagDirection::SW) ? TILE_SIZE - 1 - tile_offset : tile_offset);;
	int behind_tile_count = (v->gcache.cached_total_length + tile_ahead_margin) / TILE_SIZE;

	if (IsTileType(check_tile, TileType::TunnelBridge)) {
		TileIndex behind_end = GetOtherTunnelBridgeEnd(check_tile);
		if (IsBridgeTile(check_tile) && (IsRoadCustomBridgeHeadTile(check_tile) || IsRoadCustomBridgeHeadTile(behind_end))) return;
		if (GetTunnelBridgeDirection(check_tile) == dir) std::swap(check_tile, behind_end);
		TileIndex veh_tile = TileVirtXY(v->x_pos, v->y_pos);
		bool one_way = GetRoadCachedOneWayState(check_tile) != RCOWS_NORMAL;
		if (CheckTunnelBridgeBlockedForOvertaking(&od, behind_end, check_tile, veh_tile, one_way ? 0 : (tile_count  - 1), behind_tile_count)) return;

		tile_count -= DistanceManhattan(check_tile, veh_tile);
		behind_tile_count -= DistanceManhattan(behind_end, veh_tile);
		check_tile += check_tile_diff;
		behind_check_tile = behind_end - check_tile_diff;
	}
	for (; tile_count > 0; tile_count--, check_tile += check_tile_diff) {
		od.tile = check_tile;
		if (CheckRoadInfraUnsuitableForOvertaking(&od)) return;
		if (IsTileType(check_tile, TileType::TunnelBridge)) {
			TileIndex ahead_end = GetOtherTunnelBridgeEnd(check_tile);
			if (IsBridgeTile(check_tile) && (IsRoadCustomBridgeHeadTile(check_tile) || IsRoadCustomBridgeHeadTile(ahead_end))) return;
			if (GetRoadCachedOneWayState(check_tile) == RCOWS_NORMAL && CheckTunnelBridgeBlockedForOvertaking(&od, check_tile, ahead_end, check_tile, tile_count - 1, 0)) return;
			tile_count -= DistanceManhattan(check_tile, ahead_end);
			check_tile = ahead_end;
			continue;
		}
		if (IsStationRoadStopTile(check_tile) && IsDriveThroughStopTile(check_tile) && GetDriveThroughStopDisallowedRoadDirections(check_tile) != DRD_NONE) {
			const RoadStop *rs = RoadStop::GetByTile(check_tile, GetRoadStopType(check_tile));
			DiagDirection dir = DirToDiagDir(v->direction);
			const RoadStop::Entry &entry = rs->GetEntry(dir);
			const RoadStop::Entry &opposite_entry = rs->GetEntry(ReverseDiagDir(dir));
			if (entry.GetOccupied() < opposite_entry.GetOccupied()) return;
			break;
		}
		if (check_tile != v->tile && GetRoadCachedOneWayState(check_tile) != RCOWS_NORMAL) {
			/* one-way road, don't worry about other vehicles */
			continue;
		}
		if (CheckRoadBlockedForOvertaking(&od)) return;
	}

	for (; behind_tile_count > 0; behind_tile_count--, behind_check_tile -= check_tile_diff) {
		od.tile = behind_check_tile;
		if (behind_tile_count == 1) {
			RoadBits rb = GetAnyRoadBits(behind_check_tile, RoadTramType::Road);
			auto check_overtake_behind = [&](const RoadVehicle *v) {
				return EnumFindVehBlockingOvertakeBehind(v, &od);
			};
			if ((rb & DiagDirToRoadBits(dir)).Any() && HasVehicleOnTile<VehicleType::Road>(behind_check_tile, check_overtake_behind)) return;
		} else {
			if (CheckRoadInfraUnsuitableForOvertaking(&od)) return;
			if (IsTileType(behind_check_tile, TileType::TunnelBridge)) {
				TileIndex behind_end = GetOtherTunnelBridgeEnd(behind_check_tile);
				if (IsBridgeTile(behind_check_tile) && (IsRoadCustomBridgeHeadTile(behind_check_tile) || IsRoadCustomBridgeHeadTile(behind_end))) return;
				if (CheckTunnelBridgeBlockedForOvertaking(&od, behind_check_tile, behind_end, behind_check_tile, 0, behind_tile_count - 1)) return;
				behind_tile_count -= DistanceManhattan(behind_check_tile, behind_end);
				check_tile = behind_end;
				continue;
			}
			if (CheckRoadBlockedForOvertaking(&od)) return;
		}
	}

	if (OvertakeNearsLight(v, od.u)) return;

	/* When the vehicle in front of us is stopped we may only take
	 * half the time to pass it than when the vehicle is moving. */
	v->overtaking_ctr = (od.u->cur_speed == 0 || od.u->IsRoadVehicleStopped()) ? RV_OVERTAKE_TIMEOUT / 2 : 0;
	v->SetRoadVehicleOvertaking(RVSB_DRIVE_SIDE);
}

static void RoadZPosAffectSpeed(RoadVehicle *v, int old_z)
{
	if (old_z == v->z_pos || _settings_game.vehicle.roadveh_acceleration_model != AccelerationModel::Original) return;

	if (old_z < v->z_pos) {
		v->cur_speed = v->cur_speed * (256 * ORIGINAL_MODEL_LOSS_DIVISOR - 12) / (256 * ORIGINAL_MODEL_LOSS_DIVISOR); // ~5% a height step at stock pace, half the stock loss (DESIGN.md Curves and slopes)
	} else {
		/* A quarter of the stock gain a height step, in subspeed, as for the loss. */
		const int gained = (v->cur_speed << 8) + v->subspeed + (2 << 8) / ORIGINAL_MODEL_LOSS_DIVISOR;
		if ((gained >> 8) <= v->gcache.cached_max_track_speed) {
			v->cur_speed = gained >> 8;
			v->subspeed = static_cast<uint8_t>(gained);
		}
	}
}

/**
 * On the original model, each direction step of a turn takes an eighth of the speed at stock pace, half the stock loss (DESIGN.md Curves
 * and slopes). A turn through a long peel takes none, since it counts as a lane change
 * (DESIGN.md Highways: interchanges). A bend onto or along a half-tile piece takes none either, except a turn back,
 * since pieces are laid for driving through (DESIGN.md Diagonal roads).
 */
static void SlowOriginalModelTurn(RoadVehicle *v, TileIndex from)
{
	if (_settings_game.vehicle.roadveh_acceleration_model != AccelerationModel::Original) return;
	if (IsMotorwayPeelTurn(v->tile) || IsMotorwayPeelTurn(from)) return;
	const bool turning_back = v->state <= RVSB_TRACKDIR_MASK && IsReversingRoadTrackdir(static_cast<Trackdir>(v->state));
	/* A run of pieces bends without slowing, and so does the straight road a piece leads onto. */
	if (!turning_back && (IsHalfPieceRunDriveState(v) || IsBendingOffHalfPiece(v) || (from != v->tile && IsHalfPieceDrivenTile(from) && !IsRoadHalfPieceTile(v->tile)))) return;
	/* A junction's 135 degree turn loses twice a corner's speed at each bend. */
	const uint loss_divisor = JunctionTurnAngle(v) > 90 ? 4 : 8;
	v->cur_speed -= v->cur_speed / (loss_divisor * ORIGINAL_MODEL_LOSS_DIVISOR);
}

static int PickRandomBit(uint bits)
{
	uint i;
	uint num = RandomRange(CountBits(bits));

	for (i = 0; !(bits & 1) || (int)--num >= 0; bits >>= 1, i++) {}
	return i;
}

/** The scene line that @p v, turning back at its tile's edge, would come back across, std::nullopt for none. */
static std::optional<SceneHoldLine> SceneLineBehindTurn(const RoadVehicle *v)
{
	/* A vehicle in a drive-through stop turns back as one on the road does. */
	const std::optional<Trackdir> td = PartTrackdir(v);
	if (!td.has_value() || IsReversingRoadTrackdir(*td)) return std::nullopt;
	return SceneHoldLineOn(v->tile, TrackdirToExitdir(ReverseTrackdir(*td)));
}

/** Whether front @p v turning back at its tile's edge fits behind the queue of the scene line it comes back to (SceneTurnFits). */
static bool TurnBackFits(const RoadVehicle *v)
{
	const std::optional<SceneHoldLine> line = SceneLineBehindTurn(v);
	/* Zebra lines keep the turns they had, since the cycle this rule breaks needs a light's edge waiter. */
	return !line.has_value() || IsZebraRoadBits(line->stop.lit) || SceneTurnFits(v, *line);
}

/**
 * Returns direction to for a road vehicle to take or
 * INVALID_TRACKDIR if the direction is currently blocked
 * @param v        the Vehicle to do the pathfinding for
 * @param tile     the where to start the pathfinding
 * @param enterdir the direction the vehicle enters the tile from
 * @return the Trackdir to take
 */
static Trackdir ChooseRoadVehTrackdir(RoadVehicle *v, TileIndex tile, DiagDirection enterdir)
{
	bool path_found = true;

	TrackStatus ts = GetTileTrackStatus(tile, TransportType::Road, ((v->roadtype + 1) << 8) | to_underlying(GetRoadTramType(v->roadtype)));

	/* Replaces the given trackdir with INVALID_TRACKDIR when there is red signal for that trackdir. */
	auto FilterRedSignal = [&ts](Trackdir trackdir) {
		if (HasBit(ts.signals, trackdir)) return INVALID_TRACKDIR;
		return trackdir;
	};

	if (IsTileType(tile, TileType::Road)) {
		if (IsRoadDepot(tile) && (!IsInfraTileUsageAllowed(VehicleType::Road, v->owner, tile) || GetRoadDepotDirection(tile) == enterdir)) {
			/* Road depot owned by another company or with the wrong orientation */
			ts.trackdirs = TRACKDIR_BIT_NONE;
		}
	} else if (IsTileType(tile, TileType::Station) && IsBayRoadStopTile(tile)) {
		/* Standard road stop (drive-through stops are treated as normal road) */

		if (!IsInfraTileUsageAllowed(VehicleType::Road, v->owner, tile) || GetBayRoadStopDir(tile) == enterdir || v->HasArticulatedPart()) {
			/* different station owner or wrong orientation or the vehicle has articulated parts */
			ts.trackdirs = TRACKDIR_BIT_NONE;
		} else {
			/* Our station */
			RoadStopType rstype = v->IsBus() ? RoadStopType::Bus : RoadStopType::Truck;

			if (GetRoadStopType(tile) != rstype) {
				/* Wrong station type */
				ts.trackdirs = TRACKDIR_BIT_NONE;
			} else {
				/* Proper station type, check if there is free loading bay */
				if (!_settings_game.pf.roadveh_queue && IsBayRoadStopTile(tile) &&
						!RoadStop::GetByTile(tile, rstype)->HasFreeBay()) {
					/* Station is full and RV queuing is off */
					ts.trackdirs = TRACKDIR_BIT_NONE;
				}
			}
		}
	}
	/* The above lookups should be moved to GetTileTrackStatus in the
	 * future, but that requires more changes to the pathfinder and other
	 * stuff, probably even more arguments to GTTS.
	 */

	/* Remove tracks unreachable from the enter dir */
	ts.trackdirs &= DiagdirReachesTrackdirs(enterdir);
	/* A part that turned back at a junction's joint leaves on the element it turned on, where its turn ends. */
	if (tile == v->tile && GetRoadTramType(v->roadtype) == RoadTramType::Road) ts.trackdirs &= JointTurnLeaveTrackdirs(tile, v->state, v->frame);
	if (ts.trackdirs == TRACKDIR_BIT_NONE) {
		/* If vehicle expected a path, it no longer exists, so invalidate it. */
		if (v->cached_path != nullptr) v->cached_path->clear();
		/* No reachable tracks, so we'll reverse */
		return FilterRedSignal(_road_reverse_table[enterdir]);
	}

	/* A turn cached for its own tile, or for a tram's big loop the next one: the vehicle chose it at its stop
	 * (CheckRoadVehTurnAtStop), a van on a junction (YAPF) or at its stop (CheckPeepVanTurnAtStop), a light let it in
	 * for it (LockScenePlan), or it waits there blocked or refused, so the turn goes on. */
	const bool let_in = HasBit(v->rvflags, RVF_SCENE_LINE_LET_IN);
	const bool at_stop = IsDriveThroughStopTile(v->tile) || (v->IsCompanyVan() && IsPeepVanStopTurnTile(v->tile));
	if (v->cached_path != nullptr && !v->cached_path->empty() && v->tile != tile && IsReversingRoadTrackdir(v->cached_path->front_td()) &&
			(v->cached_path->front_tile() == v->tile || (v->cached_path->front_tile() == tile && (at_stop || RoadTypeIsTram(v->roadtype))))) {
		/* A turn whose tail would stand across the lane out of a held stretch drives on instead (TurnBackFits), unless a light granted it. */
		const bool turns = v->overtaking == 0 && (!RoadTypeIsTram(v->roadtype) || TramMayTurnInto(tile, enterdir)) && (let_in || TurnBackFits(v));
		/* A van's way on from the junction follows in the cache. */
		if (v->IsCompanyVan()) {
			v->cached_path->pop_front();
		} else {
			v->cached_path->clear();
		}
		/* This turn is also the one its owner asked for, which it clears as it starts, or it would turn twice. */
		if (turns) return _road_reverse_table[enterdir];
		/* A van's cached way on starts behind it, so it drives on and plans again from the next tile, where it may turn. */
		v->cached_path->clear();
		_road_veh_turn_stats.refused++;
	}

	/* A front a light let in drives the way it was let in by, kept though a road changed since (DESIGN.md Diagonal roads). */
	if (let_in && v->cached_path != nullptr && !v->cached_path->empty() && v->cached_path->front_tile() == tile) {
		const Trackdir planned = v->cached_path->front_td();
		if (HasBit(ts.trackdirs, planned)) {
			v->cached_path->pop_front();
			return FilterRedSignal(planned);
		}
	}

	/* A road vehicle turns back at its tile's edge, except on a lit tile, where it would come back in past the stop, or
	 * where the arm's queue leaves it no room, as its tail would stand across the lane out, which a vehicle turning back at
	 * the light may wait for. So the turn waits for the next tile. A turn near a scene's line asks as it starts. A front
	 * a light let in drives its plan (LockScenePlan). */
	if (v->reverse_ctr != 0 && !let_in && !IsRoadLightTile(v->tile) && TurnBackFits(v)) {
		/* Trams may only reverse on a tile if it contains at least the straight
		 * trackbits or when it is a valid turning tile (i.e. one roadbit) */
		if (!RoadTypeIsTram(v->roadtype) || TramMayTurnInto(tile, enterdir)) {
			/* Kept until the turn starts, so a light's refusal leaves the owner's turn waiting at the line. */
			if (v->tile != tile) return FilterRedSignal(_road_reverse_table[enterdir]);
			v->reverse_ctr = 0;
		}
	}

	if (v->dest_tile == INVALID_TILE) {
		/* We've got no destination, pick a random track */
		return FilterRedSignal(static_cast<Trackdir>(PickRandomBit(ts.trackdirs)));
	}

	if (v->IsCompanyVan() && tile == v->dest_tile) {
		/* A van halts on its stop on the trackdir its planner times the next leg from, where on a T stem YAPF would pick by its own order. */
		if (v->cached_path != nullptr) v->cached_path->clear();
		return FilterRedSignal(PeepVanTrackdirIn(ts.trackdirs, enterdir));
	}

	/* Only one track to choose between? */
	if (KillFirstBit(ts.trackdirs) == TRACKDIR_BIT_NONE) {
		if (v->cached_path != nullptr && !v->cached_path->empty() && v->cached_path->front_tile() == tile) {
			/* Vehicle expected a choice here, invalidate its path. */
			v->cached_path->clear();
		}
		return FilterRedSignal(static_cast<Trackdir>(FindFirstBit(ts.trackdirs)));
	}

	/* Path cache is out of date, clear it */
	if (v->cached_path != nullptr && !v->cached_path->empty() && v->cached_path->layout_ctr != _road_layout_change_counter) {
		v->cached_path->clear();
	}

	/* Attempt to follow cached path. */
	if (v->cached_path != nullptr && !v->cached_path->empty()) {
		if (v->cached_path->front_tile() != tile) {
			/* Vehicle didn't expect a choice here, invalidate its path. */
			v->cached_path->clear();
		} else {
			Trackdir trackdir = v->cached_path->front_td();

			if (HasBit(ts.trackdirs, trackdir)) {
				v->cached_path->pop_front();
				return FilterRedSignal(trackdir);
			}

			/* Vehicle expected a choice which is no longer available. */
			v->cached_path->clear();
		}
	}

	Trackdir best_track = YapfRoadVehicleChooseTrack(v, tile, enterdir, ts.trackdirs, path_found, v->GetOrCreatePathCache());
	DEBUG_UPDATESTATECHECKSUM("RoadFindPathToDest: v: {}, path_found: {}, best_track: {}", v->index, path_found, best_track);
	UpdateStateChecksum((((uint64_t) v->index.base()) << 32) | (path_found << 16) | best_track);
	v->HandlePathfindingResult(path_found);

	return FilterRedSignal(best_track);
}

/**
 * Picks the way through a junction scene's lit tile for a vehicle asking at the tile its arm holds on, as it would on
 * reaching it, so the light knows where it leaves (DESIGN.md Diagonal roads).
 */
static void PlanSceneWay(RoadVehicle *v, const RoadLightStop &stop)
{
	/* The pathfinder would spend the turn its owner asked for, which the vehicle makes at the tile's edge. */
	if (v->reverse_ctr != 0) return;
	const TileIndex scene = RoadLightStopTile(stop);
	const RoadVehPathCache *cache = v->cached_path.get();
	if (cache != nullptr && !cache->empty() && cache->front_tile() == scene && cache->layout_ctr == _road_layout_change_counter) return;
	/* A turn planned on its own tile, as a van's at its stop, comes first, and the pathfinder would drop it. */
	if (cache != nullptr && !cache->empty() && cache->front_tile() == v->tile && IsReversingRoadTrackdir(cache->front_td()) &&
			(IsDriveThroughStopTile(v->tile) || (v->IsCompanyVan() && IsPeepVanStopTurnTile(v->tile)))) {
		return;
	}
	const TrackStatus ts = RoadVehTrackStatus(v, scene);
	if (HasAtMostOneBit(ts.trackdirs & DiagdirReachesTrackdirs(stop.heading))) return;
	const Trackdir trackdir = ChooseRoadVehTrackdir(v, scene, stop.heading);
	if (trackdir == INVALID_TRACKDIR || IsReversingRoadTrackdir(trackdir)) return;
	RoadVehPathCache &path = v->GetOrCreatePathCache();
	if (path.empty()) path.layout_ctr = _road_layout_change_counter;
	path.push_front(scene, trackdir);
}

/**
 * Notes whether a light let front @p v in. One bound for a full bay (@p awaits_bay) holds no queue, which passes it after
 * its blocked backstop, as stock's passes one at a full stop. A refusal keeps the blocked count: a front that drove up
 * has 0, and one standing at its line behind a front of another reach still counts its way past it.
 */
static bool NoteLightAnswer(RoadVehicle *v, bool lets_in, bool awaits_bay)
{
	if (lets_in) return true;
	if (!awaits_bay) SetBit(v->rvflags, RVF_LIGHT_HELD);
	return false;
}

/** Whether the light at @p stop has waited out its backstop, which passes a front past the room check. */
static bool LightBackstopDue(const RoadLightStop &stop)
{
	/* Timed by the light, since blocked_ctr also times the vehicle ahead, and a long wait here would shorten that backstop. */
	const ScaledTickCounter waited = RoadLightWaited(stop.lit, stop.slot);
	return waited >= ROAD_LIGHT_BACKSTOP_TICKS && !_settings_game.vehicle.roadveh_cant_quantum_tunnel;
}

/**
 * Whether front @p v overtakes on a two-way road, in the oncoming lane, which the light does not know, so it is refused
 * and held until the overtake ends. A one-way road's second lane leads in like the first, and an overtake there might
 * never end.
 */
static bool OvertakesOncoming(const RoadVehicle *v)
{
	return v->overtaking != 0 && !IsOneWayRoadTile(v->tile);
}

static bool FrameInLane(const RoadVehicle *v, uint8_t overtaking);
static bool OvertakeEndsClear(const RoadVehicle *v);

/** Refuses overtaking front @p v at a light, ending its overtake there where it ends clear, so the next ask is in its lane. */
static bool RefuseOvertaker(RoadVehicle *v)
{
	if (OvertakeEndsClear(v)) v->SetRoadVehicleOvertaking(0);
	return NoteLightAnswer(v, false, false);
}

/** Whether the light at @p stop lets front @p v in, from @p entered on @p trackdir (RoadLightLetsIn), or its backstop passes it. */
static bool LightLetsIn(RoadVehicle *v, const RoadLightStop &stop, TileIndex entered, Trackdir trackdir)
{
	if (OvertakesOncoming(v)) return RefuseOvertaker(v);
	const RoadLightAnswer answer = RoadLightLetsIn(v, stop, entered, trackdir);
	if (answer.lets_in) return true;
	const bool backstop = LightBackstopDue(stop) && RoadLightBackstopLetsIn(v, stop, entered, trackdir, answer.awaits_bay);
	return NoteLightAnswer(v, backstop, answer.awaits_bay);
}

/** Whether the light at @p stop lets front @p v onto the junction before J's arm (RoadLightLetsInBefore), or its backstop passes it. */
static bool LightLetsInBefore(RoadVehicle *v, const RoadLightStop &stop)
{
	if (OvertakesOncoming(v)) return RefuseOvertaker(v);
	const RoadLightAnswer answer = RoadLightLetsInBefore(v, stop);
	if (answer.lets_in) return true;
	const bool backstop = LightBackstopDue(stop) && RoadLightBackstopLetsInBefore(v, stop, answer.awaits_bay);
	return NoteLightAnswer(v, backstop, answer.awaits_bay);
}

/** Holds front @p v before @p tile, keeping the turn or the way it chose there. */
static Trackdir KeepWaitingWay(RoadVehicle *v, TileIndex tile, DiagDirection enterdir, Trackdir trackdir)
{
	/* Keep the chosen way where there was a choice, so a wait there reruns no pathfinder. A single way clears the cache. */
	const TrackStatus ts = RoadVehTrackStatus(v, tile);
	const TrackdirBits choices = ts.trackdirs & DiagdirReachesTrackdirs(enterdir);
	if (IsReversingRoadTrackdir(trackdir) || KillFirstBit(choices) != TRACKDIR_BIT_NONE) v->GetOrCreatePathCache().push_front(tile, trackdir);
	return INVALID_TRACKDIR;
}

/** Set when RoadFindPathToDest's light lets the front onto the junction before J's arm, for the controller as it enters. */
static bool _let_in_before = false;

/**
 * Returns the trackdir a road vehicle takes into a tile, or INVALID_TRACKDIR while it waits: for a red signal, or at the
 * edge of a lit tile until the light lets it in. A lit junction scene's arms on the tiles beside it stop their vehicles
 * mid-tile instead (SceneHoldLineCrossed).
 * @param v        the Vehicle to do the pathfinding for
 * @param tile     the where to start the pathfinding
 * @param enterdir the direction the vehicle enters the tile from
 * @return the Trackdir to take
 */
static Trackdir RoadFindPathToDest(RoadVehicle *v, TileIndex tile, DiagDirection enterdir)
{
	_let_in_before = false;
	const std::optional<RoadLightStop> stop = RoadLightStopFor(v, tile, enterdir);
	const Trackdir trackdir = ChooseRoadVehTrackdir(v, tile, enterdir);
	if (trackdir == INVALID_TRACKDIR) return trackdir;
	if (tile == v->tile) {
		/* One that turned back on its tile is already inside, bar a turn on the junction before J's arm, which asks there
		 * as one coming in at that junction's edge (DESIGN.md Diagonal roads). */
		const std::optional<RoadLightStop> before = stop.has_value() ? std::nullopt : RoadLightStopBefore(v, tile, trackdir);
		if (!before.has_value() || !OnRoadLightTileBefore(v, *before)) return trackdir;
		if (!LightLetsInBefore(v, *before)) return KeepWaitingWay(v, tile, enterdir, trackdir);
		_let_in_before = true;
		return trackdir;
	}
	if (!stop.has_value()) {
		const std::optional<RoadLightStop> before = RoadLightStopBefore(v, tile, trackdir);
		if (!before.has_value()) return trackdir;
		if (LightLetsInBefore(v, *before)) {
			_let_in_before = true;
			return trackdir;
		}
		return KeepWaitingWay(v, tile, enterdir, trackdir);
	}
	/* Let in at that junction's edge, it holds the grant through J and never waits on it. */
	if (HasBit(v->rvflags, RVF_SCENE_LINE_LET_IN) && OnRoadLightTileBefore(v, *stop)) return trackdir;
	if (IsReversingRoadTrackdir(trackdir)) {
		/* A road vehicle turns back on the tile it is on, and a tram goes into the next one only for its big loop. */
		if (!RoadTypeIsTram(v->roadtype) || HasRoadWorks(tile)) return trackdir;
		const RoadBits needed = DiagDirToRoadBits(ReverseDiagDir(enterdir));
		if (!GetRoadBits(tile, RoadTramType::Tram).Any(needed)) return trackdir;
	}
	if (LightLetsIn(v, *stop, tile, trackdir)) return trackdir;
	return KeepWaitingWay(v, tile, enterdir, trackdir);
}

/**
 * The lit junction scene stop line front @p v crosses moving to @p x, @p y on its tile, or std::nullopt for none
 * (DESIGN.md Diagonal roads). A vehicle turning back on the tile crosses it on the way back, after its turn.
 */
static std::optional<RoadLightStop> SceneLineAhead(const RoadVehicle *v, int x, int y)
{
	if (!v->IsFrontEngine()) return std::nullopt;
	/* A drive-through stop holds its arm's line too. */
	const std::optional<Trackdir> td = PartTrackdir(v);
	if (!td.has_value()) return std::nullopt;
	/* A front let in keeps it on this tile, though a lane change can put it behind its line again. */
	if (HasBit(v->rvflags, RVF_SCENE_LINE_LET_IN)) return std::nullopt;
	/* A tram's loop at its track end comes back across the line it then heads in by, and asks there like a straight front. */
	const bool loops = IsReversingRoadTrackdir(*td);
	const DiagDirection exitdir = loops ? TrackdirEntryArm(*td) : TrackdirToExitdir(*td);
	const std::optional<RoadLightStop> line = SceneHoldLineCrossed(v->tile, exitdir, v, std::pair{v->x_pos, v->y_pos}, x, y);
	if (!line.has_value() || !loops) return line;
	/* Held with a part still on J, the tram would keep J from ever clearing for a walk turn. */
	for (const RoadVehicle *u = v; u != nullptr; u = u->Next()) {
		if (IsRoadLightTile(u->tile)) return std::nullopt;
	}
	return line;
}

/**
 * Whether front @p v, about to cross the stop line of @p stop on @p tile driving @p trackdir, may go on: it asks the light
 * there for the move it plans (PlansSceneTurn), a turn at that tile's edge as a U-turn.
 */
static bool SceneLineLetsIn(RoadVehicle *v, const RoadLightStop &stop, TileIndex tile, Trackdir trackdir)
{
	if (!IsReversingRoadTrackdir(trackdir) && PlansSceneTurn(v, tile)) trackdir = _road_reverse_table[TrackdirToExitdir(trackdir)];
	if (!IsReversingRoadTrackdir(trackdir)) PlanSceneWay(v, stop);
	return LightLetsIn(v, stop, tile, trackdir);
}

/** Whether a part behind front @p v stands on @p tile. */
static bool PartBehindOn(const RoadVehicle *v, TileIndex tile)
{
	for (const RoadVehicle *u = v->Next(); u != nullptr; u = u->Next()) {
		if (u->tile == tile) return true;
	}
	return false;
}

/**
 * Locks the move front @p v was let in for at a scene line whose vehicles head @p heading, driving @p td on @p tile: until
 * it leaves J it drives that plan, so the turn its owner asked for goes into its path cache, and no later turn or overtake
 * starts. A turn back off J heading in, which RoadLightLetsIn asks as an edge turn, is marked so.
 */
static void LockScenePlan(RoadVehicle *v, TileIndex tile, Trackdir td, DiagDirection heading)
{
	SetBit(v->rvflags, RVF_SCENE_LINE_LET_IN);
	const bool owner_turn = v->reverse_ctr != 0 && (IsReversingRoadTrackdir(td) || MayTurnAtEdge(v, tile));
	const bool turns = IsReversingRoadTrackdir(td) || owner_turn || PlansSceneTurn(v, tile);
	const std::optional<Trackdir> now_td = PartTrackdir(v);
	const bool heads_in = now_td.has_value() && !IsReversingRoadTrackdir(*now_td) && TrackdirToExitdir(*now_td) == heading;
	AssignBit(v->rvflags, RVF_SCENE_TURN_LET_IN, turns && heads_in && !RoadTypeIsTram(v->roadtype) && !IsRoadLightTile(tile) && !HasRoadTypeTram(tile));
	if (!owner_turn) return;
	v->reverse_ctr = 0;
	if (IsReversingRoadTrackdir(td)) return;
	RoadVehPathCache &path = v->GetOrCreatePathCache();
	path.clear();
	path.push_front(tile, _road_reverse_table[TrackdirToExitdir(td)]);
}

struct RoadDriveEntry {
	uint8_t x, y;
};

#include "table/roadveh_movement.h"

/* Half-tile road pieces (DESIGN.md Diagonal roads) drive their own tables, picked from the tile and its neighbours on
 * each step: a lane by the end shape at each of the piece's edges. */
#include "table/road_half_piece_lanes.h"

using HalfPieceDriveTable = std::array<RoadDriveEntry, HALF_PIECE_TABLE_FRAMES>;
using JunctionDriveTable = std::array<RoadDriveEntry, JUNCTION_TABLE_FRAMES>;
using StraightDriveTable = std::array<RoadDriveEntry, STRAIGHT_LANE_FRAMES + 1>;

/** One way along a half-tile piece, with directions as DiagDirection values. */
struct HalfPieceWay {
	uint8_t piece; ///< The piece's corner track less TRACK_UPPER.
	uint8_t in; ///< The direction it travels as it enters.
	uint8_t out; ///< The direction it travels as it leaves.
	int8_t lane; ///< Its lane along a run in right-hand traffic: x + y on the upper and lower pieces, y - x on the left and right ones.

	/** 0 when it runs from the piece's first edge to its second, as _half_piece_lanes counts ways, else 1. */
	constexpr uint Index() const
	{
		return to_underlying(ROAD_HALF_PIECE_EDGES[this->piece][0]) == (this->in ^ 2) ? 0 : 1;
	}
};

/** The ways of the corner trackdirs, by trackdir. Left-hand traffic drives the lane of the way back (trackdir ^ 8). */
static constexpr std::array<HalfPieceWay, TRACKDIR_END> _half_piece_ways{{
	{}, {}, {0, 1, 0, 10}, {1, 0, 1, 26}, {2, 1, 2, -11}, {3, 2, 1, 5}, {}, {},
	{}, {}, {0, 2, 3, 4}, {1, 3, 2, 20}, {2, 0, 3, -5}, {3, 3, 0, 11}, {}, {},
}};

/** The direction a vehicle travels after its U-turn at the edge it leaves @p piece by travelling @p out, onto the other piece of a pair. */
static constexpr uint HalfPieceUTurnDir(uint piece, uint out)
{
	const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[piece ^ 1];
	const uint entry = to_underlying(edges[0]) == (out ^ 2) ? to_underlying(edges[1]) : to_underlying(edges[0]);
	return entry ^ 2;
}

static constexpr HalfPieceDriveTable HalfPieceTable(const HalfPiecePoints &path, uint8_t marker)
{
	HalfPieceDriveTable table{};
	for (uint i = 0; i < HALF_PIECE_TABLE_FRAMES; i++) {
		table[i] = i < path.count ? path.points[i] : RoadDriveEntry{marker, 0};
	}
	return table;
}

static constexpr JunctionDriveTable JunctionTable(const JunctionPoints &path, DiagDirection exit)
{
	JunctionDriveTable table{};
	for (uint i = 0; i < JUNCTION_TABLE_FRAMES; i++) {
		table[i] = i < path.count ? path.points[i] : RoadDriveEntry{static_cast<uint8_t>(RDE_NEXT_TILE | to_underlying(exit)), 0};
	}
	return table;
}

/** The piece drive tables with their end markers, by drive side, then as the _half_piece_lanes tables they come from. */
struct HalfPieceDriveTables {
	HalfPieceDriveTable ways[2][4][2][HALF_PIECE_LANE_KINDS]{};
	HalfPieceDriveTable turns[2][4][2][HALF_PIECE_LANE_KINDS]{};
	HalfPieceDriveTable u_turns[2][4][2][HALF_PIECE_LANE_KINDS][HALF_PIECE_LANE_KINDS]{};
	StraightDriveTable straights[2][4][3][3]{}; ///< As _straight_bent_lanes.
	HalfPieceDriveTable straight_turns[2][4][3][3]{}; ///< As _straight_bent_turns.
	JunctionDriveTable junction_mixed[2][4][2][2][JUNCTION_FAR_KINDS]{}; ///< As _junction_mixed_turns.
	JunctionDriveTable junction_v[2][4][2][JUNCTION_FAR_KINDS][JUNCTION_FAR_KINDS]{}; ///< As _junction_v_turns.
};

static constexpr HalfPieceDriveTables BuildHalfPieceDriveTables()
{
	HalfPieceDriveTables tables;
	for (uint td = 0; td < TRACKDIR_END; td++) {
		if ((td & 7) < 2 || (td & 7) > 5) continue;
		const HalfPieceWay &way = _half_piece_ways[td];
		const uint p = way.piece;
		const uint w = way.Index();
		const uint8_t next_tile = static_cast<uint8_t>(RDE_NEXT_TILE | way.out);
		const uint8_t turned = static_cast<uint8_t>(RDE_TURNED | (way.out ^ 2));
		const uint8_t u_turned = static_cast<uint8_t>(RDE_TURNED | HalfPieceUTurnDir(p, way.out));
		for (uint side = 0; side < 2; side++) {
			for (uint k = 0; k < HALF_PIECE_LANE_KINDS; k++) {
				tables.ways[side][p][w][k] = HalfPieceTable(_half_piece_lanes[side][p][w][k], next_tile);
				tables.turns[side][p][w][k] = HalfPieceTable(_half_piece_turns[side][p][w][k], turned);
				for (uint other_k = 0; other_k < HALF_PIECE_LANE_KINDS; other_k++) {
					tables.u_turns[side][p][w][k][other_k] = HalfPieceTable(_half_piece_u_turns[side][p][w][k][other_k], u_turned);
				}
			}
		}
	}
	for (uint side = 0; side < 2; side++) {
		for (uint entry = 0; entry < 4; entry++) {
			const uint8_t next_tile = static_cast<uint8_t>(RDE_NEXT_TILE | (entry ^ 2));
			const uint8_t turned = static_cast<uint8_t>(RDE_TURNED | entry);
			for (uint a = 0; a < 3; a++) {
				for (uint b = 0; b < 3; b++) {
					const HalfPiecePoints &lane = _straight_bent_lanes[side][entry][a][b];
					StraightDriveTable &table = tables.straights[side][entry][a][b];
					for (uint i = 0; i < STRAIGHT_LANE_FRAMES; i++) table[i] = lane.points[i];
					table[STRAIGHT_LANE_FRAMES] = {next_tile, 0};
					tables.straight_turns[side][entry][a][b] = HalfPieceTable(_straight_bent_turns[side][entry][a][b], turned);
				}
			}
		}
		for (uint p = 0; p < 4; p++) {
			for (uint joint_end = 0; joint_end < 2; joint_end++) {
				const DiagDirection joint = ROAD_HALF_PIECE_EDGES[p][joint_end];
				const DiagDirection piece_far = ROAD_HALF_PIECE_EDGES[p][joint_end ^ 1];
				for (uint f = 0; f < JUNCTION_FAR_KINDS; f++) {
					/* In along the straight it leaves by the piece's far edge, in along the piece by the straight's. */
					tables.junction_mixed[side][p][joint_end][0][f] = JunctionTable(_junction_mixed_turns[side][p][joint_end][0][f], piece_far);
					tables.junction_mixed[side][p][joint_end][1][f] = JunctionTable(_junction_mixed_turns[side][p][joint_end][1][f], static_cast<DiagDirection>(to_underlying(joint) ^ 2));
				}
			}
		}
		for (uint joint = 0; joint < 4; joint++) {
			/* The far edges of the two pieces meeting the joint, in track order. */
			std::array<DiagDirection, 2> far_edges{};
			uint found = 0;
			for (uint p = 0; p < 4; p++) {
				for (uint end = 0; end < 2; end++) {
					if (to_underlying(ROAD_HALF_PIECE_EDGES[p][end]) == joint) far_edges[found++] = ROAD_HALF_PIECE_EDGES[p][end ^ 1];
				}
			}
			for (uint a = 0; a < JUNCTION_FAR_KINDS; a++) {
				for (uint b = 0; b < JUNCTION_FAR_KINDS; b++) {
					tables.junction_v[side][joint][0][a][b] = JunctionTable(_junction_v_turns[side][joint][0][a][b], far_edges[1]);
					tables.junction_v[side][joint][1][a][b] = JunctionTable(_junction_v_turns[side][joint][1][a][b], far_edges[0]);
				}
			}
		}
	}
	return tables;
}

static constexpr HalfPieceDriveTables _half_piece_drive = BuildHalfPieceDriveTables();

/**
 * Whether every piece table stays on its tile, leaves room for its end marker and moves a unit each step, and every
 * turn starts beside the end of the way it turns from and ends where the way it turns onto starts.
 */
static constexpr bool HalfPieceTablesValid()
{
	auto steps_ok = [](const HalfPiecePoints &path, const RoadDriveEntry &from, bool from_valid) {
		if (path.count == 0 || path.count >= HALF_PIECE_TABLE_FRAMES) return false;
		for (uint i = 0; i < path.count; i++) {
			const RoadDriveEntry &prev = i == 0 ? from : path.points[i - 1];
			if (path.points[i].x > 15 || path.points[i].y > 15) return false;
			if (i == 0 && !from_valid) continue;
			const int dx = path.points[i].x - prev.x;
			const int dy = path.points[i].y - prev.y;
			if ((dx == 0 && dy == 0) || dx < -1 || dx > 1 || dy < -1 || dy > 1) return false;
		}
		return true;
	};
	auto last = [](const HalfPiecePoints &path) { return path.points[path.count - 1]; };
	auto same = [](const RoadDriveEntry &a, const RoadDriveEntry &b) { return a.x == b.x && a.y == b.y; };
	for (uint side = 0; side < 2; side++) {
		for (uint p = 0; p < 4; p++) {
			for (uint w = 0; w < 2; w++) {
				const uint out = to_underlying(ROAD_HALF_PIECE_EDGES[p][w ^ 1]);
				const uint other_w = to_underlying(ROAD_HALF_PIECE_EDGES[p ^ 1][0]) == (HalfPieceUTurnDir(p, out) ^ 2) ? 0 : 1;
				for (uint k = 0; k < HALF_PIECE_LANE_KINDS; k++) {
					const HalfPiecePoints &lane = _half_piece_lanes[side][p][w][k];
					if (!steps_ok(lane, {}, false)) return false;
					/* A spread swaps with the run-on lane under a part without moving its frame. */
					if (_half_piece_lane_same_frames[k] && lane.count != _half_piece_lanes[side][p][w][0].count) return false;
					const HalfPiecePoints &turn = _half_piece_turns[side][p][w][k];
					if (!steps_ok(turn, last(lane), true) || !same(last(turn), _half_piece_lanes[side][p][w ^ 1][k].points[0])) return false;
					for (uint other_k = 0; other_k < HALF_PIECE_LANE_KINDS; other_k++) {
						const HalfPiecePoints &u_turn = _half_piece_u_turns[side][p][w][k][other_k];
						if (!steps_ok(u_turn, last(lane), true) || !same(last(u_turn), _half_piece_lanes[side][p ^ 1][other_w][other_k].points[0])) return false;
					}
				}
			}
		}
		for (uint entry = 0; entry < 4; entry++) {
			for (uint a = 0; a < 3; a++) {
				for (uint b = 0; b < 3; b++) {
					const HalfPiecePoints &lane = _straight_bent_lanes[side][entry][a][b];
					if (lane.count != STRAIGHT_LANE_FRAMES || !steps_ok(lane, {}, false)) return false;
					const HalfPiecePoints &turn = _straight_bent_turns[side][entry][a][b];
					if (!steps_ok(turn, last(lane), true) || !same(last(turn), _straight_bent_lanes[side][entry ^ 2][b][a].points[0])) return false;
				}
			}
		}
	}
	return true;
}
static_assert(HalfPieceTablesValid());

/** The drive table ends of piece @p track of @p tile, first edge then second (GetRoadPieceDriveEnd). */
static std::array<uint, 2> HalfPieceTableEnds(TileIndex tile, Track track)
{
	const std::array<RoadPieceEnd, 2> ends = GetRoadPieceEnds(tile, track);
	return {to_underlying(GetRoadPieceDriveEnd(ends[0])), to_underlying(GetRoadPieceDriveEnd(ends[1]))};
}

/** The lane kind piece @p track of @p tile drives, from its table ends (HalfPieceTableEnds). */
static uint HalfPieceLaneKind(TileIndex tile, Track track)
{
	const std::array<uint, 2> table_ends = HalfPieceTableEnds(tile, track);
	const uint8_t kind = _half_piece_lane_kind[table_ends[0]][table_ends[1]];
	assert(kind != HALF_PIECE_NO_LANE);
	return kind;
}

/** The far end kind of piece @p track of a junction tile, at its edge other than @p joint, as the junction turn tables count it. */
static uint JunctionFarKind(TileIndex tile, Track track, DiagDirection joint)
{
	const uint far_end = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER][0] == joint ? 1 : 0;
	return _junction_far_kind[HalfPieceTableEnds(tile, track)[far_end]];
}

/**
 * The drive table of a junction tile's extra track (DESIGN.md Diagonal roads, Junctions).
 * @param tile A junction tile.
 * @param side The drive side bit of the table index.
 * @param td A trackdir along the extra track.
 * @return The table.
 */
static const RoadDriveEntry *JunctionTurnDriveData(TileIndex tile, uint side, Trackdir td)
{
	const DiagDirection joint = GetRoadHalfPieceJoint(tile);
	const DiagDirection entry = TrackdirToExitdir(ReverseTrackdir(td));
	const TrackBits pieces = GetRoadHalfPieces(tile);
	const Track first = FindFirstTrack(pieces);
	const uint p = first - TRACK_UPPER;
	if (IsRoadHalfPieceMixedTile(tile)) {
		const uint joint_end = ROAD_HALF_PIECE_EDGES[p][0] == joint ? 0 : 1;
		const uint way = entry == ReverseDiagDir(joint) ? 0 : 1;
		return _half_piece_drive.junction_mixed[side][p][joint_end][way][JunctionFarKind(tile, first, joint)].data();
	}
	const Track second = FindFirstTrack(KillFirstBit(pieces));
	const DiagDirection first_far = ROAD_HALF_PIECE_EDGES[p][0] == joint ? ROAD_HALF_PIECE_EDGES[p][1] : ROAD_HALF_PIECE_EDGES[p][0];
	const uint way = entry == first_far ? 0 : 1;
	return _half_piece_drive.junction_v[side][to_underlying(joint)][way][JunctionFarKind(tile, first, joint)][JunctionFarKind(tile, second, joint)].data();
}

/** A straight road's bend index at an edge, as _straight_bent_lanes counts it, from the piece across that spreads into it. */
static uint StraightBendIndex(Track across)
{
	if (across == INVALID_TRACK) return 0;
	/* The pieces meeting an edge are a horizontal or vertical one and a left or right one, in track order. */
	return across <= TRACK_LOWER ? 1 : 2;
}

/* A turn back at a junction's joint holds one segment for each element that reaches the joint, so the vehicle turns
 * from the end of its own lane. The element picks the segment's first frame when the turn starts (JointTurnStartFrame). */
static constexpr uint JOINT_TURN_SEGMENT_FRAMES = HALF_PIECE_TABLE_FRAMES;
using JointTurnDriveTable = std::array<RoadDriveEntry, 2 * JOINT_TURN_SEGMENT_FRAMES>;

/** The joint turn backs by drive side and joint: a mixed tile's by piece and its lane kind, a V tile's by both lane kinds. */
struct JointTurnDriveTables {
	JointTurnDriveTable mixed[2][4][4][HALF_PIECE_LANE_KINDS]{}; ///< The straight's, then the piece's.
	JointTurnDriveTable v[2][4][HALF_PIECE_LANE_KINDS][HALF_PIECE_LANE_KINDS]{}; ///< The pieces' in track order.
};

/** The two pieces meeting edge @p joint, in track order. */
static std::array<Track, 2> PiecesMeetingEdge(DiagDirection joint)
{
	const TrackBits meeting = RoadHalfPiecesMeeting(DiagDirToRoadBits(joint));
	return {FindFirstTrack(meeting), FindFirstTrack(KillFirstBit(meeting))};
}

/** Which way of piece @p track heads out over its edge @p edge, as _half_piece_lanes counts ways. */
static uint HalfPieceWayOut(Track track, DiagDirection edge)
{
	return ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER][1] == edge ? 0 : 1;
}

static const JointTurnDriveTables &JointTurnTables()
{
	auto copy_segment = [](JointTurnDriveTable &table, uint segment, const RoadDriveEntry *from) {
		uint i = 0;
		for (; (from[i].x & (RDE_NEXT_TILE | RDE_TURNED)) == 0; i++) table[segment * JOINT_TURN_SEGMENT_FRAMES + i] = from[i];
		for (uint j = i; j < JOINT_TURN_SEGMENT_FRAMES; j++) table[segment * JOINT_TURN_SEGMENT_FRAMES + j] = from[i];
	};
	static const std::unique_ptr<JointTurnDriveTables> tables = [&copy_segment]() {
		auto built = std::make_unique<JointTurnDriveTables>();
		for (uint side = 0; side < 2; side++) {
			for (uint joint = 0; joint < 4; joint++) {
				const DiagDirection edge = static_cast<DiagDirection>(joint);
				const Trackdir reverse = _road_reverse_table[edge];
				const RoadDriveEntry *stock = _road_drive_data[RoadTramType::Road][(side << RVS_DRIVE_SIDE) + reverse];
				const std::array<Track, 2> pieces = PiecesMeetingEdge(edge);
				for (uint k = 0; k < HALF_PIECE_LANE_KINDS; k++) {
					for (Track track : pieces) {
						const uint p = track - TRACK_UPPER;
						JointTurnDriveTable &table = built->mixed[side][joint][p][k];
						copy_segment(table, 0, stock);
						copy_segment(table, 1, _half_piece_drive.turns[side][p][HalfPieceWayOut(track, edge)][k].data());
					}
					for (uint other_k = 0; other_k < HALF_PIECE_LANE_KINDS; other_k++) {
						JointTurnDriveTable &table = built->v[side][joint][k][other_k];
						copy_segment(table, 0, _half_piece_drive.turns[side][pieces[0] - TRACK_UPPER][HalfPieceWayOut(pieces[0], edge)][k].data());
						copy_segment(table, 1, _half_piece_drive.turns[side][pieces[1] - TRACK_UPPER][HalfPieceWayOut(pieces[1], edge)][other_k].data());
					}
				}
			}
		}
		return built;
	}();
	return *tables;
}

/** The edge a reversing trackdir @p td turns back at. */
static DiagDirection ReversingTrackdirEdge(Trackdir td)
{
	return static_cast<DiagDirection>((td & 1) | ((td >> 3) << 1));
}

/** Whether reversing trackdir @p td on @p tile turns back at a junction's joint, where JointTurnDriveData drives it. */
static bool IsJointTurn(TileIndex tile, Trackdir td)
{
	if (!IsRoadHalfPieceJunctionTile(tile) || IsLoneRoadHalfPieceTile(tile)) return false;
	return IsReversingRoadTrackdir(td) && ReversingTrackdirEdge(td) == GetRoadHalfPieceJoint(tile);
}

/** The joint turn back of junction tile @p tile on drive side @p side, its segments as JointTurnDriveTables orders them. */
static const RoadDriveEntry *JointTurnDriveData(TileIndex tile, uint side)
{
	const DiagDirection joint = GetRoadHalfPieceJoint(tile);
	const TrackBits pieces = GetRoadHalfPieces(tile);
	const Track first = FindFirstTrack(pieces);
	if (IsRoadHalfPieceMixedTile(tile)) {
		return JointTurnTables().mixed[side][to_underlying(joint)][first - TRACK_UPPER][HalfPieceLaneKind(tile, first)].data();
	}
	const Track second = FindFirstTrack(KillFirstBit(pieces));
	return JointTurnTables().v[side][to_underlying(joint)][HalfPieceLaneKind(tile, first)][HalfPieceLaneKind(tile, second)].data();
}

/**
 * The segment of a joint turn back a part that drove trackdir @p from on junction tile @p tile, or turned at frame
 * @p frame, turns on: the straight or first piece's is 0, the other piece's 1.
 */
static uint JointTurnSegment(TileIndex tile, std::optional<Trackdir> from, uint frame)
{
	if (!from.has_value()) return frame >= JOINT_TURN_SEGMENT_FRAMES ? 1 : 0;
	const Track track = TrackdirToTrack(*from);
	if (IsRoadHalfPieceMixedTile(tile)) return IsDiagonalTrack(track) ? 0 : 1;
	return track == FindFirstTrack(GetRoadHalfPieces(tile)) ? 0 : 1;
}

/**
 * The first frame of turn back @p dir on @p tile for a part that drove trackdir @p from to its edge: its element's
 * segment at a junction's joint, else the stock start.
 */
static uint JointTurnStartFrame(TileIndex tile, Trackdir from, Trackdir dir)
{
	if (!IsJointTurn(tile, dir)) return RVC_DEFAULT_START_FRAME;
	return JointTurnSegment(tile, from, 0) * JOINT_TURN_SEGMENT_FRAMES;
}

/** The trackdirs a part that turns back on its tile in state @p state at frame @p frame can leave by: its own element's at a joint. */
TrackdirBits JointTurnLeaveTrackdirs(TileIndex tile, uint8_t state, uint frame)
{
	if (state > RVSB_TRACKDIR_MASK || !IsJointTurn(tile, static_cast<Trackdir>(state))) return TRACKDIR_BIT_MASK;
	const TrackBits pieces = GetRoadHalfPieces(tile);
	const uint segment = JointTurnSegment(tile, std::nullopt, frame);
	if (IsRoadHalfPieceMixedTile(tile)) {
		const TrackBits straight = GetRoadHalfPieceStraight(tile) == ROAD_X ? TRACK_BIT_X : TRACK_BIT_Y;
		return TrackBitsToTrackdirBits(segment == 0 ? straight : pieces);
	}
	const TrackBits element = segment == 0 ? TrackToTrackBits(FindFirstTrack(pieces)) : KillFirstBit(pieces);
	return TrackBitsToTrackdirBits(element);
}

/** A step over one unit, as a part moves to @p x, @p y. */
static bool IsRoadVehJump(const RoadVehicle *v, int x, int y)
{
	return std::max(std::abs(x - v->x_pos), std::abs(y - v->y_pos)) > 1;
}

/** Counts part @p v's step within a tile to @p x, @p y for peeps_uturns, a hop apart when a re-seat or lane change caused it. */
static void CountPieceStep(const RoadVehicle *v, int x, int y)
{
	auto &stats = _road_veh_turn_stats;
	const bool hopping = !stats.hopping.empty() && stats.hopping.erase(v->index) != 0;
	if (!IsRoadHalfPieceTile(v->tile) || !IsRoadVehJump(v, x, y)) return;
	(hopping ? stats.piece_hops : stats.piece_jumps)++;
}

/** Counts part @p v's turn back at a junction's joint, starting at @p x, @p y on frame @p frame, for peeps_uturns. */
static void CountJointTurn(const RoadVehicle *v, int x, int y, uint frame)
{
	const uint kind = IsRoadHalfPieceMixedTile(v->tile) ? (frame < JOINT_TURN_SEGMENT_FRAMES ? 0 : 1) : 2;
	_road_veh_turn_stats.joint_turns[kind]++;
	if (IsRoadVehJump(v, x, y)) _road_veh_turn_stats.joint_jumps++;
}

/** Counts a jump as part @p v leaves its turn back at a junction's joint for @p x, @p y. */
static void CountJointTurnLeave(const RoadVehicle *v, int x, int y)
{
	if (IsRoadVehJump(v, x, y)) _road_veh_turn_stats.joint_jumps++;
}

/**
 * Counts the joint turn backs whose first frame is not one step from the end of the lane they turn from, or whose last
 * frame is not where the lane back starts, so a test proves no turn at a joint jumps (DESIGN.md Diagonal roads,
 * Junctions).
 * @param[out] checked The segments checked.
 * @return The segments that jump.
 */
uint CountJointTurnJumps(uint &checked)
{
	checked = 0;
	uint bad = 0;
	auto last_frame = [](const RoadDriveEntry *table) {
		uint i = 0;
		while ((table[i + 1].x & (RDE_NEXT_TILE | RDE_TURNED)) == 0) i++;
		return table[i];
	};
	auto check = [&](const RoadDriveEntry *turn, const RoadDriveEntry &lane_end, const RoadDriveEntry &lane_back) {
		checked++;
		const RoadDriveEntry &turn_end = last_frame(turn);
		const int in = std::max(std::abs(turn[0].x - lane_end.x), std::abs(turn[0].y - lane_end.y));
		const bool out = turn_end.x == lane_back.x && turn_end.y == lane_back.y;
		if (in != 1 || !out) bad++;
	};
	const JointTurnDriveTables &tables = JointTurnTables();
	for (uint side = 0; side < 2; side++) {
		for (uint joint = 0; joint < 4; joint++) {
			const DiagDirection edge = static_cast<DiagDirection>(joint);
			const Trackdir into = DiagDirToDiagTrackdir(edge);
			const Trackdir back = ReverseTrackdir(into);
			const RoadDriveEntry &straight_end = last_frame(_road_drive_data[RoadTramType::Road][(side << RVS_DRIVE_SIDE) + into]);
			const RoadDriveEntry &straight_back = _road_drive_data[RoadTramType::Road][(side << RVS_DRIVE_SIDE) + back][0];
			const std::array<Track, 2> pieces = PiecesMeetingEdge(edge);
			for (uint k = 0; k < HALF_PIECE_LANE_KINDS; k++) {
				std::array<const RoadDriveEntry *, 2> piece_ends{};
				std::array<const RoadDriveEntry *, 2> piece_backs{};
				for (uint i = 0; i < 2; i++) {
					const uint p = pieces[i] - TRACK_UPPER;
					const uint w = HalfPieceWayOut(pieces[i], edge);
					const HalfPiecePoints &lane = _half_piece_lanes[side][p][w][k];
					piece_ends[i] = &lane.points[lane.count - 1];
					piece_backs[i] = &_half_piece_lanes[side][p][w ^ 1][k].points[0];
					const JointTurnDriveTable &mixed = tables.mixed[side][joint][p][k];
					check(mixed.data(), straight_end, straight_back);
					check(mixed.data() + JOINT_TURN_SEGMENT_FRAMES, *piece_ends[i], *piece_backs[i]);
				}
				for (uint other_k = 0; other_k < HALF_PIECE_LANE_KINDS; other_k++) {
					const uint p = pieces[1] - TRACK_UPPER;
					const uint w = HalfPieceWayOut(pieces[1], edge);
					const HalfPiecePoints &other_lane = _half_piece_lanes[side][p][w][other_k];
					const JointTurnDriveTable &v = tables.v[side][joint][k][other_k];
					check(v.data(), *piece_ends[0], *piece_backs[0]);
					check(v.data() + JOINT_TURN_SEGMENT_FRAMES, other_lane.points[other_lane.count - 1], _half_piece_lanes[side][p][w ^ 1][other_k].points[0]);
				}
			}
		}
	}
	return bad;
}

/**
 * The piece drive table for a drive table index on a tile with half-tile pieces.
 * @param tile A tile with half-tile pieces.
 * @param table The drive table index: a trackdir, plus the drive side and overtaking bits.
 * @return The table, or nullptr where the tile has no piece for it or the stock table drives it, as on a lone piece.
 */
static const RoadDriveEntry *HalfPieceDriveData(TileIndex tile, uint table)
{
	if (IsLoneRoadHalfPieceTile(tile)) return nullptr;
	const uint side = (table >> RVS_DRIVE_SIDE) & 1;
	const Trackdir td = static_cast<Trackdir>(table & RVSB_TRACKDIR_MASK);
	const TrackBits pieces = GetRoadHalfPieces(tile);
	if (IsReversingRoadTrackdir(td)) {
		const DiagDirection edge = ReversingTrackdirEdge(td);
		if (IsJointTurn(tile, td)) return JointTurnDriveData(tile, side);
		const TrackBits meeting = pieces & RoadHalfPiecesMeeting(DiagDirToRoadBits(edge));
		if (meeting == TRACK_BIT_NONE) return nullptr;
		const Track track = FindFirstTrack(meeting);
		const uint p = track - TRACK_UPPER;
		const uint w = ROAD_HALF_PIECE_EDGES[p][1] == edge ? 0 : 1;
		const uint k = HalfPieceLaneKind(tile, track);
		if (IsRoadHalfPiecePairTile(tile) && pieces != meeting) {
			/* A pair's pieces each carry one way, so a turn crosses the median onto the other one. */
			return _half_piece_drive.u_turns[side][p][w][k][HalfPieceLaneKind(tile, static_cast<Track>(track ^ 1))].data();
		}
		return _half_piece_drive.turns[side][p][w][k].data();
	}
	if (IsRoadHalfPieceJunctionTurn(tile, TrackdirToTrack(td))) return JunctionTurnDriveData(tile, side, td);
	if (IsStraightRoadTrackdir(td)) return nullptr;
	const HalfPieceWay &way = _half_piece_ways[td];
	const Track track = static_cast<Track>(TRACK_UPPER + way.piece);
	if (!HasBit(pieces, track)) return nullptr;
	return _half_piece_drive.ways[side][way.piece][way.Index()][HalfPieceLaneKind(tile, track)].data();
}

/**
 * The drive table of a plain straight road tile one of whose halves a piece's bend spreads into (DESIGN.md Diagonal
 * roads, Map), read on every step: only an exactly straight normal road tile reads its neighbours.
 * @param tile Any tile.
 * @param table The drive table index: a straight or reversing trackdir, plus the drive side and overtaking bits.
 * @return The table, or nullptr where the stock straight drives it.
 */
static const RoadDriveEntry *BentStraightDriveData(TileIndex tile, uint table)
{
	const Trackdir td = static_cast<Trackdir>(table & RVSB_TRACKDIR_MASK);
	const bool turn = IsReversingRoadTrackdir(td);
	/* A reversing trackdir turns back at the edge its straight way leaves by. */
	const DiagDirection exit = turn ? ReversingTrackdirEdge(td) : TrackdirToExitdir(td);
	if (!MayHaveStraightBends(tile, exit)) return nullptr;
	const RoadStraightBends bends = GetRoadStraightBends(tile);
	const DiagDirection entry = ReverseDiagDir(exit);
	const uint a = StraightBendIndex(bends[to_underlying(entry)]);
	const uint b = StraightBendIndex(bends[to_underlying(exit)]);
	if (a == 0 && b == 0) return nullptr;
	const uint side = (table >> RVS_DRIVE_SIDE) & 1;
	if (turn) return _half_piece_drive.straight_turns[side][to_underlying(entry)][a][b].data();
	return _half_piece_drive.straights[side][to_underlying(entry)][a][b].data();
}

/** Frames of a drive table, up to its end marker. */
static int DriveTableFrames(const RoadDriveEntry *table)
{
	int frames = 0;
	while ((table[frames].x & (RDE_NEXT_TILE | RDE_TURNED)) == 0) frames++;
	return frames;
}

/**
 * The drive table a road vehicle follows on a tile: a piece's own on a tile with half-tile pieces, else the stock one.
 * @param rtt Road or tram.
 * @param tile The tile driven.
 * @param table The drive table index: a trackdir or road stop state, plus the drive side and overtaking bits.
 * @return The table's first entry.
 */
static const RoadDriveEntry *RoadDriveData(RoadTramType rtt, TileIndex tile, uint table)
{
	if (rtt == RoadTramType::Road && table < 2 * TRACKDIR_END) {
		const RoadDriveEntry *own = nullptr;
		if (IsRoadHalfPieceTile(tile)) {
			own = HalfPieceDriveData(tile, table);
		} else if (const Trackdir td = static_cast<Trackdir>(table & RVSB_TRACKDIR_MASK); IsStraightRoadTrackdir(td) || IsReversingRoadTrackdir(td)) {
			own = BentStraightDriveData(tile, table);
		}
		if (own != nullptr) return own;
	}
	return _road_drive_data[rtt][table];
}

/** Whether front @p v's frame lies inside its tile's drive table for lane @p overtaking, so a lane change reads none past its end. */
static bool FrameInLane(const RoadVehicle *v, uint8_t overtaking)
{
	const uint table = (v->state + (to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE)) ^ overtaking;
	const RoadDriveEntry *rd = RoadDriveData(GetRoadTramType(v->roadtype), v->tile, table);
	for (uint i = 0; i <= v->frame; i++) {
		if (rd[i].x & RDE_NEXT_TILE) return false;
	}
	return true;
}

/**
 * Whether overtaking front @p v can end where it stands near a light: every part off the pieces, its frame inside its
 * own lane's drive table, and no other vehicle where that lane puts it, so the snap back drops it onto nobody.
 */
static bool OvertakeEndsClear(const RoadVehicle *v)
{
	const uint side = to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE;
	for (const RoadVehicle *part = v; part != nullptr; part = part->Next()) {
		if (IsHalfPieceDriveState(part) || part->state >= RVSB_IN_ROAD_STOP || !FrameInLane(part, 0)) return false;
		const RoadDriveEntry &rd = RoadDriveData(GetRoadTramType(part->roadtype), part->tile, part->state + side)[part->frame];
		const int x = TileX(part->tile) * TILE_SIZE + (rd.x & 15);
		const int y = TileY(part->tile) * TILE_SIZE + (rd.y & 15);
		for (const RoadVehicle *u : VehiclesNearTileXY<VehicleType::Road>(x, y, 8)) {
			if (u->First() == v || u->IsInDepot() || std::abs(u->z_pos - part->z_pos) >= 6) continue;
			/* One that may stand there for good is overlapped, as the blocked backstop drives through it. */
			const RoadVehicle *front = u->First();
			if (front->vehstatus.Any({VehState::Stopped, VehState::Crashed}) || front->breakdown_ctr == 1) continue;
			const int dx = std::abs(u->x_pos - x);
			const int dy = std::abs(u->y_pos - y);
			if (std::max(dx, dy) < 8 && std::min(dx, dy) < 4) return false;
		}
	}
	return true;
}

/** The frame of drive-through stop @p tile, driven on @p td by a @p rtt vehicle, where a front stops for @p line, else the stock frame. */
static int DriveThroughStopFrameFor(TileIndex tile, Trackdir td, RoadTramType rtt, std::optional<int> line)
{
	if (!line.has_value()) return RVC_DRIVE_THROUGH_STOP_FRAME;
	const DiagDirection heading = TrackdirToExitdir(td);
	const uint side = to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE;
	const RoadDriveEntry *rd = RoadDriveData(rtt, tile, side + td);
	int frame = 0;
	for (int f = 1; f <= static_cast<int>(RVC_DRIVE_THROUGH_STOP_FRAME); f++) {
		if (UnitsToTileEdge(heading, rd[f].x & 15, rd[f].y & 15) < *line) break;
		frame = f;
	}
	return frame;
}

int DriveThroughStopFrame(const RoadVehicle *v, TileIndex tile, Trackdir td)
{
	const std::optional<int> line = DriveThroughStopLine(v, tile, TrackdirToExitdir(td));
	return DriveThroughStopFrameFor(tile, td, GetRoadTramType(v->roadtype), line);
}

int DriveThroughStopFrontUnits(TileIndex tile, Trackdir td, RoadTramType rtt, std::optional<int> line)
{
	const int frame = DriveThroughStopFrameFor(tile, td, rtt, line);
	const uint side = to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE;
	const RoadDriveEntry *rd = RoadDriveData(rtt, tile, side + td);
	return UnitsToTileEdge(TrackdirToExitdir(td), rd[frame].x & 15, rd[frame].y & 15);
}

/**
 * Whether front @p v, in a drive-through stop for its order, stands where it stops (DriveThroughStopFrame). Past that
 * frame up to the stock one counts too, for a stop whose frame moved back as a crosswalk beside it was built.
 */
static bool AtDriveThroughStopFrame(const RoadVehicle *v)
{
	const int frame = DriveThroughStopFrame(v, v->tile, static_cast<Trackdir>(v->state & RVSB_ROAD_STOP_TRACKDIR_MASK));
	if (v->frame == frame) return true;
	if (v->frame < frame || v->frame > RVC_DRIVE_THROUGH_STOP_FRAME) return false;
	return !HasBit(v->state, RVS_ENTERED_STOP) || v->current_order.IsType(OT_LEAVESTATION);
}

/** Where a straight road's lane runs across its tile for traffic moving @p dir, as the drive tables lay it. */
static int StraightRoadLaneAcross(DiagDirection dir)
{
	const uint table = (to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE) + DiagDirToDiagTrackdir(dir);
	const RoadDriveEntry &entry = _road_drive_data[RoadTramType::Road][table][0];
	return DiagDirToAxis(dir) == Axis::X ? entry.y : entry.x;
}

static bool RoadVehLeaveDepot(RoadVehicle *v, bool first)
{
	/* Don't leave unless v and following wagons are in the depot. */
	for (const RoadVehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->state != RVSB_IN_DEPOT || u->tile != v->tile) return false;
	}

	DiagDirection dir = GetRoadDepotDirection(v->tile);
	v->direction = DiagDirToDir(dir);

	Trackdir tdir = DiagDirToDiagTrackdir(dir);
	const RoadDriveEntry *rdp = _road_drive_data[GetRoadTramType(v->roadtype)][(to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE) + tdir];

	int x = TileX(v->tile) * TILE_SIZE + (rdp[RVC_DEPOT_START_FRAME].x & 0xF);
	int y = TileY(v->tile) * TILE_SIZE + (rdp[RVC_DEPOT_START_FRAME].y & 0xF);

	if (first) {
		/* We are leaving a depot, but have to go to the exact same one; re-enter */
		if (v->current_order.IsType(OT_GOTO_DEPOT) && v->tile == v->dest_tile) {
			VehicleEnterDepot(v);
			return true;
		}

		if (RoadVehFindCloseTo(v, x, y, v->direction, false) != nullptr) return true;

		if (!v->IsCompanyVan()) {
			VehicleServiceInDepot(v);
			v->LeaveUnbunchingDepot();
		}

		StartRoadVehSound(v);

		/* Vehicle is about to leave a depot */
		v->cur_speed = 0;
	}

	v->vehstatus.Reset(VehState::Hidden);
	v->InvalidateImageCache();
	v->state = tdir;
	v->frame = RVC_DEPOT_START_FRAME;
	v->UpdateIsDrawn();

	v->x_pos = x;
	v->y_pos = y;
	v->UpdatePosition();
	v->UpdateInclination(true, true);

	InvalidateWindowData(WindowClass::VehicleDepot, v->tile.base());

	return true;
}

Trackdir RoadVehicleStartTrackdir(TileIndex tile, RoadTramType rtt)
{
	const TrackdirBits trackdirs = GetTileTrackdirBits(tile, TransportType::Road, rtt);
	const TrackdirBits straight = trackdirs & STRAIGHT_ROAD_TRACKDIRS;
	assert(straight != TRACKDIR_BIT_NONE);
	return FindFirstTrackdir(straight);
}

/** Put @p v at the start of @p tile, which has straight road along @p tdir, as if it just drove onto the tile. */
void PlaceRoadVehicleOnRoad(RoadVehicle *v, TileIndex tile, Trackdir tdir)
{
	const RoadDriveEntry *rdp = RoadDriveData(GetRoadTramType(v->roadtype), tile, (to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE) + tdir);

	v->direction = DiagDirToDir(TrackdirToExitdir(tdir));
	v->state = tdir;
	v->frame = RVC_DEFAULT_START_FRAME;
	v->vehstatus.Reset(VehState::Hidden);
	v->InvalidateImageCache();
	v->x_pos = TileX(tile) * TILE_SIZE + (rdp[RVC_DEFAULT_START_FRAME].x & 0xF);
	v->y_pos = TileY(tile) * TILE_SIZE + (rdp[RVC_DEFAULT_START_FRAME].y & 0xF);
	v->z_pos = GetSlopePixelZ(v->x_pos, v->y_pos, true);
	v->UpdateIsDrawn();
	v->UpdatePosition();
	v->UpdateInclination(true, true);
}

/**
 * The way a following part takes on @p tile when the part ahead already drove on past it, as it can after a short
 * piece or a piece's table changing under the parts: the way it enters that leads nearest the part ahead.
 * @param v The following part.
 * @param prev The part ahead.
 * @param tile The tile @p v enters.
 * @param entry_dir The direction @p v enters it in.
 * @param ahead The way the part ahead drives on its own tile, kept when @p v can take it.
 * @return The way to take.
 */
static Trackdir TrackdirTowardsPartAhead(const RoadVehicle *v, const RoadVehicle *prev, TileIndex tile, DiagDirection entry_dir, Trackdir ahead)
{
	static const RoadBits track_edges[] = {ROAD_X, ROAD_Y, {RoadBit::NW, RoadBit::NE}, {RoadBit::SW, RoadBit::SE}, {RoadBit::NW, RoadBit::SW}, {RoadBit::NE, RoadBit::SE}};
	if (IsReversingRoadTrackdir(ahead)) return ahead;
	/* The usual case, read from the road bits alone: the part ahead's way leads on from where this part enters. A piece tile's bits cover its corners, not its ways. */
	const RoadBits edges = track_edges[TrackdirToTrack(ahead)];
	const bool bits_hold_way = !IsRoadHalfPieceTile(tile) && (GetAnyRoadBits(tile, GetRoadTramType(v->roadtype), false) & edges) == edges;
	if (bits_hold_way && HasTrackdir(DiagdirReachesTrackdirs(entry_dir), ahead)) return ahead;
	const TrackStatus ts = RoadVehTrackStatus(v, tile);
	const TrackdirBits reachable = ts.trackdirs & DiagdirReachesTrackdirs(entry_dir);
	if (reachable == TRACKDIR_BIT_NONE || HasTrackdir(reachable, ahead)) return ahead;
	Trackdir best = ahead;
	uint best_distance = UINT_MAX;
	for (Trackdir td : SetTrackdirBitIterator(reachable)) {
		const uint distance = DistanceManhattan(TileAddByDiagDir(tile, TrackdirToExitdir(td)), prev->tile);
		if (distance >= best_distance) continue;
		best = td;
		best_distance = distance;
	}
	return best;
}

/**
 * Whether the part ahead of following part @p v turned back at the edge @p v reaches toward @p ahead. It stands on the
 * tile @p v leaves, or, after a turn back shorter than the parts' spacing on a piece, it left that tile by another edge.
 */
static bool PartAheadTurnedBack(const RoadVehicle *v, const RoadVehicle *prev, TileIndex ahead)
{
	if (prev->tile == v->tile) return true;
	if (prev->tile == ahead) return false;
	uint8_t prev_state = prev->state;
	if (IsInsideMM(prev_state, RVSB_IN_DT_ROAD_STOP, RVSB_IN_DT_ROAD_STOP_END)) prev_state &= RVSB_ROAD_STOP_TRACKDIR_MASK;
	if (prev_state >= TRACKDIR_END) return false;
	Trackdir heading = static_cast<Trackdir>(prev_state);
	if (IsReversingRoadTrackdir(heading)) heading = static_cast<Trackdir>(heading - 6);
	const DiagDirection entered_by = TrackdirToExitdir(ReverseTrackdir(heading));
	return TileAddByDiagDir(prev->tile, entered_by) == v->tile;
}

/**
 * The way following part @p v leaves its turn back on its tile by, read from the map as its front chose it: the part
 * ahead's when it is still on the tile, else the one leading nearest that part, or INVALID_TRACKDIR when none leads off.
 */
static Trackdir TurnedBackWayFromMap(const RoadVehicle *v, const RoadVehicle *prev, DiagDirection entry_dir)
{
	const TrackStatus ts = RoadVehTrackStatus(v, v->tile);
	TrackdirBits ways = ts.trackdirs & DiagdirReachesTrackdirs(entry_dir);
	if (GetRoadTramType(v->roadtype) == RoadTramType::Road) ways &= JointTurnLeaveTrackdirs(v->tile, v->state, v->frame);
	if (ways == TRACKDIR_BIT_NONE) return INVALID_TRACKDIR;
	if (prev->tile == v->tile && prev->state < TRACKDIR_END && HasTrackdir(ways, static_cast<Trackdir>(prev->state))) return static_cast<Trackdir>(prev->state);
	/* Two tiles off on a diagonal, a straight and a curve lie equally near, so the tile the part ahead came from decides. */
	const std::optional<Trackdir> prev_td = PartTrackdir(prev);
	if (prev_td.has_value()) {
		/* A part ahead turning back heads the way it came in. */
		const Trackdir prev_heading = IsReversingRoadTrackdir(*prev_td) ? static_cast<Trackdir>(*prev_td - 6) : *prev_td;
		const TileIndex prev_from = TileAddByDiagDir(prev->tile, TrackdirToExitdir(ReverseTrackdir(prev_heading)));
		for (Trackdir td : SetTrackdirBitIterator(ways)) {
			if (TileAddByDiagDir(v->tile, TrackdirToExitdir(td)) == prev_from) return td;
		}
	}
	Trackdir best = INVALID_TRACKDIR;
	uint best_distance = UINT_MAX;
	for (Trackdir td : SetTrackdirBitIterator(ways)) {
		const uint distance = DistanceManhattan(TileAddByDiagDir(v->tile, TrackdirToExitdir(td)), prev->tile);
		if (distance >= best_distance) continue;
		best = td;
		best_distance = distance;
	}
	return best;
}

static Trackdir FollowPreviousRoadVehicle(const RoadVehicle *v, const RoadVehicle *prev, TileIndex tile, DiagDirection entry_dir, bool already_reversed)
{
	const bool road = GetRoadTramType(v->roadtype) == RoadTramType::Road;
	if (!already_reversed && (road ? PartAheadTurnedBack(v, prev, tile) : prev->tile == v->tile)) {
		/* If the previous vehicle is on the same tile as this vehicle is
		 * then it must have reversed. */
		return _road_reverse_table[entry_dir];
	}

	/* A part longer than a turn back reaches the tile the part ahead turns on while it still turns there. It drives to
	 * the edge the turn starts at, since taking the turn now would turn it a tile short, behind the parts ahead. */
	if (road && !already_reversed && prev->tile == tile) {
		const std::optional<Trackdir> prev_td = PartTrackdir(prev);
		if (prev_td.has_value() && IsReversingRoadTrackdir(*prev_td)) {
			const DiagDirection turn_edge = TrackdirToExitdir(static_cast<Trackdir>(*prev_td - 6));
			const TrackStatus ts = RoadVehTrackStatus(v, tile);
			for (Trackdir td : SetTrackdirBitIterator(ts.trackdirs & DiagdirReachesTrackdirs(entry_dir))) {
				if (TrackdirToExitdir(td) == turn_edge) return td;
			}
		}
	}

	/* A turn back can be shorter than the parts' spacing, so the part ahead may have left the tile already, straight back
	 * where the stock table below would send this part round a curve the tile lacks. */
	if (already_reversed && ((road && IsHalfPieceDrivenTile(v->tile)) || prev->tile != v->tile)) {
		const Trackdir td = TurnedBackWayFromMap(v, prev, entry_dir);
		if (td != INVALID_TRACKDIR) return td;
	}

	if (GetRoadTramType(v->roadtype) == RoadTramType::Road && IsRoadHalfPieceTile(tile) && !IsRoadHalfPieceJunctionTile(tile)) {
		/* A piece is driven in a few frames, so the part ahead can be a tile further on.
		 * The piece across the edge crossed is the way. */
		const TrackBits meeting = GetRoadHalfPieces(tile) & RoadHalfPiecesMeeting(DiagDirToRoadBits(ReverseDiagDir(entry_dir)));
		if (meeting == TRACK_BIT_NONE) return INVALID_TRACKDIR;
		/* A part follows the part ahead past a one way change, as on a stock road. */
		return TrackEnterdirToTrackdir(FindFirstTrack(meeting), entry_dir);
	}

	uint8_t prev_state = prev->state;
	Trackdir dir;

	if (prev_state == RVSB_WORMHOLE || prev_state == RVSB_IN_DEPOT) {
		DiagDirection diag_dir = DiagDirection::Invalid;

		if (IsTileType(tile, TileType::TunnelBridge)) {
			diag_dir = GetTunnelBridgeDirection(tile);
		} else if (IsRoadDepotTile(tile)) {
			diag_dir = ReverseDiagDir(GetRoadDepotDirection(tile));
		}

		if (diag_dir == DiagDirection::Invalid) return INVALID_TRACKDIR;
		dir = DiagDirToDiagTrackdir(diag_dir);
	} else {
		if (already_reversed && (prev->tile != tile || (prev_state < TRACKDIR_END && IsReversingRoadTrackdir((Trackdir)prev_state)))) {
			/*
			 * The vehicle has reversed, but did not go straight back.
			 * It immediately turn onto another tile. This means that
			 * the roadstate of the previous vehicle cannot be used
			 * as the direction we have to go with this vehicle.
			 *
			 * Next table is build in the following way:
			 *  - first row for when the vehicle in front went to the northern or
			 *    western tile, second for southern and eastern.
			 *  - columns represent the entry direction.
			 *  - cell values are determined by the Trackdir one has to take from
			 *    the entry dir (column) to the tile in north or south by only
			 *    going over the trackdirs used for turning 90 degrees, i.e.
			 *    TRACKDIR_{UPPER,RIGHT,LOWER,LEFT}_{N,E,S,W}.
			 */
			bool north;
			if (prev->tile != tile) {
				north = prev->tile < tile;
			} else {
				north = (prev_state == TRACKDIR_RVREV_NW || prev_state == TRACKDIR_RVREV_NE);
			}
			static const DiagDirectionIndexArray<Trackdir> reversed_turn_lookup[2] = {
				{ TRACKDIR_UPPER_W, TRACKDIR_RIGHT_N, TRACKDIR_LEFT_N,  TRACKDIR_UPPER_E },
				{ TRACKDIR_RIGHT_S, TRACKDIR_LOWER_W, TRACKDIR_LOWER_E, TRACKDIR_LEFT_S  }};
			dir = reversed_turn_lookup[north ? 0 : 1][ReverseDiagDir(entry_dir)];
		} else if (HasBit(prev_state, RVS_IN_DT_ROAD_STOP)) {
			dir = (Trackdir)(prev_state & RVSB_ROAD_STOP_TRACKDIR_MASK);
		} else if (prev_state < TRACKDIR_END) {
			dir = (Trackdir)prev_state;
			if (prev->tile != tile) dir = TrackdirTowardsPartAhead(v, prev, tile, entry_dir, dir);
		} else {
			return INVALID_TRACKDIR;
		}
	}

	/* Do some sanity checking. */
	static const RoadBits required_roadbits[] = {
		ROAD_X,
		ROAD_Y,
		{RoadBit::NW, RoadBit::NE},
		{RoadBit::SW, RoadBit::SE},
		{RoadBit::NW, RoadBit::SW},
		{RoadBit::NE, RoadBit::SE},
		ROAD_X,
		ROAD_Y,
	};
	RoadBits required = required_roadbits[dir & 0x07];

	if (!required.Any(GetAnyRoadBits(tile, GetRoadTramType(v->roadtype), false))) {
		dir = INVALID_TRACKDIR;
	}

	return dir;
}

/**
 * Can a tram track build without destruction on the given tile?
 * @param c the company that would be building the tram tracks
 * @param t the tile to build on.
 * @param rt the tram type to build.
 * @param r the road bits needed.
 * @return true when a track track can be build on 't'
 */
static bool CanBuildTramTrackOnTile(CompanyID c, TileIndex t, RoadType rt, RoadBits r)
{
	/* The 'current' company is not necessarily the owner of the vehicle. */
	AutoRestoreBackup cur_company(_current_company, c);
	return Command<Commands::BuildRoad>::Do(DoCommandFlag::NoWater, t, r, rt, {}, TownID::Invalid(), BuildRoadFlags::None).Succeeded();
}

static bool IsRoadVehicleOnOtherSideOfRoad(const RoadVehicle *v)
{
	bool is_right;
	switch (DirToDiagDir(v->direction)) {
		case DiagDirection::NE:
			is_right = ((TILE_UNIT_MASK & v->y_pos) == 9);
			break;
		case DiagDirection::SE:
			is_right = ((TILE_UNIT_MASK & v->x_pos) == 9);
			break;
		case DiagDirection::SW:
			is_right = ((TILE_UNIT_MASK & v->y_pos) == 5);
			break;
		case DiagDirection::NW:
			is_right = ((TILE_UNIT_MASK & v->x_pos) == 5);
			break;
		default:
			NOT_REACHED();
	}

	return is_right != (bool) _settings_game.vehicle.road_side;
}

struct FinishOvertakeData {
	Direction direction;
	const RoadVehicle *v;
	int min_coord;
	int max_coord;
	uint8_t not_road_pos;
	RoadTypeCollisionMode collision_mode;

	bool operator()(const RoadVehicle *rv) const;
};

bool FinishOvertakeData::operator()(const RoadVehicle *v) const
{
	if (v->First() == this->v) return false;
	if (!_collision_mode_roadtypes[this->collision_mode].Test(v->roadtype)) return false;

	/* Check if other vehicle is behind */
	switch (DirToDiagDir(v->direction)) {
		case DiagDirection::NE:
		case DiagDirection::SW:
			if ((v->y_pos & TILE_UNIT_MASK) == this->not_road_pos) return false;
			if (v->x_pos >= this->min_coord && v->x_pos <= this->max_coord) return true;
			break;
		case DiagDirection::SE:
		case DiagDirection::NW:
			if ((v->x_pos & TILE_UNIT_MASK) == this->not_road_pos) return false;
			if (v->y_pos >= this->min_coord && v->y_pos <= this->max_coord) return true;
			break;
		default:
			NOT_REACHED();
	}
	return false;
}

static void RoadVehCheckFinishOvertake(RoadVehicle *v)
{
	/* Cancel overtake if the vehicle is broken or about to break down */
	if (v->breakdown_ctr != 0) {
		v->SetRoadVehicleOvertaking(0);
		return;
	}

	FinishOvertakeData od;
	od.direction = v->direction;
	od.v = v;
	od.collision_mode = GetRoadTypeInfo(v->roadtype)->collision_mode;

	const RoadVehicle *last = v->Last();
	const int front_margin = 10;
	const int back_margin = 10;
	DiagDirection dir = DirToDiagDir(v->direction);
	switch (dir) {
		case DiagDirection::NE:
			od.min_coord = v->x_pos - front_margin;
			od.max_coord = last->x_pos + back_margin;
			od.not_road_pos = (_settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right ? 5 : 9);
			break;
		case DiagDirection::SE:
			od.min_coord = last->y_pos - back_margin;
			od.max_coord = v->y_pos + front_margin;
			od.not_road_pos = (_settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right ? 5 : 9);
			break;
		case DiagDirection::SW:
			od.min_coord = last->x_pos - back_margin;
			od.max_coord = v->x_pos + front_margin;
			od.not_road_pos = (_settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right ? 9 : 5);
			break;
		case DiagDirection::NW:
			od.min_coord = v->y_pos - front_margin;
			od.max_coord = last->y_pos + back_margin;
			od.not_road_pos = (_settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right ? 9 : 5);
			break;
		default:
			NOT_REACHED();
	}

	TileIndexDiffC ti = TileIndexDiffCByDiagDir(DirToDiagDir(v->direction));
	bool check_ahead = true;
	int tiles_behind = 1 + CeilDiv(v->gcache.cached_total_length, TILE_SIZE);

	TileIndex check_tile = v->tile;
	if (IsTileType(check_tile, TileType::TunnelBridge)) {
		TileIndex ahead = GetOtherTunnelBridgeEnd(check_tile);
		if (v->state == RVSB_WORMHOLE) {
			check_ahead = false;
		}
		if (GetTunnelBridgeDirection(check_tile) == dir) {
			check_ahead = false;
		} else if (GetTunnelBridgeDirection(check_tile) == ReverseDiagDir(dir)) {
			std::swap(ahead, check_tile);
		}

		if (HasVehicleOnTile<VehicleType::Road>(ahead, od)) return;
		if (HasVehicleOnTile<VehicleType::Road>(check_tile, od)) return;
		tiles_behind -= 1 + DistanceManhattan(check_tile, TileVirtXY(v->x_pos, v->y_pos));
		check_tile = TileAddWrap(check_tile, -ti.x, -ti.y);
	}

	if (check_ahead) {
		TileIndex ahead_tile = TileAddWrap(check_tile, ti.x, ti.y);
		if (ahead_tile != INVALID_TILE) {
			if (HasVehicleOnTile<VehicleType::Road>(ahead_tile, od)) return;
			if (IsTileType(ahead_tile, TileType::TunnelBridge) && HasVehicleOnTile<VehicleType::Road>(GetOtherTunnelBridgeEnd(ahead_tile), od)) return;
		}
	}

	for (; check_tile != INVALID_TILE && tiles_behind > 0; tiles_behind--, check_tile = TileAddWrap(check_tile, -ti.x, -ti.y)) {
		if (HasVehicleOnTile<VehicleType::Road>(check_tile, od)) return;
		if (IsTileType(check_tile, TileType::TunnelBridge)) {
			TileIndex other_end = GetOtherTunnelBridgeEnd(check_tile);
			tiles_behind -= DistanceManhattan(other_end, check_tile);
			if (HasVehicleOnTile<VehicleType::Road>(other_end, od)) return;
			check_tile = other_end;
		}
	}

	/* road on the normal side is clear, finish overtake */
	v->SetRoadVehicleOvertaking(0);
}

/**
 * Ends an overtake along a run of half-tile pieces once nothing drives its own lane beside the vehicle. Pieces of a
 * run share their lanes' x + y, or y - x on the left and right pieces, so a lane is one line across the run's tiles.
 * @param v The overtaking vehicle, driving along a piece.
 */
static void RoadVehCheckFinishOvertakeHalfPiece(RoadVehicle *v)
{
	if (v->breakdown_ctr != 0) {
		v->SetRoadVehicleOvertaking(0);
		return;
	}

	const Trackdir td = static_cast<Trackdir>(v->state);
	const HalfPieceWay &way = _half_piece_ways[td];
	const bool sum_lane = way.piece < 2;
	auto lane_of = [sum_lane](int x, int y) { return sum_lane ? x + y : y - x; };
	auto along_of = [sum_lane](int x, int y) { return sum_lane ? y - x : x + y; };
	const int lane_own = lane_of(TileX(v->tile) * TILE_SIZE, TileY(v->tile) * TILE_SIZE) +
			(_settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right ? way.lane : _half_piece_ways[td ^ 8].lane);

	const RoadVehicle *last = v->Last();
	const int margin = 10;
	const int along_min = std::min(along_of(v->x_pos, v->y_pos), along_of(last->x_pos, last->y_pos)) - margin;
	const int along_max = std::max(along_of(v->x_pos, v->y_pos), along_of(last->x_pos, last->y_pos)) + margin;
	const RoadTypeCollisionMode collision_mode = GetRoadTypeInfo(v->roadtype)->collision_mode;
	auto in_own_lane = [&](const RoadVehicle *w) {
		if (w->First() == v || !_collision_mode_roadtypes[collision_mode].Test(w->roadtype)) return false;
		const int along = along_of(w->x_pos, w->y_pos);
		return along >= along_min && along <= along_max && std::abs(lane_of(w->x_pos, w->y_pos) - lane_own) <= 3;
	};

	std::array<TileIndex, 8> tiles{};
	uint count = 0;
	auto add_tile = [&](TileIndex tile) {
		if (!IsValidTile(tile) || count == tiles.size() || std::find(tiles.begin(), tiles.begin() + count, tile) != tiles.begin() + count) return;
		tiles[count++] = tile;
	};
	TileIndex ahead;
	const bool run_on = HalfPieceRunAhead(v->tile, td, ahead) != INVALID_TRACKDIR;
	if (run_on) add_tile(ahead);
	for (const RoadVehicle *w = v; w != nullptr; w = w->Next()) add_tile(w->tile);
	if (last->state <= RVSB_TRACKDIR_MASK) add_tile(TileAddByDiagDir(last->tile, TrackdirToExitdir(ReverseTrackdir(static_cast<Trackdir>(last->state)))));

	for (uint i = 0; i < count; i++) {
		if (HasVehicleOnTile<VehicleType::Road>(tiles[i], in_own_lane)) return;
	}
	/* Past the run's end the lanes leave the piece's lines, so anything close ahead not coming the other way counts. */
	auto close_ahead = [&](const RoadVehicle *w) {
		if (w->First() == v || !_collision_mode_roadtypes[collision_mode].Test(w->roadtype)) return false;
		const DirDiff turn = DirDifference(w->direction, v->direction);
		if (turn != DirDiff::Same && turn != DirDiff::Left45 && turn != DirDiff::Right45) return false;
		return std::max(std::abs(w->x_pos - v->x_pos), std::abs(w->y_pos - v->y_pos)) <= margin;
	};
	if (!run_on && IsValidTile(ahead) && HasVehicleOnTile<VehicleType::Road>(ahead, close_ahead)) return;
	if (!MoveHalfPieceFramesAcross(v, 0, false)) return;
	v->SetRoadVehicleOvertaking(0);
}

inline uint8_t IncreaseOvertakingCounter(RoadVehicle *v)
{
	if (v->overtaking_ctr != 255) v->overtaking_ctr++;
	return v->overtaking_ctr;
}

static bool CheckRestartLoadingAtRoadStop(RoadVehicle *v)
{
	if (v->GetNumOrders() < 1 || !Company::Get(v->owner)->settings.remain_if_next_order_same_station) return false;

	if (v->cur_implicit_order_index < v->GetNumOrders() && v->GetOrder(v->cur_implicit_order_index)->IsType(OT_IMPLICIT)) return false;

	StationID station_id = v->current_order.GetDestination().ToStationID();
	VehicleOrderID next_order_idx = AdvanceOrderIndexDeferred(v, v->cur_implicit_order_index);
	const Order *next_order = v->GetOrder(next_order_idx);
	FlushAdvanceOrderIndexDeferred(v, false);
	if (next_order != nullptr && next_order->IsType(OT_GOTO_STATION) && next_order->GetDestination() == station_id &&
			(next_order->GetRoadVehTravelDirection() == DiagDirection::Invalid || next_order->GetRoadVehTravelDirection() == DirToDiagDir(v->direction)) &&
			!(next_order->GetNonStopType() & ONSF_NO_STOP_AT_DESTINATION_STATION) &&
			IsInfraTileUsageAllowed(VehicleType::Road, v->owner, v->tile) &&
			GetRoadStopType(v->tile) == (v->IsBus() ? RoadStopType::Bus : RoadStopType::Truck) &&
			GetStationIndex(v->tile) == station_id) {
		v->current_order.Free();
		ProcessOrders(v);

		/* Double check that order prediction was correct and v->current_order is now for the same station */
		if (v->current_order.IsType(OT_GOTO_STATION) && v->current_order.GetDestination() == station_id &&
				!(v->current_order.GetNonStopType() & ONSF_NO_STOP_AT_DESTINATION_STATION)) {
			v->last_station_visited = station_id;
			EnterLayBy(v, false);
			v->BeginLoading();
			return true;
		} else {
			/* Order prediction was incorrect, this should not be reached, just restore the leave station order */
			v->current_order.MakeLeaveStation();
			v->current_order.SetDestination(station_id);
		}
	}

	return false;
}

/**
 * A vehicle held up behind another in a drive-through stop it calls at loads where it stands.
 * @return Whether it began loading.
 */
static bool LoadBehindBlocker(RoadVehicle *v)
{
	if (v->cur_speed != 0 || !IsInsideMM(v->state, RVSB_IN_DT_ROAD_STOP, RVSB_IN_DT_ROAD_STOP_END)) return false;
	if (!v->current_order.ShouldStopAtStation(v, GetStationIndex(v->tile), false)) return false;
	if (!IsInfraTileUsageAllowed(VehicleType::Road, v->owner, v->tile) || v->current_order.IsType(OT_LEAVESTATION)) return false;
	if (GetRoadStopType(v->tile) != (v->IsBus() ? RoadStopType::Bus : RoadStopType::Truck)) return false;
	/* A yard's caller loads only once wholly inside, else its tail would hold up the street. */
	if (IsRoadYardTile(v->tile)) {
		for (const RoadVehicle *u = v; u != nullptr; u = u->Next()) {
			if (!IsRoadYardTile(u->tile)) return false;
		}
	}

	uint8_t cur_overtaking = IsRoadVehicleOnOtherSideOfRoad(v) ? RVSB_DRIVE_SIDE : 0;
	if (cur_overtaking != v->overtaking) v->SetRoadVehicleOvertaking(cur_overtaking);
	Station *st = Station::GetByTile(v->tile);
	v->last_station_visited = st->index;
	RoadVehArrivesAt(v, st);
	EnterLayBy(v, true);
	v->BeginLoading();
	if (IsRoadYardTile(v->tile)) _yard_stats.queued_loads++;
	TriggerRoadStopRandomisation(st, v->tile, StationRandomTrigger::VehicleArrives);
	TriggerRoadStopAnimation(st, v->tile, StationAnimationTrigger::VehicleArrives);
	return true;
}

/**
 * A yard caller held at a tile edge loads there and ends its order once loaded, since a stock order ends only when the vehicle drives on.
 * A vehicle held there that does not call turns, since heading in leads only to the dead end.
 */
static void HoldAtYardEdge(RoadVehicle *v)
{
	if (LoadBehindBlocker(v) || !IsRoadYardTile(v->tile)) return;
	if (v->current_order.IsType(OT_LEAVESTATION)) {
		if (CheckRestartLoadingAtRoadStop(v)) return;
		/* Its next order makes CheckRoadVehTurnAtStop turn it on this tile. */
		v->PlayLeaveStationSound();
		v->current_order.Free();
		return;
	}
	if (v->current_order.ShouldStopAtStation(v, GetStationIndex(v->tile), false)) return;
	RoadVehPathCache &path_cache = v->GetOrCreatePathCache();
	path_cache.clear();
	path_cache.push_front(v->tile, _road_reverse_table[TrackdirToExitdir(v->GetVehicleTrackdir())]);
}

static bool TurnCrossesSceneLine(const RoadVehicle *v, TileIndex tile, const SceneHoldLine &line, const RoadDriveEntry *rd, uint start_frame, Trackdir back_td);

/** Where a part turning back drives its turn, as the controller picks it and the light's ask reads it (DESIGN.md Diagonal roads). */
struct SceneTurnPlace {
	TileIndex tile; ///< The tile the turn is driven on.
	uint start_frame; ///< The turn table's first frame.
	bool waits; ///< A tram's front waits for track its company could build on the next tile.
};

/** Where part @p v turns on reversing trackdir @p dir at its tile's edge toward @p tile: a road vehicle on its own tile, a tram by its big or small loop. */
static SceneTurnPlace PlanTurnPlace(const RoadVehicle *v, TileIndex tile, Trackdir dir)
{
	if (!RoadTypeIsTram(v->roadtype)) {
		const uint start_frame = v->state <= RVSB_TRACKDIR_MASK ? JointTurnStartFrame(v->tile, static_cast<Trackdir>(v->state), dir) : RVC_DEFAULT_START_FRAME;
		return {v->tile, start_frame, false};
	}
	/* The road bits the tram needs on the next tile to turn round by the big corner loop. */
	RoadBits needed;
	switch (dir) {
		default: NOT_REACHED();
		case TRACKDIR_RVREV_NE: needed = ROAD_SW; break;
		case TRACKDIR_RVREV_SE: needed = ROAD_NW; break;
		case TRACKDIR_RVREV_SW: needed = ROAD_NE; break;
		case TRACKDIR_RVREV_NW: needed = ROAD_SE; break;
	}
	auto tile_turn_ok = [&]() -> bool {
		if (IsNormalRoadTile(tile)) {
			return !HasRoadWorks(tile) && HasTileAnyRoadType(tile, v->compatible_roadtypes) && (needed & GetRoadBits(tile, RoadTramType::Tram)) != ROAD_NONE;
		} else if (IsRoadCustomBridgeHeadTile(tile)) {
			return HasTileAnyRoadType(tile, v->compatible_roadtypes) && (needed & GetCustomBridgeHeadRoadBits(tile, RoadTramType::Tram) & ~DiagDirToRoadBits(GetTunnelBridgeDirection(tile))) != ROAD_NONE;
		}
		return false;
	};
	/* A following part loops where the part ahead went, though the next tile's track changed since, or the tram would
	 * split up. The front loops where it can drive over the next tile. */
	if ((v->Previous() != nullptr && v->Previous()->tile == tile) || (v->IsFrontEngine() && tile_turn_ok())) return {tile, RVC_DEFAULT_START_FRAME, false};
	/* The small loop turns on the track end, from an offset in the big loop's table, and never enters the next tile. */
	if (!v->IsFrontEngine() || !CanBuildTramTrackOnTile(v->owner, tile, v->roadtype, needed) || GetAnyRoadBits(v->tile, RoadTramType::Tram, false).Reset(needed).Any()) {
		return {v->tile, RVC_TURN_AROUND_START_FRAME_SHORT_TRAM, false};
	}
	return {tile, RVC_DEFAULT_START_FRAME, true};
}

/**
 * The stop of the scene line front @p v asks at before turning back on @p tile from frame @p start_frame of turn table
 * @p rd (DESIGN.md Diagonal roads): a line its frames sweep past, or one it comes back across until it faces along its
 * road, or for a tram's loop into the next tile, the line of the held stretch whose lanes it enters, or the line it crosses
 * looping into J. A front let in drives the turn the light granted, and one turning round on J asked there.
 */
static std::optional<RoadLightStop> SceneTurnAsk(const RoadVehicle *v, TileIndex tile, uint start_frame, const RoadDriveEntry *rd)
{
	if (!v->IsFrontEngine() || HasBit(v->rvflags, RVF_SCENE_LINE_LET_IN) || (tile == v->tile && IsRoadLightTile(tile))) return std::nullopt;
	const std::optional<Trackdir> td = PartTrackdir(v);
	if (!td.has_value() || IsReversingRoadTrackdir(*td)) return std::nullopt;
	const DiagDirection heading = TrackdirToExitdir(*td);
	/* A tram's loop onto a stub beside J was let in at its line with its way in. */
	if (RoadTypeIsTram(v->roadtype) && tile != v->tile && IsRoadLightTile(v->tile) && IsTramStubBeside(v->tile, heading)) return std::nullopt;
	if (IsRoadLightTile(tile)) {
		/* An arm holding at J's edge was asked there (RoadFindPathToDest). */
		if (RoadLightStopFor(v, tile, heading).has_value()) return std::nullopt;
		const std::optional<SceneHoldLine> line = SceneHoldLineOn(v->tile, heading);
		return line.has_value() ? std::optional<RoadLightStop>(line->stop) : std::nullopt;
	}
	const Trackdir back_td = tile == v->tile ? ReverseTrackdir(*td) : DiagDirToDiagTrackdir(ReverseDiagDir(heading));
	for (DiagDirection way : {heading, ReverseDiagDir(heading)}) {
		const std::optional<SceneHoldLine> line = SceneHoldLineOn(tile, way);
		if (!line.has_value()) continue;
		if (tile != v->tile || TurnCrossesSceneLine(v, tile, *line, rd, start_frame, back_td)) return line->stop;
	}
	return std::nullopt;
}

/**
 * Whether front @p v turning on @p tile on turn table @p rd from @p start_frame, then heading back on @p back_td until it
 * faces along its road, reaches a point past @p line.
 */
static bool TurnCrossesSceneLine(const RoadVehicle *v, TileIndex tile, const SceneHoldLine &line, const RoadDriveEntry *rd, uint start_frame, Trackdir back_td)
{
	const int tile_x = TileX(tile) * TILE_SIZE;
	const int tile_y = TileY(tile) * TILE_SIZE;
	Direction facing = v->direction;
	std::pair<int, int> last{v->x_pos, v->y_pos};
	/* Steps the front's facing as the controller slides it, and tells whether the step's point lies past the line. */
	const auto step_past = [&](const RoadDriveEntry &entry) {
		const std::pair<int, int> point{tile_x + (entry.x & 15), tile_y + (entry.y & 15)};
		if (point != last) facing = RoadVehSlideFacing(facing, point.first - last.first, point.second - last.second);
		last = point;
		return PointPastSceneHoldLine(line, v, tile, entry.x & 15, entry.y & 15);
	};
	for (uint f = start_frame; (rd[f].x & (RDE_NEXT_TILE | RDE_TURNED)) == 0; f++) {
		if (step_past(rd[f])) return true;
	}
	const uint side = to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE;
	const RoadDriveEntry *back = RoadDriveData(GetRoadTramType(v->roadtype), tile, side + back_td);
	const Direction lane = SceneLineLaneFacing(line, tile);
	const bool zebra = IsZebraRoadBits(line.stop.lit);
	for (uint f = RVC_TURN_AROUND_START_FRAME; (back[f].x & (RDE_NEXT_TILE | RDE_TURNED)) == 0; f++) {
		if (step_past(back[f])) return true;
		if (zebra || facing == lane) break;
	}
	return false;
}

/**
 * Counts, for the test console, front @p v heading in past lit tile @p lit's scene line on its tile as the light comes
 * on, past its turn's RDE_TURNED or driving straight in. It stays one the light never let in (inside_at_build), as any
 * front past the line then: the line it would ask at lies behind it.
 */
static void CountPastLineUnderFreshLight(const RoadVehicle *v, TileIndex lit, Trackdir td)
{
	if (!_road_light_stats.counting) return;
	const std::optional<SceneHoldLine> line = SceneHoldLineOn(v->tile, TrackdirToExitdir(td));
	if (!line.has_value() || line->stop.lit != lit || !PointPastSceneHoldLine(*line, v, v->tile, v->x_pos, v->y_pos)) return;
	_road_light_stats.fresh_past++;
	for (const RoadVehicle *u = v->Next(); u != nullptr; u = u->Next()) {
		const std::optional<Trackdir> part_td = PartTrackdir(u);
		if (part_td.has_value() && IsReversingRoadTrackdir(*part_td)) {
			_road_light_stats.fresh_past_turning++;
			return;
		}
	}
}

bool LetInTurnUnderFreshLight(RoadVehicle *v, TileIndex lit)
{
	if (!v->IsFrontEngine() || HasBit(v->rvflags, RVF_SCENE_LINE_LET_IN) || v->state > RVSB_TRACKDIR_MASK) return false;
	const Trackdir turn = static_cast<Trackdir>(v->state);
	if (!IsReversingRoadTrackdir(turn)) {
		CountPastLineUnderFreshLight(v, lit, turn);
		return false;
	}
	const RoadTramType rtt = GetRoadTramType(v->roadtype);
	const uint side = to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE;
	const RoadDriveEntry *rd = RoadDriveData(rtt, v->tile, (turn + side) ^ v->overtaking);
	uint end = v->frame + 1;
	while ((rd[end].x & (RDE_NEXT_TILE | RDE_TURNED)) == 0) end++;
	/* A tram's big loop ends on the next tile, which is no hold tile's turn. */
	if ((rd[end].x & RDE_TURNED) == 0) return false;
	const DiagDirection enterdir = static_cast<DiagDirection>(rd[end].x & 3);
	const TrackStatus ts = RoadVehTrackStatus(v, v->tile);
	TrackdirBits ways = ts.trackdirs & DiagdirReachesTrackdirs(enterdir) & JointTurnLeaveTrackdirs(v->tile, v->state, end);
	for (; ways != TRACKDIR_BIT_NONE; ways = KillFirstBit(ways)) {
		const Trackdir back_td = FindFirstTrackdir(ways);
		const std::optional<SceneHoldLine> line = SceneHoldLineOn(v->tile, TrackdirToExitdir(back_td));
		if (!line.has_value() || line->stop.lit != lit) continue;
		if (!PointPastSceneHoldLine(*line, v, v->tile, v->x_pos, v->y_pos) && !TurnCrossesSceneLine(v, v->tile, *line, rd, v->frame + 1, back_td)) continue;
		SetBit(v->rvflags, RVF_SCENE_LINE_LET_IN);
		OnRoadLightEntered(v, line->stop.lit, line->stop.slot);
		return true;
	}
	return false;
}

bool IndividualRoadVehicleController(RoadVehicle *v, const RoadVehicle *prev)
{
	SCOPE_INFO_FMT([&], "IndividualRoadVehicleController: {}, {}", VehicleInfoDumper(v), VehicleInfoDumper(prev));
	if (v->overtaking & RVSB_DRIVE_SIDE && v->IsFrontEngine())  {
		if (IsNonOvertakingStationTile(v->tile, DirToDiagDir(v->direction))) {
			/* Force us to be not overtaking! */
			v->SetRoadVehicleOvertaking(0);
		} else if (v->HasArticulatedPart() && (v->state >= RVSB_IN_ROAD_STOP || !IsStraightRoadTrackdir((Trackdir)v->state)) && !IsInsideMM(v->state, RVSB_IN_DT_ROAD_STOP, RVSB_IN_DT_ROAD_STOP_END) && v->state != RVSB_WORMHOLE && !IsHalfPieceDriveState(v)) {
			/* Articulated RVs may not overtake on corners */
			v->SetRoadVehicleOvertaking(0);
		} else if (v->HasArticulatedPart() && IsBridgeTile(v->tile) && (IsRoadCustomBridgeHeadTile(v->tile) || IsRoadCustomBridgeHeadTile(GetOtherBridgeEnd(v->tile)))) {
			/* Articulated RVs may not overtake on custom bridge heads */
			v->SetRoadVehicleOvertaking(0);
		} else if (v->state < RVSB_IN_ROAD_STOP && !IsStraightRoadTrackdir((Trackdir)v->state) && !IsHalfPieceDriveState(v) && !IsOneWayRoadTile(v->tile) &&
				RoadLightWithin(v->tile, 3) && OvertakeEndsClear(v)) {
			/* A light refuses an overtaker, which could never end on the bend it waits on, so it ends here as an articulated one does. */
			v->SetRoadVehicleOvertaking(0);
		} else if (v->state < RVSB_IN_ROAD_STOP && !IsStraightRoadTrackdir((Trackdir)v->state) && IsOneWaySideJunctionRoadTile(v->tile)) {
			/* No turning to/from overtaking lane on one way side road junctions */
			v->SetRoadVehicleOvertaking(0);
		} else if (IncreaseOvertakingCounter(v) >= RV_OVERTAKE_TIMEOUT) {
			/* If overtaking just aborts at a random moment, we can have a out-of-bound problem,
			 *  if the vehicle started a corner. To protect that, only allow an abort of
			 *  overtake if we are on straight roads */
			if (v->overtaking_ctr >= v->GetOvertakingCounterThreshold() && IsHalfPieceDriveState(v)) {
				if (IsOneWayRoadTile(v->tile)) {
					RoadVehCheckFinishOvertakeHalfPiece(v);
				} else if (MoveHalfPieceFramesAcross(v, 0, false)) {
					v->SetRoadVehicleOvertaking(0);
				}
			} else if (v->overtaking_ctr >= v->GetOvertakingCounterThreshold() && (v->state == RVSB_WORMHOLE || (v->state < RVSB_IN_ROAD_STOP && IsStraightRoadTrackdir((Trackdir)v->state)))) {
				if (IsOneWayRoadTile(v->tile)) {
					RoadVehCheckFinishOvertake(v);
				} else {
					v->SetRoadVehicleOvertaking(0);
				}
			}
		}
	}

	/* If this vehicle is in a depot and we've reached this point it must be
	 * one of the articulated parts. It will stay in the depot until activated
	 * by the previous vehicle in the chain when it gets to the right place. */
	if (v->IsInDepot()) return true;

	bool no_advance_tile = false;

	if (v->state == RVSB_WORMHOLE) {
		/* Vehicle is entering a depot or is on a bridge or in a tunnel */
		GetNewVehiclePosResult gp = GetNewVehiclePos(v);
		if (v->overtaking & 1) {
			DiagDirection dir = DirToDiagDir(v->direction);
			switch (dir) {
				case DiagDirection::NE:
				case DiagDirection::SW:
					SB(gp.y, 0, 4, (to_underlying(_settings_game.vehicle.road_side) ^ (to_underlying(dir) >> 1) ^ (v->overtaking >> RVS_DRIVE_SIDE)) ? 9 : 5);
					break;
				case DiagDirection::SE:
				case DiagDirection::NW:
					SB(gp.x, 0, 4, (to_underlying(_settings_game.vehicle.road_side) ^ (to_underlying(dir) >> 1) ^ (v->overtaking >> RVS_DRIVE_SIDE)) ? 9 : 5);
					break;
				default:
					NOT_REACHED();
			}
		}
		if (v->IsFrontEngine()) {
			RoadVehicle *u = RoadVehFindCloseTo(v, gp.x, gp.y, v->direction);
			if (u != nullptr) {
				u = u->First();
				/* There is a vehicle in front overtake it if possible */
				uint8_t old_overtaking = v->overtaking;
				if (v->overtaking == 0) RoadVehCheckOvertake(v, u);
				if (v->overtaking == old_overtaking) {
					v->cur_speed = u->cur_speed;
				}
				return false;
			}
		}
		v->overtaking &= ~1;

		const TileIndex wormhole_entry = v->tile;
		if (IsTileType(gp.new_tile, TileType::TunnelBridge) && VehicleEnterTile(v, gp.new_tile, gp.x, gp.y).Test(VehicleEnterTileState::EnteredWormhole)) {
			if (v->IsFrontEngine()) OnPeepCouncilRoadEntered(v, wormhole_entry, gp.new_tile);
			if (IsRoadCustomBridgeHeadTile(gp.new_tile)) {
				v->frame = 15;
				no_advance_tile = true;
			} else {
				/* Vehicle has just entered a bridge or tunnel */
				v->x_pos = gp.x;
				v->y_pos = gp.y;
				v->UpdatePosition();
				v->UpdateInclination(true, true);
				return true;
			}
		} else {
			v->x_pos = gp.x;
			v->y_pos = gp.y;
			v->UpdatePosition();
			RoadZPosAffectSpeed(v, v->UpdateInclination(false, false, true));
			if (v->IsDrawn()) v->Vehicle::UpdateViewport(true);
			return true;
		}
	}

	/* Parts bunch on a turn back shorter than their spacing, and one turning in place quicker must not pass the part ahead. */
	if (prev != nullptr && prev->tile == v->tile && prev->state == v->state && prev->overtaking == v->overtaking && v->state <= RVSB_TRACKDIR_MASK && v->frame >= prev->frame) return true;

	/* Get move position data for next frame.
	 * For a drive-through road stop use 'straight road' move data.
	 * In this case v->state is masked to give the road stop entry direction. */
	RoadDriveEntry rd = RoadDriveData(GetRoadTramType(v->roadtype), v->tile, (
		(HasBit(v->state, RVS_IN_DT_ROAD_STOP) ? v->state & RVSB_ROAD_STOP_TRACKDIR_MASK : v->state) +
		(to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE)) ^ v->overtaking)[v->frame + 1];

	if (rd.x & RDE_NEXT_TILE) {
		TileIndex tile = v->tile;
		DiagDirection diagdir = static_cast<DiagDirection>(rd.x & 3);
		if (!no_advance_tile) tile += TileOffsByDiagDir(diagdir);
		Trackdir dir;
		bool let_in_before = false;

		if (v->IsFrontEngine()) {
			/* If this is the front engine, look for the right path. */
			if (HasTileAnyRoadType(tile, v->compatible_roadtypes)) {
				dir = RoadFindPathToDest(v, tile, diagdir);
				let_in_before = std::exchange(_let_in_before, false);
			} else {
				dir = _road_reverse_table[diagdir];
			}
		} else if (no_advance_tile) {
			/* Follow previous vehicle out of custom bridge wormhole */
			dir = (Trackdir) prev->state;
		} else {
			dir = FollowPreviousRoadVehicle(v, prev, tile, diagdir, false);
		}

		if (dir == INVALID_TRACKDIR) {
			if (!v->IsFrontEngine()) FatalError("Disconnecting road vehicle.");
			v->cur_speed = 0;
			return false;
		}

		/* A yard's queue stands a tile apart, so each caller waits at a tile edge, where it can turn once loaded. */
		const bool yard_in = IsRoadYardTile(tile) && diagdir == ReverseDiagDir(GetRoadYardFacing(tile));
		/* A loaded caller turns where it stands, even when the tile ahead just cleared. */
		const bool yard_loaded = IsRoadYardTile(v->tile) && v->current_order.IsType(OT_LEAVESTATION);
		const bool yard_held = v->IsFrontEngine() && !IsReversingRoadTrackdir(dir) && yard_in && (yard_loaded || YardTileTaken(tile, v));
		if (yard_held && (++v->blocked_ctr <= RoadBlockedRetries(ROAD_BLOCKED_BACKSTOP_TICKS) || _settings_game.vehicle.roadveh_cant_quantum_tunnel)) {
			v->cur_speed = 0;
			v->GetOrCreatePathCache().push_front(tile, dir);
			HoldAtYardEdge(v);
			return false;
		}

again:
		uint start_frame = RVC_DEFAULT_START_FRAME;
		if (IsReversingRoadTrackdir(dir)) {
			/* When turning around we can't be overtaking. */
			v->SetRoadVehicleOvertaking(0);

			if (no_advance_tile) {
				Debug(misc, 0, "Road vehicle attempted to turn around on a single road piece bridge head");
			}

			if (!RoadTypeIsTram(v->roadtype) && v->IsFrontEngine() && IsOneWayRoadTile(v->tile) && !MayReverseOnOneWayRoadTile(v->tile, (DiagDirection)(rd.x & 3), v->state)) {
				/* Only the front asks: a following part turns where the front did, though the map may have changed since. */
				v->cur_speed = 0;
				v->reverse_ctr = 0;
				return false;
			}
			const SceneTurnPlace place = PlanTurnPlace(v, tile, dir);
			if (place.waits) {
				v->cur_speed = 0;
				return false;
			}
			tile = place.tile;
			start_frame = place.start_frame;
		}

		/* Get position data for first frame on the new tile */
		const RoadDriveEntry *rdp = RoadDriveData(GetRoadTramType(v->roadtype), tile, (dir + (to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE)) ^ v->overtaking);

		int x = TileX(tile) * TILE_SIZE + rdp[start_frame].x;
		int y = TileY(tile) * TILE_SIZE + rdp[start_frame].y;

		/* A lane can meet a scene's stop line at the edge of the tile its arm holds on, and a turn near a line asks before it
		 * starts (SceneTurnAsk), so each refusal stands at the line. */
		std::optional<RoadLightStop> entry_line;
		if (v->IsFrontEngine() && tile != v->tile && !IsReversingRoadTrackdir(dir)) entry_line = SceneHoldLineCrossed(tile, TrackdirToExitdir(dir), v, std::nullopt, x, y);
		/* A front let in on the tile before asked already. */
		if (entry_line.has_value() && HasBit(v->rvflags, RVF_SCENE_LINE_LET_IN) && SceneLineLetInCarriesOn(tile, TrackdirToExitdir(dir), v)) entry_line.reset();
		const std::optional<RoadLightStop> turn_line = IsReversingRoadTrackdir(dir) ? SceneTurnAsk(v, tile, start_frame, rdp) : std::nullopt;
		const bool turn_refused = turn_line.has_value() && !LightLetsIn(v, *turn_line, v->tile, dir);
		/* A tram turning back on its track end comes out in this lane, and a front standing there at a light ahead would hold
		 * it with its tail still in the junction behind (DESIGN.md Diagonal roads). One leaving J waits too: it would stand behind the
		 * turned tram with its tail in J, and the exit room lets none in once the turn has started. A front let in drives on. */
		const bool tram_turn_ahead = v->IsFrontEngine() && tile != v->tile && !IsReversingRoadTrackdir(dir) && !HasBit(v->rvflags, RVF_SCENE_LINE_LET_IN) &&
				TramTurnsIntoLane(v, tile, TrackdirToExitdir(dir)) &&
				(++v->blocked_ctr <= RoadBlockedRetries(ROAD_BLOCKED_BACKSTOP_TICKS) || _settings_game.vehicle.roadveh_cant_quantum_tunnel);
		if (tram_turn_ahead || turn_refused || (entry_line.has_value() && !SceneLineLetsIn(v, *entry_line, tile, dir))) {
			v->cur_speed = 0;
			/* Asked before any vehicle ahead is found, so a count here is the cleared tram's wait, not a blocker's. */
			if (!tram_turn_ahead) v->blocked_ctr = 0;
			/* The turn or choice RoadFindPathToDest popped waits with it. A single way stays out, or the next ask would clear the cache. */
			const TrackStatus ts = RoadVehTrackStatus(v, tile);
			const bool choice = KillFirstBit(ts.trackdirs & DiagdirReachesTrackdirs(diagdir)) != TRACKDIR_BIT_NONE;
			if (IsReversingRoadTrackdir(dir) || choice) v->GetOrCreatePathCache().push_front(tile, dir);
			return false;
		}

		Direction new_dir = RoadVehGetSlidingDirection(v, x, y);
		if (v->IsFrontEngine()) {
			const Vehicle *u = RoadVehFindCloseTo(v, x, y, new_dir, true, IsReversingRoadTrackdir(dir));
			if (u != nullptr) {
				v->cur_speed = u->First()->cur_speed;
				/* We might be blocked, prevent pathfinding rerun as we already know where we are heading to. */
				v->GetOrCreatePathCache().push_front(tile, dir);
				/* Behind a semi, a caller stops at a tile's edge, where it still fits the lay-by or yard. */
				if (IsRoadYardTile(v->tile)) {
					HoldAtYardEdge(v);
				} else if (IsLayByTile(v->tile)) {
					LoadBehindBlocker(v);
				}
				return false;
			}
		}

		auto vets = VehicleEnterTile(v, tile, x, y);
		if (vets.Test(VehicleEnterTileState::CannotEnter)) {
			if (!IsTileType(tile, TileType::TunnelBridge)) {
				if (v->IsFrontEngine()) ReportBaysFull(v, tile);
				v->cur_speed = 0;
				return false;
			}
			/* Try an about turn to re-enter the previous tile */
			dir = _road_reverse_table[static_cast<DiagDirection>(rd.x & 3)];
			goto again;
		}

		/* A front let past a line on the tile before a scene's hold tile is still let in on the hold tile. */
		const bool let_in_ends = v->IsFrontEngine() && tile != v->tile && (IsReversingRoadTrackdir(dir) || !SceneLineLetInCarriesOn(tile, TrackdirToExitdir(dir), v));
		/* Before entering, so a slot the tile's own light sets now is kept. */
		if (let_in_ends && HasBit(v->rvflags, RVF_SCENE_LINE_LET_IN)) ForgetRoadVehBoxSlotOffBox(v, tile);
		if (turn_line.has_value()) OnRoadLightEntered(v, turn_line->lit, turn_line->slot);
		if (entry_line.has_value()) {
			OnRoadLightEntered(v, entry_line->lit, entry_line->slot);
		} else if (v->IsFrontEngine() && tile != v->tile) {
			const std::optional<RoadLightStop> stop = RoadLightStopFor(v, tile, diagdir);
			if (stop.has_value()) OnRoadLightEntered(v, stop->lit, stop->slot);
		}
		if (let_in_ends) ClrBit(v->rvflags, RVF_SCENE_LINE_LET_IN);
		/* An edge turn is granted for the tile it is driven on, so the mark ends as the front leaves it with no part behind. */
		if (v->IsFrontEngine() && tile != v->tile && !PartBehindOn(v, v->tile)) ClrBit(v->rvflags, RVF_SCENE_TURN_LET_IN);
		if (let_in_before && tile != v->tile) SetBit(v->rvflags, RVF_SCENE_LINE_LET_IN);
		if (turn_line.has_value()) {
			SetBit(v->rvflags, RVF_SCENE_LINE_LET_IN);
			/* Only a turn away from J sweeps its own arm alone, one into the lane in goes on into J. */
			const std::optional<Trackdir> now_td = PartTrackdir(v);
			const bool away = now_td.has_value() && !IsReversingRoadTrackdir(*now_td) && TrackdirToExitdir(*now_td) == turn_line->heading;
			AssignBit(v->rvflags, RVF_SCENE_TURN_LET_IN, away && !RoadTypeIsTram(v->roadtype) && !IsRoadLightTile(v->tile) && !HasRoadTypeTram(v->tile));
		}
		if (entry_line.has_value()) LockScenePlan(v, tile, dir, entry_line->heading);
		if (v->IsFrontEngine()) CountGrantedPlanStep(v, v->tile, tile, diagdir, dir);
		if (tile != v->tile) OnRoadVehiclePartLeft(v, v->tile, tile);
		if (v->IsFrontEngine() && tile != v->tile) OnPeepCouncilRoadEntered(v, v->tile, tile);

		if (v->IsFrontEngine() && IsReversingRoadTrackdir(dir)) v->reverse_ctr = 0;
		if (v->IsCompanyVan() && IsReversingRoadTrackdir(dir)) OnPeepVanTurned(v);
		if (v->IsFrontEngine() && IsReversingRoadTrackdir(dir) && IsDriveThroughStopTile(v->tile)) {
			_road_veh_turn_stats.turned++;
			_road_veh_turn_stats.vehicle_turns[v->index]++;
			if (IsRoadYardTile(v->tile)) {
				const YardTilePlace place = GetYardTilePlace(v->tile);
				_yard_stats.turns[std::min<uint>(place.from_entry, YARD_MAX_DEPTH - 1)]++;
				if (place.depth == YardDepth::Head || place.depth == YardDepth::Single) _yard_stats.head_turns++;
			}
		}

		if (IsInsideMM(v->state, RVSB_IN_ROAD_STOP, RVSB_IN_DT_ROAD_STOP_END) && IsTileType(v->tile, TileType::Station)) {
			if (IsReversingRoadTrackdir(dir) && IsInsideMM(v->state, RVSB_IN_ROAD_STOP, RVSB_IN_ROAD_STOP_END)) {
				/* New direction is trying to turn vehicle around.
				 * We can't turn at the exit of a road stop so wait.*/
				v->cur_speed = 0;
				return false;
			}

			/* If we are a drive through road stop and the next tile is of
			 * the same road stop and the next tile isn't this one (i.e. we
			 * are not reversing), then keep the reservation and state.
			 * This way we will not be shortly unregister from the road
			 * stop. It also makes it possible to load when on the edge of
			 * two road stops; otherwise you could get vehicles that should
			 * be loading but are not actually loading. */
			if (IsStationRoadStopTile(v->tile) && IsDriveThroughStopTile(v->tile) &&
					RoadStop::IsDriveThroughRoadStopContinuation(v->tile, tile) &&
					v->tile != tile) {
				/* So, keep 'our' state */
				dir = (Trackdir)v->state;
			} else if (IsStationRoadStop(v->tile)) {
				/* We're not continuing our drive through road stop, so leave. */
				RoadStop::GetByTile(v->tile, GetRoadStopType(v->tile))->Leave(v);
			}
		}

		const TileIndex from_tile = v->tile;
		if (!vets.Test(VehicleEnterTileState::EnteredWormhole)) {
			v->InvalidateImageCache();
			TileIndex old_tile = v->tile;

			v->tile = tile;
			v->state = (uint8_t)dir;
			v->frame = start_frame;
			RoadTramType rtt = GetRoadTramType(v->roadtype);
			if (GetRoadType(old_tile, rtt) != GetRoadType(tile, rtt)) {
				if (v->IsFrontEngine()) {
					RoadVehUpdateCache(v);
				}
				v->First()->CargoChanged();
			}
		}
		if (new_dir != v->direction) {
			v->direction = new_dir;
			SlowOriginalModelTurn(v, from_tile);
		}
		if (tile == from_tile && IsJointTurn(tile, dir)) CountJointTurn(v, x, y, start_frame);
		v->x_pos = x;
		v->y_pos = y;
		v->UpdatePosition();
		RoadZPosAffectSpeed(v, v->UpdateInclination(true, true));
		return true;
	}

	if (rd.x & RDE_TURNED) {
		/* Vehicle has finished turning around, it will now head back onto the same tile */
		Trackdir dir;
		bool let_in_before = false;
		uint turn_around_start_frame = RVC_TURN_AROUND_START_FRAME;

		if (RoadTypeIsTram(v->roadtype) && !IsRoadDepotTile(v->tile) && HasExactlyOneBit(GetAnyRoadBits(v->tile, RoadTramType::Tram, false))) {
			/*
			 * The tram is turning around with one tram 'roadbit'. This means that
			 * it is using the 'big' corner 'drive data'. However, to support the
			 * trams to take a small corner, there is a 'turned' marker in the middle
			 * of the turning 'drive data'. When the tram took the long corner, we
			 * will still use the 'big' corner drive data, but we advance it one
			 * frame. We furthermore set the driving direction so the turning is
			 * going to be properly shown.
			 */
			turn_around_start_frame = RVC_START_FRAME_AFTER_LONG_TRAM;
			switch (static_cast<DiagDirection>(rd.x & 0x3)) {
				default: NOT_REACHED();
				case DiagDirection::NW: dir = TRACKDIR_RVREV_SE; break;
				case DiagDirection::NE: dir = TRACKDIR_RVREV_SW; break;
				case DiagDirection::SE: dir = TRACKDIR_RVREV_NW; break;
				case DiagDirection::SW: dir = TRACKDIR_RVREV_NE; break;
			}
		} else {
			if (v->IsFrontEngine()) {
				/* If this is the front engine, look for the right path. */
				dir = RoadFindPathToDest(v, v->tile, (DiagDirection)(rd.x & 3));
				let_in_before = std::exchange(_let_in_before, false);
			} else {
				dir = FollowPreviousRoadVehicle(v, prev, v->tile, (DiagDirection)(rd.x & 3), true);
			}
		}

		if (dir == INVALID_TRACKDIR) {
			v->cur_speed = 0;
			return false;
		}

		const RoadDriveEntry *rdp = RoadDriveData(GetRoadTramType(v->roadtype), v->tile, (to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE) + dir);

		int x = TileX(v->tile) * TILE_SIZE + rdp[turn_around_start_frame].x;
		int y = TileY(v->tile) * TILE_SIZE + rdp[turn_around_start_frame].y;

		Direction new_dir = RoadVehGetSlidingDirection(v, x, y);
		if (v->IsFrontEngine()) {
			const Vehicle *u = RoadVehFindCloseTo(v, x, y, new_dir);
			if (u != nullptr) {
				v->cur_speed = u->First()->cur_speed;
				/* We might be blocked, prevent pathfinding rerun as we already know where we are heading to. */
				v->GetOrCreatePathCache().push_front(v->tile, dir);
				return false;
			}
		}

		auto vets = VehicleEnterTile(v, v->tile, x, y);
		if (vets.Test(VehicleEnterTileState::CannotEnter)) {
			v->cur_speed = 0;
			return false;
		}

		if (let_in_before) SetBit(v->rvflags, RVF_SCENE_LINE_LET_IN);
		/* The last part has turned, so the whole turn is driven. */
		if (v->Next() == nullptr) ClrBit(v->First()->rvflags, RVF_SCENE_TURN_LET_IN);
		v->InvalidateImageCache();
		if (IsJointTurn(v->tile, static_cast<Trackdir>(v->state))) CountJointTurnLeave(v, x, y);
		v->state = dir;
		v->frame = turn_around_start_frame;

		if (new_dir != v->direction) {
			v->direction = new_dir;
			SlowOriginalModelTurn(v, v->tile);
		}

		v->x_pos = x;
		v->y_pos = y;
		v->UpdatePosition();
		RoadZPosAffectSpeed(v, v->UpdateInclination(true, true));
		return true;
	}

	/* This vehicle is not in a wormhole and it hasn't entered a new tile. If
	 * it's on a depot tile, check if it's time to activate the next vehicle in
	 * the chain yet. */
	if (v->Next() != nullptr && IsRoadDepotTile(v->tile)) {
		if (v->frame == v->gcache.cached_veh_length + RVC_DEPOT_START_FRAME) {
			RoadVehLeaveDepot(v->Next(), false);
		}
	}

	/* Calculate new position for the vehicle */
	int x = (v->x_pos & ~15) + (rd.x & 15);
	int y = (v->y_pos & ~15) + (rd.y & 15);

	const std::optional<RoadLightStop> scene_line = SceneLineAhead(v, x, y);
	if (scene_line.has_value() && !SceneLineLetsIn(v, *scene_line, v->tile, *PartTrackdir(v))) {
		v->cur_speed = 0;
		return false;
	}

	Direction new_dir = RoadVehGetSlidingDirection(v, x, y);

	if (v->IsFrontEngine() && !IsInsideMM(v->state, RVSB_IN_ROAD_STOP, RVSB_IN_ROAD_STOP_END)) {
		/* Vehicle is not in a road stop.
		 * Check for another vehicle to overtake */
		RoadVehicle *u = RoadVehFindCloseTo(v, x, y, new_dir);

		if (u != nullptr) {
			u = u->First();
			/* There is a vehicle in front overtake it if possible */
			uint8_t old_overtaking = v->overtaking;
			if (v->overtaking == 0) RoadVehCheckOvertake(v, u);
			if (v->overtaking == old_overtaking) v->cur_speed = u->cur_speed;

			/* Loaded mid-tile, a yard caller could not turn until the queue ahead moved. */
			if (!IsRoadYardTile(v->tile)) LoadBehindBlocker(v);
			return false;
		}
	}

	Direction old_dir = v->direction;
	if (new_dir != old_dir) {
		v->direction = new_dir;
		const bool off_piece = IsBendingOffHalfPiece(v);
		if (!off_piece) SlowOriginalModelTurn(v, v->tile);

		/* Delay the vehicle in curves by making it require one additional frame per turning direction (two in total).
		 * A vehicle has to spend at least 9 frames on a tile, so the following articulated part can follow.
		 * (The following part may only be one tile behind, and the front part is moved before the following ones.)
		 * The short (inner) curve has 8 frames, this elongates it to 10.
		 * A half-tile piece bends without the delay, and so does the straight road it leads onto.
		 * Its followers take their way from the map (FollowPreviousRoadVehicle). */
		if (!IsHalfPieceDriveState(v) && !off_piece) {
			v->UpdateViewport(true, true);
			return true;
		}
	}

	/* If the vehicle is in a normal road stop and the frame equals the stop frame OR
	 * if the vehicle is in a drive-through road stop and this is the destination station
	 * and it's the correct type of stop (bus or truck) and the frame equals the stop frame...
	 * (the station test and stop type test ensure that other vehicles, using the road stop as
	 * a through route, do not stop) */
	if (v->IsFrontEngine() && ((IsInsideMM(v->state, RVSB_IN_ROAD_STOP, RVSB_IN_ROAD_STOP_END) &&
			_road_stop_stop_frame[v->state - RVSB_IN_ROAD_STOP + (to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE)] == v->frame) ||
			(IsInsideMM(v->state, RVSB_IN_DT_ROAD_STOP, RVSB_IN_DT_ROAD_STOP_END) &&
			v->current_order.ShouldStopAtStation(v, GetStationIndex(v->tile), false) &&
			IsInfraTileUsageAllowed(VehicleType::Road, v->owner, v->tile) &&
			GetRoadStopType(v->tile) == (v->IsBus() ? RoadStopType::Bus : RoadStopType::Truck) &&
			AtDriveThroughStopFrame(v)))) {

		RoadStop *rs = RoadStop::GetByTile(v->tile, GetRoadStopType(v->tile));
		Station *st = Station::GetByTile(v->tile);

		/* Vehicle is at the stop position (at a bay) in a road stop.
		 * Note, if vehicle is loading/unloading it has already been handled,
		 * so if we get here the vehicle has just arrived or is just ready to leave. */
		if (!HasBit(v->state, RVS_ENTERED_STOP)) {
			/* Vehicle has arrived at a bay in a road stop */

			if (IsDriveThroughStopTile(v->tile)) {
				TileIndex next_tile = TileAddByDir(v->tile, v->direction);

				/* Check if next inline bay is free and has compatible road. */
				if (RoadStop::IsDriveThroughRoadStopContinuation(v->tile, next_tile) && HasTileAnyRoadType(next_tile, v->compatible_roadtypes)) {
					v->frame++;
					v->x_pos = x;
					v->y_pos = y;
					v->UpdatePosition();
					RoadZPosAffectSpeed(v, v->UpdateInclination(true, false));
					return true;
				}
			}

			rs->SetEntranceBusy(false);
			SetBit(v->state, RVS_ENTERED_STOP);

			v->last_station_visited = st->index;

			if (IsDriveThroughStopTile(v->tile) || (v->current_order.IsType(OT_GOTO_STATION) && v->current_order.GetDestination() == st->index)) {
				RoadVehArrivesAt(v, st);
				EnterLayBy(v, false);
				v->BeginLoading();
				TriggerRoadStopRandomisation(st, v->tile, StationRandomTrigger::VehicleArrives);
				TriggerRoadStopAnimation(st, v->tile, StationAnimationTrigger::VehicleArrives);
				return false;
			}
		} else {
			if (v->current_order.IsType(OT_LEAVESTATION)) {
				if (CheckRestartLoadingAtRoadStop(v)) return false;
			}

			/* Vehicle is ready to leave a bay in a road stop. A vehicle on a lit tile heading in has the entrance first, so
			 * it never waits on the lit tile. */
			if (rs->IsEntranceBusy() || RoadLightVehicleHeadsIntoBay(v->tile)) {
				/* Road stop entrance is busy, so wait as there is nowhere else to go */
				v->cur_speed = 0;
				return false;
			}
			if (v->current_order.IsType(OT_LEAVESTATION)) {
				v->PlayLeaveStationSound();
				v->current_order.Free();
			}
		}

		if (IsBayRoadStopTile(v->tile)) rs->SetEntranceBusy(true);

		StartRoadVehSound(v);
		SetWindowWidgetDirty(WindowClass::VehicleView, v->index, WID_VV_START_STOP);
	}

	/* Check tile position conditions - i.e. stop position in depot,
	 * entry onto bridge or into tunnel */
	auto vets = VehicleEnterTile(v, v->tile, x, y);
	if (vets.Test(VehicleEnterTileState::CannotEnter)) {
		v->cur_speed = 0;
		return false;
	}

	if (v->current_order.IsType(OT_LEAVESTATION) && IsDriveThroughStopTile(v->tile)) {
		if (CheckRestartLoadingAtRoadStop(v)) return false;
		v->PlayLeaveStationSound();
		v->current_order.Free();
	}

	/* Move to next frame unless vehicle arrived at a stop position
	 * in a depot or entered a tunnel/bridge */
	if (!vets.Test(VehicleEnterTileState::EnteredWormhole)) v->frame++;
	CountPieceStep(v, x, y);
	if (scene_line.has_value()) {
		OnRoadLightEntered(v, scene_line->lit, scene_line->slot);
		LockScenePlan(v, v->tile, *PartTrackdir(v), scene_line->heading);
	}
	v->x_pos = x;
	v->y_pos = y;
	v->UpdatePosition();
	RoadZPosAffectSpeed(v, v->UpdateInclination(false, true, v->state == RVSB_WORMHOLE));
	return true;
}

/** Speed a front still drives at while it brakes for a stop, so it reaches the place where the controller stops it and never stands short. */
static constexpr int ROAD_BRAKE_CRAWL = 16;
/** Most tiles a front looks ahead for a place where it stops, so one at 150 km/h sees it in time to slow smoothly. */
static constexpr int ROAD_BRAKE_LOOKAHEAD_TILES = 16;
/** Frames a front keeps behind a part ahead in its lane, since the controller never steps it closer than that. */
static constexpr int ROAD_BRAKE_LEADER_GAP = 8;
/** Most junctions past the path cache a front looks through for its stop, so it walks at most 9 ways. */
static constexpr int ROAD_BRAKE_BRANCH_JUNCTIONS = 2;

/** Frames a road vehicle drives on drive data @p table before it steps onto the next tile. */
static int RoadTileFrames(RoadTramType rtt, uint table)
{
	using TableFrames = std::array<uint8_t, std::max(std::size(_road_road_drive_data), std::size(_road_tram_drive_data))>;
	auto count_frames = [](std::span<const RoadDriveEntry * const> data) {
		TableFrames counted{};
		for (size_t i = 0; i < data.size(); i++) {
			if (data[i] == nullptr) continue;
			while ((data[i][counted[i]].x & (RDE_NEXT_TILE | RDE_TURNED)) == 0) counted[i]++;
		}
		return counted;
	};
	static const EnumIndexArray<TableFrames, RoadTramType, RoadTramType::End> frames_all{count_frames(_road_road_drive_data), count_frames(_road_tram_drive_data)};
	return frames_all[rtt][table];
}

/** Frames a road vehicle drives on drive data @p table on @p tile before it steps onto the next tile, a piece's own included. */
static int RoadTileFramesAt(RoadTramType rtt, TileIndex tile, uint table)
{
	if (rtt == RoadTramType::Road && table < 2 * TRACKDIR_END && IsRoadHalfPieceTile(tile)) {
		const RoadDriveEntry *piece = HalfPieceDriveData(tile, table);
		if (piece != nullptr) return DriveTableFrames(piece);
	}
	return RoadTileFrames(rtt, table);
}

/**
 * The last frame a company van of @p engine driving @p td on @p tile stands short of the line before a lit arm or a crosswalk on the next tile
 * (DriveThroughStopLine), -1 when its first frame is past it already, none with no line there.
 */
static std::optional<int> VanFrameShortOfLine(EngineID engine, TileIndex tile, Trackdir td)
{
	const DiagDirection heading = TrackdirToExitdir(td);
	const std::optional<int> line = DriveThroughStopLine(engine, tile, heading);
	if (!line.has_value()) return std::nullopt;
	const uint table = (to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE) + td;
	const RoadDriveEntry *rd = RoadDriveData(RoadTramType::Road, tile, table);
	const int frames = RoadTileFramesAt(RoadTramType::Road, tile, table);
	/* A piece lane sits off the chord a line is measured along, so a lit arm's line is read as the light reads it. */
	const std::optional<SceneHoldLine> scene = IsRoadLightTile(TileBeside(tile, heading)) ? SceneHoldLineOn(tile, heading) : std::nullopt;
	int frame = -1;
	for (int f = 0; f < frames; f++) {
		const int x = rd[f].x & 15;
		const int y = rd[f].y & 15;
		const bool past = scene.has_value() ? PointPastSceneHoldLine(*scene, engine, tile, x, y) : UnitsToRoadEdge(tile, heading, x, y) < *line;
		if (past) break;
		frame = f;
	}
	return frame;
}

/** Whether @p td on @p tile is a straight or a piece's drive path, where a van halts mid-street rather than anywhere as on a bend. */
static bool VanHaltsMidStreet(TileIndex tile, Trackdir td)
{
	if (IsDiagonalTrackdir(td)) return true;
	return IsHalfPieceDrivenTile(tile) && HasBit(GetRoadHalfPieces(tile), TrackdirToTrack(td));
}

/**
 * The frame company van @p v halts at on @p tile driving @p td: the middle of a straight or of a piece's drive path, as it halts mid-street on
 * either (DESIGN.md Diagonal roads), and the first anywhere else, as on a bend. Before a lit arm or a crosswalk it halts behind the line, as a
 * drive-through stop's loading spot does (DriveThroughStopLine).
 */
int PeepVanHaltFrame(const RoadVehicle *v, TileIndex tile, Trackdir td)
{
	if (!VanHaltsMidStreet(tile, td)) return 0;
	const std::optional<int> short_of_line = VanFrameShortOfLine(v->engine_type, tile, td);
	if (short_of_line.has_value()) return std::max(*short_of_line, 0);
	if (IsDiagonalTrackdir(td)) return PEEP_VAN_HALT_FRAME;
	const uint table = (to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE) + td;
	return RoadTileFramesAt(RoadTramType::Road, tile, table) / 2;
}

bool PeepVanHaltsBefore(EngineID engine, TileIndex tile, Trackdir td, TileIndex halt)
{
	if (!IsValidTrackdir(td) || IsReversingRoadTrackdir(td) || TileBeside(tile, TrackdirToExitdir(td)) != halt) return false;
	/* Only plain street a van may stand on, never rails, a bridge or tunnel mouth, a depot, a stop or another junction's box. */
	if (!IsNormalRoadTile(tile) || !IsPeepVanStopTile(tile) || !VanHaltsMidStreet(tile, td)) return false;
	if (IsRoadLightTile(tile) || JunctionCrosswalkArms(tile).Any()) return false;
	const std::optional<int> short_of_line = VanFrameShortOfLine(engine, tile, td);
	return short_of_line.has_value() && *short_of_line >= 0;
}

/** Whether front @p v stops at road stop tile @p tile on its order, as the controller tests at the stop frame. */
static bool StopsAtRoadStopTile(const RoadVehicle *v, TileIndex tile)
{
	return v->current_order.ShouldStopAtStation(v, GetStationIndex(tile), false) && IsInfraTileUsageAllowed(VehicleType::Road, v->owner, tile) &&
			GetRoadStopType(tile) == (v->IsBus() ? RoadStopType::Bus : RoadStopType::Truck);
}

/** Trackdir a road vehicle drives on a tile it enters heading @p heading and leaves heading @p way. */
static Trackdir RoadTrackdirBetween(DiagDirection heading, DiagDirection way)
{
	for (Trackdir td : SetTrackdirBitIterator(DiagdirReachesTrackdirs(heading))) {
		if (TrackdirToExitdir(td) == way) return td;
	}
	return INVALID_TRACKDIR;
}

int RoadWayFrames(RoadTramType rtt, TileIndex tile, DiagDirection heading, DiagDirection way)
{
	const Trackdir td = RoadTrackdirBetween(heading, way);
	if (td == INVALID_TRACKDIR) return TILE_SIZE;
	return RoadTileFramesAt(rtt, tile, (to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE) + td);
}

Direction WalkRoadLane(TileIndex tile, DiagDirection heading, DiagDirection way, Direction facing, std::optional<std::pair<int, int>> &last, std::span<RoadLanePoint> points, uint &count, uint8_t overtaking)
{
	count = 0;
	Trackdir td = RoadTrackdirBetween(heading, way);
	/* A one-way road turns no front round mid-road. */
	if (td == INVALID_TRACKDIR && heading == ReverseDiagDir(way) && !IsOneWayRoadTile(tile)) td = RoadVehTurnTrackdir(heading);
	if (td == INVALID_TRACKDIR) return facing;
	const uint side = to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE;
	const RoadDriveEntry *rd = RoadDriveData(RoadTramType::Road, tile, (side + td) ^ overtaking);
	for (; (rd->x & (RDE_NEXT_TILE | RDE_TURNED)) == 0; rd++) {
		const int x = TileX(tile) * TILE_SIZE + (rd->x & 0xF);
		const int y = TileY(tile) * TILE_SIZE + (rd->y & 0xF);
		/* A lane taken up after turning round starts where the turn ended. */
		if (last == std::pair{x, y}) continue;
		if (last.has_value()) facing = RoadVehSlideFacing(facing, x - last->first, y - last->second);
		last = {x, y};
		if (count < points.size()) points[count++] = {static_cast<uint8_t>(rd->x & 0xF), static_cast<uint8_t>(rd->y & 0xF), facing};
	}
	return facing;
}

/** Frames past the first frame of @p tile, entered heading @p heading, to where front @p v stops on it for its order, if it does. */
static std::optional<int> OwnStopFrame(const RoadVehicle *v, TileIndex tile, DiagDirection heading, uint side)
{
	if (IsBayRoadStopTile(tile)) {
		if (GetBayRoadStopDir(tile) != ReverseDiagDir(heading) || !StopsAtRoadStopTile(v, tile)) return std::nullopt;
		return _road_stop_stop_frame[DiagDirToDiagTrackdir(heading) + side];
	}
	if (!IsDriveThroughStopTile(tile) || !StopsAtRoadStopTile(v, tile)) return std::nullopt;
	const TileIndex after = TileBeside(tile, heading);
	if (after != INVALID_TILE && RoadStop::IsDriveThroughRoadStopContinuation(tile, after) && HasTileAnyRoadType(after, v->compatible_roadtypes)) return std::nullopt;
	return DriveThroughStopFrame(v, tile, DiagDirToDiagTrackdir(heading));
}

/** Tiles near front @p v's destination station whose junctions the pathfinder leaves out of the path cache, as yapf_road.cpp trims it. */
static std::optional<TileArea> UncachedStopArea(const RoadVehicle *v)
{
	if (!v->current_order.IsType(OT_GOTO_STATION)) return std::nullopt;
	const Station *st = Station::GetIfValid(v->current_order.GetDestination().ToStationID());
	if (st == nullptr) return std::nullopt;
	TileArea area = v->IsBus() ? st->bus_station : st->truck_station;
	if (area.tile == INVALID_TILE) return std::nullopt;
	area.Expand(YAPF_ROADVEH_PATH_CACHE_DESTINATION_LIMIT);
	return area;
}

/**
 * Frames from front @p v to its nearest stop on any way out of @p junction, entered @p base frames ahead heading @p heading.
 * The pathfinder picks the stop only on arrival, so every way inside @p area counts and the front brakes for the nearest.
 * @param v Front looking ahead.
 * @param junction Junction tile the path cache leaves open.
 * @param heading Direction the front enters the junction.
 * @param base Frames from the front to the junction's first frame.
 * @param limit Frames past which a stop no longer caps the speed.
 * @param area Tiles where the path cache leaves junctions open.
 * @param junctions Further open junctions to look through.
 * @return Frames to the stop, or INT_MAX when none lies within @p limit.
 */
static int RoadVehBranchStopFrames(const RoadVehicle *v, TileIndex junction, DiagDirection heading, int base, int limit, const TileArea &area, int junctions)
{
	if (!IsNormalRoadTile(junction)) return INT_MAX;
	const RoadTramType rtt = GetRoadTramType(v->roadtype);
	const uint side = to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE;
	const RoadBits arms = GetRoadBits(junction, rtt);
	int nearest = INT_MAX;
	for (DiagDirection way : EnumRange(DiagDirection::End)) {
		if (way == ReverseDiagDir(heading) || !arms.Any(DiagDirToRoadBits(way))) continue;
		const Trackdir junction_td = RoadTrackdirBetween(heading, way);
		if (junction_td == INVALID_TRACKDIR) continue;
		int frames = base + RoadTileFramesAt(rtt, junction, side + junction_td);
		TileIndex tile = junction;
		DiagDirection dir = way;
		while (frames <= limit) {
			const TileIndex next = TileBeside(tile, dir);
			if (next == INVALID_TILE || !area.Contains(next) || !HasTileAnyRoadType(next, v->compatible_roadtypes)) break;
			const std::optional<int> stop = OwnStopFrame(v, next, dir, side);
			if (stop.has_value()) {
				nearest = std::min(nearest, frames + *stop);
				break;
			}
			std::optional<DiagDirection> onward;
			if (IsLevelCrossingTile(next)) {
				onward = dir;
			} else if (IsNormalRoadTile(next) || IsDriveThroughStopTile(next)) {
				onward = SingleWayOn(next, dir);
			} else {
				break;
			}
			if (!onward.has_value()) {
				if (junctions > 0) nearest = std::min(nearest, RoadVehBranchStopFrames(v, next, dir, frames, limit, area, junctions - 1));
				break;
			}
			const Trackdir td = RoadTrackdirBetween(dir, *onward);
			if (td == INVALID_TRACKDIR) break;
			frames += RoadTileFramesAt(rtt, next, side + td);
			tile = next;
			dir = *onward;
		}
	}
	return nearest;
}

/**
 * Subspeed front @p v sheds a tick when it brakes for a place where it stops. That is 1.5 times what it gains a tick from
 * standing, never less than under the original model, so a weak vehicle still stops inside the look-ahead.
 */
static int RoadVehStopBraking(const RoadVehicle *v)
{
	const int original = SoftSpeedChange(256) * 3 / 2;
	if (_settings_game.vehicle.roadveh_acceleration_model == AccelerationModel::Original) return original;
	const int64_t force = std::min<int64_t>(v->gcache.cached_max_te, v->gcache.cached_power * 746LL);
	const int64_t mass = std::max<int64_t>(v->gcache.cached_weight, 1);
	const int kickoff = static_cast<int>(std::min<int64_t>(force / (mass * 4), 1 << 16));
	return std::max(SoftSpeedChange(kickoff) * 3 / 2, original);
}

/**
 * Frames from frame @p frame of drive table @p rd on @p tile to its last point before red scene line @p line, as a stock
 * vehicle brakes to the frame before a red light's edge. std::nullopt when the line lies behind or off the lane.
 */
static std::optional<int> FramesToSceneLine(const RoadVehicle *v, const RoadDriveEntry *rd, TileIndex tile, int frame, const SceneHoldLine &line)
{
	if (frame >= 0 && PointPastSceneHoldLine(line, v, tile, rd[frame].x & 15, rd[frame].y & 15)) return std::nullopt;
	for (int f = frame + 1; (rd[f].x & (RDE_NEXT_TILE | RDE_TURNED)) == 0; f++) {
		if (PointPastSceneHoldLine(line, v, tile, rd[f].x & 15, rd[f].y & 15)) return f - 1 - frame;
	}
	return std::nullopt;
}

/**
 * Highest speed front @p v may drive this tick and still slow at @p braking a tick to where the controller stops it: its
 * stop, a van's halt, a light or zebra holding it, a barred crossing, a taken yard tile, or the vehicle ahead in its lane.
 * Reads only saved state, so every client brakes alike (DESIGN.md Braking feel).
 */
static int RoadVehStopCap(const RoadVehicle *v, int braking)
{
	if (v->cur_speed <= ROAD_BRAKE_CRAWL || v->overtaking != 0 || v->IsInDepot()) return INT_MAX;
	if (v->reverse_ctr != 0 && !InRoadLightQueue(v)) return INT_MAX;

	const RoadTramType rtt = GetRoadTramType(v->roadtype);
	const uint side = to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE;
	const int reach = std::min<int>(v->cur_speed * v->cur_speed / braking + TILE_SIZE, ROAD_BRAKE_LOOKAHEAD_TILES * TILE_SIZE);
	const std::optional<TileIndex> halt = v->IsCompanyVan() ? PeepVanHaltTile(v) : std::nullopt;

	TileIndex tile;
	DiagDirection heading;
	/* Frames to the first frame of the tile after tile. */
	int base;

	int cap = INT_MAX;
	auto brake_room = [&](int dist) {
		const uint64_t room = IntSqrt64(static_cast<uint64_t>(braking) * std::max(dist, 0));
		return std::max<int>(static_cast<int>(std::min<uint64_t>(room, UINT16_MAX)), ROAD_BRAKE_CRAWL);
	};
	auto stop_at = [&](int dist) { cap = std::min(cap, brake_room(dist)); };
	auto follow = [&](const RoadVehicle *front, int dist) { cap = std::min(cap, front->cur_speed + brake_room(dist - ROAD_BRAKE_LEADER_GAP)); };
	/* Vehicles ahead in the lane on @p on, entered by @p from, whose frames lie @p ahead frames ahead of the front. */
	auto follow_on = [&](TileIndex on, DiagDirection from, int ahead, int min_frame) {
		for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(on)) {
			const RoadVehicle *front = u->First();
			if (front == v || u->frame <= min_frame || front->overtaking != 0) continue;
			const std::optional<Trackdir> td = PartTrackdir(u);
			if (!td.has_value() || IsReversingRoadTrackdir(*td) || TrackdirEntryArm(*td) != from) continue;
			/* As in the controller, traffic passes a vehicle loading in a lay-by, even with its tail in the lane, unless it calls there too. */
			if (front->layby_station != StationID::Invalid() && IsLayByTile(front->tile) && !CallsAtLayBy(v, front->tile)) continue;
			follow(front, ahead + u->frame);
		}
	};
	/* Follows the vehicles inside the tunnel or bridge entered at @p head, whose first tile inside lies `base` frames ahead, then walks on from its far head. */
	auto through_wormhole = [&](TileIndex head) {
		const bool along_x = DiagDirToAxis(heading) == Axis::X;
		const bool falling = heading == DiagDirection::NE || heading == DiagDirection::NW;
		const int head_edge = static_cast<int>(along_x ? TileX(head) : TileY(head)) * TILE_SIZE;
		/* A vehicle inside keeps the tile of the head it entered by. */
		for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(head)) {
			if (u->state != RVSB_WORMHOLE || DirToDiagDir(u->direction) != heading || u->First() == v || u->First()->overtaking != 0) continue;
			const int pos = along_x ? u->x_pos : u->y_pos;
			const int inside = falling ? head_edge - 1 - pos : pos - (head_edge + TILE_SIZE);
			if (base + inside > 0) follow(u->First(), base + inside);
		}
		const TileIndex far = GetOtherTunnelBridgeEnd(head);
		base += static_cast<int>(GetTunnelBridgeLength(head, far)) * TILE_SIZE;
		follow_on(far, ReverseDiagDir(heading), base, -1);
		if (halt == far) {
			stop_at(base + PEEP_VAN_HALT_FRAME);
			return false;
		}
		/* A custom bridge head can fork, and the walk does not know which way the front takes there. */
		if (IsBridgeTile(far) && IsRoadCustomBridgeHeadTile(far)) return false;
		base += RoadTileFrames(rtt, side + DiagDirToDiagTrackdir(heading));
		tile = far;
		return true;
	};

	if (v->state == RVSB_WORMHOLE) {
		heading = DirToDiagDir(v->direction);
		if (!IsTileType(v->tile, TileType::TunnelBridge) || GetTunnelBridgeDirection(v->tile) != heading) return INT_MAX;
		const bool along_x = DiagDirToAxis(heading) == Axis::X;
		const bool falling = heading == DiagDirection::NE || heading == DiagDirection::NW;
		const int head_edge = static_cast<int>(along_x ? TileX(v->tile) : TileY(v->tile)) * TILE_SIZE;
		const int pos = along_x ? v->x_pos : v->y_pos;
		base = -(falling ? head_edge - 1 - pos : pos - (head_edge + TILE_SIZE));
		if (!through_wormhole(v->tile)) return cap;
	} else {
		const std::optional<Trackdir> here = PartTrackdir(v);
		if (!here.has_value() || IsReversingRoadTrackdir(*here)) return INT_MAX;
		const int frame = v->frame;
		follow_on(v->tile, TrackdirEntryArm(*here), -frame, frame);
		const bool halts_here = halt == v->tile || (halt.has_value() && PeepVanHaltsBefore(v->engine_type, v->tile, *here, *halt));
		if (halts_here) {
			const int halt_frame = PeepVanHaltFrame(v, v->tile, *here);
			if (frame < halt_frame) stop_at(halt_frame - frame);
		}

		tile = v->tile;
		heading = TrackdirToExitdir(*here);
		base = RoadTileFramesAt(rtt, tile, (side + *here) ^ v->overtaking) - frame;
		const std::optional<SceneHoldLine> line = RedSceneHoldLineOn(tile, heading, v);
		const std::optional<int> to_line = line.has_value() ? FramesToSceneLine(v, RoadDriveData(rtt, tile, (side + *here) ^ v->overtaking), tile, frame, *line) : std::nullopt;
		if (to_line.has_value()) {
			stop_at(*to_line);
			return cap;
		}
		if (IsDriveThroughStopTile(tile) && !HasBit(v->state, RVS_ENTERED_STOP) && frame < static_cast<int>(RVC_DRIVE_THROUGH_STOP_FRAME) && StopsAtRoadStopTile(v, tile)) {
			const TileIndex next = TileBeside(tile, heading);
			if (next == INVALID_TILE || !RoadStop::IsDriveThroughRoadStopContinuation(tile, next) || !HasTileAnyRoadType(next, v->compatible_roadtypes)) {
				stop_at(std::max(DriveThroughStopFrame(v, tile, *here) - frame, 0));
			}
		}
		/* On a head heading in, the next tile lies under the bridge or over the tunnel. */
		if (IsTileType(tile, TileType::TunnelBridge) && GetTunnelBridgeDirection(tile) == heading && !through_wormhole(tile)) return cap;
	}

	/* Nothing further on caps the speed below the brake room to it, so the walk stops once that room reaches the cap. */
	auto room_below_cap = [&](int dist) { return cap > ROAD_BRAKE_CRAWL && static_cast<int64_t>(braking) * std::max(dist, 0) < static_cast<int64_t>(cap) * cap; };
	while (base <= reach && room_below_cap(base - ROAD_BRAKE_LEADER_GAP)) {
		const TileIndex next = TileBeside(tile, heading);
		if (next == INVALID_TILE || !HasTileAnyRoadType(next, v->compatible_roadtypes)) break;
		const bool held = RoadLightRedAt(v, next, heading) || (IsLevelCrossingTile(next) && IsCrossingBarred(next)) ||
				(IsRoadYardTile(next) && heading == ReverseDiagDir(GetRoadYardFacing(next)) && YardTileTaken(next, v));
		if (held) {
			stop_at(base - 1);
			break;
		}
		if (IsBayRoadStopTile(next)) {
			if (GetBayRoadStopDir(next) != ReverseDiagDir(heading)) break;
			const RoadStop *rs = RoadStop::GetByTile(next, GetRoadStopType(next));
			if (!rs->HasFreeBay() || rs->IsEntranceBusy()) {
				stop_at(base - 1);
			} else if (StopsAtRoadStopTile(v, next)) {
				stop_at(base + _road_stop_stop_frame[DiagDirToDiagTrackdir(heading) + side]);
			}
			break;
		}

		follow_on(next, ReverseDiagDir(heading), base, -1);
		if (IsTileType(next, TileType::TunnelBridge)) {
			/* A tunnel or bridge leads straight to its far head, where the walk goes on. */
			if (GetTunnelBridgeTransportType(next) != TransportType::Road || GetTunnelBridgeDirection(next) != heading) break;
			if (IsBridgeTile(next) && IsRoadCustomBridgeHeadTile(next)) break;
			base += TILE_SIZE;
			if (!through_wormhole(next)) break;
			continue;
		}

		std::optional<DiagDirection> way;
		if (IsLevelCrossingTile(next)) {
			way = heading;
		} else if (IsNormalRoadTile(next) || IsDriveThroughStopTile(next)) {
			way = SingleWayOn(next, heading);
		} else {
			break;
		}
		if (!way.has_value()) {
			/* At a junction only the cached choice tells the way, and only while it is for this tile and still valid. */
			const RoadVehPathCache *path = v->cached_path.get();
			const bool cached = path != nullptr && !path->empty() && path->layout_ctr == _road_layout_change_counter && path->front_tile() == next;
			if (halt == next && cached && IsReversingRoadTrackdir(path->front_td())) {
				/* A van turning on its stop halts anywhere on it, so it brakes for the junction's first frame. */
				stop_at(base);
				break;
			}
			if (halt == next && !cached) {
				const TrackdirBits ways_in = GetTileTrackdirBits(next, TransportType::Road, RoadTramType::Road, ReverseDiagDir(heading));
				const Trackdir halt_td = PeepVanTrackdirIn(ways_in, heading);
				stop_at(base + (halt_td == INVALID_TRACKDIR ? 0 : PeepVanHaltFrame(v, next, halt_td)));
				break;
			}
			if (!cached) {
				const std::optional<TileArea> area = UncachedStopArea(v);
				if (area.has_value() && area->Contains(next)) {
					const int limit = static_cast<int>(std::min<int64_t>(reach, static_cast<int64_t>(cap) * cap / braking));
					const int frames = RoadVehBranchStopFrames(v, next, heading, base, limit, *area, ROAD_BRAKE_BRANCH_JUNCTIONS - 1);
					if (frames != INT_MAX) stop_at(frames);
				}
				break;
			}
			if (IsReversingRoadTrackdir(path->front_td())) break;
			way = TrackdirToExitdir(path->front_td());
		}
		const Trackdir td = RoadTrackdirBetween(heading, *way);
		if (td == INVALID_TRACKDIR) break;
		const std::optional<SceneHoldLine> line = RedSceneHoldLineOn(next, *way, v);
		const std::optional<int> to_line = line.has_value() ? FramesToSceneLine(v, RoadDriveData(rtt, next, side + td), next, -1, *line) : std::nullopt;
		if (to_line.has_value()) {
			stop_at(base - 1 + *to_line);
			break;
		}

		const bool halts_on_next = halt == next || (halt.has_value() && PeepVanHaltsBefore(v->engine_type, next, td, *halt));
		if (halts_on_next) {
			stop_at(base + PeepVanHaltFrame(v, next, td));
			break;
		}
		if (IsDriveThroughStopTile(next)) {
			const std::optional<int> stop = OwnStopFrame(v, next, heading, side);
			if (stop.has_value()) {
				stop_at(base + *stop);
				break;
			}
		}
		base += RoadTileFramesAt(rtt, next, side + td);
		tile = next;
		heading = *way;
	}
	return cap;
}

static bool RoadVehController(RoadVehicle *v)
{
	/* decrease counters */
	v->current_order_time++;
	/* The held bit is the answer of the last step, which sets it where a light refuses or a held front blocks, so every
	 * other wait, and any tick that stops the front before it steps, leaves it clear. */
	const bool held_before = HasBit(v->rvflags, RVF_LIGHT_HELD);
	ClrBit(v->rvflags, RVF_LIGHT_HELD);
	/* A turn asked in a light's queue waits for it to move, but lapses on a stopped or broken down vehicle as anywhere. */
	if (v->reverse_ctr != 0 && (v->cur_speed != 0 || v->vehstatus.Test(VehState::Stopped) || v->breakdown_ctr == 1 || !InRoadLightQueue(v))) v->reverse_ctr--;

	/* handle crashed */
	if (v->vehstatus.Test(VehState::Crashed) || RoadVehCheckTrainCrash(v)) {
		return RoadVehIsCrashed(v);
	}

	/* road vehicle has broken down? */
	if (v->HandleBreakdown()) return true;
	if (v->IsRoadVehicleStopped()) {
		v->cur_speed = 0;
		v->SetLastSpeed();
		return true;
	}

	if (v->IsCompanyVan()) {
		/* A van drives its peeps stop list instead of orders. */
		const TileIndex dest_before = v->dest_tile;
		const PeepVanAction action = StepPeepVan(v);
		if (action == PeepVanAction::Gone) return false;
		if (v->dest_tile != dest_before) CheckPeepVanTurnAtStop(v);
		if (action == PeepVanAction::Halt) {
			v->cur_speed = 0;
			v->SetLastSpeed();
			return true;
		}
	} else {
		const TileIndex dest_before = v->dest_tile;
		const OrderType order_type_before = v->current_order.GetType();
		const DestinationID order_dest_before = v->current_order.GetDestination();
		if (ProcessOrders(v) || v->dest_tile != dest_before) CheckRoadVehTurnAtStop(v, order_type_before, order_dest_before);
		v->HandleLoading();

		if (v->current_order.IsType(OT_LOADING)) return true;

		v->HandleWaiting(false, true);
		if (v->current_order.IsType(OT_WAITING)) return true;
	}

	if (v->IsInDepot()) {
		/* Check if we should wait here for unbunching. */
		if (v->IsWaitingForUnbunching()) return true;
		if (PeepVehicleWaitsForCrew(v)) return true;
		if (RoadVehLeaveDepot(v, true)) return true;
	}

	if (v->layby_station != StationID::Invalid()) {
		/* Loading again at the same stop needs no gap in the traffic. */
		if (v->current_order.IsType(OT_LEAVESTATION) && HasBit(v->state, RVS_ENTERED_STOP) && CheckRestartLoadingAtRoadStop(v)) return true;
		if (!PullOutOfLayBy(v)) {
			v->cur_speed = 0;
			v->SetLastSpeed();
			return true;
		}
	}

	int j;
	{
		int max_speed = v->GetCurrentMaxSpeed();
		v->ShowVisualEffect(max_speed);

		/* Check how far the vehicle needs to proceed */
		const int braking = RoadVehStopBraking(v);
		j = v->UpdateSpeed(max_speed, RoadVehStopCap(v, braking), braking);
	 }

	int adv_spd = v->GetAdvanceDistance();
	if (j < adv_spd) AssignBit(v->rvflags, RVF_LIGHT_HELD, held_before);
	bool blocked = false;
	while (j >= adv_spd) {
		j -= adv_spd;

		RoadVehicle *u = v;
		for (RoadVehicle *prev = nullptr; u != nullptr; prev = u, u = u->Next()) {
			if (!IndividualRoadVehicleController(u, prev)) {
				blocked = true;
				break;
			}
		}
		if (blocked) break;
		v->fuel.progress += adv_spd;

		/* Determine distance to next map position */
		adv_spd = v->GetAdvanceDistance();

		/* Test for a collision, but only if another movement will occur. */
		if (j >= adv_spd && RoadVehCheckTrainCrash(v)) break;
	}

	v->SetLastSpeed();

	for (RoadVehicle *u = v; u != nullptr; u = u->Next()) {
		if (!(u->IsDrawn())) continue;

		u->UpdateViewport(false, false);
	}

	/* If movement is blocked, set 'progress' to its maximum, so the roadvehicle does
	 * not accelerate again before it can actually move. I.e. make sure it tries to advance again
	 * on next tick to discover whether it is still blocked. */
	if (v->progress == 0) v->progress = blocked ? adv_spd - 1 : j;

	return true;
}

Money RoadVehicle::GetRunningCost() const
{
	const Engine *e = this->GetEngine();
	if (e->VehInfo<RoadVehicleInfo>().running_cost_class == Price::Invalid) return 0;

	uint cost_factor = GetVehicleProperty(this, PROP_ROADVEH_RUNNING_COST_FACTOR, e->VehInfo<RoadVehicleInfo>().running_cost);
	if (cost_factor == 0) return 0;

	Money cost = WornRunningCost(this, GetPrice(e->VehInfo<RoadVehicleInfo>().running_cost_class, cost_factor, e->GetGRF()));

	if (this->cur_speed == 0) {
		if (this->IsInDepot()) {
			/* running costs if in depot */
			cost = CeilDivT<Money>(cost, _settings_game.difficulty.vehicle_costs_in_depot);
		} else {
			/* running costs if stopped */
			cost = CeilDivT<Money>(cost, _settings_game.difficulty.vehicle_costs_when_stopped);
		}
	}
	return cost;
}

bool RoadVehicle::Tick()
{
	DEBUG_UPDATESTATECHECKSUM("RoadVehicle::Tick 1: v: {}, x: {}, y: {}", this->index, this->x_pos, this->y_pos);
	UpdateStateChecksum((((uint64_t) this->x_pos) << 32) | this->y_pos);
	DEBUG_UPDATESTATECHECKSUM("RoadVehicle::Tick 2: v: {}, state: {}, frame: {}", this->index, this->state, this->frame);
	UpdateStateChecksum((((uint64_t) this->state) << 32) | this->frame);
	if (this->IsFrontEngine()) {
		if (!(this->IsRoadVehicleStopped() || this->IsWaitingInDepot() || PeepVehicleHeldForCrew(this))) this->running_ticks++;
		return RoadVehController(this);
	}

	return true;
}

/** The scene tile whose line on front @p v's stretch, or the junction before its arm, let it in, else INVALID_TILE. */
static TileIndex LetInSceneTile(const RoadVehicle *v)
{
	if (!HasBit(v->rvflags, RVF_SCENE_LINE_LET_IN)) return INVALID_TILE;
	const std::optional<Trackdir> trackdir = PartTrackdir(v);
	if (!trackdir.has_value() || IsReversingRoadTrackdir(*trackdir)) return INVALID_TILE;
	const std::optional<SceneHoldLine> line = SceneHoldLineOn(v->tile, TrackdirToExitdir(*trackdir));
	if (line.has_value()) return RoadLightStopTile(line->stop);
	/* Let in on the junction before J's arm, the grant holds through J. */
	const std::optional<RoadLightStop> before = RoadLightStopBefore(v, v->tile, *trackdir);
	return before.has_value() && OnRoadLightTileBefore(v, *before) ? RoadLightStopTile(*before) : INVALID_TILE;
}

void RoadVehicle::SetDestTile(TileIndex tile)
{
	if (tile == this->dest_tile) return;
	this->dest_tile = tile;
	RoadVehPathCache *cache = this->cached_path.get();
	if (cache == nullptr || cache->empty()) return;
	const TileIndex scene = cache->front_tile();
	/* A front a scene line let in keeps the way the light let it in for, as the light reads it until it drives in, and a
	 * turn back on its own tile, which an order change on loading there would otherwise drop. */
	const Trackdir scene_way = cache->front_td();
	const bool keeps_turn = HasBit(this->rvflags, RVF_SCENE_LINE_LET_IN) && scene == this->tile && IsReversingRoadTrackdir(scene_way);
	const bool keeps_scene_way = keeps_turn || scene == LetInSceneTile(this);
	cache->clear();
	if (keeps_scene_way) cache->push_front(scene, scene_way);
}

/** A part's place along its piece, in the tile's units, across the lanes. */
static int HalfPieceAlong(const RoadVehicle *u)
{
	const int x = u->x_pos & TILE_UNIT_MASK;
	const int y = u->y_pos & TILE_UNIT_MASK;
	return _half_piece_ways[u->state].piece < 2 ? y - x : x + y;
}

/**
 * The frame of a lane of a part's piece nearest to a place along it, since a piece's lanes differ in length.
 * @param u A part driving along a half-tile piece.
 * @param overtaking The overtaking bits of the lane.
 * @param along The place along the piece, as HalfPieceAlong gives it.
 * @param[out] miss How far along the frame lies past @p along, negative when short of it.
 * @return The frame.
 */
static uint8_t HalfPieceFrameNear(const RoadVehicle *u, uint8_t overtaking, int along, int &miss)
{
	const uint table = (u->state + (to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE)) ^ overtaking;
	const RoadDriveEntry *rdp = RoadDriveData(RoadTramType::Road, u->tile, table);
	const bool sum_lane = _half_piece_ways[u->state].piece < 2;
	uint8_t best_frame = 0;
	miss = INT_MAX;
	for (uint frame = 0; (rdp[frame].x & (RDE_NEXT_TILE | RDE_TURNED)) == 0; frame++) {
		const int gap = (sum_lane ? rdp[frame].y - rdp[frame].x : rdp[frame].x + rdp[frame].y) - along;
		/* On a tie the later frame wins, so the part never steps back. */
		if (std::abs(gap) > std::abs(miss)) continue;
		miss = gap;
		best_frame = frame;
	}
	return best_frame;
}

/**
 * Puts each road vehicle part on a tile with half-tile pieces or a plain straight at the frame of its table nearest where
 * it stands, since those tables change with the neighbours and their frame counts differ (DESIGN.md Diagonal roads).
 * @param tile A tile where a build or removal can change its pieces' end shapes.
 */
void ReseatRoadVehiclesOnHalfPieces(TileIndex tile)
{
	/* A plain straight drives a spread bend's table, which reads its neighbours, on its straight trackdirs only. */
	const bool pieces = IsRoadHalfPieceTile(tile);
	if (!pieces && !(IsNormalRoadTile(tile) && IsStraightRoad(GetRoadBits(tile, RoadTramType::Road)))) return;
	for (RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(tile)) {
		if (u->state > RVSB_TRACKDIR_MASK || GetRoadTramType(u->roadtype) != RoadTramType::Road) continue;
		if (!pieces && IsReversingRoadTrackdir(static_cast<Trackdir>(u->state))) continue;
		const uint table = (u->state + (to_underlying(_settings_game.vehicle.road_side) << RVS_DRIVE_SIDE)) ^ u->overtaking;
		const RoadDriveEntry *rdp = RoadDriveData(RoadTramType::Road, tile, table);
		const int x = u->x_pos & TILE_UNIT_MASK;
		const int y = u->y_pos & TILE_UNIT_MASK;
		int best = INT_MAX;
		uint best_gap = UINT_MAX;
		const uint old_frame = u->frame;
		/* A part turning at a joint stays on its own element's segment. */
		const bool joint_turn = IsJointTurn(tile, static_cast<Trackdir>(u->state));
		const uint first = joint_turn ? JointTurnSegment(tile, std::nullopt, u->frame) * JOINT_TURN_SEGMENT_FRAMES : 0;
		for (uint frame = first; (rdp[frame].x & (RDE_NEXT_TILE | RDE_TURNED)) == 0; frame++) {
			/* The part's next step goes to the frame after, so that point is the one kept a unit away. */
			const bool last = (rdp[frame + 1].x & (RDE_NEXT_TILE | RDE_TURNED)) != 0;
			const RoadDriveEntry &next = rdp[last ? frame : frame + 1];
			const int step = std::max(std::abs(next.x - x), std::abs(next.y - y)) + (last ? 1 : 0);
			/* A unit step fits best, so a part on its lane keeps its frame, then a tick standing, then the shortest hop. */
			const int miss = step == 1 ? 0 : (step == 0 ? 1 : step);
			/* On a tie the frame nearest the old one wins, else the later, so the part never steps back or skips ahead. */
			const uint gap = frame > old_frame ? frame - old_frame : old_frame - frame;
			if (miss > best || (miss == best && gap > best_gap)) continue;
			best = miss;
			best_gap = gap;
			u->frame = frame;
		}
		if (best > 1) _road_veh_turn_stats.hopping.insert(u->index);
	}
}

/**
 * Moves the parts of a vehicle on pieces to the other lane. The front goes level with where it is, and every other
 * part as far as the front moved, so an articulated vehicle keeps its spacing.
 * @param v The front of the vehicle.
 * @param overtaking The overtaking bits it moves to.
 * @param apply False only to check the move.
 * @return Whether every part ends up as far along as the front moved.
 */
static bool MoveHalfPieceFramesAcross(RoadVehicle *v, uint8_t overtaking, bool apply)
{
	int shift = 0;
	bool spaced = true;
	for (RoadVehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->overtaking == overtaking || !IsHalfPieceDriveState(u)) continue;
		/* A part round a bend from the front stays level, since the front's shift runs along another line. */
		const bool along_front = u != v && u->direction == v->direction;
		int miss;
		const uint8_t frame = HalfPieceFrameNear(u, overtaking, HalfPieceAlong(u) + (along_front ? shift : 0), miss);
		if (u == v) shift = miss;
		if (u != v && (miss != 0 || !along_front)) spaced = false;
		if (!apply) continue;
		u->frame = frame;
		_road_veh_turn_stats.hopping.insert(u->index);
	}
	return spaced;
}

void RoadVehicle::SetRoadVehicleOvertaking(uint8_t overtaking)
{
	if (IsInsideMM(this->state, RVSB_IN_DT_ROAD_STOP, RVSB_IN_DT_ROAD_STOP_END)) RoadStop::GetByTile(this->tile, GetRoadStopType(this->tile))->Leave(this);

	MoveHalfPieceFramesAcross(this, overtaking, true);
	for (RoadVehicle *u = this; u != nullptr; u = u->Next()) {
		u->overtaking = overtaking;
		if (u->state == RVSB_WORMHOLE) u->overtaking |= 1;
	}

	if (IsInsideMM(this->state, RVSB_IN_DT_ROAD_STOP, RVSB_IN_DT_ROAD_STOP_END)) RoadStop::GetByTile(this->tile, GetRoadStopType(this->tile))->Enter(this);
}

static void CheckIfRoadVehNeedsService(RoadVehicle *v)
{
	/* If we already got a slot at a stop, use that FIRST, and go to a depot later */
	if (Company::Get(v->owner)->settings.vehicle.servint_roadveh == 0 || !v->NeedsAutomaticServicing()) return;
	if (v->IsChainInDepot()) {
		VehicleServiceInDepot(v);
		return;
	}

	uint max_penalty = _settings_game.pf.yapf.maximum_go_to_depot_penalty;

	FindDepotData rfdd = FindClosestRoadDepot(v, max_penalty * (v->current_order.IsType(OT_GOTO_DEPOT) ? 2 : 1));
	/* Only go to the depot if it is not too far out of our way. */
	if (rfdd.best_length == UINT_MAX || rfdd.best_length > max_penalty * (v->current_order.IsType(OT_GOTO_DEPOT) && v->current_order.GetDestination() == GetDepotIndex(rfdd.tile) ? 2 : 1)) {
		if (v->current_order.IsType(OT_GOTO_DEPOT)) {
			/* If we were already heading for a depot but it has
			 * suddenly moved farther away, we continue our normal
			 * schedule? */
			v->current_order.MakeDummy();
			SetWindowWidgetDirty(WindowClass::VehicleView, v->index, WID_VV_START_STOP);
		}
		return;
	}

	DepotID depot = GetDepotIndex(rfdd.tile);

	if (v->current_order.IsType(OT_GOTO_DEPOT) &&
			v->current_order.GetNonStopType() & ONSF_NO_STOP_AT_INTERMEDIATE_STATIONS &&
			!Chance16(1, 20)) {
		return;
	}

	v->gv_flags.Set(GroundVehicleFlag::SuppressImplicitOrders);
	v->current_order.MakeGoToDepot(depot, {OrderDepotTypeFlag::Service});
	v->SetDestTile(rfdd.tile);
	SetWindowWidgetDirty(WindowClass::VehicleView, v->index, WID_VV_START_STOP);
}

void RoadVehicle::OnNewDay()
{
	if (!this->IsFrontEngine() || this->IsCompanyVan()) return;

	if (!EconTime::UsingWallclockUnits()) AgeVehicle(this);
	EconomyAgeVehicle(this);

	if ((++this->day_counter & 7) == 0) DecreaseVehicleValue(this);
}

void RoadVehicle::OnPeriodic()
{
	if (!this->IsFrontEngine()) return;
	/* A van is free: no wear, breakdowns, servicing, running cost or fuel. */
	if (this->IsCompanyVan()) {
		this->fuel.progress = 0;
		return;
	}

	if (this->blocked_ctr == 0) CheckVehicleBreakdown(this);

	CheckIfRoadVehNeedsService(this);

	CheckOrders(this);

	if (this->running_ticks == 0) return;

	AddVehicleWear(this);

	CommandCost cost(ExpensesType::RoadVehRun, this->GetRunningCost() * this->running_ticks / (DAYS_IN_YEAR * DAY_TICKS));

	this->profit_this_year -= cost.GetCost();
	this->running_ticks = 0;

	SubtractMoneyFromCompanyFract(this->owner, cost);
	ChargePeepFuel(this);

	SetWindowDirty(WindowClass::VehicleDetails, this->index);
	DirtyVehicleListWindowForVehicle(this);
}

Trackdir RoadVehicle::GetVehicleTrackdir() const
{
	if (this->vehstatus.Test(VehState::Crashed)) return INVALID_TRACKDIR;

	if (this->IsInDepot()) {
		/* We'll assume the road vehicle is facing outwards */
		return DiagDirToDiagTrackdir(GetRoadDepotDirection(this->tile));
	}

	if (IsBayRoadStopTile(this->tile)) {
		/* We'll assume the road vehicle is facing outwards */
		return DiagDirToDiagTrackdir(GetBayRoadStopDir(this->tile)); // Road vehicle in a station
	}

	/* Drive through road stops / wormholes (tunnels) */
	if (this->state > RVSB_TRACKDIR_MASK) return DiagDirToDiagTrackdir(DirToDiagDir(this->direction));

	/* If vehicle's state is a valid track direction (vehicle is not turning around) return it,
	 * otherwise transform it into a valid track direction */
	return (Trackdir)((IsReversingRoadTrackdir((Trackdir)this->state)) ? (this->state - 6) : this->state);
}

uint16_t RoadVehicle::GetMaxWeight() const
{
	uint16_t weight = CargoSpec::Get(this->cargo_type)->WeightOfNUnits(this->GetEngine()->DetermineCapacity(this));

	/* Vehicle weight is not added for articulated parts. */
	if (!this->IsArticulatedPart()) {
		/* Road vehicle weight is in units of 1/4 t. */
		weight += GetVehicleProperty(this, PROP_ROADVEH_WEIGHT, RoadVehInfo(this->engine_type)->weight) / 4;
	}

	return weight;
}
