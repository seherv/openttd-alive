/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_walker.cpp Walkers on the map (DESIGN.md Walkers on the map). Each walk a peep starts goes into its town's list here, on clients that draw.
 * Once a second the main view takes every walk of the towns it shows, and each walker traces its walk's way, which the figure follows by the walk's
 * start and end ticks. Peeps waiting at a bus stop stand on its kerb, and peeps eating out sit at their eatery's terrace tables. Nothing here is
 * game state. It only reads the peeps, the cargo and the map, and a joining client fills its lists as walks and sits start.
 */

#include "../stdafx.h"
#include "peep_walker.h"
#include "peep_route.h"
#include "peep_internal.h"
#include "peep_walk.h"
#include "peep_walkpair.h"
#include "peep_world.h"
#include "../bridge_map.h"
#include "../clear_map.h"
#include "../console_func.h"
#include "../gfx_func.h"
#include "../industry.h"
#include "../industrytype.h"
#include "../landscape.h"
#include "../object_map.h"
#include "../openttd.h"
#include "../road_light.h"
#include "../road_map.h"
#include "../roadstop_base.h"
#include "../roadveh.h"
#include "../settings_type.h"
#include "../sprite.h"
#include "../station_base.h"
#include "../tile_cmd.h"
#include "../town.h"
#include "../town_map.h"
#include "../tree_map.h"
#include "../tunnelbridge_map.h"
#include "../video/video_driver.hpp"
#include "../viewport_func.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../zoom_func.h"
#include "../table/sprites.h"

#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <span>
#include <unordered_map>
#include <unordered_set>

#include "../safeguards.h"

/** World units from a road tile's edge to the middle of its pavement, where figures walk and wait, measured on the town road sprite. */
static constexpr int32_t WALKER_KERB = 2;
/** World units from a diagonal piece's centreline to where figures walk: its kerb 5 out, as a straight's, then one onto the pavement. */
static constexpr float WALKER_PIECE_KERB = 6.0f;
static constexpr float PIECE_SQRT2 = 1.41421356f;
/** World units from a diagonal piece's centreline to its kerb, half a straight road's 3 to 13. */
static constexpr float PIECE_ROAD_HALF = 5.0f;
/** World units between standing figures, along a kerb or across open ground, about a figure's width. */
static constexpr int32_t CROWD_SPACING = 2;
/** Rows of places across the pavement, as many as fit outside the carriageway's 3 to 13 units on the high side. */
static constexpr int32_t CROWD_ROWS = 2;
/** Places round each crowd spot: all but one of its two units along by #CROWD_ROWS across, the gap differing by spot so the crowd stands loose, not in ranks. */
static constexpr uint CROWD_PLACES_PER_SPOT = CROWD_SPACING * CROWD_ROWS - 1;
/** World units a spot's place in the fill order may slip, so a crowd's far edge is ragged rather than a straight cut along the kerb. */
static constexpr int CROWD_RAGGED_UNITS = 6;
/** One waiting figure in this many looks along the road for the bus instead of across it. */
static constexpr uint32_t CROWD_LOOKOUT_EVERY = 4;
/** Road tiles along the road a crowd spills onto past its stop's own tiles, each way, once the kerb by the stop and the open ground beside it are full. */
static constexpr int CROWD_SPILL_TILES = 6;
/**
 * How many tiles out from a stop tile a crowd may stand on open ground. A town stop's eight neighbours are mostly road and houses, so one tile seldom finds ground.
 * A tile of ground holds about 150 figures, so two keep a big crowd off a long kerb band. A tile two out counts only past open ground or a road.
 */
static constexpr int CROWD_GROUND_REACH = 2;
/** World units of a park square's middle, from its north edge on both axes, that a crowd leaves to the fountain or statue. */
static constexpr int32_t PARK_MIDDLE_FROM = 4;
static constexpr int32_t PARK_MIDDLE_TO = 12;
/** Orders a crowd's spots by phase first: the kerb by the stop, then open ground, then the kerb along the road, then ground across another road. */
static constexpr int CROWD_PHASE_ORDER = 1 << 20;
/** Extra screen pixels around a figure that still count as a click on it, since it is only 4 pixels wide. */
static constexpr int WALKER_CLICK_MARGIN = 2;
/** Tiles past the view's edge a walk may start and still be sampled, since it can walk in. */
static constexpr int WALKER_VIEW_MARGIN_TILES = 4;
/** A tile's step along each map axis in viewport coordinates. */
static constexpr int SAMPLE_TILE_X = TILE_SIZE * 2 * ZOOM_BASE;
static constexpr int SAMPLE_TILE_Y = TILE_SIZE * ZOOM_BASE;
/** Tiles a walk reaches past its town's edge, for skipping towns far off the view. */
static constexpr int WALKER_TOWN_REACH_TILES = 24;
/** Microseconds a frame spends tracing new walkers' ways, so a zoom in spreads its traces over frames. */
static constexpr int64_t WALKER_TRACE_BUDGET_US = 500;
/** The least real time between samples a van event or a moving view asks for, so a busy morning in view or a fast ride followed resamples at most this often. */
static constexpr std::chrono::milliseconds WALKER_RESAMPLE_FLOOR{100};
/** The longest walk with no stop a walker traces, so its half tiles fit a WalkWayQuarter's byte. */
static constexpr uint WALKER_MAX_TILES = 127;
/** A figure's dirty rect height in viewport coordinates, over its 8 pixels with a margin. */
static constexpr int WALKER_RECT_HEIGHT = 10 * ZOOM_BASE;
/** Most guests of one eatery who stand by its entrance, once its seats are taken or where it has none: a group, not a crowd. */
static constexpr size_t EATERY_STANDING_MAX = 12;
/** Shirts in the bright, saturated company colours, which stand off pavement and road by day and under the night grade. */
static constexpr std::array<Colours, 7> WALKER_SHIRTS = {Colours::Pink, Colours::Yellow, Colours::Red, Colours::LightBlue, Colours::Green, Colours::Blue, Colours::Orange};
/** Trousers stay dark so the shirt reads as the figure's colour. */
static constexpr std::array<Colours, 6> WALKER_TROUSERS = {Colours::DarkBlue, Colours::Grey, Colours::Brown, Colours::DarkGreen, Colours::Mauve, Colours::Purple};

/** The van a walk with no stop gets into at its end or out of at its start, as it stood when the walk was listed. */
struct VanSide {
	int32_t x;
	int32_t y;
	Direction facing;
	bool out;   ///< The walk starts at the van, else it ends there.
	bool step;  ///< A step between the van and a door or the kerb, which the game skips: its peep is in the van or home already.
	int8_t shift; ///< Units along the van its side point moves, so riders getting in or out at once stand apart.
};

/** A walk running now: from its start and end ticks and its ends, a trace finds the way it walks. */
struct LiveWalk {
	ScaledTickCounter start;
	ScaledTickCounter end;
	uint32_t peep;
	TileIndex from;   ///< The walk's start, its end away from the stop for a zone walk.
	TileIndex to;     ///< The walk's end, the stop's sign for a zone walk.
	StationID stop;   ///< The stop whose zone it walks, INVALID_STATION for a walk with no stop.
	uint8_t tiles;    ///< The longest walk with no stop it could be.
	bool to_stop;     ///< A zone walk to the stop, else away from it.
	bool staged = false; ///< Listed by the test console, live until its end whatever its peep does.
	std::optional<VanSide> van{}; ///< The van it gets into or out of, none for a walk on foot all the way.
};

/** The last walk ListWalk listed, which a hook of the same tick tags as a walk from a van. */
struct ListedWalk {
	uint32_t peep = PEEP_NONE;
	TownID town = TownID::Invalid();
	size_t at = 0;
	ScaledTickCounter tick = 0;
};

/** Where a driver waiting at a van stop stands, kept while it waits and steps in, so its figure never jumps. */
struct VanSpot {
	TileIndex stop;
	int32_t x;
	int32_t y;
};

struct TownWalks {
	std::vector<LiveWalk> walks;
	size_t prune_at = 64;
};

/** A peep eating out now, at its place until its end tick. */
struct LiveSit {
	ScaledTickCounter end;
	uint32_t peep;
	TileIndex place;
};

/** A point on a traced way: a quarter's middle, or a building's. */
struct WalkerPoint {
	int32_t x;
	int32_t y;
	int16_t z;
	uint8_t halves;
	bool shown;           ///< Off a building, where a figure stands in the open.
	bool bridge_to_next;  ///< The step to the next point crosses a bridge, at the bridge's height.
};

struct Walker {
	LiveWalk walk;
	bool traced = false;
	bool failed = false;
	std::vector<WalkerPoint> way;
	bool visible = false;
	int32_t x = 0, y = 0, z = 0;
	SpriteID sprite = 0;
	PaletteID pal = PAL_NONE;
	Direction dir = Direction::S;
	bool standing = false;           ///< Waits at a stop or eats out, posed where the sample put it.
	bool seated = false;             ///< Standing, but on a terrace chair.
	uint32_t crowd_slot = 0;         ///< A standing walker's place in its stop's crowd or at its eatery, found again by its point each sample.
	Rect rect{};                     ///< In viewport coordinates, while visible.
};

static std::vector<TownWalks> _town_walks;
static std::vector<LiveSit> _sits;
static size_t _sits_prune_at = 64;
static std::vector<Walker> _walkers;
/** The visible walkers' indices by the top of their rect, so a dirty block reads only its band. */
static std::vector<uint32_t> _walker_rows;
/** The visible seated walkers by tile, which their eatery's tile draws. */
static std::vector<std::pair<TileIndex, uint32_t>> _seat_rows;
static bool _walker_rows_stale = true;
/** Whether walks are being listed: the setting is on and this client draws. */
static bool _walkers_on = false;
static std::chrono::steady_clock::time_point _last_sample{};

/** A view the figures are sampled for: the main view, or an open person window's picture. */
struct SampledView {
	const Window *window;
	ZoomLevel zoom;
	Point centre;
};

/** The views of the last sample, which a move past their margin resamples. */
static std::vector<SampledView> _sampled_views;
/** The last sample's view boxes, which a change at a van stop inside resamples at once. */
static std::vector<Rect> _sample_boxes;
static ListedWalk _last_listed;
/** A van event in the view asked for a sample sooner than the once a second. */
static bool _resample_due = false;
/** By peep, the kerb points drivers wait at van stops. */
static std::unordered_map<uint32_t, VanSpot> _van_spots;
/** The last tick a bus stopped by each kerb of a station, 0 for never. */
using BusKerbs = DiagDirectionIndexArray<ScaledTickCounter>;
/** Where buses stopped, by station and the stop they went on to. Seen on this client, never saved, so a loaded game starts with none. */
static std::map<std::pair<StationID, StationID>, BusKerbs> _bus_kerbs;
/** The tick #_van_sides_now holds the vans of, one entry for each walk into or out of one. */
static ScaledTickCounter _van_sides_tick = 0;
static std::vector<VehicleID> _van_sides_now;
static ScaledTickCounter _posed_tick = 0;
/** The peeps with an open person window, sampled wherever they walk. */
static std::vector<uint32_t> _pinned_peeps;
/** Redraws the armed bench still owes, run once the console is closed so it hides none of the view. */
static uint _bench_redraws = 0;
/** Set while the bench redraws without walkers, so both passes draw the same frame. */
static bool _bench_hide = false;

struct WalkerTimer {
	uint64_t runs = 0;
	uint64_t total_us = 0;
	uint64_t max_us = 0;

	void Add(std::chrono::steady_clock::duration took)
	{
		const uint64_t us = std::chrono::duration_cast<std::chrono::microseconds>(took).count();
		this->runs++;
		this->total_us += us;
		this->max_us = std::max(this->max_us, us);
	}
};

static struct WalkerStats {
	WalkerTimer sample;
	WalkerTimer trace;
	WalkerTimer pose;
	WalkerTimer draw;
	uint64_t noted = 0;
	uint64_t traces = 0;
	uint64_t failed = 0;
	uint64_t drawn = 0;
} _walker_stats;

static bool IsPinned(uint32_t peep)
{
	return std::ranges::find(_pinned_peeps, peep) != _pinned_peeps.end();
}

static uint64_t WalkerIdentity(uint32_t peep, ScaledTickCounter start)
{
	return static_cast<uint64_t>(peep) << 40 ^ start;
}

/** A fixed mix of @p value, for each walk's draw and each peep's clothes, the same on every frame. */
static uint32_t WalkerHash(uint64_t value)
{
	value ^= value >> 33;
	value *= 0xff51afd7ed558ccdULL;
	value ^= value >> 33;
	value *= 0xc4ceb9fe1a85ec53ULL;
	value ^= value >> 33;
	return static_cast<uint32_t>(value);
}

static bool IsWalkLive(const LiveWalk &walk, ScaledTickCounter now)
{
	if (walk.end <= now || walk.peep >= _peep_world.peeps.size()) return false;
	if (walk.staged) return true;
	const Peep &peep = _peep_world.peeps[walk.peep];
	if (walk.van.has_value() && walk.van->step) return peep.state == (walk.van->out ? PeepState::Home : PeepState::InVan);
	return peep.next_event == walk.end && (peep.state == PeepState::Walking || peep.state == PeepState::ToStation || peep.state == PeepState::InCar);
}

/** The town a walk from @p tile belongs to, for the lists. */
static TownID WalkTown(TileIndex tile)
{
	switch (GetTileType(tile)) {
		case TileType::House: return GetTownIndex(tile);
		case TileType::Industry: return Industry::GetByTile(tile)->town->index;
		case TileType::Station: {
			const BaseStation *st = BaseStation::GetByTile(tile);
			if (st->town != nullptr) return st->town->index;
			break;
		}
		default: break;
	}
	const Town *town = ClosestTownFromTile(tile, UINT_MAX);
	return town != nullptr ? town->index : TownID::Invalid();
}

static bool IsSitLive(const LiveSit &sit, ScaledTickCounter now)
{
	if (sit.end <= now || sit.peep >= _peep_world.peeps.size()) return false;
	const Peep &peep = _peep_world.peeps[sit.peep];
	return peep.next_event == sit.end && peep.state == PeepState::Visiting && peep.place == sit.place;
}

