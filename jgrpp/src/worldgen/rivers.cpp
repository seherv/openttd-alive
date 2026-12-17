/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file rivers.cpp The land pass's rivers stage (DESIGN.md World generation). Along each valley tree's longest path a
 * main river runs at sea level from the mouth to the range foot, 2 to 4 tiles wide in a flat floodplain, so ships sail
 * it with no lock, and narrows to 2 tiles at a few fords. Every other valley path holds a stream one tile wide, which
 * climbs a level only on a straight tile. The stage pins the corner heights these need, and places the water once the
 * map's own water exists.
 */

#include "../stdafx.h"
#include "rivers.h"
#include "land_pass.h"
#include "../clear_map.h"
#include "../core/random_func.hpp"
#include "../debug.h"
#include "../landscape.h"
#include "../map_func.h"
#include "../settings_type.h"
#include "../slope_func.h"
#include "../tile_map.h"
#include "../tile_map_extra.h"
#include "../water_map.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>

#include "../safeguards.h"

namespace worldgen {

namespace {

/** Range share past which a main river gives way to a stream, at the range's foot. */
constexpr float RANGE_FOOT = 0.05f;
/** Fewest land tiles of a main river's wide part, below which its tree holds only streams. */
constexpr size_t MIN_WIDE = 40;
/** Tiles along a main river between two fords. */
constexpr float FORD_SPACING = 150.0f;
/** Trunk points each side of a ford's centre that narrow to its width. */
constexpr int FORD_HALF = 3;
constexpr int FORD_WIDTH = 2;
/** Levels a stream can lag below the land before it ends, so it never sinks a gorge. */
constexpr int MAX_LAG = 4;
/** Levels a main river's banks climb per tile past its floodplain, over the shoulder's width. */
constexpr float SHOULDER_SLOPE = 0.25f;
constexpr float SHOULDER_WIDTH = 12.0f;
/** Levels the valley side climbs per tile past the shoulder, steep enough to leave the ranges their height. */
constexpr float SIDE_SLOPE = 0.75f;

/** A main river the log reports and the placement checks a ship can sail. */
struct MainRiver {
	uint32_t mouth;
	uint32_t head;
	size_t wide;      ///< Land tiles from the mouth to the range foot.
	int narrowest;    ///< Fewest tiles across outside the fords.
	int fords;
	bool tributary;   ///< The mouth joins another main river.
	std::vector<uint32_t> course; ///< The wide part's land tiles from the mouth up.
};

/** What the stage leaves for the placement after the map's own water exists. */
struct RiverPlan {
	bool planned = false;
	std::vector<Water> water;        ///< The sea stage's water per cell.
	std::vector<uint32_t> channel;   ///< Tiles flat at level 0.
	std::vector<uint32_t> stream;
	std::vector<MainRiver> rivers;
};

RiverPlan _plan;

/** One main river: its trunk from the mouth up, the wide part's end, and its fords. */
struct Trunk {
	std::vector<int32_t> cells;
	size_t wide_end;
	std::vector<size_t> fords;
	bool tributary = false; ///< Its first cell joins another main river rather than the sea.
};

/** The corners of edge @p dx, @p dy of tile @p x, @p y. */
std::array<std::pair<int, int>, 2> EdgeCorners(int x, int y, int dx, int dy)
{
	if (dx > 0) return {{{x + 1, y}, {x + 1, y + 1}}};
	if (dx < 0) return {{{x, y}, {x, y + 1}}};
	if (dy > 0) return {{{x, y + 1}, {x + 1, y + 1}}};
	return {{{x, y}, {x + 1, y}}};
}

class Planner {
public:
	Planner(LandField &field, const Valleys &valleys, Grid &pin) : field(field), valleys(valleys), pin(pin),
			up_len(field.Size(), -1), first_child(field.Size(), -1), next_sibling(field.Size(), -1), channel(field.Size(), 0),
			ranged(field.Size(), 0) {}

