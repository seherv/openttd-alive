/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file airport_look.cpp The code-drawn look of modular airports (docs/airports-look.md). Nothing here is saved, but the mover reads IsTaxiwayTurn, so the taxiway arm and turn rules move planes. */

#include "stdafx.h"
#include "airport_look.h"
#include "airport_trial.h"
#include "aircraft.h"
#include "aircraft_modular.h"
#include "airport_modular.h"
#include "half_tile_run.h"
#include "company_func.h"
#include "engine_base.h"
#include "engine_func.h"
#include "gfx_func.h"
#include "landscape.h"
#include "map_func.h"
#include "network/network.h"
#include "night_lights.h"
#include "slope_func.h"
#include "station_base.h"
#include "station_map.h"
#include "strings_func.h"
#include "tile_cmd.h"
#include "tile_map.h"
#include "transparency.h"
#include "viewport_func.h"
#include "viewport_type.h"
#include "window_gui.h"
#include "zoom_func.h"

#include "table/sprites.h"
#include "table/strings.h"

#include <algorithm>
#include <array>
#include <map>
#include <optional>

#include "safeguards.h"

/** Tiles of approach lights past each runway end, about 900 m at 310 m a tile. */
static constexpr uint APPROACH_TILES = 3;
/** Approach lights past a diagonal runway end, one a piece's length apart, as far out as a straight end's. */
static constexpr uint DIAGONAL_APPROACH_LIGHTS = 4;
/** World units the middle of a pushback tug sits back from its plane's nose, so it shows under the nose. */
static constexpr int TUG_BACK = 1;
/** World units the apron bus's middle sits back from a plane's nose, by its front door. */
static constexpr int BUS_BACK = 2;
/** World units from the apron bus's middle to either of its ends. */
static constexpr int BUS_HALF_LENGTH = 4;
/** World units the apron bus's middle sits left of a plane's centreline, clear of the fuselage and engines. */
static constexpr int BUS_LEFT = 8;
/** World units from a plane's middle to the middle of a box that sorts just in front of the plane's. */
static constexpr int PROP_FRONT = 2;

/** A point on a tile in world units from its north corner. */
struct TilePoint {
	int x;
	int y;
};

/**
 * A point given in a mark's own frame, as airport_marks.py draws it: @p u from the back edge along @p dir, @p v to the
 * right of a pilot heading that way, from the tile's middle line.
 */
static TilePoint FramePoint(DiagDirection dir, int u, int v)
{
	const TileIndexDiffC step = TileIndexDiffCByDiagDir(dir);
	return {8 + (u - 8) * step.x + v * step.y, 8 + (u - 8) * step.y - v * step.x};
}

static TileIndex TileBeside(TileIndex tile, DiagDirection dir)
{
	return AddTileIndexDiffCWrap(tile, TileIndexDiffCByDiagDir(dir));
}

/** The place of half-tile @p track among the diagonal sprites, which count from TRACK_UPPER. */
static uint HalfTrackIndex(Track track)
{
	return static_cast<uint>(track - TRACK_UPPER);
}

/** The middle of a diagonal piece on @p track, from the tile's north corner. */
static TilePoint DiagonalPieceMiddle(Track track)
{
	const Trackdir dir = TrackToTrackdir(track);
	const TileIndexDiffC a = TileIndexDiffCByDiagDir(TrackdirToExitdir(dir));
	const TileIndexDiffC b = TileIndexDiffCByDiagDir(TrackdirToExitdir(ReverseTrackdir(dir)));
	return {8 + (a.x + b.x) * 4, 8 + (a.y + b.y) * 4};
}

/**
 * A point given in a diagonal mark's frame, as airport_marks.py draws it: @p u along @p heading with the piece from 0
 * to 16, @p v to the right of it, both counting a step of half a unit in x and in y as one.
 */
static TilePoint DiagonalFramePoint(Track track, Direction heading, int u, int v)
{
	const TilePoint middle = DiagonalPieceMiddle(track);
	const TileIndexDiffC step = TileIndexDiffCByDir(heading);
	/* Rounding down, not towards zero, keeps a row of lights evenly spaced whichever way the half steps fall. */
	return {middle.x + DivTowardsNegativeInf((u - 8) * step.x + v * step.y, 2), middle.y + DivTowardsNegativeInf((u - 8) * step.y - v * step.x, 2)};
}

/** Whether @p at lies on the tile, in the half a diagonal piece on @p track covers. */
static bool IsInPieceHalf(Track track, TilePoint at)
{
	if (at.x < 0 || at.y < 0 || at.x >= static_cast<int>(TILE_SIZE) || at.y >= static_cast<int>(TILE_SIZE)) return false;
	switch (track) {
		case TRACK_UPPER: return at.x + at.y <= static_cast<int>(TILE_SIZE);
		case TRACK_LOWER: return at.x + at.y >= static_cast<int>(TILE_SIZE);
		case TRACK_LEFT: return at.x >= at.y;
		default: return at.y >= at.x;
	}
}

/** +1 when a diagonal piece on @p track widens to the left of @p heading, so its back runs along u = v, else -1 with it along u = -v. */
static int DiagonalBackSide(Track track, Direction heading)
{
	return IsInPieceHalf(track, DiagonalFramePoint(track, heading, 1, -7)) ? 1 : -1;
}

static bool IsPieceOfStation(TileIndex tile, StationID station, AirportPiece kind)
{
	return tile != INVALID_TILE && IsAirportPieceTile(tile, kind) && GetStationIndex(tile) == station;
}

/** The runways of the airport with a piece on @p tile. While a held drag's trial is on the map, its airport's come from the trial. */
static const std::vector<ModularRunway> &RunwaysOfAirportAt(TileIndex tile)
{
	const StationID station = GetStationIndex(tile);
	const AirportBuildTrial *trial = AirportBuildTrial::Open();
	if (trial != nullptr && trial->station == station) return trial->runways;
	return Station::Get(station)->airport.modular.runways;
}

/** The one of an airport's @p runways over @p tile, with the tile's place along it from its start. */
static const ModularRunway *FindRunwayOver(const std::vector<ModularRunway> &runways, TileIndex tile, uint &index)
{
	for (const ModularRunway &runway : runways) {
		const int along = runway.IndexOf(tile);
		if (along < 0) continue;
		index = along;
		return &runway;
	}
	return nullptr;
}

/** The end of @p runway a plane landing towards @p landing touches down at: its start when it rolls the runway's own way. */
static TileIndex RunwayThresholdTile(const ModularRunway &runway, DiagDirection landing)
{
	if (landing == runway.Forward()) return runway.start;
	return runway.Tile(runway.length - 1);
}

/** Letters of parallel runways from the pilot's left, in SPR_AIRPORT_RUNWAY_LETTER order. */
enum class RunwayLetter : uint8_t { L, C, R };

/**
 * The letter of a runway end among the parallel runways of its airport: the outer two L and R from the pilot's seat, any between C.
 * @param runways The airport's runways.
 * @param runway The runway.
 * @param landing The way planes land towards that end.
 * @return The letter, or nothing when no other runway of the airport runs beside it.
 */
static std::optional<RunwayLetter> GetRunwayLetter(const std::vector<ModularRunway> &runways, const ModularRunway &runway, DiagDirection landing)
{
	/* How far a runway's line lies to the pilot's left, as its middle's dot product with the heading turned left. */
	const TileIndexDiffC heading = TileIndexDiffCByDir(RollHeading(runway.IsDiagonal(), landing));
	const auto left_of = [&](const ModularRunway &r) {
		const Point centre = AirportPieceCentre(r.start);
		return centre.y * heading.x - centre.x * heading.y;
	};
	std::vector<int> lines;
	for (const ModularRunway &other : runways) {
		if (other.IsDiagonal() == runway.IsDiagonal() && other.Forward() == runway.Forward()) lines.push_back(left_of(other));
	}
	std::ranges::sort(lines, std::greater<>());
	lines.erase(std::ranges::unique(lines).begin(), lines.end());
	if (lines.size() < 2) return std::nullopt;

	const uint from_left = static_cast<uint>(std::ranges::find(lines, left_of(runway)) - lines.begin());
	if (from_left == 0) return RunwayLetter::L;
	if (from_left + 1 == lines.size()) return RunwayLetter::R;
	return RunwayLetter::C;
}

/** Where a runway's windsock stands: beside its second tile or the next one clear of a crossing runway, else its first. */
static TileIndex WindsockTile(const ModularRunway &runway)
{
	for (uint index = 1; index < runway.length; index++) {
		const TileIndex tile = runway.Tile(index);
		/* MarkWindsocksDirty walks cached runways, whose tiles can stop being airport tiles. */
		if (runway.IsDiagonal() || !IsModularAirportTile(tile) || !IsRunwayCrossing(tile)) return tile;
	}
	return runway.Tile(0);
}

