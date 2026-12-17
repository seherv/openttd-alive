/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_diagram.cpp Where a line's vehicles are between its stops, and the diagram that shows it. Display only. */

#include "../stdafx.h"
#include "peep_line.h"
#include "peep_line_badge.h"
#include "peep_line_diagram.h"
#include "peep_line_gui.h"
#include "../console_func.h"
#include "../core/backup_type.hpp"
#include "../gfx_func.h"
#include "../group_gui.h"
#include "../order_base.h"
#include "../palette_func.h"
#include "../station_base.h"
#include "../strings_func.h"
#include "../vehicle_base.h"
#include "../vehicle_gui.h"
#include "../viewport_func.h"
#include "../window_gui.h"
#include "../zoom_func.h"
#include "../table/strings.h"

#include <cmath>

#include "../safeguards.h"

/** Every stop @p line calls at, from the orders its vehicles share, or the stops it keeps when it has none. */
static std::vector<DiagramCall> CallsOf(const Line &line, LineDiagramRows rows)
{
	std::vector<DiagramCall> calls;
	const Vehicle *first = FirstLineMember(line);
	if (first == nullptr) {
		for (StationID station : line.stops) calls.push_back({static_cast<int>(calls.size()), station});
		return calls;
	}
	const VehicleOrderID typed = LineTypedOrders(line, first);
	for (VehicleOrderID i = 0; i < typed; i++) {
		const Order *order = first->GetOrder(i);
		if (!order->IsType(OT_GOTO_STATION)) continue;
		const int row = rows == LineDiagramRows::Orders ? i : static_cast<int>(calls.size());
		calls.push_back({row, order->GetDestination().ToStationID()});
	}
	return calls;
}

bool DiagramCallIsEnd(const Line &line, int call, int count)
{
	return call == 0 || (line.shape == LineShape::ThereAndBack && call == count - 1);
}

/**
 * The call in @p calls that each order in @p v's list is, -1 off a station: the typed calls in order, then the made ones
 * the way they run, a way back up the list or the other way round the loop. A made row left over from before an edit
 * takes the first call at its station.
 */
static std::vector<int> CallOfOrders(const Line &line, const Vehicle *v, const std::vector<DiagramCall> &calls)
{
	const int stops = static_cast<int>(calls.size());
	const VehicleOrderID count = v->GetNumOrders();
	const VehicleOrderID typed = LineTypedOrders(line, v);
	std::vector<int> call_of(count, -1);
	int typed_calls = 0;
	int made_calls = 0;
	for (VehicleOrderID i = 0; i < count; i++) {
		const Order *order = v->GetOrder(i);
		if (!order->IsType(OT_GOTO_STATION)) continue;
		int call;
		if (i < typed) {
			call = typed_calls++ % stops;
		} else if (line.RunsBothWays()) {
			call = made_calls == 0 ? 0 : stops - made_calls;
			made_calls++;
		} else {
			call = stops - 2 - made_calls++;
		}
		const StationID station = order->GetDestination().ToStationID();
		if (call < 0 || call >= stops || calls[call].station != station) {
			const auto found = std::ranges::find(calls, station, &DiagramCall::station);
			call = found == calls.end() ? -1 : static_cast<int>(found - calls.begin());
		}
		call_of[i] = call;
	}
	return call_of;
}

/**
 * Where a vehicle that left call @p from for call @p to shows: just past @p from, so a run that skips stops shows where
 * it set off. On a loop run both ways the way sets the lane, @p other_way running up.
 */
static DiagramPlace LegPlace(const Line &line, int from, int to, int stops, bool other_way)
{
	const bool loop = line.shape == LineShape::Loop;
	if (loop && from == stops - 1 && to == 0 && !other_way) return {DiagramLane::ClosingUp, 0};
	if (loop && from == 0 && to == stops - 1 && other_way) return {DiagramLane::ClosingDown, 0};
	if (to == from) return {DiagramLane::Down, 2 * to};
	const int last_slot = 2 * (stops - 1);
	const bool down = line.RunsBothWays() ? !other_way : to > from;
	if (down) return {DiagramLane::Down, std::clamp(2 * from + 1, 0, last_slot)};
	/* Nothing runs up beside the stops of a one-way loop, so a jump back up rides the return rule. */
	if (loop && !line.RunsBothWays()) return {DiagramLane::ClosingUp, 0};
	return {DiagramLane::Up, std::clamp(2 * from - 1, 0, last_slot)};
}

