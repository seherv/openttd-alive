/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_council_list_gui.cpp The Councils list, what every council wants, grouped, sorted and filtered (REDESIGN.md Council window). */

#include "../stdafx.h"
#include "peep_council_gui.h"
#include "peep.h"
#include "peep_council.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../core/geometry_func.hpp"
#include "../dropdown_func.h"
#include "../gfx_func.h"
#include "../gui.h"
#include "../map_func.h"
#include "../querystring_gui.h"
#include "../string_func.h"
#include "../stringfilter_type.h"
#include "../strings_func.h"
#include "../town.h"
#include "../viewport_func.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../widgets/peep_council_widget.h"
#include "../table/sprites.h"
#include "../table/strings.h"

#include <algorithm>
#include <optional>

#include "../safeguards.h"

/** How the Councils list groups its rows. */
enum class CouncilGrouping : uint8_t {
	Town,
	Kind,
	None,
};

/** What the Councils list sorts its rows by, and its groups by their best row. */
enum class CouncilSorting : uint8_t {
	Worth,
	Distance,
	Shortfall,
	Earned,
	Name,
	Size,
};

static constexpr StringID COUNCIL_GROUPING_NAMES[] = {STR_COUNCILS_GROUP_TOWN, STR_COUNCILS_GROUP_KIND, STR_COUNCILS_GROUP_NONE};
static constexpr StringID COUNCIL_SORTING_NAMES[] = {
	STR_COUNCILS_SORT_WORTH, STR_COUNCILS_SORT_DISTANCE, STR_COUNCILS_SORT_SHORTFALL, STR_COUNCILS_SORT_EARNED, STR_COUNCILS_SORT_NAME, STR_COUNCILS_SORT_SIZE,
};
static constexpr StringID COUNCIL_KIND_NAMES[] = {
	STR_COUNCILS_KIND_TRAIN, STR_COUNCILS_KIND_WAITS, STR_COUNCILS_KIND_STOP, STR_COUNCILS_KIND_WORKERS, STR_COUNCILS_KIND_TRUCKS,
	STR_COUNCILS_KIND_QUIET_NIGHTS, STR_COUNCILS_KIND_BARRIERS, STR_COUNCILS_KIND_STOPPING_TRAINS, STR_COUNCILS_KIND_CLEAN_CENTRE,
};
static_assert(std::size(COUNCIL_KIND_NAMES) == COUNCIL_KINDS);

/** Rows the list shows when it opens. */
static constexpr uint COUNCIL_LIST_ROWS = 14;
/** Digits the figure columns keep room for before the figures held are measured: a monthly worth and earnings, a now count. */
static constexpr uint COUNCIL_WORTH_DIGITS = 5;
static constexpr uint COUNCIL_COUNT_DIGITS = 3;

/** Whether @p sorting puts the larger figure first when not flipped. */
static bool SortsDescending(CouncilSorting sorting)
{
	return sorting == CouncilSorting::Worth || sorting == CouncilSorting::Earned || sorting == CouncilSorting::Size;
}

static TileIndex MainViewCentre()
{
	const Window *main = GetMainWindow();
	const Viewport *vp = main->viewport;
	const Point centre = InverseRemapCoords2(vp->virtual_left + vp->virtual_width / 2, vp->virtual_top + vp->virtual_height / 2, true);
	return TileVirtXY(centre.x, centre.y);
}