static void ListWalk(TownID town, const LiveWalk &walk)
{
	_last_listed = {};
	if (town == TownID::Invalid()) return;
	_walker_stats.noted++;
	if (_town_walks.size() <= town.base()) _town_walks.resize(town.base() + 1);
	TownWalks &list = _town_walks[town.base()];
	/* A watched peep's figure starts with its walk rather than at the next sample. */
	if (IsPinned(walk.peep)) _last_sample = {};
	if (list.walks.size() >= list.prune_at) {
		std::erase_if(list.walks, [&](const LiveWalk &w) { return !IsWalkLive(w, _scaled_tick_counter); });
		list.prune_at = std::max<size_t>(64, list.walks.size() * 2);
	}
	list.walks.push_back(walk);
	_last_listed = {walk.peep, town, list.walks.size() - 1, _scaled_tick_counter};
}

void NoteWalkerZoneWalk(uint32_t peep, StationID stop, TileIndex distant, bool to_stop)
{
	if (!_walkers_on) return;
	const Station *st = Station::GetIfValid(stop);
	if (st == nullptr) return;
	const LiveWalk walk{_scaled_tick_counter, _peep_world.peeps[peep].next_event, peep, distant, st->xy, stop, 0, to_stop};
	ListWalk(st->town != nullptr ? st->town->index : WalkTown(distant), walk);
}

void NoteWalkerPlaceWalk(uint32_t peep, TileIndex from, TileIndex to, uint tiles)
{
	if (!_walkers_on || from == INVALID_TILE || to == INVALID_TILE) return;
	const LiveWalk walk{_scaled_tick_counter, _peep_world.peeps[peep].next_event, peep, from, to, StationID::Invalid(), static_cast<uint8_t>(std::min(tiles, WALKER_MAX_TILES)), false};
	ListWalk(WalkTown(from), walk);
}

std::optional<uint> StageWalkers(TileIndex from, TileIndex to, uint count)
{
	static std::vector<WalkWayQuarter> way;
	/* Carries on across calls, so walks staged in one tick never share a walker's identity. */
	static uint32_t next_peep = 0;
	if (!_walkers_on || _peep_world.peeps.empty()) return std::nullopt;
	const uint tiles = std::min(DistanceManhattan(from, to) * 2, WALKER_MAX_TILES);
	const std::optional<uint> halves = TracePlaceWalkWay(from, to, tiles, way);
	if (!halves.has_value() || *halves == 0) return 0;
	const ScaledTickCounter duration = *halves * PEEP_WALK_TICKS_PER_TILE / 2;
	const size_t peeps = _peep_world.peeps.size();
	count = std::min<uint>(count, _settings_client.gui.max_walkers);
	for (uint i = 0; i < count; i++) {
		for (size_t tried = 0; tried < peeps; tried++) {
			next_peep = (next_peep + 1) % peeps;
			if (!IsPinned(next_peep) && _peep_world.peeps[next_peep].state != PeepState::Free) break;
		}
		/* Spread along the way, so one shot shows figures at every point of it. */
		const ScaledTickCounter start = _scaled_tick_counter - std::min<ScaledTickCounter>(_scaled_tick_counter, duration * i / count);
		const LiveWalk walk{start, start + duration, next_peep, from, to, StationID::Invalid(), static_cast<uint8_t>(tiles), false, true};
		ListWalk(WalkTown(from), walk);
	}
	_last_sample = {};
	return *halves;
}

void NoteWalkerSit(uint32_t peep, TileIndex place)
{
	if (!_walkers_on) return;
	_walker_stats.noted++;
	if (_sits.size() >= _sits_prune_at) {
		std::erase_if(_sits, [&](const LiveSit &sit) { return !IsSitLive(sit, _scaled_tick_counter); });
		_sits_prune_at = std::max<size_t>(64, _sits.size() * 2);
	}
	_sits.push_back({_peep_world.peeps[peep].next_event, peep, place});
}

static void MarkWalkerDirty(const Walker &walker)
{
	if (!walker.visible) return;
	MarkAllViewportsDirty(walker.rect.left, walker.rect.top, walker.rect.right, walker.rect.bottom, VMDF_NOT_LANDSCAPE | VMDF_NOT_MAP_MODE);
}

void ClearWalkers()
{
	for (const Walker &walker : _walkers) MarkWalkerDirty(walker);
	_walkers.clear();
	_walker_rows_stale = true;
	_town_walks.clear();
	_sits.clear();
	_van_spots.clear();
	_bus_kerbs.clear();
	_van_sides_now.clear();
	_last_listed = {};
	_resample_due = false;
	_sampled_views.clear();
	_sample_boxes.clear();
	ClearPeepRiders();
}

/** The view's box in viewport coordinates, grown by @p margin_x and @p margin_y. */
static Rect ViewBox(const Viewport &vp, int margin_x, int margin_y)
{
	return {vp.virtual_left - margin_x, vp.virtual_top - margin_y, vp.virtual_left + vp.virtual_width + margin_x, vp.virtual_top + vp.virtual_height + margin_y};
}

static bool InBox(const Rect &box, Point pt)
{
	return pt.x >= box.left && pt.x < box.right && pt.y >= box.top && pt.y < box.bottom;
}

static bool InAnyBox(std::span<const Rect> boxes, Point pt)
{
	return std::ranges::any_of(boxes, [pt](const Rect &box) { return InBox(box, pt); });
}

static Point TilePoint(TileIndex tile)
{
	return RemapCoords(TileX(tile) * TILE_SIZE + TILE_SIZE / 2, TileY(tile) * TILE_SIZE + TILE_SIZE / 2, TileHeight(tile) * TILE_HEIGHT);
}

static uint64_t IdentityOf(const Walker &walker)
{
	return WalkerIdentity(walker.walk.peep, walker.walk.start);
}

/** The walk of @p peep running now in the lists, the latest begun, or nullptr. */
static const LiveWalk *FindLiveWalk(uint32_t peep, ScaledTickCounter now)
{
	const LiveWalk *found = nullptr;
	for (const TownWalks &list : _town_walks) {
		for (const LiveWalk &walk : list.walks) {
			if (walk.peep != peep || !IsWalkLive(walk, now)) continue;
			if (found == nullptr || walk.start > found->start) found = &walk;
		}
	}
	return found;
}

/** Which of a road tile's axes a figure on it keeps to the kerb along: across a straight road, both on a bend, a junction or a road's end. */
static std::pair<bool, bool> KerbAxes(TileIndex tile)
{
	const auto across = [](Axis road) { return road == Axis::X ? std::pair{false, true} : std::pair{true, false}; };
	switch (GetTileType(tile)) {
		case TileType::Road: {
			if (IsRoadDepot(tile)) return {false, false};
			if (IsLevelCrossing(tile)) return across(GetCrossingRoadAxis(tile));
			/* A diagonal piece's kerbs run along neither axis. A junction tile keeps its straight's kerbs, then KeepToPieceKerb. */
			if (HasRoadHalfPieces(tile) && !IsRoadHalfPieceJunctionTile(tile)) return {false, false};
			const RoadBits bits = GetAllRoadBits(tile);
			if (bits == ROAD_X) return across(Axis::X);
			if (bits == ROAD_Y) return across(Axis::Y);
			return {true, true};
		}
		case TileType::Station:
			if (IsDriveThroughStopTile(tile)) return across(GetDriveThroughStopAxis(tile));
			return {false, false};
		case TileType::TunnelBridge:
			if (GetTunnelBridgeTransportType(tile) == TransportType::Road) return across(DiagDirToAxis(GetTunnelBridgeDirection(tile)));
			return {false, false};
		default:
			return {false, false};
	}
}

/** A diagonal piece's centreline in a tile's world units: the points where nx * x + ny * y equals c. */
struct PieceLine {
	int nx;
	int ny;
	int c;

	/** The signed distance of @p x, @p y from the line in world units. */
	float Distance(float x, float y) const
	{
		return (this->nx * x + this->ny * y - this->c) / PIECE_SQRT2;
	}
};

static PieceLine PieceLineOf(Track track)
{
	switch (track) {
		case TRACK_UPPER: return {1, 1, 8};
		case TRACK_LOWER: return {1, 1, 24};
		case TRACK_LEFT: return {1, -1, 8};
		default: return {1, -1, -8};
	}
}

/** The line of the piece on @p tile nearest the middle of quarter @p corner, and the side of it the walk graph puts that quarter on, as +1 or -1. */
static std::pair<PieceLine, float> PieceKerbOf(TileIndex tile, uint8_t corner)
{
	const float qx = (corner & 1) != 0 ? 12.0f : 4.0f;
	const float qy = (corner & 2) != 0 ? 12.0f : 4.0f;
	PieceLine nearest{};
	float nearest_distance = std::numeric_limits<float>::max();
	for (Track track : SetTrackBitIterator(GetRoadHalfPieces(tile))) {
		const PieceLine line = PieceLineOf(track);
		const float distance = line.Distance(qx, qy);
		if (std::abs(distance) >= std::abs(nearest_distance)) continue;
		nearest = line;
		nearest_distance = distance;
	}
	/* The quarter the centreline halves belongs to its corner's side, away from the tile's middle (ClassifyWalkTile's stock corner arms). */
	if (nearest_distance == 0.0f) return {nearest, nearest.Distance(8.0f, 8.0f) > 0.0f ? -1.0f : 1.0f};
	return {nearest, nearest_distance > 0.0f ? 1.0f : -1.0f};
}

/**
 * Moves @p x, @p y, quarter @p corner's point on piece tile @p tile in world units within the tile, onto the pavement past the kerb of its nearest
 * piece on the quarter's side. A lone piece or pair's points all go onto that line, so a walk follows the diagonal. On a junction tile only a point
 * nearer the piece than the pavement moves, so the straight's kerb points stay.
 */
static void KeepToPieceKerb(TileIndex tile, uint8_t corner, int32_t &x, int32_t &y)
{
	const auto [line, side] = PieceKerbOf(tile, corner);
	const float distance = line.Distance(static_cast<float>(x), static_cast<float>(y));
	if (IsRoadHalfPieceJunctionTile(tile) && distance * side >= WALKER_PIECE_KERB) return;
	const float shift = (side * WALKER_PIECE_KERB - distance) / PIECE_SQRT2;
	/* A piece's far corner has no pavement inside the tile, so its point sits on the tile corner itself. */
	const int32_t last = static_cast<int32_t>(TILE_SIZE);
	x = std::clamp<int32_t>(static_cast<int32_t>(std::lround(x + line.nx * shift)), 0, last);
	y = std::clamp<int32_t>(static_cast<int32_t>(std::lround(y + line.ny * shift)), 0, last);
}

/** The Direction a figure walking world @p dx, @p dy faces: along an axis, or across a tile's diagonal. */
static std::optional<Direction> FacingOf(float dx, float dy)
{
	if (std::abs(dx) < 0.5f && std::abs(dy) < 0.5f) return std::nullopt;
	static constexpr float TAN_HALF_SECTOR = 0.414f;
	if (std::abs(dy) < TAN_HALF_SECTOR * std::abs(dx)) return dx < 0 ? Direction::NE : Direction::SW;
	if (std::abs(dx) < TAN_HALF_SECTOR * std::abs(dy)) return dy < 0 ? Direction::NW : Direction::SE;
	if (dx < 0) return dy < 0 ? Direction::N : Direction::E;
	return dy < 0 ? Direction::W : Direction::S;
}

/** Whether a crowd spills along the kerb onto @p tile, a road or a drive-through stop the road along @p along goes on through. */
static bool IsCrowdKerbTile(TileIndex tile, Axis along)
{
	if (IsTileType(tile, TileType::Station)) return IsDriveThroughStopTile(tile) && GetDriveThroughStopAxis(tile) == along;
	if (!IsNormalRoadTile(tile) || HasRoadHalfPieces(tile)) return false;
	const RoadBits through = AxisToRoadBits(along);
	return (GetAllRoadBits(tile) & through) == through;
}

/** The arm of a road along @p along that leaves by its @p high_side kerb, whose mouth cuts that kerb. */
static RoadBits KerbSideArm(Axis along, bool high_side)
{
	if (along == Axis::X) return high_side ? ROAD_SE : ROAD_NW;
	return high_side ? ROAD_SW : ROAD_NE;
}

/** Every side of a road. */
static constexpr DiagDirections ALL_KERBS{DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW};

/** The way from a road along @p along to its kerb, the one at the higher coordinate when @p high_side. */
static DiagDirection KerbSide(Axis along, bool high_side)
{
	const DiagDirection high = AxisToDiagDir(OtherAxis(along));
	return high_side ? high : ReverseDiagDir(high);
}

/** The way from the road to the kerb that traffic going @p heading drives by. */
static DiagDirection KerbOfTraffic(DiagDirection heading)
{
	const bool right = _settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right;
	return ChangeDiagDir(heading, right ? DiagDirDiff::Right90 : DiagDirDiff::Left90);
}

/** A square of places where waiting figures stand: on a kerb facing the road, or on open ground facing the stop. */
struct CrowdSpot {
	int32_t x;
	int32_t y;
	Axis along; ///< The kerb's way, or X on open ground.
	Direction facing;
	int order; ///< The phase by #CROWD_PHASE_ORDER, then nearest the stop.
	int8_t outward; ///< The step across the kerb away from the road toward the tile edge, or +1 on open ground.
	uint32_t hash; ///< From the spot's place, so its gap and lookouts stay put from one redraw to the next.
	bool kerb; ///< On a kerb, where some figures look up the road for the bus, rather than on open ground.
	DiagDirections kerbs; ///< The sides of the road it is on, each as the way from the road to its kerb.
	int8_t diag_y = 0; ///< On a diagonal piece's kerb, which runs along x and this along y, else 0.
	int8_t outward_y = 0; ///< On a diagonal kerb, the step away from the road along y, beside #outward along x.
};

/** A hash of the world point @p x, @p y, the same on every redraw. */
static uint32_t CrowdHash(int32_t x, int32_t y)
{
	uint32_t hash = static_cast<uint32_t>(x) * 0x9E3779B1u ^ static_cast<uint32_t>(y) * 0x85EBCA77u;
	hash ^= hash >> 15;
	hash *= 0xC2B2AE3Du;
	return hash ^ (hash >> 13);
}

