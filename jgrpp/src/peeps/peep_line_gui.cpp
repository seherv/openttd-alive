/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_line_gui.cpp The line window and the open lines drawn on the map (DESIGN.md Lines and timetables,
 * the window). Edits go through the line commands, and the drawing only reads what the main thread prepared.
 */

#include "../stdafx.h"
#include "peep_line.h"
#include "peep_line_badge.h"
#include "peep_line_board.h"
#include "peep_line_cmd.h"
#include "peep_line_day.h"
#include "peep_line_diagram.h"
#include "peep_line_field.h"
#include "peep_line_gui.h"
#include "peep_line_list_gui.h"
#include "peep_line_messages.h"
#include "peep_line_rename_gui.h"
#include "peep_line_name.h"
#include "peep_loading.h"
#include "peep.h"
#include "../aircraft.h"
#include "../blitter/factory.hpp"
#include "../command_func.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../core/backup_type.hpp"
#include "../console_func.h"
#include "../dropdown_type.h"
#include "../dropdown_common_type.h"
#include "../error.h"
#include "../gfx_func.h"
#include "../group.h"
#include "../group_cmd.h"
#include "../group_gui.h"
#include "../gui.h"
#include "../industry.h"
#include "../order_base.h"
#include "../order_cmd.h"
#include "../palette_func.h"
#include "../roadveh.h"
#include "../station_base.h"
#include "../strings_func.h"
#include "../textbuf_gui.h"
#include "../town.h"
#include "../train.h"
#include "../vehicle_base.h"
#include "../vehicle_func.h"
#include "../vehicle_gui.h"
#include "../viewport_func.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../zoom_func.h"
#include "../timer/timer.h"
#include "../timer/timer_window.h"
#include "../widgets/peep_line_widget.h"
#include "../table/sprites.h"
#include "../table/strings.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <span>

#include "../safeguards.h"

std::string LineClockText(uint minute)
{
	return fmt::format("{:02}:{:02}", minute / 60 % 24, minute % 60);
}

VehicleType LineVehicleType(const Line &line)
{
	const Group *g = Group::GetIfValid(line.group);
	return g == nullptr ? VehicleType::Invalid : g->vehicle_type;
}

std::string LineNounText(LineNoun noun, bool plural)
{
	return GetString((plural ? STR_LINE_NOUNS_TRAIN : STR_LINE_NOUN_TRAIN) + to_underlying(noun));
}

/** Height of the pictures that stand beside a line of text, at the zoom buttons draw them. */
static int LinePictureHeight()
{
	return ScaleSpriteTrad(20);
}

int LineListRowHeight()
{
	return std::max(GetCharacterHeight(FontSize::Normal) + ScaleGUITrad(1), LineVehiclePictureHeight());
}

void DrawLineWell(const Rect &r)
{
	DrawFrameRect(r, Colours::Grey, {FrameFlag::Lowered, FrameFlag::Darkened});
	GfxFillRect(r.Shrink(WidgetDimensions::scaled.bevel), GetColourGradient(Colours::Grey, Shade::Normal));
}

void DrawLinePicture(SpriteID sprite, PaletteID palette, const Rect &box)
{
	ZoomLevel zoom = _gui_zoom;
	Point offset;
	Dimension size = GetSpriteSize(sprite, &offset, zoom);
	const auto fits = [&]() { return static_cast<int>(size.width) - offset.x <= box.Width() && static_cast<int>(size.height) - offset.y <= box.Height(); };
	const ZoomLevel smallest = IsCargoIcon(sprite) ? ZoomLevel::Out2x : ZoomLevel::Normal;
	while (zoom < smallest && !fits()) {
		++zoom;
		size = GetSpriteSize(sprite, &offset, zoom);
	}
	const int x = CentreBounds(box.left, box.right, static_cast<int>(size.width) - offset.x) - offset.x;
	const int y = CentreBounds(box.top, box.bottom, static_cast<int>(size.height) - offset.y) - offset.y;
	DrawSprite(sprite, palette, x, y, nullptr, zoom);
}

/** The sprites of one vehicle of a picture, placed in units of the closest zoom. */
struct VehiclePicturePart {
	VehicleSpriteSeq sprites;
	PaletteID palette;
	bool crashed;
	int x;
	int y;
};

/** @p front and its articulated parts side by side, or a helicopter and its rotor, as they look facing @p facing. */
static std::vector<VehiclePicturePart> VehiclePictureParts(const Vehicle *front, Direction facing)
{
	std::vector<VehiclePicturePart> parts;
	const int forward = facing == Direction::E ? -1 : 1;
	int along = 0;
	for (const Vehicle *v = front; v != nullptr && (v == front || v->IsArticulatedPart()); v = v->Next()) {
		const bool crashed = v->vehstatus.Test(VehState::Crashed);
		VehiclePicturePart part{{}, crashed ? PALETTE_CRASH : GetVehiclePalette(v), crashed, 0, 0};
		v->GetImage(facing, EngineImageType::InList, &part.sprites);
		if (v->IsGroundVehicle()) {
			Point offset;
			const int width = v->type == VehicleType::Train ? Train::From(v)->GetDisplayImageWidth(&offset) : RoadVehicle::From(v)->GetDisplayImageWidth(&offset);
			part.x = ScaleByZoom(along + forward * offset.x, _gui_zoom);
			part.y = ScaleByZoom(offset.y, _gui_zoom);
			along += forward * width;
		}
		parts.push_back(part);
	}
	if (front->type == VehicleType::Aircraft && front->subtype == AIR_HELICOPTER) {
		VehiclePicturePart rotor{{}, PAL_NONE, false, 0, -5 * ZOOM_BASE};
		GetCustomRotorSprite(Aircraft::From(front), EngineImageType::InList, &rotor.sprites);
		if (!rotor.sprites.IsValid()) rotor.sprites.Set(SPR_ROTOR_STOPPED);
		parts.push_back(rotor);
	}
	/* Sets leave a part they do not draw as a sprite of one pixel. */
	std::erase_if(parts, [](const VehiclePicturePart &part) {
		const Rect bounds = ConvertRect<Rect16, Rect>(part.sprites.GetBounds());
		return !part.sprites.IsValid() || (bounds.Width() <= ZOOM_BASE && bounds.Height() <= ZOOM_BASE);
	});
	return parts;
}

bool DrawVehiclePicture(const Vehicle *front, const Rect &box, bool face_right)
{
	const std::vector<VehiclePicturePart> parts = VehiclePictureParts(front, face_right ? Direction::E : Direction::W);
	if (parts.empty()) return false;
	Rect bounds{INT_MAX, INT_MAX, INT_MIN, INT_MIN};
	for (const VehiclePicturePart &part : parts) {
		const Rect16 own = part.sprites.GetBounds();
		bounds.left = std::min(bounds.left, part.x + own.left);
		bounds.top = std::min(bounds.top, part.y + own.top);
		bounds.right = std::max(bounds.right, part.x + own.right);
		bounds.bottom = std::max(bounds.bottom, part.y + own.bottom);
	}
	ZoomLevel zoom = _gui_zoom;
	const auto fits = [&]() { return UnScaleByZoom(bounds.Width(), zoom) <= box.Width() && UnScaleByZoom(bounds.Height(), zoom) <= box.Height() * 3 / 2; };
	/* A long ground vehicle shows its front at 1x rather than all of it at half, in a box as tall as 1x. */
	const ZoomLevel smallest = front->IsGroundVehicle() && box.Height() >= LineVehiclePictureHeight() ? ZoomLevel::Normal : ZoomLevel::Out2x;
	while (zoom < smallest && !fits()) ++zoom;

	DrawPixelInfo tmp;
	const int spill = (box.Height() + 2) / 4;
	const Rect clip = {box.left, box.top - spill, box.right, box.bottom + spill};
	if (!FillDrawPixelInfo(&tmp, clip)) return true;
	AutoRestoreBackup dpi_backup(_cur_dpi, &tmp);
	const int width = UnScaleByZoom(bounds.Width(), zoom);
	int left = CentreBounds(0, box.Width() - 1, width);
	if (width > box.Width()) left = face_right ? box.Width() - width : 0;
	const int top = CentreBounds(0, clip.Height() - 1, UnScaleByZoom(bounds.Height(), zoom));
	for (const VehiclePicturePart &part : parts) {
		const int x = left + UnScaleByZoom(part.x - bounds.left, zoom);
		const int y = top + UnScaleByZoom(part.y - bounds.top, zoom);
		for (uint i = 0; i < part.sprites.count; i++) {
			const PalSpriteID &sprite = part.sprites.seq[i];
			DrawSprite(sprite.sprite, part.crashed || sprite.pal == 0 ? part.palette : sprite.pal, x, y, nullptr, zoom);
		}
	}
	return true;
}

SpriteID VehicleTypePicture(SpriteID train, VehicleType vt)
{
	return vt < VehicleType::CompanyEnd ? train + to_underlying(vt) : train;
}

PixelColour LinePixelColour(Colours colour)
{
	return GetColourGradient(colour, Shade::Normal);
}

int LineShownRows::RowOfOrder(VehicleOrderID order, VehicleOrderID count) const
{
	if (order < this->typed) return order;
	const int made_top = this->typed + (this->divider ? 1 : 0);
	if (this->IsMade(order)) return made_top + (order - this->made_first);
	if (order >= count) return made_top + this->MadeCount();
	return -1;
}

VehicleOrderID LineShownRows::OrderOfRow(int row, VehicleOrderID count) const
{
	if (row < this->typed) return static_cast<VehicleOrderID>(row);
	if (this->divider && row == this->typed) return INVALID_VEH_ORDER_ID;
	const int made = row - this->typed - (this->divider ? 1 : 0);
	if (made < this->MadeCount()) return static_cast<VehicleOrderID>(this->made_first + made);
	return count;
}

/** The rows of @p v's order list, every way the line runs when @p whole, else only @p v's own way. */
static LineShownRows LineRowsOf(const Vehicle *v, bool whole)
{
	const VehicleOrderID count = v->GetNumOrders();
	LineShownRows rows;
	rows.typed = count;
	const Line *line = LineOfSharedOrders(v);
	if (line == nullptr) return rows;
	const VehicleOrderID typed = LineTypedOrders(*line, v);
	if (!line->RunsBothWays()) {
		if (typed >= count) return rows;
		rows.typed = typed;
		rows.divider = true;
		rows.made_first = typed;
		rows.made_end = count;
		return rows;
	}
	/* The other way sits between the jump closing the typed way and its own closing jump, both hidden. */
	rows.typed = typed;
	rows.closing_leg = false;
	if (!whole && LineVehicleWay(*line, v) == 0) return rows;
	rows.divider = true;
	rows.made_first = std::min<VehicleOrderID>(typed + 1, count);
	rows.made_end = std::max<VehicleOrderID>(rows.made_first, count - 1);
	/* The typed rows hide while a vehicle on the typed way can edit them, so a lone vehicle on the other way still shows them. */
	if (!whole && LineEditFromOtherWay(*line, v)) rows.typed = 0;
	return rows;
}

LineShownRows LineShownRowsOf(const Vehicle *v)
{
	return LineRowsOf(v, false);
}

LineShownRows LineStopsRowsOf(const Vehicle *v)
{
	return LineRowsOf(v, true);
}

int LineOrderNumber(const Vehicle *v, VehicleOrderID order)
{
	/* A hidden jump is passed in the same tick it is reached, so a raw number shows for at most a moment. */
	const int number = LineShownRowsOf(v).NumberOf(order);
	return number != 0 ? number : order + 1;
}

LineStopNames::LineStopNames(const Line &line)
{
	std::vector<StationID> stations = line.stops;
	if (const Vehicle *first = FirstLineMember(line); first != nullptr) {
		for (const Order *order : first->Orders()) {
			if (order->IsType(OT_GOTO_STATION)) stations.push_back(order->GetDestination().ToStationID());
		}
	}
	std::ranges::sort(stations);
	const auto repeats = std::ranges::unique(stations);
	stations.erase(repeats.begin(), repeats.end());
	if (stations.size() < 2) return;
	const Town *only = nullptr;
	for (StationID station : stations) {
		const Station *st = Station::GetIfValid(station);
		if (st == nullptr || (only != nullptr && st->town != only)) return;
		only = st->town;
	}
	this->town = GetString(STR_TOWN_NAME, only->index);
	std::vector<std::string> names;
	for (StationID station : stations) names.push_back(this->Of(station));
	std::ranges::sort(names);
	if (std::ranges::adjacent_find(names) != names.end()) this->town.clear();
}

std::string LineStopNames::Of(StationID station) const
{
	std::string name = GetString(STR_STATION_NAME, station);
	const size_t cut = this->town.size();
	const bool follows_town = cut > 0 && name.size() > cut + 1 && name.starts_with(this->town) && (name[cut] == ' ' || name[cut] == '-');
	return follows_town ? name.substr(cut + 1) : name;
}

