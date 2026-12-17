class CraftLine extends AIController {
	function Start();
}

// craft_line.py writes lines.nut beside this file: AIR, true for aircraft and false for ships, ROSTER, the name of every
// item of the set with the labels it refits to, and LINES, each line's item, the label it is refit to, whether it needs a
// city airport, whether it full loads, and the labels and loads it is watched for: its cargo and an airliner's mail hold.
// Each line is straight, PITCH tiles from the last, with a stop at each end named L<n>A and L<n>B, which the month scripts
// supply by name. A ship line is a canal with a dock at each end and a depot beside it, an aircraft line two airports, a
// commuter one or a city one for a large plane. One vehicle loads at A, full loading or taking what waits, and unloads at
// B, logged as its watched loads fill and empty, with every running cost it reports. A second, the same, stays stopped in
// the depot for the depot window's shot.
require("lines.nut");
SHIP_PITCH <- 4;
SHIP_GAP <- 12;  // canal between the two docks
AIR_PITCH <- 8;
AIR_GAP <- 40;  // tiles between the two airports
TOWN_GAP <- 24;
WATCH_TICKS <- 1;

function Log(message) { AILog.Info("CRAFTLINE " + message); }
function Where(tile) { return AIMap.GetTileX(tile) + " " + AIMap.GetTileY(tile); }
function Larger(a, b) { return a > b ? a : b; }

function CargoByLabel(label) {
	foreach (cargo, _ in AICargoList()) if (AICargo.GetCargoLabel(cargo) == label) return cargo;
	return -1;
}

function VehicleType() { return AIR ? AIVehicle.VT_AIR : AIVehicle.VT_WATER; }

function EngineNamed(name) {
	foreach (engine, _ in AIEngineList(VehicleType())) {
		if (AIEngine.IsBuildable(engine) && AIEngine.GetName(engine) == name) return engine;
	}
	return -1;
}

// The first free stretch of land of w by h tiles, TOWN_GAP from every town. Returns its north tile, or -1.
function FindArea(w, h) {
	local towns = AITownList();
	for (local y = 8; y + h + 8 < AIMap.GetMapSizeY(); y += 8) {
		for (local x = 8; x + w + 8 < AIMap.GetMapSizeX(); x += 8) {
			local near = false;
			foreach (town, _ in towns) {
				local centre = AITown.GetLocation(town);
				local dx = Larger(0, Larger(x - AIMap.GetTileX(centre), AIMap.GetTileX(centre) - (x + w - 1)));
				local dy = Larger(0, Larger(y - AIMap.GetTileY(centre), AIMap.GetTileY(centre) - (y + h - 1)));
				if (dx + dy < TOWN_GAP) near = true;
			}
			local corner = AIMap.GetTileIndex(x, y);
			if (!near && AITile.IsBuildableRectangle(corner, w, h)) return corner;
		}
	}
	return -1;
}

// A vehicle of the line's item refit to the line's label, or -1.
function Build(depot, line) {
	local vehicle = AIVehicle.BuildVehicle(depot, EngineNamed(line[0]));
	if (!AIVehicle.IsValidVehicle(vehicle)) return -1;
	local cargo = CargoByLabel(line[1]);
	if (AIVehicle.GetCapacity(vehicle, cargo) == 0 && !AIVehicle.RefitVehicle(vehicle, cargo)) return -1;
	return vehicle;
}

function Named(tile, name) { return AIStation.SetName(AIStation.GetStationID(tile), name); }

