/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_town.cpp How peeps shape their towns (DESIGN.md Town sprawl, Town needs): the plot chance that thins a town towards its edge,
 * the satellites and hamlets a big town grows past it, the stores a town builds where its homes are short of one, and the footpaths it lays
 * through long blocks (DESIGN.md Walk passages).
 */

#include "../stdafx.h"
#include "peep_corridor.h"
#include "peep_town.h"
#include "peep_district.h"
#include "peep_internal.h"
#include "peep_walk.h"
#include "peep_walkpair.h"
#include "peep_council.h"
#include "../ai/ai.hpp"
#include "../company_base.h"
#include "../core/random_func.hpp"
#include "../game/game.hpp"
#include "../house.h"
#include "../industry.h"
#include "../landscape.h"
#include "../linkgraph/linkgraph.h"
#include "../map_func.h"
#include "../newgrf_house.h"
#include "../news_func.h"
#include "../object.h"
#include "../object_base.h"
#include "../road_map.h"
#include "../script/api/script_event_types.hpp"
#include "../settings_type.h"
#include "../slope_func.h"
#include "../station_base.h"
#include "../station_map.h"
#include "../strings_func.h"
#include "../tile_map.h"
#include "../tilearea_type.h"
#include "../town.h"
#include "../worldgen/town_skeleton.h"
#include "../town_map.h"
#include "../town_kdtree.h"
#include "../tunnelbridge_map.h"
#include "../townname_func.h"
#include "../water_map.h"
#include "../3rdparty/cpp-btree/btree_map.h"
#include "../3rdparty/cpp-btree/btree_set.h"
#include "../3rdparty/robin_hood/robin_hood.h"
#include "../table/strings.h"
#include "../industry_fields.h"

#include <algorithm>
#include <chrono>
#include <optional>
#include <queue>
#include <span>
#include <vector>

#include "../safeguards.h"

/** Chance of a plot past the thinning, where suburbs fade into countryside. */
static constexpr uint PLOT_CHANCE_EDGE = 32;
/** Squared distance from the centre per house, in sixteenths, where the dense core ends and where thinning stops. */
static constexpr uint CORE_SPREAD = 4;
static constexpr uint THIN_SPREAD = 20;

/** Houses a core counts at least, so a new small town has plots around its centre to fill. */
static constexpr uint CORE_MIN_HOUSES = 8;

/** Chance out of PLOT_CHANCE_MAX of a plot around one centre of a town. Distance counts against the houses around that centre. */
static uint PlotChanceAround(TileIndex centre, uint houses, TileIndex tile)
{
	const uint64_t mass = std::max(houses, CORE_MIN_HOUSES);
	const uint64_t spread = static_cast<uint64_t>(DistanceSquare(tile, centre)) * 16 / mass;
	if (spread < CORE_SPREAD) return PLOT_CHANCE_MAX;
	if (spread >= THIN_SPREAD) return PLOT_CHANCE_EDGE;
	return PLOT_CHANCE_MAX - static_cast<uint>((PLOT_CHANCE_MAX - PLOT_CHANCE_EDGE) * (spread - CORE_SPREAD) / (THIN_SPREAD - CORE_SPREAD));
}

/** Tiles from a town's centre to where its dense core of @p houses houses ends. */
uint TownCoreRadius(uint houses)
{
	return IntSqrt(CORE_SPREAD * std::max(houses, CORE_MIN_HOUSES) / 16);
}

/** Tiles from a town's centre to where the plots of its @p houses houses stop thinning out. */
uint TownThinRadius(uint houses)
{
	return IntSqrt(THIN_SPREAD * std::max(houses, CORE_MIN_HOUSES) / 16) + 1;
}

/** Houses a satellite counts on top of its own, so a new one fills its first plots like a small town. */
static constexpr uint SATELLITE_SEED_HOUSES = 8;

uint SatelliteHouses(const TownSatellite &satellite)
{
	return satellite.houses + SATELLITE_SEED_HOUSES;
}

/**
 * Chance out of PLOT_CHANCE_MAX that the town builds on a plot. It falls from a dense core towards the edge, so towns sprawl.
 * The centre and each satellite have their own core, sized by their houses, so suburbs fill in as they grow.
 */
uint TownPlotChance(const Town *t, TileIndex tile)
{
	uint chance = PlotChanceAround(t->xy, t->cache.num_houses, tile);
	for (const TownSatellite &satellite : t->satellites) {
		chance = std::max(chance, PlotChanceAround(satellite.xy, SatelliteHouses(satellite), tile));
	}
	return chance;
}

/** Chance out of PLOT_CHANCE_MAX that the town branches a side street here. It thins faster than plots, so the edge gets long roads rather than a maze. */
uint TownStreetChance(const Town *t, TileIndex tile)
{
	const uint plot_chance = TownPlotChance(t, tile);
	return plot_chance * plot_chance / PLOT_CHANCE_MAX;
}

/** Whether a town may build a house or street on @p tile as land goes: clear ground, trees, or a field it may take. */
bool IsTownOpenLand(TileIndex tile)
{
	return IsTileType(tile, TileType::Clear) || IsTileType(tile, TileType::Trees) || TownMayTakeField(tile);
}

/** Whether the map's edge, water, a railway or a slope stops a street from going on into @p ahead, the tile past its end toward @p dir (DESIGN.md Town streets). */
bool StreetStopsAt(TileIndex ahead, DiagDirection dir)
{
	if (!IsValidTile(ahead) || DistanceFromEdge(ahead) == 0) return true;
	if (IsTileType(ahead, TileType::Water) || HasTileWaterGround(ahead) || IsTileType(ahead, TileType::Railway)) return true;
	/* A road crosses a one or three corner slope on a foundation, and runs up or down a slope along its way. */
	const Slope slope = GetTileSlope(ahead);
	if (IsSteepSlope(slope)) return true;
	return slope == InclinedSlope(ChangeDiagDir(dir, DiagDirDiff::Right90)) || slope == InclinedSlope(ChangeDiagDir(dir, DiagDirDiff::Left90));
}

/** Whether the road on @p tile runs into its neighbour toward @p dir and the neighbour's road meets it there. */
bool RoadMeetsNeighbour(TileIndex tile, DiagDirection dir)
{
	if (!GetAnyRoadBits(tile, RoadTramType::Road, true).Any(DiagDirToRoadBits(dir))) return false;
	const TileIndex next = TileAddByDiagDir(tile, dir);
	if (!IsValidTile(next)) return false;
	return GetAnyRoadBits(next, RoadTramType::Road, true).Any(DiagDirToRoadBits(ReverseDiagDir(dir)));
}

/** Farthest a town lays a main road toward a neighbour, in tiles. */
static constexpr uint MAIN_ROAD_REACH = 128;
/** Main roads a town lays at most, to its nearest neighbours. */
static constexpr uint MAIN_ROAD_MAX = 4;
/** One in this many growth steps also lays a tile of a main road. */
static constexpr uint MAIN_ROAD_ODDS = 2;
/** Road tiles the search for a main road's end walks at most. */
static constexpr uint MAIN_ROAD_SEARCH = 8192;
/** Road tiles nearest the neighbour a main road can go on from, tried in turn when one is blocked. */
static constexpr uint MAIN_ROAD_ENDS = 3;

/**
 * The towns @p t lays main roads to: those near enough that no third town lies closer to both, nearest first, as in a relative
 * neighbourhood graph. Both towns of a pair mostly pick each other, so their roads meet halfway.
 */
std::vector<const Town *> MainRoadNeighbours(const Town *t)
{
	const uint x = TileX(t->xy);
	const uint y = TileY(t->xy);
	std::vector<std::pair<uint, TownID>> nearby;
	_town_kdtree.FindContained(x - std::min(x, MAIN_ROAD_REACH), y - std::min(y, MAIN_ROAD_REACH), std::min(x + MAIN_ROAD_REACH + 1, Map::SizeX()),
			std::min(y + MAIN_ROAD_REACH + 1, Map::SizeY()), [&](TownID id) {
				if (id != t->index) nearby.emplace_back(DistanceSquare(t->xy, Town::Get(id)->xy), id);
			});
	/* The tree's order follows how it was built, so sort by distance and ID to pick alike on every client. */
	std::ranges::sort(nearby);
	std::vector<const Town *> neighbours;
	for (size_t i = 0; i < nearby.size() && neighbours.size() < MAIN_ROAD_MAX; i++) {
		const auto [distant, id] = nearby[i];
		const Town *town = Town::Get(id);
		const bool screened = std::any_of(nearby.begin(), nearby.begin() + i, [&](const auto &closer) {
			return closer.first < distant && DistanceSquare(Town::Get(closer.second)->xy, town->xy) < distant;
		});
		if (!screened) neighbours.push_back(town);
	}
	return neighbours;
}

/** A road tile a main road can go on from, and the street tiles it runs along to get there from the main road it leaves. */
struct MainRoadEnd {
	TileIndex tile; ///< INVALID_TILE when the roads already reach the neighbour's, through the tiles in #along.
	std::vector<TileIndex> along;
};

/**
 * The tiles a breadth first search walked back from @p i, up to the first main road tile, or up to the start when no main road lies on the way.
 * @param queue The tiles in the order the search visited them.
 * @param parents For each tile, where in @p queue the search came from.
 * @param i Where in @p queue the walk back starts, itself left out.
 * @return The tiles walked, nearest first, and whether the walk stopped at a main road.
 */
