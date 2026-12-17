/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file ranges.cpp The land pass's ranges stage (DESIGN.md World generation): mountain ranges drawn as ridge lines with
 * passes, wide plains pulled flat, and valleys falling from each range to the sea. TGP's field stays as the texture.
 */

#include "../stdafx.h"
#include "ranges.h"
#include "land_pass.h"
#include "../core/random_func.hpp"
#include "../debug.h"
#include "../settings_type.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <queue>

#include "../safeguards.h"

namespace worldgen {

namespace {

/** Tiles between two points of a ridge line. */
constexpr float RIDGE_STEP = 8.0f;
/** Most radians a ridge line turns per point through its S-bends. */
constexpr float RIDGE_WEAVE = 0.09f;
/** Ridge length per spur, in tiles. */
constexpr float SPUR_EVERY = 110.0f;
/** Most radians a spur turns per point through its S-bends, more than a ridge, since a spur is short. */
constexpr float SPUR_WEAVE = 0.22f;
/** Tiles of shore over which plain land climbs one level. */
constexpr float COAST_RAMP = 14.0f;
/** Most levels land climbs per tile from the shore. */
constexpr float COAST_SLOPE = 0.6f;
/** Fewest tiles of water that raise a shore around them. */
constexpr size_t LAKE_TILES = 256;
/** Tiles from the sea over which hills climb back to their full relief, leaving a coastal lowland. */
constexpr float COAST_LOWLAND = 40.0f;
/** Tiles from the nearest water over which a valley floor climbs one level. */
constexpr float VALLEY_RUN = 80.0f;
/** Tiles over which a valley's side blends from its floor back to the land around. */
constexpr float VALLEY_SHOULDER = 36.0f;
/** Tiles off the map's edge a valley keeps, so the widest channel stamps whole. */
constexpr int EDGE_KEEP = 3;
/** Share of the map span a plain stretches from every river and water body before a main river starts in it. */
constexpr float PLAINS_RIVER_REACH = 0.14f;
/** Share of the map span a plain stretches from every river and water body before a stream starts in it. */
constexpr float PLAINS_STREAM_REACH = 0.06f;
/** Cells between two looks in the search for the driest plain, since its distances change slowly. */
constexpr int PLAINS_SCAN = 4;
/** Share of the map span a plains head keeps off the map's edge, where nothing past it ever waters the plain. */
constexpr float PLAINS_EDGE = 0.06f;

/** The sizes every feature takes from the terrain type and the map. */
struct LandShape {
	float peak;          ///< TGP's highest level for this terrain type and map size, which ranges reach.
	float limit;         ///< The map's height limit.
	float plain;         ///< Levels plains sit above the shore's first level.
	float foot;          ///< Level a range's crest falls to at its ends, just above the plains.
	float pass_rise;     ///< Levels a pass climbs above the foot level.
	float hills;         ///< Levels TGP's relief spans outside plains.
	float bumps;         ///< Levels TGP's relief spans on plains.
	float half_width;    ///< Tiles from a ridge's crest to its foot.
	float span;          ///< Map side length that ridge lengths scale by, at most 1024.
};

/** A mountain range: its crest line, a point every RIDGE_STEP tiles. */
struct Ridge {
	std::vector<float> x;
	std::vector<float> y;
	std::vector<float> crest;  ///< Crest level at each point.
	std::vector<float> width;  ///< Tiles from the crest to the foot at each point.
	std::vector<size_t> passes; ///< Points where the crest dips to a pass.
	float x0 = 0, y0 = 0, x1 = 0, y1 = 0; ///< Bounds of the crest line.
};

/** A smooth random curve along a ridge, with a knot every @p spacing tiles. */
std::vector<float> RidgeProfile(size_t points, float spacing, float lo, float hi)
{
	return RandomProfile(points, static_cast<size_t>(spacing / RIDGE_STEP), lo, hi);
}

LandShape MakeShape(const LandField &field)
{
	const int w = field.w;
	const int h = field.h;
	LandShape shape;
	shape.limit = field.limit;
	shape.peak = field.peak;
	shape.plain = std::max(1.0f, std::round(shape.peak * 0.12f));
	shape.foot = shape.plain + 1.0f;
	shape.pass_rise = std::max(1.0f, std::round(shape.peak * 0.25f));
	shape.hills = shape.peak * 0.35f;
	shape.bumps = shape.peak * 0.06f;
	shape.half_width = 40.0f + 0.8f * shape.peak;
	shape.span = MapSpan(w, h);
	return shape;
}

/** Ranges for the knob, scaled by map area from the counts on a 1024 map. */
int RangeCount(int w, int h)
{
	static const int lowest[] = {0, 1, 2, 4};
	static const int highest[] = {0, 2, 3, 5};
	const uint8_t knob = std::min<uint8_t>(_settings_game.game_creation.mountain_ranges, MR_MANY);
	if (knob == MR_NONE) return 0;

	const int on_1024 = lowest[knob] + static_cast<int>(RandomRange(highest[knob] - lowest[knob] + 1));
	return ScaledCount(static_cast<float>(on_1024), w, h);
}

bool NearRidge(const std::vector<Ridge> &ridges, float x, float y, float within)
{
	const float within2 = within * within;
	for (const Ridge &ridge : ridges) {
		/* Bounds first, since a big map places dozens of ridges and grows hundreds of candidates against them. */
		if (x < ridge.x0 - within || x > ridge.x1 + within || y < ridge.y0 - within || y > ridge.y1 + within) continue;
		for (size_t i = 0; i < ridge.x.size(); i++) {
			const float dx = ridge.x[i] - x;
			const float dy = ridge.y[i] - y;
			if (dx * dx + dy * dy < within2) return true;
		}
	}
	return false;
}

/**
 * One arm of a candidate ridge from its centre, bending by @p bend each step and weaving through S-bends a few tens of
 * tiles long, until it reaches @p length tiles or the map edge, or comes within @p separation of a placed ridge. It can
 * cross lakes, which stay.
 */
void GrowArm(std::vector<float> &xs, std::vector<float> &ys, float x, float y, float heading, float bend, float length,
		float separation, const LandShape &shape, const Grid &map, const std::vector<Ridge> &placed)
{
	const float margin = shape.half_width * 1.2f;
	const std::vector<float> weave = RandomProfile(static_cast<size_t>(length / RIDGE_STEP) + 2, 5, -RIDGE_WEAVE, RIDGE_WEAVE);
	size_t step = 0;
	for (float grown = RIDGE_STEP; grown <= length; grown += RIDGE_STEP, step++) {
		heading += bend + weave[step] + RandomBetween(-0.04f, 0.04f);
		x += std::cos(heading) * RIDGE_STEP;
		y += std::sin(heading) * RIDGE_STEP;
		if (x < margin || y < margin || x >= map.w - margin || y >= map.h - margin) return;
		if (NearRidge(placed, x, y, separation)) return;
		xs.push_back(x);
		ys.push_back(y);
	}
}

void BoundRidge(Ridge &ridge)
{
	ridge.x0 = *std::ranges::min_element(ridge.x);
	ridge.y0 = *std::ranges::min_element(ridge.y);
	ridge.x1 = *std::ranges::max_element(ridge.x);
	ridge.y1 = *std::ranges::max_element(ridge.y);
}

/** Crest and width along a placed centre line, with its passes dipped in. */
void ShapeRidge(Ridge &ridge, const LandShape &shape)
{
	const size_t n = ridge.x.size();
	const float length = n * RIDGE_STEP;
	const float peak = shape.peak * RandomBetween(0.88f, 1.0f);
	const float taper_tiles = std::min(length * 0.2f, 80.0f);
	/* Summits a few tens of tiles apart on a crest that sags and climbs over a hundred. */
	const std::vector<float> summits = RidgeProfile(n, 32.0f, 0.62f, 1.0f);
	const std::vector<float> sag = RidgeProfile(n, 112.0f, 0.75f, 1.0f);
	const std::vector<float> girth = RidgeProfile(n, 48.0f, 0.7f, 1.25f);

	BoundRidge(ridge);
	ridge.crest.resize(n);
	ridge.width.resize(n);
	for (size_t i = 0; i < n; i++) {
		const float s = (i + 0.5f) * RIDGE_STEP;
		const float taper = SmoothStep(0, taper_tiles, s) * SmoothStep(0, taper_tiles, length - s);
		ridge.crest[i] = shape.foot + (peak - shape.foot) * taper * summits[i] * sag[i];
		ridge.width[i] = shape.half_width * girth[i] * (0.6f + 0.4f * taper);
	}

	const bool two = length > 280.0f && RandomRange(2) == 1;
	const std::vector<float> spots = two
			? std::vector<float>{RandomBetween(0.2f, 0.4f), RandomBetween(0.6f, 0.8f)}
			: std::vector<float>{RandomBetween(0.35f, 0.65f)};
	const float pass_level = shape.foot + shape.pass_rise;
	const float pass_tiles = 10.0f + 0.3f * shape.half_width;
	for (float spot : spots) {
		const size_t at = std::min(n - 1, static_cast<size_t>(spot * n));
		ridge.passes.push_back(at);
		for (size_t i = 0; i < n; i++) {
			const float along = (static_cast<float>(i) - at) * RIDGE_STEP / pass_tiles;
			const float dip = std::exp(-along * along);
			if (ridge.crest[i] > pass_level) ridge.crest[i] += (pass_level - ridge.crest[i]) * dip;
		}
	}
}

/**
 * Places each range where it fits longest on TGP's highlands, inland from the water and apart from the others, so
 * plains open between them.
 */
std::vector<Ridge> PlaceRidges(int count, const LandShape &shape, const Grid &lake_dist, const Grid &broad)
{
	const float separation = 2.0f * shape.half_width + 0.05f * shape.span;
	std::vector<Ridge> ridges;
	for (int r = 0; r < count; r++) {
		Ridge best;
		float best_score = 0;
		for (int attempt = 0; attempt < 96; attempt++) {
			const float x = RandomBetween(0, lake_dist.w);
			const float y = RandomBetween(0, lake_dist.h);
			const float heading = RandomBetween(0, 2 * std::numbers::pi_v<float>);
			const float bend = RandomBetween(-0.05f, 0.05f);
			const float length = shape.span * RandomBetween(0.38f, 0.6f);
			if (lake_dist.Sample(x, y) < shape.half_width * 0.5f) continue;
			if (NearRidge(ridges, x, y, separation)) continue;

			std::vector<float> back_x, back_y, ahead_x, ahead_y;
			GrowArm(back_x, back_y, x, y, heading + std::numbers::pi_v<float>, -bend, length / 2, separation, shape, lake_dist, ridges);
			GrowArm(ahead_x, ahead_y, x, y, heading, bend, length / 2, separation, shape, lake_dist, ridges);

			Ridge candidate;
			candidate.x.assign(back_x.rbegin(), back_x.rend());
			candidate.y.assign(back_y.rbegin(), back_y.rend());
			candidate.x.push_back(x);
			candidate.y.push_back(y);
			candidate.x.insert(candidate.x.end(), ahead_x.begin(), ahead_x.end());
			candidate.y.insert(candidate.y.end(), ahead_y.begin(), ahead_y.end());

			const float reached = candidate.x.size() * RIDGE_STEP;
			if (reached < length * 0.7f) continue;
			/* Lakes beside a crest stay, so a line that runs past fewer of them scores higher. */
			float highland = 0;
			float wet = 0;
			for (size_t i = 0; i < candidate.x.size(); i++) {
				highland += broad.Sample(candidate.x[i], candidate.y[i]);
				if (lake_dist.Sample(candidate.x[i], candidate.y[i]) < shape.half_width * 0.5f) wet++;
			}
			highland /= candidate.x.size();
			wet /= candidate.x.size();
			const float score = 2.0f * reached / length + 1.5f * highland - 2.0f * wet;
			if (score <= best_score) continue;
			best_score = score;
			best = std::move(candidate);
		}
		if (best.x.empty()) break;
		ShapeRidge(best, shape);
		ridges.push_back(std::move(best));
	}
	return ridges;
}

/** Tiles along a ridge from each pass where no spur leaves, so a pass road stays clear of them. */
float PassClearance(const LandShape &shape)
{
	return 2.5f * (10.0f + 0.3f * shape.half_width);
}

/**
 * Spurs off each range: lower ridges that leave the crest at 30 to 55 degrees, bend a little back along it, and fall
 * and narrow to the foot at their tip, never near a pass, a lake or another range.
 */
std::vector<Ridge> GrowSpurs(const std::vector<Ridge> &ridges, const LandShape &shape, const Grid &lake_dist)
{
	std::vector<Ridge> spurs;
	const float margin = shape.half_width * 0.6f;
	const float clearance = PassClearance(shape);
	for (size_t r = 0; r < ridges.size(); r++) {
		const Ridge &ridge = ridges[r];
		const size_t n = ridge.x.size();
		if (n < 8) continue;
		std::vector<Ridge> others;
		for (size_t o = 0; o < ridges.size(); o++) {
			if (o != r) others.push_back(ridges[o]);
		}
		const int count = std::max(1, static_cast<int>(std::lround(n * RIDGE_STEP / SPUR_EVERY)));
		int grown_spurs = 0;
		for (int attempt = 0; attempt < count * 4 && grown_spurs < count; attempt++) {
			const size_t at = 2 + RandomRange(static_cast<uint32_t>(n - 4));
			const auto nearest_pass = std::ranges::min_element(ridge.passes, {}, [&](size_t p) { return std::abs(static_cast<float>(p) - at); });
			const float pass_gap = nearest_pass == ridge.passes.end() ? FAR_AWAY : (static_cast<float>(at) - *nearest_pass) * RIDGE_STEP;
			if (std::abs(pass_gap) < clearance) continue;

			const float along = std::atan2(ridge.y[at + 1] - ridge.y[at - 1], ridge.x[at + 1] - ridge.x[at - 1]);
			const float side = RandomRange(2) == 0 ? -1.0f : 1.0f;
			/* The spur leans along the ridge away from the nearest pass. */
			const bool forward = pass_gap > 0;
			const float lean = RandomBetween(0.52f, 0.96f);
			float heading = forward ? along + side * lean : along + std::numbers::pi_v<float> - side * lean;
			const float length = ridge.width[at] * RandomBetween(1.8f, 2.8f);
			/* The spur bends back toward the ridge's line by at most 0.25 rad, so it never ends square to the ridge. */
			const float curl = -side * (forward ? 1.0f : -1.0f) * RandomBetween(0.0f, 0.25f) * RIDGE_STEP / length;

			/* A weave of its own, so the spur winds through short S-bends instead of reading as a smooth rod. */
			const size_t steps = std::max<size_t>(1, static_cast<size_t>(length / RIDGE_STEP));
			std::vector<float> weave = RandomProfile(steps, 4, -SPUR_WEAVE, SPUR_WEAVE);
			/* The bends cancel out, so the spur still ends where its lean and curl point. */
			float weave_mean = 0;
			for (float turn : weave) weave_mean += turn;
			weave_mean /= weave.size();
			for (float &turn : weave) turn -= weave_mean;

			Ridge spur;
			float x = ridge.x[at];
			float y = ridge.y[at];
			spur.x.push_back(x);
			spur.y.push_back(y);
			bool clear = true;
			size_t step = 0;
			for (float grown = RIDGE_STEP; grown <= length && clear; grown += RIDGE_STEP, step++) {
				heading += curl + weave[step];
				x += std::cos(heading) * RIDGE_STEP;
				y += std::sin(heading) * RIDGE_STEP;
				clear = x >= margin && y >= margin && x < lake_dist.w - margin && y < lake_dist.h - margin &&
						lake_dist.Sample(x, y) >= shape.half_width * 0.4f && !NearRidge(others, x, y, shape.half_width * 1.2f);
				spur.x.push_back(x);
				spur.y.push_back(y);
			}
			if (!clear || spur.x.size() < 4) continue;

			const size_t m = spur.x.size();
			const float root = shape.foot + (ridge.crest[at] - shape.foot) * RandomBetween(0.6f, 0.8f);
			/* Its own summits and saddles a few tens of tiles apart, and a girth that swells and narrows past them. */
			const std::vector<float> summits = RidgeProfile(m, 24.0f, 0.68f, 1.0f);
			const std::vector<float> girth = RidgeProfile(m, 32.0f, 0.8f, 1.2f);
			for (size_t k = 0; k < m; k++) {
				const float t = static_cast<float>(k) / (m - 1);
				/* Eased in over the first sixth, so the spur leaves its ridge with no notch at the root. */
				const float summit = 1.0f + (summits[k] - 1.0f) * std::min(1.0f, t * 6.0f);
				spur.crest.push_back(shape.foot + (root - shape.foot) * std::pow(1.0f - t, 0.9f) * summit);
				spur.width.push_back(ridge.width[at] * (0.7f - 0.4f * t) * girth[k]);
			}
			BoundRidge(spur);
			spurs.push_back(std::move(spur));
			grown_spurs++;
		}
	}
	return spurs;
}

/**
 * Writes the share of the ridge raising each tile highest, 1 at its crest to 0 at its foot, into @p mass, and that
 * crest's level into @p crest_level. TGP's mid-scale relief pushes the foot out and in, so bays break the outline.
 * @param ridges Main ridges and their spurs.
 * @param foot_shift TGP's mid-scale relief about its mean, which moves the foot out and in.
 * @param foot Level of a range's foot.
 * @param crest_level Out: crest level of each tile's ridge.
 * @param mass Out: each tile's share of its ridge.
 */
void RaiseRidges(const std::vector<Ridge> &ridges, const Grid &foot_shift, float foot, Grid &crest_level, Grid &mass)
{
	for (const Ridge &ridge : ridges) {
		const float reach = *std::ranges::max_element(ridge.width) * 1.5f;
		const int x0 = std::max(0, static_cast<int>(ridge.x0 - reach));
		const int y0 = std::max(0, static_cast<int>(ridge.y0 - reach));
		const int x1 = std::min(mass.w - 1, static_cast<int>(ridge.x1 + reach));
		const int y1 = std::min(mass.h - 1, static_cast<int>(ridge.y1 + reach));
		const size_t segments = std::max<size_t>(ridge.x.size() - 1, 1);

		/* Each block of tiles lists, in order, the segments within reach of it. A segment off the list lies past the
		 * reach, and past it no ridge raises a tile, so the first nearest segment within reach stays the one picked.
		 * The margin keeps float rounding at the reach on the listed side. */
		constexpr int BLOCK = 16;
		const float margin = reach + 2.0f;
		const int blocks_x = (x1 - x0) / BLOCK + 1;
		const int blocks_y = (y1 - y0) / BLOCK + 1;
		std::vector<std::vector<uint32_t>> near(static_cast<size_t>(blocks_x) * blocks_y);
		for (size_t i = 0; i < segments; i++) {
			const size_t j = std::min(i + 1, ridge.x.size() - 1);
			const int bx0 = std::max(0, static_cast<int>(std::floor((std::min(ridge.x[i], ridge.x[j]) - margin - x0) / BLOCK)));
			const int by0 = std::max(0, static_cast<int>(std::floor((std::min(ridge.y[i], ridge.y[j]) - margin - y0) / BLOCK)));
			const int bx1 = std::min(blocks_x - 1, static_cast<int>(std::floor((std::max(ridge.x[i], ridge.x[j]) + margin - x0) / BLOCK)));
			const int by1 = std::min(blocks_y - 1, static_cast<int>(std::floor((std::max(ridge.y[i], ridge.y[j]) + margin - y0) / BLOCK)));
			for (int by = by0; by <= by1; by++) {
				for (int bx = bx0; bx <= bx1; bx++) near[static_cast<size_t>(by) * blocks_x + bx].push_back(static_cast<uint32_t>(i));
			}
		}

		for (int y = y0; y <= y1; y++) {
			for (int x = x0; x <= x1; x++) {
				const std::vector<uint32_t> &listed = near[static_cast<size_t>((y - y0) / BLOCK) * blocks_x + (x - x0) / BLOCK];
				if (listed.empty()) continue;
				float best = FAR_AWAY;
				float along = 0;
				for (const size_t i : listed) {
					const size_t j = std::min(i + 1, ridge.x.size() - 1);
					const float sx = ridge.x[j] - ridge.x[i];
					const float sy = ridge.y[j] - ridge.y[i];
					const float len2 = sx * sx + sy * sy;
					const float t = len2 > 0 ? Clamp(((x - ridge.x[i]) * sx + (y - ridge.y[i]) * sy) / len2, 0.0f, 1.0f) : 0.0f;
					const float dx = x - (ridge.x[i] + t * sx);
					const float dy = y - (ridge.y[i] + t * sy);
					const float d2 = dx * dx + dy * dy;
					if (d2 >= best) continue;
					best = d2;
					along = i + t;
				}
				const size_t i = static_cast<size_t>(along);
				const size_t j = std::min(i + 1, ridge.x.size() - 1);
				const float t = along - i;
				const float crest = ridge.crest[i] + (ridge.crest[j] - ridge.crest[i]) * t;
				const float width = ridge.width[i] + (ridge.width[j] - ridge.width[i]) * t;
				/* TGP's relief moves the foot, never the crest, so no flat-topped wall stands out where it runs high. */
				const float u = std::sqrt(best) / (width * (1.0f + Clamp(foot_shift.at(x, y), -0.3f, 0.3f)));
				if (u >= 1.0f) continue;

				const float share = std::pow(1.0f - u, 1.6f);
				/* The highest ridge wins, so a lower spur meets its parent's flank in a crease, never a step. */
				if ((crest - foot) * share <= (crest_level.at(x, y) - foot) * mass.at(x, y)) continue;
				mass.at(x, y) = share;
				crest_level.at(x, y) = crest;
			}
		}
	}
}

/** The share of each land tile pulled flat: TGP's broad lowlands, as many as the plains knob asks. */
Grid PlainsMask(const Grid &broad, const Grid &tgp)
{
	static const float shares[] = {0.25f, 0.4f, 0.55f};
	const float share = shares[std::min<uint8_t>(_settings_game.game_creation.plains_share, PS_LARGE)];

	std::vector<float> land;
	for (size_t i = 0; i < tgp.v.size(); i += 7) {
		if (tgp.v[i] > 0) land.push_back(broad.v[i]);
	}
	Grid plains(broad.w, broad.h, 0);
	if (land.empty()) return plains;

	const auto quantile = [&](float q) {
		const size_t at = std::min(land.size() - 1, static_cast<size_t>(Clamp(q, 0.0f, 1.0f) * land.size()));
		std::nth_element(land.begin(), land.begin() + at, land.end());
		return land[at];
	};
	const float low = quantile(share - 0.08f);
	const float high = quantile(share + 0.08f);
	for (size_t i = 0; i < plains.v.size(); i++) plains.v[i] = 1.0f - SmoothStep(low, high + 1e-4f, broad.v[i]);
	return plains;
}

/** Where valleys start: up each flank of each range, and on both sides of each pass. */
std::vector<std::pair<int, int>> ValleySources(const std::vector<Ridge> &ridges, const Grid &tgp)
{
	const size_t every = static_cast<size_t>(150.0f / RIDGE_STEP);
	std::vector<std::pair<int, int>> sources;
	for (const Ridge &ridge : ridges) {
		std::vector<size_t> spots = ridge.passes;
		for (size_t i = every / 2; i < ridge.x.size(); i += every) spots.push_back(i);
		for (size_t i : spots) {
			const size_t a = i > 0 ? i - 1 : i;
			const size_t b = std::min(i + 1, ridge.x.size() - 1);
			const float dx = ridge.x[b] - ridge.x[a];
			const float dy = ridge.y[b] - ridge.y[a];
			const float len = std::max(1e-3f, std::sqrt(dx * dx + dy * dy));
			for (float side : {-1.0f, 1.0f}) {
				const float reach = ridge.width[i] * 0.6f * side;
				const int x = static_cast<int>(ridge.x[i] - dy / len * reach);
				const int y = static_cast<int>(ridge.y[i] + dx / len * reach);
				if (x < 0 || y < 0 || x >= tgp.w || y >= tgp.h || tgp.at(x, y) == 0) continue;
				sources.emplace_back(x, y);
			}
		}
	}
	return sources;
}

/** Valley heads on the plains away from the ranges: main river heads first, then streams. */
struct PlainsPicks {
	std::vector<int32_t> rivers;
	std::vector<int32_t> streams;
};

/** Lowers each cell of @p dist to its distance from the valley path running from @p source to the sea, out to @p reach tiles. */
void MarkPath(const LandField &field, const std::vector<int32_t> &parent, int32_t source, float reach, Grid &dist)
{
	using Open = std::pair<float, int32_t>;
	std::priority_queue<Open, std::vector<Open>, std::greater<>> open;
	for (int32_t at = source; at >= 0 && field.water[at] != Water::Sea; at = parent[at]) {
		/* A lake on the path starts at 0 too, so only a land cell at 0 shows an earlier path marked the rest. */
		if (field.water[at] != Water::Land) continue;
		if (dist.v[at] == 0) break;
		dist.v[at] = 0;
		open.emplace(0.0f, at);
	}
	while (!open.empty()) {
		const auto [here_dist, here] = open.top();
		open.pop();
		if (here_dist > dist.v[here]) continue;
		const int x = here % field.w;
		const int y = here / field.w;
		for (const auto &[dx, dy] : EIGHT_NEIGHBOURS) {
			if (!field.Inside(x + dx, y + dy)) continue;
			const int32_t next = (y + dy) * field.w + x + dx;
			const float via = here_dist + ((dx != 0 && dy != 0) ? std::numbers::sqrt2_v<float> : 1.0f);
			if (via > reach || via >= dist.v[next]) continue;
			dist.v[next] = via;
			open.emplace(via, next);
		}
	}
}

/**
 * Picks valley heads where a plain lies far from every valley and water body, so wide plains get rivers too. Each head
 * is the highest of TGP's ground among the driest cells outside the ranges. It stops when no cell lies @p reach tiles
 * dry.
 * @param field The field, its ranges raised.
 * @param parent Each cell's next cell toward the sea.
 * @param cost Each cell's path cost to the sea, FAR where the sea is out of reach.
 * @param broad TGP's broad relief.
 * @param reach Tiles a plain stays dry before it gets a head.
 * @param most Most heads to pick.
 * @param[in,out] dry Each cell's distance from the nearest valley or water, lowered for each head picked.
 * @return The heads picked.
 */
std::vector<int32_t> PickDryHeads(const LandField &field, const std::vector<int32_t> &parent, const std::vector<float> &cost,
		const Grid &broad, float reach, int most, Grid &dry)
{
	const float span = MapSpan(field.w, field.h);
	const int margin = EDGE_KEEP + static_cast<int>(PLAINS_EDGE * span);
	std::vector<int32_t> candidates;
	for (int y = margin; y < field.h - margin; y += PLAINS_SCAN) {
		for (int x = margin; x < field.w - margin; x += PLAINS_SCAN) {
			const int32_t i = y * field.w + x;
			if (field.water[i] == Water::Land && cost[i] < FAR_AWAY && field.mass.v[i] == 0) candidates.push_back(i);
		}
	}
	std::vector<int32_t> heads;
	for (int k = 0; k < most && !candidates.empty(); k++) {
		float driest = 0;
		for (int32_t i : candidates) driest = std::max(driest, dry.v[i]);
		if (driest < reach) break;

		int32_t pick = -1;
		for (int32_t i : candidates) {
			if (dry.v[i] < 0.7f * driest) continue;
			if (pick < 0 || broad.v[i] > broad.v[pick]) pick = i;
		}
		heads.push_back(pick);
		MarkPath(field, parent, pick, std::max(reach, PLAINS_RIVER_REACH * 1024.0f), dry);
		/* Dryness only falls, so a cell below the reach never qualifies again. */
		std::erase_if(candidates, [&](int32_t i) { return dry.v[i] < reach; });
	}
	return heads;
}

/**
 * Heads for the plains: main rivers where a plain lies far from every range valley and water body, then streams on
 * the hills between them.
 */
PlainsPicks PickPlainsHeads(const LandField &field, const std::vector<int32_t> &parent, const std::vector<float> &cost,
		const Grid &broad, const Grid &lake_dist, const std::vector<std::pair<int, int>> &range_sources)
{
	const float span = MapSpan(field.w, field.h);
	const float area = AreaScale(field.w, field.h);
	Grid dry = lake_dist;
	const float mark_reach = PLAINS_RIVER_REACH * 1024.0f;
	for (const auto &[sx, sy] : range_sources) {
		const int32_t at = sy * field.w + sx;
		if (cost[at] < FAR_AWAY) MarkPath(field, parent, at, mark_reach, dry);
	}
	PlainsPicks picks;
	picks.rivers = PickDryHeads(field, parent, cost, broad, PLAINS_RIVER_REACH * span, std::max(1, static_cast<int>(8 * area)), dry);
	picks.streams = PickDryHeads(field, parent, cost, broad, PLAINS_STREAM_REACH * span, std::max(1, static_cast<int>(40 * area)), dry);
	return picks;
}

/**
 * Carves a valley from each source down to the sea: a tree of cheapest 8-connected paths from the sea over land and
 * through lakes, where low land is cheap and mountains dear, so valleys follow TGP's lows, go round the ranges and
 * cross a kept lake to its outflow. Each diagonal step then splits in two, so water runs tile to tile. @p meander
 * bends paths across flat land. Each floor falls gently toward the water and widens downstream, and the land pulls
 * down to it over a broad shoulder.
 */
Valleys CarveValleys(LandField &field, const Grid &lake_dist, const Grid &meander, const Grid &broad, std::vector<std::pair<int, int>> sources)
{
	const int w = field.w;
	const int h = field.h;
	const size_t n = field.Size();
	Valleys valleys;
	valleys.parent.assign(n, -1);
	std::vector<float> cost(n, FAR_AWAY);
	using Open = std::pair<float, int32_t>;
	std::priority_queue<Open, std::vector<Open>, std::greater<>> open;
	for (size_t i = 0; i < n; i++) {
		if (field.water[i] != Water::Sea) continue;
		cost[i] = 0;
		open.emplace(0.0f, static_cast<int32_t>(i));
	}
	if (open.empty()) return valleys;

	/* A broad wander bends valleys over a hundred tiles, a mid one over tens and the meander over a few. */
	Grid wander = SmoothNoise(w, h, 48);
	Grid bends = SmoothNoise(w, h, 14);
	/* Straight and diagonal steps tie on every slant between them, so a per-tile jitter mixes them along the slant
	 * instead of drawing one straight run and one diagonal run. */
	const uint32_t jitter_seed = Random();
	const auto jitter = [&](int32_t i) {
		uint32_t v = static_cast<uint32_t>(i) * 0x9E3779B1u ^ jitter_seed;
		v ^= v >> 15;
		v *= 0x2C1B3C6Du;
		v ^= v >> 12;
		return static_cast<float>(v & 0xFFFF) / 65535.0f;
	};
	/* Up to 8 neighbours reach each cell, so its step cost is worked out once, in the wander's cells. */
	Grid step = std::move(wander);
	for (size_t i = 0; i < n; i++) {
		if (field.water[i] == Water::Lake) {
			step.v[i] = 0.3f;
			continue;
		}
		const float bend = std::exp(2.0f * step.v[i] + 1.0f * bends.v[i] + 0.4f * meander.v[i] + 0.6f * jitter(static_cast<int32_t>(i)));
		step.v[i] = bend * (1.0f + 4.0f * field.relief.v[i] + 30.0f * field.mass.v[i]);
	}
	bends.Drop();
	/* Diagonal steps let a path run at any angle, where a 4-connected search only draws long straight runs and corners. */
	while (!open.empty()) {
		const auto [here_cost, here] = open.top();
		open.pop();
		if (here_cost > cost[here]) continue;
		const int x = here % w;
		const int y = here / w;
		for (const auto &[dx, dy] : EIGHT_NEIGHBOURS) {
			const int nx = x + dx;
			const int ny = y + dy;
			if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
			const int32_t next = ny * w + nx;
			if (field.water[next] == Water::Sea) continue;
			/* A channel stamped at the map's edge loses its outer tiles, so valleys keep off the border. */
			if (nx < EDGE_KEEP || ny < EDGE_KEEP || nx >= w - EDGE_KEEP || ny >= h - EDGE_KEEP) continue;
			const float length = (dx != 0 && dy != 0) ? std::numbers::sqrt2_v<float> : 1.0f;
			const float via = here_cost + step.v[next] * length;
			if (via >= cost[next]) continue;
			cost[next] = via;
			valleys.parent[next] = here;
			open.emplace(via, next);
		}
	}

	const PlainsPicks plains = PickPlainsHeads(field, valleys.parent, cost, broad, lake_dist, sources);
	for (int32_t head : plains.rivers) sources.emplace_back(head % w, head / w);
	for (int32_t head : plains.streams) sources.emplace_back(head % w, head / w);
	valleys.wide_heads = plains.rivers;
	valleys.stream_heads = plains.streams;

	/* Water flows tile to tile, so each source's path is walked down the tree and each diagonal step split through a side
	 * cell, the one that carries straight on from the step before when it can, so a stream finds tiles to climb on. A
	 * walk joins where it meets an earlier one and never steps onto its own cells, so the flow holds no loop. */
	std::vector<int32_t> flow(n, -1);
	std::vector<int32_t> walk_of(n, -1);
	const auto is_set = [&](int32_t c) { return walk_of[c] >= 0 || field.water[c] == Water::Sea; };
	int diagonal_left = 0;
	for (size_t s = 0; s < sources.size(); s++) {
		const int32_t walk = static_cast<int32_t>(s);
		int32_t at = sources[s].second * w + sources[s].first;
		int in_dx = 0;
		int in_dy = 0;
		while (!is_set(at) && valleys.parent[at] >= 0) {
			walk_of[at] = walk;
			const int32_t p = valleys.parent[at];
			const int x = at % w;
			const int y = at / w;
			const int px = p % w;
			const int py = p / w;
			if (px == x || py == y) {
				if (walk_of[p] == walk) break;
				flow[at] = p;
				in_dx = px - x;
				in_dy = py - y;
				at = p;
				continue;
			}
			/* Side a steps across first, side b down. */
			const int32_t side_a = y * w + px;
			const int32_t side_b = py * w + x;
			const bool straight_a = in_dy == 0 && in_dx == px - x;
			const bool straight_b = in_dx == 0 && in_dy == py - y;
			const bool cheaper_a = cost[side_a] <= cost[side_b];
			const int32_t first = straight_a ? side_a : (straight_b ? side_b : (cheaper_a ? side_a : side_b));
			const int32_t second = first == side_a ? side_b : side_a;
			int32_t via = -1;
			for (int32_t side : {first, second}) {
				if (walk_of[side] == walk) continue;
				if (is_set(side) || walk_of[p] != walk) {
					via = side;
					break;
				}
			}
			if (via < 0) {
				diagonal_left++;
				break;
			}
			flow[at] = via;
			if (is_set(via)) break;
			walk_of[via] = walk;
			flow[via] = p;
			in_dx = px - via % w;
			in_dy = py - via / w;
			at = p;
		}
	}
	valleys.parent = std::move(flow);
	std::vector<int32_t>().swap(walk_of);
	if (diagonal_left > 0) Debug(map, 1, "Land pass: {} valley paths end where no side cell was free", diagonal_left);

	/* Each floor tile starts at minus its half width, so the propagated value is the distance past the floor's edge. */
	Grid gap(w, h, FAR_AWAY);
	for (const auto &[sx, sy] : sources) {
		int32_t at = sy * w + sx;
		/* Land the sea never reaches, ringed by lakes or the map edge, would sink a pit. */
		if (cost[at] == FAR_AWAY) continue;
		valleys.sources.push_back(at);
		for (int steps = 0; at >= 0 && field.water[at] != Water::Sea; steps++, at = valleys.parent[at]) {
			if (field.water[at] != Water::Land) continue;
			const float half_width = 2.0f + std::min(6.0f, steps / 50.0f);
			if (gap.v[at] <= -half_width) continue;
			gap.v[at] = -half_width;
		}
	}
	Propagate(gap, 1.0f, std::numbers::sqrt2_v<float>);

	/* The floor follows the water distance rather than each path's length, so it stays unbroken where two valleys meet. */
	for (size_t i = 0; i < n; i++) {
		const float floor = 1.0f + lake_dist.v[i] / VALLEY_RUN;
		if (gap.v[i] >= VALLEY_SHOULDER || field.land.v[i] <= floor) continue;
		/* High on a range the shoulder gives way, so a valley ends below the crest instead of cutting it. */
		const float keep = std::max(SmoothStep(0, VALLEY_SHOULDER, std::max(gap.v[i], 0.0f)), SmoothStep(0.3f, 0.8f, field.mass.v[i]));
		field.land.v[i] = floor + (field.land.v[i] - floor) * keep;
	}
	return valleys;
}

/** Tiles from the nearest sea cell. */
Grid SeaDistance(const LandField &field)
{
	Grid dist(field.w, field.h, FAR_AWAY);
	for (size_t i = 0; i < field.Size(); i++) {
		if (field.water[i] == Water::Sea) dist.v[i] = 0;
	}
	Propagate(dist, 1.0f, std::numbers::sqrt2_v<float>);
	return dist;
}

} // namespace

/**
 * Reshapes TGP's height field into fewer, bigger features: ranges with passes, wide plains between them, and valleys
 * falling to the sea, written to the field's land. Near the sea the relief flattens, so coast towns find room.
 */
RangeReport ShapeRanges(LandField &field, const Grid &meander)
{
	const int w = field.w;
	const int h = field.h;
	const Grid &tgp = field.tgp;
	const float tgp_peak = std::max(2.0f, *std::ranges::max_element(tgp.v));
	const LandShape shape = MakeShape(field);

	/* TGP's relief from 0 at level 1 to 1 at its peak, and its broad and mid-scale shapes. */
	Grid &relief = field.relief;
	for (size_t i = 0; i < relief.v.size(); i++) relief.v[i] = std::max(0.0f, tgp.v[i] - 1) / (tgp_peak - 1);
	Grid broad = Blurred(relief, 32, 2);
	Grid mid = Blurred(relief, 8, 2);
	float mid_mean = 0;
	for (float m : mid.v) mid_mean += m;
	mid_mean /= mid.v.size();
	Grid foot_shift = mid;
	for (float &s : foot_shift.v) s = (s - mid_mean) * 1.2f;

	/* The sea stage kept only big water, so every body raises a shore around it. */
	const Grid lake_dist = WaterDistance(tgp, LAKE_TILES);

	RangeReport report;
	report.wanted = RangeCount(w, h);
	const std::vector<Ridge> ridges = PlaceRidges(report.wanted, shape, lake_dist, broad);
	Grid crest_level(w, h, 0);
	std::vector<Ridge> raised = ridges;
	for (Ridge &spur : GrowSpurs(ridges, shape, lake_dist)) raised.push_back(std::move(spur));
	RaiseRidges(raised, foot_shift, shape.foot, crest_level, field.mass);
	raised = {};
	foot_shift.Drop();
	const Grid &mass = field.mass;

	Grid water_dist = WaterDistance(tgp, 1);
	Grid sea_dist = SeaDistance(field);
	Grid plains = PlainsMask(broad, tgp);
	Grid &land = field.land;
	for (size_t i = 0; i < land.v.size(); i++) {
		if (tgp.v[i] == 0) continue;
		const float shore = 1.0f + std::min(lake_dist.v[i] / COAST_RAMP, shape.plain);
		const float coast = 0.35f + 0.65f * SmoothStep(0, COAST_LOWLAND, sea_dist.v[i]);
		const float hills = shore + relief.v[i] * shape.hills * coast;
		const float flat = shore + relief.v[i] * shape.bumps;
		const float base = hills + (flat - hills) * plains.v[i];
		const float texture = (relief.v[i] - mid.v[i]) * shape.peak * 1.2f * mass.v[i];
		/* A range rises from the land at its foot, so its outline leaves no step where the plain sits low. */
		const float raised = base + std::max(0.0f, crest_level.v[i] - base) * mass.v[i] + texture;
		land.v[i] = std::min(raised, 1.0f + water_dist.v[i] * COAST_SLOPE);
	}
	mid.Drop();
	crest_level.Drop();
	water_dist.Drop();
	sea_dist.Drop();
	plains.Drop();

	const std::vector<std::pair<int, int>> sources = ValleySources(ridges, tgp);
	report.valleys = CarveValleys(field, lake_dist, meander, broad, sources);
	report.ranges = static_cast<int>(ridges.size());
	for (const Ridge &ridge : ridges) {
		for (size_t at : ridge.passes) report.pass_cells.emplace_back(static_cast<int>(ridge.x[at]), static_cast<int>(ridge.y[at]));
	}
	report.passes = static_cast<int>(report.pass_cells.size());
	return report;
}

} // namespace worldgen
