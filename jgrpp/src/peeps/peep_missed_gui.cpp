/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_missed_gui.cpp The missed rides layer, the map marks of what the Problems window lists (REDESIGN.md Where rides are missed). */

#include "../stdafx.h"
#include "peep_missed_gui.h"
#include "peep_gui.h"
#include "peep_line.h"
#include "peep_line_gui.h"
#include "peep_line_name.h"
#include "peep_problems.h"
#include "../gfx_func.h"
#include "../landscape.h"
#include "../openttd.h"
#include "../palette_func.h"
#include "../station_base.h"
#include "../station_map.h"
#include "../strings_func.h"
#include "../town.h"
#include "../transparency.h"
#include "../viewport_func.h"
#include "../water_map.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../zoom_func.h"
#include "../company_func.h"
#include "../core/geometry_func.hpp"
#include "../table/strings.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "../safeguards.h"

/** Rides a mark needs for its middle and thickest weight. */
static constexpr uint32_t MIDDLE_WEIGHT_RIDES = 8;
static constexpr uint32_t THICK_WEIGHT_RIDES = 40;
/** Changed marks past which a refresh repaints the whole screen, since each one walks every window. */
static constexpr size_t WHOLE_SCREEN_CHANGES = 200;
/** Pixels an arc draws past its bounds on screen, its width, edge and end square, and a block or diamond its edge. */
static constexpr int ARC_REACH = 8;
static constexpr int EDGE_REACH = 3;
/** Lines a tooltip names at each stop. */
static constexpr size_t TOOLTIP_LINES = 3;
/** How far an arc bows to the right of travel, as a share of its length, so a pair's two ways part. */
static constexpr double ARC_BOW = 0.16;
/** An arc's half width in pixels at its start by weight, and at its tip, so the way a ride wanted to go reads without an arrow. */
static constexpr std::array<double, 3> ARC_START_HALF = {1.5, 2.5, 3.5};
static constexpr double ARC_TIP_HALF = 0.5;
/** Pixels between samples along an arc, and the most samples, so a long arc stays smooth. */
static constexpr int ARC_SAMPLE_STEP = 6;
static constexpr int ARC_MAX_SAMPLES = 64;
/** A one-place diamond's half width in pixels at normal zoom by weight. It lies on the ground, so it scales with zoom. */
static constexpr std::array<int, 3> SPOT_HALF_WIDTH = {20, 26, 32};

static std::vector<PeepMissMark> _misses;
static std::vector<MissedLayerMark> _arcs;
static std::vector<MissedLayerMark> _spots;
static std::vector<MissedLayerBlock> _blocks;
/** Trips missed in each of #_blocks by #BlockKey, in 256ths, so a tile's edge test is a hash lookup. */
static std::unordered_map<uint64_t, uint64_t> _block_parts;
static StationID _hover_stop = StationID::Invalid();
/** Set by the console for screenshots, so the mouse leaves the hover alone. */
static bool _hover_forced = false;

/** The world pixel a mark meets @p place at: a stop's sign tile, or the middle of a block, on the ground. */
static std::optional<Point> PlacePoint(PeepMissPlace place)
{
	if (place.IsNowhere()) return std::nullopt;
	int x;
	int y;
	if (place.IsStop()) {
		const Station *st = Station::GetIfValid(place.GetStop());
		if (st == nullptr) return std::nullopt;
		x = TileX(st->xy) * TILE_SIZE + TILE_SIZE / 2;
		y = TileY(st->xy) * TILE_SIZE + TILE_SIZE / 2;
	} else {
		const TileIndex north = place.GetBlock();
		const int half_block = PeepMissPlace::BLOCK_TILES * TILE_SIZE / 2;
		x = std::min<int>(TileX(north) * TILE_SIZE + half_block, Map::MaxX() * TILE_SIZE);
		y = std::min<int>(TileY(north) * TILE_SIZE + half_block, Map::MaxY() * TILE_SIZE);
	}
	return RemapCoords2(x, y);
}

