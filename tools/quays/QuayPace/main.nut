// Ships for the quay scene. run.sh builds the quays and the pier as this company from its start script, before this
// runs; the AI adds a classic dock to the far station, builds depots and ships, and gives the orders.
class QuayPace extends AIController {
	resumed = false; // a loaded game, whose ships run already
	function Start();
	function Save() { return {built = true}; }
	function Load(version, data) { this.resumed = true; }
}

const SPACING = 400; // ticks between ships of a route, so they reach their station in the listed order

// Each route: the ships in launch order, its depot (a pair of water tiles along X), and its two stops as a tile of
// each station with the order flags there. Q's sea quay holds 6 tiles: the ferry and the big tanker leave 2, the big
// bulk carrier waits, the small tanker takes the 2.
ROUTES <- [
	{name = "quay", ships = ["Sunk Rock Ferry", "Yokohama Tanker", "Maspalomas Freighter", "Eddystone Tanker"], depot = [33, 27],
		stops = [[[30, 19], "full"], [[65, 19], "none"]]},
	{name = "pier", ships = ["Marstein Freighter", "Shark Island Livestock Ship", "Eddystone Tanker"], depot = [50, 28],
		stops = [[[50, 19], "full"], [[65, 19], "none"]]},
	{name = "canal", ships = ["Whitgift Freight Barge"], depot = [45, 10], stops = [[[35, 8], "none"], [[55, 8], "none"]]},
	{name = "river", ships = ["Whitgift Freight Barge"], depot = [45, 4], stops = [[[35, 2], "none"], [[55, 2], "none"]]},
	// The south shore's stations, each a case: a ship longer than its only stretch, a quay whose water a rival dock
	// takes, a moored ship a rival dock is built beside, and a busy quay whose waiters a pier is built beside.
	{name = "long", ships = ["Maspalomas Freighter"], depot = [25, 50], stops = [[[25, 60], "none"], [[65, 19], "none"]]},
	{name = "nomoor", ships = ["Eddystone Tanker"], depot = [40, 50], stops = [[[40, 60], "full"], [[65, 19], "none"]]},
	{name = "rival", ships = ["Eddystone Tanker"], depot = [70, 50], stops = [[[70, 60], "full"], [[65, 19], "none"]]},
	// The basin station's only runs lie on a canal basin, and its sea quay's water is shared with a rival dock.
	{name = "basin", ships = ["Eddystone Tanker"], depot = [85, 50], stops = [[[85, 60], "full"], [[65, 19], "none"]]},
	{name = "busy", ships = ["Eddystone Tanker", "Eddystone Tanker", "Eddystone Tanker", "Eddystone Tanker", "Eddystone Tanker", "Eddystone Tanker"],
		depot = [55, 50], stops = [[[55, 60], "full"], [[65, 19], "none"]]},
	// The terminal stations: two tankers at T, one moored before its tank farm, a bulk ship at B before silos and
	// cranes, and a ferry at P's pier with a passenger terminal at its root. They drop their cargo at the far quay.
	{name = "tanks", ships = ["Eddystone Tanker", "Eddystone Tanker"], depot = [80, 30], cargo = "OIL_",
		stops = [[[79, 19], "full"], [[65, 19], "unload"]]},
	{name = "bulk", ships = ["Maspalomas Freighter"], depot = [84, 34], cargo = "COAL",
		stops = [[[84, 19], "full"], [[65, 19], "unload"]]},
	{name = "ferry", ships = ["Sunk Rock Ferry"], depot = [40, 30], cargo = "PASS",
		stops = [[[40, 19], "full"], [[65, 19], "unload"]]},
];
// Routes launched once the month 3 script builds their station, after the anchor case, whose spots any earlier build
// would move. M's 6-tile quay has a tank farm behind its middle 2 tiles. The tanker must moor at an end of the
// full-speed run, so the bulk ship behind it still finds 3 free tiles while it waits for coal that never comes. The
// tanker claims from x 57, where the middle place would win on distance, so moving the depot can hide a regression.
LATE_ROUTES <- [
	{name = "middle", ships = ["Eddystone Tanker", "Maspalomas Freighter"], depot = [58, 30], cargos = ["OIL_", "COAL"],
		stops = [[[54, 19], "full"], [[65, 19], "unload"]]},
];
DOCK <- [76, 19]; // a classic dock joined to the far quay's station
NOMOOR_DOCK <- [41, 60]; // a rival station's dock beside the nomoor quay's only water
BASIN_DOCK <- [86, 60]; // a rival station's dock beside the basin station's sea quay
RIVAL_DOCK <- [72, 60]; // built in month 3 beside the moored rival tanker's stretch
RIVAL_MONTH <- 4; // April, when the month 3 script runs
MIDDLE <- [54, 19]; // M's quay, built by the month 3 script
ORDER_FLAGS <- {none = AIOrder.OF_NONE, full = AIOrder.OF_FULL_LOAD_ANY, unload = AIOrder.OF_UNLOAD | AIOrder.OF_NO_LOAD};

