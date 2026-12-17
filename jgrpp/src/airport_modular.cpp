/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file airport_modular.cpp Airports built piece by piece: the build and remove commands, the cached piece lists and the placeholder look. */

#include "stdafx.h"
#include "airport_modular.h"
#include "half_tile_run.h"
#include "airport_look.h"
#include "airport_trial.h"
#include "aircraft.h"
#include "aircraft_modular.h"
#include "bridge_map.h"
#include "command_func.h"
#include "company_base.h"
#include "company_func.h"
#include "core/random_func.hpp"
#include "direction_func.h"
#include "engine_base.h"
#include "gfx_func.h"
#include "landscape.h"
#include "landscape_cmd.h"
#include "openttd.h"
#include "order_backup.h"
#include "order_func.h"
#include "peeps/peep.h"
#include "peeps/peep_line.h"
#include "sprite.h"
#include "station_base.h"
#include "station_cmd.h"
#include "station_func.h"
#include "strings_func.h"
#include "terraform_cmd.h"
#include "tile_cmd.h"
#include "town.h"
#include "vehicle_func.h"
#include "viewport_func.h"
#include "water_map.h"
#include "window_func.h"
#include "zoning.h"
#include "3rdparty/cpp-btree/btree_map.h"

#include "table/airporttile_ids.h"
#include "table/sprites.h"
#include "table/strings.h"

#include <algorithm>
#include <array>
#include <optional>

#include "safeguards.h"

extern uint8_t GetAirportNoiseLevelForDistance(const struct AirportSpec *as, uint distance);

void ModularAirportPieces::Clear()
{
	this->runways.clear();
	this->terminals.clear();
	this->stands.clear();
	this->hangars.clear();
	this->fuel_farms.clear();
	this->longest_runway = 0;
	this->usable = false;
	this->hangar_runway = 0;
}

static constexpr uint32_t WIND_TURN_MIN_TICKS = PEEP_TICKS_PER_DAY;     ///< The shortest time the wind keeps its direction.
static constexpr uint32_t WIND_TURN_MAX_TICKS = PEEP_TICKS_PER_DAY * 4; ///< The longest time the wind keeps its direction.

AirportWind _airport_wind;

/** Starts a new game's wind, which turns on the first tick. */
void ResetAirportWind()
{
	_airport_wind = {};
}

/** The runway lines planes can roll along, each by its forward roll: straight along X and Y, diagonal across the screen and down it. */
static constexpr std::array<std::pair<bool, DiagDirection>, 4> RUNWAY_LINES = {{
	{false, DiagDirection::SW}, {false, DiagDirection::SE}, {true, DiagDirection::SE}, {true, DiagDirection::SW},
}};

/** Whether planes roll forward along a runway line into the wind. A wind straight across counts as one compass point further clockwise. */
static bool WindRollsForward(bool diagonal, DiagDirection forward)
{
	const Direction heading = RollHeading(diagonal, forward);
	for (Direction from : {_airport_wind.from, ChangeDir(_airport_wind.from, DirDiff::Right45)}) {
		const uint off = to_underlying(DirDifference(from, heading));
		if (off <= 1 || off == 7) return true;
		if (off >= 3 && off <= 5) return false;
	}
	NOT_REACHED();
}

/**
 * Sets the wind and lets the planes in the air aim for the runway ends that suit it.
 * @param from Where the wind blows from.
 * @param ticks_left The ticks until it turns.
 */
void SetAirportWind(Direction from, uint32_t ticks_left)
{
	const auto rolls = [] {
		std::array<bool, RUNWAY_LINES.size()> forward;
		for (size_t i = 0; i < RUNWAY_LINES.size(); i++) forward[i] = WindRollsForward(RUNWAY_LINES[i].first, RUNWAY_LINES[i].second);
		return forward;
	};
	const auto rolls_before = rolls();
	const bool turned = from != _airport_wind.from;
	_airport_wind.from = from;
	_airport_wind.ticks_left = ticks_left;
	if (turned) MarkWindsocksDirty();
	if (rolls() != rolls_before) OnAirportWindTurned();
}

/** Counts the wind down each game tick and turns it one or two compass points either way when its time is up. */
void RunAirportWind()
{
	if (_game_mode != GameMode::Normal) return;

	if (_airport_wind.ticks_left > 0) {
		_airport_wind.ticks_left--;
		return;
	}

	const uint32_t r = Random();
	const uint points = 1 + GB(r, 0, 1);
	const DirDiff turn = static_cast<DirDiff>(HasBit(r, 1) ? points : to_underlying(Direction::End) - points);
	const uint32_t ticks = WIND_TURN_MIN_TICKS + RandomRange(WIND_TURN_MAX_TICKS - WIND_TURN_MIN_TICKS + 1);
	SetAirportWind(ChangeDir(_airport_wind.from, turn), ticks);
}

/**
 * The way planes roll down a runway, into the wind.
 * @param runway The runway.
 * @return The roll a plane takes to land and to take off.
 */
DiagDirection GetRunwayWindRoll(const ModularRunway &runway)
{
	const DiagDirection forward = runway.Forward();
	return WindRollsForward(runway.IsDiagonal(), forward) ? forward : ReverseDiagDir(forward);
}

/** The roll from the start of the runway to its end: a straight runway's axis, a diagonal one heading east or south. */
DiagDirection ModularRunway::Forward() const
{
	switch (this->track) {
		case TRACK_X: return DiagDirection::SW;
		case TRACK_Y: return DiagDirection::SE;
		case TRACK_UPPER:
		case TRACK_LOWER: return DiagDirection::SE;
		default: return DiagDirection::SW;
	}
}

/** The step off a diagonal piece on @p track to the next piece of its run, heading east or south. */
static TileIndexDiffC DiagonalRunStep(Track track)
{
	return TileIndexDiffCByDiagDir(TrackdirToExitdir(TrackToTrackdir(track)));
}

/** The piece @p index pieces from the runway's start. */
TileIndex ModularRunway::Tile(uint index) const
{
	if (!this->IsDiagonal()) return this->start + TileOffsByDiagDir(this->Forward()) * static_cast<int>(index);

	const TileIndexDiffC first = DiagonalRunStep(this->track);
	const TileIndexDiffC second = DiagonalRunStep(static_cast<Track>(this->track ^ 1));
	const int pairs = static_cast<int>(index / 2);
	const int odd = static_cast<int>(index % 2);
	return TileXY(TileX(this->start) + pairs * (first.x + second.x) + odd * first.x, TileY(this->start) + pairs * (first.y + second.y) + odd * first.y);
}

/** The place of @p tile along the runway counted from its start, or -1 when it lies off it. */
int ModularRunway::IndexOf(TileIndex tile) const
{
	const int dx = static_cast<int>(TileX(tile)) - static_cast<int>(TileX(this->start));
	const int dy = static_cast<int>(TileY(tile)) - static_cast<int>(TileY(this->start));
	if (!this->IsDiagonal()) {
		const int along = this->track == TRACK_X ? dx : dy;
		const int across = this->track == TRACK_X ? dy : dx;
		return across == 0 && along >= 0 && along < this->length ? along : -1;
	}

	/* A pair of pieces always steps one tile in y, and one tile back in x across the screen or forward in x down it. */
	const TileIndexDiffC first = DiagonalRunStep(this->track);
	const TileIndexDiffC second = DiagonalRunStep(static_cast<Track>(this->track ^ 1));
	const int pair_x = first.x + second.x;
	for (int odd = 0; odd < 2; odd++) {
		const int pairs = dy - odd * first.y;
		if (dx - odd * first.x != pairs * pair_x) continue;
		const int index = 2 * pairs + odd;
		if (index >= 0 && index < this->length) return index;
	}
	return -1;
}

/** The runway's length in whole tiles, a diagonal piece counting DIAGONAL_PIECE_TENTHS of one. */
uint8_t ModularRunway::Tiles() const
{
	return this->IsDiagonal() ? static_cast<uint8_t>(this->length * DIAGONAL_PIECE_TENTHS / 10) : this->length;
}

/** The pieces of a runway, diagonal or straight, that make @p tiles whole tiles of it. */
uint8_t RunwayPiecesFor(bool diagonal, uint8_t tiles)
{
	return diagonal ? static_cast<uint8_t>(CeilDiv(tiles * 10, DIAGONAL_PIECE_TENTHS)) : tiles;
}

/** Whether a piece on @p track passes on across @p edge: a straight one along its axis, a half-tile one across the two edges its track meets. */
static bool PieceTrackHasEdge(Track track, DiagDirection edge)
{
	if (!IsHalfTileTrack(track)) return AxisToTrack(DiagDirToAxis(edge)) == track;
	const Trackdir dir = TrackToTrackdir(track);
	return TrackdirToExitdir(dir) == edge || TrackdirToExitdir(ReverseTrackdir(dir)) == edge;
}

/**
 * Whether the piece on @p tile joins a neighbour across its @p edge: a diagonal piece across the two edges its track meets,
 * a straight taxiway or runway across all four, a stand across its back and a hangar or fuel farm across its door.
 * @param tile A modular airport tile.
 * @param edge The tile edge.
 * @return True when a plane can pass that edge.
 */
bool AirportPieceHasEdge(TileIndex tile, DiagDirection edge)
{
	if (IsDiagonalAirportPiece(tile)) return PieceTrackHasEdge(GetAirportPieceTrack(tile), edge);
	switch (GetAirportPieceKind(tile)) {
		case AirportPiece::Runway:
		case AirportPiece::Taxiway: return true;
		case AirportPiece::Stand: return edge == ReverseDiagDir(GetAirportPieceDirection(tile));
		case AirportPiece::Hangar:
		case AirportPiece::FuelFarm: return edge == GetAirportPieceDirection(tile);
		default: return false;
	}
}

/** The middle of the piece on @p tile in map pixels: the tile's middle, or for a diagonal piece the middle of its half-tile track. */
Point AirportPieceCentre(TileIndex tile)
{
	const bool diagonal = IsModularAirportTile(tile) && IsDiagonalAirportPiece(tile);
	return AirportPieceCentre(tile, diagonal ? GetAirportPieceTrack(tile) : INVALID_TRACK);
}

/** The middle of a piece on @p tile lying on @p track, in map pixels: the tile's middle unless the track is a half-tile one. */
Point AirportPieceCentre(TileIndex tile, Track track)
{
	Point centre{static_cast<int>(TileX(tile) * TILE_SIZE + TILE_SIZE / 2), static_cast<int>(TileY(tile) * TILE_SIZE + TILE_SIZE / 2)};
	if (!IsHalfTileTrack(track)) return centre;

	/* The track's middle lies a quarter tile from the tile's middle, towards the corner it runs round. */
	const Trackdir dir = TrackToTrackdir(track);
	const TileIndexDiffC a = TileIndexDiffCByDiagDir(TrackdirToExitdir(dir));
	const TileIndexDiffC b = TileIndexDiffCByDiagDir(TrackdirToExitdir(ReverseTrackdir(dir)));
	centre.x += (a.x + b.x) * static_cast<int>(TILE_SIZE) / 4;
	centre.y += (a.y + b.y) * static_cast<int>(TILE_SIZE) / 4;
	return centre;
}

