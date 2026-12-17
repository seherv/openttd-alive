/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_zone.cpp Town zones: green strips, and the city quarters a town lays as its residents cross steps (DESIGN.md Quarter tiles and backyards). */

#include "../stdafx.h"
#include "peep_council_gui.h"
#include "peep_district.h"
#include "peep_town.h"
#include "peep.h"
#include "peep_walk.h"
#include "../command_func.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../core/backup_type.hpp"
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
#include "../viewport_func.h"
#include "../worldgen/town_skeleton.h"

#include <algorithm>
#include <array>
#include <functional>
#include <optional>
#include <ranges>

#include "../safeguards.h"

/** The zones, saved in the GRNS chunk, since a joining client must keep the same ones. */
std::vector<TownZone> _town_zones;
/** Per tile, one past the index in _town_zones of the zone that covers it, else 0. Growth asks millions of times while a map fills. */
static std::vector<uint16_t> _town_zone_tiles;
/** A bit per tile inside an old centre, kept apart from the zone tiles so the quarter zones laid over it keep theirs. A truck's tile entry reads it. */
static std::vector<uint64_t> _old_centre_bits;
/** The index in _town_zones of each old centre, so a bus's tile entry scans the centres alone. */
static std::vector<uint16_t> _old_centres;

static void StoreTownZone(const TownZone &zone)
{
	/* The per-tile cache holds index + 1 in 16 bits. */
	if (_town_zones.size() + 1 >= UINT16_MAX) return;
	if (_town_zone_tiles.size() != Map::Size()) _town_zone_tiles.assign(Map::Size(), 0);
	_town_zones.push_back(zone);
	if (zone.kind == TownZoneKind::OldCentre) {
		if (_old_centre_bits.size() != Map::Size() / 64) _old_centre_bits.assign(Map::Size() / 64, 0);
		for (const TileIndex tile : zone.area) _old_centre_bits[tile.base() / 64] |= uint64_t{1} << (tile.base() % 64);
		_old_centres.push_back(static_cast<uint16_t>(_town_zones.size() - 1));
		return;
	}
	const uint16_t index = static_cast<uint16_t>(_town_zones.size());
	for (const TileIndex tile : zone.area) _town_zone_tiles[tile.base()] = index;
}

/**
 * Redraws an old centre's tiles and the ring around them. The edge tiles of an old centre beside it draw asphalt on
 * their arms leaving it, which depends on this one.
 */
static void MarkOldCentreDirty(const TileArea &area)
{
	TileArea area_ring = area;
	area_ring.Expand(1);
	for (const TileIndex tile : area_ring) MarkTileDirtyByTile(tile);
}

/** Add @p zone, which a town lays or a save holds. A later zone wins the tiles it shares with an earlier one. */
void AddTownZone(const TownZone &zone)
{
	StoreTownZone(zone);
	if (zone.kind != TownZoneKind::OldCentre) return;
	RefreshCouncilCentreOutline();
	MarkOldCentreDirty(zone.area);
}

/** Forget every zone, for a new game or a load. */
void ClearTownZones()
{
	_town_zones.clear();
	_town_zone_tiles.clear();
	_old_centre_bits.clear();
	_old_centres.clear();
}

/** Drop the zones of @p town, which is gone, so a town that takes its index starts with none. */
void ForgetTownZones(TownID town)
{
	std::vector<TownZone> kept = std::move(_town_zones);
	for (const TownZone &zone : kept) {
		if (zone.town == town && zone.kind == TownZoneKind::OldCentre) MarkOldCentreDirty(zone.area);
	}
	std::erase_if(kept, [town](const TownZone &zone) { return zone.town == town; });
	ClearTownZones();
	/* Stored without a refresh each, since a half rebuilt list would mark every outline dirty once per old centre. */
	for (const TownZone &zone : kept) StoreTownZone(zone);
	RefreshCouncilCentreOutline();
}

/** One past the index of the zone on @p tile, else 0. */
static uint16_t ZoneIndexAt(TileIndex tile)
{
	return tile.base() < _town_zone_tiles.size() ? _town_zone_tiles[tile.base()] : 0;
}

/** The kind of the zone on @p tile, None outside every zone. */
TownZoneKind TownZoneAt(TileIndex tile)
{
	const uint16_t index = ZoneIndexAt(tile);
	return index == 0 ? TownZoneKind::None : _town_zones[index - 1].kind;
}

/** Whether @p tile lies in a town's old centre. */
bool InOldCentre(TileIndex tile)
{
	const size_t word = tile.base() / 64;
	return word < _old_centre_bits.size() && (_old_centre_bits[word] >> (tile.base() % 64) & 1) != 0;
}

/** The old centre @p tile lies in, else nullptr. */
const TownZone *OldCentreOn(TileIndex tile)
{
	if (!InOldCentre(tile)) return nullptr;
	for (const uint16_t index : _old_centres) {
		if (_town_zones[index].area.Contains(tile)) return &_town_zones[index];
	}
	return nullptr;
}

/** Whether any tile of the house whose north tile is @p north lies in an old centre, where a company pays more to clear it. */
bool HouseInOldCentre(TileIndex north)
{
	const BuildingFlags size = HouseSpec::Get(GetHouseType(north))->building_flags;
	const TileArea house(north, size.Any(BUILDING_2_TILES_X) ? 2 : 1, size.Any(BUILDING_2_TILES_Y) ? 2 : 1);
	for (const TileIndex tile : house) {
		if (InOldCentre(tile)) return true;
	}
	return false;
}

/** What @p company pays to remove the house at @p north, whose usual cost is @p removal. The town, the editor and world generation pay it as is (DESIGN.md Built beyond the first wishes). */
Money CompanyHouseRemovalCost(CompanyID company, TileIndex north, Money removal)
{
	if (!Company::IsValidID(company) || !HouseInOldCentre(north)) return removal;
	return removal * OLD_CENTRE_CLEAR_FACTOR;
}

/** The old centre of @p town, else nullptr. */
const TownZone *TownOldCentre(TownID town)
{
	for (const uint16_t index : _old_centres) {
		if (_town_zones[index].town == town) return &_town_zones[index];
	}
	return nullptr;
}

/** Residents a town needs for an old centre, and for the larger 9 by 9 square (DESIGN.md Trucks off the old centre). */
static constexpr uint32_t OLD_CENTRE_RESIDENTS = 1000;
static constexpr uint32_t OLD_CENTRE_WIDE_RESIDENTS = 5000;

/** The square an old centre of @p t covers, the wide one from @p wide on. */
static TileArea OldCentreSquare(const Town *t, bool wide)
{
	return TileArea(t->xy, 1, 1).Expand(wide ? 4 : 3);
}

/** The old centre of @p t, or the square it gets at its present size, which zones laid before it keep clear of. */
TileArea OldCentreToCome(const Town *t)
{
	const TownZone *centre = TownOldCentre(t->index);
	if (centre != nullptr) return centre->area;
	/* A town reaches the wide size thousands of residents after its centre is laid, so the narrow square is the one to keep clear. */
	return OldCentreSquare(t, t->cache.population >= OLD_CENTRE_WIDE_RESIDENTS);
}

/** Gives @p t its old centre once it has the residents, a square round its centre that is never moved or resized. */
void GiveOldCentre(const Town *t)
{
	if (t->cache.population < OLD_CENTRE_RESIDENTS || TownOldCentre(t->index) != nullptr) return;
	const TileArea area = OldCentreSquare(t, t->cache.population >= OLD_CENTRE_WIDE_RESIDENTS);
	AddTownZone({t->index, TownZoneKind::OldCentre, area});
}

/** Gives every town with the residents its old centre, at generation. */
void GiveOldCentres()
{
	for (const Town *t : Town::Iterate()) GiveOldCentre(t);
}

