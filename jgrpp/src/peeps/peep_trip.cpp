/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_trip.cpp A peep's day: when it sets off, how it finds a ride or a job, where it goes, and what happens when the ride falls through. Dispatches the events and takes peeps off the cargo that carried them. */

#include "../stdafx.h"
#include "peep_internal.h"
#include "peep_van.h"
#include "peep_walk.h"
#include "peep_walkpair.h"
#include "peep_walker.h"
#include "../debug.h"
#include "../cargotype.h"
#include "../company_base.h"
#include "../house.h"
#include "../object_map.h"
#include "../industry.h"
#include "../linkgraph/linkgraph.h"
#include "../road_light.h"
#include "../station_base.h"
#include "../station_func.h"
#include "../station_kdtree.h"
#include "../tile_map.h"
#include "../town.h"
#include "../town_map.h"
#include "../vehicle_base.h"
#include "../window_func.h"

#include <algorithm>
#include <optional>
#include <set>

#include "../safeguards.h"

static const PeepLossScope *_peep_loss_scope = nullptr;
/** Workplaces beyond walking range a job seeker weighs at a time, taking the nearest with an opening. */
static constexpr uint NETWORK_JOB_PICKS = 8;
/** A peep who cannot get to work this many days running quits, and looks for a job it can reach. */
static constexpr uint8_t QUIT_AFTER_SKIPPED_DAYS = 5;
/** How late a roster worker comes in before the shift counts towards quitting as one it stayed home from does. */
static constexpr uint64_t VERY_LATE_TICKS = PEEP_TICKS_PER_HOUR;
static constexpr uint SHIFT_TICKS = 8 * 60 * PEEP_TICKS_PER_MINUTE;
/** A day shift adds a break of 45 to 75 minutes to its 8 hours, so the 7:00 to 8:15 rush heads home from 15:45 to 17:30. */
static constexpr uint DAY_BREAK_TICKS = 45 * PEEP_TICKS_PER_MINUTE;
static constexpr uint DAY_BREAK_JITTER_TICKS = 30 * PEEP_TICKS_PER_MINUTE;
/* Day workers leave from 6:00 to 9:00, most of them in the rush from 7:00 to 8:15 and a few before or after it (DESIGN.md Step 3, more walks). */
static constexpr uint DEPART_EARLIEST_MINUTE = 6 * 60;
static constexpr uint DEPART_WINDOW_MINUTES = 3 * 60;
static constexpr uint DEPART_RUSH_MINUTE = 7 * 60;
static constexpr uint DEPART_RUSH_MINUTES = 75;
static constexpr uint DEPART_RUSH_PERCENT = 75;
static constexpr uint DEPART_EARLY_PERCENT = 15;
/** A day worker who found no route in the morning looks again each peep hour up to this minute (DESIGN.md Same-day riders). */
static constexpr uint RETRY_LATEST_MINUTE = 13 * 60;
static constexpr uint NIGHT_DEPART_EARLIEST_MINUTE = 21 * 60;
static constexpr uint NIGHT_DEPART_WINDOW_MINUTES = 2 * 60;
static constexpr uint SHIFT_JITTER_TICKS = 60 * PEEP_TICKS_PER_MINUTE;
/** Caps a walk home after stranding, which can cross the map, to stay inside the schedule. */
static constexpr uint MAX_WALK_TICKS = PEEP_TICKS_PER_DAY;
/** Each station is checked for peeps left waiting without a route once every this many ticks. */
static constexpr uint STRAY_SWEEP_TICKS = 256;
/** Each vehicle is checked for peeps it never lets off once every this many ticks. */
static constexpr uint VEHICLE_SWEEP_TICKS = 2048;
/** A trip this long, three times the longest ride one way, means a vehicle never lets its peeps off, so they get off wherever it is. */
static constexpr uint MAX_TRIP_TICKS = 3 * PEEP_TOUR_MAX_RIDE_TICKS;
static_assert(SHIFT_TICKS + SHIFT_JITTER_TICKS < PEEP_WHEEL_SIZE && SHIFT_TICKS + DAY_BREAK_TICKS + DAY_BREAK_JITTER_TICKS < PEEP_WHEEL_SIZE && MAX_WALK_TICKS < PEEP_WHEEL_SIZE);
/** A night worker's employer sends a car this long after a ride falls through. */
static constexpr uint EMPLOYER_PICKUP_TICKS = 60 * PEEP_TICKS_PER_MINUTE;
/** An 80 km/h road vehicle's pace, faster than a town bus and never a good line. */
static constexpr uint EMPLOYER_CAR_TICKS_PER_TILE = DriveTicks(VehicleType::Road, 26u);
static_assert(EMPLOYER_PICKUP_TICKS + MAX_WALK_TICKS < PEEP_WHEEL_SIZE);

static constexpr uint OUTING_DAY_EARLIEST_MINUTE = 7 * 60;
static constexpr uint OUTING_DAY_WINDOW_MINUTES = 17 * 60;
static constexpr uint OUTING_NIGHT_EARLIEST_MINUTE = 0;
static constexpr uint OUTING_NIGHT_WINDOW_MINUTES = 7 * 60;
/** A peep without a job plans its day before its outing window opens, so outings spread over the whole window. */
static constexpr uint PLAN_DAY_EARLIEST_MINUTE = 5 * 60;
static constexpr uint PLAN_NIGHT_EARLIEST_MINUTE = 21 * 60;
static constexpr uint PLAN_WINDOW_MINUTES = 2 * 60;
static_assert(PLAN_DAY_EARLIEST_MINUTE + PLAN_WINDOW_MINUTES <= OUTING_DAY_EARLIEST_MINUTE && PLAN_NIGHT_EARLIEST_MINUTE + PLAN_WINDOW_MINUTES <= 24 * 60);
static constexpr uint OUTING_EVENING_EARLIEST_MINUTE = 18 * 60;
static constexpr uint OUTING_EVENING_WINDOW_MINUTES = 150;
/** A night worker goes out in the afternoon instead, and is home by evening to rest before the shift. */
static constexpr uint OUTING_AFTERNOON_EARLIEST_MINUTE = 13 * 60;
static constexpr uint OUTING_AFTERNOON_WINDOW_MINUTES = 150;
static constexpr uint NIGHT_SHIFT_HOME_BY_MINUTE = 20 * 60;
static_assert(NIGHT_SHIFT_HOME_BY_MINUTE <= NIGHT_DEPART_EARLIEST_MINUTE);
/** A rest day is planned from this long after the roster day opens, over a window as long again. */
static constexpr uint ROSTER_REST_PLAN_TICKS = 60 * PEEP_TICKS_PER_MINUTE;
static constexpr uint ROSTER_REST_WINDOW_TICKS = 2 * 60 * PEEP_TICKS_PER_MINUTE;
/** A roster worker out is home this long before its next duty starts. */
static constexpr uint ROSTER_HOME_BEFORE_TICKS = 3 * PEEP_TICKS_PER_HOUR;
/** A roster worker home from work before this minute goes out in the afternoon, as after a night shift. */
static constexpr uint ROSTER_AFTERNOON_HOME_MINUTE = 13 * 60;
static_assert(ROSTER_PLAN_TICKS + DRIVER_PLAN_EXTRA_MOST_TICKS + RELIEF_LEAD_MAX_TICKS + PEEP_TICKS_PER_DAY < PEEP_WHEEL_SIZE);
static constexpr uint VISIT_TICKS = 60 * PEEP_TICKS_PER_MINUTE;
static constexpr uint VISIT_JITTER_TICKS = 120 * PEEP_TICKS_PER_MINUTE;
static_assert(VISIT_TICKS + VISIT_JITTER_TICKS < PEEP_WHEEL_SIZE);
/** Shortest visit, for a peep who walks out so late that it has to turn back for midnight at once. */
static constexpr uint MIN_VISIT_TICKS = 5 * PEEP_TICKS_PER_MINUTE;
/** A late walker heads home at its own time within this long before midnight, or all of them would wake on one tick. */
static constexpr uint HOME_MARGIN_TICKS = 60 * PEEP_TICKS_PER_MINUTE;
static_assert(PEEP_OUTING_MAX_RIDE_TICKS <= PEEP_TICKS_PER_DAY - OUTING_DAY_EARLIEST_MINUTE * PEEP_TICKS_PER_MINUTE - VISIT_TICKS - VISIT_JITTER_TICKS);
static constexpr uint TOUR_DEPART_EARLIEST_MINUTE = 7 * 60;
static constexpr uint TOUR_DEPART_WINDOW_MINUTES = 3 * 60;
static constexpr uint TOUR_VISIT_TICKS = 3 * 60 * PEEP_TICKS_PER_MINUTE;
static constexpr uint TOUR_VISIT_JITTER_TICKS = 3 * 60 * PEEP_TICKS_PER_MINUTE;
static_assert(TOUR_VISIT_TICKS + TOUR_VISIT_JITTER_TICKS < PEEP_WHEEL_SIZE);
static_assert(PEEP_TOUR_DAY_MAX_RIDE_TICKS <= PEEP_TICKS_PER_DAY - TOUR_DEPART_EARLIEST_MINUTE * PEEP_TICKS_PER_MINUTE - TOUR_VISIT_TICKS - TOUR_VISIT_JITTER_TICKS);
/** A guest stays from 1 night up to this many. */
static constexpr uint8_t TOUR_MAX_NIGHTS = 3;
/** A summer holiday stays 2 to 4 nights (DESIGN.md Weekends and summer holidays). */
static constexpr uint8_t HOLIDAY_MIN_NIGHTS = 2;
static constexpr uint8_t HOLIDAY_MAX_NIGHTS = 4;
/** A driver whose holiday falls today wakes this early to book it, an hour before the tour departures. */
static constexpr uint HOLIDAY_WAKE_MINUTE = TOUR_DEPART_EARLIEST_MINUTE - 60;
/** July and August, 0-based, hold the summer holidays. */
static constexpr CalTime::Month SUMMER_FIRST_MONTH = 6;
static constexpr CalTime::Month SUMMER_LAST_MONTH = 7;
/** Peep days searched each way for a summer's edge, past the 14 peep days its 62 days span at the longest day length. */
static constexpr uint64_t SUMMER_SEARCH_DAYS = 64;
static constexpr uint CHECKOUT_EARLIEST_MINUTE = 8 * 60;
static constexpr uint CHECKOUT_WINDOW_MINUTES = 3 * 60;
/** A guest sleeps at least this long, so one sent back to its bed during the day stays in until the next morning. */
static constexpr uint GUEST_MIN_SLEEP_TICKS = 4 * 60 * PEEP_TICKS_PER_MINUTE;
static_assert(PEEP_TICKS_PER_DAY + (CHECKOUT_EARLIEST_MINUTE + CHECKOUT_WINDOW_MINUTES) * PEEP_TICKS_PER_MINUTE < PEEP_WHEEL_SIZE);
/** A guest who checks in during the day, before this, goes out at once. */
static constexpr uint GUEST_OUTING_LATEST_MINUTE = 18 * 60;
/** Chance in percent that a trip with a stay in the peep's family town sleeps at the family's instead of taking a bed. */
static constexpr uint FAMILY_HOST_PERCENT = 80;
/* Happiness has no effect yet. Failures cost it and every finished walk wins a little back. */
static constexpr uint8_t HAPPINESS_SKIPPED_TRIP = 4;
static constexpr uint8_t HAPPINESS_FAILED_TRIP = 8;
static constexpr uint8_t HAPPINESS_STRANDED_DAY = 16;
static constexpr uint8_t HAPPINESS_CRASH = 32;
static constexpr uint8_t HAPPINESS_MISSED_WISH = 1;

/** A station seems a tile farther to peeps for each this many points its owner's rating with their town sits below the start. */
static constexpr int GRUDGE_POINTS_PER_TILE = 50;
/** A station seems a tile closer for each this many points above the start, up to a cap, kept small since a leading company could snowball. */
static constexpr int LIKING_POINTS_PER_TILE = 100;
static constexpr int LIKING_MAX_TILES = 5;

/** A peep with a house job checks for an open industry job in reach about once in this many workdays. */
static constexpr uint INDUSTRY_SWITCH_DAYS = 10;
/** A peep hired at home by a new link while a late commuter still sets off leaves within this many minutes. */
static constexpr uint SAME_DAY_START_MINUTES = 30;

/** A peep without a job shops in this window, and a worker in its evening or afternoon window after work. */
static constexpr uint SHOP_EARLIEST_MINUTE = 8 * 60;
static constexpr uint SHOP_WINDOW_MINUTES = 11 * 60;
static constexpr uint SHOP_VISIT_TICKS = 15 * PEEP_TICKS_PER_MINUTE;
static constexpr uint SHOP_VISIT_JITTER_TICKS = 30 * PEEP_TICKS_PER_MINUTE;
/*
 * A peep strolls about 1 day in 4 without a dog, and a dog owner walks it every day (DESIGN.md Step 3, more walks). In MiD 2023 a quarter of the
 * 2.9 trips a German makes a day go on foot, most of them for leisure, and a round walk counts as one trip. Commutes, shopping and outings on foot
 * take part of that.
 */
static constexpr uint STROLL_PERCENT = 25;
/** A day worker strolls after work, a night worker in the afternoon before resting, anyone else in the late afternoon and evening. */
static constexpr uint STROLL_EVENING_EARLIEST_MINUTE = 17 * 60 + 30;
static constexpr uint STROLL_EVENING_WINDOW_MINUTES = 210;
static constexpr uint STROLL_AFTERNOON_EARLIEST_MINUTE = 14 * 60;
static constexpr uint STROLL_AFTERNOON_WINDOW_MINUTES = 3 * 60;
static constexpr uint STROLL_DAY_EARLIEST_MINUTE = 15 * 60;
static constexpr uint STROLL_DAY_WINDOW_MINUTES = 5 * 60;
/** A dog owner without a job walks the dog in the morning too. */
static constexpr uint DOG_MORNING_EARLIEST_MINUTE = 7 * 60;
static constexpr uint DOG_MORNING_WINDOW_MINUTES = 150;
static_assert(DOG_MORNING_EARLIEST_MINUTE + DOG_MORNING_WINDOW_MINUTES <= STROLL_DAY_EARLIEST_MINUTE);
static_assert(STROLL_AFTERNOON_EARLIEST_MINUTE + STROLL_AFTERNOON_WINDOW_MINUTES <= NIGHT_SHIFT_HOME_BY_MINUTE);
/** On its festival evenings a town's afternoon and evening strolls set off in this window from #FESTIVAL_EVENING_MINUTE, and head for its centre. */
static constexpr uint FESTIVAL_STROLL_WINDOW_MINUTES = 150;
/** A guest whose stay town holds its festival wakes for the evening in this window from #FESTIVAL_EVENING_MINUTE. */
static constexpr uint FESTIVAL_GUEST_WINDOW_MINUTES = 120;
/** The crowd leaves the centre up to this long before #FESTIVAL_EVENING_END_MINUTE, so it thins rather than empties at once. */
static constexpr uint FESTIVAL_LEAVE_JITTER_TICKS = 40 * PEEP_TICKS_PER_MINUTE;
/** A day-tripper stays for a festival evening only when its way home leaves it this long in the crowd. */
static constexpr uint FESTIVAL_DAY_TRIP_MIN_CROWD_TICKS = 60 * PEEP_TICKS_PER_MINUTE;
/* A day-tripper leaving the crowd early by the jitter must find too little evening left to join it again. */
static_assert(FESTIVAL_LEAVE_JITTER_TICKS < FESTIVAL_DAY_TRIP_MIN_CROWD_TICKS);
static constexpr uint PARK_STAY_TICKS = 10 * PEEP_TICKS_PER_MINUTE;
static constexpr uint PARK_STAY_JITTER_TICKS = 20 * PEEP_TICKS_PER_MINUTE;
/** Round the block, a stroll turns back at the building it walked to. */
static constexpr uint BLOCK_TURN_TICKS = 5 * PEEP_TICKS_PER_MINUTE;
/** How many parks nearest home a stroll looks up a walk to. */
static constexpr uint PARK_PICKS = 4;
static constexpr uint8_t HAPPINESS_PARK = 2;
/** A kid leaves for school between 7:30 and 7:55, and school ends between 15:00 and 15:20 (DESIGN.md Peep ages). */
static constexpr uint SCHOOL_DEPART_EARLIEST_MINUTE = 7 * 60 + 30;
static constexpr uint SCHOOL_DEPART_WINDOW_MINUTES = 25;
static constexpr uint SCHOOL_ENDS_MINUTE = 15 * 60;
static constexpr uint SCHOOL_ENDS_WINDOW_MINUTES = 20;
/** A kid of a town with no school plans its ride to the nearest other town's school from midnight, so a ride of half the outing limit still arrives by 8:00. */
static constexpr uint SCHOOL_RIDE_PLAN_MINUTE = 0;
static constexpr uint SCHOOL_RIDE_PLAN_WINDOW_MINUTES = 20;
static constexpr uint SCHOOL_STARTS_MINUTE = 8 * 60;
/** Time a school ride allows beyond the ride itself, for the walks to and from the stops and the wait. */
static constexpr uint SCHOOL_RIDE_SLACK_TICKS = 20 * PEEP_TICKS_PER_MINUTE;
static constexpr uint SCHOOL_RIDE_JITTER_TICKS = 10 * PEEP_TICKS_PER_MINUTE;
static_assert((SCHOOL_STARTS_MINUTE - SCHOOL_RIDE_PLAN_MINUTE - SCHOOL_RIDE_PLAN_WINDOW_MINUTES) * PEEP_TICKS_PER_MINUTE >= PEEP_OUTING_MAX_RIDE_TICKS / 2 + SCHOOL_RIDE_SLACK_TICKS + SCHOOL_RIDE_JITTER_TICKS);
/** Missed school days in a row that each cost happiness, so a kid with no way to school stops growing unhappier. */
static constexpr uint SCHOOL_MISSES_FELT = 3;
/** A kid runs the household's errand of the day after school. */
static constexpr uint SCHOOL_ERRAND_EARLIEST_MINUTE = 15 * 60 + 30;
static constexpr uint SCHOOL_ERRAND_WINDOW_MINUTES = 150;
/** A student leaves for a university between 8:00 and 9:30 and heads home between 14:00 and 18:00 (DESIGN.md Universities and students). */
static constexpr uint STUDY_DEPART_EARLIEST_MINUTE = 8 * 60;
static constexpr uint STUDY_DEPART_WINDOW_MINUTES = 90;
static constexpr uint STUDY_ENDS_MINUTE = 14 * 60;
static constexpr uint STUDY_ENDS_WINDOW_MINUTES = 240;
/** A parent walks a young kid to school when it leaves for work within this long after the kid. */
static constexpr uint ESCORT_AHEAD_TICKS = 60 * PEEP_TICKS_PER_MINUTE;
/** A lunch eaten out takes 15 to 35 minutes at the table, between the walks there and back. */
static constexpr uint LUNCH_VISIT_TICKS = 15 * PEEP_TICKS_PER_MINUTE;
static constexpr uint LUNCH_VISIT_JITTER_TICKS = 20 * PEEP_TICKS_PER_MINUTE;
/** A retiree leaves for breakfast at the bar from 8:30 to 10:15 and stays 30 to 60 minutes (DESIGN.md Bar culture). */
static constexpr uint BREAKFAST_EARLIEST_MINUTE = 8 * 60 + 30;
static constexpr uint BREAKFAST_WINDOW_MINUTES = 105;
static constexpr uint BREAKFAST_STAY_TICKS = 30 * PEEP_TICKS_PER_MINUTE;
static constexpr uint BREAKFAST_STAY_JITTER_TICKS = 30 * PEEP_TICKS_PER_MINUTE;
/** Tapas from 13:00 to 14:30 or from 19:30 to 21:30, for 30 to 90 minutes. */
static constexpr uint TAPAS_LUNCH_EARLIEST_MINUTE = PEEP_TAPAS_FROM_MINUTE;
static constexpr uint TAPAS_LUNCH_WINDOW_MINUTES = 90;
static constexpr uint TAPAS_EVENING_EARLIEST_MINUTE = 19 * 60 + 30;
static constexpr uint TAPAS_EVENING_WINDOW_MINUTES = 120;
static constexpr uint TAPAS_STAY_TICKS = 30 * PEEP_TICKS_PER_MINUTE;
static constexpr uint TAPAS_STAY_JITTER_TICKS = 60 * PEEP_TICKS_PER_MINUTE;
/* Breakfast, its stay and two walks of the walk range end before tapas time, so the time of day tells the two apart. */
static_assert((BREAKFAST_EARLIEST_MINUTE + BREAKFAST_WINDOW_MINUTES) * PEEP_TICKS_PER_MINUTE + BREAKFAST_STAY_TICKS + BREAKFAST_STAY_JITTER_TICKS +
		4 * PEEP_WALK_TILES * PEEP_WALK_TICKS_PER_TILE < PEEP_TAPAS_FROM_MINUTE * PEEP_TICKS_PER_MINUTE);
/* A light remembers presses as far ahead as the longest walk, a shopper's, reaches it. */
static_assert(ROAD_LIGHT_PRESS_BUCKETS * ROAD_LIGHT_PRESS_BUCKET_TICKS > SHOP_WALK_TILES * PEEP_WALK_TICKS_PER_TILE);
/** Groceries beyond a shopper's walk it checks for planned rides there and back, nearest first. */
static constexpr uint SHOP_RIDE_PICKS = 4;
/** Clinics a patient checks for a planned ride, more than a shopper's groceries, since a clinic visit goes as far as it must. */
static constexpr uint CLINIC_RIDE_PICKS = 8;
/** A shopper who finds no food at all loses as much happiness as a skipped commute, and one short of a food a little. */
static constexpr uint8_t HAPPINESS_NO_FOOD = 4;
static constexpr uint8_t HAPPINESS_SHORT_FOOD = 1;

PeepLossScope::PeepLossScope(PeepLoss loss, TileIndex tile, Owner owner, StationID station) : previous(_peep_loss_scope), loss(loss), tile(tile), owner(owner), station(station)
{
	_peep_loss_scope = this;
}

PeepLossScope::~PeepLossScope()
{
	_peep_loss_scope = this->previous;
}

uint PeepClockMinute()
{
	return static_cast<uint>(_scaled_tick_counter % PEEP_TICKS_PER_DAY) / PEEP_TICKS_PER_MINUTE;
}

StateTicksDelta PeepClockStateTicksDelta()
{
	return StateTicksDelta{_state_ticks.base() - static_cast<int64_t>(_scaled_tick_counter)};
}

uint PeepClockWeekday()
{
	return PeepWeekday(PeepToday());
}

/** The calendar date at the midnight that starts peep day @p day. */
CalTime::Date PeepDayCalendarDate(uint64_t day)
{
	const StateTicks midnight = StateTicks{static_cast<int64_t>(day * PEEP_TICKS_PER_DAY)} + PeepClockStateTicksDelta();
	return StateTicksToCalendarDate(midnight);
}

static CalTime::YearMonthDay PeepDayDate(uint64_t day)
{
	return CalTime::ConvertDateToYMD(PeepDayCalendarDate(day));
}

/** Whether peep day @p day falls in the summer holidays, July and August by the calendar date at its start. */
bool IsPeepSummer(uint64_t day)
{
	const CalTime::Month month = PeepDayDate(day).month;
	return month >= SUMMER_FIRST_MONTH && month <= SUMMER_LAST_MONTH;
}

/** Whether @p peep's job keeps to the office week, off at the weekend: a day job at an office, a school, a town hall or a post office, the same for every worker there. */
bool KeepsOfficeWeek(const Peep &peep)
{
	if (peep.night_shift) return false;
	if (IsTileType(peep.work, TileType::Object)) return IsObjectType(peep.work, OBJECT_HQ);
	if (IsTileType(peep.work, TileType::Industry)) {
		return PeepStoreKindsOf(GetIndustryType(peep.work)).Any(PEEP_OFFICE_WEEK_KINDS);
	}
	return IsTileType(peep.work, TileType::House) && IsPeepOfficeHouse(HouseSpec::Get(GetHouseType(peep.work)));
}

/** Whether @p peep works at a school, which shuts for the summer with its pupils. A university's staff work through it. */
bool WorksAtSchool(const Peep &peep)
{
	return IsTileType(peep.work, TileType::Industry) && PeepStoreKindsOf(GetIndustryType(peep.work)).Test(PeepStoreKind::School);
}

/**
 * The first and the last peep day of the summer holidays that @p day, a day in them, falls in. None for a summer longer than #SUMMER_SEARCH_DAYS
 * either way, as under a slow or frozen wallclock calendar, where a window cut short would give some peeps a holiday every day.
 */
static std::optional<std::pair<uint64_t, uint64_t>> SummerAround(uint64_t day)
{
	uint64_t first = day;
	while (first > 0 && day - first < SUMMER_SEARCH_DAYS && IsPeepSummer(first - 1)) first--;
	if (first > 0 && day - first == SUMMER_SEARCH_DAYS && IsPeepSummer(first - 1)) return std::nullopt;
	uint64_t last = day;
	while (last - day < SUMMER_SEARCH_DAYS && IsPeepSummer(last + 1)) last++;
	if (last - day == SUMMER_SEARCH_DAYS && IsPeepSummer(last + 1)) return std::nullopt;
	return std::pair{first, last};
}

/** Whether peep day @p day is the one drawn for worker @p index's summer holiday: 1 worker in 2 each summer, on a day of it drawn by the peep and the year. */
static bool HolidayDrawnOn(uint32_t index, uint64_t day)
{
	if (_peep_world.peeps[index].work == INVALID_TILE || !IsPeepSummer(day)) return false;
	const uint64_t hash = PeepHash(index, PeepDayDate(day).year.base());
	if (hash % 100 >= HOLIDAY_PERCENT) return false;
	const std::optional<std::pair<uint64_t, uint64_t>> summer = SummerAround(day);
	if (!summer.has_value()) return false;
	const auto [first, last] = *summer;
	return first + (hash >> 8) % (last - first + 1) == day;
}

/** Whether the worker @p index takes its summer holiday on peep day @p day. A driver takes it only once it booked it at a wake at home. */
static bool HolidayOn(uint32_t index, uint64_t day)
{
	if (!HolidayDrawnOn(index, day)) return false;
	const Peep &peep = _peep_world.peeps[index];
	return !peep.driver || peep.purpose == PeepPurpose::Tour || _peep_world.stays.contains(index);
}

/** The latest a trip setting off at @p leaves with at most @p nights away keeps its peep, to the end of the day it comes home. */
static ScaledTickCounter TripAwayUntil(ScaledTickCounter leaves, uint nights)
{
	return leaves + (nights + 1ULL) * PEEP_TICKS_PER_DAY;
}

/** Whether the trip @p index sets off on now is its summer holiday, planned this morning, or last night by a night worker. */
static bool HolidayTripToday(uint32_t index)
{
	const uint64_t today = PeepToday();
	if (!_peep_world.peeps[index].night_shift) return HolidayOn(index, today);
	return today > 0 && HolidayOn(index, today - 1);
}

/** First tick after @p now that falls on @p minute_of_day of the peep clock. */
static ScaledTickCounter NextPeepTimeOfDay(ScaledTickCounter now, uint minute_of_day)
{
	const ScaledTickCounter day_start = now - (now % PEEP_TICKS_PER_DAY);
	ScaledTickCounter at = day_start + minute_of_day * PEEP_TICKS_PER_MINUTE;
	if (at <= now) at += PEEP_TICKS_PER_DAY;
	return at;
}

/** The time at @p minute in the window from @p earliest_minute lasting @p window_minutes, tomorrow's once today's has opened, so nobody acts twice in one window. */
static ScaledTickCounter NextTimeAtWindowMinute(ScaledTickCounter now, uint earliest_minute, uint window_minutes, uint minute)
{
	const ScaledTickCounter window_open = now - (now % PEEP_TICKS_PER_DAY) + earliest_minute * PEEP_TICKS_PER_MINUTE;
	if (now >= window_open) now = window_open + window_minutes * PEEP_TICKS_PER_MINUTE;
	/* Spread inside the minute, or every peep of that minute falls on one tick. */
	return NextPeepTimeOfDay(now, minute) + _peep_world.random.Next(PEEP_TICKS_PER_MINUTE);
}

/** A random time in the window from @p earliest_minute lasting @p window_minutes, tomorrow's once today's has opened (#NextTimeAtWindowMinute). */
static ScaledTickCounter NextTimeInWindow(ScaledTickCounter now, uint earliest_minute, uint window_minutes)
{
	return NextTimeAtWindowMinute(now, earliest_minute, window_minutes, earliest_minute + _peep_world.random.Next(window_minutes));
}

/** A day worker's minute to leave for work: in the rush from #DEPART_RUSH_MINUTE mostly, else before it or after it to the window's end. */
static uint RushMinute()
{
	const uint roll = _peep_world.random.Next(100);
	if (roll < DEPART_RUSH_PERCENT) return DEPART_RUSH_MINUTE + _peep_world.random.Next(DEPART_RUSH_MINUTES);
	if (roll < DEPART_RUSH_PERCENT + DEPART_EARLY_PERCENT) return DEPART_EARLIEST_MINUTE + _peep_world.random.Next(DEPART_RUSH_MINUTE - DEPART_EARLIEST_MINUTE);
	constexpr uint rush_end = DEPART_RUSH_MINUTE + DEPART_RUSH_MINUTES;
	return rush_end + _peep_world.random.Next(DEPART_EARLIEST_MINUTE + DEPART_WINDOW_MINUTES - rush_end);
}

/** A random time in today's window from @p earliest_minute lasting @p window_minutes, or nothing once it closes. */
static std::optional<ScaledTickCounter> TimeInTodaysWindow(ScaledTickCounter now, uint earliest_minute, uint window_minutes)
{
	const ScaledTickCounter open = now - (now % PEEP_TICKS_PER_DAY) + earliest_minute * PEEP_TICKS_PER_MINUTE;
	const ScaledTickCounter close = open + window_minutes * PEEP_TICKS_PER_MINUTE;
	const ScaledTickCounter from = std::max(open, now + 1);
	if (from >= close) return std::nullopt;
	return from + _peep_world.random.Next(static_cast<uint32_t>(close - from));
}

/** A random time in the next window from @p earliest_minute lasting @p window_minutes, today's while it is open. */
static ScaledTickCounter TimeInNextWindow(ScaledTickCounter now, uint earliest_minute, uint window_minutes)
{
	if (const std::optional<ScaledTickCounter> today = TimeInTodaysWindow(now, earliest_minute, window_minutes)) return *today;
	return NextPeepTimeOfDay(now, earliest_minute) + _peep_world.random.Next(window_minutes * PEEP_TICKS_PER_MINUTE);
}

ScaledTickCounter PeepAwayUntil(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	const ScaledTickCounter now = _scaled_tick_counter;
	if (const auto stay = _peep_world.stays.find(index); stay != _peep_world.stays.end()) {
		/* A guest on its way has no nights yet, and draws at most #TOUR_MAX_NIGHTS when it checks in. */
		return TripAwayUntil(now, stay->second.nights != 0 ? stay->second.nights : TOUR_MAX_NIGHTS);
	}
	if (peep.purpose != PeepPurpose::Tour && peep.purpose != PeepPurpose::Family) return 0;
	const ScaledTickCounter leaves = peep.state == PeepState::Home ? std::max(peep.next_event, now) : now;
	/* A tour within the longest holiday of a drawn day counts as the holiday, so a plain tour just after a refused one counts long, the safe side. */
	const uint64_t leave_day = leaves / PEEP_TICKS_PER_DAY;
	bool holiday = false;
	for (uint64_t day = leave_day - std::min<uint64_t>(leave_day, HOLIDAY_MAX_NIGHTS); day <= leave_day && !holiday; day++) {
		holiday = peep.purpose == PeepPurpose::Tour && HolidayDrawnOn(index, day);
	}
	return TripAwayUntil(leaves, holiday ? HOLIDAY_MAX_NIGHTS : TOUR_MAX_NIGHTS);
}

/** Book driver @p index's summer holiday at its wake at home, off the wheel, on its drawn day before the tour departures close, when its base can cover its duties until it is back. Returns whether it booked. */
static bool PlanDriverHoliday(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	if (peep.state != PeepState::Home || peep.purpose != PeepPurpose::Work || _peep_world.stays.contains(index)) return false;
	/* It books on the drawn day before its window closes, so the trip that day counts as the holiday, and it is not away the evening before. */
	const ScaledTickCounter now = _scaled_tick_counter;
	const uint64_t today = PeepToday();
	const ScaledTickCounter day_start = today * PEEP_TICKS_PER_DAY;
	if (now + 1 >= day_start + (TOUR_DEPART_EARLIEST_MINUTE + TOUR_DEPART_WINDOW_MINUTES) * PEEP_TICKS_PER_MINUTE || !HolidayDrawnOn(index, today)) return false;
	const ScaledTickCounter leaves = TimeInNextWindow(now, TOUR_DEPART_EARLIEST_MINUTE, TOUR_DEPART_WINDOW_MINUTES);
	if (!DriverMayGoAway(index, TripAwayUntil(leaves, HOLIDAY_MAX_NIGHTS))) {
		/* Counted from the holiday wake on, not at each earlier wake that day. */
		if (now >= day_start + HOLIDAY_WAKE_MINUTE * PEEP_TICKS_PER_MINUTE) _peep_trip_stats.driver_trips_refused++;
		return false;
	}
	_peep_trip_stats.holidays++;
	_peep_trip_stats.driver_holidays++;
	peep.purpose = PeepPurpose::Tour;
	WakeAt(index, leaves);
	return true;
}

static uint32_t IndexOfPeep(const Peep &peep)
{
	return static_cast<uint32_t>(&peep - _peep_world.peeps.data());
}

/** How long before @p duty starts roster worker @p index looks up its way there. */
static ScaledTickCounter RosterPlanAhead(uint32_t index, const PeepDutyTime &duty)
{
	return ROSTER_PLAN_TICKS + DriverPlanExtra(index, duty);
}

