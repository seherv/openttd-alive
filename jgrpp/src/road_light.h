/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_light.h Traffic lights on road junctions and zebra crossings on straight roads. Both give walkers their turn when pressed. */

#ifndef ROAD_LIGHT_H
#define ROAD_LIGHT_H

#include "company_type.h"
#include "date_type.h"
#include "direction_type.h"
#include "engine_type.h"
#include "gfx_type.h"
#include "pathfinder/pathfinder_type.h"
#include "road_map.h"
#include "road_type.h"
#include "station_type.h"
#include "strings_type.h"
#include "tile_type.h"
#include "track_type.h"
#include "vehicle_type.h"

#include <array>
#include <functional>
#include <initializer_list>
#include <map>
#include <tuple>
#include <optional>
#include <span>
#include <vector>

struct RoadVehicle;
struct WalkZone;
struct TileDesc;
struct TileInfo;

/** Ticks of the light cycle, measured with tools/roadlights/ (DESIGN.md Roads and town streets, Traffic lights). */
static constexpr ScaledTickCounter ROAD_LIGHT_AMBER_TICKS = 24;      ///< Amber before a road goes red, when no vehicle on it goes in.
static constexpr ScaledTickCounter ROAD_LIGHT_WALK_TICKS = 150;      ///< A walk turn, every arm red. It is 2 tiles of walk, so a walker who stepped in at its start is across.
static constexpr ScaledTickCounter ROAD_LIGHT_WALK_GAP_TICKS = 160;  ///< Least time from a walk turn's end until a press is acted on.
static constexpr ScaledTickCounter ROAD_LIGHT_KEEP_TICKS = DriveTicks(VehicleType::Road, 60);      ///< Longest vehicles close by, 2 tiles, keep their green after a press is acted on.
static constexpr ScaledTickCounter ROAD_LIGHT_CLEAR_MAX_TICKS = 300; ///< Longest the light waits for the tile to empty before a walk turn, then gives up.
static constexpr ScaledTickCounter ROAD_LIGHT_MAX_GREEN_TICKS = 160; ///< Longest one road keeps the other red while a vehicle waits there.
static constexpr ScaledTickCounter ROAD_LIGHT_HOLD_TICKS = 8; ///< Green kept after the last vehicle went in, with none coming, about the gap between two following vehicles.
static constexpr ScaledTickCounter ROAD_LIGHT_YIELD_TICKS = 90;      ///< Wait after which a vehicle turning across oncoming traffic goes first.
static constexpr ScaledTickCounter ROAD_LIGHT_BACKSTOP_TICKS = 1480; ///< Wait after which a vehicle goes in anyway, as one blocked by another vehicle does.
static constexpr uint16_t STUCK_INSIDE_TICKS = 90; ///< Ticks a vehicle stands behind the one ahead before the light lets crossing traffic drive through it.

/** Ticks a press bucket covers, and buckets ahead a light remembers. Presses past that horizon, on walks over 41 tiles, are dropped. */
static constexpr ScaledTickCounter ROAD_LIGHT_PRESS_BUCKET_TICKS = 24;
static constexpr uint ROAD_LIGHT_PRESS_BUCKETS = 128;
static_assert(ROAD_LIGHT_PRESS_BUCKETS % 64 == 0);

/** Where a light is in serving a press. Between presses it rests and lets in every vehicle whose path is clear. */
enum class RoadLightPhase : uint8_t {
	Rest,  ///< Vehicles go in whenever their path is clear.
	Keep,  ///< A press is acted on: vehicles close by can still go in until phase_end.
	Amber, ///< No vehicle goes in, amber until phase_end. Junctions only.
	Clear, ///< Every arm red, waiting for the vehicles inside to leave.
	Walk,  ///< The walk turn until phase_end, every arm red.
	End,
};

/** A road of a junction, or none. */
enum class RoadLightAxis : uint8_t {
	X,
	Y,
	None,
};

