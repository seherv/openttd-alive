/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file road_light.cpp Traffic lights on road junctions and zebra crossings on straight roads. A lit tile rests green
 * like a block signal and lets in every vehicle whose path is clear. It gives walkers a turn when one presses.
 */

#include "stdafx.h"
#include "road_light.h"
#include "articulated_vehicles.h"
#include "command_func.h"
#include "company_base.h"
#include "company_func.h"
#include "core/backup_type.hpp"
#include "network/network.h"
#include "core/checksum_func.hpp"
#include "date_func.h"
#include "economy_func.h"
#include "engine_base.h"
#include "error_func.h"
#include "landscape.h"
#include "road_cmd.h"
#include "road_func.h"
#include "road_internal.h"
#include "motorway.h"
#include "newgrf_badge.h"
#include "road_map.h"
#include "roadstop_base.h"
#include "bridge_map.h"
#include "road_bay.h"
#include "road_yard.h"
#include "roadveh.h"
#include "settings_type.h"
#include "station_map.h"
#include "strings_func.h"
#include "tile_cmd.h"
#include "tile_track_func.h"
#include "vehicle_func.h"
#include "viewport_func.h"
#include "peeps/peep_council.h"
#include "peeps/peep_town.h"
#include "peeps/peep_walk.h"

#include <charconv>
#include <ranges>
#include <span>
#include <chrono>
#include <cstring>
#include <unordered_map>

#include "night_lights.h"
#include "table/sprites.h"
#include "table/strings.h"

#include "safeguards.h"

std::map<TileIndex, RoadLight> _road_lights;
RoadLightStats _road_light_stats;
std::map<TileIndex, ScaledTickCounter> _road_light_test_pressers;
std::map<TileIndex, RoadLightTestRelighter> _road_light_test_relighters;

Foundation GetRoadFoundation(Slope tileh, RoadBits bits);

/** A lit tile in the walk index, found by row or by column. */
struct LitTile {
	uint32_t key;
	TileIndex tile;
	RoadLight *light;
	TileIndex lit; ///< The tile the light is keyed on, a two-tile box's other tile for this one.
};
/** Lit tiles by tile index, so a row's tiles lie together. */
static std::vector<LitTile> _lit_rows;
/** Lit tiles by x then y, so a column's tiles lie together. */
static std::vector<LitTile> _lit_columns;

/** A lit tile the tick reaches without a map lookup. Every list of them is rebuilt whenever a light comes or goes. */
struct LightRef {
	TileIndex tile;
	RoadLight *light;
};
/** Ticks between checks that a light's tile and the tiles beside it can still hold it, staggered by tile. */
static constexpr uint SHAPE_CHECK_TICKS = 64;
/** Lit tiles grouped by tile index modulo SHAPE_CHECK_TICKS, so each tick checks one group. */
static std::array<std::vector<TileIndex>, SHAPE_CHECK_TICKS> _lit_checks;
/** Lights the tick steps, in no fixed order. */
static std::vector<LightRef> _awake_lights;
/** Per press bucket slot, the lights with a walker due in it, so a light waiting only for presses can sleep. */
static std::array<std::vector<LightRef>, ROAD_LIGHT_PRESS_BUCKETS> _press_wakes;
/** Per press bucket slot, the lights asleep until a phase ends or a walk gap passes in it. */
static std::array<std::vector<LightRef>, ROAD_LIGHT_PRESS_BUCKETS> _timed_wakes;
/** Whether the tick step runs, whose light changes go into _tick_digest, since it steps the lights in no fixed order. */
static bool _in_light_tick = false;
static uint64_t _tick_digest = 0;

/** An arm of a lit tile is the tile edge on that side, so a movement is the arm a vehicle comes in by and the arm it leaves by. */
struct RoadLightMove {
	DiagDirection in;
	DiagDirection out;
	VehicleID by; ///< The front of the vehicle moving, as a part on each box tile may give one move each.
	bool turning = false; ///< Read from a part on a turn back, so its way out is its way in for certain.
	bool edge_turn = false; ///< A road vehicle's turn back on a tile an arm holds on, which sweeps only that arm's lanes.
};

/** Ticks after its last ask that a vehicle at a stop line still counts as waiting, since a blocked vehicle asks every tick. */
static constexpr ScaledTickCounter ASK_WINDOW_TICKS = 4;
/** Ticks between lamp updates while a light's phase and hold stay, staggered by tile. */
static constexpr uint LAMP_CHECK_TICKS = 4;

/** Lamps a junction arm shows, two bits an arm in RoadLight::shown. */
enum class ArmLamp : uint8_t {
	Green,
	Amber,
	Red,
	Walk, ///< Red with the walk lamp lit.
};

static constexpr std::array<DiagDirection, 4> ARMS{DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW};

static RoadLightAxis AxisOfArm(DiagDirection arm)
{
	return DiagDirToAxis(arm) == Axis::X ? RoadLightAxis::X : RoadLightAxis::Y;
}

static uint8_t AxisIndex(RoadLightAxis axis)
{
	return axis == RoadLightAxis::X ? 0 : 1;
}

static RoadLightAxis OtherAxis(RoadLightAxis axis)
{
	return axis == RoadLightAxis::X ? RoadLightAxis::Y : RoadLightAxis::X;
}

static bool IsZebraBits(RoadBits arms)
{
	return arms == ROAD_X || arms == ROAD_Y;
}

/**
 * Where the vehicles of one arm of a lit tile meet its stop line: the tile they drive into the junction on and its edge
 * they come in by, facing out along the arm. A stock junction holds each arm on its own edge.
 */
struct RoadLightArm {
	TileIndex hold = INVALID_TILE; ///< INVALID_TILE for an arm nothing drives in by.
	DiagDirection edge = DiagDirection::Invalid;
	TileIndex before = INVALID_TILE; ///< The tile before a scene arm's hold tile, which its stop line reaches past, else INVALID_TILE.
	DiagDirection before_edge = DiagDirection::Invalid; ///< The before tile's edge its vehicles drive in by.
	TileIndex box = INVALID_TILE; ///< The junction tile whose edge the arm meets, either tile of a two-tile box.
	DiagDirection side = DiagDirection::Invalid; ///< That tile's edge, which a box keys under another slot.
	bool on_box = false; ///< A zebra's arm held on the zebra itself, before its stripes (ZebraArm).

	bool operator==(const RoadLightArm &) const = default;
};

/** Whether arm @p arm holds at its junction tile's own edge, with no stop line on a tile. */
static bool HeldAtEdge(const RoadLightArm &arm)
{
	return arm.hold == arm.box && !arm.on_box;
}
/** A lit tile's arms by the edge of the lit tile they leave by, so a scene keys its arms as a stock junction does. */
using RoadLightArms = std::array<RoadLightArm, 4>;

/**
 * The arm of junction scene @p tile across its edge @p side (DESIGN.md Diagonal roads): vehicles hold on the tile across,
 * before the crosswalk there, so it must lead only on to the junction, as a plain straight or a single piece does. The
 * tile before a hold tile, across the hold tile's far edge, must do so too where the stop line lies on it.
 * @return The arm, one with no hold where no road leads in, or std::nullopt where lights cannot hold the arm.
 */
static std::optional<RoadLightArm> SceneArmAcross(TileIndex tile, DiagDirection side)
{
	const TileIndex across = TileBeside(tile, side);
	const DiagDirection back = ReverseDiagDir(side);
	const RoadBits back_bit = DiagDirToRoadBits(back);
	if (across == INVALID_TILE || !MayHaveRoad(across)) return RoadLightArm{};
	if (!(GetAnyRoadBits(across, RoadTramType::Road) | GetAnyRoadBits(across, RoadTramType::Tram)).Any(back_bit)) return RoadLightArm{};
	/* A drive-through stop holds like a straight, its loading spot behind the line (DriveThroughStopLine). */
	if (IsDriveThroughStopTile(across) && !IsRoadYardTile(across)) return RoadLightArm{across, side};
	if (!IsNormalRoadTile(across)) return std::nullopt;
	const RoadBits straight = back_bit | DiagDirToRoadBits(side);
	const RoadBits tram = GetRoadBits(across, RoadTramType::Tram);
	const RoadBits road = GetRoadBits(across, RoadTramType::Road);
	/* Tram track ending on the arm leaves road vehicles their line. A tram turning there asks at J's edge (SceneTurnAsk). */
	const bool tram_end = tram == back_bit && road.Any(back_bit);
	if (tram.Any() && ((tram != straight && !tram_end) || HasRoadHalfPieces(across))) return std::nullopt;
	const RoadBits bits = road | tram;
	if (bits == back_bit) return RoadLightArm{};
	if (!HasRoadHalfPieces(across)) {
		if (bits != straight) return std::nullopt;
		return RoadLightArm{across, side};
	}
	const TrackBits pieces = GetRoadHalfPieces(across);
	if (!HasExactlyOneBit(pieces) || bits != RoadHalfPiecesToRoadBits(pieces) || (pieces & RoadHalfPiecesMeeting(back_bit)) == TRACK_BIT_NONE) return std::nullopt;
	const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[FindFirstTrack(pieces) - TRACK_UPPER];
	return RoadLightArm{across, edges[0] == back ? edges[1] : edges[0]};
}

static int SceneBarUnits(TileIndex lit, DiagDirection side, TileIndex hold);
static SceneHoldLine MakeSceneHoldLine(TileIndex lit, DiagDirection side, const RoadLightArm &arm, bool shaping = false);
static int UnitsAlongTile(DiagDirection near, DiagDirection far_edge, bool piece, int x, int y);
static std::pair<int, int> PartTailPoint(const RoadVehicle *last);
static int UnitsFromScene(const SceneHoldLine &line, TileIndex tile, int x, int y);
static bool SceneLineTurned(const SceneHoldLine &line, int at);
static bool ShorterLineTurned(const SceneHoldLine &line);

/** How far short of a crosswalk bar a held front stops, in hundredths of a unit. */
static constexpr int SCENE_LINE_MARGIN = 50;

/** Hundredths of a unit along the road of a plain straight, or of a lone piece's chord. */
static int ArmRoadLength(bool piece)
{
	return piece ? 16 * 7071 / 100 : static_cast<int>(TILE_SIZE) * 100;
}

/** Hundredths of a unit along the road of one drive step, on a lone piece or a straight: a front stands up to one behind its line. */
static int SceneDriveStep(bool piece)
{
	return piece ? 141 : 100;
}

static std::pair<int, int> EdgeMidpoint(DiagDirection edge);

/** The other tile of a two-tile scene box with junction scene @p tile: the tile across its joint, whose joint faces back. */
static TileIndex BoxPartner(TileIndex tile)
{
	if (!IsRoadHalfPieceSceneTile(tile)) return INVALID_TILE;
	const DiagDirection joint = GetRoadHalfPieceJoint(tile);
	const TileIndex other = TileBeside(tile, joint);
	if (other == INVALID_TILE || !IsRoadHalfPieceSceneTile(other) || GetRoadHalfPieceJoint(other) != ReverseDiagDir(joint)) return INVALID_TILE;
	return other;
}

/** The side of lit key @p key its box's other tile lies on by the map now, else Invalid. */
DiagDirection RoadLightMapBoxSide(TileIndex key)
{
	return BoxPartner(key) == INVALID_TILE ? DiagDirection::Invalid : GetRoadHalfPieceJoint(key);
}

/** The tile a light at @p tile is keyed on: a two-tile box's lower tile index, so every client picks the same one. */
static TileIndex LightKeyTile(TileIndex tile)
{
	const TileIndex other = BoxPartner(tile);
	return other != INVALID_TILE && other.base() < tile.base() ? other : tile;
}

/**
 * Places arm @p arm's stop line, the one rule for a lit arm and a zebra's (DESIGN.md Diagonal roads): on its hold tile
 * where it fits there, else reaching onto the tile before, across the hold tile's far edge, where that tile leads only
 * on to it (SceneArmAcross) and @p before_ok takes it.
 * @param tile The lit tile.
 * @param side The arm's slot.
 * @param arm The arm, its hold tile set, its tile before set here or cleared.
 * @param before_ok Whether a line may reach onto a given tile before.
 * @return Whether the line fits on the stretch.
 */
template <typename BeforeOk>
static bool PlaceArmLine(TileIndex tile, DiagDirection side, RoadLightArm &arm, BeforeOk before_ok)
{
	const std::optional<RoadLightArm> before = SceneArmAcross(arm.hold, arm.edge);
	if (before.has_value() && before->hold != INVALID_TILE && before_ok(before->hold)) {
		arm.before = before->hold;
		arm.before_edge = before->edge;
	}
	const SceneHoldLine line = MakeSceneHoldLine(tile, side, arm, true);
	/* A front stands up to a step behind its line, so a line in the hold tile's last step needs the tile before (SceneLineSpot). */
	if (line.line + SceneDriveStep(line.piece) <= line.hold_end && !ShorterLineTurned(line)) {
		arm.before = INVALID_TILE;
		arm.before_edge = DiagDirection::Invalid;
		return true;
	}
	/* A line past the stretch's last point lets a front entering it drive the red. */
	return arm.before != INVALID_TILE && line.line + SceneDriveStep(line.before_piece) <= ArmRoadLength(line.piece) + ArmRoadLength(line.before_piece);
}

/** Arm @p side of junction scene @p tile, held across it, with the tile before where its stop line reaches past the hold tile. */
static std::optional<RoadLightArm> SceneArmHeld(TileIndex tile, DiagDirection side, bool &fits)
{
	std::optional<RoadLightArm> arm = SceneArmAcross(tile, side);
	if (!arm.has_value()) return std::nullopt;
	arm->box = tile;
	arm->side = side;
	if (arm->hold == INVALID_TILE) return arm;
	if (!PlaceArmLine(tile, side, *arm, [](TileIndex) { return true; })) fits = false;
	return arm;
}

/** Arm @p side of junction tile @p tile held at its own edge. */
static RoadLightArm EdgeArm(TileIndex tile, DiagDirection side)
{
	return {tile, side, INVALID_TILE, DiagDirection::Invalid, tile, side};
}

/**
 * Arm @p side of junction tile @p tile whose crosswalk lies at its edge: held at its stop line on the tile across where that tile carries it mid-tile
 * (SceneArmAcross), else at the junction's own edge, A's far edge as its vehicles drive (DESIGN.md Diagonal roads).
 */
static RoadLightArm StockArm(TileIndex tile, DiagDirection side)
{
	const std::optional<RoadLightArm> across = SceneArmAcross(tile, side);
	/* A lit zebra across would have this arm's vehicles wait on its stripes. */
	if (!across.has_value() || across->hold == INVALID_TILE || _road_lights.contains(across->hold)) return EdgeArm(tile, side);
	return {across->hold, across->edge, INVALID_TILE, DiagDirection::Invalid, tile, side};
}

/**
 * Arm @p side of zebra @p tile, held on the zebra itself at the same gap before its stripes' near bar as a lit arm
 * (DESIGN.md Diagonal roads), its line placed as a lit arm's (PlaceArmLine) with the zebra as its hold tile. Where the
 * tile before is no road a tail may wait on, or the line fits on neither, it holds at the zebra's edge.
 */
static RoadLightArm ZebraArm(TileIndex tile, DiagDirection side)
{
	/* A tail behind a held front stands on the tile before, which must be road it may wait on. */
	const auto before_ok = [](TileIndex before) { return IsNormalRoadTile(before) && !_road_lights.contains(before); };
	const std::optional<RoadLightArm> across = SceneArmAcross(tile, side);
	if (!across.has_value() || across->hold == INVALID_TILE || !before_ok(across->hold)) return EdgeArm(tile, side);
	RoadLightArm arm{tile, side, INVALID_TILE, DiagDirection::Invalid, tile, side, true};
	if (!PlaceArmLine(tile, side, arm, before_ok)) return EdgeArm(tile, side);
	return arm;
}

/** Whether the crosswalk of arm @p side of junction tile @p lit lies at its edge: a stock junction's, or a scene's arm with no piece. */
static bool ArmBarAtEdge(TileIndex lit, DiagDirection side)
{
	if (!IsRoadHalfPieceSceneTile(lit)) return true;
	if (side == GetRoadHalfPieceJoint(lit)) return false;
	for (Track track : SetTrackBitIterator(GetRoadHalfPieces(lit))) {
		const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER];
		if (edges[0] == side || edges[1] == side) return false;
	}
	return true;
}

/** The arm @p arm as a light's neighbour rules read it: one whose crosswalk lies at its junction's edge (StockArm) at that edge. */
static RoadLightArm MapArm(const RoadLightArm &arm)
{
	if (arm.hold == INVALID_TILE || !ArmBarAtEdge(arm.box, arm.side)) return arm;
	return EdgeArm(arm.box, arm.side);
}

/** The arms of a tile by its own edges, a junction scene's piece arms held across it, a two-tile box leaving out the joint it shares. */
static std::optional<RoadLightArms> TileArms(TileIndex tile, bool in_box, bool &fits)
{
	RoadLightArms arms{};
	const RoadBits bits = GetAllRoadBits(tile);
	const bool zebra = IsZebraBits(bits) && GetRoadTypeRoad(tile) != INVALID_ROADTYPE;
	for (DiagDirection arm : ARMS) {
		if (bits.Any(DiagDirToRoadBits(arm))) arms[to_underlying(arm)] = zebra ? ZebraArm(tile, arm) : StockArm(tile, arm);
	}
	if (!IsRoadHalfPieceSceneTile(tile)) return arms;
	const DiagDirection joint = GetRoadHalfPieceJoint(tile);
	std::array<DiagDirection, 3> across{joint, joint, joint};
	uint count = 1;
	for (Track track : SetTrackBitIterator(GetRoadHalfPieces(tile))) {
		const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER];
		across[count++] = edges[0] == joint ? edges[1] : edges[0];
	}
	for (uint i = in_box ? 1 : 0; i < count; i++) {
		const std::optional<RoadLightArm> arm = SceneArmHeld(tile, across[i], fits);
		if (!arm.has_value()) return std::nullopt;
		arms[to_underlying(across[i])] = *arm;
	}
	if (in_box) arms[to_underlying(joint)] = {};
	return arms;
}

/**
 * The arms of two-tile box @p lo and @p hi, the outer edges of both tiles that carry road, slotted round the box in turn
 * so opposite arms stay opposite and the stock phases read them (DESIGN.md Diagonal roads). Each takes its own edge's
 * slot where the turn allows.
 */
static std::optional<RoadLightArms> BoxArms(TileIndex lo, TileIndex hi, bool &fits)
{
	struct Spot {
		RoadLightArm arm;
		int x;
		int y;
	};
	std::array<Spot, 6> spots{};
	uint count = 0;
	const auto [joint_x, joint_y] = EdgeMidpoint(GetRoadHalfPieceJoint(lo));
	for (TileIndex tile : {lo, hi}) {
		const std::optional<RoadLightArms> own = TileArms(tile, true, fits);
		if (!own.has_value()) return std::nullopt;
		const int dx = (static_cast<int>(TileX(tile)) - static_cast<int>(TileX(lo))) * static_cast<int>(TILE_SIZE) - joint_x;
		const int dy = (static_cast<int>(TileY(tile)) - static_cast<int>(TileY(lo))) * static_cast<int>(TILE_SIZE) - joint_y;
		for (const RoadLightArm &arm : *own) {
			if (arm.box == INVALID_TILE) continue;
			const auto [edge_x, edge_y] = EdgeMidpoint(arm.side);
			spots[count++] = {arm, edge_x + dx, edge_y + dy};
		}
	}
	if (count != 4) return std::nullopt;
	/* Slots NE, SE, SW, NW lie round a tile at falling angles from its middle, so the spots are sorted the same way. */
	auto upper = [](const Spot &a) { return a.y > 0 || (a.y == 0 && a.x < 0); };
	std::sort(spots.begin(), spots.begin() + 4, [&](const Spot &a, const Spot &b) {
		if (upper(a) != upper(b)) return upper(a);
		return a.x * b.y - a.y * b.x < 0;
	});
	uint best_turn = 0;
	uint best_matches = 0;
	for (uint turn = 0; turn < 4; turn++) {
		uint matches = 0;
		for (uint i = 0; i < 4; i++) {
			if (to_underlying(spots[i].arm.side) == (i + turn) % 4) matches++;
		}
		if (matches > best_matches) {
			best_matches = matches;
			best_turn = turn;
		}
	}
	RoadLightArms arms{};
	for (uint i = 0; i < 4; i++) arms[(i + best_turn) % 4] = spots[i].arm;
	return arms;
}

/**
 * The arms of a tile that may hold lights, by the slot each takes. A junction scene (IsRoadHalfPieceSceneTile) holds each
 * piece arm on the tile across, where a held front stays clear of its crosswalk (MakeSceneHoldLine): the joint arm, a
 * mixed tile's piece far arm on the tile beyond, a V tile's far arms on the tiles across them. A stop line past the hold
 * tile's far end lies on the tile before it. A two-tile box takes the outer arms of both its tiles (BoxArms).
 * @param[out] fits Cleared when a stop line reaches a tile before its hold tile that cannot carry it.
 * @return The arms, or std::nullopt for a scene lights cannot hold.
 */
static std::optional<RoadLightArms> BuildRoadLightArms(TileIndex tile, bool &fits)
{
	const TileIndex other = BoxPartner(tile);
	const TileIndex lo = LightKeyTile(tile);
	const std::optional<RoadLightArms> arms = other == INVALID_TILE ? TileArms(tile, false, fits) : BoxArms(lo, lo == tile ? other : tile, fits);
	if (!fits) return std::nullopt;
	return arms;
}

/** How many tiles out from a junction's tiles the arms cache copies map words: a tile before lies two out, and its lane reads the tile beyond. */
static constexpr int ARMS_CACHE_REACH = 3;
/** The most tiles the arms cache keeps before it starts again, so a map of junction scenes never grows it unbounded. */
static constexpr size_t ARMS_CACHE_LIMIT = 4096;

/**
 * A tile's arms as BuildRoadLightArms built them, with a copy of the map words in reach they were built from, so a
 * lookup that finds those words changed builds them again, as after road works or a house growing. The arms also read
 * farther (a motorway down an arm, corner heights, the tile past the tile beyond), so every executed command that may
 * write the map drops the whole cache, as do the light set and the loaded sets.
 */
struct CachedRoadLightArms {
	std::optional<RoadLightArms> arms;
	bool fits = true;
	RoadVehicleDrivingSide road_side{};
	uint map_size = 0;
	TileIndex north = INVALID_TILE;
	uint width = 0;
	uint height = 0;
	std::vector<Tile> words;
	std::vector<TileExtended> words_extended;
	std::array<SceneHoldLine, 4> lines{};
	uint8_t lines_built = 0; ///< Bit per slot whose line @c lines holds.
};

/** Lit junctions' arms by tile, derived from the map and never saved (docs/road-lights-room.md). */
static std::unordered_map<uint32_t, CachedRoadLightArms> _road_light_arms_cache;
/** Bumped by every drop, so a lookup that built a line while a nested lookup dropped the cache never stores it. */
static uint32_t _road_light_arms_generation = 0;
/** Nesting depth of build trials: while one runs the map is not the map every client has, so the cache is bypassed. */
static int _road_light_trials = 0;

RoadLightTrialScope::RoadLightTrialScope()
{
	_road_light_trials++;
}

RoadLightTrialScope::~RoadLightTrialScope()
{
	_road_light_trials--;
}

/** Drops every cached arm, after a map-writing command, a road change, a light came or went or the sets reloaded. */
void DropRoadLightArmsCache()
{
	_road_light_arms_generation++;
	if (!_road_light_arms_cache.empty()) _road_light_arms_cache.clear();
}

/** Whether every cached lookup also builds its arms again and aborts on a difference: under PEEPS_TEST=1 unless PEEPS_ARMS_CHECK=0, for timing. */
static bool CheckRoadLightArmsCache()
{
	static const bool check = [] {
		const char *test = std::getenv("PEEPS_TEST");
		const char *arms_check = std::getenv("PEEPS_ARMS_CHECK");
		return test != nullptr && std::string_view(test) == "1" && (arms_check == nullptr || std::string_view(arms_check) != "0");
	}();
	return check;
}

/** The most tiles the arms cache keeps: ARMS_CACHE_LIMIT, or PEEPS_ARMS_CACHE_LIMIT under PEEPS_TEST=1, so a test can force drops inside nested lookups. */
static size_t RoadLightArmsCacheLimit()
{
	static const size_t limit = [] {
		const char *test = std::getenv("PEEPS_TEST");
		const char *forced = std::getenv("PEEPS_ARMS_CACHE_LIMIT");
		if (test == nullptr || std::string_view(test) != "1" || forced == nullptr) return ARMS_CACHE_LIMIT;
		size_t value = 0;
		const std::string_view text(forced);
		const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
		return error == std::errc{} && value > 0 ? value : ARMS_CACHE_LIMIT;
	}();
	return limit;
}

/** Whether the map words @p cached was built from still stand, row by row of its area. */
static bool CachedArmsMatchMap(const CachedRoadLightArms &cached)
{
	if (cached.map_size != Map::Size() || cached.road_side != _settings_game.vehicle.road_side) return false;
	for (uint row = 0; row < cached.height; row++) {
		const TileIndex start = cached.north + TileDiffXY(0, row);
		if (std::memcmp(&_m[start], &cached.words[row * cached.width], cached.width * sizeof(Tile)) != 0) return false;
		if (std::memcmp(&_me[start], &cached.words_extended[row * cached.width], cached.width * sizeof(TileExtended)) != 0) return false;
	}
	return true;
}

/** @p tile's arms as built now, with the map words round @p tile and its box partner they read. */
static CachedRoadLightArms BuildCachedArms(TileIndex tile)
{
	CachedRoadLightArms cached;
	cached.arms = BuildRoadLightArms(tile, cached.fits);
	cached.road_side = _settings_game.vehicle.road_side;
	cached.map_size = Map::Size();
	const TileIndex other = BoxPartner(tile);
	const uint x_low = std::min(TileX(tile), other == INVALID_TILE ? TileX(tile) : TileX(other));
	const uint y_low = std::min(TileY(tile), other == INVALID_TILE ? TileY(tile) : TileY(other));
	const uint x_high = std::max(TileX(tile), other == INVALID_TILE ? TileX(tile) : TileX(other));
	const uint y_high = std::max(TileY(tile), other == INVALID_TILE ? TileY(tile) : TileY(other));
	const uint x0 = x_low > ARMS_CACHE_REACH ? x_low - ARMS_CACHE_REACH : 0;
	const uint y0 = y_low > ARMS_CACHE_REACH ? y_low - ARMS_CACHE_REACH : 0;
	cached.north = TileXY(x0, y0);
	cached.width = std::min(x_high + ARMS_CACHE_REACH, Map::MaxX()) - x0 + 1;
	cached.height = std::min(y_high + ARMS_CACHE_REACH, Map::MaxY()) - y0 + 1;
	cached.words.resize(cached.width * cached.height);
	cached.words_extended.resize(cached.width * cached.height);
	for (uint row = 0; row < cached.height; row++) {
		const TileIndex start = cached.north + TileDiffXY(0, row);
		std::memcpy(&cached.words[row * cached.width], &_m[start], cached.width * sizeof(Tile));
		std::memcpy(&cached.words_extended[row * cached.width], &_me[start], cached.width * sizeof(TileExtended));
	}
	return cached;
}

/** A tile's arms as a lookup hands them out, by value so no caller keeps a reference into the cache. */
struct RoadLightArmsLookup {
	std::optional<RoadLightArms> arms;
	bool fits = true;
};

/**
 * @p tile's arms, from the cache where the map words they read still stand, else built and cached. Building may look
 * up other tiles and drop the cache, so the entry is only taken in once built.
 */
static RoadLightArmsLookup LookUpRoadLightArms(TileIndex tile)
{
	if (_road_light_trials > 0) {
		RoadLightArmsLookup built;
		built.arms = BuildRoadLightArms(tile, built.fits);
		return built;
	}
	const auto it = _road_light_arms_cache.find(tile.base());
	if (it != _road_light_arms_cache.end() && CachedArmsMatchMap(it->second)) {
		const RoadLightArmsLookup cached{it->second.arms, it->second.fits};
		if (!CheckRoadLightArmsCache()) return cached;
		RoadLightArmsLookup built;
		built.arms = BuildRoadLightArms(tile, built.fits);
		if (built.arms != cached.arms || built.fits != cached.fits) FatalError("Road light arms cache out of date at {}x{}", TileX(tile), TileY(tile));
		return cached;
	}
	CachedRoadLightArms built = BuildCachedArms(tile);
	const RoadLightArmsLookup lookup{built.arms, built.fits};
	if (_road_light_arms_cache.size() >= RoadLightArmsCacheLimit() && !_road_light_arms_cache.contains(tile.base())) DropRoadLightArmsCache();
	_road_light_arms_cache.insert_or_assign(tile.base(), std::move(built));
	return lookup;
}

/**
 * The arms of a tile that may hold lights (BuildRoadLightArms), from the cache where the map round it is unchanged.
 * @param[out] short_arm Set when a stop line reaches a tile before its hold tile that cannot carry it.
 */
static std::optional<RoadLightArms> GetRoadLightArms(TileIndex tile, bool *short_arm = nullptr)
{
	RoadLightArmsLookup lookup = LookUpRoadLightArms(tile);
	if (!lookup.fits && short_arm != nullptr) *short_arm = true;
	return std::move(lookup.arms);
}

/** An arm of a light, with the tile the light is keyed on and the slot it takes there. */
struct LitArm {
	TileIndex lit;
	DiagDirection slot;
	RoadLightArm arm;
};

/** The light's arm at edge @p side of junction tile @p tile, std::nullopt for a two-tile box's joint or an edge with no arm. */
static std::optional<LitArm> LitArmAt(TileIndex tile, DiagDirection side)
{
	const std::optional<RoadLightArms> arms = GetRoadLightArms(tile);
	if (!arms.has_value()) return std::nullopt;
	if (BoxPartner(tile) == INVALID_TILE) return LitArm{tile, side, (*arms)[to_underlying(side)]};
	for (DiagDirection slot : ARMS) {
		const RoadLightArm &arm = (*arms)[to_underlying(slot)];
		if (arm.box == tile && arm.side == side) return LitArm{LightKeyTile(tile), slot, arm};
	}
	return std::nullopt;
}

/** The slot of @p arms whose arm meets edge @p side of box tile @p tile. */
static std::optional<DiagDirection> SlotOf(const RoadLightArms &arms, TileIndex tile, DiagDirection side)
{
	for (DiagDirection slot : ARMS) {
		const RoadLightArm &arm = arms[to_underlying(slot)];
		if (arm.box == tile && arm.side == side) return slot;
	}
	return std::nullopt;
}

/** Whether lights at junction scene @p tile fail only for an arm whose stop line reaches a tile before it that cannot carry it. */
static bool SceneArmTooShort(TileIndex tile)
{
	bool short_arm = false;
	return IsRoadHalfPieceSceneTile(tile) && !GetRoadLightArms(tile, &short_arm).has_value() && short_arm;
}

static bool ArmsHavePosts(TileIndex tile, const RoadLightArms &arms);

/**
 * Whether diagonal road pieces on @p tile bar lights: all but a lone two-way mixed tile, the stock T, and a junction
 * scene whose arms each hold on one tile and stand a post, so no arm holds traffic at a light it cannot see. A one-way
 * lone piece may keep its way under a town's side street.
 */
static bool PiecesBarRoadLights(TileIndex tile)
{
	if (IsRoadHalfPieceSceneTile(tile)) {
		const std::optional<RoadLightArms> arms = GetRoadLightArms(tile);
		return !arms.has_value() || !ArmsHavePosts(tile, *arms);
	}
	return HasUnstockRoadHalfPieces(tile) || (HasRoadHalfPieces(tile) && GetRoadHalfPieceWay(tile).Any());
}

/**
 * Whether a tile can hold lights: a plain road with 3 or 4 arms, road and tram bits together, whose road surface is
 * flat, or a straight one, flat or straight up a slope, which takes a zebra.
 */
bool CanHaveRoadLights(TileIndex tile)
{
	if (!IsNormalRoadTile(tile) || PiecesBarRoadLights(tile)) return false;
	const RoadBits arms = GetAllRoadBits(tile);
	if (arms.Count() < 3 && !IsZebraBits(arms)) return false;
	Slope slope = GetTileSlope(tile);
	ApplyFoundationToSlope(GetRoadFoundation(slope, arms), slope);
	if (slope == SLOPE_FLAT) return true;
	if (!IsZebraBits(arms) || !IsInclinedSlope(slope)) return false;
	return DiagDirToAxis(GetInclinedSlopeDirection(slope)) == (arms == ROAD_X ? Axis::X : Axis::Y);
}

/** Whether a lit tile is a zebra crossing, a straight road, rather than a junction. */
bool IsZebraRoadBits(TileIndex tile)
{
	return IsZebraBits(GetAllRoadBits(tile));
}

static const LitTile *FindLitTile(TileIndex tile)
{
	auto it = std::ranges::lower_bound(_lit_rows, tile.base(), {}, &LitTile::key);
	if (it == _lit_rows.end() || it->key != tile.base()) return nullptr;
	return &*it;
}

/** The tiles other than lit tile @p tile its arms hold on, the held stretches of a junction scene's piece arms (GetRoadLightArms), INVALID_TILE for none. */
static std::array<TileIndex, 8> SceneHoldTiles(TileIndex tile)
{
	std::array<TileIndex, 8> holds;
	holds.fill(INVALID_TILE);
	const std::optional<RoadLightArms> arms = GetRoadLightArms(tile);
	if (!arms.has_value()) return holds;
	uint count = 0;
	for (const RoadLightArm &arm : *arms) {
		if (arm.hold == INVALID_TILE || HeldAtEdge(arm)) continue;
		if (arm.hold != tile) holds[count++] = arm.hold;
		if (arm.before != INVALID_TILE) holds[count++] = arm.before;
	}
	return holds;
}

/** Marks for the walk zones a tile whose light went up or down, and the tiles its arms hold on, whose crosswalks it reads. */
static void MarkLitWalkTiles(TileIndex tile)
{
	if (!_walk_zone_marking) return;
	MarkWalkTile(tile);
	if (BoxPartner(tile) != INVALID_TILE) MarkWalkTile(BoxPartner(tile));
	for (TileIndex hold : SceneHoldTiles(tile)) {
		if (hold != INVALID_TILE) MarkWalkTile(hold);
	}
}

/**
 * Redraws a tile whose light went up or down, and the junctions beside it, whose crosswalk on the shared edge it can
 * take or give back. A zebra up a slope sits higher than its own dirty rect reaches below.
 */
static void MarkLitTileDirty(TileIndex tile)
{
	MarkTileDirtyByTile(tile);
	MarkMotorwayPeelsDirty(tile);
	if (BoxPartner(tile) != INVALID_TILE) MarkTileDirtyByTile(BoxPartner(tile));
	for (TileIndex hold : SceneHoldTiles(tile)) {
		if (hold != INVALID_TILE) MarkTileDirtyByTile(hold);
	}
	for (DiagDirection side : ARMS) {
		const TileIndex next = TileBeside(tile, side);
		if (next != INVALID_TILE && JunctionCrosswalkArms(next).Any(DiagDirToRoadBits(ReverseDiagDir(side)))) MarkTileDirtyByTile(next);
	}
}

bool IsRoadLightTile(TileIndex tile)
{
	if (_road_lights.empty()) return false;
	return FindLitTile(tile) != nullptr && CanHaveRoadLights(tile);
}

/**
 * The junction scene one of whose arms holds on @p tile, as the tile across its joint or beyond its piece, or the tile
 * before that its stop line lies on, else INVALID_TILE.
 * @param lit_only Whether only a scene that holds lights counts.
 * @param[out] on_before Set when @p tile is the tile before the arm's hold tile.
 * @param ignore A scene tile that does not count.
 */
static TileIndex SceneHeldOn(TileIndex tile, bool lit_only, bool *on_before = nullptr, TileIndex ignore = INVALID_TILE)
{
	auto held_by = [&](TileIndex scene, DiagDirection side, bool before) {
		if (scene == INVALID_TILE || scene == ignore || !IsRoadHalfPieceSceneTile(scene)) return false;
		/* By the lights map, not the walk index, so a build check can count a light it has not built yet. */
		if (lit_only && (!_road_lights.contains(LightKeyTile(scene)) || !CanHaveRoadLights(scene))) return false;
		const std::optional<LitArm> arm = LitArmAt(scene, side);
		if (!arm.has_value()) return false;
		const RoadLightArm held = MapArm(arm->arm);
		return (before ? held.before : held.hold) == tile;
	};
	for (DiagDirection side : ARMS) {
		const TileIndex scene = TileBeside(tile, side);
		if (held_by(scene, ReverseDiagDir(side), false)) return LightKeyTile(scene);
		const std::optional<RoadLightArm> on = SceneArmAcross(tile, side);
		if (!on.has_value() || on->hold == INVALID_TILE) continue;
		const TileIndex far_scene = TileBeside(on->hold, on->edge);
		if (!held_by(far_scene, ReverseDiagDir(on->edge), true)) continue;
		if (on_before != nullptr) *on_before = true;
		return LightKeyTile(far_scene);
	}
	return INVALID_TILE;
}

/** The light whose stop line a vehicle meets at the edge of @p tile driving in heading @p enterdir: the tile's own, unless it is a junction scene whose arm holds on the tile it comes from (SceneHoldLine). */
std::optional<RoadLightStop> RoadLightStopAt(TileIndex tile, DiagDirection enterdir)
{
	if (_road_lights.empty() || !IsRoadLightTile(tile)) return std::nullopt;
	const std::optional<LitArm> arm = LitArmAt(tile, ReverseDiagDir(enterdir));
	if (!arm.has_value()) return std::nullopt;
	if (arm->arm.hold != INVALID_TILE && (arm->arm.hold != tile || arm->arm.on_box)) return std::nullopt;
	return RoadLightStop{arm->lit, ReverseDiagDir(arm->slot), enterdir};
}

TileIndex RoadLightStopTile(const RoadLightStop &stop)
{
	const std::optional<RoadLightArms> box_arms = BoxPartner(stop.lit) != INVALID_TILE ? GetRoadLightArms(stop.lit) : std::nullopt;
	if (!box_arms.has_value()) return stop.lit;
	const TileIndex box = (*box_arms)[to_underlying(ReverseDiagDir(stop.slot))].box;
	return box != INVALID_TILE ? box : stop.lit;
}

/** Whether front @p v driving into @p tile heading @p enterdir meets a stop line at its edge showing red (RoadLightShowsRed). */
bool RoadLightRedAt(const RoadVehicle *v, TileIndex tile, DiagDirection enterdir)
{
	const std::optional<RoadLightStop> stop = RoadLightStopFor(v, tile, enterdir);
	return stop.has_value() && RoadLightShowsRed(stop->lit, stop->slot);
}

/** The middle of a tile's edge @p edge, in units from its north corner. */
static std::pair<int, int> EdgeMidpoint(DiagDirection edge)
{
	switch (edge) {
		case DiagDirection::NE: return {0, 8};
		case DiagDirection::SW: return {16, 8};
		case DiagDirection::NW: return {8, 0};
		default: return {8, 16};
	}
}

