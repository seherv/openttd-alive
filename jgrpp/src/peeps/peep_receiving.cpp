/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_receiving.cpp When industries take deliveries, by the hours class of their crews (DESIGN.md Receiving hours). */

#include "../stdafx.h"
#include "peep_internal.h"
#include "../industry.h"
#include "../settings_type.h"

#include <array>
#include <optional>

#include "../safeguards.h"

/** A two-shift plant receives while its shifts run, and a day industry or store opens its door with it. */
static constexpr PeepHours TWO_SHIFTS{};
/** A day industry or store closes its door at 18:00, so the morning truck unloads before a shop opens and no town gets a night delivery. */
static constexpr uint16_t DAY_CLOSE_MINUTE = 18 * 60;

/** Classes a test forced on industry types over their badges'. */
static std::array<std::optional<PeepIndustryHours>, NUM_INDUSTRYTYPES> _forced_classes{};

PeepIndustryHours PeepReceivingClass(IndustryType type)
{
	if (type < _forced_classes.size() && _forced_classes[type].has_value()) return *_forced_classes[type];
	/* A platform's crew lives aboard and works day and night on its own rota, which an hours badge would roster again (DESIGN.md Sea industries). */
	if (IsPeepPlatformType(type)) return PeepIndustryHours::RoundTheClock;
	/* A store with night staff has someone at the door at any hour, though its day staff keep day hours. */
	if (PeepStoreNightJobs(type) > 0) return PeepIndustryHours::RoundTheClock;
	return PeepIndustryHoursOf(type);
}

void ForcePeepReceivingClass(IndustryType type, std::optional<PeepIndustryHours> hours)
{
	if (type < _forced_classes.size()) _forced_classes[type] = hours;
}

void ClearPeepReceivingClasses()
{
	_forced_classes.fill(std::nullopt);
}

std::optional<PeepReceivingHours> PeepIndustryReceivingHours(const Industry *industry)
{
	switch (PeepReceivingClass(industry->type)) {
		case PeepIndustryHours::RoundTheClock: return std::nullopt;
		case PeepIndustryHours::TwoShifts: return PeepReceivingHours{TWO_SHIFTS.open, static_cast<uint16_t>(TWO_SHIFTS.open + TWO_SHIFTS.minutes)};
		case PeepIndustryHours::Day: return PeepReceivingHours{TWO_SHIFTS.open, DAY_CLOSE_MINUTE};
	}
	NOT_REACHED();
}

/** Peep ticks since the midnight before @p tick. */
static int64_t TicksIntoPeepDay(StateTicks tick)
{
	const int64_t peep_ticks = (tick - PeepClockStateTicksDelta()).base();
	return (peep_ticks % PEEP_TICKS_PER_DAY + PEEP_TICKS_PER_DAY) % PEEP_TICKS_PER_DAY;
}

bool PeepIndustryReceivesAt(const Industry *industry, StateTicks tick)
{
	const std::optional<PeepReceivingHours> hours = PeepIndustryReceivingHours(industry);
	if (!hours.has_value()) return true;
	const int64_t minute = TicksIntoPeepDay(tick) / PEEP_TICKS_PER_MINUTE;
	return minute >= hours->opens && minute < hours->closes;
}

StateTicks PeepIndustryOpensAt(const Industry *industry, StateTicks tick)
{
	if (PeepIndustryReceivesAt(industry, tick)) return tick;
	const int64_t into = TicksIntoPeepDay(tick);
	const int64_t opens = static_cast<int64_t>(PeepIndustryReceivingHours(industry)->opens) * PEEP_TICKS_PER_MINUTE;
	const int64_t ahead = opens > into ? opens - into : opens + PEEP_TICKS_PER_DAY - into;
	return tick + StateTicksDelta{ahead};
}
