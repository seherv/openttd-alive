/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_text.cpp What a peep does, where it goes and the steps of its trip in words, for the person window and the people list (docs/ui/people-follow.md). */

#include "../stdafx.h"
#include "peep_text.h"
#include "peep_gui.h"
#include "peep_internal.h"
#include "peep_line_gui.h"
#include "peep_van.h"
#include "peep_world.h"
#include "../house.h"
#include "../industry.h"
#include "../industry_map.h"
#include "../station_base.h"
#include "../station_map.h"
#include "../strings_func.h"
#include "../town.h"
#include "../town_map.h"
#include "../vehicle_base.h"
#include "../table/strings.h"

#include "../safeguards.h"

static PeepLink StationLink(StationID station, TownID local_town)
{
	return {PeepStopName(Station::Get(station), local_town), station};
}

PeepLink PeepTownLink(TownID town)
{
	return {GetString(STR_TOWN_NAME, town), town};
}

PeepText PeepPlaceName(TileIndex tile, TownID local_town)
{
	if (tile == INVALID_TILE || tile >= Map::Size()) return {};
	PeepText text;
	if (IsTileType(tile, TileType::House)) {
		text.links.push_back({GetString(GetHouseName(GetHouseType(tile), tile)), tile});
	} else if (IsTileType(tile, TileType::Industry)) {
		text.links.push_back({GetString(STR_INDUSTRY_NAME, GetIndustryIndex(tile)), tile});
	} else if (IsTileType(tile, TileType::Station)) {
		text.links.push_back(StationLink(GetStationIndex(tile), local_town));
	} else if (const TownID town = PlaceTown(tile); town != TownID::Invalid()) {
		text.links.push_back(PeepTownLink(town));
	} else {
		return {};
	}
	text.value = text.links.front().text;
	return text;
}

PeepText PeepPlaceText(TileIndex tile)
{
	PeepText text = PeepPlaceName(tile);
	if (text.value.empty() || !IsTileType(tile, TileType::House)) return text;
	const TownID town = GetTownIndex(tile);
	text.value = GetString(STR_PEEP_VIEW_PLACE_HOUSE, text.value, town);
	text.links.push_back(PeepTownLink(town));
	return text;
}

std::string PeepClockText(ScaledTickCounter tick)
{
	return LineClockText(static_cast<uint>(tick % PEEP_TICKS_PER_DAY) / PEEP_TICKS_PER_MINUTE);
}

/** Game minutes the span @p ticks takes, a started one counted whole. */
static uint MinutesOf(ScaledTickCounter ticks)
{
	return static_cast<uint>((ticks + PEEP_TICKS_PER_MINUTE - 1) / PEEP_TICKS_PER_MINUTE);
}

/** Game minutes from now until @p tick, none once it is past. */
static uint MinutesUntil(ScaledTickCounter tick)
{
	return tick <= _scaled_tick_counter ? 0 : MinutesOf(tick - _scaled_tick_counter);
}

StringID PeepOutFor(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	if (peep.family_visit) return STR_PEEP_WHERE_FAMILY;
	switch (peep.purpose) {
		case PeepPurpose::Work:
		case PeepPurpose::Retry: return STR_PEEP_WHERE_WORK;
		case PeepPurpose::Tour: return STR_PEEP_WHERE_TOUR;
		case PeepPurpose::Family: return STR_PEEP_WHERE_FAMILY;
		case PeepPurpose::Shop:
		case PeepPurpose::Goods: return STR_PEEP_WHERE_SHOPS;
		case PeepPurpose::Clinic: return STR_PEEP_WHERE_CLINIC;
		case PeepPurpose::Meal: return STR_PEEP_WHERE_MEAL;
		case PeepPurpose::Lunch: return STR_PEEP_WHERE_LUNCH;
		case PeepPurpose::Stroll: return PeepHasDog(index) ? STR_PEEP_WHERE_DOG : STR_PEEP_WHERE_STROLL;
		case PeepPurpose::School: return peep.Age() == PeepAge::Student ? STR_PEEP_WHERE_UNIVERSITY : STR_PEEP_WHERE_SCHOOL;
		case PeepPurpose::Escort: return STR_PEEP_WHERE_ESCORT;
		case PeepPurpose::Bar: return PeepBarIsTapas(_scaled_tick_counter) ? STR_PEEP_WHERE_TAPAS : STR_PEEP_WHERE_BREAKFAST;
		case PeepPurpose::Platform: return STR_PEEP_WHERE_PLATFORM;
		default: return STR_PEEP_WHERE_OUT;
	}
}