static constexpr std::initializer_list<NWidgetPart> _nested_council_list_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown), SetStringTip(STR_COUNCILS_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Brown),
			NWidget(WWT_TEXT, Colours::Invalid, WID_CCL_GROUP_LABEL), SetPadding(WidgetDimensions::unscaled.framerect), SetStringTip(STR_COUNCILS_GROUP_BY),
		EndContainer(),
		NWidget(WWT_DROPDOWN, Colours::Brown, WID_CCL_GROUP_BY), SetToolTip(STR_TOOLTIP_GROUP_ORDER),
		NWidget(WWT_TEXTBTN, Colours::Brown, WID_CCL_SORT_ORDER), SetStringTip(STR_BUTTON_SORT_BY, STR_TOOLTIP_SORT_ORDER),
		NWidget(WWT_DROPDOWN, Colours::Brown, WID_CCL_SORT_BY), SetToolTip(STR_TOOLTIP_SORT_CRITERIA),
		NWidget(WWT_TEXTBTN, Colours::Brown, WID_CCL_UNMET), SetStringTip(STR_COUNCILS_UNMET, STR_COUNCILS_UNMET_TOOLTIP),
		NWidget(WWT_TEXTBTN, Colours::Brown, WID_CCL_MINE), SetStringTip(STR_COUNCILS_MINE, STR_COUNCILS_MINE_TOOLTIP),
		NWidget(WWT_TEXTBTN, Colours::Brown, WID_CCL_TENDERS), SetStringTip(STR_COUNCILS_TENDERS, STR_COUNCILS_TENDERS_TOOLTIP),
		NWidget(WWT_EDITBOX, Colours::Brown, WID_CCL_FILTER), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_LIST_FILTER_OSKTITLE, STR_COUNCILS_FILTER_TOOLTIP),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Brown, WID_CCL_LIST), SetFill(1, 1), SetResize(1, 1), SetScrollbar(WID_CCL_SCROLLBAR), SetToolTip(STR_COUNCILS_LIST_TOOLTIP), EndContainer(),
		NWidget(NWID_VERTICAL),
			NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_CCL_SCROLLBAR),
			NWidget(WWT_RESIZEBOX, Colours::Brown),
		EndContainer(),
	EndContainer(),
};

/** What every council wants, one row per item under a head row per group. */
struct CouncilListWindow : Window {
private:
	/** One item, with what it sorts by worked out once per build. */
	struct Entry {
		CouncilItem item;
		std::string town_name;
		int64_t worth = 0;
		int64_t earned = 0; ///< What the viewing company earned from it last month, less fees.
		uint distance = 0;  ///< Tiles from the main view's centre.
		uint shortfall = 0;
		uint32_t population = 0;
	};

	/** A shown row: a group's head, or an item under it. */
	struct Row {
		bool head = false;
		uint32_t group = 0;  ///< The group's key: its town, or its kind.
		size_t entry = 0;    ///< The item's entry, or for a head the group's first entry.
		uint met = 0;        ///< For a head, the group's met items.
		uint items = 0;      ///< For a head, the group's items.
		int64_t earned = 0;  ///< For a head, what the viewing company earned from the group.
	};

	/** Widths of the columns, each reserved for its widest text. */
	struct Columns {
		int fold = 0;  ///< The fold arrow, the indent of rows in a group.
		int town = 0;
		int character = 0;
		int what = 0;
		int pays = 0;
		int now = 0;
		int earned = 0;
	};

	static inline CouncilGrouping grouping = CouncilGrouping::Town;
	static inline CouncilSorting sorting = CouncilSorting::Worth;
	static inline bool flipped = false;

	bool unmet_only = false;
	bool mine = false;
	bool tenders_only = false; ///< Keep only items in tender now.
	btree::btree_set<uint32_t> folded_towns{};
	btree::btree_set<uint32_t> folded_kinds{};
	StringFilter filter{};
	QueryString filter_editbox;
	std::optional<CouncilItem> picked; ///< The item row last clicked, outlined on the map while no row is hovered.

	std::vector<Entry> entries{};
	std::vector<Row> rows{};
	bool any_items = false;
	Scrollbar *vscroll = nullptr;
	Dimension fold_size{};
	int row_height = 0;
	Columns columns{};

	btree::btree_set<uint32_t> &Folds()
	{
		return grouping == CouncilGrouping::Kind ? this->folded_kinds : this->folded_towns;
	}

	const btree::btree_set<uint32_t> &Folds() const
	{
		return grouping == CouncilGrouping::Kind ? this->folded_kinds : this->folded_towns;
	}

	bool IsMineOn() const
	{
		return this->mine && Company::IsValidID(_local_company);
	}

	static int64_t EarnedByViewer(const CouncilItem &item)
	{
		const auto it = item.earned.find(_local_company);
		return it == item.earned.end() ? 0 : it->second;
	}

	static std::string HeadEarnedText(int64_t earned)
	{
		if (earned == 0) return {};
		return earned < 0 ? GetString(STR_COUNCIL_FEE, -earned) : GetString(STR_COUNCILS_HEAD_EARNED, earned);
	}