function Log(message) { AILog.Info("QUAYS " + message); }
function T(x, y) { return AIMap.GetTileIndex(x, y); }

function EngineNamed(name) {
	foreach (engine, _ in AIEngineList(AIVehicle.VT_WATER)) {
		if (AIEngine.IsBuildable(engine) && AIEngine.GetName(engine) == name) return engine;
	}
	return -1;
}

function CargoLabelled(label) {
	foreach (cargo, _ in AICargoList()) {
		if (AICargo.GetCargoLabel(cargo) == label) return cargo;
	}
	return -1;
}

function BuildDepots(routes, depots) {
	foreach (route in routes) {
		local depot = T(route.depot[0], route.depot[1]);
		if (!AIMarine.BuildWaterDepot(depot, depot + T(1, 0))) Log("fail depot " + route.name + " " + AIError.GetLastErrorString());
		depots[route.name] <- depot;
	}
}

// Builds, refits, orders and starts ship k of each route that has one.
function LaunchShips(routes, k, depots) {
	foreach (route in routes) {
		if (k >= route.ships.len()) continue;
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
		local label = "cargos" in route ? route.cargos[k] : ("cargo" in route ? route.cargo : null);
		local cargo = label != null ? CargoLabelled(label) : -1;
		if (cargo != -1 && AIEngine.GetCargoType(engine) != cargo && !AIVehicle.RefitVehicle(v, cargo)) Log("fail refit " + route.name + " " + AIError.GetLastErrorString());
		foreach (stop in route.stops) {
			if (!AIOrder.AppendOrder(v, T(stop[0][0], stop[0][1]), ORDER_FLAGS[stop[1]])) Log("fail order " + route.name + " " + AIError.GetLastErrorString());
		}
		AIVehicle.StartStopVehicle(v);
		Log("ship " + route.name + " " + v + " " + name);
	}
}

function QuayPace::Start() {
	if (this.resumed) {
		while (true) this.Sleep(1000);
	}
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	// The month 1 script builds the pieces once this company exists, and the last one is a river quay.
	while (!AIStation.IsValidStation(AIStation.GetStationID(T(55, 2)))) this.Sleep(10);
	local far = AIStation.GetStationID(T(65, 19));
	if (!AIMarine.BuildDock(T(DOCK[0], DOCK[1]), far)) Log("fail dock " + AIError.GetLastErrorString());
	if (!AIMarine.BuildDock(T(NOMOOR_DOCK[0], NOMOOR_DOCK[1]), AIStation.STATION_NEW)) Log("fail nomoor dock " + AIError.GetLastErrorString());
	if (!AIMarine.BuildDock(T(BASIN_DOCK[0], BASIN_DOCK[1]), AIStation.STATION_NEW)) Log("fail basin dock " + AIError.GetLastErrorString());

	local depots = {};
	BuildDepots(ROUTES, depots);
	for (local k = 0; k < 6; k++) {
		LaunchShips(ROUTES, k, depots);
		this.Sleep(SPACING);
	}
	Log("built");
	while (AIDate.GetMonth(AIDate.GetCurrentDate()) < RIVAL_MONTH) this.Sleep(20);
	if (!AIMarine.BuildDock(T(RIVAL_DOCK[0], RIVAL_DOCK[1]), AIStation.STATION_NEW)) Log("fail rival dock " + AIError.GetLastErrorString());
	Log("rival dock " + AIStation.GetStationID(T(RIVAL_DOCK[0], RIVAL_DOCK[1])));
	while (!AIStation.IsValidStation(AIStation.GetStationID(T(MIDDLE[0], MIDDLE[1])))) this.Sleep(10);
	local middle = AIStation.GetStationID(T(MIDDLE[0], MIDDLE[1]));
	// run.sh's peeps_waiting line finds it by this name, since its number depends on the order of the month 3 builds.
	if (!AIBaseStation.SetName(middle, "Middle")) Log("fail middle name " + AIError.GetLastErrorString());
	Log("middle station " + middle);
	BuildDepots(LATE_ROUTES, depots);
	for (local k = 0; k < 2; k++) {
		LaunchShips(LATE_ROUTES, k, depots);
		this.Sleep(SPACING);
	}
	while (true) this.Sleep(1000);
}