/** The state of one lit tile, saved in RLIT except the fields marked not saved. */
struct RoadLight {
	Owner owner = INVALID_OWNER;                ///< Company that built the lights.
	RoadLightPhase phase = RoadLightPhase::Rest;
	RoadLightAxis hold = RoadLightAxis::None;   ///< Road held red so a vehicle waiting on the other gets its turn.
	uint8_t wait_conflict = 0;                  ///< Per arm bit, its waiting vehicle was last refused for a crossing path inside, so it can claim its turn.
	uint8_t wait_room = 0;                      ///< Per arm bit, its waiting vehicle has no room past the tile, so it claims nothing.
	uint8_t wait_trip = 0;                      ///< Per arm bit, its waiting vehicle is a tram asking for the round trip to the stub by its wait_exit. Saved in wait_conflict's high bits.
	uint8_t wait_edge = 0;                      ///< Per arm bit, its waiting vehicle asks for an edge turn (RoadLightMove::edge_turn). Saved in wait_room's high bits.
	bool press_pending = false;                 ///< A walker pressed and the next walk turn serves it.
	ScaledTickCounter phase_end = 0;            ///< Tick the Keep, Amber or Walk phase ends, or the Clear phase gives up.
	ScaledTickCounter hold_start = 0;           ///< Tick the hold began, moved on by each walk turn under it. Its road shows amber for ROAD_LIGHT_AMBER_TICKS from a real start.
	ScaledTickCounter first_press = 0;          ///< Tick of the oldest press the next walk turn serves.
	ScaledTickCounter last_walk_end = 0;        ///< Tick the last walk turn ended.
	std::array<ScaledTickCounter, 2> last_entry{}; ///< Per road, tick a vehicle last went in on it.
	std::array<uint64_t, ROAD_LIGHT_PRESS_BUCKETS / 64> presses{}; ///< Ring of press buckets by absolute bucket number, each bit a walker due in that bucket.
	std::array<ScaledTickCounter, 4> wait_since{}; ///< Per arm, tick the vehicle at its stop line began waiting, 0 for none.
	std::array<ScaledTickCounter, 4> last_ask{};   ///< Per arm, tick a vehicle last asked to go in.
	std::array<DiagDirection, 4> wait_exit{};      ///< Per arm, the arm the waiting vehicle leaves by.
	DiagDirection box_side = DiagDirection::Invalid; ///< Side of the key tile its two-tile box's other tile lies on, as the map last showed it, else Invalid.
	uint16_t shown = UINT16_MAX;                   ///< Lamps last drawn, not saved, so a change redraws the tile.
	uint8_t ways_in = UINT8_MAX;                   ///< WaysIn at the last shape check, kept to redraw the tile when it changes. Not saved.
	bool awake = false;                            ///< In the list the tick steps, not saved. A light out of it would change nothing if stepped.
	std::vector<VehicleID> inside_at_build;        ///< Fronts of the vehicles inside when the lights went up and still partly inside, for the fault counts only, not saved.
	uint32_t stopped_ticks = 0;                    ///< Ticks the tile held a vehicle standing still, for the test console only, not saved.
	uint32_t refused = 0;                          ///< Asks refused, for the test console only, not saved.
	uint32_t entries = 0;                          ///< Vehicles that went in, for the test console only, not saved.
};

/**
 * Every lit tile, by tile. A tile is lit while it is in here and is still a plain road junction or straight road. The
 * tick drops one that is not within 64 ticks, and every reader treats a tile that is not as unlit at once.
 */
extern std::map<TileIndex, RoadLight> _road_lights;

/** A move a light granted a front, kept for the test console's planbreak count only. */
struct RoadLightGrantedPlan {
	TileIndex lit;      ///< The light's tile.
	TileIndex entered;  ///< The tile the front asked to enter (RoadLightLetsIn).
	DiagDirection in;   ///< The arm it comes in by.
	DiagDirection out;  ///< The arm it was let out by, @c in for a turn back.
	bool known;         ///< Whether @c out was known.
	bool active;        ///< Whether the front went in on it (OnRoadLightEntered).
	uint64_t roads;     ///< The road on and round J and the tile asked from at the grant (PlanRoadsPrint), as a map change since may plan again.
};

