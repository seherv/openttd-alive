class VehShow extends AIController {
	function Start();
}

// vehicle_game.py writes layout.nut beside this file: AREA, the layout's size, and what to build and buy in it, each tile counted from
// the area's north corner. ROADS run between tile centres, DEPOTS face their front tile, STOPS are drive-through truck stops along the
// axis toward their second tile, and TRAM_ROADS, TRAM_DEPOTS and TRAM_STOPS the same in tram track. POSES lists what to buy for
// posing, each with whether it is a tram, from the TRAM_POSE_DEPOT if so, else the POSE_DEPOT. LINEUPS lists each strip's depot,
// stop, far depot and vehicles front first, TURNS each turning semi's depot and far depot.
require("layout.nut");
// Tiles from every town centre to the area, so no town grows into it.
TOWN_GAP <- 24;

function Log(message) { AILog.Info("VEHSHOW " + message); }
function Where(tile) { return AIMap.GetTileX(tile) + " " + AIMap.GetTileY(tile); }
function Larger(a, b) { return a > b ? a : b; }

// The first free stretch of land the size of the area, TOWN_GAP from every town. Returns its north tile, or -1.
function FindArea() {
	local towns = AITownList();
	for (local y = 8; y + AREA[1] + 8 < AIMap.GetMapSizeY(); y += 8) {
		for (local x = 8; x + AREA[0] + 8 < AIMap.GetMapSizeX(); x += 8) {
			local near = false;
			foreach (town, _ in towns) {
				local centre = AITown.GetLocation(town);
				local dx = Larger(0, Larger(x - AIMap.GetTileX(centre), AIMap.GetTileX(centre) - (x + AREA[0] - 1)));
				local dy = Larger(0, Larger(y - AIMap.GetTileY(centre), AIMap.GetTileY(centre) - (y + AREA[1] - 1)));
				if (dx + dy < TOWN_GAP) near = true;
			}
			local corner = AIMap.GetTileIndex(x, y);
			if (!near && AITile.IsBuildableRectangle(corner, AREA[0], AREA[1])) return corner;
		}
	}
	return -1;
}

function TramType() {
	foreach (rt, _ in AIRoadTypeList(AIRoad.ROADTRAMTYPES_TRAM)) return rt;
	return -1;
}

function EngineNamed(name) {
	local engines = AIEngineList(AIVehicle.VT_ROAD);
	engines.Valuate(AIEngine.IsBuildable);
	engines.KeepValue(1);
	foreach (engine, _ in engines) {
		if (AIEngine.GetName(engine) == name) return engine;
	}
	return -1;
}

// Logs what a vehicle new in its depot carries in each cargo, then what a refit to each cargo it takes would carry.
function LogCapacities(vehicle) {
	local engine = AIVehicle.GetEngineType(vehicle);
	local now = "capacity|" + AIEngine.GetName(engine) + "|now";
	local refit = "capacity|" + AIEngine.GetName(engine) + "|refit";
	foreach (cargo, _ in AICargoList()) {
		local label = AICargo.GetCargoLabel(cargo);
		local carried = AIVehicle.GetCapacity(vehicle, cargo);
		if (carried > 0) now += "|" + label + " " + carried;
		if (AIEngine.CanRefitCargo(engine, cargo)) refit += "|" + label + " " + AIVehicle.GetRefitCapacity(vehicle, cargo);
	}
	Log(now);
	Log(refit);
}

function Buy(depot, name) {
	local vehicle = AIVehicle.BuildVehicle(depot, EngineNamed(name));
	if (!AIVehicle.IsValidVehicle(vehicle)) Log("failed to buy " + name + ": " + AIError.GetLastErrorString());
	return vehicle;
}

// Roads, depots and drive-through truck stops in the current road or tram type.
function BuildType(at, roads, depots, stops) {
	foreach (road in roads) {
		if (!AIRoad.BuildRoad(at(road[0]), at(road[1]))) Log("failed road at " + Where(at(road[0])) + ": " + AIError.GetLastErrorString());
	}
	foreach (depot in depots) {
		if (!AIRoad.BuildRoadDepot(at(depot[0]), at(depot[1])) || !AIRoad.BuildRoad(at(depot[0]), at(depot[1]))) {
			Log("failed depot at " + Where(at(depot[0])) + ": " + AIError.GetLastErrorString());
		}
	}
	foreach (stop in stops) {
		if (!AIRoad.BuildDriveThroughRoadStation(at(stop[0]), at(stop[1]), AIRoad.ROADVEHTYPE_TRUCK, AIStation.STATION_NEW)) {
			Log("failed stop at " + Where(at(stop[0])) + ": " + AIError.GetLastErrorString());
		}
	}
}