static std::pair<std::vector<TileIndex>, bool> MainRoadPathBack(const std::vector<TileIndex> &queue, const std::vector<size_t> &parents, size_t i)
{
	const RoadType main_rt = GetTownMainRoadType();
	std::vector<TileIndex> along;
	for (size_t k = i; k != 0;) {
		k = parents[k];
		if (MayHaveRoad(queue[k]) && GetRoadTypeRoad(queue[k]) == main_rt) return {std::move(along), true};
		along.push_back(queue[k]);
	}
	return {std::move(along), false};
}

/**
 * Where the road that reaches toward @p to ends. If the town's roads already reach @p to's, returns one end with no tile,
 * along the streets that join its main road to them, or none when no main road leads there.
 */
static std::vector<MainRoadEnd> MainRoadEnds(const Town *t, const Town *to)
{
	TileIndex start = INVALID_TILE;
	for (TileIndex tile : SpiralTileSequence(t->xy, 5)) {
		if (GetAnyRoadBits(tile, RoadTramType::Road, true).Any()) {
			start = tile;
			break;
		}
	}
	if (start == INVALID_TILE) return {};

	const uint bound = DistanceManhattan(t->xy, to->xy) + 8;
	std::vector<TileIndex> queue{start};
	std::vector<size_t> parents{0};
	/* A pair tile carries two carriageways, each reached on its own, so it is seen once per carriageway. */
	const auto seen_key = [](TileIndex tile, DiagDirection in) -> uint64_t {
		if (!IsValidDiagDirection(in) || !IsNormalRoadTile(tile) || !IsRoadHalfPiecePairTile(tile)) return static_cast<uint64_t>(tile.base()) * 4;
		const Track carriageway = FindFirstTrack(GetRoadHalfPieces(tile) & RoadHalfPiecesMeeting(DiagDirToRoadBits(ReverseDiagDir(in))));
		return static_cast<uint64_t>(tile.base()) * 4 + 1 + (carriageway & 1);
	};
	robin_hood::unordered_flat_set<uint64_t> seen{seen_key(start, DiagDirection::Invalid)};
	std::vector<std::pair<uint, size_t>> ends;
	const RoadType main_rt = GetTownMainRoadType();
	for (size_t i = 0; i < queue.size() && i < MAIN_ROAD_SEARCH; i++) {
		const TileIndex tile = queue[i];
		bool through = false;
		if (IsTileType(tile, TileType::Road) && IsRoadOwner(tile, RoadTramType::Road, OWNER_TOWN) && GetTownIndex(tile) != t->index) {
			if (GetTownIndex(tile) == to->index) {
				auto [along, from_main] = MainRoadPathBack(queue, parents, i);
				if (!from_main) return {};
				return {MainRoadEnd{INVALID_TILE, std::move(along)}};
			}
			/* A third town's streets are its own to grow, but a main road through it still leads on. */
			if (GetRoadTypeRoad(tile) != main_rt) continue;
			through = true;
		}
		if (!through) ends.emplace_back(DistanceManhattan(tile, to->xy), i);
		auto visit = [&](TileIndex next, DiagDirection in) {
			if (DistanceManhattan(next, t->xy) > bound || !seen.insert(seen_key(next, in)).second) return;
			queue.push_back(next);
			parents.push_back(i);
		};
		/* A pair's carriageways meet at no edge, so the search goes on along the one it came in on. */
		const bool on_pair = IsNormalRoadTile(tile) && IsRoadHalfPiecePairTile(tile) && i > 0 && DistanceManhattan(queue[parents[i]], tile) == 1;
		const RoadBits carriageway = on_pair ? RoadExitsFrom(tile, DiagdirBetweenTiles(queue[parents[i]], tile)) : ROAD_ALL;
		for (DiagDirection dir : EnumRange(DiagDirection::End)) {
			if (carriageway.Any(DiagDirToRoadBits(dir)) && RoadMeetsNeighbour(tile, dir)) visit(TileAddByDiagDir(tile, dir), dir);
		}
		if (IsTileType(tile, TileType::TunnelBridge) && GetTunnelBridgeTransportType(tile) == TransportType::Road) visit(GetOtherTunnelBridgeEnd(tile), DiagDirection::Invalid);
	}
	const size_t keep = std::min<size_t>(MAIN_ROAD_ENDS, ends.size());
	/* Ties break on the tile index, since growth takes the first end and another order reshapes towns. */
	std::partial_sort(ends.begin(), ends.begin() + keep, ends.end(), [&queue](const auto &a, const auto &b) {
		return std::pair(a.first, queue[a.second]) < std::pair(b.first, queue[b.second]);
	});
	std::vector<MainRoadEnd> result;
	for (size_t i = 0; i < keep; i++) {
		const size_t at = ends[i].second;
		result.push_back(MainRoadEnd{queue[at], MainRoadPathBack(queue, parents, at).first});
	}
	return result;
}

/** Directions a main road from @p from toward @p to tries, best first. It keeps its heading until the other way is twice as far, so it runs in long straights. */
static std::vector<DiagDirection> MainRoadHeadings(TileIndex from, TileIndex to)
{
	const int dx = static_cast<int>(TileX(to)) - static_cast<int>(TileX(from));
	const int dy = static_cast<int>(TileY(to)) - static_cast<int>(TileY(from));
	const DiagDirection along_x = dx > 0 ? DiagDirection::SW : DiagDirection::NE;
	const DiagDirection along_y = dy > 0 ? DiagDirection::SE : DiagDirection::NW;
	DiagDirection heading = DiagDirection::Invalid;
	uint joined = 0;
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		if (!RoadMeetsNeighbour(from, dir)) continue;
		joined++;
		heading = ReverseDiagDir(dir);
	}
	const int far_x = std::abs(dx);
	const int far_y = std::abs(dy);
	bool x_first = far_x >= far_y;
	if (joined == 1 && heading == along_x && far_x > 0 && far_y <= 2 * far_x) x_first = true;
	if (joined == 1 && heading == along_y && far_y > 0 && far_x <= 2 * far_y) x_first = false;
	std::vector<DiagDirection> headings;
	if (x_first && far_x > 0) headings.push_back(along_x);
	if (far_y > 0) headings.push_back(along_y);
	if (!x_first && far_x > 0) headings.push_back(along_x);
	return headings;
}

/** Now and then lays a tile of a main road toward one of the town's neighbours, ahead of its streets (DESIGN.md Town streets). */
void GrowTownMainRoads(Town *t)
{
	if (!Chance16(1, MAIN_ROAD_ODDS)) return;
	const std::vector<const Town *> neighbours = MainRoadNeighbours(t);
	if (neighbours.empty()) return;
	const Town *to = neighbours[RandomRange(static_cast<uint32_t>(neighbours.size()))];
	for (const MainRoadEnd &end : MainRoadEnds(t, to)) {
		if (end.tile == INVALID_TILE) {
			for (TileIndex tile : end.along) MakeMainRoadTile(tile);
			return;
		}
		for (DiagDirection dir : MainRoadHeadings(end.tile, to->xy)) {
			if (!GrowTownMainRoad(t, end.tile, dir, end.along)) continue;
			for (TileIndex tile : end.along) MakeMainRoadTile(tile);
			return;
		}
	}
}

/** Residents a town needs before it grows satellites. A city needs fewer. */
static constexpr uint SATELLITE_RESIDENTS = 2000;
static constexpr uint SATELLITE_CITY_RESIDENTS = 1000;
/** Each this many residents let a town keep one more satellite, up to SATELLITE_MAX. */
static constexpr uint SATELLITE_RESIDENTS_EACH = 4000;
static constexpr uint SATELLITE_MAX = 4;
/** One in this many growth steps of a town with room for a satellite looks for a site. */
static constexpr uint SATELLITE_SEARCH_ODDS = 32;
/** Growth steps in SATELLITE_SEARCH_ODDS that look for a site by the stations of a company the town likes. */
static constexpr uint SATELLITE_LIKED_SEARCHES = 2;
/** One in this many growth steps of a town with satellites grows one of them. */
static constexpr uint SATELLITE_GROWTH_ODDS = 4;
/** One in this many growth steps grows a satellite while the town owes a paid district homes (DESIGN.md Council sponsor sites). */
static constexpr uint SATELLITE_PUSHED_GROWTH_ODDS = 2;
/** Spreads (squared distance per house, in sixteenths, as in TownPlotChance) between which a satellite starts, past the town's thinning and not too far out. */
static constexpr uint SATELLITE_NEAR_SPREAD = 24;
static constexpr uint SATELLITE_FAR_SPREAD = 64;
/** A satellite starts past walking range from the centre, so its people need a ride into town. */
static constexpr uint SATELLITE_MIN_DISTANCE = 16;
static constexpr uint SATELLITE_SPACING = 12;
/** Tiles a satellite keeps from the map's edge, since growth scans a few tiles around its centre unchecked. */
static constexpr uint SATELLITE_EDGE_DISTANCE = 4;
/** Growth steps in a row without a new house before a satellite gives up its place, so a boxed-in one does not hold it for good. */
static constexpr uint SATELLITE_IDLE_STEPS = 32;
/** Links followed out from the stations near a town when looking for a station to start a satellite at. */
static constexpr uint SATELLITE_LINE_HOPS = 4;
/** Diameter of the square searched around a site for a road to grow from. */
static constexpr uint SATELLITE_ROAD_SEARCH = 7;

/** How many satellites a town may keep. Only cities and big towns grow them. */
uint TownSatelliteRoom(const Town *t)
{
	const uint residents = t->cache.population;
	if (residents < (t->larger_town ? SATELLITE_CITY_RESIDENTS : SATELLITE_RESIDENTS)) return 0;
	return std::min(SATELLITE_MAX, 1 + residents / SATELLITE_RESIDENTS_EACH);
}

