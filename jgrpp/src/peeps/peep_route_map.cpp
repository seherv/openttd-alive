/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_route_map.cpp The pointer, route and goal the map shows for each open person window (docs/ui/people-follow.md). The marks are laid out on the
 * main thread before the viewports draw, which can happen on other threads.
 */

#include "../stdafx.h"
#include "peep_route_map.h"
#include "peep_line.h"
#include "peep_line_gui.h"
#include "peep_route.h"
#include "../blitter/factory.hpp"
#include "../company_base.h"
#include "../company_func.h"
#include "../gfx_func.h"
#include "../landscape.h"
#include "../palette_func.h"
#include "../station_base.h"
#include "../vehicle_base.h"
#include "../viewport_func.h"
#include "../zoom_func.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iterator>
#include <tuple>

#include "../safeguards.h"

/* Sizes in pixels at normal interface size. */
static constexpr int RIDE_WIDTH = 3;
static constexpr int RIDE_EDGE_WIDTH = 5;
static constexpr int WALK_DOT_GAP = 6;
static constexpr int WALK_DOT_WIDTH = 3;
static constexpr int WALK_DOT_HEIGHT = 2;
static constexpr int STOP_SIZE = 4;
static constexpr int STOP_END_SIZE = 7;
static constexpr int GOAL_WIDTH = 2;
static constexpr int POINTER_HALF_WIDTH = 7;
static constexpr int POINTER_HEIGHT = 13;

static int GoalEdgeWidth()
{
	return ScaleGUITrad(GOAL_WIDTH) + ScaleGUITrad(1) * 2;
}

/** How far the pointer's tip stays over the ground the person stands on, in pixels at normal zoom, clear of a figure and of most vehicles. */
static constexpr int POINTER_LIFT = 14;
/** The end of a ride's done part follows the vehicle in steps this many world units long, so a long line is not drawn again every tick. */
static constexpr int JOINT_STEP = TILE_SIZE / 2;

/** A place on the map in the viewports' own coordinates, at full zoom. */
struct MapPoint {
	int x;
	int y;

	auto operator<=>(const MapPoint &) const = default;
};

/** A straight part of a ride. */
struct RideSegment {
	MapPoint from;
	MapPoint to;
	PixelColour colour;

	auto Key() const { return std::tuple{this->from, this->to, this->colour.p}; }
	bool operator<(const RideSegment &other) const { return this->Key() < other.Key(); }
	bool operator==(const RideSegment &other) const { return this->Key() == other.Key(); }
};

/** A straight part of a walk. */
struct WalkSegment {
	MapPoint from;
	MapPoint to;
	int to_end; ///< The walk's length left after it, so its dots keep their places as the walker covers the way before them.

	auto operator<=>(const WalkSegment &) const = default;
};

struct StopMark {
	MapPoint at;
	bool end; ///< The person boards or gets off here.

	auto operator<=>(const StopMark &) const = default;
};

/** The ground corners of the tile a trip ends on. */
struct GoalMark {
	std::array<MapPoint, 4> corners;

	auto operator<=>(const GoalMark &) const = default;
};

/** Every mark on the map, each list sorted with no repeats. */
struct PeepRouteMarks {
	std::vector<RideSegment> rides;
	std::vector<WalkSegment> walks;
	std::vector<StopMark> stops;
	std::vector<GoalMark> goals;
	std::vector<MapPoint> pointers;
};

static PeepRouteMarks _peep_marks;
static std::vector<const Viewport *> _peep_pictures;

/** A walk's way over the ground, kept a moment since a place walk is searched for. */
struct TracedWay {
	WalkerWay way;
	std::vector<MapPoint> path;
	std::vector<WalkerSpot> spots;
	std::chrono::steady_clock::time_point traced;
	bool used = true;
};

static std::vector<TracedWay> _traced_ways;
static constexpr std::chrono::seconds TRACED_WAY_KEPT{2};

static MapPoint PointAt(int x, int y, int z)
{
	const Point pt = RemapCoords(x, y, z);
	return {pt.x, pt.y};
}

static MapPoint GroundAt(int x, int y)
{
	/* A plane with someone aboard can fly past the map's edge. */
	return PointAt(x, y, GetSlopePixelZOutsideMap(x, y));
}

static MapPoint TileCentre(TileIndex tile)
{
	return GroundAt(TileX(tile) * TILE_SIZE + TILE_SIZE / 2, TileY(tile) * TILE_SIZE + TILE_SIZE / 2);
}