/** Draws the windsock's pole at @p x, @p y on the tile. */
static void DrawWindsock(const TileInfo *ti, int8_t x, int8_t y)
{
	const Direction points = ReverseDir(_airport_wind.from);
	const SpriteBounds bounds{{x, y, 0}, {1, 1, 14}, {x, y, 0}};
	AddSortableSpriteToDraw(SPR_AIRPORT_WINDSOCK + to_underlying(points), PAL_NONE, ti->x, ti->y, ti->z, bounds, IsTransparencySet(TransparencyOption::Buildings));
}

static void DrawRunwayMarks(const TileInfo *ti, const std::vector<ModularRunway> &runways)
{
	if (IsRunwayCrossing(ti->tile)) {
		/* Both centrelines run through, and the edge lines stop where the other runway's paving takes over. */
		DrawGroundSprite(SPR_AIRPORT_RUNWAY_CENTRE + to_underlying(Axis::X), PAL_NONE);
		DrawGroundSprite(SPR_AIRPORT_RUNWAY_CENTRE + to_underlying(Axis::Y), PAL_NONE);
		return;
	}
	uint index = 0;
	const ModularRunway *runway = FindRunwayOver(runways, ti->tile, index);
	if (runway == nullptr || runway->IsDiagonal()) return;

	const Axis runway_axis = DiagDirToAxis(runway->Forward());
	const uint axis = to_underlying(runway_axis);
	DrawGroundSprite(SPR_AIRPORT_RUNWAY_EDGES + axis, PAL_NONE);
	/* On the runway's back edge, so the pole never stands in front of the paint. */
	if (ti->tile == WindsockTile(*runway)) DrawWindsock(ti, runway_axis == Axis::X ? 8 : 0, runway_axis == Axis::X ? 0 : 8);

	const bool first = index == 0;
	const bool last = index + 1 == runway->length;
	if (runway->length >= 2 && (first || last)) {
		const DiagDirection forward = runway->Forward();
		const DiagDirection landing = first ? forward : ReverseDiagDir(forward);
		const uint heading = to_underlying(landing);
		const std::optional<RunwayLetter> letter = GetRunwayLetter(runways, *runway, landing);
		DrawGroundSprite(SPR_AIRPORT_RUNWAY_THRESHOLD + heading, PAL_NONE);
		DrawGroundSprite(SPR_AIRPORT_RUNWAY_NUMBER + heading * 2 + (letter.has_value() ? 1 : 0), PAL_NONE);
		if (letter.has_value()) DrawGroundSprite(SPR_AIRPORT_RUNWAY_LETTER + heading * 3 + to_underlying(*letter), PAL_NONE);
		return;
	}

	DrawGroundSprite(SPR_AIRPORT_RUNWAY_CENTRE + axis, PAL_NONE);
	const bool touchdown = runway->length >= MODULAR_RUNWAY_MIN_LENGTH && (index == 1 || index + 2 == runway->length);
	if (touchdown) DrawGroundSprite(SPR_AIRPORT_RUNWAY_TOUCHDOWN + axis, PAL_NONE);
}

/**
 * Draws a diagonal runway piece: its half of runway paving and edge lines, then the threshold at an end, the number on
 * the next piece in, a parallel runway's letter on the one after and centreline dashes on the rest.
 */
static void DrawDiagonalRunwayMarks(const TileInfo *ti, const std::vector<ModularRunway> &runways, Track track)
{
	const uint half = HalfTrackIndex(track);
	DrawGroundSprite(SPR_AIRPORT_ART_RUNWAY_HALF + half, PAL_NONE);
	DrawGroundSprite(SPR_AIRPORT_DIAG_EDGES + half, PAL_NONE);
	uint index = 0;
	const ModularRunway *runway = FindRunwayOver(runways, ti->tile, index);
	if (runway == nullptr) return;

	if (ti->tile == WindsockTile(*runway)) {
		/* On the grass half, in from its corner, clear of the paint. */
		const TilePoint middle = DiagonalPieceMiddle(track);
		DrawWindsock(ti, static_cast<int8_t>(8 + (8 - middle.x) * 3 / 2), static_cast<int8_t>(8 + (8 - middle.y) * 3 / 2));
	}

	const uint from_end = runway->length - 1 - index;
	const uint from_near_end = std::min(index, from_end);
	const DiagDirection landing = index < from_end ? runway->Forward() : ReverseDiagDir(runway->Forward());
	const uint mark = half * 2 + to_underlying(landing) / 2;
	if (index != from_end && from_near_end == 0) {
		DrawGroundSprite(SPR_AIRPORT_DIAG_THRESHOLD + mark, PAL_NONE);
		return;
	}
	if (index != from_end && from_near_end == 1) {
		DrawGroundSprite(SPR_AIRPORT_DIAG_NUMBER + mark, PAL_NONE);
		return;
	}
	const std::optional<RunwayLetter> letter = index != from_end && from_near_end == 2 ? GetRunwayLetter(runways, *runway, landing) : std::nullopt;
	if (letter.has_value()) {
		DrawGroundSprite(SPR_AIRPORT_DIAG_LETTER + mark * 3 + to_underlying(*letter), PAL_NONE);
		return;
	}
	DrawGroundSprite(SPR_AIRPORT_DIAG_CENTRE + half, PAL_NONE);
}

/** Whether a taxiway's centreline runs out of @p tile towards @p side: into another piece of its airport that meets that edge too. */
static bool IsTaxiArm(TileIndex tile, DiagDirection side)
{
	const TileIndex beside = TileBeside(tile, side);
	if (beside == INVALID_TILE || !IsModularAirportTile(beside) || GetStationIndex(beside) != GetStationIndex(tile)) return false;
	return AirportPieceHasEdge(tile, side) && AirportPieceHasEdge(beside, ReverseDiagDir(side));
}

/** The two tile edges half-tile @p track meets, the lower DiagDirection first. */
static std::array<DiagDirection, 2> HalfTrackEdges(Track track)
{
	const Trackdir dir = TrackToTrackdir(track);
	const DiagDirection a = TrackdirToExitdir(dir);
	const DiagDirection b = TrackdirToExitdir(ReverseTrackdir(dir));
	return {std::min(a, b), std::max(a, b)};
}

/** Whether @p tile is a straight piece of airport @p station, whose ground is paved to its edges or a strip's. */
static bool IsStraightPieceOf(TileIndex tile, StationID station)
{
	return tile != INVALID_TILE && IsModularAirportTile(tile) && GetStationIndex(tile) == station && !IsDiagonalAirportPiece(tile);
}

/** Whether a turn from @p side onto the diagonal piece beside it goes right, as the piece's far edge lies to the right. */
static bool IsBendRight(TileIndex tile, DiagDirection side)
{
	const std::array<DiagDirection, 2> edges = HalfTrackEdges(GetAirportPieceTrack(TileBeside(tile, side)));
	const DiagDirection exit_edge = edges[0] == ReverseDiagDir(side) ? edges[1] : edges[0];
	return exit_edge == ChangeDiagDir(side, DiagDirDiff::Right90);
}

/** Draws a diagonal taxiway piece: half a strip to each edge it joins, a rounded end at one it does not, its centreline and hold lines. */
static void DrawDiagonalTaxiway(const TileInfo *ti, Track track)
{
	const uint half = HalfTrackIndex(track);
	const StationID station = GetStationIndex(ti->tile);
	const std::array<DiagDirection, 2> edges = HalfTrackEdges(track);
	std::array<std::optional<uint>, 2> ends{};
	for (uint i = 0; i < edges.size(); i++) {
		if (!IsTaxiArm(ti->tile, edges[i])) continue;
		/* On to a straight piece the strip and its line bend to meet it square. */
		const uint bent = IsStraightPieceOf(TileBeside(ti->tile, edges[i]), station) ? 1 : 0;
		ends[i] = half * 4 + i * 2 + bent;
	}
	/* All the paving goes down before either half's line, since each half's strip runs on past the piece's middle. */
	for (const std::optional<uint> &end : ends) {
		if (end.has_value()) DrawGroundSprite(SPR_AIRPORT_ART_DIAG_TAXI + *end, PAL_NONE);
	}
	if (!ends[0].has_value() || !ends[1].has_value()) DrawGroundSprite(SPR_AIRPORT_ART_DIAG_TAXI_CAP + half, PAL_NONE);
	for (const std::optional<uint> &end : ends) {
		if (end.has_value()) DrawGroundSprite(SPR_AIRPORT_DIAG_TAXI + *end, PAL_NONE);
	}
	for (uint i = 0; i < edges.size(); i++) {
		if (!IsTaxiArm(ti->tile, edges[i]) || !IsPieceOfStation(TileBeside(ti->tile, edges[i]), station, AirportPiece::Runway)) continue;
		DrawGroundSprite(SPR_AIRPORT_DIAG_HOLD + half * 2 + i, PAL_NONE);
	}
}

/** The arms of a taxiway tile's centreline, by DiagDirection. */
using TaxiArms = std::array<bool, to_underlying(DiagDirection::End)>;

