/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_gui.cpp The Needs window (REDESIGN.md Town window) with its Groceries list, the cause row the town window shows under its growth line,
 * and why an empty home stands empty for the land info tool (REDESIGN.md Why a building is grey).
 */

#include "../stdafx.h"
#include "peep_gui.h"
#include "peep_list_gui.h"
#include "peep.h"
#include "peep_problems.h"
#include "peep_problems_gui.h"
#include "peep_walk.h"
#include "../company_func.h"
#include "../core/geometry_func.hpp"
#include "../gfx_func.h"
#include "../gui.h"
#include "../settings_type.h"
#include "../industry.h"
#include "../map_func.h"
#include "../station_base.h"
#include "../strings_func.h"
#include "../town.h"
#include "../viewport_func.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../widgets/town_widget.h"
#include "../table/strings.h"

#include <algorithm>
#include <cmath>
#include <span>

#include "../safeguards.h"

/** Cause lines by why the rides were missed. Each takes the count and the place the reason names, but a stop near home names none. */
static constexpr StringID PEEP_MISS_STRINGS[] = {
	STR_TOWN_VIEW_MISS_NO_STATION,
	STR_TOWN_VIEW_MISS_NO_HOME_STOP,
	STR_TOWN_VIEW_MISS_NO_ROUTE,
	STR_TOWN_VIEW_MISS_NO_RETURN,
	STR_TOWN_VIEW_MISS_BEDS_FULL,
	STR_TOWN_VIEW_MISS_FAILED,
	STR_TOWN_VIEW_MISS_STRANDED,
	STR_TOWN_VIEW_MISS_CRASH,
	STR_TOWN_VIEW_MISS_NO_FOOD,
	STR_TOWN_VIEW_MISS_NO_BREAD,
	STR_TOWN_VIEW_MISS_NO_MILK,
	STR_TOWN_VIEW_MISS_NO_PROTEIN,
	STR_TOWN_VIEW_MISS_NO_VEGETABLES,
	STR_TOWN_VIEW_MISS_NO_GOODS,
	STR_TOWN_VIEW_MISS_NO_CLOTHES,
	STR_TOWN_VIEW_MISS_NO_FURNITURE,
	STR_TOWN_VIEW_MISS_NO_HOUSEHOLD,
	STR_TOWN_VIEW_MISS_NO_MEDICINE,
	STR_TOWN_VIEW_MISS_NO_DOCTOR,
	STR_TOWN_VIEW_MISS_NO_MEAL,
	STR_TOWN_VIEW_MISS_NO_RIDE_BY_START,
	STR_TOWN_VIEW_MISS_NO_RIDE_AFTER_END,
	STR_TOWN_VIEW_MISS_RIDE_TOO_LONG,
	STR_TOWN_VIEW_MISS_HOME_TOO_LATE,
};
static_assert(std::size(PEEP_MISS_STRINGS) == to_underlying(PeepMiss::End));

/** Texts for the route reasons (#IsAcrossMiss) on rides inside the town: no route, then no ride back. */
static constexpr StringID PEEP_ACROSS_STRINGS[] = {
	STR_TOWN_VIEW_MISS_NO_ROUTE_ACROSS,
	STR_TOWN_VIEW_MISS_NO_RETURN_ACROSS,
};

static StringID AcrossMissString(PeepMiss miss)
{
	return PEEP_ACROSS_STRINGS[miss == PeepMiss::NoRoute ? 0 : 1];
}

/** The text naming a pair of stops for misses of @p miss, which only rides between two stops have. */
static std::optional<StringID> PairMissString(PeepMiss miss)
{
	switch (miss) {
		case PeepMiss::NoRoute: return STR_TOWN_VIEW_MISS_NO_ROUTE_PAIR;
		case PeepMiss::NoReturn: return STR_TOWN_VIEW_MISS_NO_RETURN_PAIR;
		case PeepMiss::NoRideByStart: return STR_TOWN_VIEW_MISS_NO_RIDE_BY_START_PAIR;
		case PeepMiss::NoRideAfterEnd: return STR_TOWN_VIEW_MISS_NO_RIDE_AFTER_END_PAIR;
		case PeepMiss::RideTooLong: return STR_TOWN_VIEW_MISS_RIDE_TOO_LONG_PAIR;
		case PeepMiss::HomeTooLate: return STR_TOWN_VIEW_MISS_HOME_TOO_LATE_PAIR;
		default: return std::nullopt;
	}
}

/** The ride miss @p top as its worst pair of stops with that pair's rides, or empty when an end is no stop (REDESIGN.md Where rides are missed). */
static std::string PairMissText(const PeepMissTotal &top)
{
	const std::optional<StringID> pair = PairMissString(top.miss);
	const PeepMissWhere &worst = top.worst;
	if (!pair.has_value() || !worst.from.IsStop() || !worst.to.IsStop()) return {};
	if (!Station::IsValidID(worst.from.GetStop()) || !Station::IsValidID(worst.to.GetStop()) || top.worst_count < PeepMissPart(top.miss)) return {};
	return GetString(*pair, top.worst_count / PeepMissPart(top.miss), worst.from.GetStop(), worst.to.GetStop());
}

/** Why @p town's peeps missed the most rides of @p kinds, for the land info tool. A reason naming several towns names the one with the most misses and counts the others. */
std::string PeepCauseText(TownID town, std::span<const PeepRideKind> kinds)
{
	const std::optional<PeepMissTotal> top = PeepTopMiss(town, kinds);
	if (!top.has_value()) return {};
	/* A shopper short of one food or goods kind misses part of a trip, so those rows count shoppers in parts. */
	const uint count = std::max<uint>(1, top->count / PeepMissPart(top->miss));
	if (top->miss == PeepMiss::NoDoctor) return GetString(STR_TOWN_VIEW_MISS_NO_DOCTOR, count);
	if (top->miss == PeepMiss::NoHomeStop) {
		/* Misses fade over peep days, so a town whose homes all have a stop now still counts those from before. */
		const StringID home_stop = PeepTownHomesHaveStop(town) ? STR_TOWN_VIEW_MISS_NO_HOME_STOP_BEFORE : STR_TOWN_VIEW_MISS_NO_HOME_STOP;
		return GetString(home_stop, count);
	}
	if (std::string pair = PairMissText(*top); !pair.empty()) return pair;
	if (IsAcrossMiss(top->miss) && top->subject == town) return GetString(AcrossMissString(top->miss), count, town);
	const StringID reason = PEEP_MISS_STRINGS[to_underlying(top->miss)];
	if (top->other_towns == 0) return GetString(reason, count, GetString(STR_TOWN_NAME, top->subject));
	return GetString(reason, count, GetString(STR_TOWN_VIEW_MISS_TOWNS, top->subject, top->other_towns));
}

