/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file islands.cpp The land pass's island groups (DESIGN.md World generation): a main island with a hill and lowland
 * for a town and its industries, islets round it, and open water wider than any bridge to the mainland and between
 * groups, so only ships and planes reach them.
 */

#include "../stdafx.h"
#include "islands.h"
#include "land_pass.h"
#include "../core/random_func.hpp"
#include "../settings_type.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "../safeguards.h"

namespace worldgen {

namespace {

/** Fewest cells across a main island's mean radius, so it holds a town and two industries. */
constexpr float MIN_RADIUS = 30.0f;
constexpr float MAX_RADIUS = 60.0f;
/** Fewest land cells a group keeps, so it holds a town and two industries. A smaller one is laid again. */
constexpr int LAND_FLOOR = 4000;
/** Rounds of tries a group gets, each ending in a shrink, since growing past the floor can undo every shrink. */
constexpr int PLACE_ROUNDS = 8;
/** Cells of sea between a group and the map edge it lies along. */
constexpr float EDGE_MARGIN = 10.0f;
/** Cells over which two lobes' outlines blend. */
constexpr float BLEND = 8.0f;
/** Cells the shore noise moves the outline in and out, at most twice this. */
constexpr float SHORE_NOISE = 3.0f;

/** A lobe of @p radius at @p x, @p y with shore waves up to @p waviness and capes up to @p capes of its radius. */
IslandLobe MakeLobe(float x, float y, float radius, float max_stretch, float waviness, float capes)
{
	IslandLobe lobe{};
	lobe.x = x;
	lobe.y = y;
	lobe.radius = radius;
	lobe.axis = RandomBetween(0, std::numbers::pi_v<float>);
	lobe.stretch = RandomBetween(1.0f, max_stretch);
	for (size_t i = 0; i < lobe.amp.size(); i++) {
		lobe.amp[i] = RandomBetween(0, waviness) / (i + 2);
		lobe.phase[i] = RandomBetween(0, 2 * std::numbers::pi_v<float>);
	}
	/* Bays come more often than headlands, since a lobe's outline already bulges. */
	for (size_t i = 0; i < lobe.cape.size(); i++) {
		lobe.cape[i] = RandomBetween(-capes, capes * 0.8f);
		lobe.cape_at[i] = RandomBetween(-std::numbers::pi_v<float>, std::numbers::pi_v<float>);
		lobe.cape_width[i] = RandomBetween(0.18f, 0.45f);
	}
	return lobe;
}

/**
 * An island of mean @p radius at the origin, with a stretched main lobe. A main island also gets up to two more lobes
 * off its side and an off-centre hill of @p hill_height levels that runs along an axis and has a lower second summit.
 */
Island MakeIsland(float radius, float hill_height)
{
	Island island{};
	island.radius = radius;
	const bool main = hill_height > 0;
	island.lobes.push_back(MakeLobe(0, 0, radius, main ? 1.45f : 1.7f, main ? 0.35f : 0.3f, main ? 0.28f : 0.15f));
	const int extra = main ? static_cast<int>(RandomRange(3)) : 0;
	for (int i = 0; i < extra; i++) {
		const float angle = RandomBetween(0, 2 * std::numbers::pi_v<float>);
		const float out = radius * RandomBetween(0.55f, 0.85f);
		island.lobes.push_back(MakeLobe(std::cos(angle) * out, std::sin(angle) * out, radius * RandomBetween(0.4f, 0.65f), 1.5f, 0.3f, 0.2f));
	}
	for (size_t i = 0; i < island.wave_x.size(); i++) {
		const float angle = RandomBetween(0, 2 * std::numbers::pi_v<float>);
		const float cycles = 1.0f / RandomBetween(14.0f, 34.0f);
		island.wave_x[i] = std::cos(angle) * cycles;
		island.wave_y[i] = std::sin(angle) * cycles;
		island.wave_phase[i] = RandomBetween(0, 2 * std::numbers::pi_v<float>);
	}
	island.hill_height = hill_height;
	if (!main) return island;

	const float angle = RandomBetween(0, 2 * std::numbers::pi_v<float>);
	const float off = radius * RandomBetween(0.2f, 0.4f);
	island.hill_x = std::cos(angle) * off;
	island.hill_y = std::sin(angle) * off;
	island.hill_radius = radius * RandomBetween(0.3f, 0.42f);
	island.hill_axis = RandomBetween(0, std::numbers::pi_v<float>);
	island.hill_stretch = RandomBetween(1.3f, 1.9f);
	island.hill_second = island.hill_radius * island.hill_stretch * RandomBetween(0.7f, 1.0f) * (RandomRange(2) == 0 ? -1.0f : 1.0f);
	return island;
}

/** A main island of @p radius at the origin with 2 to 4 islets round it. */
IslandGroup MakeGroup(float radius, float peak)
{
	IslandGroup group{};
	group.islands.push_back(MakeIsland(radius, std::max(2.0f, peak * 0.35f)));
	group.reach = group.islands[0].MaxRadius();
	const int islets = 2 + static_cast<int>(RandomRange(3));
	for (int i = 0; i < islets; i++) {
		const float angle = RandomBetween(0, 2 * std::numbers::pi_v<float>);
		const float dx = std::cos(angle);
		const float dy = std::sin(angle);
		Island islet = MakeIsland(RandomBetween(4, 10), 0);
		const float out = group.islands[0].ShoreAlong(dx, dy) + RandomBetween(6, 18) + islet.MaxRadius();
		islet.x = dx * out;
		islet.y = dy * out;
		group.reach = std::max(group.reach, out + islet.MaxRadius());
		group.islands.push_back(islet);
	}
	return group;
}

/** Land cells of @p group where it lies, by the same outline the islands stage raises. */
int GroupLand(const IslandGroup &group)
{
	int cells = 0;
	for (const Island &island : group.islands) {
		const int reach = static_cast<int>(island.MaxRadius()) + 1;
		for (int dy = -reach; dy <= reach; dy++) {
			for (int dx = -reach; dx <= reach; dx++) {
				if (island.Inland(island.x + dx, island.y + dy) > 0) cells++;
			}
		}
	}
	return cells;
}

void MoveGroup(IslandGroup &group, float x, float y)
{
	group.x = x;
	group.y = y;
	for (Island &island : group.islands) {
		island.x += x;
		island.y += y;
		island.hill_x += x;
		island.hill_y += y;
	}
}

/** Groups for the knob, scaled by map area from the counts on a 1024 map, at least one unless the knob says none. */
int GroupCount(int w, int h)
{
	static const int lowest[] = {0, 1, 2, 4};
	static const int highest[] = {0, 1, 3, 5};
	const uint8_t knob = std::min<uint8_t>(_settings_game.game_creation.island_groups, IG_MANY);
	if (knob == IG_NONE) return 0;

	const int on_1024 = lowest[knob] + static_cast<int>(RandomRange(highest[knob] - lowest[knob] + 1));
	return ScaledCount(static_cast<float>(on_1024), w, h);
}

} // namespace

/** Cells inside the lobe's shore at @p dx, @p dy from its centre, in its stretched frame, below 0 outside. */
float IslandLobe::Inland(float dx, float dy) const
{
	const float c = std::cos(this->axis);
	const float s = std::sin(this->axis);
	const float u = (dx * c + dy * s) / this->stretch;
	const float v = (dy * c - dx * s) * this->stretch;
	const float angle = std::atan2(v, u);
	float wave = 1.0f;
	for (size_t i = 0; i < this->amp.size(); i++) wave += this->amp[i] * std::cos((i + 2) * angle + this->phase[i]);
	for (size_t i = 0; i < this->cape.size(); i++) {
		const float off = std::remainder(angle - this->cape_at[i], 2 * std::numbers::pi_v<float>) / this->cape_width[i];
		wave += this->cape[i] * std::exp(-off * off);
	}
	return this->radius * wave - std::hypot(u, v);
}

/** Farthest shore from the island's centre, with @p slack cells added to the lobe's inland value. */
float IslandLobe::Reach(float slack) const
{
	/* Every wave and headland can peak at one angle. The stretched frame scales what is added along the long axis. */
	float wave = 1.0f;
	for (float a : this->amp) wave += std::abs(a);
	for (float c : this->cape) wave += std::max(0.0f, c);
	return std::hypot(this->x, this->y) + (this->radius * wave + slack) * this->stretch;
}

/** Smooth noise of -2 to 2 at cell @p x, @p y, from the island's plane waves. */
float Island::Noise(float x, float y) const
{
	float sum = 0;
	for (size_t i = 0; i < this->wave_x.size(); i++) {
		sum += std::cos(2 * std::numbers::pi_v<float> * (this->wave_x[i] * x + this->wave_y[i] * y) + this->wave_phase[i]);
	}
	return sum / 2.0f;
}

/** Cells from cell @p x, @p y to the island's shore, below 0 off the island. The lobes blend so no notch shows where they meet. */
float Island::Inland(float x, float y) const
{
	const float dx = x - this->x;
	const float dy = y - this->y;
	float inland = this->lobes[0].Inland(dx - this->lobes[0].x, dy - this->lobes[0].y);
	for (size_t i = 1; i < this->lobes.size(); i++) {
		const float other = this->lobes[i].Inland(dx - this->lobes[i].x, dy - this->lobes[i].y);
		inland = (inland + other + std::sqrt((inland - other) * (inland - other) + BLEND * BLEND)) / 2;
	}
	return inland + SHORE_NOISE * this->Noise(x, y);
}

/** Cells from the centre to the shore heading @p dx, @p dy, a unit vector. */
float Island::ShoreAlong(float dx, float dy) const
{
	const float most = this->MaxRadius();
	float out = 0;
	while (out < most && this->Inland(this->x + dx * (out + 1), this->y + dy * (out + 1)) > 0) out++;
	return out;
}

float Island::MaxRadius() const
{
	float reach = 0;
	/* The blend raises the inland value by at most half its width, and the noise by twice its size. */
	for (const IslandLobe &lobe : this->lobes) reach = std::max(reach, lobe.Reach(BLEND / 2 + 2 * SHORE_NOISE));
	return reach;
}

int IslandGap()
{
	return _settings_game.construction.max_bridge_length + 4;
}

/**
 * Places each group in the sea along one of @p sides, apart from the others by more than a bridge spans. A group below
 * the land floor is laid again a little bigger. One that fits nowhere shrinks, down to the smallest main island, and is
 * left out after that.
 */
IslandPlan PlanIslands(const LandField &field, const std::vector<Side> &sides)
{
	IslandPlan plan;
	plan.wanted = GroupCount(field.w, field.h);
	if (sides.empty()) return plan;

	const float gap = static_cast<float>(IslandGap());
	for (int g = 0; g < plan.wanted; g++) {
		float radius = RandomBetween(MIN_RADIUS, MAX_RADIUS);
		bool placed = false;
		for (int round = 0; round < PLACE_ROUNDS && !placed && radius >= MIN_RADIUS; round++) {
			for (int attempt = 0; attempt < 48 && !placed; attempt++) {
				IslandGroup group = MakeGroup(radius, field.peak);
				const Side side = sides[RandomRange(static_cast<uint32_t>(sides.size()))];
				const float across = (side == Side::XLow || side == Side::XHigh) ? field.w : field.h;
				const float depth = group.reach + EDGE_MARGIN + RandomBetween(0, 16);
				/* The water round a group must leave most of the map's width to the mainland. */
				if (depth + group.reach + gap * 1.2f > across * 0.45f) continue;
				const float lo = group.reach + EDGE_MARGIN;
				const float hi = SideLength(side, field.w, field.h) - group.reach - EDGE_MARGIN;
				if (hi <= lo) continue;

				const auto [x, y] = SidePoint(side, field.w, field.h, depth, RandomBetween(lo, hi));
				const bool crowded = std::ranges::any_of(plan.groups, [&](const IslandGroup &other) {
					return std::hypot(other.x - x, other.y - y) < other.reach + group.reach + gap + 4;
				});
				if (crowded) continue;
				MoveGroup(group, x, y);
				/* Counted where it lies, since the shore's noise reads the map's own cells. */
				if (GroupLand(group) < LAND_FLOOR) {
					/* Shrinking only loses land, so a group short of the floor tries again bigger. */
					radius = std::min(MAX_RADIUS, radius * 1.1f);
					plan.relaid++;
					continue;
				}
				group.side = side;
				plan.groups.push_back(std::move(group));
				placed = true;
			}
			radius *= 0.85f;
		}
	}
	return plan;
}

/** Calls @p visit on each inner cell inside an island, with the cells from there to its shore. */
void VisitIslandCells(const std::vector<IslandGroup> &groups, int w, int h, const std::function<void(int x, int y, size_t group, const Island &island, float inland)> &visit)
{
	for (size_t g = 0; g < groups.size(); g++) {
		for (const Island &island : groups[g].islands) {
			const float reach = island.MaxRadius() + 1;
			const int x0 = std::max(1, static_cast<int>(island.x - reach));
			const int y0 = std::max(1, static_cast<int>(island.y - reach));
			const int x1 = std::min(w - 2, static_cast<int>(island.x + reach));
			const int y1 = std::min(h - 2, static_cast<int>(island.y + reach));
			for (int y = y0; y <= y1; y++) {
				for (int x = x0; x <= x1; x++) {
					const float inland = island.Inland(static_cast<float>(x), static_cast<float>(y));
					if (inland > 0) visit(x, y, g, island, inland);
				}
			}
		}
	}
}

/**
 * Raises each island from the sea: lowland at levels 1 to 3 round the main island's off-centre hill, islets a level or
 * two high.
 * @return Each cell's group, -1 off every island.
 */
std::vector<int16_t> RaiseIslands(LandField &field, const std::vector<IslandGroup> &groups, const Grid &meander)
{
	std::vector<int16_t> owner(field.Size(), -1);
	VisitIslandCells(groups, field.w, field.h, [&](int x, int y, size_t group, const Island &island, float inland) {
		const size_t i = static_cast<size_t>(y) * field.w + x;
		float height;
		if (island.hill_height > 0) {
			const float c = std::cos(island.hill_axis);
			const float s = std::sin(island.hill_axis);
			const float u = (x - island.hill_x) * c + (y - island.hill_y) * s;
			const float v = (y - island.hill_y) * c - (x - island.hill_x) * s;
			const float long_axis = island.hill_radius * island.hill_stretch;
			const float short_axis = island.hill_radius / std::sqrt(island.hill_stretch);
			const float main_top = std::exp(-(u * u / (long_axis * long_axis) + v * v / (short_axis * short_axis)));
			const float su = (u - island.hill_second) / island.hill_radius;
			const float sv = v / (island.hill_radius * 0.7f);
			const float second_top = 0.55f * std::exp(-(su * su + sv * sv));
			/* Noise sampled at shifted cells, so the hill's rings and the lowland's step widths wobble on a pattern the coast does not share. */
			const float knobs = 1.0f + 0.35f * island.Noise(y + 37.0f, x - 11.0f);
			const float hill = island.hill_height * std::max(main_top, second_top) * knobs;
			const float ramp = 14.0f + 6.0f * island.Noise(x + 53.0f, y - 29.0f);
			height = 1 + 2 * SmoothStep(0, ramp, inland) + (hill + 0.8f * meander.v[i]) * SmoothStep(0, 8, inland);
		} else {
			height = 1 + SmoothStep(0, 4, inland) + 0.4f * meander.v[i];
		}
		height = std::max(1.0f, height);
		if (owner[i] >= 0) height = std::max(height, field.land.v[i]);
		owner[i] = static_cast<int16_t>(group);
		field.water[i] = Water::Land;
		field.tgp.v[i] = height;
		field.land.v[i] = height;
	});
	return owner;
}

/**
 * Counts the bridges that can join two groups or a group to the mainland: runs of water along a row or column no
 * longer than the longest bridge, between land tiles of different owners.
 * @param field The field the heights belong to.
 * @param owner Each cell's group, -1 on the mainland.
 * @param height Each cell's written height.
 * @return The runs found, 0 when every group lies out of bridge reach.
 */
int CountIslandBridges(const LandField &field, const std::vector<int16_t> &owner, const std::vector<uint8_t> &height)
{
	const int longest = _settings_game.construction.max_bridge_length;
	const int w = field.w;
	const auto corners = [&](int x, int y) {
		const size_t i = static_cast<size_t>(y) * w + x;
		return std::array<size_t, 4>{i, i + 1, i + w, i + w + 1};
	};
	const auto is_water = [&](int x, int y) {
		return std::ranges::all_of(corners(x, y), [&](size_t c) { return height[c] == 0; });
	};
	const auto owner_of = [&](int x, int y) {
		int16_t best = -1;
		for (size_t c : corners(x, y)) best = std::max(best, owner[c]);
		return best;
	};

	int found = 0;
	const auto scan = [&](int lines, int length, auto tile_at) {
		for (int line = 0; line < lines; line++) {
			int last = -1;
			int16_t last_owner = -1;
			for (int along = 0; along < length; along++) {
				const auto [x, y] = tile_at(line, along);
				if (is_water(x, y)) continue;
				const int16_t here = owner_of(x, y);
				if (last >= 0 && here != last_owner && along - last - 1 <= longest) found++;
				last = along;
				last_owner = here;
			}
		}
	};
	scan(field.h - 1, field.w - 1, [](int line, int along) { return std::pair{along, line}; });
	scan(field.w - 1, field.h - 1, [](int line, int along) { return std::pair{line, along}; });
	return found;
}

} // namespace worldgen
