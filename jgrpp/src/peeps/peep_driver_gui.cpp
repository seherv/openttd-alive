/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_driver_gui.cpp Texts and the mark for the drivers of company vehicles, and the window of a vehicle's shifts (DESIGN.md Drivers and company vans, Van windows). */

#include "../stdafx.h"
#include "peep_driver_gui.h"
#include "peep_internal.h"
#include "peep_names.h"
#include "peep_view.h"
#include "../company_base.h"
#include "../gfx_func.h"
#include "../strings_func.h"
#include "../timer/timer.h"
#include "../timer/timer_window.h"
#include "../town.h"
#include "../vehicle_base.h"
#include "../viewport_func.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../zoom_func.h"
#include "../widgets/peep_widget.h"
#include "../table/sprites.h"
#include "../table/strings.h"

#include "../safeguards.h"

std::string PeepDriverDoingText(PeepDriverDoing doing)
{
	switch (doing) {
		case PeepDriverDoing::AtHome: return GetString(STR_DRIVER_DOING_AT_HOME);
		case PeepDriverDoing::Out: return GetString(STR_DRIVER_DOING_OUT);
		case PeepDriverDoing::Away: return GetString(STR_DRIVER_DOING_AWAY);
		case PeepDriverDoing::Stranded: return GetString(STR_DRIVER_DOING_STRANDED);
		case PeepDriverDoing::AwaitsVan: return GetString(STR_DRIVER_DOING_AWAITS_VAN);
		case PeepDriverDoing::InVan: return GetString(STR_DRIVER_DOING_IN_VAN);
		case PeepDriverDoing::OnFoot: return GetString(STR_DRIVER_DOING_ON_FOOT);
		case PeepDriverDoing::OnTheWay: return GetString(STR_DRIVER_DOING_ON_THE_WAY);
		case PeepDriverDoing::GoingHome: return GetString(STR_DRIVER_DOING_GOING_HOME);
		case PeepDriverDoing::AtWork: return GetString(STR_DRIVER_DOING_AT_WORK);
		case PeepDriverDoing::Aboard: return GetString(STR_DRIVER_DOING_ABOARD);
	}
	NOT_REACHED();
}

/** What keeps a late driver who does @p doing. */
static StringID LateString(PeepDriverDoing doing)
{
	switch (doing) {
		case PeepDriverDoing::AtHome: return STR_DRIVER_DELAY_LATE_AT_HOME;
		case PeepDriverDoing::Away: return STR_DRIVER_DELAY_LATE_AWAY;
		case PeepDriverDoing::Stranded: return STR_DRIVER_DELAY_LATE_STRANDED;
		case PeepDriverDoing::Aboard: return STR_DRIVER_DELAY_LATE_ABOARD;
		default: return STR_DRIVER_DELAY_LATE_OUT;
	}
}

/** The words for @p delay of a driver who does @p doing, with the clock time @p hhmm where it has one. */
static std::string DelayText(PeepDriverDelay delay, PeepDriverDoing doing, uint64_t hhmm)
{
	switch (delay) {
		case PeepDriverDelay::NextShift: return GetString(STR_DRIVER_DELAY_NEXT_SHIFT, hhmm);
		case PeepDriverDelay::Late: return GetString(LateString(doing));
		case PeepDriverDelay::OnTheWay: return GetString(STR_DRIVER_DELAY_ON_THE_WAY);
		case PeepDriverDelay::OnFoot: return GetString(STR_DRIVER_DELAY_ON_FOOT, hhmm);
		case PeepDriverDelay::WalksIn: return GetString(STR_DRIVER_DELAY_WALKS_IN, hhmm);
		case PeepDriverDelay::Boarding: return GetString(STR_DRIVER_DELAY_BOARDING);
		case PeepDriverDelay::VanPlanned: return GetString(STR_DRIVER_DELAY_VAN_LEAVES, hhmm);
		case PeepDriverDelay::VanOut: return GetString(STR_DRIVER_DELAY_VAN_DUE, hhmm);
		case PeepDriverDelay::VanLate: return GetString(STR_DRIVER_DELAY_VAN_LATE);
	}
	NOT_REACHED();
}

std::string PeepDriverDelayText(const PeepCrewWait &wait)
{
	return DelayText(wait.delay, wait.doing, PeepClockHHMM(wait.due));
}