/** Light counts for the test console. Not saved, and no game state reads them. */
struct RoadLightStats {
	bool counting = false;       ///< Whether the faults and timings are counted, from the first reset on, since they cost a vehicle scan a light each tick.
	ScaledTickCounter since = 0; ///< Tick the counts were last reset.
	uint64_t asks = 0;           ///< Vehicles that asked to go in.
	uint64_t refused = 0;        ///< Asks refused.
	uint64_t entries = 0;        ///< Vehicles that went in.
	uint64_t holds = 0;          ///< Times a road was held red for a vehicle waiting on the other.
	uint64_t flips = 0;          ///< Times a hold moved to the other road at the maximum green.
	uint64_t conflicts = 0;      ///< Ticks a lit tile held two vehicles on crossing paths.
	TileIndex conflict_tile = INVALID_TILE; ///< The first tile that did.
	uint64_t stopped_inside = 0; ///< Ticks a lit tile held a vehicle standing still.
	TileIndex stopped_tile = INVALID_TILE; ///< The first tile that did.
	uint64_t line_stands = 0;    ///< Ticks a front stood within 2 units before a junction scene's stop line on a tile its arm holds on.
	int line_gap_min = INT_MAX;  ///< Nearest such a front stood to the line, in hundredths of a unit.
	int line_gap_max = INT_MIN;  ///< Farthest.
	uint64_t line_off = 0;       ///< Ticks such a front stood on red a drive step or more short of the line (1 unit, 1.41 on a piece lane).
	TileIndex line_off_tile = INVALID_TILE; ///< The first hold tile where one did.
	uint64_t edge_waits = 0;     ///< Ticks a front stood still past a scene's line it was never let past, at the scene's edge (WaitsAtSceneEdge).
	uint64_t over_bar_fronts = 0; ///< Ticks a front held at a scene's line, not an edge waiter, was measured for over_bar.
	uint64_t turn_held_fronts = 0; ///< Ticks a front held at a scene's line stood within two units behind its own line.
	uint64_t turn_held = 0;      ///< Ticks such a front faced 45 or 90 degrees off its lane, still turning.
	uint64_t stop_past_fronts = 0; ///< Ticks a front loading at a drive-through stop on a held stretch or the tile before it was measured for stop_past.
	uint64_t stop_past = 0;      ///< Ticks such a front stood past its line.
	TileIndex stop_past_tile = INVALID_TILE; ///< The first tile where one did.
	uint64_t over_bar = 0;       ///< Ticks a front held at a scene's line, not an edge waiter, stood with its drawn front (DrawnFrontReach) past the crosswalk's near bar.
	TileIndex over_bar_tile = INVALID_TILE; ///< The first tile where one did.
	uint64_t edge_bar = 0;       ///< Ticks a front held under red at J's own edge stood with its drawn front past the edge, where a stock crosswalk's near bar lies.
	TileIndex edge_bar_tile = INVALID_TILE; ///< The first tile where one did.
	uint64_t bar_gaps = 0;       ///< Ticks a front stood within 2 units of a line, its drawn gap to the crosswalk's near bar counted.
	int bar_gap_min = INT_MAX;   ///< Smallest such drawn gap, in hundredths of a unit.
	int bar_gap_max = INT_MIN;   ///< Largest.
	/** Smallest and largest of those gaps by lit tile, arm slot and whether the front stood on a piece lane, whose drive step is 1.41 units, not 1. */
	std::map<std::tuple<TileIndex, DiagDirection, bool>, std::pair<int, int>> arm_bar_gaps;
	/** Smallest and largest of those gaps and the ticks counted, by lit tile, arm slot, whether on the tile before and model, for `peeps_lights armgaps`. */
	std::map<std::tuple<TileIndex, DiagDirection, bool, EngineID>, std::tuple<int, int, uint64_t>> arm_model_bar_gaps;
	uint64_t edge_gaps = 0;      ///< Ticks a front held under red at J's own edge stood still, its drawn gap to the edge counted apart.
	int edge_gap_min = INT_MAX;  ///< Smallest such drawn gap, in hundredths of a unit.
	int edge_gap_max = INT_MIN;  ///< Largest.
	uint64_t unknown_in = 0;     ///< Ticks a front whose way out was not known was let in, read as a U-turn crossing every arm.
	uint64_t unknown_cross = 0;  ///< Those ticks another arm had a front waiting.
	uint64_t fresh_past = 0;     ///< Fronts heading in past their scene line as its light came on, left as never let in.
	uint64_t fresh_past_turning = 0; ///< Those with a rear part still turning back (LetInTurnUnderFreshLight).
	std::map<VehicleID, RoadLightGrantedPlan> granted_plans; ///< The move each front was last granted, until it drove it.
	uint64_t plan_breaks = 0;    ///< Fronts let in that drove another move through J or at its edge than the one granted.
	TileIndex plan_break_tile = INVALID_TILE; ///< The first light where one did.
	uint64_t plan_remaps = 0;    ///< Those whose road or light changed since the grant, which may plan again.
	uint64_t before_turns = 0;   ///< Ticks a part drove a turn back on the junction before a lit arm, from heading in by it.
	uint64_t before_waits = 0;   ///< Those whose front stood still there, which must not wait on that junction.
	TileIndex before_wait_tile = INVALID_TILE; ///< The first junction where one did.
	uint64_t before_meets = 0;   ///< Those while a vehicle on J was leaving by that arm into the turn.
	TileIndex before_meet_tile = INVALID_TILE; ///< The first junction where one did.
	uint64_t cross_fronts = 0;   ///< Ticks a front stood still on the road, not in a depot, measured for the two counts below.
	uint64_t cross_lit = 0;      ///< Ticks such a vehicle stood a part's point or tail over a drawn crosswalk of a lit junction or a zebra, not its own arm's.
	TileIndex cross_lit_tile = INVALID_TILE; ///< The first tile where one did.
	uint64_t cross_unlit = 0;    ///< The same over an unlit junction's crosswalk.
	TileIndex cross_unlit_tile = INVALID_TILE; ///< The first tile where one did.
	/** By drive-through stop tile and vehicle length, ticks a front loaded at a spot moved back for a crosswalk ahead (DriveThroughStopLine): all, with its front behind the line, with its tail off the stop. */
	std::map<std::pair<TileIndex, uint>, std::array<uint64_t, 3>> stop_loads;
	uint64_t backstops = 0;      ///< Vehicles that drove through a blocking one after ROAD_BLOCKED_BACKSTOP_TICKS, or into a lit tile after ROAD_LIGHT_BACKSTOP_TICKS.
	std::map<TileIndex, uint64_t> backstop_tiles; ///< Road backstops counted in backstops, by tile: the front's for a blocked one, the lit one for a light's.
	uint64_t backstop_before = 0; ///< Backstop asks that let a front onto the junction before J (RoadLightBackstopLetsInBefore), not in backstops.
	uint64_t removed = 0;        ///< Lights dropped because their tile or a tile beside it changed so it can hold none.
	ScaledTickCounter longest_wait = 0; ///< Longest a vehicle with room past the tile waited at a stop line.
	TileIndex longest_wait_tile = INVALID_TILE; ///< Where.
	uint64_t walks = 0;          ///< Walks that pressed at least one light.
	uint64_t presses = 0;        ///< Presses that reached their light.
	uint64_t dropped_presses = 0; ///< Presses past the horizon.
	uint64_t walk_turns = 0;     ///< Walk turns given.
	uint64_t walk_inside = 0;    ///< Ticks a lit tile held a vehicle during its walk turn.
	TileIndex walk_inside_tile = INVALID_TILE; ///< The first tile that did.
	uint64_t clear_giveups = 0;  ///< Walk turns skipped because the tile did not empty in time.
	TileIndex clear_giveup_tile = INVALID_TILE; ///< The first tile that skipped one.
	ScaledTickCounter longest_press_wait = 0; ///< Longest from a press to the walk turn serving it.
	ScaledTickCounter shortest_walk_gap = UINT64_MAX; ///< Shortest from a walk turn's end to the next one's start on the same tile.
	uint64_t tick_ns = 0;        ///< Time the light step took over all ticks.
	uint64_t awake_steps = 0;    ///< Lights the tick stepped, over all ticks.
	uint64_t walk_ns = 0;        ///< Time walks took to find and press their lights.
	uint64_t walk_calls = 0;     ///< Walks checked for lights.
	uint64_t zone_walk_ns = 0;   ///< Of walk_ns, the time walks to and from stops took, along their walk zones.
	uint64_t zone_walk_calls = 0; ///< Of walk_calls, walks to and from stops.
	uint64_t zone_traces = 0;    ///< Of those, walks whose zone held a lit tile, so their way was traced.
};
extern RoadLightStats _road_light_stats;