/** Whether the outing roster worker @p index planned at home leaves only once it must look up its way to @p duty, so the duty comes first. */
static bool DutyBeforeOuting(uint32_t index, const PeepDutyTime &duty)
{
	return _peep_world.peeps[index].next_event + RosterPlanAhead(index, duty) > duty.start;
}

/** When the roster worker @p index next wakes at home: to look up its way to its next duty, or to plan a rest day before it, not one whose plan window opened already. */
static ScaledTickCounter NextRosterWake(uint32_t index, ScaledTickCounter now)
{
	const std::optional<PeepDutyTime> duty = NextPeepDuty(index, now);
	const ScaledTickCounter rest_from = now + 1 > ROSTER_REST_PLAN_TICKS ? now + 1 - ROSTER_REST_PLAN_TICKS : 0;
	auto plan_wake = [index, now](const PeepDutyTime &time) {
		const ScaledTickCounter ahead = RosterPlanAhead(index, time);
		return std::max(now + 1, time.start > ahead ? time.start - ahead : 0);
	};
	ScaledTickCounter wake = duty.has_value() ? plan_wake(*duty) : now + PEEP_TICKS_PER_DAY;
	if (_peep_world.peeps[index].driver) {
		/* A driver pinned to a cover while out plans for it, ahead of its own rota. */
		const PeepSeat *seat = FindPeepSeat(index);
		if (seat != nullptr && seat->duty_end > now && seat->duty_place != INVALID_TILE) {
			wake = std::min(wake, plan_wake(PeepDutyTime{seat->duty_start, seat->duty_end, seat->duty_place, seat->duty_vehicle}));
		}
		/* It books its holiday at a wake before the drawn day's departures, so it wakes for one if no duty wakes it. */
		const uint64_t today = now / PEEP_TICKS_PER_DAY;
		for (uint64_t day = today; day <= today + 1; day++) {
			const ScaledTickCounter holiday_wake = day * PEEP_TICKS_PER_DAY + HOLIDAY_WAKE_MINUTE * PEEP_TICKS_PER_MINUTE;
			if (holiday_wake > now && HolidayDrawnOn(index, day)) wake = std::min(wake, holiday_wake);
		}
	}
	const std::optional<ScaledTickCounter> rest = NextPeepRestDay(index, rest_from, wake);
	if (!rest.has_value()) return wake;
	const ScaledTickCounter rest_plan = *rest + ROSTER_REST_PLAN_TICKS + _peep_world.random.Next(ROSTER_REST_WINDOW_TICKS);
	return std::min(wake, rest_plan);
}

/** When @p peep next sets off for work, or plans its day without a job. */
ScaledTickCounter NextDeparture(const Peep &peep, ScaledTickCounter now)
{
	/* One home late from an afternoon out still goes tonight. A shift ends long after the window closes, so nobody goes twice. */
	if (peep.night_shift) return TimeInNextWindow(now, NIGHT_DEPART_EARLIEST_MINUTE, NIGHT_DEPART_WINDOW_MINUTES);
	if (IsPeepRosterWorker(peep)) return NextRosterWake(IndexOfPeep(peep), now);
	if (IsPeepWorkboatJob(peep.work)) return NextWorkboatDeparture(now);
	if (peep.work != INVALID_TILE) return NextTimeAtWindowMinute(now, DEPART_EARLIEST_MINUTE, DEPART_WINDOW_MINUTES, RushMinute());
	/* Once the morning window has opened, the next school departure is tomorrow's, so a kid who found no way there does not retry today. */
	if (peep.Age() == PeepAge::Kid) {
		if (OwnTownSchool(peep) == INVALID_TILE) return NextTimeInWindow(now, SCHOOL_RIDE_PLAN_MINUTE, SCHOOL_RIDE_PLAN_WINDOW_MINUTES);
		return NextTimeInWindow(now, SCHOOL_DEPART_EARLIEST_MINUTE, SCHOOL_DEPART_WINDOW_MINUTES);
	}
	if (peep.Age() == PeepAge::Student) return NextTimeInWindow(now, STUDY_DEPART_EARLIEST_MINUTE, STUDY_DEPART_WINDOW_MINUTES);
	const uint plan_minute = peep.night_owl ? PLAN_NIGHT_EARLIEST_MINUTE : PLAN_DAY_EARLIEST_MINUTE;
	return NextTimeInWindow(now, plan_minute, PLAN_WINDOW_MINUTES);
}

/** Walking range of @p peep on its current trip, there and back alike. */
static uint WalkTiles(const Peep &peep)
{
	return IsShopping(peep.purpose) ? SHOP_WALK_TILES : PEEP_WALK_TILES;
}

static uint WalkTicks(TileIndex from, TileIndex to)
{
	return std::min(DistanceManhattan(from, to) * PEEP_WALK_TICKS_PER_TILE, MAX_WALK_TICKS);
}

/** Ticks of a walk of @p halves half tiles over the walk graph. */
static uint HalvesWalkTicks(uint halves)
{
	return std::min(halves * PEEP_WALK_TICKS_PER_TILE / 2, MAX_WALK_TICKS);
}

/** A walk between a stop and a place: the stop's walk zone and the place's tile its walks get to first, no zone when it reaches no tile of the place. */
struct StopWalk {
	const WalkZone *zone = nullptr;
	TileIndex tile = INVALID_TILE;
};

static StopWalk ZoneWalk(const Station *st, TileIndex place)
{
	const WalkZone *zone = st != nullptr ? GetWalkZone(st->index) : nullptr;
	if (zone == nullptr) return {};
	const TileIndex tile = WalkZoneNearestTile(*zone, place);
	if (tile == INVALID_TILE) return {};
	return {zone, tile};
}

static uint ZoneWalkTicks(const StopWalk &walk)
{
	return std::min(walk.zone->HalvesTo(walk.tile) * PEEP_WALK_TICKS_PER_TILE / 2, MAX_WALK_TICKS);
}

uint PeepStopWalkTicks(const Station *st, TileIndex place)
{
	const StopWalk walk = ZoneWalk(st, place);
	return walk.zone != nullptr ? ZoneWalkTicks(walk) : WalkTicks(st->xy, place);
}

std::optional<PeepWalk> PeekPeepWalk(const Peep &peep, TileIndex from, TileIndex to)
{
	const bool commutes = peep.work != INVALID_TILE && ((from == peep.home && to == peep.work) || (from == peep.work && to == peep.home));
	if (commutes && peep.commute == PEEP_COMMUTE_RIDE) return std::nullopt;
	const bool kept = commutes && peep.commute != PEEP_COMMUTE_UNSET;
	const std::optional<uint> halves = kept ? peep.commute : FreshPlaceWalkHalves(from, to, WalkTiles(peep));
	if (!halves.has_value()) return std::nullopt;
	return PeepWalk{HalvesWalkTicks(*halves), std::max(WalkTiles(peep), (*halves + 1) / 2)};
}

std::optional<PeepWalk> PeekPeepKerbWalk(TileIndex from, TileIndex to)
{
	const std::optional<uint> halves = FreshPlaceWalkHalves(from, to, SHOP_WALK_TILES);
	if (!halves.has_value()) return std::nullopt;
	return PeepWalk{HalvesWalkTicks(*halves), SHOP_WALK_TILES};
}

/**
 * Whether a peep at @p from, standing at the stop @p at when not nullptr, can walk to @p to: within the stop's walk zone, else within @p tiles in a
 * straight line. A guest's bed and a tour's destination lie on a station's sign tile, which no other stop's zone holds, so they keep the straight walk.
 * With no stop the walk goes over the walk graph within @p tiles.
 */
static bool WalksTo(TileIndex from, TileIndex to, const Station *at, uint tiles)
{
	if (at == nullptr) return PlaceWalks(WalkPairSite::WalkOn, from, to, tiles);
	const WalkZone *zone = GetWalkZone(at->index);
	if (zone != nullptr && !IsTileType(to, TileType::Station)) return WalkZoneReachesPlace(*zone, to);
	return DistanceManhattan(from, to) <= tiles;
}

/** WalksTo for a peep deciding whether to walk on, counting where the zone decides otherwise than the straight walk would. */
static bool WalksOnTo(const Peep &peep, TileIndex from, TileIndex to, const Station *at)
{
	const bool walks = WalksTo(from, to, at, WalkTiles(peep));
	if (at == nullptr) return walks;
	const bool line = DistanceManhattan(from, to) <= WalkTiles(peep);
	if (walks && !line) _peep_trip_stats.zone_walks_gained++;
	if (!walks && line) {
		_peep_trip_stats.zone_walks_lost++;
		if (IsShopping(peep.purpose)) _peep_trip_stats.zone_walks_lost_shopping++;
	}
	return walks;
}

/** Ticks left before @p peep must be home from an outing by the clock, by midnight or before a night shift. 0 in the small hours, UINT_MAX for a night owl without a job. */
static uint TicksUntilClockHomeTime(const Peep &peep, ScaledTickCounter now)
{
	if (!KeepsToClock(peep)) return UINT_MAX;
	const uint time_of_day = static_cast<uint>(now % PEEP_TICKS_PER_DAY);
	const uint home_by = peep.night_shift ? NIGHT_SHIFT_HOME_BY_MINUTE * PEEP_TICKS_PER_MINUTE : PEEP_TICKS_PER_DAY;
	if (time_of_day < OUTING_DAY_EARLIEST_MINUTE * PEEP_TICKS_PER_MINUTE || time_of_day >= home_by) return 0;
	return home_by - time_of_day;
}

/** Ticks left before @p peep must be home from an outing, by the clock or before its next duty. 0 in the small hours, UINT_MAX for a night owl without a job. */
static uint TicksUntilHomeTime(const Peep &peep, ScaledTickCounter now)
{
	const uint ticks = TicksUntilClockHomeTime(peep, now);
	if (ticks == 0 || ticks == UINT_MAX || !IsPeepRosterWorker(peep)) return ticks;
	const uint32_t index = IndexOfPeep(peep);
	std::optional<PeepDutyTime> duty = NextPeepDuty(index, now);
	/* A driver pinned to a cover comes home for it too, as NextRosterWake plans for it. */
	if (const PeepSeat *seat = peep.driver ? FindPeepSeat(index) : nullptr; seat != nullptr && seat->duty_end > now && seat->duty_place != INVALID_TILE) {
		if (!duty.has_value() || seat->duty_start < duty->start) duty = PeepDutyTime{seat->duty_start, seat->duty_end, seat->duty_place, seat->duty_vehicle};
	}
	if (!duty.has_value()) return ticks;
	/* When the clock's home time comes first even with the longest van round, the search is skipped. */
	if (duty->start >= now + ticks + ROSTER_HOME_BEFORE_TICKS + DRIVER_PLAN_EXTRA_BOUND_TICKS) return ticks;
	const ScaledTickCounter home_before = ROSTER_HOME_BEFORE_TICKS + DriverPlanExtra(index, *duty);
	const ScaledTickCounter duty_home_by = duty->start > home_before ? duty->start - home_before : 0;
	if (duty_home_by <= now) return 0;
	return static_cast<uint>(std::min<uint64_t>(ticks, duty_home_by - now));
}

static uint64_t LegTicks(CargoType cargo, const PeepRide &ride);

/** Riders of @p trip waiting at any station, the ledger's newest. Kept for the tick, since the hourly cover pass asks for it once for each pair of standby and need. */
static uint32_t TripRidersWaiting(CargoType cargo, PeepTrip trip)
{
	static ScaledTickCounter counted_at = 0;
	static btree::btree_map<PeepTrip, uint32_t> counted;
	if (counted_at != _scaled_tick_counter) {
		counted.clear();
		counted_at = _scaled_tick_counter;
	}
	if (const auto it = counted.find(trip); it != counted.end()) return it->second;
	uint32_t waiting = 0;
	for (const Station *st : Station::Iterate()) {
		const GoodsEntryData *data = st->goods[cargo].data.get();
		if (data == nullptr) continue;
		for (StationCargoList::ConstIterator it = data->cargo.Packets()->begin(); it != data->cargo.Packets()->end(); ++it) {
			if ((*it)->GetPeepTrip() == trip) waiting += (*it)->Count();
		}
	}
	counted[trip] = waiting;
	return waiting;
}

std::optional<uint64_t> PeepAboardHomeTicks(const Peep &peep)
{
	if (peep.state != PeepState::Riding || peep.target != peep.home) return std::nullopt;
	const CargoType cargo = PeepCargo();
	if (!IsValidCargoType(cargo)) return std::nullopt;
	const uint32_t index = IndexOfPeep(peep);
	const PeepTrip first_trip{peep.board_at, StationID::Begin()};
	for (auto it = _peep_world.ledger.lower_bound(first_trip); it != _peep_world.ledger.end() && it->first.from == peep.board_at; ++it) {
		const PeepRiders &riders = it->second;
		const auto oldest = riders.peeps.begin() + riders.head;
		const auto found = std::find(oldest, riders.peeps.end(), index);
		if (found == riders.peeps.end()) continue;
		const uint32_t rank = static_cast<uint32_t>(found - oldest);
		const uint32_t waiting = std::min(TripRidersWaiting(cargo, it->first), riders.Count());
		if (rank >= riders.Count() - waiting) return std::nullopt;
		const Station *board = Station::GetIfValid(it->first.from);
		const Station *alight = Station::GetIfValid(it->first.to);
		if (board == nullptr || alight == nullptr) return std::nullopt;
		return LegTicks(cargo, PeepRide{board, alight}) + WalkTicks(alight->xy, peep.home);
	}
	return std::nullopt;
}

bool PeepHomeTooLate(const Peep &peep, const PeepDutyTime &duty)
{
	const ScaledTickCounter now = _scaled_tick_counter;
	/* A visit ends at the home time, so one still out an hour past it is late, not on its ride home. Out in the small hours, it can wait for the
	 * first ride home of the morning. */
	ScaledTickCounter back = now > PEEP_TICKS_PER_HOUR ? now - PEEP_TICKS_PER_HOUR : 0;
	if (TicksUntilClockHomeTime(peep, now) == 0) {
		const ScaledTickCounter time_of_day = now % PEEP_TICKS_PER_DAY;
		const ScaledTickCounter earliest = OUTING_DAY_EARLIEST_MINUTE * PEEP_TICKS_PER_MINUTE;
		back = now - time_of_day + earliest + (time_of_day < earliest ? 0 : PEEP_TICKS_PER_DAY);
	}
	if (duty.start >= back + ROSTER_HOME_BEFORE_TICKS + DRIVER_PLAN_EXTRA_BOUND_TICKS) return false;
	/* One aboard on its ride home is back when the ride and the walk end, never later, so the ledger scan runs only when that can change the answer. */
	if (const std::optional<uint64_t> ride_home = PeepAboardHomeTicks(peep); ride_home.has_value()) back = std::min<ScaledTickCounter>(back, now + *ride_home);
	/* The van round search runs only when the bounds of the extra lead leave the answer open. */
	if (duty.start < back + ROSTER_HOME_BEFORE_TICKS) return true;
	if (duty.start >= back + ROSTER_HOME_BEFORE_TICKS + DRIVER_PLAN_EXTRA_BOUND_TICKS) return false;
	return duty.start < back + ROSTER_HOME_BEFORE_TICKS + DriverPlanExtra(IndexOfPeep(peep), duty);
}

/** Whether @p peep home from work now goes out in the afternoon, after a night shift or a roster duty over by early afternoon, else in the evening. */
static bool HomeFromWorkByDay(const Peep &peep)
{
	return peep.night_shift || (IsPeepRosterWorker(peep) && PeepClockMinute() < ROSTER_AFTERNOON_HOME_MINUTE);
}

static void LoseHappiness(Peep &peep, uint8_t amount)
{
	peep.happiness = peep.happiness > amount ? peep.happiness - amount : 0;
}

/** Whether peeps ride from @p st, part of a passenger link graph, and with @p accepting also get off there. */
bool IsPeepStation(const Station *st, CargoType cargo, bool accepting)
{
	if (!st->IsInUse()) return false;
	const GoodsEntry &ge = st->goods[cargo];
	if (ge.link_graph == LinkGraphID::Invalid()) return false;
	return !accepting || ge.status.Test(GoodsEntry::State::Acceptance);
}

/** Stations in a passenger link graph whose walk zone reaches the place on @p tile, a house or industry by any of its tiles. With @p accepting, only those peeps can get off at. */
void CollectPeepStations(TileIndex tile, CargoType cargo, bool accepting, std::vector<const Station *> &stations)
{
	stations.clear();
	if (cargo == INVALID_CARGO) return;
	WalkStationsReaching(tile, stations);
	std::erase_if(stations, [&](const Station *st) { return !IsPeepStation(st, cargo, accepting); });
}

/** Tiles farther a station seems to peeps of @p town by its owner's rating there: farther below the start, closer above it. */
static int RatingTiles(const Station *st, const Town *town)
{
	if (town == nullptr || !Company::IsValidID(st->owner)) return 0;
	const int rating = town->ratings[st->owner];
	if (rating < RATING_INITIAL) return (RATING_INITIAL - rating) / GRUDGE_POINTS_PER_TILE;
	return -std::min((rating - RATING_INITIAL) / LIKING_POINTS_PER_TILE, LIKING_MAX_TILES);
}

/** Orders stations by distance from @p tile, as peeps of @p town see it through their ratings, then by index so every client picks the same one. */
static auto NearerTo(TileIndex tile, const Town *town)
{
	return [tile, town](const Station *a, const Station *b) {
		const int distance_a = static_cast<int>(DistanceManhattan(tile, a->xy)) + RatingTiles(a, town);
		const int distance_b = static_cast<int>(DistanceManhattan(tile, b->xy)) + RatingTiles(b, town);
		return std::make_pair(distance_a, a->index) < std::make_pair(distance_b, b->index);
	};
}

/** The stops of @p ride as the two ends of a miss, from its board to its alight. */
static PeepMissWhere RideWhere(const PeepRide &ride)
{
	return {PeepMissPlace::Stop(ride.board->index), PeepMissPlace::Stop(ride.alight->index)};
}

/** The ends of the ride back that @p ride lacks, from its alight to its board, for a miss with no ride back. */
static PeepMissWhere RideBackWhere(const PeepRide &ride)
{
	return {PeepMissPlace::Stop(ride.alight->index), PeepMissPlace::Stop(ride.board->index)};
}

/** The first ride the plan offers from @p boards to @p alights, each in the order a peep tries them. */
static std::optional<PeepRide> FirstRide(CargoType cargo, std::span<const Station *const> boards, std::span<const Station *const> alights)
{
	for (const Station *board : boards) {
		for (const Station *alight : alights) {
			if (alight != board && HasOwnRoute(board, cargo, alight->index)) return PeepRide{board, alight};
		}
	}
	return std::nullopt;
}

/** The ticks @p graph's link from @p from to @p to takes by its timed travel, else the straight way at the untimed link pace, where no vehicle timed it. */
uint64_t LinkTicks(const LinkGraph &graph, CargoType cargo, const Station *from, const Station *to)
{
	const LinkGraph::BaseEdge &edge = graph.GetBaseEdge(from->goods[cargo].node, to->goods[cargo].node);
	const uint64_t timed = edge.capacity > 0 ? edge.travel_time_sum / edge.capacity : 0;
	const uint64_t ticks = timed > 0 ? timed : static_cast<uint64_t>(DistanceManhattan(from->xy, to->xy)) * PEEP_UNTIMED_LINK_TICKS_PER_TILE;
	return std::max<uint64_t>(ticks, 1);
}

/** The shortest planned route of a ride and the ticks it takes. */
struct TimedRoute {
	const CargoRoute *route = nullptr; ///< Nullptr when no route leads there.
	uint64_t ticks = UINT64_MAX;
};

/** The shortest planned route of @p ride, by its links' timed travel as the planner reads it. */
static TimedRoute ShortestRoute(CargoType cargo, const PeepRide &ride)
{
	const GoodsEntry &ge = ride.board->goods[cargo];
	const LinkGraph *graph = LinkGraph::GetIfValid(ge.link_graph);
	if (ge.data == nullptr || graph == nullptr || !ge.data->routes.Reaches(ride.alight->index)) return {};
	TimedRoute best;
	for (const auto &[id, route] : ge.data->routes) {
		if (!route.Usable() || route.flow == 0 || route.Destination() != ride.alight->index || ge.IsLinkRestricted(cargo, route.FirstHop())) continue;
		uint64_t ticks = 0;
		const Station *from = ride.board;
		for (const StationID hop : route.hops) {
			const Station *to = Station::GetIfValid(hop);
			if (to == nullptr || to->goods[cargo].link_graph != ge.link_graph) {
				ticks = UINT64_MAX;
				break;
			}
			ticks += LinkTicks(*graph, cargo, from, to);
			from = to;
		}
		if (ticks < best.ticks) best = {&route, ticks};
	}
	return best;
}

/** The ticks the shortest planned route of @p ride takes, or nothing when no route leads there. */
static std::optional<uint64_t> RideTicks(CargoType cargo, const PeepRide &ride)
{
	const TimedRoute shortest = ShortestRoute(cargo, ride);
	if (shortest.route == nullptr) return std::nullopt;
	return shortest.ticks;
}

/**
 * Order @p stations the way a peep of @p town tries them from @p tile, with @p at, where it stands, first.
 * @return Whether the town's ratings could change the order, which needs two stations its ratings move by different amounts.
 */
bool OrderPeepStations(std::vector<const Station *> &stations, TileIndex tile, const Town *town, const Station *at)
{
	const auto tiles = [town](const Station *st) { return RatingTiles(st, town); };
	const bool rated = town != nullptr && std::ranges::adjacent_find(stations, std::ranges::not_equal_to{}, tiles) != stations.end();
	std::sort(stations.begin(), stations.end(), NearerTo(tile, rated ? town : nullptr));
	if (at == nullptr || !at->IsInUse()) return rated;
	std::erase(stations, at);
	stations.insert(stations.begin(), at);
	return rated;
}

/**
 * Find a ride the plan offers, from the station nearest the start to the station nearest the end that it joins.
 * Peeps of the home town see a station farther when they hold a grudge against its owner and closer when they like it, so they pick between companies by rating.
 * @param home The peep's home town.
 * @param cargo Cargo peeps ride as.
 * @param from Where the peep sets off.
 * @param to Where the peep goes.
 * @param at Station the peep stands at, tried first.
 * @param no_station_at Set to the end no station covers, else INVALID_TILE, if given.
 * @param tried Set to the first stop tried at each end, or the block of an end without one, if given, for a miss to keep.
 * @return The ride, or nothing if the plan has none.
 */
static std::optional<PeepRide> FindRide(TownID home, CargoType cargo, TileIndex from, TileIndex to, const Station *at = nullptr, TileIndex *no_station_at = nullptr,
		PeepMissWhere *tried = nullptr)
{
	static std::vector<const Station *> boards;
	static std::vector<const Station *> alights;
	const Town *town = Town::GetIfValid(home);
	CollectPeepStations(from, cargo, false, boards);
	const bool rated_boards = OrderPeepStations(boards, from, town, at);
	CollectPeepStations(to, cargo, true, alights);
	const bool rated_alights = OrderPeepStations(alights, to, town, nullptr);
	if (no_station_at != nullptr) *no_station_at = boards.empty() ? from : alights.empty() ? to : INVALID_TILE;
	if (tried != nullptr) {
		const Station *board = boards.empty() ? nullptr : boards.front();
		/* A stop is no ride to itself, so a far end that only it covers keeps its block. */
		const auto alight = std::ranges::find_if(alights, [board](const Station *st) { return st != board; });
		tried->from = PeepMissPlace::StopOr(board, from);
		tried->to = PeepMissPlace::StopOr(alight != alights.end() ? *alight : nullptr, to);
	}
	const std::optional<PeepRide> ride = FirstRide(cargo, boards, alights);
	if (!ride.has_value() || (!rated_boards && !rated_alights)) return ride;
	/* Only for the count: the ride without the ratings. */
	OrderPeepStations(boards, from, nullptr, at);
	OrderPeepStations(alights, to, nullptr, nullptr);
	const std::optional<PeepRide> plain = FirstRide(cargo, boards, alights);
	if (plain.has_value() && (plain->board != ride->board || plain->alight != ride->alight)) _peep_trip_stats.rating_moved++;
	return ride;
}

/** Where @p peep, on its way to board, will get off as #Board would find it now, without the counts #FindRide keeps, for the peep window. */
const Station *PeekPeepAlight(const Peep &peep)
{
	const Station *board = Station::GetIfValid(peep.board_at);
	const CargoType cargo = PeepCargo();
	if (board == nullptr || cargo == INVALID_CARGO || peep.target == INVALID_TILE) return nullptr;
	std::vector<const Station *> alights;
	CollectPeepStations(peep.target, cargo, true, alights);
	OrderPeepStations(alights, peep.target, Town::GetIfValid(PeepHomeTown(peep)), nullptr);
	const std::array<const Station *, 1> boards = {board};
	const std::optional<PeepRide> ride = FirstRide(cargo, boards, alights);
	return ride.has_value() ? ride->alight : nullptr;
}

std::optional<PeepRide> PeekPeepRide(const Peep &peep, TileIndex from, TileIndex to)
{
	const CargoType cargo = PeepCargo();
	if (cargo == INVALID_CARGO) return std::nullopt;
	const Town *town = Town::GetIfValid(PeepHomeTown(peep));
	std::vector<const Station *> boards;
	std::vector<const Station *> alights;
	CollectPeepStations(from, cargo, false, boards);
	OrderPeepStations(boards, from, town, nullptr);
	CollectPeepStations(to, cargo, true, alights);
	OrderPeepStations(alights, to, town, nullptr);
	return FirstRide(cargo, boards, alights);
}

std::vector<StationID> PeepRideHops(const PeepRide &ride)
{
	const TimedRoute shortest = ShortestRoute(PeepCargo(), ride);
	return shortest.route != nullptr ? shortest.route->hops : std::vector<StationID>{ride.alight->index};
}

/**
 * The stations near @p home that peeps get off at, in the order peeps of @p town try them, as #FindRide boards. Outings, family visits and trips
 * each count and draw at the first of them whose network reaches what they need (#CountingStop), so the plan routes leisure from the stops peeps use.
 */
std::span<const Station *const> LeisureStops(TileIndex home, TownID town)
{
	static std::vector<const Station *> stops;
	/* A guest's bed is the base tile of the station it came to, its only stop while it stays, so the search around it can be skipped. */
	if (IsTileType(home, TileType::Station)) {
		const Station *st = Station::GetIfValid(GetStationIndex(home));
		const CargoType cargo = PeepCargo();
		if (st != nullptr && st->xy == home && cargo != INVALID_CARGO && IsPeepStation(st, cargo, true)) {
			stops.assign(1, st);
			return stops;
		}
	}
	CollectPeepStations(home, PeepCargo(), true, stops);
	OrderPeepStations(stops, home, Town::GetIfValid(town), nullptr);
	return stops;
}

/** The first stop near @p home for peeps of @p town, or nullptr when no stop covers it. A guest counts its outings at this stop of its bed. */
const Station *LeisureStation(TileIndex home, TownID town)
{
	const std::span<const Station *const> stops = LeisureStops(home, town);
	return stops.empty() ? nullptr : stops.front();
}

/** Whether @p town has lived-in homes and each has a #LeisureStation. Then no trip of its peeps misses now for want of a stop near home. */
bool PeepTownHomesHaveStop(TownID town)
{
	const auto &homes = _peep_world.town_homes;
	bool lived_in = false;
	for (auto it = homes.lower_bound({town, TileIndex{0}}); it != homes.end() && it->first == town; ++it) {
		const TileIndex home = it->second;
		if (_peep_world.buildings.find(home)->second.residents == 0) continue;
		if (LeisureStation(home, town) == nullptr) return false;
		lived_in = true;
	}
	return lived_in;
}

/**
 * The first of @p stops whose network, as the commute pass last saw it, reaches what a draw of @p kind needs, or nullptr. The pass counts the draw there,
 * so the plan gives that stop its table. An outing needs a link, a family visit a station of the family town @p town, and a trip one of a town other than the home town
 * @p town and the stop's own, since the plan's trips leave out the town of the stop they start from.
 * Commutes pass over a stop with no route to the job the same way.
 */
const Station *CountingStop(std::span<const Station *const> stops, PeepRideKind kind, TownID town)
{
	const auto reaches = [kind, town](const Station *st) {
		switch (kind) {
			case PeepRideKind::Outing: return HasPeepLink(st);
			case PeepRideKind::Family: return ReachesPeepTown(st, town);
			case PeepRideKind::Trip: return ReachesOtherTown(st, town);
			default: NOT_REACHED();
		}
	};
	auto it = std::ranges::find_if(stops, reaches);
	return it != stops.end() ? *it : nullptr;
}

/**
 * The stop whose tables a draw of @p kind by @p peep reads: @p counted, where the pass counts it, once the plan has given it a choice the draw can take,
 * else the next stop that has one, or nullptr. After a rating step, a new station or a new link, the plan reaches the counting stop at its next run.
 */
const Station *DrawingStop(std::span<const Station *const> stops, const Station *counted, const Peep &peep, PeepRideKind kind)
{
	const auto holds = [&peep, kind](const Station *st) {
		switch (kind) {
			case PeepRideKind::Outing: return _peep_world.leisure_tables.contains(st->index);
			case PeepRideKind::Family: {
				auto it = _peep_world.family_tables.find(st->index);
				return it != _peep_world.family_tables.end() && std::ranges::any_of(it->second, [&peep](const FamilyChoice &choice) { return choice.town == peep.family; });
			}
			case PeepRideKind::Trip: {
				auto it = _peep_world.tour_tables.find(st->index);
				const PeepAppetite appetite = peep.Appetite();
				const TownID home_town = PeepHomeTown(peep);
				return it != _peep_world.tour_tables.end() && std::ranges::any_of(it->second, [appetite, home_town](const TourChoice &choice) { return choice.appetite == appetite && choice.town != home_town; });
			}
			default: NOT_REACHED();
		}
	};
	auto it = std::ranges::find(stops, counted);
	auto drawn = std::find_if(it, stops.end(), holds);
	return drawn != stops.end() ? *drawn : nullptr;
}

/** One of the planner's @p choices that passes @p fits, drawn by weight from the peep random, or nullptr when none passes. */
template <typename Tchoices, typename Tfits>
static const typename Tchoices::value_type *DrawWeighted(const Tchoices &choices, const Tfits &fits)
{
	uint32_t total = 0;
	for (const auto &choice : choices) {
		if (fits(choice)) total += choice.weight;
	}
	if (total == 0) return nullptr;
	uint32_t roll = _peep_world.random.Next(total);
	for (const auto &choice : choices) {
		if (!fits(choice)) continue;
		if (roll < choice.weight) return &choice;
		roll -= choice.weight;
	}
	NOT_REACHED();
}

/**
 * The station whose area @p peep goes out to from @p base, drawn by the planner's weights, or nullptr for an outing near home. A guest reads only its bed's station.
 * A ride counts only with time for the whole visit within @p ticks_left. The area near home always counts, since a late visit there is cut short.
 */
static const Station *DrawOuting(const Peep &peep, TileIndex base, bool guest, uint ticks_left)
{
	const std::span<const Station *const> stops = LeisureStops(base, PeepHomeTown(peep));
	const Station *counted = guest ? (stops.empty() ? nullptr : stops.front()) : CountingStop(stops, PeepRideKind::Outing, PeepHomeTown(peep));
	const Station *home_station = DrawingStop(stops, counted, peep, PeepRideKind::Outing);
	if (home_station == nullptr) return nullptr;
	if (home_station != counted) _peep_trip_stats.later_stops[to_underlying(PeepRideKind::Outing)]++;
	const std::vector<LeisureChoice> &table = _peep_world.leisure_tables.find(home_station->index)->second;
	const StationID home_id = home_station->index;
	const auto fits = [home_id, ticks_left](const LeisureChoice &choice) {
		return choice.station == home_id || choice.ride_ticks + VISIT_TICKS + VISIT_JITTER_TICKS <= ticks_left;
	};
	const LeisureChoice *choice = DrawWeighted(table, fits);
	if (choice == nullptr || choice->station == home_id) return nullptr;
	return Station::GetIfValid(choice->station);
}

/** What came of looking for a family visit. */
enum class FamilyVisit : uint8_t {
	NoRoute, ///< The plan has no way to the family town.
	TooLate, ///< The plan reaches the family town, but no ride there fits in the time left.
	Long,    ///< The plan reaches the family town only with rides too long for a day out.
	Walk,    ///< The family town is a walk away.
	Ride,    ///< A ride to a station of the family town.
};

/** A station of the family town of @p peep to visit from home, drawn by the planner's weights among those with time for the whole visit within @p ticks_left. */
static std::pair<FamilyVisit, const FamilyChoice *> DrawFamilyVisit(const Peep &peep, uint ticks_left)
{
	const TownID family = peep.family;
	const std::span<const Station *const> stops = LeisureStops(peep.home, PeepHomeTown(peep));
	const Station *counted = CountingStop(stops, PeepRideKind::Family, family);
	const Station *home_station = DrawingStop(stops, counted, peep, PeepRideKind::Family);
	if (home_station == nullptr) return {FamilyVisit::NoRoute, nullptr};
	if (home_station != counted) _peep_trip_stats.later_stops[to_underlying(PeepRideKind::Family)]++;
	auto it = _peep_world.family_tables.find(home_station->index);
	const auto known = [family](const FamilyChoice &choice) { return choice.town == family; };
	const auto fits = [&](const FamilyChoice &choice) { return known(choice) && choice.ride_ticks + VISIT_TICKS + VISIT_JITTER_TICKS <= ticks_left; };
	const FamilyChoice *drawn = DrawWeighted(it->second, fits);
	if (drawn != nullptr) return {drawn->ride_ticks == 0 ? FamilyVisit::Walk : FamilyVisit::Ride, drawn};
	const auto day_out = [&](const FamilyChoice &choice) { return known(choice) && choice.ride_ticks <= PEEP_OUTING_MAX_RIDE_TICKS; };
	if (std::ranges::any_of(it->second, day_out)) return {FamilyVisit::TooLate, nullptr};
	return {std::ranges::any_of(it->second, known) ? FamilyVisit::Long : FamilyVisit::NoRoute, nullptr};
}

