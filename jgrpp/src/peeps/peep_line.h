/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line.h Lines: a group of vehicles sharing one order list, each terminus a dispatch schedule (DESIGN.md Lines and timetables). */

#ifndef PEEPS_PEEP_LINE_H
#define PEEPS_PEEP_LINE_H

#include "peep.h"
#include "peep_freight_book.h"
#include "peep_line_plan.h"
#include "peep_loading.h"
#include "../3rdparty/cpp-btree/btree_map.h"
#include "../core/geometry_type.hpp"
#include "../core/math_func.hpp"
#include "../core/pool_type.hpp"
#include "../date_type.h"
#include "../company_type.h"
#include "../group_type.h"
#include "../order_type.h"
#include "../rail_type.h"
#include "../road_type.h"
#include "../station_type.h"
#include "../vehicle_type.h"
#include "../cargo_type.h"
#include "../command_type.h"
#include "../tile_type.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

enum ModifyTimetableFlags : uint8_t;

enum class Colours : uint8_t;

struct ClosestDepot;

struct LineIDTag : public PoolIDTraits<uint16_t, 64000, 0xFFFF> {};
using LineID = PoolID<LineIDTag>;

struct Line;
using LinePool = Pool<Line, LineID, 16>;
extern LinePool _line_pool;

enum class LineShape : uint8_t {
	ThereAndBack, ///< Out along the stops and back, a departure list at each end.
	Loop,         ///< Round the stops and back to the first, one departure list.
	End,
};

/** What a line vehicle does about having no departure soon. */
enum class LineIdle : uint8_t {
	None,    ///< On the line.
	Pending, ///< Arrived with no departure within the hour, leaves for a depot once unloaded.
	Sending, ///< Unloaded and held in the stop until the tick sends it to a depot.
	ToDepot, ///< Driving to the nearest depot.
	InDepot, ///< Stopped in a depot until its departure comes near.
	EmptyRun, ///< Driving empty to the other terminus for a departure there.
	End,
};

/** How a plan's departures are set, as scripts and saves before the periods know it (DESIGN.md Lines and timetables, the window). */
enum class LineTimetableMode : uint8_t {
	Fleet,   ///< By riders, each period at its own frequency.
	Headway, ///< One interval from the opening, set by hand for every period.
	Times,   ///< Typed departures.
	End,
};

/** The kinds of day a passenger line keeps a plan for. A freight line runs the first every day (docs/design/line-periods.md). */
enum class LineDays : uint8_t {
	Weekdays,
	Weekend,
	Festival, ///< A town of the line holds its festival, whatever the weekday.
	End,      ///< In a command, all of them.
};
static constexpr size_t LINE_PLANS = static_cast<size_t>(LineDays::End);

/** Whether a departure leaves, as far as the line's vehicles and drivers tell. */
enum class LineRunMark : uint8_t {
	Taken,
	NoVehicle, ///< The line has no vehicle free for it.
	NoDrivers, ///< It leaves outside the hours the line has drivers for.
	End,
};

/** The departures of one day. */
struct LineRuns {
	LineDayRuns minutes;                           ///< Minutes after the day's opening, sorted, per terminus.
	std::array<std::vector<LineRunMark>, 2> marks; ///< One for each of them.

	bool Any() const { return !this->minutes[0].empty() || !this->minutes[1].empty(); }
	bool operator==(const LineRuns &other) const = default;
};

/** A departure: its terminus and its time. */
struct LineDeparture {
	StateTicks tick = INVALID_STATE_TICKS;
	uint8_t terminus = 0;

	bool IsValid() const { return this->tick != INVALID_STATE_TICKS; }
	bool operator==(const LineDeparture &other) const = default;
};

/** What a line runs on the days of one kind, and the departures made from it. */
struct LinePlan {
	uint16_t open = 5 * 60;                      ///< Peep clock minute of the first departure.
	uint16_t close = 0;                          ///< Peep clock minute the last one may leave at, the opening again for all day.
	bool typed = false;                          ///< The departures are the typed ones, else the periods make them.
	bool mirror = false;                         ///< The first typed list applies to both termini.
	std::array<LinePeriod, 24> hours{};          ///< How busy each hour of the clock is.
	uint32_t hours_by_hand = 0;                  ///< A bit for each hour the player set.
	std::array<uint16_t, LINE_PERIODS> every{};  ///< Minutes between departures each period should have, or #LINE_EVERY_VEHICLE.
	uint8_t every_by_hand = 0;                   ///< A bit for each frequency the player set.
	std::array<uint16_t, LINE_PERIODS> fitted{}; ///< What each runs at: the same, or #LINE_EVERY_VEHICLE where the riders ask for more than the line's vehicles can do.
	std::array<std::vector<uint16_t>, 2> lists;  ///< The typed peep clock minutes, kept while the periods make the departures.
	LineRuns runs;                               ///< What runs on such a day.
	uint16_t vehicles = 0;                       ///< Vehicles it takes to run each period as often as it should.
	uint16_t every_vehicle = 0;                  ///< Minutes between departures where a period runs every vehicle, 0 with no such period.
	std::array<uint16_t, LINE_PERIODS> takes{};  ///< Vehicles each period's frequency takes by itself.
	bool edited = false;                         ///< The player changed it since a day last began on it.

	/** Minutes from opening to closing, a whole day when they are equal. */
	uint WindowMinutes() const
	{
		const uint minutes = (this->close + LINE_DAY_MINUTES - this->open) % LINE_DAY_MINUTES;
		return minutes == 0 ? LINE_DAY_MINUTES : minutes;
	}
	LinePeriod PeriodAt(uint minute) const { return this->hours[minute / 60 % 24]; }
};