/** The zone on @p tile, else nullptr. */
const TownZone *TownZoneOn(TileIndex tile)
{
	const uint16_t index = ZoneIndexAt(tile);
	return index == 0 ? nullptr : &_town_zones[index - 1];
}

/** Whether no road of a town can cross a zone of @p kind. Streets cross warehouses and rows as they cross a town. */
static bool ZoneKeepsRoadsOut(TownZoneKind kind)
{
	return kind == TownZoneKind::Green || kind == TownZoneKind::Seafront || kind == TownZoneKind::Allotment || kind == TownZoneKind::Pitch || kind == TownZoneKind::Works;
}

/** Whether @p tile lies in a station ring, a green strip or a promenade's seafront, where towns build no new house or road. */
bool InTownKeepOut(TileIndex tile)
{
	const TownZoneKind kind = TownZoneAt(tile);
	return kind == TownZoneKind::Green || kind == TownZoneKind::Seafront || InStationRing(tile);
}

/**
 * Whether @p tile lies where a town lays no road: a station ring, a green strip, a zone of allotments, a pitch or the works, or a promenade's hotel
 * plots. While generating, also a hall plot with no hall yet, since growth builds the halls there and its streets would cut through the district first.
 */
bool InTownRoadKeepOut(TileIndex tile)
{
	const TownZoneKind kind = TownZoneAt(tile);
	if (kind == TownZoneKind::Warehouse && _generating_world && !IsTileType(tile, TileType::House)) return true;
	if (kind == TownZoneKind::Promenade && PromenadePlots(*TownZoneOn(tile)).Contains(tile)) return true;
	return ZoneKeepsRoadsOut(kind) || InStationRing(tile);
}

/** Whether the straight span from @p from to @p to, ends included, touches a station ring, a zone no town road crosses, or while generating an empty hall plot. */
bool CrossesTownKeepOut(TileIndex from, TileIndex to)
{
	if (CrossesStationRing(from, to)) return true;
	const TileArea span(from, to);
	if (_generating_world) {
		for (const TileIndex tile : span) {
			if (InTownRoadKeepOut(tile)) return true;
		}
	}
	return std::ranges::any_of(_town_zones, [&span](const TownZone &zone) {
		if (zone.kind == TownZoneKind::Promenade) return PromenadePlots(zone).Intersects(span);
		return ZoneKeepsRoadsOut(zone.kind) && zone.area.Intersects(span);
	});
}

/** The word a console line uses for @p kind. */
std::string_view TownZoneKindName(TownZoneKind kind)
{
	switch (kind) {
		case TownZoneKind::Green: return "green";
		case TownZoneKind::Allotment: return "allotment";
		case TownZoneKind::Warehouse: return "warehouse";
		case TownZoneKind::Pitch: return "pitch";
		case TownZoneKind::Works: return "works";
		case TownZoneKind::Rows: return "rows";
		case TownZoneKind::OldCentre: return "oldcentre";
		case TownZoneKind::Promenade: return "promenade";
		case TownZoneKind::Seafront: return "seafront";
		default: return "none";
	}
}

/** The quarter houses that stand in a zone of @p kind. */
static PeepQuarter ZoneQuarter(TownZoneKind kind)
{
	switch (kind) {
		case TownZoneKind::Allotment: return PeepQuarter::Allotment;
		case TownZoneKind::Warehouse: return PeepQuarter::Warehouse;
		case TownZoneKind::Pitch: return PeepQuarter::Pitch;
		case TownZoneKind::Works: return PeepQuarter::Works;
		case TownZoneKind::Rows: return PeepQuarter::Row;
		default: return PeepQuarter::None;
	}
}

/** Whether a house of @p quarter can stand in a zone of @p kind. A rows zone also takes the backyards behind its rows. */
static bool ZoneTakesQuarter(TownZoneKind kind, PeepQuarter quarter)
{
	if (kind == TownZoneKind::Rows && quarter == PeepQuarter::Backyard) return true;
	return quarter != PeepQuarter::None && ZoneQuarter(kind) == quarter;
}

/** The tiles a house of @p hs takes over @p tile in @p zone, on the grid of the zone's corner so one hall never strands a single tile. */
static TileArea ZoneHouseArea(const TownZone &zone, TileIndex tile, const HouseSpec *hs)
{
	const uint w = hs->building_flags.Any(BUILDING_2_TILES_X) ? 2 : 1;
	const uint h = hs->building_flags.Any(BUILDING_2_TILES_Y) ? 2 : 1;
	const uint zx = TileX(zone.area.tile);
	const uint zy = TileY(zone.area.tile);
	const uint x = zx + (TileX(tile) - zx) / w * w;
	const uint y = zy + (TileY(tile) - zy) / h * h;
	return TileArea(TileXY(x, y), w, h);
}

/** Whether every tile of @p area lies in the zone one before @p index. */
static bool AreaInZone(const TileArea &area, uint16_t index)
{
	for (const TileIndex tile : area) {
		if (ZoneIndexAt(tile) != index) return false;
	}
	return true;
}

/** Whether no tile of @p area ends a footpath or lies in a station ring, which houses keep clear. */
static bool AreaKeepsWaysClear(const TileArea &area)
{
	for (const TileIndex tile : area) {
		if (IsWalkPassageEnd(tile) || InStationRing(tile)) return false;
	}
	return true;
}

/** Whether every tile of @p area tops out at one height, so a house there stands on its foundations. */
bool AreaLevel(const TileArea &area)
{
	const int z = GetTileMaxZ(area.tile);
	for (const TileIndex tile : area) {
		if (GetTileMaxZ(tile) != z) return false;
	}
	return true;
}

/** Whether houses of @p quarter face a street, so each needs road along its front. */
static bool QuarterFaces(PeepQuarter quarter)
{
	return quarter == PeepQuarter::Row || quarter == PeepQuarter::Warehouse || quarter == PeepQuarter::Works;
}

/** The order a plot fronting streets on several sides picks its house's front in: south-east and south-west first, the fronts the view shows. */
static constexpr std::array<DiagDirection, 4> FRONT_ORDER = {DiagDirection::SE, DiagDirection::SW, DiagDirection::NE, DiagDirection::NW};

/** Where @p front stands in FRONT_ORDER. */
static size_t FrontRank(DiagDirection front)
{
	return std::ranges::find(FRONT_ORDER, front) - FRONT_ORDER.begin();
}

/** Tiles of @p area's @p front edge with a road beside them. */
static uint RoadsAlongEdge(const TileArea &area, DiagDirection front)
{
	const TileIndexDiffC step = TileIndexDiffCByDiagDir(front);
	uint roads = 0;
	for (const TileIndex tile : area) {
		const TileIndex beside = TileAddWrap(tile, step.x, step.y);
		if (beside == INVALID_TILE || area.Contains(beside)) continue;
		if (!IsNormalRoadTile(beside) || GetRoadBits(beside, RoadTramType::Road) == ROAD_NONE) continue;
		/* A lone diagonal fills only its half, so it lies beside the area only where it meets the edge toward it. */
		const bool far_half = GetRoadGridBits(beside) == ROAD_NONE && !GetRoadBits(beside, RoadTramType::Road).Any(DiagDirToRoadBits(ReverseDiagDir(front)));
		if (!far_half) roads++;
	}
	return roads;
}

/** Whether a road lies beside every tile of @p area on its @p front edge, the side halls load on and rows and the works open to. */
static bool AreaFrontsRoad(const TileArea &area, DiagDirection front)
{
	const uint edge = DiagDirToAxis(front) == Axis::X ? area.h : area.w;
	return RoadsAlongEdge(area, front) == edge;
}

/** The side the houses of @p zone front. Fixed when the zone is laid, so a road built later along its back never turns it. None while no type of its kind faces that way. */
static std::optional<DiagDirection> ZoneFront(const TownZone &zone)
{
	if (!IsValidDiagDirection(zone.front) || !IsPeepQuarterFrontLoaded(ZoneQuarter(zone.kind), zone.front)) return std::nullopt;
	return zone.front;
}