/** The world box of the 4x4 block at @p north, its corner heights included. */
static Rect BlockBounds(TileIndex north)
{
	const uint x0 = TileX(north);
	const uint y0 = TileY(north);
	Rect box{INT_MAX, INT_MAX, INT_MIN, INT_MIN};
	for (uint dx = 0; dx <= PeepMissPlace::BLOCK_TILES; dx++) {
		for (uint dy = 0; dy <= PeepMissPlace::BLOCK_TILES; dy++) {
			const uint x = std::min(x0 + dx, Map::MaxX());
			const uint y = std::min(y0 + dy, Map::MaxY());
			const Point corner = RemapCoords((x0 + dx) * TILE_SIZE, (y0 + dy) * TILE_SIZE, TileHeight(TileXY(x, y)) * TILE_HEIGHT);
			box.left = std::min(box.left, corner.x);
			box.right = std::max(box.right, corner.x);
			box.top = std::min(box.top, corner.y);
			box.bottom = std::max(box.bottom, corner.y);
		}
	}
	return box;
}

/** The point an arc from @p from to @p to bends toward, its middle pushed right of travel by #ARC_BOW of its length. With y down, right is (-dy, dx). */
static std::pair<double, double> ArcControl(double x0, double y0, double x1, double y1)
{
	return {(x0 + x1) / 2 - (y1 - y0) * ARC_BOW, (y0 + y1) / 2 + (x1 - x0) * ARC_BOW};
}

static Rect ArcBounds(Point from, Point to)
{
	const auto [cx, cy] = ArcControl(from.x, from.y, to.x, to.y);
	const int control_x = static_cast<int>(cx);
	const int control_y = static_cast<int>(cy);
	return {std::min({from.x, to.x, control_x}), std::min({from.y, to.y, control_y}), std::max({from.x, to.x, control_x}), std::max({from.y, to.y, control_y})};
}

static Rect SpotBounds(Point at, uint8_t weight)
{
	const int half = SPOT_HALF_WIDTH[weight] * ZOOM_BASE;
	return {at.x - half, at.y - half / 2, at.x + half, at.y + half / 2};
}

static uint8_t RidesWeight(uint64_t rides)
{
	if (rides >= THICK_WEIGHT_RIDES) return 2;
	return rides >= MIDDLE_WEIGHT_RIDES ? 1 : 0;
}

/** Whether @p miss draws as a tinted block: a block that wants a stop, by the people living there or wanting to go there. */
static bool WantsStop(const PeepMissMark &miss)
{
	return ProblemGroupOf(miss.miss) == ProblemGroup::NoStop && miss.where.from.IsBlock();
}

/** Repaint @p bounds and @p reach_screen pixels round it in each viewport that shows the layer, as #ViewportDrawMissedRides draws at that viewport's zoom. */
static void MarkMissedBoundsDirty(const Rect &bounds, int reach_screen)
{
	for (Window *w : Window::Iterate()) {
		Viewport *vp = w->viewport;
		if (vp == nullptr || vp->zoom >= ZoomLevel::DrawMap) continue;
		const int reach = ScaleByZoom(reach_screen, vp->zoom);
		MarkViewportDirty(vp, bounds.left - reach, bounds.top - reach, bounds.right + reach, bounds.bottom + reach, VMDF_NOT_LANDSCAPE);
	}
}

/** Repaint every arc, as a hover change dims or lights them all. */
static void MarkMissedArcsDirty(std::span<const MissedLayerMark> arcs = _arcs)
{
	for (const MissedLayerMark &arc : arcs) MarkMissedBoundsDirty(arc.bounds, ScaleGUITrad(ARC_REACH));
}

static uint64_t BlockKey(TileIndex north, PixelColour colour)
{
	return (static_cast<uint64_t>(north.base()) << 8) | colour.p;
}

/** What shows of an arc or diamond, whichever miss it stands for. */
static auto MarkLook(const MissedLayerMark &mark)
{
	return std::tuple{mark.from.x, mark.from.y, mark.to.x, mark.to.y, mark.colour.p, mark.weight};
}

/** What shows of a block. Its bounds count too, since they follow the height of its land. */
static auto BlockLook(const MissedLayerBlock &block)
{
	return std::tuple{block.north, block.colour.p, block.weight, block.bounds.left, block.bounds.top, block.bounds.right, block.bounds.bottom};
}

/** Add the bounds of the marks only one of @p before and @p after holds to @p changed, by @p look. Copies are sorted and read once, since all towns' marks run to thousands. */
template <typename Mark, typename Look>
static void GatherChangedBounds(std::vector<Mark> before, std::vector<Mark> after, Look look, std::vector<Rect> &changed)
{
	std::ranges::sort(before, {}, look);
	std::ranges::sort(after, {}, look);
	std::vector<Mark> marks;
	std::ranges::set_symmetric_difference(before, after, std::back_inserter(marks), {}, look, look);
	std::ranges::transform(marks, std::back_inserter(changed), &Mark::bounds);
}

