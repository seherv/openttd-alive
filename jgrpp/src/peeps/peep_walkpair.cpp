/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_walkpair.cpp Walks with no stop over the stop zones' walk graph (WalkPlaceHalves), answered from a cache by pair of places.
 * The cache is derived and not saved. An entry holds while no marked tile of its search box's blocks changed what a walk reads of it
 * (WalkTileSignature), so its answers are those of a fresh search whatever the order of lookups, and a client that joins empty gets the
 * same ones. Every map write a walk reads must mark (tile_map.h), since the cache has no daily backstop as the zones have.
 */

#include "../stdafx.h"
#include "peep_walkpair.h"
#include "peep_internal.h"
#include "peep_walk.h"
#include "../console_func.h"
#include "../house.h"
#include "../industrytype.h"
#include "../object_base.h"
#include "../road_light.h"
#include "../town.h"
#include "../town_map.h"
#include "../3rdparty/cpp-btree/btree_map.h"
#include "../3rdparty/robin_hood/robin_hood.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "../safeguards.h"

/** Side of the map blocks whose changes drop the cached pairs whose search box overlaps them, as a power of two. */
static constexpr uint PAIR_BLOCK_BITS = 4;
static constexpr uint PAIR_BLOCK_TILES = 1U << (2 * PAIR_BLOCK_BITS);
/** A cached pair with no walk within its search's limit. */
static constexpr uint8_t PAIR_NO_WALK = UINT8_MAX;
static_assert(2 * SHOP_WALK_TILES < PAIR_NO_WALK);
/** The pairs split over this many maps, so one map's rehash or sweep moves a small share of them in one tick. */
static constexpr uint PAIR_SHARD_BITS = 8;
/** Entries a shard holds before it sweeps out its stale ones, and empties when that is not enough. Memory only. Answers stay the same. */
static constexpr size_t PAIR_SHARD_CAP = (1U << 20) >> PAIR_SHARD_BITS;
/** One lookup in this many is timed, since a clock read costs about as much as a hit. */
static constexpr uint64_t LOOKUP_SAMPLE = 16;
/** Mismatches the verify mode keeps to print. */
static constexpr size_t VERIFY_EXAMPLES = 8;

static const char *const WALK_PAIR_SITE_NAMES[] = {
	"commute", "leave", "visit_back", "walk_on", "outing", "outing_near", "job_walk", "shop", "grocery_walk", "shoppers", "store_there", "store_home", "tour",
	"plan_commute", "store_spots", "store_site", "locals", "local_shifts", "demand", "walk_time", "lunch", "stroll", "school", "escort", "festival", "van", "console",
};
static_assert(std::size(WALK_PAIR_SITE_NAMES) == to_underlying(WalkPairSite::End));

/** One pair of places' shortest walk, as of the change serial it was searched at. */
struct WalkPairEntry {
	uint32_t serial;    ///< #_pair_serial when searched, or when last found to hold.
	uint16_t block_x1;  ///< The blocks the search reads.
	uint16_t block_y1;
	uint16_t block_x2;
	uint16_t block_y2;
	uint8_t halves;     ///< Half tiles of the shortest walk, PAIR_NO_WALK when none within @c tiles.
	uint8_t tiles;      ///< The limit searched.
};

using WalkPairMap = robin_hood::unordered_flat_map<uint64_t, WalkPairEntry>;
/** The pairs by their places' keys, the lower key in the high half, in the shard PairShard picks. */
static std::array<WalkPairMap, 1U << PAIR_SHARD_BITS> _walk_pairs;
/** Per block, the serial of its last change. */
static std::vector<uint32_t> _pair_block_serial;
/** Per block, each tile's WalkTileSignature as of the last flush of the marks, made when a search first reads the block. */
static std::vector<std::unique_ptr<std::array<uint64_t, PAIR_BLOCK_TILES>>> _pair_block_signatures;
static uint _pair_blocks_wide = 0;
static uint32_t _pair_serial = 0;
/** Marked tiles and the junctions their roads lead back to, not yet compared with their signatures. */
static std::vector<TileIndex> _pair_pending;
/** Per station whose tiles make a place, the serial its last change of tiles took, since a far new part grows its box beyond the old one's blocks. */
static robin_hood::unordered_flat_map<uint32_t, uint32_t> _pair_station_serial;
/** Whether the pairs empty at the next tick, since a load writes the map without marks. */
static bool _pair_reset_pending = false;
/** The farthest a place's tile lies from the tile the peeps index it by, in straight tiles, for houses and stores, then other industries, 0 until worked out. */
static std::array<uint, 2> _place_anchor_reach{};

/** Checks every cache hit against a fresh search, a test switch kept across loads. */
static bool _walk_pair_verify = false;

