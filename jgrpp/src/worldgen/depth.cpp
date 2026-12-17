/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file depth.cpp World generation's water depth (DESIGN.md Water depth), the engine port of
 * tools/worldgen/depth_model.py. It runs once the map's sea and rivers exist: a shelf off every coast, deep water past
 * it, rivers by kind and height, and a channel scoured from each river mouth to water as deep as the river.
 */

#include "../stdafx.h"
#include "depth.h"
#include "field.h"
#include "land_pass.h"
#include "../core/random_func.hpp"
#include "../debug.h"
#include "../map_func.h"
#include "../tile_map.h"
#include "../water_depth.h"
#include "../pathfinder/water_regions.h"
#include "../water_map.h"

#include <algorithm>
#include <chrono>
#include <climits>
#include <cmath>
#include <functional>
#include <numbers>
#include <queue>

#include "../safeguards.h"

namespace worldgen {

namespace {

/** What a cell holds, as bits. */
enum CellBit : uint8_t {
	CB_WATER = 1 << 0,
	CB_RIVER = 1 << 1,
	CB_STREAM = 1 << 2,  ///< A river one tile wide.
	CB_RAISED = 1 << 3,  ///< Water above sea level.
	CB_SHELF = 1 << 4,   ///< A coast cell whose shelf width is worked out.
	CB_BAY = 1 << 5,     ///< A coast cell in a bay, where tidal flats run up to the land.
	CB_MOUTH = 1 << 6,
	CB_SEEN = 1 << 7,
};

constexpr float SHELF_EDGE = 14.0f;     ///< Metres at the shelf's outer edge.
constexpr float FLOOR_DROP = 16.0f;     ///< Metres the floor falls past the shelf, toward 30 m.
constexpr float SHORE_FERRY = 3.5f;     ///< The tile off a shore outside the bays keeps a ferry's depth.
constexpr float BAY_SHARE = 0.38f;      ///< A coast with less water round it is a bay.
constexpr float RIVER_NEAR_SEA = 8.0f;
constexpr float RIVER_UPSTREAM = 4.5f;
constexpr float RAISED_WATER = 3.5f;
constexpr float STREAM = 2.0f;
constexpr float OPEN_SEA_TILES = 6.0f;  ///< Water this far from land is open sea.
constexpr float NEAR_SEA_TILES = 24.0f; ///< A main river this close to open sea runs deep.
constexpr int SHARE_RADIUS = 8;         ///< The disc the water share round a coast cell is counted in.
constexpr int HILLS_RADIUS = 8;
constexpr int MOUTH_WINDOW = 48;        ///< How far a mouth's channel search looks.
constexpr float FAR_SQUARED = 1e18f;
constexpr float CHANNEL_WIDE = 3.5f;    ///< Water with none farther than this from land within CHANNEL_RADIUS is a river.
constexpr int CHANNEL_RADIUS = 10;
constexpr float NARROW_WIDE = 2.5f;     ///< The same test, closer in, catches a river's lower reach by the sea.
constexpr int NARROW_RADIUS = 3;

/** How a sea level cell is a river: in a channel it runs river depth, in a narrow at least that. */
enum RiverKind : uint8_t {
	RK_NONE,
	RK_CHANNEL,
	RK_NARROW,
};

/** Band edges in decimetres. */
constexpr std::array<uint8_t, 3> BAND_EDGES = {30, 70, 120};

/** Each map cell's bits. The map's void edge tiles take the tile inside them, so the sea has no false coast there. */
std::vector<uint8_t> MapCells(int w, int h)
{
	std::vector<uint8_t> cell(static_cast<size_t>(w) * h, 0);
	for (uint32_t i = 0; i < cell.size(); i++) {
		const TileIndex t(i);
		if (!HasTileWaterGround(t)) continue;
		uint8_t bits = CB_WATER;
		if (GetWaterClass(t) == WaterClass::River) bits |= CB_RIVER;
		if (GetTileZ(t) > 0) bits |= CB_RAISED;
		cell[i] = bits;
	}
	/* Sea on the border without freeform edges is real water beside the land, so only void tiles copy. */
	const auto copy = [&](size_t edge, size_t inner) {
		if (IsTileType(TileIndex(static_cast<uint32_t>(edge)), TileType::Void)) cell[edge] = cell[inner];
	};
	for (int x = 0; x < w; x++) {
		copy(x, static_cast<size_t>(w) + x);
		copy(static_cast<size_t>(h - 1) * w + x, static_cast<size_t>(h - 2) * w + x);
	}
	for (int y = 0; y < h; y++) {
		const size_t row = static_cast<size_t>(y) * w;
		copy(row, row + 1);
		copy(row + w - 1, row + w - 2);
	}
	return cell;
}

/** Marks each river cell that lies in no 2x2 block of water, a stream one tile wide. */
void MarkStreams(int w, int h, std::vector<uint8_t> &cell)
{
	const auto water = [&](int x, int y) {
		return x >= 0 && y >= 0 && x < w && y < h && (cell[static_cast<size_t>(y) * w + x] & CB_WATER) != 0;
	};
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			uint8_t &c = cell[static_cast<size_t>(y) * w + x];
			if ((c & CB_RIVER) == 0) continue;
			bool wide = false;
			for (int ox = -1; ox <= 0 && !wide; ox++) {
				for (int oy = -1; oy <= 0 && !wide; oy++) {
					wide = water(x + ox, y + oy) && water(x + ox + 1, y + oy) && water(x + ox, y + oy + 1) && water(x + ox + 1, y + oy + 1);
				}
			}
			if (!wide) c |= CB_STREAM;
		}
	}
}

