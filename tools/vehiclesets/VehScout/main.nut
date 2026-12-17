// Builds one of every engine alone and logs it on lines starting VEHSCOUT. scout.py writes plan.nut.
require("plan.nut");

class VehScout extends AIController {
	depots = null;
	cursor = 0;
	water_cursor = 0;
	airport_cursor = 0;
	constructor() { this.depots = {}; }
	function Start();
}

function Log(message) { AILog.Info("VEHSCOUT " + message); }

function Where(tile) { return AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile); }

function Has(items, wanted) {
	foreach (item in items) if (item == wanted) return true;
	return false;
}

function Join(items, separator) {
	local text = "";
	foreach (k, item in items) text += (k == 0 ? "" : separator) + item;
	return text;
}

// Land tiles from the map centre outward in rows, two apart so every depot stays clickable on its own.
function VehScout::NextLandTile() {
	local half = AIMap.GetMapSizeX() / 2;
	while (this.cursor < 4096) {
		local k = this.cursor++;
		local tile = AIMap.GetTileIndex(half - 32 + (k % 32) * 2, half - 32 + (k / 32) * 2);
		if (AIMap.IsValidTile(tile) && AITile.IsBuildable(tile) && AITile.GetSlope(tile) == AITile.SLOPE_FLAT) return tile;
	}
	return null;
}

function VehScout::BuildLandDepot(kind, type) {
	for (local tries = 0; tries < 200; tries++) {
		local tile = this.NextLandTile();
		if (tile == null) return null;
		local front = tile + AIMap.GetTileIndex(1, 0);
		local ok = false;
		if (kind == "rail") {
			AIRail.SetCurrentRailType(type);
			ok = AIRail.BuildRailDepot(tile, front);
		} else {
			AIRoad.SetCurrentRoadType(type);
			ok = AIRoad.BuildRoadDepot(tile, front);
		}
		if (ok) return tile;
	}
	return null;
}

function VehScout::BuildShipDepot() {
	local size_x = AIMap.GetMapSizeX();
	while (this.water_cursor < AIMap.GetMapSize()) {
		local tile = this.water_cursor++;
		if (!AITile.IsWaterTile(tile) || AIMarine.IsWaterDepotTile(tile)) continue;
		local x = AIMap.GetTileX(tile), y = AIMap.GetTileY(tile);
		if (x < 4 || y < 4 || x > size_x - 6 || y > AIMap.GetMapSizeY() - 6) continue;
		if (tile % 3 != 0) continue;
		if (AIMarine.BuildWaterDepot(tile, tile + 1)) return tile;
	}
	return null;
}

// Sites a city airport apart over the whole map, since every aircraft gets a hangar of its own.
function VehScout::BuildHangar() {
	local step = 7;
	local columns = (AIMap.GetMapSizeX() - 4) / step;
	local sites = columns * ((AIMap.GetMapSizeY() - 4) / step);
	foreach (type in [AIAirport.AT_LARGE, AIAirport.AT_METROPOLITAN, AIAirport.AT_INTERNATIONAL, AIAirport.AT_INTERCON]) {
		if (!AIAirport.IsValidAirportType(type)) continue;
		while (this.airport_cursor < sites) {
			local k = this.airport_cursor++;
			local tile = AIMap.GetTileIndex(2 + (k % columns) * step, 2 + (k / columns) * step);
			if (AIAirport.BuildAirport(tile, type, AIStation.STATION_NEW)) return AIAirport.GetHangarOfAirport(tile);
		}
		this.airport_cursor = 0;
	}
	return null;
}

// One depot per kind and track or road type, wagons apart since a depot lists free wagons after every train.
function VehScout::DepotFor(engine) {
	local vt = AIEngine.GetVehicleType(engine);
	local kind = vt == AIVehicle.VT_RAIL ? "rail" : vt == AIVehicle.VT_ROAD ? "road" : vt == AIVehicle.VT_WATER ? "ship" : "air";
	local type = kind == "rail" ? AIEngine.GetRailType(engine) : kind == "road" ? AIEngine.GetRoadType(engine) : 0;
	local group = kind + "_" + type + (AIEngine.IsWagon(engine) ? "_wagon" : "");
	if (!(group in this.depots)) this.depots[group] <- [];
	local list = this.depots[group];
	if (list.len() > 0 && list.top().count < PLAN_PER_DEPOT[kind]) return list.top();
	local tile = kind == "rail" || kind == "road" ? this.BuildLandDepot(kind, type) : kind == "ship" ? this.BuildShipDepot() : this.BuildHangar();
	if (tile == null) {
		Log("nodepot|" + group + "|" + AIError.GetLastErrorString());
		return null;
	}
	local depot = {tile = tile, count = 0, group = group, number = list.len()};
	list.push(depot);
	Log("depot|" + group + "|" + depot.number + "|" + tile + "|" + Where(tile));
	return depot;
}

