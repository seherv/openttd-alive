/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file towns.cpp Towns placed by the land the pass shaped (DESIGN.md Town generation). The pass scores its land for
 * each kind of place once its heights are written, and town generation founds the size pyramid from those scores:
 * cities at the best port and on the plains, towns on rivers and the coast, villages in valleys, at passes and on
 * islands.
 */

#include "../stdafx.h"
#include "towns.h"
#include "field.h"
#include "rivers.h"
#include "../core/random_func.hpp"
#include "../debug.h"
#include "../map_func.h"
#include "../settings_type.h"
#include "../town.h"
#include "../tile_map.h"
#include "../water_depth.h"
#include "../water_map.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "../safeguards.h"

using namespace worldgen;

namespace {

/** Cells between two scored sites, since a site's scores change little over a few tiles. */
constexpr int SITE_STEP = 4;
/** Tiles a site keeps off the map's edge, since a town needs 12 and its search moves it a few more. */
constexpr int EDGE_MARGIN = 20;
/** Tiles from a mouth or a pass within which a site counts as at it. */
constexpr float MOUTH_REACH = 12.0f;
constexpr float PASS_REACH = 24.0f;
/** Town counts on a 1024 map with the town count knob at low, the user's setting: [fewest, most] per tier. */
constexpr std::array<std::pair<int, int>, 3> TIER_COUNTS = {{{2, 3}, {10, 15}, {40, 60}}};
/** Residents each tier grows to at generation: [fewest, most]. */
constexpr std::array<std::pair<uint32_t, uint32_t>, 3> TIER_TARGETS = {{{15000, 25000}, {3000, 8000}, {300, 1500}}};
/** Fewest tiles between two towns of each pair of tiers, city first. */
constexpr std::array<std::array<float, 3>, 3> TIER_SPACING = {{{240, 90, 60}, {90, 64, 36}, {60, 36, 28}}};
/** Tiles from the nearest town at which a site of each tier gets the whole spread bonus, so towns spread over the map. */
constexpr std::array<float, 3> TIER_SPREAD = {400, 200, 120};

/** A scored place a town can go, with the island group or pass it belongs to, -1 for none. */
struct Site {
	uint32_t tile;
	float score;
	int16_t group;
	bool spent = false;    ///< Tried once, founded or not.
	uint8_t crowded = 0;   ///< Bit per tier a town founded so far keeps from this site by TIER_SPACING.
	float nearest = FAR_AWAY;   ///< Tiles to the nearest town founded so far.
};

struct TownPlan {
	bool planned = false;
	std::array<std::vector<Site>, static_cast<size_t>(SettlementKind::End)> sites;
	int groups = 0;
	int passes = 0;
};

TownPlan _plan;

std::vector<Site> &Sites(TownPlan &plan, SettlementKind kind)
{
	return plan.sites[static_cast<size_t>(kind)];
}

/** Box share of @p mark within @p radius of each cell. */
Grid Share(const std::vector<uint8_t> &mark, int w, int h, int radius)
{
	Grid g(w, h, 0);
	for (size_t i = 0; i < mark.size(); i++) g.v[i] = mark[i];
	return Blurred(g, radius, 1);
}

/** Tiles from each cell to the nearest of @p cells. */
Grid DistanceTo(const std::vector<uint32_t> &cells, int w, int h)
{
	Grid dist(w, h, FAR_AWAY);
	for (uint32_t i : cells) dist.v[i] = 0;
	Propagate(dist, 1.0f, std::numbers::sqrt2_v<float>);
	return dist;
}

/** Tiles from @p x, @p y to the nearest of @p points, and that point's index. */
std::pair<float, int> Nearest(const std::vector<std::pair<int, int>> &points, int x, int y)
{
	float best = FAR_AWAY;
	int at = -1;
	for (size_t p = 0; p < points.size(); p++) {
		const float dx = static_cast<float>(points[p].first - x);
		const float dy = static_cast<float>(points[p].second - y);
		const float d = std::sqrt(dx * dx + dy * dy);
		if (d >= best) continue;
		best = d;
		at = static_cast<int>(p);
	}
	return {best, at};
}

/** The pyramid's scale from the town count knob and the map's area: 1 on a 1024 map at low. */
float PyramidScale()
{
	static const float knob[] = {0.5f, 1.0f, 1.5f, 2.0f};
	if (_settings_game.difficulty.number_towns == static_cast<uint>(CUSTOM_TOWN_NUMBER_DIFFICULTY)) {
		const float low_total = 0.5f * (TIER_COUNTS[0].first + TIER_COUNTS[0].second + TIER_COUNTS[1].first + TIER_COUNTS[1].second + TIER_COUNTS[2].first + TIER_COUNTS[2].second);
		return _settings_game.game_creation.custom_town_number / low_total;
	}
	const float area = static_cast<float>(Map::Size()) / (1024.0f * 1024.0f);
	return knob[std::min<uint>(_settings_game.difficulty.number_towns, 3)] * area;
}

int TierCount(SettlementTier tier, float scale)
{
	const auto [lo, hi] = TIER_COUNTS[static_cast<size_t>(tier)];
	const int on_1024 = lo + static_cast<int>(RandomRange(hi - lo + 1));
	return static_cast<int>(std::lround(on_1024 * scale));
}

uint32_t TierTarget(SettlementTier tier)
{
	const auto [lo, hi] = TIER_TARGETS[static_cast<size_t>(tier)];
	return lo + RandomRange(hi - lo + 1);
}

/** Picks sites for one tier and founds a town at each, keeping each tier's spacing from the towns already founded. */
class Picker {
public:
	Picker(TownPlan &plan, const FoundTownNear &found) : plan(plan), found(found) {}

