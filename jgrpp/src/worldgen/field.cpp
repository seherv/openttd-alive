/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file field.cpp The grids and helpers the land pass stages share (DESIGN.md World generation). */

#include "../stdafx.h"
#include "field.h"
#include "../core/random_func.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "../safeguards.h"

namespace worldgen {

float RandomUnit()
{
	return RandomRange(1 << 16) / static_cast<float>(1 << 16);
}

float RandomBetween(float lo, float hi)
{
	return lo + (hi - lo) * RandomUnit();
}

float SmoothStep(float lo, float hi, float x)
{
	const float t = Clamp((x - lo) / (hi - lo), 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);
}

/** A smooth random curve over @p points: a knot every @p per_knot points between @p lo and @p hi, cosine blended. */
std::vector<float> RandomProfile(size_t points, size_t per_knot, float lo, float hi)
{
	per_knot = std::max<size_t>(1, per_knot);
	std::vector<float> knots(points / per_knot + 2);
	for (float &knot : knots) knot = RandomBetween(lo, hi);

	std::vector<float> profile(points);
	for (size_t i = 0; i < points; i++) {
		const size_t k = i / per_knot;
		const float t = static_cast<float>(i % per_knot) / per_knot;
		const float blend = (1.0f - std::cos(t * std::numbers::pi_v<float>)) / 2.0f;
		profile[i] = knots[k] + (knots[k + 1] - knots[k]) * blend;
	}
	return profile;
}

static void BlurLine(float *data, int n, int radius, std::vector<float> &out)
{
	const auto value = [&](int i) { return data[Clamp(i, 0, n - 1)]; };
	float sum = 0;
	for (int i = -radius; i <= radius; i++) sum += value(i);
	for (int i = 0; i < n; i++) {
		out[i] = sum / (2 * radius + 1);
		sum += value(i + radius + 1) - value(i - radius);
	}
	std::copy_n(out.begin(), n, data);
}

/**
 * Box blurs each column of @p g, a block of columns at a time, so each step reads along a row instead of down the map.
 * Each column adds and divides in the same order as a row of BlurLine.
 */
static void BlurColumns(Grid &g, int radius)
{
	constexpr int BLOCK = 64;
	const float span = static_cast<float>(2 * radius + 1);
	std::array<float, BLOCK> sum;
	std::vector<float> out(static_cast<size_t>(BLOCK) * g.h);
	for (int x0 = 0; x0 < g.w; x0 += BLOCK) {
		const int cols = std::min(BLOCK, g.w - x0);
		sum.fill(0.0f);
		for (int i = -radius; i <= radius; i++) {
			const float *row = &g.at(x0, Clamp(i, 0, g.h - 1));
			for (int k = 0; k < cols; k++) sum[k] += row[k];
		}
		for (int y = 0; y < g.h; y++) {
			const float *enter = &g.at(x0, std::min(y + radius + 1, g.h - 1));
			const float *leave = &g.at(x0, std::max(y - radius, 0));
			float *line = &out[static_cast<size_t>(y) * BLOCK];
			for (int k = 0; k < cols; k++) {
				line[k] = sum[k] / span;
				sum[k] += enter[k] - leave[k];
			}
		}
		for (int y = 0; y < g.h; y++) std::copy_n(&out[static_cast<size_t>(y) * BLOCK], cols, &g.at(x0, y));
	}
}

/** Box blur, repeated so it nears a gaussian. */
Grid Blurred(const Grid &source, int radius, int passes)
{
	Grid g = source;
	std::vector<float> line(g.w);
	for (int p = 0; p < passes; p++) {
		for (int y = 0; y < g.h; y++) BlurLine(&g.at(0, y), g.w, radius, line);
		BlurColumns(g, radius);
	}
	return g;
}

/**
 * Lowers each cell to a neighbour's value plus @p step per straight tile and @p diag per diagonal one, in two sweeps:
 * a chamfer distance transform of the starting values, or a Chebyshev one when @p diag equals @p step.
 */
void Propagate(Grid &g, float step, float diag)
{
	const auto relax = [&](int x, int y, int nx, int ny, float cost) {
		if (nx < 0 || nx >= g.w || ny < 0 || ny >= g.h) return;
		const float via = g.at(nx, ny) + cost;
		if (via >= g.at(x, y)) return;
		g.at(x, y) = via;
	};
	for (int y = 0; y < g.h; y++) {
		for (int x = 0; x < g.w; x++) {
			relax(x, y, x - 1, y, step);
			relax(x, y, x - 1, y - 1, diag);
			relax(x, y, x, y - 1, step);
			relax(x, y, x + 1, y - 1, diag);
		}
	}
	for (int y = g.h - 1; y >= 0; y--) {
		for (int x = g.w - 1; x >= 0; x--) {
			relax(x, y, x + 1, y, step);
			relax(x, y, x + 1, y + 1, diag);
			relax(x, y, x, y + 1, step);
			relax(x, y, x - 1, y + 1, diag);
		}
	}
}

/** Tiles from the nearest water body of at least @p min_tiles tiles, 0 on its water. */
Grid WaterDistance(const Grid &tgp, size_t min_tiles)
{
	Grid dist(tgp.w, tgp.h, FAR_AWAY);
	std::vector<int32_t> label;
	const auto bodies = LabelBodies(tgp.w, tgp.h, [&](size_t i) { return tgp.v[i] == 0; }, label);
	for (const std::vector<int32_t> &body : bodies) {
		if (body.size() < min_tiles) continue;
		for (int32_t i : body) dist.v[i] = 0;
	}
	Propagate(dist, 1.0f, std::numbers::sqrt2_v<float>);
	return dist;
}

/** White noise blurred to features about @p radius tiles across, spread to about -1 to 1. */
Grid SmoothNoise(int w, int h, int radius)
{
	Grid noise(w, h, 0);
	for (float &n : noise.v) n = RandomUnit() * 2.0f - 1.0f;
	Grid smooth = Blurred(noise, radius, 2);
	float spread = 0;
	for (float s : smooth.v) spread += s * s;
	spread = std::sqrt(spread / smooth.v.size());
	if (spread <= 0) return smooth;
	for (float &s : smooth.v) s = Clamp(s / (2.0f * spread), -1.0f, 1.0f);
	return smooth;
}

} // namespace worldgen