static constexpr int64_t LINE_NO_DAY = INT64_MIN;
/** How many days after the running one a line knows the kind of. */
static constexpr size_t LINE_DAYS_AHEAD = 7;

/** The people who got on a line in one of its days, each in the hour they wanted to leave (docs/design/line-periods.md). */
struct LineRiderCount {
	std::array<std::array<uint32_t, 24>, 2> riders{}; ///< By way and peep clock hour.
	uint32_t seen = 0;                                ///< A bit for each hour the line had a vehicle from its start.
	std::array<uint32_t, 2> aboard{};                 ///< The most people aboard at once of each finished run, added up, by way.
	std::array<uint32_t, 2> boarded{};                ///< Everyone who got on those runs.
};

/** What a line's days of one kind usually carry. */
struct LineRiderRecord {
	std::array<std::array<uint32_t, 24>, 2> tenths{}; ///< Tenths of a rider by way and peep clock hour.
	uint32_t seen = 0;                                ///< A bit for each hour ever counted.
	std::array<uint16_t, 2> aboard{};                 ///< Percent of a run's riders aboard at its fullest point, by way, 0 before the first.
};

/** A day a line runs or ran, as its plan was when it began. An edit or a drawing never changes it. */
struct LineServiceDay {
	int64_t number = LINE_NO_DAY; ///< Peep day it opens on.
	LineDays kind = LineDays::Weekdays;
	uint16_t open = 5 * 60;
	uint16_t minutes = LINE_DAY_MINUTES; ///< Minutes its hours are open.
	LineRuns runs;
	LineRiderCount count{};
	bool closed = false;          ///< The record of its kind has its count.
};

/** What one departure carried on the last finished day of its kind. */
struct LineKeptRun {
	uint8_t terminus = 0;
	uint16_t minute = 0; ///< Of the peep clock.
	uint32_t riders = 0;
	uint32_t left_behind = 0;
};

/** What a line's departures were made for. They are made again only when it no longer fits, so a joining client makes none the server did not. */
struct LineMadeFor {
	std::array<uint16_t, 2> legs{};    ///< Minutes from each terminus until the vehicle can leave the next one.
	std::array<uint16_t, 2> fleet{};   ///< Vehicles of each way, all on way 0 but on a loop both ways.
	std::array<uint16_t, 2> running{}; ///< Those of them in service, which the marks count.

	bool operator==(const LineMadeFor &other) const = default;
};

static constexpr uint8_t LINE_NO_TERMINUS = 0xFF;
/** Waits for the track a line keeps per leg, so one held run is outvoted. */
static constexpr size_t LINE_WAITS_KEPT = 3;

/** A vehicle signed up to a line, and the departure it holds. */
struct LineVehicle {
	VehicleID vehicle = VehicleID::Invalid();
	uint16_t number = 0;                         ///< Its number on the line, the lowest free one when it joined, which its name shows.
	LineDeparture held;                          ///< The departure this vehicle will take.
	LineDeparture departed;                      ///< The departure it left on last, still taken until it is late.
	StateTicks departed_at = INVALID_STATE_TICKS; ///< When it left that terminus, to time the leg.
	LineIdle idle = LineIdle::None;
	StateTicks idle_since = INVALID_STATE_TICKS; ///< When it left the terminus for a depot.
	StateTicks depot_leave = INVALID_STATE_TICKS; ///< When it starts from the depot to make its departure.
	uint8_t idle_from = LINE_NO_TERMINUS;        ///< The terminus it left for the depot, LINE_NO_TERMINUS from anywhere else.
	uint32_t riders = 0;                         ///< Passengers boarded since it last reached a terminus.
	uint32_t fullest = 0;                        ///< Most passengers aboard as it left a stop since then.
	StateTicks arrived_at = INVALID_STATE_TICKS; ///< When it last reached a terminus, to tell a late arrival from long loading.
	Ticks track_wait = 0;                        ///< Ticks a train on the run under way stood outside a stop, held by a signal or a path.
	uint32_t load = 0;                           ///< Kilograms of freight loaded since it last reached a terminus.
	bool stayed_in = false;                      ///< Its last departure asked had nothing to carry, so it stayed in for the next.
	bool let_go = false;                         ///< Its call let it out of its depot or on an empty run, so at its terminus it leaves with whatever it carries.
	std::array<uint16_t, 24> boarding{};         ///< Passengers who got on at the terminus it stands at, by the hour they count in once it leaves on its departure.
	VehicleID held_up = VehicleID::Invalid();    ///< The company vehicle last stuck behind it as it waited at its terminus.
	StateTicks held_up_from = INVALID_STATE_TICKS; ///< Since when some vehicle has been stuck behind it.
	StateTicks held_up_last = INVALID_STATE_TICKS; ///< When one last was.
	bool gives_way = false;                      ///< It leaves the stop to those stuck behind it, so its trip to the depot needs no rest there.
};

/** What held a departure up past its time, as seen when the vehicle left. */
enum class LineLateCause : uint8_t {
	None,        ///< Left on time.
	ArrivedLate, ///< Reached the terminus after the departure time.
	Loading,     ///< Was at the terminus in time and loaded past it.
	End,
};