std::string LineWayText(const Line &line, uint8_t way, const LineStopNames &names)
{
	const LineWayName name = LineWayNameOf(line, way);
	return GetString(LineWayString(name.turn), names.Of(name.via));
}

std::string LineMadeRowsText(const Vehicle *v, const LineStopNames &names)
{
	const Line *line = LineOfSharedOrders(v);
	if (line == nullptr || !line->RunsBothWays()) return GetString(STR_ORDERS_LINE_WAY_BACK);
	return GetString(STR_ORDERS_LINE_OTHER_WAY, LineWayText(*line, 1, names));
}

/** What a line vehicle is doing, in words, and when it leaves next. Empty when it has no departure held. */
static std::pair<std::string, std::string> LineVehicleState(const Line &line, const LineVehicle &lv)
{
	const Vehicle *v = Vehicle::GetIfValid(lv.vehicle);
	if (v == nullptr) return {};
	const std::string leaves = lv.held.IsValid() ? LineClockText(LineMinuteOf(lv.held.tick)) : std::string{};
	if (const std::optional<DoorWait> door = VehicleDoorWait(v); door.has_value()) {
		return {GetString(STR_LINE_VEHICLE_AT_DOOR, GetIndustrySpec(door->taker->type)->name, LineClockText(LineMinuteOf(door->opens))), leaves};
	}
	const bool waits_here = lv.idle == LineIdle::InDepot || (lv.idle == LineIdle::None && v->current_order.IsType(OT_LOADING));
	if (waits_here) {
		const std::optional<FreightStay> stay = FreightStayOf(v);
		if (stay.has_value() && stay->reason != FreightStayReason::Leaves) return {FreightStayText(*stay, false), leaves};
	}
	const auto terminus_station = [&](uint8_t terminus) {
		return terminus < line.Termini() && line.stops.size() >= 2 ? line.TerminusStation(terminus) : StationID::Invalid();
	};
	switch (lv.idle) {
		case LineIdle::InDepot:
			if (lv.depot_leave == INVALID_STATE_TICKS) return {GetString(STR_LINE_VEHICLE_IN_DEPOT), leaves};
			return {GetString(STR_LINE_VEHICLE_IN_DEPOT_UNTIL, LineClockText(LineMinuteOf(lv.depot_leave))), leaves};
		case LineIdle::ToDepot:
			return {GetString(STR_LINE_VEHICLE_TO_DEPOT), leaves};
		case LineIdle::EmptyRun: {
			const StationID to = lv.held.IsValid() ? terminus_station(lv.held.terminus) : StationID::Invalid();
			if (!Station::IsValidID(to)) break;
			const std::optional<StateTicks> arriving = LineArrivalEstimate(line, lv, v, to);
			if (!arriving.has_value()) return {GetString(STR_LINE_VEHICLE_EMPTY_RUN, to), leaves};
			return {GetString(STR_LINE_VEHICLE_EMPTY_RUN_ARRIVING, to, LineClockText(LineMinuteOf(*arriving))), leaves};
		}
		case LineIdle::Pending:
		case LineIdle::Sending:
			if (Station::IsValidID(v->last_station_visited)) return {GetString(STR_LINE_VEHICLE_UNLOADING, v->last_station_visited), leaves};
			break;
		default:
			break;
	}
	if (v->vehstatus.Test(VehState::Stopped)) return {GetString(STR_LINE_VEHICLE_STOPPED), leaves};
	if (v->current_order.IsType(OT_LOADING) && Station::IsValidID(v->last_station_visited)) {
		/* A vehicle loading where its held departure leaves later waits for that time, which the state then names. */
		const bool waits = lv.held.IsValid() && terminus_station(lv.held.terminus) == v->last_station_visited && lv.held.tick > _state_ticks;
		if (waits) return {GetString(STR_LINE_VEHICLE_WAITING_UNTIL, v->last_station_visited, LineClockText(LineMinuteOf(lv.held.tick))), {}};
		return {GetString(STR_LINE_VEHICLE_LOADING, v->last_station_visited), leaves};
	}
	if (v->current_order.IsType(OT_GOTO_STATION) && Station::IsValidID(v->current_order.GetDestination().ToStationID())) {
		const StationID to = v->current_order.GetDestination().ToStationID();
		if (v->vehicle_flags.Test(VehicleFlag::PathfinderLost)) return {GetString(STR_LINE_VEHICLE_LOST, to), leaves};
		const std::optional<StateTicks> arriving = LineArrivalEstimate(line, lv, v, to);
		if (!arriving.has_value()) return {GetString(STR_LINE_VEHICLE_DRIVING, to), leaves};
		return {GetString(STR_LINE_VEHICLE_DRIVING_ARRIVING, to, LineClockText(LineMinuteOf(*arriving))), leaves};
	}
	return {GetString(STR_LINE_VEHICLE_POSITIONING), leaves};
}

std::string LineVehicleListState(const Vehicle *v)
{
	const Line *line = LineOfVehicle(v);
	if (line == nullptr) return {};
	const auto [state, leaves] = LineVehicleState(*line, *line->FindVehicle(v->index));
	if (leaves.empty()) return state;
	return GetString(STR_LINE_VEHICLE_STATE_LEAVES, state, leaves);
}

uint16_t ShownLineNumber(const Vehicle *v)
{
	if (_settings_client.gui.vehicle_names == 0) return 0;
	const Line *line = LineOfVehicle(v);
	if (line == nullptr) return 0;
	return line->FindVehicle(v->index)->number;
}

/** What the board says at an end with no departures, empty when every end has some. */
static std::string TimetableEmptyText(const Line &line, const LinePlan &plan, const LineDay &day)
{
	if (!day.HasEmptyEnd()) return {};
	if (line.stops.size() < 2) return GetString(STR_LINE_TIMES_NO_STOPS);
	if (plan.typed) return GetString(STR_LINE_TIMES_EMPTY);
	if (LineMemberCount(line) == 0) return GetString(STR_LINE_TIMES_NO_VEHICLES, LineNounText(LineNounOf(line), true));
	return GetString(STR_LINE_TIMES_NONE_FIT);
}

void RemoveLineStop(const Line &line, StationID station, size_t call)
{
	const Vehicle *first = FirstLineMember(line);
	if (first == nullptr) return;
	const std::optional<VehicleOrderID> order = LineStopOrder(line, station, call);
	if (!order.has_value()) return;
	Command<Commands::DeleteOrder>::Post(STR_ERROR_LINE_CAN_T_REMOVE_STOP, first->tile, first->index, *order);
}

void CcMakeLine(const CommandCost &result)
{
	if (result.Failed()) return;
	const std::optional<LineID> line_id = result.GetResultData<LineID>();
	if (!line_id.has_value() || !Line::IsValidID(*line_id)) return;
	ShowLineWindow(*line_id);
}

/** Colour list item: a square in the colour and its name. */
class DropDownListLineColourItem : public DropDownIcon<DropDownString<DropDownListItem>> {
public:
	DropDownListLineColourItem(Colours colour, bool masked) :
			DropDownIcon<DropDownString<DropDownListItem>>(SPR_SQUARE, GetColourPalette(colour), GetString(STR_COLOUR_DARK_BLUE + to_underlying(colour)), to_underlying(colour), masked)
	{
	}
};

int LineButtonHeight()
{
	return std::max<int>(GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.framerect.Vertical(), LinePictureHeight());
}

int LineToolHeight()
{
	const uint picture_height = LinePictureHeight() + WidgetDimensions::scaled.bevel.Vertical();
	return std::max<uint>({static_cast<uint>(LineButtonHeight()), picture_height, NWidgetLeaf::GetDropdownBoxDimension().height});
}

Dimension LineToolSize(SpriteID picture, uint text_width)
{
	const int height = LineToolHeight();
	Point offset;
	const int drawn_width = static_cast<int>(GetSpriteSize(picture, &offset).width) - offset.x;
	const uint picture_width = std::max<int>(drawn_width, height - WidgetDimensions::scaled.framerect.Vertical());
	return Dimension(WidgetDimensions::scaled.framerect.Horizontal() + picture_width + WidgetDimensions::scaled.hsep_wide + text_width, height);
}

/** The headways a freight line's Leave list offers, in minutes. */
static constexpr uint16_t LINE_LEAVE_HEADWAYS[] = {10, 15, 20, 30, 60, 90, 120};
/** Leave list values: drawn for the player and times, below the shortest headway, and every other value is a headway in minutes. */
static constexpr int LINE_LEAVE_DRAWN = 0;
static constexpr int LINE_LEAVE_TIMES = 1;

static int LeaveValue(const Line &line, const LinePlan &plan)
{
	if (plan.typed) return LINE_LEAVE_TIMES;
	return line.freight && LinePlanMode(plan) == LineTimetableMode::Headway ? LinePlanHeadway(plan) : LINE_LEAVE_DRAWN;
}

static std::string LeaveText(int value, bool freight)
{
	if (value == LINE_LEAVE_DRAWN) return GetString(freight ? STR_LINE_LEAVE_FLEET : STR_LINE_LEAVE_RIDERS);
	if (value == LINE_LEAVE_TIMES) return GetString(STR_LINE_LEAVE_TIMES);
	return GetString(STR_LINE_LEAVE_EVERY, value);
}

/** Pixels of mouse travel a step of a dragged field takes, at 1x. */
static constexpr int LINE_FIELD_DRAG_STEP = 6;

static constexpr std::array<StringID, LINE_PERIODS> PERIOD_NAMES{STR_LINE_PERIOD_PEAK, STR_LINE_PERIOD_OFF_PEAK, STR_LINE_PERIOD_LOW};
static constexpr std::array<StringID, to_underlying(LineDays::End)> DAYS_NAMES{STR_LINE_DAYS_WEEKDAYS, STR_LINE_DAYS_WEEKEND, STR_LINE_DAYS_FESTIVAL};

static constexpr bool IsFrequencyField(WidgetID widget)
{
	return widget >= WID_LP_EVERY_PEAK && widget <= WID_LP_EVERY_LOW;
}

static constexpr bool IsLineField(WidgetID widget)
{
	return IsFrequencyField(widget) || widget == WID_LP_OPENS || widget == WID_LP_CLOSES;
}

static constexpr LineFieldKind FieldKind(WidgetID widget)
{
	return IsFrequencyField(widget) ? LineFieldKind::Frequency : LineFieldKind::Clock;
}

static constexpr LinePeriod FieldPeriod(WidgetID widget)
{
	return static_cast<LinePeriod>(widget - WID_LP_EVERY_PEAK);
}

/** Whether any of @p period's hours lie in @p plan's service hours. */
static bool PeriodRuns(const LinePlan &plan, LinePeriod period)
{
	for (uint hour = 0; hour < plan.hours.size(); hour++) {
		if (plan.hours[hour] != period) continue;
		const uint from = hour * 60;
		for (uint minute : {from, from + 59, static_cast<uint>(plan.open)}) {
			if (minute / 60 == hour && LineWindowHolds(plan, minute)) return true;
		}
	}
	return false;
}

/** The colour list under the badge, the colours other lines of the company use greyed. */
static void ShowLineColourList(Window &w, const Line &line)
{
	std::array<bool, to_underlying(Colours::End)> used{};
	for (const Line *other : Line::Iterate()) {
		if (other->index != line.index && other->GetOwner() == line.GetOwner()) used[to_underlying(LineColour(*other))] = true;
	}
	DropDownList list;
	for (Colours colour = Colours::Begin; colour != Colours::End; colour++) {
		list.push_back(std::make_unique<DropDownListLineColourItem>(colour, used[to_underlying(colour)]));
	}
	ShowDropDownList(&w, std::move(list), to_underlying(LineColour(line)), WID_LP_BADGE);
}

/** Width of the vehicle's picture beside the count. */
static int HeaderPictureWidth()
{
	return ScaleSpriteTrad(36);
}

/** The mouse button held on a field or on the board's hours. */
struct LineHold {
	WidgetID widget = -1; ///< Where it was pressed, -1 with nothing held.
	Point start{};
	bool moved = false;
	uint16_t value = 0;   ///< What the field showed then.
	int hour = 0;         ///< The page's hour it was pressed on.
};

/** What a field shows before the line has it: while it is dragged, and until the wheel rests. */
struct LineFieldEdit {
	WidgetID widget = -1;
	uint16_t value = 0;
	bool posted = false; ///< The line was asked to take it.
};

/** The text box the panel has open. */
struct LineQuery {
	WidgetID widget = -1; ///< The button or field it answers for, -1 with none open.
	uint8_t terminus = 0; ///< The end a time is added at.
};