/** The reason row text of @p count misses of @p miss at @p place, for the missed rides layer's tooltip. */
std::string PeepMissReasonText(PeepMiss miss, uint count, const std::string &place)
{
	if (miss == PeepMiss::NoHomeStop || miss == PeepMiss::NoDoctor) return GetString(PEEP_MISS_STRINGS[to_underlying(miss)], count);
	return GetString(PEEP_MISS_STRINGS[to_underlying(miss)], count, place);
}

/** Compass points a grocery row names, in #Direction order. */
static constexpr StringID PEEP_COMPASS_STRINGS[] = {
	STR_TOWN_PEOPLE_COMPASS_N,
	STR_TOWN_PEOPLE_COMPASS_NE,
	STR_TOWN_PEOPLE_COMPASS_E,
	STR_TOWN_PEOPLE_COMPASS_SE,
	STR_TOWN_PEOPLE_COMPASS_S,
	STR_TOWN_PEOPLE_COMPASS_SW,
	STR_TOWN_PEOPLE_COMPASS_W,
	STR_TOWN_PEOPLE_COMPASS_NW,
};
static_assert(std::size(PEEP_COMPASS_STRINGS) == to_underlying(Direction::End));

/** Food names for the shelf phrase, in #PeepFood order. */
static constexpr StringID PEEP_FOOD_STRINGS[] = {
	STR_PEOPLE_FOOD_BREAD,
	STR_PEOPLE_FOOD_MILK,
	STR_PEOPLE_FOOD_PROTEIN,
	STR_PEOPLE_FOOD_VEGETABLES,
};
static_assert(std::size(PEEP_FOOD_STRINGS) == PEEP_FOODS);

/** Rows the Groceries and Restaurants lists show at once, so a city's stores scroll rather than grow the window. */
static constexpr uint STORE_ROWS = 4;

/** Food names for a restaurant's menu and kitchen, in meal order. */
static constexpr StringID PEEP_MEAL_STRINGS[] = {
	STR_PEOPLE_MEAL_BREAD,
	STR_PEOPLE_MEAL_DAIRY,
	STR_PEOPLE_MEAL_MEAT,
	STR_PEOPLE_MEAL_EGGS,
	STR_PEOPLE_MEAL_BUGOS,
	STR_PEOPLE_MEAL_FISH,
	STR_PEOPLE_MEAL_VEGETABLES,
};
static_assert(std::size(PEEP_MEAL_STRINGS) == PEEP_MEAL_KINDS);

static constexpr StringID PEEP_PROTEINS_SHORT_STRINGS[] = {
	STR_TOWN_PEOPLE_PROTEINS_SHORT_ONE,
	STR_TOWN_PEOPLE_PROTEINS_SHORT_TWO,
	STR_TOWN_PEOPLE_PROTEINS_SHORT_THREE,
};

/** The forms of a list of one, two and three names, for #NameList. */
using NameForms = std::array<StringID, 3>;
static constexpr NameForms SHELVES_NO_FORMS = {STR_TOWN_PEOPLE_SHELVES_NO_ONE, STR_TOWN_PEOPLE_SHELVES_NO_TWO, STR_TOWN_PEOPLE_SHELVES_NO_THREE};
static constexpr NameForms MENU_FORMS = {STR_TOWN_PEOPLE_MENU_ONE, STR_TOWN_PEOPLE_MENU_TWO, STR_TOWN_PEOPLE_MENU_THREE};

/** The @p names, at least one, joined in the form of @p forms for their count. Past three names only the first three show. */
static std::string NameList(std::span<const StringID> names, const NameForms &forms)
{
	switch (names.size()) {
		case 1: return GetString(forms[0], names[0]);
		case 2: return GetString(forms[1], names[0], names[1]);
		default: return GetString(forms[2], names[0], names[1], names[2]);
	}
}

/** What a grocery's shelves hold by the grey test, a shopper's portion of each food, as one phrase with no figures. */
static std::string ShelvesPhrase(PeepFoods missing, bool held)
{
	if (missing.None()) return GetString(STR_TOWN_PEOPLE_SHELVES_ALL_FOODS);
	std::vector<StringID> names;
	for (uint food = 0; food < PEEP_FOODS; food++) {
		if (missing.Test(static_cast<PeepFood>(food))) names.push_back(PEEP_FOOD_STRINGS[food]);
	}
	if (names.empty() || names.size() > SHELVES_NO_FORMS.size()) return GetString(held ? STR_TOWN_PEOPLE_SHELVES_OUT_OF_FOOD : STR_TOWN_PEOPLE_SHELVES_NO_FOOD_YET);
	return NameList(names, SHELVES_NO_FORMS);
}

/** A restaurant's menu foods @p menu, in meal order indexes, as one list. */
static std::string MenuPhrase(std::span<const uint8_t> menu)
{
	if (menu.empty()) return {};
	std::vector<StringID> names;
	for (const uint8_t food : menu) names.push_back(PEEP_MEAL_STRINGS[food]);
	return NameList(names, MENU_FORMS);
}

/** What a restaurant's kitchen lacks: the staple foods missing by name, bits of @p staples in meal order, then the @p proteins short. Empty when it lacks none. */
static std::string KitchenLackPhrase(uint8_t staples, uint8_t proteins)
{
	std::vector<StringID> names;
	for (uint food = 0; food < PEEP_MEAL_KINDS; food++) {
		if (HasBit(staples, food)) names.push_back(PEEP_MEAL_STRINGS[food]);
	}
	const std::string missing = names.empty() ? std::string{} : NameList(names, SHELVES_NO_FORMS);
	if (proteins == 0) return missing;
	const StringID short_of = PEEP_PROTEINS_SHORT_STRINGS[std::min<size_t>(proteins, std::size(PEEP_PROTEINS_SHORT_STRINGS)) - 1];
	if (missing.empty()) return GetString(STR_TOWN_PEOPLE_KITCHEN_PROTEINS, short_of);
	return GetString(STR_TOWN_PEOPLE_KITCHEN_STAPLES_PROTEINS, missing, short_of);
}

/** A restaurant row's state: it draws visitors, has had no food yet, or what its kitchen lacks. */
static std::string KitchenPhrase(const PeepRestaurantView &view)
{
	if (view.draws) return GetString(STR_TOWN_PEOPLE_KITCHEN_DRAWS);
	if (!view.stocked) return GetString(STR_TOWN_PEOPLE_SHELVES_NO_FOOD_YET);
	if (view.full) return GetString(STR_TOWN_PEOPLE_KITCHEN_FULL);
	return KitchenLackPhrase(view.staples_missing, view.proteins_short);
}

