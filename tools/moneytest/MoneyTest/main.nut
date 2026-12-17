// Every line it logs starts with MONEYTEST, so run.sh and check.py can grep them out of the debug output.
// It builds the money table's road trial and train line (DESIGN.md Money) from our vehicle sets near the biggest towns
// and prices rail stations built and joined in several ways. Then it times vehicles that full load at the far end: box
// trucks of goods and a train of coal hoppers, the cargo run.sh hands the far stations each month. No stop takes them.
// This map's towns in 1950 take too few goods and every industry closes its intake when full, so each load is a transfer.
class MoneyTest extends AIController {
	watched = null;
	constructor() { this.watched = {}; }
	function Start();
}

// Bridge type IDs in the game's own table: the concrete beam and the concrete suspension.
const BRIDGE_BEAM = 1;
const BRIDGE_SUSPENSION = 3;

function Log(message) { AILog.Info("MONEYTEST " + message); }

function Padded(number) { return (number < 10 ? "0" : "") + number; }

// Today as the month logs' getdate prints it, so check.py finds the fuel line logged at the same month start.
function DateText() {
	local date = AIDate.GetCurrentDate();
	return AIDate.GetYear(date) + "-" + Padded(AIDate.GetMonth(date)) + "-" + Padded(AIDate.GetDayOfMonth(date));
}

function CargoByLabel(label) {
	foreach (cargo, _ in AICargoList()) if (AICargo.GetCargoLabel(cargo) == label) return cargo;
	return -1;
}

function EngineByName(type, part) {
	foreach (engine, _ in AIEngineList(type)) {
		if (AIEngine.IsBuildable(engine) && AIEngine.GetName(engine).find(part) != null) return engine;
	}
	return -1;
}

function Wagon(rail, cargo) {
	foreach (engine, _ in AIEngineList(AIVehicle.VT_RAIL)) {
		if (AIEngine.IsBuildable(engine) && AIEngine.IsWagon(engine) && AIEngine.CanRunOnRail(engine, rail) && AIEngine.GetCargoType(engine) == cargo) return engine;
	}
	return -1;
}

function Where(tile) { return AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile); }

// A straight run of flat, buildable tiles.
function LineClear(start, step, length) {
	for (local k = 0; k < length; k++) {
		local tile = start + step * k;
		if (!AIMap.IsValidTile(tile) || AIMap.DistanceManhattan(start, tile) != k) return false;
		if (!AITile.IsBuildable(tile) || AITile.GetSlope(tile) != AITile.SLOPE_FLAT) return false;
	}
	return true;
}

// The north corner of the rectangle a station takes from offset first to last along the line, width tiles wide.
function NorthCorner(start, step, side, first, last, width) {
	local corner = start + step * first;
	foreach (k in [first, last]) {
		for (local j = 0; j < width; j++) {
			local tile = start + step * k + side * j;
			if (tile < corner) corner = tile;
		}
	}
	return corner;
}

// A tile near the town with a straight clear strip from it away from the town, whose first tiles, from offset
// first to last, take the cargo within the radius, or any tiles for no cargo (-1).
function FindSite(town, length, width, first, last, radius, cargo) {
	local centre = AITown.GetLocation(town);
	local cx = AIMap.GetTileX(centre), cy = AIMap.GetTileY(centre);
	local size_x = AIMap.GetMapSizeX();
	for (local r = 2; r < 24; r++) {
		for (local dx = -r; dx <= r; dx++) {
			for (local dy = -r; dy <= r; dy++) {
				if (abs(dx) != r && abs(dy) != r) continue;
				local tile = AIMap.GetTileIndex(cx + dx, cy + dy);
				if (!AIMap.IsValidTile(tile)) continue;
				foreach (step in [1, -1, size_x, -size_x]) {
					if (AIMap.DistanceManhattan(tile + step * 8, centre) <= AIMap.DistanceManhattan(tile, centre)) continue;
					local side = (step == 1 || step == -1) ? size_x : 1;
					local clear = true;
					for (local j = 0; j < width && clear; j++) clear = LineClear(tile + side * j, step, length);
					if (!clear) continue;
					local corner = NorthCorner(tile, step, side, first, last, width);
					local along = last - first + 1;
					local w = (step == 1 || step == -1) ? along : width;
					local h = (step == 1 || step == -1) ? width : along;
					if (cargo != -1 && AITile.GetCargoAcceptance(corner, cargo, w, h, radius) < 8) continue;
					return {start = tile, step = step, side = side};
				}
			}
		}
	}
	return null;
}

