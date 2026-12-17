// Every line it logs starts with FISHFARM, so check.py can grep them out of the debug output.
// Funds a fish farm in each bay of the bay map (tools/fishfarm/bay_map.py): "reached" in the west bay and "cut" in the
// east one, whose shore base it cuts off by raising the water its workboat lies on. It builds a supply dock and a ship
// depot on the sea's south shore, and a market dock at the head of the west bay with a grocery by it, the buyer the fish
// needs. A feed ship runs from the supply dock to the reached farm's dock, and a fish ship from there to the market.
// run.sh puts feed waiting at the supply dock.
class FishFarm extends AIController {
	farms = null; // name to industry
	feeder = null; // the feed ship
	catcher = null; // the fish ship
	broken = false; // whether the break setting has been carried out
	start = 0; // the state ticks when it started, at the game's start, for the peep clock
	function Start();
	function Save() { return {farms = this.farms, feeder = this.feeder, catcher = this.catcher, broken = this.broken, start = this.start}; }
	function Load(version, data) {
		this.farms = data.farms; this.feeder = data.feeder; this.catcher = data.catcher; this.broken = data.broken; this.start = data.start;
	}
}

const SEARCH = 7;
FARMS <- [
	{name = "reached", at = [71, 101], rect = [70, 76, 97, 112]},
	{name = "cut",     at = [83, 101], rect = [82, 88, 97, 112]},
];
SUPPLY_AT <- [50, 96];
// The head of the west bay, by the town's pocket (bay_map.py).
MARKET_AT <- [73, 110];
MARKET_SEARCH <- 3;
BREAK_FROM_MONTH <- 4;
DEPOT_AT <- [54, 92];
// The fish ship comes in by a buoy north of the reached farm's landing, so the landing is the docking tile nearest its
// way in, and check.py sees it never stops there.
BUOY_AT <- [75, 101];
DOCK_BY_MONTH <- 4;
// The peep clock: a new game starts at 07:00, and a peep minute is 30 ticks (peep.h).
PEEP_START_MINUTE <- 7 * 60;
PEEP_TICKS_PER_MINUTE <- 30;
// The night hours the wall break runs in, after the day's crew roll at midnight and before the morning trip.
WALL_FROM_MINUTE <- 60;
WALL_UNTIL_MINUTE <- 6 * 60;

function Log(message) { AILog.Info("FISHFARM " + message); }
function T(x, y) { return AIMap.GetTileIndex(x, y); }
function Where(tile) { return AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile); }

