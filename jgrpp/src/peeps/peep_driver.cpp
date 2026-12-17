/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_driver.cpp Drivers of company vehicles: each base's roster of them, the crew a vehicle needs aboard to leave, relief at its stop, and hiring (DESIGN.md Drivers and company vans). */

#include "../stdafx.h"
#include "peep_internal.h"
#include "peep_freight_wait.h"
#include "peep_line.h"
#include "peep_walker.h"
#include "../cargotype.h"
#include "../debug.h"
#include "../core/math_func.hpp"
#include "../depot_base.h"
#include "../depot_map.h"
#include "../order_base.h"
#include "../station_base.h"
#include "../station_map.h"
#include "../tilearea_type.h"
#include "../town.h"
#include "../vehicle_base.h"
#include "../window_func.h"
#include "../widgets/vehicle_widget.h"
#include <algorithm>
#include <tuple>
#include <vector>

#include "../safeguards.h"

/** How far from a driver's home its duty can start, in tiles, for it to be hired or kept. */
static constexpr uint DRIVER_REACH_TILES = 48;
/** How often a driver waiting for its vehicle looks where it went. */
static constexpr uint DRIVER_CHECK_TICKS = 10 * PEEP_TICKS_PER_MINUTE;
/** Vehicle duties a base hires one standby for, rounded up: 5%. */
static constexpr uint DUTIES_PER_STANDBY = 20;
/** How far ahead a duty of a driver away gets its cover, so the standby is sent before its own standby duty takes it out. */
static constexpr ScaledTickCounter COVER_AHEAD_TICKS = PEEP_TICKS_PER_DAY;
/** How long before a duty a cover still waits for the busy standby matched to it: the margin by which a roster worker's outings end before its duty. */
static constexpr ScaledTickCounter COVER_WAIT_TICKS = 3 * PEEP_TICKS_PER_HOUR;
/** Rest days in a week and the days worked, as the roster core counts its team. */
static constexpr uint DRIVER_WEEK_DAYS = 7;
static constexpr uint DRIVER_WORK_DAYS = 5;

bool IsPeepDriverBase(TileIndex tile)
{
	return tile != INVALID_TILE && IsPeepCompanyWorkplace(tile) && !IsTileType(tile, TileType::Object);
}

uint PeepCrewNeed(const Vehicle *v)
{
	uint passengers = 0;
	uint64_t tonnes = 0;
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->cargo_cap == 0 || !IsValidCargoType(u->cargo_type)) continue;
		const CargoSpec *spec = CargoSpec::Get(u->cargo_type);
		if (IsCargoInClass(u->cargo_type, CargoClass::Passengers)) {
			passengers += u->cargo_cap / spec->UnitsPerBaseUnit();
		} else {
			tonnes += spec->WeightOfNUnits(u->cargo_cap);
		}
	}
	switch (v->type) {
		case VehicleType::Aircraft: return 2 + CeilDiv(passengers, 50);
		case VehicleType::Ship: return 2 + static_cast<uint>(CeilDivT<uint64_t>(passengers * 10ULL + tonnes, 1000));
		case VehicleType::Train: return 1 + CeilDiv(std::max<uint>(passengers, 200) - 200, 200);
		default: return 1;
	}
}

/** The site whose staff work the depot or hangar at @p tile, invalid when there is none. */
static TileIndex DepotPlaceAt(TileIndex tile)
{
	if (IsTileType(tile, TileType::Station)) {
		const auto counted = _peep_world.stations.find(GetStationIndex(tile));
		return counted != _peep_world.stations.end() ? counted->second.tile : INVALID_TILE;
	}
	if (!IsDepotTile(tile)) return INVALID_TILE;
	return Depot::GetByTile(tile)->xy;
}

/** Where drivers meet @p v when it stands in a depot or hangar: the site its staff work at, invalid when it stands in none. */
static TileIndex DepotPlaceOf(const Vehicle *v)
{
	return v->IsChainInDepot() ? DepotPlaceAt(v->tile) : INVALID_TILE;
}

uint PeepDepotVansOut(TileIndex depot)
{
	const TileIndex base = DepotPlaceAt(depot);
	if (base == INVALID_TILE) return 0;
	return PeepVansOut(base);
}

/** The station of @p v's orders that it stops at nearest @p place, the lower index on a tie, invalid when it stops nowhere. */
static StationID ReliefStation(const Vehicle *v, TileIndex place)
{
	StationID best = StationID::Invalid();
	uint best_distance = UINT_MAX;
	for (const Order *order : v->Orders()) {
		if (!order->IsType(OT_GOTO_STATION) || (order->GetNonStopType() & ONSF_NO_STOP_AT_DESTINATION_STATION) != 0) continue;
		const StationID id = order->GetDestination().ToStationID();
		const Station *st = Station::GetIfValid(id);
		if (st == nullptr) continue;
		const uint distance = DistanceManhattan(st->xy, place);
		if (distance > best_distance || (distance == best_distance && id >= best)) continue;
		best = id;
		best_distance = distance;
	}
	return best;
}

static TileIndex ReliefPlace(const PeepVehicleCrew &crew)
{
	const Station *st = Station::GetIfValid(crew.relief);
	return st != nullptr ? st->xy : INVALID_TILE;
}

/** The drivers seated on the roster of the base at @p tile, in slot order. */
static std::vector<uint32_t> SeatedDrivers(TileIndex tile)
{
	std::vector<uint32_t> seated;
	const PeepRoster *roster = PeepRosterAt(DriversKey(tile));
	if (roster == nullptr) return seated;
	for (const PeepSeat &seat : roster->seats) {
		if (seat.peep != PEEP_NONE) seated.push_back(seat.peep);
	}
	return seated;
}

/** Wake @p index next tick to look at its duty again, unless it is due this tick anyway, as one in the tick's due list is. */
static void RewakeSoon(uint32_t index)
{
	if (_peep_world.peeps[index].next_event <= _scaled_tick_counter) return;
	UnlinkFromWheel(index);
	WakeAfter(index, 1);
}

static void Board(const Vehicle *v, PeepVehicleCrew &crew, uint32_t index)
{
	crew.aboard.insert(std::ranges::upper_bound(crew.aboard, index), index);
	_peep_world.driver_aboard[index] = v->index;
	SetWindowWidgetDirty(WindowClass::VehicleView, v->index, WID_VV_START_STOP);
}

/** Let @p index off @p v at @p place, without waking it, for a driver whose own event lets it off. */
static void LetOff(VehicleID v, PeepVehicleCrew &crew, uint32_t index, TileIndex place)
{
	std::erase(crew.aboard, index);
	_peep_world.driver_aboard.erase(index);
	if (place != INVALID_TILE) _peep_world.peeps[index].place = place;
	SetWindowWidgetDirty(WindowClass::VehicleView, v, WID_VV_START_STOP);
}

static void GetOff(VehicleID v, PeepVehicleCrew &crew, uint32_t index, TileIndex place)
{
	LetOff(v, crew, index, place);
	RewakeSoon(index);
}

/** The lead a relief at @p crew's relief stop comes before a duty's end: half its round, so the visit nearest the end changes, none for a vehicle with no line. */
static uint64_t ReliefLead(const Vehicle *v, const PeepVehicleCrew &crew)
{
	if (LineOfVehicle(v) == nullptr) return 0;
	return std::min<uint64_t>(crew.visit_gap / 2, RELIEF_LEAD_MAX_TICKS);
}

/**
 * Crew @p v at @p place from the drivers of its base waiting there. A driver whose duty is on @p v boards while it is short, else takes over from a
 * standby or from the driver whose duty ends before its own starts, at the visit nearest that end. In a depot, once a duty is under way, standbys
 * fill the seats still empty, though never a fresh vehicle's.
 */
static void CrewAt(const Vehicle *v, PeepVehicleCrew &crew, TileIndex place, bool at_stop)
{
	if (crew.base == INVALID_TILE || place == INVALID_TILE) return;
	const PeepRosterKey key = DriversKey(crew.base);
	PeepRoster *roster = PeepRosterAt(key);
	if (roster == nullptr) return;
	const ScaledTickCounter now = _scaled_tick_counter;
	std::vector<uint32_t> waiting;
	for (const PeepSeat &seat : roster->seats) {
		if (seat.peep == PEEP_NONE || seat.duty_end <= now) continue;
		const Peep &peep = _peep_world.peeps[seat.peep];
		if (peep.state != PeepState::AtWork || peep.place != place || _peep_world.driver_aboard.contains(seat.peep)) continue;
		waiting.push_back(seat.peep);
	}
	if (waiting.empty()) return;
	std::ranges::sort(waiting);
	const uint64_t lead = ReliefLead(v, crew);
	for (const uint32_t index : waiting) {
		const PeepSeat *seat = FindPeepSeat(index);
		if (seat == nullptr || seat->duty_vehicle != v->index) continue;
		if (crew.aboard.size() < crew.need) {
			Board(v, crew, index);
			continue;
		}
		std::optional<uint32_t> relieved;
		ScaledTickCounter relieved_end = 0;
		for (const uint32_t aboard : crew.aboard) {
			const PeepSeat *their = FindPeepSeat(aboard);
			if (their == nullptr || their->duty_vehicle != v->index) {
				relieved = aboard;
				break;
			}
			if (their->duty_end > seat->duty_start || now + lead < their->duty_end) continue;
			if (relieved.has_value() && their->duty_end >= relieved_end) continue;
			relieved = aboard;
			relieved_end = their->duty_end;
		}
		if (!relieved.has_value()) continue;
		if (relieved_end != 0 && now >= relieved_end + DRIVER_LATE_TICKS) _peep_trip_stats.drivers_kept_on++;
		GetOff(v->index, crew, *relieved, place);
		Board(v, crew, index);
		_peep_trip_stats.driver_reliefs++;
		const uint minute = PeepClockMinute();
		Debug(misc, 3, "driver,relief,vehicle {},off {},on {},at {:02}:{:02}", v->index, *relieved, index, minute / 60, minute % 60);
	}
	if (at_stop || crew.fresh || crew.aboard.size() >= crew.need) return;
	const std::optional<PeepVehicleDuty> due = NextPeepVehicleDuty(key, v->index, now);
	if (!due.has_value() || due->time.start > now) return;
	for (const uint32_t index : waiting) {
		if (crew.aboard.size() >= crew.need) break;
		const PeepSeat *seat = FindPeepSeat(index);
		if (seat == nullptr || seat->duty_vehicle != VehicleID::Invalid() || _peep_world.driver_aboard.contains(index)) continue;
		Board(v, crew, index);
		_peep_trip_stats.standby_covers++;
		const uint minute = PeepClockMinute();
		Debug(misc, 3, "driver,standby,vehicle {},on {},at {:02}:{:02}", v->index, index, minute / 60, minute % 60);
	}
}

/** The stop @p crew left @p v at for the night, while it still stands there. */
static const Station *ParkedStation(const Vehicle *v, const PeepVehicleCrew &crew)
{
	if (crew.parked == StationID::Invalid() || !v->current_order.IsType(OT_LOADING) || v->last_station_visited != crew.parked) return nullptr;
	return Station::GetIfValid(crew.parked);
}

/** Crew @p v where its last crew left it for the night, and count each driver who boards against its duty's start. */
static void CrewParked(const Vehicle *v, PeepVehicleCrew &crew, const Station &st)
{
	const std::vector<uint32_t> before = crew.aboard;
	CrewAt(v, crew, st.xy, true);
	const ScaledTickCounter now = _scaled_tick_counter;
	for (const uint32_t index : crew.aboard) {
		if (std::ranges::binary_search(before, index)) continue;
		const PeepSeat *seat = FindPeepSeat(index);
		const bool late = seat != nullptr && now > seat->duty_start;
		(late ? _peep_trip_stats.parked_late : _peep_trip_stats.parked_on_time)++;
		const uint minute = PeepClockMinute();
		Debug(misc, 3, "driver,parked on,vehicle {},on {},at {:02}:{:02},late {}", v->index, index, minute / 60, minute % 60, late ? (now - seat->duty_start) / PEEP_TICKS_PER_MINUTE : 0);
	}
	if (crew.aboard.size() >= crew.need) crew.parked = StationID::Invalid();
}

/** Whether @p seat holds the duty at @p time, given up or not. */
static bool HoldsDuty(const PeepSeat &seat, const PeepDutyTime &time)
{
	return seat.duty_start == time.start && seat.duty_end == time.end && seat.duty_vehicle == time.vehicle;
}

/** Whether @p a and @p b are the same slot of a vehicle's rota, whatever place each names. */
static bool SameSlot(const PeepDutyTime &a, const PeepDutyTime &b)
{
	return a.start == b.start && a.end == b.end && a.vehicle == b.vehicle;
}

/**
 * Whether driver @p peep is out on an outing and not yet walking or driven home, so its way home can fail. A rider home counts as out. It can
 * still wait at a station for the morning's first ride, and PeepHomeTooLate times one aboard by its ride.
 */