/** A place a peep walks to with no stop, and the half tiles it walks there over the walk graph. */
struct PlaceWalk {
	TileIndex tile = INVALID_TILE;
	uint halves = 0;
};

/** The walk from @p from to the centre of @p town while its festival evening runs, none when no walk reaches it (DESIGN.md Town festivals). */
static PlaceWalk FestivalWalk(TownID town, TileIndex from)
{
	const Town *t = Town::GetIfValid(town);
	if (t == nullptr || !IsPeepFestivalEvening(town)) return {};
	if (from == t->xy) return {t->xy, 0};
	const std::optional<uint> halves = PlaceWalkHalves(WalkPairSite::Festival, from, t->xy, PEEP_WALK_TILES);
	if (!halves.has_value()) return {};
	return {t->xy, *halves};
}

/**
 * A workplace within a walk to work of @p home, picked at random among those a walk reaches, or none. It draws among the workplaces near enough and
 * looks up only the drawn one's walk. When no walk reaches it, it draws again without it. This picks as evenly as looking up every one first.
 * @param home Where the peep lives.
 * @param hiring Only workplaces with an opening, else any but the home.
 * @param industries Industries, else houses and stores.
 * @param exclude A workplace never picked, the job a peep leaves.
 */
static PlaceWalk FindWalkingWorkplace(TileIndex home, bool hiring, bool industries, TileIndex exclude = INVALID_TILE)
{
	static std::vector<TileIndex> close_by;
	close_by.clear();
	const auto &blocks = industries ? _peep_world.industry_blocks : _peep_world.workplace_blocks;
	const WalkPlace home_place = GetWalkPlace(home);
	ForWalkBlockTiles(blocks, industries, home_place.box, PEEP_WALK_TILES, [&](TileIndex tile) {
		if ((!hiring && tile == home) || tile == exclude) return false;
		if (hiring && !_peep_world.HasOpenJobAt(tile)) return false;
		close_by.push_back(tile);
		return false;
	});
	const WalkPairSite site = hiring ? WalkPairSite::JobWalk : WalkPairSite::OutingNear;
	while (!close_by.empty()) {
		const uint32_t pick = _peep_world.random.Next(static_cast<uint32_t>(close_by.size()));
		const TileIndex tile = close_by[pick];
		if (const std::optional<uint> halves = PlaceWalkHalves(site, home_place, home, tile, PEEP_WALK_TILES)) return {tile, *halves};
		close_by[pick] = close_by.back();
		close_by.pop_back();
	}
	return {};
}

/** Whether @p tile is the north tile of a park, fountain or statue. */
static bool IsParkTile(TileIndex tile)
{
	if (!IsTileType(tile, TileType::House)) return false;
	HouseID house = GetHouseType(tile);
	if (GetHouseNorthPart(house) != 0) return false;
	return IsPeepParkHouse(HouseSpec::Get(house));
}

/** The park, fountain or statue nearest @p home that a walk reaches, of the #PARK_PICKS nearest, or none. */
static PlaceWalk FindWalkPark(TileIndex home)
{
	const WalkPlace home_place = GetWalkPlace(home);
	TileArea area = home_place.box;
	area.Expand(PEEP_WALK_TILES);
	static std::vector<std::pair<uint, TileIndex>> parks;
	parks.clear();
	constexpr uint bits = WORKPLACE_BLOCK_BITS;
	const uint first_x = TileX(area.tile) >> bits;
	const uint last_x = (TileX(area.tile) + area.w - 1) >> bits;
	const uint last_y = (TileY(area.tile) + area.h - 1) >> bits;
	for (uint block_y = TileY(area.tile) >> bits; block_y <= last_y; block_y++) {
		for (const TileIndex tile : _peep_world.park_blocks.Blocks(block_y, first_x, last_x)) {
			if (area.Contains(tile)) parks.emplace_back(DistanceManhattan(home, tile), tile);
		}
	}
	std::ranges::sort(parks);
	for (size_t i = 0; i < std::min<size_t>(parks.size(), PARK_PICKS); i++) {
		const TileIndex park = parks[i].second;
		if (const std::optional<uint> halves = PlaceWalkHalves(WalkPairSite::Stroll, home_place, home, park, PEEP_WALK_TILES)) return {park, *halves};
	}
	return {};
}

/**
 * The ticks of the quickest way over the links with capacity from @p ride's board to its alight, timed the way a route over them is timed, or nothing when
 * none leads there within @p limit.
 */
static std::optional<uint64_t> QuickestLinkTicks(CargoType cargo, const PeepRide &ride, uint64_t limit = UINT64_MAX)
{
	const LinkGraph *graph = LinkGraph::GetIfValid(ride.board->goods[cargo].link_graph);
	if (graph == nullptr || ride.alight->goods[cargo].link_graph != ride.board->goods[cargo].link_graph) return std::nullopt;
	btree::btree_map<StationID, uint64_t> best;
	best.emplace(ride.board->index, 0);
	std::set<std::pair<uint64_t, StationID>> open;
	open.emplace(0, ride.board->index);
	while (!open.empty()) {
		const auto [ticks, station] = *open.begin();
		open.erase(open.begin());
		if (station == ride.alight->index) return ticks;
		const Station *st = Station::Get(station);
		const GoodsEntry &ge = st->goods[cargo];
		graph->IterateEdgesFromNode(ge.node, [&](NodeID, NodeID to, LinkGraph::ConstEdge edge) {
			const Station *next = Station::GetIfValid((*graph)[to].Station());
			if (next == nullptr || edge.Capacity() == 0 || ge.IsLinkRestricted(cargo, next->index)) return;
			const uint64_t reached = ticks + LinkTicks(*graph, cargo, st, next);
			if (reached > limit) return;
			auto [it, added] = best.try_emplace(next->index, reached);
			if (!added && it->second <= reached) return;
			if (!added) open.erase({it->second, next->index});
			it->second = reached;
			open.emplace(reached, next->index);
		});
	}
	return std::nullopt;
}

/**
 * The ticks @p ride takes by its planned route, else, before the plan routes it, by the direct link timed the way a route over it is timed, or the straight way
 * at the untimed link pace. So a direct line's count holds once its demand gets routed.
 */
static uint64_t LegTicks(CargoType cargo, const PeepRide &ride)
{
	if (const std::optional<uint64_t> routed = RideTicks(cargo, ride); routed.has_value()) return *routed;
	const LinkGraph *graph = LinkGraph::GetIfValid(ride.board->goods[cargo].link_graph);
	if (graph != nullptr && ride.alight->goods[cargo].link_graph == ride.board->goods[cargo].link_graph) return LinkTicks(*graph, cargo, ride.board, ride.alight);
	return static_cast<uint64_t>(DistanceManhattan(ride.board->xy, ride.alight->xy)) * PEEP_UNTIMED_LINK_TICKS_PER_TILE;
}

uint64_t PeepLegTicks(const PeepRide &ride)
{
	return LegTicks(PeepCargo(), ride);
}

/** Whether @p peep's class runs fit whatever their rides take: a kid's to its own town's school. */
static bool ClassRunAlwaysFits(const Peep &peep)
{
	return peep.Age() == PeepAge::Kid && OwnTownSchool(peep) != INVALID_TILE;
}

/**
 * Whether @p peep takes a class run by @p there and @p back. A kid's rides to its own town's school always fit. A student's, or a kid's to another
 * town's school, fit when the quickest ways over the links there and back together keep within the outing limit. The trip and the plan's count both
 * read this, and neither reads the planned route, so a count never drops once its demand gets routed the slower way (DESIGN.md Universities and students).
 */
bool ClassRunFits(const Peep &peep, CargoType cargo, const PeepRide &there, const PeepRide &back)
{
	if (ClassRunAlwaysFits(peep)) return true;
	const std::optional<uint64_t> there_ticks = QuickestLinkTicks(cargo, there, PEEP_OUTING_MAX_RIDE_TICKS);
	return there_ticks.has_value() && QuickestLinkTicks(cargo, back, PEEP_OUTING_MAX_RIDE_TICKS - *there_ticks).has_value();
}

/**
 * The miss of @p peep's class run when no ride goes there: too long when links join the stops @p tried at each end both ways but even their quickest
 * way runs past the outing limit, since the plan then routes nothing there. Else no route.
 */
static PeepMiss UnroutedClassMiss(const Peep &peep, CargoType cargo, const PeepMissWhere &tried)
{
	if (ClassRunAlwaysFits(peep) || !tried.from.IsStop() || !tried.to.IsStop()) return PeepMiss::NoRoute;
	const Station *board = Station::GetIfValid(tried.from.GetStop());
	const Station *alight = Station::GetIfValid(tried.to.GetStop());
	if (board == nullptr || alight == nullptr || board == alight) return PeepMiss::NoRoute;
	const std::optional<uint64_t> there_ticks = QuickestLinkTicks(cargo, PeepRide{board, alight});
	const std::optional<uint64_t> back_ticks = QuickestLinkTicks(cargo, PeepRide{alight, board});
	if (!there_ticks.has_value() || !back_ticks.has_value()) return PeepMiss::NoRoute;
	return *there_ticks + *back_ticks > PEEP_OUTING_MAX_RIDE_TICKS ? PeepMiss::RideTooLong : PeepMiss::NoRoute;
}

/** Whether @p tile is where @p peep goes to class: a school for a kid, a university for a student. */
static bool IsClassTile(const Peep &peep, TileIndex tile)
{
	if (!IsTileType(tile, TileType::Industry)) return false;
	const PeepStoreKind kind = peep.Age() == PeepAge::Student ? PeepStoreKind::University : PeepStoreKind::School;
	return PeepStoreKindsOf(Industry::GetByTile(tile)->type).Test(kind);
}

/** A job a peep found, and the half tiles of its walk there, nothing when it rides. */
struct JobFound {
	TileIndex tile = INVALID_TILE;
	std::optional<uint> walk;
};

/** The half tiles of @p peep's walk to work over the walk graph, nothing when no walk gets there, looked up fresh at @p site. */
static std::optional<uint> LookUpCommute(const Peep &peep, WalkPairSite site)
{
	if (peep.work == peep.home) return 0;
	return PlaceWalkHalves(site, peep.home, peep.work, PEEP_WALK_TILES);
}

/** Keeps how @p peep gets to work: a walk of @p walk half tiles, or a ride. */
static void KeepCommute(Peep &peep, std::optional<uint> walk)
{
	peep.commute = walk.has_value() ? static_cast<uint8_t>(*walk) : PEEP_COMMUTE_RIDE;
}

/**
 * The half tiles of @p peep's walk to work as it last decided, nothing when it rides. A worker who has not decided yet does so at its next departure,
 * and till then readers look the walk up at @p site, without keeping it.
 */
std::optional<uint> PeepCommuteWalk(const Peep &peep, WalkPairSite site)
{
	assert(peep.work != INVALID_TILE);
	if (peep.commute == PEEP_COMMUTE_UNSET) return LookUpCommute(peep, site);
	if (peep.commute == PEEP_COMMUTE_RIDE) return std::nullopt;
	return peep.commute;
}

static bool ShiftsOutOfReach(const Peep &peep, TileIndex tile);

/** Whether the plan offers @p peep a ride from home to @p tile and one back. */
static bool HasRidesBothWays(const Peep &peep, TileIndex tile)
{
	const TownID town = PeepHomeTown(peep);
	const CargoType cargo = PeepCargo();
	return FindRide(town, cargo, peep.home, tile).has_value() && FindRide(town, cargo, tile, peep.home).has_value();
}

/** Whether one of @p job_stations near a workplace sits in the reach group of one of @p home_stations. A station covering both ends offers no ride, so the job needs one of its own. */
static bool StationsJoined(std::span<const Station *const> job_stations, std::span<const Station *const> home_stations)
{
	for (const Station *job_station : job_stations) {
		const uint32_t group = ReachGroup(job_station->index);
		if (group == NO_REACH_GROUP) continue;
		for (const Station *home_station : home_stations) {
			if (home_station != job_station && ReachGroup(home_station->index) == group) return true;
		}
	}
	return false;
}

/** Whether the network joins a station near the workplace at @p tile to one of @p stations near home (#StationsJoined). */
static bool JobJoined(TileIndex tile, std::span<const Station *const> stations)
{
	static std::vector<const Station *> job_stations;
	CollectPeepStations(tile, PeepCargo(), true, job_stations);
	return StationsJoined(job_stations, stations);
}

/**
 * An industry, or with @p industries false a house or store, with an opening near a station the link graph joins to one of @p stations, or INVALID_TILE.
 * Links are enough, since the plan only routes passengers where peeps commute, except for an industry a peep that #Peep::checks_rides cannot ride to.
 * @param peep The peep looking for work.
 * @param stations Stations near its home that peeps get off at, from #CollectPeepStations.
 * @param industries Industries, else houses and stores.
 * @param rides_both_ways Whether every job needs a planned ride both ways, else only an industry's for a peep that checks rides.
 */
static TileIndex FindNetworkJob(const Peep &peep, std::span<const Station *const> stations, bool industries, bool rides_both_ways)
{
	const TileIndex home = peep.home;
	const bool needs_rides = rides_both_ways || (industries && peep.checks_rides);
	static std::vector<std::pair<size_t, size_t>> ranges;
	ranges.clear();
	size_t candidates = 0;
	const auto &group_jobs = industries ? _peep_world.group_industries : _peep_world.group_jobs;
	for (const Station *st : stations) {
		const uint32_t group = ReachGroup(st->index);
		if (group == NO_REACH_GROUP) continue;
		auto first = std::lower_bound(group_jobs.begin(), group_jobs.end(), std::make_pair(group, TileIndex{0}));
		auto last = std::lower_bound(first, group_jobs.end(), std::make_pair(group + 1, TileIndex{0}));
		const std::pair<size_t, size_t> range{first - group_jobs.begin(), last - group_jobs.begin()};
		if (range.first == range.second || std::ranges::find(ranges, range) != ranges.end()) continue;
		ranges.push_back(range);
		candidates += range.second - range.first;
	}
	if (candidates == 0) return INVALID_TILE;

	TileIndex best = INVALID_TILE;
	uint best_distance = UINT_MAX;
	for (uint pick = 0; pick < NETWORK_JOB_PICKS; pick++) {
		size_t roll = _peep_world.random.Next(static_cast<uint32_t>(candidates));
		auto range = ranges.begin();
		while (roll >= range->second - range->first) {
			roll -= range->second - range->first;
			++range;
		}
		const TileIndex tile = group_jobs[range->first + roll].second;
		if (!_peep_world.HasOpenJobAt(tile)) continue;
		const uint distance = DistanceManhattan(home, tile);
		if (distance < best_distance && JobJoined(tile, stations) && (!needs_rides || HasRidesBothWays(peep, tile)) && !ShiftsOutOfReach(peep, tile)) {
			best = tile;
			best_distance = distance;
		}
	}
	return best;
}

/**
 * An industry with an opening for @p peep, within a walk of home first, the way locals fill its jobs before commuters, or none. It leaves the stations
 * near home in @p stations once it looked beyond the walk, and a job there is a ride, since no industry with an opening lies within a walk.
 */
static JobFound FindIndustryJob(const Peep &peep, std::vector<const Station *> &stations, bool rides_both_ways = false)
{
	const PlaceWalk close_by = FindWalkingWorkplace(peep.home, true, true, peep.work);
	if (close_by.tile != INVALID_TILE) return {close_by.tile, close_by.halves};
	CollectPeepStations(peep.home, PeepCargo(), true, stations);
	return {FindNetworkJob(peep, stations, true, rides_both_ways), std::nullopt};
}

/** The nearest open jobs a car owner looks at, and those whose road it looks up in one morning. */
static constexpr size_t DRIVE_JOB_PICKS = 12;
static constexpr size_t DRIVE_JOB_ROADS = 3;

/**
 * A job @p index drives to, with a car of its own and nothing open by walk or line, or none. Of the #DRIVE_JOB_PICKS nearest, industries first, each
 * morning looks up the roads to the next #DRIVE_JOB_ROADS, so a job with no road to it never keeps the others from their turn.
 */
static TileIndex FindDriveJob(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	if (!OwnsPeepCar(index)) return INVALID_TILE;
	static std::vector<std::tuple<bool, uint, TileIndex>> open;
	open.clear();
	const TileArea home_box = GetWalkPlace(peep.home).box;
	for (const bool industries : {true, false}) {
		const auto &blocks = industries ? _peep_world.industry_blocks : _peep_world.workplace_blocks;
		ForWalkBlockTiles(blocks, industries, home_box, PEEP_CAR_REACH_TILES, [&](TileIndex tile) {
			const uint distance = DistanceManhattan(peep.home, tile);
			if (tile != peep.work && distance <= PEEP_CAR_REACH_TILES && _peep_world.HasOpenJobAt(tile)) open.emplace_back(!industries, distance, tile);
			return false;
		});
	}
	const size_t picks = std::min(open.size(), DRIVE_JOB_PICKS);
	if (picks == 0) return INVALID_TILE;
	std::ranges::partial_sort(open, open.begin() + picks);
	const size_t first = PeepToday() * DRIVE_JOB_ROADS % picks;
	for (size_t i = 0; i < std::min(picks, DRIVE_JOB_ROADS); i++) {
		const TileIndex tile = std::get<TileIndex>(open[(first + i) % picks]);
		if (FindCarWay(index, peep.home, tile, std::nullopt).has_value()) return tile;
	}
	return INVALID_TILE;
}

/**
 * Look for a job, an industry's before a house's or a store's, since only industries that make cargo need workers to work. A worker who looks for
 * another keeps its job until it finds one, and never takes the same again. With @p rides_both_ways, a job beyond walking range needs a planned ride
 * both ways, so a worker who leaves a job it cannot reach never takes another of the same kind.
 */
static bool TakeJob(uint32_t index, bool rides_both_ways = false)
{
	static std::vector<const Station *> stations;
	Peep &peep = _peep_world.peeps[index];
	JobFound job = FindIndustryJob(peep, stations, rides_both_ways);
	if (job.tile == peep.work) job = {};
	if (job.tile != INVALID_TILE) {
		_peep_trip_stats.industry_hires++;
	} else {
		/* The industry search beyond walking range left the stations near home. */
		const PlaceWalk close_by = FindWalkingWorkplace(peep.home, true, false, peep.work);
		job = close_by.tile != INVALID_TILE ? JobFound{close_by.tile, close_by.halves} : JobFound{FindNetworkJob(peep, stations, false, rides_both_ways), std::nullopt};
		if (job.tile == INVALID_TILE) job.tile = FindDriveJob(index);
		if (job.tile == INVALID_TILE || job.tile == peep.work) return false;
	}
	LoseJob(index);
	PeepBuilding &workplace = _peep_world.buildings.find(job.tile)->second;
	AssignJob(index, job.tile, workplace, DrawNightShift(workplace));
	KeepCommute(peep, job.walk);
	return true;
}

/** Move the day worker @p index from its house or store job to the industry job @p job. */
static void SwitchToIndustry(uint32_t index, const JobFound &job)
{
	Peep &peep = _peep_world.peeps[index];
	LoseJob(index);
	AssignJob(index, job.tile, _peep_world.buildings.find(job.tile)->second, false);
	KeepCommute(peep, job.walk);
	peep.skipped_days = 0;
}

/** Now and then a day worker with a house or store job moves to an open industry job in reach, so a new line draws workers from towns already at work. */
static void MaybeSwitchToIndustry(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	if (peep.night_shift || IsIndustryJob(peep.work) || IsPeepCompanyWorkplace(peep.work)) return;
	if (_peep_world.random.Next(INDUSTRY_SWITCH_DAYS) != 0) return;
	static std::vector<const Station *> stations;
	const JobFound job = FindIndustryJob(peep, stations);
	if (job.tile == INVALID_TILE) return;
	SwitchToIndustry(index, job);
	_peep_trip_stats.industry_switches++;
}

/** Whether the residents of one home can take a job at a workplace, found for the first of them that asks: [0] for most, [1] for one that checks its rides. */
using HomeReach = std::array<std::optional<bool>, 2>;

/**
 * The nearest of the workplaces @p joined, which the network joins to a stop near home, with an opening for @p peep, or INVALID_TILE. Only an industry
 * needs rides for a peep that checks them. @p reach holds what the home's residents asked before, one entry a workplace.
 */
static TileIndex NearestOpening(const Peep &peep, std::span<const TileIndex> joined, bool industries, std::span<HomeReach> reach)
{
	TileIndex best = INVALID_TILE;
	uint best_distance = UINT_MAX;
	for (size_t i = 0; i < joined.size(); i++) {
		const TileIndex tile = joined[i];
		if (!_peep_world.HasOpenJobAt(tile)) continue;
		const uint distance = DistanceManhattan(peep.home, tile);
		if (distance >= best_distance) continue;
		std::optional<bool> &in_reach = reach[i][peep.checks_rides ? 1 : 0];
		if (!in_reach.has_value()) {
			const bool has_rides = !industries || !peep.checks_rides || HasRidesBothWays(peep, tile);
			in_reach = has_rides && !ShiftsOutOfReach(peep, tile);
		}
		if (!*in_reach) continue;
		best = tile;
		best_distance = distance;
	}
	return best;
}

/** Whether @p peep is away on a trip, set to leave for one, or booked on a van round, which a new job waits out. */
static bool OnTrip(const Peep &peep)
{
	return peep.purpose == PeepPurpose::Tour || peep.purpose == PeepPurpose::Family || peep.purpose == PeepPurpose::Van || peep.purpose == PeepPurpose::Platform;
}

/**
 * Send @p index, just hired by #HireFromHomes, to its new job. At home before #RETRY_LATEST_MINUTE on a day it works, it looks for its way there within
 * #SAME_DAY_START_MINUTES and then hourly, as a commuter whose morning found no ride does, since the plan routes a new line about a peep hour after it
 * starts. Else a peep due to set off for work goes at its next departure, and so does a roster worker whose duty comes before the outing it planned. One
 * out or with other plans keeps them, since its way home plans the next departure.
 */
void StartNewJob(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	if (peep.state != PeepState::Home || OnTrip(peep)) return;
	const uint64_t today = PeepToday();
	const uint minute = PeepClockMinute();
	/* A roster worker keeps to its duties, so it only plans its way to the next. */
	const bool works_today = !IsPeepRosterWorker(peep) && !peep.night_shift && PeepBusyOn(peep, today) && !HolidayOn(index, today);
	if (works_today && minute >= DEPART_EARLIEST_MINUTE && minute < RETRY_LATEST_MINUTE) {
		UnlinkFromWheel(index);
		peep.purpose = PeepPurpose::Retry;
		peep.target = INVALID_TILE;
		WakeAfter(index, _peep_world.random.Next(SAME_DAY_START_MINUTES * PEEP_TICKS_PER_MINUTE));
		_peep_trip_stats.online_same_day++;
		return;
	}
	if (peep.purpose != PeepPurpose::Work && peep.purpose != PeepPurpose::Retry) {
		if (!IsPeepRosterWorker(peep)) return;
		const std::optional<PeepDutyTime> duty = NextPeepDuty(index, _scaled_tick_counter);
		/* Only a driver goes to a duty already under way, as DepartForDuty has it. */
		const bool missed = duty.has_value() && duty->start < _scaled_tick_counter && !peep.driver;
		if (!duty.has_value() || missed || !DutyBeforeOuting(index, *duty)) return;
	}
	/* A morning miss counts in the town figures when its retries give up, which they now never do. */
	if (peep.purpose == PeepPurpose::Retry) NoteTownTrip(index, false);
	UnlinkFromWheel(index);
	peep.purpose = PeepPurpose::Work;
	peep.target = INVALID_TILE;
	WakeAt(index, NextDeparture(peep, _scaled_tick_counter));
}

/**
 * Hire at once into the industries @p openings, sorted, each with an opening, from @p homes in their order: job seekers first, then day workers at home
 * with a house or store job, never company staff, until the openings are filled (DESIGN.md Jobs found online). Each takes the job its morning look would, so a walk
 * can take it to a workplace outside @p openings. With @p company the openings are company sites, which hire job seekers only, and a seeker with no
 * industry in a walk takes the house, store or company job it walks to first (DESIGN.md Company jobs, At once).
 */
static void HireFromHomes(std::span<const TileIndex> openings, std::span<const TileIndex> homes, bool company = false)
{
	uint open_jobs = 0;
	const CargoType cargo = PeepCargo();
	/* Each opening's stops, looked up once for every home. */
	std::vector<std::vector<const Station *>> opening_stations(openings.size());
	for (size_t i = 0; i < openings.size(); i++) {
		const PeepBuilding &workplace = _peep_world.buildings.find(openings[i])->second;
		open_jobs += workplace.OpenJobs();
		CollectPeepStations(openings[i], cargo, true, opening_stations[i]);
	}
	if (open_jobs == 0) return;

	static std::vector<const Station *> home_stations;
	static std::vector<TileIndex> joined;
	static std::vector<HomeReach> reach;
	auto hire = [&](bool seekers) {
		auto wanted = [seekers](const Peep &peep) {
			/* A stranded peep can reach neither home nor the job, and will hold it unworked for days. */
			if (OnTrip(peep) || peep.state == PeepState::Stranded) return false;
			if (seekers) return peep.work == INVALID_TILE && peep.seeks_work;
			return peep.state == PeepState::Home && !peep.night_shift && peep.work != INVALID_TILE && !IsIndustryJob(peep.work) && !IsPeepCompanyWorkplace(peep.work);
		};
		for (const TileIndex home : homes) {
			const auto building = _peep_world.buildings.find(home);
			if (building == _peep_world.buildings.end()) continue;
			/* Most homes have nobody to hire, and looking up their stops costs far more than walking their residents. */
			bool any_wanted = false;
			for (uint32_t index = building->second.first_resident; index != PEEP_NONE && !any_wanted; index = _peep_world.peeps[index].next_resident) {
				any_wanted = wanted(_peep_world.peeps[index]);
			}
			if (!any_wanted) continue;
			CollectPeepStations(home, cargo, true, home_stations);
			joined.clear();
			for (size_t i = 0; i < openings.size(); i++) {
				if (StationsJoined(opening_stations[i], home_stations)) joined.push_back(openings[i]);
			}
			reach.assign(joined.size(), {});
			/* Hiring only fills jobs, so once no workplace within a walk of this home has an opening, none opens for its later residents. */
			bool walk_open = true;
			bool site_walk_open = company;
			for (const uint32_t index : ListMembers(building->second.first_resident, &Peep::next_resident)) {
				const Peep &peep = _peep_world.peeps[index];
				if (!wanted(peep)) continue;
				JobFound job{};
				if (walk_open) {
					const PlaceWalk close_by = FindWalkingWorkplace(home, true, true, peep.work);
					walk_open = close_by.tile != INVALID_TILE;
					if (walk_open) job = {close_by.tile, close_by.halves};
				}
				if (job.tile == INVALID_TILE && site_walk_open) {
					const PlaceWalk close_by = FindWalkingWorkplace(home, true, false, peep.work);
					site_walk_open = close_by.tile != INVALID_TILE;
					if (site_walk_open) job = {close_by.tile, close_by.halves};
				}
				if (job.tile == INVALID_TILE) job.tile = NearestOpening(peep, joined, !company, reach);
				if (job.tile == INVALID_TILE) continue;
				if (seekers) {
					PeepBuilding &workplace = _peep_world.buildings.find(job.tile)->second;
					AssignJob(index, job.tile, workplace, DrawNightShift(workplace));
					KeepCommute(_peep_world.peeps[index], job.walk);
					_peep_world.peeps[index].skipped_days = 0;
					_peep_trip_stats.online_hires++;
				} else {
					SwitchToIndustry(index, job);
					_peep_trip_stats.online_switches++;
				}
				StartNewJob(index);
				if (std::ranges::binary_search(openings, job.tile) && --open_jobs == 0) return false;
			}
		}
		return true;
	};
	if (hire(true) && !company) hire(false);
}

/** Add to @p homes the north tile of each house within the walk zone of @p station, with the half tiles of its shortest walk there. */
static void AddZoneHomes(StationID station, std::vector<std::pair<uint, TileIndex>> &homes)
{
	const WalkZone *zone = GetWalkZone(station);
	if (zone == nullptr) return;
	for (const TileIndex tile : zone->area) {
		const uint8_t halves = zone->HalvesTo(tile);
		if (halves == WALK_UNREACHED || !IsTileType(tile, TileType::House)) continue;
		HouseID house = GetHouseType(tile);
		homes.emplace_back(halves, tile + GetHouseNorthPart(house));
	}
}

/** Sort @p homes, (key, home) pairs, by key and keep each home once, at its least key, in @p order. */
static void OrderHomes(std::vector<std::pair<uint, TileIndex>> &homes, std::vector<TileIndex> &order)
{
	std::ranges::sort(homes, {}, [](const auto &home) { return std::make_pair(home.second, home.first); });
	homes.erase(std::ranges::unique(homes, {}, &std::pair<uint, TileIndex>::second).begin(), homes.end());
	std::ranges::sort(homes);
	order.clear();
	for (const auto &[key, home] : homes) order.push_back(home);
}

/**
 * The industries, in @p openings, and company sites, in @p sites, with an opening near a station of the reach groups of the stations @p linked, each
 * sorted, which a new link brings in reach.
 */
static void CollectGroupOpenings(std::span<const StationID> linked, std::vector<TileIndex> &openings, std::vector<TileIndex> &sites)
{
	static std::vector<uint32_t> groups;
	groups.clear();
	for (const StationID station : linked) {
		const uint32_t group = ReachGroup(station);
		if (group != NO_REACH_GROUP) groups.push_back(group);
	}
	std::ranges::sort(groups);
	groups.erase(std::ranges::unique(groups).begin(), groups.end());
	openings.clear();
	sites.clear();
	for (const uint32_t group : groups) {
		const auto [first, last] = std::ranges::equal_range(_peep_world.group_industries, group, {}, &std::pair<uint32_t, TileIndex>::first);
		for (auto it = first; it != last; ++it) {
			if (_peep_world.HasOpenJobAt(it->second)) openings.push_back(it->second);
		}
		const auto [jobs_first, jobs_last] = std::ranges::equal_range(_peep_world.group_jobs, group, {}, &std::pair<uint32_t, TileIndex>::first);
		for (auto it = jobs_first; it != jobs_last; ++it) {
			if (_peep_world.HasOpenJobAt(it->second) && IsPeepCompanyWorkplace(it->second)) sites.push_back(it->second);
		}
	}
	for (std::vector<TileIndex> *list : {&openings, &sites}) {
		std::ranges::sort(*list);
		list->erase(std::ranges::unique(*list).begin(), list->end());
	}
}

/**
 * Hire into the open industry jobs a new link brings in reach, then into its short company sites, from the homes within a walk of the stations @p linked,
 * those links join, nearest first, so a line fills its jobs the day it starts, not at the next morning looks.
 */
void HireNearNewLinks(std::span<const StationID> linked)
{
	static std::vector<TileIndex> openings;
	static std::vector<TileIndex> sites;
	CollectGroupOpenings(linked, openings, sites);
	if (openings.empty() && sites.empty()) return;
	static std::vector<std::pair<uint, TileIndex>> walks;
	walks.clear();
	for (const StationID station : linked) AddZoneHomes(station, walks);
	static std::vector<TileIndex> homes;
	OrderHomes(walks, homes);
	if (!openings.empty()) HireFromHomes(openings, homes);
	if (!sites.empty()) HireFromHomes(sites, homes, true);
}

/**
 * Homes the hire for new industries and grown company sites gathers from the stops of their reach groups, nearest stop first. A network can join most
 * towns of the map, and its far end takes the jobs left at its morning looks.
 */
static constexpr size_t NEW_INDUSTRY_HOMES = 4096;

/**
 * Hire into the open jobs of the platform crew at @p crew_tile from homes in reach of crew dock @p dock, as its job search cannot see a work tile at sea:
 * homes within a walk of the dock, nearest first, then those near a station the network joins to it. Adds each hire to @p hired.
 */
void HirePeepPlatformCrew(TileIndex crew_tile, StationID dock, std::vector<uint32_t> &hired)
{
	PeepBuilding &workplace = _peep_world.buildings.find(crew_tile)->second;
	static std::vector<std::pair<uint, TileIndex>> near;
	near.clear();
	AddZoneHomes(dock, near);
	/* The crew walk to the dock as to a job on land, so homes within a walk of its tiles count as an industry's do. */
	const TileIndex dock_tile = PeepCrewDockTile(Station::Get(dock));
	TileArea walk_range = Station::Get(dock)->ship_station;
	walk_range.Expand(PEEP_WALK_TILES);
	for (const TileIndex tile : walk_range) {
		if (!IsTileType(tile, TileType::House)) continue;
		HouseID house = GetHouseType(tile);
		const TileIndex home = tile + GetHouseNorthPart(house);
		near.emplace_back(DistanceManhattan(home, dock_tile) * 2, home);
	}
	const size_t walked = near.size();
	if (const uint32_t group = ReachGroup(dock); group != NO_REACH_GROUP) {
		for (const Station *st : Station::Iterate()) {
			if (near.size() >= NEW_INDUSTRY_HOMES) break;
			if (st->index != dock && ReachGroup(st->index) == group) AddZoneHomes(st->index, near);
		}
	}
	/* Homes a ride away come after every home a walk away. */
	for (size_t i = walked; i < near.size(); i++) near[i].first += UINT16_MAX;
	static std::vector<TileIndex> homes;
	OrderHomes(near, homes);
	/* Job seekers first, then day workers at home leave a house or store job for it, as for any industry (#HireFromHomes). */
	for (const bool seekers : {true, false}) {
		for (const TileIndex home : homes) {
			/* A house still being built has no building yet. */
			const auto building = _peep_world.buildings.find(home);
			if (building == _peep_world.buildings.end()) continue;
			/* By index, since a load links the residents differently (AGENTS.md Determinism). */
			std::vector<uint32_t> residents = ListMembers(building->second.first_resident, &Peep::next_resident);
			std::ranges::sort(residents);
			for (const uint32_t index : residents) {
				Peep &peep = _peep_world.peeps[index];
				if (OnTrip(peep) || peep.state == PeepState::Stranded) continue;
				if (seekers && (peep.work != INVALID_TILE || !peep.seeks_work)) continue;
				if (!seekers && (peep.state != PeepState::Home || peep.night_shift || peep.work == INVALID_TILE || IsIndustryJob(peep.work) ||
						IsPeepCompanyWorkplace(peep.work))) {
					continue;
				}
				/* Only someone with a way to the dock, as it will look for one each morning (#DepartForPlatform). */
				if (!WalksTo(home, dock_tile, nullptr, WalkTiles(peep)) && !FindRide(PeepHomeTown(peep), PeepCargo(), home, dock_tile).has_value()) continue;
				if (seekers) {
					_peep_trip_stats.online_hires++;
				} else {
					LoseJob(index);
					_peep_trip_stats.online_switches++;
				}
				AssignJob(index, crew_tile, workplace, false);
				peep.skipped_days = 0;
				hired.push_back(index);
				StartNewJob(index);
				if (workplace.OpenJobs() == 0) return;
			}
		}
	}
}