// The biggest town with a site for a strip of the length and width whose first stretch takes the cargo, and the site.
function SiteTown(length, width, first, last, radius, cargo) {
	local towns = AITownList();
	towns.Valuate(AITown.GetPopulation);
	towns.Sort(AIList.SORT_BY_VALUE, false);
	foreach (town, _ in towns) {
		local site = FindSite(town, length, width, first, last, radius, cargo);
		if (site != null) {
			Log("site town " + AITown.GetName(town) + " population " + AITown.GetPopulation(town) + " at " + Where(AITown.GetLocation(town)) + " for a strip of " + length);
			return site;
		}
	}
	return null;
}

function MoneyTest::Census(rail) {
	Log("money cash " + AICompany.GetBankBalance(AICompany.COMPANY_SELF) + " loan " + AICompany.GetLoanAmount() + " max loan " + AICompany.GetMaxLoanAmount() + " interest " + AIGameSettings.GetValue("difficulty.initial_interest"));
	Log("price road piece " + AIRoad.GetBuildCost(AIRoad.ROADTYPE_ROAD, AIRoad.BT_ROAD) + " road depot " + AIRoad.GetBuildCost(AIRoad.ROADTYPE_ROAD, AIRoad.BT_DEPOT) + " bus stop " + AIRoad.GetBuildCost(AIRoad.ROADTYPE_ROAD, AIRoad.BT_BUS_STOP) + " truck stop " + AIRoad.GetBuildCost(AIRoad.ROADTYPE_ROAD, AIRoad.BT_TRUCK_STOP));
	Log("price rail track " + AIRail.GetBuildCost(rail, AIRail.BT_TRACK) + " signal " + AIRail.GetBuildCost(rail, AIRail.BT_SIGNAL) + " rail depot " + AIRail.GetBuildCost(rail, AIRail.BT_DEPOT) + " station tile " + AIRail.GetBuildCost(rail, AIRail.BT_STATION));
	foreach (bridge, _ in AIBridgeList()) {
		Log("bridge " + AIBridge.GetName(bridge, AIVehicle.VT_RAIL) + " max length " + AIBridge.GetMaxLength(bridge) + " type " + bridge + " speed " + AIBridge.GetMaxSpeed(bridge) + " length 3 " + AIBridge.GetPrice(bridge, 3) + " length 10 " + AIBridge.GetPrice(bridge, 10));
	}
	foreach (type in [AIVehicle.VT_ROAD, AIVehicle.VT_RAIL, AIVehicle.VT_WATER, AIVehicle.VT_AIR]) {
		foreach (engine, _ in AIEngineList(type)) {
			if (!AIEngine.IsBuildable(engine)) continue;
			if (type == AIVehicle.VT_RAIL && !AIEngine.CanRunOnRail(engine, rail)) continue;
			local cargo = AIEngine.GetCargoType(engine);
			Log("engine " + AIEngine.GetName(engine) + " | price " + AIEngine.GetPrice(engine) + " running " + AIEngine.GetRunningCost(engine) + " capacity " + AIEngine.GetCapacity(engine) + " " + AICargo.GetCargoLabel(cargo) + " speed " + AIEngine.GetMaxSpeed(engine));
		}
	}
	foreach (cargo, _ in AICargoList()) {
		Log("cargo " + AICargo.GetCargoLabel(cargo) + " pence a unit over 30 tiles " + AICargo.GetCargoIncome(cargo, 3000, 0));
	}
}

function MoneyTest::Watch(vehicle, name, far, near, cargo) {
	this.watched[vehicle] <- {name = name, far = far, near = near, cargo = cargo, at = -1, departures = 0, trips = 0, ticks = 0, last = -1};
}