static bool DriverOnOuting(const Peep &peep)
{
	if (peep.state == PeepState::Home) return false;
	const bool moving = peep.state == PeepState::Walking || peep.state == PeepState::Driven;
	if (moving && peep.target == peep.home) return false;
	return peep.purpose != PeepPurpose::Work && peep.purpose != PeepPurpose::Van;
}

/**
 * Whether driver @p index, out on an outing, can fail to be home in time for @p duty: stranded, or too late for it (PeepHomeTooLate),
 * as one waiting at a station in the small hours for a ride home that can come only in the morning.
 */
static bool DriverOverruns(uint32_t index, const PeepDutyTime &duty)
{
	const Peep &peep = _peep_world.peeps[index];
	if (!DriverOnOuting(peep)) return false;
	return peep.state == PeepState::Stranded || PeepHomeTooLate(peep, duty);
}

/** The drivers of @p v's next duty, @p next, on the rota and in a seat, each once, but for those that gave it up. */
static std::vector<uint32_t> NextDutyDrivers(const Vehicle *v, PeepRosterKey key, const PeepRoster &roster, const PeepVehicleDuty &next)
{
	std::vector<uint32_t> drivers;
	auto add = [&drivers, &next](uint32_t peep) {
		if (peep == PEEP_NONE || std::ranges::find(drivers, peep) != drivers.end()) return;
		const PeepSeat *seat = FindPeepSeat(peep);
		if (seat != nullptr && HoldsDuty(*seat, next.time) && seat->duty_place == INVALID_TILE) return;
		drivers.push_back(peep);
	};
	for (const PeepVehicleDuty &duty : PeepVehicleDutiesOn(key, v->index, next.time.start)) {
		if (duty.time.start == next.time.start) add(duty.peep);
	}
	for (const PeepSeat &seat : roster.seats) {
		if (seat.duty_vehicle == v->index && HoldsDuty(seat, next.time)) add(seat.peep);
	}
	return drivers;
}

/** Whether the next duty of @p v has the drivers its crew needs: its own, not away and in time, or standbys covering them. */
static bool NextDriverComes(const Vehicle *v, const PeepVehicleCrew &crew)
{
	if (crew.base == INVALID_TILE) return false;
	const PeepRosterKey key = DriversKey(crew.base);
	const std::optional<PeepVehicleDuty> next = NextPeepVehicleDuty(key, v->index, _scaled_tick_counter);
	const PeepRoster *roster = PeepRosterAt(key);
	if (!next.has_value() || roster == nullptr) return false;
	const std::vector<uint32_t> drivers = NextDutyDrivers(v, key, *roster, *next);
	/* A driver whose home went leaves the map once off its vehicle (#MoveOut), so it does not come. */
	const size_t coming = std::ranges::count_if(drivers, [&next](uint32_t peep) {
		return _peep_world.peeps[peep].home != INVALID_TILE && !DriverAway(peep) && !DriverOverruns(peep, next->time);
	});
	return coming >= crew.need;
}

/** Vehicles whose replan waits for this tick's due peeps, since one of their drivers is among them (#ReplanDeferredDrivers). */
static std::vector<VehicleID> _replan_after_due;

/**
 * Have the drivers of @p v's next duty that planned it for another place than @p v now waits at go there instead (DESIGN.md Overnight handover).
 * One at home or walking to its van stop plans again from home. One waiting at its van stop walks home to plan. One riding goes on to the new
 * place from its stop. One in a van or on foot goes on to the old place and walks on from there. One due this tick waits for the due peeps.
 */
static void ReplanNextDrivers(const Vehicle *v, const PeepVehicleCrew &crew)
{
	const ScaledTickCounter now = _scaled_tick_counter;
	const PeepRosterKey key = DriversKey(crew.base);
	const std::optional<PeepVehicleDuty> next = NextPeepVehicleDuty(key, v->index, now);
	const PeepRoster *roster = PeepRosterAt(key);
	if (!next.has_value() || roster == nullptr) return;
	for (const uint32_t index : NextDutyDrivers(v, key, *roster, *next)) {
		PeepSeat *seat = FindPeepSeat(index);
		/* Only a driver that planned this duty plans it again, since one yet to plan it reads the vehicle's place when its wake comes. */
		if (seat == nullptr || !HoldsDuty(*seat, next->time) || seat->duty_end <= now || seat->duty_place == INVALID_TILE) continue;
		const TileIndex place = DriverDutyPlace(*seat, next->time.place);
		if (seat->duty_place == place || _peep_world.driver_aboard.contains(index)) continue;
		Peep &peep = _peep_world.peeps[index];
		const bool to_duty = peep.purpose == PeepPurpose::Work || peep.purpose == PeepPurpose::Van;
		if (!to_duty) continue;
		const bool walking = peep.purpose == PeepPurpose::Van && (peep.state == PeepState::Walking || peep.state == PeepState::AtWork);
		/* A due peep left its wheel slot for the due list and cannot be unlinked until the list is done. */
		if (walking && peep.next_event <= now) {
			_replan_after_due.push_back(v->index);
			continue;
		}
		Debug(misc, 3, "driver,replan,vehicle {},peep {},state {},purpose {}", v->index, index, to_underlying(peep.state), to_underlying(peep.purpose));
		if (peep.state == PeepState::Home) {
			if (peep.purpose == PeepPurpose::Van) {
				ForgetVanPeep(index);
				peep.purpose = PeepPurpose::Work;
			}
			RewakeSoon(index);
		} else if (peep.purpose == PeepPurpose::Van && peep.state == PeepState::Walking && peep.target == seat->duty_place) {
			seat->duty_place = place;
			SendVanPeepOn(index, peep.target, place, true);
		} else if (peep.purpose == PeepPurpose::Van && peep.state == PeepState::Walking && peep.target != peep.home) {
			TurnVanWalkerBack(index);
		} else if (peep.purpose == PeepPurpose::Van && peep.state == PeepState::AtWork) {
			SendVanPeepOn(index, peep.place, peep.home, true);
		} else if (peep.state == PeepState::InVan && peep.target != peep.home) {
			seat->duty_place = place;
		} else if (peep.state == PeepState::Riding && peep.target == seat->duty_place) {
			seat->duty_place = place;
			peep.target = place;
		}
	}
}

void ReplanDeferredDrivers()
{
	std::ranges::sort(_replan_after_due);
	const auto [first, last] = std::ranges::unique(_replan_after_due);
	_replan_after_due.erase(first, last);
	const std::vector<VehicleID> vehicles = std::exchange(_replan_after_due, {});
	for (const VehicleID id : vehicles) {
		const Vehicle *v = Vehicle::GetIfValid(id);
		const auto crew = _peep_world.vehicle_crews.find(id);
		if (v == nullptr || crew == _peep_world.vehicle_crews.end() || crew->second.base == INVALID_TILE) continue;
		ReplanNextDrivers(v, crew->second);
	}
}

/** Whether @p crew, of a vehicle its base crews, has nobody aboard to drive it on. */
static bool NobodyAboard(const PeepVehicleCrew &crew)
{
	return crew.base != INVALID_TILE && crew.need > 0 && crew.aboard.empty();
}

/**
 * Whether @p v, with nobody aboard, drives on rather than wait at a stop. Its base is short of drivers after hiring, nobody comes for its next duty, and no
 * standby of that duty's day is seated to cover it, so only a hire can crew it.
 */
static bool DrivesOnEmpty(const Vehicle *v, const PeepVehicleCrew &crew)
{
	if (!_peep_world.driver_unreachable.contains(crew.base) || NextDriverComes(v, crew)) return false;
	const PeepRosterKey key = DriversKey(crew.base);
	const std::optional<PeepVehicleDuty> next = NextPeepVehicleDuty(key, v->index, _scaled_tick_counter);
	if (!next.has_value()) return true;
	const std::vector<PeepVehicleDuty> duties = PeepRosterDutiesIn(key, next->time.start - std::min<ScaledTickCounter>(next->time.start, PEEP_TICKS_PER_DAY), next->time.start + PEEP_TICKS_PER_DAY);
	return std::ranges::none_of(duties, [&next](const PeepVehicleDuty &duty) {
		return duty.day == next->day && duty.time.vehicle == VehicleID::Invalid() && duty.peep != PEEP_NONE;
	});
}

bool PeepVehicleWaitsForCrewAtStop(const Vehicle *v)
{
	if (!_peep_world.populated || _peep_world.driver_test_waived) return false;
	const auto it = _peep_world.vehicle_crews.find(v->index);
	if (it == _peep_world.vehicle_crews.end()) return false;
	PeepVehicleCrew &crew = it->second;
	const Station *st = ParkedStation(v, crew);
	if (st == nullptr) {
		/* Nobody aboard drives it on, so it waits at the stop it reached for its next drivers, who come here (DriverDutyPlace), or a cover
		 * (#CoverAwayDuties). One that only a hire can crew drives on until its base depot holds it, so it does not block the stop. */
		if (!NobodyAboard(crew) || DrivesOnEmpty(v, crew)) return false;
		st = Station::GetIfValid(v->last_station_visited);
		if (st == nullptr) return false;
		crew.parked = st->index;
		ReplanNextDrivers(v, crew);
		Debug(misc, 3, "driver,park,vehicle {},nobody aboard,station {}", v->index, st->index);
	}
	if (_scaled_tick_counter % PEEP_TICKS_PER_MINUTE == 0) {
		CrewParked(v, crew, *st);
		/* Nobody comes once its next driver is let go, or away with no standby covering. A short crew drives on until its base depot holds it, and an empty one
		 * waits for a cover (#CoverAwayDuties) unless only a hire can crew it. */
		if (!crew.aboard.empty() && crew.aboard.size() < crew.need && !NextDriverComes(v, crew)) {
			Debug(misc, 3, "driver,unpark,vehicle {},nobody comes", v->index);
			crew.parked = StationID::Invalid();
			ReplanNextDrivers(v, crew);
			return false;
		}
		if (crew.aboard.empty() && DrivesOnEmpty(v, crew)) {
			Debug(misc, 3, "driver,unpark,vehicle {},base hires nobody", v->index);
			crew.parked = StationID::Invalid();
			ReplanNextDrivers(v, crew);
			return false;
		}
	}
	return crew.aboard.size() < crew.need;
}

bool PeepVehicleEmptyAtStop(const Vehicle *v)
{
	if (!_peep_world.populated || _peep_world.driver_test_waived || !v->current_order.IsType(OT_LOADING)) return false;
	const auto it = _peep_world.vehicle_crews.find(v->index);
	return it != _peep_world.vehicle_crews.end() && NobodyAboard(it->second);
}

/** The crew of @p v and the depot place it stands in, when that depot holds it for its crew, else a null crew. */
static std::pair<PeepVehicleCrew *, TileIndex> CrewInHoldingDepot(const Vehicle *v)
{
	if (!_peep_world.populated || _peep_world.driver_test_waived || !v->IsInDepot()) return {nullptr, INVALID_TILE};
	const auto it = _peep_world.vehicle_crews.find(v->index);
	if (it == _peep_world.vehicle_crews.end()) return {nullptr, INVALID_TILE};
	PeepVehicleCrew &crew = it->second;
	/* Only its base holds it, since nobody is sent to a depot it only services at. One not yet counted has no base and waits where it stands. */
	const TileIndex depot = DepotPlaceOf(v);
	if (depot == INVALID_TILE || (crew.base != INVALID_TILE && depot != crew.base)) return {nullptr, INVALID_TILE};
	return {&crew, depot};
}

bool PeepVehicleWaitsForCrew(const Vehicle *v)
{
	const auto [crew, depot] = CrewInHoldingDepot(v);
	if (crew == nullptr) return false;
	/* A full crew changes here too, for a vehicle with no relief stop. */
	if (_scaled_tick_counter % PEEP_TICKS_PER_MINUTE == 0) CrewAt(v, *crew, depot, false);
	if (crew->aboard.size() < crew->need) return true;
	crew->fresh = false;
	return false;
}

bool PeepVehicleHeldForCrew(const Vehicle *v)
{
	const PeepVehicleCrew *crew = CrewInHoldingDepot(v).first;
	return crew != nullptr && crew->aboard.size() < crew->need;
}

void OnPeepVehicleStarted(const Vehicle *v)
{
	if (!_peep_world.populated || !v->IsPrimaryVehicle()) return;
	/* Only a vehicle with no crew yet is fresh: a line's own start from its depot keeps the standby cover. */
	const auto [it, fresh] = _peep_world.vehicle_crews.try_emplace(v->index);
	if (!fresh) return;
	it->second.need = ClampTo<uint16_t>(PeepCrewNeed(v));
	it->second.fresh = true;
}

void OnPeepVehicleSeatsChanged(const Vehicle *v)
{
	if (!_peep_world.populated || v == nullptr || !v->IsPrimaryVehicle()) return;
	const auto it = _peep_world.vehicle_crews.find(v->index);
	if (it == _peep_world.vehicle_crews.end() || it->second.need == PeepCrewNeed(v)) return;
	MarkPeepCompanyJobs(PeepCompanyMark::Drivers);
}

