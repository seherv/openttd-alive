/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_roster.cpp Shift rosters of company sites: open hours, the shifts they split into, and the rota that gives each worker its duties and rest days (DESIGN.md Transport staff rebalance, Shifts). */

#include "../stdafx.h"
#include "peep_internal.h"
#include "peep_line.h"
#include "../core/math_func.hpp"
#include "../station_base.h"
#include "../vehicle_base.h"
#include <algorithm>
#include <span>
#include <vector>

#include "../safeguards.h"

/** A shift starting from this peep clock minute until #NIGHT_SHIFT_UNTIL_MINUTE the next day is a night shift. */
static constexpr uint NIGHT_SHIFT_FROM_MINUTE = 20 * 60;
static constexpr uint NIGHT_SHIFT_UNTIL_MINUTE = 4 * 60;
/** The longest shift a day's open hours split into. */
static constexpr uint SHIFT_MAX_MINUTES = 9 * 60 + 30;
/** Open hours across midnight join on a day that starts at this minute, so a late close counts after an early opening. */
static constexpr uint HOURS_JOIN_MINUTE = 4 * 60;
/** Rest days a worker gets in any 7, so a rota needs 7 slots for every 5 duties a day. */
static constexpr uint ROTA_WEEK_DAYS = 7;
static constexpr uint ROTA_WORK_DAYS = 5;
/** Roster days a duty search looks ahead, past the longest run of rest days a held rota can give. */
static constexpr int64_t DUTY_SEARCH_DAYS = 10;

PeepHours LinePeepHours(const Line &line)
{
	std::optional<PeepHours> hours;
	const auto add = [&hours](const LinePlan &plan) { AddPeepHours(hours, {plan.open, static_cast<uint16_t>(plan.WindowMinutes())}); };
	/* A festival is a few days a year, so its later hours hire nobody. */
	for (const LineDays days : {LineDays::Weekdays, LineDays::Weekend}) {
		if ((days == LineDays::Weekdays || !line.freight) && line.Plan(days).runs.Any()) add(line.Plan(days));
	}
	if (!hours.has_value()) add(line.Plan(LineDays::Weekdays));
	return *hours;
}

void AddPeepHours(std::optional<PeepHours> &joined, PeepHours hours)
{
	if (hours.minutes >= PEEP_DAY_MINUTES) {
		joined = PEEP_ALL_DAY;
		return;
	}
	if (!joined.has_value()) {
		joined = hours;
		return;
	}
	if (joined->minutes >= PEEP_DAY_MINUTES) return;
	auto from_join = [](uint open) { return (open + PEEP_DAY_MINUTES - HOURS_JOIN_MINUTE) % PEEP_DAY_MINUTES; };
	const uint joined_open = from_join(joined->open);
	const uint hours_open = from_join(hours.open);
	const uint opens = std::min(joined_open, hours_open);
	const uint closes = std::max(joined_open + joined->minutes, hours_open + hours.minutes);
	if (closes - opens >= PEEP_DAY_MINUTES) {
		joined = PEEP_ALL_DAY;
		return;
	}
	joined = PeepHours{static_cast<uint16_t>((opens + HOURS_JOIN_MINUTE) % PEEP_DAY_MINUTES), static_cast<uint16_t>(closes - opens)};
}

static bool PeepHoursHold(PeepHours hours, uint minute)
{
	if (hours.minutes >= PEEP_DAY_MINUTES) return true;
	/* The closing minute still counts, as a line's last departure leaves at it. */
	return (minute + PEEP_DAY_MINUTES - hours.open) % PEEP_DAY_MINUTES <= hours.minutes;
}

bool IsPeepNightShiftStart(uint minute)
{
	return minute >= NIGHT_SHIFT_FROM_MINUTE || minute < NIGHT_SHIFT_UNTIL_MINUTE;
}

std::vector<PeepDuty> PeepShiftsOf(PeepHours hours)
{
	const uint minutes = std::clamp<uint>(hours.minutes, 1, PEEP_DAY_MINUTES);
	const uint count = CeilDiv(minutes, SHIFT_MAX_MINUTES);
	std::vector<PeepDuty> shifts;
	for (uint i = 0; i < count; i++) {
		const uint start = i * minutes / count;
		const uint end = (i + 1) * minutes / count;
		shifts.push_back({static_cast<uint16_t>(start), static_cast<uint16_t>(end - start), INVALID_TILE});
	}
	return shifts;
}

PeepRoster PeepPostRoster(PeepHours hours, uint posts, uint heads)
{
	PeepRoster roster;
	roster.open = hours.open;
	const std::vector<PeepDuty> shifts = PeepShiftsOf(hours);
	const uint post_shifts = posts * static_cast<uint>(shifts.size());
	const uint team = CeilDiv(ROTA_WEEK_DAYS * post_shifts, ROTA_WORK_DAYS) + heads;
	roster.team = ClampTo<uint16_t>(team);
	const uint duties = ROTA_WORK_DAYS * roster.team / ROTA_WEEK_DAYS;
	for (const PeepDuty &shift : shifts) {
		for (uint i = 0; i < posts; i++) roster.duties.push_back(shift);
	}
	/* The headcount's duties go over the shifts in turn, the earliest first. */
	for (uint i = post_shifts; i < duties; i++) roster.duties.push_back(shifts[(i - post_shifts) % shifts.size()]);
	return roster;
}

/** The rota slots @p roster needs before any worker past them: its team, and 7 for every 5 duties so each worker rests 2 days in 7. */
static size_t NeededSlots(const PeepRoster &roster)
{
	return std::max<size_t>(roster.team, CeilDiv(static_cast<uint>(roster.duties.size()) * ROTA_WEEK_DAYS, ROTA_WORK_DAYS));
}

/** Size @p roster's slots to what it needs and keep every occupied one. */
static void FitSeats(PeepRoster &roster)
{
	size_t last = 0;
	for (size_t slot = 0; slot < roster.seats.size(); slot++) {
		if (roster.seats[slot].peep != PEEP_NONE) last = slot + 1;
	}
	roster.seats.resize(std::max(NeededSlots(roster), last));
}

/** A view of the rota one roster day runs. */
struct DayRota {
	uint16_t open;
	std::span<const PeepDuty> duties;
	size_t slots;
	uint32_t phase;
};

static DayRota ViewOf(const PeepRota &rota)
{
	return {rota.open, rota.duties, rota.slots, rota.phase};
}

/** The rota roster day @p day runs: the current one from #PeepRoster::live_from, else the latest kept one from before it. */
static DayRota RotaOn(const PeepRoster &roster, int64_t day)
{
	if (day >= roster.live_from || roster.kept.empty()) return {roster.open, roster.duties, roster.seats.size(), roster.phase};
	for (auto it = roster.kept.rbegin(); it != roster.kept.rend(); ++it) {
		if (day >= it->from) return ViewOf(*it);
	}
	return ViewOf(roster.kept.front());
}

/** The roster day @p tick falls in: the last whose opening, by the rota it runs, came by then. */
static int64_t RosterDay(const PeepRoster &roster, ScaledTickCounter tick)
{
	const int64_t at = static_cast<int64_t>(tick);
	auto day_by = [at](uint16_t open) { return DivTowardsNegativeInf<int64_t>(at - open * static_cast<int64_t>(PEEP_TICKS_PER_MINUTE), PEEP_TICKS_PER_DAY); };
	const int64_t live_day = day_by(roster.open);
	if (live_day >= roster.live_from || roster.kept.empty()) return live_day;
	int64_t until = roster.live_from;
	for (auto it = roster.kept.rbegin(); it != roster.kept.rend(); ++it) {
		const int64_t day = std::min(until - 1, day_by(it->open));
		if (day >= it->from || std::next(it) == roster.kept.rend()) return day;
		until = it->from;
	}
	NOT_REACHED();
}

