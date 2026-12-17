// Every line it logs starts with LIGHTTEST, so run.sh and check.py can grep them out of the debug output.
// Each scenario is a junction at a fixed centre, the same table run.sh lights from. Its arms run 12 tiles, each with
// a drive-through stop, and buses shuttle between stops and turn back at each. Each tick it follows every vehicle.
// It logs a trip between two stops with its ticks, and a vehicle that stands still too long.
class LightTest extends AIController {
	vehicles = null;
	scenarios = null;
	bitremove = null;
	loaded = false;
	constructor() { this.vehicles = []; this.scenarios = {}; }
	function Start();
	// A loaded game, as in the sync test and the screenshots, already holds the scenarios, so the AI only waits.
	function Save() { return {built = true}; }
	function Load(version, data) { this.loaded = true; }
}

const STUCK_TICKS = 2000;
const ARM = 12;
const STOP = 7;
const BITREMOVE_TICKS = 9000;
const LAND_HEIGHT = 2;
// The oneway scenario's loop runs this many tiles out by the E arm and back in by the N arm.
const LOOP = 6;

function Log(message) { AILog.Info("LIGHTTEST " + message); }
function T(x, y) { return AIMap.GetTileIndex(x, y); }
function Where(tile) { return AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile); }

function Check(ok, what) {
	if (!ok) Log("fail " + what + " " + AIError.GetLastErrorString());
	return ok;
}

// Whether a vehicle stands on @p tile, where road can't be removed.
function VehicleOn(tile) {
	local list = AIVehicleList();
	list.Valuate(AIVehicle.GetLocation);
	list.KeepValue(tile);
	return !list.IsEmpty();
}

function PassengerCargo() {
	foreach (cargo, _ in AICargoList()) if (AICargo.HasCargoClass(cargo, AICargo.CC_PASSENGERS)) return cargo;
	return -1;
}

// The passenger engine on a road type whose top speed is nearest @p speed km/h, a bus at town speed.
function PickEngine(roadtype, speed, articulated) {
	local pass = PassengerCargo();
	local best = -1;
	foreach (engine, _ in AIEngineList(AIVehicle.VT_ROAD)) {
		if (!AIEngine.IsBuildable(engine) || AIEngine.GetRoadType(engine) != roadtype) continue;
		if (AIEngine.GetCargoType(engine) != pass || (!articulated && AIEngine.IsArticulated(engine))) continue;
		if (best == -1 || abs(AIEngine.GetMaxSpeed(engine) - speed) < abs(AIEngine.GetMaxSpeed(best) - speed)) best = engine;
	}
	return best;
}

function TramType() {
	foreach (rt, _ in AIRoadTypeList(AIRoad.ROADTRAMTYPES_TRAM)) {
		if (PickEngine(rt, 60, true) != -1) return rt;
	}
	return -1;
}

// The scenario names, in the order run.sh lights their junctions.
// Centres go 4 to a row, 50 tiles apart.
function ScenarioNames() {
	return ["cross", "tee", "crossing", "queue", "tram", "stream", "toggle", "bitremove", "uturn", "stop2", "grid", "bayfull", "hill", "zebraslope", "tailzebra", "oneway"];
}

class Scenario {
	name = null;
	cx = 0;
	cy = 0;
	marks = null;
	stations = null;
	depot = null;
	constructor(name, k) {
		this.name = name;
		this.cx = 30 + (k % 4) * 50;
		this.cy = 30 + (k / 4) * 50;
		this.marks = {};
		this.stations = {};
	}
	function At(dx, dy) { return T(this.cx + dx, this.cy + dy); }
}

// The arms a scenario's junction has: W and E always, N and S for a cross, S alone for a tee.
function Arms(name) {
	if (name == "tee" || name == "bitremove" || name == "bayfull" || name == "tailzebra") return ["W", "E", "S"];
	if (name == "crossing" || name == "zebraslope") return ["W", "E"];
	// The foundation lifts the hillside junction to its top corners, which its downhill east edge does not reach.
	if (name == "hill") return ["W", "N", "S"];
	if (name == "oneway") return ["W"];
	return ["W", "E", "N", "S"];
}

