/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_festival.cpp Town festivals: each town's yearly dates from its index, the evening window, the news ahead and the town window line (DESIGN.md Town festivals). */

#include "../stdafx.h"
#include "peep_internal.h"
#include "../news_func.h"
#include "../strings_func.h"
#include "../town.h"
#include "../table/strings.h"

#include <optional>

#include "../safeguards.h"

/** A festival runs this many peep days from its first. */
static constexpr uint64_t FESTIVAL_DAYS = 3;
/** The news goes out this many peep days before the first. */
static constexpr uint64_t FESTIVAL_NEWS_AHEAD_DAYS = 2;
/** Peep days the town window looks ahead for the next festival, more than a year at the longest day length. */
static constexpr uint64_t FESTIVAL_SEARCH_DAYS = 1024;
/** Out of 4, the towns whose festival falls in June to September. */
static constexpr uint64_t FESTIVAL_SUMMER_QUARTERS = 3;
static constexpr uint FESTIVAL_SUMMER_FIRST_MONTH = 5;
static constexpr uint FESTIVAL_SUMMER_MONTHS = 4;

/** Festivals run only while a year holds this many peep days, since a shorter year keeps most towns always holding a festival. */
static constexpr uint64_t FESTIVAL_MIN_YEAR_DAYS = 12;

/** A festival the test console started for one town, on top of the dates. Not saved, and only set outside network games. */
static std::optional<std::pair<TownID, uint64_t>> _festival_test;

void SetPeepFestivalTest(TownID town, uint64_t start)
{
	_festival_test = std::pair{town, start};
}

/** Drop the test festival with the world it was started in, so it never reaches the next game. */
void ClearPeepFestivalTest()
{
	_festival_test.reset();
}

/** A hash of @p town alone, so its festival date is the same each year and on every client. */
static uint64_t FestivalHash(TownID town)
{
	uint64_t hash = static_cast<uint64_t>(town.base()) + 1;
	hash = (hash ^ (hash >> 30)) * 0xBF58476D1CE4E5B9ULL;
	hash = (hash ^ (hash >> 27)) * 0x94D049BB133111EBULL;
	return hash ^ (hash >> 31);
}

/** The calendar date of @p town's festival in @p year: 3 towns in 4 between June and September, the rest over the whole year. */
static CalTime::Date FestivalDateIn(TownID town, CalTime::Year year)
{
	const uint64_t hash = FestivalHash(town);
	const bool summer = hash % 4 < FESTIVAL_SUMMER_QUARTERS;
	const uint64_t pick = hash >> 8;
	const CalTime::Month month = static_cast<CalTime::Month>(summer ? FESTIVAL_SUMMER_FIRST_MONTH + pick % FESTIVAL_SUMMER_MONTHS : pick % 12);
	const CalTime::Day day = static_cast<CalTime::Day>(1 + (hash >> 16) % 28);
	return CalTime::ConvertYMDToDate(year, month, day);
}

/** Whether @p town's festival starts on peep day @p day, the first whose start reaches the festival's calendar date. */
static bool FestivalStartsOn(TownID town, uint64_t day)
{
	if (_festival_test.has_value() && _festival_test->first == town && _festival_test->second == day) return true;
	if (day == 0) return false;
	const CalTime::Date before = PeepDayCalendarDate(day - 1);
	const CalTime::Date at = PeepDayCalendarDate(day);
	if (PeepDayCalendarDate(day - 1 + FESTIVAL_MIN_YEAR_DAYS) - before > CalTime::DateDelta{DAYS_IN_YEAR}) return false;
	for (const CalTime::Year year : {CalTime::ConvertDateToYMD(before).year, CalTime::ConvertDateToYMD(at).year}) {
		const CalTime::Date date = FestivalDateIn(town, year);
		if (before < date && date <= at) return true;
	}
	return false;
}

/** The first day of @p town's festival running on peep day @p day, if one runs. */
static std::optional<uint64_t> FestivalStartFor(TownID town, uint64_t day)
{
	for (uint64_t back = 0; back < FESTIVAL_DAYS && back <= day; back++) {
		if (FestivalStartsOn(town, day - back)) return day - back;
	}
	return std::nullopt;
}

bool IsPeepFestivalDay(TownID town, uint64_t day)
{
	return FestivalStartFor(town, day).has_value();
}

static bool IsFestivalEveningTime()
{
	const uint minute = PeepClockMinute();
	return minute >= FESTIVAL_EVENING_MINUTE && minute < FESTIVAL_EVENING_END_MINUTE;
}

bool IsPeepFestivalEvening(TownID town)
{
	return IsFestivalEveningTime() && IsPeepFestivalDay(town, PeepToday());
}

/** Whether @p tile is a town's centre while its festival evening runs, where its crowd gathers. The clock goes first, since most visits start outside the evening. */
bool IsFestivalCrowdPlace(TileIndex tile)
{
	if (!IsFestivalEveningTime()) return false;
	const Town *town = Town::GetIfValid(PlaceTown(tile));
	return town != nullptr && town->xy == tile && IsPeepFestivalDay(town->index, PeepToday());
}

/** The first day of @p town's festival running today, else of its next one. */
std::optional<uint64_t> NextPeepFestival(TownID town)
{
	const uint64_t today = PeepToday();
	if (const std::optional<uint64_t> running = FestivalStartFor(town, today)) return running;
	for (uint64_t day = today + 1; day < today + FESTIVAL_SEARCH_DAYS; day++) {
		if (FestivalStartsOn(town, day)) return day;
	}
	return std::nullopt;
}

std::string FestivalDayText(uint64_t day)
{
	return GetString(STR_TOWN_VIEW_FESTIVAL_DAY, STR_PEEP_WEEKDAY_MON + PeepWeekday(day), PeepDayCalendarDate(day));
}

std::string PeepFestivalLine(const Town *town)
{
	const std::optional<uint64_t> start = NextPeepFestival(town->index);
	if (!start.has_value()) return {};
	const uint64_t last = *start + FESTIVAL_DAYS - 1;
	if (*start <= PeepToday()) return GetString(STR_TOWN_VIEW_FESTIVAL_NOW, FestivalDayText(last));
	return GetString(STR_TOWN_VIEW_FESTIVAL_NEXT, FestivalDayText(*start), FestivalDayText(last));
}

/** Count @p today as one of @p town's festival days or other days, over which the console averages the trips to it. */
static void CountFestivalDay(const Town *town, uint64_t today)
{
	std::array<uint64_t, 4> &tally = _peep_trip_stats.festival_trips[town->index];
	tally[IsPeepFestivalDay(town->index, today) ? 1 : 3]++;
}

void FestivalDay()
{
	const uint64_t today = PeepToday();
	const uint64_t start = today + FESTIVAL_NEWS_AHEAD_DAYS;
	for (const Town *town : Town::Iterate()) {
		CountFestivalDay(town, today);
		if (!FestivalStartsOn(town->index, start) || !TakePeopleNewsSlot(town, PeopleNews::Festival)) continue;
		const uint64_t last = start + FESTIVAL_DAYS - 1;
		AddTileNewsItem(GetEncodedString(STR_NEWS_PEOPLE_FESTIVAL, town->index, FestivalDayText(start), FestivalDayText(last)), NewsType::People, town->xy);
	}
}

