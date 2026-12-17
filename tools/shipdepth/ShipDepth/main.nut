// Every line it logs starts with SHIPDEPTH, so run.sh and check.py can grep them out of the debug output.
// Routes run on the ship pace sea map (tools/shippace/sea_map.py) after run.sh carved its depths: a sand bank across
// the open sea, a shoal inlet and a shallow quay. Each logged ship's tiles show which way it sailed.
class ShipDepth extends AIController {
	ships = null;
	fleet = null;
	resumed = false;
	constructor() { this.ships = []; this.fleet = []; }
	function Start();
	function Save() { return {built = true}; }
	function Load(version, data) { this.resumed = true; }
}

const SEARCH = 7;
// Each route's ends, as on the sea map: a dock on the coast slope nearest each target, or a buoy with "buoy".
ROUTES <- [
	// Straight across the sand bank (run.sh): the ferry crosses it, the freighter must sail round its south end.
	{name = "bank_ferry",  hull = "Sunk Rock Ferry",      a = [20, 35],  b = [140, 35], depot = [28, 38]},
	{name = "bank_deep",   hull = "Maspalomas Freighter", a = "bank_ferry.a", b = "bank_ferry.b", depot = [28, 50]},
	// The inlet is shoal all its length, so only the ferry reaches its far dock.
	{name = "shoal_ferry", hull = "Sunk Rock Ferry",      a = [42, 150], b = [60, 20],  depot = [60, 40]},
	{name = "shoal_deep",  hull = "Meteor Freighter",     a = "shoal_ferry.a", b = "shoal_ferry.b", depot = [64, 40]},
	// A buoy on the sand bank, too shallow for the freighter.
	{name = "buoy_deep",   hull = "Meteor Freighter",     a = "shoal_ferry.b", b = [80, 40], buoy = true, depot = [56, 40]},
	// A full load at a 5 m quay: the load cap leaves it part full, light enough to sail out.
	{name = "load_deep",   hull = "Meteor Freighter",     a = [140, 100], b = "shoal_ferry.b", depot = [100, 60], full = true, feed = "DepthQuay", drop = true},
	// A 9 m quay behind 7 m water (run.sh): capped to sail out part full, then with a fixed depot next, then refitted to steel.
	{name = "cap_deep",    hull = "Marstein Freighter",   a = [140, 70],  b = "shoal_ferry.b", depot = [104, 66], full = true, feed = "CapQuay", drop = true, cargo = "WOOD"},
	{name = "cap_depot",   hull = "Marstein Freighter",   a = "cap_deep.a", b = "depot", depot = [104, 72], full = true, cargo = "WOOD"},
	{name = "cap_refit",   hull = "Marstein Freighter",   a = "cap_deep.a", b = "shoal_ferry.b", depot = [104, 78], full = true, drop = true, cargo = "WOOD", refit = "STEL", refit_at = "cap_depot.depot"},
	// A condition after the quay that always jumps past a stop up the shoal inlet, so the cap follows the jump.
	{name = "cap_cond",    hull = "Marstein Freighter",   a = "cap_deep.a", b = "shoal_ferry.b", depot = [104, 84], full = true, drop = true, cargo = "WOOD", cond_via = "shoal_ferry.a"},
	// A 20 m quay on the south coast: a stop on the west coast that unloads nothing is one more leg, so the 9 m quay
	// after it caps the load. Then a buoy in a 6 m pocket before an open stop, and an order to the 9 m quay put in
	// while the ship loads, which works its cap out again.
	{name = "cap_pass",    hull = "Marstein Freighter",   a = [120, 120], b = "cap_deep.a", depot = [110, 116], full = true, feed = "DeepQuay", drop = true, cargo = "WOOD", via = [20, 100]},
	{name = "cap_buoy",    hull = "Marstein Freighter",   a = "cap_pass.a", b = "bank_ferry.a", depot = [116, 116], full = true, drop = true, cargo = "WOOD", via = [106, 106], via_buoy = true},
	{name = "cap_edit",    hull = "Marstein Freighter",   a = "cap_pass.a", b = "bank_ferry.a", depot = [122, 116], full = true, drop = true, cargo = "WOOD", edit_to = "cap_deep.a"},
	// A milk run: a full load at a quay on 20 m water, more at a west coast stop that does not take wood, then the 9 m
	// quay. The stop on the way keeps the wood aboard, so the 9 m quay's ring caps the load at the first quay.
	{name = "cap_milk",    hull = "Marstein Freighter",   a = [70, 120],  b = "cap_deep.a", depot = [70, 114], full = true, feed = "MilkQuay", drop = true, cargo = "WOOD", via = [20, 80], via_load = true, via_feed = "MilkStop"},
	// Nearly or quite full and uncapped at a quay on 20 m water when the 9 m quay is put in as its next stop: it gives
	// the wood past the new cap back to the quay.
	{name = "cap_over",    hull = "Marstein Freighter",   a = [95, 120],  b = "bank_ferry.a", depot = [95, 114], full = true, feed = "OverQuay", drop = true, cargo = "WOOD", edit_to = "cap_deep.a", edit_at = 90},
	// Full and uncapped at a west coast stop that unloads nothing when the 9 m quay is put in after it: it leaves the wood
	// it brought past the new cap there as a transfer.
	{name = "cap_kept",    hull = "Marstein Freighter",   a = [82, 120],  b = "bank_ferry.a", depot = [82, 114], full = true, feed = "KeptQuay", drop = true, cargo = "WOOD", via = [20, 60], via_feed = "KeptStop", edit_to = "cap_deep.a", edit_at = 90, edit_via = true},
	// Its next stop lies up the shoal inlet, out of reach even empty, so it stays lost uncapped.
	{name = "lost_deep",   hull = "Meteor Freighter",     a = "shoal_ferry.b", b = "shoal_ferry.a", depot = [68, 40]},
];
// A lock from the 20 m sea up to a 4 m canal on the terrace (depth_map.py), a buoy on the canal: the ferry sails up, the freighter cannot.
LOCK <- {at = [141, 47], canal = 5, buoy = 3};
LOCK_ROUTES <- [
	{name = "lock_ferry", hull = "Sunk Rock Ferry",  a = "bank_ferry.a",  depot = [28, 44]},
	{name = "lock_deep",  hull = "Meteor Freighter", a = "shoal_ferry.b", depot = [72, 40]},
];
// A depot on a canal up on the plateau, too shallow for the freighter built in it.
CANAL <- {from = [160, 30], to = [161, 36], depot = [160, 32], hull = "Meteor Freighter"};

