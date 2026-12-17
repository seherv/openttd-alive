// Levels the diagonal motorway scene and raises the tunnel case's hills before the console lays it, then closes each
// block's ends with an ordinary road loop holding a stop, so buses drive each block end to end, out on side A and back
// on side B. Logs each bus's trips, any bus that keeps its tile, and lost vehicles. scene.nut, which motorway.sh
// writes, holds the area, the hills and each block's end tiles, side A's first.
require("scene.nut");

class MotorwayDiagShow extends AIController {
	loaded = false;
	function Start();
	function Save() { return {scene = 1}; }
	function Load(version, data) { this.loaded = true; }
}

function Log(message) { AILog.Info("MDSH " + message); }
function T(p) { return AIMap.GetTileIndex(p[0], p[1]); }
function Check(ok, what) {
	if (!ok) Log("fail " + what + " " + AIError.GetLastErrorString());
	return ok;
}

function PickBus() {
	local best = -1;
	foreach (engine, _ in AIEngineList(AIVehicle.VT_ROAD)) {
		if (!AIEngine.IsBuildable(engine) || AIEngine.GetRoadType(engine) != AIRoad.ROADTYPE_ROAD) continue;
		if (!AICargo.HasCargoClass(AIEngine.GetCargoType(engine), AICargo.CC_PASSENGERS) || AIEngine.IsArticulated(engine)) continue;
		if (best == -1 || AIEngine.GetMaxSpeed(engine) > AIEngine.GetMaxSpeed(best)) best = engine;
	}
	return best;
}

function Road(a, b, what) { Check(AIRoad.BuildRoad(T(a), T(b)), what); }

// A loop off the motorway end tiles @p a (side A's) and @p b, @p out tiles past them along @p step, with a stop on
// the loop's leg off @p stop_end. Returns the stop tile and the tile the loop's leg runs on to past it.
function EndLoop(a, b, step, out, stop_end, what) {
	local a_far = [a[0] + step[0] * out, a[1] + step[1] * out];
	local b_far = [b[0] + step[0] * out, b[1] + step[1] * out];
	Road(a, a_far, what + " loop");
	Road(a_far, b_far, what + " loop");
	Road(b_far, b, what + " loop");
	local end = stop_end == 0 ? a : b;
	local stop = [end[0] + step[0] * 2, end[1] + step[1] * 2];
	local front = [end[0] + step[0], end[1] + step[1]];
	Check(AIRoad.BuildDriveThroughRoadStation(T(stop), T(front), AIRoad.ROADVEHTYPE_BUS, AIStation.STATION_NEW), what + " stop");
	return [stop, front];
}

function MotorwayDiagShow::Start() {
	if (this.loaded) while (true) this.Sleep(1000);
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	local levelled = AITile.LevelTiles(T([AREA[0], AREA[1]]), T([AREA[2], AREA[3]]));
	Check(levelled || AIError.GetLastError() == AITile.ERR_AREA_ALREADY_FLAT, "level");
	// Each hill raises a block of corners six wide and two deep, so its east tile slopes for a tunnel mouth.
	foreach (hill in HILLS) {
		for (local cx = hill[0]; cx <= hill[0] + 5; cx++) {
			for (local cy = hill[1]; cy <= hill[1] + 1; cy++) Check(AITile.RaiseTile(T([cx, cy]), AITile.SLOPE_N), "raise");
		}
	}
	Log("ready");
	foreach (tile in [UP_FAR[1], LEVEL_FAR[1]]) {
		while (!AITile.HasTransportType(T(tile), AITile.TRANSPORT_ROAD)) this.Sleep(10);
	}
	this.Sleep(10);
	Log("motorway seen");

	local engine = PickBus();
	if (!Check(engine != -1, "no bus engine")) return;
	local blocks = [["upright", UP_WEST, UP_FAR, 1], ["level", LEVEL_WEST, LEVEL_FAR, -1]];
	foreach (block in blocks) {
		local name = block[0];
		local west = EndLoop(block[1][0], block[1][1], [-1, 0], 3, 1, name + " west");
		local far = EndLoop(block[2][0], block[2][1], [0, block[3]], 3, 0, name + " far");
		// The depot opens onto the west loop's far corner from beyond it.
		local corner = [block[1][1][0] - 3, block[1][1][1]];
		local depot = [corner[0] - 1, corner[1]];
		Check(AIRoad.BuildRoadDepot(T(depot), T(corner)), name + " depot");
		Check(AIRoad.BuildRoad(T(depot), T(corner)), name + " depot road");
		for (local i = 0; i < 3; i++) {
			local v = AIVehicle.BuildVehicle(T(depot), engine);
			if (!Check(AIVehicle.IsValidVehicle(v), name + " bus")) break;
			AIOrder.AppendOrder(v, T(west[0]), AIOrder.OF_NONE);
			AIOrder.AppendOrder(v, T(far[0]), AIOrder.OF_NONE);
			AIVehicle.SetName(v, name + " " + i);
			AIVehicle.StartStopVehicle(v);
		}
	}
	Log("built");

	// A trip counts each time a bus's order moves on, so a bus that went end to end and back has made two.
	local trips = {};
	local order_at = {};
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
			if (!(v in last) || last[v] != tile) {
				moved_at[v] <- now;
				if (v in stuck) delete stuck[v];
			} else if (AIVehicle.GetState(v) == AIVehicle.VS_RUNNING && now - moved_at[v] > 2000 && !(v in stuck)) {
				stuck[v] <- true;
				Log("stuck " + AIVehicle.GetName(v) + " " + AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile));
			}
			last[v] <- tile;
			local at = AIOrder.ResolveOrderPosition(v, AIOrder.ORDER_CURRENT);
			if (!(v in trips)) trips[v] <- 0;
			if (v in order_at && order_at[v] != at) trips[v]++;
			order_at[v] <- at;
		}
		if (now >= next_report) {
			local line = "trips";
			foreach (v, count in trips) line += " " + AIVehicle.GetName(v).slice(0, 1) + AIVehicle.GetName(v).slice(-1) + "=" + count;
			Log(line);
			next_report += 2000;
		}
		this.Sleep(1);
	}
}