/**
 * The runway a plane needs to land and to take off. No NewGRF property carries it, so it follows the plane's class and top speed:
 * a small plane needs 4 tiles under 600 km/h and 7 from there, a large one 9 tiles under 950 km/h and 10 from there.
 * @param engine The plane's engine.
 * @return The runway's length in tiles.
 */
uint8_t GetAircraftRunwayNeed(EngineID engine)
{
	const Engine *e = Engine::Get(engine);
	const uint max_speed = e->GetDisplayMaxSpeed();
	if ((e->VehInfo<AircraftVehicleInfo>().subtype & AIR_FAST) != 0) return max_speed < 950 ? 9 : 10;
	return max_speed < 600 ? MODULAR_RUNWAY_MIN_LENGTH : 7;
}

/**
 * Whether a plane cannot use a modular airport only because no runway joined to a stand is long enough for it.
 * @param engine The plane's engine.
 * @param st The station.
 * @return True when planes with a shorter roll can use the airport and this one cannot.
 */
bool IsModularRunwayTooShort(EngineID engine, const Station *st)
{
	const Engine *e = Engine::GetIfValid(engine);
	if (e == nullptr || e->type != VehicleType::Aircraft || (e->VehInfo<AircraftVehicleInfo>().subtype & AIR_CTOL) == 0) return false;
	if (!st->airport.IsModular() || !st->airport.modular.usable) return false;
	return st->airport.modular.longest_runway < GetAircraftRunwayNeed(engine);
}

/**
 * Whether a plane can be sent to or leave a hangar of an airport: at a modular airport a runway joined to a hangar must be long enough for it.
 * @param engine The plane's engine.
 * @param st The station.
 * @return True when the airport has a hangar this plane can use.
 */
bool CanAircraftUseHangar(EngineID engine, const Station *st)
{
	if (!st->airport.HasHangar()) return false;
	return !st->airport.IsModular() || st->airport.modular.hangar_runway >= GetAircraftRunwayNeed(engine);
}

/**
 * The tracks a runway piece lies on: X or Y for a straight one, both where two runways cross, else its half-tile track.
 * @param tile A modular airport runway tile.
 * @return The tracks.
 */
TrackBits GetRunwayPieceTracks(TileIndex tile)
{
	if (IsDiagonalAirportPiece(tile)) return TrackToTrackBits(GetAirportPieceTrack(tile));
	if (IsRunwayCrossing(tile)) return TRACK_BIT_CROSS;
	return AxisToTrackBits(DiagDirToAxis(GetAirportPieceDirection(tile)));
}

/** Whether @p tile is a runway piece of @p station on @p track. */
static bool IsRunwayTileOf(StationID station, TileIndex tile, Track track)
{
	if (!IsValidTile(tile) || !IsAirportPieceTile(tile, AirportPiece::Runway)) return false;
	return GetStationIndex(tile) == station && HasTrack(GetRunwayPieceTracks(tile), track);
}

/** The tile of the next runway piece after a piece on @p track, and the track it must lie on to carry the run on. */
static std::pair<TileIndex, Track> NextRunwayPiece(TileIndex tile, Track track, bool forward)
{
	if (!IsHalfTileTrack(track)) {
		const DiagDirection along = AxisToDiagDir(track == TRACK_X ? Axis::X : Axis::Y);
		return {TileAddByDiagDir(tile, forward ? along : ReverseDiagDir(along)), track};
	}
	const Trackdir dir = forward ? TrackToTrackdir(track) : ReverseTrackdir(TrackToTrackdir(track));
	return {TileAddByDiagDir(tile, TrackdirToExitdir(dir)), static_cast<Track>(track ^ 1)};
}

/** Adds the runways of @p station that start on its runway piece @p tile. */
static void AddRunwaysFrom(StationID station, TileIndex tile, std::vector<ModularRunway> &runways)
{
	for (Track track : SetTrackBitIterator(GetRunwayPieceTracks(tile))) {
		const auto [before, before_track] = NextRunwayPiece(tile, track, false);
		if (IsRunwayTileOf(station, before, before_track)) continue;

		uint8_t length = 1;
		for (auto next = NextRunwayPiece(tile, track, true); IsRunwayTileOf(station, next.first, next.second); next = NextRunwayPiece(next.first, next.second, true)) {
			length++;
		}
		runways.push_back({tile, track, length});
	}
}

/**
 * Fills the piece lists of a station's modular airport from the map, and empties them for any other station.
 * @param st The station.
 */
void RebuildModularAirportPieces(Station *st)
{
	ModularAirportPieces &pieces = st->airport.modular;
	pieces.Clear();
	if (!st->airport.IsModular()) return;

	for (TileIndex tile : st->airport) {
		if (!st->TileBelongsToAirport(tile)) continue;

		switch (GetAirportPieceKind(tile)) {
			case AirportPiece::Runway: AddRunwaysFrom(st->index, tile, pieces.runways); break;
			case AirportPiece::Terminal: pieces.terminals.push_back(tile); break;
			case AirportPiece::Stand: pieces.stands.push_back(tile); break;
			case AirportPiece::Hangar: pieces.hangars.push_back(tile); break;
			case AirportPiece::FuelFarm: pieces.fuel_farms.push_back(tile); break;
			default: break;
		}
	}
	pieces.longest_runway = ModularAirportLongestRunway(st, false);
	pieces.usable = pieces.longest_runway >= MODULAR_RUNWAY_MIN_LENGTH;
	pieces.hangar_runway = pieces.usable ? ModularAirportLongestRunway(st, true) : 0;
}

/** Fills a modular airport's piece lists after its pieces changed, and drops the orders to a hangar planes can no longer reach. */
static void RefreshModularAirportPieces(Station *st)
{
	const bool had_hangar = st->airport.HasHangar();
	RebuildModularAirportPieces(st);
	OnPeepFuelFarmsChanged(st);
	if (had_hangar && !st->airport.HasHangar()) RemoveOrderFromAllVehicles(OT_GOTO_DEPOT, st->index, true);
	UpdateAirportLook(st);
}

/** Fills every modular airport's piece lists after a save loads. */
void AfterLoadModularAirports()
{
	ClearAirportLook();
	for (Station *st : Station::Iterate()) {
		RebuildModularAirportPieces(st);
		UpdateAirportLook(st);
	}
	AfterLoadModularAircraftHolds();
}

/**
 * The land info name of a piece.
 * @param kind The piece's kind.
 * @return The string naming it.
 */
StringID GetAirportPieceName(AirportPiece kind)
{
	static constexpr std::array<StringID, to_underlying(AirportPiece::End)> names = {
		STR_LAI_STATION_DESCRIPTION_AIRPORT_RUNWAY,
		STR_LAI_STATION_DESCRIPTION_AIRPORT_TAXIWAY,
		STR_LAI_STATION_DESCRIPTION_AIRPORT_TERMINAL,
		STR_LAI_STATION_DESCRIPTION_AIRPORT_STAND,
		STR_LAI_STATION_DESCRIPTION_AIRCRAFT_HANGAR,
		STR_LAI_STATION_DESCRIPTION_AIRPORT_FUEL_FARM,
	};
	return names[to_underlying(kind)];
}

/** The piece of the same airport beside @p tile towards @p dir, or INVALID_TILE. */
static TileIndex PieceBeside(TileIndex tile, DiagDirection dir)
{
	const TileIndex beside = TileAddByDiagDir(tile, dir);
	if (!IsValidTile(beside) || !IsModularAirportTile(beside)) return INVALID_TILE;
	return GetStationIndex(beside) == GetStationIndex(tile) ? beside : INVALID_TILE;
}

/** What a stand meets at its nose. */
enum class StandFront : uint8_t {
	Open, ///< No terminal of its airport, so an apron bus boards it.
	Gate, ///< A terminal whose stands face it, so a jet bridge reaches it.
	Wall, ///< A terminal's landside or end wall, which no piece build leaves in front of a stand.
};

/** What a stand nosing @p nose meets in a terminal whose stands face @p terminal_side, INVALID for no terminal. */
static StandFront StandFrontOf(DiagDirection nose, DiagDirection terminal_side)
{
	if (!IsValidDiagDirection(terminal_side)) return StandFront::Open;
	return terminal_side == ReverseDiagDir(nose) ? StandFront::Gate : StandFront::Wall;
}

/** The stand side of the terminal of @p station beside @p tile towards @p dir, or INVALID when no such terminal is there. */
static DiagDirection TerminalSideBeside(TileIndex tile, DiagDirection dir, StationID station)
{
	const TileIndex beside = TileAddByDiagDir(tile, dir);
	if (!IsValidTile(beside) || !IsAirportPieceTile(beside, AirportPiece::Terminal) || GetStationIndex(beside) != station) return DiagDirection::Invalid;
	return GetAirportPieceDirection(beside);
}

/** What the stand on @p tile meets at its nose. */
static StandFront GetStandFront(TileIndex tile)
{
	const DiagDirection nose = GetAirportPieceDirection(tile);
	return StandFrontOf(nose, TerminalSideBeside(tile, nose, GetStationIndex(tile)));
}

/**
 * A building of the airport art, in its owner's company colour. Its box is where the building stands on the tile, and
 * its sprite stays anchored at the tile's north corner, as airport_grf.py cuts it.
 */
static constexpr DrawTileSeqStruct ArtBuilding(int8_t x, int8_t y, int8_t z, uint8_t size_x, uint8_t size_y, uint8_t size_z, SpriteID sprite)
{
	DrawTileSeqStruct seq(x, y, z, size_x, size_y, size_z, {sprite | (1U << PALETTE_MODIFIER_COLOUR), PAL_NONE});
	seq.offset = {static_cast<int8_t>(-x), static_cast<int8_t>(-y), static_cast<int8_t>(-z)};
	return seq;
}

/** The art sprite of a terminal row's @p part for the stand side @p side. */
static constexpr SpriteID ArtSideSprite(SpriteID part, DiagDirection side)
{
	return part + to_underlying(side) * AIRPORT_ART_SIDE_STRIDE;
}

/** A terminal tile, by stand side. The box runs from the landside canopy to the airside wall, short of the stand. */
static const std::array<DrawTileSeqStruct, to_underlying(DiagDirection::End)> _art_terminals = {{
	ArtBuilding(2, 0, 0, 14, 16, 20, ArtSideSprite(SPR_AIRPORT_ART_TERMINAL, DiagDirection::NE)),
	ArtBuilding(0, 0, 0, 16, 14, 20, ArtSideSprite(SPR_AIRPORT_ART_TERMINAL, DiagDirection::SE)),
	ArtBuilding(0, 0, 0, 14, 16, 20, ArtSideSprite(SPR_AIRPORT_ART_TERMINAL, DiagDirection::SW)),
	ArtBuilding(0, 2, 0, 16, 14, 20, ArtSideSprite(SPR_AIRPORT_ART_TERMINAL, DiagDirection::NW)),
}};