/**
 * Exact squared Euclidean distance from each cell to the nearest cell @p source picks (Felzenszwalb and Huttenlocher),
 * in two linear sweeps. @p nearest, when given, gets that source cell's index.
 */
std::vector<float> SquaredDistance(int w, int h, const std::function<bool(size_t)> &source, std::vector<uint32_t> *nearest)
{
	constexpr uint16_t NONE = UINT16_MAX;
	const size_t n = static_cast<size_t>(w) * h;
	std::vector<uint16_t> row(n);
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			const size_t i = static_cast<size_t>(y) * w + x;
			row[i] = source(i) ? static_cast<uint16_t>(y) : (y > 0 ? row[i - w] : NONE);
		}
	}
	for (int y = h - 2; y >= 0; y--) {
		for (int x = 0; x < w; x++) {
			const size_t i = static_cast<size_t>(y) * w + x;
			const uint16_t below = row[i + w];
			if (below == NONE) continue;
			if (row[i] == NONE || below - y < y - row[i]) row[i] = below;
		}
	}

	std::vector<float> dist(n, FAR_SQUARED);
	if (nearest != nullptr) nearest->assign(n, 0);
	std::vector<double> f(w);
	std::vector<int> v(w);
	std::vector<double> z(w + 1);
	for (int y = 0; y < h; y++) {
		const size_t base = static_cast<size_t>(y) * w;
		int k = -1;
		for (int q = 0; q < w; q++) {
			if (row[base + q] == NONE) continue;
			const double dy = y - row[base + q];
			f[q] = dy * dy;
			if (k < 0) {
				k = 0;
				v[0] = q;
				z[0] = -1e300;
				z[1] = 1e300;
				continue;
			}
			double s;
			for (;;) {
				const int p = v[k];
				s = ((f[q] + double(q) * q) - (f[p] + double(p) * p)) / (2.0 * (q - p));
				if (s > z[k]) break;
				k--;
			}
			k++;
			v[k] = q;
			z[k] = s;
			z[k + 1] = 1e300;
		}
		if (k < 0) continue;
		int j = 0;
		for (int q = 0; q < w; q++) {
			while (z[j + 1] < q) j++;
			const int p = v[j];
			const double dx = q - p;
			dist[base + q] = static_cast<float>(dx * dx + f[p]);
			if (nearest != nullptr) (*nearest)[base + q] = static_cast<uint32_t>(row[base + p]) * w + p;
		}
	}
	return dist;
}

