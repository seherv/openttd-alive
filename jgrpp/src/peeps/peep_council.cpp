/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_council.cpp The town councils: each month's review pays and fines the companies for the items a council holds and raises the next (DESIGN.md Council, the first wishes). */

#include "../stdafx.h"
#include "peep_council_cmd.h"
#include "peep_council_gui.h"
#include "peep_internal.h"
#include "peep_town.h"
#include "../cargopacket.h"
#include "../cargotype.h"
#include "../command_type.h"
#include "../core/backup_type.hpp"
#include "../company_base.h"
#include "../company_func.h"
#include "../date_func.h"
#include "../economy_func.h"
#include "../engine_base.h"
#include "../industry.h"
#include "../industry_sizes.h"
#include "../worldgen/industry_regions.h"
#include "../news_func.h"
#include "../road.h"
#include "../roadveh.h"
#include "../station_func.h"
#include "../station_base.h"
#include "../strings_func.h"
#include "../town.h"
#include "../town_map.h"
#include "../vehicle_base.h"
#include "../viewport_func.h"
#include "../window_func.h"
#include "../table/strings.h"
#include <array>
#include <map>

#include "../safeguards.h"

/** Base money a resident gives the council's budget a month, before the character and the met share. */
static constexpr int64_t COUNCIL_MONEY_PER_RESIDENT = 3;
/** Each kind's share of the budget in percent, by #CouncilKind. */
static constexpr std::array<uint, COUNCIL_KINDS> COUNCIL_ALLOTMENT = {30, 25, 10, 20, 15, 10, 10, 15, 10};
/** The most a train or workers item pays a rider, in base money before inflation. */
static constexpr int64_t COUNCIL_MOST_PER_RIDER = 8;
/** A score or urgency of 1, in the thousandths the review counts them in. */
static constexpr uint COUNCIL_ONE = 1000;
/** The least urgency an item is raised at. */
static constexpr uint COUNCIL_RAISE_URGENCY = 250;
/** A weight that never raises the kind. */
static constexpr uint8_t COUNCIL_NEVER = 0xFF;
/** Each character's weight of each kind in tenths, by #TownCharacter, then #CouncilKind. */
static constexpr std::array<std::array<uint8_t, COUNCIL_KINDS>, to_underlying(TownCharacter::End)> COUNCIL_WEIGHTS = {{
	{10, 5, 5, 10, COUNCIL_NEVER, 15, 10, 20, 5},              // country
	{20, 15, 10, 5, 15, 10, 15, 5, 15},                        // trade
	{10, 10, 10, 15, COUNCIL_NEVER, COUNCIL_NEVER, 10, 10, 5}, // port
	{5, 10, 10, 20, 5, 5, 5, 10, 5},                           // works
	{15, 10, 10, 5, 20, 20, 10, 15, 20},                       // resort
	{15, 20, 15, 5, 10, 5, 10, 15, 15},                        // university
}};
/** Each character's budget per resident in tenths, by #TownCharacter. */
static constexpr std::array<uint, to_underlying(TownCharacter::End)> COUNCIL_CHARACTER_BUDGET = {6, 15, 10, 10, 12, 7};

static constexpr uint32_t TRAIN_RESIDENTS = 500;
static constexpr uint32_t TRAIN_NAMED_RESIDENTS = 1500;
static constexpr uint TRAIN_NAMED_TILES = 24;
static constexpr uint32_t TRAIN_LEAST_WANTED = 50;
/** Unmet months, and the score under which a train item is withdrawn after them. */
static constexpr uint8_t TRAIN_WITHDRAW_MONTHS = 6;
/** Unmet months in a row after which a stop or workers item ends, so an item no company meets frees its slot. */
static constexpr uint8_t COUNCIL_GIVE_UP_MONTHS = 12;
static constexpr uint TRAIN_WITHDRAW_SCORE = 100;
/** Boardings a peep day a town needs before its waits can raise an item. */
static constexpr uint WAITS_LEAST_BOARDINGS = 30;
static constexpr uint32_t TRUCKS_RESIDENTS = 2000;
static constexpr uint TRUCKS_BASE_LIMIT = 8;
static constexpr uint TRUCKS_PER_THOUSAND = 2;
/** Night by the peep clock, from 23:00 to 6:00, in minutes of the day. */
static constexpr uint NIGHT_FROM_MINUTE = 23 * 60;
static constexpr uint NIGHT_TO_MINUTE = 6 * 60;
static constexpr uint32_t NIGHTS_RESIDENTS = 1000;
static constexpr uint NIGHTS_BASE_LIMIT = 2;
static constexpr uint32_t NIGHTS_RESIDENTS_PER_EVENT = 5000;
static constexpr uint32_t BARRIERS_RESIDENTS = 1000;
/** Barred minutes an hour a crossing can take. */
static constexpr uint BARRIERS_LIMIT_MINUTES = 15;
/** Residents up to which a town raises its stopping trains rule, exclusive. */
static constexpr uint32_t STOPPING_MOST_RESIDENTS = 2000;
static constexpr uint STOPPING_LEAST_PASSES = 4;
static constexpr uint STOPPING_BASE_STOPS = 4;
static constexpr uint32_t STOPPING_RESIDENTS_PER_STOP = 250;
static constexpr uint32_t CLEAN_RESIDENTS = 10000;
static constexpr uint CLEAN_BASE_LIMIT = 2;
static constexpr uint32_t CLEAN_RESIDENTS_PER_BUS = 5000;
/** Residents from which a town counts its bus days, a little under the rule's size, so a town crossing it has a month counted. */
static constexpr uint32_t CLEAN_COUNT_RESIDENTS = CLEAN_RESIDENTS * 9 / 10;
/** Reviews in a row with no pass, after which a stopping trains item ends, since its line is gone. */
static constexpr uint8_t STOPPING_IDLE_MONTHS = 12;
static constexpr int STOP_CELL_TILES = 8;
static constexpr uint STOP_CENTRE_TILES = 6;
static constexpr uint32_t STOP_LEAST_RESIDENTS = 60;
/** Percent of a stop item's cell that a used stop must reach for it to be met. */
static constexpr uint STOP_MET_PERCENT = 70;
static constexpr uint WORKERS_LEAST_OPEN = 10;
/** The faded part of a mood figure left after a peep day, in 1024ths, and one ride in them (peep_mood.cpp #MOOD_DAILY_KEEP, #MOOD_PER_RIDE). */
static constexpr uint64_t FADE_KEEP = 724;
static constexpr uint64_t MOOD_PER_RIDE = 256;

/** Whether @p town holds an item of @p kind, at one lookup. */
bool CouncilTownHolds(TownID town, CouncilKind kind)
{
	const std::vector<uint16_t> &kinds = _peep_world.councils.town_kinds;
	return town.base() < kinds.size() && (kinds[town.base()] & CouncilKindBit(kind)) != 0;
}

/** Whether a company holds @p item, won in a tender. */
static bool IsHeld(const CouncilItem &item)
{
	return item.holder != CompanyID::Invalid();
}

/** Ends the hold of @p item, so the council's own pay runs again. */
static void EndHold(CouncilItem &item)
{
	item.holder = CompanyID::Invalid();
	item.held_sum = 0;
	item.held_months = 0;
	item.short_months = 0;
}

/** What a holder of @p item earns in a month with nothing short: its bid a month, or its rate times the wanted riders. */
static int64_t HeldFullPay(const CouncilItem &item)
{
	if (!CouncilPaysPerRider(item.kind)) return item.held_sum;
	return item.held_sum * static_cast<int64_t>(item.wanted) / 100;
}

/** Pays the holder of a train or workers item its rate for each of its riders, up to the wanted riders. */
static void PayHolderRiders(const CouncilItem &item, btree::btree_map<CompanyID, int64_t> &pay)
{
	const auto it = item.riders.find(item.holder);
	const uint32_t riders = it == item.riders.end() ? 0 : std::min(it->second, item.wanted);
	pay[item.holder] += item.held_sum * static_cast<int64_t>(riders) / 100;
}

/** The towns each station serves for train riders, kept for one game tick, since a train sets many trips down at one station at once. */
static std::map<StationID, std::vector<TownID>> _served_towns;
/** The towns each station's freight counts for, kept for the same tick, since a truck unloads over many ticks. */
static std::map<StationID, std::vector<TownID>> _freight_towns;
static ScaledTickCounter _served_towns_tick = UINT64_MAX;

/** Drops both station memos once the game tick moved on. */
static void AgeStationTownMemos()
{
	/* _tick_counter stands still for a whole day at a long day length, while the map changes under the memos. */
	if (_served_towns_tick == _scaled_tick_counter) return;
	_served_towns.clear();
	_freight_towns.clear();
	_served_towns_tick = _scaled_tick_counter;
}

/**
 * Redraws the old centre of each town that took up or lost the trucks rule between @p before and @p after, so the
 * no-trucks signs at its entries come and go at once.
 */
static void MarkTruckSignsDirty(const std::vector<uint16_t> &before, const std::vector<uint16_t> &after)
{
	const uint16_t bit = CouncilKindBit(CouncilKind::Trucks);
	for (size_t town = 0; town < std::max(before.size(), after.size()); town++) {
		const bool held_before = town < before.size() && (before[town] & bit) != 0;
		const bool held_after = town < after.size() && (after[town] & bit) != 0;
		if (held_before == held_after) continue;
		const TownZone *centre = TownOldCentre(TownID(static_cast<TownID::BaseType>(town)));
		if (centre == nullptr) continue;
		for (const TileIndex tile : centre->area) MarkTileDirtyByTile(tile);
	}
}

void RebuildCouncilTownKinds()
{
	_served_towns.clear();
	_freight_towns.clear();
	std::vector<uint16_t> &kinds = _peep_world.councils.town_kinds;
	const std::vector<uint16_t> kinds_before = kinds;
	kinds.assign(Town::GetPoolSize(), 0);
	uint16_t &held = _peep_world.councils.held_kinds;
	held = 0;
	for (const CouncilItem &item : _peep_world.councils.items) {
		if (item.town.base() < kinds.size()) kinds[item.town.base()] |= CouncilKindBit(item.kind);
		held |= CouncilKindBit(item.kind);
	}
	InvalidateWindowClassesData(WindowClass::CouncilList);
	InvalidateWindowClassesData(WindowClass::TownAuthority);
	InvalidateWindowClassesData(WindowClass::CouncilTender);
	RefreshCouncilCentreOutline();
	MarkTruckSignsDirty(kinds_before, kinds);
}

/** The item of @p kind @p town holds, else nullptr. A co-funded industry's workers item is held beside it, never found here. */
static CouncilItem *FindItem(TownID town, CouncilKind kind)
{
	std::vector<CouncilItem> &items = _peep_world.councils.items;
	for (auto it = std::ranges::lower_bound(items, town, {}, &CouncilItem::town); it != items.end() && it->town == town; ++it) {
		if (it->kind == kind && !it->cofunded) return &*it;
	}
	return nullptr;
}

/** The workers item of @p town for @p industry, the ordinary one or a co-funded industry's, else nullptr. */
static CouncilItem *FindWorkersItem(TownID town, IndustryID industry)
{
	std::vector<CouncilItem> &items = _peep_world.councils.items;
	for (auto it = std::ranges::lower_bound(items, town, {}, &CouncilItem::town); it != items.end() && it->town == town; ++it) {
		if (it->kind == CouncilKind::Workers && it->industry == industry) return &*it;
	}
	return nullptr;
}

/** Whether the near homes bits hold @p tile. */
static bool CouncilNearHomes(TileIndex tile)
{
	const std::vector<uint64_t> &bits = _peep_world.councils.near_homes;
	const uint32_t index = tile.base();
	return index / 64 < bits.size() && ((bits[index / 64] >> (index % 64)) & 1) != 0;
}

/** The tiles within #NEAR_HOMES_TILES of @p tile, on the map. */
static TileArea NearHomesSquare(TileIndex tile)
{
	return TileArea(tile, 1, 1).Expand(NEAR_HOMES_TILES);
}

/** Whether a house tile lies within #NEAR_HOMES_TILES of @p tile, read from the map. */
static bool HasHouseNear(TileIndex tile)
{
	for (const TileIndex near : NearHomesSquare(tile)) {
		if (IsTileType(near, TileType::House)) return true;
	}
	return false;
}

/** Sets the near homes bits of the square round the house tile @p tile in @p bits. */
static void MarkNearHomes(std::vector<uint64_t> &bits, TileIndex tile)
{
	for (const TileIndex near : NearHomesSquare(tile)) bits[near.base() / 64] |= uint64_t{1} << (near.base() % 64);
}

/** The near homes bits as the map holds them now. */
static std::vector<uint64_t> NearHomesFromMap()
{
	std::vector<uint64_t> bits(Map::Size() / 64, 0);
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (IsTileType(tile, TileType::House)) MarkNearHomes(bits, tile);
	}
	return bits;
}

void RebuildCouncilNearHomes()
{
	_peep_world.councils.near_homes = NearHomesFromMap();
}

std::optional<TileIndex> StaleCouncilNearHomes()
{
	const std::vector<uint64_t> &kept = _peep_world.councils.near_homes;
	const std::vector<uint64_t> fresh = NearHomesFromMap();
	for (size_t word = 0; word < fresh.size(); word++) {
		const uint64_t held = word < kept.size() ? kept[word] : 0;
		if (held != fresh[word]) return TileIndex(static_cast<uint32_t>(word * 64 + std::countr_zero(held ^ fresh[word])));
	}
	return std::nullopt;
}

void OnPeepCouncilHouseTile(TileIndex tile, bool built)
{
	std::vector<uint64_t> &bits = _peep_world.councils.near_homes;
	/* A new game clears the bits before its towns build, so the first house reads the map whole. */
	if (bits.size() != Map::Size() / 64) {
		RebuildCouncilNearHomes();
		return;
	}
	if (built) {
		MarkNearHomes(bits, tile);
		return;
	}
	for (const TileIndex near : NearHomesSquare(tile)) {
		const uint64_t bit = uint64_t{1} << (near.base() % 64);
		if (HasHouseNear(near)) {
			bits[near.base() / 64] |= bit;
		} else {
			bits[near.base() / 64] &= ~bit;
		}
	}
}

/** The town of the house tile nearest to @p tile within #NEAR_HOMES_TILES, the first found on a tie, else invalid. */
static TownID NearHomesTown(TileIndex tile)
{
	TownID town = TownID::Invalid();
	uint best = UINT_MAX;
	for (const TileIndex near : NearHomesSquare(tile)) {
		if (!IsTileType(near, TileType::House)) continue;
		const uint distance = DistanceManhattan(tile, near);
		if (distance >= best) continue;
		best = distance;
		town = GetTownIndex(near);
	}
	return town;
}

/** The subject of a stop item's cell in a #CouncilWant. */
static uint16_t CellSubject(int8_t cell_x, int8_t cell_y)
{
	return static_cast<uint16_t>((static_cast<uint8_t>(cell_x) << 8) | static_cast<uint8_t>(cell_y));
}

static uint16_t CouncilWantSubject(const CouncilItem &item)
{
	switch (item.kind) {
		case CouncilKind::Train: return item.named.base();
		case CouncilKind::Workers: return item.industry.base();
		case CouncilKind::Stop: return CellSubject(item.cell_x, item.cell_y);
		default: return 0;
	}
}

/** Whether @p town gave up its want of @p kind on @p subject and it still rests. */
static bool Rests(TownID town, CouncilKind kind, uint16_t subject)
{
	return _peep_world.councils.rests.contains({town, kind, subject});
}

/** The first rest @p town could hold, for walking its run in #PeepCouncils::rests. */
static CouncilWant FirstWantOf(TownID town)
{
	return {town, static_cast<CouncilKind>(0), 0};
}

/** Counts down the rests of @p town's given up wants by one review, dropping those that are over. */
static void AgeRests(TownID town)
{
	auto &rests = _peep_world.councils.rests;
	auto it = rests.lower_bound(FirstWantOf(town));
	while (it != rests.end() && std::get<0>(it->first) == town) {
		if (it->second > 1) {
			--it->second;
			++it;
			continue;
		}
		it = rests.erase(it);
	}
}

/** Drops the rests that @p drop picks. */
template <typename Tdrop>
static void DropRests(Tdrop drop)
{
	auto &rests = _peep_world.councils.rests;
	for (auto it = rests.begin(); it != rests.end();) {
		if (drop(it->first)) {
			it = rests.erase(it);
			continue;
		}
		++it;
	}
}

uint64_t FadedPerDayMilli(uint64_t faded)
{
	return faded * (1024 - FADE_KEEP) * COUNCIL_ONE / (1024 * MOOD_PER_RIDE);
}

/** Scaled ticks of the month just ended, which every month's figure is counted over. */
static uint64_t MonthTicks()
{
	return std::max<uint64_t>(PeepLastMonthTicks(), 1);
}

/** @p monthly as a figure a peep day over the month just ended, rounded. */
static uint32_t PerDay(uint64_t monthly)
{
	return ClampTo<uint32_t>((monthly * PEEP_TICKS_PER_DAY + MonthTicks() / 2) / MonthTicks());
}

/** @p daily_milli thousandths a peep day as a month's figure. */
static uint64_t PerMonth(uint64_t daily_milli)
{
	return daily_milli * MonthTicks() / (PEEP_TICKS_PER_DAY * COUNCIL_ONE);
}

uint PeepCouncilCap(const Town *t)
{
	const uint32_t residents = t->cache.population;
	if (residents < COUNCIL_RESIDENTS) return 0;
	if (residents < 500) return 1;
	if (residents < 2000) return 2;
	if (residents < 5000) return 3;
	return 4;
}

/** The met share of the town's wanted rides in percent, which sets its budget between 60% and 100%. */
static uint BudgetPercent(const Town *t)
{
	const auto it = _peep_world.moods.find(t->index);
	if (it == _peep_world.moods.end()) return 60;
	uint64_t wanted = 0;
	uint64_t met = 0;
	for (uint kind = 0; kind < PEEP_RIDE_KINDS; kind++) {
		wanted += it->second.wanted[kind];
		met += std::min(it->second.met[kind], it->second.wanted[kind]);
	}
	if (wanted == 0) return 60;
	return static_cast<uint>(60 + 40 * met / wanted);
}

/** @p base money with this month's price inflation. */
static int64_t InflatedPrice(int64_t base)
{
	return static_cast<int64_t>((static_cast<uint64_t>(base) * _economy.inflation_prices) >> 16);
}

int64_t PeepCouncilBudget(const Town *t)
{
	if (t->cache.population < COUNCIL_RESIDENTS) return 0;
	return InflatedPrice(static_cast<int64_t>(t->cache.population) * COUNCIL_MONEY_PER_RESIDENT * COUNCIL_CHARACTER_BUDGET[to_underlying(t->character)] * BudgetPercent(t) / 1000);
}

/** The allotment of @p kind out of @p budget. */
static int64_t Allotment(int64_t budget, CouncilKind kind)
{
	return budget * COUNCIL_ALLOTMENT[to_underlying(kind)] / 100;
}

/** What @p item pays a month at most out of @p budget: its allotment, or for a per rider item the rate, capped, times its wanted riders. */
static int64_t ItemWorth(int64_t budget, const CouncilItem &item)
{
	const int64_t allotment = Allotment(budget, item.kind);
	if (!CouncilPaysPerRider(item.kind) || item.wanted == 0) return allotment;
	return std::min(allotment, InflatedPrice(COUNCIL_MOST_PER_RIDER * static_cast<int64_t>(item.wanted)));
}