/**
 * The quarter a house on @p tile of @p zone is. In a rows zone, a plot fronting the street on the zone's @p front side takes a row. A plot behind the
 * rows takes a backyard, even one beside an older road at the zone's end, so the terrace holds to its end. So does one whose row would take a back
 * house's last way in, by the back house rule.
 */
static PeepQuarter ZoneTileQuarter(const TownZone &zone, std::optional<DiagDirection> front, TileIndex tile, const TileArea &cleared)
{
	if (zone.kind != TownZoneKind::Rows) return ZoneQuarter(zone.kind);
	const TileArea plot(tile, 1, 1);
	const bool fronts = front.has_value() && AreaFrontsRoad(plot, *front);
	return fronts && PlotKeepsNeighbourWaysIn(plot, cleared) ? PeepQuarter::Row : PeepQuarter::Backyard;
}

/**
 * Builds the zone's kind of quarter house on @p tile of a zone of @p t, on the zone's grid.
 * @param t The town that owns the zone.
 * @param tile A tile of the zone.
 * @param cleared The tiles of the house a renewal just cleared, else empty.
 * @param count_site Whether the house counts as a building site of the town's growth. A backyard never does.
 * @param modes The parts of the town being grown. A hall stays off the streets the layout lays. Empty when a zone is laid.
 * @return Whether a house was started. The house stands finished while generating, since a quarter from long ago is not half built.
 */
bool BuildZoneHouse(Town *t, TileIndex tile, const TileArea &cleared, bool count_site, TownExpandModes modes)
{
	const uint16_t index = ZoneIndexAt(tile);
	if (index == 0) return false;
	const TownZone zone = _town_zones[index - 1];
	if (zone.town != t->index) return false;
	if (zone.kind == TownZoneKind::Promenade) return GrowPromenadeHotel(t, zone, tile, count_site);
	if (ZoneQuarter(zone.kind) == PeepQuarter::None) return false;
	const std::optional<DiagDirection> zone_front = ZoneFront(zone);
	const PeepQuarter quarter = ZoneTileQuarter(zone, zone_front, tile, cleared);

	const bool above_snowline = _settings_game.game_creation.landscape == LandscapeType::Arctic && IsTileMaxZAbove(tile, HighestSnowLine());
	const HouseZone house_zone = GetTownRadiusGroup(t, tile);
	static std::vector<std::pair<HouseID, TileArea>> fits;
	fits.clear();
	for (const HouseSpec &hs : HouseSpec::Specs()) {
		if (PeepHouseQuarter(hs.Index()) != quarter || !hs.building_flags.Any(BUILDING_HAS_1_TILE)) continue;
		/* A row's front and a backyard's way in are checked on its one tile. */
		if ((quarter == PeepQuarter::Row || quarter == PeepQuarter::Backyard) && !hs.building_flags.Test(BuildingFlag::Size1x1)) continue;
		if (IsHouseTypeAllowed(hs.Index(), above_snowline, house_zone).Failed() || IsAnotherHouseTypeAllowedInTown(t, hs.Index()).Failed()) continue;
		if (CheckCanBuildHouse(hs.Index(), t).Failed()) continue;
		const TileArea area = ZoneHouseArea(zone, tile, &hs);
		if (!AreaInZone(area, index) || !AreaKeepsWaysClear(area)) continue;
		if (QuarterFaces(quarter) && !AreaFrontsRoad(area, PeepHouseFront(hs.Index()))) continue;
		/* A grid's lines miss the zone's own street, so they would leave every other hall plot empty. While generating, no street may cross a hall plot. */
		const bool grid = t->layout == TownLayout::Grid2x2 || t->layout == TownLayout::Grid3x3;
		if (quarter == PeepQuarter::Warehouse && !grid && !_generating_world && !TownLayoutKeepsStreets(t, area, modes)) continue;
		CanBuildHouseHereFlags flags{};
		if (hs.building_flags.Test(BuildingFlag::NotSloped)) flags.Set(CanBuildHouseHereFlag::NoSlope);
		if (CanBuildHouseHere(area, t->index, GetTileMaxZ(area.tile), flags).Failed()) continue;
		fits.emplace_back(hs.Index(), area);
	}
	/* ZoneTileQuarter checked a row already, and walkers cross a backyard as open land. */
	const bool asked = quarter == PeepQuarter::Row || quarter == PeepQuarter::Backyard;
	if (!asked) {
		/* Types of one size share a plot, so each plot is asked once. */
		static std::vector<std::pair<TileArea, bool>> plots_kept;
		plots_kept.clear();
		std::erase_if(fits, [&](const auto &fit) {
			auto plot = std::ranges::find(plots_kept, fit.second, &std::pair<TileArea, bool>::first);
			if (plot == plots_kept.end()) plot = plots_kept.insert(plot, {fit.second, PlotKeepsNeighbourWaysIn(fit.second, cleared)});
			return !plot->second;
		});
	}
	/* Draw only once a quarter house can stand here, so a game without the mod's sets keeps its random stream. */
	if (fits.empty()) return false;
	const uint8_t random_bits = Random();
	std::erase_if(fits, [&](const auto &fit) { return !HouseAllowsConstruction(fit.first, fit.second.tile, t, random_bits); });
	if (fits.empty()) return false;
	if (QuarterFaces(quarter)) {
		/* The zone's own side first, then the others in FRONT_ORDER. Cut only after the NewGRF check, so a front no type may build on yields. */
		const auto rank = [&zone_front](const auto &fit) {
			const DiagDirection front = PeepHouseFront(fit.first);
			return front == zone_front ? 0 : 1 + FrontRank(front);
		};
		const size_t best = std::ranges::min(fits | std::views::transform(rank));
		std::erase_if(fits, [&](const auto &fit) { return rank(fit) != best; });
	}

	const auto &[house, area] = fits[RandomRange(static_cast<uint32_t>(fits.size()))];
	BuildTownHouse(t, area.tile, HouseSpec::Get(house), house, random_bits, _generating_world, false);
	if (count_site && quarter != PeepQuarter::Backyard) OnPeepHouseStarted(t, area.tile);
	return true;
}

/**
 * Counts the tiles of zone @p index that hold a house of its kind, and those that hold another house, which growth must never build. A green strip
 * takes no house. The rows zone takes rows and backyards, a promenade hotels, a seafront nothing. A tile a later zone took counts for that one.
 */
TownZoneTiles CountTownZoneTiles(size_t index)
{
	const TownZone &zone = _town_zones[index];
	TownZoneTiles count{};
	for (const TileIndex tile : zone.area) {
		if (ZoneIndexAt(tile) != index + 1 || !IsTileType(tile, TileType::House)) continue;
		if (zone.kind == TownZoneKind::Promenade || zone.kind == TownZoneKind::Seafront) {
			/* A promenade and its seafront are laid over the houses there, which stand until a hotel takes their plot or for good. */
			if (zone.kind == TownZoneKind::Promenade && IsPromenadeHotelTile(tile)) {
				count.built++;
			} else if (!IsHouseCompleted(tile)) {
				count.off++;
			}
			continue;
		}
		if (ZoneTakesQuarter(zone.kind, PeepHouseQuarter(GetHouseType(tile)))) {
			count.built++;
		} else {
			count.off++;
		}
	}
	return count;
}

/** Zone tiles over the map that hold a house of another kind than their zone's. */
uint CountTownZoneTilesOff()
{
	uint off = 0;
	for (size_t i = 0; i < _town_zones.size(); i++) off += CountTownZoneTiles(i).off;
	return off;
}

