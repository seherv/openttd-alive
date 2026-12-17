/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_yard.cpp Yards: their bays, the dead end at each head, and their look (DESIGN.md Road stops that hold more). */

#include "stdafx.h"
#include "road_yard.h"
#include "road_bay.h"
#include "company_func.h"
#include "gfx_func.h"
#include "map_func.h"
#include "road.h"
#include "road_map.h"
#include "roadveh.h"
#include "sprite.h"
#include "station_map.h"
#include "tunnelbridge_map.h"
#include "vehicle_func.h"
#include "table/sprites.h"
#include "table/strings.h"

#include "safeguards.h"

YardStats _yard_stats;

/** The tile next to @p tile toward @p dir, or INVALID_TILE past the map's edge. */
static TileIndex YardStep(TileIndex tile, DiagDirection dir)
{
	return AddTileIndexDiffCWrap(tile, TileIndexDiffCByDiagDir(dir));
}

/** Whether @p next is a yard tile of the stop @p station of type @p type opening toward @p facing. */
static bool IsYardOf(TileIndex next, StationID station, StationType type, DiagDirection facing)
{
	return next != INVALID_TILE && IsRoadYardTile(next) && GetStationIndex(next) == station && GetStationType(next) == type && GetRoadYardFacing(next) == facing;
}

/** Whether yard tile @p next lies in one bay with yard tile @p tile: the same stop and type, opening onto the same street. */
bool SameYardNext(TileIndex tile, TileIndex next)
{
	return IsYardOf(next, GetStationIndex(tile), GetStationType(tile), GetRoadYardFacing(tile));
}

/** Tiles from yard tile @p tile along its bay toward @p dir before the bay ends. */
static uint YardTilesToward(TileIndex tile, DiagDirection dir)
{
	uint count = 0;
	for (TileIndex next = YardStep(tile, dir); SameYardNext(tile, next); next = YardStep(next, dir)) count++;
	return count;
}

/** Where a yard tile lies in its bay, which way the bay opens, and whether its bay is the stop's rightmost or leftmost seen from the street. */
YardTilePlace GetYardTilePlace(TileIndex tile)
{
	const DiagDirection facing = GetRoadYardFacing(tile);
	const uint from_entry = YardTilesToward(tile, facing);
	const uint to_head = YardTilesToward(tile, ReverseDiagDir(facing));

	YardDepth depth = YardDepth::Middle;
	if (from_entry == 0 && to_head == 0) {
		depth = YardDepth::Single;
	} else if (from_entry == 0) {
		depth = YardDepth::Entry;
	} else if (to_head == 0) {
		depth = YardDepth::Head;
	}

	const TileIndex entry = TileAdd(tile, TileOffsByDiagDir(facing) * static_cast<int>(from_entry));
	const DiagDirection right = ChangeDiagDir(ReverseDiagDir(facing), DiagDirDiff::Right90);
	const bool rightmost = !SameYardNext(tile, YardStep(entry, right));
	const bool leftmost = !SameYardNext(tile, YardStep(entry, ReverseDiagDir(right)));
	return {depth, facing, static_cast<uint8_t>(from_entry), static_cast<uint8_t>(from_entry + to_head + 1), rightmost, leftmost};
}

/** Whether a road vehicle's front stands in a yard heading in, toward the head. */
bool IsYardInbound(const RoadVehicle *front)
{
	return IsRoadYardTile(front->tile) && DirToDiagDir(front->direction) == ReverseDiagDir(GetRoadYardFacing(front->tile));
}

/** How far @p u stands into its tile, heading @p dir, from 0 at the edge it entered by to 15. */
static int YardProgress(const RoadVehicle *u, DiagDirection dir)
{
	const int along = DiagDirToAxis(dir) == Axis::X ? (u->x_pos & 0xF) : (u->y_pos & 0xF);
	return (dir == DiagDirection::SW || dir == DiagDirection::SE) ? along : 0xF - along;
}

/**
 * Whether a front heading into yard tile @p tile must wait at its edge: a vehicle other than @p front's stands on it,
 * short of heading out in the other lane, or on the next tile so near that a front would stop short of the far edge.
 */