/** A row's end on the camera's side, by stand side: the end building, then the tower on its roof in a box above it. */
static const std::array<std::array<DrawTileSeqStruct, 2>, to_underlying(DiagDirection::End)> _art_terminal_ends = {{
	{{ArtBuilding(2, 0, 0, 14, 16, 20, ArtSideSprite(SPR_AIRPORT_ART_TERMINAL_END, DiagDirection::NE)),
		ArtBuilding(6, 9, 20, 7, 6, 26, ArtSideSprite(SPR_AIRPORT_ART_TOWER, DiagDirection::NE))}},
	{{ArtBuilding(0, 0, 0, 16, 14, 20, ArtSideSprite(SPR_AIRPORT_ART_TERMINAL_END, DiagDirection::SE)),
		ArtBuilding(9, 3, 20, 6, 7, 26, ArtSideSprite(SPR_AIRPORT_ART_TOWER, DiagDirection::SE))}},
	{{ArtBuilding(0, 0, 0, 14, 16, 20, ArtSideSprite(SPR_AIRPORT_ART_TERMINAL_END, DiagDirection::SW)),
		ArtBuilding(3, 9, 20, 7, 6, 26, ArtSideSprite(SPR_AIRPORT_ART_TOWER, DiagDirection::SW))}},
	{{ArtBuilding(0, 2, 0, 16, 14, 20, ArtSideSprite(SPR_AIRPORT_ART_TERMINAL_END, DiagDirection::NW)),
		ArtBuilding(9, 6, 20, 6, 7, 26, ArtSideSprite(SPR_AIRPORT_ART_TOWER, DiagDirection::NW))}},
}};

/** A stand's jet bridge, by its terminal's stand side. It runs from the terminal's wall beside the plane's nose. */
static const std::array<DrawTileSeqStruct, to_underlying(DiagDirection::End)> _art_jet_bridges = {{
	ArtBuilding(4, 0, 0, 14, 6, 11, ArtSideSprite(SPR_AIRPORT_ART_JET_BRIDGE, DiagDirection::NE)),
	ArtBuilding(0, -2, 0, 6, 14, 11, ArtSideSprite(SPR_AIRPORT_ART_JET_BRIDGE, DiagDirection::SE)),
	ArtBuilding(-2, 0, 0, 14, 6, 11, ArtSideSprite(SPR_AIRPORT_ART_JET_BRIDGE, DiagDirection::SW)),
	ArtBuilding(0, 4, 0, 6, 14, 11, ArtSideSprite(SPR_AIRPORT_ART_JET_BRIDGE, DiagDirection::NW)),
}};

/**
 * A hangar, by its door. A door facing the camera keeps the box out of the tile's front 5 units, so a plane in the
 * doorway draws over the hangar, while one passing its side still sorts behind it.
 */
static const std::array<DrawTileSeqStruct, to_underlying(DiagDirection::End)> _art_hangars = {{
	ArtBuilding(1, 1, 0, 14, 14, 20, SPR_AIRPORT_ART_HANGAR + to_underlying(DiagDirection::NE)),
	ArtBuilding(1, 1, 0, 14, 10, 20, SPR_AIRPORT_ART_HANGAR + to_underlying(DiagDirection::SE)),
	ArtBuilding(1, 1, 0, 10, 14, 20, SPR_AIRPORT_ART_HANGAR + to_underlying(DiagDirection::SW)),
	ArtBuilding(1, 1, 0, 14, 14, 20, SPR_AIRPORT_ART_HANGAR + to_underlying(DiagDirection::NW)),
}};

static const std::array<DrawTileSeqStruct, 1> _art_fuel_farm = {{
	ArtBuilding(1, 1, 0, 14, 14, 9, SPR_AIRPORT_ART_FUEL_FARM),
}};

static const DrawTileSpriteSpan _piece_runway{{SPR_AIRPORT_ART_RUNWAY, PAL_NONE}};
static const DrawTileSpriteSpan _piece_apron{{SPR_AIRPORT_ART_APRON, PAL_NONE}};
static const DrawTileSpriteSpan _piece_fuel_farm{{SPR_AIRPORT_ART_APRON, PAL_NONE}, _art_fuel_farm};
/** A taxiway's or diagonal piece's ground: the land's grass, snow or desert, which airport_look.cpp paves. */
static const DrawTileSpriteSpan _piece_grass{{SPR_FLAT_GRASS_TILE, PAL_NONE}};
static const DrawTileSpriteSpan _piece_snow_desert{{SPR_FLAT_SNOW_DESERT_TILE, PAL_NONE}};

/** The land's ground under a piece paved only in part, as other station tiles on grass pick it. */
static const DrawTileSprites *GetAirportLandLayout(TileIndex tile)
{
	bool snow_desert = false;
	switch (_settings_game.game_creation.landscape) {
		case LandscapeType::Arctic: snow_desert = static_cast<uint>(GetTilePixelZ(tile)) > GetSnowLine() * TILE_HEIGHT; break;
		case LandscapeType::Tropic: snow_desert = GetTropicZone(tile) == TropicZone::Desert; break;
		default: break;
	}
	return snow_desert ? &_piece_snow_desert : &_piece_grass;
}

/** Per DiagDirection: a terminal tile, a row's end, a stand with a jet bridge by its terminal's side, and a hangar. */
struct ArtSideLayouts {
	std::array<DrawTileSpriteSpan, to_underlying(DiagDirection::End)> terminals;
	std::array<DrawTileSpriteSpan, to_underlying(DiagDirection::End)> terminal_ends;
	std::array<DrawTileSpriteSpan, to_underlying(DiagDirection::End)> bridges;
	std::array<DrawTileSpriteSpan, to_underlying(DiagDirection::End)> hangars;

	ArtSideLayouts()
	{
		for (DiagDirection side = DiagDirection::Begin; side < DiagDirection::End; side++) {
			const uint8_t index = to_underlying(side);
			const PalSpriteID terminal_ground{SPR_AIRPORT_ART_TERMINAL_GROUND + index, PAL_NONE};
			const PalSpriteID apron{SPR_AIRPORT_ART_APRON, PAL_NONE};
			this->terminals[index] = {terminal_ground, std::span(&_art_terminals[index], 1)};
			this->terminal_ends[index] = {terminal_ground, _art_terminal_ends[index]};
			this->bridges[index] = {apron, std::span(&_art_jet_bridges[index], 1)};
			this->hangars[index] = {apron, std::span(&_art_hangars[index], 1)};
		}
	}
};

static const ArtSideLayouts _art_side_layouts;

/** Whether the terminal on @p tile ends its row on the camera's side, where the end piece and the tower go. */
static bool IsTerminalRowEnd(TileIndex tile)
{
	const DiagDirection side = GetAirportPieceDirection(tile);
	const DiagDirection towards_camera = DiagDirToAxis(side) == Axis::X ? DiagDirection::SE : DiagDirection::SW;
	const TileIndex next = PieceBeside(tile, towards_camera);
	return next == INVALID_TILE || !IsAirportPieceTile(next, AirportPiece::Terminal) || GetAirportPieceDirection(next) != side;
}

/** Whether the stand on @p tile noses into a terminal whose stands face it, so a jet bridge reaches it. */
static bool HasJetBridge(TileIndex tile)
{
	return GetStandFront(tile) == StandFront::Gate;
}

/**
 * The look of a piece below its paint, from the airport art (docs/sets-airport.md). airport_look.cpp draws the paint
 * and a taxiway's strip.
 * @param tile A modular airport tile.
 * @return The ground and buildings to draw.
 */
const DrawTileSprites *GetAirportPieceLayout(TileIndex tile)
{
	if (IsDiagonalAirportPiece(tile)) return GetAirportLandLayout(tile);
	const DiagDirection dir = GetAirportPieceDirection(tile);
	const uint8_t index = to_underlying(dir);

	switch (GetAirportPieceKind(tile)) {
		case AirportPiece::Runway:
			return &_piece_runway;

		case AirportPiece::Terminal:
			return IsTerminalRowEnd(tile) ? &_art_side_layouts.terminal_ends[index] : &_art_side_layouts.terminals[index];

		case AirportPiece::Stand:
			return HasJetBridge(tile) ? &_art_side_layouts.bridges[to_underlying(ReverseDiagDir(dir))] : &_piece_apron;

		case AirportPiece::Hangar:
			return &_art_side_layouts.hangars[index];

		case AirportPiece::FuelFarm:
			return &_piece_fuel_farm;

		case AirportPiece::Taxiway:
			return GetAirportLandLayout(tile);

		default:
			return &_piece_apron;
	}
}

/** What a piece's art covers on screen in viewport coordinates: ground and buildings, as the sprites' own sizes give it. */
static Rect AirportPieceScreenRect(TileIndex tile)
{
	const Point corner = RemapCoords(TileX(tile) * TILE_SIZE, TileY(tile) * TILE_SIZE, GetTileMaxPixelZ(tile));
	Rect covered{corner.x, corner.y, corner.x, corner.y};
	auto add_sprite = [&](SpriteID sprite) {
		Point offset;
		const Dimension size = GetSpriteSize(GB(sprite, 0, SPRITE_WIDTH), &offset, ZoomLevel::Min);
		covered.left = std::min(covered.left, corner.x + offset.x);
		covered.top = std::min(covered.top, corner.y + offset.y);
		covered.right = std::max(covered.right, corner.x + static_cast<int>(size.width));
		covered.bottom = std::max(covered.bottom, corner.y + static_cast<int>(size.height));
	};
	const DrawTileSprites *layout = GetAirportPieceLayout(tile);
	add_sprite(layout->ground.sprite);
	for (const DrawTileSeqStruct &seq : layout->GetSequence()) add_sprite(seq.image.sprite);
	return covered;
}

/**
 * Where a modular airport's station sign goes, so it covers none of the airport's buildings at normal zoom. It is centred on
 * the terminals, just under or just over every piece in the sign's width, whichever is nearer them. Only the client's
 * viewport reads it. It follows from the map, so every client finds the same place after a build, a load or a join.
 * @param st The station, with a modular airport.
 * @param half_width Half the sign's width at normal zoom, in viewport coordinates.
 * @param height The sign's height at normal zoom, in viewport coordinates.
 * @return The middle of the sign's top edge, in viewport coordinates.
 */
Point ModularAirportSignPoint(const Station *st, int half_width, int height)
{
	std::vector<Rect> pieces;
	Rect terminals{INT_MAX, INT_MAX, INT_MIN, INT_MIN};
	Rect airside = terminals;
	for (TileIndex tile : st->airport) {
		if (!st->TileBelongsToAirport(tile)) continue;
		const Rect covered = AirportPieceScreenRect(tile);
		pieces.push_back(covered);
		Rect &bounds = IsAirportPieceTile(tile, AirportPiece::Terminal) ? terminals : airside;
		bounds.left = std::min(bounds.left, covered.left);
		bounds.top = std::min(bounds.top, covered.top);
		bounds.right = std::max(bounds.right, covered.right);
		bounds.bottom = std::max(bounds.bottom, covered.bottom);
	}
	const Rect &anchor = terminals.left <= terminals.right ? terminals : airside;
	const int centre = (anchor.left + anchor.right) / 2;
	const int middle = (anchor.top + anchor.bottom) / 2;

	const int gap = 2 * ZOOM_BASE;
	int below = middle;
	int above = middle;
	for (const Rect &covered : pieces) {
		if (covered.right < centre - half_width - gap || covered.left > centre + half_width + gap) continue;
		below = std::max(below, covered.bottom);
		above = std::min(above, covered.top);
	}
	const int below_top = below + gap;
	const int above_top = above - gap - height;
	const bool under = below_top - middle <= middle - above_top - height;
	return {centre, under ? below_top : above_top};
}

