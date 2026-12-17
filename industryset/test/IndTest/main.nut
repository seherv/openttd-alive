// Every line it logs starts with INDTEST, so run.sh and check.py can grep them out of the debug output.
class IndTest extends AIController {
	function Start();
}

function Log(message) { AILog.Info("INDTEST " + message); }

function Labels(list) {
	local text = "";
	foreach (cargo, _ in list) text += AICargo.GetCargoLabel(cargo) + " ";
	return text;
}

function CargoByLabel(label) {
	foreach (cargo, _ in AICargoList()) if (AICargo.GetCargoLabel(cargo) == label) return cargo;
	return -1;
}

function TypeByName(name) {
	foreach (type, _ in AIIndustryTypeList()) if (AIIndustryType.GetName(type) == name) return type;
	return -1;
}

function IndustriesOf(type) {
	local list = AIIndustryList();
	list.Valuate(AIIndustry.GetIndustryType);
	list.KeepValue(type);
	return list;
}

// The north corner's height, which places the tile in a screenshot.
function Where(tile) {
	return AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile) + " height " + AITile.GetCornerHeight(tile, AITile.CORNER_N);
}

// A straight run of flat, buildable tiles, so one BuildRoad call lays it.
function LineClear(start, step, length) {
	for (local k = 0; k < length; k++) {
		local tile = start + step * k;
		if (!AIMap.IsValidTile(tile) || AIMap.DistanceManhattan(start, tile) != k) return false;
		if (!AITile.IsBuildable(tile) || AITile.GetSlope(tile) != AITile.SLOPE_FLAT) return false;
	}
	return true;
}

// Buildable engines of one vehicle type that carry the cargo, by default or by refit. Rail counts wagons only, since
// a default rail engine takes every cargo.
function Carriers(vehicle_type, cargo) {
	local engines = AIEngineList(vehicle_type);
	engines.Valuate(AIEngine.IsBuildable);
	engines.KeepValue(1);
	engines.Valuate(AIEngine.CanRefitCargo, cargo);
	engines.KeepValue(1);
	if (vehicle_type == AIVehicle.VT_RAIL) {
		engines.Valuate(AIEngine.IsWagon);
		engines.KeepValue(1);
	}
	return engines.Count();
}

// Logs the sea tile farthest from land. Distance counts steps along x plus y, as the game's water distance does,
// so offshore types that stand far out have room. Coast tiles count as land, the void rim as neither.
function OpenSea() {
	local size_x = AIMap.GetMapSizeX(), size_y = AIMap.GetMapSizeY(), far = size_x + size_y;
	local reach = array(size_x * size_y, far);
	for (local i = 0; i < reach.len(); i++) {
		local x = i % size_x, y = i / size_x;
		local rim = x == 0 || y == 0 || x == size_x - 1 || y == size_y - 1;
		if (!rim && !AITile.IsWaterTile(i)) reach[i] = 0;
	}
	for (local i = 0; i < reach.len(); i++) {
		local x = i % size_x;
		if (x > 0 && reach[i - 1] + 1 < reach[i]) reach[i] = reach[i - 1] + 1;
		if (i >= size_x && reach[i - size_x] + 1 < reach[i]) reach[i] = reach[i - size_x] + 1;
	}
	local best = 0, best_tile = 0;
	for (local i = reach.len() - 1; i >= 0; i--) {
		local x = i % size_x;
		if (x < size_x - 1 && reach[i + 1] + 1 < reach[i]) reach[i] = reach[i + 1] + 1;
		if (i + size_x < reach.len() && reach[i + size_x] + 1 < reach[i]) reach[i] = reach[i + size_x] + 1;
		if (reach[i] < far && reach[i] > best && AITile.IsSeaTile(i)) {
			best = reach[i];
			best_tile = i;
		}
	}
	Log("open sea " + best + " tiles from land at " + Where(best_tile));
}