// 60 tiles of road, two stops at each end, a depot and 4 box trucks, which carry goods from the far stops to those by the town.
function MoneyTest::RoadTrial(goods) {
	local site = SiteTown(60, 1, 1, 2, 3, -1);
	if (site == null) { Log("road trial no site"); return; }
	local s = site.start, st = site.step, sd = site.side;
	local depot = s + st * 55 + sd;
	if (!AITile.IsBuildable(depot) || AITile.GetSlope(depot) != AITile.SLOPE_FLAT) depot = s + st * 55 - sd;
	local acc = AIAccounting();
	local ok = AIRoad.BuildRoad(s, s + st * 59);
	local road = acc.GetCosts(); acc.ResetCosts();
	ok = ok && AIRoad.BuildDriveThroughRoadStation(s + st, s + st * 2, AIRoad.ROADVEHTYPE_TRUCK, AIStation.STATION_NEW);
	local near = AIStation.GetStationID(s + st);
	ok = ok && AIRoad.BuildDriveThroughRoadStation(s + st * 2, s + st * 3, AIRoad.ROADVEHTYPE_TRUCK, near);
	ok = ok && AIRoad.BuildDriveThroughRoadStation(s + st * 57, s + st * 58, AIRoad.ROADVEHTYPE_TRUCK, AIStation.STATION_NEW);
	local far = AIStation.GetStationID(s + st * 57);
	ok = ok && AIRoad.BuildDriveThroughRoadStation(s + st * 58, s + st * 59, AIRoad.ROADVEHTYPE_TRUCK, far);
	local stops = acc.GetCosts(); acc.ResetCosts();
	ok = ok && AIRoad.BuildRoadDepot(depot, s + st * 55) && AIRoad.BuildRoad(depot, s + st * 55);
	local depots = acc.GetCosts(); acc.ResetCosts();
	AIStation.SetName(near, "TrialTown");
	AIStation.SetName(far, "TrialFar");
	local truck = EngineByName(AIVehicle.VT_ROAD, "Box truck");
	if (truck == -1 || AIEngine.GetCargoType(truck) != goods) { Log("road trial no box truck of goods"); ok = false; }
	for (local n = 0; ok && n < 4; n++) {
		local v = AIVehicle.BuildVehicle(depot, truck);
		if (!AIVehicle.IsValidVehicle(v)) { ok = false; break; }
		AIOrder.AppendOrder(v, s + st * 57, AIOrder.OF_FULL_LOAD_ANY | AIOrder.OF_NON_STOP_INTERMEDIATE);
		AIOrder.AppendOrder(v, s + st, AIOrder.OF_UNLOAD | AIOrder.OF_NO_LOAD | AIOrder.OF_NON_STOP_INTERMEDIATE);
		AIVehicle.StartStopVehicle(v);
		this.Watch(v, "truck" + n, far, near, goods);
	}
	local trucks = acc.GetCosts();
	Log("road trial built " + ok + " at " + Where(s) + " road " + road + " stops " + stops + " depot " + depots + " trucks " + trucks + " total " + (road + stops + depots + trucks) + " distance " + AIMap.DistanceManhattan(AIStation.GetLocation(near), AIStation.GetLocation(far)) + " " + AIError.GetLastErrorString());
}

// A loco and 4 wagons in the depot, the train's ID, or -1.
function BuildTrain(depot, loco, wagon) {
	local train = AIVehicle.BuildVehicle(depot, loco);
	if (!AIVehicle.IsValidVehicle(train)) return -1;
	for (local n = 0; n < 4; n++) {
		local w = AIVehicle.BuildVehicle(depot, wagon);
		if (!AIVehicle.IsValidVehicle(w)) return -1;
		AIVehicle.MoveWagon(w, 0, train, AIVehicle.GetNumWagons(train) - 1);
	}
	return train;
}

