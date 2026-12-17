// Checks the bridges the console's road drags built over the motorway, builds the ordinary roads, stops and buses round
// the two diamond interchanges the console lays, then watches the buses: which way they move on the motorway and its
// slip roads, each exit and entry they use, and their speeds through each exit.
// The scene origin comes from scene.nut, which run.sh writes. An origin below 0 only finds and logs a clear area.
require("scene.nut");

class DiamondShow extends AIController {
	loaded = false;
	function Start();
	function Save() { return {scene = 1}; }
	function Load(version, data) { this.loaded = true; }
}

function Log(message) { AILog.Info("DIAM " + message); }
function T(x, y) { return AIMap.GetTileIndex(x, y); }
function Check(ok, what) {
	if (!ok) Log("fail " + what + " " + AIError.GetLastErrorString());
	return ok;
}

// The scene's footprint round its origin: the end loops west and east of the motorway, and the crossing roads north
// and south of it.
const AREA_W0 = -10;
const AREA_W1 = 74;
const AREA_H0 = -11;
const AREA_H1 = 12;
// The motorway's east end, and each diamond's crossing road column. Diamond 1's slips are one-way road off ramps 4
// tiles either side, diamond 2's are motorway sides off splits and merges 5 tiles either side, ending in two-way road.
const EAST = 64;
const D1 = 20;
const D2 = 44;

function FindArea() {
	for (local x0 = 16; x0 < AIMap.GetMapSizeX() - AREA_W1 - 8; x0 += 4) {
		for (local y0 = 16; y0 < AIMap.GetMapSizeY() - AREA_H1 - 8; y0 += 4) {
			local clear = true;
			for (local x = x0 + AREA_W0; x <= x0 + AREA_W1 && clear; x++) {
				for (local y = y0 + AREA_H0; y <= y0 + AREA_H1 && clear; y++) clear = AITile.IsBuildable(T(x, y)) && AITile.GetMaxHeight(T(x, y)) <= 4;
			}
			if (clear) return [x0, y0];
		}
	}
	return null;
}

// The fastest bus, or the fastest at or under @p cap km/h.
function PickBus(cap = 1000) {
	local best = -1;
	foreach (engine, _ in AIEngineList(AIVehicle.VT_ROAD)) {
		if (!AIEngine.IsBuildable(engine) || AIEngine.GetRoadType(engine) != AIRoad.ROADTYPE_ROAD) continue;
		if (!AICargo.HasCargoClass(AIEngine.GetCargoType(engine), AICargo.CC_PASSENGERS) || AIEngine.GetMaxSpeed(engine) > cap) continue;
		if (best == -1 || AIEngine.GetMaxSpeed(engine) > AIEngine.GetMaxSpeed(best)) best = engine;
	}
	return best;
}

function Roads(parts, what) { foreach (p in parts) Check(AIRoad.BuildRoad(T(p[0], p[1]), T(p[2], p[3])), what); }

// Makes each straight run one-way the way it is listed, as a player's one-way drag over it does.
function OneWays(parts, what) { foreach (p in parts) Check(AIRoad.BuildOneWayRoad(T(p[0], p[1]), T(p[2], p[3])), what); }

function BuildStop(tile, front, what) {
	Check(AIRoad.BuildDriveThroughRoadStation(tile, front, AIRoad.ROADVEHTYPE_BUS, AIStation.STATION_NEW), what);
}

function BuildDepot(depot, front, what) {
	Check(AIRoad.BuildRoadDepot(depot, front), what);
	Check(AIRoad.BuildRoad(depot, front), what + " road");
}

function BuildBuses(engine, depot, a, b, count, what) {
	for (local i = 0; i < count; i++) {
		local v = AIVehicle.BuildVehicle(depot, engine);
		if (!Check(AIVehicle.IsValidVehicle(v), what)) return;
		AIOrder.AppendOrder(v, a, AIOrder.OF_NONE);
		AIOrder.AppendOrder(v, b, AIOrder.OF_NONE);
		AIVehicle.SetName(v, what + " " + i);
		AIVehicle.StartStopVehicle(v);
	}
}

// Builds a bus to leave at an exit and one to go through without stopping, then starts them together.
function BuildPair(engine, depot, exit_orders, through_orders, what) {
	local pair = [];
	foreach (i, orders in [exit_orders, through_orders]) {
		local v = AIVehicle.BuildVehicle(depot, engine);
		if (!Check(AIVehicle.IsValidVehicle(v), "pair " + what)) return;
		local flags = i == 0 ? AIOrder.OF_NONE : AIOrder.OF_NON_STOP_INTERMEDIATE;
		foreach (stop in orders) AIOrder.AppendOrder(v, stop, flags);
		AIVehicle.SetName(v, (i == 0 ? "PX" : "PT") + what);
		pair.append(v);
	}
	foreach (v in pair) AIVehicle.StartStopVehicle(v);
}