/** The way a vehicle faces driving toward edge @p near of its tile from @p far_edge, along an axis or a piece's chord. */
static Direction HoldFacing(DiagDirection near, DiagDirection far_edge, bool piece)
{
	if (!piece) return DiagDirToDir(near);
	const auto [near_x, near_y] = EdgeMidpoint(near);
	const auto [far_x, far_y] = EdgeMidpoint(far_edge);
	if (near_x < far_x) return near_y < far_y ? Direction::N : Direction::E;
	return near_y > far_y ? Direction::S : Direction::W;
}

/**
 * Hundredths of a unit a drawn front reaches ahead of its point by facing, for a model whose set carries no peeps_reach
 * badge: the longest of our sets before they carried one.
 */
static constexpr DirectionIndexArray<int> UNBADGED_FRONT_REACH{566, 400, 602, 550, 566, 550, 602, 400};

/** Gap a queued vehicle keeps to the one ahead, in units, counted on top of each vehicle's length. */
static constexpr int EXIT_GAP = 2;
/** The models of one road or tram type: the engines whose powered road types hold it. */
struct RoadTypeModels {
	int room = 0; ///< Units the longest of them needs between two lights, as ExitNeed counts it.
	std::array<int, to_underlying(RoadStopType::End)> stop_length{}; ///< Units the longest of them that loads at each stop kind is long, by the cargo it can carry.
	std::vector<DirectionIndexArray<int>> reaches; ///< Each distinct drawn reach by facing among them, so an arm of the type takes its gap from them (SceneLineGap).
};
/** The models of each road and tram type, filled by BuildRoadTypeRooms. */
static std::array<RoadTypeModels, ROADTYPE_END> _road_type_models{};
/** The most any road or tram type needs, which bounds the room walk. */
static int _longest_room = 0;

/** Hundredths of a unit each model's drawn front reaches by facing, by engine, from its badge; all 0 for none. */
static std::vector<DirectionIndexArray<int>> _front_reaches;
/** The longest reach of any model by facing, which shapes the arms, so every model's line fits its held stretch. */
static DirectionIndexArray<int> _longest_front_reach = UNBADGED_FRONT_REACH;
/** The shortest reach of any model by facing, so an arm checks every model's line against its turn zone. */
static DirectionIndexArray<int> _shortest_front_reach = UNBADGED_FRONT_REACH;
/** Each distinct reach by facing of the loaded models, so an arm finds the gap that fits every one (SceneLineGap). */
static std::vector<DirectionIndexArray<int>> _model_front_reaches{UNBADGED_FRONT_REACH};

static const DirectionIndexArray<int> &DrawnFrontReach(EngineID engine);

/** Fill the room each road and tram type needs between two lights and its models' reaches, once engines know their road types. */
void BuildRoadTypeRooms()
{
	DropRoadLightArmsCache();
	_road_type_models.fill({});
	_longest_room = 0;
	for (const Engine *e : Engine::IterateType(VehicleType::Road)) {
		if (!e->info.climates.Test(_settings_game.game_creation.landscape)) continue;
		const RoadEngineLength length = GetRoadEngineLength(e->index);
		const int need = static_cast<int>(length.total) + EXIT_GAP + (length.articulated ? TILE_SIZE / 2 : 0);
		const RoadTypes drives_on = GetRoadTypeInfo(e->VehInfo<RoadVehicleInfo>().roadtype)->powered_roadtypes;
		const DirectionIndexArray<int> &reach = DrawnFrontReach(e->index);
		bool passengers = false;
		bool freight = false;
		for (CargoType cargo : GetUnionOfArticulatedRefitMasks(e->index, true)) {
			(IsCargoInClass(cargo, CargoClass::Passengers) ? passengers : freight) = true;
		}
		for (RoadType rt : drives_on.IterateSetBits()) {
			if (rt >= ROADTYPE_END) continue;
			RoadTypeModels &models = _road_type_models[rt];
			models.room = std::max(models.room, need);
			int &bus = models.stop_length[to_underlying(RoadStopType::Bus)];
			int &lorry = models.stop_length[to_underlying(RoadStopType::Truck)];
			if (passengers) bus = std::max<int>(bus, length.total);
			if (freight) lorry = std::max<int>(lorry, length.total);
			if (std::ranges::find(models.reaches, reach) == models.reaches.end()) models.reaches.push_back(reach);
			_longest_room = std::max(_longest_room, need);
		}
	}
}

/** The reaches a set's peeps_reach/<N>/<NE>/.../<NW> badge gives @p e, in hundredths of a unit, or none. */
static std::optional<DirectionIndexArray<int>> BadgeFrontReach(const Engine *e)
{
	static constexpr std::string_view PREFIX = "peeps_reach/";
	for (BadgeID index : e->badges) {
		const Badge *badge = GetBadge(index);
		if (badge == nullptr || !badge->label.starts_with(PREFIX)) continue;
		std::string_view rest = std::string_view(badge->label).substr(PREFIX.size());
		DirectionIndexArray<int> reach{};
		bool read = true;
		for (Direction dir : DIRECTIONS_ALL.IterateSetBits()) {
			const size_t slash = rest.find('/');
			reach[dir] = BadgeLabelFigure<int>(rest.substr(0, slash), {}).value_or(0);
			read &= reach[dir] > 0;
			rest = slash == std::string_view::npos ? std::string_view{} : rest.substr(slash + 1);
			if (slash == std::string_view::npos && dir != Direction::NW) read = false;
		}
		if (read && rest.empty()) return reach;
	}
	return std::nullopt;
}

void BuildRoadVehFrontReaches()
{
	DropRoadLightArmsCache();
	_front_reaches.clear();
	_longest_front_reach = UNBADGED_FRONT_REACH;
	_shortest_front_reach.fill(INT_MAX);
	_model_front_reaches.clear();
	for (const Engine *e : Engine::IterateType(VehicleType::Road)) {
		const std::optional<DirectionIndexArray<int>> reach = BadgeFrontReach(e);
		const DirectionIndexArray<int> &drawn = reach.has_value() ? *reach : UNBADGED_FRONT_REACH;
		if (std::ranges::find(_model_front_reaches, drawn) == _model_front_reaches.end()) _model_front_reaches.push_back(drawn);
		for (Direction dir : DIRECTIONS_ALL.IterateSetBits()) _shortest_front_reach[dir] = std::min(_shortest_front_reach[dir], drawn[dir]);
		if (!reach.has_value()) continue;
		if (_front_reaches.size() <= e->index.base()) _front_reaches.resize(e->index.base() + 1);
		_front_reaches[e->index.base()] = *reach;
		for (Direction dir : DIRECTIONS_ALL.IterateSetBits()) _longest_front_reach[dir] = std::max(_longest_front_reach[dir], (*reach)[dir]);
	}
}

/** Hundredths of a unit model @p engine's drawn front reaches by facing, from its set's badge, else UNBADGED_FRONT_REACH. */
static const DirectionIndexArray<int> &DrawnFrontReach(EngineID engine)
{
	if (engine.base() < _front_reaches.size() && _front_reaches[engine.base()][Direction::N] != 0) return _front_reaches[engine.base()];
	return UNBADGED_FRONT_REACH;
}

/**
 * Hundredths of a unit model @p engine's drawn front reaches ahead of its point facing @p facing, from its set's badge,
 * which tools/roadset/front_reach.py measures from the art every client loads (docs/road-lights-code.md).
 */
static int FrontReach(EngineID engine, Direction facing)
{
	return DrawnFrontReach(engine)[facing];
}

/**
 * Hundredths of a unit from zebra @p tile's far edge for vehicles coming in by its edge @p side back to its stripes' near
 * bar: the middle 3 units on a plain zebra, 5.625 to 8.625 units from the mixed tile past the bend (StraightBeyond).
 */
static int ZebraNearBar(TileIndex tile, DiagDirection side)
{
	const DiagDirection bent = BentStraightCrosswalkArm(tile);
	if (bent == DiagDirection::Invalid) return 950;
	return bent == side ? 1038 : 863;
}

/** Hundredths the paint of tools/roadset's plain straight crosswalk starts inside its 3-unit band. */
static constexpr int STRIPE_INSET = 26;
/** Hundredths the paint of a bent straight crosswalk, past a mixed tile's bend, starts inside its band. */
static constexpr int BENT_STRIPE_INSET = 15;
/** Hundredths inside J a V's far piece arm holds at most: deeper, its held fronts stop a step short or jam the V. */
static constexpr int V_FAR_PIECE_DEPTH = 231;
/** Hundredths a V's piece crosswalk starts inside its band on a piece drawn up the screen, by its bars' pixel phase. */
static constexpr int UPRIGHT_V_INSET = 17;

/** The piece of @p tile with an end at its edge @p edge, else INVALID_TRACK. */
static Track PieceAtEdge(TileIndex tile, DiagDirection edge)
{
	for (Track track : SetTrackBitIterator(GetRoadHalfPieces(tile))) {
		const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER];
		if (edges[0] == edge || edges[1] == edge) return track;
	}
	return INVALID_TRACK;
}

/**
 * Hundredths a lane driving from edge @p far to edge @p near meets crosswalk paint before its band's edge: every
 * ground sprite lands half a unit toward x's low end of the tile tools/roadset draws it on (DESIGN.md Diagonal roads).
 */
static int PaintShiftUnits(DiagDirection near, DiagDirection far, bool piece)
{
	const int run = EdgeMidpoint(near).first - EdgeMidpoint(far).first;
	return 50 * run * 100 / (piece ? 1131 : 1600);
}

/**
 * Hundredths from V tile @p lit's edge @p side, whose far arm crosswalk a straight hold meets askew, to the paint in the
 * lane traffic drives in toward it, measured from the sprites: 0 where that lane never meets it.
 */
static int VStraightLaneBar(TileIndex lit, DiagDirection side)
{
	/* By heading, then by the V's piece there (upper, lower, left, right): the right-hand lane's, the left-hand lane's. */
	static constexpr std::array<std::array<std::array<int, 2>, 4>, 4> LANE_PAINT{{
		{{{0, 0}, {-252, 0}, {-452, -52}, {0, 0}}},
		{{{-402, -2}, {0, 0}, {-126, 0}, {0, 0}}},
		{{{48, -352}, {0, 0}, {0, 0}, {0, -152}}},
		{{{0, 0}, {0, -102}, {0, 0}, {-26, -426}}},
	}};
	const Track track = PieceAtEdge(lit, side);
	if (track == INVALID_TRACK) return 0;
	const bool right = _settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right;
	return LANE_PAINT[to_underlying(ReverseDiagDir(side))][track - TRACK_UPPER][right ? 0 : 1];
}

/**
 * Hundredths of a unit from lit junction scene @p lit's edge @p side, along its arm's road over hold tile @p hold, to where
 * the held lane meets the crosswalk's paint (DESIGN.md Diagonal roads): its band's near edge (PieceCrosswalkSpot plus 3)
 * less the art's inset, plus the half unit every ground sprite is drawn off by (PaintShiftUnits). The bands lie across a
 * mixed tile's joint 7.5 in on a straight and 7.36 on a piece, along a V's right angle 9, beyond a mixed tile's piece 4.96
 * on a piece, 8.63 past the bend on a plain straight (HoldsBentStraightCrosswalk), else none, held 5 in. A V's far arm
 * crosswalk lies on J itself, 2.31 in on a piece, askew to a straight (VStraightLaneBar). A junction's own crosswalk holds
 * where its paint meets the lane, from 0.76 on J to 0.24 before it, and a piece's bar is never deeper than that 2.31.
 */
static int SceneBarUnits(TileIndex lit, DiagDirection side, TileIndex hold)
{
	const DiagDirection near = ReverseDiagDir(side);
	const Track track = IsRoadHalfPieceTile(hold) ? PieceAtEdge(hold, near) : INVALID_TRACK;
	const bool piece = track != INVALID_TRACK;
	const DiagDirection far = piece ? ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER][ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER][0] == near ? 1 : 0] : side;
	const int shift = PaintShiftUnits(near, far, piece);
	if (hold == lit && IsZebraRoadBits(lit)) {
		const int band = ZebraNearBar(lit, side);
		return band - (band == 950 ? STRIPE_INSET : BENT_STRIPE_INSET) + shift;
	}
	/* The paint lies on J, so the lane meets it along J's straight however the hold tile runs. */
	if (ArmBarAtEdge(lit, side)) return PaintShiftUnits(near, side, false) - STRIPE_INSET;
	const DiagDirection joint = GetRoadHalfPieceJoint(lit);
	if (IsRoadHalfPieceMixedTile(lit)) {
		if (side == joint) return (piece ? 736 : 750 - STRIPE_INSET) + shift;
		if (piece) return 496 + shift;
		if (HoldsBentStraightCrosswalk(hold, near)) return 863 - BENT_STRIPE_INSET + shift;
		return 500;
	}
	if (!piece) return side == joint ? 900 + shift : std::clamp(VStraightLaneBar(lit, side), -SCENE_LINE_MARGIN, 0);
	if (side == joint) return 900 - (track == TRACK_LEFT || track == TRACK_RIGHT ? UPRIGHT_V_INSET : 0) + shift;
	/* The far arm's paint lies on J's piece, which may meet the hold's at a right angle. */
	const Track j_track = PieceAtEdge(lit, side);
	if (j_track == INVALID_TRACK) return -V_FAR_PIECE_DEPTH;
	const DiagDirection (&j_edges)[2] = ROAD_HALF_PIECE_EDGES[j_track - TRACK_UPPER];
	const int j_shift = PaintShiftUnits(j_edges[j_edges[0] == side ? 1 : 0], side, true);
	const int j_inset = j_track == TRACK_LEFT || j_track == TRACK_RIGHT ? UPRIGHT_V_INSET : 0;
	return std::max(-V_FAR_PIECE_DEPTH, -V_FAR_PIECE_DEPTH - j_inset + j_shift);
}

/**
 * Where a front whose drawn reach facing each way @p reach gives stands on @p line, @p gap past that reach short of the
 * bar, measured along the drawn lane over the hold tile and the tile before: where it and up to a step behind face the
 * road drawn under them (DESIGN.md Diagonal roads) and a step short of the stretch's end, else std::nullopt.
 */
template <typename Reach>
static std::optional<int> SceneLineSpot(const SceneHoldLine &line, Reach reach, int gap)
{
	int at = line.bar + reach(HoldFacing(line.stop.heading, line.far_edge, line.piece)) + gap;
	const bool has_before = line.before != INVALID_TILE;
	/* A front up to a step behind may stand on the tile before in the lane that leaves the hold tile nearest. */
	if (at + SceneDriveStep(line.piece) > line.hold_end) {
		if (!has_before) return std::nullopt;
		at = std::max(at, line.bar + reach(HoldFacing(ReverseDiagDir(line.far_edge), line.before_far_edge, line.before_piece)) + gap);
	}
	if (SceneLineTurned(line, at)) return std::nullopt;
	if (has_before && at + SceneDriveStep(line.before_piece) > ArmRoadLength(line.piece) + ArmRoadLength(line.before_piece)) return std::nullopt;
	return at;
}

/** The stop line on @p line of a front whose drawn reach facing each way @p reach gives (SceneLineFor). */
template <typename Reach>
static int SceneLineWith(const SceneHoldLine &line, Reach reach)
{
	const std::optional<int> spot = SceneLineSpot(line, reach, line.gap);
	if (spot.has_value()) return *spot;
	if (line.before == INVALID_TILE) return ArmRoadLength(line.piece) + SCENE_LINE_MARGIN;
	const int on_before = line.bar + reach(HoldFacing(ReverseDiagDir(line.far_edge), line.before_far_edge, line.before_piece)) + line.gap;
	return std::max(on_before, line.hold_far + SCENE_LINE_MARGIN);
}

/**
 * Each distinct drawn reach of the models that can drive @p line's held stretch, by the road and tram types of its hold
 * tile and tile before (BuildRoadTypeRooms), so a road arm never waits as far back as a tram needs. Where no engine
 * drives those types, every loaded model's.
 */
static std::vector<DirectionIndexArray<int>> SceneLineModelReaches(const SceneHoldLine &line)
{
	std::vector<DirectionIndexArray<int>> reaches;
	for (TileIndex tile : {line.hold, line.before}) {
		if (tile == INVALID_TILE || !MayHaveRoad(tile)) continue;
		for (RoadTramType rtt : {RoadTramType::Road, RoadTramType::Tram}) {
			const RoadType rt = GetRoadType(tile, rtt);
			if (rt == INVALID_ROADTYPE) continue;
			for (const DirectionIndexArray<int> &reach : _road_type_models[rt].reaches) {
				if (std::ranges::find(reaches, reach) == reaches.end()) reaches.push_back(reach);
			}
		}
	}
	return reaches.empty() ? _model_front_reaches : reaches;
}

/** Hundredths of a unit SceneLineGap steps its gap by, a tenth of a unit. */
static constexpr int SCENE_GAP_STEP = 10;

/**
 * The gap every front on @p line stands short of the bar past its drawn reach, so each loaded model waits the same
 * distance before it (DESIGN.md Diagonal roads): the least from the margin up at which every model's line has a spot
 * (SceneLineSpot) in both lanes, else the margin.
 */
static int SceneLineGap(const SceneHoldLine &line, const std::vector<DirectionIndexArray<int>> &model_reaches)
{
	const int stretch = ArmRoadLength(line.piece) + (line.before != INVALID_TILE ? ArmRoadLength(line.before_piece) : 0);
	int gap = SCENE_LINE_MARGIN;
	/* Each model pushes the gap on to its own next spot until every model has one at the same gap. */
	for (bool moved = true; moved;) {
		moved = false;
		for (const DirectionIndexArray<int> &reach : model_reaches) {
			const auto model_reach = [&reach](Direction facing) { return reach[facing]; };
			while (gap < stretch && !SceneLineSpot(line, model_reach, gap).has_value()) {
				gap += SCENE_GAP_STEP;
				moved = true;
			}
			if (gap >= stretch) return SCENE_LINE_MARGIN;
		}
	}
	return gap;
}

/** Hundredths of a unit along the road per bit of SceneHoldLine::turned. */
static constexpr int SCENE_TURN_BUCKET = 50;
/** Bits of SceneHoldLine::turned, which span a stretch of two straights. */
static constexpr int SCENE_TURN_BUCKETS = 64;

/**
 * The parts of @p line's held stretch where a front faces off the road drawn under it, still turning in from before
 * the stretch, a bit per SCENE_TURN_BUCKET from the lit tile's edge (DESIGN.md Diagonal roads). A front turning round
 * on the hold tile is left out: the turn asks the light first (SceneTurnAsk), so the line stays at the bar. A front on
 * a piece facing along its chord is not turning, whatever the arm's axis. With no tile before, the parts past a lane's
 * last point on the hold tile count too, where the front would stand off the stretch.
 * @param line The arm's line, its turn zone not read yet.
 * @param[out] hold_end Where the lane that leaves the hold tile nearest has its last point there.
 * @param[out] hold_far The same for the lane that leaves it farthest.
 * @return The bits.
 */
static uint64_t SceneTurnedUnits(const SceneHoldLine &line, int &hold_end, int &hold_far)
{
	const DiagDirection in = ReverseDiagDir(line.far_edge);
	const Direction lane = HoldFacing(line.stop.heading, line.far_edge, line.piece);
	const bool has_before = line.before != INVALID_TILE;
	std::array<RoadLanePoint, 64> points;
	uint count = 0;
	const DiagDirection before_in = has_before ? ReverseDiagDir(line.before_far_edge) : in;
	const Direction before_lane = has_before ? HoldFacing(in, line.before_far_edge, line.before_piece) : lane;
	const Direction way_in = has_before ? before_lane : DiagDirToDir(in);
	/* Whatever comes before the walked tiles may hand a front on up to 90 degrees askew, a bend's jump keeping it so. */
	const std::array<Direction, 5> entries{way_in, ChangeDir(way_in, DirDiff::Left45), ChangeDir(way_in, DirDiff::Right45), ChangeDir(way_in, DirDiff::Left90), ChangeDir(way_in, DirDiff::Right90)};
	uint64_t turned = 0;
	const auto mark = [&turned](int units) { turned |= uint64_t{1} << std::clamp(units / SCENE_TURN_BUCKET, 0, SCENE_TURN_BUCKETS - 1); };
	hold_end = INT_MAX;
	hold_far = INT_MIN;
	/* A front may hold in its overtaking lane, which can cross the joint elsewhere and turn in later. */
	for (const uint8_t overtaking : {uint8_t{0}, static_cast<uint8_t>(RVSB_DRIVE_SIDE)}) {
		int lane_end = INT_MIN;
		for (const Direction entry : entries) {
			std::optional<std::pair<int, int>> last;
			Direction facing = entry;
			if (has_before) {
				facing = WalkRoadLane(line.before, before_in, in, facing, last, points, count, overtaking);
				for (uint i = 0; i < count; i++) {
					if (points[i].facing != before_lane) mark(UnitsFromScene(line, line.before, points[i].x, points[i].y));
				}
			}
			WalkRoadLane(line.hold, in, line.stop.heading, facing, last, points, count, overtaking);
			for (uint i = 0; i < count; i++) {
				const int units = UnitsAlongTile(line.stop.heading, line.far_edge, line.piece, points[i].x, points[i].y);
				lane_end = std::max(lane_end, units);
				if (points[i].facing != lane) mark(units);
			}
		}
		hold_end = std::min(hold_end, lane_end);
		hold_far = std::max(hold_far, lane_end);
	}
	if (has_before) return turned;
	for (int bucket = std::max(0, hold_end / SCENE_TURN_BUCKET + 1); bucket < SCENE_TURN_BUCKETS; bucket++) turned |= uint64_t{1} << bucket;
	return turned;
}

/** Whether a front held at @p at on @p line, or up to a drive step behind it, can stand there facing off the road drawn under it. */
static bool SceneLineTurned(const SceneHoldLine &line, int at)
{
	const bool on_before = line.before != INVALID_TILE && at + SceneDriveStep(line.piece) > line.hold_end;
	/* Behind a line between the lanes' ends, one lane still stands on the hold tile. */
	const bool straddles = on_before && at + SceneDriveStep(line.piece) <= line.hold_far;
	const int step = straddles ? std::max(SceneDriveStep(line.piece), SceneDriveStep(line.before_piece)) : SceneDriveStep(on_before ? line.before_piece : line.piece);
	const int last = std::min(SCENE_TURN_BUCKETS - 1, (at + step) / SCENE_TURN_BUCKET);
	for (int bucket = std::max(0, at / SCENE_TURN_BUCKET); bucket <= last; bucket++) {
		if (HasBit(line.turned, bucket)) return true;
	}
	return at + step >= SCENE_TURN_BUCKETS * SCENE_TURN_BUCKET;
}

/** The stop line of lit tile @p lit's arm @p side; with @p shaping, it reads the turn zone even where the arm has no tile before, to tell whether it needs one. */
static SceneHoldLine BuildSceneHoldLine(TileIndex lit, DiagDirection side, const RoadLightArm &arm, bool shaping)
{
	const int bar = SceneBarUnits(arm.box, arm.side, arm.hold);
	const bool before_piece = arm.before != INVALID_TILE && HasRoadHalfPieces(arm.before);
	const int hold_length = ArmRoadLength(HasRoadHalfPieces(arm.hold));
	SceneHoldLine line{{lit, ReverseDiagDir(side), ReverseDiagDir(arm.side)}, arm.hold, arm.edge, HasRoadHalfPieces(arm.hold), arm.before, arm.before_edge, before_piece, bar, 0, 0, hold_length, hold_length, SCENE_LINE_MARGIN};
	/* An arm with no tile before was shaped so every model's line clears the turn (ShorterLineTurned). */
	if (shaping || arm.before != INVALID_TILE) line.turned = SceneTurnedUnits(line, line.hold_end, line.hold_far);
	line.line = SceneLineWith(line, [](Direction facing) { return _longest_front_reach[facing]; });
	if (shaping) return line;
	const std::vector<DirectionIndexArray<int>> model_reaches = SceneLineModelReaches(line);
	line.gap = SceneLineGap(line, model_reaches);
	/* Room checks need the farthest line any model stops at. */
	line.line = 0;
	for (const DirectionIndexArray<int> &reach : model_reaches) {
		line.line = std::max(line.line, SceneLineWith(line, [&reach](Direction facing) { return reach[facing]; }));
	}
	return line;
}

/** BuildSceneHoldLine, from the arms cache where @p arm is the cached arm of @p lit at @p side. */
static SceneHoldLine MakeSceneHoldLine(TileIndex lit, DiagDirection side, const RoadLightArm &arm, bool shaping)
{
	if (shaping || _road_light_trials > 0) return BuildSceneHoldLine(lit, side, arm, shaping);
	const std::optional<RoadLightArms> arms = GetRoadLightArms(lit);
	const uint slot = to_underlying(side);
	if (!arms.has_value() || (*arms)[slot] != arm) return BuildSceneHoldLine(lit, side, arm, false);
	const uint32_t generation = _road_light_arms_generation;
	const auto it = _road_light_arms_cache.find(lit.base());
	if (it != _road_light_arms_cache.end() && HasBit(it->second.lines_built, slot)) {
		const SceneHoldLine cached = it->second.lines[slot];
		if (CheckRoadLightArmsCache() && BuildSceneHoldLine(lit, side, arm, false) != cached) {
			FatalError("Road light line cache out of date at {}x{}", TileX(lit), TileY(lit));
		}
		return cached;
	}
	const SceneHoldLine built = BuildSceneHoldLine(lit, side, arm, false);
	if (generation != _road_light_arms_generation) return built;
	const auto at = _road_light_arms_cache.find(lit.base());
	if (at == _road_light_arms_cache.end()) return built;
	at->second.lines[slot] = built;
	SetBit(at->second.lines_built, slot);
	return built;
}

/** Whether a model shorter than the longest has its line on @p line's hold tile where a front stands still turning. */
static bool ShorterLineTurned(const SceneHoldLine &line)
{
	const Direction facing = HoldFacing(line.stop.heading, line.far_edge, line.piece);
	const int shortest = _shortest_front_reach[facing] == INT_MAX ? _longest_front_reach[facing] : _shortest_front_reach[facing];
	for (int at = line.bar + shortest + SCENE_LINE_MARGIN; at < line.line; at += SCENE_TURN_BUCKET) {
		if (SceneLineTurned(line, at)) return true;
	}
	return false;
}

int SceneLineFor(const SceneHoldLine &line, EngineID engine)
{
	return SceneLineWith(line, [engine](Direction facing) { return FrontReach(engine, facing); });
}

int SceneLineFor(const SceneHoldLine &line, const RoadVehicle *front)
{
	return SceneLineFor(line, front->First()->engine_type);
}

/** Whether the line of a front of @p engine on @p line lies on the tile before the hold tile past each lane's last point there, so the whole hold tile lies past it. */
static bool SceneLineOnBefore(const SceneHoldLine &line, EngineID engine)
{
	return line.before != INVALID_TILE && SceneLineFor(line, engine) > line.hold_far;
}

static bool SceneLineOnBefore(const SceneHoldLine &line, const RoadVehicle *front)
{
	return SceneLineOnBefore(line, front->First()->engine_type);
}

/** The stop line of lit tile @p lit's arm @p arm at slot @p side if @p tile lies on its held stretch. */
static std::optional<SceneHoldLine> SceneHoldLineOfLitArm(TileIndex lit, DiagDirection side, const RoadLightArm &arm, TileIndex tile)
{
	if (arm.hold == INVALID_TILE || HeldAtEdge(arm) || (arm.hold != tile && arm.before != tile)) return std::nullopt;
	return MakeSceneHoldLine(lit, side, arm);
}

/** The stop line of lit tile @p lit's arm @p side if @p tile lies on its held stretch. */
static std::optional<SceneHoldLine> SceneHoldLineOfArm(TileIndex lit, DiagDirection side, TileIndex tile)
{
	if (FindLitTile(lit) == nullptr || !CanHaveRoadLights(lit)) return std::nullopt;
	const RoadLightArm arm = (*GetRoadLightArms(lit))[to_underlying(side)];
	return SceneHoldLineOfLitArm(lit, side, arm, tile);
}

/** The stop line of the arm at edge @p side of junction tile @p scene, either tile of a two-tile box, if @p tile lies on its held stretch. */
static std::optional<SceneHoldLine> SceneHoldLineAt(TileIndex scene, DiagDirection side, TileIndex tile)
{
	if (FindLitTile(scene) == nullptr) return std::nullopt;
	const std::optional<LitArm> arm = LitArmAt(scene, side);
	if (!arm.has_value()) return std::nullopt;
	return SceneHoldLineOfLitArm(arm->lit, arm->slot, arm->arm, tile);
}

std::optional<SceneHoldLine> SceneHoldLineOn(TileIndex tile, DiagDirection exitdir)
{
	if (_road_lights.empty()) return std::nullopt;
	/* A zebra's arm holds on the zebra itself (ZebraArm). */
	if (IsRoadLightTile(tile) && IsZebraRoadBits(tile)) return SceneHoldLineAt(tile, ReverseDiagDir(exitdir), tile);
	const TileIndex next = TileBeside(tile, exitdir);
	if (next == INVALID_TILE) return std::nullopt;
	if (FindLitTile(next) != nullptr) return SceneHoldLineAt(next, ReverseDiagDir(exitdir), tile);
	/* On the tile before a hold tile, whose road leads on to the scene. */
	const std::optional<RoadLightArm> on = SceneArmAcross(tile, exitdir);
	if (!on.has_value() || on->hold == INVALID_TILE) return std::nullopt;
	const TileIndex lit = TileBeside(on->hold, on->edge);
	if (lit == INVALID_TILE) return std::nullopt;
	return SceneHoldLineAt(lit, ReverseDiagDir(on->edge), tile);
}

/** The stop line of the scene arm @p stop names, if @p tile lies on its held stretch. */
static std::optional<SceneHoldLine> SceneHoldLineOfStop(const RoadLightStop &stop, TileIndex tile)
{
	return SceneHoldLineOfArm(stop.lit, ReverseDiagDir(stop.slot), tile);
}

/** Hundredths of a unit from a tile's edge @p near along its road, a straight or a lone piece leaving by @p far_edge, to its point @p x, @p y. */
static int UnitsAlongTile(DiagDirection near, DiagDirection far_edge, bool piece, int x, int y)
{
	const int lx = x & (TILE_SIZE - 1);
	const int ly = y & (TILE_SIZE - 1);
	if (!piece) {
		switch (near) {
			case DiagDirection::NE: return lx * 100;
			case DiagDirection::SW: return (static_cast<int>(TILE_SIZE) - lx) * 100;
			case DiagDirection::NW: return ly * 100;
			default: return (static_cast<int>(TILE_SIZE) - ly) * 100;
		}
	}
	const auto [near_x, near_y] = EdgeMidpoint(near);
	const auto [far_x, far_y] = EdgeMidpoint(far_edge);
	/* Along the chord, which runs at 45 degrees, so the sum of its steps counts root 2 times the distance. */
	const int along = (far_x - near_x) / 8 * (lx - near_x) + (far_y - near_y) / 8 * (ly - near_y);
	return along * 7071 / 100;
}

std::optional<int> DriveThroughStopLine(EngineID engine, TileIndex tile, DiagDirection heading)
{
	const TileIndex next = TileBeside(tile, heading);
	if (next == INVALID_TILE || !IsNormalRoadTile(next)) return std::nullopt;
	if (IsRoadLightTile(next)) {
		const std::optional<SceneHoldLine> line = SceneHoldLineOn(tile, heading);
		if (line.has_value()) return SceneLineFor(*line, engine);
	}
	const DiagDirection back = ReverseDiagDir(heading);
	if (!JunctionCrosswalkArms(next).Any(DiagDirToRoadBits(back))) return std::nullopt;
	return SceneBarUnits(next, back, tile) + FrontReach(engine, DiagDirToDir(heading)) + SCENE_LINE_MARGIN;
}

std::optional<int> DriveThroughStopLine(const RoadVehicle *front, TileIndex tile, DiagDirection heading)
{
	return DriveThroughStopLine(front->First()->engine_type, tile, heading);
}

int UnitsToTileEdge(DiagDirection edge, int x, int y)
{
	return UnitsAlongTile(edge, ReverseDiagDir(edge), false, x, y);
}

int UnitsToRoadEdge(TileIndex tile, DiagDirection edge, int x, int y)
{
	const Track track = IsRoadHalfPieceTile(tile) ? PieceAtEdge(tile, edge) : INVALID_TRACK;
	if (track == INVALID_TRACK) return UnitsToTileEdge(edge, x, y);
	const auto &ends = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER];
	return UnitsAlongTile(edge, ends[0] == edge ? ends[1] : ends[0], true, x, y);
}

/** Hundredths of a unit from @p line's lit tile edge along its held stretch to the point @p x, @p y on @p tile of it. */
static int UnitsFromScene(const SceneHoldLine &line, TileIndex tile, int x, int y)
{
	if (tile != line.before) return UnitsAlongTile(line.stop.heading, line.far_edge, line.piece, x, y);
	return ArmRoadLength(line.piece) + UnitsAlongTile(ReverseDiagDir(line.far_edge), line.before_far_edge, line.before_piece, x, y);
}

/** Hundredths of a unit from @p line's lit tile edge to the far end of @p tile on its held stretch. */
static int UnitsToFarEnd(const SceneHoldLine &line, TileIndex tile)
{
	const int hold_length = ArmRoadLength(line.piece);
	return tile == line.before ? hold_length + ArmRoadLength(line.before_piece) : hold_length;
}

std::optional<RoadLightStop> SceneHoldLineCrossed(TileIndex tile, DiagDirection exitdir, const RoadVehicle *front, std::optional<std::pair<int, int>> from, int to_x, int to_y)
{
	const std::optional<SceneHoldLine> line = SceneHoldLineOn(tile, exitdir);
	if (!line.has_value()) return std::nullopt;
	/* Past a line on the tile before lies the whole hold tile, though a lane's first point there can sit behind its edge: ask once, on entering. */
	if (tile == line->hold && SceneLineOnBefore(*line, front)) return from.has_value() ? std::nullopt : std::optional<RoadLightStop>(line->stop);
	const int stop = SceneLineFor(*line, front);
	/* Coming from the tile before, the front was last at its point there, else at this tile's far end. */
	int from_units = UnitsToFarEnd(*line, tile);
	if (from.has_value()) {
		from_units = UnitsFromScene(*line, tile, from->first, from->second);
	} else if (tile == line->hold && front->tile == line->before) {
		from_units = UnitsFromScene(*line, line->before, front->x_pos, front->y_pos);
	}
	if (from_units < stop) return std::nullopt;
	if (UnitsFromScene(*line, tile, to_x, to_y) >= stop) return std::nullopt;
	return line->stop;
}

/** Whether @p front comes onto @p line's hold tile already past the line: one on the tile before, or a piece lane leaving the tile before past a line other lanes meet on the hold tile. */
static bool EntersHoldPastLine(const SceneHoldLine &line, const RoadVehicle *front)
{
	if (SceneLineOnBefore(line, front)) return true;
	return front->tile == line.before && UnitsFromScene(line, line.before, front->x_pos, front->y_pos) < SceneLineFor(line, front);
}

bool SceneLineLetInCarriesOn(TileIndex tile, DiagDirection exitdir, const RoadVehicle *front)
{
	const std::optional<SceneHoldLine> line = SceneHoldLineOn(tile, exitdir);
	return line.has_value() && tile == line->hold && EntersHoldPastLine(*line, front);
}

std::optional<SceneHoldLine> RedSceneHoldLineOn(TileIndex tile, DiagDirection exitdir, const RoadVehicle *front)
{
	const std::optional<SceneHoldLine> line = SceneHoldLineOn(tile, exitdir);
	if (!line.has_value() || !RoadLightShowsRed(line->stop.lit, line->stop.slot)) return std::nullopt;
	if (tile == line->hold && EntersHoldPastLine(*line, front)) return std::nullopt;
	return line;
}

Direction SceneLineLaneFacing(const SceneHoldLine &line, TileIndex tile)
{
	if (tile == line.before) return HoldFacing(ReverseDiagDir(line.far_edge), line.before_far_edge, line.before_piece);
	return HoldFacing(line.stop.heading, line.far_edge, line.piece);
}

bool PointPastSceneHoldLine(const SceneHoldLine &line, EngineID engine, TileIndex tile, int x, int y)
{
	if (tile == line.hold && SceneLineOnBefore(line, engine)) return true;
	return UnitsFromScene(line, tile, x, y) < SceneLineFor(line, engine);
}

bool PointPastSceneHoldLine(const SceneHoldLine &line, const RoadVehicle *front, TileIndex tile, int x, int y)
{
	return PointPastSceneHoldLine(line, front->First()->engine_type, tile, x, y);
}

/** Whether vehicle part @p u on @p line's held stretch stands past its vehicle's stop line, where the crosswalk and the junction lie. */
static bool PastSceneHoldLine(const RoadVehicle *u, const SceneHoldLine &line)
{
	return PointPastSceneHoldLine(line, u, u->tile, u->x_pos, u->y_pos);
}

/** The tiles of @p line's held stretch, the second INVALID_TILE where the line lies on the hold tile. */
static std::array<TileIndex, 2> StretchTiles(const SceneHoldLine &line)
{
	return {line.hold, line.before};
}

static bool OnStretch(const SceneHoldLine &line, TileIndex tile)
{
	return tile == line.hold || tile == line.before;
}

/** Whether part @p u on @p line's held stretch drives along trackdir @p td toward the scene. */
static bool HeadsIn(const RoadVehicle *u, const SceneHoldLine &line, Trackdir td)
{
	if (IsReversingRoadTrackdir(td)) return false;
	const DiagDirection heading = u->tile == line.before ? ReverseDiagDir(line.far_edge) : line.stop.heading;
	return TrackdirToExitdir(td) == heading;
}

/** A junction scene's stop lines on the tiles beside it, one across each piece arm (GetRoadLightArms). */
struct SceneHoldLines {
	std::array<SceneHoldLine, 4> lines{};
	uint count = 0;
	const SceneHoldLine *begin() const { return lines.data(); }
	const SceneHoldLine *end() const { return lines.data() + count; }
};

/** The stop lines of lit junction scene @p tile's arms @p arms that hold on the tiles beside it. */
static SceneHoldLines SceneHoldLinesOf(TileIndex tile, const RoadLightArms &arms)
{
	SceneHoldLines lines;
	for (DiagDirection side : ARMS) {
		const RoadLightArm &arm = arms[to_underlying(side)];
		if (arm.hold != INVALID_TILE && !HeldAtEdge(arm)) lines.lines[lines.count++] = MakeSceneHoldLine(tile, side, arm);
	}
	return lines;
}

/**
 * Whether front @p front stands past @p line heading in though no light let it past, as when the scene formed or lit
 * around it: it waits at the scene's edge (RoadLightStopFor), outside the light's tile like a vehicle at a stop line.
 */