/** What a step lays. */
enum class ZoneStepKind : uint8_t {
	SmallAllotments, ///< 2 to 4 plots.
	Yard,            ///< A warehouse yard of 2 or 3 halls.
	Allotments,      ///< 4 to 6 plots.
	Pitch,
	District,        ///< A warehouse district of 4 to 8 halls, facing the biggest neighbour.
	Works,           ///< The works quarter, laid only while generating.
};

/** A step a town crosses, as its residents reach a number. */
struct ZoneStep {
	uint32_t residents;
	ZoneStepKind kind;
};

/** Residents from which a step's zones name a district, and from which its district level counts them in 10,000s. */
static constexpr uint32_t ZONE_DISTRICT_RESIDENTS = 3000;
static constexpr uint32_t ZONE_LEVEL_RESIDENTS = 10000;

/** Steps a town counts in Town::zone_steps, one bit each. */
static constexpr uint ZONE_STEP_COUNT = 64;
/** The steps each 10,000 residents adds past 10,000, in turn. */
static constexpr std::array<ZoneStepKind, 3> ZONE_STEP_CYCLE = {ZoneStepKind::Allotments, ZoneStepKind::Pitch, ZoneStepKind::District};

/** The step at @p i, in the order of the residents they need. */
static ZoneStep ZoneStepAt(uint i)
{
	switch (i) {
		case 0: return {300, ZoneStepKind::SmallAllotments};
		case 1: return {ZONE_DISTRICT_RESIDENTS, ZoneStepKind::Yard};
		case 2: return {ZONE_DISTRICT_RESIDENTS, ZoneStepKind::Allotments};
		case 3: return {ZONE_DISTRICT_RESIDENTS, ZoneStepKind::Pitch};
		case 4: return {ZONE_LEVEL_RESIDENTS, ZoneStepKind::District};
		case 5: return {ZONE_LEVEL_RESIDENTS, ZoneStepKind::Works};
		default: return {ZONE_LEVEL_RESIDENTS * (i - 4), ZONE_STEP_CYCLE[(i - 6) % ZONE_STEP_CYCLE.size()]};
	}
}

/** Tiles past the edge of a town's thinning plots that its roads are listed to, since the edge moves out as it grows. */
static constexpr uint ZONE_REACH_PAST_EDGE = 12;
/** Tiles from the town's houses within which a zone must lie, so it joins the built town and growth reaches it. */
static constexpr uint ZONE_EDGE_GAP = 3;
/** House tiles of the town a zone's first tile needs within ZONE_EDGE_GAP, so a lone house out in the fields draws none. */
static constexpr uint ZONE_EDGE_HOUSES = 4;
/** Tiles from a house of the town outside zones within which every tile of a site must lie, so a street the site lays never runs out into the fields. */
static constexpr uint ZONE_OUT_REACH = 6;
/** Tiles of distance a site counts against it for each zone of the town already near it, so the town spreads its zones. */
static constexpr uint ZONE_CROWD_TILES = 6;
/** Tiles between box centres within which another zone of the town crowds a site. */
static constexpr uint ZONE_CROWD_REACH = 10;

/** Road tiles a straight run is counted up to, past the longest box a step lays. */
static constexpr uint ZONE_RUN_CAP = 32;

/** A road tile a zone can stand beside, and how many road tiles run on straight from it each way. */
struct ZoneRoad {
	TileIndex tile;
	std::array<uint8_t, 2> run; ///< By Axis, from this tile toward the higher coordinate.
};

/** The roads a town's zones can stand beside: its main roads past the dense core, tried first, and its other streets. */
struct ZoneRoads {
	std::vector<ZoneRoad> main;
	std::vector<ZoneRoad> streets;
};

/** Whether @p tile is a road @p t owns: a main road of type @p main_type when @p main says so, else any of its streets. */
static bool IsZoneRoad(const Town *t, TileIndex tile, bool main, RoadType main_type)
{
	if (!IsNormalRoadTile(tile) || !IsRoadOwner(tile, RoadTramType::Road, OWNER_TOWN) || GetTownIndex(tile) != t->index) return false;
	return !main || GetRoadTypeRoad(tile) == main_type;
}

/** Road tiles of @p t from @p road on along @p axis that run straight that way, up to ZONE_RUN_CAP. */
static uint8_t ZoneRoadRun(const Town *t, TileIndex road, Axis axis, bool main, RoadType main_type)
{
	const RoadBits bits = AxisToRoadBits(axis);
	const uint x = TileX(road);
	const uint y = TileY(road);
	uint8_t run = 0;
	while (run < ZONE_RUN_CAP) {
		const uint tx = x + (axis == Axis::X ? run : 0);
		const uint ty = y + (axis == Axis::Y ? run : 0);
		if (tx > Map::MaxX() || ty > Map::MaxY()) break;
		const TileIndex tile = TileXY(tx, ty);
		if (!IsZoneRoad(t, tile, main, main_type) || (GetRoadGridBits(tile) & bits) != bits) break;
		run++;
	}
	return run;
}

/** The roads of @p t out to just past its edge that its zones can stand beside. */
static ZoneRoads ListZoneRoads(const Town *t)
{
	const uint core = TownCoreRadius(t->cache.num_houses);
	const uint reach = TownThinRadius(t->cache.num_houses) * 3 / 2 + ZONE_REACH_PAST_EDGE;
	const uint x = TileX(t->xy);
	const uint y = TileY(t->xy);
	const uint left = x - std::min(x, reach);
	const uint top = y - std::min(y, reach);
	const uint right = std::min(x + reach, Map::MaxX());
	const uint bottom = std::min(y + reach, Map::MaxY());

	const RoadType main_type = GetTownMainRoadType();
	const auto road_at = [&](TileIndex tile, bool main) {
		return ZoneRoad{tile, {ZoneRoadRun(t, tile, Axis::X, main, main_type), ZoneRoadRun(t, tile, Axis::Y, main, main_type)}};
	};
	ZoneRoads found;
	for (uint ty = top; ty <= bottom; ty++) {
		for (uint tx = left; tx <= right; tx++) {
			const TileIndex tile = TileXY(tx, ty);
			if (!IsTileType(tile, TileType::Road)) continue;
			const uint distance_sq = DistanceSquare(tile, t->xy);
			if (distance_sq > reach * reach) continue;
			if (IsZoneRoad(t, tile, true, main_type)) {
				if (distance_sq >= core * core) found.main.push_back(road_at(tile, true));
			} else if (IsZoneRoad(t, tile, false, main_type)) {
				found.streets.push_back(road_at(tile, false));
			}
		}
	}
	return found;
}

/** One box of a site, its kind, the size of the houses that fill it, whose tiles must stand level, and the side they front. */
struct ZoneBox {
	TileArea area;
	TownZoneKind kind;
	uint hs_w;
	uint hs_h;
	DiagDirection front = DiagDirection::Invalid;
};

/** A street a site lays: @p length tiles on from the road tile @p from toward @p dir. */
struct ZoneStreet {
	TileIndex from;
	DiagDirection dir;
	uint length;
};

/** The boxes of one place a step's zones can go, and the street it lays for them to face, if any. */
struct ZoneSite {
	std::vector<ZoneBox> boxes;
	std::optional<ZoneStreet> street;
};

/** The box @p along road tiles long from @p road and @p depth deep on @p side of a road along @p axis, if it lies on the map past its edge tiles. */
static std::optional<TileArea> BoxBeside(TileIndex road, Axis axis, int side, uint along, uint depth)
{
	int x = TileX(road);
	int y = TileY(road);
	int w = along;
	int h = depth;
	if (axis == Axis::X) {
		y = side < 0 ? y - static_cast<int>(depth) : y + 1;
	} else {
		std::swap(w, h);
		x = side < 0 ? x - static_cast<int>(depth) : x + 1;
	}
	if (x < 1 || y < 1 || x + w > static_cast<int>(Map::MaxX()) || y + h > static_cast<int>(Map::MaxY())) return std::nullopt;
	return TileArea(TileXY(x, y), w, h);
}

