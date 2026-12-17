/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_promenade.cpp A resort's promenade: the strip by the shore or up a street where it builds its big hotels (DESIGN.md Resort hotel zone). */

#include "../stdafx.h"
#include "peep_corridor.h"
#include "peep_town.h"
#include "peep.h"
#include "peep_walk.h"
#include "../bridge_map.h"
#include "../clear_map.h"
#include "../command_func.h"
#include "../company_func.h"
#include "../core/backup_type.hpp"
#include "../core/math_func.hpp"
#include "../core/random_func.hpp"
#include "../debug.h"
#include "../genworld.h"
#include "../house.h"
#include "../landscape.h"
#include "../map_func.h"
#include "../newgrf_house.h"
#include "../road_cmd.h"
#include "../road_func.h"
#include "../road_map.h"
#include "../settings_type.h"
#include "../slope_func.h"
#include "../tile_map.h"
#include "../town.h"
#include "../town_map.h"
#include "../tree_map.h"
#include "../water_map.h"
#include "../worldgen/town_skeleton.h"
#include "../industry_fields.h"

#include <algorithm>
#include <array>

#include "../safeguards.h"

/** Residents a resort needs for its promenade, and to build hotels on it. */
static constexpr uint32_t PROMENADE_RESIDENTS = 300;
/** Residents from which a promenade is laid long. */
static constexpr uint32_t PROMENADE_LONG_RESIDENTS = 2000;
/** Tiles a promenade runs along, short and long, and the fewest a place can cut it to. */
static constexpr uint PROMENADE_LENGTH = 12;
static constexpr uint PROMENADE_LONG_LENGTH = 20;
static constexpr uint PROMENADE_SHORTEST = 4;
/** Plots for a big hotel a place must have for a promenade to be laid there. */
static constexpr uint PROMENADE_LEAST_PLOTS = 2;
/** Every promenade tile lies within this many tiles of a house of the town outside zones, as quarter zones do. */
static constexpr uint PROMENADE_REACH = 6;
/** The reach and spur of the last fallback, for a resort no place within PROMENADE_REACH takes. Defaults, to tune by playing. */
static constexpr uint PROMENADE_FAR_REACH = 12;
static constexpr uint PROMENADE_FAR_SPUR = 8;
/** House tiles a promenade's road row can run over, pulled down when it is laid, so a built-up shore still takes one with no mass clearing. A default, to tune by playing. */
static constexpr uint PROMENADE_WALK_HOUSES = 3;
/** How far past twice its thinning radius the scan for a town's houses reaches. */
static constexpr uint PROMENADE_SCAN_PAST_EDGE = 16;
/** Tiles toward the sea from a shore promenade's road row, or from its plots when the hotels stand between, within which the sea or its coast lies along half the row, so a straight row fits a ragged shore. A default, to tune by playing. */
static constexpr uint PROMENADE_SHORE_REACH = 2;
/** The farthest a shore promenade looks for the sea from its road row: across its plots and the shore reach past them. */
static constexpr uint PROMENADE_SHORE_LOOK = PROMENADE_DEPTH - 1 + PROMENADE_SHORE_REACH;

/** Whether @p tile is sea, rocks in the sea, or the coast beside it. */
static bool IsShoreWater(TileIndex tile)
{
	if (!IsTileType(tile, TileType::Water)) return false;
	const bool sea_rocks = GetWaterTileType(tile) == WaterTileType::ClearRocks && GetWaterClass(tile) == WaterClass::Sea;
	return IsSea(tile) || IsCoast(tile) || sea_rocks;
}

/** The middle tile of @p area. */
static TileIndex MiddleOf(const TileArea &area)
{
	return TileAddXY(area.tile, area.w / 2, area.h / 2);
}

/** The axis @p zone runs along, across the side its road lies on. */
static Axis PromenadeAxis(const TownZone &zone)
{
	return OtherAxis(DiagDirToAxis(zone.front));
}

/** The row of a promenade @p area of 3 deep whose road lies on its @p front side. */
static TileArea WalkRowOf(const TileArea &area, DiagDirection front)
{
	const uint x = TileX(area.tile);
	const uint y = TileY(area.tile);
	switch (front) {
		case DiagDirection::NE: return TileArea(TileXY(x, y), 1, area.h);
		case DiagDirection::SW: return TileArea(TileXY(x + area.w - 1, y), 1, area.h);
		case DiagDirection::NW: return TileArea(TileXY(x, y), area.w, 1);
		case DiagDirection::SE: return TileArea(TileXY(x, y + area.h - 1), area.w, 1);
		default: NOT_REACHED();
	}
}

/** The two rows of a promenade @p area behind its road on its @p front side. */
static TileArea PlotRowsOf(const TileArea &area, DiagDirection front)
{
	const uint x = TileX(area.tile);
	const uint y = TileY(area.tile);
	switch (front) {
		case DiagDirection::NE: return TileArea(TileXY(x + 1, y), area.w - 1, area.h);
		case DiagDirection::SW: return TileArea(TileXY(x, y), area.w - 1, area.h);
		case DiagDirection::NW: return TileArea(TileXY(x, y + 1), area.w, area.h - 1);
		case DiagDirection::SE: return TileArea(TileXY(x, y), area.w, area.h - 1);
		default: NOT_REACHED();
	}
}

/** Whether the road row of a promenade @p area on its @p front side meets a road already, so it needs no spur. */
static bool RowMeetsRoad(const TileArea &area, DiagDirection front)
{
	for (const TileIndex tile : WalkRowOf(area, front)) {
		if (IsNormalRoadTile(tile)) return true;
	}
	return false;
}

/** The row of @p zone its promenade road runs along. */
TileArea PromenadeWalk(const TownZone &zone)
{
	return WalkRowOf(zone.area, zone.front);
}

/** The two rows of @p zone behind its road, where its hotels stand. */
TileArea PromenadePlots(const TownZone &zone)
{
	return PlotRowsOf(zone.area, zone.front);
}

/** The promenade of @p town, else nullptr. */
const TownZone *TownPromenade(TownID town)
{
	for (const TownZone &zone : _town_zones) {
		if (zone.kind == TownZoneKind::Promenade && zone.town == town) return &zone;
	}
	return nullptr;
}

/** The word a console line uses for @p shape. */
std::string_view PromenadeShapeName(PromenadeShape shape)
{
	switch (shape) {
		case PromenadeShape::None: return "none";
		case PromenadeShape::Shore: return "shore";
		case PromenadeShape::ShoreBehind: return "shore behind";
		case PromenadeShape::Slope: return "slope";
		case PromenadeShape::Main: return "main";
	}
	NOT_REACHED();
}

