/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_power.cpp Power as a town need: once a peep day every town's residents burn coal at the power stations within reach, nearest first, those
 * past its founding size before the rest, until the stations' coal is spent, or at the nearest power station when none is in reach (DESIGN.md Town needs, Building materials and
 * power, Coverage in play).
 */

#include "../stdafx.h"
#include "peep_internal.h"
#include "peep_power_pass.h"
#include "../cargotype.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../debug.h"
#include "../industry.h"
#include "../station_base.h"
#include "../newgrf_industries.h"
#include "../openttd.h"
#include "../town.h"
#include "../town_kdtree.h"
#include "../window_func.h"
#include "../core/backup_type.hpp"
#include "../core/random_func.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <numeric>
#include <set>
#include <tuple>

#include "../safeguards.h"

/** Coal a resident burns a peep day, in grams: 4 kg, about 10 kWh, as in a real day (DESIGN.md Demand model). */
static constexpr uint64_t POWER_GRAMS_PER_HEAD = 4'000;
/**
 * Farthest a power station powers a town, in tiles from its work tile to the town centre, so one well fed station cannot power the map. A town with none
 * in reach draws from the nearest power station at any distance.
 */
static constexpr uint POWER_REACH_TILES = 128;

/** Watt hours of power credit a kilogram of coal makes, a 2020 hard coal plant's 0.4 kg a kWh (DESIGN.md Company fuel grid and price). */
static constexpr uint64_t POWER_CREDIT_WH_PER_KG = 2'500;
/** Most power credit a company holds at one power station, 200 t of coal. */
static constexpr uint64_t POWER_CREDIT_ROOM_WH = 500'000'000;

/** Kilograms of coal a unit of @p cargo holds. */
static uint32_t UnitKilograms(CargoType cargo)
{
	return 1000 / CargoSpec::Get(cargo)->UnitsPerBaseUnit();
}

/** Kilograms of coal @p residents burn a peep day. */
static uint32_t PowerNeedOf(uint64_t residents)
{
	return ClampTo<uint32_t>(residents * POWER_GRAMS_PER_HEAD / 1000);
}

/** Kilograms of coal the residents of @p town up to its founding size burn a peep day. Every power station serves them after the residents past it. */
static uint32_t FoundingPowerNeed(const Town *town)
{
	return PowerNeedOf(std::min(town->cache.population, town->peep_founding));
}

/**
 * Kilograms of coal a peep day the residents past @p town's founding size needed of @p power, its whole need from the last pass. The pass sums the two
 * parts, so the founding part comes off again, as the founding size never moves in play.
 */
static uint32_t GrowthPowerNeed(const Town *town, const TownPower &power)
{
	const uint32_t founding = PowerNeedOf(town->peep_founding);
	return power.need > founding ? power.need - founding : 0;
}

/**
 * Calls @p visit with the distance and ID of each power station in reach of @p tile, in no order, until it returns true. A town (@p nearest_beyond)
 * draws from the nearest at any distance when none is in reach, the lower ID on a tie, and a depot's grid has none. House renewal asks this of towns at
 * their founding size on every house tile loop, so once one is in reach or a nearest is known, the industry's area rules the farther ones out before the
 * crew lookup.
 */
template <bool nearest_beyond, typename Visit>
static void ForEachPowerStationInReach(TileIndex tile, Visit visit)
{
	const uint x = TileX(tile);
	const uint y = TileY(tile);
	bool in_reach = false;
	std::optional<std::pair<uint, IndustryID>> nearest;
	for (const IndustryType type : PeepPowerTypes()) {
		for (const IndustryLocationCacheEntry &entry : Industry::industries[type]) {
			const Industry *industry = Industry::Get(entry.id);
			const TileArea &area = industry->location;
			const uint left = TileX(area.tile);
			const uint top = TileY(area.tile);
			/* No tile of the area, the crew's work tile included, is nearer than this. */
			const uint dx = x < left ? left - x : (x >= left + area.w ? x - (left + area.w - 1) : 0);
			const uint dy = y < top ? top - y : (y >= top + area.h ? y - (top + area.h - 1) : 0);
			const uint bound = dx + dy;
			if (bound > POWER_REACH_TILES && (!nearest_beyond || in_reach || (nearest.has_value() && bound > nearest->first))) continue;
			auto crew = _peep_world.crews.find(entry.id);
			if (crew == _peep_world.crews.end() || !PeepPowerInput(industry).has_value()) continue;
			const uint distance = DistanceManhattan(crew->second.tile, tile);
			if (distance <= POWER_REACH_TILES) {
				in_reach = true;
				if (visit(distance, entry.id)) return;
				continue;
			}
			const std::pair<uint, IndustryID> station{distance, entry.id};
			if (!nearest.has_value() || station < *nearest) nearest = station;
		}
	}
	if (nearest_beyond && !in_reach && nearest.has_value()) visit(nearest->first, nearest->second);
}

/** The power stations a town at @p tile draws from: those in reach, or the nearest at any distance when none is. */
template <typename Visit>
static void ForEachTownPowerStation(TileIndex tile, Visit visit)
{
	ForEachPowerStationInReach<true>(tile, visit);
}

/** The power stations #ForEachPowerStationInReach visits from @p tile, nearest first, the lower ID on a tie, with their distance. */
template <bool nearest_beyond>
static std::vector<std::pair<uint, IndustryID>> SortedPowerStations(TileIndex tile)
{
	std::vector<std::pair<uint, IndustryID>> found;
	ForEachPowerStationInReach<nearest_beyond>(tile, [&](uint distance, IndustryID id) {
		found.emplace_back(distance, id);
		return false;
	});
	std::ranges::sort(found);
	return found;
}

/** The power stations whose grid reaches a depot at @p tile, nearest first, with their distance. None past the towns' reach. */
std::vector<std::pair<uint, IndustryID>> PeepGridPowerStations(TileIndex tile)
{
	return SortedPowerStations<false>(tile);
}

/**
 * A town with residents and a power station it draws from. Sorted nearest first, then by station and town, so every client hands out alike, and a
 * town drawing from a station out of reach comes after every town in its reach.
 */
struct PowerReach {
	uint distance;
	IndustryID industry;
	TownID town;
	size_t supply; ///< Its station's place in the pass's list.

	bool operator<(const PowerReach &other) const
	{
		return std::tie(this->distance, this->industry, this->town) < std::tie(other.distance, other.industry, other.town);
	}
};