/** A departure a vehicle took, for checking coverage. */
struct LineTaken {
	LineDeparture departure;
	VehicleID vehicle = VehicleID::Invalid();
	StateTicks left = INVALID_STATE_TICKS;
	uint32_t riders = 0; ///< Passengers who boarded that run, counted once it reaches the next terminus.
	uint32_t left_behind = 0; ///< Passengers still waiting for its next stop as it left the terminus.
	LineLateCause cause = LineLateCause::None;
	uint32_t load = 0;        ///< Kilograms of freight loaded on that run, counted once it reaches the next terminus.
	bool stayed_in = false;   ///< The run had nothing to carry and never left, so `left` is its departure time.
};

/** The last time anyone boarded a line at one of its stops. */
struct LineBoarded {
	StationID station = StationID::Invalid();
	StateTicks tick = INVALID_STATE_TICKS; ///< Last boarding, or when the stop joined the line.
};

/** A drive measured between a terminus and the depot its line's vehicles wait in, for one top speed. */
struct LineDepotDrive {
	TileIndex depot = INVALID_TILE; ///< The depot it was measured to.
	Ticks ticks = 0;                ///< Average drive, 0 before the first.
	uint16_t kmh = 0;               ///< Top speed of the vehicles it was measured with.
};

/** How a way round a loop turns as seen on screen. */
enum class LineTurn : uint8_t {
	None,          ///< Neither way holds 3/4 of the inside, or the line is no loop of 3 stops or more.
	Clockwise,
	Anticlockwise,
};

/**
 * A line: the stops and timetable a group of vehicles runs. A name its player gave and its colour are its group's, so the
 * line colour reaches the vehicles as the group livery's second colour, and autoreplace works on the group.
 */
struct Line : LinePool::PoolItem<&_line_pool> {
	const GroupID group;                          ///< Its group for its whole life, which `LineOfGroup` finds it by.
	LineShape shape = LineShape::ThereAndBack;
	RailType rail_type = INVALID_RAILTYPE;        ///< A train line's track, from its last join or else what it was made for, for depot picks.
	RoadType road_type = INVALID_ROADTYPE;        ///< A road line's road or tram type, kept as rail_type is.
	std::vector<StationID> stops;                 ///< The typed rows' stations, read from the orders, and kept as the copy an empty line writes back.
	VehicleOrderID way_back = 0;                  ///< How many rows at the end of the order list the line generated as the way back.
	bool both_ways = false;                       ///< A loop that also runs its stops the other way, as the generated half of its list (DESIGN.md Loops both ways).
	bool freight = false;                         ///< Its vehicles carry no people, so every day runs the weekday plan at one frequency. An empty line keeps it.
	std::array<LinePlan, LINE_PLANS> plans;       ///< By #LineDays.
	LineMadeFor made_for;                         ///< What the plans' departures fit.
	LineServiceDay today;                         ///< The line day running now.
	LineServiceDay yesterday;                     ///< The one before, whose last runs can still leave late.
	std::array<LineDays, LINE_DAYS_AHEAD> ahead{}; ///< The kind of each day after today.
	LineRiderCount early;                         ///< Riders of tomorrow's first runs, which load before that day begins.
	std::array<LineRiderRecord, LINE_PLANS> records; ///< By #LineDays.
	std::array<std::vector<LineKeptRun>, LINE_PLANS> kept_runs; ///< The last finished day of each kind, for the line window. Empty on a freight line.
	std::array<Ticks, 2> leg_ticks{};             ///< Measured run from each terminus to the next one, waits for the track left out, 0 before the first.
	std::array<std::vector<Ticks>, 2> stop_ticks{}; ///< Measured run from each terminus to each stop on the way, placed as in `LegPath`, waits left out, 0 before the first.
	std::array<std::array<Ticks, LINE_WAITS_KEPT>, 2> wait_ticks{}; ///< Last waits for the track on the leg from each terminus, newest first.
	std::array<LineDepotDrive, 2> depot_drives{}; ///< Measured drive from each terminus to the depot its vehicles wait in.
	TownID home = TownID::Invalid();              ///< The town of the first stop when the line was made.
	std::string letters;                          ///< 1 to 4 of A to Z and 0 to 9, the town code of a route line and the whole code of a rail line.
	uint16_t number = 0;                          ///< The count after the letters of a route line. 0 makes it a rail line, which has a name instead.
	std::string named_for;                        ///< The place a rail line is named for, as text, since its stop can go and its town be renamed. Empty on a route line.
	bool named_loop = false;                      ///< The line ran round when it was named for that place, so its name says loop.
	bool own_letters = false;                     ///< The player typed the letters, so no rule changes them.
	bool orders_stale = false;                    ///< The orders were edited, so the tick syncs the way back, the end stops and the dispatch.
	std::vector<LineVehicle> vehicles;            ///< Sorted by vehicle.
	std::vector<LineTaken> taken;                 ///< Last departures taken, oldest first.
	std::vector<LineBoarded> boarded;             ///< One per stop, in no order, synced to the stops by `OnTick_Lines`.
	mutable std::vector<TileIndex> turn_tiles;    ///< The stops' sign tiles `turn` was worked out for, display only and never saved.
	mutable LineTurn turn = LineTurn::None;       ///< How way 0 turns on screen, see `LineTurnOf`.

	Line(LineID index, GroupID group);
	~Line();