/** Whether the building on house tile @p tile is a hotel, read from its north tile, since its other tiles might hold no beds. */
static bool IsHotelTile(TileIndex tile)
{
	HouseID house = GetHouseType(tile);
	GetHouseNorthPart(house);
	return HouseBeds(HouseSpec::Get(house)) > 0;
}

/** Whether @p tile is a house a promenade counts as its own: a hotel. */
bool IsPromenadeHotelTile(TileIndex tile)
{
	return IsTileType(tile, TileType::House) && IsHotelTile(tile);
}

/** How far a promenade can lie from the town and what it can clear: the usual rules, or the last fallback's for a resort no near place takes. */
struct PromenadeRules {
	uint reach;  ///< Tiles from a house of the town outside zones within which every land tile of the box lies.
	uint spur;   ///< Tiles inland a spur runs from past an end of the road row to meet a road.
	bool fields; ///< Whether farm fields count as open land, cleared as the town clears them for its roads.
};

/** The usual rules: a spur runs past the two plot rows and one more. */
static constexpr PromenadeRules PROMENADE_NEAR_RULES{PROMENADE_REACH, PROMENADE_DEPTH + 1, false};
static constexpr PromenadeRules PROMENADE_FAR_RULES{PROMENADE_FAR_REACH, PROMENADE_FAR_SPUR, true};

/** Whether @p tile is open land a promenade can take, as IsOpenTownLand says, or a farm field when @p fields says so. A field is no industry tile. */
static bool IsPromenadeLand(TileIndex tile, bool fields)
{
	if (IsOpenTownLand(tile)) return true;
	return fields && TownMayTakeField(tile) && !IsSteepSlope(GetTileSlope(tile));
}

/** Which tiles lie near a house of the town outside zones, within the reach of the rules: the land the town holds and its edge. */
class TownReach {
public:
	TownReach(const Town *t, const PromenadeRules &rules) : rules(rules)
	{
		const uint scan = TownThinRadius(t->cache.num_houses) * 2 + PROMENADE_SCAN_PAST_EDGE + rules.reach;
		const uint cx = TileX(t->xy);
		const uint cy = TileY(t->xy);
		this->x0 = cx - std::min(cx, scan);
		this->y0 = cy - std::min(cy, scan);
		this->w = std::min(cx + scan, Map::MaxX()) - this->x0 + 1;
		this->h = std::min(cy + scan, Map::MaxY()) - this->y0 + 1;
		/* Houses summed over every box from the corner, so a square's count is four reads. */
		this->sums.assign(static_cast<size_t>(this->w + 1) * (this->h + 1), 0);
		for (uint y = 0; y < this->h; y++) {
			for (uint x = 0; x < this->w; x++) {
				const TileIndex tile = TileXY(this->x0 + x, this->y0 + y);
				const bool house = IsTileType(tile, TileType::House) && GetTownIndex(tile) == t->index && TownZoneAt(tile) == TownZoneKind::None;
				this->Sum(x + 1, y + 1) = (house ? 1 : 0) + this->Sum(x, y + 1) + this->Sum(x + 1, y) - this->Sum(x, y);
			}
		}
		const TileArea box = this->Box();
		for (const Town *other : Town::Iterate()) {
			const TileArea centre = OldCentreToCome(other);
			if (centre.Intersects(box)) this->old_centres.push_back(centre);
		}
		for (uint y = 0; y < this->h && !this->sea; y++) {
			for (uint x = 0; x < this->w; x++) {
				const TileIndex tile = TileXY(this->x0 + x, this->y0 + y);
				if (IsShoreWater(tile) && this->Near(tile)) {
					this->sea = true;
					break;
				}
			}
		}
		if (this->sea) this->MeasureShore();
	}

	/** Whether a house of the town outside zones stands within the rules' reach of @p tile. */
	bool Near(TileIndex tile) const
	{
		const int x = static_cast<int>(TileX(tile)) - static_cast<int>(this->x0);
		const int y = static_cast<int>(TileY(tile)) - static_cast<int>(this->y0);
		const int reach = static_cast<int>(this->rules.reach);
		if (x < 0 || y < 0 || x >= static_cast<int>(this->w) || y >= static_cast<int>(this->h)) return false;
		const uint left = std::max(x - reach, 0);
		const uint top = std::max(y - reach, 0);
		const uint right = std::min<uint>(x + reach + 1, this->w);
		const uint bottom = std::min<uint>(y + reach + 1, this->h);
		return this->Sum(right, bottom) - this->Sum(left, bottom) - this->Sum(right, top) + this->Sum(left, top) > 0;
	}

	/** Whether the sea or its coast lies within the reach. */
	bool HasSea() const { return this->sea; }

	/** The rules the reach was measured by. */
	const PromenadeRules &Rules() const { return this->rules; }

	/** Whether @p tile lies in the old centre a town near has, or in the square it will get, which a promenade keeps clear of. */
	bool InOldCentreToCome(TileIndex tile) const
	{
		return std::ranges::any_of(this->old_centres, [tile](const TileArea &centre) { return centre.Contains(tile); });
	}

	/** Every tile of the box the town's houses are looked for in, row by row. */
	TileArea Box() const { return TileArea(TileXY(this->x0, this->y0), this->w, this->h); }

	/** The fewest steps, up to @p steps, within which the sea or its coast lies toward @p side of at least half the tiles of @p row, 0 when it lies farther. */
	uint ShoreReach(const TileArea &row, DiagDirection side, uint steps) const
	{
		const uint length = std::max<uint>(row.w, row.h);
		const uint needed = (length + 1) / 2;
		std::array<uint, PROMENADE_SHORE_LOOK + 1> tiles_at{};
		uint shore = 0;
		uint left = length;
		for (const TileIndex tile : row) {
			const uint found = this->ShoreSteps(tile, side);
			left--;
			if (found != 0 && found <= steps) {
				tiles_at[found]++;
				shore++;
			}
			if (shore + left < needed) return 0;
		}
		uint within = 0;
		for (uint reach = 1; reach <= steps; reach++) {
			within += tiles_at[reach];
			if (within >= needed) return reach;
		}
		return 0;
	}

private:
	/** Fills the steps to the sea from every tile of the box on each side, up to PROMENADE_SHORE_LOOK. */
	void MeasureShore()
	{
		this->shore_steps.assign(static_cast<size_t>(this->w) * this->h, {});
		for (uint y = 0; y < this->h; y++) {
			for (uint x = 0; x < this->w; x++) {
				const TileIndex tile = TileXY(this->x0 + x, this->y0 + y);
				std::array<uint8_t, to_underlying(DiagDirection::End)> &steps = this->shore_steps[static_cast<size_t>(y) * this->w + x];
				for (DiagDirection side = DiagDirection::Begin; side < DiagDirection::End; side++) {
					const TileIndexDiffC step = TileIndexDiffCByDiagDir(side);
					for (uint s = 1; s <= PROMENADE_SHORE_LOOK; s++) {
						const TileIndex beyond = TileAddWrap(tile, step.x * s, step.y * s);
						if (beyond == INVALID_TILE) break;
						if (!IsShoreWater(beyond)) continue;
						steps[to_underlying(side)] = static_cast<uint8_t>(s);
						break;
					}
				}
			}
		}
	}

