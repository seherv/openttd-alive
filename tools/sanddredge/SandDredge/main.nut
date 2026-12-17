// Every line it logs starts with SANDDREDGE, so run.sh and check.py can grep them out of the debug output.
// Funds a glass works in the town's pocket on the sea's south shore (tools/fishcrews/sea_map.py), since the plateau takes
// no industry, and a dock below it. Then it funds a sand bank off that shore for each entry of BANKS and runs a dredger
// from the bank's own dock to the glass works' dock. The bank with no dredger must run on contractors. Each month it logs
// the glass the works made last month, which shows the sand reached it.
class SandDredge extends AIController {
	resumed = false; // a loaded game, whose banks stand already
	function Start();
	function Save() { return {built = true}; }
	function Load(version, data) { this.resumed = true; }
}

const SEARCH = 7;
const BANK_SEARCH = 2;
// A sand bank's layout is 6 by 6 tiles of open water, its bank and dock 2 to 4 in from its north corner. Both stand off
// the south shore, within the 16 tiles of land a bank needs.
BANKS <- [
	{name = "none", bank = [120, 100], depot = [116, 90], dredgers = 0},
	{name = "one",  bank = [60, 100],  depot = [66, 90],  dredgers = 1},
];
// Rows of the town's pocket past the shore ramp, whose slopes keep the plains a glass works needs off the first rows, yet
// within the catchment of a dock on the shore below. The works takes the first free spot, west to east.
GLASS_ROWS <- [68, 94, 114, 116];
SHORE_Y <- 111;
DOCK_BY_MONTH <- 4;
DREDGER <- "Zeeland Hopper Dredger";

function Log(message) { AILog.Info("SANDDREDGE " + message); }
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

// Logs "industry <name> <industry> <x,y>" for the industry funded nearest @p at, within @p reach. The new industry is the
// one missing from the list before, since a bank's north corner is open water, not one of its tiles.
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

// Logs "industry glass <industry> <x,y>" for the glass works funded at the first free spot of GLASS_ROWS.
function BuildGlassWorks(type) {
	local before = AIIndustryList();
	for (local y = GLASS_ROWS[2]; y <= GLASS_ROWS[3]; y++) {
		for (local x = GLASS_ROWS[0]; x <= GLASS_ROWS[1]; x++) {
			if (!AIIndustryType.BuildIndustry(type, T(x, y))) continue;
			foreach (industry, _ in AIIndustryList()) {
				if (before.HasItem(industry)) continue;
				Log("industry glass " + industry + " " + Where(AIIndustry.GetLocation(industry)));
				return industry;
			}
		}
	}
	Log("fail industry glass " + AIError.GetLastErrorString());
	return -1;
}

function SandDredge::Start() {
	// A loaded game, as for screenshots, keeps its ships running and builds nothing.
	if (this.resumed) {
		while (true) this.Sleep(1000);
	}
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	local dredger = EngineNamed(DREDGER);
	local sand = CargoLabelled("SAND");
	local glass = CargoLabelled("GLAS");
	local banks = IndustryTypeNamed("Sand Bank");
	local works_type = IndustryTypeNamed("Glass Works");
	if (dredger == -1 || sand == -1 || glass == -1 || banks == -1 || works_type == -1) return;
	local radius = AIStation.GetCoverageRadius(AIStation.STATION_DOCK);
	local works = BuildGlassWorks(works_type);
	if (works == -1) return;
	local b = BuildDockNear([AIMap.GetTileX(AIIndustry.GetLocation(works)) + 1, SHORE_Y]);
	if (b == -1 || JoinBeside(works, AIStation.GetStationID(b)) == -1) return;
	Log("market " + Where(b) + " station " + AIStation.GetStationID(b) + " sand " + (AICargoList_StationAccepting(AIStation.GetStationID(b)).HasItem(sand) ? 8 : 0));
	local funded = {};
	foreach (g in BANKS) {
		local industry = BuildIndustryNear(banks, g.name, g.bank, BANK_SEARCH);
		if (industry == -1) continue;
		if (!AIIndustry.HasDock(industry)) {
			Log("fail bank " + g.name + " has no dock");
			continue;
		}
		funded[g.name] <- industry;
	}
	foreach (g in BANKS) {
		if (!(g.name in funded)) continue;
		local industry = funded[g.name];
		// A funded bank's station comes with its last construction stage, a dozen tile loops later, in the second month.
		local a = AIIndustry.GetDockLocation(industry);
		while (!AIMap.IsValidTile(a) && AIDate.GetMonth(AIDate.GetCurrentDate()) < DOCK_BY_MONTH) {
			this.Sleep(500);
			a = AIIndustry.GetDockLocation(industry);
		}
		if (!AIMap.IsValidTile(a)) {
			Log("fail bank " + g.name + " never built its dock");
			continue;
		}
		Log("dock " + g.name + " " + Where(a) + " station " + AIStation.GetStationID(a));
		if (g.dredgers == 0) continue;
		local depot = BuildDepotNear(g.depot);
		if (depot == -1) continue;
		for (local k = 0; k < g.dredgers; k++) {
			local v = AIVehicle.BuildVehicle(depot, dredger);
			if (!AIVehicle.IsValidVehicle(v)) {
				Log("fail dredger " + AIError.GetLastErrorString());
				continue;
			}
			AIOrder.AppendOrder(v, a, AIOrder.OF_NONE);
			AIOrder.AppendOrder(v, b, AIOrder.OF_UNLOAD | AIOrder.OF_NO_LOAD);
			AIVehicle.StartStopVehicle(v);
			Log("dredger " + g.name + " " + v + " capacity " + AIVehicle.GetCapacity(v, sand));
		}
	}
	Log("built");

	local logged = -1;
	while (true) {
		local month = AIDate.GetMonth(AIDate.GetCurrentDate());
		if (month != logged) {
			logged = month;
			Log("glass month " + month + " made " + AIIndustry.GetLastMonthProduction(works, glass));
		}
		this.Sleep(100);
	}
}