/** The counters, not saved and read by no game state. */
struct WalkPairStats {
	std::array<uint64_t, to_underlying(WalkPairSite::End)> site_lookups{};
	std::array<uint64_t, to_underlying(WalkPairSite::End)> site_searches{};
	uint64_t same_place = 0;    ///< Both ends one place, a walk of 0.
	uint64_t prefiltered = 0;   ///< Places further apart than the limit, refused unsearched.
	uint64_t hits = 0;
	uint64_t misses = 0;        ///< No entry.
	uint64_t wider = 0;         ///< An entry refusing within a shorter limit.
	uint64_t stale = 0;         ///< An entry a change dropped.
	uint64_t searches = 0;
	uint64_t walks = 0;         ///< Lookups that walk.
	uint64_t sweeps = 0;
	uint64_t clears = 0;
	uint64_t marks = 0;         ///< Marks in blocks with signatures.
	uint64_t changes = 0;       ///< Of those, tiles whose signature changed.
	uint64_t signed_blocks = 0;
	uint64_t verified = 0;
	uint64_t mismatches = 0;
	std::vector<std::array<uint, 7>> examples; ///< Mismatches as from x, y, to x, y, tiles, cached, fresh.
	std::array<uint32_t, to_underlying(WalkPairSite::End)> tick_lookups{};  ///< This tick's, for the peak tick.
	std::array<uint32_t, to_underlying(WalkPairSite::End)> tick_searches{};
	std::array<uint32_t, to_underlying(WalkPairSite::End)> peak_lookups{};  ///< The peep tick that cost the most since the reset.
	std::array<uint32_t, to_underlying(WalkPairSite::End)> peak_searches{};
	double search_us = 0;       ///< Time in searches.
	uint64_t lookups_seen = 0;  ///< Every lookup, of which one in LOOKUP_SAMPLE is timed.
	uint64_t sampled = 0;
	double sampled_us = 0;      ///< The timed lookups' time outside their searches.
	std::optional<ScaledTickCounter> start_tick; ///< Set at the first lookup after a reset, since a load clears the stats before it loads the tick counter.
};
static WalkPairStats _walk_pair_stats;

static void EnsurePairBlocks()
{
	if (!_pair_block_serial.empty()) return;
	_pair_blocks_wide = Map::SizeX() >> PAIR_BLOCK_BITS;
	const size_t blocks = static_cast<size_t>(_pair_blocks_wide) * (Map::SizeY() >> PAIR_BLOCK_BITS);
	_pair_block_serial.assign(blocks, 0);
	_pair_block_signatures.clear();
	_pair_block_signatures.resize(blocks);
}

static size_t PairBlockOf(TileIndex tile)
{
	return (TileY(tile) >> PAIR_BLOCK_BITS) * _pair_blocks_wide + (TileX(tile) >> PAIR_BLOCK_BITS);
}

/** @p tile's place in its block's signatures. */
static size_t PairBlockSlot(TileIndex tile)
{
	const uint mask = (1U << PAIR_BLOCK_BITS) - 1;
	return (TileY(tile) & mask) << PAIR_BLOCK_BITS | (TileX(tile) & mask);
}

/** Empties the cache and forgets the signatures, so it starts over from the map as it is. Answers stay the same. Only the cost changes. */
static void EmptyWalkPairs()
{
	for (WalkPairMap &shard : _walk_pairs) shard.clear();
	_pair_pending.clear();
	_pair_station_serial.clear();
	_pair_serial = 0;
	std::ranges::fill(_pair_block_serial, 0);
	for (auto &signatures : _pair_block_signatures) signatures.reset();
}

/** Compares the marked tiles with their signatures and moves the serial of each block where one changed, which drops the pairs that read it. */
void FlushWalkPairMarks()
{
	if (_pair_pending.empty()) return;
	/* A mark can change the crosswalks of a junction the road leads back to, outside the mark's own block. */
	const size_t written = _pair_pending.size();
	for (size_t i = 0; i < written; i++) AddJunctionsLeadingTo(_pair_pending[i], _pair_pending);
	if (_pair_serial >= UINT32_MAX - _pair_pending.size()) {
		EmptyWalkPairs();
		return;
	}
	for (TileIndex tile : _pair_pending) {
		const size_t block = PairBlockOf(tile);
		if (_pair_block_signatures[block] == nullptr) continue;
		_walk_pair_stats.marks++;
		uint64_t &known = (*_pair_block_signatures[block])[PairBlockSlot(tile)];
		const uint64_t now = WalkTileSignature(tile);
		if (now == known) continue;
		known = now;
		_walk_pair_stats.changes++;
		_pair_block_serial[block] = ++_pair_serial;
	}
	_pair_pending.clear();
}

/** The blocks holding @p read, the tiles a search read the map of. */
static std::array<uint16_t, 4> PairBlocks(const TileArea &read)
{
	const uint x2 = TileX(read.tile) + read.w - 1;
	const uint y2 = TileY(read.tile) + read.h - 1;
	return {static_cast<uint16_t>(TileX(read.tile) >> PAIR_BLOCK_BITS), static_cast<uint16_t>(TileY(read.tile) >> PAIR_BLOCK_BITS),
			static_cast<uint16_t>(x2 >> PAIR_BLOCK_BITS), static_cast<uint16_t>(y2 >> PAIR_BLOCK_BITS)};
}

/** Gives every block of @p entry signatures, read from the map as its search found it. */
static void SignPairBlocks(const WalkPairEntry &entry)
{
	for (uint by = entry.block_y1; by <= entry.block_y2; by++) {
		for (uint bx = entry.block_x1; bx <= entry.block_x2; bx++) {
			auto &signatures = _pair_block_signatures[by * _pair_blocks_wide + bx];
			if (signatures != nullptr) continue;
			signatures = std::make_unique<std::array<uint64_t, PAIR_BLOCK_TILES>>();
			for (uint slot = 0; slot < PAIR_BLOCK_TILES; slot++) {
				const TileIndex tile = TileXY(bx << PAIR_BLOCK_BITS | (slot & ((1U << PAIR_BLOCK_BITS) - 1)), by << PAIR_BLOCK_BITS | slot >> PAIR_BLOCK_BITS);
				(*signatures)[slot] = WalkTileSignature(tile);
			}
			_walk_pair_stats.signed_blocks++;
		}
	}
}