	/** Steps from @p tile toward @p side to the nearest sea or coast, 0 when none lies within PROMENADE_SHORE_LOOK or the tile is outside the box. */
	uint8_t ShoreSteps(TileIndex tile, DiagDirection side) const
	{
		const uint x = TileX(tile) - this->x0;
		const uint y = TileY(tile) - this->y0;
		if (TileX(tile) < this->x0 || TileY(tile) < this->y0 || x >= this->w || y >= this->h || this->shore_steps.empty()) return 0;
		return this->shore_steps[static_cast<size_t>(y) * this->w + x][to_underlying(side)];
	}

	uint32_t &Sum(uint x, uint y) { return this->sums[static_cast<size_t>(y) * (this->w + 1) + x]; }
	uint32_t Sum(uint x, uint y) const { return this->sums[static_cast<size_t>(y) * (this->w + 1) + x]; }

	PromenadeRules rules;
	uint x0 = 0;
	uint y0 = 0;
	uint w = 0;
	uint h = 0;
	std::vector<uint32_t> sums;
	bool sea = false;
	std::vector<TileArea> old_centres;
	std::vector<std::array<uint8_t, to_underlying(DiagDirection::End)>> shore_steps;
};

/** The promenade box whose road row starts at @p walk_start, runs @p length tiles toward the higher coordinate, and lies on the @p front side, if it is on the map. */
static std::optional<TileArea> PromenadeBox(TileIndex walk_start, DiagDirection front, uint length)
{
	int x = TileX(walk_start);
	int y = TileY(walk_start);
	int w = length;
	int h = PROMENADE_DEPTH;
	if (DiagDirToAxis(front) == Axis::X) std::swap(w, h);
	if (front == DiagDirection::SW) x -= PROMENADE_DEPTH - 1;
	if (front == DiagDirection::SE) y -= PROMENADE_DEPTH - 1;
	if (x < 1 || y < 1 || x + w > static_cast<int>(Map::MaxX()) || y + h > static_cast<int>(Map::MaxY())) return std::nullopt;
	return TileArea(TileXY(x, y), w, h);
}

/** Whether @p tile has a road with all of @p bits. Diagonal pieces never count, as a pair's bits are all four. */
static bool HasRoadPieces(TileIndex tile, RoadBits bits)
{
	return IsNormalRoadTile(tile) && !HasRoadHalfPieces(tile) && (GetRoadBits(tile, RoadTramType::Road) & bits) == bits;
}

/** Whether @p tile has a road with both pieces along @p axis. */
static bool RoadRunsThrough(TileIndex tile, Axis axis)
{
	return HasRoadPieces(tile, AxisToRoadBits(axis));
}

/** Runs, or with @p execute false tests, the town's road command for @p bits of @p t on @p tile, in the type of a road there, else the town's street type. */
static bool BuildTownRoadPieces(const Town *t, TileIndex tile, RoadBits bits, bool execute)
{
	const RoadType rt = IsNormalRoadTile(tile) ? GetRoadTypeRoad(tile) : GetTownStreetRoadType();
	if (rt == INVALID_ROADTYPE) return false;
	AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
	DoCommandFlags flags{DoCommandFlag::Auto, DoCommandFlag::NoWater};
	if (execute) flags.Set(DoCommandFlag::Execute);
	return Command<Commands::BuildRoad>::Do(flags, tile, bits, rt, {}, t->index, BuildRoadFlags::None).Succeeded();
}

/** Lays, or with @p execute false tests, road @p bits of @p t on @p tile as the town lays its streets, over a farm field when @p fields says so. A tile that has them passes. */
static bool LayTownRoadPieces(const Town *t, TileIndex tile, RoadBits bits, bool execute, bool fields)
{
	if (HasRoadPieces(tile, bits)) return true;
	if (!t->GetAllowBuildRoads()) return false;
	if (IsNormalRoadTile(tile)) {
		if (!MayTownModifyRoad(tile) || !MainRoadTakesStreet(tile, bits, GetTownStreetRoadType())) return false;
	} else if (!IsPromenadeLand(tile, fields)) {
		return false;
	}
	return BuildTownRoadPieces(t, tile, bits, execute);
}

/** Whether @p t can lay its promenade road along @p axis on @p tile, over a farm field when @p fields says so, or one is there. */
static bool WalkTakesRoad(const Town *t, TileIndex tile, Axis axis, bool fields)
{
	return LayTownRoadPieces(t, tile, AxisToRoadBits(axis), false, fields);
}

/** A spur joining a promenade's road row to a street: its tiles from past one end of the row inland to the road it meets. */
struct SpurRoad {
	std::vector<TileIndex> path; ///< From the tile past the row's end to the road it meets.
	bool far_end;                ///< Whether it leaves past the row's end of higher coordinate.
};

/** The way a spur leaves a promenade's road row on the @p front side, past the row's end of higher coordinate when @p far_end says so. */
static DiagDirection SpurOutward(DiagDirection front, bool far_end)
{
	if (OtherAxis(DiagDirToAxis(front)) == Axis::X) return far_end ? DiagDirection::SW : DiagDirection::NE;
	return far_end ? DiagDirection::SE : DiagDirection::NW;
}

/**
 * The tiles of the spur from the tile past one end of the road row of a promenade on @p area, with its road on the @p front side, inland beside the
 * box until it meets a road within the rules' spur.
 * @return The tiles, the road it meets last, or none when it meets none or crosses a keep-out, a zone or a passage end.
 */
static std::vector<TileIndex> SpurPath(const TileArea &area, DiagDirection front, bool far_end, const PromenadeRules &rules)
{
	const TileArea walk = WalkRowOf(area, front);
	const TileIndex end = far_end ? TileAddXY(walk.tile, walk.w - 1, walk.h - 1) : walk.tile;
	const DiagDirection inland = ReverseDiagDir(front);
	std::vector<TileIndex> path;
	TileIndex tile = TileAddByDiagDir(end, SpurOutward(front, far_end));
	for (uint i = 0; i < rules.spur && IsValidTile(tile); i++) {
		path.push_back(tile);
		if (IsNormalRoadTile(tile)) return path;
		if (InTownRoadKeepOut(tile) || TownZoneOn(tile) != nullptr || IsWalkPassageEnd(tile)) return {};
		tile = TileAddByDiagDir(tile, inland);
	}
	return {};
}

