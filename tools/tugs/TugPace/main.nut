// Ships for the tug scene. run.sh builds the quays as this company from its start script, before this runs; the AI
// adds a classic dock as every route's far end, builds depots and ships, gives the orders, and breaks the runs of the
// break routes once their big ship lies held for its pilot and tugs.
class TugPace extends AIController {
	resumed = false; // a loaded game, whose ships run already
	function Start();
	function Save() { return {built = true}; }
	function Load(version, data) { this.resumed = true; }
}

const SPACING = 300; // ticks between ships of a route
const HELD_TICKS = 30; // ticks a big ship lies still off its quay before the AI counts it held for its escort
const BREAK_DELAY = 60; // ticks after the hold before a break, so the boats are out of their depot

// Each route: its ships in launch order, its depot (a pair of water tiles along X) and its stops as a tile of each
// station. "far" is the classic dock every sea route ends at. E holds a ferry that full-loads for good, so the big ship
// moors beside it. T's two big ships share one escort and take turns, the first full-loading for good, so the second
// moors beside a moored big ship. P's two big ships take turns on the town's staff. N lies on the canal, whose depot goes once its
// ship is out. The break routes each hold one big ship and a break: their depot removed, the orders skipped, a buoy on
// the berth's water, the quay demolished.
ROUTES <- [
	{name = "escort", ships = ["Sunk Rock Ferry", "Maspalomas Freighter"], depot = [33, 27], stops = [[30, 19], "far"], full = [true, false]},
	{name = "turns", ships = ["Yokohama Tanker", "Maspalomas Freighter"], depot = [53, 28], stops = [[50, 19], "far"], full = [true, false]},
	{name = "staffed", ships = ["Maspalomas Freighter", "Maspalomas Freighter"], depot = [240, 225], stops = [[229, 234], [236, 234]]},
	{name = "nodepot", ships = ["Maspalomas Freighter"], depot = [45, 10], stops = [[35, 8], [55, 8]]},
	{name = "depot", ships = ["Maspalomas Freighter"], depot = [25, 50], stops = [[24, 60], "far"], brk = "depot"},
	{name = "orders", ships = ["Maspalomas Freighter"], depot = [35, 50], stops = [[34, 60], "far"], brk = "orders"},
	{name = "berth", ships = ["Maspalomas Freighter"], depot = [45, 50], stops = [[44, 60], "far"], brk = "berth"},
	{name = "station", ships = ["Maspalomas Freighter"], depot = [61, 50], stops = [[60, 60], "far"], brk = "station"},
];
FAR <- [76, 19];

function Log(message) { AILog.Info("TUGS " + message); }
function T(x, y) { return AIMap.GetTileIndex(x, y); }

function EngineNamed(name) {
	foreach (engine, _ in AIEngineList(AIVehicle.VT_WATER)) {
		if (AIEngine.IsBuildable(engine) && AIEngine.GetName(engine) == name) return engine;
	}
	return -1;
}

function StopTile(stop) { return stop == "far" ? T(FAR[0], FAR[1]) : T(stop[0], stop[1]); }

// Builds, orders and starts ship k of each route that has one, the canal's alone or all the others. Notes each break
// route's big ship.
function LaunchShips(k, depots, watched, canal) {
	foreach (route in ROUTES) {
		if (k >= route.ships.len() || (route.name == "nodepot") != canal) continue;
		local name = route.ships[k];
		local engine = EngineNamed(name);
		if (engine == -1) {
			Log("fail engine " + name);
			continue;
		}
		local v = AIVehicle.BuildVehicle(depots[route.name], engine);
		if (!AIVehicle.IsValidVehicle(v)) {
			Log("fail ship " + route.name + " " + name + " " + AIError.GetLastErrorString());
			continue;
		}
		local full = "full" in route && route.full[k];
		foreach (i, stop in route.stops) {
			local flags = i == 0 && full ? AIOrder.OF_FULL_LOAD_ANY : AIOrder.OF_NONE;
			if (!AIOrder.AppendOrder(v, StopTile(stop), flags)) Log("fail order " + route.name + " " + AIError.GetLastErrorString());
		}
		AIVehicle.StartStopVehicle(v);
		Log("ship " + route.name + " " + v + " " + name);
		if ("brk" in route) watched.append({route = route, ship = v, still = 0, phase = "watch", wait = 0});
	}
}

