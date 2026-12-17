// Builds a drive-through stop on each arm of every junction junctions.sh lays, a depot by each block's first arm, and a
// bus for each pair of arms, so every turn through the junction is driven both ways. Logs each bus's trips and any bus
// that keeps its tile. As the second company it lays a straight across the first company's piece on JOIN. It turns
// buses back on the junction tiles in JOINTS, a few times each, to drive the turns back at a joint. As a bus reaches a
// line's last piece in BENDS, it builds or removes a stop on the straight that piece's end bends into, so the bend
// changes under the bus. With LONG it also runs a semi between each block's first and last arm, to truck stops past
// the bus stops, so a long vehicle waits at lights, and now and then stops a vehicle on an arm a while, so the lane
// out of a junction fills. A block marked semi runs semis between truck stops on its arms, and a block naming a depot
// and its front builds the depot there. scene.nut, which junctions.sh writes, holds the arms and tiles.
require("scene.nut");

class JunctionShow extends AIController {
	function Start();
	function Save() { return {}; }
	function Load(version, data) {}
}

function Log(message) { AILog.Info("JNCT " + message); }
function T(p) { return AIMap.GetTileIndex(p[0], p[1]); }
function Check(ok, what) {
	if (!ok) Log("fail " + what + " " + AIError.GetLastErrorString());
	return ok;
}

// Whether a vehicle stands on @p tile.
function OnTile(tile) {
	local here = AIVehicleList();
	here.Valuate(AIVehicle.GetLocation);
	here.KeepValue(tile);
	return !here.IsEmpty();
}

function PickBus() {
	local best = -1;
	foreach (engine, _ in AIEngineList(AIVehicle.VT_ROAD)) {
		if (!AIEngine.IsBuildable(engine) || AIEngine.GetRoadType(engine) != AIRoad.ROADTYPE_ROAD) continue;
		if (!AICargo.HasCargoClass(AIEngine.GetCargoType(engine), AICargo.CC_PASSENGERS) || AIEngine.IsArticulated(engine)) continue;
		if (best == -1 || AIEngine.GetMaxSpeed(engine) > AIEngine.GetMaxSpeed(best)) best = engine;
	}
	return best;
}

// Every buildable passenger road vehicle model, not articulated, for MIXED_BUSES.
function BusModels() {
	local models = [];
	foreach (engine, _ in AIEngineList(AIVehicle.VT_ROAD)) {
		if (!AIEngine.IsBuildable(engine) || AIEngine.GetRoadType(engine) != AIRoad.ROADTYPE_ROAD) continue;
		if (AICargo.HasCargoClass(AIEngine.GetCargoType(engine), AICargo.CC_PASSENGERS) && !AIEngine.IsArticulated(engine)) models.append(engine);
	}
	return models;
}

// The fastest articulated road vehicle, or -1.
function PickSemi() {
	local best = -1;
	foreach (engine, _ in AIEngineList(AIVehicle.VT_ROAD)) {
		if (!AIEngine.IsBuildable(engine) || AIEngine.GetRoadType(engine) != AIRoad.ROADTYPE_ROAD || !AIEngine.IsArticulated(engine)) continue;
		if (best == -1 || AIEngine.GetMaxSpeed(engine) > AIEngine.GetMaxSpeed(best)) best = engine;
	}
	return best;
}

// The first buildable mail road vehicle, not articulated, as the company van, or -1.
function PickVan() {
	foreach (engine, _ in AIEngineList(AIVehicle.VT_ROAD)) {
		if (!AIEngine.IsBuildable(engine) || AIEngine.GetRoadType(engine) != AIRoad.ROADTYPE_ROAD || AIEngine.IsArticulated(engine)) continue;
		if (AICargo.HasCargoClass(AIEngine.GetCargoType(engine), AICargo.CC_MAIL)) return engine;
	}
	return -1;
}

// A free tile beside @p front, off its axis, for a depot facing it.
function DepotSpot(front, stop) {
	local along = stop - front;
	foreach (side in [AIMap.GetTileIndex(0, 1), AIMap.GetTileIndex(1, 0)]) {
		if (side == along || side == -along) continue;
		foreach (spot in [front + side, front - side]) {
			if (AITile.IsBuildable(spot)) return spot;
		}
	}
	return null;
}