/** Draw @p misses on the map in place of the ones before, and repaint the marks that came, went or changed. An empty list clears the layer. */
void SetMissedLayer(std::vector<PeepMissMark> misses)
{
	const StationID hover_before = MissedLayerHoverStop();
	const std::vector<MissedLayerMark> arcs_before = std::exchange(_arcs, {});
	const std::vector<MissedLayerMark> spots_before = std::exchange(_spots, {});
	const std::vector<MissedLayerBlock> blocks_before = std::exchange(_blocks, {});
	_block_parts.clear();
	_misses = std::move(misses);

	for (uint32_t i = 0; i < _misses.size(); i++) {
		const PeepMissMark &miss = _misses[i];
		const PixelColour colour = ProblemLook(ProblemGroupOf(miss.miss)).colour;
		if (WantsStop(miss)) {
			/* A block's reasons share its tint, so its weight counts the rides of them all. */
			const TileIndex north = miss.where.from.GetBlock();
			const auto [parts, fresh] = _block_parts.try_emplace(BlockKey(north, colour), 0);
			if (fresh) _blocks.push_back({north, colour, 0, BlockBounds(north)});
			parts->second += miss.count;
			continue;
		}
		const std::optional<Point> from = PlacePoint(miss.where.from);
		if (!from.has_value()) continue;
		const std::optional<Point> to = PlacePoint(miss.where.to);
		const uint8_t weight = RidesWeight(miss.count / PeepMissPart(miss.miss));
		if (!to.has_value() || *to == *from) {
			_spots.push_back({*from, *from, SpotBounds(*from, weight), colour, weight, StationID::Invalid(), StationID::Invalid(), i});
			continue;
		}
		const StationID from_stop = miss.where.from.IsStop() ? miss.where.from.GetStop() : StationID::Invalid();
		const StationID to_stop = miss.where.to.IsStop() ? miss.where.to.GetStop() : StationID::Invalid();
		_arcs.push_back({*from, *to, ArcBounds(*from, *to), colour, weight, from_stop, to_stop, i});
	}
	for (MissedLayerBlock &block : _blocks) block.weight = RidesWeight(_block_parts[BlockKey(block.north, block.colour)] / PeepMissPart(PeepMiss::NoHomeStop));
	/* Thick marks first, so a thin one over the same stops stays in sight. */
	std::ranges::stable_sort(_arcs, std::greater{}, &MissedLayerMark::weight);
	std::ranges::stable_sort(_spots, std::greater{}, &MissedLayerMark::weight);
	if (_arcs.empty()) {
		_hover_stop = StationID::Invalid();
		_hover_forced = false;
	}

	std::vector<Rect> arcs_changed;
	std::vector<Rect> areas_changed;
	GatherChangedBounds(arcs_before, _arcs, MarkLook, arcs_changed);
	GatherChangedBounds(spots_before, _spots, MarkLook, areas_changed);
	GatherChangedBounds(blocks_before, _blocks, BlockLook, areas_changed);
	if (arcs_changed.size() + areas_changed.size() > WHOLE_SCREEN_CHANGES) {
		MarkWholeScreenDirty();
		return;
	}
	for (const Rect &bounds : arcs_changed) MarkMissedBoundsDirty(bounds, ScaleGUITrad(ARC_REACH));
	for (const Rect &bounds : areas_changed) MarkMissedBoundsDirty(bounds, ScaleGUITrad(EDGE_REACH));
	/* New marks can light or put out the hovered stop and dim or undim arcs that stay. */
	if (MissedLayerHoverStop() == hover_before) return;
	MarkMissedArcsDirty(arcs_before);
	MarkMissedArcsDirty();
}

std::span<const MissedLayerMark> MissedLayerArcs()
{
	return _arcs;
}

std::span<const MissedLayerMark> MissedLayerSpots()
{
	return _spots;
}

std::span<const MissedLayerBlock> MissedLayerBlocks()
{
	return _blocks;
}