/** Keeps the town nearest to the tiles it is given, the lower index winning a tie. */
struct NearestTownSearch {
	Town *nearest = nullptr;
	uint mindist = UINT_MAX - 1;

	void Add(TileIndex tile)
	{
		Town *t = CalcClosestTownFromTile(tile, this->mindist + 1);
		if (t == nullptr) return;

		const uint dist = DistanceManhattan(t->xy, tile);
		if (dist == this->mindist && this->nearest != nullptr && t->index < this->nearest->index) this->nearest = t;
		if (dist < this->mindist) {
			this->nearest = t;
			this->mindist = dist;
		}
	}
};

/**
 * The town nearest to a runway end of a modular airport, which hears its noise. Without a runway its first piece stands in.
 * @param st A station with a modular airport.
 * @param[out] mindist The distance from that town to the nearest runway end.
 * @return The town.
 */
Town *ModularAirportGetNearestTown(const Station *st, uint &mindist)
{
	NearestTownSearch search;
	for (const ModularRunway &runway : st->airport.modular.runways) {
		search.Add(runway.start);
		search.Add(runway.Tile(runway.length - 1));
	}
	if (st->airport.modular.runways.empty()) search.Add(*AirportTileIterator(st));
	mindist = search.mindist;
	return search.nearest;
}

/** Rating points each home under a company's approach strips costs it with the home's town (REDESIGN.md Airport tool). */
static constexpr int NOISE_RATING_PER_HOME = 10;
/** The most a company's approach strips take from its rating with one town, half a rating band. */
static constexpr int NOISE_RATING_CAP = 100;

/**
 * The houses of @p town under the approach strips past both ends of each runway planes use at @p st, each named by its north tile, in tile
 * order without repeats. A house of several tiles counts once.
 */
static std::vector<TileIndex> GetNoisyHomes(const Station *st, TownID town)
{
	std::vector<TileIndex> homes;
	for (const ModularRunway &runway : st->airport.modular.runways) {
		const size_t before = homes.size();
		const DiagDirection along = runway.Forward();
		const TileIndex last = runway.Tile(runway.length - 1);
		const auto add_home = [&](TileIndex tile) {
			if (!IsTileType(tile, TileType::House) || GetTownIndex(tile) != town) return;
			HouseID house = GetHouseType(tile);
			homes.push_back(tile + GetHouseNorthPart(house));
		};
		ForEachApproachStripTile(AirportPieceCentre(runway.start), RollHeading(runway.IsDiagonal(), ReverseDiagDir(along)), add_home);
		ForEachApproachStripTile(AirportPieceCentre(last), RollHeading(runway.IsDiagonal(), along), add_home);
		/* The taxi search runs only for a runway over homes. Planes land either way into the wind, so both ends count. */
		if (homes.size() != before && !IsModularRunwayLandable(st, runway)) homes.resize(before);
	}
	std::ranges::sort(homes);
	homes.erase(std::ranges::unique(homes).begin(), homes.end());
	return homes;
}

/** Whether @p st is a modular airport of a company, whose runways can be heard. */
static bool IsHeardAirport(const Station *st)
{
	return st->airport.tile != INVALID_TILE && st->airport.IsModular() && Company::IsValidID(st->owner);
}

/**
 * The modular airports whose approach strips pass over homes of @p town. It reads only the map and the cached runways, so a server and a joined
 * client count the same.
 * @param town The town.
 * @return One entry per airport, in station index order.
 */
std::vector<AirportNoise> GetTownAirportNoise(const Town *town)
{
	std::vector<AirportNoise> noise;
	for (const Station *st : Station::Iterate()) {
		if (!IsHeardAirport(st)) continue;
		const uint homes = static_cast<uint>(GetNoisyHomes(st, town->index).size());
		if (homes != 0) noise.push_back({st->index, st->owner, homes});
	}
	return noise;
}

/**
 * Sets the rating points the approach strips of each company's airports take with @p town, and marks each company with points heard, in
 * one pass over the stations. A home under two strips of a company counts once.
 */
void AddTownAirportNoise(const Town *town, TownStationCompanies &companies)
{
	TypedIndexContainer<std::array<std::vector<TileIndex>, MAX_COMPANIES>, CompanyID> homes{};
	for (const Station *st : Station::Iterate()) {
		if (!IsHeardAirport(st)) continue;
		const std::vector<TileIndex> airport_homes = GetNoisyHomes(st, town->index);
		std::vector<TileIndex> &owner_homes = homes[st->owner];
		owner_homes.insert(owner_homes.end(), airport_homes.begin(), airport_homes.end());
	}

	for (CompanyID company = CompanyID::Begin(); company < MAX_COMPANIES; ++company) {
		std::vector<TileIndex> &owner_homes = homes[company];
		if (owner_homes.empty()) continue;
		std::ranges::sort(owner_homes);
		const auto repeats = std::ranges::unique(owner_homes);
		const int count = static_cast<int>(repeats.begin() - owner_homes.begin());
		companies.noise[company] = std::min(count * NOISE_RATING_PER_HOME, NOISE_RATING_CAP);
		companies.heard.Set(company);
	}
}

/** Whether the stand on @p tile is remote: no jet bridge reaches its nose, so an apron bus boards it. */
bool IsRemoteStand(TileIndex tile)
{
	return GetStandFront(tile) != StandFront::Gate;
}

/** One tile of a build drag: what goes there, and whether a taxiway tile there turns into it. */
struct PlannedPiece {
	TileIndex tile;
	AirportPiece kind;
	DiagDirection dir;
	Track track = INVALID_TRACK; ///< The half-tile track of a diagonal runway or taxiway piece.
	bool convert = false;
	bool cross = false; ///< A straight runway piece laid across a runway on the other axis, so the tile becomes a crossing.
};

/** Whether @p tile holds a piece of @p kind owned by the current company. */
static bool IsOwnPiece(TileIndex tile, AirportPiece kind)
{
	return IsValidTile(tile) && IsAirportPieceTile(tile, kind) && IsTileOwner(tile, _current_company);
}

/** The direction from @p tile to the nearest own taxiway within @p reach tiles, a taxiway beside it first, else INVALID. */
static DiagDirection DirectionToNearestTaxiway(TileIndex tile, int reach)
{
	DiagDirection best = DiagDirection::Invalid;
	uint best_dist = UINT_MAX;

	for (int dy = -reach; dy <= reach; dy++) {
		for (int dx = -reach; dx <= reach; dx++) {
			const TileIndex other = TileAddWrap(tile, dx, dy);
			if (other == INVALID_TILE || !IsOwnPiece(other, AirportPiece::Taxiway)) continue;

			const uint dist = DistanceManhattan(tile, other);
			if (dist == 0 || dist >= best_dist) continue;
			const DiagDirection towards = abs(dx) >= abs(dy) ? (dx < 0 ? DiagDirection::NE : DiagDirection::SW) : (dy < 0 ? DiagDirection::NW : DiagDirection::SE);
			/* A diagonal taxiway beside the tile joins only across the two edges its track meets. */
			if (dist == 1 && !AirportPieceHasEdge(other, ReverseDiagDir(towards))) continue;
			best_dist = dist;
			best = towards;
		}
	}
	return best;
}

/** The nose direction of a stand left to the game: at a terminal beside it, else away from a taxiway, else across its row. */
static DiagDirection PickStandNose(TileIndex tile, Axis row)
{
	auto front = [tile](DiagDirection nose) {
		const TileIndex ahead = TileAddByDiagDir(tile, nose);
		return StandFrontOf(nose, IsOwnPiece(ahead, AirportPiece::Terminal) ? GetAirportPieceDirection(ahead) : DiagDirection::Invalid);
	};
	for (DiagDirection side = DiagDirection::Begin; side < DiagDirection::End; side++) {
		if (front(side) == StandFront::Gate) return side;
	}
	for (DiagDirection side = DiagDirection::Begin; side < DiagDirection::End; side++) {
		const DiagDirection away = ReverseDiagDir(side);
		const TileIndex behind = TileAddByDiagDir(tile, side);
		if (IsOwnPiece(behind, AirportPiece::Taxiway) && AirportPieceHasEdge(behind, away) && front(away) == StandFront::Open) return away;
	}
	const DiagDirection across = row == Axis::Y ? DiagDirection::NE : DiagDirection::NW;
	return front(across) == StandFront::Open ? across : ReverseDiagDir(across);
}

/**
 * The side of a terminal row its stands go on: towards the nearest taxiway past the stand row, else the nearest runway, else the south.
 * @param start One end of the building row.
 * @param end The other end.
 * @return The side.
 */
DiagDirection PickTerminalStandSide(TileIndex start, TileIndex end)
{
	static constexpr int REACH = 8;
	const TileArea row(start, end);
	const bool along_x = row.w > 1;
	const bool along_y = row.h > 1;

	for (AirportPiece wanted : {AirportPiece::Taxiway, AirportPiece::Runway}) {
		DiagDirection best = DiagDirection::Invalid;
		int best_dist = REACH + 1;
		for (DiagDirection side = DiagDirection::Begin; side < DiagDirection::End; side++) {
			if (along_x && DiagDirToAxis(side) == Axis::X) continue;
			if (along_y && DiagDirToAxis(side) == Axis::Y) continue;

			const TileIndexDiffC step = TileIndexDiffCByDiagDir(side);
			for (TileIndex tile : row) {
				for (int dist = 2; dist < best_dist; dist++) {
					const TileIndex other = TileAddWrap(tile, step.x * dist, step.y * dist);
					if (other == INVALID_TILE || !IsOwnPiece(other, wanted)) continue;
					best = side;
					best_dist = dist;
				}
			}
		}
		if (best != DiagDirection::Invalid) return best;
	}
	return along_y ? DiagDirection::SW : DiagDirection::SE;
}

/**
 * Redraws the airport tiles up to two steps from @p tile, since a taxiway's hold line reads past the runway beside it,
 * and the four across its corners, whose taxiway paving fills a corner towards a paved tile.
 */
static void MarkAirportNeighboursDirty(TileIndex tile)
{
	for (DiagDirection side = DiagDirection::Begin; side < DiagDirection::End; side++) {
		const TileIndex beside = TileAddByDiagDir(tile, side);
		if (!IsValidTile(beside)) continue;
		if (IsModularAirportTile(beside)) MarkTileDirtyByTile(beside);
		for (const TileIndex further : {TileAddByDiagDir(beside, side), TileAddByDiagDir(beside, ChangeDiagDir(side, DiagDirDiff::Right90))}) {
			if (IsValidTile(further) && IsModularAirportTile(further)) MarkTileDirtyByTile(further);
		}
	}
}

/** The error @p message about @p tile, which a held drag marks red. */
static CommandCost ErrorAt(TileIndex tile, StringID message)
{
	CommandCost error(message);
	error.SetTile(tile);
	return error;
}

/**
 * Lists the tiles a build drag covers and what goes on each.
 * @param start The tile the drag began on.
 * @param end The tile it ended on.
 * @param kind The piece being built.
 * @param dir The direction asked for, or INVALID to let the game pick.
 * @param track The half-tile track of the first piece of a diagonal runway or taxiway, else INVALID_TRACK.
 * @param[out] plan The pieces, in drag order.
 * @return An error for a drag the kind cannot take.
 */