std::string_view CouncilKindName(CouncilKind kind)
{
	switch (kind) {
		case CouncilKind::Train: return "train";
		case CouncilKind::Waits: return "waits";
		case CouncilKind::Stop: return "stop";
		case CouncilKind::Workers: return "workers";
		case CouncilKind::Trucks: return "trucks";
		case CouncilKind::QuietNights: return "nights";
		case CouncilKind::Barriers: return "barriers";
		case CouncilKind::StoppingTrains: return "stopping";
		case CouncilKind::CleanCentre: return "clean";
		default: return "none";
	}
}

/** The side of town a stop item's cell lies on, as a compass point on screen, or nullopt for the centre. */
static std::optional<StringID> CellSide(int cell_x, int cell_y)
{
	const int dx = cell_x * STOP_CELL_TILES;
	const int dy = cell_y * STOP_CELL_TILES;
	if (static_cast<uint>(std::max(std::abs(dx), std::abs(dy))) <= STOP_CENTRE_TILES) return std::nullopt;
	/* The screen's right is +y -x, its top -x -y. */
	const int east = dy - dx;
	const int north = -(dx + dy);
	/* tan(22.5 degrees) in thousandths splits the circle into 8 sides. */
	if (std::abs(east) * 1000 < std::abs(north) * 414) return north > 0 ? STR_COUNCIL_SIDE_NORTH : STR_COUNCIL_SIDE_SOUTH;
	if (std::abs(north) * 1000 < std::abs(east) * 414) return east > 0 ? STR_COUNCIL_SIDE_EAST : STR_COUNCIL_SIDE_WEST;
	if (north > 0) return east > 0 ? STR_COUNCIL_SIDE_NORTH_EAST : STR_COUNCIL_SIDE_NORTH_WEST;
	return east > 0 ? STR_COUNCIL_SIDE_SOUTH_EAST : STR_COUNCIL_SIDE_SOUTH_WEST;
}

/** The name of @p company as it reads now, since a news item that named the company outlives a company that goes. */
static std::string NewsCompanyName(CompanyID company)
{
	return GetString(STR_COMPANY_NAME, company);
}

std::string CouncilItemTitle(const CouncilItem &item)
{
	switch (item.kind) {
		case CouncilKind::Train: return GetString(STR_COUNCIL_ITEM_TRAIN, item.named);
		case CouncilKind::Waits: return GetString(STR_COUNCIL_ITEM_WAITS);
		case CouncilKind::Stop: {
			const std::optional<StringID> side = CellSide(item.cell_x, item.cell_y);
			return side.has_value() ? GetString(STR_COUNCIL_ITEM_STOP, *side) : GetString(STR_COUNCIL_ITEM_STOP_CENTRE);
		}
		case CouncilKind::Workers: return GetString(STR_COUNCIL_ITEM_WORKERS, item.industry);
		case CouncilKind::Trucks: return GetString(STR_COUNCIL_ITEM_TRUCKS);
		case CouncilKind::QuietNights: return GetString(STR_COUNCIL_ITEM_QUIET_NIGHTS);
		case CouncilKind::Barriers: return GetString(STR_COUNCIL_ITEM_BARRIERS);
		case CouncilKind::StoppingTrains: return GetString(STR_COUNCIL_ITEM_STOPPING_TRAINS);
		case CouncilKind::CleanCentre: return GetString(STR_COUNCIL_ITEM_CLEAN_CENTRE);
		default: return {};
	}
}

/** What a stop item's figure reads. */
enum class StopState : uint8_t {
	NoStop,
	NoRiders,
	Met,
};

std::string CouncilItemNow(const CouncilItem &item)
{
	switch (item.kind) {
		case CouncilKind::Train:
			if (item.figure == 0) return GetString(STR_COUNCIL_NOW_NO_LINE);
			return GetString(STR_COUNCIL_NOW_RIDERS, item.figure, item.figure_of);
		case CouncilKind::Waits: {
			/* A reviewed month with boardings averages a wait, and an average of 0 minutes is inside any patience, so met. */
			if (item.figure == 0 && !item.met) return GetString(STR_COUNCIL_NOW_NO_RIDERS);
			return GetString(STR_COUNCIL_NOW_WAIT, item.figure, item.figure_of);
		}
		case CouncilKind::Stop:
			switch (static_cast<StopState>(item.figure)) {
				case StopState::Met: return GetString(STR_COUNCIL_NOW_MET);
				case StopState::NoRiders: return GetString(STR_COUNCIL_NOW_STOP_NO_RIDERS);
				default: return GetString(STR_COUNCIL_NOW_NO_STOP);
			}
		case CouncilKind::Workers:
			return GetString(STR_COUNCIL_NOW_JOBS, item.figure, item.figure_of);
		case CouncilKind::Trucks:
			return GetString(STR_COUNCIL_NOW_TRUCKS, item.figure, item.figure_of);
		case CouncilKind::QuietNights:
			return GetString(STR_COUNCIL_NOW_NIGHTS, item.figure, item.figure_of);
		case CouncilKind::Barriers:
			/* A limit of 0 marks a town with no counted crossing. */
			if (item.figure_of == 0) return GetString(STR_COUNCIL_NOW_NO_CROSSING);
			return GetString(STR_COUNCIL_NOW_BARRIERS, item.figure, item.figure_of);
		case CouncilKind::StoppingTrains:
			return GetString(STR_COUNCIL_NOW_STOPS, item.figure, item.figure_of);
		case CouncilKind::CleanCentre:
			return GetString(STR_COUNCIL_NOW_CLEAN, item.figure, item.figure_of);
		default: return {};
	}
}

/** Adds @p amount to @p company's share of @p pay. */
static void AddPay(btree::btree_map<CompanyID, int64_t> &pay, CompanyID company, int64_t amount)
{
	if (amount != 0) pay[company] += amount;
}

/** Splits @p worth among the companies in @p counts by their share, as pay or with @p fee as fees, touching nobody when none counted. */
static void PayByShare(const btree::btree_map<CompanyID, uint64_t> &counts, int64_t worth, btree::btree_map<CompanyID, int64_t> &pay, bool fee = false)
{
	uint64_t total = 0;
	for (const auto &[company, count] : counts) total += count;
	if (total == 0) return;
	for (const auto &[company, count] : counts) {
		const int64_t part = static_cast<int64_t>(static_cast<uint64_t>(worth) * count / total);
		AddPay(pay, company, fee ? -part : part);
	}
}

/** The riders of every company on @p item this month. */
static uint32_t ItemRiders(const CouncilItem &item)
{
	uint64_t riders = 0;
	for (const auto &[company, count] : item.riders) riders += count;
	return ClampTo<uint32_t>(riders);
}

/** Pays @p worth by riders: the rate, @p worth over the wanted riders, per rider up to them, then @p worth split by each company's riders. */
static void PayRiders(const CouncilItem &item, int64_t worth, btree::btree_map<CompanyID, int64_t> &pay)
{
	const uint32_t riders = ItemRiders(item);
	if (riders == 0 || item.wanted == 0) return;
	const int64_t split = std::max<int64_t>(riders, item.wanted);
	for (const auto &[company, count] : item.riders) AddPay(pay, company, worth * static_cast<int64_t>(count) / split);
}

/** The company with the most of @p counts, the lowest index on a tie, else invalid. */
template <typename Tmap>
static CompanyID MostOf(const Tmap &counts)
{
	CompanyID best = CompanyID::Invalid();
	int64_t most = 0;
	for (const auto &[company, count] : counts) {
		if (static_cast<int64_t>(count) > most) {
			most = static_cast<int64_t>(count);
			best = company;
		}
	}
	return best;
}

/** A town's misses for want of a route, of one quick enough or of time to get home, by the town they name, summed over the ride kinds, in faded 256ths. */
static btree::btree_map<TownID, uint64_t> NoRouteMisses(TownID town)
{
	btree::btree_map<TownID, uint64_t> named;
	for (auto it = _peep_world.misses.lower_bound(FirstMissKey(town)); it != _peep_world.misses.end() && std::get<0>(it->first) == town; ++it) {
		const PeepMiss miss = std::get<2>(it->first);
		if (miss != PeepMiss::NoRoute && miss != PeepMiss::RideTooLong && miss != PeepMiss::HomeTooLate) continue;
		named[std::get<3>(it->first)] += it->second;
	}
	return named;
}

/** Rides a peep day, in thousandths, that @p town's peeps missed for want of any route to @p named, or of one quick enough. */
static uint64_t TrainMissedMilli(TownID town, TownID named)
{
	const btree::btree_map<TownID, uint64_t> misses = NoRouteMisses(town);
	const auto it = misses.find(named);
	return it == misses.end() ? 0 : FadedPerDayMilli(it->second);
}

/** 2% of @p t's residents as rides a peep day: a train item's score divides by it, and its wanted riders start from it. */
static uint64_t TrainShare(const Town *t)
{
	return std::max<uint64_t>(t->cache.population * 2 / 100, 1);
}

/** A train item's score from @p missed_milli missed rides a day: those over 2% of the residents. */
static uint TrainScore(const Town *t, uint64_t missed_milli)
{
	return static_cast<uint>(std::min<uint64_t>(missed_milli / TrainShare(t), COUNCIL_ONE));
}

/** The town's pickups over the faded span the rides half reads: the typical wait and the boardings a peep day. */
struct TownWaits {
	uint wait = 0;
	uint64_t boardings_milli = 0;
};

static TownWaits FadedTownWaits(TownID town)
{
	uint64_t boarded = 0;
	uint64_t waited = 0;
	for (auto it = _peep_world.company_moods.lower_bound({town, CompanyID::Begin()}); it != _peep_world.company_moods.end() && it->first.first == town; ++it) {
		boarded += it->second.boarded;
		waited += it->second.waited;
	}
	if (boarded < MOOD_PER_RIDE) return {};
	return {static_cast<uint>(waited * MOOD_PER_RIDE / boarded), FadedPerDayMilli(boarded)};
}

/** Residents of the homes in one cell of a town, and of those the ones a bus, tram or train stop reaches. */
struct CellCount {
	uint32_t residents = 0;
	uint32_t unreached = 0;
	uint32_t reached_used = 0; ///< Reached by a stop with a pickup this month.
};

/** Whether @p st is a stop a stop item counts: a bus or tram stop, or a train station. */
static bool IsCouncilStop(const Station *st)
{
	return st->facilities.Any({StationFacility::BusStop, StationFacility::Train});
}

/** The cell @p tile lies in, in 8 tile steps from @p centre, the centre cell round it. */
static std::pair<int, int> CellOf(TileIndex centre, TileIndex tile)
{
	const int dx = static_cast<int>(TileX(tile)) - static_cast<int>(TileX(centre)) + STOP_CELL_TILES / 2;
	const int dy = static_cast<int>(TileY(tile)) - static_cast<int>(TileY(centre)) + STOP_CELL_TILES / 2;
	const auto floor_div = [](int a) { return a >= 0 ? a / STOP_CELL_TILES : -((-a + STOP_CELL_TILES - 1) / STOP_CELL_TILES); };
	return {floor_div(dx), floor_div(dy)};
}

/** Pickups this month at @p station. */
static uint64_t StationBoardings(StationID station)
{
	uint64_t total = 0;
	const auto &boardings = _peep_world.councils.boardings;
	for (auto it = boardings.lower_bound({station, CompanyID::Begin()}); it != boardings.end() && it->first.first == station; ++it) {
		total += it->second;
	}
	return total;
}

/**
 * Walks the homes of @p t, by cell, with the stops that reach each.
 * @param t The town.
 * @param each Called with the home's cell, its residents and the counted stops that reach it.
 */
template <typename Teach>
static void WalkTownHomes(const Town *t, Teach each)
{
	static std::vector<const Station *> reaching;
	static std::vector<const Station *> stops;
	for (auto it = _peep_world.town_homes.lower_bound({t->index, TileIndex{0}}); it != _peep_world.town_homes.end() && it->first == t->index; ++it) {
		const auto building = _peep_world.buildings.find(it->second);
		if (building == _peep_world.buildings.end() || building->second.residents == 0) continue;
		WalkStationsReaching(it->second, reaching);
		stops.clear();
		for (const Station *st : reaching) {
			if (IsCouncilStop(st)) stops.push_back(st);
		}
		each(CellOf(t->xy, it->second), building->second.residents, std::span<const Station *const>(stops));
	}
}

/** The residents of the cell of @p item, those a stop reaches, and those a stop with a pickup this month reaches, with the pickups of each company at those stops. */
static CellCount CountStopCell(const Town *t, const CouncilItem &item, btree::btree_map<CompanyID, uint64_t> &boardings)
{
	CellCount count{};
	btree::btree_set<StationID> stations;
	WalkTownHomes(t, [&](std::pair<int, int> cell, uint32_t residents, std::span<const Station *const> stops) {
		if (cell.first != item.cell_x || cell.second != item.cell_y) return;
		count.residents += residents;
		if (stops.empty()) {
			count.unreached += residents;
			return;
		}
		bool used = false;
		for (const Station *st : stops) {
			stations.insert(st->index);
			if (StationBoardings(st->index) > 0) used = true;
		}
		if (used) count.reached_used += residents;
	});
	const auto &all = _peep_world.councils.boardings;
	for (StationID station : stations) {
		for (auto it = all.lower_bound({station, CompanyID::Begin()}); it != all.end() && it->first.first == station; ++it) {
			boardings[it->first.second] += it->second;
		}
	}
	return count;
}

/** How far stops serve a cell of @p count: met when used stops reach 70% of its residents, no riders when unused ones do. */
static StopState CellStopState(const CellCount &count)
{
	const uint64_t reached = count.residents - count.unreached;
	const uint64_t met_least = static_cast<uint64_t>(count.residents) * STOP_MET_PERCENT;
	if (count.residents > 0 && count.reached_used * 100 >= met_least) return StopState::Met;
	if (count.residents > 0 && reached * 100 >= met_least) return StopState::NoRiders;
	return StopState::NoStop;
}

/** The cell of @p t with the most residents no stop reaches, from 60 or 5% of the town and not already met, as its cell and those residents. */
static std::optional<std::tuple<int, int, uint32_t>> StopTarget(const Town *t)
{
	btree::btree_map<std::pair<int, int>, CellCount> cells;
	WalkTownHomes(t, [&](std::pair<int, int> cell, uint32_t residents, std::span<const Station *const> stops) {
		CellCount &count = cells[cell];
		count.residents += residents;
		if (stops.empty()) {
			count.unreached += residents;
			return;
		}
		if (std::ranges::any_of(stops, [](const Station *st) { return StationBoardings(st->index) > 0; })) count.reached_used += residents;
	});
	const uint32_t least = std::max<uint32_t>(STOP_LEAST_RESIDENTS, t->cache.population * 5 / 100);
	std::optional<std::tuple<int, int, uint32_t>> best;
	for (const auto &[cell, count] : cells) {
		if (count.unreached < least || cell.first < INT8_MIN || cell.first > INT8_MAX || cell.second < INT8_MIN || cell.second > INT8_MAX) continue;
		if (CellStopState(count) == StopState::Met) continue;
		if (Rests(t->index, CouncilKind::Stop, CellSubject(static_cast<int8_t>(cell.first), static_cast<int8_t>(cell.second)))) continue;
		if (!best.has_value() || count.unreached > std::get<2>(*best)) best = std::tuple<int, int, uint32_t>{cell.first, cell.second, count.unreached};
	}
	return best;
}

/** Open jobs at a crew: its jobs less yesterday's shifts and the contractors. */
static uint OpenJobs(const PeepCrew &crew)
{
	const uint worked = std::min<uint>(crew.jobs, std::min<uint>(crew.turnout, crew.jobs) + PeepCrewContractors(crew));
	return crew.jobs - worked;
}

/** Whether @p industry's shortage is a transport fault, no station or no line. */
static bool ShortOfTransport(const Industry *industry)
{
	const PeepCrewShortage shortage = PeepIndustryShortage(industry);
	return shortage == PeepCrewShortage::NoStation || shortage == PeepCrewShortage::NoLine;
}

/** A candidate item with the urgency it is raised at. */
struct CouncilCandidate {
	CouncilKind kind = CouncilKind::End;
	uint urgency = 0;
	CouncilItem item{};
};

/** The urgency of @p kind for @p t at score @p score, or 0 where its character never raises it. */
static uint Urgency(const Town *t, CouncilKind kind, uint score)
{
	const uint8_t weight = COUNCIL_WEIGHTS[to_underlying(t->character)][to_underlying(kind)];
	if (weight == COUNCIL_NEVER) return 0;
	return score * weight / 10;
}

/** The train item for @p t to raise now, scored, else nullopt. @p named forces the named town. */
static std::optional<CouncilCandidate> TrainCandidate(const Town *t, std::optional<TownID> named)
{
	if (t->cache.population < TRAIN_RESIDENTS && !named.has_value()) return std::nullopt;
	TownID best = TownID::Invalid();
	uint64_t best_faded = 0;
	for (const auto &[town, faded] : NoRouteMisses(t->index)) {
		const Town *other = Town::GetIfValid(town);
		if (other == nullptr || other == t || other->cache.population < TRAIN_NAMED_RESIDENTS || DistanceManhattan(other->xy, t->xy) < TRAIN_NAMED_TILES) continue;
		if (Rests(t->index, CouncilKind::Train, town.base())) continue;
		if (faded > best_faded) {
			best_faded = faded;
			best = town;
		}
	}
	if (named.has_value()) {
		best = *named;
		best_faded = 0;
		for (const auto &[town, faded] : NoRouteMisses(t->index)) {
			if (town == best) best_faded = faded;
		}
	}
	if (best == TownID::Invalid()) return std::nullopt;
	const uint64_t missed_milli = FadedPerDayMilli(best_faded);
	CouncilCandidate candidate{CouncilKind::Train, Urgency(t, CouncilKind::Train, TrainScore(t, missed_milli))};
	candidate.item.named = best;
	/* Wanting at least the score's 2% keeps a big town from paying its whole allotment for a token service. */
	const uint64_t wanted_milli = std::max(missed_milli, TrainShare(t) * COUNCIL_ONE);
	candidate.item.wanted = std::max<uint32_t>(TRAIN_LEAST_WANTED, ClampTo<uint32_t>(PerMonth(wanted_milli)));
	return candidate;
}

static std::optional<CouncilCandidate> WaitsCandidate(const Town *t, bool forced)
{
	const TownWaits waits = FadedTownWaits(t->index);
	const uint patience = std::max(PeepTownPatience(t), 1U);
	const bool raised = waits.boardings_milli >= WAITS_LEAST_BOARDINGS * COUNCIL_ONE && waits.wait * 4 > patience * 5;
	if (!raised && !forced) return std::nullopt;
	const uint score = waits.wait > patience ? std::min<uint>((waits.wait - patience) * COUNCIL_ONE / (3 * patience), COUNCIL_ONE) : 0;
	return CouncilCandidate{CouncilKind::Waits, raised ? Urgency(t, CouncilKind::Waits, score) : 0};
}

static std::optional<CouncilCandidate> StopCandidate(const Town *t)
{
	const std::optional<std::tuple<int, int, uint32_t>> target = StopTarget(t);
	if (!target.has_value()) return std::nullopt;
	const uint64_t tenth = std::max<uint64_t>(t->cache.population / 10, 1);
	const uint score = static_cast<uint>(std::min<uint64_t>(std::get<2>(*target) * COUNCIL_ONE / tenth, COUNCIL_ONE));
	CouncilCandidate candidate{CouncilKind::Stop, Urgency(t, CouncilKind::Stop, score)};
	candidate.item.cell_x = static_cast<int8_t>(std::get<0>(*target));
	candidate.item.cell_y = static_cast<int8_t>(std::get<1>(*target));
	return candidate;
}

