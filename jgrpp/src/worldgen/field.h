/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file field.h The grids and helpers the land pass stages share (DESIGN.md World generation). */

#ifndef WORLDGEN_FIELD_H
#define WORLDGEN_FIELD_H

#include "../core/math_func.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace worldgen {

constexpr float FAR_AWAY = 1e9f;

/** The map's area over a 1024 map's, which scales counts tuned on a 1024 map. */
inline float AreaScale(int w, int h)
{
	return static_cast<float>(w) * h / (1024.0f * 1024.0f);
}

/** A count tuned on a 1024 map, scaled by map area, at least one when @p on_1024 is above 0. */
inline int ScaledCount(float on_1024, int w, int h)
{
	if (on_1024 <= 0) return 0;
	return std::max(1, static_cast<int>(std::lround(on_1024 * AreaScale(w, h))));
}

/** The side of a square as big as the map, at most 1024, so lengths tuned on a 1024 map shrink on a smaller one. */
inline float MapSpan(int w, int h)
{
	return std::min(1024.0f, std::sqrt(static_cast<float>(w) * h));
}

/** A float per tile corner, row by row, which is a tile's height at its north corner. */
struct Grid {
	int w;
	int h;
	std::vector<float> v;

	Grid(int w, int h, float init) : w(w), h(h), v(static_cast<size_t>(w) * h, init) {}

	float &at(int x, int y) { return this->v[static_cast<size_t>(y) * this->w + x]; }
	float at(int x, int y) const { return this->v[static_cast<size_t>(y) * this->w + x]; }

	/** Frees the cells once their last reader is done, since a big map holds many grids at once. */
	void Drop() { std::vector<float>().swap(this->v); }

	float Sample(float x, float y) const
	{
		const int ix = Clamp(static_cast<int>(x), 0, this->w - 1);
		const int iy = Clamp(static_cast<int>(y), 0, this->h - 1);
		return this->at(ix, iy);
	}
};

/** What a cell is once the sea stage ran. */
enum class Water : uint8_t {
	Land,
	Sea,
	Lake,
};

/** A map side the sea can lie along. */
enum class Side : uint8_t {
	XLow,  ///< Along x = 0.
	XHigh, ///< Along the last x.
	YLow,  ///< Along y = 0.
	YHigh, ///< Along the last y.
};

/** Cells from @p side to the cell at @p x, @p y. */
inline float SideDepth(Side side, int w, int h, float x, float y)
{
	switch (side) {
		case Side::XLow: return x;
		case Side::XHigh: return w - 1 - x;
		case Side::YLow: return y;
		default: return h - 1 - y;
	}
}

/** Cells along @p side to the cell at @p x, @p y. */
inline float SideAlong(Side side, float x, float y)
{
	return (side == Side::XLow || side == Side::XHigh) ? y : x;
}

/** The cell at @p depth from @p side and @p along it. */
inline std::pair<float, float> SidePoint(Side side, int w, int h, float depth, float along)
{
	switch (side) {
		case Side::XLow: return {depth, along};
		case Side::XHigh: return {w - 1 - depth, along};
		case Side::YLow: return {along, depth};
		default: return {along, h - 1 - depth};
	}
}

/** Length of @p side in cells. */
inline int SideLength(Side side, int w, int h)
{
	return (side == Side::XLow || side == Side::XHigh) ? h : w;
}

/** The state every stage reads and changes, one cell per tile corner. */
struct LandField {
	int w;
	int h;
	Grid tgp;                ///< TGP's height, 0 on all water once the sea stage ran.
	std::vector<Water> water;
	Grid land;               ///< The height the pass writes back.
	Grid relief;             ///< TGP's relief, 0 at level 1 to 1 at its peak, after the sea stage.
	Grid mass;               ///< Each cell's share of a mountain range, 1 at a crest.
	float peak;              ///< TGP's highest level for the terrain type, which ranges reach.
	float limit;             ///< The map's height limit.

	LandField(int w, int h) : w(w), h(h), tgp(w, h, 0), water(static_cast<size_t>(w) * h, Water::Land), land(w, h, 0),
			relief(w, h, 0), mass(w, h, 0), peak(0), limit(0) {}

	size_t Size() const { return this->water.size(); }
	bool Inside(int x, int y) const { return x >= 0 && y >= 0 && x < this->w && y < this->h; }
};

/** The 4 neighbours of a cell, as x and y offsets. */
inline constexpr std::array<std::pair<int, int>, 4> NEIGHBOURS = {{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
/** The 8 neighbours of a cell, diagonals included. */
inline constexpr std::array<std::pair<int, int>, 8> EIGHT_NEIGHBOURS = {{{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}}};

float RandomUnit();
float RandomBetween(float lo, float hi);
float SmoothStep(float lo, float hi, float x);
std::vector<float> RandomProfile(size_t points, size_t per_knot, float lo, float hi);
Grid Blurred(const Grid &source, int radius, int passes);
void Propagate(Grid &g, float step, float diag);
Grid WaterDistance(const Grid &tgp, size_t min_tiles);
Grid SmoothNoise(int w, int h, int radius);

/**
 * Labels each 4-connected run of cells where @p inside holds.
 * @param w Grid width.
 * @param h Grid height.
 * @param inside Whether a cell index belongs to a body.
 * @param[out] label Each cell's body, -1 outside every body.
 * @return Each body's cells.
 */
template <typename Inside>
std::vector<std::vector<int32_t>> LabelBodies(int w, int h, Inside inside, std::vector<int32_t> &label)
{
	const size_t n = static_cast<size_t>(w) * h;
	label.assign(n, -1);
	std::vector<std::vector<int32_t>> bodies;
	for (size_t start = 0; start < n; start++) {
		if (label[start] >= 0 || !inside(start)) continue;
		const int32_t id = static_cast<int32_t>(bodies.size());
		std::vector<int32_t> &body = bodies.emplace_back();
		body.push_back(static_cast<int32_t>(start));
		label[start] = id;
		for (size_t k = 0; k < body.size(); k++) {
			const int x = body[k] % w;
			const int y = body[k] / w;
			for (const auto &[dx, dy] : NEIGHBOURS) {
				const int nx = x + dx;
				const int ny = y + dy;
				if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
				const int32_t next = ny * w + nx;
				if (label[next] >= 0 || !inside(static_cast<size_t>(next))) continue;
				label[next] = id;
				body.push_back(next);
			}
		}
	}
	return bodies;
}

} // namespace worldgen

#endif /* WORLDGEN_FIELD_H */