StringID PeepGoingWhere(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	if (peep.target != INVALID_TILE && peep.target == peep.home) return STR_PEEP_WHERE_HOME;
	if (peep.driver) return STR_PEEP_WHERE_DUTY;
	if (peep.target == INVALID_TILE) return PeepOutFor(index);
	if (peep.target == peep.work) return STR_PEEP_WHERE_WORK;
	if (peep.target == GuestBed(index)) return STR_PEEP_WHERE_BED;
	return PeepOutFor(index);
}

StringID PeepVisitString(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	if (peep.family_visit) return STR_PEEP_VIEW_NOW_FAMILY;
	switch (peep.purpose) {
		case PeepPurpose::Shop:
		case PeepPurpose::Goods: return STR_PEEP_VIEW_NOW_SHOPPING;
		case PeepPurpose::Clinic: return STR_PEEP_VIEW_NOW_CLINIC;
		case PeepPurpose::Meal:
		case PeepPurpose::Lunch: return STR_PEEP_VIEW_NOW_MEAL;
		case PeepPurpose::Bar: return PeepBarIsTapas(_scaled_tick_counter) ? STR_PEEP_VIEW_NOW_TAPAS : STR_PEEP_VIEW_NOW_BREAKFAST;
		case PeepPurpose::Stroll: return PeepHasDog(index) ? STR_PEEP_VIEW_NOW_DOG : STR_PEEP_VIEW_NOW_STROLL;
		case PeepPurpose::School: return STR_PEEP_VIEW_NOW_SCHOOL;
		default: return STR_PEEP_VIEW_NOW_OUT;
	}
}

/** What peep @p index at home goes out for at its next event, when that has no known way yet. */
static StringID PlannedOutingString(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	switch (peep.purpose) {
		case PeepPurpose::Work:
			if (peep.work == INVALID_TILE) return peep.seeks_work ? STR_PEEP_VIEW_THEN_SEEKS_WORK : STR_PEEP_VIEW_THEN_PLANS_DAY;
				if (const std::optional<PeepPlatformDuty> duty = PeepPlatformDutyOf(index, peep.next_event / PEEP_TICKS_PER_DAY); duty.has_value()) {
					return duty->on_duty ? STR_PEEP_VIEW_THEN_WORK : STR_PEEP_VIEW_THEN_PLANS_DAY;
				}
			return PeepBusyOn(peep, peep.next_event / PEEP_TICKS_PER_DAY) && !AttendsClass(peep) ? STR_PEEP_VIEW_THEN_WORK : STR_PEEP_VIEW_THEN_PLANS_DAY;
		case PeepPurpose::Retry: return STR_PEEP_VIEW_THEN_RETRIES_WORK;
		case PeepPurpose::Family: return STR_PEEP_VIEW_THEN_FAMILY;
		case PeepPurpose::Shop:
		case PeepPurpose::Goods: return STR_PEEP_VIEW_THEN_SHOP;
		case PeepPurpose::Clinic: return STR_PEEP_VIEW_THEN_CLINIC;
		case PeepPurpose::Meal: return STR_PEEP_VIEW_THEN_MEAL;
		case PeepPurpose::Bar: return PeepBarIsTapas(peep.next_event) ? STR_PEEP_VIEW_THEN_TAPAS : STR_PEEP_VIEW_THEN_BREAKFAST;
		case PeepPurpose::Stroll: return PeepHasDog(index) ? STR_PEEP_VIEW_THEN_DOG : STR_PEEP_VIEW_THEN_STROLL;
		case PeepPurpose::Van: return STR_PEEP_VIEW_THEN_VAN;
		default: return STR_PEEP_VIEW_THEN_OUT;
	}
}

