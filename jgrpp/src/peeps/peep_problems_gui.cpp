/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_problems_gui.cpp The Problems window, why peeps miss trips, filtered, listed and marked on the map (REDESIGN.md Problems window). */

#include "../stdafx.h"
#include "peep_problems_gui.h"
#include "peep_missed_gui.h"
#include "peep_problems.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../core/geometry_func.hpp"
#include "../dropdown_common_type.h"
#include "../dropdown_func.h"
#include "../gfx_func.h"
#include "../gui.h"
#include "../strings_func.h"
#include "../town.h"
#include "../viewport_func.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../zoom_func.h"
#include "../widgets/peep_problems_widget.h"
#include "../table/strings.h"

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

#include "../safeguards.h"

/** Rows the list shows when it opens. */
static constexpr uint PROBLEM_LIST_ROWS = 12;
/** Widths the Town and Where columns open with, before the interface scale. Names longer than that are cut. */
static constexpr int TOWN_COLUMN_WIDTH = 105;
static constexpr int WHERE_COLUMN_WIDTH = 205;
/** Digits the Missed column keeps room for. */
static constexpr uint MISSED_DIGITS = 5;

static int SwatchWidth()
{
	return ScaleGUITrad(12);
}

/** Width a problem's map colour takes in front of its name. */
static int SwatchIndent()
{
	return SwatchWidth() + WidgetDimensions::scaled.hsep_wide;
}

/** Draw the map colour of @p group at the start of @p r, a text row. */
static void DrawSwatch(const Rect &r, ProblemGroup group)
{
	const Rect swatch = r.WithWidth(SwatchWidth(), _current_text_dir == TD_RTL).CentreToHeight(GetCharacterHeight(FontSize::Normal) - ScaleGUITrad(4));
	GfxFillRect(swatch, PC_BLACK);
	GfxFillRect(swatch.Shrink(WidgetDimensions::scaled.bevel), ProblemLook(group).colour);
}

/** A problem in the filter's list, behind its map colour. */
class ProblemGroupItem : public DropDownListStringItem {
private:
	ProblemGroup group;

public:
	ProblemGroupItem(ProblemGroup group, int value) : DropDownListStringItem(GetString(ProblemLook(group).name), value), group(group) {}

	uint Width() const override { return SwatchIndent() + this->DropDownListStringItem::Width(); }

	void Draw(const Rect &full, const Rect &r, bool sel, int click_result, Colours bg_colour) const override
	{
		DrawSwatch(r, this->group);
		this->DropDownListStringItem::Draw(full, r.Indent(SwatchIndent(), _current_text_dir == TD_RTL), sel, click_result, bg_colour);
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_problems_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown), SetStringTip(STR_PROBLEMS_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_DROPDOWN, Colours::Brown, WID_PRB_TOWN), SetFill(1, 0), SetResize(1, 0), SetToolTip(STR_PROBLEMS_TOWN_TOOLTIP),
		NWidget(WWT_DROPDOWN, Colours::Brown, WID_PRB_NEED), SetToolTip(STR_PROBLEMS_NEED_TOOLTIP),
		NWidget(WWT_DROPDOWN, Colours::Brown, WID_PRB_GROUP), SetToolTip(STR_PROBLEMS_GROUP_TOOLTIP),
		NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_PRB_MINE), SetStringTip(STR_PROBLEMS_MINE, STR_PROBLEMS_MINE_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_PRB_ON_MAP), SetStringTip(STR_PROBLEMS_ON_MAP, STR_PROBLEMS_ON_MAP_TOOLTIP),
		EndContainer(),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_PRB_HEADER), SetFill(1, 0), SetResize(1, 0), EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Brown, WID_PRB_LIST), SetFill(1, 1), SetResize(1, 1), SetScrollbar(WID_PRB_SCROLLBAR), EndContainer(),
		NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_PRB_SCROLLBAR),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Brown, WID_PRB_FOOTER), SetFill(1, 0), SetResize(1, 0), EndContainer(),
		NWidget(WWT_RESIZEBOX, Colours::Brown),
	EndContainer(),
};