static TaxiArms GetTaxiArms(TileIndex tile)
{
	TaxiArms arms{};
	for (DiagDirection side = DiagDirection::Begin; side < DiagDirection::End; side++) arms[to_underlying(side)] = IsTaxiArm(tile, side);

	/* A taxiway running on beside a runway leads onto it only where it ends, turns or crosses, or every tile would carry a hold line. */
	const StationID station = GetStationIndex(tile);
	for (DiagDirection side = DiagDirection::Begin; side < DiagDirection::End; side++) {
		const TileIndex runway = TileBeside(tile, side);
		if (!arms[to_underlying(side)] || !IsPieceOfStation(runway, station, AirportPiece::Runway)) continue;
		const bool left = arms[to_underlying(ChangeDiagDir(side, DiagDirDiff::Left90))];
		const bool right = arms[to_underlying(ChangeDiagDir(side, DiagDirDiff::Right90))];
		const bool crossing = IsPieceOfStation(TileBeside(runway, side), station, AirportPiece::Taxiway);
		if (left && right && !crossing) arms[to_underlying(side)] = false;
	}
	return arms;
}

/** How a straight taxiway tile's strip meets one of its edges. */
enum class TaxiSide : uint8_t {
	None,      ///< Grass beyond: the strip's edge, or its rounded end.
	Arm,       ///< The strip runs on into another taxiway.
	Throat,    ///< The strip runs into a runway, stand, hangar or fuel farm, widening to the whole edge.
	Band,      ///< No arm, but a paved piece of the airport lies beyond, so the paving reaches the edge.
	BendLeft,  ///< The strip bends left onto a diagonal piece.
	BendRight, ///< The strip bends right onto a diagonal piece.
};

/** The strip and centreline of a straight taxiway tile (docs/airports-look.md Taxiway strip). */
struct TaxiwayShape {
	TaxiArms arms;
	std::array<TaxiSide, to_underlying(DiagDirection::End)> sides;
	std::optional<DiagDirection> turn; ///< The SPR_AIRPORT_TAXI_CURVE frame of a turn between two arms at right angles.
	bool curved;                       ///< Whether the strip follows the turn's arc, rather than meeting a paved corner.
	std::array<bool, to_underlying(DiagDirection::End)> fills; ///< Corners paved whole, by curve frame.

	bool IsJoined(DiagDirection side) const
	{
		const TaxiSide at = this->sides[to_underlying(side)];
		return at == TaxiSide::Arm || at == TaxiSide::Throat;
	}

	bool IsPaved(DiagDirection side) const
	{
		return this->IsJoined(side) || this->sides[to_underlying(side)] == TaxiSide::Band;
	}

	bool IsBend(DiagDirection side) const
	{
		const TaxiSide at = this->sides[to_underlying(side)];
		return at == TaxiSide::BendLeft || at == TaxiSide::BendRight;
	}
};

/** The two edges of corner frame @p corner: behind it and to its right. */
static std::array<DiagDirection, 2> CornerSides(DiagDirection corner)
{
	return {ReverseDiagDir(corner), ChangeDiagDir(corner, DiagDirDiff::Right90)};
}

static TaxiwayShape GetTaxiwayShape(TileIndex tile)
{
	const StationID station = GetStationIndex(tile);
	TaxiwayShape shape{};
	shape.arms = GetTaxiArms(tile);
	bool any_bend = false;
	for (DiagDirection side = DiagDirection::Begin; side < DiagDirection::End; side++) {
		const TileIndex beside = TileBeside(tile, side);
		TaxiSide &at = shape.sides[to_underlying(side)];
		if (shape.arms[to_underlying(side)] && IsDiagonalAirportPiece(beside)) {
			at = IsBendRight(tile, side) ? TaxiSide::BendRight : TaxiSide::BendLeft;
			any_bend = true;
		} else if (shape.arms[to_underlying(side)]) {
			at = IsAirportPieceTile(beside, AirportPiece::Taxiway) ? TaxiSide::Arm : TaxiSide::Throat;
		} else {
			at = IsStraightPieceOf(beside, station) ? TaxiSide::Band : TaxiSide::None;
		}
	}
	for (DiagDirection corner = DiagDirection::Begin; corner < DiagDirection::End; corner++) {
		const auto [behind, right] = CornerSides(corner);
		const TileIndex beside = TileBeside(tile, behind);
		const TileIndex across = beside == INVALID_TILE ? INVALID_TILE : TileBeside(beside, right);
		shape.fills[to_underlying(corner)] = shape.IsPaved(behind) && shape.IsPaved(right) && IsStraightPieceOf(across, station);
	}
	if (std::ranges::count(shape.arms, true) == 2 && !any_bend) {
		for (DiagDirection d = DiagDirection::Begin; d < DiagDirection::End; d++) {
			const auto [behind, right] = CornerSides(d);
			if (shape.arms[to_underlying(behind)] && shape.arms[to_underlying(right)]) shape.turn = d;
		}
	}
	/* A band is paved only from the edge in, so it joins a straight strip across the tile but leaves holes beside an arc. */
	const bool any_band = std::ranges::count(shape.sides, TaxiSide::Band) > 0;
	shape.curved = shape.turn.has_value() && !shape.fills[to_underlying(*shape.turn)] && !any_band;
	return shape;
}

/** Whether a straight taxiway's centreline is one arc joining its edges @p a and @p b. The mover follows it, so it reads only the map. */
bool IsTaxiwayTurn(TileIndex tile, DiagDirection a, DiagDirection b)
{
	const TaxiwayShape shape = GetTaxiwayShape(tile);
	return shape.turn.has_value() && shape.arms[to_underlying(a)] && shape.arms[to_underlying(b)];
}

static void DrawTaxiwayPaving(const TaxiwayShape &shape)
{
	if (shape.curved) {
		DrawGroundSprite(SPR_AIRPORT_ART_TAXI_CURVE + to_underlying(*shape.turn), PAL_NONE);
	} else {
		DrawGroundSprite(SPR_AIRPORT_ART_TAXI_HUB, PAL_NONE);
	}
	for (DiagDirection side = DiagDirection::Begin; side < DiagDirection::End; side++) {
		const uint index = to_underlying(side);
		switch (shape.sides[index]) {
			case TaxiSide::Arm:
			case TaxiSide::Throat:
				if (!shape.curved) DrawGroundSprite(SPR_AIRPORT_ART_TAXI_ARM + index, PAL_NONE);
				if (shape.sides[index] == TaxiSide::Throat) DrawGroundSprite(SPR_AIRPORT_ART_TAXI_FLARE + index, PAL_NONE);
				break;
			case TaxiSide::Band: DrawGroundSprite(SPR_AIRPORT_ART_TAXI_BAND + index, PAL_NONE); break;
			case TaxiSide::BendLeft: DrawGroundSprite(SPR_AIRPORT_ART_TAXI_BEND + index * 2, PAL_NONE); break;
			case TaxiSide::BendRight: DrawGroundSprite(SPR_AIRPORT_ART_TAXI_BEND + index * 2 + 1, PAL_NONE); break;
			default: break;
		}
	}
	for (DiagDirection corner = DiagDirection::Begin; corner < DiagDirection::End; corner++) {
		const auto [behind, right] = CornerSides(corner);
		if (shape.fills[to_underlying(corner)]) {
			DrawGroundSprite(SPR_AIRPORT_ART_TAXI_FILL + to_underlying(corner), PAL_NONE);
		} else if (!shape.curved && shape.IsJoined(behind) && shape.IsJoined(right)) {
			DrawGroundSprite(SPR_AIRPORT_ART_TAXI_FILLET + to_underlying(corner), PAL_NONE);
		}
	}
}

static void DrawTaxiway(const TileInfo *ti)
{
	const TileIndex tile = ti->tile;
	const StationID station = GetStationIndex(tile);
	const TaxiwayShape shape = GetTaxiwayShape(tile);
	DrawTaxiwayPaving(shape);
	if (shape.turn.has_value()) DrawGroundSprite(SPR_AIRPORT_TAXI_CURVE + to_underlying(*shape.turn), PAL_NONE);

	for (DiagDirection side = DiagDirection::Begin; side < DiagDirection::End; side++) {
		const uint index = to_underlying(side);
		if (!shape.arms[index]) continue;
		if (shape.IsBend(side)) {
			DrawGroundSprite(SPR_AIRPORT_TAXI_BEND + index * 2 + (shape.sides[index] == TaxiSide::BendRight ? 1 : 0), PAL_NONE);
		} else if (!shape.turn.has_value()) {
			DrawGroundSprite(SPR_AIRPORT_TAXI_ARM + index, PAL_NONE);
		}
		if (IsPieceOfStation(TileBeside(tile, side), station, AirportPiece::Runway)) DrawGroundSprite(SPR_AIRPORT_TAXI_HOLD + index, PAL_NONE);
	}
}

