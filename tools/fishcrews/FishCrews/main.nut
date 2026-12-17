// Every line it logs starts with FISHCREWS, so run.sh and check.py can grep them out of the debug output.
// Funds a grocery on the town's shore (sea_map.py), the buyer the catch needs, and a dock by it. Then it funds a fishing
// ground off the north shore for each entry of GROUNDS and runs its trawlers between the ground's own dock and the
// grocery's. The ground with no trawlers gets a passenger ferry calling at its dock instead, which must never
// count as its crew. At STOP_MONTH it stops the trawler of the ground named in STOP, whose crew must stop counting.
class FishCrews extends AIController {
	resumed = false; // a loaded game, whose grounds stand already
	function Start();
	function Save() { return {built = true}; }
	function Load(version, data) { this.resumed = true; }
}

const SEARCH = 7;
const GROUND_SEARCH = 1;
const STOP_MONTH = 4;
const DOCK_BY_MONTH = 3;
// A fishing ground's layout is 7 by 7 tiles of open water with its own tiles and dock 2 to 5 in from its north corner.
GROUNDS <- [
	{name = "none", ground = [39, 20],  depot = [36, 60],  trawlers = 0, ferry = true},
	{name = "one",  ground = [79, 20],  depot = [76, 60],  trawlers = 1, ferry = false},
	{name = "two",  ground = [119, 20], depot = [116, 60], trawlers = 2, ferry = false},
];
// The first flat row of the town's pocket, so the grocery stands inside the catchment of a dock on the shore below.
GROCERY <- [82, 112];
STOP <- "one";
TRAWLER <- "Cape Spear Trawler";
FERRY <- "Sunk Rock Ferry";

function Log(message) { AILog.Info("FISHCREWS " + message); }
function T(x, y) { return AIMap.GetTileIndex(x, y); }
function Where(tile) { return AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile); }

function EngineNamed(name) {
	foreach (engine, _ in AIEngineList(AIVehicle.VT_WATER)) {
		if (AIEngine.IsBuildable(engine) && AIEngine.GetName(engine) == name) return engine;
	}
	Log("fail engine " + name);
	return -1;
}

function CargoLabelled(label) {
	foreach (cargo, _ in AICargoList()) {
		if (AICargo.GetCargoLabel(cargo) == label) return cargo;
	}
	Log("fail cargo " + label);
	return -1;
}

function IsInclined(tile) {
	local slope = AITile.GetSlope(tile);
	return slope == AITile.SLOPE_NW || slope == AITile.SLOPE_SW || slope == AITile.SLOPE_SE || slope == AITile.SLOPE_NE;
}

// Tiles within @p reach of @p at, nearest first.
function TilesNear(at, reach) {
	local target = T(at[0], at[1]);
	local list = AITileList();
	list.AddRectangle(T(at[0] - reach, at[1] - reach), T(at[0] + reach, at[1] + reach));
	list.Valuate(AITile.GetDistanceManhattanToTile, target);
	list.Sort(AIList.SORT_BY_VALUE, AIList.SORT_ASCENDING);
	return list;
}

function BuildDockNear(at) {
	foreach (tile, _ in TilesNear(at, SEARCH)) {
		if (IsInclined(tile) && AIMarine.BuildDock(tile, AIStation.STATION_NEW)) return tile;
	}
	Log("fail dock near " + at[0] + "," + at[1] + " " + AIError.GetLastErrorString());
	return -1;
}

function BuildDepotNear(at) {
	foreach (tile, _ in TilesNear(at, SEARCH)) {
		if (AITile.IsWaterTile(tile) && AIMarine.BuildWaterDepot(tile, tile + T(1, 0))) return tile;
	}
	Log("fail depot near " + at[0] + "," + at[1] + " " + AIError.GetLastErrorString());
	return -1;
}

function IndustryTypeNamed(name) {
	foreach (type, _ in AIIndustryTypeList()) {
		if (AIIndustryType.GetName(type) == name) return type;
	}
	Log("fail industry type " + name);
	return -1;
}

// Logs "industry <name> <industry> <x,y>" for the industry funded nearest @p at, within @p reach. A fishing ground's north
// corner is open water, not one of its tiles, so the new industry is the one missing from the list before.
function BuildIndustryNear(type, name, at, reach) {
	local before = AIIndustryList();
	foreach (tile, _ in TilesNear(at, reach)) {
		if (!AIIndustryType.BuildIndustry(type, tile)) continue;
		foreach (industry, _ in AIIndustryList()) {
			if (before.HasItem(industry)) continue;
			Log("industry " + name + " " + industry + " " + Where(AIIndustry.GetLocation(industry)));
			return industry;
		}
	}
	Log("fail industry " + name + " " + AIError.GetLastErrorString());
	return -1;
}