std::vector<PowerPassShare> SplitPowerWant(std::span<const PowerPassStation> stations, std::vector<uint64_t> pools, std::span<const PowerPassTown> towns, std::span<const PowerPassPair> pairs)
{
	std::vector<PowerPassShare> shares(pairs.size());
	std::vector<std::vector<size_t>> by_town(towns.size());
	for (size_t i = 0; i < pairs.size(); i++) by_town[pairs[i].town].push_back(i);
	/* Towns with fewer stations go first, so a town with a choice does not take the only coal of a town without one. Then nearest first. */
	std::vector<size_t> order;
	for (size_t town = 0; town < towns.size(); town++) {
		if (!by_town[town].empty()) order.push_back(town);
	}
	std::ranges::sort(order, [&](size_t a, size_t b) {
		return std::tuple(by_town[a].size(), by_town[a].front()) < std::tuple(by_town[b].size(), by_town[b].front());
	});
	const auto pooled = [&](size_t station) {
		uint64_t sum = 0;
		for (uint32_t pool : stations[station].pools) sum += pools[pool];
		return sum;
	};
	const auto draw = [&](size_t station, uint64_t amount) {
		for (uint32_t pool : stations[station].pools) {
			const uint64_t take = std::min(amount, pools[pool]);
			pools[pool] -= take;
			amount -= take;
		}
	};
	std::vector<uint64_t> free;
	/* The growth draws on the pools first, as it gets the coal first. */
	const auto split = [&](uint32_t PowerPassTown::*part, uint32_t PowerPassShare::*want) {
		for (size_t town : order) {
			const uint32_t need = towns[town].*part;
			if (need == 0) continue;
			const std::vector<size_t> &own = by_town[town];
			free.clear();
			uint64_t total = 0;
			for (size_t i : own) {
				free.push_back(pooled(pairs[i].station));
				total += free.back();
			}
			uint32_t left = need;
			for (size_t j = 0; j < own.size() && total > 0; j++) {
				/* Two of the town's stations can share a pool, so the first one's draw can leave the second less than its share. */
				const uint64_t share = std::min(static_cast<uint64_t>(need) * free[j] / total, pooled(pairs[own[j]].station));
				shares[own[j]].*want += static_cast<uint32_t>(share);
				draw(pairs[own[j]].station, share);
				left -= static_cast<uint32_t>(share);
			}
			shares[own.front()].*want += left;
		}
	};
	split(&PowerPassTown::growth, &PowerPassShare::growth_want);
	split(&PowerPassTown::founding, &PowerPassShare::founding_want);
	return shares;
}

void HandOutPower(std::span<PowerPassStation> stations, std::span<const PowerPassTown> towns, std::span<const PowerPassPair> pairs, std::span<PowerPassShare> shares)
{
	std::vector<uint64_t> growth_wanted(stations.size());
	for (size_t i = 0; i < pairs.size(); i++) growth_wanted[pairs[i].station] += shares[i].growth_want;
	struct Part {
		uint32_t PowerPassTown::*need;
		uint32_t PowerPassShare::*want;
		uint32_t PowerPassShare::*given;
		bool founding;
		std::vector<uint32_t> got;
		std::vector<uint32_t> asked;
	};
	std::array<Part, 2> parts{{
		{&PowerPassTown::growth, &PowerPassShare::growth_want, &PowerPassShare::growth_got, false, std::vector<uint32_t>(towns.size()), std::vector<uint32_t>(pairs.size())},
		{&PowerPassTown::founding, &PowerPassShare::founding_want, &PowerPassShare::founding_got, true, std::vector<uint32_t>(towns.size()), std::vector<uint32_t>(pairs.size())},
	}};
	/* Every station serves the towns that wanted it, both parts, before any town borrows past its want, so a borrower never takes a founding want's coal. */
	for (const bool capped : {true, false}) {
		for (Part &part : parts) {
			for (size_t i = 0; i < pairs.size(); i++) {
				PowerPassStation &station = stations[pairs[i].station];
				PowerPassShare &share = shares[i];
				const uint32_t need = towns[pairs[i].town].*part.need;
				const uint32_t need_left = need - part.got[pairs[i].town];
				const uint32_t ask = capped ? std::min(share.*part.want - share.*part.given, need_left) : need_left;
				if (ask == 0) continue;
				/* A crew turns out its share of what the town asked of it, counted at most to the part's need, so asking twice gets no more. */
				part.asked[i] = std::min(part.asked[i] + ask, need);
				const uint64_t staffed = static_cast<uint64_t>(part.asked[i]) * std::min<uint16_t>(station.output, PEEP_OUTPUT_ONE) / PEEP_OUTPUT_ONE;
				/* The founding residents leave the growth's next days of burn and a unit, the unit for the rounding up of what the pass takes off the stock. */
				const uint64_t keep = part.founding ? growth_wanted[pairs[i].station] * station.keep_days + station.unit : 0;
				const uint64_t spare = station.left > keep ? station.left - keep : 0;
				const uint32_t give = static_cast<uint32_t>(std::min<uint64_t>({staffed - share.*part.given, spare, ask}));
				share.*part.given += give;
				part.got[pairs[i].town] += give;
				station.left -= give;
			}
		}
	}
}

/**
 * Once a peep day, before the crews close their day, every town burns its residents' coal at the power stations within reach, or at the nearest power
 * station when none is in reach (DESIGN.md Where a need goes, Power pass). A town's need splits over its stations by the coal their suppliers can
 * still send (#SplitPowerWant), which sets each station's room. Each station then hands its coal out (#HandOutPower), the residents past the
 * founding sizes first, a short crew a share of what it is asked (DESIGN.md Town needs: power follows the crew). Returns a digest of the stocks and
 * what each town got, for the tick's checksum.
 */