/** The serial of the last change @p key's station place took, 0 for a place of no station. */
static uint32_t PlaceStationSerial(uint32_t key)
{
	if ((key & WALK_PLACE_STATION) == 0 || (key & WALK_PLACE_INDUSTRY) != 0) return 0;
	auto it = _pair_station_serial.find(key & ~WALK_PLACE_STATION);
	return it == _pair_station_serial.end() ? 0 : it->second;
}

/** Whether anything @p entry's search read changed since: a tile of its blocks, or the tiles of a station it walks to or from. */
static bool PairChanged(uint64_t key, const WalkPairEntry &entry)
{
	if (entry.serial == _pair_serial) return false;
	for (uint y = entry.block_y1; y <= entry.block_y2; y++) {
		for (uint x = entry.block_x1; x <= entry.block_x2; x++) {
			if (_pair_block_serial[static_cast<size_t>(y) * _pair_blocks_wide + x] > entry.serial) return true;
		}
	}
	return std::max(PlaceStationSerial(static_cast<uint32_t>(key >> 32)), PlaceStationSerial(static_cast<uint32_t>(key))) > entry.serial;
}

/** The shard holding @p key, from its mixed bits, since the low bits of a place key follow the map's rows. */
static WalkPairMap &PairShard(uint64_t key)
{
	return _walk_pairs[(key * 0x9E3779B97F4A7C15ULL) >> (64 - PAIR_SHARD_BITS)];
}

/** Every shard's entries. */
static size_t WalkPairCount()
{
	size_t count = 0;
	for (const WalkPairMap &shard : _walk_pairs) count += shard.size();
	return count;
}

/** Drops the stale entries of @p shard once it passes its cap, and empties it when that frees too few. */
static void TrimWalkPairs(WalkPairMap &shard)
{
	if (shard.size() < PAIR_SHARD_CAP) return;
	WalkPairStats &stats = _walk_pair_stats;
	stats.sweeps++;
	for (auto it = shard.begin(); it != shard.end();) {
		it = PairChanged(it->first, it->second) ? shard.erase(it) : std::next(it);
	}
	if (shard.size() < PAIR_SHARD_CAP * 3 / 4) return;
	stats.clears++;
	shard.clear();
}

/** The box a pair's search reads: both places' boxes and every tile a walk of @p tiles from them can step on, with the ring the zones keep. */
static TileArea PairSearchArea(const WalkPlace &a, const WalkPlace &b, uint tiles)
{
	const uint x1 = std::min(TileX(a.box.tile), TileX(b.box.tile));
	const uint y1 = std::min(TileY(a.box.tile), TileY(b.box.tile));
	const uint x2 = std::max(TileX(a.box.tile) + a.box.w, TileX(b.box.tile) + b.box.w) - 1;
	const uint y2 = std::max(TileY(a.box.tile) + a.box.h, TileY(b.box.tile) + b.box.h) - 1;
	TileArea area(TileXY(x1, y1), TileXY(x2, y2));
	area.Expand(tiles + 1);
	return area;
}

/**
 * The fewest half tiles any walk between two boxes takes: the quarters between them, one quarter step into the end's tile, at 3 half tiles per 4
 * quarters along a diagonal kerb, as WalkPlaceHalves' estimate.
 */
static uint BoxWalkHalves(const TileArea &a, const TileArea &b)
{
	const int ax = TileX(a.tile), ay = TileY(a.tile), bx = TileX(b.tile), by = TileY(b.tile);
	const int dx = std::max({0, bx - (ax + static_cast<int>(a.w) - 1), ax - (bx + static_cast<int>(b.w) - 1)});
	const int dy = std::max({0, by - (ay + static_cast<int>(a.h) - 1), ay - (by + static_cast<int>(b.h) - 1)});
	const uint quarters_x = dx > 0 ? 2 * dx - 1 : 0;
	const uint quarters_y = dy > 0 ? 2 * dy - 1 : 0;
	return std::max({quarters_x, quarters_y, (3 * (quarters_x + quarters_y) + 3) / 4});
}

/** Checks a cache hit against a fresh search, for the verify mode. */
static void VerifyPair(TileIndex first, TileIndex second, const TileArea &area, uint tiles, std::optional<uint> cached)
{
	WalkPairStats &stats = _walk_pair_stats;
	const std::optional<uint> fresh = WalkPlaceHalves(first, second, area, tiles);
	stats.verified++;
	if (fresh == cached) return;
	stats.mismatches++;
	if (stats.examples.size() >= VERIFY_EXAMPLES) return;
	stats.examples.push_back({TileX(first), TileY(first), TileX(second), TileY(second), tiles, cached.value_or(PAIR_NO_WALK), fresh.value_or(PAIR_NO_WALK)});
}