function Build(corner) {
	local at = function(spot) : (corner) { return corner + AIMap.GetTileIndex(spot[0], spot[1]); };
	// Levelled to the height of the north corner, which also keeps every road flat.
	if (!AITile.LevelTiles(corner, at([AREA[0] - 1, AREA[1] - 1])) && AIError.GetLastError() != AITile.ERR_AREA_ALREADY_FLAT) {
		Log("failed to level: " + AIError.GetLastErrorString());
	}
	BuildType(at, ROADS, DEPOTS, STOPS);
	local tram = TramType();
	if (tram == -1) {
		Log("failed to find a tram type");
		return at;
	}
	AIRoad.SetCurrentRoadType(tram);
	BuildType(at, TRAM_ROADS, TRAM_DEPOTS, TRAM_STOPS);
	AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	return at;
}

// Each vehicle that can call at the stop waits to full load there, and the rest head for the far depot. A non-caller drives past a
// vehicle loading in the stop's lay-by, so it queues only behind a caller waiting in the lane.
function StartLineup(at, lineup) {
	local out = [];
	foreach (name in lineup[4]) {
		local vehicle = Buy(at(lineup[1]), name);
		if (!AIVehicle.IsValidVehicle(vehicle)) continue;
		if (!AIOrder.AppendOrder(vehicle, at(lineup[2]), AIOrder.OF_NON_STOP_INTERMEDIATE | AIOrder.OF_FULL_LOAD_ANY)) {
			AIOrder.AppendOrder(vehicle, at(lineup[3]), AIOrder.OF_NON_STOP_INTERMEDIATE);
		}
		AIVehicle.StartStopVehicle(vehicle);
		out.append(vehicle);
		AIController.Sleep(74);
	}
	return out;
}

// Stops a line-up after it stands still a while, so no vehicle in it overtakes during the shots.
function StopLineup(vehicles) {
	local still = 0;
	for (local wait = 0; wait < 100 && still < 4; wait++) {
		AIController.Sleep(20);
		local moving = false;
		foreach (vehicle in vehicles) {
			if (AIVehicle.GetCurrentSpeed(vehicle) > 0 || AIVehicle.IsInDepot(vehicle)) moving = true;
		}
		still = moving ? 0 : still + 1;
	}
	foreach (vehicle in vehicles) AIVehicle.StartStopVehicle(vehicle);
	return still >= 4;
}

function VehShow::Start() {
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	// Red, the company colour vehicle_game.py expects on both company ramps.
	AICompany.SetPrimaryLiveryColour(AICompany.LS_DEFAULT, AICompany.COLOUR_RED);
	AICompany.SetSecondaryLiveryColour(AICompany.LS_DEFAULT, AICompany.COLOUR_RED);
	AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	if (AIVehicleList().Count() > 0) {
		Log("vehicles already bought");
		while (true) this.Sleep(1000);
	}
	local corner = FindArea();
	if (corner == -1) {
		Log("failed to find free land for the layout");
		return;
	}
	Log("area " + Where(corner));
	local sold = AIEngineList(AIVehicle.VT_ROAD);
	sold.Valuate(AIEngine.IsBuildable);
	sold.KeepValue(1);
	foreach (engine, _ in sold) Log("sold|" + AIEngine.GetName(engine));
	local at = Build(corner);

	local lineups = [];
	foreach (lineup in LINEUPS) lineups.append([lineup[0], StartLineup(at, lineup)]);
	local logged = {};
	foreach (n, pose in POSES) {
		local name = pose[0];
		local vehicle = Buy(at(pose[1] ? TRAM_POSE_DEPOT : POSE_DEPOT), name);
		if (!AIVehicle.IsValidVehicle(vehicle)) continue;
		if (!(name in logged)) {
			LogCapacities(vehicle);
			logged[name] <- true;
		}
		Log("pose " + n + " " + vehicle);
	}
	// Left in their depots, for peeps_vehturn to drive.
	foreach (n, turn in TURNS) {
		local vehicle = Buy(at(turn[2]), turn[1]);
		if (!AIVehicle.IsValidVehicle(vehicle)) continue;
		AIOrder.AppendOrder(vehicle, at(turn[3]), AIOrder.OF_NON_STOP_INTERMEDIATE);
		Log("turn " + n + " " + vehicle);
	}
	foreach (lineup in lineups) {
		Log("lineup " + lineup[0] + (StopLineup(lineup[1]) ? " stopped" : " still moving, stopped anyway"));
		foreach (vehicle in lineup[1]) Log("lineup " + lineup[0] + " vehicle " + vehicle);
	}
	Log("ready");
	while (true) this.Sleep(1000);
}