/** Whether @p along road tiles from @p road along @p axis run straight that way, so the box beside them faces one street. */
static bool RoadRunsAlong(const ZoneRoad &road, Axis axis, uint along)
{
	return road.run[to_underlying(axis)] >= along;
}

/**
 * Whether a zone can take @p box: open land with no zone on it or beside it, no station ring or footpath end, no steep slope, and every house on the
 * box's grid level enough to stand. Laying it must take no back house's last way in.
 */
static bool BoxFits(const ZoneBox &box)
{
	const TileArea &area = box.area;
	for (const TileIndex tile : area) {
		if (!IsOpenTownLand(tile) || IsSteepSlope(GetTileSlope(tile)) || InStationRing(tile) || IsWalkPassageEnd(tile)) return false;
	}
	const uint x0 = TileX(area.tile) - 1;
	const uint y0 = TileY(area.tile) - 1;
	for (uint y = y0; y <= y0 + area.h + 1; y++) {
		for (uint x = x0; x <= x0 + area.w + 1; x++) {
			if (ZoneIndexAt(TileXY(x, y)) != 0) return false;
		}
	}
	for (uint y = 0; y < area.h; y += box.hs_h) {
		for (uint x = 0; x < area.w; x += box.hs_w) {
			if (!AreaLevel(TileArea(TileAddXY(area.tile, x, y), box.hs_w, box.hs_h))) return false;
		}
	}
	return PlotKeepsNeighbourWaysIn(area, TileArea{});
}

/** Whether @p enough house tiles of @p t stand within @p reach tiles of @p tile, counting only those outside every zone when @p outside_zones. */
static bool NearTownHouses(const Town *t, TileIndex tile, uint reach, uint enough, bool outside_zones)
{
	const uint left = TileX(tile) - std::min(TileX(tile), reach);
	const uint top = TileY(tile) - std::min(TileY(tile), reach);
	const uint right = std::min(TileX(tile) + reach, Map::MaxX());
	const uint bottom = std::min(TileY(tile) + reach, Map::MaxY());
	uint houses = 0;
	for (uint y = top; y <= bottom; y++) {
		for (uint x = left; x <= right; x++) {
			const TileIndex around = TileXY(x, y);
			if (!IsTileType(around, TileType::House) || GetTownIndex(around) != t->index || (outside_zones && ZoneIndexAt(around) != 0)) continue;
			if (++houses >= enough) return true;
		}
	}
	return false;
}

/** Whether every tile of @p site lies near a house of @p t outside zones. Only the site's first tile needs ZONE_EDGE_HOUSES, since more at both ends pushed zones into the gaps growth fills. */
static bool SiteHugsTown(const Town *t, const ZoneSite &site)
{
	for (const ZoneBox &box : site.boxes) {
		for (const TileIndex tile : box.area) {
			if (!NearTownHouses(t, tile, ZONE_OUT_REACH, 1, true)) return false;
		}
	}
	return true;
}

/** The tile @p steps tiles on from the road @p street leaves. */
static TileIndex StreetTile(const ZoneStreet &street, uint steps)
{
	return TileAdd(street.from, TileOffsByDiagDir(street.dir) * static_cast<int>(steps));
}

/** The road bits of the piece @p steps tiles along @p street. Its last piece is a half tile, as a town's dead end is. */
static RoadBits StreetBits(const ZoneStreet &street, uint steps)
{
	return steps < street.length ? AxisToRoadBits(DiagDirToAxis(street.dir)) : DiagDirToRoadBits(ReverseDiagDir(street.dir));
}

/**
 * Builds or tests @p street for @p t: the bit on its road toward it, then each piece over open land.
 * @param t The town.
 * @param street The street.
 * @param flags The command flags, Execute to build.
 * @return Whether every piece built, or would.
 */
static bool BuildZoneStreet(const Town *t, const ZoneStreet &street, DoCommandFlags flags)
{
	if (!t->GetAllowBuildRoads() || !MayTownModifyRoad(street.from)) return false;
	const RoadBits junction = DiagDirToRoadBits(street.dir);
	if (!MainRoadTakesStreet(street.from, junction, GetTownStreetRoadType())) return false;
	/* A street carrying on a main road's line would cap the arm it grows on. */
	const bool main_road = GetRoadTypeRoad(street.from) == GetTownMainRoadType();
	if (main_road && GetRoadBits(street.from, RoadTramType::Road).Any(DiagDirToRoadBits(ReverseDiagDir(street.dir)))) return false;
	if (Command<Commands::BuildRoad>::Do(flags, street.from, junction, GetRoadTypeRoad(street.from), {}, t->index, BuildRoadFlags::None).Failed()) return false;
	const RoadType rt = GetTownStreetRoadType();
	for (uint i = 1; i <= street.length; i++) {
		const TileIndex tile = StreetTile(street, i);
		if (!flags.Test(DoCommandFlag::Execute) && (!IsOpenTownLand(tile) || InTownRoadKeepOut(tile) || IsWalkPassageEnd(tile))) return false;
		if (Command<Commands::BuildRoad>::Do(flags, tile, StreetBits(street, i), rt, {}, t->index, BuildRoadFlags::None).Failed()) return false;
	}
	return true;
}

/** Makes the sites from a road tile into @p sites. */
using SiteMaker = std::function<void(const ZoneRoad &road, std::vector<ZoneSite> &sites)>;
/** Whether a step takes a site at all. */
using SiteKeep = std::function<bool(const ZoneSite &site)>;

/** Makes sites of one @p kind, @p along by @p depth on either side of a straight road either way, filled by houses of @p hs_w by @p hs_h. */
static SiteMaker PlainSites(TownZoneKind kind, uint along, uint depth, uint hs_w, uint hs_h)
{
	return [=](const ZoneRoad &road, std::vector<ZoneSite> &sites) {
		for (const Axis axis : {Axis::X, Axis::Y}) {
			if (!RoadRunsAlong(road, axis, along)) continue;
			for (const int side : {-1, 1}) {
				const std::optional<TileArea> area = BoxBeside(road.tile, axis, side, along, depth);
				if (area.has_value()) sites.push_back({{{*area, kind, hs_w, hs_h}}, std::nullopt});
			}
		}
	};
}

/** A run of street a site's boxes line: from @p start toward the higher coordinate along @p axis, on a straight road or a street the site lays. */
struct ZoneRun {
	TileIndex start;
	Axis axis;
	std::optional<ZoneStreet> street;
};

/** The runs @p along tiles long from @p road: on a straight road from it along x and y, and on a street laid from it each of the four ways. */
static std::vector<ZoneRun> ZoneRuns(const ZoneRoad &road, uint along)
{
	std::vector<ZoneRun> runs;
	for (const Axis axis : {Axis::X, Axis::Y}) {
		if (RoadRunsAlong(road, axis, along)) runs.push_back({road.tile, axis, std::nullopt});
		const uint at = axis == Axis::X ? TileX(road.tile) : TileY(road.tile);
		const uint max = axis == Axis::X ? Map::MaxX() : Map::MaxY();
		const DiagDirection up = axis == Axis::X ? DiagDirection::SW : DiagDirection::SE;
		const DiagDirection down = ReverseDiagDir(up);
		/* Most roads inside the town have no open land on from them, so a street from there is never tried. */
		if (at + 1 < max && IsOpenTownLand(TileAddByDiagDir(road.tile, up))) {
			runs.push_back({TileAddByDiagDir(road.tile, up), axis, ZoneStreet{road.tile, up, along}});
		}
		if (at > along && IsOpenTownLand(TileAddByDiagDir(road.tile, down))) {
			runs.push_back({TileAdd(road.tile, TileOffsByDiagDir(down) * static_cast<int>(along)), axis, ZoneStreet{road.tile, down, along}});
		}
	}
	return runs;
}

