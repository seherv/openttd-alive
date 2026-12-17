/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_walkpair.h Walks with no stop over the stop zones' walk graph, answered from a cache by pair of places (DESIGN.md Roads and town streets, slice 3). */

#ifndef PEEPS_PEEP_WALKPAIR_H
#define PEEPS_PEEP_WALKPAIR_H

#include "peep_walk.h"
#include "../station_type.h"
#include "../tile_type.h"
#include "../town_type.h"

#include <optional>
#include <span>
#include <vector>

/** Where a walk with no stop is looked up, each counted apart for 'peeps_walkpairs'. */
enum class WalkPairSite : uint8_t {
	Commute,      ///< Depart: the daily check of the kept walk to work.
	Leave,        ///< LeavePlace: the walk home from a visit, or from work before a worker has decided its commute.
	VisitBack,    ///< StartVisit: the walk back that cuts a late visit short.
	WalkOn,       ///< WalksTo from no stop: on after a failed trip, or home.
	Outing,       ///< GoOut: a walk to a station's area.
	OutingNear,   ///< FindWalkingWorkplace for an outing: every building near home.
	JobWalk,      ///< FindWalkingWorkplace hiring: every opening near home.
	Shop,         ///< GoShop: the walk to the nearest grocery with food.
	GroceryWalk,  ///< HasGroceryInWalk: whether a home has a grocery in walk.
	Shoppers,     ///< CountGroceryShoppers: the groceries a home shops at.
	StoreThere,   ///< HeadForStore: the walk to a ware store.
	StoreHome,    ///< HeadForStore: the walk home from it.
	Tour,         ///< GoTour: a walk to a town's station.
	PlanCommute,  ///< CountPeep: a kid's or student's walk to class, and a commute before a worker has decided.
	StoreSpots,   ///< RankWalkSpots: grocery spots by far homes in walk.
	StoreSite,    ///< BringsWithinWalk: a grocery site's far homes in walk.
	Locals,       ///< PeepWorkplaceSuppliesPassengers: workers who walk in, before a worker has decided its commute.
	LocalShifts,  ///< CountShift: a shift a local walked to, likewise.
	Demand,       ///< GatherPeepDemand: stations of a link graph in walk of each other.
	WalkTime,     ///< Walk: the time of a walk its decision did not time.
	Lunch,        ///< FindWalkEateries: a worker's walk to lunch.
	Stroll,       ///< FindWalkPark: a stroll to the nearest park.
	School,       ///< GoSchool: a kid's walk to school.
	Escort,       ///< EscortToSchool: a parent's walk on from the school to work.
	Festival,     ///< GoStroll, WakeAway and day-trippers: a walk to a festival town's centre, and a day-tripper's walk home or to a stop from it.
	Van,          ///< Van rounds: a driver's walk to the van's stop, and on after a van gives up.
	Console,      ///< Test console commands.
	End,
};

std::optional<uint> PlaceWalkHalves(WalkPairSite site, const WalkPlace &from_place, TileIndex from, TileIndex to, uint tiles);
std::optional<uint> PlaceWalkHalves(WalkPairSite site, TileIndex from, TileIndex to, uint tiles);
std::optional<uint> FreshPlaceWalkHalves(TileIndex from, TileIndex to, uint tiles);
std::optional<uint> TracePlaceWalkWay(TileIndex from, TileIndex to, uint tiles, std::vector<WalkWayQuarter> &way);
/** Whether a walk with no stop from @p from to @p to stays within @p tiles walked over the walk graph. */
inline bool PlaceWalks(WalkPairSite site, TileIndex from, TileIndex to, uint tiles)
{
	return PlaceWalkHalves(site, from, to, tiles).has_value();
}
uint PlaceWalkFloor(const WalkPlace &from_place, TileIndex to);
/** PlaceWalkFloor from the place on @p from. */
inline uint PlaceWalkFloor(TileIndex from, TileIndex to)
{
	return PlaceWalkFloor(GetWalkPlace(from), to);
}
/** Whether the places on @p from and @p to lie near enough for a walk within @p tiles, as the crow walks, whatever stands between. */
inline bool PlaceWalkNear(TileIndex from, TileIndex to, uint tiles)
{
	return PlaceWalkFloor(from, to) <= tiles * 2;
}
void FindWalkingPairs(std::span<const TileIndex> tiles, uint walk_tiles, std::vector<uint32_t> &pairs);
void NoteWalkPairMark(TileIndex tile);
void NoteWalkPairStation(StationID station);
void FlushWalkPairMarks();
void StepWalkPairs();
void EndWalkPairTick(bool peak);
void ClearWalkPairs();
void ForgetWalkPairs();

/* Test console, in peep_test_console.cpp's 'peeps_walkpairs'. */
void SetWalkPairVerify(bool verify);
void ResetWalkPairStats();
void PrintWalkPairStats();
void PrintWalkPair(TileIndex from, TileIndex to, uint tiles);
void PrintWalkCensus(std::optional<TownID> town);

#endif /* PEEPS_PEEP_WALKPAIR_H */