/** Lights the test console presses every so many ticks, by tile. Single player only and not saved, since it changes game state. */
extern std::map<TileIndex, ScaledTickCounter> _road_light_test_pressers;
/**
 * Lights the test console keeps dark until a front stands past a scene's line, then lights round it for so many ticks,
 * as their company, by tile. Single player only and not saved.
 */
struct RoadLightTestRelighter {
	ScaledTickCounter every;
	CompanyID company;
	ScaledTickCounter lit_at = 0;
};
extern std::map<TileIndex, RoadLightTestRelighter> _road_light_test_relighters;

bool IsRoadLightTile(TileIndex tile);
/** Marks a build trial for its lifetime (RoadLightBuildError, MakesLightFall, RoadBuildTrial), during which arms are built uncached. */
struct RoadLightTrialScope {
	RoadLightTrialScope();
	~RoadLightTrialScope();
	RoadLightTrialScope(const RoadLightTrialScope &) = delete;
	RoadLightTrialScope &operator=(const RoadLightTrialScope &) = delete;
};

/**
 * Why a build that writes @p tiles by @p change would turn a light near them off, else INVALID_STRING_ID: it makes the
 * change on the map, asks each light near that stood whether it still stands, and puts the tiles back. Every road
 * build calls it before building, as two lights must keep room for the longest vehicle between them (DESIGN.md Diagonal roads).
 */