uint64_t UpdatePeepPower()
{
	const auto start = std::chrono::steady_clock::now();
	auto &town_power = _peep_world.town_power;
	town_power.clear();
	static std::vector<TownID> town_ids;
	static std::vector<PowerPassTown> towns;
	town_ids.clear();
	towns.clear();
	for (const Town *town : Town::Iterate()) {
		const uint32_t growth = PowerNeedOf(PeepWareShoppers(town));
		const uint32_t founding = FoundingPowerNeed(town);
		if (growth + founding == 0) continue;
		town_power[town->index].need = growth + founding;
		town_ids.push_back(town->index);
		towns.push_back({growth, founding});
	}
	const auto town_slot = [](TownID town) -> std::optional<size_t> {
		const auto found = std::ranges::lower_bound(town_ids, town);
		if (found == town_ids.end() || *found != town) return std::nullopt;
		return static_cast<size_t>(found - town_ids.begin());
	};

	const PeepCoalPools &coal_pools = PeepCurrentCoalPools();
	static std::vector<uint64_t> pools;
	pools.assign(coal_pools.parts.size(), 0);

	struct Supply {
		Industry *industry;
		size_t input;
		TileIndex work;
		uint32_t credit;
	};
	static std::vector<Supply> supplies;
	static std::vector<PowerPassStation> stations;
	static std::vector<PowerReach> reach;
	static std::vector<TownID> nearby;
	static btree::btree_set<TownID> reached;
	supplies.clear();
	stations.clear();
	reach.clear();
	reached.clear();
	for (const auto &[id, crew] : _peep_world.crews) {
		Industry *industry = Industry::Get(id);
		const std::optional<size_t> input = PeepPowerInput(industry);
		if (!input.has_value()) continue;
		auto old = _peep_world.power_stations.find(id);
		const uint32_t credit = old != _peep_world.power_stations.end() ? old->second.credit : 0;
		const CargoType coal = industry->Accepted()[*input].cargo;
		const uint32_t unit = UnitKilograms(coal);
		const uint64_t stock = static_cast<uint64_t>(industry->Accepted()[*input].waiting) * unit;
		const size_t supply = supplies.size();
		supplies.push_back({industry, *input, crew.tile, credit});
		PowerPassStation &station = stations.emplace_back();
		if (const auto listed = coal_pools.stations.find(id); listed != coal_pools.stations.end()) station.pools = listed->second;
		/* A pool's supplier makes this station's coal, so its unit converts it. */
		for (uint32_t pool : station.pools) pools[pool] = (coal_pools.parts[pool] * unit) >> OUTPUT_PART_BITS;
		station.left = stock + credit;
		station.output = crew.output;
		station.keep_days = PeepStockDays(coal) / 2 - 1;
		station.unit = unit;

		const uint x = TileX(crew.tile);
		const uint y = TileY(crew.tile);
		nearby.clear();
		_town_kdtree.FindContained(x - std::min(x, POWER_REACH_TILES), y - std::min(y, POWER_REACH_TILES), std::min(x + POWER_REACH_TILES + 1, Map::SizeX()),
				std::min(y + POWER_REACH_TILES + 1, Map::SizeY()), [](TownID town) { nearby.push_back(town); });
		for (const TownID town : nearby) {
			const uint distance = DistanceManhattan(crew.tile, Town::Get(town)->xy);
			if (distance > POWER_REACH_TILES || !town_power.contains(town)) continue;
			reach.push_back({distance, id, town, supply});
			reached.insert(town);
		}
	}
	const auto add_nearest = [](TownID town) {
		if (reached.contains(town)) return;
		ForEachTownPowerStation(Town::Get(town)->xy, [&](uint distance, IndustryID id) {
			assert(distance > POWER_REACH_TILES);
			/* Supplies follow the crews' order, which is by industry. */
			const auto supply = std::ranges::lower_bound(supplies, id, {}, [](const Supply &s) { return s.industry->index; });
			assert(supply != supplies.end() && supply->industry->index == id);
			reach.push_back({distance, id, town, static_cast<size_t>(supply - supplies.begin())});
			return true;
		});
	};
	for (const auto &[town, power] : town_power) add_nearest(town);
	std::sort(reach.begin(), reach.end());

	static std::vector<PowerPassPair> pairs;
	pairs.clear();
	for (const PowerReach &pair : reach) pairs.push_back({*town_slot(pair.town), pair.supply});
	std::vector<PowerPassShare> shares = SplitPowerWant(stations, pools, towns, pairs);
	HandOutPower(stations, towns, pairs, shares);

	static std::vector<PeepPowerStation> records;
	records.assign(supplies.size(), {});
	for (size_t i = 0; i < supplies.size(); i++) records[i].credit = supplies[i].credit;
	for (size_t i = 0; i < reach.size(); i++) {
		const PowerPassShare &share = shares[i];
		const uint32_t burned = share.growth_got + share.founding_got;
		const uint32_t wanted = share.growth_want + share.founding_want;
		if (burned == 0 && wanted == 0) continue;
		/* The pairs run nearest first, so each station's list does too, as its window rows read it. */
		records[reach[i].supply].towns.push_back({reach[i].town, burned, wanted});
		TownPower &power = town_power[reach[i].town];
		power.got += burned;
		power.growth_got += share.growth_got;
		_peep_trip_stats.power_founding += share.founding_got;
	}

	uint64_t digest = 0;
	_peep_world.power_stations.clear();
	for (size_t i = 0; i < supplies.size(); i++) {
		Supply &supply = supplies[i];
		Industry::AcceptedCargo &accepted = supply.industry->Accepted()[supply.input];
		PeepPowerStation &station = records[i];
		const uint64_t burned = std::accumulate(station.towns.begin(), station.towns.end(), uint64_t{0}, [](uint64_t sum, const PeepPowerTown &town) { return sum + town.burned; });
		if (burned > station.credit) {
			const uint32_t unit = UnitKilograms(accepted.cargo);
			const uint units = static_cast<uint>(CeilDivT<uint64_t>(burned - station.credit, unit));
			TakePeepStock(supply.industry, supply.input, units);
			station.credit = static_cast<uint32_t>(station.credit + static_cast<uint64_t>(units) * unit - burned);
			SetWindowDirty(WindowClass::IndustryView, supply.industry->index);
		} else {
			station.credit -= static_cast<uint32_t>(burned);
		}
		_peep_trip_stats.power_burned += burned;
		digest = MixDigest(digest, static_cast<uint64_t>(accepted.waiting) << 32 | station.credit);
		if (station.credit > 0 || !station.towns.empty()) _peep_world.power_stations.emplace(supply.industry->index, std::move(station));
	}
	for (const auto &[town, power] : town_power) {
		_peep_trip_stats.power_short += power.need - power.got;
		digest = MixDigest(digest, static_cast<uint64_t>(town.base()) << 32 | power.got);
	}
	/* The pass can change the station the Power row names, and a click on the row already goes to the new one. */
	SetWindowClassesDirty(WindowClass::TownView);

	const double elapsed_us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
	_peep_tick_stats.power_us = elapsed_us;
	_peep_tick_stats.power_max_us = std::max(_peep_tick_stats.power_max_us, elapsed_us);
	_peep_tick_stats.power_total_us += elapsed_us;
	_peep_tick_stats.power_passes++;
	return digest;
}

