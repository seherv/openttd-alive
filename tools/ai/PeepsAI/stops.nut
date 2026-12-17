// Stop placement, shared by every role: drive-through road stops on existing straight streets.

const INDUSTRY_SPAN = 8; ///< Tiles an industry reaches south of its location tile at most.
const INDUSTRY_REACH = 1; ///< Tiles a freight stop reaches an industry from (DESIGN.md Freight reach of a stop).

// The axis a drive-through stop on @p tile runs along, as the tile step to its front, or 0 when the tile is no plain
// straight road or tram of the current kind: a junction, a bend, a slope, a crossing, a bridge, or a stop already.
// Towns lay streets and main roads in different road types, so no check here asks for the current road type.
function StraightRoadStep(tile) {
	if (!AIRoad.IsRoadTile(tile) || AITile.IsStationTile(tile)) return 0;
	if (AIBridge.IsBridgeTile(tile) || AITunnel.IsTunnelTile(tile) || AIRail.IsLevelCrossingTile(tile)) return 0;
	if (AITile.GetSlope(tile) != AITile.SLOPE_FLAT) return 0;
	local dx = AIMap.GetTileIndex(1, 0);
	local dy = AIMap.GetTileIndex(0, 1);
	local along_x = AIRoad.AreRoadTilesConnected(tile, tile + dx) && AIRoad.AreRoadTilesConnected(tile, tile - dx);
	local along_y = AIRoad.AreRoadTilesConnected(tile, tile + dy) && AIRoad.AreRoadTilesConnected(tile, tile - dy);
	local side_x = AIRoad.AreRoadTilesConnected(tile, tile + dx) || AIRoad.AreRoadTilesConnected(tile, tile - dx);
	local side_y = AIRoad.AreRoadTilesConnected(tile, tile + dy) || AIRoad.AreRoadTilesConnected(tile, tile - dy);
	if (along_x && !side_y) return dx;
	if (along_y && !side_x) return dy;
	return 0;
}

// Whether @p tile holds a stop of this company with a part of @p type. The tile's owner is the road's, often the town,
// so the station says whose stop it is, and the road stop checks of AIRoad miss a stop on a street of another road type.
function IsOurStop(tile, type = AIStation.STATION_BUS_STOP) {
	if (!AITile.IsStationTile(tile)) return false;
	local station = AIStation.GetStationID(tile);
	return AIStation.IsValidStation(station) && AIStation.HasStationType(station, type);
}

// Build a drive-through stop for @p vehicle_kind (AIRoad.ROADVEHTYPE_BUS or _TRUCK) on @p tile along @p step, as a
// station of its own. Returns whether it stands, and logs a refusal.
function BuildStopAt(tile, step, vehicle_kind) {
	if (AIRoad.BuildDriveThroughRoadStation(tile, tile + step, vehicle_kind, AIStation.STATION_NEW)) return true;
	Log("stop refused " + Where(tile) + " " + LastError());
	return false;
}

// Build a stop for @p vehicle_kind on the nearest straight street to @p target in @p town, at least @p spacing tiles from
// each tile in @p taken, and try the next nearest after a refusal. Returns the stop tile or -1.
function BuildStopNear(town, target, spacing, taken, vehicle_kind) {
	local refusals = 0;
	foreach (tile, _ in TilesAround(target, 5)) {
		if (AITile.GetClosestTown(tile) != town) continue;
		local step = StraightRoadStep(tile);
		if (step == 0) continue;
		local near = false;
		foreach (other in taken) if (AIMap.DistanceManhattan(tile, other) < spacing) near = true;
		if (near) continue;
		if (BuildStopAt(tile, step, vehicle_kind)) return tile;
		if (++refusals >= 4) break;
	}
	return -1;
}

// This company's stops in @p town no line calls at, left by a plan a save cut short, so the plan builds no second stop beside them.
function SpareStops(town, radius, used) {
	local spare = [];
	foreach (tile, _ in TilesAround(AITown.GetLocation(town), radius + 2)) {
		if (!IsOurStop(tile) || AITile.GetClosestTown(tile) != town) continue;
		if (!Contains(used, AIStation.GetStationID(tile))) spare.append(tile);
	}
	return spare;
}