/** Why peeps miss trips, one row per home town, need and reason, and the owner of the map's marks while it is open. */
struct ProblemsWindow : Window {
private:
	/** Widths of the columns, each reserved for its widest text but for the cut names of Town and Where. */
	struct ColumnWidths {
		int kind = 0;
		int miss = 0; ///< Without the swatch.
		int town = 0;
		int where = 0;
		int missed = 0;
	};

	/** The columns of one row. */
	struct Columns {
		Rect kind;
		Rect problem;
		Rect miss; ///< The problem's name, past the swatch.
		Rect town; ///< Left out with one town picked.
		Rect where;
		Rect missed;
	};

	static inline bool only_mine = false;

	ProblemFilter filter{};
	bool on_map = true;
	std::vector<Problem> rows{};
	mutable std::vector<std::optional<ProblemWhere>> wheres{}; ///< By row, worked out once a row draws.
	mutable HomeStops home_stops{};                            ///< What #wheres asked of homes since the last refresh.
	std::optional<ProblemKey> picked{};                        ///< The row the map marks alone.
	uint64_t missed = 0;                                       ///< Trips missed in all rows.
	CompanyID company = CompanyID::Invalid();                  ///< The viewing company the rows were filtered for.
	Scrollbar *vscroll = nullptr;
	ColumnWidths widths{};
	int row_height = 0;

	static bool IsMineOn()
	{
		return only_mine && Company::IsValidID(_local_company);
	}

	bool HasTownColumn() const
	{
		return this->filter.town == TownID::Invalid();
	}