	/** Whether the other way of a loop both ways runs: it sleeps while the loop has fewer than three stops, which run alike both ways. */
	bool RunsBothWays() const { return this->both_ways && this->way_back != 0; }
	/** Departure lists the line keeps: one per end of a there and back line, one per way of a loop both ways. */
	uint8_t Termini() const { return this->shape == LineShape::Loop && !this->RunsBothWays() ? 1 : 2; }
	/** Both ways of a loop leave from its first stop. */
	StationID TerminusStation(uint8_t terminus) const { return terminus == 0 || this->RunsBothWays() ? this->stops.front() : this->stops.back(); }
	/** The terminus a run from @p terminus ends at: the far end of a there and back line, the same one on a loop. */
	uint8_t NextTerminus(uint8_t terminus) const { return this->shape == LineShape::ThereAndBack ? 1 - terminus : terminus; }
	/** Whether the line makes rows after the typed ones, a way back or the other way, so a jump among the typed rows has no copy there. */
	bool MakesRows() const { return this->shape == LineShape::ThereAndBack || this->both_ways; }
	Owner GetOwner() const;
	/** Whether it is a train or tram line, which shows a name where the others show a code. */
	bool IsRail() const { return this->number == 0; }
	LineVehicle *FindVehicle(VehicleID vehicle);
	const LineVehicle *FindVehicle(VehicleID vehicle) const { return const_cast<Line *>(this)->FindVehicle(vehicle); }
	LinePlan &Plan(LineDays days) { return this->plans[static_cast<size_t>(days)]; }
	const LinePlan &Plan(LineDays days) const { return this->plans[static_cast<size_t>(days)]; }
	/** The plans its days run: a freight line has the first alone. */
	std::span<const LinePlan> PlansRun() const { return std::span(this->plans).first(this->freight ? 1 : LINE_PLANS); }
};

/** How late a vehicle can take its departure, and how long others leave it held. */
static constexpr Ticks LINE_LATE_TICKS = 30 * PEEP_TICKS_PER_MINUTE;
/** A vehicle with no departure within this long waits in a depot. */
static constexpr Ticks LINE_IDLE_TICKS = 60 * PEEP_TICKS_PER_MINUTE;
/** How early a vehicle leaves its depot beyond the drive from the terminus, in ticks, sized to a bus's stop-to-stop pace. */
static constexpr Ticks LINE_DEPOT_MARGIN_TICKS = DriveTicks(VehicleType::Road, 220);
/** Least time a vehicle sent to a depot stays there, on top of both drives, or it waits in the stop instead. */
static constexpr Ticks LINE_DEPOT_REST_TICKS = 30 * PEEP_TICKS_PER_MINUTE;
/** A road vehicle waiting at its terminus leaves the stop once another has been stuck behind it this long. */
static constexpr Ticks LINE_HELD_UP_TICKS = 2 * PEEP_TICKS_PER_MINUTE;
/** Nobody stuck behind it for this long means the way was clear in between. */
static constexpr Ticks LINE_HELD_UP_PAUSE_TICKS = 5 * PEEP_TICKS_PER_MINUTE;
/** Time one that leaves the stop needs to put its riders off, and the least one that takes over its departure needs to take them on. */
static constexpr Ticks LINE_PUT_OFF_TICKS = 5 * PEEP_TICKS_PER_MINUTE;
/** An unmeasured depot drive counts this many times its straight-line estimate, so the first trip waits for a long gap. */
static constexpr int LINE_DEPOT_UNMEASURED_FACTOR = 3;
/** Turnaround at a terminus the coverage count allows, in ticks, since loading takes ticks whatever the clock. */
static constexpr Ticks LINE_TURNAROUND_TICKS = 110;
/** Most departures the coverage log keeps: one a minute at both termini for two days. */
static constexpr size_t LINE_TAKEN_KEPT = 2 * 2 * LINE_DAY_MINUTES;
/** Peep days with nobody boarding before a stop shows as unused. */
static constexpr int LINE_UNUSED_STOP_DAYS = 7;
/** Lateness a departure shows as late from. */
static constexpr Ticks LINE_SHOWN_LATE_TICKS = 5 * PEEP_TICKS_PER_MINUTE;

/** A departure of a plan that does not leave. */
struct LineUncovered {
	uint8_t terminus;
	uint16_t minute;
	bool no_drivers; ///< It has a vehicle, but the line has no drivers at that hour.
};

Line *LineOfGroup(GroupID group);
Line *LineOfVehicle(const Vehicle *v);

/** Set while a line plans or sends its own depot trip, so a train's search for a depot that builds its replacement has no distance limit. */
extern bool _line_depot_trip;
/** The depot @p v will wait in, searched as its own depot trip (#_line_depot_trip). */
ClosestDepot IdleDepot(const Vehicle *v);
/** Send @p v to wait in a depot. @return Whether it is on its way. */
bool SendToIdleDepot(Vehicle *v);

/** Line code changing its own vehicles' orders and groups, which the order and group commands otherwise refuse or turn into a join. */
class LineEditScope {
public:
	LineEditScope();
	~LineEditScope();
	LineEditScope(const LineEditScope &) = delete;
	LineEditScope &operator=(const LineEditScope &) = delete;
};
/** The line whose shared orders an order command on @p v edits, none inside a LineEditScope. */
Line *LineOfOrders(const Vehicle *v);
/** The line whose shared orders @p v runs, also inside a LineEditScope, for windows that show the list. */
Line *LineOfSharedOrders(const Vehicle *v);
/** How many rows of @p v's order list are typed. The rest are the line's way back. */
VehicleOrderID LineTypedOrders(const Line &line, const Vehicle *v);
/** The row of terminus @p terminus in @p v's order list: the first typed stop, or for a there and back line's far end the last. */
std::optional<VehicleOrderID> LineEndOrder(const Line &line, const Vehicle *v, uint8_t terminus);
/** The stations @p v stops at next with @p cargo after its order @p row, by the rule that routes cargo waiting at that row's station. */
std::vector<StationID> LineNextCalls(const Vehicle *v, VehicleOrderID row, CargoType cargo);
/**
 * Visit the stops where @p cargo aboard can be after order @p row, up to a refit or a return to @p from.
 * @p past_conditions follows both ways of a conditional order, else the walk ends there. @p goes_past tells whether the cargo can ride on past the stop it is given.
 */