/**
 * Add the spots of the kerb along @p along on @p side of road tile @p on, the low side at the smaller coordinate, facing the road, ordered @p distance
 * tiles out and then by how near the tile's middle they lie.
 */
static void AddKerbTileSpots(std::vector<CrowdSpot> &spots, TileIndex on, Axis along, bool high_side, int distance)
{
	const DiagDirection kerb = KerbSide(along, high_side);
	const Direction facing = DiagDirToDir(ReverseDiagDir(kerb));
	static constexpr int32_t MOUTH_FROM = 3;
	static constexpr int32_t MOUTH_TO = 13;
	const int32_t cross = (along == Axis::X ? TileY(on) : TileX(on)) * TILE_SIZE + (high_side ? TILE_SIZE - WALKER_KERB : WALKER_KERB);
	const int32_t start = (along == Axis::X ? TileX(on) : TileY(on)) * TILE_SIZE;
	/* A side road leaving by this kerb leaves only the pavement corners either side of its mouth. */
	const bool cut = IsNormalRoadTile(on) && GetAllRoadBits(on).Any(KerbSideArm(along, high_side));
	for (int32_t offset = CROWD_SPACING; offset < static_cast<int32_t>(TILE_SIZE); offset += CROWD_SPACING) {
		/* A spot's places run a unit along from it, so the one just short of the mouth would stand in it. */
		if (cut && offset + CROWD_SPACING - 1 >= MOUTH_FROM && offset <= MOUTH_TO) continue;
		const int32_t x = along == Axis::X ? start + offset : cross;
		const int32_t y = along == Axis::X ? cross : start + offset;
		const uint32_t hash = CrowdHash(x, y);
		const int ragged = static_cast<int>(hash % CROWD_RAGGED_UNITS);
		const int order = distance * static_cast<int>(TILE_SIZE) + std::abs(offset - static_cast<int32_t>(TILE_SIZE) / 2) + ragged;
		spots.push_back({x, y, along, facing, order, static_cast<int8_t>(high_side ? 1 : -1), hash, true, kerb});
	}
}

/**
 * Add the spots of the pavement of lone diagonal piece tile @p on on its own side of the piece, ordered @p distance tiles out. The other side's pavement
 * lies on the run's next tiles, and a pair's outer kerbs on the lone tiles either side of it, so each kerb is added once.
 */
static void AddPieceKerbSpots(std::vector<CrowdSpot> &spots, TileIndex on, int distance)
{
	const TrackBits pieces = GetRoadHalfPieces(on);
	if (!HasExactlyOneBit(pieces) || IsRoadHalfPieceJunctionTile(on)) return;
	const PieceLine line = PieceLineOf(FindFirstTrack(pieces));
	const float middle = static_cast<float>(TILE_SIZE) / 2;
	const float side = line.Distance(middle, middle) > 0.0f ? 1.0f : -1.0f;
	const float shift = (side * WALKER_PIECE_KERB - line.Distance(middle, middle)) / PIECE_SQRT2;
	const int32_t foot_x = static_cast<int32_t>(std::lround(middle + line.nx * shift));
	const int32_t foot_y = static_cast<int32_t>(std::lround(middle + line.ny * shift));
	const int8_t diag_y = static_cast<int8_t>(-line.ny);
	const int8_t out_x = static_cast<int8_t>(side * line.nx);
	const int8_t out_y = static_cast<int8_t>(side * line.ny);
	const Direction facing = *FacingOf(-out_x * 8.0f, -out_y * 8.0f);
	const int32_t last = static_cast<int32_t>(TILE_SIZE) - 1;
	const auto inside = [&](int32_t x, int32_t y) { return x >= 0 && y >= 0 && x <= last && y <= last; };
	for (int32_t step = -static_cast<int32_t>(TILE_SIZE); step <= static_cast<int32_t>(TILE_SIZE); step += CROWD_SPACING) {
		const int32_t lx = foot_x + step;
		const int32_t ly = foot_y + step * diag_y;
		if (!inside(lx, ly) || !inside(lx + CROWD_SPACING - 1 + (CROWD_ROWS - 1) * out_x, ly + (CROWD_SPACING - 1) * diag_y + (CROWD_ROWS - 1) * out_y)) continue;
		const int32_t x = static_cast<int32_t>(TileX(on) * TILE_SIZE) + lx;
		const int32_t y = static_cast<int32_t>(TileY(on) * TILE_SIZE) + ly;
		const uint32_t hash = CrowdHash(x, y);
		const int order = distance * static_cast<int>(TILE_SIZE) + std::abs(step) + static_cast<int>(hash % CROWD_RAGGED_UNITS);
		spots.push_back({x, y, Axis::X, facing, order, out_x, hash, true, ALL_KERBS, diag_y, out_y});
	}
}

/**
 * Add the spots of the kerb along @p along, on the high side when @p high_side, of the road tiles past road tile @p tile both ways, up to
 * #CROWD_SPILL_TILES of them while the road goes on.
 */
static void AddFarKerbSpots(std::vector<CrowdSpot> &spots, TileIndex tile, Axis along, bool high_side)
{
	const size_t first = spots.size();
	for (const DiagDirection way : {AxisToDiagDir(along), ReverseDiagDir(AxisToDiagDir(along))}) {
		TileIndex on = tile;
		for (int distance = 1; distance <= CROWD_SPILL_TILES; distance++) {
			on = TileAddByDiagDir(on, way);
			if (!IsValidTile(on) || !IsCrowdKerbTile(on, along)) break;
			AddKerbTileSpots(spots, on, along, high_side, distance);
		}
	}
	for (size_t i = first; i < spots.size(); i++) spots[i].order += 2 * CROWD_PHASE_ORDER;
}

/**
 * Whether a crowd can stand on @p tile as open ground: grass or rough land, trees standing on it included, a footpath plot, or a town's park,
 * fountain or statue square. Never a road, rail, water, other house or industry.
 */
static bool IsCrowdGroundTile(TileIndex tile)
{
	if (IsTileType(tile, TileType::Object)) return IsObjectType(tile, OBJECT_FOOTPATH);
	if (IsTileType(tile, TileType::House)) return IsHouseCompleted(tile) && IsPeepParkHouse(HouseSpec::Get(GetHouseType(tile)));
	if (IsTileType(tile, TileType::Trees)) {
		const TreeGround ground = GetTreeGround(tile);
		/* Snow lies on grass under trees as its own ground, while clear grass keeps snow in a separate bit. */
		if (ground == TreeGround::SnowOrDesert) return _settings_game.game_creation.landscape != LandscapeType::Tropic;
		return ground == TreeGround::Grass || ground == TreeGround::Rough || ground == TreeGround::RoughSnow;
	}
	if (!IsTileType(tile, TileType::Clear)) return false;
	const ClearGround ground = GetClearGround(tile);
	return ground == ClearGround::Grass || ground == ClearGround::Rough;
}

/** Whether a crowd reaches open ground through @p tile, a tile between it and its stop: across more ground or a road, not past a building. */
static bool IsCrowdWayTile(TileIndex tile)
{
	return IsCrowdGroundTile(tile) || IsNormalRoadTile(tile) || IsStationRoadStopTile(tile);
}

/**
 * Add the spots of the open ground within #CROWD_GROUND_REACH tiles of stop tile @p stop, squares of places a figure apart across each ground tile,
 * nearest the stop's middle first with a ragged slip, each facing the stop. Ground across a road from the stop fills last of all, and the middle
 * of a festival has neither @p behind nor @p along. For a bay stop, @p behind points from the bay away from its road, and ground that way is
 * skipped, since it lies far from where buses board.
 */
static void AddGroundSpots(std::vector<CrowdSpot> &spots, TileIndex stop, std::optional<DiagDirection> behind, std::optional<Axis> along = std::nullopt)
{
	const TileIndexDiffC back = behind.has_value() ? TileIndexDiffCByDiagDir(*behind) : TileIndexDiffC{0, 0};
	const int32_t mid_x = static_cast<int32_t>(TileX(stop) * TILE_SIZE + TILE_SIZE / 2);
	const int32_t mid_y = static_cast<int32_t>(TileY(stop) * TILE_SIZE + TILE_SIZE / 2);
	for (int dy = -CROWD_GROUND_REACH; dy <= CROWD_GROUND_REACH; dy++) {
		for (int dx = -CROWD_GROUND_REACH; dx <= CROWD_GROUND_REACH; dx++) {
			const int tx = static_cast<int>(TileX(stop)) + dx;
			const int ty = static_cast<int>(TileY(stop)) + dy;
			if (tx < 0 || ty < 0 || tx >= static_cast<int>(Map::SizeX()) || ty >= static_cast<int>(Map::SizeY())) continue;
			if (dx * back.x + dy * back.y > 0) continue;
			const TileIndex tile = TileXY(tx, ty);
			if (!IsCrowdGroundTile(tile)) continue;
			const int between_x = dx - (std::abs(dx) > 1 ? (dx > 0 ? 1 : -1) : 0);
			const int between_y = dy - (std::abs(dy) > 1 ? (dy > 0 ? 1 : -1) : 0);
			const bool next_to_stop = between_x == dx && between_y == dy;
			const TileIndex between = TileXY(TileX(stop) + between_x, TileY(stop) + between_y);
			if (!next_to_stop && !IsCrowdWayTile(between)) continue;
			const bool at_stop = behind.has_value() || along.has_value();
			const int phase = at_stop && !next_to_stop && IsNormalRoadTile(between) ? 3 : 1;
			const bool park = IsTileType(tile, TileType::House);
			DiagDirections kerbs = ALL_KERBS;
			if (behind.has_value()) {
				kerbs = *behind;
			} else if (along.has_value()) {
				const int across = *along == Axis::X ? dy : dx;
				if (across != 0) kerbs = KerbSide(*along, across > 0);
			}
			/* Squares from a unit in to a unit short of the far edge, so no figure stands on the tile's rim by a road. */
			for (int32_t oy = 1; oy + 1 < static_cast<int32_t>(TILE_SIZE); oy += CROWD_SPACING) {
				for (int32_t ox = 1; ox + 1 < static_cast<int32_t>(TILE_SIZE); ox += CROWD_SPACING) {
					/* A park's middle holds its fountain or statue, so its crowd stands round the rim. */
					if (park && ox >= PARK_MIDDLE_FROM && ox < PARK_MIDDLE_TO && oy >= PARK_MIDDLE_FROM && oy < PARK_MIDDLE_TO) continue;
					const int32_t x = tx * TILE_SIZE + ox;
					const int32_t y = ty * TILE_SIZE + oy;
					const uint32_t hash = CrowdHash(x, y);
					const float to_x = static_cast<float>(mid_x - x);
					const float to_y = static_cast<float>(mid_y - y);
					const int ragged = static_cast<int>(hash % CROWD_RAGGED_UNITS);
					const int order = phase * CROWD_PHASE_ORDER + static_cast<int>(std::hypot(to_x, to_y)) + ragged;
					const Direction facing = FacingOf(to_x, to_y).value_or(Direction::S);
					spots.push_back({x, y, Axis::X, facing, order, 1, hash, false, kerbs});
				}
			}
		}
	}
}

/** Where place @p place of @p spot's square lies: all but the spot's gap, two units along the kerb by #CROWD_ROWS back from it. */
static std::pair<int32_t, int32_t> CrowdPlacePoint(const CrowdSpot &spot, uint32_t place)
{
	const uint32_t gap = (spot.hash >> 16) % (CROWD_PLACES_PER_SPOT + 1);
	const int32_t cell = static_cast<int32_t>(place < gap ? place : place + 1);
	const int32_t along = cell % CROWD_SPACING;
	if (spot.diag_y != 0) {
		const int32_t row = cell / CROWD_SPACING;
		return {spot.x + along + row * spot.outward, spot.y + along * spot.diag_y + row * spot.outward_y};
	}
	const int32_t back = (cell / CROWD_SPACING) * spot.outward;
	return {spot.x + (spot.along == Axis::X ? along : back), spot.y + (spot.along == Axis::Y ? along : back)};
}

/** The mix that picks whether the figure at place @p place of @p spot looks along the road, and which way, the same on every redraw. */
static uint32_t SpotLook(const CrowdSpot &spot, uint32_t place)
{
	return (spot.hash >> 8) + place;
}

/** The way a figure on @p spot's kerb faces when it looks along the road, up or down it by @p look. */
static Direction AlongKerbFacing(const CrowdSpot &spot, uint32_t look)
{
	const bool up_road = ((look >> 2) & 1) != 0;
	if (spot.diag_y != 0) {
		const float way = up_road ? -8.0f : 8.0f;
		return *FacingOf(way, way * spot.diag_y);
	}
	if (spot.along == Axis::X) return up_road ? Direction::NE : Direction::SW;
	return up_road ? Direction::NW : Direction::SE;
}

/** Merges the spots of @p spots on one place, two stops' or a crossing's two kerbs', into the one first in fill order, on the kerbs of both, then sorts them in fill order. */
static void MergeSpots(std::vector<CrowdSpot> &spots)
{
	std::ranges::sort(spots, {}, [](const CrowdSpot &spot) { return std::tuple{spot.x, spot.y, spot.order}; });
	auto last = spots.begin();
	for (auto spot = spots.begin(); spot != spots.end(); ++spot) {
		if (spot != spots.begin() && spot->x == last->x && spot->y == last->y) last->kerbs.Set(spot->kerbs);
		else if (spot != spots.begin()) *++last = *spot;
	}
	if (!spots.empty()) spots.erase(last + 1, spots.end());
	std::ranges::sort(spots, {}, [](const CrowdSpot &spot) { return std::tuple{spot.order, spot.x, spot.y}; });
}

/**
 * The crowd spots of @p st's bus stops in fill order: the kerbs by each stop, both of a drive-through stop and the one in front of a bay, then the
 * open ground round them, then the kerbs along the road.
 */
