// Every line it logs starts with BAYSHOW, so shots.py can read where each scene is from the run log.
// It puts a one-tile stop on a straight road of each axis in the biggest town, a two-tile stop on each axis whose far
// end meets a junction, a one-tile stop on a one-way loop in the country, two stops of one station on a country road
// and a country road with truck and bus lay-bys where a semi, a semi with a truck behind it and a bus stand loading
// while buses and trucks drive past, then sends buses between them.
class BayShow extends AIController {
	used = null; // tiles a stop or its taper already takes
	loaded = false; // a loaded game holds the scene already, and the screenshots step it alike in every build
	constructor() { this.used = {}; }
	function Start();
	function Save() { return {scene = 1}; }
	function Load(version, data) { this.loaded = true; }
}

function Log(message) { AILog.Info("BAYSHOW " + message); }
function T(x, y) { return AIMap.GetTileIndex(x, y); }
function Where(tile) { return AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile); }
function Step(tile, dx, dy, k) { return T(AIMap.GetTileX(tile) + dx * k, AIMap.GetTileY(tile) + dy * k); }

function Check(ok, what) {
	if (!ok) Log("fail " + what + " " + AIError.GetLastErrorString());
	return ok;
}

function PassengerCargo() {
	foreach (cargo, _ in AICargoList()) if (AICargo.HasCargoClass(cargo, AICargo.CC_PASSENGERS)) return cargo;
	return -1;
}

// The mod's road vehicle set's vehicle of that name.
function PickEngine(name) {
	foreach (engine, _ in AIEngineList(AIVehicle.VT_ROAD)) {
		if (AIEngine.IsBuildable(engine) && AIEngine.GetRoadType(engine) == AIRoad.ROADTYPE_ROAD && AIEngine.GetName(engine) == name) return engine;
	}
	return -1;
}

// A flat plain road tile running along (dx, dy) only, with no junction, stop or depot.
function IsStraight(tile, dx, dy) {
	if (!AIMap.IsValidTile(tile) || !AIRoad.IsRoadTile(tile) || AIRoad.IsRoadStationTile(tile) || AIRoad.IsRoadDepotTile(tile)) return false;
	if (AITile.GetSlope(tile) != AITile.SLOPE_FLAT || AIRail.IsLevelCrossingTile(tile) || AIBridge.IsBridgeTile(tile)) return false;
	if (!AIRoad.AreRoadTilesConnected(tile, Step(tile, dx, dy, 1)) || !AIRoad.AreRoadTilesConnected(tile, Step(tile, dx, dy, -1))) return false;
	return !AIRoad.AreRoadTilesConnected(tile, Step(tile, dy, dx, 1)) && !AIRoad.AreRoadTilesConnected(tile, Step(tile, dy, dx, -1));
}

function IsJunction(tile) {
	if (!AIRoad.IsRoadTile(tile) || AIRoad.IsRoadStationTile(tile)) return false;
	local arms = 0;
	foreach (d in [[1, 0], [-1, 0], [0, 1], [0, -1]]) arms += AIRoad.AreRoadTilesConnected(tile, Step(tile, d[0], d[1], 1)) ? 1 : 0;
	return arms >= 3;
}

function BayShow::Free(tiles) {
	foreach (tile in tiles) if (tile in this.used) return false;
	return true;
}

// The first tile of the run on the town's front edge, toward the screen, where a stop of @p length tiles along
// (dx, dy) fits on straight road with a straight road before it, and after it too unless @p to_junction, when a
// junction must follow instead. Nothing stands in front of a stop there to hide it in the screenshots.
function BayShow::FindRun(centre, dx, dy, length, to_junction) {
	local best = -1;
	local best_front = -1;
	for (local ox = -20; ox <= 20; ox++) {
		for (local oy = -20; oy <= 20; oy++) {
			local start = T(AIMap.GetTileX(centre) + ox, AIMap.GetTileY(centre) + oy);
			local front = dx == 1 ? oy : ox;
			if (front <= best_front) continue;
			local tiles = [];
			local ok = true;
			for (local k = -1; k <= length && ok; k++) {
				local tile = Step(start, dx, dy, k);
				tiles.append(tile);
				ok = (k == length && to_junction) ? IsJunction(tile) : IsStraight(tile, dx, dy);
			}
			if (!ok || !this.Free(tiles)) continue;
			best = start;
			best_front = front;
		}
	}
	if (best == -1) return -1;
	for (local k = -1; k <= length; k++) this.used[Step(best, dx, dy, k)] <- true;
	return best;
}

