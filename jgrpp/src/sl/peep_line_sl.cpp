/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_sl.cpp Saving and loading lines, their timetables and which vehicle holds which departure (LINE chunk). */

#include "../stdafx.h"
#include "../peeps/peep_line.h"
#include "../peeps/peep_line_name.h"
#include "../group.h"
#include "../string_func.h"
#include "saveload.h"

#include <algorithm>
#include <functional>

#include "../safeguards.h"

/** The save version whose lines have a plan for each kind of day. */
static constexpr uint16_t PLANS_VERSION = 11;

namespace {

/** The one timetable a line had before its plans. */
struct OldTimetable {
	uint16_t open = 0;
	uint16_t close = 0;
	LineTimetableMode mode = LineTimetableMode::Fleet;
	uint16_t headway = 0;
	bool mirror = false;
	std::array<std::vector<uint16_t>, 2> typed;

	/** Set @p plan to what this one ran, every day alike. */
	void Fill(LinePlan &plan) const
	{
		plan.open = this->open;
		plan.close = this->close;
		plan.typed = this->mode == LineTimetableMode::Times;
		plan.mirror = this->mirror;
		plan.lists = this->typed;
		if (this->mode != LineTimetableMode::Headway) return;
		plan.every.fill(this->headway);
		plan.every_by_hand = (1U << LINE_PERIODS) - 1;
	}
};

/** Little-endian writer into a buffer, so the chunk length is known before it is written. */
struct LineWriter {
	std::vector<uint8_t> bytes;

	void Put(uint64_t value, size_t width)
	{
		for (size_t i = 0; i < width; i++) this->bytes.push_back(static_cast<uint8_t>(value >> (8 * i)));
	}
	void U8(uint8_t value) { this->Put(value, 1); }
	void U16(uint16_t value) { this->Put(value, 2); }
	void U32(uint32_t value) { this->Put(value, 4); }
	void I64(int64_t value) { this->Put(static_cast<uint64_t>(value), 8); }
	void Tick(StateTicks tick) { this->I64(tick.base()); }
	void Text(std::string_view text)
	{
		this->U16(static_cast<uint16_t>(text.size()));
		this->bytes.insert(this->bytes.end(), text.begin(), text.end());
	}
	void Departure(const LineDeparture &departure)
	{
		this->Tick(departure.tick);
		this->U8(departure.terminus);
	}
	void Plan(const LinePlan &plan)
	{
		this->U16(plan.open);
		this->U16(plan.close);
		this->U8(plan.typed ? 1 : 0);
		this->U8(plan.mirror ? 1 : 0);
		for (const LinePeriod period : plan.hours) this->U8(to_underlying(period));
		this->U32(plan.hours_by_hand);
		for (const uint16_t every : plan.every) this->U16(every);
		this->U8(plan.every_by_hand);
		for (const uint16_t every : plan.fitted) this->U16(every);
		this->Lists(plan.lists);
		this->Runs(plan.runs);
		this->U16(plan.vehicles);
		this->U16(plan.every_vehicle);
		for (const uint16_t vehicles : plan.takes) this->U16(vehicles);
		this->U8(plan.edited ? 1 : 0);
	}
	void Day(const LineServiceDay &day)
	{
		this->I64(day.number);
		this->U8(to_underlying(day.kind));
		this->U16(day.open);
		this->U16(day.minutes);
		this->Runs(day.runs);
		this->Count(day.count);
		this->U8(day.closed ? 1 : 0);
	}
	void Hours(const std::array<std::array<uint32_t, 24>, 2> &ways)
	{
		for (const std::array<uint32_t, 24> &way : ways) {
			for (const uint32_t riders : way) this->U32(riders);
		}
	}
	void Count(const LineRiderCount &count)
	{
		this->Hours(count.riders);
		this->U32(count.seen);
		for (const uint32_t aboard : count.aboard) this->U32(aboard);
		for (const uint32_t boarded : count.boarded) this->U32(boarded);
	}
	void Record(const LineRiderRecord &record)
	{
		this->Hours(record.tenths);
		this->U32(record.seen);
		for (const uint16_t aboard : record.aboard) this->U16(aboard);
	}
	void Kept(const std::vector<LineKeptRun> &runs)
	{
		this->U16(static_cast<uint16_t>(runs.size()));
		for (const LineKeptRun &run : runs) {
			this->U8(run.terminus);
			this->U16(run.minute);
			this->U32(run.riders);
			this->U32(run.left_behind);
		}
	}
	void Runs(const LineRuns &runs)
	{
		this->Lists(runs.minutes);
		for (const std::vector<LineRunMark> &marks : runs.marks) {
			for (const LineRunMark mark : marks) this->U8(to_underlying(mark));
		}
	}
	void MadeFor(const LineMadeFor &made)
	{
		for (const std::array<uint16_t, 2> &pair : {made.legs, made.fleet, made.running}) {
			for (const uint16_t value : pair) this->U16(value);
		}
	}
	void Lists(const std::array<std::vector<uint16_t>, 2> &lists)
	{
		for (const std::vector<uint16_t> &minutes : lists) {
			this->U16(static_cast<uint16_t>(minutes.size()));
			for (uint16_t minute : minutes) this->U16(minute);
		}
	}
};

/** Reader over a loaded chunk that fails the load on a short or out of range field. */
struct LineReader {
	const std::vector<uint8_t> &bytes;
	size_t at = 0;