static void CrowdSpots(const Station *st, std::vector<CrowdSpot> &spots)
{
	spots.clear();
	for (const RoadStop *stop = st->bus_stops; stop != nullptr; stop = stop->next) {
		const TileIndex tile = stop->xy;
		if (IsDriveThroughStopTile(tile)) {
			const Axis along = GetDriveThroughStopAxis(tile);
			AddGroundSpots(spots, tile, std::nullopt, along);
			for (const bool high_side : {false, true}) {
				AddKerbTileSpots(spots, tile, along, high_side, 0);
				AddFarKerbSpots(spots, tile, along, high_side);
			}
			continue;
		}
		const DiagDirection entrance = GetBayRoadStopDir(tile);
		const TileIndex front = TileAddByDiagDir(tile, entrance);
		if (!IsValidTile(front) || !IsNormalRoadTile(front)) continue;
		AddGroundSpots(spots, tile, ReverseDiagDir(entrance));
		/* The front road's kerb toward the bay: the high side when the entrance faces the lower coordinate. */
		const bool high_side = entrance == DiagDirection::NE || entrance == DiagDirection::NW;
		const Axis along = entrance == DiagDirection::NE || entrance == DiagDirection::SW ? Axis::Y : Axis::X;
		AddKerbTileSpots(spots, front, along, high_side, 0);
		AddFarKerbSpots(spots, front, along, high_side);
	}
	MergeSpots(spots);
}

/** Moves @p kept's walker of @p identity into @p sampled when it has one, else returns false. */
static bool TakeKept(std::vector<Walker> &kept, uint64_t identity, std::vector<Walker> &sampled)
{
	auto found = std::ranges::lower_bound(kept, identity, {}, IdentityOf);
	if (found == kept.end() || IdentityOf(*found) != identity || found->walk.end == 0) return false;
	sampled.push_back(std::move(*found));
	/* Taken: the moved-from walker keeps its identity, so the search order holds. */
	found->walk.end = 0;
	return true;
}

/** How long a kerb no bus stops by any more is still waited at, past the last bus by another. */
static constexpr ScaledTickCounter BUS_KERB_TICKS = 3 * PEEP_TICKS_PER_DAY;

void NoteWalkerBus(const Vehicle *v)
{
	const CargoType cargo = PeepCargo();
	if (!_walkers_on || v->type != VehicleType::Road || v->orders == nullptr || !IsValidCargoType(cargo) || !IsStationRoadStopTile(v->tile) || !IsBusStop(v->tile)) return;
	const DiagDirection kerb = IsDriveThroughStopTile(v->tile) ? KerbOfTraffic(DirToDiagDir(v->direction)) : ReverseDiagDir(GetBayRoadStopDir(v->tile));
	const CargoTypes riders = CargoTypes{}.Set(cargo);
	for (const StationID next : v->orders->GetNextStoppingStation(v, riders).station) _bus_kerbs[{v->last_station_visited, next}][kerb] = _scaled_tick_counter;
}

/**
 * The kerbs where the next bus from @p st to @p next stops: where its buses were seen to stop, else the side a bus on its way there drives on,
 * going by where @p next lies along the road. Every kerb when nobody knows.
 */
static DiagDirections KerbsToward(const Station *st, StationID next)
{
	const Station *to = Station::GetIfValid(next);
	if (to == nullptr) return ALL_KERBS;
	DiagDirections kerbs;
	if (const auto seen = _bus_kerbs.find({st->index, next}); seen != _bus_kerbs.end()) {
		const ScaledTickCounter latest = std::ranges::max(seen->second);
		for (const DiagDirection kerb : EnumRange(DiagDirection::End)) {
			const ScaledTickCounter at = seen->second[kerb];
			if (at != 0 && latest - at <= BUS_KERB_TICKS) kerbs.Set(kerb);
		}
		return kerbs;
	}
	for (const RoadStop *stop = st->bus_stops; stop != nullptr; stop = stop->next) {
		if (!IsDriveThroughStopTile(stop->xy)) {
			kerbs.Set(ReverseDiagDir(GetBayRoadStopDir(stop->xy)));
			continue;
		}
		const Axis along = GetDriveThroughStopAxis(stop->xy);
		const int ahead = along == Axis::X ? static_cast<int>(TileX(to->xy)) - static_cast<int>(TileX(stop->xy)) : static_cast<int>(TileY(to->xy)) - static_cast<int>(TileY(stop->xy));
		if (ahead == 0) {
			kerbs.Set(AxisToDiagDirs(OtherAxis(along)));
			continue;
		}
		const DiagDirection up_axis = AxisToDiagDir(along);
		kerbs.Set(KerbOfTraffic(ahead > 0 ? up_axis : ReverseDiagDir(up_axis)));
	}
	return kerbs;
}

/** A world point where a still figure stands, and the sides of the road it is on. */
struct StillPlace {
	int32_t x;
	int32_t y;
	DiagDirections kerbs = ALL_KERBS;
};

/** A peep who waits or eats at a place, and the sides of the road it wants to stand on. */
struct StillPeep {
	uint32_t peep;
	DiagDirections kerbs = ALL_KERBS;
};

/** @p x, @p y as one key, for the points a sample's still figures already hold. */
static uint64_t StillPlaceKey(int32_t x, int32_t y)
{
	return (uint64_t{static_cast<uint32_t>(x)} << 32) | static_cast<uint32_t>(y);
}

/**
 * Takes into @p sampled a still figure for each of @p peeps, who wait or eat at one place, named by @p stop and @p at, at the points @p places in
 * fill order. A figure kept from the last sample keeps its point while the place still offers it, so a boarding, a guest leaving or a new house
 * on the ground moves nobody else. Newcomers take the free places on their side of the road in order, and once that side is full any other. A point
 * in @p claimed, held by another place's figure this sample, is never taken twice. Peeps past the last free place are not drawn, since they would
 * stand exactly on another.
 * @return Where the place's figures start in @p sampled.
 */
static size_t TakeStillPlaces(std::span<const StillPeep> peeps, std::span<const StillPlace> places, StationID stop, TileIndex at, std::unordered_set<uint64_t> &claimed, std::vector<Walker> &kept, std::vector<Walker> &sampled, size_t room)
{
	static std::vector<std::pair<uint64_t, uint32_t>> by_point;
	static std::vector<StillPeep> newcomers;
	static std::vector<std::pair<size_t, DiagDirections>> across;
	by_point.clear();
	for (uint32_t slot = 0; slot < places.size(); slot++) by_point.emplace_back(StillPlaceKey(places[slot].x, places[slot].y), slot);
	std::ranges::sort(by_point);
	newcomers.clear();
	across.clear();
	const size_t first = sampled.size();
	for (const StillPeep &still : peeps) {
		if (sampled.size() >= room) break;
		if (!TakeKept(kept, WalkerIdentity(still.peep, 0), sampled)) {
			newcomers.push_back(still);
			continue;
		}
		Walker &walker = sampled.back();
		const uint64_t key = StillPlaceKey(walker.x, walker.y);
		const auto found = std::ranges::lower_bound(by_point, std::pair{key, uint32_t{0}});
		const bool offered = found != by_point.end() && found->first == key;
		if (!walker.standing || walker.walk.stop != stop || walker.walk.to != at || !offered || claimed.contains(key)) {
			/* Its point is gone with the ground or the eatery, or it stood elsewhere, so it takes a place again as a newcomer. */
			MarkWalkerDirty(walker);
			sampled.pop_back();
			newcomers.push_back(still);
			continue;
		}
		walker.crowd_slot = found->second;
		claimed.insert(key);
		if (!places[found->second].kerbs.Any(still.kerbs)) across.emplace_back(sampled.size() - 1, still.kerbs);
	}
	/* A peep with a window stands in its picture even where the crowd outgrows the places. */
	std::ranges::stable_partition(newcomers, IsPinned, &StillPeep::peep);
	/* Where the search for a free place goes on, for each set of kerbs. */
	std::array<uint32_t, 1 << to_underlying(DiagDirection::End)> slots{};
	const auto take_place = [&](DiagDirections kerbs) -> std::optional<uint32_t> {
		uint32_t &slot = slots[kerbs.base()];
		while (slot < places.size() && (!places[slot].kerbs.Any(kerbs) || claimed.contains(StillPlaceKey(places[slot].x, places[slot].y)))) slot++;
		if (slot == places.size()) return std::nullopt;
		claimed.insert(StillPlaceKey(places[slot].x, places[slot].y));
		return slot;
	};
	const auto stand = [&](uint32_t peep, uint32_t slot) {
		Walker walker;
		walker.walk = {0, std::numeric_limits<ScaledTickCounter>::max(), peep, at, at, stop, 0, false};
		walker.traced = true;
		walker.standing = true;
		walker.crowd_slot = slot;
		return walker;
	};
	/* Those on the wrong side cross over as their own side gets room. */
	for (const auto &[index, kerbs] : across) {
		const std::optional<uint32_t> slot = take_place(kerbs);
		if (!slot.has_value()) continue;
		Walker &walker = sampled[index];
		MarkWalkerDirty(walker);
		claimed.erase(StillPlaceKey(walker.x, walker.y));
		walker = stand(walker.walk.peep, *slot);
	}
	for (const StillPeep &still : newcomers) {
		if (sampled.size() >= room) break;
		std::optional<uint32_t> slot = take_place(still.kerbs);
		if (!slot.has_value()) slot = take_place(ALL_KERBS);
		if (!slot.has_value()) break;
		sampled.push_back(stand(still.peep, *slot));
	}
	return first;
}

/** Whether one of @p st's bus stops lies in @p views, since a big station's sign can sit off screen while its stops show. */
static bool BusStopInView(const Station *st, std::span<const Rect> views)
{
	for (const RoadStop *stop = st->bus_stops; stop != nullptr; stop = stop->next) {
		if (InAnyBox(views, TilePoint(stop->xy))) return true;
	}
	return false;
}

/**
 * Adds a standing figure to @p sampled for each peep waiting at the bus stops of the stations in @p views, clustered on the kerb by the stop, then
 * on the open ground beside it, and only then along the road, all on the side of the road their bus stops on. Each spot holds a square of places
 * two units by two, one left out. A few figures on a kerb look up the road, so the crowd stands loose. Points in @p claimed are held already.
 */
static void SampleCrowds(std::span<const Rect> views, std::unordered_set<uint64_t> &claimed, std::vector<Walker> &kept, std::vector<Walker> &sampled, size_t room)
{
	std::vector<PeepWaiting> waiting;
	std::vector<StillPeep> peeps;
	std::vector<CrowdSpot> spots;
	std::vector<StillPlace> places;
	for (const Station *st : Station::Iterate()) {
		if (sampled.size() >= room) return;
		if (st->bus_stops == nullptr || !BusStopInView(st, views)) continue;
		PeepsWaitingAt(st, waiting);
		if (waiting.empty()) continue;
		CrowdSpots(st, spots);
		if (spots.empty()) continue;
		places.clear();
		for (const CrowdSpot &spot : spots) {
			for (uint32_t place = 0; place < CROWD_PLACES_PER_SPOT; place++) {
				const auto [x, y] = CrowdPlacePoint(spot, place);
				places.push_back({x, y, spot.kerbs});
			}
		}
		peeps.clear();
		for (const auto &[peep, next] : waiting) peeps.push_back({peep, KerbsToward(st, next)});
		const size_t first = TakeStillPlaces(peeps, places, st->index, st->xy, claimed, kept, sampled, room);
		for (size_t i = first; i < sampled.size(); i++) {
			Walker &walker = sampled[i];
			const CrowdSpot &spot = spots[walker.crowd_slot / CROWD_PLACES_PER_SPOT];
			const uint32_t place = walker.crowd_slot % CROWD_PLACES_PER_SPOT;
			walker.x = places[walker.crowd_slot].x;
			walker.y = places[walker.crowd_slot].y;
			walker.z = GetSlopePixelZ(walker.x, walker.y, true);
			walker.seated = false;
			const uint32_t look = SpotLook(spot, place);
			walker.dir = spot.kerb && look % CROWD_LOOKOUT_EVERY == 0 ? AlongKerbFacing(spot, look) : spot.facing;
		}
	}
}

/** A seat at a terrace table in a store tile's art: the chair from the tile's north corner in world units, and the way it faces its table. */
struct TerraceSeat {
	int8_t x;
	int8_t y;
	Direction facing;
};

/** The house set's store tiles whose art draws terrace tables, by tile ID in houseset/src/stores.pnml, seats in fill order: one at each table first. */
struct TerraceArt {
	uint16_t local_id;
	std::span<const TerraceSeat> seats;
};

static const GrfID HOUSESET_GRFID{"OAI\x02"};
/** restaurant_1, the deck with three parasol tables. Seats that a table's own parasol hides, or that stand behind a nearer table's, are left out. */
static constexpr std::array RESTAURANT_TERRACE_SEATS = {
	TerraceSeat{10, 9, Direction::N}, TerraceSeat{6, 11, Direction::N}, TerraceSeat{6, 8, Direction::N},
	TerraceSeat{10, 6, Direction::E}, TerraceSeat{3, 11, Direction::W}, TerraceSeat{7, 10, Direction::W},
};
/** village_shop_0, one parasol table by the west wall. */
static constexpr std::array VILLAGE_TERRACE_SEATS = {
	TerraceSeat{15, 7, Direction::N}, TerraceSeat{15, 4, Direction::E}, TerraceSeat{13, 8, Direction::W},
};
/** cafe_0, three parasol tables in a row before the front. Guests fill each table's front seat first, then the left seats and the last table's right seat. Seats behind a table or under a neighbour's parasol are left out. */
static constexpr std::array CAFE_TERRACE_SEATS = {
	TerraceSeat{13, 6, Direction::N}, TerraceSeat{13, 10, Direction::N}, TerraceSeat{13, 15, Direction::N},
	TerraceSeat{14, 4, Direction::E}, TerraceSeat{10, 15, Direction::W}, TerraceSeat{14, 13, Direction::E},
	TerraceSeat{13, 8, Direction::E},
};
static constexpr std::array TERRACES = {
	TerraceArt{10, RESTAURANT_TERRACE_SEATS},
	TerraceArt{4, VILLAGE_TERRACE_SEATS},
	TerraceArt{1, CAFE_TERRACE_SEATS},
};

/** A place where a guest of an eatery is drawn: a terrace seat, or a standing place by the entrance. */
struct EateryPlace {
	int32_t x;
	int32_t y;
	Direction facing;
	bool seated;
};