/** Whether @p tile lies in a marked block of @p colour. Water never does, so a block at the shore stops there. */
bool IsMissedLayerBlock(TileIndex tile, PixelColour colour)
{
	if (IsWaterTile(tile)) return false;
	return _block_parts.contains(BlockKey(PeepMissPlace::Block(tile).GetBlock(), colour));
}

/** Points along an arc on screen, from its start to its tip. */
struct ArcSamples {
	std::array<std::pair<double, double>, ARC_MAX_SAMPLES + 1> points;
	int last; ///< Index of the tip.
};

/** Sample @p arc's quadratic curve on screen at @p zoom, one point every #ARC_SAMPLE_STEP pixels. */
static ArcSamples SampleArc(const MissedLayerMark &arc, ZoomLevel zoom)
{
	const double x0 = UnScaleByZoom(arc.from.x, zoom);
	const double y0 = UnScaleByZoom(arc.from.y, zoom);
	const double x1 = UnScaleByZoom(arc.to.x, zoom);
	const double y1 = UnScaleByZoom(arc.to.y, zoom);
	const auto [cx, cy] = ArcControl(x0, y0, x1, y1);
	ArcSamples samples;
	samples.last = std::clamp(static_cast<int>(std::hypot(x1 - x0, y1 - y0) / ARC_SAMPLE_STEP), 8, ARC_MAX_SAMPLES);
	for (int i = 0; i <= samples.last; i++) {
		const double t = static_cast<double>(i) / samples.last;
		const double u = 1 - t;
		samples.points[i] = {u * u * x0 + 2 * u * t * cx + t * t * x1, u * u * y0 + 2 * u * t * cy + t * t * y1};
	}
	return samples;
}

/** @p arc's half width in pixels at @p along, 0 at its start to 1 at its tip. */
static double ArcHalfWidth(const MissedLayerMark &arc, double along)
{
	const double half = ARC_START_HALF[arc.weight] * (1 - along) + ARC_TIP_HALF * along;
	return half * _gui_scale / 100;
}

/** Fill @p shape with the outline of @p arc on screen at @p zoom, tapered from start to tip and @p grow pixels wider on each side. */
void MissedArcShape(const MissedLayerMark &arc, ZoomLevel zoom, int grow, std::vector<Point> &shape)
{
	const ArcSamples samples = SampleArc(arc, zoom);
	const int count = samples.last + 1;
	shape.resize(2 * count);
	const auto &[start_x, start_y] = samples.points[0];
	const auto &[tip_x, tip_y] = samples.points[samples.last];
	/* The bow's radius is about 1.5 lengths, so a cap well under that keeps a short arc's inner side from folding over. */
	const double half_cap = 0.6 * std::hypot(tip_x - start_x, tip_y - start_y);
	for (int i = 0; i < count; i++) {
		const auto &[px, py] = samples.points[i];
		const auto &[ahead_x, ahead_y] = samples.points[std::min(i + 1, samples.last)];
		const auto &[behind_x, behind_y] = samples.points[std::max(i - 1, 0)];
		const double length = std::max(std::hypot(ahead_x - behind_x, ahead_y - behind_y), 1e-6);
		const double nx = -(ahead_y - behind_y) / length;
		const double ny = (ahead_x - behind_x) / length;
		const double half = std::min(ArcHalfWidth(arc, static_cast<double>(i) / samples.last) + grow, half_cap);
		shape[i] = {static_cast<int>(std::lround(px + nx * half)), static_cast<int>(std::lround(py + ny * half))};
		shape[2 * count - 1 - i] = {static_cast<int>(std::lround(px - nx * half)), static_cast<int>(std::lround(py - ny * half))};
	}
}

/** The flat diamond of @p spot on screen at @p zoom, north, east, south and west. */
std::array<Point, 4> MissedSpotShape(const MissedLayerMark &spot, ZoomLevel zoom)
{
	const int half = UnScaleByZoom(SPOT_HALF_WIDTH[spot.weight] * ZOOM_BASE, zoom);
	const Point centre{UnScaleByZoom(spot.from.x, zoom), UnScaleByZoom(spot.from.y, zoom)};
	return {{{centre.x, centre.y - half / 2}, {centre.x + half, centre.y}, {centre.x, centre.y + half / 2}, {centre.x - half, centre.y}}};
}

/** Whether @p arc starts or ends at @p stop. */
bool IsMissedArcOfStop(const MissedLayerMark &arc, StationID stop)
{
	return stop != StationID::Invalid() && (arc.from_stop == stop || arc.to_stop == stop);
}