	/** Pixels a row's lead column starts in: past the fold arrow for a head, one step more for an item in a group. */
	int RowIndent(bool head) const
	{
		if (head) return this->columns.fold;
		return grouping == CouncilGrouping::None ? 0 : 2 * this->columns.fold;
	}

	/** Whether @p a sorts before @p b, by the chosen criterion, then by town name and the order the items were raised. */
	static bool EntryBefore(const Entry &a, const Entry &b)
	{
		const auto order = [](auto x, auto y) { return x < y ? -1 : (y < x ? 1 : 0); };
		int key = 0;
		switch (sorting) {
			case CouncilSorting::Worth: key = order(b.worth, a.worth); break;
			case CouncilSorting::Distance: key = order(a.distance, b.distance); break;
			case CouncilSorting::Shortfall: key = order(a.shortfall, b.shortfall); break;
			case CouncilSorting::Earned: key = order(b.earned, a.earned); break;
			case CouncilSorting::Size: key = order(b.population, a.population); break;
			case CouncilSorting::Name: break;
		}
		if (key == 0) key = StrNaturalCompare(a.town_name, b.town_name);
		if (key == 0) key = order(a.item.town, b.item.town);
		if (key == 0) key = order(to_underlying(a.item.kind), to_underlying(b.item.kind));
		return flipped ? key > 0 : key < 0;
	}

	uint32_t GroupOf(const Entry &entry) const
	{
		return grouping == CouncilGrouping::Kind ? to_underlying(entry.item.kind) : entry.item.town.base();
	}

	/** Copies the items the filters keep and lays them out in rows, groups ordered by their best row. */
	void Build()
	{
		const std::span<const CouncilItem> items = PeepCouncilItems();
		this->any_items = !items.empty();
		this->entries.clear();
		const TileIndex centre = MainViewCentre();
		const bool mine_on = this->IsMineOn();
		for (const CouncilItem &item : items) {
			const Town *t = Town::GetIfValid(item.town);
			if (t == nullptr) continue;
			if (this->unmet_only && item.met) continue;
			if (this->tenders_only && CouncilItemTenderState(t, item) != CouncilTenderState::InTender) continue;
			const int64_t earned = EarnedByViewer(item);
			if (mine_on && earned == 0) continue;
			if (!this->filter.IsEmpty()) {
				this->filter.ResetState();
				this->filter.AddLine(t->GetCachedName());
				if (!this->filter.GetState()) continue;
			}
			Entry &entry = this->entries.emplace_back();
			entry.item = item;
			entry.town_name = t->GetCachedName();
			entry.worth = CouncilItemWorth(t, item);
			entry.earned = earned;
			entry.distance = DistanceManhattan(centre, CouncilItemTarget(item, false).anchor);
			entry.shortfall = CouncilItemShortfall(item);
			entry.population = t->cache.population;
		}
		std::ranges::sort(this->entries, &CouncilListWindow::EntryBefore);

		this->rows.clear();
		if (grouping == CouncilGrouping::None) {
			for (size_t i = 0; i < this->entries.size(); i++) this->rows.push_back({false, 0, i, 0, 0, 0});
			this->vscroll->SetCount(this->rows.size());
			return;
		}
		/* Entries are sorted, so a group's first entry is its best and the groups come in the order of their best rows. */
		std::vector<uint32_t> order;
		btree::btree_map<uint32_t, std::vector<size_t>> groups;
		for (size_t i = 0; i < this->entries.size(); i++) {
			const uint32_t group = this->GroupOf(this->entries[i]);
			std::vector<size_t> &members = groups[group];
			if (members.empty()) order.push_back(group);
			members.push_back(i);
		}
		const btree::btree_set<uint32_t> &folds = this->Folds();
		for (const uint32_t group : order) {
			const std::vector<size_t> &members = groups[group];
			Row head{true, group, members.front(), 0, static_cast<uint>(members.size()), 0};
			for (const size_t i : members) {
				if (this->entries[i].item.met) head.met++;
				head.earned += this->entries[i].earned;
			}
			this->rows.push_back(head);
			this->FitFigure(this->columns.now, GetString(STR_COUNCILS_HEAD_MET, head.met, head.items));
			this->FitFigure(this->columns.earned, HeadEarnedText(head.earned));
			if (folds.contains(group)) continue;
			for (const size_t i : members) this->rows.push_back({false, group, i, 0, 0, 0});
		}
		this->vscroll->SetCount(this->rows.size());
	}