/**
 * Draws the paint of a modular airport piece over its paving: runway edges, centreline, touchdown bars, threshold
 * stripes and numbers, the windsock, a taxiway's strip, centreline and hold lines, and a stand's lead-in line.
 * @param ti The tile being drawn, a modular airport piece.
 */
void DrawModularAirportMarks(const TileInfo *ti)
{
	if (IsDiagonalAirportPiece(ti->tile)) {
		const Track track = GetAirportPieceTrack(ti->tile);
		if (GetAirportPieceKind(ti->tile) == AirportPiece::Runway) {
			DrawDiagonalRunwayMarks(ti, RunwaysOfAirportAt(ti->tile), track);
		} else {
			DrawDiagonalTaxiway(ti, track);
		}
		return;
	}
	const DiagDirection dir = GetAirportPieceDirection(ti->tile);
	switch (GetAirportPieceKind(ti->tile)) {
		case AirportPiece::Runway:
			DrawRunwayMarks(ti, RunwaysOfAirportAt(ti->tile));
			break;

		case AirportPiece::Taxiway:
			DrawTaxiway(ti);
			break;

		case AirportPiece::Stand:
			DrawGroundSprite(SPR_AIRPORT_STAND_MARK + to_underlying(dir), PAL_NONE);
			break;

		case AirportPiece::Hangar:
		case AirportPiece::FuelFarm:
			/* The taxiway's centreline runs on through the door. */
			DrawGroundSprite(SPR_AIRPORT_TAXI_ARM + to_underlying(dir), PAL_NONE);
			break;

		default:
			break;
	}
}

/** The colours of airfield lights. */
enum class LampColour : uint8_t {
	White, ///< Runway edges and the approach.
	Green, ///< Thresholds and taxiway centrelines.
	Red,   ///< Runway ends.
	Blue,  ///< Taxiway edges.
	End,
};

static constexpr std::array<Colour, to_underlying(LampColour::End)> LAMP_HEAD_COLOURS = {{
	Colour(255, 250, 235), Colour(120, 255, 150), Colour(255, 90, 70), Colour(110, 150, 255),
}};
static constexpr std::array<NightGlowKind, to_underlying(LampColour::End)> LAMP_GLOW_KINDS = {{
	NightGlowKind::AirfieldWhite, NightGlowKind::AirfieldGreen, NightGlowKind::AirfieldRed, NightGlowKind::AirfieldBlue,
}};

/** One airfield light: its place on the tile, its colour, whether its head is two game pixels wide, and whether it casts a pool. */
struct AirportLamp {
	TilePoint at;
	LampColour colour;
	bool large;
	bool pool;
};

/** A tile of approach lights past a runway end, outside its airport. */
struct ApproachTile {
	TileIndex tile;
	Direction heading; ///< Along the runway: NE, SE, SW or NW past a straight one, N, E, S or W past a diagonal one.
	TilePoint at;      ///< Past a diagonal runway, the one light on the tile.
	uint8_t step;      ///< Tiles from a straight runway's end, lights from a diagonal one's, from 1.
	StationID station;

	bool operator<(const ApproachTile &other) const { return this->tile < other.tile; }
};

/** Every approach tile, in tile order. */
static std::vector<ApproachTile> _approach_tiles;

/** What the look last saw of an airport, to redraw what a change moves. */
struct AirportLookState {
	std::vector<ModularRunway> runways;
	std::optional<ModularAirportReach> reach; ///< Filled when the toolbar's marks first draw it.
};
static std::map<StationID, AirportLookState> _airport_looks;

static bool _airport_reach_shown = false;

/** Calls @p lamp for each light on the diagonal piece of @p runway on @p tile, the @p index th from its start. */
template <typename F>
static void ForEachDiagonalRunwayLamp(TileIndex tile, const ModularRunway &runway, uint index, F &&lamp)
{
	const Track track = GetAirportPieceTrack(tile);
	const Direction along = RollHeading(true, runway.Forward());
	/* Edge lights half a piece apart along each edge line, each on the piece whose half it falls in. The next piece's u is
	 * this one's less 16, so pooling at 4 and 20 keeps every other light pooled along the whole runway. */
	for (const int u : {-4, 4, 12, 20}) {
		for (const int v : {-7, 7}) {
			const TilePoint at = DiagonalFramePoint(track, along, u, v);
			if (IsInPieceHalf(track, at)) lamp({at, LampColour::White, true, u == 4 || u == 20});
		}
	}
	const uint from_end = runway.length - 1 - index;
	if (runway.length < 2 || (index != 0 && from_end != 0)) return;

	const DiagDirection landing = index == 0 ? runway.Forward() : ReverseDiagDir(runway.Forward());
	const Direction heading = RollHeading(true, landing);
	const int back = DiagonalBackSide(track, heading);
	for (const int v : {-6, -3, 0, 3, 6}) lamp({DiagonalFramePoint(track, heading, back * v + 1, v), LampColour::Green, true, v == 0});
	for (const int v : {-5, -2, 2, 5}) lamp({DiagonalFramePoint(track, heading, back * v + 3, v), LampColour::Red, false, false});
}

template <typename F>
static void ForEachRunwayLamp(TileIndex tile, F &&lamp)
{
	/* Edge lights would stand in the middle of the other runway. */
	if (!IsDiagonalAirportPiece(tile) && IsRunwayCrossing(tile)) return;
	uint index = 0;
	const ModularRunway *runway = FindRunwayOver(RunwaysOfAirportAt(tile), tile, index);
	if (runway == nullptr) return;
	if (runway->IsDiagonal()) {
		ForEachDiagonalRunwayLamp(tile, *runway, index, lamp);
		return;
	}

	const DiagDirection forward = runway->Forward();
	for (const int u : {4, 12}) {
		for (const int v : {-7, 7}) lamp({FramePoint(forward, u, v), LampColour::White, true, u == 4});
	}
	const bool first = index == 0;
	if (runway->length < 2 || (!first && index + 1 != runway->length)) return;

	const DiagDirection landing = first ? forward : ReverseDiagDir(forward);
	for (const int v : {-6, -3, 0, 3, 6}) lamp({FramePoint(landing, 1, v), LampColour::Green, true, v == 0});
	for (const int v : {-5, -2, 2, 5}) lamp({FramePoint(landing, 3, v), LampColour::Red, false, false});
}

template <typename F>
static void ForEachTaxiwayLamp(TileIndex tile, F &&lamp)
{
	/* Blue lights stand on the strip's edges, half a tile apart and staggered against the green centreline. */
	if (IsDiagonalAirportPiece(tile)) {
		const Track track = GetAirportPieceTrack(tile);
		const Direction along = TrackdirToDirection(TrackToTrackdir(track));
		/* u runs from the entry edge to the exit edge; a half with no arm is the rounded cap, which has no line. */
		const DiagDirection exit_edge = TrackdirToExitdir(TrackToTrackdir(track));
		const std::array<DiagDirection, 2> edges = HalfTrackEdges(track);
		const bool entry_arm = IsTaxiArm(tile, edges[0] == exit_edge ? edges[1] : edges[0]);
		const bool exit_arm = IsTaxiArm(tile, exit_edge);
		lamp({DiagonalFramePoint(track, along, 8, 0), LampColour::Green, false, true});
		if (entry_arm) lamp({DiagonalFramePoint(track, along, 2, 0), LampColour::Green, false, false});
		if (exit_arm) lamp({DiagonalFramePoint(track, along, 14, 0), LampColour::Green, false, false});
		if (!entry_arm && !exit_arm) return;
		for (const int v : {-7, 7}) {
			const TilePoint at = DiagonalFramePoint(track, along, entry_arm ? 4 : 12, v);
			if (IsInPieceHalf(track, at)) lamp({at, LampColour::Blue, true, v < 0});
		}
		return;
	}
	const TaxiwayShape shape = GetTaxiwayShape(tile);
	if (shape.turn.has_value()) {
		/* In the turn's frame, on arcs about its corner at u = 0, v = 8: the centreline's of radius 8, the strip's edges 5 out and in. */
		const DiagDirection turn = *shape.turn;
		lamp({FramePoint(turn, 3, 1), LampColour::Green, false, false});
		lamp({FramePoint(turn, 6, 2), LampColour::Green, false, true});
		lamp({FramePoint(turn, 7, 5), LampColour::Green, false, false});
		if (shape.curved) {
			lamp({FramePoint(turn, 5, -4), LampColour::Blue, true, true});
			lamp({FramePoint(turn, 9, -1), LampColour::Blue, true, false});
			lamp({FramePoint(turn, 12, 3), LampColour::Blue, true, false});
			lamp({FramePoint(turn, 2, 6), LampColour::Blue, true, false});
			return;
		}
	} else if (std::ranges::count(shape.arms, true) > 0) {
		lamp({{8, 8}, LampColour::Green, false, true});
	}

	std::array<TilePoint, 8> blues{};
	uint count = 0;
	for (DiagDirection side = DiagDirection::Begin; side < DiagDirection::End; side++) {
		if (shape.arms[to_underlying(side)] && !shape.turn.has_value()) lamp({FramePoint(side, 12, 0), LampColour::Green, false, false});
		if (shape.sides[to_underlying(side)] != TaxiSide::None) continue;
		for (const int sign : {-1, 1}) {
			/* Beside an arm the edge runs straight on, else it rounds off the end, so the light moves in onto the hub's disc. */
			const DiagDirection towards = ChangeDiagDir(side, sign < 0 ? DiagDirDiff::Left90 : DiagDirDiff::Right90);
			const bool rounded = shape.sides[to_underlying(towards)] == TaxiSide::None;
			const int v = sign * (rounded ? 3 : 4);
			const TilePoint at = FramePoint(side, rounded ? 11 : 13, v);
			if (std::any_of(blues.begin(), blues.begin() + count, [&](const TilePoint &seen) { return seen.x == at.x && seen.y == at.y; })) continue;
			blues[count++] = at;
			lamp({at, LampColour::Blue, true, v < 0});
		}
	}
}