static CommandCost PlanAirportPieces(TileIndex start, TileIndex end, AirportPiece kind, DiagDirection dir, Track track, std::vector<PlannedPiece> &plan)
{
	if (IsHalfTileTrack(track)) {
		if (kind != AirportPiece::Runway && kind != AirportPiece::Taxiway) return CMD_ERROR;
		const std::vector<std::pair<TileIndex, Track>> run = GetHalfTileRun(start, track, end);
		if (run.empty()) return CMD_ERROR;

		TileArea area;
		for (const auto &[tile, piece_track] : run) {
			if (!IsValidTile(tile)) return ErrorAt(tile, STR_ERROR_TOO_CLOSE_TO_EDGE_OF_MAP);
			area.Add(tile);
			plan.push_back({tile, kind, DiagDirection::NE, piece_track});
		}
		if (area.w > MODULAR_AIRPORT_MAX_SPAN || area.h > MODULAR_AIRPORT_MAX_SPAN) return CommandCost(STR_ERROR_AIRPORT_TOO_WIDE);
		return CommandCost();
	}
	if (track != INVALID_TRACK) return CMD_ERROR;
	if (TileX(start) != TileX(end) && TileY(start) != TileY(end)) return CMD_ERROR;

	const TileArea line(start, end);
	if (line.w > MODULAR_AIRPORT_MAX_SPAN || line.h > MODULAR_AIRPORT_MAX_SPAN) return CommandCost(STR_ERROR_AIRPORT_TOO_WIDE);
	for (TileIndex tile : line) {
		if (!IsValidTile(tile)) return ErrorAt(tile, STR_ERROR_TOO_CLOSE_TO_EDGE_OF_MAP);
	}
	const bool single = line.w == 1 && line.h == 1;
	const Axis line_axis = line.w > 1 ? Axis::X : Axis::Y;
	const bool dir_given = IsValidDiagDirection(dir);

	switch (kind) {
		case AirportPiece::Runway: {
			const Axis axis = single && dir_given ? DiagDirToAxis(dir) : line_axis;
			for (TileIndex tile : line) plan.push_back({tile, kind, AxisToDiagDir(axis)});
			break;
		}

		case AirportPiece::Taxiway:
			for (TileIndex tile : line) plan.push_back({tile, kind, DiagDirection::NE});
			break;

		case AirportPiece::Terminal:
			if (!dir_given) return CMD_ERROR;
			if (!single && DiagDirToAxis(dir) == line_axis) return CMD_ERROR;
			for (TileIndex tile : line) {
				plan.push_back({tile, kind, dir});
				plan.push_back({TileAddByDiagDir(tile, dir), AirportPiece::Stand, ReverseDiagDir(dir)});
			}
			break;

		case AirportPiece::Stand:
			for (TileIndex tile : line) plan.push_back({tile, kind, dir_given ? dir : PickStandNose(tile, line_axis)});
			break;

		case AirportPiece::Hangar:
		case AirportPiece::FuelFarm: {
			if (!single) return CMD_ERROR;
			DiagDirection door = dir_given ? dir : DirectionToNearestTaxiway(start, 8);
			if (door == DiagDirection::Invalid) door = DiagDirection::SE;
			plan.push_back({start, kind, door});
			break;
		}

		default:
			return CMD_ERROR;
	}
	return CommandCost();
}

/**
 * Drops the tiles of a drag that already hold what it builds, and refuses a drag over a piece it cannot replace.
 * @param[in,out] plan The drag's pieces, left with those to build.
 * @param[out] under The stations of the modular airports the drag runs over, each once.
 * @return An error for a piece in the way.
 */
static CommandCost ScreenPlannedPieces(std::vector<PlannedPiece> &plan, std::vector<Station *> &under)
{
	std::vector<PlannedPiece> build;
	for (PlannedPiece &piece : plan) {
		if (!IsValidTile(piece.tile)) return CommandCost(STR_ERROR_TOO_CLOSE_TO_EDGE_OF_MAP);
		if (IsBridgeAbove(piece.tile)) return ErrorAt(piece.tile, STR_ERROR_MUST_DEMOLISH_BRIDGE_FIRST);
		if (HasTileWaterGround(piece.tile)) return ErrorAt(piece.tile, STR_ERROR_CAN_T_BUILD_ON_WATER);
		if (!IsModularAirportTile(piece.tile)) {
			build.push_back(piece);
			continue;
		}

		CommandCost ret = CheckTileOwnership(piece.tile);
		if (ret.Failed()) {
			ret.SetTile(piece.tile);
			return ret;
		}

		Station *st = Station::GetByTile(piece.tile);
		if (std::ranges::find(under, st) == under.end()) under.push_back(st);

		const AirportPiece there = GetAirportPieceKind(piece.tile);
		const bool planned_diagonal = IsHalfTileTrack(piece.track);
		const bool there_diagonal = IsDiagonalAirportPiece(piece.tile);
		if (there == piece.kind && there == AirportPiece::Runway) {
			const Track planned_track = planned_diagonal ? piece.track : AxisToTrack(DiagDirToAxis(piece.dir));
			if (HasTrack(GetRunwayPieceTracks(piece.tile), planned_track)) continue;
			if (planned_diagonal || there_diagonal) return ErrorAt(piece.tile, STR_ERROR_AIRPORT_RUNWAYS_CROSS);
			piece.convert = true;
			piece.cross = true;
			build.push_back(piece);
			continue;
		}
		if (there == piece.kind && there == AirportPiece::Taxiway) {
			/* A straight taxiway joins across every edge, so a diagonal one over it keeps it, and a straight one over a diagonal one widens it. */
			if (!there_diagonal || (planned_diagonal && GetAirportPieceTrack(piece.tile) == piece.track)) continue;
			if (planned_diagonal) return ErrorAt(piece.tile, STR_ERROR_AIRPORT_PIECE_IN_THE_WAY);
		} else if (there == piece.kind) {
			continue;
		} else if (piece.kind == AirportPiece::Taxiway && there == AirportPiece::Runway) {
			/* Planes cross a runway only straight over, so a diagonal taxiway over one would not join its far side. */
			if (there_diagonal || planned_diagonal) return ErrorAt(piece.tile, STR_ERROR_AIRPORT_PIECE_IN_THE_WAY);
			continue;
		} else if (piece.kind != AirportPiece::Runway || there != AirportPiece::Taxiway) {
			return ErrorAt(piece.tile, STR_ERROR_AIRPORT_PIECE_IN_THE_WAY);
		}
		if (IsAirportPieceInUse(piece.tile)) return ErrorAt(piece.tile, STR_ERROR_AIRCRAFT_IN_THE_WAY);

		piece.convert = true;
		build.push_back(piece);
	}
	plan = std::move(build);
	return CommandCost();
}

/** The station a drag's pieces go to, and the airports that become part of it because the pieces link them. */
struct AirportJoin {
	Station *st = nullptr;         ///< The station the pieces join, or nullptr for a new one.
	std::vector<Station *> folded; ///< Airports with nothing but pieces, whose tiles @p st takes over.

	/** Whether @p tile is a piece of the airport the drag leaves. */
	bool Holds(TileIndex tile) const
	{
		if (this->st == nullptr || !IsValidTile(tile) || !IsModularAirportTile(tile)) return false;
		const StationID station = GetStationIndex(tile);
		return station == this->st->index || std::ranges::find(this->folded, station, &Station::index) != this->folded.end();
	}
};

/** The company's stations with a tile beside a drag's pieces or across their corners, each list by index. */
struct StationsBeside {
	std::vector<Station *> airports; ///< Those whose modular airport has a piece there.
	std::vector<Station *> others;   ///< Those with only another part there, such as a bus stop, though they can hold an airport elsewhere.
};

static StationsBeside FindStationsBeside(const std::vector<PlannedPiece> &plan)
{
	btree::btree_map<StationID, bool> touched_airport;
	for (const PlannedPiece &piece : plan) {
		for (TileIndex beside : TileArea(piece.tile, 1, 1).Expand(1)) {
			if (!IsTileType(beside, TileType::Station)) continue;
			const Station *st = Station::GetIfValid(GetStationIndex(beside));
			if (st == nullptr || st->owner != _current_company) continue;
			touched_airport[st->index] |= IsModularAirportTile(beside);
		}
	}
	StationsBeside beside;
	for (const auto &[station, is_airport] : touched_airport) (is_airport ? beside.airports : beside.others).push_back(Station::Get(station));
	return beside;
}

/** Whether folding @p st into another airport loses more than its pieces: another facility, a plane there or on its way, an order or a line's stop. */
static bool IsAirportStationInUse(const Station *st)
{
	if (st->facilities != StationFacilities{StationFacility::Airport}) return true;
	for (const Aircraft *a : Aircraft::Iterate()) {
		if (a->targetairport == st->index) return true;
	}
	for (const Line *line : Line::Iterate()) {
		if (std::ranges::find(line->stops, st->index) != line->stops.end()) return true;
	}
	return IsStationInOrders(st->index);
}

/** The error @p message about two airports, named in it. */
static CommandCost ErrorAboutAirports(StringID message, const Station *a, const Station *b)
{
	CommandCost error(message);
	error.SetEncodedMessage(GetEncodedString(message, a->index, b->index));
	return error;
}

/** The height a modular airport's pieces lie at. */
static int ModularAirportHeight(const Station *st)
{
	return GetTileMaxZ(*AirportTileIterator(st));
}

/**
 * Picks which of several linked airports keeps its station: the one in use, else the one started first.
 * @param airports The airports the pieces touch.
 * @param[out] join The station kept and the airports folded into it.
 * @return An error when more than one is in use or they lie at different heights.
 */
static CommandCost JoinAirports(std::vector<Station *> airports, AirportJoin &join)
{
	std::ranges::sort(airports, {}, [](const Station *st) { return std::pair{st->build_date, st->index}; });
	if (airports.size() > 1) {
		const auto unused = std::ranges::stable_partition(airports, IsAirportStationInUse);
		const size_t in_use = unused.begin() - airports.begin();
		if (in_use > 1) return ErrorAboutAirports(STR_ERROR_AIRPORTS_BOTH_IN_USE, airports[0], airports[1]);
		for (const Station *other : airports) {
			if (ModularAirportHeight(other) != ModularAirportHeight(airports[0])) return ErrorAboutAirports(STR_ERROR_AIRPORTS_DIFFERENT_HEIGHTS, airports[0], other);
		}
	}
	join.st = airports.front();
	join.folded.assign(airports.begin() + 1, airports.end());
	return CommandCost();
}

/**
 * Finds the station a drag's pieces join: the airports they touch, which become one, else the one station beside them.
 * @param plan The pieces to build.
 * @param under The airports the drag runs over.
 * @param station_to_join The station the player picked, or INVALID.
 * @param new_station Whether the player picked a new station.
 * @param adjacent Whether the player held Ctrl, so the pieces join nothing they only lie beside.
 * @param part_for The industry the pieces are built for.
 * @param[out] join The station joined.
 * @return An error when the pieces cannot join what they touch.
 */
