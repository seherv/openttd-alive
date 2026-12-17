/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_bay.h Lay-bys: a drive-through bus or truck stop whose road widens into the pavement, where a loading vehicle stands clear of its lane. */

#ifndef ROAD_BAY_H
#define ROAD_BAY_H

#include "direction_type.h"
#include "road_type.h"
#include "station_type.h"
#include "tile_type.h"
#include "vehicle_type.h"

#include <cstdint>
#include <map>

class RoadTypeInfo;
struct DrawTileSprites;
struct RoadVehicle;
struct SpriteBounds;
struct TileInfo;

/** World units a road vehicle part is drawn moved from where it is, toward its lane's kerb. Drawing only, never saved. */
struct LayByShift {
	int8_t x = 0;
	int8_t y = 0;

	bool operator==(const LayByShift &) const = default;
};

/** Ticks a vehicle in a lay-by waits for a gap before traffic behind gives way to it. */
static constexpr uint8_t LAYBY_GIVE_WAY_TICKS = 90;

/** Lay-by events counted for the test console. Not saved, and no game state reads them. */
struct LayByStats {
	uint64_t entered = 0;          ///< Vehicles that stopped to load in a lay-by.
	uint64_t queued = 0;           ///< Of those, ones that stopped behind another vehicle.
	uint64_t in_lane = 0;          ///< Vehicles that stopped to load on a lay-by tile but did not fit, so loaded in the lane.
	uint64_t merges = 0;           ///< Vehicles that pulled out of a lay-by.
	uint64_t gave_way = 0;         ///< Of those, ones that pulled out once traffic behind gave way.
	uint64_t merge_ticks = 0;      ///< Ticks pulled out vehicles waited, summed.
	uint32_t merge_longest = 0;    ///< Longest a vehicle waited to pull out.
	uint64_t passes = 0;           ///< Times a vehicle drove past one standing in a lay-by, counted once a pair.
	uint64_t lane_blocks = 0;      ///< Ticks a vehicle passing a lay-by stop waited behind one loading in the lane there.
	std::map<VehicleID, std::pair<VehicleID, uint64_t>> last_passed; ///< The lay-by vehicle each vehicle last drove past, and the tick it last did.
};
extern LayByStats _layby_stats;

/** Whether one road vehicle calls at the lay-bys others stand in, worked out at most once a station per search. */
struct LayByCaller {
	const RoadVehicle *front;
	StationID checked = StationID::Invalid();
	bool calls = false;

	explicit LayByCaller(const RoadVehicle *front) : front(front) {}
	bool CallsAt(StationID station, TileIndex tile, bool bus);
	bool Passes(const RoadVehicle *other);
};

bool IsLayByTile(TileIndex tile);
bool CallsAtLayBy(const RoadVehicle *front, TileIndex tile);
void EnterLayBy(RoadVehicle *front, bool queued);
bool PullOutOfLayBy(RoadVehicle *front);

Axis LayByLeadAxis(TileIndex tile);
const DrawTileSprites *LayByLayout(TileIndex tile);
void DrawPavedRoadPicture(int x, int y, const RoadTypeInfo *rti, Axis axis);
void DrawLayByPicture(int x, int y, RoadStopType type, RoadType rt, Axis axis);
void DrawLayByGround(const TileInfo *ti);
void DrawLayByLeads(const TileInfo *ti, RoadBits road);
void MarkLayByNeighboursDirty(TileIndex tile);
LayByShift GetLayByShift(RoadVehicle *part);
void ShiftLayByBounds(SpriteBounds &bounds, LayByShift shift, int x_pos, int y_pos);
void UpdateLayByShifts();

#endif /* ROAD_BAY_H */