/** Whether @p lane is the return rule, which holds one place a way and none at a stop. */
static bool LaneCloses(DiagramLane lane)
{
	return lane == DiagramLane::ClosingUp || lane == DiagramLane::ClosingDown;
}

/** Where @p lv shows, read from its current order. None while it waits in or drives to a depot. */
static std::optional<DiagramPlace> PlaceOf(const Line &line, const LineVehicle &lv, const std::vector<int> &call_of, const std::vector<DiagramCall> &calls)
{
	const Vehicle *v = Vehicle::GetIfValid(lv.vehicle);
	if (v == nullptr || lv.idle == LineIdle::InDepot || lv.idle == LineIdle::ToDepot || v->IsChainInDepot()) return std::nullopt;
	/* Sent to a depot by the player or for a service: off the line until it is back. */
	const bool off_to_depot = v->current_order.IsType(OT_GOTO_DEPOT) && !v->current_order.GetDepotOrderType().Test(OrderDepotTypeFlag::PartOfOrders);
	if (off_to_depot) return std::nullopt;
	const int stops = static_cast<int>(calls.size());
	const VehicleOrderID count = v->GetNumOrders();
	if (count == 0 || call_of.size() != count || v->cur_real_order_index >= count) return std::nullopt;
	/* A loop run both ways is two cycles in one list, each closed by its own jump, a vehicle walking only its own way's. */
	const VehicleOrderID typed_end = std::min<VehicleOrderID>(LineTypedOrders(line, v) + 1, count);
	const bool other_way = line.RunsBothWays() && LineVehicleWay(line, v) == 1;
	const int lo = !line.RunsBothWays() ? 0 : other_way ? typed_end : 0;
	const int hi = !line.RunsBothWays() ? count : other_way ? count : typed_end;
	const int size = hi - lo;
	if (size <= 0 || v->cur_real_order_index < lo || v->cur_real_order_index >= hi) return std::nullopt;
	/* The first call from @p start on, stepping by @p step round the cycle, at station @p at when given. */
	const auto order_from = [&](int start, int step, StationID at) -> std::optional<VehicleOrderID> {
		for (int k = 0; k < size; k++) {
			const int i = lo + ((start - lo + step * k) % size + size) % size;
			if (call_of[i] >= 0 && (at == StationID::Invalid() || calls[call_of[i]].station == at)) return static_cast<VehicleOrderID>(i);
		}
		return std::nullopt;
	};
	const std::optional<VehicleOrderID> to = order_from(v->cur_real_order_index, 1, StationID::Invalid());
	if (!to.has_value()) return std::nullopt;
	const VehicleOrderID before = *order_from(*to - 1, -1, StationID::Invalid());
	const bool loading_here = v->current_order.IsType(OT_LOADING) && *to == v->cur_real_order_index && v->last_station_visited == calls[call_of[*to]].station;
	if (!loading_here) {
		/* An empty run or a skip leaves from the stop last visited, not the call before. */
		const std::optional<VehicleOrderID> visited = order_from(*to - 1, -1, v->last_station_visited);
		const VehicleOrderID from = visited.has_value() && *visited != *to ? *visited : before;
		return LegPlace(line, call_of[from], call_of[*to], stops, other_way);
	}
	/* Beside its stop on the side it came by, or after a closing leg the side it leaves on. */
	DiagramLane lane = LegPlace(line, call_of[before], call_of[*to], stops, other_way).lane;
	if (LaneCloses(lane)) {
		const VehicleOrderID after = *order_from(*to + 1, 1, StationID::Invalid());
		lane = LegPlace(line, call_of[*to], call_of[after], stops, other_way).lane;
		if (LaneCloses(lane)) lane = DiagramLane::Down;
	}
	return DiagramPlace{lane, 2 * call_of[*to]};
}