std::optional<PeepDutyTime> PeepDutyNowOrNext(uint32_t index)
{
	const PeepSeat *seat = FindPeepSeat(index);
	if (seat == nullptr || seat->duty_end <= _scaled_tick_counter) return NextPeepDuty(index, _scaled_tick_counter);
	if (seat->duty_place == INVALID_TILE) return NextPeepDuty(index, seat->duty_end);
	return PeepDutyTime{seat->duty_start, seat->duty_end, seat->duty_place, seat->duty_vehicle};
}

/** The start of the next duty of roster worker @p index, when it leaves home for one at its next event. */
static std::optional<ScaledTickCounter> NextDutyStart(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	const bool for_duty = peep.purpose == PeepPurpose::Work || peep.purpose == PeepPurpose::Van;
	if (!for_duty || peep.work == INVALID_TILE || !IsPeepRosterWorker(peep)) return std::nullopt;
	const PeepSeat *seat = FindPeepSeat(index);
	if (seat == nullptr || seat->duty_end <= _scaled_tick_counter || seat->duty_place == INVALID_TILE) return std::nullopt;
	return seat->duty_start;
}

/** The start of the next duty of roster worker @p index at home, when its next event only looks up the way there. */
static std::optional<ScaledTickCounter> UnplannedDutyStart(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	if (peep.purpose != PeepPurpose::Work || peep.work == INVALID_TILE || !IsPeepRosterWorker(peep) || NextDutyStart(index).has_value()) return std::nullopt;
	const std::optional<PeepDutyTime> duty = PeepDutyNowOrNext(index);
	/* On a rest day its next event plans the day, with the duty further off. */
	const ScaledTickCounter looks_until = peep.next_event + ROSTER_PLAN_TICKS + DRIVER_PLAN_EXTRA_MOST_TICKS;
	if (!duty.has_value() || duty->start <= _scaled_tick_counter || duty->start > looks_until) return std::nullopt;
	return duty->start;
}

/** What follows when peep @p index leaves the place it is at: when it gets to the next one, else what it goes to do. */
static std::string ThenText(uint32_t index, const PeepTripPlan &plan)
{
	const Peep &peep = _peep_world.peeps[index];
	if (peep.state == PeepState::Home) {
		if (const std::optional<ScaledTickCounter> duty = NextDutyStart(index); duty.has_value()) return GetString(STR_PEEP_VIEW_DUTY_FROM, PeepClockText(*duty));
	}
	if (plan.there.has_value()) {
		StringID there = STR_PEEP_VIEW_THERE_OTHER;
		if (plan.goal == peep.work) there = STR_PEEP_VIEW_THERE_WORK;
		if (plan.goal == peep.home) there = STR_PEEP_VIEW_THERE_HOME;
		if (peep.state == PeepState::Home && AttendsClass(peep)) there = STR_PEEP_VIEW_THERE_CLASS;
		return GetString(there, PeepClockText(*plan.there));
	}
	StringID then = STR_PEEP_VIEW_THEN_HEADS_ON;
	if (peep.state == PeepState::Home) then = PlannedOutingString(index);
	if (peep.state == PeepState::AtWork) then = peep.target != INVALID_TILE && !peep.driver ? STR_PEEP_VIEW_THEN_LUNCH : STR_PEEP_VIEW_THEN_HOME;
	if (peep.purpose == PeepPurpose::Van) then = STR_PEEP_VIEW_THEN_VAN;
	return GetString(STR_PEEP_VIEW_THEN, then);
}

/** Whether a roster worker with @p plan stays home from its next duty. */
static bool StaysFromDuty(const PeepTripPlan &plan)
{
	return plan.duty == PeepDutyWay::NoRideIn || plan.duty == PeepDutyWay::NoRideHome;
}

