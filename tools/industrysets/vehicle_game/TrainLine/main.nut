class TrainLine extends AIController {
	function Start();
}

// train_line.py writes lines.nut beside this file: ROSTER, the name of every train set item with the labels it refits to,
// LINES, each design train as its name, its locomotive or unit, the wagons behind it, the labels the train carries and the
// tiles it fills, SPEEDS, the speed runs in the same form, SPEED_GAP, the track between a speed run's stations, WIDTH, the tiles
// the longest line takes, UNITS, the multiple units and fixed trains, WAGONS, every wagon, each tried behind each unit, and
// LOCOMOTIVES, each tried in front of each unit.
// Each line is straight, PITCH tiles from the last, with a terminus station at each end named L<n>A and L<n>B, which the
// month scripts supply by name, and a depot by A. One train full loads at A and unloads at B, its loads logged as they fill
// and empty. A second, the same, stays stopped in the depot for the depot window's shot. The speed runs follow, their
// stations S<n>A and S<n>B, with no second train. Each logs the top speed its first loaded trip from A reached before B, and
// the ticks and tiles from its start to the first tick at that speed.
require("lines.nut");
PITCH <- 3;
GAP <- 12;  // track between the two stations
TOWN_GAP <- 24;
WATCH_TICKS <- 1;

function Log(message) { AILog.Info("TRAINLINE " + message); }
function Where(tile) { return AIMap.GetTileX(tile) + " " + AIMap.GetTileY(tile); }
function Larger(a, b) { return a > b ? a : b; }
function Has(list, value) { foreach (item in list) if (item == value) return true; return false; }

function CargoByLabel(label) {
	foreach (cargo, _ in AICargoList()) if (AICargo.GetCargoLabel(cargo) == label) return cargo;
	return -1;
}

