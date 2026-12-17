// Builds the ordinary roads, ramps, stops and buses round the motorway the console lays at fixed tiles, then watches
// the buses: which way they move on each side, the ramps they join and leave by, the bends, the parting, the slip, the
// bridges, the tunnels and the gantry waypoints.
// The scene origin comes from scene.nut, which run.sh writes. An origin below 0 only finds and logs a clear area.
require("scene.nut");

class MotorwayShow extends AIController {
	loaded = false;
	function Start();
	function Save() { return {scene = 1}; }
	function Load(version, data) { this.loaded = true; }
}

function Log(message) { AILog.Info("MWAY " + message); }
function T(x, y) { return AIMap.GetTileIndex(x, y); }
function Check(ok, what) {
	if (!ok) Log("fail " + what + " " + AIError.GetLastErrorString());
	return ok;
}

// The scene's footprint round its origin: the main scene, the console's test patch and its hill below it, then the two
// loops of parted sides, the tunnel strip and the slope strip.
const AREA_W0 = -4;
const AREA_W1 = 31;
const AREA_H0 = -7;
const AREA_H1 = 71;
// The loops' first rows below the origin: the continental loop and the wrong-hand one.
const LOOP_ROW = 46;
const WRONG_ROW = 53;
const CONCRETE_BEAM_BRIDGE = 1; // a bridge type ID in the game's own table

function FindArea() {
	for (local x0 = 12; x0 < AIMap.GetMapSizeX() - AREA_W1 - 8; x0 += 4) {
		for (local y0 = 12; y0 < AIMap.GetMapSizeY() - AREA_H1 - 8; y0 += 4) {
			local clear = true;
			for (local x = x0 + AREA_W0; x <= x0 + AREA_W1 && clear; x++) {
				for (local y = y0 + AREA_H0; y <= y0 + AREA_H1 && clear; y++) clear = AITile.IsBuildable(T(x, y)) && AITile.GetMaxHeight(T(x, y)) <= 2;
			}
			if (clear) return [x0, y0];
		}
	}
	return null;
}

function PickBus() {
	local best = -1;
	foreach (engine, _ in AIEngineList(AIVehicle.VT_ROAD)) {
		if (!AIEngine.IsBuildable(engine) || AIEngine.GetRoadType(engine) != AIRoad.ROADTYPE_ROAD) continue;
		if (!AICargo.HasCargoClass(AIEngine.GetCargoType(engine), AICargo.CC_PASSENGERS)) continue;
		if (best == -1 || AIEngine.GetMaxSpeed(engine) > AIEngine.GetMaxSpeed(best)) best = engine;
	}
	return best;
}

function Roads(parts, what) { foreach (p in parts) Check(AIRoad.BuildRoad(T(p[0], p[1]), T(p[2], p[3])), what); }

// Raises the corners from (x0, y0) to (x1, y1) one level, leaving inclined tiles along the block's edges.
function RaiseBlock(x0, y0, x1, y1) {
	for (local cx = x0; cx <= x1; cx++) {
		for (local cy = y0; cy <= y1; cy++) Check(AITile.RaiseTile(T(cx, cy), AITile.SLOPE_N), "raise");
	}
}

function Mark(marks, ax, ay, bx, by, name) { marks[T(ax, ay) + ":" + T(bx, by)] <- name; }

function LogRoadTypes() {
	local names = "";
	foreach (rt, _ in AIRoadTypeList(AIRoad.ROADTRAMTYPES_ROAD)) names += " " + AIRoad.GetName(rt);
	Log("roadtypes" + names);
}

function BuildStop(tile, front, what) {
	Check(AIRoad.BuildDriveThroughRoadStation(tile, front, AIRoad.ROADVEHTYPE_BUS, AIStation.STATION_NEW), what);
}

// Builds a line's buses, the first ordered through @p via between its stops when given, and returns that first bus.
function BuildBuses(engine, depot, a, b, count, what, via = null) {
	local first = null;
	for (local i = 0; i < count; i++) {
		local v = AIVehicle.BuildVehicle(depot, engine);
		if (!Check(AIVehicle.IsValidVehicle(v), what)) return first;
		AIOrder.AppendOrder(v, a, AIOrder.OF_NONE);
		if (via != null && i == 0) Check(AIOrder.AppendOrder(v, via, AIOrder.OF_NONE), what + " via order");
		AIOrder.AppendOrder(v, b, AIOrder.OF_NONE);
		AIVehicle.SetName(v, what + " " + i);
		AIVehicle.StartStopVehicle(v);
		if (first == null) first = v;
	}
	return first;
}