function IndTest::Census() {
	Log("cargos " + Labels(AICargoList()));
	foreach (town, _ in AITownList()) Log("town " + AITown.GetName(town) + " at " + Where(AITown.GetLocation(town)));
	Log("north height " + AITile.GetCornerHeight(AIMap.GetTileIndex(1, 1), AITile.CORNER_N) + " map " + AIMap.GetMapSizeX() + "x" + AIMap.GetMapSizeY());
	OpenSea();
	foreach (cargo, _ in AICargoList()) {
		Log("carriers " + AICargo.GetCargoLabel(cargo) + " road " + Carriers(AIVehicle.VT_ROAD, cargo) + " wagons " + Carriers(AIVehicle.VT_RAIL, cargo) + " water " + Carriers(AIVehicle.VT_WATER, cargo));
	}
	foreach (type, _ in AIIndustryTypeList()) {
		Log("type " + AIIndustryType.GetName(type) + " count " + IndustriesOf(type).Count() + " accepts " + Labels(AIIndustryType.GetAcceptedCargo(type)) + "produces " + Labels(AIIndustryType.GetProducedCargo(type)));
	}
	local bug_type = TypeByName("Bugo Farm");
	foreach (industry, _ in IndustriesOf(bug_type)) {
		foreach (label in ["GRAI", "SLOP", "BEAN", "BUGS", "PASS"]) {
			Log("bug farm " + industry + " accepts " + label + " " + (AIIndustry.IsCargoAccepted(industry, CargoByLabel(label)) == AIIndustry.CAS_ACCEPTED));
		}
	}
}

// Funds a bug farm beside a straight road line that starts at a tile where a truck stop would catch a farm's cargo.
function IndTest::FundSite(farm_type, bug_type) {
	local radius = AIStation.GetCoverageRadius(AIStation.STATION_TRUCK_STOP);
	local size_x = AIMap.GetMapSizeX();
	local lines = 0, errors = {};
	foreach (farm, _ in IndustriesOf(farm_type)) {
		foreach (pickup, _ in AITileList_IndustryProducing(farm, radius)) {
			foreach (step in [1, size_x, -1, -size_x]) {
				local side = abs(step) == 1 ? size_x : 1;
				local start = pickup - step;
				if (!LineClear(start, step, 12)) continue;
				lines++;
				foreach (k in [7, 6, 8]) {
					foreach (offset in [side, -2 * side]) {
						local at = start + step * k + offset;
						if (AIIndustryType.BuildIndustry(bug_type, at)) return {farm = farm, start = start, step = step, side = side, at = at};
						errors[AIError.GetLastErrorString()] <- true;
					}
				}
			}
		}
	}
	local seen = "";
	foreach (error, _ in errors) seen += error + " ";
	Log("no site: " + lines + " clear lines, can build " + AIIndustryType.CanBuildIndustry(bug_type) + ", errors " + seen);
	return null;
}

// Funds one of every type the map lacks at random tiles, so each layout gets drawn and placed at least once.
function IndTest::FundMissing() {
	local size_x = AIMap.GetMapSizeX(), size_y = AIMap.GetMapSizeY();
	foreach (type, _ in AIIndustryTypeList()) {
		if (!IndustriesOf(type).IsEmpty()) continue;
		local errors = {};
		local built = false;
		for (local attempt = 0; attempt < 2000 && !built; attempt++) {
			local tile = AIMap.GetTileIndex(2 + AIBase.RandRange(size_x - 4), 2 + AIBase.RandRange(size_y - 4));
			built = AIIndustryType.BuildIndustry(type, tile);
			if (!built) errors[AIError.GetLastErrorString()] <- true;
		}
		local seen = "";
		foreach (error, _ in errors) seen += error + " ";
		Log((built ? "funded " : "could not fund ") + AIIndustryType.GetName(type) + (built ? "" : ": " + seen));
	}
}