static CommandCost FindAirportJoin(const std::vector<PlannedPiece> &plan, const std::vector<Station *> &under, StationID station_to_join, bool new_station, bool adjacent, IndustryID part_for, AirportJoin &join)
{
	if (adjacent) {
		if (under.empty()) {
			join.st = Station::GetIfValid(station_to_join);
			return CommandCost();
		}
		const bool picked_other = station_to_join != StationID::Invalid() && station_to_join != under.front()->index;
		if (under.size() > 1 || new_station || picked_other) return CommandCost(STR_ERROR_AIRPORT_PIECE_IN_THE_WAY);
		join.st = under.front();
		return CommandCost();
	}

	StationsBeside beside = FindStationsBeside(plan);
	const auto serves_trader = [&](const Station *st) { return ServesTraderOf(st, part_for); };
	std::erase_if(beside.airports, serves_trader);
	std::erase_if(beside.others, serves_trader);
	std::vector<Station *> airports = under;
	for (Station *near : beside.airports) {
		if (std::ranges::find(under, near) == under.end()) airports.push_back(near);
	}
	if (!airports.empty()) return JoinAirports(std::move(airports), join);
	const std::vector<Station *> &others = beside.others;
	if (others.size() > 1) return CommandCost(STR_ERROR_ADJOINS_MORE_THAN_ONE_EXISTING);
	join.st = others.empty() ? Station::GetIfValid(station_to_join) : others.front();
	return CommandCost();
}

/** The tiles whose meeting with their neighbours a drag can change: the planned ones, and those of each airport folded into another. */
static std::vector<TileIndex> TilesToCheck(const std::vector<PlannedPiece> &plan, const AirportJoin &join)
{
	std::vector<TileIndex> tiles;
	for (const PlannedPiece &piece : plan) tiles.push_back(piece.tile);
	for (const Station *folded : join.folded) {
		for (TileIndex tile : folded->airport) {
			if (folded->TileBelongsToAirport(tile)) tiles.push_back(tile);
		}
	}
	return tiles;
}

/** The kind and direction of the piece on @p tile once @p plan is built, or nothing when the airport has none there. */
static std::optional<std::pair<AirportPiece, DiagDirection>> PieceOnceBuilt(const std::vector<PlannedPiece> &plan, const AirportJoin &join, TileIndex tile)
{
	const auto planned = std::ranges::find(plan, tile, &PlannedPiece::tile);
	if (planned != plan.end()) return std::pair{planned->kind, planned->dir};
	if (!join.Holds(tile)) return std::nullopt;
	return std::pair{GetAirportPieceKind(tile), GetAirportPieceDirection(tile)};
}

/**
 * Refuses a drag that leaves a stand nosing into a terminal's landside or end wall, where neither a jet bridge nor an
 * apron bus has room. A terminal's own stands face its stand side.
 * @param plan The pieces to build.
 * @param join The airport they join.
 * @return An error for such a stand.
 */
static CommandCost CheckStandFronts(const std::vector<PlannedPiece> &plan, const AirportJoin &join)
{
	const auto faces_wall = [&](TileIndex stand, DiagDirection nose) {
		const auto ahead = PieceOnceBuilt(plan, join, TileAddByDiagDir(stand, nose));
		return ahead.has_value() && ahead->first == AirportPiece::Terminal && StandFrontOf(nose, ahead->second) == StandFront::Wall;
	};
	for (TileIndex tile : TilesToCheck(plan, join)) {
		const auto piece = PieceOnceBuilt(plan, join, tile);
		if (piece->first == AirportPiece::Stand && faces_wall(tile, piece->second)) return ErrorAt(tile, STR_ERROR_AIRPORT_STAND_FACES_WALL);
		if (piece->first != AirportPiece::Terminal) continue;

		for (DiagDirection side = DiagDirection::Begin; side < DiagDirection::End; side++) {
			const TileIndex beside = TileAddByDiagDir(tile, side);
			const auto stand = PieceOnceBuilt(plan, join, beside);
			const bool noses_in = stand.has_value() && stand->first == AirportPiece::Stand && stand->second == ReverseDiagDir(side);
			if (noses_in && faces_wall(beside, stand->second)) return ErrorAt(tile, STR_ERROR_AIRPORT_STAND_FACES_WALL);
		}
	}
	return CommandCost();
}

/** The line a runway piece runs on: straight along X or Y, or diagonal across the screen or down it. */
static int RunwayLine(Track track)
{
	switch (track) {
		case TRACK_X: return 0;
		case TRACK_Y: return 1;
		case TRACK_UPPER:
		case TRACK_LOWER: return 2;
		default: return 3;
	}
}

/** The runway tracks of the airport @p join on @p tile once the pieces of @p plan are built. */
static TrackBits PlannedRunwayTracks(const std::vector<PlannedPiece> &plan, const AirportJoin &join, TileIndex tile)
{
	const TrackBits there = join.Holds(tile) && IsAirportPieceTile(tile, AirportPiece::Runway) ? GetRunwayPieceTracks(tile) : TRACK_BIT_NONE;
	const auto piece = std::ranges::find(plan, tile, &PlannedPiece::tile);
	if (piece == plan.end()) return there;
	if (piece->kind != AirportPiece::Runway) return TRACK_BIT_NONE;
	const TrackBits planned = TrackToTrackBits(IsHalfTileTrack(piece->track) ? piece->track : AxisToTrack(DiagDirToAxis(piece->dir)));
	return piece->cross ? planned | there : planned;
}

/**
 * Refuses a drag that bends a runway: a runway piece meeting a runway piece of another line edge to edge, where neither a
 * landing nor a takeoff can roll on.
 * @param plan The pieces to build.
 * @param join The airport they join.
 * @return An error for such a bend.
 */
static CommandCost CheckRunwayBends(const std::vector<PlannedPiece> &plan, const AirportJoin &join)
{
	for (TileIndex tile : TilesToCheck(plan, join)) {
		const TrackBits tracks = PlannedRunwayTracks(plan, join, tile);
		if (tracks == TRACK_BIT_NONE) continue;
		for (DiagDirection edge = DiagDirection::Begin; edge < DiagDirection::End; edge++) {
			const TrackBits others = PlannedRunwayTracks(plan, join, TileAddByDiagDir(tile, edge));
			for (Track track : SetTrackBitIterator(tracks)) {
				for (Track other : SetTrackBitIterator(others)) {
					const bool meets = PieceTrackHasEdge(track, edge);
					const bool other_meets = PieceTrackHasEdge(other, ReverseDiagDir(edge));
					if (meets && other_meets) {
						if (RunwayLine(other) != RunwayLine(track)) return ErrorAt(tile, STR_ERROR_AIRPORT_RUNWAY_BENDS);
						continue;
					}
					/* A straight piece paves its whole tile, so a diagonal end against its side would overlap it without joining. */
					if (IsHalfTileTrack(track) != IsHalfTileTrack(other) && (meets || other_meets)) return ErrorAt(tile, STR_ERROR_AIRPORT_RUNWAY_BENDS);
				}
			}
		}
	}
	return CommandCost();
}

/**
 * Refuses a drag that crosses two runways anywhere but through the middle of both, since a runway's ends hold its threshold, its
 * number and the taxiways planes enter and leave by.
 * @param plan The pieces to build.
 * @param join The airport they join.
 * @return An error for a crossing at a runway's end.
 */
static CommandCost CheckRunwayCrossings(const std::vector<PlannedPiece> &plan, const AirportJoin &join)
{
	for (const PlannedPiece &piece : plan) {
		if (!piece.cross) continue;
		for (Track track : {TRACK_X, TRACK_Y}) {
			const DiagDirection along = AxisToDiagDir(track == TRACK_X ? Axis::X : Axis::Y);
			for (DiagDirection side : {along, ReverseDiagDir(along)}) {
				if (!HasTrack(PlannedRunwayTracks(plan, join, TileAddByDiagDir(piece.tile, side)), track)) return ErrorAt(piece.tile, STR_ERROR_AIRPORT_RUNWAYS_CROSS_END);
			}
		}
	}
	return CommandCost();
}

/** Whether the terminals of the airports in @p join, with new ones on @p terminal_area, lie within the station spread. */
static bool FitsStationSpread(const AirportJoin &join, const TileArea &terminal_area)
{
	TileArea spread = terminal_area;
	const auto add = [&spread](const Station *st) {
		if (st->rect.IsEmpty()) return;
		spread.Add(TileXY(st->rect.left, st->rect.top));
		spread.Add(TileXY(st->rect.right, st->rect.bottom));
	};
	if (join.st != nullptr) add(join.st);
	for (const Station *folded : join.folded) add(folded);
	return spread.w <= _settings_game.station.station_spread && spread.h <= _settings_game.station.station_spread;
}

/** The open trial, or nullptr. */
static AirportBuildTrial *_airport_build_trial = nullptr;

AirportBuildTrial::AirportBuildTrial()
{
	assert(_airport_build_trial == nullptr);
	_airport_build_trial = this;
}

AirportBuildTrial::~AirportBuildTrial()
{
	_airport_build_trial = nullptr;
}

AirportBuildTrial *AirportBuildTrial::Open()
{
	return _airport_build_trial;
}

/**
 * Writes the map bits of the airport a drag leaves for the open @p trial, and lists its pieces and runways.
 * @param trial The trial.
 * @param plan The pieces to build.
 * @param corners The corners the drag levels.
 * @param height The height they level to.
 * @param join The airport the pieces join.
 * @param station The station they go to, or INVALID for a new one.
 * @param airport_area The tiles the airport spans once built.
 */
static void LayTrialAirport(AirportBuildTrial &trial, const std::vector<PlannedPiece> &plan, const std::vector<TileIndex> &corners, int height, const AirportJoin &join, StationID station, const TileArea &airport_area)
{
	std::vector<TileIndex> written = corners;
	for (const PlannedPiece &piece : plan) written.push_back(piece.tile);
	for (TileIndex tile : airport_area) {
		if (join.Holds(tile) && GetStationIndex(tile) != station) written.push_back(tile);
	}
	std::ranges::sort(written);
	written.erase(std::ranges::unique(written).begin(), written.end());
	for (TileIndex tile : written) trial.Keep(tile);

	for (TileIndex tile : airport_area) {
		if (join.Holds(tile)) _m[tile].m2 = station.base();
	}
	for (TileIndex corner : corners) _m[corner].height = height;
	for (const PlannedPiece &piece : plan) {
		if (!piece.convert) MakeAirport(piece.tile, _current_company, station, APT_APRON, WaterClass::Invalid);
		if (piece.cross) {
			SetRunwayCrossing(piece.tile, true);
		} else {
			SetAirportPiece(piece.tile, piece.kind, piece.dir, piece.track);
		}
	}

	trial.station = station;
	for (TileIndex tile : airport_area) {
		if (!IsTileType(tile, TileType::Station) || !IsModularAirportTile(tile) || GetStationIndex(tile) != station) continue;
		trial.pieces.push_back(tile);
		if (GetAirportPieceKind(tile) == AirportPiece::Runway) AddRunwaysFrom(station, tile, trial.runways);
	}
}

