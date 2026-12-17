/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_walk.h A stop's walk zone: the tiles a walker reaches from it within a set walk (DESIGN.md Walk zones). */

#ifndef PEEPS_PEEP_WALK_H
#define PEEPS_PEEP_WALK_H

#include "../direction_type.h"
#include "../station_type.h"
#include "../tilearea_type.h"
#include "../3rdparty/cpp-btree/btree_map.h"

#include <optional>
#include <string>
#include <vector>

/** Walked half tiles of a tile no walk reaches. */
static constexpr uint8_t WALK_UNREACHED = UINT8_MAX;
/** The longest reach a walk zone takes, in tiles, so every reached distance fits below WALK_UNREACHED. */
static constexpr uint WALK_MAX_REACH_TILES = 64;

/** The tiles a walk from a station reaches, each with the half tiles walked to it. */
struct WalkZone {
	TileArea area;                ///< Box holding every tile the walk can reach.
	std::vector<uint8_t> halves;  ///< Half tiles walked to each tile of the box, row by row, WALK_UNREACHED where no walk gets.

	/** Half tiles walked to @p tile, WALK_UNREACHED outside the zone. */
	uint8_t HalvesTo(TileIndex tile) const;
	/** Whether a walk reaches @p tile. */
	bool Contains(TileIndex tile) const { return this->HalvesTo(tile) != WALK_UNREACHED; }
	bool operator==(const WalkZone &other) const = default;
};

enum class Roadside : uint8_t;

uint StationTypeReachTiles(StationType type);
uint WalkReachTiles(const Station *st);
std::string DescribeWalkTile(TileIndex tile);
bool IsCountryRoadside(Roadside roadside);
WalkZone FloodWalkZone(const Station *st, uint reach_override = 0);
WalkZone FloodWalkZonePreview(const TileArea &selection, StationType type);
bool WalkZoneReachesPlace(const WalkZone &zone, TileIndex tile);
TileIndex WalkZoneNearestTile(const WalkZone &zone, TileIndex tile);

/** A quarter a traced walk steps on: its tile, its corner (bit 0 the tile's far half along x, bit 1 along y), and the half tiles walked to it. */
struct WalkWayQuarter {
	TileIndex tile;
	uint8_t corner;
	uint8_t halves;
};
/** A WalkWayQuarter's corner for a building a walk with no stop crosses, which it walks through at the tile's middle. */
static constexpr uint8_t WALK_WAY_BUILDING = 4;
void TraceWalkZoneWay(const WalkZone &zone, TileIndex distant, std::vector<WalkWayQuarter> &way);
/** Whether a walk can end on @p tile but never passes through it: a house, an industry, a depot or a building object. */
bool IsWalkWayBuilding(TileIndex tile);

/** A WalkPlace key's tag for an industry, then a station, above the tile indices a tile's key holds. */
static constexpr uint32_t WALK_PLACE_INDUSTRY = 1U << 30;
static constexpr uint32_t WALK_PLACE_STATION = 2U << 30;
/** A place a walk with no stop starts or ends at: one key per house, industry or station, else per tile, and a box holding its tiles. */
struct WalkPlace {
	uint32_t key;
	TileArea box;
};
WalkPlace GetWalkPlace(TileIndex tile);
TileIndex StationWalkTile(const Station *st);
std::optional<uint> WalkPlaceHalves(TileIndex from, TileIndex to, const TileArea &area, uint tiles, TileArea *read_box = nullptr, std::vector<WalkWayQuarter> *way = nullptr);
uint64_t WalkTileSignature(TileIndex tile);
char WalkTileGlyph(TileIndex tile);

/** The zones peeps board and get off by, saved in WALK and kept up by the map setters' marks (tile_map.h). */
struct WalkZoneState {
	btree::btree_map<StationID, WalkZone> zones; ///< Each station's zone, only those with a passenger part.
	std::vector<TileIndex> marked_tiles;         ///< Tiles changed since the zones last flooded.
	std::vector<StationID> marked_stations;      ///< Stations whose own tiles changed since.
	bool ready = false;                          ///< Whether every station's zone has flooded once, false in a new game or a save with no peeps data.
};
extern WalkZoneState _walk_zones;

void RebuildWalkIndex();
const WalkZone *GetWalkZone(StationID station);
void WalkStationsReaching(TileIndex tile, std::vector<const Station *> &stations);
bool WalkZoneReaches(const Station *st, TileIndex tile);
void MarkWalkStation(StationID station);
void StepWalkZones();
void ProcessWalkMarks();
uint64_t WalkMarksMade();
void ForgetWalkZone(StationID station);
void ClearWalkZones();
uint64_t WalkZonesDigest();
std::vector<StationID> StaleWalkZones();
void PrintWalkSidedCheck();
bool PlotHasWayIn(const TileArea &plot);
bool PlotKeepsNeighbourWaysIn(const TileArea &plot, const TileArea &cleared);
void PrintWalkBackHouses();

/** A line of one or two plots in a row along @p axis, which a town's footpath through a block takes (DESIGN.md Walk passages). */
struct WalkPassageLine {
	TileIndex first; ///< The plot at the line's north end.
	uint plots;      ///< 1 or 2.
	Axis axis;       ///< The axis walkers cross it along.
};
/** Counters of the footpath rule's growth test for 'peeps_walkpairs', not saved and read by no game state. */
struct WalkPassageStats {
	uint64_t tries = 0;  ///< Plots growth asked about.
	uint64_t floods = 0; ///< Walks round flooded, past the ends and the spacing.
	uint64_t laid = 0;   ///< Footpaths growth laid.
	double us = 0;       ///< Time growth spent asking.
};
extern WalkPassageStats _walk_passage_stats;
bool WalkPassageOpen(const WalkPassageLine &line);
std::optional<uint> WalkPassageGain(const WalkPassageLine &line);

/** Counters for peeps_info, not saved and read by no game state. */
struct WalkZoneStats {
	uint64_t marks = 0;       ///< Tiles the map setters marked.
	uint64_t refloods = 0;    ///< Zones flooded again for a mark or the daily pass.
	uint64_t changed = 0;     ///< Of those, zones that came out different.
	uint64_t daily_fixes = 0; ///< Zones the daily pass found stale, each a map write no setter marked.
	double flood_us = 0;      ///< Time spent flooding.
};
extern WalkZoneStats _walk_zone_stats;
size_t WalkZoneCount();

/* Zone drawing in viewport.cpp: the zone peeps_walkzone shows on this client alone, the build preview's zone, and the coverage overlay's redraw. */
void ShowWalkZone(const Station *st, WalkZone zone);
void HideWalkZone();
void ForgetShownWalkZone(const Station *st);
void MarkWalkCoverageDirty(StationID station, const TileArea &area);
const WalkZone *GetWalkZonePreview(StationType type);
void ForgetWalkZonePreview();
void NoteWalkPreviewChange(TileIndex changed);

#endif /* PEEPS_PEEP_WALK_H */