void OnPeepVehicleAtStop(const Vehicle *v)
{
	NoteWalkerBus(v);
	if (!_peep_world.populated) return;
	const auto it = _peep_world.vehicle_crews.find(v->index);
	if (it == _peep_world.vehicle_crews.end()) return;
	PeepVehicleCrew &crew = it->second;
	if (crew.parked != StationID::Invalid()) {
		Debug(misc, 3, "driver,unpark,vehicle {},arrived at {}", v->index, v->last_station_visited);
		crew.parked = StationID::Invalid();
		/* One with nobody aboard parks here at once and replans then. */
		if (!NobodyAboard(crew)) ReplanNextDrivers(v, crew);
	}
	const Station *st = Station::GetIfValid(v->last_station_visited);
	if (st == nullptr || st->index != crew.relief) return;
	const ScaledTickCounter now = _scaled_tick_counter;
	if (crew.last_visit != 0 && now > crew.last_visit) crew.visit_gap = ClampTo<uint32_t>(now - crew.last_visit);
	crew.last_visit = now;
	CrewAt(v, crew, st->xy, true);
}

void OnPeepVehicleReplaced(VehicleID from, VehicleID to)
{
	MoveCouncilBus(from, to);
	const auto it = _peep_world.vehicle_crews.find(from);
	if (it == _peep_world.vehicle_crews.end()) return;
	PeepVehicleCrew crew = std::move(it->second);
	_peep_world.vehicle_crews.erase(it);
	for (const uint32_t index : crew.aboard) _peep_world.driver_aboard[index] = to;
	if (crew.base != INVALID_TILE) MovePeepVehicleDuties(DriversKey(crew.base), from, to);
	_peep_world.vehicle_crews[to] = std::move(crew);
}

/** Drop @p v's crew and let its drivers off where it stands, to go home or find their duty again. */
static void DropCrew(btree::btree_map<VehicleID, PeepVehicleCrew>::iterator it, TileIndex place)
{
	PeepVehicleCrew &crew = it->second;
	const std::vector<uint32_t> aboard = crew.aboard;
	for (const uint32_t index : aboard) GetOff(it->first, crew, index, place);
	_peep_world.vehicle_crews.erase(it);
}

void OnPeepCrewVehicleDeleted(const Vehicle *v)
{
	const auto it = _peep_world.vehicle_crews.find(v->index);
	if (it != _peep_world.vehicle_crews.end()) DropCrew(it, v->tile);
}

void LoseDriverJob(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	if (const auto aboard = _peep_world.driver_aboard.find(index); aboard != _peep_world.driver_aboard.end()) {
		const Vehicle *v = Vehicle::GetIfValid(aboard->second);
		const auto crew = _peep_world.vehicle_crews.find(aboard->second);
		if (crew != _peep_world.vehicle_crews.end()) {
			LetOff(aboard->second, crew->second, index, v != nullptr ? v->tile : INVALID_TILE);
		} else {
			_peep_world.driver_aboard.erase(aboard);
		}
	}
	Debug(misc, 3, "driver,lost,peep {},base {},{},home {},{},state {}", index, TileX(peep.work), TileY(peep.work), TileX(peep.home), TileY(peep.home), to_underlying(peep.state));
	LeavePeepSeat(DriversKey(peep.work), index);
	/* The next link check hires in its place. */
	MarkPeepCompanyJobs(PeepCompanyMark::Drivers);
	peep.driver = 0;
	peep.work = INVALID_TILE;
	peep.night_shift = false;
	peep.starting = false;
	peep.commute = PEEP_COMMUTE_UNSET;
	/* One booked on a van and not aboard yet goes back to its own day at its next wake or arrival. */
	if (peep.purpose == PeepPurpose::Van && peep.state != PeepState::InVan) ForgetVanPeep(index);
}

void CloseDriverBase(TileIndex tile)
{
	std::vector<uint32_t> seated = SeatedDrivers(tile);
	std::ranges::sort(seated);
	for (const uint32_t index : seated) EndJob(index);
	ClosePeepRoster(DriversKey(tile));
	_peep_world.driver_held.erase(tile);
	_peep_world.driver_unreachable.erase(tile);
	for (auto it = _peep_world.vehicle_crews.begin(); it != _peep_world.vehicle_crews.end();) {
		if (it->second.base != tile) {
			++it;
			continue;
		}
		const Vehicle *v = Vehicle::GetIfValid(it->first);
		const VehicleID id = it->first;
		DropCrew(it, v != nullptr ? v->tile : INVALID_TILE);
		it = _peep_world.vehicle_crews.lower_bound(id);
	}
}

/** Whether @p peep can be hired to drive: a job seeker on the first pass, else a house, store or company worker at home on days. */
static bool WantsDriverJob(const Peep &peep, uint32_t index, bool seekers)
{
	if (peep.state == PeepState::Free || peep.state == PeepState::Stranded) return false;
	if (peep.purpose == PeepPurpose::Tour || peep.purpose == PeepPurpose::Family) return false;
	if (_peep_world.driver_test_cut.contains(index)) return false;
	if (seekers) return peep.work == INVALID_TILE && peep.seeks_work;
	return peep.state == PeepState::Home && !peep.night_shift && peep.work != INVALID_TILE && !peep.driver && !IsIndustryJob(peep.work);
}

void AssignDriver(uint32_t index, TileIndex tile)
{
	LoseJob(index);
	Peep &peep = _peep_world.peeps[index];
	peep.work = tile;
	peep.driver = 1;
	peep.night_shift = false;
	peep.starting = true;
	peep.commute = PEEP_COMMUTE_UNSET;
	peep.skipped_days = 0;
	TakePeepSeat(DriversKey(tile), index);
	StartNewJob(index);
	_peep_trip_stats.drivers_hired++;
}

/**
 * Hire drivers onto the base at @p tile until @p team are seated: job seekers first, then house, store and company workers, from the homes nearest
 * the base within reach of it, where the vans that take them to every duty start. A base still short is marked as one nobody can reach.
 */
static void HireDrivers(TileIndex tile, uint team)
{
	size_t seated = SeatedDrivers(tile).size();
	if (!_peep_world.driver_test_cut_sites.contains(tile)) {
		std::vector<std::pair<uint, TileIndex>> homes;
		TileArea area(tile, 1, 1);
		area.Expand(DRIVER_REACH_TILES);
		for (const TileIndex area_tile : area) {
			if (!IsTileType(area_tile, TileType::House)) continue;
			HouseID house = GetHouseType(area_tile);
			const TileIndex north = area_tile + GetHouseNorthPart(house);
			const uint distance = DistanceManhattan(north, tile);
			if (distance > DRIVER_REACH_TILES) continue;
			homes.emplace_back(distance, north);
		}
		std::ranges::sort(homes);
		homes.erase(std::ranges::unique(homes).begin(), homes.end());
		for (const bool seekers : {true, false}) {
			for (const auto &[distance, home] : homes) {
				if (seated >= team) break;
				const auto building = _peep_world.buildings.find(home);
				if (building == _peep_world.buildings.end()) continue;
				std::vector<uint32_t> residents = ListMembers(building->second.first_resident, &Peep::next_resident);
				std::ranges::sort(residents);
				for (const uint32_t index : residents) {
					if (seated >= team) break;
					if (!WantsDriverJob(_peep_world.peeps[index], index, seekers)) continue;
					AssignDriver(index, tile);
					seated++;
				}
			}
		}
	}
	if (seated < team) {
		_peep_world.driver_unreachable.insert(tile);
	} else {
		_peep_world.driver_unreachable.erase(tile);
	}
}

/**
 * Let the drivers of the base at @p tile past @p kept go, the highest slots first, as a company site does. One aboard a vehicle stays until a later
 * midnight finds it off, so no vehicle loses its driver mid-run.
 */
static void FitDrivers(TileIndex tile, uint kept)
{
	const std::vector<uint32_t> seated = SeatedDrivers(tile);
	for (size_t i = kept; i < seated.size(); i++) {
		if (!_peep_world.driver_aboard.contains(seated[i])) EndJob(seated[i]);
	}
}

/** A base's vehicles in index order and the place its drivers report at. */
struct DriverBase {
	TileIndex place = INVALID_TILE;
	std::vector<const Vehicle *> vehicles;
};

/** Each base's counted vehicles: those based at a depot, by its tile, and aircraft based at an airport, by its staff's tile. */
static btree::btree_map<TileIndex, DriverBase> CountDriverBases()
{
	btree::btree_map<TileIndex, DriverBase> bases;
	for (const PeepVehicleBase &counted : CountBasedVehicles()) {
		const Depot *depot = Depot::GetIfValid(counted.depot);
		if (depot == nullptr || !IsPeepDriverBase(depot->xy)) continue;
		DriverBase &base = bases[depot->xy];
		base.place = depot->xy;
		base.vehicles.push_back(counted.vehicle);
	}
	for (const auto &[v, station] : CountBasedAircraft()) {
		const auto counted = _peep_world.stations.find(station);
		if (counted == _peep_world.stations.end() || !IsPeepDriverBase(counted->second.tile)) continue;
		DriverBase &base = bases[counted->second.tile];
		base.place = counted->second.tile;
		base.vehicles.push_back(v);
	}
	for (auto &[tile, base] : bases) std::ranges::sort(base.vehicles, {}, [](const Vehicle *v) { return v->index.base(); });
	return bases;
}

/** Set the drivers' roster of @p base at @p tile from its vehicles' hours and crews, a standby per #DUTIES_PER_STANDBY of their duties on top. Returns the team. */
static uint SetDriverRoster(TileIndex tile, const DriverBase &base)
{
	std::optional<PeepHours> joined;
	std::vector<PeepHours> hours;
	for (const Vehicle *v : base.vehicles) {
		const Line *line = LineOfVehicle(v);
		hours.push_back(line != nullptr ? LinePeepHours(*line) : PEEP_ALL_DAY);
		AddPeepHours(joined, hours.back());
	}
	std::vector<PeepDuty> duties;
	uint vehicle_duties = 0;
	for (size_t i = 0; i < base.vehicles.size(); i++) {
		const Vehicle *v = base.vehicles[i];
		PeepVehicleCrew &crew = _peep_world.vehicle_crews[v->index];
		const StationID relief = ReliefStation(v, base.place);
		if (crew.relief != relief || crew.base != tile) {
			crew.last_visit = 0;
			crew.visit_gap = 0;
		}
		/* The old base's drivers get off where the vehicle stands, since only a base's own drivers ride its vehicles. */
		if (crew.base != tile && crew.base != INVALID_TILE) {
			const std::vector<uint32_t> aboard = crew.aboard;
			for (const uint32_t index : aboard) GetOff(v->index, crew, index, v->tile);
		}
		crew.relief = relief;
		crew.base = tile;
		crew.need = ClampTo<uint16_t>(PeepCrewNeed(v));
		const TileIndex relief_place = relief != StationID::Invalid() ? Station::Get(relief)->xy : base.place;
		const bool on_line = LineOfVehicle(v) != nullptr;
		const uint offset = (hours[i].open + PEEP_DAY_MINUTES - joined->open) % PEEP_DAY_MINUTES;
		const std::vector<PeepDuty> shifts = PeepShiftsOf(hours[i]);
		for (size_t s = 0; s < shifts.size(); s++) {
			PeepDuty duty = shifts[s];
			duty.start = static_cast<uint16_t>((offset + duty.start) % PEEP_DAY_MINUTES);
			/* A line's first duty takes the vehicle out of its depot. */
			duty.place = s == 0 && on_line ? base.place : relief_place;
			duty.vehicle = v->index;
			for (uint n = 0; n < crew.need; n++) duties.push_back(duty);
			vehicle_duties += crew.need;
		}
	}
	const uint standbys = CeilDiv(vehicle_duties, DUTIES_PER_STANDBY);
	const std::vector<PeepDuty> joined_shifts = PeepShiftsOf(*joined);
	for (uint i = 0; i < standbys; i++) {
		PeepDuty duty = joined_shifts[i % joined_shifts.size()];
		duty.place = base.place;
		duties.push_back(duty);
	}
	/* The van crew drives the vans that take the others to their duties, one per van out at the busiest time. */
	const uint team = CeilDiv(DRIVER_WEEK_DAYS * vehicle_duties, DRIVER_WORK_DAYS) + standbys + PeepVanCrew(tile);
	SetPeepRoster(DriversKey(tile), joined->open, std::move(duties), ClampTo<uint16_t>(team));
	return team;
}

/** Have driver @p index, whose seat was just pinned to a duty, read the pin: at home it drops an outing it planned and wakes. */
static void WakeForPin(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	if (peep.state != PeepState::Home) return;
	peep.purpose = PeepPurpose::Work;
	RewakeSoon(index);
}

/**
 * The driver of @p roster that takes a first duty at @p time: one at home, whatever outing it planned, within reach, whose own duties
 * keep the rota's rest gap from it, not counting duties of a vehicle that is gone, nearest home first.
 */