// The step from @p tile toward @p toward along the axis it leans to most, when @p tile is level free ground with level
// free ground or road on both sides along that axis, so a drive-through stop fits there. Else 0.
function OpenGroundStep(tile, toward) {
	if (!AITile.IsBuildable(tile) || AITile.GetSlope(tile) != AITile.SLOPE_FLAT) return 0;
	local dx = AIMap.GetTileX(toward) - AIMap.GetTileX(tile);
	local dy = AIMap.GetTileY(toward) - AIMap.GetTileY(tile);
	local step = abs(dx) >= abs(dy) ? AIMap.GetTileIndex(dx >= 0 ? 1 : -1, 0) : AIMap.GetTileIndex(0, dy >= 0 ? 1 : -1);
	foreach (side in [tile + step, tile - step]) {
		if (!AIRoad.IsRoadTile(side) && !(AITile.IsBuildable(side) && AITile.GetSlope(side) == AITile.SLOPE_FLAT)) return 0;
	}
	return step;
}

// A truck stop that serves @p industry's @p cargo, as a pickup when @p pickup, else where it is taken: a stop of this company in
// reach no line in @p used calls at, else a new drive-through stop on the tile in reach nearest @p toward, on a straight
// street or on level free ground. A taker whose intake is closed gets its stop all the same, in reach of its tiles, since
// a power station opens only once its towns want coal. Returns the tile or -1.
function FreightStop(industry, cargo, pickup, toward, used) {
	local radius = AIStation.GetCoverageRadius(AIStation.STATION_TRUCK_STOP);
	local tiles = null;
	if (pickup) {
		tiles = AITileList_IndustryProducing(industry, radius);
	} else if (AIIndustry.IsCargoAccepted(industry, cargo) == AIIndustry.CAS_TEMP_REFUSED) {
		tiles = TilesInReachOf(industry);
	} else {
		tiles = AITileList_IndustryAccepting(industry, radius);
		tiles.Valuate(AITile.GetCargoAcceptance, cargo, 1, 1, radius);
		tiles.KeepAboveValue(7);
	}
	foreach (tile, _ in tiles) {
		if (IsOurStop(tile, AIStation.STATION_TRUCK_STOP) && !Contains(used, AIStation.GetStationID(tile))) return tile;
	}
	tiles.Valuate(AIMap.DistanceManhattan, toward);
	tiles.Sort(AIList.SORT_BY_VALUE, AIList.SORT_ASCENDING);
	local refusals = 0;
	foreach (tile, _ in tiles) {
		local step = StraightRoadStep(tile);
		if (step == 0) step = OpenGroundStep(tile, toward);
		if (step == 0) continue;
		if (BuildStopAt(tile, step, AIRoad.ROADVEHTYPE_TRUCK)) return tile;
		if (++refusals >= 6) break;
	}
	return -1;
}

// The tiles a freight stop reaches @p industry from, round its own tiles, which lie south of its location tile.
function TilesInReachOf(industry) {
	local location = AIIndustry.GetLocation(industry);
	local own = AITileList();
	own.AddRectangle(location, ClampedTile(location, INDUSTRY_SPAN));
	own.Valuate(AIIndustry.GetIndustryID);
	own.KeepValue(industry);
	local tiles = AITileList();
	foreach (tile, _ in own) tiles.AddRectangle(ClampedTile(tile, -INDUSTRY_REACH), ClampedTile(tile, INDUSTRY_REACH));
	tiles.RemoveList(own);
	return tiles;
}

// @p tile moved @p delta along both axes, held inside the map's playable tiles.
function ClampedTile(tile, delta) {
	local x = max(1, min(AIMap.GetMapSizeX() - 2, AIMap.GetTileX(tile) + delta));
	local y = max(1, min(AIMap.GetMapSizeY() - 2, AIMap.GetTileY(tile) + delta));
	return AIMap.GetTileIndex(x, y);
}

// A road piece off each side of the drive-through stop on @p tile that leads nowhere, so a vehicle that leaves it that way
// turns on that piece instead of in the stop. The sides across the stop refuse, which needs no check.
function StubStopEnds(tile) {
	foreach (step in [AIMap.GetTileIndex(1, 0), AIMap.GetTileIndex(0, 1)]) {
		foreach (side in [tile + step, tile - step]) {
			if (!AIRoad.AreRoadTilesConnected(tile, side)) AIRoad.BuildRoad(tile, side);
		}
	}
}