static const TracedWay &TraceWay(const WalkerWay &way)
{
	const auto now = std::chrono::steady_clock::now();
	auto found = std::ranges::find(_traced_ways, way, &TracedWay::way);
	if (found != _traced_ways.end() && now - found->traced < TRACED_WAY_KEPT) {
		found->used = true;
		return *found;
	}
	if (found == _traced_ways.end()) found = _traced_ways.insert(found, TracedWay{way, {}, {}, now});
	found->spots = TraceWalkerWay(way);
	found->path.clear();
	for (const WalkerSpot &spot : found->spots) found->path.push_back(PointAt(spot.x, spot.y, spot.z));
	found->traced = now;
	found->used = true;
	return *found;
}

static int LengthOf(MapPoint a, MapPoint b)
{
	return static_cast<int>(std::lround(std::hypot(b.x - a.x, b.y - a.y)));
}

/** Add the walk of @p step, only what is left of it from @p walker on when that is set. */
static void AddWalk(PeepRouteMarks &marks, const PeepStep &step, const std::optional<WalkerSpot> &walker)
{
	if (step.from == INVALID_TILE || step.to == INVALID_TILE) return;
	/* A zone walk is traced by the stop's end last whichever way it goes. */
	const bool away_from_stop = step.stop != StationID::Invalid() && !step.to_stop;
	const WalkerWay way{away_from_stop ? step.to : step.from, away_from_stop ? step.from : step.to, step.stop, static_cast<uint8_t>(step.tiles), step.to_stop};
	const TracedWay &traced = TraceWay(way);
	if (traced.path.size() < 2) return;
	size_t first = 0;
	if (walker.has_value()) {
		const auto distance = [&walker](const WalkerSpot &spot) { return std::abs(spot.x - walker->x) + std::abs(spot.y - walker->y); };
		first = std::ranges::min_element(traced.spots, {}, distance) - traced.spots.begin();
	}
	int to_end = 0;
	for (size_t i = traced.path.size() - 1; i > first; i--) {
		const WalkSegment segment{traced.path[i - 1], traced.path[i], to_end};
		marks.walks.push_back(segment);
		to_end += LengthOf(segment.from, segment.to);
	}
}

static Colours RideColour(const PeepStep &step)
{
	if (const Line *line = Line::GetIfValid(step.line); line != nullptr) return LineColour(*line);
	const Vehicle *v = Vehicle::GetIfValid(step.vehicle);
	return v != nullptr && Company::IsValidID(v->owner) ? _company_colours[v->owner] : Colours::Grey;
}

/** Add the ride of @p step, dark up to the vehicle at @p vehicle when the person is aboard. */
static void AddRide(PeepRouteMarks &marks, const PeepStep &step, const std::optional<WalkerSpot> &vehicle)
{
	std::vector<MapPoint> path;
	for (const StationID id : step.stops) {
		const Station *st = Station::GetIfValid(id);
		if (st == nullptr) continue;
		path.push_back(TileCentre(st->xy));
		marks.stops.push_back({path.back(), id == step.stops.front() || id == step.stops.back()});
	}
	size_t passed = 0;
	if (step.stops.empty() && !vehicle.has_value() && step.from != INVALID_TILE) path.push_back(TileCentre(step.from));
	if (step.stops.empty() && step.to != INVALID_TILE) path.push_back(TileCentre(step.to));
	if (path.empty()) return;
	if (vehicle.has_value()) {
		const auto stepped = [](int at) { return at / JOINT_STEP * JOINT_STEP + JOINT_STEP / 2; };
		const MapPoint joint = GroundAt(stepped(vehicle->x), stepped(vehicle->y));
		passed = step.stops.empty() ? 0 : std::min(step.passed + 1, path.size());
		path.insert(path.begin() + passed, joint);
	}
	const Colours colour = RideColour(step);
	for (size_t i = 1; i < path.size(); i++) {
		const bool done = i <= passed;
		marks.rides.push_back({path[i - 1], path[i], done ? GetColourGradient(colour, Shade::Darkest) : LinePixelColour(colour)});
	}
}

static void AddGoal(PeepRouteMarks &marks, TileIndex tile)
{
	const int x = TileX(tile) * TILE_SIZE;
	const int y = TileY(tile) * TILE_SIZE;
	static constexpr int FAR = TILE_SIZE - 1;
	marks.goals.push_back({{GroundAt(x, y), GroundAt(x + FAR, y), GroundAt(x + FAR, y + FAR), GroundAt(x, y + FAR)}});
}

template <class T>
static void SortUnique(std::vector<T> &list)
{
	std::ranges::sort(list, std::less{});
	const auto repeats = std::ranges::unique(list);
	list.erase(repeats.begin(), repeats.end());
}

