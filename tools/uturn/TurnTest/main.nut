// Every line it logs starts with TURNTEST, so run.sh and check.py can grep them out of the debug output.
// Each scenario gets a row of the map: a road loop of 64 by 4 tiles with no dead end, or a tram line, with stops whose
// next one lies behind the vehicle. Each tick it follows every vehicle's tile, logs a turn wherever a vehicle comes
// back to the tile it left two tiles ago, a trip between two stops with its ticks, and a vehicle that stands still.
class TurnTest extends AIController {
	vehicles = null;   // records of the vehicles followed
	pending = null;    // scenarios waiting for something before their vehicles start
	constructor() { this.vehicles = []; this.pending = []; }
	function Start();
}

const X0 = 10;
const ROW = 12;
const STUCK_TICKS = 2000;
const SKIP_TICKS = 53;

function Log(message) { AILog.Info("TURNTEST " + message); }
function T(x, y) { return AIMap.GetTileIndex(x, y); }
function Where(tile) { return AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile); }

function PassengerCargo() {
	foreach (cargo, _ in AICargoList()) if (AICargo.HasCargoClass(cargo, AICargo.CC_PASSENGERS)) return cargo;
	return -1;
}

// The fastest buildable engine on a road type, articulated or not (null for either), carrying passengers or, with
// any_cargo, anything.
function PickEngine(roadtype, articulated, any_cargo) {
	local pass = PassengerCargo();
	local best = -1;
	foreach (engine, _ in AIEngineList(AIVehicle.VT_ROAD)) {
		if (!AIEngine.IsBuildable(engine) || AIEngine.GetRoadType(engine) != roadtype) continue;
		if (!any_cargo && AIEngine.GetCargoType(engine) != pass) continue;
		if (articulated != null && AIEngine.IsArticulated(engine) != articulated) continue;
		if (best == -1 || AIEngine.GetMaxSpeed(engine) > AIEngine.GetMaxSpeed(best)) best = engine;
	}
	return best;
}

function TramType() {
	foreach (rt, _ in AIRoadTypeList(AIRoad.ROADTRAMTYPES_TRAM)) {
		if (PickEngine(rt, null, false) != -1) return rt;
	}
	return -1;
}

function Check(ok, what) {
	if (!ok) Log("fail " + what + " " + AIError.GetLastErrorString());
	return ok;
}

class Scenario {
	name = null;
	y0 = 0;
	marks = null;      // name to tile
	stations = null;   // station ID to name
	depots = null;
	constructor(name, y0) { this.name = name; this.y0 = y0; this.marks = {}; this.stations = {}; this.depots = []; }
	function At(dx, dy) { return T(X0 + dx, this.y0 + dy); }
	function NameOf(tile) {
		foreach (name, mark in this.marks) if (mark == tile) return name;
		return Where(tile);
	}
}

// A loop of road with no dead end: the top edge, where the stops go, the bottom edge and both ends.
function BuildLoop(s, one_way_top) {
	AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	local ok = true;
	if (one_way_top) {
		ok = Check(AIRoad.BuildOneWayRoad(s.At(0, 0), s.At(64, 0)), s.name + " top") && ok;
	} else {
		ok = Check(AIRoad.BuildRoad(s.At(0, 0), s.At(64, 0)), s.name + " top") && ok;
	}
	ok = Check(AIRoad.BuildRoad(s.At(64, 0), s.At(64, 4)), s.name + " east") && ok;
	ok = Check(AIRoad.BuildRoad(s.At(64, 4), s.At(0, 4)), s.name + " bottom") && ok;
	ok = Check(AIRoad.BuildRoad(s.At(0, 4), s.At(0, 0)), s.name + " west") && ok;
	return ok;
}

function DriveThrough(s, name, dx, dy) {
	local tile = s.At(dx, dy);
	local kind = s.name == "artic" ? AIRoad.ROADVEHTYPE_TRUCK : AIRoad.ROADVEHTYPE_BUS;
	if (!Check(AIRoad.BuildDriveThroughRoadStation(tile, tile + 1, kind, AIStation.STATION_NEW), s.name + " stop " + name)) return;
	s.marks[name] <- tile;
	s.stations[AIStation.GetStationID(tile)] <- name;
}

// A two-tile drive-through stop, its tiles marked name1 (west) and name2 (east).
function LongStop(s, name, dx) {
	local west = s.At(dx, 0);
	local east = s.At(dx + 1, 0);
	if (!Check(AIRoad.BuildDriveThroughRoadStation(west, west + 1, AIRoad.ROADVEHTYPE_BUS, AIStation.STATION_NEW), s.name + " stop " + name)) return;
	local station = AIStation.GetStationID(west);
	if (!Check(AIRoad.BuildDriveThroughRoadStation(east, east + 1, AIRoad.ROADVEHTYPE_BUS, station), s.name + " stop " + name + " east")) return;
	s.marks[name] <- west;
	s.marks[name + "1"] <- west;
	s.marks[name + "2"] <- east;
	s.stations[station] <- name;
}