template <typename F>
static void ForEachApproachLamp(const ApproachTile &approach, F &&lamp)
{
	if (!IsDiagonalDirection(approach.heading)) {
		/* Past a diagonal runway: one light on its centreline, the first with its crossbar. */
		lamp({approach.at, LampColour::White, true, approach.step % 2 == 0});
		if (approach.step != 1) return;
		const TileIndexDiffC step = TileIndexDiffCByDir(approach.heading);
		for (const int v : {-6, -3, 3, 6}) lamp({{approach.at.x + v * step.y / 2, approach.at.y - v * step.x / 2}, LampColour::White, true, false});
		return;
	}
	const DiagDirection along = DirToDiagDir(approach.heading);
	lamp({FramePoint(along, 4, 0), LampColour::White, true, false});
	lamp({FramePoint(along, 12, 0), LampColour::White, true, true});
	/* The crossbar about 300 m out, as a real approach light row has it. */
	if (approach.step != 1) return;
	for (const int v : {-6, -3, 3, 6}) lamp({FramePoint(along, 8, v), LampColour::White, true, false});
}

/** Calls @p lamp for each airfield light on @p tile: a runway's or taxiway's, and the approach lights of any runway end before it. */
template <typename F>
static void ForEachAirportLamp(TileIndex tile, F &&lamp)
{
	if (IsModularAirportTile(tile)) {
		switch (GetAirportPieceKind(tile)) {
			case AirportPiece::Runway: ForEachRunwayLamp(tile, lamp); break;
			case AirportPiece::Taxiway: ForEachTaxiwayLamp(tile, lamp); break;
			default: break;
		}
		/* Approach lights stay off every airport, which may have been built after the approach tiles were listed. */
		return;
	}
	if (_approach_tiles.empty()) return;

	const ApproachTile key{tile, Direction::NE, {}, 0, StationID::Invalid()};
	const auto [first, last] = std::equal_range(_approach_tiles.begin(), _approach_tiles.end(), key);
	for (auto it = first; it != last; ++it) ForEachApproachLamp(*it, lamp);
}

/** Where a lamp on @p tile sits in viewport coordinates. */
static Point LampViewportPoint(TileIndex tile, TilePoint at)
{
	const int x = TileX(tile) * TILE_SIZE + at.x;
	const int y = TileY(tile) * TILE_SIZE + at.y;
	return RemapCoords(x, y, GetSlopePixelZ(x, y));
}

/**
 * Adds the lit heads of the airfield lights on @p tile at @p zoom: two game pixels wide, two tall for a large light, in
 * screen pixel blocks zoomed in and a single screen pixel zoomed out. A one pixel head was lost at normal zoom.
 * @return Whether the tile has any.
 */
bool AddAirportLightHeads(TileIndex tile, ZoomLevel zoom, std::vector<NightLitRun> &runs)
{
	const size_t first_run = runs.size();
	const int shift = to_underlying(zoom);
	const int cell = 1 << std::max(0, static_cast<int>(ZOOM_BASE_SHIFT) - shift);
	const bool zoomed_out = shift > static_cast<int>(ZOOM_BASE_SHIFT);
	ForEachAirportLamp(tile, [&](const AirportLamp &lamp) {
		const Point at = LampViewportPoint(tile, lamp.at);
		const int x = at.x & ~(ZOOM_BASE - 1);
		const int y = at.y & ~(ZOOM_BASE - 1);
		const uint8_t length = static_cast<uint8_t>(zoomed_out ? cell : 2 * cell);
		const int rows = lamp.large && !zoomed_out ? 2 * cell : cell;
		const Colour colour = LAMP_HEAD_COLOURS[to_underlying(lamp.colour)];
		for (int row = 0; row < rows; row++) {
			NightLitRun run = {x, y + (row << shift), length, colour};
			run.over = true;
			runs.push_back(run);
		}
	});
	return runs.size() != first_run;
}

/** Adds the ground pools of the airfield lights on @p tile. */
void AddAirportNightGlows(TileIndex tile, std::vector<NightGlow> &glows)
{
	ForEachAirportLamp(tile, [&](const AirportLamp &lamp) {
		if (!lamp.pool) return;
		const Point at = LampViewportPoint(tile, lamp.at);
		glows.push_back({at.x, at.y, LAMP_GLOW_KINDS[to_underlying(lamp.colour)]});
	});
}

/** @p v as a plane on the ground at a modular airport, where a tug or an apron bus can stand by it, else nullptr. A wreck counts, so its redraw clears its props. */
static const Aircraft *GroundModularPlane(const Vehicle *v)
{
	if (v->type != VehicleType::Aircraft) return nullptr;
	const Aircraft *plane = Aircraft::From(v);
	if (!plane->IsNormalAircraft()) return nullptr;
	switch (plane->mod_phase) {
		case ModularPhase::Taxi:
		case ModularPhase::Pushback:
		case ModularPhase::Stand:
			return plane;
		default:
			return nullptr;
	}
}

/**
 * The margin past @p v's sprite a redraw of it covers, so its tug or apron bus redraws with it. A taxiing plane gets
 * it too, since it enters a stand and gets its bus in the same tick as its last move.
 */
int AirportPropMargin(const Vehicle *v)
{
	return GroundModularPlane(v) != nullptr ? AIRPORT_PROP_REACH : 0;
}

/**
 * Half a grounded plane's length in world units, guessed from its sprite's width at normal zoom, which spans its length
 * or its wingspan. A diagonal heading runs 2 pixels across a unit.
 */
static int PlaneHalfLength(const Aircraft *plane)
{
	const int width = plane->sprite_seq_bounds.right - plane->sprite_seq_bounds.left + 1;
	return width / (4 * ZOOM_BASE);
}

/**
 * Adds a prop sprite by a plane in the owner's colours.
 * @param plane The plane.
 * @param sprite The prop's first view, the others following in Direction order.
 * @param facing The way the prop faces.
 * @param dx World units along x from the plane's middle to the prop's.
 * @param dy World units along y from the plane's middle to the prop's.
 * @param before_plane Whether the prop sorts on a box just in front of the plane's instead of its own.
 */
static void AddPlaneProp(const Aircraft *plane, SpriteID sprite, Direction facing, int dx, int dy, bool before_plane)
{
	const int box_x = before_plane ? PROP_FRONT : dx;
	const int box_y = before_plane ? PROP_FRONT : dy;
	const Coord3D<int8_t> box_origin{static_cast<int8_t>(box_x - 1), static_cast<int8_t>(box_y - 1), 0};
	const Coord3D<int8_t> sprite_offset{static_cast<int8_t>(dx - box_x + 1), static_cast<int8_t>(dy - box_y + 1), 0};
	const SpriteBounds bounds{box_origin, {3, 3, 4}, sprite_offset};
	const SpriteID image = sprite + to_underlying(facing);
	AddSortableSpriteToDraw(image, GetCompanyPalette(plane->owner), plane->x_pos, plane->y_pos, plane->z_pos, bounds);
}

/**
 * Adds the props of a plane on the ground at a modular airport: the pushback tug at its nose while it backs off a
 * stand, and the apron bus by its front door while it loads at a remote stand. Both follow the plane's state, so
 * nothing about them is kept.
 */
