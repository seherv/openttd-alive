// Every line it logs starts with LAYBY, so run.sh and check.py can grep them out of the debug output.
// Each scenario gets a row of the map: a straight two-way road 40 tiles long with a terminal stop of each kind at both
// ends and a lay-by stop in the middle. Some vehicles load in the lay-by with a full load order, which this script ends
// after a set number of ticks. Through traffic runs between the terminals past it. Each tick it follows every vehicle,
// logs trips between terminals, how long a vehicle took to leave the lay-by once its loading ended, turns and stuck
// vehicles, and loading again in place for a next order at the same stop.
class LayByTest extends AIController {
	vehicles = null;   // records of the vehicles followed
	constructor() { this.vehicles = []; }
	function Start();
}

const X0 = 10;
const Y0 = 14;
const ROW = 12;
const MIDDLE = 20;
const STUCK_TICKS = 2000;

function Log(message) { AILog.Info("LAYBY " + message); }
function T(x, y) { return AIMap.GetTileIndex(x, y); }
function Where(tile) { return AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile); }

function Check(ok, what) {
	if (!ok) Log("fail " + what + " " + AIError.GetLastErrorString());
	return ok;
}

function PassengerCargo() {
	foreach (cargo, _ in AICargoList()) if (AICargo.HasCargoClass(cargo, AICargo.CC_PASSENGERS)) return cargo;
	return -1;
}

// The fastest buildable road engine of a kind: a bus, an articulated truck (a semi) or a plain truck.
function PickEngine(kind) {
	local pass = PassengerCargo();
	local best = -1;
	foreach (engine, _ in AIEngineList(AIVehicle.VT_ROAD)) {
		if (!AIEngine.IsBuildable(engine) || AIEngine.GetRoadType(engine) != AIRoad.ROADTYPE_ROAD) continue;
		local bus = AIEngine.GetCargoType(engine) == pass;
		local artic = AIEngine.IsArticulated(engine);
		if (kind == "bus" && (!bus || artic)) continue;
		if (kind == "semi" && (bus || !artic)) continue;
		if (kind == "truck" && (bus || artic)) continue;
		if (best == -1 || AIEngine.GetMaxSpeed(engine) > AIEngine.GetMaxSpeed(best)) best = engine;
	}
	return best;
}

class Scenario {
	name = null;
	y0 = 0;
	marks = null;      // name to tile
	stations = null;   // station ID to name
	layby = null;      // the lay-by's tiles
	depot = -1;
	constructor(name, y0) { this.name = name; this.y0 = y0; this.marks = {}; this.stations = {}; this.layby = []; }
	function At(dx, dy) { return T(X0 + dx, this.y0 + dy); }
	function NameOf(tile) {
		foreach (name, mark in this.marks) if (mark == tile) return name;
		return Where(tile);
	}
}

function Stop(s, name, dx, dy, kind, station, axis_x) {
	local tile = s.At(dx, dy);
	local front = axis_x ? tile + 1 : s.At(dx, dy + 1);
	local type = kind == "bus" ? AIRoad.ROADVEHTYPE_BUS : AIRoad.ROADVEHTYPE_TRUCK;
	if (!Check(AIRoad.BuildDriveThroughRoadStation(tile, front, type, station), s.name + " stop " + name)) return -1;
	local id = AIStation.GetStationID(tile);
	s.marks[name] <- tile;
	s.stations[id] <- name;
	return id;
}

// The row's road with a bus and a truck terminal at each end, the lay-by of @p tiles tiles of @p kind in the middle and
// a depot south of the road.
function BuildRow(s, kind, tiles) {
	AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	if (!AITile.LevelTiles(s.At(-2, -9), s.At(43, 3)) && AIError.GetLastError() != AITile.ERR_AREA_ALREADY_FLAT) Check(false, s.name + " level");
	Check(AIRoad.BuildRoad(s.At(0, 0), s.At(40, 0)), s.name + " road");
	Stop(s, "Wbus", 1, 0, "bus", AIStation.STATION_NEW, true);
	Stop(s, "Wtruck", 2, 0, "truck", AIStation.STATION_NEW, true);
	Stop(s, "Etruck", 38, 0, "truck", AIStation.STATION_NEW, true);
	Stop(s, "Ebus", 39, 0, "bus", AIStation.STATION_NEW, true);
	local station = AIStation.STATION_NEW;
	for (local k = 0; k < tiles; k++) {
		station = Stop(s, k == 0 ? "L" : "L" + k, MIDDLE + k, 0, kind, station, true);
		s.layby.append(s.At(MIDDLE + k, 0));
	}
	Log("scene " + s.name + " " + Where(s.At(MIDDLE, 0)) + " axis x tiles " + tiles + " station " + station + " kind " + kind);
	local depot = s.At(10, 1);
	if (Check(AIRoad.BuildRoadDepot(depot, s.At(10, 0)), s.name + " depot")) {
		Check(AIRoad.BuildRoad(s.At(10, 0), depot), s.name + " depot road");
		s.depot = depot;
	}
}