/** A test's stop item for @p t: the cell of its homes where @p station reaches the most residents, the station perhaps another town's. */
static std::optional<CouncilCandidate> StopCandidateAt(const Town *t, StationID station)
{
	btree::btree_map<std::pair<int, int>, uint64_t> reached;
	WalkTownHomes(t, [&](std::pair<int, int> cell, uint32_t residents, std::span<const Station *const> stops) {
		if (cell.first < INT8_MIN || cell.first > INT8_MAX || cell.second < INT8_MIN || cell.second > INT8_MAX) return;
		if (std::ranges::any_of(stops, [station](const Station *st) { return st->index == station; })) reached[cell] += residents;
	});
	if (reached.empty()) return std::nullopt;
	const auto best = std::ranges::max_element(reached, {}, [](const auto &entry) { return entry.second; });
	CouncilCandidate candidate{CouncilKind::Stop, 0};
	candidate.item.cell_x = static_cast<int8_t>(best->first.first);
	candidate.item.cell_y = static_cast<int8_t>(best->first.second);
	return candidate;
}

/** The workers item for @p t to raise now: its industry short of transport with the most open jobs. @p forced names the industry. */
static std::optional<CouncilCandidate> WorkersCandidate(const Town *t, std::optional<IndustryID> forced)
{
	const Industry *best = nullptr;
	uint best_open = 0;
	for (const Industry *industry : Industry::Iterate()) {
		if (industry->town != t || IsPeepStoreType(industry->type)) continue;
		if (forced.has_value() && industry->index != *forced) continue;
		const PeepCrew *crew = PeepIndustryCrew(industry->index);
		if (crew == nullptr) continue;
		const uint open = OpenJobs(*crew);
		if (!forced.has_value() && (open < WORKERS_LEAST_OPEN || !ShortOfTransport(industry))) continue;
		if (!forced.has_value() && Rests(t->index, CouncilKind::Workers, industry->index.base())) continue;
		/* One item an industry, so its riders count once: a co-funded industry's own item already pays for them. */
		if (FindWorkersItem(t->index, industry->index) != nullptr) continue;
		if (best == nullptr || open > best_open) {
			best = industry;
			best_open = open;
		}
	}
	if (best == nullptr) return std::nullopt;
	const uint64_t share = std::max<uint64_t>(t->cache.population * 5 / 100, 1);
	const uint score = static_cast<uint>(std::min<uint64_t>(best_open * COUNCIL_ONE / share, COUNCIL_ONE));
	CouncilCandidate candidate{CouncilKind::Workers, Urgency(t, CouncilKind::Workers, score)};
	candidate.item.industry = best->index;
	candidate.item.wanted = std::max<uint32_t>(1, ClampTo<uint32_t>(PerMonth(static_cast<uint64_t>(best_open) * COUNCIL_ONE)));
	return candidate;
}

/** The trucks a peep day a trucks item raised now in @p t allows. */
static uint TrucksLimit(const Town *t)
{
	return TRUCKS_BASE_LIMIT + TRUCKS_PER_THOUSAND * t->cache.population / 1000;
}

/** The least residents of a town that may hold the rule @p kind. */
static uint32_t RuleLeastResidents(CouncilKind kind)
{
	switch (kind) {
		case CouncilKind::Trucks: return TRUCKS_RESIDENTS;
		case CouncilKind::QuietNights: return NIGHTS_RESIDENTS;
		case CouncilKind::Barriers: return BARRIERS_RESIDENTS;
		case CouncilKind::StoppingTrains: return COUNCIL_RESIDENTS;
		case CouncilKind::CleanCentre: return CLEAN_RESIDENTS;
		default: NOT_REACHED();
	}
}

/** Whether the rule @p kind can be raised or lobbied in a town of @p residents. Stopping trains also has a top size, past which only a town that already holds it keeps it. */
static bool RuleFitsResidents(CouncilKind kind, uint32_t residents)
{
	if (residents < RuleLeastResidents(kind)) return false;
	return kind != CouncilKind::StoppingTrains || residents < STOPPING_MOST_RESIDENTS;
}

/** Each company's count in @p map, keyed by town and company, for @p town, and their sum. */
template <typename Tmap, typename Tcount>
static uint64_t TownCounts(const Tmap &map, TownID town, Tcount count, btree::btree_map<CompanyID, uint64_t> &counts)
{
	uint64_t total = 0;
	for (auto it = map.lower_bound({town, CompanyID::Begin()}); it != map.end() && it->first.first == town; ++it) {
		const uint64_t part = count(it->second);
		if (part == 0) continue;
		counts[it->first.second] += part;
		total += part;
	}
	return total;
}

/** A count kept as a plain number, for #TownCounts. */
static uint64_t PlainCount(uint32_t count)
{
	return count;
}

/** The sum of @p map's counts for @p town. */
static uint64_t TownTotal(const btree::btree_map<std::pair<TownID, CompanyID>, uint32_t> &map, TownID town)
{
	btree::btree_map<CompanyID, uint64_t> counts;
	return TownCounts(map, town, PlainCount, counts);
}

/** @p monthly a month as a count a peep day, rounded @p up or down, so a shown figure falls on the side of the limit the review found. */
static uint32_t PerDayRounded(uint64_t monthly, bool up)
{
	const uint64_t scaled = monthly * PEEP_TICKS_PER_DAY;
	return ClampTo<uint32_t>((scaled + (up ? MonthTicks() - 1 : 0)) / MonthTicks());
}

/** @p daily a peep day over the month just ended, in the unit of a month's count times a peep day's ticks, at least 1. */
static uint64_t DailyScaled(uint daily)
{
	return std::max<uint64_t>(static_cast<uint64_t>(daily) * MonthTicks(), 1);
}

/** @p monthly a month as thousandths a peep day over the month just ended. */
static uint64_t DailyMilli(uint64_t monthly)
{
	return monthly * PEEP_TICKS_PER_DAY * COUNCIL_ONE / MonthTicks();
}

/** @p figure set against @p limit as a score, 1000 at the limit and no more. */
static uint LimitScore(uint64_t figure_milli, uint limit)
{
	return static_cast<uint>(std::min<uint64_t>(figure_milli / std::max(limit, 1U), COUNCIL_ONE));
}

static std::optional<CouncilCandidate> TrucksCandidate(const Town *t, bool forced)
{
	if (TownOldCentre(t->index) == nullptr) return std::nullopt;
	if (!forced && !RuleFitsResidents(CouncilKind::Trucks, t->cache.population)) return std::nullopt;
	const uint limit = TrucksLimit(t);
	const uint score = LimitScore(DailyMilli(TownTotal(_peep_world.councils.trucks, t->index)), limit);
	CouncilCandidate candidate{CouncilKind::Trucks, Urgency(t, CouncilKind::Trucks, score)};
	candidate.item.wanted = limit;
	return candidate;
}

/** The night events in @p town this month, each company's in @p nights and its day events in @p days. */
static uint64_t TownNights(TownID town, btree::btree_map<CompanyID, uint64_t> &nights, btree::btree_map<CompanyID, uint64_t> &days)
{
	const auto &events = _peep_world.councils.events;
	TownCounts(events, town, [](const CouncilEvents &e) -> uint64_t { return e.day; }, days);
	return TownCounts(events, town, [](const CouncilEvents &e) -> uint64_t { return e.night; }, nights);
}

static std::optional<CouncilCandidate> NightsCandidate(const Town *t, bool forced)
{
	if (!forced && !RuleFitsResidents(CouncilKind::QuietNights, t->cache.population)) return std::nullopt;
	const uint limit = NIGHTS_BASE_LIMIT + t->cache.population / NIGHTS_RESIDENTS_PER_EVENT;
	btree::btree_map<CompanyID, uint64_t> nights;
	btree::btree_map<CompanyID, uint64_t> days;
	const uint score = LimitScore(DailyMilli(TownNights(t->index, nights, days)), limit);
	CouncilCandidate candidate{CouncilKind::QuietNights, Urgency(t, CouncilKind::QuietNights, score)};
	candidate.item.wanted = limit;
	return candidate;
}

/** The scaled ticks @p crossing was barred this month, its bar still running included. */
static uint64_t CrossingTicks(const CouncilCrossing &crossing)
{
	uint64_t ticks = crossing.barred;
	if (crossing.barred_from != COUNCIL_NOT_BARRED && _scaled_tick_counter > crossing.barred_from) ticks += _scaled_tick_counter - crossing.barred_from;
	return ticks;
}

/** Adds the running bar of @p crossing to its barred ticks and opens it again from now, or ends it with @p end. */
static void CarryBar(CouncilCrossing &crossing, bool end)
{
	if (crossing.barred_from == COUNCIL_NOT_BARRED) return;
	crossing.barred = ClampTo<uint32_t>(CrossingTicks(crossing));
	crossing.barred_from = end ? COUNCIL_NOT_BARRED : _scaled_tick_counter;
}

/** The barred ticks of @p town's worst crossing this month, or nullopt with no crossing counted. */
static std::optional<uint64_t> WorstCrossingTicks(TownID town)
{
	std::optional<uint64_t> worst;
	for (const auto &[tile, crossing] : _peep_world.councils.crossings) {
		if (crossing.town == town) worst = std::max(worst.value_or(0), CrossingTicks(crossing));
	}
	return worst;
}

/** @p ticks barred over the month just ended, as minutes an hour rounded up, so any time over the limit shows over it. */
static uint32_t BarredMinutesAnHour(uint64_t ticks)
{
	return ClampTo<uint32_t>((ticks * 60 + MonthTicks() - 1) / MonthTicks());
}

static std::optional<CouncilCandidate> BarriersCandidate(const Town *t, bool forced)
{
	if (!forced && !RuleFitsResidents(CouncilKind::Barriers, t->cache.population)) return std::nullopt;
	const uint64_t worst = WorstCrossingTicks(t->index).value_or(0);
	const uint score = static_cast<uint>(std::min<uint64_t>(worst * 60 * COUNCIL_ONE / DailyScaled(BARRIERS_LIMIT_MINUTES), COUNCIL_ONE));
	CouncilCandidate candidate{CouncilKind::Barriers, Urgency(t, CouncilKind::Barriers, score)};
	candidate.item.wanted = BARRIERS_LIMIT_MINUTES;
	return candidate;
}

static std::optional<CouncilCandidate> StoppingCandidate(const Town *t, bool forced)
{
	const uint32_t residents = t->cache.population;
	if (!forced && !RuleFitsResidents(CouncilKind::StoppingTrains, residents)) return std::nullopt;
	const uint64_t passes = TownTotal(_peep_world.councils.passes, t->index);
	const uint32_t passes_a_day = PerDay(passes);
	if (!forced && passes_a_day < STOPPING_LEAST_PASSES) return std::nullopt;
	const uint32_t wanted = std::max<uint32_t>(1, std::min<uint32_t>(STOPPING_BASE_STOPS + residents / STOPPING_RESIDENTS_PER_STOP, passes_a_day));
	const uint64_t stops = TownTotal(_peep_world.councils.stops, t->index);
	const uint score = LimitScore(DailyMilli(passes > stops ? passes - stops : 0), wanted);
	CouncilCandidate candidate{CouncilKind::StoppingTrains, Urgency(t, CouncilKind::StoppingTrains, score)};
	candidate.item.wanted = wanted;
	return candidate;
}

/** Whether a battery bus is on sale to any company: a road engine, not a tram, for passengers, that burns power. */
static bool BatteryBusOnSale()
{
	for (const Engine *e : Engine::IterateType(VehicleType::Road)) {
		if (e->company_avail.None() || !e->IsEnabled() || RoadTypeIsTram(e->VehInfo<RoadVehicleInfo>().roadtype)) continue;
		if (IsCargoInClass(e->GetDefaultCargoType(), CargoClass::Passengers) && PeepEngineBurnsPower(e->index).value_or(false)) return true;
	}
	return false;
}

/** Whether @p t counts its old centre's bus days: from a little under the rule's size, or while it holds the rule. */
static bool CountsBusDays(const Town *t)
{
	return t->cache.population >= CLEAN_COUNT_RESIDENTS || CouncilTownHolds(t->index, CouncilKind::CleanCentre);
}

/** Peep days @p town closed since its review, the days its bus days cover. */
static uint16_t ClosedDays(TownID town)
{
	const auto &days = _peep_world.councils.centre_days;
	const auto it = days.find(town);
	return it == days.end() ? 0 : it->second;
}

/** The days @p town's bus days cover, at least 1, to divide by. */
static uint64_t CentreDays(TownID town)
{
	return std::max<uint64_t>(ClosedDays(town), 1);
}

/** The diesel bus days in @p town's old centre this month, each company's in @p diesel and its clean bus days in @p clean. */
static uint64_t TownBusDays(TownID town, btree::btree_map<CompanyID, uint64_t> &diesel, btree::btree_map<CompanyID, uint64_t> &clean)
{
	const auto &bus_days = _peep_world.councils.bus_days;
	TownCounts(bus_days, town, [](const CouncilBusDays &days) -> uint64_t { return days.clean; }, clean);
	return TownCounts(bus_days, town, [](const CouncilBusDays &days) -> uint64_t { return days.diesel; }, diesel);
}

static std::optional<CouncilCandidate> CleanCandidate(const Town *t, bool forced)
{
	if (TownOldCentre(t->index) == nullptr) return std::nullopt;
	if (!forced && (!RuleFitsResidents(CouncilKind::CleanCentre, t->cache.population) || !BatteryBusOnSale())) return std::nullopt;
	const uint limit = CLEAN_BASE_LIMIT + t->cache.population / CLEAN_RESIDENTS_PER_BUS;
	btree::btree_map<CompanyID, uint64_t> diesel;
	btree::btree_map<CompanyID, uint64_t> clean;
	const uint score = LimitScore(TownBusDays(t->index, diesel, clean) * COUNCIL_ONE / CentreDays(t->index), limit);
	CouncilCandidate candidate{CouncilKind::CleanCentre, Urgency(t, CouncilKind::CleanCentre, score)};
	candidate.item.wanted = limit;
	return candidate;
}

/** The candidate of the rule @p kind for @p t, raised whatever its size and passes with @p forced. */
static std::optional<CouncilCandidate> RuleCandidate(Town *t, CouncilKind kind, bool forced)
{
	switch (kind) {
		case CouncilKind::Trucks:
			GiveOldCentre(t);
			return TrucksCandidate(t, forced);
		case CouncilKind::QuietNights: return NightsCandidate(t, forced);
		case CouncilKind::Barriers: return BarriersCandidate(t, forced);
		case CouncilKind::StoppingTrains: return StoppingCandidate(t, forced);
		case CouncilKind::CleanCentre:
			GiveOldCentre(t);
			return CleanCandidate(t, forced);
		default: return std::nullopt;
	}
}

/** Sets a quiet nights item's Now to this month's night events a peep day in @p t, and returns those events. */
static uint64_t FillNightsFigure(const Town *t, CouncilItem &item, btree::btree_map<CompanyID, uint64_t> &nights, btree::btree_map<CompanyID, uint64_t> &days)
{
	const uint64_t total = TownNights(t->index, nights, days);
	item.figure = PerDayRounded(total, true);
	item.figure_of = item.wanted;
	return total;
}

/** Sets a barriers item's Now to the barred minutes an hour of the worst crossing of @p t, its limit 0 with no crossing. */
static void FillBarriersFigure(const Town *t, CouncilItem &item)
{
	const std::optional<uint64_t> worst = WorstCrossingTicks(t->index);
	item.figure = worst.has_value() ? BarredMinutesAnHour(*worst) : 0;
	item.figure_of = worst.has_value() ? item.wanted : 0;
}

/** Sets a stopping trains item's Now to this month's stops a peep day in @p t, filling each company's @p stops and @p passes. Returns the stops. */
static uint64_t FillStoppingFigure(const Town *t, CouncilItem &item, btree::btree_map<CompanyID, uint64_t> &stops, btree::btree_map<CompanyID, uint64_t> &passes)
{
	TownCounts(_peep_world.councils.passes, t->index, PlainCount, passes);
	const uint64_t total = TownCounts(_peep_world.councils.stops, t->index, PlainCount, stops);
	item.figure = PerDayRounded(total, false);
	item.figure_of = item.wanted;
	return total;
}

/** Sets a clean centre item's Now to the diesel buses a day in the old centre of @p t over the days closed since its review, rounded up so a figure over the limit shows over it. Fills each company's @p diesel and @p clean bus days and returns the diesel ones. */
static uint64_t FillCleanFigure(const Town *t, CouncilItem &item, btree::btree_map<CompanyID, uint64_t> &diesel, btree::btree_map<CompanyID, uint64_t> &clean)
{
	const uint64_t total = TownBusDays(t->index, diesel, clean);
	const uint64_t days = CentreDays(t->index);
	item.figure = ClampTo<uint32_t>((total + days - 1) / days);
	item.figure_of = item.wanted;
	return total;
}

/** Sets a train item's Now to this month's riders of @p item. */
static void FillTrainFigure(CouncilItem &item)
{
	item.figure = ItemRiders(item);
	item.figure_of = item.wanted;
}

/** Sets a waits item's Now to @p wait minutes beside the patience of @p t, and returns that patience. */
static uint FillWaitsFigure(const Town *t, CouncilItem &item, uint wait)
{
	const uint patience = std::max(PeepTownPatience(t), 1U);
	item.figure = wait;
	item.figure_of = patience;
	return patience;
}

/** Sets a stop item's Now from its cell's count, adding to @p boardings each company's pickups at the stops reaching it. */
static void FillStopFigure(const Town *t, CouncilItem &item, btree::btree_map<CompanyID, uint64_t> &boardings)
{
	const CellCount count = CountStopCell(t, item, boardings);
	item.figure = to_underlying(CellStopState(count));
	item.figure_of = count.residents;
}

/** Sets a workers item's Now to today's filled shifts of its industry's jobs. */
static void FillWorkersFigure(CouncilItem &item)
{
	const PeepCrew *crew = Industry::IsValidID(item.industry) ? PeepIndustryCrew(item.industry) : nullptr;
	item.figure = 0;
	item.figure_of = 0;
	if (crew == nullptr) return;
	item.figure = std::min<uint>(crew->jobs, std::min<uint>(PeepCrewToday(*crew).shifts, crew->jobs) + PeepCrewContractors(*crew));
	item.figure_of = crew->jobs;
}

/** Sets a trucks item's Now to this month's trucks a day into the old centre of @p t, rounded up so a month over the limit shows over it, filling each company's @p trucks. Returns the trucks. */
static uint64_t FillTrucksFigure(const Town *t, CouncilItem &item, btree::btree_map<CompanyID, uint64_t> &trucks)
{
	const uint64_t total = TownCounts(_peep_world.councils.trucks, t->index, PlainCount, trucks);
	item.figure = PerDayRounded(total, true);
	item.figure_of = item.wanted;
	return total;
}