void WalkCallsAhead(const OrderList &orders, VehicleOrderID row, StationID from, CargoType cargo, bool past_conditions, const std::function<bool(const Order &)> &goes_past);
/**
 * The stations where @p cargo aboard @p v can get off after its order @p row and before it is back at @p from, up to a stop that puts everything off.
 * @p came_from is the stop it left before, or StationID::Invalid(). With std::nullopt, only stops it reaches whatever its conditional orders decide count.
 */
std::vector<StationID> CallsBeforeReturn(const Vehicle *v, VehicleOrderID row, StationID from, std::optional<StationID> came_from, CargoType cargo);
/** Whether a running vehicle other than @p except, with @p off_lines one of no line, has orders that take @p cargo from @p from straight to @p to. An order edit leaves the link in the link graph for days with nobody driving it. */
bool IsLinkDriven(StationID from, StationID to, CargoType cargo, const Vehicle *except, bool off_lines = false);
/** Most departures a day a line runs from one end, one each 5 minutes. */
static constexpr uint LINE_MAX_DAY_DEPARTURES = LINE_DAY_MINUTES / 5;
/** In a command, lets the riders set a frequency again. */
static constexpr uint16_t LINE_BY_RIDERS = UINT16_MAX;
/** Minutes from @p plan's opening to @p minute, past the hours' length when it leaves outside them. */
uint LineWindowOffset(const LinePlan &plan, uint16_t minute);
/** Whether @p plan's hours hold @p minute of the peep clock, so a departure then runs. */
bool LineWindowHolds(const LinePlan &plan, uint16_t minute);
/** Whether @p line runs at @p minute of the peep day that began at the last peep midnight, by the timetable of the line day holding that minute. */
bool LineRunsAtMinute(const Line &line, uint16_t minute);
/** Whether @p v waits stopped in a depot for its line's next departure, which the line stopped it for, not its owner. */
bool LineVehicleWaitsInDepot(const Vehicle *v);
/** The plan a new line has for the days of @p days, before anyone rode it. */
LinePlan DefaultLinePlan(LineDays days);
/** The minutes between departures a period runs at while neither the player nor the riders set it. */
std::array<uint16_t, LINE_PERIODS> DefaultLineFrequencies();
/** How @p plan's departures are set, in the words of scripts and old saves. */
LineTimetableMode LinePlanMode(const LinePlan &plan);
/** The frequency of a plan in Headway mode, else an hour. */
uint16_t LinePlanHeadway(const LinePlan &plan);
/** Peep clock minutes of @p plan's departures from @p terminus: every typed one, also outside the hours, or those made from the periods. */
std::vector<uint16_t> LinePlanMinutes(const Line &line, const LinePlan &plan, uint8_t terminus);
/** Whether any day of @p line has a departure from @p terminus. */
bool LineRunsFrom(const Line &line, uint8_t terminus);
/** Whether the player changed the plan for @p days and no day has run the change yet. */
bool LineEditWaits(const Line &line, LineDays days);
/** The typed row of call number @p call at @p station, read from the orders, which change before the line's stops do. */
std::optional<VehicleOrderID> LineStopOrder(const Line &line, StationID station, size_t call);
/** The way @p v runs on a loop both ways: 1 on the generated half of the list, else 0. */
uint8_t LineVehicleWay(const Line &line, const Vehicle *v);
/** Whether an edit of @p line's orders or timetable from @p v is refused, since it runs the other way and a vehicle runs the typed one. */
bool LineEditFromOtherWay(const Line &line, const Vehicle *v);
/** The member of @p line its window edits through: @p current while it can edit, else the first that can. Null with none. */
const Vehicle *LineEditMember(const Line &line, VehicleID current);

/** What a way of a loop both ways is called: its turn and the first stop after the end. Display only, never saved. */
struct LineWayName {
	LineTurn turn = LineTurn::None;
	StationID via = StationID::Invalid();
};
/** How a loop's typed way turns on screen, read from straight lines between its stops, for its way names and its diagram's ring. */
LineTurn LineTurnOf(const Line &line);
/** The name of way @p way of @p line, read from straight lines between its stops (DESIGN.md Loops both ways, naming). */
LineWayName LineWayNameOf(const Line &line, uint8_t way);
/** The string naming a way that turns @p turn, which takes its via station: "Clockwise via {STATION}", or "via {STATION}" for no turn. */
StringID LineWayString(LineTurn turn);
/** Why @p line cannot run both ways, read from its typed orders, or INVALID_STRING_ID when it can. */
StringID LineBothWaysRefusal(const Line &line);
/** The refusal of an edit from a vehicle on the other way of @p line, naming both ways. */
CommandCost LineOtherWayRefusal(const Line &line);

/** What the windows call a line's vehicles, in the order of the STR_LINE_NOUN strings. */
enum class LineNoun : uint8_t {
	Train,
	Bus,
	Tram,
	Truck,
	Ship,
	Aircraft,
};
/** The word for @p line's vehicles: its members', else an empty line's road type and first stop's kind. */
LineNoun LineNounOf(const Line &line);