function FeedCargo() {
	return CargoLabelled(AIController.GetSetting("slop") ? "SLOP" : "GRAI");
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

function TilesNear(at, reach) {
	local target = T(at[0], at[1]);
	local list = AITileList();
	list.AddRectangle(T(at[0] - reach, at[1] - reach), T(at[0] + reach, at[1] + reach));
	list.Valuate(AITile.GetDistanceManhattanToTile, target);
	list.Sort(AIList.SORT_BY_VALUE, AIList.SORT_ASCENDING);
	return list;
}

// World generation strews rocks along some coasts, so it clears the bay of anything but water first. Rocks on the water
// read as water here and cannot be cleared, so the bays leave room for a site beside them (bay_map.py).
function ClearBay(rect) {
	local list = AITileList();
	list.AddRectangle(T(rect[0], rect[2]), T(rect[1], rect[3] - 2));
	local cleared = 0;
	foreach (tile, _ in list) {
		if (AITile.IsWaterTile(tile)) continue;
		if (AITile.DemolishTile(tile)) cleared++;
	}
	if (cleared) Log("cleared " + cleared + " tiles in bay " + Where(T(rect[0], rect[2])));
}

// A rail station tile beside @p industry, joined to @p station. Returns the tile, or -1.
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

// A dock at the head of the west bay and a grocery in its catchment, so the farm's fish has a buyer, or -1.
function BuildMarket(fish) {
	local market = -1;
	foreach (tile, _ in TilesNear(MARKET_AT, MARKET_SEARCH)) {
		if (!IsInclined(tile) || !AIMarine.BuildDock(tile, AIStation.STATION_NEW)) continue;
		AIBaseStation.SetName(AIStation.GetStationID(tile), "Market");
		market = tile;
		break;
	}
	if (market == -1) {
		Log("fail market dock " + AIError.GetLastErrorString());
		return -1;
	}
	local grocery = IndustryTypeNamed("Grocery");
	if (grocery == -1) return -1;
	local radius = AIStation.GetCoverageRadius(AIStation.STATION_DOCK);
	local before = AIIndustryList();
	foreach (tile, _ in TilesNear([AIMap.GetTileX(market), AIMap.GetTileY(market)], radius)) {
		if (!AIIndustryType.BuildIndustry(grocery, tile)) continue;
		local shop = -1;
		foreach (industry, _ in AIIndustryList()) {
			if (!before.HasItem(industry)) shop = industry;
		}
		local station = AIStation.GetStationID(market);
		// A stop reaches an industry only within a tile of its own tiles, so a rail station tile beside the grocery joins
		// the market dock to it.
		if (shop == -1 || JoinBeside(shop, station) == -1) return -1;
		local takes = AICargoList_StationAccepting(station).HasItem(fish) ? 8 : 0;
		Log("market " + Where(market) + " station " + station + " grocery " + Where(tile) + " fish " + takes);
		return takes >= 8 ? market : -1;
	}
	Log("fail grocery " + AIError.GetLastErrorString());
	return -1;
}

function BuildFarmNear(type, farm) {
	ClearBay(farm.rect);
	local before = AIIndustryList();
	local tiles = TilesNear(farm.at, SEARCH);
	// Each try tries all four layouts.
	foreach (tile, _ in tiles) {
		if (!AIIndustryType.BuildIndustry(type, tile)) continue;
		foreach (industry, _ in AIIndustryList()) {
			if (before.HasItem(industry)) continue;
			Log("industry " + farm.name + " " + industry + " " + Where(AIIndustry.GetLocation(industry)));
			return industry;
		}
	}
	Log("fail industry " + farm.name + " " + AIError.GetLastErrorString());
	return -1;
}

// The farm's one tile off the water, its shore base.
function BaseOf(industry, rect) {
	local list = AITileList();
	list.AddRectangle(T(rect[0] - 1, rect[2]), T(rect[1] + 1, rect[3]));
	foreach (tile, _ in list) {
		if (AIIndustry.GetIndustryID(tile) == industry && AITile.GetMaxHeight(tile) > 0) return tile;
	}
	return -1;
}

// Raises every open water tile beside the base, so its workboat has nowhere to lie.
function CutOff(industry, rect) {
	local base = BaseOf(industry, rect);
	if (base == -1) {
		Log("fail base of cut");
		return;
	}
	foreach (offset in [T(1, 0) - T(0, 0), T(0, 1) - T(0, 0)]) {
		foreach (tile in [base + offset, base - offset]) {
			if (!AITile.IsWaterTile(tile)) continue;
			if (!AITile.RaiseTile(tile, AITile.SLOPE_ELEVATED)) Log("fail raise " + Where(tile) + " " + AIError.GetLastErrorString());
		}
	}
	Log("base cut " + Where(base));
}

// The peep minute of the day, from the ticks since @p start, the game's start give or take the AI's first ticks.
function PeepMinute(start) {
	return (PEEP_START_MINUTE + (AIDate.GetCurrentScaledDateTicks() - start) / PEEP_TICKS_PER_MINUTE) % (24 * 60);
}

// Walls in the farm's landing, the water by @p base nearest its @p dock as the game picks it, with a ship depot on
// each other side of it, each running away from it. The water regions still join through a depot's track, so the farm keeps its workboat
// way and its crew while no path leads out. Returns the sides left open.
function WallLanding(base, dock) {
	local steps = [1, -1, AIMap.GetMapSizeX(), -AIMap.GetMapSizeX()];
	local landing = -1;
	foreach (step in steps) {
		local tile = base + step;
		if (!AITile.IsWaterTile(tile) || AIMarine.IsWaterDepotTile(tile)) continue;
		local distance = AIMap.DistanceManhattan(tile, dock);
		if (landing == -1 || distance < AIMap.DistanceManhattan(landing, dock) || (distance == AIMap.DistanceManhattan(landing, dock) && tile < landing)) landing = tile;
	}
	if (landing == -1) return 4;
	local left = 0;
	foreach (step in steps) {
		local side = landing + step;
		if (side == base || AIMarine.IsWaterDepotTile(side) || !AITile.IsWaterTile(side)) continue;
		local from = step > 0 ? side : side + step;
		local length = step > 0 ? step : -step;
		if (!AIMarine.BuildWaterDepot(from, from + length)) {
			Log("fail wall " + Where(side) + " " + AIError.GetLastErrorString());
			left++;
		}
	}
	if (left == 0) Log("break wall " + Where(landing));
	return left;
}

function WaitForDock(controller, industry, name) {
	local dock = AIIndustry.GetDockLocation(industry);
	while (!AIMap.IsValidTile(dock) && AIDate.GetMonth(AIDate.GetCurrentDate()) < DOCK_BY_MONTH) {
		controller.Sleep(500);
		dock = AIIndustry.GetDockLocation(industry);
	}
	if (!AIMap.IsValidTile(dock)) {
		Log("fail farm " + name + " never built its dock");
		return -1;
	}
	Log("dock " + name + " " + Where(dock) + " station " + AIStation.GetStationID(dock));
	return dock;
}

// The cheapest ship on sale that refits to @p cargo, built in @p depot and refitted.
function ShipFor(depot, cargo) {
	local engines = AIEngineList(AIVehicle.VT_WATER);
	engines.Valuate(AIEngine.GetPrice);
	engines.Sort(AIList.SORT_BY_VALUE, AIList.SORT_ASCENDING);
	foreach (engine, _ in engines) {
		if (!AIEngine.IsBuildable(engine) || !AIEngine.CanRefitCargo(engine, cargo)) continue;
		local v = AIVehicle.BuildVehicle(depot, engine);
		if (!AIVehicle.IsValidVehicle(v)) continue;
		if (AIVehicle.RefitVehicle(v, cargo)) return v;
		AIVehicle.SellVehicle(v);
	}
	Log("fail ship for " + AICargo.GetCargoLabel(cargo) + " " + AIError.GetLastErrorString());
	return -1;
}

// The break the setting asks for, from BREAK_FROM_MONTH on, so check.py's settled months see the farm work first. Cutting
// the reached farm's shore base off raises the water by it, which fails under a workboat that lies there, so it runs
// while the boat is out at the pens. Stopping the fish ship while it lies on the pens' berth leaves the workboat another
// mooring. Walling the reached farm's landing in at night leaves its morning trip no path. Demolishing the town's
// houses takes its workers' homes, as far as the town lets the company.
function BreakFarm(controller) {
	local kind = AIController.GetSetting("break");
	if (kind == 0 || controller.broken || AIDate.GetMonth(AIDate.GetCurrentDate()) < BREAK_FROM_MONTH) return;
	if (kind == 1) {
		local base = BaseOf(controller.farms["reached"], FARMS[0].rect);
		local left = 0;
		foreach (offset in [T(1, 0) - T(0, 0), T(0, 1) - T(0, 0)]) {
			foreach (tile in [base + offset, base - offset]) {
				if (AITile.IsWaterTile(tile) && !AITile.RaiseTile(tile, AITile.SLOPE_ELEVATED)) left++;
			}
		}
		if (left == 0) {
			Log("break cut " + Where(base));
			controller.broken = true;
		}
		return;
	}
	if (kind == 4) {
		local minute = PeepMinute(controller.start);
		if (minute < WALL_FROM_MINUTE || minute >= WALL_UNTIL_MINUTE) return;
		local reached = controller.farms["reached"];
		controller.broken = WallLanding(BaseOf(reached, FARMS[0].rect), AIIndustry.GetDockLocation(reached)) == 0;
		return;
	}
	if (kind == 2) {
		local v = controller.catcher;
		if (AIVehicle.GetState(v) != AIVehicle.VS_AT_STATION || AIOrder.ResolveOrderPosition(v, AIOrder.ORDER_CURRENT) != 1) return;
		if (AIVehicle.StartStopVehicle(v)) {
			Log("break block " + Where(AIVehicle.GetLocation(v)));
			controller.broken = true;
		}
		return;
	}
	local demolished = 0;
	local refused = 0;
	foreach (town, _ in AITownList()) {
		local at = AITown.GetLocation(town);
		foreach (tile, _ in TilesNear([AIMap.GetTileX(at), AIMap.GetTileY(at)], 12)) {
			if (AITile.IsBuildable(tile) || AIRoad.IsRoadTile(tile) || AITile.IsWaterTile(tile) || AITile.IsStationTile(tile)) continue;
			if (AIIndustry.IsValidIndustry(AIIndustry.GetIndustryID(tile)) || AITile.GetTownAuthority(tile) != town) continue;
			if (AITile.DemolishTile(tile)) demolished++; else refused++;
		}
	}
	Log("break town demolished " + demolished + " refused " + refused);
	controller.broken = true;
}

// The tile @p v lies on at the reached farm's dock @p station, or -1 when it is not stopped there.
function StopTile(v, station) {
	if (!AIVehicle.IsValidVehicle(v) || AIVehicle.GetState(v) != AIVehicle.VS_AT_STATION) return -1;
	local order = AIOrder.GetOrderDestination(v, AIOrder.ORDER_CURRENT);
	return AIStation.GetStationID(order) == station ? AIVehicle.GetLocation(v) : -1;
}

// Logs each farm's fish made and taken last month at the start of each month, and the feed the feed ship unloaded
// at the reached farm's dock so far, seen as each fall of its load, since it loads only at the supply dock. Logs the
// tile each company ship stops on at that dock, once a stop, so check.py sees none takes the workboat's landing.
function LogMonths(controller) {
	local fish = CargoLabelled("FISH");
	local feed = FeedCargo();
	local station = AIStation.GetStationID(AIIndustry.GetDockLocation(controller.farms["reached"]));
	local ships = {fish = controller.catcher, feed = controller.feeder};
	local stops = {fish = -1, feed = -1};
	local load = 0;
	local fed = 0;
	local logged = AIDate.GetMonth(AIDate.GetCurrentDate());
	while (true) {
		controller.Sleep(controller.broken ? 100 : 5);
		BreakFarm(controller);
		foreach (name, v in ships) {
			local tile = StopTile(v, station);
			if (tile != -1 && tile != stops[name]) Log("stop " + name + " " + Where(tile));
			stops[name] = tile;
		}
		local now = AIVehicle.IsValidVehicle(controller.feeder) ? AIVehicle.GetCargoLoad(controller.feeder, feed) : 0;
		if (now < load) fed += load - now;
		load = now;
		local month = AIDate.GetMonth(AIDate.GetCurrentDate());
		if (month == logged) continue;
		logged = month;
		foreach (name, industry in controller.farms) {
			Log("month " + month + " " + name + " fish made " + AIIndustry.GetLastMonthProduction(industry, fish) + " taken "
				+ AIIndustry.GetLastMonthTransported(industry, fish) + " feed brought " + (name == "reached" ? fed : 0));
		}
	}
}

function FishFarm::Start() {
	if (this.farms != null) LogMonths(this);
	this.start = AIDate.GetCurrentScaledDateTicks();
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	local feed = FeedCargo();
	local fish = CargoLabelled("FISH");
	local type = IndustryTypeNamed("Fish Farm");
	if (feed == -1 || fish == -1 || type == -1) return;
	foreach (town, _ in AITownList()) Log("town " + AITown.GetName(town) + " " + Where(AITown.GetLocation(town)));
	local funded = {};
	foreach (farm in FARMS) {
		local industry = BuildFarmNear(type, farm);
		if (industry != -1) funded[farm.name] <- industry;
	}
	if (!("reached" in funded) || !("cut" in funded)) return;
	this.farms = funded;
	CutOff(funded["cut"], FARMS[1].rect);
	local supply = -1;
	foreach (tile, _ in TilesNear(SUPPLY_AT, SEARCH)) {
		if (!IsInclined(tile) || !AIMarine.BuildDock(tile, AIStation.STATION_NEW)) continue;
		AIBaseStation.SetName(AIStation.GetStationID(tile), "Supply");
		supply = tile;
		break;
	}
	local depot = -1;
	foreach (tile, _ in TilesNear(DEPOT_AT, SEARCH)) {
		if (AITile.IsWaterTile(tile) && AIMarine.BuildWaterDepot(tile, tile + T(1, 0))) {
			depot = tile;
			break;
		}
	}
	if (supply == -1 || depot == -1) {
		Log("fail supply dock or depot " + AIError.GetLastErrorString());
		return;
	}
	Log("supply " + Where(supply) + " station " + AIStation.GetStationID(supply) + " depot " + Where(depot));
	local market = BuildMarket(fish);
	if (market == -1) return;
	local dock = WaitForDock(this, funded["reached"], "reached");
	if (dock == -1 || WaitForDock(this, funded["cut"], "cut") == -1) return;
	local feeder = ShipFor(depot, feed);
	local catcher = ShipFor(depot, fish);
	if (feeder == -1 || catcher == -1) return;
	AIOrder.AppendOrder(feeder, supply, AIOrder.OF_NONE);
	AIOrder.AppendOrder(feeder, dock, AIOrder.OF_UNLOAD | AIOrder.OF_NO_LOAD);
	local buoy = T(BUOY_AT[0], BUOY_AT[1]);
	if (!AIMarine.BuildBuoy(buoy)) {
		Log("fail buoy " + AIError.GetLastErrorString());
		return;
	}
	AIOrder.AppendOrder(catcher, buoy, AIOrder.OF_NONE);
	AIOrder.AppendOrder(catcher, dock, AIOrder.OF_NONE);
	AIOrder.AppendOrder(catcher, market, AIOrder.OF_UNLOAD | AIOrder.OF_NO_LOAD);
	AIVehicle.StartStopVehicle(feeder);
	AIVehicle.StartStopVehicle(catcher);
	this.feeder = feeder;
	this.catcher = catcher;
	Log("feed ship " + feeder + " fish ship " + catcher);
	Log("built");
	LogMonths(this);
}