static std::optional<size_t> FirstDutySlot(const PeepRoster &roster, const PeepDutyTime &time)
{
	const ScaledTickCounter now = _scaled_tick_counter;
	std::optional<size_t> best;
	std::pair<uint, uint32_t> best_rank{};
	for (size_t slot = 0; slot < roster.seats.size(); slot++) {
		const PeepSeat &seat = roster.seats[slot];
		if (seat.peep == PEEP_NONE || seat.duty_end > now) continue;
		const Peep &peep = _peep_world.peeps[seat.peep];
		if (peep.state != PeepState::Home || peep.purpose == PeepPurpose::Van || DriverAway(seat.peep) || DriverCannotReach(seat.peep)) continue;
		const std::vector<PeepDutyTime> near = PeepDutiesNear(seat.peep, time.start, time.end);
		if (std::ranges::any_of(near, [&seat](const PeepDutyTime &own) { return !DriverVehicleGone(seat.peep, own.vehicle); })) continue;
		const std::pair<uint, uint32_t> rank{DistanceManhattan(peep.home, time.place), seat.peep};
		if (best.has_value() && rank >= best_rank) continue;
		best = slot;
		best_rank = rank;
	}
	return best;
}

/**
 * Send drivers of the base at @p tile to the duties its vehicles miss until the roster's change reaches them, since a vehicle new to the roster
 * otherwise stands until the next roster day. Each driver's seat is pinned to the duty, and the driver travels to it as to its own.
 */
static void SendFirstDuties(TileIndex tile, const DriverBase &base)
{
	PeepRoster *roster = PeepRosterAt(DriversKey(tile));
	if (roster == nullptr || roster->kept.empty()) return;
	const ScaledTickCounter now = _scaled_tick_counter;
	for (const Vehicle *v : base.vehicles) {
		const std::vector<PeepDutyTime> duties = PeepVehicleDutiesBeforeLive(DriversKey(tile), v->index, now);
		for (size_t first = 0; first < duties.size();) {
			const PeepDutyTime &time = duties[first];
			size_t missing = 0;
			for (; first < duties.size() && duties[first].start == time.start && duties[first].end == time.end; first++) missing++;
			for (const PeepSeat &seat : roster->seats) {
				if (missing > 0 && seat.peep != PEEP_NONE && seat.duty_vehicle == v->index && seat.duty_start == time.start && seat.duty_end == time.end) missing--;
			}
			for (; missing > 0; missing--) {
				const std::optional<size_t> slot = FirstDutySlot(*roster, time);
				if (!slot.has_value()) break;
				PeepSeat &seat = roster->seats[*slot];
				HoldPeepDuty(seat, PeepDutyTime{time.start, time.end, time.place, v->index}, time.place);
				seat.duty_place = DriverDutyPlace(seat, time.place);
				WakeForPin(seat.peep);
				_peep_trip_stats.first_duties++;
				const uint start = static_cast<uint>((time.start % PEEP_TICKS_PER_DAY) / PEEP_TICKS_PER_MINUTE);
				Debug(misc, 3, "driver,first duty,vehicle {},peep {},from {:02}:{:02}", v->index, seat.peep, start / 60, start % 60);
			}
		}
	}
}

uint64_t UpdateDriverRosters(bool midnight)
{
	const btree::btree_map<TileIndex, DriverBase> bases = CountDriverBases();
	btree::btree_set<VehicleID> counted;
	uint64_t digest = bases.size();
	for (const auto &[tile, base] : bases) {
		for (const Vehicle *v : base.vehicles) counted.insert(v->index);
		const uint team = SetDriverRoster(tile, base);
		PeepHeldJobs &held = _peep_world.driver_held[tile];
		if (midnight) held.NextDay();
		held.Note(ClampTo<uint16_t>(team), 0);
		if (midnight) FitDrivers(tile, held.DayKept(0));
		const bool reachable = midnight || !_peep_world.driver_unreachable.contains(tile);
		if (SeatedDrivers(tile).size() < team && reachable) HireDrivers(tile, team);
		SendFirstDuties(tile, base);
	}
	/* A base with no vehicles left keeps its drivers while its held days do, as a company site keeps its staff. */
	std::vector<TileIndex> idle;
	for (const auto &[key, roster] : _peep_world.rosters) {
		if (key.staff == PeepStaff::Drivers && !bases.contains(key.tile)) idle.push_back(key.tile);
	}
	for (const TileIndex tile : idle) {
		PeepHeldJobs &held = _peep_world.driver_held[tile];
		if (midnight) held.NextDay();
		if (!IsPeepDriverBase(tile) || (held.DayKept(0) == 0 && SeatedDrivers(tile).empty())) {
			CloseDriverBase(tile);
			continue;
		}
		const PeepRoster &roster = *PeepRosterAt(DriversKey(tile));
		SetPeepRoster(DriversKey(tile), roster.open, {}, 0);
		if (midnight) FitDrivers(tile, held.DayKept(0));
	}
	for (auto it = _peep_world.driver_held.begin(); it != _peep_world.driver_held.end();) {
		it = PeepRosterAt(DriversKey(it->first)) != nullptr ? std::next(it) : _peep_world.driver_held.erase(it);
	}
	for (auto it = _peep_world.driver_unreachable.begin(); it != _peep_world.driver_unreachable.end();) {
		it = PeepRosterAt(DriversKey(*it)) != nullptr ? std::next(it) : _peep_world.driver_unreachable.erase(it);
	}
	for (auto it = _peep_world.vehicle_crews.begin(); it != _peep_world.vehicle_crews.end();) {
		const Vehicle *v = Vehicle::GetIfValid(it->first);
		const PeepVehicleCrew &crew = it->second;
		bool keep = v != nullptr && v->IsPrimaryVehicle();
		/* One started and not yet counted waits for its first count. */
		if (keep && !counted.contains(it->first) && crew.aboard.empty() && (!crew.fresh || !IsRunningVehicle(v))) keep = false;
		if (keep) {
			++it;
			continue;
		}
		const VehicleID id = it->first;
		DropCrew(it, v != nullptr ? v->tile : INVALID_TILE);
		it = _peep_world.vehicle_crews.lower_bound(id);
	}
	for (const auto &[key, roster] : _peep_world.rosters) {
		if (key.staff != PeepStaff::Drivers) continue;
		digest = MixDigest(digest, PeepRosterDigest(key));
	}
	for (const auto &[tile, held] : _peep_world.driver_held) {
		digest = MixDigest(digest, (static_cast<uint64_t>(tile.base()) << 32) | held.DayKept(0));
		digest = MixDigest(digest, _peep_world.driver_unreachable.contains(tile) ? 1 : 0);
	}
	return MixDigest(digest, DriversDigest());
}

uint64_t DriversDigest()
{
	uint64_t digest = _peep_world.vehicle_crews.size();
	for (const auto &[id, crew] : _peep_world.vehicle_crews) {
		digest = MixDigest(digest, (static_cast<uint64_t>(id.base()) << 32) | (static_cast<uint64_t>(crew.need) << 8) | (crew.fresh ? 1 : 0));
		digest = MixDigest(digest, (static_cast<uint64_t>(crew.base.base()) << 32) | crew.relief.base());
		digest = MixDigest(digest, crew.last_visit ^ (static_cast<uint64_t>(crew.visit_gap) << 40));
		digest = MixDigest(digest, crew.parked.base());
		for (const uint32_t index : crew.aboard) digest = MixDigest(digest, index);
	}
	return digest;
}

/** The crew of @p seat's duty vehicle while that vehicle still belongs to the driver's base, since a vehicle index freed today can name another. */
static PeepVehicleCrew *CrewOfSeat(const PeepSeat &seat)
{
	const auto crew = _peep_world.vehicle_crews.find(seat.duty_vehicle);
	if (crew == _peep_world.vehicle_crews.end() || Vehicle::GetIfValid(seat.duty_vehicle) == nullptr) return nullptr;
	if (seat.peep != PEEP_NONE && crew->second.base != _peep_world.peeps[seat.peep].work) return nullptr;
	return &crew->second;
}

bool DriverVehicleGone(uint32_t index, VehicleID vehicle)
{
	if (vehicle == VehicleID::Invalid()) return false;
	PeepSeat seat;
	seat.peep = index;
	seat.duty_vehicle = vehicle;
	return CrewOfSeat(seat) == nullptr;
}

TileIndex DriverDutyPlace(const PeepSeat &seat, TileIndex roster_place)
{
	const PeepVehicleCrew *crew = CrewOfSeat(seat);
	if (crew == nullptr) return roster_place;
	const Vehicle *v = Vehicle::Get(seat.duty_vehicle);
	if (DepotPlaceOf(v) == crew->base) return crew->base;
	if (const Station *parked = ParkedStation(v, *crew); parked != nullptr) return parked->xy;
	const TileIndex relief = ReliefPlace(*crew);
	if (relief != INVALID_TILE && !crew->aboard.empty()) return relief;
	return roster_place;
}

ScaledTickCounter DriverPlanExtra(uint32_t index, const PeepDutyTime &duty)
{
	const Peep &peep = _peep_world.peeps[index];
	if (!peep.driver) return 0;
	PeepSeat seat;
	seat.peep = index;
	seat.duty_vehicle = duty.vehicle;
	seat.duty_place = DriverDutyPlace(seat, duty.place);
	return DriverReliefLead(seat) + PeepVanExtraLead(peep.work, peep.home, seat.duty_place);
}

bool DriverCannotReach(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	return _peep_world.driver_test_cut.contains(index) || DistanceManhattan(peep.home, peep.work) > DRIVER_REACH_TILES;
}

void LetUnreachableDriverGo(uint32_t index)
{
	const TileIndex base = _peep_world.peeps[index].work;
	_peep_trip_stats.drivers_let_go++;
	LoseJob(index);
	_peep_world.driver_unreachable.erase(base);
}

uint64_t DriverReliefLead(const PeepSeat &seat)
{
	const Vehicle *v = Vehicle::GetIfValid(seat.duty_vehicle);
	if (v == nullptr) return 0;
	const auto crew = _peep_world.vehicle_crews.find(v->index);
	if (crew == _peep_world.vehicle_crews.end() || seat.duty_place != ReliefPlace(crew->second)) return 0;
	return ReliefLead(v, crew->second);
}

/**
 * End the shift of @p index, past its duty on @p v, where @p v waits out the night at a stop (DESIGN.md Overnight
 * handover). The driver goes home from the stop and the next duty's driver comes there. The driver stays on when the
 * next duty lacks drivers for its whole crew, or when the stop is far from the base and no van reaches it.
 */
static bool HandOverForNight(const Vehicle *v, PeepVehicleCrew &crew, uint32_t index)
{
	if (crew.base == INVALID_TILE || !LineVehicleWaitsTheNight(v)) return false;
	const Station *st = Station::GetIfValid(v->last_station_visited);
	if (st == nullptr || !NextDriverComes(v, crew)) return false;
	/* Drivers live within reach of the base, so a far stop takes a van to get there in time. */
	const bool far = st->index != crew.relief && DistanceManhattan(st->xy, crew.base) > DRIVER_REACH_TILES;
	if (far && !PeepVanReaches(st->xy, crew.base)) return false;
	crew.parked = st->index;
	ReplanNextDrivers(v, crew);
	LetOff(v->index, crew, index, st->xy);
	_peep_trip_stats.driver_handovers++;
	const uint minute = PeepClockMinute();
	Debug(misc, 3, "driver,handover,vehicle {},off {},station {},at {:02}:{:02}", v->index, index, st->index, minute / 60, minute % 60);
	return true;
}

/** When a driver at work on @p seat next wakes, given its wake @p wake. One in before its duty began wakes at the start to count in (#AdvancePeep). */
static ScaledTickCounter DriverWakeBy(const PeepSeat *seat, ScaledTickCounter wake)
{
	if (seat == nullptr || seat->duty_place == INVALID_TILE || _scaled_tick_counter >= seat->duty_start || seat->came_start == seat->duty_start) return wake;
	return std::min<ScaledTickCounter>(wake, seat->duty_start);
}