// Funds one industry of a type within 14 tiles of a town centre, so a bugo farm beside it counts as near the town. It
// picks open land with room for a road line beside it.
function IndTest::FundNearTown(type) {
	foreach (town, _ in AITownList()) {
		local centre = AITown.GetLocation(town);
		local sites = AITileList();
		sites.AddRectangle(centre - AIMap.GetTileIndex(14, 14), centre + AIMap.GetTileIndex(14, 14));
		sites.Valuate(AITile.IsBuildableRectangle, 10, 10);
		sites.KeepValue(1);
		sites.Valuate(AIMap.DistanceManhattan, centre);
		sites.Sort(AIList.SORT_BY_VALUE, true);
		foreach (corner, _ in sites) {
			local tile = corner + AIMap.GetTileIndex(3, 3);
			if (AIIndustryType.BuildIndustry(type, tile)) return AIIndustry.GetIndustryID(tile);
		}
	}
	return -1;
}

// Finds an 8 by 7 patch of flat, buildable, non-road land that every fishing grounds layout fits, or returns -1.
function FlatPatch() {
	local size_x = AIMap.GetMapSizeX(), size_y = AIMap.GetMapSizeY();
	for (local y = 4; y < size_y - 11; y += 3) {
		for (local x = 4; x < size_x - 12; x += 3) {
			local corner = AIMap.GetTileIndex(x, y);
			local clear = true;
			for (local k = 0; k < 56 && clear; k++) {
				local tile = corner + AIMap.GetTileIndex(k % 8, k / 8);
				clear = AITile.IsBuildable(tile) && !AIRoad.IsRoadTile(tile) && AITile.GetSlope(tile) == AITile.SLOPE_FLAT;
			}
			if (clear) return corner;
		}
	}
	return -1;
}

// Fishing grounds work the sea but refuse a canal basin a company digs. One funding call tries every layout and
// reports the last refusal, which must be the set's own error. Then it funds fishing grounds at a random sea tile.
function IndTest::FundFishing() {
	local type = TypeByName("Fishing Grounds");
	local corner = FlatPatch();
	if (corner == -1) {
		Log("canal basin no site");
	} else {
		local dug = true;
		for (local k = 0; k < 56; k++) dug = AIMarine.BuildCanal(corner + AIMap.GetTileIndex(k % 8, k / 8)) && dug;
		local built = AIIndustryType.BuildIndustry(type, corner);
		local seen = built ? "" : AIError.GetLastErrorString() + " ";
		Log("canal basin at " + Where(corner) + " dug " + dug + " fishing grounds refused " + !built + " errors " + seen);
	}
	local size_x = AIMap.GetMapSizeX(), size_y = AIMap.GetMapSizeY();
	local errors = {};
	for (local attempt = 0; attempt < 2000; attempt++) {
		local tile = AIMap.GetTileIndex(2 + AIBase.RandRange(size_x - 4), 2 + AIBase.RandRange(size_y - 4));
		if (!AITile.IsSeaTile(tile)) continue;
		if (AIIndustryType.BuildIndustry(type, tile)) {
			Log("funded Fishing Grounds at sea at " + Where(tile));
			return;
		}
		errors[AIError.GetLastErrorString()] <- true;
	}
	local seen = "";
	foreach (error, _ in errors) seen += error + " ";
	Log("no Fishing Grounds funded at sea, errors " + seen);
}

function IndTest::ListIndustries() {
	foreach (industry, _ in AIIndustryList()) {
		Log("industry " + AIIndustryType.GetName(AIIndustry.GetIndustryType(industry)) + " at " + Where(AIIndustry.GetLocation(industry)));
	}
}

// How many industries at sea have the station ships load at. The game builds it once the tiles finish construction.
// GetDockLocation finds that station's tile, where HasDock only reads the type's flag.
function Docks() {
	local at_sea = 0, docks = 0;
	foreach (industry, _ in AIIndustryList()) {
		if (!AIIndustry.IsBuiltOnWater(industry)) continue;
		at_sea++;
		if (AIMap.IsValidTile(AIIndustry.GetDockLocation(industry))) docks++;
	}
	return docks + " of " + at_sea;
}