	RiverReport Run();

private:
	LandField &field;
	const Valleys &valleys;
	Grid &pin;
	std::vector<int32_t> up_len;       ///< Longest run of valley path above each path cell, -1 off every path.
	std::vector<int32_t> first_child;
	std::vector<int32_t> next_sibling;
	std::vector<uint8_t> channel;
	std::vector<uint8_t> ranged;       ///< Path cells below a range's valley head, where a tree's main river can start.

	bool InnerTile(int x, int y) const { return x >= 1 && y >= 1 && x <= this->field.w - 2 && y <= this->field.h - 2; }

	/** Whether inner tile @p i has a land corner, so a channel there must pin it to reach the water beside. */
	bool TouchesLand(size_t i) const
	{
		const size_t w = this->field.w;
		return std::ranges::any_of(std::array<size_t, 4>{i, i + 1, i + w, i + w + 1}, [&](size_t c) { return this->field.water[c] == Water::Land; });
	}

	void PinCell(int x, int y, float level)
	{
		const size_t i = static_cast<size_t>(y) * this->field.w + x;
		if (this->field.water[i] != Water::Land) return;
		this->pin.v[i] = std::min(this->pin.v[i], level);
		this->field.land.v[i] = this->pin.v[i];
	}

	void PinTile(int x, int y, float level)
	{
		for (int dy = 0; dy <= 1; dy++) {
			for (int dx = 0; dx <= 1; dx++) this->PinCell(x + dx, y + dy, level);
		}
	}