/** The corners of the tiles of @p plan that get levelled, each once. */
static std::vector<TileIndex> CornersToLevel(const std::vector<PlannedPiece> &plan)
{
	std::vector<TileIndex> corners;
	for (const PlannedPiece &piece : plan) {
		if (piece.convert) continue;
		for (const auto &[dx, dy] : {std::pair{0, 0}, std::pair{1, 0}, std::pair{0, 1}, std::pair{1, 1}}) {
			corners.push_back(TileAddXY(piece.tile, dx, dy));
		}
	}
	std::sort(corners.begin(), corners.end());
	corners.erase(std::unique(corners.begin(), corners.end()), corners.end());
	return corners;
}

/** The tile of @p plan whose corner @p corner is. */
static TileIndex TileAtCorner(const std::vector<PlannedPiece> &plan, TileIndex corner)
{
	const auto has_corner = [corner](const PlannedPiece &piece) {
		const uint dx = TileX(corner) - TileX(piece.tile);
		const uint dy = TileY(corner) - TileY(piece.tile);
		return !piece.convert && dx <= 1 && dy <= 1;
	};
	return std::ranges::find_if(plan, has_corner)->tile;
}

/**
 * Checks the council lets a company start an airport on these tiles, by noise or by its count of airports.
 * @param plan The first pieces of the airport.
 * @return An error naming the town that refuses.
 */
static CommandCost CheckAuthorityAllowsNewAirport(const std::vector<PlannedPiece> &plan)
{
	NearestTownSearch search;
	for (const PlannedPiece &piece : plan) search.Add(piece.tile);
	if (search.nearest == nullptr) return CommandCost();

	if (_settings_game.economy.station_noise_level) {
		const uint noise = search.nearest->noise_reached + GetAirportNoiseLevelForDistance(&AirportSpec::modular, search.mindist);
		if (noise > search.nearest->MaxTownNoise()) return CommandCostWithParam(STR_ERROR_LOCAL_AUTHORITY_REFUSES_NOISE, search.nearest->index);
		return CommandCost();
	}
	if (_settings_game.difficulty.town_council_tolerance == TOWN_COUNCIL_PERMISSIVE) return CommandCost();

	const Town *town = ClosestTownFromTile(plan.front().tile, UINT_MAX);
	uint airports = 0;
	for (const Station *st : Station::Iterate()) {
		if (st->town == town && st->facilities.Test(StationFacility::Airport) && st->airport.type != AT_OILRIG) airports++;
	}
	if (airports >= 2) return CommandCostWithParam(STR_ERROR_LOCAL_AUTHORITY_REFUSES_AIRPORT, town->index);
	return CommandCost();
}

/** Hands the pieces of @p folded, a station with nothing else, to the airport of @p st and removes the emptied station. A name the player gave it stays when @p st has none. */
static void FoldAirportInto(Station *st, Station *folded)
{
	ZoningMarkDirtyStationCoverageArea(folded);
	const TileArea folded_area = folded->airport;
	for (TileIndex tile : folded_area) {
		if (!folded->TileBelongsToAirport(tile)) continue;
		_m[tile].m2 = st->index.base();
		st->airport.Add(tile);
		if (GetAirportPieceKind(tile) == AirportPiece::Terminal) st->rect.BeforeAddTile(tile, StationRect::ADD_TRY);
		MarkTileDirtyByTile(tile);
	}
	if (st->name.empty() && !folded->name.empty()) {
		st->cached_name.clear();
		st->name = folded->name;
	}
	if (st->built_for == IndustryID::Invalid()) st->built_for = folded->built_for;
	OnPeepStationFolded(folded->index, st->index);

	folded->airport.Clear();
	folded->facilities.Reset(StationFacility::Airport);
	Company::Get(folded->owner)->infrastructure.airport--;
	RefreshModularAirportPieces(folded);
	delete folded;
}

/**
 * Build pieces of a modular airport along a drag, levelling their tiles to the airport's height. Airports the pieces link become one.
 * @param flags Operation to perform.
 * @param tile The tile the drag ended on.
 * @param start The tile the drag began on, in the same row or column.
 * @param kind The piece to build. A terminal also builds the stand in front of each of its tiles.
 * @param dir The runway's axis, the stand's nose, the door's side or the terminal's stand side. INVALID lets the game pick, except for a terminal.
 * @param track For a diagonal runway or taxiway, the half-tile track of the piece on @p start, else INVALID_TRACK.
 * @param station_to_join The station to join, NEW_STATION for a new one, INVALID to join what the pieces touch.
 * @param adjacent Whether pieces can be built beside a station without joining it.
 * @param for_tile A tile of the industry the player built for, or invalid for the lowest index the part reaches (DESIGN.md Freight reach of a stop).
 * @return The cost, or an error.
 */
CommandCost CmdBuildAirportPieces(DoCommandFlags flags, TileIndex tile, TileIndex start, AirportPiece kind, DiagDirection dir, Track track, StationID station_to_join, bool adjacent, TileIndex for_tile)
{
	if (start >= Map::Size() || !Company::IsValidID(_current_company)) return CMD_ERROR;

	const bool reuse = station_to_join != NEW_STATION;
	if (!reuse) station_to_join = StationID::Invalid();
	const bool distant_join = station_to_join != StationID::Invalid();
	if (distant_join && (!_settings_game.station.distant_join_stations || !Station::IsValidID(station_to_join))) return CMD_ERROR;

	std::vector<PlannedPiece> plan;
	CommandCost ret = PlanAirportPieces(start, tile, kind, dir, track, plan);
	if (ret.Failed()) return ret;

	std::vector<Station *> under;
	ret = ScreenPlannedPieces(plan, under);
	if (ret.Failed()) return ret;
	if (plan.empty()) return CommandCost(STR_ERROR_ALREADY_BUILT);

	TileArea built_area;
	TileArea terminal_area;
	for (const PlannedPiece &piece : plan) {
		built_area.Add(piece.tile);
		if (piece.kind == AirportPiece::Terminal) terminal_area.Add(piece.tile);
	}
	const bool has_terminal = terminal_area.tile != INVALID_TILE;
	const uint spread = _settings_game.station.station_spread;
	if (has_terminal && (terminal_area.w > spread || terminal_area.h > spread)) return CommandCost(STR_ERROR_STATION_TOO_SPREAD_OUT);
	const TileArea part_area = has_terminal ? terminal_area : built_area;

	/* Only a terminal reaches industries, the airside pieces do not. */
	const IndustryID part_for = ResolvePartFor(terminal_area, has_terminal, for_tile);
	AirportJoin join;
	ret = FindAirportJoin(plan, under, station_to_join, !reuse, adjacent, part_for, join);
	if (ret.Failed()) return ret;
	ret = CheckStandFronts(plan, join);
	if (ret.Failed()) return ret;
	ret = CheckRunwayBends(plan, join);
	if (ret.Failed()) return ret;
	ret = CheckRunwayCrossings(plan, join);
	if (ret.Failed()) return ret;
	if (!join.folded.empty() && !FitsStationSpread(join, terminal_area)) return CommandCost(STR_ERROR_STATION_TOO_SPREAD_OUT);

	Station *st = join.st;
	const DoCommandFlags test_flags = DoCommandFlags{flags}.Reset(DoCommandFlag::Execute);
	ret = BuildAirportStationPart(&st, test_flags, reuse, part_area, part_for, has_terminal);
	if (ret.Failed()) return ret;
	if (st != nullptr && st->airport.tile != INVALID_TILE && !st->airport.IsModular()) return CommandCost(STR_ERROR_AIRPORT_STATION_HAS_CLASSIC);

	const bool first_piece = st == nullptr || !st->airport.IsModular();
	TileArea airport_area = first_piece ? TileArea() : static_cast<TileArea>(st->airport);
	for (const PlannedPiece &piece : plan) airport_area.Add(piece.tile);
	for (const Station *folded : join.folded) {
		const Airport &area = folded->airport;
		airport_area.Add(area.tile);
		airport_area.Add(TileAddXY(area.tile, area.w - 1, area.h - 1));
	}
	if (airport_area.w > MODULAR_AIRPORT_MAX_SPAN || airport_area.h > MODULAR_AIRPORT_MAX_SPAN) return CommandCost(STR_ERROR_AIRPORT_TOO_WIDE);

	if (first_piece) {
		ret = CheckAuthorityAllowsNewAirport(plan);
		if (ret.Failed()) return ret;
	}

	const int height = first_piece ? GetTileMaxZ(start) : ModularAirportHeight(st);
	const std::vector<TileIndex> corners = CornersToLevel(plan);

	/* The estimate prices each step of a corner as its first, since the land only moves when the command runs. */
	CommandCost cost(ExpensesType::Construction);
	/* The least the drag can cost: the estimate clears a tile once for each of its corners, so it can read high. */
	Money least_cost = 0;
	for (TileIndex corner : corners) {
		const int corner_height = TileHeight(corner);
		if (corner_height == height) continue;
		ret = Command<Commands::TerraformLand>::Do(test_flags, corner, SLOPE_N, corner_height < height);
		if (ret.Failed()) {
			ret.SetTile(TileAtCorner(plan, corner));
			return ret;
		}
		cost.AddCost(ret.GetCost() * abs(height - corner_height));
		least_cost += _price[Price::Terraform] * abs(height - corner_height);
	}
	for (const PlannedPiece &piece : plan) {
		cost.AddCost(_price[Price::BuildStationAirport]);
		least_cost += _price[Price::BuildStationAirport];
		if (piece.convert) continue;
		ret = Command<Commands::LandscapeClear>::Do(test_flags, piece.tile);
		if (ret.Failed()) {
			ret.SetTile(piece.tile);
			return ret;
		}
		cost.AddCost(ret.GetCost());
	}
	AirportBuildTrial *trial = AirportBuildTrial::Open();
	if (!flags.Test(DoCommandFlag::Execute) && trial == nullptr) return cost;

	if (least_cost > GetAvailableMoneyForCommand()) return CommandCostWithParam(STR_ERROR_NOT_ENOUGH_CASH_REQUIRES_CURRENCY, cost.GetCost());
	if (!flags.Test(DoCommandFlag::Execute)) {
		LayTrialAirport(*trial, plan, corners, height, join, st == nullptr ? StationID::Invalid() : st->index, airport_area);
		return cost;
	}

	/* Land that will not level or clear ends the drag here, and the levelling done so far is still paid for. */
	Money money = GetAvailableMoneyForCommand();
	Money cash_short = 0;
	CommandCost done(ExpensesType::Construction);
	CommandCost failure;
	for (TileIndex corner : corners) {
		while (failure.Succeeded() && cash_short == 0 && static_cast<int>(TileHeight(corner)) != height) {
			const int before = TileHeight(corner);
			const bool raise = before < height;
			/* A later step moves more land than the estimate's first step, so each is priced again before it runs. */
			ret = Command<Commands::TerraformLand>::Do(test_flags, corner, SLOPE_N, raise);
			if (ret.Succeeded() && ret.GetCost() > money) {
				cash_short = ret.GetCost();
				break;
			}
			if (ret.Succeeded()) ret = Command<Commands::TerraformLand>::Do(flags, corner, SLOPE_N, raise);
			if (ret.Succeeded() && static_cast<int>(TileHeight(corner)) == before) ret = CommandCost(STR_ERROR_FLAT_LAND_REQUIRED);
			if (ret.Failed()) {
				failure = ret;
			} else {
				done.AddCost(ret.GetCost());
				money -= ret.GetCost();
			}
		}
	}
	Money build_cost = 0;
	for (const PlannedPiece &piece : plan) {
		build_cost += _price[Price::BuildStationAirport];
		if (failure.Failed() || cash_short != 0 || piece.convert) continue;
		int tile_height;
		if (!IsTileFlat(piece.tile, &tile_height) || tile_height != height) {
			failure = CommandCost(STR_ERROR_FLAT_LAND_REQUIRED);
			continue;
		}
		ret = Command<Commands::LandscapeClear>::Do(test_flags, piece.tile);
		if (ret.Failed()) {
			failure = ret;
		} else {
			build_cost += ret.GetCost();
		}
	}
	if (failure.Failed()) {
		if (done.GetCost() != 0) SubtractMoneyFromCompany(_current_company, done);
		return failure;
	}
	if (cash_short == 0 && build_cost > money) cash_short = build_cost;
	if (cash_short != 0) {
		/* Unlike Level land, which charges its part and reports nothing, the player is told why no piece was built. */
		if (done.GetCost() != 0) SubtractMoneyFromCompany(_current_company, done);
		return CommandCostWithParam(STR_ERROR_NOT_ENOUGH_CASH_REQUIRES_CURRENCY, cash_short);
	}

	ret = BuildAirportStationPart(&st, flags, reuse, part_area, part_for, has_terminal);
	if (ret.Failed()) return ret;

	if (first_piece) {
		st->airport.type = AT_MODULAR;
		st->airport.layout = 0;
		st->airport.blocks = {};
		st->airport.rotation = Direction::N;
		st->AddFacility(StationFacility::Airport, plan.front().tile);
		Company::Get(st->owner)->infrastructure.airport++;
	}
	for (Station *folded : join.folded) FoldAirportInto(st, folded);

	for (const PlannedPiece &piece : plan) {
		if (!piece.convert) {
			done.AddCost(Command<Commands::LandscapeClear>::Do(flags, piece.tile).GetCost());
			MakeAirport(piece.tile, st->owner, st->index, APT_APRON, WaterClass::Invalid);
		}
		done.AddCost(_price[Price::BuildStationAirport]);
		if (piece.cross) {
			SetRunwayCrossing(piece.tile, true);
		} else {
			SetAirportPiece(piece.tile, piece.kind, piece.dir, piece.track);
		}
		st->airport.Add(piece.tile);
		if (piece.kind == AirportPiece::Terminal) st->rect.BeforeAddTile(piece.tile, StationRect::ADD_TRY);

		MarkTileDirtyByTile(piece.tile);
		MarkAirportNeighboursDirty(piece.tile);
	}

	if (first_piece) UpdateAirplanesOnNewStation(st);
	RefreshModularAirportPieces(st);
	UpdateAirportsNoise();
	st->AfterStationTileSetChange(true, StationType::Airport, part_for);
	AfterAirportStationPiecesChanged(st);
	ZoningMarkDirtyStationCoverageArea(st);
	InvalidateWindowData(WindowClass::StationView, st->index, -1);
	SetWindowClassesDirty(WindowClass::TownView);

	return done;
}

