// Every line it logs starts with SHIPPACE, so run.sh and check.py can grep them out of the debug output.
// Each route gets two docks on the sea map (sea_map.py), or shares another route's, and its ships, which shuttle between
// them. Each tick it follows every ship and logs a trip from leaving one dock to stopping at the other, with its ticks,
// the tiles it entered and its speed in km/h the tick before it stopped, and the load it leaves each dock with. A
// ship that stands still away from a dock for ANCHOR_TICKS waits at anchor for a berth. It logs the tick it stopped and
// the tick it moved on.
class ShipPace extends AIController {
	ships = null;    // records of the ships followed
	cargos = null;   // cargo by label
	resumed = false; // a loaded game, whose routes stand already
	constructor() { this.ships = []; this.cargos = {}; }
	function Start();
	function Save() { return {built = true}; }
	function Load(version, data) { this.resumed = true; }
}

// Dock and depot targets on sea_map.py's layout: the sea spans tiles 20 to 140 by 20 to 120, the island 70 to 90 by
// 70 to 95, and the inlet 40 to 45 runs south from the sea to 150. Each dock goes on the coast slope nearest its target.
const SEARCH = 7;
const SECOND_SHIP_TICKS = 1500;
const STUCK_TICKS = 5000;
// Longer than a ship's turn on the spot, 8 ticks for each 45 degrees.
const ANCHOR_TICKS = 40;
ROUTES <- [
	{name = "hop",     hull = "ferry", a = [30, 20],  b = [46, 20],  depot = [38, 27], count = 1},
	{name = "harbour", hull = "ferry", a = [42, 150], b = [75, 120], depot = [60, 112], count = 1},
	{name = "open",    hull = "ferry", a = [20, 35],  b = [140, 35], depot = [28, 38], count = 2},
	{name = "island",  hull = "ferry", a = [20, 82],  b = [140, 82], depot = [28, 66], count = 2},
	{name = "hover",   hull = "hover", a = [20, 55],  b = [140, 55], depot = [28, 50], count = 2},
	// Three ferries to a station with two docks, so one often finds a dock taken and sails to the other.
	{name = "twin",    hull = "ferry", a = [100, 20], b = [118, 20], twin = [124, 20], depot = [110, 26], count = 3},
	// Eight ferries leave together between two one-dock stations, more than the docks serve, so ships always queue at
	// anchor for each berth in turn.
	{name = "busy",    hull = "ferry", a = [100, 120], b = [116, 120], depot = [108, 112], count = 1, burst = 8},
	// One station with a dock on the sea and one on the lake (sea_map.py), whose waters do not meet. Eight lake ferries
	// queue for their dock there, since their other end has two, and the lone sea ferry must never wait or slow down
	// behind them for its own.
	{name = "seaside", hull = "ferry", a = [140, 104], b = [132, 120], depot = [128, 112], count = 1},
	{name = "lake",    hull = "ferry", a = [118, 136], b = [132, 130], join = "seaside.b", twin = [118, 140], twin_end = "a", depot = [130, 137], count = 1, burst = 8},
	// A barge full loads coal at a one-dock port, coal only its feeder brings there, while the feeder waits at anchor for
	// that dock, so the barge must yield it. The feeder's own port gets the coal from the month scripts (run.sh).
	// Its round trip is short beside the month the coal takes to come, so it waits the 15 days most months.
	{name = "fill",    hull = "barge", cargo = "COAL", a = [64, 20],  b = [56, 20],  depot = [70, 27], count = 1, orders = ["full", "transfer"]},
	{name = "feed",    hull = "barge", cargo = "COAL", a = [76, 20],  b = "fill.a",  depot = [70, 27], count = 1, orders = ["full", "transfer"], feed = "ShipPaceFeed"},
	// As above at a port with a second dock, which the feeder takes, so no ship yields. The ferries carry passengers,
	// which every dock here takes. The feeder's transfer order must put them off for the ferry, not deliver them.
	{name = "fill2",   hull = "ferry", cargo = "PASS", a = [20, 92],  b = [20, 102], twin = [20, 108], depot = [28, 104], count = 1, orders = ["transfer", "full"]},
	{name = "feed2",   hull = "ferry", cargo = "PASS", a = [20, 116], b = "fill2.b", depot = [28, 104], count = 1, orders = ["full", "transfer"], feed = "ShipPaceFeed2"},
];
HULLS <- {ferry = "Sunk Rock Ferry", hover = "Pegwell Super 4 Hovercraft", barge = "Whitgift Freight Barge"};
ORDER_FLAGS <- {
	none = AIOrder.OF_NONE,
	full = AIOrder.OF_FULL_LOAD_ANY,
	transfer = AIOrder.OF_TRANSFER | AIOrder.OF_NO_LOAD,
};

function Log(message) { AILog.Info("SHIPPACE " + message); }
function T(x, y) { return AIMap.GetTileIndex(x, y); }
function Where(tile) { return AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile); }