/** The tick duty @p duty of @p rota starts at on roster day @p day. */
static int64_t DutyStart(const DayRota &rota, int64_t day, size_t duty)
{
	return day * PEEP_TICKS_PER_DAY + (rota.open + rota.duties[duty].start) * static_cast<int64_t>(PEEP_TICKS_PER_MINUTE);
}

static int64_t DutyEnd(const DayRota &rota, int64_t day, size_t duty)
{
	return DutyStart(rota, day, duty) + rota.duties[duty].minutes * static_cast<int64_t>(PEEP_TICKS_PER_MINUTE);
}

/**
 * Where seat @p seat of @p slots sits round the rota: its rank among the seats by their bits read lowest first. Any run of seat indices, such as the seats
 * a growing team adds at the end or a short team's lowest ones, falls evenly round the rota, so empty seats share out over the shifts. The seats there
 * keep their order when more are added.
 */
static size_t SeatPlace(size_t seat, size_t slots)
{
	size_t place = 0;
	for (size_t bit = 1; bit <= seat; bit <<= 1) {
		if ((seat & bit) == 0) continue;
		const size_t low = seat & (bit - 1);
		place += (slots - 1 - low) / (bit * 2) + 1;
	}
	return place;
}

/** The seat at @p place round a rota of @p slots, the inverse of #SeatPlace. */
static size_t PlaceSeat(size_t place, size_t slots)
{
	size_t seat = 0;
	for (size_t bit = 1; seat + bit < slots; bit <<= 1) {
		const size_t zeros = (slots - 1 - seat) / (bit * 2) + 1;
		if (place < zeros) continue;
		place -= zeros;
		seat |= bit;
	}
	return seat;
}

/** How far @p rota has turned on roster day @p day, in places round it. */
static uint64_t RotaTurn(const DayRota &rota, int64_t day)
{
	const int64_t slots = static_cast<int64_t>(rota.slots);
	const uint64_t turns = static_cast<uint64_t>(((day % slots) + slots) % slots);
	return (turns * rota.duties.size() + rota.phase) % rota.slots;
}

/** The seat whose turn duty @p duty of @p rota is on roster day @p day. */
static size_t SlotOfDuty(const DayRota &rota, size_t duty, int64_t day)
{
	return PlaceSeat((duty + rota.slots - RotaTurn(rota, day)) % rota.slots, rota.slots);
}

/** The duty the worker in @p slot works on roster day @p day of @p rota, none on a rest day. */
static std::optional<size_t> DutyOfSlot(const DayRota &rota, size_t slot, int64_t day)
{
	if (slot >= rota.slots || rota.duties.empty()) return std::nullopt;
	const size_t duty = (SeatPlace(slot, rota.slots) + RotaTurn(rota, day)) % rota.slots;
	if (duty >= rota.duties.size()) return std::nullopt;
	return duty;
}

/** Whether @p seat holds the duty from @p start to @p end of @p vehicle, given up or not. */
static bool SeatHolds(const PeepSeat &seat, int64_t start, int64_t end, VehicleID vehicle)
{
	return seat.duty_end != 0 && static_cast<int64_t>(seat.duty_start) == start && static_cast<int64_t>(seat.duty_end) == end && seat.duty_vehicle == vehicle;
}

/**
 * Whether duty @p duty of roster day @p day, ended, was worked: each worker who came in at its start works one duty then. A vehicle duty whose own
 * driver came is worked, and those left over go to the other duties at that start, vehicle duties first, so a standby that covered fills the vehicle's.
 */
static bool EndedDutyFilled(const PeepRoster &roster, const DayRota &rota, size_t duty, int64_t day)
{
	const int64_t start = DutyStart(rota, day, duty);
	auto came = [&roster, start](size_t slot) {
		return slot < roster.seats.size() && roster.seats[slot].peep != PEEP_NONE && static_cast<int64_t>(roster.seats[slot].came_start) == start;
	};
	auto order = [&rota](size_t index) { return std::pair(rota.duties[index].vehicle == VehicleID::Invalid(), index); };
	const bool vehicles = std::ranges::any_of(rota.duties, [](const PeepDuty &other) { return other.vehicle != VehicleID::Invalid(); });
	/* Only a base of drivers has covers, so a site's duty reads its own seat alone. */
	if (!vehicles) return came(SlotOfDuty(rota, duty, day));
	if (rota.duties[duty].vehicle != VehicleID::Invalid() && came(SlotOfDuty(rota, duty, day))) return true;
	size_t workers = 0;
	for (size_t slot = 0; slot < roster.seats.size(); slot++) {
		if (came(slot)) workers++;
	}
	size_t rank = 0;
	for (size_t other = 0; other < rota.duties.size(); other++) {
		if (DutyStart(rota, day, other) != start) continue;
		const size_t slot = SlotOfDuty(rota, other, day);
		if (slot >= roster.seats.size() || roster.seats[slot].peep == PEEP_NONE) continue;
		if (rota.duties[other].vehicle != VehicleID::Invalid() && came(slot)) {
			workers--;
		} else if (order(other) < order(duty)) {
			rank++;
		}
	}
	return rank < workers;
}

/**
 * Whether duty @p duty of roster day @p day is filled at @p now. Before it starts, a worker holds its slot and has not given it up. Under way, that worker
 * is at its post. Once it ended, #EndedDutyFilled decides. A driver's duty given up is filled by the standby that covers it.
 */
static bool DutyFilled(const PeepRoster &roster, const DayRota &rota, size_t duty, int64_t day, ScaledTickCounter now)
{
	if (rota.slots == 0) return false;
	const size_t slot = SlotOfDuty(rota, duty, day);
	if (slot >= roster.seats.size() || roster.seats[slot].peep == PEEP_NONE) return false;
	const PeepSeat &seat = roster.seats[slot];
	const int64_t start = DutyStart(rota, day, duty);
	const int64_t end = DutyEnd(rota, day, duty);
	const int64_t tick = static_cast<int64_t>(now);
	const VehicleID vehicle = rota.duties[duty].vehicle;
	if (tick >= end) return EndedDutyFilled(roster, rota, duty, day);
	const PeepSeat *post = SeatHolds(seat, start, end, vehicle) ? &seat : nullptr;
	if (post != nullptr && seat.duty_place == INVALID_TILE) {
		if (vehicle == VehicleID::Invalid()) return false;
		/* A bigger crew has several duties at these times. Covers go to the slots that gave one up, in slot order. A crew-mate working its own duty at these times is no cover. */
		std::vector<size_t> turns;
		for (size_t other = 0; other < rota.duties.size(); other++) {
			if (rota.duties[other].vehicle == vehicle && DutyStart(rota, day, other) == start && DutyEnd(rota, day, other) == end) turns.push_back(SlotOfDuty(rota, other, day));
		}
		size_t rank = 0;
		for (const size_t turn : turns) {
			if (turn < slot && roster.seats[turn].peep != PEEP_NONE && SeatHolds(roster.seats[turn], start, end, vehicle) && roster.seats[turn].duty_place == INVALID_TILE) rank++;
		}
		post = nullptr;
		for (size_t other = 0; other < roster.seats.size() && post == nullptr; other++) {
			const PeepSeat &cover = roster.seats[other];
			if (cover.peep == PEEP_NONE || cover.duty_place == INVALID_TILE || !SeatHolds(cover, start, end, vehicle) || DriverAway(cover.peep) || std::ranges::find(turns, other) != turns.end()) continue;
			if (rank == 0) post = &cover;
			rank--;
		}
		if (post == nullptr) return false;
	}
	if (tick < start) return true;
	if (post == nullptr) return false;
	const Peep &peep = _peep_world.peeps[post->peep];
	return peep.state == PeepState::AtWork && peep.place == post->duty_place;
}

