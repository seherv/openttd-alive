/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file station_map.h Maps accessors for stations. */

#ifndef STATION_MAP_H
#define STATION_MAP_H

#include "rail_map.h"
#include "road_map.h"
#include "water_map.h"
#include "station_func.h"
#include "rail.h"
#include "road.h"

typedef uint8_t StationGfx; ///< Index of station graphics. @see _station_display_datas

/**
 * Get StationID from a tile
 * @param t Tile to query station ID from
 * @pre IsTileType(t, TileType::Station)
 * @return Station ID of the station at \a t
 */
inline StationID GetStationIndex(TileIndex t)
{
	dbg_assert_tile(IsTileType(t, TileType::Station), t);
	return (StationID)_m[t].m2;
}


static const int GFX_DOCK_BASE_WATER_PART          =  4; ///< The offset for the water parts.
static const int GFX_DOCK_QUAY_BASE                =  6; ///< Quay pieces, plus the DiagDirection of their water side (docs/ports-code.md Quays and piers).
static const int GFX_DOCK_PIER_BASE                = 10; ///< Pier pieces, plus their Axis.
static const int GFX_DOCK_TERMINAL_BASE            = 12; ///< Terminal pieces, plus 4 times their kind's offset from DockPiece::Cranes, plus the DiagDirection to their quay.
static const int GFX_TRUCK_BUS_DRIVETHROUGH_OFFSET =  4; ///< The offset for the drive through parts.

/**
 * Get the station type of this tile
 * @param t the tile to query
 * @pre IsTileType(t, TileType::Station)
 * @return the station type
 */
inline StationType GetStationType(TileIndex t)
{
	dbg_assert_tile(IsTileType(t, TileType::Station), t);
	return (StationType)GB(_me[t].m6, 3, 4);
}

/**
 * Get the road stop type of this tile
 * @param t the tile to query
 * @pre GetStationType(t) == StationType::Truck || GetStationType(t) == StationType::Bus
 * @return the road stop type
 */
inline RoadStopType GetRoadStopType(TileIndex t)
{
	dbg_assert_tile(GetStationType(t) == StationType::Truck || GetStationType(t) == StationType::Bus, t);
	return GetStationType(t) == StationType::Truck ? RoadStopType::Truck : RoadStopType::Bus;
}

/**
 * Get the station graphics of this tile
 * @param t the tile to query
 * @pre IsTileType(t, TileType::Station)
 * @return the station graphics
 */
inline StationGfx GetStationGfx(TileIndex t)
{
	dbg_assert_tile(IsTileType(t, TileType::Station), t);
	return _m[t].m5;
}

/**
 * Set the station graphics of this tile
 * @param t the tile to update
 * @param gfx the new graphics
 * @pre IsTileType(t, TileType::Station)
 */
inline void SetStationGfx(TileIndex t, StationGfx gfx)
{
	dbg_assert_tile(IsTileType(t, TileType::Station), t);
	_m[t].m5 = gfx;
}

/**
 * Is this station tile a rail station?
 * @param t the tile to get the information from
 * @pre IsTileType(t, TileType::Station)
 * @return true if and only if the tile is a rail station
 */
inline bool IsRailStation(TileIndex t)
{
	return GetStationType(t) == StationType::Rail;
}

/**
 * Is this tile a station tile and a rail station?
 * @param t the tile to get the information from
 * @return true if and only if the tile is a rail station
 */
inline bool IsRailStationTile(TileIndex t)
{
	return IsTileType(t, TileType::Station) && IsRailStation(t);
}

/**
 * Is this station tile a rail waypoint?
 * @param t the tile to get the information from
 * @pre IsTileType(t, TileType::Station)
 * @return true if and only if the tile is a rail waypoint
 */
inline bool IsRailWaypoint(TileIndex t)
{
	return GetStationType(t) == StationType::RailWaypoint;
}

/**
 * Is this tile a station tile and a rail waypoint?
 * @param t the tile to get the information from
 * @return true if and only if the tile is a rail waypoint
 */
inline bool IsRailWaypointTile(TileIndex t)
{
	return IsTileType(t, TileType::Station) && IsRailWaypoint(t);
}

/**
 * Has this station tile a rail? In other words, is this station
 * tile a rail station or rail waypoint?
 * @param t the tile to check
 * @pre IsTileType(t, TileType::Station)
 * @return true if and only if the tile has rail
 */
inline bool HasStationRail(TileIndex t)
{
	return IsRailStation(t) || IsRailWaypoint(t);
}

/**
 * Has this station tile a rail? In other words, is this station
 * tile a rail station or rail waypoint?
 * @param t the tile to check
 * @return true if and only if the tile is a station tile and has rail
 */
inline bool HasStationTileRail(TileIndex t)
{
	return IsTileType(t, TileType::Station) && HasStationRail(t);
}

/**
 * Is this station tile an airport?
 * @param t the tile to get the information from
 * @pre IsTileType(t, TileType::Station)
 * @return true if and only if the tile is an airport
 */