	uint64_t Get(size_t width)
	{
		if (this->bytes.size() - this->at < width) SlErrorCorrupt("LINE chunk cut short");
		uint64_t value = 0;
		for (size_t i = 0; i < width; i++) value |= static_cast<uint64_t>(this->bytes[this->at + i]) << (8 * i);
		this->at += width;
		return value;
	}
	uint8_t U8() { return static_cast<uint8_t>(this->Get(1)); }
	uint16_t U16() { return static_cast<uint16_t>(this->Get(2)); }
	uint32_t U32() { return static_cast<uint32_t>(this->Get(4)); }
	int64_t I64() { return static_cast<int64_t>(this->Get(8)); }
	StateTicks Tick() { return StateTicks{this->I64()}; }
	std::string Text()
	{
		const size_t length = this->U16();
		if (this->bytes.size() - this->at < length) SlErrorCorrupt("LINE chunk cut short");
		const std::string text(this->bytes.begin() + this->at, this->bytes.begin() + this->at + length);
		this->at += length;
		return StrMakeValid(text);
	}
	LineDeparture Departure()
	{
		LineDeparture departure;
		departure.tick = this->Tick();
		departure.terminus = this->U8();
		if (departure.terminus > 1) SlErrorCorrupt("LINE terminus out of range");
		return departure;
	}
	/** One of an enum's values, which its End bounds. */
	template <typename T>
	T Enum(const char *error)
	{
		const uint8_t value = this->U8();
		if (value >= to_underlying(T::End)) SlErrorCorrupt(error);
		return static_cast<T>(value);
	}
	uint16_t Minute()
	{
		const uint16_t minute = this->U16();
		if (minute >= LINE_DAY_MINUTES) SlErrorCorrupt("LINE time of day out of range");
		return minute;
	}
	OldTimetable Old()
	{
		OldTimetable tt;
		tt.open = this->Minute();
		tt.close = this->Minute();
		std::array<std::vector<uint16_t>, 2> departures;
		this->Lists(departures);
		tt.mode = this->Enum<LineTimetableMode>("LINE timetable mode out of range");
		tt.headway = this->U16();
		if (tt.headway < LINE_MIN_INTERVAL || tt.headway > LINE_DAY_MINUTES) SlErrorCorrupt("LINE headway out of range");
		tt.mirror = this->U8() != 0;
		this->Lists(tt.typed);
		return tt;
	}
	uint16_t Frequency()
	{
		const uint16_t every = this->U16();
		if (every != LINE_EVERY_VEHICLE && (every < LINE_MIN_INTERVAL || every > LINE_DAY_MINUTES)) SlErrorCorrupt("LINE frequency out of range");
		return every;
	}
	/** A bit for each hour of a day. */
	uint32_t HourBits()
	{
		const uint32_t hours = this->U32();
		if (hours >= 1U << 24) SlErrorCorrupt("LINE hours out of range");
		return hours;
	}
	void Plan(LinePlan &plan)
	{
		plan.open = this->Minute();
		plan.close = this->Minute();
		plan.typed = this->U8() != 0;
		plan.mirror = this->U8() != 0;
		for (LinePeriod &period : plan.hours) period = this->Enum<LinePeriod>("LINE period out of range");
		plan.hours_by_hand = this->HourBits();
		for (uint16_t &every : plan.every) every = this->Frequency();
		plan.every_by_hand = this->U8();
		if (plan.every_by_hand >= 1U << LINE_PERIODS) SlErrorCorrupt("LINE periods set by hand out of range");
		for (uint16_t &every : plan.fitted) every = this->Frequency();
		this->Lists(plan.lists);
		this->Runs(plan.runs);
		plan.vehicles = this->U16();
		plan.every_vehicle = this->U16();
		for (uint16_t &vehicles : plan.takes) vehicles = this->U16();
		plan.edited = this->U8() != 0;
	}
	void Day(LineServiceDay &day)
	{
		day.number = this->I64();
		day.kind = this->Enum<LineDays>("LINE day kind out of range");
		day.open = this->Minute();
		day.minutes = this->U16();
		if (day.minutes == 0 || day.minutes > LINE_DAY_MINUTES) SlErrorCorrupt("LINE hours out of range");
		this->Runs(day.runs);
		this->Count(day.count);
		day.closed = this->U8() != 0;
	}
	void Hours(std::array<std::array<uint32_t, 24>, 2> &ways)
	{
		for (std::array<uint32_t, 24> &way : ways) {
			for (uint32_t &riders : way) riders = this->U32();
		}
	}
	void Count(LineRiderCount &count)
	{
		this->Hours(count.riders);
		count.seen = this->HourBits();
		for (uint32_t &aboard : count.aboard) aboard = this->U32();
		for (uint32_t &boarded : count.boarded) boarded = this->U32();
	}
	void Record(LineRiderRecord &record)
	{
		this->Hours(record.tenths);
		record.seen = this->HourBits();
		for (uint16_t &aboard : record.aboard) aboard = this->U16();
	}
	void Kept(std::vector<LineKeptRun> &runs)
	{
		runs.resize(this->U16());
		for (LineKeptRun &run : runs) {
			run.terminus = this->U8();
			if (run.terminus > 1) SlErrorCorrupt("LINE terminus out of range");
			run.minute = this->Minute();
			run.riders = this->U32();
			run.left_behind = this->U32();
		}
	}
	void Runs(LineRuns &runs)
	{
		this->Lists(runs.minutes);
		for (size_t end = 0; end < runs.minutes.size(); end++) {
			if (!std::ranges::is_sorted(runs.minutes[end])) SlErrorCorrupt("LINE runs out of order");
			runs.marks[end].resize(runs.minutes[end].size());
			for (LineRunMark &mark : runs.marks[end]) mark = this->Enum<LineRunMark>("LINE run mark out of range");
		}
	}
	void MadeFor(LineMadeFor &made)
	{
		for (std::array<uint16_t, 2> *pair : {&made.legs, &made.fleet, &made.running}) {
			for (uint16_t &value : *pair) value = this->U16();
		}
	}
	void Lists(std::array<std::vector<uint16_t>, 2> &lists)
	{
		for (std::vector<uint16_t> &minutes : lists) {
			minutes.resize(this->U16());
			for (uint16_t &minute : minutes) minute = this->Minute();
		}
	}
};

} // namespace