/** The compass point from @p centre, a town's centre, that lies closest to the way to @p tile. */
static Direction CompassPoint(TileIndex centre, TileIndex tile)
{
	const int dx = static_cast<int>(TileX(tile)) - static_cast<int>(TileX(centre));
	const int dy = static_cast<int>(TileY(tile)) - static_cast<int>(TileY(centre));
	Direction best = Direction::N;
	double best_score = -1e9;
	for (uint i = 0; i < to_underlying(Direction::End); i++) {
		const Direction dir = static_cast<Direction>(i);
		const TileIndexDiffC offset = TileIndexDiffCByDir(dir);
		const double score = (offset.x * dx + offset.y * dy) / std::hypot(offset.x, offset.y);
		if (score > best_score) {
			best_score = score;
			best = dir;
		}
	}
	return best;
}

/** The stop whose walk zone reaches the store with work tile @p tile, the local company's nearest first, or nullptr. */
const Station *PeepStoreStop(TileIndex tile)
{
	const auto rank = [tile](const Station *st) { return std::pair{st->owner != _local_company, DistanceManhattan(st->xy, tile)}; };
	const Station *nearest = nullptr;
	static std::vector<const Station *> reaching;
	WalkStationsReaching(tile, reaching);
	for (const Station *st : reaching) {
		if (nearest == nullptr || rank(st) < rank(nearest)) nearest = st;
	}
	return nearest;
}

/** The name of stop @p st for a reader who looks at town @p home: what its map sign says in that town, else its full name. */
std::string PeepStopName(const Station *st, TownID home)
{
	const StationSignWord sign = st->GetSignWord();
	const bool is_signed = sign.small != STR_NULL && st->town->index == home;
	return is_signed ? GetString(sign.small, sign.param) : GetString(STR_STATION_NAME, st->index);
}

/** The walk and compass point from the centre of @p town to @p tile. */
std::string PeepAwayPlace(const Town *town, TileIndex tile)
{
	const uint walk = DistanceManhattan(town->xy, tile);
	if (walk == 0) return GetString(STR_TOWN_PEOPLE_GROCERY_CENTRE);
	const Direction compass = CompassPoint(town->xy, tile);
	return GetString(STR_TOWN_PEOPLE_GROCERY_AWAY, walk, PEEP_COMPASS_STRINGS[to_underlying(compass)]);
}

/** Where the store of @p town with work tile @p tile stands: a stop that reaches it, else its walk from the town centre. */
std::string PeepStorePlace(const Town *town, TileIndex tile)
{
	const Station *stop = PeepStoreStop(tile);
	return stop != nullptr ? GetString(STR_TOWN_PEOPLE_GROCERY_NEAR, PeepStopName(stop, town->index)) : PeepAwayPlace(town, tile);
}

/** The rows of the Needs window's Groceries list for @p town, the nearest the centre first, read from the live shelves. */
std::vector<PeepGroceryRow> PeepGroceryRows(const Town *town)
{
	std::vector<PeepGroceryView> views = PeepTownGroceries(town->index);
	const TileIndex centre = town->xy;
	std::ranges::sort(views, {}, [centre](const PeepGroceryView &view) { return std::pair{DistanceManhattan(centre, view.tile), view.tile}; });
	std::vector<PeepGroceryRow> rows;
	for (const PeepGroceryView &view : views) {
		std::string place = PeepStorePlace(town, view.tile);
		std::string shelves = ShelvesPhrase(view.missing, view.held);
		rows.push_back({view.tile, std::move(place), std::move(shelves)});
	}
	return rows;
}

/** The rows of the Needs window's Restaurants list for @p town, the nearest the centre first, cafés and village shops left out. */
std::vector<PeepRestaurantRow> PeepRestaurantRows(const Town *town)
{
	std::vector<PeepRestaurantView> views = PeepTownRestaurants(town->index);
	const TileIndex centre = town->xy;
	std::ranges::sort(views, {}, [centre](const PeepRestaurantView &view) { return std::pair{DistanceManhattan(centre, view.tile), view.tile}; });
	std::vector<PeepRestaurantRow> rows;
	for (const PeepRestaurantView &view : views) {
		rows.push_back({view.tile, PeepStorePlace(town, view.tile), MenuPhrase(view.menu), KitchenPhrase(view)});
	}
	return rows;
}

/**
 * The cause row under the growth line of @p town while peeps do not hold its growth: what moves do to it as a city or a sleeper, empty for neither
 * (DESIGN.md Moving house). A town with at most half the residents is the one a city sends growth to, so a move of shed people reads as neither.
 */
std::string PeepGrowthMoveText(const Town *town)
{
	const PeepTownMoves moves = PeepTownMovesOf(town->index);
	const Town *to = Town::GetIfValid(moves.to);
	if (to != nullptr && 2 * static_cast<uint64_t>(to->cache.population) <= town->cache.population) {
		/* Below that size a city sends growth only for want of a plot. */
		return GetString(town->cache.population < SLEEPER_STEP_RESIDENTS ? STR_TOWN_VIEW_GROWTH_BUILDING_IN_NO_PLOTS : STR_TOWN_VIEW_GROWTH_BUILDING_IN, moves.to);
	}
	const Town *from = Town::GetIfValid(moves.from);
	if (from != nullptr && moves.riders > 0 && from->cache.population >= 2 * static_cast<uint64_t>(town->cache.population)) {
		return GetString(STR_TOWN_VIEW_GROWTH_SLEEPER_OF, moves.from, moves.riders);
	}
	return {};
}

/** The Needs window's Moves row from @p moves: those who moved in and how many of them came from where most did, those who moved out and where most went. */
static std::string MovesRowText(const PeepTownMoves &moves)
{
	const std::string from = moves.from != TownID::Invalid() ? GetString(STR_TOWN_PEOPLE_MOVES_FROM, moves.from_count, moves.from) : std::string{};
	const std::string to = moves.to != TownID::Invalid() ? GetString(STR_TOWN_PEOPLE_MOVES_TO, moves.to_count, moves.to) : std::string{};
	return GetString(STR_TOWN_PEOPLE_MOVES, moves.moved_in, from, moves.moved_out, to);
}

/** How well a town's peeps get the rides they need and wish for, kind by kind, its beds for overnight guests, and what its groceries and restaurants hold. */
struct TownPeopleWindow : Window {
private:
	/** A row that opens the Problems window: the share of all needs or wishes, or of one kind of them. */
	struct ShareRow {
		ProblemNeed need;                    ///< What the Problems window lists for it.
		std::span<const PeepRideKind> group; ///< The needs or the wishes.
		std::optional<PeepRideKind> kind;    ///< Nothing for the group's title.
	};
	/** The share rows, in widget order from #WID_TP_NEEDS. */
	static constexpr std::array<ShareRow, WID_TP_MEALS - WID_TP_NEEDS + 1> SHARE_ROWS = {{
		{ProblemNeed::Needs, PEEP_NEEDS, std::nullopt},
		{ProblemNeed::WorkAndSchool, PEEP_NEEDS, PeepRideKind::Work},
		{ProblemNeed::Food, PEEP_NEEDS, PeepRideKind::Shop},
		{ProblemNeed::Clinic, PEEP_NEEDS, PeepRideKind::Clinic},
		{ProblemNeed::Wishes, PEEP_WISHES, std::nullopt},
		{ProblemNeed::Outings, PEEP_WISHES, PeepRideKind::Outing},
		{ProblemNeed::Family, PEEP_WISHES, PeepRideKind::Family},
		{ProblemNeed::Trips, PEEP_WISHES, PeepRideKind::Trip},
		{ProblemNeed::Goods, PEEP_WISHES, PeepRideKind::Goods},
		{ProblemNeed::Meals, PEEP_WISHES, PeepRideKind::Meal},
	}};