function ArmDelta(arm) {
	if (arm == "W") return [-1, 0];
	if (arm == "E") return [1, 0];
	if (arm == "N") return [0, -1];
	return [0, 1];
}

function StopAt(s, name, dx, dy, roadtype) {
	local tile = s.At(dx, dy);
	local front = dy == 0 ? tile + 1 : tile + AIMap.GetMapSizeX();
	AIRoad.SetCurrentRoadType(roadtype);
	if (!Check(AIRoad.BuildDriveThroughRoadStation(tile, front, AIRoad.ROADVEHTYPE_BUS, AIStation.STATION_NEW), s.name + " stop " + name)) return;
	s.marks[name] <- tile;
	s.stations[AIStation.GetStationID(tile)] <- name;
}

function LightTest::Build(s, tram_type) {
	// Land at height 0 floods from any sea beside it, taking depots and arms with it, so the scenario stands higher.
	local centre = s.At(0, 0);
	while (AITile.GetMinHeight(centre) < LAND_HEIGHT) {
		if (!Check(AITile.RaiseTile(centre, AITile.SLOPE_ELEVATED), s.name + " raise from " + AITile.GetMinHeight(centre) + " water " + AITile.IsWaterTile(centre))) break;
	}
	foreach (corner in [[-1, -1], [1, -1], [-1, 1], [1, 1]]) {
		local far = s.At(corner[0] * (ARM + 2), corner[1] * (ARM + 2));
		if (!AITile.LevelTiles(centre, far) && AIError.GetLastError() != AITile.ERR_AREA_ALREADY_FLAT) Check(false, s.name + " level");
	}
	// A hillside junction: a ridge two levels high along y on the centre's north-east edge, its south-west edge one level
	// up, so the centre slopes up toward the north-east. The game levels the junction and the arms along the ridge on
	// foundations, and the west arm runs down the far side. Terraforming raises the corners beside as far as it needs.
	if (s.name == "hill") {
		foreach (dx in [0, 1, 0]) {
			for (local dy = -ARM - 1; dy <= ARM + 1; dy++) Check(AITile.RaiseTile(s.At(dx, dy), AITile.SLOPE_N), "hill raise " + dx + "," + dy);
		}
		Log("slope hill " + AITile.GetSlope(centre));
	}
	// A straight road over a bump: the height points on the centre's north-east edge a level up, so the centre tile
	// rises toward the north-east along the road.
	if (s.name == "zebraslope") {
		for (local dy = -3; dy <= 3; dy++) Check(AITile.RaiseTile(s.At(0, dy), AITile.SLOPE_N), "zebraslope raise " + dy);
		Log("slope zebraslope " + AITile.GetSlope(centre));
	}
	foreach (arm in Arms(s.name)) {
		local d = ArmDelta(arm);
		local roadtype = (s.name == "tram" && d[0] == 0) ? tram_type : AIRoad.ROADTYPE_ROAD;
		AIRoad.SetCurrentRoadType(roadtype);
		if (s.name == "bayfull" && arm == "S") {
			// A bay stop right beside the junction, facing it, with more buses than bays, so its queue would stand inside.
			if (Check(AIRoad.BuildRoadStation(s.At(0, 1), s.At(0, 0), AIRoad.ROADVEHTYPE_BUS, AIStation.STATION_NEW), s.name + " bay")) {
				Check(AIRoad.BuildRoad(s.At(0, 0), s.At(0, 1)), s.name + " bay road");
				s.marks.S <- s.At(0, 1);
				s.stations[AIStation.GetStationID(s.At(0, 1))] <- "S";
			}
			continue;
		}
		if (s.name == "stop2" && arm == "S") {
			// A short arm ending in a bay stop that faces the junction, so its queue backs up toward it.
			Check(AIRoad.BuildRoad(s.At(0, 0), s.At(0, 2)), s.name + " arm S");
			if (Check(AIRoad.BuildRoadStation(s.At(0, 3), s.At(0, 2), AIRoad.ROADVEHTYPE_BUS, AIStation.STATION_NEW), s.name + " bay")) {
				Check(AIRoad.BuildRoad(s.At(0, 2), s.At(0, 3)), s.name + " bay road");
				s.marks.S <- s.At(0, 3);
				s.stations[AIStation.GetStationID(s.At(0, 3))] <- "S";
			}
			continue;
		}
		Check(AIRoad.BuildRoad(s.At(0, 0), s.At(d[0] * ARM, d[1] * ARM)), s.name + " arm " + arm);
		local at = STOP;
		if (arm == "E" && s.name == "queue") at = 1;
		if (arm == "E" && s.name == "stop2") at = 2;
		if (arm == "W" && s.name == "uturn") {
			StopAt(s, "P", -1, 0, roadtype);
			StopAt(s, "Q", -9, 0, roadtype);
			continue;
		}
		if (s.name == "bitremove" && arm == "S") continue;
		StopAt(s, arm, d[0] * at, d[1] * at, roadtype);
	}
	// One-way roads out by the E arm and back in by the N arm, round a loop with a stop L, so no vehicle comes in by E. The
	// stop's tile stays two-way, as one-way legs need straight road. The S arm is a road stub whose tile beyond holds only
	// the end of a tram line, half a tile long, where a tram turns round and comes back in.
	if (s.name == "oneway") {
		local corners = [[0, 0], [LOOP, 0], [LOOP, -LOOP], [0, -LOOP], [0, 0]];
		for (local k = 0; k < 4; k++) Check(AIRoad.BuildRoad(s.At(corners[k][0], corners[k][1]), s.At(corners[k + 1][0], corners[k + 1][1])), "oneway loop " + k);
		StopAt(s, "L", LOOP, -LOOP / 2, AIRoad.ROADTYPE_ROAD);
		local legs = [[1, 0, LOOP - 1, 0], [LOOP, -1, LOOP, 1 - LOOP / 2], [LOOP, -1 - LOOP / 2, LOOP, 1 - LOOP], [LOOP - 1, -LOOP, 1, -LOOP], [0, 1 - LOOP, 0, -1]];
		foreach (leg in legs) Check(AIRoad.BuildOneWayRoad(s.At(leg[0], leg[1]), s.At(leg[2], leg[3])), "oneway leg " + leg[0] + "," + leg[1]);
		Check(AIRoad.BuildRoad(s.At(0, 0), s.At(0, 1)), "oneway stub");
		Check(AITile.DemolishTile(s.At(0, 1)), "oneway stub end");
		// Trees round it would hide its posts in the screenshots.
		for (local dx = -4; dx <= 4; dx++) {
			for (local dy = -4; dy <= 4; dy++) {
				if (AITile.HasTreeOnTile(s.At(dx, dy))) AITile.DemolishTile(s.At(dx, dy));
			}
		}
		AIRoad.SetCurrentRoadType(tram_type);
		Check(tram_type != -1 && AIRoad.BuildRoad(s.At(0, 0), s.At(0, 1)), "oneway tram end");
	}
	AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	// Unlit side streets, on the tile past the E stop line and 2 tiles out on the W arm, as in a town grid.
	if (s.name == "grid") {
		Check(AIRoad.BuildRoad(s.At(1, 0), s.At(1, -4)), "grid side E");
		Check(AIRoad.BuildRoad(s.At(-2, 0), s.At(-2, 4)), "grid side W");
	}
	// A short straight road with no traffic, whose middle run.sh lights and which later becomes a dead end there.
	if (s.name == "bitremove") Check(AIRoad.BuildRoad(s.At(5, -4), s.At(7, -4)), "bitremove spare");
	local depot = s.At(-10, 1);
	if (Check(AIRoad.BuildRoadDepot(depot, s.At(-10, 0)), s.name + " depot") && Check(AIRoad.BuildRoad(s.At(-10, 0), depot), s.name + " depot road")) s.depot = depot;
	if (s.name == "tram") {
		AIRoad.SetCurrentRoadType(tram_type);
		local tram_depot = s.At(1, -10);
		if (Check(AIRoad.BuildRoadDepot(tram_depot, s.At(0, -10)), "tram depot") && Check(AIRoad.BuildRoad(s.At(0, -10), tram_depot), "tram depot track")) s.marks.tram_depot <- tram_depot;
		AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	}
}