/** Squared distances from a town's centre between which a satellite may start. */
struct SatelliteBand {
	uint close_by;
	uint distant;
};

static SatelliteBand GetSatelliteBand(const Town *t)
{
	const uint houses = t->cache.num_houses;
	const uint close_by = std::max(houses * SATELLITE_NEAR_SPREAD / 16, SATELLITE_MIN_DISTANCE * SATELLITE_MIN_DISTANCE);
	const uint distant = std::max(houses * SATELLITE_FAR_SPREAD / 16, close_by * 2);
	return {close_by, distant};
}

static bool IsSatelliteSite(const Town *t, TileIndex tile, const SatelliteBand &band)
{
	if (DistanceFromEdge(tile) < SATELLITE_EDGE_DISTANCE) return false;
	const uint distance = DistanceSquare(tile, t->xy);
	if (distance < band.close_by || distance > band.distant) return false;
	if (ClosestTownFromTile(tile, UINT_MAX) != t) return false;
	/* A running district stays clear: its review finds its satellite by centre tile, so a new one there would read as the district. */
	const TileIndex district = CouncilPushedDistrict(t->index);
	if (district != INVALID_TILE && DistanceSquare(tile, district) < SATELLITE_SPACING * SATELLITE_SPACING) return false;
	return std::ranges::none_of(t->satellites, [&](const TownSatellite &satellite) {
		return DistanceSquare(tile, satellite.xy) < SATELLITE_SPACING * SATELLITE_SPACING;
	});
}

/** Whether a satellite of @p t may start at @p tile: in its band, nearest to it, clear of its other satellites. */
bool IsTownSatelliteSite(const Town *t, TileIndex tile)
{
	return IsSatelliteSite(t, tile, GetSatelliteBand(t));
}

/** The nearest road around @p site the town can grow from, or INVALID_TILE. */
static TileIndex FindSatelliteRoad(const Town *t, TileIndex site)
{
	for (TileIndex tile : SpiralTileSequence(site, SATELLITE_ROAD_SEARCH)) {
		if (IsTownGrowthRoad(t, tile)) return tile;
	}
	return INVALID_TILE;
}

/** Whether a link for @p cargo leaves @p st in the live link graph, so a line runs from it. */
static bool HasPassengerLinkOut(const Station *st, CargoType cargo)
{
	const GoodsEntry &ge = st->goods[cargo];
	const LinkGraph *lg = LinkGraph::GetIfValid(ge.link_graph);
	if (lg == nullptr) return false;
	bool found = false;
	lg->IterateEdgesFromNode(ge.node, [&](NodeID, NodeID, LinkGraph::ConstEdge) { found = true; });
	return found;
}

/** Companies @p t lists and rates Excellent or better that run a passenger line from a station near it, whose stations its satellite search tries first (DESIGN.md Company ratings). */
CompanyMask TownLikedLines(const Town *t)
{
	CompanyMask liked;
	const CargoType cargo = PeepCargo();
	if (!IsValidCargoType(cargo)) return liked;
	for (const Station *st : t->stations_near) {
		if (!Company::IsValidID(st->owner) || liked.Test(st->owner)) continue;
		if (!t->have_ratings.Test(st->owner) || t->ratings[st->owner] <= RATING_VERYGOOD) continue;
		if (HasPassengerLinkOut(st, cargo)) liked.Set(st->owner);
	}
	return liked;
}

/** Stations on passenger lines out of the town, up to SATELLITE_LINE_HOPS links from a station near it. With @p lines given, only those companies' stations, near and along. */
static std::vector<const Station *> FindTownLineStations(const Town *t, CompanyMask lines = {})
{
	std::vector<const Station *> reached;
	const CargoType cargo = PeepCargo();
	if (!IsValidCargoType(cargo)) return reached;

	const auto follows = [&](const Station *st) { return lines.None() || (Company::IsValidID(st->owner) && lines.Test(st->owner)); };
	btree::btree_set<StationID> seen;
	std::vector<const Station *> frontier;
	for (const Station *st : t->stations_near) {
		if (!follows(st)) continue;
		seen.insert(st->index);
		frontier.push_back(st);
	}
	for (uint hop = 0; hop < SATELLITE_LINE_HOPS && !frontier.empty(); hop++) {
		std::vector<const Station *> next;
		for (const Station *st : frontier) {
			const GoodsEntry &ge = st->goods[cargo];
			const LinkGraph *lg = LinkGraph::GetIfValid(ge.link_graph);
			if (lg == nullptr) continue;
			lg->IterateEdgesFromNode(ge.node, [&](NodeID, NodeID to, LinkGraph::ConstEdge) {
				const Station *to_station = Station::GetIfValid((*lg)[to].Station());
				if (to_station == nullptr || !follows(to_station) || !seen.insert(to_station->index).second) return;
				next.push_back(to_station);
				reached.push_back(to_station);
			});
		}
		frontier = std::move(next);
	}
	return reached;
}

/** Roads out in the satellite band the town could grow a satellite from. */
static std::vector<TileIndex> FindSatelliteRoadSites(const Town *t, const SatelliteBand &band)
{
	std::vector<TileIndex> sites;
	OrthogonalTileArea area(t->xy, 1, 1);
	area.Expand(IntSqrt(band.distant) + 1);
	for (TileIndex tile : area) {
		if (!IsTileType(tile, TileType::Road) || !IsTownGrowthRoad(t, tile)) continue;
		if (IsSatelliteSite(t, tile, band)) sites.push_back(tile);
	}
	return sites;
}

/** Roads out in the satellite band of @p t a satellite could grow from now, for the test console to put a district's stop on. */
std::vector<TileIndex> TownSatelliteRoadSites(const Town *t)
{
	return FindSatelliteRoadSites(t, GetSatelliteBand(t));
}

/** The centre a satellite of @p t by @p st takes: the nearest road the town can grow from, else the station, when that is a site in @p band, else INVALID_TILE. */
static TileIndex SatelliteCentreBy(const Town *t, const Station *st, const SatelliteBand &band)
{
	const TileIndex road = FindSatelliteRoad(t, st->xy);
	const TileIndex centre = road != INVALID_TILE ? road : st->xy;
	return IsSatelliteSite(t, centre, band) ? centre : INVALID_TILE;
}

/**
 * The stations a satellite search of @p t goes by, each with the centre it offers, INVALID_TILE where that spot is no satellite site.
 * Only the lines of the companies in @p lines count, every company's when it is empty.
 */
std::vector<std::pair<const Station *, TileIndex>> SatelliteStationSites(const Town *t, CompanyMask lines)
{
	const SatelliteBand band = GetSatelliteBand(t);
	std::vector<std::pair<const Station *, TileIndex>> sites;
	for (const Station *st : FindTownLineStations(t, lines)) sites.emplace_back(st, SatelliteCentreBy(t, st, band));
	return sites;
}

/** The satellite sites by stations on the lines of the companies in @p lines, every company's when it is empty. */
static std::vector<TileIndex> FindSatelliteStationSites(const Town *t, CompanyMask lines)
{
	std::vector<TileIndex> centres;
	for (const auto &[st, centre] : SatelliteStationSites(t, lines)) {
		if (centre != INVALID_TILE) centres.push_back(centre);
	}
	return centres;
}

/** The centre of a district a company pays @p t to grow by @p st, where the town's own satellite search would put it, else INVALID_TILE. */
TileIndex TownDistrictCentre(const Town *t, const Station *st)
{
	return SatelliteCentreBy(t, st, GetSatelliteBand(t));
}

/** Whether the growth of @p t reaches a satellite at @p centre, where it merges into the town. */
static bool TownReachesSatellite(const Town *t, TileIndex centre)
{
	return PlotChanceAround(t->xy, t->cache.num_houses, centre) > PLOT_CHANCE_EDGE;
}

/** Plants a paid district's satellite at @p centre, beyond the town's room for satellites of its own. */
void PlantTownDistrict(Town *t, TileIndex centre)
{
	t->satellites.push_back({centre, 0, 0});
}

/** The satellite of @p t the council pushes for a paid district, while it holds fewer homes than promised, else nullptr. */
static TownSatellite *PushedSatellite(Town *t)
{
	const TileIndex centre = CouncilPushedDistrict(t->index);
	if (centre == INVALID_TILE) return nullptr;
	const auto it = std::ranges::find(t->satellites, centre, &TownSatellite::xy);
	if (it == t->satellites.end() || it->houses >= COUNCIL_DISTRICT_HOMES) return nullptr;
	return &*it;
}

/** Satellites of @p t that count against its room: a paid district's while its clock runs does not. */
static size_t SatellitesInRoom(const Town *t)
{
	const TileIndex centre = CouncilPushedDistrict(t->index);
	const size_t paid = centre != INVALID_TILE ? std::ranges::count(t->satellites, centre, &TownSatellite::xy) : 0;
	return t->satellites.size() - paid;
}

static void StartTownSatellite(Town *t, const std::vector<TileIndex> &centres)
{
	t->satellites.push_back({centres[RandomRange(static_cast<uint32_t>(centres.size()))], 0, 0});
}

/**
 * Now and then a city or big town with room for another satellite starts one past its edge.
 * It starts at a station on a passenger line out of the town when there is one, else on a road out in the country.
 * A town that rates a company with a line there Excellent or better looks twice as often at that company's stations first, and searches as before when they offer no site (DESIGN.md Company ratings).
 * A satellite the town's own growth has reached merges back into the town.
 */