	const Town *town = nullptr;            ///< Town displayed by the window.
	uint32_t jobs = 0;                     ///< Jobs in the town's houses, counted every 100 frames.
	int shelves_width = 0;                 ///< Width of the widest shelf phrase.
	int kitchen_width = 0;                 ///< Width of the widest restaurant state phrase.
	std::vector<PeepGroceryRow> groceries; ///< Rebuilt every 100 frames with the jobs, so every piece of a repaint draws the same rows.
	std::vector<PeepRestaurantRow> restaurants; ///< Rebuilt with the groceries.
	Scrollbar *vscroll = nullptr;
	Scrollbar *rscroll = nullptr;

	/** Read the Groceries and Restaurants lists from the live shelves and size their scrollbars to them. */
	void BuildGroceries()
	{
		this->groceries = PeepGroceryRows(this->town);
		this->vscroll->SetCount(this->groceries.size());
		this->restaurants = PeepRestaurantRows(this->town);
		this->rscroll->SetCount(this->restaurants.size());
	}

	/** The widest place a list row can name with no station near: the centre, or a walk of up to three digits from it. */
	static uint WidestAwayPlace()
	{
		uint place = GetStringBoundingBox(STR_TOWN_PEOPLE_GROCERY_CENTRE).width;
		for (const StringID compass : PEEP_COMPASS_STRINGS) {
			const std::string away = GetString(STR_TOWN_PEOPLE_GROCERY_AWAY, GetParamMaxDigits(3), compass);
			place = std::max(place, GetStringBoundingBox(away).width);
		}
		return place;
	}

	/** The share row widget @p widget shows, or nullptr for another widget. */
	static const ShareRow *ShareRowOf(WidgetID widget)
	{
		return IsInsideMM(widget, WID_TP_NEEDS, WID_TP_MEALS + 1) ? &SHARE_ROWS[widget - WID_TP_NEEDS] : nullptr;
	}

	static StringID ShareRowName(const ShareRow &row)
	{
		if (row.kind.has_value()) return ProblemNeedOf(row.need).name;
		return row.need == ProblemNeed::Needs ? STR_TOWN_PEOPLE_NEEDS : STR_TOWN_PEOPLE_WISHES;
	}

	static int ShareRowIndent(const ShareRow &row)
	{
		return row.kind.has_value() ? WidgetDimensions::scaled.hsep_indent : 0;
	}