/**
 * Hire into the workplaces @p openings, sorted, each with an opening, from the homes @p near, within a walk of one, and those near the nearest stations of
 * the reach groups their stops are in, nearest first, up to #NEW_INDUSTRY_HOMES. With @p company the openings are company sites.
 */
static void HireNearOpenings(std::span<const TileIndex> openings, std::vector<std::pair<uint, TileIndex>> &near, bool company)
{
	static std::vector<const Station *> stops;
	static std::vector<uint32_t> groups;
	groups.clear();
	for (const TileIndex tile : openings) {
		CollectPeepStations(tile, PeepCargo(), true, stops);
		for (const Station *st : stops) {
			const uint32_t group = ReachGroup(st->index);
			if (group != NO_REACH_GROUP) groups.push_back(group);
		}
	}
	std::ranges::sort(groups);
	groups.erase(std::ranges::unique(groups).begin(), groups.end());
	static std::vector<std::pair<uint, StationID>> group_stations;
	group_stations.clear();
	if (!groups.empty()) {
		for (const Station *st : Station::Iterate()) {
			if (!std::ranges::binary_search(groups, ReachGroup(st->index))) continue;
			uint distance = UINT_MAX;
			for (const TileIndex opening : openings) distance = std::min(distance, DistanceManhattan(st->xy, opening));
			group_stations.emplace_back(distance, st->index);
		}
	}
	std::ranges::sort(group_stations);
	for (const auto &[distance, station] : group_stations) {
		if (near.size() >= NEW_INDUSTRY_HOMES) break;
		AddZoneHomes(station, near);
	}
	for (auto &[distance, home] : near) {
		distance = UINT_MAX;
		for (const TileIndex opening : openings) distance = std::min(distance, DistanceManhattan(home, opening));
	}
	static std::vector<TileIndex> homes;
	OrderHomes(near, homes);
	HireFromHomes(openings, homes, company);
}

/**
 * Hire into the industries built since the last link check (#PeepWorld::new_industries), from the homes within a walk of one and those near the nearest
 * stations of the reach groups its stops are in, nearest first, as a new link hires (#HireNearNewLinks).
 */
void HireForNewIndustries()
{
	std::vector<IndustryID> &built = _peep_world.new_industries;
	if (built.empty()) return;
	static std::vector<TileIndex> openings;
	static std::vector<std::pair<uint, TileIndex>> near;
	openings.clear();
	near.clear();
	for (const IndustryID id : built) {
		const PeepCrew *crew = PeepIndustryCrew(id);
		if (crew == nullptr || !_peep_world.HasOpenJobAt(crew->tile)) continue;
		openings.push_back(crew->tile);
		TileArea walk_range = Industry::Get(id)->location;
		walk_range.Expand(PEEP_WALK_TILES);
		for (const TileIndex tile : walk_range) {
			if (!IsTileType(tile, TileType::House)) continue;
			HouseID house = GetHouseType(tile);
			near.emplace_back(0, tile + GetHouseNorthPart(house));
		}
	}
	built.clear();
	std::ranges::sort(openings);
	openings.erase(std::ranges::unique(openings).begin(), openings.end());
	if (openings.empty()) return;
	HireNearOpenings(openings, near, false);
}

/** Hire job seekers into the company sites whose jobs grew or that opened since the last link check (#PeepWorld::company_hires), as a new industry hires. */
void HireForCompanySites()
{
	std::vector<TileIndex> &queued = _peep_world.company_hires;
	if (queued.empty()) return;
	static std::vector<TileIndex> openings;
	static std::vector<std::pair<uint, TileIndex>> near;
	openings.clear();
	near.clear();
	for (const TileIndex tile : queued) {
		if (_peep_world.HasOpenJobAt(tile)) openings.push_back(tile);
	}
	queued.clear();
	std::ranges::sort(openings);
	openings.erase(std::ranges::unique(openings).begin(), openings.end());
	if (openings.empty()) return;
	for (const TileIndex tile : openings) {
		TileArea walk_range = GetWalkPlace(tile).box;
		walk_range.Expand(PEEP_WALK_TILES);
		for (const TileIndex area_tile : walk_range) {
			if (!IsTileType(area_tile, TileType::House)) continue;
			HouseID house = GetHouseType(area_tile);
			near.emplace_back(0, area_tile + GetHouseNorthPart(house));
		}
	}
	HireNearOpenings(openings, near, true);
}

/** Whether the peep is on its way to a workplace that closed since it set off. */
static bool JobGone(const Peep &peep)
{
	if (peep.purpose != PeepPurpose::Work || peep.target == peep.home || peep.target == peep.work) return false;
	const PeepSeat *seat = FindPeepSeat(IndexOfPeep(peep));
	return seat == nullptr || seat->duty_place != peep.target;
}

/**
 * Whether the day worker @p peep eats lunch this shift: 1 shift in #LUNCH_EVERY_SHIFTS, and only with the chance of a resident being past its town's
 * founding size, as for an errand, since the rest draw their lunches off the shelves with no trip.
 */
static bool LunchToday(const Peep &peep)
{
	if (peep.night_shift || IsPeepRosterWorker(peep)) return false;
	const Town *town = Town::GetIfValid(PeepHomeTown(peep));
	if (town == nullptr || town->cache.population <= town->peep_founding) return false;
	if (_peep_world.random.Next(LUNCH_EVERY_SHIFTS) != 0) return false;
	return _peep_world.random.Next(town->cache.population) < town->cache.population - town->peep_founding;
}

/** A day shift without lunch: its 8 hours and the break. */
static uint DayShiftTicks()
{
	return SHIFT_TICKS + DAY_BREAK_TICKS + _peep_world.random.Next(DAY_BREAK_JITTER_TICKS);
}

/** A shift with lunch wakes for it 4 hours in, plus up to the break's jitter, so the lunches of one rush spread over the noon hours. */
static uint BeforeLunchTicks()
{
	return SHIFT_TICKS / 2 + _peep_world.random.Next(DAY_BREAK_JITTER_TICKS);
}

/** Count the roster worker @p index in for the duty in @p seat, on time or late. */
static void CountDutyArrival(uint32_t index, PeepSeat &seat)
{
	const ScaledTickCounter late = _scaled_tick_counter - std::min(_scaled_tick_counter, seat.duty_start);
	if (late == 0) {
		_peep_trip_stats.roster_on_time++;
	} else {
		_peep_trip_stats.roster_late++;
		_peep_trip_stats.roster_late_ticks += late;
	}
	if (_peep_world.peeps[index].driver) return;
	if (late <= VERY_LATE_TICKS) {
		seat.bad_shifts = 0;
		return;
	}
	_peep_trip_stats.roster_very_late++;
	seat.bad_shifts++;
}

static void StartShift(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	peep.state = PeepState::AtWork;
	peep.place = peep.work;
	peep.target = INVALID_TILE;
	EndStranding(index);
	/* A fish farm's crew counts its shift once its workboat drops it at the pens, and its shift ends when the boat brings it back. */
	if (IsPeepWorkboatJob(peep.work)) {
		WakeWorkboatShiftLater(index);
		return;
	}
	if (IsTileType(peep.work, TileType::Industry)) CountShift(peep);
	peep.starting = false;
	if (PeepSeat *seat = FindPeepSeat(index); seat != nullptr && seat->duty_end != 0) {
		/* A duty has no lunch, and ends at its set time however late its worker got in. */
		peep.place = seat->duty_place;
		CountDutyArrival(index, *seat);
		if (peep.driver) {
			if (seat->duty_vehicle != VehicleID::Invalid() && _scaled_tick_counter >= seat->duty_start + DRIVER_LATE_TICKS) {
				_peep_trip_stats.drivers_late_in++;
				Debug(misc, 3, "driver,late in,peep {},vehicle {},base {},{},home {},{},place {},{},minutes {}", index, seat->duty_vehicle, TileX(peep.work), TileY(peep.work),
						TileX(peep.home), TileY(peep.home), TileX(seat->duty_place), TileY(seat->duty_place), (_scaled_tick_counter - seat->duty_start) / PEEP_TICKS_PER_MINUTE);
			}
			/* One in early counts at the start (#DriverStaysOn wakes it then), so the duty its seat ended before stays counted until then. */
			if (seat->duty_place != INVALID_TILE && seat->duty_start <= _scaled_tick_counter && _scaled_tick_counter < seat->duty_end) seat->came_start = seat->duty_start;
			if (!DriverStaysOn(index)) WakeAfter(index, 1);
			return;
		}
		/* One in early counts at the start, so the duty its seat ended before stays counted until then. */
		if (_scaled_tick_counter < seat->duty_start) {
			WakeAt(index, seat->duty_start);
			return;
		}
		if (seat->duty_place != INVALID_TILE && _scaled_tick_counter < seat->duty_end) seat->came_start = seat->duty_start;
		WakeAt(index, std::max(seat->duty_end, _scaled_tick_counter + 1));
		return;
	}
	if (LunchToday(peep)) {
		peep.target = peep.work;
		WakeAfter(index, BeforeLunchTicks());
		return;
	}
	WakeAfter(index, peep.night_shift ? SHIFT_TICKS + _peep_world.random.Next(SHIFT_JITTER_TICKS) : DayShiftTicks());
}

static void Walk(uint32_t index, TileIndex from, const Station *at = nullptr, std::optional<uint> halves = std::nullopt, TileIndex walk_to = INVALID_TILE);

void WalkPeepTo(uint32_t index, TileIndex from)
{
	Walk(index, from);
}

/** Count a whole lunch @p index missed, for want of stock at @p place, the eatery it would have walked to. */
static void MissLunch(uint32_t index, TileIndex place)
{
	PeepTripStats::LunchStats &stats = _peep_trip_stats.lunches;
	stats.missed++;
	if (IsIndustryJob(_peep_world.peeps[index].work)) stats.crew_missed++;
	LoseHappiness(_peep_world.peeps[index], HAPPINESS_MISSED_WISH);
	NoteLunch(index, PEEP_MEAL_FOODS, PlaceTown(place), place);
}

/**
 * Count a meal @p index ate at @p place, full when it was served every ware on the menu, else short of the rest.
 * @param index The diner.
 * @param place The eatery.
 * @param menu The wares the eatery serves.
 * @param served The wares it served a whole portion of.
 * @param stats The lunch or bar counts.
 */
template <typename Tstats>
static void CountMeal(uint32_t index, TileIndex place, PeepWares menu, PeepWares served, Tstats &stats)
{
	PeepWares missing = menu;
	missing.Reset(served);
	if (missing.None()) {
		stats.full++;
	} else {
		stats.some++;
		LoseHappiness(_peep_world.peeps[index], HAPPINESS_MISSED_WISH);
	}
	NoteLunch(index, missing.Count(), PlaceTown(place), place);
}

/** Serve @p index lunch at @p place and count it, a whole meal missed where @p place has gone or sold out. Leftovers short of a portion still make a meal. */
static void ServeLunch(uint32_t index, TileIndex place)
{
	PeepTripStats::LunchStats &stats = _peep_trip_stats.lunches;
	PeepWares served;
	uint64_t taken;
	const PeepWares menu = ServeMeal(place, served, taken);
	if (taken == 0) {
		MissLunch(index, place);
		return;
	}
	stats.taken += taken;
	_peep_trip_stats.town_food[PeepHomeTown(_peep_world.peeps[index])][2] += taken;
	CountMeal(index, place, menu, served, stats);
}

/**
 * Lunch at the middle of @p index's shift: a walk to the nearest café, restaurant or village shop with stock within a walk of the job, and back. When
 * the job is itself such a place, the worker eats there. With none in walk the worker brought lunch from home, which counts nothing. With one in walk but none stocked, the
 * whole meal misses, named by the nearest one's town. Lunch at work takes the break, a walk out takes its own time.
 */
static void EatLunch(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	peep.target = INVALID_TILE;
	GroceryWalk any;
	GroceryWalk stocked;
	FindWalkEateries(peep.work, PEEP_WALK_TILES, any, stocked);
	PeepTripStats::LunchStats &stats = _peep_trip_stats.lunches;
	const bool crew = IsIndustryJob(peep.work);
	if (stocked.tile != INVALID_TILE && stocked.tile != peep.work) {
		stats.walked++;
		_peep_trip_stats.walked++;
		peep.purpose = PeepPurpose::Lunch;
		peep.target = stocked.tile;
		Walk(index, peep.work, nullptr, stocked.halves);
		return;
	}
	WakeAfter(index, SHIFT_TICKS / 2 + DAY_BREAK_TICKS);
	if (stocked.tile != INVALID_TILE) {
		ServeLunch(index, stocked.tile);
		return;
	}
	if (any.tile == INVALID_TILE) {
		stats.brought++;
		if (crew) stats.crew_brought++;
		return;
	}
	MissLunch(index, any.tile);
}

/** A worker out for lunch eats at its target and sits a while, or back at work takes up the shift's second half. */
static void ArriveForLunch(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	if (peep.target == peep.work) {
		peep.state = PeepState::AtWork;
		peep.place = peep.work;
		peep.target = INVALID_TILE;
		peep.purpose = PeepPurpose::Work;
		WakeAfter(index, SHIFT_TICKS / 2);
		return;
	}
	ServeLunch(index, peep.target);
	peep.state = PeepState::Visiting;
	peep.place = peep.target;
	peep.target = INVALID_TILE;
	WakeAfter(index, LUNCH_VISIT_TICKS + _peep_world.random.Next(LUNCH_VISIT_JITTER_TICKS));
	NoteWalkerSit(index, peep.place);
}

/** Count a whole bar meal @p index missed, for want of stock at @p place, the eatery it would have walked to. */
static void MissBar(uint32_t index, TileIndex place)
{
	_peep_trip_stats.bar[PeepBarIsTapas(_scaled_tick_counter)].missed++;
	LoseHappiness(_peep_world.peeps[index], HAPPINESS_MISSED_WISH);
	NoteLunch(index, PEEP_MEAL_FOODS, PlaceTown(place), place);
}

static void ArriveHome(uint32_t index);

/**
 * Set off for breakfast or tapas at the café, restaurant or village shop with stock nearest home by a walk. With none in walk the retiree eats at
 * home, which counts nothing. With one in walk but none stocked, the whole meal misses, as a lunch does.
 */
static void GoBar(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	GroceryWalk any;
	GroceryWalk stocked;
	FindWalkEateries(peep.home, PEEP_WALK_TILES, any, stocked);
	PeepTripStats::BarStats &stats = _peep_trip_stats.bar[PeepBarIsTapas(_scaled_tick_counter)];
	if (stocked.tile != INVALID_TILE) {
		stats.walked++;
		_peep_trip_stats.walked++;
		peep.target = stocked.tile;
		Walk(index, peep.home, nullptr, stocked.halves);
		return;
	}
	if (any.tile == INVALID_TILE) {
		stats.at_home++;
	} else {
		MissBar(index, any.tile);
	}
	ArriveHome(index);
}

static void HeadHome(uint32_t index, TileIndex from, const Station *at);

/** A retiree at the bar eats and sits a while, or heads home at once where the eatery closed or ran out since it set off, a whole meal missed. Leftovers short of a portion still make a meal. */
static void SitAtBar(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	const TileIndex place = peep.target;
	const bool tapas = PeepBarIsTapas(_scaled_tick_counter);
	PeepTripStats::BarStats &stats = _peep_trip_stats.bar[tapas];
	PeepWares served;
	uint64_t taken;
	const PeepWares menu = ServeMeal(place, served, taken);
	_peep_trip_stats.bar_taken += taken;
	_peep_trip_stats.town_food[PeepHomeTown(peep)][2] += taken;
	if (taken == 0) {
		MissBar(index, place);
		HeadHome(index, place, nullptr);
		return;
	}
	CountMeal(index, place, menu, served, stats);
	peep.state = PeepState::Visiting;
	peep.place = place;
	peep.target = INVALID_TILE;
	if (tapas) {
		WakeAfter(index, TAPAS_STAY_TICKS + _peep_world.random.Next(TAPAS_STAY_JITTER_TICKS));
	} else {
		WakeAfter(index, BREAKFAST_STAY_TICKS + _peep_world.random.Next(BREAKFAST_STAY_JITTER_TICKS));
	}
	NoteWalkerSit(index, place);
}

/** Whether @p index is out on a day trip to another town, to see it or family, with no bed there. */
static bool OnDayTrip(uint32_t index)
{
	return _peep_world.peeps[index].purpose == PeepPurpose::Tour && !_peep_world.stays.contains(index);
}

/** Whether day-tripper @p index at @p place is in another town on that town's festival day. With @p centre, also at its centre in the evening. */
static bool InFestivalTownOnDayTrip(uint32_t index, TileIndex place, bool centre)
{
	if (!OnDayTrip(index)) return false;
	const Town *town = Town::GetIfValid(PlaceTown(place));
	if (town == nullptr || town->index == PeepHomeTown(_peep_world.peeps[index]) || !IsPeepFestivalDay(town->index, PeepToday())) return false;
	return !centre || (town->xy == place && PeepClockMinute() >= FESTIVAL_EVENING_MINUTE);
}

/** A day-tripper's way home from a festival crowd: a walk home, else a walk to a stop and the ride home from there. */
struct CrowdWayHome {
	uint64_t ticks = 0;               ///< The walk and the ride.
	const Station *stop = nullptr;    ///< Where the ride boards, nullptr for a walk home.
	TileIndex walk_to = INVALID_TILE; ///< The stop's tile the walk ends on.
	uint halves = 0;                  ///< The walk's half tiles.
};

/**
 * Day-tripper @p index's way home from the crowd at the centre of @p town: a walk home, else a walk back to the stop it got off at and its ride
 * home, else the same from the stop nearest by walk with a ride home (DESIGN.md Town festivals). Nothing when it has none of these.
 */
static std::optional<CrowdWayHome> FindCrowdWayHome(uint32_t index, const Town *town)
{
	const Peep &peep = _peep_world.peeps[index];
	if (const std::optional<uint> walk = PlaceWalkHalves(WalkPairSite::Festival, town->xy, peep.home, PEEP_WALK_TILES); walk.has_value()) {
		return CrowdWayHome{HalvesWalkTicks(*walk), nullptr, INVALID_TILE, *walk};
	}
	const CargoType cargo = PeepCargo();
	if (cargo == INVALID_CARGO) return std::nullopt;
	const auto walk_to_stop = [&](const Station *stop) -> std::optional<CrowdWayHome> {
		const TileIndex walk_to = StationWalkTile(stop);
		const std::optional<uint> halves = PlaceWalkHalves(WalkPairSite::Festival, town->xy, walk_to, PEEP_WALK_TILES);
		if (!halves.has_value()) return std::nullopt;
		return CrowdWayHome{HalvesWalkTicks(*halves), stop, walk_to, *halves};
	};
	/* Board takes only a ride that boards at the stop the peep walked to. */
	const auto ride_home = [&](CrowdWayHome way) -> std::optional<CrowdWayHome> {
		const std::optional<PeepRide> ride = FindRide(PeepHomeTown(peep), cargo, way.stop->xy, peep.home, way.stop);
		if (!ride.has_value() || ride->board != way.stop) return std::nullopt;
		way.ticks += LegTicks(cargo, *ride);
		return way;
	};
	const Station *arrival = Station::GetIfValid(peep.board_at);
	if (arrival != nullptr && IsPeepStation(arrival, cargo, false)) {
		const std::optional<CrowdWayHome> walk = walk_to_stop(arrival);
		const std::optional<CrowdWayHome> way = walk.has_value() ? ride_home(*walk) : std::nullopt;
		if (way.has_value()) return way;
	}
	static std::vector<CrowdWayHome> walks;
	walks.clear();
	ForAllStationsRadius(town->xy, PEEP_WALK_TILES, [&](const Station *st) {
		if (st == arrival || !IsPeepStation(st, cargo, false)) return;
		if (const std::optional<CrowdWayHome> walk = walk_to_stop(st); walk.has_value()) walks.push_back(*walk);
	});
	/* The tree's order differs on a joining client, so the stops sort by walk, then index. */
	std::ranges::sort(walks, {}, [](const CrowdWayHome &walk) { return std::make_pair(walk.halves, walk.stop->index); });
	for (const CrowdWayHome &walk : walks) {
		if (const std::optional<CrowdWayHome> way = ride_home(walk); way.has_value()) return way;
	}
	return std::nullopt;
}

/**
 * The latest tick day-tripper @p index can leave the festival crowd at the centre of @p town and still be home by its home time with #HOME_MARGIN_TICKS
 * to spare by #FindCrowdWayHome's way, and never after the crowd's end. Nothing without a way home from the centre.
 */
static std::optional<ScaledTickCounter> DayTripCrowdLeave(uint32_t index, const Town *town)
{
	const Peep &peep = _peep_world.peeps[index];
	const ScaledTickCounter crowd_end = _scaled_tick_counter - _scaled_tick_counter % PEEP_TICKS_PER_DAY + FESTIVAL_EVENING_END_MINUTE * PEEP_TICKS_PER_MINUTE;
	const std::optional<CrowdWayHome> way = FindCrowdWayHome(index, town);
	if (!way.has_value()) return std::nullopt;
	const uint home_left = TicksUntilHomeTime(peep, _scaled_tick_counter);
	if (home_left == UINT_MAX) return crowd_end;
	const uint64_t needed = way->ticks + HOME_MARGIN_TICKS;
	if (home_left <= needed) return std::nullopt;
	return std::min(crowd_end, _scaled_tick_counter + home_left - needed);
}

/**
 * Ticks until day-tripper @p index at its place heads for the festival crowd of the town it is in, in the evening guests wake for, or nothing when
 * it goes home after its visit as on other days: no festival there today, no walk to the centre, or a way home that leaves too little of the evening.
 */
static std::optional<uint> DayTripEveningWait(uint32_t index)
{
	if (!OnDayTrip(index)) return std::nullopt;
	const Peep &peep = _peep_world.peeps[index];
	const Town *town = Town::GetIfValid(PlaceTown(peep.place));
	if (town == nullptr || town->index == PeepHomeTown(peep) || !IsPeepFestivalDay(town->index, PeepToday())) return std::nullopt;
	const std::optional<uint> walk = town->xy == peep.place ? 0 : PlaceWalkHalves(WalkPairSite::Festival, peep.place, town->xy, PEEP_WALK_TILES);
	if (!walk.has_value()) return std::nullopt;
	const std::optional<ScaledTickCounter> leave = DayTripCrowdLeave(index, town);
	if (!leave.has_value()) return std::nullopt;
	const ScaledTickCounter evening = _scaled_tick_counter - _scaled_tick_counter % PEEP_TICKS_PER_DAY + FESTIVAL_EVENING_MINUTE * PEEP_TICKS_PER_MINUTE;
	const ScaledTickCounter earliest = std::max<ScaledTickCounter>(evening, _scaled_tick_counter + MIN_VISIT_TICKS);
	const ScaledTickCounter latest = earliest + HalvesWalkTicks(*walk) + FESTIVAL_DAY_TRIP_MIN_CROWD_TICKS;
	if (latest > *leave) return std::nullopt;
	const uint64_t spread = std::min<uint64_t>(FESTIVAL_GUEST_WINDOW_MINUTES * PEEP_TICKS_PER_MINUTE, *leave - latest + 1);
	return static_cast<uint>(earliest - _scaled_tick_counter + _peep_world.random.Next(static_cast<uint32_t>(spread)));
}

static void StartVisit(uint32_t index);

/**
 * Send day-tripper @p index from its place to the festival crowd of the town it is in, or into it at a stop on the centre, while the evening runs and
 * its way home leaves it time there.
 */
static bool JoinEveningCrowd(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	if (!OnDayTrip(index)) return false;
	const TownID town = PlaceTown(peep.place);
	if (town == PeepHomeTown(peep)) return false;
	const PlaceWalk festival = FestivalWalk(town, peep.place);
	if (festival.tile == INVALID_TILE) return false;
	const std::optional<ScaledTickCounter> leave = DayTripCrowdLeave(index, Town::Get(town));
	if (!leave.has_value() || _scaled_tick_counter + HalvesWalkTicks(festival.halves) + FESTIVAL_DAY_TRIP_MIN_CROWD_TICKS > *leave) return false;
	_peep_trip_stats.festival_day_trippers++;
	peep.target = festival.tile;
	if (festival.tile == peep.place) {
		StartVisit(index);
		return true;
	}
	_peep_trip_stats.walked++;
	Walk(index, peep.place, nullptr, festival.halves);
	return true;
}

/** Whether @p index stays in the festival crowd at its place: a stroller, a guest staying in the town, or a day-tripper, never a rider who lives there. */
static bool JoinsFestivalCrowd(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	if (!IsFestivalCrowdPlace(peep.place)) return false;
	if (peep.purpose == PeepPurpose::Stroll) return true;
	if (OnDayTrip(index)) return PlaceTown(peep.place) != PeepHomeTown(peep);
	const auto stay = _peep_world.stays.find(index);
	return stay != _peep_world.stays.end() && stay->second.town == PlaceTown(peep.place);
}

static void StartVisit(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	peep.state = PeepState::Visiting;
	peep.place = peep.target;
	peep.target = INVALID_TILE;
	EndStranding(index);
	const TileIndex base = PeepBase(index);
	/* A guest's outings from its bed are as long as anyone's. */
	const bool sightseeing = peep.purpose == PeepPurpose::Tour && base == peep.home;
	const bool festival = JoinsFestivalCrowd(index);
	uint visit;
	if (festival) {
		_peep_trip_stats.festival_arrivals++;
		const uint minute = PeepClockMinute();
		uint64_t until_leave = (FESTIVAL_EVENING_END_MINUTE - minute) * PEEP_TICKS_PER_MINUTE;
		if (OnDayTrip(index)) {
			const std::optional<ScaledTickCounter> leave = DayTripCrowdLeave(index, Town::Get(PlaceTown(peep.place)));
			const uint64_t leave_in = leave.has_value() && *leave > _scaled_tick_counter ? *leave - _scaled_tick_counter : 0;
			until_leave = std::min(until_leave, leave_in);
		}
		/* Without this, day-trippers sharing a home time and a way home leave on one tick and walk as one figure. */
		const uint leave_early = _peep_world.random.Next(FESTIVAL_LEAVE_JITTER_TICKS);
		visit = static_cast<uint>(std::max<uint64_t>(MIN_VISIT_TICKS, until_leave > leave_early ? until_leave - leave_early : 0));
	} else if (IsShopping(peep.purpose)) {
		visit = SHOP_VISIT_TICKS + _peep_world.random.Next(SHOP_VISIT_JITTER_TICKS);
	} else if (peep.purpose == PeepPurpose::Stroll && IsParkTile(peep.place)) {
		peep.happiness = static_cast<uint8_t>(std::min<uint>(peep.happiness + HAPPINESS_PARK, UINT8_MAX));
		visit = PARK_STAY_TICKS + _peep_world.random.Next(PARK_STAY_JITTER_TICKS);
	} else if (peep.purpose == PeepPurpose::Stroll) {
		visit = 1 + _peep_world.random.Next(BLOCK_TURN_TICKS);
	} else if (sightseeing) {
		visit = TOUR_VISIT_TICKS + _peep_world.random.Next(TOUR_VISIT_JITTER_TICKS);
		if (InFestivalTownOnDayTrip(index, peep.place, false)) _peep_trip_stats.festival_day_trip_visits++;
		/* On a festival day a day-tripper whose way home allows it stays on for the evening crowd (DESIGN.md Town festivals). */
		if (const std::optional<uint> wait = DayTripEveningWait(index); wait.has_value()) {
			_peep_trip_stats.festival_day_trip_evenings++;
			visit = *wait;
		}
	} else {
		visit = VISIT_TICKS + _peep_world.random.Next(VISIT_JITTER_TICKS);
	}
	/* A ride out was only taken with time for the whole visit. A late walk out is cut short instead. */
	const uint ticks_left = TicksUntilHomeTime(peep, _scaled_tick_counter);
	/* With time left for the longest walk back and margin, no walk can cut the visit. Only late visits look it up. */
	const uint margin_longest = HalvesWalkTicks(2 * WalkTiles(peep)) + HOME_MARGIN_TICKS;
	const bool late = ticks_left < visit + margin_longest;
	const std::optional<uint> walk_back = late ? PlaceWalkHalves(WalkPairSite::VisitBack, peep.place, base, WalkTiles(peep)) : std::nullopt;
	if (walk_back.has_value()) {
		const uint margin = HalvesWalkTicks(*walk_back) + _peep_world.random.Next(HOME_MARGIN_TICKS);
		visit = std::max(MIN_VISIT_TICKS, std::min(visit, ticks_left > margin ? ticks_left - margin : 0));
	}
	/* A roster worker's home time already leaves the way home and to its next duty, so it leaves by then whatever way it came. */
	if (IsPeepRosterWorker(peep)) visit = std::max(MIN_VISIT_TICKS, std::min(visit, ticks_left));
	WakeAfter(index, visit);
	if (festival) NoteWalkerSit(index, peep.place);
}

/**
 * The errand a resident makes on the peep day @p count days after its index's day 0: a clinic visit one day in #PEEP_CLINIC_EVERY_DAYS, a goods trip one in
 * #PEEP_GOODS_EVERY_DAYS, food shopping one in #PEEP_SHOP_EVERY_DAYS and a meal out about one in #PEEP_MEAL_EVERY_DAYS. An errand on a rarer one's day moves
 * to the next day, and one that needs to move twice is dropped. A meal takes only a day the others leave free, so it never thins food shopping.
 */
static std::optional<PeepPurpose> ErrandOnDay(uint64_t count)
{
	/* Due one day in 8, a meal falls on a free day about one in 9.6, near #PEEP_MEAL_EVERY_DAYS (DESIGN.md Town needs: meals out). */
	static constexpr uint MEAL_DUE_EVERY_DAYS = 8;
	const auto due = [](uint64_t n, uint every, auto taken) { return !taken(n) && (n % every == 0 || (n > 0 && (n - 1) % every == 0 && taken(n - 1))); };
	const auto clinic = [](uint64_t n) { return n % PEEP_CLINIC_EVERY_DAYS == 0; };
	const auto goods = [&](uint64_t n) { return due(n, PEEP_GOODS_EVERY_DAYS, clinic); };
	const auto shop = [&](uint64_t n) { return due(n, PEEP_SHOP_EVERY_DAYS, [&](uint64_t m) { return clinic(m) || goods(m); }); };
	const auto meal = [&](uint64_t n) { return due(n, MEAL_DUE_EVERY_DAYS, [&](uint64_t m) { return clinic(m) || goods(m) || shop(m); }); };
	if (clinic(count)) return PeepPurpose::Clinic;
	if (goods(count)) return PeepPurpose::Goods;
	if (shop(count)) return PeepPurpose::Shop;
	if (meal(count)) return PeepPurpose::Meal;
	return std::nullopt;
}

/**
 * The errand @p index makes today, if any (#ErrandOnDay). Only residents above their town's founding size shop on trips, since the rest draw their use
 * off the shelves, so a resident makes one with the chance of a resident being one of them. The record stays as it is and nothing is saved.
 */
static std::optional<PeepPurpose> ErrandToday(uint32_t index)
{
	const Town *town = Town::GetIfValid(PeepHomeTown(_peep_world.peeps[index]));
	if (town == nullptr || town->cache.population <= town->peep_founding) return std::nullopt;
	const std::optional<PeepPurpose> errand = ErrandOnDay(index + PeepToday());
	if (!errand.has_value()) return std::nullopt;
	if (_peep_world.random.Next(town->cache.population) >= town->cache.population - town->peep_founding) return std::nullopt;
	return errand;
}

/**
 * Plan a stroll for @p index at a time in today's window from @p earliest_minute lasting @p window_minutes, before @p departure: a dog's walk for a
 * dog owner, else with the chance #STROLL_PERCENT. Returns whether it planned one.
 */
static bool PlanStroll(uint32_t index, uint earliest_minute, uint window_minutes, ScaledTickCounter departure)
{
	Peep &peep = _peep_world.peeps[index];
	if (!KeepsToClock(peep)) return false;
	if (!PeepHasDog(index) && _peep_world.random.Next(100) >= STROLL_PERCENT) return false;
	/* Not the night workers' afternoon or the dogs' morning, which come home before the festival evening. */
	if (earliest_minute >= STROLL_DAY_EARLIEST_MINUTE && IsPeepFestivalDay(PeepHomeTown(peep), PeepToday())) {
		earliest_minute = FESTIVAL_EVENING_MINUTE;
		window_minutes = FESTIVAL_STROLL_WINDOW_MINUTES;
	}
	const std::optional<ScaledTickCounter> at = TimeInTodaysWindow(_scaled_tick_counter, earliest_minute, window_minutes);
	if (!at.has_value() || *at >= departure) return false;
	peep.purpose = PeepPurpose::Stroll;
	WakeAt(index, *at);
	return true;
}