void TryPlantTownSatellite(Town *t)
{
	const TileIndex district = CouncilPushedDistrict(t->index);
	std::erase_if(t->satellites, [&](const TownSatellite &satellite) {
		if (!TownReachesSatellite(t, satellite.xy)) return false;
		if (satellite.xy == district) NoteDistrictSatelliteGone(t->index, COUNCIL_DISTRICT_HOMES);
		return true;
	});
	if (SatellitesInRoom(t) >= TownSatelliteRoom(t)) return;
	const CompanyMask liked = TownLikedLines(t);
	_peep_trip_stats.satellite_steps[liked.Any()]++;
	/* One draw a step. The search by any station takes the lower half of the liked lines' share, so where those offer no site the town searches as it would without them. */
	const uint32_t draw = Random();
	if (liked.Any() && Chance16I(SATELLITE_LIKED_SEARCHES, SATELLITE_SEARCH_ODDS, draw)) {
		_peep_trip_stats.satellite_liked_looks++;
		const std::vector<TileIndex> liked_centres = FindSatelliteStationSites(t, liked);
		if (!liked_centres.empty()) {
			StartTownSatellite(t, liked_centres);
			_peep_trip_stats.satellites_liked++;
			return;
		}
	}
	if (!Chance16I(1, SATELLITE_SEARCH_ODDS, draw)) return;
	_peep_trip_stats.satellite_searches[liked.Any()]++;

	std::vector<TileIndex> centres = FindSatelliteStationSites(t, {});
	const bool by_station = !centres.empty();
	if (!by_station) centres = FindSatelliteRoadSites(t, GetSatelliteBand(t));
	if (centres.empty()) return;

	StartTownSatellite(t, centres);
	_peep_trip_stats.satellites_started[liked.Any()][by_station]++;
}

/**
 * Where this growth step of @p t builds, from one draw: a satellite as often as before, twice as often while a paid district is short of its homes, and
 * with @p may_send from #SLEEPER_STEP_RESIDENTS 1 step in 8 in a sleeper town.
 */
TownGrowthPlace DrawTownGrowthPlace(Town *t, bool may_send)
{
	const bool sends = may_send && t->cache.population >= SLEEPER_STEP_RESIDENTS;
	if (t->satellites.empty() && !sends) return TownGrowthPlace::Home;
	const uint32_t draw = Random();
	if (!t->satellites.empty() && Chance16I(1, PushedSatellite(t) != nullptr ? SATELLITE_PUSHED_GROWTH_ODDS : SATELLITE_GROWTH_ODDS, draw)) return TownGrowthPlace::Satellite;
	/* The sleeper's eighth lies past the half a pushed district's satellite takes, so the two never share a draw. */
	static_assert(SATELLITE_PUSHED_GROWTH_ODDS >= 2 && SATELLITE_GROWTH_ODDS >= 2);
	if (sends && GB(draw, 13, 3) == 4) return TownGrowthPlace::Sleeper;
	return TownGrowthPlace::Home;
}

/**
 * Grow @p t from one of its satellites: a paid district short of its homes, else one drawn at random.
 * One that built nothing for SATELLITE_IDLE_STEPS steps running gives up its place, a paid district too, which then pays back for its homes short.
 */
bool GrowTownSatellite(Town *t, TownExpandModes modes)
{
	TownSatellite *pushed = PushedSatellite(t);
	const size_t pick = pushed != nullptr ? static_cast<size_t>(pushed - t->satellites.data()) : RandomRange(static_cast<uint32_t>(t->satellites.size()));
	TownSatellite &satellite = t->satellites[pick];
	const uint houses_before = t->cache.num_houses;
	const bool grown = GrowTownFrom(t, satellite.xy, SatelliteHouses(satellite), modes);
	if (t->cache.num_houses > houses_before) {
		satellite.houses = ClampTo<uint16_t>(satellite.houses + t->cache.num_houses - houses_before);
		satellite.idle_steps = 0;
		GrowSatelliteDistrict(t, satellite);
	} else if (++satellite.idle_steps >= SATELLITE_IDLE_STEPS) {
		if (CouncilPushedDistrict(t->index) == satellite.xy) NoteDistrictSatelliteGone(t->index, satellite.houses);
		t->satellites.erase(t->satellites.begin() + pick);
	}
	return grown;
}

/** Residents a town needs before it founds hamlets. A hamlet that grows past them no longer counts against its founder. */
static constexpr uint HAMLET_RESIDENTS = 1000;
/** Each this many residents let a town keep one more small hamlet, up to HAMLET_MAX. */
static constexpr uint HAMLET_RESIDENTS_EACH = 4000;
static constexpr uint HAMLET_MAX = 4;
/** One in this many growth steps of a town past HAMLET_RESIDENTS looks for a site. */
static constexpr uint HAMLET_SEARCH_ODDS = 64;
/** A hamlet starts past the town's satellite band, up to this many times the band's outer distance from the centre. */
static constexpr uint HAMLET_REACH = 2;
/** Diameter of the square searched around a station for a hamlet's centre, inside the station's catchment. */
static constexpr uint HAMLET_STATION_SEARCH = 7;
/** One in this many hamlets takes its founder's Bugos name with Pueblo or Costa, when that name allows it (DESIGN.md Town names). */
static constexpr uint HAMLET_SIBLING_NAME_ODDS = 2;

static bool HasHamletRoom(const Town *t)
{
	const uint residents = t->cache.population;
	const uint room = std::min(HAMLET_MAX, 1 + residents / HAMLET_RESIDENTS_EACH);
	uint small = 0;
	for (const Town *hamlet : Town::Iterate()) {
		if (hamlet->founder == t->index && hamlet->cache.population < HAMLET_RESIDENTS) small++;
	}
	return small < room;
}

/** What a hamlet site check needs to know about the founding town and the towns around it. */
struct HamletSearch {
	const Town *town;
	SatelliteBand band;
	uint reach; ///< Distance from the town's centre past which no hamlet starts.
	std::vector<const Town *> neighbours; ///< Towns whose built-up area or satellites can reach the hamlet band.
};

static HamletSearch StartHamletSearch(const Town *t)
{
	const SatelliteBand band = GetSatelliteBand(t);
	const uint reach = IntSqrt(band.distant) * HAMLET_REACH + 1;
	const uint spacing = _settings_game.economy.town_min_distance;
	auto comes_near = [&](TileIndex centre, uint houses) {
		const uint built = TownThinRadius(houses);
		const uint close_by = reach + std::max(built, spacing);
		return DistanceSquare(centre, t->xy) <= close_by * close_by;
	};
	std::vector<const Town *> neighbours;
	for (const Town *other : Town::Iterate()) {
		const bool satellite_near = std::ranges::any_of(other->satellites, [&](const TownSatellite &satellite) {
			return comes_near(satellite.xy, SatelliteHouses(satellite));
		});
		if (satellite_near || comes_near(other->xy, other->cache.num_houses)) neighbours.push_back(other);
	}
	return {t, band, reach, std::move(neighbours)};
}

/** A spot out in the country past the town's satellites, clear of every town's built-up area and satellites, where a town can be placed. */
static bool IsHamletSite(const HamletSearch &search, TileIndex tile)
{
	const uint distance = DistanceSquare(tile, search.town->xy);
	if (distance <= search.band.distant || distance > search.band.distant * HAMLET_REACH * HAMLET_REACH) return false;
	if (!IsTileAlignedToGrid(tile, search.town->layout)) return false;
	if (TownCanBePlacedHere(tile, false, true).Failed()) return false;
	for (const Town *other : search.neighbours) {
		if (TownPlotChance(other, tile) > PLOT_CHANCE_EDGE) return false;
		for (const TownSatellite &satellite : other->satellites) {
			if (DistanceManhattan(tile, satellite.xy) < _settings_game.economy.town_min_distance) return false;
		}
	}
	return true;
}

/** Hamlet sites near stations on passenger lines out of the town, at most one per station. */
static std::vector<TileIndex> FindHamletStationSites(const HamletSearch &search)
{
	std::vector<TileIndex> sites;
	for (const Station *st : FindTownLineStations(search.town)) {
		for (TileIndex tile : SpiralTileSequence(st->xy, HAMLET_STATION_SEARCH)) {
			if (!IsHamletSite(search, tile)) continue;
			sites.push_back(tile);
			break;
		}
	}
	return sites;
}

static bool IsBesideRoad(TileIndex tile)
{
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		const TileIndexDiffC offset = TileIndexDiffCByDiagDir(dir);
		const TileIndex next = TileAddWrap(tile, offset.x, offset.y);
		if (next == INVALID_TILE || !IsTileType(next, TileType::Road) || IsRoadDepot(next)) continue;
		if (HasTileRoadType(next, RoadTramType::Road)) return true;
	}
	return false;
}

/** Hamlet sites beside roads out in the country. */
static std::vector<TileIndex> FindHamletRoadSites(const HamletSearch &search)
{
	std::vector<TileIndex> sites;
	OrthogonalTileArea area(search.town->xy, 1, 1);
	area.Expand(search.reach);
	for (TileIndex tile : area) {
		if (!IsTownOpenLand(tile)) continue;
		if (!IsBesideRoad(tile)) continue;
		if (IsHamletSite(search, tile)) sites.push_back(tile);
	}
	return sites;
}

/**
 * Now and then a town past HAMLET_RESIDENTS founds a hamlet, a small town of its own past its satellites.
 * It starts at a station on a passenger line out of the town when there is one, else beside a road out in the country.
 */
void TryFoundHamlet(Town *t)
{
	if (!_settings_game.economy.town_hamlets || t->cache.population < HAMLET_RESIDENTS) return;
	if (!Chance16(1, HAMLET_SEARCH_ODDS)) return;
	if (!HasHamletRoom(t)) return;
	FoundHamlet(t);
}