static void Save_LINE()
{
	LineWriter out;
	out.U32(static_cast<uint32_t>(Line::GetNumItems()));
	for (const Line *line : Line::Iterate()) {
		out.U16(line->index.base());
		out.U16(line->group.base());
		out.U8(to_underlying(line->shape));
		out.U8(line->rail_type);
		out.U8(line->road_type);
		out.U8(line->orders_stale ? 1 : 0);
		out.U16(static_cast<uint16_t>(line->stops.size()));
		for (StationID station : line->stops) out.U16(station.base());
		out.U16(line->home.base());
		out.Text(line->letters);
		out.U16(line->number);
		out.Text(line->named_for);
		out.U8(line->named_loop ? 1 : 0);
		out.U8(line->own_letters ? 1 : 0);
		out.U16(line->way_back);
		out.U8(line->both_ways ? 1 : 0);
		out.U8(line->freight ? 1 : 0);
		for (const LinePlan &plan : line->plans) out.Plan(plan);
		out.MadeFor(line->made_for);
		out.Day(line->today);
		out.Day(line->yesterday);
		for (const LineDays days : line->ahead) out.U8(to_underlying(days));
		out.Count(line->early);
		for (const LineRiderRecord &record : line->records) out.Record(record);
		for (const std::vector<LineKeptRun> &runs : line->kept_runs) out.Kept(runs);
		for (Ticks leg : line->leg_ticks) out.U32(static_cast<uint32_t>(leg));
		for (const std::vector<Ticks> &reached : line->stop_ticks) {
			out.U16(static_cast<uint16_t>(reached.size()));
			for (Ticks run : reached) out.U32(static_cast<uint32_t>(run));
		}
		for (const LineDepotDrive &drive : line->depot_drives) {
			out.U32(drive.depot.base());
			out.U32(static_cast<uint32_t>(drive.ticks));
			out.U16(drive.kmh);
		}
		for (const auto &waits : line->wait_ticks) {
			for (Ticks wait : waits) out.U32(static_cast<uint32_t>(wait));
		}
		out.U16(static_cast<uint16_t>(line->vehicles.size()));
		for (const LineVehicle &lv : line->vehicles) {
			out.U32(lv.vehicle.base());
			out.Departure(lv.held);
			out.Departure(lv.departed);
			out.Tick(lv.departed_at);
			out.U8(to_underlying(lv.idle));
			out.Tick(lv.idle_since);
			out.Tick(lv.depot_leave);
			out.U8(lv.idle_from);
			out.U32(lv.riders);
			out.U32(lv.fullest);
			out.Tick(lv.arrived_at);
			out.U32(static_cast<uint32_t>(lv.track_wait));
			out.U32(lv.load);
			out.U8(lv.stayed_in ? 1 : 0);
			out.U16(lv.number);
			out.U8(lv.let_go ? 1 : 0);
			for (uint16_t boarded : lv.boarding) out.U16(boarded);
			out.U32(lv.held_up.base());
			out.Tick(lv.held_up_from);
			out.Tick(lv.held_up_last);
			out.U8(lv.gives_way ? 1 : 0);
		}
		out.U16(static_cast<uint16_t>(line->taken.size()));
		for (const LineTaken &taken : line->taken) {
			out.Departure(taken.departure);
			out.U32(taken.vehicle.base());
			out.Tick(taken.left);
			out.U32(taken.riders);
			out.U32(taken.left_behind);
			out.U8(to_underlying(taken.cause));
			out.U32(taken.load);
			out.U8(taken.stayed_in ? 1 : 0);
		}
		out.U16(static_cast<uint16_t>(line->boarded.size()));
		for (const LineBoarded &boarded : line->boarded) {
			out.U16(boarded.station.base());
			out.Tick(boarded.tick);
		}
	}
	SlSetLength(out.bytes.size());
	SlCopyBytesWrite(out.bytes.data(), out.bytes.size());
}

