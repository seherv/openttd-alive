/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_problems.cpp The causes of missed trips a filter lists and their map marks (REDESIGN.md Problems window). */

#include "../stdafx.h"
#include "peep_problems.h"
#include "peep_gui.h"
#include "peep_internal.h"
#include "peep_walk.h"
#include "peep_world.h"
#include "../map_func.h"
#include "../station_base.h"
#include "../strings_func.h"
#include "../town.h"
#include "../window_func.h"
#include "../table/strings.h"

#include <algorithm>
#include <array>
#include <functional>
#include <tuple>
#include <unordered_map>
#include <utility>

#include "../safeguards.h"

/** Lines the map draws at most for one home town, its pairs with the most misses, since a big town's hundred thin pairs hid its worst ones. */
static constexpr size_t MAX_TOWN_LINES = 32;

/** Soft palette tones that read on night ground, a dull red for want of a stop as the coverage view's unserved red. */
static constexpr std::array<ProblemGroupLook, to_underlying(ProblemGroup::End)> PROBLEM_LOOKS = {{
	{STR_PROBLEMS_GROUP_NO_STOP, PixelColour{0xA4}},
	{STR_PROBLEMS_GROUP_NO_ROUTE, PixelColour{0x42}},
	{STR_PROBLEMS_GROUP_NO_RETURN, PixelColour{0x30}},
	{STR_PROBLEMS_GROUP_SHIFT, PixelColour{0x8D}},
	{STR_PROBLEMS_GROUP_TOO_LONG, PixelColour{0xD0}},
	{STR_PROBLEMS_GROUP_LOST, PixelColour{0x97}},
	{STR_PROBLEMS_GROUP_SHORT, PixelColour{0xC5}},
}};

static constexpr uint16_t KindBits(std::initializer_list<PeepRideKind> kinds)
{
	uint16_t bits = 0;
	for (const PeepRideKind kind : kinds) bits |= 1U << to_underlying(kind);
	return bits;
}

static constexpr uint16_t NEED_KINDS = KindBits({PeepRideKind::Work, PeepRideKind::School, PeepRideKind::Shop, PeepRideKind::Clinic});
static constexpr uint16_t ALL_KINDS = (1U << PEEP_MISS_KINDS) - 1;

static constexpr std::array<ProblemNeedChoice, to_underlying(ProblemNeed::End)> PROBLEM_NEEDS = {{
	{STR_PROBLEMS_ALL_KINDS, 0, ALL_KINDS},
	{STR_PROBLEMS_ALL_NEEDS, 1, NEED_KINDS},
	{STR_PROBLEMS_WORK_AND_SCHOOL, 2, KindBits({PeepRideKind::Work, PeepRideKind::School})},
	{STR_PROBLEMS_WORK, 3, KindBits({PeepRideKind::Work})},
	{STR_PROBLEMS_SCHOOL, 3, KindBits({PeepRideKind::School})},
	{STR_PROBLEMS_FOOD, 2, KindBits({PeepRideKind::Shop})},
	{STR_PROBLEMS_CLINIC, 2, KindBits({PeepRideKind::Clinic})},
	{STR_PROBLEMS_ALL_WISHES, 1, ALL_KINDS & ~NEED_KINDS},
	{STR_PROBLEMS_OUTINGS, 2, KindBits({PeepRideKind::Outing})},
	{STR_PROBLEMS_FAMILY, 2, KindBits({PeepRideKind::Family})},
	{STR_PROBLEMS_TRIPS, 2, KindBits({PeepRideKind::Trip})},
	{STR_PROBLEMS_GOODS, 2, KindBits({PeepRideKind::Goods})},
	{STR_PROBLEMS_MEALS, 2, KindBits({PeepRideKind::Meal})},
}};

/** What a trip was for, by #PeepRideKind. */
static constexpr std::array<StringID, PEEP_MISS_KINDS> PROBLEM_KIND_STRINGS = {
	STR_PROBLEMS_WORK,
	STR_PROBLEMS_OUTINGS,
	STR_PROBLEMS_FAMILY,
	STR_PROBLEMS_TRIPS,
	STR_PROBLEMS_FOOD,
	STR_PROBLEMS_GOODS,
	STR_PROBLEMS_CLINIC,
	STR_PROBLEMS_MEALS,
	STR_PROBLEMS_SCHOOL,
};