/** Founds a hamlet of @p t at a site its search finds. Skips the odds and size checks of TryFoundHamlet, so a test can call it directly. */
Town *FoundHamlet(Town *t)
{
	if (!Town::CanAllocateItem()) return nullptr;

	const HamletSearch search = StartHamletSearch(t);
	std::vector<TileIndex> sites = FindHamletStationSites(search);
	if (sites.empty()) sites = FindHamletRoadSites(search);
	if (sites.empty()) return nullptr;
	const TileIndex site = sites[RandomRange(static_cast<uint32_t>(sites.size()))];

	const uint8_t tags = PeepTileTags(site);
	const bool coastal = (tags & PEEP_TOWN_COAST) != 0;
	const TownNameSite name_site = coastal ? TownNameSite::Coast : (tags & PEEP_TOWN_MOUNTAIN) ? TownNameSite::Valley : TownNameSite::Land;
	uint32_t townnameparts;
	const bool sibling = Chance16(1, HAMLET_SIBLING_NAME_ODDS) && GenerateBugosSiblingTownName(t, coastal, &townnameparts);
	if (!sibling && !GenerateTownName(_random, &townnameparts, nullptr, name_site)) return nullptr;

	/* A hamlet that built no homes stays, as a town founded by hand does. Deleting it mid-game can fail on company roads it joined. */
	Town *hamlet = FoundHamletTown(site, townnameparts, t->layout, t->index);
	if (TakePeopleNewsSlot(t, PeopleNews::Hamlet)) {
		AddTileNewsItem(GetEncodedString(STR_NEWS_PEOPLE_HAMLET_FOUNDED, t->index, hamlet->index), NewsType::People, hamlet->xy);
	}
	AI::BroadcastNewEvent(new ScriptEventTownFounded(hamlet->index));
	Game::NewEvent(new ScriptEventTownFounded(hamlet->index));
	return hamlet;
}

/** How far from a ranked spot a store can stand, in tiles each way. */
static constexpr int STORE_SITE_RADIUS = 4;
/** How far from the best spot a store looks for free land before it stands over homes, in tiles each way, so the homes around the spot can still shop there. */
static constexpr int STORE_FREE_LAND_RADIUS = PEEP_SHOP_RANGE_TILES / 2;
/** Ranked spots a town tries before it gives up on a store for the month. */
static constexpr uint STORE_SITE_TRIES = 8;
/** Homes scored as spots, so the ranking stays cheap in a big city. */
static constexpr size_t STORE_SITE_CANDIDATES = 256;

/** A town's homes and stores, read from the map around its centre and satellites and from its industries. */
struct TownStoreMap {
	std::vector<std::pair<TileIndex, uint>> homes; ///< North tile and residents.
	std::array<std::vector<TileIndex>, to_underlying(PeepStoreKind::End)> stores; ///< North tiles by kind.
};

/** Tiles that hold nearly all of a town's houses: around its centre and each satellite, half again past where their plots thin out. */
static OrthogonalTileArea TownHouseArea(const Town *t)
{
	auto around = [](TileIndex centre, uint houses) {
		const uint thin = TownThinRadius(houses);
		return OrthogonalTileArea(centre, 1, 1).Expand(thin * 3 / 2);
	};
	OrthogonalTileArea area = around(t->xy, t->cache.num_houses);
	for (const TownSatellite &satellite : t->satellites) {
		const OrthogonalTileArea suburb = around(satellite.xy, SatelliteHouses(satellite));
		area.Add(suburb.tile);
		area.Add(TileXY(TileX(suburb.tile) + suburb.w - 1, TileY(suburb.tile) + suburb.h - 1));
	}
	return area;
}

static TownStoreMap ScanTownStores(const Town *t)
{
	TownStoreMap map;
	for (TileIndex tile : TownHouseArea(t)) {
		if (!IsTileType(tile, TileType::House) || GetTownIndex(tile) != t->index) continue;
		const HouseSpec *hs = HouseSpec::Get(GetHouseType(tile));
		if (!hs->building_flags.Any(BUILDING_HAS_1_TILE)) continue;
		if (const uint residents = PeepHousePopulation(tile, hs); residents > 0) map.homes.emplace_back(tile, residents);
	}
	for (const IndustryLocationCacheEntry &entry : t->industry_cache) {
		for (PeepStoreKind kind : PeepStoreKindsOf(entry.type).IterateSetBits()) map.stores[to_underlying(kind)].push_back(entry.tile);
	}
	return map;
}