PeepRoster *PeepRosterAt(PeepRosterKey key)
{
	if (key.tile == INVALID_TILE) return nullptr;
	const auto it = _peep_world.rosters.find(key);
	return it != _peep_world.rosters.end() ? &it->second : nullptr;
}

/** The slot of @p index on @p roster, none when it holds none. */
static std::optional<size_t> SlotOf(const PeepRoster &roster, uint32_t index)
{
	for (size_t slot = 0; slot < roster.seats.size(); slot++) {
		if (roster.seats[slot].peep == index) return slot;
	}
	return std::nullopt;
}

PeepSeat *FindPeepSeat(uint32_t index)
{
	PeepRoster *roster = PeepRosterAt(PeepRosterKeyOf(_peep_world.peeps[index]));
	if (roster == nullptr) return nullptr;
	const std::optional<size_t> slot = SlotOf(*roster, index);
	return slot.has_value() ? &roster->seats[*slot] : nullptr;
}

bool IsPeepRosterWorker(const Peep &peep)
{
	return PeepRosterAt(PeepRosterKeyOf(peep)) != nullptr;
}

/**
 * The empty slot of @p roster farthest round the rota from every taken one, the lowest on a tie, one added when none is empty. Slots near each other round
 * the rota rest on the same days and work the same shift, so a short team spread out leaves no day or shift with every post empty.
 */
static size_t SpreadSlot(PeepRoster &roster)
{
	const size_t slots = roster.seats.size();
	std::vector<size_t> places(slots);
	for (size_t slot = 0; slot < slots; slot++) places[slot] = SeatPlace(slot, slots);
	std::optional<size_t> best;
	size_t best_gap = 0;
	for (size_t slot = 0; slot < slots; slot++) {
		if (roster.seats[slot].peep != PEEP_NONE) continue;
		size_t gap = slots;
		for (size_t taken = 0; taken < slots; taken++) {
			if (roster.seats[taken].peep == PEEP_NONE) continue;
			const size_t apart = places[slot] > places[taken] ? places[slot] - places[taken] : places[taken] - places[slot];
			gap = std::min(gap, std::min(apart, slots - apart));
		}
		if (best.has_value() && gap <= best_gap) continue;
		best = slot;
		best_gap = gap;
	}
	if (best.has_value()) return *best;
	roster.seats.emplace_back();
	return slots;
}

/** Wake @p roster's workers waiting at home for a duty they have not set out for, since a change moves their duties. One due this tick plans its way anyway. */
static void RewakeWaiting(const PeepRoster &roster)
{
	const ScaledTickCounter now = _scaled_tick_counter;
	for (const PeepSeat &seat : roster.seats) {
		if (seat.peep == PEEP_NONE || (seat.duty_end > now && seat.duty_place != INVALID_TILE)) continue;
		Peep &peep = _peep_world.peeps[seat.peep];
		if (peep.state != PeepState::Home || peep.purpose != PeepPurpose::Work || peep.next_event <= now) continue;
		UnlinkFromWheel(seat.peep);
		WakeAt(seat.peep, NextDeparture(peep, now));
	}
}

static PeepRota LiveRota(const PeepRoster &roster)
{
	return {roster.live_from, roster.open, roster.duties, static_cast<uint32_t>(roster.seats.size()), roster.phase};
}

/** Whether a worker of @p roster may have set out by @p plan_until for a duty of roster day @p day or later, as the rotas it holds run those days. */
static bool PlannedFrom(const PeepRoster &roster, int64_t day, int64_t plan_until)
{
	auto opens_by = [plan_until](int64_t first, uint16_t open) { return first * PEEP_TICKS_PER_DAY + open * static_cast<int64_t>(PEEP_TICKS_PER_MINUTE) <= plan_until; };
	if (opens_by(std::max(day, roster.live_from), roster.open)) return true;
	for (size_t k = 0; k < roster.kept.size(); k++) {
		const int64_t until = k + 1 < roster.kept.size() ? roster.kept[k + 1].from : roster.live_from;
		if (until > day && opens_by(std::max(day, roster.kept[k].from), roster.kept[k].open)) return true;
	}
	return false;
}

/** The first roster day, opening at @p open, that a change to @p roster made at @p now can take: one after today that opens, by the old rotas and the new, after any worker could have set out for one of its duties. */
static int64_t ChangeDay(PeepRosterKey key, const PeepRoster &roster, uint16_t open, ScaledTickCounter now)
{
	/* A driver plans further ahead by its relief lead and van round (DriverPlanExtra). */
	const int64_t ahead = ROSTER_PLAN_TICKS + (key.staff == PeepStaff::Drivers ? DRIVER_PLAN_EXTRA_MOST_TICKS + RELIEF_LEAD_MAX_TICKS : 0);
	const int64_t plan_until = static_cast<int64_t>(now) + ahead;
	const int64_t first_open = DivTowardsNegativeInf<int64_t>(plan_until - open * static_cast<int64_t>(PEEP_TICKS_PER_MINUTE), PEEP_TICKS_PER_DAY) + 1;
	int64_t day = std::max(first_open, RosterDay(roster, now) + 1);
	while (PlannedFrom(roster, day, plan_until)) day++;
	return day;
}

/** A slot's latest duty end and the days it worked running up to a roster day, by the rotas that ran the week before. */
struct SlotPast {
	std::optional<int64_t> last_end;
	uint run = 0;
};

static SlotPast PastOf(const PeepRoster &roster, size_t slot, int64_t from)
{
	SlotPast past;
	bool running = true;
	for (int64_t day = from - 1; day >= from - static_cast<int64_t>(ROTA_WEEK_DAYS); day--) {
		const DayRota rota = RotaOn(roster, day);
		const std::optional<size_t> duty = DutyOfSlot(rota, slot, day);
		if (!duty.has_value()) {
			running = false;
			continue;
		}
		if (running) past.run++;
		past.last_end = std::max(past.last_end.value_or(INT64_MIN), DutyEnd(rota, day, *duty));
	}
	return past;
}

/**
 * The phase for @p roster's current rota from roster day @p from that leaves the fewest of its workers a first duty within #ROTA_REST_TICKS of their
 * last, or more than #ROTA_WORK_DAYS days running; on a tie the one that keeps the most on the duty start @p planned gives them that day.
 * Without it a change turns every slot anew.
 */
static uint32_t SwitchPhase(const PeepRoster &roster, int64_t from, std::span<const std::optional<int64_t>> planned)
{
	std::vector<size_t> taken;
	std::vector<SlotPast> pasts;
	for (size_t slot = 0; slot < roster.seats.size(); slot++) {
		if (roster.seats[slot].peep == PEEP_NONE) continue;
		taken.push_back(slot);
		pasts.push_back(PastOf(roster, slot, from));
	}
	uint32_t best = 0;
	size_t best_clashes = SIZE_MAX;
	size_t best_kept = 0;
	for (uint32_t phase = 0; phase < roster.seats.size(); phase++) {
		const DayRota after{roster.open, roster.duties, roster.seats.size(), phase};
		size_t clashes = 0;
		size_t kept = 0;
		for (size_t i = 0; i < taken.size() && clashes <= best_clashes; i++) {
			const size_t slot = taken[i];
			int64_t day = from;
			std::optional<size_t> duty = DutyOfSlot(after, slot, day);
			const std::optional<int64_t> start_from = duty.has_value() ? std::optional(DutyStart(after, from, *duty)) : std::nullopt;
			if (slot < planned.size() && start_from == planned[slot]) kept++;
			while (!duty.has_value() && day < from + static_cast<int64_t>(ROTA_WEEK_DAYS)) duty = DutyOfSlot(after, slot, ++day);
			if (!duty.has_value()) continue;
			if (pasts[i].last_end.has_value() && DutyStart(after, day, *duty) - *pasts[i].last_end < ROTA_REST_TICKS) {
				clashes++;
				continue;
			}
			if (day != from) continue;
			uint run = pasts[i].run + 1;
			while (run <= ROTA_WORK_DAYS && DutyOfSlot(after, slot, ++day).has_value()) run++;
			if (run > ROTA_WORK_DAYS) clashes++;
		}
		if (clashes > best_clashes || (clashes == best_clashes && kept <= best_kept)) continue;
		best = phase;
		best_clashes = clashes;
		best_kept = kept;
		if (clashes == 0 && kept == taken.size()) break;
	}
	return best;
}