	Columns ColumnsOf(const Rect &r) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		const int gap = WidgetDimensions::scaled.hsep_wide;
		Rect room = r;
		const auto take = [&room, rtl, gap](int width) {
			const Rect column = room.WithWidth(width, rtl);
			room = room.Indent(width + gap, rtl);
			return column;
		};
		Columns columns;
		columns.kind = take(this->widths.kind);
		columns.problem = take(SwatchIndent() + this->widths.miss);
		columns.miss = columns.problem.Indent(SwatchIndent(), rtl);
		if (this->HasTownColumn()) columns.town = take(this->widths.town);
		columns.missed = room.WithWidth(this->widths.missed, !rtl);
		columns.where = room.Indent(this->widths.missed + gap, !rtl);
		return columns;
	}

	int ListWidth() const
	{
		const ColumnWidths &c = this->widths;
		return c.kind + SwatchIndent() + c.miss + c.town + c.where + c.missed + 4 * WidgetDimensions::scaled.hsep_wide;
	}

	/** Where row @p nth happened, or nullptr when a town it names went since the last refresh. */
	const ProblemWhere *WhereOf(size_t nth) const
	{
		const Problem &problem = this->rows[nth];
		if (!Town::IsValidID(problem.key.town) || !Town::IsValidID(problem.subject)) return nullptr;
		std::optional<ProblemWhere> &where = this->wheres[nth];
		if (!where.has_value()) where = ProblemWhereOf(problem, this->home_stops);
		return &*where;
	}

	std::optional<size_t> RowAt(Point pt) const
	{
		const auto it = this->vscroll->GetScrolledItemFromWidget(this->rows, pt.y, this, WID_PRB_LIST, WidgetDimensions::scaled.framerect.top);
		if (it == this->rows.end()) return std::nullopt;
		return static_cast<size_t>(std::distance(this->rows.begin(), it));
	}

	const Problem *PickedRow() const
	{
		if (!this->picked.has_value()) return nullptr;
		const auto it = std::ranges::find(this->rows, *this->picked, &Problem::key);
		return it == this->rows.end() ? nullptr : &*it;
	}

	/** Mark on the map what the list shows, or the picked row alone. */
	void MarkMap() const
	{
		if (!this->on_map) {
			SetMissedLayer({});
			return;
		}
		const Problem *row = this->PickedRow();
		const std::span<const Problem> marked = row != nullptr ? std::span{row, 1} : std::span{this->rows};
		SetMissedLayer(ProblemMarks(this->filter, marked));
	}

	/** Read the misses again, so the list, the marks and the Needs windows' lit rows follow the game and the filters. */
	void Refresh()
	{
		if (!Town::IsValidID(this->filter.town)) this->filter.town = TownID::Invalid();
		this->company = _local_company;
		this->filter.company.reset();
		if (IsMineOn()) this->filter.company = _local_company;

		this->rows = ListProblems(this->filter);
		this->wheres.assign(this->rows.size(), std::nullopt);
		this->home_stops = {};
		this->missed = 0;
		for (const Problem &problem : this->rows) this->missed += problem.missed;
		if (this->PickedRow() == nullptr) this->picked.reset();
		this->vscroll->SetCount(this->rows.size());
		this->MarkMap();
		this->SetDirty();
		SetWindowClassesDirty(WindowClass::TownPeople);
	}

	/** Read the misses for changed filters, from the top of the list. */
	void Refilter()
	{
		this->vscroll->SetPosition(0);
		this->Refresh();
	}

	/** Draw @p where in @p r, a pair too long for it cut at its longer name. */
	static void DrawWhere(const Rect &r, const ProblemWhere &where, ExtendedTextColour colour)
	{
		if (where.to.empty()) {
			DrawString(r, where.from, colour);
			return;
		}
		const bool rtl = _current_text_dir == TD_RTL;
		const int space = GetCharacterWidth(FontSize::Normal, ' ');
		const int joiner_width = GetStringBoundingBox(STR_PROBLEMS_WHERE_TO).width;
		const int room = std::max(0, r.Width() - joiner_width - 2 * space);
		const int from_full = GetStringBoundingBox(where.from).width;
		const int to_full = GetStringBoundingBox(where.to).width;
		const int from_width = std::min(from_full, std::max(room / 2, room - to_full));
		const int to_width = std::min(to_full, room - from_width);
		DrawString(r.WithWidth(from_width, rtl), where.from, colour);
		const Rect joiner = r.Indent(from_width + space, rtl).WithWidth(joiner_width, rtl);
		DrawString(joiner, STR_PROBLEMS_WHERE_TO, colour);
		DrawString(r.Indent(from_width + joiner_width + 2 * space, rtl).WithWidth(to_width, rtl), where.to, colour);
	}

	void DrawHeader(const Rect &r) const
	{
		/* The list is narrower than its header by the scrollbar. */
		const Rect list = this->GetWidget<NWidgetBase>(WID_PRB_LIST)->GetCurrentRect();
		const Columns columns = this->ColumnsOf(Rect{list.left, r.top, list.right, r.bottom}.Shrink(WidgetDimensions::scaled.framerect));
		DrawString(columns.kind, STR_PROBLEMS_COLUMN_FOR);
		DrawString(columns.problem, STR_PROBLEMS_COLUMN_PROBLEM);
		if (this->HasTownColumn()) DrawString(columns.town, STR_PROBLEMS_COLUMN_TOWN);
		DrawString(columns.where, STR_PROBLEMS_COLUMN_WHERE);
		DrawString(columns.missed, STR_PROBLEMS_COLUMN_MISSED, TextColour::FromString, AlignmentH::End);
	}

	void DrawRow(const Rect &r, size_t nth) const
	{
		const Problem &problem = this->rows[nth];
		const ProblemWhere *where = this->WhereOf(nth);
		if (where == nullptr) return;
		const bool lit = this->picked == problem.key;
		if (lit) {
			const Rect list = this->GetWidget<NWidgetBase>(WID_PRB_LIST)->GetCurrentRect().Shrink(WidgetDimensions::scaled.bevel);
			GfxFillRect(Rect{list.left, r.top, list.right, r.bottom}, GetColourGradient(Colours::Brown, Shade::Lighter));
		}
		const ExtendedTextColour white{TextColour::White, ExtendedTextColourFlag::Forced};
		const ExtendedTextColour text = lit ? white : ExtendedTextColour{TextColour::Black};
		const Columns columns = this->ColumnsOf(r);
		DrawString(columns.kind, ProblemKindString(problem.key.kind), text);
		DrawSwatch(columns.problem, ProblemGroupOf(problem.key.miss));
		DrawString(columns.miss, ProblemMissString(problem.key.miss), text);
		if (this->HasTownColumn()) DrawString(columns.town, GetString(STR_TOWN_NAME, problem.key.town), text);
		DrawWhere(columns.where, *where, text);
		DrawString(columns.missed, GetString(STR_JUST_COMMA, problem.missed), lit ? white : ExtendedTextColour{TextColour::Orange}, AlignmentH::End);
	}

	void DrawList(const Rect &r) const
	{
		Rect row = r.Shrink(WidgetDimensions::scaled.framerect).WithHeight(this->row_height);
		if (this->rows.empty()) {
			const bool all_kinds = this->filter.need == ProblemNeed::All && !this->filter.group.has_value() && !this->filter.company.has_value();
			DrawString(row, all_kinds ? STR_PROBLEMS_NONE : STR_PROBLEMS_NONE_FILTERED);
			return;
		}
		const auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->rows);
		for (auto it = first; it != last; ++it) {
			this->DrawRow(row, static_cast<size_t>(std::distance(this->rows.begin(), it)));
			row = row.Translate(0, this->row_height);
		}
	}

	void ShowTownChoices()
	{
		DropDownList list;
		for (const Town *t : Town::Iterate()) list.push_back(MakeDropDownListStringItem(GetString(STR_TOWN_NAME, t->index), t->index.base() + 1));
		std::ranges::sort(list, DropDownListStringItem::NatSortFunc);
		list.insert(list.begin(), MakeDropDownListStringItem(STR_PROBLEMS_ALL_TOWNS, 0));
		const int selected = this->HasTownColumn() ? 0 : this->filter.town.base() + 1;
		ShowDropDownList(this, std::move(list), selected, WID_PRB_TOWN, 0, DropDownOption::Filterable);
	}

	void ShowNeedChoices()
	{
		DropDownList list;
		for (uint8_t need = 0; need < to_underlying(ProblemNeed::End); need++) {
			const ProblemNeedChoice &choice = ProblemNeedOf(static_cast<ProblemNeed>(need));
			list.push_back(MakeDropDownListIndentStringItem(choice.indent, choice.name, need));
		}
		ShowDropDownList(this, std::move(list), to_underlying(this->filter.need), WID_PRB_NEED);
	}

	void ShowGroupChoices()
	{
		DropDownList list;
		list.push_back(MakeDropDownListStringItem(STR_PROBLEMS_ALL_GROUPS, 0));
		for (uint8_t group = 0; group < to_underlying(ProblemGroup::End); group++) {
			list.push_back(std::make_unique<ProblemGroupItem>(static_cast<ProblemGroup>(group), group + 1));
		}
		const int selected = this->filter.group.has_value() ? to_underlying(*this->filter.group) + 1 : 0;
		ShowDropDownList(this, std::move(list), selected, WID_PRB_GROUP);
	}

	/** Show toggle @p widget pressed with white text while it is @p on. */
	void ShowToggle(WidgetID widget, bool on)
	{
		this->SetWidgetLoweredState(widget, on);
		this->GetWidget<NWidgetCore>(widget)->SetTextStyle(on ? TextColour::White : TextColour::Black, FontSize::Normal);
	}

	void ClickRow(Point pt)
	{
		const std::optional<size_t> nth = this->RowAt(pt);
		const ProblemWhere *where = nth.has_value() ? this->WhereOf(*nth) : nullptr;
		if (where == nullptr) return;
		if (_ctrl_pressed) {
			ShowExtraViewportWindow(where->tile);
			return;
		}
		const ProblemKey &key = this->rows[*nth].key;
		if (this->picked == key) {
			this->picked.reset();
		} else {
			this->picked = key;
			ScrollMainWindowToTile(where->tile);
		}
		this->MarkMap();
		this->SetDirty();
	}

