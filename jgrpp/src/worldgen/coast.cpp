/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file coast.cpp The land pass's sea stage (DESIGN.md World generation): a sea along one or two map sides with bays
 * where TGP's land lies low, open water round the island groups, one or two sea arms reaching inland, and only a few
 * of TGP's lakes kept, the rest filled to the land round them.
 */

#include "../stdafx.h"
#include "coast.h"
#include "land_pass.h"
#include "../core/random_func.hpp"
#include "../settings_type.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <tuple>

#include "../safeguards.h"

namespace worldgen {

namespace {

/** Fewest cells of a TGP lake the stage keeps. */
constexpr size_t LAKE_TILES = 256;
/** Fewest cells of a lake kept on the plains, so those few are big. */
constexpr size_t PLAINS_LAKE_TILES = 1200;
/** Fewest cells from a kept plains lake to the sea. */
constexpr float PLAINS_LAKE_INLAND = 40.0f;
/** Most tiles of a kept plains lake, since a bigger one reads as an inland sea. */
constexpr size_t PLAINS_LAKE_MAX = 6000;
/** Fewest cells between a kept lake and the map edge, where it would read as sea. */
constexpr int LAKE_EDGE = 8;
/** Cells along the coast between two knots of its depth, so bays and headlands come this far apart. */
constexpr size_t COAST_KNOT = 96;

bool IsAlong(Side side)
{
	return side == Side::XLow || side == Side::XHigh;
}

/** Cells across the map from @p side to the opposite one. */
float Across(Side side, const LandField &field)
{
	return IsAlong(side) ? field.w : field.h;
}

/** Heading from @p side into the land, in radians. */
float Inward(Side side)
{
	switch (side) {
		case Side::XLow: return 0;
		case Side::XHigh: return std::numbers::pi_v<float>;
		case Side::YLow: return std::numbers::pi_v<float> / 2;
		default: return -std::numbers::pi_v<float> / 2;
	}
}


/** TGP's relief from 0 at level 1 and on water to 1 at its peak. */
Grid TgpRelief(const LandField &field)
{
	const float tgp_peak = std::max(2.0f, *std::ranges::max_element(field.tgp.v));
	Grid relief(field.w, field.h, 0);
	for (size_t i = 0; i < relief.v.size(); i++) relief.v[i] = std::max(0.0f, field.tgp.v[i] - 1) / (tgp_peak - 1);
	return relief;
}

/** The coast along each side: sea out to a depth that rises and falls along it, deeper where TGP's land lies low. */
void DrawCoasts(const LandField &field, const std::vector<Side> &sides, const Grid &broad, const Grid &mid, const Grid &meander, std::vector<uint8_t> &sea)
{
	float broad_mean = 0;
	size_t land = 0;
	for (size_t i = 0; i < field.Size(); i++) {
		if (field.tgp.v[i] == 0) continue;
		broad_mean += broad.v[i];
		land++;
	}
	broad_mean /= std::max<size_t>(1, land);

	for (Side side : sides) {
		const float base = Clamp(0.06f * Across(side, field), 12.0f, 80.0f);
		const std::vector<float> profile = RandomProfile(SideLength(side, field.w, field.h), COAST_KNOT, 0.4f, 1.6f);
		const float deepest = base * 2.6f + 16.0f;
		for (int y = 0; y < field.h; y++) {
			for (int x = 0; x < field.w; x++) {
				const float depth = SideDepth(side, field.w, field.h, x, y);
				if (depth > deepest) continue;
				const size_t i = static_cast<size_t>(y) * field.w + x;
				const float low = Clamp(140.0f * (broad_mean - broad.v[i]), -0.8f * base, base);
				const float wiggle = Clamp(40.0f * (mid.v[i] - broad.v[i]), -10.0f, 10.0f) + 6.0f * meander.v[i];
				const float reach = base * profile[static_cast<size_t>(SideAlong(side, x, y))] + low + wiggle;
				if (depth < reach) sea[i] = 1;
			}
		}
	}
}

/**
 * Opens the water round each island group: every mainland cell within a bridge's reach of an island goes under, and a
 * wavy margin past that rounds the gulf.
 */
void ClearIslandWaters(const LandField &field, const std::vector<IslandGroup> &groups, const Grid &meander, std::vector<uint8_t> &sea, Grid &island_dist)
{
	if (groups.empty()) return;
	Grid square(field.w, field.h, FAR_AWAY);
	VisitIslandCells(groups, field.w, field.h, [&](int x, int y, size_t, const Island &, float) {
		square.at(x, y) = 0;
		island_dist.at(x, y) = 0;
	});
	Propagate(square, 1.0f, 1.0f);
	Propagate(island_dist, 1.0f, std::numbers::sqrt2_v<float>);

	const float gap = static_cast<float>(IslandGap());
	for (size_t i = 0; i < sea.size(); i++) {
		/* A bridge runs along a row or column, so the square distance is the rule and the round one only shapes the gulf. */
		if (square.v[i] <= gap || island_dist.v[i] < gap * 1.15f + 18.0f + 12.0f * meander.v[i]) sea[i] = 1;
	}
}

/** Stamps a disk of sea of @p radius cells round @p cx, @p cy. */
void StampSea(const LandField &field, float cx, float cy, float radius, std::vector<uint8_t> &sea)
{
	const int x0 = std::max(0, static_cast<int>(cx - radius));
	const int y0 = std::max(0, static_cast<int>(cy - radius));
	const int x1 = std::min(field.w - 1, static_cast<int>(cx + radius) + 1);
	const int y1 = std::min(field.h - 1, static_cast<int>(cy + radius) + 1);
	for (int y = y0; y <= y1; y++) {
		for (int x = x0; x <= x1; x++) {
			if (std::hypot(x - cx, y - cy) <= radius) sea[static_cast<size_t>(y) * field.w + x] = 1;
		}
	}
}

/**
 * Sea arms: each leaves the coast away from the island waters and reaches inland, bending toward TGP's low land and
 * narrowing from a broad mouth to a slim head.
 * @return The arms drawn.
 */
int DrawArms(const LandField &field, const std::vector<Side> &sides, const Grid &broad, const Grid &meander, const Grid &island_dist, std::vector<uint8_t> &sea)
{
	if (sides.empty()) return 0;
	const int count = ScaledCount(1.0f + RandomRange(2), field.w, field.h);
	const float span = MapSpan(field.w, field.h);
	const float clear_of_islands = IslandGap() * 1.6f + 40.0f;
	const float edge = 24.0f;
	int drawn = 0;
	for (int a = 0; a < count; a++) {
		for (int attempt = 0; attempt < 32; attempt++) {
			const Side side = sides[RandomRange(static_cast<uint32_t>(sides.size()))];
			const float along = RandomBetween(0.15f, 0.85f) * SideLength(side, field.w, field.h);
			const float across = Across(side, field);
			float depth = 0;
			float x;
			float y;
			std::tie(x, y) = SidePoint(side, field.w, field.h, depth, along);
			while (depth < across * 0.4f && sea[static_cast<size_t>(y) * field.w + static_cast<size_t>(x)] != 0) {
				depth++;
				std::tie(x, y) = SidePoint(side, field.w, field.h, depth, along);
			}
			if (depth >= across * 0.4f || island_dist.Sample(x, y) < clear_of_islands) continue;

			const float normal = Inward(side);
			const float length = span * RandomBetween(0.12f, 0.25f);
			const float mouth = RandomBetween(16, 24);
			const float head = RandomBetween(5, 8);
			float heading = normal;
			for (float s = 0; s < length; s += 2) {
				const float left = broad.Sample(x + std::cos(heading + 0.35f) * 24, y + std::sin(heading + 0.35f) * 24);
				const float right = broad.Sample(x + std::cos(heading - 0.35f) * 24, y + std::sin(heading - 0.35f) * 24);
				/* Level land on both sides leaves the heading alone, or a flat map's arm runs off in a straight line. */
				const float lean = left < right ? 0.06f : left > right ? -0.06f : 0.0f;
				heading += lean + RandomBetween(-0.05f, 0.05f);
				heading = normal + Clamp(heading - normal, -1.0f, 1.0f);
				x += std::cos(heading) * 2;
				y += std::sin(heading) * 2;
				if (x < edge || y < edge || x >= field.w - edge || y >= field.h - edge) break;
				const float radius = (mouth + (head - mouth) * s / length) / 2;
				StampSea(field, x, y, radius * (1.0f + 0.2f * meander.Sample(x, y)), sea);
			}
			drawn++;
			break;
		}
	}
	return drawn;
}

/** Keeps only the sea that joins the open sea at the chosen sides, so no stray pocket of it lies inland. */
void KeepOpenSea(const LandField &field, const std::vector<Side> &sides, std::vector<uint8_t> &sea)
{
	std::vector<int32_t> open;
	std::vector<uint8_t> reached(sea.size(), 0);
	for (int y = 0; y < field.h; y++) {
		for (int x = 0; x < field.w; x++) {
			const size_t i = static_cast<size_t>(y) * field.w + x;
			if (sea[i] == 0) continue;
			const bool at_side = std::ranges::any_of(sides, [&](Side side) { return SideDepth(side, field.w, field.h, x, y) < 2; });
			if (!at_side) continue;
			reached[i] = 1;
			open.push_back(static_cast<int32_t>(i));
		}
	}
	for (size_t k = 0; k < open.size(); k++) {
		const int x = open[k] % field.w;
		const int y = open[k] / field.w;
		for (const auto &[dx, dy] : NEIGHBOURS) {
			if (!field.Inside(x + dx, y + dy)) continue;
			const int32_t next = (y + dy) * field.w + x + dx;
			if (sea[next] == 0 || reached[next] != 0) continue;
			reached[next] = 1;
			open.push_back(next);
		}
	}
	sea = std::move(reached);
}

/** Mountain basin and plains lakes the knob keeps, counted on a 1024 map. */
std::pair<int, int> LakeCounts(const LandField &field)
{
	static const float mountain[] = {0, 2, 4};
	static const float plains[] = {0, 1, 2};
	const uint8_t knob = std::min<uint8_t>(_settings_game.game_creation.lake_amount, LA_NORMAL);
	return {ScaledCount(mountain[knob], field.w, field.h), ScaledCount(plains[knob], field.w, field.h)};
}

/**
 * Joins each TGP water body that touches the sea to it, keeps the biggest lakes in mountain basins and on the plains
 * as the knob asks, and fills the rest to the mean height of their shore.
 */
void SortLakes(LandField &field, const Grid &broad, std::vector<uint8_t> &sea, std::vector<uint8_t> &lake, SeaReport &report)
{
	const int w = field.w;
	std::vector<int32_t> label;
	const auto bodies = LabelBodies(field.w, field.h, [&](size_t i) { return field.tgp.v[i] == 0; }, label);
	const auto touches_sea = [&](const std::vector<int32_t> &body) {
		return std::ranges::any_of(body, [&](int32_t i) {
			const int x = i % w;
			const int y = i / w;
			if (sea[i] != 0) return true;
			return std::ranges::any_of(NEIGHBOURS, [&](const auto &d) {
				return field.Inside(x + d.first, y + d.second) && sea[(y + d.second) * w + x + d.first] != 0;
			});
		});
	};

	std::vector<size_t> inland;
	for (size_t b = 0; b < bodies.size(); b++) {
		if (!touches_sea(bodies[b])) {
			inland.push_back(b);
			continue;
		}
		for (int32_t i : bodies[b]) sea[i] = 1;
	}

	Grid sea_dist(field.w, field.h, FAR_AWAY);
	for (size_t i = 0; i < sea.size(); i++) {
		if (sea[i] != 0) sea_dist.v[i] = 0;
	}
	Propagate(sea_dist, 1.0f, std::numbers::sqrt2_v<float>);

	std::vector<float> land_broad;
	for (size_t i = 0; i < field.Size(); i += 7) {
		if (field.tgp.v[i] > 0 && sea[i] == 0) land_broad.push_back(broad.v[i]);
	}
	float highland = FAR_AWAY;
	if (!land_broad.empty()) {
		const size_t at = land_broad.size() * 65 / 100;
		std::nth_element(land_broad.begin(), land_broad.begin() + at, land_broad.end());
		highland = land_broad[at];
	}

	/* Biggest first, so the knob keeps the largest of each kind. */
	std::ranges::stable_sort(inland, [&](size_t a, size_t b) { return bodies[a].size() > bodies[b].size(); });
	auto [mountain_left, plains_left] = LakeCounts(field);
	for (size_t b : inland) {
		const std::vector<int32_t> &body = bodies[b];
		float basin = 0;
		float nearest_sea = FAR_AWAY;
		int nearest_edge = INT32_MAX;
		for (int32_t i : body) {
			basin += broad.v[i];
			nearest_sea = std::min(nearest_sea, sea_dist.v[i]);
			nearest_edge = std::min({nearest_edge, i % w, i / w, w - 1 - i % w, field.h - 1 - i / w});
		}
		basin /= body.size();
		const bool inland_enough = nearest_edge >= LAKE_EDGE;
		const bool mountain = inland_enough && body.size() >= LAKE_TILES && basin >= highland;
		const bool plains = inland_enough && !mountain && body.size() >= PLAINS_LAKE_TILES && body.size() <= PLAINS_LAKE_MAX && nearest_sea >= PLAINS_LAKE_INLAND;
		if (mountain && mountain_left > 0) {
			mountain_left--;
			report.mountain_lakes++;
			for (int32_t i : body) lake[i] = 1;
			continue;
		}
		if (plains && plains_left > 0) {
			plains_left--;
			report.plains_lakes++;
			for (int32_t i : body) lake[i] = 1;
			continue;
		}

		float shore = 0;
		int shore_cells = 0;
		for (int32_t i : body) {
			const int x = i % w;
			const int y = i / w;
			for (const auto &[dx, dy] : NEIGHBOURS) {
				if (!field.Inside(x + dx, y + dy)) continue;
				const int32_t next = (y + dy) * w + x + dx;
				if (label[next] == static_cast<int32_t>(b) || sea[next] != 0) continue;
				shore += field.tgp.v[next];
				shore_cells++;
			}
		}
		const float level = std::max(1.0f, std::round(shore / std::max(1, shore_cells)));
		for (int32_t i : body) field.tgp.v[i] = level;
		report.filled++;
	}
}

} // namespace

/**
 * Picks the sea's sides: the one where TGP's land lies lowest, from the seed's spread, and at times the lower of its
 * two neighbours too, so the sea wraps a corner. Many island groups always take two sides.
 */
std::vector<Side> PickSeaSides(const LandField &field)
{
	const Grid relief = TgpRelief(field);
	static const Side all[] = {Side::XLow, Side::XHigh, Side::YLow, Side::YHigh};
	std::array<float, 4> score{};
	for (size_t s = 0; s < 4; s++) {
		const float band = std::max(16.0f, 0.15f * Across(all[s], field));
		float sum = 0;
		size_t cells = 0;
		for (int y = 0; y < field.h; y += 3) {
			for (int x = 0; x < field.w; x += 3) {
				if (SideDepth(all[s], field.w, field.h, x, y) >= band) continue;
				sum += relief.at(x, y);
				cells++;
			}
		}
		score[s] = sum / std::max<size_t>(1, cells) * RandomBetween(0.7f, 1.3f);
	}

	const size_t first = std::ranges::min_element(score) - score.begin();
	std::vector<Side> sides{all[first]};
	const size_t a = IsAlong(all[first]) ? 2 : 0;
	const size_t second = score[a] <= score[a + 1] ? a : a + 1;
	const bool wrap = RandomRange(2) == 1 || _settings_game.game_creation.island_groups >= IG_MANY;
	if (wrap) sides.push_back(all[second]);
	return sides;
}

/**
 * Draws the sea and sorts TGP's water, then writes both into the field: sea and kept lakes at height 0, filled lakes
 * at their shore's height. The island groups' cells stay sea here, and the islands stage raises them.
 */
SeaReport ShapeSea(LandField &field, const std::vector<Side> &sides, const std::vector<IslandGroup> &groups, const Grid &meander)
{
	SeaReport report;
	Grid broad = TgpRelief(field);
	const Grid mid = Blurred(broad, 8, 2);
	broad = Blurred(broad, 32, 2);
	std::vector<uint8_t> sea(field.Size(), 0);
	DrawCoasts(field, sides, broad, mid, meander, sea);
	Grid island_dist(field.w, field.h, FAR_AWAY);
	ClearIslandWaters(field, groups, meander, sea, island_dist);
	report.arms = DrawArms(field, sides, broad, meander, island_dist, sea);
	island_dist.Drop();
	KeepOpenSea(field, sides, sea);

	std::vector<uint8_t> lake(field.Size(), 0);
	SortLakes(field, broad, sea, lake, report);

	size_t sea_cells = 0;
	for (size_t i = 0; i < field.Size(); i++) {
		if (sea[i] != 0) {
			field.tgp.v[i] = 0;
			field.water[i] = Water::Sea;
			sea_cells++;
		} else if (lake[i] != 0) {
			field.water[i] = Water::Lake;
		}
	}
	report.sea_share = static_cast<float>(sea_cells) / field.Size();
	return report;
}

} // namespace worldgen