inline bool IsAirport(TileIndex t)
{
	return GetStationType(t) == StationType::Airport;
}

/**
 * Is this tile a station tile and an airport tile?
 * @param t the tile to get the information from
 * @return true if and only if the tile is an airport
 */
inline bool IsAirportTile(TileIndex t)
{
	return IsTileType(t, TileType::Station) && IsAirport(t);
}

bool IsHangar(TileIndex t);

/**
 * Is the station at \a t a truck stop?
 * @param t Tile to check
 * @pre IsTileType(t, TileType::Station)
 * @return \c true if station is a truck stop, \c false otherwise
 */
inline bool IsTruckStop(TileIndex t)
{
	return GetStationType(t) == StationType::Truck;
}

/**
 * Is the station at \a t a bus stop?
 * @param t Tile to check
 * @pre IsTileType(t, TileType::Station)
 * @return \c true if station is a bus stop, \c false otherwise
 */
inline bool IsBusStop(TileIndex t)
{
	return GetStationType(t) == StationType::Bus;
}

/**
 * Is the station at \a t a road waypoint?
 * @param t Tile to check
 * @pre IsTileType(t, TileType::Station)
 * @return \c true if station is a road waypoint, \c false otherwise
 */
inline bool IsRoadWaypoint(TileIndex t)
{
	return GetStationType(t) == StationType::RoadWaypoint;
}

/**
 * Is this tile a station tile and a road waypoint?
 * @param t the tile to get the information from
 * @return true if and only if the tile is a road waypoint
 */
inline bool IsRoadWaypointTile(TileIndex t)
{
	return IsTileType(t, TileType::Station) && IsRoadWaypoint(t);
}

/**
 * Is the station at \a t a road station?
 * @param t Tile to check
 * @pre IsTileType(t, TileType::Station)
 * @return \c true if station at the tile is a bus stop, truck stop \c false otherwise
 */
inline bool IsStationRoadStop(TileIndex t)
{
	dbg_assert_tile(IsTileType(t, TileType::Station), t);
	return IsTruckStop(t) || IsBusStop(t);
}

/**
 * Is tile \a t a road stop station?
 * @param t Tile to check
 * @return \c true if the tile is a station tile and a road stop
 */
inline bool IsStationRoadStopTile(TileIndex t)
{
	return IsTileType(t, TileType::Station) && IsStationRoadStop(t);
}

/**
 * Is the station at \a t a road station?
 * @param t Tile to check
 * @pre IsTileType(t, TileType::Station)
 * @return \c true if station at the tile is a bus stop, truck stop or road waypoint, \c false otherwise
 */
inline bool IsAnyRoadStop(TileIndex t)
{
	dbg_assert_tile(IsTileType(t, TileType::Station), t);
	return IsTruckStop(t) || IsBusStop(t) || IsRoadWaypoint(t);
}

/**
 * Is tile \a t a road stop station?
 * @param t Tile to check
 * @return \c true if the tile is a station tile and a road stop
 */
inline bool IsAnyRoadStopTile(TileIndex t)
{
	return IsTileType(t, TileType::Station) && IsAnyRoadStop(t);
}

/**
 * Is tile \a t a bay (non-drive through) road stop station?
 * @param t Tile to check
 * @return \c true if the tile is a station tile and a bay road stop
 */
inline bool IsBayRoadStopTile(TileIndex t)
{
	return IsAnyRoadStopTile(t) && GetStationGfx(t) < GFX_TRUCK_BUS_DRIVETHROUGH_OFFSET;
}

/**
 * Is tile \a t a drive through road stop station?
 * @param t Tile to check
 * @return \c true if the tile is a station tile and a drive through road stop
 */
inline bool IsDriveThroughStopTile(TileIndex t)
{
	return IsAnyRoadStopTile(t) && GetStationGfx(t) >= GFX_TRUCK_BUS_DRIVETHROUGH_OFFSET;
}

/**
 * Gets the disallowed directions
 * @param t the tile to get the directions from
 * @return the disallowed directions
 */
inline DisallowedRoadDirections GetDriveThroughStopDisallowedRoadDirections(TileIndex t)
{
	dbg_assert_tile(IsDriveThroughStopTile(t), t);
	return (DisallowedRoadDirections)GB(_m[t].m3, 0, 2);
}

/**
 * Sets the disallowed directions
 * @param t   the tile to set the directions for
 * @param drd the disallowed directions
 */
inline void SetDriveThroughStopDisallowedRoadDirections(TileIndex t, DisallowedRoadDirections drd)
{
	dbg_assert_tile(IsDriveThroughStopTile(t), t);
	dbg_assert(drd < DRD_END);
	SB(_m[t].m3, 0, 2, drd.base());
}

/**
 * Get the decorations of a road waypoint.
 * @param tile The tile to query.
 * @return The road decoration of the tile.
 */
inline Roadside GetRoadWaypointRoadside(TileIndex tile)
{
	dbg_assert_tile(IsRoadWaypointTile(tile), tile);
	return static_cast<Roadside>(GB(_m[tile].m3, 2, 2));
}