static bool WaitsAtSceneEdge(const RoadVehicle *front, const SceneHoldLine &line)
{
	if (!OnStretch(line, front->tile) || HasBit(front->rvflags, RVF_SCENE_LINE_LET_IN)) return false;
	const std::optional<Trackdir> td = PartTrackdir(front);
	return td.has_value() && (IsReversingRoadTrackdir(*td) || HeadsIn(front, line, *td)) && PastSceneHoldLine(front, line);
}

/**
 * Whether a vehicle heading in past @p line on its hold tile, other than @p v, waits at J's edge (@p edge_waiter) or
 * stands there let in, so one let in behind it would stop on the crosswalk.
 */
static bool StandsPastSceneHoldLine(const RoadVehicle *v, const SceneHoldLine &line, bool edge_waiter)
{
	for (TileIndex on : StretchTiles(line)) {
		if (on == INVALID_TILE) continue;
		for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(on)) {
			const RoadVehicle *front = u->First();
			if (front == v) continue;
			const bool waits = WaitsAtSceneEdge(front, line);
			if (waits != edge_waiter || (!waits && front->cur_speed != 0)) continue;
			const std::optional<Trackdir> td = PartTrackdir(u);
			if (td.has_value() && HeadsIn(u, line, *td) && PastSceneHoldLine(u, line)) return true;
		}
	}
	return false;
}

/** Whether front @p v asking at a scene's line on tile @p entered would stop behind one past it (StandsPastSceneHoldLine). */
static bool StandsBehindAtLine(const RoadVehicle *v, const RoadLightStop &stop, TileIndex entered, bool edge_waiter)
{
	const std::optional<SceneHoldLine> line = SceneHoldLineOfStop(stop, entered);
	return line.has_value() && !WaitsAtSceneEdge(v, *line) && StandsPastSceneHoldLine(v, *line, edge_waiter);
}

/** Whether front @p v asking at the scene arm @p stop names waits at its lit tile's edge past its line (WaitsAtSceneEdge). */
static bool WaitsAtEdgeOf(const RoadVehicle *v, const RoadLightStop &stop)
{
	const std::optional<SceneHoldLine> line = SceneHoldLineOfStop(stop, v->tile);
	return line.has_value() && WaitsAtSceneEdge(v, *line);
}

/** Whether road vehicle part @p u off tram track, behind its front turned back by @p line and heading out, turns or heads in. */
static bool BehindTurnedFront(const RoadVehicle *u, const SceneHoldLine &line)
{
	const RoadVehicle *front = u->First();
	const std::optional<Trackdir> front_td = PartTrackdir(front);
	const std::optional<Trackdir> td = PartTrackdir(u);
	if (front == u || !front_td.has_value() || !td.has_value() || IsReversingRoadTrackdir(*front_td)) return false;
	if (RoadTypeIsTram(front->roadtype) || HasRoadTypeTram(u->tile) || !HeadsIn(front, line, ReverseTrackdir(*front_td))) return false;
	return HeadsIn(u, line, IsReversingRoadTrackdir(*td) ? static_cast<Trackdir>(*td - 6) : *td);
}

/**
 * Whether part @p u on @p line's held stretch stands past the stop line, of a front a light let past it, heading in
 * behind one gone on, or still in the turn of a front turned back there.
 */
static bool InsidePastSceneHoldLine(const RoadVehicle *u, const SceneHoldLine &line)
{
	const RoadVehicle *front = u->First();
	/* Its turn holds its way from its start, as the front's did. */
	if (HasBit(front->rvflags, RVF_SCENE_TURN_LET_IN) && BehindTurnedFront(u, line)) return true;
	if (OnStretch(line, front->tile)) {
		/* Another light's arm can hold the other way on the same tile, and a front it let in heads away from this one. */
		const std::optional<Trackdir> front_td = PartTrackdir(front);
		if (!HasBit(front->rvflags, RVF_SCENE_LINE_LET_IN) || !front_td.has_value()) return false;
		/* A let-in turn holds its way from its start, as a fresh light can let one in short of the line. */
		if (IsReversingRoadTrackdir(*front_td)) return true;
		return PastSceneHoldLine(u, line) && HeadsIn(front, line, *front_td);
	}
	if (!PastSceneHoldLine(u, line)) return false;
	/* A front gone on drove in; one gone back turned before the light let it in, so only tail parts still heading in count. */
	const std::optional<Trackdir> td = PartTrackdir(u);
	return td.has_value() && HeadsIn(u, line, *td);
}

/** The stop line front @p v meets driving into @p tile heading @p enterdir: RoadLightStopAt's, or the scene's edge where it waits (WaitsAtSceneEdge). */
std::optional<RoadLightStop> RoadLightStopFor(const RoadVehicle *v, TileIndex tile, DiagDirection enterdir)
{
	const std::optional<RoadLightStop> stop = RoadLightStopAt(tile, enterdir);
	if (stop.has_value() || HasBit(v->rvflags, RVF_SCENE_LINE_LET_IN)) return stop;
	/* Anywhere on the arm's held stretch, so a front past a line on the tile before brakes for this edge too. */
	const std::optional<SceneHoldLine> line = SceneHoldLineAt(tile, ReverseDiagDir(enterdir), v->tile);
	if (!line.has_value()) return std::nullopt;
	/* A zebra holds on itself, so a front short of its line drives on to stand at it there (ZebraArm). */
	if (line->hold == tile && !PastSceneHoldLine(v, *line)) return std::nullopt;
	return line->stop;
}

/**
 * Whether part @p u drives a turn back on @p line's stretch that its front was granted as one sweeping only that arm
 * (RVF_SCENE_TURN_LET_IN): turning from heading in by that line, or heading in while its front plans, drives or has
 * driven that turn. On tram track it sweeps the trams' lane.
 */
static bool DrivesEdgeTurn(const RoadVehicle *u, const SceneHoldLine &line)
{
	const RoadVehicle *front = u->First();
	if (!HasBit(front->rvflags, RVF_SCENE_TURN_LET_IN) || RoadTypeIsTram(front->roadtype) || HasRoadTypeTram(u->tile)) return false;
	const std::optional<Trackdir> td = PartTrackdir(u);
	if (!td.has_value()) return false;
	if (IsReversingRoadTrackdir(*td)) return HeadsIn(u, line, static_cast<Trackdir>(*td - 6));
	if (!HeadsIn(u, line, *td)) return false;
	const std::optional<Trackdir> front_td = PartTrackdir(front);
	if (!front_td.has_value()) return false;
	if (!OnStretch(line, front->tile)) return BehindTurnedFront(u, line);
	if (IsReversingRoadTrackdir(*front_td)) return HeadsIn(front, line, static_cast<Trackdir>(*front_td - 6));
	if (HeadsIn(front, line, *front_td)) return PlansSceneTurn(front, front->tile);
	/* A front heading back out has driven the turn its parts still drive. */
	return front != u && HeadsIn(front, line, ReverseTrackdir(*front_td));
}

/** Whether part @p u on @p line's held stretch drives into the lit tile past the stop line, so the light let it in. */
static bool LetInOnHold(const RoadVehicle *u, const SceneHoldLine &line)
{
	const std::optional<Trackdir> td = PartTrackdir(u);
	if (!td.has_value() || !InsidePastSceneHoldLine(u, line)) return false;
	/* A turn past the line asked first (SceneTurnAsk in roadveh_cmd.cpp), and holds its way until it heads back out. */
	return IsReversingRoadTrackdir(*td) || HeadsIn(u, line, *td);
}

/** What YAPF adds for entering @p tile through its lights, 0 for an unlit tile. */
int RoadLightPenalty(TileIndex tile)
{
	if (!IsRoadLightTile(tile)) return 0;
	return IsZebraRoadBits(tile) ? ROAD_ZEBRA_PENALTY : ROAD_LIGHT_PENALTY;
}

/**
 * Rebuilds the walk index, the check and press lists from the lights after any light came or went, and wakes every
 * light, so the set awake never depends on what happened before a load.
 */
void RebuildRoadLightIndex()
{
	DropRoadLightArmsCache();
	_lit_rows.clear();
	_lit_columns.clear();
	_awake_lights.clear();
	for (auto &checks : _lit_checks) checks.clear();
	for (auto &wakes : _press_wakes) wakes.clear();
	for (auto &wakes : _timed_wakes) wakes.clear();
	for (auto &[tile, light] : _road_lights) {
		const TileIndex partner = light.box_side == DiagDirection::Invalid ? INVALID_TILE : TileBeside(tile, light.box_side);
		for (TileIndex on : {tile, partner}) {
			if (on == INVALID_TILE) continue;
			_lit_rows.push_back({on.base(), on, &light, tile});
			_lit_columns.push_back({TileX(on) * Map::SizeY() + TileY(on), on, &light, tile});
		}
		_lit_checks[tile.base() % SHAPE_CHECK_TICKS].push_back(tile);
		light.awake = true;
		_awake_lights.push_back({tile, &light});
		for (uint word = 0; word < light.presses.size(); word++) {
			for (uint64_t bits = light.presses[word]; bits != 0; bits &= bits - 1) {
				_press_wakes[word * 64 + std::countr_zero(bits)].push_back({tile, &light});
			}
		}
	}
	std::ranges::sort(_lit_rows, {}, &LitTile::key);
	std::ranges::sort(_lit_columns, {}, &LitTile::key);
}

static void WakeRoadLight(TileIndex tile, RoadLight &light)
{
	if (light.awake) return;
	light.awake = true;
	_awake_lights.push_back({tile, &light});
}

/** Feeds a light change to the state checksum, at once outside the tick step and at its end inside it. */
static void DigestLightChange(uint64_t change)
{
	if (_in_light_tick) {
		_tick_digest ^= change;
	} else {
		UpdateStateChecksum(change);
	}
}

static uint64_t LightFingerprint(TileIndex tile, const RoadLight &light)
{
	const uint64_t flags = (static_cast<uint64_t>(tile.base()) << 32) | (to_underlying(light.phase) << 8) | (to_underlying(light.hold) << 4) | (light.press_pending ? 1 : 0);
	return flags ^ std::rotl(light.phase_end, 7) ^ std::rotl(light.hold_start, 19) ^ std::rotl(light.last_walk_end, 31) ^ std::rotl(light.first_press, 43);
}

/**
 * Whether two movements through a lit tile cross or merge. Two from one arm follow its lane in, so they never cross,
 * whatever their exits. A turn back at an arm's edge crosses the moves out by that arm and any whose way out is not
 * known. A U-turn on the tile, also read for a front whose way out is not known, crosses every other arm's. Each
 * arm's edge holds its lane in and its lane out, in that order round the tile for traffic on the right, so two other
 * paths cross when their ends interleave round it.
 */
static bool MovesConflict(const RoadLightMove &a, const RoadLightMove &b)
{
	if (a.in == b.in) return false;
	if (a.edge_turn || b.edge_turn) {
		const RoadLightMove &turn = a.edge_turn ? a : b;
		const RoadLightMove &other = a.edge_turn ? b : a;
		return !other.edge_turn && (other.in == other.out || other.out == turn.in);
	}
	if (a.in == a.out || b.in == b.out) return true;
	if (a.out == b.out) return true;
	const bool right = _settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right;
	auto pos_in = [right](DiagDirection d) { return 2 * to_underlying(d) + (right ? 0 : 1); };
	auto pos_out = [right](DiagDirection d) { return 2 * to_underlying(d) + (right ? 1 : 0); };
	const int from = pos_in(a.in);
	const int to = pos_out(a.out);
	auto between = [from, to](int p) { return ((p - from + 8) % 8) < ((to - from + 8) % 8); };
	return between(pos_in(b.in)) != between(pos_out(b.out));
}

std::optional<Trackdir> PartTrackdir(const RoadVehicle *u)
{
	if (u->vehstatus.Test(VehState::Crashed)) return std::nullopt;
	if (u->state <= RVSB_TRACKDIR_MASK) return static_cast<Trackdir>(u->state);
	if (IsInsideMM(u->state, RVSB_IN_DT_ROAD_STOP, RVSB_IN_DT_ROAD_STOP_END)) return static_cast<Trackdir>(u->state & RVSB_ROAD_STOP_TRACKDIR_MASK);
	return std::nullopt;
}

/** Tiles a tram stub beside a lit tile spans at most. */
static constexpr uint TRAM_STUB_TILES = 2;

/**
 * The tiles of the tram stub beside lit tile @p tile by @p way, INVALID_TILE past its end, or all INVALID_TILE for none:
 * straight track on plain road with no side road from the lit tile that ends within TRAM_STUB_TILES, where a tram loops
 * and comes back across the arm's line while its tail is still in the lanes out (DESIGN.md Diagonal roads).
 */
static std::array<TileIndex, TRAM_STUB_TILES> TramStubTiles(TileIndex tile, DiagDirection way)
{
	std::array<TileIndex, TRAM_STUB_TILES> stub;
	stub.fill(INVALID_TILE);
	const RoadBits back = DiagDirToRoadBits(ReverseDiagDir(way));
	const RoadBits straight = back | DiagDirToRoadBits(way);
	TileIndex on = tile;
	for (uint i = 0; i < TRAM_STUB_TILES; i++) {
		on = TileBeside(on, way);
		if (on == INVALID_TILE || !IsNormalRoadTile(on) || GetAllRoadBits(on).Count() > 2) break;
		const RoadBits track = GetRoadBits(on, RoadTramType::Tram);
		stub[i] = on;
		if (track == back) return stub;
		if (track != straight) break;
	}
	stub.fill(INVALID_TILE);
	return stub;
}

bool IsTramStubBeside(TileIndex tile, DiagDirection way)
{
	return TramStubTiles(tile, way)[0] != INVALID_TILE;
}

static bool TramBoundForStub(TileIndex tile, DiagDirection way, const RoadVehicle *except);
static bool IsWaiting(const RoadLight &light, uint arm, ScaledTickCounter now);

bool TramTurnsIntoLane(const RoadVehicle *v, TileIndex tile, DiagDirection exitdir)
{
	for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(tile)) {
		if (u->First() == v->First() || !RoadTypeIsTram(u->roadtype)) continue;
		const std::optional<Trackdir> td = PartTrackdir(u);
		if (td.has_value() && IsReversingRoadTrackdir(*td) && TrackdirEntryArm(*td) == exitdir) return true;
	}
	/* A stub beside a lit tile takes nobody from its far side while a tram is bound there, as the loop sweeps both lanes. */
	TileIndex lit = tile;
	for (uint i = 0; i < TRAM_STUB_TILES; i++) {
		lit = TileBeside(lit, exitdir);
		if (lit == INVALID_TILE) return false;
		if (!IsRoadLightTile(lit)) continue;
		const std::array<TileIndex, TRAM_STUB_TILES> stub = TramStubTiles(lit, ReverseDiagDir(exitdir));
		const bool far_end = stub[i] == tile && (i + 1 == TRAM_STUB_TILES || stub[i + 1] == INVALID_TILE);
		return far_end && TramBoundForStub(lit, ReverseDiagDir(exitdir), v->First());
	}
	return false;
}

DiagDirection TrackdirEntryArm(Trackdir td)
{
	if (IsReversingRoadTrackdir(td)) {
		/* TRACKDIR_RVREV_NE turns a vehicle heading north-east, which then leaves by the south-west edge. */
		const DiagDirection heading = static_cast<DiagDirection>((td & 7) - 6 + ((td & 8) != 0 ? 2 : 0));
		return ReverseDiagDir(heading);
	}
	return TrackdirToExitdir(ReverseTrackdir(td));
}

static DiagDirection TrackdirExitArm(Trackdir td)
{
	return IsReversingRoadTrackdir(td) ? TrackdirEntryArm(td) : TrackdirToExitdir(td);
}

/**
 * Whether @p u stands parked in lit tile @p tile: the tail of a long vehicle loading at a stop past it, or a vehicle
 * blocked by a queue ahead, such as one the backstop let in. The light lets crossing traffic drive through it, as
 * unlit traffic does, since it would otherwise hold the junction shut until the queue moves.
 */
static bool IsParkedInside(const RoadVehicle *u, TileIndex tile)
{
	const RoadVehicle *front = u->First();
	if (front->tile != tile && front->current_order.IsType(OT_LOADING)) return true;
	return front->cur_speed == 0 && front->blocked_ctr >= RoadBlockedRetries(STUCK_INSIDE_TICKS);
}

/**
 * The slot part @p u leaves two-tile box @p arms by, driving onto box tile @p on heading @p heading, or along trackdir
 * @p td there: the one way on, else the way a part ahead or the front's path cache takes, across the joint too.
 * @return The slot, or @p fallback where the way is not known.
 */
static DiagDirection BoxWayOut(const RoadVehicle *u, const RoadLightArms &arms, TileIndex on, DiagDirection heading, std::optional<Trackdir> td, DiagDirection fallback)
{
	const RoadVehicle *front = u->First();
	const RoadVehPathCache *cache = front->cached_path.get();
	/* Across the joint, parts still on the first box tile are behind the way out. */
	TileIndex passed = INVALID_TILE;
	for (int step = 0; step < 2; step++) {
		if (!td.has_value()) {
			const TrackStatus ts = GetTileTrackStatus(on, TransportType::Road, ((u->roadtype + 1) << 8) | to_underlying(GetRoadTramType(u->roadtype)));
			const TrackdirBits ways = ts.trackdirs & DiagdirReachesTrackdirs(heading);
			if (HasExactlyOneBit(ways)) td = FindFirstTrackdir(ways);
			for (const RoadVehicle *ahead = u->Previous(); !td.has_value() && ahead != nullptr; ahead = ahead->Previous()) {
				if (ahead->tile == u->tile || ahead->tile == passed) continue;
				if (ahead->tile != on) {
					/* The parts ahead already left the box, so the nearest one off it shows the way out. One past the
					 * box's other tile went out there, across the joint. */
					const TileIndex partner = BoxPartner(on);
					const bool across = partner != INVALID_TILE && partner != passed && DistanceManhattan(on, ahead->tile) == 2 && DistanceManhattan(partner, ahead->tile) == 1;
					const DiagDirection joint = across ? GetRoadHalfPieceJoint(on) : DiagDirection::Invalid;
					for (DiagDirection out : ARMS) {
						if (TileBeside(on, out) != ahead->tile && out != joint) continue;
						const std::optional<DiagDirection> slot = SlotOf(arms, on, out);
						if (slot.has_value()) return *slot;
						for (Trackdir way : SetTrackdirBitIterator(ways)) {
							if (TrackdirExitArm(way) == out) td = way;
						}
					}
					break;
				}
				const std::optional<Trackdir> ahead_td = PartTrackdir(ahead);
				if (ahead_td.has_value() && HasBit(ways, *ahead_td)) td = ahead_td;
				break;
			}
			for (uint8_t i = 0; !td.has_value() && cache != nullptr && i < cache->size(); i++) {
				const uint8_t index = (cache->start + i) & RV_PATH_CACHE_SEGMENT_MASK;
				if (cache->tile[index] == on && HasBit(ways, cache->td[index])) td = cache->td[index];
			}
			if (!td.has_value()) return fallback;
		}
		const DiagDirection exit = TrackdirExitArm(*td);
		const std::optional<DiagDirection> slot = SlotOf(arms, on, exit);
		if (slot.has_value()) return *slot;
		if (IsReversingRoadTrackdir(*td)) return fallback;
		passed = on;
		on = TileBeside(on, exit);
		heading = exit;
		td.reset();
	}
	return fallback;
}

/** The box arms of lit tile @p tile when it keys a two-tile box, else std::nullopt. */
static std::optional<RoadLightArms> BoxArmsOf(TileIndex tile)
{
	if (BoxPartner(tile) == INVALID_TILE) return std::nullopt;
	return GetRoadLightArms(tile);
}

/**
 * The arm part @p u heading into lit tile @p tile by arm @p in, from a tile the arm holds on, leaves by: the way the parts
 * ahead of it past @p line's held stretch drive, else the way through the tile the front's path cache holds, else its
 * own arm, a move that crosses every other.
 */
static DiagDirection SceneMoveOut(const RoadVehicle *u, TileIndex tile, DiagDirection in, const SceneHoldLine *line = nullptr)
{
	const RoadVehicle *front = u->First();
	/* A front short of J that plans a turn asked as a U-turn, though J may have one way on. */
	if (front->tile != tile && (line == nullptr || OnStretch(*line, front->tile)) && PlansSceneTurn(front, front->tile)) return in;
	const std::optional<RoadLightArms> box_arms = BoxArmsOf(tile);
	if (box_arms.has_value()) {
		const RoadLightArm &arm = (*box_arms)[to_underlying(in)];
		return BoxWayOut(u, *box_arms, arm.box, ReverseDiagDir(arm.side), std::nullopt, in);
	}
	const TrackStatus ts = GetTileTrackStatus(tile, TransportType::Road, ((u->roadtype + 1) << 8) | to_underlying(GetRoadTramType(u->roadtype)));
	const TrackdirBits ways = ts.trackdirs & DiagdirReachesTrackdirs(ReverseDiagDir(in));
	if (HasExactlyOneBit(ways)) return TrackdirToExitdir(FindFirstTrackdir(ways));
	/* The front popped its pick on going in, so a long vehicle's tail reads the way its parts ahead took. */
	for (const RoadVehicle *ahead = u->Previous(); ahead != nullptr; ahead = ahead->Previous()) {
		if (ahead->tile == u->tile || (line != nullptr && OnStretch(*line, ahead->tile))) continue;
		if (ahead->tile == tile) {
			const std::optional<Trackdir> td = PartTrackdir(ahead);
			return td.has_value() ? TrackdirExitArm(*td) : in;
		}
		for (DiagDirection out : ARMS) {
			if (TileBeside(tile, out) == ahead->tile) return out;
		}
		return in;
	}
	/* Kept on entering the tile though a road changed since (LockScenePlan in roadveh_cmd.cpp). */
	const RoadVehPathCache *cache = front->cached_path.get();
	if (cache == nullptr) return in;
	/* A front let in on the tile before may still hold its way over the hold tile ahead of the one through the scene. */
	for (uint8_t i = 0; i < cache->size(); i++) {
		const uint8_t index = (cache->start + i) & RV_PATH_CACHE_SEGMENT_MASK;
		if (cache->tile[index] == tile) return HasBit(ways, cache->td[index]) ? TrackdirToExitdir(cache->td[index]) : in;
		if (line == nullptr || !OnStretch(*line, cache->tile[index])) return in;
	}
	return in;
}

/**
 * Adds the movements of part @p u on tile @p box of two-tile box @p arms along @p td. One that came over the joint
 * comes in by the slot its front was let in by, else by either of the other tile's arms.
 */
static void BoxPartMoves(const RoadVehicle *u, const RoadLightArms &arms, TileIndex box, Trackdir td, std::vector<RoadLightMove> &moves)
{
	const DiagDirection entry = TrackdirEntryArm(td);
	const std::optional<DiagDirection> own_in = SlotOf(arms, box, entry);
	const DiagDirection heading = TrackdirToExitdir(td);
	auto add = [&](DiagDirection in) {
		moves.push_back({in, BoxWayOut(u, arms, box, heading, td, in), u->First()->index});
	};
	if (own_in.has_value()) return add(*own_in);
	const std::optional<DiagDirection> front_in = GetRoadVehBoxInSlot(u->First()->rvflags);
	if (front_in.has_value() && arms[to_underlying(*front_in)].box != box && arms[to_underlying(*front_in)].box != INVALID_TILE) return add(*front_in);
	for (DiagDirection slot : ARMS) {
		const RoadLightArm &arm = arms[to_underlying(slot)];
		if (arm.box != box && arm.box != INVALID_TILE) add(slot);
	}
}

/** Tiles past a lit tile its exit room check looks along. */
static constexpr int EXIT_LOOKAHEAD_TILES = 3;

/**
 * Whether part @p u on a zebra with arms @p arms heads on by an arm held on the zebra itself (ZebraArm), so only past
 * that arm's stop line is it inside, as on a junction scene's hold tile.
 */
static bool HeldByZebraLine(const RoadVehicle *u, const std::optional<RoadLightArms> &arms)
{
	if (!arms.has_value()) return false;
	const std::optional<Trackdir> td = PartTrackdir(u);
	if (!td.has_value() || IsReversingRoadTrackdir(*td)) return false;
	const RoadLightArm &arm = (*arms)[to_underlying(ReverseDiagDir(TrackdirToExitdir(*td)))];
	return arm.on_box && arm.hold == u->tile;
}

/** The arm slot of the tile @p beside, next to the lit tile @p tile or its box partner @p other, if it lies next to one. */
static std::optional<DiagDirection> SlotBeside(TileIndex tile, TileIndex other, const std::optional<RoadLightArms> &arms, TileIndex beside)
{
	for (TileIndex box : {tile, other}) {
		if (box == INVALID_TILE) continue;
		for (DiagDirection side : ARMS) {
			if (TileBeside(box, side) != beside) continue;
			if (other == INVALID_TILE) return side;
			if (arms.has_value()) return SlotOf(*arms, box, side);
		}
	}
	return std::nullopt;
}

/**
 * Adds to @p moves the vehicles whose front drove through lit tile @p tile (box partner @p other) while a part behind
 * still heads in from a tile beside it. A long vehicle clipping J's corner on a piece lane can have no part on J for a
 * few ticks between its front leaving and its tail coming in. Its way out is the arm the nearest part ahead stands on.
 */
static void AddMovesThroughBehindFront(TileIndex tile, TileIndex other, const std::optional<RoadLightArms> &arms, std::vector<RoadLightMove> &moves, std::span<const VehicleID> skip)
{
	for (TileIndex box : {tile, other}) {
		if (box == INVALID_TILE) continue;
		for (DiagDirection side : ARMS) {
			const TileIndex beside = TileBeside(box, side);
			if (beside == INVALID_TILE || beside == tile || beside == other) continue;
			const std::optional<DiagDirection> in = other == INVALID_TILE ? std::optional{side} : (arms.has_value() ? SlotOf(*arms, box, side) : std::nullopt);
			if (!in.has_value()) continue;
			for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(beside)) {
				const RoadVehicle *front = u->First();
				if (u == front || front->tile == beside || std::ranges::find(skip, front->index) != skip.end() || IsParkedInside(u, box)) continue;
				const std::optional<Trackdir> td = PartTrackdir(u);
				if (!td.has_value() || IsReversingRoadTrackdir(*td) || TrackdirToExitdir(*td) != ReverseDiagDir(side)) continue;
				const RoadVehicle *ahead = nullptr;
				for (const RoadVehicle *p = front; p != u; p = p->Next()) {
					if (p->tile != beside) ahead = p;
				}
				/* One with a part inside is counted there. A front that turned back short of J leads its parts back, never through J. */
				if (ahead == nullptr || ahead->tile == tile || ahead->tile == other || ahead->tile == TileBeside(beside, side)) continue;
				const std::optional<DiagDirection> out = SlotBeside(tile, other, arms, ahead->tile);
				/* Further on, its way out is not known, and reads as a U-turn crossing every move. */
				moves.push_back({*in, out.value_or(*in), front->index});
			}
		}
	}
}

/**
 * Fills @p moves with the movements of the vehicles on a lit tile, except @p skip and parked ones. On a junction scene,
 * vehicles heading in on a tile an arm holds on are inside too.
 */
static void TileMovesInside(TileIndex tile, const std::optional<RoadLightArms> &arms, std::vector<RoadLightMove> &moves, std::span<const VehicleID> skip = {})
{
	moves.clear();
	const TileIndex other = BoxPartner(tile);
	for (TileIndex box : {tile, other}) {
		if (box == INVALID_TILE) continue;
		for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(box)) {
			if (std::ranges::find(skip, u->First()->index) != skip.end() || IsParkedInside(u, box) || HeldByZebraLine(u, arms)) continue;
			const std::optional<Trackdir> td = PartTrackdir(u);
			if (!td.has_value()) continue;
			if (other == INVALID_TILE) {
				moves.push_back({TrackdirEntryArm(*td), TrackdirExitArm(*td), u->First()->index, IsReversingRoadTrackdir(*td)});
				continue;
			}
			if (!arms.has_value()) continue;
			const size_t first_move = moves.size();
			BoxPartMoves(u, *arms, box, *td, moves);
			for (size_t i = first_move; i < moves.size(); i++) moves[i].turning = IsReversingRoadTrackdir(*td);
		}
	}
	AddMovesThroughBehindFront(tile, other, arms, moves, skip);
	if (!arms.has_value()) return;
	for (const SceneHoldLine &line : SceneHoldLinesOf(tile, *arms)) {
		const DiagDirection in = ReverseDiagDir(line.stop.slot);
		for (TileIndex on : StretchTiles(line)) {
			if (on == INVALID_TILE) continue;
			for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(on)) {
				if (std::ranges::find(skip, u->First()->index) != skip.end() || IsParkedInside(u, on) || !LetInOnHold(u, line)) continue;
				const std::optional<Trackdir> td = PartTrackdir(u);
				const bool turning = td.has_value() && IsReversingRoadTrackdir(*td);
				const bool edge_turn = DrivesEdgeTurn(u, line);
				moves.push_back({in, turning || edge_turn ? in : SceneMoveOut(u, tile, in, &line), u->First()->index, turning, edge_turn});
			}
		}
	}
	/* A vehicle takes one way through: a part whose way out is not known follows the parts from its arm that know it,
	 * when they agree, so the tile's vehicle order never picks the way. */
	for (RoadLightMove &unknown : moves) {
		if (unknown.in != unknown.out || unknown.turning || unknown.edge_turn) continue;
		std::optional<DiagDirection> way;
		bool agree = true;
		for (const RoadLightMove &known : moves) {
			if (known.by != unknown.by || known.in != unknown.in || known.in == known.out) continue;
			if (way.has_value() && *way != known.out) agree = false;
			way = known.out;
		}
		if (way.has_value() && agree) unknown.out = *way;
	}
}

/** Units part @p u takes in a queue: its length, and for a front the gap ahead and the spread an articulated vehicle's parts take on a piece tile, measured at 7 units on a semi. */
static int QueuedLength(const RoadVehicle *u)
{
	if (!u->IsFrontEngine()) return u->gcache.cached_veh_length;
	return u->gcache.cached_veh_length + EXIT_GAP + (u->Next() != nullptr ? TILE_SIZE / 2 : 0);
}

/** Units vehicle @p v needs ahead to stand clear of a light, as QueuedLength counts its parts. */
static int ExitNeed(const RoadVehicle *v)
{
	return v->gcache.cached_total_length - v->gcache.cached_veh_length + QueuedLength(v);
}

bool SceneTurnFits(const RoadVehicle *v, const SceneHoldLine &line)
{
	int stack = 0;
	for (TileIndex on : StretchTiles(line)) {
		/* Vehicles heading in on the tile before stand behind a turn on the hold tile. */
		if (on == INVALID_TILE || (on == line.before && v->tile == line.hold)) continue;
		for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(on)) {
			if (u->First() == v || HasBit(u->First()->rvflags, RVF_SCENE_LINE_LET_IN)) continue;
			const std::optional<Trackdir> td = PartTrackdir(u);
			/* A part still turning round joins the queue too. */
			if (!td.has_value() || (!IsReversingRoadTrackdir(*td) && !HeadsIn(u, line, *td))) continue;
			stack += QueuedLength(u);
		}
	}
	return UnitsToFarEnd(line, v->tile) - SceneLineFor(line, v) >= (stack + ExitNeed(v)) * 100;
}

/** The kind of tile a front on @p arm stands on, @p on_before for the tile before: stop, oneway, piece, zebra, bent or straight. */
static std::string_view ArmTileKind(const RoadLightArm &arm, bool on_before)
{
	const TileIndex tile = on_before ? arm.before : arm.hold;
	if (tile == INVALID_TILE) return "none";
	if (IsDriveThroughStopTile(tile)) return "stop";
	if (GetRoadCachedOneWayState(tile) != RCOWS_NORMAL) return "oneway";
	if (HasRoadHalfPieces(tile)) return "piece";
	if (!on_before && arm.on_box) return "zebra";
	if (!on_before && HoldsBentStraightCrosswalk(arm.hold, ReverseDiagDir(arm.side))) return "bent";
	return "straight";
}

std::vector<std::string> RoadLightArmGapLines()
{
	std::vector<std::string> lines;
	for (const auto &[key, gaps] : _road_light_stats.arm_model_bar_gaps) {
		const auto &[lit, slot, on_before, engine] = key;
		if (FindLitTile(lit) == nullptr || !CanHaveRoadLights(lit)) continue;
		const std::optional<RoadLightArms> arms = GetRoadLightArms(lit);
		if (!arms.has_value()) continue;
		const DiagDirection side = ReverseDiagDir(slot);
		const RoadLightArm &arm = (*arms)[to_underlying(side)];
		if (arm.hold == INVALID_TILE || HeldAtEdge(arm)) continue;
		const SceneHoldLine line = MakeSceneHoldLine(lit, side, arm, false);
		const RoadEngineLength length = GetRoadEngineLength(engine);
		lines.push_back(fmt::format("armgap,{}x{},slot,{},kind,{}{},bar,{},gap,{},engine,{},length,{},articulated,{},min,{},max,{},ticks,{}",
				TileX(lit), TileY(lit), to_underlying(slot), on_before ? "before-" : "", ArmTileKind(arm, on_before), line.bar, line.gap,
				engine.base(), length.total, length.articulated ? 1 : 0, std::get<0>(gaps), std::get<1>(gaps), std::get<2>(gaps)));
	}
	return lines;
}

std::vector<std::string> RoadLightArmFrameLines(TileIndex lit)
{
	std::vector<std::string> lines;
	if (FindLitTile(lit) == nullptr || !CanHaveRoadLights(lit)) return lines;
	const std::optional<RoadLightArms> arms = GetRoadLightArms(lit);
	if (!arms.has_value()) return lines;
	for (DiagDirection side : EnumRange(DiagDirection::End)) {
		const RoadLightArm &arm = (*arms)[to_underlying(side)];
		if (arm.hold == INVALID_TILE || HeldAtEdge(arm)) continue;
		const SceneHoldLine line = MakeSceneHoldLine(lit, side, arm, false);
		/* An arm with no tile before skips the zone (BuildSceneHoldLine), so walk it here to print it. */
		int hold_end = line.hold_end;
		int hold_far = line.hold_far;
		const uint64_t turned = SceneTurnedUnits(line, hold_end, hold_far);
		lines.push_back(fmt::format("armline,{}x{},side,{},hold,{}x{},kind,{},before,{}x{},kind,{},bar,{},line,{},gap,{},turned,{:016x},holdend,{}/{},lane,{}",
				TileX(lit), TileY(lit), to_underlying(side), TileX(arm.hold), TileY(arm.hold), ArmTileKind(arm, false),
				arm.before == INVALID_TILE ? 0 : TileX(arm.before), arm.before == INVALID_TILE ? 0 : TileY(arm.before), ArmTileKind(arm, true),
				line.bar, line.line, line.gap, turned, hold_end, hold_far, to_underlying(HoldFacing(line.stop.heading, line.far_edge, line.piece))));
		const DiagDirection in = ReverseDiagDir(line.far_edge);
		const DiagDirection before_in = line.before == INVALID_TILE ? in : ReverseDiagDir(line.before_far_edge);
		const Direction way_in = line.before == INVALID_TILE ? DiagDirToDir(in) : HoldFacing(in, line.before_far_edge, line.before_piece);
		for (const uint8_t overtaking : {uint8_t{0}, static_cast<uint8_t>(RVSB_DRIVE_SIDE)}) {
			std::array<RoadLanePoint, 64> points;
			uint count = 0;
			std::optional<std::pair<int, int>> last;
			Direction facing = way_in;
			std::string frames;
			if (line.before != INVALID_TILE) {
				facing = WalkRoadLane(line.before, before_in, in, facing, last, points, count, overtaking);
				const Direction lane = HoldFacing(in, line.before_far_edge, line.before_piece);
				for (uint i = 0; i < count; i++) {
					frames += fmt::format(" b{},{}:{}{}:{}", points[i].x, points[i].y, to_underlying(points[i].facing), points[i].facing != lane ? "*" : "", UnitsFromScene(line, line.before, points[i].x, points[i].y));
				}
			}
			WalkRoadLane(line.hold, in, line.stop.heading, facing, last, points, count, overtaking);
			const Direction lane = HoldFacing(line.stop.heading, line.far_edge, line.piece);
			for (uint i = 0; i < count; i++) {
				frames += fmt::format(" h{},{}:{}{}:{}", points[i].x, points[i].y, to_underlying(points[i].facing), points[i].facing != lane ? "*" : "", UnitsFromScene(line, line.hold, points[i].x, points[i].y));
			}
			lines.push_back(fmt::format("armframes,{}x{},side,{},overtaking,{},{}", TileX(lit), TileY(lit), to_underlying(side), overtaking != 0 ? 1 : 0, frames));
		}
	}
	return lines;
}

int RoadTypeRoom(RoadType rt)
{
	return _road_type_models[rt].room;
}

/** Units the longest vehicle that can drive @p tile needs between two lights, by its road and tram type (DESIGN.md Diagonal roads). */
static int TileRoomNeed(TileIndex tile)
{
	if (!MayHaveRoad(tile)) return 0;
	int need = 0;
	for (RoadTramType rtt : {RoadTramType::Road, RoadTramType::Tram}) {
		const RoadType rt = GetRoadType(tile, rtt);
		if (rt != INVALID_ROADTYPE) need = std::max(need, _road_type_models[rt].room);
	}
	return need;
}

/** The key of the light on @p tile by the lights map, @p extra counting as lit too, so a build check counts the light it builds; else INVALID_TILE. */
static TileIndex LitKeyByMap(TileIndex tile, TileIndex extra)
{
	if (!IsNormalRoadTile(tile) || !CanHaveRoadLights(tile)) return INVALID_TILE;
	const TileIndex key = LightKeyTile(tile);
	return key == extra || _road_lights.contains(key) ? key : INVALID_TILE;
}

/** The key of a light other than @p own, @p extra counted, within EXIT_LOOKAHEAD_TILES of road past unlit junction @p junction entered heading @p heading, else INVALID_TILE. */
static TileIndex LightPastJunction(TileIndex junction, DiagDirection heading, TileIndex own, TileIndex extra)
{
	RoadBits ways = GetAllRoadBits(junction);
	ways.Reset(DiagDirToRoadBits(ReverseDiagDir(heading)));
	for (DiagDirection way : ARMS) {
		if (!ways.Any(DiagDirToRoadBits(way))) continue;
		TileIndex end = junction;
		DiagDirection back = way;
		for (int step = 0; step < EXIT_LOOKAHEAD_TILES; step++) {
			const TileIndex next = TileBeside(end, back);
			if (next == INVALID_TILE) break;
			const TileIndex lit = LitKeyByMap(next, extra);
			const TileIndex scene = lit == INVALID_TILE ? SceneHeldOn(next, true) : INVALID_TILE;
			if (lit != INVALID_TILE && lit != own) return lit;
			if (scene != INVALID_TILE && scene != own) return scene;
			if (!IsNormalRoadTile(next) && !IsDriveThroughStopTile(next)) break;
			const std::optional<DiagDirection> onward = SingleWayOn(next, back);
			if (!onward.has_value()) break;
			end = next;
			back = *onward;
		}
	}
	return INVALID_TILE;
}