static void Load_LINE()
{
	std::vector<uint8_t> bytes(SlGetFieldLength());
	SlCopyBytesRead(bytes.data(), bytes.size());
	LineReader in{bytes};
	const uint32_t count = in.U32();
	for (uint32_t n = 0; n < count; n++) {
		const LineID index{in.U16()};
		if (Line::IsValidID(index) || index.base() >= LinePool::MAX_SIZE) SlErrorCorrupt("LINE index out of range");
		const GroupID group{in.U16()};
		Line *line = Line::CreateAtIndex(index, group);
		const uint8_t shape = in.U8();
		if (shape >= to_underlying(LineShape::End)) SlErrorCorrupt("LINE shape out of range");
		line->shape = static_cast<LineShape>(shape);
		line->rail_type = static_cast<RailType>(in.U8());
		line->road_type = static_cast<RoadType>(in.U8());
		if ((line->rail_type >= RAILTYPE_END && line->rail_type != INVALID_RAILTYPE) || (line->road_type >= ROADTYPE_END && line->road_type != INVALID_ROADTYPE)) SlErrorCorrupt("LINE type out of range");
		line->orders_stale = in.U8() != 0;
		line->stops.resize(in.U16());
		for (StationID &station : line->stops) station = StationID{in.U16()};
		if (SlXvIsFeaturePresent(XSLFI_PEEPS, 7)) {
			line->home = TownID{in.U16()};
			line->letters = in.Text();
			line->number = in.U16();
			line->named_for = in.Text();
			line->named_loop = in.U8() != 0;
			line->own_letters = in.U8() != 0;
			if (!ValidLineLetters(line->letters)) SlErrorCorrupt("LINE letters out of range");
		}
		line->way_back = in.U16();
		line->both_ways = in.U8() != 0;
		if (line->both_ways && line->shape != LineShape::Loop) SlErrorCorrupt("LINE both ways on a line that is no loop");
		if (SlXvIsFeaturePresent(XSLFI_PEEPS, PLANS_VERSION)) {
			line->freight = in.U8() != 0;
			for (LinePlan &plan : line->plans) in.Plan(plan);
			in.MadeFor(line->made_for);
			in.Day(line->today);
			in.Day(line->yesterday);
			for (LineDays &days : line->ahead) days = in.Enum<LineDays>("LINE day kind out of range");
			in.Count(line->early);
			for (LineRiderRecord &record : line->records) in.Record(record);
			for (std::vector<LineKeptRun> &runs : line->kept_runs) in.Kept(runs);
		} else {
			/* The first tick makes the plans' departures and begins the day. */
			const OldTimetable tt_today = in.Old();
			const OldTimetable tt_next = in.Old();
			const bool edit_waits = in.Tick() != INVALID_STATE_TICKS;
			for (LinePlan &plan : line->plans) (edit_waits ? tt_next : tt_today).Fill(plan);
		}
		for (Ticks &leg : line->leg_ticks) leg = static_cast<Ticks>(in.U32());
		if (SlXvIsFeaturePresent(XSLFI_PEEPS, 9)) {
			for (std::vector<Ticks> &reached : line->stop_ticks) {
				reached.resize(in.U16());
				for (Ticks &run : reached) run = static_cast<Ticks>(in.U32());
			}
			if (!SlXvIsFeaturePresent(XSLFI_PEEPS, PLANS_VERSION)) {
				std::array<std::vector<uint16_t>, 2> uncovered;
				in.Lists(uncovered);
			}
		}
		for (LineDepotDrive &drive : line->depot_drives) {
			drive.depot = TileIndex{in.U32()};
			drive.ticks = static_cast<Ticks>(in.U32());
			drive.kmh = in.U16();
		}
		for (auto &waits : line->wait_ticks) {
			for (Ticks &wait : waits) wait = static_cast<Ticks>(in.U32());
		}
		line->vehicles.resize(in.U16());
		for (LineVehicle &lv : line->vehicles) {
			lv.vehicle = VehicleID{in.U32()};
			lv.held = in.Departure();
			lv.departed = in.Departure();
			lv.departed_at = in.Tick();
			const uint8_t idle = in.U8();
			if (idle >= to_underlying(LineIdle::End)) SlErrorCorrupt("LINE idle state out of range");
			lv.idle = static_cast<LineIdle>(idle);
			lv.idle_since = in.Tick();
			lv.depot_leave = in.Tick();
			lv.idle_from = in.U8();
			if (lv.idle_from != LINE_NO_TERMINUS && lv.idle_from >= line->depot_drives.size()) SlErrorCorrupt("LINE idle terminus out of range");
			lv.riders = in.U32();
			if (SlXvIsFeaturePresent(XSLFI_PEEPS, PLANS_VERSION)) lv.fullest = in.U32();
			lv.arrived_at = in.Tick();
			lv.track_wait = static_cast<Ticks>(in.U32());
			lv.load = in.U32();
			lv.stayed_in = in.U8() != 0;
			lv.number = in.U16();
			if (SlXvIsFeaturePresent(XSLFI_PEEPS, 6)) lv.let_go = in.U8() != 0;
			if (SlXvIsFeaturePresent(XSLFI_PEEPS, PLANS_VERSION)) {
				for (uint16_t &boarded : lv.boarding) boarded = in.U16();
				lv.held_up = VehicleID{in.U32()};
				lv.held_up_from = in.Tick();
				lv.held_up_last = in.Tick();
				lv.gives_way = in.U8() != 0;
			}
			if (lv.held.terminus >= line->Termini() || lv.departed.terminus >= line->Termini()) SlErrorCorrupt("LINE terminus out of range");
		}
		const auto by_vehicle = [](const LineVehicle &a, const LineVehicle &b) { return a.vehicle < b.vehicle; };
		if (std::ranges::adjacent_find(line->vehicles, std::not_fn(by_vehicle)) != line->vehicles.end()) SlErrorCorrupt("LINE vehicles out of order");
		std::vector<uint16_t> numbers;
		for (const LineVehicle &lv : line->vehicles) numbers.push_back(lv.number);
		std::ranges::sort(numbers);
		if (!numbers.empty() && numbers.front() == 0) SlErrorCorrupt("LINE vehicle with no number");
		if (std::ranges::adjacent_find(numbers) != numbers.end()) SlErrorCorrupt("LINE vehicles sharing a number");
		line->taken.resize(in.U16());
		for (LineTaken &taken : line->taken) {
			taken.departure = in.Departure();
			taken.vehicle = VehicleID{in.U32()};
			taken.left = in.Tick();
			taken.riders = in.U32();
			taken.left_behind = in.U32();
			const uint8_t cause = in.U8();
			if (cause >= to_underlying(LineLateCause::End)) SlErrorCorrupt("LINE late cause out of range");
			taken.cause = static_cast<LineLateCause>(cause);
			taken.load = in.U32();
			taken.stayed_in = in.U8() != 0;
		}
		if (!std::ranges::is_sorted(line->taken, {}, &LineTaken::left)) SlErrorCorrupt("LINE taken departures out of order");
		line->boarded.resize(in.U16());
		for (LineBoarded &boarded : line->boarded) {
			boarded.station = StationID{in.U16()};
			boarded.tick = in.Tick();
		}
	}
	if (in.at != bytes.size()) SlErrorCorrupt("LINE length mismatch");
}

/** Groups load before lines, so a line whose group is gone is dropped here rather than kept as an orphan. */
static void FixPointers_LINE()
{
	for (Line *line : Line::Iterate()) {
		const Group *g = Group::GetIfValid(line->group);
		if (g == nullptr) delete line;
	}
}

static const ChunkHandler line_chunk_handlers[] = {
	{ 'LINE', Save_LINE, Load_LINE, FixPointers_LINE, nullptr, ChunkType::Riff },
};

extern const ChunkHandlerTable _line_chunk_handlers(line_chunk_handlers);
