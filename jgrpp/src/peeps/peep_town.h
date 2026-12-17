/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_town.h How peeps shape their towns: sprawl, satellites, hamlets and stores, called from the town growth code. */

#ifndef PEEPS_PEEP_TOWN_H
#define PEEPS_PEEP_TOWN_H

#include "../company_type.h"
#include "../direction_type.h"
#include "../economy_type.h"
#include "../industry_type.h"
#include "../tile_type.h"
#include "../tilearea_type.h"
#include "../town_type.h"

#include <optional>
#include <span>
#include <string_view>
#include <vector>

struct TownSatellite;

/** Out of this many, the chance that the town builds on a plot. */
static constexpr uint PLOT_CHANCE_MAX = 256;

bool StreetStopsAt(TileIndex ahead, DiagDirection dir);
bool IsTownOpenLand(TileIndex tile);
bool CutBoxedTownStreet(Town *t);
bool RoadMeetsNeighbour(TileIndex tile, DiagDirection dir);
void GrowTownMainRoads(Town *t);
std::vector<const Town *> MainRoadNeighbours(const Town *t);
uint TownPlotChance(const Town *t, TileIndex tile);
uint TownStreetChance(const Town *t, TileIndex tile);
uint SatelliteHouses(const TownSatellite &satellite);
void TryPlantTownSatellite(Town *t);
/** Where a town's growth step builds: its centre, one of its satellites, or a sleeper town (DESIGN.md Moving house). */
enum class TownGrowthPlace : uint8_t {
	Home,
	Satellite,
	Sleeper,
};
TownGrowthPlace DrawTownGrowthPlace(Town *t, bool may_send);
bool GrowTownSatellite(Town *t, TownExpandModes modes);
void TryFoundHamlet(Town *t);
Town *FoundHamlet(Town *t);
void BuildMonthlyStore(Town *t, uint32_t &jobs);
void BuildTownStoresAtStart();
bool TryLayTownPassage(Town *t, TileIndex plot);
bool IsWalkPassageEnd(TileIndex tile);
uint LayTownPassagesAtStart();
std::vector<TileArea> ListStationRings();
bool InStationRing(TileIndex tile);
bool CrossesStationRing(TileIndex from, TileIndex to);
void ClearStationRings();

/** What a town zone holds (DESIGN.md Quarter tiles and backyards). Green strips stay grass, the others hold one quarter kind. */
enum class TownZoneKind : uint8_t {
	None,
	Green,     ///< A strip of grass and trees generation lays beside a city's main road (DESIGN.md Town generation).
	Allotment,
	Warehouse,
	Pitch,
	Works,     ///< The works of a works quarter, inside its rows.
	Rows,      ///< The rows of a works quarter, with backyards behind them.
	OldCentre, ///< The square round a town's centre that its council keeps trucks out of. Growth and house picks never read it.
	Promenade, ///< A resort's strip of a road and a row of plots behind it, where growth builds hotels only (DESIGN.md Resort hotel zone).
	Seafront,  ///< The land between a shore promenade's road and the sea, where towns build no house or road.
	End,
};

/** A box of a town that its growth fills with one kind only, or keeps green. */
struct TownZone {
	TownID town;
	TownZoneKind kind;
	TileArea area;
	DiagDirection front = DiagDirection::Invalid; ///< The side its rows, halls or works front, the side its street runs when laid.
};

extern std::vector<TownZone> _town_zones;
void AddTownZone(const TownZone &zone);
void ClearTownZones();
void ForgetTownZones(TownID town);
TownZoneKind TownZoneAt(TileIndex tile);
bool InOldCentre(TileIndex tile);
TileArea OldCentreToCome(const Town *t);
/** A company clearing a house in an old centre pays this many times the usual cost (DESIGN.md Built beyond the first wishes). */
static constexpr uint OLD_CENTRE_CLEAR_FACTOR = 4;
bool HouseInOldCentre(TileIndex north);
Money CompanyHouseRemovalCost(CompanyID company, TileIndex north, Money removal);
const TownZone *OldCentreOn(TileIndex tile);
const TownZone *TownOldCentre(TownID town);
void GiveOldCentre(const Town *t);
const TownZone *TownZoneOn(TileIndex tile);
bool InTownKeepOut(TileIndex tile);
bool InTownRoadKeepOut(TileIndex tile);
bool CrossesTownKeepOut(TileIndex from, TileIndex to);
bool BuildZoneHouse(Town *t, TileIndex tile, const TileArea &cleared, bool count_site, TownExpandModes modes = {});
bool LayDueTownZones(Town *t, std::span<const uint32_t> targets = {});
void FinishTownDistricts(Town *t);
std::optional<TileArea> FindSponsoredZone(const Town *t, TownZoneKind kind);
std::optional<TileArea> LaySponsoredZone(Town *t, TownZoneKind kind);
/** A step a console command laid or found no room for. */
struct ZoneStepTry {
	uint step;
	bool laid;
};
std::optional<ZoneStepTry> LayNextTownZone(Town *t);
std::string_view ZoneStepName(uint step);
void AfterLoadTownZones();
/** A zone's tiles that hold its own kind of house, and those that hold another. */
struct TownZoneTiles {
	uint built;
	uint off;
};
TownZoneTiles CountTownZoneTiles(size_t index);
uint CountTownZoneTilesOff();
uint TownZoneStepsWaiting(const Town *t);
std::string_view TownZoneKindName(TownZoneKind kind);
bool AreaLevel(const TileArea &area);

/** Tiles a promenade runs deep: its road row and two rows of hotel plots. */
static constexpr uint PROMENADE_DEPTH = 3;
/** Where a promenade went: along the shore, behind hotels on the shore, up a slope, or by a street at the town's edge. None when it fits nowhere. */
enum class PromenadeShape : uint8_t {
	None,
	Shore,
	ShoreBehind,
	Slope,
	Main,
};

/** Where and how a promenade can build a hotel. */
struct PromenadeBuild {
	TileIndex at;    ///< A tile the hotel must cover, INVALID_TILE for any.
	bool on_empty;   ///< Whether it can build on empty land.
	bool replace;    ///< Whether it can pull down old houses of the town for a big hotel.
	bool count_site; ///< Whether a hotel on empty land counts as a building site of the town's growth.
};

TileArea PromenadeWalk(const TownZone &zone);
TileArea PromenadePlots(const TownZone &zone);
const TownZone *TownPromenade(TownID town);
std::string_view PromenadeShapeName(PromenadeShape shape);
bool IsPromenadeHotelTile(TileIndex tile);
PromenadeShape GivePromenade(Town *t);
bool BuildPromenadeHotel(Town *t, const TownZone &zone, const PromenadeBuild &build);
bool GrowPromenadeHotel(Town *t, const TownZone &zone, TileIndex tile, bool count_site);
void TendPromenade(Town *t);
uint TownCoreRadius(uint houses);
uint TownThinRadius(uint houses);
bool OnShoppingStreet(const TileArea &area);
/** Where @p t would found a store of @p type on free land near @p spot, as its store search does, for tests. */
std::optional<TileIndex> FindTestStoreSite(Town *t, IndustryType type, TileIndex spot);

#endif /* PEEPS_PEEP_TOWN_H */