/** Smooth noise with a spread of 1, kept on a grid @p step tiles apart and blurred there, so features span many tiles. */
struct CoarseNoise {
	int step;
	Grid grid;

	CoarseNoise(int w, int h, int step, int radius, int passes) : step(step), grid(w / step + 2, h / step + 2, 0)
	{
		for (float &n : this->grid.v) n = RandomUnit() * 2.0f - 1.0f;
		this->grid = Blurred(this->grid, radius, passes);
		double sum = 0;
		double squares = 0;
		for (float n : this->grid.v) {
			sum += n;
			squares += double(n) * n;
		}
		const double mean = sum / this->grid.v.size();
		const double spread = std::sqrt(std::max(1e-12, squares / this->grid.v.size() - mean * mean));
		for (float &n : this->grid.v) n = static_cast<float>((n - mean) / spread);
	}

	float Sample(int x, int y) const
	{
		const float fx = static_cast<float>(x) / this->step;
		const float fy = static_cast<float>(y) / this->step;
		const int ix = static_cast<int>(fx);
		const int iy = static_cast<int>(fy);
		const float tx = fx - ix;
		const float ty = fy - iy;
		const float top = this->grid.at(ix, iy) * (1 - tx) + this->grid.at(ix + 1, iy) * tx;
		const float bottom = this->grid.at(ix, iy + 1) * (1 - tx) + this->grid.at(ix + 1, iy + 1) * tx;
		return top * (1 - ty) + bottom * ty;
	}
};

/** The depth model's state over one map. */
struct DepthField {
	int w;
	int h;
	std::vector<uint8_t> cell;
	std::vector<float> dist;      ///< Tiles from water to the nearest land. Land cells on the coast hold their shelf width.
	std::vector<uint32_t> nearest; ///< Each water cell's nearest land cell.

	size_t Index(int x, int y) const { return static_cast<size_t>(y) * this->w + x; }

	/** The shelf width off coast cell @p c, worked out at its first ask, by the water round it, the hills behind it and @p along. */
	float Shelf(uint32_t c, const CoarseNoise &along)
	{
		if ((this->cell[c] & CB_SHELF) != 0) return this->dist[c];
		const int x = c % this->w;
		const int y = c / this->w;
		int disc = 0;
		int water = 0;
		int hills = 0;
		for (int dy = -SHARE_RADIUS; dy <= SHARE_RADIUS; dy++) {
			const int yy = Clamp(y + dy, 0, this->h - 1);
			for (int dx = -SHARE_RADIUS; dx <= SHARE_RADIUS; dx++) {
				const int xx = Clamp(x + dx, 0, this->w - 1);
				const uint8_t bits = this->cell[this->Index(xx, yy)];
				if (dx * dx + dy * dy <= SHARE_RADIUS * SHARE_RADIUS) {
					disc++;
					if ((bits & CB_WATER) != 0) water++;
				}
				const bool inside = xx == x + dx && yy == y + dy && std::abs(dx) <= HILLS_RADIUS && std::abs(dy) <= HILLS_RADIUS;
				if (inside && (bits & CB_WATER) == 0) hills = std::max<int>(hills, TileHeight(TileXY(xx, yy)));
			}
		}
		const float share = static_cast<float>(water) / disc;
		const float shelf = 12.0f * std::exp2((0.5f - share) * 4.0f) * std::exp2(-(hills - 2) * 0.35f) * std::exp2(1.6f * along.Sample(x, y));
		this->dist[c] = std::clamp(shelf, 1.5f, 40.0f);
		this->cell[c] |= CB_SHELF;
		if (share < BAY_SHARE) this->cell[c] |= CB_BAY;
		return this->dist[c];
	}
};