	/**
	 * Founds the site of @p kind, of group @p group if not -1, that keeps its spacing and is best by its score and its
	 * distance from the towns already founded.
	 * @return Whether one was founded.
	 */
	bool Take(SettlementKind kind, SettlementTier tier, int group = -1)
	{
		std::vector<Site> &sites = Sites(this->plan, kind);
		const float spread = TIER_SPREAD[static_cast<size_t>(tier)];
		const uint8_t tier_bit = 1 << static_cast<int>(tier);
		while (!this->stopped) {
			Site *best = nullptr;
			float best_value = 0;
			for (Site &site : sites) {
				if (site.spent || (site.crowded & tier_bit) != 0) continue;
				if (group >= 0 && site.group != group) continue;
				const float value = site.score + std::min(site.nearest, spread) / spread;
				if (best != nullptr && value <= best_value) continue;
				best = &site;
				best_value = value;
			}
			if (best == nullptr) return false;
			const Founding founding = this->found(TileIndex(best->tile), kind, tier);
			/* A site tried once is spent, founded or not, so the next pick moves on. */
			best->spent = true;
			this->stopped = founding.stop;
			if (founding.tile == INVALID_TILE) continue;
			this->towns.push_back({founding.tile, kind, tier, TierTarget(tier)});
			this->Founded(this->towns.back());
			return true;
		}
		return false;
	}

	/** Founds @p count towns of @p tier from @p kinds in turn, then from flat land if they run short. @return The towns founded. */
	int TakeInTurn(std::initializer_list<SettlementKind> kinds, SettlementTier tier, int count)
	{
		std::vector<SettlementKind> open(kinds);
		int taken = 0;
		for (size_t next = 0; taken < count && !open.empty();) {
			next %= open.size();
			if (this->Take(open[next], tier)) {
				taken++;
				next++;
			} else {
				open.erase(open.begin() + next);
			}
		}
		while (taken < count && this->Take(SettlementKind::Land, tier)) taken++;
		return taken;
	}