/** The hours being painted, which the board shows before the line has them. */
struct LinePaint {
	uint32_t hours = 0; ///< A bit for each hour of the clock.
	LinePeriod period = LinePeriod::Peak;
};

/** Whether @p nwid shows now, a disabled one too, for the test console. */
static bool IsOnShownPlane(const NWidgetBase &nwid)
{
	const NWidgetBase *child = &nwid;
	for (const NWidgetBase *parent = nwid.parent; parent != nullptr; child = parent, parent = parent->parent) {
		const NWidgetStacked *stack = dynamic_cast<const NWidgetStacked *>(parent);
		if (stack != nullptr && !stack->IsChildSelected(child)) return false;
	}
	return true;
}

/** The title, the plan of each kind of day with its periods, its departures in pages and the messages at the foot. */
struct LineTimetablePanel : LinePanel {
	Window &host; ///< The window it sits in.
	const LineID line_id;
	const WidgetID list; ///< The host's list of stops, where the diagram stands.
	LineDiagram diagram;
	LineQuery query;
	bool rebuild_due = true; ///< Set when the line's data changes and by the 1 s timer, so OnPaint rebuilds only then.

	LineStopNames names;
	LineDay day;
	int page = -1; ///< The page of the day the board shows, -1 until the first rebuild picks the one it is now.
	LinePick pick; ///< The end and departure the player clicked, where Add time and Remove time work.
	int show_minute = -1; ///< A departure just typed, whose page shows once the line has it.
	LineDays tab = LineDays::Weekdays; ///< The kind of day whose plan shows.
	LineMessages messages;
	LineHold hold;
	LineFieldEdit field_edit;
	LinePaint paint;

	LineTimetablePanel(Window &host, LineID line_id, WidgetID list, LineDiagramRows rows) : host(host), line_id(line_id), list(list), diagram(rows), messages{.host = host}
	{
		const Line &line = *this->GetLine();
		if (!line.freight) this->tab = line.today.kind;
		const VehicleType vt = LineVehicleType(line);
		this->host.GetWidget<NWidgetCore>(WID_LP_BUY)->SetSprite(VehicleTypePicture(SPR_LINE_BUY_TRAIN, vt));
		this->host.GetWidget<NWidgetCore>(WID_LP_REPLACE)->SetSprite(VehicleTypePicture(SPR_REPLACE_TRAIN, vt));
	}

	const Line *GetLine() const { return Line::GetIfValid(this->line_id); }

	bool CanEdit() const
	{
		const Line *line = this->GetLine();
		return line != nullptr && line->GetOwner() == _local_company;
	}

	/** What the board's hours stand on, with those being painted over the plan's. None where a plan has no periods. */
	std::optional<LineHourLook> HourLook(const Line &line) const
	{
		const LinePlan &plan = line.Plan(this->tab);
		if (line.freight || plan.typed) return std::nullopt;
		LineHourLook look{plan.hours, plan.hours_by_hand | this->paint.hours};
		for (uint8_t hour : SetBitIterator(this->paint.hours)) look.hours[hour] = this->paint.period;
		return look;
	}

	/** The board as it shows now. */
	LineBoard Board(const Line &line) const
	{
		const LinePlan &plan = line.Plan(this->tab);
		const bool adds_times = plan.typed && !plan.mirror && line.Termini() > 1;
		return {line, this->day, this->names, this->host.GetWidget<NWidgetBase>(WID_LP_BOARD)->GetCurrentRect(), this->page, _settings_client.gui.line_timetable_view, adds_times, this->HourLook(line)};
	}

	void Rebuild()
	{
		const Line *line = this->GetLine();
		if (line == nullptr) return;
		if (line->freight) this->tab = LineDays::Weekdays;
		this->names = LineStopNames(*line);
		this->day = BuildLineDay(*line, this->tab, LineUncoveredOn(*line, this->tab));
		this->messages.Build(*line, this->names, this->tab);
		this->diagram.Update(*line);
		if (this->page < 0) this->page = this->day.PageOf(LineMinuteOf(_state_ticks)).value_or(0);
		if (this->show_minute >= 0 && this->day.Find(this->pick.terminus, this->show_minute) != nullptr) {
			this->page = this->day.PageOf(static_cast<uint16_t>(this->show_minute)).value_or(this->page);
			this->show_minute = -1;
		}
		this->ShowPage(this->page);
		if (this->pick.terminus >= this->day.termini) this->pick = {};
		const bool picked = this->day.Find(this->pick.terminus, this->pick.minute) != nullptr;
		if (!picked && this->show_minute < 0) this->pick.minute = -1;
		this->host.SetWidgetDisabledState(WID_LP_REMOVE_TIME, !this->CanEdit() || !picked);
		this->rebuild_due = false;
	}

	/** Show the plan of @p days, on the page that holds the middle of the one on show. */
	void ShowTab(LineDays days)
	{
		if (days == this->tab) return;
		const LinePage &shown = this->day.pages[this->page];
		const int middle = ((this->day.start_hour + shown.first) * 60 + shown.hours * 30) % LINE_DAY_MINUTES;
		this->PostWheelEdit();
		this->CancelHold();
		/* The text box does not say which days it asks for. */
		if (this->HasQuery()) this->host.CloseChildWindows(WindowClass::QueryString);
		this->tab = days;
		this->pick.minute = -1;
		this->show_minute = -1;
		this->Refresh();
		this->ShowPage(this->day.PageOf(static_cast<uint16_t>(middle)).value_or(this->page));
	}

	/** Turn to @p page, or the nearest there is. */
	void ShowPage(int page)
	{
		const int last = static_cast<int>(this->day.pages.size()) - 1;
		const int shown = std::clamp(page, 0, last);
		this->host.SetWidgetDisabledState(WID_LP_PAGE_BACK, shown == 0);
		this->host.SetWidgetDisabledState(WID_LP_PAGE_ON, shown == last);
		if (shown == this->page) return;
		if (this->hold.widget == WID_LP_BOARD) this->CancelHold();
		this->page = shown;
		for (WidgetID widget : {WID_LP_PAGE_BACK, WID_LP_PAGES, WID_LP_PAGE_ON, WID_LP_BOARD}) this->host.SetWidgetDirty(widget);
	}

	void Refresh() override
	{
		const Line *line = this->GetLine();
		if (line == nullptr) return;
		this->Rebuild();
		/* By now the line has taken the edit that was let go of, or refused it. */
		if (this->hold.widget == -1 && this->wheel_rest.HasFired()) this->DropEdits();
		const LinePlan &plan = line->Plan(this->tab);

		const bool edit = this->CanEdit();
		this->host.GetWidget<NWidgetStacked>(WID_LP_TAB_SEL)->SetDisplayedPlane(line->freight ? 1 : 0);
		this->host.GetWidget<NWidgetStacked>(WID_LP_RIGHT_SEL)->SetDisplayedPlane(plan.typed ? 1 : line->freight ? 2 : 0);
		for (LineDays days : {LineDays::Weekdays, LineDays::Weekend, LineDays::Festival}) this->host.SetWidgetLoweredState(WID_LP_TAB_WEEKDAYS + to_underlying(days), days == this->tab);
		this->host.SetWidgetLoweredState(WID_LP_MIRROR, plan.mirror);
		for (uint8_t p = 0; p < LINE_PERIODS; p++) {
			this->host.GetWidget<NWidgetCore>(WID_LP_PEAK + p)->SetToolTip(HasBit(plan.every_by_hand, p) ? STR_LINE_PERIOD_BY_HAND_TOOLTIP : STR_LINE_PERIOD_TOOLTIP);
		}
		this->host.GetWidget<NWidgetCore>(WID_LP_LEAVE)->SetToolTip(line->freight ? STR_LINE_LEAVE_TOOLTIP : STR_LINE_LEAVE_RIDERS_TOOLTIP);

		this->host.SetWidgetDisabledState(WID_LP_RENAME, !edit);
		this->host.SetWidgetDisabledState(WID_LP_BUY, !edit || line->stops.empty());
		this->host.SetWidgetDisabledState(WID_LP_REPLACE, !edit || FirstLineMember(*line) == nullptr);
		this->host.SetWidgetsDisabledState(!edit, WID_LP_LEAVE, WID_LP_OPENS, WID_LP_CLOSES, WID_LP_EVERY_PEAK, WID_LP_EVERY_OFF_PEAK, WID_LP_EVERY_LOW);
		this->host.SetWidgetDisabledState(WID_LP_MIRROR, !edit || line->Termini() == 1);
		this->host.SetWidgetDisabledState(WID_LP_ADD_TIME, !edit || line->stops.size() < 2);
		this->host.SetDirty();
		FitLineButton(this->host, WID_LP_BADGE, line);
	}

	/** What @p widget's field holds, with a drag or the wheel ahead of the line. */
	uint16_t FieldValue(const LinePlan &plan, WidgetID widget) const
	{
		if (this->field_edit.widget == widget) return this->field_edit.value;
		if (widget == WID_LP_OPENS) return plan.open;
		if (widget == WID_LP_CLOSES) return plan.close;
		const uint8_t period = to_underlying(FieldPeriod(widget));
		return HasBit(plan.every_by_hand, period) ? plan.every[period] : plan.fitted[period];
	}

	std::optional<std::string> WidgetString(WidgetID widget) const override
	{
		const Line *line = this->GetLine();
		if (line == nullptr) return std::nullopt;
		switch (widget) {
			case WID_LP_CAPTION: return GetString(STR_LINE_CAPTION, LineRowName(*line));
			case WID_LP_COUNT: {
				const uint vehicles = LineMemberCount(*line);
				return GetString(STR_LINE_COUNT, vehicles, LineNounText(LineNounOf(*line), vehicles != 1));
			}
			case WID_LP_LEAVE: return LeaveText(LeaveValue(*line, line->Plan(this->tab)), line->freight);
			default: return std::nullopt;
		}
	}

	bool SizeWidget(WidgetID widget, Dimension &size, const Dimension &padding, Dimension &fill, Dimension &resize) override
	{
		const Line *line = this->GetLine();
		/* Each text sized for its widest value, so the window keeps its size as counts, modes and nouns change. */
		const auto widest = [&](auto &&texts) {
			uint width = 0;
			for (const std::string &text : texts) width = std::max(width, GetStringBoundingBox(text).width);
			size.width = std::max(size.width, width + padding.width);
		};
		const auto each_noun = [](auto text_of) {
			std::vector<std::string> texts;
			for (uint8_t n = 0; n <= to_underlying(LineNoun::Aircraft); n++) texts.push_back(text_of(static_cast<LineNoun>(n)));
			return texts;
		};
		switch (widget) {
			case WID_LP_BADGE:
				size.width = std::max(size.width, LineButtonSize(line).width);
				break;
			case WID_LP_CAPTION:
				/* A longer way is cut, so where a line goes never sets the window's width. */
				size.width = 0;
				break;
			case WID_LP_TAB_WEEKDAYS:
			case WID_LP_TAB_WEEKEND:
			case WID_LP_TAB_FESTIVAL:
				size.width = std::max<uint>(size.width + 2 * WidgetDimensions::scaled.hsep_wide, ScaleGUITrad(64));
				size.height = LineToolHeight();
				break;
			case WID_LP_VIEW_BARS:
			case WID_LP_VIEW_TIMETABLE:
			case WID_LP_BUY:
			case WID_LP_REPLACE:
				size.width = std::max<uint>(size.width, ScaleGUITrad(20));
				size.height = LineToolHeight();
				break;
			case WID_LP_LEAVE_LABEL:
			case WID_LP_FROM:
				size.width = std::max(GetStringBoundingBox(STR_LINE_LEAVE).width, GetStringBoundingBox(STR_LINE_LEAVE_FROM).width) + WidgetDimensions::scaled.hsep_wide;
				size.height = LineToolHeight();
				break;
			case WID_LP_LEAVE:
				widest(std::array{LeaveText(LINE_LEAVE_DRAWN, false), LeaveText(LINE_LEAVE_DRAWN, true), LeaveText(LINE_LEAVE_TIMES, true), LeaveText(LINE_DAY_MINUTES, true)});
				size.width = std::max<uint>(size.width, ScaleGUITrad(114));
				size.height = LineToolHeight();
				break;
			case WID_LP_OPENS:
			case WID_LP_CLOSES:
			case WID_LP_EVERY_PEAK:
			case WID_LP_EVERY_OFF_PEAK:
			case WID_LP_EVERY_LOW:
				widest(std::array{LineFieldText(FieldKind(widget), LINE_EVERY_VEHICLE), LineFieldText(FieldKind(widget), LINE_DAY_MINUTES)});
				size.width = std::max<uint>(size.width, ScaleGUITrad(41));
				size.height = LineToolHeight();
				break;
			case WID_LP_PEAK:
			case WID_LP_OFF_PEAK:
			case WID_LP_LOW:
				size.width = GetStringBoundingBox(PERIOD_NAMES[widget - WID_LP_PEAK]).width + ByHandWidth() + 3 * WidgetDimensions::scaled.hsep_wide;
				size.height = LineToolHeight();
				break;
			case WID_LP_TAKES_PEAK:
			case WID_LP_TAKES_OFF_PEAK:
			case WID_LP_TAKES_LOW: {
				std::vector<std::string> texts = each_noun([](LineNoun n) { return GetString(STR_LINE_PERIOD_VEHICLES, 88, LineNounText(n, true)); });
				texts.push_back(GetString(STR_LINE_PERIOD_NO_HOURS));
				widest(texts);
				size.width += WidgetDimensions::scaled.hsep_wide;
				size.height = LineToolHeight();
				break;
			}
			case WID_LP_ADD_TIME:
			case WID_LP_REMOVE_TIME:
			case WID_LP_MIRROR:
				size.width += 2 * WidgetDimensions::scaled.hsep_wide;
				size.height = LineToolHeight();
				break;
			case WID_LP_PAGE_BACK:
			case WID_LP_PAGE_ON:
				size.width = std::max<uint>(size.width, ScaleGUITrad(14));
				break;
			case WID_LP_PAGES:
				size.height = ScaleGUITrad(19);
				break;
			case WID_LP_BOARD:
				size.height = LineBoard::Height();
				break;
			case WID_LP_STRIP:
				size.height = ScaleGUITrad(6);
				break;
			case WID_LP_COUNT:
				widest(each_noun([](LineNoun n) { return GetString(STR_LINE_COUNT, 888, LineNounText(n, true)); }));
				size.width += HeaderPictureWidth() + WidgetDimensions::scaled.hsep_wide;
				size.height = LineToolHeight();
				break;
			case WID_LP_NEEDS:
				widest(std::array{GetString(STR_LINE_NEEDS, 888)});
				size.width += 2 * WidgetDimensions::scaled.hsep_wide;
				size.height = LineToolHeight();
				break;
			case WID_LP_MESSAGES:
				size.height = LineMessages::Height();
				break;
			default:
				return false;
		}
		return true;
	}