bool YardTileTaken(TileIndex tile, const RoadVehicle *front)
{
	const DiagDirection in = ReverseDiagDir(GetRoadYardFacing(tile));
	const Direction out = DiagDirToDir(GetRoadYardFacing(tile));
	auto holds = [&](const RoadVehicle *u) { return u->First() != front && u->direction != out; };
	for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(tile)) {
		if (holds(u)) return true;
	}
	const TileIndex next = YardStep(tile, in);
	if (!SameYardNext(tile, next)) return false;
	/* RoadVehFindCloseTo stops a front 8 units behind a part, and mid-tile it could neither load nor turn. */
	for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(next)) {
		if (holds(u) && YardProgress(u, in) < 7) return true;
	}
	return false;
}

/** Whether road or tram on @p tile leads out of it toward @p dir at ground level, so not along a bridge or tunnel. */
bool RoadLeadsToward(TileIndex tile, DiagDirection dir)
{
	RoadBits ground{};
	for (RoadTramType rtt : ROADTRAMTYPES_ALL) ground |= GetAnyRoadBits(tile, rtt, false);
	/* A custom bridge head's bits include the bridge itself. */
	if (IsTileType(tile, TileType::TunnelBridge)) ground.Reset(DiagDirToRoadBits(GetTunnelBridgeDirection(tile)));
	return ground.Any(DiagDirToRoadBits(dir));
}

/**
 * Why road pieces added to a tile cannot be built: a piece leading into a yard's head from beyond, since the head is a
 * dead end for every builder.
 * @param tile A tile that is no yard.
 * @param pieces The road or tram pieces added.
 * @return The error, or INVALID_STRING_ID.
 */
StringID YardHeadMeetError(TileIndex tile, RoadBits pieces)
{
	for (const DiagDirection dir : EnumRange(DiagDirection::Begin, DiagDirection::End)) {
		if (!pieces.Any(DiagDirToRoadBits(dir))) continue;
		const TileIndex next = YardStep(tile, dir);
		/* Toward the street is the only way a yard tile opens, so meeting one along its facing is meeting its head. */
		if (next != INVALID_TILE && IsRoadYardTile(next) && GetRoadYardFacing(next) == dir) return STR_ERROR_YARD_HEAD_DEAD_END;
	}
	return INVALID_STRING_ID;
}

/** Whether @p t is a yard tile a drag of @p type toward @p facing joins: any stop's, since the drag picks no stop yet. */
static bool JoinsDraggedYard(TileIndex t, DiagDirection facing, StationType type)
{
	return t != INVALID_TILE && IsRoadYardTile(t) && GetStationType(t) == type && GetRoadYardFacing(t) == facing;
}

/** The deepest bay a yard over @p area would make toward @p facing, with the yard tiles @p joins says each bay joins. */
template <typename Joins>
static uint DeepestBay(const TileArea &area, DiagDirection facing, Joins joins)
{
	const DiagDirection back = ReverseDiagDir(facing);
	const auto inside = [&](TileIndex t) { return t != INVALID_TILE && area.Contains(t); };
	uint deepest = 0;
	for (TileIndex tile : area) {
		if (inside(YardStep(tile, facing))) continue;
		uint depth = 0;
		for (TileIndex t = YardStep(tile, facing); joins(t); t = YardStep(t, facing)) depth++;
		for (TileIndex t = tile; inside(t) || joins(t); t = YardStep(t, back)) depth++;
		deepest = std::max(deepest, depth);
	}
	return deepest;
}

/**
 * The deepest bay a yard dragged over an area would make, for the stop window's drag. The stop it joins is not picked
 * yet. Every yard of @p type facing the same way counts, since a bay meeting another stop's yard is refused anyway.
 * @param area The tiles dragged.
 * @param facing The direction from the yard toward the street.
 * @param type Bus or truck.
 * @return The deepest bay in tiles.
 */
uint DeepestDraggedYardBay(const TileArea &area, DiagDirection facing, StationType type)
{
	return DeepestBay(area, facing, [&](TileIndex t) { return JoinsDraggedYard(t, facing, type); });
}

/**
 * Whether a yard dragged over an area opens onto a street: ground road lies in front of its entry row, past the yards
 * it joins. The stop window's drag keeps that end when it trims a yard too deep.
 * @param area The tiles dragged.
 * @param facing The direction from the yard toward the street.
 * @param type Bus or truck.
 * @return Whether some bay's entry meets road.
 */