/** Sets the Now of @p item, just raised by @p t, so it reads a figure before its first review. A waits item reads the faded wait that raised it. */
static void FillRaisedFigure(const Town *t, CouncilItem &item)
{
	switch (item.kind) {
		case CouncilKind::Train: FillTrainFigure(item); break;
		case CouncilKind::Waits: FillWaitsFigure(t, item, FadedTownWaits(t->index).wait); break;
		case CouncilKind::Stop: {
			btree::btree_map<CompanyID, uint64_t> boardings;
			FillStopFigure(t, item, boardings);
			break;
		}
		case CouncilKind::Workers: FillWorkersFigure(item); break;
		case CouncilKind::Trucks: {
			btree::btree_map<CompanyID, uint64_t> trucks;
			FillTrucksFigure(t, item, trucks);
			break;
		}
		case CouncilKind::QuietNights: {
			btree::btree_map<CompanyID, uint64_t> nights;
			btree::btree_map<CompanyID, uint64_t> days;
			FillNightsFigure(t, item, nights, days);
			break;
		}
		case CouncilKind::Barriers: FillBarriersFigure(t, item); break;
		case CouncilKind::StoppingTrains: {
			btree::btree_map<CompanyID, uint64_t> stops;
			btree::btree_map<CompanyID, uint64_t> passes;
			FillStoppingFigure(t, item, stops, passes);
			break;
		}
		case CouncilKind::CleanCentre: {
			btree::btree_map<CompanyID, uint64_t> diesel;
			btree::btree_map<CompanyID, uint64_t> clean;
			FillCleanFigure(t, item, diesel, clean);
			break;
		}
		default: break;
	}
}

/** Puts out the news of @p item, raised by @p t. */
static void RaisedNews(const Town *t, const CouncilItem &item)
{
	if (item.kind == CouncilKind::CleanCentre) {
		AddTileNewsItem(GetEncodedString(STR_NEWS_COUNCIL_RAISED_CLEAN, t->index), NewsType::Councils, t->xy);
		return;
	}
	AddTileNewsItem(GetEncodedString(STR_NEWS_COUNCIL_RAISED, t->index, CouncilItemTitle(item)), NewsType::Councils, t->xy);
}

/** Puts out the news of @p company first meeting @p item of @p t. */
static void MetNews(const Town *t, const CouncilItem &item, CompanyID company)
{
	if (item.kind == CouncilKind::Trucks) {
		AddTileNewsItem(GetEncodedString(STR_NEWS_COUNCIL_MET_TRUCKS, NewsCompanyName(company), t->index), NewsType::Councils, t->xy);
		return;
	}
	if (item.kind == CouncilKind::CleanCentre) {
		AddTileNewsItem(GetEncodedString(STR_NEWS_COUNCIL_MET_CLEAN, NewsCompanyName(company), t->index), NewsType::Councils, t->xy);
		return;
	}
	AddTileNewsItem(GetEncodedString(STR_NEWS_COUNCIL_MET, NewsCompanyName(company), t->index, CouncilItemTitle(item)), NewsType::Councils, t->xy);
}

/** Adds @p candidate to @p t's items. */
static CouncilItem &AddItem(Town *t, const CouncilCandidate &candidate)
{
	CouncilItem item = candidate.item;
	item.kind = candidate.kind;
	item.town = t->index;
	FillRaisedFigure(t, item);
	std::vector<CouncilItem> &items = _peep_world.councils.items;
	/* Items stay sorted by town, so a review walks one run. */
	auto at = std::ranges::upper_bound(items, t->index, {}, &CouncilItem::town);
	at = items.insert(at, std::move(item));
	RebuildCouncilTownKinds();
	RaisedNews(t, *at);
	return *at;
}

CouncilItem *RaisePeepCouncilItem(Town *t, CouncilKind kind, std::optional<uint> subject)
{
	if (FindItem(t->index, kind) != nullptr) return nullptr;
	std::optional<CouncilCandidate> candidate;
	switch (kind) {
		case CouncilKind::Train:
			if (!subject.has_value() || !Town::IsValidID(*subject) || *subject == t->index.base()) return nullptr;
			candidate = TrainCandidate(t, TownID(*subject));
			break;
		case CouncilKind::Waits: candidate = WaitsCandidate(t, true); break;
		case CouncilKind::Stop:
			candidate = subject.has_value() ? StopCandidateAt(t, StationID(*subject)) : StopCandidate(t);
			break;
		case CouncilKind::Workers:
			if (subject.has_value() && !Industry::IsValidID(*subject)) return nullptr;
			candidate = WorkersCandidate(t, subject.has_value() ? std::optional<IndustryID>(IndustryID(*subject)) : std::nullopt);
			break;
		case CouncilKind::Trucks:
		case CouncilKind::QuietNights:
		case CouncilKind::Barriers:
		case CouncilKind::StoppingTrains:
		case CouncilKind::CleanCentre:
			candidate = RuleCandidate(t, kind, true);
			if (candidate.has_value() && subject.has_value()) candidate->item.wanted = std::max(*subject, 1U);
			break;
		default: return nullptr;
	}
	if (!candidate.has_value()) return nullptr;
	candidate->kind = kind;
	return &AddItem(t, *candidate);
}

/** Raises the most urgent item @p t holds none of, from #COUNCIL_RAISE_URGENCY. A resting want is never a candidate. */
static void RaiseNext(Town *t)
{
	std::optional<CouncilCandidate> best;
	const auto consider = [&](std::optional<CouncilCandidate> candidate) {
		if (!candidate.has_value() || candidate->urgency < COUNCIL_RAISE_URGENCY) return;
		if (!best.has_value() || candidate->urgency > best->urgency) best = std::move(candidate);
	};
	if (FindItem(t->index, CouncilKind::Train) == nullptr) consider(TrainCandidate(t, std::nullopt));
	if (FindItem(t->index, CouncilKind::Waits) == nullptr) consider(WaitsCandidate(t, false));
	if (FindItem(t->index, CouncilKind::Stop) == nullptr) consider(StopCandidate(t));
	if (FindItem(t->index, CouncilKind::Workers) == nullptr) consider(WorkersCandidate(t, std::nullopt));
	for (const CouncilKind rule : {CouncilKind::Trucks, CouncilKind::QuietNights, CouncilKind::Barriers, CouncilKind::StoppingTrains, CouncilKind::CleanCentre}) {
		if (FindItem(t->index, rule) == nullptr) consider(RuleCandidate(t, rule, false));
	}
	if (best.has_value()) AddItem(t, *best);
}

/** Notes the month's outcome for @p item: met or not, and the news of its first meeting by @p company. */
static void NoteMet(const Town *t, CouncilItem &item, bool met, CompanyID company)
{
	item.met = met;
	if (!met) {
		item.unmet = static_cast<uint8_t>(std::min<uint>(item.unmet + 1, UINT8_MAX));
		return;
	}
	item.unmet = 0;
	if (item.met_age == COUNCIL_NEVER_MET) item.met_age = 0;
	if (!item.met_news && Company::IsValidID(company)) {
		item.met_news = true;
		MetNews(t, item, company);
	}
}

/** Pays a train item: the rate per rider, met from half the wanted riders. */
static void ReviewTrain(const Town *t, CouncilItem &item, int64_t worth, btree::btree_map<CompanyID, int64_t> &pay)
{
	FillTrainFigure(item);
	if (IsHeld(item)) {
		PayHolderRiders(item, pay);
	} else {
		PayRiders(item, worth, pay);
	}
	NoteMet(t, item, item.figure * 2 >= item.wanted, MostOf(item.riders));
}

/** Pays a waits item: each company its share of the pickups, in full inside the patience and down to nothing at twice it. */
static void ReviewWaits(const Town *t, CouncilItem &item, int64_t worth, btree::btree_map<CompanyID, int64_t> &pay)
{
	uint64_t boarded = 0;
	uint64_t minutes = 0;
	const auto &all = _peep_world.councils.waits;
	const auto first = all.lower_bound({t->index, CompanyID::Begin()});
	for (auto it = first; it != all.end() && it->first.first == t->index; ++it) {
		boarded += it->second.boarded;
		minutes += it->second.minutes;
	}
	const uint patience = FillWaitsFigure(t, item, boarded == 0 ? 0 : static_cast<uint>(minutes / boarded));
	const auto keep = [patience](const CouncilWait &part) -> uint64_t {
		const uint wait = part.minutes / part.boarded;
		return wait <= patience ? patience : (wait >= 2 * patience ? 0 : 2 * patience - wait);
	};
	btree::btree_map<CompanyID, uint64_t> shares;
	for (auto it = first; boarded > 0 && it != all.end() && it->first.first == t->index; ++it) {
		const CouncilWait &part = it->second;
		if (part.boarded == 0) continue;
		shares[it->first.second] = part.boarded;
		if (IsHeld(item)) continue;
		AddPay(pay, it->first.second, static_cast<int64_t>(static_cast<uint64_t>(worth) * part.boarded * keep(part) / (boarded * patience)));
	}
	if (IsHeld(item)) {
		/* The holder's own wait alone decides, whatever its share of the boardings. */
		const auto held = all.find({t->index, item.holder});
		if (held != all.end() && held->second.boarded > 0) AddPay(pay, item.holder, item.held_sum * static_cast<int64_t>(keep(held->second)) / patience);
	}
	NoteMet(t, item, boarded > 0 && item.figure <= patience, MostOf(shares));
}

/** Pays a stop item in a met month, split by the pickups at the stops that reach its cell. */
static void ReviewStop(const Town *t, CouncilItem &item, int64_t worth, btree::btree_map<CompanyID, int64_t> &pay)
{
	btree::btree_map<CompanyID, uint64_t> boardings;
	FillStopFigure(t, item, boardings);
	const bool met = static_cast<StopState>(item.figure) == StopState::Met;
	uint64_t total = 0;
	for (const auto &[company, pickups] : boardings) total += pickups;
	if (IsHeld(item)) {
		const auto held = boardings.find(item.holder);
		if (met && held != boardings.end() && held->second > 0) AddPay(pay, item.holder, item.held_sum);
	} else if (met && total > 0) {
		for (const auto &[company, pickups] : boardings) AddPay(pay, company, static_cast<int64_t>(static_cast<uint64_t>(worth) * pickups / total));
	}
	NoteMet(t, item, met, MostOf(boardings));
}

/** Pays a workers item by its riders, met once the shortage is no transport fault and riders came. */
static void ReviewWorkers(const Town *t, CouncilItem &item, int64_t worth, btree::btree_map<CompanyID, int64_t> &pay)
{
	const Industry *industry = Industry::GetIfValid(item.industry);
	FillWorkersFigure(item);
	if (IsHeld(item)) {
		PayHolderRiders(item, pay);
	} else {
		PayRiders(item, worth, pay);
	}
	NoteMet(t, item, industry != nullptr && ItemRiders(item) > 0 && !ShortOfTransport(industry), MostOf(item.riders));
}

/** Pays a trucks item kept by the freight each company delivered to the town, and fines a broken one by each company's trucks over the limit. */
static void ReviewTrucks(const Town *t, CouncilItem &item, int64_t worth, btree::btree_map<CompanyID, int64_t> &pay)
{
	btree::btree_map<CompanyID, uint64_t> trucks;
	const uint64_t total = FillTrucksFigure(t, item, trucks);
	const uint64_t limit_month = std::max<uint64_t>(static_cast<uint64_t>(item.wanted) * MonthTicks() / PEEP_TICKS_PER_DAY, 1);
	const bool kept = total <= limit_month;
	btree::btree_map<CompanyID, uint64_t> freight;
	TownCounts(_peep_world.councils.freight, t->index, PlainCount, freight);
	if (kept) {
		PayByShare(freight, worth, pay);
	} else {
		/* Each truck over the limit costs the allotment over a month of trucks at the limit, charged by each company's share of the trucks. */
		PayByShare(trucks, static_cast<int64_t>(static_cast<uint64_t>(worth) * (total - limit_month) / limit_month), pay, true);
	}
	NoteMet(t, item, kept, kept ? MostOf(freight) : CompanyID::Invalid());
}

/** Pays a quiet nights item kept by each company's day events, and fines a broken one by each company's share of the night events. */
static void ReviewNights(const Town *t, CouncilItem &item, int64_t worth, btree::btree_map<CompanyID, int64_t> &pay)
{
	btree::btree_map<CompanyID, uint64_t> nights;
	btree::btree_map<CompanyID, uint64_t> days;
	const uint64_t total = FillNightsFigure(t, item, nights, days);
	const uint64_t total_scaled = total * PEEP_TICKS_PER_DAY;
	const uint64_t limit_scaled = DailyScaled(item.wanted);
	const bool kept = total_scaled <= limit_scaled;
	if (kept) {
		PayByShare(days, worth, pay);
	} else {
		/* Each night event over the limit costs the allotment over a month of nights at the limit. */
		const int64_t fees = static_cast<int64_t>(static_cast<uint64_t>(worth) * (total_scaled - limit_scaled) / limit_scaled);
		PayByShare(nights, fees, pay, true);
	}
	NoteMet(t, item, kept, kept ? MostOf(days) : CompanyID::Invalid());
}

/** Pays a clean centre item kept by each company's clean bus days, and fines a broken one by each company's share of the diesel bus days. */
static void ReviewClean(const Town *t, CouncilItem &item, int64_t worth, btree::btree_map<CompanyID, int64_t> &pay)
{
	/* From day length 20 down, a month can pass with no peep midnight. The town then has no day to weigh and gets no verdict. */
	if (ClosedDays(t->index) == 0) return;
	btree::btree_map<CompanyID, uint64_t> diesel;
	btree::btree_map<CompanyID, uint64_t> clean;
	const uint64_t total = FillCleanFigure(t, item, diesel, clean);
	/* Whole bus days against whole closed days, since a month holds 3 to 5 peep midnights and a bus counts once a day. */
	const uint64_t limit = std::max<uint64_t>(static_cast<uint64_t>(item.wanted) * CentreDays(t->index), 1);
	const bool kept = total <= limit;
	if (kept) {
		PayByShare(clean, worth, pay);
	} else {
		/* Each diesel bus day over the limit costs the allotment over a month of bus days at the limit. */
		const int64_t fees = static_cast<int64_t>(static_cast<uint64_t>(worth) * (total - limit) / limit);
		PayByShare(diesel, fees, pay, true);
	}
	NoteMet(t, item, kept, kept ? MostOf(clean) : CompanyID::Invalid());
}

/**
 * Pays a barriers item kept by each company's train stops, and fines each crossing over the limit to its rail owner.
 * A month with no crossing in the town has nothing to keep and pays nothing (DESIGN.md Council rules).
 */
static void ReviewBarriers(const Town *t, CouncilItem &item, int64_t worth, btree::btree_map<CompanyID, int64_t> &pay)
{
	FillBarriersFigure(t, item);
	const uint64_t limit_scaled = DailyScaled(item.wanted);
	bool kept = true;
	bool crossed = false;
	for (const auto &[tile, crossing] : _peep_world.councils.crossings) {
		if (crossing.town != t->index) continue;
		crossed = true;
		const uint64_t barred_scaled = CrossingTicks(crossing) * 60;
		if (barred_scaled <= limit_scaled) continue;
		kept = false;
		/* Each barred minute over the limit costs the allotment over a month of minutes at the limit. */
		AddPay(pay, crossing.owner, -static_cast<int64_t>(static_cast<uint64_t>(worth) * (barred_scaled - limit_scaled) / limit_scaled));
	}
	btree::btree_map<CompanyID, uint64_t> stops;
	TownCounts(_peep_world.councils.stops, t->index, PlainCount, stops);
	const bool pays = kept && crossed;
	if (pays) PayByShare(stops, worth, pay);
	NoteMet(t, item, kept, pays ? MostOf(stops) : CompanyID::Invalid());
}

/** Pays a stopping trains item kept by each company's stops, and fines a broken one by each company's passes without a stop. */
static void ReviewStopping(const Town *t, CouncilItem &item, int64_t worth, btree::btree_map<CompanyID, int64_t> &pay)
{
	btree::btree_map<CompanyID, uint64_t> stops;
	btree::btree_map<CompanyID, uint64_t> passes;
	const uint64_t total = FillStoppingFigure(t, item, stops, passes);
	const uint64_t total_scaled = total * PEEP_TICKS_PER_DAY;
	const uint64_t wanted_scaled = DailyScaled(item.wanted);
	const bool kept = total_scaled >= wanted_scaled;
	if (kept) {
		PayByShare(stops, worth, pay);
	} else {
		const int64_t fees = static_cast<int64_t>(static_cast<uint64_t>(worth) * (wanted_scaled - total_scaled) / wanted_scaled);
		btree::btree_map<CompanyID, uint64_t> missed;
		for (const auto &[company, count] : passes) {
			const auto stopped = stops.find(company);
			const uint64_t stopped_count = stopped != stops.end() ? stopped->second : 0;
			if (count > stopped_count) missed[company] = count - stopped_count;
		}
		PayByShare(missed, fees, pay, true);
	}
	item.idle_months = passes.empty() ? static_cast<uint8_t>(std::min<uint>(item.idle_months + 1, UINT8_MAX)) : 0;
	NoteMet(t, item, kept, kept ? MostOf(stops) : CompanyID::Invalid());
}

/** Drops @p town's counted crossings whose tile no longer holds a level crossing. */
static void DropGoneCrossings(TownID town)
{
	auto &crossings = _peep_world.councils.crossings;
	for (auto it = crossings.begin(); it != crossings.end();) {
		it = it->second.town == town && !IsLevelCrossingTile(it->first) ? crossings.erase(it) : std::next(it);
	}
}

/** Whether @p item ends by neither age nor unmet months now: while in tender or held, and in its bonus year after a takeover. */
static bool IsShielded(const CouncilItem &item)
{
	return !item.bids.empty() || IsHeld(item) || item.bonus_months > 0;
}

/** How an item ends at a review. */
enum class ItemEnd : uint8_t {
	None,    ///< It runs on.
	Over,    ///< Its met run is over, or its named town or industry is gone.
	GivenUp, ///< The council gave up on it, so its want rests.
};

/** How @p item ends: 12 months past its first met month, a gone town or industry, a train no route needs any more, or a stop or workers item unmet for a year. */
static ItemEnd ItemEnds(const Town *t, const CouncilItem &item)
{
	if (IsShielded(item)) {
		const bool gone = (item.kind == CouncilKind::Train && !Town::IsValidID(item.named)) || (item.kind == CouncilKind::Workers && !Industry::IsValidID(item.industry)) ||
				(item.kind == CouncilKind::StoppingTrains && item.idle_months >= STOPPING_IDLE_MONTHS);
		return gone ? ItemEnd::Over : ItemEnd::None;
	}
	const bool met_run_over = item.met_age != COUNCIL_NEVER_MET && item.met_age >= COUNCIL_MET_MONTHS;
	switch (item.kind) {
		case CouncilKind::Train:
			if (!Town::IsValidID(item.named) || met_run_over) return ItemEnd::Over;
			if (item.unmet >= TRAIN_WITHDRAW_MONTHS && TrainScore(t, TrainMissedMilli(t->index, item.named)) < TRAIN_WITHDRAW_SCORE) return ItemEnd::GivenUp;
			return ItemEnd::None;
		case CouncilKind::Workers:
			if (!Industry::IsValidID(item.industry)) return ItemEnd::Over;
			[[fallthrough]];
		case CouncilKind::Stop:
			if (met_run_over) return ItemEnd::Over;
			return item.unmet >= COUNCIL_GIVE_UP_MONTHS ? ItemEnd::GivenUp : ItemEnd::None;
		case CouncilKind::StoppingTrains:
			return item.idle_months >= STOPPING_IDLE_MONTHS ? ItemEnd::Over : ItemEnd::None;
		default:
			return ItemEnd::None;
	}
}