function EngineNamed(name) {
	foreach (engine, _ in AIEngineList(AIVehicle.VT_WATER)) {
		if (AIEngine.IsBuildable(engine) && AIEngine.GetName(engine) == name) return engine;
	}
	return -1;
}

function IsInclined(tile) {
	local slope = AITile.GetSlope(tile);
	return slope == AITile.SLOPE_NW || slope == AITile.SLOPE_SW || slope == AITile.SLOPE_SE || slope == AITile.SLOPE_NE;
}

// Tiles within SEARCH of @p at, nearest first.
function TilesNear(at) {
	local target = T(at[0], at[1]);
	local list = AITileList();
	list.AddRectangle(T(at[0] - SEARCH, at[1] - SEARCH), T(at[0] + SEARCH, at[1] + SEARCH));
	list.Valuate(AITile.GetDistanceManhattanToTile, target);
	list.Sort(AIList.SORT_BY_VALUE, AIList.SORT_ASCENDING);
	return list;
}

function BuildDockNear(at, station = AIStation.STATION_NEW) {
	foreach (tile, _ in TilesNear(at)) {
		if (!IsInclined(tile)) continue;
		if (AIMarine.BuildDock(tile, station)) return tile;
	}
	Log("fail dock near " + at[0] + "," + at[1] + " " + AIError.GetLastErrorString());
	return -1;
}

function BuildDepotNear(at) {
	foreach (tile, _ in TilesNear(at)) {
		if (!AITile.IsWaterTile(tile)) continue;
		if (AIMarine.BuildWaterDepot(tile, tile + T(1, 0))) return tile;
	}
	Log("fail depot near " + at[0] + "," + at[1] + " " + AIError.GetLastErrorString());
	return -1;
}

// Logs "dock <route> <end> <x,y> <station>" for each dock a route's ships stop at, so check.py knows which berths
// they may claim.
function LogDock(route, end, tile) {
	Log("dock " + route + " " + end + " " + Where(tile) + " " + AIStation.GetStationID(tile));
}

// Builds @p route's dock at its end @p key, joined to station @p join, or takes the docks of the route end it names, as
// "fill.a". Records them in @p docks_of under "<route>.<key>" and returns the first.
function ShipPace::RouteDock(route, key, docks_of, join = AIStation.STATION_NEW) {
	local at = route[key];
	local tiles = (typeof at == "string") ? clone docks_of[at] : [BuildDockNear(at, join)];
	if (tiles[0] == -1) return -1;
	docks_of[route.name + "." + key] <- tiles;
	foreach (tile in tiles) LogDock(route.name, key.toupper(), tile);
	return tiles[0];
}

function ShipPace::Follow(route, v, docks, cargo) {
	Log("ship " + route + " " + v + " capacity " + AIVehicle.GetCapacity(v, cargo));
	this.ships.append({route = route, v = v, docks = docks, cargo = cargo, last = -1, since = 0, steps = 0, speed = 0, at = null, at_station = -1, left = null, left_tick = 0, stuck = false,
			still_since = -1, anchored = false});
}

// Sleeps @p ticks while following the ships, so none docks unseen.
function ShipPace::Wait(ticks) {
	for (local k = 0; k < ticks; k++) {
		this.Step();
		this.Sleep(1);
	}
}