function Bay(s, name, dx) {
	local tile = s.At(dx, -1);
	local front = s.At(dx, 0);
	if (!Check(AIRoad.BuildRoadStation(tile, front, AIRoad.ROADVEHTYPE_BUS, AIStation.STATION_NEW), s.name + " bay " + name)) return;
	Check(AIRoad.BuildRoad(front, tile), s.name + " bay road");
	s.marks[name] <- tile;
	s.stations[AIStation.GetStationID(tile)] <- name;
}

// A depot north of the line at dx, opening onto it.
function Depot(s, dx, line_dy) {
	local tile = s.At(dx, line_dy - 1);
	local front = s.At(dx, line_dy);
	if (!Check(AIRoad.BuildRoadDepot(tile, front), s.name + " depot")) return null;
	Check(AIRoad.BuildRoad(front, tile), s.name + " depot road");
	s.marks["depot" + s.depots.len()] <- tile;
	s.depots.append(tile);
	return tile;
}

function TurnTest::Follow(s, v, held) {
	this.vehicles.append({scenario = s, v = v, held = held, last = -1, prev = -1, since = 0, at = null, left = null, left_tick = 0, stuck = false, next_skip = 0, order = -1});
}

// Sleeps @p ticks while following the vehicles, so none stops at a terminal unseen.
function TurnTest::Wait(ticks) {
	for (local k = 0; k < ticks; k++) {
		local tick = this.GetTick();
		foreach (rec in this.vehicles) this.Track(rec, tick);
		this.Sleep(1);
	}
}

function TurnTest::Buses(s, depot, engine, count, orders) {
	local list = [];
	for (local k = 0; k < count; k++) {
		local v = AIVehicle.BuildVehicle(depot, engine);
		if (!Check(AIVehicle.IsValidVehicle(v), s.name + " vehicle")) return list;
		foreach (name in orders) AIOrder.AppendOrder(v, s.marks[name], AIOrder.OF_NON_STOP_INTERMEDIATE);
		AIVehicle.StartStopVehicle(v);
		this.Follow(s, v, false);
		list.append(v);
		// Spread them out, so they meet at the stops in turn rather than as one block.
		this.Wait(150);
	}
	return list;
}

function TurnTest::Start() {
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	local bus = PickEngine(AIRoad.ROADTYPE_ROAD, false, false);
	// Road Hog has no articulated bus, so the articulated row runs trucks through truck stops.
	local artic = PickEngine(AIRoad.ROADTYPE_ROAD, true, true);
	local tram_type = TramType();
	local tram = tram_type == -1 ? -1 : PickEngine(tram_type, null, false);
	Log("engine bus " + (bus == -1 ? "none" : AIEngine.GetName(bus)));
	Log("engine artic " + (artic == -1 ? "none" : AIEngine.GetName(artic)));
	Log("engine tram " + (tram == -1 ? "none" : AIEngine.GetName(tram)));
	foreach (town, _ in AITownList()) Log("town " + AITown.GetName(town) + " at " + Where(AITown.GetLocation(town)));

	local names = ["turn", "straight", "full", "artic", "queue", "oneway", "waypoint", "bay", "skip", "tram", "tramcurve", "longstop"];
	local rows = {};
	foreach (r, name in names) {
		local s = Scenario(name, 10 + r * ROW);
		rows[name] <- s;
		AITile.LevelTiles(s.At(-2, -3), s.At(67, 10));
	}

	foreach (name in ["turn", "full", "artic", "queue", "skip"]) {
		local s = rows[name];
		BuildLoop(s, false);
		DriveThrough(s, "B", 20, 0);
		DriveThrough(s, "A", 30, 0);
		Depot(s, 5, 0);
	}
	this.Buses(rows.turn, rows.turn.depots[0], bus, 2, ["A", "B"]);
	if (artic != -1) this.Buses(rows.artic, rows.artic.depots[0], artic, 2, ["A", "B"]);
	this.Buses(rows.queue, rows.queue.depots[0], bus, 6, ["A", "B"]);
	foreach (v in this.Buses(rows.skip, rows.skip.depots[0], bus, 1, ["A", "B"])) this.vehicles.top().next_skip = this.GetTick() + 400;

	// A bus that stops for good in the westbound lane of A, so buses turning at A meet a full stop.
	local full = rows.full;
	local blocker_depot = Depot(full, 45, 0);
	local blocker = AIVehicle.BuildVehicle(blocker_depot, bus);
	AIOrder.AppendOrder(blocker, full.marks.A, AIOrder.OF_NON_STOP_INTERMEDIATE);
	AIVehicle.StartStopVehicle(blocker);
	this.Follow(full, blocker, true);
	this.pending.append({kind = "blocker", s = full, v = blocker, depot = full.depots[0], engine = bus});

	local straight = rows.straight;
	BuildLoop(straight, false);
	DriveThrough(straight, "P", 20, 0);
	DriveThrough(straight, "Q", 30, 0);
	DriveThrough(straight, "R", 45, 4);
	Depot(straight, 5, 0);
	this.Buses(straight, straight.depots[0], bus, 1, ["P", "Q", "R"]);

	local oneway = rows.oneway;
	BuildLoop(oneway, true);
	DriveThrough(oneway, "B", 20, 0);
	DriveThrough(oneway, "A", 30, 0);
	Depot(oneway, 5, 4);
	this.Buses(oneway, oneway.depots[0], bus, 2, ["A", "B"]);

	local longstop = rows.longstop;
	BuildLoop(longstop, false);
	LongStop(longstop, "B", 19);
	LongStop(longstop, "A", 30);
	Depot(longstop, 5, 0);
	this.Buses(longstop, longstop.depots[0], bus, 3, ["A", "B"]);

	local bay = rows.bay;
	BuildLoop(bay, false);
	DriveThrough(bay, "B", 20, 0);
	Bay(bay, "A", 30);
	Depot(bay, 5, 0);
	this.Buses(bay, bay.depots[0], bus, 2, ["A", "B"]);

	// The console builds the waypoints at the first month, since scripts cannot.
	local waypoint = rows.waypoint;
	BuildLoop(waypoint, false);
	DriveThrough(waypoint, "B", 20, 0);
	DriveThrough(waypoint, "A", 30, 0);
	Depot(waypoint, 5, 0);
	waypoint.marks.W2 <- waypoint.At(25, 0);
	waypoint.marks.W <- waypoint.At(40, 0);
	Log("waypoints " + Where(waypoint.marks.W) + " " + Where(waypoint.marks.W2));
	this.pending.append({kind = "waypoint", s = waypoint, depot = waypoint.depots[0], engine = bus});

	if (tram != -1) {
		AIRoad.SetCurrentRoadType(tram_type);
		local line = rows.tram;
		Check(AIRoad.BuildRoad(line.At(0, 2), line.At(64, 2)), "tram line");
		DriveThrough(line, "B", 20, 2);
		DriveThrough(line, "A", 30, 2);
		line.marks.end_w <- line.At(0, 2);
		line.marks.end_e <- line.At(64, 2);
		line.marks.past_A <- line.At(31, 2);
		line.marks.past_B <- line.At(19, 2);
		Depot(line, 5, 2);
		this.Buses(line, line.depots[0], tram, 2, ["A", "B"]);

		local curve = rows.tramcurve;
		Check(AIRoad.BuildRoad(curve.At(0, 2), curve.At(30, 2)), "tram curve line");
		Check(AIRoad.BuildRoad(curve.At(30, 2), curve.At(30, 8)), "tram curve leg");
		DriveThrough(curve, "B", 19, 2);
		DriveThrough(curve, "A", 29, 2);
		curve.marks.curve <- curve.At(30, 2);
		curve.marks.leg_end <- curve.At(30, 8);
		curve.marks.end_w <- curve.At(0, 2);
		curve.marks.past_B <- curve.At(18, 2);
		Depot(curve, 5, 2);
		this.Buses(curve, curve.depots[0], tram, 1, ["A", "B"]);
		AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	}
	Log("built");

	while (true) {
		local tick = this.GetTick();
		foreach (rec in this.vehicles) this.Track(rec, tick);
		this.Pending();
		this.Sleep(1);
	}
}