	void ComputeColumns()
	{
		const auto width = [](const auto &text) { return static_cast<int>(GetStringBoundingBox(text).width); };
		Columns &c = this->columns;
		c.fold = static_cast<int>(this->fold_size.width) + WidgetDimensions::scaled.hsep_normal;
		const int char_width = static_cast<int>(GetCharacterWidth(FontSize::Normal, 'n'));
		c.town = width(STR_COUNCILS_COLUMN_TOWN);
		for (const Town *t : Town::Iterate()) c.town = std::max(c.town, width(t->GetCachedName()));
		c.character = 0;
		for (uint8_t character = 0; character < to_underlying(TownCharacter::End); character++) {
			c.character = std::max(c.character, width(TownCharacterString(static_cast<TownCharacter>(character))));
		}
		c.what = std::max({width(STR_COUNCILS_COLUMN_WANTS), width(GetString(STR_COUNCIL_ITEM_WAITS)), width(GetString(STR_COUNCIL_ITEM_TRUCKS))});
		for (const StringID kind : COUNCIL_KIND_NAMES) c.what = std::max(c.what, width(kind));
		for (const CouncilItem &item : PeepCouncilItems()) c.what = std::max(c.what, width(CouncilRowTitle(item)));
		c.what = std::min<int>(c.what, char_width * COUNCIL_WHAT_COLUMN_CHARS);
		c.pays = std::max({width(STR_COUNCIL_PAYS), CouncilPaysWidth(true, COUNCIL_WORTH_DIGITS), CouncilPaysStateWidth(COUNCIL_WORTH_DIGITS)});
		c.now = std::max({width(STR_COUNCIL_NOW), CouncilNowWidth(COUNCIL_COUNT_DIGITS), width(GetString(STR_COUNCILS_HEAD_MET, GetParamMaxDigits(1), GetParamMaxDigits(1)))});
		c.earned = std::max({width(STR_LOCAL_AUTHORITY_EARNED), CouncilEarnedWidth(COUNCIL_WORTH_DIGITS), width(HeadEarnedText(GetParamMaxDigits(COUNCIL_WORTH_DIGITS)))});
		this->FitHeldFigures();
	}

	/** Grows @p column to hold @p text, so a figure wider than the room kept for it narrows the what column rather than truncating. */
	static void FitFigure(int &column, const std::string &text)
	{
		column = std::max(column, static_cast<int>(GetStringBoundingBox(text).width));
	}

	/** Grows the figure columns to the figures every held item and every unfiltered group shows. */
	void FitHeldFigures()
	{
		Columns &c = this->columns;
		btree::btree_map<uint32_t, int64_t> town_earned;
		std::array<int64_t, COUNCIL_KINDS> kind_earned{};
		for (const CouncilItem &item : PeepCouncilItems()) {
			const Town *t = Town::GetIfValid(item.town);
			if (t == nullptr) continue;
			const int64_t earned = EarnedByViewer(item);
			FitFigure(c.pays, CouncilPaysCellOf(t, item, true).text);
			FitFigure(c.now, CouncilItemNow(item));
			FitFigure(c.earned, CouncilEarnedText(earned));
			town_earned[item.town.base()] += earned;
			kind_earned[to_underlying(item.kind)] += earned;
		}
		for (const auto &[town, earned] : town_earned) FitFigure(c.earned, HeadEarnedText(earned));
		for (const int64_t earned : kind_earned) FitFigure(c.earned, HeadEarnedText(earned));
	}

	/** Width the rows need for the chosen grouping, a town column only where items carry one. */
	int GetListWidth() const
	{
		const Columns &c = this->columns;
		const int gap = WidgetDimensions::scaled.hsep_wide;
		const int town_lead = c.fold + c.town + gap + c.character;
		const int item_lead = this->RowIndent(false) + (grouping == CouncilGrouping::Town ? 0 : c.town + gap) + c.what;
		const int lead = grouping == CouncilGrouping::None ? item_lead : std::max(town_lead, item_lead);
		return lead + c.pays + c.now + c.earned + 3 * gap;
	}

