/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_list_gui.cpp The People list: how many people do what, and each by name (docs/ui/people-follow.md). Reads the peeps and changes none. */

#include "../stdafx.h"
#include "peep_list_gui.h"
#include "peep_gui.h"
#include "peep_line_badge.h"
#include "peep_line_list_gui.h"
#include "peep_list.h"
#include "peep_names.h"
#include "peep_route.h"
#include "peep_view.h"
#include "peep_world.h"
#include "../console_func.h"
#include "../core/geometry_func.hpp"
#include "../dropdown_common_type.h"
#include "../dropdown_func.h"
#include "../gfx_func.h"
#include "../gui.h"
#include "../hotkeys.h"
#include "../palette_func.h"
#include "../querystring_gui.h"
#include "../station_base.h"
#include "../string_func.h"
#include "../strings_func.h"
#include "../textbuf_gui.h"
#include "../town.h"
#include "../vehicle_base.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../zoom_func.h"
#include "../timer/timer.h"
#include "../timer/timer_window.h"
#include "../widgets/peep_widget.h"
#include "../table/strings.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <span>
#include <unordered_map>

#include "../safeguards.h"

enum class PeepColumn : uint8_t {
	Name,
	Doing,
	There,   ///< When the trip under way ends.
	Mood,
	RidesTo,
	For,
	Here,    ///< Whether the person lives in, works at or visits the building listed.
	Kind,    ///< What a group's people do.
	Where,
	People,
	Unhappy,
};

struct PeepColumnSpec {
	PeepColumn column;
	StringID label;
	int width;          ///< In interface pixels, the gap after it included.
	bool grows = false; ///< Takes the room a wider window adds.
	bool at_end = false;
	bool sorts = true;
};

static constexpr size_t COLUMN_COUNT = 4;
static constexpr int COLUMN_GAP = 6;
static constexpr int COLUMN_INSET = 2;
static constexpr int COLUMNS_WIDTH = 498;

using PeepColumns = std::array<PeepColumnSpec, COLUMN_COUNT>;

static constexpr PeepColumnSpec NAME_COLUMN{PeepColumn::Name, STR_PEEP_LIST_COLUMN_NAME, 160};
static constexpr PeepColumnSpec MOOD_COLUMN{PeepColumn::Mood, STR_PEEP_LIST_COLUMN_MOOD, 66, false, true};

static constexpr PeepColumns GROUP_COLUMNS = {{
	{PeepColumn::Kind, STR_PEEP_LIST_COLUMN_DOING, 76, false, false, false},
	{PeepColumn::Where, STR_PEEP_LIST_COLUMN_WHERE, 294, true, false, false},
	{PeepColumn::People, STR_PEEP_LIST_COLUMN_PEOPLE, 62, false, true, false},
	{PeepColumn::Unhappy, STR_PEEP_LIST_COLUMN_UNHAPPY, 66, false, true, false},
}};
static constexpr PeepColumns PEOPLE_COLUMNS = {{
	NAME_COLUMN,
	{PeepColumn::Doing, STR_PEEP_LIST_COLUMN_DOING, 212, true},
	{PeepColumn::There, STR_PEEP_LIST_COLUMN_THERE, 60, false, true, false},
	MOOD_COLUMN,
}};
static constexpr PeepColumns ABOARD_COLUMNS = {{
	NAME_COLUMN,
	{PeepColumn::RidesTo, STR_PEEP_LIST_COLUMN_GETS_OFF, 150, true},
	{PeepColumn::For, STR_PEEP_LIST_COLUMN_FOR, 122},
	MOOD_COLUMN,
}};
static constexpr PeepColumns WAITING_COLUMNS = {{
	NAME_COLUMN,
	{PeepColumn::RidesTo, STR_PEEP_LIST_COLUMN_RIDES_TO, 150, true},
	{PeepColumn::For, STR_PEEP_LIST_COLUMN_FOR, 122},
	MOOD_COLUMN,
}};
static constexpr PeepColumns BUILDING_COLUMNS = {{
	NAME_COLUMN,
	{PeepColumn::Here, STR_PEEP_LIST_COLUMN_HERE, 74},
	{PeepColumn::Doing, STR_PEEP_LIST_COLUMN_DOING, 198, true},
	MOOD_COLUMN,
}};

static constexpr bool FitsList(const PeepColumns &columns)
{
	int width = 0;
	for (const PeepColumnSpec &spec : columns) width += spec.width;
	return width == COLUMNS_WIDTH;
}
static_assert(FitsList(GROUP_COLUMNS) && FitsList(PEOPLE_COLUMNS) && FitsList(ABOARD_COLUMNS) && FitsList(WAITING_COLUMNS) && FitsList(BUILDING_COLUMNS),
		"a window that changes place or view keeps its width");

/** One group and how many are in it. */
struct PeepGroup {
	PeepGroupKey key{};
	uint32_t people = 0;
	uint32_t unhappy = 0;
};

/** A row of the groups view: a group, or the row that folds away the small groups of a kind. */
struct PeepGroupRow {
	PeepGroup group{};
	uint32_t folds = 0; ///< Groups the row folds, 0 on a group's own row.
};