	void Prepare() override
	{
		/* The diagram redraws alone four times a second, which needs none of the rest rebuilt. */
		if (this->rebuild_due) this->Rebuild();
		this->host.SetWidgetLoweredState(WID_LP_VIEW_BARS, !_settings_client.gui.line_timetable_view);
		this->host.SetWidgetLoweredState(WID_LP_VIEW_TIMETABLE, _settings_client.gui.line_timetable_view);
	}

	/** How many vehicles the timetable needs, when the line has another number of them. */
	void DrawNeeds(const Rect &r, const Line &line) const
	{
		const std::optional<uint> needed = LineVehiclesNeeded(line);
		const uint members = LineMemberCount(line);
		if (needed.value_or(0) == 0 || *needed == members) return;
		const Rect text = r.Shrink(WidgetDimensions::scaled.hsep_wide, 0).CentreToHeight(GetCharacterHeight(FontSize::Normal));
		DrawString(text, GetString(*needed > members ? STR_LINE_NEEDS_SHORT : STR_LINE_NEEDS, *needed), TextColour::Black);
	}

	/** The line's first vehicle and how many it has. */
	void DrawCount(const Rect &r, const Line &line) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		const Rect content = r.Shrink(WidgetDimensions::scaled.framerect);
		const Rect picture = content.WithWidth(HeaderPictureWidth(), rtl);
		const Vehicle *first = FirstLineMember(line);
		const bool drawn = first != nullptr && DrawVehiclePicture(first, picture.CentreToHeight(LineVehiclePictureHeight()), true);
		if (!drawn) DrawLinePicture(VehicleTypePicture(SPR_IMG_TRAINLIST, LineVehicleType(line)), PAL_NONE, picture);
		const Rect text = content.Indent(HeaderPictureWidth() + WidgetDimensions::scaled.hsep_wide, rtl).CentreToHeight(GetCharacterHeight(FontSize::Normal));
		DrawString(text, this->WidgetString(WID_LP_COUNT).value_or(std::string{}), TextColour::Black);
	}

	void DrawWord(const Rect &r, StringID word) const
	{
		DrawString(r.CentreToHeight(GetCharacterHeight(FontSize::Normal)), word, TextColour::Black);
	}

	void DrawField(const Rect &r, const LinePlan &plan, WidgetID widget) const
	{
		DrawLineWell(r);
		const Rect text = r.Shrink(WidgetDimensions::scaled.bevel).CentreToHeight(GetCharacterHeight(FontSize::Normal));
		DrawString(text, LineFieldText(FieldKind(widget), this->FieldValue(plan, widget)), TextColour::Black, AlignmentH::Centre);
	}

	/** A period's name on the ground its hours have on the board, with a pencil when the player set its frequency. */
	void DrawPeriod(const Rect &r, const Line &line, LinePeriod period) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		const uint8_t p = to_underlying(period);
		FillExact(r, LinePeriodColour(_company_colours[line.GetOwner()], period));
		const Rect inner = r.Shrink(WidgetDimensions::scaled.hsep_wide, 0);
		const Rect text = inner.CentreToHeight(GetCharacterHeight(FontSize::Normal));
		DrawString(text, PERIOD_NAMES[p], BOARD_WHITE);
		if (!HasBit(line.Plan(this->tab).every_by_hand, p)) return;
		DrawByHand(inner.Indent(GetStringBoundingBox(PERIOD_NAMES[p]).width + WidgetDimensions::scaled.hsep_normal, rtl));
	}

	/** The vehicles a period takes, orange when the line has fewer. */
	void DrawTakes(const Rect &r, const Line &line, LinePeriod period) const
	{
		const LinePlan &plan = line.Plan(this->tab);
		const Rect text = r.Indent(WidgetDimensions::scaled.hsep_wide, _current_text_dir == TD_RTL).CentreToHeight(GetCharacterHeight(FontSize::Normal));
		if (!PeriodRuns(plan, period)) {
			DrawString(text, STR_LINE_PERIOD_NO_HOURS, LINE_MUTED_TEXT);
			return;
		}
		const uint takes = plan.takes[to_underlying(period)];
		const bool short_of = takes > LineMemberCount(line);
		DrawString(text, GetString(STR_LINE_PERIOD_VEHICLES, takes, LineNounText(LineNounOf(line), takes != 1)), short_of ? TextColour::Orange : TextColour::Black);
	}

	/** Draw a pressed tab or view button as part of the board's ground, which its own pressed look is too close to the others for. */
	void DrawChosen(const Rect &r, WidgetID widget) const
	{
		if (!this->host.IsWidgetLowered(widget)) return;
		GfxFillRect(r, BOARD_GROUND);
		if (widget == WID_LP_VIEW_BARS || widget == WID_LP_VIEW_TIMETABLE) {
			DrawLinePicture(widget == WID_LP_VIEW_BARS ? SPR_LINE_VIEW_BARS : SPR_LINE_VIEW_TIMETABLE, PAL_NONE, r.Shrink(WidgetDimensions::scaled.bevel));
			return;
		}
		DrawString(r.CentreToHeight(GetCharacterHeight(FontSize::Normal)), DAYS_NAMES[widget - WID_LP_TAB_WEEKDAYS], BOARD_WHITE, AlignmentH::Centre);
	}

	void Draw(const Rect &r, WidgetID widget) const override
	{
		const Line *line = this->GetLine();
		if (line == nullptr) return;
		const LinePlan &plan = line->Plan(this->tab);
		switch (widget) {
			case WID_LP_BADGE: DrawLineButton(r, *line); break;
			case WID_LP_TAB_WEEKDAYS:
			case WID_LP_TAB_WEEKEND:
			case WID_LP_TAB_FESTIVAL:
			case WID_LP_VIEW_BARS:
			case WID_LP_VIEW_TIMETABLE: this->DrawChosen(r, widget); break;
			case WID_LP_LEAVE_LABEL: this->DrawWord(r, STR_LINE_LEAVE); break;
			case WID_LP_FROM: this->DrawWord(r, STR_LINE_LEAVE_FROM); break;
			case WID_LP_OPENS:
			case WID_LP_CLOSES:
			case WID_LP_EVERY_PEAK:
			case WID_LP_EVERY_OFF_PEAK:
			case WID_LP_EVERY_LOW: this->DrawField(r, plan, widget); break;
			case WID_LP_PEAK:
			case WID_LP_OFF_PEAK:
			case WID_LP_LOW: this->DrawPeriod(r, *line, static_cast<LinePeriod>(widget - WID_LP_PEAK)); break;
			case WID_LP_TAKES_PEAK:
			case WID_LP_TAKES_OFF_PEAK:
			case WID_LP_TAKES_LOW: this->DrawTakes(r, *line, static_cast<LinePeriod>(widget - WID_LP_TAKES_PEAK)); break;
			case WID_LP_PAGES: DrawLinePager(r, *line, this->day, this->page); break;
			case WID_LP_BOARD: this->Board(*line).Draw(this->pick, TimetableEmptyText(*line, plan, this->day)); break;
			case WID_LP_STRIP: GfxFillRect(r, BOARD_GROUND); break;
			case WID_LP_COUNT: this->DrawCount(r, *line); break;
			case WID_LP_NEEDS: this->DrawNeeds(r, *line); break;
			case WID_LP_MESSAGES: this->messages.Draw(r, *line); break;
			default: break;
		}
	}

	/** The Leave list: as the riders need or typed times, and on a freight line the usual headways and its own between the two. */
	void ShowLeaveList(const Line &line)
	{
		const LinePlan &plan = line.Plan(this->tab);
		const int shown = LeaveValue(line, plan);
		std::vector<int> headways;
		if (line.freight) headways.assign(std::begin(LINE_LEAVE_HEADWAYS), std::end(LINE_LEAVE_HEADWAYS));
		if (shown > LINE_LEAVE_TIMES && std::ranges::find(headways, shown) == headways.end()) headways.insert(std::ranges::upper_bound(headways, shown), shown);
		DropDownList list;
		list.push_back(MakeDropDownListStringItem(LeaveText(LINE_LEAVE_DRAWN, line.freight), LINE_LEAVE_DRAWN));
		for (int headway : headways) list.push_back(MakeDropDownListStringItem(LeaveText(headway, line.freight), headway));
		list.push_back(MakeDropDownListStringItem(LeaveText(LINE_LEAVE_TIMES, line.freight), LINE_LEAVE_TIMES));
		ShowDropDownList(&this->host, std::move(list), shown, WID_LP_LEAVE);
	}

	void DropEdits()
	{
		this->field_edit = {};
		this->paint = {};
	}

	void SetFieldEdit(WidgetID widget, uint16_t value)
	{
		this->field_edit = {widget, value, false};
		this->host.SetWidgetDirty(widget);
	}

	/** Give the line what @p widget's field now holds. */
	void PostField(const Line &line, WidgetID widget, uint16_t value)
	{
		const LinePlan &plan = line.Plan(this->tab);
		if (IsFrequencyField(widget)) {
			Command<Commands::SetLineFrequency>::Post(STR_ERROR_LINE_CAN_T_CHANGE_TIMETABLE, line.index, this->tab, FieldPeriod(widget), value);
			return;
		}
		const uint16_t open = widget == WID_LP_OPENS ? value : plan.open;
		const uint16_t close = widget == WID_LP_CLOSES ? value : plan.close;
		Command<Commands::SetLineWindow>::Post(STR_ERROR_LINE_CAN_T_CHANGE_TIMETABLE, line.index, this->tab, open, close);
	}

	/** Give the line what the wheel or a drag left in a field, when it differs. */
	void PostFieldEdit()
	{
		const Line *line = this->GetLine();
		if (this->field_edit.widget == -1 || this->field_edit.posted || line == nullptr) return;
		const LineFieldEdit edit = std::exchange(this->field_edit, {});
		if (this->FieldValue(line->Plan(this->tab), edit.widget) != edit.value) {
			this->field_edit = {edit.widget, edit.value, true};
			this->PostField(*line, edit.widget, edit.value);
		}
		this->host.SetWidgetDirty(edit.widget);
	}

	/** Give the line what the wheel left in a field now, before something else takes the window over. */
	void PostWheelEdit()
	{
		if (this->wheel_rest.HasFired()) return;
		this->wheel_rest.Abort();
		this->PostFieldEdit();
	}

	void Leave() override { this->PostWheelEdit(); }

	/** The wheel turns through several values, and the line gets the one it rests on. */
	TimeoutTimer<TimerWindow> wheel_rest = {TimeType::Milliseconds(400), [this]() {
		this->PostFieldEdit();
	}};

	/** Open the text box over @p widget's field. */
	void AskField(const Line &line, WidgetID widget)
	{
		const std::string shown = IsFrequencyField(widget) ? this->FrequencyQuery(line, widget) : LineClockText(this->FieldValue(line.Plan(this->tab), widget));
		const StringID question = IsFrequencyField(widget) ? STR_LINE_EVERY_QUERY : widget == WID_LP_OPENS ? STR_LINE_OPENS_QUERY : STR_LINE_CLOSES_QUERY;
		ShowQueryString(shown, question, 6, &this->host, CS_ALPHANUMERAL, QueryStringFlag::AcceptUnchanged);
		this->query = {widget, 0};
	}

	/** A frequency as typed, without its unit. */
	std::string FrequencyQuery(const Line &line, WidgetID widget) const
	{
		const uint16_t every = this->FieldValue(line.Plan(this->tab), widget);
		return every == LINE_EVERY_VEHICLE ? GetString(STR_LINE_EVERY_MAX) : fmt::format("{}", every);
	}

	void StartFieldHold(const LinePlan &plan, Point pt, WidgetID widget)
	{
		this->PostWheelEdit();
		this->hold = {widget, pt, false, this->FieldValue(plan, widget), 0};
	}

	/** Start painting from the page's hour @p hour with the period after its own. */
	void StartPaint(const Line &line, Point pt, int hour)
	{
		const LineBoard board = this->Board(line);
		const uint8_t clock_hour = static_cast<uint8_t>(board.ClockHour(hour));
		const LinePeriod now = board.look->hours[clock_hour];
		this->PostWheelEdit();
		this->hold = {WID_LP_BOARD, pt, false, 0, hour};
		this->paint = {1U << clock_hour, static_cast<LinePeriod>((to_underlying(now) + 1) % LINE_PERIODS)};
		this->host.SetWidgetDirty(WID_LP_BOARD);
	}

	void MoveHold(Point pt) override
	{
		const Line *line = this->GetLine();
		if (this->hold.widget == -1 || line == nullptr) return;
		if (this->hold.widget == WID_LP_BOARD) {
			const LineBoard board = this->Board(*line);
			const auto [first, last] = std::minmax({this->hold.hour, board.HourNear(pt)});
			uint32_t hours = 0;
			for (int hour = first; hour <= last; hour++) SetBit(hours, board.ClockHour(hour));
			if (hours == this->paint.hours) return;
			this->paint.hours = hours;
			this->host.SetWidgetDirty(WID_LP_BOARD);
			return;
		}
		const int steps = (this->hold.start.y - pt.y) / ScaleGUITrad(LINE_FIELD_DRAG_STEP);
		if (steps == 0 && !this->hold.moved) return;
		this->hold.moved = true;
		const uint16_t value = StepLineField(FieldKind(this->hold.widget), this->hold.value, steps);
		if (this->field_edit.widget != this->hold.widget || this->field_edit.value != value) this->SetFieldEdit(this->hold.widget, value);
	}

	void EndHold() override
	{
		const LineHold held = std::exchange(this->hold, {});
		const Line *line = this->GetLine();
		if (held.widget == -1 || line == nullptr) return;
		if (held.widget == WID_LP_BOARD) {
			Command<Commands::SetLineHours>::Post(STR_ERROR_LINE_CAN_T_CHANGE_TIMETABLE, line->index, this->tab, this->paint.hours, this->paint.period);
		} else if (held.moved) {
			this->PostFieldEdit();
		} else {
			this->AskField(*line, held.widget);
		}
	}

	bool CancelHold() override
	{
		if (this->hold.widget == -1) return false;
		this->hold = {};
		this->DropEdits();
		this->host.SetDirty();
		return true;
	}

	void FollowMouse() override
	{
		if (this->hold.widget == -1) return;
		this->MoveHold({_cursor.pos.x - this->host.left, _cursor.pos.y - this->host.top});
		if (!_left_button_down) this->EndHold();
	}

	/** A click on the board: a departure is asked first, then the hour under it, then the end. */
	void ClickBoard(const Line &line, Point pt)
	{
		const LineBoard board = this->Board(line);
		const std::optional<int> hour = this->CanEdit() ? board.HourAt(pt) : std::nullopt;
		if (hour.has_value() && _ctrl_pressed) {
			Command<Commands::SetLineHours>::Post(STR_ERROR_LINE_CAN_T_CHANGE_TIMETABLE, line.index, this->tab, 1U << board.ClockHour(*hour), LinePeriod::End);
			return;
		}
		if (hour.has_value()) {
			this->StartPaint(line, pt, *hour);
			return;
		}
		const std::optional<LinePick> picked = board.PickAt(pt, this->pick);
		if (!picked.has_value()) return;
		this->pick = *picked;
		this->show_minute = -1;
		this->host.SetWidgetDisabledState(WID_LP_REMOVE_TIME, !this->CanEdit() || this->pick.minute < 0);
		this->host.SetWidgetDirty(WID_LP_REMOVE_TIME);
		this->host.SetWidgetDirty(WID_LP_BOARD);
	}

	bool Click(Point pt, WidgetID widget) override
	{
		const Line *line = this->GetLine();
		if (line == nullptr) return false;
		const LinePlan &plan = line->Plan(this->tab);
		const LineID id = line->index;
		switch (widget) {
			case WID_LP_TAB_WEEKDAYS:
			case WID_LP_TAB_WEEKEND:
			case WID_LP_TAB_FESTIVAL:
				this->ShowTab(static_cast<LineDays>(widget - WID_LP_TAB_WEEKDAYS));
				break;
			case WID_LP_BADGE:
				/* Never disabled, since the gray dots would hide the line's colour. */
				if (this->CanEdit()) ShowLineColourList(this->host, *line);
				break;
			case WID_LP_RENAME:
				ShowLineRenameWindow(*line);
				break;
			case WID_LP_BUY:
				BuyForLine(*line, 0);
				break;
			case WID_LP_REPLACE:
				Command<Commands::ReplaceLineFleet>::Post(STR_ERROR_LINE_CAN_T_REPLACE, id);
				break;
			case WID_LP_COUNT:
				ShowLineGroupVehicles(line->GetOwner(), LineVehicleType(*line), line->group);
				break;
			case WID_LP_VIEW_BARS:
			case WID_LP_VIEW_TIMETABLE:
				_settings_client.gui.line_timetable_view = widget == WID_LP_VIEW_TIMETABLE;
				SetWindowClassesDirty(WindowClass::LineView);
				SetWindowClassesDirty(WindowClass::LineStops);
				break;
			case WID_LP_PAGE_BACK:
				this->ShowPage(this->page - 1);
				break;
			case WID_LP_PAGE_ON:
				this->ShowPage(this->page + 1);
				break;
			case WID_LP_PAGES: {
				const Rect pages = this->host.GetWidget<NWidgetBase>(WID_LP_PAGES)->GetCurrentRect();
				for (int i = 0; i < static_cast<int>(this->day.pages.size()); i++) {
					if (LinePageButton(pages, this->day, i).Contains(pt)) this->ShowPage(i);
				}
				break;
			}
			case WID_LP_LEAVE:
				this->ShowLeaveList(*line);
				break;
			case WID_LP_OPENS:
			case WID_LP_CLOSES:
			case WID_LP_EVERY_PEAK:
			case WID_LP_EVERY_OFF_PEAK:
			case WID_LP_EVERY_LOW:
				this->StartFieldHold(plan, pt, widget);
				break;
			case WID_LP_BOARD:
				this->ClickBoard(*line, pt);
				break;
			case WID_LP_ADD_TIME:
				ShowQueryString({}, STR_LINE_ADD_TIME_QUERY, 6, &this->host, CS_ALPHANUMERAL, {});
				this->query = {widget, this->pick.terminus};
				break;
			case WID_LP_REMOVE_TIME:
				if (this->pick.minute < 0) break;
				Command<Commands::EditLineDeparture>::Post(STR_ERROR_LINE_CAN_T_CHANGE_TIMETABLE, id, this->tab, this->pick.terminus, false, static_cast<uint16_t>(this->pick.minute));
				break;
			case WID_LP_MIRROR:
				Command<Commands::SetLineTimetable>::Post(STR_ERROR_LINE_CAN_T_CHANGE_TIMETABLE, id, this->tab, LinePlanMode(plan), LinePlanHeadway(plan), !plan.mirror, false);
				break;
			case WID_LP_MESSAGES:
				this->messages.Click(pt, *line);
				break;
			default:
				return false;
		}
		return true;
	}

	void Timeout() override { this->messages.Timeout(); }

	/** What the board says under @p pt: a departure, the hour with how to change it, or what the board shows. */
	EncodedString BoardTooltip(const Line &line, Point pt) const
	{
		const LineBoard board = this->Board(line);
		if (std::optional<EncodedString> mark = board.Tooltip(pt); mark.has_value()) return *mark;
		if (this->day.loads) return GetEncodedString(STR_LINE_BOARD_LOADS_TOOLTIP);
		const std::optional<int> hour = this->CanEdit() ? board.HourAt(pt) : std::nullopt;
		if (!hour.has_value()) return GetEncodedString(STR_LINE_BOARD_TOOLTIP, this->day.last_day);
		const int clock_hour = board.ClockHour(*hour);
		const StringID period = PERIOD_NAMES[to_underlying(board.look->hours[clock_hour])];
		return GetEncodedString(STR_LINE_BOARD_HOUR_TOOLTIP, period, LineClockText(clock_hour * 60), LineClockText(clock_hour * 60 + 60), this->day.last_day);
	}

	bool Tooltip(Point pt, WidgetID widget, TooltipCloseCondition close_cond) override
	{
		const Line *line = this->GetLine();
		if (line == nullptr || (widget != WID_LP_BOARD && widget != WID_LP_MESSAGES)) return false;
		GuiShowTooltips(&this->host, widget == WID_LP_BOARD ? this->BoardTooltip(*line, pt) : this->messages.Tooltip(pt, *line), close_cond);
		return true;
	}

	void SelectLeave(const Line &line, int index)
	{
		const LinePlan &plan = line.Plan(this->tab);
		const bool chosen_again = index == LeaveValue(line, plan);
		/* Chosen again, this one takes back what was set by hand. */
		if (chosen_again && index != LINE_LEAVE_DRAWN) return;
		/* Typed times come back as they were left, and start from the departures shown when an end has none typed. */
		const bool typed_missing = plan.lists[0].empty() || (line.Termini() == 2 && !plan.mirror && plan.lists[1].empty());
		const LineTimetableMode mode = index == LINE_LEAVE_TIMES ? LineTimetableMode::Times : index == LINE_LEAVE_DRAWN ? LineTimetableMode::Fleet : LineTimetableMode::Headway;
		const uint16_t headway = mode == LineTimetableMode::Headway ? static_cast<uint16_t>(index) : LinePlanHeadway(plan);
		Command<Commands::SetLineTimetable>::Post(STR_ERROR_LINE_CAN_T_CHANGE_TIMETABLE, line.index, this->tab, mode, headway, plan.mirror, mode == LineTimetableMode::Times && typed_missing);
	}

	bool SelectItem(WidgetID widget, int index) override
	{
		const Line *line = this->GetLine();
		if (line == nullptr) return false;
		switch (widget) {
			case WID_LP_BADGE:
				if (index < 0 || index >= to_underlying(Colours::End)) return true;
				Command<Commands::SetGroupLivery>::Post(STR_ERROR_LINE_CAN_T_CHANGE_COLOUR, line->group, false, static_cast<Colours>(index));
				return true;
			case WID_LP_LEAVE:
				this->SelectLeave(*line, index);
				return true;
			default:
				return false;
		}
	}

	bool HasQuery() const override { return this->query.widget != -1; }

	bool AnswerQuery(const std::optional<std::string> &str) override
	{
		if (!this->HasQuery()) return false;
		const LineQuery asked = std::exchange(this->query, {});
		const Line *line = this->GetLine();
		if (!str.has_value() || line == nullptr) return true;
		if (IsLineField(asked.widget)) {
			this->AnswerField(*line, asked.widget, *str);
			return true;
		}
		const std::optional<uint16_t> minute = ParseLineField(LineFieldKind::Clock, *str);
		if (!minute.has_value()) {
			this->RefuseAnswer(STR_ERROR_LINE_BAD_TIME);
			return true;
		}
		this->pick = {static_cast<uint8_t>(line->Plan(this->tab).mirror ? 0 : asked.terminus), *minute};
		this->show_minute = *minute;
		Command<Commands::EditLineDeparture>::Post(STR_ERROR_LINE_CAN_T_CHANGE_TIMETABLE, line->index, this->tab, this->pick.terminus, true, *minute);
		return true;
	}

	static void RefuseAnswer(StringID why)
	{
		ShowErrorMessage(GetEncodedString(STR_ERROR_LINE_CAN_T_CHANGE_TIMETABLE), GetEncodedString(why), WarningLevel::Info);
	}

	/** Take @p text typed in @p widget's field. An empty frequency goes back to the riders and an empty time changes nothing. */
	void AnswerField(const Line &line, WidgetID widget, const std::string &text)
	{
		const bool frequency = IsFrequencyField(widget);
		if (text.empty()) {
			if (frequency) this->PostField(line, widget, LINE_BY_RIDERS);
			return;
		}
		const std::optional<uint16_t> value = ParseLineField(FieldKind(widget), text);
		if (!value.has_value()) {
			this->RefuseAnswer(frequency ? STR_ERROR_LINE_BAD_FREQUENCY : STR_ERROR_LINE_BAD_TIME);
			return;
		}
		this->PostField(line, widget, *value);
	}

	const IntervalTimer<TimerWindow> redraw_interval = {TimeType::Milliseconds(1000), [this](auto) {
		this->rebuild_due = true;
		if (this->hold.widget == -1 && this->wheel_rest.HasFired()) this->DropEdits();
		this->host.SetDirty();
	}};

	const LineDiagram &Diagram() const override { return this->diagram; }

	/** Place the vehicles where they are now. The list they stand in redraws only when one moved. */
	void RefreshDiagram()
	{
		const Line *line = this->GetLine();
		if (line != nullptr && this->diagram.Update(*line)) this->host.SetWidgetDirty(this->list);
	}

	/* Vehicles move between the window's redraws, so the diagram alone follows them more often. */
	const IntervalTimer<TimerWindow> diagram_interval = {TimeType::Milliseconds(250), [this](auto) {
		this->RefreshDiagram();
	}};

	bool Wheel(int wheel, WidgetID widget) override
	{
		if (widget == WID_LP_BOARD || widget == WID_LP_PAGES) {
			this->ShowPage(this->page + wheel);
			return true;
		}
		const Line *line = this->GetLine();
		if (line == nullptr || !IsLineField(widget)) return false;
		if (this->host.IsWidgetDisabled(widget) || this->hold.widget != -1) return true;
		/* Another field's value waits for no rest once the wheel turns over this one. */
		if (this->field_edit.widget != widget) this->PostFieldEdit();
		const uint16_t shown = this->FieldValue(line->Plan(this->tab), widget);
		this->SetFieldEdit(widget, StepLineField(FieldKind(widget), shown, -wheel));
		this->wheel_rest.Reset();
		return true;
	}

	/** Centre of @p widget on screen. */
	Point WidgetCentre(WidgetID widget) const
	{
		const NWidgetBase *nwid = this->host.GetWidget<NWidgetBase>(widget);
		if (nwid == nullptr) return {-1, -1};
		return {this->host.left + nwid->pos_x + static_cast<int>(nwid->current_x) / 2, this->host.top + nwid->pos_y + static_cast<int>(nwid->current_y) / 2};
	}

	/** Print each hour's period and what each period runs at, for the test console. */
	void PrintPeriods(const Line &line) const
	{
		const LinePlan &plan = line.Plan(this->tab);
		static constexpr std::string_view LETTERS = "POL";
		std::string hours;
		for (uint hour = 0; hour < plan.hours.size(); hour++) {
			hours += LETTERS[to_underlying(plan.hours[hour])];
			if (HasBit(plan.hours_by_hand, hour)) hours += '*';
		}
		IConsolePrint(CC_INFO, "linehours,{},{}", GetString(DAYS_NAMES[to_underlying(this->tab)]), hours);
		for (uint8_t p = 0; p < LINE_PERIODS; p++) {
			const LinePeriod period = static_cast<LinePeriod>(p);
			const WidgetID field = WID_LP_EVERY_PEAK + p;
			IConsolePrint(CC_INFO, "lineperiod,{},{},{},takes {}", LETTERS[p], LineFieldText(LineFieldKind::Frequency, this->FieldValue(plan, field)), HasBit(plan.every_by_hand, p) ? "by hand" : "riders",
					PeriodRuns(plan, period) ? fmt::format("{}", plan.takes[p]) : "no hours");
		}
	}

	/** Print the window's state, its rows and where to click each control, for the test console. */
	void Print() const
	{
		const Line *line = this->GetLine();
		if (line == nullptr) return;
		static constexpr std::string_view MODES[] = {"fleet", "headway", "times"};
		const LinePlan &plan = line->Plan(this->tab);
		IConsolePrint(CC_INFO, "linewin,{},{},window {},{},{},{}x{},mode {},headway {},mirror {},pick {} {}", line->index, PeepLineName(*line), this->host.window_number.base(),
				this->host.left, this->host.top, this->host.width, this->host.height, MODES[to_underlying(LinePlanMode(plan))], LinePlanHeadway(plan), plan.mirror ? 1 : 0, this->pick.terminus, this->pick.minute);
		static constexpr std::pair<WidgetID, std::string_view> WIDGETS[] = {
			{WID_LP_BADGE, "badge"}, {WID_LP_COUNT, "count"}, {WID_LP_RENAME, "rename"}, {WID_LP_BUY, "buy"}, {WID_LP_REPLACE, "replace"}, {WID_LP_CAPTION, "title"},
			{WID_LP_TAB_WEEKDAYS, "weekdays"}, {WID_LP_TAB_WEEKEND, "weekend"}, {WID_LP_TAB_FESTIVAL, "festival"},
			{WID_LP_LEAVE, "leave"}, {WID_LP_OPENS, "opens"}, {WID_LP_CLOSES, "closes"},
			{WID_LP_PEAK, "peak"}, {WID_LP_OFF_PEAK, "offpeak"}, {WID_LP_LOW, "low"}, {WID_LP_EVERY_PEAK, "everypeak"}, {WID_LP_EVERY_OFF_PEAK, "everyoffpeak"}, {WID_LP_EVERY_LOW, "everylow"},
			{WID_LP_ADD_TIME, "addtime"}, {WID_LP_REMOVE_TIME, "removetime"}, {WID_LP_MIRROR, "mirror"},
			{WID_LP_VIEW_BARS, "bars"}, {WID_LP_VIEW_TIMETABLE, "timetable"}, {WID_LP_PAGE_BACK, "pageback"}, {WID_LP_PAGE_ON, "pageon"}, {WID_LP_BOARD, "board"}, {WID_LP_MESSAGES, "messages"},
		};
		for (const auto &[widget, name] : WIDGETS) {
			const NWidgetCore *nwid = this->host.GetWidget<NWidgetCore>(widget);
			if (nwid == nullptr || !IsOnShownPlane(*nwid)) continue;
			const Point at = this->WidgetCentre(widget);
			const std::string text = IsLineField(widget) ? LineFieldText(FieldKind(widget), this->FieldValue(plan, widget)) : this->host.GetWidgetString(widget, nwid->GetString());
			IConsolePrint(CC_INFO, "linewidget,{},{},{},{}x{},{}{},{}", name, at.x, at.y, nwid->current_x, nwid->current_y, nwid->IsDisabled() ? "disabled" : "enabled", nwid->IsLowered() ? ",lowered" : "", text);
		}
		if (!line->freight) this->PrintPeriods(*line);
		PrintLineDay(this->Board(*line), {this->host.left, this->host.top});
		const Rect pages = this->host.GetWidget<NWidgetBase>(WID_LP_PAGES)->GetCurrentRect();
		for (int i = 0; i < static_cast<int>(this->day.pages.size()); i++) {
			const Rect button = LinePageButton(pages, this->day, i);
			IConsolePrint(CC_INFO, "linepage,{},{},{},{},{}", i, this->host.left + (button.left + button.right) / 2, this->host.top + (button.top + button.bottom) / 2, LinePageText(this->day, i), i == this->page ? "shown" : "-");
		}
		this->messages.Print(*line);
		this->diagram.Print(*line, LineListViewOf(this->host, this->list), this->names, {this->host.left, this->host.top});
		const std::string empty = TimetableEmptyText(*line, plan, this->day);
		if (!empty.empty()) IConsolePrint(CC_INFO, "lineempty,times,{}", empty);
		if (line->stops.empty()) IConsolePrint(CC_INFO, "lineempty,stops,{}", GetString(STR_LINE_STOPS_EMPTY));
		for (const LineVehicle &lv : line->vehicles) {
			if (!IsLineMember(*line, lv.vehicle)) continue;
			IConsolePrint(CC_INFO, "linevehicle,{},{}", lv.vehicle, LineVehicleListState(Vehicle::Get(lv.vehicle)));
		}
	}
};

