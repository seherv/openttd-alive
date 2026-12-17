/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_van.h Company vans: road vehicles the game drives itself through a list of stops, out of a depot or a road tile and back (DESIGN.md Drivers and company vans). */

#ifndef PEEPS_PEEP_VAN_H
#define PEEPS_PEEP_VAN_H

#include "../company_type.h"
#include "../date_type.h"
#include "../depot_type.h"
#include "../direction_type.h"
#include "../engine_type.h"
#include "../road_type.h"
#include "../tile_type.h"
#include "../track_type.h"
#include "../vehicle_type.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

struct RoadVehicle;

/** Frames into a straight road tile where a van halts, about its middle, so its tail clears the junction behind. */
static constexpr uint8_t PEEP_VAN_HALT_FRAME = TILE_SIZE / 2;

/** What a van does at a stop. */
enum class PeepVanStopKind : uint8_t {
	PickUp,  ///< Picks a rider up.
	DropOff, ///< Drops a rider off.
	Depot,   ///< Its end: it drives back into its depot, or vanishes on the road tile it appeared at.
	End,
};

/** One stop of a van's route. */
struct PeepVanStop {
	TileIndex tile = INVALID_TILE;
	PeepVanStopKind kind = PeepVanStopKind::PickUp;
	std::vector<uint32_t> peeps; ///< The riders picked up or dropped off here. A pick-up drops a rider it could not take.
	std::string label;           ///< Text naming the stop while it names no rider.
	ScaledTickCounter due = 0;   ///< When its round planned to reach it, 0 on a van with no round.
};

/** A van out on its route, by its vehicle index. It exists only while it drives. */
struct PeepVan {
	std::vector<PeepVanStop> stops;
	std::vector<uint32_t> riders;       ///< Peeps aboard, in the order they got in.
	DepotID depot = DepotID::Invalid(); ///< The road depot it came out of and goes back into, invalid when it appeared on a road tile.
	TileIndex place = INVALID_TILE;     ///< Its round's place: where it takes drivers to, or on a home round where it collects them. Invalid with no round.
	ScaledTickCounter target = 0;       ///< When its round was to reach its place: 30 minutes before the first arrive-by, or a home round's last finish.
	uint16_t current = 0;               ///< The stop it drives to or halts at.
	uint16_t halt = 0;                  ///< Ticks it still halts at the current stop, 0 while it drives.
	uint16_t driven = 0;                ///< Ticks driven toward the current stop.
	uint16_t waited = 0;                ///< Ticks waited past its halt for drivers walking to the current stop.
	bool gone = false;                  ///< It reached its end or found no road, and is deleted at its next tick.
	bool home = false;                  ///< A home round, which drops each driver at home.
	TileIndex base = INVALID_TILE;      ///< The drivers' base whose round it drives, invalid with no round.
	uint32_t driver = UINT32_MAX;       ///< The base's driver at its wheel, none when the base had nobody free as it left.
};

/** A planned van round not out yet, which a van drives from its leave tick. */
struct PeepVanRound {
	ScaledTickCounter leave = 0;
	ScaledTickCounter target = 0; ///< As PeepVan::target.
	CompanyID owner = CompanyID::Invalid();
	TileIndex start = INVALID_TILE; ///< The road depot it leaves from, or the plain road tile it appears on.
	TileIndex place = INVALID_TILE; ///< As PeepVan::place.
	bool home = false;
	TileIndex base = INVALID_TILE; ///< The drivers' base whose depot the trips named.
	std::vector<PeepVanStop> stops; ///< Its pick-ups and drop-offs, without the end the spawn adds.
	std::vector<uint32_t> boards;   ///< Drivers who get in at the start, a home round's from the depot it leaves.
};

/** One driver's ride a round is planned for, to a place by a time, or home from a place where it finishes then. */
struct PeepDriverTrip {
	uint32_t peep = UINT32_MAX;
	TileIndex depot = INVALID_TILE; ///< The depot whose vans carry the driver.
	TileIndex place = INVALID_TILE; ///< Where it goes, a relief stop or the depot, or on a home trip where it finishes. A van stops on the road nearest it.
	ScaledTickCounter at = 0;       ///< Arrive-by, or on a home trip when it finishes.
	bool home = false;
};

/** What planning a list of driver trips did, for the console. */
struct PeepVanPlan {
	uint rounds = 0;
	uint drivers = 0;     ///< Drivers on a round.
	uint walkers = 0;     ///< Of them, those with no road beside home who walk to the van.
	uint unreachable = 0; ///< Drivers with no road a van reaches near home or the place, left off.
	uint refused = 0;     ///< Drivers booked already, or not at home or at the place to go from, left off.
	uint walk = 0;        ///< Drivers who walk between home and the place, as that beats the van's ride, left off.
	std::vector<uint32_t> booked; ///< The peeps put on a round. Purpose alone cannot tell, since the planner also sends some on their way.
	std::string error;    ///< Why nothing was planned, when nothing was.
};

/** How a driver gets to its vehicle by van: the van out carrying it or coming for it, else its planned round. */
struct PeepVanRide {
	VehicleID van = VehicleID::Invalid(); ///< Invalid while its round is only planned.
	ScaledTickCounter leaves = 0;         ///< When a planned round leaves its depot, 0 once out.
	ScaledTickCounter due = 0;            ///< When the van plans to reach the driver's place.
	TileIndex pick_up = INVALID_TILE;     ///< Where the driver gets in, invalid once aboard.
	TileIndex to = INVALID_TILE;          ///< Where it takes the driver.
};