/** Run @p roster's current rota from roster day @p from on, keeping @p before for the days until then if it already ran or has workers setting out for it. */
static void ChangeRota(PeepRoster &roster, PeepRota before, int64_t from)
{
	if (roster.open == before.open && roster.duties == before.duties && roster.seats.size() == before.slots) return;
	/* Each slot's duty start on that day as planned until now, which the new rota keeps where it can. */
	const DayRota was = from >= roster.live_from ? ViewOf(before) : RotaOn(roster, from);
	std::vector<std::optional<int64_t>> planned(roster.seats.size());
	for (size_t slot = 0; slot < planned.size(); slot++) {
		const std::optional<size_t> duty = DutyOfSlot(was, slot, from);
		if (duty.has_value()) planned[slot] = DutyStart(was, from, *duty);
	}
	while (!roster.kept.empty() && roster.kept.back().from >= from) roster.kept.pop_back();
	if (before.from < from) roster.kept.push_back(std::move(before));
	roster.live_from = from;
	roster.phase = SwitchPhase(roster, from, planned);
	RewakeWaiting(roster);
}

void TakePeepSeat(PeepRosterKey key, uint32_t index)
{
	PeepRoster *roster = PeepRosterAt(key);
	if (roster == nullptr || SlotOf(*roster, index).has_value()) return;
	Peep &peep = _peep_world.peeps[index];
	/* A roster has no night jobs: its rota gives night duties to whoever's turn it is. */
	if (peep.night_shift) {
		peep.night_shift = false;
		_peep_world.buildings.find(key.tile)->second.night_workers--;
	}
	PeepRota before = LiveRota(*roster);
	const int64_t from = ChangeDay(key, *roster, roster->open, _scaled_tick_counter);
	PeepSeat &seat = roster->seats[SpreadSlot(*roster)];
	seat = PeepSeat{index, 0, 0, INVALID_TILE};
	ChangeRota(*roster, std::move(before), from);
}

void LeavePeepSeat(PeepRosterKey key, uint32_t index)
{
	PeepRoster *roster = PeepRosterAt(key);
	if (roster == nullptr) return;
	const std::optional<size_t> slot = SlotOf(*roster, index);
	if (!slot.has_value()) return;
	PeepRota before = LiveRota(*roster);
	const int64_t from = ChangeDay(key, *roster, roster->open, _scaled_tick_counter);
	roster->seats[*slot] = PeepSeat{};
	FitSeats(*roster);
	ChangeRota(*roster, std::move(before), from);
}

void SetPeepRoster(PeepRosterKey key, uint16_t open, std::vector<PeepDuty> duties, uint16_t team)
{
	std::ranges::stable_sort(duties, std::greater{}, &PeepDuty::start);
	open %= PEEP_DAY_MINUTES;
	const auto [it, fresh] = _peep_world.rosters.try_emplace(key);
	PeepRoster &roster = it->second;
	if (!fresh) {
		PeepRota before = LiveRota(roster);
		const int64_t from = ChangeDay(key, roster, open, _scaled_tick_counter);
		roster.open = open;
		roster.duties = std::move(duties);
		roster.team = team;
		FitSeats(roster);
		ChangeRota(roster, std::move(before), from);
		return;
	}
	roster.open = open;
	roster.duties = std::move(duties);
	roster.team = team;
	FitSeats(roster);
	/* Staff hired before the site had a roster take their slots in index order, as every client lists them. Drivers are hired onto their roster. */
	const auto workplace = _peep_world.buildings.find(key.tile);
	if (key.staff == PeepStaff::Site && workplace != _peep_world.buildings.end()) {
		std::vector<uint32_t> workers = ListMembers(workplace->second.first_worker, &Peep::next_worker);
		std::ranges::sort(workers);
		for (const uint32_t index : workers) TakePeepSeat(key, index);
	}
	/* A new roster runs from today, as nobody has set out for it yet. */
	roster.kept.clear();
	roster.phase = 0;
	roster.live_from = DivTowardsNegativeInf<int64_t>(static_cast<int64_t>(_scaled_tick_counter) - roster.open * PEEP_TICKS_PER_MINUTE, PEEP_TICKS_PER_DAY);
	RewakeWaiting(roster);
}

void PrunePeepRotas(ScaledTickCounter now)
{
	if (now % PEEP_TICKS_PER_HOUR != 0) return;
	for (auto &[tile, roster] : _peep_world.rosters) {
		if (roster.kept.empty()) continue;
		/* SwitchPhase reads the week before a change, which starts at most two days on. */
		const int64_t week_ago = RosterDay(roster, now) - ROTA_WEEK_DAYS;
		size_t ended = 0;
		while (ended < roster.kept.size() && (ended + 1 < roster.kept.size() ? roster.kept[ended + 1].from : roster.live_from) <= week_ago) ended++;
		roster.kept.erase(roster.kept.begin(), roster.kept.begin() + ended);
	}
}

void ClosePeepRoster(PeepRosterKey key)
{
	_peep_world.rosters.erase(key);
}

void ReleasePeepRoster(PeepRosterKey key)
{
	const auto found = _peep_world.rosters.find(key);
	if (found == _peep_world.rosters.end()) return;
	const PeepRoster roster = std::move(found->second);
	_peep_world.rosters.erase(found);
	RewakeWaiting(roster);
}

std::optional<PeepDutyTime> NextPeepDuty(uint32_t index, ScaledTickCounter from)
{
	const PeepRoster *roster = PeepRosterAt(PeepRosterKeyOf(_peep_world.peeps[index]));
	if (roster == nullptr) return std::nullopt;
	const std::optional<size_t> slot = SlotOf(*roster, index);
	if (!slot.has_value()) return std::nullopt;
	const int64_t today = RosterDay(*roster, from);
	for (int64_t day = today - 1; day <= today + DUTY_SEARCH_DAYS; day++) {
		const DayRota rota = RotaOn(*roster, day);
		const std::optional<size_t> duty = DutyOfSlot(rota, *slot, day);
		if (!duty.has_value()) continue;
		const int64_t end = DutyEnd(rota, day, *duty);
		if (end <= static_cast<int64_t>(from)) continue;
		const int64_t start = std::max<int64_t>(DutyStart(rota, day, *duty), 0);
		const TileIndex place = rota.duties[*duty].place;
		return PeepDutyTime{static_cast<ScaledTickCounter>(start), static_cast<ScaledTickCounter>(end), place != INVALID_TILE ? place : _peep_world.peeps[index].work, rota.duties[*duty].vehicle};
	}
	return std::nullopt;
}

/** The duty @p duty of @p rota on roster day @p day as a vehicle's duty, with the driver whose turn it is on @p roster. */
static PeepVehicleDuty VehicleDutyOf(const PeepRoster &roster, const DayRota &rota, int64_t day, size_t duty)
{
	PeepVehicleDuty found;
	const PeepDuty &shift = rota.duties[duty];
	found.time = {static_cast<ScaledTickCounter>(std::max<int64_t>(DutyStart(rota, day, duty), 0)), static_cast<ScaledTickCounter>(std::max<int64_t>(DutyEnd(rota, day, duty), 0)), shift.place, shift.vehicle};
	const size_t slot = SlotOfDuty(rota, duty, day);
	if (slot < roster.seats.size()) found.peep = roster.seats[slot].peep;
	found.day = day;
	return found;
}