// A road north from the row at @p dx, ending in a truck terminal, so the row's road meets it in a T junction.
function SideRoad(s, dx) {
	Check(AIRoad.BuildRoad(s.At(dx, 0), s.At(dx, -8)), s.name + " side road");
	Stop(s, "Ntruck", dx, -7, "truck", AIStation.STATION_NEW, false);
	Log("junction " + s.name + " " + Where(s.At(dx, 0)));
}

function LayByTest::Follow(s, v, role, dwell) {
	this.vehicles.append({scenario = s, v = v, role = role, dwell = dwell, last = -1, prev = -1, since = 0, at = null,
		at_since = 0, at_order = -1, left = null, left_tick = 0, stuck = false, skipped = -1, order = -1});
}

// @p count vehicles of @p engine from the row's depot, each with the orders named, a full load at the lay-by stops named
// L and a plain stop there at those named L-.
function LayByTest::Vehicles(s, engine, count, orders, role, dwell) {
	for (local k = 0; k < count; k++) {
		local v = AIVehicle.BuildVehicle(s.depot, engine);
		if (!Check(AIVehicle.IsValidVehicle(v), s.name + " vehicle")) return;
		foreach (name in orders) {
			local flags = AIOrder.OF_NON_STOP_INTERMEDIATE | (name == "L" ? AIOrder.OF_FULL_LOAD_ANY : 0);
			AIOrder.AppendOrder(v, s.marks[name == "L-" ? "L" : name], flags);
		}
		AIVehicle.StartStopVehicle(v);
		this.Follow(s, v, role, dwell);
		Log("vehicle " + s.name + " " + v + " " + role + " " + AIEngine.GetName(engine) + " length " + AIVehicle.GetLength(v));
		this.Wait(40);
	}
}

// Sleeps @p ticks while following the vehicles, so loaders leave on time while more start.
function LayByTest::Wait(ticks) {
	for (local k = 0; k < ticks; k++) {
		local tick = this.GetTick();
		foreach (rec in this.vehicles) this.Track(rec, tick);
		this.Sleep(1);
	}
}

