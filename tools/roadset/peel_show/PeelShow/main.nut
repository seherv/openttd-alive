// Owns the company the peel scene's console drags build as. Once the console has laid the scene along X, it runs buses
// round both diamonds: in by the road diamond's entry onto A, off at the motorway diamond's split, back by its merge onto
// B and off at the road diamond's exit, so every kind of peel carries traffic for the screenshot.
// The scene origin comes from scene.nut, which run.sh writes.
require("scene.nut");

class PeelShow extends AIController {
	loaded = false;
	function Start();
	function Save() { return {buses = 1}; }
	function Load(version, data) { this.loaded = true; }
}

function Log(message) { AILog.Info("PEEL " + message); }
function Check(ok, what) {
	if (!ok) Log("fail " + what + " " + AIError.GetLastErrorString());
	return ok;
}
// A tile d along the pair and a across it, as run.sh's at() lays the scene along X.
function At(d, a) { return AIMap.GetTileIndex(SCENE_X + d, SCENE_Y + a); }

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

function PeelShow::Start() {
	if (this.loaded) while (true) this.Sleep(1000);
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	// The last drag the console lays on the X scene joins the merge's slip to the motorway diamond's crossing road.
	while (!AIRoad.AreRoadTilesConnected(At(58, 9), At(59, 9))) this.Sleep(10);
	this.Sleep(5);
	local depot = At(15, -7);
	Check(AIRoad.BuildRoadDepot(depot, At(16, -7)), "depot");
	Check(AIRoad.BuildRoad(depot, At(16, -7)), "depot road");
	Check(AIRoad.BuildDriveThroughRoadStation(At(16, -6), At(16, -5), AIRoad.ROADVEHTYPE_BUS, AIStation.STATION_NEW), "stop road diamond");
	Check(AIRoad.BuildDriveThroughRoadStation(At(62, -6), At(62, -5), AIRoad.ROADVEHTYPE_BUS, AIStation.STATION_NEW), "stop motorway diamond");
	local engine = PickBus();
	if (!Check(engine != -1, "no bus")) return;
	Log("bus " + AIEngine.GetName(engine));
	for (local i = 0; i < 10; i++) {
		local v = AIVehicle.BuildVehicle(depot, engine);
		if (!Check(AIVehicle.IsValidVehicle(v), "build bus")) return;
		AIOrder.AppendOrder(v, At(16, -6), AIOrder.OF_NONE);
		AIOrder.AppendOrder(v, At(62, -6), AIOrder.OF_NONE);
		AIVehicle.StartStopVehicle(v);
		this.Sleep(120);
	}
	Log("buses running");
	while (true) this.Sleep(1000);
}