/** A person and what the list sorts them by. */
struct SortedPeep {
	uint64_t key = 0;
	uint64_t name = 0;
	PeepListEntry entry{};
};

/** Each of @p keys in the order of its text, so a sort compares numbers. */
template <class Tkey, class Ttext>
static std::map<Tkey, uint32_t> RankByText(std::map<Tkey, uint32_t> &&keys, Ttext text_of)
{
	std::vector<std::pair<std::string, Tkey>> texts;
	for (const auto &[key, _] : keys) texts.emplace_back(text_of(key), key);
	std::ranges::sort(texts, [](const auto &a, const auto &b) {
		const int order = StrNaturalCompare(a.first, b.first);
		return order != 0 ? order < 0 : a.second < b.second;
	});
	for (uint32_t rank = 0; rank < texts.size(); rank++) keys[texts[rank].second] = rank;
	return std::move(keys);
}

struct PeepListWindow : Window {
	static constexpr uint MAX_NAME_CHARS = 48;
	static constexpr uint LIST_ROWS = 12;
	static constexpr uint32_t OPEN_GROUPS = 5; ///< Groups of a kind shown before the rest fold away, the biggest first.

	static constexpr std::chrono::milliseconds REFRESH_WAIT{1000};
	static constexpr std::chrono::seconds RANK_WAIT{10}; ///< Groups keep their order this long, so a row stays where the player aims.
	static constexpr size_t SORT_MARGIN = 200;           ///< Rows sorted around one that is asked for, since a whole map of names takes 30 ms.
	static constexpr int REFRESH_SHARE = 50;             ///< A refresh that takes long waits this many times its own length.

	/** Choices of the doing dropdown before the kinds. */
	static constexpr int CHOICE_ANYTHING = 0;
	static constexpr int CHOICE_EVERYONE = 1;
	static constexpr int CHOICE_KINDS = 2;
	/** Choices of the place dropdown before the towns. */
	static constexpr int CHOICE_MAP = 0;
	static constexpr int CHOICE_OPENED = 1;
	static constexpr int CHOICE_TOWNS = 2;

	PeepListPlace place{};
	TownID local_town = TownID::Invalid(); ///< The town #place is in, whose stops go by their own names.
	PeepListPlace opened_from{}; ///< The vehicle, stop or building the list was opened on, kept as a choice.
	bool everyone = false;   ///< List people though nothing filters them.
	std::optional<PeepDoing> doing;
	std::optional<PeepGroupKey> group;
	PeepColumn sort = PeepColumn::Name;
	bool descending = false;

	Scrollbar *scroll = nullptr;
	int groups_position = 0; ///< Where the groups were scrolled to before the names took their place.
	bool scrolled_names = false; ///< Whether the scrollbar is at a place in the names.
	std::vector<PeepListEntry> people;
	mutable std::vector<SortedPeep> names; ///< In order only from #sorted_from to #sorted_to, so read through #PersonAt.
	mutable size_t sorted_from = 0;
	mutable size_t sorted_to = 0;
	std::vector<PeepGroup> groups; ///< In the order last ranked.
	std::vector<PeepGroupRow> group_rows;
	std::array<bool, to_underlying(PeepDoing::End)> unfolded{};
	mutable std::unordered_map<uint32_t, std::array<PeepBadgeText, COLUMN_COUNT>> cells; ///< The texts of the people drawn since the last refresh.
	int hovered = -1; ///< The row on screen under the mouse.
	QueryString find_box{MAX_NAME_CHARS * MAX_CHAR_LENGTH, MAX_NAME_CHARS};
	PeepNameFilter find{};

	std::chrono::steady_clock::time_point refreshed{};
	std::chrono::steady_clock::time_point rank_at{};
	mutable std::chrono::steady_clock::duration refresh_cost{}; ///< What the last refresh took, with the sorts and row texts drawn since.

	PeepListWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->CreateNestedTree();
		this->scroll = this->GetScrollbar(WID_PL_SCROLLBAR);
		this->querystrings[WID_PL_FIND] = &this->find_box;
		this->find_box.cancel_button = QueryString::ACTION_CLEAR;
		this->find_box.hint = STR_PEEP_LIST_FIND;
		this->FinishInitNested(number);
	}

	bool ShowsNames() const
	{
		return this->everyone || this->doing.has_value() || this->group.has_value() || !this->find.IsEmpty();
	}

	const PeepColumns &Columns() const
	{
		if (!this->ShowsNames()) return GROUP_COLUMNS;
		if (std::holds_alternative<VehicleID>(this->place)) return ABOARD_COLUMNS;
		if (std::holds_alternative<StationID>(this->place)) return WAITING_COLUMNS;
		if (std::holds_alternative<TileIndex>(this->place)) return BUILDING_COLUMNS;
		return PEOPLE_COLUMNS;
	}

	/** List who is at @p place. A vehicle, stop or building opens on names, a town or the whole map on groups. */
	void Show(const PeepListPlace &place)
	{
		const bool small_place = !std::holds_alternative<std::monostate>(place) && !std::holds_alternative<TownID>(place);
		this->place = place;
		if (small_place) this->opened_from = place;
		this->unfolded = {};
		this->scroll->SetPosition(0);
		this->groups_position = 0;
		this->sort = PeepColumn::Name;
		this->descending = false;
		this->ClearFind();
		this->SetFilter(small_place, std::nullopt, std::nullopt);
	}

	void ClearFind()
	{
		this->find_box.text.DeleteAll();
		this->find.SetTerm({});
		this->SetWidgetDirty(WID_PL_FIND);
	}

	/** Show the groups, or with a filter or @p everyone the names, from the top. */
	void SetFilter(bool everyone, std::optional<PeepDoing> doing, std::optional<PeepGroupKey> group)
	{
		this->everyone = everyone;
		this->doing = doing;
		this->group = group;
		this->Relist();
	}

	/** Drop @p gone from the place filter, and close when it is the place listed. */
	void Forget(const PeepListPlace &gone)
	{
		if (this->opened_from == gone) this->opened_from = {};
		if (this->place == gone) this->Close();
	}

	/** List again for another place or filter. The groups open where they were left. */
	void Relist()
	{
		const auto has_sort = [this](const PeepColumnSpec &spec) { return spec.column == this->sort; };
		if (this->ShowsNames() && std::ranges::none_of(this->Columns(), has_sort)) {
			this->sort = PeepColumn::Name;
			this->descending = false;
		}
		if (!this->scrolled_names) this->groups_position = this->scroll->GetPosition();
		this->scrolled_names = this->ShowsNames();
		this->rank_at = {};
		this->Refresh();
		this->scroll->SetPosition(this->scrolled_names ? 0 : this->groups_position);
	}

	void Refresh()
	{
		if (!IsPeepPlaceValid(this->place)) {
			this->Close();
			return;
		}
		const auto start = std::chrono::steady_clock::now();
		this->local_town = PeepPlaceTown(this->place);
		CollectPeople(this->place, this->people);
		this->cells.clear();
		if (this->ShowsNames()) {
			this->ListNames();
		} else {
			this->ListGroups(start);
		}
		this->scroll->SetCount(this->RowCount());
		this->SetWidgetDisabledState(WID_PL_BACK, !this->ShowsNames());
		this->SetDirty();
		this->refreshed = std::chrono::steady_clock::now();
		this->refresh_cost = this->refreshed - start;
	}

	bool IsRefreshDue() const
	{
		const auto wait = std::max<std::chrono::steady_clock::duration>(REFRESH_WAIT, this->refresh_cost * REFRESH_SHARE);
		return std::chrono::steady_clock::now() >= this->refreshed + wait;
	}

	size_t RowCount() const
	{
		return this->ShowsNames() ? this->names.size() : this->group_rows.size();
	}

	bool IsListed(const PeepListEntry &entry)
	{
		if (this->doing.has_value() && entry.group.doing != *this->doing) return false;
		if (this->group.has_value() && entry.group != *this->group) return false;
		return this->find.IsEmpty() || this->find.Matches(entry.peep);
	}

	void ListNames()
	{
		this->names.clear();
		for (const PeepListEntry &entry : this->people) {
			if (this->IsListed(entry)) this->names.push_back({0, PeepNameOrder(entry.peep), entry});
		}
		this->FillSortKeys();
		this->sorted_from = this->sorted_to = 0;
	}

	const PeepListEntry &PersonAt(size_t row) const
	{
		if (row < this->sorted_from || row >= this->sorted_to) {
			const auto start = std::chrono::steady_clock::now();
			this->SortAround(row);
			this->refresh_cost += std::chrono::steady_clock::now() - start;
		}
		return this->names[row].entry;
	}

	void SortAround(size_t row) const
	{
		const auto before = [down = this->descending](const SortedPeep &a, const SortedPeep &b) {
			if (a.key != b.key) return down ? a.key > b.key : a.key < b.key;
			return a.name != b.name ? a.name < b.name : a.entry.peep < b.entry.peep;
		};
		this->sorted_from = row - std::min(row, SORT_MARGIN);
		this->sorted_to = std::min(this->names.size(), row + SORT_MARGIN);
		const auto from = this->names.begin() + this->sorted_from;
		const auto to = this->names.begin() + this->sorted_to;
		std::ranges::nth_element(this->names, from, before);
		if (to != this->names.end()) std::nth_element(from, to, this->names.end(), before);
		std::sort(from, to, before);
	}

	/** Key each name by the string @p word_of gives its person, in the order those read. */
	template <class Tword>
	void RankByWord(Tword word_of)
	{
		std::map<StringID, uint32_t> ranks;
		for (const SortedPeep &peep : this->names) ranks.try_emplace(word_of(peep.entry));
		ranks = RankByText(std::move(ranks), [](StringID word) { return GetString(word); });
		for (SortedPeep &peep : this->names) peep.key = ranks.at(word_of(peep.entry));
	}

	void FillSortKeys()
	{
		switch (this->sort) {
			case PeepColumn::Doing: {
				std::map<PeepGroupKey, uint32_t> ranks;
				for (const SortedPeep &peep : this->names) ranks.try_emplace(peep.entry.group);
				ranks = RankByText(std::move(ranks), [this](const PeepGroupKey &group) { return PeepGroupLabel(group, this->local_town); });
				for (SortedPeep &peep : this->names) peep.key = static_cast<uint64_t>(peep.entry.group.doing) << 32 | ranks.at(peep.entry.group);
				break;
			}
			case PeepColumn::RidesTo: {
				std::map<RideEnd, uint32_t> ranks;
				for (const SortedPeep &peep : this->names) ranks.try_emplace(RideEndOf(peep.entry));
				ranks = RankByText(std::move(ranks), [this](const RideEnd &end) { return this->RideEndText(end); });
				for (SortedPeep &peep : this->names) peep.key = ranks.at(RideEndOf(peep.entry));
				break;
			}
			case PeepColumn::For: this->RankByWord([](const PeepListEntry &entry) { return PeepTravelsFor(entry); }); break;
			case PeepColumn::Here:
				this->RankByWord([place = std::get<TileIndex>(this->place)](const PeepListEntry &entry) { return PeepHereFor(entry.peep, place); });
				break;
			case PeepColumn::Mood:
				for (SortedPeep &peep : this->names) peep.key = peep.entry.happiness;
				break;
			default:
				for (SortedPeep &peep : this->names) peep.key = peep.name;
				break;
		}
	}

	void ListGroups(std::chrono::steady_clock::time_point now)
	{
		std::map<PeepGroupKey, PeepGroup> counts;
		PeepGroup *last = nullptr;
		for (const PeepListEntry &entry : this->people) {
			if (last == nullptr || last->key != entry.group) {
				last = &counts[entry.group];
				last->key = entry.group;
			}
			last->people++;
			if (entry.happiness < PEEP_UNHAPPY_BELOW) last->unhappy++;
		}

		const bool first = this->rank_at == std::chrono::steady_clock::time_point{};
		if (first || (now >= this->rank_at && this->hovered < 0)) {
			this->groups.clear();
			for (const auto &[_, group] : counts) this->groups.push_back(group);
			std::ranges::sort(this->groups, [](const PeepGroup &a, const PeepGroup &b) {
				if (a.key.doing != b.key.doing) return a.key.doing < b.key.doing;
				return a.people != b.people ? a.people > b.people : a.key < b.key;
			});
			this->rank_at = now + RANK_WAIT;
		} else {
			for (PeepGroup &group : this->groups) {
				const auto count = counts.find(group.key);
				group = count != counts.end() ? count->second : PeepGroup{group.key};
				if (count != counts.end()) counts.erase(count);
			}
			/* Those new since the last ranking go last of their kind. */
			for (const auto &[key, group] : counts) this->groups.insert(std::ranges::upper_bound(this->groups, key.doing, {}, [](const PeepGroup &g) { return g.key.doing; }), group);
		}
		this->FoldGroups();
	}

	/** Lay out the rows of #groups, with the groups of each kind past the first few folded unless the player opened it. */
	void FoldGroups()
	{
		this->group_rows.clear();
		for (auto kind = this->groups.begin(); kind != this->groups.end();) {
			const PeepDoing doing = kind->key.doing;
			const auto end = std::find_if(kind, this->groups.end(), [doing](const PeepGroup &group) { return group.key.doing != doing; });
			/* A row that folds one group takes that group's room. */
			const bool folds = static_cast<uint32_t>(end - kind) > OPEN_GROUPS + 1;
			const auto open_end = folds ? kind + OPEN_GROUPS : end;
			for (auto it = kind; it != open_end; ++it) this->group_rows.push_back({*it});
			if (folds) {
				PeepGroupRow fold{.group = {.key = {doing}}, .folds = static_cast<uint32_t>(end - open_end)};
				for (auto it = open_end; it != end; ++it) {
					fold.group.people += it->people;
					fold.group.unhappy += it->unhappy;
				}
				this->group_rows.push_back(fold);
				if (this->unfolded[to_underlying(doing)]) {
					for (auto it = open_end; it != end; ++it) this->group_rows.push_back({*it});
				}
			}
			kind = end;
		}
	}

	/** Where a ride ends: at a stop, or at a place for a company van or a boat out to a site at sea. */
	using RideEnd = std::pair<StationID, TileIndex>;

	static RideEnd RideEndOf(const PeepListEntry &entry)
	{
		if (const std::optional<PeepSeaCrew> crew = PeepSeaCrewOf(entry.peep); crew.has_value() && crew->TakesBoat()) return {StationID::Invalid(), crew->Homeward() ? crew->shore : crew->site};
		const Peep &peep = _peep_world.peeps[entry.peep];
		return {entry.alight, peep.state == PeepState::InVan ? peep.target : INVALID_TILE};
	}

	std::string RideEndText(const RideEnd &end) const
	{
		if (const Station *st = Station::GetIfValid(end.first); st != nullptr) return PeepStopName(st, this->local_town);
		return end.second != INVALID_TILE ? PeepPlaceName(end.second, this->local_town).value : std::string{};
	}

	std::string DoingChoiceText() const
	{
		if (this->group.has_value()) return PeepGroupLabel(*this->group, this->local_town);
		if (this->doing.has_value()) return GetString(PeepDoingString(*this->doing));
		return GetString(this->everyone ? STR_PEEP_LIST_EVERYONE : STR_PEEP_LIST_ANYTHING);
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_PL_PLACE) return PeepPlaceLabel(this->place);
		if (widget == WID_PL_DOING) return this->DoingChoiceText();
		return this->Window::GetWidgetString(widget, stringid);
	}

	int RowHeight() const
	{
		return this->GetWidget<NWidgetBase>(WID_PL_LIST)->resize_y;
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, Dimension &fill, Dimension &resize) override
	{
		if (widget == WID_PL_HEADER) {
			size.height = GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.framerect.Vertical();
			return;
		}
		if (widget != WID_PL_LIST) return;
		const int row = GetCharacterHeight(FontSize::Normal) + ScaleGUITrad(2);
		resize.height = row;
		fill.height = row;
		size.width = ScaleGUITrad(COLUMNS_WIDTH + COLUMN_INSET);
		size.height = LIST_ROWS * row + WidgetDimensions::scaled.framerect.Vertical();
	}

	void OnResize() override
	{
		this->scroll->SetCapacityFromWidget(this, WID_PL_LIST, WidgetDimensions::scaled.framerect.Vertical());
	}

	/** Where each column's text goes on the row @p row of the list's width. */
	std::array<Rect, COLUMN_COUNT> ColumnRects(const Rect &row) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		const int spare = std::max(0, row.Width() - ScaleGUITrad(COLUMNS_WIDTH + COLUMN_INSET));
		Rect rest = row.Indent(ScaleGUITrad(COLUMN_INSET), rtl);
		std::array<Rect, COLUMN_COUNT> rects;
		for (size_t i = 0; i < COLUMN_COUNT; i++) {
			const PeepColumnSpec &spec = this->Columns()[i];
			const int width = ScaleGUITrad(spec.width) + (spec.grows ? spare : 0);
			rects[i] = rest.WithWidth(width - ScaleGUITrad(COLUMN_GAP), rtl);
			rest = rest.Indent(width, rtl);
		}
		return rects;
	}

	static void DrawCell(const Rect &r, const PeepBadgeText &cell, ExtendedTextColour colour, AlignmentH align = AlignmentH::Start)
	{
		Rect text = r;
		if (cell.badge.has_value()) {
			const bool rtl = _current_text_dir == TD_RTL;
			const Dimension badge = LineBadgeSize(*cell.badge);
			DrawLineBadge(r.WithWidth(badge.width, rtl).CentreToHeight(badge.height), *cell.badge);
			text = r.Indent(badge.width + WidgetDimensions::scaled.hsep_normal, rtl);
		}
		DrawString(text.CentreToHeight(GetCharacterHeight(FontSize::Normal)), cell.text, colour, align);
	}

	void DrawHeader(const Rect &r) const
	{
		/* The list is narrower than its header by the scrollbar. */
		const Rect list = this->GetWidget<NWidgetBase>(WID_PL_LIST)->GetCurrentRect();
		const std::array<Rect, COLUMN_COUNT> rects = this->ColumnRects(Rect{list.left, r.top, list.right, r.bottom});
		for (size_t i = 0; i < COLUMN_COUNT; i++) {
			const PeepColumnSpec &spec = this->Columns()[i];
			const bool sorted = this->ShowsNames() && spec.column == this->sort;
			const StringID label = !sorted ? spec.label : this->descending ? STR_PEEP_LIST_SORTED_DOWN : STR_PEEP_LIST_SORTED_UP;
			const std::string text = sorted ? GetString(label, spec.label) : GetString(label);
			DrawCell(rects[i], {std::nullopt, text}, TextColour::Black, spec.at_end ? AlignmentH::End : AlignmentH::Start);
		}
	}

	PeepBadgeText CellText(const PeepListEntry &entry, PeepColumn column) const
	{
		switch (column) {
			case PeepColumn::Name: return {std::nullopt, PeepName(entry.peep)};
			case PeepColumn::Doing: return PeepDoingText(entry, this->local_town);
			case PeepColumn::There: {
				if (const PeepState state = _peep_world.peeps[entry.peep].state; !IsPeepUnderway(state) && state != PeepState::Driven) return {};
				const PeepTripPlan plan = PlanPeepTrip(entry.peep, ShownPeepHolder(entry.peep));
				return {std::nullopt, plan.there.has_value() ? PeepClockText(*plan.there) : std::string{}};
			}
			case PeepColumn::Mood: return {std::nullopt, GetString(PeepMoodWord(entry.happiness))};
			case PeepColumn::RidesTo: return {std::nullopt, this->RideEndText(RideEndOf(entry))};
			case PeepColumn::For: return {std::nullopt, PeepTravelsForText(entry)};
			case PeepColumn::Here: return {std::nullopt, GetString(PeepHereFor(entry.peep, std::get<TileIndex>(this->place)))};
			default: return {};
		}
	}

	/** The texts of the person @p entry, kept until the next refresh. Blank for one who moved away since the last. */
	const std::array<PeepBadgeText, COLUMN_COUNT> &CellsOf(const PeepListEntry &entry) const
	{
		const auto [it, fresh] = this->cells.try_emplace(entry.peep);
		if (!fresh || _peep_world.peeps[entry.peep].state == PeepState::Free) return it->second;
		const auto start = std::chrono::steady_clock::now();
		for (size_t i = 0; i < COLUMN_COUNT; i++) it->second[i] = this->CellText(entry, this->Columns()[i].column);
		this->refresh_cost += std::chrono::steady_clock::now() - start;
		return it->second;
	}

	void DrawPerson(const Rect &row, const PeepListEntry &entry, ExtendedTextColour colour) const
	{
		const std::array<Rect, COLUMN_COUNT> rects = this->ColumnRects(row);
		const std::array<PeepBadgeText, COLUMN_COUNT> &texts = this->CellsOf(entry);
		for (size_t i = 0; i < COLUMN_COUNT; i++) DrawCell(rects[i], texts[i], colour, this->Columns()[i].at_end ? AlignmentH::End : AlignmentH::Start);
	}

	void DrawGroup(const Rect &row, const PeepGroupRow &group, ExtendedTextColour colour) const
	{
		const auto [kind, where, people, unhappy] = this->ColumnRects(row);
		DrawCell(kind, {std::nullopt, GetString(PeepDoingString(group.group.key.doing))}, colour);
		if (group.folds > 0) {
			const bool rtl = _current_text_dir == TD_RTL;
			const int button = FoldButtonSize();
			DrawFoldButton(where.WithWidth(button, rtl).CentreToHeight(button), Colours::Brown, this->unfolded[to_underlying(group.group.key.doing)]);
			DrawCell(where.Indent(button + WidgetDimensions::scaled.hsep_normal, rtl), {std::nullopt, GetString(STR_PEEP_LIST_MORE, group.folds)}, colour);
		} else {
			DrawCell(where, PeepGroupWhere(group.group.key, this->local_town), colour);
		}
		DrawCell(people, {std::nullopt, GetString(STR_JUST_COMMA, group.group.people)}, colour, AlignmentH::End);
		DrawCell(unhappy, {std::nullopt, GetString(STR_JUST_COMMA, group.group.unhappy)}, colour, AlignmentH::End);
	}

	/** What an empty list says. */
	StringID EmptyText() const
	{
		if (!this->people.empty()) return this->find.IsEmpty() ? STR_PEEP_LIST_NONE_DOING : STR_PEEP_LIST_NONE_NAMED;
		if (std::holds_alternative<VehicleID>(this->place)) return STR_PEEP_LIST_NONE_ABOARD;
		if (std::holds_alternative<StationID>(this->place)) return STR_PEEP_LIST_NONE_WAITING;
		return std::holds_alternative<TileIndex>(this->place) ? STR_PEEP_LIST_NONE_HERE : STR_PEEP_LIST_NONE_LIVE;
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget == WID_PL_HEADER) return this->DrawHeader(r);
		if (widget != WID_PL_LIST) return;
		Rect row = r.Shrink(0, WidgetDimensions::scaled.framerect.top).WithHeight(this->RowHeight());
		const size_t count = this->RowCount();
		if (count == 0) {
			DrawString(row.Indent(ScaleGUITrad(COLUMN_INSET), _current_text_dir == TD_RTL).CentreToHeight(GetCharacterHeight(FontSize::Normal)), this->EmptyText(), TextColour::Black);
			return;
		}
		const size_t first = this->scroll->GetPosition();
		const size_t last = std::min<size_t>(count, first + this->scroll->GetCapacity());
		for (size_t i = first; i < last; i++) {
			const bool lit = static_cast<int>(i - first) == this->hovered;
			if (lit) GfxFillRect(row.Shrink(WidgetDimensions::scaled.bevel.left, 0), GetColourGradient(Colours::Brown, Shade::Lighter));
			const ExtendedTextColour colour = lit ? ExtendedTextColour{TextColour::White, ExtendedTextColourFlag::Forced} : ExtendedTextColour{TextColour::Black};
			if (this->ShowsNames()) {
				this->DrawPerson(row, this->PersonAt(i), colour);
			} else {
				this->DrawGroup(row, this->group_rows[i], colour);
			}
			row = row.Translate(0, this->RowHeight());
		}
	}

	/** The row on screen at window height @p y, -1 off the rows. */
	int VisibleRowAt(int y) const
	{
		const int top = this->GetWidget<NWidgetBase>(WID_PL_LIST)->pos_y + WidgetDimensions::scaled.framerect.top;
		if (y < top) return -1;
		const int row = (y - top) / this->RowHeight();
		const int shown = std::min<int>(this->scroll->GetCapacity(), static_cast<int>(this->RowCount()) - this->scroll->GetPosition());
		return row < shown ? row : -1;
	}

	void OnMouseOver(Point pt, WidgetID widget) override
	{
		const int row = widget == WID_PL_LIST ? this->VisibleRowAt(pt.y) : -1;
		if (row == this->hovered) return;
		this->hovered = row;
		this->SetWidgetDirty(WID_PL_LIST);
	}

	bool OnTooltip([[maybe_unused]] Point pt, WidgetID widget, TooltipCloseCondition close_cond) override
	{
		if (widget != WID_PL_HEADER || !this->ShowsNames()) return false;
		GuiShowTooltips(this, GetEncodedString(STR_PEEP_LIST_SORT_TOOLTIP), close_cond);
		return true;
	}

	void ShowPlaceChoices()
	{
		DropDownList list;
		for (const Town *t : Town::Iterate()) list.push_back(MakeDropDownListStringItem(GetString(STR_TOWN_NAME, t->index), t->index.base() + CHOICE_TOWNS));
		std::ranges::sort(list, DropDownListStringItem::NatSortFunc);
		const bool opened_choice = !std::holds_alternative<std::monostate>(this->opened_from) && IsPeepPlaceValid(this->opened_from);
		if (opened_choice) list.insert(list.begin(), MakeDropDownListStringItem(PeepPlaceLabel(this->opened_from), CHOICE_OPENED));
		list.insert(list.begin(), MakeDropDownListStringItem(STR_PEEP_LIST_PLACE_MAP, CHOICE_MAP));
		int selected = CHOICE_OPENED;
		if (std::holds_alternative<std::monostate>(this->place)) selected = CHOICE_MAP;
		if (const TownID *town = std::get_if<TownID>(&this->place)) selected = town->base() + CHOICE_TOWNS;
		ShowDropDownList(this, std::move(list), selected, WID_PL_PLACE, 0, DropDownOption::Filterable);
	}

	void ShowDoingChoices()
	{
		DropDownList list;
		list.push_back(MakeDropDownListStringItem(STR_PEEP_LIST_ANYTHING, CHOICE_ANYTHING));
		list.push_back(MakeDropDownListStringItem(STR_PEEP_LIST_EVERYONE, CHOICE_EVERYONE));
		for (int kind = 0; kind < to_underlying(PeepDoing::End); kind++) list.push_back(MakeDropDownListStringItem(PeepDoingString(static_cast<PeepDoing>(kind)), kind + CHOICE_KINDS));
		int selected = this->everyone ? CHOICE_EVERYONE : CHOICE_ANYTHING;
		if (this->doing.has_value()) selected = to_underlying(*this->doing) + CHOICE_KINDS;
		if (this->group.has_value()) selected = to_underlying(this->group->doing) + CHOICE_KINDS;
		ShowDropDownList(this, std::move(list), selected, WID_PL_DOING);
	}

	void OnDropdownSelect(WidgetID widget, int index, [[maybe_unused]] int click_result) override
	{
		if (widget == WID_PL_DOING) {
			if (index >= CHOICE_KINDS) return this->SetFilter(false, static_cast<PeepDoing>(index - CHOICE_KINDS), std::nullopt);
			return this->SetFilter(index == CHOICE_EVERYONE, std::nullopt, std::nullopt);
		}
		if (widget != WID_PL_PLACE) return;
		if (index == CHOICE_MAP) return this->Show({});
		if (index == CHOICE_OPENED) return this->Show(this->opened_from);
		const TownID town{static_cast<TownID::BaseType>(index - CHOICE_TOWNS)};
		if (Town::IsValidID(town)) this->Show(town);
	}

	void ClickHeader(int x)
	{
		if (!this->ShowsNames()) return;
		const std::array<Rect, COLUMN_COUNT> rects = this->ColumnRects(this->GetWidget<NWidgetBase>(WID_PL_LIST)->GetCurrentRect());
		for (size_t i = 0; i < COLUMN_COUNT; i++) {
			const PeepColumnSpec &spec = this->Columns()[i];
			if (x < rects[i].left || x > rects[i].right || !spec.sorts) continue;
			this->descending = spec.column == this->sort && !this->descending;
			this->sort = spec.column;
			this->Relist();
		}
	}

	void ClickRow(size_t nth)
	{
		if (nth >= this->RowCount()) return;
		if (this->ShowsNames()) {
			ShowPeepWindow(this->PersonAt(nth).peep);
			return;
		}
		const PeepGroupRow row = this->group_rows[nth];
		if (row.folds == 0) return this->SetFilter(false, std::nullopt, row.group.key);
		bool &open = this->unfolded[to_underlying(row.group.key.doing)];
		open = !open;
		this->FoldGroups();
		this->scroll->SetCount(this->RowCount());
		this->SetDirty();
	}

	void OnClick(Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_PL_PLACE: this->ShowPlaceChoices(); break;
			case WID_PL_DOING: this->ShowDoingChoices(); break;
			case WID_PL_HEADER: this->ClickHeader(pt.x); break;
			case WID_PL_BACK:
				this->ClearFind();
				this->SetFilter(false, std::nullopt, std::nullopt);
				break;
			case WID_PL_LIST:
				if (const int row = this->VisibleRowAt(pt.y); row >= 0) this->ClickRow(static_cast<size_t>(this->scroll->GetPosition() + row));
				break;
			default: break;
		}
	}

	void OnEditboxChanged(WidgetID widget) override
	{
		if (widget != WID_PL_FIND) return;
		this->find.SetTerm(this->find_box.text.GetText());
		this->Relist();
	}

	const IntervalTimer<TimerWindow> refresh_interval = {TimeType::Milliseconds(250), [this](auto) {
		if (!this->IsShaded() && this->IsRefreshDue()) this->Refresh();
	}};

	void Print() const
	{
		IConsolePrint(CC_INFO, "peeplist,{},{},people {},rows {},position {},refresh {} us", PeepPlaceLabel(this->place), this->DoingChoiceText(), this->people.size(), this->RowCount(),
				this->scroll->GetPosition(), std::chrono::duration_cast<std::chrono::microseconds>(this->refresh_cost).count());
		const Rect list = this->GetWidget<NWidgetBase>(WID_PL_LIST)->GetCurrentRect();
		const size_t first = this->scroll->GetPosition();
		const size_t last = std::min<size_t>(this->RowCount(), first + this->scroll->GetCapacity());
		const auto cell_text = [](const PeepBadgeText &cell) { return cell.badge.has_value() ? fmt::format("[{}] {}", cell.badge->text, cell.text) : cell.text; };
		for (size_t i = first; i < last; i++) {
			const int x = this->left + (list.left + list.right) / 2;
			const int y = this->top + list.top + WidgetDimensions::scaled.framerect.top + static_cast<int>(i - first) * this->RowHeight() + this->RowHeight() / 2;
			if (this->ShowsNames()) {
				const std::array<PeepBadgeText, COLUMN_COUNT> &texts = this->CellsOf(this->PersonAt(i));
				IConsolePrint(CC_INFO, "peeplistrow,{},{},{},{}|{}|{}|{}", x, y, this->PersonAt(i).peep, cell_text(texts[0]), cell_text(texts[1]), cell_text(texts[2]), cell_text(texts[3]));
				continue;
			}
			const PeepGroupRow &row = this->group_rows[i];
			const std::string where = row.folds > 0 ? GetString(STR_PEEP_LIST_MORE, row.folds) : cell_text(PeepGroupWhere(row.group.key, this->local_town));
			IConsolePrint(CC_INFO, "peeplistgroup,{},{},{}|{}|{}|{}", x, y, GetString(PeepDoingString(row.group.key.doing)), where, row.group.people, row.group.unhappy);
		}
		if (this->RowCount() == 0) IConsolePrint(CC_INFO, "peeplistempty,{}", GetString(this->EmptyText()));
		static constexpr std::pair<PeepListWidgets, std::string_view> WIDGETS[] = {{WID_PL_PLACE, "place"}, {WID_PL_BACK, "back"}, {WID_PL_DOING, "doing"}, {WID_PL_FIND, "find"}, {WID_PL_HEADER, "header"}};
		for (const auto &[widget, name] : WIDGETS) {
			const Rect r = this->GetWidget<NWidgetBase>(widget)->GetCurrentRect();
			IConsolePrint(CC_INFO, "peeplistwidget,{},{},{},{}", name, this->left + (r.left + r.right) / 2, this->top + (r.top + r.bottom) / 2, this->IsWidgetDisabled(widget) ? "disabled" : "enabled");
		}
	}

	static inline HotkeyList hotkeys{"peeplist", {
		Hotkey('F', "focus_filter_box", WID_PL_FIND),
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_peep_list_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_PL_CAPTION), SetStringTip(STR_PEEP_LIST_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_DROPDOWN, Colours::Brown, WID_PL_PLACE), SetMinimalSize(210, 12), SetToolTip(STR_PEEP_LIST_PLACE_TOOLTIP),
		NWidget(WWT_PUSHARROWBTN, Colours::Brown, WID_PL_BACK), SetMinimalSize(12, 12), SetArrowWidgetTypeTip(ArrowWidgetType::Decrease, STR_PEEP_LIST_BACK_TOOLTIP),
		NWidget(WWT_DROPDOWN, Colours::Brown, WID_PL_DOING), SetMinimalSize(150, 12), SetToolTip(STR_PEEP_LIST_DOING_TOOLTIP),
		NWidget(WWT_EDITBOX, Colours::Brown, WID_PL_FIND), SetMinimalSize(120, 0), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_PEEP_LIST_FIND, STR_PEEP_LIST_FIND_TOOLTIP),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_PL_HEADER), SetFill(1, 0), SetResize(1, 0), EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Brown, WID_PL_LIST), SetFill(1, 1), SetResize(1, 1), SetToolTip(STR_PEEP_LIST_TOOLTIP), SetScrollbar(WID_PL_SCROLLBAR), EndContainer(),
		NWidget(NWID_VERTICAL),
			NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_PL_SCROLLBAR),
			NWidget(WWT_RESIZEBOX, Colours::Brown),
		EndContainer(),
	EndContainer(),
};

static WindowDesc _peep_list_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "list_peeps", 0, 0,
	WindowClass::PeepList, WindowClass::None,
	{},
	_nested_peep_list_widgets,
	&PeepListWindow::hotkeys
);

static PeepListWindow *FindPeepList()
{
	return static_cast<PeepListWindow *>(FindWindowById(WindowClass::PeepList, 0));
}

void ShowPeepListWindow(const PeepListPlace &place)
{
	if (!IsPeepPlaceValid(place)) return;
	AllocateWindowDescFront<PeepListWindow>(_peep_list_desc, 0);
	if (PeepListWindow *w = FindPeepList(); w != nullptr) w->Show(place);
}

void ForgetPeepListPlace(const PeepListPlace &place)
{
	if (PeepListWindow *w = FindPeepList(); w != nullptr) w->Forget(place);
}

void PrintPeepListInfo()
{
	const PeepListWindow *w = FindPeepList();
	if (w == nullptr) {
		IConsolePrint(CC_WARNING, "The People list is not open.");
		return;
	}
	w->Print();
}