/** Why it missed, by #PeepMiss. */
static constexpr std::array<StringID, to_underlying(PeepMiss::End)> PROBLEM_MISS_STRINGS = {
	STR_PROBLEMS_MISS_NO_STATION,
	STR_PROBLEMS_MISS_NO_HOME_STOP,
	STR_PROBLEMS_MISS_NO_ROUTE,
	STR_PROBLEMS_MISS_NO_RETURN,
	STR_PROBLEMS_MISS_BEDS_FULL,
	STR_PROBLEMS_MISS_FAILED,
	STR_PROBLEMS_MISS_STRANDED,
	STR_PROBLEMS_MISS_CRASH,
	STR_PROBLEMS_MISS_NO_FOOD,
	STR_PROBLEMS_MISS_NO_BREAD,
	STR_PROBLEMS_MISS_NO_MILK,
	STR_PROBLEMS_MISS_NO_PROTEIN,
	STR_PROBLEMS_MISS_NO_VEGETABLES,
	STR_PROBLEMS_MISS_NO_GOODS,
	STR_PROBLEMS_MISS_NO_CLOTHES,
	STR_PROBLEMS_MISS_NO_FURNITURE,
	STR_PROBLEMS_MISS_NO_HOUSEHOLD,
	STR_PROBLEMS_MISS_NO_MEDICINE,
	STR_PROBLEMS_MISS_NO_DOCTOR,
	STR_PROBLEMS_MISS_NO_MEAL,
	STR_PROBLEMS_MISS_NO_RIDE_BY_START,
	STR_PROBLEMS_MISS_NO_RIDE_AFTER_END,
	STR_PROBLEMS_MISS_RIDE_TOO_LONG,
	STR_PROBLEMS_MISS_HOME_TOO_LATE,
};

ProblemGroup ProblemGroupOf(PeepMiss miss)
{
	switch (miss) {
		case PeepMiss::NoStation:
		case PeepMiss::NoHomeStop: return ProblemGroup::NoStop;
		case PeepMiss::NoRoute: return ProblemGroup::NoRoute;
		case PeepMiss::NoReturn: return ProblemGroup::NoReturn;
		case PeepMiss::NoRideByStart:
		case PeepMiss::NoRideAfterEnd: return ProblemGroup::Shift;
		case PeepMiss::RideTooLong:
		case PeepMiss::HomeTooLate: return ProblemGroup::TooLong;
		case PeepMiss::Failed:
		case PeepMiss::Stranded:
		case PeepMiss::Crash: return ProblemGroup::Lost;
		default: return ProblemGroup::Short;
	}
}

const ProblemGroupLook &ProblemLook(ProblemGroup group)
{
	return PROBLEM_LOOKS[to_underlying(group)];
}

const ProblemNeedChoice &ProblemNeedOf(ProblemNeed need)
{
	return PROBLEM_NEEDS[to_underlying(need)];
}

StringID ProblemKindString(PeepRideKind kind)
{
	return PROBLEM_KIND_STRINGS[to_underlying(kind)];
}

StringID ProblemMissString(PeepMiss miss)
{
	return PROBLEM_MISS_STRINGS[to_underlying(miss)];
}

static bool IsStopOf(PeepMissPlace place, CompanyID company)
{
	if (!place.IsStop()) return false;
	const Station *st = Station::GetIfValid(place.GetStop());
	return st != nullptr && st->owner == company;
}

static ProblemKey KeyOf(const PeepMissKey &entry)
{
	return {std::get<0>(entry), std::get<1>(entry), std::get<2>(entry)};
}

/** Whether @p key's misses pass @p filter but for their place. */
static bool KeyPasses(const ProblemFilter &filter, const ProblemKey &key)
{
	if (filter.town != TownID::Invalid() && key.town != filter.town) return false;
	if (!HasBit(ProblemNeedOf(filter.need).kinds, to_underlying(key.kind))) return false;
	return !filter.group.has_value() || ProblemGroupOf(key.miss) == *filter.group;
}

/** The first tile of the block at @p north that passes @p test, or INVALID_TILE. */
template <typename Test>
static TileIndex FindInBlock(TileIndex north, Test test)
{
	for (uint dy = 0; dy < PeepMissPlace::BLOCK_TILES; dy++) {
		for (uint dx = 0; dx < PeepMissPlace::BLOCK_TILES; dx++) {
			const TileIndex tile = TileXY(TileX(north) + dx, TileY(north) + dy);
			if (test(tile)) return tile;
		}
	}
	return INVALID_TILE;
}