/** When peep @p index stops what it does now, none for a driver kept on past its duty until another takes over. */
static std::optional<ScaledTickCounter> StopsAt(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	/* A driver at work wakes through its duty to look for its vehicle, so its next event is no end. */
	if (!peep.driver || peep.state != PeepState::AtWork) return peep.next_event;
	const PeepSeat *seat = FindPeepSeat(index);
	if (seat != nullptr && seat->duty_end > _scaled_tick_counter) return seat->duty_end;
	return _peep_world.driver_aboard.contains(index) ? std::nullopt : std::optional<ScaledTickCounter>{peep.next_event};
}

/** Whether @p time needs its day told. A clock alone already tells tonight from tomorrow unless the time comes round twice. */
static bool NeedsDayWord(ScaledTickCounter time)
{
	return time >= _scaled_tick_counter + PEEP_TICKS_PER_DAY;
}

/** @p doing with when peep @p index stops it and what follows. */
static PeepText UntilText(uint32_t index, const PeepTripPlan &plan, PeepText &&doing)
{
	const std::optional<ScaledTickCounter> stops = StopsAt(index);
	if (!stops.has_value()) {
		doing.value = GetString(STR_PEEP_VIEW_UNTIL_RELIEVED, doing.value, ThenText(index, plan));
		return std::move(doing);
	}
	doing.value = GetString(NeedsDayWord(*stops) ? STR_PEEP_VIEW_UNTIL_TOMORROW : STR_PEEP_VIEW_UNTIL, doing.value, PeepClockText(*stops), ThenText(index, plan));
	return std::move(doing);
}

/** That a driver waits for its company van, and by when the van plans to reach its place. */
static std::string VanWaitText(uint32_t index)
{
	const std::optional<PeepVanRide> ride = FindPeepVanRide(index);
	if (!ride.has_value() || ride->due <= _scaled_tick_counter) return GetString(STR_PEEP_LIST_WAITING_VAN);
	return GetString(STR_PEEP_VIEW_VAN_DUE, PeepClockText(ride->due));
}

/** Whether @p peep leaves home for class but has none to go to. */
static bool LacksClass(const Peep &peep, const PeepTripPlan &plan)
{
	if (!AttendsClass(peep) || plan.goal != INVALID_TILE) return false;
	return peep.purpose == PeepPurpose::School || (peep.purpose == PeepPurpose::Work && IsPeepSchoolDay(peep.next_event / PEEP_TICKS_PER_DAY));
}

static StringID SeaBoatWaitString(PeepSeaBoat boat)
{
	return boat == PeepSeaBoat::Workboat ? STR_PEEP_VIEW_WAITING_WORKBOAT : STR_PEEP_VIEW_WAITING_CREW_BOAT;
}

StringID PeepSeaBoatGoesWhere(const PeepSeaCrew &crew)
{
	if (crew.Homeward()) return STR_PEEP_WHERE_HOME;
	return crew.boat == PeepSeaBoat::Workboat ? STR_PEEP_WHERE_WORK : STR_PEEP_WHERE_PLATFORM;
}

std::string PeepSeaBoatText(const PeepSeaCrew &crew)
{
	if (!crew.Sails()) return GetString(SeaBoatWaitString(crew.boat));
	return GetString(crew.boat == PeepSeaBoat::Workboat ? STR_PEEP_LIST_ON_WORKBOAT : STR_PEEP_LIST_ON_CREW_BOAT, PeepSeaBoatGoesWhere(crew));
}

/** What @p crew does from the time it reaches the shore for its boat until that sets it ashore again. */
static std::string SeaHeading(const PeepSeaCrew &crew)
{
	if (crew.Sails()) return GetString(STR_PEEP_VIEW_GOING, PeepSeaBoatGoesWhere(crew));
	if (!crew.leaves.has_value()) return GetString(SeaBoatWaitString(crew.boat));
	if (crew.boat == PeepSeaBoat::CrewBoat) return GetString(STR_PEEP_VIEW_PLATFORM_DAYS, *crew.leaves / PEEP_TICKS_PER_DAY - PeepToday());
	const std::string then = GetString(STR_PEEP_VIEW_THEN, STR_PEEP_VIEW_THEN_HOME);
	return GetString(STR_PEEP_VIEW_UNTIL, GetString(STR_PEEP_VIEW_NOW_AT_WORK), PeepClockText(*crew.leaves), then);
}