// The steps traffic can take off each motorway tile. Side A runs +x on row y and +y down column x + 25. Side B runs -y up
// column x + 24 and -x along row y + 1, except from x + 21 to x + 15, where it leaves A to run along row y + 4. A slip
// splits off B there at x + 18, runs -x along row y + 7 past a ramp and merges back into B at x + 12.
// Below, the continental loop runs +x on row LOOP_ROW and -x two rows down. A connector splits off the first at x + 20 and
// merges into the second. The wrong-hand loop runs -x on row WRONG_ROW and +x two rows down.
function ExpectedSteps(x, y, tx, ty) {
	local west = [-1, 0];
	local east = [1, 0];
	local north = [0, -1];
	local south = [0, 1];
	local la = y + LOOP_ROW;
	local wa = y + WRONG_ROW;
	if (tx == x + 20 && ty == la) return [east, south];
	if (ty == la && tx >= x && tx <= x + 29) return [east];
	if (tx == x + 30 && ty >= la && ty <= la + 1) return [south];
	if (ty == la + 2 && tx >= x + 1 && tx <= x + 30) return [west];
	if (tx == x && ty >= la + 1 && ty <= la + 2) return [north];
	if (tx == x + 20 && ty == la + 1) return [south];
	if (ty == wa && tx >= x + 1 && tx <= x + 30) return [west];
	if (tx == x && ty >= wa && ty <= wa + 1) return [south];
	if (ty == wa + 2 && tx >= x && tx <= x + 29) return [east];
	if (tx == x + 30 && ty >= wa + 1 && ty <= wa + 2) return [north];
	if (tx == x + 18 && ty == y + 4) return [west, south];
	if (ty == y && tx >= x && tx <= x + 24) return [east];
	if (tx == x + 25 && ty >= y && ty <= y + 12) return [south];
	if (tx == x + 24 && ty >= y + 2 && ty <= y + 12) return [north];
	if (ty == y + 1 && tx >= x + 22 && tx <= x + 24) return [west];
	if (tx == x + 21 && ty >= y + 1 && ty <= y + 3) return [south];
	if (ty == y + 4 && tx >= x + 16 && tx <= x + 21) return [west];
	if (tx == x + 15 && ty >= y + 2 && ty <= y + 4) return [north];
	if (ty == y + 1 && tx >= x && tx <= x + 15) return [west];
	if (tx == x + 18 && ty >= y + 5 && ty <= y + 6) return [south];
	if (ty == y + 7 && tx >= x + 13 && tx <= x + 18) return [west];
	if (tx == x + 12 && ty >= y + 2 && ty <= y + 7) return [north];
	return null;
}