bool DraggedYardMeetsStreet(const TileArea &area, DiagDirection facing, StationType type)
{
	for (TileIndex tile : area) {
		TileIndex front = YardStep(tile, facing);
		if (front != INVALID_TILE && area.Contains(front)) continue;
		while (JoinsDraggedYard(front, facing, type)) front = YardStep(front, facing);
		if (front == INVALID_TILE || IsRoadYardTile(front)) continue;
		RoadBits ground{};
		for (RoadTramType rtt : ROADTRAMTYPES_ALL) ground |= GetAnyRoadBits(front, rtt, false);
		if (ground.Any()) return true;
	}
	return false;
}

/**
 * Whether a yard may be built over an area, apart from the land: no bay deeper than #YARD_MAX_DEPTH with the yard tiles
 * of the stop it joins, no head meeting a road, and no bay opening onto another yard.
 * @param area The tiles the yard covers.
 * @param facing The direction from the yard toward the street.
 * @param station The stop the yard joins, or StationID::Invalid() for a new one.
 * @param type Bus or truck.
 * @return An error, or success at no cost.
 */
CommandCost CheckYardArea(const TileArea &area, DiagDirection facing, StationID station, StationType type)
{
	const DiagDirection back = ReverseDiagDir(facing);
	const auto inside = [&](TileIndex t) { return t != INVALID_TILE && area.Contains(t); };
	const auto joins = [&](TileIndex t) { return IsYardOf(t, station, type, facing); };

	for (TileIndex tile : area) {
		const TileIndex front = YardStep(tile, facing);
		if (!inside(front) && !joins(front)) {
			const StringID error = YardHeadMeetError(tile, DiagDirToRoadBits(facing));
			if (error != INVALID_STRING_ID) return CommandCost(error);
			if (front != INVALID_TILE && IsRoadYardTile(front)) return CommandCost(STR_ERROR_YARD_OPENS_ONTO_YARD);
		}

		const TileIndex behind = YardStep(tile, back);
		if (behind == INVALID_TILE || inside(behind) || joins(behind)) continue;
		if (RoadLeadsToward(behind, facing)) return CommandCost(STR_ERROR_YARD_HEAD_MEETS_ROAD);
	}

	if (DeepestBay(area, facing, joins) > YARD_MAX_DEPTH) return CommandCost(STR_ERROR_YARD_TOO_DEEP);
	return CommandCost();
}

/** A yard piece's slot among the sprites of its kind and facing, as tools/roadset/light_sprites.py orders them (YARD_PIECES). */
enum YardPiece : uint8_t {
	YP_LEFT = 0,             ///< Plus YP_INNER for an inner side, plus the YardDepth: the left platform looking in from the street.
	YP_RIGHT = 8,            ///< Plus YP_INNER for an inner side, plus the YardDepth: the right platform.
	YP_INNER = 4,            ///< A side with another bay of the stop beside it, an island's half, not the yard's edge.
	YP_HEAD = 16,            ///< The head across the bay's dead end.
	YP_FURNITURE = 17,       ///< Plus any piece above: what stands on it.
	YP_PER_FACING = 34,
};

/** Where a yard piece stands on its tile and how high, in units along the bay from the street, across it from the left looking in, and up. */
struct YardPieceBox {
	uint8_t along0, along1;
	uint8_t across0, across1;
	uint8_t height; ///< The furniture's top. The platforms under it reach PLATFORM_TOP.
};

/** The raised platforms' sort boxes reach this high, and the furniture's start here, so furniture sorts above the platform it stands on. */
static constexpr uint8_t PLATFORM_TOP = 2;
/* A vehicle standing in a lane keeps 4 units clear of both edges, so no box here meets it. One turning at the head can. */
static constexpr YardPieceBox YARD_LEFT{0, 16, 0, 4, 9};
static constexpr YardPieceBox YARD_RIGHT{0, 16, 12, 16, 18};
/* A bus shelter's sign tops at 14.5, so its box stays under the separator of a 2-level bridge's deck, which starts at 15. */
static constexpr YardPieceBox YARD_RIGHT_BUS{0, 16, 12, 16, 15};
/* A vehicle's box reaches the head's last unit, and 4 past it while turning there, so the head's ground sorts below it
 * and its bollards past it. A truck turning at a far head drives through the bollards, so they overlap it there. */