// 150 tiles of track between three two-platform stations, 10 signals, a depot and 2 Gravitas with 4 hoppers each. The
// first carries coal. The second is sold once priced, since a single track has room for one and the station cases need the money.
function MoneyTest::TrainLine(rail, coal) {
	local site = SiteTown(164, 2, 0, 3, 4, -1);
	if (site == null) { Log("train line no site"); return; }
	local s = site.start, st = site.step, sd = site.side;
	local axis = (st == 1 || st == -1) ? AIRail.RAILTRACK_NE_SW : AIRail.RAILTRACK_NW_SE;
	local acc = AIAccounting();
	local ok = AIRail.BuildRail(s + st * 3, s + st * 4, s + st * 79) && AIRail.BuildRail(s + st * 82, s + st * 83, s + st * 158) && AIRail.BuildRail(s + st * 161, s + st * 162, s + st * 163);
	local track = acc.GetCosts(); acc.ResetCosts();
	local stations = [];
	foreach (first in [0, 79, 158]) {
		ok = ok && AIRail.BuildRailStation(NorthCorner(s, st, sd, first, first + 3, 2), axis, 2, 4, AIStation.STATION_NEW);
		stations.append(AIStation.GetStationID(s + st * first));
	}
	local station_cost = acc.GetCosts(); acc.ResetCosts();
	foreach (k in [11, 26, 41, 56, 71, 90, 105, 120, 135, 150]) {
		ok = ok && AIRail.BuildSignal(s + st * k, s + st * (k + 1), AIRail.SIGNALTYPE_NORMAL_TWOWAY);
	}
	local signals = acc.GetCosts(); acc.ResetCosts();
	local depot = s + st * 163;
	ok = ok && AIRail.BuildRailDepot(depot, s + st * 162);
	local depot_cost = acc.GetCosts(); acc.ResetCosts();
	AIStation.SetName(stations[0], "LineTown");
	AIStation.SetName(stations[1], "LineMid");
	AIStation.SetName(stations[2], "LineFar");
	local loco = EngineByName(AIVehicle.VT_RAIL, "Gravita");
	local wagon = Wagon(rail, coal);
	if (loco == -1 || wagon == -1) { Log("train line no Gravita or coal wagon"); ok = false; }
	local train = ok ? BuildTrain(depot, loco, wagon) : -1;
	local second = ok ? BuildTrain(depot, loco, wagon) : -1;
	ok = ok && train != -1 && second != -1;
	if (ok) {
		AIOrder.AppendOrder(train, s + st * 158, AIOrder.OF_FULL_LOAD_ANY | AIOrder.OF_NON_STOP_INTERMEDIATE);
		AIOrder.AppendOrder(train, s, AIOrder.OF_UNLOAD | AIOrder.OF_NO_LOAD | AIOrder.OF_NON_STOP_INTERMEDIATE);
		AIVehicle.StartStopVehicle(train);
		this.Watch(train, "train", stations[2], stations[0], coal);
	}
	local trains = acc.GetCosts();
	if (second != -1) AIVehicle.SellVehicle(second);
	local line = track + station_cost + signals + depot_cost;
	Log("train line built " + ok + " at " + Where(s) + " track " + track + " stations " + station_cost + " signals " + signals + " depot " + depot_cost + " line " + line + " trains " + trains + " total " + (line + trains) + " distance " + AIMap.DistanceManhattan(AIStation.GetLocation(stations[0]), AIStation.GetLocation(stations[2])) + " " + AIError.GetLastErrorString());
}

// The north tile of a w by h rectangle of flat, buildable tiles, searched on a grid from the map's middle, or null.
function FindArea(w, h) {
	local size_x = AIMap.GetMapSizeX(), size_y = AIMap.GetMapSizeY();
	for (local r = 0; r < size_x / 2 - w; r += 9) {
		foreach (corner in [[size_x / 2 + r, size_y / 2], [size_x / 2 - r, size_y / 2], [size_x / 2, size_y / 2 + r], [size_x / 2, size_y / 2 - r]]) {
			local north = AIMap.GetTileIndex(corner[0], corner[1]);
			local clear = true;
			for (local j = 0; j < h && clear; j++) clear = LineClear(north + size_x * j, 1, w);
			if (clear) return north;
		}
	}
	return null;
}