// A stop of @p length tiles from @p start along (dx, dy), its tiles joined into one station, for buses unless @p truck.
// It is logged as a scene to shoot unless @p shown is false.
function BayShow::Stop(name, start, dx, dy, length, truck = false, shown = true) {
	local station = AIStation.STATION_NEW;
	local type = truck ? AIRoad.ROADVEHTYPE_TRUCK : AIRoad.ROADVEHTYPE_BUS;
	for (local k = 0; k < length; k++) {
		local tile = Step(start, dx, dy, k);
		if (!Check(AIRoad.BuildDriveThroughRoadStation(tile, Step(tile, dx, dy, 1), type, station), "stop " + name)) return -1;
		station = AIStation.GetStationID(tile);
	}
	// Houses and trees on the side toward the screen would hide the stop, so the screenshots see it over cleared land.
	for (local k = -1; k <= length; k++) {
		for (local row = 1; row <= 2; row++) {
			local front = Step(Step(start, dx, dy, k), dy, dx, row);
			if (AIRoad.IsRoadTile(front) || (AITile.IsBuildable(front) && !AITile.HasTreeOnTile(front))) continue;
			Check(AITile.DemolishTile(front), "clear " + name);
		}
	}
	if (shown) Log("scene " + name + " " + Where(start) + " axis " + (dx == 1 ? "x" : "y") + " tiles " + length + " station " + station + " height " + AITile.GetMaxHeight(start));
	return start;
}

// A depot on a buildable tile beside a road tile near @p near, joined to it.
function BayShow::Depot(near) {
	for (local r = 1; r < 20; r++) {
		for (local ox = -r; ox <= r; ox++) {
			for (local oy = -r; oy <= r; oy++) {
				local road = T(AIMap.GetTileX(near) + ox, AIMap.GetTileY(near) + oy);
				if (!AIRoad.IsRoadTile(road) || AIRoad.IsRoadStationTile(road) || road in this.used) continue;
				foreach (d in [[1, 0], [-1, 0], [0, 1], [0, -1]]) {
					local tile = Step(road, d[0], d[1], 1);
					if (!AITile.IsBuildable(tile) || AITile.GetSlope(tile) != AITile.SLOPE_FLAT) continue;
					if (!AIRoad.BuildRoadDepot(tile, road)) continue;
					if (AIRoad.BuildRoad(road, tile)) return tile;
					AIRoad.RemoveRoadDepot(tile);
				}
			}
		}
	}
	return -1;
}

// The first bus waits for a full load at stop @p wait, so the screenshots find a bus standing in that bay and others
// queueing behind it, while the other stop sees buses slide in and out.
function BayShow::Buses(depot, engine, count, stops, wait, spacing = 120) {
	for (local k = 0; k < count; k++) {
		local v = AIVehicle.BuildVehicle(depot, engine);
		if (!Check(AIVehicle.IsValidVehicle(v), "bus")) return;
		foreach (n, stop in stops) {
			local flags = AIOrder.OF_NON_STOP_INTERMEDIATE | (k == 0 && n == wait ? AIOrder.OF_FULL_LOAD_ANY : 0);
			AIOrder.AppendOrder(v, stop, flags);
		}
		AIVehicle.StartStopVehicle(v);
		this.Sleep(spacing);
	}
}