function VehScout::Scout(engine, labels) {
	local vt = AIEngine.GetVehicleType(engine);
	local cargo = AIEngine.GetCargoType(engine);
	local rail = vt == AIVehicle.VT_RAIL ? AIEngine.GetRailType(engine) : -1;
	local road = vt == AIVehicle.VT_ROAD ? AIEngine.GetRoadType(engine) : -1;
	local plane = vt == AIVehicle.VT_AIR ? AIEngine.GetPlaneType(engine) : -1;
	local head = "engine|" + engine + "|" + vt + "|" + AIEngine.GetName(engine) + "|" + AIDate.GetYear(AIEngine.GetDesignDate(engine)) + "|" + AIEngine.GetMaxAge(engine)
		+ "|" + AIEngine.GetPrice(engine) + "|" + AIEngine.GetRunningCost(engine) + "|" + AIEngine.GetMaxSpeed(engine) + "|" + AIEngine.GetPower(engine) + "|" + AIEngine.GetWeight(engine)
		+ "|" + AIEngine.GetMaxTractiveEffort(engine) + "|" + (AICargo.IsValidCargo(cargo) ? labels[cargo] : "none") + "|" + AIEngine.GetCapacity(engine) + "|" + (AIEngine.IsWagon(engine) ? 1 : 0)
		+ "|" + (AIEngine.IsArticulated(engine) ? 1 : 0) + "|" + rail + "|" + road + "|" + plane + "|" + AIEngine.GetMaximumOrderDistance(engine) + "|" + AIEngine.GetReliability(engine);
	local depot = this.DepotFor(engine);
	if (depot == null) {
		Log(head + "|nodepot");
		return;
	}
	local v = AIVehicle.BuildVehicle(depot.tile, engine);
	if (!AIVehicle.IsValidVehicle(v)) {
		Log(head + "|nobuild|" + AIError.GetLastErrorString());
		return;
	}
	local refits = [];
	foreach (c, label in labels) {
		if (c != cargo && !AIEngine.CanRefitCargo(engine, c)) continue;
		refits.push(label + ":" + AIVehicle.GetRefitCapacity(v, c));
	}
	local length = vt == AIVehicle.VT_RAIL || vt == AIVehicle.VT_ROAD ? AIVehicle.GetLength(v) : 0;
	local parts = vt == AIVehicle.VT_RAIL ? AIVehicle.GetNumWagons(v) : 1;
	Log(head + "|built|" + depot.group + "|" + depot.number + "|" + depot.count + "|" + v + "|" + length + "|" + parts + "|" + AIVehicle.GetCapacity(v, cargo) + "|" + Join(refits, ",") + "|" + AIVehicle.GetUnitNumber(v));
	depot.count++;
}

// Logs each month's newly buildable engines, and the last year of those that stopped.
function VehScout::Years() {
	Log("years|monthly");
	local seen = {};
	local logged_year = -1;
	while (true) {
		local year = AIDate.GetYear(AIDate.GetCurrentDate());
		// Each year logs once, so a run that stopped early shows where.
		if (year != logged_year) Log("years|" + year);
		logged_year = year;
		local buildable = {};
		foreach (vt in [AIVehicle.VT_RAIL, AIVehicle.VT_ROAD, AIVehicle.VT_WATER, AIVehicle.VT_AIR]) {
			foreach (engine, _ in AIEngineList(vt)) {
				if (AIEngine.IsBuildable(engine)) buildable[engine] <- year;
			}
		}
		foreach (engine, _ in buildable) {
			if (!(engine in seen)) Log("avail|" + year + "|" + engine + "|on|" + AIEngine.GetName(engine));
		}
		foreach (engine, last in seen) {
			if (!(engine in buildable)) Log("avail|" + last + "|" + engine + "|off");
		}
		seen = buildable;
		this.Sleep(74 * 30);
	}
}

function VehScout::Start() {
	if (PLAN_YEARS) this.Years();
	// A loaded save already holds the fleet, which the depot windows show, so build nothing more.
	if (AIVehicleList().Count() > 0) while (true) this.Sleep(1000);
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	// One fixed livery, so every set's company colour parts compare alike on the page.
	AICompany.SetPrimaryLiveryColour(AICompany.LS_DEFAULT, AICompany.COLOUR_DARK_BLUE);
	AICompany.SetSecondaryLiveryColour(AICompany.LS_DEFAULT, AICompany.COLOUR_WHITE);
	local labels = {};
	foreach (c, _ in AICargoList()) labels[c] <- AICargo.GetCargoLabel(c);
	foreach (c, label in labels) {
		local classes = [];
		foreach (name, cls in {passengers = AICargo.CC_PASSENGERS, mail = AICargo.CC_MAIL, express = AICargo.CC_EXPRESS, armoured = AICargo.CC_ARMOURED, bulk = AICargo.CC_BULK,
				piece = AICargo.CC_PIECE_GOODS, liquid = AICargo.CC_LIQUID, refrigerated = AICargo.CC_REFRIGERATED, hazardous = AICargo.CC_HAZARDOUS, covered = AICargo.CC_COVERED}) {
			if (AICargo.HasCargoClass(c, cls)) classes.push(name);
		}
		Log("cargo|" + c + "|" + label + "|" + AICargo.GetName(c) + "|" + Join(classes, ","));
	}
	foreach (rt, _ in AIRailTypeList()) Log("railtype|" + rt + "|" + AIRail.GetName(rt));
	foreach (rt, _ in AIRoadTypeList(AIRoad.ROADTRAMTYPES_ROAD)) Log("roadtype|" + rt + "|road|" + AIRoad.GetName(rt));
	foreach (rt, _ in AIRoadTypeList(AIRoad.ROADTRAMTYPES_TRAM)) Log("roadtype|" + rt + "|tram|" + AIRoad.GetName(rt));
	local count = 0;
	// Land depots before airports, which the map has more room for.
	foreach (pair in [["rail", AIVehicle.VT_RAIL], ["road", AIVehicle.VT_ROAD], ["ship", AIVehicle.VT_WATER], ["air", AIVehicle.VT_AIR]]) {
		if (!Has(PLAN_KINDS, pair[0])) continue;
		foreach (engine, _ in AIEngineList(pair[1])) {
			if (!AIEngine.IsBuildable(engine)) continue;
			this.Scout(engine, labels);
			count++;
		}
	}
	Log("done|" + count);
	while (true) this.Sleep(1000);
}