/** The best of @p scored spots, by gain, each clear of the better ones, so a cluster with no room for a store takes one try, not all of them. */
static std::vector<TileIndex> SpreadSpots(std::vector<std::pair<uint64_t, TileIndex>> &scored)
{
	std::ranges::sort(scored, [](const auto &a, const auto &b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
	std::vector<TileIndex> spots;
	for (const auto &[gain, spot] : scored) {
		if (spots.size() == STORE_SITE_TRIES) break;
		const bool near_better = std::ranges::any_of(spots, [&](TileIndex better) { return DistanceMax(better, spot) <= static_cast<uint>(STORE_SITE_RADIUS); });
		if (!near_better) spots.push_back(spot);
	}
	return spots;
}

/** Spots for a new store of @p kind, best first: homes where a store brings the most residents closer to one of its kind, counting only distance within the shopping range. */
static std::vector<TileIndex> RankStoreSpots(const TownStoreMap &map, PeepStoreKind kind)
{
	const std::vector<TileIndex> &stores = map.stores[to_underlying(kind)];
	std::vector<uint> reach;
	reach.reserve(map.homes.size());
	for (const auto &[home, residents] : map.homes) {
		uint nearest = PEEP_SHOP_RANGE_TILES;
		for (TileIndex store : stores) nearest = std::min(nearest, DistanceManhattan(home, store));
		reach.push_back(nearest);
	}

	const size_t stride = std::max<size_t>(1, (map.homes.size() + STORE_SITE_CANDIDATES - 1) / STORE_SITE_CANDIDATES);
	std::vector<std::pair<uint64_t, TileIndex>> scored;
	for (size_t candidate = 0; candidate < map.homes.size(); candidate += stride) {
		const TileIndex spot = map.homes[candidate].first;
		uint64_t gain = 0;
		for (size_t i = 0; i < map.homes.size(); i++) {
			const uint distance = DistanceManhattan(map.homes[i].first, spot);
			if (distance < reach[i]) gain += static_cast<uint64_t>(reach[i] - distance) * map.homes[i].second;
		}
		if (gain > 0) scored.emplace_back(gain, spot);
	}
	return SpreadSpots(scored);
}

/**
 * Spots for a grocery serving @p distant, the homes past the shopping walk from every grocery, best first: the far homes with the most far residents living within a walk of them.
 * Only spots that reach half as many as the best, so a few outlying homes with a garden beside them never take the grocery from a built-up cluster.
 */
static std::vector<TileIndex> RankWalkSpots(std::span<const std::pair<TileIndex, uint>> distant)
{
	const size_t stride = std::max<size_t>(1, (distant.size() + STORE_SITE_CANDIDATES - 1) / STORE_SITE_CANDIDATES);
	std::vector<std::pair<uint64_t, TileIndex>> scored;
	uint64_t best = 0;
	for (size_t candidate = 0; candidate < distant.size(); candidate += stride) {
		const TileIndex spot = distant[candidate].first;
		uint64_t gain = 0;
		for (const auto &[home, residents] : distant) {
			if (PlaceWalks(WalkPairSite::StoreSpots, home, spot, SHOP_WALK_TILES)) gain += residents;
		}
		scored.emplace_back(gain, spot);
		best = std::max(best, gain);
	}
	std::erase_if(scored, [&](const auto &entry) { return entry.first * 2 < best; });
	return SpreadSpots(scored);
}

std::vector<TileIndexDiffC> SquareOffsetsNearestFirst(int radius)
{
	std::vector<TileIndexDiffC> offsets;
	for (int y = -radius; y <= radius; y++) {
		for (int x = -radius; x <= radius; x++) offsets.push_back({static_cast<int16_t>(x), static_cast<int16_t>(y)});
	}
	std::ranges::stable_sort(offsets, {}, [](const TileIndexDiffC &d) { return std::abs(d.x) + std::abs(d.y); });
	return offsets;
}

/** Offsets within STORE_FREE_LAND_RADIUS of a spot, nearest first. */
static const std::vector<TileIndexDiffC> &StoreSiteOffsets()
{
	static const std::vector<TileIndexDiffC> offsets = SquareOffsetsNearestFirst(STORE_FREE_LAND_RADIUS);
	return offsets;
}

/** Whether @p area borders a road of town @p t, so a store far from the town's spots still stands in that town. */
static bool IsNextToTownRoad(const Town *t, const TileArea &area)
{
	for (TileIndex tile : area) {
		for (DiagDirection dir : EnumRange(DiagDirection::End)) {
			const TileIndex next = TileAddByDiagDir(tile, dir);
			if (IsValidTile(next) && !area.Contains(next) && IsNormalRoadTile(next) && GetTownIndex(next) == t->index) return true;
		}
	}
	return false;
}

/** The town whose own road, one the town built, borders @p area, where a player can found a store. Of several, the one whose centre is nearest. nullptr for none. */
Town *PeepStoreTownBeside(const OrthogonalTileArea &area)
{
	Town *best = nullptr;
	uint best_distance = UINT_MAX;
	for (TileIndex tile : area) {
		for (DiagDirection dir : EnumRange(DiagDirection::End)) {
			const TileIndex next = TileAddByDiagDir(tile, dir);
			if (!IsValidTile(next) || area.Contains(next) || !IsNormalRoadTile(next) || !HasTownOwnedRoad(next)) continue;
			Town *town = Town::GetByTile(next);
			const uint distance = DistanceManhattan(area.tile, town->xy);
			if (distance > best_distance || (distance == best_distance && town->index > best->index)) continue;
			best = town;
			best_distance = distance;
		}
	}
	return best;
}

/** Whether @p hs is a plain home or workplace, which a town can pull down for a store or a footpath: no church, stadium, park or hotel. */
static bool IsPlainHouse(const HouseSpec *hs)
{
	const TownSights sights = HouseSights(hs);
	if (sights.parks > 0 || sights.stadiums > 0 || sights.hotel_beds > 0) return false;
	return !hs->building_flags.Any({BuildingFlag::IsChurch, BuildingFlag::IsStadium});
}

/** People a store built on @p area pushes out, or nothing when a building there cannot make way: anything but a plain home or workplace, or one the town cannot pull down. */
static std::optional<uint> PeopleInTheWay(const TileArea &area)
{
	uint people = 0;
	std::vector<TileIndex> counted;
	for (TileIndex tile : area) {
		if (!IsTileType(tile, TileType::House)) continue;
		HouseID house = GetHouseType(tile);
		const TileIndex north = tile + GetHouseNorthPart(house);
		if (std::ranges::find(counted, north) != counted.end()) continue;
		counted.push_back(north);

		const HouseSpec *hs = HouseSpec::Get(house);
		if (!IsPlainHouse(hs) || !CanDeleteHouse(north)) return std::nullopt;
		/* Staff past a job cap count too, so pulling down a capped building costs what its size does. */
		people += HousePeople(hs) - HouseResidents(hs) + PeepHousePopulation(north, hs);
	}
	return people;
}

/** Jobs on every tile of the house with north tile @p north, as RegisterHouse lists them one tile at a time. */
static uint32_t HouseJobsAt(TileIndex north)
{
	const HouseID type = GetHouseType(north);
	uint32_t jobs = 0;
	for (uint part = 0; part < HousePartCount(type); part++) jobs += HouseJobs(HouseSpec::Get(type + part));
	return jobs;
}

/** Jobs in town @p t's finished houses on @p area, as PeepJobsByTown counts them. A store built there pulls down all of those houses. */
static uint32_t TownJobsInTheWay(const Town *t, const TileArea &area)
{
	uint32_t jobs = 0;
	std::vector<TileIndex> counted;
	for (TileIndex tile : area) {
		if (!IsTileType(tile, TileType::House) || GetTownIndex(tile) != t->index || !IsHouseCompleted(tile)) continue;
		HouseID house = GetHouseType(tile);
		const TileIndex north = tile + GetHouseNorthPart(house);
		if (std::ranges::find(counted, north) != counted.end()) continue;
		counted.push_back(north);
		jobs += HouseJobsAt(north);
	}
	return jobs;
}

/** Town halls and offices stand nearest the centre, so a town's office jobs sit downtown (DESIGN.md Civic buildings and offices). */
static constexpr PeepStoreKinds DOWNTOWN_KINDS{PeepStoreKind::TownHall, PeepStoreKind::Offices};

/** Whether a town hall or offices of type @p type on @p area pulls down as many of town @p t's jobs as it holds, which leaves the town no better off. */
static bool PullsDownItsJobs(const Town *t, IndustryType type, const TileArea &area)
{
	return TownJobsInTheWay(t, area) >= *PeepStoreJobs(type);
}

/** The size of the one layout of store type @p type. */
static std::pair<uint, uint> StoreSize(IndustryType type)
{
	uint w = 1;
	uint h = 1;
	for (const IndustryTileLayoutTile &part : GetIndustrySpec(type)->layouts.front()) {
		w = std::max<uint>(w, part.ti.x + 1);
		h = std::max<uint>(h, part.ti.y + 1);
	}
	return {w, h};
}

/** Whether a store on @p area brings any of @p homes within the shopping walk of its work tile, the tile nearest its middle. */
static bool BringsWithinWalk(const TileArea &area, std::span<const std::pair<TileIndex, uint>> homes)
{
	const TileIndex middle = TileXY(TileX(area.tile) + area.w / 2, TileY(area.tile) + area.h / 2);
	return std::ranges::any_of(homes, [&](const auto &home) { return PlaceWalks(WalkPairSite::StoreSite, home.first, middle, SHOP_WALK_TILES); });
}

/** The @p w by @p h area at @p offset from @p spot, or nothing when it runs off the map's inner edge. */
static std::optional<TileArea> StoreSiteArea(TileIndex spot, TileIndexDiffC offset, uint w, uint h)
{
	const int x = static_cast<int>(TileX(spot)) + offset.x;
	const int y = static_cast<int>(TileY(spot)) + offset.y;
	if (x < 1 || y < 1 || x + w > Map::MaxX() || y + h > Map::MaxY()) return std::nullopt;
	return TileArea(TileXY(x, y), w, h);
}

/** Whether town @p t's layout and the land let a store stand on @p area by a town road, and the store takes no back house's last way in (DESIGN.md Stranded houses). */
static bool StoreSiteFits(Town *t, const TileArea &area, CanBuildHouseHereFlags flags)
{
	TownExpandModes modes{TownExpandMode::Buildings};
	if (t->GetAllowBuildRoads()) modes.Set(TownExpandMode::Roads);
	if (!TownLayoutAllowsHouseHere(t, area, modes) || !IsNextToTownRoad(t, area)) return false;
	if (CanBuildHouseHere(area, t->index, GetTileMaxZ(area.tile), flags).Failed()) return false;
	return PlotKeepsNeighbourWaysIn(area, TileArea{});
}

/** Whether a road tile, or a drive-through stop on one, lies within 1 of both @p area and a store tile within 2 of it, so one bay there reaches both stores. */
bool OnShoppingStreet(const TileArea &area)
{
	TileArea beside = area;
	beside.Expand(1);
	TileArea near = area;
	near.Expand(2);
	for (const TileIndex store_tile : near) {
		if (area.Contains(store_tile) || !IsTileType(store_tile, TileType::Industry) || !IsPeepStoreType(Industry::GetByTile(store_tile)->type)) continue;
		TileArea around_store(store_tile, 1, 1);
		around_store.Expand(1);
		for (const TileIndex road : around_store) {
			if ((IsNormalRoadTile(road) || IsDriveThroughStopTile(road)) && beside.Contains(road)) return true;
		}
	}
	return false;
}

/**
 * Where a store of type @p type fits near @p spot. The site is by a road of the town, allowed by the town's layout and the industry rules, and takes no back
 * house's last way in (DESIGN.md Stranded houses). A site on a shopping street beside another store comes first (DESIGN.md Freight reach of a stop).
 * @param t The town building the store.
 * @param type The store's industry type.
 * @param spot The tile the store should stand nearest to.
 * @param radius How far from @p spot the store can stand, in tiles each way.
 * @param replace Whether the store can stand over homes and workplaces, else only on free land.
 * @param walk_homes Homes the store must bring within the shopping walk, one at least, or none when any site serves.
 * @return The store's north tile, the nearest on free land, or over homes and workplaces the one that pushes out the fewest people, a shopping street first.
 */
static std::optional<TileIndex> FindStoreSite(Town *t, IndustryType type, TileIndex spot, int radius, bool replace, std::span<const std::pair<TileIndex, uint>> walk_homes)
{
	const auto [w, h] = StoreSize(type);
	CanBuildHouseHereFlags flags{};
	if (replace) flags.Set(CanBuildHouseHereFlag::Replace);
	const bool downtown = PeepStoreKindsOf(type).Any(DOWNTOWN_KINDS);

	std::optional<TileIndex> best;
	bool best_on_street = false;
	uint fewest = UINT_MAX;
	for (const TileIndexDiffC &offset : StoreSiteOffsets()) {
		if (std::abs(offset.x) + std::abs(offset.y) > 2 * radius) break;
		if (std::max(std::abs(offset.x), std::abs(offset.y)) > radius) continue;
		const std::optional<TileArea> site = StoreSiteArea(spot, offset, w, h);
		if (!site.has_value()) continue;
		const TileArea &area = *site;
		const TileIndex tile = area.tile;
		/* Once a site is found, only one on the shopping street can beat a site off it. */
		const bool on_street = OnShoppingStreet(area);
		if (best.has_value() && !on_street && (best_on_street || !replace)) continue;
		if (!StoreSiteFits(t, area, flags)) continue;
		if (!walk_homes.empty() && !BringsWithinWalk(area, walk_homes)) continue;

		uint people = 0;
		if (replace) {
			const std::optional<uint> in_the_way = PeopleInTheWay(area);
			if (!in_the_way.has_value()) continue;
			if (best.has_value() && on_street == best_on_street && *in_the_way >= fewest) continue;
			if (downtown && PullsDownItsJobs(t, type, area)) continue;
			people = *in_the_way;
		}
		if (BuildTownStore(t, type, tile, replace, false, {}).Failed()) continue;
		if (!replace && on_street) return tile;
		best = tile;
		best_on_street = on_street;
		fewest = people;
	}
	return best;
}

/**
 * Where a store of type @p type stands for the ranked @p spots: free land near a spot, else free land further from the best one, else over the homes and workplaces near a spot.
 * With @p walk_homes, only a site that brings one of them within the shopping walk.
 * @return The store's north tile and whether it replaces houses.
 */
static std::optional<std::pair<TileIndex, bool>> PlaceStore(Town *t, IndustryType type, std::span<const TileIndex> spots, std::span<const std::pair<TileIndex, uint>> walk_homes = {})
{
	for (TileIndex spot : spots) {
		if (const std::optional<TileIndex> site = FindStoreSite(t, type, spot, STORE_SITE_RADIUS, false, walk_homes)) return std::pair{*site, false};
	}
	if (const std::optional<TileIndex> site = FindStoreSite(t, type, spots.front(), STORE_FREE_LAND_RADIUS, false, walk_homes)) return std::pair{*site, false};
	for (TileIndex spot : spots) {
		if (const std::optional<TileIndex> site = FindStoreSite(t, type, spot, STORE_SITE_RADIUS, true, walk_homes)) return std::pair{*site, true};
	}
	return std::nullopt;
}

std::optional<TileIndex> FindTestStoreSite(Town *t, IndustryType type, TileIndex spot)
{
	return FindStoreSite(t, type, spot, STORE_SITE_RADIUS, false, {});
}

/** A store type that fills @p slot, or IT_INVALID for none. */
static IndustryType PickStoreType(PeepStoreSlot slot)
{
	std::vector<IndustryType> types;
	for (IndustryType type : PeepStoreTypes()) {
		if (PeepStoreFills(type, slot) && IsPeepStoreAvailable(type)) types.push_back(type);
	}
	if (types.empty()) return IT_INVALID;
	return types[RandomRange(static_cast<uint32_t>(types.size()))];
}

/**
 * The site nearest the centre of town @p t, out to STORE_FREE_LAND_RADIUS, for a town hall or offices of type @p type, so a city's offices grow as one cluster
 * outward. Of the sites at one distance, free land comes first, then the plain homes and workplaces that push out the fewest people.
 * @return The store's north tile and whether it replaces houses, or nothing when no site within reach is clear.
 */
static std::optional<std::pair<TileIndex, bool>> PlaceDowntown(Town *t, IndustryType type)
{
	const auto [w, h] = StoreSize(type);
	const int spread = static_cast<int>(w + h) - 2;
	std::optional<std::pair<TileIndex, bool>> best;
	int best_distance = 0;
	uint fewest = UINT_MAX;
	for (const TileIndexDiffC &offset : StoreSiteOffsets()) {
		/* In half tiles from the centre to the store's middle, so a 2x2 store sits as near on the north side as on the south. */
		const int distance = std::abs(2 * offset.x + static_cast<int>(w) - 1) + std::abs(2 * offset.y + static_cast<int>(h) - 1);
		const int distance_floor = 2 * (std::abs(offset.x) + std::abs(offset.y)) - spread;
		if (best.has_value() && distance_floor > best_distance) break;
		if (best.has_value() && distance > best_distance) continue;
		const std::optional<TileArea> site = StoreSiteArea(t->xy, offset, w, h);
		if (!site.has_value()) continue;
		const std::optional<uint> in_the_way = PeopleInTheWay(*site);
		if (!in_the_way.has_value()) continue;
		bool replace = false;
		for (TileIndex tile : *site) replace |= IsTileType(tile, TileType::House);
		if (replace && PullsDownItsJobs(t, type, *site)) continue;
		/* Free land scores below any house, even an empty one. */
		const uint score = replace ? *in_the_way + 1 : 0;
		const bool nearer = !best.has_value() || distance < best_distance;
		if (!nearer && score >= fewest) continue;
		if (!StoreSiteFits(t, *site, CanBuildHouseHereFlag::Replace)) continue;
		if (BuildTownStore(t, type, site->tile, replace, false, {}).Failed()) continue;
		best = std::pair{site->tile, replace};
		best_distance = distance;
		fewest = score;
	}
	return best;
}

/**
 * Starts the store of type @p type that town @p t placed, and counts it.
 * @param t The town.
 * @param type The store's industry type.
 * @param placed Its north tile and whether it replaces houses.
 * @param completed Whether it stands finished at once.
 * @param jobs The town's jobs from PeepJobsByTown, which gain the store's jobs and lose those of the houses it replaces.
 * @return Whether it started.
 */
static bool StartPlacedStore(Town *t, IndustryType type, std::pair<TileIndex, bool> placed, bool completed, uint32_t &jobs)
{
	const auto [site, replace] = placed;
	const auto [w, h] = StoreSize(type);
	const uint32_t jobs_lost = replace ? TownJobsInTheWay(t, TileArea(site, w, h)) : 0;
	if (BuildTownStore(t, type, site, replace, completed, DoCommandFlag::Execute).Failed()) return false;
	if (replace) _peep_trip_stats.stores_replacing++;
	_peep_trip_stats.stores_started++;
	jobs = jobs - std::min(jobs, jobs_lost) + *PeepStoreJobs(type);
	return true;
}

/**
 * Found the store town @p t is most short of, at the spot that brings the most homes nearer a store of its kind (DESIGN.md Town needs).
 * It stands on free land by a road, or over the homes and workplaces there when none is free nearby.
 * @param t The town short of a store.
 * @param completed Whether the store stands finished at once, rather than under construction.
 * @param civic Whether to found a civic building or offices, else a store of the other kinds, since each has its own turn.
 * @param jobs The town's jobs from PeepJobsByTown, which gains the founded store's jobs and loses those of the houses it replaces.
 * @return Whether a store was founded.
 */
static bool BuildDueStore(Town *t, bool completed, bool civic, uint32_t &jobs)
{
	std::vector<PeepStoreSlot> due = PeepStoresDue(t, jobs);
	std::erase_if(due, [&](const PeepStoreSlot &slot) { return PEEP_CIVIC_KINDS.Test(slot.kind) != civic; });
	if (due.empty()) return false;

	AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
	std::optional<TownStoreMap> map;
	bool tried = false;
	for (const PeepStoreSlot &slot : due) {
		const IndustryType type = PickStoreType(slot);
		if (type == IT_INVALID) continue;
		tried = true;
		std::optional<std::pair<TileIndex, bool>> placed;
		if (DOWNTOWN_KINDS.Test(slot.kind)) placed = PlaceDowntown(t, type);
		if (!placed.has_value()) {
			if (!map.has_value()) map = ScanTownStores(t);
			std::vector<TileIndex> spots = RankStoreSpots(*map, slot.kind);
			/* PlaceDowntown already searched round the centre tile. */
			if (spots.empty() && DOWNTOWN_KINDS.Test(slot.kind)) continue;
			if (spots.empty()) spots.push_back(t->xy);
			placed = PlaceStore(t, type, spots);
		}
		if (placed.has_value() && StartPlacedStore(t, type, *placed, completed, jobs)) return true;
	}
	if (tried) _peep_trip_stats.stores_no_site++;
	return false;
}

/**
 * Once #FAR_SHOPPERS_FOR_GROCERY residents of town @p t live past the shopping walk from every grocery, found a grocery where the walk reaches the most of them,
 * whatever the store count says (DESIGN.md Needs loop, Shopping walk). The home step's count says which towns to measure again here.
 * @param jobs The town's jobs from PeepJobsByTown, which gains the grocery's jobs and loses those of the houses it replaces.
 * @return Whether a grocery was founded.
 */
static bool BuildFarGrocery(Town *t, uint32_t &jobs)
{
	if (t->peep_far_shoppers < FAR_SHOPPERS_FOR_GROCERY) return false;
	static std::vector<std::pair<TileIndex, uint>> distant;
	t->peep_far_shoppers = FindFarShoppers(t->index, &distant);
	if (t->peep_far_shoppers < FAR_SHOPPERS_FOR_GROCERY) return false;

	const PeepStoreLook look = t->cache.population < PEEP_TOWN_STEP_RESIDENTS ? PeepStoreLook::Village : PeepStoreLook::Town;
	const IndustryType type = PickStoreType({PeepStoreKind::Grocery, look});
	if (type == IT_INVALID) return false;
	AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
	const std::vector<TileIndex> spots = RankWalkSpots(distant);
	const std::optional<std::pair<TileIndex, bool>> placed = PlaceStore(t, type, spots, distant);
	if (!placed.has_value() || !StartPlacedStore(t, type, *placed, false, jobs)) {
		_peep_trip_stats.far_groceries_no_site++;
		return false;
	}
	_peep_trip_stats.far_groceries++;
	return true;
}

/**
 * Town @p t's monthly store step founds one store at most: one it is due by its residents, or a grocery for its residents past the shopping walk.
 * The two take turns going first by month, so neither keeps the other waiting more than a month. Civic buildings and offices take a turn of their
 * own, so the town founds one of them too and holds no store back.
 * @param t The town.
 * @param jobs The town's jobs from PeepJobsByTown, counted once for every town's step this month.
 */
void BuildMonthlyStore(Town *t, uint32_t &jobs)
{
	const bool far_first = EconTime::CurMonth() % 2 != 0;
	const bool far_built = far_first && BuildFarGrocery(t, jobs);
	if (!far_built && !BuildDueStore(t, false, false, jobs) && !far_first) BuildFarGrocery(t, jobs);
	BuildDueStore(t, false, true, jobs);
}

/** Give each town every store, civic building and office it is due, finished, on the first tick of a new game, a scenario or a save from before peeps. */
void BuildTownStoresAtStart()
{
	std::vector<uint32_t> town_jobs = PeepJobsByTown();
	for (Town *t : Town::Iterate()) {
		uint32_t &jobs = town_jobs[t->index.base()];
		/* Civic buildings make no other store due, so a store search that failed is not run again after them. */
		while (BuildDueStore(t, true, false, jobs)) {}
		while (BuildDueStore(t, true, true, jobs)) {}
	}
}

/** The tile @p i plots along @p line from its first. */
static TileIndex PassagePlot(const WalkPassageLine &line, uint i)
{
	return line.first + i * TileOffsByAxis(line.axis);
}

/**
 * Whether the start pass can take @p tile for a footpath: a finished plain 1x1 house of @p t that the house set lets the town pull down.
 * Not a backyard, which walkers already cross, so a footpath there gains nothing.
 */
static bool IsStartPassagePlot(const Town *t, TileIndex tile)
{
	if (!IsTileType(tile, TileType::House) || GetTownIndex(tile) != t->index || !IsHouseCompleted(tile)) return false;
	if (TownZoneAt(tile) != TownZoneKind::None) return false;
	if (IsPeepBackyardHouse(GetHouseType(tile)) || IsPeepCorridorHouse(tile)) return false;
	const HouseSpec *hs = HouseSpec::Get(GetHouseType(tile));
	return hs->building_flags.Test(BuildingFlag::Size1x1) && IsPlainHouse(hs) && CanDeleteHouse(tile);
}

/** Whether growth can take @p tile beside the plot it builds on: land @p t can build a house on, or a finished 1x1 house of its own past its minimum life. */
static bool IsGrowthPassagePlot(const Town *t, TileIndex tile)
{
	if (TownZoneAt(tile) != TownZoneKind::None || InStationRing(tile)) return false;
	if (IsTownOpenLand(tile)) return CanBuildHouseHere(TileArea(tile, 1, 1), t->index, GetTileMaxZ(tile), {}).Succeeded();
	if (!IsStartPassagePlot(t, tile)) return false;
	return GetHouseAge(tile) >= HouseSpec::Get(GetHouseType(tile))->minimum_life;
}

/** The plots of @p line, from its north end. */
static std::vector<TileIndex> PassagePlots(const WalkPassageLine &line)
{
	std::vector<TileIndex> plots;
	for (uint i = 0; i < line.plots; i++) plots.push_back(PassagePlot(line, i));
	return plots;
}

/** Lays a footpath on each plot of @p line, its fields taken as one loss and a house there cleared the way the town clears its houses. */
static void LayWalkPassage(Town *t, const WalkPassageLine &line)
{
	const PeepTownClearing clearing;
	const std::vector<TileIndex> plots = PassagePlots(line);
	/* A footpath is written over its plot with no clear, so the fields go first. */
	TakeWorksFields(plots);
	for (const TileIndex tile : plots) {
		if (IsTileType(tile, TileType::House)) ClearTownHouse(t, tile);
		BuildObject(OBJECT_FOOTPATH, tile, OWNER_TOWN, t, to_underlying(line.axis));
	}
}

/**
 * Lays a footpath on @p plot in place of a house of @p t, when a line through it meets the rule: the plot alone, or with the plot before or
 * after it along either axis that IsGrowthPassagePlot allows. Takes the line that saves most. Peeps' own start pass lays a new game's.
 * @return Whether it laid one.
 */
bool TryLayTownPassage(Town *t, TileIndex plot)
{
	if (!_peep_world.populated || !Object::CanAllocateItem(2)) return false;
	const auto started = std::chrono::steady_clock::now();
	_walk_passage_stats.tries++;
	std::optional<std::pair<uint, WalkPassageLine>> best;
	for (const Axis axis : {Axis::X, Axis::Y}) {
		const TileIndexDiff step = TileOffsByAxis(axis);
		/* The plot alone, then with the plot after it and before it, whose test costs more than the rule's cheap ones. */
		const std::array<std::pair<WalkPassageLine, TileIndex>, 3> lines{{{{plot, 1, axis}, INVALID_TILE}, {{plot, 2, axis}, plot + step}, {{plot - step, 2, axis}, plot - step}}};
		for (const auto &[line, other] : lines) {
			if (!WalkPassageOpen(line) || (other != INVALID_TILE && !IsGrowthPassagePlot(t, other))) continue;
			if (WorksMayTakeFields(PassagePlots(line)).Failed()) continue;
			const std::optional<uint> gain = WalkPassageGain(line);
			if (gain.has_value() && (!best.has_value() || *gain > best->first)) best.emplace(*gain, line);
		}
	}
	_walk_passage_stats.us += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - started).count();
	if (!best.has_value()) return false;
	LayWalkPassage(t, best->second);
	_walk_passage_stats.laid += best->second.plots;
	return true;
}

/** A line the start pass can lay, by the half tiles it saved when last weighed. */
struct PassageCandidate {
	uint gain;
	WalkPassageLine line;
};

/** Best gain first, then the north tile and the axis, so every run takes the same order. */
static bool PassageCandidateBefore(const PassageCandidate &a, const PassageCandidate &b)
{
	if (a.gain != b.gain) return a.gain > b.gain;
	if (a.line.first != b.line.first) return a.line.first < b.line.first;
	return a.line.axis < b.line.axis;
}

/**
 * Lays each town's footpaths in a new game before peeps move in, best first. A footpath shortens the walks round the lines near it, so a line is
 * weighed again when it comes up, and goes back by its new gain when that dropped. Returns the footpaths laid.
 */
uint LayTownPassagesAtStart()
{
	/* As the town, so CanDeleteHouse asks the house set and honours protected houses. */
	AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
	btree::btree_map<TownID, std::vector<PassageCandidate>> by_town;
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (!IsTileType(tile, TileType::House)) continue;
		const Town *t = Town::GetByTile(tile);
		if (!IsStartPassagePlot(t, tile)) continue;
		for (const Axis axis : {Axis::X, Axis::Y}) {
			WalkPassageLine line{tile, 1, axis};
			if (IsStartPassagePlot(t, PassagePlot(line, 1))) line.plots = 2;
			if (const std::optional<uint> gain = WalkPassageGain(line); gain.has_value()) by_town[t->index].push_back({*gain, line});
		}
	}
	const auto after = [](const PassageCandidate &a, const PassageCandidate &b) { return PassageCandidateBefore(b, a); };
	uint laid = 0;
	for (auto &[town, candidates] : by_town) {
		Town *t = Town::Get(town);
		std::priority_queue<PassageCandidate, std::vector<PassageCandidate>, decltype(after)> queue(after, std::move(candidates));
		while (!queue.empty() && Object::CanAllocateItem(2)) {
			const PassageCandidate candidate = queue.top();
			queue.pop();
			const WalkPassageLine &line = candidate.line;
			if (!IsStartPassagePlot(t, line.first) || (line.plots == 2 && !IsStartPassagePlot(t, PassagePlot(line, 1)))) continue;
			const std::optional<uint> gain = WalkPassageGain(line);
			if (!gain.has_value()) continue;
			if (*gain < candidate.gain) {
				queue.push({*gain, line});
				continue;
			}
			LayWalkPassage(t, line);
			laid += line.plots;
		}
	}
	return laid;
}