function LayByTest::Start() {
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	local bus = PickEngine("bus");
	local semi = PickEngine("semi");
	local truck = PickEngine("truck");
	foreach (name, e in {bus = bus, semi = semi, truck = truck}) Log("engine " + name + " " + (e == -1 ? "none" : AIEngine.GetName(e)));
	foreach (town, _ in AITownList()) Log("town " + AITown.GetName(town) + " at " + Where(AITown.GetLocation(town)));
	if (bus == -1 || semi == -1 || truck == -1) return;

	local names = ["free", "pass1", "callers2", "full1", "semi1", "semi2", "light", "turn", "both", "again"];
	local rows = {};
	foreach (r, name in names) rows[name] <- Scenario(name, Y0 + r * ROW);

	BuildRow(rows.free, "bus", 1);
	BuildRow(rows.pass1, "bus", 1);
	BuildRow(rows.callers2, "bus", 2);
	BuildRow(rows.full1, "bus", 1);
	BuildRow(rows.semi1, "truck", 1);
	BuildRow(rows.semi2, "truck", 2);
	BuildRow(rows.light, "bus", 1);
	SideRoad(rows.light, MIDDLE + 1);
	BuildRow(rows.turn, "bus", 1);
	BuildRow(rows.both, "bus", 1);
	BuildRow(rows.again, "bus", 1);
	Log("built");

	// Loaders first, so they stand in their lay-bys when the through traffic comes.
	this.Vehicles(rows.pass1, bus, 1, ["L", "Ebus"], "dwell", 600);
	this.Vehicles(rows.callers2, bus, 4, ["L", "Ebus"], "dwell", 250);
	this.Vehicles(rows.full1, bus, 3, ["L", "Ebus"], "dwell", 300);
	this.Vehicles(rows.semi1, semi, 1, ["L", "Etruck"], "dwell", 400);
	this.Vehicles(rows.semi2, semi, 3, ["L", "Etruck"], "dwell", 300);
	this.Vehicles(rows.light, bus, 2, ["L", "Ebus"], "dwell", 300);
	// One bus, since two coaches in a 1-tile lay-by bunch and the second loads in the lane, which full1 covers.
	this.Vehicles(rows.turn, bus, 1, ["Wbus", "L"], "dwell", 200);
	this.Vehicles(rows.both, bus, 2, ["Wbus", "L", "Ebus", "L"], "dwell", 250);
	this.Vehicles(rows.again, bus, 2, ["Wbus", "L-", "L-", "Ebus"], "through", 0);

	foreach (name in ["free", "pass1", "callers2", "full1", "turn", "both", "again"]) this.Vehicles(rows[name], truck, 4, ["Wtruck", "Etruck"], "through", 0);
	foreach (name in ["semi1", "semi2"]) this.Vehicles(rows[name], bus, 3, ["Wbus", "Ebus"], "through", 0);
	this.Vehicles(rows.light, truck, 2, ["Wtruck", "Etruck"], "through", 0);
	this.Vehicles(rows.light, truck, 3, ["Wtruck", "Ntruck"], "through", 0);
	Log("started");

	while (true) this.Wait(1000);
}

function InLayBy(s, tile) {
	foreach (t in s.layby) if (t == tile) return true;
	return false;
}

function LayByTest::Track(rec, tick) {
	local s = rec.scenario;
	local v = rec.v;
	if (!AIVehicle.IsValidVehicle(v)) return;
	local loc = AIVehicle.GetLocation(v);
	local state = AIVehicle.GetState(v);
	local order = AIOrder.ResolveOrderPosition(v, AIOrder.ORDER_CURRENT);
	// Each build command costs ticks in which the AI does not look, so a short stop can pass unseen: its order moves on.
	// The trip to it, the one from it and a turn there go unlogged. A waypoint's order moves on with no stop anyway.
	if (order != rec.order && rec.at == null && rec.order >= 0 && AIOrder.IsGotoStationOrder(v, rec.order)) {
		rec.left = null;
		rec.prev = -1;
	}
	rec.order = order;
	if (loc != rec.last) {
		if (loc == rec.prev && state != AIVehicle.VS_IN_DEPOT) Log("rev " + s.name + " " + v + " " + s.NameOf(rec.last));
		rec.prev = rec.last;
		rec.last = loc;
		rec.since = tick;
		rec.stuck = false;
	} else if (!rec.stuck && tick - rec.since > STUCK_TICKS && state == AIVehicle.VS_RUNNING) {
		Log("stuck " + s.name + " " + v + " " + s.NameOf(loc));
		rec.stuck = true;
	}

	if (state == AIVehicle.VS_AT_STATION) {
		local st = AIStation.GetStationID(loc);
		if (rec.at != null && order != rec.at_order) {
			Log("reload " + s.name + " " + v + " " + rec.at);
			rec.at_order = order;
		}
		if (rec.at == null && (st in s.stations)) {
			rec.at = s.stations[st];
			rec.at_since = tick;
			rec.at_order = order;
			if (rec.left != null && rec.role == "through") Log("trip " + s.name + " " + v + " " + rec.left + " " + rec.at + " " + (tick - rec.left_tick));
		}
		if (rec.dwell > 0 && rec.at != null && rec.at.slice(0, 1) == "L" && tick - rec.at_since >= rec.dwell) {
			local next = (AIOrder.ResolveOrderPosition(v, AIOrder.ORDER_CURRENT) + 1) % AIOrder.GetOrderCount(v);
			AIOrder.SkipToOrder(v, next);
			rec.skipped = tick;
		}
	} else if (rec.at != null) {
		rec.left = rec.at;
		rec.left_tick = tick;
		rec.at = null;
	}

	if (rec.skipped >= 0 && !InLayBy(s, loc)) {
		Log("out " + s.name + " " + v + " " + (tick - rec.skipped));
		rec.skipped = -1;
	}
}