void AddAirportProps(const Vehicle *v)
{
	const Aircraft *plane = GroundModularPlane(v);
	if (plane == nullptr || v->vehstatus.Any({VehState::Hidden, VehState::Crashed}) || !IsDiagonalDirection(plane->direction)) return;

	const TileIndexDiffC nose = TileIndexDiffCByDir(plane->direction);
	const int half_length = PlaneHalfLength(plane);
	if (plane->mod_phase == ModularPhase::Pushback) {
		/* Under the nose of a plane facing away, the tug's own box would sort it behind the plane, out of sight. */
		const int ahead = half_length - TUG_BACK;
		AddPlaneProp(plane, SPR_AIRPORT_ART_TUG, ReverseDir(plane->direction), nose.x * ahead, nose.y * ahead, true);
		return;
	}

	if (plane->mod_phase != ModularPhase::Stand || !plane->current_order.IsType(OT_LOADING)) return;
	if (!IsAirportPieceTile(plane->tile, AirportPiece::Stand) || !IsRemoteStand(plane->tile)) return;
	const TileIndexDiffC left = TileIndexDiffCByDir(ChangeDir(plane->direction, DirDiff::Left90));
	/* A wing spans the plane's middle third, so the bus's tail stays ahead of half the way to the nose. */
	const int ahead = std::max(half_length - BUS_BACK, half_length / 2 + BUS_HALF_LENGTH);
	const int bus_dx = nose.x * ahead + left.x * BUS_LEFT;
	const int bus_dy = nose.y * ahead + left.y * BUS_LEFT;
	AddPlaneProp(plane, SPR_AIRPORT_ART_APRON_BUS, plane->direction, bus_dx, bus_dy, false);
}

static void MarkLookTileDirty(TileIndex tile)
{
	MarkTileDirtyByTile(tile);
	MarkNightGlowDirty(tile);
}

static void MarkRunwaysDirty(const std::vector<ModularRunway> &runways)
{
	for (const ModularRunway &runway : runways) {
		for (uint i = 0; i < runway.length; i++) MarkLookTileDirty(runway.Tile(i));
	}
}

/** Whether @p tile is on the map. An airport tile stays listed, since drawing skips it and the airport may go. */
static bool IsApproachLightTile(TileIndex tile)
{
	return tile != INVALID_TILE && !IsTileType(tile, TileType::Void);
}

/** Adds the lights past both ends of diagonal @p runway of @p st, each on the tile it falls on, a piece's length apart. */
static void AddDiagonalApproachTiles(const Station *st, const ModularRunway &runway)
{
	for (const DiagDirection landing : {runway.Forward(), ReverseDiagDir(runway.Forward())}) {
		const Direction heading = RollHeading(true, landing);
		const TileIndexDiffC out = TileIndexDiffCByDir(ReverseDir(heading));
		const Point end = AirportPieceCentre(RunwayThresholdTile(runway, landing));
		for (uint step = 1; step <= DIAGONAL_APPROACH_LIGHTS; step++) {
			const int x = end.x + out.x * static_cast<int>(TILE_SIZE / 2 * step);
			const int y = end.y + out.y * static_cast<int>(TILE_SIZE / 2 * step);
			if (x < 0 || y < 0 || x >= static_cast<int>(Map::SizeX() * TILE_SIZE) || y >= static_cast<int>(Map::SizeY() * TILE_SIZE)) break;
			const TileIndex tile = TileVirtXY(x, y);
			if (!IsApproachLightTile(tile)) continue;
			const TilePoint at{x - static_cast<int>(TileX(tile) * TILE_SIZE), y - static_cast<int>(TileY(tile) * TILE_SIZE)};
			_approach_tiles.push_back({tile, heading, at, static_cast<uint8_t>(step), st->index});
			MarkLookTileDirty(tile);
		}
	}
}

/** Adds the approach tiles past both ends of each runway of @p st planes can land on. */
static void AddApproachTiles(const Station *st)
{
	for (const ModularRunway &runway : st->airport.modular.runways) {
		if (!IsModularRunwayLandable(st, runway)) continue;
		if (runway.IsDiagonal()) {
			AddDiagonalApproachTiles(st, runway);
			continue;
		}
		for (const DiagDirection landing : {runway.Forward(), ReverseDiagDir(runway.Forward())}) {
			const TileIndexDiffC out = TileIndexDiffCByDiagDir(ReverseDiagDir(landing));
			const TileIndex threshold = RunwayThresholdTile(runway, landing);
			for (uint step = 1; step <= APPROACH_TILES; step++) {
				const TileIndexDiffC offset = {static_cast<int16_t>(out.x * step), static_cast<int16_t>(out.y * step)};
				const TileIndex tile = AddTileIndexDiffCWrap(threshold, offset);
				if (!IsApproachLightTile(tile)) continue;
				_approach_tiles.push_back({tile, DiagDirToDir(runway.Forward()), {}, static_cast<uint8_t>(step), st->index});
				MarkLookTileDirty(tile);
			}
		}
	}
}

/** Marks the stands and hangars of @p st dirty, since they can carry a reach mark. Its runways are redrawn anyway. */
static void MarkReachTilesDirty(const Station *st)
{
	for (TileIndex tile : st->airport.modular.stands) MarkTileDirtyByTile(tile);
	for (TileIndex tile : st->airport.modular.hangars) MarkTileDirtyByTile(tile);
}

/**
 * Rebuilds the look of @p st's airport after its pieces changed or a save loaded: its approach tiles and its reach
 * marks, and redraws its runways, whose paint and lights depend on the whole runway and its parallels.
 * @param st The station, whose piece lists are up to date.
 */
void UpdateAirportLook(const Station *st)
{
	if (_network_dedicated) return;

	AirportLookState &look = _airport_looks[st->index];
	MarkRunwaysDirty(look.runways);
	look.runways = st->airport.modular.runways;
	look.reach.reset();
	MarkRunwaysDirty(look.runways);
	if (_airport_reach_shown) MarkReachTilesDirty(st);

	std::erase_if(_approach_tiles, [&](const ApproachTile &approach) {
		if (approach.station != st->index) return false;
		MarkLookTileDirty(approach.tile);
		return true;
	});
	AddApproachTiles(st);
	std::stable_sort(_approach_tiles.begin(), _approach_tiles.end());

	const ModularAirportPieces &pieces = st->airport.modular;
	if (pieces.runways.empty() && pieces.stands.empty() && pieces.hangars.empty()) _airport_looks.erase(st->index);
}

/** Forgets every airport's look, for a new game or a load. */
void ClearAirportLook()
{
	_approach_tiles.clear();
	_airport_looks.clear();
}

/** Redraws every windsock after the wind turned. */
void MarkWindsocksDirty()
{
	for (const auto &[station, look] : _airport_looks) {
		for (const ModularRunway &runway : look.runways) MarkTileDirtyByTile(WindsockTile(runway));
	}
}

/** Shows or hides the reach marks of the company's airports, while the airport toolbar is open. */
void SetAirportReachShown(bool shown)
{
	if (_airport_reach_shown == shown) return;
	_airport_reach_shown = shown;
	for (auto &[station, look] : _airport_looks) look.reach.reset();
	MarkWholeScreenDirty();
}

/** The toolbar's reach mark on @p tile, a modular airport piece, or 0. */
static SpriteID GetReachMark(TileIndex tile)
{
	const AirportPiece kind = GetAirportPieceKind(tile);
	if (kind != AirportPiece::Stand && kind != AirportPiece::Hangar && kind != AirportPiece::Runway) return 0;

	const Station *st = Station::GetByTile(tile);
	if (st->owner != _local_company) return 0;
	const auto found = _airport_looks.find(st->index);
	if (found == _airport_looks.end()) return 0;

	AirportLookState &look = found->second;
	if (!look.reach.has_value()) look.reach = GetModularAirportReach(st);
	if (kind == AirportPiece::Runway) return std::ranges::binary_search(look.reach->one_way, tile) ? SPR_AIRPORT_REACH_AMBER : 0;
	return std::ranges::binary_search(look.reach->unreached, tile) ? SPR_AIRPORT_REACH_RED : 0;
}

/** A length tick of the runway drag. */
struct PreviewTick {
	TileIndex tile;
	bool faint;            ///< Past the cursor: the drag is not that long yet.
	Track track;           ///< The half-tile track of a diagonal drag's piece, else INVALID_TRACK.
	ViewportSign sign;
	StringID string;
	uint64_t params[2];
};

/** A gate number over a stand of the terminal drag. */
struct PreviewGate {
	TileIndex tile;
	ViewportSign sign;
	uint number;
};

/** The planes of one runway need, for the tick labels. */
struct PreviewNeed {
	uint8_t need;
	std::vector<EngineID> engines; ///< Shortest name first.
};

/** What the airport toolbar's drag draws on the map. */
struct AirportBuildPreview {
	AirportPreviewKind kind = AirportPreviewKind::None;
	TileIndex start = INVALID_TILE;
	TileIndex end = INVALID_TILE;
	DiagDirection stand_side = DiagDirection::Invalid;
	Track track = INVALID_TRACK;                  ///< The half-tile track a diagonal runway drag starts on.
	DiagDirection along = DiagDirection::Invalid; ///< The runway drag's way from its start.
	std::vector<PreviewNeed> needs;               ///< Filled when a runway drag starts.
	std::vector<PreviewTick> ticks;
	std::vector<TileIndex> strip;                 ///< Approach strip tiles, in tile order.
	std::vector<PreviewGate> gates;
};
static AirportBuildPreview _airport_preview;