/** The stop pointed at whose arcs draw over the rest, if it ends a drawn arc. */
StationID MissedLayerHoverStop()
{
	const bool drawn = std::ranges::any_of(_arcs, [](const MissedLayerMark &arc) { return IsMissedArcOfStop(arc, _hover_stop); });
	return drawn ? _hover_stop : StationID::Invalid();
}

static void SetMissedLayerHover(StationID stop)
{
	if (stop == _hover_stop) return;
	_hover_stop = stop;
	MarkMissedArcsDirty();
}

/** The point @p pt of window @p w on screen at its viewport's zoom, as the layer draws, or nothing off the viewport. */
static std::optional<Point> ViewportPointAtZoom(const Window *w, const Viewport *vp, Point pt)
{
	if (vp == nullptr || vp->zoom >= ZoomLevel::DrawMap) return std::nullopt;
	const int x = pt.x + w->left - vp->left;
	const int y = pt.y + w->top - vp->top;
	if (x < 0 || y < 0 || x >= vp->width || y >= vp->height) return std::nullopt;
	return Point{x + UnScaleByZoom(vp->virtual_left, vp->zoom), y + UnScaleByZoom(vp->virtual_top, vp->zoom)};
}

/** The tile under window point @p pt of @p w's viewport @p vp, its height included. */
static TileIndex TileAtPoint(const Window *w, const Viewport *vp, Point pt)
{
	const Point tile = TranslateXYToTileCoord(vp, pt.x + w->left, pt.y + w->top, false);
	if (tile.x < 0 || tile.y < 0 || static_cast<uint>(tile.x) >= Map::SizeX() * TILE_SIZE || static_cast<uint>(tile.y) >= Map::SizeY() * TILE_SIZE) return INVALID_TILE;
	return TileVirtXY(tile.x, tile.y);
}

/** Whether @p stop's sign shows on the map, by the same display options as a click on a sign. */
static bool IsStopSignShown(const Station &stop)
{
	if (!_display_opt.Test(DisplayOption::ShowStationNames) || IsInvisibilitySet(TransparencyOption::Signs)) return false;
	if (!_display_opt.Test(DisplayOption::ShowCompetitorSigns) && stop.owner != _local_company && stop.owner != OWNER_NONE) return false;
	StationFacilities facilities = stop.facilities;
	if (facilities.None()) facilities = STATION_FACILITY_GHOST;
	return facilities.Any(_facility_display_opt);
}

/** Whether @p at, on screen at @p vp's zoom, lies on @p stop's sign. */
static bool IsOnStopSign(const Viewport *vp, Point at, const Station &stop)
{
	if (!IsStopSignShown(stop)) return false;
	const bool small_font = vp->zoom >= ZoomLevel::Out4x;
	const int half_width = (small_font ? stop.sign.width_small : stop.sign.width_normal) / 2;
	const int height = WidgetDimensions::scaled.fullbevel.top + GetCharacterHeight(small_font ? FontSize::Small : FontSize::Normal) + WidgetDimensions::scaled.fullbevel.bottom;
	const int centre = UnScaleByZoom(stop.sign.center, vp->zoom);
	const int top = UnScaleByZoom(stop.sign.top, vp->zoom);
	return at.y >= top && at.y < top + height && at.x >= centre - half_width && at.x < centre + half_width;
}

/** The stop ending a drawn arc that window point @p pt of @p w points at: by its tile, its sign or its end square. */
static StationID StopAtPoint(const Window *w, Point pt)
{
	const Viewport *vp = w->viewport;
	const std::optional<Point> at = ViewportPointAtZoom(w, vp, pt);
	if (!at.has_value()) return StationID::Invalid();
	const TileIndex tile = TileAtPoint(w, vp, pt);
	const StationID on_tile = tile != INVALID_TILE && IsTileType(tile, TileType::Station) ? GetStationIndex(tile) : StationID::Invalid();
	if (std::ranges::any_of(_arcs, [on_tile](const MissedLayerMark &arc) { return IsMissedArcOfStop(arc, on_tile); })) return on_tile;
	const int square_reach = ScaleGUITrad(6);
	for (const MissedLayerMark &arc : _arcs) {
		for (const auto &[stop, end] : {std::pair{arc.from_stop, arc.from}, std::pair{arc.to_stop, arc.to}}) {
			if (stop == StationID::Invalid()) continue;
			const int dx = UnScaleByZoom(end.x, vp->zoom) - at->x;
			const int dy = UnScaleByZoom(end.y, vp->zoom) - at->y;
			if (std::abs(dx) <= square_reach && std::abs(dy) <= square_reach) return stop;
			const Station *st = Station::GetIfValid(stop);
			if (st != nullptr && IsOnStopSign(vp, *at, *st)) return stop;
		}
	}
	return StationID::Invalid();
}