/** Spacing in tiles of the points map generation weighs as power station sites. */
static constexpr uint POWER_SITE_GRID = 8;
/** How far in tiles, either way, from a weighed point map generation looks for a site a power station can stand on. */
static constexpr int POWER_SITE_RADIUS = 8;

/** How many of the town centres @p towns lie within reach of a power station working at @p tile. */
static uint TownsInReach(TileIndex tile, std::span<const TileIndex> towns)
{
	return static_cast<uint>(std::ranges::count_if(towns, [tile](TileIndex town) { return DistanceManhattan(tile, town) <= POWER_REACH_TILES; }));
}

/** The offset from its north tile of the tile #IndustryWorkTile picks once @p layout is built: its built tile nearest the middle of its bounds, the first in tile order on a tie. */
static TileIndexDiffC LayoutWorkOffset(const IndustryTileLayout &layout)
{
	/* The built area always holds the north tile, whether the layout has a tile there or not. */
	int left = 0;
	int top = 0;
	int right = 0;
	int bottom = 0;
	for (const IndustryTileLayoutTile &part : layout) {
		if (part.gfx == GFX_WATERTILE_SPECIALCHECK) continue;
		left = std::min<int>(left, part.ti.x);
		top = std::min<int>(top, part.ti.y);
		right = std::max<int>(right, part.ti.x);
		bottom = std::max<int>(bottom, part.ti.y);
	}
	const int mx = left + (right - left + 1) / 2;
	const int my = top + (bottom - top + 1) / 2;
	std::tuple<int, int, int> best{INT_MAX, 0, 0};
	for (const IndustryTileLayoutTile &part : layout) {
		if (part.gfx == GFX_WATERTILE_SPECIALCHECK) continue;
		best = std::min(best, std::tuple<int, int, int>{std::abs(part.ti.x - mx) + std::abs(part.ti.y - my), part.ti.y, part.ti.x});
	}
	return {static_cast<int16_t>(std::get<2>(best)), static_cast<int16_t>(std::get<1>(best))};
}

/** Offsets within #POWER_SITE_RADIUS either way, nearest first, so a site search tries the land nearest its point first. */
static const std::vector<TileIndexDiffC> &PowerSiteOffsets()
{
	static const std::vector<TileIndexDiffC> offsets = SquareOffsetsNearestFirst(POWER_SITE_RADIUS);
	return offsets;
}

/**
 * Build a power station of @p type near @p point where its work tile reaches the most of the town centres @p towns, by the type's own land and placement
 * rules. Returns its work tile, or nothing when no site near the point reaches any of them.
 */
static std::optional<TileIndex> BuildPowerStationNear(TileIndex point, IndustryType type, std::span<const TileIndex> towns)
{
	const IndustrySpec *spec = GetIndustrySpec(type);
	const size_t layout = RandomRange(static_cast<uint32_t>(spec->layouts.size()));
	const uint32_t seed = Random();
	const uint16_t initial_bits = GB(Random(), 0, 16);
	const TileIndexDiffC work = LayoutWorkOffset(spec->layouts[layout]);
	/* A work tile lies at most twice the radius from the point, so only these towns can count. */
	std::vector<TileIndex> close_by;
	for (const TileIndex town : towns) {
		if (DistanceManhattan(point, town) <= POWER_REACH_TILES + 2 * POWER_SITE_RADIUS) close_by.push_back(town);
	}
	TileIndex best = INVALID_TILE;
	uint best_towns = 0;
	for (const TileIndexDiffC &offset : PowerSiteOffsets()) {
		const int wx = static_cast<int>(TileX(point)) + offset.x;
		const int wy = static_cast<int>(TileY(point)) + offset.y;
		const int x = wx - work.x;
		const int y = wy - work.y;
		if (x < 1 || y < 1 || wx >= static_cast<int>(Map::MaxX()) || wy >= static_cast<int>(Map::MaxY())) continue;
		/* The work tile is one of the layout's land tiles, so water there fails the build, and sea round a coast is most of what fails. */
		if (IsTileType(TileXY(wx, wy), TileType::Water)) continue;
		const uint reached = TownsInReach(TileXY(wx, wy), close_by);
		if (reached <= best_towns) continue;
		Industry *industry = nullptr;
		if (BuildMapGenerationIndustry(TileXY(x, y), type, layout, seed, initial_bits, {}, &industry).Failed()) continue;
		best = TileXY(x, y);
		best_towns = reached;
	}
	if (best_towns == 0) return std::nullopt;
	Industry *industry = nullptr;
	if (BuildMapGenerationIndustry(best, type, layout, seed, initial_bits, DoCommandFlag::Execute, &industry).Failed() || industry == nullptr) return std::nullopt;
	return IndustryWorkTile(industry);
}

/** Whether map generation can build @p type at all: what its NewGRF allows at map generation and the primaries-only setting, whatever the industry density. */
static bool PowerTypeAtMapGeneration(IndustryType type)
{
	const IndustrySpec *spec = GetIndustrySpec(type);
	if (!spec->enabled || spec->layouts.empty() || spec->behaviour.Test(IndustryBehaviour::BuiltOnWater)) return false;
	if (_settings_game.economy.spawn_primary_industry_only && !spec->IsRawIndustry()) return false;
	const uint32_t chance = spec->appear_creation[to_underlying(_settings_game.game_creation.landscape)];
	return chance > 0 && GetIndustryProbabilityCallback(type, IndustryAvailabilityCallType::MapGeneration, chance) > 0;
}

/**
 * After a new map's industries, give every town with no power station in reach one, each placed where it reaches the most such towns, at every industry
 * density (DESIGN.md Coverage in play). Not in the scenario editor, and a town founded later draws from the nearest power station at any distance.
 */