	void LinkPaths();
	std::vector<Trunk> FindTrunks();
	void AddPlainsRivers(std::vector<Trunk> &trunks);
	size_t WideEnd(const Trunk &trunk, size_t &land) const;
	void PickFords(Trunk &trunk, int width);
	void Stamp(int x, int y, int width);
	int Floodplain();
	int EdgeLevel(int x, int y, int dx, int dy) const;
	int TargetLevel(int x, int y, int down_dx, int down_dy, int edge) const;
	int LayStreams();
	int CrossWidth(int x, int y) const;
};

/** Measures each valley path's length above each cell, and links each path cell to the cells draining into it. */
void Planner::LinkPaths()
{
	const std::vector<int32_t> &parent = this->valleys.parent;
	const auto is_plains = [&](int32_t source) {
		return std::ranges::find(this->valleys.wide_heads, source) != this->valleys.wide_heads.end() ||
				std::ranges::find(this->valleys.stream_heads, source) != this->valleys.stream_heads.end();
	};
	for (int32_t source : this->valleys.sources) {
		if (is_plains(source)) continue;
		for (int32_t at = source; at >= 0 && this->field.water[at] != Water::Sea && this->ranged[at] == 0; at = parent[at]) this->ranged[at] = 1;
	}
	for (int32_t source : this->valleys.sources) {
		int steps = 0;
		for (int32_t at = source; at >= 0 && this->field.water[at] != Water::Sea; at = parent[at], steps++) {
			/* A longer run already passed here, and set every cell below. */
			if (this->up_len[at] >= steps) break;
			this->up_len[at] = steps;
		}
	}
	for (size_t i = 0; i < this->up_len.size(); i++) {
		if (this->up_len[i] < 0) continue;
		const int32_t p = parent[i];
		if (p < 0 || this->field.water[p] == Water::Sea) continue;
		this->next_sibling[i] = this->first_child[p];
		this->first_child[p] = static_cast<int32_t>(i);
	}
}

/**
 * Each mouth's longest path up its tree, kept as a main river when the tree drains a range and its wide part is long
 * enough. A tree of plains streams alone stays streams.
 */
std::vector<Trunk> Planner::FindTrunks()
{
	std::vector<Trunk> trunks;
	const std::vector<int32_t> &parent = this->valleys.parent;
	for (size_t i = 0; i < this->up_len.size(); i++) {
		if (this->up_len[i] < 0 || parent[i] < 0 || this->field.water[parent[i]] != Water::Sea || this->ranged[i] == 0) continue;
		Trunk trunk;
		for (int32_t at = static_cast<int32_t>(i); at >= 0;) {
			trunk.cells.push_back(at);
			int32_t best = -1;
			for (int32_t c = this->first_child[at]; c >= 0; c = this->next_sibling[c]) {
				/* A range's valley holds the river, though a longer branch from a plains head joins it. */
				if (best < 0 || std::pair{this->ranged[c], this->up_len[c]} > std::pair{this->ranged[best], this->up_len[best]}) best = c;
			}
			at = best;
		}
		size_t land = 0;
		trunk.wide_end = this->WideEnd(trunk, land);
		if (land < MIN_WIDE) continue;
		trunks.push_back(std::move(trunk));
	}
	return trunks;
}

/** Where @p trunk's wide part ends, at the foot of a range. @param[out] land Land cells below there. */
size_t Planner::WideEnd(const Trunk &trunk, size_t &land) const
{
	size_t end = 0;
	land = 0;
	while (end < trunk.cells.size() && this->field.mass.v[trunk.cells[end]] < RANGE_FOOT) {
		if (this->field.water[trunk.cells[end]] == Water::Land) land++;
		end++;
	}
	return end;
}

/**
 * Widens each plains head's valley into a main river down to where it meets one, or to its own mouth, so a plain far
 * from the ranges gets a river a ship sails even where a range's river is its tree's longest path.
 */
void Planner::AddPlainsRivers(std::vector<Trunk> &trunks)
{
	std::vector<uint8_t> wide(this->field.Size(), 0);
	for (const Trunk &trunk : trunks) {
		for (size_t k = 0; k < trunk.wide_end; k++) wide[trunk.cells[k]] = 1;
	}
	const std::vector<int32_t> &parent = this->valleys.parent;
	for (int32_t head : this->valleys.wide_heads) {
		if (wide[head] != 0) continue;
		std::vector<int32_t> down;
		int32_t at = head;
		while (at >= 0 && this->field.water[at] != Water::Sea && wide[at] == 0) {
			down.push_back(at);
			at = parent[at];
		}
		/* A walk that stops short of the sea and of every main river ended where a valley path did. */
		if (at < 0) continue;
		Trunk trunk;
		trunk.cells.assign(down.rbegin(), down.rend());
		trunk.tributary = this->field.water[at] != Water::Sea;
		size_t land = 0;
		trunk.wide_end = this->WideEnd(trunk, land);
		if (land < MIN_WIDE) continue;
		for (size_t k = 0; k < trunk.wide_end; k++) wide[trunk.cells[k]] = 1;
		trunks.push_back(std::move(trunk));
	}
}

/** Fords about every FORD_SPACING tiles, on straight stretches of land away from the mouth and from side valleys. */
void Planner::PickFords(Trunk &trunk, int width)
{
	if (width <= FORD_WIDTH) return;
	const int w = this->field.w;
	const auto children = [&](int32_t cell) {
		int count = 0;
		for (int32_t c = this->first_child[cell]; c >= 0; c = this->next_sibling[c]) count++;
		return count;
	};
	const size_t end = trunk.wide_end;
	float next_at = 30.0f + FORD_SPACING * RandomBetween(0.5f, 1.0f);
	for (size_t k = 30; k + 10 < end; k++) {
		if (k < next_at) continue;
		const int32_t back = trunk.cells[k - 4];
		const int32_t ahead = trunk.cells[k + 4];
		const int run = std::max(std::abs(ahead % w - back % w), std::abs(ahead / w - back / w));
		if (run < 7) continue;
		bool clear = true;
		for (size_t j = k - 10; j <= k + 10 && clear; j++) {
			if (children(trunk.cells[j]) > 1) clear = false;
		}
		for (size_t j = k - FORD_HALF; j <= k + FORD_HALF && clear; j++) {
			if (this->field.water[trunk.cells[j]] != Water::Land) clear = false;
		}
		if (!clear) continue;
		trunk.fords.push_back(k);
		next_at = k + FORD_SPACING * RandomBetween(0.7f, 1.3f);
	}
}

/**
 * Marks the channel tiles round trunk tile @p x, @p y: a disk @p width tiles across, centred on the tile for an odd
 * width and on its south corner for an even one, so a straight run is exactly @p width tiles wide.
 */
void Planner::Stamp(int x, int y, int width)
{
	const bool odd = width % 2 == 1;
	const float cx = odd ? x + 0.5f : x + 1.0f;
	const float cy = odd ? y + 0.5f : y + 1.0f;
	const float radius = width / 2.0f - 0.25f;
	const int reach = width / 2 + 1;
	for (int ty = y - reach; ty <= y + reach; ty++) {
		for (int tx = x - reach; tx <= x + reach; tx++) {
			if (!this->InnerTile(tx, ty)) continue;
			const float dx = tx + 0.5f - cx;
			const float dy = ty + 0.5f - cy;
			if (dx * dx + dy * dy > radius * radius) continue;
			const size_t i = static_cast<size_t>(ty) * this->field.w + tx;
			if (!this->TouchesLand(i)) continue;
			this->channel[i] = 1;
		}
	}
}

/**
 * Pins the channel's corners at level 0 and a flat floodplain at level 1 each side, past a one-tile bank, then pulls
 * the land beyond down to it over a gentle shoulder.
 * @return Floodplain tiles each side.
 */
int Planner::Floodplain()
{
	const int w = this->field.w;
	const int h = this->field.h;
	Grid dist(w, h, FAR_AWAY);
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			if (this->channel[static_cast<size_t>(y) * w + x] == 0) continue;
			this->PinTile(x, y, 0);
			dist.at(x, y) = 0;
		}
	}
	Propagate(dist, 1.0f, std::numbers::sqrt2_v<float>);