/** Frames the shortest way any road or tram type on @p tile drives over it, heading @p heading and leaving by @p way, as HasExitRoom counts room. */
static int TileWayFrames(TileIndex tile, DiagDirection heading, DiagDirection way)
{
	std::optional<int> frames;
	for (RoadTramType rtt : {RoadTramType::Road, RoadTramType::Tram}) {
		if (GetRoadType(tile, rtt) == INVALID_ROADTYPE) continue;
		const int type_frames = RoadWayFrames(rtt, tile, heading, way);
		frames = std::min(frames.value_or(type_frames), type_frames);
	}
	return frames.value_or(static_cast<int>(TILE_SIZE));
}

/** What ArmRoomError found: the error, the key of the light the room ran to, else INVALID_TILE, and the units it measured against the units needed. */
struct ArmRoom {
	StringID error = INVALID_STRING_ID;
	TileIndex light = INVALID_TILE;
	int units = 0;
	int need = 0;
};

/**
 * Why arm @p slot of lit tile @p tile leaves too little room before the next light behind it, else INVALID_STRING_ID
 * (DESIGN.md Diagonal roads). The room runs from the arm's stop line, as a front with the longest drawn reach stops at it,
 * back to the first tile of the other light, or to the near edge of an unlit junction or level crossing before it, which
 * no vehicle may wait on. It must fit the longest vehicle of every road and tram type on the way (TileRoomNeed).
 * @param tile The lit tile.
 * @param slot The arm's slot.
 * @param arm The arm, as RoomArm reads it.
 * @param extra A tile that counts as lit, the light a build checks, else INVALID_TILE.
 * @return The error, STR_ERROR_ROAD_LIGHTS_NO_ROOM or STR_ERROR_ROAD_LIGHTS_NEAR_LEVEL_CROSSING, the light found, and the room.
 */
static ArmRoom ArmRoomError(TileIndex tile, DiagDirection slot, const RoadLightArm &arm, TileIndex extra)
{
	if (_longest_room == 0 || arm.hold == INVALID_TILE) return {};
	TileIndex end = arm.box;
	DiagDirection back = arm.side;
	int units = 0;
	int need = 0;
	const auto found_room = [&](StringID error, TileIndex light) { return ArmRoom{error, light, units, need}; };
	if (!HeldAtEdge(arm)) {
		const SceneHoldLine line = MakeSceneHoldLine(tile, slot, arm);
		end = arm.before != INVALID_TILE ? arm.before : arm.hold;
		back = arm.before != INVALID_TILE ? arm.before_edge : arm.edge;
		units = std::max(0, UnitsToFarEnd(line, end) - line.line) / 100;
		need = TileRoomNeed(arm.hold);
		if (arm.before != INVALID_TILE) need = std::max(need, TileRoomNeed(arm.before));
	}
	/* A semi needs two plain tiles and a long tram three, so a few tiles more always find the room. The walk goes on as far
	 * as LightPastJunction looks, so a light whose way back runs through a junction is measured from its side too. */
	for (int step = 0; step < 2 * EXIT_LOOKAHEAD_TILES && (units < _longest_room || step < EXIT_LOOKAHEAD_TILES); step++) {
		const TileIndex next = TileBeside(end, back);
		if (next == INVALID_TILE) return {};
		const TileIndex lit = LitKeyByMap(next, extra);
		const TileIndex scene = lit == INVALID_TILE ? SceneHeldOn(next, true) : INVALID_TILE;
		const TileIndex found = lit != INVALID_TILE ? lit : scene;
		if (found == tile) return {};
		if (found != INVALID_TILE) return found_room(units < need ? STR_ERROR_ROAD_LIGHTS_NO_ROOM : INVALID_STRING_ID, found);
		if (IsLevelCrossingTile(next)) {
			need = std::max(need, TileRoomNeed(next));
			return found_room(units < need ? STR_ERROR_ROAD_LIGHTS_NEAR_LEVEL_CROSSING : INVALID_STRING_ID, INVALID_TILE);
		}
		if (!IsNormalRoadTile(next) && !IsDriveThroughStopTile(next)) return {};
		const std::optional<DiagDirection> onward = SingleWayOn(next, back);
		if (!onward.has_value()) {
			if (!IsNormalRoadTile(next) || GetAllRoadBits(next).Count() < 3) return {};
			/* The light past it is returned even with room here, so its own way back through the junction is measured too. */
			const TileIndex past = LightPastJunction(next, back, tile, extra);
			return found_room(past != INVALID_TILE && units < need ? STR_ERROR_ROAD_LIGHTS_NO_ROOM : INVALID_STRING_ID, past);
		}
		need = std::max(need, TileRoomNeed(next));
		units += TileWayFrames(next, ReverseDiagDir(*onward), ReverseDiagDir(back));
		end = next;
		back = *onward;
	}
	return {};
}

/** Arm @p arm as the room rule reads it: a zebra's from where its traffic stands on the zebra (ZebraArm), any other as MapArm reads it. */
static RoadLightArm RoomArm(const RoadLightArm &arm)
{
	return arm.on_box ? arm : MapArm(arm);
}

/** Each room ArmRoomError measures for a light on @p tile with arms @p arms, its own arms' first, then those of the lights they ran to, back toward it. */
static std::vector<std::pair<TileIndex, ArmRoom>> RoadLightRooms(TileIndex tile, const RoadLightArms &arms)
{
	std::vector<std::pair<TileIndex, ArmRoom>> rooms;
	for (DiagDirection slot : ARMS) rooms.emplace_back(tile, ArmRoomError(tile, slot, RoomArm(arms[to_underlying(slot)]), tile));
	for (size_t i = 0; i < ARMS.size(); i++) {
		const TileIndex other = rooms[i].second.light;
		if (other == INVALID_TILE) continue;
		const std::optional<RoadLightArms> other_arms = GetRoadLightArms(other);
		if (!other_arms.has_value()) continue;
		for (DiagDirection slot : ARMS) {
			const ArmRoom room = ArmRoomError(other, slot, RoomArm((*other_arms)[to_underlying(slot)]), tile);
			if (room.light == tile) rooms.emplace_back(other, room);
		}
	}
	return rooms;
}

/**
 * Why a light on @p tile has too little room to another light along any arm, either way, else INVALID_STRING_ID: the
 * user's rule that two lights leave room for the longest vehicle of their street (DESIGN.md Diagonal roads, 2026-11-20).
 * The way into each light it finds is measured from that light, with this one counted as lit.
 */
static StringID RoadLightRoomError(TileIndex tile, const RoadLightArms &arms)
{
	for (const auto &[light, room] : RoadLightRooms(tile, arms)) {
		if (room.error != INVALID_STRING_ID) return room.error;
	}
	return INVALID_STRING_ID;
}

std::vector<std::string> RoadLightRoomLines(TileIndex tile)
{
	std::vector<std::string> lines;
	const std::optional<RoadLightArms> arms = GetRoadLightArms(tile);
	if (!arms.has_value()) return lines;
	for (const auto &[light, room] : RoadLightRooms(tile, *arms)) {
		if (room.light == INVALID_TILE && room.error == INVALID_STRING_ID) continue;
		lines.push_back(fmt::format("room,{}x{},from,{}x{},to,{}x{},units,{},need,{},refused,{}", TileX(tile), TileY(tile), TileX(light), TileY(light),
				room.light == INVALID_TILE ? 0 : TileX(room.light), room.light == INVALID_TILE ? 0 : TileY(room.light), room.units, room.need, room.error != INVALID_STRING_ID ? 1 : 0));
	}
	return lines;
}

int RoadTypeStopLength(RoadType rt, RoadStopType kind)
{
	return _road_type_models[rt].stop_length[to_underlying(kind)];
}

/** Tiles a stop run is walked along, past which it holds any vehicle. */
static constexpr int STOP_RUN_TILES = 8;

/** Whether @p tile carries a drive-through stop along @p axis that vehicles load at. */
static bool IsLoadingStopTile(TileIndex tile, Axis axis)
{
	if (!IsTileType(tile, TileType::Station) || !IsStationRoadStop(tile) || !IsDriveThroughStopTile(tile) || IsRoadYardTile(tile)) return false;
	return GetDriveThroughStopAxis(tile) == axis;
}

/** Whether @p tile carries a drive-through bus or lorry stop a vehicle loads at, along @p axis, of @p station and @p kind. */
static bool IsStopRunTile(TileIndex tile, Axis axis, StationID station, RoadStopType kind)
{
	return IsLoadingStopTile(tile, axis) && GetStationIndex(tile) == station && GetRoadStopType(tile) == kind;
}

/** Whether @p tile is plain road along @p axis only, no light, zebra, half pieces or junction, that a vehicle's tail can stand on. */
static bool IsPlainStraightRoad(TileIndex tile, Axis axis)
{
	if (!IsNormalRoadTile(tile) || IsRoadLightTile(tile) || HasRoadHalfPieces(tile)) return false;
	const RoadBits bits = GetAllRoadBits(tile);
	return bits.Any() && (bits | AxisToRoadBits(axis)) == AxisToRoadBits(axis);
}

/** Where fronts stop at a drive-through stop's end for the junction beyond it, and the crosswalk bar there when it is lit. */
struct StopEndLine {
	std::optional<int> line; ///< Hundredths of a unit from the end's edge back to the farthest any model's point stops, std::nullopt for the stock spot.
	int bar = 0; ///< Hundredths of a unit from that edge back to the junction crosswalk's near bar, 0 for none or one on the junction.
};

/** Whether junction @p tile's arm @p arm has a crosswalk, or gets one when its ground is paved, road works end or a motorway moves. */
static bool MayHoldCrosswalk(TileIndex tile, DiagDirection arm)
{
	const RoadBits arm_bits = DiagDirToRoadBits(arm);
	if (JunctionCrosswalkArms(tile).Any(arm_bits) || LayoutPieceCrosswalkArms(tile).Any(arm_bits)) return true;
	if (HasUnstockRoadHalfPieces(tile)) return false;
	const RoadBits bits = GetAllRoadBits(tile);
	return bits.Count() >= 3 && bits.Any(arm_bits);
}

/**
 * The line at drive-through stop end @p tile heading out by @p heading, read as DriveThroughStopLine does for the model that
 * stops farthest back. A junction beyond takes the farther of its lit line and its crosswalk's, since either can change
 * with no checked command.
 */
static StopEndLine StopEndLineOn(TileIndex tile, DiagDirection heading)
{
	const TileIndex next = TileBeside(tile, heading);
	if (next == INVALID_TILE || !IsNormalRoadTile(next)) return {};
	const DiagDirection back = ReverseDiagDir(heading);
	std::optional<int> crosswalk_line;
	int crosswalk_bar = 0;
	if (MayHoldCrosswalk(next, back)) {
		crosswalk_bar = SceneBarUnits(next, back, tile);
		crosswalk_line = crosswalk_bar + _longest_front_reach[DiagDirToDir(heading)] + SCENE_LINE_MARGIN;
	}
	/* A tail clears both the paint and the junction's edge. */
	if (IsRoadLightTile(next)) {
		const std::optional<SceneHoldLine> lit_line = SceneHoldLineOn(tile, heading);
		if (lit_line.has_value()) return {std::max(lit_line->line, crosswalk_line.value_or(INT_MIN)), std::max(lit_line->bar, 0)};
	}
	return {crosswalk_line, std::max(crosswalk_bar, 0)};
}

/** Hundredths of a unit from stop tile @p tile's exit edge heading @p heading back to where a front stops for @p line, the farthest of its road and tram drive tables. */
static int StopFrontUnits(TileIndex tile, DiagDirection heading, std::optional<int> line)
{
	int front = 0;
	for (RoadTramType rtt : {RoadTramType::Road, RoadTramType::Tram}) {
		if (GetRoadType(tile, rtt) != INVALID_ROADTYPE) front = std::max(front, DriveThroughStopFrontUnits(tile, DiagDirToDiagTrackdir(heading), rtt, line));
	}
	return front;
}

/**
 * Adds to @p rooms the room each drive-through stop run on lit arm @p arm of lit tile @p lit gives a loading vehicle,
 * against the longest that loads there (DESIGN.md Diagonal roads, 2026-11-21): the run on its hold tile and those past
 * plain road or other runs from it. The room is the longest vehicle that stands on the run, front at its spot and tail
 * clear of a lit crosswalk at either end, the less of both headings; past other tiles, the tail heading away from the
 * light may stand on them.
 */
static void AddArmStopRooms(TileIndex lit, DiagDirection slot, const RoadLightArm &arm, std::vector<StopRoom> &rooms)
{
	if (arm.hold == INVALID_TILE || arm.hold == arm.box || TileBeside(arm.box, arm.side) != arm.hold) return;
	const DiagDirection away = arm.side;
	const DiagDirection toward = ReverseDiagDir(away);
	const Axis axis = DiagDirToAxis(away);
	const SceneHoldLine hold_line = MakeSceneHoldLine(lit, slot, arm);
	/* The tail's bounding box ends 3 units short of the last part's length heading -x or -y, 5 heading +x or +y (UpdateDeltaXY), less the unit a point on the far tile's edge reads off it. */
	const auto tail_short = [](DiagDirection heading) { return heading == DiagDirection::SW || heading == DiagDirection::SE ? 500 : 200; };
	/* A tail heading away from the light reaches back over the road and stops between, so a run past them is measured too. */
	int gap = 0;
	TileIndex first = arm.hold;
	while (first != INVALID_TILE && gap < STOP_RUN_TILES) {
		if (IsPlainStraightRoad(first, axis)) {
			first = TileBeside(first, away);
			gap++;
			continue;
		}
		if (!IsLoadingStopTile(first, axis)) return;
		const StationID station = GetStationIndex(first);
		const RoadStopType kind = GetRoadStopType(first);
		StopRoom room{first, gap, 0, INT_MAX, 0, INT_MAX, INT_MAX};
		TileIndex end = first;
		for (TileIndex t = first; t != INVALID_TILE && IsStopRunTile(t, axis, station, kind) && room.tiles < STOP_RUN_TILES; t = TileBeside(t, away)) {
			end = t;
			room.tiles++;
			for (RoadTramType rtt : {RoadTramType::Road, RoadTramType::Tram}) {
				const RoadType rt = GetRoadType(t, rtt);
				if (rt != INVALID_ROADTYPE) room.need = std::max(room.need, RoadTypeStopLength(rt, kind));
			}
		}
		if (room.need > 0) {
			const StopEndLine end_line = StopEndLineOn(end, away);
			const int run = room.tiles * static_cast<int>(TILE_SIZE) * 100;
			const int gap_units = gap * static_cast<int>(TILE_SIZE) * 100;
			const int away_room = gap_units + run - StopFrontUnits(end, away, end_line.line) - std::max(hold_line.bar, 0) + tail_short(away);
			room.room = away_room;
			room.away = away_room / 100;
			if (gap == 0) {
				const int toward_room = run - StopFrontUnits(first, toward, hold_line.line) - end_line.bar + tail_short(toward);
				room.toward = toward_room / 100;
				room.room = std::min(toward_room, away_room);
			}
			room.room /= 100;
			rooms.push_back(room);
		}
		gap += room.tiles;
		first = TileBeside(end, away);
	}
}

/** By slot, how many units lit tile @p tile's worst stop run on each arm falls short of its longest vehicle, INT_MIN for an arm with no stop. */
static std::array<int, 4> LitStopShortfalls(TileIndex tile)
{
	std::array<int, 4> shortfalls;
	shortfalls.fill(INT_MIN);
	const std::optional<RoadLightArms> arms = GetRoadLightArms(tile);
	if (!arms.has_value()) return shortfalls;
	std::vector<StopRoom> rooms;
	for (DiagDirection slot : ARMS) {
		rooms.clear();
		AddArmStopRooms(tile, slot, (*arms)[to_underlying(slot)], rooms);
		for (const StopRoom &room : rooms) {
			shortfalls[to_underlying(slot)] = std::max(shortfalls[to_underlying(slot)], room.need - room.room);
		}
	}
	return shortfalls;
}

std::vector<StopRoom> LitStopRooms(TileIndex tile)
{
	std::vector<StopRoom> rooms;
	const std::optional<RoadLightArms> arms = GetRoadLightArms(tile);
	if (!arms.has_value()) return rooms;
	for (DiagDirection slot : ARMS) AddArmStopRooms(tile, slot, (*arms)[to_underlying(slot)], rooms);
	return rooms;
}

/**
 * The way front @p front leaves lit tile @p tile by after coming in by @p in, from its path cache, else @p in for not
 * known. On a two-tile box it is the slot of the last cached step on the box that leaves it.
 */
static DiagDirection CachedWayOut(const RoadVehicle *front, TileIndex tile, DiagDirection in)
{
	const TileIndex partner = BoxPartner(tile);
	if (partner == INVALID_TILE) {
		const TrackStatus ts = GetTileTrackStatus(tile, TransportType::Road, ((front->roadtype + 1) << 8) | to_underlying(GetRoadTramType(front->roadtype)));
		const TrackdirBits ways = ts.trackdirs & DiagdirReachesTrackdirs(ReverseDiagDir(in));
		if (HasExactlyOneBit(ways)) return TrackdirToExitdir(FindFirstTrackdir(ways));
	}
	const RoadVehPathCache *cache = front->cached_path.get();
	if (cache == nullptr) return in;
	const std::optional<RoadLightArms> box_arms = partner != INVALID_TILE ? BoxArmsOf(tile) : std::nullopt;
	if (partner != INVALID_TILE && !box_arms.has_value()) return in;
	std::optional<DiagDirection> out;
	for (uint8_t i = 0; i < cache->size(); i++) {
		const uint8_t index = (cache->start + i) & RV_PATH_CACHE_SEGMENT_MASK;
		const TileIndex on = cache->tile[index];
		if (on != tile && on != partner) {
			if (out.has_value()) break;
			continue;
		}
		const DiagDirection exit = TrackdirExitArm(cache->td[index]);
		if (!box_arms.has_value()) return exit;
		const std::optional<DiagDirection> slot = SlotOf(*box_arms, on, exit);
		if (slot.has_value()) out = slot;
	}
	return out.value_or(in);
}

/** Whether a vehicle may not stop on @p tile: a lit tile, a level crossing or a junction. */
static bool NoWaitTile(TileIndex tile)
{
	if (IsRoadLightTile(tile) || IsLevelCrossingTile(tile)) return true;
	return IsNormalRoadTile(tile) && GetAllRoadBits(tile).Count() >= 3;
}

/**
 * The unlit junction right before arm @p slot of a lit tile with arms @p arms, held at its own edge, which
 * RoadLightStopBefore holds that arm's vehicles before, else INVALID_TILE.
 */
static TileIndex NoWaitTileBefore(const RoadLightArms &arms, DiagDirection slot)
{
	const RoadLightArm &arm = arms[to_underlying(slot)];
	if (arm.hold == INVALID_TILE || !HeldAtEdge(arm)) return INVALID_TILE;
	const TileIndex before = TileBeside(arm.box, arm.side);
	if (before == INVALID_TILE || IsRoadLightTile(before) || !NoWaitTile(before)) return INVALID_TILE;
	return before;
}

/** Whether part @p u, on the tile before arm @p arm (NoWaitTileBefore), is a front heading in by it, which the light let in at that tile's edge. */
static bool MovesInFromBefore(const RoadVehicle *u, const RoadLightArm &arm)
{
	if (!u->IsFrontEngine() || u->vehstatus.Test(VehState::Crashed)) return false;
	const std::optional<Trackdir> td = PartTrackdir(u);
	return td.has_value() && !IsReversingRoadTrackdir(*td) && TrackdirToExitdir(*td) == ReverseDiagDir(arm.side);
}

/**
 * Whether part @p u, on the tile before arm @p arm (NoWaitTileBefore) of lit tile @p lit, drives a turn back there from
 * heading in by it: turning from heading in, or heading in behind its front turning or turned with no part in @p lit's
 * box, as one turned there is a U-turn on J. The turn sweeps the arm's way out, tram track or not.
 */
static bool TurnsOnBefore(const RoadVehicle *u, const RoadLightArm &arm, TileIndex lit)
{
	if (u->vehstatus.Test(VehState::Crashed) || RoadTypeIsTram(u->roadtype)) return false;
	const std::optional<Trackdir> td = PartTrackdir(u);
	if (!td.has_value()) return false;
	const DiagDirection heading = ReverseDiagDir(arm.side);
	if (IsReversingRoadTrackdir(*td)) return TrackdirToExitdir(static_cast<Trackdir>(*td - 6)) == heading;
	const RoadVehicle *front = u->First();
	if (front == u || TrackdirToExitdir(*td) != heading) return false;
	const std::optional<Trackdir> front_td = PartTrackdir(front);
	if (!front_td.has_value() || (!IsReversingRoadTrackdir(*front_td) && TrackdirToExitdir(*front_td) != arm.side)) return false;
	for (const RoadVehicle *part = front; part != nullptr; part = part->Next()) {
		if (part->tile == lit || part->tile == BoxPartner(lit)) return false;
	}
	return true;
}

/**
 * Adds a U-turn by @p way, which crosses every other arm's move, for each tram bound for the tram stub beside lit tile
 * @p tile by @p way: let in for it, on the tile heading there, or on the stub. Its loop there and its way back across
 * the tile were let in with its way in, so nothing is let in across them (DESIGN.md Diagonal roads).
 */
static void AddStubTramMoves(TileIndex tile, const RoadLightArms &arms, DiagDirection way, std::vector<RoadLightMove> &moves, std::span<const VehicleID> skip)
{
	static std::vector<VehicleID> bound;
	bound.clear();
	auto note = [&](const RoadVehicle *u) {
		const VehicleID id = u->First()->index;
		if (RoadTypeIsTram(u->roadtype) && std::ranges::find(skip, id) == skip.end() && std::ranges::find(bound, id) == bound.end()) bound.push_back(id);
	};
	for (const RoadLightMove &m : moves) {
		if (m.out == way && m.in != way) note(RoadVehicle::Get(m.by));
	}
	for (TileIndex on : TramStubTiles(tile, way)) {
		if (on == INVALID_TILE) continue;
		for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(on)) note(u);
	}
	/* A front let in that has not reached its line yet is not inside, though it is bound there. */
	for (const SceneHoldLine &line : SceneHoldLinesOf(tile, arms)) {
		const DiagDirection in = ReverseDiagDir(line.stop.slot);
		if (in == way) continue;
		for (TileIndex on : StretchTiles(line)) {
			if (on == INVALID_TILE) continue;
			for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(on)) {
				if (u->IsFrontEngine() && HasBit(u->rvflags, RVF_SCENE_LINE_LET_IN) && SceneMoveOut(u, tile, in, &line) == way) note(u);
			}
		}
	}
	for (VehicleID id : bound) moves.push_back({way, way, id, true});
}

/**
 * TileMovesInside, and the fronts on the tile before an arm that heads in (MovesInFromBefore), which count as inside,
 * as nothing may stop them there, and the trams bound for a stub beside it (DESIGN.md Diagonal roads). A turn back
 * there counts as an edge turn on that arm (TurnsOnBefore), so no vehicle leaves J by it into the turn.
 */
static void TileMoves(TileIndex tile, std::vector<RoadLightMove> &moves, std::span<const VehicleID> skip = {})
{
	const std::optional<RoadLightArms> arms = GetRoadLightArms(tile);
	TileMovesInside(tile, arms, moves, skip);
	if (!arms.has_value()) return;
	for (DiagDirection slot : ARMS) {
		const TileIndex before = NoWaitTileBefore(*arms, slot);
		if (before == INVALID_TILE) continue;
		for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(before)) {
			if (std::ranges::find(skip, u->First()->index) != skip.end()) continue;
			const RoadLightArm &arm = (*arms)[to_underlying(slot)];
			if (MovesInFromBefore(u, arm)) {
				moves.push_back({slot, CachedWayOut(u, tile, slot), u->index});
			} else if (TurnsOnBefore(u, arm, tile)) {
				moves.push_back({slot, slot, u->First()->index, true, true});
			}
		}
	}
	for (DiagDirection way : ARMS) {
		if (IsTramStubBeside(tile, way)) AddStubTramMoves(tile, *arms, way, moves, skip);
	}
}

/** Whether a tram other than @p except is bound for the tram stub beside lit tile @p tile by @p way (AddStubTramMoves), or waits for its round trip there while @p except is a road vehicle off the stub. */
static bool TramBoundForStub(TileIndex tile, DiagDirection way, const RoadVehicle *except)
{
	/* A tram waiting at its line for the round trip holds the stub's road traffic as one bound there, so the stub clears
	 * for it. One on the stub already turns back onto it and drives away, and trams take turns at the line. */
	const auto light = _road_lights.find(tile);
	const std::array<TileIndex, TRAM_STUB_TILES> stub = TramStubTiles(tile, way);
	if (light != _road_lights.end() && !RoadTypeIsTram(except->roadtype) && std::ranges::find(stub, except->tile) == stub.end()) {
		for (uint i = 0; i < 4; i++) {
			if (HasBit(light->second.wait_trip, i) && light->second.wait_exit[i] == way && IsWaiting(light->second, i, _scaled_tick_counter)) return true;
		}
	}
	static std::vector<RoadLightMove> moves;
	TileMoves(tile, moves);
	return std::ranges::any_of(moves, [&](const RoadLightMove &m) {
		return m.turning && m.in == way && m.out == way && m.by != except->index && RoadTypeIsTram(RoadVehicle::Get(m.by)->roadtype);
	});
}

/**
 * Whether a vehicle that is not parked stands on lit tile @p tile, or past the stop line on a junction scene's tile an
 * arm holds on, either way, where the crosswalk lies. One waiting at the scene's edge counts, as it stands on the crosswalk.
 * On a zebra its arms hold on, a part heading on past its line is inside (DESIGN.md Diagonal roads). With @p only, only its parts count.
 */
static bool AnyVehicleInside(TileIndex tile, const RoadVehicle *only = nullptr)
{
	const std::optional<RoadLightArms> arms = GetRoadLightArms(tile);
	for (TileIndex box : {tile, BoxPartner(tile)}) {
		if (box == INVALID_TILE) continue;
		for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(box)) {
			if (only != nullptr && u->First() != only) continue;
			if (!u->vehstatus.Test(VehState::Crashed) && !IsParkedInside(u, box) && !HeldByZebraLine(u, arms)) return true;
		}
	}
	static std::vector<RoadLightMove> through;
	through.clear();
	AddMovesThroughBehindFront(tile, BoxPartner(tile), arms, through, {});
	if (std::ranges::any_of(through, [only](const RoadLightMove &m) { return only == nullptr || m.by == only->index; })) return true;
	if (!arms.has_value()) return false;
	for (const SceneHoldLine &line : SceneHoldLinesOf(tile, *arms)) {
		for (TileIndex on : StretchTiles(line)) {
			if (on == INVALID_TILE) continue;
			for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(on)) {
				if ((only != nullptr && u->First() != only) || u->vehstatus.Test(VehState::Crashed) || IsParkedInside(u, on)) continue;
				if (InsidePastSceneHoldLine(u, line)) return true;
				const std::optional<Trackdir> td = PartTrackdir(u);
				/* A turn back at the lit tile's edge sweeps past the line, though it starts short of it. */
				if (on == line.hold && td.has_value() && IsReversingRoadTrackdir(*td) && HeadsIn(u, line, static_cast<Trackdir>(*td - 6))) return true;
				if (!PastSceneHoldLine(u, line)) continue;
				/* A stock arm's crosswalk lies on the junction, or up to its bar before it, which a leaving tail must clear. */
				if (!ArmBarAtEdge(RoadLightStopTile(line.stop), ReverseDiagDir(line.stop.heading)) || (td.has_value() && (IsReversingRoadTrackdir(*td) || HeadsIn(u, line, *td)))) return true;
				if (u->Next() != nullptr) continue;
				const auto [tail_x, tail_y] = PartTailPoint(u);
				const TileIndex tail_tile = TileVirtXY(tail_x, tail_y);
				if (tail_tile == RoadLightStopTile(line.stop)) return true;
				if (tail_tile == on && UnitsFromScene(line, on, tail_x, tail_y) < line.bar) return true;
			}
		}
	}
	for (DiagDirection slot : ARMS) {
		const TileIndex before = NoWaitTileBefore(*arms, slot);
		if (before == INVALID_TILE) continue;
		for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(before)) {
			if ((only == nullptr || u->First() == only) && MovesInFromBefore(u, (*arms)[to_underlying(slot)])) return true;
		}
	}
	return false;
}

TileIndex TileBeside(TileIndex tile, DiagDirection dir)
{
	const TileIndexDiffC diff = TileIndexDiffCByDiagDir(dir);
	return TileAddWrap(tile, diff.x, diff.y);
}

std::optional<DiagDirection> SingleWayOn(TileIndex tile, DiagDirection dir)
{
	const DiagDirection entry = ReverseDiagDir(dir);
	RoadBits bits = IsNormalRoadTile(tile) ? GetAllRoadBits(tile) : AxisToRoadBits(GetDriveThroughStopAxis(tile));
	bits.Reset(DiagDirToRoadBits(entry));
	if (bits.Count() == 3 && IsRoadHalfPiecePairTile(tile)) {
		/* A parallel pair sets all four road bits, yet each piece leads on to one edge only. */
		const TrackBits meeting = GetRoadHalfPieces(tile) & RoadHalfPiecesMeeting(DiagDirToRoadBits(entry));
		const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[FindFirstTrack(meeting) - TRACK_UPPER];
		return ReverseDiagDir(edges[0] == entry ? edges[1] : edges[0]);
	}
	if (bits.Count() != 1) return std::nullopt;
	for (DiagDirection d : ARMS) {
		if (bits == DiagDirToRoadBits(d)) return d;
	}
	return std::nullopt;
}

/**
 * Why the tiles beside a lit tile keep it from holding lights, or INVALID_STRING_ID when they do not. Vehicles waiting at
 * the stop line stand on them, up to two tiles out for a long one, so a level crossing there would trap one on the rails.
 * @param tile The lit tile.
 * @param lights Whether another lit tile beside a stock arm counts, which only a new light can meet. Beside a scene's
 * hold tile it always counts, since a piece built later can move a lit lone tile's arm next to another light.
 */
static StringID RoadLightNeighbourError(TileIndex tile, bool lights)
{
	const std::optional<RoadLightArms> arms = GetRoadLightArms(tile);
	if (!arms.has_value()) return INVALID_STRING_ID;
	for (const RoadLightArm &held : *arms) {
		const RoadLightArm arm_hold = MapArm(held);
		if (arm_hold.hold == INVALID_TILE) continue;
		const bool has_before = arm_hold.before != INVALID_TILE;
		const DiagDirection arm = has_before ? arm_hold.before_edge : arm_hold.edge;
		const TileIndex beside = TileBeside(has_before ? arm_hold.before : arm_hold.hold, arm);
		const bool other_lights = lights || arm_hold.hold != arm_hold.box;
		for (TileIndex on : {arm_hold.hold, arm_hold.before}) {
			if (on == INVALID_TILE || on == arm_hold.box) continue;
			/* A zebra laid on A or B while J was a lone tile would leave J's arm with no stop. */
			if (LightKeyTile(on) != tile && _road_lights.contains(LightKeyTile(on))) return STR_ERROR_ROAD_LIGHTS_TOO_CLOSE;
			/* Vehicles held for another light would wait on this scene's arm, inside it. */
			for (DiagDirection side : ARMS) {
				const TileIndex next = TileBeside(on, side);
				if (next != INVALID_TILE && LightKeyTile(next) != tile && _road_lights.contains(LightKeyTile(next))) return STR_ERROR_ROAD_LIGHTS_TOO_CLOSE;
			}
		}
		if (beside == INVALID_TILE) continue;
		if (IsLevelCrossingTile(beside)) return STR_ERROR_ROAD_LIGHTS_NEAR_LEVEL_CROSSING;
		if (other_lights && (_road_lights.contains(LightKeyTile(beside)) || SceneHeldOn(beside, true) != INVALID_TILE)) return STR_ERROR_ROAD_LIGHTS_TOO_CLOSE;
		/* The second tile is any the road reaches from the first, past a junction or a drive-through stop too. */
		RoadBits onward{};
		if (IsNormalRoadTile(beside)) {
			onward = GetAllRoadBits(beside);
		} else if (IsDriveThroughStopTile(beside)) {
			onward = AxisToRoadBits(GetDriveThroughStopAxis(beside));
		}
		onward.Reset(DiagDirToRoadBits(ReverseDiagDir(arm)));
		for (DiagDirection way : ARMS) {
			if (!onward.Any(DiagDirToRoadBits(way))) continue;
			const TileIndex second = TileBeside(beside, way);
			if (second != INVALID_TILE && IsLevelCrossingTile(second)) return STR_ERROR_ROAD_LIGHTS_NEAR_LEVEL_CROSSING;
		}
	}
	return RoadLightRoomError(tile, *arms);
}

extern const TrackBits _road_trackbits[16];

/** Whether a vehicle of @p rtt can drive off @p tile by its @p side, as one could before road works closed it. */
static bool DrivesOut(TileIndex tile, DiagDirection side, RoadTramType rtt)
{
	if (IsNormalRoadTile(tile) && HasTileRoadType(tile, rtt)) {
		const RoadBits bits = GetRoadBits(tile, rtt);
		if (!bits.Any(DiagDirToRoadBits(side))) return false;
		/* A tram line ending in a half tile turns round on it and comes back. */
		if (rtt == RoadTramType::Tram && bits == DiagDirToRoadBits(side)) return true;
		if (HasRoadWorks(tile)) {
			/* Road works keep the one-way state, read as GetTileTrackStatus_Road does, though a one-way side junction counts as open. */
			const RoadCachedOneWayState rcows = rtt == RoadTramType::Tram ? RCOWS_NORMAL : GetRoadCachedOneWayState(tile);
			const uint multiplier = rcows == RCOWS_NON_JUNCTION_A ? 0x100 : rcows == RCOWS_NON_JUNCTION_B ? 0x1 : rcows == RCOWS_NO_ACCESS ? 0x0 : 0x101;
			const TrackdirBits ways = static_cast<TrackdirBits>(_road_trackbits[bits.base()] * multiplier);
			for (Trackdir td : SetTrackdirBitIterator(ways)) {
				if (TrackdirToExitdir(td) == side) return true;
			}
			return false;
		}
	}
	const TrackdirBits ways = GetTileTrackStatus(tile, TransportType::Road, to_underlying(rtt), side).trackdirs;
	for (Trackdir td : SetTrackdirBitIterator(ways)) {
		if (TrackdirToExitdir(td) == side) return true;
	}
	return false;
}

/** Per arm bit, the arms of @p tile a road vehicle or tram can drive in by, so never the far end of a one-way road. */
static uint8_t WaysIn(TileIndex tile)
{
	uint8_t ways_in = 0;
	const std::optional<RoadLightArms> arms = GetRoadLightArms(tile);
	if (!arms.has_value()) return ways_in;
	for (DiagDirection arm : ARMS) {
		const RoadLightArm hold = MapArm((*arms)[to_underlying(arm)]);
		if (hold.hold == INVALID_TILE) continue;
		const TileIndex end = hold.before != INVALID_TILE ? hold.before : hold.hold;
		const DiagDirection end_edge = hold.before != INVALID_TILE ? hold.before_edge : hold.edge;
		const TileIndex beside = TileBeside(end, end_edge);
		if (beside == INVALID_TILE) continue;
		for (RoadTramType rtt : {RoadTramType::Road, RoadTramType::Tram}) {
			if (!GetRoadBits(end, rtt).Any(DiagDirToRoadBits(end_edge))) continue;
			if (DrivesOut(beside, ReverseDiagDir(end_edge), rtt)) SetBit(ways_in, to_underlying(arm));
		}
	}
	return ways_in;
}

/** Hundredths of a unit before its stop line that a vehicle driving toward a light counts as coming, two tiles as on a stock arm. */
static constexpr int COMING_UNITS = 2 * static_cast<int>(TILE_SIZE) * 100;

static bool KeepsMoving(const RoadVehicle *u)
{
	return u->IsFrontEngine() && u->cur_speed != 0 && !u->current_order.IsType(OT_LOADING);
}

/** Whether a vehicle that keeps moving drives toward @p tile through its @p arm within COMING_UNITS before the arm's stop line. */
static bool HasVehicleComing(TileIndex tile, DiagDirection arm)
{
	const std::optional<RoadLightArms> arms = GetRoadLightArms(tile);
	if (!arms.has_value()) return false;
	const RoadLightArm &hold = (*arms)[to_underlying(arm)];
	if (hold.hold == INVALID_TILE) return false;
	int line = 0;
	int start = 0;
	TileIndex end = hold.box;
	DiagDirection end_edge = hold.edge;
	if (!HeldAtEdge(hold)) {
		const SceneHoldLine scene = MakeSceneHoldLine(tile, arm, hold);
		line = scene.line;
		for (TileIndex on : StretchTiles(scene)) {
			if (on == INVALID_TILE) continue;
			for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(on)) {
				if (!KeepsMoving(u)) continue;
				const std::optional<Trackdir> td = PartTrackdir(u);
				if (td.has_value() && HeadsIn(u, scene, *td) && UnitsFromScene(scene, on, u->x_pos, u->y_pos) < SceneLineFor(scene, u) + COMING_UNITS) return true;
			}
		}
		const bool has_before = hold.before != INVALID_TILE;
		end = has_before ? hold.before : hold.hold;
		end_edge = has_before ? hold.before_edge : hold.edge;
		start = UnitsToFarEnd(scene, end);
	}
	/* Past the arm's held stretch, a tile counts whole, read as a straight. */
	const DiagDirection heading = ReverseDiagDir(end_edge);
	for (TileIndex out = TileBeside(end, end_edge); out != INVALID_TILE && start < line + COMING_UNITS; out = TileBeside(out, end_edge)) {
		for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(out)) {
			if (!KeepsMoving(u)) continue;
			const std::optional<Trackdir> td = PartTrackdir(u);
			if (td.has_value() && !IsReversingRoadTrackdir(*td) && TrackdirToExitdir(*td) == heading) return true;
		}
		start += static_cast<int>(TILE_SIZE) * 100;
	}
	return false;
}

/** Whether a walker is due at a light within @p ticks, by its press buckets. */
static bool PressDueWithin(const RoadLight &light, ScaledTickCounter now, ScaledTickCounter ticks)
{
	const uint64_t now_bucket = now / ROAD_LIGHT_PRESS_BUCKET_TICKS;
	const uint64_t last_bucket = (now + ticks) / ROAD_LIGHT_PRESS_BUCKET_TICKS;
	/* The bucket now in counts too, since at its first tick vehicles move before the light tick brings its walkers in. */
	for (uint64_t bucket = now_bucket; bucket <= last_bucket; bucket++) {
		const uint slot = bucket % ROAD_LIGHT_PRESS_BUCKETS;
		if (HasBit(light.presses[slot / 64], slot % 64)) return true;
	}
	return false;
}