std::unique_ptr<NWidgetBase> MakeLineTitle()
{
	static constexpr std::initializer_list<NWidgetPart> parts = {
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_CLOSEBOX, Colours::Grey),
			NWidget(WWT_PUSHIMGBTN, Colours::Grey, WID_LP_RENAME), SetAspect(WidgetDimensions::ASPECT_RENAME), SetSpriteTip(SPR_RENAME, STR_LINE_RENAME_TOOLTIP),
			NWidget(WWT_PUSHBTN, Colours::Grey, WID_LP_BADGE), SetFill(0, 1), SetToolTip(STR_LINE_COLOUR_TOOLTIP),
			NWidget(WWT_CAPTION, Colours::Grey, WID_LP_CAPTION), SetAlignment({AlignmentH::Start, AlignmentV::Middle}),
			NWidget(WWT_SHADEBOX, Colours::Grey),
			NWidget(WWT_DEFSIZEBOX, Colours::Grey),
			NWidget(WWT_STICKYBOX, Colours::Grey),
		EndContainer(),
	};
	return MakeNWidgets(parts, nullptr);
}

/** A period's column: its name on its ground, over how often it runs and the vehicles that takes. */
template <uint8_t TPeriod>
static std::unique_ptr<NWidgetBase> MakeLinePeriod()
{
	static constexpr std::initializer_list<NWidgetPart> parts = {
		NWidget(NWID_VERTICAL), SetPIP(0, WidgetDimensions::unscaled.vsep_normal, 0),
			NWidget(WWT_EMPTY, Colours::Invalid, WID_LP_PEAK + TPeriod), SetFill(1, 0), SetResize(1, 0), SetToolTip(STR_LINE_PERIOD_TOOLTIP),
			NWidget(NWID_HORIZONTAL),
				NWidget(WWT_PUSHBTN, Colours::Grey, WID_LP_EVERY_PEAK + TPeriod), SetFill(0, 1), SetToolTip(STR_LINE_EVERY_TOOLTIP),
				NWidget(WWT_EMPTY, Colours::Invalid, WID_LP_TAKES_PEAK + TPeriod), SetFill(1, 0), SetResize(1, 0), SetToolTip(STR_LINE_PERIOD_VEHICLES_TOOLTIP),
			EndContainer(),
		EndContainer(),
	};
	return MakeNWidgets(parts, nullptr);
}