function EngineNamed(name) {
	foreach (engine, _ in AIEngineList(AIVehicle.VT_RAIL)) {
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

function Consist(depot, line) {
	local front = EngineNamed(line[1]);
	local train = AIVehicle.BuildVehicle(depot, front);
	if (!AIVehicle.IsValidVehicle(train)) return -1;
	foreach (name in line[2]) {
		local wagon = AIVehicle.BuildVehicle(depot, EngineNamed(name));
		if (!AIVehicle.IsValidVehicle(wagon) || !AIVehicle.MoveWagon(wagon, 0, train, AIVehicle.GetNumWagons(train) - 1)) return -1;
	}
	if (line[3].len() == 1 && !AIVehicle.RefitVehicle(train, CargoByLabel(line[3][0]))) return -1;
	return train;
}

// A line on row n, its stations named prefix + k + "A" and "B", its depot and a train started on it. With copy, a second
// train stays in the depot. Returns the train or -1.
function BuildLine(at, n, line, prefix, k, gap, copy) {
	local front = EngineNamed(line[1]);
	if (front == -1) {
		Log("failed " + line[0] + ": " + line[1] + " not sold");
		return -1;
	}
	AIRail.SetCurrentRailType(AIEngine.GetRailType(front));
	local platform = line[4];
	local y = 1 + PITCH * n;
	local far = 1 + platform + gap;
	local depot = at(platform + 2, y + 1);
	local ok = AIRail.BuildRailStation(at(1, y), AIRail.RAILTRACK_NE_SW, 1, platform, AIStation.STATION_NEW)
		&& AIStation.SetName(AIStation.GetStationID(at(1, y)), prefix + k + "A")
		&& AIRail.BuildRailStation(at(far, y), AIRail.RAILTRACK_NE_SW, 1, platform, AIStation.STATION_NEW)
		&& AIStation.SetName(AIStation.GetStationID(at(far, y)), prefix + k + "B")
		&& AIRail.BuildRail(at(platform, y), at(platform + 1, y), at(far, y))
		&& AIRail.BuildRailDepot(depot, at(platform + 2, y))
		&& AIRail.BuildRail(depot, at(platform + 2, y), at(platform + 1, y))
		&& AIRail.BuildRail(depot, at(platform + 2, y), at(platform + 3, y));
	if (!ok) {
		Log("failed " + line[0] + ": line at " + Where(at(1, y)) + ": " + AIError.GetLastErrorString());
		return -1;
	}
	local train = Consist(depot, line);
	local kept = copy ? Consist(depot, line) : 0;
	if (train == -1 || kept == -1) {
		Log("failed " + line[0] + ": " + AIError.GetLastErrorString());
		return -1;
	}
	AIOrder.AppendOrder(train, at(1, y), AIOrder.OF_FULL_LOAD | AIOrder.OF_NON_STOP_INTERMEDIATE);
	AIOrder.AppendOrder(train, at(far, y), AIOrder.OF_UNLOAD | AIOrder.OF_NO_LOAD | AIOrder.OF_NON_STOP_INTERMEDIATE);
	AIVehicle.StartStopVehicle(train);
	local caps = "capacity|" + line[0];
	foreach (label in line[3]) caps += "|" + label + " " + AIVehicle.GetCapacity(train, CargoByLabel(label));
	Log(caps);
	if (!copy) return train;
	Log("running|" + line[0] + "|" + AIVehicle.GetRunningCost(train));
	Log("line|" + line[0] + "|" + n + "|depot " + Where(depot) + "|station " + Where(at(1, y)) + "|train " + train + "|copy " + kept
		+ "|length " + AIVehicle.GetLength(train));
	return train;
}

// A roster depot for each rail type the roster's engines run on, each on its own short stub along row y. Returns them by rail
// type. The wagons' plain rail gets none, since the game offers it only while an engine runs on it.
function RosterDepots(at, y) {
	local depots = {};
	foreach (entry in ROSTER) {
		local engine = EngineNamed(entry[0]);
		if (engine == -1 || AIEngine.IsWagon(engine)) continue;
		local railtype = AIEngine.GetRailType(engine);
		if (railtype in depots) continue;
		AIRail.SetCurrentRailType(railtype);
		local x = 1 + 4 * depots.len();
		local depot = at(x, y);
		if (!AIRail.BuildRailDepot(depot, at(x + 1, y)) || !AIRail.BuildRail(depot, at(x + 1, y), at(x + 2, y))) {
			Log("failed: roster depot: " + AIError.GetLastErrorString());
		}
		depots[railtype] <- depot;
	}
	return depots;
}

// The roster depot of a rail type the item runs on.
function DepotFor(depots, engine) {
	foreach (railtype, depot in depots) {
		if (AIEngine.CanRunOnRail(engine, railtype)) return depot;
	}
	return -1;
}

// Each item's purchase list figures, every cargo it refits to, its capacity in each refit, and any cargo outside its list a
// refit took, bought alone in its rail type's depot and sold again.
function LogRoster(depots) {
	foreach (entry in ROSTER) {
		local engine = EngineNamed(entry[0]);
		if (engine == -1) {
			Log("failed " + entry[0] + ": not sold");
			continue;
		}
		local depot = DepotFor(depots, engine);
		Log("engine|" + entry[0] + "|price " + AIEngine.GetPrice(engine) + "|running " + AIEngine.GetRunningCost(engine) + "|weight "
			+ AIEngine.GetWeight(engine) + "|power " + AIEngine.GetPower(engine) + "|speed " + AIEngine.GetMaxSpeed(engine) + "|life "
			+ AIEngine.GetMaxAge(engine) / 366 + "|wagon " + (AIEngine.IsWagon(engine) ? 1 : 0));
		local refit_all = "refitall|" + entry[0] + "|";
		foreach (cargo, _ in AICargoList()) {
			if (AIEngine.CanRefitCargo(engine, cargo)) refit_all += " " + AICargo.GetCargoLabel(cargo);
		}
		Log(refit_all);
		if (entry[1].len() == 0) continue;
		local vehicle = AIVehicle.BuildVehicle(depot, engine);
		if (!AIVehicle.IsValidVehicle(vehicle)) {
			Log("failed " + entry[0] + ": " + AIError.GetLastErrorString());
			continue;
		}
		local refits = "refits|" + entry[0];
		foreach (label in entry[1]) refits += "|" + label + " " + AIVehicle.GetRefitCapacity(vehicle, CargoByLabel(label));
		Log(refits);
		local wrong = "wrongrefit|" + entry[0] + "|";
		foreach (cargo, _ in AICargoList()) {
			local label = AICargo.GetCargoLabel(cargo);
			// A refit no car can take succeeds and changes nothing, so the capacity tells.
			if (!Has(entry[1], label) && AIVehicle.RefitVehicle(vehicle, cargo) && AIVehicle.GetCapacity(vehicle, cargo) > 0) wrong += " " + label;
		}
		Log(wrong);
		AIVehicle.SellWagonChain(vehicle, 0);
	}
}

// Whether each unit takes any wagon behind it, and another of its own kind, and each locomotive of its rail type that takes it
// behind.
function LogCoupling(depots) {
	foreach (name in UNITS) {
		local depot = DepotFor(depots, EngineNamed(name));
		local unit = AIVehicle.BuildVehicle(depot, EngineNamed(name));
		local wagon_ok = false;
		foreach (wagon_name in WAGONS) {
			local wagon = AIVehicle.BuildVehicle(depot, EngineNamed(wagon_name));
			if (AIVehicle.MoveWagon(wagon, 0, unit, AIVehicle.GetNumWagons(unit) - 1)) {
				wagon_ok = true;
				Log("coupled|" + name + "|" + wagon_name);
				AIVehicle.SellWagon(unit, AIVehicle.GetNumWagons(unit) - 1);
			} else {
				AIVehicle.SellWagonChain(wagon, 0);
			}
		}
		local other = AIVehicle.BuildVehicle(depot, EngineNamed(name));
		local unit_ok = AIVehicle.MoveWagon(other, 0, unit, AIVehicle.GetNumWagons(unit) - 1);
		if (!unit_ok) AIVehicle.SellWagonChain(other, 0);
		Log("couples|" + name + "|wagon " + wagon_ok + "|unit " + unit_ok);
		AIVehicle.SellWagonChain(unit, 0);
		foreach (loco_name in LOCOMOTIVES) {
			local loco = AIVehicle.BuildVehicle(depot, EngineNamed(loco_name));
			if (!AIVehicle.IsValidVehicle(loco)) continue;
			local led = AIVehicle.BuildVehicle(depot, EngineNamed(name));
			local led_ok = AIVehicle.MoveWagon(led, 0, loco, 0);
			Log("led|" + name + "|" + loco_name + " " + led_ok);
			if (!led_ok) AIVehicle.SellWagonChain(led, 0);
			AIVehicle.SellWagonChain(loco, 0);
		}
	}
}

function TrainLine::Start() {
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	local sold = AIEngineList(AIVehicle.VT_RAIL);
	sold.Valuate(AIEngine.IsBuildable);
	sold.KeepValue(1);
	foreach (engine, _ in sold) Log("sold|" + AIEngine.GetName(engine));
	local width = WIDTH, height = PITCH * (LINES.len() + SPEEDS.len()) + 4;
	local corner = FindArea(width, height);
	if (corner == -1) {
		Log("failed: no free land");
		return;
	}
	local at = function(x, y) : (corner) { return corner + AIMap.GetTileIndex(x, y); };
	if (!AITile.LevelTiles(corner, at(width - 1, height - 1)) && AIError.GetLastError() != AITile.ERR_AREA_ALREADY_FLAT) {
		Log("failed to level: " + AIError.GetLastErrorString());
	}
	local depots = RosterDepots(at, height - 2);
	LogRoster(depots);
	LogCoupling(depots);
	local watched = [];
	foreach (n, line in LINES) {
		local train = BuildLine(at, n, line, "L", n, GAP, true);
		if (train == -1) continue;
		local cargos = [];
		foreach (label in line[3]) cargos.append(CargoByLabel(label));
		local capacity = 0;
		foreach (cargo in cargos) capacity += AIVehicle.GetCapacity(train, cargo);
		watched.append({name = line[0], train = train, cargos = cargos, labels = line[3], capacity = capacity, full = false});
	}
	local runs = [];
	foreach (k, line in SPEEDS) {
		local train = BuildLine(at, LINES.len() + k, line, "S", k, SPEED_GAP, false);
		if (train == -1) continue;
		local cargos = [];
		foreach (label in line[3]) cargos.append(CargoByLabel(label));
		local capacity = 0;
		foreach (cargo in cargos) capacity += AIVehicle.GetCapacity(train, cargo);
		local far = AIStation.GetStationID(at(1 + line[4] + SPEED_GAP, 1 + PITCH * (LINES.len() + k)));
		runs.append({name = line[0], train = train, cargos = cargos, labels = line[3], capacity = capacity, far = far, phase = 0,
			start = 0, from = 0, top = 0, ticks = 0, tiles = 0, load = ""});
	}
	Log("ready");
	while (true) {
		foreach (r in runs) {
			if (r.phase == 2) continue;
			local load = 0;
			local loads = "";
			foreach (k, cargo in r.cargos) {
				local units = AIVehicle.GetCargoLoad(r.train, cargo);
				load += units;
				loads += "|" + r.labels[k] + " " + units;
			}
			local speed = AIVehicle.GetCurrentSpeed(r.train);
			local where = AIVehicle.GetLocation(r.train);
			if (r.phase == 0) {
				// The run starts on the first tick a full train moves.
				if (load != r.capacity || load == 0 || speed == 0) continue;
				r.phase = 1;
				r.start = this.GetTick();
				r.from = where;
				r.load = loads;
			}
			if (speed > r.top) {
				r.top = speed;
				r.ticks = this.GetTick() - r.start;
				r.tiles = AIMap.DistanceManhattan(where, r.from);
			}
			if (AITile.IsStationTile(where) && AIStation.GetStationID(where) == r.far) {
				r.phase = 2;
				Log("speed|" + r.name + "|top " + r.top + "|ticks " + r.ticks + "|tiles " + r.tiles + r.load);
			}
		}
		foreach (w in watched) {
			local load = 0;
			local loads = "";
			foreach (k, cargo in w.cargos) {
				local units = AIVehicle.GetCargoLoad(w.train, cargo);
				load += units;
				loads += "|" + w.labels[k] + " " + units;
			}
			if (!w.full && load == w.capacity && load > 0) {
				w.full = true;
				Log("full|" + w.name + "|" + this.GetTick() + loads);
			} else if (w.full && load == 0) {
				w.full = false;
				local station = AIStation.GetStationID(AIVehicle.GetLocation(w.train));
				Log("emptied|" + w.name + "|" + this.GetTick() + "|" + (AIStation.IsValidStation(station) ? AIStation.GetName(station) : "off a stop"));
			}
		}
		this.Sleep(WATCH_TICKS);
	}
}