function StationCase(acc, name, tiles, ok, table) {
	Log("station case " + name + " built " + ok + " cost " + acc.GetCosts() + " table " + table + " tiles " + tiles + " " + AIError.GetLastErrorString());
	acc.ResetCosts();
}

// Rail stations built and joined in the ways the platform price tells apart, each cost against the table's.
function MoneyTest::StationCases(rail) {
	local area = FindArea(14, 10);
	if (area == null) { Log("station cases no area"); return; }
	local sx = AIMap.GetMapSizeX();
	for (local j = 0; j < 10; j++) {
		for (local k = 0; k < 14; k++) {
			local tile = area + sx * j + k;
			if (AITile.HasTreeOnTile(tile)) AITile.DemolishTile(tile);
		}
	}
	local along_x = AIRail.RAILTRACK_NE_SW, along_y = AIRail.RAILTRACK_NW_SE;
	local o = area + 3 + sx;
	local acc = AIAccounting();
	StationCase(acc, "new 1x4", 4, AIRail.BuildRailStation(o, along_x, 1, 4, AIStation.STATION_NEW), 2000);
	local first = AIStation.GetStationID(o);
	StationCase(acc, "beside 1x4", 4, AIRail.BuildRailStation(o + sx, along_x, 1, 4, first), 5000);
	StationCase(acc, "lining up after 1x2", 2, AIRail.BuildRailStation(o + 4, along_x, 1, 2, first), 1000);
	StationCase(acc, "lining up before 1x2", 2, AIRail.BuildRailStation(o - 2, along_x, 1, 2, first), 1000);
	StationCase(acc, "lining up beside 1x3", 3, AIRail.BuildRailStation(o + sx + 4, along_x, 1, 3, first), 1500);
	StationCase(acc, "distant 1x3", 3, AIRail.BuildRailStation(o + sx * 8, along_x, 1, 3, first), 5000);
	{
		local test = AITestMode();
		StationCase(acc, "estimate new 2x6", 12, AIRail.BuildRailStation(o + sx * 5, along_x, 2, 6, AIStation.STATION_NEW), 8000);
	}
	StationCase(acc, "new 2x6", 12, AIRail.BuildRailStation(o + sx * 5, along_x, 2, 6, AIStation.STATION_NEW), 8000);
	StationCase(acc, "new 2x3 along y", 6, AIRail.BuildRailStation(o + 9, along_y, 2, 3, AIStation.STATION_NEW), 6500);
	local third = AIStation.GetStationID(o + 9);
	StationCase(acc, "lining up along y 1x2", 2, AIRail.BuildRailStation(o + 9 + sx * 3, along_y, 1, 2, third), 1000);
}

function CostCase(acc, kind, name, tiles, ok) {
	Log(kind + " case " + name + " built " + ok + " cost " + acc.GetCosts() + " tiles " + tiles + " " + AIError.GetLastErrorString());
	acc.ResetCosts();
}

// Raises the tiles from x0 to x1 and y0 to y1 of the area a level, by raising each corner once.
function RaiseBlock(area, x0, x1, y0, y1) {
	local sx = AIMap.GetMapSizeX();
	for (local y = y0; y <= y1 + 1; y++) {
		for (local x = x0; x <= x1 + 1; x++) AITile.RaiseTile(area + sx * y + x, AITile.SLOPE_N);
	}
}

// The bridge types that span a length, its heads included.
function LogFits(name, tiles) {
	local types = "";
	foreach (bridge, _ in AIBridgeList_Length(tiles)) types += " " + bridge;
	Log("bridge fits " + name + " types" + types);
}

// A rail bridge of the given type and length from start along x.
function BridgeCase(acc, name, type, tiles, start) {
	LogFits(name, tiles);
	CostCase(acc, "bridge", name, tiles, AIBridge.BuildBridge(AIVehicle.VT_RAIL, type, start, start + tiles - 1));
}