/**
 * Set the decorations of a road waypoint.
 * @param tile The tile to change.
 * @param s    The new road decoration of the tile.
 */
inline void SetRoadWaypointRoadside(TileIndex tile, Roadside s)
{
	dbg_assert_tile(IsRoadWaypointTile(tile), tile);
	SB(_m[tile].m3, 2, 2, to_underlying(s));
}

/**
 * Check if a road waypoint tile has snow/desert.
 * @param t The tile to query.
 * @return True if the tile has snow/desert.
 */
inline bool IsRoadWaypointOnSnowOrDesert(TileIndex t)
{
	dbg_assert_tile(IsRoadWaypointTile(t), t);
	return HasBit(_me[t].m8, 15);
}

/**
 * Toggle the snow/desert state of a road waypoint tile.
 * @param t The tile to change.
 */
inline void ToggleRoadWaypointOnSnowOrDesert(TileIndex t)
{
	dbg_assert_tile(IsRoadWaypointTile(t), t);
	ToggleBit(_me[t].m8, 15);
}

StationGfx GetTranslatedAirportTileID(StationGfx gfx);

/**
 * Get the station graphics of this airport tile
 * @param t the tile to query
 * @pre IsAirport(t)
 * @return the station graphics
 */
inline StationGfx GetAirportGfx(TileIndex t)
{
	dbg_assert_tile(IsAirport(t), t);
	return GetTranslatedAirportTileID(GetStationGfx(t));
}

/**
 * Gets the direction the bay road stop entrance points towards.
 * @param t the tile of the road stop
 * @pre IsBayRoadStopTile(t)
 * @return the direction of the entrance
 */
inline DiagDirection GetBayRoadStopDir(TileIndex t)
{
	dbg_assert_tile(IsBayRoadStopTile(t), t);
	return static_cast<DiagDirection>(GetStationGfx(t));
}

/**
 * Gets the axis of the drive through stop.
 * @param t the tile of the road stop
 * @pre IsDriveThroughStopTile(t)
 * @return the axis the drive through is in
 */
inline Axis GetDriveThroughStopAxis(TileIndex t)
{
	dbg_assert_tile(IsDriveThroughStopTile(t), t);
	return static_cast<Axis>(GetStationGfx(t) - GFX_TRUCK_BUS_DRIVETHROUGH_OFFSET);
}

/**
 * Whether a tile is a yard: a drive-through bus or truck stop tile that leads only back to the street (DESIGN.md Road stops that hold more).
 * @param t Tile to query.
 * @return True iff the tile is a yard tile.
 */
inline bool IsRoadYardTile(TileIndex t)
{
	return IsDriveThroughStopTile(t) && HasBit(_me[t].m7, 5);
}

/**
 * The side of a yard tile that opens onto the street, along its axis.
 * @param t Yard tile.
 * @return The direction from the yard toward the street.
 */
inline DiagDirection GetRoadYardFacing(TileIndex t)
{
	dbg_assert_tile(IsRoadYardTile(t), t);
	return static_cast<DiagDirection>(GB(_me[t].m7, 6, 2));
}

/**
 * Make a drive-through stop tile a yard tile opening onto the street toward @p facing, which lies along its axis.
 * @param t Drive-through bus or truck stop tile.
 * @param facing The direction from the yard toward the street.
 */
inline void MakeRoadYard(TileIndex t, DiagDirection facing)
{
	dbg_assert_tile(IsDriveThroughStopTile(t) && DiagDirToAxis(facing) == GetDriveThroughStopAxis(t), t);
	SetBit(_me[t].m7, 5);
	SB(_me[t].m7, 6, 2, to_underlying(facing));
}

/**
 * Is tile \a t part of an oilrig?
 * @param t Tile to check
 * @pre IsTileType(t, TileType::Station)
 * @return \c true if the tile is an oilrig tile
 */
inline bool IsOilRig(TileIndex t)
{
	return GetStationType(t) == StationType::Oilrig;
}

/**
 * Is tile \a t a dock tile?
 * @param t Tile to check
 * @pre IsTileType(t, TileType::Station)
 * @return \c true if the tile is a dock
 */
inline bool IsDock(TileIndex t)
{
	return GetStationType(t) == StationType::Dock;
}

/**
 * Is tile \a t a dock tile?
 * @param t Tile to check
 * @return \c true if the tile is a dock
 */
inline bool IsDockTile(TileIndex t)
{
	return IsTileType(t, TileType::Station) && GetStationType(t) == StationType::Dock;
}

/**
 * Is tile \a t a buoy tile?
 * @param t Tile to check
 * @pre IsTileType(t, TileType::Station)
 * @return \c true if the tile is a buoy
 */
inline bool IsBuoy(TileIndex t)
{
	return GetStationType(t) == StationType::Buoy;
}

/**
 * Is tile \a t a buoy tile?
 * @param t Tile to check
 * @return \c true if the tile is a buoy
 */