/** PlaceWalkHalves, untimed. */
static std::optional<uint> LookUpWalkPair(WalkPairSite site, const WalkPlace &a, TileIndex from, TileIndex to, uint tiles)
{
	assert(tiles <= SHOP_WALK_TILES);
	WalkPairStats &stats = _walk_pair_stats;
	if (!stats.start_tick.has_value()) stats.start_tick = _scaled_tick_counter;
	stats.site_lookups[to_underlying(site)]++;
	stats.tick_lookups[to_underlying(site)]++;
	if (from >= Map::Size() || to >= Map::Size()) return std::nullopt;
	const WalkPlace b = GetWalkPlace(to);
	if (a.key == b.key) {
		stats.same_place++;
		stats.walks++;
		return 0;
	}
	if (BoxWalkHalves(a.box, b.box) > tiles * 2) {
		stats.prefiltered++;
		return std::nullopt;
	}
	/* The walk graph is the same both ways, so one entry serves both, searched from the lower key. */
	const bool swap = b.key < a.key;
	const WalkPlace &first = swap ? b : a;
	const WalkPlace &second = swap ? a : b;
	const TileIndex first_tile = swap ? to : from;
	const TileIndex second_tile = swap ? from : to;
	const uint64_t key = static_cast<uint64_t>(first.key) << 32 | second.key;
	EnsurePairBlocks();
	FlushWalkPairMarks();

	WalkPairMap &shard = PairShard(key);
	auto it = shard.find(key);
	if (it == shard.end()) {
		stats.misses++;
	} else if (PairChanged(it->first, it->second)) {
		stats.stale++;
	} else {
		/* Nothing it read changed up to now, so it holds as if searched now, and the next lookup skips the blocks. */
		WalkPairEntry &entry = it->second;
		entry.serial = _pair_serial;
		if (entry.halves != PAIR_NO_WALK || entry.tiles >= tiles) {
			stats.hits++;
			const std::optional<uint> cached = entry.halves == PAIR_NO_WALK || entry.halves > 2 * tiles ? std::nullopt : std::optional<uint>{entry.halves};
			if (_walk_pair_verify) VerifyPair(first_tile, second_tile, PairSearchArea(first, second, tiles), tiles, cached);
			if (cached.has_value()) stats.walks++;
			return cached;
		}
		stats.wider++;
	}

	const TileArea area = PairSearchArea(first, second, tiles);
	const auto search_start = std::chrono::steady_clock::now();
	TileArea read;
	const std::optional<uint> halves = WalkPlaceHalves(first_tile, second_tile, area, tiles, &read);
	stats.search_us += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - search_start).count();
	stats.searches++;
	stats.site_searches[to_underlying(site)]++;
	stats.tick_searches[to_underlying(site)]++;
	const std::array<uint16_t, 4> blocks = PairBlocks(read);
	const WalkPairEntry entry{_pair_serial, blocks[0], blocks[1], blocks[2], blocks[3],
			halves.has_value() ? static_cast<uint8_t>(*halves) : PAIR_NO_WALK, static_cast<uint8_t>(tiles)};
	SignPairBlocks(entry);
	shard.insert_or_assign(key, entry);
	TrimWalkPairs(shard);
	if (halves.has_value()) stats.walks++;
	return halves;
}

/** PlaceWalkHalves searched fresh, with no cache and no counts, for the windows and the test console. */
std::optional<uint> FreshPlaceWalkHalves(TileIndex from, TileIndex to, uint tiles)
{
	const WalkPlace a = GetWalkPlace(from);
	const WalkPlace b = GetWalkPlace(to);
	if (a.key == b.key) return 0;
	if (BoxWalkHalves(a.box, b.box) > tiles * 2) return std::nullopt;
	const bool swap = b.key < a.key;
	return WalkPlaceHalves(swap ? to : from, swap ? from : to, PairSearchArea(a, b, tiles), tiles);
}

/** One shortest walk with no stop from the place on @p from to the place on @p to within @p tiles into @p way, for the walkers drawn, and its half tiles. */
std::optional<uint> TracePlaceWalkWay(TileIndex from, TileIndex to, uint tiles, std::vector<WalkWayQuarter> &way)
{
	way.clear();
	const WalkPlace a = GetWalkPlace(from);
	const WalkPlace b = GetWalkPlace(to);
	if (a.key == b.key || BoxWalkHalves(a.box, b.box) > tiles * 2) return std::nullopt;
	/* Searched in the cache's order, as the walk's own halves were, then turned to run from @p from. */
	const bool swap = b.key < a.key;
	const std::optional<uint> halves = WalkPlaceHalves(swap ? to : from, swap ? from : to, PairSearchArea(a, b, tiles), tiles, nullptr, &way);
	if (!halves.has_value() || !swap || way.empty()) return halves;
	std::ranges::reverse(way);
	const uint8_t total = way.front().halves;
	for (WalkWayQuarter &quarter : way) quarter.halves = total - quarter.halves;
	return halves;
}

/**
 * The half tiles of the shortest walk over the walk graph between the places on @p from and @p to, counted from each place's nearest tile, nothing
 * when it is longer than @p tiles: from the cache when an entry still holds, else searched and cached.
 * @param site Where the walk is looked up, for the counters.
 * @param from_place The place on @p from, from GetWalkPlace. A caller that looks up many walks from it passes it in.
 * @param from A tile of the place the walk starts at.
 * @param to A tile of the place it ends at.
 * @param tiles The walk's limit.
 * @return The half tiles walked, or nothing.
 */