// A canal with a dock at each end, each on a tile raised to slope down to the canal, and a depot off its middle.
// Returns the depot, or -1.
function BuildShipLine(at, n) {
	local y = 1 + SHIP_PITCH * n;
	local far = 3 + SHIP_GAP;
	local depot = at(2 + SHIP_GAP / 2, y + 1);
	local ok = AITile.RaiseTile(at(1, y), AITile.SLOPE_NE) && AITile.RaiseTile(at(far, y), AITile.SLOPE_SW);
	for (local x = 2; ok && x < far; x++) ok = AIMarine.BuildCanal(at(x, y));
	ok = ok && AIMarine.BuildCanal(depot) && AIMarine.BuildCanal(at(2 + SHIP_GAP / 2, y + 2))
		&& AIMarine.BuildWaterDepot(depot, at(2 + SHIP_GAP / 2, y))
		&& AIMarine.BuildDock(at(1, y), AIStation.STATION_NEW) && Named(at(1, y), "L" + n + "A")
		&& AIMarine.BuildDock(at(far, y), AIStation.STATION_NEW) && Named(at(far, y), "L" + n + "B");
	if (!ok) {
		Log("failed L" + n + ": canal at " + Where(at(1, y)) + ": " + AIError.GetLastErrorString());
		return -1;
	}
	return depot;
}

// Two airports, commuter ones or city ones for a large plane. Returns A's hangar, or -1.
function BuildAirLine(at, n, large) {
	local type = large ? AIAirport.AT_LARGE : AIAirport.AT_COMMUTER;
	local y = 1 + AIR_PITCH * n;
	local ok = AIAirport.BuildAirport(at(1, y), type, AIStation.STATION_NEW) && Named(at(1, y), "L" + n + "A")
		&& AIAirport.BuildAirport(at(1 + AIR_GAP, y), type, AIStation.STATION_NEW) && Named(at(1 + AIR_GAP, y), "L" + n + "B");
	if (!ok) {
		Log("failed L" + n + ": airports at " + Where(at(1, y)) + ": " + AIError.GetLastErrorString());
		return -1;
	}
	return AIAirport.GetHangarOfAirport(at(1, y));
}

// Each item's purchase list figures, every cargo it refits to, and its capacity in each refit, bought alone in the depot and sold again.
function LogRoster(depot) {
	foreach (entry in ROSTER) {
		local engine = EngineNamed(entry[0]);
		if (engine == -1) {
			Log("failed " + entry[0] + ": not sold");
			continue;
		}
		Log("engine|" + entry[0] + "|price " + AIEngine.GetPrice(engine) + "|running " + AIEngine.GetRunningCost(engine) + "|speed "
			+ AIEngine.GetMaxSpeed(engine) + "|life " + AIEngine.GetMaxAge(engine) / 366 + "|capacity " + AIEngine.GetCapacity(engine)
			+ "|large " + (AIR && AIEngine.GetPlaneType(engine) == AIAirport.PT_BIG_PLANE ? 1 : 0));
		local refit_all = "refitall|" + entry[0] + "|";
		foreach (cargo, _ in AICargoList()) {
			if (AIEngine.CanRefitCargo(engine, cargo)) refit_all += " " + AICargo.GetCargoLabel(cargo);
		}
		Log(refit_all);
		local vehicle = AIVehicle.BuildVehicle(depot, engine);
		if (!AIVehicle.IsValidVehicle(vehicle)) {
			Log("failed " + entry[0] + ": " + AIError.GetLastErrorString());
			continue;
		}
		local refits = "refits|" + entry[0];
		foreach (label in entry[1]) refits += "|" + label + " " + AIVehicle.GetRefitCapacity(vehicle, CargoByLabel(label));
		Log(refits);
		AIVehicle.SellVehicle(vehicle);
	}
}