static PeepRouteMarks BuildMarks(const std::vector<PeepRouteView> &views)
{
	PeepRouteMarks marks;
	for (const PeepRouteView &view : views) {
		if (view.spot.has_value()) {
			MapPoint tip = PointAt(view.spot->x, view.spot->y, view.spot->z);
			tip.y -= POINTER_LIFT * ScaleByZoom(1, ZoomLevel::Normal);
			marks.pointers.push_back(tip);
		}
		if (!view.route) continue;
		const PeepTripPlan &plan = *view.plan;
		for (size_t i = 0; i < plan.steps.size(); i++) {
			const bool now = plan.underway && i == 0;
			const PeepStep &step = plan.steps[i];
			if (step.ride) {
				AddRide(marks, step, now && step.vehicle != VehicleID::Invalid() ? view.spot : std::nullopt);
			} else {
				AddWalk(marks, step, now ? view.spot : std::nullopt);
			}
		}
		if (plan.goal != INVALID_TILE) AddGoal(marks, plan.goal);
	}
	SortUnique(marks.rides);
	SortUnique(marks.walks);
	SortUnique(marks.stops);
	SortUnique(marks.goals);
	SortUnique(marks.pointers);
	return marks;
}

static void MarkDirty(const RideSegment &segment)
{
	MarkViewportLineDirty(Point{segment.from.x, segment.from.y}, Point{segment.to.x, segment.to.y}, ScaleGUITrad(RIDE_EDGE_WIDTH));
}

static void MarkDirty(const WalkSegment &segment)
{
	MarkViewportLineDirty(Point{segment.from.x, segment.from.y}, Point{segment.to.x, segment.to.y}, ScaleGUITrad(WALK_DOT_WIDTH + 2));
}

static void MarkDirty(const StopMark &stop)
{
	MarkViewportLineDirty(Point{stop.at.x, stop.at.y}, Point{stop.at.x, stop.at.y}, ScaleGUITrad(STOP_END_SIZE + 2));
}

static void MarkDirty(const GoalMark &goal)
{
	for (size_t i = 0; i < goal.corners.size(); i++) {
		const MapPoint &from = goal.corners[i];
		const MapPoint &to = goal.corners[(i + 1) % goal.corners.size()];
		MarkViewportLineDirty(Point{from.x, from.y}, Point{to.x, to.y}, GoalEdgeWidth());
	}
}

static void MarkDirty(const MapPoint &pointer)
{
	MarkViewportLineDirty(Point{pointer.x, pointer.y}, Point{pointer.x, pointer.y}, ScaleGUITrad(POINTER_HEIGHT * 2 + 2));
}

template <class T>
static void MarkChanges(const std::vector<T> &before, const std::vector<T> &after)
{
	std::vector<T> changed;
	std::ranges::set_symmetric_difference(before, after, std::back_inserter(changed), std::less{});
	for (const T &mark : changed) MarkDirty(mark);
}

void ClearPeepRoutes()
{
	_peep_marks = {};
	_peep_pictures.clear();
	_traced_ways.clear();
}

void ViewportPreparePeepRoutes()
{
	const std::vector<PeepRouteView> views = OpenPeepRouteViews();
	_peep_pictures.clear();
	for (const PeepRouteView &view : views) _peep_pictures.push_back(view.picture);
	for (TracedWay &traced : _traced_ways) traced.used = false;
	PeepRouteMarks marks = BuildMarks(views);
	std::erase_if(_traced_ways, [](const TracedWay &traced) { return !traced.used; });
	MarkChanges(_peep_marks.rides, marks.rides);
	MarkChanges(_peep_marks.walks, marks.walks);
	MarkChanges(_peep_marks.stops, marks.stops);
	MarkChanges(_peep_marks.goals, marks.goals);
	MarkChanges(_peep_marks.pointers, marks.pointers);
	_peep_marks = std::move(marks);
}

/** Draws the marks in one piece of a viewport, by coordinates on the screen. */
class MarkPainter {
	Blitter *const blitter = BlitterFactory::GetCurrentBlitter();
	const ZoomLevel zoom;
	const DrawPixelInfo *const dpi;

	Point Screen(MapPoint at) const { return {UnScaleByZoom(at.x, this->zoom), UnScaleByZoom(at.y, this->zoom)}; }

	bool Shows(Point a, Point b, int reach) const
	{
		if (std::max(a.x, b.x) < this->dpi->left - reach || std::min(a.x, b.x) > this->dpi->left + this->dpi->width + reach) return false;
		return std::max(a.y, b.y) >= this->dpi->top - reach && std::min(a.y, b.y) <= this->dpi->top + this->dpi->height + reach;
	}

	void Fill(int left, int top, int right, int bottom, PixelColour colour) const
	{
		left = std::max(left - this->dpi->left, 0);
		top = std::max(top - this->dpi->top, 0);
		right = std::min(right - this->dpi->left, this->dpi->width - 1);
		bottom = std::min(bottom - this->dpi->top, this->dpi->height - 1);
		if (left > right || top > bottom) return;
		this->blitter->DrawRect(this->blitter->MoveTo(this->dpi->dst_ptr, left, top), right - left + 1, bottom - top + 1, colour);
	}

