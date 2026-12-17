/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line.cpp Lines: which vehicle takes which departure, idling in depots, and the commands that edit lines (DESIGN.md Lines and timetables). */

#include "../stdafx.h"
#include "peep_line.h"
#include "peep_freight_wait.h"
#include "peep_internal.h"
#include "peep_line_cmd.h"
#include "peep_line_gui.h"
#include "peep_line_name.h"
#include "peep_line_service.h"
#include "peep.h"
#include "../aircraft.h"
#include "../articulated_vehicles.h"
#include "../autoreplace_cmd.h"
#include "../autoreplace_func.h"
#include "../cargotype.h"
#include "../engine_base.h"
#include "../engine_func.h"
#include "../command_func.h"
#include "../company_func.h"
/* Before checksum_func.hpp, whose inline functions read _networking. */
#include "../network/network.h"
#include "../core/backup_type.hpp"
#include "../core/checksum_func.hpp"
#include "../core/math_func.hpp"
#include "../core/pool_func.hpp"
#include "../date_func.h"
#include "../debug.h"
#include "../depot_base.h"
#include "../depot_map.h"
#include "../economy_func.h"
#include "../group.h"
#include "../group_cmd.h"
#include "../map_func.h"
#include "../order_base.h"
#include "../order_cmd.h"
#include "../order_dest_func.h"
#include "../order_func.h"
#include "../rail.h"
#include "../rail_map.h"
#include "../road_func.h"
#include "../roadstop_base.h"
#include "../roadveh.h"
#include "../settings_type.h"
#include "../station_base.h"
#include "../timetable.h"
#include "../timetable_cmd.h"
#include "../train.h"
#include "../vehicle_base.h"
#include "../vehicle_cmd.h"
#include "../vehicle_func.h"
#include "../vehicle_gui.h"

#include "../strings_func.h"
#include "../table/strings.h"

#include <algorithm>
#include <numeric>
#include <ranges>
#include <utility>

#include "../safeguards.h"

LinePool _line_pool("Line");
INSTANTIATE_POOL_METHODS(Line)

/** Ticks a vehicle at 1 km/h takes per tile at stock pace, from about a thousand tiles in 15,840 ticks at 130 km/h (DESIGN.md Lines and timetables). */
static constexpr int64_t TICKS_PER_TILE_AT_1_KMH = 2'059;
/** Top speed a line without a vehicle plans its legs with. */
static constexpr int LINE_GUESSED_KMH = 80;

Owner Line::GetOwner() const
{
	const Group *g = Group::GetIfValid(this->group);
	return g == nullptr ? INVALID_OWNER : g->owner;
}

LineVehicle *Line::FindVehicle(VehicleID vehicle)
{
	auto it = std::ranges::lower_bound(this->vehicles, vehicle, {}, &LineVehicle::vehicle);
	return (it != this->vehicles.end() && it->vehicle == vehicle) ? &*it : nullptr;
}

/** Add @p vehicle to @p line's members under the lowest number no member holds, which its name shows. */
static std::vector<LineVehicle>::iterator AddLineVehicle(Line &line, VehicleID vehicle)
{
	std::vector<uint16_t> numbers_taken;
	for (const LineVehicle &lv : line.vehicles) numbers_taken.push_back(lv.number);
	std::ranges::sort(numbers_taken);
	uint16_t number = 1;
	for (uint16_t taken : numbers_taken) {
		if (taken > number) break;
		if (taken == number) number++;
	}
	LineVehicle joined;
	joined.vehicle = vehicle;
	joined.number = number;
	return line.vehicles.insert(std::ranges::upper_bound(line.vehicles, vehicle, {}, &LineVehicle::vehicle), joined);
}

/** Let the line take over the wait of @p lv, just joined, in a depot or on its way to one. */
static void TakeFreightWait(LineVehicle &lv)
{
	const std::optional<FreightWaitState> wait = EndFreightWait(lv.vehicle);
	if (wait == FreightWaitState::InDepot) lv.idle = LineIdle::InDepot;
	if (wait == FreightWaitState::ToDepot) lv.idle = LineIdle::ToDepot;
}

/** Whether @p v joins a line running. One bought for it stays stopped in its depot, to be refitted, until its owner starts it. */
static bool JoinsRunning(const LineVehicle &lv, const Vehicle *v)
{
	return lv.idle == LineIdle::InDepot || !v->vehstatus.Test(VehState::Stopped);
}

/** Each group's line by group index, rebuilt from the pool on the first lookup after a line is made or deleted. Never saved. */
static std::vector<LineID> _line_of_group;
static bool _line_of_group_stale = true;

Line::Line(LineID index, GroupID group) : PoolItemBase(index), group(group)
{
	for (size_t i = 0; i < LINE_PLANS; i++) this->plans[i] = DefaultLinePlan(static_cast<LineDays>(i));
	_line_of_group_stale = true;
}

Line::~Line()
{
	_line_of_group_stale = true;
}

Line *LineOfGroup(GroupID group)
{
	if (group == GroupID::Invalid() || IsTopLevelGroupID(group)) return nullptr;
	if (_line_of_group_stale) {
		_line_of_group.clear();
		for (const Line *line : Line::Iterate()) {
			if (line->group == GroupID::Invalid()) continue;
			const size_t slot = line->group.base();
			if (slot >= _line_of_group.size()) _line_of_group.resize(slot + 1, LineID::Invalid());
			if (_line_of_group[slot] == LineID::Invalid()) _line_of_group[slot] = line->index;
		}
		_line_of_group_stale = false;
	}
	if (group.base() >= _line_of_group.size()) return nullptr;
	return Line::GetIfValid(_line_of_group[group.base()]);
}

/** Nesting depth of LineEditScope, only above 0 inside a command, so every client sees the same. */
static uint _line_edit_depth = 0;

LineEditScope::LineEditScope()
{
	_line_edit_depth++;
}

LineEditScope::~LineEditScope()
{
	_line_edit_depth--;
}

bool GroupMoveJoinsLine(GroupID group)
{
	return _line_edit_depth == 0 && LineOfGroup(group) != nullptr;
}

bool _line_depot_trip = false;

Line *LineOfVehicle(const Vehicle *v)
{
	if (v == nullptr || !v->IsPrimaryVehicle()) return nullptr;
	Line *line = LineOfGroup(v->group_id);
	return (line != nullptr && line->FindVehicle(v->index) != nullptr) ? line : nullptr;
}

Line *LineOfSharedOrders(const Vehicle *v)
{
	if (v == nullptr || !v->IsPrimaryVehicle()) return nullptr;
	/* A list shared with a line member is the line's, whichever vehicle of the share an edit names. */
	for (const Vehicle *u = v->FirstShared(); u != nullptr; u = u->NextShared()) {
		Line *line = LineOfVehicle(u);
		if (line != nullptr) return line;
	}
	return nullptr;
}

Line *LineOfOrders(const Vehicle *v)
{
	return _line_edit_depth != 0 ? nullptr : LineOfSharedOrders(v);
}

VehicleOrderID LineTypedOrders(const Line &line, const Vehicle *v)
{
	const VehicleOrderID count = v->GetNumOrders();
	return count - std::min(line.way_back, count);
}

std::optional<VehicleOrderID> LineEndOrder(const Line &line, const Vehicle *v, uint8_t terminus)
{
	if (terminus >= line.Termini()) return std::nullopt;
	std::optional<VehicleOrderID> end;
	const VehicleOrderID typed = LineTypedOrders(line, v);
	if (line.RunsBothWays() && terminus == 1) {
		/* The other way starts at the first stop's copy, right after the jump that closes the typed way. */
		for (VehicleOrderID i = typed; i < v->GetNumOrders(); i++) {
			if (v->GetOrder(i)->IsType(OT_GOTO_STATION)) return i;
		}
		return std::nullopt;
	}
	for (VehicleOrderID i = 0; i < typed; i++) {
		if (!v->GetOrder(i)->IsType(OT_GOTO_STATION)) continue;
		end = i;
		if (terminus == 0) break;
	}
	return end;
}

uint8_t LineVehicleWay(const Line &line, const Vehicle *v)
{
	if (!line.RunsBothWays()) return 0;
	const VehicleOrderID at = v->cur_real_order_index;
	return at > LineTypedOrders(line, v) && at < v->GetNumOrders() ? 1 : 0;
}

/** How many of the line's vehicles run each way, with @p running only those in service. */
static std::array<uint, 2> LineWayCounts(const Line &line, bool running = false)
{
	std::array<uint, 2> counts{};
	for (const LineVehicle &lv : line.vehicles) {
		if (!IsLineMember(line, lv.vehicle)) continue;
		const Vehicle *v = Vehicle::Get(lv.vehicle);
		if (!running || IsRunningVehicle(v)) counts[LineVehicleWay(line, v)]++;
	}
	return counts;
}

/**
 * How the loop through the stop signs on @p tiles turns on screen. Over a grid on their box, each point inside the
 * straight lines between them is circled one way or the other. A turn is clear when one way holds 3/4 of them. A
 * figure eight with even lobes has none, where a signed area would call it a thin loop.
 */
static LineTurn LoopTurn(const std::vector<TileIndex> &tiles)
{
	/* Doubled tile coordinates put each sample on a tile centre, never level with a stop, so no edge is crossed at its end. */
	std::vector<std::pair<int64_t, int64_t>> corners;
	for (TileIndex tile : tiles) {
		if (tile == INVALID_TILE) return LineTurn::None;
		corners.emplace_back(2 * TileX(tile), 2 * TileY(tile));
	}
	const auto [min_x, max_x] = std::ranges::minmax(corners | std::views::keys);
	const auto [min_y, max_y] = std::ranges::minmax(corners | std::views::values);
	const int64_t step = 2 * std::max<int64_t>(1, std::max(max_x - min_x, max_y - min_y) / (2 * 128));
	uint inside_positive = 0;
	uint inside_negative = 0;
	for (int64_t y = min_y + 1; y < max_y; y += step) {
		for (int64_t x = min_x + 1; x < max_x; x += step) {
			int winding = 0;
			for (size_t i = 0; i < corners.size(); i++) {
				const auto [ax, ay] = corners[i];
				const auto [bx, by] = corners[(i + 1) % corners.size()];
				const int64_t side = (bx - ax) * (y - ay) - (x - ax) * (by - ay);
				if (ay <= y && by > y && side > 0) winding++;
				if (ay > y && by <= y && side < 0) winding--;
			}
			if (winding > 0) inside_positive++;
			if (winding < 0) inside_negative++;
		}
	}
	const uint inside = inside_positive + inside_negative;
	if (inside == 0) return LineTurn::None;
	/* Screen x runs along tile y minus tile x and screen y down along their sum, a mirror, so a positive turn in tiles is anticlockwise on screen. */
	if (inside_positive * 4 >= inside * 3) return LineTurn::Anticlockwise;
	if (inside_negative * 4 >= inside * 3) return LineTurn::Clockwise;
	return LineTurn::None;
}

LineTurn LineTurnOf(const Line &line)
{
	if (line.shape != LineShape::Loop || line.stops.size() < 3) return LineTurn::None;
	/* Keyed by the signs' tiles, not the stations, since a moved sign moves the corner. */
	std::vector<TileIndex> tiles;
	for (StationID station : line.stops) {
		const Station *st = Station::GetIfValid(station);
		tiles.push_back(st == nullptr ? INVALID_TILE : st->xy);
	}
	if (line.turn_tiles != tiles) {
		line.turn = LoopTurn(tiles);
		line.turn_tiles = std::move(tiles);
	}
	return line.turn;
}

LineWayName LineWayNameOf(const Line &line, uint8_t way)
{
	if (!line.RunsBothWays() || way > 1 || line.stops.size() < 3) return {};
	const LineTurn turn = LineTurnOf(line);
	LineWayName name;
	name.via = way == 0 ? line.stops[1] : line.stops.back();
	if (way == 0 || turn == LineTurn::None) {
		name.turn = turn;
	} else {
		name.turn = turn == LineTurn::Clockwise ? LineTurn::Anticlockwise : LineTurn::Clockwise;
	}
	return name;
}

StringID LineWayString(LineTurn turn)
{
	switch (turn) {
		case LineTurn::Clockwise: return STR_LINE_WAY_CLOCKWISE;
		case LineTurn::Anticlockwise: return STR_LINE_WAY_ANTICLOCKWISE;
		default: return STR_LINE_WAY_VIA;
	}
}

CommandCost LineOtherWayRefusal(const Line &line)
{
	CommandCost error(STR_ERROR_LINE_OTHER_WAY);
	if (!IsLocalCompany()) return error;
	const LineWayName own = LineWayNameOf(line, 1);
	const LineWayName typed = LineWayNameOf(line, 0);
	const StringID noun = STR_LINE_NOUN_TRAIN + to_underlying(LineNounOf(line));
	error.SetEncodedMessage(GetEncodedString(STR_ERROR_LINE_OTHER_WAY, noun, LineWayString(own.turn), GetString(STR_STATION_NAME, own.via), LineWayString(typed.turn), GetString(STR_STATION_NAME, typed.via)));
	return error;
}

LineNoun LineNounOf(const Line &line)
{
	const Group *g = Group::GetIfValid(line.group);
	switch (g == nullptr ? VehicleType::Invalid : g->vehicle_type) {
		case VehicleType::Train: return LineNoun::Train;
		case VehicleType::Ship: return LineNoun::Ship;
		case VehicleType::Aircraft: return LineNoun::Aircraft;
		default: break;
	}
	const Vehicle *member = FirstLineMember(line);
	if (member != nullptr && member->type == VehicleType::Road) {
		const RoadVehicle *rv = RoadVehicle::From(member);
		if (RoadTypeIsTram(rv->roadtype)) return LineNoun::Tram;
		return rv->IsBus() ? LineNoun::Bus : LineNoun::Truck;
	}
	if (line.road_type != INVALID_ROADTYPE && RoadTypeIsTram(line.road_type)) return LineNoun::Tram;
	const Station *first = line.stops.empty() ? nullptr : Station::GetIfValid(line.stops.front());
	if (first != nullptr && first->bus_stops == nullptr && first->truck_stops != nullptr) return LineNoun::Truck;
	return LineNoun::Bus;
}

/**
 * How many vehicles each way of a loop both ways runs once a way with none takes one from a way with two or more at
 * the end stop, so the timetable already has the departures that vehicle takes. Any other line runs all on way 0.
 * With @p running only vehicles in service count.
 */
std::array<uint, 2> LineWayFleets(const Line &line, bool running)
{
	std::array<uint, 2> fleets = LineWayCounts(line, running);
	if (!line.RunsBothWays()) return fleets;
	for (uint8_t way = 0; way < 2; way++) {
		if (fleets[way] != 0 || fleets[1 - way] < 2) continue;
		fleets[way]++;
		fleets[1 - way]--;
	}
	return fleets;
}

bool LineEditFromOtherWay(const Line &line, const Vehicle *v)
{
	return LineVehicleWay(line, v) == 1 && LineWayCounts(line)[0] > 0;
}

const Vehicle *LineEditMember(const Line &line, VehicleID current)
{
	/* A vehicle whose record is gone is being sold or replaced, though it still sits in the group. */
	const auto may_edit = [&](VehicleID id) {
		return line.FindVehicle(id) != nullptr && IsLineMember(line, id) && !LineEditFromOtherWay(line, Vehicle::Get(id));
	};
	if (may_edit(current)) return Vehicle::Get(current);
	for (const LineVehicle &lv : line.vehicles) {
		if (may_edit(lv.vehicle)) return Vehicle::Get(lv.vehicle);
	}
	return nullptr;
}

std::optional<VehicleOrderID> LineStopOrder(const Line &line, StationID station, size_t call)
{
	const Vehicle *v = FirstLineMember(line);
	if (v == nullptr) return std::nullopt;
	const VehicleOrderID typed = LineTypedOrders(line, v);
	size_t seen = 0;
	for (VehicleOrderID i = 0; i < typed; i++) {
		const Order *order = v->GetOrder(i);
		if (!order->IsType(OT_GOTO_STATION) || order->GetDestination() != station) continue;
		if (seen++ == call) return i;
	}
	return std::nullopt;
}

/** Whether @p vehicle still runs on @p line: it exists and stays in the line's group. */
bool IsLineMember(const Line &line, VehicleID vehicle)
{
	const Vehicle *v = Vehicle::GetIfValid(vehicle);
	return v != nullptr && v->IsPrimaryVehicle() && v->group_id == line.group;
}

bool LineHasRunningMember(const Line &line)
{
	return std::ranges::any_of(line.vehicles, [&line](const LineVehicle &lv) { return IsLineMember(line, lv.vehicle) && IsRunningVehicle(Vehicle::Get(lv.vehicle)); });
}

CargoTypes LinePassengers(const Line &line)
{
	CargoTypes passengers{};
	for (const LineVehicle &lv : line.vehicles) {
		if (!IsLineMember(line, lv.vehicle)) continue;
		for (const Vehicle *u = Vehicle::Get(lv.vehicle); u != nullptr; u = u->Next()) {
			if (u->cargo_cap > 0 && IsCargoInClass(u->cargo_type, CargoClass::Passengers)) passengers.Set(u->cargo_type);
		}
	}
	return passengers;
}

Vehicle *FirstLineMember(const Line &line)
{
	for (const LineVehicle &lv : line.vehicles) {
		if (IsLineMember(line, lv.vehicle)) return Vehicle::Get(lv.vehicle);
	}
	return nullptr;
}

uint LineMemberCount(const Line &line)
{
	return static_cast<uint>(std::ranges::count_if(line.vehicles, [&](const LineVehicle &lv) { return IsLineMember(line, lv.vehicle); }));
}

/** Whether @p v stands at the end stop of the departure @p lv holds. */
static bool AtHeldEnd(const Line &line, const LineVehicle &lv, const Vehicle *v)
{
	if (!lv.held.IsValid() || line.stops.size() < 2 || lv.held.terminus >= line.Termini()) return false;
	return line.TerminusStation(lv.held.terminus) == v->last_station_visited;
}

/**
 * Whether @p v, loading at the terminus of the departure it holds, waits there over an hour through its line's shut
 * window.
 */
static bool WaitsTheNight(const Line &line, const LineVehicle &lv, const Vehicle *v, StateTicks now)
{
	if (lv.idle != LineIdle::None || !v->current_order.IsType(OT_LOADING) || !AtHeldEnd(line, lv, v)) return false;
	return lv.held.tick > now + LINE_IDLE_TICKS && LineShutBefore(line, now, lv.held.tick);
}

bool LineVehicleWaitsInDepot(const Vehicle *v)
{
	const Line *line = LineOfVehicle(v);
	if (line == nullptr) return false;
	const LineVehicle *lv = line->FindVehicle(v->index);
	return lv != nullptr && lv->idle == LineIdle::InDepot;
}

bool IsLineDepartureHeld(const Line &line, const LineDeparture &departure, VehicleID except)
{
	for (const LineVehicle &lv : line.vehicles) {
		/* A record whose vehicle left stays until the tick purges it, and holds nothing meanwhile. */
		if (lv.vehicle == except || !IsLineMember(line, lv.vehicle)) continue;
		/* A hold blocks others for the late window after its departure or its vehicle's arrival, whichever is later, so a stuck
		 * one never keeps a run from a late vehicle and two late ones never claim the same run. */
		if (lv.held == departure && _state_ticks <= std::max(lv.held.tick, lv.arrived_at) + LINE_LATE_TICKS) return true;
		if (lv.departed == departure) return true;
	}
	/* A run already made stays taken after its vehicle's next departure, so a late vehicle never runs it again. No vehicle leaves more than LINE_LATE_TICKS early. */
	for (auto it = line.taken.rbegin(); it != line.taken.rend() && it->left + LINE_LATE_TICKS >= departure.tick; ++it) {
		if (it->departure == departure) return true;
	}
	return false;
}

/** The earliest departure from @p terminus between @p from and @p to that no other vehicle holds. */
static LineDeparture FirstFreeDeparture(const Line &line, uint8_t terminus, StateTicks from, StateTicks to, VehicleID vehicle)
{
	for (const LineDeparture &departure : LineDepartures(line, terminus, from, to)) {
		if (!IsLineDepartureHeld(line, departure, vehicle)) return departure;
	}
	return {};
}

/**
 * The last departure from @p terminus between @p from and @p to that no other vehicle holds. A late vehicle runs the
 * latest one already due, so it is never more than a headway late, and keeps its own when every later one is taken.
 */
static LineDeparture LatestFreeDeparture(const Line &line, uint8_t terminus, StateTicks from, StateTicks to, VehicleID vehicle)
{
	const std::vector<LineDeparture> departures = LineDepartures(line, terminus, from, to);
	for (auto it = departures.rbegin(); it != departures.rend(); ++it) {
		if (!IsLineDepartureHeld(line, *it, vehicle)) return *it;
	}
	return {};
}

static Ticks RideTicksAt(VehicleType type, uint tiles, int kmh)
{
	const int64_t stock = tiles * TICKS_PER_TILE_AT_1_KMH / std::max(kmh, 1);
	return static_cast<Ticks>(DriveTicks(type, stock));
}

Ticks EstimateRideTicks(uint tiles, const Vehicle *v)
{
	return RideTicksAt(v->type, tiles, v->GetDisplayMaxSpeed());
}

std::string DebugClock(StateTicks tick)
{
	const uint16_t minute = LineMinuteOf(tick);
	return fmt::format("{:02}:{:02}", minute / 60, minute % 60);
}

/**
 * The drive between @p terminus and @p depot a vehicle at @p kmh plans with. It is the drive measured to that depot,
 * never under @p estimate, or a multiple of @p estimate while that depot has none.
 * @param line The line.
 * @param terminus The terminus the drive starts or ends at.
 * @param depot The depot the vehicle uses.
 * @param kmh The vehicle's top speed.
 * @param estimate The drive at top speed in a straight line.
 * @return The drive in ticks.
 */
static Ticks PlannedDepotDrive(const Line &line, uint8_t terminus, TileIndex depot, int kmh, Ticks estimate)
{
	const LineDepotDrive &measured = line.depot_drives[terminus];
	if (measured.ticks == 0 || measured.depot != depot) return LINE_DEPOT_UNMEASURED_FACTOR * estimate;
	/* Roads cap a faster vehicle, so it plans with the measured drive unchanged, and a slower one stretches it by speed. */
	const Ticks drive = kmh >= measured.kmh ? measured.ticks : measured.ticks * measured.kmh / std::max(kmh, 1);
	return std::max(drive, estimate);
}

/** Average a drive to @p depot at @p kmh into what @p terminus remembers, which starts again on another depot or top speed. */
static void RecordDepotDrive(Line &line, uint8_t terminus, TileIndex depot, int kmh, Ticks drive)
{
	LineDepotDrive &measured = line.depot_drives[terminus];
	const uint16_t speed = static_cast<uint16_t>(std::clamp<int>(kmh, 1, UINT16_MAX));
	if (measured.ticks == 0 || measured.depot != depot || measured.kmh != speed) {
		/* The depots a line's drives reach are where its vehicles are based. */
		if (measured.depot != depot) MarkPeepCompanyJobs({PeepCompanyMark::Depots, PeepCompanyMark::Stations});
		measured = {depot, drive, speed};
		return;
	}
	/* Averaged as the legs are, so one slow drive does not make every later depot trip look too long to fit. */
	measured.ticks = (measured.ticks * 3 + drive) / 4;
}