/** The two sides a house beside a street along @p axis can face it from, the one whose front the view shows first. */
static std::array<DiagDirection, 2> StreetFronts(Axis axis)
{
	if (axis == Axis::X) return {DiagDirection::SE, DiagDirection::NW};
	return {DiagDirection::SW, DiagDirection::NE};
}

/** The box @p along tiles long and @p depth deep beside @p run whose houses face it with their front on @p front. */
static std::optional<TileArea> BoxFacing(const ZoneRun &run, DiagDirection front, uint along, uint depth)
{
	const int side = front == DiagDirection::SE || front == DiagDirection::SW ? -1 : 1;
	return BoxBeside(run.start, run.axis, side, along, depth);
}

/** A line of halls on @p area beside a street along @p axis, each one long along it and loading on @p front. */
static ZoneBox HallLine(const TileArea &area, Axis axis, DiagDirection front)
{
	return {area, TownZoneKind::Warehouse, axis == Axis::X ? 2u : 1u, axis == Axis::X ? 1u : 2u, front};
}

/**
 * Makes sites of @p count halls loading onto one street. As a @p block they stand in two lines facing each other across it, about half on each side,
 * else in one line.
 */
static SiteMaker HallSites(uint count, bool block)
{
	return [=](const ZoneRoad &road, std::vector<ZoneSite> &sites) {
		const uint first = block ? (count + 1) / 2 : count;
		const auto loaded = [](DiagDirection front) { return IsPeepQuarterFrontLoaded(PeepQuarter::Warehouse, front); };
		for (const ZoneRun &run : ZoneRuns(road, 2 * first)) {
			const std::array<DiagDirection, 2> fronts = StreetFronts(run.axis);
			if (!block) {
				for (const DiagDirection front : fronts) {
					const std::optional<TileArea> area = loaded(front) ? BoxFacing(run, front, 2 * count, 1) : std::nullopt;
					if (area.has_value()) sites.push_back({{HallLine(*area, run.axis, front)}, run.street});
				}
				continue;
			}
			if (!loaded(fronts[0]) || !loaded(fronts[1])) continue;
			const std::optional<TileArea> line_first = BoxFacing(run, fronts[0], 2 * first, 1);
			const std::optional<TileArea> line_second = BoxFacing(run, fronts[1], 2 * (count - first), 1);
			if (line_first.has_value() && line_second.has_value()) sites.push_back({{HallLine(*line_first, run.axis, fronts[0]), HallLine(*line_second, run.axis, fronts[1])}, run.street});
		}
	};
}

/** The works on the rows box @p area beside a street along @p axis, @p offset tiles along it, as deep as the box and fronting @p front as its rows do. */
static ZoneBox WorksAmongRows(const TileArea &area, Axis axis, uint offset, DiagDirection front)
{
	const TileIndex works = TileAddXY(area.tile, axis == Axis::X ? offset : 0, axis == Axis::Y ? offset : 0);
	return {TileArea(works, 2, 2), TownZoneKind::Works, 2, 2, front};
}

/**
 * Makes the works quarter: @p rows rows facing a street with backyards behind them and the works among them. As a @p block the rows line both sides of
 * the street with the works in the middle of one side, so the quarter is half as long, else they line one side with the works in their middle.
 */
static SiteMaker WorksSites(uint rows, bool block)
{
	return [=](const ZoneRoad &road, std::vector<ZoneSite> &sites) {
		/* The works side holds the works' two tiles of front besides its rows. */
		const uint works_side = block ? (rows + 3) / 2 : rows + 2;
		const auto rows_loaded = [](DiagDirection front) { return IsPeepQuarterFrontLoaded(PeepQuarter::Row, front); };
		for (const ZoneRun &run : ZoneRuns(road, works_side)) {
			for (const DiagDirection front : StreetFronts(run.axis)) {
				if (!IsPeepQuarterFrontLoaded(PeepQuarter::Works, front) || !rows_loaded(front)) continue;
				const std::optional<TileArea> area = BoxFacing(run, front, works_side, 2);
				if (!area.has_value()) continue;
				const ZoneBox works = WorksAmongRows(*area, run.axis, (works_side - 2) / 2, front);
				const ZoneBox rows_near{*area, TownZoneKind::Rows, 1, 1, front};
				if (!block) {
					sites.push_back({{rows_near, works}, run.street});
					continue;
				}
				const DiagDirection across = ReverseDiagDir(front);
				const std::optional<TileArea> other = rows_loaded(across) ? BoxFacing(run, across, rows + 2 - works_side, 2) : std::nullopt;
				if (!other.has_value()) continue;
				const ZoneBox rows_across{*other, TownZoneKind::Rows, 1, 1, across};
				sites.push_back({{rows_near, works, rows_across}, run.street});
			}
		}
	};
}

/** Fixed hash of @p town and @p step, so a step's sizes need no draw from the game's random stream. */
static uint32_t ZoneHash(TownID town, uint step)
{
	uint64_t h = (static_cast<uint64_t>(town.base()) << 8 | step) * 0x9E3779B97F4A7C15ULL;
	h ^= h >> 31;
	h *= 0xBF58476D1CE4E5B9ULL;
	return static_cast<uint32_t>(h >> 32);
}

/** The sizes from @p low to @p high, the hashed one first and then the rest from the biggest down. */
static std::vector<uint> ZoneSizes(uint low, uint high, uint32_t hash)
{
	const uint first = low + hash % (high - low + 1);
	std::vector<uint> sizes{first};
	for (uint size = high; size >= low; size--) {
		if (size != first) sizes.push_back(size);
	}
	return sizes;
}

/** The town the district of @p t faces: its biggest main road neighbour, by target while generating and by residents in play. */
static const Town *FacedNeighbour(const Town *t, std::span<const uint32_t> targets)
{
	const Town *best = nullptr;
	uint32_t best_size = 0;
	for (const Town *other : MainRoadNeighbours(t)) {
		const uint32_t size = other->index.base() < targets.size() ? targets[other->index.base()] : other->cache.population;
		if (best == nullptr || size > best_size) {
			best = other;
			best_size = size;
		}
	}
	return best;
}

/** The middle tile of @p area. */
static TileIndex AreaCentre(const TileArea &area)
{
	return TileAddXY(area.tile, area.w / 2, area.h / 2);
}

/** Whether @p area lies within 45 degrees of the way from @p t to @p faced. */
static bool BoxFaces(const Town *t, const Town *faced, const TileArea &area)
{
	const TileIndex centre = AreaCentre(area);
	const int64_t cx = static_cast<int64_t>(TileX(centre)) - TileX(t->xy);
	const int64_t cy = static_cast<int64_t>(TileY(centre)) - TileY(t->xy);
	const int64_t nx = static_cast<int64_t>(TileX(faced->xy)) - TileX(t->xy);
	const int64_t ny = static_cast<int64_t>(TileY(faced->xy)) - TileY(t->xy);
	const int64_t dot = cx * nx + cy * ny;
	return dot > 0 && dot * dot * 2 >= (cx * cx + cy * cy) * (nx * nx + ny * ny);
}

/** Centres among @p centres that lie near @p centre. */
static uint CrowdingZones(std::span<const TileIndex> centres, TileIndex centre)
{
	return static_cast<uint>(std::ranges::count_if(centres, [centre](TileIndex other) { return DistanceManhattan(other, centre) <= ZONE_CROWD_REACH; }));
}