	const int flat = 2 + static_cast<int>(RandomRange(2));
	const float edge = flat + 1.0f;
	for (int y = 1; y < h - 1; y++) {
		for (int x = 1; x < w - 1; x++) {
			const float d = dist.at(x, y);
			if (d <= 0 || d > edge) continue;
			if (this->field.water[static_cast<size_t>(y) * w + x] != Water::Land) continue;
			this->PinTile(x, y, 1);
		}
	}
	for (size_t i = 0; i < dist.v.size(); i++) {
		if (dist.v[i] <= edge || this->field.water[i] != Water::Land || this->pin.v[i] != FAR_AWAY) continue;
		const float out = dist.v[i] - edge;
		const float cap = 1.0f + SHOULDER_SLOPE * std::min(out, SHOULDER_WIDTH) + SIDE_SLOPE * std::max(0.0f, out - SHOULDER_WIDTH);
		const float above = this->field.land.v[i] - cap;
		if (above <= 0) continue;
		/* On a range's flank the cut gives way, so a river's head leaves no smooth cone in the mountain. */
		const float keep = SmoothStep(0.2f, 0.7f, this->field.mass.v[i]);
		this->field.land.v[i] = cap + above * keep;
	}
	return flat;
}

/** Lowest level among the corners of edge @p dx, @p dy of tile @p x, @p y. */
int Planner::EdgeLevel(int x, int y, int dx, int dy) const
{
	int lowest = INT32_MAX;
	for (const auto &[cx, cy] : EdgeCorners(x, y, dx, dy)) lowest = std::min(lowest, static_cast<int>(std::lround(this->field.land.at(cx, cy))));
	return lowest;
}

/**
 * The highest level a stream on tile @p x, @p y can sit at: no corner of the tile lies below it, and no corner round
 * the tile lies two below it, so map smoothing never lowers the stream's corners.
 * @param x Tile x.
 * @param y Tile y.
 * @param down_dx Step x to the tile downstream.
 * @param down_dy Step y to the tile downstream.
 * @param edge Level of the downstream edge's corners before the stream below pinned them.
 * @return The stream's highest level on this tile.
 */
int Planner::TargetLevel(int x, int y, int down_dx, int down_dy, int edge) const
{
	const auto downstream = EdgeCorners(x, y, down_dx, down_dy);
	int lowest = edge;
	for (int cy = y - 1; cy <= y + 2; cy++) {
		for (int cx = x - 1; cx <= x + 2; cx++) {
			if (!this->field.Inside(cx, cy)) continue;
			if (std::ranges::find(downstream, std::pair{cx, cy}) != downstream.end()) continue;
			const int level = static_cast<int>(std::lround(this->field.land.at(cx, cy)));
			const bool own = cx >= x && cx <= x + 1 && cy >= y && cy <= y + 1;
			lowest = std::min(lowest, own ? level : level + 1);
		}
	}
	return lowest;
}