std::unique_ptr<NWidgetBase> MakeLinePanel()
{
	static constexpr std::initializer_list<NWidgetPart> parts = {
		NWidget(NWID_HORIZONTAL),
			NWidget(NWID_SELECTION, Colours::Invalid, WID_LP_TAB_SEL),
				NWidget(NWID_HORIZONTAL),
					NWidget(WWT_TEXTBTN, Colours::Grey, WID_LP_TAB_WEEKDAYS), SetStringTip(STR_LINE_DAYS_WEEKDAYS, STR_LINE_DAYS_WEEKDAYS_TOOLTIP),
					NWidget(WWT_TEXTBTN, Colours::Grey, WID_LP_TAB_WEEKEND), SetStringTip(STR_LINE_DAYS_WEEKEND, STR_LINE_DAYS_WEEKEND_TOOLTIP),
					NWidget(WWT_TEXTBTN, Colours::Grey, WID_LP_TAB_FESTIVAL), SetStringTip(STR_LINE_DAYS_FESTIVAL, STR_LINE_DAYS_FESTIVAL_TOOLTIP),
					NWidget(WWT_PANEL, Colours::Grey), SetFill(1, 1), SetResize(1, 0), EndContainer(),
				EndContainer(),
				NWidget(WWT_PANEL, Colours::Grey), SetFill(1, 1), SetResize(1, 0), EndContainer(),
			EndContainer(),
			NWidget(WWT_IMGBTN, Colours::Grey, WID_LP_VIEW_BARS), SetSpriteTip(SPR_LINE_VIEW_BARS, STR_LINE_VIEW_BARS_TOOLTIP),
			NWidget(WWT_IMGBTN, Colours::Grey, WID_LP_VIEW_TIMETABLE), SetSpriteTip(SPR_LINE_VIEW_TIMETABLE, STR_LINE_VIEW_TIMETABLE_TOOLTIP),
		EndContainer(),
		/* How the line leaves beside its periods. Without them the space keeps its size, so a change of plan moves nothing. */
		NWidget(WWT_PANEL, Colours::Grey),
			NWidget(NWID_HORIZONTAL), SetPIP(WidgetDimensions::unscaled.hsep_wide, WidgetDimensions::unscaled.hsep_wide * 2, WidgetDimensions::unscaled.hsep_wide),
				SetPadding(WidgetDimensions::unscaled.vsep_normal, 0, WidgetDimensions::unscaled.vsep_normal, 0),
				NWidget(NWID_VERTICAL), SetPIP(0, WidgetDimensions::unscaled.vsep_normal, 0),
					NWidget(NWID_HORIZONTAL),
						NWidget(WWT_EMPTY, Colours::Invalid, WID_LP_LEAVE_LABEL), SetToolTip(STR_LINE_LEAVE_RIDERS_TOOLTIP),
						NWidget(WWT_DROPDOWN, Colours::Grey, WID_LP_LEAVE), SetFill(1, 0), SetToolTip(STR_LINE_LEAVE_RIDERS_TOOLTIP),
					EndContainer(),
					NWidget(NWID_HORIZONTAL),
						NWidget(WWT_EMPTY, Colours::Invalid, WID_LP_FROM), SetToolTip(STR_LINE_OPENS_TOOLTIP),
						NWidget(WWT_PUSHBTN, Colours::Grey, WID_LP_OPENS), SetToolTip(STR_LINE_OPENS_TOOLTIP),
						NWidget(WWT_TEXT, Colours::Invalid), SetFill(1, 1), SetStringTip(STR_LINE_LEAVE_TO, STR_LINE_CLOSES_TOOLTIP), SetAlignment({AlignmentH::Centre, AlignmentV::Middle}),
						NWidget(WWT_PUSHBTN, Colours::Grey, WID_LP_CLOSES), SetToolTip(STR_LINE_CLOSES_TOOLTIP),
					EndContainer(),
				EndContainer(),
				NWidget(NWID_SELECTION, Colours::Invalid, WID_LP_RIGHT_SEL),
					NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize), SetPIP(0, WidgetDimensions::unscaled.hsep_wide, 0),
						NWidgetFunction(MakeLinePeriod<0>),
						NWidgetFunction(MakeLinePeriod<1>),
						NWidgetFunction(MakeLinePeriod<2>),
					EndContainer(),
					NWidget(NWID_VERTICAL),
						NWidget(NWID_HORIZONTAL),
							NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_LP_ADD_TIME), SetStringTip(STR_LINE_ADD_TIME, STR_LINE_ADD_TIME_TOOLTIP),
							NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_LP_REMOVE_TIME), SetStringTip(STR_LINE_REMOVE_TIME, STR_LINE_REMOVE_TIME_TOOLTIP),
							NWidget(WWT_TEXTBTN, Colours::Grey, WID_LP_MIRROR), SetStringTip(STR_LINE_MIRROR, STR_LINE_MIRROR_TOOLTIP),
							NWidget(NWID_SPACER), SetFill(1, 0), SetResize(1, 0),
						EndContainer(),
						NWidget(NWID_SPACER), SetFill(1, 1), SetResize(1, 0),
					EndContainer(),
					NWidget(NWID_SPACER), SetFill(1, 1), SetResize(1, 0),
				EndContainer(),
			EndContainer(),
		EndContainer(),
		NWidget(NWID_HORIZONTAL_LTR),
			NWidget(WWT_PUSHIMGBTN, Colours::Grey, WID_LP_PAGE_BACK), SetFill(0, 1), SetSpriteTip(SPR_ARROW_LEFT, STR_LINE_PAGE_BACK_TOOLTIP),
			NWidget(WWT_EMPTY, Colours::Invalid, WID_LP_PAGES), SetFill(1, 0), SetResize(1, 0), SetToolTip(STR_LINE_PAGES_TOOLTIP),
			NWidget(WWT_PUSHIMGBTN, Colours::Grey, WID_LP_PAGE_ON), SetFill(0, 1), SetSpriteTip(SPR_ARROW_RIGHT, STR_LINE_PAGE_ON_TOOLTIP),
		EndContainer(),
		NWidget(WWT_PANEL, Colours::Grey, WID_LP_BOARD), SetFill(1, 0), SetResize(1, 0), EndContainer(),
		NWidget(WWT_EMPTY, Colours::Invalid, WID_LP_STRIP), SetFill(1, 0), SetResize(1, 0),
	};
	return MakeNWidgets(parts, nullptr);
}