inline bool IsBuoyTile(TileIndex t)
{
	return IsTileType(t, TileType::Station) && IsBuoy(t);
}

/**
 * Is tile \a t an hangar tile?
 * @param t Tile to check
 * @return \c true if the tile is an hangar
 */
inline bool IsHangarTile(TileIndex t)
{
	return IsTileType(t, TileType::Station) && IsHangar(t);
}

/**
 * Is tile \a t a blocked tile?
 * @pre HasStationRail(t)
 * @param t Tile to check
 * @return \c true if the tile is blocked
 */
inline bool IsStationTileBlocked(TileIndex t)
{
	assert(HasStationRail(t));
	return HasBit(_me[t].m6, 0);
}

/**
 * Set the blocked state of the rail station
 * @pre HasStationRail(t)
 * @param t the station tile
 * @param b the blocked state
 */
inline void SetStationTileBlocked(TileIndex t, bool b)
{
	assert(HasStationRail(t));
	AssignBit(_me[t].m6, 0, b);
}

/**
 * Can tile \a t have catenary wires?
 * @pre HasStationRail(t)
 * @param t Tile to check
 * @return \c true if the tile can have catenary wires
 */
inline bool CanStationTileHaveWires(TileIndex t)
{
	assert(HasStationRail(t));
	return HasBit(_me[t].m6, 1);
}

/**
 * Set the catenary wires state of the rail station
 * @pre HasStationRail(t)
 * @param t the station tile
 * @param b the catenary wires state
 */
inline void SetStationTileHaveWires(TileIndex t, bool b)
{
	assert(HasStationRail(t));
	AssignBit(_me[t].m6, 1, b);
}

/**
 * Can tile \a t have catenary pylons?
 * @pre HasStationRail(t)
 * @param t Tile to check
 * @return \c true if the tile can have catenary pylons
 */
inline bool CanStationTileHavePylons(TileIndex t)
{
	assert(HasStationRail(t));
	return HasBit(_me[t].m6, 7);
}

/**
 * Set the catenary pylon state of the rail station
 * @pre HasStationRail(t)
 * @param t the station tile
 * @param b the catenary pylons state
 */
inline void SetStationTileHavePylons(TileIndex t, bool b)
{
	assert(HasStationRail(t));
	AssignBit(_me[t].m6, 7, b);
}

/**
 * Get the rail direction of a rail station.
 * @param t Tile to query
 * @pre HasStationRail(t)
 * @return The direction of the rails on tile \a t.
 */
inline Axis GetRailStationAxis(TileIndex t)
{
	dbg_assert_tile(HasStationRail(t), t);
	return HasBit(GetStationGfx(t), 0) ? Axis::Y : Axis::X;
}

/**
 * Get the rail track of a rail station tile.
 * @param t Tile to query
 * @pre HasStationRail(t)
 * @return The rail track of the rails on tile \a t.
 */
inline Track GetRailStationTrack(TileIndex t)
{
	return AxisToTrack(GetRailStationAxis(t));
}

/**
 * Get the trackbits of a rail station tile.
 * @param t Tile to query
 * @pre HasStationRail(t)
 * @return The trackbits of the rails on tile \a t.
 */
inline TrackBits GetRailStationTrackBits(TileIndex t)
{
	return AxisToTrackBits(GetRailStationAxis(t));
}

/**
 * Check if a tile is a valid continuation to a railstation tile.
 * The tile \a test_tile is a valid continuation to \a station_tile, if all of the following are true:
 * \li \a test_tile is a rail station tile
 * \li the railtype of \a test_tile is compatible with the railtype of \a station_tile
 * \li the tracks on \a test_tile and \a station_tile are in the same direction
 * \li both tiles belong to the same station
 * \li \a test_tile is not blocked (@see IsStationTileBlocked)
 * @param test_tile Tile to test
 * @param station_tile Station tile to compare with
 * @pre IsRailStationTile(station_tile)
 * @return true if the two tiles are compatible
 */
inline bool IsCompatibleTrainStationTile(TileIndex test_tile, TileIndex station_tile)
{
	dbg_assert_tile(IsRailStationTile(station_tile), station_tile);
	return IsRailStationTile(test_tile) && !IsStationTileBlocked(test_tile) &&
			IsCompatibleRail(GetRailType(test_tile), GetRailType(station_tile)) &&
			GetRailStationAxis(test_tile) == GetRailStationAxis(station_tile) &&
			GetStationIndex(test_tile) == GetStationIndex(station_tile);
}

/**
 * Get the reservation state of the rail station
 * @pre HasStationRail(t)
 * @param t the station tile
 * @return reservation state
 */
inline bool HasStationReservation(TileIndex t)
{
	dbg_assert_tile(HasStationRail(t), t);
	return HasBit(_me[t].m6, 2);
}

/**
 * Set the reservation state of the rail station
 * @pre HasStationRail(t)
 * @param t the station tile
 * @param b the reservation state
 */
