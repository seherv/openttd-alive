class VehLine extends AIController {
	function Start();
}

// vehicle_line.py writes lines.nut beside this file: LINES, each vehicle's name and the labels it carries new, and LENGTH, a
// line's tiles. Each vehicle gets a straight line of its own, of road or tram track as it drives. Lines run PITCH tiles from
// the last, in columns of ROWS lines. Each has a two tile stop at each end, named L<n>A and L<n>B, which the month scripts
// supply by name. The vehicle full loads at A and unloads at B, and the AI logs its loads as they fill and empty.
require("lines.nut");
PITCH <- 3;
ROWS <- 16;
TOWN_GAP <- 24;
WATCH_TICKS <- 1;  // a vehicle leaves B as soon as it is empty, so a longer gap can miss where it emptied

function Log(message) { AILog.Info("VEHLINE " + message); }
function Where(tile) { return AIMap.GetTileX(tile) + " " + AIMap.GetTileY(tile); }
function Larger(a, b) { return a > b ? a : b; }

function CargoByLabel(label) {
	foreach (cargo, _ in AICargoList()) if (AICargo.GetCargoLabel(cargo) == label) return cargo;
	return -1;
}

function EngineNamed(name) {
	foreach (engine, _ in AIEngineList(AIVehicle.VT_ROAD)) {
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

// A two tile drive-through stop from x along the line at y, named. Returns whether it was built.
function Stop(at, x, y, kind, name) {
	if (!AIRoad.BuildDriveThroughRoadStation(at(x, y), at(x + 1, y), kind, AIStation.STATION_NEW)) return false;
	local station = AIStation.GetStationID(at(x, y));
	if (!AIRoad.BuildDriveThroughRoadStation(at(x + 1, y), at(x + 2, y), kind, station)) return false;
	return AIStation.SetName(station, name);
}

// A line of road or track, its stops and a depot beside it, and the vehicle bought there with its orders, started. Returns
// the vehicle or -1.
function BuildLine(corner, n, line) {
	local x0 = (LENGTH + 3) * (n / ROWS), y = 1 + PITCH * (n % ROWS);
	local at = function(x, y) : (corner, x0) { return corner + AIMap.GetTileIndex(x0 + x, y); };
	local engine = EngineNamed(line[0]);
	if (engine == -1) {
		Log("failed " + line[0] + ": not sold");
		return -1;
	}
	AIRoad.SetCurrentRoadType(AIEngine.GetRoadType(engine));
	local kind = AICargo.HasCargoClass(AIEngine.GetCargoType(engine), AICargo.CC_PASSENGERS) ? AIRoad.ROADVEHTYPE_BUS : AIRoad.ROADVEHTYPE_TRUCK;
	local depot = at(5, y + 1);
	local ok = AIRoad.BuildRoad(at(1, y), at(LENGTH, y))
		&& Stop(at, 2, y, kind, "L" + n + "A")
		&& Stop(at, LENGTH - 3, y, kind, "L" + n + "B")
		&& AIRoad.BuildRoadDepot(depot, at(5, y))
		&& AIRoad.BuildRoad(depot, at(5, y));
	if (!ok) {
		Log("failed " + line[0] + ": line at " + Where(at(1, y)) + ": " + AIError.GetLastErrorString());
		return -1;
	}
	local vehicle = AIVehicle.BuildVehicle(depot, engine);
	if (!AIVehicle.IsValidVehicle(vehicle)) {
		Log("failed " + line[0] + ": " + AIError.GetLastErrorString());
		return -1;
	}
	AIOrder.AppendOrder(vehicle, at(2, y), AIOrder.OF_FULL_LOAD | AIOrder.OF_NON_STOP_INTERMEDIATE);
	AIOrder.AppendOrder(vehicle, at(LENGTH - 3, y), AIOrder.OF_UNLOAD | AIOrder.OF_NO_LOAD | AIOrder.OF_NON_STOP_INTERMEDIATE);
	AIVehicle.StartStopVehicle(vehicle);
	local caps = "capacity|" + line[0];
	foreach (label in line[1]) caps += "|" + label + " " + AIVehicle.GetCapacity(vehicle, CargoByLabel(label));
	Log(caps);
	Log("engine|" + line[0] + "|price " + AIEngine.GetPrice(engine) + "|running " + AIEngine.GetRunningCost(engine) + "|weight "
		+ AIEngine.GetWeight(engine) + "|power " + AIEngine.GetPower(engine) + "|speed " + AIEngine.GetMaxSpeed(engine) + "|life "
		+ AIEngine.GetMaxAge(engine) / 366);
	return vehicle;
}

function VehLine::Start() {
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	local columns = (LINES.len() + ROWS - 1) / ROWS;
	local width = (LENGTH + 3) * columns, height = PITCH * (LINES.len() < ROWS ? LINES.len() : ROWS) + 2;
	local corner = FindArea(width, height);
	if (corner == -1) {
		Log("failed: no free land");
		return;
	}
	local far = corner + AIMap.GetTileIndex(width - 1, height - 1);
	if (!AITile.LevelTiles(corner, far) && AIError.GetLastError() != AITile.ERR_AREA_ALREADY_FLAT) {
		Log("failed to level: " + AIError.GetLastErrorString());
	}
	local watched = [];
	foreach (n, line in LINES) {
		local vehicle = BuildLine(corner, n, line);
		if (vehicle == -1) continue;
		local cargos = [];
		foreach (label in line[1]) cargos.append(CargoByLabel(label));
		local capacity = 0;
		foreach (cargo in cargos) capacity += AIVehicle.GetCapacity(vehicle, cargo);
		watched.append({name = line[0], vehicle = vehicle, cargos = cargos, labels = line[1], capacity = capacity, full = false});
	}
	Log("ready");
	while (true) {
		foreach (w in watched) {
			local load = 0;
			local loads = "";
			foreach (k, cargo in w.cargos) {
				local units = AIVehicle.GetCargoLoad(w.vehicle, cargo);
				load += units;
				loads += "|" + w.labels[k] + " " + units;
			}
			if (!w.full && load == w.capacity && load > 0) {
				w.full = true;
				Log("full|" + w.name + "|" + this.GetTick() + loads);
			} else if (w.full && load == 0) {
				w.full = false;
				local station = AIStation.GetStationID(AIVehicle.GetLocation(w.vehicle));
				Log("emptied|" + w.name + "|" + this.GetTick() + "|" + (AIStation.IsValidStation(station) ? AIStation.GetName(station) : "off a stop"));
			}
		}
		this.Sleep(WATCH_TICKS);
	}
}