void GeneratePeepPowerStations()
{
	const auto start = std::chrono::steady_clock::now();
	const std::span<const IndustryType> types = PeepPowerTypes();
	const auto type = std::ranges::find_if(types, PowerTypeAtMapGeneration);
	if (type == types.end()) return;

	std::vector<TileIndex> towns;
	for (const Town *town : Town::Iterate()) towns.push_back(town->xy);
	std::vector<TileIndex> covered;
	const auto reach_from = [&towns, &covered](TileIndex work) {
		covered.clear();
		std::erase_if(towns, [&](TileIndex town) {
			if (DistanceManhattan(work, town) > POWER_REACH_TILES) return false;
			covered.push_back(town);
			return true;
		});
	};
	for (const IndustryType t : types) {
		for (const IndustryLocationCacheEntry &entry : Industry::industries[t]) reach_from(IndustryWorkTile(Industry::Get(entry.id)));
	}
	const size_t without = towns.size();

	/* Each grid point keeps the count of uncovered towns in its reach, ranked most first and the first point on a tie. */
	const uint columns = (Map::MaxX() - POWER_SITE_GRID / 2 + POWER_SITE_GRID - 1) / POWER_SITE_GRID;
	const uint rows = (Map::MaxY() - POWER_SITE_GRID / 2 + POWER_SITE_GRID - 1) / POWER_SITE_GRID;
	const auto point_tile = [columns](size_t i) {
		return TileXY(POWER_SITE_GRID / 2 + static_cast<uint>(i % columns) * POWER_SITE_GRID, POWER_SITE_GRID / 2 + static_cast<uint>(i / columns) * POWER_SITE_GRID);
	};
	std::vector<uint> counts(static_cast<size_t>(columns) * rows, 0);
	std::vector<bool> failed(counts.size(), false);
	const auto by_count = [](const std::pair<uint, size_t> &a, const std::pair<uint, size_t> &b) { return a.first != b.first ? a.first > b.first : a.second < b.second; };
	std::set<std::pair<uint, size_t>, decltype(by_count)> ranked(by_count);
	const auto count_town = [&](TileIndex town, bool add) {
		const int tx = static_cast<int>(TileX(town));
		const int ty = static_cast<int>(TileY(town));
		const int reach = static_cast<int>(POWER_REACH_TILES);
		const int half = static_cast<int>(POWER_SITE_GRID / 2);
		constexpr int grid = static_cast<int>(POWER_SITE_GRID);
		const auto floor_div = [](int a) { return a >= 0 ? a / grid : -((-a + grid - 1) / grid); };
		const int row_first = std::max(0, floor_div(ty - reach - half + grid - 1));
		const int row_last = std::min(static_cast<int>(rows) - 1, floor_div(ty + reach - half));
		for (int row = row_first; row <= row_last; row++) {
			const int left = reach - std::abs(half + row * grid - ty);
			const int column_first = std::max(0, floor_div(tx - left - half + grid - 1));
			const int column_last = std::min(static_cast<int>(columns) - 1, floor_div(tx + left - half));
			for (int column = column_first; column <= column_last; column++) {
				const size_t i = static_cast<size_t>(row) * columns + column;
				if (!failed[i] && counts[i] > 0) ranked.erase({counts[i], i});
				counts[i] = add ? counts[i] + 1 : counts[i] - 1;
				if (!failed[i] && counts[i] > 0) ranked.insert({counts[i], i});
			}
		}
	};
	for (const TileIndex town : towns) count_town(town, true);

	AutoRestoreBackup cur_company(_current_company, OWNER_NONE);
	uint built = 0;
	while (!ranked.empty()) {
		const size_t i = ranked.begin()->second;
		const std::optional<TileIndex> work = BuildPowerStationNear(point_tile(i), *type, towns);
		if (work.has_value()) {
			built++;
			reach_from(*work);
			for (const TileIndex town : covered) count_town(town, false);
		}
		/* A point no site near reaches a town, or whose station missed every town it was placed for, leaves the towns to other points. */
		if (!work.has_value() || covered.empty()) {
			failed[i] = true;
			ranked.erase({counts[i], i});
		}
	}
	/* The game's own new industries aim at the count map generation leaves, which GenerateIndustries took before these. */
	if (built > 0) _industry_builder.Reset();
	const double elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	Debug(misc, 1, "Map generation built {} power stations for {} towns with none in reach, {} left without, in {:.0f} ms", built, without, towns.size(), elapsed_ms);
}

/** Kilograms of coal a day the towns drawing from @p industry wanted of it at the last pass, which sets its room. None once nearer stations power them. */
uint64_t PeepPowerWanted(const Industry *industry)
{
	auto station = _peep_world.power_stations.find(industry->index);
	if (station == _peep_world.power_stations.end()) return 0;
	const auto &towns = station->second.towns;
	return std::accumulate(towns.begin(), towns.end(), uint64_t{0}, [](uint64_t sum, const PeepPowerTown &town) { return sum + town.wanted; });
}

/**
 * A closed power station's towns keep the coal it burned for them at the pass, since that powered the day. The next pass finds them another station.
 * Taking it off at once would empty a home of a town that another station in reach powers.
 */
void ForgetPeepPowerStation(IndustryID industry)
{
	ForgetPeepPowerCredits(industry);
	auto station = _peep_world.power_stations.find(industry);
	if (station == _peep_world.power_stations.end()) return;
	for (const PeepPowerTown &town : station->second.towns) {
		auto power = _peep_world.town_power.find(town.town);
		assert(power != _peep_world.town_power.end());
		power->second.closed += town.burned;
	}
	_peep_world.power_stations.erase(station);
}

/** A removed town drops out of the power pass's record. What it burned is gone with it. */
void ForgetPeepPowerTown(TownID town)
{
	_peep_world.town_power.erase(town);
	for (auto &[industry, station] : _peep_world.power_stations) {
		std::erase_if(station.towns, [town](const PeepPowerTown &entry) { return entry.town == town; });
	}
}

/** Drops the company power credits @p drop picks, as btree maps have no std::erase_if, and returns how many went. */
template <typename Drop>
static size_t EraseCreditsIf(Drop drop)
{
	size_t erased = 0;
	for (auto it = _peep_world.power_credits.begin(); it != _peep_world.power_credits.end();) {
		if (!drop(*it)) {
			++it;
			continue;
		}
		it = _peep_world.power_credits.erase(it);
		erased++;
	}
	return erased;
}

/**
 * After a load or a NewGRF change, drop the record of an industry that is no power station now, with what it gave its towns,
 * and keep each credit under the unit coal counts in now.
 */