/** The tile @p v's depot drive is remembered by, where FindClosestDepot points: its depot's own tile, or an aircraft's airport. */
static TileIndex DepotDriveTile(const Vehicle *v)
{
	if (!IsDepotTile(v->tile)) return INVALID_TILE;
	if (v->type == VehicleType::Aircraft) return Station::GetByTile(v->tile)->xy;
	/* A ship waits on whichever of its depot's two tiles it entered. */
	return Depot::GetByTile(v->tile)->xy;
}

/** How long before a departure at @p terminus a vehicle waiting in a depot starts: its planned drive back (PlannedDepotDrive) and the margin. */
static Ticks DepotLeadTicks(const Line &line, const Vehicle *v, uint8_t terminus)
{
	const Station *st = line.stops.size() < 2 ? nullptr : Station::GetIfValid(line.TerminusStation(terminus));
	const int kmh = v->GetDisplayMaxSpeed();
	const Ticks estimate = st == nullptr ? 0 : EstimateRideTicks(DistanceManhattan(PeepPlace(v), st->xy), v);
	return PlannedDepotDrive(line, terminus, DepotDriveTile(v), kmh, estimate) + LINE_DEPOT_MARGIN_TICKS;
}

/** When a vehicle waiting in a depot starts for its held departure. */
static StateTicks DepotLeaveTick(const Line &line, const LineVehicle &lv, const Vehicle *v)
{
	if (!lv.held.IsValid()) return INVALID_STATE_TICKS;
	return lv.held.tick - DepotLeadTicks(line, v, lv.held.terminus);
}

static const Vehicle *LineFastestVehicle(const Line &line)
{
	const Vehicle *fastest = nullptr;
	for (const LineVehicle &lv : line.vehicles) {
		if (!IsLineMember(line, lv.vehicle)) continue;
		const Vehicle *v = Vehicle::Get(lv.vehicle);
		if (fastest == nullptr || v->GetDisplayMaxSpeed() > fastest->GetDisplayMaxSpeed()) fastest = v;
	}
	return fastest;
}

/** The longest flight between consecutive stops of a line through @p stops, squared as aircraft range is checked against it. */
static uint LongestFlightSquared(const std::vector<StationID> &stops, LineShape shape)
{
	uint longest = 0;
	const size_t legs = shape == LineShape::Loop ? stops.size() : stops.size() - 1;
	for (size_t i = 0; i < legs && stops.size() > 1; i++) {
		const Station *a = Station::GetIfValid(stops[i]);
		const Station *b = Station::GetIfValid(stops[(i + 1) % stops.size()]);
		if (a == nullptr || b == nullptr || a->airport.tile == INVALID_TILE || b->airport.tile == INVALID_TILE) continue;
		longest = std::max(longest, DistanceSquare(a->airport.tile, b->airport.tile));
	}
	return longest;
}

/** Whether @p v can fly every leg of a line through @p stops, as sharing the line's orders checks for a plane. */
static bool InRangeOfStops(const Vehicle *v, const std::vector<StationID> &stops, LineShape shape)
{
	if (v->type != VehicleType::Aircraft || Aircraft::From(v)->acache.cached_max_range == 0) return true;
	return LongestFlightSquared(stops, shape) <= Aircraft::From(v)->acache.cached_max_range_sqr;
}

/** The leg's usual wait for the track, the middle of its last ones, so one held run does not count. */
static Ticks LegWait(const Line &line, uint8_t terminus)
{
	std::array<Ticks, LINE_WAITS_KEPT> waits = line.wait_ticks[terminus];
	std::ranges::sort(waits);
	return waits[LINE_WAITS_KEPT / 2];
}

/** The stops a run from @p terminus calls at in turn, the far end last: round to the first on a loop, reversed from terminus 1. */
static std::vector<StationID> LegPath(const Line &line, uint8_t terminus)
{
	std::vector<StationID> path = line.stops;
	if (line.shape == LineShape::Loop) path.push_back(line.stops.front());
	if (terminus == 1) std::ranges::reverse(path);
	return path;
}

/** Tiles a run from @p terminus covers, stop to stop in a straight line, or nothing while a stop is gone. */
static std::optional<uint> LegTiles(const Line &line, uint8_t terminus)
{
	const std::vector<StationID> leg = LegPath(line, terminus);
	uint tiles = 0;
	for (size_t i = 1; i < leg.size(); i++) {
		const Station *a = Station::GetIfValid(leg[i - 1]);
		const Station *b = Station::GetIfValid(leg[i]);
		if (a == nullptr || b == nullptr) return std::nullopt;
		tiles += DistanceManhattan(a->xy, b->xy);
	}
	return tiles;
}

std::optional<Ticks> LineLegTicks(const Line &line, uint8_t terminus)
{
	if (terminus >= line.Termini() || line.stops.size() < 2) return std::nullopt;
	if (line.leg_ticks[terminus] > 0) return line.leg_ticks[terminus] + LegWait(line, terminus);
	const Vehicle *fastest = LineFastestVehicle(line);
	if (fastest == nullptr || fastest->GetDisplayMaxSpeed() == 0) return std::nullopt;
	const std::optional<uint> tiles = LegTiles(line, terminus);
	if (!tiles.has_value()) return std::nullopt;
	return EstimateRideTicks(*tiles, fastest);
}

Ticks LineLegGuess(const Line &line, uint8_t terminus)
{
	return RideTicksAt(Group::Get(line.group)->vehicle_type, LegTiles(line, terminus).value_or(0), LINE_GUESSED_KMH);
}

/**
 * The leg from @p terminus as a fleet grid spaces it. A meeting on single track holds whichever train comes second.
 * A small shift in the grid moves that hold to the other leg. So a there-and-back line of two or more vehicles plans
 * both legs with the second longest of both legs' last waits, which leaves out one held run.
 */
std::optional<Ticks> LineLegBudget(const Line &line, uint8_t terminus)
{
	const std::optional<Ticks> leg = LineLegTicks(line, terminus);
	if (!leg.has_value() || line.shape != LineShape::ThereAndBack || LineMemberCount(line) < 2) return leg;
	std::array<Ticks, 2 * LINE_WAITS_KEPT> waits{};
	std::ranges::copy(line.wait_ticks[0], waits.begin());
	std::ranges::copy(line.wait_ticks[1], waits.begin() + LINE_WAITS_KEPT);
	std::ranges::partial_sort(waits, waits.begin() + 2, std::greater{});
	return *leg - LegWait(line, terminus) + waits[1];
}

/** The order row behind each of @p line's stops, or nothing when no vehicle has them. */
static std::vector<const Order *> StopRows(const Line &line)
{
	std::vector<const Order *> rows;
	const Vehicle *v = FirstLineMember(line);
	if (v == nullptr || v->orders == nullptr) return rows;
	for (VehicleOrderID row = 0; row < LineTypedOrders(line, v); row++) {
		if (v->GetOrder(row)->IsType(OT_GOTO_STATION)) rows.push_back(v->GetOrder(row));
	}
	if (rows.size() != line.stops.size()) rows.clear();
	return rows;
}

/** When a run from @p terminus reaches each stop of its @p path, as measured. A stop no run reached yet gets its share of the leg by distance. */
static std::vector<Ticks> LegStopTicks(const Line &line, uint8_t terminus, Ticks leg, const std::vector<StationID> &path)
{
	std::vector<uint> distance(path.size(), 0);
	for (size_t i = 1; i < path.size(); i++) {
		const Station *a = Station::GetIfValid(path[i - 1]);
		const Station *b = Station::GetIfValid(path[i]);
		distance[i] = distance[i - 1] + ((a == nullptr || b == nullptr) ? 0 : DistanceManhattan(a->xy, b->xy));
	}
	const Ticks run = line.leg_ticks[terminus];
	const std::vector<Ticks> &measured = line.stop_ticks[terminus];
	std::vector<Ticks> reached(path.size(), 0);
	size_t known = 0;
	for (size_t i = 1; i < path.size(); i++) {
		Ticks at = leg;
		if (i + 1 < path.size()) {
			if (run == 0 || i >= measured.size() || measured[i] >= run) continue;
			at = static_cast<Ticks>(static_cast<int64_t>(measured[i]) * leg / run);
			if (at <= reached[known]) continue;
		}
		const uint apart = std::max(distance[i] - distance[known], 1U);
		for (size_t between = known + 1; between < i; between++) {
			reached[between] = reached[known] + static_cast<Ticks>(static_cast<int64_t>(at - reached[known]) * (distance[between] - distance[known]) / apart);
		}
		reached[i] = at;
		known = i;
	}
	return reached;
}

/**
 * The stops a run from @p terminus calls at in turn and when, the far end last. One it only passes is left out, and
 * with a @p cargo also one that neither loads nor unloads it.
 */
std::vector<LineCall> LineRunCalls(const Line &line, uint8_t terminus, CargoType cargo)
{
	const std::optional<Ticks> leg = LineLegTicks(line, terminus);
	if (!leg.has_value()) return {};
	const std::vector<StationID> path = LegPath(line, terminus);
	const std::vector<Ticks> reached = LegStopTicks(line, terminus, *leg, path);
	const std::vector<const Order *> rows = StopRows(line);
	std::vector<LineCall> calls;
	for (size_t i = 0; i < path.size(); i++) {
		LineCall call{path[i], reached[i]};
		if (!rows.empty()) {
			const Order &order = *rows[(terminus == 1 ? path.size() - 1 - i : i) % rows.size()];
			if (!IsCallOrder(order)) continue;
			if (cargo != INVALID_CARGO) {
				call.loads = order.GetCargoLoadType(cargo) != OrderLoadType::NoLoad;
				call.unloads = order.GetCargoUnloadType(cargo) != OrderUnloadType::NoUnload;
			}
			if (!call.loads && !call.unloads) continue;
		}
		calls.push_back(call);
	}
	return calls;
}

/** The kind of day @p line runs today, or of the next day with a run some vehicle takes. */
static std::optional<LineDays> NextDaysTaken(const Line &line)
{
	if (line.today.number == LINE_NO_DAY) return std::nullopt;
	const auto taken = [&](LineDays days) {
		return std::ranges::any_of(line.Plan(days).runs.marks, [](const std::vector<LineRunMark> &marks) { return std::ranges::find(marks, LineRunMark::Taken) != marks.end(); });
	};
	if (taken(line.today.kind)) return line.today.kind;
	const auto next = std::ranges::find_if(line.ahead, taken);
	return next == line.ahead.end() ? std::nullopt : std::optional(*next);
}

/** The hops of every running line with room for @p cargo, by the runs its vehicles make on a day as today's plan has it, or the next one's on a day with no run. */
LineHopHeadways FindLineHopHeadways(CargoType cargo)
{
	/* A thousandth of a run a day, so lines of different hours add up. */
	static constexpr uint64_t DAY_PARTS = static_cast<uint64_t>(LINE_DAY_MINUTES) * 1000;
	btree::btree_map<std::pair<StationID, StationID>, uint64_t> rates;
	for (const Line *line : Line::Iterate()) {
		if (!LinePassengers(*line).Test(cargo) || !LineHasRunningMember(*line)) continue;
		const std::optional<LineDays> days = NextDaysTaken(*line);
		if (!days.has_value()) continue;
		for (uint8_t terminus = 0; terminus < line->Termini(); terminus++) {
			const uint gap = LineRiderGap(*line, *days, terminus);
			if (gap == 0) continue;
			const std::vector<LineCall> calls = LineRunCalls(*line, terminus, cargo);
			/* A stop that loads nobody still has riders staying aboard on the hop after it. */
			for (size_t i = 1; i < calls.size(); i++) rates[{calls[i - 1].station, calls[i].station}] += DAY_PARTS / gap;
		}
	}
	LineHopHeadways headways;
	for (const auto &[hop, rate] : rates) headways[hop] = ClampTo<uint16_t>(std::max<uint64_t>(1, DAY_PARTS / rate));
	return headways;
}

/** When @p v reaches @p station: along its run's measured times when it left a terminus, else by distance at its speed. */
std::optional<StateTicks> LineArrivalEstimate(const Line &line, const LineVehicle &lv, const Vehicle *v, StationID station)
{
	const Station *st = Station::GetIfValid(station);
	if (st == nullptr) return std::nullopt;
	const StateTicks now = _state_ticks;
	if (lv.departed.IsValid() && lv.departed_at != INVALID_STATE_TICKS) {
		const std::vector<LineCall> calls = LineRunCalls(line, lv.departed.terminus);
		const auto call = std::ranges::find_if(calls.begin() + std::min<size_t>(1, calls.size()), calls.end(), [&](const LineCall &c) { return c.station == station; });
		if (call != calls.end() && lv.departed_at + call->offset >= now) return lv.departed_at + call->offset;
	}
	return now + EstimateRideTicks(DistanceManhattan(PeepPlace(v), st->xy), v);
}

/** The terminus whose order a vehicle is on, -1 between termini. */
static int VehicleTerminus(const Line &line, const Vehicle *v)
{
	const Order *order = v->GetOrder(v->cur_real_order_index);
	if (order == nullptr || !order->IsType(OT_GOTO_STATION)) return -1;
	const int schedule = order->GetDispatchScheduleIndex();
	return (schedule >= 0 && schedule < line.Termini()) ? schedule : -1;
}

void ProjectSchedules(const Line &line)
{
	Vehicle *v = FirstLineMember(line);
	if (v == nullptr || v->orders == nullptr) return;
	const LineDayView today = TimetableOfDay(line, line.today.number);
	for (uint8_t t = 0; t < line.Termini() && t < v->orders->GetScheduledDispatchScheduleCount(); t++) {
		std::vector<DispatchSlot> slots;
		for (const uint16_t offset : std::span(today.runs->minutes[t]).first(today.kept[t])) slots.push_back({static_cast<uint32_t>(offset * LINE_MINUTE_TICKS), 0, 0});
		DispatchSchedule &ds = v->orders->GetDispatchScheduleByIndex(t);
		ds.SetScheduledDispatchDuration(LINE_DAY_TICKS);
		ds.SetScheduledDispatchStartTick(today.opens);
		ds.SetScheduledDispatch(std::move(slots));
		ds.SetScheduledDispatchDelay(LINE_LATE_TICKS);
		ds.SetScheduledDispatchLastDispatch(INVALID_SCHEDULED_DISPATCH_OFFSET);
		ds.UpdateScheduledDispatch(nullptr);
	}
	SetTimetableWindowsDirty(v, STWDF_SCHEDULED_DISPATCH);
}

static void SignUpVehicle(Line &line, LineVehicle &lv, Vehicle *v);
static void KeepOnLine(const Line &line, LineVehicle &lv, Vehicle *v, std::string_view why);
static void SetLeavingEmpty(Vehicle *v);
static void SetDoorsForNight(const Line &line, const LineVehicle &lv, Vehicle *v, StateTicks now);
static void DropSecondTerminus(Line &line);

bool SendToIdleDepot(Vehicle *v)
{
	const DepotCommandFlags service{DepotCommandFlag::Service, DepotCommandFlag::DontCancel};
	AutoRestoreBackup trip(_line_depot_trip, true);
	const CommandCost sent = Command<Commands::SendVehicleToDepot>::Do(DoCommandFlag::Execute, v->index, service, INVALID_TILE);
	if (sent.Failed() || !v->current_order.IsType(OT_GOTO_DEPOT)) return false;
	/* It parks only in the depot its drive was planned to, never in one a train reverses through on the way. */
	v->current_order.SetDepotExtraFlags({OrderDepotExtraFlag::Specific});
	/* The search found a way from here, and a lost flag left from before would read as this trip's depot falling out of reach. */
	v->HandlePathfindingResult(true);
	return true;
}

/** Send a line vehicle to wait in the nearest depot, as one with no departure soon does. @p from is the terminus it stands at, -1 anywhere else. */
static void SendToIdle(const Line &line, LineVehicle &lv, Vehicle *v, int from)
{
	if (lv.idle == LineIdle::InDepot || !SendToIdleDepot(v)) return;
	lv.idle = LineIdle::ToDepot;
	lv.idle_since = _state_ticks;
	lv.idle_from = from >= 0 ? static_cast<uint8_t>(from) : LINE_NO_TERMINUS;
	Debug(misc, 3, "line,{},vehicle {} sent to its depot {} {} at {}, holds {}", line.index, v->index, TileX(v->dest_tile), TileY(v->dest_tile), DebugClock(_state_ticks),
			lv.held.IsValid() ? fmt::format("{} at terminus {}", DebugClock(lv.held.tick), lv.held.terminus) : "nothing");
}

/** Whether @p order is a jump that always jumps, the kind the line closes each way of a loop both ways with. */
static bool IsUnconditionalJump(const Order &order)
{
	return order.IsType(OT_CONDITIONAL) && order.GetConditionVariable() == OrderConditionVariable::Unconditionally;
}

/** Whether two rows are the same call or both a jump, so the generated rows keep the row and take only its new options. */
static bool SameKind(const Order &a, const Order &b)
{
	/* An edit to the typed rows shifts a jump's target, which AimOtherWayJumps sets again, so the row itself stays. */
	if (IsUnconditionalJump(a) || IsUnconditionalJump(b)) return IsUnconditionalJump(a) && IsUnconditionalJump(b);
	return a.GetType() == b.GetType() && a.GetDestination() == b.GetDestination();
}

/** Whether two rows run alike, so a generated row needs no update from its typed one. */
static bool SameRow(const Order &a, const Order &b)
{
	if (IsUnconditionalJump(a) && IsUnconditionalJump(b)) return true;
	if (!a.Equals(b) || a.GetRefitCargo() != b.GetRefitCargo() || a.GetWaitTime() != b.GetWaitTime() || a.IsWaitTimetabled() != b.IsWaitTimetabled() ||
			a.IsWaitFixed() != b.IsWaitFixed() || a.GetLeaveType() != b.GetLeaveType() || a.GetRoadVehTravelDirection() != b.GetRoadVehTravelDirection()) {
		return false;
	}
	for (CargoType cargo{}; cargo < NUM_CARGO; cargo++) {
		if (a.GetCargoLoadType(cargo) != b.GetCargoLoadType(cargo) || a.GetCargoUnloadType(cargo) != b.GetCargoUnloadType(cargo)) return false;
	}
	return true;
}

/** The typed rows of @p v's list that call at a stop or pass a waypoint, in order. */
static std::vector<VehicleOrderID> TypedCallRows(const Line &line, const Vehicle *v)
{
	std::vector<VehicleOrderID> rows;
	const VehicleOrderID typed = LineTypedOrders(line, v);
	for (VehicleOrderID i = 0; i < typed; i++) {
		const Order *order = v->GetOrder(i);
		if (order->IsType(OT_GOTO_STATION) || order->IsType(OT_GOTO_WAYPOINT)) rows.push_back(i);
	}
	return rows;
}

/** The places in @p rows that call at a station rather than pass a waypoint. */
static std::vector<size_t> StationCalls(const Vehicle *v, const std::vector<VehicleOrderID> &rows)
{
	std::vector<size_t> calls;
	for (size_t k = 0; k < rows.size(); k++) {
		if (v->GetOrder(rows[k])->IsType(OT_GOTO_STATION)) calls.push_back(k);
	}
	return calls;
}

/** The far end of typed calls that already retrace their way out, so the calls after it can go. */
static std::optional<VehicleOrderID> TypedTurnRow(const Vehicle *v, const std::vector<VehicleOrderID> &rows)
{
	if (rows.size() < 3) return std::nullopt;
	const size_t last = rows.size() - 1;
	/* Calls past the middle mirror those before it, the first call not repeated when the count back is odd. */
	const size_t middle = (last + 1) / 2;
	/* The far end is a stop, and a turn back at the first call is a list that repeats, A B A B, which has none. */
	const Order *turn = v->GetOrder(rows[middle]);
	if (!turn->IsType(OT_GOTO_STATION) || turn->GetDestination() == v->GetOrder(rows[0])->GetDestination()) return std::nullopt;
	for (size_t k = 1; k <= last - middle; k++) {
		if (v->GetOrder(rows[middle + k])->GetDestination() != v->GetOrder(rows[middle - k])->GetDestination()) return std::nullopt;
	}
	return rows[middle];
}

/** A copy of a typed row for the rows the line makes, which time their own legs and take no end's schedule. */
static Order MadeRow(const Order &typed)
{
	Order row(typed);
	row.SetTravelTimetabled(false);
	row.SetTravelTime(0);
	row.SetTravelFixed(false);
	row.SetDispatchScheduleIndex(-1);
	return row;
}

/**
 * The way back a there and back list runs after its typed rows: the station calls between the two end stops in
 * reverse. It passes no waypoints, since one typed for the way out sits on the outbound track of a double line.
 */
static std::vector<Order> WayBackRows(const Vehicle *v, const std::vector<VehicleOrderID> &rows)
{
	std::vector<Order> way_back;
	const std::vector<size_t> stations = StationCalls(v, rows);
	if (stations.size() < 2) return way_back;
	for (size_t k = stations.back() - 1; k > stations.front(); k--) {
		if (v->GetOrder(rows[k])->IsType(OT_GOTO_STATION)) way_back.push_back(MadeRow(*v->GetOrder(rows[k])));
	}
	return way_back;
}

/**
 * The rows a loop both ways runs after its typed rows @p rows: a jump back to the first typed row, then the other way,
 * the first stop's call and the other calls in reverse, and a jump back to that first call. The other way passes no
 * waypoints and calls at no depot, as the way back does.
 */
static std::vector<Order> OtherWayRows(const Vehicle *v, const std::vector<VehicleOrderID> &rows)
{
	std::vector<Order> other;
	const std::vector<size_t> stations = StationCalls(v, rows);
	if (stations.size() < 3) return other;
	auto add_jump = [&]() {
		Order &jump = other.emplace_back();
		jump.MakeConditional(0);
		jump.SetConditionVariable(OrderConditionVariable::Unconditionally);
		/* A timetabled jump lets the departure boards follow it. */
		jump.SetWaitTimetabled(true);
	};
	add_jump();
	for (size_t n = 0; n < stations.size(); n++) {
		const size_t k = stations[n == 0 ? 0 : stations.size() - n];
		other.push_back(MadeRow(*v->GetOrder(rows[k])));
	}
	add_jump();
	return other;
}

/**
 * Give generated station row @p row of @p v's list the options of @p from in place, as the order and timetable commands
 * would, so vehicles bound for it or loading there keep it. The row keeps its travel times, speed limit, occupancy and
 * dispatch schedule, which belong to its own leg and end.
 */