/** Whether @p miss is also told at the homes of peeps with no store to go to. */
static bool IsNoStoreMiss(PeepMiss miss)
{
	return miss == PeepMiss::NoFood || miss == PeepMiss::NoGoods || miss == PeepMiss::NoMeal || miss == PeepMiss::NoDoctor;
}

/** The wares whose want of stock @p miss tells, none for the foods of a grocery. */
static PeepWares WaresOf(PeepMiss miss)
{
	switch (miss) {
		case PeepMiss::NoGoods:
		case PeepMiss::NoClothes:
		case PeepMiss::NoFurniture:
		case PeepMiss::NoHousehold: return PEEP_GOODS_WARES;
		case PeepMiss::NoMedicine: return PeepWare::Medicine;
		case PeepMiss::NoMeal: return PEEP_MEAL_WARES;
		default: return {};
	}
}

/** Whether the store with work tile @p tile, if any, is of the sort that @p miss, a want of stock, blames. */
static bool SellsWhatLacked(TileIndex tile, PeepMiss miss)
{
	const PeepWares wares = WaresOf(miss);
	if (wares.None()) return _peep_world.stores.contains(tile);
	if (miss == PeepMiss::NoMeal && _peep_world.meal_groceries.contains(tile)) return true;
	for (uint w = 0; w < PEEP_WARES; w++) {
		const PeepWare ware = static_cast<PeepWare>(w);
		if (wares.Test(ware) && _peep_world.errand_shelves.contains({ware, tile})) return true;
	}
	return false;
}

/** The work tile of the store in the block at @p north that @p miss blames, one still out of stock first, or INVALID_TILE when none of its sort stands there. */
static TileIndex StoreInBlock(TileIndex north, PeepMiss miss)
{
	if (miss == PeepMiss::NoDoctor || miss == PeepMiss::BedsFull) return INVALID_TILE;
	TileIndex first = INVALID_TILE;
	const TileIndex out = FindInBlock(north, [&first, miss](TileIndex tile) {
		if (!SellsWhatLacked(tile, miss)) return false;
		if (first == INVALID_TILE) first = tile;
		return PeepStoreIsOut(tile, miss);
	});
	return out != INVALID_TILE ? out : first;
}

/** Whether a filter counts an entry by its place, with the stores the company's stops reach kept for one pass over the misses. */
class PlaceTest {
private:
	std::optional<CompanyID> company;
	std::unordered_map<uint32_t, bool> reached; ///< By the work tile of a store.

	/** Whether a stop of the company reaches the store that ran out in the block @p place. */
	bool ReachesStore(PeepMiss miss, PeepMissPlace place)
	{
		const TileIndex store = StoreInBlock(place.GetBlock(), miss);
		if (store == INVALID_TILE) return false;
		const auto [it, fresh] = this->reached.try_emplace(store.base(), false);
		if (!fresh) return it->second;
		static std::vector<const Station *> stations;
		WalkStationsReaching(store, stations);
		it->second = std::ranges::any_of(stations, [this](const Station *st) { return st->owner == *this->company; });
		return it->second;
	}

public:
	explicit PlaceTest(const ProblemFilter &filter) : company(filter.company) {}

	/** Whether @p entry counts. A miss that names no town, such as a ride lost where no place is known, does not, since no reader can act on it. */
	bool operator()(const PeepMissKey &entry)
	{
		const auto &[town, kind, miss, subject, from, to] = entry;
		if (subject == TownID::Invalid()) return false;
		const ProblemGroup group = ProblemGroupOf(miss);
		if (!this->company.has_value() || group == ProblemGroup::NoStop) return true;
		if (IsStopOf(from, *this->company) || IsStopOf(to, *this->company)) return true;
		return group == ProblemGroup::Short && from.IsBlock() && this->ReachesStore(miss, from);
	}
};

/** The ends of a missed trip and what missed there. */
using PlaceParts = std::tuple<PeepMissPlace, PeepMissPlace, uint32_t>;