uint8_t Decimetres(float metres)
{
	return static_cast<uint8_t>(std::clamp<long>(std::lround(metres * 10.0f), 5, WATER_DEPTH_MAX));
}

/** Lays the sea floor: the shelf off the nearest coast, the deep floor past it, the shore tile and the sand banks. */
void ShapeSeaFloor(DepthField &field)
{
	const CoarseNoise along(field.w, field.h, 4, 6, 3);
	const CoarseNoise ripple(field.w, field.h, 2, 1, 6);
	const CoarseNoise banks(field.w, field.h, 2, 1, 6);
	for (int y = 0; y < field.h; y++) {
		for (int x = 0; x < field.w; x++) {
			const size_t i = field.Index(x, y);
			if ((field.cell[i] & CB_WATER) == 0) continue;
			const float d = field.dist[i];
			const uint32_t coast = field.nearest[i];
			const float shelf = field.Shelf(coast, along);
			float depth = d < shelf ? SHELF_EDGE * std::pow(d / shelf, 0.8f) : SHELF_EDGE + FLOOR_DROP * (1.0f - std::exp(-(d - shelf) / 5.0f));
			depth += 1.2f * ripple.Sample(x, y) * std::clamp(d / 3.0f, 0.0f, 1.0f);
			if (d <= 1.5f && (field.cell[coast] & CB_BAY) == 0) depth = std::max(depth, SHORE_FERRY);
			if (d > 4 && d < shelf * 0.9f && shelf > 10) {
				const float bank = std::clamp((banks.Sample(x, y) - 2.0f) / 0.5f, 0.0f, 1.0f);
				depth *= 1.0f - 0.8f * bank;
			}
			SetWaterDepth(TileIndex(static_cast<uint32_t>(i)), Decimetres(depth));
		}
	}
}

/** Marks with 1 each cell within @p radius tiles, on both axes, of a cell @p source picks. */
std::vector<uint8_t> SquareNear(int w, int h, const std::function<bool(size_t)> &source, int radius)
{
	std::vector<uint8_t> across(static_cast<size_t>(w) * h, 0);
	for (int y = 0; y < h; y++) {
		const size_t row = static_cast<size_t>(y) * w;
		int last = INT_MIN / 2;
		for (int x = 0; x < w + radius; x++) {
			if (x < w && source(row + x)) last = x;
			if (x - radius >= 0 && x - last <= 2 * radius) across[row + x - radius] = 1;
		}
	}
	std::vector<uint8_t> near(across.size(), 0);
	for (int x = 0; x < w; x++) {
		int last = INT_MIN / 2;
		for (int y = 0; y < h + radius; y++) {
			if (y < h && across[static_cast<size_t>(y) * w + x] != 0) last = y;
			if (y - radius >= 0 && y - last <= 2 * radius) near[static_cast<size_t>(y - radius) * w + x] = 1;
		}
	}
	return near;
}

/**
 * Sets river and raised water depths. Water with no wide water near it is a river or a strait and runs river depth,
 * 8 m near open sea and 4.5 m above. Water above sea level runs 3.5 m and streams 2 m. Marks the river cells.
 */