function TurnTest::Pending() {
	local left = [];
	foreach (p in this.pending) {
		if (p.kind == "blocker") {
			if (AIVehicle.GetState(p.v) == AIVehicle.VS_AT_STATION) {
				AIVehicle.StartStopVehicle(p.v);
				Log("blocker stopped at " + Where(AIVehicle.GetLocation(p.v)));
				this.Buses(p.s, p.depot, p.engine, 2, ["A", "B"]);
				continue;
			}
		} else if (p.kind == "waypoint") {
			local s = p.s;
			if (AIWaypoint.IsValidWaypoint(AIWaypoint.GetWaypointID(s.marks.W)) && AIWaypoint.IsValidWaypoint(AIWaypoint.GetWaypointID(s.marks.W2))) {
				Log("waypoints ready");
				this.Buses(s, p.depot, p.engine, 2, ["A", "W", "B"]);
				continue;
			}
		}
		left.append(p);
	}
	this.pending = left;
}

function TurnTest::Track(rec, tick) {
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
	} else if (!rec.held && !rec.stuck && tick - rec.since > STUCK_TICKS && state == AIVehicle.VS_RUNNING) {
		Log("stuck " + s.name + " " + v + " " + s.NameOf(loc));
		rec.stuck = true;
	}

	if (state == AIVehicle.VS_AT_STATION) {
		local st = AIStation.GetStationID(loc);
		if (rec.at == null && (st in s.stations)) {
			rec.at = s.stations[st];
			if (rec.left != null && !rec.held) Log("trip " + s.name + " " + v + " " + rec.left + " " + rec.at + " " + (tick - rec.left_tick));
		}
	} else if (rec.at != null) {
		rec.left = rec.at;
		rec.left_tick = tick;
		rec.at = null;
	}

	if (rec.next_skip != 0 && tick >= rec.next_skip) {
		local next = (AIOrder.ResolveOrderPosition(v, AIOrder.ORDER_CURRENT) + 1) % AIOrder.GetOrderCount(v);
		AIOrder.SkipToOrder(v, next);
		rec.order = next;
		rec.next_skip = tick + SKIP_TICKS;
	}
}