/**
 * Whether a lit tile on the way out of another holds back the vehicles heading into it, as a stop line does. A junction
 * always does, since crossing traffic can make it refuse at any tick. A zebra does while a walk turn is due or under
 * way, or a walker is due before a vehicle let in now gets there. Otherwise it is road like any other, so vehicles
 * tailing close behind keep their green.
 * @param tile The tile ahead, lit or one a lit tile's arm holds on.
 * @param heading Direction the vehicle drives into it.
 * @param reach_ticks Most ticks the vehicle asking may take to reach it.
 * @param[out] green_zebra_line Units to the stop line on @p tile of a green zebra ahead that lets the vehicle through, else -1.
 * @param[out] arm_stop The stop line of the arm the vehicle meets on or at the edge of @p tile, where it has one.
 * @return Units from the tile's near edge to where its vehicles stop, the stop line of an arm holding on it, else std::nullopt.
 */
static std::optional<int> LitTileHoldsBack(TileIndex tile, DiagDirection heading, ScaledTickCounter reach_ticks, int &green_zebra_line, std::optional<RoadLightStop> &arm_stop)
{
	green_zebra_line = -1;
	arm_stop.reset();
	if (_road_lights.empty()) return std::nullopt;
	std::optional<RoadLightStop> stop = RoadLightStopAt(tile, heading);
	arm_stop = stop;
	int at = 0;
	const std::optional<SceneHoldLine> zebra_line = !stop.has_value() && IsRoadLightTile(tile) ? SceneHoldLineOn(tile, heading) : std::nullopt;
	if (zebra_line.has_value() && zebra_line->hold == tile) {
		/* A zebra whose arm holds on it: its vehicles stop on it, at its line (ZebraArm). */
		stop = zebra_line->stop;
		arm_stop = stop;
		at = std::max(0, UnitsToFarEnd(*zebra_line, tile) - zebra_line->line) / 100;
	} else if (!stop.has_value() && IsRoadLightTile(tile)) {
		/* Its arm holds on the tile before, which a way out starting there has passed. */
		stop = RoadLightStop{LightKeyTile(tile), heading, heading};
		const std::optional<LitArm> arm = LitArmAt(tile, ReverseDiagDir(heading));
		if (arm.has_value()) arm_stop = RoadLightStop{arm->lit, ReverseDiagDir(arm->slot), heading};
	} else if (!stop.has_value()) {
		const std::optional<DiagDirection> onward = SingleWayOn(tile, heading);
		const std::optional<SceneHoldLine> line = onward.has_value() ? SceneHoldLineOn(tile, *onward) : std::nullopt;
		if (!line.has_value()) return std::nullopt;
		stop = line->stop;
		arm_stop = stop;
		at = std::max(0, UnitsToFarEnd(*line, tile) - line->line) / 100;
	}
	if (!IsZebraRoadBits(stop->lit)) return at;
	const RoadLight &light = *FindLitTile(stop->lit)->light;
	if (light.phase != RoadLightPhase::Rest || light.press_pending || PressDueWithin(light, _scaled_tick_counter, reach_ticks)) return at;
	green_zebra_line = at;
	return std::nullopt;
}

/**
 * Generous ticks for @p v to drive @p units from a stop line, twice its time at its top speed or the limit of the road it
 * is on, since it can start from a standstill.
 */
static ScaledTickCounter ReachTicks(const RoadVehicle *v, int units)
{
	uint speed = v->vcache.cached_max_speed;
	const RoadType road_rt = MayHaveRoad(v->tile) ? GetRoadType(v->tile, GetRoadTramType(v->roadtype)) : INVALID_ROADTYPE;
	const uint road_limit = road_rt == INVALID_ROADTYPE ? 0 : GetRoadTypeInfo(road_rt)->max_speed;
	if (road_limit != 0) speed = std::min(speed, road_limit);
	/* A road vehicle at speed 128, 64 km/h, drives a unit in 2 ticks at stock pace. Speeding up from a stop line gains pixels at the stock rate, so a short drive takes the stock ticks. */
	const ScaledTickCounter ticks = 2 * static_cast<ScaledTickCounter>(units) * 256 / std::max(speed, 1u);
	return std::min<ScaledTickCounter>(ticks, ROAD_LIGHT_PRESS_BUCKETS * ROAD_LIGHT_PRESS_BUCKET_TICKS);
}

/**
 * Whether part @p u on a zebra with arms @p arms belongs to front @p v asking for room, or waits at its arm's line on the
 * zebra (ZebraArm): neither stands ahead of @p v on its way out.
 */
static bool ZebraWaiterBehind(const RoadVehicle *v, const RoadVehicle *u, const RoadLightArms *arms)
{
	if (u->First() == v->First()) return true;
	if (arms == nullptr || !HeldByZebraLine(u, *arms)) return false;
	const std::optional<Trackdir> td = PartTrackdir(u);
	const std::optional<SceneHoldLine> line = SceneHoldLineOn(u->tile, TrackdirToExitdir(*td));
	return line.has_value() && !PastSceneHoldLine(u, *line);
}

/** Whether front @p u stands farther than front @p v, on the same tile, from that tile's edge @p edge, so behind it on the way out there. */
static bool StandsFartherFromEdge(const RoadVehicle *u, const RoadVehicle *v, DiagDirection edge)
{
	const int u_from_edge = UnitsAlongTile(edge, ReverseDiagDir(edge), false, u->x_pos, u->y_pos);
	const int v_from_edge = UnitsAlongTile(edge, ReverseDiagDir(edge), false, v->x_pos, v->y_pos);
	/* Side by side in two lanes, only one of them may count the other, or neither goes. */
	return u_from_edge > v_from_edge || (u_from_edge == v_from_edge && u->index > v->index);
}

/** What the way out of a lit tile leaves a vehicle (HasExitRoom). */
enum class ExitRoom : uint8_t {
	Room,    ///< Room for all of it.
	Blocked, ///< No room.
	FullBay, ///< No room, held by a full bay stop or yard, first on the way or behind the vehicles standing queued for it.
};

/**
 * Whether the vehicles standing in the lane on from @p tile, heading @p heading, queue for a full bay stop or yard just
 * behind them, so that stop holds the way out (HasExitRoom).
 */
static bool QueueEndsAtFullBay(const RoadVehicle *v, TileIndex tile, DiagDirection heading)
{
	for (int i = 0; i < 2 * EXIT_LOOKAHEAD_TILES; i++) {
		const TileIndex next = TileBeside(tile, heading);
		if (next == INVALID_TILE) return false;
		if (IsBayRoadStopTile(next)) {
			const RoadStop *rs = RoadStop::GetByTile(next, GetRoadStopType(next));
			return GetBayRoadStopDir(next) == ReverseDiagDir(heading) && (!rs->HasFreeBay() || rs->IsEntranceBusy());
		}
		if (IsRoadYardTile(next) && heading == ReverseDiagDir(GetRoadYardFacing(next))) return YardTileTaken(next, v->First());
		if (!IsNormalRoadTile(next) || IsRoadLightTile(next)) return false;
		const std::optional<DiagDirection> onward = SingleWayOn(next, heading);
		if (!onward.has_value()) return false;
		const DiagDirection from_us = ReverseDiagDir(heading);
		auto stands_in_lane = [&](const RoadVehicle *u) {
			const std::optional<Trackdir> td = PartTrackdir(u);
			if (!td.has_value() || IsReversingRoadTrackdir(*td) || TrackdirEntryArm(*td) != from_us) return false;
			const RoadVehicle *front = u->First();
			return front != v->First() && front->cur_speed * 4 < front->vcache.cached_max_speed;
		};
		if (std::ranges::none_of(VehiclesOnTile<VehicleType::Road>(next), stands_in_lane)) return false;
		tile = next;
		heading = *onward;
	}
	return false;
}

/**
 * Whether the lane a vehicle leaves a lit tile by has room for all of it after the vehicles ahead, so it never stops
 * inside, and if not, whether a full bay stop or yard holds it. A moving vehicle ahead can only stop behind something: a standing vehicle, a vehicle in a road stop, a
 * drive-through stop where a vehicle loads, a lit junction, a zebra with a walk turn due, a level crossing or a full bay
 * stop, or the edge of a junction without lights. So the moving ones close up behind the nearest of those, and the room
 * is what they leave. Where they fill the way looked along, it looks on, up to twice that room past a green zebra or
 * the edge, for what they close up behind. A lay-by the vehicle drives past counts as plain road. Past a road that is not plain, moving
 * vehicles count as driving on. On a junction scene @p inner with arms @p inner_arms, the way out by @p inner_out holds on
 * @p tile, and the stack also takes the vehicles on J and those let in on its other hold tiles that leave by it or by an
 * unknown way. Two lights always leave room for the longest vehicle between them (ArmRoomError), so the first light ahead
 * is a stop line like any other.
 */
static ExitRoom HasExitRoom(const RoadVehicle *v, TileIndex tile, DiagDirection out, TileIndex inner = INVALID_TILE, DiagDirection inner_out = DiagDirection::Invalid, const RoadLightArms *inner_arms = nullptr)
{
	const int need = ExitNeed(v);
	bool any_vehicle = false;
	int stack = 0;
	int fronts_out = 0;
	static std::vector<const RoadVehicle *> trams_ahead;
	trams_ahead.clear();
	auto note_tram = [&](const RoadVehicle *u) {
		if (RoadTypeIsTram(u->roadtype) && u->First() != v->First()) trams_ahead.push_back(u->First());
	};
	auto stack_part = [&](const RoadVehicle *u) {
		stack += QueuedLength(u);
		if (u->IsFrontEngine()) fronts_out++;
		any_vehicle = true;
		note_tram(u);
	};
	/* A box's way out is a slot, which a part on either tile reaches by its own edge or across the joint. */
	const TileIndex partner = inner != INVALID_TILE && inner_arms != nullptr ? BoxPartner(inner) : INVALID_TILE;
	if (partner != INVALID_TILE) {
		for (TileIndex on : {inner, partner}) {
			for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(on)) {
				const std::optional<Trackdir> td = PartTrackdir(u);
				if (!td.has_value() || IsReversingRoadTrackdir(*td)) continue;
				if (BoxWayOut(u, *inner_arms, on, TrackdirToExitdir(*td), td, DiagDirection::Invalid) == inner_out) stack_part(u);
			}
		}
	}
	/* J holding its own arm out is @p tile, counted once. */
	const TileIndex inner_apart = inner == tile || partner != INVALID_TILE ? INVALID_TILE : inner;
	const TileIndex tile_apart = partner != INVALID_TILE && (tile == inner || tile == partner) ? INVALID_TILE : tile;
	for (const auto &[on, way] : {std::pair{inner_apart, inner_out}, std::pair{tile_apart, out}}) {
		if (on == INVALID_TILE) continue;
		/* A turn on the hold tile past J sweeps the lane out, either way round. */
		const bool beside_inner = on == tile && inner != INVALID_TILE;
		for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(on)) {
			const std::optional<Trackdir> td = PartTrackdir(u);
			if (!td.has_value()) continue;
			const bool turns_here = beside_inner && IsReversingRoadTrackdir(*td) && u->First() != v->First();
			if (!turns_here && (IsReversingRoadTrackdir(*td) || TrackdirExitArm(*td) != way)) continue;
			if (on == inner && ZebraWaiterBehind(v, u, inner_arms)) continue;
			stack_part(u);
		}
	}
	if (inner_arms != nullptr && inner != INVALID_TILE) {
		/* A zebra's lines lie on the zebra, counted above, and on the tile before, where parts let in may be ahead. */
		const bool zebra = IsZebraRoadBits(inner);
		for (const SceneHoldLine &line : SceneHoldLinesOf(inner, *inner_arms)) {
			if (line.hold == tile && !zebra) continue;
			const DiagDirection in = ReverseDiagDir(line.stop.slot);
			/* Parts farther from J than the asking front in its lane on its own stretch queue behind it. */
			const std::optional<int> asker_from = OnStretch(line, v->tile) ? std::optional<int>(UnitsFromScene(line, v->tile, v->x_pos, v->y_pos)) : std::nullopt;
			for (TileIndex on : StretchTiles(line)) {
				if (on == INVALID_TILE || (zebra && on == inner)) continue;
				for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(on)) {
					if (u->First() == v->First() || !LetInOnHold(u, line)) continue;
					if (asker_from.has_value() && u->overtaking == v->overtaking && UnitsFromScene(line, on, u->x_pos, u->y_pos) > *asker_from) continue;
					const DiagDirection way = SceneMoveOut(u, inner, in, &line);
					if (way == inner_out || way == in) stack_part(u);
				}
			}
		}
		/* Fronts let in at the edge of the junction before an arm drive on into J, ahead of all but those behind the asking front there. */
		for (DiagDirection slot : ARMS) {
			const TileIndex before = NoWaitTileBefore(*inner_arms, slot);
			if (before == INVALID_TILE) continue;
			const DiagDirection edge = ReverseDiagDir((*inner_arms)[to_underlying(slot)].side);
			for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(before)) {
				if (u->First() == v->First() || !MovesInFromBefore(u, (*inner_arms)[to_underlying(slot)])) continue;
				if (v->tile == before && StandsFartherFromEdge(u, v, edge)) continue;
				const DiagDirection way = CachedWayOut(u, inner, slot);
				if (way != inner_out && way != slot) continue;
				for (const RoadVehicle *part = u; part != nullptr; part = part->Next()) stack_part(part);
			}
		}
	}

	struct MovingPart {
		int rear;
		int length;
	};
	static std::vector<MovingPart> moving;
	moving.clear();
	int limit = EXIT_LOOKAHEAD_TILES * TILE_SIZE;
	bool stop_ahead = false;
	/* Why the nearest stop holds the way, and past a standing vehicle there, the tile it stands on and the way on. */
	ExitRoom stop_why = ExitRoom::Blocked;
	TileIndex queue_tile = INVALID_TILE;
	DiagDirection queue_on = DiagDirection::Invalid;
	auto stop_at = [&](int at, ExitRoom why = ExitRoom::Blocked) {
		if (!stop_ahead || at < limit) {
			stop_why = why;
			queue_tile = INVALID_TILE;
		}
		limit = std::min(limit, at);
		stop_ahead = true;
	};
	DiagDirection heading = out;
	TileIndex next = tile;
	/* Where a green zebra's stop line lies on the way, which lets in only vehicles with room past the zebra, or -1. */
	int zebra_at = -1;
	int zebra_past = -1;
	/* The zebra tile ahead whose stop line lay on the tile before, counted there. */
	int zebra_due = -1;
	/* Frames driven on the tile last looked along, short on a piece's chord or a joint's corner, so the room is what a queue fills. */
	int step = 0;
	for (int dist = 0; dist < limit; dist += step) {
		step = TILE_SIZE;
		next = TileBeside(next, heading);
		if (next == INVALID_TILE || IsLevelCrossingTile(next)) {
			stop_at(dist);
			break;
		}
		const std::optional<DiagDirection> onward = IsNormalRoadTile(next) || IsDriveThroughStopTile(next) ? SingleWayOn(next, heading) : std::nullopt;
		if (onward.has_value()) step = RoadWayFrames(GetRoadTramType(v->roadtype), next, heading, *onward);
		int green_zebra_line;
		std::optional<RoadLightStop> arm_stop;
		const std::optional<int> held_at = LitTileHoldsBack(next, heading, ReachTicks(v, TILE_SIZE + dist), green_zebra_line, arm_stop);
		if (held_at == 0) {
			stop_at(dist);
			break;
		}
		const bool zebra_line_here = green_zebra_line >= 0 && zebra_due != dist;
		if (zebra_line_here) {
			/* Room is reckoned past one green zebra only, so a second one in a row is a stop line. */
			if (zebra_at >= 0) {
				stop_at(dist + std::max(0, green_zebra_line));
				break;
			}
			const bool on_zebra = IsRoadLightTile(next);
			const int zebra_tile = on_zebra ? dist : dist + step;
			zebra_at = dist + std::max(0, green_zebra_line);
			zebra_due = on_zebra ? -1 : zebra_tile;
			zebra_past = on_zebra ? dist + step : zebra_tile + TILE_SIZE;
			limit = std::max<int>(limit, zebra_tile + (1 + EXIT_LOOKAHEAD_TILES) * TILE_SIZE);
		}
		if (IsBayRoadStopTile(next)) {
			/* A bay stop's entrance takes one vehicle at a time, so a vehicle drives straight in only while the stop has a
			 * free bay, its entrance is clear and nobody ahead is heading in. Otherwise it queues before the stop. */
			const RoadStop *rs = RoadStop::GetByTile(next, GetRoadStopType(next));
			const bool heading_in = fronts_out > 0 || !moving.empty();
			if (GetBayRoadStopDir(next) != ReverseDiagDir(heading) || !rs->HasFreeBay() || rs->IsEntranceBusy() || heading_in) {
				any_vehicle = true;
				stop_at(dist, GetBayRoadStopDir(next) == ReverseDiagDir(heading) ? ExitRoom::FullBay : ExitRoom::Blocked);
			}
			break;
		}
		if (IsRoadYardTile(next) && heading == ReverseDiagDir(GetRoadYardFacing(next)) && YardTileTaken(next, v->First())) {
			/* The controller holds a front at a yard's edge on the same test, so it would stand in the junction. */
			any_vehicle = true;
			stop_at(dist, ExitRoom::FullBay);
			break;
		}
		const DiagDirection from_us = ReverseDiagDir(heading);
		const bool through_stop = IsDriveThroughStopTile(next);
		/* A lay-by the vehicle drives past is open road: a vehicle loading in it is off the lane, and only those calling
		 * there stop. One done loading pulls out at the first gap (PullOutOfLayBy), so it stands in the lane already. A tram
		 * ahead calling there stops in the lane, since trams never pull in. */
		auto tram_calls = [next](const RoadVehicle *tram) { return CallsAtLayBy(tram, next); };
		const bool passes = through_stop && IsLayByTile(next) && !CallsAtLayBy(v, next) && std::ranges::none_of(trams_ahead, tram_calls);
		for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(next)) {
			const std::optional<Trackdir> td = PartTrackdir(u);
			if (!td.has_value() || IsReversingRoadTrackdir(*td) || TrackdirEntryArm(*td) != from_us) continue;
			const RoadVehicle *front = u->First();
			if (passes && front->layby_station != StationID::Invalid() && front->current_order.IsAnyLoadingType()) continue;
			any_vehicle = true;
			note_tram(u);
			const int rear = dist + u->frame - u->gcache.cached_veh_length;
			const bool stops_here = through_stop && (!passes || CallsAtLayBy(front, next));
			const bool standing = front->cur_speed * 4 < front->vcache.cached_max_speed || stops_here;
			if (standing) {
				const bool sets_room = !stop_ahead || rear < limit;
				stop_at(rear);
				if (sets_room && onward.has_value() && !stops_here) {
					queue_tile = next;
					queue_on = *onward;
				}
			} else {
				moving.push_back({rear, QueuedLength(u)});
			}
		}
		/* Moving vehicles that fill the way looked along close up behind a stop further on, so look on until it shows. */
		int moving_length = 0;
		for (const MovingPart &part : moving) moving_length += part.length;
		const int room_start = zebra_at >= 0 ? zebra_past : 0;
		const int room_most = room_start + 2 * EXIT_LOOKAHEAD_TILES * static_cast<int>(TILE_SIZE);
		const bool looked_to_limit = dist + step >= limit;
		if (!stop_ahead && looked_to_limit && limit < room_most && stack + moving_length + need > limit - room_start) {
			limit += TILE_SIZE;
		}
		/* An arm holding on the tile queues its vehicles before its stop line there. */
		if (held_at.has_value()) {
			stop_at(dist + *held_at);
			break;
		}
		if (through_stop && !passes) stop_at(dist + RVC_DRIVE_THROUGH_STOP_FRAME);
		if (!IsNormalRoadTile(next) && !through_stop) break;
		if (IsNormalRoadTile(next)) {
			RoadBits own_bits = GetRoadBits(next, GetRoadTramType(v->roadtype));
			own_bits.Reset(DiagDirToRoadBits(from_us));
			/* A dead end, a tram's track end on a road going on too, or one ending at the edge we come in by, where the turn
			 * sweeps to that edge: one there in the way leaves no room to turn, and a long one would wait with its tail in J. */
			const bool dead_end = own_bits.None();
			auto in_the_way = [&](const RoadVehicle *u) {
				if (u->First() == v->First()) return false;
				/* One of the same type there still heading in turns on it too. */
				if (GetRoadTramType(u->roadtype) == GetRoadTramType(v->roadtype)) return true;
				const std::optional<Trackdir> td = PartTrackdir(u);
				return td.has_value() && (IsReversingRoadTrackdir(*td) || TrackdirToExitdir(*td) == from_us);
			};
			/* A tram turning back there comes out in our lane ahead of us. */
			if ((dead_end && std::ranges::any_of(VehiclesOnTile<VehicleType::Road>(next), in_the_way)) || TramTurnsIntoLane(v, next, heading)) {
				any_vehicle = true;
				stop_at(dist);
				break;
			}
		}
		if (!onward.has_value()) {
			/* A junction with no light lets them in only past its own traffic, so any ahead, on J too, may stand at its edge. At a dead end they turn and drive on. */
			RoadBits ahead_bits = IsNormalRoadTile(next) ? GetRoadBits(next, GetRoadTramType(v->roadtype)) : RoadBits{};
			ahead_bits.Reset(DiagDirToRoadBits(ReverseDiagDir(heading)));
			if (any_vehicle && ahead_bits.Count() >= 2) stop_at(dist);
			break;
		}
		heading = *onward;
	}
	auto queued = [&](int up_to) {
		int total = stack;
		for (const MovingPart &part : moving) {
			if (part.rear < up_to) total += part.length;
		}
		return total;
	};
	auto fits = [&]() {
		/* A vehicle always fits an empty way, however long it is or however short the way. */
		if (!any_vehicle || !stop_ahead) return true;
		if (zebra_at < 0 || limit <= zebra_at) return limit - queued(limit) >= need;
		/* Past a green zebra everyone ahead must fit beyond it, or the zebra holds back the last of them before it. */
		if (limit - zebra_past - queued(limit) >= need) return true;
		return zebra_at - queued(zebra_at) >= need;
	};
	if (fits()) return ExitRoom::Room;
	if (stop_why == ExitRoom::FullBay) return ExitRoom::FullBay;
	return queue_tile != INVALID_TILE && QueueEndsAtFullBay(v, queue_tile, queue_on) ? ExitRoom::FullBay : ExitRoom::Blocked;
}

static bool IsWaiting(const RoadLight &light, uint arm, ScaledTickCounter now)
{
	return light.wait_since[arm] != 0 && light.last_ask[arm] + ASK_WINDOW_TICKS >= now;
}

/** The move the vehicle waiting at arm @p arm of @p light last asked for (LetsInMove). */
static RoadLightMove WaitingMove(const RoadLight &light, uint arm)
{
	const DiagDirection in = static_cast<DiagDirection>(arm);
	const bool edge_turn = HasBit(light.wait_edge, arm);
	return {in, HasBit(light.wait_trip, arm) ? in : light.wait_exit[arm], VehicleID::Invalid(), edge_turn, edge_turn};
}

/** Whether arm @p arm of lit tile @p tile has a front that can go in: one waiting with room, or with none waiting one coming, as those behind a waiter with no room queue behind it. */
static bool ArmCanGo(TileIndex tile, const RoadLight &light, uint arm, ScaledTickCounter now)
{
	if (IsWaiting(light, arm, now)) return !HasBit(light.wait_room, arm);
	return HasVehicleComing(tile, static_cast<DiagDirection>(arm));
}

/** Whether a vehicle that can go in is at or near an arm, or went in just now, so a press lets it go first. */
static bool AnyVehicleClose(TileIndex tile, const RoadLight &light, RoadBits arms, ScaledTickCounter now)
{
	for (uint i = 0; i < 4; i++) {
		const DiagDirection arm = static_cast<DiagDirection>(i);
		if (!arms.Any(DiagDirToRoadBits(arm)) || light.hold == AxisOfArm(arm)) continue;
		if (ArmCanGo(tile, light, i, now)) return true;
	}
	const ScaledTickCounter last = std::max(light.last_entry[0], light.last_entry[1]);
	return now < last + ROAD_LIGHT_HOLD_TICKS;
}

/**
 * Moves a junction's hold on. A vehicle refused for crossing traffic inside for the maximum green holds the other road
 * red until its own road has nobody left who can go in (ArmCanGo), or until the held road has waited the maximum in turn.
 */
static void StepRoadLightHold(TileIndex tile, RoadLight &light, RoadBits arms, ScaledTickCounter now)
{
	if (light.hold == RoadLightAxis::None) {
		for (uint i = 0; i < 4; i++) {
			if (!IsWaiting(light, i, now) || HasBit(light.wait_room, i) || !HasBit(light.wait_conflict, i)) continue;
			if (now < light.wait_since[i] + ROAD_LIGHT_MAX_GREEN_TICKS) continue;
			light.hold = OtherAxis(AxisOfArm(static_cast<DiagDirection>(i)));
			light.hold_start = now;
			_road_light_stats.holds++;
			return;
		}
		return;
	}
	const RoadLightAxis turn = OtherAxis(light.hold);
	bool turn_wanted = false;
	bool held_waits = false;
	for (uint i = 0; i < 4; i++) {
		const DiagDirection arm = static_cast<DiagDirection>(i);
		if (!arms.Any(DiagDirToRoadBits(arm))) continue;
		if (AxisOfArm(arm) == turn) {
			if (ArmCanGo(tile, light, i, now)) turn_wanted = true;
		} else if (IsWaiting(light, i, now) && !HasBit(light.wait_room, i)) {
			held_waits = true;
		}
	}
	if (!turn_wanted && now >= light.last_entry[AxisIndex(turn)] + ROAD_LIGHT_HOLD_TICKS) {
		light.hold = RoadLightAxis::None;
		return;
	}
	if (held_waits && now >= light.hold_start + ROAD_LIGHT_MAX_GREEN_TICKS) {
		light.hold = turn;
		light.hold_start = now;
		_road_light_stats.flips++;
	}
}

static void StartWalkTurn(RoadLight &light, ScaledTickCounter now)
{
	light.phase = RoadLightPhase::Walk;
	light.phase_end = now + ROAD_LIGHT_WALK_TICKS;
	light.press_pending = false;
	_road_light_stats.walk_turns++;
	_road_light_stats.longest_press_wait = std::max(_road_light_stats.longest_press_wait, now - light.first_press);
	if (light.last_walk_end != 0) _road_light_stats.shortest_walk_gap = std::min(_road_light_stats.shortest_walk_gap, now - light.last_walk_end);
}

/** The arms of lit tile @p tile by slot: its road bits, or a two-tile box's slots that carry road. */
static RoadBits LightArmBits(TileIndex tile)
{
	const std::optional<RoadLightArms> box_arms = BoxArmsOf(tile);
	if (!box_arms.has_value()) return GetAllRoadBits(tile);
	RoadBits bits{};
	for (DiagDirection slot : ARMS) {
		if ((*box_arms)[to_underlying(slot)].box != INVALID_TILE) bits.Set(DiagDirToRoadBits(slot));
	}
	return bits;
}

/** Redraws the junction tiles of lit tile @p tile, both of a two-tile box, whose lamps changed. */
static void MarkLampsDirty(TileIndex tile)
{
	MarkTileDirtyByTile(tile);
	if (BoxPartner(tile) != INVALID_TILE) MarkTileDirtyByTile(BoxPartner(tile));
}

/** Moves a light on to tick @p now: serves a waiting press with a walk turn, and moves a junction's hold. */
static void StepRoadLight(TileIndex tile, RoadLight &light, ScaledTickCounter now)
{
	const uint64_t before = LightFingerprint(tile, light);
	const RoadBits arms = LightArmBits(tile);
	const bool zebra = IsZebraBits(arms);
	/* A junction cut down to a straight road keeps no hold, which would refuse its one road for good. */
	if (zebra) light.hold = RoadLightAxis::None;
	if (light.phase == RoadLightPhase::Rest && light.press_pending && now >= light.last_walk_end + ROAD_LIGHT_WALK_GAP_TICKS) {
		light.phase = RoadLightPhase::Keep;
		light.phase_end = now + ROAD_LIGHT_KEEP_TICKS;
	}
	if (light.phase == RoadLightPhase::Keep && (now >= light.phase_end || !AnyVehicleClose(tile, light, arms, now))) {
		light.phase = zebra ? RoadLightPhase::Clear : RoadLightPhase::Amber;
		light.phase_end = now + (zebra ? ROAD_LIGHT_CLEAR_MAX_TICKS : ROAD_LIGHT_AMBER_TICKS);
	}
	if (light.phase == RoadLightPhase::Amber && now >= light.phase_end) {
		light.phase = RoadLightPhase::Clear;
		light.phase_end = now + ROAD_LIGHT_CLEAR_MAX_TICKS;
	}
	/* A walk turn takes no road's turn: its amber, clear and walk move the hold's start on, so its turn stays whole. */
	if (light.phase == RoadLightPhase::Clear) {
		const ScaledTickCounter off_green = ROAD_LIGHT_AMBER_TICKS + now + ROAD_LIGHT_CLEAR_MAX_TICKS - light.phase_end;
		if (!AnyVehicleInside(tile)) {
			if (light.hold != RoadLightAxis::None) light.hold_start += off_green;
			StartWalkTurn(light, now);
		} else if (now >= light.phase_end) {
			if (light.hold != RoadLightAxis::None) light.hold_start += off_green;
			/* A vehicle stopped inside would keep every arm red for good. The press stays for the next try. */
			light.phase = RoadLightPhase::Rest;
			light.last_walk_end = now;
			if (_road_light_stats.clear_giveup_tile == INVALID_TILE) _road_light_stats.clear_giveup_tile = tile;
			_road_light_stats.clear_giveups++;
		}
	}
	if (light.phase == RoadLightPhase::Walk && now >= light.phase_end) {
		if (light.hold != RoadLightAxis::None) light.hold_start += now + ROAD_LIGHT_WALK_TICKS - light.phase_end;
		light.phase = RoadLightPhase::Rest;
		light.last_walk_end = now;
	}
	if (!zebra && (light.phase == RoadLightPhase::Rest || light.phase == RoadLightPhase::Keep)) StepRoadLightHold(tile, light, arms, now);
	const uint64_t after = LightFingerprint(tile, light);
	if (after != before) DigestLightChange(after ^ now);
}

/** A walker reaches a lit tile now. A walk turn under way serves it, else the next one does. */
static void ArrivePress(TileIndex tile, RoadLight &light, ScaledTickCounter now)
{
	_road_light_stats.presses++;
	if (light.phase == RoadLightPhase::Walk || light.press_pending) return;
	light.press_pending = true;
	light.first_press = now;
	WakeRoadLight(tile, light);
	DigestLightChange(LightFingerprint(tile, light) ^ now);
}

/** Notes a walker due at a light at tick @p at, in its ring of press buckets, or now when it is due in this bucket. */
static void QueuePress(TileIndex tile, RoadLight &light, ScaledTickCounter at, ScaledTickCounter now)
{
	const uint64_t bucket = at / ROAD_LIGHT_PRESS_BUCKET_TICKS;
	const uint64_t now_bucket = now / ROAD_LIGHT_PRESS_BUCKET_TICKS;
	if (bucket <= now_bucket) {
		ArrivePress(tile, light, now);
		return;
	}
	if (bucket - now_bucket >= ROAD_LIGHT_PRESS_BUCKETS) {
		_road_light_stats.dropped_presses++;
		return;
	}
	const uint slot = bucket % ROAD_LIGHT_PRESS_BUCKETS;
	uint64_t &word = light.presses[slot / 64];
	const uint64_t bit = 1ULL << (slot % 64);
	if ((word & bit) != 0) return;
	word |= bit;
	_press_wakes[slot].push_back({tile, &light});
	DigestLightChange((static_cast<uint64_t>(tile.base()) << 32) ^ bucket);
}

/** Presses the light on @p tile at tick @p at, as a walker reaching it then does. */
void PressRoadLight(TileIndex tile, ScaledTickCounter at)
{
	auto it = _road_lights.find(tile);
	if (it == _road_lights.end() || !CanHaveRoadLights(tile)) return;
	QueuePress(tile, it->second, at, _scaled_tick_counter);
}

/**
 * Presses the lit tiles one straight leg of a walk crosses. A leg crosses a lit tile when the lit tile's road runs
 * across the leg's line there, or reaches it from the next line on either side, since a walker heads for the crossing
 * nearest its way.
 * @param along_x Whether the leg runs along x.
 * @param line The leg's row, or its column when it runs along y.
 * @param a Where it starts along its line.
 * @param b Where it ends.
 * @param walked Tiles walked before the leg, 0 for the first leg, whose start is the walker's own tile.
 * @param ticks_per_tile Walking pace.
 * @param now The walk's start.
 * @return Whether it pressed any.
 */
static bool PressLeg(bool along_x, uint line, uint a, uint b, uint walked, uint ticks_per_tile, ScaledTickCounter now)
{
	const uint horizon_tiles = ROAD_LIGHT_PRESS_BUCKETS * ROAD_LIGHT_PRESS_BUCKET_TICKS / ticks_per_tile;
	if (a == b || walked >= horizon_tiles) return false;
	/* The tiles strictly between its ends, and for a second leg also its start, the corner where the walker turns. */
	const bool with_start = walked > 0;
	const uint first = a < b ? (with_start ? a : a + 1) : b + 1;
	const uint last = a < b ? b - 1 : (with_start ? a : a - 1);
	if (first > last) return false;
	const uint line_max = along_x ? Map::MaxY() : Map::MaxX();
	const std::vector<LitTile> &index = along_x ? _lit_rows : _lit_columns;
	const uint32_t line_stride = along_x ? Map::SizeX() : Map::SizeY();
	/* On a line beside the leg's own, only the arm facing the leg's line reaches it. */
	const RoadBits across_own = along_x ? ROAD_Y : ROAD_X;
	const RoadBits across_before = along_x ? ROAD_SE : ROAD_SW;
	const RoadBits across_after = along_x ? ROAD_NW : ROAD_NE;
	bool pressed = false;
	for (uint l = line == 0 ? 0 : line - 1; l <= std::min(line + 1, line_max); l++) {
		const RoadBits across = l < line ? across_before : (l > line ? across_after : across_own);
		const uint32_t key_first = l * line_stride + first;
		const uint32_t key_last = l * line_stride + last;
		for (auto it = std::ranges::lower_bound(index, key_first, {}, &LitTile::key); it != index.end() && it->key <= key_last; ++it) {
			if (!IsNormalRoadTile(it->tile) || !GetAllRoadBits(it->tile).Any(across) || !CanHaveRoadLights(it->tile)) continue;
			const uint at = along_x ? TileX(it->tile) : TileY(it->tile);
			const uint tiles = walked + (std::max(at, a) - std::min(at, a));
			if (tiles >= horizon_tiles) {
				_road_light_stats.dropped_presses++;
				continue;
			}
			QueuePress(it->lit, *it->light, now + tiles * ticks_per_tile, now);
			pressed = true;
		}
	}
	return pressed;
}

/**
 * Presses every lit tile a walk crosses at the tick the walker gets there. The walk runs along x then y, or y then x,
 * as WalkTicks times it by its tile count along each.
 * @param from Where the walk starts, now.
 * @param to Where it ends.
 * @param x_first Whether it runs along x first.
 * @param ticks_per_tile Walking pace.
 */
void PressRoadLightsAlongWalk(TileIndex from, TileIndex to, bool x_first, uint ticks_per_tile)
{
	if (from >= Map::Size() || to >= Map::Size()) return;
	const bool timed = _road_light_stats.counting;
	const auto started = timed ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
	const ScaledTickCounter now = _scaled_tick_counter;
	const uint fx = TileX(from);
	const uint fy = TileY(from);
	const uint tx = TileX(to);
	const uint ty = TileY(to);
	const uint dx = std::max(fx, tx) - std::min(fx, tx);
	const uint dy = std::max(fy, ty) - std::min(fy, ty);
	bool pressed = false;
	if (x_first) {
		pressed |= PressLeg(true, fy, fx, tx, 0, ticks_per_tile, now);
		pressed |= PressLeg(false, tx, fy, ty, dx, ticks_per_tile, now);
	} else {
		pressed |= PressLeg(false, fx, fy, ty, 0, ticks_per_tile, now);
		pressed |= PressLeg(true, ty, fx, tx, dy, ticks_per_tile, now);
	}
	if (pressed) _road_light_stats.walks++;
	if (!timed) return;
	_road_light_stats.walk_calls++;
	_road_light_stats.walk_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - started).count();
}

/** Whether a lit tile lies in @p area. */
static bool AnyLitTileIn(const TileArea &area)
{
	for (uint y = TileY(area.tile); y < TileY(area.tile) + area.h; y++) {
		const uint32_t first = TileXY(TileX(area.tile), y).base();
		auto it = std::ranges::lower_bound(_lit_rows, first, {}, &LitTile::key);
		if (it != _lit_rows.end() && it->key < first + area.w) return true;
	}
	return false;
}

/** The road arm a step between two quarters of one tile passes, as the walk graph reads it: along x the arm on the quarters' side of y, along y the one on their side of x. */
static RoadBits QuarterStepArm(uint8_t from, uint8_t to)
{
	/* A diagonal step walks along a lone piece's kerb and crosses no arm. */
	if ((from ^ to) == 3) return ROAD_NONE;
	const bool along_x = ((from ^ to) & 1) != 0;
	if (along_x) return (from & 2) == 0 ? ROAD_NW : ROAD_SE;
	return (from & 1) == 0 ? ROAD_NE : ROAD_SW;
}

/**
 * Collects the lit tiles a walk between a stop and a place its walk zone reaches crosses, each with the half tiles walked when the walker gets there.
 * The walk follows one shortest way over the walk graph (TraceWalkZoneWay), and crosses a lit tile where that way steps across one of the tile's road
 * arms, never where it only walks beside the road.
 * @param zone The stop's walk zone.
 * @param distant The tile of the place the walk starts or ends at, one the zone reaches.
 * @param to_stop Whether the walk runs from @p distant to the stop, else from the stop to @p distant.
 * @param[out] crossings The lit tiles crossed, in walking order, with the half tiles walked to each.
 */
void ZoneWalkLitCrossings(const WalkZone &zone, TileIndex distant, bool to_stop, std::vector<std::pair<TileIndex, uint>> &crossings)
{
	crossings.clear();
	if (!AnyLitTileIn(zone.area)) return;
	static std::vector<WalkWayQuarter> way;
	TraceWalkZoneWay(zone, distant, way);
	if (_road_light_stats.counting) _road_light_stats.zone_traces++;
	const uint walked = way.empty() ? 0 : way.back().halves;
	for (size_t first = 0; first < way.size();) {
		/* The run of quarters on one tile, and whether a step within it crosses an arm of the tile's road. */
		const TileIndex tile = way[first].tile;
		size_t last = first;
		bool crosses = false;
		while (last + 1 < way.size() && way[last + 1].tile == tile) {
			crosses |= IsNormalRoadTile(tile) && GetAllRoadBits(tile).Any(QuarterStepArm(way[last].corner, way[last + 1].corner));
			last++;
		}
		/* A crosswalk on a tile a junction scene holds on belongs to the scene's light. */
		const TileIndex lit = !crosses ? INVALID_TILE : (IsRoadLightTile(tile) ? LightKeyTile(tile) : SceneHeldOn(tile, true));
		if (lit != INVALID_TILE) crossings.emplace_back(lit, to_stop ? way[first].halves : walked - way[last].halves);
		first = last + 1;
	}
	if (!to_stop) std::ranges::reverse(crossings);
}