/** Whether @p added more typed rows fit @p v's list on @p line with the rows the line makes for them. */
bool LineRowsFit(const Line &line, const Vehicle *v, uint added);
/** Refuse a timetable edit of a way back row, or of what the line's departures set: schedules and the end stops' waits. */
CommandCost CheckLineTimetableEdit(const Line &line, const Vehicle *v, VehicleOrderID order, ModifyTimetableFlags mtf);
/** Refuse a player's scheduled dispatch edit on a line's list, since the line writes its schedules itself. */
CommandCost CheckLineDispatchEdit(const Vehicle *v);
/** An order command changed the shared list @p edited runs on @p line: the tick makes the way back, end stops and dispatch again. */
void OnLineOrdersEdited(Line &line, const Vehicle *edited);

/** Where a line vehicle is on its list: the stops of its way round from the one it is bound for, and the row it is on between two. */
struct LinePlace {
	VehicleID vehicle = VehicleID::Invalid();
	std::vector<DestinationID> stops; ///< Its way's station calls, from the stop it is bound for round to the one it left.
	OrderType on_type = OT_NOTHING;   ///< The waypoint or depot row it is on before that stop, else OT_NOTHING.
	DestinationID on_destination{};
};

/** A line's vehicles' places before a command rebuilt its list, and whether it ran both ways then. */
struct LineLegs {
	std::vector<LinePlace> places;
	bool ran_both_ways = false;
};

/**
 * Delete the generated rows from @p v's shared list, before a command that reorders the whole list.
 * @return Each vehicle's place, for RestoreLineWays.
 */
LineLegs StripLineWayBack(Line &line, Vehicle *v);
/** Make the generated rows again at once after a command that stripped them, and put each vehicle back on its leg in @p legs. */
void RestoreLineWays(Line &line, const LineLegs &legs);

/** An order command that edits a line's list more than once, so the line settles its vehicles once, on the final list. */
class LineEditBatch {
public:
	explicit LineEditBatch(const Vehicle *v);
	~LineEditBatch();
	LineEditBatch(const LineEditBatch &) = delete;
	LineEditBatch &operator=(const LineEditBatch &) = delete;
};
/** Sharing @p line's orders onto @p vehicle joins it to the line. */
CommandCost JoinLineBySharing(DoCommandFlags flags, const Line &line, VehicleID vehicle);
/** An order command that gives @p v other orders takes it off its line first, with a copy of the line's orders. */
CommandCost LeaveLineForOrders(DoCommandFlags flags, Line &line, Vehicle *v);
/** Whether a vehicle moved into @p group joins its line rather than move plainly. */
bool GroupMoveJoinsLine(GroupID group);
std::vector<LineDeparture> LineDepartures(const Line &line, uint8_t terminus, StateTicks from, StateTicks to);
/** The departures from @p terminus a rider can count on, without those the line has no vehicle for. */
std::vector<LineDeparture> LineCoveredDepartures(const Line &line, uint8_t terminus, StateTicks from, StateTicks to);
/** The peep clock minutes of @p plan's departures that some vehicle takes, by terminus. */
std::array<std::vector<uint16_t>, 2> LineCoveredMinutes(const LinePlan &plan);
std::array<uint, 2> LineWayFleets(const Line &line, bool running = false);
bool IsLineDepartureHeld(const Line &line, const LineDeparture &departure, VehicleID except);
/** The vehicles the departures of @p line's fullest kind of day take, none on a line without two stops. */
std::optional<uint> LineVehiclesNeeded(const Line &line);
/** The departures of @p plan that nobody runs, for want of a vehicle or of drivers. */
std::vector<LineUncovered> LineUncoveredDepartures(const LinePlan &plan);

/** A stop a run calls at, and when, counted from its departure. */
struct LineCall {
	StationID station;
	Ticks offset;
	bool loads = true; ///< Its order takes on the cargo asked for.
	bool unloads = true; ///< Its order lets that cargo off.
};
std::vector<LineCall> LineRunCalls(const Line &line, uint8_t terminus, CargoType cargo = INVALID_CARGO);
/** Minutes between two runs over each hop from one stop straight to the next, all lines counted together. */
using LineHopHeadways = btree::btree_map<std::pair<StationID, StationID>, uint16_t>;
LineHopHeadways FindLineHopHeadways(CargoType cargo);
std::optional<StateTicks> LineArrivalEstimate(const Line &line, const LineVehicle &lv, const Vehicle *v, StationID station);
/** The peep clock minutes of the runs @p plan would give @p line by terminus, for a plan it does not have. */
std::array<std::vector<uint16_t>, 2> LineMinutesOfPlan(const Line &line, const LinePlan &plan);