/** The planes the local company can buy now, by the runway each needs. */
static std::vector<PreviewNeed> GetPreviewNeeds()
{
	std::map<uint8_t, std::vector<std::pair<size_t, EngineID>>> by_need;
	for (const Engine *e : Engine::IterateType(VehicleType::Aircraft)) {
		if ((e->VehInfo<AircraftVehicleInfo>().subtype & AIR_CTOL) == 0 || !IsEngineBuildable(e->index, VehicleType::Aircraft, _local_company)) continue;
		const size_t name_length = GetString(STR_ENGINE_NAME, e->index).size();
		by_need[GetAircraftRunwayNeed(e->index)].emplace_back(name_length, e->index);
	}

	std::vector<PreviewNeed> needs;
	for (auto &[need, engines] : by_need) {
		std::ranges::stable_sort(engines, {}, &std::pair<size_t, EngineID>::first);
		PreviewNeed &entry = needs.emplace_back(need);
		for (const auto &[length, engine] : engines) entry.engines.push_back(engine);
	}
	return needs;
}

/** Fills @p sign to centre over viewport point @p at in the small font. */
static void PlaceLabel(ViewportSign &sign, Point at, StringID string, uint64_t param_1, uint64_t param_2)
{
	const std::string text = GetString(string, param_1, param_2);
	const int width = GetStringBoundingBox(text, FontSize::Small).width;
	sign.center = at.x;
	sign.top = at.y;
	sign.width_small = static_cast<uint16_t>(WidgetDimensions::scaled.fullbevel.left + Align(width, 2) + WidgetDimensions::scaled.fullbevel.right);
	sign.width_normal = sign.width_small;
}

/** The viewport point of map pixel @p at. */
static Point MapPixelPoint(Point at)
{
	return RemapCoords(at.x, at.y, GetSlopePixelZ(std::min<int>(at.x, Map::MaxX() * TILE_SIZE), std::min<int>(at.y, Map::MaxY() * TILE_SIZE)));
}

/** The viewport point of the middle of @p tile's edge towards @p side, or its centre for an invalid side. */
static Point TileEdgePoint(TileIndex tile, DiagDirection side)
{
	const TileIndexDiffC step = IsValidDiagDirection(side) ? TileIndexDiffCByDiagDir(side) : TileIndexDiffC{0, 0};
	const int x = TileX(tile) * TILE_SIZE + TILE_SIZE / 2 + step.x * static_cast<int>(TILE_SIZE / 2);
	const int y = TileY(tile) * TILE_SIZE + TILE_SIZE / 2 + step.y * static_cast<int>(TILE_SIZE / 2);
	return MapPixelPoint({x, y});
}

/** The local company's modular airport a drag over @p area would join: the first one beside it, or nullptr. */
static const Station *FindPreviewAirport(const TileArea &area)
{
	const TileArea ring = TileArea(area).Expand(1);
	for (TileIndex tile : ring) {
		if (!IsModularAirportTile(tile)) continue;
		const Station *st = Station::GetByTile(tile);
		if (st->owner == _local_company) return st;
	}
	return nullptr;
}

/** Fills the label of @p tick, which marks the length the planes of @p need want, over viewport point @p at. */
static void LabelTick(PreviewTick &tick, const PreviewNeed &need, Point at)
{
	const size_t more = need.engines.size() - 1;
	tick.string = more == 0 ? STR_AIRPORT_PREVIEW_TICK_ONE : (more == 1 ? STR_AIRPORT_PREVIEW_TICK_TWO : STR_AIRPORT_PREVIEW_TICK_MORE);
	tick.params[0] = need.engines[0].base();
	tick.params[1] = more == 0 ? 0 : (more == 1 ? need.engines[1].base() : more);
	at.y -= 14 * ZOOM_BASE;
	PlaceLabel(tick.sign, at, tick.string, tick.params[0], tick.params[1]);
}

/**
 * Lifts tick labels that would touch an earlier one above it, the shortest need staying lowest. Spaced as drawn one
 * zoom out, where labels take the most room, so they keep apart at every zoom that shows them.
 */
static void SpreadTickLabels(std::vector<PreviewTick> &ticks)
{
	const int gap = ScaleByZoom(1, ZoomLevel::Out2x);
	const int height = ScaleByZoom(WidgetDimensions::scaled.fullbevel.top + GetCharacterHeight(FontSize::Small) + WidgetDimensions::scaled.fullbevel.bottom, ZoomLevel::Out2x);
	std::vector<Rect> placed;
	for (PreviewTick &tick : ticks) {
		const int half_width = ScaleByZoom(tick.sign.width_small, ZoomLevel::Out2x) / 2;
		Rect box{tick.sign.center - half_width, tick.sign.top, tick.sign.center + half_width, tick.sign.top + height};
		for (;;) {
			const auto touches = [&](const Rect &other) {
				return box.left < other.right + gap && other.left < box.right + gap && box.top < other.bottom + gap && other.top < box.bottom + gap;
			};
			const auto hit = std::ranges::find_if(placed, touches);
			if (hit == placed.end()) break;
			box.top = hit->top - height - gap;
			box.bottom = box.top + height;
		}
		tick.sign.top = box.top;
		placed.push_back(box);
	}
}

/** Up to @p count pieces of a diagonal run from @p start, its first piece heading @p dir, as far as the map goes. */
static std::vector<std::pair<TileIndex, Track>> WalkDiagonalRun(TileIndex start, Trackdir dir, size_t count)
{
	std::vector<std::pair<TileIndex, Track>> walk;
	TileIndex tile = start;
	while (walk.size() < count) {
		walk.emplace_back(tile, TrackdirToTrack(dir));
		tile = AddTileIndexDiffCWrap(tile, TileIndexDiffCByDiagDir(TrackdirToExitdir(dir)));
		if (tile == INVALID_TILE) break;
		dir = NextTrackdir(dir);
	}
	return walk;
}

/** The runway drag along half-tile tracks: ticks on the pieces each plane's need takes, approach strips past both ends. */
static void BuildDiagonalRunwayPreview(AirportBuildPreview &preview)
{
	const std::vector<std::pair<TileIndex, Track>> run = GetHalfTileRun(preview.start, preview.track, preview.end);
	if (run.empty()) return;

	Trackdir dir = TrackToTrackdir(run.front().second);
	if (run.size() > 1 && AddTileIndexDiffCWrap(run[0].first, TileIndexDiffCByDiagDir(TrackdirToExitdir(dir))) != run[1].first) dir = ReverseTrackdir(dir);
	size_t longest = run.size();
	for (const PreviewNeed &need : preview.needs) longest = std::max<size_t>(longest, RunwayPiecesFor(true, need.need));
	const std::vector<std::pair<TileIndex, Track>> walk = WalkDiagonalRun(preview.start, dir, longest);

	for (const PreviewNeed &need : preview.needs) {
		const size_t pieces = RunwayPiecesFor(true, need.need);
		if (pieces > walk.size()) continue;
		const auto &[tile, track] = walk[pieces - 1];
		PreviewTick &tick = preview.ticks.emplace_back(tile, run.size() < pieces, track);
		LabelTick(tick, need, MapPixelPoint(AirportPieceCentre(tile, track)));
	}
	SpreadTickLabels(preview.ticks);

	const Direction heading = TrackdirToDirection(dir);
	const auto add_strip_tile = [&](TileIndex tile) { preview.strip.push_back(tile); };
	ForEachApproachStripTile(AirportPieceCentre(run.front().first, run.front().second), ReverseDir(heading), add_strip_tile);
	ForEachApproachStripTile(AirportPieceCentre(run.back().first, run.back().second), heading, add_strip_tile);
}