static void UpdateRow(const Line &line, Vehicle *v, VehicleOrderID row, const Order &from)
{
	Order *order = v->GetOrder(row);
	Order updated(from);
	updated.SetTravelTime(order->GetTravelTime());
	updated.SetTravelTimetabled(order->IsTravelTimetabled());
	updated.SetTravelFixed(order->IsTravelFixed());
	updated.SetMaxSpeed(order->GetMaxSpeed());
	updated.SetOccupancy(order->GetOccupancy());
	updated.SetDispatchScheduleIndex(order->GetDispatchScheduleIndex());
	if (SameRow(*order, updated)) return;
	const Ticks timetabled_delta = static_cast<Ticks>(updated.GetTimetabledWait()) - static_cast<Ticks>(order->GetTimetabledWait());
	const Ticks total_delta = static_cast<Ticks>(updated.GetWaitTime()) - static_cast<Ticks>(order->GetWaitTime());
	*order = updated;
	v->orders->UpdateTimetableDuration(timetabled_delta);
	v->orders->UpdateTotalDuration(total_delta);
	const bool per_cargo = order->GetLoadType() == OrderLoadType::CargoTypeLoad || order->GetUnloadType() == OrderUnloadType::CargoTypeUnload;
	for (Vehicle *u = v->FirstShared(); u != nullptr; u = u->NextShared()) {
		InvalidateVehicleOrder(u, VIWD_MODIFY_ORDERS);
		if (u->cur_real_order_index != row || !(u->current_order.IsType(OT_GOTO_STATION) || u->current_order.IsAnyLoadingType())) continue;
		/* The fields CmdModifyOrder, CmdOrderRefit and CmdChangeTimetable carry over to a vehicle already on the row. */
		u->current_order.SetUnloadType(order->GetUnloadType());
		for (CargoType cargo{}; per_cargo && cargo < NUM_CARGO; cargo++) u->current_order.SetUnloadType(order->GetCargoUnloadTypeRaw(cargo), cargo);
		u->current_order.SetRefit(order->GetRefitCargo());
		u->current_order.SetWaitTime(order->GetWaitTime());
		u->current_order.SetWaitTimetabled(order->IsWaitTimetabled());
		u->current_order.SetWaitFixed(order->IsWaitFixed());
		if (u->current_order.IsType(OT_GOTO_STATION)) u->current_order.SetRoadVehTravelDirection(order->GetRoadVehTravelDirection());
		/* One leaving its terminus empty for a depot keeps both its no-load flag and its early leave from LeaveTerminusEmpty. */
		const LineVehicle *lv = line.FindVehicle(u->index);
		if (lv != nullptr && (lv->idle == LineIdle::Pending || lv->idle == LineIdle::Sending)) continue;
		if (lv == nullptr || !WaitsTheNight(line, *lv, u, _state_ticks)) u->current_order.SetLoadType(order->GetLoadType());
		for (CargoType cargo{}; per_cargo && cargo < NUM_CARGO; cargo++) u->current_order.SetLoadType(order->GetCargoLoadTypeRaw(cargo), cargo);
		u->current_order.SetLeaveType(order->GetLeaveType());
	}
}

/** Cells in the table SetWayBack fills for the longest common run, past which rows between the matching ends are made anew. */
static constexpr size_t WAY_BACK_DIFF_CELLS = 1 << 20;

/**
 * Make the generated rows after the typed ones @p rows. A row that is still the same call stays and takes its new
 * options in place, so only calls added or dropped insert or delete a row and shift the vehicles bound past it.
 */
static void SetWayBack(Line &line, Vehicle *v, const std::vector<Order> &rows)
{
	const VehicleOrderID typed = LineTypedOrders(line, v);
	const size_t old_size = v->GetNumOrders() - typed;
	auto old_row = [&](size_t i) -> const Order & { return *v->GetOrder(static_cast<VehicleOrderID>(typed + i)); };
	/* Matching the ends one by one ignores which rows vehicles are on, so it only shrinks a list too long for the table. */
	const bool whole = (old_size + 1) * (rows.size() + 1) <= WAY_BACK_DIFF_CELLS;
	size_t head = 0;
	while (!whole && head < old_size && head < rows.size() && SameKind(old_row(head), rows[head])) head++;
	size_t tail = 0;
	while (!whole && tail < old_size - head && tail < rows.size() - head && SameKind(old_row(old_size - 1 - tail), rows[rows.size() - 1 - tail])) tail++;

	/* The new row each old row stays as: both ends as they match, the rows between by their longest common run. */
	std::vector<std::optional<size_t>> stays(old_size);
	for (size_t i = 0; i < head; i++) stays[i] = i;
	for (size_t k = 0; k < tail; k++) stays[old_size - 1 - k] = rows.size() - 1 - k;
	const size_t old_mid = old_size - head - tail;
	const size_t new_mid = rows.size() - head - tail;
	if (old_mid > 0 && new_mid > 0 && (old_mid + 1) * (new_mid + 1) <= WAY_BACK_DIFF_CELLS) {
		/* A row a vehicle is on outweighs all other rows, since deleting it cancels that vehicle's loading or sends it past the stop. */
		std::vector<uint32_t> weight(old_mid, 1);
		for (const Vehicle *u = v->FirstShared(); u != nullptr; u = u->NextShared()) {
			const size_t at = u->cur_real_order_index;
			if (at >= typed + head && at < typed + head + old_mid) weight[at - typed - head] = static_cast<uint32_t>(new_mid) + 2;
		}
		const size_t width = new_mid + 1;
		std::vector<uint32_t> common((old_mid + 1) * width);
		for (size_t i = old_mid; i-- > 0;) {
			for (size_t j = new_mid; j-- > 0;) {
				const bool alike = SameKind(old_row(head + i), rows[head + j]);
				const uint32_t skip = std::max(common[(i + 1) * width + j], common[i * width + j + 1]);
				common[i * width + j] = alike ? std::max(skip, common[(i + 1) * width + j + 1] + weight[i]) : skip;
			}
		}
		for (size_t i = 0, j = 0; i < old_mid && j < new_mid;) {
			const uint32_t best = common[i * width + j];
			if (SameKind(old_row(head + i), rows[head + j]) && best == common[(i + 1) * width + j + 1] + weight[i]) {
				stays[head + i] = head + j;
				i++;
				j++;
			} else if (common[(i + 1) * width + j] == best) {
				i++;
			} else {
				j++;
			}
		}
	}

	std::vector<bool> kept(rows.size());
	for (size_t i = old_size; i-- > 0;) {
		if (stays[i].has_value()) {
			kept[*stays[i]] = true;
		} else {
			DeleteOrder(v, static_cast<VehicleOrderID>(typed + i));
		}
	}
	/* The rows left are the kept ones in order, so each new row goes in at its own place. */
	for (size_t j = 0; j < rows.size(); j++) {
		const VehicleOrderID row = static_cast<VehicleOrderID>(typed + j);
		if (kept[j]) {
			UpdateRow(line, v, row, rows[j]);
		} else {
			InsertOrder(v, Order(rows[j]), row);
		}
	}
	line.way_back = v->GetNumOrders() - typed;
}

/** Aim the jump closing each way of a loop both ways at that way's first row. */
static void AimOtherWayJumps(const Line &line, Vehicle *v)
{
	if (!line.both_ways || line.way_back < 2) return;
	const VehicleOrderID typed = LineTypedOrders(line, v);
	Order *closing_typed = v->GetOrder(typed);
	Order *closing_other = v->GetOrder(v->GetNumOrders() - 1);
	if (closing_typed == nullptr || !IsUnconditionalJump(*closing_typed) || !IsUnconditionalJump(*closing_other)) return;
	if (closing_typed->GetConditionSkipToOrder() == 0 && closing_other->GetConditionSkipToOrder() == typed + 1) return;
	closing_typed->SetConditionSkipToOrder(0);
	closing_other->SetConditionSkipToOrder(typed + 1);
	for (const Vehicle *u = v->FirstShared(); u != nullptr; u = u->NextShared()) InvalidateVehicleOrder(u, VIWD_MODIFY_ORDERS);
}

/** The station rows of @p v's list from @p first up to @p end, in order. */
static std::vector<VehicleOrderID> StationRows(const Vehicle *v, VehicleOrderID first, VehicleOrderID end)
{
	std::vector<VehicleOrderID> rows;
	for (VehicleOrderID i = first; i < end; i++) {
		if (v->GetOrder(i)->IsType(OT_GOTO_STATION)) rows.push_back(i);
	}
	return rows;
}

/** Which of @p rows, one way's rows in list order, @p v is bound for: the one its order is on, else the next, else round to the first. */
static size_t HeadedCall(const Vehicle *v, const std::vector<VehicleOrderID> &rows)
{
	for (size_t k = 0; k < rows.size(); k++) {
		if (rows[k] >= v->cur_real_order_index) return k;
	}
	return 0;
}

/**
 * Put @p v on row @p row of its list. A vehicle under way drives on to the same stop, and one loading goes on from the
 * row after. One moved while its arrival is timed keeps its timetable row, which the timing then measures.
 */
static void MoveVehicleRow(Vehicle *v, VehicleOrderID row, bool timing = false)
{
	v->cur_implicit_order_index = row;
	v->cur_real_order_index = row;
	if (!timing) v->cur_timetable_order_index = INVALID_VEH_ORDER_ID;
	InvalidateVehicleOrder(v, VIWD_MODIFY_ORDERS);
}

/**
 * Move @p v to way @p to of its loop both ways, bound for the stop it was bound for. Call k of one way is call
 * (n - k) % n of the other, and a list an edit left out of step falls back to the first call at that stop.
 */
static void SwitchVehicleWay(const Line &line, Vehicle *v, uint8_t to)
{
	const VehicleOrderID typed = LineTypedOrders(line, v);
	const std::vector<VehicleOrderID> typed_rows = StationRows(v, 0, typed);
	const std::vector<VehicleOrderID> other_rows = StationRows(v, typed + 1, v->GetNumOrders());
	const std::vector<VehicleOrderID> &from_rows = to == 1 ? typed_rows : other_rows;
	const std::vector<VehicleOrderID> &to_rows = to == 1 ? other_rows : typed_rows;
	if (from_rows.empty() || to_rows.empty()) return;
	const size_t calls = from_rows.size();
	const size_t from_call = HeadedCall(v, from_rows);
	size_t to_call = std::min((calls - from_call) % calls, to_rows.size() - 1);
	const DestinationID station = v->GetOrder(from_rows[from_call])->GetDestination();
	if (v->GetOrder(to_rows[to_call])->GetDestination() != station) {
		const auto same = std::ranges::find_if(to_rows, [&](VehicleOrderID row) { return v->GetOrder(row)->GetDestination() == station; });
		if (same != to_rows.end()) to_call = static_cast<size_t>(same - to_rows.begin());
	}
	MoveVehicleRow(v, to_rows[to_call]);
}

/** Let go of what @p lv held on the way it left, so it claims on the way it runs now. */
static void ForgetWay(LineVehicle &lv)
{
	lv.held = {};
	lv.depot_leave = INVALID_STATE_TICKS;
}

/** Move every vehicle on the other way of a loop both ways to its stop on the typed way, while the other way's rows still exist. */
static std::vector<VehicleID> JoinWays(Line &line)
{
	std::vector<VehicleID> moved;
	if (!line.RunsBothWays()) return moved;
	for (LineVehicle &lv : line.vehicles) {
		if (!IsLineMember(line, lv.vehicle)) continue;
		Vehicle *u = Vehicle::Get(lv.vehicle);
		if (LineVehicleWay(line, u) != 1) continue;
		SwitchVehicleWay(line, u, 0);
		ForgetWay(lv);
		moved.push_back(lv.vehicle);
	}
	return moved;
}

/**
 * Give vehicles that changed way their departures where no arrival claims one: in a depot, or loading at the end stop
 * of their new way.
 */
static void SignUpMoved(Line &line, const std::vector<VehicleID> &moved)
{
	for (VehicleID id : moved) {
		LineVehicle *lv = line.FindVehicle(id);
		if (lv == nullptr || !IsLineMember(line, id)) continue;
		Vehicle *u = Vehicle::Get(id);
		const bool at_end = u->current_order.IsType(OT_LOADING) && VehicleTerminus(line, u) >= 0;
		if (lv->idle == LineIdle::InDepot || at_end) SignUpVehicle(line, *lv, u);
	}
}

/** The rows [first, end) of each way of @p v's list: a loop both ways runs the typed rows up to the jump closing them, then the other way. */
static std::vector<std::pair<VehicleOrderID, VehicleOrderID>> LineWayRows(const Line &line, const Vehicle *v)
{
	const VehicleOrderID count = v->GetNumOrders();
	if (!line.RunsBothWays() || line.way_back < 2) return {{0, count}};
	const VehicleOrderID typed = LineTypedOrders(line, v);
	return {{0, typed + 1}, {typed + 1, count}};
}

/** Where each line vehicle on @p v's list is, read as stops, so a rebuilt list can put it back on its leg (RestoreLinePlaces). */
static std::vector<LinePlace> LinePlaces(const Line &line, const Vehicle *v)
{
	std::vector<LinePlace> places;
	if (v->orders == nullptr) return places;
	const std::vector<std::pair<VehicleOrderID, VehicleOrderID>> ways = LineWayRows(line, v);
	for (const LineVehicle &lv : line.vehicles) {
		if (!IsLineMember(line, lv.vehicle)) continue;
		const Vehicle *u = Vehicle::Get(lv.vehicle);
		const VehicleOrderID at = u->cur_real_order_index;
		if (u->orders != v->orders || at >= v->GetNumOrders()) continue;
		const auto way = std::ranges::find_if(ways, [&](const auto &rows) { return at >= rows.first && at < rows.second; });
		if (way == ways.end()) continue;
		const std::vector<VehicleOrderID> rows = StationRows(v, way->first, way->second);
		if (rows.empty()) continue;
		/* Past the way's last stop it is bound for the first, round the jump or the end of the list. */
		const size_t bound = static_cast<size_t>(std::ranges::lower_bound(rows, at) - rows.begin()) % rows.size();
		LinePlace &place = places.emplace_back();
		place.vehicle = lv.vehicle;
		for (size_t k = 0; k < rows.size(); k++) place.stops.push_back(v->GetOrder(rows[(bound + k) % rows.size()])->GetDestination());
		const Order *order = v->GetOrder(at);
		if (order->IsType(OT_GOTO_WAYPOINT) || order->IsType(OT_GOTO_DEPOT)) {
			place.on_type = order->GetType();
			place.on_destination = order->GetDestination();
		}
	}
	return places;
}

/** Put every vehicle on a row the line made onto the first row, so deleting the made rows ends no loading, until RestoreLinePlaces puts it back on its leg. */
static void ParkOffMadeRows(const Line &line, Vehicle *v)
{
	const VehicleOrderID typed = LineTypedOrders(line, v);
	if (typed == 0) return;
	for (Vehicle *u = v->FirstShared(); u != nullptr; u = u->NextShared()) {
		if (u->cur_real_order_index >= typed) MoveVehicleRow(u, 0);
	}
}

/**
 * Put each vehicle in @p places on its leg of @p v's rebuilt list: the stop it left followed by the stop it is bound
 * for, on the way whose stops match its own furthest round that leg, and on its waypoint or depot row there if the leg
 * still has it. A leg the list lost falls back to its stop followed by the one after, then its stop, then the stop
 * after the one it left.
 */
static void RestoreLinePlaces(const Line &line, Vehicle *v, const std::vector<LinePlace> &places)
{
	if (v->orders == nullptr) return;
	const std::vector<std::pair<VehicleOrderID, VehicleOrderID>> ways = LineWayRows(line, v);
	std::vector<std::vector<VehicleOrderID>> way_stops;
	for (const auto &[first, end] : ways) way_stops.push_back(StationRows(v, first, end));
	for (const LinePlace &place : places) {
		Vehicle *u = Vehicle::GetIfValid(place.vehicle);
		if (u == nullptr || u->orders != v->orders || place.stops.empty()) continue;
		const size_t length = place.stops.size();
		/* Ranked by how much of the leg matches, then by how many stops round it match too. */
		std::pair<int, size_t> best_rank{-1, 0};
		size_t best_way = 0;
		size_t best_call = 0;
		for (size_t w = 0; w < way_stops.size(); w++) {
			const std::vector<VehicleOrderID> &rows = way_stops[w];
			const size_t calls = rows.size();
			auto stop = [&](size_t k) { return v->GetOrder(rows[k % calls])->GetDestination(); };
			const size_t reach = std::min(length, calls);
			for (size_t q = 0; q < calls; q++) {
				size_t ahead = 0;
				while (ahead < reach && stop(q + ahead) == place.stops[ahead]) ahead++;
				size_t behind = 0;
				while (behind < reach && stop(q + 2 * calls - 1 - behind) == place.stops[length - 1 - behind]) behind++;
				int tier = -1;
				if (ahead >= 1 && behind >= 1) {
					tier = 3;
				} else if (ahead >= 2) {
					tier = 2;
				} else if (ahead == 1) {
					tier = 1;
				} else if (behind >= 1) {
					tier = 0;
				}
				const std::pair<int, size_t> rank{tier, ahead + behind};
				if (tier < 0 || rank <= best_rank) continue;
				best_rank = rank;
				best_way = w;
				best_call = q;
			}
		}
		if (best_rank.first < 0) continue;
		const std::vector<VehicleOrderID> &rows = way_stops[best_way];
		VehicleOrderID row = rows[best_call];
		if (best_rank.first == 3 && place.on_type != OT_NOTHING) {
			/* Its waypoint or depot row lies between the stop it left and the one it is bound for, round the way's end if need be. */
			const auto [first, end] = ways[best_way];
			VehicleOrderID r = rows[(best_call + rows.size() - 1) % rows.size()];
			for (VehicleOrderID steps = first; steps < end; steps++) {
				r = r + 1 < end ? r + 1 : first;
				if (r == rows[best_call]) break;
				const Order *order = v->GetOrder(r);
				if (order->GetType() != place.on_type || order->GetDestination() != place.on_destination) continue;
				row = r;
				break;
			}
		}
		if (u->cur_real_order_index != row) MoveVehicleRow(u, row);
	}
}

/**
 * Balance a loop that runs both ways to half its vehicles on the other way, the smaller half when odd, and return those
 * moved. Those in a depot or bound for their way's first stop switch first, since they switch at the end without
 * turning, then those nearest it, which turn at the stop they are bound for.
 */
static std::vector<VehicleID> SplitWays(Line &line)
{
	struct Candidate {
		bool away;
		size_t call;
		VehicleID vehicle;
		auto operator<=>(const Candidate &other) const = default;
	};
	std::array<std::vector<Candidate>, 2> ways;
	for (const LineVehicle &lv : line.vehicles) {
		if (!IsLineMember(line, lv.vehicle)) continue;
		const Vehicle *u = Vehicle::Get(lv.vehicle);
		const uint8_t way = LineVehicleWay(line, u);
		const VehicleOrderID typed = LineTypedOrders(line, u);
		const std::vector<VehicleOrderID> rows = way == 0 ? StationRows(u, 0, typed) : StationRows(u, typed + 1, u->GetNumOrders());
		const size_t call = HeadedCall(u, rows);
		ways[way].push_back({lv.idle != LineIdle::InDepot && call != 0, call, lv.vehicle});
	}
	const size_t half = (ways[0].size() + ways[1].size()) / 2;
	const uint8_t from = ways[1].size() < half ? 0 : 1;
	const size_t switching = from == 0 ? half - ways[1].size() : ways[1].size() - half;
	std::vector<Candidate> &candidates = ways[from];
	std::ranges::sort(candidates);
	candidates.resize(switching);
	std::vector<VehicleID> moved;
	for (const Candidate &candidate : candidates) {
		SwitchVehicleWay(line, Vehicle::Get(candidate.vehicle), static_cast<uint8_t>(1 - from));
		ForgetWay(*line.FindVehicle(candidate.vehicle));
		moved.push_back(candidate.vehicle);
	}
	std::ranges::sort(moved);
	return moved;
}

/** Give each end stop's row in @p v's list its dispatch schedule and no other row one, through the timetable commands. */
static void AssignEndSchedules(const Line &line, Vehicle *v)
{
	if (v->orders == nullptr) return;
	const DoCommandFlags exec{DoCommandFlag::Execute};
	while (v->orders->GetScheduledDispatchScheduleCount() > line.Termini()) {
		if (Command<Commands::SchDispatchRemoveSchedule>::Do(exec, v->index, v->orders->GetScheduledDispatchScheduleCount() - 1).Failed()) break;
	}
	while (v->orders->GetScheduledDispatchScheduleCount() < line.Termini()) {
		if (Command<Commands::SchDispatchAddNewSchedule>::Do(exec, v->index, _state_ticks, LINE_DAY_TICKS).Failed()) break;
	}
	/* Read from the list, since an edit calls this before the line's tick reads the stops again. */
	const bool runs = StationRows(v, 0, LineTypedOrders(line, v)).size() >= 2;
	std::array<std::optional<VehicleOrderID>, 2> ends{};
	for (uint8_t t = 0; t < line.Termini() && runs; t++) ends[t] = LineEndOrder(line, v, t);
	for (VehicleOrderID i = 0; i < v->GetNumOrders(); i++) {
		if (v->GetOrder(i)->GetDispatchScheduleIndex() < 0 || ends[0] == i || ends[1] == i) continue;
		Command<Commands::ChangeTimetable>::Do(exec, v->index, i, MTF_ASSIGN_SCHEDULE, UINT32_MAX, {});
	}
	for (uint8_t t = 0; t < line.Termini(); t++) {
		if (!ends[t].has_value()) continue;
		const Order *end = v->GetOrder(*ends[t]);
		if (end->GetWaitTime() != 0 || !end->IsWaitTimetabled()) Command<Commands::ChangeTimetable>::Do(exec, v->index, *ends[t], MTF_WAIT_TIME, 0, {});
		if (end->GetDispatchScheduleIndex() != t) Command<Commands::ChangeTimetable>::Do(exec, v->index, *ends[t], MTF_ASSIGN_SCHEDULE, t, {});
	}
	if (!v->vehicle_flags.Test(VehicleFlag::ScheduledDispatch)) Command<Commands::SchDispatchSetEnabled>::Do(exec, v->index, true);
}

/** The end @p v loads at, or -1 when it loads at no end or at a stop its row no longer names. */
static int LoadingEnd(const Line &line, const Vehicle *v)
{
	if (!v->current_order.IsType(OT_LOADING)) return -1;
	const Order *row = v->GetOrder(v->cur_real_order_index);
	if (row == nullptr || row->GetDestination() != v->last_station_visited) return -1;
	return VehicleTerminus(line, v);
}

/** What an edit to a line's list can move: the stop each end's row names, and the end each vehicle loading on it loads at. */
struct LineEnds {
	std::array<std::optional<DestinationID>, 2> stops{};
	std::vector<std::pair<VehicleID, int>> loading;
};