	std::vector<PlannedTown> towns;

private:
	/** Brings each site's nearest town and the tiers it is crowded for up to date with @p town. */
	void Founded(const PlannedTown &town)
	{
		const int tx = TileX(town.tile);
		const int ty = TileY(town.tile);
		/* Past the widest spread a site's value and spacing no longer change, so only a box round the town is walked. */
		const int reach = static_cast<int>(*std::ranges::max_element(TIER_SPREAD));
		for (std::vector<Site> &sites : this->plan.sites) {
			for (Site &site : sites) {
				const int sx = static_cast<int>(site.tile % Map::SizeX()) - tx;
				const int sy = static_cast<int>(site.tile / Map::SizeX()) - ty;
				if (std::abs(sx) > reach || std::abs(sy) > reach) continue;
				const float d = std::sqrt(static_cast<float>(sx * sx + sy * sy));
				site.nearest = std::min(site.nearest, d);
				for (size_t t = 0; t < TIER_SPACING.size(); t++) {
					if (d < TIER_SPACING[t][static_cast<size_t>(town.tier)]) site.crowded |= 1 << t;
				}
			}
		}
	}

	bool stopped = false;

	TownPlan &plan;
	const FoundTownNear &found;
};

} // namespace

bool HasTownPlan()
{
	return _plan.planned;
}

void ClearTownPlan()
{
	_plan = {};
}

std::string_view SettlementKindName(SettlementKind kind)
{
	static const std::string_view names[] = {"port", "plain", "river", "coast", "valley", "pass", "island", "land"};
	return names[std::min<size_t>(static_cast<size_t>(kind), std::size(names) - 1)];
}

/** Tiles round a port site searched for its water, the radius of the near sea share that makes it a coast site. */
static constexpr int PORT_COAST_REACH = 6;
/** Tiles off the shore within which a port's water counts as close in. */
static constexpr int COAST_DEPTH_REACH = 3;

/** Whether any land, shore tiles included, lies within #COAST_DEPTH_REACH tiles of the water tile at @p x, @p y. */
static bool ShoreWithin(int x, int y)
{
	for (int dy = -COAST_DEPTH_REACH; dy <= COAST_DEPTH_REACH; dy++) {
		for (int dx = -COAST_DEPTH_REACH; dx <= COAST_DEPTH_REACH; dx++) {
			const int nx = x + dx;
			const int ny = y + dy;
			if (nx < 0 || ny < 0 || nx >= static_cast<int>(Map::SizeX()) || ny >= static_cast<int>(Map::SizeY())) continue;
			const TileIndex tile = TileXY(nx, ny);
			if (IsTileType(tile, TileType::Void)) continue;
			if (!IsTileType(tile, TileType::Water) || !HasTileWaterGround(tile)) return true;
		}
	}
	return false;
}

/**
 * The deepest water within #COAST_DEPTH_REACH tiles of a shore, among the water within @p reach tiles of @p centre, in
 * decimetres. The port town's site check and its console readout share it.
 */
uint8_t CoastDepthNear(TileIndex centre, int reach)
{
	uint8_t deepest = 0;
	const int cx = TileX(centre);
	const int cy = TileY(centre);
	for (int y = std::max(0, cy - reach); y <= std::min<int>(Map::MaxY(), cy + reach); y++) {
		for (int x = std::max(0, cx - reach); x <= std::min<int>(Map::MaxX(), cx + reach); x++) {
			const TileIndex tile = TileXY(x, y);
			if (!IsTileType(tile, TileType::Water) || !HasTileWaterGround(tile)) continue;
			if (GetWaterDepth(tile) <= deepest || !ShoreWithin(x, y)) continue;
			deepest = GetWaterDepth(tile);
		}
	}
	return deepest;
}

/**
 * Founds the size pyramid from the plan: the best port and the plains' best sites as cities, towns on rivers and the
 * coast in turn, then a village on each island group and at each pass and the rest in valleys.
 * @param found Founds one town near a site.
 * @return The towns founded, cities first.
 */
