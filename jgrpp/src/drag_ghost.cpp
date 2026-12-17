/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file drag_ghost.cpp What a held drag will build, shown faded over the map (docs/ui/road-drag-ghost.md). */

#include "stdafx.h"
#include "drag_ghost.h"
#include "command_func.h"
#include "gfx_func.h"
#include "landscape.h"
#include "motorway.h"
#include "strings_func.h"
#include "viewport_func.h"

#include "table/sprites.h"

#include <algorithm>
#include <chrono>
#include <optional>

#include "safeguards.h"

/** How long a held drag's ghost stands before it is planned again, since the map under it can change. */
static constexpr std::chrono::milliseconds DRAG_GHOST_REPLAN{500};

/** A sprite the held drag adds to the map. */
struct GhostSprite {
	TileSceneSprite scene;
	Rect covered; ///< What it covers, in viewport coordinates.
	bool on_tile; ///< Whether it draws with its tile's ground, as all do but a building and the ground of a tile the drag raises or lowers.
	GhostRule rule; ///< How it fades.

	bool SameAs(const GhostSprite &other) const { return this->rule == other.rule && this->scene.SameAs(other.scene); }
};

static std::optional<GhostDrag> _ghost_drag;
static std::chrono::steady_clock::time_point _ghost_planned;
/** The sprites the drag adds, in tile order. A draw holds pointers into it, so it changes only between frames. */
static std::vector<GhostSprite> _ghost_sprites;
static std::vector<std::pair<TileIndex, GhostMark>> _ghost_marks;
static std::optional<RampBuild> _ghost_build;

/** The detail line of @p refusal as plain text. */
std::string DescribeRefusal(CommandCost &refusal)
{
	EncodedString &encoded = refusal.GetEncodedMessage();
	if (encoded.empty() && refusal.GetErrorMessage() == INVALID_STRING_ID) return {};
	const std::string reason = encoded.empty() ? GetString(refusal.GetErrorMessage()) : encoded.GetDecodedString();
	/* An error's detail line opens with a colour code for the error window, which a tooltip cannot show. */
	return StrMakeValid(reason, {});
}

/** The first sentence of an error's detail line @p reason without its leading dots, short enough for a held drag's tooltip. */
std::string ShortRefusalReason(std::string_view reason)
{
	if (reason.starts_with("... ")) reason.remove_prefix(4);
	std::string reason_short{reason.substr(0, reason.find(". "))};
	if (!reason_short.empty() && reason_short[0] >= 'a' && reason_short[0] <= 'z') reason_short[0] -= 'a' - 'A';
	return reason_short;
}

/** Marks @p tile as the one the drag is refused on, if it names one, and gives @p reason as the label. */
void DragGhostPlan::Refuse(TileIndex tile, std::string_view reason)
{
	if (tile != INVALID_TILE) this->marks.emplace_back(tile, GhostMark::Refused);
	this->label = ShortRefusalReason(reason);
}

/** Puts @p marks on the map in place of those that stand. */
static void SetGhostMarks(std::vector<std::pair<TileIndex, GhostMark>> marks)
{
	if (marks == _ghost_marks) return;
	for (const auto &[tile, mark] : _ghost_marks) MarkTileDirtyByTile(tile);
	_ghost_marks = std::move(marks);
	for (const auto &[tile, mark] : _ghost_marks) MarkTileDirtyByTile(tile);
}

/** Keeps what the ghost builds. The motorway's green marks show only while that names no ramp, so they redraw on a change. */
static void SetGhostBuild(std::optional<RampBuild> build)
{
	if (_motorway_ramp_hint && build.has_value() != _ghost_build.has_value()) MarkWholeScreenDirty();
	_ghost_build = build;
}

/**
 * The sprites of @p after that @p before lacks, each counted as often as it is drawn. Both hold the same tiles in the
 * same order, so each tile's sprites are matched among themselves.
 */
static std::vector<TileSceneSprite> AddedSprites(const std::vector<TileSceneSprite> &before, const std::vector<TileSceneSprite> &after)
{
	std::vector<TileSceneSprite> added;
	std::vector<bool> matched(before.size(), false);
	size_t tile_first = 0;
	for (const TileSceneSprite &sprite : after) {
		while (tile_first < before.size() && before[tile_first].tile < sprite.tile) tile_first++;
		bool found = false;
		for (size_t i = tile_first; i < before.size() && before[i].tile == sprite.tile; i++) {
			if (matched[i] || !before[i].SameAs(sprite)) continue;
			matched[i] = true;
			found = true;
			break;
		}
		if (!found) added.push_back(sprite);
	}
	return added;
}

static Rect CoveredBy(const TileSceneSprite &sprite)
{
	Point offset;
	const Dimension size = GetSpriteSize(GB(sprite.image, 0, SPRITE_WIDTH), &offset, ZoomLevel::Min);
	return {sprite.x + offset.x, sprite.y + offset.y, sprite.x + static_cast<int>(size.width), sprite.y + static_cast<int>(size.height)};
}