/** Read @p v's list before an edit settles, while its rows still carry the schedules of the ends they were. */
static LineEnds RecordEnds(const Line &line, const Vehicle *v)
{
	LineEnds ends;
	for (VehicleOrderID i = 0; i < v->GetNumOrders(); i++) {
		const Order *order = v->GetOrder(i);
		const int t = order->GetDispatchScheduleIndex();
		if (order->IsType(OT_GOTO_STATION) && t >= 0 && t < 2 && !ends.stops[t].has_value()) ends.stops[t] = order->GetDestination();
	}
	for (const LineVehicle &lv : line.vehicles) {
		const bool idling = lv.idle == LineIdle::Pending || lv.idle == LineIdle::Sending;
		if ((lv.idle != LineIdle::None && !idling) || !IsLineMember(line, lv.vehicle)) continue;
		const Vehicle *u = Vehicle::Get(lv.vehicle);
		if (u->orders == v->orders && u->current_order.IsType(OT_LOADING)) ends.loading.emplace_back(lv.vehicle, LoadingEnd(line, u));
	}
	return ends;
}

/**
 * Give the end rows of @p v's list their schedules (AssignEndSchedules), then settle the vehicles on it against
 * @p before. A hold goes only when the end it names moved, the vehicle stood loading at that end and it is no end any
 * more, or on a loop both ways it is on the other way, since a vehicle holds its departure on the whole run to its
 * end. One loading at a new end signs up there, where no arrival will claim for it. One leaving its end empty for a
 * depot stays on the line once its stop is no end.
 */
static void SyncEnds(Line &line, Vehicle *v, const LineEnds &before)
{
	AssignEndSchedules(line, v);
	std::array<std::optional<DestinationID>, 2> after{};
	for (uint8_t t = 0; t < line.Termini(); t++) {
		const std::optional<VehicleOrderID> end = LineEndOrder(line, v, t);
		if (end.has_value()) after[t] = v->GetOrder(*end)->GetDestination();
	}
	for (LineVehicle &lv : line.vehicles) {
		if (!IsLineMember(line, lv.vehicle)) continue;
		Vehicle *u = Vehicle::Get(lv.vehicle);
		if (u->orders != v->orders) continue;
		const auto loaded = std::ranges::find(before.loading, lv.vehicle, &std::pair<VehicleID, int>::first);
		const bool loading = loaded != before.loading.end() && u->current_order.IsType(OT_LOADING);
		int was = loading ? loaded->second : -1;
		const int now_at = loading ? LoadingEnd(line, u) : -1;
		bool dropped = false;
		if (lv.held.IsValid()) {
			const uint8_t t = lv.held.terminus;
			const bool end_moved = t >= line.Termini() || before.stops[t] != after[t];
			const bool left_end = was == t && now_at != t;
			const bool other_way = line.RunsBothWays() && t != LineVehicleWay(line, u);
			if (end_moved || left_end || other_way) {
				lv.held = {};
				u->lateness_counter = 0;
				dropped = true;
			}
		}
		if (!loading) continue;
		if (lv.idle != LineIdle::None) {
			/* An order or timetable edit to its row gives it the row's loading back. */
			if (now_at >= 0) {
				SetLeavingEmpty(u);
				continue;
			}
			KeepOnLine(line, lv, u, "its stop is no end any more");
			was = -1;
		}
		if (now_at >= 0 && (now_at != was || dropped)) SignUpVehicle(line, lv, u);
	}
}

/** The order command batch running now (LineEditBatch): its line, the list it edits, and that list before its first edit. */
struct LineBatch {
	uint depth = 0;
	LineID line = LineID::Invalid();
	VehicleID vehicle = VehicleID::Invalid();
	bool edited = false; ///< An edit since the batch started or its line last synced, so it settles at its end.
	LineEnds before;
};
static LineBatch _line_batch;

/** Give the second terminus of a line that just got one the first's typed times, where it has none. */
static void MirrorMissingLists(Line &line)
{
	for (LinePlan &plan : line.plans) plan.mirror |= plan.lists[1].empty();
}

/**
 * Make a line's order list whole after its orders changed, as its owner: every vehicle shares it, a there and back
 * list runs its way back after the typed rows, the stops are read from the typed rows, and each end stop gets its
 * dispatch schedule (DESIGN.md Lines and timetables). With @p legs, from a command that rebuilt the list, each
 * vehicle goes back on its leg.
 */
static void SyncLineOrders(Line &line, const LineLegs *legs = nullptr)
{
	LineEditScope editing;
	MarkPeepCompanyJobs({PeepCompanyMark::Depots, PeepCompanyMark::Stations});
	line.orders_stale = false;
	/* The measured rides and depot drives belong to the old stops. */
	line.leg_ticks = {};
	line.stop_ticks = {};
	line.wait_ticks = {};
	line.depot_drives = {};
	Vehicle *v = FirstLineMember(line);
	if (v == nullptr) return;
	for (LineVehicle &lv : line.vehicles) {
		if (lv.vehicle == v->index || !IsLineMember(line, lv.vehicle)) continue;
		Vehicle *u = Vehicle::Get(lv.vehicle);
		if (u->orders == v->orders) continue;
		/* One that cannot share the list waits in a depot rather than run on its old orders. */
		if (Command<Commands::CloneOrder>::Do(DoCommandFlag::Execute, CO_SHARE, u->index, v->index).Failed()) SendToIdle(line, lv, u, -1);
	}
	const bool batched = _line_batch.depth != 0 && _line_batch.line == line.index;
	const LineEnds before = batched ? _line_batch.before : RecordEnds(line, v);

	line.way_back = std::min(line.way_back, v->GetNumOrders());
	for (VehicleOrderID i = LineTypedOrders(line, v); i-- > 0;) {
		const Order *order = v->GetOrder(i);
		/* A removed stop leaves a dummy row, and implicit rows date from before the vehicle ran on the line. */
		if (order->IsType(OT_DUMMY) || order->IsType(OT_IMPLICIT)) DeleteOrder(v, i);
	}
	std::vector<VehicleOrderID> rows = TypedCallRows(line, v);
	std::vector<Order> way_back;
	std::vector<VehicleID> moved;
	/* Typed rows that already come back are the way back, so the line makes them instead: first a call back at the
	 * first stop, which the jump closing a loop both ways repeats, then the calls that retrace the way out. Depots
	 * and other rows stay where they were typed. */
	for (std::vector<size_t> stations = StationCalls(v, rows); line.MakesRows() && stations.size() >= 3; stations = StationCalls(v, rows)) {
		const VehicleOrderID closing = rows[stations.back()];
		if (v->GetOrder(closing)->GetDestination() != v->GetOrder(rows[stations.front()])->GetDestination()) break;
		DeleteOrder(v, closing);
		rows = TypedCallRows(line, v);
	}
	if (line.shape == LineShape::ThereAndBack) {
		const std::optional<VehicleOrderID> turn = TypedTurnRow(v, rows);
		for (size_t k = rows.size(); turn.has_value() && k-- > 0 && rows[k] > *turn;) DeleteOrder(v, rows[k]);
		if (turn.has_value()) rows = TypedCallRows(line, v);
		way_back = WayBackRows(v, rows);
	} else if (line.both_ways) {
		way_back = OtherWayRows(v, rows);
	}
	/* The order commands keep a list within the cap, which SetWayBack needs, since a list cut short loses its closing jump. */
	const size_t room = MAX_VEH_ORDER_ID - LineTypedOrders(line, v);
	if (line.both_ways && way_back.size() > room) way_back.clear();
	/* Fewer than three stops run alike both ways, so the other way sleeps until a third comes, and then takes half the fleet. */
	/* A command that stripped the made rows first knows from its snapshot whether the line ran both ways. */
	const bool ran_both_ways = legs != nullptr ? legs->ran_both_ways : line.RunsBothWays();
	const bool sleeps = line.both_ways && ran_both_ways && way_back.empty();
	const bool wakes = line.both_ways && !ran_both_ways && !way_back.empty();
	if (sleeps) {
		moved = JoinWays(line);
		DropSecondTerminus(line);
	}
	way_back.resize(std::min(way_back.size(), room));
	if (legs != nullptr) ParkOffMadeRows(line, v);
	SetWayBack(line, v, way_back);
	AimOtherWayJumps(line, v);
	if (legs != nullptr) RestoreLinePlaces(line, v, legs->places);
	if (wakes) moved = SplitWays(line);

	line.stops.clear();
	const VehicleOrderID typed = LineTypedOrders(line, v);
	for (VehicleOrderID i = 0; i < typed; i++) {
		const Order *order = v->GetOrder(i);
		if (order->IsType(OT_GOTO_STATION)) line.stops.push_back(order->GetDestination().ToStationID());
	}
	if (wakes) MirrorMissingLists(line);
	SyncEnds(line, v, before);
	if (batched) {
		_line_batch.edited = false;
		_line_batch.before = RecordEnds(line, v);
	}
	/* The other way's departures exist before a vehicle the split moved there signs up for one. */
	LinePlansChanged(line, wakes);

	for (LineVehicle &lv : line.vehicles) {
		/* The run under way is on the old stops, so it times no leg. */
		lv.departed_at = INVALID_STATE_TICKS;
		if (!IsLineMember(line, lv.vehicle)) continue;
		Vehicle *u = Vehicle::Get(lv.vehicle);
		if (line.stops.size() < 2) {
			/* Nothing left to run, so the vehicles wait in a depot until the line has stops again. */
			lv.held = {};
			SendToIdle(line, lv, u, -1);
		} else if (lv.idle == LineIdle::InDepot && !lv.held.IsValid()) {
			SignUpVehicle(line, lv, u);
		}
	}
	SignUpMoved(line, moved);
	AnnounceSharedService(v);
	InvalidateLineWindows(line.index);
}

/** Write the stops an empty line kept onto its first vehicle back, as plain non-stop calls, then sync the list. */
static bool WriteStopsAsOrders(Line &line)
{
	LineEditScope editing;
	AnnounceHold hold;
	Vehicle *v = FirstLineMember(line);
	if (v == nullptr) return false;
	const DoCommandFlags exec{DoCommandFlag::Execute};
	line.way_back = 0;
	for (StationID station : line.stops) {
		Order order;
		order.MakeGoToStation(station);
		/* A train's GUI default is a client setting, which a command must not read. */
		order.SetStopLocation(OrderStopLocation::FarEnd);
		if (v->IsGroundVehicle()) order.SetNonStopType(ONSF_NO_STOP_AT_INTERMEDIATE_STATIONS);
		const InsertOrderCmdData insert(v->index, v->GetNumOrders(), order);
		if (CmdInsertOrder(exec, insert).Failed()) {
			Command<Commands::DeleteOrder>::Do(exec, v->index, INVALID_VEH_ORDER_ID);
			return false;
		}
	}
	SyncLineOrders(line);
	return true;
}

void OnVehicleOrdersDummied(const Vehicle *v)
{
	Line *line = LineOfOrders(v);
	if (line != nullptr) OnLineOrdersEdited(*line, v);
}

bool LineRowsFit(const Line &line, const Vehicle *v, uint added)
{
	if (!line.MakesRows()) return v->GetNumOrders() + added <= MAX_VEH_ORDER_ID;
	/* Counted on the typed rows, which stay right while the made rows wait for the tick. A loop both ways adds two jumps. */
	return (LineTypedOrders(line, v) + added) * 2 + 2 <= MAX_VEH_ORDER_ID;
}

CommandCost CheckLineTimetableEdit(const Line &line, const Vehicle *v, VehicleOrderID order, ModifyTimetableFlags mtf)
{
	if (LineEditFromOtherWay(line, v)) return LineOtherWayRefusal(line);
	if (order >= LineTypedOrders(line, v)) return CommandCost(STR_ERROR_LINE_WAY_BACK_ROW);
	if (mtf == MTF_ASSIGN_SCHEDULE) return CommandCost(STR_ERROR_LINE_SETS_DEPARTURES);
	if (mtf != MTF_WAIT_TIME) return CommandCost();
	for (uint8_t t = 0; t < line.Termini(); t++) {
		if (LineEndOrder(line, v, t) == order) return CommandCost(STR_ERROR_LINE_SETS_DEPARTURES);
	}
	return CommandCost();
}

CommandCost CheckLineDispatchEdit(const Vehicle *v)
{
	if (LineOfOrders(v) == nullptr) return CommandCost();
	return CommandCost(STR_ERROR_LINE_SETS_DEPARTURES);
}

/** Aim the jumps and settle the ends of @p v's list against @p before, as the line's owner, since vehicles run the edit before the line's tick syncs it. */
static void SettleLineEdit(Line &line, Vehicle *v, const LineEnds &before)
{
	LineEditScope editing;
	AutoRestoreBackup cur_company(_current_company, line.GetOwner());
	AimOtherWayJumps(line, v);
	SyncEnds(line, v, before);
	/* CmdModifyOrder copied the row's load type to the vehicles on it, which would board riders until the line's next minute. */
	for (const LineVehicle &lv : line.vehicles) {
		Vehicle *u = Vehicle::GetIfValid(lv.vehicle);
		if (u == nullptr || !u->current_order.IsType(OT_LOADING)) continue;
		if (lv.idle == LineIdle::Pending || lv.idle == LineIdle::Sending) {
			u->current_order.SetLoadType(OrderLoadType::NoLoad);
		} else if (lv.idle == LineIdle::None) {
			SetDoorsForNight(line, lv, u, _state_ticks);
		}
	}
}

void OnLineOrdersEdited(Line &line, const Vehicle *edited)
{
	line.orders_stale = true;
	InvalidateLineWindows(line.index);
	if (_line_batch.depth != 0 && _line_batch.line == line.index) {
		_line_batch.edited = true;
		return;
	}
	Vehicle *v = Vehicle::Get(edited->index);
	if (v->orders == nullptr) return;
	SettleLineEdit(line, v, RecordEnds(line, v));
}

LineEditBatch::LineEditBatch(const Vehicle *v)
{
	if (_line_batch.depth++ != 0) return;
	const Line *line = LineOfOrders(v);
	_line_batch.line = line != nullptr ? line->index : LineID::Invalid();
	_line_batch.vehicle = v->index;
	_line_batch.edited = false;
	_line_batch.before = line != nullptr ? RecordEnds(*line, v) : LineEnds{};
}

LineEditBatch::~LineEditBatch()
{
	if (--_line_batch.depth != 0 || !_line_batch.edited) return;
	_line_batch.edited = false;
	Line *line = Line::GetIfValid(_line_batch.line);
	Vehicle *v = Vehicle::GetIfValid(_line_batch.vehicle);
	if (line == nullptr || v == nullptr || v->orders == nullptr) return;
	SettleLineEdit(*line, v, _line_batch.before);
}

LineLegs StripLineWayBack(Line &line, Vehicle *v)
{
	LineLegs legs{LinePlaces(line, v), line.RunsBothWays()};
	ParkOffMadeRows(line, v);
	const VehicleOrderID typed = LineTypedOrders(line, v);
	for (VehicleOrderID i = v->GetNumOrders(); i-- > typed;) DeleteOrder(v, i);
	line.way_back = 0;
	OnLineOrdersEdited(line, v);
	return legs;
}

void RestoreLineWays(Line &line, const LineLegs &legs)
{
	SyncLineOrders(line, &legs);
}

CommandCost JoinLineBySharing(DoCommandFlags flags, const Line &line, VehicleID vehicle)
{
	return Command<Commands::LineVehicle>::Do(flags, line.index, vehicle, true);
}

CommandCost LeaveLineForOrders(DoCommandFlags flags, Line &line, Vehicle *v)
{
	return Command<Commands::LineVehicle>::Do(flags, line.index, v->index, false);
}

static void ResumeLoading(Vehicle *v);

/** Free a vehicle as it leaves @p line: start one the line stopped in a depot, and let one at its end load and leave as its row says. */
static void ReleaseVehicle(const Line &line, const LineVehicle &lv)
{
	Vehicle *v = Vehicle::GetIfValid(lv.vehicle);
	if (v == nullptr) return;
	/* A move into another line's group signs it up there first, so a wait at an end is that line's now. */
	const Line *group_line = LineOfGroup(v->group_id);
	const bool on_other_line = group_line != nullptr && group_line != &line;
	if (!on_other_line && LoadingEnd(line, v) >= 0 && (lv.held.IsValid() || lv.idle != LineIdle::None)) {
		/* Its wait for the line's departure and its doors shut for the night would keep it there with no line to run. */
		ResumeLoading(v);
		return;
	}
	if (lv.idle != LineIdle::InDepot || !v->vehstatus.Test(VehState::Stopped) || !v->IsChainInDepot()) return;
	AutoRestoreBackup cur_company(_current_company, v->owner);
	Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, v->index, false);
}

/**
 * Purge vehicles that left the line's group or were sold. One that left while others stay, by any group move, takes a
 * copy of the orders off the line's dispatch, so the next rebuild and the line's departures leave it alone.
 */
void PurgeLineVehicles(Line &line)
{
	LineEditScope editing;
	std::vector<VehicleID> left;
	const size_t purged = std::erase_if(line.vehicles, [&](const LineVehicle &lv) {
		if (IsLineMember(line, lv.vehicle)) return false;
		ReleaseVehicle(line, lv);
		const Vehicle *v = Vehicle::GetIfValid(lv.vehicle);
		if (v != nullptr && v->IsPrimaryVehicle()) left.push_back(lv.vehicle);
		return true;
	});
	if (purged == 0) return;
	InvalidateLineWindows(line.index);
	/* A vehicle off the line is based at its own depot again. */
	MarkPeepCompanyJobs({PeepCompanyMark::Depots, PeepCompanyMark::Stations});
	const Vehicle *first = FirstLineMember(line);
	if (first == nullptr) return;
	for (VehicleID id : left) {
		const Vehicle *v = Vehicle::Get(id);
		if (v->orders == nullptr || v->orders != first->orders) continue;
		AutoRestoreBackup cur_company(_current_company, v->owner);
		/* A failed copy leaves it on the shared list, where turning dispatch off stops the whole line's. */
		if (Command<Commands::CloneOrder>::Do(DoCommandFlag::Execute, CO_COPY, id, first->index).Failed()) continue;
		Command<Commands::SchDispatchSetEnabled>::Do(DoCommandFlag::Execute, id, false);
	}
}

/** Make @p v, loading at its terminus, take nobody on and leave as soon as it unloaded. */
static void SetLeavingEmpty(Vehicle *v)
{
	v->current_order.SetLoadType(OrderLoadType::NoLoad);
	v->current_order.SetLeaveType(OLT_LEAVE_EARLY);
}

/** Leave the terminus empty: everyone aboard gets off (LineVehicleUnloadsAll), nobody boards, and it leaves early. */
static void LeaveTerminusEmpty(LineVehicle &lv, Vehicle *v)
{
	lv.idle = LineIdle::Pending;
	SetLeavingEmpty(v);
	v->lateness_counter = 0;
}

/** End the wait of @p v, loading at the terminus of its held departure, at that departure's tick, as timetable_cmd.cpp does at arrival. */
static void WaitForHeld(const LineVehicle &lv, Vehicle *v)
{
	const Ticks until = (lv.held.tick - _state_ticks).AsTicks();
	v->lateness_counter = static_cast<int32_t>(v->current_order.GetTimetabledWait()) - static_cast<int32_t>(v->current_order_time) - until;
}

/** Whether anything rides on @p v. A vehicle that turns idle after it began loading cannot unload any of it any more. */
static bool CargoAboard(const Vehicle *v)
{
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->cargo.StoredCount() > 0) return true;
	}
	return false;
}

/** Whether something aboard @p v keeps it out of the depot, where only a line on call takes its freight along. */
static bool AboardKeepsOut(const Line &line, const Vehicle *v)
{
	if (!LineOnCall(line)) return CargoAboard(v);
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->cargo.StoredCount() > 0 && !IsFreightCargo(u->cargo_type)) return true;
	}
	return false;
}

/** Undo the order flags LeaveTerminusEmpty set on @p v, so it loads and waits as its row says. */
static void ResumeLoading(Vehicle *v)
{
	v->lateness_counter = 0;
	const Order *order = v->GetOrder(v->cur_real_order_index);
	if (order == nullptr) return;
	v->current_order.SetLoadType(order->GetLoadType());
	v->current_order.SetLeaveType(order->GetLeaveType());
}

/**
 * Undo LeaveTerminusEmpty for a vehicle that stays on the line after all. Holding its departure here, it loads again
 * and waits for it. Holding none, it goes on at once, as one with no depot does (LineClaimDeparture).
 */
static void KeepOnLine(const Line &line, LineVehicle &lv, Vehicle *v, std::string_view why)
{
	lv.idle = LineIdle::None;
	lv.gives_way = false;
	ResumeLoading(v);
	if (!lv.held.IsValid() || static_cast<int>(lv.held.terminus) != VehicleTerminus(line, v)) {
		Debug(misc, 3, "line,{},vehicle {} goes on at {} with no departure here, {}", line.index, v->index, DebugClock(_state_ticks), why);
		return;
	}
	Debug(misc, 3, "line,{},vehicle {} stays at its terminus at {} for {}, {}", line.index, v->index, DebugClock(_state_ticks), DebugClock(lv.held.tick), why);
	WaitForHeld(lv, v);
}

ClosestDepot IdleDepot(const Vehicle *v)
{
	AutoRestoreBackup trip(_line_depot_trip, true);
	return v->FindClosestDepot();
}

/** How long @p v takes to drive to @p depot, stay there for @p rest and drive back to @p terminus. */
static Ticks DepotTripTicks(const Line &line, const Vehicle *v, uint8_t terminus, TileIndex depot, Ticks rest)
{
	const Ticks estimate = EstimateRideTicks(DistanceManhattan(PeepPlace(v), depot), v);
	const Ticks trip = PlannedDepotDrive(line, terminus, depot, v->GetDisplayMaxSpeed(), estimate);
	return 2 * trip + LINE_DEPOT_MARGIN_TICKS + rest;
}

/** Whether @p v has time before its held departure, if any, for a trip to @p depot. */
static bool DepotTripFits(const Line &line, const LineVehicle &lv, const Vehicle *v, TileIndex depot, StateTicks now)
{
	if (!lv.held.IsValid()) return true;
	const Ticks needed = DepotTripTicks(line, v, lv.held.terminus, depot, lv.gives_way ? 0 : LINE_DEPOT_REST_TICKS);
	if (lv.held.tick > now + needed) return true;
	Debug(misc, 3, "line,{},vehicle {} at {} has no time for a depot trip of {} min before {} at terminus {}", line.index, v->index,
			DebugClock(now), needed / PEEP_TICKS_PER_MINUTE, DebugClock(lv.held.tick), lv.held.terminus);
	return false;
}

/**
 * Send a vehicle at a terminus to wait in a depot when its departure is missing, or over an hour away with room for the
 * drive there, a rest and the drive back: everyone aboard gets off (LineVehicleUnloadsAll), it takes nobody on, then
 * leaves for the depot (LineHoldForDepot). Otherwise it waits in the stop.
 */
static bool IdleIfFar(const Line &line, LineVehicle &lv, Vehicle *v, StateTicks now)
{
	if (lv.held.IsValid() && lv.held.tick <= now + LINE_IDLE_TICKS) return false;
	const ClosestDepot depot = IdleDepot(v);
	if (!depot.found || !DepotTripFits(line, lv, v, depot.location, now)) return false;
	LeaveTerminusEmpty(lv, v);
	return true;
}