// A straight two-way country road 22 tiles along x with dead ends: bus and truck terminals at each end, a 1-tile truck
// lay-by (scene semi1), a 1-tile bus lay-by (bayx1c) and a 2-tile truck lay-by (semi2). A semi stands loading in each
// truck lay-by, a box truck behind the one in semi2, and a bus in the bus lay-by, while buses and trucks run between
// the terminals past them.
function BayShow::FreightRoad(bus, semi, truck) {
	for (local x0 = 12; x0 < AIMap.GetMapSizeX() - 28; x0 += 24) {
		for (local y0 = 12; y0 < AIMap.GetMapSizeY() - 12; y0 += 6) {
			local clear = true;
			for (local x = x0 - 2; x <= x0 + 23 && clear; x++) {
				for (local y = y0 - 2; y <= y0 + 3 && clear; y++) clear = AITile.IsBuildable(T(x, y)) && AITile.GetSlope(T(x, y)) == AITile.SLOPE_FLAT;
			}
			if (!clear) continue;
			if (!Check(AIRoad.BuildRoad(T(x0, y0), T(x0 + 21, y0)), "freight road")) continue;
			this.Stop("freight_wbus", T(x0 + 1, y0), 1, 0, 1, false, false);
			this.Stop("freight_wtruck", T(x0 + 2, y0), 1, 0, 1, true, false);
			this.Stop("semi1", T(x0 + 6, y0), 1, 0, 1, true);
			this.Stop("bayx1c", T(x0 + 10, y0), 1, 0, 1);
			this.Stop("semi2", T(x0 + 14, y0), 1, 0, 2, true);
			this.Stop("freight_etruck", T(x0 + 19, y0), 1, 0, 1, true, false);
			this.Stop("freight_ebus", T(x0 + 20, y0), 1, 0, 1, false, false);
			local depot = T(x0 + 4, y0 + 1);
			Check(AIRoad.BuildRoadDepot(depot, T(x0 + 4, y0)), "freight depot");
			Check(AIRoad.BuildRoad(T(x0 + 4, y0), depot), "freight depot road");
			// Loaders first, each with a full load that never comes, so it stands in its lay-by for good.
			this.Buses(depot, semi, 1, [T(x0 + 6, y0)], 0, 40);
			this.Buses(depot, semi, 1, [T(x0 + 14, y0)], 0, 60);
			this.Buses(depot, truck, 1, [T(x0 + 14, y0)], 0, 40);
			this.Buses(depot, bus, 1, [T(x0 + 10, y0)], 0, 40);
			this.Sleep(400);
			this.Buses(depot, bus, 3, [T(x0 + 1, y0), T(x0 + 20, y0)], -1, 90);
			this.Buses(depot, truck, 3, [T(x0 + 2, y0), T(x0 + 19, y0)], -1, 90);
			return;
		}
	}
	Log("fail freight road");
}

// A loop of road 12 by 4 tiles in open country whose top edge is one-way toward high x, so buses run it clockwise.
function BayShow::OneWayLoop() {
	for (local x0 = 12; x0 < AIMap.GetMapSizeX() - 24; x0 += 16) {
		for (local y0 = 12; y0 < AIMap.GetMapSizeY() - 12; y0 += 10) {
			local clear = true;
			for (local x = x0 - 2; x <= x0 + 14 && clear; x++) {
				for (local y = y0 - 2; y <= y0 + 6 && clear; y++) clear = AITile.IsBuildable(T(x, y)) && AITile.GetSlope(T(x, y)) == AITile.SLOPE_FLAT;
			}
			if (!clear) continue;
			local ok = Check(AIRoad.BuildOneWayRoad(T(x0, y0), T(x0 + 12, y0)), "one-way top");
			ok = Check(AIRoad.BuildRoad(T(x0 + 12, y0), T(x0 + 12, y0 + 4)), "one-way east") && ok;
			ok = Check(AIRoad.BuildRoad(T(x0 + 12, y0 + 4), T(x0, y0 + 4)), "one-way bottom") && ok;
			ok = Check(AIRoad.BuildRoad(T(x0, y0 + 4), T(x0, y0)), "one-way west") && ok;
			if (ok) return T(x0, y0);
		}
	}
	return -1;
}