/** Plan a worker's stroll home from the shift, in the afternoon after a night shift and in the evening after a day one. */
static bool PlanWorkerStroll(uint32_t index, ScaledTickCounter departure)
{
	const Peep &peep = _peep_world.peeps[index];
	const bool by_day = HomeFromWorkByDay(peep);
	const uint stroll_minute = by_day ? STROLL_AFTERNOON_EARLIEST_MINUTE : STROLL_EVENING_EARLIEST_MINUTE;
	const uint stroll_window = by_day ? STROLL_AFTERNOON_WINDOW_MINUTES : STROLL_EVENING_WINDOW_MINUTES;
	return PlanStroll(index, stroll_minute, stroll_window, departure);
}

/** Which of today's bar visits a retiree makes. */
struct BarDay {
	bool breakfast;
	std::optional<ScaledTickCounter> tapas; ///< When tapas is, at lunch or in the evening.
};

/** Today's bar visits of @p index, from a hash of the peep and the day, so the days spread over peeps and weeks and nothing is saved. */
static BarDay BarDayOf(uint32_t index)
{
	const uint64_t day = PeepToday();
	const uint64_t hash = PeepHash(index, day);
	BarDay bar{.breakfast = hash % BAR_WEEK_DAYS < BAR_BREAKFAST_DAYS, .tapas = std::nullopt};
	if ((hash >> 8) % BAR_TAPAS_EVERY_DAYS != 0) return bar;
	const bool evening = ((hash >> 16) & 1) != 0;
	const uint earliest_minute = evening ? TAPAS_EVENING_EARLIEST_MINUTE : TAPAS_LUNCH_EARLIEST_MINUTE;
	const uint window_minutes = evening ? TAPAS_EVENING_WINDOW_MINUTES : TAPAS_LUNCH_WINDOW_MINUTES;
	const uint minute = earliest_minute + static_cast<uint>((hash >> 24) % window_minutes);
	const uint spread = static_cast<uint>((hash >> 40) % PEEP_TICKS_PER_MINUTE);
	bar.tapas = day * PEEP_TICKS_PER_DAY + minute * PEEP_TICKS_PER_MINUTE + spread;
	return bar;
}

/** Plan breakfast at the bar for the retiree @p index on its breakfast days, in today's window. Returns whether it planned one. */
static bool PlanBreakfast(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	if (peep.Age() != PeepAge::Retired || !BarDayOf(index).breakfast) return false;
	const std::optional<ScaledTickCounter> at = TimeInTodaysWindow(_scaled_tick_counter, BREAKFAST_EARLIEST_MINUTE, BREAKFAST_WINDOW_MINUTES);
	if (!at.has_value()) return false;
	peep.purpose = PeepPurpose::Bar;
	WakeAt(index, *at);
	return true;
}

/** When the retiree @p index has tapas today, or nothing on a day without or for anyone else. */
static std::optional<ScaledTickCounter> TapasToday(uint32_t index)
{
	if (_peep_world.peeps[index].Age() != PeepAge::Retired) return std::nullopt;
	return BarDayOf(index).tapas;
}

/** When the retiree @p index next has tapas today. The time is fixed for the day, so once it passes, whether eaten or missed, none is left. */
static std::optional<ScaledTickCounter> TapasTime(uint32_t index)
{
	const std::optional<ScaledTickCounter> tapas = TapasToday(index);
	if (!tapas.has_value() || *tapas <= _scaled_tick_counter) return std::nullopt;
	return tapas;
}

/**
 * Plan the rest of the day of @p index, who has no job or is off today, before @p departure: a stroll unless it @p strolled, and a retiree's tapas while still to
 * come, the stroll first when it falls before tapas. Returns whether it planned either.
 */
static bool PlanAfternoon(uint32_t index, ScaledTickCounter departure, bool strolled)
{
	const std::optional<ScaledTickCounter> tapas = TapasTime(index);
	const ScaledTickCounter stroll_by = tapas.has_value() ? std::min(*tapas, departure) : departure;
	if (!strolled && PlanStroll(index, STROLL_DAY_EARLIEST_MINUTE, STROLL_DAY_WINDOW_MINUTES, stroll_by)) return true;
	if (!tapas.has_value() || *tapas >= departure) return false;
	_peep_world.peeps[index].purpose = PeepPurpose::Bar;
	WakeAt(index, *tapas);
	return true;
}

static void PlanFreeDay(uint32_t index);

/** Home for the day, back from work early enough for an evening out or a stroll, or back from school for the day's errand or a stroll. */
static void ArriveHome(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	ForgetPeepCar(index);
	/* Only a peep on a trip holds a bed, and nearly every peep comes home each day. */
	if (peep.purpose == PeepPurpose::Tour) CheckOut(index);
	const bool back_from_work = peep.purpose == PeepPurpose::Work && peep.work != INVALID_TILE;
	/* After a morning dog walk the evening one is still to come, and after any other stroll the day's walking is done. */
	const bool strolled = peep.purpose == PeepPurpose::Stroll && PeepClockMinute() >= STROLL_DAY_EARLIEST_MINUTE;
	const bool back_from_school = peep.purpose == PeepPurpose::School;
	const bool back_from_bar = peep.purpose == PeepPurpose::Bar;
	/* A breakfast that rode or was stranded can get home late, so the day's tapas time tells the two apart, not the clock. */
	const std::optional<ScaledTickCounter> tapas_today = back_from_bar ? TapasToday(index) : std::nullopt;
	const bool back_from_breakfast = back_from_bar && !(tapas_today.has_value() && *tapas_today <= _scaled_tick_counter);
	peep.state = PeepState::Home;
	peep.target = INVALID_TILE;
	EndStranding(index);
	peep.purpose = PeepPurpose::Work;
	peep.family_visit = false;
	_peep_world.errands.erase(index);
	const ScaledTickCounter departure = NextDeparture(peep, _scaled_tick_counter);
	if (!back_from_work) {
		const std::optional<PeepPurpose> errand = back_from_school ? ErrandToday(index) : std::nullopt;
		const std::optional<ScaledTickCounter> errand_at = errand.has_value() ?
				TimeInTodaysWindow(_scaled_tick_counter, SCHOOL_ERRAND_EARLIEST_MINUTE, SCHOOL_ERRAND_WINDOW_MINUTES) : std::nullopt;
		if (errand_at.has_value() && *errand_at < departure) {
			peep.purpose = *errand;
			WakeAt(index, *errand_at);
			return;
		}
		/* Breakfast comes before the rest of a retiree's day. */
		if (back_from_breakfast) {
			PlanFreeDay(index);
			return;
		}
		/* A worker home from a holiday trip that found nowhere to go has the day off still. */
		const bool free_today = peep.work == INVALID_TILE || !PeepBusyOn(peep, PeepToday()) || HolidayOn(index, PeepToday());
		if (free_today && PlanAfternoon(index, departure, strolled)) return;
		/* A worker home from an evening out still walks the dog while the evening's window is open. */
		if (!free_today && !strolled && PeepHasDog(index) && PlanWorkerStroll(index, departure)) return;
		WakeAt(index, departure);
		return;
	}
	/* Home in the small hours. The morning commute comes before the evening. An errand day takes the evening. */
	const std::optional<PeepPurpose> errand = ErrandToday(index);
	if (errand.has_value() || _peep_world.random.Next(100) < OUTING_EVENING_PERCENT[peep.habit]) {
		const std::optional<ScaledTickCounter> outing = HomeFromWorkByDay(peep) ?
				TimeInTodaysWindow(_scaled_tick_counter, OUTING_AFTERNOON_EARLIEST_MINUTE, OUTING_AFTERNOON_WINDOW_MINUTES) :
				TimeInTodaysWindow(_scaled_tick_counter, OUTING_EVENING_EARLIEST_MINUTE, OUTING_EVENING_WINDOW_MINUTES);
		if (outing.has_value() && *outing < departure) {
			peep.purpose = errand.value_or(PeepPurpose::Leisure);
			WakeAt(index, *outing);
			return;
		}
	}
	if (PlanWorkerStroll(index, departure)) return;
	WakeAt(index, departure);
}

/** Presses the lights a walk from @p from to @p to crosses. Even peeps walk along x first, odd ones along y, as WalkTicks counts both. */
static void PressLightsOnWay(uint32_t index, TileIndex from, TileIndex to)
{
	PressRoadLightsOnWalk(from, to, index % 2 == 0, PEEP_WALK_TICKS_PER_TILE);
}

/**
 * Walk @p index between the stop @p st and the place at the other end, along the stop's walk zone when it reaches that place, else in a straight line.
 * @param index The walker.
 * @param st The stop.
 * @param from Where the walk starts.
 * @param to Where the walk ends.
 * @param boarding Whether the walk goes to the stop, so the place is @p from, else from it to the place @p to.
 */
static void WalkAtStop(uint32_t index, const Station *st, TileIndex from, TileIndex to, bool boarding)
{
	const uint way = boarding ? 0 : 1;
	const StopWalk walk = ZoneWalk(st, boarding ? from : to);
	if (walk.zone == nullptr) {
		_peep_trip_stats.line_stop_walks[way]++;
		PressLightsOnWay(index, from, to);
		WakeAfter(index, WalkTicks(from, to));
		return;
	}
	const uint ticks = ZoneWalkTicks(walk);
	_peep_trip_stats.zone_walks[way]++;
	_peep_trip_stats.zone_walk_ticks[way] += ticks;
	_peep_trip_stats.zone_walk_line_ticks[way] += WalkTicks(from, to);
	PressRoadLightsOnZoneWalk(*walk.zone, walk.tile, boarding, PEEP_WALK_TICKS_PER_TILE);
	WakeAfter(index, ticks);
	NoteWalkerZoneWalk(index, st->index, walk.tile, boarding);
}

/**
 * Walk from @p from to the target: from the stop @p at, when given and its walk zone reaches the target, along the zone, else in a straight line.
 * From no stop, over the walk graph in @p halves half tiles, which the walk's decision gives when it looks them up.
 * They count to @p walk_to when that is not the target's own tile.
 */
static void Walk(uint32_t index, TileIndex from, const Station *at, std::optional<uint> halves, TileIndex walk_to)
{
	Peep &peep = _peep_world.peeps[index];
	peep.state = PeepState::Walking;
	if (at == nullptr) {
		if (!halves.has_value()) halves = PlaceWalkHalves(WalkPairSite::WalkTime, from, peep.target, WalkTiles(peep));
		PressLightsOnWay(index, from, peep.target);
		WakeAfter(index, halves.has_value() ? HalvesWalkTicks(*halves) : WalkTicks(from, peep.target));
		if (halves.has_value()) NoteWalkerPlaceWalk(index, from, walk_to != INVALID_TILE ? walk_to : peep.target, std::max(WalkTiles(peep), (*halves + 1) / 2));
		return;
	}
	WalkAtStop(index, at, from, peep.target, false);
}

/** The peep clock minute of tick @p tick. */
static uint ClockMinuteOf(ScaledTickCounter tick)
{
	return static_cast<uint>(tick % PEEP_TICKS_PER_DAY) / PEEP_TICKS_PER_MINUTE;
}

/** Whether a duty at @p place is a shift plant's, whose worker gets there and home by a service at any hour, as a day worker does (DESIGN.md Industry shifts). */
static bool IsPlantDuty(TileIndex place)
{
	return IsTileType(place, TileType::Industry);
}

/** Whether a failed ride is the employer's to put right: a night or roster worker's trip to work or home from it, but for a shift plant's duty. */
static bool CoveredByEmployer(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	if (peep.purpose != PeepPurpose::Work || peep.driver) return false;
	if (peep.night_shift) return true;
	return IsPeepRosterWorker(peep) && !IsPlantDuty(peep.work);
}

/** A night worker's employer drives it from @p from to its target, after @p wait for the car to come. */
static void EmployerDrive(uint32_t index, TileIndex from, uint wait)
{
	Peep &peep = _peep_world.peeps[index];
	peep.state = PeepState::Driven;
	const uint drive = std::min(DistanceManhattan(from, peep.target) * EMPLOYER_CAR_TICKS_PER_TILE, MAX_WALK_TICKS);
	WakeAfter(index, wait + drive);
}

static void BeginRide(uint32_t index, const PeepRide &ride, TileIndex from)
{
	Peep &peep = _peep_world.peeps[index];
	if (peep.Age() == PeepAge::Kid && from == peep.home && peep.purpose != PeepPurpose::School && PlaceTown(peep.target) != PeepHomeTown(peep)) {
		_peep_trip_stats.kids_away++;
		if (IsErrand(peep.purpose) || IsShopping(peep.purpose)) _peep_trip_stats.kids_away_errands++;
	}
	peep.state = PeepState::ToStation;
	peep.board_at = ride.board->index;
	peep.place = ride.board->xy;
	WalkAtStop(index, ride.board, from, ride.board->xy, true);
}

static void Strand(uint32_t index, TileIndex place)
{
	Peep &peep = _peep_world.peeps[index];
	/* Days stranded count over the whole trip, so a ride home that keeps falling through still ends in a walk. */
	peep.state = PeepState::Stranded;
	peep.place = place;
	_peep_trip_stats.stranded++;
	WakeAfter(index, PEEP_TICKS_PER_DAY);
}

/** Set off from @p from to @p to, on foot when close or by a ride the plan offers. Returns whether the peep found a way. */
static bool HeadFor(uint32_t index, TileIndex to, TileIndex from, const Station *at)
{
	_peep_world.peeps[index].target = to;
	if (WalksOnTo(_peep_world.peeps[index], from, to, at)) {
		Walk(index, from, at);
		return true;
	}
	if (const std::optional<PeepRide> ride = FindRide(PeepHomeTown(_peep_world.peeps[index]), PeepCargo(), from, to, at)) {
		BeginRide(index, *ride, from);
		return true;
	}
	return false;
}

/** Head back from @p from: a guest to its bed, anyone else home, else stranded there. */
static void HeadHome(uint32_t index, TileIndex from, const Station *at)
{
	Peep &peep = _peep_world.peeps[index];
	if (const TileIndex bed = GuestBed(index); bed != INVALID_TILE) {
		/* A guest whose outing fell through goes back to its bed, and gives up the stay only when it cannot. */
		if (HeadFor(index, bed, from, at)) return;
		NoteRideMissed(index, PeepRideKind::Outing, PeepMiss::NoReturn, at != nullptr ? at->town->index : PlaceTown(from), {PeepMissPlace::StopOr(at, from), PeepMissPlace::Block(bed)});
		CheckOut(index);
		_peep_trip_stats.stays_given_up++;
	} else if (peep.purpose == PeepPurpose::Tour && CheckOut(index)) {
		/* A guest turning back on the way out never reaches its bed, so another guest can have it now. */
		_peep_trip_stats.tours_turned_back++;
	}
	if (FindPeepCar(index) != nullptr) {
		peep.target = peep.home;
		DrivePeepOn(index, from);
		return;
	}
	if (HeadFor(index, peep.home, from, at)) return;
	Strand(index, from);
}

/** A shift plant's worker turned back on its way in gives up the duty, so home again it waits for the next. */
static void GiveUpDuty(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	if (peep.purpose != PeepPurpose::Work || peep.driver) return;
	PeepSeat *seat = FindPeepSeat(index);
	if (seat == nullptr || seat->duty_end == 0 || seat->duty_place == INVALID_TILE) return;
	seat->duty_place = INVALID_TILE;
	seat->bad_shifts++;
}

static void FailTrip(uint32_t index, TileIndex from, const Station *at)
{
	Peep &peep = _peep_world.peeps[index];
	/* A ride back that falls through carries on the same leg, which counts where it ends, unless the employer or a walk ends it here. */
	const TileIndex base = PeepBase(index);
	const bool covered = CoveredByEmployer(index);
	if (covered || peep.target != base || WalksTo(from, base, at, WalkTiles(peep))) {
		NoteRideMissed(index, RideKind(index), PeepMiss::Failed, at != nullptr ? at->town->index : PlaceTown(from), {PeepMissPlace::StopOr(at, from), {}});
	}
	if (covered) {
		if (WalksOnTo(peep, from, peep.target, at)) {
			Walk(index, from, at);
			return;
		}
		_peep_trip_stats.picked_up++;
		EmployerDrive(index, from, EMPLOYER_PICKUP_TICKS);
		return;
	}
	if (peep.target != base) GiveUpDuty(index);
	LoseHappiness(peep, HAPPINESS_FAILED_TRIP);
	HeadHome(index, from, at);
}

/** Carry on towards the target from a stop the peep did not plan to be at, which it got to by ride if @p rode. */
static void ContinueFrom(uint32_t index, TileIndex from, const Station *at, bool rode)
{
	const Peep &peep = _peep_world.peeps[index];
	if (JobGone(peep)) {
		HeadHome(index, from, at);
		return;
	}
	if (WalksOnTo(peep, from, peep.target, at)) {
		/* Let off short of its stop, but the ride brought it close enough. */
		if (rode) NoteRideMet(index);
		Walk(index, from, at);
		return;
	}
	if (const std::optional<PeepRide> ride = FindRide(PeepHomeTown(peep), PeepCargo(), from, peep.target, at)) {
		BeginRide(index, *ride, from);
		return;
	}
	FailTrip(index, from, at);
}

static void Sleep(uint32_t index);

/** With nowhere to go, a guest stays in its bed until the morning and anyone else at home. */
static void StayIn(uint32_t index)
{
	if (GuestBed(index) != INVALID_TILE) {
		Sleep(index);
		return;
	}
	ArriveHome(index);
}

/** Why @p peep has no way to its family's town, the town that names, and where: no stop near home, or no route there from the stop near home. */
static std::tuple<PeepMiss, TownID, PeepMissWhere> FamilyMiss(const Peep &peep)
{
	const TownID home_town = PeepHomeTown(peep);
	const Station *stop = LeisureStation(peep.home, home_town);
	const Town *family = Town::GetIfValid(peep.family);
	const PeepMissWhere where{PeepMissPlace::StopOr(stop, peep.home), PeepMissPlace::Block(family != nullptr ? family->xy : INVALID_TILE)};
	if (stop == nullptr) return {PeepMiss::NoHomeStop, home_town, where};
	return {PeepMiss::NoRoute, peep.family, where};
}

/**
 * Send @p index, with a car at home or parked, from @p from to @p to by car, unless @p ride there and one back are quick enough.
 * @param index The peep, off the wheel.
 * @param from Where it is.
 * @param to The place it goes to, its target once it sets off.
 * @param ride The ride there, if any.
 * @param ticks_left The ticks the drives there and home must fit in.
 * @return Whether it set off.
 */
static bool DriveTo(uint32_t index, TileIndex from, TileIndex to, const std::optional<PeepRide> &ride, uint64_t ticks_left)
{
	if (FindPeepCar(index) == nullptr && !OwnsPeepCar(index)) return false;
	Peep &peep = _peep_world.peeps[index];
	const CargoType cargo = PeepCargo();
	const bool rides_back = ride.has_value() && FindRide(PeepHomeTown(peep), cargo, to, peep.home).has_value();
	const std::optional<uint64_t> ride_ticks = rides_back ? std::optional{LegTicks(cargo, *ride)} : std::nullopt;
	const std::optional<PeepCarWay> way = FindCarWay(index, from, to, ride_ticks);
	if (!way.has_value() || 2 * way->drive > ticks_left) return false;
	if (from == peep.home) NoteTownTrip(index, false);
	peep.target = to;
	SetOffByCar(index, from, *way);
	return true;
}

/** The ticks left of @p ticks_left for the ways there and home round a whole visit. */
static uint64_t DriveTicksLeft(uint ticks_left)
{
	constexpr uint visit = VISIT_TICKS + VISIT_JITTER_TICKS;
	return ticks_left > visit ? ticks_left - visit : 0;
}

/** Send @p index by car to a place near the centre of @p town for a visit that fits in @p ticks_left. Returns whether it set off. */
static bool DriveToTown(uint32_t index, const Town *town, uint ticks_left)
{
	const TileIndex home = _peep_world.peeps[index].home;
	if (town == nullptr || !OwnsPeepCar(index) || DistanceManhattan(home, town->xy) > PEEP_CAR_REACH_TILES) return false;
	const PlaceWalk place = FindWalkingWorkplace(town->xy, false, false);
	return place.tile != INVALID_TILE && DriveTo(index, home, place.tile, std::nullopt, DriveTicksLeft(ticks_left));
}

/** Send @p index, with a car and no stop near home to go out from, to another town drawn by residents over distance. Returns whether it set off. */
static bool DriveOut(uint32_t index, uint ticks_left)
{
	const Peep &peep = _peep_world.peeps[index];
	const TownID home_town = PeepHomeTown(peep);
	if (!OwnsPeepCar(index) || !LeisureStops(peep.home, home_town).empty()) return false;
	struct TownChoice {
		TownID town;
		uint32_t weight;
	};
	static std::vector<TownChoice> choices;
	choices.clear();
	for (const Town *town : Town::Iterate()) {
		const uint distance = DistanceManhattan(peep.home, town->xy);
		if (town->index == home_town || distance > PEEP_CAR_REACH_TILES) continue;
		if (2 * PeepVanLeastDriveTicks(distance) > DriveTicksLeft(ticks_left)) continue;
		choices.push_back({town->index, town->cache.population / std::max(distance, 1U)});
	}
	const TownChoice *choice = DrawWeighted(choices, [](const TownChoice &) { return true; });
	return choice != nullptr && DriveToTown(index, Town::Get(choice->town), ticks_left);
}

/** Set off on an outing to a place drawn from the leisure choices of a stop near home, or for a guest of its bed's station. A kid walks to a place near home. */
static void GoOut(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	const TileIndex base = PeepBase(index);
	const bool guest = base != peep.home;
	const uint ticks_left = TicksUntilHomeTime(peep, _scaled_tick_counter);
	const Station *destination = nullptr;
	bool family = false;
	_peep_trip_stats.outings_out[PeepWeekday(PeepToday())]++;
	const bool local = StaysInTown(peep);
	if (!guest && !local && KeepsToClock(peep) && peep.family != TownID::Invalid() && _peep_world.random.Next(100) < FamilyVisitPercent(PeepToday())) {
		const auto [visit, choice] = DrawFamilyVisit(peep, ticks_left);
		if (visit == FamilyVisit::NoRoute) {
			if (DriveToTown(index, Town::GetIfValid(peep.family), ticks_left)) {
				_peep_trip_stats.family_visits++;
				peep.family_visit = true;
				return;
			}
			/* Family ties ignore the network, so the town figures count the wish even with no way there. */
			_peep_trip_stats.family_no_route++;
			NoteTownTrip(index, false);
			const auto [miss, subject, where] = FamilyMiss(peep);
			NoteRideMissed(index, PeepRideKind::Family, miss, subject, where, 2);
			LoseHappiness(peep, HAPPINESS_MISSED_WISH);
			ArriveHome(index);
			return;
		}
		if (visit == FamilyVisit::Long) {
			/* Family too far for a day out is visited on a trip with a stay, which sets off the next morning. */
			const ScaledTickCounter leaves = TimeInNextWindow(_scaled_tick_counter, TOUR_DEPART_EARLIEST_MINUTE, TOUR_DEPART_WINDOW_MINUTES);
			/* A driver goes only while its base has a standby for each of its duties until it is back, else it goes out for the day. */
			const bool refused = peep.driver && !DriverMayGoAway(index, TripAwayUntil(leaves, TOUR_MAX_NIGHTS));
			if (refused) _peep_trip_stats.driver_trips_refused++;
			if (!refused) {
				_peep_trip_stats.family_trips++;
				if (peep.work != INVALID_TILE) _peep_trip_stats.days_off++;
				peep.purpose = PeepPurpose::Family;
				WakeAt(index, leaves);
				return;
			}
		}
		if (visit == FamilyVisit::TooLate) _peep_trip_stats.family_late++;
		family = visit == FamilyVisit::Walk || visit == FamilyVisit::Ride;
		if (visit == FamilyVisit::Ride) destination = Station::GetIfValid(choice->station);
	}
	const auto set_off = [&]() {
		if (family) {
			_peep_trip_stats.family_visits++;
			peep.family_visit = true;
		}
		if (guest) _peep_trip_stats.guest_outings++;
	};
	if (!family && !local) {
		if (!guest && DriveOut(index, ticks_left)) return;
		destination = DrawOuting(peep, base, guest, ticks_left);
	}
	if (destination == nullptr) {
		const PlaceWalk close_by = FindWalkingWorkplace(base, false, false);
		peep.target = close_by.tile;
		if (peep.target == INVALID_TILE) {
			_peep_trip_stats.outings_stayed++;
			StayIn(index);
			return;
		}
		_peep_trip_stats.outings_near++;
		_peep_trip_stats.walked++;
		set_off();
		Walk(index, base, nullptr, close_by.halves);
		return;
	}
	peep.target = destination->xy;
	const TileIndex walk_to = StationWalkTile(destination);
	if (const std::optional<uint> halves = PlaceWalkHalves(WalkPairSite::Outing, base, walk_to, PEEP_WALK_TILES)) {
		_peep_trip_stats.outings_walked++;
		_peep_trip_stats.walked++;
		set_off();
		Walk(index, base, nullptr, halves, walk_to);
		return;
	}
	const CargoType cargo = PeepCargo();
	PeepMissWhere tried;
	const std::optional<PeepRide> ride = FindRide(PeepHomeTown(peep), cargo, base, peep.target, nullptr, nullptr, &tried);
	if (DriveTo(index, base, walk_to, ride, DriveTicksLeft(ticks_left))) {
		set_off();
		return;
	}
	if (ride.has_value() && FindRide(PeepHomeTown(peep), cargo, peep.target, base).has_value()) {
		_peep_trip_stats.outings_ridden++;
		set_off();
		BeginRide(index, *ride, base);
		return;
	}
	_peep_trip_stats.outings_no_ride++;
	NoteTownTrip(index, false);
	const PeepMiss miss = ride.has_value() ? PeepMiss::NoReturn : PeepMiss::NoRoute;
	NoteRideMissed(index, family ? PeepRideKind::Family : PeepRideKind::Outing, miss, destination->town->index, ride.has_value() ? RideBackWhere(*ride) : tried, 2);
	LoseHappiness(peep, HAPPINESS_MISSED_WISH);
	StayIn(index);
}

/** Set off on a stroll: to the nearest park in walk, else round the block to a building in walk and back, else stay home. */
static void GoStroll(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	if (const PlaceWalk festival = FestivalWalk(PeepHomeTown(peep), peep.home); festival.tile != INVALID_TILE) {
		_peep_trip_stats.festival_strolls++;
		if (PeepHasDog(index)) _peep_trip_stats.dog_walks++;
		_peep_trip_stats.walked++;
		peep.target = festival.tile;
		Walk(index, peep.home, nullptr, festival.halves);
		return;
	}
	PlaceWalk walk = FindWalkPark(peep.home);
	if (walk.tile != INVALID_TILE) {
		_peep_trip_stats.strolls_park++;
	} else {
		walk = FindWalkingWorkplace(peep.home, false, false);
		if (walk.tile == INVALID_TILE) {
			_peep_trip_stats.strolls_stayed++;
			ArriveHome(index);
			return;
		}
		_peep_trip_stats.strolls_block++;
	}
	if (PeepHasDog(index)) _peep_trip_stats.dog_walks++;
	_peep_trip_stats.walked++;
	peep.target = walk.tile;
	Walk(index, peep.home, nullptr, walk.halves);
}

/** Why a trip from home was skipped for want of a stop at @p no_station_at, the end of it no station covers: home, or the far end. */
static PeepMiss NoStationMiss(const Peep &peep, TileIndex no_station_at)
{
	return no_station_at == peep.home ? PeepMiss::NoHomeStop : PeepMiss::NoStation;
}

/**
 * A day worker of @p kid's home at home, who leaves for work within #ESCORT_AHEAD_TICKS and walks on from the school to work, walks the young kid
 * there first over the kid's walk of @p halves. The resident of lowest index goes, and none when none is free.
 */
static void EscortToSchool(uint32_t kid, uint halves)
{
	const Peep &child = _peep_world.peeps[kid];
	const auto building = _peep_world.buildings.find(child.home);
	if (building == _peep_world.buildings.end()) return;
	for (const uint32_t index : ListMembers(building->second.first_resident, &Peep::next_resident)) {
		Peep &peep = _peep_world.peeps[index];
		if (peep.state != PeepState::Home || peep.purpose != PeepPurpose::Work || peep.work == INVALID_TILE || peep.work == peep.home || peep.night_shift) continue;
		/* A roster worker's next wake can be its plan for a duty hours off, so it never takes a kid on its way. */
		if (IsPeepRosterWorker(peep)) continue;
		/* One due this very tick is in the tick's list already, so it is left to go its own way. */
		if (peep.next_event <= _scaled_tick_counter || peep.next_event > _scaled_tick_counter + ESCORT_AHEAD_TICKS) continue;
		if (peep.work != child.target && !PlaceWalks(WalkPairSite::Escort, child.target, peep.work, PEEP_WALK_TILES)) continue;
		/* The car an owner left at home strands it at work without a walk or ride back. */
		const bool walks_home = peep.commute <= 2 * PEEP_WALK_TILES;
		if (!walks_home && OwnsPeepCar(index) && !FindRide(PeepHomeTown(peep), PeepCargo(), peep.work, peep.home).has_value()) continue;
		UnlinkFromWheel(index);
		peep.purpose = PeepPurpose::Escort;
		peep.target = child.target;
		peep.skipped_days = 0;
		_peep_trip_stats.school_escorted++;
		_peep_trip_stats.walked++;
		Walk(index, peep.home, nullptr, halves);
		return;
	}
}

/**
 * A kid or student at home with a school or university at @p place in reach but no way there misses the day, felt for the first #SCHOOL_MISSES_FELT
 * days in a row. @p no_station_at is where no stop served, else @p miss says why, and @p where holds the ends tried.
 */
static void MissClass(uint32_t index, TileIndex place, TileIndex no_station_at, PeepMiss miss, const PeepMissWhere &where)
{
	Peep &peep = _peep_world.peeps[index];
	NoteTownTrip(index, false);
	if (no_station_at != INVALID_TILE) {
		NoteRideMissed(index, PeepRideKind::School, NoStationMiss(peep, no_station_at), PlaceTown(no_station_at), where, 2);
	} else {
		NoteRideMissed(index, PeepRideKind::School, miss, PlaceTown(place), where, 2);
	}
	if (peep.skipped_days < SCHOOL_MISSES_FELT) LoseHappiness(peep, HAPPINESS_SKIPPED_TRIP);
	if (peep.skipped_days < PEEP_DAYS_COUNTED) peep.skipped_days++;
	ArriveHome(index);
}

/**
 * Set off for the nearest school of the home town: on foot within a walk to work, a young kid with a parent on the way to work, else by a ride there
 * and back, which a commute also needs. A kid of a town with no school rides to the nearest other town's by rides that #ClassRunFits,
 * planning early and setting off in time for 8:00. With no school anywhere or no way there and back, the kid stays home.
 */
static void GoSchool(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	/* A kid at home already bound for school planned its ride to another town's and sets off now. */
	const bool setting_off = peep.purpose == PeepPurpose::School;
	/* Woken to plan in the night, whatever the town's schools are now: walks and rides in town wait for the morning window. */
	const bool before_window = PeepClockMinute() < SCHOOL_DEPART_EARLIEST_MINUTE;
	peep.purpose = PeepPurpose::School;
	const TileIndex own_school = OwnTownSchool(peep);
	const bool other_town = own_school == INVALID_TILE;
	const TileIndex school = other_town ? OtherTownSchool(peep) : own_school;
	if (school == INVALID_TILE) {
		_peep_trip_stats.school_none++;
		ArriveHome(index);
		return;
	}
	const std::optional<uint> walk = PlaceWalkHalves(WalkPairSite::School, peep.home, school, PEEP_WALK_TILES);
	if (before_window && (walk.has_value() || !other_town)) {
		WakeAt(index, NextTimeInWindow(_scaled_tick_counter, SCHOOL_DEPART_EARLIEST_MINUTE, SCHOOL_DEPART_WINDOW_MINUTES));
		return;
	}
	peep.target = school;
	if (walk.has_value()) {
		_peep_trip_stats.school_walked++;
		_peep_trip_stats.school_runs[PeepClockWeekday()]++;
		_peep_trip_stats.walked++;
		peep.skipped_days = 0;
		Walk(index, peep.home, nullptr, walk);
		if (PeepIsYoungKid(index)) EscortToSchool(index, *walk);
		return;
	}
	const CargoType cargo = PeepCargo();
	TileIndex no_station_at = INVALID_TILE;
	PeepMissWhere tried;
	const std::optional<PeepRide> ride = FindRide(PeepHomeTown(peep), cargo, peep.home, school, nullptr, &no_station_at, &tried);
	const std::optional<PeepRide> back = ride.has_value() ? FindRide(PeepHomeTown(peep), cargo, school, peep.home) : std::nullopt;
	if (back.has_value() && ClassRunFits(peep, cargo, *ride, *back)) {
		if (other_town && !setting_off) {
			const ScaledTickCounter starts = NextPeepTimeOfDay(_scaled_tick_counter, SCHOOL_STARTS_MINUTE);
			const uint64_t lead = LegTicks(cargo, *ride) + SCHOOL_RIDE_SLACK_TICKS + _peep_world.random.Next(SCHOOL_RIDE_JITTER_TICKS);
			if (starts - _scaled_tick_counter > lead) {
				peep.target = INVALID_TILE;
				WakeAt(index, starts - lead);
				return;
			}
		}
		_peep_trip_stats.school_rode++;
		_peep_trip_stats.school_runs[PeepClockWeekday()]++;
		if (other_town) _peep_trip_stats.school_rode_away++;
		peep.skipped_days = 0;
		BeginRide(index, *ride, peep.home);
		return;
	}
	_peep_trip_stats.school_no_way++;
	if (back.has_value()) {
		MissClass(index, school, INVALID_TILE, PeepMiss::RideTooLong, RideWhere(*ride));
	} else if (ride.has_value()) {
		MissClass(index, school, INVALID_TILE, PeepMiss::NoReturn, RideBackWhere(*ride));
	} else {
		MissClass(index, school, no_station_at, UnroutedClassMiss(peep, cargo, tried), tried);
	}
}

/**
 * Set off for the nearest university in reach: on foot within a walk, else by rides there and back that #ClassRunFits. A student with
 * none in reach studies elsewhere and stays home without a miss. One with no such way there misses the day (DESIGN.md Universities and students).
 */