std::optional<uint> PlaceWalkHalves(WalkPairSite site, const WalkPlace &from_place, TileIndex from, TileIndex to, uint tiles)
{
	WalkPairStats &stats = _walk_pair_stats;
	if (stats.lookups_seen++ % LOOKUP_SAMPLE != 0) return LookUpWalkPair(site, from_place, from, to, tiles);
	const double search_before = stats.search_us;
	const auto start = std::chrono::steady_clock::now();
	const std::optional<uint> halves = LookUpWalkPair(site, from_place, from, to, tiles);
	stats.sampled_us += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() - (stats.search_us - search_before);
	stats.sampled++;
	return halves;
}

/** PlaceWalkHalves from the place on @p from. A tile off the map, such as INVALID_TILE, walks nowhere. */
std::optional<uint> PlaceWalkHalves(WalkPairSite site, TileIndex from, TileIndex to, uint tiles)
{
	/* LookUpWalkPair counts the lookup and refuses an off-map tile before it reads the place. */
	const WalkPlace from_place = from < Map::Size() ? GetWalkPlace(from) : WalkPlace{};
	return PlaceWalkHalves(site, from_place, from, to, tiles);
}

/** The fewest half tiles a walk with no stop from @p from_place to the place on @p to can take, whatever stands between. */
uint PlaceWalkFloor(const WalkPlace &from_place, TileIndex to)
{
	return BoxWalkHalves(from_place.box, GetWalkPlace(to).box);
}

/**
 * The pairs of @p tiles whose places a walk with no stop within @p walk_tiles joins, into @p pairs as the lower index in the high half and the higher
 * in the low, sorted. INVALID_TILE joins nothing. Places are sorted along x, so only pairs whose boxes lie near enough are looked up.
 */
void FindWalkingPairs(std::span<const TileIndex> tiles, uint walk_tiles, std::vector<uint32_t> &pairs)
{
	assert(tiles.size() <= UINT16_MAX + 1);
	pairs.clear();
	struct Placed {
		uint32_t index;
		TileArea box;
	};
	std::vector<Placed> placed;
	for (uint32_t i = 0; i < tiles.size(); i++) {
		if (tiles[i] != INVALID_TILE && tiles[i] < Map::Size()) placed.push_back({i, GetWalkPlace(tiles[i]).box});
	}
	std::ranges::sort(placed, {}, [](const Placed &p) { return std::make_pair(TileX(p.box.tile), p.index); });
	for (size_t i = 0; i < placed.size(); i++) {
		const uint right = TileX(placed[i].box.tile) + placed[i].box.w - 1;
		for (size_t j = i + 1; j < placed.size() && TileX(placed[j].box.tile) <= right + walk_tiles + 1; j++) {
			if (BoxWalkHalves(placed[i].box, placed[j].box) > walk_tiles * 2) continue;
			const uint32_t a = std::min(placed[i].index, placed[j].index);
			const uint32_t b = std::max(placed[i].index, placed[j].index);
			if (PlaceWalks(WalkPairSite::Demand, tiles[a], tiles[b], walk_tiles)) pairs.push_back(a << 16 | b);
		}
	}
	std::ranges::sort(pairs);
}

/** Queues @p tile, marked at a map write, to compare with its signature before the next lookup, so no read later in the tick sees the old map. */
void NoteWalkPairMark(TileIndex tile)
{
	if (_pair_block_signatures.empty() || tile >= Map::Size()) return;
	_pair_pending.push_back(tile);
}

/** Drops the pairs with a place made of @p station's tiles, whose box can grow beyond their search's blocks. */
void NoteWalkPairStation(StationID station)
{
	if (_pair_block_serial.empty()) return;
	if (_pair_serial == UINT32_MAX) EmptyWalkPairs();
	_pair_station_serial[station.base()] = ++_pair_serial;
}

/** Ends a peep tick's lookup counts, kept as the peak tick's when it cost the most since the reset. */
void EndWalkPairTick(bool peak)
{
	WalkPairStats &stats = _walk_pair_stats;
	if (peak) {
		stats.peak_lookups = stats.tick_lookups;
		stats.peak_searches = stats.tick_searches;
	}
	stats.tick_lookups = {};
	stats.tick_searches = {};
}

/** Empties the pairs at the first tick after a load, since the load's own map writes mark nothing. */
void StepWalkPairs()
{
	if (!_pair_reset_pending) return;
	_pair_reset_pending = false;
	EmptyWalkPairs();
}

/** Forgets every pair and the map's blocks, for a new or loaded game. */
void ClearWalkPairs()
{
	for (WalkPairMap &shard : _walk_pairs) shard.clear();
	_pair_block_serial.clear();
	_pair_block_signatures.clear();
	_pair_pending.clear();
	_pair_station_serial.clear();
	_pair_serial = 0;
	_pair_reset_pending = true;
	_place_anchor_reach = {};
	_walk_pair_stats = {};
}

/** Empties the pairs for a NewGRF reload, which can change what a house's tiles are without marking them, and again at the next tick, past the reload's later unmarked writes. */
void ForgetWalkPairs()
{
	EmptyWalkPairs();
	_pair_reset_pending = true;
	_place_anchor_reach = {};
}

/**
 * The farthest a tile of a house or a store, or with @p industries of another industry, lies from the tile the peeps index it by, in straight tiles:
 * a house's north tile, an industry's work tile near its middle. Block searches widen by this, so a place counts from its nearest tile. From the
 * loaded industry types, the same on every client.
 */