void FitPeepPower()
{
	std::vector<IndustryID> gone;
	for (auto &[industry, station] : _peep_world.power_stations) {
		const Industry *ind = Industry::Get(industry);
		const std::optional<size_t> input = PeepPowerInput(ind);
		if (!input.has_value()) {
			gone.push_back(industry);
			continue;
		}
		station.credit = std::min(station.credit, UnitKilograms(ind->Accepted()[*input].cargo) - 1);
	}
	for (const IndustryID industry : gone) ForgetPeepPowerStation(industry);
	EraseCreditsIf([](const auto &entry) {
		const Industry *ind = Industry::GetIfValid(entry.first.first);
		return ind == nullptr || !PeepPowerInput(ind).has_value();
	});
}

/** A power station's company credits, dropped when it closes or stops being one. */
void ForgetPeepPowerCredits(IndustryID industry)
{
	if (EraseCreditsIf([industry](const auto &entry) { return entry.first.first == industry; }) == 0) return;
	SetWindowClassesDirty(WindowClass::VehicleDepot);
}

/** A closed or merged company's power credits, which no successor takes over (DESIGN.md Company fuel grid and price). */
void ForgetPeepCompanyPowerCredits(CompanyID company)
{
	if (EraseCreditsIf([company](const auto &entry) { return entry.first.second == company; }) == 0) return;
	SetWindowClassesDirty(WindowClass::IndustryView);
}

/** A power station's credit for @p company with the station's ID, which a delivery of coal fills. */
struct PowerCreditSlot {
	IndustryID station;
	PeepPowerCredit credit;
};

/**
 * The credits @p company holds at the power stations its @p cargo delivered at @p st goes to: the coal takers near it that the station's owner may
 * supply and did not switch off. Only the owner's coal fills them, as with tanks. Their hours and stock room never matter, since the credit is
 * power on the grid, not coal kept there.
 */
static std::vector<PowerCreditSlot> StationCredits(const Station *st, CargoType cargo, CompanyID company)
{
	std::vector<PowerCreditSlot> slots;
	if (_peep_world.power_credits.empty() || company != st->owner || !IsValidCargoType(cargo) || cargo != GetCargoTypeByLabel(CT_COAL)) return slots;
	for (const IndustryListEntry &entry : st->industries_near) {
		const Industry *ind = entry.industry;
		if (!PeepPowerInput(ind).has_value()) continue;
		if (ind->exclusive_supplier != INVALID_OWNER && ind->exclusive_supplier != st->owner) continue;
		if (IsPeepTakerOff(st->index, cargo, ind->index)) continue;
		const auto credit = _peep_world.power_credits.find({ind->index, company});
		if (credit == _peep_world.power_credits.end()) continue;
		slots.push_back({ind->index, credit->second});
	}
	return slots;
}

/** The watt hours @p credit fills to: its target of its coal's stock days of its draw, or its room. */
static uint64_t CreditFillLine(const PeepPowerCredit &credit, CargoType coal, PeepFillTo to)
{
	return to == PeepFillTo::Full ? POWER_CREDIT_ROOM_WH : PeepRefillTarget(credit.draw_wh, POWER_CREDIT_ROOM_WH, PeepStockDays(coal));
}

std::vector<std::pair<IndustryID, size_t>> PeepStationCreditTakers(const Station *st, CargoType coal)
{
	std::vector<std::pair<IndustryID, size_t>> takers;
	if (!Company::IsValidID(st->owner)) return takers;
	for (const PowerCreditSlot &slot : StationCredits(st, coal, st->owner)) takers.emplace_back(slot.station, *PeepPowerInput(Industry::Get(slot.station)));
	return takers;
}

/** A credit's need a peep day in watt hours: its draw plus the refill toward its target over its coal's stock days. */
static uint64_t CreditNeedWh(const PeepPowerCredit &credit, CargoType coal)
{
	return PeepRefillNeed(credit.draw_wh, credit.wh, POWER_CREDIT_ROOM_WH, PeepStockDays(coal));
}

uint64_t PeepPowerCreditNeedParts(IndustryID industry, CompanyID company, CargoType coal)
{
	const auto credit = _peep_world.power_credits.find({industry, company});
	if (credit == _peep_world.power_credits.end() || !IsValidCargoType(coal)) return 0;
	return (CreditNeedWh(credit->second, coal) << OUTPUT_PART_BITS) / (UnitKilograms(coal) * POWER_CREDIT_WH_PER_KG);
}

bool IsPeepPowerCreditFillable(IndustryID industry, CompanyID company)
{
	const Industry *ind = Industry::GetIfValid(industry);
	const CargoType coal = GetCargoTypeByLabel(CT_COAL);
	if (ind == nullptr || !IsValidCargoType(coal)) return false;
	for (const Station *st : ind->stations_near) {
		if (st->owner != company) continue;
		const std::vector<PowerCreditSlot> slots = StationCredits(st, coal, company);
		if (std::ranges::any_of(slots, [&](const PowerCreditSlot &slot) { return slot.station == industry; })) return true;
	}
	return false;
}

/** Whole units of coal @p credit takes up to @p line watt hours, the last one part spilled past it. */
static uint64_t CreditRoomUnits(const PeepPowerCredit &credit, uint64_t line, uint64_t unit_wh)
{
	if (credit.wh >= line) return 0;
	return (line - credit.wh + unit_wh - 1) / unit_wh;
}

/** Whether @p st takes @p coal through a power station's closed intake, for a credit of its owner there with room. */
static bool CreditHoldsCoal(const Station *st, CargoType coal)
{
	if (!Company::IsValidID(st->owner)) return false;
	const std::vector<PowerCreditSlot> slots = StationCredits(st, coal, st->owner);
	const bool held = std::ranges::any_of(slots, [&](const PowerCreditSlot &slot) {
		return slot.credit.wh < POWER_CREDIT_ROOM_WH && PeepIndustryRefusals(Industry::Get(slot.station)).Test(coal);
	});
	return held && PeepIntakesOpenAccept(st, coal);
}

CargoTypes AddPeepPowerCreditAcceptance(const Station *st, CargoArray &acceptance)
{
	const CargoType coal = GetCargoTypeByLabel(CT_COAL);
	if (!IsValidCargoType(coal)) return {};
	const bool holds = CreditHoldsCoal(st, coal);
	const bool held = holds ? !_peep_world.credit_holding.insert(st->index).second : _peep_world.credit_holding.erase(st->index) > 0;
	/* Eight eighths make a station accept a cargo. */
	if (holds) acceptance[coal] = 8;
	/* Deliveries fill the credit and charges draw it, so this acceptance flips too often to send news for each change. */
	return holds || held ? CargoTypes{coal} : CargoTypes{};
}