bool DriverStaysOn(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	const ScaledTickCounter now = _scaled_tick_counter;
	PeepSeat *seat = FindPeepSeat(index);
	if (const auto aboard = _peep_world.driver_aboard.find(index); aboard != _peep_world.driver_aboard.end()) {
		const Vehicle *v = Vehicle::GetIfValid(aboard->second);
		const auto crew = _peep_world.vehicle_crews.find(aboard->second);
		if (v == nullptr || crew == _peep_world.vehicle_crews.end()) {
			_peep_world.driver_aboard.erase(aboard);
			/* A duty on a vehicle gone is over, so the driver is free for another at once. */
			if (seat != nullptr && seat->duty_end > now && DriverVehicleGone(index, seat->duty_vehicle)) DropPeepDuty(*seat);
			return false;
		}
		if (seat != nullptr && seat->duty_end > now) {
			WakeAt(index, DriverWakeBy(seat, seat->duty_end));
			return true;
		}
		/* Past its duty it drives on until relieved, or until its vehicle is put away in a depot or stopped by its owner. */
		/* Only its base lets it off in a depot, since only its base holds the vehicle for the next driver. */
		if (!IsRunningVehicle(v) || (v->IsChainInDepot() && VehicleWaitsInDepot(v) && DepotPlaceOf(v) == crew->second.base)) {
			const TileIndex depot = DepotPlaceOf(v);
			if (seat != nullptr && seat->duty_end != 0 && now >= seat->duty_end + DRIVER_LATE_TICKS) _peep_trip_stats.drivers_kept_on++;
			LetOff(v->index, crew->second, index, depot != INVALID_TILE ? depot : v->tile);
			if (depot != INVALID_TILE && depot == crew->second.base) ReplanNextDrivers(v, crew->second);
			return false;
		}
		if (HandOverForNight(v, crew->second, index)) return false;
		WakeAfter(index, DRIVER_CHECK_TICKS);
		return true;
	}
	if (seat == nullptr || seat->duty_end <= now) return false;
	if (seat->duty_vehicle != VehicleID::Invalid() && CrewOfSeat(*seat) == nullptr) {
		DropPeepDuty(*seat);
		return false;
	}
	/* A first duty is not on its rota, whose next duty then lies later. */
	const std::optional<PeepDutyTime> duty = NextPeepDuty(index, now);
	const bool on_rota = duty.has_value() && duty->start == seat->duty_start && duty->vehicle == seat->duty_vehicle;
	const TileIndex roster_place = on_rota ? duty->place : seat->duty_place;
	const TileIndex meet = DriverDutyPlace(*seat, roster_place);
	if (meet != peep.place) {
		/* Its vehicle left without it or waits elsewhere, so it follows on foot. */
		seat->duty_place = meet;
		peep.target = meet;
		WalkPeepTo(index, peep.place);
		return true;
	}
	/* A vehicle waiting long at its relief stop, at a shut door or for a full load, takes its next driver there, as one left there for the night does. */
	if (PeepVehicleCrew *crew = CrewOfSeat(*seat); crew != nullptr) {
		const Vehicle *v = Vehicle::Get(seat->duty_vehicle);
		if (const Station *parked = ParkedStation(v, *crew); parked != nullptr && meet == parked->xy) {
			CrewParked(v, *crew, *parked);
		} else if (meet == ReliefPlace(*crew) && v->current_order.IsType(OT_LOADING) && v->last_station_visited == crew->relief) {
			CrewAt(v, *crew, meet, true);
		}
		if (_peep_world.driver_aboard.contains(index)) {
			WakeAt(index, DriverWakeBy(seat, seat->duty_end));
			return true;
		}
	}
	WakeAt(index, DriverWakeBy(seat, std::min<ScaledTickCounter>(seat->duty_end, now + DRIVER_CHECK_TICKS)));
	return true;
}

bool DriverAway(uint32_t index)
{
	const PeepPurpose purpose = _peep_world.peeps[index].purpose;
	return _peep_world.stays.contains(index) || purpose == PeepPurpose::Tour || purpose == PeepPurpose::Family;
}

/** The seat of each driver of @p roster, so a pass over a base's duties finds seats without a scan each. */
static btree::btree_map<uint32_t, PeepSeat *> SeatsByPeep(PeepRoster &roster)
{
	btree::btree_map<uint32_t, PeepSeat *> seats;
	for (PeepSeat &seat : roster.seats) {
		if (seat.peep != PEEP_NONE) seats.emplace(seat.peep, &seat);
	}
	return seats;
}

/** How the seats of a roster stand on one duty, see #CoverCount. */
struct CoverTally {
	uint given_up = 0; ///< Seats whose turn it is that gave it up.
	uint empty = 0; ///< Slots whose turn it is with no driver, their driver let go.
	uint covers = 0; ///< Other drivers, not away, that hold it with a place set.
};

/**
 * The seats of @p roster holding the duty at @p time: those whose turn it is in @p duties that gave it up, the empty slots, and the covers, not
 * counting @p leaving. A vehicle with a crew of more than one has several duties at the same time.
 */
static CoverTally CoverCount(const PeepRoster &roster, std::span<const PeepVehicleDuty> duties, const PeepDutyTime &time, uint32_t leaving = PEEP_NONE)
{
	btree::btree_set<uint32_t> turn;
	CoverTally tally;
	for (const PeepVehicleDuty &duty : duties) {
		if (!SameSlot(duty.time, time)) continue;
		if (duty.peep == PEEP_NONE) {
			tally.empty++;
		} else {
			turn.insert(duty.peep);
		}
	}
	for (const PeepSeat &seat : roster.seats) {
		if (seat.peep == PEEP_NONE || !HoldsDuty(seat, time)) continue;
		if (turn.contains(seat.peep)) {
			if (seat.duty_place == INVALID_TILE) tally.given_up++;
		} else if (seat.duty_place != INVALID_TILE && seat.peep != leaving && !DriverAway(seat.peep)) {
			tally.covers++;
		}
	}
	return tally;
}

/** Whether @p seat holds a vehicle duty starting on roster day @p day of @p key, which for a standby of that day is a cover in place of its standby duty. */
static bool CoversOn(PeepRosterKey key, const PeepSeat &seat, int64_t day)
{
	if (seat.duty_end == 0 || seat.duty_vehicle == VehicleID::Invalid()) return false;
	return PeepRosterDutyDay(key, PeepDutyTime{seat.duty_start, seat.duty_end, INVALID_TILE, seat.duty_vehicle}) == day;
}

/** Whether the duties at @p a and @p b leave the rota's rest gap between them. */
static bool RestBetween(const PeepDutyTime &a, const PeepDutyTime &b)
{
	return a.end + ROTA_REST_TICKS <= b.start || b.end + ROTA_REST_TICKS <= a.start;
}

/**
 * Whether the driver on @p standby, a standby duty, can take @p duty in its place as its rota stands: in reach, its standby duty not begun, no
 * other cover that day, and its other duties and the vehicle duty its seat last held keeping the rota's rest gap from @p duty. Once it planned its
 * standby duty, only a duty from that duty's start on.
 */
static bool StandbyFits(PeepRosterKey key, const PeepSeat &seat, const PeepVehicleDuty &standby, const PeepVehicleDuty &duty)
{
	const uint32_t index = standby.peep;
	if (standby.time.start <= _scaled_tick_counter || DriverCannotReach(index) || CoversOn(key, seat, standby.day)) return false;
	/* Only a cover gives up a standby duty, so one given up was covered that day even once the seat moved on to its standby. */
	if (HoldsDuty(seat, standby.time) && seat.duty_place == INVALID_TILE) return false;
	/* A pin drops the vehicle duty it gave up, and nobody then holds it. */
	if (seat.duty_end > _scaled_tick_counter && seat.duty_vehicle != VehicleID::Invalid() && seat.duty_place == INVALID_TILE && !HoldsDuty(seat, duty.time)) return false;
	const PeepDutyTime held{seat.duty_start, seat.duty_end, INVALID_TILE, seat.duty_vehicle};
	if (seat.duty_end != 0 && seat.duty_vehicle != VehicleID::Invalid() && !HoldsDuty(seat, duty.time) && !RestBetween(held, duty.time)) return false;
	/* A seat holding its planned standby duty no longer shows the cover before it, whose rest gap only the standby's start is known to keep. */
	if (HoldsDuty(seat, standby.time) && duty.time.start < standby.time.start) return false;
	const std::vector<PeepDutyTime> near = PeepDutiesNear(index, duty.time.start, duty.time.end);
	return std::ranges::none_of(near, [&](const PeepDutyTime &own) {
		const bool replaced = own.vehicle == VehicleID::Invalid() && own.start == standby.time.start;
		return !replaced && !DriverVehicleGone(index, own.vehicle);
	});
}

/** How @p index ranks as a cover for @p duty, lowest first: one out too late for it last, at home before one out, then nearest home. */
static std::tuple<bool, bool, uint, uint32_t> CoverRank(uint32_t index, const PeepDutyTime &duty)
{
	const Peep &peep = _peep_world.peeps[index];
	return {DriverOverruns(index, duty), peep.state != PeepState::Home, DistanceManhattan(peep.home, duty.place), index};
}

/** Whether driver @p index can be sent to a cover now: at home planning its duties, or out on an outing it comes home from. */
static bool CoverReady(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	if (DriverAway(index)) return false;
	if (peep.purpose == PeepPurpose::Work) return peep.state == PeepState::Home;
	return peep.purpose == PeepPurpose::Leisure && peep.state != PeepState::Stranded && peep.state != PeepState::Driven;
}

/** Whether the driver on the standby duty @p standby can be sent to a cover now: #CoverReady, its seat planned for nothing but that duty. */
static bool CoverFree(const btree::btree_map<uint32_t, PeepSeat *> &seats, const PeepVehicleDuty &standby)
{
	if (!CoverReady(standby.peep)) return false;
	const auto seat = seats.find(standby.peep);
	if (seat == seats.end()) return false;
	const PeepSeat &held = *seat->second;
	/* A vehicle duty given up stays held. A pin over it drops the give-up and leaves that duty with no one. */
	const bool given_up_standby = held.duty_place == INVALID_TILE && held.duty_vehicle == VehicleID::Invalid();
	return held.duty_end <= _scaled_tick_counter || given_up_standby || HoldsDuty(held, standby.time);
}

/**
 * The standby of @p duty's roster day in @p duties to cover it, except the drivers of those in @p taken: one #CoverFree that #StandbyFits, at home
 * before one out, then nearest home.
 */
static uint32_t CoverPeep(PeepRosterKey key, const btree::btree_map<uint32_t, PeepSeat *> &seats, std::span<const PeepVehicleDuty> duties, const PeepVehicleDuty &duty, std::span<const PeepVehicleDuty *const> taken = {})
{
	uint32_t best = PEEP_NONE;
	std::tuple<bool, bool, uint, uint32_t> best_rank{};
	for (const PeepVehicleDuty &standby : duties) {
		if (standby.day != duty.day || standby.time.vehicle != VehicleID::Invalid() || standby.peep == PEEP_NONE) continue;
		if (!CoverFree(seats, standby)) continue;
		/* A driver matched on another day keeps its rest gap for that cover. */
		if (std::ranges::any_of(taken, [&standby](const PeepVehicleDuty *match) { return match != nullptr && match->peep == standby.peep; })) continue;
		if (!StandbyFits(key, *seats.find(standby.peep)->second, standby, duty)) continue;
		const std::tuple<bool, bool, uint, uint32_t> rank = CoverRank(standby.peep, duty.time);
		if (best != PEEP_NONE && rank >= best_rank) continue;
		best = standby.peep;
		best_rank = rank;
	}
	return best;
}

/** When each driver asked about is back from its trip (#PeepAwayUntil), read once per check. */
struct AwayTimes {
	btree::btree_map<uint32_t, ScaledTickCounter> until;

	bool At(uint32_t peep, ScaledTickCounter tick)
	{
		const auto [it, fresh] = this->until.try_emplace(peep, 0);
		if (fresh) it->second = PeepAwayUntil(peep);
		return tick < it->second;
	}
};

/** Standby duties matched to cover needs by augmenting paths, see #MatchCovers. */
struct CoverMatch {
	static constexpr size_t NONE = SIZE_MAX;

	std::span<const PeepVehicleDuty> duties;
	std::span<const PeepVehicleDuty *const> needs;
	std::vector<std::vector<size_t>> fits; ///< The standby duties of each need, as indices in #duties, best first.
	std::vector<size_t> holder; ///< The need each standby duty covers.
	std::vector<size_t> held; ///< The standby duty covering each need.
	std::vector<bool> seen;

	/** Whether the driver on @p standby keeps the rota's rest gap between @p need and the needs its other standby duties cover. */
	bool Rests(size_t need, size_t standby) const
	{
		for (size_t other = 0; other < this->needs.size(); other++) {
			const size_t cover = this->held[other];
			if (other == need || cover == NONE || cover == standby || this->duties[cover].peep != this->duties[standby].peep) continue;
			if (!RestBetween(this->needs[other]->time, this->needs[need]->time)) return false;
		}
		return true;
	}

	bool Augment(size_t need)
	{
		for (const size_t standby : this->fits[need]) {
			if (this->seen[standby] || !this->Rests(need, standby)) continue;
			this->seen[standby] = true;
			if (this->holder[standby] != NONE && !this->Augment(this->holder[standby])) continue;
			this->holder[standby] = need;
			this->held[need] = standby;
			return true;
		}
		return false;
	}
};

/**
 * The standby duty in @p duties to cover each of @p needs, or nullptr. As many are covered as the standbys allow. An earlier need in the list keeps
 * its standby over a later one, and each tries the standbys of its day in #CoverRank order. #DriverMayGoAway and #CoverAwayDuties both match by it,
 * so a trip is booked only when the hourly pass covers each duty it frees. A standby away, out too late for a need soon, or the driver @p gone takes none.
 */