std::unique_ptr<NWidgetBase> MakeLineFleet()
{
	static constexpr std::initializer_list<NWidgetPart> parts = {
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_PANEL, Colours::Grey), SetFill(0, 1),
				NWidget(NWID_HORIZONTAL),
					NWidget(WWT_EMPTY, Colours::Invalid, WID_LP_COUNT), SetFill(0, 1), SetToolTip(STR_LINE_COUNT_TOOLTIP),
					NWidget(WWT_EMPTY, Colours::Invalid, WID_LP_NEEDS), SetFill(0, 1), SetToolTip(STR_LINE_NEEDS_TOOLTIP),
				EndContainer(),
			EndContainer(),
			/* The pictures of these two go by the line's vehicle type, so its panel sets them. */
			NWidget(WWT_PUSHIMGBTN, Colours::Grey, WID_LP_BUY), SetFill(0, 1), SetToolTip(STR_LINE_BUY_TOOLTIP),
			NWidget(WWT_PUSHIMGBTN, Colours::Grey, WID_LP_REPLACE), SetFill(0, 1), SetToolTip(STR_LINE_REPLACE_TOOLTIP),
		EndContainer(),
	};
	return MakeNWidgets(parts, nullptr);
}

LineListView LineListViewOf(const Window &w, WidgetID list)
{
	const NWidgetCore *nwid = w.GetWidget<NWidgetCore>(list);
	const Rect area = nwid->GetCurrentRect().Shrink(WidgetDimensions::scaled.frametext, WidgetDimensions::scaled.framerect);
	return {area, static_cast<int>(nwid->resize_y), static_cast<int>(w.GetScrollbar(nwid->GetScrollbarIndex())->GetPosition())};
}

std::unique_ptr<LinePanel> NewLinePanel(Window &host, const Line &line, WidgetID list, LineDiagramRows rows)
{
	return std::make_unique<LineTimetablePanel>(host, line.index, list, rows);
}

const Vehicle *LineWindowMember(const Line &line, VehicleID current)
{
	return line.GetOwner() == _local_company ? LineEditMember(line, current) : nullptr;
}

/** The window of a line with no orders to edit: its timetable half over a plain list of its stops. */
struct LineWindow : Window {
	const LineID line_id;
	std::unique_ptr<LinePanel> panel;
	Scrollbar *vscroll;

	LineWindow(WindowDesc &desc, const Line &line) : Window(desc), line_id(line.index)
	{
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_LV_SCROLLBAR);
		this->panel = NewLinePanel(*this, line, WID_LV_STOPS, LineDiagramRows::Stops);
		this->FinishInitNested(this->line_id);
		this->owner = line.GetOwner();
		this->panel->Refresh();
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		const Line *line = Line::GetIfValid(this->line_id);
		if (line == nullptr) {
			this->Close();
			return;
		}
		if (LineWindowMember(*line, VehicleID::Invalid()) != nullptr) {
			ShowLineWindow(this->line_id);
			return;
		}
		this->panel->Refresh();
	}

	void Close([[maybe_unused]] int data = 0) override
	{
		this->panel->Leave();
		this->Window::Close();
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		const std::optional<std::string> text = this->panel->WidgetString(widget);
		return text.has_value() ? *text : this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, const Dimension &padding, Dimension &fill, Dimension &resize) override
	{
		if (widget != WID_LV_STOPS) {
			this->panel->SizeWidget(widget, size, padding, fill, resize);
			return;
		}
		resize.height = LineListRowHeight();
		size.height = 6 * resize.height + padding.height;
	}

	/** The stops in order beside the line's diagram, an end marked at the far side as in the order list. */
	void DrawStops(const Rect &r, const Line &line) const
	{
		DrawLineWell(r);
		const std::vector<DiagramCall> &calls = this->panel->Diagram().Calls();
		const LineListView view = LineListViewOf(*this, WID_LV_STOPS);
		if (calls.empty()) {
			DrawStringMultiLine(view.area, STR_LINE_STOPS_EMPTY, TextColour::Black);
			return;
		}
		const bool rtl = _current_text_dir == TD_RTL;
		const LineStopNames names(line);
		const VehicleType vt = LineVehicleType(line);
		const int number_width = GetStringBoundingBox(GetString(STR_JUST_COMMA, GetParamMaxValue(calls.size(), 2))).width;
		const int text_height = GetCharacterHeight(FontSize::Normal);
		const auto row_text = [&](int row) {
			return view.area.WithY(view.area.top + (row - view.first_row) * view.row_height, view.area.top + (row - view.first_row + 1) * view.row_height - 1)
					.CentreToHeight(text_height).Indent(this->panel->Diagram().Width(line), rtl);
		};
		const int name_indent = number_width + 2 * WidgetDimensions::scaled.hsep_wide;
		for (int row = view.first_row; row < static_cast<int>(calls.size()) && this->vscroll->IsVisible(row); row++) {
			const StationID station = calls[row].station;
			const Rect text = row_text(row);
			DrawString(text.WithWidth(number_width, rtl), GetString(STR_JUST_COMMA, row + 1), LINE_MUTED_TEXT, AlignmentH::End);
			const bool end = DiagramCallIsEnd(line, row, static_cast<int>(calls.size()));
			const std::string end_text = GetString(STR_ORDERS_LINE_END);
			const int end_width = GetStringBoundingBox(end_text).width;
			if (end) DrawString(text.WithWidth(end_width, !rtl), end_text, TextColour::Black);
			DrawString(text.Indent(name_indent, rtl).Indent(end_width + WidgetDimensions::scaled.hsep_wide, !rtl), names.Of(station), LineStopServesType(station, vt) ? TextColour::Black : TextColour::Red);
		}
		if (calls.size() == 1) DrawString(row_text(1).Indent(name_indent, rtl), STR_LINE_STOPS_ONE, LINE_MUTED_TEXT);
		this->panel->Diagram().Draw(line, view);
	}

	void OnPaint() override
	{
		this->panel->Prepare();
		this->vscroll->SetCount(this->panel->Diagram().Calls().size());
		this->DrawWidgets();
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		const Line *line = Line::GetIfValid(this->line_id);
		if (widget == WID_LV_STOPS && line != nullptr) {
			this->DrawStops(r, *line);
		} else {
			this->panel->Draw(r, widget);
		}
	}

	void OnClick(Point pt, WidgetID widget, int) override
	{
		const Line *line = Line::GetIfValid(this->line_id);
		if (widget == WID_LV_STOPS && line != nullptr) {
			this->panel->Diagram().Click(pt, _ctrl_pressed, *line, LineListViewOf(*this, WID_LV_STOPS));
		} else {
			this->panel->Click(pt, widget);
		}
	}

	void OnResize() override { this->vscroll->SetCapacityFromWidget(this, WID_LV_STOPS, WidgetDimensions::scaled.framerect.Vertical()); }
	void OnTimeout() override { this->panel->Timeout(); }
	void OnMouseLoop() override { this->panel->FollowMouse(); }
	bool OnCancelDrag() override { return this->panel->CancelHold(); }
	EventState OnKeyPress(char32_t, uint16_t keycode) override { return keycode == WKC_ESC && this->panel->CancelHold() ? EventState::Handled : EventState::NotHandled; }
	void OnMouseWheel(int wheel, WidgetID widget) override { this->panel->Wheel(wheel, widget); }
	void OnDropdownSelect(WidgetID widget, int index, int) override { this->panel->SelectItem(widget, index); }
	void OnQueryTextFinished(std::optional<std::string> str) override { this->panel->AnswerQuery(str); }
	bool OnTooltip(Point pt, WidgetID widget, TooltipCloseCondition close_cond) override
	{
		const Line *line = Line::GetIfValid(this->line_id);
		if (widget != WID_LV_STOPS || line == nullptr) return this->panel->Tooltip(pt, widget, close_cond);
		std::optional<EncodedString> text = this->panel->Diagram().Tooltip(pt, *line, LineListViewOf(*this, WID_LV_STOPS));
		if (!text.has_value()) return false;
		GuiShowTooltips(this, std::move(*text), close_cond);
		return true;
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_line_widgets = {
	NWidgetFunction(MakeLineTitle),
	NWidgetFunction(MakeLinePanel),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Grey), SetFill(1, 1), SetResize(1, 0), EndContainer(),
		NWidgetFunction(MakeLineFleet),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Grey, WID_LV_STOPS), SetFill(1, 1), SetResize(1, 1), SetToolTip(STR_LINE_DIAGRAM_TOOLTIP), SetScrollbar(WID_LV_SCROLLBAR), EndContainer(),
		NWidget(NWID_VSCROLLBAR, Colours::Grey, WID_LV_SCROLLBAR),
	EndContainer(),
	NWidgetFunction(MakeLineMessages),
};