std::vector<std::string> PeepDriverDelayTexts()
{
	const uint64_t widest = GetParamMaxValue(2359);
	std::vector<std::string> texts;
	for (const PeepDriverDelay delay : {PeepDriverDelay::NextShift, PeepDriverDelay::OnTheWay, PeepDriverDelay::OnFoot, PeepDriverDelay::WalksIn, PeepDriverDelay::Boarding,
			PeepDriverDelay::VanPlanned, PeepDriverDelay::VanOut, PeepDriverDelay::VanLate}) {
		texts.push_back(DelayText(delay, PeepDriverDoing::AtHome, widest));
	}
	for (const PeepDriverDoing doing : {PeepDriverDoing::AtHome, PeepDriverDoing::Out, PeepDriverDoing::Away, PeepDriverDoing::Stranded, PeepDriverDoing::Aboard}) {
		texts.push_back(DelayText(PeepDriverDelay::Late, doing, widest));
	}
	return texts;
}

bool PeepDriverDelayed(const PeepCrewWait &wait)
{
	if (wait.state != PeepCrewWaitState::Due) return false;
	return wait.late || wait.delay == PeepDriverDelay::WalksIn || wait.delay == PeepDriverDelay::VanLate;
}

static constexpr SpriteID DRIVER_MARK = SPR_WALKERS_BASE + to_underlying(Direction::S) * 4;

/** The driver mark's zoom, one step closer than the interface's, since the walker is a few pixels drawn for the map. */
static ZoomLevel DriverMarkZoom()
{
	return static_cast<ZoomLevel>(std::max<int>(to_underlying(ZoomLevel::Min), to_underlying(_gui_zoom) - 1));
}

/** The driver mark's drawn size. @p offset receives where its box starts from the point it is drawn at. */
static Dimension DriverMarkBox(Point &offset)
{
	const Dimension size = GetSpriteSize(DRIVER_MARK, &offset, DriverMarkZoom());
	return {size.width - offset.x, size.height - offset.y};
}

Dimension DriverMarkSize()
{
	Point offset;
	return DriverMarkBox(offset);
}

void DrawDriverMark(const Rect &r, PaletteID palette)
{
	Point offset;
	const Dimension box = DriverMarkBox(offset);
	const int left = CentreBounds(r.left, r.right, box.width);
	const int top = CentreBounds(r.top, r.bottom, box.height);
	DrawSprite(DRIVER_MARK, palette, left - offset.x, top - offset.y, nullptr, DriverMarkZoom());
}

PaletteID DriverMarkPalette(Owner owner)
{
	return SPR_2CCMAP_BASE + Company::Get(owner)->livery[LiveryScheme::Default].GetRecolourOffset();
}

/** One shift as its row shows it. */
struct DriverRow {
	uint32_t driver = PEEP_NONE;
	TileIndex home = INVALID_TILE;
	std::string time;
	std::string name;
	std::string town;
	std::string doing;
	bool under_way = false;
	bool late = false; ///< The shift is under way and the vehicle lacks its driver.
};

/** What the driver of @p shift on @p v does now, with the vehicle they drive when it is another. */
static std::string DoingText(const Vehicle *v, const PeepVehicleShift &shift)
{
	const ScaledTickCounter now = _scaled_tick_counter;
	const PeepDriverDoing doing = PeepDriverDoingNow(shift.driver);
	/* A roster day runs past midnight, so a rest day can still hold a shift of today's date. */
	const bool works_today = shift.start / PEEP_TICKS_PER_DAY <= now / PEEP_TICKS_PER_DAY;
	if (doing == PeepDriverDoing::AtHome && !works_today && PeepRestsAt(shift.driver, now)) return GetString(STR_DRIVER_DOING_OFF_TODAY);
	if (doing != PeepDriverDoing::Aboard) return PeepDriverDoingText(doing);
	const VehicleID aboard = _peep_world.driver_aboard.find(shift.driver)->second;
	return aboard == v->index ? PeepDriverDoingText(doing) : GetString(STR_DRIVER_DOING_DRIVING, aboard);
}