// Two rail bridges, a short beam and a long suspension, and two rail tunnels of different lengths, so the difference
// prices the extra tiles alone.
function MoneyTest::BridgeTunnelCases() {
	local area = FindArea(16, 12);
	if (area == null) { Log("bridge cases no area"); return; }
	local sx = AIMap.GetMapSizeX();
	for (local j = 0; j < 12; j++) {
		for (local k = 0; k < 16; k++) {
			local tile = area + sx * j + k;
			if (AITile.HasTreeOnTile(tile)) AITile.DemolishTile(tile);
		}
	}
	RaiseBlock(area, 2, 3, 6, 8);
	RaiseBlock(area, 7, 12, 6, 8);
	local acc = AIAccounting();
	BridgeCase(acc, "short", BRIDGE_BEAM, 5, area + sx + 1);
	BridgeCase(acc, "long", BRIDGE_SUSPENSION, 12, area + sx * 3 + 1);
	LogFits("head_to_head", 2);
	LogFits("beam_end", 10);
	LogFits("beam_past", 11);
	CostCase(acc, "tunnel", "short", 2, AITunnel.BuildTunnel(AIVehicle.VT_RAIL, area + sx * 7 + 1));
	CostCase(acc, "tunnel", "long", 6, AITunnel.BuildTunnel(AIVehicle.VT_RAIL, area + sx * 7 + 6));
}

function MoneyTest::Poll() {
	foreach (vehicle, w in this.watched) {
		local at = AIVehicle.GetState(vehicle) == AIVehicle.VS_AT_STATION ? AIStation.GetStationID(AIVehicle.GetLocation(vehicle)) : -1;
		if (w.at == w.far && at != w.far) {
			w.departures++;
			local now = this.GetTick();
			if (w.last >= 0) {
				w.trips++;
				w.ticks += now - w.last;
			}
			w.last = now;
		}
		w.at = at;
	}
}

// Each watched vehicle's trips, and what a full load would pay from far to near in pence, had the near stop a taker.
function MoneyTest::Report() {
	foreach (vehicle, w in this.watched) {
		local mean = w.trips > 0 ? w.ticks / w.trips : 0;
		local capacity = AIVehicle.GetCapacity(vehicle, w.cargo);
		local distance = AIMap.DistanceManhattan(AIStation.GetLocation(w.far), AIStation.GetLocation(w.near));
		// GetCargoIncome returns whole pounds a unit, so a hundred times the distance gives pence, as the census reads pay.
		local load_pence = capacity * AICargo.GetCargoIncome(w.cargo, distance * 100, 0);
		Log("vehicle " + w.name + " loads " + w.departures + " round trips " + w.trips + " mean ticks " + mean + " capacity " + capacity + " " + AICargo.GetCargoLabel(w.cargo) + " distance " + distance + " load pays " + load_pence + " profit this year " + AIVehicle.GetProfitThisYear(vehicle) + " running " + AIVehicle.GetRunningCost(vehicle) + " waiting " + AIStation.GetCargoWaiting(w.far, w.cargo) + " tick " + this.GetTick() + " id " + vehicle + " date " + DateText());
	}
	Log("company cash " + AICompany.GetBankBalance(AICompany.COMPANY_SELF) + " loan " + AICompany.GetLoanAmount());
}

function MoneyTest::Start() {
	local goods = CargoByLabel("GOOD");
	local coal = CargoByLabel("COAL");
	// The set's electric engines make electrified rail buildable too, so the line takes the Gravita's own rail type.
	local rail = AIEngine.GetRailType(EngineByName(AIVehicle.VT_RAIL, "Gravita"));
	AIRail.SetCurrentRailType(rail);
	AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	this.Census(rail);
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	this.RoadTrial(goods);
	this.TrainLine(rail, coal);
	this.StationCases(rail);
	this.BridgeTunnelCases();
	Log("feeder share " + AIGameSettings.GetValue("economy.feeder_payment_share"));
	Log("built, cash " + AICompany.GetBankBalance(AICompany.COMPANY_SELF) + " loan " + AICompany.GetLoanAmount());
	local month = AIDate.GetMonth(AIDate.GetCurrentDate());
	while (true) {
		this.Sleep(5);
		this.Poll();
		local now = AIDate.GetMonth(AIDate.GetCurrentDate());
		if (now == month) continue;
		month = now;
		this.Report();
	}
}