function IndTest::Start() {
	this.Census();
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	this.FundMissing();
	AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	local grai = CargoByLabel("GRAI");
	local bugs = CargoByLabel("BUGS");
	local bug_type = TypeByName("Bugo Farm");
	local farm_type = TypeByName("Arable Farm");
	local site = this.FundSite(farm_type, bug_type);
	if (site == null) {
		// The bugo farm stands on plains near a town, which the generated farm can be far from.
		Log("funded arable farm near a town " + this.FundNearTown(farm_type));
		site = this.FundSite(farm_type, bug_type);
	}
	if (site == null) {
		this.FundFishing();
		Log("delivery no site");
		this.ListIndustries();
		while (true) this.Sleep(1000);
	}
	local bug_farm = AIIndustry.GetIndustryID(site.at);
	Log("funded bug farm " + bug_farm + " at " + Where(site.at));
	this.ListIndustries();

	local start = site.start, step = site.step, side = site.side;
	local ok = AIRoad.BuildRoad(start, start + step * 11);
	local pickup = start + step;
	ok = ok && AIRoad.BuildDriveThroughRoadStation(pickup, pickup + step, AIRoad.ROADVEHTYPE_TRUCK, AIStation.STATION_NEW);
	local accepting = AITileList_IndustryAccepting(bug_farm, AIStation.GetCoverageRadius(AIStation.STATION_TRUCK_STOP));
	local drop = -1;
	foreach (k in [8, 7, 9, 6, 10]) {
		if (accepting.HasItem(start + step * k)) { drop = start + step * k; break; }
	}
	ok = ok && drop != -1 && AIRoad.BuildDriveThroughRoadStation(drop, drop + step, AIRoad.ROADVEHTYPE_TRUCK, AIStation.STATION_NEW);
	local depot = -1;
	foreach (k in [3, 4, 2, 5]) {
		foreach (offset in [side, -side]) {
			local front = start + step * k;
			if (depot == -1 && AIRoad.BuildRoadDepot(front + offset, front) && AIRoad.BuildRoad(front + offset, front)) depot = front + offset;
		}
	}
	ok = ok && depot != -1;
	Log("route built " + ok + " pickup " + Where(pickup) + " drop " + Where(drop) + " " + AIError.GetLastErrorString());
	this.FundFishing();

	local engines = AIEngineList(AIVehicle.VT_ROAD);
	engines.Valuate(AIEngine.CanRefitCargo, grai);
	engines.KeepValue(1);
	engines.Valuate(AIEngine.IsBuildable);
	engines.KeepValue(1);
	engines.Valuate(AIEngine.GetCapacity);
	engines.Sort(AIList.SORT_BY_VALUE, false);
	for (local n = 0; ok && n < 3 && !engines.IsEmpty(); n++) {
		local truck = AIVehicle.BuildVehicle(depot, engines.Begin());
		if (!AIVehicle.IsValidVehicle(truck)) break;
		if (AIVehicle.GetCapacity(truck, grai) == 0) AIVehicle.RefitVehicle(truck, grai);
		AIOrder.AppendOrder(truck, pickup, AIOrder.OF_NON_STOP_INTERMEDIATE);
		AIOrder.AppendOrder(truck, drop, AIOrder.OF_UNLOAD | AIOrder.OF_NO_LOAD | AIOrder.OF_NON_STOP_INTERMEDIATE);
		AIVehicle.StartStopVehicle(truck);
		Log("truck " + AIEngine.GetName(engines.Begin()) + " capacity " + AIVehicle.GetCapacity(truck, grai));
	}

	local month = AIDate.GetMonth(AIDate.GetCurrentDate());
	while (true) {
		this.Sleep(74);
		local now = AIDate.GetMonth(AIDate.GetCurrentDate());
		if (now == month) continue;
		month = now;
		local profit = 0;
		foreach (truck, _ in AIVehicleList()) profit += AIVehicle.GetProfitThisYear(truck);
		Log("month trucks profit " + profit + " bug farm made bugs " + AIIndustry.GetLastMonthProduction(bug_farm, bugs) + " farm made grain " + AIIndustry.GetLastMonthProduction(site.farm, grai) + " docks at sea " + Docks());
	}
}