/** The terminus a vehicle reaches next: the one whose order it is on, else the far end of its last departure, -1 if neither. */
static int HeadingTerminus(const Line &line, const LineVehicle &lv, const Vehicle *v)
{
	const int at = VehicleTerminus(line, v);
	if (at >= 0) return at;
	if (!lv.departed.IsValid() || lv.departed_at == INVALID_STATE_TICKS) return -1;
	return line.NextTerminus(lv.departed.terminus);
}

/** The first departure from @p terminus after @p from left over once each vehicle heading there with no hold takes one. */
static LineDeparture UncoveredDeparture(const Line &line, uint8_t terminus, StateTicks from, VehicleID except)
{
	uint coming = 0;
	for (const LineVehicle &other : line.vehicles) {
		if (other.vehicle == except || other.held.IsValid() || !IsLineMember(line, other.vehicle)) continue;
		if (HeadingTerminus(line, other, Vehicle::Get(other.vehicle)) == terminus) coming++;
	}
	for (const LineDeparture &departure : LineDepartures(line, terminus, from, LineClaimUntil(line, terminus, _state_ticks))) {
		if (IsLineDepartureHeld(line, departure, except)) continue;
		if (coming == 0) return departure;
		coming--;
	}
	return {};
}

/**
 * The departure at the other terminus a vehicle with nothing here within the hour runs empty for: one nobody heading
 * there covers, sooner than the next one here nobody covers (DESIGN.md Lines and timetables, uneven timetables).
 */
static LineDeparture EmptyRunDeparture(const Line &line, const LineVehicle &lv, uint8_t terminus, StateTicks now)
{
	if (line.shape != LineShape::ThereAndBack || (lv.held.IsValid() && lv.held.tick <= now + LINE_IDLE_TICKS)) return {};
	const std::optional<Ticks> leg = LineLegTicks(line, terminus);
	if (!leg.has_value()) return {};
	const LineDeparture there = UncoveredDeparture(line, 1 - terminus, now + *leg + LINE_TURNAROUND_TICKS, lv.vehicle);
	if (!there.IsValid()) return {};
	const LineDeparture here = UncoveredDeparture(line, terminus, now, lv.vehicle);
	return (!here.IsValid() || there.tick < here.tick) ? there : LineDeparture{};
}

/** Add the passengers and freight loaded since the vehicle last reached a terminus to the departure it left on. */
static void CountRiders(Line &line, LineVehicle &lv)
{
	const uint32_t riders = std::exchange(lv.riders, 0);
	const uint32_t load = std::exchange(lv.load, 0);
	const uint32_t fullest = std::exchange(lv.fullest, 0);
	if ((riders == 0 && load == 0) || !lv.departed.IsValid()) return;
	CountLineRun(line, lv.departed, riders, fullest);
	for (auto it = line.taken.rbegin(); it != line.taken.rend(); ++it) {
		if (it->vehicle != lv.vehicle || it->departure != lv.departed) continue;
		it->riders += riders;
		it->load = ClampTo<uint32_t>(static_cast<uint64_t>(it->load) + load);
		return;
	}
}

/** Keep @p entry in @p line's taken list sorted by when each left, and drop entries from before its yesterday or past LINE_TAKEN_KEPT. */
static void RecordTaken(Line &line, const LineTaken &entry)
{
	line.taken.insert(std::ranges::upper_bound(line.taken, entry.left, {}, &LineTaken::left), entry);
	/* The window shows all of yesterday's riders however often the line runs. */
	const StateTicks two_days_ago = _state_ticks - 2 * LINE_DAY_TICKS;
	const StateTicks oldest = line.yesterday.number == LINE_NO_DAY ? two_days_ago : std::min(two_days_ago, LineDayStart(line, line.yesterday.number));
	auto kept = std::ranges::find_if(line.taken, [&](const LineTaken &taken) { return taken.left >= oldest; });
	if (line.taken.end() - kept > static_cast<ptrdiff_t>(LINE_TAKEN_KEPT)) kept = line.taken.end() - LINE_TAKEN_KEPT;
	line.taken.erase(line.taken.begin(), kept);
}

/**
 * Mark the departure @p lv holds as stayed in, so no other vehicle takes it, as with a run made. Then hold the first
 * free departure from @p terminus at @p from or later instead.
 */
static void StayIn(Line &line, LineVehicle &lv, uint8_t terminus, StateTicks from, std::string_view where)
{
	const StateTicks now = _state_ticks;
	/* Left at its time, never before, since a taken entry blocks its departure only from LINE_LATE_TICKS before it left. */
	LineTaken entry{lv.held, lv.vehicle, std::max(now, lv.held.tick)};
	entry.stayed_in = true;
	RecordTaken(line, entry);
	lv.stayed_in = true;
	lv.let_go = false;
	lv.held = FirstFreeDeparture(line, terminus, from, LineClaimUntil(line, terminus, now), lv.vehicle);
	Debug(misc, 3, "line,{},vehicle {} stays {} at {} for {} at terminus {}, holds {}", line.index, lv.vehicle, where, DebugClock(now), DebugClock(entry.departure.tick),
			entry.departure.terminus, lv.held.IsValid() ? DebugClock(lv.held.tick) : "nothing");
	UpdateFreightPlans(Vehicle::Get(lv.vehicle));
}

/**
 * Whether the departure @p v holds runs: always on a line that carries passengers or mail, else when its call says so. Its freight is planned when it does.
 * One that @p leaves_empty for the other end asks without what waits at its own stop, which it would drive away from.
 */
static bool AnswersCall(const Line &line, LineVehicle &lv, const Vehicle *v, bool leaves_empty = false)
{
	const StationID passed = leaves_empty ? v->last_station_visited : StationID::Invalid();
	if (LineOnCall(line)) {
		const FreightCall call = AskFreightCall(v, passed);
		const bool runs = call.Runs(lv.let_go);
		Debug(misc, 3, "line,{},vehicle {} asks at {} for {}: {},{}", line.index, v->index, DebugClock(_state_ticks), DebugClock(lv.held.tick), runs ? "runs" : "stays", FreightCallText(call));
		if (!runs) return false;
	}
	lv.stayed_in = false;
	PlanFreightRun(v, passed);
	return true;
}

/** Nobody is stuck behind @p lv any more. */
static void ForgetHeldUp(LineVehicle &lv)
{
	lv.held_up = VehicleID::Invalid();
	lv.held_up_from = INVALID_STATE_TICKS;
	lv.held_up_last = INVALID_STATE_TICKS;
}

/** A measured run @p kept with @p run averaged in, 3 to 1, or @p run alone when it is the first. */
static Ticks AverageRun(Ticks kept, Ticks run)
{
	return kept == 0 ? run : (kept * 3 + run) / 4;
}

void OnLineVehicleAtStop(const Vehicle *v)
{
	Line *line = LineOfVehicle(v);
	if (line == nullptr || line->orders_stale) return;
	const LineVehicle *lv = line->FindVehicle(v->index);
	if (lv == nullptr || !lv->departed.IsValid() || lv->departed_at == INVALID_STATE_TICKS) return;
	const uint8_t terminus = lv->departed.terminus;
	const std::optional<VehicleOrderID> start = LineEndOrder(*line, v, terminus);
	if (!start.has_value()) return;
	const std::vector<StationID> path = LegPath(*line, terminus);
	size_t place = 0;
	VehicleOrderID row = *start;
	while (row != v->cur_real_order_index && place < path.size()) {
		row = (row + 1) % v->GetNumOrders();
		if (row == *start) return;
		if (v->GetOrder(row)->IsType(OT_GOTO_STATION)) place++;
	}
	/* The far end's run is the leg's, measured when the vehicle claims its next departure there. */
	if (place == 0 || place + 1 >= path.size() || path[place] != v->last_station_visited) return;
	const Ticks ride = (_state_ticks - lv->departed_at).AsTicks();
	std::vector<Ticks> &measured = line->stop_ticks[terminus];
	measured.resize(path.size());
	measured[place] = AverageRun(measured[place], ride - std::min(lv->track_wait, ride));
}

std::optional<LineClaim> LineClaimDeparture(Vehicle *v, int schedule_index)
{
	Line *line = LineOfVehicle(v);
	if (line == nullptr) return std::nullopt;
	LineVehicle *lv = line->FindVehicle(v->index);
	if (lv == nullptr || schedule_index < 0 || schedule_index >= line->Termini()) return LineClaim{INVALID_STATE_TICKS, -1, schedule_index};
	uint8_t terminus = static_cast<uint8_t>(schedule_index);
	const StateTicks now = _state_ticks;
	lv->arrived_at = now;

	const bool ran_departure = lv->departed_at != INVALID_STATE_TICKS && lv->departed.IsValid();
	if (ran_departure) {
		const uint8_t from = lv->departed.terminus;
		const uint8_t expected = line->NextTerminus(from);
		if (terminus == expected) {
			const Ticks ride = (now - lv->departed_at).AsTicks();
			const Ticks wait = std::min(lv->track_wait, ride);
			const Ticks run = ride - wait;
			Ticks &leg = line->leg_ticks[from];
			leg = AverageRun(leg, run);
			std::array<Ticks, LINE_WAITS_KEPT> &waits = line->wait_ticks[from];
			std::shift_right(waits.begin(), waits.end(), 1);
			waits[0] = wait;
		}
		lv->departed_at = INVALID_STATE_TICKS;
	}
	/* A run that left with no departure, or before its own, boarded nobody the timetable counts. */
	if (ran_departure) {
		CountRiders(*line, *lv);
	} else {
		lv->riders = 0;
		lv->load = 0;
		lv->fullest = 0;
	}
	lv->boarding.fill(0);
	ForgetHeldUp(*lv);
	lv->gives_way = false;
	const bool ran_empty = lv->idle == LineIdle::EmptyRun;
	lv->idle = LineIdle::None;

	/* A way left with no vehicle takes one from the other at the end stop both share, the only place a vehicle changes way. */
	const std::array<uint, 2> ways = LineWayCounts(*line);
	if (line->RunsBothWays() && ways[1 - terminus] == 0 && ways[terminus] >= 2) {
		const uint8_t other = static_cast<uint8_t>(1 - terminus);
		const std::optional<VehicleOrderID> end_row = LineEndOrder(*line, v, other);
		/* Before the line's tick syncs an edit, the other way's end can be another stop or lack its schedule. */
		const bool shared_end = end_row.has_value() && v->GetOrder(*end_row)->GetDestination() == v->GetOrder(v->cur_real_order_index)->GetDestination() &&
				v->GetOrder(*end_row)->GetDispatchScheduleIndex() == other;
		if (shared_end) {
			Debug(misc, 3, "line,{},vehicle {} changes to way {}, which has no vehicle", line->index, v->index, other);
			MoveVehicleRow(v, *end_row, true);
			ForgetWay(*lv);
			terminus = other;
		}
	}

	const bool held_here = lv->held.IsValid() && lv->held.terminus == terminus;
	if (held_here && now > lv->held.tick) {
		/* A late vehicle runs the latest departure already due, or the next one when that is nearer, so a hold from last night waits for the morning's first. */
		const LineDeparture due = LatestFreeDeparture(*line, terminus, lv->held.tick, now, v->index);
		const LineDeparture next = FirstFreeDeparture(*line, terminus, now, LineClaimUntil(*line, terminus, now), v->index);
		const bool next_nearer = next.IsValid() && (!due.IsValid() || (next.tick - now).base() < (now - due.tick).base());
		const LineDeparture runs = next_nearer ? next : due;
		if (runs != lv->held) {
			Debug(misc, 3, "line,{},vehicle {} reached terminus {} {} min after its departure at {}, runs the one at {}", line->index, v->index, terminus,
					(now - lv->held.tick).base() / PEEP_TICKS_PER_MINUTE, DebugClock(lv->held.tick), runs.IsValid() ? DebugClock(runs.tick) : "none");
			lv->held = runs;
		}
	}
	if (!held_here) {
		if (lv->held.IsValid()) {
			Debug(misc, 3, "line,{},vehicle {} held a departure at terminus {} but reached terminus {}", line->index, v->index, lv->held.terminus, terminus);
		}
		lv->held = FirstFreeDeparture(*line, terminus, now - LINE_LATE_TICKS, LineClaimUntil(*line, terminus, now), v->index);
	}

	const LineClaim none{INVALID_STATE_TICKS, -1, terminus};
	/* One that just ran over empty waits here, so two ends never trade it back and forth. */
	const LineDeparture empty_run = ran_empty ? LineDeparture{} : EmptyRunDeparture(*line, *lv, terminus, now);
	if (empty_run.IsValid()) {
		lv->held = empty_run;
		LeaveTerminusEmpty(*lv, v);
		return none;
	}
	if (IdleIfFar(*line, *lv, v, now)) return none;
	if (!lv->held.IsValid()) {
		v->lateness_counter = 0;
		return none;
	}
	if (WaitsTheNight(*line, *lv, v, now)) {
		/* Its riders get off (LineVehicleUnloadsAll) and nobody boards until SetDoorsForNight. */
		v->current_order.SetLoadType(OrderLoadType::NoLoad);
		Debug(misc, 3, "line,{},vehicle {} waits the night at terminus {} from {} for {}", line->index, v->index, terminus, DebugClock(now), DebugClock(lv->held.tick));
	}

	int slot_index = -1;
	DispatchSchedule &ds = v->orders->GetDispatchScheduleByIndex(terminus);
	ds.UpdateScheduledDispatch(v);
	const uint32_t duration = ds.GetScheduledDispatchDuration();
	if (duration > 0) {
		const int64_t into = ((lv->held.tick - ds.GetScheduledDispatchStartTick()).base() % duration + duration) % duration;
		const auto &slots = ds.GetScheduledDispatch();
		for (size_t i = 0; i < slots.size(); i++) {
			if (slots[i].offset == into) slot_index = static_cast<int>(i);
		}
	}
	return LineClaim{lv->held.tick, slot_index, terminus};
}

std::optional<StateTicks> LineDepartureWaited(const Vehicle *v)
{
	const Line *line = LineOfVehicle(v);
	if (line == nullptr) return std::nullopt;
	const LineVehicle *lv = line->FindVehicle(v->index);
	if (lv == nullptr || lv->idle != LineIdle::None || !AtHeldEnd(*line, *lv, v) || lv->held.tick <= _state_ticks) return std::nullopt;
	return lv->held.tick;
}

bool LineVehicleUnloadsAll(const Vehicle *v)
{
	const Line *line = LineOfVehicle(v);
	if (line == nullptr) return false;
	const LineVehicle *lv = line->FindVehicle(v->index);
	return lv != nullptr && (lv->idle == LineIdle::Pending || WaitsTheNight(*line, *lv, v, _state_ticks));
}

bool LineVehicleWaitsTheNight(const Vehicle *v)
{
	const Line *line = LineOfVehicle(v);
	if (line == nullptr) return false;
	const LineVehicle *lv = line->FindVehicle(v->index);
	return lv != nullptr && WaitsTheNight(*line, *lv, v, _state_ticks);
}

bool LineVehicleDoorsShut(const Vehicle *v)
{
	const Line *line = LineOfVehicle(v);
	if (line == nullptr) return false;
	const LineVehicle *lv = line->FindVehicle(v->index);
	if (lv == nullptr) return false;
	return lv->idle == LineIdle::Pending || lv->idle == LineIdle::Sending || WaitsTheNight(*line, *lv, v, _state_ticks);
}

/** The first tick @p v, staying in at @p terminus, can be back from a depot for, or the next tick when it waits in the stop. */
static StateTicks BackFromDepot(const Line &line, const Vehicle *v, uint8_t terminus)
{
	const StateTicks next = _state_ticks + 1;
	if (AboardKeepsOut(line, v)) return next;
	const ClosestDepot depot = IdleDepot(v);
	return depot.found ? next + std::max(DepotTripTicks(line, v, terminus, depot.location, LINE_DEPOT_REST_TICKS), LINE_IDLE_TICKS) : next;
}

/**
 * Ask the call of the departure @p v holds as it would leave its terminus on it. With nothing to carry it stays in. It
 * goes to a depot and leaves the stop to others, or waits there with no depot in reach or something aboard that keeps it out.
 * @return Whether it stays.
 */
static bool StaysAtTerminus(Line &line, LineVehicle &lv, Vehicle *v)
{
	if (!AtHeldEnd(line, lv, v) || lv.held.terminus != VehicleTerminus(line, v)) return false;
	/* OnLineVehicleLeaveStation lets a hold this far off go, so the vehicle leaves on no departure. */
	if (_state_ticks + LINE_LATE_TICKS < lv.held.tick) return false;
	if (AnswersCall(line, lv, v)) return false;
	StayIn(line, lv, lv.held.terminus, BackFromDepot(line, v, lv.held.terminus), "at its terminus");
	if (!AboardKeepsOut(line, v) && IdleIfFar(line, lv, v, _state_ticks)) return true;
	if (!lv.held.IsValid()) return false;
	WaitForHeld(lv, v);
	return true;
}

bool LineHoldForDepot(Vehicle *v)
{
	Line *line = LineOfVehicle(v);
	if (line == nullptr) return false;
	LineVehicle *lv = line->FindVehicle(v->index);
	if (lv->idle == LineIdle::Sending) return true;
	if (lv->idle == LineIdle::None) return StaysAtTerminus(*line, *lv, v);
	if (lv->idle != LineIdle::Pending) return false;
	/* An empty run to a departure at the other end takes any freight along, so only a trip to the depot waits for it to go. */
	const bool runs_empty = lv->held.IsValid() && static_cast<int>(lv->held.terminus) != VehicleTerminus(*line, v);
	if (!runs_empty && AboardKeepsOut(*line, v)) {
		KeepOnLine(*line, *lv, v, "cargo aboard");
		return true;
	}
	/* The tick sends it, since a train sent from inside its controller can reverse mid-move. */
	lv->idle = LineIdle::Sending;
	return true;
}

void OnLineVehicleDoorWait(Vehicle *v)
{
	Line *line = LineOfVehicle(v);
	if (line == nullptr) return;
	LineVehicle *lv = line->FindVehicle(v->index);
	if (lv == nullptr || lv->idle != LineIdle::None) return;
	if (lv->departed_at != INVALID_STATE_TICKS) {
		/* Mid-run, so the measured leg and the arrival estimates leave the wait out, as a leg leaves out a train's wait for the track. */
		lv->departed_at += StateTicksDelta{1};
		return;
	}
	if (!AtHeldEnd(*line, *lv, v) || lv->held.terminus != VehicleTerminus(*line, v) || _state_ticks < lv->held.tick) return;
	/* Each departure that comes due while the door is shut reads as stayed in, never as missed. */
	StayIn(*line, *lv, lv->held.terminus, _state_ticks + 1, "at a shut door");
	if (lv->held.IsValid()) WaitForHeld(*lv, v);
}

void WalkCallsAhead(const OrderList &orders, VehicleOrderID row, StationID from, CargoType cargo, bool past_conditions, const std::function<bool(const Order &)> &goes_past)
{
	const std::span<const Order> rows = orders.GetOrderVector();
	std::vector<bool> seen(rows.size(), false);
	std::vector<const Order *> todo{orders.GetNext(&rows[row])};
	while (!todo.empty()) {
		CargoTypes mask{cargo};
		const Order *next = orders.GetNextDecisionNode(todo.back(), 0, mask);
		todo.pop_back();
		if (next == nullptr || seen[next - rows.data()]) continue;
		seen[next - rows.data()] = true;
		if (next->IsType(OT_CONDITIONAL)) {
			if (!past_conditions) continue;
			todo.push_back(orders.GetOrderAt(next->GetConditionSkipToOrder()));
			todo.push_back(orders.GetNext(next));
			continue;
		}
		/* A refit can throw out what is aboard, and back at the same station it is sorted afresh. */
		if (next->IsType(OT_GOTO_DEPOT) || next->GetDestination() == from) continue;
		if (goes_past(*next)) todo.push_back(orders.GetNext(next));
	}
}

std::vector<StationID> LineNextCalls(const Vehicle *v, VehicleOrderID row, CargoType cargo)
{
	/* OrderList::GetNextStoppingStation reads where the vehicle last stopped, so it fits only a vehicle standing at the row. */
	const Order *end = v->GetOrder(row);
	std::vector<StationID> calls;
	if (end == nullptr) return calls;
	WalkCallsAhead(*v->orders, row, end->GetDestination().ToStationID(), cargo, true, [&](const Order &next) {
		const StationID call = next.GetDestination().ToStationID();
		if (std::ranges::find(calls, call) == calls.end()) calls.push_back(call);
		return false;
	});
	return calls;
}

std::vector<StationID> CallsBeforeReturn(const Vehicle *v, VehicleOrderID row, StationID from, std::optional<StationID> came_from, CargoType cargo)
{
	std::vector<StationID> calls;
	if (v->GetOrder(row) == nullptr) return calls;
	const auto add_calls = [&](bool past_conditions, StationID until) {
		WalkCallsAhead(*v->orders, row, from, cargo, past_conditions, [&](const Order &next) {
			const StationID call = next.GetDestination().ToStationID();
			const OrderUnloadType unload = next.GetCargoUnloadType(cargo);
			if (unload == OrderUnloadType::NoUnload) return call != until;
			if (std::ranges::find(calls, call) == calls.end()) calls.push_back(call);
			return call != until && unload != OrderUnloadType::Transfer && unload != OrderUnloadType::Unload;
		});
	};
	add_calls(false, StationID::Invalid());
	/* What only a condition leads to counts up to where it came from. Further on, it would ride round for as long as the condition holds. */
	if (came_from.has_value()) add_calls(true, *came_from);
	return calls;
}

bool IsLinkDriven(StationID from, StationID to, CargoType cargo, const Vehicle *except, bool off_lines)
{
	const auto drives = [cargo, except, off_lines](const Vehicle *v) {
		if (v == except || !IsRunningVehicle(v) || (off_lines && LineOfVehicle(v) != nullptr)) return false;
		for (const Vehicle *part = v; part != nullptr; part = part->Next()) {
			if (part->cargo_type == cargo && part->cargo_cap > 0) return true;
		}
		return false;
	};
	for (const OrderList *list : OrderList::Iterate()) {
		const Vehicle *first = list->GetFirstSharedVehicle();
		const std::span<const Order> rows = list->GetOrderVector();
		bool calls = false;
		for (VehicleOrderID row = 0; row < rows.size() && !calls; row++) {
			const Order &order = rows[row];
			if (!(IsCallOrder(order) || order.IsType(OT_IMPLICIT)) || order.GetDestination() != from || order.GetCargoLoadType(cargo) == OrderLoadType::NoLoad) continue;
			const std::vector<StationID> next = LineNextCalls(first, row, cargo);
			calls = std::ranges::find(next, to) != next.end();
		}
		if (!calls) continue;
		for (const Vehicle *v = first; v != nullptr; v = v->NextShared()) {
			if (drives(v)) return true;
		}
	}
	return false;
}