static void GoStudy(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	peep.purpose = PeepPurpose::School;
	const TileIndex university = PeepUniversityFor(peep);
	if (university == INVALID_TILE) {
		_peep_trip_stats.study_none++;
		ArriveHome(index);
		return;
	}
	peep.target = university;
	if (const std::optional<uint> walk = PlaceWalkHalves(WalkPairSite::School, peep.home, university, PEEP_WALK_TILES); walk.has_value()) {
		_peep_trip_stats.study_walked++;
		_peep_trip_stats.study_runs[PeepClockWeekday()]++;
		_peep_trip_stats.walked++;
		peep.skipped_days = 0;
		Walk(index, peep.home, nullptr, walk);
		return;
	}
	const CargoType cargo = PeepCargo();
	TileIndex no_station_at = INVALID_TILE;
	PeepMissWhere tried;
	const std::optional<PeepRide> ride = FindRide(PeepHomeTown(peep), cargo, peep.home, university, nullptr, &no_station_at, &tried);
	const std::optional<PeepRide> back = ride.has_value() ? FindRide(PeepHomeTown(peep), cargo, university, peep.home) : std::nullopt;
	if (!back.has_value()) {
		_peep_trip_stats.study_no_way++;
		if (ride.has_value()) _peep_trip_stats.study_no_back++;
		MissClass(index, university, no_station_at, ride.has_value() ? PeepMiss::NoReturn : UnroutedClassMiss(peep, cargo, tried), ride.has_value() ? RideBackWhere(*ride) : tried);
		return;
	}
	if (!ClassRunFits(peep, cargo, *ride, *back)) {
		_peep_trip_stats.study_far++;
		MissClass(index, university, INVALID_TILE, PeepMiss::RideTooLong, RideWhere(*ride));
		return;
	}
	_peep_trip_stats.study_rode++;
	_peep_trip_stats.study_runs[PeepClockWeekday()]++;
	peep.skipped_days = 0;
	BeginRide(index, *ride, peep.home);
}

/** A kid at school or a student at a university stays until class ends, or heads home at once when the place went meanwhile. */
static void StartSchool(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	if (!IsClassTile(peep, peep.target)) {
		HeadHome(index, peep.target, nullptr);
		return;
	}
	peep.state = PeepState::Visiting;
	peep.place = peep.target;
	peep.target = INVALID_TILE;
	EndStranding(index);
	const bool student = peep.Age() == PeepAge::Student;
	if (student) _peep_trip_stats.study_arrived++;
	const uint ends_minute = student ? STUDY_ENDS_MINUTE : SCHOOL_ENDS_MINUTE;
	const std::optional<ScaledTickCounter> ends = TimeInTodaysWindow(_scaled_tick_counter, ends_minute, student ? STUDY_ENDS_WINDOW_MINUTES : SCHOOL_ENDS_WINDOW_MINUTES);
	if (ends.has_value()) {
		WakeAt(index, *ends);
		return;
	}
	WakeAfter(index, MIN_VISIT_TICKS);
}

/** A parent who walked a kid to school goes on to work from there, or home if the job went meanwhile. */
static void ArriveWithKid(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	const TileIndex school = peep.target;
	peep.purpose = PeepPurpose::Work;
	if (peep.work == INVALID_TILE) {
		HeadHome(index, school, nullptr);
		return;
	}
	peep.target = peep.work;
	if (school == peep.work) {
		StartShift(index);
		return;
	}
	Walk(index, school, nullptr, PlaceWalkHalves(WalkPairSite::Escort, school, peep.work, PEEP_WALK_TILES));
}

/** Count a shopping trip to @p grocery, or to none, that never set off for @p miss, which names @p subject, at @p where, and stay home. */
static void SkipShopping(uint32_t index, TileIndex grocery, PeepMiss miss, TownID subject, const PeepMissWhere &where, uint8_t happiness)
{
	Peep &peep = _peep_world.peeps[index];
	/* The miss counts a trip on its way out, which a peep at home with any target but home is. */
	peep.target = grocery;
	NoteRideMissed(index, PeepRideKind::Shop, miss, subject, where, 2);
	LoseHappiness(peep, happiness);
	ArriveHome(index);
}

/** The town whose stores @p peep's errand or shopping keeps to: its own for one who stays in town, else any. */
static TownID ErrandTown(const Peep &peep)
{
	return StaysInTown(peep) ? PeepHomeTown(peep) : TownID::Invalid();
}

/**
 * Set off for the nearest grocery with food by walk, where CountGroceryShoppers books the home's food, else by a planned ride there and back to one in
 * shopping range, nearest first. Without one, the trip counts as a shopping trip that found no food, for want of food in reach or of a way there.
 */
static void GoShop(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	const TownID town = ErrandTown(peep);
	GroceryWalk walk;
	FindWalkGroceries(peep.home, WalkPairSite::Shop, nullptr, &walk);
	if (walk.tile != INVALID_TILE && (town == TownID::Invalid() || PlaceTown(walk.tile) == town)) {
		_peep_trip_stats.shop_walked++;
		_peep_trip_stats.walked++;
		peep.target = walk.tile;
		Walk(index, peep.home, nullptr, walk.halves);
		return;
	}
	static std::vector<std::pair<uint, TileIndex>> groceries;
	const TileIndex nearest = FindGroceries(peep.home, groceries);
	if (town != TownID::Invalid()) {
		std::erase_if(groceries, [town](const auto &grocery) { return PlaceTown(grocery.second) != town; });
		if (groceries.empty()) {
			_peep_trip_stats.kids_errands_skipped++;
			ArriveHome(index);
			return;
		}
	}
	if (groceries.empty()) {
		_peep_trip_stats.shop_no_food++;
		const TownID subject = nearest != INVALID_TILE ? PlaceTown(nearest) : PeepHomeTown(peep);
		SkipShopping(index, nearest, PeepMiss::NoFood, subject, {PeepMissPlace::Block(nearest != INVALID_TILE ? nearest : peep.home), {}}, HAPPINESS_NO_FOOD);
		return;
	}
	const TileIndex closest = groceries.front().second;
	const CargoType cargo = PeepCargo();
	const TownID home_town = PeepHomeTown(peep);
	NoteShopDemand(peep.home, closest, home_town);
	TileIndex no_station_at = INVALID_TILE;
	PeepMissWhere closest_where;
	std::optional<PeepMissWhere> one_way;
	for (size_t i = 0; i < std::min<size_t>(groceries.size(), SHOP_RIDE_PICKS); i++) {
		const TileIndex grocery = groceries[i].second;
		TileIndex no_station = INVALID_TILE;
		PeepMissWhere tried;
		const std::optional<PeepRide> ride = FindRide(home_town, cargo, peep.home, grocery, nullptr, &no_station, &tried);
		if (i == 0) {
			no_station_at = no_station;
			closest_where = tried;
		}
		if (DriveTo(index, peep.home, grocery, ride, UINT64_MAX)) return;
		if (!ride.has_value()) continue;
		if (!FindRide(home_town, cargo, grocery, peep.home).has_value()) {
			if (!one_way.has_value()) one_way = RideBackWhere(*ride);
			continue;
		}
		_peep_trip_stats.shop_ridden++;
		peep.target = grocery;
		BeginRide(index, *ride, peep.home);
		return;
	}
	_peep_trip_stats.shop_no_ride++;
	NoteTownTrip(index, false);
	if (no_station_at != INVALID_TILE) {
		SkipShopping(index, closest, NoStationMiss(peep, no_station_at), PlaceTown(no_station_at), closest_where, HAPPINESS_SKIPPED_TRIP);
	} else {
		const PeepMiss miss = one_way.has_value() ? PeepMiss::NoReturn : PeepMiss::NoRoute;
		SkipShopping(index, closest, miss, PlaceTown(closest), one_way.value_or(closest_where), HAPPINESS_SKIPPED_TRIP);
	}
}

/** A shopper at its grocery takes home what food it has, then looks round the shop for a while before heading home. */
static void Shop(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	const TileIndex grocery = peep.target;
	static PeepCompanyFood found;
	const uint64_t sold_before = _peep_trip_stats.food_sold;
	const PeepFoods missing = BuyFood(grocery, found);
	_peep_trip_stats.town_food[PeepHomeTown(peep)][0] += _peep_trip_stats.food_sold - sold_before;
	NoteShopping(index, missing, grocery, PlaceTown(grocery), found);
	if (missing.All()) {
		_peep_trip_stats.shop_empty++;
		LoseHappiness(peep, HAPPINESS_NO_FOOD);
	} else if (missing.Any()) {
		_peep_trip_stats.shop_short++;
		LoseHappiness(peep, HAPPINESS_SHORT_FOOD * missing.Count());
	} else {
		_peep_trip_stats.shop_full++;
	}
	StartVisit(index);
}

/** What @p peep's errand is for in the town moods: a goods trip, a clinic visit or a meal out. */
static PeepRideKind ErrandKind(const Peep &peep)
{
	if (peep.purpose == PeepPurpose::Meal) return PeepRideKind::Meal;
	return peep.purpose == PeepPurpose::Clinic ? PeepRideKind::Clinic : PeepRideKind::Goods;
}

static PeepTripStats::ErrandStats &ErrandStats(const Peep &peep)
{
	if (peep.purpose == PeepPurpose::Meal) return _peep_trip_stats.errands[2];
	return _peep_trip_stats.errands[peep.purpose == PeepPurpose::Clinic ? 1 : 0];
}

/** The stores nearest first that @p peep's errand checks for a planned ride. */
static size_t ErrandRidePicks(const Peep &peep)
{
	return peep.purpose == PeepPurpose::Clinic ? CLINIC_RIDE_PICKS : SHOP_RIDE_PICKS;
}

/** The wares @p peep's errand sets off for. A diner looks for every meal food, and its eatery's menu then names the ones it wants. */
static PeepWares ErrandWares(const Peep &peep)
{
	if (peep.purpose == PeepPurpose::Meal) return PEEP_MEAL_WARES;
	return peep.purpose == PeepPurpose::Clinic ? PeepWares{PeepWare::Medicine} : PEEP_GOODS_WARES;
}

/** Why an errand found no way on to a store, the town the reason names, and where. */
struct ErrandNoWay {
	PeepMiss miss;
	TownID subject;
	PeepMissWhere where;
};

/**
 * Set off from @p from, at station @p at if any, for the nearest of @p stores the errand of @p index reaches: on foot within the shopping walk, else by a
 * planned ride, either with a walk or a planned ride home after. A goods trip or a meal out takes only rides there and home within an outing's ride time
 * and the time left before home time.
 * @return Nothing once on the way, else why it found no way, for want of a stop, of a route, of a route home, of a quick enough one or of time to get home.
 */
static std::optional<ErrandNoWay> HeadForStore(uint32_t index, TileIndex from, const Station *at, std::span<const std::pair<uint, TileIndex>> stores)
{
	Peep &peep = _peep_world.peeps[index];
	const TileIndex closest = stores.front().second;
	const CargoType cargo = PeepCargo();
	const TownID home_town = PeepHomeTown(peep);
	const bool outing = peep.purpose == PeepPurpose::Goods || peep.purpose == PeepPurpose::Meal;
	/* A parked car goes along to every place out of walk and home. An escort has no errand of its own, so it goes as the kid does. */
	const bool parked = FindPeepCar(index) != nullptr;
	const bool own_errand = _peep_world.errands.contains(index);
	const uint home_left = TicksUntilHomeTime(peep, _scaled_tick_counter);
	const std::optional<uint> walk_closest = PlaceWalkHalves(WalkPairSite::StoreThere, from, closest, SHOP_WALK_TILES);
	if (!walk_closest.has_value()) NoteShopDemand(from, closest, home_town);
	TileIndex no_station_at = INVALID_TILE;
	PeepMissWhere closest_where{PeepMissPlace::StopOr(at, from), PeepMissPlace::Block(closest)};
	std::optional<ErrandNoWay> one_way;
	std::optional<ErrandNoWay> no_time;
	const size_t picks = std::min<size_t>(stores.size(), ErrandRidePicks(peep));
	for (size_t i = 0; i < picks; i++) {
		const TileIndex store = stores[i].second;
		const std::optional<uint> halves = i == 0 ? walk_closest : PlaceWalkHalves(WalkPairSite::StoreThere, from, store, SHOP_WALK_TILES);
		const bool walk_there = halves.has_value();
		TileIndex no_station = INVALID_TILE;
		PeepMissWhere tried;
		const bool rides = !walk_there && !parked;
		const std::optional<PeepRide> ride = rides ? FindRide(home_town, cargo, from, store, at, &no_station, &tried) : std::nullopt;
		if (i == 0) {
			no_station_at = no_station;
			if (rides) closest_where = tried;
		}
		if (!walk_there && own_errand && DriveTo(index, from, store, ride, outing ? home_left : UINT64_MAX)) return std::nullopt;
		if (!walk_there && !ride.has_value()) continue;
		/* From home a walk there is a walk back, but a store reached from another store can be beyond the walk home. */
		const bool walk_home = parked || PlaceWalks(WalkPairSite::StoreHome, store, peep.home, SHOP_WALK_TILES);
		PeepMissWhere tried_back;
		const std::optional<PeepRide> back = walk_home ? std::nullopt : FindRide(home_town, cargo, store, peep.home, nullptr, nullptr, &tried_back);
		if (!walk_home && !back.has_value()) {
			/* The ends tried home, since a store reached from another store has no ride back along the ride there. */
			if (!one_way.has_value()) one_way = ErrandNoWay{PeepMiss::NoReturn, PlaceTown(store), tried_back};
			continue;
		}
		if (outing) {
			const uint64_t there = ride.has_value() ? RideTicks(cargo, *ride).value_or(UINT64_MAX) : 0;
			const uint64_t home = back.has_value() ? RideTicks(cargo, *back).value_or(UINT64_MAX) : 0;
			if (there == UINT64_MAX || home == UINT64_MAX) continue;
			const bool too_long = there + home > PEEP_OUTING_MAX_RIDE_TICKS;
			if (too_long || there + home > home_left) {
				const PeepMiss miss = too_long ? PeepMiss::RideTooLong : PeepMiss::HomeTooLate;
				if (!no_time.has_value()) no_time = ErrandNoWay{miss, PlaceTown(store), RideWhere(ride.has_value() ? *ride : *back)};
				continue;
			}
		}
		peep.target = store;
		if (walk_there) {
			Walk(index, from, nullptr, halves);
		} else {
			BeginRide(index, *ride, from);
		}
		return std::nullopt;
	}
	if (no_station_at != INVALID_TILE) return ErrandNoWay{NoStationMiss(peep, no_station_at), PlaceTown(no_station_at), closest_where};
	if (one_way.has_value()) return one_way;
	if (no_time.has_value()) return no_time;
	return ErrandNoWay{PeepMiss::NoRoute, PlaceTown(closest), closest_where};
}

/**
 * An adult of @p kid's home who can take it to a clinic in another town: at home with nothing more planned today, off any roster, night shift or
 * booked stay. The resident of lowest index goes, and none when none is free.
 */
static std::optional<uint32_t> FindClinicEscort(uint32_t kid)
{
	const auto building = _peep_world.buildings.find(_peep_world.peeps[kid].home);
	if (building == _peep_world.buildings.end()) return std::nullopt;
	const ScaledTickCounter tomorrow = (PeepToday() + 1) * PEEP_TICKS_PER_DAY;
	std::optional<uint32_t> escort;
	for (const uint32_t index : ListMembers(building->second.first_resident, &Peep::next_resident)) {
		/* A load links the residents in another order. */
		if (escort.has_value() && index > *escort) continue;
		const Peep &peep = _peep_world.peeps[index];
		if (peep.Age() != PeepAge::Adult && peep.Age() != PeepAge::Retired) continue;
		if (peep.state != PeepState::Home || peep.purpose != PeepPurpose::Work || peep.next_event < tomorrow) continue;
		if (peep.night_shift || peep.driver || IsPeepRosterWorker(peep) || _peep_world.stays.contains(index)) continue;
		escort = index;
	}
	return escort;
}

/** The adult @p index goes with a kid of its home to the clinic among @p stores the kid set off for, with no visit of its own, and stays home when it finds no way. */
static void EscortToClinic(uint32_t index, std::span<const std::pair<uint, TileIndex>> stores)
{
	Peep &peep = _peep_world.peeps[index];
	const ScaledTickCounter next = peep.next_event;
	UnlinkFromWheel(index);
	peep.purpose = PeepPurpose::Clinic;
	if (!HeadForStore(index, peep.home, nullptr, stores).has_value()) return;
	peep.purpose = PeepPurpose::Work;
	WakeAt(index, next);
}

/**
 * Set off on a goods trip, a clinic visit or a meal out for the nearest store holding what it looks for, on foot or by a planned ride (#HeadForStore).
 * A kid keeps to its own town's stores, but for a clinic visit with none stocked there, which an adult of its home takes it out of town for.
 * Without one, the errand counts as a trip that found nothing, for want of stock in reach or of a way there.
 */
static void GoErrand(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	const PeepRideKind kind = ErrandKind(peep);
	PeepTripStats::ErrandStats &stats = ErrandStats(peep);
	const bool clinic = kind == PeepRideKind::Clinic;
	const bool meal = kind == PeepRideKind::Meal;
	static std::vector<std::pair<uint, TileIndex>> stores;
	TownID town = ErrandTown(peep);
	if (meal) {
		FindMealPlaces(peep.home, ErrandRidePicks(peep), stores, town);
	} else {
		FindWareStores(peep.home, ErrandWares(peep), ErrandRidePicks(peep), stores, town);
	}
	/* A kid's visit to a doctor cannot wait as its other errands do, so it looks in every town once an adult can go with it (DESIGN.md Needs loop). */
	std::optional<uint32_t> escort;
	if (stores.empty() && town != TownID::Invalid() && clinic) {
		escort = FindClinicEscort(index);
		if (!escort.has_value()) _peep_trip_stats.kids_clinic_no_adult++;
		if (escort.has_value()) {
			town = TownID::Invalid();
			FindWareStores(peep.home, ErrandWares(peep), ErrandRidePicks(peep), stores, town);
		}
	}
	/* A kid's errand with no stocked store in its town is left for another day, not missed. */
	if (stores.empty() && town != TownID::Invalid()) {
		_peep_trip_stats.kids_errands_skipped++;
		ArriveHome(index);
		return;
	}
	_peep_world.errands[index] = ErrandWares(peep);
	if (stores.empty()) {
		stats.no_stock++;
		const TileIndex nearest = meal ? NearestMealPlace(peep.home) : NearestWareStore(peep.home, ErrandWares(peep));
		const PeepMiss miss = meal ? PeepMiss::NoMeal : !clinic ? PeepMiss::NoGoods : nearest != INVALID_TILE ? PeepMiss::NoMedicine : PeepMiss::NoDoctor;
		const PeepMissWhere where{PeepMissPlace::Block(nearest != INVALID_TILE ? nearest : peep.home), {}};
		NoteErrandEnd(index, kind, miss, nearest != INVALID_TILE ? PlaceTown(nearest) : PeepHomeTown(peep), where);
		LoseHappiness(peep, clinic ? HAPPINESS_NO_FOOD : HAPPINESS_MISSED_WISH);
		ArriveHome(index);
		return;
	}
	const std::optional<ErrandNoWay> no_way = HeadForStore(index, peep.home, nullptr, stores);
	if (!no_way.has_value()) {
		if (escort.has_value()) {
			_peep_trip_stats.kids_clinic_escorted++;
			EscortToClinic(*escort, stores);
		}
		if (peep.state == PeepState::Walking) {
			stats.walked++;
			_peep_trip_stats.walked++;
		} else if (peep.state != PeepState::InCar) {
			stats.ridden++;
		}
		return;
	}
	stats.no_ride++;
	NoteTownTrip(index, false);
	NoteRideMissed(index, kind, no_way->miss, no_way->subject, no_way->where, 2);
	LoseHappiness(peep, clinic ? HAPPINESS_SKIPPED_TRIP : HAPPINESS_MISSED_WISH);
	ArriveHome(index);
}

/**
 * A diner at a café, restaurant or village shop eats a portion of each food of its menu the place holds, and goes on to no other place, since its meal is
 * then over. A third of the meal counts per food it was out of, and the diner stays for a while before it heads home.
 */
static void EatMeal(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	const TileIndex place = peep.target;
	auto open = _peep_world.errands.find(index);
	if (open == _peep_world.errands.end()) {
		StartVisit(index);
		return;
	}
	PeepTripStats::ErrandStats &stats = _peep_trip_stats.errands[2];
	PeepWares served;
	uint64_t taken;
	const PeepWares menu = ServeMeal(place, served, taken);
	stats.taken += taken;
	_peep_trip_stats.town_food[PeepHomeTown(peep)][1] += taken;
	/* A place gone since the diner set off serves nothing, so the whole meal misses. */
	PeepWares missing = menu.Any() ? menu : PEEP_MEAL_WARES;
	missing.Reset(served);
	open->second = missing;
	if (missing.None()) {
		stats.full++;
	} else if (served.None()) {
		stats.none++;
		LoseHappiness(peep, HAPPINESS_MISSED_WISH);
	} else {
		stats.some++;
		LoseHappiness(peep, HAPPINESS_MISSED_WISH);
	}
	NoteErrandEnd(index, PeepRideKind::Meal, PeepMiss::NoMeal, PlaceTown(place), {PeepMissPlace::Block(place), {}});
	StartVisit(index);
}

/**
 * A goods shopper or a patient at a store takes home its share of what it still looks for there. Where the store is out of some, it goes on to the
 * next store holding them that it reaches. Else the errand counts what it found, and the rest as a ride miss where another store holds it, or as out
 * of stock in the store's town, and it looks round the store for a while before heading home.
 */
static void RunErrand(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	const TileIndex store = peep.target;
	auto open = _peep_world.errands.find(index);
	if (open == _peep_world.errands.end()) {
		StartVisit(index);
		return;
	}
	PeepTripStats::ErrandStats &stats = ErrandStats(peep);
	static PeepCompanyFood found;
	const PeepWares bought = BuyWares(store, open->second, found);
	if (bought.Test(PeepWare::Medicine)) NoteMedicineFound(index, found);
	open->second.Reset(bought);
	const PeepWares missing = open->second;
	std::optional<ErrandNoWay> no_way;
	if (missing.Any()) {
		static std::vector<std::pair<uint, TileIndex>> stores;
		FindWareStores(store, missing, ErrandRidePicks(peep), stores, ErrandTown(peep));
		if (!stores.empty()) {
			no_way = HeadForStore(index, store, nullptr, stores);
			if (!no_way.has_value()) {
				stats.went_on++;
				return;
			}
		}
	}
	const PeepRideKind kind = ErrandKind(peep);
	const PeepWares wanted = ErrandWares(peep);
	if (missing.None()) {
		stats.full++;
	} else if (missing == wanted) {
		stats.none++;
		LoseHappiness(peep, kind == PeepRideKind::Clinic ? HAPPINESS_NO_FOOD : HAPPINESS_MISSED_WISH);
	} else {
		stats.some++;
		LoseHappiness(peep, HAPPINESS_MISSED_WISH);
	}
	const ErrandNoWay stock_miss{kind == PeepRideKind::Clinic ? PeepMiss::NoMedicine : PeepMiss::NoGoods, PlaceTown(store), {PeepMissPlace::Block(store), {}}};
	const ErrandNoWay end = no_way.value_or(stock_miss);
	NoteErrandEnd(index, kind, end.miss, end.subject, end.where);
	peep.target = store;
	StartVisit(index);
}

static uint TicksUntilMidnight(ScaledTickCounter now)
{
	return PEEP_TICKS_PER_DAY - static_cast<uint>(now % PEEP_TICKS_PER_DAY);
}

/**
 * A town other than the peep's own to travel to, drawn by the planner's weights for its appetite. A homebody only takes trips there
 * and back with time for the whole visit within @p ticks_left, except on a @p holiday. Any other peep stays over where that does not fit.
 */
static std::optional<TourChoice> DrawTour(const Peep &peep, uint ticks_left, bool holiday)
{
	const TownID home_town = PeepHomeTown(peep);
	const std::span<const Station *const> stops = LeisureStops(peep.home, home_town);
	const Station *counted = CountingStop(stops, PeepRideKind::Trip, home_town);
	const Station *home_station = DrawingStop(stops, counted, peep, PeepRideKind::Trip);
	if (home_station == nullptr) return std::nullopt;
	if (home_station != counted) _peep_trip_stats.later_stops[to_underlying(PeepRideKind::Trip)]++;
	auto it = _peep_world.tour_tables.find(home_station->index);
	/* A station's table leaves out the town most of its area belongs to, which need not be this peep's. */
	const PeepAppetite appetite = peep.Appetite();
	const bool stays_over = holiday || appetite != PeepAppetite::Homebody;
	const auto fits = [home_town, appetite, stays_over, ticks_left](const TourChoice &choice) {
		if (choice.appetite != appetite || choice.town == home_town) return false;
		return stays_over || choice.ride_ticks + TOUR_VISIT_TICKS + TOUR_VISIT_JITTER_TICKS <= ticks_left;
	};
	const TourChoice *choice = DrawWeighted(it->second, fits);
	if (choice == nullptr) return std::nullopt;
	return *choice;
}

/** The town a peep on a trip came to, where it booked its bed or else the town nearest its target. */
static TownID TripTown(uint32_t index)
{
	auto stay = _peep_world.stays.find(index);
	if (stay != _peep_world.stays.end()) return stay->second.town;
	/* A day trip keeps no town. The nearest one is the plan's choice on all but about 1 trip in 70. */
	const Town *nearest = CalcClosestTownFromTile(_peep_world.peeps[index].target);
	return nearest != nullptr ? nearest->index : TownID::Invalid();
}

/**
 * Set off on a trip for the day or with a stay, to the family town on a family trip, else to a town drawn from the tourism choices of a stop near home.
 * A stay in the family town sleeps at the family's most of the time, and always when the town's beds are full.
 */
static void GoTour(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	const uint ticks_left = TicksUntilMidnight(_scaled_tick_counter);
	const bool family_trip = peep.purpose == PeepPurpose::Family;
	const PeepRideKind kind = family_trip ? PeepRideKind::Family : PeepRideKind::Trip;
	const bool holiday = HolidayTripToday(index);
	std::optional<TourChoice> choice;
	if (family_trip) {
		const FamilyChoice *stop = DrawFamilyVisit(peep, UINT_MAX).second;
		if (stop != nullptr) choice = TourChoice{stop->town, stop->station, peep.Appetite(), stop->weight, stop->ride_ticks};
	} else {
		choice = DrawTour(peep, ticks_left, holiday);
	}
	peep.purpose = PeepPurpose::Tour;
	/* So a trip on foot has no stop it got off at for the way home from a festival crowd. */
	peep.board_at = StationID::Invalid();
	const Station *destination = choice.has_value() ? Station::GetIfValid(choice->station) : nullptr;
	if (destination == nullptr) {
		/* With no town in reach the day goes on an ordinary outing. A family trip was planned with a route there, which is gone now. */
		_peep_trip_stats.tours_none++;
		if (family_trip) {
			const auto [miss, subject, where] = FamilyMiss(peep);
			NoteRideMissed(index, kind, miss, subject, where, 2);
			LoseHappiness(peep, HAPPINESS_MISSED_WISH);
		}
		peep.purpose = PeepPurpose::Leisure;
		GoOut(index);
		return;
	}
	const std::optional<uint> walk_halves = PlaceWalkHalves(WalkPairSite::Tour, peep.home, StationWalkTile(destination), PEEP_WALK_TILES);
	const bool walk = walk_halves.has_value();
	const bool overnight = holiday || (!walk && choice->ride_ticks + TOUR_VISIT_TICKS + TOUR_VISIT_JITTER_TICKS > ticks_left);
	peep.target = destination->xy;
	std::optional<PeepRide> ride;
	if (!walk) {
		const CargoType cargo = PeepCargo();
		PeepMissWhere tried;
		ride = FindRide(PeepHomeTown(peep), cargo, peep.home, peep.target, nullptr, nullptr, &tried);
		if (!ride.has_value() || !FindRide(PeepHomeTown(peep), cargo, peep.target, peep.home).has_value()) {
			_peep_trip_stats.tours_no_ride++;
			NoteTownTrip(index, false);
			NoteRideMissed(index, kind, ride.has_value() ? PeepMiss::NoReturn : PeepMiss::NoRoute, choice->town, ride.has_value() ? RideBackWhere(*ride) : tried, 2);
			LoseHappiness(peep, HAPPINESS_MISSED_WISH);
			ArriveHome(index);
			return;
		}
	}
	/* Beds come after the ride, so only a trip that could go counts towards the town's hotel demand. */
	bool with_family = false;
	if (overnight) {
		const Town *town = Town::GetIfValid(choice->town);
		auto guests = _peep_world.guests.find(choice->town);
		const uint32_t booked = guests != _peep_world.guests.end() ? guests->second : 0;
		const bool family_town = choice->town == peep.family;
		with_family = family_town && _peep_world.random.Next(100) < FAMILY_HOST_PERCENT;
		if (!with_family && (town == nullptr || booked >= PeepTownBeds(town))) {
			if (town != nullptr) {
				uint32_t &demand = _peep_world.hotel_demand[choice->town];
				demand = ClampTo<uint32_t>(static_cast<uint64_t>(demand) + HOTEL_DEMAND_PER_TRIP);
			}
			if (!family_town) {
				/* A trip to a full town is a missed wish, which the town figures count like one with no ride. */
				_peep_trip_stats.tours_full++;
				NoteTownTrip(index, false);
				NoteRideMissed(index, kind, PeepMiss::BedsFull, choice->town, {PeepMissPlace::Stop(destination->index), {}}, 2);
				LoseHappiness(peep, HAPPINESS_MISSED_WISH);
				ArriveHome(index);
				return;
			}
			with_family = true;
		}
	}
	if (peep.work != INVALID_TILE) _peep_trip_stats.worker_days_away++;
	const bool festival_town = IsPeepFestivalDay(choice->town, PeepToday());
	if (festival_town) _peep_trip_stats.tours_festival++;
	_peep_trip_stats.festival_trips[choice->town][festival_town ? 0 : 2]++;
	peep.family_visit = family_trip;
	if (overnight) {
		PeepStay &stay = _peep_world.stays[index];
		stay = PeepStay{choice->town};
		stay.with_family = with_family;
		if (holiday) {
			stay.nights = HOLIDAY_MIN_NIGHTS + static_cast<uint8_t>(_peep_world.random.Next(HOLIDAY_MAX_NIGHTS - HOLIDAY_MIN_NIGHTS + 1));
			_peep_trip_stats.holiday_stays++;
		}
		if (with_family) {
			_peep_trip_stats.family_stays++;
		} else {
			_peep_world.guests[choice->town]++;
		}
		_peep_trip_stats.tours_overnight++;
	} else {
		_peep_trip_stats.tours_day++;
	}
	if (walk) {
		_peep_trip_stats.walked++;
		Walk(index, peep.home, nullptr, walk_halves);
		return;
	}
	BeginRide(index, *ride, peep.home);
}

/** Set @p index off on a trip in the next morning's window. */
static void PlanTrip(uint32_t index)
{
	_peep_world.peeps[index].purpose = PeepPurpose::Tour;
	WakeAt(index, TimeInNextWindow(_scaled_tick_counter, TOUR_DEPART_EARLIEST_MINUTE, TOUR_DEPART_WINDOW_MINUTES));
}

/** Whether @p index takes a trip today, skipping work if @p busy. A trip sets off in the morning. */
static bool PlanTour(uint32_t index, bool busy)
{
	const Peep &peep = _peep_world.peeps[index];
	if (StaysInTown(peep)) return false;
	if (_peep_world.random.Next(10000) >= TourChance(peep, HasParkAtHome(peep), busy)) return false;
	PlanTrip(index);
	return true;
}

/** A guest settles in its bed and wakes the next morning, after at least #GUEST_MIN_SLEEP_TICKS. */
static void Sleep(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	peep.state = PeepState::Away;
	peep.place = GuestBed(index);
	peep.target = INVALID_TILE;
	EndStranding(index);
	/* After the morning's checkout window, so a guest who wakes for the evening never leaves at once. */
	const uint minute = PeepClockMinute();
	const TownID town = _peep_world.stays.find(index)->second.town;
	if (minute >= CHECKOUT_EARLIEST_MINUTE + CHECKOUT_WINDOW_MINUTES && IsPeepFestivalDay(town, PeepToday())) {
		const std::optional<ScaledTickCounter> evening = TimeInTodaysWindow(_scaled_tick_counter, FESTIVAL_EVENING_MINUTE, FESTIVAL_GUEST_WINDOW_MINUTES);
		if (evening.has_value()) {
			WakeAt(index, *evening);
			return;
		}
	}
	WakeAt(index, NextTimeInWindow(_scaled_tick_counter + GUEST_MIN_SLEEP_TICKS, CHECKOUT_EARLIEST_MINUTE, CHECKOUT_WINDOW_MINUTES));
}

/** A guest on a long trip takes its bed for 1 night up to a few, unless its summer holiday booked its nights, and goes out at once while the day allows. */
static void CheckIn(uint32_t index)
{
	PeepStay &stay = _peep_world.stays.find(index)->second;
	stay.bed = _peep_world.peeps[index].target;
	if (stay.nights == 0) stay.nights = static_cast<uint8_t>(1 + _peep_world.random.Next(TOUR_MAX_NIGHTS));
	const uint minute = PeepClockMinute();
	if (minute >= OUTING_DAY_EARLIEST_MINUTE && minute < GUEST_OUTING_LATEST_MINUTE) {
		GoOut(index);
		return;
	}
	Sleep(index);
}