	/** Draw @p row's name and share on its button @p r, in white while the Problems window lists it. */
	void DrawShareRow(const Rect &r, const ShareRow &row) const
	{
		const uint share = row.kind.has_value() ? PeepKindShare(this->town->index, *row.kind, row.group) : PeepRideShare(this->town->index, row.group);
		const bool lit = ProblemsWindowLists(this->town->index, row.need);
		const Rect inner = r.Shrink(WidgetDimensions::scaled.framerect).CentreToHeight(GetCharacterHeight(FontSize::Normal));
		const Rect text = inner.Indent(ShareRowIndent(row), _current_text_dir == TD_RTL);
		DrawString(text, ShareRowName(row), lit ? TextColour::White : TextColour::Black);
		DrawString(text, GetString(STR_TOWN_PEOPLE_SHARE, share / 10), lit ? TextColour::White : TextColour::Orange, AlignmentH::End);
	}

public:
	TownPeopleWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		this->town = Town::Get(window_number);
		this->jobs = PeepTownJobs(this->town->index);
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_TP_GROCERIES_SCROLLBAR);
		this->rscroll = this->GetScrollbar(WID_TP_RESTAURANTS_SCROLLBAR);
		this->FinishInitNested(window_number);
		this->BuildGroceries();
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_TP_CAPTION) return GetString(STR_TOWN_PEOPLE_CAPTION, this->town->index);
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (widget == WID_TP_GROCERIES) {
			this->shelves_width = 0;
			for (uint8_t bits = 0; bits < (1U << PEEP_FOODS); bits++) {
				for (const bool held : {false, true}) {
					const std::string phrase = ShelvesPhrase(PeepFoods{bits}, held);
					this->shelves_width = std::max<int>(this->shelves_width, GetStringBoundingBox(phrase).width);
				}
			}
			const uint row = WidgetDimensions::scaled.hsep_indent + WidestAwayPlace() + WidgetDimensions::scaled.hsep_wide + this->shelves_width;
			resize.height = GetCharacterHeight(FontSize::Normal);
			size.width = std::max(size.width, row + padding.width);
			size.height = STORE_ROWS * resize.height + padding.height;
			return;
		}
		if (widget == WID_TP_RESTAURANTS) {
			this->kitchen_width = 0;
			for (const StringID state : {STR_TOWN_PEOPLE_KITCHEN_DRAWS, STR_TOWN_PEOPLE_KITCHEN_FULL, STR_TOWN_PEOPLE_SHELVES_NO_FOOD_YET}) {
				this->kitchen_width = std::max<int>(this->kitchen_width, GetStringBoundingBox(state).width);
			}
			for (uint8_t staples = 0; staples < (1U << PEEP_MEAL_KINDS); staples++) {
				if ((staples & ~PEEP_MEAL_STAPLE_BITS) != 0) continue;
				for (uint8_t proteins = 0; proteins <= std::size(PEEP_PROTEINS_SHORT_STRINGS); proteins++) {
					this->kitchen_width = std::max<int>(this->kitchen_width, GetStringBoundingBox(KitchenLackPhrase(staples, proteins)).width);
				}
			}
			int menu = 0;
			for (uint8_t a = 0; a < PEEP_MEAL_KINDS; a++) {
				for (uint8_t b = 0; b < PEEP_MEAL_KINDS; b++) {
					for (uint8_t c = 0; c < PEEP_MEAL_KINDS; c++) {
						const std::array<uint8_t, 3> foods = {a, b, c};
						menu = std::max<int>(menu, GetStringBoundingBox(MenuPhrase(foods)).width);
					}
				}
			}
			const uint row = WidgetDimensions::scaled.hsep_indent + WidestAwayPlace() + 2 * WidgetDimensions::scaled.hsep_wide + menu + this->kitchen_width;
			resize.height = GetCharacterHeight(FontSize::Normal);
			size.width = std::max(size.width, row + padding.width);
			size.height = STORE_ROWS * resize.height + padding.height;
			return;
		}
		if (widget == WID_TP_HEADER) {
			const std::string header = GetString(STR_TOWN_PEOPLE_HEADER, GetParamMaxDigits(6), GetParamMaxDigits(6), GetParamMaxDigits(5), GetParamMaxDigits(5));
			size = maxdim(size, GetStringBoundingBox(header));
			return;
		}
		if (widget == WID_TP_STAYS) {
			const PeepTownMoves widest_moves{
				.moved_in = 99999, .from = this->town->index, .from_count = 99999, .moved_out = 99999, .to = this->town->index, .to_count = 99999,
			};
			size = maxdim(size, GetStringBoundingBox(MovesRowText(widest_moves)));
			size.height = 2 * GetCharacterHeight(FontSize::Normal);
			return;
		}
		const ShareRow *row = ShareRowOf(widget);
		if (row == nullptr) return;
		const uint name_width = GetStringBoundingBox(ShareRowName(*row)).width;
		const uint share_width = GetStringBoundingBox(GetString(STR_TOWN_PEOPLE_SHARE, 100)).width;
		const uint text_width = ShareRowIndent(*row) + name_width + WidgetDimensions::scaled.hsep_wide + share_width;
		size.width = std::max(size.width, text_width + padding.width);
		size.height = std::max<uint>(size.height, GetCharacterHeight(FontSize::Normal) + padding.height);
	}

	void OnPaint() override
	{
		for (WidgetID widget = WID_TP_NEEDS; widget <= WID_TP_MEALS; widget++) {
			this->SetWidgetLoweredState(widget, ProblemsWindowLists(this->town->index, ShareRowOf(widget)->need));
		}
		this->DrawWidgets();
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget == WID_TP_GROCERIES) {
			this->DrawGroceries(r);
			return;
		}
		if (widget == WID_TP_RESTAURANTS) {
			this->DrawRestaurants(r);
			return;
		}
		if (const ShareRow *row = ShareRowOf(widget); row != nullptr) {
			this->DrawShareRow(r, *row);
			return;
		}
		if (widget == WID_TP_HEADER) {
			const TownVisitors visitors = PeepTownVisitors(this->town->index);
			DrawString(r, GetString(STR_TOWN_PEOPLE_HEADER, this->town->cache.population, this->jobs, visitors.visitors, visitors.staying));
			return;
		}
		if (widget != WID_TP_STAYS) return;
		const uint32_t guests = PeepTownGuests(this->town->index);
		DrawString(r, GetString(STR_TOWN_PEOPLE_BEDS, guests, PeepTownBeds(this->town)));
		const Rect moves = r.Shrink(0, GetCharacterHeight(FontSize::Normal), 0, 0);
		DrawString(moves, MovesRowText(PeepTownMovesOf(this->town->index)));
	}

	/**
	 * Each grocery's place, then its shelf phrase in a column just past the widest place of the list, so a scroll never moves it.
	 * A place too long for the window leaves the phrase its room and is cut short, so the window keeps its size whatever the names.
	 */
	void DrawGroceries(const Rect &r) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		Rect tr = r.Shrink(WidgetDimensions::scaled.framerect).Indent(WidgetDimensions::scaled.hsep_indent, rtl);
		if (this->groceries.empty()) {
			DrawString(tr, STR_TOWN_PEOPLE_GROCERIES_NONE);
			return;
		}
		const int gap = WidgetDimensions::scaled.hsep_wide;
		int place_width = 0;
		for (const PeepGroceryRow &row : this->groceries) place_width = std::max<int>(place_width, GetStringBoundingBox(row.place).width);
		place_width = std::min(place_width, tr.Width() - this->shelves_width - gap);
		auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->groceries);
		for (auto it = first; it != last; ++it) {
			DrawString(tr.WithWidth(place_width, rtl), it->place);
			DrawString(tr.Indent(place_width + gap, rtl), it->shelves);
			tr.top += GetCharacterHeight(FontSize::Normal);
		}
	}

	/**
	 * Each restaurant's place, its menu and its kitchen's state in columns past the widest place and menu of the list, cut short as the grocery rows
	 * are, so the state keeps its room.
	 */
	void DrawRestaurants(const Rect &r) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		Rect tr = r.Shrink(WidgetDimensions::scaled.framerect).Indent(WidgetDimensions::scaled.hsep_indent, rtl);
		if (this->restaurants.empty()) {
			DrawString(tr, STR_TOWN_PEOPLE_RESTAURANTS_NONE);
			return;
		}
		const int gap = WidgetDimensions::scaled.hsep_wide;
		int place_width = 0;
		int menu_width = 0;
		for (const PeepRestaurantRow &row : this->restaurants) {
			place_width = std::max<int>(place_width, GetStringBoundingBox(row.place).width);
			menu_width = std::max<int>(menu_width, GetStringBoundingBox(row.menu).width);
		}
		menu_width = std::min(menu_width, tr.Width() - this->kitchen_width - gap);
		place_width = std::min(place_width, tr.Width() - this->kitchen_width - menu_width - 2 * gap);
		auto [first, last] = this->rscroll->GetVisibleRangeIterators(this->restaurants);
		for (auto it = first; it != last; ++it) {
			DrawString(tr.WithWidth(place_width, rtl), it->place);
			DrawString(tr.Indent(place_width + gap, rtl).WithWidth(menu_width, rtl), it->menu);
			DrawString(tr.Indent(place_width + menu_width + 2 * gap, rtl), it->state);
			tr.top += GetCharacterHeight(FontSize::Normal);
		}
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_TP_GROCERIES, WidgetDimensions::scaled.framerect.Vertical());
		this->rscroll->SetCapacityFromWidget(this, WID_TP_RESTAURANTS, WidgetDimensions::scaled.framerect.Vertical());
	}

	/** Centre the main view on the clicked row's place of @p rows, or open a viewport on it with Ctrl. */
	template <typename Rows>
	void ClickRow(Point pt, const Rows &rows, const Scrollbar *scroll, WidgetID widget)
	{
		auto it = scroll->GetScrolledItemFromWidget(rows, pt.y, this, widget, WidgetDimensions::scaled.framerect.top);
		if (it == rows.end()) return;
		if (_ctrl_pressed) {
			ShowExtraViewportWindow(it->tile);
		} else {
			ScrollMainWindowToTile(it->tile);
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		if (widget == WID_TP_LIST) ShowPeepListWindow(this->town->index);
		if (widget == WID_TP_GROCERIES) this->ClickRow(pt, this->groceries, this->vscroll, widget);
		if (widget == WID_TP_RESTAURANTS) this->ClickRow(pt, this->restaurants, this->rscroll, widget);
		const ShareRow *row = ShareRowOf(widget);
		if (row == nullptr) return;
		if (ProblemsWindowLists(this->town->index, row->need)) {
			CloseWindowById(WindowClass::PeepProblems, 0);
		} else {
			ShowProblemsWindow(this->town->index, row->need);
		}
	}

	void OnHundredthTick() override
	{
		this->jobs = PeepTownJobs(this->town->index);
		this->BuildGroceries();
		this->SetDirty();
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_town_people_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_TP_CAPTION),
		NWidget(WWT_PUSHIMGBTN, Colours::Brown, WID_TP_LIST), SetAspect(WidgetDimensions::ASPECT_LOCATION), SetSpriteTip(SPR_CARGO_PASSENGERS, STR_PEEP_LIST_OPEN_TOOLTIP),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown),
		NWidget(WWT_EMPTY, Colours::Invalid, WID_TP_HEADER), SetFill(1, 0), SetPadding(WidgetDimensions::unscaled.framerect),
		NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize), SetPadding(0, WidgetDimensions::unscaled.bevel.right, 0, WidgetDimensions::unscaled.bevel.left),
			NWidget(NWID_VERTICAL),
				NWidget(WWT_TEXTBTN, Colours::Brown, WID_TP_NEEDS), SetFill(1, 0), SetToolTip(STR_TOWN_PEOPLE_NEEDS_TOOLTIP),
				NWidget(WWT_TEXTBTN, Colours::Brown, WID_TP_WORK), SetFill(1, 0), SetToolTip(STR_TOWN_PEOPLE_WORK_TOOLTIP),
				NWidget(WWT_TEXTBTN, Colours::Brown, WID_TP_FOOD), SetFill(1, 0), SetToolTip(STR_TOWN_PEOPLE_FOOD_TOOLTIP),
				NWidget(WWT_TEXTBTN, Colours::Brown, WID_TP_CLINIC), SetFill(1, 0), SetToolTip(STR_TOWN_PEOPLE_CLINIC_TOOLTIP),
			EndContainer(),
			NWidget(NWID_VERTICAL),
				NWidget(WWT_TEXTBTN, Colours::Brown, WID_TP_WISHES), SetFill(1, 0), SetToolTip(STR_TOWN_PEOPLE_WISHES_TOOLTIP),
				NWidget(WWT_TEXTBTN, Colours::Brown, WID_TP_OUTINGS), SetFill(1, 0), SetToolTip(STR_TOWN_PEOPLE_OUTINGS_TOOLTIP),
				NWidget(WWT_TEXTBTN, Colours::Brown, WID_TP_FAMILY), SetFill(1, 0), SetToolTip(STR_TOWN_PEOPLE_FAMILY_TOOLTIP),
				NWidget(WWT_TEXTBTN, Colours::Brown, WID_TP_TRIPS), SetFill(1, 0), SetToolTip(STR_TOWN_PEOPLE_TRIPS_TOOLTIP),
				NWidget(WWT_TEXTBTN, Colours::Brown, WID_TP_GOODS), SetFill(1, 0), SetToolTip(STR_TOWN_PEOPLE_GOODS_TOOLTIP),
				NWidget(WWT_TEXTBTN, Colours::Brown, WID_TP_MEALS), SetFill(1, 0), SetToolTip(STR_TOWN_PEOPLE_MEALS_TOOLTIP),
			EndContainer(),
		EndContainer(),
		NWidget(WWT_EMPTY, Colours::Invalid, WID_TP_STAYS), SetFill(1, 0), SetPadding(WidgetDimensions::unscaled.framerect),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown),
		NWidget(WWT_TEXT, Colours::Invalid), SetFill(1, 0), SetPadding(WidgetDimensions::unscaled.framerect), SetStringTip(STR_TOWN_PEOPLE_GROCERIES),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Brown, WID_TP_GROCERIES), SetFill(1, 0), SetToolTip(STR_TOWN_PEOPLE_GROCERIES_TOOLTIP), SetScrollbar(WID_TP_GROCERIES_SCROLLBAR), EndContainer(),
		NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_TP_GROCERIES_SCROLLBAR),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown),
		NWidget(WWT_TEXT, Colours::Invalid), SetFill(1, 0), SetPadding(WidgetDimensions::unscaled.framerect), SetStringTip(STR_TOWN_PEOPLE_RESTAURANTS),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Brown, WID_TP_RESTAURANTS), SetFill(1, 0), SetToolTip(STR_TOWN_PEOPLE_RESTAURANTS_TOOLTIP), SetScrollbar(WID_TP_RESTAURANTS_SCROLLBAR), EndContainer(),
		NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_TP_RESTAURANTS_SCROLLBAR),
	EndContainer(),
};