/** Passengers still waiting at the terminus @p v leaves by its order @p row for its next stops, in whole passengers. */
static uint32_t LeftBehind(const Vehicle *v, VehicleOrderID row)
{
	const Station *st = Station::GetIfValid(v->last_station_visited);
	if (st == nullptr) return 0;
	CargoTypes counted{};
	uint32_t waiting = 0;
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->cargo_cap == 0 || counted.Test(u->cargo_type) || !IsCargoInClass(u->cargo_type, CargoClass::Passengers)) continue;
		counted.Set(u->cargo_type);
		uint count = 0;
		for (StationID next : LineNextCalls(v, row, u->cargo_type)) count += st->goods[u->cargo_type].CargoAvailableViaCount(next);
		waiting += count / CargoSpec::Get(u->cargo_type)->UnitsPerBaseUnit();
	}
	return waiting;
}

void OnLineVehicleLeaveStation(const Vehicle *v)
{
	Line *line = LineOfVehicle(v);
	if (line == nullptr) return;
	LineVehicle *lv = line->FindVehicle(v->index);
	CountLineAboard(*lv, v);
	if (lv->idle != LineIdle::None) return;
	/* A stay that found no departure to hold lets the vehicle go, so it is under way again. */
	lv->stayed_in = false;
	lv->let_go = false;
	if (!lv->held.IsValid()) return;
	const Order *order = v->GetOrder(v->cur_implicit_order_index);
	if (order == nullptr || !order->IsType(OT_GOTO_STATION) || order->GetDestination() != v->last_station_visited) return;
	if (order->GetDispatchScheduleIndex() != lv->held.terminus) return;
	if (_state_ticks + LINE_LATE_TICKS < lv->held.tick) {
		/* It left without waiting for its departure, so another vehicle takes that. */
		lv->held = {};
		return;
	}
	lv->departed = lv->held;
	lv->departed_at = _state_ticks;
	CountLineBoarding(*line, *lv);
	lv->track_wait = 0;
	lv->held = {};
	Debug(misc, 3, "line,{},vehicle {} leaves terminus {} at {} on {} d{}", line->index, v->index, lv->departed.terminus, DebugClock(_state_ticks), DebugClock(lv->departed.tick),
			PeepTicksOf(lv->departed.tick) / LINE_DAY_TICKS);
	LineTaken taken{lv->departed, v->index, _state_ticks};
	taken.left_behind = LeftBehind(v, v->cur_implicit_order_index);
	if (_state_ticks >= lv->departed.tick + LINE_SHOWN_LATE_TICKS) {
		const bool arrived_late = lv->arrived_at != INVALID_STATE_TICKS && lv->arrived_at > lv->departed.tick;
		taken.cause = arrived_late ? LineLateCause::ArrivedLate : LineLateCause::Loading;
	}
	RecordTaken(*line, taken);
}

bool OnLineVehicleEnterDepot(Vehicle *v)
{
	Line *line = LineOfVehicle(v);
	if (line == nullptr) return false;
	LineVehicle *lv = line->FindVehicle(v->index);
	if (lv->idle != LineIdle::ToDepot) return false;
	/* The owner's stop or sale order, given the tick it arrives, wins over waiting for a departure. */
	if ((v->current_order.GetDepotActionType() & (ODATFB_HALT | ODATFB_SELL)) != 0) return false;
	lv->idle = LineIdle::InDepot;
	lv->gives_way = false;
	const Ticks drive = lv->idle_since != INVALID_STATE_TICKS ? (_state_ticks - lv->idle_since).AsTicks() : 0;
	if (lv->idle_from < line->Termini() && drive > 0) RecordDepotDrive(*line, lv->idle_from, DepotDriveTile(v), v->GetDisplayMaxSpeed(), drive);
	lv->idle_from = LINE_NO_TERMINUS;
	lv->depot_leave = DepotLeaveTick(*line, *lv, v);
	Debug(misc, 3, "line,{},vehicle {} reached its depot {} {} at {} after {} min, starts at {}", line->index, v->index, TileX(v->tile), TileY(v->tile), DebugClock(_state_ticks), drive / PEEP_TICKS_PER_MINUTE,
			lv->depot_leave != INVALID_STATE_TICKS ? DebugClock(lv->depot_leave) : "no departure");
	/* It comes back to the terminus it left, so no link runs from the stop before the depot. */
	v->last_loading_station = StationID::Invalid();
	v->vehicle_flags.Reset(VehicleFlag::LastLoadStationSeparate);
	return true;
}

void OnLineVehicleReplaced(VehicleID old_vehicle, VehicleID new_vehicle)
{
	if (const Vehicle *replacement = Vehicle::GetIfValid(new_vehicle); replacement != nullptr) OnLineStopsVehicleReplaced(old_vehicle, replacement);
	for (Line *line : Line::Iterate()) {
		LineVehicle *lv = line->FindVehicle(old_vehicle);
		if (lv == nullptr) continue;
		LineVehicle moved = *lv;
		moved.vehicle = new_vehicle;
		std::erase_if(line->vehicles, [&](const LineVehicle &other) { return other.vehicle == old_vehicle || other.vehicle == new_vehicle; });
		line->vehicles.insert(std::ranges::upper_bound(line->vehicles, new_vehicle, {}, &LineVehicle::vehicle), moved);
		for (LineTaken &taken : line->taken) {
			if (taken.vehicle == old_vehicle) taken.vehicle = new_vehicle;
		}
	}
}

/** Takes @p v off its line at once, its line window first, so a vehicle that takes its freed index this tick starts with no record. */
static void DropLineVehicle(const Vehicle *v)
{
	/* Before the group check, since a line window can still hold a vehicle that just left its line. */
	OnLineStopsVehicleDeleted(v);
	Line *line = LineOfGroup(v->group_id);
	if (line == nullptr) return;
	std::erase_if(line->vehicles, [&](const LineVehicle &lv) { return lv.vehicle == v->index; });
	InvalidateLineWindows(line->index);
}

void OnLineFrontEngineGone(const Vehicle *old_head, const Vehicle *new_head)
{
	if (new_head != nullptr) {
		OnLineVehicleReplaced(old_head->index, new_head->index);
		return;
	}
	DropLineVehicle(old_head);
}

void OnLineVehicleLoaded(const Vehicle *front, CargoType cargo, uint amount)
{
	Line *line = LineOfVehicle(front);
	if (line == nullptr) return;
	LineVehicle *lv = line->FindVehicle(front->index);
	if (lv == nullptr) return;
	const CargoSpec *spec = CargoSpec::Get(cargo);
	if (!IsCargoInClass(cargo, CargoClass::Passengers)) {
		const uint64_t kilograms = spec->WeightOfNUnits(amount * 1000);
		lv->load = ClampTo<uint32_t>(lv->load + kilograms);
		return;
	}
	lv->riders += amount / spec->UnitsPerBaseUnit();
	auto boarded = std::ranges::find(line->boarded, front->last_station_visited, &LineBoarded::station);
	if (boarded == line->boarded.end()) boarded = line->boarded.insert(boarded, {front->last_station_visited, _state_ticks});
	boarded->tick = _state_ticks;
}

void OnLineVehicleDeleted(const Vehicle *v)
{
	if (v->IsPrimaryVehicle()) DropLineVehicle(v);
}

void OnLineStationRemoved(StationID station)
{
	for (Line *line : Line::Iterate()) {
		if (std::erase(line->stops, station) == 0) continue;
		line->orders_stale = true;
		InvalidateLineWindows(line->index);
	}
}

void OnLineVehiclesLeftGroup()
{
	for (Line *line : Line::Iterate()) {
		PurgeLineVehicles(*line);
	}
}

void OnLineGroupDeleted(GroupID group)
{
	Line *line = LineOfGroup(group);
	if (line == nullptr) return;
	MarkPeepCompanyJobs({PeepCompanyMark::Depots, PeepCompanyMark::Stations});
	/* The vehicles are still in the group, so the dispatch commands would see the line's list. */
	LineEditScope editing;
	std::vector<const OrderList *> stopped;
	for (const LineVehicle &lv : line->vehicles) {
		ReleaseVehicle(*line, lv);
		/* The vehicles keep the line's shared orders, whose dispatch nothing claims for any more. */
		const Vehicle *v = Vehicle::GetIfValid(lv.vehicle);
		if (v == nullptr || !v->IsPrimaryVehicle() || v->orders == nullptr || std::ranges::find(stopped, v->orders) != std::ranges::end(stopped)) continue;
		stopped.push_back(v->orders);
		AutoRestoreBackup cur_company(_current_company, v->owner);
		Command<Commands::SchDispatchSetEnabled>::Do(DoCommandFlag::Execute, v->index, false);
	}
	const LineID index = line->index;
	delete line;
	/* At once, not deferred, so no window shows a line that takes the freed id this game loop. */
	CloseLineWindows(index);
}

/** Whether any part of @p v's chain has room for cargo. */
static bool ChainCarries(const Vehicle *v)
{
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->cargo_cap > 0) return true;
	}
	return false;
}

/**
 * Shut the doors of a vehicle waiting the night at its terminus, also when that wait begins after its arrival, and
 * open them an hour before its departure, the time one idling in a depot sets off, once a driver is aboard. Riders
 * aboard get off once the doors are shut (PutOffRiders).
 */
static void SetDoorsForNight(const Line &line, const LineVehicle &lv, Vehicle *v, StateTicks now)
{
	if (!v->current_order.IsType(OT_LOADING)) return;
	const Order *order = v->GetOrder(v->cur_real_order_index);
	if (order == nullptr || order->GetLoadType() == OrderLoadType::NoLoad) return;
	const bool night = WaitsTheNight(line, lv, v, now) || PeepVehicleEmptyAtStop(v);
	if (night == (v->current_order.GetLoadType() == OrderLoadType::NoLoad)) return;
	v->current_order.SetLoadType(night ? OrderLoadType::NoLoad : order->GetLoadType());
	Debug(misc, 3, "line,{},vehicle {} {} at {} for {}", line.index, v->index, night ? "shuts its doors" : "boards again", DebugClock(now), lv.held.IsValid() ? DebugClock(lv.held.tick) : "nothing");
}

void OnLineVehicleHoldsUp(const Vehicle *v, const Vehicle *behind)
{
	if (!v->current_order.IsType(OT_LOADING) || !Company::IsValidID(behind->owner)) return;
	Line *line = LineOfVehicle(v);
	/* A freight vehicle waits to fill up, which a trip to the depot would cut short. */
	if (line == nullptr || line->freight) return;
	LineVehicle *lv = line->FindVehicle(v->index);
	if (lv == nullptr || lv->idle != LineIdle::None) return;
	if (lv->held_up_last == INVALID_STATE_TICKS || _state_ticks > lv->held_up_last + LINE_HELD_UP_PAUSE_TICKS) lv->held_up_from = _state_ticks;
	lv->held_up_last = _state_ticks;
	lv->held_up = behind->index;
}

/** Whether vehicles have been stuck behind @p lv for a while and still are. */
static bool HoldsOthersUp(const LineVehicle &lv, StateTicks now)
{
	if (lv.held_up_last == INVALID_STATE_TICKS || now > lv.held_up_last + LINE_HELD_UP_PAUSE_TICKS) return false;
	return now >= lv.held_up_from + LINE_HELD_UP_TICKS;
}

/** Whether anything but passengers rides on @p v, which a stop cannot take back off it. */
static bool CarriesMoreThanRiders(const Vehicle *v)
{
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->cargo.StoredCount() > 0 && !IsCargoInClass(u->cargo_type, CargoClass::Passengers)) return true;
	}
	return false;
}

/** Whether the vehicle stuck behind @p lv comes to the same terminus of @p line with no departure yet, so it can take over the one @p lv holds. */
static bool NextTakesOver(const Line &line, const LineVehicle &lv)
{
	const LineVehicle *next = line.FindVehicle(lv.held_up);
	if (next == nullptr || next->idle != LineIdle::None || next->held.IsValid()) return false;
	return VehicleTerminus(line, Vehicle::Get(next->vehicle)) == static_cast<int>(lv.held.terminus);
}

/**
 * Send a vehicle that waits at its terminus with others stuck behind it to the depot until its departure, its riders put off for the next vehicle.
 * With no time for that trip it leaves its departure to the one behind it, when that can run it, and takes a later one.
 */
static void GiveWay(Line &line, LineVehicle &lv, Vehicle *v, StateTicks now)
{
	if (!HoldsOthersUp(lv, now) || !v->current_order.IsType(OT_LOADING) || PeepVehicleEmptyAtStop(v)) return;
	if (!AtHeldEnd(line, lv, v) || lv.held.terminus != VehicleTerminus(line, v) || lv.held.tick <= now + 2 * LINE_PUT_OFF_TICKS) return;
	if (CarriesMoreThanRiders(v) || (CargoAboard(v) && !RidersMayGetOff(v))) return;
	const ClosestDepot depot = IdleDepot(v);
	if (!depot.found) return;
	lv.gives_way = true;
	const StateTicks leaves = now + LINE_PUT_OFF_TICKS;
	if (!DepotTripFits(line, lv, v, depot.location, leaves)) {
		if (!NextTakesOver(line, lv)) {
			lv.gives_way = false;
			return;
		}
		const uint8_t terminus = lv.held.terminus;
		const StateTicks back = leaves + DepotTripTicks(line, v, terminus, depot.location, 0) + 1;
		lv.held = FirstFreeDeparture(line, terminus, back, LineClaimUntil(line, terminus, now), v->index);
	}
	Debug(misc, 3, "line,{},vehicle {} gives way to {} at {}, holds {}", line.index, v->index, lv.held_up, DebugClock(now), lv.held.IsValid() ? DebugClock(lv.held.tick) : "nothing");
	ForgetHeldUp(lv);
	LeaveTerminusEmpty(lv, v);
	/* It finished loading, so it would go on with them aboard before the stop's next round. */
	PutOffRiders(v);
}

/** Start a vehicle waiting in a depot once its departure is near, or give it one once tomorrow's are held out. */
static void TickDepotVehicle(Line &line, LineVehicle &lv, StateTicks now)
{
	Vehicle *v = Vehicle::Get(lv.vehicle);
	const bool halting = v->current_order.IsType(OT_GOTO_DEPOT) && (v->current_order.GetDepotActionType() & ODATFB_HALT) != 0;
	if (lv.idle != LineIdle::InDepot && (halting || v->vehstatus.Test(VehState::Stopped))) {
		/* Its owner stopped it or sent it to a depot to stop, so another vehicle takes its departure. */
		lv.held = {};
		lv.idle = LineIdle::None;
		lv.stayed_in = false;
		lv.let_go = false;
		lv.depot_leave = INVALID_STATE_TICKS;
		return;
	}
	if (lv.idle == LineIdle::ToDepot && !v->current_order.IsType(OT_GOTO_DEPOT)) lv.idle = LineIdle::None;
	if (lv.idle == LineIdle::ToDepot && v->vehicle_flags.Test(VehicleFlag::PathfinderLost)) {
		/* Its depot fell out of reach after the send, and it parks only there, so it takes one it reaches in time or goes back to the line. */
		const TileIndex lost = v->dest_tile;
		AutoRestoreBackup cur_company(_current_company, v->owner);
		Command<Commands::SendVehicleToDepot>::Do(DoCommandFlag::Execute, v->index, DepotCommandFlags{DepotCommandFlag::Cancel}, INVALID_TILE);
		lv.idle = LineIdle::None;
		const ClosestDepot depot = IdleDepot(v);
		/* The same depot again means the search finds a way the vehicle's own path does not, which would only get it lost again. */
		if (depot.found && depot.location != lost && DepotTripFits(line, lv, v, depot.location, now)) SendToIdle(line, lv, v, -1);
		Debug(misc, 3, "line,{},vehicle {} lost its depot, {}", line.index, v->index, lv.idle == LineIdle::ToDepot ? "resent" : "back on the line");
		return;
	}
	if (lv.idle == LineIdle::Pending && !v->current_order.IsType(OT_LOADING)) lv.idle = LineIdle::None;
	if (lv.idle == LineIdle::EmptyRun && (!lv.held.IsValid() || v->cur_real_order_index != LineEndOrder(line, v, lv.held.terminus))) lv.idle = LineIdle::None;
	if (lv.idle == LineIdle::Sending) {
		lv.idle = LineIdle::None;
		if (!v->current_order.IsType(OT_LOADING)) return;
		/* A failed skip leaves it None, so it leaves the stop on the line. */
		AutoRestoreBackup cur_company(_current_company, v->owner);
		const int at = VehicleTerminus(line, v);
		const std::optional<VehicleOrderID> held_end = lv.held.IsValid() ? LineEndOrder(line, v, lv.held.terminus) : std::nullopt;
		const bool runs_empty = held_end.has_value() && at >= 0 && lv.held.terminus != at;
		if (runs_empty && !AnswersCall(line, lv, v, true)) {
			StayIn(line, lv, static_cast<uint8_t>(at), BackFromDepot(line, v, static_cast<uint8_t>(at)), "in before an empty run");
			if (AboardKeepsOut(line, v) || (lv.held.IsValid() && lv.held.tick <= _state_ticks + LINE_IDLE_TICKS)) {
				KeepOnLine(line, lv, v, "stayed in");
				return;
			}
		} else if (runs_empty) {
			/* Its departure is at the other end: skipping to that order drives it there past the stops between. */
			const CommandCost skipped = Command<Commands::SkipToOrder>::Do(DoCommandFlag::Execute, v->index, *held_end);
			if (skipped.Failed()) return;
			lv.idle = LineIdle::EmptyRun;
			lv.let_go = true;
			UpdateFreightPlans(v);
			Debug(misc, 3, "line,{},vehicle {} runs empty at {} for {} at terminus {}{}", line.index, v->index, DebugClock(_state_ticks), DebugClock(lv.held.tick), lv.held.terminus,
					CargoAboard(v) ? ", freight aboard" : "");
			return;
		}
		/* Search again, since trains in the stops and on the track since arrival can change which depot it finds. */
		const ClosestDepot depot = IdleDepot(v);
		const bool fits = depot.found && DepotTripFits(line, lv, v, depot.location, _state_ticks);
		if (fits) SendToIdle(line, lv, v, at);
		if (lv.idle != LineIdle::ToDepot && v->current_order.IsType(OT_LOADING)) {
			KeepOnLine(line, lv, v, !depot.found ? "no depot in reach" : !fits ? "the trip no longer fits" : "the send failed");
		}
		return;
	}
	if (lv.idle == LineIdle::None && now.base() % LINE_MINUTE_TICKS == 0) {
		SetDoorsForNight(line, lv, v, now);
		GiveWay(line, lv, v, now);
	}
	if (lv.idle != LineIdle::InDepot) return;
	if (!v->vehstatus.Test(VehState::Stopped) || !v->IsChainInDepot()) {
		lv.idle = LineIdle::None;
		lv.stayed_in = false;
		return;
	}
	if (!ChainCarries(v)) {
		/* A loco bought for the line waits for its wagons, so it takes no departure until the player adds some. */
		lv.held = {};
		lv.depot_leave = INVALID_STATE_TICKS;
		return;
	}
	if (!lv.held.IsValid()) {
		const int terminus = VehicleTerminus(line, v);
		if (terminus < 0 || (now.base() % 64) != 0) return;
		/* Only a departure it can still drive to, or it would start at once and arrive late. */
		const StateTicks reachable = now + DepotLeadTicks(line, v, static_cast<uint8_t>(terminus));
		lv.held = FirstFreeDeparture(line, static_cast<uint8_t>(terminus), reachable, LineClaimUntil(line, static_cast<uint8_t>(terminus), now), v->index);
		if (!lv.held.IsValid()) return;
		lv.depot_leave = DepotLeaveTick(line, lv, v);
	}
	if (lv.depot_leave != INVALID_STATE_TICKS && now < lv.depot_leave) return;
	if (!AnswersCall(line, lv, v)) {
		const uint8_t terminus = lv.held.terminus;
		StayIn(line, lv, terminus, now + DepotLeadTicks(line, v, terminus), "in its depot");
		lv.depot_leave = DepotLeaveTick(line, lv, v);
		KeepWaitingLinks(v);
		return;
	}
	AutoRestoreBackup cur_company(_current_company, v->owner);
	const CommandCost started = Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, v->index, false);
	lv.depot_leave = INVALID_STATE_TICKS;
	if (started.Failed()) {
		/* It cannot start, a train without power say, so it lets the departure go and tries again for the next. */
		lv.held = {};
		OnFreightStartRefused(v);
		return;
	}
	lv.idle = LineIdle::None;
	lv.let_go = true;
	Debug(misc, 3, "line,{},vehicle {} starts from its depot at {} for {} at terminus {}", line.index, v->index, DebugClock(now), DebugClock(lv.held.tick), lv.held.terminus);
}

/** Keep one boarding record per stop, a new stop counting from now, so a stop is unused only after a week on the line. */
static void SyncBoarded(Line &line, StateTicks now)
{
	std::erase_if(line.boarded, [&](const LineBoarded &boarded) { return std::ranges::find(line.stops, boarded.station) == std::ranges::end(line.stops); });
	for (StationID station : line.stops) {
		if (std::ranges::find(line.boarded, station, &LineBoarded::station) == std::ranges::end(line.boarded)) line.boarded.push_back({station, now});
	}
}

/** Count each tick a train on a run stands still outside a stop, held by a signal or waiting for a path. */
static void CountTrackWait(LineVehicle &lv)
{
	if (lv.departed_at == INVALID_STATE_TICKS) return;
	const Train *t = Train::GetIfValid(lv.vehicle);
	if (t == nullptr || !t->IsFrontEngine() || t->cur_speed != 0) return;
	if (t->vehstatus.Test(VehState::Stopped) || t->flags.Test(VehicleRailFlag::BreakdownStopped) || t->IsChainInDepot()) return;
	if (t->current_order.IsAnyLoadingType() || t->current_order.IsType(OT_WAITING)) return;
	lv.track_wait++;
}