/**
 * Presses the lit tiles a walk between a stop and a place its walk zone reaches crosses (ZoneWalkLitCrossings), at the tick the walker gets to each.
 * @param zone The stop's walk zone.
 * @param distant The tile of the place the walk starts or ends at, one the zone reaches.
 * @param to_stop Whether the walk runs from @p distant to the stop, else from the stop to @p distant.
 * @param ticks_per_tile Walking pace.
 */
void PressRoadLightsAlongZoneWalk(const WalkZone &zone, TileIndex distant, bool to_stop, uint ticks_per_tile)
{
	const bool timed = _road_light_stats.counting;
	const auto started = timed ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
	const ScaledTickCounter now = _scaled_tick_counter;
	static std::vector<std::pair<TileIndex, uint>> crossings;
	ZoneWalkLitCrossings(zone, distant, to_stop, crossings);
	for (const auto &[tile, halves] : crossings) {
		auto it = _road_lights.find(tile);
		if (it != _road_lights.end()) QueuePress(tile, it->second, now + halves * ticks_per_tile / 2, now);
	}
	if (!crossings.empty()) _road_light_stats.walks++;
	if (!timed) return;
	const uint64_t ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - started).count();
	_road_light_stats.walk_calls++;
	_road_light_stats.walk_ns += ns;
	_road_light_stats.zone_walk_calls++;
	_road_light_stats.zone_walk_ns += ns;
}

/**
 * What the way out of lit tile @p tile by @p out leaves @p v (HasExitRoom), past the tile a junction scene's arm holds
 * on. With @p known_out false the vehicle may take any way out, so every one needs room.
 */
static ExitRoom LightExitRoom(const RoadVehicle *v, TileIndex tile, const RoadLightArms &arms, DiagDirection out, bool known_out)
{
	auto room_by = [&](DiagDirection way) {
		if (IsTramStubBeside(tile, way) && TramBoundForStub(tile, way, v->First())) return ExitRoom::Blocked;
		const RoadLightArm arm = MapArm(arms[to_underlying(way)]);
		if (arm.hold == INVALID_TILE || arm.hold == arm.box) {
			const TileIndex edge_tile = arm.box != INVALID_TILE ? arm.box : tile;
			return HasExitRoom(v, edge_tile, arm.box != INVALID_TILE ? arm.side : way, tile, way, &arms);
		}
		return HasExitRoom(v, arm.hold, arm.edge, tile, way, &arms);
	};
	if (known_out) return room_by(out);
	for (DiagDirection way : ARMS) {
		if (way == out || arms[to_underlying(way)].hold == INVALID_TILE) continue;
		const ExitRoom room = room_by(way);
		if (room != ExitRoom::Room) return room;
	}
	return ExitRoom::Room;
}

/**
 * Whether tram @p v has room for a round trip from lit tile @p tile onto the tram stub beside it by @p stub_way: nobody
 * else on the stub or bound for it, and room on every other way its track leaves the tile by.
 */
static bool StubRoundTripRoom(const RoadVehicle *v, TileIndex tile, const RoadLightArms &arms, DiagDirection stub_way)
{
	for (TileIndex on : TramStubTiles(tile, stub_way)) {
		if (on == INVALID_TILE) continue;
		for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(on)) {
			if (u->First() != v->First()) return false;
		}
	}
	static std::vector<RoadLightMove> inside;
	TileMoves(tile, inside);
	for (const RoadLightMove &m : inside) {
		if (m.by != v->index && (m.out == stub_way || (m.out == m.in && !m.turning))) return false;
	}
	const RoadBits track = GetAnyRoadBits(tile, RoadTramType::Tram, false);
	for (DiagDirection way : ARMS) {
		if (way == stub_way || !track.Any(DiagDirToRoadBits(way)) || arms[to_underlying(way)].hold == INVALID_TILE) continue;
		if (LightExitRoom(v, tile, arms, way, true) != ExitRoom::Room) return false;
	}
	return true;
}

/**
 * Whether the room past lit tile's way out @p out is promised to a front on another arm than @p arm that waited longer,
 * past ROAD_LIGHT_YIELD_TICKS, for room there, so the room it frees is its own. With @p known_out false the asker may take
 * any way out.
 */
static bool ExitPromised(const RoadLight &light, uint arm, DiagDirection out, bool known_out, ScaledTickCounter now)
{
	for (uint i = 0; i < 4; i++) {
		if (i == arm || !IsWaiting(light, i, now) || now < light.wait_since[i] + ROAD_LIGHT_YIELD_TICKS) continue;
		if (!HasBit(light.wait_room, i)) continue;
		if (HasBit(light.wait_trip, i) || HasBit(light.wait_edge, i) || to_underlying(light.wait_exit[i]) == i) continue;
		if (known_out ? light.wait_exit[i] != out : to_underlying(light.wait_exit[i]) == arm) continue;
		const bool waited_longer = light.wait_since[i] < light.wait_since[arm] || (light.wait_since[i] == light.wait_since[arm] && i < arm);
		if (waited_longer) return true;
	}
	return false;
}

/**
 * Whether the light lets a road vehicle into a lit tile: no walk turn is coming or under way, its road is not held for
 * the other's turn, no vehicle on the tile is on a path that crosses its own, no vehicle turning across it on its road
 * waited longer, and its way out has room for it. A vehicle that is not let in waits at the stop line and asks again
 * each tick.
 * @param v Front of the vehicle.
 * @param stop The stop line it is at (RoadLightStopAt).
 * @param entered Tile it would enter, the lit tile or one a junction scene's arm holds on.
 * @param out Edge it leaves the lit tile by.
 * @param known_out Whether @p out is known, else it may take any way out.
 * @param[out] awaits_bay Set to whether its known way out is held by a full bay stop or yard (RoadLightAnswer::awaits_bay).
 * @param edge_turn Whether it asks for a turn back on the tile it is on, short of the lit tile (RoadLightMove::edge_turn).
 * @return Whether it can go in.
 */
static bool LetsInMove(const RoadVehicle *v, const RoadLightStop &stop, TileIndex entered, DiagDirection out, bool known_out, bool &awaits_bay, bool edge_turn = false)
{
	awaits_bay = false;
	const TileIndex tile = stop.lit;
	RoadLight &light = _road_lights.find(tile)->second;
	const ScaledTickCounter now = _scaled_tick_counter;
	const DiagDirection in = ReverseDiagDir(stop.slot);
	const std::optional<RoadLightArms> arms = GetRoadLightArms(tile);
	if (!arms.has_value()) return true;
	/* A tram back from a stub beside the tile was let in for its way back with its way in (AddStubTramMoves). Wholly out
	 * of the tile it waits out a walk turn at its line, so its trip there holds no Clear. */
	const bool tram = RoadTypeIsTram(v->roadtype);
	if (tram && IsTramStubBeside(tile, in)) {
		WakeRoadLight(tile, light);
		if (light.phase == RoadLightPhase::Walk) return false;
		return light.phase != RoadLightPhase::Clear || AnyVehicleInside(tile, v->First());
	}
	/* One bound for a stub asks for the round trip at its line, as a U-turn with the stub to itself. */
	const bool round_trip = tram && out != in && IsTramStubBeside(tile, out);
	const RoadLightMove move{in, round_trip ? in : out, v->First()->index, edge_turn, edge_turn};
	/* A front let in at the edge of the junction before this arm goes on past a phase change or a waiter (RoadLightStopBefore). */
	const bool from_before = NoWaitTileBefore(*arms, move.in) == v->tile;
	WakeRoadLight(tile, light);

	const bool bay_way = known_out && !round_trip && move.out != move.in;
	/* An edge waiter ahead asks for this arm itself, so its follower leaves the arm's wait state to it. */
	if (StandsBehindAtLine(v, stop, entered, true)) {
		awaits_bay = bay_way && LightExitRoom(v, tile, *arms, move.out, true) == ExitRoom::FullBay;
		_road_light_stats.asks++;
		_road_light_stats.refused++;
		light.refused++;
		return false;
	}
	const uint arm = to_underlying(move.in);
	_road_light_stats.asks++;
	if (light.wait_since[arm] == 0 || light.last_ask[arm] + ASK_WINDOW_TICKS < now) light.wait_since[arm] = now;
	/* Both lanes of a one-way road ask for one arm, and the arm has no room while either lane lacks it. */
	const bool other_lane_blocked = light.last_ask[arm] == now && HasBit(light.wait_room, arm);
	light.last_ask[arm] = now;
	light.wait_exit[arm] = out;
	AssignBit(light.wait_trip, arm, round_trip);
	AssignBit(light.wait_edge, arm, move.edge_turn);
	/* Known before the step, so a vehicle with nowhere to go neither keeps a press waiting nor claims a turn. */
	const ExitRoom exit = round_trip ? (StubRoundTripRoom(v, tile, *arms, out) ? ExitRoom::Room : ExitRoom::Blocked) : LightExitRoom(v, tile, *arms, move.out, known_out);
	awaits_bay = bay_way && exit == ExitRoom::FullBay;
	const bool exit_room = exit == ExitRoom::Room;
	/* A front turning back is never refused for a promise, since one heading back off a dead end counts against that room. */
	const bool turns_back = known_out && move.out == move.in;
	/* A promise binds only while fronts go in, so a front clearing the tile for a walk turn is never held on it. */
	const bool flowing = light.phase == RoadLightPhase::Rest || light.phase == RoadLightPhase::Keep;
	const bool promised = flowing && !from_before && !turns_back && ExitPromised(light, arm, move.out, known_out, now);
	const bool room = exit_room && !promised && !StandsBehindAtLine(v, stop, entered, false);
	AssignBit(light.wait_room, arm, !room || other_lane_blocked);
	StepRoadLight(tile, light, now);

	auto refuse = [&]() {
		_road_light_stats.refused++;
		light.refused++;
		return false;
	};
	static std::vector<RoadLightMove> inside;
	TileMoves(tile, inside);
	/* A vehicle leaving a bay stop holds its entrance, where one inside can wait to drive in, and one waiting at a scene's
	 * edge stands on the crosswalk, so either can still go while the tile empties for a walk turn. */
	/* One that turned back on that junction never asked at its edge, so a walk turn holds it at J's edge. */
	const bool clears_way = (from_before && light.phase != RoadLightPhase::Walk) || (light.phase == RoadLightPhase::Clear && (IsBayRoadStopTile(v->tile) || WaitsAtEdgeOf(v, stop)));
	if (light.phase != RoadLightPhase::Rest && light.phase != RoadLightPhase::Keep && !clears_way) return refuse();
	/* A hold set before Clear lasts through it, and would keep the tile from emptying. */
	if (light.hold == AxisOfArm(move.in) && !clears_way) return refuse();
	for (const RoadLightMove &other : inside) {
		if (other.by == v->index || !MovesConflict(move, other)) continue;
		SetBit(light.wait_conflict, arm);
		return refuse();
	}
	ClrBit(light.wait_conflict, arm);
	/* A turner across oncoming traffic that waited long enough goes before the oncoming stream. */
	for (uint i = 0; i < 4 && !from_before; i++) {
		if (i == arm || !IsWaiting(light, i, now) || !HasBit(light.wait_conflict, i)) continue;
		const DiagDirection other = static_cast<DiagDirection>(i);
		if (AxisOfArm(other) != AxisOfArm(move.in)) continue;
		const bool waited_longer = light.wait_since[i] < light.wait_since[arm] || (light.wait_since[i] == light.wait_since[arm] && i < arm);
		if (waited_longer && now >= light.wait_since[i] + ROAD_LIGHT_YIELD_TICKS && MovesConflict(move, WaitingMove(light, i))) return refuse();
	}
	if (!room) return refuse();
	if (!known_out) {
		_road_light_stats.unknown_in++;
		for (uint i = 0; i < 4; i++) {
			if (i == arm || !IsWaiting(light, i, now)) continue;
			_road_light_stats.unknown_cross++;
			break;
		}
	}
	return true;
}

/** A print of the road on lit tile @p lit, its box partner, the tiles beside them and @p entered, for planbreak. */
static uint64_t PlanRoadsPrint(TileIndex lit, TileIndex entered)
{
	uint64_t print = 0;
	const auto add = [&](TileIndex t) {
		if (t == INVALID_TILE) return;
		const uint bits = GetAnyRoadBits(t, RoadTramType::Road).base() | (GetAnyRoadBits(t, RoadTramType::Tram).base() << 4);
		print = print * 1000003 + (static_cast<uint64_t>(t.base()) << 9) + (bits << 1) + (IsDriveThroughStopTile(t) ? 1 : 0);
	};
	add(entered);
	for (TileIndex box : {lit, BoxPartner(lit)}) {
		if (box == INVALID_TILE) continue;
		add(box);
		for (DiagDirection side : ARMS) add(TileBeside(box, side));
	}
	return print;
}

/** Notes, for the test console, the move front @p v asked @p stop's light for and whether it was let in (planbreak). */
static void NoteGrantedPlan(const RoadVehicle *v, const RoadLightStop &stop, TileIndex entered, DiagDirection out, bool known, bool lets_in)
{
	if (!_road_light_stats.counting) return;
	std::map<VehicleID, RoadLightGrantedPlan> &plans = _road_light_stats.granted_plans;
	const VehicleID id = v->First()->index;
	/* A tram asking mid-loop is read as a U-turn till it heads in, a move that crosses every other, whatever way it then takes. */
	const std::optional<Trackdir> td = PartTrackdir(v);
	const bool mid_turn = td.has_value() && IsReversingRoadTrackdir(*td);
	const RoadLightGrantedPlan plan{stop.lit, entered, ReverseDiagDir(stop.slot), out, known && !mid_turn, false, PlanRoadsPrint(stop.lit, entered)};
	auto it = plans.find(id);
	if (it != plans.end() && it->second.active) {
		Debug(misc, 0, "planbreak reask v {} lit {}x{} active {}>{} known {} asked {}>{} known {} entered {}x{} lets_in {} tick {}", id, TileX(it->second.lit), TileY(it->second.lit),
				to_underlying(it->second.in), to_underlying(it->second.out), it->second.known, to_underlying(plan.in), to_underlying(plan.out), known, TileX(entered), TileY(entered), lets_in, _scaled_tick_counter);
	}
	if (!lets_in) {
		if (it != plans.end() && !it->second.active) plans.erase(it);
		return;
	}
	const bool was_active = it != plans.end() && it->second.active && it->second.lit == stop.lit;
	plans[id] = plan;
	plans[id].active = was_active;
}

static void CountPlanBreak(const RoadVehicle *v, const RoadLightGrantedPlan &plan, const char *how, TileIndex from, TileIndex to, DiagDirection heading)
{
	const bool remapped = !_road_lights.contains(plan.lit) || plan.roads != PlanRoadsPrint(plan.lit, plan.entered);
	Debug(misc, 0, "planbreak {} v {} lit {}x{} granted {}>{} known {} entered {}x{} drove {}x{}->{}x{} heading {} remap {} tick {}", how, v->index, TileX(plan.lit), TileY(plan.lit), to_underlying(plan.in), to_underlying(plan.out),
			plan.known, TileX(plan.entered), TileY(plan.entered), TileX(from), TileY(from), TileX(to), TileY(to), to_underlying(heading), remapped, _scaled_tick_counter);
	if (remapped) {
		_road_light_stats.plan_remaps++;
		return;
	}
	_road_light_stats.plan_breaks++;
	if (_road_light_stats.plan_break_tile == INVALID_TILE) _road_light_stats.plan_break_tile = plan.lit;
}

void CountGrantedPlanStep(const RoadVehicle *v, TileIndex from, TileIndex to, DiagDirection heading, Trackdir dir)
{
	if (!_road_light_stats.counting || !v->IsFrontEngine()) return;
	std::map<VehicleID, RoadLightGrantedPlan> &plans = _road_light_stats.granted_plans;
	auto it = plans.find(v->index);
	if (it == plans.end() || !it->second.active) return;
	const RoadLightGrantedPlan plan = it->second;
	const TileIndex partner = BoxPartner(plan.lit);
	const auto on_j = [&](TileIndex t) { return t == plan.lit || (partner != INVALID_TILE && t == partner); };
	const bool granted_turn = plan.known && plan.out == plan.in;
	/* A tram's loop round its track end may run on J's tile or the one before, whichever it was asked from. */
	const bool tram = RoadTypeIsTram(v->roadtype);
	/* A tram's loop from J's far edge runs on the next tile, so it leaves J by that edge first. */
	if (IsReversingRoadTrackdir(dir) && !(on_j(from) && !on_j(to))) {
		plans.erase(it);
		const bool turned_on_j = on_j(from) || on_j(to);
		if (plan.known && !granted_turn) return CountPlanBreak(v, plan, "turned", from, to, heading);
		if (granted_turn && !tram && turned_on_j != on_j(plan.entered)) return CountPlanBreak(v, plan, "turnplace", from, to, heading);
		return;
	}
	if (on_j(from) && !on_j(to)) {
		plans.erase(it);
		const std::optional<RoadLightArms> arms = partner != INVALID_TILE ? GetRoadLightArms(plan.lit) : std::nullopt;
		DiagDirection out = heading;
		for (DiagDirection slot : ARMS) {
			if (arms.has_value() && (*arms)[to_underlying(slot)].box == from && (*arms)[to_underlying(slot)].side == heading) out = slot;
		}
		if (plan.known && out != plan.out) return CountPlanBreak(v, plan, granted_turn ? "through" : "out", from, to, heading);
		return;
	}
	if (!on_j(from) && on_j(to)) {
		if (granted_turn && !tram && !on_j(plan.entered)) {
			plans.erase(it);
			return CountPlanBreak(v, plan, "intoj", from, to, heading);
		}
		return;
	}
	if (!on_j(from) && !on_j(to) && DistanceManhattan(to, plan.lit) > DistanceManhattan(from, plan.lit)) {
		plans.erase(it);
		return CountPlanBreak(v, plan, "away", from, to, heading);
	}
}

/** The move front @p v asks the light at @p stop for, entering @p entered on @p trackdir (RoadLightLetsIn). */
struct AskedMove {
	DiagDirection out; ///< Its way out of J.
	bool known; ///< Whether that way is known.
	bool plan_known; ///< Whether it is known for the granted plan.
	bool edge_turn; ///< A road vehicle's turn back short of J heading in, asked as an edge turn.
};

/** The move front @p v asks for at @p stop, entering @p entered on @p trackdir. */
static AskedMove AskedMoveOf(const RoadVehicle *v, const RoadLightStop &stop, TileIndex entered, Trackdir trackdir)
{
	const TileIndex tile = stop.lit;
	const DiagDirection in = ReverseDiagDir(stop.slot);
	const std::optional<RoadLightArms> box_arms = BoxArmsOf(tile);
	const bool on_lit = entered == tile || (box_arms.has_value() && entered == BoxPartner(tile));
	/* A turn, wherever it is driven, asks as a U-turn at J's edge, the move the light counts a let-in turning front by. */
	const bool turns = IsReversingRoadTrackdir(trackdir);
	DiagDirection out = turns ? in : (on_lit ? TrackdirToExitdir(trackdir) : SceneMoveOut(v, tile, in));
	if (on_lit && box_arms.has_value() && !turns) out = BoxWayOut(v, *box_arms, entered, stop.heading, trackdir, in);
	const bool known = on_lit || turns || out != in;
	const std::optional<Trackdir> now_td = PartTrackdir(v);
	const bool heads_in = now_td.has_value() && !IsReversingRoadTrackdir(*now_td) && TrackdirToExitdir(*now_td) == stop.heading;
	const bool edge_turn = turns && heads_in && !on_lit && !RoadTypeIsTram(v->roadtype) && !HasRoadTypeTram(entered);
	/* A box way out BoxWayOut could not tell falls back to a U-turn, which crosses every move. */
	return {out, known, known && (turns || out != in || !box_arms.has_value()), edge_turn};
}

RoadLightAnswer RoadLightLetsIn(const RoadVehicle *v, const RoadLightStop &stop, TileIndex entered, Trackdir trackdir)
{
	const TileIndex tile = stop.lit;
	if (_road_lights.empty()) return {.lets_in = true};
	auto it = _road_lights.find(tile);
	if (it == _road_lights.end() || !CanHaveRoadLights(tile)) return {.lets_in = true};
	const AskedMove asked = AskedMoveOf(v, stop, entered, trackdir);
	RoadLightAnswer answer;
	answer.lets_in = LetsInMove(v, stop, entered, asked.out, asked.known, answer.awaits_bay, asked.edge_turn);
	NoteGrantedPlan(v, stop, entered, asked.out, asked.plan_known, answer.lets_in);
	return answer;
}

/**
 * Whether the backstop lets front @p v in at @p stop for move out @p out past the room check (RoadLightBackstopLetsIn).
 * It keeps the room into a bay or yard: one whose way out the ask found held by a full one (@p awaits_bay) stays out, as
 * a full one frees as its vehicle leaves through J, which a waiter held at its line keeps clear.
 * @param v Front of the vehicle.
 * @param stop The stop line it is at.
 * @param out Edge it leaves the lit tile by.
 * @param edge_turn Whether it asks for a turn back short of the lit tile (RoadLightMove::edge_turn).
 * @param awaits_bay Whether the ask found its way out held by a full bay stop or yard (RoadLightAnswer::awaits_bay).
 * @return Whether it can go in.
 */
static bool BackstopLetsInMove(const RoadVehicle *v, const RoadLightStop &stop, DiagDirection out, bool edge_turn, bool awaits_bay)
{
	const RoadLight &light = _road_lights.find(stop.lit)->second;
	const DiagDirection in = ReverseDiagDir(stop.slot);
	if ((light.phase != RoadLightPhase::Rest && light.phase != RoadLightPhase::Keep) || light.hold == AxisOfArm(in)) return false;
	if (awaits_bay) return false;
	const bool round_trip = RoadTypeIsTram(v->roadtype) && out != in && IsTramStubBeside(stop.lit, out);
	const RoadLightMove move{in, round_trip ? in : out, v->First()->index, edge_turn, edge_turn};
	static std::vector<RoadLightMove> inside;
	TileMoves(stop.lit, inside);
	for (const RoadLightMove &other : inside) {
		if (other.by == move.by) continue;
		/* One stopped by its owner never leaves, so traffic passes it as stock traffic does after its blocked backstop. */
		const RoadVehicle *other_front = RoadVehicle::Get(other.by)->First();
		if (other_front->vehstatus.Test(VehState::Stopped)) continue;
		if (MovesConflict(move, other)) return false;
	}
	return true;
}

bool RoadLightBackstopLetsIn(const RoadVehicle *v, const RoadLightStop &stop, TileIndex entered, Trackdir trackdir, bool awaits_bay)
{
	if (!_road_lights.contains(stop.lit) || !CanHaveRoadLights(stop.lit)) return true;
	const AskedMove asked = AskedMoveOf(v, stop, entered, trackdir);
	if (!BackstopLetsInMove(v, stop, asked.out, asked.edge_turn, awaits_bay)) return false;
	NoteGrantedPlan(v, stop, entered, asked.out, asked.plan_known, true);
	return true;
}

bool RoadLightBackstopLetsInBefore(const RoadVehicle *v, const RoadLightStop &stop, bool awaits_bay)
{
	if (!_road_lights.contains(stop.lit) || !CanHaveRoadLights(stop.lit)) return true;
	const DiagDirection in = ReverseDiagDir(stop.slot);
	const DiagDirection out = CachedWayOut(v, stop.lit, in);
	if (!BackstopLetsInMove(v, stop, out, false, awaits_bay)) return false;
	_road_light_stats.backstop_before++;
	NoteGrantedPlan(v, stop, RoadLightStopTile(stop), out, out != in, true);
	return true;
}

std::optional<RoadLightStop> RoadLightStopBefore(const RoadVehicle *v, TileIndex tile, Trackdir trackdir)
{
	if (_road_lights.empty() || IsReversingRoadTrackdir(trackdir) || IsRoadLightTile(tile)) return std::nullopt;
	/* Refused there, a part would stand on a lit tile or rails, so it keeps J's edge. A tail on an unlit junction behind
	 * waits there as unlit traffic does, rather than on the junction before J with its front on J's crosswalk. */
	for (const RoadVehicle *u = v; u != nullptr; u = u->Next()) {
		if (IsRoadLightTile(u->tile) || IsLevelCrossingTile(u->tile)) return std::nullopt;
	}
	/* A level crossing never lies beside a lit tile's arm (RoadLightNeighbourError). */
	if (!IsNormalRoadTile(tile) || GetAllRoadBits(tile).Count() < 3) return std::nullopt;
	const DiagDirection out = TrackdirToExitdir(trackdir);
	const TileIndex next = TileBeside(tile, out);
	if (next == INVALID_TILE) return std::nullopt;
	return RoadLightStopAt(next, out);
}

RoadLightAnswer RoadLightLetsInBefore(const RoadVehicle *v, const RoadLightStop &stop)
{
	auto it = _road_lights.find(stop.lit);
	if (it == _road_lights.end() || !CanHaveRoadLights(stop.lit)) return {.lets_in = true};
	const DiagDirection in = ReverseDiagDir(stop.slot);
	const RoadLight &light = it->second;
	const DiagDirection out = CachedWayOut(v, stop.lit, in);
	RoadLightAnswer answer;
	/* Only while J lets traffic in, as once on the tile before it counts as inside J (TileMoves). */
	const bool asked_in = LetsInMove(v, stop, RoadLightStopTile(stop), out, out != in, answer.awaits_bay);
	answer.lets_in = asked_in && (light.phase == RoadLightPhase::Rest || light.phase == RoadLightPhase::Keep);
	NoteGrantedPlan(v, stop, RoadLightStopTile(stop), out, out != in, answer.lets_in);
	return answer;
}

bool OnRoadLightTileBefore(const RoadVehicle *v, const RoadLightStop &stop)
{
	const std::optional<RoadLightArms> arms = GetRoadLightArms(stop.lit);
	return arms.has_value() && NoWaitTileBefore(*arms, ReverseDiagDir(stop.slot)) == v->tile;
}

void OnRoadVehiclePartLeft(RoadVehicle *v, TileIndex from, TileIndex to)
{
	RoadVehicle *front = v->First();
	if (!GetRoadVehBoxInSlot(front->rvflags).has_value() || v->Next() != nullptr) return;
	const TileIndex other = BoxPartner(from);
	if (other == INVALID_TILE || to == other) return;
	SetRoadVehBoxInSlot(front->rvflags, std::nullopt);
}

/** Whether @p tile is a tile of a lit two-tile box. */
static bool IsLitBoxTile(TileIndex tile)
{
	return BoxPartner(tile) != INVALID_TILE && FindLitTile(tile) != nullptr;
}

void ForgetRoadVehBoxSlotOffBox(RoadVehicle *front, TileIndex front_to)
{
	if (!GetRoadVehBoxInSlot(front->rvflags).has_value() || IsLitBoxTile(front_to)) return;
	for (const RoadVehicle *u = front; u != nullptr; u = u->Next()) {
		if (IsLitBoxTile(u->tile)) return;
	}
	SetRoadVehBoxInSlot(front->rvflags, std::nullopt);
}

/** Forgets the slot a light at two-tile box @p tile let each vehicle on it in by, as the light goes. */
static void ForgetBoxEntries(TileIndex tile)
{
	for (TileIndex box : {tile, BoxPartner(tile)}) {
		if (box == INVALID_TILE) continue;
		for (RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(box)) SetRoadVehBoxInSlot(u->First()->rvflags, std::nullopt);
	}
}

bool RoadLightShowsRed(TileIndex tile, DiagDirection enterdir)
{
	if (_road_lights.empty()) return false;
	auto it = _road_lights.find(tile);
	if (it == _road_lights.end() || !CanHaveRoadLights(tile)) return false;
	const RoadLight &light = it->second;
	if (light.phase != RoadLightPhase::Rest && light.phase != RoadLightPhase::Keep) return true;
	return light.hold == AxisOfArm(ReverseDiagDir(enterdir));
}

/** Ticks the vehicle at the stop line of @p tile's arm entered heading @p enterdir has waited, 0 when none waits. */
ScaledTickCounter RoadLightWaited(TileIndex tile, DiagDirection enterdir)
{
	auto it = _road_lights.find(tile);
	if (it == _road_lights.end()) return 0;
	const RoadLight &light = it->second;
	const uint arm = to_underlying(ReverseDiagDir(enterdir));
	if (!IsWaiting(light, arm, _scaled_tick_counter)) return 0;
	return _scaled_tick_counter - light.wait_since[arm];
}

/** Whether a vehicle on the lit tile in front of bay stop @p bay is driving into it, so nobody can leave through its entrance yet. */
bool RoadLightVehicleHeadsIntoBay(TileIndex bay)
{
	if (_road_lights.empty() || !IsBayRoadStopTile(bay)) return false;
	/* With every bay taken the vehicle heading in waits for a leaver, so holding the leavers back would lock them both. */
	if (!RoadStop::GetByTile(bay, GetRoadStopType(bay))->HasFreeBay()) return false;
	const DiagDirection entrance = GetBayRoadStopDir(bay);
	const TileIndex front = TileBeside(bay, entrance);
	if (front == INVALID_TILE || !IsRoadLightTile(front)) return false;
	for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(front)) {
		const std::optional<Trackdir> td = PartTrackdir(u);
		if (td.has_value() && !IsReversingRoadTrackdir(*td) && TrackdirExitArm(*td) == ReverseDiagDir(entrance)) return true;
	}
	return false;
}

/**
 * Notes a vehicle that drives into a tile, once it really does. A vehicle let in can still wait for the one ahead, and
 * keeps its place at the stop line until then.
 * @param tile Tile it drives into.
 * @param enterdir Direction it drives in.
 */
void OnRoadLightEntered(RoadVehicle *v, TileIndex tile, DiagDirection enterdir)
{
	if (_road_lights.empty()) return;
	auto it = _road_lights.find(tile);
	if (it == _road_lights.end() || !CanHaveRoadLights(tile)) return;
	SetRoadVehBoxInSlot(v->rvflags, BoxPartner(tile) != INVALID_TILE ? std::optional{ReverseDiagDir(enterdir)} : std::nullopt);
	RoadLight &light = it->second;
	WakeRoadLight(tile, light);
	const ScaledTickCounter now = _scaled_tick_counter;
	const DiagDirection in = ReverseDiagDir(enterdir);
	const uint arm = to_underlying(in);
	if (light.wait_since[arm] != 0) {
		const ScaledTickCounter waited = now - light.wait_since[arm];
		if (waited >= ROAD_LIGHT_BACKSTOP_TICKS) {
			_road_light_stats.backstops++;
			_road_light_stats.backstop_tiles[tile]++;
		}
		if (waited > _road_light_stats.longest_wait) {
			_road_light_stats.longest_wait = waited;
			_road_light_stats.longest_wait_tile = tile;
		}
	}
	light.wait_since[arm] = 0;
	ClrBit(light.wait_conflict, arm);
	ClrBit(light.wait_room, arm);
	ClrBit(light.wait_trip, arm);
	ClrBit(light.wait_edge, arm);
	light.last_entry[AxisIndex(AxisOfArm(in))] = now;
	if (_road_light_stats.counting) {
		auto plan = _road_light_stats.granted_plans.find(v->First()->index);
		if (plan != _road_light_stats.granted_plans.end() && plan->second.lit == tile) plan->second.active = true;
	}
	_road_light_stats.entries++;
	light.entries++;
}

/** Whether the vehicles inside hold back an arm whose vehicles would take @p move. */
static bool MoveBlocked(const RoadLightMove &move, std::span<const RoadLightMove> inside)
{
	return std::ranges::any_of(inside, [&move](const RoadLightMove &other) { return MovesConflict(move, other); });
}

/**
 * The lamps a junction shows, two bits an arm. While vehicles are inside, an arm shows red when they cross the way its
 * waiting vehicle takes, or with none waiting its way straight on, or for a T junction's stem either turn.
 */
static uint16_t ShownLamps(TileIndex tile, const RoadLight &light, RoadBits arms, ScaledTickCounter now)
{
	auto all = [](ArmLamp lamp) {
		uint16_t lamps = 0;
		for (uint i = 0; i < 4; i++) lamps |= to_underlying(lamp) << (2 * i);
		return lamps;
	};
	if (light.phase == RoadLightPhase::Walk) return all(ArmLamp::Walk);
	if (light.phase == RoadLightPhase::Clear) return all(ArmLamp::Red);
	if (light.phase == RoadLightPhase::Amber) return all(ArmLamp::Amber);
	static std::vector<RoadLightMove> inside;
	TileMoves(tile, inside);
	uint16_t lamps = 0;
	for (uint i = 0; i < 4; i++) {
		const DiagDirection arm = static_cast<DiagDirection>(i);
		if (!arms.Any(DiagDirToRoadBits(arm))) continue;
		ArmLamp lamp = ArmLamp::Green;
		if (light.hold == AxisOfArm(arm)) {
			/* A hold carried over a walk turn, or set as one ends, stays red: its road had no green to end. */
			const bool hold_amber = light.hold_start > light.last_walk_end && now < light.hold_start + ROAD_LIGHT_AMBER_TICKS;
			lamp = hold_amber ? ArmLamp::Amber : ArmLamp::Red;
		} else if (!inside.empty()) {
			bool blocked;
			if (IsWaiting(light, i, now)) {
				blocked = MoveBlocked(WaitingMove(light, i), inside);
			} else if (arms.Any(DiagDirToRoadBits(ReverseDiagDir(arm)))) {
				blocked = MoveBlocked({.in = arm, .out = ReverseDiagDir(arm), .by = VehicleID::Invalid()}, inside);
			} else {
				const RoadLightMove left{.in = arm, .out = ChangeDiagDir(arm, DiagDirDiff::Left90), .by = VehicleID::Invalid()};
				const RoadLightMove right{.in = arm, .out = ChangeDiagDir(arm, DiagDirDiff::Right90), .by = VehicleID::Invalid()};
				blocked = MoveBlocked(left, inside) || MoveBlocked(right, inside);
			}
			if (blocked) lamp = ArmLamp::Red;
		}
		lamps |= to_underlying(lamp) << (2 * i);
	}
	return lamps;
}

/** Whether a front waits at lit tile @p tile's edge past a scene's line, for the test relighter. */
static bool SceneHasEdgeWaiter(TileIndex tile)
{
	const std::optional<RoadLightArms> arms = GetRoadLightArms(tile);
	if (!arms.has_value()) return false;
	for (const SceneHoldLine &line : SceneHoldLinesOf(tile, *arms)) {
		for (TileIndex on : StretchTiles(line)) {
			if (on == INVALID_TILE) continue;
			for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(on)) {
				if (u->IsFrontEngine() && WaitsAtSceneEdge(u, line)) return true;
			}
		}
	}
	return false;
}

/**
 * Height at the base zoom part @p u's body stands at the front of a view facing up the screen, as
 * tools/roadset/front_reach.py front_up_height reads it: an axis view's depth less half its width, the lower of NE and NW.
 */
static int FrontUpHeight(const RoadVehicle *u)
{
	int height = INT_MAX;
	for (Direction facing : {Direction::NE, Direction::NW}) {
		VehicleSpriteSeq seq;
		u->GetImage(facing, EngineImageType::OnMap, &seq);
		const Rect16 box = seq.GetBounds();
		height = std::min(height, (box.bottom + 1 - box.top) - (box.right + 1 - box.left) / 2);
	}
	return height;
}

/**
 * Hundredths of a unit front part @p u's drawn sprite reaches ahead of its point along its heading, read off its sprite
 * bounds as tools/roadset/front_reach.py reads the sheets, so a set drawn past FrontReach shows over its bar. Facing N
 * it is the ground front under the roof.
 */
static int DrawnFrontReach(const RoadVehicle *u)
{
	/* The cached bounds update only while a viewport shows the vehicle, never on a headless run. */
	VehicleSpriteSeq seq;
	u->GetImage(u->direction, EngineImageType::OnMap, &seq);
	const Rect16 box = seq.GetBounds();
	/* A lay-by bay or a peel's taper draws the body aside, across its lane, which brings its front no nearer the bar. */
	const int dx = u->bounds.origin.x + u->bounds.offset.x - u->bay_shift.x - u->peel_drift.x;
	const int dy = u->bounds.origin.y + u->bounds.offset.y - u->bay_shift.y - u->peel_drift.y;
	/* Pixels at the base zoom from the vehicle point; the sprite box counts ZOOM_BASE to a pixel. */
	const int base = ZOOM_BASE;
	const int left = box.left + 2 * (dy - dx) * base;
	const int right = box.right + 1 + 2 * (dy - dx) * base;
	const int top = box.top + (dx + dy) * base;
	const int bottom = box.bottom + 1 + (dx + dy) * base;
	/* An axis body sits a unit to the side of the point; a piece heading reads its screen extent over root 2 or 2 root 2. */
	switch (u->direction) {
		case Direction::N: return (-top - FrontUpHeight(u)) * 7071 / (100 * base);
		case Direction::S: return bottom * 7071 / (100 * base);
		case Direction::E: return right * 7071 / (200 * base);
		case Direction::W: return -left * 7071 / (200 * base);
		case Direction::NE:
		case Direction::SE: return right * 50 / base - 100;
		default: return -left * 50 / base - 100;
	}
}

/** Hundredths of a unit front part @p u's drawn sprite reaches along lane facing @p lane, which a front still turning onto it meets at 45 degrees. */
static int DrawnReachAlong(const RoadVehicle *u, Direction lane)
{
	const DirDiff turn = DirDifference(u->direction, lane);
	if (turn == DirDiff::Same) return DrawnFrontReach(u);
	if (turn == DirDiff::Right45 || turn == DirDiff::Left45) return DrawnFrontReach(u) * 7071 / 10000;
	return 0;
}

/**
 * Counts, for the test console, fronts held at @p line, never let past it and not waiting at the scene's edge, whose drawn
 * front stands past the crosswalk's near bar: on its held stretch, or on the tile before, where a line past the stretch
 * would stand them.
 */