public:
	ProblemsWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		/* A town's end stales the list once per station and town it takes along, and one refresh covers them all. */
		this->invalidation_policy = WindowInvalidationPolicy::QueueSingle;
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_PRB_SCROLLBAR);
		this->FinishInitNested(window_number);
	}

	/** List what @p town's peeps, or with an invalid town everyone's, miss of @p need. */
	void Show(TownID town, ProblemNeed need)
	{
		this->filter.town = town;
		this->filter.need = need;
		this->filter.group.reset();
		this->picked.reset();
		this->Refilter();
	}

	bool Lists(TownID town, ProblemNeed need) const
	{
		return this->filter.town == town && this->filter.need == need;
	}

	/** What the window lists and marks, for the test console. */
	std::string StateText() const
	{
		const Problem *row = this->PickedRow();
		return fmt::format("town {},need {},problem {},mine {},on map {},rows {},missed {},picked {},arcs {},spots {},blocks {}",
				this->HasTownColumn() ? -1 : static_cast<int>(this->filter.town.base()), to_underlying(this->filter.need),
				this->filter.group.has_value() ? static_cast<int>(to_underlying(*this->filter.group)) : -1, IsMineOn(), this->on_map, this->rows.size(), this->missed,
				row != nullptr ? static_cast<int>(row - this->rows.data()) : -1, MissedLayerArcs().size(), MissedLayerSpots().size(), MissedLayerBlocks().size());
	}

	/** Scroll row @p nth into view and click it as a player does, for the test console. Returns false past the last row. */
	bool ClickNth(size_t nth)
	{
		if (nth >= this->rows.size()) return false;
		this->vscroll->ScrollTowards(static_cast<int>(nth));
		const Rect list = this->GetWidget<NWidgetBase>(WID_PRB_LIST)->GetCurrentRect().Shrink(WidgetDimensions::scaled.framerect);
		const int y = list.top + (static_cast<int>(nth) - this->vscroll->GetPosition()) * this->row_height;
		this->OnClick({list.left, y}, WID_PRB_LIST, 1);
		return true;
	}

	void OnInit() override
	{
		const auto width = [](StringID text) { return static_cast<int>(GetStringBoundingBox(text).width); };
		this->row_height = GetCharacterHeight(FontSize::Normal);
		this->widths = {};
		this->widths.kind = width(STR_PROBLEMS_COLUMN_FOR);
		for (uint8_t kind = 0; kind < PEEP_MISS_KINDS; kind++) this->widths.kind = std::max(this->widths.kind, width(ProblemKindString(static_cast<PeepRideKind>(kind))));
		for (uint8_t miss = 0; miss < to_underlying(PeepMiss::End); miss++) this->widths.miss = std::max(this->widths.miss, width(ProblemMissString(static_cast<PeepMiss>(miss))));
		this->widths.town = ScaleGUITrad(TOWN_COLUMN_WIDTH);
		this->widths.where = ScaleGUITrad(WHERE_COLUMN_WIDTH);
		const int figures = GetStringBoundingBox(GetString(STR_JUST_COMMA, GetParamMaxDigits(MISSED_DIGITS))).width;
		this->widths.missed = std::max(width(STR_PROBLEMS_COLUMN_MISSED), figures);
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		switch (widget) {
			case WID_PRB_TOWN: return this->HasTownColumn() ? GetString(STR_PROBLEMS_ALL_TOWNS) : GetString(STR_TOWN_NAME, this->filter.town);
			case WID_PRB_NEED: return GetString(ProblemNeedOf(this->filter.need).name);
			/* A picked problem draws behind its swatch in DrawWidget. */
			case WID_PRB_GROUP: return this->filter.group.has_value() ? std::string{} : GetString(STR_PROBLEMS_ALL_GROUPS);
			default: return this->Window::GetWidgetString(widget, stringid);
		}
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, const Dimension &padding, [[maybe_unused]] Dimension &fill, Dimension &resize) override
	{
		const auto fit = [&size, &padding](uint width) { size.width = std::max(size.width, width + padding.width); };
		switch (widget) {
			case WID_PRB_TOWN:
				fit(this->widths.town);
				break;

			case WID_PRB_NEED:
				for (uint8_t need = 0; need < to_underlying(ProblemNeed::End); need++) fit(GetStringBoundingBox(ProblemNeedOf(static_cast<ProblemNeed>(need)).name).width);
				break;

			case WID_PRB_GROUP:
				for (uint8_t group = 0; group < to_underlying(ProblemGroup::End); group++) {
					fit(SwatchIndent() + GetStringBoundingBox(ProblemLook(static_cast<ProblemGroup>(group)).name).width);
				}
				break;

			case WID_PRB_MINE:
			case WID_PRB_ON_MAP:
				size.width += 2 * WidgetDimensions::scaled.hsep_wide;
				break;

			case WID_PRB_LIST:
				fit(this->ListWidth());
				size.height = std::max<uint>(size.height, PROBLEM_LIST_ROWS * this->row_height + padding.height);
				resize.height = this->row_height;
				fill.height = this->row_height;
				break;

			case WID_PRB_HEADER:
			case WID_PRB_FOOTER:
				size.height = std::max<uint>(size.height, this->row_height + padding.height);
				break;
		}
	}

	void OnPaint() override
	{
		this->SetWidgetDisabledState(WID_PRB_MINE, !Company::IsValidID(_local_company));
		this->ShowToggle(WID_PRB_MINE, IsMineOn());
		this->ShowToggle(WID_PRB_ON_MAP, this->on_map);
		this->DrawWidgets();
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		switch (widget) {
			case WID_PRB_GROUP: {
				if (!this->filter.group.has_value()) return;
				const bool rtl = _current_text_dir == TD_RTL;
				const Rect text = r.Indent(NWidgetLeaf::GetDropdownBoxDimension().width, !rtl).Shrink(WidgetDimensions::scaled.dropdowntext, RectPadding::zero);
				const Rect line = text.CentreToHeight(GetCharacterHeight(FontSize::Normal));
				DrawSwatch(line, *this->filter.group);
				DrawString(line.Indent(SwatchIndent(), rtl), ProblemLook(*this->filter.group).name, TextColour::Black);
				break;
			}

			case WID_PRB_HEADER:
				this->DrawHeader(r);
				break;

			case WID_PRB_LIST:
				this->DrawList(r);
				break;

			case WID_PRB_FOOTER:
				DrawString(r.Shrink(WidgetDimensions::scaled.framerect), GetString(STR_PROBLEMS_FOOTER, this->rows.size(), this->missed));
				break;
		}
	}

	void OnClick(Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_PRB_TOWN:
				this->ShowTownChoices();
				break;

			case WID_PRB_NEED:
				this->ShowNeedChoices();
				break;

			case WID_PRB_GROUP:
				this->ShowGroupChoices();
				break;

			case WID_PRB_MINE:
				only_mine = !only_mine;
				this->Refilter();
				break;

			case WID_PRB_ON_MAP:
				this->on_map = !this->on_map;
				this->MarkMap();
				this->SetDirty();
				break;

			case WID_PRB_LIST:
				this->ClickRow(pt);
				break;
		}
	}

	void OnDropdownSelect(WidgetID widget, int index, int) override
	{
		switch (widget) {
			case WID_PRB_TOWN:
				this->filter.town = index == 0 ? TownID::Invalid() : static_cast<TownID>(index - 1);
				break;

			case WID_PRB_NEED:
				this->filter.need = static_cast<ProblemNeed>(index);
				break;

			case WID_PRB_GROUP:
				this->filter.group.reset();
				if (index > 0) this->filter.group = static_cast<ProblemGroup>(index - 1);
				break;

			default:
				return;
		}
		this->Refilter();
	}

	bool OnTooltip(Point pt, WidgetID widget, TooltipCloseCondition close_cond) override
	{
		if (widget == WID_PRB_MINE && !Company::IsValidID(_local_company)) {
			GuiShowTooltips(this, GetEncodedString(STR_PROBLEMS_MINE_SPECTATOR_TOOLTIP), close_cond);
			return true;
		}
		const std::optional<size_t> nth = widget == WID_PRB_LIST ? this->RowAt(pt) : std::nullopt;
		const ProblemWhere *where = nth.has_value() ? this->WhereOf(*nth) : nullptr;
		if (where == nullptr) return false;
		const Problem &problem = this->rows[*nth];
		const bool pair = !where->to.empty();
		std::string place = pair ? GetString(STR_PROBLEMS_WHERE_PAIR, where->from, where->to) : where->from;
		if (problem.places > 1) place = GetString(pair ? STR_PROBLEMS_WORST_OF_PAIRS : STR_PROBLEMS_WORST_OF_PLACES, place, problem.places);
		GuiShowTooltips(this, GetEncodedString(STR_PROBLEMS_ROW_TOOLTIP, ProblemKindString(problem.key.kind), ProblemMissString(problem.key.miss), problem.key.town, place), close_cond);
		return true;
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_PRB_LIST, WidgetDimensions::scaled.framerect.Vertical());
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, bool gui_scope = true) override
	{
		if (gui_scope) this->Refresh();
	}

	/** The viewing company can change under the window, which Only my stops follows. */
	void OnRealtimeTick([[maybe_unused]] uint delta_ms) override
	{
		if (this->company != _local_company) this->Refresh();
	}

	void OnHundredthTick() override
	{
		this->Refresh();
	}

	void Close([[maybe_unused]] int data = 0) override
	{
		SetMissedLayer({});
		this->Window::Close(data);
		SetWindowClassesDirty(WindowClass::TownPeople);
	}
};