/** Drops the entries of @p town from @p map, keyed by town and company. */
template <typename Tmap>
static void EraseTown(Tmap &map, TownID town)
{
	auto it = map.lower_bound({town, CompanyID::Begin()});
	while (it != map.end() && it->first.first == town) it = map.erase(it);
}

/** Drops the month's counters of @p town once its review read them. */
static void ClearTownCounters(TownID town)
{
	PeepCouncils &councils = _peep_world.councils;
	EraseTown(councils.trucks, town);
	EraseTown(councils.freight, town);
	EraseTown(councils.waits, town);
	EraseTown(councils.events, town);
	EraseTown(councils.passes, town);
	EraseTown(councils.stops, town);
	EraseTown(councils.bus_days, town);
	councils.centre_days.erase(town);
	for (auto &[tile, crossing] : councils.crossings) {
		if (crossing.town != town) continue;
		CarryBar(crossing, false);
		crossing.barred = 0;
	}
}

/** Updates the windows that show @p town's council items after a review, tender, lobby or site changed them, on every side. */
static void CouncilItemsChanged(TownID town)
{
	InvalidateWindowData(WindowClass::TownAuthority, town);
	/* The list holds copies of each item's figures, so it must rebuild, not only repaint. */
	InvalidateWindowClassesData(WindowClass::CouncilList);
	for (uint kind = 0; kind < COUNCIL_KINDS; kind++) InvalidateWindowData(WindowClass::CouncilTender, town.base() * COUNCIL_KINDS + kind);
}

/** Puts out @p headline about the tender of @p item of @p t, a click on which opens the tender window. */
static void TenderNews(const Town *t, const CouncilItem &item, EncodedString &&headline)
{
	AddNewsItem(std::move(headline), NewsType::Councils, NewsStyle::Thin, {NewsFlag::NoTransparency, NewsFlag::Shaded}, t->xy, {}, CouncilTenderNewsData(t->index, item.kind));
}

/** Puts out the news of @p company losing @p item of @p t, taken back after its short months. */
static void TakenNews(const Town *t, const CouncilItem &item, CompanyID company)
{
	TenderNews(t, item, GetEncodedString(STR_NEWS_COUNCIL_TENDER_TAKEN, NewsCompanyName(company), t->index, CouncilItemTitle(item)));
}

/** Counts the month of @p item's hold from @p item_pay: a short month, the takeover after #COUNCIL_SHORT_MONTHS of them, or the end of the hold. */
static void ReviewHold(const Town *t, CouncilItem &item, const btree::btree_map<CompanyID, int64_t> &item_pay)
{
	const auto earned = item_pay.find(item.holder);
	const int64_t got = earned == item_pay.end() ? 0 : earned->second;
	/* The month the tender closed in was only partly the holder's, so it is never short. */
	if (item.held_months < COUNCIL_HOLD_MONTHS) item.short_months = got * 2 < HeldFullPay(item) ? item.short_months + 1 : 0;
	item.held_months--;
	if (item.short_months >= COUNCIL_SHORT_MONTHS) {
		TakenNews(t, item, item.holder);
		item.former = item.holder;
		item.bonus_months = COUNCIL_BONUS_MONTHS;
		EndHold(item);
		return;
	}
	if (item.held_months == 0) EndHold(item);
}

/** Adds a quarter to what every company but the former holder earned from @p item in its bonus year, and counts the year down. */
static void PayBonus(CouncilItem &item, btree::btree_map<CompanyID, int64_t> &item_pay)
{
	for (auto &[company, amount] : item_pay) {
		if (amount > 0 && company != item.former) amount += amount / 4;
	}
	if (--item.bonus_months == 0) item.former = CompanyID::Invalid();
}

static CouncilSponsorship *RunningDistrict(TownID town);
static int64_t StopDistrict(CouncilSponsorship &district, uint homes);
static void StopReviewedDistrict(const Town *t, CouncilSponsorship &district, uint homes);
static void ReviewDistrict(const Town *t);
static int64_t PayIndustryCloseShare(CouncilSponsorship &sponsorship, CompanyID company);
static void HandOverSponsorships(CompanyID company, CompanyID successor);

/** Counts down the lift of each running sponsorship of @p town at its review. A record whose lift ran out stays as its site's plaque. */
static void AgeSponsorships(TownID town)
{
	for (CouncilSponsorship &sponsorship : _peep_world.councils.sponsors) {
		if (sponsorship.town == town && sponsorship.months > 0) sponsorship.months--;
	}
}

/** Counts down the reviews left in @p rests for @p town, dropping the entry at the last. */
static void AgeTownRest(btree::btree_map<TownID, uint8_t> &rests, TownID town)
{
	const auto it = rests.find(town);
	if (it == rests.end()) return;
	if (it->second > 1) {
		--it->second;
		return;
	}
	rests.erase(it);
}

void EndPeepCouncilMonth()
{
	_peep_world.councils.boardings.clear();
}

void ForgetCouncilStation(StationID station)
{
	PeepCouncils &councils = _peep_world.councils;
	auto it = councils.boardings.lower_bound({station, CompanyID::Begin()});
	while (it != councils.boardings.end() && it->first.first == station) it = councils.boardings.erase(it);
	_served_towns.erase(station);
	_freight_towns.erase(station);
	/* A reused ID must not keep a district running, so the review finds the station gone. */
	for (CouncilSponsorship &sponsorship : councils.sponsors) {
		if (sponsorship.station == station) sponsorship.station = StationID::Invalid();
	}
}

/** Airport @p from becomes part of @p to, so a district paid for beside it keeps running. */
void MoveCouncilStation(StationID from, StationID to)
{
	for (CouncilSponsorship &sponsorship : _peep_world.councils.sponsors) {
		if (sponsorship.station == from) sponsorship.station = to;
	}
}

void ReviewPeepCouncil(Town *t)
{
	GiveOldCentre(t);
	/* A sponsorship lifts the town's rating, not its council's pay, so its months run on in a town that lost its council. */
	AgeSponsorships(t->index);
	AgeTownRest(_peep_world.councils.industry_rests, t->index);
	ReviewDistrict(t);
	std::vector<CouncilItem> &items = _peep_world.councils.items;
	if (t->cache.population < COUNCIL_RESIDENTS) {
		/* A town that shrank under the threshold has no council, so its items go with it. */
		if (std::erase_if(items, [t](const CouncilItem &item) { return item.town == t->index; }) > 0) RebuildCouncilTownKinds();
		ClearTownCounters(t->index);
		EraseTown(_peep_world.councils.earned, t->index);
		DropRests([t](const CouncilWant &want) { return std::get<0>(want) == t->index; });
		_peep_world.councils.lobby_rests.erase(t->index);
		return;
	}
	AgeRests(t->index);
	AgeTownRest(_peep_world.councils.lobby_rests, t->index);
	DropGoneCrossings(t->index);
	const int64_t budget = PeepCouncilBudget(t);
	btree::btree_map<CompanyID, int64_t> pay;
	bool ended = false;
	for (CouncilItem &item : items) {
		if (item.town != t->index) continue;
		const int64_t worth = ItemWorth(budget, item);
		btree::btree_map<CompanyID, int64_t> item_pay;
		item.age = static_cast<uint16_t>(std::min<uint>(item.age + 1, UINT16_MAX - 1));
		if (item.met_age != COUNCIL_NEVER_MET) item.met_age++;
		switch (item.kind) {
			case CouncilKind::Train: ReviewTrain(t, item, worth, item_pay); break;
			case CouncilKind::Waits: ReviewWaits(t, item, worth, item_pay); break;
			case CouncilKind::Stop: ReviewStop(t, item, worth, item_pay); break;
			case CouncilKind::Workers: ReviewWorkers(t, item, worth, item_pay); break;
			case CouncilKind::Trucks: ReviewTrucks(t, item, worth, item_pay); break;
			case CouncilKind::QuietNights: ReviewNights(t, item, worth, item_pay); break;
			case CouncilKind::Barriers: ReviewBarriers(t, item, worth, item_pay); break;
			case CouncilKind::StoppingTrains: ReviewStopping(t, item, worth, item_pay); break;
			case CouncilKind::CleanCentre: ReviewClean(t, item, worth, item_pay); break;
			default: break;
		}
		if (IsHeld(item)) {
			ReviewHold(t, item, item_pay);
		} else if (item.bonus_months > 0) {
			PayBonus(item, item_pay);
		}
		item.paid = 0;
		item.earned.clear();
		for (const auto &[company, earned] : item_pay) {
			if (earned == 0) continue;
			item.paid += earned;
			item.earned[company] = earned;
			pay[company] += earned;
		}
		item.riders.clear();
		const ItemEnd end = ItemEnds(t, item);
		if (end == ItemEnd::None) continue;
		if (end == ItemEnd::GivenUp) _peep_world.councils.rests[{t->index, item.kind, CouncilWantSubject(item)}] = COUNCIL_REST_MONTHS;
		item.kind = CouncilKind::End;
		ended = true;
	}
	if (ended) {
		std::erase_if(items, [](const CouncilItem &item) { return item.kind == CouncilKind::End; });
		RebuildCouncilTownKinds();
	}
	const uint held = static_cast<uint>(std::ranges::count(items, t->index, &CouncilItem::town));
	if (held < PeepCouncilCap(t)) RaiseNext(t);
	EraseTown(_peep_world.councils.earned, t->index);
	for (const auto &[company, amount] : pay) {
		if (amount != 0) _peep_world.councils.earned[{t->index, company}] = amount;
		if (Company::IsValidID(company)) SubtractMoneyFromCompany(company, CommandCost(ExpensesType::CouncilPayments, -Money(amount)));
	}
	ClearTownCounters(t->index);
	CouncilItemsChanged(t->index);
}

/** The towns whose homes or centre the walk zone of @p station reaches, sorted: a train rider's trip counts for the items naming them. Only the centres of towns a train item names are tested. */
static const std::vector<TownID> &ServedTowns(StationID station)
{
	AgeStationTownMemos();
	auto [served, added] = _served_towns.try_emplace(station);
	std::vector<TownID> &towns = served->second;
	if (!added) return towns;
	const WalkZone *zone = GetWalkZone(station);
	if (zone == nullptr) return towns;
	for (TileIndex tile : zone->area) {
		if (IsTileType(tile, TileType::House) && zone->Contains(tile)) towns.push_back(GetTownIndex(tile));
	}
	for (const CouncilItem &item : _peep_world.councils.items) {
		if (item.kind != CouncilKind::Train) continue;
		for (TownID town : {item.town, item.named}) {
			const Town *t = Town::GetIfValid(town);
			if (t != nullptr && zone->Contains(t->xy)) towns.push_back(town);
		}
	}
	std::ranges::sort(towns);
	const auto repeated = std::ranges::unique(towns);
	towns.erase(repeated.begin(), repeated.end());
	return towns;
}

/** Whether a walk zone's served @p towns hold @p town. */
static bool Serves(const std::vector<TownID> &towns, TownID town)
{
	return std::ranges::binary_search(towns, town);
}

/** Whether a ride from @p from to @p at spans at least half the way between the centres of train item @p item's towns, so a ride inside one town never counts. */
static bool SpansTownPair(const CouncilItem &item, const Station *from, const Station *at)
{
	const Town *t = Town::GetIfValid(item.town);
	const Town *named = Town::GetIfValid(item.named);
	if (t == nullptr || named == nullptr) return false;
	return DistanceManhattan(from->xy, at->xy) * 2 >= DistanceManhattan(t->xy, named->xy);
}

void OnPeepCouncilAlighted(CargoPacket *cp, uint count, StationID station, const Vehicle *front, bool transfer)
{
	PeepCouncils &councils = _peep_world.councils;
	if ((councils.held_kinds & CouncilKindBit(CouncilKind::Train)) == 0 || cp->IsCouncilCounted() || count == 0) return;
	if (front == nullptr || front->type != VehicleType::Train || !Company::IsValidID(front->owner)) return;
	const PeepTrip trip = cp->GetPeepTrip();
	if (station == trip.from) return;
	const Station *from_st = Station::GetIfValid(trip.from);
	const Station *at_st = Station::GetIfValid(station);
	if (from_st == nullptr || at_st == nullptr) return;
	const std::vector<TownID> &served_at = ServedTowns(station);
	const auto named_here = [&](const CouncilItem &item) {
		return item.kind == CouncilKind::Train && (Serves(served_at, item.town) || Serves(served_at, item.named));
	};
	if (std::ranges::none_of(councils.items, named_here)) return;
	const std::vector<TownID> &served_from = ServedTowns(trip.from);
	const std::vector<TownID> &served_to = ServedTowns(trip.to);
	bool counted = false;
	for (CouncilItem &item : councils.items) {
		if (item.kind != CouncilKind::Train) continue;
		/* A trip that only passes through the arrival town counts for neither, as one from a third town does not. */
		const bool outward = Serves(served_from, item.town) && Serves(served_at, item.named) && Serves(served_to, item.named);
		const bool homeward = Serves(served_from, item.named) && Serves(served_at, item.town) && Serves(served_to, item.town);
		if (!outward && !homeward) continue;
		/* A walk zone can reach a home of the other town, which alone would count a ride inside one town. */
		if (!SpansTownPair(item, from_st, at_st)) continue;
		uint32_t &riders = item.riders[front->owner];
		riders = ClampTo<uint32_t>(static_cast<uint64_t>(riders) + count);
		counted = true;
	}
	/* The trip ends in this town, so a later leg in it carries the same riders. */
	if (counted && transfer) cp->SetCouncilCounted();
}

void OnPeepCouncilWorkerArrived(TileIndex work, Owner carrier)
{
	if (!IsTileType(work, TileType::Industry) || !Company::IsValidID(carrier)) return;
	const Industry *industry = Industry::GetByTile(work);
	if (!CouncilTownHolds(industry->town->index, CouncilKind::Workers)) return;
	CouncilItem *item = FindWorkersItem(industry->town->index, industry->index);
	if (item != nullptr) item->riders[carrier]++;
}

void OnPeepCouncilBoarding(TownID town, CompanyID company, StationID station, uint count, uint waited, uint64_t minutes)
{
	PeepCouncils &councils = _peep_world.councils;
	if (waited > 0 && CouncilTownHolds(town, CouncilKind::Waits)) {
		CouncilWait &part = councils.waits[{town, company}];
		part.boarded = ClampTo<uint32_t>(static_cast<uint64_t>(part.boarded) + waited);
		part.minutes = ClampTo<uint32_t>(static_cast<uint64_t>(part.minutes) + minutes);
	}
	if ((councils.held_kinds & CouncilKindBit(CouncilKind::Stop)) == 0 || !Station::IsValidID(station)) return;
	uint32_t &boarded = councils.boardings[{station, company}];
	boarded = ClampTo<uint32_t>(static_cast<uint64_t>(boarded) + count);
}

/** The towns with a house in the catchment of @p station, sorted: freight set down there counts for their trucks items. A truck stop has no walk zone, so the catchment decides. */
static const std::vector<TownID> &FreightTowns(StationID station)
{
	AgeStationTownMemos();
	auto [served, added] = _freight_towns.try_emplace(station);
	std::vector<TownID> &towns = served->second;
	if (!added) return towns;
	const Station *st = Station::GetIfValid(station);
	if (st == nullptr) return towns;
	BitmapTileIterator it(st->catchment_tiles);
	for (TileIndex tile = it; tile != INVALID_TILE; tile = ++it) {
		if (IsTileType(tile, TileType::House)) towns.push_back(GetTownIndex(tile));
	}
	std::ranges::sort(towns);
	const auto repeated = std::ranges::unique(towns);
	towns.erase(repeated.begin(), repeated.end());
	return towns;
}

void OnPeepCouncilFreight(StationID station, CompanyID company, CargoType cargo, uint amount)
{
	if (amount == 0 || (_peep_world.councils.held_kinds & CouncilKindBit(CouncilKind::Trucks)) == 0) return;
	if (IsCargoInClass(cargo, CargoClass::Passengers) || IsCargoInClass(cargo, CargoClass::Mail)) return;
	for (TownID town : FreightTowns(station)) {
		if (!CouncilTownHolds(town, CouncilKind::Trucks)) continue;
		uint32_t &units = _peep_world.councils.freight[{town, company}];
		units = ClampTo<uint32_t>(static_cast<uint64_t>(units) + amount);
	}
}

/** Whether @p v is a truck the old centre rule counts: a road vehicle, not a bus or tram, with freight aboard. */
static bool IsCouncilTruck(const RoadVehicle *v)
{
	if (RoadTypeIsTram(v->roadtype) || v->IsBus()) return false;
	for (const Vehicle *part = v; part != nullptr; part = part->Next()) {
		if (part->cargo.StoredCount() == 0) continue;
		if (!IsCargoInClass(part->cargo_type, CargoClass::Passengers) && !IsCargoInClass(part->cargo_type, CargoClass::Mail)) return true;
	}
	return false;
}

/** Adds 1 to @p count, saturating. */
static void CountOne(uint32_t &count)
{
	count = ClampTo<uint32_t>(static_cast<uint64_t>(count) + 1);
}

/** Notes @p v in @p town's old centre today, in a town that counts bus days. Its bus day counts at the next peep midnight, diesel or clean as the bus is when first seen. */
static void SeeBus(const RoadVehicle *v, TownID town)
{
	if (!CountsBusDays(Town::Get(town))) return;
	const bool clean = RoadTypeIsTram(v->roadtype) || IsPeepBatteryVehicle(v);
	_peep_world.councils.buses_seen.emplace(std::pair{town, v->index}, clean);
}

void ClosePeepCouncilDay()
{
	PeepCouncils &councils = _peep_world.councils;
	/* A town's bus days count only here, beside its closed day, so a review weighs whole days against whole days. */
	for (const Town *t : Town::Iterate()) {
		if (!CountsBusDays(t)) continue;
		uint16_t &closed = councils.centre_days[t->index];
		closed = ClampTo<uint16_t>(closed + 1);
	}
	for (const auto &[seen, clean] : councils.buses_seen) {
		const auto &[town, vehicle] = seen;
		const Town *t = Town::GetIfValid(town);
		const RoadVehicle *v = RoadVehicle::GetIfValid(vehicle);
		if (t == nullptr || !CountsBusDays(t) || v == nullptr || !Company::IsValidID(v->owner)) continue;
		CouncilBusDays &days = councils.bus_days[{town, v->owner}];
		CountOne(clean ? days.clean : days.diesel);
	}
	councils.buses_seen.clear();
}

void OnPeepCouncilRoadEntered(const RoadVehicle *v, TileIndex from, TileIndex tile)
{
	if (!InOldCentre(tile) || !Company::IsValidID(v->owner)) return;
	/* Any old centre tile sees a bus, so one leaving a depot inside or still inside at midnight counts its day. */
	if (v->IsBus()) {
		if (v->IsCompanyVan()) return;
		const TownZone *zone = OldCentreOn(tile);
		if (zone != nullptr) SeeBus(v, zone->town);
		return;
	}
	if (InOldCentre(from) || !IsCouncilTruck(v)) return;
	const TownZone *zone = OldCentreOn(tile);
	if (zone != nullptr) CountOne(_peep_world.councils.trucks[{zone->town, v->owner}]);
}