/** Lays, or with @p execute false tests, the road of @p t along @p spur from a road row on the @p front side, over farm fields when @p fields says so. */
static bool LaySpur(const Town *t, const SpurRoad &spur, DiagDirection front, bool fields, bool execute)
{
	const DiagDirection outward = SpurOutward(front, spur.far_end);
	const DiagDirection inland = ReverseDiagDir(front);
	for (size_t i = 0; i < spur.path.size(); i++) {
		RoadBits bits = DiagDirToRoadBits(i == 0 ? ReverseDiagDir(outward) : front);
		if (i + 1 < spur.path.size()) bits |= DiagDirToRoadBits(inland);
		if (!LayTownRoadPieces(t, spur.path[i], bits, execute, fields)) return false;
	}
	return true;
}

/** The tiles a promenade on @p area lays its road on: its road row on the @p front side, and the path of @p spur when it has one. */
static std::vector<TileIndex> PromenadeRoad(const TileArea &area, DiagDirection front, const std::optional<SpurRoad> &spur)
{
	std::vector<TileIndex> road;
	for (const TileIndex tile : WalkRowOf(area, front)) road.push_back(tile);
	if (spur.has_value()) road.insert(road.end(), spur->path.begin(), spur->path.end());
	return road;
}

/**
 * The spur that joins the road row of a promenade on @p area, with its road on the @p front side, to a street, past its near end, else its far end:
 * the first whose road @p t can lay and whose fields, with the row's, the town can take as one loss (DESIGN.md Farm fields).
 */
static std::optional<SpurRoad> PickSpur(const Town *t, const TileArea &area, DiagDirection front, const PromenadeRules &rules)
{
	for (const bool far_end : {false, true}) {
		std::optional<SpurRoad> spur = SpurRoad{SpurPath(area, front, far_end, rules), far_end};
		if (spur->path.empty() || !LaySpur(t, *spur, front, rules.fields, false)) continue;
		if (WorksMayTakeFields(PromenadeRoad(area, front, spur)).Failed()) continue;
		return spur;
	}
	return std::nullopt;
}

/**
 * Whether a promenade of @p t can cover @p tile: land of the town or open land at its edge, never an industry, a station, rail, an object, a bridge or
 * tunnel, a station ring, another town's house, another zone or an old centre a town near has or will get. Water only when @p sea says so, and only the
 * sea or its coast off the road row, which nothing builds on. A house still building is refused, since the zone counts it as growth's.
 * @param t The town.
 * @param reach The town's reach.
 * @param tile The tile.
 * @param walk Whether the tile lies on the promenade's road row.
 * @param sea Whether the promenade may hold the sea.
 * @return Whether it may.
 */
static bool PromenadeTakesTile(const Town *t, const TownReach &reach, TileIndex tile, bool walk, bool sea)
{
	if (reach.InOldCentreToCome(tile)) return false;
	if (IsBridgeAbove(tile) || TownZoneOn(tile) != nullptr || InOldCentre(tile) || InStationRing(tile) || IsWalkPassageEnd(tile)) return false;
	switch (GetTileType(tile)) {
		case TileType::Fields:
			if (!TownMayTakeField(tile)) return false;
			[[fallthrough]];
		case TileType::Clear:
		case TileType::Trees:
			return walk || !IsSteepSlope(GetTileSlope(tile));
		case TileType::Road:
			return IsNormalRoadTile(tile);
		case TileType::House:
			return GetTownIndex(tile) == t->index && IsHouseCompleted(tile);
		case TileType::Water:
			return sea && !walk && IsShoreWater(tile);
		default:
			return false;
	}
}

/** Whether every tile of the house on @p tile lies on @p area. */
static bool HouseLiesIn(TileIndex tile, const TileArea &area)
{
	HouseID north_type = GetHouseType(tile);
	const TileIndex north = tile + GetHouseNorthPart(north_type);
	const HouseSpec *hs = HouseSpec::Get(north_type);
	const uint w = hs->building_flags.Any(BUILDING_2_TILES_X) ? 2 : 1;
	const uint h = hs->building_flags.Any(BUILDING_2_TILES_Y) ? 2 : 1;
	return area.Contains(north) && area.Contains(TileAddXY(north, w - 1, h - 1));
}

/** Whether @p t can pull down the house on @p tile for a hotel on @p area: an old house of its own that lies wholly on @p area. */
static bool TownMayReplaceHouse(const Town *t, TileIndex tile, const TileArea &area)
{
	if (GetTownIndex(tile) != t->index || IsHotelTile(tile) || IsPeepCorridorHouse(tile) || !CanDeleteHouse(tile)) return false;
	HouseID north_type = GetHouseType(tile);
	GetHouseNorthPart(north_type);
	/* CanDeleteHouse lets world generation pull down anything, while play never takes a protected house. */
	if (HouseSpec::Get(north_type)->extra_flags.Test(HouseExtraFlag::BuildingIsProtected)) return false;
	return HouseLiesIn(tile, area);
}

/** Whether a big hotel can take the 2 by 2 @p square someday: level land, farm fields too when @p fields says so, or old houses of @p t the town can pull down, with no road on it. */
static bool SquareCouldHoldHotel(const Town *t, const TileArea &square, bool fields)
{
	if (!AreaLevel(square)) return false;
	for (const TileIndex tile : square) {
		if (IsTileType(tile, TileType::House)) {
			if (!TownMayReplaceHouse(t, tile, square)) return false;
			continue;
		}
		if (!IsPromenadeLand(tile, fields)) return false;
	}
	return true;
}

/** The 2 by 2 squares along the plot rows @p plots of a promenade running along @p along, one from each tile on. */
static std::vector<TileArea> PlotSquares(const TileArea &plots, Axis along)
{
	const uint length = along == Axis::X ? plots.w : plots.h;
	std::vector<TileArea> squares;
	for (uint offset = 0; offset + 1 < length; offset++) {
		const TileIndex corner = TileAddXY(plots.tile, along == Axis::X ? offset : 0, along == Axis::Y ? offset : 0);
		squares.emplace_back(corner, 2, 2);
	}
	return squares;
}