inline void SetRailStationReservation(TileIndex t, bool b)
{
	dbg_assert_tile(HasStationRail(t), t);
	AssignBit(_me[t].m6, 2, b);
}

/**
 * Get the reserved track bits for a waypoint
 * @pre HasStationRail(t)
 * @param t the tile
 * @return reserved track bits
 */
inline TrackBits GetStationReservationTrackBits(TileIndex t)
{
	return HasStationReservation(t) ? GetRailStationTrackBits(t) : TRACK_BIT_NONE;
}

/**
 * Get the direction of a dock.
 * @param t Tile to query
 * @pre IsDock(t)
 * @pre \a t is the land part of the dock
 * @return The direction of the dock on tile \a t.
 */
inline DiagDirection GetDockDirection(TileIndex t)
{
	StationGfx gfx = GetStationGfx(t);
	dbg_assert_tile(IsDock(t) && gfx < GFX_DOCK_BASE_WATER_PART, t);
	return (DiagDirection)(gfx);
}

/**
 * Check whether a dock tile is the tile on water.
 * @param t Tile to query.
 * @pre IsDockTile(t)
 * @return \c true iff the given tile is the water part.
 */
inline bool IsDockWaterPart(TileIndex t)
{
	assert(IsDockTile(t));
	StationGfx gfx = GetStationGfx(t);
	return gfx >= GFX_DOCK_BASE_WATER_PART && gfx < GFX_DOCK_QUAY_BASE;
}

/** Whether dock tile @p t is a quay or pier piece, neither part of a classic dock nor a terminal piece. */
inline bool IsDockPiece(TileIndex t)
{
	dbg_assert_tile(IsDock(t), t);
	const StationGfx gfx = GetStationGfx(t);
	return gfx >= GFX_DOCK_QUAY_BASE && gfx < GFX_DOCK_TERMINAL_BASE;
}

/** Whether dock tile @p t is a terminal piece behind a quay (docs/ports-code.md Terminals). */
inline bool IsDockTerminal(TileIndex t)
{
	dbg_assert_tile(IsDock(t), t);
	return GetStationGfx(t) >= GFX_DOCK_TERMINAL_BASE;
}

/** Whether @p t is a terminal piece of any station. */
inline bool IsDockTerminalTile(TileIndex t)
{
	return IsDockTile(t) && IsDockTerminal(t);
}

/** The kind of terminal piece @p t. */
inline DockPiece GetDockTerminalKind(TileIndex t)
{
	dbg_assert_tile(IsDock(t) && IsDockTerminal(t), t);
	return static_cast<DockPiece>(to_underlying(DockPiece::Cranes) + (GetStationGfx(t) - GFX_DOCK_TERMINAL_BASE) / 4);
}

/** The direction from terminal piece @p t to the quay or pier root it serves. */
inline DiagDirection GetDockTerminalFront(TileIndex t)
{
	dbg_assert_tile(IsDock(t) && IsDockTerminal(t), t);
	return static_cast<DiagDirection>((GetStationGfx(t) - GFX_DOCK_TERMINAL_BASE) % 4);
}

/** Whether @p t is a quay or pier piece of any station. */
inline bool IsDockPieceTile(TileIndex t)
{
	return IsDockTile(t) && IsDockPiece(t);
}

/** Whether dock piece @p t is a pier, else a quay. */
inline bool IsPierPiece(TileIndex t)
{
	dbg_assert_tile(IsDock(t) && IsDockPiece(t), t);
	return GetStationGfx(t) >= GFX_DOCK_PIER_BASE;
}

/** The axis dock piece @p t runs along: a pier's own, a quay's across its water side. */
inline Axis GetDockPieceAxis(TileIndex t)
{
	const StationGfx gfx = GetStationGfx(t);
	if (IsPierPiece(t)) return static_cast<Axis>(gfx - GFX_DOCK_PIER_BASE);
	return OtherAxis(DiagDirToAxis(static_cast<DiagDirection>(gfx - GFX_DOCK_QUAY_BASE)));
}

/** Whether ships moor on the water beside dock piece @p t in direction @p side: a quay's water side, either side of a pier. */
inline bool DockPieceMoorsOn(TileIndex t, DiagDirection side)
{
	const StationGfx gfx = GetStationGfx(t);
	if (IsPierPiece(t)) return DiagDirToAxis(side) != static_cast<Axis>(gfx - GFX_DOCK_PIER_BASE);
	return static_cast<DiagDirection>(gfx - GFX_DOCK_QUAY_BASE) == side;
}

/**
 * Is there a custom rail station spec on this tile?
 * @param t Tile to query
 * @pre HasStationTileRail(t)
 * @return True if this station is part of a newgrf station.
 */
inline bool IsCustomStationSpecIndex(TileIndex t)
{
	dbg_assert_tile(HasStationTileRail(t), t);
	return _m[t].m4 != 0;
}

/**
 * Set the custom station spec for this tile.
 * @param t Tile to set the stationspec of.
 * @param specindex The new spec.
 * @pre HasStationTileRail(t)
 */