std::vector<PlannedTown> FoundPlannedTowns(const FoundTownNear &found)
{
	TownPlan plan = std::move(_plan);
	_plan = {};
	const float scale = PyramidScale();
	const int cities = std::max(1, TierCount(SettlementTier::City, scale));
	const int towns = TierCount(SettlementTier::Town, scale);
	const int villages = TierCount(SettlementTier::Village, scale);

	/* Ships dock where medium water comes close in, so the port takes such a coast first and any other when none founds (DESIGN.md Water depth). */
	std::vector<Site> &ports = Sites(plan, SettlementKind::Port);
	std::vector<size_t> shallow;
	for (size_t i = 0; i < ports.size(); i++) {
		if (ports[i].spent || CoastDepthNear(TileIndex(ports[i].tile), PORT_COAST_REACH) >= WATER_DEPTH_MEDIUM) continue;
		ports[i].spent = true;
		shallow.push_back(i);
	}

	Picker picker(plan, found);
	bool port_founded = picker.Take(SettlementKind::Port, SettlementTier::City);
	for (const size_t i : shallow) ports[i].spent = false;
	if (!port_founded && !shallow.empty()) port_founded = picker.Take(SettlementKind::Port, SettlementTier::City);
	int taken = port_founded ? 1 : 0;
	picker.TakeInTurn({SettlementKind::Plain}, SettlementTier::City, cities - taken);
	picker.TakeInTurn({SettlementKind::River, SettlementKind::Coast, SettlementKind::River}, SettlementTier::Town, towns);
	taken = 0;
	for (int g = 0; g < plan.groups && taken < villages; g++) taken += picker.Take(SettlementKind::Island, SettlementTier::Village, g) ? 1 : 0;
	for (int p = 0; p < plan.passes && taken < villages; p++) taken += picker.Take(SettlementKind::Pass, SettlementTier::Village, p) ? 1 : 0;
	picker.TakeInTurn({SettlementKind::Valley}, SettlementTier::Village, villages - taken);
	return std::move(picker.towns);
}