// A straight two-way country road 16 tiles along x with dead ends, with two stops 4 tiles apart that share one station.
// Buses stop at the eastern one, then drive through the western one, which logs as scene twin.
// Returns [east end, twin station, west end, depot].
function BayShow::TwinRoad() {
	for (local x0 = 12; x0 < AIMap.GetMapSizeX() - 24; x0 += 18) {
		for (local y0 = 12; y0 < AIMap.GetMapSizeY() - 12; y0 += 6) {
			local clear = true;
			for (local x = x0 - 2; x <= x0 + 17 && clear; x++) {
				for (local y = y0 - 2; y <= y0 + 3 && clear; y++) clear = AITile.IsBuildable(T(x, y)) && AITile.GetSlope(T(x, y)) == AITile.SLOPE_FLAT;
			}
			if (!clear) continue;
			if (!Check(AIRoad.BuildRoad(T(x0, y0), T(x0 + 15, y0)), "twin road")) continue;
			local stops = [];
			local station = AIStation.STATION_NEW;
			foreach (k, x in [x0 + 13, x0 + 9, x0 + 5, x0 + 2]) {
				local tile = T(x, y0);
				local join = (k == 2) ? station : AIStation.STATION_NEW;
				if (!Check(AIRoad.BuildDriveThroughRoadStation(tile, T(x + 1, y0), AIRoad.ROADVEHTYPE_BUS, join), "twin stop")) return null;
				if (k == 1) station = AIStation.GetStationID(tile);
				stops.append(tile);
			}
			Log("scene twin " + Where(stops[2]) + " axis x tiles 1 station " + station + " height " + AITile.GetMaxHeight(stops[2]));
			local depot = T(x0 + 7, y0 + 1);
			Check(AIRoad.BuildRoadDepot(depot, T(x0 + 7, y0)), "twin depot");
			Check(AIRoad.BuildRoad(T(x0 + 7, y0), depot), "twin depot road");
			return [stops[0], stops[1], stops[3], depot];
		}
	}
	return null;
}

function BayShow::Start() {
	if (this.loaded) while (true) this.Sleep(1000);
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	local bus = PickEngine("Big bus");
	local semi = PickEngine("Curtainsider semi");
	local truck = PickEngine("Box truck");
	Log("engines " + bus + " " + semi + " " + truck);
	local towns = AITownList();
	towns.Valuate(AITown.GetPopulation);
	towns.Sort(AIList.SORT_BY_VALUE, false);
	local town = towns.Begin();
	local centre = AITown.GetLocation(town);
	Log("town " + AITown.GetName(town) + " at " + Where(centre) + " population " + AITown.GetPopulation(town));

	// The two-tile stops fit fewer places, so they choose first.
	local x2 = this.Stop("x2", this.FindRun(centre, 1, 0, 2, true), 1, 0, 2);
	local y2 = this.Stop("y2", this.FindRun(centre, 0, 1, 2, true), 0, 1, 2);
	local x1 = this.Stop("x1", this.FindRun(centre, 1, 0, 1, false), 1, 0, 1);
	local y1 = this.Stop("y1", this.FindRun(centre, 0, 1, 1, false), 0, 1, 1);
	local depot = this.Depot(centre);
	Check(depot != -1, "town depot");

	local loop = this.OneWayLoop();
	local oneway = -1;
	local back = -1;
	local loop_depot = -1;
	if (loop != -1) {
		oneway = this.Stop("oneway", Step(loop, 1, 0, 6), 1, 0, 1);
		back = this.Stop("back", T(AIMap.GetTileX(loop) + 6, AIMap.GetTileY(loop) + 4), 1, 0, 1);
		loop_depot = T(AIMap.GetTileX(loop) + 3, AIMap.GetTileY(loop) + 5);
		Check(AIRoad.BuildRoadDepot(loop_depot, Step(loop_depot, 0, 1, -1)), "loop depot");
		Check(AIRoad.BuildRoad(Step(loop_depot, 0, 1, -1), loop_depot), "loop depot road");
	}
	local twin = this.TwinRoad();
	if (bus == -1 || depot == -1) return;
	this.Buses(depot, bus, 4, [x1, y1], 1);
	this.Buses(depot, bus, 4, [x2, y2], 0);
	this.Buses(depot, bus, 3, [x1, y2], 1);
	if (oneway != -1 && back != -1) this.Buses(loop_depot, bus, 3, [oneway, back], 0);
	if (twin != null) this.Buses(twin[3], bus, 3, [twin[0], twin[1], twin[2]], -1);
	if (semi != -1 && truck != -1) this.FreightRoad(bus, semi, truck);
	Log("built");
	while (true) this.Sleep(1000);
}