/**
 * Lays a stream on every valley path tile outside the channels, from where each meets a channel or water up to where
 * it climbs out of reach. A straight tile with one stream above it can climb a level. Bends and joins stay flat.
 * @return Stream tiles laid.
 */
int Planner::LayStreams()
{
	const int w = this->field.w;
	const std::vector<int32_t> &parent = this->valleys.parent;
	const auto is_stream = [&](int32_t i) {
		return this->up_len[i] >= 0 && this->field.water[i] == Water::Land && this->channel[i] == 0 && this->InnerTile(i % w, i / w);
	};

	struct Step {
		int32_t cell;
		int level;
		int edge; ///< Level of the downstream edge before this stream pinned it, so the stream sees the plain it cut.
	};
	const auto down_step = [&](int32_t c) { return std::pair{parent[c] % w - c % w, parent[c] / w - c / w}; };
	const auto edge_of = [&](int32_t c) {
		const auto [dx, dy] = down_step(c);
		return this->EdgeLevel(c % w, c / w, dx, dy);
	};
	std::vector<Step> todo;
	for (size_t i = 0; i < this->up_len.size(); i++) {
		const int32_t cell = static_cast<int32_t>(i);
		if (!is_stream(cell)) continue;
		const int32_t p = parent[i];
		if (p < 0) continue;
		const bool wet = this->field.water[p] != Water::Land || this->channel[p] != 0;
		if (wet) todo.push_back({cell, 0, edge_of(cell)});
	}

	int laid = 0;
	while (!todo.empty()) {
		const auto [cell, level, edge] = todo.back();
		todo.pop_back();
		const int x = cell % w;
		const int y = cell / w;
		const auto [down_dx, down_dy] = down_step(cell);
		const int target = this->TargetLevel(x, y, down_dx, down_dy, edge);
		if (target < level || target - level > MAX_LAG) continue;
		/* Another stream may have pinned the edge lower since this tile was queued. */
		if (this->EdgeLevel(x, y, down_dx, down_dy) < level) continue;

		std::vector<int32_t> above;
		for (int32_t c = this->first_child[cell]; c >= 0; c = this->next_sibling[c]) {
			if (is_stream(c)) above.push_back(c);
		}
		const bool straight = above.size() == 1 && above[0] % w - x == -down_dx && above[0] / w - y == -down_dy;
		_plan.stream.push_back(static_cast<uint32_t>(cell));
		laid++;
		std::vector<int> above_edges;
		for (int32_t c : above) above_edges.push_back(edge_of(c));
		if (!straight) {
			this->PinTile(x, y, static_cast<float>(level));
			for (size_t k = 0; k < above.size(); k++) todo.push_back({above[k], level, above_edges[k]});
			continue;
		}

		const int next_target = std::min(target, this->TargetLevel(above[0] % w, above[0] / w, down_dx, down_dy, above_edges[0]));
		const int up = level + 1 <= next_target ? level + 1 : level;
		for (const auto &[cx, cy] : EdgeCorners(x, y, down_dx, down_dy)) this->PinCell(cx, cy, static_cast<float>(level));
		for (const auto &[cx, cy] : EdgeCorners(x, y, -down_dx, -down_dy)) this->PinCell(cx, cy, static_cast<float>(up));
		todo.push_back({above[0], up, above_edges[0]});
	}
	return laid;
}

/** Fewest water tiles across the channel at tile @p x, @p y, along its row or its column. */
int Planner::CrossWidth(int x, int y) const
{
	const int w = this->field.w;
	const auto wet = [&](int tx, int ty) {
		if (!this->field.Inside(tx, ty)) return false;
		const size_t i = static_cast<size_t>(ty) * w + tx;
		return this->channel[i] != 0 || this->field.water[i] != Water::Land;
	};
	const auto run = [&](int dx, int dy) {
		int length = 1;
		for (int s = 1; s < 64 && wet(x + dx * s, y + dy * s); s++) length++;
		for (int s = 1; s < 64 && wet(x - dx * s, y - dy * s); s++) length++;
		return length;
	};
	return std::min(run(1, 0), run(0, 1));
}