function MotorwayShow::Start() {
	if (this.loaded) while (true) this.Sleep(1000);
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	LogRoadTypes();
	if (SCENE_X < 0) {
		local area = FindArea();
		Log(area == null ? "fail area" : "area " + area[0] + "," + area[1]);
		return;
	}
	local x = SCENE_X;
	local y = SCENE_Y;
	local levelled = AITile.LevelTiles(T(x + AREA_W0, y + AREA_H0), T(x + AREA_W1, y + AREA_H1));
	Check(levelled || AIError.GetLastError() == AITile.ERR_AREA_ALREADY_FLAT, "level");
	// The tunnels under rows y and y + 1, and the test patch's hill, whose edge tiles test the slope rules.
	RaiseBlock(x + 4, y, x + 5, y + 2);
	RaiseBlock(x + 14, y + 30, x + 20, y + 33);
	// The slope pair's hill, which its two sides climb and leave along Y.
	RaiseBlock(x + 26, y + 22, x + 29, y + 26);
	// The tunnel strip's hills, one for a tunnel along X and one along Y.
	RaiseBlock(x + 5, y + 58, x + 6, y + 60);
	RaiseBlock(x + 20, y + 62, x + 21, y + 63);
	// The slope strip's hills, a bridge between each pair, along X and along Y.
	RaiseBlock(x + 1, y + 63, x + 2, y + 66);
	RaiseBlock(x + 6, y + 63, x + 8, y + 66);
	RaiseBlock(x + 15, y + 61, x + 18, y + 62);
	RaiseBlock(x + 15, y + 66, x + 18, y + 68);
	// The hills the flat bridges' sides climb, each with a slope on a tile that takes one-way arrows.
	RaiseBlock(x + 1, y + 70, x + 2, y + 71);
	RaiseBlock(x + 10, y + 70, x + 12, y + 71);
	RaiseBlock(x + 29, y + 61, x + 31, y + 62);
	// The road the motorway bridges cross goes in before the console lays the motorway.
	Roads([[x + 22, y + 6, x + 28, y + 6]], "road under bridges");
	Log("ready");

	while (!AITile.HasTransportType(T(x + 12, y + 2), AITile.TRANSPORT_ROAD)) this.Sleep(10);
	Log("motorway seen");
	LogRoadTypes();
	local rail = AIRailTypeList().Begin();
	AIRail.SetCurrentRailType(rail);
	Check(!AIRail.BuildRailTrack(T(x + 13, y), AIRail.RAILTRACK_NW_SE), "rail crossing was built");
	Log("rail crossing refused " + AIError.GetLastErrorString());
	Check(!AIRoad.BuildRoad(T(x + 13, y - 2), T(x + 13, y + 3)), "road crossing was built");
	Log("road crossing refused " + AIError.GetLastErrorString());

	Roads([[x, y, x - 1, y], [x - 1, y, x - 1, y + 1], [x - 1, y + 1, x, y + 1]], "west loop");
	Roads([[x + 25, y + 12, x + 25, y + 13], [x + 25, y + 13, x + 24, y + 13], [x + 24, y + 13, x + 24, y + 12]], "south loop");
	Roads([[x + 9, y, x + 9, y - 5], [x + 25, y + 10, x + 30, y + 10]], "ramps side A");
	Roads([[x + 24, y + 10, x + 19, y + 10], [x + 8, y + 1, x + 8, y + 5]], "ramps side B");
	Roads([[x + 15, y + 7, x + 15, y + 10]], "slip ramp");
	Roads([[x + 9, y - 5, x + 11, y - 5], [x + 11, y - 5, x + 11, y - 1], [x + 11, y + 2, x + 11, y + 5]], "overbridge roads");
	// The road in each loop's middle row joins both sides: at both its ends from the fast lane on the continental loop, and
	// from the kerb on the wrong-hand one, in from B' at one end and out to A' at the other. Kerb ramps lead off the
	// continental loop to two more stops.
	local la = y + LOOP_ROW;
	local wa = y + WRONG_ROW;
	Roads([[x + 8, la, x + 8, la + 2], [x + 12, la, x + 12, la + 2], [x + 8, la + 1, x + 12, la + 1]], "middle road");
	Roads([[x + 16, la, x + 16, la - 4], [x + 4, la + 2, x + 4, la + 5]], "kerb ramps");
	Roads([[x + 8, wa, x + 8, wa + 1], [x + 12, wa + 1, x + 12, wa + 2], [x + 8, wa + 1, x + 12, wa + 1]], "wrong-hand middle road");
	Check(AIBridge.BuildBridge(AIVehicle.VT_ROAD, CONCRETE_BEAM_BRIDGE, T(x + 11, y - 1), T(x + 11, y + 2)), "overbridge");

	BuildStop(T(x + 9, y - 3), T(x + 9, y - 4), "stop A");
	BuildStop(T(x + 28, y + 10), T(x + 29, y + 10), "stop B");
	BuildStop(T(x + 20, y + 10), T(x + 19, y + 10), "stop C");
	BuildStop(T(x + 8, y + 4), T(x + 8, y + 5), "stop D");
	BuildStop(T(x + 11, y - 3), T(x + 11, y - 4), "stop E");
	BuildStop(T(x + 11, y + 4), T(x + 11, y + 5), "stop F");
	BuildStop(T(x + 15, y + 9), T(x + 15, y + 10), "stop G");
	BuildStop(T(x + 10, la + 1), T(x + 11, la + 1), "stop M");
	BuildStop(T(x + 16, la - 2), T(x + 16, la - 3), "stop K");
	BuildStop(T(x + 4, la + 4), T(x + 4, la + 5), "stop K2");
	BuildStop(T(x + 10, wa + 1), T(x + 11, wa + 1), "stop W");
	local depot1 = T(x + 8, y - 4);
	local depot2 = T(x + 21, y + 11);
	Check(AIRoad.BuildRoadDepot(depot1, T(x + 9, y - 4)), "depot 1");
	Check(AIRoad.BuildRoad(depot1, T(x + 9, y - 4)), "depot 1 road");
	Check(AIRoad.BuildRoadDepot(depot2, T(x + 21, y + 10)), "depot 2");
	Check(AIRoad.BuildRoad(depot2, T(x + 21, y + 10)), "depot 2 road");
	local depot_m = T(x + 13, la + 1);
	local depot_w = T(x + 13, wa + 1);
	foreach (depot in [depot_m, depot_w]) {
		Check(AIRoad.BuildRoadDepot(depot, depot - AIMap.GetTileIndex(1, 0)), "middle depot");
		Check(AIRoad.BuildRoad(depot, depot - AIMap.GetTileIndex(1, 0)), "middle depot road");
	}

	local engine = PickBus();
	if (engine == -1) { Log("fail no bus"); return; }
	Log("bus " + AIEngine.GetName(engine) + " " + AIEngine.GetMaxSpeed(engine) + " km/h");
	// A bus through each gantry counts once its order moves on from the waypoint to the far stop.
	local via = {};
	via[BuildBuses(engine, depot1, T(x + 9, y - 3), T(x + 28, y + 10), 3, "AB", T(x + 18, y))] <- "via gantry X";
	via[BuildBuses(engine, depot2, T(x + 20, y + 10), T(x + 8, y + 4), 3, "CD", T(x + 24, y + 3))] <- "via gantry Y";
	BuildBuses(engine, depot2, T(x + 20, y + 10), T(x + 15, y + 9), 2, "CG");
	BuildBuses(engine, depot1, T(x + 11, y - 3), T(x + 11, y + 4), 1, "EF");
	BuildBuses(engine, depot_m, T(x + 10, la + 1), T(x + 16, la - 2), 2, "MK");
	BuildBuses(engine, depot_m, T(x + 10, la + 1), T(x + 4, la + 4), 2, "MK2");
	BuildBuses(engine, depot_w, T(x + 10, wa + 1), T(x + 24, wa + 2), 2, "WG");
	Log("built");

	// Tile pairs a bus moves between that mark a ramp, a bend, the parting, the slip or a bridge or tunnel entered, since a
	// bus on a bridge or in a tunnel keeps its head tile.
	local marks = {};
	Mark(marks, x + 9, y - 1, x + 9, y, "join A1");
	Mark(marks, x + 9, y, x + 9, y - 1, "leave A1");
	Mark(marks, x + 26, y + 10, x + 25, y + 10, "join A2");
	Mark(marks, x + 25, y + 10, x + 26, y + 10, "leave A2");
	Mark(marks, x + 23, y + 10, x + 24, y + 10, "join B1");
	Mark(marks, x + 24, y + 10, x + 23, y + 10, "leave B1");
	Mark(marks, x + 8, y + 2, x + 8, y + 1, "join B2");
	Mark(marks, x + 8, y + 1, x + 8, y + 2, "leave B2");
	Mark(marks, x + 15, y + 8, x + 15, y + 7, "join G");
	Mark(marks, x + 15, y + 7, x + 15, y + 8, "leave G");
	Mark(marks, x + 25, y, x + 25, y + 1, "corner A");
	Mark(marks, x + 24, y + 1, x + 23, y + 1, "corner B");
	Mark(marks, x + 21, y + 1, x + 21, y + 2, "parting");
	Mark(marks, x + 15, y + 2, x + 15, y + 1, "rejoin");
	Mark(marks, x + 18, y + 4, x + 18, y + 5, "split");
	Mark(marks, x + 12, y + 2, x + 12, y + 1, "merge");
	Mark(marks, x + 25, y + 4, x + 25, y + 5, "bridge A");
	Mark(marks, x + 24, y + 8, x + 24, y + 7, "bridge B");
	Mark(marks, x + 2, y, x + 3, y, "tunnel A");
	Mark(marks, x + 6, y + 1, x + 5, y + 1, "tunnel B");
	Mark(marks, x + 11, y - 2, x + 11, y - 1, "overbridge south");
	Mark(marks, x + 11, y + 3, x + 11, y + 2, "overbridge north");
	Mark(marks, x + 17, y, x + 18, y, "gantry X");
	Mark(marks, x + 24, y + 4, x + 24, y + 3, "gantry Y");
	// Each fast-lane junction in the way the lines' shortest paths take it.
	Mark(marks, x + 8, la, x + 8, la + 1, "fast exit A");
	Mark(marks, x + 12, la + 1, x + 12, la, "fast join A");
	Mark(marks, x + 12, la + 2, x + 12, la + 1, "fast exit B");
	Mark(marks, x + 8, la + 1, x + 8, la + 2, "fast join B");
	Mark(marks, x + 8, wa, x + 8, wa + 1, "kerb exit W");
	Mark(marks, x + 12, wa + 1, x + 12, wa + 2, "kerb join W");
	Mark(marks, x + 20, la, x + 20, la + 1, "fast split");
	Mark(marks, x + 20, la + 1, x + 20, la + 2, "fast merge");
	Mark(marks, x + 16, la - 1, x + 16, la, "join K");
	Mark(marks, x + 16, la, x + 16, la - 1, "leave K");
	Mark(marks, x + 4, la + 3, x + 4, la + 2, "join K2");
	Mark(marks, x + 4, la + 2, x + 4, la + 3, "leave K2");
	Mark(marks, x + 23, wa + 2, x + 24, wa + 2, "gantry W");
	local counts = {};
	foreach (_, name in marks) counts[name] <- 0;
	foreach (_, name in via) counts[name] <- 0;
	local order_at = {};
	local right = 0;
	local wrong = 0;
	local last = {};
	// A running vehicle that keeps its tile this long has stuck.
	local moved_at = {};
	local stuck = {};
	local next_report = AIController.GetTick() + 2000;
	while (true) {
		while (AIEventController.IsEventWaiting()) {
			local event = AIEventController.GetNextEvent();
			if (event.GetEventType() == AIEvent.ET_VEHICLE_LOST) Log("lost " + AIVehicle.GetName(AIEventVehicleLost.Convert(event).GetVehicleID()));
		}
		local now = AIController.GetTick();
		foreach (v, _ in AIVehicleList()) {
			local tile = AIVehicle.GetLocation(v);
			if (!(v in last) || last[v] != tile) {
				moved_at[v] <- now;
				if (v in stuck) delete stuck[v];
			} else if (AIVehicle.GetState(v) == AIVehicle.VS_RUNNING && now - moved_at[v] > 2000 && !(v in stuck)) {
				stuck[v] <- true;
				Log("stuck " + AIVehicle.GetName(v) + " " + AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile));
			}
			if (v in last && last[v] != tile) {
				local key = last[v] + ":" + tile;
				if (key in marks) counts[marks[key]]++;
				local from_x = AIMap.GetTileX(last[v]);
				local from_y = AIMap.GetTileY(last[v]);
				local dx = AIMap.GetTileX(tile) - from_x;
				local dy = AIMap.GetTileY(tile) - from_y;
				local allowed = ExpectedSteps(x, y, from_x, from_y);
				local onto = ExpectedSteps(x, y, AIMap.GetTileX(tile), AIMap.GetTileY(tile));
				if (allowed != null && onto != null && abs(dx) + abs(dy) == 1) {
					local ok = false;
					foreach (step in allowed) ok = ok || (dx == step[0] && dy == step[1]);
					if (ok) {
						right++;
					} else {
						wrong++;
						Log("wrong way " + AIVehicle.GetName(v) + " " + from_x + "," + from_y + " to " + AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile));
					}
				}
			}
			last[v] <- tile;
			if (v in via) {
				local at = AIOrder.ResolveOrderPosition(v, AIOrder.ORDER_CURRENT);
				if (v in order_at && order_at[v] == 1 && at == 2) counts[via[v]]++;
				order_at[v] <- at;
			}
		}
		if (AIController.GetTick() >= next_report) {
			local line = "moves right " + right + " wrong " + wrong + " stuck " + stuck.len();
			foreach (name, count in counts) line += ", " + name + " " + count;
			Log(line);
			next_report += 2000;
		}
		this.Sleep(1);
	}
}