/**
 * Add the standing places by the entrance of @p ind, whose guests visit @p place: on the pavement of the first road beside one of its tiles, @p place
 * first and the sides facing the viewer first, up to #EATERY_STANDING_MAX of them nearest that kerb's middle. Most face the eatery, the rest along the kerb.
 */
static void AddEntrancePlaces(const Industry *ind, TileIndex place, std::vector<EateryPlace> &places)
{
	static std::vector<CrowdSpot> spots;
	static std::vector<TileIndex> tiles;
	tiles.assign({place});
	for (const TileIndex tile : ind->location) {
		if (tile != place && IsTileType(tile, TileType::Industry) && GetIndustryIndex(tile) == ind->index) tiles.push_back(tile);
	}
	for (const TileIndex tile : tiles) {
		for (const DiagDirection side : {DiagDirection::SW, DiagDirection::SE, DiagDirection::NE, DiagDirection::NW}) {
			const TileIndex road = TileAddByDiagDir(tile, side);
			if (!IsValidTile(road) || !IsNormalRoadTile(road)) continue;
			spots.clear();
			const Axis along = OtherAxis(DiagDirToAxis(side));
			AddKerbTileSpots(spots, road, along, side == DiagDirection::NE || side == DiagDirection::NW, 0);
			if (spots.empty()) continue;
			std::ranges::stable_sort(spots, {}, &CrowdSpot::order);
			const size_t count = std::min(EATERY_STANDING_MAX, spots.size() * CROWD_PLACES_PER_SPOT);
			for (size_t n = 0; n < count; n++) {
				const CrowdSpot &spot = spots[n / CROWD_PLACES_PER_SPOT];
				const uint32_t index = n % CROWD_PLACES_PER_SPOT;
				const auto [x, y] = CrowdPlacePoint(spot, index);
				const uint32_t look = SpotLook(spot, index);
				places.push_back({x, y, look % 3 == 0 ? AlongKerbFacing(spot, look) : ReverseDir(spot.facing), false});
			}
			return;
		}
	}
}

/** The places of the guests of the eatery at @p place, its terrace seats first, then standing by its entrance. None once the eatery is gone. */
static void EateryPlaces(TileIndex place, std::vector<EateryPlace> &places)
{
	places.clear();
	if (!IsTileType(place, TileType::Industry)) return;
	const Industry *ind = Industry::GetByTile(place);
	for (const TileIndex tile : ind->location) {
		if (!IsTileType(tile, TileType::Industry) || GetIndustryIndex(tile) != ind->index || !IsIndustryCompleted(tile)) continue;
		const IndustryTileSpec *spec = GetIndustryTileSpec(GetIndustryGfx(tile));
		if (spec->grf_prop.grfid != HOUSESET_GRFID) continue;
		const auto art = std::ranges::find(TERRACES, spec->grf_prop.local_id, &TerraceArt::local_id);
		if (art == TERRACES.end()) continue;
		for (const TerraceSeat &seat : art->seats) {
			places.push_back({static_cast<int32_t>(TileX(tile) * TILE_SIZE) + seat.x, static_cast<int32_t>(TileY(tile) * TILE_SIZE) + seat.y, seat.facing, true});
		}
	}
	AddEntrancePlaces(ind, place, places);
}

/** Road tiles out from a town centre, counted along the roads' grid, whose kerbs a festival crowd stands on. */
static constexpr int FESTIVAL_KERB_REACH = 4;

/**
 * The places of a festival crowd round town centre @p centre, nearest first: the kerbs of the roads within #FESTIVAL_KERB_REACH tiles, both sides,
 * mixed with the open ground round the centre. Figures on a kerb face the road, one in 3 looking along it, and figures on the ground face the centre.
 */
static void FestivalPlaces(TileIndex centre, std::vector<EateryPlace> &places)
{
	static std::vector<CrowdSpot> spots;
	spots.clear();
	for (int dy = -FESTIVAL_KERB_REACH; dy <= FESTIVAL_KERB_REACH; dy++) {
		for (int dx = -FESTIVAL_KERB_REACH; dx <= FESTIVAL_KERB_REACH; dx++) {
			const int distance = std::abs(dx) + std::abs(dy);
			if (distance > FESTIVAL_KERB_REACH) continue;
			const TileIndex tile = TileAddWrap(centre, dx, dy);
			if (tile == INVALID_TILE) continue;
			if (IsRoadHalfPieceTile(tile)) AddPieceKerbSpots(spots, tile, distance);
			for (const Axis along : {Axis::X, Axis::Y}) {
				if (!IsNormalRoadTile(tile) || !IsCrowdKerbTile(tile, along)) continue;
				for (const bool high_side : {false, true}) AddKerbTileSpots(spots, tile, along, high_side, distance);
			}
		}
	}
	const size_t ground = spots.size();
	AddGroundSpots(spots, centre, std::nullopt);
	for (size_t i = ground; i < spots.size(); i++) spots[i].order -= CROWD_PHASE_ORDER;
	MergeSpots(spots);
	for (const CrowdSpot &spot : spots) {
		for (uint32_t index = 0; index < CROWD_PLACES_PER_SPOT; index++) {
			const auto [x, y] = CrowdPlacePoint(spot, index);
			const uint32_t look = SpotLook(spot, index);
			places.push_back({x, y, spot.kerb && look % 3 == 0 ? AlongKerbFacing(spot, look) : spot.facing, false});
		}
	}
}

/**
 * Adds a figure to @p sampled for each peep eating out at an eatery in @p views: seated at its terrace tables, and the rest standing by its entrance.
 * Also one for each peep at a festival in a town centre in view, standing round it. All keep off the points in @p claimed.
 */
static void SampleSits(std::span<const Rect> views, std::unordered_set<uint64_t> &claimed, std::vector<Walker> &kept, std::vector<Walker> &sampled, size_t room)
{
	const ScaledTickCounter now = _scaled_tick_counter;
	std::erase_if(_sits, [&](const LiveSit &sit) { return !IsSitLive(sit, now); });
	_sits_prune_at = std::max<size_t>(64, _sits.size() * 2);
	std::vector<std::pair<TileIndex, uint32_t>> in_view;
	for (const LiveSit &sit : _sits) {
		if (InAnyBox(views, TilePoint(sit.place))) in_view.emplace_back(sit.place, sit.peep);
	}
	/* A sit noted twice is one sit. */
	std::ranges::sort(in_view);
	const auto repeats = std::ranges::unique(in_view);
	in_view.erase(repeats.begin(), repeats.end());
	std::vector<StillPeep> guests;
	std::vector<EateryPlace> places;
	std::vector<StillPlace> points;
	for (auto group = in_view.begin(); group != in_view.end();) {
		if (sampled.size() >= room) return;
		const TileIndex place = group->first;
		guests.clear();
		for (; group != in_view.end() && group->first == place; ++group) guests.push_back({group->second});
		EateryPlaces(place, places);
		if (IsFestivalCrowdPlace(place)) FestivalPlaces(place, places);
		if (places.empty()) continue;
		points.clear();
		for (const EateryPlace &at : places) points.push_back({at.x, at.y});
		const size_t first = TakeStillPlaces(guests, points, StationID::Invalid(), place, claimed, kept, sampled, room);
		for (size_t i = first; i < sampled.size(); i++) {
			Walker &walker = sampled[i];
			const EateryPlace &at = places[walker.crowd_slot];
			walker.x = at.x;
			walker.y = at.y;
			walker.z = GetSlopePixelZ(at.x, at.y, true);
			walker.dir = at.facing;
			walker.seated = at.seated;
		}
	}
}

/* Drivers at van stops (DESIGN.md Drivers and company vans): a step between a van and a door or kerb, the walk from a van, the wait at the kerb. */

static WalkerPoint WayPoint(const WalkWayQuarter &quarter, uint8_t halves);

/** Units from a van's middle to the side a driver gets in at, across the way it faces. */
static constexpr int32_t VAN_DOOR_UNITS = 3;

/** Units along a van the side points of riders getting in or out at once move, in turn, so two never stand on one spot. */
static constexpr std::array<int8_t, 5> VAN_SIDE_SHIFTS = {0, 2, -2, 4, -4};

/** A shown point on the ground at @p x, @p y, @p halves along its way. */
static WalkerPoint GroundPoint(int32_t x, int32_t y, uint8_t halves)
{
	return {x, y, static_cast<int16_t>(GetSlopePixelZ(x, y, true)), halves, true, false};
}

/** The pavement corner of the road @p stop nearest the middle of @p toward. */
static WalkerPoint KerbPointNear(TileIndex stop, TileIndex toward)
{
	const TileIndex aim = toward == INVALID_TILE ? stop : toward;
	const int32_t aim_x = TileX(aim) * TILE_SIZE + TILE_SIZE / 2;
	const int32_t aim_y = TileY(aim) * TILE_SIZE + TILE_SIZE / 2;
	WalkerPoint best{};
	int32_t best_distance = std::numeric_limits<int32_t>::max();
	for (uint8_t corner = 0; corner < 4; corner++) {
		const WalkerPoint point = WayPoint({stop, corner, 0}, 0);
		const int32_t distance = (point.x - aim_x) * (point.x - aim_x) + (point.y - aim_y) * (point.y - aim_y);
		if (distance >= best_distance) continue;
		best = point;
		best_distance = distance;
	}
	return best;
}

/** Where @p peep waits at the van stop @p stop: the point kept for it, else where its walk from home ends there, else the kerb nearest home. */
static WalkerPoint VanWaitPoint(uint32_t peep, TileIndex stop)
{
	static std::vector<WalkWayQuarter> quarters;
	const auto kept = _van_spots.find(peep);
	if (kept != _van_spots.end() && kept->second.stop == stop) return GroundPoint(kept->second.x, kept->second.y, 0);
	const TileIndex home = _peep_world.peeps[peep].home;
	WalkerPoint point = KerbPointNear(stop, home);
	if (home != INVALID_TILE && TracePlaceWalkWay(home, stop, SHOP_WALK_TILES, quarters).has_value() && quarters.size() >= 2) {
		const WalkerPoint end = WayPoint(quarters.back(), 0);
		if (end.shown) point = end;
	}
	_van_spots[peep] = {stop, point.x, point.y};
	return point;
}

/** Where a driver gets into or out of @p van on the side toward @p kerb, @p halves along its way. */
static WalkerPoint VanDoorPoint(const VanSide &van, const WalkerPoint &kerb, uint8_t halves)
{
	static constexpr std::array<std::pair<int32_t, int32_t>, 8> AHEAD = {{{-1, -1}, {-1, 0}, {-1, 1}, {0, 1}, {1, 1}, {1, 0}, {1, -1}, {0, -1}}};
	const auto [ahead_x, ahead_y] = AHEAD[to_underlying(van.facing)];
	const int32_t across_x = -ahead_y;
	const int32_t across_y = ahead_x;
	const int32_t toward = (kerb.x - van.x) * across_x + (kerb.y - van.y) * across_y;
	const int32_t side = toward < 0 ? -1 : 1;
	/* Across a van on a diagonal piece both axes move, so each moves less. */
	const int32_t units = IsDiagonalDirection(van.facing) ? VAN_DOOR_UNITS : VAN_DOOR_UNITS - 1;
	return GroundPoint(van.x + across_x * side * units + ahead_x * van.shift, van.y + across_y * side * units + ahead_y * van.shift, halves);
}

/**
 * Where a driver comes out of its home @p door beside the van stop @p stop, or goes in: on the stop's edge toward the home, straight across
 * from @p van's side when the home lies across the van, else the middle of the edge ahead or behind it.
 */
static WalkerPoint HouseDoorPoint(const VanSide &van, TileIndex stop, TileIndex door)
{
	const WalkerPoint kerb = KerbPointNear(stop, door);
	/* A van on a diagonal piece has no edge straight across from it. */
	if (!IsDiagonalDirection(van.facing)) return kerb;
	constexpr int32_t size = TILE_SIZE;
	const int32_t left = TileX(stop) * size;
	const int32_t top = TileY(stop) * size;
	const int32_t toward_x = static_cast<int32_t>(TileX(door)) - static_cast<int32_t>(TileX(stop));
	const int32_t toward_y = static_cast<int32_t>(TileY(door)) - static_cast<int32_t>(TileY(stop));
	const auto edge = [](int32_t low, int32_t toward) { return toward < 0 ? low : low + size - 1; };
	const WalkerPoint side = VanDoorPoint(van, kerb, 0);
	if (DiagDirToAxis(DirToDiagDir(van.facing)) == Axis::X) {
		if (toward_y == 0) return GroundPoint(edge(left, toward_x), top + size / 2, 0);
		return GroundPoint(std::clamp(side.x, left, left + size - 1), edge(top, toward_y), 0);
	}
	if (toward_x == 0) return GroundPoint(left + size / 2, edge(top, toward_y), 0);
	return GroundPoint(edge(left, toward_x), std::clamp(side.y, top, top + size - 1), 0);
}

/** Ends @p walker's way at its van's side, or starts it there, half a tile from the kerb point it leaves or reaches. */
static void AddVanSide(Walker &walker)
{
	const LiveWalk &walk = walker.walk;
	const VanSide &van = *walk.van;
	std::vector<WalkerPoint> &way = walker.way;
	if (way.empty()) {
		if (!van.step) return;
		const TileIndex stop = van.out ? walk.from : walk.to;
		const TileIndex door = van.out ? walk.to : walk.from;
		way.push_back(door == stop ? VanWaitPoint(walk.peep, stop) : HouseDoorPoint(van, stop, door));
	}
	if (van.out) {
		for (WalkerPoint &point : way) point.halves++;
		way.insert(way.begin(), VanDoorPoint(van, way.front(), 0));
		return;
	}
	way.push_back(VanDoorPoint(van, way.back(), way.back().halves + 1));
}

/**
 * The van @p id as it stands now, for a walk into it when @p out is false, else out of it, at @p near. None when the van stands where the
 * walk cannot meet it: in a depot, which the rider walks out of instead, on a bridge, in a tunnel, or more than a tile from @p near.
 */