StringID RoadLightBuildError(std::initializer_list<TileIndex> tiles, const std::function<void()> &change);
/** RoadLightBuildError over the tiles of an area; with @p falls_allowed a light the change turns off is let go, as removing road never keeps one lit, and only a stop it shortens refuses. */
StringID RoadLightBuildError(std::span<const TileIndex> tiles, const std::function<void()> &change, bool falls_allowed = false);
/** Units the longest vehicle of road or tram type @p rt that loads at a @p kind stop is long. */
int RoadTypeStopLength(RoadType rt, RoadStopType kind);
/** A drive-through stop run beside a lit arm: its tile beside the junction, its length, the longest vehicle it holds and the longest that loads there. */
struct StopRoom {
	TileIndex first; ///< The run's tile nearest the lit junction.
	int gap;         ///< Tiles of plain road or other stop runs between the lit arm's junction and the run.
	int tiles;       ///< Tiles in the run, in line and of one station and kind.
	int room;        ///< Units long the longest vehicle that loads on it whole, clear of a lit crosswalk, either way.
	int need;        ///< Units long the longest vehicle that can load there.
	int toward;      ///< The room heading toward the light, INT_MAX where its tail trails off the run harmlessly.
	int away;        ///< The room heading away from the light.
};
/** The rooms of the drive-through stop runs beside lit tile @p tile's arms or past plain road and other runs from them (DESIGN.md Diagonal roads). */
std::vector<StopRoom> LitStopRooms(TileIndex tile);
/** Units the longest vehicle of road or tram type @p rt needs between two lights' stop lines. */
int RoadTypeRoom(RoadType rt);
/** One line per arm and model in RoadLightStats::arm_model_bar_gaps: the arm's kind, its bar and gap, and the model's drawn gaps to the bar. */
std::vector<std::string> RoadLightArmGapLines();
/** Each scene arm of lit tile @p lit's line and its drive frames over the held stretch, for `peeps_lights frames`. */
std::vector<std::string> RoadLightArmFrameLines(TileIndex lit);
/** The rooms a light on @p tile would leave to each light along its arms, either way, for `peeps_lights room`. */
std::vector<std::string> RoadLightRoomLines(TileIndex tile);
void DropRoadLightArmsCache();
bool IsZebraRoadBits(TileIndex tile);
bool CanHaveRoadLights(TileIndex tile);
/**
 * The light whose stop line a vehicle meets: the lit tile, the arm of its light the line belongs to as the way into the
 * lit tile, and the way the vehicle really heads across the line.
 */
struct RoadLightStop {
	TileIndex lit;
	DiagDirection slot;
	DiagDirection heading;

	bool operator==(const RoadLightStop &) const = default;
};
std::optional<RoadLightStop> RoadLightStopAt(TileIndex tile, DiagDirection enterdir);
/** The junction tile a vehicle at @p stop drives into: the lit tile, or the tile of a two-tile box its arm meets. */
TileIndex RoadLightStopTile(const RoadLightStop &stop);
std::optional<RoadLightStop> RoadLightStopFor(const RoadVehicle *v, TileIndex tile, DiagDirection enterdir);
/**
 * The light a front moving on @p tile, heading out by @p exitdir, from point @p from, or from the tile before with none,
 * to @p to_x, @p to_y meets at the stop line it crosses there, that of a lit junction scene whose arm holds on @p tile.
 * A lane can meet the line right at the tile's edge, since a piece's crosswalk crosses that edge at 45 degrees.
 */
std::optional<RoadLightStop> SceneHoldLineCrossed(TileIndex tile, DiagDirection exitdir, const RoadVehicle *front, std::optional<std::pair<int, int>> from, int to_x, int to_y);
/**
 * Where a lit junction scene's arm stops its vehicles, before the crosswalk the arm takes on the tile across or would
 * take there (DESIGN.md Diagonal roads): on that hold tile, or on the tile before it where the line reaches past its far
 * end. The tiles from the line to the scene are the arm's held stretch.
 */
struct SceneHoldLine {
	RoadLightStop stop;            ///< The scene's lit tile and the way a vehicle drives into it from the hold tile.
	TileIndex hold;                ///< The tile beside the lit tile the arm holds on.
	DiagDirection far_edge;        ///< The hold tile's edge its vehicles drive in by.
	bool piece;                    ///< Whether the hold tile carries a lone piece rather than a straight.
	TileIndex before;              ///< The tile before the hold tile, where the line lies when it reaches past it, else INVALID_TILE.
	DiagDirection before_far_edge; ///< The before tile's edge its vehicles drive in by.
	bool before_piece;             ///< Whether the before tile carries a lone piece.
	int bar;                       ///< Hundredths of a unit from the lit tile's edge along the road to the crosswalk's near bar.
	int line;                      ///< Hundredths of a unit from the lit tile's edge to the farthest any model that can drive the arm stops (MakeSceneHoldLine).
	uint64_t turned;               ///< Bit n set where a front n half units from the lit tile's edge faces off the road drawn under it, or past the hold tile with no tile before, 0 unread (SceneTurnedUnits).
	int hold_end;                  ///< Hundredths of a unit from the lit tile's edge to the hold tile's farthest point in the lane that ends nearest, a piece lane leaving off its chord's end.
	int hold_far;                  ///< The same in the lane that ends farthest, so a line past it lies wholly on the tile before.
	int gap;                       ///< Hundredths of a unit every front stands short of the bar past its drawn reach, the same for every model (SceneLineGap).