static WindowDesc _line_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "view_line", 0, 0,
	WindowClass::LineView, WindowClass::None,
	{},
	_nested_line_widgets
);

/** Put @p to where @p from stands, at its size as far as @p to's minimum and resize steps allow, pinned as it was. A bigger one moves up and left until it hangs off the screen no further than @p from did. */
static void TakeWindowPlace(Window &to, const Window &from)
{
	const NWidgetBase &root = *to.nested_root;
	const auto size_for = [](int want, uint smallest, uint step, uint current) {
		const int extra = std::max(0, want - static_cast<int>(smallest));
		const int steps = step == 0 ? 0 : (extra + static_cast<int>(step) / 2) / static_cast<int>(step) * static_cast<int>(step);
		return static_cast<int>(smallest) + steps - static_cast<int>(current);
	};
	const int delta_x = size_for(from.width, root.smallest_x, root.resize_x, root.current_x);
	const int delta_y = size_for(from.height, root.smallest_y, root.resize_y, root.current_y);
	to.SetDirty();
	if (from.flags.Test(WindowFlag::Sticky)) to.flags.Set(WindowFlag::Sticky);
	ResizeWindow(&to, delta_x, delta_y, false, false);
	const int right = std::max(_screen.width, from.left + from.width);
	const int bottom = std::max(GetMainViewBottom(), from.top + from.height);
	to.left = std::min(from.left, std::max(0, right - to.width));
	to.top = std::min(from.top, std::max(GetMainViewTop(), bottom - to.height));
	to.SetDirty();
}

/** Raise the window of @p line that edits through @p member, or with none its timetable half alone, opened in place of the other kind when that one shows. */
static void ShowLineWindowThrough(const Line &line, const Vehicle *member)
{
	const bool whole = member != nullptr;
	if (BringWindowToFrontById(whole ? WindowClass::LineStops : WindowClass::LineView, line.index) != nullptr) return;
	Window *other = FindWindowById(whole ? WindowClass::LineView : WindowClass::LineStops, line.index);
	Window *fresh = whole ? NewLineStopsWindow(line, *member) : new LineWindow(_line_desc, line);
	if (other == nullptr) return;
	TakeWindowPlace(*fresh, *other);
	other->Close();
}

void ShowLineWindow(LineID line_id)
{
	const Line *line = Line::GetIfValid(line_id);
	if (line != nullptr) ShowLineWindowThrough(*line, LineWindowMember(*line, VehicleID::Invalid()));
}

void ShowLineTimetableHalf(const Line &line)
{
	ShowLineWindowThrough(line, nullptr);
}

/** Redraw the line rows of the orders windows and the badges of the vehicle windows, also of vehicles that just left a line. */
static void InvalidateLineButtons()
{
	MarkSignBadgesOld();
	InvalidateWindowClassesData(WindowClass::VehicleOrders, VIWD_MODIFY_ORDERS);
	InvalidateWindowClassesData(WindowClass::VehicleView, VIWD_MODIFY_ORDERS);
	/* Data 0 only makes a timetable window check whether its vehicle joined or left a line. */
	InvalidateWindowClassesData(WindowClass::VehicleTimetable, 0);
}

void InvalidateLineWindows(LineID line)
{
	InvalidateWindowData(WindowClass::LineView, line);
	InvalidateWindowData(WindowClass::LineStops, line);
	InvalidateWindowClassesData(WindowClass::LineList);
	InvalidateLineButtons();
}

void CloseLineWindows(LineID line)
{
	CloseWindowById(WindowClass::LineView, line);
	CloseWindowById(WindowClass::LineStops, line);
	CloseWindowById(WindowClass::LineRename, line);
	ForgetListedLine(line);
	ForgetLineBuyWindows(line);
	InvalidateWindowClassesData(WindowClass::LineList);
	InvalidateLineButtons();
}

/** The panel of the open window on @p line, whichever kind it is. Null with a note on the console when none is open. */
static LineTimetablePanel *FindLinePanel(LineID line)
{
	Window *half = FindWindowById(WindowClass::LineView, line);
	LinePanel *panel = half != nullptr ? static_cast<LineWindow *>(half)->panel.get() : LineStopsPanel(line);
	if (panel == nullptr) {
		IConsolePrint(CC_WARNING, "No window is open on line {}.", line);
		return nullptr;
	}
	/* An unthrottled test runs many ticks between the window's timer calls, so it is brought up to date first. */
	LineTimetablePanel *shown = static_cast<LineTimetablePanel *>(panel);
	shown->rebuild_due = true;
	shown->Prepare();
	return shown;
}

void PrintLineWindowWidgets(LineID line)
{
	LineTimetablePanel *panel = FindLinePanel(line);
	if (panel != nullptr) panel->Print();
}

void DragLineWindow(LineID line, Point from, Point to, bool ctrl)
{
	LineTimetablePanel *panel = FindLinePanel(line);
	if (panel == nullptr) return;
	Window &w = panel->host;
	const Point pt = {from.x - w.left, from.y - w.top};
	const NWidgetCore *nwid = w.nested_root->GetWidgetFromPos(pt.x, pt.y);
	if (nwid == nullptr || nwid->IsDisabled()) {
		IConsolePrint(CC_INFO, "lineclick,{},{},{}", from.x, from.y, nwid == nullptr ? "no widget" : "disabled");
		return;
	}
	IConsolePrint(CC_INFO, "lineclick,{},{},widget {}", from.x, from.y, nwid->GetIndex());
	AutoRestoreBackup ctrl_backup(_ctrl_pressed, ctrl);
	w.OnClick(pt, nwid->GetIndex(), 1);
	panel->MoveHold({to.x - w.left, to.y - w.top});
	panel->EndHold();
}

void WheelLineWindow(LineID line, int turns, std::optional<Point> at)
{
	LineTimetablePanel *panel = FindLinePanel(line);
	if (panel == nullptr) return;
	Window &w = panel->host;
	const NWidgetCore *nwid = at.has_value() ? w.nested_root->GetWidgetFromPos(at->x - w.left, at->y - w.top) : w.GetWidget<NWidgetCore>(WID_LP_BOARD);
	if (nwid == nullptr) return;
	for (int turn = 0; turn < std::abs(turns); turn++) w.OnMouseWheel(turns > 0 ? 1 : -1, nwid->GetIndex());
	panel->PostWheelEdit();
}

void ScrollLineStops(LineID line, int row)
{
	LineTimetablePanel *panel = FindLinePanel(line);
	if (panel == nullptr) return;
	Window &w = panel->host;
	w.GetScrollbar(w.GetWidget<NWidgetCore>(panel->list)->GetScrollbarIndex())->SetPosition(row);
	w.SetDirty();
}

std::string LineBuyCaption(std::string caption, LineID line_id)
{
	const Line *line = Line::GetIfValid(line_id);
	if (line == nullptr) return caption;
	return GetString(STR_LINE_BUY_CAPTION, std::move(caption), PeepLineName(*line));
}

void OnLineVehicleBuilt(const Vehicle *v)
{
	const LineID line_id = LineOfBuildVehicleWindow(v->tile);
	const Line *line = Line::GetIfValid(line_id);
	if (line == nullptr || line->GetOwner() != _local_company || v->owner != _local_company) return;
	/* A buy where a member was sold restores its group from the order backup, which already joined. */
	if (LineOfVehicle(v) == line) return;
	Command<Commands::LineVehicle>::Post(STR_ERROR_LINE_CAN_T_ADD_VEHICLE, line_id, v->index, true);
}

/* The map drawing: each open line's legs in its colour, prepared on the main thread before the viewports draw. */

/** One leg drawn on the map, between two stops' station tiles. */
struct LineMapLeg {
	TileIndex from = INVALID_TILE;
	TileIndex to = INVALID_TILE;
	Colours colour = Colours::DarkBlue;
	bool broken = false;

	bool operator==(const LineMapLeg &other) const = default;
};

static std::vector<LineMapLeg> _line_map_legs;

/**
 * Whether the leg from stop @p from to stop @p to is broken: an end that no longer serves the line's vehicles, or
 * a vehicle of the line lost on its way along it.
 */
static bool IsLineLegBroken(const Line &line, StationID from, StationID to)
{
	const VehicleType vt = LineVehicleType(line);
	if (!LineStopServesType(from, vt) || !LineStopServesType(to, vt)) return true;
	for (const LineVehicle &lv : line.vehicles) {
		const Vehicle *v = Vehicle::GetIfValid(lv.vehicle);
		if (v == nullptr || !IsLineMember(line, lv.vehicle) || !v->vehicle_flags.Test(VehicleFlag::PathfinderLost)) continue;
		if (!v->current_order.IsType(OT_GOTO_STATION)) continue;
		const StationID heading = v->current_order.GetDestination().ToStationID();
		const bool along = (heading == to && v->last_station_visited == from) || (heading == from && v->last_station_visited == to);
		if (along) return true;
	}
	return false;
}

static std::vector<LineMapLeg> BuildLineMapLegs()
{
	std::vector<LineID> open;
	for (const Window *w : Window::Iterate()) {
		if (w->window_class != WindowClass::LineView && w->window_class != WindowClass::LineStops) continue;
		const LineID id = LineID(static_cast<uint16_t>(w->window_number.base()));
		if (Line::IsValidID(id) && std::ranges::find(open, id) == open.end()) open.push_back(id);
	}
	std::vector<LineMapLeg> legs;
	for (LineID id : open) {
		const Line &line = *Line::Get(id);
		std::vector<StationID> path = line.stops;
		if (line.shape == LineShape::Loop && path.size() > 2) path.push_back(path.front());
		const Colours colour = LineColour(line);
		for (size_t i = 1; i < path.size(); i++) {
			const Station *a = Station::GetIfValid(path[i - 1]);
			const Station *b = Station::GetIfValid(path[i]);
			if (a == nullptr || b == nullptr) continue;
			legs.push_back({a->xy, b->xy, colour, IsLineLegBroken(line, path[i - 1], path[i])});
		}
	}
	return legs;
}

void ClearLineMapRoutes()
{
	_line_map_legs.clear();
}

void ViewportPrepareLineRoutes()
{
	std::vector<LineMapLeg> legs = BuildLineMapLegs();
	if (legs == _line_map_legs) return;
	for (const LineMapLeg &leg : _line_map_legs) MarkTileLineDirty(leg.from, leg.to, VMDF_NOT_LANDSCAPE);
	_line_map_legs = std::move(legs);
	for (const LineMapLeg &leg : _line_map_legs) MarkTileLineDirty(leg.from, leg.to, VMDF_NOT_LANDSCAPE);
}

void ViewportDrawLineRoutes(const Viewport *vp, const DrawPixelInfo *dpi)
{
	if (_line_map_legs.empty()) return;
	Blitter *blitter = BlitterFactory::GetCurrentBlitter();
	const auto screen = [&](TileIndex tile) {
		const int x = TileX(tile) * TILE_SIZE + TILE_SIZE / 2;
		const int y = TileY(tile) * TILE_SIZE + TILE_SIZE / 2;
		Point pt = RemapCoords(x, y, 0);
		pt.y -= GetSlopePixelZ(x, y) * ZOOM_BASE;
		return Point{UnScaleByZoom(pt.x, vp->zoom), UnScaleByZoom(pt.y, vp->zoom)};
	};
	/* Broken legs last, so their red shows over a good leg sharing the stops. */
	for (const bool broken : {false, true}) {
		for (const LineMapLeg &leg : _line_map_legs) {
			if (leg.broken != broken) continue;
			const Point from = screen(leg.from);
			const Point to = screen(leg.to);
			if (std::max(from.x, to.x) < dpi->left - 2 || std::min(from.x, to.x) > dpi->left + dpi->width + 2) continue;
			if (std::max(from.y, to.y) < dpi->top - 2 || std::min(from.y, to.y) > dpi->top + dpi->height + 2) continue;
			GfxDrawLine(blitter, dpi, from.x, from.y, to.x, to.y, PC_BLACK, 5);
			/* Dashed as well as red, so a broken leg reads on a red line too. */
			GfxDrawLine(blitter, dpi, from.x, from.y, to.x, to.y, broken ? PC_RED : LinePixelColour(leg.colour), 3, broken ? 3 : 0);
		}
	}
}