static WindowDesc _town_people_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "view_town_people", 0, 0,
	WindowClass::TownPeople, WindowClass::None,
	{},
	_nested_town_people_widgets
);

void ShowTownPeopleWindow(TownID town)
{
	AllocateWindowDescFront<TownPeopleWindow>(_town_people_desc, town);
}

/** Needs met in permille from which the land info tool on an empty home leaves out the town's Needs met cause. */
static constexpr uint EMPTY_HOME_CAUSE_FULL = 850;

/** The food line for @p town while food holds back its growth and refills: none of its groceries holds food, or it has none. */
static StringID FoodWaitString(const Town *town, bool empty_homes)
{
	if (PeepTownHasGrocery(town->index)) return empty_homes ? STR_TOWN_VIEW_GROWTH_EMPTY_NO_FOOD : STR_TOWN_VIEW_GROWTH_NO_FOOD;
	return empty_homes ? STR_TOWN_VIEW_GROWTH_EMPTY_NO_FOOD_SHOP : STR_TOWN_VIEW_GROWTH_NO_FOOD_SHOP;
}

/**
 * The power line for @p town while power holds back its growth and refills. It is one short line, since the town window's Power row gives the station and
 * the coal. It leaves out the empty homes, which stand grey on the map, since a count pushes it past the town window.
 */
static StringID PowerWaitString(const Town *town)
{
	if (!PeepTownPowerFeeder(town).has_value()) return STR_TOWN_VIEW_GROWTH_NO_POWER_STATION;
	if (PeepTownPowerShortOfCrew(town)) return STR_TOWN_VIEW_GROWTH_POWER_FEW_WORKERS;
	return PeepTownGrowthPower(town).need == 0 ? STR_TOWN_VIEW_GROWTH_NO_COAL_YET : STR_TOWN_VIEW_GROWTH_SHORT_OF_COAL;
}