/** Lays @p site for @p t: its street, its zones and their houses, but for halls while generating, which growth builds. False if the street failed. */
static bool LayZoneSiteNow(Town *t, const ZoneSite &site)
{
	if (site.street.has_value() && !BuildZoneStreet(t, *site.street, {DoCommandFlag::Execute, DoCommandFlag::Auto, DoCommandFlag::NoWater})) return false;
	for (const ZoneBox &box : site.boxes) AddTownZone({t->index, box.kind, box.area, box.front});
	/* The works first, since the rows box holds it. */
	for (const ZoneBox &box : site.boxes) {
		if (box.kind == TownZoneKind::Pitch || box.kind == TownZoneKind::Works) BuildZoneHouse(t, box.area.tile, TileArea{}, true);
	}
	for (const ZoneBox &box : site.boxes) {
		if (box.kind == TownZoneKind::Pitch || box.kind == TownZoneKind::Works) continue;
		/* Halls laid at once wall off the streets a generating town still needs, while in play growth may never walk to them. */
		if (box.kind == TownZoneKind::Warehouse && _generating_world) continue;
		for (const TileIndex tile : box.area) BuildZoneHouse(t, tile, TileArea{}, true);
	}
	return true;
}

/**
 * Finds the first site from @p roads that fits and lies near the town's houses, changing nothing, so a command's test run finds what its execution lays.
 * @param t The town.
 * @param roads The roads to try from.
 * @param main Whether they are main roads, tried nearest the centre first, else streets, tried outermost first, where the town's edge lies.
 * @param make Makes the sites from a road.
 * @param keep Drops the sites it refuses, when given.
 * @return The site, else none.
 */
static std::optional<ZoneSite> FindZoneSiteFrom(const Town *t, std::span<const ZoneRoad> roads, bool main, const SiteMaker &make, const SiteKeep &keep)
{
	struct Candidate {
		int rank;
		ZoneSite site;
	};
	std::vector<TileIndex> centres;
	for (const TownZone &zone : _town_zones) {
		if (zone.town == t->index && zone.kind != TownZoneKind::OldCentre) centres.push_back(AreaCentre(zone.area));
	}
	std::vector<Candidate> candidates;
	std::vector<ZoneSite> sites;
	for (const ZoneRoad &road : roads) {
		sites.clear();
		make(road, sites);
		for (ZoneSite &site : sites) {
			if (keep && !keep(site)) continue;
			const TileIndex centre = AreaCentre(site.boxes.front().area);
			const int distance = IntSqrt(DistanceSquare(centre, t->xy));
			int rank = (main ? distance : -distance) + static_cast<int>(CrowdingZones(centres, centre) * ZONE_CROWD_TILES);
			candidates.push_back({rank, std::move(site)});
		}
	}
	/* Ties keep the order the map scan found them in, the same on every client. */
	std::ranges::stable_sort(candidates, {}, &Candidate::rank);
	const DoCommandFlags test{DoCommandFlag::Auto, DoCommandFlag::NoWater};
	for (Candidate &candidate : candidates) {
		const ZoneSite &site = candidate.site;
		if (!NearTownHouses(t, site.boxes.front().area.tile, ZONE_EDGE_GAP, ZONE_EDGE_HOUSES, false) || !std::ranges::all_of(site.boxes, BoxFits)) continue;
		if (!SiteHugsTown(t, site)) continue;
		if (site.street.has_value() && !BuildZoneStreet(t, *site.street, test)) continue;
		if (_town_zones.size() + site.boxes.size() >= UINT16_MAX) return std::nullopt;
		return std::move(candidate.site);
	}
	return std::nullopt;
}

/** Finds a site beside the town's main roads, or failing that its outermost streets. */
static std::optional<ZoneSite> FindZoneSite(const Town *t, const ZoneRoads &roads, const SiteMaker &make, const SiteKeep &keep)
{
	AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
	std::optional<ZoneSite> site = FindZoneSiteFrom(t, roads.main, true, make, keep);
	if (site.has_value()) return site;
	return FindZoneSiteFrom(t, roads.streets, false, make, keep);
}

/** Lays a site beside the town's main roads, or failing that its outermost streets. */
static bool LayZoneSite(Town *t, const ZoneRoads &roads, const SiteMaker &make, const SiteKeep &keep)
{
	AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
	for (const bool main : {true, false}) {
		const std::optional<ZoneSite> site = FindZoneSiteFrom(t, main ? roads.main : roads.streets, main, make, keep);
		if (site.has_value() && LayZoneSiteNow(t, *site)) return true;
	}
	return false;
}

/** Whether the loaded house sets have the quarter houses a step of @p kind lays, so a game without them lays no zone it could never fill. */
static bool ZoneStepLoaded(ZoneStepKind kind)
{
	switch (kind) {
		case ZoneStepKind::SmallAllotments:
		case ZoneStepKind::Allotments: return IsPeepQuarterLoaded(PeepQuarter::Allotment);
		case ZoneStepKind::Yard:
		case ZoneStepKind::District: return IsPeepQuarterLoaded(PeepQuarter::Warehouse);
		case ZoneStepKind::Pitch: return IsPeepQuarterLoaded(PeepQuarter::Pitch);
		case ZoneStepKind::Works:
			/* WorksSites lays the works only among rows that front the same side. */
			return IsPeepQuarterLoaded(PeepQuarter::Backyard) && std::ranges::any_of(FRONT_ORDER, [](DiagDirection front) {
				return IsPeepQuarterFrontLoaded(PeepQuarter::Works, front) && IsPeepQuarterFrontLoaded(PeepQuarter::Row, front);
			});
	}
	NOT_REACHED();
}

/**
 * Lays the zones of step @p step for @p t.
 * @param t The town.
 * @param step The step's bit in Town::zone_steps.
 * @param roads The roads its zones can stand beside.
 * @param targets Each town's target by index while generating, else empty.
 * @return Whether the step is done: laid, or the works quarter in play, which is never laid.
 */
static bool LayZoneStep(Town *t, uint step, const ZoneRoads &roads, std::span<const uint32_t> targets)
{
	const ZoneStepKind kind = ZoneStepAt(step).kind;
	if (kind == ZoneStepKind::Works && !_generating_world) return true;
	const uint32_t hash = ZoneHash(t->index, step);
	switch (kind) {
		case ZoneStepKind::SmallAllotments:
		case ZoneStepKind::Allotments: {
			const bool small = kind == ZoneStepKind::SmallAllotments;
			for (const uint plots : ZoneSizes(small ? 2 : 4, small ? 4 : 6, hash)) {
				if (LayZoneSite(t, roads, PlainSites(TownZoneKind::Allotment, plots, 1, 1, 1), {})) return true;
			}
			return false;
		}

		case ZoneStepKind::Pitch:
			return LayZoneSite(t, roads, PlainSites(TownZoneKind::Pitch, 2, 2, 2, 2), {});

		case ZoneStepKind::Yard:
			for (const uint halls : ZoneSizes(2, 3, hash)) {
				if (LayZoneSite(t, roads, HallSites(halls, false), {})) return true;
			}
			return false;

		case ZoneStepKind::District: {
			const Town *faced = FacedNeighbour(t, targets);
			const SiteKeep facing = [t, faced](const ZoneSite &site) { return BoxFaces(t, faced, site.boxes.front().area); };
			/* Facing the neighbour outranks the shape: a block facing it, a line facing it, then a block or a line anywhere. */
			for (const bool faces : {true, false}) {
				if (faces && faced == nullptr) continue;
				for (const bool block : {true, false}) {
					for (const uint halls : ZoneSizes(4, 8, hash)) {
						if (!LayZoneSite(t, roads, HallSites(halls, block), faces ? facing : SiteKeep{})) continue;
						Debug(map, 1, "Zone district town {}: {} {}", t->index, block ? "block" : "line", faces ? "facing" : (faced == nullptr ? "unfaced" : "anywhere"));
						return true;
					}
				}
			}
			return false;
		}

		case ZoneStepKind::Works:
			for (const bool block : {true, false}) {
				for (const uint rows : ZoneSizes(12, 20, hash)) {
					if (LayZoneSite(t, roads, WorksSites(rows, block), {})) return true;
				}
			}
			return false;
	}
	NOT_REACHED();
}