RiverReport Planner::Run()
{
	RiverReport report;
	const int w = this->field.w;
	const int width = 2 + std::min<uint8_t>(_settings_game.game_creation.river_width, RW_WIDE);
	this->LinkPaths();
	std::vector<Trunk> trunks = this->FindTrunks();
	this->AddPlainsRivers(trunks);
	for (Trunk &trunk : trunks) {
		this->PickFords(trunk, width);
		size_t next_ford = 0;
		for (size_t k = 0; k < trunk.wide_end; k++) {
			while (next_ford < trunk.fords.size() && trunk.fords[next_ford] + FORD_HALF < k) next_ford++;
			const bool ford = next_ford < trunk.fords.size() && trunk.fords[next_ford] <= k + FORD_HALF;
			const int32_t cell = trunk.cells[k];
			this->Stamp(cell % w, cell / w, ford ? FORD_WIDTH : width);
		}
	}

	if (!trunks.empty()) report.floodplain = this->Floodplain();
	report.streams = this->LayStreams();

	for (const Trunk &trunk : trunks) {
		MainRiver river{};
		river.mouth = static_cast<uint32_t>(trunk.cells[0]);
		river.narrowest = INT32_MAX;
		river.fords = static_cast<int>(trunk.fords.size());
		river.tributary = trunk.tributary;
		size_t next_ford = 0;
		for (size_t k = 0; k < trunk.wide_end; k++) {
			const int32_t cell = trunk.cells[k];
			if (this->field.water[cell] != Water::Land) continue;
			river.head = static_cast<uint32_t>(cell);
			river.course.push_back(static_cast<uint32_t>(cell));
			river.wide++;
			while (next_ford < trunk.fords.size() && trunk.fords[next_ford] + FORD_HALF + 2 < k) next_ford++;
			if (next_ford < trunk.fords.size() && trunk.fords[next_ford] <= k + FORD_HALF + 2) continue;
			river.narrowest = std::min(river.narrowest, this->CrossWidth(cell % w, cell / w));
		}
		report.fords += river.fords;
		_plan.rivers.push_back(river);
	}
	report.rivers = static_cast<int>(trunks.size());

	for (size_t i = 0; i < this->channel.size(); i++) {
		if (this->channel[i] != 0) _plan.channel.push_back(static_cast<uint32_t>(i));
	}
	return report;
}

/** Each tile a ship reaches from the sea over flat water, which a diagonal pinch or a dry tile blocks. */
std::vector<uint8_t> ShipReach()
{
	const auto sails = [](TileIndex t) { return IsWaterTile(t) && GetTileSlope(t) == SLOPE_FLAT; };
	std::vector<uint8_t> seen(Map::Size(), 0);
	std::vector<TileIndex> open;
	for (TileIndex t(0); t < Map::Size(); ++t) {
		if (_plan.water[t.base()] != Water::Sea || !sails(t)) continue;
		seen[t.base()] = 1;
		open.push_back(t);
	}
	for (size_t k = 0; k < open.size(); k++) {
		for (const auto &[dx, dy] : NEIGHBOURS) {
			const TileIndex next = TileAddWrap(open[k], dx, dy);
			if (next == INVALID_TILE || seen[next.base()] != 0 || !sails(next)) continue;
			seen[next.base()] = 1;
			open.push_back(next);
		}
	}
	return seen;
}

/** The first tile up @p river's course from the mouth that no ship reaches, INVALID_TILE when a ship sails to the head. */
TileIndex ShipBlockedAt(const MainRiver &river, const std::vector<uint8_t> &reach)
{
	for (uint32_t i : river.course) {
		if (reach[i] == 0) return TileIndex(i);
	}
	return INVALID_TILE;
}

/** Whether none of the tile's corners lies on the sea stage's sea or lakes. */
bool OffOpenWater(TileIndex t)
{
	const uint32_t i = t.base();
	const uint32_t w = Map::SizeX();
	return _plan.water[i] == Water::Land && _plan.water[i + 1] == Water::Land && _plan.water[i + w] == Water::Land && _plan.water[i + w + 1] == Water::Land;
}

} // namespace