function ShipPace::Start() {
	// A loaded game, as for screenshots, keeps its ships running and builds nothing.
	if (this.resumed) {
		while (true) this.Sleep(1000);
	}
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	local engines = {};
	foreach (key, name in HULLS) {
		local engine = EngineNamed(name);
		engines[key] <- engine;
		if (engine == -1) {
			Log("fail engine " + name);
			continue;
		}
		Log("engine " + key + " " + name + " speed " + AIEngine.GetMaxSpeed(engine));
	}

	foreach (cargo, _ in AICargoList()) this.cargos[AICargo.GetCargoLabel(cargo)] <- cargo;
	local built = [];
	local docks_of = {};
	foreach (route in ROUTES) {
		local a = this.RouteDock(route, "a", docks_of);
		local join = ("join" in route) ? AIStation.GetStationID(docks_of[route.join][0]) : AIStation.STATION_NEW;
		local b = this.RouteDock(route, "b", docks_of, join);
		local depot = BuildDepotNear(route.depot);
		if (a == -1 || b == -1 || depot == -1 || engines[route.hull] == -1) continue;
		if ("twin" in route) {
			local end = ("twin_end" in route) ? route.twin_end : "b";
			local twin = BuildDockNear(route.twin, AIStation.GetStationID(end == "a" ? a : b));
			if (twin == -1) continue;
			LogDock(route.name, end.toupper(), twin);
			docks_of[route.name + "." + end].append(twin);
		}
		if ("feed" in route) AIBaseStation.SetName(AIStation.GetStationID(a), route.feed);
		local docks = {};
		docks[AIStation.GetStationID(a)] <- "A";
		docks[AIStation.GetStationID(b)] <- "B";
		Log("route " + route.name + " A " + Where(a) + " B " + Where(b) + " depot " + Where(depot) + " manhattan " + AIMap.DistanceManhattan(a, b));
		built.append({route = route, a = a, b = b, depot = depot, docks = docks});
	}

	// Ships start in rounds SECOND_SHIP_TICKS apart, one a route each round, so they meet at docks in turn.
	for (local round = 0; round < 3; round++) {
		foreach (r in built) {
			if (round >= r.route.count) continue;
			local burst = ("burst" in r.route) ? r.route.burst : 1;
			for (local k = 0; k < burst; k++) {
				local cargo = this.cargos[("cargo" in r.route) ? r.route.cargo : "PASS"];
				local v = AIVehicle.BuildVehicleWithRefit(r.depot, engines[r.route.hull], cargo);
				if (!AIVehicle.IsValidVehicle(v)) {
					Log("fail ship " + r.route.name + " " + AIError.GetLastErrorString());
					continue;
				}
				local orders = ("orders" in r.route) ? r.route.orders : ["none", "none"];
				AIOrder.AppendOrder(v, r.a, ORDER_FLAGS[orders[0]]);
				AIOrder.AppendOrder(v, r.b, ORDER_FLAGS[orders[1]]);
				AIVehicle.StartStopVehicle(v);
				this.Follow(r.route.name, v, r.docks, cargo);
			}
		}
		if (round < 2) this.Wait(SECOND_SHIP_TICKS);
	}
	Log("built");

	while (true) {
		this.Step();
		this.Sleep(1);
	}
}

function ShipPace::Step() {
	local tick = this.GetTick();
	foreach (rec in this.ships) this.Track(rec, tick);
}

function ShipPace::Track(rec, tick) {
	local v = rec.v;
	if (!AIVehicle.IsValidVehicle(v)) return;
	local loc = AIVehicle.GetLocation(v);
	local state = AIVehicle.GetState(v);
	if (loc != rec.last) {
		rec.last = loc;
		rec.since = tick;
		rec.stuck = false;
		rec.steps++;
	} else if (!rec.stuck && tick - rec.since > STUCK_TICKS && state == AIVehicle.VS_RUNNING) {
		Log("stuck " + rec.route + " " + v + " " + Where(loc));
		rec.stuck = true;
	}

	if (state == AIVehicle.VS_AT_STATION) {
		// A docked ship stands on water beside its dock, so the station comes from its order.
		local st = AIStation.GetStationID(AIOrder.GetOrderDestination(v, AIOrder.ORDER_CURRENT));
		if (rec.at == null && (st in rec.docks)) {
			rec.at = rec.docks[st];
			rec.at_station = st;
			if (rec.left != null) Log("trip " + rec.route + " " + v + " " + rec.left + " " + rec.at + " " + (tick - rec.left_tick) + " " + rec.steps + " " + rec.speed);
		}
		return;
	}
	// The speed of the last tick before the ship docks, since docking stops it dead.
	rec.speed = AIVehicle.GetCurrentSpeed(v);
	this.TrackAnchor(rec, tick, state);
	if (rec.at != null) {
		local accepts = AICargoList_StationAccepting(rec.at_station).HasItem(rec.cargo) ? 1 : 0;
		Log("load " + rec.route + " " + v + " " + rec.at + " " + AIVehicle.GetCargoLoad(v, rec.cargo) + " " + tick + " accepts " + accepts);
		rec.left = rec.at;
		rec.left_tick = tick;
		rec.at = null;
		rec.steps = 0;
	}
}

// Logs "anchor <route> <ship> <station> <tick> <where>" once a running ship has stood still ANCHOR_TICKS away from a
// dock, back-dated to the tick it stopped, and "weigh <route> <ship> <station> <tick>" when it moves again.
function ShipPace::TrackAnchor(rec, tick, state) {
	local v = rec.v;
	// A ship waiting to leave its depot stands still on the depot tile.
	local still = state == AIVehicle.VS_RUNNING && rec.speed == 0 && !AIMarine.IsWaterDepotTile(AIVehicle.GetLocation(v));
	if (still && rec.still_since < 0) rec.still_since = tick;
	local st = AIStation.GetStationID(AIOrder.GetOrderDestination(v, AIOrder.ORDER_CURRENT));
	if (still && !rec.anchored && tick - rec.still_since >= ANCHOR_TICKS) {
		rec.anchored = true;
		Log("anchor " + rec.route + " " + v + " " + st + " " + rec.still_since + " " + Where(AIVehicle.GetLocation(v)));
	}
	if (!still) {
		if (rec.anchored) Log("weigh " + rec.route + " " + v + " " + st + " " + tick);
		rec.anchored = false;
		rec.still_since = -1;
	}
}