/** Plots for a big hotel side by side along the plot rows @p plots, taken from the low end on, on farm fields too when @p fields says so. */
static uint CountHotelPlots(const Town *t, const TileArea &plots, Axis along, bool fields)
{
	const std::vector<TileArea> squares = PlotSquares(plots, along);
	uint count = 0;
	for (size_t i = 0; i < squares.size(); i++) {
		if (!SquareCouldHoldHotel(t, squares[i], fields)) continue;
		count++;
		i++;
	}
	return count;
}

/** The arms of @p bits on @p tile that point into a diagonal piece's side that the piece leaves open, where a street laid there would dead-end. */
static RoadBits ArmsAtPieceSides(TileIndex tile, RoadBits bits)
{
	RoadBits arms{};
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		if (!bits.Any(DiagDirToRoadBits(dir))) continue;
		const TileIndex beyond = TileAddByDiagDir(tile, dir);
		if (!IsValidTile(beyond) || !IsRoadHalfPieceTile(beyond)) continue;
		if (GetAnyRoadBits(beyond, RoadTramType::Road, true).Any(DiagDirToRoadBits(ReverseDiagDir(dir)))) continue;
		arms |= DiagDirToRoadBits(dir);
	}
	return arms;
}

/**
 * Whether @p t can lay a promenade on @p area with its road on the @p front side: every land tile in reach and one the promenade can cover, room for
 * its road over at most PROMENADE_WALK_HOUSES old houses, plots for two big hotels, and a road at its row or a spur from an end of it to a street,
 * the fields under the row and spur taken as one loss.
 * @param t The town.
 * @param reach The town's reach.
 * @param area The promenade's box.
 * @param front The side its road row lies on.
 * @param sea Whether the box may hold the sea or its coast off its road row.
 * @return Whether it fits.
 */
static bool PromenadeFits(const Town *t, const TownReach &reach, const TileArea &area, DiagDirection front, bool sea)
{
	const TileArea walk = WalkRowOf(area, front);
	for (const TileIndex tile : area) {
		const bool water = IsTileType(tile, TileType::Water);
		if (!water && !reach.Near(tile)) return false;
		if (!PromenadeTakesTile(t, reach, tile, walk.Contains(tile), sea)) return false;
		if (water) continue;
		/* A house across the edge can never be renewed or pulled down. */
		if (IsTileType(tile, TileType::House) && !HouseLiesIn(tile, area)) return false;
	}
	/* Kept a tile off every other zone, as the quarter zones keep. */
	const TileArea ring(TileXY(TileX(area.tile) - 1, TileY(area.tile) - 1), area.w + 2, area.h + 2);
	for (const TileIndex tile : ring) {
		if (TownZoneOn(tile) != nullptr) return false;
	}
	const Axis along = OtherAxis(DiagDirToAxis(front));
	const PromenadeRules &rules = reach.Rules();
	if (CountHotelPlots(t, PlotRowsOf(area, front), along, rules.fields) < PROMENADE_LEAST_PLOTS) return false;
	uint houses = 0;
	for (const TileIndex tile : walk) {
		if (IsTileType(tile, TileType::House)) {
			if (++houses > PROMENADE_WALK_HOUSES || !t->GetAllowBuildRoads() || !TownMayReplaceHouse(t, tile, area)) return false;
			continue;
		}
		if (!WalkTakesRoad(t, tile, along, rules.fields) || ArmsAtPieceSides(tile, AxisToRoadBits(along)).Any()) return false;
	}
	if (RowMeetsRoad(area, front)) return WorksMayTakeFields(PromenadeRoad(area, front, std::nullopt)).Succeeded();
	return PickSpur(t, area, front, rules).has_value();
}

/** A place a promenade could go, and how good it is: lower first, ties in the order the map scan found them. */
struct PromenadeCandidate {
	int64_t rank;
	TileArea area;
	DiagDirection front;
};

/** The best of @p candidates, which must not be empty. */
static const PromenadeCandidate &BestCandidate(std::vector<PromenadeCandidate> &candidates)
{
	std::ranges::stable_sort(candidates, {}, &PromenadeCandidate::rank);
	return candidates.front();
}

/** Distance from the middle of @p area to the centre of @p t. */
static int64_t DistanceToCentre(const Town *t, const TileArea &area)
{
	return IntSqrt(DistanceSquare(MiddleOf(area), t->xy));
}

/** Rank added for each step a shore place lies off its best distance to the sea, past any distance to the centre, so the promenade leaves no strip for houses by the sea. */
static constexpr int64_t SHORE_STEP_RANK = int64_t{1} << 16;

/**
 * Shore places @p length long with the sea or its coast within PROMENADE_SHORE_REACH tiles of their road, or of their plots when @p behind, along half
 * its length, nearest the sea first, then nearest the centre. The promenade's road runs along the sea with its hotels inland, or, when @p behind says
 * so, a town street runs inland with the hotels between it and the sea, which can reach into the plot rows.
 */
static std::vector<PromenadeCandidate> ShoreCandidates(const Town *t, const TownReach &reach, uint length, bool behind)
{
	std::vector<PromenadeCandidate> candidates;
	for (const TileIndex start : reach.Box()) {
		if (IsTileType(start, TileType::Water) || !reach.Near(start)) continue;
		for (DiagDirection sea = DiagDirection::Begin; sea < DiagDirection::End; sea++) {
			const DiagDirection front = behind ? ReverseDiagDir(sea) : sea;
			const std::optional<TileArea> area = PromenadeBox(start, front, length);
			if (!area.has_value()) continue;
			const uint shore_reach = reach.ShoreReach(WalkRowOf(*area, front), sea, behind ? PROMENADE_SHORE_LOOK : PROMENADE_SHORE_REACH);
			if (shore_reach == 0 || !PromenadeFits(t, reach, *area, front, true)) continue;
			/* Behind hotels the sea is best just past the plots, since nearer it takes plot tiles. */
			const uint off_sea = behind ? Delta(shore_reach, PROMENADE_DEPTH) : shore_reach;
			candidates.push_back({SHORE_STEP_RANK * off_sea + DistanceToCentre(t, *area), *area, front});
		}
	}
	return candidates;
}

/** Whether @p tile is a road of @p t, of the main road type when @p main says so. */
static bool IsTownRoadOf(const Town *t, TileIndex tile, bool main)
{
	if (!IsNormalRoadTile(tile) || !HasTileRoadType(tile, RoadTramType::Road) || !IsRoadOwner(tile, RoadTramType::Road, OWNER_TOWN) || GetTownIndex(tile) != t->index) return false;
	return !main || GetRoadTypeRoad(tile) == GetTownMainRoadType();
}