/**
 * Plans the rivers along the valley paths and pins their corner heights in @p pin, lowering the land round the main
 * rivers. With rivers off in the new game window the valleys stay dry.
 */
RiverReport ShapeRivers(LandField &field, const Valleys &valleys, Grid &pin)
{
	_plan = {};
	if (_settings_game.game_creation.amount_of_rivers == 0 || valleys.sources.empty()) return {};
	Planner planner(field, valleys, pin);
	const RiverReport report = planner.Run();
	/* A map with no range has no valleys, so JGR's generator lays its rivers instead. */
	_plan.planned = !_plan.channel.empty() || !_plan.stream.empty();
	/* Placing reads the water before the islands rise, and only a planned map is placed. */
	if (_plan.planned) _plan.water = field.water;
	return report;
}

RiverCells PlannedRiverCells()
{
	RiverCells cells{_plan.channel, _plan.stream, {}};
	for (const MainRiver &river : _plan.rivers) {
		if (!river.tributary) cells.mouths.push_back(river.mouth);
	}
	return cells;
}

void ClearRiverPlan()
{
	_plan = {};
}

/**
 * Lays the planned water once the map's own sea exists: river on each channel and stream tile, and on any stray tile
 * at sea level beside them. Banks at sea level along a river turn back to grass, since only the sea makes shore.
 * @return Whether the land pass planned this map's rivers, so no other river generator runs.
 */
bool PlaceRiverPlan()
{
	if (!_plan.planned) return false;
	RiverPlan plan = std::move(_plan);
	_plan = {};
	_plan.water = std::move(plan.water);

	int gaps = 0;
	for (uint32_t i : plan.channel) {
		const TileIndex t(i);
		const auto [slope, z] = GetTileSlopeZ(t);
		if (slope != SLOPE_FLAT || z != 0 || !(IsTileType(t, TileType::Water) || IsTileType(t, TileType::Clear))) {
			gaps++;
			continue;
		}
		/* Where the channel meets the sea or a lake its tiles join that water. */
		if (IsTileType(t, TileType::Water) && !OffOpenWater(t)) continue;
		MakeRiverAndModifyDesertZoneAround(t);
	}
	for (uint32_t i : plan.stream) {
		const TileIndex t(i);
		const Slope slope = GetTileSlope(t);
		if ((slope != SLOPE_FLAT && !IsInclinedSlope(slope)) || !(IsTileType(t, TileType::Water) || IsTileType(t, TileType::Clear))) {
			gaps++;
			continue;
		}
		MakeRiverAndModifyDesertZoneAround(t);
	}

	for (TileIndex t(0); t < Map::Size(); ++t) {
		if (!IsInnerTile(t) || !IsTileType(t, TileType::Water) || !OffOpenWater(t)) continue;
		if (IsCoast(t)) {
			MakeClear(t, ClearGround::Grass, 3);
		} else if (IsSea(t)) {
			MakeRiverAndModifyDesertZoneAround(t);
		}
	}

	const std::vector<uint8_t> reach = plan.rivers.empty() ? std::vector<uint8_t>{} : ShipReach();
	for (size_t r = 0; r < plan.rivers.size(); r++) {
		const MainRiver &river = plan.rivers[r];
		const TileIndex mouth(river.mouth);
		const TileIndex head(river.head);
		const TileIndex blocked = ShipBlockedAt(river, reach);
		const std::string ship = blocked == INVALID_TILE ? "sails to the head" : fmt::format("blocked at {},{}", TileX(blocked), TileY(blocked));
		Debug(map, 1, "Land pass river {}: {} {},{} head {},{}, {} tiles wide part, narrowest {}, {} fords, ship {}",
				r, river.tributary ? "joins a river at" : "mouth", TileX(mouth), TileY(mouth), TileX(head), TileY(head),
				river.wide, river.narrowest, river.fords, ship);
	}
	Debug(map, 1, "Land pass rivers: {} channel and {} stream tiles placed, {} left dry by their slope", plan.channel.size(), plan.stream.size(), gaps);
	_plan = {};
	return true;
}

} // namespace worldgen
