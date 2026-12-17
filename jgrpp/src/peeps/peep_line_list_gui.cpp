/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_list_gui.cpp The list of a company's lines (docs/design/line-names.md The Lines list). */

#include "../stdafx.h"
#include "peep_line_list_gui.h"
#include "peep_line.h"
#include "peep_line_badge.h"
#include "peep_line_cmd.h"
#include "peep_line_gui.h"
#include "peep_line_name.h"
#include "../command_func.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../console_func.h"
#include "../core/geometry_func.hpp"
#include "../dropdown_func.h"
#include "../gfx_func.h"
#include "../hotkeys.h"
#include "../palette_func.h"
#include "../querystring_gui.h"
#include "../station_base.h"
#include "../string_func.h"
#include "../stringfilter_type.h"
#include "../strings_func.h"
#include "../textbuf_gui.h"
#include "../timer/timer.h"
#include "../timer/timer_window.h"
#include "../town.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../zoom_func.h"
#include "../widgets/peep_line_widget.h"
#include "../table/strings.h"

#include <map>
#include <set>

#include "../safeguards.h"

/** Most lines a list starts with all its towns open. */
static constexpr size_t LIST_OPEN_LINES = 15;

enum class LineListOrder : uint8_t {
	Town,   ///< Under their town, which folds.
	Letter, ///< One list by code.
};

/** How a player left one list. */
struct LineListState {
	LineListOrder order;
	bool towns_open;           ///< Whether a town the player never turned stands open.
	std::set<TownID> turned{}; ///< The towns that stand the other way.

	bool IsOpen(TownID town) const { return this->towns_open != this->turned.contains(town); }

	void Turn(TownID town)
	{
		if (this->turned.erase(town) == 0) this->turned.insert(town);
	}

	void TurnAll(bool open)
	{
		this->towns_open = open;
		this->turned.clear();
	}
};
static std::map<WindowNumber, LineListState> _line_list_states;

/** A line, or the town over its lines with what they add up to. */
struct LineListRow {
	TownID town = TownID::Invalid();
	LineID line = LineID::Invalid(); ///< Invalid on a town's row.
	uint lines = 1;
	uint vehicles = 0;
	std::optional<uint> needed{}; ///< Unset on a town's row and before a line's first rides.
	uint missing = 0;

	bool IsTown() const { return this->line == LineID::Invalid(); }
};

static WindowNumber LineListNumber(CompanyID company, VehicleType vt)
{
	return company.base() * 4 + to_underlying(vt);
}

static std::string TownRowName(TownID town)
{
	return Town::IsValidID(town) ? GetString(STR_TOWN_NAME, town) : GetString(STR_LINE_LIST_NO_TOWN);
}

std::string LineRowName(const Line &line)
{
	return line.IsRail() ? PeepLineName(line) : LineRouteWords(line);
}

int FoldButtonSize()
{
	return ScaleGUITrad(7) | 1;
}

void DrawFoldButton(const Rect &button, Colours colour, bool open)
{
	DrawFrameRect(button, colour, {});
	const int stroke = WidgetDimensions::scaled.bevel.left;
	const Rect sign = button.Shrink(ScaleGUITrad(2));
	GfxFillRect(sign.CentreToHeight(stroke), PC_BLACK);
	if (open) return;
	const int middle = (sign.left + sign.right - stroke + 1) / 2;
	GfxFillRect(middle, sign.top, middle + stroke - 1, sign.bottom, PC_BLACK);
}

/** A company's lines of one vehicle type. */
struct LineListWindow : Window {
	static constexpr uint MAX_FIND_CHARS = 64;
	static constexpr uint LIST_ROWS = 15;

	CompanyID company = CompanyID::Invalid();
	VehicleType vt = VehicleType::Invalid;
	LineID selected = LineID::Invalid();
	std::pair<LineID, GroupID> query_line{LineID::Invalid(), GroupID::Invalid()}; ///< The line the open delete query names.
	Scrollbar *scroll = nullptr;
	/* Ids, not pointers: a line freed in the game loop stays listed until the next paint makes the rows again. */
	std::vector<LineListRow> rows;
	bool rows_old = true;
	bool any_line = false; ///< Whether the list has a line before finding and filtering.
	Dimension badge_size{}; ///< Of the widest badge of all the list's lines, so folding and finding move no column.
	bool short_only = false;
	QueryString find_box{MAX_FIND_CHARS * MAX_CHAR_LENGTH, MAX_FIND_CHARS};
	StringFilter find{};

	LineListWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->company = CompanyID(static_cast<uint8_t>(number.base() / 4));
		this->vt = static_cast<VehicleType>(number.base() % 4);
		if (!_line_list_states.contains(number)) {
			const LineListOrder order = this->vt == VehicleType::Train ? LineListOrder::Letter : LineListOrder::Town;
			_line_list_states.emplace(number, LineListState{order, this->ListedLines().size() <= LIST_OPEN_LINES});
		}
		this->CreateNestedTree();
		this->scroll = this->GetScrollbar(WID_LL_SCROLLBAR);
		this->querystrings[WID_LL_FIND] = &this->find_box;
		this->find_box.cancel_button = QueryString::ACTION_CLEAR;
		this->FinishInitNested(number);
		this->owner = this->company;
		this->MakeRows();
	}

	LineListState &State() const
	{
		return _line_list_states.at(this->window_number);
	}

	bool IsFiltered() const
	{
		return this->short_only || !this->find.IsEmpty();
	}

	/** Line @p id if it still is one of this list's lines. */
	const Line *ListedLine(LineID id) const
	{
		const Line *line = Line::GetIfValid(id);
		if (line == nullptr || line->GetOwner() != this->company || LineVehicleType(*line) != this->vt) return nullptr;
		return line;
	}

	/** The list's lines by code, the route lines first. */
	std::vector<const Line *> ListedLines() const
	{
		std::vector<const Line *> lines;
		for (const Line *line : Line::Iterate()) {
			if (this->ListedLine(line->index) != nullptr) lines.push_back(line);
		}
		std::ranges::sort(lines, {}, [](const Line *line) { return std::tuple{line->IsRail(), line->letters, line->number, line->index}; });
		return lines;
	}

	/** Whether the typed words are all in @p line's code, name, town or stops. */
	bool IsFound(const Line &line)
	{
		if (this->find.IsEmpty()) return true;
		this->find.ResetState();
		this->find.AddLine(PeepLineName(line));
		if (!line.IsRail()) this->find.AddLine(line.letters + std::to_string(line.number));
		this->find.AddLine(line.letters);
		this->find.AddLine(TownRowName(line.home));
		for (const StationID stop : LineTypedStops(line)) {
			if (this->find.GetState()) return true;
			if (Station::IsValidID(stop)) this->find.AddLine(GetString(STR_STATION_NAME, stop));
		}
		return this->find.GetState();
	}

	void MakeRows()
	{
		this->rows_old = false;
		const std::vector<const Line *> lines = this->ListedLines();
		this->any_line = !lines.empty();
		this->badge_size = {};
		for (const Line *line : lines) this->badge_size = maxdim(this->badge_size, LineBadgeSize(LineBadgeOf(*line)));

		std::vector<LineListRow> found;
		for (const Line *line : lines) {
			if (!this->IsFound(*line)) continue;
			LineListRow row{.town = line->home, .line = line->index, .vehicles = LineMemberCount(*line), .needed = LineVehiclesNeeded(*line)};
			row.missing = row.needed.has_value() && *row.needed > row.vehicles ? *row.needed - row.vehicles : 0;
			if (!this->short_only || row.missing > 0) found.push_back(row);
		}
		this->rows = this->State().order == LineListOrder::Town ? this->UnderTowns(found) : std::move(found);

		this->scroll->SetCount(this->rows.size());
		if (std::ranges::find(this->rows, this->selected, &LineListRow::line) == this->rows.end()) this->selected = LineID::Invalid();
		this->SetWidgetDisabledState(WID_LL_DELETE, this->company != _local_company || this->selected == LineID::Invalid());
	}

	/** @p lines under a row for each town, by name, those whose town is gone last. A folded town hides its lines. */
	std::vector<LineListRow> UnderTowns(const std::vector<LineListRow> &lines) const
	{
		std::map<TownID, std::vector<LineListRow>> by_town;
		for (const LineListRow &line : lines) by_town[line.town].push_back(line);
		std::vector<std::pair<std::string, TownID>> towns;
		for (const auto &[town, _] : by_town) towns.emplace_back(TownRowName(town), town);
		std::ranges::sort(towns, [](const auto &a, const auto &b) {
			if ((a.second == TownID::Invalid()) != (b.second == TownID::Invalid())) return b.second == TownID::Invalid();
			const int order = StrNaturalCompare(a.first, b.first);
			return order != 0 ? order < 0 : a.second < b.second;
		});

		std::vector<LineListRow> rows;
		for (const auto &[_, town] : towns) {
			const std::vector<LineListRow> &its_lines = by_town.at(town);
			LineListRow &header = rows.emplace_back(LineListRow{.town = town, .lines = static_cast<uint>(its_lines.size())});
			for (const LineListRow &line : its_lines) {
				header.vehicles += line.vehicles;
				header.missing += line.missing;
			}
			if (this->IsFiltered() || this->State().IsOpen(town)) rows.insert(rows.end(), its_lines.begin(), its_lines.end());
		}
		return rows;
	}

	void MarkRowsOld()
	{
		this->rows_old = true;
		this->SetDirty();
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		if (!Company::IsValidID(this->company)) {
			this->Close();
			return;
		}
		this->MarkRowsOld();
	}

	void OnPaint() override
	{
		if (this->rows_old) this->MakeRows();
		this->DrawWidgets();
	}

	static StringID OrderText(LineListOrder order)
	{
		return order == LineListOrder::Town ? STR_LINE_LIST_BY_TOWN : STR_LINE_LIST_BY_LETTER;
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		static constexpr StringID CAPTIONS[] = {STR_LINE_LIST_CAPTION_TRAIN, STR_LINE_LIST_CAPTION_ROAD, STR_LINE_LIST_CAPTION_SHIP, STR_LINE_LIST_CAPTION_AIRCRAFT};
		if (widget == WID_LL_CAPTION) return GetString(CAPTIONS[to_underlying(this->vt)], this->company);
		if (widget == WID_LL_ORDER) return GetString(OrderText(this->State().order));
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, const Dimension &padding, Dimension &fill, Dimension &resize) override
	{
		if (widget == WID_LL_ORDER) {
			Dimension text = maxdim(GetStringBoundingBox(OrderText(LineListOrder::Town)), GetStringBoundingBox(OrderText(LineListOrder::Letter)));
			text.width += padding.width;
			text.height += padding.height;
			size = maxdim(size, text);
			return;
		}
		if (widget != WID_LL_LIST) return;
		const int row = GetCharacterHeight(FontSize::Normal) + ScaleGUITrad(2);
		resize.height = row;
		fill.height = row;
		size.height = LIST_ROWS * row + WidgetDimensions::scaled.framerect.Vertical();
	}

	void OnResize() override
	{
		this->scroll->SetCapacityFromWidget(this, WID_LL_LIST, WidgetDimensions::scaled.framerect.Vertical());
	}

	int RowHeight() const
	{
		return this->GetWidget<NWidgetBase>(WID_LL_LIST)->resize_y;
	}

	/** What an empty list says: how to make the first line, or that the filter leaves none. */
	StringID EmptyText() const
	{
		return this->any_line ? STR_LINE_LIST_NONE_FIT : STR_LINE_LIST_EMPTY_TRAIN + to_underlying(this->vt);
	}

	/** "2 trams" of a line, or of a road town with lines of several kinds "19 vehicles". */
	std::string VehiclesText(const LineListRow &row) const
	{
		const Line *line = this->ListedLine(row.line);
		if (line != nullptr) return GetString(STR_LINE_COUNT, row.vehicles, LineNounText(LineNounOf(*line), row.vehicles != 1));
		if (this->vt == VehicleType::Road) return GetString(STR_LINE_LIST_VEHICLES, row.vehicles);
		const LineNoun noun = this->vt == VehicleType::Train ? LineNoun::Train : this->vt == VehicleType::Ship ? LineNoun::Ship : LineNoun::Aircraft;
		return GetString(STR_LINE_COUNT, row.vehicles, LineNounText(noun, row.vehicles != 1));
	}

	static std::string NeedsText(const LineListRow &row)
	{
		if (row.IsTown()) return row.missing > 0 ? GetString(STR_LINE_LIST_SHORT, row.missing) : std::string{};
		if (!row.needed.has_value()) return {};
		return GetString(row.missing > 0 ? STR_LINE_NEEDS_SHORT : STR_LINE_NEEDS, *row.needed);
	}

	/** The columns at a row's end, as wide as the widest text each can hold. */
	struct Columns {
		Rect lines;
		Rect vehicles;
		Rect needs;
		Rect name; ///< What is left before them.
	};

	Columns ColumnsOf(const Rect &row) const
	{
		static constexpr uint WIDEST_COUNT = 999;
		const bool rtl = _current_text_dir == TD_RTL;
		const auto width = [](const std::string &text) { return static_cast<int>(GetStringBoundingBox(text).width); };
		int vehicles = width(GetString(STR_LINE_LIST_VEHICLES, WIDEST_COUNT));
		for (uint8_t noun = 0; noun <= to_underlying(LineNoun::Aircraft); noun++) {
			vehicles = std::max(vehicles, width(GetString(STR_LINE_COUNT, WIDEST_COUNT, LineNounText(static_cast<LineNoun>(noun), true))));
		}
		const int needs = std::max(width(GetString(STR_LINE_NEEDS, WIDEST_COUNT)), width(GetString(STR_LINE_LIST_SHORT, WIDEST_COUNT)));
		const int lines = width(GetString(STR_LINE_LIST_LINES, WIDEST_COUNT));
		const int gap = WidgetDimensions::scaled.hsep_wide;

		Columns columns;
		columns.needs = row.WithWidth(needs, !rtl);
		const Rect before_needs = row.Indent(needs + gap, !rtl);
		columns.vehicles = before_needs.WithWidth(vehicles, !rtl);
		const Rect before_vehicles = before_needs.Indent(vehicles + gap, !rtl);
		columns.lines = before_vehicles.WithWidth(lines, !rtl);
		columns.name = before_vehicles;
		return columns;
	}

	void DrawTownRow(const Rect &strip, const LineListRow &row, int indent) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		GfxFillRect(strip.Shrink(0, 0, 0, WidgetDimensions::scaled.bevel.bottom), GetColourGradient(Colours::Grey, Shade::Normal));
		const int button = FoldButtonSize();
		if (!this->IsFiltered()) DrawFoldButton(strip.Indent((indent - button) / 2, rtl).WithWidth(button, rtl).CentreToHeight(button), Colours::Grey, this->State().IsOpen(row.town));
		const Rect text = strip.CentreToHeight(GetCharacterHeight(FontSize::Normal)).Shrink(WidgetDimensions::scaled.hsep_normal, 0);
		const Columns columns = this->ColumnsOf(text);
		const Rect name = columns.name.Indent(columns.lines.Width() + WidgetDimensions::scaled.hsep_wide, !rtl);
		DrawString(name.Indent(indent - WidgetDimensions::scaled.hsep_normal, rtl), TownRowName(row.town), TextColour::White);
		DrawString(columns.lines, GetString(STR_LINE_LIST_LINES, row.lines), TextColour::Black, AlignmentH::End);
		DrawString(columns.vehicles, this->VehiclesText(row), TextColour::Black, AlignmentH::End);
		DrawString(columns.needs, NeedsText(row), TextColour::Black, AlignmentH::End);
	}

	void DrawLineRow(const Rect &strip, const LineListRow &row, const Line &line, int indent) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		const int gap = WidgetDimensions::scaled.hsep_normal;
		const Rect body = strip.Indent(indent, rtl);
		DrawLineBadge(body.WithWidth(this->badge_size.width, rtl).CentreToHeight(this->badge_size.height), LineBadgeOf(line));
		const Rect text = body.CentreToHeight(GetCharacterHeight(FontSize::Normal)).Indent(gap, !rtl);
		const Columns columns = this->ColumnsOf(text);
		DrawString(columns.vehicles, this->VehiclesText(row), TextColour::Black, AlignmentH::End);
		DrawString(columns.needs, NeedsText(row), TextColour::Black, AlignmentH::End);

		const Rect name = columns.name.Indent(this->badge_size.width + WidgetDimensions::scaled.hsep_wide, rtl);
		DrawString(name, LineRowName(line), line.index == this->selected ? TextColour::White : TextColour::Black);
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_LL_LIST) return;
		const Rect area = r.Shrink(WidgetDimensions::scaled.framerect);
		if (this->rows.empty()) {
			DrawStringMultiLine(area, this->EmptyText(), TextColour::Black);
			return;
		}
		const bool by_town = this->State().order == LineListOrder::Town;
		const int indent = by_town ? FoldButtonSize() + 2 * WidgetDimensions::scaled.hsep_normal : WidgetDimensions::scaled.hsep_normal;
		const int row_height = this->RowHeight();
		Rect strip = area.WithHeight(row_height);
		const auto [first, last] = this->scroll->GetVisibleRangeIterators(this->rows);
		for (auto row = first; row != last; ++row) {
			const Line *line = this->ListedLine(row->line);
			if (row->IsTown()) {
				this->DrawTownRow(strip, *row, indent);
			} else if (line != nullptr) {
				this->DrawLineRow(strip, *row, *line, indent);
			}
			strip = strip.Translate(0, row_height);
		}
	}

	static void DeleteLineCallback(Window *win, bool confirmed)
	{
		LineListWindow *w = static_cast<LineListWindow *>(win);
		const auto [id, group] = std::exchange(w->query_line, {LineID::Invalid(), GroupID::Invalid()});
		const Line *line = w->ListedLine(id);
		/* The group check catches a line deleted and its id reused while the query was open. */
		if (!confirmed || line == nullptr || line->group != group) return;
		Command<Commands::DeleteLine>::Post(STR_ERROR_LINE_CAN_T_DELETE, id);
	}

	void ClickRow(const LineListRow &row)
	{
		if (row.IsTown()) {
			if (this->IsFiltered()) return;
			LineListState &state = this->State();
			if (_ctrl_pressed) {
				state.TurnAll(!state.IsOpen(row.town));
			} else {
				state.Turn(row.town);
			}
			this->MarkRowsOld();
			return;
		}
		if (this->ListedLine(row.line) == nullptr) return;
		this->selected = row.line;
		this->MarkRowsOld();
		ShowLineWindow(this->selected);
	}

	void OnClick(Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_LL_LIST: {
				const auto row = this->scroll->GetScrolledItemFromWidget(this->rows, pt.y, this, WID_LL_LIST, WidgetDimensions::scaled.framerect.top, this->RowHeight());
				if (row != this->rows.end()) this->ClickRow(LineListRow{*row});
				break;
			}
			case WID_LL_ORDER: {
				static constexpr StringID ORDERS[] = {STR_LINE_LIST_BY_TOWN, STR_LINE_LIST_BY_LETTER};
				ShowDropDownMenu(this, ORDERS, to_underlying(this->State().order), WID_LL_ORDER, 0, 0);
				break;
			}
			case WID_LL_SHORT:
				this->short_only = !this->short_only;
				this->SetWidgetLoweredState(WID_LL_SHORT, this->short_only);
				this->MarkRowsOld();
				break;
			case WID_LL_DELETE: {
				const Line *line = this->ListedLine(this->selected);
				if (line == nullptr) break;
				this->query_line = {line->index, line->group};
				ShowQuery(GetEncodedString(STR_LINE_DELETE_CAPTION), GetEncodedString(STR_LINE_DELETE_QUERY, PeepLineName(*line)), this, DeleteLineCallback);
				break;
			}
			default:
				break;
		}
	}

	void OnDropdownSelect(WidgetID widget, int index, int) override
	{
		if (widget != WID_LL_ORDER) return;
		this->State().order = static_cast<LineListOrder>(index);
		this->MarkRowsOld();
	}

	void OnEditboxChanged(WidgetID widget) override
	{
		if (widget != WID_LL_FIND) return;
		this->find.SetFilterTerm(this->find_box.text.GetText());
		this->MarkRowsOld();
	}

	const IntervalTimer<TimerWindow> redraw_interval = {TimeType::Milliseconds(1000), [this](auto) {
		this->MarkRowsOld();
	}};

	void Print()
	{
		if (this->rows_old) this->MakeRows();
		IConsolePrint(CC_INFO, "linelist,company {},type {},rows {},selected {}", this->company + 1, to_underlying(this->vt), this->rows.size(), this->selected.base());
		const NWidgetBase *list = this->GetWidget<NWidgetBase>(WID_LL_LIST);
		for (size_t i = 0; i < this->rows.size(); i++) {
			const int visible = static_cast<int>(i) - this->scroll->GetPosition();
			if (visible < 0 || visible >= this->scroll->GetCapacity()) continue;
			const int x = this->left + list->pos_x + static_cast<int>(list->current_x) / 2;
			const int y = this->top + list->pos_y + WidgetDimensions::scaled.framerect.top + visible * this->RowHeight() + this->RowHeight() / 2;
			const LineListRow &row = this->rows[i];
			const Line *line = this->ListedLine(row.line);
			const std::string counts = fmt::format("vehicles {},needed {},short {}", row.vehicles, row.needed.has_value() ? fmt::to_string(*row.needed) : "-", row.missing);
			if (row.IsTown()) {
				IConsolePrint(CC_INFO, "linelisttown,{},{},{},{},{} lines,{}", row.town.base(), x, y, TownRowName(row.town), row.lines, counts);
			} else if (line != nullptr) {
				IConsolePrint(CC_INFO, "linelistrow,{},{},{},{},{}", line->index, x, y, PeepLineName(*line), counts);
			}
		}
		if (this->rows.empty()) IConsolePrint(CC_INFO, "lineempty,list,{}", GetString(this->EmptyText()));
		static constexpr std::pair<LineListWidgets, std::string_view> BUTTONS[] = {{WID_LL_FIND, "find"}, {WID_LL_ORDER, "order"}, {WID_LL_SHORT, "short"}, {WID_LL_DELETE, "delete"}};
		for (const auto &[widget, name] : BUTTONS) {
			const NWidgetCore *nwid = this->GetWidget<NWidgetCore>(widget);
			IConsolePrint(CC_INFO, "linelistwidget,{},{},{},{}", name, this->left + nwid->pos_x + static_cast<int>(nwid->current_x) / 2,
					this->top + nwid->pos_y + static_cast<int>(nwid->current_y) / 2, nwid->IsDisabled() ? "disabled" : "enabled");
		}
	}

	static inline HotkeyList hotkeys{"linelist", {
		Hotkey('F', "focus_filter_box", WID_LL_FIND),
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_line_list_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Grey),
		NWidget(WWT_CAPTION, Colours::Grey, WID_LL_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Grey),
		NWidget(WWT_DEFSIZEBOX, Colours::Grey),
		NWidget(WWT_STICKYBOX, Colours::Grey),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Grey), SetFill(1, 0), SetResize(1, 0),
			NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_normal, 0), SetPadding(1, 8, 1, 3),
				NWidget(WWT_TEXT, Colours::Invalid), SetStringTip(STR_LINE_LIST_FIND),
				NWidget(WWT_EDITBOX, Colours::Grey, WID_LL_FIND), SetMinimalSize(143, 0), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_LINE_LIST_FIND_OSKTITLE, STR_LINE_LIST_FIND_TOOLTIP),
			EndContainer(),
		EndContainer(),
		NWidget(WWT_DROPDOWN, Colours::Grey, WID_LL_ORDER), SetMinimalSize(97, 12), SetToolTip(STR_LINE_LIST_ORDER_TOOLTIP),
		NWidget(WWT_PANEL, Colours::Grey), SetMinimalSize(28, 0), EndContainer(),
		NWidget(WWT_TEXTBTN, Colours::Grey, WID_LL_SHORT), SetMinimalSize(108, 12), SetStringTip(STR_LINE_LIST_SHORT_ONLY, STR_LINE_LIST_SHORT_ONLY_TOOLTIP),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Grey, WID_LL_LIST), SetFill(1, 1), SetResize(1, 1), SetToolTip(STR_LINE_LIST_TOOLTIP), SetScrollbar(WID_LL_SCROLLBAR), EndContainer(),
		NWidget(NWID_VSCROLLBAR, Colours::Grey, WID_LL_SCROLLBAR),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_LL_DELETE), SetStringTip(STR_LINE_LIST_DELETE, STR_LINE_LIST_DELETE_TOOLTIP),
		NWidget(WWT_PANEL, Colours::Grey), SetFill(1, 1), SetResize(1, 0), EndContainer(),
		NWidget(WWT_RESIZEBOX, Colours::Grey),
	EndContainer(),
};