std::optional<PeepVehicleDuty> NextPeepVehicleDuty(PeepRosterKey key, VehicleID vehicle, ScaledTickCounter from)
{
	const PeepRoster *roster = PeepRosterAt(key);
	if (roster == nullptr) return std::nullopt;
	std::optional<PeepVehicleDuty> best;
	const int64_t today = RosterDay(*roster, from);
	for (int64_t day = today - 1; day <= today + DUTY_SEARCH_DAYS; day++) {
		const DayRota rota = RotaOn(*roster, day);
		/* A later roster day's duties all start after this day's opening. */
		if (best.has_value() && day * PEEP_TICKS_PER_DAY + rota.open * static_cast<int64_t>(PEEP_TICKS_PER_MINUTE) > static_cast<int64_t>(best->time.start)) break;
		if (rota.slots == 0) continue;
		for (size_t duty = 0; duty < rota.duties.size(); duty++) {
			if (rota.duties[duty].vehicle != vehicle || DutyEnd(rota, day, duty) <= static_cast<int64_t>(from)) continue;
			const PeepVehicleDuty found = VehicleDutyOf(*roster, rota, day, duty);
			if (!best.has_value() || found.time.start < best->time.start) best = found;
		}
	}
	return best;
}

std::vector<PeepVehicleDuty> PeepVehicleDutiesOn(PeepRosterKey key, VehicleID vehicle, ScaledTickCounter at)
{
	std::vector<PeepVehicleDuty> duties;
	const PeepRoster *roster = PeepRosterAt(key);
	if (roster == nullptr) return duties;
	const int64_t day = RosterDay(*roster, at);
	const DayRota rota = RotaOn(*roster, day);
	if (rota.slots == 0) return duties;
	for (size_t duty = rota.duties.size(); duty-- > 0;) {
		if (rota.duties[duty].vehicle == vehicle) duties.push_back(VehicleDutyOf(*roster, rota, day, duty));
	}
	return duties;
}

std::vector<PeepDutyTime> PeepVehicleDutiesBeforeLive(PeepRosterKey key, VehicleID vehicle, ScaledTickCounter from)
{
	std::vector<PeepDutyTime> duties;
	const PeepRoster *roster = PeepRosterAt(key);
	if (roster == nullptr || roster->seats.empty()) return duties;
	const DayRota live{roster->open, roster->duties, roster->seats.size(), roster->phase};
	for (int64_t day = RosterDay(*roster, from) - 1; day < roster->live_from; day++) {
		const DayRota rota = RotaOn(*roster, day);
		std::vector<std::pair<int64_t, int64_t>> runs;
		for (size_t duty = 0; duty < rota.duties.size(); duty++) {
			if (rota.duties[duty].vehicle == vehicle) runs.emplace_back(DutyStart(rota, day, duty), DutyEnd(rota, day, duty));
		}
		for (size_t duty = live.duties.size(); duty-- > 0;) {
			if (live.duties[duty].vehicle != vehicle) continue;
			const int64_t start = DutyStart(live, day, duty);
			const int64_t end = DutyEnd(live, day, duty);
			/* A duty the day's old rota runs at the same times is covered, and one overlapping its other times leaves the day to its old hours. */
			const auto same = std::ranges::find(runs, std::pair{start, end});
			if (same != runs.end()) {
				runs.erase(same);
				continue;
			}
			if (std::ranges::any_of(runs, [start, end](const auto &run) { return run.first < end && start < run.second; })) continue;
			if (end <= static_cast<int64_t>(from)) continue;
			duties.push_back({static_cast<ScaledTickCounter>(std::max<int64_t>(start, 0)), static_cast<ScaledTickCounter>(end), live.duties[duty].place, vehicle});
		}
	}
	return duties;
}

std::vector<PeepVehicleDuty> PeepRosterDutiesIn(PeepRosterKey key, ScaledTickCounter from, ScaledTickCounter until)
{
	std::vector<PeepVehicleDuty> duties;
	const PeepRoster *roster = PeepRosterAt(key);
	if (roster == nullptr) return duties;
	for (int64_t day = RosterDay(*roster, from) - 1; day <= RosterDay(*roster, until); day++) {
		const DayRota rota = RotaOn(*roster, day);
		if (rota.slots == 0) continue;
		for (size_t duty = 0; duty < rota.duties.size(); duty++) {
			if (DutyEnd(rota, day, duty) <= static_cast<int64_t>(from) || DutyStart(rota, day, duty) >= static_cast<int64_t>(until)) continue;
			duties.push_back(VehicleDutyOf(*roster, rota, day, duty));
		}
	}
	std::ranges::stable_sort(duties, {}, [](const PeepVehicleDuty &duty) { return std::pair{duty.time.start, duty.peep}; });
	return duties;
}

int64_t PeepRosterDutyDay(PeepRosterKey key, const PeepDutyTime &duty)
{
	const PeepRoster *roster = PeepRosterAt(key);
	if (roster == nullptr) return 0;
	/* Around a rota change a day's opening moves, so a duty can start in the roster day after or before the one that lists it. */
	const int64_t near = RosterDay(*roster, duty.start);
	for (const int64_t day : {near, near - 1, near + 1}) {
		const DayRota rota = RotaOn(*roster, day);
		for (size_t index = 0; index < rota.duties.size(); index++) {
			if (rota.duties[index].vehicle != duty.vehicle) continue;
			const int64_t start = std::max<int64_t>(DutyStart(rota, day, index), 0);
			if (start == static_cast<int64_t>(duty.start) && DutyEnd(rota, day, index) == static_cast<int64_t>(duty.end)) return day;
		}
	}
	return near;
}

std::vector<PeepDutyTime> PeepDutiesNear(uint32_t index, ScaledTickCounter start, ScaledTickCounter end)
{
	std::vector<PeepDutyTime> near;
	const PeepRoster *roster = PeepRosterAt(PeepRosterKeyOf(_peep_world.peeps[index]));
	if (roster == nullptr) return near;
	const std::optional<size_t> slot = SlotOf(*roster, index);
	if (!slot.has_value()) return near;
	const int64_t from = static_cast<int64_t>(start) - ROTA_REST_TICKS;
	const int64_t until = static_cast<int64_t>(end) + ROTA_REST_TICKS;
	const int64_t first_day = RosterDay(*roster, static_cast<ScaledTickCounter>(std::max<int64_t>(from, 0))) - 1;
	for (int64_t day = first_day; day <= RosterDay(*roster, static_cast<ScaledTickCounter>(until)); day++) {
		const DayRota rota = RotaOn(*roster, day);
		const std::optional<size_t> duty = DutyOfSlot(rota, *slot, day);
		if (!duty.has_value()) continue;
		const int64_t duty_start = DutyStart(rota, day, *duty);
		const int64_t duty_end = DutyEnd(rota, day, *duty);
		if (duty_end <= from || duty_start >= until) continue;
		const TileIndex place = rota.duties[*duty].place;
		near.push_back({static_cast<ScaledTickCounter>(std::max<int64_t>(duty_start, 0)), static_cast<ScaledTickCounter>(duty_end), place != INVALID_TILE ? place : _peep_world.peeps[index].work, rota.duties[*duty].vehicle});
	}
	return near;
}

void MovePeepVehicleDuties(PeepRosterKey key, VehicleID from, VehicleID to)
{
	PeepRoster *roster = PeepRosterAt(key);
	if (roster == nullptr) return;
	auto move = [from, to](std::vector<PeepDuty> &duties) {
		for (PeepDuty &duty : duties) {
			if (duty.vehicle == from) duty.vehicle = to;
		}
	};
	move(roster->duties);
	for (PeepRota &rota : roster->kept) move(rota.duties);
	for (PeepSeat &seat : roster->seats) {
		if (seat.duty_vehicle == from) seat.duty_vehicle = to;
	}
}