static std::vector<const PeepVehicleDuty *> MatchCovers(PeepRosterKey key, const btree::btree_map<uint32_t, PeepSeat *> &seats, std::span<const PeepVehicleDuty> duties, std::span<const PeepVehicleDuty *const> needs, uint32_t gone, AwayTimes &away)
{
	const ScaledTickCounter now = _scaled_tick_counter;
	CoverMatch match{duties, needs, std::vector<std::vector<size_t>>(needs.size()), std::vector<size_t>(duties.size(), CoverMatch::NONE), std::vector<size_t>(needs.size(), CoverMatch::NONE), {}};
	for (size_t i = 0; i < needs.size(); i++) {
		const PeepVehicleDuty &need = *needs[i];
		std::vector<std::pair<std::tuple<bool, bool, uint, uint32_t>, size_t>> ranked;
		for (size_t index = 0; index < duties.size(); index++) {
			const PeepVehicleDuty &standby = duties[index];
			if (standby.day != need.day || standby.time.vehicle != VehicleID::Invalid() || standby.peep == PEEP_NONE || standby.peep == gone) continue;
			if (away.At(standby.peep, need.time.start)) continue;
			/* One out past its time home can come only after a duty soon, but is back for a later day's. */
			if (need.time.start < now + COVER_AHEAD_TICKS && DriverOverruns(standby.peep, need.time)) continue;
			const auto seat = seats.find(standby.peep);
			if (seat == seats.end() || !StandbyFits(key, *seat->second, standby, need)) continue;
			ranked.emplace_back(CoverRank(standby.peep, need.time), index);
		}
		std::ranges::stable_sort(ranked, {}, [](const auto &entry) { return entry.first; });
		for (const auto &[rank, index] : ranked) match.fits[i].push_back(index);
	}
	std::vector<const PeepVehicleDuty *> matched(needs.size(), nullptr);
	for (size_t i = 0; i < needs.size(); i++) {
		match.seen.assign(duties.size(), false);
		match.Augment(i);
	}
	for (size_t i = 0; i < needs.size(); i++) {
		if (match.held[i] != CoverMatch::NONE) matched[i] = &duties[match.held[i]];
	}
	return matched;
}

/**
 * Whether the cover pinned in @p seat is out too late for its duty while a driver in @p duties that gave the duty up waits at home to take it back.
 * One still away or out late gets a timelier cover from #CoverAwayDuties instead.
 */
static bool CoverOutrun(std::span<const PeepVehicleDuty> duties, const PeepSeat &seat)
{
	const PeepDutyTime time{seat.duty_start, seat.duty_end, seat.duty_place, seat.duty_vehicle};
	if (!DriverOverruns(seat.peep, time)) return false;
	return std::ranges::any_of(duties, [&time](const PeepVehicleDuty &duty) {
		if (!SameSlot(duty.time, time)) return false;
		if (duty.peep == PEEP_NONE || DriverAway(duty.peep)) return false;
		/* Only one waiting at home for its duty, since #DropLostCovers wakes only such a one to take it back. */
		const Peep &peep = _peep_world.peeps[duty.peep];
		if (peep.state != PeepState::Home || peep.purpose != PeepPurpose::Work) return false;
		const PeepSeat *own = FindPeepSeat(duty.peep);
		return own != nullptr && HoldsDuty(*own, time) && own->duty_place == INVALID_TILE;
	});
}

/**
 * Drop the cover pins of the base at @p key that nobody needs any more: a cover gone away or stranded, a pin the rota no longer lists, and, after a
 * rota change since it was set, one to a duty with more covers than drivers who gave it up or clashing with the cover's own duties. The driver whose
 * duty a lost cover held is woken, so one back early takes it back.
 */
static void DropLostCovers(PeepRosterKey key, PeepRoster &roster, std::span<const PeepVehicleDuty> duties)
{
	const ScaledTickCounter now = _scaled_tick_counter;
	for (PeepSeat &seat : roster.seats) {
		if (seat.peep == PEEP_NONE || seat.duty_end <= now || seat.duty_vehicle == VehicleID::Invalid() || seat.duty_place == INVALID_TILE) continue;
		const Peep &peep = _peep_world.peeps[seat.peep];
		const bool lost = DriverAway(seat.peep) || peep.state == PeepState::Stranded || CoverOutrun(duties, seat);
		/* One on its way, a van booked for it included, keeps the pin. */
		if (!lost && (peep.state != PeepState::Home || peep.purpose == PeepPurpose::Van)) continue;
		const PeepDutyTime time{seat.duty_start, seat.duty_end, INVALID_TILE, seat.duty_vehicle};
		bool listed = false;
		bool own = false;
		for (const PeepVehicleDuty &duty : duties) {
			if (!SameSlot(duty.time, time)) continue;
			listed = true;
			if (duty.peep == seat.peep) own = true;
		}
		if (own) continue;
		if (listed && !lost) {
			/* One left filling a slot emptied since it was pinned stays, as it would have for the driver let go. */
			const CoverTally tally = CoverCount(roster, duties, time);
			const std::vector<PeepDutyTime> near = PeepDutiesNear(seat.peep, time.start, time.end);
			const bool clash = std::ranges::any_of(near, [&seat](const PeepDutyTime &mine) {
				return mine.vehicle != VehicleID::Invalid() && !DriverVehicleGone(seat.peep, mine.vehicle);
			});
			if (tally.covers <= tally.given_up + tally.empty && !clash) continue;
		}
		if (!listed && !lost) {
			const std::vector<PeepDutyTime> first = PeepVehicleDutiesBeforeLive(key, time.vehicle, now);
			if (std::ranges::any_of(first, [&time](const PeepDutyTime &duty) { return duty.start == time.start && duty.end == time.end; })) continue;
		}
		const uint32_t cover = seat.peep;
		DropPeepDuty(seat);
		/* Only one waiting at home for its duty is woken, since one with an outing planned reads its seat when it gets home. */
		auto waits = [](uint32_t driver) {
			const Peep &waiting = _peep_world.peeps[driver];
			return waiting.state == PeepState::Home && waiting.purpose == PeepPurpose::Work;
		};
		if (waits(cover)) RewakeSoon(cover);
		for (const PeepVehicleDuty &duty : duties) {
			if (!SameSlot(duty.time, time) || duty.peep == PEEP_NONE) continue;
			if (waits(duty.peep)) RewakeSoon(duty.peep);
		}
	}
}

/**
 * Give the next duty of each driver away from the base at @p tile, starting within #COVER_AHEAD_TICKS, to a free standby of that roster day, at the
 * duty's hours and place, as #MatchCovers pairs them. The away driver's seat gives the duty up, so it stays home if it comes back first. An empty
 * slot of the next duty of a vehicle waiting at a stop with nobody aboard takes a cover too. Returns a digest of the covers sent.
 */
static uint64_t CoverAwayDuties(TileIndex tile)
{
	const PeepRosterKey key = DriversKey(tile);
	PeepRoster *roster = PeepRosterAt(key);
	if (roster == nullptr) return 0;
	std::vector<uint32_t> away;
	for (const PeepSeat &seat : roster->seats) {
		if (seat.peep == PEEP_NONE || _peep_world.driver_aboard.contains(seat.peep)) continue;
		if (DriverAway(seat.peep) || DriverOnOuting(_peep_world.peeps[seat.peep])) away.push_back(seat.peep);
	}
	std::ranges::sort(away);
	const ScaledTickCounter now = _scaled_tick_counter;
	/* A day past the window, so a duty soon sees every standby of its roster day, as #DriverMayGoAway does. */
	const std::vector<PeepVehicleDuty> duties = PeepRosterDutiesIn(key, now, now + COVER_AHEAD_TICKS + PEEP_TICKS_PER_DAY);
	DropLostCovers(key, *roster, duties);
	const btree::btree_map<uint32_t, PeepSeat *> seats = SeatsByPeep(*roster);
	/* Covers out too late for their duty while its own driver is still away or out late, each with the duty listed for it. */
	std::vector<std::pair<PeepSeat *, const PeepVehicleDuty *>> late;
	for (PeepSeat &seat : roster->seats) {
		if (seat.peep == PEEP_NONE || seat.duty_end <= now || seat.duty_vehicle == VehicleID::Invalid() || seat.duty_place == INVALID_TILE) continue;
		const PeepDutyTime time{seat.duty_start, seat.duty_end, seat.duty_place, seat.duty_vehicle};
		auto same = [&time](const PeepVehicleDuty &duty) {
			return SameSlot(duty.time, time) && duty.peep != PEEP_NONE;
		};
		if (!DriverOverruns(seat.peep, time)) continue;
		if (std::ranges::any_of(duties, [&](const PeepVehicleDuty &duty) { return same(duty) && duty.peep == seat.peep; })) continue;
		const auto owner = std::ranges::find_if(duties, [&](const PeepVehicleDuty &duty) {
			if (!same(duty) || _peep_world.driver_aboard.contains(duty.peep)) return false;
			const PeepSeat *own = FindPeepSeat(duty.peep);
			if (own == nullptr || !HoldsDuty(*own, time) || own->duty_place != INVALID_TILE) return false;
			return DriverAway(duty.peep) || DriverOverruns(duty.peep, duty.time);
		});
		if (owner != duties.end()) late.emplace_back(&seat, &*owner);
	}
	/* The next duty of each vehicle left at a stop with nobody aboard. Its empty slots cannot wait for a hire, since nobody else drives it on. */
	btree::btree_set<std::tuple<ScaledTickCounter, ScaledTickCounter, VehicleID>> stranded;
	for (const auto &[id, crew] : _peep_world.vehicle_crews) {
		if (crew.base != tile || !NobodyAboard(crew) || crew.parked == StationID::Invalid()) continue;
		const Vehicle *v = Vehicle::GetIfValid(id);
		if (v == nullptr || ParkedStation(v, crew) == nullptr) continue;
		const std::optional<PeepVehicleDuty> next = NextPeepVehicleDuty(key, id, now);
		if (next.has_value() && next->time.start < now + COVER_AHEAD_TICKS) stranded.insert({next->time.start, next->time.end, id});
	}
	if (away.empty() && late.empty() && stranded.empty()) return 0;
	std::vector<const PeepVehicleDuty *> given;
	for (const uint32_t index : away) {
		const auto own = std::ranges::find_if(duties, [index](const PeepVehicleDuty &duty) {
			return duty.peep == index && duty.time.vehicle != VehicleID::Invalid() && !DriverVehicleGone(index, duty.time.vehicle);
		});
		if (own == duties.end() || own->time.start >= now + COVER_AHEAD_TICKS) continue;
		const bool away_now = DriverAway(index);
		if (!away_now && !DriverOverruns(index, own->time)) continue;
		PeepSeat &seat = *seats.find(index)->second;
		/* One out late gives its duty up only once a standby that comes in time takes it, below. */
		if (away_now && (!HoldsDuty(seat, own->time) || seat.duty_place != INVALID_TILE)) {
			HoldPeepDuty(seat, own->time, INVALID_TILE);
			_peep_trip_stats.away_duties++;
		}
		given.push_back(&*own);
	}
	/* Those away first, the only ones #DriverMayGoAway counts on, then those out late, each earliest first. */
	std::ranges::stable_sort(given, {}, [](const PeepVehicleDuty *duty) { return std::tuple(!DriverAway(duty->peep), duty->time.start, duty->peep); });
	/* Each duty wants a cover for each seat that gave it up or gives it up now, less those it has, as #DriverMayGoAway counts: an empty slot waits for
	 * a hire. The latest in that order are the ones wanting, so one out late keeps its duty while a cover is left over. */
	btree::btree_map<std::tuple<ScaledTickCounter, ScaledTickCounter, VehicleID>, std::vector<const PeepVehicleDuty *>> groups;
	for (const PeepVehicleDuty *own : given) groups[{own->time.start, own->time.end, own->time.vehicle}].push_back(own);
	/* The seats of @p group that give their duty up now. */
	auto giving_up = [&seats](std::span<const PeepVehicleDuty *const> group) -> size_t {
		return std::ranges::count_if(group, [&seats](const PeepVehicleDuty *own) {
			const PeepSeat &own_seat = *seats.find(own->peep)->second;
			return !HoldsDuty(own_seat, own->time) || own_seat.duty_place != INVALID_TILE;
		});
	};
	btree::btree_set<const PeepVehicleDuty *> wanting;
	for (const auto &[time, group] : groups) {
		const CoverTally tally = CoverCount(*roster, duties, group.front()->time);
		const size_t giving = giving_up(group);
		const size_t wanted = std::min(group.size(), tally.given_up + giving > tally.covers ? tally.given_up + giving - tally.covers : 0);
		for (size_t i = group.size() - wanted; i < group.size(); i++) wanting.insert(group[i]);
	}
	std::vector<const PeepVehicleDuty *> needs;
	for (const PeepVehicleDuty *own : given) {
		if (wanting.contains(own)) needs.push_back(own);
	}
	/* After the duties of drivers away, which #DriverMayGoAway counts on, come the empty slots of each stranded vehicle's duty, less those its spare covers fill. */
	for (const auto &time : stranded) {
		const auto [start, end, vehicle] = time;
		const PeepDutyTime slot{start, end, INVALID_TILE, vehicle};
		const CoverTally tally = CoverCount(*roster, duties, slot);
		const auto group = groups.find(time);
		const size_t giving = group == groups.end() ? 0 : giving_up(group->second);
		const size_t spare = tally.covers > tally.given_up + giving ? tally.covers - tally.given_up - giving : 0;
		size_t wanted = tally.empty > spare ? tally.empty - spare : 0;
		for (const PeepVehicleDuty &duty : duties) {
			if (wanted == 0) break;
			if (duty.peep != PEEP_NONE || !SameSlot(duty.time, slot)) continue;
			needs.push_back(&duty);
			wanted--;
		}
	}
	/* Late covers come last, so a timelier one goes only to a duty no other need wants it for. */
	const size_t late_from = needs.size();
	for (const auto &[seat, owner] : late) needs.push_back(owner);
	AwayTimes away_times;
	const std::vector<const PeepVehicleDuty *> matched = MatchCovers(key, seats, duties, needs, PEEP_NONE, away_times);
	uint64_t digest = 0;
	/* Pin @p cover to @p own's duty, the duty's own seat giving it up. */
	auto pin = [&](const PeepVehicleDuty *own, uint32_t cover) {
		const uint32_t index = own->peep;
		if (index != PEEP_NONE) {
			PeepSeat &own_seat = *seats.find(index)->second;
			if (!HoldsDuty(own_seat, own->time) || own_seat.duty_place != INVALID_TILE) {
				HoldPeepDuty(own_seat, own->time, INVALID_TILE);
				_peep_trip_stats.away_duties++;
			}
		}
		PeepSeat &cover_seat = *seats.find(cover)->second;
		HoldPeepDuty(cover_seat, own->time, own->time.place);
		cover_seat.duty_place = DriverDutyPlace(cover_seat, own->time.place);
		/* One out comes home to a wake that reads the pin. */
		WakeForPin(cover);
		_peep_trip_stats.away_covers++;
		digest = MixDigest(digest, (static_cast<uint64_t>(cover) << 32) | index);
		const uint start = static_cast<uint>((own->time.start % PEEP_TICKS_PER_DAY) / PEEP_TICKS_PER_MINUTE);
		std::string_view owner = "empty";
		if (index != PEEP_NONE) {
			const PeepState owner_state = _peep_world.peeps[index].state;
			owner = DriverAway(index) ? "away" : (owner_state == PeepState::Riding ? "riding late" : (owner_state == PeepState::Stranded ? "stranded" : "out late"));
		}
		Debug(misc, 3, "driver,cover,vehicle {},away {},on {},from {:02}:{:02},owner {}{}", own->time.vehicle, index, cover, start / 60, start % 60, owner, DriverOverruns(cover, own->time) ? ",out late" : "");
	};
	for (size_t i = late_from; i < needs.size(); i++) {
		const PeepVehicleDuty *match = matched[i];
		if (match == nullptr || !CoverFree(seats, *match) || DriverOverruns(match->peep, needs[i]->time)) continue;
		PeepSeat &late_seat = *late[i - late_from].first;
		DropPeepDuty(late_seat);
		pin(needs[i], match->peep);
	}
	for (size_t i = 0; i < late_from; i++) {
		const PeepVehicleDuty *own = needs[i];
		const uint32_t index = own->peep;
		const uint start = static_cast<uint>((own->time.start % PEEP_TICKS_PER_DAY) / PEEP_TICKS_PER_MINUTE);
		/* Wait for a busy matched standby while there is time, since taking another can rob a need of a later day. */
		const bool wait = matched[i] != nullptr && !CoverFree(seats, *matched[i]);
		if (wait && own->time.start >= now + COVER_WAIT_TICKS) {
			Debug(misc, 3, "driver,cover waits,vehicle {},away {},on {},from {:02}:{:02}", own->time.vehicle, index, matched[i]->peep, start / 60, start % 60);
			continue;
		}
		/* Unmatched, or its match still busy close to the start, it takes a standby no need was matched to, one out late last. */
		const uint32_t cover = matched[i] != nullptr && !wait ? matched[i]->peep : CoverPeep(key, seats, duties, *own, matched);
		if (cover == PEEP_NONE) {
			Debug(misc, 3, "driver,no cover,vehicle {},away {},base {},{},from {:02}:{:02}", own->time.vehicle, index, TileX(tile), TileY(tile), start / 60, start % 60);
			continue;
		}
		/* One out late keeps its duty rather than hand it to a standby as late as itself. */
		if (index != PEEP_NONE && !DriverAway(index) && DriverOverruns(cover, own->time)) continue;
		pin(own, cover);
	}
	return digest;
}