function CraftLine::Start() {
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	local sold = AIEngineList(VehicleType());
	sold.Valuate(AIEngine.IsBuildable);
	sold.KeepValue(1);
	foreach (engine, _ in sold) Log("sold|" + AIEngine.GetName(engine));
	local width = AIR ? AIR_GAP + 9 : SHIP_GAP + 6;
	local height = (AIR ? AIR_PITCH : SHIP_PITCH) * LINES.len() + 4;
	local corner = FindArea(width, height);
	if (corner == -1) {
		Log("failed: no free land");
		return;
	}
	local at = function(x, y) : (corner) { return corner + AIMap.GetTileIndex(x, y); };
	local pitch = AIR ? AIR_PITCH : SHIP_PITCH;
	local depots = [];
	foreach (n, line in LINES) {
		// A band per line. One level over the whole area stops quietly at the company's terraform limit or its money,
		// and leaves the last lines sloped. A band's spare rows take the step to the next one.
		local band = 1 + pitch * n;
		if (!AITile.LevelTiles(at(0, band), at(width - 1, band + pitch - 1))
				&& AIError.GetLastError() != AITile.ERR_AREA_ALREADY_FLAT) {
			Log("failed L" + n + ": level at " + Where(at(0, band)) + ": " + AIError.GetLastErrorString());
		}
		local depot = AIR ? BuildAirLine(at, n, line[2]) : BuildShipLine(at, n);
		depots.append(depot);
		local view = AIR ? at(3, 2 + AIR_PITCH * n) : at(1 + SHIP_GAP / 2, 1 + SHIP_PITCH * n);
		if (depot != -1) Log("line|L" + n + "|" + line[0] + "|depot " + Where(depot) + "|view " + Where(view));
	}
	local roster_depot = -1;
	foreach (depot in depots) if (roster_depot == -1) roster_depot = depot;
	if (roster_depot == -1) {
		Log("failed: no depot");
		return;
	}
	LogRoster(roster_depot);
	local watched = [];
	foreach (n, line in LINES) {
		if (depots[n] == -1) continue;
		local tag = "L" + n;
		local vehicle = Build(depots[n], line);
		local copy = Build(depots[n], line);
		if (vehicle == -1 || copy == -1) {
			Log("failed " + tag + " " + line[0] + ": " + AIError.GetLastErrorString());
			continue;
		}
		local b_tile = AIR ? at(1 + AIR_GAP, 1 + AIR_PITCH * n) : at(3 + SHIP_GAP, 1 + SHIP_PITCH * n);
		AIOrder.AppendOrder(vehicle, at(1, 1 + (AIR ? AIR_PITCH : SHIP_PITCH) * n), line[3] ? AIOrder.OF_FULL_LOAD : AIOrder.OF_NONE);
		AIOrder.AppendOrder(vehicle, b_tile, AIOrder.OF_UNLOAD | AIOrder.OF_NO_LOAD);
		local cargos = [];
		local capacity = "capacity|" + tag + "|" + line[0];
		foreach (label in line[4]) {
			cargos.append(CargoByLabel(label));
			capacity += "|" + label + " " + AIVehicle.GetCapacity(vehicle, CargoByLabel(label));
		}
		Log(capacity);
		watched.append({tag = tag, name = line[0], vehicle = vehicle, labels = line[4], cargos = cargos, loads = line[5], full = false, costs = {}});
	}
	Log("ready|" + AIDate.GetMonth(AIDate.GetCurrentDate()));
	// A ship sets its load cap by the water at its first stop, so ships wait for craft_line.py's deepening in February.
	if (!AIR) while (AIDate.GetMonth(AIDate.GetCurrentDate()) == 1) this.Sleep(1);
	foreach (w in watched) AIVehicle.StartStopVehicle(w.vehicle);
	while (true) {
		foreach (w in watched) {
			local cost = AIVehicle.GetRunningCost(w.vehicle);
			if (!(cost in w.costs)) {
				w.costs[cost] <- true;
				Log("running|" + w.tag + "|" + cost);
			}
			local loads = "";
			local full = true;
			local empty = true;
			foreach (i, cargo in w.cargos) {
				local load = AIVehicle.GetCargoLoad(w.vehicle, cargo);
				loads += "|" + w.labels[i] + " " + load;
				if (load != w.loads[i]) full = false;
				if (load != 0) empty = false;
			}
			if (!w.full && full) {
				w.full = true;
				Log("full|" + w.tag + "|" + this.GetTick() + loads);
			} else if (w.full && empty) {
				w.full = false;
				local station = AIStation.GetStationID(AIOrder.GetOrderDestination(w.vehicle, AIOrder.ORDER_CURRENT));
				Log("emptied|" + w.tag + "|" + this.GetTick() + "|" + (AIStation.IsValidStation(station) ? AIStation.GetName(station) : "off a stop"));
			}
		}
		this.Sleep(WATCH_TICKS);
	}
}