/** Plan the day of @p index, who has no job, from the morning or after breakfast: an errand, an outing, a dog's morning walk, else the rest of the day (#PlanAfternoon). */
static void PlanFreeDay(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	if (const std::optional<PeepPurpose> errand = ErrandToday(index)) {
		peep.purpose = *errand;
		WakeAt(index, TimeInNextWindow(_scaled_tick_counter, SHOP_EARLIEST_MINUTE, SHOP_WINDOW_MINUTES));
		return;
	}
	if (_peep_world.random.Next(100) < OUTING_DAY_PERCENT) {
		peep.purpose = PeepPurpose::Leisure;
		/* Only a night owl without a job goes out at night. One with a job off for the day goes out by day. */
		if (!KeepsToClock(peep)) {
			WakeAt(index, TimeInNextWindow(_scaled_tick_counter, OUTING_NIGHT_EARLIEST_MINUTE, OUTING_NIGHT_WINDOW_MINUTES));
		} else {
			WakeAt(index, TimeInNextWindow(_scaled_tick_counter, OUTING_DAY_EARLIEST_MINUTE, OUTING_DAY_WINDOW_MINUTES));
		}
		return;
	}
	const ScaledTickCounter departure = NextDeparture(peep, _scaled_tick_counter);
	if (PeepHasDog(index) && PlanStroll(index, DOG_MORNING_EARLIEST_MINUTE, DOG_MORNING_WINDOW_MINUTES, departure)) return;
	if (PlanAfternoon(index, departure, false)) return;
	WakeAt(index, departure);
}

/** Plan a day without work or school, as a peep without a job does: a trip, a retiree's breakfast at the bar, else the free day (#PlanFreeDay). */
static void PlanDayOff(uint32_t index)
{
	if (PlanTour(index, false)) return;
	if (PlanBreakfast(index)) return;
	PlanFreeDay(index);
}

/** Wake the day worker @p index in a peep hour to look for a ride to work again, while that is still before #RETRY_LATEST_MINUTE. Returns whether it will. */
static bool PlanRetry(uint32_t index)
{
	const ScaledTickCounter at = _scaled_tick_counter + PEEP_TICKS_PER_HOUR;
	if (at / PEEP_TICKS_PER_DAY != PeepToday() || at % PEEP_TICKS_PER_DAY > RETRY_LATEST_MINUTE * PEEP_TICKS_PER_MINUTE) return false;
	Peep &peep = _peep_world.peeps[index];
	peep.purpose = PeepPurpose::Retry;
	peep.target = INVALID_TILE;
	WakeAt(index, at);
	return true;
}

/**
 * The hourly look of @p index for a ride to work after a morning that found none, or for its way to a job it was hired into since. The morning counted
 * any miss, so a late ride only counts as boarded, and a day that gives up counts in the town figures once.
 */
static void RetryCommute(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	peep.purpose = PeepPurpose::Work;
	if (peep.work == INVALID_TILE) {
		NoteTownTrip(index, false);
		ArriveHome(index);
		return;
	}
	_peep_trip_stats.retries++;
	/* Only a worker hired since its morning (#StartNewJob) kept a walk, since a morning with a walk walks. */
	const std::optional<uint> walk = PeepCommuteWalk(peep, WalkPairSite::Commute);
	if (walk.has_value()) {
		_peep_trip_stats.walked++;
		peep.skipped_days = 0;
		peep.target = peep.work;
		Walk(index, peep.home, nullptr, walk);
		return;
	}
	const CargoType cargo = PeepCargo();
	TileIndex no_station_at = INVALID_TILE;
	const std::optional<PeepRide> ride = FindRide(PeepHomeTown(peep), cargo, peep.home, peep.work, nullptr, &no_station_at);
	if (ride.has_value() && FindRide(PeepHomeTown(peep), cargo, peep.work, peep.home).has_value()) {
		_peep_trip_stats.late_rides++;
		peep.skipped_days = 0;
		peep.target = peep.work;
		BeginRide(index, *ride, peep.home);
		return;
	}
	if (no_station_at == INVALID_TILE && PlanRetry(index)) return;
	NoteTownTrip(index, false);
	ArriveHome(index);
}

/** How a roster worker gets to its duty, and how long before its start it leaves for it. */
struct DutyWay {
	std::optional<uint> walk;      ///< Half tiles of a walk there.
	std::optional<PeepRide> ride;  ///< A ride there, when no walk.
	std::optional<PeepCarWay> car; ///< A drive there in its own car, which then comes before the ride.
	TileIndex no_station_at = INVALID_TILE;
	PeepMissWhere where;           ///< The ride's stops, else the ends tried, for a miss.
	bool unserved = false;         ///< No service takes the ride in time, so the employer drives where it can.
	bool no_return = false;        ///< No route takes it home from a shift plant's duty.
	bool home_unserved = false;    ///< A route takes it home from a shift plant's duty, but no service when the duty ends.
	bool skips = false;            ///< Nothing gets it to the duty in time, or home from a shift plant's, so it stays home.
	bool on_foot = false;          ///< A driver with no ride walks all the way, since no employer car carries drivers.
	uint64_t lead = 0;
};

/** The hops of @p route from @p board with the time each takes, or none where a stop left its network. */
static std::vector<PeepRouteHop> RouteHops(CargoType cargo, const Station *board, const CargoRoute &route)
{
	const LinkGraphID network = board->goods[cargo].link_graph;
	std::vector<PeepRouteHop> hops;
	const Station *from = board;
	for (const StationID hop : route.hops) {
		const Station *to = Station::GetIfValid(hop);
		if (to == nullptr || to->goods[cargo].link_graph != network) return {};
		hops.push_back({hop, LinkTicks(*LinkGraph::Get(network), cargo, from, to)});
		from = to;
	}
	return hops;
}

/**
 * When a roster worker must be at @p ride's first stop to get to its last by @p arrive_by, 10 minutes early where it can.
 * Its packet draws one of its planned routes, so the answer fits the one that leaves first among those in time.
 * @return None when nothing that leaves from @p earliest on gets it there in time.
 */
static std::optional<ScaledTickCounter> LatestBoarding(CargoType cargo, const PeepRide &ride, ScaledTickCounter earliest, ScaledTickCounter arrive_by)
{
	const GoodsEntry &ge = ride.board->goods[cargo];
	if (ge.data == nullptr || !LinkGraph::IsValidID(ge.link_graph)) return std::nullopt;
	std::optional<ScaledTickCounter> boards;
	for (const auto &[id, route] : ge.data->routes) {
		if (!route.Usable() || route.flow == 0 || route.Destination() != ride.alight->index || ge.IsLinkRestricted(cargo, route.FirstHop())) continue;
		const std::vector<PeepRouteHop> hops = RouteHops(cargo, ride.board, route);
		if (hops.empty()) continue;
		for (const uint64_t slack : {static_cast<uint64_t>(ROSTER_WALK_SLACK_TICKS), uint64_t{0}}) {
			const std::optional<ScaledTickCounter> leaves = LatestPeepRouteBoarding(cargo, ride.board->index, hops, earliest, arrive_by - std::min(arrive_by, slack));
			if (!leaves.has_value()) continue;
			boards = std::min(boards.value_or(*leaves), *leaves);
			break;
		}
	}
	return boards;
}

/** Whether a service takes @p ride, the way home to @p home from a duty at @p place that ends at @p end, within #ROSTER_PLAN_TICKS. */
static bool ServedHome(const PeepRide &ride, TileIndex place, ScaledTickCounter end)
{
	return LatestBoarding(PeepCargo(), ride, end + WalkTicks(place, ride.board->xy), end + ROSTER_PLAN_TICKS).has_value();
}

/** How long before a duty at @p place a worker from @p home leaves in its employer's car. */
static uint64_t EmployerCarLead(TileIndex home, TileIndex place)
{
	return std::min<uint64_t>(DistanceManhattan(home, place) * EMPLOYER_CAR_TICKS_PER_TILE, MAX_WALK_TICKS) + ROSTER_WALK_SLACK_TICKS;
}

/**
 * The way the roster worker @p peep without a car takes from home to its duty at @p place, and the lead it leaves with. The employer drives where no service gets it
 * in, unless that takes over #ROSTER_PLAN_TICKS. A shift plant's employer never drives, so its duty needs a service there and one home after it.
 * @param peep The worker, or a peep that weighs a job there.
 * @param walk The half tiles of its walk there, none when it must ride.
 * @param place Where the duty starts.
 * @param start When the duty starts.
 * @param end When it ends.
 * @param now The tick from which a run can still be caught, 0 to weigh a job by its timetable alone.
 */
static DutyWay FindLineDutyWay(const Peep &peep, std::optional<uint> walk, TileIndex place, ScaledTickCounter start, ScaledTickCounter end, ScaledTickCounter now)
{
	DutyWay way;
	way.walk = walk;
	if (way.walk.has_value()) {
		way.lead = HalvesWalkTicks(*way.walk) + ROSTER_WALK_SLACK_TICKS;
		return way;
	}
	const CargoType cargo = PeepCargo();
	way.ride = FindRide(PeepHomeTown(peep), cargo, peep.home, place, nullptr, &way.no_station_at, &way.where);
	if (way.ride.has_value()) {
		way.where = RideWhere(*way.ride);
		const uint walk_there = WalkTicks(peep.home, way.ride->board->xy);
		const uint walk_on = WalkTicks(way.ride->alight->xy, place);
		if (peep.driver) {
			/* An estimate with the leg twice, for the wait, since a driver goes by van and a long lead asks for one apart from the others of its hour. */
			way.lead = walk_there + 2 * LegTicks(cargo, *way.ride) + walk_on + ROSTER_RIDE_SLACK_TICKS;
			way.unserved = !PeepStationServedAt(way.ride->board->index, ClockMinuteOf(start > way.lead ? start - way.lead : 0));
		} else {
			const ScaledTickCounter plans_from = std::max<ScaledTickCounter>(now, start > ROSTER_PLAN_TICKS ? start - ROSTER_PLAN_TICKS : 0);
			const std::optional<ScaledTickCounter> boards = LatestBoarding(cargo, *way.ride, plans_from + walk_there, start - std::min<uint64_t>(start, walk_on));
			if (boards.has_value()) way.lead = start - *boards + walk_there + ROSTER_WALK_SLACK_TICKS;
			way.unserved = !boards.has_value();
		}
		if (!way.unserved && !IsPlantDuty(place)) return way;
		if (!way.unserved) {
			const std::optional<PeepRide> back = FindRide(PeepHomeTown(peep), cargo, place, peep.home);
			way.no_return = !back.has_value();
			way.home_unserved = back.has_value() && !ServedHome(*back, place, end);
			way.skips = way.no_return || way.home_unserved;
			if (way.no_return) way.where = RideBackWhere(*way.ride);
			if (way.home_unserved) way.where = RideWhere(*back);
			return way;
		}
	}
	if (peep.driver) {
		way.on_foot = true;
		/* Timed as Walk times it: the walk found, which a river or a railway makes longer, else the straight line. */
		const std::optional<uint> halves = PlaceWalkHalves(WalkPairSite::WalkTime, peep.home, place, WalkTiles(peep));
		way.lead = (halves.has_value() ? HalvesWalkTicks(*halves) : WalkTicks(peep.home, place)) + ROSTER_WALK_SLACK_TICKS;
		return way;
	}
	way.lead = EmployerCarLead(peep.home, place);
	way.skips = IsPlantDuty(place) || way.lead > ROSTER_PLAN_TICKS;
	return way;
}

/** The half tiles of the roster worker @p peep's walk to its duty at @p place, none when it must ride. The walk to its workplace is kept as its commute. */
static std::optional<uint> DutyWalk(Peep &peep, TileIndex place)
{
	if (place != peep.work) return PlaceWalkHalves(WalkPairSite::WalkTime, peep.home, place, PEEP_WALK_TILES);
	const std::optional<uint> walk = LookUpCommute(peep, WalkPairSite::Commute);
	KeepCommute(peep, walk);
	return walk;
}

/** The way the roster worker @p index takes to its duty, its own car where it has one and no service is quick enough, else as #FindLineDutyWay. */
static DutyWay FindDutyWay(uint32_t index, TileIndex place, ScaledTickCounter start, ScaledTickCounter end, ScaledTickCounter now)
{
	Peep &peep = _peep_world.peeps[index];
	DutyWay way = FindLineDutyWay(peep, DutyWalk(peep, place), place, start, end, now);
	if (way.walk.has_value() || !OwnsPeepCar(index)) return way;
	const bool rides = way.ride.has_value() && !way.unserved && !way.skips;
	const std::optional<uint64_t> ride_ticks = rides ? std::optional{LegTicks(PeepCargo(), *way.ride)} : std::nullopt;
	way.car = FindCarWay(index, peep.home, place, ride_ticks);
	if (!way.car.has_value()) return way;
	way.skips = false;
	way.lead = way.car->drive + ROSTER_RIDE_SLACK_TICKS;
	return way;
}

PeepDutyWay PeekPeepDutyWay(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	const PeepSeat *seat = IsPeepRosterWorker(peep) ? FindPeepSeat(index) : nullptr;
	const bool planned = seat != nullptr && seat->duty_end > _scaled_tick_counter && seat->duty_place != INVALID_TILE;
	if (!planned || peep.driver || peep.state != PeepState::Home) return PeepDutyWay::None;
	if (PeekPeepWalk(peep, peep.home, seat->duty_place).has_value()) return PeepDutyWay::Walk;

	const uint64_t moved = _peep_trip_stats.rating_moved;
	const DutyWay way = FindLineDutyWay(peep, std::nullopt, seat->duty_place, seat->duty_start, seat->duty_end, _scaled_tick_counter);
	_peep_trip_stats.rating_moved = moved;
	const bool rides = way.ride.has_value() && !way.unserved && !way.skips;
	const std::optional<uint64_t> ride_ticks = rides ? std::optional{LegTicks(PeepCargo(), *way.ride)} : std::nullopt;
	if (OwnsPeepCar(index) && PeekCarWay(index, peep.home, seat->duty_place, ride_ticks).has_value()) return PeepDutyWay::Car;
	if (rides) return PeepDutyWay::Ride;
	if (!way.skips) return PeepDutyWay::Driven;
	return way.no_return || way.home_unserved ? PeepDutyWay::NoRideHome : PeepDutyWay::NoRideIn;
}

/**
 * Whether no shift at the site @p tile, beyond a walk from @p peep's home, has a way in by its start and home again, so the peep will only miss days
 * there. A day job and a company site its employer can drive it to in time always have one.
 */
static bool ShiftsOutOfReach(const Peep &peep, TileIndex tile)
{
	if (!IsPlantDuty(tile) && EmployerCarLead(peep.home, tile) <= ROSTER_PLAN_TICKS) return false;
	const std::vector<PeepDutyTime> shifts = PeepSiteShifts(tile);
	if (shifts.empty()) return false;
	/* A new line joins the stops before the plan routes over it, so a missing route counts only for a peep that quit such a job. */
	if (!HasRidesBothWays(peep, tile)) return peep.checks_rides;
	return std::ranges::all_of(shifts, [&](const PeepDutyTime &shift) { return FindLineDutyWay(peep, std::nullopt, tile, shift.start, shift.end, 0).skips; });
}

/** The worker @p index quits a job no ride gets it to. From now on it wants a planned ride before it takes an industry job. */
static void QuitOutOfReach(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	peep.skipped_days = 0;
	peep.checks_rides = true;
	NoteQuitNews(peep.work);
	LoseJob(index);
}

/** Count a day @p index could not get to work. After #QUIT_AFTER_SKIPPED_DAYS in a row it quits, and this returns true. */
static bool SkipWorkDay(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	LoseHappiness(peep, HAPPINESS_SKIPPED_TRIP);
	if (++peep.skipped_days < QUIT_AFTER_SKIPPED_DAYS) return false;
	if (IsIndustryJob(peep.work) || IsPeepRosterWorker(peep)) {
		QuitOutOfReach(index);
		return true;
	}
	peep.skipped_days = 0;
	LoseJob(index);
	return true;
}

static void SetOffForDuty(uint32_t index, const DutyWay &way);

/**
 * The roster worker @p index stays home from the duty in @p seat, which @p way finds nothing to take it to in time or home from, as a day worker skips
 * its day, and after #QUIT_AFTER_SKIPPED_DAYS in a row quits for a job it can reach.
 */
static void SkipDuty(uint32_t index, PeepSeat &seat, const DutyWay &way)
{
	Peep &peep = _peep_world.peeps[index];
	const ScaledTickCounter end = seat.duty_end;
	const TileIndex place = seat.duty_place;
	/* Kept with no place, so a rota change before its start plans it no second time and the day's shifts count it as missed. */
	seat.duty_place = INVALID_TILE;
	seat.bad_shifts++;
	_peep_trip_stats.roster_skipped++;
	if (ClockMinuteOf(seat.duty_start) < 12 * 60) _peep_trip_stats.roster_skipped_early++;
	if (way.no_station_at != INVALID_TILE) {
		NoteRideMissed(index, PeepRideKind::Work, NoStationMiss(peep, way.no_station_at), PlaceTown(way.no_station_at), way.where, 2);
	} else {
		const PeepMiss miss = way.no_return ? PeepMiss::NoReturn : way.home_unserved ? PeepMiss::NoRideAfterEnd : way.unserved ? PeepMiss::NoRideByStart : PeepMiss::NoRoute;
		NoteRideMissed(index, PeepRideKind::Work, miss, PlaceTown(place), way.where, 2);
	}
	NoteTownTrip(index, false);
	peep.target = INVALID_TILE;
	if (SkipWorkDay(index)) {
		ArriveHome(index);
		return;
	}
	/* From the duty's end, since the next duty from now is the one it skips. */
	WakeAt(index, NextRosterWake(index, end));
}

/**
 * The roster worker @p index woken at home: on a rest day it plans the day, else it plans its way to its next duty and waits until it must leave, then
 * goes on foot, by ride, or driven by its employer when no ride serves that hour (DESIGN.md Transport staff rebalance, Shifts). It stays home when
 * none of them gets it in on time.
 */
static void DepartForDuty(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	PeepSeat &seat = *FindPeepSeat(index);
	const ScaledTickCounter now = _scaled_tick_counter;
	if (seat.bad_shifts >= QUIT_AFTER_SKIPPED_DAYS) {
		_peep_trip_stats.roster_late_quits++;
		Debug(misc, 3, "peeps,late quit,peep {},work {},{},home {},{}", index, TileX(peep.work), TileY(peep.work), TileX(peep.home), TileY(peep.home));
		QuitOutOfReach(index);
		ArriveHome(index);
		return;
	}
	/* A driver whose vehicle is gone drops the duty it planned, so it plans again. */
	if (seat.duty_end > now && peep.driver && DriverVehicleGone(index, seat.duty_vehicle)) DropPeepDuty(seat);
	/* A driver back from a trip takes back a duty nobody covers. */
	if (peep.driver) DriverTakesBack(index);
	const bool planned = seat.duty_end > now;
	/* Home early from a duty it gave up, it waits for the next. */
	if (planned && seat.duty_place == INVALID_TILE) {
		peep.target = INVALID_TILE;
		WakeAt(index, NextRosterWake(index, seat.duty_end));
		return;
	}
	if (!planned) {
		if (peep.driver && PlanDriverHoliday(index)) return;
		const std::optional<PeepDutyTime> duty = NextPeepDuty(index, now);
		if (!duty.has_value() || duty->start > now + RosterPlanAhead(index, *duty)) {
			if (!PeepRestsAt(index, now)) {
				WakeAt(index, NextDeparture(peep, now));
				return;
			}
			_peep_trip_stats.roster_rest_days++;
			PlanFreeDay(index);
			/* A plan for a window that passed today moves to the next day, where the duty comes first. */
			if (duty.has_value() && peep.state == PeepState::Home && DutyBeforeOuting(index, *duty)) {
				UnlinkFromWheel(index);
				peep.purpose = PeepPurpose::Work;
				WakeAt(index, NextDeparture(peep, now));
			}
			return;
		}
		if (peep.driver && DriverCannotReach(index)) {
			LetUnreachableDriverGo(index);
			WakeAt(index, NextDeparture(peep, now));
			return;
		}
		/* Its vehicle can start again before the roster drops the duty, so it looks hourly rather than going in for nothing. */
		if (peep.driver && DriverVehicleGone(index, duty->vehicle)) {
			WakeAt(index, std::min<ScaledTickCounter>(duty->end, now + PEEP_TICKS_PER_HOUR));
			return;
		}
		/* Home only once its duty is under way, back from a trip or a late outing, it misses that duty and plans for the next. A driver goes late, since its vehicle waits for it. */
		if (duty->start < now && !peep.driver) {
			_peep_trip_stats.roster_missed++;
			/* One hired in the middle of a shift held none before, so it missed nothing. */
			if (seat.duty_end != 0) seat.bad_shifts++;
			HoldPeepDuty(seat, *duty, INVALID_TILE);
			WakeAt(index, NextRosterWake(index, duty->end));
			return;
		}
		/* A standby that covered a driver away today is off its own standby duty. */
		if (peep.driver && DriverCoveredToday(seat, *duty)) {
			HoldPeepDuty(seat, *duty, INVALID_TILE);
			WakeAt(index, NextRosterWake(index, duty->end));
			return;
		}
		HoldPeepDuty(seat, *duty, duty->place);
		if (peep.driver) seat.duty_place = DriverDutyPlace(seat, duty->place);
	} else if (peep.driver) {
		/* Its vehicle can have left the depot or come back since the duty was planned. */
		seat.duty_place = DriverDutyPlace(seat, seat.duty_place);
	}
	DutyWay way = FindDutyWay(index, seat.duty_place, seat.duty_start, seat.duty_end, now);
	if (peep.driver) way.lead += DriverReliefLead(seat);
	/* A driver goes by van, planned at the fixed lead plus its round's extra with the others of that time, and goes its own way only once no van takes it. */
	const bool by_van = peep.driver && PeepVansRun();
	const ScaledTickCounter arrive_by = seat.duty_start - DriverReliefLead(seat);
	const ScaledTickCounter van_plan = by_van ? PeepVanPlanTick(arrive_by, PeepVanExtraLead(peep.work, peep.home, seat.duty_place)) : 0;
	/* Woken early, by a plan or an outing that came home, it waits until it must leave. */
	if (seat.duty_start > now + way.lead) {
		peep.target = INVALID_TILE;
		ScaledTickCounter wake = seat.duty_start - way.lead;
		if (by_van && now < van_plan) {
			wake = std::min(wake, van_plan);
		} else if (by_van) {
			QueuePeepDriverTrip(PeepDriverTrip{index, peep.work, seat.duty_place, arrive_by, false});
		}
		WakeAt(index, wake);
		return;
	}
	if (way.skips) {
		SkipDuty(index, seat, way);
		return;
	}
	if (by_van) {
		peep.target = INVALID_TILE;
		QueuePeepDriverTrip(PeepDriverTrip{index, peep.work, seat.duty_place, arrive_by, false});
		WakeAfter(index, 1);
		return;
	}
	SetOffForDuty(index, way);
}

/** Send @p index, a roster worker at home due to leave now, to its duty along @p way. */
static void SetOffForDuty(uint32_t index, const DutyWay &way)
{
	Peep &peep = _peep_world.peeps[index];
	const PeepSeat &seat = *FindPeepSeat(index);
	_peep_trip_stats.work_trips[PeepWeekday(PeepToday())]++;
	peep.target = seat.duty_place;
	if (way.car.has_value()) {
		NoteTownTrip(index, false);
		SetOffByCar(index, peep.home, *way.car);
		return;
	}
	peep.skipped_days = 0;
	if (way.walk.has_value()) {
		_peep_trip_stats.walked++;
		Walk(index, peep.home, nullptr, way.walk);
		return;
	}
	if (way.ride.has_value() && !way.unserved) {
		BeginRide(index, *way.ride, peep.home);
		return;
	}
	if (peep.driver) {
		_peep_trip_stats.walked++;
		Walk(index, peep.home);
		return;
	}
	_peep_trip_stats.roster_driven++;
	if (way.unserved) {
		_peep_trip_stats.roster_unserved++;
	} else {
		NoteTownTrip(index, false);
		if (way.no_station_at != INVALID_TILE) {
			NoteRideMissed(index, PeepRideKind::Work, NoStationMiss(peep, way.no_station_at), PlaceTown(way.no_station_at), way.where);
		} else {
			NoteRideMissed(index, PeepRideKind::Work, PeepMiss::NoRoute, PlaceTown(seat.duty_place), way.where);
		}
	}
	EmployerDrive(index, peep.home, 0);
}

/** The minute platform crew still waiting at the crew dock give up on the day's crew boat, a while after its latest sailing. */
static constexpr uint CREW_DOCK_GIVE_UP_MINUTE = 11 * 60 + 30;
/** The minute crew aboard a platform wake each day to check their rota. */
static constexpr uint PLATFORM_WAKE_MINUTE = 7 * 60;

/**
 * Platform crew at home: on its stay it heads for the crew dock to wait for the crew boat (DESIGN.md Sea industries), and off it, or with no way there,
 * the day is its own. Returns false for anyone not on a platform's rota.
 */
static bool DepartForPlatform(uint32_t index)
{
	const std::optional<PeepPlatformDuty> duty = PeepPlatformDutyOf(index);
	if (!duty.has_value()) return false;
	Peep &peep = _peep_world.peeps[index];
	const Station *dock = Station::GetIfValid(duty->dock);
	if (duty->on_duty && dock != nullptr) {
		peep.purpose = PeepPurpose::Platform;
		if (HeadFor(index, PeepCrewDockTile(dock), peep.home, nullptr)) {
			peep.skipped_days = 0;
			return true;
		}
		peep.purpose = PeepPurpose::Work;
		peep.target = INVALID_TILE;
		/* A crew member who lost every way to the dock quits as any worker would, so the rota hires someone who can come. */
		if (++peep.skipped_days >= QUIT_AFTER_SKIPPED_DAYS) {
			QuitOutOfReach(index);
			ArriveHome(index);
			return true;
		}
	}
	PlanDayOff(index);
	return true;
}

/** Platform crew reached the crew dock, where it waits for the day's crew boat until #CREW_DOCK_GIVE_UP_MINUTE. */
static void WaitForCrewBoat(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	peep.state = PeepState::AtWork;
	peep.place = peep.target;
	peep.target = INVALID_TILE;
	const ScaledTickCounter give_up = PeepToday() * PEEP_TICKS_PER_DAY + CREW_DOCK_GIVE_UP_MINUTE * PEEP_TICKS_PER_MINUTE;
	WakeAt(index, give_up > _scaled_tick_counter ? give_up : _scaled_tick_counter + PEEP_TICKS_PER_HOUR);
}

/** Platform crew off a boat away from its crew dock: a standby vessel brings it in, so it is home at once, or leaves the map with its home gone. */
static void PlatformCrewHomeAtOnce(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	if (peep.home == INVALID_TILE) {
		LoseJob(index);
		FreePeep(index);
		return;
	}
	peep.purpose = PeepPurpose::Work;
	peep.target = peep.home;
	ArriveHome(index);
}

void SendPlatformCrewHome(uint32_t index)
{
	UnlinkFromWheel(index);
	PlatformCrewHomeAtOnce(index);
}

void LandPlatformCrew(uint32_t index, TileIndex crew_tile)
{
	UnlinkFromWheel(index);
	Peep &peep = _peep_world.peeps[index];
	peep.state = PeepState::AtWork;
	peep.purpose = PeepPurpose::Platform;
	peep.place = crew_tile;
	peep.target = INVALID_TILE;
	peep.starting = false;
	WakeAt(index, (PeepToday() + 1) * PEEP_TICKS_PER_DAY + PLATFORM_WAKE_MINUTE * PEEP_TICKS_PER_MINUTE);
}

void LandCrewAtDock(uint32_t index, const Station *dock)
{
	UnlinkFromWheel(index);
	Peep &peep = _peep_world.peeps[index];
	const TileIndex wait_tile = PeepCrewDockTile(dock);
	peep.place = wait_tile;
	peep.purpose = PeepPurpose::Work;
	if (peep.home == INVALID_TILE) {
		LoseJob(index);
		FreePeep(index);
		return;
	}
	HeadHome(index, wait_tile, nullptr);
}

/**
 * Platform crew woke. On the crew boat, it stays. Aboard the platform, it stays through its stay and a day past it waiting for a boat before a
 * standby vessel brings it in. At the crew dock, which no boat left from with it, it goes home and tries again the next morning.
 */
static void WakePlatformCrew(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	if (OnPeepCrewBoat(index)) {
		WakeAfter(index, PEEP_TICKS_PER_HOUR);
		return;
	}
	if (!IsTileType(peep.place, TileType::Station)) {
		const std::optional<PeepPlatformDuty> duty = PeepPlatformDutyOf(index);
		if (duty.has_value() && peep.place == duty->crew_tile && (duty->on_duty || duty->days_off < 2)) {
			WakeAt(index, (PeepToday() + 1) * PEEP_TICKS_PER_DAY + PLATFORM_WAKE_MINUTE * PEEP_TICKS_PER_MINUTE);
			return;
		}
		PlatformCrewHomeAtOnce(index);
		return;
	}
	peep.purpose = PeepPurpose::Work;
	if (peep.home == INVALID_TILE) {
		LoseJob(index);
		FreePeep(index);
		return;
	}
	HeadHome(index, peep.place, nullptr);
}

static void Depart(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	if (peep.purpose == PeepPurpose::Van) {
		OnVanPeepWoke(index);
		return;
	}
	if (peep.purpose == PeepPurpose::Retry) {
		RetryCommute(index);
		return;
	}
	if (peep.purpose == PeepPurpose::Leisure) {
		GoOut(index);
		return;
	}
	if (peep.purpose == PeepPurpose::Tour || peep.purpose == PeepPurpose::Family) {
		GoTour(index);
		return;
	}
	if (peep.purpose == PeepPurpose::Shop) {
		GoShop(index);
		return;
	}
	if (peep.purpose == PeepPurpose::Stroll) {
		GoStroll(index);
		return;
	}
	if (peep.purpose == PeepPurpose::Bar) {
		GoBar(index);
		return;
	}
	if (IsErrand(peep.purpose)) {
		GoErrand(index);
		return;
	}
	const uint64_t today = PeepToday();
	if (AttendsClass(peep)) {
		if (!IsPeepSchoolDay(today)) {
			PlanDayOff(index);
		} else if (peep.Age() == PeepAge::Kid) {
			GoSchool(index);
		} else {
			GoStudy(index);
		}
		return;
	}
	if (peep.work == INVALID_TILE) {
		if (peep.seeks_work && TakeJob(index)) {
			WakeAt(index, NextDeparture(peep, _scaled_tick_counter));
			return;
		}
		PlanDayOff(index);
		return;
	}
	if (DepartForPlatform(index)) return;
	if (HolidayOn(index, today)) {
		_peep_trip_stats.holidays++;
		PlanTrip(index);
		return;
	}
	if (FindPeepSeat(index) != nullptr) {
		DepartForDuty(index);
		return;
	}
	if (!PeepBusyOn(peep, today)) {
		PlanDayOff(index);
		return;
	}
	MaybeSwitchToIndustry(index);
	if (PlanTour(index, true)) {
		_peep_trip_stats.days_off++;
		return;
	}
	_peep_trip_stats.work_trips[PeepWeekday(today)]++;
	if (IsTileType(peep.work, TileType::House) && IsPeepShopHouse(HouseSpec::Get(GetHouseType(peep.work)))) {
		_peep_trip_stats.shop_work_trips[PeepWeekday(today)]++;
		if (peep.work != peep.home) _peep_trip_stats.shop_outside_trips[PeepWeekday(today)]++;
	}
	if (peep.work == peep.home) {
		/* The shop downstairs. */
		KeepCommute(peep, 0);
		_peep_trip_stats.walked++;
		peep.skipped_days = 0;
		StartShift(index);
		return;
	}
	peep.target = peep.work;
	/* The daily check of the kept commute, so a walk a railway cut rides or finds another job from today, and a new crossing walks. */
	const bool walk_broke = peep.commute != PEEP_COMMUTE_UNSET && peep.commute != PEEP_COMMUTE_RIDE;
	const std::optional<uint> walk = LookUpCommute(peep, WalkPairSite::Commute);
	KeepCommute(peep, walk);
	if (walk.has_value()) {
		_peep_trip_stats.walked++;
		peep.skipped_days = 0;
		Walk(index, peep.home, nullptr, walk);
		return;
	}
	if (walk_broke) _peep_trip_stats.walks_broken++;
	const CargoType cargo = PeepCargo();
	TileIndex no_station_at = INVALID_TILE;
	PeepMissWhere tried;
	const std::optional<PeepRide> ride = FindRide(PeepHomeTown(peep), cargo, peep.home, peep.work, nullptr, &no_station_at, &tried);
	/* Nobody sets off without a ride back, but for a night worker, whom the employer drives home. */
	const bool can_return = ride.has_value() && (peep.night_shift || FindRide(PeepHomeTown(peep), cargo, peep.work, peep.home).has_value());
	const std::optional<uint64_t> ride_ticks = can_return ? std::optional{LegTicks(cargo, *ride)} : std::nullopt;
	if (const std::optional<PeepCarWay> way = FindCarWay(index, peep.home, peep.work, ride_ticks); way.has_value()) {
		NoteTownTrip(index, false);
		SetOffByCar(index, peep.home, *way);
		return;
	}
	if (peep.night_shift) {
		/* The employer drives a night worker the network fails, so a ride there is enough. */
		peep.skipped_days = 0;
		if (walk_broke) _peep_trip_stats.walks_broke_ride++;
		if (ride.has_value()) {
			BeginRide(index, *ride, peep.home);
			return;
		}
		_peep_trip_stats.driven++;
		NoteTownTrip(index, false);
		if (no_station_at != INVALID_TILE) {
			NoteRideMissed(index, PeepRideKind::Work, NoStationMiss(peep, no_station_at), PlaceTown(no_station_at), tried);
		} else {
			NoteRideMissed(index, PeepRideKind::Work, PeepMiss::NoRoute, PlaceTown(peep.work), tried);
		}
		EmployerDrive(index, peep.home, 0);
		return;
	}
	if (can_return) {
		if (walk_broke) _peep_trip_stats.walks_broke_ride++;
		peep.skipped_days = 0;
		BeginRide(index, *ride, peep.home);
		return;
	}
	/* A walk to work a railway laid through town cut leaves a job a ride might never reach, so the peep looks for one it can walk or ride to at once,
	 * and a peep near its job with no walk there again on each later day it skips. */
	if (walk_broke || (peep.skipped_days > 0 && PlaceWalkNear(peep.home, peep.work, PEEP_WALK_TILES))) {
		if (TakeJob(index, true)) {
			_peep_trip_stats.walk_job_switches[walk_broke ? 0 : 1]++;
			peep.skipped_days = 0;
			WakeAt(index, NextDeparture(peep, _scaled_tick_counter));
			return;
		}
		if (walk_broke) _peep_trip_stats.walks_broke_skipped++;
	}
	if (no_station_at != INVALID_TILE) {
		_peep_trip_stats.no_station++;
		NoteRideMissed(index, PeepRideKind::Work, NoStationMiss(peep, no_station_at), PlaceTown(no_station_at), tried, 2);
	} else if (!ride.has_value()) {
		_peep_trip_stats.no_route++;
		NoteRideMissed(index, PeepRideKind::Work, PeepMiss::NoRoute, PlaceTown(peep.work), tried, 2);
	} else {
		_peep_trip_stats.no_return++;
		NoteRideMissed(index, PeepRideKind::Work, PeepMiss::NoReturn, PlaceTown(peep.work), RideBackWhere(*ride), 2);
	}
	SkipWorkDay(index);
	/* A route that appears later this morning still takes it to work (DESIGN.md Same-day riders). One with no stop at home or work waits for tomorrow. */
	if (no_station_at == INVALID_TILE && peep.work != INVALID_TILE && PlanRetry(index)) return;
	NoteTownTrip(index, false);
	ArriveHome(index);
}