void AfterLoadPeepPowerCredits()
{
	_peep_world.credit_holding.clear();
	const CargoType coal = GetCargoTypeByLabel(CT_COAL);
	if (!IsValidCargoType(coal)) return;
	for (const Station *st : Station::Iterate()) {
		if (CreditHoldsCoal(st, coal)) _peep_world.credit_holding.insert(st->index);
	}
}

uint PeepPowerCreditRoom(const Station *st, CargoType cargo, CompanyID company)
{
	uint64_t room = 0;
	for (const PowerCreditSlot &slot : StationCredits(st, cargo, company)) room += CreditRoomUnits(slot.credit, POWER_CREDIT_ROOM_WH, UnitKilograms(cargo) * POWER_CREDIT_WH_PER_KG);
	return ClampTo<uint>(room);
}

void AddPowerCreditTakers(std::vector<FreightTaker> &takers, const Station *st, CargoType cargo, CompanyID company)
{
	for (const PowerCreditSlot &slot : StationCredits(st, cargo, company)) {
		const uint64_t unit_wh = UnitKilograms(cargo) * POWER_CREDIT_WH_PER_KG;
		FreightTaker &taker = takers.emplace_back();
		taker.buyer = {FreightBuyerKind::Credit, cargo, company, slot.station.base()};
		taker.room = CreditRoomUnits(slot.credit, POWER_CREDIT_ROOM_WH, unit_wh);
		taker.need = std::min<uint64_t>(CreditNeedWh(slot.credit, cargo) * PEEP_PACE_ONE / unit_wh, INT32_MAX);
		taker.holds = POWER_CREDIT_ROOM_WH / unit_wh;
	}
}

PeepStopFill PeepPowerCreditStopFill(const Station *st, CargoType cargo, CompanyID company)
{
	PeepStopFill fill;
	const std::vector<PowerCreditSlot> slots = StationCredits(st, cargo, company);
	if (slots.empty()) return fill;
	const uint64_t unit_wh = UnitKilograms(cargo) * POWER_CREDIT_WH_PER_KG;
	uint64_t room = 0;
	for (const PowerCreditSlot &slot : slots) {
		const uint64_t slot_room = CreditRoomUnits(slot.credit, CreditFillLine(slot.credit, cargo, PeepFillTo::Target), unit_wh);
		if (slot_room == 0) continue;
		room += slot_room;
		fill.need += CreditNeedWh(slot.credit, cargo) * PEEP_PACE_ONE / unit_wh;
	}
	fill.room = ClampTo<uint>(room);
	return fill;
}

uint FillPeepPowerCredits(const Station *st, CargoType cargo, CompanyID company, uint units, PeepFillTo to, uint64_t &wh)
{
	if (units == 0) return 0;
	std::vector<PowerCreditSlot> slots = StationCredits(st, cargo, company);
	if (slots.empty()) return 0;
	/* Lowest against the line it fills to first. Ties go by station. */
	std::ranges::stable_sort(slots, [&](const PowerCreditSlot &a, const PowerCreditSlot &b) {
		return PeepLowerAgainstLine(a.credit.wh, CreditFillLine(a.credit, cargo, to), b.credit.wh, CreditFillLine(b.credit, cargo, to));
	});
	const uint64_t unit_wh = UnitKilograms(cargo) * POWER_CREDIT_WH_PER_KG;
	uint left = units;
	for (const PowerCreditSlot &slot : slots) {
		if (left == 0) break;
		const uint64_t line = CreditFillLine(slot.credit, cargo, to);
		const uint take = static_cast<uint>(std::min<uint64_t>(left, CreditRoomUnits(slot.credit, line, unit_wh)));
		if (take == 0) continue;
		left -= take;
		uint64_t &credit = _peep_world.power_credits[{slot.station, company}].wh;
		const uint64_t added = std::min<uint64_t>(take * unit_wh, POWER_CREDIT_ROOM_WH - credit);
		credit += added;
		wh += added;
		SetWindowDirty(WindowClass::IndustryView, slot.station);
	}
	if (left < units) SetWindowClassesDirty(WindowClass::VehicleDepot);
	return units - left;
}

std::vector<std::pair<CompanyID, uint64_t>> PeepPowerCreditsAt(IndustryID industry)
{
	std::vector<std::pair<CompanyID, uint64_t>> credits;
	for (auto it = _peep_world.power_credits.lower_bound({industry, CompanyID::Begin()}); it != _peep_world.power_credits.end() && it->first.first == industry; ++it) {
		credits.emplace_back(it->first.second, it->second.wh);
	}
	return credits;
}

/** Set @p company's credit at power station @p industry to @p wh, held to its room, opening it if it has none. */
bool SetPeepPowerCredit(IndustryID industry, CompanyID company, uint64_t wh)
{
	const Industry *ind = Industry::GetIfValid(industry);
	if (ind == nullptr || !PeepPowerInput(ind).has_value() || !Company::IsValidID(company)) return false;
	_peep_world.power_credits[{industry, company}].wh = std::min(wh, POWER_CREDIT_ROOM_WH);
	SetWindowDirty(WindowClass::IndustryView, industry);
	SetWindowClassesDirty(WindowClass::VehicleDepot);
	return true;
}

/**
 * Power records that disagree with each other or the map: a station that is no power station, a town listed at a station it neither wants nor burns at,
 * a town that wants or burns more than its need at a station or wants more than its need over all, a town with no need that burned coal, or a town
 * whose coal differs from what the stations gave it.
 */