/** Takes @p vehicle's pairs out of today's seen buses and returns their towns, each with whether the bus ran clean. */
static std::vector<std::pair<TownID, bool>> TakeSeenBus(VehicleID vehicle)
{
	auto &seen = _peep_world.councils.buses_seen;
	std::vector<std::pair<TownID, bool>> towns;
	for (auto it = seen.begin(); it != seen.end();) {
		if (it->first.second != vehicle) {
			++it;
			continue;
		}
		towns.emplace_back(it->first.first, it->second);
		it = seen.erase(it);
	}
	return towns;
}

/** Drops a deleted bus from today's seen buses, so a new bus that reuses its index counts its own day. */
void ForgetCouncilBus(VehicleID vehicle)
{
	TakeSeenBus(vehicle);
}

/** Moves today's seen buses from a bus to its autoreplacement, so the swap counts no second day and a diesel bus replaced by a battery one still counts its diesel day. */
void MoveCouncilBus(VehicleID from, VehicleID to)
{
	for (const auto &[town, clean] : TakeSeenBus(from)) _peep_world.councils.buses_seen.emplace(std::pair{town, to}, clean);
}

/** Whether @p train carries passengers: a part with room for a passenger cargo. */
static bool IsPassengerTrain(const Vehicle *train)
{
	for (const Vehicle *part = train; part != nullptr; part = part->Next()) {
		if (part->cargo_cap > 0 && IsCargoInClass(part->cargo_type, CargoClass::Passengers)) return true;
	}
	return false;
}

/** Counts a noise event of @p company in @p town: a landing or a train other than a passenger one, at night or by day by the peep clock. */
static void CountNoiseEvent(TownID town, CompanyID company)
{
	const uint minute = PeepClockMinute();
	CouncilEvents &events = _peep_world.councils.events[{town, company}];
	CountOne(minute >= NIGHT_FROM_MINUTE || minute < NIGHT_TO_MINUTE ? events.night : events.day);
}

void OnPeepCouncilTrainEntered(const Vehicle *train, TileIndex from, TileIndex tile)
{
	/* Runs on every tile a train enters, so the bit test rejects almost every call first. */
	if (!CouncilNearHomes(tile) || CouncilNearHomes(from)) return;
	if (!Company::IsValidID(train->owner)) return;
	const TownID town = NearHomesTown(tile);
	if (town == TownID::Invalid()) return;
	if (IsPassengerTrain(train)) {
		CountOne(_peep_world.councils.passes[{town, train->owner}]);
		return;
	}
	CountNoiseEvent(town, train->owner);
}

void OnPeepCouncilTrainStop(const Vehicle *train)
{
	if (!Company::IsValidID(train->owner) || !IsPassengerTrain(train)) return;
	const Station *st = Station::GetIfValid(train->last_station_visited);
	if (st == nullptr) return;
	std::vector<TownID> towns = ServedTowns(st->index);
	const WalkZone *zone = GetWalkZone(st->index);
	if (zone != nullptr && zone->Contains(st->town->xy) && !Serves(towns, st->town->index)) towns.push_back(st->town->index);
	for (const TownID town : towns) CountOne(_peep_world.councils.stops[{town, train->owner}]);
}

void OnPeepCouncilLanding(const Vehicle *aircraft, const Station *st)
{
	if (!Company::IsValidID(aircraft->owner)) return;
	const Town *t = AirportHeardBy(st);
	if (t != nullptr) CountNoiseEvent(t->index, aircraft->owner);
}

void OnPeepCouncilCrossingBarred(TileIndex tile, bool barred)
{
	auto &crossings = _peep_world.councils.crossings;
	const auto it = crossings.find(tile);
	if (!barred) {
		if (it != crossings.end()) CarryBar(it->second, true);
		return;
	}
	const TownID town = GetTownIndex(tile);
	const Owner owner = GetTileOwner(tile);
	if (!CouncilNearHomes(tile) || !Town::IsValidID(town) || !Company::IsValidID(owner)) {
		if (it != crossings.end()) crossings.erase(it);
		return;
	}
	CouncilCrossing &crossing = it != crossings.end() ? it->second : crossings[tile];
	crossing.town = town;
	crossing.owner = owner;
	if (crossing.barred_from == COUNCIL_NOT_BARRED) crossing.barred_from = _scaled_tick_counter;
}

void OnPeepCouncilCrossingChanged(TileIndex tile)
{
	if (!IsLevelCrossingTile(tile)) _peep_world.councils.crossings.erase(tile);
}

void ForgetCouncilTown(TownID town)
{
	PeepCouncils &councils = _peep_world.councils;
	std::erase_if(councils.items, [town](const CouncilItem &item) { return item.town == town || item.named == town; });
	ClearTownCounters(town);
	EraseTown(councils.earned, town);
	councils.lobby_rests.erase(town);
	councils.industry_rests.erase(town);
	/* A gone town has no review left, so its running district pays back now. A deleted town has already left the pool here, so only the console's forget can still post the news. */
	CouncilSponsorship *district = RunningDistrict(town);
	const Town *t = Town::GetIfValid(town);
	if (district != nullptr && t != nullptr) StopReviewedDistrict(t, *district, district->homes);
	if (district != nullptr && t == nullptr) StopDistrict(*district, district->homes);
	std::erase_if(councils.sponsors, [town](const CouncilSponsorship &sponsorship) { return sponsorship.town == town; });
	for (auto it = councils.crossings.begin(); it != councils.crossings.end();) {
		it = it->second.town == town ? councils.crossings.erase(it) : std::next(it);
	}
	DropRests([town](const CouncilWant &want) {
		return std::get<0>(want) == town || (std::get<1>(want) == CouncilKind::Train && std::get<2>(want) == town.base());
	});
	auto seen = councils.buses_seen.lower_bound({town, VehicleID::Begin()});
	while (seen != councils.buses_seen.end() && seen->first.first == town) seen = councils.buses_seen.erase(seen);
	RebuildCouncilTownKinds();
}

void ForgetCouncilIndustry(IndustryID industry, bool closed_by_game)
{
	PeepCouncils &councils = _peep_world.councils;
	for (CouncilSponsorship &sponsorship : councils.sponsors) {
		if (sponsorship.site != CouncilSite::Industry || sponsorship.industry != industry) continue;
		if (closed_by_game) {
			const int64_t refund = PayIndustryCloseShare(sponsorship, sponsorship.company);
			const Industry *ind = Industry::GetIfValid(industry);
			if (refund > 0 && ind != nullptr) {
				/* The name is spelled out now, since the industry is gone before the news is read. */
				EncodedString headline = GetEncodedString(STR_NEWS_COUNCIL_INDUSTRY_REFUND, GetString(STR_INDUSTRY_NAME, industry), Money(refund), NewsCompanyName(sponsorship.company));
				AddTileNewsItem(std::move(headline), NewsType::Councils, ind->location.GetCenterTile());
			}
		}
		sponsorship.industry = IndustryID::Invalid();
		CouncilItemsChanged(sponsorship.town);
	}
	DropRests([industry](const CouncilWant &want) { return std::get<1>(want) == CouncilKind::Workers && std::get<2>(want) == industry.base(); });
	const size_t erased = std::erase_if(councils.items, [industry](const CouncilItem &item) { return item.kind == CouncilKind::Workers && item.industry == industry; });
	if (erased > 0) RebuildCouncilTownKinds();
}

/** Hands @p company's counts in @p map to @p successor, or drops them when it has none. */
template <typename Tmap, typename Tmerge>
static void HandOverCounts(Tmap &map, CompanyID company, CompanyID successor, Tmerge merge)
{
	using Entry = std::pair<typename Tmap::key_type, typename Tmap::mapped_type>;
	std::vector<Entry> moved;
	for (auto it = map.begin(); it != map.end();) {
		if (std::get<std::tuple_size_v<typename Tmap::key_type> - 1>(it->first) != company) {
			++it;
			continue;
		}
		moved.emplace_back(it->first, it->second);
		it = map.erase(it);
	}
	if (successor == INVALID_OWNER) return;
	for (auto &[key, value] : moved) {
		std::get<std::tuple_size_v<typename Tmap::key_type> - 1>(key) = successor;
		merge(map[key], value);
	}
}

void ForgetCouncilCompany(CompanyID company, CompanyID successor)
{
	PeepCouncils &councils = _peep_world.councils;
	const auto add = [](uint32_t &to, uint32_t amount) { to = ClampTo<uint32_t>(static_cast<uint64_t>(to) + amount); };
	HandOverCounts(councils.trucks, company, successor, add);
	HandOverCounts(councils.freight, company, successor, add);
	HandOverCounts(councils.waits, company, successor, [&add](CouncilWait &to, const CouncilWait &from) {
		add(to.boarded, from.boarded);
		add(to.minutes, from.minutes);
	});
	HandOverCounts(councils.boardings, company, successor, add);
	HandOverCounts(councils.events, company, successor, [&add](CouncilEvents &to, const CouncilEvents &from) {
		add(to.night, from.night);
		add(to.day, from.day);
	});
	HandOverCounts(councils.passes, company, successor, add);
	HandOverCounts(councils.stops, company, successor, add);
	HandOverCounts(councils.bus_days, company, successor, [&add](CouncilBusDays &to, const CouncilBusDays &from) {
		add(to.diesel, from.diesel);
		add(to.clean, from.clean);
	});
	for (auto it = councils.crossings.begin(); it != councils.crossings.end();) {
		if (it->second.owner != company) {
			++it;
		} else if (successor == INVALID_OWNER) {
			it = councils.crossings.erase(it);
		} else {
			it->second.owner = successor;
			++it;
		}
	}
	HandOverCounts(councils.earned, company, successor, [](int64_t &to, int64_t from) { to += from; });
	HandOverSponsorships(company, successor);
	for (CouncilItem &item : councils.items) {
		std::erase_if(item.bids, [company](const CouncilBid &bid) { return bid.company == company; });
		if (item.bids.empty()) item.tender_close = {};
		if (item.holder == company) EndHold(item);
		if (item.former == company) item.former = CompanyID::Invalid();
		const auto earned = item.earned.find(company);
		if (earned != item.earned.end()) {
			const int64_t amount = earned->second;
			item.earned.erase(earned);
			if (successor != INVALID_OWNER) item.earned[successor] += amount;
		}
		const auto it = item.riders.find(company);
		if (it == item.riders.end()) continue;
		const uint32_t riders = it->second;
		item.riders.erase(it);
		if (successor != INVALID_OWNER) add(item.riders[successor], riders);
	}
}

std::span<const CouncilItem> PeepCouncilItems()
{
	return _peep_world.councils.items;
}

std::span<const CouncilItem> PeepCouncilItemsOf(TownID town)
{
	const std::vector<CouncilItem> &items = _peep_world.councils.items;
	const auto [first, last] = std::ranges::equal_range(items, town, std::less{}, &CouncilItem::town);
	return {first, last};
}

int64_t CouncilItemWorth(const Town *t, const CouncilItem &item)
{
	return ItemWorth(PeepCouncilBudget(t), item);
}

bool CouncilPaysPerRider(CouncilKind kind)
{
	return kind == CouncilKind::Train || kind == CouncilKind::Workers;
}

int64_t PeepCouncilEarned(TownID town, CompanyID company)
{
	const auto &earned = _peep_world.councils.earned;
	const auto it = earned.find({town, company});
	return it == earned.end() ? 0 : it->second;
}

/** How far the Now of @p item is from met, in thousandths, 0 when met and 1000 when nothing counts toward it. */
uint CouncilItemShortfall(const CouncilItem &item)
{
	if (item.met) return 0;
	switch (item.kind) {
		case CouncilKind::Train: {
			const uint64_t reached = static_cast<uint64_t>(item.figure) * 2 * COUNCIL_ONE / std::max<uint32_t>(item.wanted, 1);
			return COUNCIL_ONE - static_cast<uint>(std::min<uint64_t>(reached, COUNCIL_ONE));
		}
		case CouncilKind::Waits: {
			if (item.figure == 0) return COUNCIL_ONE;
			const uint patience = std::max<uint32_t>(item.figure_of, 1);
			const uint64_t over = item.figure > patience ? static_cast<uint64_t>(item.figure - patience) * COUNCIL_ONE / patience : 0;
			return static_cast<uint>(std::min<uint64_t>(over, COUNCIL_ONE));
		}
		case CouncilKind::Stop:
			return static_cast<StopState>(item.figure) == StopState::NoRiders ? COUNCIL_ONE / 2 : COUNCIL_ONE;
		case CouncilKind::Workers: {
			if (item.figure_of == 0) return COUNCIL_ONE;
			const uint64_t filled = static_cast<uint64_t>(std::min(item.figure, item.figure_of)) * COUNCIL_ONE / item.figure_of;
			return COUNCIL_ONE - static_cast<uint>(filled);
		}
		case CouncilKind::Trucks:
		case CouncilKind::QuietNights:
		case CouncilKind::Barriers:
		case CouncilKind::CleanCentre: {
			const uint32_t limit = std::max<uint32_t>(item.wanted, 1);
			const uint64_t over = item.figure > item.wanted ? static_cast<uint64_t>(item.figure - item.wanted) * COUNCIL_ONE / limit : 0;
			return static_cast<uint>(std::min<uint64_t>(over, COUNCIL_ONE));
		}
		case CouncilKind::StoppingTrains: {
			const uint64_t reached = static_cast<uint64_t>(item.figure) * COUNCIL_ONE / std::max<uint32_t>(item.wanted, 1);
			return COUNCIL_ONE - static_cast<uint>(std::min<uint64_t>(reached, COUNCIL_ONE));
		}
		default:
			return COUNCIL_ONE;
	}
}

/** The areas of the train stations whose walk zone reaches a home of @p t, or its centre for the town's own stations, read from the zones, never the tick's memo, since a window asks. */
static std::vector<TileArea> TrainStationsReaching(const Town *t)
{
	TileArea homes(t->xy, 1, 1);
	for (auto it = _peep_world.town_homes.lower_bound({t->index, TileIndex{0}}); it != _peep_world.town_homes.end() && it->first == t->index; ++it) homes.Add(it->second);
	std::vector<TileArea> rings;
	for (const Station *st : Station::Iterate()) {
		if (!st->facilities.Test(StationFacility::Train)) continue;
		const WalkZone *zone = GetWalkZone(st->index);
		if (zone == nullptr || !zone->area.Intersects(homes)) continue;
		bool reaches = st->town == t && zone->Contains(t->xy);
		for (const TileIndex tile : zone->area) {
			if (reaches) break;
			reaches = IsTileType(tile, TileType::House) && GetTownIndex(tile) == t->index && zone->Contains(tile);
		}
		if (reaches) rings.push_back(st->train_station);
	}
	return rings;
}

/** The map target of @p item. Without @p with_rings a rule's rings are skipped, since finding them walks every station or crossing. */
CouncilTarget CouncilItemTarget(const CouncilItem &item, bool with_rings)
{
	const Town *t = Town::GetIfValid(item.town);
	if (t == nullptr) return {};
	CouncilTarget target{};
	target.anchor = t->xy;
	switch (item.kind) {
		case CouncilKind::Train: {
			const Town *named = Town::GetIfValid(item.named);
			if (named == nullptr) break;
			target.line_from = t->xy;
			target.line_to = named->xy;
			target.anchor = TileXY((TileX(t->xy) + TileX(named->xy)) / 2, (TileY(t->xy) + TileY(named->xy)) / 2);
			break;
		}
		case CouncilKind::Stop: {
			const int left = static_cast<int>(TileX(t->xy)) + item.cell_x * STOP_CELL_TILES - STOP_CELL_TILES / 2;
			const int top = static_cast<int>(TileY(t->xy)) + item.cell_y * STOP_CELL_TILES - STOP_CELL_TILES / 2;
			const int x0 = std::clamp<int>(left, 0, Map::MaxX());
			const int y0 = std::clamp<int>(top, 0, Map::MaxY());
			const int x1 = std::clamp<int>(left + STOP_CELL_TILES - 1, 0, Map::MaxX());
			const int y1 = std::clamp<int>(top + STOP_CELL_TILES - 1, 0, Map::MaxY());
			target.area = TileArea(TileXY(x0, y0), TileXY(x1, y1));
			target.anchor = TileXY((x0 + x1) / 2, (y0 + y1) / 2);
			break;
		}
		case CouncilKind::Workers: {
			const Industry *i = Industry::GetIfValid(item.industry);
			if (i == nullptr) break;
			target.area = i->location;
			target.industry = i->index;
			target.anchor = i->location.GetCenterTile();
			break;
		}
		case CouncilKind::Trucks:
		case CouncilKind::CleanCentre: {
			const TownZone *centre = TownOldCentre(t->index);
			if (centre == nullptr) break;
			target.area = centre->area;
			target.anchor = centre->area.GetCenterTile();
			break;
		}
		case CouncilKind::QuietNights:
			if (!with_rings) break;
			for (const Station *st : Station::Iterate()) {
				if (AirportHeardBy(st) == t) target.rings.push_back(st->airport);
			}
			break;
		case CouncilKind::Barriers:
			if (!with_rings) break;
			for (const auto &[tile, crossing] : _peep_world.councils.crossings) {
				if (crossing.town == t->index) target.rings.emplace_back(tile, 1, 1);
			}
			break;
		case CouncilKind::StoppingTrains:
			if (with_rings) target.rings = TrainStationsReaching(t);
			break;
		default:
			break;
	}
	return target;
}

bool IsCouncilRule(CouncilKind kind)
{
	return kind == CouncilKind::Trucks || kind == CouncilKind::QuietNights || kind == CouncilKind::Barriers || kind == CouncilKind::StoppingTrains || kind == CouncilKind::CleanCentre;
}

CouncilTenderState CouncilItemTenderState(const Town *t, const CouncilItem &item)
{
	if (IsHeld(item)) return CouncilTenderState::Held;
	if (!item.bids.empty()) return CouncilTenderState::InTender;
	if (item.bonus_months > 0) return CouncilTenderState::Bonus;
	if (IsCouncilRule(item.kind) || item.cofunded || t->cache.population < COUNCIL_TENDER_RESIDENTS) return CouncilTenderState::Closed;
	return CouncilTenderState::Open;
}

/** What the council pays for @p item now, in a bid's unit: its worth a month, or that worth over the wanted riders in hundredths. */
int64_t CouncilPaysNow(const Town *t, const CouncilItem &item)
{
	const int64_t worth = CouncilItemWorth(t, item);
	if (!CouncilPaysPerRider(item.kind)) return worth;
	return worth * 100 / std::max<uint32_t>(item.wanted, 1);
}

CouncilBidRange CouncilMayBid(const Town *t, const CouncilItem &item, CompanyID company)
{
	if (IsCouncilRule(item.kind)) return {{STR_ERROR_COUNCIL_RULE_NO_TENDER, std::nullopt}};
	/* A bid names its item by kind, which finds the town's ordinary workers item. */
	if (item.cofunded) return {{STR_ERROR_COUNCIL_COFUNDED_NO_TENDER, std::nullopt}};
	if (IsHeld(item)) return {{STR_ERROR_COUNCIL_TENDER_HELD, item.holder.base()}};
	if (item.bonus_months > 0) return {{STR_ERROR_COUNCIL_TENDER_TAKEN_BACK, item.bonus_months}};
	if (item.bids.empty() && t->cache.population < COUNCIL_TENDER_RESIDENTS) return {{STR_ERROR_COUNCIL_TENDER_SMALL_TOWN, COUNCIL_TENDER_RESIDENTS}};
	if (!item.bids.empty() && item.bids.back().company == company) return {{STR_ERROR_COUNCIL_BID_LOWEST, std::nullopt}};
	const int64_t pays = CouncilPaysNow(t, item);
	if (pays <= 0) return {{STR_ERROR_COUNCIL_PAYS_NOTHING, std::nullopt}};
	const int64_t least = CeilDivT<int64_t>(pays, 10);
	const int64_t most = item.bids.empty() ? pays : item.bids.back().sum * 95 / 100;
	if (least > most) return {{STR_ERROR_COUNCIL_BID_NO_ROOM, std::nullopt}};
	return {{}, least, most};
}