function Mark(marks, ax, ay, bx, by, name) { marks[T(ax, ay) + ":" + T(bx, by)] <- name; }

// Each one-way tile's allowed steps, for the wrong-way check: both carriageways and every slip tile that is one-way.
function Run(flows, x0, y0, x1, y1, step) {
	for (local tx = x0; tx <= x1; tx++) {
		for (local ty = y0; ty <= y1; ty++) flows[T(tx, ty)] <- [step];
	}
}

function Flows(x, y) {
	local flows = {};
	local east = [1, 0];
	local west = [-1, 0];
	local north = [0, -1];
	local south = [0, 1];
	Run(flows, x, y, x + EAST, y, east);
	Run(flows, x, y + 1, x + EAST, y + 1, west);
	foreach (exit in [x + D1 - 4, x + D2 - 5]) flows[T(exit, y)] <- [east, north];
	foreach (exit in [x + D1 + 4, x + D2 + 5]) flows[T(exit, y + 1)] <- [west, south];
	Run(flows, x + D1 - 4, y - 2, x + D1 - 4, y - 1, north);
	Run(flows, x + D1 - 3, y - 3, x + D1 - 1, y - 3, east);
	Run(flows, x + D1 + 1, y - 3, x + D1 + 3, y - 3, east);
	Run(flows, x + D1 + 4, y - 2, x + D1 + 4, y - 1, south);
	Run(flows, x + D1 + 4, y + 2, x + D1 + 4, y + 3, south);
	Run(flows, x + D1 + 1, y + 4, x + D1 + 3, y + 4, west);
	Run(flows, x + D1 - 3, y + 4, x + D1 - 1, y + 4, west);
	Run(flows, x + D1 - 4, y + 2, x + D1 - 4, y + 3, north);
	Run(flows, x + D2 - 5, y - 2, x + D2 - 5, y - 1, north);
	Run(flows, x + D2 + 5, y - 2, x + D2 + 5, y - 1, south);
	Run(flows, x + D2 + 5, y + 2, x + D2 + 5, y + 3, south);
	Run(flows, x + D2 - 5, y + 2, x + D2 - 5, y + 3, north);
	return flows;
}

// Speeds through one exit's approach on a carriageway along X: the 3 tiles before the junction tile, the junction tile,
// and whichever tile the vehicle leaves it by, the slip's first or the next motorway tile.
class Approach {
	name = null;
	tiles = null;
	slip = null;
	ahead = null;
	riders = null;
	last_exit = null;
	constructor(name, x, y, flow, slip_side) {
		this.name = name;
		this.tiles = [T(x - 3 * flow, y), T(x - 2 * flow, y), T(x - flow, y), T(x, y)];
		this.slip = T(x, y + slip_side);
		this.ahead = T(x + flow, y);
		this.riders = {};
	}
	function Watch(v, tile, now) {
		local at = null;
		foreach (i, t in this.tiles) if (t == tile) at = i;
		if (at == null && !(v in this.riders)) return;
		if (at != null) {
			if (!(v in this.riders)) this.riders[v] <- {mins = [-1, -1, -1, -1], at_junction = -1};
			local ride = this.riders[v];
			local speed = AIVehicle.GetCurrentSpeed(v);
			if (ride.mins[at] < 0 || speed < ride.mins[at]) ride.mins[at] = speed;
			if (at == 3 && ride.at_junction < 0) ride.at_junction = now;
			return;
		}
		local ride = this.riders[v];
		delete this.riders[v];
		if (ride.at_junction < 0) return;
		local leaving = tile == this.slip;
		if (!leaving && tile != this.ahead) return;
		local line = "speed " + this.name + " " + (leaving ? "exit" : "through") + " " + AIVehicle.GetName(v) + " tick " + ride.at_junction;
		line += " mins " + ride.mins[0] + "," + ride.mins[1] + "," + ride.mins[2] + "," + ride.mins[3] + " next " + AIVehicle.GetCurrentSpeed(v);
		if (!leaving && this.last_exit != null && AIVehicle.GetName(v).find("PT") == 0) line += " after exit " + (ride.at_junction - this.last_exit) + " ticks";
		if (leaving) this.last_exit = ride.at_junction;
		Log(line);
	}
}