namespace worldgen {

/**
 * Scores the land the pass wrote for each kind of place a town goes, a site every few tiles.
 * @param field The pass's field, its water and range shares final.
 * @param height Each cell's written height.
 * @param owner Each cell's island group, -1 on the mainland.
 * @param passes Each pass's saddle.
 */
void PlanTownSites(const LandField &field, const std::vector<uint8_t> &height, const std::vector<int16_t> &owner, const std::vector<std::pair<int, int>> &passes)
{
	_plan = {};
	const int w = field.w;
	const int h = field.h;
	const RiverCells rivers = PlannedRiverCells();
	std::vector<uint8_t> river(field.Size(), 0);
	for (uint32_t i : rivers.channel) river[i] = 1;
	for (uint32_t i : rivers.stream) river[i] = 1;

	/* A flat land tile has four corners at one level above the sea, and no river on any of them. */
	std::vector<uint8_t> flat(field.Size(), 0);
	std::vector<uint8_t> sea(field.Size(), 0);
	for (size_t i = 0; i < field.Size(); i++) sea[i] = field.water[i] == Water::Sea;
	for (int y = 0; y + 1 < h; y++) {
		for (int x = 0; x + 1 < w; x++) {
			const size_t i = static_cast<size_t>(y) * w + x;
			const size_t corners[] = {i, i + 1, i + w, i + w + 1};
			const bool level = std::ranges::all_of(corners, [&](size_t c) { return height[c] == height[i] && field.water[c] == Water::Land && river[c] == 0; });
			flat[i] = level && height[i] > 0;
		}
	}
	const Grid flat_near = Share(flat, w, h, 5);
	const Grid flat_wide = Share(flat, w, h, 14);
	std::vector<uint8_t>().swap(flat);
	const Grid sea_near = Share(sea, w, h, 6);
	const Grid sea_wide = Share(sea, w, h, 24);
	std::vector<uint8_t>().swap(sea);
	std::vector<uint8_t>().swap(river);
	const Grid river_dist = DistanceTo(rivers.channel, w, h);
	const Grid stream_dist = DistanceTo(rivers.stream, w, h);
	std::vector<std::pair<int, int>> mouths;
	for (uint32_t m : rivers.mouths) mouths.emplace_back(m % w, m / w);

	int groups = 0;
	for (int16_t g : owner) groups = std::max(groups, g + 1);
	_plan.groups = groups;
	_plan.passes = static_cast<int>(passes.size());

	const auto add = [&](SettlementKind kind, uint32_t tile, float score, int group = -1) {
		Sites(_plan, kind).push_back({tile, score, static_cast<int16_t>(group)});
	};
	for (int y = EDGE_MARGIN; y < h - EDGE_MARGIN; y += SITE_STEP) {
		for (int x = EDGE_MARGIN; x < w - EDGE_MARGIN; x += SITE_STEP) {
			const size_t i = static_cast<size_t>(y) * w + x;
			if (field.water[i] != Water::Land || height[i] == 0) continue;
			const float close_by = flat_near.v[i];
			const float wide = flat_wide.v[i];
			const float bay = sea_near.v[i] - sea_wide.v[i];
			const float mass = field.mass.v[i];
			const uint32_t tile = static_cast<uint32_t>(i);

			if (owner[i] >= 0) {
				if (close_by >= 0.3f && sea_near.v[i] >= 0.04f) add(SettlementKind::Island, tile, close_by + sea_near.v[i], owner[i]);
				continue;
			}
			if (close_by >= 0.5f) add(SettlementKind::Land, tile, close_by);
			const bool coast = sea_near.v[i] >= 0.04f;
			if (coast && close_by >= 0.4f) {
				/* A bay's head sees more sea close by than far out, a headland the other way round. */
				const bool mouth = Nearest(mouths, x, y).first <= MOUTH_REACH;
				/* The port grows to a city, so it needs flat land behind its waterfront. */
				if (wide >= 0.5f) add(SettlementKind::Port, tile, close_by + wide + 1.5f * bay + (mouth ? 0.4f : 0.0f));
				add(SettlementKind::Coast, tile, close_by + bay);
			}
			if (!coast && mass < 0.02f && wide >= 0.6f) {
				add(SettlementKind::Plain, tile, wide + (river_dist.v[i] <= 16 ? 0.3f : 0.0f));
			}
			if (!coast && mass < 0.25f && close_by >= 0.45f && river_dist.v[i] >= 1 && river_dist.v[i] <= 5) {
				add(SettlementKind::River, tile, close_by + 0.3f * wide);
			}
			const bool hills = mass >= 0.05f || height[i] >= 6;
			if (hills && close_by >= 0.2f && (stream_dist.v[i] <= 6 || river_dist.v[i] <= 8)) {
				add(SettlementKind::Valley, tile, close_by + 0.5f * std::min(mass, 1.0f));
			}
			const auto [pass_dist, pass] = Nearest(passes, x, y);
			if (pass >= 0 && pass_dist <= PASS_REACH && close_by >= 0.15f) {
				add(SettlementKind::Pass, tile, close_by + 1.0f - pass_dist / PASS_REACH, pass);
			}
		}
	}
	for (std::vector<Site> &sites : _plan.sites) {
		std::ranges::stable_sort(sites, std::greater{}, &Site::score);
	}
	_plan.planned = true;
	Debug(map, 1, "Land pass town sites: {} port, {} plain, {} river, {} coast, {} valley, {} pass, {} island, {} land",
			_plan.sites[0].size(), _plan.sites[1].size(), _plan.sites[2].size(), _plan.sites[3].size(),
			_plan.sites[4].size(), _plan.sites[5].size(), _plan.sites[6].size(), _plan.sites[7].size());
}

} // namespace worldgen