/** What lobbying @p t for the rule @p kind costs: #COUNCIL_LOBBY_PRICE_MONTHS of its allotment at this month's budget. */
static int64_t LobbyPrice(const Town *t, CouncilKind kind)
{
	return Allotment(PeepCouncilBudget(t), kind) * COUNCIL_LOBBY_PRICE_MONTHS;
}

/** Why @p t cannot be lobbied for the rule @p kind now, else no text. */
static CouncilRefusal LobbyRefusal(const Town *t, CouncilKind kind)
{
	if (!IsCouncilRule(kind)) return {STR_ERROR_COUNCIL_LOBBY_NOT_RULE, std::nullopt};
	if (COUNCIL_WEIGHTS[to_underlying(t->character)][to_underlying(kind)] == COUNCIL_NEVER) return {STR_ERROR_COUNCIL_LOBBY_CHARACTER, std::nullopt};
	if (!RuleFitsResidents(kind, t->cache.population)) {
		if (kind == CouncilKind::StoppingTrains && t->cache.population >= STOPPING_MOST_RESIDENTS) return {STR_ERROR_COUNCIL_LOBBY_BIG_TOWN, STOPPING_MOST_RESIDENTS};
		return {STR_ERROR_COUNCIL_LOBBY_SMALL_TOWN, RuleLeastResidents(kind)};
	}
	/* One rule past the town's count at a time, so its rules never pay out more than its budget. A co-funded workers item sits past the count by its own rule. */
	const std::span<const CouncilItem> items = PeepCouncilItemsOf(t->index);
	const uint held = static_cast<uint>(std::ranges::count(items, false, &CouncilItem::cofunded));
	if (held > PeepCouncilCap(t)) return {STR_ERROR_COUNCIL_LOBBY_PAST_COUNT, std::nullopt};
	/* The rest blocks every rule in the town, so it reads before the one rule held. */
	const uint8_t rest = CouncilLobbyRest(t->index);
	if (rest > 0) return {STR_ERROR_COUNCIL_LOBBY_RECENT, rest};
	if (FindItem(t->index, kind) != nullptr) return {STR_ERROR_COUNCIL_LOBBY_HELD, std::nullopt};
	if (kind == CouncilKind::CleanCentre && !BatteryBusOnSale()) return {STR_ERROR_COUNCIL_LOBBY_NO_BATTERY_BUS, std::nullopt};
	return {};
}

std::vector<CouncilLobbyOption> CouncilLobbyOptions(const Town *t)
{
	std::vector<CouncilLobbyOption> options;
	for (CouncilKind kind = CouncilKind::Train; kind != CouncilKind::End; kind = static_cast<CouncilKind>(to_underlying(kind) + 1)) {
		if (!IsCouncilRule(kind)) continue;
		options.push_back({kind, LobbyPrice(t, kind), LobbyRefusal(t, kind)});
	}
	return options;
}

uint8_t CouncilLobbyRest(TownID town)
{
	const auto &rests = _peep_world.councils.lobby_rests;
	const auto it = rests.find(town);
	return it == rests.end() ? 0 : it->second;
}

/** The command's failure for @p refusal, with its figure or company when it names one. */
static CommandCost RefusalCost(const CouncilRefusal &refusal)
{
	if (refusal.param.has_value()) return CommandCostWithParam(refusal.text, *refusal.param);
	return CommandCost(refusal.text);
}

/**
 * Bid in the tender of a council item, opening the tender with the first bid (DESIGN.md Council rivalry, Tender).
 * @param flags type of operation
 * @param town the town whose council holds the item
 * @param kind the item's kind, one item of each kind a town
 * @param sum the bid, base money a month for waits and a stop, hundredths of base money a rider for a train and workers
 * @return the cost of this operation or an error
 */
CommandCost CmdCouncilBid(DoCommandFlags flags, TownID town, CouncilKind kind, int64_t sum)
{
	if (!Company::IsValidID(_current_company) || !Town::IsValidID(town) || kind >= CouncilKind::End) return CMD_ERROR;
	CouncilItem *item = FindItem(town, kind);
	if (item == nullptr) return CommandCost(STR_ERROR_COUNCIL_NO_ITEM);
	const Town *t = Town::Get(town);
	const CouncilBidRange range = CouncilMayBid(t, *item, _current_company);
	if (range.refusal.text != INVALID_STRING_ID) return RefusalCost(range.refusal);
	if (sum > range.most) return CommandCost(item->bids.empty() ? STR_ERROR_COUNCIL_BID_ABOVE_PAY : STR_ERROR_COUNCIL_BID_ABOVE_LOWEST);
	if (sum < range.least) return CommandCost(STR_ERROR_COUNCIL_BID_UNDER_TENTH);
	if (!flags.Test(DoCommandFlag::Execute)) return CommandCost();

	const EconTime::Date today = EconTime::CurDate();
	const bool opens = item->bids.empty();
	item->bids.push_back({_current_company, sum, today});
	if (opens) {
		item->tender_close = today + COUNCIL_TENDER_DAYS;
		TenderNews(t, *item, GetEncodedString(STR_NEWS_COUNCIL_TENDER_OPENED, NewsCompanyName(_current_company), town, CouncilItemTitle(*item)));
	}
	CouncilItemsChanged(town);
	return CommandCost();
}

/**
 * Pay a council to raise a rule now, beyond its usual count (DESIGN.md Council rivalry, Lobby).
 * @param flags type of operation
 * @param town the town to lobby
 * @param kind the rule
 * @return the price or an error
 */
CommandCost CmdCouncilLobby(DoCommandFlags flags, TownID town, CouncilKind kind)
{
	if (!Company::IsValidID(_current_company) || !Town::IsValidID(town) || kind >= CouncilKind::End) return CMD_ERROR;
	Town *t = Town::Get(town);
	const CouncilRefusal refusal = LobbyRefusal(t, kind);
	if (refusal.text != INVALID_STRING_ID) return RefusalCost(refusal);
	const CommandCost price(ExpensesType::CouncilPayments, LobbyPrice(t, kind));
	if (!flags.Test(DoCommandFlag::Execute)) return price;

	/* The refusal checked the size, so a lobbied rule is raised however low its score. */
	const std::optional<CouncilCandidate> candidate = RuleCandidate(t, kind, true);
	if (!candidate.has_value()) return CMD_ERROR;
	CouncilCandidate raised = *candidate;
	raised.kind = kind;
	AddItem(t, raised);
	_peep_world.councils.lobby_rests[town] = COUNCIL_LOBBY_MONTHS;
	CouncilItemsChanged(town);
	return price;
}

/** The price of @p site in base money, euros at rate 1, before inflation. */
static constexpr std::array<int64_t, to_underlying(CouncilSite::End)> COUNCIL_SITE_PRICES = {40000, 15000, 80000, 0};

/** The zone a town lays for @p site. */
static TownZoneKind SiteZone(CouncilSite site)
{
	switch (site) {
		case CouncilSite::SportsField: return TownZoneKind::Pitch;
		case CouncilSite::Allotments: return TownZoneKind::Allotment;
		case CouncilSite::District:
		case CouncilSite::Industry:
		case CouncilSite::End: break;
	}
	NOT_REACHED();
}

/** What paying for @p site costs now, with inflation. */
static int64_t SponsorPrice(CouncilSite site)
{
	return InflatedPrice(COUNCIL_SITE_PRICES[to_underlying(site)]);
}

/** The sponsorship of @p town by @p company whose lift still runs, else nullptr. */
static const CouncilSponsorship *RunningSponsorship(TownID town, CompanyID company)
{
	for (const CouncilSponsorship &sponsorship : _peep_world.councils.sponsors) {
		if (sponsorship.town == town && sponsorship.company == company && sponsorship.months > 0) return &sponsorship;
	}
	return nullptr;
}

/** Why @p company cannot pay @p t for a site now, before the room for it is looked for, else no text. */
static CouncilRefusal SponsorRefusal(const Town *t, CompanyID company)
{
	if (t->cache.population < COUNCIL_RESIDENTS) return {STR_ERROR_COUNCIL_SPONSOR_SMALL_TOWN, COUNCIL_RESIDENTS};
	const CouncilSponsorship *running = RunningSponsorship(t->index, company);
	if (running != nullptr) return {STR_ERROR_COUNCIL_SPONSOR_RUNNING, running->months};
	return {};
}

std::string_view CouncilSiteName(CouncilSite site)
{
	switch (site) {
		case CouncilSite::SportsField: return "field";
		case CouncilSite::Allotments: return "allotments";
		case CouncilSite::District: return "district";
		case CouncilSite::Industry: return "industry";
		case CouncilSite::End: break;
	}
	NOT_REACHED();
}

/** The text a site goes by in a sentence. */
StringID CouncilSiteString(CouncilSite site)
{
	switch (site) {
		case CouncilSite::SportsField: return STR_COUNCIL_SITE_SPORTS_FIELD;
		case CouncilSite::Allotments: return STR_COUNCIL_SITE_ALLOTMENTS;
		case CouncilSite::District: return STR_COUNCIL_SITE_DISTRICT;
		case CouncilSite::Industry: return STR_COUNCIL_SITE_INDUSTRY;
		case CouncilSite::End: break;
	}
	NOT_REACHED();
}

/** The site @p sponsorship paid for, in a sentence: a co-funded industry by its type while it stands. */
std::string CouncilSponsorSiteText(const CouncilSponsorship &sponsorship)
{
	/* No town or station name, which would widen the council window: a town runs one district at a time and its industry stands by it. */
	const Industry *industry = sponsorship.site == CouncilSite::Industry ? Industry::GetIfValid(sponsorship.industry) : nullptr;
	if (industry != nullptr) return GetString(STR_COUNCIL_SITE_INDUSTRY_TYPE, GetIndustrySpec(industry->type)->name);
	return GetString(CouncilSiteString(sponsorship.site));
}

std::vector<CouncilSponsorOption> CouncilSponsorOptions(const Town *t, CompanyID company)
{
	const CouncilRefusal refusal = SponsorRefusal(t, company);
	std::vector<CouncilSponsorOption> options;
	for (const CouncilSite site : {CouncilSite::SportsField, CouncilSite::Allotments}) {
		CouncilSponsorOption &option = options.emplace_back();
		option.site = site;
		option.price = SponsorPrice(site);
		option.refusal = refusal;
		if (refusal.text != INVALID_STRING_ID) continue;
		const std::optional<TileArea> area = FindSponsoredZone(t, SiteZone(site));
		if (!area.has_value()) {
			option.refusal = {STR_ERROR_COUNCIL_SPONSOR_NO_ROOM, std::nullopt};
			continue;
		}
		option.area = *area;
	}
	return options;
}

std::vector<CouncilSponsorship> CouncilSponsorshipsOf(TownID town)
{
	std::vector<CouncilSponsorship> found;
	for (const CouncilSponsorship &sponsorship : _peep_world.councils.sponsors) {
		if (sponsorship.town == town) found.push_back(sponsorship);
	}
	return found;
}

int CouncilSponsorLift(TownID town, CompanyID company)
{
	return RunningSponsorship(town, company) != nullptr ? COUNCIL_SPONSOR_LIFT : 0;
}

static CompanyID CouncilSponsorOn(TileIndex tile);

std::string CouncilSponsorNote(TileIndex tile)
{
	if (IsTileType(tile, TileType::Industry)) {
		const IndustryID industry = GetIndustryIndex(tile);
		for (const CouncilSponsorship &sponsorship : _peep_world.councils.sponsors) {
			if (sponsorship.site == CouncilSite::Industry && sponsorship.industry == industry) return GetString(STR_LAI_COUNCIL_COFUNDED, sponsorship.company, sponsorship.town);
		}
		return {};
	}
	const CompanyID sponsor = CouncilSponsorOn(tile);
	return sponsor == CompanyID::Invalid() ? std::string{} : GetString(STR_LAI_COUNCIL_SPONSORED, sponsor);
}

/** The company that paid for the site @p tile stands on, a field, allotments or a district's homes, else none. */
static CompanyID CouncilSponsorOn(TileIndex tile)
{
	/* Only while the tile is still the site: a later zone or a company's build on it reads as its own. */
	if (!IsTileType(tile, TileType::House) && !IsTileType(tile, TileType::Clear)) return CompanyID::Invalid();
	for (const CouncilSponsorship &sponsorship : _peep_world.councils.sponsors) {
		if (sponsorship.site == CouncilSite::Industry) continue;
		if (!sponsorship.area.Contains(tile)) continue;
		/* A district's area is its fixed block round its centre, so its plaque reads on homes of its town only. */
		if (sponsorship.site == CouncilSite::District) {
			if (IsTileType(tile, TileType::House) && GetTownIndex(tile) == sponsorship.town) return sponsorship.company;
			continue;
		}
		if (TownZoneAt(tile) == SiteZone(sponsorship.site)) return sponsorship.company;
	}
	return CompanyID::Invalid();
}

/** The district of @p town whose clock runs, else nullptr. A town grows one district at a time. */
static CouncilSponsorship *RunningDistrict(TownID town)
{
	for (CouncilSponsorship &sponsorship : _peep_world.councils.sponsors) {
		if (sponsorship.town == town && sponsorship.site == CouncilSite::District && sponsorship.reviews > 0) return &sponsorship;
	}
	return nullptr;
}

/** The refusal a district gets in @p t while the peeps hold it from starting homes, else no text. */
static StringID DistrictGrowthHold(const Town *t)
{
	switch (PeepTownGrowthHold(t)) {
		case PeepGrowthHold::None: return INVALID_STRING_ID;
		case PeepGrowthHold::EmptyHomes: return STR_ERROR_COUNCIL_DISTRICT_EMPTY_HOMES;
		case PeepGrowthHold::Needs: return STR_ERROR_COUNCIL_DISTRICT_NEEDS;
		case PeepGrowthHold::Food: return STR_ERROR_COUNCIL_DISTRICT_FOOD;
		case PeepGrowthHold::Power: return STR_ERROR_COUNCIL_DISTRICT_POWER;
		case PeepGrowthHold::Sites: return STR_ERROR_COUNCIL_DISTRICT_SITES;
	}
	NOT_REACHED();
}

/** Why @p company cannot pay @p t for a district by any station now, before a station is looked at, else no text. */
static CouncilRefusal DistrictTownRefusal(const Town *t, CompanyID company)
{
	if (t->cache.population < COUNCIL_DISTRICT_RESIDENTS) return {STR_ERROR_COUNCIL_DISTRICT_SMALL_TOWN, COUNCIL_DISTRICT_RESIDENTS};
	const CouncilSponsorship *running = RunningSponsorship(t->index, company);
	if (running != nullptr) return {STR_ERROR_COUNCIL_SPONSOR_RUNNING, running->months};
	if (RunningDistrict(t->index) != nullptr) return {STR_ERROR_COUNCIL_DISTRICT_TAKEN, std::nullopt};
	if (!t->flags.Test(TownFlag::IsGrowing)) return {STR_ERROR_COUNCIL_DISTRICT_NOT_GROWING, std::nullopt};
	const StringID hold = DistrictGrowthHold(t);
	if (hold != INVALID_STRING_ID) return {hold, std::nullopt};
	return {};
}

/** Whether @p st has a stop people board at: a bus stop, a train station, an airport or a dock. A station whose stops were all removed has none. */
static bool HasPassengerStop(const Station *st)
{
	return st->facilities.Any({StationFacility::Train, StationFacility::BusStop, StationFacility::Airport, StationFacility::Dock});
}

/**
 * Why @p company cannot pay @p t for a district by @p st now, else no text with the district's centre in @p centre (DESIGN.md Council sponsor sites).
 * The command and the console read this, so each refuses alike.
 */
CouncilRefusal CouncilDistrictRefusal(const Town *t, CompanyID company, const Station *st, TileIndex &centre)
{
	centre = INVALID_TILE;
	if (st == nullptr || st->owner != company) return {STR_ERROR_COUNCIL_DISTRICT_NOT_YOURS, std::nullopt};
	if (!HasPassengerStop(st)) return {STR_ERROR_COUNCIL_DISTRICT_NO_STOP, std::nullopt};
	const CouncilRefusal town_refusal = DistrictTownRefusal(t, company);
	if (town_refusal.text != INVALID_STRING_ID) return town_refusal;
	centre = TownDistrictCentre(t, st);
	if (centre == INVALID_TILE) return {STR_ERROR_COUNCIL_DISTRICT_NO_SITE, std::nullopt};
	return {};
}

/**
 * The districts @p company can pay @p t for now, one for each of its stations whose centre passes #CouncilDistrictRefusal, nearest the town's centre
 * first. When none can, one refused option says why.
 */
std::vector<CouncilSponsorOption> CouncilDistrictOptions(const Town *t, CompanyID company)
{
	const int64_t price = SponsorPrice(CouncilSite::District);
	const CouncilRefusal town_refusal = DistrictTownRefusal(t, company);
	if (town_refusal.text != INVALID_STRING_ID) return {{.site = CouncilSite::District, .price = price, .refusal = town_refusal}};
	std::vector<CouncilSponsorOption> options;
	/* A stop with no site to give says more than a station with no stop. */
	CouncilRefusal refused{STR_ERROR_COUNCIL_DISTRICT_NO_STOP, std::nullopt};
	for (const Station *st : Station::Iterate()) {
		if (st->owner != company) continue;
		TileIndex centre;
		const CouncilRefusal refusal = CouncilDistrictRefusal(t, company, st, centre);
		if (refusal.text != INVALID_STRING_ID) {
			if (refusal.text != STR_ERROR_COUNCIL_DISTRICT_NO_STOP) refused = refusal;
			continue;
		}
		TileArea block(centre, 1, 1);
		block.Expand(COUNCIL_DISTRICT_BLOCK_RADIUS);
		options.push_back({.site = CouncilSite::District, .target = st->index.base(), .price = price, .refusal = {}, .area = block, .distance = DistanceManhattan(centre, t->xy)});
	}
	if (options.empty()) return {{.site = CouncilSite::District, .price = price, .refusal = refused}};
	std::ranges::sort(options, {}, [](const CouncilSponsorOption &option) { return std::pair{option.distance, option.target}; });
	return options;
}

TileIndex CouncilPushedDistrict(TownID town)
{
	const CouncilSponsorship *district = RunningDistrict(town);
	return district != nullptr ? district->centre : INVALID_TILE;
}

/** The town dropped the satellite of its running district, merged into the town with @p homes the full count, or given up idle with the homes it built. The next review stops the district on that count. */
void NoteDistrictSatelliteGone(TownID town, uint homes)
{
	CouncilSponsorship *district = RunningDistrict(town);
	if (district == nullptr) return;
	district->homes = ClampTo<uint8_t>(std::min<uint>(homes, COUNCIL_DISTRICT_HOMES));
}