/** Whether vehicles in @p lane move up the list, and their pictures face right. */
static bool LaneRunsUp(DiagramLane lane)
{
	return lane == DiagramLane::Up || lane == DiagramLane::ClosingUp;
}

/**
 * The line's vehicles grouped by place. One between two stops joins those standing at the stop it left, else those at
 * the stop it runs to, so the pictures of a lane stay a whole stop apart.
 */
static std::vector<DiagramGroup> BuildGroups(const Line &line, const std::vector<DiagramCall> &calls)
{
	const Vehicle *first = FirstLineMember(line);
	if (first == nullptr || calls.size() < 2) return {};
	const std::vector<int> call_of = CallOfOrders(line, first, calls);
	std::vector<std::pair<DiagramPlace, DiagramVehicle>> placed;
	for (const LineVehicle &lv : line.vehicles) {
		if (!IsLineMember(line, lv.vehicle)) continue;
		const std::optional<DiagramPlace> place = PlaceOf(line, lv, call_of, calls);
		if (!place.has_value()) continue;
		const Vehicle *v = Vehicle::Get(lv.vehicle);
		const bool red = v->vehstatus.Test(VehState::Stopped) || v->breakdown_ctr == 1 || v->vehicle_flags.Test(VehicleFlag::PathfinderLost);
		placed.emplace_back(*place, DiagramVehicle{lv.vehicle, red});
	}
	std::vector<DiagramPlace> standing;
	for (const auto &[place, vehicle] : placed) {
		if (place.slot % 2 == 0) standing.push_back(place);
	}
	for (auto &[place, vehicle] : placed) {
		if (place.slot % 2 == 0) continue;
		const int back = LaneRunsUp(place.lane) ? 1 : -1;
		for (int slot : {place.slot + back, place.slot - back}) {
			const DiagramPlace beside{place.lane, slot};
			if (std::ranges::find(standing, beside) == standing.end()) continue;
			place = beside;
			break;
		}
	}
	std::stable_sort(placed.begin(), placed.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
	std::vector<DiagramGroup> groups;
	for (const auto &[place, vehicle] : placed) {
		if (groups.empty() || groups.back().place != place) groups.push_back({place, {}});
		groups.back().vehicles.push_back(vehicle);
	}
	return groups;
}

bool LineDiagram::Update(const Line &line)
{
	std::vector<DiagramCall> calls = CallsOf(line, this->rows);
	std::optional<int> closing_row;
	if (line.shape == LineShape::Loop && calls.size() > 2 && calls.back().station == calls.front().station) {
		/* A list of the stops alone has no row for the repeat, so the ring closes beside its last one. */
		if (this->rows == LineDiagramRows::Orders) closing_row = calls.back().row;
		calls.pop_back();
	}
	std::vector<DiagramGroup> groups = BuildGroups(line, calls);
	if (calls == this->calls && closing_row == this->closing_row && groups == this->groups) return false;
	this->calls = std::move(calls);
	this->closing_row = closing_row;
	this->groups = std::move(groups);
	return true;
}

int LineVehiclePictureHeight()
{
	return std::max(14, ScaleGUITrad(8));
}

/** The boxes of one place: the vehicle's picture beside its rule, and the count on the picture's far side. */
struct DiagramBox {
	Rect picture;
	Rect count;
	Rect Whole() const { return {std::min(this->picture.left, this->count.left), this->picture.top, std::max(this->picture.right, this->count.right), this->picture.bottom}; }
};

/**
 * Where each part of a diagram goes, the same on every shape of line so that no change of route moves a mark or a name.
 * Columns are from the diagram's left, left to right before RTL text mirrors them.
 */
struct DiagramLayout {
	int height;       ///< Height of a vehicle's picture.
	int picture;      ///< Width of a vehicle's picture.
	int count;        ///< Width of the count beside it, two digits in small type.
	int rule;         ///< Width of a rule.
	int end_mark;     ///< Diameter of the mark of a stop where departures leave, of the rule's parity so the rule runs through its middle.
	int stop_mark;    ///< Diameter of any other stop's mark, of the same parity.
	int outline;      ///< Dark edge round rules and marks, so a pale line colour reads on the ground.
	bool plates;      ///< Whether the marks are numbered plates, as on a train or tram line.
	int mark_before;  ///< How far the widest mark sticks out before its rule.
	int mark_after;   ///< How far it sticks out after the rule.
	int gap;
	int return_x; ///< Left of a loop's return rule.
	int axis_x;   ///< Left of the stops' rule.
	int width;

	/** The layout of @p line's diagram, with @p stops marks. */
	DiagramLayout(const Line &line, size_t stops)
	{
		this->height = std::max(7, ScaleGUITrad(4));
		this->picture = 32 * this->height / 14;
		this->count = GetStringBoundingBox("88", FontSize::Small).width;
		this->rule = ScaleGUITrad(3);
		this->outline = WidgetDimensions::scaled.bevel.left;
		this->end_mark = this->MarkSize(ScaleGUITrad(9));
		this->stop_mark = this->MarkSize(ScaleGUITrad(7));
		this->mark_before = this->mark_after = (this->end_mark - this->rule) / 2;
		this->plates = line.IsRail();
		if (this->plates) this->FitPlates(line, stops);
		this->gap = WidgetDimensions::scaled.hsep_normal;
		this->return_x = this->gap + this->count + this->gap + (this->picture - this->rule) / 2;
		this->axis_x = 3 * this->gap + 2 * this->Lane() + this->mark_before;
		this->width = this->axis_x + this->rule + this->mark_after + this->gap + this->Lane() + this->gap;
	}

	/** Size the plates for the widest number of @p stops, their letters on the rule. */
	void FitPlates(const Line &line, size_t stops)
	{
		LineBadge badge = LineBadgeOf(line);
		const int letters = static_cast<int>(LineBadgeSize(badge).width);
		badge.stop = static_cast<uint>(GetParamMaxValue(stops, 2));
		const int left = (letters - this->rule) / 2;
		const int right = static_cast<int>(LineBadgeSize(badge).width) - this->rule - left;
		const bool rtl = _current_text_dir == TD_RTL;
		this->mark_before = rtl ? right : left;
		this->mark_after = rtl ? left : right;
	}

	int MarkSize(int wanted) const { return wanted + (wanted - this->rule) % 2; }
	int Lane() const { return this->picture + this->gap + this->count; }

	/** The columns @p left to @p right, mirrored for RTL text. */
	std::pair<int, int> Span(int left, int right) const
	{
		if (_current_text_dir != TD_RTL) return {left, right};
		return {this->width - 1 - right, this->width - 1 - left};
	}
};

int LineDiagram::Width(const Line &line) const
{
	return DiagramLayout(line, this->calls.size()).width;
}

/** A diagram's layout on the rows of a list. */
struct DiagramView {
	DiagramLayout layout;
	LineListView list;
	const std::vector<DiagramCall> &calls;
	std::optional<int> closing_row;
	bool both_ways;

	/** The ground the diagram draws on, in window coordinates. Everything below is from its top left corner. */
	Rect Ground() const { return this->list.area.WithWidth(this->layout.width, _current_text_dir == TD_RTL); }

	int RowY(int row) const { return (row - this->list.first_row) * this->list.row_height + this->list.row_height / 2; }

	/** Middle of slot @p slot of a lane beside the stops, at its stop's row or half way between two. */
	int SlotY(int slot) const
	{
		const int stop_y = this->RowY(this->calls[slot / 2].row);
		if (slot % 2 == 0) return stop_y;
		return (stop_y + this->RowY(this->calls[slot / 2 + 1].row)) / 2;
	}

	/** Middle of the rule's lower end, the last stop or the row where a ring closes. */
	int LastY() const { return this->RowY(this->closing_row.value_or(this->calls.back().row)); }

	/** Middle of a place on the return rule, its ways half a row to each side of the rule's middle when both run. */
	int ClosingY(DiagramLane lane) const
	{
		const int middle = (this->SlotY(0) + this->LastY()) / 2;
		if (!this->both_ways) return middle;
		const int aside = this->list.row_height / 2;
		return lane == DiagramLane::ClosingUp ? middle + aside : middle - aside;
	}

	/** A round mark @p diameter across, or the plate of a line that has them, on the middle of call @p call. */
	Rect Mark(int diameter, int call) const
	{
		if (this->layout.plates) {
			const auto [l, r] = this->layout.Span(this->layout.axis_x - this->layout.mark_before, this->layout.axis_x + this->layout.rule - 1 + this->layout.mark_after);
			const int roomy = GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.bevel.Vertical();
			const int height = std::min(roomy, this->list.row_height - ScaleGUITrad(2));
			const int top = this->SlotY(2 * call) - height / 2;
			return {l, top, r, top + height - 1};
		}
		const int left = this->layout.axis_x + (this->layout.rule - diameter) / 2;
		const auto [l, r] = this->layout.Span(left, left + diameter - 1);
		const int top = this->SlotY(2 * call) - diameter / 2;
		return {l, top, r, top + diameter - 1};
	}

	/** The room of call @p call's mark between the lanes, a whole row tall. */
	Rect MarkRoom(int call) const
	{
		const int left = this->layout.axis_x - this->layout.mark_before - this->layout.gap;
		const int right = this->layout.axis_x + this->layout.rule - 1 + this->layout.mark_after + this->layout.gap;
		const auto [l, r] = this->layout.Span(left, right);
		const int top = this->SlotY(2 * call) - this->list.row_height / 2;
		return {l, top, r, top + this->list.row_height - 1};
	}

	DiagramBox Box(DiagramPlace place) const
	{
		const DiagramLayout &at = this->layout;
		const bool closes = LaneCloses(place.lane);
		const int top = (closes ? this->ClosingY(place.lane) : this->SlotY(place.slot)) - at.height / 2;
		const auto column = [&](int left, int wide) {
			const auto [l, r] = at.Span(left, left + wide - 1);
			return Rect{l, top, r, top + at.height - 1};
		};
		if (place.lane == DiagramLane::Up) {
			const int left = at.axis_x + at.rule + at.mark_after + at.gap;
			return {column(left, at.picture), column(left + at.picture + at.gap, at.count)};
		}
		const int left = closes ? at.gap : 2 * at.gap + at.Lane();
		return {column(left + at.count + at.gap, at.picture), column(left, at.count)};
	}

	/** The part of @p group's box that holds something. */
	Rect Shown(const DiagramGroup &group) const
	{
		const DiagramBox box = this->Box(group.place);
		return group.Counted() || group.AnyRed() ? box.Whole() : box.picture;
	}

	/** The stops' rule and, on a loop, its way back up to the first stop. */
	std::vector<Rect> Rules(bool loop) const
	{
		const DiagramLayout &at = this->layout;
		if (this->calls.size() < 2) return {};
		const int top = this->SlotY(0) - at.rule / 2;
		const int bottom = this->LastY() - at.rule / 2 + at.rule - 1;
		const auto column = [&](int left) {
			const auto [l, r] = at.Span(left, left + at.rule - 1);
			return Rect{l, top, r, bottom};
		};
		if (!loop) return {column(at.axis_x)};
		const auto [l, r] = at.Span(at.return_x, at.axis_x + at.rule - 1);
		return {
			column(at.axis_x),
			column(at.return_x),
			Rect{l, top, r, top + at.rule - 1},
			Rect{l, bottom - at.rule + 1, r, bottom},
		};
	}
};

/** Break @p rules where @p box stands on one, so a vehicle shows on the ground and not on the line's colour. */
static void BreakRules(std::vector<Rect> &rules, const Rect &box, const DiagramLayout &layout)
{
	const Rect hole = box.Expand(layout.gap);
	const Rect hole_upright = box.Expand(layout.outline + 1);
	/* What is left of a level rule between a vehicle and a stop's mark is a crumb. An upright one ends in a corner. */
	const int shortest_level = layout.mark_before + layout.rule;
	std::vector<Rect> kept;
	for (const Rect &rule : rules) {
		if (box.left > rule.right || box.right < rule.left || box.top > rule.bottom || box.bottom < rule.top) {
			kept.push_back(rule);
			continue;
		}
		const bool upright = rule.Height() > rule.Width();
		const Rect before = upright ? rule.WithY(rule.top, hole_upright.top - 1) : rule.WithX(rule.left, hole.left - 1);
		const Rect after = upright ? rule.WithY(hole_upright.bottom + 1, rule.bottom) : rule.WithX(hole.right + 1, rule.right);
		for (const Rect &piece : {before, after}) {
			if (upright ? piece.Height() > 0 : piece.Width() > shortest_level) kept.push_back(piece);
		}
	}
	rules = std::move(kept);
}

/** A disc @p diameter pixels across from @p left, @p top, filled row by row so it stays symmetric at every size. */
static void FillDisc(int left, int top, int diameter, PixelColour colour)
{
	const double radius = diameter / 2.0;
	for (int y = 0; y < diameter; y++) {
		const double from_middle = y + 0.5 - radius;
		const double half = std::sqrt(std::max(0.0, radius * radius - from_middle * from_middle));
		const int x_from = static_cast<int>(std::lround(radius - half));
		const int x_to = static_cast<int>(std::lround(radius + half)) - 1;
		if (x_to >= x_from) GfxFillRect(left + x_from, top + y, left + x_to, top + y, colour);
	}
}

/** An arrow filling @p cell, pointing @p up or down, for a vehicle whose set draws no picture. */
static void DrawVehicleArrow(const Rect &cell, bool up, PixelColour colour)
{
	const Rect r = cell.Shrink(WidgetDimensions::scaled.bevel.left);
	/* Rows filled round one middle pixel, so an up arrow is the down one mirrored, which a polygon fill is not. The
	 * height stays near an equilateral triangle's, since a tall narrow cell otherwise draws a stem. */
	const int half = (r.Width() - 1) / 2;
	const int mid = r.left + half;
	const int rows = std::clamp((r.Width() * 7 + 4) / 8, 1, std::max(1, r.Height()));
	const int top = r.top + (r.Height() - rows) / 2;
	for (int k = 0; k < rows; k++) {
		const int reach = rows == 1 ? half : (half * (rows - 1 - k) + (rows - 1) / 2) / (rows - 1);
		const int y = up ? top + rows - 1 - k : top + k;
		GfxFillRect(mid - reach, y, mid + reach, y, colour);
	}
}

void LineDiagram::Draw(const Line &line, const LineListView &list) const
{
	if (this->calls.empty()) return;
	const DiagramView view{DiagramLayout(line, this->calls.size()), list, this->calls, this->closing_row, line.RunsBothWays()};
	DrawPixelInfo tmp;
	if (!FillDrawPixelInfo(&tmp, view.Ground())) return;
	AutoRestoreBackup dpi_backup(_cur_dpi, &tmp);
	const DiagramLayout &layout = view.layout;
	const PixelColour colour = LinePixelColour(LineColour(line));
	const PixelColour edge = PC_BLACK;

	std::vector<Rect> rules = view.Rules(line.shape == LineShape::Loop);
	for (const DiagramGroup &group : this->groups) BreakRules(rules, view.Shown(group), layout);
	for (const Rect &rule : rules) GfxFillRect(rule.Expand(layout.outline), edge);
	for (const Rect &rule : rules) GfxFillRect(rule, colour);

	const VehicleType vt = LineVehicleType(line);
	const int count = static_cast<int>(this->calls.size());
	for (int call = 0; call < count; call++) {
		const bool usable = LineStopServesType(this->calls[call].station, vt);
		const bool end = DiagramCallIsEnd(line, call, count);
		const Rect mark = view.Mark(end ? layout.end_mark : layout.stop_mark, call);
		if (line.IsRail()) {
			LineBadge badge = LineBadgeOf(line, this->calls[call].station);
			if (!usable) badge.colour = Colours::Red;
			DrawLineBadge(mark, badge);
			continue;
		}
		const auto disc = [&](int inset, PixelColour fill) { FillDisc(mark.left + inset, mark.top + inset, mark.Width() - 2 * inset, fill); };
		disc(0, edge);
		disc(layout.outline, usable ? PC_WHITE : PC_RED);
		if (end) disc(std::max(layout.outline + 1, mark.Width() / 4 + 1), usable ? colour : PC_WHITE);
	}

	for (const DiagramGroup &group : this->groups) {
		const DiagramBox box = view.Box(group.place);
		const bool up = LaneRunsUp(group.place.lane);
		const bool red = group.AnyRed();
		/* Placed up to a timer tick ago, so its id can be another vehicle's by now. */
		const bool drawn = IsLineMember(line, group.Pictured()) && DrawVehiclePicture(Vehicle::Get(group.Pictured()), box.picture, up);
		if (!drawn) {
			const int left = CentreBounds(box.picture.left, box.picture.right, layout.height);
			DrawVehicleArrow(box.picture.WithX(left, left + layout.height - 1), up, red ? PC_RED : edge);
		}
		if (group.Counted()) {
			DrawString(box.count.CentreToHeight(GetCharacterHeight(FontSize::Small)), GetString(STR_JUST_INT, static_cast<uint>(group.vehicles.size())), red ? TextColour::Red : TextColour::Black, AlignmentH::Centre, false, FontSize::Small);
		} else if (red) {
			DrawString(box.count.CentreToHeight(GetCharacterHeight(FontSize::Normal)), "!", TextColour::Red, AlignmentH::Centre);
		}
	}
}

DiagramHit LineDiagram::HitAt(Point pt, const Line &line, const LineListView &list) const
{
	if (!list.area.Contains(pt)) return {};
	const DiagramView view{DiagramLayout(line, this->calls.size()), list, this->calls, this->closing_row, line.RunsBothWays()};
	const Rect ground = view.Ground();
	const Point local = {pt.x - ground.left, pt.y - ground.top};
	for (const DiagramGroup &group : this->groups) {
		if (view.Box(group.place).Whole().Contains(local)) return {&group, group.Counted() ? VehicleID::Invalid() : group.Pictured(), nullptr};
	}
	const bool row_is_stop = this->rows == LineDiagramRows::Stops;
	const int row = list.first_row + local.y / list.row_height;
	for (size_t call = 0; call < this->calls.size(); call++) {
		const bool hit = row_is_stop ? this->calls[call].row == row : view.MarkRoom(static_cast<int>(call)).Contains(local);
		if (hit) return {nullptr, VehicleID::Invalid(), &this->calls[call]};
	}
	return {};
}

bool LineDiagram::Click(Point pt, bool ctrl, const Line &line, const LineListView &list) const
{
	const DiagramHit hit = this->HitAt(pt, line, list);
	if (!hit) return false;
	if (hit.vehicle != VehicleID::Invalid()) {
		/* The vehicles are placed up to a timer tick ago, so one can have gone since. */
		if (!IsLineMember(line, hit.vehicle)) return true;
		const Vehicle *v = Vehicle::Get(hit.vehicle);
		if (ctrl) {
			ScrollMainWindowTo(v->x_pos, v->y_pos, v->z_pos);
		} else {
			ShowVehicleViewWindow(v);
		}
		return true;
	}
	if (hit.group != nullptr) {
		ShowLineGroupVehicles(line.GetOwner(), LineVehicleType(line), line.group);
		return true;
	}
	const Station *st = Station::GetIfValid(hit.call->station);
	if (st == nullptr) return true;
	if (ctrl) {
		ScrollMainWindowToTile(st->xy);
	} else {
		ShowStationViewWindow(st->index);
	}
	return true;
}

std::optional<EncodedString> LineDiagram::Tooltip(Point pt, const Line &line, const LineListView &list) const
{
	const DiagramHit hit = this->HitAt(pt, line, list);
	if (hit.vehicle != VehicleID::Invalid()) {
		if (!IsLineMember(line, hit.vehicle)) return std::nullopt;
		const Vehicle *v = Vehicle::Get(hit.vehicle);
		const std::string state = LineVehicleListState(v);
		if (!line.RunsBothWays()) return GetEncodedString(STR_LINE_DIAGRAM_VEHICLE_TOOLTIP, hit.vehicle, state);
		return GetEncodedString(STR_LINE_DIAGRAM_VEHICLE_WAY_TOOLTIP, hit.vehicle, LineWayText(line, LineVehicleWay(line, v)), state);
	}
	if (hit.group != nullptr) {
		std::string names;
		uint count = 0;
		for (const DiagramVehicle &shown : hit.group->vehicles) {
			if (!IsLineMember(line, shown.vehicle)) continue;
			if (!names.empty()) names += ", ";
			names += GetString(STR_VEHICLE_NAME, shown.vehicle);
			count++;
		}
		if (count == 0) return std::nullopt;
		return GetEncodedString(STR_LINE_DIAGRAM_GROUP_TOOLTIP, count, names);
	}
	if (hit.call == nullptr) return std::nullopt;
	const bool usable = LineStopServesType(hit.call->station, LineVehicleType(line));
	return GetEncodedString(usable ? STR_LINE_DIAGRAM_STOP_TOOLTIP : STR_LINE_DIAGRAM_STOP_UNUSABLE_TOOLTIP, hit.call->station);
}

void LineDiagram::Print(const Line &line, const LineListView &list, const LineStopNames &names, Point window) const
{
	const DiagramView view{DiagramLayout(line, this->calls.size()), list, this->calls, this->closing_row, line.RunsBothWays()};
	const Rect ground = view.Ground();
	const int count = static_cast<int>(this->calls.size());
	IConsolePrint(CC_INFO, "linediagram,stops {},closing row {},scroll {},row height {},width {}", count, this->closing_row.value_or(-1), list.first_row, list.row_height, view.layout.width);
	const VehicleType vt = LineVehicleType(line);
	/* The middle of @p r on screen, or -1, -1 when the list does not show it whole. */
	const auto screen = [&](const Rect &r) {
		if (r.top < 0 || r.bottom >= ground.Height()) return Point{-1, -1};
		return Point{window.x + ground.left + (r.left + r.right) / 2, window.y + ground.top + (r.top + r.bottom) / 2};
	};
	for (int call = 0; call < count; call++) {
		const StationID station = this->calls[call].station;
		const Point at = screen(view.Mark(view.layout.end_mark, call));
		IConsolePrint(CC_INFO, "linestop,{},row {},{},{},{},{},{},{}", call, this->calls[call].row, at.x, at.y, station, DiagramCallIsEnd(line, call, count) ? "ring" : "dot",
				LineStopServesType(station, vt) ? "usable" : "unusable", names.Of(station));
	}
	static constexpr std::string_view LANES[] = {"down", "up", "closingup", "closingdown"};
	for (const DiagramGroup &group : this->groups) {
		const std::string_view lane = LANES[to_underlying(group.place.lane)];
		const Point at = screen(view.Box(group.place).picture);
		IConsolePrint(CC_INFO, "linearrow,{},{},slot {},{},{},{}", group.Pictured(), lane, group.place.slot, at.x, at.y, group.AnyRed() ? "red" : "plain");
		if (group.Counted()) IConsolePrint(CC_INFO, "linegroup,{},slot {},{} vehicles", lane, group.place.slot, group.vehicles.size());
	}
}