function DiamondShow::Start() {
	if (this.loaded) while (true) this.Sleep(1000);
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	if (SCENE_X < 0) {
		local area = FindArea();
		Log(area == null ? "fail area" : "area " + area[0] + "," + area[1]);
		return;
	}
	local x = SCENE_X;
	local y = SCENE_Y;
	local levelled = AITile.LevelTiles(T(x + AREA_W0, y + AREA_H0), T(x + AREA_W1, y + AREA_H1));
	Check(levelled || AIError.GetLastError() == AITile.ERR_AREA_ALREADY_FLAT, "level");
	Log("ready");

	while (!AITile.HasTransportType(T(x + D2 - 5, y + 3), AITile.TRANSPORT_ROAD)) this.Sleep(10);
	Log("motorway seen");

	// The console's drags run in the same tick as its motorway: each crossing road and the break tests between the
	// diamonds. A bridge stands where a drag crossed and none where a drag was refused.
	local built = [["diamond 1", x + D1, y - 1, x + D1, y + 2], ["diamond 2", x + D2, y - 1, x + D2, y + 2], ["single", x + 27, y - 9, x + 29, y - 9],
			["one-way", x + 27, y - 8, x + 29, y - 8], ["parted", x + 32, y + 8, x + 36, y + 8]];
	foreach (b in built) {
		local head = T(b[1], b[2]);
		if (!AIBridge.IsBridgeTile(head) || AIBridge.GetOtherBridgeEnd(head) != T(b[3], b[4])) {
			Log("fail no bridge " + b[0]);
			continue;
		}
		local type = AIBridge.GetBridgeType(head);
		Log("bridge " + b[0] + " type " + type + " " + AIBridge.GetName(type, AIVehicle.VT_ROAD));
	}
	foreach (b in [["too long", x + 32, y - 9], ["junction", x + 29, y + 7], ["house", x + 27, y + 10], ["onto the motorway", x + 31, y - 1]]) {
		if (AIBridge.IsBridgeTile(T(b[1], b[2])) || AIRoad.IsRoadTile(T(b[1], b[2]))) Log("fail built " + b[0]);
	}

	// The end loops, each carriageway's end joined to the other's by ordinary road.
	Roads([[x, y, x - 7, y], [x - 7, y, x - 7, y + 1], [x - 7, y + 1, x, y + 1]], "west loop");
	Roads([[x + EAST, y, x + EAST + 7, y], [x + EAST + 7, y, x + EAST + 7, y + 1], [x + EAST + 7, y + 1, x + EAST, y + 1]], "east loop");

	// Diamond 1: each slip a road dragged up to the carriageway's kerb edge, which makes a ramp, and on to the crossing
	// road's junction beyond the bridge head.
	local c = x + D1;
	Roads([[c - 4, y, c - 4, y - 3], [c - 4, y - 3, c + 4, y - 3], [c + 4, y - 3, c + 4, y]], "diamond 1 north slips");
	Roads([[c + 4, y + 1, c + 4, y + 4], [c + 4, y + 4, c - 4, y + 4], [c - 4, y + 4, c - 4, y + 1]], "diamond 1 south slips");
	// One one-way drag over the whole exit slip, which leaves the ramp tile its own one-way.
	OneWays([[c - 4, y, c - 4, y - 2]], "diamond 1 A exit one-way over the ramp");
	OneWays([[c - 3, y - 3, c - 1, y - 3], [c + 1, y - 3, c + 3, y - 3], [c + 4, y - 2, c + 4, y - 1]], "diamond 1 north one-way");
	OneWays([[c + 4, y + 2, c + 4, y + 3], [c + 3, y + 4, c + 1, y + 4], [c - 1, y + 4, c - 3, y + 4], [c - 4, y + 3, c - 4, y + 2]], "diamond 1 south one-way");
	local oneway = "";
	foreach (tile in [[c - 4, y - 1], [c - 4, y - 2], [c - 2, y - 3], [c + 2, y - 3], [c + 4, y - 2], [c + 4, y - 1], [c + 4, y + 2], [c + 4, y + 3], [c + 2, y + 4], [c - 2, y + 4], [c - 4, y + 3], [c - 4, y + 2]]) {
		oneway += " " + tile[0] + "," + tile[1] + ":" + AIRoad.GetOneWayInfo(T(tile[0], tile[1]));
	}
	Log("diamond 1 one-way" + oneway);

	// Diamond 2: the console laid each slip as 2 tiles of motorway off a split or into a merge. Two-way road joins their
	// ends to the crossing road.
	c = x + D2;
	Roads([[c - 5, y - 2, c - 5, y - 5], [c - 5, y - 5, c + 5, y - 5], [c + 5, y - 5, c + 5, y - 2]], "diamond 2 north slips");
	Roads([[c + 5, y + 3, c + 5, y + 6], [c + 5, y + 6, c - 5, y + 6], [c - 5, y + 6, c - 5, y + 3]], "diamond 2 south slips");

	BuildStop(T(x - 4, y), T(x - 3, y), "stop W");
	BuildStop(T(x + EAST + 4, y + 1), T(x + EAST + 3, y + 1), "stop E");
	BuildStop(T(x + D1, y - 7), T(x + D1, y - 6), "stop N1");
	BuildStop(T(x + D1, y + 8), T(x + D1, y + 7), "stop S1");
	BuildStop(T(x + D2, y - 8), T(x + D2, y - 7), "stop N2");
	BuildStop(T(x + D2, y + 9), T(x + D2, y + 8), "stop S2");
	// Each depot opens onto its loop before the loop's stop, so a bus leaving it passes the stop.
	local depot_w = T(x - 6, y - 1);
	local depot_e = T(x + EAST + 6, y + 2);
	BuildDepot(depot_w, T(x - 6, y), "depot W");
	BuildDepot(depot_e, T(x + EAST + 6, y + 1), "depot E");

	local engine = PickBus();
	if (engine == -1) { Log("fail no bus"); return; }
	Log("bus " + AIEngine.GetName(engine) + " " + AIEngine.GetMaxSpeed(engine) + " km/h");
	local stop_w = T(x - 4, y);
	local stop_e = T(x + EAST + 4, y + 1);
	// Buses of one model keep the gap they leave a depot or stop with, 4 tiles at top speed, and on the original model a
	// bus never overtakes one as fast. So each pair leaves a depot together. One bus loads at its loop's stop and leaves at
	// diamond 1's exit, and the other, through the stop without stopping, queues behind it and follows it to the exit.
	BuildPair(engine, depot_w, [stop_w, T(x + D1, y - 7)], [stop_e, stop_w], "A1");
	BuildPair(engine, depot_e, [stop_e, T(x + D1, y + 8)], [stop_w, stop_e], "B1");
	BuildBuses(engine, depot_w, stop_w, stop_e, 4, "WE");
	BuildBuses(engine, depot_e, stop_e, stop_w, 4, "EW");
	BuildBuses(engine, depot_w, stop_w, T(x + D1, y - 7), 2, "WN1");
	BuildBuses(engine, depot_e, stop_e, T(x + D1, y + 8), 2, "ES1");
	BuildBuses(engine, depot_w, stop_w, T(x + D2, y - 8), 2, "WN2");
	BuildBuses(engine, depot_e, stop_e, T(x + D2, y + 9), 2, "ES2");
	Log("built");

	// Each exit and entry, as the move from the carriageway onto the slip or back.
	local marks = {};
	local junctions = [["1", D1, 4], ["2", D2, 5]];
	foreach (d in junctions) {
		local cx = x + d[1];
		local k = d[2];
		Mark(marks, cx - k, y, cx - k, y - 1, "exit A" + d[0]);
		Mark(marks, cx + k, y - 1, cx + k, y, "entry A" + d[0]);
		Mark(marks, cx + k, y + 1, cx + k, y + 2, "exit B" + d[0]);
		Mark(marks, cx - k, y + 2, cx - k, y + 1, "entry B" + d[0]);
	}
	local counts = {};
	foreach (_, name in marks) counts[name] <- 0;
	local flows = Flows(x, y);
	local approaches = [Approach("A1", x + D1 - 4, y, 1, -1), Approach("A2", x + D2 - 5, y, 1, -1), Approach("B1", x + D1 + 4, y + 1, -1, 1), Approach("B2", x + D2 + 5, y + 1, -1, 1)];
	local right = 0;
	local wrong = 0;
	local last = {};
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
			foreach (approach in approaches) approach.Watch(v, tile, now);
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
				local dx = AIMap.GetTileX(tile) - AIMap.GetTileX(last[v]);
				local dy = AIMap.GetTileY(tile) - AIMap.GetTileY(last[v]);
				if (last[v] in flows && tile in flows && abs(dx) + abs(dy) == 1) {
					local ok = false;
					foreach (step in flows[last[v]]) ok = ok || (dx == step[0] && dy == step[1]);
					if (ok) {
						right++;
					} else {
						wrong++;
						Log("wrong way " + AIVehicle.GetName(v) + " " + AIMap.GetTileX(last[v]) + "," + AIMap.GetTileY(last[v]) + " to " + AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile));
					}
				}
			}
			last[v] <- tile;
		}
		if (now >= next_report) {
			local line = "moves right " + right + " wrong " + wrong + " stuck " + stuck.len();
			foreach (name, count in counts) line += ", " + name + " " + count;
			Log(line);
			next_report += 2000;
		}
		this.Sleep(1);
	}
}