static void BuildRunwayPreview(AirportBuildPreview &preview)
{
	if (IsHalfTileTrack(preview.track)) {
		BuildDiagonalRunwayPreview(preview);
		return;
	}
	preview.along = DiagdirBetweenTiles(preview.start, preview.end);
	if (!IsValidDiagDirection(preview.along)) return;
	const uint length = DistanceManhattan(preview.start, preview.end) + 1;
	const TileIndexDiffC step = TileIndexDiffCByDiagDir(preview.along);

	for (const PreviewNeed &need : preview.needs) {
		const TileIndexDiffC offset = {static_cast<int16_t>(step.x * (need.need - 1)), static_cast<int16_t>(step.y * (need.need - 1))};
		const TileIndex tile = AddTileIndexDiffCWrap(preview.start, offset);
		if (tile == INVALID_TILE) continue;

		PreviewTick &tick = preview.ticks.emplace_back(tile, length < need.need, INVALID_TRACK);
		LabelTick(tick, need, TileEdgePoint(tile, preview.along));
	}
	SpreadTickLabels(preview.ticks);

	/* A drag that extends a runway of the airport it joins makes one longer runway, whose strips sit past its far ends. */
	const Station *st = FindPreviewAirport(TileArea(preview.start, preview.end));
	const Axis axis = DiagDirToAxis(preview.along);
	const auto extends_runway = [&](TileIndex tile) {
		return st != nullptr && IsPieceOfStation(tile, st->index, AirportPiece::Runway) && HasTrack(GetRunwayPieceTracks(tile), AxisToTrack(axis));
	};
	TileIndex first = preview.start;
	while (extends_runway(TileBeside(first, ReverseDiagDir(preview.along)))) first = TileBeside(first, ReverseDiagDir(preview.along));
	TileIndex last = preview.end;
	while (extends_runway(TileBeside(last, preview.along))) last = TileBeside(last, preview.along);

	const auto add_strip_tile = [&](TileIndex tile) { preview.strip.push_back(tile); };
	ForEachApproachStripTile(AirportPieceCentre(first, INVALID_TRACK), DiagDirToDir(ReverseDiagDir(preview.along)), add_strip_tile);
	ForEachApproachStripTile(AirportPieceCentre(last, INVALID_TRACK), DiagDirToDir(preview.along), add_strip_tile);
}

static void BuildTerminalPreview(AirportBuildPreview &preview)
{
	if (!IsValidDiagDirection(preview.stand_side)) return;
	std::vector<TileIndex> stands;
	for (TileIndex tile : TileArea(preview.start, preview.end)) {
		const TileIndex stand = TileBeside(tile, preview.stand_side);
		if (stand != INVALID_TILE) stands.push_back(stand);
	}
	if (stands.empty()) return;

	TileArea area(preview.start, preview.end);
	for (TileIndex stand : stands) area.Add(stand);
	const Station *st = FindPreviewAirport(area);

	/* Gates count in the order the airport keeps its stands, the tile order. */
	std::vector<TileIndex> all = stands;
	if (st != nullptr) all.insert(all.end(), st->airport.modular.stands.begin(), st->airport.modular.stands.end());
	std::ranges::sort(all);
	all.erase(std::ranges::unique(all).begin(), all.end());
	for (TileIndex stand : stands) {
		const uint number = static_cast<uint>(std::ranges::lower_bound(all, stand) - all.begin()) + 1;
		PreviewGate &gate = preview.gates.emplace_back(stand, ViewportSign{}, number);
		Point at = TileEdgePoint(stand, DiagDirection::Invalid);
		at.y -= 4 * ZOOM_BASE;
		PlaceLabel(gate.sign, at, STR_AIRPORT_PREVIEW_GATE, number, 0);
	}
}

static void MarkPreviewDirty(const AirportBuildPreview &preview)
{
	for (const PreviewTick &tick : preview.ticks) {
		/* A tick sprite reaches a few pixels past its own tile. */
		MarkTileDirtyByTile(tick.tile);
		for (DiagDirection side = DiagDirection::Begin; side < DiagDirection::End; side++) {
			const TileIndex beside = TileAddByDiagDir(tick.tile, side);
			if (IsValidTile(beside)) MarkTileDirtyByTile(beside);
		}
		tick.sign.MarkDirty(ZoomLevel::Out2x);
	}
	for (TileIndex tile : preview.strip) MarkTileDirtyByTile(tile);
	for (const PreviewGate &gate : preview.gates) gate.sign.MarkDirty(ZoomLevel::Out2x);
}

/**
 * Sets what the airport toolbar's drag shows: length ticks and approach strips for a runway, gate numbers for a terminal.
 * @param kind What is dragged, None to clear.
 * @param start The drag's first tile.
 * @param end The drag's tile under the cursor, before a terminal's stand row widens it.
 * @param stand_side The side a terminal's stands go on.
 * @param track The half-tile track a diagonal runway drag starts on, else INVALID_TRACK or a straight one.
 */
void SetAirportBuildPreview(AirportPreviewKind kind, TileIndex start, TileIndex end, DiagDirection stand_side, Track track)
{
	AirportBuildPreview &preview = _airport_preview;
	const Track half_track = IsHalfTileTrack(track) ? track : INVALID_TRACK;
	if (kind == preview.kind && start == preview.start && end == preview.end && stand_side == preview.stand_side && half_track == preview.track) return;

	MarkPreviewDirty(preview);
	std::vector<PreviewNeed> needs = kind == AirportPreviewKind::Runway && preview.kind == AirportPreviewKind::Runway ? std::move(preview.needs) : std::vector<PreviewNeed>{};
	preview = {};
	if (kind == AirportPreviewKind::None) return;

	preview.kind = kind;
	preview.start = start;
	preview.end = end;
	preview.stand_side = stand_side;
	preview.track = half_track;
	if (kind == AirportPreviewKind::Runway) {
		preview.needs = needs.empty() ? GetPreviewNeeds() : std::move(needs);
		BuildRunwayPreview(preview);
		std::ranges::sort(preview.strip);
		preview.strip.erase(std::ranges::unique(preview.strip).begin(), preview.strip.end());
	} else {
		BuildTerminalPreview(preview);
	}
	MarkPreviewDirty(preview);
}

/** Whether @p tile lies in an approach strip of the runway being dragged, so a house on it draws tinted. */
bool IsAirportApproachStripTile(TileIndex tile)
{
	return _airport_preview.kind == AirportPreviewKind::Runway && std::ranges::binary_search(_airport_preview.strip, tile);
}

/**
 * Draws the airport toolbar's marks on a tile: the runway drag's length ticks and approach strips, and the reach marks
 * of the company's airports while the toolbar is open.
 * @param ti The tile being drawn.
 */
void DrawAirportBuildMarks(const TileInfo *ti)
{
	const AirportBuildPreview &preview = _airport_preview;
	if (preview.kind == AirportPreviewKind::Runway) {
		const int z = GetSlopeMaxPixelZ(ti->tileh);
		for (const PreviewTick &tick : preview.ticks) {
			if (tick.tile != ti->tile) continue;
			const uint faint = tick.faint ? 1 : 0;
			const SpriteID sprite = IsHalfTileTrack(tick.track) ? SPR_AIRPORT_DIAG_TICK + HalfTrackIndex(tick.track) * 2 + faint : SPR_AIRPORT_LENGTH_TICK + to_underlying(preview.along) * 2 + faint;
			DrawSelectionSprite(sprite, PAL_NONE, ti, z, FoundationPart::Normal);
		}
		if (IsAirportApproachStripTile(ti->tile)) {
			const uint slope = SlopeToSpriteOffset(RemoveHalftileSlope(ti->tileh));
			DrawSelectionSprite(SPR_COVERAGE_WASH + slope, PALETTE_SEL_TILE_BLUE, ti, 0, FoundationPart::Normal);
		}
	}

	if (!_airport_reach_shown || !IsModularAirportTile(ti->tile)) return;
	const SpriteID mark = GetReachMark(ti->tile);
	if (mark != 0) DrawSelectionSprite(mark, PAL_NONE, ti, 0, FoundationPart::Normal);
}

/**
 * The length of an airport piece drag in whole runway tiles, as the runway rules and the drag's ticks count it, a
 * diagonal piece counting DIAGONAL_PIECE_TENTHS of a tile.
 * @param track The drag's track: TRACK_X or TRACK_Y along a straight drag, else a half-tile one.
 * @param start The drag's first tile.
 * @param end The drag's tile under the cursor.
 * @return The length, or nothing for a single piece or an end off the drag's line.
 */
std::optional<uint> GetAirportDragTiles(Track track, TileIndex start, TileIndex end)
{
	if (!IsHalfTileTrack(track)) {
		const uint tiles = DistanceManhattan(start, end) + 1;
		if (tiles == 1) return std::nullopt;
		return tiles;
	}
	const size_t pieces = GetHalfTileRun(start, track, end).size();
	if (pieces <= 1) return std::nullopt;
	return static_cast<uint>(pieces * DIAGONAL_PIECE_TENTHS / 10);
}

/** Adds the drag's tick labels and gate numbers to a viewport drawn at @p dpi, at normal zoom and one out. */
void AddAirportBuildLabels(ViewportDrawerDynamic *vdd, const DrawPixelInfo *dpi)
{
	if (_airport_preview.kind == AirportPreviewKind::None || dpi->zoom > ZoomLevel::Out2x) return;

	const ViewportStringFlags flags{ViewportStringFlag::Small, ViewportStringFlag::Shadow, ViewportStringFlag::TextColour};
	for (const PreviewTick &tick : _airport_preview.ticks) {
		ViewportAddString(vdd, dpi, &tick.sign, flags, tick.string, tick.params[0], tick.params[1], tick.faint ? Colours::Grey : Colours::Yellow);
	}
	for (const PreviewGate &gate : _airport_preview.gates) {
		ViewportAddString(vdd, dpi, &gate.sign, flags, STR_AIRPORT_PREVIEW_GATE, gate.number, 0, Colours::White);
	}
}