static constexpr YardPieceBox YARD_HEAD{13, 16, 4, 12, 5};
static constexpr YardPieceBox YARD_HEAD_FAR{15, 16, 4, 12, 5};
static constexpr YardPieceBox YARD_HEAD_NEAR{20, 21, 4, 12, 5};

/** Whether a yard piece has anything to draw: a bus yard has nothing on an island's left half nor across its head. */
static bool YardPieceDrawn(bool truck, uint piece)
{
	if (piece == YP_FURNITURE + YP_HEAD) return truck;
	if (piece >= YP_FURNITURE + YP_LEFT + YP_INNER && piece < YP_FURNITURE + YP_RIGHT) return truck;
	return true;
}

/**
 * A parent sprite in its box on a yard tile facing @p facing. It is drawn from the tile's north corner at ground level,
 * the point yard_sprites.py measures every piece's offsets from.
 * @param facing The yard's facing.
 * @param box The box along and across the bay.
 * @param z0 The box's bottom.
 * @param z1 The box's top.
 * @param image The sprite.
 * @return The sequence entry.
 */
static DrawTileSeqStruct YardSeq(DiagDirection facing, const YardPieceBox &box, int z0, int z1, PalSpriteID image)
{
	const TileIndexDiffC forward = TileIndexDiffCByDiagDir(ReverseDiagDir(facing));
	const TileIndexDiffC right = TileIndexDiffCByDiagDir(ChangeDiagDir(ReverseDiagDir(facing), DiagDirDiff::Right90));
	/* One of the two steps runs along each world axis, toward its low end when negative. */
	const auto span = [](int step, uint8_t low, uint8_t high) {
		const int size = static_cast<int>(TILE_SIZE);
		return step > 0 ? std::pair<int, int>{low, high} : std::pair<int, int>{size - high, size - low};
	};
	const auto [x0, x1] = forward.x != 0 ? span(forward.x, box.along0, box.along1) : span(right.x, box.across0, box.across1);
	const auto [y0, y1] = forward.y != 0 ? span(forward.y, box.along0, box.along1) : span(right.y, box.across0, box.across1);

	DrawTileSeqStruct seq(x0, y0, z0, x1 - x0, y1 - y0, z1 - z0, image);
	seq.offset = {static_cast<int8_t>(-x0), static_cast<int8_t>(-y0), static_cast<int8_t>(-z0)};
	return seq;
}

/** One yard tile's look: the road of its axis, its lane's floor on the ground, then the platforms and the furniture on them as parent sprites, the furniture back to front. */
struct YardTileLayout {
	std::array<DrawTileSeqStruct, 7> seq{};
	DrawTileSpriteSpan sprites;
};