	/** The rects of the columns of a row spanning @p r: town, what, pays, now and earned, the lead starting @p indent pixels in. */
	std::array<Rect, 5> ColumnRects(const Rect &r, int indent, bool town) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		const int gap = WidgetDimensions::scaled.hsep_wide;
		const Columns &c = this->columns;
		const Rect earned = r.WithWidth(c.earned, !rtl);
		const Rect now = r.Indent(c.earned + gap, !rtl).WithWidth(c.now, !rtl);
		const Rect pays = r.Indent(c.earned + c.now + 2 * gap, !rtl).WithWidth(c.pays, !rtl);
		/* Figure columns grown past the window's width squeeze the names, which then truncate to nothing rather than overlap. */
		const Rect lead_room = r.Indent(c.earned + c.now + c.pays + 3 * gap, !rtl).Indent(indent, rtl);
		const int lead_width = std::max(0, lead_room.Width());
		const Rect lead = lead_room.WithWidth(lead_width, rtl);
		const int town_width = town ? std::min(c.town, lead_width) : 0;
		const Rect town_rect = lead.WithWidth(town_width, rtl);
		const Rect what = lead.Indent(std::min(lead_width, town ? c.town + gap : 0), rtl);
		return {town_rect, what, pays, now, earned};
	}

	void DrawHead(const Rect &r, const Row &row) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		const int text_y = r.top + (this->row_height - GetCharacterHeight(FontSize::Normal)) / 2;
		const int fold_y = r.top + (this->row_height - static_cast<int>(this->fold_size.height)) / 2;
		const Rect fold = r.WithWidth(this->fold_size.width, rtl);
		const SpriteID sprite = this->Folds().contains(row.group) ? SPR_CIRCLE_FOLDED : SPR_CIRCLE_UNFOLDED;
		DrawSprite(sprite, PAL_NONE, fold.left, fold_y);

		const auto [town_rect, what, pays, now, earned] = this->ColumnRects(r, this->RowIndent(true), false);
		if (grouping == CouncilGrouping::Town) {
			const Entry &entry = this->entries[row.entry];
			const Rect name = what.WithWidth(this->columns.town, rtl);
			DrawString(name.left, name.right, text_y, entry.town_name, TextColour::White);
			const Town *t = Town::GetIfValid(entry.item.town);
			const Rect character = what.Indent(this->columns.town + WidgetDimensions::scaled.hsep_wide, rtl);
			if (t != nullptr) DrawString(character.left, character.right, text_y, TownCharacterString(t->character), TextColour::Black);
		} else {
			DrawString(what.left, what.right, text_y, COUNCIL_KIND_NAMES[row.group], TextColour::White);
		}
		DrawString(now.left, now.right, text_y, GetString(STR_COUNCILS_HEAD_MET, row.met, row.items), TextColour::Black);
		DrawString(earned.left, earned.right, text_y, HeadEarnedText(row.earned), TextColour::Black, AlignmentH::End);
	}

	/** The column names over the rows, the lead's only where items carry a town column. */
	void DrawColumnHeads(const Rect &r) const
	{
		const int text_y = r.top + (this->row_height - GetCharacterHeight(FontSize::Normal)) / 2;
		const bool town_column = grouping != CouncilGrouping::Town;
		const auto [town_rect, what, pays, now, earned] = this->ColumnRects(r, this->RowIndent(false), town_column);
		if (town_column) {
			DrawString(town_rect.left, town_rect.right, text_y, STR_COUNCILS_COLUMN_TOWN);
			DrawString(what.left, what.right, text_y, STR_COUNCILS_COLUMN_WANTS);
		}
		DrawString(pays.left, pays.right, text_y, STR_COUNCIL_PAYS, TextColour::FromString, AlignmentH::End);
		DrawString(now.left, now.right, text_y, STR_COUNCIL_NOW);
		DrawString(earned.left, earned.right, text_y, STR_LOCAL_AUTHORITY_EARNED, TextColour::FromString, AlignmentH::End);
	}

	void DrawItem(const Rect &r, const Row &row) const
	{
		const Entry &entry = this->entries[row.entry];
		const Town *t = Town::GetIfValid(entry.item.town);
		if (t == nullptr) return;
		const int text_y = r.top + (this->row_height - GetCharacterHeight(FontSize::Normal)) / 2;
		const bool town_column = grouping != CouncilGrouping::Town;
		const auto [town_rect, what, pays, now, earned] = this->ColumnRects(r, this->RowIndent(false), town_column);
		if (town_column) DrawString(town_rect.left, town_rect.right, text_y, entry.town_name, TextColour::Black);
		DrawString(what.left, what.right, text_y, CouncilRowTitle(entry.item), TextColour::Black);
		const CouncilPaysCell cell = CouncilPaysCellOf(t, entry.item, true);
		DrawString(pays.left, pays.right, text_y, cell.text, cell.colour, AlignmentH::End);
		DrawString(now.left, now.right, text_y, CouncilItemNow(entry.item), CouncilNowColour(entry.item));
		DrawString(earned.left, earned.right, text_y, CouncilEarnedText(entry.earned), TextColour::FromString, AlignmentH::End);
	}

	void Rebuild()
	{
		if (this->picked.has_value() && !CouncilItemExists(*this->picked)) this->picked.reset();
		/* A removed town's index can come back as a new town, which should not open folded. */
		for (auto it = this->folded_towns.begin(); it != this->folded_towns.end();) {
			it = Town::IsValidID(*it) ? std::next(it) : this->folded_towns.erase(it);
		}
		RefreshCouncilHover();
		this->FitHeldFigures();
		this->Build();
		this->SetDirty();
	}

	/** The row under @p pt_y in the list, or nullptr. */
	const Row *RowAt(int pt_y) const
	{
		auto it = this->vscroll->GetScrolledItemFromWidget(this->rows, pt_y, this, WID_CCL_LIST, WidgetDimensions::scaled.framerect.top + this->row_height);
		return it == this->rows.end() ? nullptr : &*it;
	}

	/** The item whose Pays cell, a click on which opens its tender, is at @p pt in the list, or nullptr. */
	const CouncilItem *TenderItemAt(Point pt) const
	{
		const Row *row = this->RowAt(pt.y);
		if (row == nullptr || row->head) return nullptr;
		const CouncilItem &item = this->entries[row->entry].item;
		if (!HasCouncilTender(item)) return nullptr;
		const Rect list = this->GetWidget<NWidgetBase>(WID_CCL_LIST)->GetCurrentRect().Shrink(WidgetDimensions::scaled.framerect);
		const Rect pays = this->ColumnRects(list, this->RowIndent(false), grouping != CouncilGrouping::Town)[2];
		return pt.x >= pays.left && pt.x <= pays.right ? &item : nullptr;
	}