bool DriverMayGoAway(uint32_t index, ScaledTickCounter until)
{
	const PeepRosterKey key = DriversKey(_peep_world.peeps[index].work);
	PeepRoster *roster = PeepRosterAt(key);
	if (roster == nullptr) return true;
	const btree::btree_map<uint32_t, PeepSeat *> seats = SeatsByPeep(*roster);
	const ScaledTickCounter now = _scaled_tick_counter;
	/* A day past the trip, so a duty on its last day sees every standby of its roster day. */
	const std::vector<PeepVehicleDuty> duties = PeepRosterDutiesIn(key, now, until + PEEP_TICKS_PER_DAY);
	AwayTimes away;
	btree::btree_set<int64_t> days;
	for (const PeepVehicleDuty &duty : duties) {
		if (duty.peep == index && duty.time.start < until) days.insert(duty.day);
	}
	/* The needs on those days no standby takes: each duty of a driver away, its own too once @p leaving, less the covers that stay. */
	auto uncovered = [&](bool leaving) {
		const uint32_t gone = leaving ? index : PEEP_NONE;
		btree::btree_map<std::tuple<ScaledTickCounter, ScaledTickCounter, VehicleID>, std::vector<const PeepVehicleDuty *>> wanting;
		for (const PeepVehicleDuty &duty : duties) {
			if (!days.contains(duty.day) || duty.peep == PEEP_NONE || duty.time.vehicle == VehicleID::Invalid()) continue;
			if (DriverVehicleGone(duty.peep, duty.time.vehicle)) continue;
			/* A seat home again that gave its duty up counts too, as #CoverAwayDuties counts it. */
			const auto seat = seats.find(duty.peep);
			const bool given_up = seat != seats.end() && HoldsDuty(*seat->second, duty.time) && seat->second->duty_place == INVALID_TILE;
			if (duty.peep != gone && !given_up && !away.At(duty.peep, duty.time.start)) continue;
			wanting[{duty.time.start, duty.time.end, duty.time.vehicle}].push_back(&duty);
		}
		std::vector<const PeepVehicleDuty *> needs;
		for (const auto &[time, group] : wanting) {
			const auto [start, end, vehicle] = time;
			const uint covers = CoverCount(*roster, duties, PeepDutyTime{start, end, INVALID_TILE, vehicle}, gone).covers;
			for (size_t i = std::min<size_t>(covers, group.size()); i < group.size(); i++) needs.push_back(group[i]);
		}
		/* In the order #CoverAwayDuties matches them. */
		std::ranges::stable_sort(needs, {}, [](const PeepVehicleDuty *duty) { return std::pair(duty->time.start, duty->peep); });
		const std::vector<const PeepVehicleDuty *> matched = MatchCovers(key, seats, duties, needs, gone, away);
		return std::ranges::count(matched, nullptr);
	};
	/* A duty left uncovered whoever goes is not this driver's to answer for. */
	return uncovered(true) <= uncovered(false);
}

uint64_t CoverAwayDrivers()
{
	std::vector<TileIndex> bases;
	for (const auto &[key, roster] : _peep_world.rosters) {
		if (key.staff == PeepStaff::Drivers) bases.push_back(key.tile);
	}
	uint64_t digest = 0;
	for (const TileIndex tile : bases) digest = MixDigest(digest, CoverAwayDuties(tile));
	return digest;
}

void DriverTakesBack(uint32_t index)
{
	PeepSeat &seat = *FindPeepSeat(index);
	const ScaledTickCounter now = _scaled_tick_counter;
	if (seat.duty_vehicle == VehicleID::Invalid() || seat.duty_end <= now || seat.duty_place != INVALID_TILE || DriverAway(index)) return;
	const PeepRosterKey key = DriversKey(_peep_world.peeps[index].work);
	const PeepDutyTime time{seat.duty_start, seat.duty_end, INVALID_TILE, seat.duty_vehicle};
	const std::vector<PeepVehicleDuty> duties = PeepRosterDutiesIn(key, time.start, time.end);
	const auto own = std::ranges::find_if(duties, [&](const PeepVehicleDuty &duty) {
		return duty.peep == index && SameSlot(duty.time, time);
	});
	/* A rota change since it gave the duty up gave it to another, so it plans afresh. */
	if (own == duties.end()) {
		DropPeepDuty(seat);
		return;
	}
	const CoverTally tally = CoverCount(*PeepRosterAt(key), duties, time);
	if (tally.covers >= tally.given_up + tally.empty) return;
	HoldPeepDuty(seat, own->time, own->time.place);
	seat.duty_place = DriverDutyPlace(seat, own->time.place);
}

bool DriverCoveredToday(const PeepSeat &seat, const PeepDutyTime &duty)
{
	if (duty.vehicle != VehicleID::Invalid()) return false;
	const PeepRosterKey key = DriversKey(_peep_world.peeps[seat.peep].work);
	return CoversOn(key, seat, PeepRosterDutyDay(key, duty));
}

void AfterLoadDrivers()
{
	for (uint32_t index = 0; index < _peep_world.peeps.size(); index++) {
		Peep &peep = _peep_world.peeps[index];
		if (!peep.driver || FindPeepSeat(index) != nullptr) continue;
		peep.driver = 0;
		peep.work = INVALID_TILE;
		peep.starting = false;
		peep.commute = PEEP_COMMUTE_UNSET;
	}
	_peep_world.driver_aboard.clear();
	for (auto it = _peep_world.vehicle_crews.begin(); it != _peep_world.vehicle_crews.end();) {
		const Vehicle *v = Vehicle::GetIfValid(it->first);
		if (v == nullptr || !v->IsPrimaryVehicle()) {
			it = _peep_world.vehicle_crews.erase(it);
			continue;
		}
		PeepVehicleCrew &crew = it->second;
		std::erase_if(crew.aboard, [&crew](uint32_t index) {
			if (index >= _peep_world.peeps.size() || _peep_world.driver_aboard.contains(index)) return true;
			const Peep &peep = _peep_world.peeps[index];
			return !peep.driver || peep.work != crew.base || peep.state != PeepState::AtWork;
		});
		std::ranges::sort(crew.aboard);
		crew.aboard.erase(std::ranges::unique(crew.aboard).begin(), crew.aboard.end());
		for (const uint32_t index : crew.aboard) _peep_world.driver_aboard[index] = it->first;
		++it;
	}
	for (auto it = _peep_world.driver_held.begin(); it != _peep_world.driver_held.end();) {
		it = PeepRosterAt(DriversKey(it->first)) != nullptr ? std::next(it) : _peep_world.driver_held.erase(it);
	}
	for (auto it = _peep_world.driver_unreachable.begin(); it != _peep_world.driver_unreachable.end();) {
		it = PeepRosterAt(DriversKey(*it)) != nullptr ? std::next(it) : _peep_world.driver_unreachable.erase(it);
	}
}

uint PeepDriversOff()
{
	uint off = 0;
	size_t aboard = 0;
	for (const auto &[id, crew] : _peep_world.vehicle_crews) {
		const Vehicle *v = Vehicle::GetIfValid(id);
		if (v == nullptr || !v->IsPrimaryVehicle() || !std::ranges::is_sorted(crew.aboard)) off++;
		for (const uint32_t index : crew.aboard) {
			aboard++;
			const auto it = _peep_world.driver_aboard.find(index);
			if (it == _peep_world.driver_aboard.end() || it->second != id || !_peep_world.peeps[index].driver || _peep_world.peeps[index].state != PeepState::AtWork) off++;
		}
	}
	if (aboard != _peep_world.driver_aboard.size()) off++;
	for (uint32_t index = 0; index < _peep_world.peeps.size(); index++) {
		const Peep &peep = _peep_world.peeps[index];
		if (!peep.driver) continue;
		if (peep.state == PeepState::Free || FindPeepSeat(index) == nullptr || !IsPeepDriverBase(peep.work) || peep.night_shift) off++;
	}
	return off;
}

PeepCrewView GetPeepCrewView(const Vehicle *v)
{
	PeepCrewView view;
	if (!_peep_world.populated) return view;
	const auto it = _peep_world.vehicle_crews.find(v->index);
	if (it == _peep_world.vehicle_crews.end()) return view;
	const PeepVehicleCrew &crew = it->second;
	view.need = crew.need;
	view.aboard = static_cast<uint>(crew.aboard.size());
	view.base = crew.base;
	if (crew.aboard.empty()) return view;
	view.first = crew.aboard.front();
	view.first_town = PeepHomeTown(_peep_world.peeps[view.first]);
	for (const uint32_t index : crew.aboard) {
		const PeepSeat *seat = FindPeepSeat(index);
		if (seat == nullptr || seat->duty_end == 0) continue;
		if (view.until == 0 || seat->duty_end < view.until) view.until = seat->duty_end;
	}
	return view;
}