std::optional<ScaledTickCounter> NextPeepRestDay(uint32_t index, ScaledTickCounter from, ScaledTickCounter before)
{
	const PeepRoster *roster = PeepRosterAt(PeepRosterKeyOf(_peep_world.peeps[index]));
	if (roster == nullptr) return std::nullopt;
	const std::optional<size_t> slot = SlotOf(*roster, index);
	if (!slot.has_value()) return std::nullopt;
	for (int64_t day = RosterDay(*roster, from); day <= RosterDay(*roster, before); day++) {
		const DayRota rota = RotaOn(*roster, day);
		const int64_t opens = day * PEEP_TICKS_PER_DAY + rota.open * static_cast<int64_t>(PEEP_TICKS_PER_MINUTE);
		if (opens < static_cast<int64_t>(from) || DutyOfSlot(rota, *slot, day).has_value()) continue;
		return static_cast<ScaledTickCounter>(opens);
	}
	return std::nullopt;
}

bool PeepWorksRosterDay(const Peep &peep, uint64_t day)
{
	const PeepRoster *roster = PeepRosterAt(PeepRosterKeyOf(peep));
	const uint32_t index = static_cast<uint32_t>(&peep - _peep_world.peeps.data());
	const std::optional<size_t> slot = roster != nullptr ? SlotOf(*roster, index) : std::nullopt;
	if (!slot.has_value()) return true;
	return DutyOfSlot(RotaOn(*roster, static_cast<int64_t>(day)), *slot, static_cast<int64_t>(day)).has_value();
}

bool PeepRestsAt(uint32_t index, ScaledTickCounter tick)
{
	const PeepRoster *roster = PeepRosterAt(PeepRosterKeyOf(_peep_world.peeps[index]));
	const std::optional<size_t> slot = roster != nullptr ? SlotOf(*roster, index) : std::nullopt;
	if (!slot.has_value()) return false;
	const int64_t day = RosterDay(*roster, tick);
	return !DutyOfSlot(RotaOn(*roster, day), *slot, day).has_value();
}

uint PeepRosterDayDuties(const PeepRoster &roster, ScaledTickCounter now)
{
	return static_cast<uint>(RotaOn(roster, RosterDay(roster, now)).duties.size());
}

PeepShiftNow PeepRosterNow(const PeepRoster &roster, ScaledTickCounter now)
{
	const int64_t tick = static_cast<int64_t>(now);
	const int64_t today = RosterDay(roster, now);
	PeepShiftNow shift;
	/* Outside every duty, the shift that started last still sets the share, so loading stays as it was until the next one starts. */
	int64_t last_start = INT64_MIN;
	for (int64_t day = today - 1; day <= today; day++) {
		const DayRota rota = RotaOn(roster, day);
		for (size_t duty = 0; duty < rota.duties.size(); duty++) {
			const int64_t start = DutyStart(rota, day, duty);
			if (start > tick) continue;
			last_start = std::max(last_start, start);
			if (tick >= DutyEnd(rota, day, duty)) continue;
			shift.duties++;
			if (DutyFilled(roster, rota, duty, day, now)) shift.filled++;
		}
	}
	shift.under_way = shift.duties > 0;
	if (shift.under_way) return shift;
	for (int64_t day = today - 1; day <= today; day++) {
		const DayRota rota = RotaOn(roster, day);
		for (size_t duty = 0; duty < rota.duties.size(); duty++) {
			if (DutyStart(rota, day, duty) != last_start) continue;
			shift.duties++;
			if (DutyFilled(roster, rota, duty, day, now)) shift.filled++;
		}
	}
	return shift;
}

uint32_t PeepRosterShare(const PeepRoster &roster, ScaledTickCounter now)
{
	const PeepShiftNow shift = PeepRosterNow(roster, now);
	if (shift.duties == 0) return PEEP_STAFF_SHARE_FULL;
	return static_cast<uint32_t>((static_cast<uint64_t>(shift.filled) * PEEP_STAFF_SHARE_FULL + shift.duties - 1) / shift.duties);
}

uint32_t PeepSiteShare(TileIndex tile, const PeepBuilding &workplace)
{
	if (const PeepRoster *roster = PeepRosterAt(SiteKey(tile)); roster != nullptr) return PeepRosterShare(*roster, _scaled_tick_counter);
	if (workplace.jobs == 0) return PEEP_STAFF_SHARE_FULL;
	const uint64_t share = (static_cast<uint64_t>(workplace.workers) * PEEP_STAFF_SHARE_FULL + workplace.jobs - 1) / workplace.jobs;
	return static_cast<uint32_t>(std::min<uint64_t>(share, PEEP_STAFF_SHARE_FULL));
}

uint PeepRosterUnseated(const PeepRoster &roster, ScaledTickCounter now)
{
	const int64_t today = RosterDay(roster, now);
	const DayRota rota = RotaOn(roster, today);
	if (rota.slots == 0) return static_cast<uint>(rota.duties.size());
	uint unseated = 0;
	for (size_t duty = 0; duty < rota.duties.size(); duty++) {
		const size_t slot = SlotOfDuty(rota, duty, today);
		if (slot >= roster.seats.size() || roster.seats[slot].peep == PEEP_NONE) unseated++;
	}
	return unseated;
}

std::vector<PeepShiftFill> PeepRosterShifts(const PeepRoster &roster, ScaledTickCounter now)
{
	std::vector<PeepShiftFill> shifts;
	const int64_t today = RosterDay(roster, now);
	const DayRota rota = RotaOn(roster, today);
	/* The duties run the latest start first, so the shifts come out from the opening on. */
	for (size_t duty = rota.duties.size(); duty-- > 0;) {
		const uint16_t minute = (rota.open + rota.duties[duty].start) % PEEP_DAY_MINUTES;
		if (shifts.empty() || shifts.back().minute != minute) shifts.push_back({minute, 0, 0});
		shifts.back().duties++;
		if (DutyFilled(roster, rota, duty, today, now)) shifts.back().filled++;
	}
	return shifts;
}

bool PeepStationServedAt(StationID station, uint minute)
{
	const auto hours = _peep_world.station_hours.find(station);
	/* A stop with no count yet, or not a company's, is taken as served. */
	if (hours == _peep_world.station_hours.end()) return true;
	return PeepHoursHold(hours->second, minute);
}

/** The last peep tick up to @p at when a service calls at @p station. */
static ScaledTickCounter LastServedBy(StationID station, ScaledTickCounter at)
{
	const uint minute = static_cast<uint>(at / PEEP_TICKS_PER_MINUTE % PEEP_DAY_MINUTES);
	if (PeepStationServedAt(station, minute)) return at;
	const PeepHours hours = _peep_world.station_hours.find(station)->second;
	const uint since_close = (minute + PEEP_DAY_MINUTES - hours.open) % PEEP_DAY_MINUTES - hours.minutes;
	return at - std::min<uint64_t>(at, since_close * PEEP_TICKS_PER_MINUTE);
}

/** One way of a line that makes a hop of a route, as its runs call. */
struct RouteLineWay {
	bool timed; ///< It has departures to go by.
	bool goes_round; ///< Its vehicles go on past its last stop, which is its first.
	uint vehicles; ///< How many take its runs in turn.
	std::vector<LineCall> calls;
	std::vector<StateTicks> runs; ///< When its runs leave, the earliest first.

	std::optional<StateTicks> LastRunBy(StateTicks tick) const
	{
		const auto after = std::ranges::upper_bound(this->runs, tick);
		return after == this->runs.begin() ? std::nullopt : std::make_optional(*std::prev(after));
	}