static WindowDesc _line_list_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "list_lines", 0, 0,
	WindowClass::LineList, WindowClass::None,
	{},
	_nested_line_list_widgets,
	&LineListWindow::hotkeys
);

void ShowLineListWindow(CompanyID company, VehicleType vt)
{
	if (!Company::IsValidID(company) || vt >= VehicleType::CompanyEnd) return;
	AllocateWindowDescFront<LineListWindow>(_line_list_desc, LineListNumber(company, vt));
}

void ForgetListedLine(LineID line)
{
	for (Window *w : Window::Iterate()) {
		if (w->window_class != WindowClass::LineList) continue;
		LineListWindow *list = static_cast<LineListWindow *>(w);
		if (list->selected == line) list->selected = LineID::Invalid();
		if (list->query_line.first == line) list->CloseChildWindows(WindowClass::ConfirmPopupQuery);
	}
}

void ForgetLineListViews()
{
	_line_list_states.clear();
}

void PrintLineListWidgets(CompanyID company, VehicleType vt)
{
	Window *w = FindWindowById(WindowClass::LineList, LineListNumber(company, vt));
	if (w == nullptr) {
		IConsolePrint(CC_WARNING, "No line list is open for that company and type.");
		return;
	}
	static_cast<LineListWindow *>(w)->Print();
}