function LightTest::Follow(s, v, route) {
	this.vehicles.append({scenario = s, v = v, route = route, last = -1, since = 0, at = null, left = null, left_tick = 0, stuck = false});
}

function LightTest::Buses(s, depot, engine, count, a, b) {
	if (depot == null || engine == -1 || !(a in s.marks) || !(b in s.marks)) {
		Log("fail " + s.name + " route " + a + b + " not built");
		return;
	}
	for (local k = 0; k < count; k++) {
		local v = AIVehicle.BuildVehicle(depot, engine);
		if (!Check(AIVehicle.IsValidVehicle(v), s.name + " vehicle at " + Where(depot) + " depot " + AIRoad.IsRoadDepotTile(depot) + " error " + AIError.GetLastError())) return;
		AIOrder.AppendOrder(v, s.marks[a], AIOrder.OF_NON_STOP_INTERMEDIATE);
		AIOrder.AppendOrder(v, s.marks[b], AIOrder.OF_NON_STOP_INTERMEDIATE);
		AIVehicle.StartStopVehicle(v);
		this.Follow(s, v, a + b);
		Log("vehicle " + s.name + " " + v + " " + a + b);
		this.Sleep(30);
	}
}

function LightTest::Start() {
	if (this.loaded) {
		while (true) this.Sleep(1000);
	}
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	local bus = PickEngine(AIRoad.ROADTYPE_ROAD, 64, false);
	local tram_type = TramType();
	local tram = tram_type == -1 ? -1 : PickEngine(tram_type, 60, true);
	Log("engine bus " + (bus == -1 ? "none" : AIEngine.GetName(bus) + " " + AIEngine.GetMaxSpeed(bus) + " kmh"));
	Log("engine tram " + (tram == -1 ? "none" : AIEngine.GetName(tram) + " " + AIEngine.GetMaxSpeed(tram) + " kmh"));

	foreach (k, name in ScenarioNames()) {
		local s = Scenario(name, k);
		this.scenarios[name] <- s;
		this.Build(s, tram_type);
		Log("junction " + name + " " + s.cx + " " + s.cy);
	}
	// Town centres, so a screenshot can light a town junction, which the roads set paints with crosswalks.
	foreach (town, _ in AITownList()) Log("town " + AITown.GetName(town) + " " + Where(AITown.GetLocation(town)));
	local sc = this.scenarios;
	this.Buses(sc.cross, sc.cross.depot, bus, 3, "W", "E");
	this.Buses(sc.cross, sc.cross.depot, bus, 3, "N", "S");
	this.Buses(sc.cross, sc.cross.depot, bus, 2, "W", "S");
	this.Buses(sc.cross, sc.cross.depot, bus, 2, "N", "E");
	this.Buses(sc.tee, sc.tee.depot, bus, 3, "W", "E");
	this.Buses(sc.tee, sc.tee.depot, bus, 2, "W", "S");
	this.Buses(sc.tee, sc.tee.depot, bus, 2, "E", "S");
	this.Buses(sc.crossing, sc.crossing.depot, bus, 4, "W", "E");
	this.Buses(sc.queue, sc.queue.depot, bus, 8, "W", "E");
	this.Buses(sc.queue, sc.queue.depot, bus, 2, "N", "S");
	this.Buses(sc.tram, sc.tram.depot, bus, 3, "W", "E");
	if ("tram_depot" in sc.tram.marks) this.Buses(sc.tram, sc.tram.marks.tram_depot, tram, 2, "N", "S");
	this.Buses(sc.stream, sc.stream.depot, bus, 8, "W", "E");
	this.Buses(sc.stream, sc.stream.depot, bus, 1, "N", "S");
	this.Buses(sc.toggle, sc.toggle.depot, bus, 3, "W", "E");
	this.Buses(sc.toggle, sc.toggle.depot, bus, 3, "N", "S");
	this.Buses(sc.bitremove, sc.bitremove.depot, bus, 3, "W", "E");
	this.Buses(sc.uturn, sc.uturn.depot, bus, 2, "P", "Q");
	this.Buses(sc.uturn, sc.uturn.depot, bus, 2, "Q", "E");
	this.Buses(sc.uturn, sc.uturn.depot, bus, 2, "N", "S");
	this.Buses(sc.stop2, sc.stop2.depot, bus, 4, "W", "E");
	this.Buses(sc.stop2, sc.stop2.depot, bus, 3, "N", "S");
	this.Buses(sc.stop2, sc.stop2.depot, bus, 2, "W", "S");
	this.Buses(sc.grid, sc.grid.depot, bus, 5, "W", "E");
	this.Buses(sc.grid, sc.grid.depot, bus, 3, "N", "S");
	this.Buses(sc.bayfull, sc.bayfull.depot, bus, 3, "W", "E");
	this.Buses(sc.bayfull, sc.bayfull.depot, bus, 5, "W", "S");
	this.Buses(sc.hill, sc.hill.depot, bus, 3, "W", "N");
	this.Buses(sc.hill, sc.hill.depot, bus, 3, "N", "S");
	this.Buses(sc.zebraslope, sc.zebraslope.depot, bus, 4, "W", "E");
	// Buses tailing close through a junction and the zebra run.sh lights 2 tiles out on its east arm, with no crossing
	// traffic and no presses, so the junction has no cause to hold an eastbound bus back.
	this.Buses(sc.tailzebra, sc.tailzebra.depot, bus, 6, "W", "E");
	// Buses in by W, out by the one-way E arm, round the loop and back in by the one-way N arm.
	this.Buses(sc.oneway, sc.oneway.depot, bus, 3, "W", "L");
	Log("built");

	this.bitremove = this.GetTick() + BITREMOVE_TICKS;
	while (true) {
		local tick = this.GetTick();
		foreach (rec in this.vehicles) this.Track(rec, tick);
		if (this.bitremove != null && tick >= this.bitremove && !VehicleOn(sc.bitremove.At(0, 0))) {
			local s = sc.bitremove;
			Check(AIRoad.RemoveRoad(s.At(0, 0), s.At(0, 1)), "bitremove stem");
			Check(AIRoad.RemoveRoad(s.At(6, -4), s.At(7, -4)), "bitremove spare end");
			Log("bitremove done at " + tick);
			this.bitremove = null;
		}
		this.Sleep(1);
	}
}

function LightTest::Track(rec, tick) {
	local s = rec.scenario;
	local v = rec.v;
	if (!AIVehicle.IsValidVehicle(v)) return;
	local loc = AIVehicle.GetLocation(v);
	local state = AIVehicle.GetState(v);
	if (loc != rec.last) {
		rec.last = loc;
		rec.since = tick;
		rec.stuck = false;
	} else if (!rec.stuck && tick - rec.since > STUCK_TICKS && state == AIVehicle.VS_RUNNING) {
		Log("stuck " + s.name + " " + v + " " + Where(loc));
		rec.stuck = true;
	}

	if (state == AIVehicle.VS_AT_STATION) {
		local st = AIStation.GetStationID(loc);
		if (rec.at == null && (st in s.stations)) {
			rec.at = s.stations[st];
			if (rec.left != null && rec.left != rec.at) Log("trip " + s.name + " " + v + " " + rec.route + " " + rec.left + " " + rec.at + " " + (tick - rec.left_tick) + " " + tick);
		}
	} else if (rec.at != null) {
		rec.left = rec.at;
		rec.left_tick = tick;
		rec.at = null;
	}
}