	/**
	 * The run round a loop that brings riders to the first stop for @p run. They stay aboard the vehicle that takes both,
	 * but one with no run to take within #LINE_IDLE_TICKS goes to a depot, and they get off and change.
	 */
	std::optional<StateTicks> RunBefore(StateTicks run) const
	{
		const Ticks round = this->calls.back().offset;
		const size_t place = std::ranges::lower_bound(this->runs, run) - this->runs.begin();
		if (place >= this->vehicles) {
			const StateTicks own = this->runs[place - this->vehicles];
			const std::optional<StateTicks> in_time = this->LastRunBy(run - round - LINE_TURNAROUND_TICKS);
			if (run - round - LINE_IDLE_TICKS <= own) return in_time.has_value() ? std::min(own, *in_time) : in_time;
		}
		return this->LastRunBy(run - round - static_cast<Ticks>(ROSTER_WALK_SLACK_TICKS));
	}

	/** Whether a rider for @p next stays aboard at the call @p call, since the vehicle goes there next. */
	bool GoesOnTo(StationID next, size_t call) const
	{
		if (call + 1 < this->calls.size()) return this->calls[call + 1].station == next;
		return this->goes_round && this->calls[1].station == next;
	}
};

/** The ways of running lines with room for @p cargo that go from one of @p stops straight to the next, with their runs that are out at any time from @p from to @p until. */
static std::vector<RouteLineWay> LineWaysAlong(CargoType cargo, std::span<const StationID> stops, StateTicks from, StateTicks until)
{
	std::vector<RouteLineWay> ways;
	for (const Line *line : Line::Iterate()) {
		const auto calls_at = [line](StationID stop) { return std::ranges::find(line->stops, stop) != line->stops.end(); };
		const bool near_a_hop = std::ranges::adjacent_find(stops, [&](StationID a, StationID b) { return calls_at(a) && calls_at(b); }) != stops.end();
		if (!near_a_hop || !LinePassengers(*line).Test(cargo) || !LineHasRunningMember(*line)) continue;
		for (uint8_t terminus = 0; terminus < line->Termini(); terminus++) {
			RouteLineWay way;
			way.calls = LineRunCalls(*line, terminus, cargo);
			if (way.calls.size() < 2) continue;
			way.timed = LineRunsFrom(*line, terminus);
			way.goes_round = line->shape == LineShape::Loop && way.calls.front().station == way.calls.back().station;
			way.vehicles = LineWayFleets(*line, true)[terminus];
			/* A rider boarding at its last call can have waited aboard at a loop's first stop before. */
			for (const LineDeparture &run : LineCoveredDepartures(*line, terminus, from - way.calls.back().offset - LINE_IDLE_TICKS, until)) way.runs.push_back(run.tick);
			ways.push_back(std::move(way));
		}
	}
	return ways;
}

/** How many hops up to the stop @p at of @p stops a run makes that calls there at its call @p call. */
static size_t HopsMadeUpTo(std::span<const StationID> stops, size_t at, std::span<const LineCall> calls, size_t call)
{
	if (calls[call].station != stops[at]) return 0;
	size_t hops = 0;
	while (hops < std::min(at, call) && calls[call - hops - 1].station == stops[at - hops - 1]) hops++;
	return hops;
}

std::optional<ScaledTickCounter> LatestPeepRouteBoarding(CargoType cargo, StationID board, std::span<const PeepRouteHop> hops, ScaledTickCounter earliest, ScaledTickCounter arrive_by)
{
	std::vector<StationID> stops{board};
	for (const PeepRouteHop &hop : hops) stops.push_back(hop.to);
	const StateTicksDelta delta = PeepClockStateTicksDelta();
	const StateTicks from = StateTicks{static_cast<int64_t>(earliest)} + delta;
	const std::vector<RouteLineWay> ways = LineWaysAlong(cargo, stops, from, StateTicks{static_cast<int64_t>(arrive_by)} + delta);

	/** The latest a rider can be at a stop and still make it. */
	struct StopTime {
		std::optional<ScaledTickCounter> by_line;
		std::optional<ScaledTickCounter> by_estimate; ///< With a vehicle of no line, its wait counted in.
	};
	std::vector<StopTime> times(stops.size());
	times.back().by_line = arrive_by;
	/* Back from the last stop. Every ride from a stop ends at a later one, so a stop's times are final when its turn comes. */
	for (size_t at = stops.size() - 1; at > 0; at--) {
		const std::optional<ScaledTickCounter> leaves = std::max(times[at].by_line, times[at].by_estimate);
		if (!leaves.has_value()) continue;
		const bool goes_on = at + 1 < stops.size();
		const uint64_t change = goes_on ? ROSTER_WALK_SLACK_TICKS : 0;
		const StateTicks until = StateTicks{static_cast<int64_t>(*leaves - std::min<uint64_t>(*leaves, change))} + delta;
		bool timed = false;
		bool untimed = false;
		for (const RouteLineWay &way : ways) {
			for (size_t last = 1; last < way.calls.size(); last++) {
				size_t made = HopsMadeUpTo(stops, at, way.calls, last);
				if (made == 0) continue;
				(way.timed ? timed : untimed) = true;
				if (!way.calls[last].unloads || (goes_on && way.GoesOnTo(stops[at + 1], last))) continue;
				size_t stop = at;
				size_t call = last;
				std::optional<StateTicks> run = way.LastRunBy(until - way.calls[last].offset);
				while (run.has_value() && made > 0) {
					for (size_t hop = 1; hop <= made; hop++) {
						const StateTicks boards = *run + way.calls[call - hop].offset;
						if (boards < from) break;
						if (way.calls[call - hop].loads) times[stop - hop].by_line = std::max(times[stop - hop].by_line, std::make_optional(static_cast<ScaledTickCounter>((boards - delta).base())));
					}
					if (made < call || !way.goes_round) break;
					stop -= made;
					call = way.calls.size() - 1;
					made = HopsMadeUpTo(stops, stop, way.calls, call);
					run = way.RunBefore(*run);
				}
			}
		}
		const uint64_t ride = 2 * hops[at - 1].ticks;
		const auto boarding = [&](std::optional<ScaledTickCounter> by, uint64_t lead) { return by.has_value() && *by >= earliest + lead ? std::make_optional(*by - lead) : std::nullopt; };
		const std::optional<ScaledTickCounter> latest = std::max(boarding(times[at].by_line, ride + ROSTER_RIDE_SLACK_TICKS), boarding(times[at].by_estimate, ride));
		if (!latest.has_value()) continue;
		const ScaledTickCounter estimate = LastServedBy(stops[at - 1], *latest);
		if (estimate < earliest || times[at - 1].by_line.value_or(0) >= estimate + ROSTER_RIDE_SLACK_TICKS) continue;
		if (timed && !untimed && !IsLinkDriven(stops[at - 1], stops[at], cargo, nullptr, true)) continue;
		times[at - 1].by_estimate = estimate;
	}
	return std::max(times.front().by_line, times.front().by_estimate);
}

std::vector<PeepDutyTime> PeepSiteShifts(TileIndex place)
{
	std::vector<PeepDutyTime> shifts;
	const PeepRoster *roster = PeepRosterAt(SiteKey(place));
	if (roster == nullptr) return shifts;
	const int64_t tomorrow = std::max(RosterDay(*roster, _scaled_tick_counter) + 1, roster->live_from);
	const DayRota rota = RotaOn(*roster, tomorrow);
	for (size_t duty = 0; duty < rota.duties.size(); duty++) {
		const ScaledTickCounter start = static_cast<ScaledTickCounter>(DutyStart(rota, tomorrow, duty));
		if (std::ranges::find(shifts, start, &PeepDutyTime::start) != shifts.end()) continue;
		shifts.push_back({start, static_cast<ScaledTickCounter>(DutyEnd(rota, tomorrow, duty)), place});
	}
	return shifts;
}