	bool operator==(const SceneHoldLine &) const = default;
};
/** Hundredths of a unit from @p line's lit tile edge to where @p front's point stops: the bar, its own drawn reach and a margin. */
int SceneLineFor(const SceneHoldLine &line, const RoadVehicle *front);
int SceneLineFor(const SceneHoldLine &line, EngineID engine);
/**
 * Hundredths of a unit from drive-through stop @p tile's edge @p heading back to where front @p front's point stops short
 * of the crosswalk the tile beyond draws at that edge, lit or not (DESIGN.md Diagonal roads), else std::nullopt.
 */
std::optional<int> DriveThroughStopLine(const RoadVehicle *front, TileIndex tile, DiagDirection heading);
std::optional<int> DriveThroughStopLine(EngineID engine, TileIndex tile, DiagDirection heading);
/** Hundredths of a unit from a straight tile's edge @p edge back to its point @p x, @p y. */
int UnitsToTileEdge(DiagDirection edge, int x, int y);
/** Hundredths of a unit from @p x, @p y on road tile @p tile to its edge @p edge, along the chord on a piece there, as a crosswalk line is measured. */
int UnitsToRoadEdge(TileIndex tile, DiagDirection edge, int x, int y);
/** The stop line of the lit junction scene whose held stretch @p tile lies on, its road leading on to it by @p exitdir. */
std::optional<SceneHoldLine> SceneHoldLineOn(TileIndex tile, DiagDirection exitdir);
/** The stop line on @p tile, heading out by @p exitdir, of a lit junction scene showing it red, std::nullopt for none. */
std::optional<SceneHoldLine> RedSceneHoldLineOn(TileIndex tile, DiagDirection exitdir, const RoadVehicle *front);
/** Whether the point @p x, @p y on @p tile of @p line's held stretch lies past @p front's line, toward the crosswalk and the junction. */
bool PointPastSceneHoldLine(const SceneHoldLine &line, const RoadVehicle *front, TileIndex tile, int x, int y);
bool PointPastSceneHoldLine(const SceneHoldLine &line, EngineID engine, TileIndex tile, int x, int y);
/**
 * Whether front @p v, turning round at the far edge of its tile on @p line's held stretch, fits whole between the turn
 * and the vehicles heading in to the line, so none of it is left standing across the lane out (DESIGN.md Diagonal roads).
 */
bool SceneTurnFits(const RoadVehicle *v, const SceneHoldLine &line);
/**
 * Lets in front @p v turning round on a hold tile of light @p lit as the light comes on, where the rest of its turn or
 * its way back comes past the line: it finishes the turn it began unlit, entered like any let in. Returns whether it
 * let it in (DESIGN.md Diagonal roads).
 */
bool LetInTurnUnderFreshLight(RoadVehicle *v, TileIndex lit);
/** The way a front on @p tile of @p line's held stretch faces along the road drawn there, heading in. */
Direction SceneLineLaneFacing(const SceneHoldLine &line, TileIndex tile);
/** Whether front @p front let past a scene line keeps that leave entering @p tile heading out by @p exitdir: the hold tile of its line on the tile before. */
bool SceneLineLetInCarriesOn(TileIndex tile, DiagDirection exitdir, const RoadVehicle *front);
/** Reads each road vehicle model's drawn front reach from its set's peeps_reach badge, once the NewGRFs are loaded. */
void BuildRoadVehFrontReaches();
void BuildRoadTypeRooms();
bool RoadLightRedAt(const RoadVehicle *v, TileIndex tile, DiagDirection enterdir);
/** A light's answer to a front asking at its line (RoadLightLetsIn). */
struct RoadLightAnswer {
	bool lets_in = false;
	/** Its known way out is held by a full bay stop or yard, which the backstop never lets it into, so it holds no queue behind it (DESIGN.md Diagonal roads). */
	bool awaits_bay = false;
};
RoadLightAnswer RoadLightLetsIn(const RoadVehicle *v, const RoadLightStop &stop, TileIndex entered, Trackdir trackdir);
/** Whether the backstop lets front @p v in at @p stop after its long wait: in its phase, room or none, never across a move inside J, never into the full bay its ask found (@p awaits_bay). */
bool RoadLightBackstopLetsIn(const RoadVehicle *v, const RoadLightStop &stop, TileIndex entered, Trackdir trackdir, bool awaits_bay);
void OnRoadLightEntered(RoadVehicle *v, TileIndex tile, DiagDirection enterdir);
/**
 * Checks, for the test console, front @p v stepping from @p from to @p to heading @p heading on @p dir against the move
 * its light granted it: a turn back where it was let through or the reverse, or another arm out (planbreak).
 */