PeepText PeepTripHeading(uint32_t index, const PeepTripPlan &plan)
{
	const Peep &peep = _peep_world.peeps[index];
	if (const std::optional<PeepSeaCrew> crew = PeepSeaCrewOf(index); crew.has_value() && crew->stage != PeepSeaStage::Ashore) return {SeaHeading(*crew), {}};
	switch (peep.state) {
		case PeepState::Home: {
			if (plan.underway) return {GetString(STR_PEEP_LIST_DRIVES_VAN), {}};
			if (LacksClass(peep, plan)) return {GetString(peep.Age() == PeepAge::Student ? STR_PEEP_VIEW_NO_UNIVERSITY : STR_PEEP_VIEW_NO_SCHOOL), {}};
			if (StaysFromDuty(plan)) return {GetString(STR_PEEP_VIEW_MISSES_WORK, PeepClockText(FindPeepSeat(index)->duty_start)), {}};
			if (const std::optional<ScaledTickCounter> duty = UnplannedDutyStart(index); duty.has_value()) {
				return {GetString(NeedsDayWord(*duty) ? STR_PEEP_VIEW_HOME_DUTY_TOMORROW : STR_PEEP_VIEW_HOME_DUTY, PeepClockText(*duty)), {}};
			}
			return UntilText(index, plan, {GetString(STR_PEEP_VIEW_NOW_HOME), {}});
		}
		case PeepState::AtWork:
			if (WaitsForPeepVan(peep)) return {VanWaitText(index), {}};
			return UntilText(index, plan, {GetString(plan.underway && peep.driver ? STR_PEEP_VIEW_NOW_DRIVING : STR_PEEP_VIEW_NOW_AT_WORK), {}});
		case PeepState::Visiting: {
			PeepText place = PeepPlaceName(peep.place, PeepHomeTown(peep));
			place.value = GetString(PeepVisitString(index), place.value);
			return UntilText(index, plan, std::move(place));
		}
		case PeepState::Stranded: {
			PeepText place = PeepPlaceName(peep.place, PeepHomeTown(peep));
			const std::string looks = PeepClockText(peep.next_event);
			place.value = peep.stranded_days > 0 ? GetString(STR_PEEP_VIEW_STRANDED_DAYS_LOOKS, place.value, peep.stranded_days, looks) : GetString(STR_PEEP_VIEW_STRANDED_LOOKS, place.value, looks);
			return place;
		}
		case PeepState::Away: {
			const auto stay = _peep_world.stays.find(index);
			if (stay == _peep_world.stays.end() || !Town::IsValidID(stay->second.town)) return {GetString(STR_PEEP_VIEW_NOW_HOME), {}};
			return {GetString(STR_PEEP_VIEW_NOW_AWAY, stay->second.town), {PeepTownLink(stay->second.town)}};
		}
		default: {
			const StringID where = PeepGoingWhere(index);
			if (!plan.there.has_value()) return {GetString(STR_PEEP_VIEW_GOING, where), {}};
			return {GetString(STR_PEEP_VIEW_GOING_THERE, where, PeepClockText(*plan.there)), {}};
		}
	}
}

static std::string WalkStepText(const Peep &peep, const PeepStep &step)
{
	if (step.car) return GetString(STR_PEEP_VIEW_STEP_WALK_CAR);
	if (step.to == peep.home) return GetString(STR_PEEP_VIEW_STEP_WALK_HOME);
	if (step.to == peep.work) return GetString(STR_PEEP_VIEW_STEP_WALK_WORK);
	const TownID home = PeepHomeTown(peep);
	const Station *stop = step.to_stop ? Station::GetIfValid(step.stop) : nullptr;
	return GetString(STR_PEEP_VIEW_STEP_WALK, stop != nullptr ? PeepStopName(stop, home) : PeepPlaceName(step.to, home).value);
}