	void FillRound(Point at, int half_width, int half_height, PixelColour colour) const
	{
		this->Fill(at.x - half_width, at.y - half_height, at.x + half_width, at.y + half_height, colour);
	}

	void Line(MapPoint from, MapPoint to, PixelColour colour, int width) const
	{
		const Point a = this->Screen(from);
		const Point b = this->Screen(to);
		if (this->Shows(a, b, width)) GfxDrawLine(this->blitter, this->dpi, a.x, a.y, b.x, b.y, colour, width);
	}

	void Walk(const WalkSegment &segment) const
	{
		const int edge = ScaleGUITrad(1);
		const int half_width = ScaleGUITrad(WALK_DOT_WIDTH) / 2;
		const int half_height = ScaleGUITrad(WALK_DOT_HEIGHT) / 2;
		if (!this->Shows(this->Screen(segment.from), this->Screen(segment.to), half_width + edge)) return;
		const int length = LengthOf(segment.from, segment.to);
		if (length == 0) return;
		const int gap = ScaleByZoom(ScaleGUITrad(WALK_DOT_GAP), this->zoom);
		const int first = (segment.to_end + gap - 1) / gap * gap;
		for (int at = first - segment.to_end; at < length; at += gap) {
			const auto along = [at, length](int from, int to) { return to + static_cast<int>(static_cast<int64_t>(from - to) * at / length); };
			const Point dot = this->Screen({along(segment.from.x, segment.to.x), along(segment.from.y, segment.to.y)});
			this->FillRound(dot, half_width + edge, half_height + edge, PC_BLACK);
			this->FillRound(dot, half_width, half_height, PC_WHITE);
		}
	}

	void Goal(const GoalMark &goal, PixelColour colour, int width) const
	{
		for (size_t i = 0; i < goal.corners.size(); i++) this->Line(goal.corners[i], goal.corners[(i + 1) % goal.corners.size()], colour, width);
	}

	void Pointer(MapPoint tip) const
	{
		const Point at = this->Screen(tip);
		const int height = ScaleGUITrad(POINTER_HEIGHT);
		if (!this->Shows({at.x, at.y - height}, at, height)) return;
		const int edge = ScaleGUITrad(1) + 1;
		const int half_width = ScaleGUITrad(POINTER_HALF_WIDTH);
		for (int row = 0; row < height; row++) {
			const int half = row * half_width / height;
			const int y = at.y - row;
			this->Fill(at.x - half, y, at.x + half, y, PC_BLACK);
			/* The slanted edge needs more than its own width sideways to look as thick as the top one. */
			const int inner = half - edge - edge / 2;
			if (inner >= 0 && row < height - edge) this->Fill(at.x - inner, y, at.x + inner, y, PC_ORANGE);
		}
	}

public:
	MarkPainter(ZoomLevel zoom, const DrawPixelInfo *dpi) : zoom(zoom), dpi(dpi) {}

	void DrawRoutes(const PeepRouteMarks &marks) const
	{
		for (const RideSegment &ride : marks.rides) this->Line(ride.from, ride.to, PC_BLACK, ScaleGUITrad(RIDE_EDGE_WIDTH));
		for (const RideSegment &ride : marks.rides) this->Line(ride.from, ride.to, ride.colour, ScaleGUITrad(RIDE_WIDTH));
		for (const WalkSegment &walk : marks.walks) this->Walk(walk);
		for (const GoalMark &goal : marks.goals) this->Goal(goal, PC_BLACK, GoalEdgeWidth());
		for (const GoalMark &goal : marks.goals) this->Goal(goal, PC_ORANGE, ScaleGUITrad(GOAL_WIDTH));
		for (const StopMark &stop : marks.stops) {
			const int half = ScaleGUITrad(stop.end ? STOP_END_SIZE : STOP_SIZE) / 2;
			const Point at = this->Screen(stop.at);
			this->FillRound(at, half + ScaleGUITrad(1), half + ScaleGUITrad(1), PC_BLACK);
			this->FillRound(at, half, half, PC_WHITE);
		}
	}

	void DrawPointers(const PeepRouteMarks &marks) const
	{
		for (const MapPoint &pointer : marks.pointers) this->Pointer(pointer);
	}
};

void ViewportDrawPeepRoutes(const Viewport *vp, const DrawPixelInfo *dpi)
{
	if (_peep_pictures.empty()) return;
	const bool picture = std::ranges::find(_peep_pictures, vp) != _peep_pictures.end();
	const MarkPainter painter(vp->zoom, dpi);
	if (!picture) painter.DrawRoutes(_peep_marks);
	painter.DrawPointers(_peep_marks);
}