/** Hours that give a line the run a shift's workers need, and in Times mode the departure to add inside them. */
struct LineHours {
	uint16_t open = 0;
	uint16_t close = 0;
	uint8_t terminus = 0;
	std::optional<uint16_t> departure;
};
/** Workers who stay home from a shift since none of a line's runs takes them between home and work at its hours. */
struct LineShiftMiss {
	LineDays days = LineDays::Weekdays; ///< The plan that lacks the run.
	StationID stop;                ///< The stop at work.
	std::vector<uint16_t> minutes; ///< When the shifts with no run start, or with #home when they end, sorted.
	bool home = false;             ///< A run gets them in on time, but none takes them home.
	uint workers = 0;              ///< How many miss a shift at the stop a peep day.
	std::optional<LineHours> fix;  ///< The least added hours that mend one of the shifts and keep the others. None when no longer day does.
};
/** The shifts @p line keeps workers from, by the rides they missed, one entry a plan, stop and way. */
std::vector<LineShiftMiss> LineShiftMisses(const Line &line);
/** The peep clock midnight at or before @p tick. */
StateTicks LineMidnight(StateTicks tick);
std::optional<Ticks> LineLegTicks(const Line &line, uint8_t terminus);
/** The hours of the peep clock a line has drivers for. */
struct LineDriverHours {
	uint16_t open = 0;
	uint16_t minutes = 0; ///< A whole day round the clock.
};
LineDriverHours LineDriverHoursOf(const Line &line);
/** A festival in a town one of a line's stops serves. */
struct LineFestival {
	TownID town;
	uint64_t day;         ///< Its first day.
	bool running = false; ///< It is on today.
};
/** The festival on today in a town of @p line, else the next one. */
std::optional<LineFestival> NextLineFestival(const Line &line);
/** The weekday of peep day @p day, 0 for Monday. */
uint LineWeekday(int64_t day);
/** The kind of line day @p day: as it ran or is planned within the days ahead, else by its stops' towns and the weekday. */
LineDays LineKindOf(const Line &line, int64_t day);
int64_t LineDayOf(const Line &line, StateTicks tick);
/** When line day @p day opens, which ends the day before it. */
StateTicks LineDayStart(const Line &line, int64_t day);
/** The peep clock minute of @p tick. */
uint16_t LineMinuteOf(StateTicks tick);
/** How many of the line's vehicles still run on it. */
uint LineMemberCount(const Line &line);
bool IsLineMember(const Line &line, VehicleID vehicle);
/** Whether a vehicle of @p line runs now, so its timetable's runs leave. */
bool LineHasRunningMember(const Line &line);
/** The passenger cargoes the line's vehicles carry. */
CargoTypes LinePassengers(const Line &line);
/** The cargo @p v has the most room for by weight over its whole consist, so a freight plane's mail hold never decides its line. */
CargoType LineVehicleMainCargo(const Vehicle *v);
/** Whether @p line runs its departures on call: it has vehicles and none has passengers or mail as its main cargo. */
bool LineOnCall(const Line &line);
/**
 * Whether a full load of @p cargoes at order @p row of @p v holds the vehicle there. On a line on call it holds only a feeder: every row the freight
 * loaded there next gets off at takes it as a transfer, so no buyer's need can call the vehicle out (DESIGN.md Freight departures on call).
 */
bool LineFullLoadHolds(const Vehicle *v, VehicleOrderID row, CargoTypes cargoes);

/** One cargo's part of the call a freight departure asks (DESIGN.md Freight departures on call), in cargo units. */
struct LineCallCargo {
	CargoType cargo = INVALID_CARGO;
	uint aboard = 0;         ///< On the asking vehicle.
	uint full = 0;           ///< A load that fills it, or its buyers.
	bool waited_day = false; ///< It has waited a peep day with freight aboard.
	bool no_buyer = false;   ///< Nobody takes it, at the vehicle's stops or further on.
	bool supplied = false;   ///< It has some aboard or a pickup that gives it, so without a line its space counts in the whole vehicle.
	FreightDraft open_doors; ///< What it carries on its next lap, behind the doors open when it gets there.
	FreightDraft any_door;   ///< The same behind every door.
	IndustryType shut = IT_INVALID; ///< A taker with room whose door would be shut when the vehicle gets there.

	/** Whether @p lap makes a line's run worth it: a full load, a load for a low buyer, room for all aboard after a day's wait, or room for all there is after a day with no run. */
	bool RunsWith(const FreightDraft &lap) const
	{
		const uint total = lap.Total();
		if (total == 0 || this->no_buyer) return false;
		if (total >= this->full) return true;
		if (lap.low) return true;
		if (this->waited_day && this->aboard > 0 && lap.aboard >= this->aboard) return true;
		return lap.idle_day && total >= this->aboard + lap.supply;
	}
	bool Runs() const { return this->RunsWith(this->open_doors); }
	/** Whether only a taker's door, shut when the vehicle would get there, keeps the run in. */
	bool ShutOut() const { return this->shut != IT_INVALID && !this->Runs() && this->RunsWith(this->any_door); }
};

/** A full load order at a pickup of a vehicle without a line, over the cargoes loaded there that somebody buys. */
struct FreightFullLoad {
	CargoTypes cargoes{};
	bool any = false; ///< One of them full is enough.
};

/**
 * The call a vehicle asks before it moves for its freight, one part per freight cargo. On a line any part that runs sends it. Without a line the load
 * counts over the whole vehicle (DESIGN.md When a vehicle without a line leaves).
 */
struct FreightCall {
	std::vector<LineCallCargo> parts;
	bool whole = false;                      ///< It has no line, so the whole vehicle's load decides.
	std::vector<FreightFullLoad> full_loads; ///< Without a line, the full load orders at its pickups, which replace the share of the whole.

	/** Whether it runs, with anything at all for a line vehicle already let go. A vehicle with no freight room has no parts, so it runs. */
	bool Runs(bool let_go) const;
	/** Whether only a taker's door, shut when the vehicle would get there, keeps it in. */
	bool ShutOut() const;
	/** What the load behind every door comes to against what it waits for, without a line. */
	FreightFill Fill() const;

private:
	bool WholeRuns(FreightDraft LineCallCargo::*doors) const;
	bool FullLoadDone(const FreightFullLoad &order, FreightDraft LineCallCargo::*doors) const;
};

/**
 * The call @p v asks before it moves for its freight, on a departure of its line or without a line, from saved state only.
 * What waits at @p passed, a stop it leaves without loading, is left out.
 */