uint PlaceAnchorReach(bool industries)
{
	uint &known = _place_anchor_reach[industries ? 1 : 0];
	if (known != 0) return known;
	/* A 2x2 house's far corner from its north tile. */
	uint reach = 2;
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		const IndustrySpec *spec = GetIndustrySpec(type);
		if (!spec->enabled || IsPeepStoreType(type) == industries) continue;
		for (const IndustryTileLayout &layout : spec->layouts) {
			int x1 = INT_MAX, y1 = INT_MAX, x2 = INT_MIN, y2 = INT_MIN;
			for (const IndustryTileLayoutTile &part : layout) {
				x1 = std::min<int>(x1, part.ti.x);
				y1 = std::min<int>(y1, part.ti.y);
				x2 = std::max<int>(x2, part.ti.x);
				y2 = std::max<int>(y2, part.ti.y);
			}
			if (x1 <= x2) reach = std::max<uint>(reach, (x2 - x1) + (y2 - y1));
		}
	}
	known = reach;
	return reach;
}

void SetWalkPairVerify(bool verify)
{
	_walk_pair_verify = verify;
}

void ResetWalkPairStats()
{
	_walk_pair_stats = {};
	_walk_pair_stats.start_tick = _scaled_tick_counter;
	_walk_passage_stats = {};
}

static std::string PairPercent(uint64_t part, uint64_t whole)
{
	return whole == 0 ? std::string("-") : fmt::format("{:.2f}%", 100.0 * part / whole);
}

void PrintWalkPairStats()
{
	const WalkPairStats &p = _walk_pair_stats;
	const uint64_t ticks = std::max<uint64_t>(1, _scaled_tick_counter - p.start_tick.value_or(_scaled_tick_counter));
	const auto per_tick = [ticks](uint64_t count) { return static_cast<double>(count) / ticks; };
	uint64_t lookups = 0;
	std::string sites;
	std::string peak_sites;
	for (size_t i = 0; i < p.site_lookups.size(); i++) {
		lookups += p.site_lookups[i];
		if (p.peak_lookups[i] != 0) peak_sites += fmt::format(",{},{},{}", WALK_PAIR_SITE_NAMES[i], p.peak_lookups[i], p.peak_searches[i]);
		if (p.site_lookups[i] == 0) continue;
		sites += fmt::format(",{},{:.3f},{:.3f}", WALK_PAIR_SITE_NAMES[i], per_tick(p.site_lookups[i]), per_tick(p.site_searches[i]));
	}
	IConsolePrint(CC_INFO, "walkpairs,ticks,{},verify,{},lookups,{},per tick,{:.3f},walks,{}", ticks, _walk_pair_verify ? "on" : "off", lookups, per_tick(lookups), p.walks);
	IConsolePrint(CC_INFO, "walkpairs,per tick by site (lookups, searches){}", sites);
	IConsolePrint(CC_INFO, "walkpairs,peak peep tick by site (lookups, searches){}", peak_sites);
	const WalkPassageStats &passages = _walk_passage_stats;
	IConsolePrint(CC_INFO, "walkpassages,growth tries,{},floods,{},laid,{},us,{:.0f},us per tick,{:.3f},us per try,{:.2f}", passages.tries,
			passages.floods, passages.laid, passages.us, passages.us / ticks, passages.tries == 0 ? 0.0 : passages.us / passages.tries);
	const uint64_t asked = p.hits + p.misses + p.wider + p.stale;
	size_t live = 0;
	if (!_pair_block_serial.empty()) {
		for (const WalkPairMap &shard : _walk_pairs) {
			for (const auto &[key, entry] : shard) live += PairChanged(key, entry) ? 0 : 1;
		}
	}
	IConsolePrint(CC_INFO, "walkpairs,cache,same place,{},prefiltered,{},hits,{},hit rate,{},misses,{},wider,{},stale,{},searches,{},per tick,{:.3f},entries,{},live,{},sweeps,{},clears,{}",
			p.same_place, p.prefiltered, p.hits, PairPercent(p.hits, asked), p.misses, p.wider, p.stale, p.searches, per_tick(p.searches), WalkPairCount(), live,
			p.sweeps, p.clears);
	IConsolePrint(CC_INFO, "walkpairs,marks in signed blocks,{},changes,{},per tick,{:.3f},signed blocks,{}", p.marks, p.changes, per_tick(p.changes), p.signed_blocks);
	IConsolePrint(CC_INFO, "walkpairs,verify,checked,{},mismatches,{}", p.verified, p.mismatches);
	const double lookup_us = p.sampled == 0 ? 0 : p.sampled_us / p.sampled;
	IConsolePrint(CC_INFO, "walkpairs,time,searches us per tick,{:.2f},per search,{:.1f},lookup us outside searches,{:.3f},lookups us per tick,{:.2f}", p.search_us / ticks,
			p.searches == 0 ? 0.0 : p.search_us / p.searches, lookup_us, lookup_us * lookups / ticks);
	for (const auto &e : p.examples) {
		IConsolePrint(CC_INFO, "walkpairs,mismatch,{},{},{},{},tiles,{},cached,{},fresh,{}", e[0], e[1], e[2], e[3], e[4], e[5], e[6]);
	}
}