static std::optional<VanSide> VanSideOf(VehicleID id, bool out, bool step, TileIndex near)
{
	const RoadVehicle *v = RoadVehicle::GetIfValid(id);
	if (v == nullptr || v->IsInDepot() || v->state == RVSB_WORMHOLE || DistanceManhattan(v->tile, near) > 1) return std::nullopt;
	if (_van_sides_tick != _scaled_tick_counter) {
		_van_sides_now.clear();
		_van_sides_tick = _scaled_tick_counter;
	}
	const size_t before = std::ranges::count(_van_sides_now, id);
	_van_sides_now.push_back(id);
	return VanSide{v->x_pos, v->y_pos, v->direction, out, step, VAN_SIDE_SHIFTS[std::min(before, VAN_SIDE_SHIFTS.size() - 1)]};
}

/** Samples again soon when @p tile lies in the last sample's view, so a figure there changes at once rather than within a second. */
static void ResampleAt(TileIndex tile)
{
	if (InAnyBox(_sample_boxes, TilePoint(tile))) _resample_due = true;
}

/** Keeps where the figure of @p peep's walk to the van stop @p stop ended, when one was drawn, so it waits and steps in from there. */
static void RememberWalkEnd(uint32_t peep, TileIndex stop)
{
	for (const Walker &walker : _walkers) {
		if (walker.walk.peep != peep || walker.standing || walker.walk.to != stop || walker.walk.van.has_value() || !walker.traced || walker.failed) continue;
		const WalkerPoint &end = walker.way.back();
		if (end.shown) _van_spots[peep] = {stop, end.x, end.y};
		return;
	}
}

void NoteWalkerVanStep(uint32_t peep, VehicleID van, TileIndex stop, TileIndex door, bool into)
{
	if (!_walkers_on) return;
	if (door == stop) RememberWalkEnd(peep, stop);
	/* The step fills the van's halt, so the figure reaches the van, or the door, as it pulls away. */
	const auto found = _peep_world.vans.find(van);
	if (found == _peep_world.vans.end() || found->second.halt == 0) return;
	const ScaledTickCounter end = _scaled_tick_counter + found->second.halt;
	const std::optional<VanSide> side = VanSideOf(van, !into, true, stop);
	if (!side.has_value()) return;
	LiveWalk walk{_scaled_tick_counter, end, peep, into ? door : stop, into ? stop : door, StationID::Invalid(), 0, false};
	walk.van = side;
	ListWalk(WalkTown(stop), walk);
	/* A walk from the van listed later this tick is not this step. */
	_last_listed = {};
	ResampleAt(stop);
}

void NoteWalkerFromVan(uint32_t peep, VehicleID van)
{
	if (!_walkers_on || _last_listed.peep != peep || _last_listed.tick != _scaled_tick_counter) return;
	std::vector<LiveWalk> &walks = _town_walks[_last_listed.town.base()].walks;
	if (_last_listed.at >= walks.size()) return;
	LiveWalk &walk = walks[_last_listed.at];
	_last_listed = {};
	if (walk.peep != peep || walk.stop != StationID::Invalid()) return;
	walk.van = VanSideOf(van, true, false, walk.from);
	ResampleAt(walk.from);
}

void NoteWalkerVanWait(uint32_t peep, TileIndex stop)
{
	if (!_walkers_on) return;
	RememberWalkEnd(peep, stop);
	ResampleAt(stop);
}

/**
 * Adds a standing figure to @p sampled for each driver in @p views waiting at a van stop for its van, where its walk there ended, facing the
 * road. A driver on a point already held stands a step along the kerb. Points in @p claimed are held already.
 */
static void SampleVanWaits(std::span<const Rect> views, std::unordered_set<uint64_t> &claimed, std::vector<Walker> &kept, std::vector<Walker> &sampled, size_t room)
{
	std::vector<std::pair<TileIndex, uint32_t>> waiting;
	const auto add = [&](const PeepVanStop &stop) {
		if (stop.kind != PeepVanStopKind::PickUp || !InAnyBox(views, TilePoint(stop.tile))) return;
		for (const uint32_t index : stop.peeps) {
			const Peep &peep = _peep_world.peeps[index];
			if (peep.state == PeepState::AtWork && peep.purpose == PeepPurpose::Van && peep.place == stop.tile) waiting.emplace_back(stop.tile, index);
		}
	};
	for (const auto &[id, van] : _peep_world.vans) {
		for (size_t i = van.current; i < van.stops.size(); i++) add(van.stops[i]);
	}
	for (const PeepVanRound &round : _peep_world.van_rounds) {
		for (const PeepVanStop &stop : round.stops) add(stop);
	}
	std::erase_if(_van_spots, [](const auto &entry) {
		if (entry.first >= _peep_world.peeps.size()) return true;
		const Peep &peep = _peep_world.peeps[entry.first];
		/* One in the van keeps its spot, since the figure of its step in may not be traced yet. */
		return peep.purpose != PeepPurpose::Van || (peep.state != PeepState::InVan && peep.place != entry.second.stop && peep.target != entry.second.stop);
	});
	std::ranges::sort(waiting);
	const auto repeats = std::ranges::unique(waiting);
	waiting.erase(repeats.begin(), repeats.end());
	for (const auto &[stop, index] : waiting) {
		if (sampled.size() >= room) return;
		WalkerPoint point = VanWaitPoint(index, stop);
		const auto [kerb_x, kerb_y] = KerbAxes(stop);
		const int32_t mid_x = TileX(stop) * TILE_SIZE + TILE_SIZE / 2;
		const int32_t mid_y = TileY(stop) * TILE_SIZE + TILE_SIZE / 2;
		/* Along the kerb it stands at, toward the tile's middle so it stays on the stop. */
		const bool along_x = kerb_y || !kerb_x;
		for (int tries = 0; tries < CROWD_ROWS * 2 && claimed.contains(StillPlaceKey(point.x, point.y)); tries++) {
			if (along_x) {
				point.x += point.x < mid_x ? CROWD_SPACING : -CROWD_SPACING;
			} else {
				point.y += point.y < mid_y ? CROWD_SPACING : -CROWD_SPACING;
			}
		}
		const uint64_t key = StillPlaceKey(point.x, point.y);
		if (claimed.contains(key)) continue;
		claimed.insert(key);
		_van_spots[index] = {stop, point.x, point.y};
		if (!TakeKept(kept, WalkerIdentity(index, 0), sampled)) sampled.emplace_back();
		Walker &walker = sampled.back();
		walker.walk = {0, std::numeric_limits<ScaledTickCounter>::max(), index, stop, stop, StationID::Invalid(), 0, false};
		walker.traced = true;
		walker.standing = true;
		walker.seated = false;
		walker.x = point.x;
		walker.y = point.y;
		walker.z = GetSlopePixelZ(point.x, point.y, true);
		const int32_t face_x = kerb_x || !kerb_y ? mid_x - point.x : 0;
		const int32_t face_y = kerb_y || !kerb_x ? mid_y - point.y : 0;
		walker.dir = FacingOf(static_cast<float>(face_x), static_cast<float>(face_y)).value_or(Direction::S);
	}
}

/**
 * Takes the walks @p windows show into #_walkers: every walk in view, every peep waiting at a bus stop in view and every peep eating out in view, within the setting's cap,
 * which spreads over the towns by their walks in view and keeps the walks nearest each town's centre. Walkers already drawn keep their place, so
 * figures stay until their walk ends. A pinned peep's walk is taken wherever it is, so its route and the main view can follow it zoomed out.
 */
static void SampleWalkers(std::span<const SampledView> windows)
{
	const auto began = std::chrono::steady_clock::now();
	const ScaledTickCounter now = _scaled_tick_counter;
	for (size_t i = 0; i < _town_walks.size(); i++) {
		if (!Town::IsValidID(i)) _town_walks[i].walks.clear();
	}

	std::vector<uint64_t> drawn;
	std::vector<uint64_t> failed;
	drawn.reserve(_walkers.size());
	for (const Walker &walker : _walkers) (walker.failed ? failed : drawn).push_back(IdentityOf(walker));
	std::ranges::sort(drawn);
	std::ranges::sort(failed);

	_sample_boxes.clear();
	for (const SampledView &view : windows) _sample_boxes.push_back(ViewBox(*view.window->viewport, WALKER_VIEW_MARGIN_TILES * SAMPLE_TILE_X, WALKER_VIEW_MARGIN_TILES * SAMPLE_TILE_Y));

	/* Walkers already drawn sort first, so they stay, and the centre weighting orders the rest. */
	struct Candidate {
		const LiveWalk *walk;
		uint64_t identity;
		bool fresh;
		float key;
		auto Order() const { return std::pair{this->fresh, this->key}; }
	};
	std::vector<std::vector<Candidate>> towns;
	size_t total = 0;
	for (const Town *town : Town::Iterate()) {
		if (town->index.base() >= _town_walks.size()) continue;
		TownWalks &list = _town_walks[town->index.base()];
		if (list.walks.empty()) continue;
		const uint32_t edge_sq = std::max<uint32_t>(town->cache.squared_town_zone_radius[to_underlying(HouseZone::TownEdge)], 16);
		const int reach = static_cast<int>(std::sqrt(static_cast<float>(edge_sq))) + WALKER_TOWN_REACH_TILES;
		const bool in_reach = std::ranges::any_of(windows, [&](const SampledView &view) {
			const Rect town_view = ViewBox(*view.window->viewport, reach * SAMPLE_TILE_X, reach * SAMPLE_TILE_Y + MAX_TILE_HEIGHT * TILE_HEIGHT * ZOOM_BASE);
			return InBox(town_view, TilePoint(town->xy));
		});
		if (!in_reach) continue;

		std::erase_if(list.walks, [&](const LiveWalk &w) { return !IsWalkLive(w, now); });
		list.prune_at = std::max<size_t>(64, list.walks.size() * 2);

		std::vector<Candidate> candidates;
		const float centre_sq = edge_sq / 4.0f;
		for (const LiveWalk &walk : list.walks) {
			if (IsPinned(walk.peep)) continue;
			const TileIndex middle = TileXY((TileX(walk.from) + TileX(walk.to)) / 2, (TileY(walk.from) + TileY(walk.to)) / 2);
			if (!InAnyBox(_sample_boxes, TilePoint(middle))) continue;
			const uint64_t identity = WalkerIdentity(walk.peep, walk.start);
			const float weight = 1.0f / (1.0f + DistanceSquare(walk.from, town->xy) / centre_sq);
			const float draw = (WalkerHash(identity) + 1.0f) / 4294967297.0f;
			const bool kept = std::ranges::binary_search(drawn, identity);
			/* A step at a van is short and is what the eye follows there, so it goes before the town's other new walks. */
			float key = walk.van.has_value() ? 0.0f : -std::log(draw) / weight;
			if (std::ranges::binary_search(failed, identity)) key = std::numeric_limits<float>::infinity();
			candidates.push_back({&walk, identity, !kept, key});
		}
		/* A walk noted twice in one tick is one walk. */
		std::ranges::sort(candidates, {}, &Candidate::identity);
		const auto repeats = std::ranges::unique(candidates, {}, &Candidate::identity);
		candidates.erase(repeats.begin(), repeats.end());
		if (candidates.empty()) continue;
		total += candidates.size();
		towns.push_back(std::move(candidates));
	}

	const size_t cap = _settings_client.gui.max_walkers;
	const float scale = total > cap ? static_cast<float>(cap) / total : 1.0f;
	std::vector<Walker> sampled;
	std::vector<Walker> kept = std::move(_walkers);
	std::ranges::sort(kept, {}, IdentityOf);
	const auto take = [&](const LiveWalk &walk) {
		if (TakeKept(kept, WalkerIdentity(walk.peep, walk.start), sampled)) return;
		Walker walker;
		walker.walk = walk;
		sampled.push_back(std::move(walker));
	};
	for (const uint32_t peep : _pinned_peeps) {
		if (const LiveWalk *walk = FindLiveWalk(peep, now); walk != nullptr) take(*walk);
	}
	for (std::vector<Candidate> &candidates : towns) {
		const size_t quota = static_cast<size_t>(candidates.size() * scale);
		if (quota < candidates.size()) {
			std::ranges::nth_element(candidates, candidates.begin() + quota, {}, &Candidate::Order);
			candidates.resize(quota);
		}
		for (const Candidate &candidate : candidates) take(*candidate.walk);
	}
	if (!windows.empty()) {
		/* Crowds before guests, so a kerb that a stop and an eatery share keeps the crowd's figures. */
		std::unordered_set<uint64_t> claimed;
		SampleCrowds(_sample_boxes, claimed, kept, sampled, cap);
		SampleSits(_sample_boxes, claimed, kept, sampled, cap);
		SampleVanWaits(_sample_boxes, claimed, kept, sampled, cap);
	}
	for (const Walker &walker : kept) {
		if (walker.walk.end != 0) MarkWalkerDirty(walker);
	}
	_walkers = std::move(sampled);
	_walker_rows_stale = true;
	/* Standing figures can move and new ones wait unposed, so the next frame poses even while paused. */
	_posed_tick = std::numeric_limits<ScaledTickCounter>::max();
	_walker_stats.sample.Add(std::chrono::steady_clock::now() - began);
}

/** The point of @p quarter for a figure. On a road it is its corner of the pavement, so walks keep to the kerb, elsewhere the quarter's middle, and in a building the building's middle. */
static WalkerPoint WayPoint(const WalkWayQuarter &quarter, uint8_t halves)
{
	const int32_t tx = TileX(quarter.tile) * TILE_SIZE;
	const int32_t ty = TileY(quarter.tile) * TILE_SIZE;
	WalkerPoint point;
	if (quarter.corner == WALK_WAY_BUILDING) {
		point.x = tx + TILE_SIZE / 2;
		point.y = ty + TILE_SIZE / 2;
	} else {
		const auto [kerb_x, kerb_y] = KerbAxes(quarter.tile);
		const bool high_x = (quarter.corner & 1) != 0;
		const bool high_y = (quarter.corner & 2) != 0;
		const int32_t edge_x = high_x ? TILE_SIZE - WALKER_KERB : WALKER_KERB;
		const int32_t edge_y = high_y ? TILE_SIZE - WALKER_KERB : WALKER_KERB;
		int32_t x = kerb_x ? edge_x : (high_x ? TILE_SIZE * 3 / 4 : TILE_SIZE / 4);
		int32_t y = kerb_y ? edge_y : (high_y ? TILE_SIZE * 3 / 4 : TILE_SIZE / 4);
		if (IsRoadHalfPieceTile(quarter.tile)) KeepToPieceKerb(quarter.tile, quarter.corner, x, y);
		point.x = tx + x;
		point.y = ty + y;
	}
	point.z = static_cast<int16_t>(GetSlopePixelZ(point.x, point.y, true));
	point.halves = halves;
	point.shown = quarter.corner != WALK_WAY_BUILDING && !IsWalkWayBuilding(quarter.tile);
	point.bridge_to_next = false;
	return point;
}