inline void SetCustomStationSpecIndex(TileIndex t, uint8_t specindex)
{
	dbg_assert_tile(HasStationTileRail(t), t);
	_m[t].m4 = specindex;
}

/**
 * Get the custom station spec for this tile.
 * @param t Tile to query
 * @pre HasStationTileRail(t)
 * @return The custom station spec of this tile.
 */
inline uint GetCustomStationSpecIndex(TileIndex t)
{
	dbg_assert_tile(HasStationTileRail(t), t);
	return _m[t].m4;
}

/**
 * Is there a custom road stop spec on this tile?
 * @param t Tile to query
 * @pre IsAnyRoadStopTile(t)
 * @return True if this station is part of a newgrf station.
 */
inline bool IsCustomRoadStopSpecIndex(TileIndex t)
{
	dbg_assert_tile(IsAnyRoadStopTile(t), t);
	return GB(_me[t].m8, 0, 6) != 0;
}

/**
 * Set the custom road stop spec for this tile.
 * @param t Tile to set the stationspec of.
 * @param specindex The new spec.
 * @pre IsAnyRoadStopTile(t)
 */
inline void SetCustomRoadStopSpecIndex(TileIndex t, uint8_t specindex)
{
	dbg_assert_tile(IsAnyRoadStopTile(t), t);
	SB(_me[t].m8, 0, 6, specindex);
}

/**
 * Get the custom road stop spec for this tile.
 * @param t Tile to query
 * @pre IsAnyRoadStopTile(t)
 * @return The custom station spec of this tile.
 */
inline uint GetCustomRoadStopSpecIndex(TileIndex t)
{
	dbg_assert_tile(IsAnyRoadStopTile(t), t);
	return GB(_me[t].m8, 0, 6);
}

/**
 * Set the random bits for a station tile.
 * @param t Tile to set random bits for.
 * @param random_bits The random bits.
 * @pre IsTileType(t, TileType::Station)
 */
inline void SetStationTileRandomBits(TileIndex t, uint8_t random_bits)
{
	dbg_assert_tile(IsTileType(t, TileType::Station), t);
	SB(_m[t].m3, 4, 4, random_bits);
}

/**
 * Get the random bits of a station tile.
 * @param t Tile to query
 * @pre IsTileType(t, TileType::Station)
 * @return The random bits for this station tile.
 */
inline uint8_t GetStationTileRandomBits(TileIndex t)
{
	dbg_assert_tile(IsTileType(t, TileType::Station), t);
	return GB(_m[t].m3, 4, 4);
}

/**
 * Make the given tile a station tile.
 * @param t the tile to make a station tile
 * @param o the owner of the station
 * @param sid the station to which this tile belongs
 * @param st the type this station tile
 * @param section the StationGfx to be used for this tile
 * @param wc The water class of the station
 */
inline void MakeStation(TileIndex t, Owner o, StationID sid, StationType st, uint8_t section, WaterClass wc = WaterClass::Invalid)
{
	SetTileType(t, TileType::Station);
	SetTileOwner(t, o);
	SetWaterClass(t, wc);
	SetDockingTile(t, false);
	_m[t].m2 = sid.base();
	_m[t].m3 = 0;
	_m[t].m4 = 0;
	_m[t].m5 = section;
	_me[t].m6 = 0;
	SB(_me[t].m6, 3, 4, to_underlying(st));
	_me[t].m7 = 0;
	_me[t].m8 = 0;
}

/**
 * Make the given tile a rail station tile.
 * @param t the tile to make a rail station tile
 * @param o the owner of the station
 * @param sid the station to which this tile belongs
 * @param a the axis of this tile
 * @param section the StationGfx to be used for this tile
 * @param rt the railtype of this tile
 */
inline void MakeRailStation(TileIndex t, Owner o, StationID sid, Axis a, uint8_t section, RailType rt)
{
	MakeStation(t, o, sid, StationType::Rail, section + to_underlying(a));
	SetRailType(t, rt);
	SetRailStationReservation(t, false);
}

/**
 * Make the given tile a rail waypoint tile.
 * @param t the tile to make a rail waypoint
 * @param o the owner of the waypoint
 * @param sid the waypoint to which this tile belongs
 * @param a the axis of this tile
 * @param section the StationGfx to be used for this tile
 * @param rt the railtype of this tile
 */
inline void MakeRailWaypoint(TileIndex t, Owner o, StationID sid, Axis a, uint8_t section, RailType rt)
{
	MakeStation(t, o, sid, StationType::RailWaypoint, section + to_underlying(a));
	SetRailType(t, rt);
	SetRailStationReservation(t, false);
}

/**
 * Make the given tile a roadstop tile.
 * @param t the tile to make a roadstop
 * @param o the owner of the roadstop
 * @param sid the station to which this tile belongs
 * @param rst the type of roadstop to make this tile
 * @param road_rt the road roadtype on this tile
 * @param tram_rt the tram roadtype on this tile
 * @param d the direction of the roadstop
 */