/** Prints one pair: the straight tiles, the graph's half tiles fresh and from the cache, and a map of both places and what lies between. */
void PrintWalkPair(TileIndex from, TileIndex to, uint tiles)
{
	const auto text = [](std::optional<uint> walked) { return walked.has_value() ? fmt::format("{}", *walked) : std::string("none"); };
	const WalkPlace a = GetWalkPlace(from);
	const WalkPlace b = GetWalkPlace(to);
	const std::optional<uint> fresh = WalkPlaceHalves(from, to, PairSearchArea(a, b, tiles), tiles);
	const std::optional<uint> cached = PlaceWalkHalves(WalkPairSite::Console, from, to, tiles);
	IConsolePrint(CC_INFO, "walkpairs,walk,{},{},{},{},straight,{},tiles,{},halves,{},cached,{}", TileX(from), TileY(from), TileX(to), TileY(to), DistanceManhattan(from, to), tiles,
			text(fresh), text(cached));
	/* Both places' box and a ring round it, x along the line and y down: A and B the places, . open, = a street crossed at crosswalks only, + a crossing, b a bridge, # a building, x a cut. */
	TileArea area = PairSearchArea(a, b, 0);
	area.Expand(3);
	for (uint y = TileY(area.tile); y < TileY(area.tile) + area.h; y++) {
		std::string row = fmt::format("walkpairs,map,{:4},", y);
		for (uint x = TileX(area.tile); x < TileX(area.tile) + area.w; x++) {
			const TileIndex tile = TileXY(x, y);
			const uint32_t key = GetWalkPlace(tile).key;
			row += key == a.key ? 'A' : (key == b.key ? 'B' : WalkTileGlyph(tile));
		}
		IConsolePrint(CC_INFO, "{}", row);
	}
}

/** What a census walk goes to, each counted apart. A town workplace is also where outings near home go. */
enum class CensusKind : uint8_t { Industry, TownWork, Grocery, End };
static const char *const CENSUS_KIND_NAMES[] = {"industry", "town_work", "grocery"};
static_assert(std::size(CENSUS_KIND_NAMES) == to_underlying(CensusKind::End));

/** A walk the census checks: a job within the walk to work of a home, or a home's groceries within the shopping walk, any of which serves it. */
struct CensusWalk {
	TileIndex home;
	TownID town;
	CensusKind kind;
	std::vector<TileIndex> places;
	uint walks = 0; ///< Of the places, those the walk graph walks to.
};

static uint CensusTiles(CensusKind kind)
{
	return kind == CensusKind::Grocery ? SHOP_WALK_TILES : PEEP_WALK_TILES;
}

/**
 * Every walk with no stop the census checks for the homes of @p town, or of every town: each home with residents to each workplace near enough for
 * the walk to work, and to its groceries near enough for the shopping walk, each searched fresh over the walk graph.
 */
static void TakeWalkCensus(std::optional<TownID> town, std::vector<CensusWalk> &walks)
{
	walks.clear();
	const auto &homes = _peep_world.town_homes;
	auto it = town.has_value() ? homes.lower_bound({*town, TileIndex{0}}) : homes.begin();
	for (; it != homes.end() && (!town.has_value() || it->first == *town); ++it) {
		const TileIndex home = it->second;
		if (_peep_world.buildings.find(home)->second.residents == 0) continue;
		const WalkPlace home_place = GetWalkPlace(home);
		const uint32_t home_key = home_place.key;
		const TileArea &home_box = home_place.box;
		const TownID home_town = it->first;
		const auto add_work = [&](CensusKind kind) {
			return [&walks, home, home_town, home_key, kind](TileIndex place) {
				if (GetWalkPlace(place).key != home_key && PlaceWalkNear(home, place, PEEP_WALK_TILES)) walks.push_back({home, home_town, kind, {place}});
				return false;
			};
		};
		ForWalkBlockTiles(_peep_world.industry_blocks, true, home_box, PEEP_WALK_TILES, add_work(CensusKind::Industry));
		ForWalkBlockTiles(_peep_world.workplace_blocks, false, home_box, PEEP_WALK_TILES, add_work(CensusKind::TownWork));
		CensusWalk grocery{home, home_town, CensusKind::Grocery, {}};
		ForWalkBlockTiles(_peep_world.store_blocks, false, home_box, SHOP_WALK_TILES, [&](TileIndex place) {
			if (PlaceWalkNear(home, place, SHOP_WALK_TILES)) grocery.places.push_back(place);
			return false;
		});
		if (!grocery.places.empty()) walks.push_back(std::move(grocery));
	}
	for (CensusWalk &walk : walks) {
		const uint tiles = CensusTiles(walk.kind);
		const WalkPlace a = GetWalkPlace(walk.home);
		for (TileIndex place : walk.places) {
			if (WalkPlaceHalves(walk.home, place, PairSearchArea(a, GetWalkPlace(place), tiles), tiles).has_value()) walk.walks++;
		}
	}
}

/** The census's counts of one kind of walk. */
struct CensusCount {
	uint64_t walks = 0;
	uint64_t refused = 0;
	uint64_t residents_refused = 0;
	uint64_t pairs = 0;
	uint64_t pairs_refused = 0;
	std::array<uint64_t, 4> over{}; ///< Refused walks by how much longer their shortest walk is: up to 2 tiles, up to 5, up to double the limit, longer.
};
using CensusCounts = std::array<CensusCount, to_underlying(CensusKind::End)>;