/**
 * Moves @p point on @p tile onto the diagonal through @p before and @p after when they share one, so a figure between two kerb points walks
 * straight along the kerb. Only onto the tile's corner, never toward a road's asphalt or into the next tile.
 */
static void KeepToKerbLine(const WalkerPoint &before, const WalkerPoint &after, TileIndex tile, WalkerPoint &point)
{
	int32_t shift_x;
	int32_t shift_y;
	/* An odd difference puts its last unit on y, so the point lands on the line itself. */
	if (before.x + before.y == after.x + after.y) {
		const int32_t difference = before.x + before.y - point.x - point.y;
		shift_x = difference / 2;
		shift_y = difference - shift_x;
	} else if (before.x - before.y == after.x - after.y) {
		const int32_t difference = before.x - before.y - point.x + point.y;
		shift_x = difference / 2;
		shift_y = shift_x - difference;
	} else {
		return;
	}
	/* The kerb line meets the tile only at a corner, at most 4 units per axis off a quarter's point. Farther, the line is a coincidence. */
	if ((shift_x == 0 && shift_y == 0) || std::abs(shift_x) + std::abs(shift_y) > static_cast<int32_t>(TILE_SIZE / 2)) return;
	const auto on_corner = [](int32_t local) {
		return (local >= 0 && local <= WALKER_KERB) || (local >= static_cast<int32_t>(TILE_SIZE) - WALKER_KERB && local <= static_cast<int32_t>(TILE_SIZE));
	};
	const int32_t local_x = point.x + shift_x - static_cast<int32_t>(TileX(tile) * TILE_SIZE);
	const int32_t local_y = point.y + shift_y - static_cast<int32_t>(TileY(tile) * TILE_SIZE);
	if (!on_corner(local_x) || !on_corner(local_y)) return;
	point.x += shift_x;
	point.y += shift_y;
	point.z = static_cast<int16_t>(GetSlopePixelZ(point.x, point.y, true));
}

/** Fills @p walker's way with the points of @p quarters, backwards when @p reverse. */
static void WalkQuarters(Walker &walker, const std::vector<WalkWayQuarter> &quarters, bool reverse)
{
	const uint8_t total = quarters.back().halves;
	walker.way.reserve(quarters.size());
	for (size_t i = 0; i < quarters.size(); i++) {
		const WalkWayQuarter &quarter = reverse ? quarters[quarters.size() - 1 - i] : quarters[i];
		walker.way.push_back(WayPoint(quarter, reverse ? total - quarter.halves : quarter.halves));
	}
	const auto tile_at = [&](size_t i) { return reverse ? quarters[quarters.size() - 1 - i].tile : quarters[i].tile; };
	for (size_t i = 1; i + 1 < walker.way.size(); i++) {
		/* A step off a piece's pavement and back ties with the step round its corner, so it keeps to the kerb line too. */
		const TileIndex tile = tile_at(i);
		if (!walker.way[i].shown || IsRoadHalfPieceTile(tile) || !IsRoadHalfPieceTile(tile_at(i - 1)) || !IsRoadHalfPieceTile(tile_at(i + 1))) continue;
		KeepToKerbLine(walker.way[i - 1], walker.way[i + 1], tile, walker.way[i]);
	}
	for (size_t i = 0; i + 1 < walker.way.size(); i++) {
		const TileIndex here = tile_at(i);
		const TileIndex next = reverse ? quarters[quarters.size() - 2 - i].tile : quarters[i + 1].tile;
		if (DistanceManhattan(here, next) <= 1 || !IsBridgeTile(here)) continue;
		walker.way[i].bridge_to_next = true;
		walker.way[i].z = walker.way[i + 1].z = static_cast<int16_t>(GetBridgePixelHeight(here));
	}
}

/** Traces @p walker's way over the walk graph as the walk itself counted it, from its start to its end, and on to or from its van. */
static void TraceWalker(Walker &walker)
{
	static std::vector<WalkWayQuarter> quarters;
	walker.traced = true;
	_walker_stats.traces++;
	const LiveWalk &walk = walker.walk;
	bool reverse = false;
	quarters.clear();
	if (walk.stop != StationID::Invalid()) {
		const WalkZone *zone = GetWalkZone(walk.stop);
		if (zone != nullptr) TraceWalkZoneWay(*zone, walk.from, quarters);
		reverse = !walk.to_stop;
	} else if (walk.from != walk.to && !(walk.van.has_value() && walk.van->step)) {
		TracePlaceWalkWay(walk.from, walk.to, walk.tiles, quarters);
	}
	if (quarters.size() >= 2) WalkQuarters(walker, quarters, reverse);
	if (walk.van.has_value()) AddVanSide(walker);
	if (walker.way.size() < 2) {
		walker.failed = true;
		_walker_stats.failed++;
	}
}

/** Where on @p way a walker @p s half tiles along stands, and whether it stands in the open. */
static WalkerPoint PointAlong(const std::vector<WalkerPoint> &way, float s)
{
	if (s <= way.front().halves) return way.front();
	if (s >= way.back().halves) return way.back();
	const auto next = std::ranges::upper_bound(way, s, {}, [](const WalkerPoint &point) { return static_cast<float>(point.halves); });
	const WalkerPoint &a = *(next - 1);
	const WalkerPoint &b = *next;
	const float f = b.halves > a.halves ? (s - a.halves) / (b.halves - a.halves) : 0.0f;
	WalkerPoint point = f < 0.5f ? a : b;
	point.x = static_cast<int32_t>(std::lround(a.x + (b.x - a.x) * f));
	point.y = static_cast<int32_t>(std::lround(a.y + (b.y - a.y) * f));
	/* Halves round away from zero on both axes, which steps a figure along a diagonal kerb a unit off it. */
	if (a.x + a.y == b.x + b.y) point.y = a.x + a.y - point.x;
	if (a.x - a.y == b.x - b.y) point.y = point.x - a.x + a.y;
	point.z = a.bridge_to_next ? a.z : static_cast<int16_t>(std::lround(a.z + (b.z - a.z) * f));
	return point;
}

/** The clothes of @p peep's figure, the same on every walk and at the stop. */
static PaletteID WalkerPalette(uint32_t peep)
{
	const uint32_t clothes = WalkerHash(peep);
	const Colours shirt = WALKER_SHIRTS[clothes % WALKER_SHIRTS.size()];
	const Colours trousers = WALKER_TROUSERS[(clothes >> 8) % WALKER_TROUSERS.size()];
	return SPR_2CCMAP_BASE + to_underlying(shirt) + to_underlying(trousers) * 16;
}

/**
 * Moves @p walker to where its walk is at @p now, marking the screen it left and the screen it takes. Its place follows the walk inside buildings
 * too, where it is hidden, so a followed peep's view goes on moving.
 */
static void PoseWalker(Walker &walker, ScaledTickCounter now)
{
	const SpriteID old_sprite = walker.sprite;
	const PaletteID old_pal = walker.pal;
	bool visible = walker.standing;
	if (walker.standing) {
		walker.sprite = walker.seated ? SPR_WALKERS_SEATED + to_underlying(walker.dir) : SPR_WALKERS_BASE + to_underlying(walker.dir) * 4;
	} else if (walker.traced && !walker.failed && now < walker.walk.end && now >= walker.walk.start) {
		const float total = walker.way.back().halves;
		const float s = static_cast<float>(now - walker.walk.start) / (walker.walk.end - walker.walk.start) * total;
		/* The figure stands on the way itself, since a mean of points either side cuts a junction's corner across the carriageway. */
		const WalkerPoint at = PointAlong(walker.way, s);
		const WalkerPoint before = PointAlong(walker.way, s - 0.5f);
		const WalkerPoint after = PointAlong(walker.way, s + 0.5f);
		walker.x = at.x;
		walker.y = at.y;
		walker.z = at.z;
		walker.dir = FacingOf(after.x - before.x, after.y - before.y).value_or(walker.dir);
		const uint frame = static_cast<uint>(s * 2.0f) % 4;
		walker.sprite = SPR_WALKERS_BASE + to_underlying(walker.dir) * 4 + frame;
		visible = at.shown && s >= walker.way.front().halves;
	}
	if (visible) walker.pal = WalkerPalette(walker.walk.peep);
	const Rect old_rect = walker.rect;
	const bool was_visible = walker.visible;
	walker.visible = visible;
	if (visible) {
		const Point pt = RemapCoords(walker.x, walker.y, walker.z);
		walker.rect = {pt.x - 3 * ZOOM_BASE, pt.y - 8 * ZOOM_BASE, pt.x + 3 * ZOOM_BASE, pt.y - 8 * ZOOM_BASE + WALKER_RECT_HEIGHT};
	}
	const bool same_rect = old_rect.left == walker.rect.left && old_rect.top == walker.rect.top && old_rect.right == walker.rect.right && old_rect.bottom == walker.rect.bottom;
	if (was_visible && visible && same_rect && walker.sprite == old_sprite && walker.pal == old_pal) return;
	Rect dirty = visible ? walker.rect : old_rect;
	if (was_visible && visible) {
		dirty.left = std::min(dirty.left, old_rect.left);
		dirty.top = std::min(dirty.top, old_rect.top);
		dirty.right = std::max(dirty.right, old_rect.right);
		dirty.bottom = std::max(dirty.bottom, old_rect.bottom);
	} else if (!was_visible && !visible) {
		return;
	}
	MarkAllViewportsDirty(dirty.left, dirty.top, dirty.right, dirty.bottom, VMDF_NOT_LANDSCAPE | VMDF_NOT_MAP_MODE);
}

static size_t CountVisibleWalkers()
{
	size_t visible = 0;
	for (const Walker &walker : _walkers) visible += walker.visible ? 1 : 0;
	return visible;
}

/** Times whole-screen redraws with the walkers drawn and hidden, and prints both means and their difference. */
static void RunWalkerBench()
{
	const uint redraws = std::exchange(_bench_redraws, 0);
	using Spent = std::chrono::duration<double, std::milli>;
	auto time_redraw = [](bool hide) {
		_bench_hide = hide;
		const auto began = std::chrono::steady_clock::now();
		RedrawScreenRect(0, 0, _screen.width, _screen.height);
		ViewportDoDrawProcessAllPending();
		_bench_hide = false;
		return Spent(std::chrono::steady_clock::now() - began).count();
	};
	/* Alternate the two kinds so cache warmth and machine load fall on both alike. */
	double shown_ms = 0;
	double hidden_ms = 0;
	for (uint i = 0; i < redraws; i++) {
		shown_ms += time_redraw(false);
		hidden_ms += time_redraw(true);
	}
	shown_ms /= redraws;
	hidden_ms /= redraws;
	IConsolePrint(CC_INFO, "walker bench: {} redraws of {}x{}, with walkers {:.3f} ms, without {:.3f} ms, walkers {:.3f} ms, {} visible",
			redraws, _screen.width, _screen.height, shown_ms, hidden_ms, shown_ms - hidden_ms, CountVisibleWalkers());
	MarkWholeScreenDirty();
}

/** Lists the views that show figures now, @p main first, and pins the peeps of the open person windows. */
static void FindSampledViews(const Window *main, std::vector<SampledView> &views)
{
	views.clear();
	_pinned_peeps.clear();
	const auto add = [&views](const Window *w) {
		const Viewport &vp = *w->viewport;
		if (vp.zoom > ZoomLevel::Out2x) return;
		views.push_back({w, vp.zoom, {vp.virtual_left + vp.virtual_width / 2, vp.virtual_top + vp.virtual_height / 2}});
	};
	add(main);
	for (const Window *w : Window::Iterate()) {
		if (w->window_class != WindowClass::PeepView) continue;
		_pinned_peeps.push_back(static_cast<uint32_t>(w->window_number));
		if (w->viewport != nullptr && !w->IsShaded()) add(w);
	}
}

/** Whether @p views are others than at the last sample, or at another zoom. */
static bool ViewsChanged(std::span<const SampledView> views)
{
	const auto same = [](const SampledView &a, const SampledView &b) { return a.window == b.window && a.zoom == b.zoom; };
	return !std::ranges::equal(views, _sampled_views, same);
}

/** Whether one of @p views, the same as at the last sample, moved most of the way to the edge of what that covers. */
static bool ViewsMovedOff(std::span<const SampledView> views)
{
	static constexpr int SLACK_TILES = WALKER_VIEW_MARGIN_TILES - 1;
	for (size_t i = 0; i < views.size(); i++) {
		const Point &now = views[i].centre;
		const Point &then = _sampled_views[i].centre;
		if (std::abs(now.x - then.x) > SLACK_TILES * SAMPLE_TILE_X || std::abs(now.y - then.y) > SLACK_TILES * SAMPLE_TILE_Y) return true;
	}
	return false;
}