uint PeepClockHHMM(ScaledTickCounter tick)
{
	const uint minute = static_cast<uint>((tick % PEEP_TICKS_PER_DAY) / PEEP_TICKS_PER_MINUTE);
	return PeepMinuteHHMM(minute);
}

/** Whether @p v, held in its depot on call, has its whole crew aboard or waiting at its base on a duty of it. */
static bool CrewWaitsOnCall(const Vehicle *v, const PeepVehicleCrew &crew)
{
	if (!VehicleWaitsInDepot(v)) return false;
	size_t there = crew.aboard.size();
	const PeepRoster *roster = PeepRosterAt(DriversKey(crew.base));
	if (roster == nullptr) return there >= crew.need;
	const ScaledTickCounter now = _scaled_tick_counter;
	for (const PeepSeat &seat : roster->seats) {
		if (seat.peep == PEEP_NONE || seat.duty_vehicle != v->index || seat.duty_end <= now || std::ranges::binary_search(crew.aboard, seat.peep)) continue;
		const Peep &peep = _peep_world.peeps[seat.peep];
		if (peep.state == PeepState::AtWork && peep.place == crew.base && peep.purpose != PeepPurpose::Van) there++;
	}
	return there >= crew.need;
}

PeepDriverDoing PeepDriverDoingNow(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	const bool by_van = peep.purpose == PeepPurpose::Van;
	const bool to_work = by_van || peep.purpose == PeepPurpose::Work;
	if (_peep_world.driver_aboard.contains(index)) return PeepDriverDoing::Aboard;
	if (peep.state == PeepState::Stranded) return PeepDriverDoing::Stranded;
	if (peep.state != PeepState::InVan && DriverAway(index)) return PeepDriverDoing::Away;
	switch (peep.state) {
		case PeepState::Home: return by_van ? PeepDriverDoing::AwaitsVan : PeepDriverDoing::AtHome;
		case PeepState::AtWork: return by_van ? PeepDriverDoing::AwaitsVan : PeepDriverDoing::AtWork;
		case PeepState::Visiting: return PeepDriverDoing::Out;
		default: break;
	}
	if (peep.target == peep.home) return PeepDriverDoing::GoingHome;
	if (peep.state == PeepState::InVan) return PeepDriverDoing::InVan;
	if (!to_work) return PeepDriverDoing::Out;
	if (peep.state != PeepState::Walking) return PeepDriverDoing::OnTheWay;
	const PeepSeat *seat = FindPeepSeat(index);
	const bool to_van_stop = by_van && seat != nullptr && peep.target != seat->duty_place;
	return to_van_stop ? PeepDriverDoing::AwaitsVan : PeepDriverDoing::OnFoot;
}

/** Why @p wait's driver, with a duty from @p duty_start and @p ride if booked on a van, is not at the vehicle, and the time that goes with it, 0 for none. */
static std::pair<PeepDriverDelay, ScaledTickCounter> DriverDelay(const PeepCrewWait &wait, ScaledTickCounter duty_start, const std::optional<PeepVanRide> &ride)
{
	const ScaledTickCounter now = _scaled_tick_counter;
	const Peep &peep = _peep_world.peeps[wait.driver];
	if (ride.has_value()) {
		if (ride->van == VehicleID::Invalid()) return {PeepDriverDelay::VanPlanned, ride->leaves};
		if (ride->due >= now) return {PeepDriverDelay::VanOut, ride->due};
		return {PeepDriverDelay::VanLate, 0};
	}
	if (wait.doing == PeepDriverDoing::OnFoot) return {peep.purpose == PeepPurpose::Van ? PeepDriverDelay::WalksIn : PeepDriverDelay::OnFoot, peep.next_event};
	if (now < duty_start) return {PeepDriverDelay::NextShift, duty_start};
	switch (wait.doing) {
		case PeepDriverDoing::AtWork: return {PeepDriverDelay::Boarding, 0};
		case PeepDriverDoing::AwaitsVan:
		case PeepDriverDoing::InVan:
		case PeepDriverDoing::OnTheWay: return {PeepDriverDelay::OnTheWay, 0};
		default: return {PeepDriverDelay::Late, 0};
	}
}

PeepCrewWait GetPeepCrewWait(const Vehicle *v)
{
	PeepCrewWait wait;
	if (!_peep_world.populated) return wait;
	const auto it = _peep_world.vehicle_crews.find(v->index);
	if (it == _peep_world.vehicle_crews.end()) return wait;
	const PeepVehicleCrew &crew = it->second;
	if (crew.aboard.size() >= crew.need) return wait;
	/* Shown only where a start gate holds it: its base, or the stop its crew left it at for the night. */
	if (ParkedStation(v, crew) == nullptr) {
		if (!v->IsChainInDepot()) return wait;
		const TileIndex depot = DepotPlaceOf(v);
		if (depot == INVALID_TILE || (crew.base != INVALID_TILE && depot != crew.base)) return wait;
	}
	wait.state = PeepCrewWaitState::Unknown;
	if (crew.base == INVALID_TILE) return wait;
	if (CrewWaitsOnCall(v, crew)) return PeepCrewWait{};
	const ScaledTickCounter now = _scaled_tick_counter;
	const PeepRosterKey key = DriversKey(crew.base);
	std::optional<ScaledTickCounter> due;
	ScaledTickCounter duty_start = 0;
	uint32_t driver = PEEP_NONE;
	std::optional<PeepVanRide> driver_ride;
	/* A driver whose home went leaves the map once off its vehicle (#MoveOut), so it does not come. */
	auto comes = [&crew](uint32_t index) { return _peep_world.peeps[index].home != INVALID_TILE && !std::ranges::binary_search(crew.aboard, index); };
	const PeepRoster *roster = PeepRosterAt(key);
	if (roster != nullptr) {
		for (const PeepSeat &seat : roster->seats) {
			if (seat.peep == PEEP_NONE || seat.duty_vehicle != v->index || seat.duty_end <= now || seat.duty_place == INVALID_TILE) continue;
			if (!comes(seat.peep)) continue;
			const Peep &peep = _peep_world.peeps[seat.peep];
			/* One booked on a van is due when its van plans to reach its place, one late for a duty under way now or at the end of its walk. */
			const std::optional<PeepVanRide> ride = peep.purpose == PeepPurpose::Van ? FindPeepVanRide(seat.peep) : std::nullopt;
			const bool travelling = peep.state == PeepState::Walking || peep.state == PeepState::Driven;
			const ScaledTickCounter arrives = ride.has_value() ? ride->due : (travelling ? peep.next_event : now);
			const ScaledTickCounter at = std::max<ScaledTickCounter>(seat.duty_start, arrives);
			if (due.has_value() && at >= *due) continue;
			due = at;
			duty_start = seat.duty_start;
			driver = seat.peep;
			driver_ride = ride;
		}
	}
	/* A later shift can be handed out first, so the next one by the rota goes before it. */
	if (roster != nullptr && (!due.has_value() || duty_start > now)) {
		const std::optional<PeepVehicleDuty> next = NextPeepVehicleDuty(key, v->index, now);
		if (next.has_value() && (!due.has_value() || next->time.start < duty_start)) {
			const std::vector<uint32_t> turns = NextDutyDrivers(v, key, *roster, *next);
			const auto turn = std::ranges::find_if(turns, [&comes](uint32_t index) { return comes(index) && !DriverAway(index); });
			if (turn != turns.end()) {
				due = duty_start = next->time.start;
				driver = *turn;
				driver_ride.reset();
			}
		}
	}
	if (!due.has_value()) {
		if (_peep_world.driver_unreachable.contains(crew.base)) wait.state = PeepCrewWaitState::Unreachable;
		return wait;
	}
	const Peep &peep = _peep_world.peeps[driver];
	wait.state = PeepCrewWaitState::Due;
	wait.driver = driver;
	wait.town = PeepHomeTown(peep);
	wait.home = peep.home;
	wait.doing = PeepDriverDoingNow(driver);
	wait.late = duty_start <= now && wait.doing != PeepDriverDoing::AtWork;
	std::tie(wait.delay, wait.due) = DriverDelay(wait, duty_start, driver_ride);
	if (driver_ride.has_value()) {
		wait.van = driver_ride->van;
		wait.pick_up = driver_ride->pick_up;
		wait.pick_up_home = driver_ride->pick_up != INVALID_TILE && IsPeepVanStopBesideHome(peep.home, driver_ride->pick_up);
	}
	return wait;
}

/**
 * Who drives @p v on the slots at @p time: the drivers whose turn it is, @p turns, with each that gave it up replaced by a cover, or by nobody while
 * there is none. A driver away stays listed until a cover holds its slot.
 */
static void AddShiftDrivers(std::vector<PeepVehicleShift> &shifts, const PeepRoster &roster, const PeepDutyTime &time, const std::vector<uint32_t> &turns)
{
	std::vector<uint32_t> covers;
	for (const PeepSeat &seat : roster.seats) {
		if (seat.peep == PEEP_NONE || !HoldsDuty(seat, time) || seat.duty_place == INVALID_TILE) continue;
		if (std::ranges::find(turns, seat.peep) == turns.end()) covers.push_back(seat.peep);
	}
	auto next_cover = covers.begin();
	for (const uint32_t turn : turns) {
		const PeepSeat *seat = turn != PEEP_NONE ? FindPeepSeat(turn) : nullptr;
		const bool gave_up = seat != nullptr && HoldsDuty(*seat, time) && seat->duty_place == INVALID_TILE;
		const bool open = turn == PEEP_NONE || gave_up;
		uint32_t driver = open ? PEEP_NONE : turn;
		if ((open || DriverAway(turn)) && next_cover != covers.end()) driver = *next_cover++;
		shifts.push_back({time.start, time.end, driver});
	}
	for (; next_cover != covers.end(); ++next_cover) shifts.push_back({time.start, time.end, *next_cover});
}

std::vector<PeepVehicleShift> PeepVehicleShifts(const Vehicle *v)
{
	std::vector<PeepVehicleShift> shifts;
	const auto it = _peep_world.vehicle_crews.find(v->index);
	if (!_peep_world.populated || it == _peep_world.vehicle_crews.end() || it->second.base == INVALID_TILE) return shifts;
	const PeepRosterKey key = DriversKey(it->second.base);
	const PeepRoster *roster = PeepRosterAt(key);
	if (roster == nullptr) return shifts;
	const ScaledTickCounter now = _scaled_tick_counter;

	/* The slots of the rota days, those a new rota covers before its first day, and those held that neither lists any more. */
	std::vector<std::pair<PeepDutyTime, std::vector<uint32_t>>> slots;
	auto slot_at = [&slots](const PeepDutyTime &time) -> std::vector<uint32_t> & {
		const auto slot = std::ranges::find_if(slots, [&time](const auto &other) { return SameSlot(other.first, time); });
		return slot != slots.end() ? slot->second : slots.emplace_back(time, std::vector<uint32_t>{}).second;
	};
	const std::optional<PeepVehicleDuty> next = NextPeepVehicleDuty(key, v->index, now);
	const ScaledTickCounter until = (next.has_value() ? std::max<ScaledTickCounter>(next->time.start, now) : now) + PEEP_TICKS_PER_DAY;
	for (const PeepVehicleDuty &duty : PeepRosterDutiesIn(key, now, until)) {
		if (duty.time.vehicle == v->index) slot_at(duty.time).push_back(duty.peep);
	}
	for (const PeepDutyTime &time : PeepVehicleDutiesBeforeLive(key, v->index, now)) slot_at(time).push_back(PEEP_NONE);
	for (const PeepSeat &seat : roster->seats) {
		if (seat.peep == PEEP_NONE || seat.duty_vehicle != v->index || seat.duty_end <= now || seat.duty_place == INVALID_TILE) continue;
		slot_at({seat.duty_start, seat.duty_end, seat.duty_place, seat.duty_vehicle});
	}
	for (const auto &[time, turns] : slots) AddShiftDrivers(shifts, *roster, time, turns);

	for (const uint32_t index : it->second.aboard) {
		const PeepSeat *seat = FindPeepSeat(index);
		/* Its shift under way, or the one it got in early for. */
		const bool listed = std::ranges::any_of(shifts, [index, now, seat](const PeepVehicleShift &shift) {
			return shift.driver == index && (shift.start <= now || (seat != nullptr && shift.start == seat->duty_start));
		});
		if (listed) continue;
		shifts.push_back({seat != nullptr ? std::min(seat->duty_start, now) : now, seat != nullptr ? std::min(seat->duty_end, now) : now, index});
	}
	std::ranges::stable_sort(shifts, {}, [](const PeepVehicleShift &shift) { return std::pair{shift.start, shift.end}; });
	const auto first = std::ranges::find_if(shifts, [now](const PeepVehicleShift &shift) { return shift.end > now; });
	if (first != shifts.end()) {
		const ScaledTickCounter day_end = first->start + PEEP_TICKS_PER_DAY;
		std::erase_if(shifts, [day_end](const PeepVehicleShift &shift) { return shift.start >= day_end; });
	}
	return shifts;
}