// The barges scene (barges.sh): each river barge loads full at a quay on 20 m sea and sails to a dock up the 3.5 m
// inlet. The Europa barge fits loaded, the others leave capped part full. Each first tries a refit to every cargo.
BARGE_ROUTES <- [
	{name = "barge_europa", hull = "Heilbronn Europa Barge",     a = [30, 121], b = [39, 138], depot = [30, 114], full = true, feed = "BargeQuay", drop = true, cargo = "WOOD", refits = true},
	{name = "barge_big",    hull = "Duisburg Large Motor Barge", a = "barge_europa.a", b = "barge_europa.b", depot = [26, 114], full = true, drop = true, cargo = "WOOD", refits = true},
	{name = "barge_tank",   hull = "Pernis Tank Barge",          a = "barge_europa.a", b = "barge_europa.b", depot = [22, 114], full = true, drop = true, cargo = "OIL_", refits = true},
	{name = "barge_box",    hull = "Nijmegen Container Barge",   a = "barge_europa.a", b = "barge_europa.b", depot = [34, 110], full = true, drop = true, cargo = "GOOD", refits = true},
];

// The convoys scene (convoys.sh): month 1 builds a mouth station on the sea's south shore, a 2-tile quay and two
// 3-tile quays, and a 3-tile quay up the 4.5 m inlet. Each convoy loads full at the mouth and leaves its load at the
// inland quay. convoy_depot is sent to its depot loaded and sold once a hold is refitted there. convoy_swap is
// autoreplaced by the 4-lighter at its first depot visit. The test set gives the hovercraft 3 holds and the Europa
// barge a 1-hold badge, which builds one hold.
CONVOY_MOUTH <- [55, 120];
CONVOY_INLAND <- [39, 140];
CONVOY_2 <- "Ruhrort Push Convoy, 2 Lighters";
CONVOY_4 <- "Ruhrort Push Convoy, 4 Lighters";
CONVOY_ROUTES <- [
	{name = "convoy_2",     hull = CONVOY_2, depot = [56, 114], cargo = "COAL", full = true},
	{name = "convoy_4",     hull = CONVOY_4, depot = [62, 114], cargo = "IORE", full = true},
	{name = "convoy_depot", hull = CONVOY_2, depot = [68, 114], cargo = "COAL", full = true, depot_loaded = true},
	{name = "convoy_swap",  hull = CONVOY_2, depot = [74, 114], cargo = "COAL", swap = true},
	{name = "hovercraft",   hull = "Pegwell Super 4 Hovercraft", depot = [80, 114]},
	{name = "europa_one",   hull = "Heilbronn Europa Barge", depot = [86, 114], cargo = "COAL"},
];
// The dredge scene's extra route (run.sh dredge): a freighter waits for a full load at a north shore quay inside a
// 7 m ring, capped, until month 3 digs the ring under it (dredge_steps.sh).
DIG_ROUTES <- [
	{name = "cap_dig", hull = "Marstein Freighter", a = [110, 19], b = "bank_ferry.a", depot = [110, 30], full = true, feed = "DigQuay", drop = true, cargo = "WOOD"},
];