uint PeepPowerOff()
{
	uint off = 0;
	btree::btree_map<TownID, uint64_t> got;
	btree::btree_map<TownID, uint64_t> wanted;
	for (const auto &[industry, station] : _peep_world.power_stations) {
		const Industry *ind = Industry::GetIfValid(industry);
		if (ind == nullptr || !PeepPowerInput(ind).has_value()) off++;
		for (const PeepPowerTown &town : station.towns) {
			auto power = _peep_world.town_power.find(town.town);
			if (power == _peep_world.town_power.end()) {
				off++;
				continue;
			}
			got[town.town] += town.burned;
			wanted[town.town] += town.wanted;
			if ((town.wanted == 0 && town.burned == 0) || town.burned > power->second.need || town.wanted > power->second.need) off++;
		}
		const std::optional<size_t> input = ind != nullptr ? PeepPowerInput(ind) : std::nullopt;
		if (input.has_value() && station.credit >= UnitKilograms(ind->Accepted()[*input].cargo)) off++;
	}
	for (const auto &[key, credit] : _peep_world.power_credits) {
		const Industry *ind = Industry::GetIfValid(key.first);
		if (ind == nullptr || !PeepPowerInput(ind).has_value() || !Company::IsValidID(key.second) || credit.wh > POWER_CREDIT_ROOM_WH) off++;
	}
	for (const auto &[town, power] : _peep_world.town_power) {
		auto it = got.find(town);
		const uint64_t given = (it != got.end() ? it->second : 0) + power.closed;
		const auto want = wanted.find(town);
		const bool over_wanted = want != wanted.end() && want->second > power.need;
		if (!Town::IsValidID(town) || power.need == 0 || power.got > power.need || power.growth_got > power.got || given != power.got || over_wanted) off++;
		if (it != got.end()) got.erase(it);
	}
	return off + static_cast<uint>(got.size());
}

/** What all of @p town's residents burned at the last power pass against what they needed, in kilograms of coal. */
TownPower PeepTownPower(TownID town)
{
	auto it = _peep_world.town_power.find(town);
	return it != _peep_world.town_power.end() ? it->second : TownPower{};
}

/** The power stations a town at @p tile draws from, nearest first, with their distance: those in reach, or the nearest at any distance. */
std::vector<std::pair<uint, IndustryID>> PeepTownPowerStations(TileIndex tile)
{
	return SortedPowerStations<true>(tile);
}

/** The kilograms of coal power station @p id gave @p town at the last power pass. */
static uint32_t CoalGivenAtLastPass(IndustryID id, TownID town)
{
	const auto station = _peep_world.power_stations.find(id);
	if (station == _peep_world.power_stations.end()) return 0;
	const auto listed = std::ranges::find(station->second.towns, town, &PeepPowerTown::town);
	return listed != station->second.towns.end() ? listed->burned : 0;
}

/**
 * The power station that feeds @p town, the one of those it draws from that gave it the most coal at the last power pass. While none gave any, the one
 * it asks first, the nearest, so the row names where coal would reach it (DESIGN.md Coverage in play). None with no power station on the map.
 */
std::optional<PeepPowerFeeder> PeepTownPowerFeeder(const Town *town)
{
	struct Pick {
		uint32_t gave;
		uint distance;
		IndustryID id;
	};
	std::optional<Pick> best;
	ForEachTownPowerStation(town->xy, [&](uint distance, IndustryID id) {
		const Pick pick{CoalGivenAtLastPass(id, town->index), distance, id};
		/* More coal wins, then the order the pass asks in: nearer, then the lower ID. */
		if (!best.has_value() || std::tie(best->gave, pick.distance, pick.id) < std::tie(pick.gave, best->distance, best->id)) best = pick;
		return false;
	});
	if (!best.has_value()) return std::nullopt;
	const TileIndex work = _peep_world.crews.find(best->id)->second.tile;
	return PeepPowerFeeder{best->id, work, best->distance};
}

/** Whether @p town, short of power, is so for want of workers: a power station it draws from holds coal and runs a short crew. */
bool PeepTownPowerShortOfCrew(const Town *town)
{
	bool found = false;
	ForEachTownPowerStation(town->xy, [&](uint, IndustryID id) {
		const Industry *industry = Industry::Get(id);
		found = industry->Accepted()[*PeepPowerInput(industry)].waiting > 0 && _peep_world.crews.find(id)->second.output < PEEP_OUTPUT_ONE;
		return found;
	});
	return found;
}

/**
 * What the residents past @p town's founding size burned at the last power pass against what they needed, in kilograms of coal. A short crew hands out
 * a share of both rounds, so the founding residents can get coal while the others are short, and only their own round counts here.
 */
TownPower PeepTownGrowthPower(const Town *town)
{
	const TownPower power = PeepTownPower(town->index);
	const uint32_t need = GrowthPowerNeed(town, power);
	return {need, std::min(power.growth_got, need), 0, 0};
}

/**
 * The share of its need @p town is powered, in permille, as the needs loop reads it. Past its founding size it is the last pass's share for the
 * residents past that size. At its founding size only the founding residents need power, and the town grows only with coal to burn, so it reads
 * the share they got at the last pass, handed out as every town's. Under its founding size it has no value, since power sets nothing there.
 */
std::optional<uint> PeepTownPowerShare(const Town *town)
{
	if (town->cache.population < town->peep_founding) return std::nullopt;
	const TownPower power = PeepTownGrowthPower(town);
	if (power.need > 0) return static_cast<uint>(static_cast<uint64_t>(power.got) * 1000 / power.need);
	const TownPower whole = PeepTownPower(town->index);
	if (whole.need == 0) return 0;
	return static_cast<uint>(static_cast<uint64_t>(whole.got - std::min(whole.got, whole.growth_got)) * 1000 / whole.need);
}

/**
 * Whether @p town loses homes for want of power: the last pass found it past its founding size, and it is under #PEEP_LEAVE_POWER powered. A town at
 * its founding size only has growth held back by its share, so it never loses homes.
 */
bool PeepTownShedsForPower(const Town *town)
{
	if (PeepTownGrowthPower(town).need == 0) return false;
	const std::optional<uint> share = PeepTownPowerShare(town);
	return share.has_value() && *share < PEEP_LEAVE_POWER;
}

/** Whether power holds back @p town's growth and refills: past its founding size, under #PEEP_GROW_POWER powered. */
bool PeepTownWaitsForPower(const Town *town)
{
	const std::optional<uint> share = PeepTownPowerShare(town);
	return share.has_value() && *share < PEEP_GROW_POWER;
}

/**
 * The towns the industry window of @p industry lists under its Powers row, nearest first: those that wanted its coal at the last pass.
 * None for an industry that is no power station.
 */
std::optional<std::vector<PeepPowerRow>> PeepPowerRows(const Industry *industry)
{
	if (!PeepPowerInput(industry).has_value()) return std::nullopt;
	std::vector<PeepPowerRow> rows;
	auto station = _peep_world.power_stations.find(industry->index);
	if (station == _peep_world.power_stations.end()) return rows;
	for (const PeepPowerTown &town : station->second.towns) {
		rows.push_back({town.town, town.burned, PeepTownPower(town.town).need});
	}
	return rows;
}