static void PrintCensusLine(const std::string &scope, const CensusCounts &counts, double ms)
{
	std::string line = fmt::format("walkcensus,{}", scope);
	for (size_t k = 0; k < counts.size(); k++) {
		const CensusCount &c = counts[k];
		line += fmt::format(",{},walks,{},refused,{},{},residents refused,{},pairs,{},pairs refused,{},over by le2,{},le5,{},le double,{},beyond,{}", CENSUS_KIND_NAMES[k], c.walks,
				c.refused, PairPercent(c.refused, c.walks), c.residents_refused, c.pairs, c.pairs_refused, c.over[0], c.over[1], c.over[2], c.over[3]);
	}
	IConsolePrint(CC_INFO, "{},ms,{:.0f}", line, ms);
}

/** Refused walks a census of one town maps. */
static constexpr uint CENSUS_EXAMPLES = 6;
/** Towns with homes counted in a census for every town, beyond the total, as the biggest by population. */
static constexpr size_t CENSUS_TOP_TOWNS = 5;

/**
 * Prints the census of walks with no stop for @p town, or every town and then its CENSUS_TOP_TOWNS biggest: homes with a workplace or grocery near
 * enough to walk to that the walk graph refuses, by kind, and by how far past the limit their shortest walk goes.
 */
void PrintWalkCensus(std::optional<TownID> town)
{
	const auto started = std::chrono::steady_clock::now();
	static std::vector<CensusWalk> walks;
	TakeWalkCensus(town, walks);
	CensusCounts total{};
	btree::btree_map<TownID, CensusCounts> by_town;
	for (const CensusWalk &walk : walks) {
		/* A refused walk's shortest walk to any of its places within double the limit, in tiles past the limit. */
		const uint tiles = CensusTiles(walk.kind);
		std::optional<uint> shortest;
		if (walk.walks == 0) {
			const WalkPlace a = GetWalkPlace(walk.home);
			for (TileIndex place : walk.places) {
				const std::optional<uint> halves = WalkPlaceHalves(walk.home, place, PairSearchArea(a, GetWalkPlace(place), 2 * tiles), 2 * tiles);
				if (halves.has_value()) shortest = std::min(shortest.value_or(UINT_MAX), *halves);
			}
		}
		const uint over_tiles = shortest.has_value() ? (*shortest - std::min(*shortest, 2 * tiles) + 1) / 2 : UINT_MAX;
		const size_t over = over_tiles <= 2 ? 0 : (over_tiles <= 5 ? 1 : (over_tiles <= tiles ? 2 : 3));
		for (CensusCounts *counts : {&total, &by_town[walk.town]}) {
			CensusCount &count = (*counts)[to_underlying(walk.kind)];
			count.walks++;
			count.pairs += walk.places.size();
			count.pairs_refused += walk.places.size() - walk.walks;
			if (walk.walks != 0) continue;
			count.refused++;
			count.residents_refused += _peep_world.buildings.find(walk.home)->second.residents;
			count.over[over]++;
		}
	}
	const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
	if (town.has_value()) {
		PrintCensusLine(fmt::format("town,{},{}", *town, Town::Get(*town)->GetCachedName()), total, ms);
		for (const Object *o : Object::Iterate()) {
			if (o->type == OBJECT_FOOTPATH && o->town->index == *town) IConsolePrint(CC_INFO, "walkcensus,footpath,{},{},axis,{}", TileX(o->location.tile), TileY(o->location.tile), o->view == 0 ? 'x' : 'y');
		}
		/* The first refused walks to work, mapped, to see what keeps them out of walk. */
		uint mapped = 0;
		for (const CensusWalk &walk : walks) {
			if (walk.walks != 0 || walk.kind == CensusKind::Grocery || mapped >= CENSUS_EXAMPLES) continue;
			PrintWalkPair(walk.home, walk.places.front(), PEEP_WALK_TILES);
			mapped++;
		}
		return;
	}
	PrintCensusLine("all", total, ms);
	/* What the towns' footpaths took: their plots beside the houses and residents left. */
	uint64_t houses = 0;
	uint64_t houses_1x1 = 0;
	uint64_t residents = 0;
	for (const auto &[tile, building] : _peep_world.buildings) {
		if (!IsTileType(tile, TileType::House)) continue;
		houses++;
		if (HouseSpec::Get(GetHouseType(tile))->building_flags.Test(BuildingFlag::Size1x1)) houses_1x1++;
		residents += building.residents;
	}
	IConsolePrint(CC_INFO, "walkcensus,footpaths,{},houses,{},1x1,{},residents,{}", Object::GetTypeCount(OBJECT_FOOTPATH), houses, houses_1x1, residents);
	std::vector<const Town *> towns;
	for (const Town *t : Town::Iterate()) towns.push_back(t);
	std::ranges::sort(towns, [](const Town *a, const Town *b) { return a->cache.population != b->cache.population ? a->cache.population > b->cache.population : a->index < b->index; });
	if (towns.size() > CENSUS_TOP_TOWNS) towns.resize(CENSUS_TOP_TOWNS);
	for (const Town *t : towns) PrintCensusLine(fmt::format("town,{},{},residents,{}", t->index, t->GetCachedName(), t->cache.population), by_town[t->index], ms);
}