/** Whether @p length tiles of road of @p t from @p start on along @p axis run straight that way. */
static bool TownRoadRuns(const Town *t, TileIndex start, Axis axis, uint length, bool main)
{
	const TileIndexDiff step = axis == Axis::X ? TileDiffXY(1, 0) : TileDiffXY(0, 1);
	for (uint i = 0; i < length; i++) {
		const TileIndex tile = start + step * static_cast<int>(i);
		if (!IsValidTile(tile) || !IsTownRoadOf(t, tile, main) || !RoadRunsThrough(tile, axis)) return false;
	}
	return true;
}

/** How a road place is ranked: by the climb from its end nearer the centre to the other, or by how far out it lies. */
enum class RoadRank : uint8_t {
	Climb,
	Outermost,
};

/**
 * Places @p length long beside a straight road of @p t, the road as the promenade's road row and two plot rows on either side.
 * @param t The town.
 * @param reach The town's reach.
 * @param length The tiles along.
 * @param main Whether the road must be a main road, which counts only past the town's core.
 * @param rank How they are ranked. A place that does not climb away from the centre is no slope place.
 * @return The places.
 */
static std::vector<PromenadeCandidate> RoadCandidates(const Town *t, const TownReach &reach, uint length, bool main, RoadRank rank)
{
	const uint core = TownCoreRadius(t->cache.num_houses);
	std::vector<PromenadeCandidate> candidates;
	for (const TileIndex start : reach.Box()) {
		if (!IsTownRoadOf(t, start, main) || !reach.Near(start)) continue;
		if (main && DistanceSquare(start, t->xy) < core * core) continue;
		for (const Axis axis : {Axis::X, Axis::Y}) {
			if (!TownRoadRuns(t, start, axis, length, main)) continue;
			const TileIndex end = TileAddXY(start, axis == Axis::X ? length - 1 : 0, axis == Axis::Y ? length - 1 : 0);
			const bool start_nearer = DistanceSquare(start, t->xy) <= DistanceSquare(end, t->xy);
			const int climb = start_nearer ? GetTileMaxZ(end) - GetTileMaxZ(start) : GetTileMaxZ(start) - GetTileMaxZ(end);
			if (rank == RoadRank::Climb && climb <= 0) continue;
			const std::array<DiagDirection, 2> fronts = axis == Axis::X ? std::array{DiagDirection::NW, DiagDirection::SE} : std::array{DiagDirection::NE, DiagDirection::SW};
			for (const DiagDirection front : fronts) {
				const std::optional<TileArea> area = PromenadeBox(start, front, length);
				if (!area.has_value() || !PromenadeFits(t, reach, *area, front, false)) continue;
				const int64_t distance = DistanceToCentre(t, *area);
				/* A climb of one height level outranks any distance on a map. */
				const int64_t key = rank == RoadRank::Climb ? -static_cast<int64_t>(climb) * (1 << 20) + distance : -distance;
				candidates.push_back({key, *area, front});
			}
		}
	}
	return candidates;
}

/**
 * Lays the road of @p zone's row where it lacks one, as the town lays its streets, for @p t. It pulls down an old house of the town in its way, and
 * clears a farm field only when @p fields says so, which only a fallback place does when laid. A tile that refuses it waits for the next month.
 */
static void LayPromenadeWalk(Town *t, const TownZone &zone, bool fields)
{
	if (!t->GetAllowBuildRoads()) return;
	const Axis along = PromenadeAxis(zone);
	const RoadBits bits = AxisToRoadBits(along);
	AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
	const PeepTownClearing clearing;
	for (const TileIndex tile : PromenadeWalk(zone)) {
		if (IsTileType(tile, TileType::House) && IsHouseCompleted(tile) && TownMayReplaceHouse(t, tile, zone.area)) ClearTownHouse(t, tile);
		if (RoadRunsThrough(tile, along) || !WalkTakesRoad(t, tile, along, fields)) continue;
		const RoadBits walk_bits = bits & ~ArmsAtPieceSides(tile, bits);
		if (walk_bits.Any()) BuildTownRoadPieces(t, tile, walk_bits, true);
	}
}

/**
 * The seafront of a shore promenade on @p area with its road on the @p front side: the land past its road row toward the sea, PROMENADE_SHORE_REACH
 * deep at most, as deep as the farthest tile before the sea along the row, and never over another zone or a house still building, which would count
 * as built there. Empty when the sea touches the row all along.
 */
static TileArea SeafrontOf(const TileArea &area, DiagDirection front)
{
	const TileArea walk = WalkRowOf(area, front);
	const TileIndexDiffC step = TileIndexDiffCByDiagDir(front);
	uint depth = 0;
	for (const TileIndex tile : walk) {
		for (uint s = 1; s <= PROMENADE_SHORE_REACH; s++) {
			const TileIndex beyond = TileAddWrap(tile, step.x * s, step.y * s);
			if (beyond == INVALID_TILE || IsShoreWater(beyond) || IsTileType(beyond, TileType::Void)) break;
			depth = std::max(depth, s);
		}
	}
	const TileIndex first = TileAddXY(walk.tile, step.x, step.y);
	for (; depth > 0; depth--) {
		const TileIndex last = TileAddXY(walk.tile, (walk.w - 1) + step.x * static_cast<int>(depth), (walk.h - 1) + step.y * static_cast<int>(depth));
		const TileArea seafront(first, last);
		bool clear = true;
		for (const TileIndex tile : seafront) clear &= TownZoneOn(tile) == nullptr && !(IsTileType(tile, TileType::House) && !IsHouseCompleted(tile));
		if (clear) return seafront;
	}
	return TileArea{};
}

/**
 * Lays the promenade of @p t, the resort's strip for its big hotels (DESIGN.md Resort hotel zone): along the shore nearest its centre when the sea
 * is in reach, else up its steepest street, else beside a main road at its outer end, else any street there. Each is tried from the longest strip
 * down. When none fits, the last fallback looks twice as far from the town's houses with a longer spur and over farm fields: along the shore at any
 * length, then the other shapes at the shortest. A road along the shore gets the land between it and the sea as its seafront. It reads only the
 * map, so every client lays the same one.
 * @return How it was laid, None when no place fits.
 */