public:
	CouncilListWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc), filter_editbox(MAX_LENGTH_TOWN_NAME_CHARS * MAX_CHAR_LENGTH, MAX_LENGTH_TOWN_NAME_CHARS)
	{
		/* A month's reviews invalidate the list once per town that changes its items, and one rebuild covers them all. */
		this->invalidation_policy = WindowInvalidationPolicy::QueueSingle;
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_CCL_SCROLLBAR);
		this->FinishInitNested(window_number);
		this->querystrings[WID_CCL_FILTER] = &this->filter_editbox;
		this->filter_editbox.cancel_button = QueryString::ACTION_CLEAR;
		this->Build();
	}

	void OnInit() override
	{
		this->fold_size = maxdim(GetSpriteSize(SPR_CIRCLE_FOLDED), GetSpriteSize(SPR_CIRCLE_UNFOLDED));
		this->row_height = std::max<int>(GetCharacterHeight(FontSize::Normal), this->fold_size.height) + WidgetDimensions::scaled.vsep_normal;
		this->ComputeColumns();
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		switch (widget) {
			case WID_CCL_GROUP_BY: return GetString(COUNCIL_GROUPING_NAMES[to_underlying(grouping)]);
			case WID_CCL_SORT_BY: return GetString(COUNCIL_SORTING_NAMES[to_underlying(sorting)]);
			default: return this->Window::GetWidgetString(widget, stringid);
		}
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, const Dimension &padding, [[maybe_unused]] Dimension &fill, Dimension &resize) override
	{
		switch (widget) {
			case WID_CCL_GROUP_BY:
				size.width = std::max(size.width, GetStringListWidth(COUNCIL_GROUPING_NAMES) + padding.width);
				break;

			case WID_CCL_SORT_BY:
				size.width = std::max(size.width, GetStringListWidth(COUNCIL_SORTING_NAMES) + padding.width);
				break;

			case WID_CCL_SORT_ORDER: {
				Dimension d = GetStringBoundingBox(STR_BUTTON_SORT_BY);
				d.width += padding.width + Window::SortButtonWidth() * 2;
				d.height += padding.height;
				size = maxdim(size, d);
				break;
			}

			case WID_CCL_LIST: {
				const int width = this->GetListWidth();
				const int empty = std::max(GetStringBoundingBox(STR_COUNCILS_NONE).width, GetStringBoundingBox(STR_COUNCILS_NOTHING_MATCHES).width);
				size.width = std::max<uint>(size.width, std::max(width, empty) + padding.width);
				/* One more row for the column names. */
				size.height = std::max<uint>(size.height, (COUNCIL_LIST_ROWS + 1) * this->row_height + padding.height);
				resize.height = this->row_height;
				fill.height = this->row_height;
				break;
			}
		}
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget == WID_CCL_SORT_ORDER) {
			this->DrawSortButton(widget, SortsDescending(sorting) != flipped);
			return;
		}
		if (widget != WID_CCL_LIST) return;
		Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
		this->DrawColumnHeads(ir.WithHeight(this->row_height));
		ir.top += this->row_height;
		if (this->rows.empty()) {
			const int text_y = ir.top + (this->row_height - GetCharacterHeight(FontSize::Normal)) / 2;
			DrawString(ir.left, ir.right, text_y, this->any_items ? STR_COUNCILS_NOTHING_MATCHES : STR_COUNCILS_NONE);
			return;
		}
		auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->rows);
		for (auto it = first; it != last; ++it) {
			const Rect row = ir.WithHeight(this->row_height);
			if (it->head) {
				this->DrawHead(row, *it);
			} else {
				this->DrawItem(row, *it);
			}
			ir.top += this->row_height;
		}
	}

	void OnPaint() override
	{
		this->SetWidgetLoweredState(WID_CCL_UNMET, this->unmet_only);
		this->SetWidgetDisabledState(WID_CCL_MINE, !Company::IsValidID(_local_company));
		this->SetWidgetLoweredState(WID_CCL_MINE, this->IsMineOn());
		this->SetWidgetLoweredState(WID_CCL_TENDERS, this->tenders_only);
		this->DrawWidgets();
	}

	void OnClick(Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_CCL_GROUP_BY:
				ShowDropDownMenu(this, COUNCIL_GROUPING_NAMES, to_underlying(grouping), widget, 0, 0);
				break;

			case WID_CCL_SORT_BY:
				ShowDropDownMenu(this, COUNCIL_SORTING_NAMES, to_underlying(sorting), widget, 0, 0);
				break;

			case WID_CCL_SORT_ORDER:
				flipped = !flipped;
				this->Rebuild();
				break;

			case WID_CCL_UNMET:
				this->unmet_only = !this->unmet_only;
				this->Rebuild();
				break;

			case WID_CCL_MINE:
				this->mine = !this->mine;
				this->Rebuild();
				break;

			case WID_CCL_TENDERS:
				this->tenders_only = !this->tenders_only;
				this->vscroll->SetPosition(0);
				this->Rebuild();
				break;

			case WID_CCL_LIST: {
				const Row *row = this->RowAt(pt.y);
				if (row == nullptr) return;
				if (row->head) {
					const bool rtl = _current_text_dir == TD_RTL;
					const Rect ir = this->GetWidget<NWidgetBase>(widget)->GetCurrentRect().Shrink(WidgetDimensions::scaled.framerect);
					const Rect fold = ir.WithWidth(this->columns.fold, rtl);
					const bool on_fold = pt.x >= fold.left && pt.x <= fold.right;
					if (on_fold || grouping == CouncilGrouping::Kind) {
						btree::btree_set<uint32_t> &folds = this->Folds();
						if (!folds.erase(row->group)) folds.insert(row->group);
						this->Rebuild();
						return;
					}
					ShowCouncilWindow(TownID(row->group));
					return;
				}
				const CouncilItem &item = this->entries[row->entry].item;
				this->picked = item;
				SetCouncilHover(this, &item);
				if (this->TenderItemAt(pt) != nullptr) {
					ShowCouncilTender(item.town, item.kind);
					break;
				}
				ShowCouncilTarget(item);
				break;
			}
		}
	}

	bool OnTooltip(Point pt, WidgetID widget, TooltipCloseCondition close_cond) override
	{
		if (widget != WID_CCL_LIST || this->TenderItemAt(pt) == nullptr) return false;
		GuiShowTooltips(this, GetEncodedString(STR_COUNCIL_PAYS_TOOLTIP), close_cond);
		return true;
	}

	void OnMouseOver(Point pt, WidgetID widget) override
	{
		const Row *row = widget == WID_CCL_LIST && pt.x >= 0 ? this->RowAt(pt.y) : nullptr;
		const CouncilItem *item = row != nullptr && !row->head ? &this->entries[row->entry].item : nullptr;
		if (item == nullptr && this->picked.has_value()) item = &*this->picked;
		SetCouncilHover(this, item);
	}

	void Close(int data = 0) override
	{
		SetCouncilHover(this, nullptr);
		this->Window::Close(data);
	}

	void OnDropdownSelect(WidgetID widget, int index, int) override
	{
		switch (widget) {
			case WID_CCL_GROUP_BY: {
				grouping = static_cast<CouncilGrouping>(index);
				/* A grouping with a town column on its items needs more room, so the list widens for it on the user's pick, and never narrows. */
				const int short_by = this->GetListWidth() + WidgetDimensions::scaled.framerect.Horizontal() - static_cast<int>(this->GetWidget<NWidgetBase>(WID_CCL_LIST)->current_x);
				if (short_by > 0) ResizeWindow(this, short_by, 0);
				break;
			}

			case WID_CCL_SORT_BY:
				if (static_cast<CouncilSorting>(index) != sorting) flipped = false;
				sorting = static_cast<CouncilSorting>(index);
				break;

			default:
				return;
		}
		this->vscroll->SetPosition(0);
		this->Rebuild();
	}

	void OnEditboxChanged(WidgetID widget) override
	{
		if (widget != WID_CCL_FILTER) return;
		this->filter.SetFilterTerm(this->filter_editbox.text.GetText());
		this->vscroll->SetPosition(0);
		this->Rebuild();
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_CCL_LIST, WidgetDimensions::scaled.framerect.Vertical() + this->row_height);
	}

	/** Scroll the @p nth group head into view, then click its fold arrow as a player does, for the test console. Returns false past the last head. */
	bool ClickHeadFold(size_t nth)
	{
		size_t seen = 0;
		const auto head = std::ranges::find_if(this->rows, [&seen, nth](const Row &row) { return row.head && seen++ == nth; });
		if (head == this->rows.end()) return false;
		const int index = static_cast<int>(std::distance(this->rows.begin(), head));
		this->vscroll->ScrollTowards(index);
		const Rect list = this->GetWidget<NWidgetBase>(WID_CCL_LIST)->GetCurrentRect().Shrink(WidgetDimensions::scaled.framerect);
		const bool rtl = _current_text_dir == TD_RTL;
		const Rect fold = list.WithWidth(this->columns.fold, rtl);
		/* The first row sits under the column names. */
		const int y = list.top + (index - this->vscroll->GetPosition() + 1) * this->row_height + 1;
		this->OnClick({fold.left + 1, y}, WID_CCL_LIST, 1);
		return true;
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, bool gui_scope = true) override
	{
		if (gui_scope) this->Rebuild();
	}

	/* The main view moves, so the distances and their order go stale. */
	void OnHundredthTick() override
	{
		this->Rebuild();
	}
};

static WindowDesc _council_list_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "list_councils", 0, 0,
	WindowClass::CouncilList, WindowClass::None,
	{},
	_nested_council_list_widgets
);

void ShowCouncilsList()
{
	AllocateWindowDescFront<CouncilListWindow>(_council_list_desc, 0);
}

bool ClickCouncilListHeadFold(size_t nth)
{
	CouncilListWindow *w = dynamic_cast<CouncilListWindow *>(FindWindowById(WindowClass::CouncilList, 0));
	return w != nullptr && w->ClickHeadFold(nth);
}