inline void MakeRoadStop(TileIndex t, Owner o, StationID sid, RoadStopType rst, RoadType road_rt, RoadType tram_rt, DiagDirection d)
{
	MakeStation(t, o, sid, (rst == RoadStopType::Bus ? StationType::Bus : StationType::Truck), to_underlying(d));
	SetRoadTypes(t, road_rt, tram_rt);
	SetRoadOwner(t, RoadTramType::Road, o);
	SetRoadOwner(t, RoadTramType::Tram, o);
}

/**
 * Make the given tile a drivethrough roadstop tile.
 * @param t the tile to make a roadstop
 * @param station the owner of the roadstop
 * @param road the owner of the road
 * @param tram the owner of the tram
 * @param sid the station to which this tile belongs
 * @param rst the type of roadstop to make this tile
 * @param road_rt the road roadtype on this tile
 * @param tram_rt the tram roadtype on this tile
 * @param a the direction of the roadstop
 */
inline void MakeDriveThroughRoadStop(TileIndex t, Owner station, Owner road, Owner tram, StationID sid, StationType rst, RoadType road_rt, RoadType tram_rt, Axis a)
{
	MakeStation(t, station, sid, rst, GFX_TRUCK_BUS_DRIVETHROUGH_OFFSET + to_underlying(a));
	SetRoadTypes(t, road_rt, tram_rt);
	SetRoadOwner(t, RoadTramType::Road, road);
	SetRoadOwner(t, RoadTramType::Tram, tram);
}

/**
 * Make the given tile an airport tile.
 * @param t the tile to make a airport
 * @param o the owner of the airport
 * @param sid the station to which this tile belongs
 * @param section the StationGfx to be used for this tile
 * @param wc the type of water on this tile
 */
inline void MakeAirport(TileIndex t, Owner o, StationID sid, uint8_t section, WaterClass wc)
{
	MakeStation(t, o, sid, StationType::Airport, section, wc);
}

/**
 * Is tile \a t a piece of a modular airport?
 * @param t Tile to check.
 * @return \c true for an airport tile built as a piece.
 */
inline bool IsModularAirportTile(TileIndex t)
{
	return IsAirportTile(t) && HasBit(_me[t].m8, 0);
}

/**
 * The kind of the modular airport piece on \a t.
 * @param t Modular airport tile.
 * @return The piece's kind.
 */
inline AirportPiece GetAirportPieceKind(TileIndex t)
{
	dbg_assert_tile(IsModularAirportTile(t), t);
	return static_cast<AirportPiece>(GB(_me[t].m8, 1, 3));
}

/**
 * The direction of the modular airport piece on \a t: a runway's axis, a stand's nose, a hangar's or fuel farm's door, a terminal's stand side.
 * @param t Modular airport tile.
 * @return The piece's direction.
 */
inline DiagDirection GetAirportPieceDirection(TileIndex t)
{
	dbg_assert_tile(IsModularAirportTile(t), t);
	return static_cast<DiagDirection>(GB(_me[t].m8, 4, 2));
}

/**
 * Does the modular airport piece on \a t lie on half the tile, as a runway or taxiway laid diagonally?
 * @param t Modular airport tile.
 * @return \c true for a diagonal piece.
 */
inline bool IsDiagonalAirportPiece(TileIndex t)
{
	dbg_assert_tile(IsModularAirportTile(t), t);
	return HasBit(_me[t].m8, 8);
}

/**
 * The half-tile track a diagonal modular airport piece on \a t lies on.
 * @param t Modular airport tile with a diagonal piece.
 * @return TRACK_UPPER, TRACK_LOWER, TRACK_LEFT or TRACK_RIGHT.
 */
inline Track GetAirportPieceTrack(TileIndex t)
{
	dbg_assert_tile(IsDiagonalAirportPiece(t), t);
	return static_cast<Track>(TRACK_UPPER + GB(_me[t].m8, 9, 2));
}

/**
 * Is \a t a modular airport piece of kind \a kind?
 * @param t Tile to check.
 * @param kind The kind to look for.
 * @return \c true for a piece of that kind.
 */
inline bool IsAirportPieceTile(TileIndex t, AirportPiece kind)
{
	return IsModularAirportTile(t) && GetAirportPieceKind(t) == kind;
}

/**
 * Is \a t a modular airport piece that is no terminal? Such a tile takes no passengers or cargo and stays out of the station's spread.
 * @param t Station tile to check.
 * @return \c true for a runway, taxiway, stand, hangar or fuel farm piece.
 */
inline bool IsAirsidePieceTile(TileIndex t)
{
	return IsModularAirportTile(t) && GetAirportPieceKind(t) != AirportPiece::Terminal;
}

/**
 * Does a plane hold the modular airport piece on \a t for its way over the ground?
 * @param t Modular airport tile.
 * @return \c true while a plane's path or runway block covers the piece.
 */