/**
 * A tourist arriving in @p town eats a tasting meal once in the visit, at the drawing restaurant nearest @p at, with odds of the restaurants' share of
 * the town's pull this month (DESIGN.md Restaurants as attractions).
 */
static void TasteRestaurant(TownID town, TileIndex at)
{
	if (town == TownID::Invalid()) return;
	const uint32_t share = PeepRestaurantPullShare(town);
	if (share == 0 || _peep_world.random.Next(65536) >= share) return;
	ServePeepTastingMeal(town, at);
}

static void Arrive(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	if (peep.happiness < UINT8_MAX) peep.happiness++;
	if (peep.purpose == PeepPurpose::Van) {
		OnVanPeepArrived(index);
		return;
	}
	if (peep.purpose == PeepPurpose::Platform && peep.target != peep.home) {
		WaitForCrewBoat(index);
		return;
	}
	/* Before home, since one who works at home goes back to work there after lunch. */
	if (peep.purpose == PeepPurpose::Lunch) {
		ArriveForLunch(index);
		return;
	}
	if (peep.target == peep.home) {
		ArriveHome(index);
		return;
	}
	if (peep.purpose == PeepPurpose::Bar) {
		SitAtBar(index);
		return;
	}
	if (peep.purpose == PeepPurpose::School) {
		StartSchool(index);
		return;
	}
	if (peep.purpose == PeepPurpose::Escort) {
		ArriveWithKid(index);
		return;
	}
	if (const TileIndex bed = GuestBed(index); bed != INVALID_TILE) {
		if (peep.target == bed) {
			Sleep(index);
		} else {
			StartVisit(index);
		}
		return;
	}
	if (peep.purpose == PeepPurpose::Tour) {
		/* Once a trip, not again on the walk from its visit to the crowd in the same town. A ride there sets off from a stop near home. */
		const bool crowd_walk = IsFestivalCrowdPlace(peep.target) && PlaceTown(peep.place) == PlaceTown(peep.target);
		if (!crowd_walk) {
			const TownID town = TripTown(index);
			if (peep.Appetite() == PeepAppetite::Adventurer) SpreadWord(PeepHomeTown(peep), town);
			if (town != PeepHomeTown(peep)) TasteRestaurant(town, peep.target);
		}
		if (_peep_world.stays.contains(index)) {
			CheckIn(index);
			return;
		}
	}
	if (peep.purpose == PeepPurpose::Shop) {
		Shop(index);
		return;
	}
	if (peep.purpose == PeepPurpose::Meal) {
		EatMeal(index);
		return;
	}
	if (IsErrand(peep.purpose)) {
		RunErrand(index);
		return;
	}
	if (peep.purpose != PeepPurpose::Work) {
		StartVisit(index);
		return;
	}
	if (JobGone(peep)) {
		HeadHome(index, peep.target, nullptr);
		return;
	}
	StartShift(index);
}

static void Board(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	const CargoType cargo = PeepCargo();
	Station *st = Station::GetIfValid(peep.board_at);
	if (st == nullptr || cargo == INVALID_CARGO) {
		FailTrip(index, peep.place, nullptr);
		return;
	}
	if (JobGone(peep)) {
		HeadHome(index, st->xy, st);
		return;
	}
	const std::optional<PeepRide> ride = FindRide(PeepHomeTown(peep), cargo, st->xy, peep.target, st);
	if (!ride.has_value() || ride->board != st) {
		FailTrip(index, st->xy, st);
		return;
	}
	const PeepTrip trip{st->index, ride->alight->index};
	if (!AddPeepPassengers(st, cargo, 1, trip, Source::Make<SourceType::Town>(FiguresTown(index)))) {
		FailTrip(index, st->xy, st);
		return;
	}
	_peep_world.ledger[trip].Push(index);
	OnPeepCargoWaiting(st->index, trip, 1);
	peep.state = PeepState::Riding;
	_peep_trip_stats.boarded++;
	NoteTownTrip(index, true);
}

/**
 * Send day-tripper @p index leaving the festival crowd at @p from on foot to the stop its way home boards at, false when that way is a walk home or
 * there is none. The walk goes over the walk graph, so it shows as a walker even where no stop's zone reaches the centre.
 */
static bool WalkFromCrowdToStop(uint32_t index, TileIndex from)
{
	const std::optional<CrowdWayHome> way = FindCrowdWayHome(index, Town::Get(PlaceTown(from)));
	if (!way.has_value() || way->stop == nullptr) return false;
	_peep_trip_stats.festival_crowd_leaves[1]++;
	Peep &peep = _peep_world.peeps[index];
	peep.target = peep.home;
	peep.state = PeepState::ToStation;
	peep.board_at = way->stop->index;
	peep.place = way->stop->xy;
	PressLightsOnWay(index, from, way->walk_to);
	WakeAfter(index, HalvesWalkTicks(way->halves));
	NoteWalkerPlaceWalk(index, from, way->walk_to, std::max(PEEP_WALK_TILES, (way->halves + 1) / 2));
	return true;
}

/** End a shift or a visit and head home, or for a guest back to its bed. */
static void LeavePlace(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	/* Where the peep spent the shift or visit, which stays put if the building closes meanwhile. */
	const TileIndex from = peep.place;
	if (peep.purpose == PeepPurpose::Lunch) {
		/* Back to work the way it came, or in a straight line where that way broke over lunch. */
		peep.target = peep.work;
		Walk(index, from);
		return;
	}
	/* An owner leaves with its car, not with the crowd for the line. */
	const bool by_car = FindPeepCar(index) != nullptr;
	if (!by_car && JoinEveningCrowd(index)) return;
	const bool crowd = !by_car && InFestivalTownOnDayTrip(index, from, true);
	if (crowd && WalkFromCrowdToStop(index, from)) return;
	const TileIndex base = PeepBase(index);
	peep.target = base;
	/* Home from work reads the kept commute. Home from a visit is a one-off and looks the walk up. */
	const bool from_work = peep.purpose == PeepPurpose::Work && peep.work != INVALID_TILE && from == peep.work && base == peep.home;
	const std::optional<uint> walk = from_work ? PeepCommuteWalk(peep, WalkPairSite::Leave) : PlaceWalkHalves(WalkPairSite::Leave, from, base, WalkTiles(peep));
	if (walk.has_value()) {
		if (crowd) _peep_trip_stats.festival_crowd_leaves[0]++;
		_peep_trip_stats.walked++;
		Walk(index, from, nullptr, walk);
		return;
	}
	if (by_car) {
		DrivePeepOn(index, from);
		return;
	}
	PeepMissWhere tried;
	std::optional<PeepRide> ride = FindRide(PeepHomeTown(peep), PeepCargo(), from, base, nullptr, nullptr, &tried);
	/* A driver off duty with no ride home in service walks it, since no employer car carries drivers. */
	if (peep.driver && peep.purpose == PeepPurpose::Work && (!ride.has_value() || !PeepStationServedAt(ride->board->index, PeepClockMinute()))) {
		_peep_trip_stats.walked++;
		Walk(index, from);
		return;
	}
	/* A roster worker leaving work when no vehicle serves its stop is driven home. */
	if (ride.has_value() && CoveredByEmployer(index) && IsPeepRosterWorker(peep) && !PeepStationServedAt(ride->board->index, PeepClockMinute())) {
		_peep_trip_stats.roster_driven++;
		_peep_trip_stats.roster_unserved++;
		EmployerDrive(index, from, 0);
		return;
	}
	if (ride.has_value()) {
		if (crowd) _peep_trip_stats.festival_crowd_leaves[1]++;
		if (peep.purpose == PeepPurpose::School && peep.Age() == PeepAge::Kid) _peep_trip_stats.school_rode_home++;
		if (peep.purpose == PeepPurpose::School && peep.Age() == PeepAge::Student) _peep_trip_stats.study_rode_home++;
		BeginRide(index, *ride, from);
		return;
	}
	if (base != peep.home) {
		/* A guest with no way back to its bed gives up the stay and heads home from here. */
		NoteRideMissed(index, PeepRideKind::Outing, PeepMiss::NoReturn, PlaceTown(from), tried);
		CheckOut(index);
		_peep_trip_stats.stays_given_up++;
		LoseHappiness(peep, HAPPINESS_FAILED_TRIP);
		HeadHome(index, from, nullptr);
		return;
	}
	if (CoveredByEmployer(index)) {
		if (peep.night_shift) {
			_peep_trip_stats.driven++;
		} else {
			_peep_trip_stats.roster_driven++;
		}
		NoteTownTrip(index, false);
		NoteRideMissed(index, PeepRideKind::Work, PeepMiss::NoReturn, PlaceTown(from), tried);
		EmployerDrive(index, from, 0);
		return;
	}
	if (crowd) _peep_trip_stats.festival_crowd_leaves[2]++;
	LoseHappiness(peep, HAPPINESS_FAILED_TRIP);
	Strand(index, from);
}

/** Each morning a guest with nights left goes out from its bed again, else it gives back the bed and heads home. */
static void WakeAway(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	auto stay = _peep_world.stays.find(index);
	const uint minute = PeepClockMinute();
	if (minute >= FESTIVAL_EVENING_MINUTE && minute < FESTIVAL_EVENING_END_MINUTE && stay != _peep_world.stays.end()) {
		/* Woken for the festival evening, not a new morning, so no night passed. */
		const PlaceWalk festival = FestivalWalk(stay->second.town, peep.place);
		if (festival.tile == INVALID_TILE) {
			WakeAt(index, NextTimeInWindow(_scaled_tick_counter + GUEST_MIN_SLEEP_TICKS, CHECKOUT_EARLIEST_MINUTE, CHECKOUT_WINDOW_MINUTES));
			return;
		}
		_peep_trip_stats.festival_guests++;
		_peep_trip_stats.walked++;
		peep.target = festival.tile;
		Walk(index, peep.place, nullptr, festival.halves);
		return;
	}
	_peep_trip_stats.nights++;
	if (peep.work != INVALID_TILE) _peep_trip_stats.worker_days_away++;
	if (stay != _peep_world.stays.end() && stay->second.nights > 1) {
		stay->second.nights--;
		GoOut(index);
		return;
	}
	CheckOut(index);
	LeavePlace(index);
}

static void LookForWayHome(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	LoseHappiness(peep, HAPPINESS_STRANDED_DAY);
	/* Counted before the ride home, so a peep on its way back still shows it was stranded. */
	if (peep.stranded_days < PEEP_DAYS_COUNTED) peep.stranded_days++;
	ChargeStrandedDay(index);
	if (const std::optional<PeepRide> ride = FindRide(PeepHomeTown(peep), PeepCargo(), peep.place, peep.home)) {
		BeginRide(index, *ride, peep.place);
		return;
	}
	if (peep.stranded_days < PEEP_STRANDED_DAYS) {
		WakeAfter(index, PEEP_TICKS_PER_DAY);
		return;
	}
	_peep_trip_stats.walked_home++;
	const Station *tile_station = peep.place != INVALID_TILE && IsTileType(peep.place, TileType::Station) ? Station::GetByTile(peep.place) : nullptr;
	/* A strand keeps the sign tile, which can lie on another station's tile, so only a stop whose sign it is counts. */
	const Station *stranded_at = tile_station != nullptr && tile_station->xy == peep.place ? tile_station : nullptr;
	NoteRideMissed(index, RideKind(index), PeepMiss::Stranded, PlaceTown(peep.place), {PeepMissPlace::StopOr(stranded_at, peep.place), {}});
	Walk(index, peep.place);
}

/* Company van rounds (DESIGN.md Drivers and company vans). The van side in peep_van.cpp decides, and these move the peep. */

/** A walk on a van round from @p from to @p to, over the walk graph within a shopping walk when that close, else in a straight line within a day. */
struct VanWalk {
	uint ticks = 0;
	std::optional<uint> halves; ///< Its half tiles over the walk graph, none for a straight line.
};

static std::optional<VanWalk> FindVanWalk(TileIndex from, TileIndex to)
{
	const uint tiles = DistanceManhattan(from, to);
	if (tiles <= SHOP_WALK_TILES) {
		const std::optional<uint> halves = PlaceWalkHalves(WalkPairSite::Van, from, to, SHOP_WALK_TILES);
		if (!halves.has_value()) return std::nullopt;
		return VanWalk{HalvesWalkTicks(*halves), halves};
	}
	if (tiles * PEEP_WALK_TICKS_PER_TILE > MAX_WALK_TICKS) return std::nullopt;
	return VanWalk{tiles * PEEP_WALK_TICKS_PER_TILE, std::nullopt};
}

/** The ticks a driver at @p from takes to walk to a van stop at @p to, none when it cannot walk there. */
std::optional<uint> VanWalkTicks(TileIndex from, TileIndex to)
{
	const std::optional<VanWalk> walk = FindVanWalk(from, to);
	if (!walk.has_value()) return std::nullopt;
	return walk->ticks;
}

/** Start @p index walking from @p from to its target along @p walk. It arrives @p extra ticks later for a walk it is still on. */
static void WalkVanWay(uint32_t index, TileIndex from, const VanWalk &walk, uint extra)
{
	Peep &peep = _peep_world.peeps[index];
	peep.state = PeepState::Walking;
	PressLightsOnWay(index, from, peep.target);
	WakeAfter(index, extra + walk.ticks);
	if (walk.halves.has_value() && extra == 0) NoteWalkerPlaceWalk(index, from, peep.target, std::max(SHOP_WALK_TILES, (*walk.halves + 1) / 2));
}

/** Put @p index down from its car at @p kerb, from where it walks to its target. */
void PutCarPeepDown(uint32_t index, TileIndex kerb)
{
	const std::optional<VanWalk> walk = FindVanWalk(kerb, _peep_world.peeps[index].target);
	if (walk.has_value()) {
		WalkVanWay(index, kerb, *walk, 0);
	} else {
		Walk(index, kerb);
	}
}

/** Take @p index, whose car is parked, from @p from to its target: on foot when that is in walk, else by the car, else home in a lift. */
void DrivePeepOn(uint32_t index, TileIndex from)
{
	const Peep &peep = _peep_world.peeps[index];
	if (WalksOnTo(peep, from, peep.target, nullptr)) {
		Walk(index, from);
		return;
	}
	if (const std::optional<PeepCarWay> way = FindCarWay(index, from, peep.target, std::nullopt); way.has_value()) {
		SetOffByCar(index, from, *way);
		return;
	}
	LiftPeepHome(index, from);
}

/** An owner who waited at home for room on the road stays there. A commute missed so counts as a skipped day, so a job never reached is given up. */
void StayHomeFromCar(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	if (peep.purpose == PeepPurpose::Work && peep.target != peep.home && peep.work != INVALID_TILE) {
		GiveUpDuty(index);
		SkipWorkDay(index);
	}
	ArriveHome(index);
}

/** Somebody drives @p index, whose car cannot take it on from @p from, home. */
void LiftPeepHome(uint32_t index, TileIndex from)
{
	Peep &peep = _peep_world.peeps[index];
	if (peep.target != peep.home) GiveUpDuty(index);
	LoseHappiness(peep, HAPPINESS_FAILED_TRIP);
	peep.target = peep.home;
	StartPeepCarLift(index);
	EmployerDrive(index, from, EMPLOYER_PICKUP_TICKS);
}

/** Take @p index aboard a van that takes it to @p to. @p scheduled is false for a peep woken this tick, which is off the wheel already. */
void BoardVanPeep(uint32_t index, TileIndex to, bool scheduled)
{
	if (scheduled) UnlinkFromWheel(index);
	Peep &peep = _peep_world.peeps[index];
	peep.state = PeepState::InVan;
	peep.purpose = PeepPurpose::Van;
	peep.target = to;
	peep.place = INVALID_TILE;
}

/**
 * Leave @p index waiting at @p tile. With a van booked to pick it up there, it wakes at @p wake only to recheck the booking.
 * With no van booked it works there a shift and then makes its own way home.
 */
void WaitForVan(uint32_t index, TileIndex tile, std::optional<ScaledTickCounter> wake)
{
	Peep &peep = _peep_world.peeps[index];
	peep.state = PeepState::AtWork;
	peep.place = tile;
	peep.target = INVALID_TILE;
	if (wake.has_value()) {
		peep.purpose = PeepPurpose::Van;
		WakeAt(index, *wake);
		NoteWalkerVanWait(index, tile);
		return;
	}
	peep.purpose = PeepPurpose::Work;
	ForgetVanPeep(index);
	const PeepSeat *seat = peep.driver ? FindPeepSeat(index) : nullptr;
	if (seat == nullptr || seat->duty_end <= _scaled_tick_counter) {
		/* A driver who came too late, or one let go on the way, goes home from the next home step, not after a shift. */
		const bool works_here = !peep.driver && peep.work != INVALID_TILE;
		WakeAfter(index, works_here ? SHIFT_TICKS : 1);
		return;
	}
	/* A driver set down at the van's door, or walked in after a cut, starts its duty there or walks the rest. */
	if (tile == seat->duty_place) {
		StartShift(index);
		return;
	}
	peep.target = seat->duty_place;
	Walk(index, tile);
}

/** Walk @p index, booked at home and on the wheel unless @p scheduled is false, from home to the van stop @p stop. Returns false when it cannot walk there. */
bool WalkToVan(uint32_t index, TileIndex stop, bool scheduled)
{
	Peep &peep = _peep_world.peeps[index];
	const std::optional<VanWalk> walk = FindVanWalk(peep.home, stop);
	if (!walk.has_value()) return false;
	if (scheduled) UnlinkFromWheel(index);
	peep.target = stop;
	WalkVanWay(index, peep.home, *walk, 0);
	return true;
}

/**
 * Put @p index down from the van @p van at @p tile, where its round took it: home, or the place it waits at, where @p wake is set when a later round picks it up.
 * A driver dropped at a road out of sight of home walks the rest, or goes home another way. One whose home went while it rode leaves the map.
 */
void PutVanPeepDown(uint32_t index, TileIndex tile, std::optional<ScaledTickCounter> wake, VehicleID van)
{
	Peep &peep = _peep_world.peeps[index];
	if (peep.home == INVALID_TILE) {
		FreePeep(index);
		return;
	}
	if (peep.target != peep.home) {
		WaitForVan(index, tile, wake);
		NoteWalkerFromVan(index, van);
		return;
	}
	if (!IsPeepVanStopBesideHome(peep.home, tile)) {
		SendVanPeepOn(index, tile, peep.home, false);
		NoteWalkerFromVan(index, van);
		return;
	}
	peep.purpose = PeepPurpose::Work;
	ForgetVanPeep(index);
	ArriveHome(index);
	NoteWalkerVanStep(index, van, tile, peep.home, false);
}

/**
 * Send @p index, which its van no longer carries, on foot from @p from to @p to. One still walking to @p from gets there first. If it cannot
 * walk there, one at home stays. One walking from home to the stop at @p from turns back. One walking to a stop for a van home walks home
 * from it. A driver set down walks in a straight line, on to its duty or else home, as one with no way walks in. Anyone else heads home.
 * @param index The peep, aboard, booked at home, waiting at a stop or walking to one.
 * @param from Where it is, or the stop it walks to.
 * @param to Where its round was to take it.
 * @param scheduled False for a peep woken this tick or aboard, which is off the wheel.
 * @return Whether it walks to @p to.
 */
bool SendVanPeepOn(uint32_t index, TileIndex from, TileIndex to, bool scheduled)
{
	Peep &peep = _peep_world.peeps[index];
	const bool walking = scheduled && peep.state == PeepState::Walking;
	const uint extra = walking ? static_cast<uint>(peep.next_event - _scaled_tick_counter) : 0;
	if (scheduled) UnlinkFromWheel(index);
	if (peep.home == INVALID_TILE) {
		FreePeep(index);
		return true;
	}
	const bool home_round = to == peep.home;
	peep.purpose = home_round ? PeepPurpose::Work : PeepPurpose::Van;
	if (home_round) ForgetVanPeep(index);
	peep.target = to;
	if (from == to && !walking) {
		if (home_round) {
			ArriveHome(index);
		} else {
			WaitForVan(index, to, VanPeepWake(index));
		}
		return true;
	}
	const std::optional<VanWalk> walk = FindVanWalk(from, to);
	if (walk.has_value()) {
		WalkVanWay(index, from, *walk, extra);
		return true;
	}
	peep.purpose = PeepPurpose::Work;
	ForgetVanPeep(index);
	if (peep.state == PeepState::Home) {
		peep.target = INVALID_TILE;
		WakeAt(index, NextDeparture(peep, _scaled_tick_counter));
		return false;
	}
	const std::optional<uint> out = walking ? VanWalkTicks(peep.home, from) : std::nullopt;
	if (out.has_value()) {
		/* Only a driver bound out set off from home, so it turns back. One bound home finishes its walk to the stop and then walks home. */
		peep.target = peep.home;
		const uint back = home_round ? extra + *out : (*out > extra ? *out - extra : 1);
		WakeAfter(index, std::max<uint>(back, 1));
		return false;
	}
	/* No employer car carries drivers, and a strand would hold it from its duties for days. */
	if (peep.driver) {
		const PeepSeat *seat = FindPeepSeat(index);
		if (seat == nullptr || to != seat->duty_place) peep.target = peep.home;
		Walk(index, from);
		return peep.target == to;
	}
	HeadHome(index, from, nullptr);
	return false;
}

void TurnVanWalkerBack(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	const uint left = peep.next_event > _scaled_tick_counter ? static_cast<uint>(peep.next_event - _scaled_tick_counter) : 0;
	const std::optional<uint> out = VanWalkTicks(peep.home, peep.target);
	UnlinkFromWheel(index);
	ForgetVanPeep(index);
	peep.purpose = PeepPurpose::Work;
	peep.target = peep.home;
	WakeAfter(index, out.has_value() && *out > left ? *out - left : 1);
}

/** Hand @p index, woken while booked on no van any more, back to its own day: from home at its next departure, else home from where it waits. */
void ReleaseVanPeep(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	peep.purpose = PeepPurpose::Work;
	ForgetVanPeep(index);
	if (peep.state == PeepState::Home) {
		peep.target = INVALID_TILE;
		WakeAt(index, NextDeparture(peep, _scaled_tick_counter));
		return;
	}
	LeavePlace(index);
}

void OnDriverVanRefused(uint32_t index, bool home)
{
	Peep &peep = _peep_world.peeps[index];
	if (home) {
		UnlinkFromWheel(index);
		LeavePlace(index);
		return;
	}
	PeepSeat *seat = FindPeepSeat(index);
	if (peep.state != PeepState::Home || seat == nullptr || seat->duty_end <= _scaled_tick_counter) return;
	DutyWay way = FindDutyWay(index, seat->duty_place, seat->duty_start, seat->duty_end, _scaled_tick_counter);
	way.lead += DriverReliefLead(*seat);
	/* One still early waits on for its own wake, when it asks for a van again. */
	if (seat->duty_start > _scaled_tick_counter + way.lead) return;
	UnlinkFromWheel(index);
	SetOffForDuty(index, way);
}

/** A driver @p index off duty and at work: it waits for the next home step and asks for a van home then. Returns false when no vans run. */
static bool WaitForVanHome(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	if (!PeepVansRun() || peep.place == INVALID_TILE || peep.work == INVALID_TILE) return false;
	const ScaledTickCounter now = _scaled_tick_counter;
	const ScaledTickCounter step = PeepVanHomeTick(now);
	if (step > now) {
		WakeAt(index, step);
		return true;
	}
	QueuePeepDriverTrip(PeepDriverTrip{index, peep.work, peep.place, now, true});
	WakeAfter(index, 1);
	return true;
}

void AdvancePeep(uint32_t index)
{
	switch (_peep_world.peeps[index].state) {
		case PeepState::Home: Depart(index); return;
		case PeepState::Walking:
		case PeepState::Driven: Arrive(index); return;
		case PeepState::ToStation: Board(index); return;
		case PeepState::AtWork: {
			const Peep &peep = _peep_world.peeps[index];
			if (peep.purpose == PeepPurpose::Van) {
				OnVanPeepWoke(index);
				return;
			}
			if (peep.purpose == PeepPurpose::Platform) {
				WakePlatformCrew(index);
				return;
			}
			if (PeepOnWorkboatShift(index)) {
				WakeWorkboatShiftLater(index);
				return;
			}
			/* A driver follows its vehicle, so it counts wherever it is at work. */
			if (PeepSeat *seat = FindPeepSeat(index); seat != nullptr && (peep.driver || seat->duty_place == peep.place) && seat->duty_place != INVALID_TILE &&
					seat->duty_start <= _scaled_tick_counter && _scaled_tick_counter < seat->duty_end && seat->came_start != seat->duty_start) {
				seat->came_start = seat->duty_start;
				if (!peep.driver) {
					WakeAt(index, seat->duty_end);
					return;
				}
			}
			if (peep.driver && DriverStaysOn(index)) return;
			/* A driver whose home went while it drove leaves the map once off its vehicle (#MoveOut). */
			if (peep.home == INVALID_TILE) {
				LoseJob(index);
				FreePeep(index);
				return;
			}
			if (peep.driver && WaitForVanHome(index)) return;
			/* A shift whose job ended before its lunch ends at once. */
			if (peep.work != INVALID_TILE && peep.target == peep.work) {
				EatLunch(index);
				return;
			}
			LeavePlace(index);
			return;
		}
		case PeepState::Visiting: LeavePlace(index); return;
		case PeepState::Stranded: LookForWayHome(index); return;
		case PeepState::Away: WakeAway(index); return;
		default: NOT_REACHED();
	}
}

/** Take up to @p count peeps of @p trip out of the ledger, oldest first. Peeps whose home is gone leave the map instead of being returned. */
static std::vector<uint32_t> TakeRiders(PeepTrip trip, uint count)
{
	std::vector<uint32_t> taken;
	auto it = _peep_world.ledger.find(trip);
	if (it == _peep_world.ledger.end()) return taken;
	for (uint i = 0; i < count && it->second.Count() > 0; i++) {
		const uint32_t index = it->second.Pop();
		if (_peep_world.peeps[index].home == INVALID_TILE) {
			FreePeep(index);
			continue;
		}
		taken.push_back(index);
	}
	if (it->second.Count() == 0) _peep_world.ledger.erase(it);
	return taken;
}

/** Count @p fare, paid by peep riders to @p front, so the console shows what a bus earns a tick. */
void NotePeepFare(const Vehicle *front, Money fare)
{
	if (front->type == VehicleType::Road) _peep_trip_stats.bus_fares += fare.base();
}

/**
 * Let peeps off a vehicle at a station that accepted their packet.
 * @param trip Ledger key of the packet.
 * @param count Number of peeps let off.
 * @param station Station they get off at.
 * @param carrier Owner of the vehicle.
 */
void OnPeepCargoDelivered(PeepTrip trip, uint count, StationID station, Owner carrier)
{
	const Station *st = Station::Get(station);
	for (const uint32_t index : TakeRiders(trip, count)) {
		Peep &peep = _peep_world.peeps[index];
		peep.board_at = station;
		/* A stranded peep heads home, so a ride that lets it off at its stop or a walk from home brings it back. */
		if (station == trip.to || WalksTo(st->xy, peep.target, st, WalkTiles(peep))) RewardRescue(index, carrier);
		peep.last_carrier = carrier;
		if (station == trip.to) {
			_peep_trip_stats.arrived++;
			NoteRideMet(index);
			const bool own_station = peep.purpose == PeepPurpose::Work && peep.target == peep.work && IsTileType(peep.work, TileType::Station) && GetStationIndex(peep.work) == station;
			if (peep.purpose == PeepPurpose::Work && peep.target == peep.work) OnPeepCouncilWorkerArrived(peep.work, carrier);
			if (JobGone(_peep_world.peeps[index])) {
				HeadHome(index, st->xy, st);
			} else if (own_station) {
				/* Staff riding to their own station are at work as they alight. */
				peep.state = PeepState::Walking;
				Arrive(index);
			} else {
				Walk(index, st->xy, st);
			}
		} else {
			_peep_trip_stats.elsewhere++;
			ContinueFrom(index, st->xy, st, true);
		}
	}
}

/**
 * Take peeps out of the network whose cargo was removed, at the place and for the reason the current PeepLossScope gives.
 * @param trip Ledger key of the packet.
 * @param count Number of peeps removed.
 */
void OnPeepCargoLost(PeepTrip trip, uint count)
{
	const PeepLossScope *scope = _peep_loss_scope;
	const PeepLoss loss = scope != nullptr ? scope->loss : PeepLoss::Removed;
	if (scope != nullptr && scope->station != StationID::Invalid()) OnPeepCargoLeftStop(scope->station, trip, count);
	for (const uint32_t index : TakeRiders(trip, count)) {
		Peep &peep = _peep_world.peeps[index];
		_peep_trip_stats.lost[to_underlying(loss)]++;
		if (scope != nullptr && scope->owner != INVALID_OWNER) peep.last_carrier = scope->owner;
		if (scope == nullptr || loss == PeepLoss::Crash) {
			/* Sent straight home, so a peep on its way out misses the ride back too, as on a skipped trip. */
			const uint legs = peep.target != PeepBase(index) ? 2 : 1;
			if (scope == nullptr) {
				NoteRideMissed(index, RideKind(index), PeepMiss::Failed, TownID::Invalid(), {}, legs);
			} else {
				NoteRideMissed(index, RideKind(index), PeepMiss::Crash, PlaceTown(scope->tile), {PeepMissPlace::Block(scope->tile), {}}, legs);
			}
			LoseHappiness(peep, scope == nullptr ? HAPPINESS_FAILED_TRIP : HAPPINESS_CRASH);
			ArriveHome(index);
			continue;
		}
		FailTrip(index, scope->tile, nullptr);
	}
}

/** Take peeps out of packets left waiting without a route at a slice of the stations, and send them on their way. */
void SweepStrayPeeps(ScaledTickCounter now)
{
	if (_peep_world.ledger.empty()) return;
	const CargoType cargo = PeepCargo();
	if (cargo == INVALID_CARGO) return;
	for (size_t station = now % STRAY_SWEEP_TICKS; station < Station::GetPoolSize(); station += STRAY_SWEEP_TICKS) {
		Station *st = Station::GetIfValid(station);
		if (st == nullptr || st->goods[cargo].data == nullptr) continue;
		const std::vector<std::pair<PeepTrip, uint>> strays = st->goods[cargo].data->cargo.TakeStrayPeeps();
		if (strays.empty()) continue;
		SetWindowDirty(WindowClass::StationView, st->index);
		for (const auto &[trip, count] : strays) {
			OnPeepCargoLeftStop(st->index, trip, count);
			for (const uint32_t index : TakeRiders(trip, count)) {
				_peep_world.peeps[index].last_carrier = st->owner;
				_peep_trip_stats.elsewhere++;
				/* Most strays still wait where they boarded, after their route broke. */
				ContinueFrom(index, st->xy, st, st->index != trip.from);
			}
		}
	}
}

/** Let peeps off vehicles parked in a depot, and off vehicles that kept them too long, at a slice of the vehicles. */
void SweepVehiclePeeps(ScaledTickCounter now)
{
	if (_peep_world.ledger.empty()) return;
	const CargoType cargo = PeepCargo();
	if (cargo == INVALID_CARGO) return;
	for (size_t vehicle = now % VEHICLE_SWEEP_TICKS; vehicle < Vehicle::GetPoolSize(); vehicle += VEHICLE_SWEEP_TICKS) {
		Vehicle *v = Vehicle::GetIfValid(vehicle);
		if (v == nullptr || !v->IsPrimaryVehicle() || v->vehstatus.Test(VehState::Crashed)) continue;
		const bool parked = v->IsStoppedInDepot();
		PeepLossScope peep_loss(PeepLoss::Removed, PeepPlace(v), v->owner);
		bool taken = false;
		for (Vehicle *u = v; u != nullptr; u = u->Next()) {
			if (u->cargo_type != cargo || u->cargo.StoredCount() == 0) continue;
			const uint16_t period = u->vcache.cached_cargo_age_period;
			if (!parked && period == 0) continue;
			const uint16_t min_periods = parked ? 0 : ClampTo<uint16_t>(MAX_TRIP_TICKS / period);
			for (const auto &[trip, count] : u->cargo.TakePeeps(min_periods)) {
				OnPeepCargoLost(trip, count);
				taken = true;
			}
		}
		if (!taken) continue;
		/* A train caches its weight and acceleration from its cargo. A client that joins later works them out afresh. */
		v->MarkDirty();
		SetWindowDirty(WindowClass::VehicleDetails, v->index);
	}
}