/** Allotment plots a sponsored site tries, the most first, so a company that pays gets the biggest that fits. */
static constexpr std::array<uint, 3> SPONSORED_ALLOTMENT_PLOTS = {6, 5, 4};

/** Finds the site a company would pay @p t to lay for zone @p kind, a pitch or allotments, changing nothing. Empty with no room or no houses for it. */
static std::optional<ZoneSite> FindSponsoredSite(const Town *t, TownZoneKind kind)
{
	const ZoneRoads roads = ListZoneRoads(t);
	if (kind == TownZoneKind::Pitch) {
		if (!IsPeepQuarterLoaded(PeepQuarter::Pitch)) return std::nullopt;
		return FindZoneSite(t, roads, PlainSites(TownZoneKind::Pitch, 2, 2, 2, 2), {});
	}
	if (kind != TownZoneKind::Allotment || !IsPeepQuarterLoaded(PeepQuarter::Allotment)) return std::nullopt;
	for (const uint plots : SPONSORED_ALLOTMENT_PLOTS) {
		std::optional<ZoneSite> site = FindZoneSite(t, roads, PlainSites(TownZoneKind::Allotment, plots, 1, 1, 1), {});
		if (site.has_value()) return site;
	}
	return std::nullopt;
}

/** The plot a company paying @p t for zone @p kind would get now, else none. It is not one of the town's own zone steps. */
std::optional<TileArea> FindSponsoredZone(const Town *t, TownZoneKind kind)
{
	const std::optional<ZoneSite> site = FindSponsoredSite(t, kind);
	if (!site.has_value()) return std::nullopt;
	return site->boxes.front().area;
}

/** Lays the plot #FindSponsoredZone finds, with its houses, and returns it, else none. */
std::optional<TileArea> LaySponsoredZone(Town *t, TownZoneKind kind)
{
	const std::optional<ZoneSite> site = FindSponsoredSite(t, kind);
	if (!site.has_value()) return std::nullopt;
	AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
	if (!LayZoneSiteNow(t, *site)) return std::nullopt;
	return site->boxes.front().area;
}

/** The district level of step @p step: 0 for the 3,000 step, else its residents in 10,000s. Steps below 3,000 name no district. */
static std::optional<uint8_t> ZoneStepDistrictLevel(uint step)
{
	const uint32_t residents = ZoneStepAt(step).residents;
	if (residents < ZONE_DISTRICT_RESIDENTS) return std::nullopt;
	if (residents < ZONE_LEVEL_RESIDENTS) return 0;
	return ClampTo<uint8_t>(residents / ZONE_LEVEL_RESIDENTS);
}

/** The largest zone each district level's steps laid in one call, which names the level's district (DESIGN.md Station names, Districts). */
class StepDistricts {
public:
	/** Notes the zones step @p step laid for @p t, those from @p first on. */
	void Note(const Town *t, uint step, size_t first)
	{
		const std::optional<uint8_t> level = ZoneStepDistrictLevel(step);
		if (!level.has_value()) return;
		for (size_t index = first; index < _town_zones.size(); index++) {
			const TownZone &zone = _town_zones[index];
			if (zone.town != t->index || zone.kind == TownZoneKind::OldCentre) continue;
			auto known = std::ranges::find(this->largest, *level, &Largest::level);
			if (known == this->largest.end()) {
				this->largest.push_back({*level, zone.area});
			} else if (zone.area.w * zone.area.h > known->area.w * known->area.h) {
				known->area = zone.area;
			}
		}
	}

	/** Names a district for each noted level @p t has none for yet. */
	void Name(Town *t) const
	{
		for (const Largest &largest : this->largest) {
			if (!HasZoneDistrict(t, largest.level)) NameZoneDistrict(t, largest.area, largest.level);
		}
	}

private:
	struct Largest {
		uint8_t level;
		TileArea area;
	};
	std::vector<Largest> largest;
};

/**
 * Lays the zones of each step @p t crossed and did not lay yet, as its residents grow (DESIGN.md Quarter tiles and backyards). A step with no room
 * waits for the next call.
 * @param t The town.
 * @param targets Each town's target by index while generating, so a district faces the town its neighbour will be. Empty in play.
 * @return Whether a crossed step still waits for room.
 */
bool LayDueTownZones(Town *t, std::span<const uint32_t> targets)
{
	std::optional<ZoneRoads> roads;
	StepDistricts districts;
	bool waiting = false;
	for (uint step = 0; step < ZONE_STEP_COUNT; step++) {
		if (ZoneStepAt(step).residents > t->cache.population) break;
		if (HasBit(t->zone_steps, step) || !ZoneStepLoaded(ZoneStepAt(step).kind)) continue;
		if (!roads.has_value()) roads = ListZoneRoads(t);
		const size_t first = _town_zones.size();
		if (LayZoneStep(t, step, *roads, targets)) {
			SetBit(t->zone_steps, step);
			districts.Note(t, step, first);
		} else {
			waiting = true;
		}
	}
	districts.Name(t);
	return waiting;
}

/** Builds a hall on each empty plot of the districts of @p t at the fill's end. Growth may never walk to a district laid late, and play builds none there. */
void FinishTownDistricts(Town *t)
{
	for (size_t index = 0; index < _town_zones.size(); index++) {
		const TownZone &zone = _town_zones[index];
		if (zone.town != t->index || zone.kind != TownZoneKind::Warehouse) continue;
		for (const TileIndex tile : zone.area) {
			if (!IsTileType(tile, TileType::House)) BuildZoneHouse(t, tile, TileArea{}, true);
		}
	}
}

/** Steps @p t crossed and found no room for yet. */
uint TownZoneStepsWaiting(const Town *t)
{
	uint waiting = 0;
	for (uint step = 0; step < ZONE_STEP_COUNT && ZoneStepAt(step).residents <= t->cache.population; step++) {
		if (!HasBit(t->zone_steps, step) && ZoneStepLoaded(ZoneStepAt(step).kind)) waiting++;
	}
	return waiting;
}

/** The word a console line uses for step @p step. */
std::string_view ZoneStepName(uint step)
{
	switch (ZoneStepAt(step).kind) {
		case ZoneStepKind::SmallAllotments: return "small allotments";
		case ZoneStepKind::Yard: return "warehouse yard";
		case ZoneStepKind::Allotments: return "allotments";
		case ZoneStepKind::Pitch: return "pitch";
		case ZoneStepKind::District: return "warehouse district";
		case ZoneStepKind::Works: return "works quarter";
	}
	NOT_REACHED();
}

/** Lays the first step @p t did not lay, whatever its residents, by the rules of play. Empty when every step is done. */
std::optional<ZoneStepTry> LayNextTownZone(Town *t)
{
	for (uint step = 0; step < ZONE_STEP_COUNT; step++) {
		if (HasBit(t->zone_steps, step) || !ZoneStepLoaded(ZoneStepAt(step).kind)) continue;
		const size_t first = _town_zones.size();
		const bool laid = LayZoneStep(t, step, ListZoneRoads(t), {});
		if (laid) {
			SetBit(t->zone_steps, step);
			StepDistricts districts;
			districts.Note(t, step, first);
			districts.Name(t);
		}
		return ZoneStepTry{step, laid};
	}
	return std::nullopt;
}

/** Counts every step a town of a save without peeps passed as done, so its towns get no flood of zones at the first month. */
void AfterLoadTownZones()
{
	for (Town *t : Town::Iterate()) {
		t->zone_steps = 0;
		for (uint step = 0; step < ZONE_STEP_COUNT && ZoneStepAt(step).residents <= t->cache.population; step++) SetBit(t->zone_steps, step);
	}
}