/** Pays @p district's company back a twelfth of its homes money for each home short, through Council payments, and stops its clock. Returns what it paid. */
static int64_t StopDistrict(CouncilSponsorship &district, uint homes)
{
	district.reviews = 0;
	district.homes = ClampTo<uint8_t>(std::min<uint>(homes, COUNCIL_DISTRICT_HOMES));
	const uint short_homes = COUNCIL_DISTRICT_HOMES - district.homes;
	const int64_t refund = district.refund_base * short_homes / COUNCIL_DISTRICT_HOMES;
	if (refund <= 0 || !Company::IsValidID(district.company)) return 0;
	SubtractMoneyFromCompany(district.company, CommandCost(ExpensesType::CouncilPayments, -Money(refund)));
	return refund;
}

/** Stops @p t's @p district at its review with @p homes built, and puts out the news of what it paid back. */
static void StopReviewedDistrict(const Town *t, CouncilSponsorship &district, uint homes)
{
	const int64_t refund = StopDistrict(district, homes);
	if (refund == 0) return;
	const uint short_homes = COUNCIL_DISTRICT_HOMES - district.homes;
	EncodedString headline = GetEncodedString(STR_NEWS_COUNCIL_DISTRICT_REFUND, t->index, Money(refund), NewsCompanyName(district.company), short_homes);
	AddTileNewsItem(std::move(headline), NewsType::Councils, district.centre);
}

/**
 * Runs the clock of @p t's district at its review: delivered at #COUNCIL_DISTRICT_HOMES homes or once its satellite merged into the town, else
 * stopped with a refund when its station went or changed owner, its satellite gave up idle, or its 12th review came.
 */
static void ReviewDistrict(const Town *t)
{
	CouncilSponsorship *district = RunningDistrict(t->index);
	if (district == nullptr) return;
	const auto satellite = std::ranges::find(t->satellites, district->centre, &TownSatellite::xy);
	if (satellite == t->satellites.end()) {
		StopReviewedDistrict(t, *district, district->homes);
		return;
	}
	district->homes = ClampTo<uint8_t>(std::min<uint>(satellite->houses, COUNCIL_DISTRICT_HOMES));
	const Station *st = Station::GetIfValid(district->station);
	/* A removed stop leaves its station a while before it is deleted, which counts as gone. */
	const bool station_kept = st != nullptr && st->owner == district->company && HasPassengerStop(st);
	if (district->homes >= COUNCIL_DISTRICT_HOMES || !station_kept || --district->reviews == 0) StopReviewedDistrict(t, *district, district->homes);
}

bool AgePeepCouncilSponsorship(TownID town, CompanyID company, uint reviews)
{
	for (CouncilSponsorship &sponsorship : _peep_world.councils.sponsors) {
		if (sponsorship.town != town || sponsorship.company != company || sponsorship.months == 0) continue;
		sponsorship.months = static_cast<uint8_t>(sponsorship.months - std::min<uint>(reviews, sponsorship.months));
		CouncilItemsChanged(town);
		return true;
	}
	return false;
}

/** Pays @p t to grow a district by station @p station of the current company: the district part of #CmdCouncilSponsor. */
static CommandCost SponsorDistrict(DoCommandFlags flags, Town *t, uint16_t station)
{
	const TownID town = t->index;
	TileIndex centre = INVALID_TILE;
	const CouncilRefusal refusal = CouncilDistrictRefusal(t, _current_company, Station::GetIfValid(StationID{station}), centre);
	if (refusal.text != INVALID_STRING_ID) return RefusalCost(refusal);
	const CommandCost price(ExpensesType::CouncilPayments, SponsorPrice(CouncilSite::District));
	if (!flags.Test(DoCommandFlag::Execute)) return price;

	PlantTownDistrict(t, centre);
	CouncilSponsorship &district = _peep_world.councils.sponsors.emplace_back();
	district.town = town;
	district.company = _current_company;
	district.site = CouncilSite::District;
	district.area = TileArea(centre, 1, 1).Expand(COUNCIL_DISTRICT_BLOCK_RADIUS);
	district.months = COUNCIL_SPONSOR_MONTHS;
	district.station = StationID{station};
	district.centre = centre;
	district.refund_base = InflatedPrice(COUNCIL_DISTRICT_HOMES_PRICE);
	district.reviews = COUNCIL_DISTRICT_REVIEWS;
	/* The station's name is spelled out now, since a news item outlives a station that goes. */
	const std::string station_name = GetString(STR_STATION_NAME, StationID{station});
	EncodedString headline = GetEncodedString(STR_NEWS_COUNCIL_SPONSORED_DISTRICT, NewsCompanyName(_current_company), town, station_name);
	AddTileNewsItem(std::move(headline), NewsType::Councils, centre);
	CouncilItemsChanged(town);
	return price;
}

/** The homes @p district holds now: its satellite's, or the count its satellite left when the town dropped it. */
uint CouncilDistrictHomesNow(const CouncilSponsorship &district)
{
	const Town *t = Town::GetIfValid(district.town);
	if (t == nullptr) return district.homes;
	const auto satellite = std::ranges::find(t->satellites, district.centre, &TownSatellite::xy);
	return satellite == t->satellites.end() ? district.homes : satellite->houses;
}

/** Pays @p company back @p sponsorship's company share for each review its lift had left, over #COUNCIL_SPONSOR_MONTHS, and ends the lift those reviews bought. Returns what it paid. */
static int64_t PayIndustryCloseShare(CouncilSponsorship &sponsorship, CompanyID company)
{
	const int64_t refund = sponsorship.refund_base * sponsorship.months / COUNCIL_SPONSOR_MONTHS;
	sponsorship.months = 0;
	if (refund <= 0 || !Company::IsValidID(company)) return 0;
	SubtractMoneyFromCompany(company, CommandCost(ExpensesType::CouncilPayments, -Money(refund)));
	return refund;
}

/**
 * Passes @p company's sponsorships to @p successor at a merger, as its stations pass (DESIGN.md Council sponsor sites, The money check). Where the successor
 * already runs one in the town, a running district stops and a standing co-funded industry pays its close share, both to the successor, and the record goes.
 * With no successor every record goes unpaid.
 */
static void HandOverSponsorships(CompanyID company, CompanyID successor)
{
	std::vector<CouncilSponsorship> &sponsors = _peep_world.councils.sponsors;
	btree::btree_set<TownID> changed;
	for (CouncilSponsorship &sponsorship : sponsors) {
		if (sponsorship.company != company) continue;
		changed.insert(sponsorship.town);
		const bool clash = successor != INVALID_OWNER && sponsorship.months > 0 && RunningSponsorship(sponsorship.town, successor) != nullptr;
		sponsorship.company = successor;
		if (!clash) continue;
		if (sponsorship.site == CouncilSite::District && sponsorship.reviews > 0) StopReviewedDistrict(Town::Get(sponsorship.town), sponsorship, CouncilDistrictHomesNow(sponsorship));
		const Industry *industry = sponsorship.site == CouncilSite::Industry ? Industry::GetIfValid(sponsorship.industry) : nullptr;
		const int64_t refund = industry != nullptr ? PayIndustryCloseShare(sponsorship, successor) : 0;
		if (refund > 0) {
			EncodedString headline = GetEncodedString(STR_NEWS_COUNCIL_INDUSTRY_MERGER_REFUND, GetString(STR_INDUSTRY_NAME, industry->index), Money(refund), NewsCompanyName(successor));
			AddIndustryNewsItem(std::move(headline), NewsType::Councils, industry->index);
		}
		sponsorship.company = INVALID_OWNER;
	}
	std::erase_if(sponsors, [](const CouncilSponsorship &sponsorship) { return sponsorship.company == INVALID_OWNER; });
	for (const TownID town : changed) CouncilItemsChanged(town);
}

/** The fund price of @p type now, with inflation, as funding it alone costs. */
static int64_t IndustryFundPrice(IndustryType type)
{
	return IndustryFundingCost(type).base();
}

int64_t CouncilIndustryShare(const Town *t, IndustryType type)
{
	return std::min(IndustryFundPrice(type) / 2, PeepCouncilBudget(t) * COUNCIL_INDUSTRY_BUDGET_MONTHS);
}

/** Why @p company cannot co-fund an industry of @p type with @p t now, by every check but the site search, which needs a whole-map read. */
static CouncilRefusal IndustryTermsRefusal(const Town *t, CompanyID company, IndustryType type)
{
	/* The checks read the founder, so a read from the console or a window checks as the company would build. */
	AutoRestoreBackup founder(_current_company, company);
	if (!IsCouncilFundableIndustry(type)) return {STR_ERROR_COUNCIL_INDUSTRY_NOT_FUNDABLE, std::nullopt};
	if (t->cache.population < COUNCIL_INDUSTRY_RESIDENTS) return {STR_ERROR_COUNCIL_INDUSTRY_SMALL_TOWN, COUNCIL_INDUSTRY_RESIDENTS};
	const CouncilSponsorship *running = RunningSponsorship(t->index, company);
	if (running != nullptr) return {STR_ERROR_COUNCIL_SPONSOR_RUNNING, running->months};
	const auto rest = _peep_world.councils.industry_rests.find(t->index);
	if (rest != _peep_world.councils.industry_rests.end()) return {STR_ERROR_COUNCIL_INDUSTRY_RESTING, rest->second};
	return {};
}

/** Why @p company cannot co-fund an industry of @p type with @p t now, else no text with the site the town picks in @p site. The town's search tiles fill @p ring at the first search and serve the next types. */
static CouncilRefusal IndustryRefusal(const Town *t, CompanyID company, IndustryType type, std::optional<CouncilIndustrySite> &site, std::optional<std::vector<TileIndex>> &ring)
{
	site.reset();
	const CouncilRefusal terms = IndustryTermsRefusal(t, company, type);
	if (terms.text != INVALID_STRING_ID) return terms;
	AutoRestoreBackup founder(_current_company, company);
	if (!ring.has_value()) {
		const uint inner = TownThinRadius(t->cache.num_houses) + COUNCIL_INDUSTRY_EDGE_GAP;
		ring = CouncilIndustryRing(t, inner, inner + COUNCIL_INDUSTRY_REACH);
	}
	site = FindCouncilIndustrySite(*ring, type);
	if (!site.has_value()) return {STR_ERROR_COUNCIL_INDUSTRY_NO_SITE, std::nullopt};
	return {};
}

/**
 * Why @p company cannot co-fund an industry of @p type with @p t now, else no text with the site's north tile in @p tile (DESIGN.md Council sponsor sites).
 * The command and the console read this, so each refuses alike.
 */
CouncilRefusal CouncilIndustryRefusal(const Town *t, CompanyID company, IndustryType type, TileIndex &tile)
{
	std::optional<CouncilIndustrySite> site;
	std::optional<std::vector<TileIndex>> ring;
	const CouncilRefusal refusal = IndustryRefusal(t, company, type, site, ring);
	tile = site.has_value() ? site->tile : INVALID_TILE;
	return refusal;
}

/** The tiles a co-funded industry of @p type at @p site covers, as its location will once built. */
static TileArea CouncilIndustryArea(const CouncilIndustrySite &site, IndustryType type)
{
	TileArea area(site.tile, 1, 1);
	for (const IndustryTileLayoutTile &part : GetIndustrySpec(type)->layouts[site.layout]) {
		if (part.gfx == GFX_WATERTILE_SPECIALCHECK) continue;
		area.Add(TileAddXY(site.tile, part.ti.x, part.ti.y));
	}
	return area;
}

/** Why @p company cannot co-fund any industry with @p t now by every check but the site search, a cheap read for the council window. Not fundable when no type is. */
CouncilRefusal CouncilIndustryTermsRefusal(const Town *t, CompanyID company)
{
	for (const IndustryType type : _sorted_industry_types) {
		const CouncilRefusal refusal = IndustryTermsRefusal(t, company, type);
		/* Every refusal but a type's own is the town's, the same for each type. */
		if (refusal.text != STR_ERROR_COUNCIL_INDUSTRY_NOT_FUNDABLE) return refusal;
	}
	return {STR_ERROR_COUNCIL_INDUSTRY_NOT_FUNDABLE, std::nullopt};
}

/**
 * The industries @p company can co-fund with @p t now, one for each type with a site, in the fund window's order, each with the company's share as its
 * price. When none can, one refused option says why. Each type's site search runs as #CouncilIndustryRefusal runs it, on one read of the land.
 */
std::vector<CouncilSponsorOption> CouncilIndustryOptions(const Town *t, CompanyID company)
{
	std::vector<CouncilSponsorOption> options;
	CouncilRefusal refused{};
	worldgen::IndustryRegionScope regions;
	std::optional<std::vector<TileIndex>> ring;
	for (const IndustryType type : _sorted_industry_types) {
		std::optional<CouncilIndustrySite> site;
		const CouncilRefusal refusal = IndustryRefusal(t, company, type, site, ring);
		if (refusal.text == STR_ERROR_COUNCIL_INDUSTRY_NOT_FUNDABLE) continue;
		if (refusal.text != INVALID_STRING_ID) {
			if (refused.text == INVALID_STRING_ID) refused = refusal;
			/* Only a missing site differs between types, every other refusal is the town's. */
			if (refusal.text != STR_ERROR_COUNCIL_INDUSTRY_NO_SITE) break;
			continue;
		}
		const int64_t company_share = IndustryFundPrice(type) - CouncilIndustryShare(t, type);
		options.push_back({.site = CouncilSite::Industry, .target = type, .price = company_share, .refusal = {}, .area = CouncilIndustryArea(*site, type)});
	}
	if (options.empty() && refused.text != INVALID_STRING_ID) options.push_back({.site = CouncilSite::Industry, .refusal = refused});
	return options;
}

/** Co-funds an industry of type @p target with @p t as the current company, the industry part of #CmdCouncilSponsor. */
static CommandCost SponsorIndustry(DoCommandFlags flags, Town *t, uint16_t target)
{
	if (target >= NUM_INDUSTRYTYPES) return CMD_ERROR;
	const IndustryType type = static_cast<IndustryType>(target);
	/* The search and the build read one region map. */
	worldgen::IndustryRegionScope regions;
	std::optional<CouncilIndustrySite> site;
	std::optional<std::vector<TileIndex>> ring;
	const CouncilRefusal refusal = IndustryRefusal(t, _current_company, type, site, ring);
	if (refusal.text != INVALID_STRING_ID) return RefusalCost(refusal);
	const int64_t company_share = IndustryFundPrice(type) - CouncilIndustryShare(t, type);
	const CommandCost price(ExpensesType::CouncilPayments, company_share);
	if (!flags.Test(DoCommandFlag::Execute)) return price;

	const Industry *industry = BuildCouncilIndustry(*site, type);
	if (industry == nullptr) return CommandCost(STR_ERROR_COUNCIL_INDUSTRY_NO_SITE);
	CouncilSponsorship &sponsorship = _peep_world.councils.sponsors.emplace_back();
	sponsorship.town = t->index;
	sponsorship.company = _current_company;
	sponsorship.site = CouncilSite::Industry;
	sponsorship.area = industry->location;
	sponsorship.months = COUNCIL_SPONSOR_MONTHS;
	sponsorship.refund_base = company_share;
	sponsorship.industry = industry->index;
	_peep_world.councils.industry_rests[t->index] = COUNCIL_INDUSTRY_REST;
	EncodedString headline = GetEncodedString(STR_NEWS_COUNCIL_COFUNDED, NewsCompanyName(_current_company), t->index, GetIndustrySpec(type)->name);
	AddIndustryNewsItem(std::move(headline), NewsType::Councils, industry->index);
	/* Its workers item comes at once, past the town's count, as a lobbied rule does. */
	std::optional<CouncilCandidate> workers = WorkersCandidate(t, industry->index);
	if (workers.has_value()) {
		workers->kind = CouncilKind::Workers;
		workers->item.cofunded = true;
		AddItem(t, *workers);
	}
	CouncilItemsChanged(t->index);
	return price;
}

/**
 * Pay a town to lay a site at once, or grow a district by a station, which lifts the town's rating of the company for a while (DESIGN.md Council rivalry, Sponsor,
 * and Council sponsor sites).
 * @param flags type of operation
 * @param town the town to pay
 * @param site the site
 * @param target the company's station a district grows by, the industry type a co-funded industry builds, unused by other sites
 * @return the price or an error
 */
CommandCost CmdCouncilSponsor(DoCommandFlags flags, TownID town, CouncilSite site, uint16_t target)
{
	if (!Company::IsValidID(_current_company) || !Town::IsValidID(town) || site >= CouncilSite::End) return CMD_ERROR;
	Town *t = Town::Get(town);
	if (site == CouncilSite::District) return SponsorDistrict(flags, t, target);
	if (site == CouncilSite::Industry) return SponsorIndustry(flags, t, target);
	const CouncilRefusal refusal = SponsorRefusal(t, _current_company);
	if (refusal.text != INVALID_STRING_ID) return RefusalCost(refusal);
	const CommandCost price(ExpensesType::CouncilPayments, SponsorPrice(site));
	if (!flags.Test(DoCommandFlag::Execute)) {
		if (!FindSponsoredZone(t, SiteZone(site)).has_value()) return CommandCost(STR_ERROR_COUNCIL_SPONSOR_NO_ROOM);
		return price;
	}

	const std::optional<TileArea> area = LaySponsoredZone(t, SiteZone(site));
	if (!area.has_value()) return CommandCost(STR_ERROR_COUNCIL_SPONSOR_NO_ROOM);
	_peep_world.councils.sponsors.push_back({town, _current_company, site, *area, COUNCIL_SPONSOR_MONTHS});
	EncodedString headline = GetEncodedString(STR_NEWS_COUNCIL_SPONSORED, NewsCompanyName(_current_company), CouncilSiteString(site), town);
	AddTileNewsItem(std::move(headline), NewsType::Councils, area->GetCenterTile());
	CouncilItemsChanged(town);
	return price;
}

/** Hands @p item of @p t to its lowest bidder for #COUNCIL_HOLD_MONTHS and puts out the news. */
static void CloseTender(const Town *t, CouncilItem &item)
{
	const CouncilBid won = item.bids.back();
	item.bids.clear();
	item.tender_close = {};
	item.holder = won.company;
	item.held_sum = won.sum;
	item.held_months = COUNCIL_HOLD_MONTHS;
	item.short_months = 0;
	const std::string bid = CouncilBidText(item.kind, won.sum);
	TenderNews(t, item, GetEncodedString(STR_NEWS_COUNCIL_TENDER_WON, NewsCompanyName(won.company), t->index, CouncilItemTitle(item), bid));
	CouncilItemsChanged(t->index);
}

/** Closes each tender whose 30 days are over, run each economy day. */
void CloseDueCouncilTenders()
{
	const EconTime::Date today = EconTime::CurDate();
	for (CouncilItem &item : _peep_world.councils.items) {
		if (item.bids.empty() || item.tender_close > today) continue;
		CloseTender(Town::Get(item.town), item);
	}
}

/** Moves the open tenders' dates with the economy date when a cheat or the year wrap shifts it, so each still closes 30 days after its first bid. */
void ShiftPeepCouncilDates(EconTime::DateDelta interval)
{
	for (CouncilItem &item : _peep_world.councils.items) {
		if (item.bids.empty()) continue;
		item.tender_close += interval;
		for (CouncilBid &bid : item.bids) bid.date += interval;
	}
}

bool ClosePeepCouncilTender(TownID town, CouncilKind kind)
{
	CouncilItem *item = FindItem(town, kind);
	if (item == nullptr || item->bids.empty()) return false;
	CloseTender(Town::Get(town), *item);
	return true;
}