void ShapeRivers(DepthField &field)
{
	const int w = field.w;
	const int h = field.h;
	const auto water_beyond = [&](float tiles) {
		return [&field, tiles](size_t i) { return (field.cell[i] & CB_WATER) != 0 && field.dist[i] > tiles; };
	};
	std::vector<uint8_t> kind(field.cell.size(), RK_NONE);
	bool any_river = false;
	{
		const std::vector<uint8_t> wide_near = SquareNear(w, h, water_beyond(CHANNEL_WIDE), CHANNEL_RADIUS);
		const std::vector<uint8_t> broad_near = SquareNear(w, h, water_beyond(NARROW_WIDE), NARROW_RADIUS);
		for (size_t i = 0; i < field.cell.size(); i++) {
			uint8_t &bits = field.cell[i];
			if ((bits & (CB_WATER | CB_RAISED)) != CB_WATER) continue;
			if (wide_near[i] == 0) {
				kind[i] = RK_CHANNEL;
			} else if (broad_near[i] == 0 || (bits & CB_RIVER) != 0) {
				kind[i] = RK_NARROW;
			} else {
				continue;
			}
			bits |= CB_RIVER;
			any_river |= (bits & CB_STREAM) == 0;
		}
	}

	std::vector<float> sea;
	if (any_river) {
		sea = SquaredDistance(w, h, [&](size_t i) {
			return (field.cell[i] & (CB_WATER | CB_RIVER | CB_RAISED)) == CB_WATER && field.dist[i] >= OPEN_SEA_TILES;
		}, nullptr);
	}
	for (size_t i = 0; i < field.cell.size(); i++) {
		const uint8_t bits = field.cell[i];
		if ((bits & CB_WATER) == 0) continue;
		const TileIndex t(static_cast<uint32_t>(i));
		if ((bits & CB_STREAM) != 0) {
			SetWaterDepth(t, Decimetres(STREAM));
		} else if ((bits & CB_RAISED) != 0) {
			SetWaterDepth(t, Decimetres(RAISED_WATER));
		} else if (kind[i] != RK_NONE) {
			const uint8_t river = Decimetres(sea[i] <= NEAR_SEA_TILES * NEAR_SEA_TILES ? RIVER_NEAR_SEA : RIVER_UPSTREAM);
			SetWaterDepth(t, kind[i] == RK_CHANNEL ? river : std::max(GetWaterDepth(t), river));
		}
	}
}

/**
 * Scours a channel 3 tiles wide from each main river mouth, the shortest way over water, to water as deep as the river.
 * @return The mouths and the tiles carved.
 */