/** Follow the mouse over @p w at window point @p pt, or off it when @p pt is (-1, -1), and light the arcs of the stop it points at. */
void UpdateMissedLayerHover(const Window *w, Point pt)
{
	if (_hover_forced || _arcs.empty()) return;
	SetMissedLayerHover(pt.x < 0 ? StationID::Invalid() : StopAtPoint(w, pt));
}

/** Light @p stop's arcs whatever the mouse does, for screenshots, or hand the hover back to the mouse. */
void ForceMissedLayerHover(std::optional<StationID> stop)
{
	_hover_forced = stop.has_value();
	SetMissedLayerHover(stop.value_or(StationID::Invalid()));
}

/** A miss end's name: a stop's, else the town nearest the block. */
static std::string PlaceName(PeepMissPlace place)
{
	if (place.IsStop() && Station::IsValidID(place.GetStop())) return GetString(STR_STATION_NAME, place.GetStop());
	const Town *town = place.IsBlock() ? CalcClosestTownFromTile(place.GetBlock()) : nullptr;
	return town != nullptr ? GetString(STR_TOWN_NAME, town->index) : std::string{};
}

/** The end a reason names: the stop a ride was wanted to, else the one place or the first end. */
static PeepMissPlace NamedEnd(const PeepMissMark &miss)
{
	const bool names_to = miss.miss == PeepMiss::NoRoute || miss.miss == PeepMiss::NoRideByStart || miss.miss == PeepMiss::RideTooLong || miss.miss == PeepMiss::HomeTooLate;
	return names_to ? miss.where.to : miss.where.from;
}

/** Up to #TOOLTIP_LINES lines that call at @p stop, as the tooltip's row for that stop. */
static std::string StopLinesText(StationID stop)
{
	std::string names;
	size_t named = 0;
	for (const Line *line : Line::Iterate()) {
		if (std::ranges::find(line->stops, stop) == line->stops.end()) continue;
		if (named == TOOLTIP_LINES) break;
		if (named > 0) names += ", ";
		names += PeepLineName(*line);
		named++;
	}
	if (named == 0) return GetString(STR_MISSED_LAYER_TOOLTIP_NO_LINES, stop);
	return GetString(STR_MISSED_LAYER_TOOLTIP_LINES, stop, names);
}

static std::string MissTooltip(const PeepMissMark &miss)
{
	std::string kinds;
	for (uint8_t kind = 0; kind < PEEP_MISS_KINDS; kind++) {
		if ((miss.kinds & (1U << kind)) == 0) continue;
		if (!kinds.empty()) kinds += ", ";
		kinds += GetString(ProblemKindString(static_cast<PeepRideKind>(kind)));
	}
	const uint count = std::max<uint>(1, miss.count / PeepMissPart(miss.miss));
	std::string text = GetString(STR_MISSED_LAYER_TOOLTIP_KINDS, kinds, PeepMissReasonText(miss.miss, count, PlaceName(NamedEnd(miss))));
	for (const PeepMissPlace end : {miss.where.from, miss.where.to}) {
		if (!end.IsStop() || !Station::IsValidID(end.GetStop())) continue;
		text += '\n';
		text += StopLinesText(end.GetStop());
	}
	return text;
}

/** Squared distance in pixels from @p pt to the segment from @p a to @p b. */
static int64_t SegmentDistanceSquared(Point pt, Point a, Point b)
{
	const int64_t dx = b.x - a.x;
	const int64_t dy = b.y - a.y;
	const int64_t length = dx * dx + dy * dy;
	int64_t px = a.x;
	int64_t py = a.y;
	if (length > 0) {
		const int64_t along = std::clamp<int64_t>((pt.x - a.x) * dx + (pt.y - a.y) * dy, 0, length);
		px = a.x + dx * along / length;
		py = a.y + dy * along / length;
	}
	return (pt.x - px) * (pt.x - px) + (pt.y - py) * (pt.y - py);
}