/** Residents from which a company's first rail station in a town keeps its ring (DESIGN.md World generation for reach, Station ring). */
static constexpr uint STATION_RING_RESIDENTS = 2000;
/** Tiles round a ring station's rail tiles where its town builds no new house or road, so the station can grow. */
static constexpr int STATION_RING_WIDTH = 4;

/** The station rings, listed at the first ask and cleared at each game loop's start and end, so every peer lists them from the same state. */
static std::vector<TileArea> _station_rings;
static bool _station_rings_listed = false;

/** List the ring of each company's oldest rail station in each town of at least #STATION_RING_RESIDENTS, so a company's next station there takes the ring when that one goes. */
std::vector<TileArea> ListStationRings()
{
	std::vector<TileArea> rings;
	btree::btree_map<std::pair<TownID, Owner>, const Station *> oldest;
	for (const Station *st : Station::Iterate()) {
		if (st->train_station.tile == INVALID_TILE || !Company::IsValidID(st->owner) || st->town == nullptr) continue;
		if (st->town->cache.population < STATION_RING_RESIDENTS) continue;
		/* A freight station out among the fields names the town too, and must not take the ring from the one in town. */
		const uint town_edge = st->town->cache.squared_town_zone_radius[to_underlying(HouseZone::TownEdge)];
		if (DistanceSquare(st->xy, st->town->xy) > town_edge) continue;
		/* Stations come in index order, so of two built the same day the first stays. */
		auto [held, added] = oldest.try_emplace({st->town->index, st->owner}, st);
		if (!added && st->build_date < held->second->build_date) held->second = st;
	}
	for (const auto &[key, st] : oldest) {
		TileArea ring = st->train_station;
		rings.push_back(ring.Expand(STATION_RING_WIDTH));
	}
	return rings;
}

/** The station rings, listed once between two clears. */
static const std::vector<TileArea> &StationRings()
{
	if (!_station_rings_listed) {
		_station_rings = ListStationRings();
		_station_rings_listed = true;
	}
	return _station_rings;
}

/** Whether @p tile lies in a station ring, where towns build no new house or road. */
bool InStationRing(TileIndex tile)
{
	return std::ranges::any_of(StationRings(), [tile](const TileArea &ring) { return ring.Contains(tile); });
}

/** Whether the straight span from @p from to @p to, ends included, touches a station ring. */
bool CrossesStationRing(TileIndex from, TileIndex to)
{
	const TileArea span(from, to);
	return std::ranges::any_of(StationRings(), [&span](const TileArea &ring) { return ring.Intersects(span); });
}

/** Forget the listed rings, since stations or towns can change before the next ask. */
void ClearStationRings()
{
	_station_rings.clear();
	_station_rings_listed = false;
}