static DriverRow RowOf(const Vehicle *v, const PeepVehicleShift &shift)
{
	const ScaledTickCounter now = _scaled_tick_counter;
	DriverRow row;
	row.under_way = shift.start <= now;
	row.time = shift.end <= now ? GetString(STR_DRIVERS_UNTIL_RELIEVED) : GetString(STR_DRIVERS_TIME, PeepClockHHMM(shift.start), PeepClockHHMM(shift.end));
	if (shift.driver == PEEP_NONE) {
		row.name = GetString(STR_DRIVERS_NOBODY);
		row.late = row.under_way;
		return row;
	}
	const Peep &peep = _peep_world.peeps[shift.driver];
	const PeepDriverDoing doing = PeepDriverDoingNow(shift.driver);
	row.driver = shift.driver;
	row.home = peep.home;
	row.name = PeepName(shift.driver);
	if (const TownID town = PeepHomeTown(peep); Town::IsValidID(town)) row.town = GetString(STR_TOWN_NAME, town);
	row.doing = DoingText(v, shift);
	const PeepCrewView crew = GetPeepCrewView(v);
	row.late = row.under_way && crew.aboard < crew.need && doing != PeepDriverDoing::Aboard && doing != PeepDriverDoing::AtWork;
	return row;
}

/** A vehicle's shifts for a day: when, who drives, where they live and what they do now. */
struct PeepDriversWindow : Window {
	Scrollbar *vscroll = nullptr;
	std::vector<DriverRow> rows;
	int time_width = 0;
	int doing_width = 0;
	static constexpr int NAMES_WIDTH = 275; ///< Least width of the driver and town columns together, unscaled.

	PeepDriversWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_PDR_SCROLLBAR);
		this->FinishInitNested(window_number);
		this->owner = Vehicle::Get(window_number)->owner;
		this->Rebuild();
	}

	void Rebuild()
	{
		const Vehicle *v = Vehicle::GetIfValid(static_cast<VehicleID>(this->window_number));
		this->rows.clear();
		if (v == nullptr) return;
		for (const PeepVehicleShift &shift : PeepVehicleShifts(v)) this->rows.push_back(RowOf(v, shift));
		this->vscroll->SetCount(this->rows.size());
		this->SetDirty();
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_PDR_CAPTION) return GetString(STR_DRIVERS_CAPTION, static_cast<VehicleID>(this->window_number));
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (widget != WID_PDR_LIST) return;
		const uint64_t widest = GetParamMaxValue(2359);
		const std::string time = GetString(STR_DRIVERS_TIME, widest, widest);
		this->time_width = std::max(GetStringBoundingBox(time).width, GetStringBoundingBox(STR_DRIVERS_UNTIL_RELIEVED).width);
		this->doing_width = 0;
		for (const StringID doing : {STR_DRIVER_DOING_AT_HOME, STR_DRIVER_DOING_OFF_TODAY, STR_DRIVER_DOING_OUT, STR_DRIVER_DOING_AWAY, STR_DRIVER_DOING_STRANDED, STR_DRIVER_DOING_AWAITS_VAN,
				STR_DRIVER_DOING_IN_VAN, STR_DRIVER_DOING_ON_FOOT, STR_DRIVER_DOING_ON_THE_WAY, STR_DRIVER_DOING_GOING_HOME, STR_DRIVER_DOING_AT_WORK, STR_DRIVER_DOING_ABOARD}) {
			this->doing_width = std::max<int>(this->doing_width, GetStringBoundingBox(doing).width);
		}
		const std::string driving = GetString(STR_DRIVER_DOING_DRIVING, static_cast<VehicleID>(this->window_number));
		this->doing_width = std::max<int>(this->doing_width, GetStringBoundingBox(driving).width);
		resize.height = GetCharacterHeight(FontSize::Normal);
		size.height = 6 * resize.height + padding.height;
		size.width = std::max<uint>(size.width, TimeOffset() + this->time_width + this->doing_width + 3 * WidgetDimensions::scaled.hsep_wide + ScaleGUITrad(NAMES_WIDTH) + padding.width);
	}

	/** Where the time column starts: past the arrow that marks the shift under way. */
	static int TimeOffset()
	{
		return GetSpriteSize(SPR_ARROW_RIGHT).width + 2 * WidgetDimensions::scaled.hsep_normal;
	}

	void DrawRow(const Rect &line, const DriverRow &row) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		const int gap = WidgetDimensions::scaled.hsep_wide;
		const SpriteID arrow = rtl ? SPR_ARROW_LEFT : SPR_ARROW_RIGHT;
		if (row.under_way) DrawSprite(arrow, PAL_NONE, line.WithWidth(GetSpriteSize(arrow).width, rtl).left, CentreBounds(line.top, line.bottom, GetSpriteSize(arrow).height));
		const TextColour colour = row.under_way ? TextColour::White : TextColour::Black;
		const TextColour state_colour = row.late ? TextColour::Orange : colour;
		const Rect time = line.Indent(TimeOffset(), rtl).WithWidth(this->time_width, rtl);
		const Rect rest = line.Indent(TimeOffset() + this->time_width + gap, rtl);
		/* A wider window gives the last column its share, since the vehicle named there can have a long name. */
		const int widened = std::max(0, rest.Width() - this->doing_width - 2 * gap - ScaleGUITrad(NAMES_WIDTH));
		const int doing_width = this->doing_width + widened / 3;
		const Rect doing = rest.WithWidth(doing_width, !rtl);
		const Rect who = rest.Indent(doing_width + gap, !rtl);
		/* A name with both surnames runs longer than a town's. */
		const int name_width = (who.Width() - gap) * 3 / 5;
		DrawString(time, row.time, colour);
		DrawString(who.WithWidth(name_width, rtl), row.name, row.driver == PEEP_NONE ? state_colour : colour);
		DrawString(who.Indent(name_width + gap, rtl), row.town, colour);
		DrawString(doing, row.doing, state_colour);
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_PDR_LIST) return;
		Rect line = r.Shrink(WidgetDimensions::scaled.framerect).WithHeight(GetCharacterHeight(FontSize::Normal));
		if (this->rows.empty()) {
			const Vehicle *v = Vehicle::GetIfValid(static_cast<VehicleID>(this->window_number));
			const bool stopped = v != nullptr && v->vehstatus.Test(VehState::Stopped);
			DrawString(line, stopped ? STR_DRIVERS_NONE_STOPPED : STR_DRIVERS_NONE, TextColour::Black);
			return;
		}
		auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->rows);
		for (auto it = first; it != last; ++it) {
			this->DrawRow(line, *it);
			line = line.Translate(0, line.Height());
		}
	}

	void OnClick(Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		if (widget != WID_PDR_LIST) return;
		const auto it = this->vscroll->GetScrolledItemFromWidget(this->rows, pt.y, this, WID_PDR_LIST, WidgetDimensions::scaled.framerect.top, GetCharacterHeight(FontSize::Normal));
		if (it == this->rows.end() || it->driver == PEEP_NONE) return;
		if (!_ctrl_pressed) {
			ShowPeepWindow(it->driver);
			return;
		}
		if (it->home != INVALID_TILE) ScrollMainWindowToTile(it->home);
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_PDR_LIST, WidgetDimensions::scaled.framerect.Vertical());
	}

	const IntervalTimer<TimerWindow> rebuild_interval = {TimeType::Milliseconds(1000), [this](auto) {
		this->Rebuild();
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_peep_drivers_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Grey),
		NWidget(WWT_CAPTION, Colours::Grey, WID_PDR_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Grey),
		NWidget(WWT_DEFSIZEBOX, Colours::Grey),
		NWidget(WWT_STICKYBOX, Colours::Grey),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Grey, WID_PDR_LIST), SetFill(1, 1), SetResize(1, 1), SetScrollbar(WID_PDR_SCROLLBAR), SetToolTip(STR_DRIVERS_LIST_TOOLTIP), EndContainer(),
		NWidget(NWID_VERTICAL),
			NWidget(NWID_VSCROLLBAR, Colours::Grey, WID_PDR_SCROLLBAR),
			NWidget(WWT_RESIZEBOX, Colours::Grey),
		EndContainer(),
	EndContainer(),
};

static WindowDesc _peep_drivers_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "vehicle_drivers", 0, 0,
	WindowClass::PeepDrivers, WindowClass::VehicleView,
	{},
	_nested_peep_drivers_widgets
);

void ShowPeepDriversWindow(const Vehicle *v)
{
	AllocateWindowDescFront<PeepDriversWindow>(_peep_drivers_desc, v->index);
}