static WindowDesc _problems_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "list_problems", 0, 0,
	WindowClass::PeepProblems, WindowClass::None,
	{},
	_nested_problems_widgets
);

static ProblemsWindow *FindProblemsWindow()
{
	return dynamic_cast<ProblemsWindow *>(FindWindowById(WindowClass::PeepProblems, 0));
}

/** Open the Problems window, or turn the open one, to what @p town's peeps miss of @p need, or everyone's with an invalid town. */
void ShowProblemsWindow(TownID town, ProblemNeed need)
{
	ProblemsWindow *w = AllocateWindowDescFront<ProblemsWindow, true>(_problems_desc, 0);
	w->Show(town, need);
}

/** Whether the Problems window is open on @p need of @p town. */
bool ProblemsWindowLists(TownID town, ProblemNeed need)
{
	const ProblemsWindow *w = FindProblemsWindow();
	return w != nullptr && w->Lists(town, need);
}

std::string ProblemsWindowState()
{
	const ProblemsWindow *w = FindProblemsWindow();
	return w != nullptr ? w->StateText() : fmt::format("closed,arcs {},spots {},blocks {}", MissedLayerArcs().size(), MissedLayerSpots().size(), MissedLayerBlocks().size());
}

bool ClickProblemRow(size_t nth)
{
	ProblemsWindow *w = FindProblemsWindow();
	return w != nullptr && w->ClickNth(nth);
}