/** How many places of @p entries, which it sorts, missed a trip of @p trip parts or more, at least one. */
static uint32_t CountPlaces(std::vector<PlaceParts> &entries, uint32_t trip)
{
	std::ranges::sort(entries);
	uint32_t places = 0;
	for (auto it = entries.begin(); it != entries.end();) {
		const PeepMissPlace from = std::get<0>(*it);
		const PeepMissPlace to = std::get<1>(*it);
		uint64_t parts = 0;
		for (; it != entries.end() && std::get<0>(*it) == from && std::get<1>(*it) == to; ++it) parts += std::get<2>(*it);
		if (parts >= trip) places++;
	}
	return std::max<uint32_t>(places, 1);
}

/** The causes that pass @p filter and missed at least one trip, the biggest first. */
std::vector<Problem> ListProblems(const ProblemFilter &filter)
{
	static std::vector<PlaceParts> entries;
	std::vector<Problem> problems;
	const auto &misses = _peep_world.misses;
	const bool one_town = filter.town != TownID::Invalid();
	PlaceTest place_passes(filter);
	/* The store is sorted by home town, kind and reason, so a cause's entries lie together. */
	for (auto it = one_town ? misses.lower_bound(FirstMissKey(filter.town)) : misses.begin(); it != misses.end();) {
		const ProblemKey key = KeyOf(it->first);
		if (one_town && key.town != filter.town) break;
		const bool passes = KeyPasses(filter, key);
		Problem problem{key, 0, TownID::Invalid(), {}, 0};
		uint64_t parts = 0;
		uint32_t worst_parts = 0;
		entries.clear();
		for (; it != misses.end() && KeyOf(it->first) == key; ++it) {
			if (!passes || it->second == 0 || !place_passes(it->first)) continue;
			const auto &[town, kind, miss, subject, from, to] = it->first;
			parts += it->second;
			entries.emplace_back(from, to, it->second);
			if (it->second <= worst_parts) continue;
			worst_parts = it->second;
			problem.subject = subject;
			problem.worst = {from, to};
		}
		problem.missed = ClampTo<uint32_t>(parts / PeepMissPart(key.miss));
		if (problem.missed == 0) continue;
		problem.places = CountPlaces(entries, PeepMissPart(key.miss));
		problems.push_back(problem);
	}
	std::ranges::sort(problems, [](const Problem &a, const Problem &b) { return a.missed != b.missed ? a.missed > b.missed : a.key < b.key; });
	return problems;
}

/** Whether @p mark draws as a line: a ride between two ends, not a want of a stop. */
static bool IsLine(const PeepMissMark &mark)
{
	return !mark.where.from.IsNowhere() && !mark.where.to.IsNowhere() && mark.where.from != mark.where.to;
}

using MergedMarks = btree::btree_map<std::tuple<PeepMiss, PeepMissPlace, PeepMissPlace>, PeepMissMark>;

/** Add @p parts of @p kinds that missed for @p key to @p marks. */
static void MergeMark(MergedMarks &marks, const MergedMarks::key_type &key, uint32_t parts, uint16_t kinds)
{
	const auto &[miss, from, to] = key;
	PeepMissMark &mark = marks.try_emplace(key, PeepMissMark{{from, to}, miss, 0, 0}).first->second;
	mark.count = ClampTo<uint32_t>(static_cast<uint64_t>(mark.count) + parts);
	mark.kinds |= kinds;
}

/**
 * The map marks of @p problems, rows #ListProblems gave for @p filter, by reason and place. A place where a home town missed under one trip marks
 * nothing, and each home town keeps its #MAX_TOWN_LINES biggest lines, so its marks are the same alone and among all towns.
 */