inline bool HasAirportPieceReservation(TileIndex t)
{
	dbg_assert_tile(IsModularAirportTile(t), t);
	return HasBit(_me[t].m8, 6);
}

/**
 * Set or clear a plane's hold on the modular airport piece on \a t.
 * @param t Modular airport tile.
 * @param held Whether a plane holds the piece.
 */
inline void SetAirportPieceReservation(TileIndex t, bool held)
{
	dbg_assert_tile(IsModularAirportTile(t), t);
	AssignBit(_me[t].m8, 6, held);
}

/**
 * Did the last plane given the runway that the modular airport piece on \a t belongs to land on it?
 * @param t Modular airport runway tile.
 * @return \c true after a landing, \c false after a takeoff or a plane that taxied across.
 */
inline bool HasRunwayLandedLast(TileIndex t)
{
	dbg_assert_tile(IsModularAirportTile(t), t);
	return HasBit(_me[t].m8, 7);
}

/**
 * Record what the last plane given the runway that the modular airport piece on \a t belongs to did.
 * @param t Modular airport runway tile.
 * @param landed Whether the plane landed on the runway.
 */
inline void SetRunwayLandedLast(TileIndex t, bool landed)
{
	dbg_assert_tile(IsModularAirportTile(t), t);
	AssignBit(_me[t].m8, 7, landed);
}

/**
 * Is the straight modular runway piece on \a t also a piece of a runway along the other axis, where two runways cross?
 * @param t Modular airport runway tile.
 * @return \c true on a crossing, whose direction bits then name one of its two axes.
 */
inline bool IsRunwayCrossing(TileIndex t)
{
	dbg_assert_tile(IsModularAirportTile(t), t);
	return HasBit(_me[t].m8, 11);
}

/**
 * Make the straight modular runway piece on \a t a crossing of two runways, or a piece of one again.
 * @param t Modular airport runway tile.
 * @param crossing Whether it carries runways along both axes.
 */
inline void SetRunwayCrossing(TileIndex t, bool crossing)
{
	dbg_assert_tile(IsModularAirportTile(t), t);
	AssignBit(_me[t].m8, 11, crossing);
}

/**
 * Make an airport tile a modular airport piece, with no plane holding it.
 * @param t Airport tile.
 * @param kind The piece's kind.
 * @param dir The piece's direction.
 * @param track The half-tile track of a diagonal runway or taxiway, else INVALID_TRACK.
 */
inline void SetAirportPiece(TileIndex t, AirportPiece kind, DiagDirection dir, Track track)
{
	dbg_assert_tile(IsAirportTile(t), t);
	const bool diagonal = track >= TRACK_UPPER && track <= TRACK_RIGHT;
	_me[t].m8 = 1 | to_underlying(kind) << 1 | to_underlying(dir) << 4 | (diagonal ? 1 << 8 | (track - TRACK_UPPER) << 9 : 0);
}

/**
 * Make the given tile a buoy tile.
 * @param t the tile to make a buoy
 * @param sid the station to which this tile belongs
 * @param wc the type of water on this tile
 */
inline void MakeBuoy(TileIndex t, StationID sid, WaterClass wc)
{
	/* Make the owner of the buoy tile the same as the current owner of the
	 * water tile. In this way, we can reset the owner of the water to its
	 * original state when the buoy gets removed. */
	MakeStation(t, GetTileOwner(t), sid, StationType::Buoy, 0, wc);
}

/**
 * Make the given tile a dock tile.
 * @param t the tile to make a dock
 * @param o the owner of the dock
 * @param sid the station to which this tile belongs
 * @param d the direction of the dock
 * @param wc the type of water on this tile
 */
inline void MakeDock(TileIndex t, Owner o, StationID sid, DiagDirection d, WaterClass wc)
{
	MakeStation(t, o, sid, StationType::Dock, to_underlying(d));
	MakeStation(t + TileOffsByDiagDir(d), o, sid, StationType::Dock, GFX_DOCK_BASE_WATER_PART + to_underlying(DiagDirToAxis(d)), wc);
}

/**
 * Make @p t a quay, pier or terminal piece of a dock station.
 * @param gfx #GFX_DOCK_QUAY_BASE plus the water side, #GFX_DOCK_PIER_BASE plus the axis, or a terminal's from #GFX_DOCK_TERMINAL_BASE.
 * @param wc The water under a piece on water, else WaterClass::Invalid.
 */
inline void MakeDockPiece(TileIndex t, Owner o, StationID sid, StationGfx gfx, WaterClass wc)
{
	MakeStation(t, o, sid, StationType::Dock, gfx, wc);
}

/**
 * Make the given tile an oilrig tile.
 * @param t the tile to make an oilrig
 * @param sid the station to which this tile belongs
 * @param wc the type of water on this tile
 */
inline void MakeOilrig(TileIndex t, StationID sid, WaterClass wc)
{
	MakeStation(t, OWNER_NONE, sid, StationType::Oilrig, 0, wc);
}

#endif /* STATION_MAP_H */