/** Each frame from UpdateWindows, before the dirty blocks draw: samples once a second or on a zoom or a move of a view, traces, and moves the figures. */
void UpdateWalkers()
{
	if (_bench_redraws > 0 && FindWindowById(WindowClass::Console, 0) == nullptr) RunWalkerBench();
	const Window *main = FindWindowById(WindowClass::MainWindow, 0);
	const bool on = _settings_client.gui.show_walkers && _game_mode == GameMode::Normal && VideoDriver::GetInstance()->HasGUI() && main != nullptr && main->viewport != nullptr;
	if (!on) {
		if (_walkers_on || !_walkers.empty()) ClearWalkers();
		_walkers_on = false;
		return;
	}
	_walkers_on = true;

	static std::vector<SampledView> views;
	static std::vector<uint32_t> pinned_before;
	pinned_before = _pinned_peeps;
	FindSampledViews(main, views);
	const auto now_real = std::chrono::steady_clock::now();
	if (views.empty() && _pinned_peeps.empty()) {
		if (!_walkers.empty()) {
			for (const Walker &walker : _walkers) MarkWalkerDirty(walker);
			_walkers.clear();
			_walker_rows_stale = true;
		}
		_sampled_views.clear();
		return;
	}
	const bool changed = _pinned_peeps != pinned_before || ViewsChanged(views);
	const bool due = changed || _resample_due || ViewsMovedOff(views);
	const auto since_sample = now_real - _last_sample;
	if (changed || since_sample >= std::chrono::seconds(1) || (due && since_sample >= WALKER_RESAMPLE_FLOOR)) {
		SampleWalkers(views);
		_last_sample = now_real;
		_resample_due = false;
		_sampled_views = views;
	}

	bool traced = false;
	const auto trace_began = std::chrono::steady_clock::now();
	for (Walker &walker : _walkers) {
		if (walker.traced) continue;
		if (std::chrono::steady_clock::now() - trace_began > std::chrono::microseconds(WALKER_TRACE_BUDGET_US)) break;
		const auto one_began = std::chrono::steady_clock::now();
		TraceWalker(walker);
		_walker_stats.trace.Add(std::chrono::steady_clock::now() - one_began);
		traced = true;
	}

	if (!traced && _posed_tick == _scaled_tick_counter) return;
	const auto pose_began = std::chrono::steady_clock::now();
	_posed_tick = _scaled_tick_counter;
	for (Walker &walker : _walkers) PoseWalker(walker, _scaled_tick_counter);
	_walker_rows_stale = true;
	_walker_stats.pose.Add(std::chrono::steady_clock::now() - pose_began);
}

/** Rebuilds the row and seat lists from the visible walkers, once per pose rather than once per dirty block. */
static void RefreshWalkerRows()
{
	if (!_walker_rows_stale) return;
	_walker_rows.clear();
	_seat_rows.clear();
	for (uint32_t i = 0; i < _walkers.size(); i++) {
		const Walker &walker = _walkers[i];
		if (!walker.visible) continue;
		if (walker.seated) {
			_seat_rows.emplace_back(TileVirtXY(walker.x, walker.y), i);
		} else {
			_walker_rows.push_back(i);
		}
	}
	std::ranges::sort(_walker_rows, {}, [](uint32_t i) { return _walkers[i].rect.top; });
	std::ranges::sort(_seat_rows);
	_walker_rows_stale = false;
}

/** Adds the figures inside @p dpi to the viewport's sprites, after the vehicles. */
void ViewportAddWalkers(const DrawPixelInfo *dpi)
{
	if (_bench_hide || _walkers.empty() || dpi->zoom > ZoomLevel::Out2x) return;
	const auto began = std::chrono::steady_clock::now();
	RefreshWalkerRows();
	const Rect box{dpi->left, dpi->top, dpi->left + dpi->width, dpi->top + dpi->height};
	static constexpr SpriteBounds bounds({-1, -1, 0}, {2, 2, 8}, {1, 1, 0});
	const auto first = std::ranges::upper_bound(_walker_rows, box.top - WALKER_RECT_HEIGHT, {}, [](uint32_t i) { return _walkers[i].rect.top; });
	for (auto row = first; row != _walker_rows.end(); ++row) {
		const Walker &walker = _walkers[*row];
		if (walker.rect.top >= box.bottom) break;
		if (walker.rect.right <= box.left || walker.rect.left >= box.right) continue;
		AddSortableSpriteToDraw(walker.sprite, walker.pal, walker.x, walker.y, walker.z, bounds);
		_walker_stats.drawn++;
	}
	_walker_stats.draw.Add(std::chrono::steady_clock::now() - began);
}

void DrawWalkerSeats(const TileInfo *ti)
{
	if (_bench_hide || _walkers.empty() || _cur_dpi->zoom > ZoomLevel::Out2x) return;
	RefreshWalkerRows();
	for (auto seat = std::ranges::lower_bound(_seat_rows, std::pair{ti->tile, uint32_t{0}}); seat != _seat_rows.end() && seat->first == ti->tile; ++seat) {
		const Walker &walker = _walkers[seat->second];
		const Point pt = RemapCoords(walker.x, walker.y, walker.z);
		AddChildSpriteScreen(walker.sprite, walker.pal, pt.x, pt.y, false, nullptr, false, ChildScreenSpritePositionMode::Absolute);
		_walker_stats.drawn++;
	}
}

static void PrintTimer(std::string_view name, const WalkerTimer &timer)
{
	const uint64_t mean = timer.runs > 0 ? timer.total_us / timer.runs : 0;
	IConsolePrint(CC_INFO, "walkers {}: runs {}, mean {} us, max {} us", name, timer.runs, mean, timer.max_us);
}

void PrintWalkerStats()
{
	size_t listed = 0;
	size_t towns = 0;
	for (const TownWalks &list : _town_walks) {
		listed += list.walks.size();
		if (!list.walks.empty()) towns++;
	}
	IConsolePrint(CC_INFO, "walkers: on {}, listed {} in {} towns, sits {}, sampled {}, visible {}, noted {}, traces {}, failed {}, drawn {}",
			_walkers_on, listed, towns, _sits.size(), _walkers.size(), CountVisibleWalkers(), _walker_stats.noted, _walker_stats.traces, _walker_stats.failed, _walker_stats.drawn);
	PrintTimer("sample", _walker_stats.sample);
	PrintTimer("trace", _walker_stats.trace);
	PrintTimer("pose", _walker_stats.pose);
	PrintTimer("draw", _walker_stats.draw);
}

void ResetWalkerStats()
{
	_walker_stats = {};
}

void BenchWalkers(uint redraws)
{
	_bench_redraws = redraws;
}

std::optional<WalkerSpot> WalkerSpotOf(uint32_t peep)
{
	for (const Walker &walker : _walkers) {
		if (walker.walk.peep != peep || !walker.traced || walker.failed) continue;
		if (_scaled_tick_counter >= walker.walk.end || _scaled_tick_counter < walker.walk.start) continue;
		return WalkerSpot{walker.x, walker.y, walker.z};
	}
	return std::nullopt;
}

std::optional<WalkerWay> PeepWalkUnderWay(uint32_t peep)
{
	const LiveWalk *walk = FindLiveWalk(peep, _scaled_tick_counter);
	if (walk == nullptr || (walk->van.has_value() && walk->van->step)) return std::nullopt;
	return WalkerWay{walk->from, walk->to, walk->stop, walk->tiles, walk->to_stop};
}

std::vector<WalkerSpot> TraceWalkerWay(const WalkerWay &way)
{
	Walker walker;
	walker.walk = {0, 0, PEEP_NONE, way.from, way.to, way.stop, way.tiles, way.to_stop};
	TraceWalker(walker);
	std::vector<WalkerSpot> spots;
	if (walker.failed) return spots;
	for (const WalkerPoint &point : walker.way) spots.push_back({point.x, point.y, point.z});
	return spots;
}

/** The peep of the figure under screen point @p x, @p y of @p vp, the figure whose feet are nearest, counting a few pixels round each figure. */
std::optional<uint32_t> WalkerPeepAt(const Viewport &vp, int x, int y)
{
	if (vp.zoom > ZoomLevel::Out2x || _walkers.empty()) return std::nullopt;
	const int vx = ScaleByZoom(x - vp.left, vp.zoom) + vp.virtual_left;
	const int vy = ScaleByZoom(y - vp.top, vp.zoom) + vp.virtual_top;
	const int margin = ScaleByZoom(WALKER_CLICK_MARGIN, vp.zoom);
	std::optional<uint32_t> found;
	int best = std::numeric_limits<int>::max();
	for (const Walker &walker : _walkers) {
		if (!walker.visible) continue;
		const Rect &rect = walker.rect;
		if (vx < rect.left - margin || vx > rect.right + margin || vy < rect.top - margin || vy > rect.bottom + margin) continue;
		const int dx = vx - (rect.left + rect.right) / 2;
		const int dy = vy - (rect.top + rect.bottom) / 2;
		const int distance = dx * dx + dy * dy;
		if (distance >= best) continue;
		best = distance;
		found = walker.walk.peep;
	}
	return found;
}

/** Where a figure at @p x, @p y stands on a road, by the road sprites' carriageway from 3 to 13 units: pavement, a crossing the walk graph lets it use, the carriageway, open ground a crowd can stand on, or off. */
static std::string_view WalkerGround(int32_t x, int32_t y)
{
	static constexpr int32_t ROAD_FROM = 3;
	static constexpr int32_t ROAD_TO = 13;
	const TileIndex tile = TileVirtXY(x, y);
	if (!IsValidTile(tile)) return "off";
	if (IsRoadHalfPieceTile(tile)) {
		float nearest = std::numeric_limits<float>::max();
		for (Track track : SetTrackBitIterator(GetRoadHalfPieces(tile))) {
			nearest = std::min(nearest, std::abs(PieceLineOf(track).Distance(static_cast<float>(x % TILE_SIZE), static_cast<float>(y % TILE_SIZE))));
		}
		if (nearest < PIECE_ROAD_HALF) return IsCountryRoadside(GetRoadside(tile)) ? "crossing" : "carriageway";
		if (GetRoadHalfPieceStraight(tile) == ROAD_NONE) return "pavement";
	}
	const auto [kerb_x, kerb_y] = KerbAxes(tile);
	if (!kerb_x && !kerb_y) return IsCrowdGroundTile(tile) ? "ground" : "off";
	const int32_t lx = x % TILE_SIZE;
	const int32_t ly = y % TILE_SIZE;
	const bool road_x = lx >= ROAD_FROM && lx <= ROAD_TO;
	const bool road_y = ly >= ROAD_FROM && ly <= ROAD_TO;
	RoadBits arms{};
	if (IsRoadHalfPieceTile(tile)) {
		arms = GetRoadHalfPieceStraight(tile);
	} else if (IsTileType(tile, TileType::Road) && !IsLevelCrossing(tile)) {
		arms = GetAllRoadBits(tile);
	} else {
		arms = AxisToRoadBits(kerb_x ? Axis::Y : Axis::X);
	}
	/* The arm whose road rectangle holds the point, or none on the middle square or the pavement. */
	RoadBits on{};
	if (road_y && lx < ROAD_FROM) on = ROAD_NE;
	if (road_y && lx > ROAD_TO) on = ROAD_SW;
	if (road_x && ly < ROAD_FROM) on = ROAD_NW;
	if (road_x && ly > ROAD_TO) on = ROAD_SE;
	const bool middle = road_x && road_y;
	if (!middle && (on.None() || !arms.Any(on))) return "pavement";
	if (IsTileType(tile, TileType::Road)) {
		/* The walk graph crosses a dead end anywhere, a level crossing and a country road too. */
		if (IsLevelCrossing(tile) || arms.Count() <= 1) return "crossing";
		if (IsCountryRoadside(GetRoadside(tile))) return "crossing";
		if (IsRoadLightTile(tile) && IsZebraRoadBits(tile)) return "crossing";
		if (!middle && JunctionCrosswalkArms(tile).Any(on)) return "crossing";
	}
	return "carriageway";
}

void PrintCrowdKerbs()
{
	std::vector<PeepWaiting> waiting;
	std::vector<CrowdSpot> spots;
	for (const Station *st : Station::Iterate()) {
		if (st->bus_stops == nullptr) continue;
		PeepsWaitingAt(st, waiting);
		if (waiting.empty()) continue;
		std::map<StationID, std::vector<uint32_t>> groups;
		for (const auto &[peep, next] : waiting) groups[next].push_back(peep);
		CrowdSpots(st, spots);
		for (const auto &[next, peeps] : groups) {
			const DiagDirections kerbs = KerbsToward(st, next);
			uint own = 0;
			uint other = 0;
			for (const Walker &walker : _walkers) {
				if (!walker.standing || walker.walk.stop != st->index || std::ranges::find(peeps, walker.walk.peep) == peeps.end()) continue;
				const size_t spot = walker.crowd_slot / CROWD_PLACES_PER_SPOT;
				(spot < spots.size() && spots[spot].kerbs.Any(kerbs) ? own : other)++;
			}
			IConsolePrint(CC_INFO, "walkerkerb,{},at {} {},to {},kerbs {},{},waiting {},own side {},other side {}", st->index, TileX(st->xy), TileY(st->xy), next, kerbs.base(), _bus_kerbs.contains({st->index, next}) ? "seen" : "guessed", peeps.size(), own, other);
		}
	}
}

void PrintVisibleWalkers(uint limit)
{
	const Window *main = FindWindowById(WindowClass::MainWindow, 0);
	if (main == nullptr || main->viewport == nullptr) return;
	const Viewport &vp = *main->viewport;
	uint printed = 0;
	std::map<std::string_view, uint> grounds;
	for (const Walker &walker : _walkers) {
		if (!walker.visible || printed >= limit) continue;
		const Point pt = RemapCoords(walker.x, walker.y, walker.z);
		const int sx = UnScaleByZoom(pt.x - vp.virtual_left, vp.zoom) + vp.left;
		const int sy = UnScaleByZoom(pt.y - vp.virtual_top, vp.zoom) + vp.top;
		if (sx < vp.left || sy < vp.top || sx >= vp.left + vp.width || sy >= vp.top + vp.height) continue;
		const Peep &peep = _peep_world.peeps[walker.walk.peep];
		const std::string_view ground = WalkerGround(walker.x, walker.y);
		grounds[ground]++;
		IConsolePrint(CC_INFO, "walker,{},{},{},{},{},{},{},{},{},age {},purpose {}", walker.walk.peep, sx, sy - 4, walker.seated ? "seated" : (walker.standing ? "standing" : "walking"), to_underlying(peep.state),
				walker.walk.stop == StationID::Invalid() ? -1 : static_cast<int>(walker.walk.stop.base()), ground, TileVirtXY(walker.x, walker.y).base(),
				fmt::format("{}:{}", walker.x % TILE_SIZE, walker.y % TILE_SIZE), to_underlying(peep.Age()), to_underlying(peep.purpose));
		printed++;
	}
	IConsolePrint(CC_INFO, "walkerground,pavement,{},crossing,{},carriageway,{},ground,{},off,{}", grounds["pavement"], grounds["crossing"], grounds["carriageway"], grounds["ground"], grounds["off"]);
}