std::vector<PeepMissMark> ProblemMarks(const ProblemFilter &filter, std::span<const Problem> problems)
{
	std::vector<ProblemKey> keys;
	keys.reserve(problems.size());
	for (const Problem &problem : problems) keys.push_back(problem.key);
	std::ranges::sort(keys);

	static MergedMarks merged;
	static MergedMarks of_town;
	static std::vector<PeepMissMark> town_marks;
	merged.clear();
	PlaceTest place_passes(filter);
	const auto &misses = _peep_world.misses;
	for (size_t i = 0; i < keys.size();) {
		const TownID town = keys[i].town;
		of_town.clear();
		for (; i < keys.size() && keys[i].town == town; i++) {
			const ProblemKey &key = keys[i];
			const PeepMissKey first{key.town, key.kind, key.miss, TownID::Begin(), PeepMissPlace{0}, PeepMissPlace{0}};
			for (auto it = misses.lower_bound(first); it != misses.end() && KeyOf(it->first) == key; ++it) {
				const auto &[home, kind, miss, subject, from, to] = it->first;
				if (from.IsNowhere() || !place_passes(it->first)) continue;
				MergeMark(of_town, {miss, from, to}, it->second, 1U << to_underlying(kind));
			}
		}
		town_marks.clear();
		for (const auto &[key, mark] : of_town) {
			if (mark.count >= PeepMissPart(mark.miss)) town_marks.push_back(mark);
		}
		const auto lines_end = std::ranges::stable_partition(town_marks, IsLine).begin();
		if (static_cast<size_t>(std::distance(town_marks.begin(), lines_end)) > MAX_TOWN_LINES) {
			/* Misses come in whole trips, so many lines tie. The stable sort keeps tied ones in key order. */
			std::stable_sort(town_marks.begin(), lines_end, [](const PeepMissMark &a, const PeepMissMark &b) { return a.count > b.count; });
			town_marks.erase(town_marks.begin() + MAX_TOWN_LINES, lines_end);
		}
		for (const PeepMissMark &mark : town_marks) MergeMark(merged, {mark.miss, mark.where.from, mark.where.to}, mark.count, mark.kinds);
	}
	std::vector<PeepMissMark> marks;
	marks.reserve(merged.size());
	for (const auto &[key, mark] : merged) marks.push_back(mark);
	return marks;
}

static TileIndex BlockMiddle(TileIndex north)
{
	return TileXY(TileX(north) + PeepMissPlace::BLOCK_TILES / 2, TileY(north) + PeepMissPlace::BLOCK_TILES / 2);
}

/** The walk and compass point from the centre of @p town to @p tile, with its name in front for a reader who looks at @p home. */
static std::string AwayText(const Town *town, TownID home, TileIndex tile)
{
	std::string away = PeepAwayPlace(town, tile);
	return town->index == home ? away : GetString(STR_PROBLEMS_WHERE_TOWN, town->index, away);
}

/** Whether a home in the block at @p north is lived in and passes @p test. */
template <typename Test>
static bool AnyHomeInBlock(TileIndex north, Test test)
{
	return FindInBlock(north, [&](TileIndex tile) {
		const auto building = _peep_world.buildings.find(tile);
		return building != _peep_world.buildings.end() && building->second.residents > 0 && test(tile);
	}) != INVALID_TILE;
}

/** The text and tile of one end of @p problem's pair at @p place. */
static std::pair<std::string, TileIndex> PairEnd(const Problem &problem, PeepMissPlace place)
{
	const Station *st = place.IsStop() ? Station::GetIfValid(place.GetStop()) : nullptr;
	if (st != nullptr) return {PeepStopName(st, problem.key.town), st->xy};
	if (!place.IsBlock()) return {GetString(STR_TOWN_NAME, problem.subject), Town::Get(problem.subject)->xy};
	const TileIndex middle = BlockMiddle(place.GetBlock());
	const Town *closest = CalcClosestTownFromTile(middle);
	/* A visit to family in a town with no way there has only its centre to name. */
	const bool is_town = problem.key.kind == PeepRideKind::Family && place == problem.worst.to && PeepMissPlace::Block(closest->xy) == place;
	if (is_town) return {GetString(STR_TOWN_NAME, closest->index), closest->xy};
	return {AwayText(closest, problem.key.town, middle), middle};
}

/** What the lived-in homes of @p town's peeps in the block at @p north say. */
BlockHomes HomeStops::Of(TownID town, TileIndex north)
{
	const auto [it, fresh] = this->blocks.try_emplace({town, north}, BlockHomes::Empty);
	if (!fresh) return it->second;
	bool lived_in = false;
	const bool wants_stop = AnyHomeInBlock(north, [town, &lived_in](TileIndex home) {
		lived_in = true;
		return LeisureStation(home, town) == nullptr;
	});
	if (lived_in) it->second = wants_stop ? BlockHomes::NoStop : BlockHomes::Served;
	return it->second;
}

/**
 * The block of @p problem's homes with no stop in reach still, the one that missed the most, or INVALID_TILE once each lived-in one has a stop.
 * When nobody lives in any of them now, the one that missed the most.
 */