/** Compass points the Power row names, in #Direction order. */
static constexpr StringID POWER_COMPASS_STRINGS[] = {
	STR_TOWN_VIEW_POWER_COMPASS_N,
	STR_TOWN_VIEW_POWER_COMPASS_NE,
	STR_TOWN_VIEW_POWER_COMPASS_E,
	STR_TOWN_VIEW_POWER_COMPASS_SE,
	STR_TOWN_VIEW_POWER_COMPASS_S,
	STR_TOWN_VIEW_POWER_COMPASS_SW,
	STR_TOWN_VIEW_POWER_COMPASS_W,
	STR_TOWN_VIEW_POWER_COMPASS_NW,
};
static_assert(std::size(POWER_COMPASS_STRINGS) == to_underlying(Direction::End));

/** Kilograms of coal a day from which the Power row's shortfall line gives tonnes, not kilograms. */
static constexpr uint32_t POWER_TONNE_KG = 1000;

/** The locale's weight unit index of imperial tons. They keep the shortfall line in tons, since a line in kilograms under a ton switches units. */
static constexpr uint8_t UNITS_WEIGHT_IMPERIAL = 0;

/**
 * The coal @p power got of what it needs a day, in kilograms while the need is under a tonne, so a small town never reads 0.0 of 0.1 t. With @p few_workers
 * it names the short crew that held the coal back.
 */
static std::string PowerShortfallString(const TownPower &power, bool few_workers)
{
	const StringID line = few_workers ? STR_TOWN_VIEW_POWER_SHORTFALL_FEW_WORKERS : STR_TOWN_VIEW_POWER_SHORTFALL;
	if (power.need < POWER_TONNE_KG && _settings_game.locale.units_weight != UNITS_WEIGHT_IMPERIAL) {
		const std::string got_kg = GetString(STR_JUST_DECIMAL, power.got, 0);
		const std::string need_kg = GetString(STR_UNITS_WEIGHT_SHORT_SI, power.need, 0);
		return GetString(line, got_kg, need_kg);
	}
	/* The coal got rounds down and the need up, so a town still short never reads two equal figures. */
	const std::string got = GetWeightTenthsString(power.got / 100, false);
	const std::string need = GetWeightTenthsString(CeilDivT<uint64_t>(power.need, 100), true);
	return GetString(line, got, need);
}

/**
 * The town window's Power row for @p town, from what all its residents got at the last power pass. It names the station that feeds the town, with its
 * distance and compass point from the town centre (DESIGN.md Coverage in play).
 */
PeepPowerLines PeepTownPowerLines(const Town *town)
{
	const std::optional<PeepPowerFeeder> feeder = PeepTownPowerFeeder(town);
	if (!feeder.has_value()) return {GetString(STR_TOWN_VIEW_POWER_NO_STATION), {}};
	const StringID compass = POWER_COMPASS_STRINGS[to_underlying(CompassPoint(town->xy, feeder->work))];
	PeepPowerLines lines;
	const TownPower power = PeepTownPower(town->index);
	if (power.need == 0) {
		lines.row = GetString(STR_TOWN_VIEW_POWER_NOT_NEEDED, feeder->industry, feeder->distance, compass);
		return lines;
	}
	const uint percent = static_cast<uint>(static_cast<uint64_t>(power.got) * 100 / power.need);
	lines.row = GetString(STR_TOWN_VIEW_POWER, percent, feeder->industry, feeder->distance, compass);
	if (power.got < power.need) lines.shortfall = PowerShortfallString(power, PeepTownPowerShortOfCrew(town));
	return lines;
}

/**
 * Why the empty home of @p town with north tile @p north stands empty, for the land info tool: the share it emptied under, the town window's Needs met
 * cause while that share stays low, then the food and power lines while they hold its refill.
 */
std::vector<std::string> PeepEmptyHomeLines(const Town *town, TileIndex north)
{
	std::vector<std::string> lines;
	if (PeepHomeEmptiedForPower(north)) {
		lines.push_back(GetString(STR_LAI_TOWN_HOUSE_EMPTIED_POWER, town->index, PEEP_LEAVE_POWER / 10));
	} else {
		lines.push_back(GetString(STR_LAI_TOWN_HOUSE_EMPTIED, town->index, PEEP_LEAVE_NEEDS / 10));
	}
	if (PeepRideShare(town->index, PEEP_NEEDS) < EMPTY_HOME_CAUSE_FULL) {
		std::string cause = PeepCauseText(town->index, PEEP_NEEDS);
		if (!cause.empty()) lines.push_back(std::move(cause));
	}
	if (PeepTownWaitsForFood(town)) lines.push_back(GetString(FoodWaitString(town, false)));
	if (PeepTownWaitsForPower(town)) lines.push_back(GetString(PowerWaitString(town)));
	return lines;
}

/**
 * The sites line for @p town while it keeps as many building sites as its cap allows: how many, and what its builders' yards lack for the oldest,
 * the materials they hold some of first.
 */
static std::string SitesWaitString(const Town *town)
{
	static constexpr StringID MATERIAL_NAMES[] = {
		STR_TOWN_VIEW_GROWTH_MATERIAL_WOOD,
		STR_TOWN_VIEW_GROWTH_MATERIAL_STEEL,
		STR_TOWN_VIEW_GROWTH_MATERIAL_GLASS,
	};
	static constexpr NameForms SHORT_FORMS = {STR_TOWN_VIEW_GROWTH_SHORT_ONE, STR_TOWN_VIEW_GROWTH_SHORT_TWO, STR_TOWN_VIEW_GROWTH_SHORT_THREE};
	static constexpr NameForms NO_FORMS = {STR_TOWN_VIEW_GROWTH_NO_ONE, STR_TOWN_VIEW_GROWTH_NO_TWO, STR_TOWN_VIEW_GROWTH_NO_THREE};
	const PeepSiteWait wait = PeepTownSiteWait(town);
	static_assert(std::size(MATERIAL_NAMES) == std::tuple_size_v<decltype(wait.held)>);
	if (!wait.yard) return GetString(STR_TOWN_VIEW_GROWTH_SITES_NO_YARD, wait.sites);
	std::vector<StringID> short_names;
	std::vector<StringID> none_names;
	for (size_t m = 0; m < wait.held.size(); m++) {
		if (wait.held[m] == PeepMaterialHeld::Some) short_names.push_back(MATERIAL_NAMES[m]);
		if (wait.held[m] == PeepMaterialHeld::None) none_names.push_back(MATERIAL_NAMES[m]);
	}
	/* The yards hold all three for the oldest site only until the town's home step pays for it, as after a NewGRF reload. */
	if (short_names.empty() && none_names.empty()) return GetString(STR_TOWN_VIEW_GROWTH_SITES, wait.sites);
	if (none_names.empty()) return GetString(STR_TOWN_VIEW_GROWTH_SITES_LACKING, wait.sites, NameList(short_names, SHORT_FORMS));
	if (short_names.empty()) return GetString(STR_TOWN_VIEW_GROWTH_SITES_LACKING, wait.sites, NameList(none_names, NO_FORMS));
	const std::string lacking = GetString(STR_TOWN_VIEW_GROWTH_SHORT_AND_NO, NameList(short_names, SHORT_FORMS), NameList(none_names, NO_FORMS));
	return GetString(STR_TOWN_VIEW_GROWTH_SITES_LACKING, wait.sites, lacking);
}