/** The ghost of @p plan: what it lays, and fainter what it only offers on the tiles that leaves free. */
static std::vector<GhostSprite> SpritesOf(const DragGhostPlan &plan)
{
	const std::vector<TileSceneSprite> scene_standing = ViewportCaptureTileScene(plan.area, plan.standing);
	std::vector<GhostSprite> ghosts;
	const auto add = [&](const TileSceneSprite &sprite, GhostRule rule) {
		const bool on_tile = !sprite.standing && sprite.ground_z == GetTilePixelZ(sprite.tile);
		ghosts.push_back({sprite, CoveredBy(sprite), on_tile, rule});
	};
	const auto tile_of = [](const GhostSprite &ghost) { return ghost.scene.tile; };
	for (const TileSceneSprite &sprite : AddedSprites(scene_standing, plan.scene)) add(sprite, GhostRule::Planned);
	if (plan.scene_offered.empty()) return ghosts;

	const size_t planned = ghosts.size();
	for (const TileSceneSprite &sprite : AddedSprites(scene_standing, plan.scene_offered)) {
		if (!std::ranges::binary_search(ghosts.begin(), ghosts.begin() + planned, sprite.tile, {}, tile_of)) add(sprite, GhostRule::Offered);
	}
	std::ranges::stable_sort(ghosts, {}, tile_of);
	return ghosts;
}

static void MarkGhostDirty()
{
	for (const GhostSprite &ghost : _ghost_sprites) {
		MarkAllViewportsDirty(ghost.covered.left, ghost.covered.top, ghost.covered.right, ghost.covered.bottom, VMDF_NOT_MAP_MODE);
	}
}

/** Lays the held drag as a trial and keeps the sprites it adds. */
static void PlanGhost()
{
	const DragGhostPlan plan = std::visit([](const auto &drag) {
		using Drag = std::decay_t<decltype(drag)>;
		if constexpr (std::is_same_v<Drag, RoadGhostDrag>) {
			return PlanRoadGhost(drag);
		} else if constexpr (std::is_same_v<Drag, AirportDrag>) {
			return PlanAirportGhost(drag);
		} else if constexpr (std::is_same_v<Drag, RampDrag>) {
			return PlanRampGhost(drag);
		} else if constexpr (std::is_same_v<Drag, IndustryHover>) {
			return PlanIndustryGhost(drag);
		} else {
			return PlanRampHoverGhost(drag);
		}
	}, *_ghost_drag);
	SetGhostMarks(plan.marks);
	SetMeasurementNote(plan.label);
	SetGhostBuild(plan.build);
	std::vector<GhostSprite> sprites = SpritesOf(plan);
	_ghost_planned = std::chrono::steady_clock::now();
	if (std::ranges::equal(sprites, _ghost_sprites, &GhostSprite::SameAs)) return;

	MarkGhostDirty();
	_ghost_sprites = std::move(sprites);
	MarkGhostDirty();
}

/**
 * Shows what @p drag will build. Called on every input tick of a held drag or a ramp tool's hover, so it plans again
 * only when that changes or its ghost has stood for DRAG_GHOST_REPLAN.
 */
void SetDragGhost(const GhostDrag &drag)
{
	const bool fresh = std::chrono::steady_clock::now() - _ghost_planned < DRAG_GHOST_REPLAN;
	if (_ghost_drag == drag && fresh) return;
	_ghost_drag = drag;
	PlanGhost();
}

void ClearDragGhost()
{
	if (!_ghost_drag.has_value()) return;
	_ghost_drag.reset();
	SetGhostBuild(std::nullopt);
	SetGhostMarks({});
	SetMeasurementNote({});
	MarkGhostDirty();
	_ghost_sprites.clear();
}

bool HasDragGhost()
{
	return !_ghost_sprites.empty();
}

/** Whether a tool shows what it builds before the click, a ramp or an industry, whose marks stand in for the cursor's own tile borders. */
bool IsHoverGhostShown()
{
	if (!_ghost_drag.has_value()) return false;
	return std::holds_alternative<RampDrag>(*_ghost_drag) || std::holds_alternative<RampHover>(*_ghost_drag) || std::holds_alternative<IndustryHover>(*_ghost_drag);
}

/** What the ramp tool's ghost builds, or none where it names no motorway and road. */
std::optional<RampBuild> DragGhostBuild()
{
	return _ghost_build;
}

/** The strongest mark the ghost puts on @p tile. */
GhostMark DragGhostMark(TileIndex tile)
{
	GhostMark strongest = GhostMark::None;
	for (const auto &[marked, mark] : _ghost_marks) {
		if (marked == tile) strongest = std::max(strongest, mark);
	}
	return strongest;
}

/**
 * Adds the ghost's sprites on @p tile to that tile's ground, while the viewport draws it. The viewport asks for the
 * tile's @p land before its selection and for the rest after, so the new surface runs over the drag's tile borders and
 * the land under it does not dull them.
 */
void AddDragGhostTileToDraw(TileIndex tile, bool land)
{
	const auto tile_of = [](const GhostSprite &ghost) { return ghost.scene.tile; };
	for (const GhostSprite &ghost : std::ranges::equal_range(_ghost_sprites, tile, {}, tile_of)) {
		if (ghost.on_tile && ghost.scene.land == land) AddPlannedSpriteToDraw(ghost.scene, ghost.rule);
	}
}

/** Adds the ghost's sprites that draw with no tile, its buildings and its ground at a new height, where they show in @p view. */
void AddDragGhostOverMapToDraw(const Rect &view)
{
	for (const bool land : {true, false}) {
		for (const GhostSprite &ghost : _ghost_sprites) {
			const Rect &covered = ghost.covered;
			if (ghost.on_tile || ghost.scene.land != land) continue;
			if (covered.right <= view.left || covered.left >= view.right || covered.bottom <= view.top || covered.top >= view.bottom) continue;
			AddPlannedSpriteOverMapToDraw(ghost.scene, ghost.rule);
		}
	}
}