// A stop reaches an industry only within a tile of its own tiles, so a rail station tile beside @p industry joins
// @p station to it. Returns the tile, or -1.
function JoinBeside(industry, station) {
	AIRail.SetCurrentRailType(AIRailTypeList().Begin());
	foreach (tile, _ in AITileList_IndustryAccepting(industry, 1)) {
		foreach (track in [AIRail.RAILTRACK_NE_SW, AIRail.RAILTRACK_NW_SE]) {
			if (AIRail.BuildRailStation(tile, track, 1, 1, station)) return tile;
		}
	}
	Log("fail join beside " + AIError.GetLastErrorString());
	return -1;
}

function BuildShip(depot, engine, cargo, a, b, flags_a, flags_b) {
	local v = AIVehicle.BuildVehicleWithRefit(depot, engine, cargo);
	if (!AIVehicle.IsValidVehicle(v)) {
		Log("fail ship " + AIError.GetLastErrorString());
		return -1;
	}
	AIOrder.AppendOrder(v, a, flags_a);
	AIOrder.AppendOrder(v, b, flags_b);
	AIVehicle.StartStopVehicle(v);
	return v;
}

function FishCrews::Start() {
	// A loaded game, as for screenshots, keeps its ships running and builds nothing.
	if (this.resumed) {
		while (true) this.Sleep(1000);
	}
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	local trawler = EngineNamed(TRAWLER);
	local ferry = EngineNamed(FERRY);
	local fish = CargoLabelled("FISH");
	local pass = CargoLabelled("PASS");
	local grounds = IndustryTypeNamed("Fishing Grounds");
	local grocery = IndustryTypeNamed("Grocery");
	if (trawler == -1 || ferry == -1 || fish == -1 || pass == -1 || grounds == -1 || grocery == -1) return;
	local radius = AIStation.GetCoverageRadius(AIStation.STATION_DOCK);
	local shop = BuildIndustryNear(grocery, "grocery", GROCERY, SEARCH);
	if (shop == -1) return;
	local shop_tile = AIIndustry.GetLocation(shop);
	local b = BuildDockNear([AIMap.GetTileX(shop_tile), AIMap.GetTileY(shop_tile) - 1]);
	if (b == -1 || JoinBeside(shop, AIStation.GetStationID(b)) == -1) return;
	Log("market " + Where(b) + " station " + AIStation.GetStationID(b) + " fish " + (AICargoList_StationAccepting(AIStation.GetStationID(b)).HasItem(fish) ? 8 : 0));
	local funded = {};
	foreach (g in GROUNDS) {
		local industry = BuildIndustryNear(grounds, g.name, g.ground, GROUND_SEARCH);
		if (industry != -1) funded[g.name] <- industry;
	}
	local stop = [];
	foreach (g in GROUNDS) {
		if (!(g.name in funded)) continue;
		local industry = funded[g.name];
		// A stop reaches a ground only within a tile of its tiles, so the ships call at the ground's own dock, which comes
		// with its last construction stage, a dozen tile loops later.
		local a = AIIndustry.GetDockLocation(industry);
		while (!AIMap.IsValidTile(a) && AIDate.GetMonth(AIDate.GetCurrentDate()) < DOCK_BY_MONTH) {
			this.Sleep(500);
			a = AIIndustry.GetDockLocation(industry);
		}
		local depot = BuildDepotNear(g.depot);
		if (!AIMap.IsValidTile(a)) Log("fail ground " + g.name + " never built its dock");
		if (!AIMap.IsValidTile(a) || depot == -1) continue;
		// The ground alone no longer makes its dock take passengers: 8 is one whole acceptance.
		Log("dock " + g.name + " " + Where(a) + " station " + AIStation.GetStationID(a) + " passengers " + AITile.GetCargoAcceptance(a, pass, 1, 1, radius)
				+ " stations near ground " + AIIndustry.GetAmountOfStationsAround(industry));
		for (local k = 0; k < g.trawlers; k++) {
			local v = BuildShip(depot, trawler, fish, a, b, AIOrder.OF_NONE, AIOrder.OF_UNLOAD | AIOrder.OF_NO_LOAD);
			if (v == -1) continue;
			Log("trawler " + g.name + " " + v + " capacity " + AIVehicle.GetCapacity(v, fish));
			if (g.name == STOP) stop.append(v);
		}
		if (g.ferry) {
			local v = BuildShip(depot, ferry, pass, a, b, AIOrder.OF_NONE, AIOrder.OF_NONE);
			if (v != -1) Log("ferry " + g.name + " " + v);
		}
	}
	Log("built");

	while (AIDate.GetMonth(AIDate.GetCurrentDate()) < STOP_MONTH) this.Sleep(500);
	foreach (v in stop) {
		AIVehicle.StartStopVehicle(v);
		Log("stop " + STOP + " " + v + " " + AIDate.GetMonth(AIDate.GetCurrentDate()));
	}
	while (true) this.Sleep(1000);
}