void CountGrantedPlanStep(const RoadVehicle *v, TileIndex from, TileIndex to, DiagDirection heading, Trackdir dir);
/** Forgets the box slot front @p front was let in by once no part of it, the front moving onto @p front_to, is on a lit box, as after a turn back short of it. */
void ForgetRoadVehBoxSlotOffBox(RoadVehicle *front, TileIndex front_to);
/** Forgets the slot a two-tile box let front of @p v in by once its last part @p v leaves the box, from @p from to @p to. */
void OnRoadVehiclePartLeft(RoadVehicle *v, TileIndex from, TileIndex to);
ScaledTickCounter RoadLightWaited(TileIndex tile, DiagDirection enterdir);
/**
 * The stop line at the edge of the lit tile past @p tile, a junction no vehicle may wait on, for a front @p v driving it
 * on @p trackdir: it waits before the tile, and once on it counts as inside the lit tile (DESIGN.md Diagonal roads).
 */
std::optional<RoadLightStop> RoadLightStopBefore(const RoadVehicle *v, TileIndex tile, Trackdir trackdir);
/** Whether the light at @p stop lets front @p v onto the tile before it (RoadLightStopBefore), by its own rules. */
RoadLightAnswer RoadLightLetsInBefore(const RoadVehicle *v, const RoadLightStop &stop);
/** Whether the backstop lets front @p v onto the junction before J's arm at @p stop, as RoadLightBackstopLetsIn. */
bool RoadLightBackstopLetsInBefore(const RoadVehicle *v, const RoadLightStop &stop, bool awaits_bay);
/** Whether front @p v stands on the tile before @p stop's arm (RoadLightStopBefore), where its grant holds through J. */
bool OnRoadLightTileBefore(const RoadVehicle *v, const RoadLightStop &stop);
/**
 * Whether the light on @p tile holds a vehicle heading @p enterdir at its stop line, by its phase or hold. Reads the light
 * without waking or stepping it, so a vehicle that brakes from afar changes no light state (DESIGN.md Braking feel).
 */
bool RoadLightShowsRed(TileIndex tile, DiagDirection enterdir);
bool RoadLightVehicleHeadsIntoBay(TileIndex bay);
void PressRoadLight(TileIndex tile, ScaledTickCounter at);
void OnTick_RoadLights();
/** The road ground set of the old centre's cobbles, after paved and grass (ROAD_GROUNDS in road_cmd.cpp). */
static constexpr uint COBBLES_GROUND_SET = 2;
void DrawRoadLightGround(const TileInfo *ti, uint ground_set);
RoadBits DrawRoadLights(const TileInfo *ti, RoadBits truck_signs);
void DrawRoadLightHeldPosts(const TileInfo *ti);
bool RoadDetailGivesWayToPost(TileIndex tile, int x, int y);
RoadBits OldCentreTruckSignArms(TileIndex tile, bool cobbled, RoadBits arms);
/** The no-trucks sign arms of lit junction scene tile @p scene, as its own drawing reads them, for a post another tile stands for it. */
RoadBits SceneTruckSignArms(TileIndex scene);
/** The trackdirs a road vehicle drives on @p tile from @p side, as GetTileTrackStatus gives them, with its road works done. */
TrackdirBits RoadTrackdirsThroughWorks(TileIndex tile, DiagDirection side);
void DrawOldCentreTruckSigns(const TileInfo *ti, RoadBits truck_signs, const RoadStraightBends &diagonal);
void AddRoadLightTileDesc(TileIndex tile, TileDesc &td);
void ChangeRoadLightOwner(Owner old_owner, Owner new_owner);
void ClearRoadLights();
void RebuildRoadLightIndex();
DiagDirection RoadLightMapBoxSide(TileIndex key);
void RoadLightNeighboursChanged(TileIndex tile, bool road_changed);

/** The tile beside @p tile toward @p dir, or INVALID_TILE past the map's playable edge. */
TileIndex TileBeside(TileIndex tile, DiagDirection dir);
/** The trackdir a road vehicle part drives on a plain road or drive-through stop tile, if it drives one. */
std::optional<Trackdir> PartTrackdir(const RoadVehicle *u);
/** The edge a vehicle on @p td came in by. A turn back on the tile counts as coming in and leaving by its leaving edge. */
DiagDirection TrackdirEntryArm(Trackdir td);
/** Whether front @p v plans to turn back at the far edge of @p tile: its owner asked for one it can drive there, or one is cached there. */
bool PlansSceneTurn(const RoadVehicle *v, TileIndex tile);
/**
 * Whether the road beside lit tile @p tile by @p way is a tram stub: track ending within 2 tiles of it, facing the lit
 * tile, so a tram loops there across both lanes and the arm's stop line (DESIGN.md Diagonal roads).
 */