/** Squared distance in pixels from @p at to @p arc's drawn curve at @p zoom. */
static int64_t ArcDistanceSquared(const MissedLayerMark &arc, ZoomLevel zoom, Point at)
{
	const ArcSamples samples = SampleArc(arc, zoom);
	const auto sample_point = [&samples](int i) {
		return Point{static_cast<int>(std::lround(samples.points[i].first)), static_cast<int>(std::lround(samples.points[i].second))};
	};
	int64_t best = INT64_MAX;
	for (int i = 0; i < samples.last; i++) best = std::min(best, SegmentDistanceSquared(at, sample_point(i), sample_point(i + 1)));
	return best;
}

/** Whether @p at lies in @p spot's diamond on screen at @p zoom. */
static bool IsInSpot(const MissedLayerMark &spot, ZoomLevel zoom, Point at)
{
	const std::array<Point, 4> shape = MissedSpotShape(spot, zoom);
	const int half = shape[1].x - shape[0].x;
	if (half <= 0) return false;
	return 2 * std::abs(at.x - shape[0].x) + 4 * std::abs(at.y - shape[1].y) <= 2 * half;
}

/** Whether @p at, on screen at @p zoom, lies within @p reach pixels of @p bounds. */
static bool IsNearBounds(const Rect &bounds, ZoomLevel zoom, Point at, int reach)
{
	if (at.x < UnScaleByZoom(bounds.left, zoom) - reach || at.x > UnScaleByZoom(bounds.right, zoom) + reach) return false;
	return at.y >= UnScaleByZoom(bounds.top, zoom) - reach && at.y <= UnScaleByZoom(bounds.bottom, zoom) + reach;
}

/** The tooltip text of the mark under window point @p pt of @p w's viewport @p vp: the nearest arc, else a diamond, else every mark of a block. */
static std::string MarkTooltipAt(const Window *w, const Viewport *vp, Point pt)
{
	const std::optional<Point> at = ViewportPointAtZoom(w, vp, pt);
	if (!at.has_value()) return {};
	/* A lit arc draws over the dimmed ones, so it wins the tooltip wherever it reaches. */
	const StationID hover = MissedLayerHoverStop();
	const MissedLayerMark *best = nullptr;
	bool best_lit = false;
	int64_t best_distance = INT64_MAX;
	for (const MissedLayerMark &arc : _arcs) {
		const int64_t reach = static_cast<int64_t>(std::ceil(ArcHalfWidth(arc, 0))) + ScaleGUITrad(3);
		if (!IsNearBounds(arc.bounds, vp->zoom, *at, static_cast<int>(reach))) continue;
		const int64_t distance = ArcDistanceSquared(arc, vp->zoom, *at);
		if (distance > reach * reach) continue;
		const bool lit = IsMissedArcOfStop(arc, hover);
		if (lit == best_lit ? distance >= best_distance : best_lit) continue;
		best = &arc;
		best_lit = lit;
		best_distance = distance;
	}
	if (best != nullptr) return MissTooltip(_misses[best->index]);
	for (const MissedLayerMark &spot : _spots) {
		if (IsInSpot(spot, vp->zoom, *at)) return MissTooltip(_misses[spot.index]);
	}
	const TileIndex tile = TileAtPoint(w, vp, pt);
	if (tile == INVALID_TILE || IsWaterTile(tile)) return {};
	const TileIndex north = PeepMissPlace::Block(tile).GetBlock();
	std::string text;
	for (const PeepMissMark &miss : _misses) {
		if (!WantsStop(miss) || miss.where.from.GetBlock() != north) continue;
		if (!text.empty()) text += "\n\n";
		text += MissTooltip(miss);
	}
	return text;
}

/** Show the tooltip of the layer's mark under window point @p pt of @p w's viewport @p vp, if any. */
bool ShowMissedLayerTooltip(Window *w, const Viewport *vp, Point pt, TooltipCloseCondition close_cond)
{
	if (_misses.empty()) return false;
	std::string text = MarkTooltipAt(w, vp, pt);
	if (text.empty()) return false;
	GuiShowTooltips(w, GetEncodedString(STR_JUST_RAW_STRING, std::move(text)), close_cond);
	return true;
}