static TileIndex HomesWithoutStop(const Problem &problem, HomeStops &home_stops)
{
	const TownID town = problem.key.town;
	bool served = false;
	const auto wants_stop = [town, &home_stops, &served](PeepMissPlace place) {
		if (!place.IsBlock()) return false;
		const BlockHomes homes = home_stops.Of(town, place.GetBlock());
		served |= homes == BlockHomes::Served;
		return homes == BlockHomes::NoStop;
	};
	const TileIndex worst = problem.worst.from.GetBlock();
	if (wants_stop(problem.worst.from)) return worst;
	std::vector<std::pair<uint32_t, PeepMissPlace>> places;
	const PeepMissKey first{town, problem.key.kind, problem.key.miss, TownID::Begin(), PeepMissPlace{0}, PeepMissPlace{0}};
	for (auto it = _peep_world.misses.lower_bound(first); it != _peep_world.misses.end() && KeyOf(it->first) == problem.key; ++it) {
		places.emplace_back(it->second, std::get<4>(it->first));
	}
	std::ranges::sort(places, std::greater{});
	const auto found = std::ranges::find_if(places, [&wants_stop](const auto &place) { return wants_stop(place.second); });
	if (found != places.end()) return found->second.GetBlock();
	return served ? INVALID_TILE : worst;
}

/** Where a want of stock happened: at the store that ran out, or with no store of its sort to go to, at the homes of @p problem's peeps. */
static ProblemWhere ShortWhere(const Problem &problem, const Town *town)
{
	const TileIndex north = problem.worst.from.GetBlock();
	const TileIndex store = StoreInBlock(north, problem.key.miss);
	if (store != INVALID_TILE) {
		const Station *stop = PeepStoreStop(store);
		std::string place = stop != nullptr ? GetString(STR_TOWN_PEOPLE_GROCERY_NEAR, PeepStopName(stop, problem.key.town)) : AwayText(town, problem.key.town, store);
		return {std::move(place), {}, store};
	}
	const TileIndex middle = BlockMiddle(north);
	std::string away = AwayText(town, problem.key.town, middle);
	const bool homes = IsNoStoreMiss(problem.key.miss) && AnyHomeInBlock(north, [](TileIndex) { return true; });
	return {homes ? GetString(STR_PROBLEMS_WHERE_HOMES, away) : std::move(away), {}, middle};
}

/** Where the place of @p problem that missed the most is. What a block stands for follows the reason (REDESIGN.md Problems window). */
ProblemWhere ProblemWhereOf(const Problem &problem, HomeStops &home_stops)
{
	const auto &[from, to] = problem.worst;
	const PeepMiss miss = problem.key.miss;
	const Town *town = Town::Get(problem.subject);
	if (!to.IsNowhere() && from != to) {
		auto [start, tile] = PairEnd(problem, from);
		return {std::move(start), PairEnd(problem, to).first, tile};
	}
	if (from.IsNowhere() || miss == PeepMiss::BedsFull) return {GetString(STR_TOWN_NAME, town->index), {}, town->xy};
	if (from.IsStop()) {
		auto [name, tile] = PairEnd(problem, from);
		return {std::move(name), {}, tile};
	}
	if (ProblemGroupOf(miss) == ProblemGroup::Short) return ShortWhere(problem, town);

	TileIndex north = from.GetBlock();
	if (miss == PeepMiss::NoHomeStop) {
		north = HomesWithoutStop(problem, home_stops);
		/* Misses fade over peep days, so homes that have a stop now still list those from before. */
		if (north == INVALID_TILE) return {GetString(STR_PROBLEMS_WHERE_SERVED), {}, BlockMiddle(from.GetBlock())};
	}
	const TileIndex middle = BlockMiddle(north);
	std::string away = AwayText(town, problem.key.town, middle);
	const bool worst_of_many = ProblemGroupOf(miss) == ProblemGroup::NoStop && problem.places > 1;
	return {worst_of_many ? GetString(STR_PROBLEMS_WHERE_WORST, away) : std::move(away), {}, middle};
}

/** A stop or town that misses may name is going, so the list reads them again before the next draw. */
void MarkPeepProblemsStale()
{
	InvalidateWindowClassesData(WindowClass::PeepProblems);
}
