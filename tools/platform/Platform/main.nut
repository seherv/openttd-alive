// Every line it logs starts with PLATFORM, so run.sh and check.py can grep them out of the debug output.
// Funds two offshore platforms on the sea map (tools/fishcrews/sea_map.py): "near", 41 tiles off the town's shore, and
// "far", in the sea's far corner, out of any crew boat's reach. It builds the crew dock and a ship depot on the town's
// shore, and a supply dock beside them whose reefer carries bread to the near platform's own dock. run.sh puts bread
// waiting at the supply dock each month. A tanker takes the near platform's oil to a refinery on the shore. Each month it
// logs both platforms' food stock.
class Platform extends AIController {
	resumed = false; // a loaded game, whose platforms stand already
	function Start();
	function Save() { return {built = true}; }
	function Load(version, data) { this.resumed = true; }
}

const SEARCH = 7;
const PLATFORM_SEARCH = 3;
// A platform's layout is 6 by 7 tiles of open water, the rig 2 in from its north corner. Both stand 12 to 64 tiles from
// land, near 41 tiles off the town's shore and far 15 off the east shore, 140 from the depot.
PLATFORMS <- [
	{name = "near", at = [70, 70]},
	{name = "far",  at = [124, 14]},
];
SHORE_Y <- 111;
CREW_DOCK_X <- 76;
SUPPLY_DOCK_X <- 92;
DEPOT_AT <- [76, 104];
DOCK_BY_MONTH <- 4;
SUPPLY_SHIP <- "Cape Spear Trawler";
OIL_SHIP <- "Eddystone Tanker";
REFINERY_AT <- [104, 116];
REFINERY_RIVER <- 3;
OIL_DOCK_SEARCH <- 8;
FOODS <- ["BRED", "DAIR", "MEAT", "VEG_"];

function max(a, b) { return a > b ? a : b; }
function Log(message) { AILog.Info("PLATFORM " + message); }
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