const FLEET = 20;
const FLEET_DELAY = 2500;

function Log(message) { AILog.Info("SHIPDEPTH " + message); }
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

function TilesNear(at) {
	local target = T(at[0], at[1]);
	local list = AITileList();
	list.AddRectangle(T(at[0] - SEARCH, at[1] - SEARCH), T(at[0] + SEARCH, at[1] + SEARCH));
	list.Valuate(AITile.GetDistanceManhattanToTile, target);
	list.Sort(AIList.SORT_BY_VALUE, AIList.SORT_ASCENDING);
	return list;
}

function BuildDockNear(at) {
	foreach (tile, _ in TilesNear(at)) {
		if (!IsInclined(tile)) continue;
		if (AIMarine.BuildDock(tile, AIStation.STATION_NEW)) return tile;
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

function BuildBuoyAt(at) {
	local tile = T(at[0], at[1]);
	if (AIMarine.BuildBuoy(tile)) return tile;
	Log("fail buoy " + Where(tile) + " " + AIError.GetLastErrorString());
	return -1;
}

function End(route, key, ends) {
	local at = route[key];
	if (typeof at == "string" && at == "depot") return 0;
	if (typeof at == "string") return ends[at];
	if ("buoy" in route && key == "b") return BuildBuoyAt(at);
	return BuildDockNear(at);
}

function CargoLabelled(label) {
	foreach (cargo, _ in AICargoList()) {
		if (AICargo.GetCargoLabel(cargo) == label) return cargo;
	}
	return -1;
}

// The step up a sea slope at @p tile, toward the higher side.
function UpStep(tile) {
	local up = 0;
	foreach (step in [T(1, 0), T(-1, 0), T(0, 1), T(0, -1)]) {
		if (AITile.GetMaxHeight(tile + step) > AITile.GetMaxHeight(tile - step)) up = step;
	}
	return up;
}

// Builds the lock on a sea slope near LOCK.at, a canal on from its upper end and a buoy on the canal. The scene's one
// town may stand on the terrace, so the lock goes where the canal's tiles are free, and anything left is demolished.
// Returns the buoy.
function BuildLockCanal() {
	local free = -1;
	local any = -1;
	foreach (tile, _ in TilesNear(LOCK.at)) {
		if (!IsInclined(tile)) continue;
		local up = UpStep(tile);
		if (up == 0) continue;
		if (any == -1) any = tile;
		local clear = true;
		for (local i = 1; i < 2 + LOCK.canal; i++) clear = clear && AITile.IsBuildable(tile + up * i);
		if (clear) {
			free = tile;
			break;
		}
	}
	local tile = free != -1 ? free : any;
	if (tile == -1 || !AIMarine.BuildLock(tile)) {
		Log("fail lock near " + LOCK.at[0] + "," + LOCK.at[1] + " " + AIError.GetLastErrorString());
		return -1;
	}
	local up = UpStep(tile);
	for (local i = 2; i < 2 + LOCK.canal; i++) {
		local at = tile + up * i;
		if (!AITile.IsBuildable(at)) AITile.DemolishTile(at);
		if (!AIMarine.BuildCanal(at)) Log("fail canal " + Where(at) + " " + AIError.GetLastErrorString());
	}
	local buoy = tile + up * (1 + LOCK.buoy);
	if (!AIMarine.BuildBuoy(buoy)) {
		Log("fail buoy " + Where(buoy) + " " + AIError.GetLastErrorString());
		return -1;
	}
	Log("route lock " + Where(tile) + " buoy " + Where(buoy));
	return buoy;
}

function ShipDepth::Ship(name, depot, hull, a, b, full, route = null) {
	local engine = EngineNamed(hull);
	if (engine == -1) {
		Log("fail engine " + hull);
		return;
	}
	local v = AIVehicle.BuildVehicle(depot, engine);
	if (!AIVehicle.IsValidVehicle(v)) {
		Log("fail ship " + name + " " + AIError.GetLastErrorString());
		return;
	}
	local cargo = AIEngine.GetCargoType(engine);
	if (route != null && "refits" in route) {
		foreach (each, _ in AICargoList()) {
			if (!AIEngine.CanRefitCargo(engine, each)) continue;
			local refitted = AIVehicle.RefitVehicle(v, each);
			Log("refit " + name + " " + AICargo.GetCargoLabel(each) + " " + (refitted ? AIVehicle.GetCapacity(v, each) : "fail " + AIError.GetLastErrorString()));
		}
	}
	if (route != null && "cargo" in route) {
		cargo = CargoLabelled(route.cargo);
		if (!AIVehicle.RefitVehicle(v, cargo)) Log("fail refit " + name + " " + AIError.GetLastErrorString());
	}
	AIOrder.AppendOrder(v, a, full ? AIOrder.OF_FULL_LOAD_ANY : AIOrder.OF_NONE);
	local cond = route != null && "cond_via" in route;
	if (cond) {
		// Load at least 0% always holds, so order 1 jumps to B at order 3 and the ship never sails for order 2.
		if (!AIOrder.AppendConditionalOrder(v, 0)) Log("fail condition " + name + " " + AIError.GetLastErrorString());
		AIOrder.SetOrderCondition(v, 1, AIOrder.OC_LOAD_PERCENTAGE);
		AIOrder.SetOrderCompareFunction(v, 1, AIOrder.CF_MORE_EQUALS);
		AIOrder.SetOrderCompareValue(v, 1, 0);
		AIOrder.AppendOrder(v, route.cond_via, AIOrder.OF_NONE);
	}
	if (route != null && "via" in route) {
		local flags = "via_buoy" in route || "via_load" in route ? AIOrder.OF_NONE : AIOrder.OF_NO_UNLOAD;
		if (!AIOrder.AppendOrder(v, route.via, flags)) Log("fail via " + name + " " + AIError.GetLastErrorString());
	}
	local drop = route != null && "drop" in route;
	AIOrder.AppendOrder(v, b, drop ? AIOrder.OF_TRANSFER | AIOrder.OF_NO_LOAD : AIOrder.OF_NONE);
	if (cond && !AIOrder.SetOrderJumpTo(v, 1, 3)) Log("fail jump " + name + " " + AIError.GetLastErrorString());
	if (route != null && "refit" in route) {
		// Our ships have no autorefit, which a refit at the stop needs, so it refits at another depot on the way in.
		if (!AIOrder.InsertOrder(v, 0, route.refit_at, AIOrder.OF_NONE)) Log("fail depot order " + name + " " + Where(route.refit_at) + " " + AIError.GetLastErrorString());
		if (!AIOrder.SetOrderRefit(v, 0, CargoLabelled(route.refit))) Log("fail refit order " + name + " " + AIError.GetLastErrorString());
		// An order put in front of the current one moves the current one on, so the ship would sail to A first.
		AIOrder.SkipToOrder(v, 0);
	}
	AIVehicle.StartStopVehicle(v);
	Log("ship " + name + " " + v + " unit " + AIVehicle.GetUnitNumber(v) + " " + hull + " cargo " + AICargo.GetCargoLabel(cargo));
	local edit_to = route != null && "edit_to" in route ? route.edit_to : -1;
	local edit_at = route != null && "edit_at" in route ? route.edit_at : 0;
	// With edit_via the edit waits for the stop on the way, whose waiting wood it then watches.
	local quay = route != null && "edit_via" in route ? AIStation.GetStationID(route.via) : AIStation.GetStationID(a);
	local edit_via = route != null && "edit_via" in route ? quay : -1;
	this.ships.append({name = name, v = v, last = -1, steps = 0, load = -1, edit_to = edit_to, edit_at = edit_at,
		edit_via = edit_via, quay = quay, cargo = cargo, left = false});
	if (name == "bank_ferry" || name == "bank_deep") this.fleet.append({depot = depot, v = v});
}

// Untracked copies on the open sea routes, so peeps_shipdepth path times many ships. They start late, so the tracked
// ships reach the east dock before the copies queue there.
function ShipDepth::Fleet() {
	foreach (rec in this.fleet) {
		for (local i = 0; i < FLEET; i++) {
			local copy = AIVehicle.CloneVehicle(rec.depot, rec.v, true);
			if (AIVehicle.IsValidVehicle(copy)) AIVehicle.StartStopVehicle(copy);
		}
	}
	this.fleet = [];
}

function ShipDepth::Start() {
	if (this.resumed) {
		while (true) this.Sleep(1000);
	}
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	local scene = AIController.GetSetting("scene");
	if (scene == 2) return this.Convoys();
	local barges = scene == 1;
	local routes = barges ? BARGE_ROUTES : ROUTES;
	if (scene == 3) routes.extend(DIG_ROUTES);
	local ends = {};
	foreach (route in routes) {
		local a = End(route, "a", ends);
		local b = End(route, "b", ends);
		ends[route.name + ".a"] <- a;
		ends[route.name + ".b"] <- b;
		local depot = BuildDepotNear(route.depot);
		ends[route.name + ".depot"] <- depot;
		if (typeof route.b == "string" && route.b == "depot") b = depot;
		if ("refit_at" in route) route.refit_at = ends[route.refit_at];
		if ("cond_via" in route) route.cond_via = ends[route.cond_via];
		if ("edit_to" in route) route.edit_to = ends[route.edit_to];
		if ("via" in route) route.via = "via_buoy" in route ? BuildBuoyAt(route.via) : BuildDockNear(route.via);
		if ("via_feed" in route && route.via != -1) AIBaseStation.SetName(AIStation.GetStationID(route.via), route.via_feed);
		if (a == -1 || b == -1 || depot == -1) continue;
		if ("feed" in route) AIBaseStation.SetName(AIStation.GetStationID(a), route.feed);
		Log("route " + route.name + " A " + Where(a) + " B " + Where(b) + " depot " + Where(depot));
		this.Ship(route.name, depot, route.hull, a, b, "full" in route, route);
	}
	if (barges) {
		Log("built");
		while (true) {
			foreach (rec in this.ships) this.Track(rec);
			this.Sleep(1);
		}
	}
	local buoy = BuildLockCanal();
	foreach (route in LOCK_ROUTES) {
		local depot = BuildDepotNear(route.depot);
		if (buoy == -1 || depot == -1) continue;
		Log("route " + route.name + " A " + Where(ends[route.a]) + " B " + Where(buoy) + " depot " + Where(depot));
		this.Ship(route.name, depot, route.hull, ends[route.a], buoy, false);
	}
	for (local y = CANAL.from[1]; y <= CANAL.to[1]; y++) {
		for (local x = CANAL.from[0]; x <= CANAL.to[0]; x++) {
			if (!AIMarine.BuildCanal(T(x, y))) Log("fail canal " + x + "," + y + " " + AIError.GetLastErrorString());
		}
	}
	local canal_depot = T(CANAL.depot[0], CANAL.depot[1]);
	if (AIMarine.BuildWaterDepot(canal_depot, canal_depot + T(1, 0))) {
		Log("route canal depot " + Where(canal_depot));
		this.Ship("canal_deep", canal_depot, CANAL.hull, ends["bank_ferry.a"], ends["bank_ferry.b"], false);
	} else {
		Log("fail canal depot " + AIError.GetLastErrorString());
	}
	// The bank's outline, so the screenshot shows what the deep ship sails round.
	for (local y = 18; y <= 60; y += 6) {
		AISign.BuildSign(T(76, y), "bank 4 m");
		AISign.BuildSign(T(84, y), "bank 4 m");
	}
	Log("built");
	local fleet_tick = AIController.GetTick() + FLEET_DELAY;
	while (true) {
		if (this.fleet.len() > 0 && AIController.GetTick() >= fleet_tick) this.Fleet();
		foreach (rec in this.ships) this.Track(rec);
		this.Sleep(1);
	}
}

// Logs "at <route> <ship> <x,y>" each time a ship enters a new tile, so check.py can tell which way it sailed.
function ShipDepth::Track(rec) {
	if (!AIVehicle.IsValidVehicle(rec.v)) return;
	local load = 0;
	local capacity = 0;
	local label = "";
	foreach (cargo, _ in AICargoList()) {
		load += AIVehicle.GetCargoLoad(rec.v, cargo);
		local part = AIVehicle.GetCapacity(rec.v, cargo);
		capacity += part;
		if (part > 0) label = AICargo.GetCargoLabel(cargo);
	}
	if (load != rec.load) {
		rec.load = load;
		Log("load " + rec.name + " " + rec.v + " " + load + "/" + capacity + " " + label);
	}
	// Once it has some cargo aboard at A, or edit_at percent, uncapped, its next stop moves to a quay behind shallower water.
	local at_station = AIVehicle.GetState(rec.v) == AIVehicle.VS_AT_STATION;
	// A ship docks beside its station, so the current order tells which stop it is at.
	local stop = AIStation.GetStationID(AIOrder.GetOrderDestination(rec.v, AIOrder.ORDER_CURRENT));
	local at_edit = at_station && (rec.edit_via == -1 || stop == rec.edit_via);
	if (rec.edit_to != -1 && load > 0 && load * 100 >= capacity * rec.edit_at && at_edit) {
		// Read before the edit, since the ship may leave the excess within the same tick.
		local waiting = AIStation.GetCargoWaiting(rec.quay, rec.cargo);
		if (!AIOrder.InsertOrder(rec.v, rec.edit_via == -1 ? 1 : 2, rec.edit_to, AIOrder.OF_TRANSFER | AIOrder.OF_NO_LOAD)) Log("fail edit " + rec.name + " " + AIError.GetLastErrorString());
		Log("edit " + rec.name + " " + rec.v + " next stop " + Where(rec.edit_to) + " with " + load + " aboard");
		// Wood past the new cap waits at the stop before the ship leaves.
		if (rec.edit_at > 0) {
			Log("over " + rec.name + " " + rec.v + " load " + load + " waiting " + waiting);
			rec.left = true;
		}
		rec.edit_to = -1;
	}
	if (rec.left && !at_station) {
		Log("left " + rec.name + " " + rec.v + " load " + load + " waiting " + AIStation.GetCargoWaiting(rec.quay, rec.cargo));
		rec.left = false;
	}
	local loc = AIVehicle.GetLocation(rec.v);
	if (loc == rec.last) return;
	rec.last = loc;
	Log("at " + rec.name + " " + rec.v + " " + Where(loc));
	// A trail of signs along the deep ship's first crossing, for the screenshot.
	rec.steps++;
	if (rec.name == "bank_deep" && rec.steps <= 240 && rec.steps % 6 == 0) AISign.BuildSign(loc, "deep");
}

function StationAt(at) {
	local tile = T(at[0], at[1]);
	return AIStation.IsValidStation(AIStation.GetStationID(tile)) ? tile : -1;
}

function ShipDepth::Convoys() {
	local built = [];
	foreach (route in CONVOY_ROUTES) {
		local depot = BuildDepotNear(route.depot);
		local engine = EngineNamed(route.hull);
		if (depot == -1 || engine == -1) {
			Log("fail engine or depot " + route.name);
			continue;
		}
		local v = AIVehicle.BuildVehicle(depot, engine);
		if (!AIVehicle.IsValidVehicle(v)) {
			Log("fail ship " + route.name + " " + AIError.GetLastErrorString());
			continue;
		}
		local cargo = AIEngine.GetCargoType(engine);
		if ("cargo" in route) {
			cargo = CargoLabelled(route.cargo);
			if (!AIVehicle.RefitVehicle(v, cargo)) Log("fail refit " + route.name + " " + AIError.GetLastErrorString());
		}
		Log("ship " + route.name + " " + v + " " + route.hull + " capacity " + AIVehicle.GetCapacity(v, cargo) + " " + AICargo.GetCargoLabel(cargo));
		built.append({route = route, v = v, depot = depot, cargo = cargo});
	}
	// Month 1 builds the quays and refits convoy_2's second hold to grain.
	local mouth = -1;
	local inland = -1;
	local grain = CargoLabelled("GRAI");
	while (mouth == -1 || inland == -1 || AIVehicle.GetCapacity(built[0].v, grain) == 0) {
		this.Sleep(10);
		mouth = StationAt(CONVOY_MOUTH);
		inland = StationAt(CONVOY_INLAND);
	}
	Log("quays mouth " + Where(mouth) + " inland " + Where(inland) + " convoy_2 grain " + AIVehicle.GetCapacity(built[0].v, grain));
	local group = AIGroup.CreateGroup(AIVehicle.VT_WATER, AIGroup.GROUP_INVALID);
	foreach (rec in built) {
		local route = rec.route;
		if ("swap" in route) {
			AIGroup.MoveVehicle(group, rec.v);
			if (!AIGroup.SetAutoReplace(group, EngineNamed(CONVOY_2), EngineNamed(CONVOY_4))) Log("fail autoreplace " + AIError.GetLastErrorString());
		}
		AIOrder.AppendOrder(rec.v, mouth, "full" in route ? AIOrder.OF_FULL_LOAD_ANY : AIOrder.OF_NONE);
		AIOrder.AppendOrder(rec.v, inland, AIOrder.OF_TRANSFER | AIOrder.OF_NO_LOAD);
		AIVehicle.StartStopVehicle(rec.v);
		if ("swap" in route && !AIVehicle.SendVehicleToDepot(rec.v)) Log("fail swap depot " + AIError.GetLastErrorString());
		this.ships.append({name = route.name, v = rec.v, last = -1, steps = 0, load = -1, edit_to = -1, edit_at = 0, edit_via = -1,
			quay = -1, cargo = rec.cargo, left = false, depot_loaded = "depot_loaded" in route, state = 0, group = "swap" in route ? group : -1});
	}
	Log("built");
	local sand = CargoLabelled("SAND");
	while (true) {
		foreach (rec in this.ships) {
			this.Track(rec);
			if (rec.group != -1) {
				foreach (v, _ in AIVehicleList_Group(rec.group)) {
					if (v == rec.v) continue;
					Log("swap " + rec.v + " now " + v + " " + AIEngine.GetName(AIVehicle.GetEngineType(v)) + " capacity " + AIVehicle.GetCapacity(v, rec.cargo));
					rec.v = v;
				}
			}
			if (!rec.depot_loaded || !AIVehicle.IsValidVehicle(rec.v)) continue;
			local capacity = AIVehicle.GetCapacity(rec.v, rec.cargo);
			if (rec.state == 0 && capacity > 0 && rec.load == capacity && AIVehicle.GetState(rec.v) == AIVehicle.VS_RUNNING) {
				if (AIVehicle.SendVehicleToDepot(rec.v)) {
					Log("depot " + rec.name + " " + rec.v + " sent with " + rec.load);
					rec.state = 1;
				}
			} else if (rec.state == 1 && AIVehicle.IsStoppedInDepot(rec.v)) {
				Log("depot " + rec.name + " " + rec.v + " stopped with " + rec.load);
				rec.state = 2;
			} else if (rec.state == 2 && AIVehicle.GetCapacity(rec.v, sand) > 0) {
				Log("depot " + rec.name + " " + rec.v + " refitted with " + AIVehicle.GetCargoLoad(rec.v, rec.cargo) + " " + AICargo.GetCargoLabel(rec.cargo) + " and " + AIVehicle.GetCapacity(rec.v, sand) + " SAND room");
				Log("sold " + rec.name + " " + rec.v + " " + AIVehicle.SellVehicle(rec.v));
				rec.state = 3;
			}
		}
		this.Sleep(1);
	}
}
