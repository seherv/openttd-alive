/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_field.cpp The fields of a line window that hold minutes: what they step through, read and write. */

#include "../stdafx.h"
#include "peep_line_field.h"
#include "peep_line_gui.h"
#include "peep_line_plan.h"
#include "../core/math_func.hpp"
#include "../core/string_consumer.hpp"
#include "../string_func.h"
#include "../strings_func.h"
#include "../table/strings.h"

#include <algorithm>
#include <array>

#include "../safeguards.h"

/** The frequencies a drag or the wheel goes through, from as often as the vehicles can. */
static constexpr std::array<uint16_t, 12> LINE_FREQUENCY_STEPS{LINE_EVERY_VEHICLE, 5, 6, 10, 12, 15, 20, 30, 40, 60, 90, 120};
static constexpr int LINE_CLOCK_STEP_MINUTES = 30;

static uint16_t StepFrequency(uint16_t every, int steps)
{
	const auto at = std::ranges::lower_bound(LINE_FREQUENCY_STEPS, every);
	/* A value between two steps goes to the nearer of them first. */
	const bool between = at == LINE_FREQUENCY_STEPS.end() || *at != every;
	const int from = static_cast<int>(at - LINE_FREQUENCY_STEPS.begin()) - (between && steps > 0 ? 1 : 0);
	const int last = static_cast<int>(LINE_FREQUENCY_STEPS.size()) - 1;
	if (from + steps > last) return std::max(every, LINE_FREQUENCY_STEPS.back());
	return LINE_FREQUENCY_STEPS[std::max(from + steps, 0)];
}

static uint16_t StepClock(uint16_t minute, int steps)
{
	const int down = minute / LINE_CLOCK_STEP_MINUTES;
	const bool between = minute % LINE_CLOCK_STEP_MINUTES != 0;
	const int from = between && steps < 0 ? down + 1 : down;
	const int day_steps = LINE_DAY_MINUTES / LINE_CLOCK_STEP_MINUTES;
	return static_cast<uint16_t>(((from + steps) % day_steps + day_steps) % day_steps * LINE_CLOCK_STEP_MINUTES);
}

uint16_t StepLineField(LineFieldKind kind, uint16_t value, int steps)
{
	if (steps == 0) return value;
	return kind == LineFieldKind::Frequency ? StepFrequency(value, steps) : StepClock(value, steps);
}

std::string LineFieldText(LineFieldKind kind, uint16_t value)
{
	if (kind == LineFieldKind::Clock) return LineClockText(value);
	return value == LINE_EVERY_VEHICLE ? GetString(STR_LINE_EVERY_MAX) : GetString(STR_LINE_WAIT_MINUTES, value);
}

/** A typed time as HH:MM, HHMM or HH, as a peep clock minute. */
static std::optional<uint16_t> ParseClock(std::string_view text)
{
	const auto is_digits = [](std::string_view part) {
		return !part.empty() && part.size() <= 2 && std::ranges::all_of(part, [](char c) { return c >= '0' && c <= '9'; });
	};
	const auto number = [](std::string_view part) {
		uint value = 0;
		for (char c : part) value = value * 10 + (c - '0');
		return value;
	};
	std::string_view hours_text = text;
	std::string_view minutes_text = "00";
	const size_t separator = text.find_first_of(":.h");
	if (separator != std::string_view::npos) {
		hours_text = text.substr(0, separator);
		minutes_text = text.substr(separator + 1);
		if (minutes_text.size() != 2) return std::nullopt;
	} else if (text.size() == 3 || text.size() == 4) {
		hours_text = text.substr(0, text.size() - 2);
		minutes_text = text.substr(text.size() - 2);
	}
	if (!is_digits(hours_text) || !is_digits(minutes_text)) return std::nullopt;
	const uint hours = number(hours_text);
	const uint minutes = number(minutes_text);
	if (hours > 23 || minutes > 59) return std::nullopt;
	return static_cast<uint16_t>(hours * 60 + minutes);
}

/** A typed frequency: minutes from #LINE_MIN_INTERVAL to a day, or 0 or the word the field shows for every vehicle. */
static std::optional<uint16_t> ParseFrequency(std::string_view text)
{
	if (StrEqualsIgnoreCase(text, GetString(STR_LINE_EVERY_MAX)) || text == "0") return LINE_EVERY_VEHICLE;
	const std::string_view digits = text.substr(0, text.find(' '));
	const std::optional<uint> minutes = ParseInteger<uint>(digits);
	if (!minutes.has_value() || *minutes < LINE_MIN_INTERVAL || *minutes > LINE_DAY_MINUTES) return std::nullopt;
	return static_cast<uint16_t>(*minutes);
}

std::optional<uint16_t> ParseLineField(LineFieldKind kind, std::string_view text)
{
	return kind == LineFieldKind::Frequency ? ParseFrequency(text) : ParseClock(text);
}