PromenadeShape GivePromenade(Town *t)
{
	if (TownPromenade(t->index) != nullptr) return PromenadeShape::None;
	const uint longest = t->cache.population >= PROMENADE_LONG_RESIDENTS ? PROMENADE_LONG_LENGTH : PROMENADE_LENGTH;
	const auto try_lengths = [&](PromenadeShape shape, const TownReach &reach, uint from, auto &&find) -> PromenadeShape {
		for (uint length = from; length >= PROMENADE_SHORTEST; length--) {
			std::vector<PromenadeCandidate> candidates = find(reach, length);
			if (candidates.empty()) continue;
			const PromenadeCandidate &best = BestCandidate(candidates);
			const PromenadeRules &rules = reach.Rules();
			/* Picked on the map PromenadeFits read, before the zone or any road is laid. */
			const std::optional<SpurRoad> spur = RowMeetsRoad(best.area, best.front) ? std::nullopt : PickSpur(t, best.area, best.front, rules);
			AddTownZone({t->index, TownZoneKind::Promenade, best.area, best.front});
			const TownZone *zone = TownPromenade(t->index);
			if (zone == nullptr) return PromenadeShape::None;
			/* The road row and spur take their fields as one loss, so no tile of them cuts the rest off as it is laid. */
			TakeWorksFields(PromenadeRoad(best.area, best.front, spur));
			LayPromenadeWalk(t, *zone, rules.fields);
			if (spur.has_value()) LaySpur(t, *spur, best.front, rules.fields, true);
			const TileArea seafront = shape == PromenadeShape::Shore ? SeafrontOf(best.area, best.front) : TileArea{};
			if (seafront.w != 0) AddTownZone({t->index, TownZoneKind::Seafront, seafront, best.front});
			Debug(map, 1, "Promenade town {}: {}{} {}x{} at {}x{}", t->index, PromenadeShapeName(shape), rules.reach == PROMENADE_REACH ? "" : " far", best.area.w, best.area.h,
					TileX(best.area.tile), TileY(best.area.tile));
			return shape;
		}
		return PromenadeShape::None;
	};
	const auto shore = [&](const TownReach &reach, uint length) { return ShoreCandidates(t, reach, length, false); };
	const auto shore_behind = [&](const TownReach &reach, uint length) { return ShoreCandidates(t, reach, length, true); };
	const auto slope = [&](const TownReach &reach, uint length) { return RoadCandidates(t, reach, length, false, RoadRank::Climb); };
	const auto main_road = [&](const TownReach &reach, uint length) { return RoadCandidates(t, reach, length, true, RoadRank::Outermost); };
	const auto any_street = [&](const TownReach &reach, uint length) { return RoadCandidates(t, reach, length, false, RoadRank::Outermost); };
	/* The shapes in their order, from the length @p from down, along the shore only when @p along says so. */
	const auto try_shapes = [&](const TownReach &reach, uint from, bool along) -> PromenadeShape {
		PromenadeShape laid = PromenadeShape::None;
		if (reach.HasSea()) {
			if (along) laid = try_lengths(PromenadeShape::Shore, reach, from, shore);
			if (laid == PromenadeShape::None) laid = try_lengths(PromenadeShape::ShoreBehind, reach, from, shore_behind);
		} else {
			laid = try_lengths(PromenadeShape::Slope, reach, from, slope);
		}
		if (laid == PromenadeShape::None) laid = try_lengths(PromenadeShape::Main, reach, from, main_road);
		if (laid == PromenadeShape::None) laid = try_lengths(PromenadeShape::Main, reach, from, any_street);
		return laid;
	};
	const PromenadeShape laid = try_shapes(TownReach(t, PROMENADE_NEAR_RULES), longest, true);
	if (laid != PromenadeShape::None) return laid;
	const TownReach far(t, PROMENADE_FAR_RULES);
	if (far.HasSea()) {
		const PromenadeShape laid_far = try_lengths(PromenadeShape::Shore, far, longest, shore);
		if (laid_far != PromenadeShape::None) return laid_far;
	}
	return try_shapes(far, PROMENADE_SHORTEST, false);
}

/** Gives every resort with the residents its promenade, at generation. */
void GivePromenades()
{
	for (Town *t : Town::Iterate()) {
		if (t->character == TownCharacter::Resort && t->cache.population >= PROMENADE_RESIDENTS) GivePromenade(t);
	}
}

/** The hotel types a promenade of @p t builds on @p area: the big ones of 2 by 2 tiles when @p big, else the others, which fit @p area's size. */
static std::vector<HouseID> PromenadeHotelTypes(Town *t, const TileArea &area, bool big)
{
	const bool above_snowline = _settings_game.game_creation.landscape == LandscapeType::Arctic && IsTileMaxZAbove(area.tile, HighestSnowLine());
	std::vector<HouseID> types;
	for (const HouseSpec &hs : HouseSpec::Specs()) {
		if (!hs.building_flags.Any(BUILDING_HAS_1_TILE) || HouseBeds(&hs) == 0) continue;
		if (hs.building_flags.Test(BuildingFlag::Size2x2) != big) continue;
		const uint w = hs.building_flags.Any(BUILDING_2_TILES_X) ? 2 : 1;
		const uint h = hs.building_flags.Any(BUILDING_2_TILES_Y) ? 2 : 1;
		if (w != area.w || h != area.h) continue;
		if (!big && !hs.building_flags.Test(BuildingFlag::Size1x1) && t->cache.population < PEEP_HOTEL_MIN_TOWN_RESIDENTS) continue;
		/* The promenade is the resort's hotel quarter, so a hotel a set keeps to the centre stands there too. */
		if (IsHouseTypeAllowed(hs.Index(), above_snowline, HouseZone::TownCentre).Failed()) continue;
		if (IsAnotherHouseTypeAllowedInTown(t, hs.Index()).Failed() || CheckCanBuildHouse(hs.Index(), t).Failed()) continue;
		types.push_back(hs.Index());
	}
	return types;
}

/**
 * Whether a hotel of @p type can stand on @p area of the promenade @p zone of @p t, fronting its road.
 * @param t The town.
 * @param zone The promenade.
 * @param area The hotel's tiles.
 * @param type The hotel type.
 * @param replace Whether old houses of the town on @p area can be pulled down for it.
 * @return Whether it can.
 */