function IndustryTypeNamed(name) {
	foreach (type, _ in AIIndustryTypeList()) {
		if (AIIndustryType.GetName(type) == name) return type;
	}
	Log("fail industry type " + name);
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

function BuildDockNear(at, name) {
	foreach (tile, _ in TilesNear(at, SEARCH)) {
		if (!IsInclined(tile) || !AIMarine.BuildDock(tile, AIStation.STATION_NEW)) continue;
		AIBaseStation.SetName(AIStation.GetStationID(tile), name);
		return tile;
	}
	Log("fail dock " + name + " " + AIError.GetLastErrorString());
	return -1;
}

function BuildDepotNear(at) {
	foreach (tile, _ in TilesNear(at, SEARCH)) {
		if (AITile.IsWaterTile(tile) && AIMarine.BuildWaterDepot(tile, tile + T(1, 0))) return tile;
	}
	Log("fail depot " + AIError.GetLastErrorString());
	return -1;
}

// Logs "industry <name> <industry> <x,y>" for the platform funded nearest @p at. The new industry is the one missing
// from the list before, since a platform's north corner is open water, not one of its tiles.
function BuildPlatformNear(type, name, at, reach = PLATFORM_SEARCH) {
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

// A refinery on the shore east of the supply dock, its own dock, and a tanker carrying the near platform's oil there, so
// its window shows a buyer. A refinery is founded only with water beside it, and the plateau's flat land lies past a
// ramp of slopes, so a short river is dug along the site first (run.sh enable_build_river). A failure is logged and
// leaves the rest of the scene as it was.
function BuildOilRoute(near, depot) {
	for (local dx = 0; dx < REFINERY_RIVER; dx++) {
		if (!AIMarine.BuildRiver(T(REFINERY_AT[0] + dx, REFINERY_AT[1] - 1))) Log("fail river " + AIError.GetLastErrorString());
	}
	local refinery = BuildPlatformNear(IndustryTypeNamed("Oil Refinery"), "refinery", REFINERY_AT, 10);
	if (refinery == -1) return;
	local site = AIIndustry.GetLocation(refinery);
	local oil_dock = -1;
	foreach (tile, _ in TilesNear([AIMap.GetTileX(site), AIMap.GetTileY(site)], OIL_DOCK_SEARCH)) {
		if (!IsInclined(tile) || !AIMarine.BuildDock(tile, AIStation.STATION_NEW)) continue;
		AIBaseStation.SetName(AIStation.GetStationID(tile), "Refinery");
		oil_dock = tile;
		break;
	}
	if (oil_dock != -1 && JoinBeside(refinery, AIStation.GetStationID(oil_dock)) == -1) return;
	local oil = CargoLabelled("OIL_");
	local tanker = EngineNamed(OIL_SHIP);
	if (oil_dock == -1 || oil == -1 || tanker == -1) {
		Log("fail oil route " + AIError.GetLastErrorString());
		return;
	}
	if (!AICargoList_StationAccepting(AIStation.GetStationID(oil_dock)).HasItem(oil)) Log("fail oil dock takes no oil");
	local v = AIVehicle.BuildVehicle(depot, tanker);
	if (!AIVehicle.IsValidVehicle(v) || !AIVehicle.RefitVehicle(v, oil)) {
		Log("fail tanker " + AIError.GetLastErrorString());
		return;
	}
	AIOrder.AppendOrder(v, near, AIOrder.OF_NONE);
	AIOrder.AppendOrder(v, oil_dock, AIOrder.OF_UNLOAD | AIOrder.OF_NO_LOAD);
	AIVehicle.StartStopVehicle(v);
	Log("tanker " + v + " refinery dock " + Where(oil_dock));
}

// A funded platform's station comes with its last construction stage, a dozen tile loops later.
function WaitForDock(controller, industry, name) {
	local dock = AIIndustry.GetDockLocation(industry);
	while (!AIMap.IsValidTile(dock) && AIDate.GetMonth(AIDate.GetCurrentDate()) < DOCK_BY_MONTH) {
		controller.Sleep(500);
		dock = AIIndustry.GetDockLocation(industry);
	}
	if (!AIMap.IsValidTile(dock)) {
		Log("fail platform " + name + " never built its dock");
		return -1;
	}
	Log("dock " + name + " " + Where(dock) + " station " + AIStation.GetStationID(dock));
	return dock;
}

function FoodStock(industry, foods) {
	if (!AIIndustry.IsValidIndustry(industry)) return -1;
	local stock = 0;
	foreach (cargo in foods) stock += AIIndustry.GetStockpiledCargo(industry, cargo);
	return stock;
}

function Platform::Start() {
	// A loaded game, as for screenshots, keeps its ships running and builds nothing.
	if (this.resumed) {
		while (true) this.Sleep(1000);
	}
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	local ship = EngineNamed(SUPPLY_SHIP);
	local bread = CargoLabelled("BRED");
	local type = IndustryTypeNamed("Offshore Platform");
	if (ship == -1 || bread == -1 || type == -1) return;
	local foods = [];
	foreach (label in FOODS) foods.append(CargoLabelled(label));
	local funded = {};
	foreach (p in PLATFORMS) {
		local industry = BuildPlatformNear(type, p.name, p.at);
		if (industry != -1) funded[p.name] <- industry;
	}
	if (!("near" in funded) || !("far" in funded)) return;
	local crew = BuildDockNear([CREW_DOCK_X, SHORE_Y], "Crew Dock");
	local supply = BuildDockNear([SUPPLY_DOCK_X, SHORE_Y], "Supply");
	local depot = BuildDepotNear(DEPOT_AT);
	if (crew == -1 || supply == -1 || depot == -1) return;
	Log("crew dock " + Where(crew) + " station " + AIStation.GetStationID(crew) + " depot " + Where(depot));
	local near = WaitForDock(this, funded["near"], "near");
	local far = WaitForDock(this, funded["far"], "far");
	if (near == -1 || far == -1) return;
	local v = AIVehicle.BuildVehicle(depot, ship);
	if (!AIVehicle.IsValidVehicle(v) || !AIVehicle.RefitVehicle(v, bread)) {
		Log("fail supply ship " + AIError.GetLastErrorString());
		return;
	}
	AIOrder.AppendOrder(v, supply, AIOrder.OF_NONE);
	AIOrder.AppendOrder(v, near, AIOrder.OF_UNLOAD | AIOrder.OF_NO_LOAD);
	AIVehicle.StartStopVehicle(v);
	Log("supply ship " + v + " capacity " + AIVehicle.GetCapacity(v, bread));
	BuildOilRoute(near, depot);
	Log("built");

	// The peaks show a delivery the crew ate before the month's sample.
	local logged = -1;
	local food_peak = 0;
	local load_peak = 0;
	while (true) {
		local month = AIDate.GetMonth(AIDate.GetCurrentDate());
		food_peak = max(food_peak, FoodStock(funded["near"], foods));
		load_peak = max(load_peak, AIVehicle.GetCargoLoad(v, bread));
		if (month != logged) {
			logged = month;
			Log("food month " + month + " near " + FoodStock(funded["near"], foods) + " far " + FoodStock(funded["far"], foods)
				+ " peak " + food_peak + " ship peak " + load_peak);
			food_peak = 0;
			load_peak = 0;
		}
		this.Sleep(20);
	}
}