void OnTick_Lines()
{
	if (Line::GetNumItems() == 0) return;
	const StateTicks now = _state_ticks;
	uint64_t digest = Line::GetNumItems();
	auto mix = [](uint64_t digest, uint64_t value) { return (digest ^ value) * 0x100000001B3ULL; };
	for (Line *line : Line::Iterate()) {
		const Owner owner = line->GetOwner();
		if (owner == INVALID_OWNER) continue;
		PurgeLineVehicles(*line);
		if (((now.base() + line->index.base()) & 0x3F) == 0) SyncBoarded(*line, now);
		if (line->orders_stale) {
			AutoRestoreBackup cur_company(_current_company, owner);
			SyncLineOrders(*line);
		}
		TickLineDay(*line);
		/* Measured legs and sold vehicles move the departures, staggered so lines refresh on different ticks. */
		if ((now.base() + line->index.base()) % LINE_CHECK_TICKS == 0) {
			CheckLinePlans(*line);
			TickLineRiders(*line);
		}
		digest = mix(digest, static_cast<uint64_t>(line->today.number));
		digest = mix(digest, (static_cast<uint64_t>(line->today.runs.minutes[0].size()) << 16) | line->today.runs.minutes[1].size());
		for (const std::array<uint32_t, 24> &way : line->today.count.riders) digest = mix(digest, std::accumulate(way.begin(), way.end(), uint64_t{0}));
		for (const LinePlan &plan : line->plans) digest = mix(digest, (static_cast<uint64_t>(plan.runs.minutes[0].size()) << 32) | (static_cast<uint64_t>(plan.runs.minutes[1].size()) << 16) | plan.vehicles);
		for (uint8_t t = 0; t < 2; t++) digest = mix(digest, (static_cast<uint64_t>(line->made_for.legs[t]) << 32) | (static_cast<uint64_t>(line->made_for.fleet[t]) << 16) | line->made_for.running[t]);
		for (LineVehicle &lv : line->vehicles) {
			TickDepotVehicle(*line, lv, now);
			CountTrackWait(lv);
			digest = mix(digest, lv.vehicle.base());
			digest = mix(digest, lv.held.tick.base());
			digest = mix(digest, to_underlying(lv.idle));
			digest = mix(digest, static_cast<uint64_t>(lv.track_wait));
			digest = mix(digest, (lv.stayed_in ? 1 : 0) | (lv.let_go ? 2 : 0) | (lv.gives_way ? 4 : 0));
			digest = mix(digest, (static_cast<uint64_t>(lv.riders) << 32) | lv.fullest);
		}
	}
	UpdateStateChecksum(digest);
}

static bool StationServesType(const Station *st, VehicleType vt);

Colours LineColour(const Line &line)
{
	const Group *g = Group::GetIfValid(line.group);
	return g == nullptr ? Colours::DarkBlue : g->livery.colour2;
}

bool LineStopServesType(StationID station, VehicleType vt)
{
	const Station *st = Station::GetIfValid(station);
	return st != nullptr && StationServesType(st, vt);
}

/* Commands. */

/** The line @p line_id when the current company owns it. */
static Line *OwnLine(LineID line_id)
{
	Line *line = Line::GetIfValid(line_id);
	return (line != nullptr && line->GetOwner() == _current_company) ? line : nullptr;
}

/** Whether a station serves vehicles of type @p vt at all. */
static bool StationServesType(const Station *st, VehicleType vt)
{
	switch (vt) {
		case VehicleType::Train: return st->facilities.Test(StationFacility::Train);
		case VehicleType::Road: return st->facilities.Any({StationFacility::BusStop, StationFacility::TruckStop});
		case VehicleType::Ship: return st->facilities.Test(StationFacility::Dock);
		case VehicleType::Aircraft: return st->facilities.Test(StationFacility::Airport);
		default: return false;
	}
}

/**
 * Make a line of a vehicle's shared order list, run as a loop, with the group that colours it. Every vehicle sharing the
 * list joins it.
 * @param flags Operation to perform.
 * @param veh_id A vehicle whose orders the line runs.
 * @return The cost, with the new line as result data, or an error.
 */
CommandCost CmdMakeLine(DoCommandFlags flags, VehicleID veh_id)
{
	Vehicle *v = Vehicle::GetIfValid(veh_id);
	if (v == nullptr || !v->IsPrimaryVehicle() || !IsCompanyBuildableVehicleType(v) || v->vehstatus.Test(VehState::Crashed)) return CMD_ERROR;
	const CommandCost owned = CheckOwnership(v->owner);
	if (owned.Failed()) return owned;
	for (const Vehicle *u = v->FirstShared(); u != nullptr; u = u->NextShared()) {
		if (LineOfGroup(u->group_id) != nullptr) return CommandCost(STR_ERROR_LINE_ALREADY_ON_LINE);
	}
	uint stops = 0;
	for (const Order *order : v->Orders()) {
		if (order->IsType(OT_GOTO_STATION)) stops++;
	}
	if (stops < 2) return CommandCost(STR_ERROR_LINE_NEEDS_TWO_STOPS);
	if (!Line::CanAllocateItem() || !Group::CanAllocateItem()) return CMD_ERROR;
	if (!flags.Test(DoCommandFlag::Execute)) return CommandCost();

	LineEditScope editing;
	MarkPeepCompanyJobs({PeepCompanyMark::Depots, PeepCompanyMark::Stations});
	const CommandCost created = Command<Commands::CreateGroup>::Do(flags, v->type, GroupID::Invalid());
	const std::optional<GroupID> group = created.GetResultData<GroupID>();
	if (created.Failed() || !group.has_value()) return CMD_ERROR;

	Line *line = Line::Create(*group);
	line->shape = LineShape::Loop;
	if (v->type == VehicleType::Train) line->rail_type = *Train::From(v)->railtypes.begin();
	if (v->type == VehicleType::Road) line->road_type = RoadVehicle::From(v)->roadtype;
	std::vector<VehicleID> sharers;
	for (const Vehicle *u = v->FirstShared(); u != nullptr; u = u->NextShared()) sharers.push_back(u->index);
	/* The line numbers its first vehicles in the order of their company numbers. */
	std::ranges::sort(sharers, {}, [](VehicleID id) { return Vehicle::Get(id)->unitnumber; });
	for (VehicleID id : sharers) {
		Command<Commands::AddVehicleToGroup>::Do(flags, *group, id, false);
		/* Separation and automated timetables fight the line's dispatch. */
		Command<Commands::TimetableSeparation>::Do(flags, id, false);
		Command<Commands::AutomateTimetable>::Do(flags, id, false);
		Command<Commands::AutofillTimetable>::Do(flags, id, false, false);
		AddLineVehicle(*line, id);
	}
	SyncLineOrders(*line);
	/* The code, the name and the colour read the stops. */
	NameLine(*line);
	Command<Commands::SetGroupLivery>::Do(flags, *group, false, LineFreeColour(*line));
	for (LineVehicle &lv : line->vehicles) {
		Vehicle *u = Vehicle::Get(lv.vehicle);
		TakeFreightWait(lv);
		if (JoinsRunning(lv, u)) SignUpVehicle(*line, lv, u);
	}
	InvalidateLineWindows(line->index);
	CommandCost cost;
	cost.SetResultData(line->index);
	return cost;
}

/**
 * Delete a line with its group. Its vehicles keep their shared orders.
 * @param flags Operation to perform.
 * @param line_id The line.
 * @return The cost or an error.
 */
CommandCost CmdDeleteLine(DoCommandFlags flags, LineID line_id)
{
	Line *line = OwnLine(line_id);
	if (line == nullptr) return CMD_ERROR;
	return Command<Commands::DeleteGroup>::Do(flags, line->group);
}

void DropStaleHolds(Line &line)
{
	for (LineVehicle &lv : line.vehicles) {
		if (!lv.held.IsValid() || !LineDepartures(line, lv.held.terminus, lv.held.tick, lv.held.tick).empty()) continue;
		lv.held = {};
		lv.depot_leave = INVALID_STATE_TICKS;
		if (lv.idle != LineIdle::None || !IsLineMember(line, lv.vehicle)) continue;
		/* One loading at its end still waits for the dropped departure, and no arrival will claim another for it. */
		Vehicle *v = Vehicle::Get(lv.vehicle);
		if (LoadingEnd(line, v) < 0) continue;
		/* The line tick comes here too, outside any company's command. */
		AutoRestoreBackup cur_company(_current_company, v->owner);
		SignUpVehicle(line, lv, v);
	}
}

/** The plans of @p line a command for @p days changes. */
static std::span<LinePlan> PlansOf(Line &line, LineDays days)
{
	return days == LineDays::End ? std::span(line.plans) : std::span(line.plans).subspan(static_cast<size_t>(days), 1);
}

/** The minutes between departures a command can set. */
static bool IsLineFrequency(uint16_t minutes)
{
	return minutes >= LINE_MIN_INTERVAL && minutes <= LINE_DAY_MINUTES;
}

/**
 * Add or remove a typed departure from a terminus, from the next day of that kind on.
 * @param flags Operation to perform.
 * @param line_id The line.
 * @param days The plan to change, LineDays::End for all with typed departures.
 * @param terminus 0 for the first stop, 1 for the last on a there-and-back line.
 * @param add Add the departure, else remove it.
 * @param minute Peep clock minute of the departure.
 * @return The cost or an error.
 */
CommandCost CmdEditLineDeparture(DoCommandFlags flags, LineID line_id, LineDays days, uint8_t terminus, bool add, uint16_t minute)
{
	Line *line = OwnLine(line_id);
	if (line == nullptr || days > LineDays::End || terminus >= line->Termini() || minute >= LINE_DAY_MINUTES) return CMD_ERROR;
	/* A mirrored timetable keeps the first list for both ends. */
	const auto changes = [&](const LinePlan &plan) { return plan.typed && std::ranges::binary_search(plan.lists[plan.mirror ? 0 : terminus], minute) != add; };
	const std::span<LinePlan> plans = PlansOf(*line, days);
	if (std::ranges::none_of(plans, changes)) return CMD_ERROR;
	if (!flags.Test(DoCommandFlag::Execute)) return CommandCost();

	for (LinePlan &plan : plans) {
		if (!changes(plan)) continue;
		plan.edited = true;
		std::vector<uint16_t> &list = plan.lists[plan.mirror ? 0 : terminus];
		if (add) {
			list.insert(std::ranges::lower_bound(list, minute), minute);
		} else {
			std::erase(list, minute);
		}
	}
	LinePlansChanged(*line);
	return CommandCost();
}

/**
 * Set the hours a vehicle can leave a terminus in, from the next day of that kind on.
 * @param flags Operation to perform.
 * @param line_id The line.
 * @param days The plan to change, LineDays::End for all.
 * @param open Peep clock minute the hours open.
 * @param close Peep clock minute they close, the same as @p open for all day.
 * @return The cost or an error.
 */
CommandCost CmdSetLineWindow(DoCommandFlags flags, LineID line_id, LineDays days, uint16_t open, uint16_t close)
{
	Line *line = OwnLine(line_id);
	if (line == nullptr || days > LineDays::End || open >= LINE_DAY_MINUTES || close >= LINE_DAY_MINUTES) return CMD_ERROR;
	if (!flags.Test(DoCommandFlag::Execute)) return CommandCost();

	for (LinePlan &plan : PlansOf(*line, days)) {
		plan.open = open;
		plan.close = close;
		plan.edited = true;
	}
	LinePlansChanged(*line);
	return CommandCost();
}

/**
 * Set how a plan's departures are made, from the next day of that kind on.
 * @param flags Operation to perform.
 * @param line_id The line.
 * @param days The plan to change, LineDays::End for all.
 * @param mode Fleet, Headway or Times. Fleet on every plan, or on one not typed, clears what was set by hand.
 * @param headway Minutes between departures in Headway mode.
 * @param mirror Times edits apply to both termini.
 * @param copy Instead of the rest, switch to Times with the departures the plan has now.
 * @return The cost or an error.
 */
CommandCost CmdSetLineTimetable(DoCommandFlags flags, LineID line_id, LineDays days, LineTimetableMode mode, uint16_t headway, bool mirror, bool copy)
{
	Line *line = OwnLine(line_id);
	if (line == nullptr || days > LineDays::End || mode >= LineTimetableMode::End || !IsLineFrequency(headway)) return CMD_ERROR;
	if (!flags.Test(DoCommandFlag::Execute)) return CommandCost();

	for (LinePlan &plan : PlansOf(*line, days)) {
		plan.edited = true;
		if (copy) {
			plan.lists = {LinePlanMinutes(*line, plan, 0), LinePlanMinutes(*line, plan, 1)};
			plan.typed = true;
			plan.mirror = line->Termini() == 2 && plan.lists[0] == plan.lists[1];
			continue;
		}
		/* Mirror keeps the second end's typed times aside, and turning it off brings them back, or starts from the first list. */
		if (plan.mirror && !mirror && plan.lists[1].empty()) plan.lists[1] = plan.lists[0];
		plan.mirror = mirror;
		const bool was_typed = std::exchange(plan.typed, mode == LineTimetableMode::Times);
		if (mode == LineTimetableMode::Headway) {
			plan.every.fill(headway);
			plan.every_by_hand = (1U << LINE_PERIODS) - 1;
		}
		if (mode == LineTimetableMode::Fleet && (days == LineDays::End || !was_typed)) {
			plan.hours_by_hand = 0;
			plan.every_by_hand = 0;
			RedrawLinePlan(*line, static_cast<LineDays>(&plan - line->plans.data()));
		}
	}
	LinePlansChanged(*line);
	return CommandCost();
}

/**
 * Set how often a plan's vehicles leave in one period of its days. Freight has one frequency, so there it sets every period.
 * @param flags Operation to perform.
 * @param line_id The line.
 * @param days The plan to change, LineDays::End for all.
 * @param period The period.
 * @param minutes Minutes between departures, #LINE_EVERY_VEHICLE for as often as the fleet can, or #LINE_BY_RIDERS to let the riders set it again.
 * @return The cost or an error.
 */
CommandCost CmdSetLineFrequency(DoCommandFlags flags, LineID line_id, LineDays days, LinePeriod period, uint16_t minutes)
{
	Line *line = OwnLine(line_id);
	if (line == nullptr || days > LineDays::End || period >= LinePeriod::End) return CMD_ERROR;
	if (minutes != LINE_EVERY_VEHICLE && minutes != LINE_BY_RIDERS && !IsLineFrequency(minutes)) return CMD_ERROR;
	if (!flags.Test(DoCommandFlag::Execute)) return CommandCost();

	for (LinePlan &plan : PlansOf(*line, days)) {
		plan.edited = true;
		for (size_t index = 0; index < LINE_PERIODS; index++) {
			if (!line->freight && index != static_cast<size_t>(period)) continue;
			AssignBit(plan.every_by_hand, index, minutes != LINE_BY_RIDERS);
			if (minutes != LINE_BY_RIDERS) plan.every[index] = minutes;
		}
		if (minutes == LINE_BY_RIDERS) {
			RedrawLinePlan(*line, static_cast<LineDays>(&plan - line->plans.data()));
		}
	}
	LinePlansChanged(*line);
	return CommandCost();
}

/**
 * Set which period some hours of a plan's days are.
 * @param flags Operation to perform.
 * @param line_id The line.
 * @param days The plan to change, LineDays::End for all.
 * @param hours A bit for each hour of the peep clock to change.
 * @param period The period, LinePeriod::End to let the riders set them again.
 * @return The cost or an error.
 */
CommandCost CmdSetLineHours(DoCommandFlags flags, LineID line_id, LineDays days, uint32_t hours, LinePeriod period)
{
	Line *line = OwnLine(line_id);
	if (line == nullptr || days > LineDays::End || period > LinePeriod::End || hours == 0 || hours >= 1U << 24) return CMD_ERROR;
	if (!flags.Test(DoCommandFlag::Execute)) return CommandCost();

	for (LinePlan &plan : PlansOf(*line, days)) {
		plan.edited = true;
		for (const uint8_t hour : SetBitIterator(hours)) {
			if (period != LinePeriod::End) plan.hours[hour] = period;
			AssignBit(plan.hours_by_hand, hour, period != LinePeriod::End);
		}
		if (period == LinePeriod::End) RedrawLinePlan(*line, static_cast<LineDays>(&plan - line->plans.data()));
	}
	LinePlansChanged(*line);
	return CommandCost();
}

/** Make the end order @p row of @p v's shared list, on a line that carries no passengers, stop waiting for cargo to fill. */
static void StopFullLoad(DoCommandFlags flags, const Vehicle *v, VehicleOrderID row)
{
	const Order *order = v->GetOrder(row);
	if (order->IsFullLoadOrder()) {
		Command<Commands::ModifyOrder>::Do(flags, v->index, row, MOF_LOAD, to_underlying(OrderLoadType::LoadIfPossible), INVALID_CARGO, {});
		return;
	}
	if (order->GetLoadType() != OrderLoadType::CargoTypeLoad) return;
	for (CargoType c{}; c < NUM_CARGO; c++) {
		if (!IsFullLoadOrderLoadType(order->GetCargoLoadTypeRaw(c))) continue;
		Command<Commands::ModifyOrder>::Do(flags, v->index, row, MOF_CARGO_TYPE_LOAD, to_underlying(OrderLoadType::LoadIfPossible), c, {});
	}
}

/**
 * Run @p count departures a day from @p terminus of a freight line at typed times spread evenly over the day, from
 * tomorrow, and stop waiting for full loads at every end. On a there and back line the other end leaves a leg and a
 * turnaround after each, so one vehicle can shuttle, and on a loop both ways the other way leaves between them. The
 * line window offers it where full loads made departures late, so vehicles leave as often as the stops fill them.
 * @param flags Operation to perform.
 * @param line_id The line.
 * @param terminus The end the vehicles load at.
 * @param count Departures a day from that end.
 * @return The cost or an error.
 */
CommandCost CmdFitLineDepartures(DoCommandFlags flags, LineID line_id, uint8_t terminus, uint16_t count)
{
	Line *line = OwnLine(line_id);
	if (line == nullptr || line->stops.size() < 2 || terminus >= line->Termini() || count == 0 || count > LINE_MAX_DAY_DEPARTURES) return CMD_ERROR;
	/* Riders keep their timetable and their full loads. */
	if (LinePassengers(*line).Any()) return CMD_ERROR;
	if (!flags.Test(DoCommandFlag::Execute)) return CommandCost();

	LinePlan &plan = line->Plan(LineDays::Weekdays);
	std::array<std::vector<uint16_t>, 2> typed;
	/* Each time rounds on its own, so the gaps stay even and, at 5 minutes apart or more, distinct. */
	for (uint i = 0; i < count; i++) typed[terminus].push_back(static_cast<uint16_t>((plan.open + (i * LINE_DAY_MINUTES / count + 2) / 5 * 5) % LINE_DAY_MINUTES));
	if (line->Termini() == 2) {
		/* The leg the periods space by, so a run held at a passing loop still turns in time. Both ways start at one stop. */
		const std::optional<Ticks> leg = line->RunsBothWays() ? std::nullopt : LineLegBudget(*line, terminus);
		const uint far_after = leg.has_value()
				? Ceil(CeilDivT<uint>(static_cast<uint>(*leg + LINE_TURNAROUND_TICKS), static_cast<uint>(LINE_MINUTE_TICKS)), 5)
				: LINE_DAY_MINUTES / count / 2 / 5 * 5;
		for (uint16_t minute : typed[terminus]) typed[1 - terminus].push_back(static_cast<uint16_t>((minute + far_after) % LINE_DAY_MINUTES));
	}
	bool all_in_window = true;
	for (std::vector<uint16_t> &list : typed) {
		std::ranges::sort(list);
		all_in_window &= std::ranges::all_of(list, [&](uint16_t minute) { return LineWindowHolds(plan, minute); });
	}
	/* A departure past the closing never runs, and freight has no night to keep. */
	if (!all_in_window) plan.close = plan.open;
	plan.lists = std::move(typed);
	plan.typed = true;
	plan.mirror = false;
	plan.edited = true;
	LinePlansChanged(*line);

	Vehicle *first = FirstLineMember(*line);
	if (first == nullptr) return CommandCost();
	const LineEnds before = RecordEnds(*line, first);
	{
		/* Inside the scope the order edits mark nothing stale, so the tick keeps the measured legs and the way back. */
		LineEditScope editing;
		AnnounceHold hold;
		for (uint8_t t = 0; t < line->Termini(); t++) {
			const std::optional<VehicleOrderID> end = LineEndOrder(*line, first, t);
			if (end.has_value()) StopFullLoad(flags, first, *end);
		}
	}
	/* An edit gives the row's loading to a vehicle loading on it, one parked there empty included. */
	SettleLineEdit(*line, first, before);
	return CommandCost();
}

/** Drop what the second terminus held, whose meaning changed or which a loop has no use for: its lists, measures, holds and log entries. */
static void DropSecondTerminus(Line &line)
{
	for (LinePlan &plan : line.plans) {
		plan.lists[1].clear();
		plan.runs.minutes[1].clear();
		plan.runs.marks[1].clear();
	}
	for (LineServiceDay *day : {&line.today, &line.yesterday}) {
		day->runs.minutes[1].clear();
		day->runs.marks[1].clear();
	}
	line.leg_ticks[1] = 0;
	line.stop_ticks[1] = {};
	line.wait_ticks[1] = {};
	line.depot_drives[1] = {};
	for (LineVehicle &lv : line.vehicles) {
		if (lv.held.terminus == 1) lv.held = {};
		if (lv.departed.terminus == 1) {
			lv.departed = {};
			lv.departed_at = INVALID_STATE_TICKS;
		}
	}
	std::erase_if(line.taken, [](const LineTaken &taken) { return taken.departure.terminus == 1; });
	for (std::vector<LineKeptRun> &runs : line.kept_runs) std::erase_if(runs, [](const LineKeptRun &run) { return run.terminus == 1; });
}

/** How many stops a loop through @p v's typed rows calls at, a closing call back at the first not counted. */
static size_t LoopStopCount(const Line &line, const Vehicle *v)
{
	const std::vector<VehicleOrderID> rows = TypedCallRows(line, v);
	const std::vector<size_t> stations = StationCalls(v, rows);
	if (stations.size() < 2) return stations.size();
	const bool closes = v->GetOrder(rows[stations.back()])->GetDestination() == v->GetOrder(rows[stations.front()])->GetDestination();
	return stations.size() - (closes ? 1 : 0);
}

/** Whether @p v's typed rows hold a conditional order, which the rows a line makes cannot copy. */
static bool TypedRowsJump(const Line &line, const Vehicle *v)
{
	const VehicleOrderID typed = LineTypedOrders(line, v);
	for (VehicleOrderID i = 0; i < typed; i++) {
		if (v->GetOrder(i)->IsType(OT_CONDITIONAL)) return true;
	}
	return false;
}

StringID LineBothWaysRefusal(const Line &line)
{
	const Vehicle *first = FirstLineMember(line);
	if (first != nullptr && TypedRowsJump(line, first)) return STR_ERROR_LINE_BOTH_WAYS_CONDITIONAL;
	const size_t stops = first != nullptr ? LoopStopCount(line, first) : line.stops.size();
	return stops < 3 ? STR_ERROR_LINE_BOTH_WAYS_STOPS : INVALID_STRING_ID;
}

/**
 * Change a line between there and back, a loop and a loop both ways. There and back runs the way back after the typed
 * rows, both ways runs the loop the other way after them too, and a loop drops either. The new shape runs at once,
 * since the old one's departures and holds no longer fit.
 * @param flags Operation to perform.
 * @param line_id The line.
 * @param shape The new shape.
 * @param both_ways Run a loop both ways.
 * @return The cost or an error.
 */