/** The busiest count of vans out at once of one drivers' base, today and the day before, which sets its van crew. */
struct PeepVanPeak {
	uint16_t today = 0;
	uint16_t yesterday = 0;
};

/** What a van's controller does this tick. */
enum class PeepVanAction : uint8_t {
	Drive, ///< Drives on toward its stop.
	Halt,  ///< Stands on the road at its stop.
	Gone,  ///< Was deleted.
};

EngineID VehicleSetEngine(uint16_t item);
EngineID PeepVanEngine();
RoadVehicle *BuildPeepRoadVehicle(EngineID engine, Owner owner, TileIndex start, uint16_t random_bits);
bool PeepVanReached(const RoadVehicle *v, TileIndex tile);
std::optional<uint> PeepVanDriveTicks(TileIndex from, DiagDirection heading, TileIndex to, RoadType roadtype, uint max_ticks);
uint64_t PeepVanLeastDriveTicks(uint tiles);
bool IsPeepVanStopTile(TileIndex tile);
bool IsPeepVanTurnTile(TileIndex tile);
bool IsPeepVanStopTurnTile(TileIndex tile);
Trackdir PeepVanTrackdirIn(TrackdirBits trackdirs, DiagDirection way);
void OnPeepVanTurned(RoadVehicle *v);
VehicleID SpawnPeepVan(CompanyID owner, TileIndex start, std::vector<PeepVanStop> stops, std::string &error);
PeepVanAction StepPeepVan(RoadVehicle *v);
void OnPeepVanEnteredDepot(RoadVehicle *v);
void RetirePeepVan(RoadVehicle *v, std::string_view why);
void OnPeepVanNoPath(RoadVehicle *v);
bool PeepVanKeepsLane(const RoadVehicle *v);
/** The tile where van @p v halts next. None while it stands at a halt, when its next stop is its depot, or at a drop-off nobody leaves at. */
std::optional<TileIndex> PeepVanHaltTile(const RoadVehicle *v);
void SetPeepVanTrace(bool on);
void OnPeepVanDeleted(VehicleID id, TileIndex tile);
void DeleteCompanyVans(CompanyID company);
const PeepVan *GetPeepVan(VehicleID id);
uint64_t PeepVansDigest();
void AfterLoadPeepVans();
PeepVanPlan PlanPeepVanRounds(std::span<const PeepDriverTrip> trips);
void StepPeepVanRounds(ScaledTickCounter now);
void OnVanPeepWoke(uint32_t peep);
void OnVanPeepArrived(uint32_t peep);
VehicleID PeepVanOf(uint32_t peep);
/** The company van @p peep drives, invalid when it drives none. It drives on its time off, so its own state stays Home. */
VehicleID PeepVanDrivenBy(uint32_t peep);
void PrintPeepVanRounds();
void ForgetVanPeep(uint32_t peep);
/** Take @p peep, leaving the map, off the wheel of any van it drives. */
void ForgetVanDriver(uint32_t peep);
std::optional<ScaledTickCounter> VanPeepWake(uint32_t peep);
bool IsPeepVanStopBesideHome(TileIndex home, TileIndex tile);
TileIndex PeepVanPickUpTile(TileIndex home);
/** The van @p peep rides or is booked on, none when it is booked on no van. */
std::optional<PeepVanRide> FindPeepVanRide(uint32_t peep);
/**
 * The lead beyond the fixed one that a driver living at @p home, of the base at @p base, needs for a van round out to @p place: none when a lone
 * round fits the fixed lead, else whole hours up to #DRIVER_PLAN_EXTRA_MOST_TICKS.
 */
ScaledTickCounter PeepVanExtraLead(TileIndex base, TileIndex home, TileIndex place);
/** When a driver due at its duty's place by @p arrive_by has its round out planned: the fixed lead and @p extra before, on a 30 minute step so the drivers of a time and extra plan together. */
ScaledTickCounter PeepVanPlanTick(ScaledTickCounter arrive_by, ScaledTickCounter extra);
/** The home step at or after @p now, when drivers off duty plan their rounds home together. */
ScaledTickCounter PeepVanHomeTick(ScaledTickCounter now);
/** Whether drivers ride vans, which needs the vehicle set's crew van. */
bool PeepVansRun();
/** Whether vans from the base at @p base can reach @p place: a road near it to stop on, one near the base to start from, and a road joining them both ways. */
bool PeepVanReaches(TileIndex place, TileIndex base);
/** Queue @p trip for the planner at the end of this peep tick. */
void QueuePeepDriverTrip(const PeepDriverTrip &trip);
/** Plan the trips queued this peep tick in one go, and send each driver no van took its own way. Last in the peep tick. */
void PlanQueuedDriverTrips();
/** How many vans out serve the base at @p base. */
uint PeepVansOut(TileIndex base);
uint PeepVanCrew(TileIndex base);
/** Start a new day's van peaks at peep midnight, before the drivers' rosters count the van crew. */
void RollPeepVanPeaks();
void ShowPeepVanWindow(const RoadVehicle *v);
/** What a van stop at @p tile is called: its station, else the road near the town nearest it. */
std::string PeepVanStopName(TileIndex tile);
/** What the company van @p vehicle does now, as "Picking up" and whom, empty when it is none or has no stop left. */
std::string PeepVanStatusText(VehicleID vehicle);
void ShowPeepVanRouteWindow(const RoadVehicle *v);

#endif /* PEEPS_PEEP_VAN_H */