std::pair<int, int> CarveMouths(DepthField &field)
{
	const int w = field.w;
	const int h = field.h;
	const auto is_main = [&](uint8_t bits) { return (bits & (CB_RIVER | CB_STREAM | CB_RAISED)) == CB_RIVER; };
	const auto is_open = [&](uint8_t bits) { return (bits & (CB_WATER | CB_RIVER)) == CB_WATER; };
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			uint8_t &bits = field.cell[field.Index(x, y)];
			if (!is_main(bits)) continue;
			bool off_open = false;
			for (int dy = -2; dy <= 2 && !off_open; dy++) {
				for (int dx = std::abs(dy) - 2; dx <= 2 - std::abs(dy) && !off_open; dx++) {
					const int xx = x + dx;
					const int yy = y + dy;
					off_open = xx >= 0 && yy >= 0 && xx < w && yy < h && is_open(field.cell[field.Index(xx, yy)]);
				}
			}
			if (off_open) bits |= CB_MOUTH;
		}
	}

	int mouths = 0;
	int carved = 0;
	const int side = 2 * MOUTH_WINDOW + 1;
	std::vector<float> cost(static_cast<size_t>(side) * side);
	std::vector<int32_t> from(cost.size());
	std::vector<uint8_t> dug(cost.size());
	for (size_t first = 0; first < field.cell.size(); first++) {
		if ((field.cell[first] & (CB_MOUTH | CB_SEEN)) != CB_MOUTH) continue;
		std::vector<uint32_t> starts{static_cast<uint32_t>(first)};
		field.cell[first] |= CB_SEEN;
		for (size_t k = 0; k < starts.size(); k++) {
			const int x = starts[k] % w;
			const int y = starts[k] / w;
			for (const auto &[dx, dy] : NEIGHBOURS) {
				const int xx = x + dx;
				const int yy = y + dy;
				if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
				uint8_t &bits = field.cell[field.Index(xx, yy)];
				if ((bits & (CB_MOUTH | CB_SEEN)) != CB_MOUTH) continue;
				bits |= CB_SEEN;
				starts.push_back(static_cast<uint32_t>(field.Index(xx, yy)));
			}
		}
		mouths++;

		int64_t sum_x = 0;
		int64_t sum_y = 0;
		uint8_t mouth_depth = 0;
		for (uint32_t s : starts) {
			sum_x += s % w;
			sum_y += s / w;
			mouth_depth = std::max(mouth_depth, GetWaterDepth(TileIndex(s)));
		}
		const int cx = static_cast<int>(sum_x / static_cast<int64_t>(starts.size()));
		const int cy = static_cast<int>(sum_y / static_cast<int64_t>(starts.size()));
		const int x0 = std::max(cx - MOUTH_WINDOW, 0);
		const int y0 = std::max(cy - MOUTH_WINDOW, 0);
		const int x1 = std::min(cx + MOUTH_WINDOW + 1, w);
		const int y1 = std::min(cy + MOUTH_WINDOW + 1, h);
		const int ww = x1 - x0;
		const auto global = [&](int k) { return field.Index(x0 + k % ww, y0 + k / ww); };

		std::fill(cost.begin(), cost.end(), FAR_AWAY);
		std::fill(from.begin(), from.end(), -1);
		using Entry = std::pair<float, int>;
		std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
		for (uint32_t s : starts) {
			const int x = s % w;
			const int y = s / w;
			if (x < x0 || y < y0 || x >= x1 || y >= y1) continue;
			const int k = (y - y0) * ww + (x - x0);
			cost[k] = 0;
			open.emplace(0.0f, k);
		}
		int end = -1;
		while (!open.empty()) {
			const auto [c, k] = open.top();
			open.pop();
			if (c > cost[k]) continue;
			const size_t g = global(k);
			if (is_open(field.cell[g]) && GetWaterDepth(TileIndex(static_cast<uint32_t>(g))) >= mouth_depth) {
				end = k;
				break;
			}
			const int x = x0 + k % ww;
			const int y = y0 + k / ww;
			for (const auto &[dx, dy] : EIGHT_NEIGHBOURS) {
				const int xx = x + dx;
				const int yy = y + dy;
				if (xx < x0 || yy < y0 || xx >= x1 || yy >= y1) continue;
				if ((field.cell[field.Index(xx, yy)] & CB_WATER) == 0) continue;
				const int nk = (yy - y0) * ww + (xx - x0);
				const float step = (dx != 0 && dy != 0) ? std::numbers::sqrt2_v<float> : 1.0f;
				if (c + step >= cost[nk]) continue;
				cost[nk] = c + step;
				from[nk] = k;
				open.emplace(c + step, nk);
			}
		}
		if (end < 0) continue;

		std::fill(dug.begin(), dug.end(), 0);
		for (int k = end; k >= 0; k = from[k]) {
			const int x = x0 + k % ww;
			const int y = y0 + k / ww;
			for (int j = 0; j < 5; j++) {
				const int xx = x + (j == 0 ? 0 : NEIGHBOURS[j - 1].first);
				const int yy = y + (j == 0 ? 0 : NEIGHBOURS[j - 1].second);
				if (xx < x0 || yy < y0 || xx >= x1 || yy >= y1) continue;
				const size_t g = field.Index(xx, yy);
				const int lk = (yy - y0) * ww + (xx - x0);
				if ((field.cell[g] & CB_WATER) == 0 || dug[lk] != 0) continue;
				dug[lk] = 1;
				carved++;
				const TileIndex t(static_cast<uint32_t>(g));
				SetWaterDepth(t, std::max(GetWaterDepth(t), mouth_depth));
			}
		}
	}
	return {mouths, carved};
}

} // namespace