static bool PromenadeHotelFits(Town *t, const TownZone &zone, const TileArea &area, HouseID type, bool replace)
{
	const TileArea plots = PromenadePlots(zone);
	const TileArea walk = PromenadeWalk(zone);
	bool fronts = false;
	for (const TileIndex tile : area) {
		/* The sea a shore promenade holds stays sea, though a coast tile, bare or under trees, clears for a house. */
		if (IsTileType(tile, TileType::Water) || (IsTileType(tile, TileType::Trees) && GetTreeGround(tile) == TreeGround::Shore)) return false;
		if (!plots.Contains(tile) || TownZoneAt(tile) != TownZoneKind::Promenade || IsWalkPassageEnd(tile) || InStationRing(tile)) return false;
		const TileIndex beside = TileAddByDiagDir(tile, zone.front);
		if (walk.Contains(beside) && !RoadRunsThrough(beside, PromenadeAxis(zone))) return false;
		fronts |= walk.Contains(beside);
	}
	if (!fronts || !AreaLevel(area)) return false;
	bool houses = false;
	for (const TileIndex tile : area) {
		if (!replace || !IsTileType(tile, TileType::House)) continue;
		if (!TownMayReplaceHouse(t, tile, area)) return false;
		houses = true;
	}
	/* Empty land is the first pass's, so a town short of sites never starts one here. */
	if (replace && !houses) return false;
	/* Tested as the house will stand once cleared, so no house is pulled down for a hotel that cannot be built, and its fields go as one. */
	CanBuildHouseHereFlags flags{};
	if (HouseSpec::Get(type)->building_flags.Test(BuildingFlag::NotSloped)) flags.Set(CanBuildHouseHereFlag::NoSlope);
	if (replace) flags.Set(CanBuildHouseHereFlag::Replace);
	if (CanBuildHouseHere(area, t->index, GetTileMaxZ(area.tile), flags).Failed()) return false;
	return PlotKeepsNeighbourWaysIn(area, replace ? area : TileArea{});
}

/** Starts a hotel of a type from @p types that fits @p area of @p zone. It pulls down the old houses there when @p replace says so. */
static bool StartPromenadeHotel(Town *t, const TownZone &zone, const TileArea &area, std::span<const HouseID> types, bool replace, bool count_site)
{
	std::vector<HouseID> fits;
	for (const HouseID type : types) {
		if (PromenadeHotelFits(t, zone, area, type, replace)) fits.push_back(type);
	}
	if (fits.empty()) return false;
	const HouseID house = fits[RandomRange(static_cast<uint32_t>(fits.size()))];
	const uint8_t random_bits = Random();
	if (!HouseAllowsConstruction(house, area.tile, t, random_bits)) return false;
	bool cleared = false;
	const PeepTownClearing clearing;
	for (const TileIndex tile : area) {
		if (!IsTileType(tile, TileType::House)) continue;
		ClearTownHouse(t, tile);
		cleared = true;
	}
	const HouseSpec *hs = HouseSpec::Get(house);
	if (cleared) {
		CanBuildHouseHereFlags flags{};
		if (hs->building_flags.Test(BuildingFlag::NotSloped)) flags.Set(CanBuildHouseHereFlag::NoSlope);
		if (CanBuildHouseHere(area, t->index, GetTileMaxZ(area.tile), flags).Failed()) return false;
	}
	BuildTownHouse(t, area.tile, hs, house, random_bits, _generating_world, false);
	OnPeepHotelStarted(t->index, HouseBeds(hs));
	if (count_site && !cleared) OnPeepHouseStarted(t, area.tile);
	return true;
}

/**
 * Builds a hotel on the promenade @p zone of @p t: a big one on the 2 by 2 plot nearest the centre that takes it, on empty land before old houses,
 * else a smaller one on a tile no big one can use.
 * @param t The town.
 * @param zone The promenade.
 * @param build Where and how it can build.
 * @return Whether a hotel was started.
 */
bool BuildPromenadeHotel(Town *t, const TownZone &zone, const PromenadeBuild &build)
{
	std::vector<TileArea> squares = PlotSquares(PromenadePlots(zone), PromenadeAxis(zone));
	std::ranges::stable_sort(squares, {}, [t](const TileArea &square) { return DistanceSquare(MiddleOf(square), t->xy); });
	std::vector<TileArea> reserved;
	for (const bool replace : {false, true}) {
		/* Old houses go only once no empty plot takes a big hotel. */
		if (replace && !reserved.empty()) break;
		for (const TileArea &square : squares) {
			const std::vector<HouseID> types = PromenadeHotelTypes(t, square, true);
			if (!std::ranges::any_of(types, [&](HouseID type) { return PromenadeHotelFits(t, zone, square, type, replace); })) continue;
			reserved.push_back(square);
			if (build.at != INVALID_TILE && !square.Contains(build.at)) continue;
			if (replace ? !build.replace : !build.on_empty) continue;
			if (StartPromenadeHotel(t, zone, square, types, replace, build.count_site)) return true;
		}
	}
	/* A small hotel takes no tile a big one could use. */
	if (!reserved.empty() || !build.on_empty) return false;
	std::vector<TileIndex> tiles;
	for (const TileIndex tile : PromenadePlots(zone)) {
		if (build.at == INVALID_TILE || tile == build.at) tiles.push_back(tile);
	}
	std::ranges::stable_sort(tiles, {}, [t](TileIndex tile) { return DistanceSquare(tile, t->xy); });
	for (const TileIndex tile : tiles) {
		for (const auto &[w, h] : {std::pair{1u, 1u}, std::pair{2u, 1u}, std::pair{1u, 2u}}) {
			if (TileX(tile) + w > Map::MaxX() || TileY(tile) + h > Map::MaxY()) continue;
			const TileArea area(tile, w, h);
			if (StartPromenadeHotel(t, zone, area, PromenadeHotelTypes(t, area, false), false, build.count_site)) return true;
		}
	}
	return false;
}

/** Whether the promenade of @p t tries for a hotel now, once the resort has the residents, with the chance the guesthouse rule gives as the town turns trips away for full beds. */
static bool RollPromenadeHotel(const Town *t)
{
	if (t->cache.population < PROMENADE_RESIDENTS) return false;
	const uint share = PeepHotelShare(t->index);
	return share != 0 && RandomRange(PEEP_HOTEL_SHARE_ONE) < share;
}

/** Growth reached @p tile of the promenade @p zone of @p t, which builds a hotel there when RollPromenadeHotel says so. */
bool GrowPromenadeHotel(Town *t, const TownZone &zone, TileIndex tile, bool count_site)
{
	if (!RollPromenadeHotel(t)) return false;
	return BuildPromenadeHotel(t, zone, {tile, true, false, count_site});
}

/**
 * Tends the promenade of resort @p t once a month: lays it once the town has the residents, lays its road
 * where missing, and builds a hotel with the chance the guesthouse rule gives. It pulls down old houses for a big one when no empty plot is left.
 */
void TendPromenade(Town *t)
{
	if (t->character != TownCharacter::Resort) return;
	if (TownPromenade(t->index) == nullptr && (t->cache.population < PROMENADE_RESIDENTS || GivePromenade(t) == PromenadeShape::None)) return;
	const TownZone zone = *TownPromenade(t->index);
	LayPromenadeWalk(t, zone, false);
	if (!RollPromenadeHotel(t)) return;
	BuildPromenadeHotel(t, zone, {INVALID_TILE, PeepTownMayGrow(t), PeepTownMayRenew(t), true});
}
