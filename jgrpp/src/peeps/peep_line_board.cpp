/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_line_board.cpp The stop board: a station's departures window lists each line calling there at its line
 * timetable times (DESIGN.md Lines and timetables, the stop board). Display only, read on the client that draws it.
 */

#include "../stdafx.h"
#include "peep_line_board.h"
#include "peep_line.h"
#include "peep.h"
#include "../departures_func.h"
#include "../console_func.h"
#include "../window_type.h"
#include "../departures_gui.h"
#include "../departures_type.h"
#include "../strings_func.h"
#include "../station_base.h"
#include "../vehicle_base.h"

#include <algorithm>

#include "table/strings.h"

#include "../safeguards.h"

/** The vehicle on @p departure: the one holding or running it, else any on the line, and whether it holds it. */
static std::pair<const Vehicle *, const LineVehicle *> LineDepartureVehicle(const Line &line, const LineDeparture &departure)
{
	for (const LineVehicle &lv : line.vehicles) {
		if (!IsLineMember(line, lv.vehicle)) continue;
		if (lv.held == departure || lv.departed == departure) return {Vehicle::Get(lv.vehicle), &lv};
	}
	return {FirstLineMember(line), nullptr};
}

/** The departures of @p line from @p from on that stayed in with nothing to carry, so they never run. */
static std::vector<LineDeparture> StayedInFrom(const Line &line, StateTicks from)
{
	std::vector<LineDeparture> stayed;
	for (const LineTaken &taken : line.taken) {
		if (taken.stayed_in && taken.departure.tick >= from) stayed.push_back(taken.departure);
	}
	return stayed;
}

/**
 * Add @p line's runs calling at @p station between @p from and @p to, as departures, arrivals or both.
 * @param departures The board's list.
 * @param line The line.
 * @param station The board's station.
 * @param from The board's first time. A live board also keeps a terminus departure its vehicle has not left on yet.
 * @param to The board's last time.
 * @param types Departures, arrivals or both.
 * @param live Whether the board shows what comes next rather than the day's schedule.
 */
static void AddLineDepartures(DepartureList &departures, const Line &line, StationID station, StateTicks from, StateTicks to, DepartureTypes types, bool live)
{
	for (uint8_t t = 0; t < line.Termini(); t++) {
		const std::vector<LineCall> calls = LineRunCalls(line, t);
		if (calls.size() < 2) continue;
		const Ticks ride = calls.back().offset;
		const std::vector<LineDeparture> stayed_in = StayedInFrom(line, from - ride);
		const std::vector<LineDeparture> covered = LineCoveredDepartures(line, t, from - ride, to);
		for (const LineDeparture &run : LineDepartures(line, t, from - ride, to)) {
			if (std::ranges::find(stayed_in, run) != stayed_in.end()) continue;
			const auto [vehicle, holder] = LineDepartureVehicle(line, run);
			if (vehicle == nullptr) continue;
			if (holder == nullptr && !std::ranges::binary_search(covered, run.tick, {}, &LineDeparture::tick)) continue;
			for (size_t i = 0; i < calls.size(); i++) {
				if (calls[i].station != station) continue;
				const StateTicks at = run.tick + calls[i].offset;
				const bool waiting = live && i == 0 && holder != nullptr && holder->held == run;
				if ((at < from && !waiting) || at > to) continue;
				const bool departs = i + 1 < calls.size() && types.Test(D_DEPARTURE);
				const bool arrives = i > 0 && types.Test(D_ARRIVAL);
				const bool loading_here = holder != nullptr && holder->held == run && vehicle->current_order.IsType(OT_LOADING) && vehicle->last_station_visited == station;
				if (departs) {
					auto d = std::make_unique<Departure>();
					d->scheduled_tick = at;
					d->type = D_DEPARTURE;
					d->status = loading_here ? D_ARRIVED : D_TRAVELLING;
					d->vehicle = vehicle;
					d->scheduled_waiting_time = 0;
					for (size_t j = i + 1; j < calls.size(); j++) d->calling_at.emplace_back(CallAtTargetID::FromStation(calls[j].station), run.tick + calls[j].offset);
					d->terminus = d->calling_at.back();
					departures.push_back(std::move(d));
				}
				if (arrives) {
					auto d = std::make_unique<Departure>();
					d->scheduled_tick = at;
					d->type = D_ARRIVAL;
					d->status = D_TRAVELLING;
					d->vehicle = vehicle;
					d->scheduled_waiting_time = 0;
					for (size_t j = 0; j < i; j++) d->calling_at.emplace_back(CallAtTargetID::FromStation(calls[j].station), run.tick + calls[j].offset);
					d->terminus = d->calling_at.front();
					departures.push_back(std::move(d));
				}
			}
		}
	}
}

void ApplyLineDepartures(DepartureList &departures, DeparturesSourceMode mode, StationID station, std::span<const Vehicle *> vehicles, DepartureTypes types)
{
	std::vector<const Line *> lines;
	for (const Vehicle *v : vehicles) {
		const Line *line = LineOfVehicle(v);
		if (line == nullptr || std::ranges::find(lines, line) != std::ranges::end(lines) || !IsLineMember(*line, v->index)) continue;
		if (line->stops.size() < 2 || std::ranges::find(line->stops, station) == std::ranges::end(line->stops)) continue;
		lines.push_back(line);
	}
	if (lines.empty()) return;
	/* JGR projects a line's dispatch slots per vehicle, so its rows for line vehicles give way to the line's own. */
	std::erase_if(departures, [&](const std::unique_ptr<Departure> &d) { return std::ranges::find(lines, LineOfVehicle(d->vehicle)) != std::ranges::end(lines); });
	const StateTicks now = _state_ticks;
	const bool live = mode == DSM_LIVE;
	const StateTicks from = live ? now : LineMidnight(now);
	const StateTicks to = live ? now + GetDeparturesMaxTicksAhead() : from + PEEP_TICKS_PER_DAY;
	for (const Line *line : lines) AddLineDepartures(departures, *line, station, from, to, types, live);
	std::ranges::stable_sort(departures, {}, [](const std::unique_ptr<Departure> &d) { return d->scheduled_tick; });
}

void PrintLineBoard(StationID station, bool live)
{
	ShowDeparturesWindow(station);
	std::vector<const Vehicle *> vehicles;
	for (const Line *line : Line::Iterate()) {
		for (const LineVehicle &lv : line->vehicles) {
			if (IsLineMember(*line, lv.vehicle)) vehicles.push_back(Vehicle::Get(lv.vehicle));
		}
	}
	DepartureList departures;
	DepartureTypes types{D_DEPARTURE, D_ARRIVAL};
	ApplyLineDepartures(departures, live ? DSM_LIVE : DSM_SCHEDULE_24H, station, vehicles, types);
	for (const std::unique_ptr<Departure> &d : departures) {
		const Line *line = LineOfVehicle(d->vehicle);
		const std::string end = d->terminus.target.IsStationID() ? GetString(STR_STATION_NAME, d->terminus.target.GetStationID()) : std::string{};
		const uint16_t minute = LineMinuteOf(d->scheduled_tick);
		IConsolePrint(CC_INFO, "board,{:02}:{:02},{},line {},vehicle {},{},{},calls {}", minute / 60, minute % 60, d->type == D_DEPARTURE ? "dep" : "arr",
				line->index, d->vehicle->index, d->status == D_ARRIVED ? "here" : "coming", end, d->calling_at.size());
	}
	IConsolePrint(CC_INFO, "board,{} rows", departures.size());
}