/** The words for a ride in a company van to @p to. */
static std::string VanStepText(const Peep &peep, TileIndex to)
{
	if (to == peep.home) return GetString(STR_PEEP_VIEW_STEP_VAN_HOME);
	return GetString(STR_PEEP_VIEW_STEP_VAN, PeepPlaceName(to, PeepHomeTown(peep)).value);
}

/** The words for a ride to @p to in @p boat of an offshore site's crew. */
static std::string SeaStepText(const Peep &peep, PeepSeaBoat boat, TileIndex to)
{
	if (boat == PeepSeaBoat::CrewBoat) return GetString(STR_PEEP_VIEW_STEP_CREW_BOAT, PeepPlaceName(to, PeepHomeTown(peep)).value);
	const bool ashore = IsTileType(to, TileType::Industry) && PeepFishFarmBaseTile(Industry::GetByTile(to)) == to;
	return GetString(ashore ? STR_PEEP_VIEW_STEP_WORKBOAT_BACK : STR_PEEP_VIEW_STEP_WORKBOAT_OUT);
}

/** The words for a ride to @p to that the peep's employer drives. */
static std::string EmployerStepText(const Peep &peep, TileIndex to)
{
	if (to == peep.home) return GetString(STR_PEEP_VIEW_STEP_DRIVEN_HOME);
	return GetString(STR_PEEP_VIEW_STEP_DRIVEN, PeepPlaceName(to, PeepHomeTown(peep)).value);
}

/** The words for a ride off any stop: in a car, in a company van, or aboard the vehicle they work on. */
static std::string CarriedStepText(const Peep &peep, const PeepStep &step)
{
	if (step.sea != PeepSeaBoat::None) return SeaStepText(peep, step.sea, step.to);
	if (step.car && peep.state != PeepState::Driven) return GetString(STR_PEEP_VIEW_STEP_DRIVE);
	switch (peep.state) {
		case PeepState::Driven:
			return step.car ? GetString(STR_PEEP_VIEW_STEP_LIFT) : EmployerStepText(peep, step.to);
		case PeepState::InVan: return VanStepText(peep, step.to);
		case PeepState::Home: return step.vehicle != VehicleID::Invalid() ? PeepVanStatusText(step.vehicle) : EmployerStepText(peep, step.to);
		default:
			if (WaitsForPeepVan(peep)) return VanStepText(peep, step.to);
			return GetString(peep.driver ? STR_PEEP_VIEW_STEP_DRIVES : STR_PEEP_LIST_PLACE_VEHICLE, step.vehicle);
	}
}