FreightCall AskFreightCall(const Vehicle *v, StationID passed = StationID::Invalid());
/** Each cargo of @p call with a space before it, for debug lines. */
std::string FreightCallText(const FreightCall &call);
/** Ticks @p v takes over @p tiles at its top speed, before any ride is measured. */
Ticks EstimateRideTicks(uint tiles, const Vehicle *v);
/** The peep clock time of @p tick as HH:MM, for debug lines. */
std::string DebugClock(StateTicks tick);
/** The first vehicle still on @p line, whose order list the line's vehicles share. */
Vehicle *FirstLineMember(const Line &line);
bool LineStopServesType(StationID station, VehicleType vt);
Colours LineColour(const Line &line);

/* Engine hooks. */
/** The departure a line vehicle claimed on arriving at a terminus. */
struct LineClaim {
	StateTicks tick; ///< The departure, or INVALID_STATE_TICKS when it holds none.
	int slot_index; ///< Its slot in the terminus's dispatch schedule, or -1.
	int schedule; ///< The dispatch schedule of the terminus it claimed at, which a move to the other way changes.
};
/** Claim the departure a line vehicle arriving at the terminus of dispatch schedule @p schedule_index takes, which can move it to the other way. */
std::optional<LineClaim> LineClaimDeparture(Vehicle *v, int schedule_index);
bool LineHoldForDepot(Vehicle *v);
/** A line vehicle stays at its stop this tick for a taker's door shut by the hour (DESIGN.md Receiving hours). */
void OnLineVehicleDoorWait(Vehicle *v);
/** Road vehicle @p behind cannot go on because of @p v, which stands in a stop. */
void OnLineVehicleHoldsUp(const Vehicle *v, const Vehicle *behind);
/** The departure a line vehicle at a terminus waits there for, when it holds one still to come. */
std::optional<StateTicks> LineDepartureWaited(const Vehicle *v);
bool LineVehicleUnloadsAll(const Vehicle *v);
/** Whether a line vehicle waits at its terminus over an hour, past its window's close, for its next departure. */
bool LineVehicleWaitsTheNight(const Vehicle *v);
/** Whether the line of @p v keeps its doors shut at the stop: leaving its terminus empty, sent to a depot, or waiting the night. */
bool LineVehicleDoorsShut(const Vehicle *v);
void OnLineVehicleDeleted(const Vehicle *v);
void OnLineVehicleAtStop(const Vehicle *v);
void OnLineVehicleLoaded(const Vehicle *front, CargoType cargo, uint amount);
void OnLineRidersBoarded(const Vehicle *front, uint count, uint waited);
bool OnLineRidersReturned(const Vehicle *front, uint count);
void OnLineRidersPutOff(const Vehicle *front);
/** Yesterday's riders as its two counts have them. */
struct LineRiderSums {
	uint64_t by_hour = 0;
	uint64_t by_run = 0;
	bool agree = true;
};
LineRiderSums YesterdayRiders(const Line &line);
void OnLineVehicleLeaveStation(const Vehicle *v);
bool OnLineVehicleEnterDepot(Vehicle *v);
void OnLineVehicleReplaced(VehicleID old_vehicle, VehicleID new_vehicle);
/** A train's front engine @p old_head stopped leading it: @p new_head, when the next engine took its orders, takes its place on the line. */
void OnLineFrontEngineGone(const Vehicle *old_head, const Vehicle *new_head);
/** Its owner started @p v: one waiting stopped in a depot takes the line's next free departure. */
void OnLineVehicleStarted(Vehicle *v);
void OnLineStationRemoved(StationID station);
/** A group change took vehicles out of a line's group: each gets its own copy of the orders at once. */
void OnLineVehiclesLeftGroup();
void OnLineGroupDeleted(GroupID group);
void OnTick_Lines();

/* Line windows, in peep_line_gui.cpp. */
void InvalidateLineWindows(LineID line);
/** Close the windows on a line that is gone, at once. */
void CloseLineWindows(LineID line);
/** Open or raise @p line's window: its timetable over its orders, or the timetable alone on a line with no orders to edit. */
void ShowLineWindow(LineID line);
void ViewportPrepareLineRoutes();
/** Forget the drawn legs before the map is replaced, since their tiles belong to the old map. */
void ClearLineMapRoutes();
void ViewportDrawLineRoutes(const struct Viewport *vp, const struct DrawPixelInfo *dpi);
void PrintLineWindowWidgets(LineID line);
/** Click line @p line's open window at screen point @p x, @p y, as the test console does. */
void DragLineWindow(LineID line, Point from, Point to, bool ctrl);
/** Turn the mouse wheel over line @p line's board by @p turns, up when negative, as the test console does. */
void WheelLineWindow(LineID line, int turns, std::optional<Point> at = std::nullopt);
/** Scroll the stops of line @p line's open window to show row @p row first, as the test console does. */
void ScrollLineStops(LineID line, int row);
void PrintLineStatus(LineID line);
bool RunLineStatusFix(LineID line, std::string_view row);
std::string LineBuyCaption(std::string caption, LineID line);
/** A vehicle the local company bought joins the line its buy window was opened for. */
void OnLineVehicleBuilt(const Vehicle *v);

/* The buy window opened for a line, in build_vehicle_gui.cpp. */
void ShowBuildVehicleWindowForLine(TileIndex depot, VehicleType vt, LineID line);
LineID LineOfBuildVehicleWindow(TileIndex depot);
/** The depot whose buy window is open for @p line, or INVALID_TILE. */
TileIndex LineBuyDepot(LineID line);
/** Buy windows opened for a deleted @p line buy plain vehicles, so a new line taking its id gets none. */
void ForgetLineBuyWindows(LineID line);

#endif /* PEEPS_PEEP_LINE_H */