/** Whether a run with passengers aboard gets to @p station from @p from to @p until, or with @p leaves goes on from it. */
static bool LineRunCallsAt(StationID station, StateTicks from, StateTicks until, bool leaves)
{
	for (const Line *line : Line::Iterate()) {
		if (std::ranges::find(line->stops, station) == line->stops.end() || !LinePassengers(*line).Test(PeepCargo()) || !LineHasRunningMember(*line)) continue;
		for (uint8_t terminus = 0; terminus < line->Termini(); terminus++) {
			const std::vector<LineCall> calls = LineRunCalls(*line, terminus, PeepCargo());
			for (size_t i = 0; i < calls.size(); i++) {
				const bool serves = calls[i].station == station && (leaves ? i + 1 < calls.size() && calls[i].loads : i > 0 && calls[i].unloads);
				if (serves && !LineCoveredDepartures(*line, terminus, from - calls[i].offset, until - calls[i].offset).empty()) return true;
			}
		}
	}
	return false;
}

bool PeepAnyShiftServed(TileIndex place)
{
	const StateTicksDelta delta = PeepClockStateTicksDelta();
	std::vector<const Station *> stations;
	CollectPeepStations(place, PeepCargo(), true, stations);
	const auto served = [&](ScaledTickCounter tick, bool home) {
		const StateTicks at = StateTicks{static_cast<int64_t>(tick)} + delta;
		return std::ranges::any_of(stations, [&](const Station *st) {
			/* Round the clock, as a vehicle with no line runs. */
			const auto hours = _peep_world.station_hours.find(st->index);
			if (hours == _peep_world.station_hours.end() || hours->second.minutes == PEEP_DAY_MINUTES) return true;
			const Ticks walk = static_cast<Ticks>(DistanceManhattan(st->xy, place) * PEEP_WALK_TICKS_PER_TILE);
			const Ticks plan = static_cast<Ticks>(ROSTER_PLAN_TICKS);
			return home ? LineRunCallsAt(st->index, at + walk, at + plan, true) : LineRunCallsAt(st->index, at - plan, at - walk, false);
		});
	};
	return std::ranges::any_of(PeepSiteShifts(place), [&](const PeepDutyTime &shift) { return served(shift.start, false) && served(shift.end, true); });
}

uint64_t PeepRosterDigest(PeepRosterKey key)
{
	const PeepRoster *roster = PeepRosterAt(key);
	if (roster == nullptr) return 0;
	uint64_t digest = (static_cast<uint64_t>(roster->open) << 48) | (static_cast<uint64_t>(roster->team) << 32) | (roster->duties.size() << 16) | roster->seats.size();
	auto mix_duties = [&digest](const std::vector<PeepDuty> &duties) {
		for (const PeepDuty &duty : duties) {
			digest = MixDigest(digest, (static_cast<uint64_t>(duty.place.base()) << 32) | (static_cast<uint64_t>(duty.start) << 16) | duty.minutes);
			digest = MixDigest(digest, duty.vehicle.base());
		}
	};
	mix_duties(roster->duties);
	digest = MixDigest(digest, static_cast<uint64_t>(roster->live_from));
	digest = MixDigest(digest, roster->phase);
	for (const PeepSeat &seat : roster->seats) {
		digest = MixDigest(digest, (static_cast<uint64_t>(seat.peep) << 32) | seat.duty_place.base());
		digest = MixDigest(digest, seat.duty_start ^ (seat.duty_end << 24));
		digest = MixDigest(digest, seat.duty_vehicle.base());
		digest = MixDigest(digest, seat.came_start);
		digest = MixDigest(digest, seat.bad_shifts);
	}
	for (const PeepRota &rota : roster->kept) {
		digest = MixDigest(digest, static_cast<uint64_t>(rota.from));
		digest = MixDigest(digest, (static_cast<uint64_t>(rota.open) << 32) | rota.slots);
		digest = MixDigest(digest, rota.phase);
		mix_duties(rota.duties);
	}
	return digest;
}

void AfterLoadPeepRosters()
{
	for (auto it = _peep_world.rosters.begin(); it != _peep_world.rosters.end();) {
		const TileIndex tile = it->first.tile;
		const bool stands = it->first.staff == PeepStaff::Drivers ? IsPeepDriverBase(tile) : (IsPeepCompanyWorkplace(tile) || IsPeepShiftPlantTile(tile)) && _peep_world.buildings.contains(tile);
		it = stands ? std::next(it) : _peep_world.rosters.erase(it);
	}
	for (auto &[key, roster] : _peep_world.rosters) {
		const bool drivers = key.staff == PeepStaff::Drivers;
		for (size_t slot = 0; slot < roster.seats.size(); slot++) {
			PeepSeat &seat = roster.seats[slot];
			const Peep *peep = seat.peep < _peep_world.peeps.size() ? &_peep_world.peeps[seat.peep] : nullptr;
			const bool works_here = peep != nullptr && peep->work == key.tile && peep->state != PeepState::Free && (peep->driver != 0) == drivers;
			if (works_here && SlotOf(roster, seat.peep) == slot) continue;
			seat = PeepSeat{};
		}
		FitSeats(roster);
		roster.phase %= std::max<size_t>(roster.seats.size(), 1);
		if (drivers) continue;
		std::vector<uint32_t> workers = ListMembers(_peep_world.buildings.find(key.tile)->second.first_worker, &Peep::next_worker);
		std::ranges::sort(workers);
		for (const uint32_t index : workers) TakePeepSeat(key, index);
	}
}

uint PeepRostersOff()
{
	uint off = 0;
	for (const auto &[key, roster] : _peep_world.rosters) {
		const TileIndex tile = key.tile;
		const bool drivers = key.staff == PeepStaff::Drivers;
		const auto workplace = _peep_world.buildings.find(tile);
		if (drivers ? !IsPeepDriverBase(tile) : workplace == _peep_world.buildings.end() || !(IsPeepCompanyWorkplace(tile) || IsPeepShiftPlantTile(tile))) {
			off++;
			continue;
		}
		size_t seated = 0;
		size_t last = 0;
		for (size_t slot = 0; slot < roster.seats.size(); slot++) {
			const uint32_t index = roster.seats[slot].peep;
			if (index == PEEP_NONE) continue;
			seated++;
			last = slot + 1;
			if (index >= _peep_world.peeps.size() || _peep_world.peeps[index].work != tile || _peep_world.peeps[index].night_shift || (_peep_world.peeps[index].driver != 0) != drivers) off++;
		}
		const bool sorted = std::ranges::is_sorted(roster.duties, std::greater{}, &PeepDuty::start);
		const bool sized = roster.seats.size() == std::max(NeededSlots(roster), last);
		const bool staffed = drivers || (seated == workplace->second.workers && workplace->second.night_jobs == 0);
		if (!staffed || !sorted || !sized || roster.open >= PEEP_DAY_MINUTES || roster.phase >= std::max<size_t>(roster.seats.size(), 1)) off++;
		for (size_t i = 0; i < roster.kept.size(); i++) {
			const PeepRota &rota = roster.kept[i];
			const int64_t until = i + 1 < roster.kept.size() ? roster.kept[i + 1].from : roster.live_from;
			if (rota.from >= until || rota.open >= PEEP_DAY_MINUTES || rota.slots < rota.duties.size() || rota.phase >= std::max<uint32_t>(rota.slots, 1)) off++;
		}
	}
	for (const auto &[station, hours] : _peep_world.station_hours) {
		if (!Station::IsValidID(station) || hours.open >= PEEP_DAY_MINUTES || hours.minutes == 0 || hours.minutes > PEEP_DAY_MINUTES) off++;
	}
	return off;
}