PeepStepText DescribePeepStep(uint32_t index, const PeepTripPlan &plan, size_t at)
{
	const Peep &peep = _peep_world.peeps[index];
	const PeepStep &step = plan.steps[at];
	const bool now = plan.underway && at == 0;
	PeepStepText row;
	row.when = now ? GetString(STR_PEEP_VIEW_STEP_NOW) : step.start.has_value() ? PeepClockText(*step.start) : GetString(STR_PEEP_VIEW_STEP_THEN);
	if (const Line *line = Line::GetIfValid(step.line); line != nullptr) row.badge = LineBadgeOf(*line);

	if (const Station *called = step.ride ? Station::GetIfValid(step.stop) : nullptr; called != nullptr) {
		row.when = GetString(step.calls ? STR_PEEP_VIEW_STEP_AT_STOP : STR_PEEP_VIEW_STEP_NEXT_STOP);
		row.text = PeepStopName(called, PeepHomeTown(peep));
		return row;
	}

	if (!step.ride || step.stops.empty()) {
		row.text = step.ride ? CarriedStepText(peep, step) : WalkStepText(peep, step);
		/* A vehicle of a line is named after it, which the badge says already. */
		if (row.badge.has_value() && row.text.starts_with(row.badge->text + " #")) row.text.erase(0, row.badge->text.size() + 1);
		const bool at_kerb = now && step.car && peep.state == PeepState::InCar && step.vehicle == VehicleID::Invalid();
		const bool at_shore = now && step.sea != PeepSeaBoat::None && step.vehicle == VehicleID::Invalid();
		if (step.ride && (at_kerb || at_shore || WaitsForPeepVan(peep))) row.note = GetString(STR_PEEP_VIEW_STEP_WAITING);
		if (!step.end.has_value()) return row;
		if (now) row.note = GetString(STR_PEEP_VIEW_STEP_MINUTES_LEFT, MinutesUntil(*step.end));
		if (!now && step.start.has_value()) row.note = GetString(STR_PEEP_VIEW_STEP_MINUTES, MinutesOf(*step.end - *step.start));
		return row;
	}

	const Station *board_stop = Station::GetIfValid(step.stops.front());
	const Station *alight_stop = Station::GetIfValid(step.stops.back());
	if (board_stop == nullptr || alight_stop == nullptr) return row;
	const std::string board = PeepStopName(board_stop, PeepHomeTown(peep));
	const std::string alight = PeepStopName(alight_stop, PeepHomeTown(peep));
	const Vehicle *v = Vehicle::GetIfValid(step.vehicle);
	const bool names_vehicle = !row.badge.has_value() && v != nullptr;
	row.text = names_vehicle ? GetString(STR_PEEP_VIEW_STEP_VEHICLE, v->index, board, alight) : GetString(STR_PEEP_VIEW_STEP_RIDE, board, alight);
	if (now && v == nullptr) {
		const bool leaves = step.start.has_value() && *step.start > _scaled_tick_counter;
		row.note = leaves ? GetString(STR_PEEP_VIEW_STEP_LEAVES, PeepClockText(*step.start)) : GetString(STR_PEEP_VIEW_STEP_WAITING);
		return row;
	}
	if (v != nullptr && v->vehstatus.Any({VehState::Stopped, VehState::Crashed})) {
		row.note = GetString(v->vehstatus.Test(VehState::Crashed) ? STR_PEEP_VIEW_STEP_CRASHED : STR_PEEP_VIEW_STEP_STOPPED);
		return row;
	}
	const size_t left = step.stops.size() - 1 - step.passed;
	row.note = GetString(now ? STR_PEEP_VIEW_STEP_STOPS_LEFT : STR_PEEP_VIEW_STEP_STOPS, left);
	return row;
}

StringID PeepNoStepsString(uint32_t index, const PeepTripPlan &plan)
{
	const Peep &peep = _peep_world.peeps[index];
	if (plan.underway) return STR_PEEP_VIEW_STEP_NONE;
	if (StaysFromDuty(plan)) return plan.duty == PeepDutyWay::NoRideHome ? STR_PROBLEMS_MISS_NO_RIDE_AFTER_END : STR_PROBLEMS_MISS_NO_RIDE_BY_START;
	if (plan.goal != INVALID_TILE) return STR_PEEP_VIEW_STEP_NO_WAY;
	const bool goes_out = peep.purpose != PeepPurpose::Work && peep.purpose != PeepPurpose::Retry && peep.purpose != PeepPurpose::School && peep.purpose != PeepPurpose::Van;
	return peep.state == PeepState::Home && goes_out ? STR_PEEP_VIEW_STEP_PICKS : STR_PEEP_VIEW_STEP_NONE;
}

StringID PeepMoodWord(uint8_t happiness)
{
	if (happiness < 64) return STR_PEEP_VIEW_MOOD_MISERABLE;
	if (happiness < PEEP_UNHAPPY_BELOW) return STR_PEEP_VIEW_MOOD_UNHAPPY;
	if (happiness < 160) return STR_PEEP_VIEW_MOOD_CONTENT;
	if (happiness < 208) return STR_PEEP_VIEW_MOOD_HAPPY;
	return STR_PEEP_VIEW_MOOD_DELIGHTED;
}