/**
 * Why peeps hold @p town back from growing, as the cause row under its growth line. Residents it shed who wait in another town's containers go first,
 * then needs met, then food, then power, then building sites.
 */
std::string PeepGrowthCauseText(const Town *town)
{
	const uint empty = PeepTownEmptyHomes(town->index);
	const uint share = PeepRideShare(town->index, PEEP_NEEDS);
	const PeepTownMoving moving = share < PEEP_GROW_NEEDS || PeepTownWaitsForPower(town) ? PeepTownMovers(town->index) : PeepTownMoving{};
	if (moving.people > 0) return GetString(STR_TOWN_VIEW_GROWTH_MOVING, moving.people, moving.to);
	const bool no_food = PeepTownWaitsForFood(town);
	if (share >= PEEP_GROW_NEEDS && no_food) return empty == 0 ? GetString(FoodWaitString(town, false)) : GetString(FoodWaitString(town, true), empty);
	if (share >= PEEP_GROW_NEEDS && PeepTownWaitsForPower(town)) return GetString(PowerWaitString(town));
	if (share >= PEEP_GROW_NEEDS && empty == 0 && PeepTownSitesFull(town)) return SitesWaitString(town);
	if (empty == 0) return GetString(STR_TOWN_VIEW_GROWTH_LOW_NEEDS);
	if (share < PEEP_LEAVE_NEEDS) return GetString(STR_TOWN_VIEW_GROWTH_EMPTYING, empty);
	if (share < PEEP_GROW_NEEDS) return GetString(STR_TOWN_VIEW_GROWTH_EMPTY_WAIT, empty);
	return GetString(STR_TOWN_VIEW_GROWTH_EMPTY_HOMES, empty);
}

/** The staff line's part for each of @p shifts: its start and filled share, or with @p with_times false the share alone. */
static std::vector<std::string> ShiftParts(std::span<const PeepShiftFill> shifts, bool with_times)
{
	std::vector<std::string> parts;
	for (const PeepShiftFill &shift : shifts) {
		const uint percent = shift.duties == 0 ? 100 : shift.filled * 100 / shift.duties;
		parts.push_back(with_times ? GetString(STR_PEEP_STAFF_SHIFT, shift.minute / 60, 2, shift.minute % 60, 2, percent) : GetString(STR_PEEP_STAFF_SHIFT_SHARE, percent));
	}
	return parts;
}

/** Width of @p parts laid out one after another a wide gap apart, and draw them in @p r when it is given. */
static int LayShiftParts(const std::vector<std::string> &parts, const Rect *r)
{
	const bool rtl = _current_text_dir == TD_RTL;
	const int gap = 2 * WidgetDimensions::scaled.hsep_wide;
	int used = 0;
	for (const std::string &part : parts) {
		const int width = GetStringBoundingBox(part).width;
		if (r != nullptr) DrawString(r->Indent(used, rtl), part);
		used += width + gap;
	}
	return parts.empty() ? 0 : used - gap;
}

/** Draw @p shifts in @p r, each with its start and filled share, or the shares alone where the starts do not fit. */
void DrawPeepShifts(const Rect &r, std::span<const PeepShiftFill> shifts)
{
	const std::vector<std::string> parts_timed = ShiftParts(shifts, true);
	const bool fits = LayShiftParts(parts_timed, nullptr) <= r.Width();
	LayShiftParts(fits ? parts_timed : ShiftParts(shifts, false), &r);
}

/** Width #DrawPeepShifts needs to show @p shifts with their starts, sized at a full share so the line stays put as they fill. */
int PeepShiftsWidth(std::span<const PeepShiftFill> shifts)
{
	std::vector<PeepShiftFill> full(shifts.begin(), shifts.end());
	for (PeepShiftFill &shift : full) shift.filled = shift.duties;
	return LayShiftParts(ShiftParts(full, true), nullptr);
}

/**
 * Draw a workplace's staff line in @p r: the @p count string with workers against jobs, then at a fixed offset, so it stays put as the counts change,
 * a roster site's shifts with each one's filled share, or else the @p split string with locals and those who ride in. While some are hired but not in
 * yet, @p split_starting adds them as a third figure.
 */
void DrawPeepStaff(const Rect &r, StringID count, StringID split, StringID split_starting, const PeepStaffView &view)
{
	const bool rtl = _current_text_dir == TD_RTL;
	const uint64_t widest = GetParamMaxValue(std::max<uint>(view.jobs, 99));
	const int split_offset = GetStringBoundingBox(GetString(count, widest, widest)).width + 2 * WidgetDimensions::scaled.hsep_wide;
	DrawString(r, GetString(count, view.workers, view.jobs));
	const Rect rest = r.Indent(split_offset, rtl);
	if (!view.shifts.empty()) {
		DrawPeepShifts(rest, view.shifts);
		return;
	}
	const uint ride_in = view.workers - view.locals - view.starting;
	const std::string split_text = view.starting > 0 ? GetString(split_starting, view.locals, ride_in, view.starting) : GetString(split, view.locals, ride_in);
	DrawString(rest, split_text);
}

/** The staff line's @p tooltip, with a roster site's locals and those who ride in, which its line leaves for the shifts, and the workers of @p view past its jobs who leave soonest, and in how many days. */
EncodedString PeepStaffTooltip(EncodedString tooltip, const PeepStaffView &view)
{
	if (!view.shifts.empty()) {
		if (view.now.duties > 0) {
			const StringID now = view.now.under_way ? STR_PEEP_STAFF_TOOLTIP_HERE : STR_PEEP_STAFF_TOOLTIP_OFF_SHIFT;
			tooltip = GetEncodedString(now, tooltip.GetDecodedString(), view.now.filled, view.now.duties);
		}
		const uint ride_in = view.workers - view.locals - view.starting;
		tooltip = view.starting > 0 ? GetEncodedString(STR_PEEP_STAFF_TOOLTIP_SHIFTS_STARTING, tooltip.GetDecodedString(), view.locals, ride_in, view.starting) :
				GetEncodedString(STR_PEEP_STAFF_TOOLTIP_SHIFTS, tooltip.GetDecodedString(), view.locals, ride_in);
	}
	if (view.leaving == 0) return tooltip;
	return GetEncodedString(STR_PEEP_STAFF_TOOLTIP_LEAVING, tooltip.GetDecodedString(), view.leaving, view.leave_days);
}