/** Gives each water tile of a freshly generated map its depth. A map too big for the land pass keeps full depth. */
void ShapeWaterDepth()
{
	const int w = Map::SizeX();
	const int h = Map::SizeY();
	if (!LandPassFits(Map::Size())) {
		Debug(map, 1, "Water depth: skipped, {}x{} is above 4096x4096, all water at full depth", w, h);
		return;
	}
	if (h >= UINT16_MAX) {
		Debug(map, 1, "Water depth: skipped, {} rows overflow the distance transform, all water at full depth", h);
		return;
	}
	const auto start = std::chrono::steady_clock::now();
	DepthField field{w, h, MapCells(w, h), {}, {}};
	MarkStreams(w, h, field.cell);
	if (std::ranges::none_of(field.cell, [](uint8_t bits) { return (bits & CB_WATER) == 0; })) {
		Debug(map, 1, "Water depth: no land, all water at full depth");
		return;
	}
	field.dist = SquaredDistance(w, h, [&](size_t i) { return (field.cell[i] & CB_WATER) == 0; }, &field.nearest);
	for (size_t i = 0; i < field.dist.size(); i++) field.dist[i] = std::sqrt(field.dist[i]);

	/* The pass draws its noise and puts the random back, so a seed's towns and industries stay as they were. */
	SavedRandomSeeds saved;
	SaveRandomSeeds(&saved);
	ShapeSeaFloor(field);
	RestoreRandomSeeds(saved);
	std::vector<uint32_t>().swap(field.nearest);
	ShapeRivers(field);
	const auto [mouths, carved] = CarveMouths(field);
	/* Regions labelled before the depths split nothing by depth. */
	DebugInvalidateAllWaterRegions();
	const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
	Debug(map, 1, "Water depth: {} river mouths, {} channel tiles carved, {} ms", mouths, carved, ms);
}

/** Measures the depth map as the prototype does: band shares of the water, and coast tiles by the water near them. */
DepthStats MeasureWaterDepth()
{
	DepthStats stats;
	const int w = Map::SizeX();
	const int h = Map::SizeY();
	const std::vector<uint8_t> cell = MapCells(w, h);
	const std::vector<float> dist = SquaredDistance(w, h, [&](size_t i) { return (cell[i] & CB_WATER) == 0; }, nullptr);
	std::vector<uint8_t> seed(cell.size(), 0);
	for (size_t i = 0; i < cell.size(); i++) {
		if ((cell[i] & CB_WATER) == 0) continue;
		const uint8_t depth = GetWaterDepth(TileIndex(static_cast<uint32_t>(i)));
		stats.water++;
		const size_t band = std::ranges::upper_bound(BAND_EDGES, depth) - BAND_EDGES.begin();
		stats.band[band]++;
		if (dist[i] > 9) continue;
		for (size_t k = 0; k < BAND_EDGES.size(); k++) {
			if (depth >= BAND_EDGES[k]) seed[i] |= 1 << k;
		}
	}
	const auto water = [&](int x, int y) {
		return x >= 0 && y >= 0 && x < w && y < h && (cell[static_cast<size_t>(y) * w + x] & CB_WATER) != 0;
	};
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			if (water(x, y)) continue;
			if (!water(x - 1, y) && !water(x + 1, y) && !water(x, y - 1) && !water(x, y + 1)) continue;
			stats.coast++;
			uint8_t near = 0;
			for (int dy = -3; dy <= 3; dy++) {
				for (int dx = std::abs(dy) - 3; dx <= 3 - std::abs(dy); dx++) {
					const int xx = x + dx;
					const int yy = y + dy;
					if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
					near |= seed[static_cast<size_t>(yy) * w + xx];
				}
			}
			for (size_t k = 0; k < BAND_EDGES.size(); k++) {
				if ((near & (1 << k)) != 0) stats.reach[k]++;
			}
		}
	}
	return stats;
}

} // namespace worldgen