function JunctionShow::Start() {
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	Log("ready");
	while (!AITile.HasTransportType(T(READY), AITile.TRANSPORT_ROAD)) this.Sleep(10);
	this.Sleep(10);
	Log("scene laid");
	Log("join " + (AIRoad.BuildRoad(T(JOIN[0]), T(JOIN[1])) ? "ok" : "refused " + AIError.GetLastErrorString()));
	local joints = {};
	foreach (tile in JOINTS) joints[T(tile)] <- true;
	local bends = {};
	foreach (bend in BENDS) bends[T(bend[1])] <- T(bend[0]);
	local bend_changes = 0;
	local engine = PickBus();
	if (!Check(engine != -1, "no bus engine")) return;
	/* A scene file without LONG, as oneway.sh writes, runs buses only. */
	local long = false;
	try { long = LONG; } catch (e) {}
	local semi = long ? PickSemi() : -1;
	/* SEMI_TURNS turns the semi back that often, every 300 ticks, so a long vehicle turns at each joint it passes. */
	local semi_turns = 6;
	try { semi_turns = SEMI_TURNS; } catch (e) {}
	if (long) Check(semi != -1, "no semi engine");
	/* MIXED_BUSES builds each pair's bus from the next passenger model in turn, so every lit arm holds models of each reach. */
	local mixed = false;
	try { mixed = MIXED_BUSES; } catch (e) {}
	local bus_models = mixed ? BusModels() : [];
	/* Mixed runs also send a van on the semi's run, so an arm holds a van, a bus and a semi in turn. */
	local van = mixed && long ? PickVan() : -1;
	if (mixed && long) Check(van != -1, "no van engine");
	local built = 0;
	/* TURN_HOLD=N stops a semi N to N+15 ticks after each turn back, as a red light stalls it with its parts mid-turn. */
	local turn_hold = -1;
	try { turn_hold = TURN_HOLD; } catch (e) {}
	local stuck_ticks = 2000;
	try { stuck_ticks = STUCK_TICKS; } catch (e) {}
	local buses = [];
	local fronts = {};
	foreach (block in BLOCKS) {
		foreach (arm in block.arms) fronts[T(arm[1])] <- true;
		local block_semi = "semi" in block && block.semi;
		local block_engine = block_semi ? PickSemi() : engine;
		if (!Check(block_engine != -1, block.name + " no semi engine")) continue;
		local stop_type = block_semi ? AIRoad.ROADVEHTYPE_TRUCK : AIRoad.ROADVEHTYPE_BUS;
		local stops = [];
		foreach (arm in block.arms) {
			Check(AIRoad.BuildDriveThroughRoadStation(T(arm[0]), T(arm[1]), stop_type, AIStation.STATION_NEW), block.name + " stop");
			stops.append(T(arm[0]));
		}
		local first = block.arms[0];
		local front = "depot" in block ? T(block.depot[1]) : T(first[1]);
		local depot = "depot" in block ? T(block.depot[0]) : DepotSpot(front, T(first[0]));
		if (!Check(depot != null, block.name + " depot spot")) continue;
		Check(AIRoad.BuildRoadDepot(depot, front), block.name + " depot");
		Check(AIRoad.BuildRoad(depot, front), block.name + " depot road");
		for (local a = 0; a < stops.len(); a++) {
			for (local b = a + 1; b < stops.len(); b++) {
				local pair_engine = block_engine;
				if (mixed && !block_semi) {
					pair_engine = bus_models[built % bus_models.len()];
					built++;
				}
				local v = AIVehicle.BuildVehicle(depot, pair_engine);
				if (!Check(AIVehicle.IsValidVehicle(v), block.name + " bus")) continue;
				AIOrder.AppendOrder(v, stops[a], AIOrder.OF_NON_STOP_INTERMEDIATE);
				AIOrder.AppendOrder(v, stops[b], AIOrder.OF_NON_STOP_INTERMEDIATE);
				AIVehicle.SetName(v, block.name + ":" + a + "-" + b);
				AIVehicle.StartStopVehicle(v);
				buses.append({v = v, name = block.name + ":" + a + "-" + b, order = 0, trips = 0, tile = -1, since = 0, turns = 0, turned = 0, turn_trip = -1, cap = 6, gap = 1500});
			}
		}
		if (semi == -1) continue;
		local ends = [];
		foreach (arm in [block.arms[0], block.arms[block.arms.len() - 1]]) {
			local beyond = 2 * T(arm[0]) - T(arm[1]);
			if (Check(AIRoad.BuildDriveThroughRoadStation(beyond, T(arm[0]), AIRoad.ROADVEHTYPE_TRUCK, AIStation.STATION_NEW), block.name + " truck stop")) ends.append(beyond);
		}
		if (ends.len() < 2) continue;
		local v = AIVehicle.BuildVehicle(depot, semi);
		if (!Check(AIVehicle.IsValidVehicle(v), block.name + " semi")) continue;
		AIOrder.AppendOrder(v, ends[0], AIOrder.OF_NON_STOP_INTERMEDIATE | AIOrder.OF_NO_LOAD);
		AIOrder.AppendOrder(v, ends[1], AIOrder.OF_NON_STOP_INTERMEDIATE | AIOrder.OF_NO_UNLOAD);
		AIVehicle.SetName(v, block.name + ":semi");
		AIVehicle.StartStopVehicle(v);
		buses.append({v = v, name = block.name + ":semi", order = 0, trips = 0, tile = -1, since = 0, turns = 0, turned = 0, turn_trip = -1, cap = semi_turns, gap = semi_turns > 6 ? 300 : 1500});
		if (van == -1) continue;
		local w = AIVehicle.BuildVehicle(depot, van);
		if (!Check(AIVehicle.IsValidVehicle(w), block.name + " van")) continue;
		AIOrder.AppendOrder(w, ends[1], AIOrder.OF_NON_STOP_INTERMEDIATE | AIOrder.OF_NO_LOAD);
		AIOrder.AppendOrder(w, ends[0], AIOrder.OF_NON_STOP_INTERMEDIATE | AIOrder.OF_NO_UNLOAD);
		AIVehicle.SetName(w, block.name + ":van");
		AIVehicle.StartStopVehicle(w);
		buses.append({v = w, name = block.name + ":van", order = 0, trips = 0, tile = -1, since = 0, turns = 0, turned = 0, turn_trip = -1, cap = 6, gap = 1500});
	}
	/* NO_STALL lists the lit zebra tiles, where a stalled bus would stand inside the light. */
	local no_stall = [];
	try { no_stall = NO_STALL; } catch (e) {}
	foreach (p in no_stall) if (T(p) in fronts) delete fronts[T(p)];
	Log("buses " + buses.len());
	local last_report = 0;
	local held = null;
	local last_hold = 0;
	local holds = 0;
	while (true) {
		local now = AIController.GetTick();
		if (held != null && now - held.since > 500) {
			AIVehicle.StartStopVehicle(held.bus.v);
			held.bus.since = now;
			held = null;
		}
		if (long && held == null && now - last_hold > 3000) {
			foreach (bus in buses) {
				if (!AIVehicle.IsValidVehicle(bus.v) || !(AIVehicle.GetLocation(bus.v) in fronts) || AIVehicle.GetState(bus.v) != AIVehicle.VS_RUNNING) continue;
				if (!AIVehicle.StartStopVehicle(bus.v)) continue;
				held = {bus = bus, since = now};
				last_hold = now;
				holds++;
				break;
			}
		}
		foreach (bus in buses) {
			if (!AIVehicle.IsValidVehicle(bus.v)) continue;
			if (held == null && "stall" in bus && now >= bus.stall) {
				delete bus.stall;
				if (AIVehicle.GetState(bus.v) == AIVehicle.VS_RUNNING && AIVehicle.StartStopVehicle(bus.v)) {
					held = {bus = bus, since = now};
					holds++;
				}
			}
			local order = AIOrder.ResolveOrderPosition(bus.v, AIOrder.ORDER_CURRENT);
			if (order != bus.order) {
				bus.order = order;
				bus.trips++;
			}
			local tile = AIVehicle.GetLocation(bus.v);
			if (tile != bus.tile) {
				bus.tile = tile;
				bus.since = now;
				if (tile in bends && !OnTile(bends[tile])) {
					local straight = bends[tile];
					local changed = AIRoad.IsDriveThroughRoadStationTile(straight) ? AIRoad.RemoveRoadStation(straight)
						: AIRoad.BuildDriveThroughRoadStation(straight, tile, AIRoad.ROADVEHTYPE_BUS, AIStation.STATION_NEW);
					if (changed) bend_changes++;
				}
				/* A trip apart too, since a turn asked in a lit box waits until past it and would turn every slow loop short of its stop. */
				local trip_apart = bus.gap < 1500 || bus.trips > bus.turn_trip;
				if (tile in joints && bus.turns < bus.cap && now - bus.turned > bus.gap && trip_apart && AIVehicle.ReverseVehicle(bus.v)) {
					bus.turns++;
					bus.turned = now;
					bus.turn_trip = bus.trips;
					if (turn_hold >= 0 && bus.name.slice(-5) == ":semi") bus.stall <- now + turn_hold + 5 * (bus.turns % 4);
				}
			} else if (AIVehicle.GetState(bus.v) != AIVehicle.VS_RUNNING) {
				/* Loading or broken down is no stand, so the clock starts when it runs again. */
				bus.since = now;
			} else if (now - bus.since > stuck_ticks) {
				Log("stuck " + bus.name + " " + AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile));
				bus.since = now;
			}
		}
		if (now - last_report > 2000) {
			last_report = now;
			Log("bend stops " + bend_changes);
			if (long) Log("exit holds " + holds);
			local line = "trips";
			foreach (bus in buses) line += " " + bus.name + "=" + bus.trips;
			Log(line);
			if (long) {
				line = "semi turns";
				foreach (bus in buses) if (bus.name.slice(-5) == ":semi") line += " " + bus.name + "=" + bus.turns;
				Log(line);
			}
		}
		this.Sleep(5);
	}
}