/** Takes one piece off the map. The caller settles its station with AfterAirportPiecesRemoved. */
static CommandCost ClearAirportPieceTile(TileIndex tile, DoCommandFlags flags)
{
	Station *st = Station::GetByTile(tile);
	if (_current_company != OWNER_WATER) {
		CommandCost ret = CheckOwnership(st->owner);
		if (ret.Failed()) return ret;
	}
	CommandCost ret = EnsureNoVehicleOnGround(tile);
	if (ret.Failed()) return ret;
	if (IsAirportPieceInUse(tile)) return CommandCost(STR_ERROR_AIRCRAFT_IN_THE_WAY);

	if (flags.Test(DoCommandFlag::Execute)) {
		const bool terminal = GetAirportPieceKind(tile) == AirportPiece::Terminal;
		if (terminal) ZoningMarkDirtyStationCoverageArea(st);
		if (GetAirportPieceKind(tile) == AirportPiece::Hangar) {
			CloseWindowById(WindowClass::VehicleDepot, tile.base());
			OrderBackup::Reset(tile, false);
		}

		DoClearSquare(tile);
		if (terminal) st->rect.AfterRemoveTile(st, tile);

		MarkAirportNeighboursDirty(tile);
	}
	return CommandCost(ExpensesType::Construction, _price[Price::ClearStationAirport]);
}

/** Takes the runway along @p axis off the crossing on @p tile, which stays a piece of the runway across it, held or not. */
static void DropRunwayCrossingAxis(TileIndex tile, Axis axis)
{
	const bool held = HasAirportPieceReservation(tile);
	const bool landed = HasRunwayLandedLast(tile);
	SetAirportPiece(tile, AirportPiece::Runway, AxisToDiagDir(OtherAxis(axis)), INVALID_TRACK);
	SetAirportPieceReservation(tile, held);
	SetRunwayLandedLast(tile, landed);
	MarkTileDirtyByTile(tile);
	MarkAirportNeighboursDirty(tile);
}

/**
 * Takes the runway along @p axis off a crossing, as a remove drag along that runway does, and leaves the runway across it whole.
 * @param tile The crossing's tile.
 * @param axis The axis of the runway that goes.
 * @param flags Operation to perform.
 * @return The cost, or an error.
 */
static CommandCost ClearRunwayCrossingPart(TileIndex tile, Axis axis, DoCommandFlags flags)
{
	if (_current_company != OWNER_WATER) {
		CommandCost ret = CheckOwnership(Station::GetByTile(tile)->owner);
		if (ret.Failed()) return ret;
	}
	if (IsRunwayAxisHeld(tile, axis)) return CommandCost(STR_ERROR_AIRCRAFT_IN_THE_WAY);

	if (flags.Test(DoCommandFlag::Execute)) DropRunwayCrossingAxis(tile, axis);
	return CommandCost(ExpensesType::Construction, _price[Price::ClearStationAirport]);
}

/** Turns each crossing of @p st that a removal left at a runway's end into a piece of the runway across it, since crossings lie only mid-runway. */
static void SettleRunwayCrossings(Station *st)
{
	for (bool changed = true; changed; ) {
		changed = false;
		for (TileIndex tile : st->airport) {
			if (!st->TileBelongsToAirport(tile) || !IsAirportPieceTile(tile, AirportPiece::Runway) || IsDiagonalAirportPiece(tile) || !IsRunwayCrossing(tile)) continue;
			for (Axis axis : {Axis::X, Axis::Y}) {
				const DiagDirection along = AxisToDiagDir(axis);
				const Track track = AxisToTrack(axis);
				if (IsRunwayTileOf(st->index, TileAddByDiagDir(tile, along), track) && IsRunwayTileOf(st->index, TileAddByDiagDir(tile, ReverseDiagDir(along)), track)) continue;
				DropRunwayCrossingAxis(tile, axis);
				changed = true;
				break;
			}
		}
	}
}

/** Shrinks a modular airport to the pieces left, and takes the airport off its station with the last one. */
static void AfterAirportPiecesRemoved(Station *st)
{
	TileArea left;
	for (TileIndex tile : st->airport) {
		if (st->TileBelongsToAirport(tile)) left.Add(tile);
	}

	if (left.tile == INVALID_TILE) {
		st->airport.Clear();
		st->facilities.Reset(StationFacility::Airport);
		Company::Get(st->owner)->infrastructure.airport--;
		SetWindowClassesDirty(WindowClass::VehicleOrders);
	} else {
		static_cast<TileArea &>(st->airport) = left;
		SettleRunwayCrossings(st);
	}

	RefreshModularAirportPieces(st);
	UpdateAirportsNoise();
	InvalidateWindowData(WindowClass::StationView, st->index, -1);
	SetWindowClassesDirty(WindowClass::TownView);
	st->AfterStationTileSetChange(false, StationType::Airport, IndustryID::Invalid());
	AfterAirportStationPiecesChanged(st);
}

/**
 * Removes one piece of a modular airport, as demolishing its tile does.
 * @param tile The piece's tile.
 * @param flags Operation to perform.
 * @return The cost, or an error.
 */
CommandCost RemoveModularAirportPiece(TileIndex tile, DoCommandFlags flags)
{
	Station *st = Station::GetByTile(tile);
	CommandCost cost = ClearAirportPieceTile(tile, flags);
	if (cost.Succeeded() && flags.Test(DoCommandFlag::Execute)) AfterAirportPiecesRemoved(st);
	return cost;
}

/**
 * Remove the current company's pieces of one kind from an area.
 * @param flags Operation to perform.
 * @param tile One corner of the area.
 * @param start The opposite corner.
 * @param kind The kind of piece to remove. A terminal's stands stay, as stands of their own. A runway drag one tile wide takes only its own
 *             runway off a crossing.
 * @param track A half-tile track to remove the diagonal pieces lying on a diagonal drag from @p start on that track, INVALID_TRACK for the area.
 * @return The cost, or an error when the area holds no such piece that can go.
 */
CommandCost CmdRemoveAirportPieces(DoCommandFlags flags, TileIndex tile, TileIndex start, AirportPiece kind, Track track)
{
	if (start >= Map::Size() || kind >= AirportPiece::End) return CMD_ERROR;
	if (track != INVALID_TRACK && !IsHalfTileTrack(track)) return CMD_ERROR;

	std::vector<TileIndex> tiles;
	if (track == INVALID_TRACK) {
		for (TileIndex cur : TileArea(start, tile)) {
			if (IsAirportPieceTile(cur, kind)) tiles.push_back(cur);
		}
	} else {
		const std::vector<std::pair<TileIndex, Track>> run = GetHalfTileRun(start, track, tile);
		if (run.empty()) return CMD_ERROR;
		for (const auto &[cur, cur_track] : run) {
			if (IsAirportPieceTile(cur, kind) && IsDiagonalAirportPiece(cur) && GetAirportPieceTrack(cur) == cur_track) tiles.push_back(cur);
		}
	}

	const TileArea area(start, tile);
	const bool line = track == INVALID_TRACK && kind == AirportPiece::Runway && (area.w > 1) != (area.h > 1);
	const Axis line_axis = area.w > 1 ? Axis::X : Axis::Y;

	CommandCost cost(ExpensesType::Construction);
	CommandCost last_error(STR_ERROR_AIRPORT_NO_PIECE_HERE);
	bool removed = false;
	std::vector<Station *> stations;

	for (TileIndex cur : tiles) {
		Station *st = Station::GetByTile(cur);
		const bool part = line && !IsDiagonalAirportPiece(cur) && IsRunwayCrossing(cur);
		CommandCost ret = part ? ClearRunwayCrossingPart(cur, line_axis, flags) : ClearAirportPieceTile(cur, flags);
		if (ret.Failed()) {
			last_error = std::move(ret);
			continue;
		}
		cost.AddCost(ret.GetCost());
		removed = true;
		if (std::find(stations.begin(), stations.end(), st) == stations.end()) stations.push_back(st);
	}
	if (!removed) return last_error;

	if (flags.Test(DoCommandFlag::Execute)) {
		for (Station *st : stations) AfterAirportPiecesRemoved(st);
	}
	return cost;
}