CommandCost CmdSetLineRoute(DoCommandFlags flags, LineID line_id, LineShape shape, bool both_ways)
{
	Line *line = OwnLine(line_id);
	if (line == nullptr || shape >= LineShape::End) return CMD_ERROR;
	if ((both_ways && shape != LineShape::Loop) || (shape == line->shape && both_ways == line->both_ways)) return CMD_ERROR;
	if (both_ways) {
		const StringID refusal = LineBothWaysRefusal(*line);
		if (refusal != INVALID_STRING_ID) return CommandCost(refusal);
	}
	const Vehicle *first = FirstLineMember(*line);
	if (first != nullptr && (shape == LineShape::ThereAndBack || both_ways)) {
		if (TypedRowsJump(*line, first)) return CommandCost(STR_ERROR_LINE_BACK_AND_FORTH_CONDITIONAL);
		if (LineTypedOrders(*line, first) * 2 + 2 > MAX_VEH_ORDER_ID) return CommandCost(STR_ERROR_TOO_MANY_ORDERS);
	}
	for (const LineVehicle &lv : line->vehicles) {
		if (IsLineMember(*line, lv.vehicle) && !InRangeOfStops(Vehicle::Get(lv.vehicle), line->stops, shape)) {
			return CommandCost(STR_ERROR_AIRCRAFT_NOT_ENOUGH_RANGE);
		}
	}
	if (!flags.Test(DoCommandFlag::Execute)) return CommandCost();

	/* A plain loop has no other way, so its vehicles carry on to the stop they were bound for on the typed way. */
	std::vector<VehicleID> moved = shape == LineShape::Loop && !both_ways ? JoinWays(*line) : std::vector<VehicleID>{};
	/* Every other vehicle keeps the leg it drives where the new shape has one, so one on the way back of there and back stays on it as the other way. */
	const LineLegs legs{first != nullptr ? LinePlaces(*line, first) : std::vector<LinePlace>{}, line->RunsBothWays()};
	/* The second terminus means the far end of there and back but the other way of a loop both ways, so no hold carries over. */
	const bool second_changes = line->Termini() == 2;
	const bool shape_changes = shape != line->shape;
	line->shape = shape;
	line->both_ways = both_ways;
	if (second_changes) DropSecondTerminus(*line);
	SyncLineOrders(*line, &legs);
	if (shape_changes && line->IsRail()) {
		RenameRailLine(*line);
		InvalidateGroupNameWindows(Group::Get(line->group));
	}
	if (line->Termini() == 2) MirrorMissingLists(*line);
	LinePlansChanged(*line, true);
	SignUpMoved(*line, moved);
	return CommandCost();
}

/**
 * Hold the first departure a joining vehicle can reach and send it to that terminus (DESIGN.md Lines and timetables,
 * first day). On a loop both ways it takes one on the way it runs, and one loading at an end takes one there.
 */
static void SignUpVehicle(Line &line, LineVehicle &lv, Vehicle *v)
{
	const StateTicks now = _state_ticks;
	LineDeparture best;
	lv.held = {};
	/* Read from the list, since an edit signs up before the line's tick reads the stops again. */
	if (v->orders == nullptr || StationRows(v, 0, LineTypedOrders(line, v)).size() < 2) return;
	const int loading_at = LoadingEnd(line, v);
	Ticks best_drive = 0;
	for (uint8_t t = 0; t < line.Termini(); t++) {
		if (loading_at >= 0 ? t != loading_at : (line.RunsBothWays() && t != LineVehicleWay(line, v))) continue;
		/* The end row names the stop, since an edit signs up before the line's tick reads the stops again. */
		const std::optional<VehicleOrderID> end = LineEndOrder(line, v, t);
		const Station *st = end.has_value() ? Station::GetIfValid(v->GetOrder(*end)->GetDestination().ToStationID()) : nullptr;
		if (st == nullptr) continue;
		/* One waiting in a depot starts by DepotLeadTicks, so it takes only a departure that leaves it that long. */
		const Ticks drive = lv.idle == LineIdle::InDepot ? DepotLeadTicks(line, v, t)
				: EstimateRideTicks(DistanceManhattan(PeepPlace(v), st->xy), v);
		/* One already at its end takes a departure as late as an arriving vehicle can (LineClaimDeparture). */
		const StateTicks earliest = loading_at >= 0 ? now - LINE_LATE_TICKS : now + drive;
		const LineDeparture departure = FirstFreeDeparture(line, t, earliest, LineClaimUntil(line, t, now), v->index);
		if (!departure.IsValid()) continue;
		if (!best.IsValid() || departure.tick < best.tick || (departure.tick == best.tick && drive < best_drive)) {
			best = departure;
			best_drive = drive;
		}
	}
	lv.held = best;
	if (lv.idle == LineIdle::InDepot) lv.depot_leave = DepotLeaveTick(line, lv, v);
	const uint8_t terminus = best.IsValid() ? best.terminus : loading_at >= 0 ? static_cast<uint8_t>(loading_at) : line.RunsBothWays() ? LineVehicleWay(line, v) : 0;
	const std::optional<VehicleOrderID> end = LineEndOrder(line, v, terminus);
	if (!end.has_value()) return;
	if (loading_at < 0 || v->cur_real_order_index != *end) {
		Command<Commands::SkipToOrder>::Do(DoCommandFlag::Execute, v->index, *end);
		return;
	}
	/* Already in the terminus stop, where no arrival will claim for it, so it waits there as an arriving vehicle does. */
	if (lv.idle == LineIdle::Pending || lv.idle == LineIdle::Sending) ResumeLoading(v);
	lv.idle = LineIdle::None;
	if (IdleIfFar(line, lv, v, now)) return;
	if (!best.IsValid()) {
		/* Holding nothing, it goes on at once, as an arrival with no departure does (LineClaimDeparture). */
		v->lateness_counter = 0;
		return;
	}
	WaitForHeld(lv, v);
	v->vehicle_flags.Set(VehicleFlag::TimetableStarted);
}

/**
 * Sign a vehicle up to a line, sharing the line's orders, or take it off with a copy of them.
 * @param flags Operation to perform.
 * @param line_id The line.
 * @param veh_id The vehicle.
 * @param join Sign it up, else take it off.
 * @return The cost or an error.
 */
CommandCost CmdLineVehicle(DoCommandFlags flags, LineID line_id, VehicleID veh_id, bool join)
{
	LineEditScope editing;
	Line *line = OwnLine(line_id);
	Vehicle *v = Vehicle::GetIfValid(veh_id);
	if (line == nullptr || v == nullptr || !v->IsPrimaryVehicle() || v->IsCompanyVan() || v->owner != _current_company) return CMD_ERROR;
	if (v->vehstatus.Test(VehState::Crashed)) return CMD_ERROR;
	/* Read only, since the test run must not change state: a record whose vehicle left the group counts as gone. */
	const bool member = line->FindVehicle(veh_id) != nullptr && IsLineMember(*line, veh_id);
	if (join == member) return CMD_ERROR;
	const Vehicle *first = FirstLineMember(*line);
	const bool shares = join && first != nullptr && first->GetNumOrders() > 0;
	if (join) {
		if (v->type != Group::Get(line->group)->vehicle_type) return CommandCost(STR_ERROR_LINE_WRONG_VEHICLE_TYPE);
		/* Trams run on lines with a name and buses on lines with a code, also once the line has no vehicle left. */
		const bool on_rails = v->type == VehicleType::Train || (v->type == VehicleType::Road && RoadTypeIsTram(RoadVehicle::From(v)->roadtype));
		if (on_rails != line->IsRail()) return CommandCost(STR_ERROR_LINE_WRONG_VEHICLE_TYPE);
		/* An empty line writes its kept stops onto the vehicle, which needs two of them. */
		if (!shares && line->stops.size() < 2) return CommandCost(STR_ERROR_LINE_NEEDS_TWO_STOPS);
		for (StationID station : line->stops) {
			const Station *st = Station::GetIfValid(station);
			if (st == nullptr || !CanVehicleUseStation(v, st)) return CommandCost(STR_ERROR_LINE_VEHICLE_CANT_USE_STOP);
		}
		if (!InRangeOfStops(v, line->stops, line->shape)) return CommandCost(STR_ERROR_AIRCRAFT_NOT_ENOUGH_RANGE);
	}
	if (shares) {
		DoCommandFlags test_flags = flags;
		test_flags.Reset(DoCommandFlag::Execute);
		const CommandCost share = Command<Commands::CloneOrder>::Do(test_flags, CO_SHARE, veh_id, first->index);
		if (share.Failed()) return share;
	}
	if (!flags.Test(DoCommandFlag::Execute)) return CommandCost();

	MarkPeepCompanyJobs({PeepCompanyMark::Depots, PeepCompanyMark::Stations});
	PurgeLineVehicles(*line);
	if (!join) {
		ReleaseVehicle(*line, *line->FindVehicle(veh_id));
		std::erase_if(line->vehicles, [&](const LineVehicle &lv) { return lv.vehicle == veh_id; });
		const Vehicle *other = FirstLineMember(*line);
		const bool shared = other != nullptr && other->orders == v->orders;
		const bool own_orders = !shared || Command<Commands::CloneOrder>::Do(flags, CO_COPY, veh_id, other->index).Succeeded();
		if (own_orders) Command<Commands::SchDispatchSetEnabled>::Do(flags, veh_id, false);
		Command<Commands::AddVehicleToGroup>::Do(flags, DEFAULT_GROUP, veh_id, false);
		LinePlansChanged(*line);
		return CommandCost();
	}

	Command<Commands::AddVehicleToGroup>::Do(flags, line->group, veh_id, false);
	Command<Commands::DeleteOrder>::Do(flags, veh_id, INVALID_VEH_ORDER_ID);
	/* Separation and automated timetables fight the line's dispatch, and separation is on for new vehicles by default. */
	Command<Commands::TimetableSeparation>::Do(flags, veh_id, false);
	Command<Commands::AutomateTimetable>::Do(flags, veh_id, false);
	Command<Commands::AutofillTimetable>::Do(flags, veh_id, false, false);
	auto it = AddLineVehicle(*line, veh_id);
	const bool built = shares ? Command<Commands::CloneOrder>::Do(flags, CO_SHARE, veh_id, first->index).Succeeded() : WriteStopsAsOrders(*line);
	it = std::ranges::lower_bound(line->vehicles, veh_id, {}, &LineVehicle::vehicle);
	if (!built) {
		line->vehicles.erase(it);
		Command<Commands::AddVehicleToGroup>::Do(flags, DEFAULT_GROUP, veh_id, false);
		return CMD_ERROR;
	}
	if (shares) Command<Commands::SchDispatchSetEnabled>::Do(flags, veh_id, true);
	if (line->RunsBothWays()) {
		/* It runs the way with fewer vehicles, the typed way on a tie. */
		const std::array<uint, 2> ways = LineWayCounts(*line);
		const uint8_t joined_way = LineVehicleWay(*line, v);
		const uint8_t other_way = static_cast<uint8_t>(1 - joined_way);
		const uint others = ways[joined_way] - 1;
		const uint8_t way = ways[other_way] < others || (ways[other_way] == others && other_way == 0) ? other_way : joined_way;
		const std::optional<VehicleOrderID> end_row = LineEndOrder(*line, v, way);
		if (way != joined_way && end_row.has_value()) MoveVehicleRow(v, *end_row);
	}
	/* The departures count the new vehicle before it picks one. */
	LinePlansChanged(*line);
	it = std::ranges::lower_bound(line->vehicles, veh_id, {}, &LineVehicle::vehicle);
	TakeFreightWait(*it);
	if (v->type == VehicleType::Train) line->rail_type = *Train::From(v)->railtypes.begin();
	if (v->type == VehicleType::Road) line->road_type = RoadVehicle::From(v)->roadtype;
	if (JoinsRunning(*it, v)) SignUpVehicle(*line, *it, v);
	InvalidateLineWindows(line->index);
	return CommandCost();
}

void OnLineVehicleStarted(Vehicle *v)
{
	Line *line = LineOfVehicle(v);
	if (line == nullptr) return;
	LineVehicle *lv = line->FindVehicle(v->index);
	/* The line starts its own depot waiters, and one started out on its run carries on to its next terminus. */
	if (lv == nullptr || lv->idle == LineIdle::InDepot || !v->IsChainInDepot()) return;
	AutoRestoreBackup cur_company(_current_company, v->owner);
	SignUpVehicle(*line, *lv, v);
	InvalidateLineWindows(line->index);
}

CommandCost JoinLineByGroup(DoCommandFlags flags, GroupID group, const Vehicle *v, bool shared)
{
	const Line *line = LineOfGroup(group);
	if (line == nullptr) return CMD_ERROR;
	std::vector<VehicleID> joining;
	for (const Vehicle *u = shared ? v->FirstShared() : v; u != nullptr; u = shared ? u->NextShared() : nullptr) joining.push_back(u->index);
	CommandCost cost;
	for (VehicleID id : joining) {
		if (Vehicle::Get(id)->group_id == group) continue;
		const CommandCost joined = Command<Commands::LineVehicle>::Do(flags, line->index, id, true);
		if (joined.Failed()) return joined;
		cost.AddCost(joined.GetCost());
	}
	return cost;
}

/** Whether @p e can run on every rail type in @p track: a wagon or a road vehicle always, an engine where it has power. */
static bool RunsOnTrack(const Engine &e, RailTypes track)
{
	if (e.type != VehicleType::Train) return true;
	const RailVehicleInfo &info = e.VehInfo<RailVehicleInfo>();
	if (info.railveh_type == RailVehicleType::Wagon) return true;
	for (RailType rt : track) {
		if (!HasPowerOnRail(info.railtypes, rt)) return false;
	}
	return true;
}

/** What keeps a model from serving a line, so a fleet replace that finds none names the fix. */
enum class LineMisfit : uint8_t {
	None,  ///< It serves the line.
	Bays,  ///< An articulated road vehicle at a stop with no drive-through stop for its road type.
	Range,  ///< An aircraft whose range falls short of a leg.
	Runway, ///< An aircraft that needs a longer runway than a stop has.
};

/** What keeps @p e, carrying @p cargoes, from serving @p line, as its vehicles reach each stop. */
static LineMisfit LineMisfitOf(const Engine &e, const Line &line, CargoTypes cargoes)
{
	if (e.type == VehicleType::Aircraft) {
		const uint64_t range = e.GetRange();
		if (range != 0 && range * range < LongestFlightSquared(line.stops, line.shape)) return LineMisfit::Range;
		for (StationID id : line.stops) {
			const Station *st = Station::GetIfValid(id);
			if (st != nullptr && IsModularRunwayTooShort(e.index, st)) return LineMisfit::Runway;
		}
		return LineMisfit::None;
	}
	if (e.type != VehicleType::Road || !IsArticulatedEngine(e.index)) return LineMisfit::None;
	bool bus = false;
	for (CargoType cargo : cargoes) bus |= IsCargoInClass(cargo, CargoClass::Passengers);
	const RoadTypes powered = GetRoadTypeInfo(e.VehInfo<RoadVehicleInfo>().roadtype)->powered_roadtypes;
	for (StationID id : line.stops) {
		const Station *st = Station::GetIfValid(id);
		if (st == nullptr) continue;
		const RoadStop *rs = st->GetPrimaryRoadStop(bus ? RoadStopType::Bus : RoadStopType::Truck);
		while (rs != nullptr && (IsBayRoadStopTile(rs->xy) || !HasTileAnyRoadType(rs->xy, powered))) rs = rs->next;
		if (rs == nullptr) return LineMisfit::Bays;
	}
	return LineMisfit::None;
}

/**
 * The model @p company can buy that autoreplace takes for @p from and that can carry all of @p cargoes. It is the newest one
 * newer than it, or for a model the company can no longer buy, the one nearest its top speed, which does its job.
 * @param line The line the replacement must serve (LineMisfitOf), nullptr for any.
 * @param from The model to replace.
 * @param cargoes The cargoes it carries on the line.
 * @param track The rail types under the line's trains, which the replacement needs power on. None for any track.
 * @param company The company buying.
 * @return The replacement, or EngineID::Invalid() if none.
 */
static EngineID ReplacementModel(const Line *line, EngineID from, CargoTypes cargoes, RailTypes track, CompanyID company)
{
	const Engine *e_from = Engine::Get(from);
	const bool retired = !IsEngineBuildable(from, e_from->type, company);
	const auto speed_gap = [&](const Engine *e) { return Delta(e->GetDisplayMaxSpeed(), e_from->GetDisplayMaxSpeed()); };
	const Engine *best = nullptr;
	for (const Engine *e : Engine::IterateType(e_from->type)) {
		if (e->index == from || !CheckAutoreplaceValidity(from, e->index, company)) continue;
		if (!GetUnionOfArticulatedRefitMasks(e->index, true).All(cargoes)) continue;
		if (!RunsOnTrack(*e, track)) continue;
		if (line != nullptr && LineMisfitOf(*e, *line, cargoes) != LineMisfit::None) continue;
		const CalTime::Date best_intro = best != nullptr ? best->intro_date : e_from->intro_date;
		if (!retired && e->intro_date <= best_intro) continue;
		if (retired && best != nullptr) {
			const uint gap = speed_gap(e);
			const uint best_gap = speed_gap(best);
			if (gap > best_gap || (gap == best_gap && e->intro_date <= best->intro_date)) continue;
		}
		best = e;
	}
	return best != nullptr ? best->index : EngineID::Invalid();
}

/** The rail type of each of the line's stops whose platforms all share one, so parked trains still give the line's track. */
static RailTypes LineStopsTrack(const Line &line)
{
	RailTypes track{};
	for (const StationID stop : line.stops) {
		const Station *st = Station::GetIfValid(stop);
		if (st == nullptr) continue;
		RailTypes platforms{};
		for (const TileIndex tile : st->train_station) {
			if (IsRailStationTile(tile) && GetStationIndex(tile) == stop) platforms.Set(GetRailType(tile));
		}
		if (platforms.Count() == 1) track.Set(platforms);
	}
	return track;
}

/** The error for the line or its track ruling out each newer model of @p engine on @p track, INVALID_STRING_ID when none exists at all. */
static StringID ReplacementMisfit(const Line &line, EngineID engine, CargoTypes cargoes, RailTypes track)
{
	if (ReplacementModel(&line, engine, cargoes, RailTypes{}, _current_company) != EngineID::Invalid()) return STR_ERROR_LINE_TRACK_UNPOWERED;
	const EngineID misfit = ReplacementModel(nullptr, engine, cargoes, track, _current_company);
	if (misfit == EngineID::Invalid()) return INVALID_STRING_ID;
	switch (LineMisfitOf(*Engine::Get(misfit), line, cargoes)) {
		case LineMisfit::Range: return STR_ERROR_LINE_RANGE;
		case LineMisfit::Runway: return STR_ERROR_LINE_RUNWAY;
		default: return STR_ERROR_LINE_STOPS_BAYS;
	}
}

/**
 * Set the line group's autoreplace from each model on the line, wagons included, to the one that carries what that
 * model carries on the line (ReplacementModel), so every vehicle swaps at its next depot visit.
 * @param flags Operation to perform.
 * @param line_id The line.
 * @return The cost or an error.
 */
CommandCost CmdReplaceLineFleet(DoCommandFlags flags, LineID line_id)
{
	const Line *line = OwnLine(line_id);
	if (line == nullptr) return CMD_ERROR;
	std::vector<std::pair<EngineID, CargoTypes>> models;
	RailTypes track = LineStopsTrack(*line);
	RailTypes depots_track{};
	for (const LineVehicle &lv : line->vehicles) {
		if (!IsLineMember(*line, lv.vehicle)) continue;
		for (const Vehicle *u = Vehicle::Get(lv.vehicle); u != nullptr; u = u->Next()) {
			/* A unit in a tunnel or on a bridge stands over another tile, and a diesel on a wired line can use a plain depot, entering or leaving too. */
			const TrackBits under = u->type == VehicleType::Train ? Train::From(u)->track : TRACK_BIT_NONE;
			if (under != TRACK_BIT_NONE && IsRailDepotTile(u->tile)) depots_track.Set(GetRailType(u->tile));
			if (under != TRACK_BIT_NONE && under != TRACK_BIT_WORMHOLE && !IsRailDepotTile(u->tile)) {
				const RailType rail = GetTileRailTypeByTrackBit(u->tile, under);
				if (rail != INVALID_RAILTYPE) track.Set(rail);
			}
			if (u->IsArticulatedPart()) continue;
			auto model = std::ranges::find(models, u->engine_type, &std::pair<EngineID, CargoTypes>::first);
			if (model == models.end()) model = models.insert(models.end(), {u->engine_type, CargoTypes{}});
			for (const Vehicle *part = u; part != nullptr; part = part->HasArticulatedPart() ? part->GetNextArticulatedPart() : nullptr) {
				if (part->cargo_cap > 0) model->second.Set(part->cargo_type);
			}
		}
	}
	/* With every train parked and no stop of one rail type, the depots are all that is left to tell the line's track. */
	if (track.None()) track = depots_track;
	std::vector<std::pair<EngineID, EngineID>> replacements;
	StringID blocked = INVALID_STRING_ID;
	for (const auto &[engine, cargoes] : models) {
		const EngineID replacement = ReplacementModel(line, engine, cargoes, track, _current_company);
		if (replacement != EngineID::Invalid()) {
			replacements.emplace_back(engine, replacement);
			continue;
		}
		const StringID misfit = ReplacementMisfit(*line, engine, cargoes, track);
		/* A model still sold stays, but a retired one left behind will run on while the window reports the fleet moved. */
		if (IsEngineBuildable(engine, Engine::Get(engine)->type, _current_company)) {
			if (blocked == INVALID_STRING_ID) blocked = misfit;
			continue;
		}
		return CommandCost(misfit != INVALID_STRING_ID ? misfit : STR_ERROR_LINE_NO_NEWER_MODEL);
	}
	if (replacements.empty()) return CommandCost(blocked != INVALID_STRING_ID ? blocked : STR_ERROR_LINE_NO_NEWER_MODEL);
	for (const LineVehicle &lv : line->vehicles) {
		const Vehicle *v = IsLineMember(*line, lv.vehicle) ? Vehicle::Get(lv.vehicle) : nullptr;
		if (v == nullptr || v->type != VehicleType::Train || v->vehstatus.Test(VehState::Crashed)) continue;
		std::optional<RailTypes> depots;
		for (const Train *u = Train::From(v); u != nullptr; u = u->GetNextUnit()) {
			const auto replacing = std::ranges::find(replacements, u->engine_type, &std::pair<EngineID, EngineID>::first);
			if (replacing == replacements.end()) continue;
			const RailTypes building = DepotRailTypesBuilding(replacing->second);
			depots = depots.has_value() ? *depots & building : building;
		}
		/* Autoreplace swaps a train only in a depot that can build all its replacements, so one must be in reach. */
		if (depots.has_value() && (depots->None() || !TrainReachesDepot(Train::From(v), *depots))) return CommandCost(STR_ERROR_LINE_DEPOT_UNPOWERED);
	}
	for (const auto &[engine, replacement] : replacements) {
		const CommandCost set = Command<Commands::SetAutoreplace>::Do(flags, line->group, engine, replacement, false);
		if (set.Failed()) return set;
	}
	if (flags.Test(DoCommandFlag::Execute)) InvalidateLineWindows(line->index);
	return CommandCost();
}