static void CountHeldOverBar(const SceneHoldLine &line)
{
	const bool has_before = line.before != INVALID_TILE;
	const TileIndex end = has_before ? line.before : line.hold;
	const DiagDirection end_edge = has_before ? line.before_far_edge : line.far_edge;
	const int bar = line.bar;
	const std::optional<RoadLightArm> beyond = SceneArmAcross(end, end_edge);
	const TileIndex beyond_tile = beyond.has_value() ? beyond->hold : INVALID_TILE;
	for (TileIndex on : {line.hold, line.before, beyond_tile}) {
		if (on == INVALID_TILE) continue;
		const bool on_beyond = on == beyond_tile;
		DiagDirection near = line.stop.heading;
		DiagDirection far = line.far_edge;
		bool piece = line.piece;
		if (on == line.before) {
			near = ReverseDiagDir(line.far_edge);
			far = line.before_far_edge;
			piece = line.before_piece;
		} else if (on_beyond) {
			near = ReverseDiagDir(end_edge);
			far = beyond->edge;
			piece = HasRoadHalfPieces(on);
		}
		for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(on)) {
			if (!u->IsFrontEngine() || HasBit(u->rvflags, RVF_SCENE_LINE_LET_IN)) continue;
			const std::optional<Trackdir> td = PartTrackdir(u);
			if (!td.has_value() || IsReversingRoadTrackdir(*td) || TrackdirToExitdir(*td) != near) continue;
			/* A V's chord can start past a point on the tile beyond, which still stands behind the stretch's end. */
			const int beyond_along = on_beyond ? std::max(0, UnitsAlongTile(near, far, piece, u->x_pos, u->y_pos)) : 0;
			const int units = on_beyond ? UnitsToFarEnd(line, end) + beyond_along : UnitsFromScene(line, on, u->x_pos, u->y_pos);
			const int line_gap = units - SceneLineFor(line, u);
			/* Before the edge-waiter skip, since a front loading past its line is one. */
			if (IsDriveThroughStopTile(on) && u->current_order.IsType(OT_LOADING)) {
				_road_light_stats.stop_past_fronts++;
				if (line_gap < 0) {
					if (_road_light_stats.stop_past_tile == INVALID_TILE) _road_light_stats.stop_past_tile = on;
					_road_light_stats.stop_past++;
				}
			}
			if (WaitsAtSceneEdge(u, line)) continue;
			if (u->cur_speed != 0 && !RoadLightShowsRed(line.stop.lit, line.stop.slot)) continue;
			const Direction lane_facing = HoldFacing(near, far, piece);
			/* Only a front at its own line: one queued behind stands wherever the front ahead leaves it. */
			if (line_gap >= 0 && line_gap <= SceneDriveStep(piece)) {
				_road_light_stats.turn_held_fronts++;
				if (u->direction != lane_facing) _road_light_stats.turn_held++;
			}
			_road_light_stats.over_bar_fronts++;
			if (units - DrawnReachAlong(u, lane_facing) >= bar) continue;
			if (_road_light_stats.over_bar_tile == INVALID_TILE) _road_light_stats.over_bar_tile = on;
			_road_light_stats.over_bar++;
		}
	}
}

/**
 * Counts, for the test console, fronts held under red at an arm stopping at its junction tile's own edge, a stock arm or
 * a scene's, whose drawn front stands past the near bar of the crosswalk drawn there, which lies at the edge.
 */
static void CountEdgeHeldOverBar(TileIndex tile)
{
	const std::optional<RoadLightArms> arms = GetRoadLightArms(tile);
	if (!arms.has_value()) return;
	for (const RoadLightArm &arm : *arms) {
		if (arm.hold == INVALID_TILE || !HeldAtEdge(arm) || !DrawnCrosswalkArms(arm.box).Any(DiagDirToRoadBits(arm.side))) continue;
		const TileIndex before = TileBeside(arm.box, arm.side);
		if (before == INVALID_TILE || HasRoadHalfPieces(before)) continue;
		const DiagDirection heading = ReverseDiagDir(arm.side);
		const std::optional<RoadLightStop> stop = RoadLightStopAt(arm.box, heading);
		if (!stop.has_value() || !RoadLightShowsRed(stop->lit, stop->slot)) continue;
		const int bar = PaintShiftUnits(heading, arm.side, false) - STRIPE_INSET;
		for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(before)) {
			if (!u->IsFrontEngine()) continue;
			const std::optional<Trackdir> td = PartTrackdir(u);
			if (!td.has_value() || IsReversingRoadTrackdir(*td) || TrackdirToExitdir(*td) != heading) continue;
			const int edge_gap = UnitsAlongTile(heading, arm.side, false, u->x_pos, u->y_pos) - DrawnFrontReach(u) - bar;
			if (u->cur_speed == 0) {
				_road_light_stats.edge_gaps++;
				_road_light_stats.edge_gap_min = std::min(_road_light_stats.edge_gap_min, edge_gap);
				_road_light_stats.edge_gap_max = std::max(_road_light_stats.edge_gap_max, edge_gap);
			}
			/* A front moving on was let in at that junction's edge (MovesInFromBefore), only a held one stands there. */
			if (edge_gap >= 0 || u->cur_speed != 0) continue;
			if (_road_light_stats.edge_bar_tile == INVALID_TILE) _road_light_stats.edge_bar_tile = before;
			_road_light_stats.edge_bar++;
		}
	}
}

/**
 * Counts, for the test console, the turns back on the junction before an arm of lit tile @p tile with arms @p arms
 * (TurnsOnBefore): parts standing still there, and parts whose turn shares the way out with a vehicle leaving J by that
 * arm. Vehicles in @p skip were inside when the light was built.
 */
static void CountBeforeTurners(TileIndex tile, const RoadLightArms &arms, std::span<const VehicleID> skip)
{
	static std::vector<RoadLightMove> moves;
	bool moves_read = false;
	for (DiagDirection slot : ARMS) {
		const TileIndex before = NoWaitTileBefore(arms, slot);
		if (before == INVALID_TILE) continue;
		for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(before)) {
			if (!TurnsOnBefore(u, arms[to_underlying(slot)], tile)) continue;
			const RoadVehicle *front = u->First();
			_road_light_stats.before_turns++;
			if (front->cur_speed == 0 && front->breakdown_ctr != 1) {
				if (_road_light_stats.before_wait_tile == INVALID_TILE) _road_light_stats.before_wait_tile = before;
				_road_light_stats.before_waits++;
			}
			if (!moves_read) TileMovesInside(tile, arms, moves, skip);
			moves_read = true;
			for (const RoadLightMove &move : moves) {
				if (move.by == front->index || move.in == slot || move.out != slot) continue;
				if (_road_light_stats.before_meet_tile == INVALID_TILE) _road_light_stats.before_meet_tile = before;
				_road_light_stats.before_meets++;
				break;
			}
		}
	}
}

static int8_t ZebraSignAlong(TileIndex tile);

/** How a point stands over a drawn crosswalk, for CountStandsOverCrosswalks. */
enum class CrosswalkUnder : uint8_t { None, Unlit, Lit };

/**
 * Whether point @p x, @p y stands over a drawn crosswalk, a lit one where the junction it belongs to, or a tile across its
 * edge, is lit. A crosswalk lies at its arm's edge, on the junction's tile or on the tile beside it, up to its near bar.
 * A part facing @p facing counts no crosswalk of a junction ahead of it, which its vehicle waits to cross or is let into.
 */
static CrosswalkUnder PointOverCrosswalk(int x, int y, Direction facing)
{
	if (x < 0 || y < 0 || static_cast<uint>(x) >= Map::SizeX() * TILE_SIZE || static_cast<uint>(y) >= Map::SizeY() * TILE_SIZE) return CrosswalkUnder::None;
	const TileIndex tile = TileVirtXY(x, y);
	if (!IsNormalRoadTile(tile)) return CrosswalkUnder::None;
	if (IsRoadLightTile(tile) && IsZebraRoadBits(tile)) {
		/* A tramway alone draws no zebra stripes. */
		if (GetRoadTypeRoad(tile) == INVALID_ROADTYPE) return CrosswalkUnder::None;
		const RoadBits road = GetAllRoadBits(tile);
		const int along = road == ROAD_X ? (x & TILE_UNIT_MASK) : road == ROAD_Y ? (y & TILE_UNIT_MASK) : ZebraSignAlong(tile);
		/* The stripes span the 5 units around the zebra's signs. */
		return std::abs(along - ZebraSignAlong(tile)) <= 2 ? CrosswalkUnder::Lit : CrosswalkUnder::None;
	}
	const RoadBits drawn = DrawnCrosswalkArms(tile);
	if (drawn.None()) return CrosswalkUnder::None;
	const RoadBits own = DrawnJunctionCrosswalkArms(tile);
	CrosswalkUnder under = CrosswalkUnder::None;
	for (DiagDirection arm : EnumRange(DiagDirection::End)) {
		const RoadBits bit = DiagDirToRoadBits(arm);
		if (!drawn.Any(bit)) continue;
		const TileIndex across = TileBeside(tile, arm);
		const bool on_junction = own.Any(bit);
		const TileIndex junction = on_junction ? tile : across;
		const bool lit = IsRoadLightTile(tile) || (across != INVALID_TILE && IsRoadLightTile(across));
		/* A scene arm's crosswalk runs from the lit tile's edge to its near bar along the held stretch, a pair's chord included. */
		const std::optional<SceneHoldLine> line = on_junction ? std::nullopt : SceneHoldLineOn(tile, arm);
		if (line.has_value() ? UnitsFromScene(*line, tile, x, y) >= line->bar : UnitsToTileEdge(arm, x, y) >= 500) continue;
		/* A front entering the junction stands behind its own crosswalk, or past its bar, which overbar and edgebar count. */
		if (junction != INVALID_TILE) {
			const TileIndexDiffC ahead = TileIndexDiffCByDir(facing);
			const int to_x = static_cast<int>(TileX(junction) * TILE_SIZE + TILE_SIZE / 2) - x;
			const int to_y = static_cast<int>(TileY(junction) * TILE_SIZE + TILE_SIZE / 2) - y;
			if (to_x * ahead.x + to_y * ahead.y > 0) continue;
		}
		if (lit) return CrosswalkUnder::Lit;
		under = CrosswalkUnder::Unlit;
	}
	return under;
}

/** Counts, for the test console, front @p v loading at a drive-through stop spot moved back for a crosswalk ahead, its tail at @p tail_x, @p tail_y. */
static void CountStopLoad(const RoadVehicle *v, DiagDirection heading, int tail_x, int tail_y)
{
	if (heading == DiagDirection::Invalid || !v->current_order.IsType(OT_LOADING) || !IsDriveThroughStopTile(v->tile)) return;
	const std::optional<int> line = DriveThroughStopLine(v, v->tile, heading);
	if (!line.has_value()) return;
	std::array<uint64_t, 3> &load = _road_light_stats.stop_loads[{v->tile, v->gcache.cached_total_length}];
	load[0]++;
	if (UnitsToTileEdge(heading, v->x_pos, v->y_pos) >= *line) load[1]++;
	const bool in_map = tail_x >= 0 && tail_y >= 0 && static_cast<uint>(tail_x) < Map::SizeX() * TILE_SIZE && static_cast<uint>(tail_y) < Map::SizeY() * TILE_SIZE;
	const TileIndex tail = in_map ? TileVirtXY(tail_x, tail_y) : INVALID_TILE;
	const bool on_stop = tail != INVALID_TILE && IsDriveThroughStopTile(tail) && GetStationIndex(tail) == GetStationIndex(v->tile);
	if (!on_stop) load[2]++;
}

/** Where last part @p last ends behind, as its bounding box does (UpdateDeltaXY): 5 units nearer heading +x or +y, 3 the other way, never ahead of it. */
static std::pair<int, int> PartTailPoint(const RoadVehicle *last)
{
	const TileIndexDiffC behind = TileIndexDiffCByDir(ReverseDir(last->direction));
	const int length = last->gcache.cached_veh_length;
	const bool slanted = behind.x != 0 && behind.y != 0;
	const int reach = std::max(0, slanted ? (length - 4) * 7071 / 10000 : length - (behind.x + behind.y < 0 ? 5 : 3));
	return {last->x_pos + behind.x * reach, last->y_pos + behind.y * reach};
}

/** The worst crosswalk a part's point, or the last part's tail, of front @p v stands over (PointOverCrosswalk), and its tile. */
static std::pair<CrosswalkUnder, TileIndex> CrosswalkUnderVehicle(const RoadVehicle *v)
{
	CrosswalkUnder worst = CrosswalkUnder::None;
	TileIndex worst_tile = INVALID_TILE;
	auto take = [&](int x, int y, Direction facing) {
		const CrosswalkUnder under = PointOverCrosswalk(x, y, facing);
		if (under <= worst) return;
		worst = under;
		worst_tile = TileVirtXY(x, y);
	};
	const RoadVehicle *last = v;
	for (const RoadVehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->state != RVSB_WORMHOLE) take(u->x_pos, u->y_pos, u->direction);
		last = u;
	}
	const auto [tail_x, tail_y] = PartTailPoint(last);
	if (last->state != RVSB_WORMHOLE) take(tail_x, tail_y, last->direction);
	return {worst, worst_tile};
}

/** Whether front @p v was inside the junction or held stretch of the light whose crosswalk lies on @p crosswalk when that light was built, and is still in it. */
static bool InsideAtBuildOf(const RoadVehicle *v, TileIndex crosswalk)
{
	for (const auto &[key, light] : _road_lights) {
		if (std::ranges::find(light.inside_at_build, v->index) == light.inside_at_build.end()) continue;
		/* A stock arm's paint lies on the tile beside J. */
		const TileIndex partner = BoxPartner(key);
		if (DistanceManhattan(key, crosswalk) <= 1 || (partner != INVALID_TILE && DistanceManhattan(partner, crosswalk) <= 1)) return true;
		const std::array<TileIndex, 8> holds = SceneHoldTiles(key);
		if (std::ranges::find(holds, crosswalk) != holds.end()) return true;
	}
	return false;
}

/**
 * Counts, for the test console, road vehicles standing still with a part's point, or the last part's tail, over a drawn
 * crosswalk that is not their own arm's, held, queued or loading.
 */
static void CountStandsOverCrosswalks()
{
	for (const RoadVehicle *v : RoadVehicle::IterateFrontOnly()) {
		if (v->cur_speed != 0 || v->IsChainInDepot() || v->vehstatus.Any({VehState::Crashed, VehState::Hidden})) continue;
		_road_light_stats.cross_fronts++;
		const std::optional<Trackdir> td = PartTrackdir(v);
		const DiagDirection heading = td.has_value() && !IsReversingRoadTrackdir(*td) ? TrackdirToExitdir(*td) : DiagDirection::Invalid;
		const auto [worst, worst_tile] = CrosswalkUnderVehicle(v);
		const RoadVehicle *last = v->Last();
		const auto [tail_x, tail_y] = PartTailPoint(last);
		CountStopLoad(v, heading, tail_x, tail_y);
		if (worst == CrosswalkUnder::Lit && InsideAtBuildOf(v, worst_tile)) continue;
		if (worst == CrosswalkUnder::Lit) {
			if (_road_light_stats.cross_lit_tile == INVALID_TILE) _road_light_stats.cross_lit_tile = worst_tile;
			_road_light_stats.cross_lit++;
		} else if (worst == CrosswalkUnder::Unlit) {
			if (_road_light_stats.cross_unlit_tile == INVALID_TILE) _road_light_stats.cross_unlit_tile = worst_tile;
			_road_light_stats.cross_unlit++;
		}
	}
}

/** Counts, for the test console, two vehicles on crossing paths, a vehicle standing still or one inside during a walk turn. */
static void CountRoadLightFaults(TileIndex tile, RoadLight &light)
{
	const std::optional<RoadLightArms> arms = GetRoadLightArms(tile);
	const SceneHoldLines lines = arms.has_value() ? SceneHoldLinesOf(tile, *arms) : SceneHoldLines{};
	const TileIndex other = BoxPartner(tile);
	/* On a tile an arm holds on, only past the stop line is inside. */
	auto inside = [&](const RoadVehicle *u) {
		if ((u->tile == tile || u->tile == other) && !HeldByZebraLine(u, arms)) return true;
		return std::ranges::any_of(lines, [&](const SceneHoldLine &line) { return OnStretch(line, u->tile) && InsidePastSceneHoldLine(u, line); });
	};
	/* Vehicles inside when the lights went up never asked, so only the ones let in count toward a conflict. */
	if (!light.inside_at_build.empty()) {
		std::erase_if(light.inside_at_build, [&](VehicleID id) {
			for (const RoadVehicle *u = RoadVehicle::GetIfValid(id); u != nullptr; u = u->Next()) {
				if (u->tile == tile || u->tile == other || std::ranges::any_of(lines, [&](const SceneHoldLine &line) { return OnStretch(line, u->tile); })) return false;
			}
			return true;
		});
	}
	bool any = false;
	bool stopped = false;
	std::array<TileIndex, 10> tiles_inside;
	tiles_inside.fill(INVALID_TILE);
	tiles_inside[0] = tile;
	tiles_inside[1] = other;
	for (uint i = 0; i < lines.count; i++) {
		tiles_inside[2 * i + 2] = lines.lines[i].hold;
		tiles_inside[2 * i + 3] = lines.lines[i].before;
	}
	for (TileIndex on : tiles_inside) {
		if (on == INVALID_TILE) continue;
		for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(on)) {
			if (std::ranges::find(light.inside_at_build, u->First()->index) != light.inside_at_build.end() || !inside(u)) continue;
			const RoadVehicle *front = u->First();
			if (front->vehstatus.Test(VehState::Crashed)) continue;
			any = true;
			if (stopped || front->cur_speed != 0 || front->vehstatus.Test(VehState::Stopped)) continue;
			if (_road_light_stats.stopped_tile == INVALID_TILE) _road_light_stats.stopped_tile = on;
			_road_light_stats.stopped_inside++;
			light.stopped_ticks++;
			stopped = true;
		}
	}
	/* A vehicle stopped out on a tile beside still stands inside while its tail does. */
	for (TileIndex inner : {tile, other}) {
		if (inner == INVALID_TILE) continue;
		for (DiagDirection side : ARMS) {
			const TileIndex beside = TileBeside(inner, side);
			if (beside == INVALID_TILE || beside == tile || beside == other) continue;
			for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(beside)) {
				if (u->Next() != nullptr || u->state == RVSB_WORMHOLE) continue;
				const auto [tail_x, tail_y] = PartTailPoint(u);
				if (tail_x < 0 || tail_y < 0 || TileVirtXY(tail_x, tail_y) != inner) continue;
				const RoadVehicle *front = u->First();
				if (front->vehstatus.Test(VehState::Crashed) || std::ranges::find(light.inside_at_build, front->index) != light.inside_at_build.end()) continue;
				if (stopped || front->cur_speed != 0 || front->vehstatus.Test(VehState::Stopped)) continue;
				if (_road_light_stats.stopped_tile == INVALID_TILE) _road_light_stats.stopped_tile = beside;
				_road_light_stats.stopped_inside++;
				light.stopped_ticks++;
				stopped = true;
			}
		}
	}
	bool waits_on_crosswalk = false;
	for (const SceneHoldLine &line : lines) {
		for (TileIndex on : StretchTiles(line)) {
			if (on == INVALID_TILE) continue;
			for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(on)) {
				if (u->IsFrontEngine() && WaitsAtSceneEdge(u, line)) {
					waits_on_crosswalk = true;
					if (u->cur_speed == 0) _road_light_stats.edge_waits++;
				}
				const std::optional<Trackdir> td = PartTrackdir(u);
				/* One stopped by a vehicle ahead stands wherever that one's tail ends. */
				/* One loading at a drive-through stop stands at the stop's own frame (DriveThroughStopFrame), not held. */
				/* One done in its lay-by gives way to its lane there before it pulls out (PullOutOfLayBy), held by no light. */
				if (!u->IsFrontEngine() || u->cur_speed != 0 || u->blocked_ctr != 0 || !td.has_value() || !HeadsIn(u, line, *td) || u->current_order.IsType(OT_LOADING) || u->layby_station != StationID::Invalid()) continue;
				const int gap = UnitsFromScene(line, on, u->x_pos, u->y_pos) - SceneLineFor(line, u);
				if (gap < 0 || gap >= 200) continue;
				_road_light_stats.line_stands++;
				_road_light_stats.line_gap_min = std::min(_road_light_stats.line_gap_min, gap);
				_road_light_stats.line_gap_max = std::max(_road_light_stats.line_gap_max, gap);
				const bool on_before = on == line.before;
				const Direction lane_facing = on_before ? HoldFacing(ReverseDiagDir(line.far_edge), line.before_far_edge, line.before_piece) : HoldFacing(line.stop.heading, line.far_edge, line.piece);
				const bool piece_lane = on_before ? line.before_piece : line.piece;
				const int bar_gap = UnitsFromScene(line, on, u->x_pos, u->y_pos) - DrawnReachAlong(u, lane_facing) - line.bar;
				_road_light_stats.bar_gaps++;
				_road_light_stats.bar_gap_min = std::min(_road_light_stats.bar_gap_min, bar_gap);
				_road_light_stats.bar_gap_max = std::max(_road_light_stats.bar_gap_max, bar_gap);
				/* A front stops on its last drive point short of the line, under one step back: 1 unit, or 1.41 on a piece lane. */
				/* An unbadged model's reach is a guess (UNBADGED_FRONT_REACH), so its gap shows only in its armgap rows. */
				if (&DrawnFrontReach(u->engine_type) != &UNBADGED_FRONT_REACH) {
					const auto [arm_gap, added] = _road_light_stats.arm_bar_gaps.try_emplace({line.stop.lit, line.stop.slot, piece_lane}, bar_gap, bar_gap);
					arm_gap->second = {std::min(arm_gap->second.first, bar_gap), std::max(arm_gap->second.second, bar_gap)};
				}
				const auto [model_gap, model_added] = _road_light_stats.arm_model_bar_gaps.try_emplace({line.stop.lit, line.stop.slot, on_before, u->engine_type}, bar_gap, bar_gap, 0);
				std::get<0>(model_gap->second) = std::min(std::get<0>(model_gap->second), bar_gap);
				std::get<1>(model_gap->second) = std::max(std::get<1>(model_gap->second), bar_gap);
				std::get<2>(model_gap->second)++;
				if (gap < (piece_lane ? 142 : 100) || !RoadLightShowsRed(line.stop.lit, line.stop.slot)) continue;
				if (_road_light_stats.line_off_tile == INVALID_TILE) _road_light_stats.line_off_tile = on;
				_road_light_stats.line_off++;
			}
		}
	}
	for (const SceneHoldLine &line : lines) CountHeldOverBar(line);
	CountEdgeHeldOverBar(tile);
	if (arms.has_value()) CountBeforeTurners(tile, *arms, light.inside_at_build);
	if (!any && !waits_on_crosswalk) return;
	if (light.phase == RoadLightPhase::Walk) {
		if (_road_light_stats.walk_inside_tile == INVALID_TILE) _road_light_stats.walk_inside_tile = tile;
		_road_light_stats.walk_inside++;
	}
	static std::vector<RoadLightMove> moves;
	TileMovesInside(tile, arms, moves, light.inside_at_build);
	for (size_t a = 0; a < moves.size(); a++) {
		for (size_t b = a + 1; b < moves.size(); b++) {
			if (moves[a].by == moves[b].by || !MovesConflict(moves[a], moves[b])) continue;
			if (_road_light_stats.conflict_tile == INVALID_TILE) _road_light_stats.conflict_tile = tile;
			_road_light_stats.conflicts++;
			return;
		}
	}
}

/** The tick a light needs its next step whatever happens round it, UINT64_MAX for none, 0 when it needs every one. */
static ScaledTickCounter RoadLightDueTick(const RoadLight &light)
{
	switch (light.phase) {
		case RoadLightPhase::Rest: return light.press_pending ? light.last_walk_end + ROAD_LIGHT_WALK_GAP_TICKS : UINT64_MAX;
		case RoadLightPhase::Amber:
		case RoadLightPhase::Walk: return light.phase_end;
		default: return 0;
	}
}

/**
 * Puts a light to sleep when stepping it would change nothing until something wakes it: a walker due (ArrivePress), a
 * vehicle asking to go in or going in, a rebuild, or the bucket its phase or walk gap ends in. It has no hold or waiting
 * vehicle, and no vehicle stands inside, since the step would follow their lamps and faults.
 * @return Whether it sleeps.
 */
static bool TrySleepRoadLight(TileIndex tile, RoadLight &light, ScaledTickCounter now)
{
	if (light.hold != RoadLightAxis::None) return false;
	const ScaledTickCounter due = RoadLightDueTick(light);
	if (due == 0) return false;
	for (uint i = 0; i < 4; i++) {
		if (IsWaiting(light, i, now)) return false;
	}
	for (TileIndex box : {tile, BoxPartner(tile)}) {
		if (box != INVALID_TILE && GetFirstVehicleOnTile(box, VehicleType::Road) != nullptr) return false;
	}
	for (TileIndex hold : SceneHoldTiles(tile)) {
		if (hold != INVALID_TILE && GetFirstVehicleOnTile(hold, VehicleType::Road) != nullptr) return false;
	}
	if (due != UINT64_MAX) {
		/* It wakes at the start of the bucket the step is due in, so it is stepped on the tick itself. */
		const uint64_t bucket = due / ROAD_LIGHT_PRESS_BUCKET_TICKS;
		const uint64_t now_bucket = now / ROAD_LIGHT_PRESS_BUCKET_TICKS;
		if (bucket <= now_bucket || bucket - now_bucket >= ROAD_LIGHT_PRESS_BUCKETS) return false;
		_timed_wakes[bucket % ROAD_LIGHT_PRESS_BUCKETS].push_back({tile, &light});
	}
	light.awake = false;
	light.inside_at_build.clear();
	/* Lamps lag the vehicles that just left, and nothing redraws a sleeping light. */
	if (CanHaveRoadLights(tile)) {
		const RoadBits arms = LightArmBits(tile);
		const uint16_t shown = IsZebraBits(arms) ? 0 : ShownLamps(tile, light, arms, now);
		if (shown != light.shown) {
			light.shown = shown;
			MarkLampsDirty(tile);
		}
	}
	return true;
}

/** Steps a light awake: drives its phases, counts its faults for the test console and redraws it when its lamps changed. */
static void StepAwakeLight(TileIndex tile, RoadLight &light, ScaledTickCounter now, bool counting)
{
	const RoadLightPhase phase_before = light.phase;
	const RoadLightAxis hold_before = light.hold;
	StepRoadLight(tile, light, now);
	if (counting) CountRoadLightFaults(tile, light);

	/* The lamps follow the vehicles inside a few ticks late, which nobody sees, and a phase or hold change at once. */
	const bool lamps_due = (tile.base() + now) % LAMP_CHECK_TICKS == 0 || light.phase != phase_before || light.hold != hold_before;
	if (!lamps_due) return;
	const RoadBits arms = LightArmBits(tile);
	const uint16_t shown = IsZebraBits(arms) ? 0 : ShownLamps(tile, light, arms, now);
	if (shown == light.shown) return;
	light.shown = shown;
	MarkLampsDirty(tile);
}

/** Whether lit tile @p tile can still hold its light, by its own shape and the tiles beside it. */
static bool RoadLightStands(TileIndex tile)
{
	const TileIndex partner = BoxPartner(tile);
	if (partner != INVALID_TILE && !CanHaveRoadLights(partner)) return false;
	return LightKeyTile(tile) == tile && CanHaveRoadLights(tile) && RoadLightNeighbourError(tile, false) == INVALID_STRING_ID;
}

/**
 * Drops the lights of @p fallen, lit tiles that can no longer hold them. A scene that lost its shape no longer finds
 * the tiles its arms held on, which drew its posts and crosswalks, so every tile beside it is redrawn and marked for
 * the walk zones.
 */
static void DropFallenRoadLights(const std::vector<TileIndex> &fallen)
{
	if (fallen.empty()) return;
	for (TileIndex tile : fallen) {
		MarkLitTileDirty(tile);
		MarkLitWalkTiles(tile);
		for (DiagDirection side : ARMS) {
			const TileIndex next = TileBeside(tile, side);
			if (next == INVALID_TILE) continue;
			MarkTileDirtyByTile(next);
			if (_walk_zone_marking) MarkWalkTile(next);
		}
		_road_light_stats.removed++;
		ForgetBoxEntries(tile);
		_road_lights.erase(tile);
		DropRoadLightArmsCache();
	}
	RebuildRoadLightIndex();
	/* A light turns a straight's lay-by taper and slip peel off, which a piece end beside it reads. */
	for (TileIndex tile : fallen) HalfPieceNeighboursChanged(tile, false);
}

/** The lit tiles a road change on a tile can make fall: those up to three edges off, as a two-tile box keys a tile away. */
static constexpr auto LIGHT_FALL_REACH = []() {
	std::array<TileIndexDiffC, 25> reach{};
	uint count = 0;
	for (int dy = -3; dy <= 3; dy++) {
		for (int dx = -3; dx <= 3; dx++) {
			if ((dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy) <= 3) reach[count++] = {static_cast<int16_t>(dx), static_cast<int16_t>(dy)};
		}
	}
	return reach;
}();

/** Clears the box slot of every vehicle near lit key @p key, since a slot names an arm of the box as it stood before a road change. */
static void ForgetBoxSlotsAround(TileIndex key)
{
	OrthogonalTileArea around(key, 1, 1);
	around.Expand(2);
	for (TileIndex t : around) {
		for (RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(t)) SetRoadVehBoxInSlot(u->First()->rvflags, std::nullopt);
	}
}

/**
 * Whether lit key @p key's box formed, split or turned under a light that stands, by its saved side against the map, so
 * every client reads the same. Then the saved side follows the map and every vehicle near it forgets its box slot.
 */
static bool BoxPartnerMoved(TileIndex key)
{
	RoadLight &light = _road_lights.at(key);
	const DiagDirection side = RoadLightMapBoxSide(key);
	if (side == light.box_side) return false;
	light.box_side = side;
	for (DiagDirection arm : ARMS) {
		const TileIndex next = TileBeside(key, arm);
		if (next == INVALID_TILE) continue;
		MarkTileDirtyByTile(next);
		if (_walk_zone_marking) MarkWalkTile(next);
	}
	MarkLitWalkTiles(key);
	ForgetBoxSlotsAround(key);
	return true;
}

/**
 * Whether a road change on @p changed can form or split lit key @p key's box: on the key, the tile its joint faces, or a
 * neighbour of either, whose pieces decide whether each is a scene tile. Reads the map alone, never the light index.
 */
static bool BoxMayHaveMoved(TileIndex key, TileIndex changed)
{
	if (DistanceManhattan(key, changed) <= 1) return true;
	if (!IsRoadHalfPieceJunctionTile(key)) return false;
	const TileIndex faced = TileBeside(key, GetRoadHalfPieceJoint(key));
	return faced != INVALID_TILE && DistanceManhattan(faced, changed) <= 1;
}

/**
 * Drops at once the lights near changed road tile @p tile that can no longer stand, so their posts and crosswalks go
 * in the command that broke them, as a stock junction's do when it loses an arm. The shape check still catches a
 * change further out, such as a level crossing two tiles past an arm. A light whose box a road change formed, split or
 * turned, by its saved side against the map, gets its index rebuilt and its vehicles' box slots cleared.
 * @param tile The tile changed.
 * @param road_changed Whether its road changed, not only a light on it, which leaves every box as it was.
 */
void RoadLightNeighboursChanged(TileIndex tile, bool road_changed)
{
	if (_road_lights.empty()) return;
	std::vector<TileIndex> fallen;
	bool moved = false;
	for (const TileIndexDiffC &offset : LIGHT_FALL_REACH) {
		const TileIndex near = TileAddWrap(tile, offset.x, offset.y);
		if (near == INVALID_TILE || !_road_lights.contains(near)) continue;
		if (!RoadLightStands(near)) {
			fallen.push_back(near);
			continue;
		}
		if (!road_changed || !BoxMayHaveMoved(near, tile)) continue;
		for (DiagDirection side : ARMS) {
			const TileIndex next = TileBeside(near, side);
			if (next == INVALID_TILE) continue;
			MarkTileDirtyByTile(next);
			if (_walk_zone_marking) MarkWalkTile(next);
		}
		MarkLitWalkTiles(near);
		if (BoxPartnerMoved(near)) moved = true;
	}
	if (fallen.empty() && moved) RebuildRoadLightIndex();
	DropFallenRoadLights(fallen);
}

/** Steps the test console's relighters (RoadLightTestRelighter), before the lights tick so one can light a dark map. */
static void StepRoadLightTestRelighters()
{
	const ScaledTickCounter now = _scaled_tick_counter;
	for (auto &[tile, relighter] : _road_light_test_relighters) {
		if (!Company::IsValidID(relighter.company)) continue;
		AutoRestoreBackup<CompanyID> acting(_current_company, relighter.company);
		if (_road_lights.contains(tile)) {
			if (now - relighter.lit_at >= relighter.every) Command<Commands::BuildRoadLights>::Do({DoCommandFlag::Execute}, tile, true);
			continue;
		}
		if (!SceneHasEdgeWaiter(tile)) continue;
		if (Command<Commands::BuildRoadLights>::Do({DoCommandFlag::Execute}, tile, false).Succeeded()) relighter.lit_at = now;
	}
}

/**
 * Steps the lights awake once a tick, brings in the presses due, and drops the lights whose tile or a tile beside it can
 * no longer hold them. A light that sleeps would not change if stepped, so which lights are awake changes no game state.
 */
void OnTick_RoadLights()
{
	if (!_road_light_test_relighters.empty()) StepRoadLightTestRelighters();
	if (_road_lights.empty()) return;
	const bool counting = _road_light_stats.counting;
	const auto started = counting ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
	const ScaledTickCounter now = _scaled_tick_counter;
	_in_light_tick = true;
	if (now % ROAD_LIGHT_PRESS_BUCKET_TICKS == 0) {
		const uint slot = (now / ROAD_LIGHT_PRESS_BUCKET_TICKS) % ROAD_LIGHT_PRESS_BUCKETS;
		const uint64_t bit = 1ULL << (slot % 64);
		for (const LightRef &ref : _press_wakes[slot]) {
			uint64_t &word = ref.light->presses[slot / 64];
			if ((word & bit) == 0) continue;
			word &= ~bit;
			ArrivePress(ref.tile, *ref.light, now);
		}
		_press_wakes[slot].clear();
		for (const LightRef &ref : _timed_wakes[slot]) WakeRoadLight(ref.tile, *ref.light);
		_timed_wakes[slot].clear();
	}

	for (size_t i = 0; i < _awake_lights.size();) {
		const auto [tile, light] = _awake_lights[i];
		/* A tile that lost its shape is unlit to every reader until the check below drops it. */
		if (CanHaveRoadLights(tile)) StepAwakeLight(tile, *light, now, counting);
		if (counting) _road_light_stats.awake_steps++;
		if (!TrySleepRoadLight(tile, *light, now)) {
			i++;
			continue;
		}
		_awake_lights[i] = _awake_lights.back();
		_awake_lights.pop_back();
	}

	std::vector<TileIndex> fallen;
	bool moved = false;
	for (TileIndex tile : _lit_checks[now % SHAPE_CHECK_TICKS]) {
		if (RoadLightStands(tile)) {
			if (BoxPartnerMoved(tile)) moved = true;
			/* Road built or made one-way beside a junction turns its posts. */
			RoadLight &light = _road_lights.at(tile);
			const uint8_t ways_in = IsZebraBits(LightArmBits(tile)) ? 0 : WaysIn(tile);
			if (ways_in != light.ways_in) {
				light.ways_in = ways_in;
				MarkLampsDirty(tile);
			}
			continue;
		}
		fallen.push_back(tile);
	}
	if (fallen.empty() && moved) RebuildRoadLightIndex();
	DropFallenRoadLights(fallen);
	for (const auto &[tile, every] : _road_light_test_pressers) {
		if (now % every == 0) PressRoadLight(tile, now);
	}
	_in_light_tick = false;
	if (_tick_digest != 0) UpdateStateChecksum(_tick_digest);
	_tick_digest = 0;
	if (counting) _road_light_stats.tick_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - started).count();
	if (counting) CountStandsOverCrosswalks();
}

void ClearRoadLights()
{
	_road_lights.clear();
	DropRoadLightArmsCache();
	_road_light_stats = {};
	_road_light_test_pressers.clear();
	_road_light_test_relighters.clear();
	RebuildRoadLightIndex();
}

void ChangeRoadLightOwner(Owner old_owner, Owner new_owner)
{
	for (auto &[tile, light] : _road_lights) {
		if (light.owner == old_owner) light.owner = new_owner == INVALID_OWNER ? OWNER_NONE : new_owner;
	}
}

/** Where on the tile a light post or sign stands, in tile units. */
struct LightPost {
	int8_t x;
	int8_t y;
};

static LightPost LightPostOf(DiagDirection arm)
{
	/* The light stands on the kerb to the right of the vehicles coming in, the left where they drive on the left. */
	const bool right = _settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right;
	switch (arm) {
		case DiagDirection::NE: return right ? LightPost{1, 1} : LightPost{1, 14};
		case DiagDirection::NW: return right ? LightPost{14, 1} : LightPost{1, 1};
		case DiagDirection::SW: return right ? LightPost{14, 14} : LightPost{14, 1};
		default: return right ? LightPost{1, 14} : LightPost{14, 14};
	}
}

/**
 * The post on @p arm showing @p lamp. Its vehicle head faces the vehicles coming in by the arm, and its walk head looks
 * across the arm from the kerb right of them, a quarter turn clockwise, or left of them and anticlockwise. An arm no
 * vehicle comes in by, the far end of a one-way road or a stub, gets the walk head alone.
 */
static SpriteID LightPostSprite(DiagDirection arm, bool way_in, ArmLamp lamp)
{
	const bool right = _settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right;
	if (way_in) return SPR_ROAD_LIGHT_POSTS + ((right ? 0 : 4) + to_underlying(arm)) * 4 + to_underlying(lamp);
	const DiagDirection walk = ChangeDiagDir(arm, right ? DiagDirDiff::Right90 : DiagDirDiff::Left90);
	return SPR_ROAD_WALK_POSTS + to_underlying(walk) * 2 + (lamp == ArmLamp::Walk ? 1 : 0);
}

/**
 * Where the no-trucks plate hangs on the light post of @p arm, from the post: right of the pole as cut, or left of it
 * where the post's walk head hangs on the right. That move is 6 pixels left, the plate's width (PLATE_WIDTH in
 * tools/roadset/truck_sign.py) plus the pole's, with a unit up to undo the pixel the move drops it.
 */
static Coord3D<int8_t> TruckPlateOffset(DiagDirection arm)
{
	const bool right = _settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right;
	const DiagDirection walk = ChangeDiagDir(arm, right ? DiagDirDiff::Right90 : DiagDirDiff::Left90);
	if (walk == DiagDirection::SW || walk == DiagDirection::NW) return {0, 0, 0};
	return {2, -1, 1};
}

/**
 * A post on a diagonal piece arm, on the pavement strip inside the arm's bend, since the kerb right of the vehicles
 * coming in often lies off the tile: its spot, the diagonal way its vehicle head faces (up the screen, then round
 * clockwise) and whether it stands right of the vehicles coming in (tools/roadset/light_post_spots.py).
 */
struct PiecePost {
	LightPost spot;
	uint8_t facing;
	bool right_kerb;
};

/** A V tile's far arm posts, per piece from TRACK_UPPER by the piece's end at the joint, a unit past the crosswalk. */
static constexpr PiecePost V_FAR_ARM_POSTS[4][2] = {
	{{{11, 6}, 3, true}, {{6, 11}, 1, false}}, {{{10, 5}, 3, false}, {{5, 9}, 1, true}},
	{{{5, 6}, 0, false}, {{9, 11}, 2, true}}, {{{11, 9}, 2, false}, {{6, 4}, 0, true}},
};