/** The look of a yard tile of a truck or bus stop at @p place, as one of a table of every kind, facing, depth and edge. */
static const DrawTileSprites *YardLayout(StationType type, const YardTilePlace &place)
{
	static constexpr uint DEPTHS = 4;
	static constexpr uint FACINGS = to_underlying(DiagDirection::End);
	static constexpr uint LAYOUTS = 2 * FACINGS * DEPTHS * 4;
	/* Built in place, since each layout's span points into its own sequence. */
	static std::array<YardTileLayout, LAYOUTS> layouts;
	[[maybe_unused]] static const bool built = [] {
		for (uint n = 0; n < LAYOUTS; n++) {
			const bool right_inner = HasBit(n, 0);
			const bool left_inner = HasBit(n, 1);
			const uint depth = (n / 4) % DEPTHS;
			const DiagDirection facing = static_cast<DiagDirection>((n / (4 * DEPTHS)) % FACINGS);
			const bool truck = n / (4 * DEPTHS * FACINGS) == 1;
			const SpriteID base = SPR_YARDS + ((truck ? 1 : 0) * FACINGS + to_underlying(facing)) * YP_PER_FACING;
			const bool has_head = depth == to_underlying(YardDepth::Single) || depth == to_underlying(YardDepth::Head);

			/* The head nearest the viewer lies past the forward end of the tile's x or y. */
			const bool head_near = facing == DiagDirection::NE || facing == DiagDirection::NW;
			struct Side {
				uint piece;
				const YardPieceBox *box;
				const YardPieceBox *furniture_box;
				int ground_z0;
			};
			/* The head first, as its ground sorts below the rest on the map. */
			const std::array<Side, 3> sides = {{
				{YP_HEAD, &YARD_HEAD, head_near ? &YARD_HEAD_NEAR : &YARD_HEAD_FAR, -1},
				{YP_LEFT + (left_inner ? YP_INNER : 0) + depth, &YARD_LEFT, &YARD_LEFT, 0},
				{YP_RIGHT + (right_inner ? YP_INNER : 0) + depth, &YARD_RIGHT, truck ? &YARD_RIGHT : &YARD_RIGHT_BUS, 0},
			}};
			const std::span pieces = has_head ? std::span(sides) : std::span(sides).subspan(1);

			YardTileLayout &layout = layouts[n];
			uint count = 0;
			/* On the ground under every box, since a platform's box would sort over the vehicles in the lane on two facings. */
			const SpriteID floor = SPR_YARD_FLOORS + ((truck ? 1 : 0) * FACINGS + to_underlying(facing)) * DEPTHS + depth;
			layout.seq[count++] = DrawTileSeqStruct(0, 0, static_cast<int8_t>(0x80), 0, 0, 0, {floor | (1U << SPRITE_MODIFIER_OPAQUE), PAL_NONE});
			for (const Side &side : pieces) {
				const PalSpriteID ground{(base + side.piece) | (1U << SPRITE_MODIFIER_OPAQUE), PAL_NONE};
				const int ground_z1 = side.ground_z0 < 0 ? 0 : PLATFORM_TOP;
				layout.seq[count++] = YardSeq(facing, *side.box, side.ground_z0, ground_z1, ground);
			}
			/* The window's picture draws in this order, so the furniture nearest the viewer goes last. */
			const uint first_furniture = count;
			for (const Side &side : pieces) {
				if (!YardPieceDrawn(truck, YP_FURNITURE + side.piece)) continue;
				const PalSpriteID furniture{(base + YP_FURNITURE + side.piece) | (1U << PALETTE_MODIFIER_COLOUR), PAL_NONE};
				layout.seq[count++] = YardSeq(facing, *side.furniture_box, PLATFORM_TOP, side.furniture_box->height, furniture);
			}
			std::sort(layout.seq.begin() + first_furniture, layout.seq.begin() + count, [](const DrawTileSeqStruct &a, const DrawTileSeqStruct &b) {
				return 2 * (a.origin.x + a.origin.y) + a.extent.x + a.extent.y < 2 * (b.origin.x + b.origin.y) + b.extent.x + b.extent.y;
			});

			const SpriteID road = DiagDirToAxis(facing) == Axis::X ? SPR_ROAD_PAVED_STRAIGHT_X : SPR_ROAD_PAVED_STRAIGHT_Y;
			layout.sprites = DrawTileSpriteSpan({road, PAL_NONE}, std::span<const DrawTileSeqStruct>(layout.seq.data(), count));
		}
		return true;
	}();

	const uint kind = type == StationType::Truck ? 1 : 0;
	const uint index = ((kind * FACINGS + to_underlying(place.facing)) * DEPTHS + to_underlying(place.depth)) * 4 + (place.leftmost ? 0 : 2) + (place.rightmost ? 0 : 1);
	return &layouts[index].sprites;
}

/** The sprites a yard tile is drawn with, over its road type's overlay. */
const DrawTileSprites *YardLayout(TileIndex tile)
{
	return YardLayout(GetStationType(tile), GetYardTilePlace(tile));
}

/** Draws a one-tile yard opening toward @p facing for the stop window, on road type @p rt. */
void DrawYardPicture(int x, int y, StationType type, RoadType rt, DiagDirection facing)
{
	const YardTilePlace place{YardDepth::Single, facing, 0, 1, true, true};
	DrawPavedRoadPicture(x, y, GetRoadTypeInfo(rt), DiagDirToAxis(facing));
	DrawRailTileSeqInGUI(x, y, YardLayout(type, place), 0, 0, GetCompanyPalette(_local_company));
}
