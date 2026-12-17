// Runs buses along each strip of the ramp drive scene (drive.py), whose interchanges nothing but the motorway joins.
// Each call is logged, so a bus that calls everywhere drove every ramp. STRIPS comes from scene.nut.
require("scene.nut");

// Out on one carriageway and back on the other, by the interchange between both times.
STOPS_IN_TURN <- [0, 1, 2, 1];

class RampDrive extends AIController {
	buses = null;
	constructor() { this.buses = []; }
	function Start();
	function Save() { return {}; }
	function Load(version, data) {}
	function BuildStrip(strip, engine);
	function LogCalls();
	function LogStuck();
}

function Log(message) { AILog.Info("DRIVE " + message); }
function Check(ok, what) {
	if (!ok) Log("fail " + what + " " + AIError.GetLastErrorString());
	return ok;
}
function Tile(at) { return AIMap.GetTileIndex(at[0], at[1]); }

// The fastest bus that runs on plain road.
function PickBus() {
	local best = -1;
	foreach (engine, _ in AIEngineList(AIVehicle.VT_ROAD)) {
		if (!AIEngine.IsBuildable(engine) || AIEngine.GetRoadType(engine) != AIRoad.ROADTYPE_ROAD) continue;
		if (!AICargo.HasCargoClass(AIEngine.GetCargoType(engine), AICargo.CC_PASSENGERS)) continue;
		if (best == -1 || AIEngine.GetMaxSpeed(engine) > AIEngine.GetMaxSpeed(best)) best = engine;
	}
	return best;
}

function RampDrive::BuildStrip(strip, engine) {
	local depot = Tile(strip.depot[0]);
	local depot_front = Tile(strip.depot[1]);
	if (!Check(AIRoad.BuildRoadDepot(depot, depot_front), "depot " + strip.name)) return;
	if (!Check(AIRoad.BuildRoad(depot, depot_front), "depot road " + strip.name)) return;
	foreach (stop in strip.stops) {
		if (!Check(AIRoad.BuildDriveThroughRoadStation(Tile(stop[0]), Tile(stop[1]), AIRoad.ROADVEHTYPE_BUS, AIStation.STATION_NEW), "stop " + strip.name)) return;
	}
	for (local i = 0; i < 2; i++) {
		local bus = AIVehicle.BuildVehicle(depot, engine);
		if (!Check(AIVehicle.IsValidVehicle(bus), "bus " + strip.name)) return;
		foreach (stop in STOPS_IN_TURN) AIOrder.AppendOrder(bus, Tile(strip.stops[stop][0]), AIOrder.OF_NONE);
		AIVehicle.StartStopVehicle(bus);
		this.buses.append({bus = bus, strip = strip, order = -1, seen = -1, since = 0});
	}
}

// An empty bus leaves its stop too fast to be seen there, so a call is its order moving on near the stop.
function RampDrive::LogCalls() {
	foreach (run in this.buses) {
		local order = AIOrder.ResolveOrderPosition(run.bus, AIOrder.ORDER_CURRENT);
		if (order == run.order) continue;
		local called = run.order;
		run.order = order;
		if (called == -1) continue;
		local stop = STOPS_IN_TURN[called];
		local apart = AIMap.DistanceManhattan(AIVehicle.GetLocation(run.bus), Tile(run.strip.stops[stop][0]));
		Log((apart <= 6 ? "call " : "fail skipped ") + run.strip.name + " " + run.bus + " " + stop);
	}
}

// A bus that stands on one tile for 3 days is stuck, as none waits that long at an empty stop.
function RampDrive::LogStuck() {
	local today = AIDate.GetCurrentDate();
	foreach (run in this.buses) {
		local here = AIVehicle.GetLocation(run.bus);
		if (here != run.seen) {
			run.seen = here;
			run.since = today;
		} else if (run.since != 0 && today - run.since > 3) {
			Log("stuck " + run.strip.name + " " + run.bus + " at " + AIMap.GetTileX(here) + "," + AIMap.GetTileY(here) + " state " + AIVehicle.GetState(run.bus) + " bound for " + run.order);
			run.since = 0;
		}
	}
}

function RampDrive::Start() {
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	// The console lays the whole scene at once, in the second month.
	local last = STRIPS[STRIPS.len() - 1].stops[2];
	while (!AIRoad.AreRoadTilesConnected(Tile(last[0]), Tile(last[1]))) this.Sleep(10);
	this.Sleep(5);
	local engine = PickBus();
	if (!Check(engine != -1, "no bus")) return;
	foreach (strip in STRIPS) this.BuildStrip(strip, engine);
	Log("buses " + this.buses.len());
	while (true) {
		this.LogCalls();
		this.LogStuck();
		this.Sleep(5);
	}
}