/** The joint arm's post on a piece carried across a scene's joint, per that piece by its end at the joint, at its crosswalk. */
static constexpr PiecePost JOINT_PIECE_POSTS[4][2] = {
	{{{9, 8}, 3, true}, {{9, 9}, 1, false}}, {{{8, 7}, 3, false}, {{7, 7}, 1, true}},
	{{{7, 8}, 0, false}, {{7, 9}, 2, true}}, {{{9, 7}, 2, false}, {{9, 7}, 0, true}},
};

/** A mixed tile's piece far arm post on the single piece beyond, as JOINT_PIECE_POSTS moved 2.83 units nearer the scene with its crosswalk. */
static constexpr PiecePost BEYOND_PIECE_POSTS[4][2] = {
	{{{7, 10}, 3, true}, {{11, 7}, 1, false}}, {{{6, 9}, 3, false}, {{9, 5}, 1, true}},
	{{{9, 10}, 0, false}, {{5, 7}, 2, true}}, {{{7, 5}, 2, false}, {{11, 9}, 0, true}},
};

/** Where a lit tile's post for one arm stands: the tile that draws it, its spot there and, on a piece arm, its look. */
struct ArmPost {
	TileIndex on;
	LightPost spot;
	std::optional<PiecePost> piece = std::nullopt;
};

/**
 * The post on @p tile of its piece out of @p pieces that meets edge @p arm and has an end at @p joint, from @p table by
 * that piece's end at @p joint, if any.
 */
static std::optional<ArmPost> PiecePostOn(TileIndex tile, TrackBits pieces, DiagDirection arm, DiagDirection joint, const PiecePost (&table)[4][2])
{
	for (Track track : SetTrackBitIterator(pieces)) {
		const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER];
		if ((edges[0] != arm && edges[1] != arm) || (edges[0] != joint && edges[1] != joint)) continue;
		const PiecePost &post = table[track - TRACK_UPPER][edges[0] == joint ? 0 : 1];
		return ArmPost{tile, post.spot, post};
	}
	return std::nullopt;
}

/**
 * The post of a junction scene's @p arm on the plain straight across it, as far from the crosswalk there as a stock post
 * from its own: by its middle, @p in units from the scene, on the kerb LightPostOf picks. Across the joint the crosswalk
 * lies 4.5 to 7.5 units in (STRAIGHT_ARMS in tools/roadset/piece_crosswalks.py), beyond a mixed tile's piece 5.625 to
 * 8.625 in, past the bend (BENT_ARMS).
 */
static LightPost StraightArmPost(DiagDirection arm, int8_t in)
{
	const LightPost stock = LightPostOf(arm);
	const int8_t along = arm == DiagDirection::NE || arm == DiagDirection::NW ? TILE_SIZE - in : in;
	return DiagDirToAxis(arm) == Axis::X ? LightPost{along, stock.y} : LightPost{stock.x, along};
}

/**
 * A mixed tile's straight far arm post: a unit nearer the far edge than the stock one, where the piece's kerb cutting
 * past the corner leaves the pavement as wide as at a stock post (tools/roadset/light_post_spots.py).
 */
static LightPost FarArmPost(DiagDirection arm)
{
	const LightPost stock = LightPostOf(arm);
	const TileIndexDiffC outward = TileIndexDiffCByDiagDir(arm);
	return LightPost{static_cast<int8_t>(stock.x + outward.x), static_cast<int8_t>(stock.y + outward.y)};
}

/**
 * Where the post of lit tile @p tile's @p arm stands (DESIGN.md Diagonal roads): a stock tile's on its corner, a
 * mixed tile's straight far arm's by its corner, a V tile's far arms' inside their bends, its joint arm's on the plain
 * straight or the one piece across the joint, and a mixed tile's piece far arm's on the tile beyond.
 * @return The post, or std::nullopt for an arm no post fits, which bars lights (PiecesBarRoadLights).
 */
static std::optional<ArmPost> ArmPostOf(TileIndex tile, DiagDirection arm, TileIndex hold)
{
	if (!IsRoadHalfPieceSceneTile(tile)) return ArmPost{tile, LightPostOf(arm)};
	const DiagDirection joint = GetRoadHalfPieceJoint(tile);
	if (IsRoadHalfPieceMixedTile(tile) && arm == ReverseDiagDir(joint)) return ArmPost{tile, FarArmPost(arm)};
	if (!IsRoadHalfPieceMixedTile(tile) && arm != joint) return PiecePostOn(tile, GetRoadHalfPieces(tile), arm, joint, V_FAR_ARM_POSTS);
	if (hold == INVALID_TILE || hold == tile) return std::nullopt;
	const bool beyond = arm != joint;
	if (!HasRoadHalfPieces(hold)) {
		const bool past_bend = beyond && HoldsBentStraightCrosswalk(hold, ReverseDiagDir(arm));
		return ArmPost{hold, StraightArmPost(arm, past_bend ? 7 : (beyond ? 4 : 6))};
	}
	const TrackBits across = GetRoadHalfPieces(hold);
	if (!HasExactlyOneBit(across)) return std::nullopt;
	return PiecePostOn(hold, across, ReverseDiagDir(arm), ReverseDiagDir(arm), beyond ? BEYOND_PIECE_POSTS : JOINT_PIECE_POSTS);
}

/** Whether every arm of lit tile @p tile that a road leads in by stands a post. */
static bool ArmsHavePosts(TileIndex tile, const RoadLightArms &arms)
{
	return std::ranges::all_of(ARMS, [&](DiagDirection arm) {
		const RoadLightArm &held = arms[to_underlying(arm)];
		return held.hold == INVALID_TILE || ArmPostOf(held.box, held.side, held.hold).has_value();
	});
}

/** Whether a low bridge over @p tile leaves no room for posts, as for street lights. */
static bool PostsUnderLowBridge(TileIndex tile)
{
	return IsBridgeAbove(tile) && GetBridgeHeight(GetNorthernBridgeEnd(tile)) < GetTileMaxZ(tile) + 2;
}

/**
 * Whether @p tile, held on by a lit junction scene's arm, stands that arm's post: a road under no works or low bridge
 * that DrawRoadBits reaches DrawRoadLightHeldPosts on, so not lit itself and not drawn as a motorway peel.
 */
static bool HeldPostStands(TileIndex tile)
{
	return IsNormalRoadTile(tile) && !HasRoadWorks(tile) && !PostsUnderLowBridge(tile) && !IsRoadLightTile(tile) && !DrawsMotorwayPeelRoad(tile);
}

/** A post a lit junction scene stands on a tile one of its arms holds on: the scene, the arm and the spot. */
struct HeldPost {
	TileIndex lit;
	DiagDirection slot; ///< The arm's slot, whose lamp the post shows.
	DiagDirection arm; ///< The junction tile's edge the arm meets.
	ArmPost post;
};

/**
 * The posts lit junction scenes stand on @p tile, a plain straight or a single piece their arms hold on, one a scene
 * across each joint at most.
 */
static std::vector<HeldPost> HeldPostsOn(TileIndex tile)
{
	std::vector<HeldPost> posts;
	if (_road_lights.empty() || !HeldPostStands(tile)) return posts;
	std::array<DiagDirection, 2> sides;
	if (HasRoadHalfPieces(tile)) {
		const TrackBits pieces = GetRoadHalfPieces(tile);
		if (!HasExactlyOneBit(pieces) || IsRoadHalfPieceSceneTile(tile)) return posts;
		const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[FindFirstTrack(pieces) - TRACK_UPPER];
		sides = {edges[0], edges[1]};
	} else {
		const RoadBits road = GetRoadBits(tile, RoadTramType::Road);
		if (road != ROAD_X && road != ROAD_Y) return posts;
		sides = road == ROAD_X ? std::array{DiagDirection::NE, DiagDirection::SW} : std::array{DiagDirection::SE, DiagDirection::NW};
	}
	for (DiagDirection side : sides) {
		const TileIndex scene = TileBeside(tile, side);
		if (scene == INVALID_TILE || !IsRoadHalfPieceSceneTile(scene) || !IsRoadLightTile(scene)) continue;
		const DiagDirection arm = ReverseDiagDir(side);
		const std::optional<LitArm> lit = LitArmAt(scene, arm);
		if (!lit.has_value()) continue;
		const std::optional<ArmPost> post = ArmPostOf(scene, arm, lit->arm.hold);
		if (post.has_value() && post->on == tile) posts.push_back({lit->lit, lit->slot, arm, *post});
	}
	return posts;
}

/**
 * The post of a diagonal piece arm showing @p lamp, turned to its traffic as LightPostSprite's stock posts, its walk head
 * across the arm from the kerb it stands on.
 */
static SpriteID PiecePostSprite(const PiecePost &post, bool way_in, ArmLamp lamp)
{
	if (way_in) return SPR_ROAD_LIGHT_DIAGONAL_POSTS + ((post.right_kerb ? 0 : 4) + post.facing) * 4 + to_underlying(lamp);
	const uint walk = (post.facing + (post.right_kerb ? 1 : 3)) % 4;
	return SPR_ROAD_LIGHT_DIAGONAL_POSTS + 32 + walk * 2 + (lamp == ArmLamp::Walk ? 1 : 0);
}

/**
 * Adds the post of @p light's arm at edge @p arm of its junction tile at @p post on the tile @p ti, showing the lamp of
 * the arm's @p slot, a walk post unless @p way_in, with the no-trucks plate hung under its head for @p truck_sign.
 */
static void DrawArmPost(const TileInfo *ti, const RoadLight &light, DiagDirection slot, DiagDirection arm, const ArmPost &post, bool way_in, bool truck_sign)
{
	/* Before the first tick after a load every arm shows its resting green. */
	const uint16_t shown = light.shown == UINT16_MAX ? 0 : light.shown;
	const ArmLamp lamp = static_cast<ArmLamp>(GB(shown, 2 * to_underlying(slot), 2));
	const SpriteID sprite = post.piece.has_value() ? PiecePostSprite(*post.piece, way_in, lamp) : LightPostSprite(arm, way_in, lamp);
	const LightPost spot = post.spot;
	const SpriteBounds bounds{{spot.x, spot.y, 0}, {1, 1, 12}, {}};
	/* A held post may stand on a sloped straight across the joint. */
	const int z = GetSlopePixelZ(ti->x + spot.x, ti->y + spot.y);
	/* A post with no vehicle head, on an arm nothing drives in by, has nothing to hang the plate under. */
	if (!way_in || !truck_sign) {
		AddSortableSpriteToDraw(sprite, PAL_NONE, ti->x, ti->y, z, bounds);
		return;
	}
	/* Combined, the plate never sorts apart from its post, and a redraw that clips the post still draws it. */
	const SpriteID plate = DiagDirToAxis(arm) == Axis::X ? SPR_COBBLES_TRUCK_PLATE_X : SPR_COBBLES_TRUCK_PLATE_Y;
	StartSpriteCombine();
	AddSortableSpriteToDraw(sprite, PAL_NONE, ti->x, ti->y, z, bounds);
	AddSortableSpriteToDraw(plate, PAL_NONE, ti->x, ti->y, z, {bounds.origin, bounds.extent, TruckPlateOffset(arm)});
	EndSpriteCombine();
}

/** Draws the posts lit junction scenes stand on @p ti, a plain straight one of their arms holds on, with the no-trucks plate on a scene's entry arm. */
void DrawRoadLightHeldPosts(const TileInfo *ti)
{
	for (const HeldPost &post : HeldPostsOn(ti->tile)) {
		const bool way_in = HasBit(WaysIn(post.lit), to_underlying(post.slot));
		const TileIndex scene = TileBeside(ti->tile, ReverseDiagDir(post.arm));
		const bool plate = way_in && SceneTruckSignArms(scene).Any(DiagDirToRoadBits(post.arm));
		DrawArmPost(ti, _road_lights.at(post.lit), post.slot, post.arm, post.post, way_in, plate);
	}
}

/** Whether the roadside tree or street lamp at @p x, @p y on @p tile gives way to a lit junction scene's post close by. */
bool RoadDetailGivesWayToPost(TileIndex tile, int x, int y)
{
	for (const HeldPost &post : HeldPostsOn(tile)) {
		if (std::abs(post.post.spot.x - x) <= 3 && std::abs(post.post.spot.y - y) <= 3) return true;
	}
	return false;
}

/** Where along its road a zebra's signs stand, in tile units: beside the middle of its stripes. */
static int8_t ZebraSignAlong(TileIndex tile)
{
	switch (BentStraightCrosswalkArm(tile)) {
		case DiagDirection::NE: case DiagDirection::NW: return 7;
		case DiagDirection::SE: case DiagDirection::SW: return 9;
		default: return 8;
	}
}

/**
 * Draws a zebra's stripes on its ground. They are the paved road's, the grass road's for @p ground_set 1, whose
 * asphalt has its own grain and a ragged verge, or the cobbles' for COBBLES_GROUND_SET. A junction's crosswalks are
 * drawn with its ground, in road_cmd.cpp.
 */
void DrawRoadLightGround(const TileInfo *ti, uint ground_set)
{
	if (_road_lights.empty() || FindLitTile(ti->tile) == nullptr || !CanHaveRoadLights(ti->tile)) return;
	/* A tramway alone has no carriageway to paint. */
	if (GetRoadTypeRoad(ti->tile) == INVALID_ROADTYPE) return;
	const RoadBits arms = GetAllRoadBits(ti->tile);
	if (!IsZebraBits(arms)) return;
	const SpriteID zebras = ground_set == 1 ? SPR_ROAD_ZEBRA_GRASS_X : ground_set == COBBLES_GROUND_SET ? SPR_COBBLES_ZEBRA_X : SPR_ROAD_ZEBRA_X;
	/* Past the bend a mixed tile's piece spreads into the straight, as the crosswalk there lies (DESIGN.md Diagonal roads). */
	const DiagDirection bent = BentStraightCrosswalkArm(ti->tile);
	if (bent != DiagDirection::Invalid) {
		DrawGroundSprite(BentStraightCrosswalkSprite(bent, ground_set), PAL_NONE);
		return;
	}
	if (ti->tileh != SLOPE_FLAT) {
		DrawGroundSprite(zebras + 2 + to_underlying(GetInclinedSlopeDirection(ti->tileh)), PAL_NONE);
		return;
	}
	DrawGroundSprite(arms == ROAD_X ? zebras : zebras + 1, PAL_NONE);
}

/**
 * Draws a light on the kerb by each arm of a lit junction, or a zebra's sign on each kerb beside its stripes. Each arm
 * of @p truck_signs has the no-trucks plate hung on its post under the vehicle head.
 * @return The arms of @p truck_signs whose plate it hung, so the caller stands the sign on the rest.
 */
RoadBits DrawRoadLights(const TileInfo *ti, RoadBits truck_signs)
{
	if (_road_lights.empty()) return {};
	const TileIndex key = LightKeyTile(ti->tile);
	auto it = _road_lights.find(key);
	if (it == _road_lights.end() || !CanHaveRoadLights(ti->tile)) return {};
	const RoadLight &light = it->second;
	if (PostsUnderLowBridge(ti->tile)) return {};
	const RoadBits arms = GetAllRoadBits(ti->tile);
	if (IsZebraBits(arms)) {
		const bool along_x = arms == ROAD_X;
		const SpriteID sign = along_x ? SPR_ROAD_ZEBRA_SIGN_X : SPR_ROAD_ZEBRA_SIGN_Y;
		const int8_t along = ZebraSignAlong(ti->tile);
		for (int8_t kerb : {int8_t{1}, int8_t{14}}) {
			const LightPost post = along_x ? LightPost{along, kerb} : LightPost{kerb, along};
			const int z = ti->z + GetPartialPixelZ(post.x, post.y, ti->tileh);
			AddSortableSpriteToDraw(sign, PAL_NONE, ti->x, ti->y, z, {{post.x, post.y, 0}, {1, 1, 12}, {}});
		}
		return {};
	}
	const uint8_t ways_in = WaysIn(key);
	RoadBits plated{};
	for (DiagDirection arm : ARMS) {
		if (!arms.Any(DiagDirToRoadBits(arm))) continue;
		const std::optional<LitArm> lit = LitArmAt(ti->tile, arm);
		if (!lit.has_value()) continue;
		const std::optional<ArmPost> post = ArmPostOf(ti->tile, arm, lit->arm.hold);
		if (!post.has_value()) continue;
		const bool way_in = HasBit(ways_in, to_underlying(lit->slot));
		const bool plate = way_in && truck_signs.Any(DiagDirToRoadBits(arm));
		/* A post on the tile the arm holds on hangs the plate there, when DrawRoadLightHeldPosts draws it. */
		if (post->on != ti->tile) {
			const std::vector<HeldPost> held = HeldPostsOn(post->on);
			if (plate && std::ranges::any_of(held, [arm](const HeldPost &one) { return one.arm == arm; })) plated.Set(DiagDirToRoadBits(arm));
			continue;
		}
		DrawArmPost(ti, light, lit->slot, arm, *post, way_in, plate);
		if (plate) plated.Set(DiagDirToRoadBits(arm));
	}
	return plated;
}

/**
 * Where an old centre's no-trucks sign stands on its entry arm @p arm, in tile units: at the tile's outer edge, a unit
 * further into the road than the light post on that kerb, so it never stands on a light post, street lamp or zebra sign.
 */
static LightPost TruckSignSpot(DiagDirection arm)
{
	const LightPost post = LightPostOf(arm);
	auto edge = [](int8_t at) { return static_cast<int8_t>(at < 8 ? 0 : 15); };
	auto inward = [](int8_t at) { return static_cast<int8_t>(at < 8 ? at + 1 : at - 1); };
	if (DiagDirToAxis(arm) == Axis::X) return {edge(post.x), inward(post.y)};
	return {inward(post.x), edge(post.y)};
}

/** Whether a road vehicle on @p next drives onto @p tile beside it across @p tile's edge @p arm, by the trackdirs both roads and their one-way rules allow. */
static bool TruckSignDrivesIn(TileIndex tile, TileIndex next, DiagDirection arm)
{
	if (IsTileType(next, TileType::TunnelBridge) || IsLevelCrossingTile(next) || IsRoadDepotTile(next)) return false;
	const DiagDirection inward = ReverseDiagDir(arm);
	/* The side lets a bay stop answer only for its open side, as for DrivesOut. */
	const TrackdirBits onto = GetTileTrackStatus(tile, TransportType::Road, RoadTramType::Road, arm).trackdirs & DiagdirReachesTrackdirs(inward);
	if (onto == TRACKDIR_BIT_NONE) return false;
	/* Works outside leave the sign standing, as works leave a stock tile's lamps beside them. */
	const TrackdirBits from = RoadTrackdirsThroughWorks(next, inward);
	for (Trackdir td : SetTrackdirBitIterator(from)) {
		if (TrackdirToExitdir(td) == inward) return true;
	}
	return false;
}

/**
 * The arms out of @p arms of a road drawn on the old centre's cobbles, when @p cobbled, that a road vehicle drives in
 * by from outside the old centre, while its town keeps trucks out, so each carries the no-trucks sign (DESIGN.md
 * Trucks off the old centre). Reading trackdirs leaves out stubs, tram-only roads and roads one way out. Road works
 * on the tile hide its signs, as its lamps, and works outside do not.
 */
RoadBits OldCentreTruckSignArms(TileIndex tile, bool cobbled, RoadBits arms)
{
	if (!cobbled) return {};
	if (PostsUnderLowBridge(tile)) return {};
	/* Works on the tile take its sign away with its lamps and posts. */
	if (IsNormalRoadTile(tile) && HasRoadWorks(tile)) return {};
	RoadBits signs{};
	bool rule_read = false;
	for (DiagDirection arm : {DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW}) {
		const RoadBits arm_bits = DiagDirToRoadBits(arm);
		if (!arms.Any(arm_bits)) continue;
		/* A custom bridge head's arm onto its bridge has the tile under the bridge beside it, not a road in. */
		if (IsTileType(tile, TileType::TunnelBridge) && GetTunnelBridgeDirection(tile) == arm) continue;
		const TileIndex next = TileBeside(tile, arm);
		if (next == INVALID_TILE || InOldCentre(next) || !TruckSignDrivesIn(tile, next, arm)) continue;
		/* Read once a tile and only at an entry, since finding the zone scans the old centres. */
		if (!rule_read) {
			const TownZone *centre = OldCentreOn(tile);
			if (centre == nullptr || !CouncilTownHolds(centre->town, CouncilKind::Trucks)) return {};
			rule_read = true;
		}
		signs.Set(arm_bits);
	}
	return signs;
}

/** The street lamps and light posts standing on a tile, read once for a sign's walk along its kerb. */
struct TruckSignBlockers {
	std::array<NightSpot, 2 * std::tuple_size_v<NightSpots>> spots{};
	uint count = 0;

	explicit TruckSignBlockers(TileIndex tile)
	{
		NightSpots lamps{};
		const uint lamp_count = StreetLampSpots(tile, lamps);
		NightSpots posts{};
		const uint post_count = RoadLightPostSpots(tile, posts);
		for (uint i = 0; i < lamp_count; i++) this->spots[this->count++] = lamps[i];
		for (uint i = 0; i < post_count; i++) this->spots[this->count++] = posts[i];
	}

	/** Whether one of them stands on spot @p x, @p y or within a unit of it. */
	bool Near(int x, int y) const
	{
		return std::ranges::any_of(std::span(this->spots).first(this->count), [x, y](const NightSpot &spot) { return std::abs(spot.x - x) <= 1 && std::abs(spot.y - y) <= 1; });
	}
};

/** How far into a bent straight a sign walks its 45 degree kerb: each unit in is a unit nearer the middle line, and past 2 it leaves the kerb's stock margin for the asphalt. */
static constexpr int BENT_SIGN_DEPTH = 2;

/**
 * Where the no-trucks sign stands on arm @p arm of @p tile, crossed at 45 degrees by a piece along @p track: on the
 * right-hand kerb of a vehicle driving in, from the edge's corner on that side, which lies 4 root 2 units off the
 * piece's middle line, along the kerb into the tile past a crosswalk's bars or their spill, a street lamp or a light
 * post. A piece whose own cut corner it is has the corner alone.
 */
static std::optional<LightPost> PieceTruckSignSpot(TileIndex tile, DiagDirection arm, Track track)
{
	const LightPost post = LightPostOf(arm);
	const int corner_x = post.x < 8 ? 0 : 16;
	const int corner_y = post.y < 8 ? 0 : 16;
	/* Driving in along an upper or lower piece keeps x + y, along a left or right one x - y. */
	const bool sum = track == TRACK_UPPER || track == TRACK_LOWER;
	const Axis axis = DiagDirToAxis(arm);
	const int inward = arm == DiagDirection::NE || arm == DiagDirection::NW ? 1 : -1;
	const int across = sum ? -inward : inward;
	const int dx = axis == Axis::X ? inward : across;
	const int dy = axis == Axis::Y ? inward : across;
	const std::vector<CrosswalkBand> crosswalks = CrosswalkBandsOn(tile);
	const TruckSignBlockers blockers(tile);
	auto clear = [&](int x, int y) {
		const bool on_bars = std::ranges::any_of(crosswalks, [x, y](const CrosswalkBand &band) { return band.Covers(x, y); });
		return !on_bars && !blockers.Near(x, y);
	};
	/* A bent straight's 45 degree kerb nears the middle line a unit a step, so its walk stops at the stock margin. */
	const int max_depth = HasRoadHalfPieces(tile) ? TILE_SIZE : BENT_SIGN_DEPTH;
	bool in_tile = false;
	for (int x = corner_x, y = corner_y; ; x += dx, y += dy) {
		const bool inside = IsInsideMM(x, 0, 16) && IsInsideMM(y, 0, 16);
		if (!inside && in_tile) break;
		/* The corner itself lies off the tile at 16, where the kerb's first spot inside is a step along. */
		if (!inside) {
			if (std::abs(x - corner_x) > 1) break;
			continue;
		}
		in_tile = true;
		const int depth = std::abs(axis == Axis::X ? x - corner_x : y - corner_y);
		if (depth > max_depth) break;
		if (clear(x, y)) return LightPost{static_cast<int8_t>(x), static_cast<int8_t>(y)};
	}
	if (in_tile) return std::nullopt;
	/* A piece whose own cut corner it is leaves only the corner, which DrawOldCentreTruckSigns draws at 16 from a unit in. */
	if (!clear(corner_x, corner_y) || blockers.Near(std::min(corner_x, 15), std::min(corner_y, 15))) return std::nullopt;
	return LightPost{static_cast<int8_t>(corner_x), static_cast<int8_t>(corner_y)};
}

/**
 * Draws the no-trucks sign standing on each arm of @p truck_signs, facing the camera on either side of the road as a
 * zebra's does: at TruckSignSpot, or where @p diagonal names the piece crossing an arm at 45 degrees, at
 * PieceTruckSignSpot. The caller leaves out the arms whose sign hangs on a light post (DrawRoadLights).
 */
void DrawOldCentreTruckSigns(const TileInfo *ti, RoadBits truck_signs, const RoadStraightBends &diagonal)
{
	if (truck_signs.None()) return;
	for (DiagDirection arm : {DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW}) {
		if (!truck_signs.Any(DiagDirToRoadBits(arm))) continue;
		const Track track = diagonal[to_underlying(arm)];
		const std::optional<LightPost> spot = track == INVALID_TRACK ? TruckSignSpot(arm) : PieceTruckSignSpot(ti->tile, arm, track);
		if (!spot.has_value()) continue;
		/* Both faces read on a 45 degree kerb, so a piece's sign keeps its arm's, as a stock arm's does. */
		const SpriteID sign = DiagDirToAxis(arm) == Axis::X ? SPR_COBBLES_TRUCK_SIGN_X : SPR_COBBLES_TRUCK_SIGN_Y;
		/* A piece of this tile lies level at its half's middle, a slope or not. */
		const bool own_piece = track != INVALID_TRACK && HasRoadHalfPieces(ti->tile) && HasBit(GetRoadHalfPieces(ti->tile), track);
		/* A spot on the tile's far edge at 16 keeps its box a unit in, so it sorts with this tile. */
		const int8_t box_x = std::min<int8_t>(spot->x, 15);
		const int8_t box_y = std::min<int8_t>(spot->y, 15);
		const auto [at_x, at_y] = own_piece ? HALF_PIECE_MIDDLES[track - TRACK_UPPER] : std::pair<int, int>{box_x, box_y};
		const int z = ti->z + GetPartialPixelZ(at_x, at_y, ti->tileh);
		const Coord3D<int8_t> shift{static_cast<int8_t>(spot->x - box_x), static_cast<int8_t>(spot->y - box_y), 0};
		AddSortableSpriteToDraw(sign, PAL_NONE, ti->x, ti->y, z, {{box_x, box_y, 0}, {1, 1, 12}, shift});
	}
}

/**
 * Spots of the posts or zebra signs DrawRoadLights stands on @p tile, so the night lights put a glow at each, or of the
 * posts lit junction scenes stand on it (DrawRoadLightHeldPosts).
 */
uint RoadLightPostSpots(TileIndex tile, NightSpots &spots)
{
	if (_road_lights.empty() || PostsUnderLowBridge(tile)) return 0;
	if (!_road_lights.contains(LightKeyTile(tile)) || !CanHaveRoadLights(tile)) {
		uint count = 0;
		for (const HeldPost &post : HeldPostsOn(tile)) spots[count++] = {post.post.spot.x, post.post.spot.y};
		return count;
	}
	const RoadBits arms = GetAllRoadBits(tile);
	if (IsZebraBits(arms)) {
		const bool along_x = arms == ROAD_X;
		const int8_t along = ZebraSignAlong(tile);
		spots[0] = along_x ? NightSpot{along, 1} : NightSpot{1, along};
		spots[1] = along_x ? NightSpot{along, 14} : NightSpot{14, along};
		return 2;
	}
	uint count = 0;
	for (DiagDirection arm : ARMS) {
		if (!arms.Any(DiagDirToRoadBits(arm))) continue;
		const std::optional<LitArm> lit = LitArmAt(tile, arm);
		if (!lit.has_value()) continue;
		const std::optional<ArmPost> post = ArmPostOf(tile, arm, lit->arm.hold);
		if (post.has_value() && post->on == tile) spots[count++] = {post->spot.x, post->spot.y};
	}
	return count;
}

/** Adds the lights or the zebra to a road tile's land info. */
void AddRoadLightTileDesc(TileIndex tile, TileDesc &td)
{
	if (!IsRoadLightTile(tile)) return;
	const bool zebra = IsZebraRoadBits(tile);
	const Owner owner = _road_lights.at(LightKeyTile(tile)).owner;
	if (Company::IsValidID(owner)) {
		td.notes.push_back(GetString(zebra ? STR_LAI_ROAD_ZEBRA_BY : STR_LAI_ROAD_LIGHTS_JUNCTION_BY, owner));
	} else {
		td.notes.push_back(GetString(zebra ? STR_LAI_ROAD_ZEBRA : STR_LAI_ROAD_LIGHTS_JUNCTION));
	}
}

/** How far, in tiles each way, a road change reaches the lights it can make fall: an arm, the room and stop walks past it and the lights past a junction. */
static constexpr int BUILD_FALL_BOX = std::max(3 + 3 * EXIT_LOOKAHEAD_TILES, 3 + 2 * STOP_RUN_TILES);

StringID RoadLightBuildError(std::initializer_list<TileIndex> tiles, const std::function<void()> &change)
{
	return RoadLightBuildError(std::span<const TileIndex>(tiles.begin(), tiles.size()), change);
}

StringID RoadLightBuildError(std::span<const TileIndex> tiles, const std::function<void()> &change, bool falls_allowed)
{
	if (_road_lights.empty()) return INVALID_STRING_ID;
	std::vector<TileIndex> standing;
	for (const auto &[key, light] : _road_lights) {
		const bool near = std::ranges::any_of(tiles, [&](TileIndex t) { return DistanceMax(key, t) <= static_cast<uint>(BUILD_FALL_BOX); });
		if (near && RoadLightStands(key)) standing.push_back(key);
	}
	if (standing.empty()) return INVALID_STRING_ID;
	struct SavedTile {
		TileIndex tile;
		Tile m;
		TileExtended me;
	};
	std::vector<SavedTile> saved;
	for (TileIndex t : tiles) saved.push_back({t, _m[t], _me[t]});
	std::vector<std::array<int, 4>> shortfalls_before;
	for (TileIndex key : standing) shortfalls_before.push_back(LitStopShortfalls(key));
	RoadLightTrialScope trial;
	change();
	StringID error = INVALID_STRING_ID;
	bool stop_short = false;
	for (size_t i = 0; i < standing.size(); i++) {
		const TileIndex key = standing[i];
		if (RoadLightStands(key)) {
			/* A stop already short in a save stays as it is, so only a build that shortens one further is refused. */
			const std::array<int, 4> shortfalls_after = LitStopShortfalls(key);
			for (size_t slot = 0; slot < shortfalls_after.size(); slot++) {
				if (shortfalls_after[slot] > 0 && shortfalls_after[slot] > shortfalls_before[i][slot]) stop_short = true;
			}
			continue;
		}
		if (falls_allowed) continue;
		error = RoadLightNeighbourError(key, false);
		if (error == INVALID_STRING_ID) error = STR_ERROR_ROAD_LIGHTS_WOULD_GO_DARK;
		break;
	}
	if (error == INVALID_STRING_ID && stop_short) error = STR_ERROR_ROAD_LIGHTS_STOP_TOO_SHORT;
	for (const SavedTile &tile : saved | std::views::reverse) {
		_m[tile.tile] = tile.m;
		_me[tile.tile] = tile.me;
	}
	return error;
}

/** How far, in tiles each way, a light reaches the lights whose arms it can make fall: a scene's arm ends two tiles out and the check looks one past. */
static constexpr int LIGHT_FALL_BOX = 3;

/** Whether a new light on @p tile would make a lit tile near it fall by the rule RoadLightNeighboursChanged drops by, so the build refuses it. */
static bool MakesLightFall(TileIndex tile)
{
	RoadLightTrialScope trial;
	_road_lights.try_emplace(tile);
	bool falls = false;
	for (int dy = -LIGHT_FALL_BOX; dy <= LIGHT_FALL_BOX && !falls; dy++) {
		for (int dx = -LIGHT_FALL_BOX; dx <= LIGHT_FALL_BOX && !falls; dx++) {
			const TileIndex near = TileAddWrap(tile, dx, dy);
			if (near == INVALID_TILE || near == tile || !_road_lights.contains(near)) continue;
			falls = !RoadLightStands(near);
		}
	}
	_road_lights.erase(tile);
	return falls;
}

/**
 * Builds or removes traffic lights at a junction, or a zebra crossing on a straight road.
 * @param flags Operation to perform.
 * @param tile Tile of the junction or straight road.
 * @param remove Whether to take the lights away.
 * @return The cost of this operation or an error.
 */
CommandCost CmdBuildRoadLights(DoCommandFlags flags, TileIndex tile, bool remove)
{
	if (tile >= Map::Size()) return CMD_ERROR;
	tile = LightKeyTile(tile);
	auto it = _road_lights.find(tile);
	if (remove) {
		if (it == _road_lights.end()) return CommandCost(STR_ERROR_ROAD_LIGHTS_NONE_HERE);
		const Owner owner = it->second.owner;
		if (_current_company != OWNER_DEITY && Company::IsValidID(owner)) {
			CommandCost ret = CheckOwnership(owner);
			if (ret.Failed()) return ret;
		}
		if (flags.Test(DoCommandFlag::Execute)) {
			ForgetBoxEntries(tile);
			_road_lights.erase(it);
			DropRoadLightArmsCache();
			MarkLitWalkTiles(tile);
			RebuildRoadLightIndex();
			MarkLitTileDirty(tile);
			HalfPieceNeighboursChanged(tile, false);
		}
		return CommandCost(ExpensesType::Construction, _price[Price::ClearSignals]);
	}

	if (it != _road_lights.end()) return CommandCost(STR_ERROR_ALREADY_BUILT);
	if (!IsNormalRoadTile(tile)) return CommandCost(STR_ERROR_ROAD_LIGHTS_NEED_JUNCTION);
	if (IsMotorwayRoadTile(tile)) return CommandCost(STR_ERROR_MOTORWAY_NO_LIGHTS);
	if (SceneArmTooShort(tile)) return CommandCost(STR_ERROR_ROAD_LIGHTS_ARM_TOO_SHORT);
	if (PiecesBarRoadLights(tile)) return CommandCost(STR_ERROR_ROAD_DIAGONAL_NO_LIGHTS);
	/* Refused rather than moved to the junction tile, since a straight between two junctions is held on by both. */
	bool on_before = false;
	/* A zebra past the bend lies where an unlit scene's crosswalk would, so only lighting that scene is refused then (DESIGN.md Diagonal roads). */
	const DiagDirection bent = IsZebraBits(GetAllRoadBits(tile)) ? BentStraightCrosswalkArm(tile) : DiagDirection::Invalid;
	const TileIndex bent_scene = bent != DiagDirection::Invalid ? TileBeside(tile, bent) : INVALID_TILE;
	const TileIndex unlit_bent_scene = bent_scene != INVALID_TILE && !_road_lights.contains(LightKeyTile(bent_scene)) ? bent_scene : INVALID_TILE;
	if (SceneHeldOn(tile, false, &on_before, unlit_bent_scene) != INVALID_TILE) return CommandCost(on_before ? STR_ERROR_ROAD_LIGHTS_ON_HELD_ARM : STR_ERROR_ROAD_LIGHTS_ON_JUNCTION_TILE);
	const RoadBits arms = GetAllRoadBits(tile);
	if (arms.Count() < 3 && !IsZebraBits(arms)) return CommandCost(STR_ERROR_ROAD_LIGHTS_NEED_JUNCTION);
	for (TileIndex on : {tile, BoxPartner(tile)}) {
		if (on == INVALID_TILE) continue;
		if (!IsNormalRoadTile(on) || !CanHaveRoadLights(on)) return CommandCost(STR_ERROR_ROAD_LIGHTS_NEED_FLAT);
		if (IsMotorwayRoadTile(on)) return CommandCost(STR_ERROR_MOTORWAY_NO_LIGHTS);
		for (RoadTramType rtt : {RoadTramType::Road, RoadTramType::Tram}) {
			if (GetRoadType(on, rtt) == INVALID_ROADTYPE) continue;
			const Owner owner = GetRoadOwner(on, rtt);
			if (owner == OWNER_TOWN || owner == OWNER_NONE || _current_company == OWNER_DEITY) continue;
			CommandCost ret = CheckOwnership(owner);
			if (ret.Failed()) return ret;
		}
	}
	const StringID neighbour_error = RoadLightNeighbourError(tile, true);
	if (neighbour_error != INVALID_STRING_ID) return CommandCost(neighbour_error);
	/* A lit scene refuses a light beside its hold tile on any side, not only along this tile's arms, so it would fall. */
	for (DiagDirection side : ARMS) {
		const TileIndex next = TileBeside(tile, side);
		if (next != INVALID_TILE && SceneHeldOn(next, true) != INVALID_TILE) return CommandCost(STR_ERROR_ROAD_LIGHTS_TOO_CLOSE);
	}
	if (MakesLightFall(tile)) return CommandCost(STR_ERROR_ROAD_LIGHTS_TOO_CLOSE);
	const std::array<int, 4> stop_shortfalls = LitStopShortfalls(tile);
	if (std::ranges::any_of(stop_shortfalls, [](int shortfall) { return shortfall > 0; })) return CommandCost(STR_ERROR_ROAD_LIGHTS_STOP_TOO_SHORT);

	if (flags.Test(DoCommandFlag::Execute)) {
		RoadLight &light = _road_lights[tile];
		DropRoadLightArmsCache();
		light.box_side = RoadLightMapBoxSide(tile);
		MarkLitWalkTiles(tile);
		light.owner = _current_company == OWNER_DEITY ? OWNER_NONE : _current_company;
		for (TileIndex box : {tile, BoxPartner(tile)}) {
			if (box == INVALID_TILE) continue;
			for (RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(box)) {
				if (std::ranges::find(light.inside_at_build, u->First()->index) == light.inside_at_build.end()) light.inside_at_build.push_back(u->First()->index);
				/* Never let in by this light, so a slot it holds is another box's. */
				SetRoadVehBoxInSlot(u->First()->rvflags, std::nullopt);
			}
		}
		for (TileIndex on : SceneHoldTiles(tile)) {
			if (on == INVALID_TILE) continue;
			for (RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(on)) {
				if (std::ranges::find(light.inside_at_build, u->First()->index) == light.inside_at_build.end()) light.inside_at_build.push_back(u->First()->index);
				SetRoadVehBoxInSlot(u->First()->rvflags, std::nullopt);
			}
		}
		RebuildRoadLightIndex();
		for (TileIndex on : SceneHoldTiles(tile)) {
			if (on == INVALID_TILE) continue;
			for (RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(on)) {
				/* Let in by this light, so its moves count toward the light's faults like any other entry. */
				if (LetInTurnUnderFreshLight(u, tile)) std::erase(light.inside_at_build, u->First()->index);
			}
		}
		MarkLitTileDirty(tile);
		HalfPieceNeighboursChanged(tile, false);
	}
	return CommandCost(ExpensesType::Construction, _price[Price::BuildSignals]);
}