// Whether the watched ship lies still 2 to 8 tiles off its route's quay, heading there, as one held for its escort.
function LiesOff(w) {
	local quay = StopTile(w.route.stops[0]);
	if (AIVehicle.GetCurrentSpeed(w.ship) != 0 || AIVehicle.GetState(w.ship) != AIVehicle.VS_RUNNING) return false;
	local distance = AIMap.DistanceManhattan(AIVehicle.GetLocation(w.ship), quay);
	if (distance < 2 || distance > 8) return false;
	return AIOrder.GetOrderDestination(w.ship, AIOrder.ORDER_CURRENT) == quay || AIStation.GetStationID(AIOrder.GetOrderDestination(w.ship, AIOrder.ORDER_CURRENT)) == AIStation.GetStationID(quay);
}

// One step of a break route's watch: a held count, then its break, then for the berth case the buoy taken away.
function StepWatch(w) {
	local quay = StopTile(w.route.stops[0]);
	if (w.phase == "watch") {
		w.still = LiesOff(w) ? w.still + 1 : 0;
		if (w.still * 5 >= HELD_TICKS) {
			w.phase = "delay";
			Log("held " + w.route.name + " " + w.ship);
		}
		return;
	}
	if (w.phase == "delay") {
		w.wait++;
		if (w.wait * 5 < BREAK_DELAY) return;
		w.phase = "break";
	}
	if (w.phase == "break") {
		local done = false;
		if (w.route.brk == "depot") {
			done = AIMarine.RemoveWaterDepot(T(w.route.depot[0], w.route.depot[1]));
		} else if (w.route.brk == "orders") {
			done = AIOrder.SkipToOrder(w.ship, 1);
		} else if (w.route.brk == "berth") {
			// The quay at y 60 moors ships on the water north of it, so a buoy there takes the berth's middle tile.
			done = AIMarine.BuildBuoy(quay + T(1, -1));
		} else if (w.route.brk == "station") {
			done = true;
			for (local i = 0; i < 3; i++) {
				local tile = quay + T(i, 0);
				if (AITile.IsStationTile(tile) && !AITile.DemolishTile(tile)) done = false;
			}
		}
		if (done) {
			Log("break " + w.route.brk + " " + w.ship);
			w.phase = w.route.brk == "berth" ? "buoy" : "done";
			w.wait = 0;
		}
		return;
	}
	if (w.phase == "buoy") {
		w.wait++;
		if (w.wait * 5 < 600) return;
		if (AIMarine.RemoveBuoy(quay + T(1, -1))) {
			Log("unbreak berth " + w.ship);
			w.phase = "done";
		}
	}
}

function TugPace::Start() {
	if (this.resumed) {
		while (true) this.Sleep(1000);
	}
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	// The month 1 script builds the quays once this company exists, and the last one is the pocket canal's far quay.
	while (!AIStation.IsValidStation(AIStation.GetStationID(T(236, 234)))) this.Sleep(10);
	if (!AIMarine.BuildDock(T(FAR[0], FAR[1]), AIStation.STATION_NEW)) Log("fail dock " + AIError.GetLastErrorString());
	foreach (route in ROUTES) {
		Log("station " + route.name + " " + AIStation.GetStationID(StopTile(route.stops[0])));
	}
	Log("station far " + AIStation.GetStationID(T(FAR[0], FAR[1])));
	local depots = {};
	foreach (route in ROUTES) {
		local depot = T(route.depot[0], route.depot[1]);
		if (!AIMarine.BuildWaterDepot(depot, depot + T(1, 0))) Log("fail depot " + route.name + " " + AIError.GetLastErrorString());
		depots[route.name] <- depot;
	}
	local watched = [];
	// The canal's depot goes as soon as its ship is out, before it claims a berth, so no depot shares N's water.
	LaunchShips(0, depots, watched, true);
	while (!AIMarine.RemoveWaterDepot(depots["nodepot"])) this.Sleep(1);
	Log("canal depot gone");
	// The break routes' ships go first, so the watch runs from their first call.
	LaunchShips(0, depots, watched, false);
	local ticks = 0;
	while (true) {
		foreach (w in watched) StepWatch(w);
		this.Sleep(5);
		ticks += 5;
		if (ticks == SPACING) {
			LaunchShips(1, depots, watched, false);
			Log("built");
		}
	}
}