bool IsTramStubBeside(TileIndex tile, DiagDirection way);
/**
 * Whether a tram other than front @p v turns back on @p tile into the lane @p v would leave it by heading @p exitdir, or
 * is bound for @p tile as the tram stub beside the lit tile @p exitdir leads to.
 */
bool TramTurnsIntoLane(const RoadVehicle *v, TileIndex tile, DiagDirection exitdir);
/** The way a road continues out of @p tile, a plain road or drive-through stop, entered heading @p dir, if it has exactly one. */
std::optional<DiagDirection> SingleWayOn(TileIndex tile, DiagDirection dir);

/* Junction crosswalks, drawn in road_cmd.cpp. */
RoadBits JunctionCrosswalkArms(TileIndex tile);
/** The arms of @p tile's crosswalks round a junction on a diagonal by its layout alone, whatever its ground. */
RoadBits LayoutPieceCrosswalkArms(TileIndex tile);
DiagDirection BentStraightCrosswalkArm(TileIndex tile);
bool HoldsBentStraightCrosswalk(TileIndex tile, DiagDirection arm);
/** The crosswalk or zebra past the bend on arm @p arm of a bent plain straight, on ground set @p set: paved, grass or cobbles. */
SpriteID BentStraightCrosswalkSprite(DiagDirection arm, uint set);
RoadBits DrawnCrosswalkArms(TileIndex tile);
/** Of DrawnCrosswalkArms, the arms whose crosswalk belongs to @p tile's own junction, not to a junction beside it. */
RoadBits DrawnJunctionCrosswalkArms(TileIndex tile);
void AddJunctionsLeadingTo(TileIndex tile, std::vector<TileIndex> &junctions);
bool CrosswalkEdgeMeets(TileIndex tile, DiagDirection side);

/** A strip of a tile's ground a crosswalk's bars cover, along its road from a point on it, for where a sign may stand. */
struct CrosswalkBand {
	float x; ///< The point the strip is measured from, in the tile's units, off the tile for a spill.
	float y;
	float dx; ///< The unit way along the road.
	float dy;
	float start; ///< The strip's start and end along the road from the point.
	float end;
	float half_across; ///< How far either side of the road's middle line the strip reaches, the walk's step off the kerb included.

	/** Whether the strip covers the ground point @p px, @p py. */
	bool Covers(float px, float py) const
	{
		const float rx = px - this->x;
		const float ry = py - this->y;
		const float along = rx * this->dx + ry * this->dy;
		const float across = rx * this->dy - ry * this->dx;
		return along >= this->start && along <= this->end && std::abs(across) <= this->half_across;
	}
};
std::vector<CrosswalkBand> CrosswalkBandsOn(TileIndex tile);

void PressRoadLightsAlongWalk(TileIndex from, TileIndex to, bool x_first, uint ticks_per_tile);
void ZoneWalkLitCrossings(const WalkZone &zone, TileIndex distant, bool to_stop, std::vector<std::pair<TileIndex, uint>> &crossings);
void PressRoadLightsAlongZoneWalk(const WalkZone &zone, TileIndex distant, bool to_stop, uint ticks_per_tile);

/**
 * Presses every lit tile a walk crosses at the tick the walker gets there, the walk running along x then y, or y then x.
 * With no lights on the map this is the only cost a walk has.
 * @param from Where the walk starts, now.
 * @param to Where it ends.
 * @param x_first Whether it runs along x first.
 * @param ticks_per_tile Walking pace.
 */
inline void PressRoadLightsOnWalk(TileIndex from, TileIndex to, bool x_first, uint ticks_per_tile)
{
	if (_road_lights.empty()) return;
	PressRoadLightsAlongWalk(from, to, x_first, ticks_per_tile);
}

/**
 * Presses every lit tile a walk between a stop and a place its walk zone reaches crosses, at the tick the walker gets there.
 * @param zone The stop's walk zone.
 * @param distant The tile of the place the walk starts or ends at.
 * @param to_stop Whether the walk runs to the stop.
 * @param ticks_per_tile Walking pace.
 */
inline void PressRoadLightsOnZoneWalk(const WalkZone &zone, TileIndex distant, bool to_stop, uint ticks_per_tile)
{
	if (_road_lights.empty()) return;
	PressRoadLightsAlongZoneWalk(zone, distant, to_stop, ticks_per_tile);
}

/** What YAPF adds for a lit junction, its mean wait: 2 to 14 ticks in tools/roadlights/, 33 behind a stop queue, where a town bus drives a tile in 32. */
static constexpr int ROAD_LIGHT_PENALTY = YAPF_TILE_LENGTH / 2;
/** What YAPF adds for a zebra, which stops vehicles only for walk turns. */
static constexpr int ROAD_ZEBRA_PENALTY = YAPF_TILE_LENGTH / 8;

int RoadLightPenalty(TileIndex tile);

#endif /* ROAD_LIGHT_H */
