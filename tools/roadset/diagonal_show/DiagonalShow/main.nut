// Builds the straight roads, stops, depots and vehicles round the diagonal runs the console lays at fixed tiles, then
// watches them enter each run from either end, times a run against a staircase and poses vehicles for the console's
// changes. run.sh holds the run tiles.
// The scene origin comes from scene.nut, which run.sh writes. An origin below 0 only finds a clear area and logs towns.
require("scene.nut");

class DiagonalShow extends AIController {
	loaded = false;
	function Start();
	function Save() { return {scene = 1}; }
	function Load(version, data) { this.loaded = true; }
}

function Log(message) { AILog.Info("DIAG " + message); }
function T(x, y) { return AIMap.GetTileIndex(x, y); }
function Check(ok, what) {
	if (!ok) Log("fail " + what + " " + AIError.GetLastErrorString());
	return ok;
}

// The fastest buildable engine on road type @p rt: a passenger one, or an articulated one of any cargo, a semi first,
// since its trailer is a part drawn behind the tractor.
function PickEngine(rt, articulated) {
	local best = -1;
	local best_semi = false;
	foreach (engine, _ in AIEngineList(AIVehicle.VT_ROAD)) {
		if (!AIEngine.IsBuildable(engine) || AIEngine.GetRoadType(engine) != rt) continue;
		if (articulated ? !AIEngine.IsArticulated(engine) : !AICargo.HasCargoClass(AIEngine.GetCargoType(engine), AICargo.CC_PASSENGERS)) continue;
		local semi = articulated && AIEngine.GetName(engine).tolower().find("semi") != null;
		if (best != -1 && (best_semi && !semi)) continue;
		if (best == -1 || (semi && !best_semi) || AIEngine.GetMaxSpeed(engine) > AIEngine.GetMaxSpeed(best)) {
			best = engine;
			best_semi = semi;
		}
	}
	return best;
}

function TramType() {
	foreach (rt, _ in AIRoadTypeList(AIRoad.ROADTRAMTYPES_TRAM)) return rt;
	return null;
}

function Roads(parts, what) { foreach (p in parts) Check(AIRoad.BuildRoad(T(p[0], p[1]), T(p[2], p[3])), what); }

function BuildStop(tile, front, what) {
	Check(AIRoad.BuildDriveThroughRoadStation(tile, front, AIRoad.ROADVEHTYPE_BUS, AIStation.STATION_NEW), what);
}

function BuildDepot(depot, front, what) {
	Check(AIRoad.BuildRoadDepot(depot, front), what);
	Check(AIRoad.BuildRoad(depot, front), what + " road");
}

function BuildBuses(engine, depot, a, b, count, what, flags = AIOrder.OF_NONE) {
	for (local i = 0; i < count; i++) {
		local v = AIVehicle.BuildVehicle(depot, engine);
		if (!Check(AIVehicle.IsValidVehicle(v), what)) return;
		AIOrder.AppendOrder(v, a, flags);
		AIOrder.AppendOrder(v, b, flags);
		AIVehicle.SetName(v, what + " " + i);
		AIVehicle.StartStopVehicle(v);
	}
}

function Mark(marks, ax, ay, bx, by, name) { marks[T(ax, ay) + ":" + T(bx, by)] <- name; }

function Starts(name, prefix) { return name != null && name.len() >= prefix.len() && name.slice(0, prefix.len()) == prefix; }

// Whether another vehicle whose name starts with @p prefix stands within @p reach tiles of @p tile. Once @p v stops
// there, that vehicle queues behind it and the tiles round it never clear.
function OtherNear(v, prefix, tile, reach) {
	foreach (other, _ in AIVehicleList()) {
		if (other != v && Starts(AIVehicle.GetName(other), prefix) && AIMap.DistanceManhattan(AIVehicle.GetLocation(other), tile) <= reach) return true;
	}
	return false;
}

function DiagonalShow::Start() {
	if (this.loaded) while (true) this.Sleep(1000);
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	if (SCENE_X < 0) {
		foreach (town, _ in AITownList()) {
			local at = AITown.GetLocation(town);
			Log("town " + town + " " + AITown.GetName(town) + " " + AIMap.GetTileX(at) + "," + AIMap.GetTileY(at) + " houses " + AITown.GetHouseCount(town));
		}
		return;
	}
	local x = SCENE_X;
	local y = SCENE_Y;
	Log("ready");
	// The console lays the runs. The last tile of the pair's second run shows they are down.
	while (!AITile.HasTransportType(T(x + 7, y + 20), AITile.TRANSPORT_ROAD)) this.Sleep(10);

	// Run A, E-W: from (x+10, y+2) to (x+6, y+5), joined north up column x+10 and south down column x+6.
	Roads([[x + 10, y - 4, x + 10, y + 2], [x + 6, y + 5, x + 6, y + 11]], "run A roads");
	// Run B, N-S: from (x+20, y+2) to (x+24, y+6), joined north up column x+20 and east along row y+6.
	Roads([[x + 20, y - 4, x + 20, y + 2], [x + 24, y + 6, x + 31, y + 6]], "run B roads");
	// Spur G: from stop G1 down column x+18 onto a run whose end (x+15, y+12) joins column x+15 to stop G2. The console
	// takes that end piece up under a bus posed before it and lays it again under another, so the run ends open between.
	// Tram W shares column x+18 down to the tile before the run.
	Roads([[x + 18, y + 5, x + 18, y + 10], [x + 15, y + 12, x + 15, y + 14]], "spur G roads");
	// Line T drives run T and line S the same trip on a staircase: down a column, 4 tiles west and 3 south, down a column.
	Roads([[x + 24, y + 9, x + 24, y + 16], [x + 20, y + 19, x + 20, y + 27]], "line T roads");
	Roads([[x + 32, y + 9, x + 32, y + 16], [x + 32, y + 16, x + 31, y + 16], [x + 31, y + 16, x + 31, y + 17], [x + 31, y + 17, x + 30, y + 17],
			[x + 30, y + 17, x + 30, y + 18], [x + 30, y + 18, x + 29, y + 18], [x + 29, y + 18, x + 29, y + 19], [x + 29, y + 19, x + 28, y + 19],
			[x + 28, y + 19, x + 28, y + 27]], "line S roads");
	// The pair: the first run ends north on column x+10 and the second on (x+11, y+16), looped to it and run on east
	// to stop D1. Both end south on (x+6, y+20), whose road runs south.
	Roads([[x + 10, y + 10, x + 10, y + 16], [x + 10, y + 16, x + 11, y + 16], [x + 11, y + 16, x + 11, y + 15], [x + 11, y + 15, x + 10, y + 15],
			[x + 11, y + 16, x + 16, y + 16], [x + 6, y + 19, x + 6, y + 26], [x + 7, y + 20, x + 6, y + 20]], "pair roads");
	// Run V: an E-W run from (x+3, y+16) to (x, y+18) turns at a right angle into an N-S run from (x, y+19) to
	// (x+3, y+21), joined north and south along column x+3.
	Roads([[x + 3, y + 8, x + 3, y + 16], [x + 3, y + 21, x + 3, y + 29]], "run V roads");
	// Block L, rows y+48 on: lone piece P at (x+2, y+53) between column x+2 and row y+53, whose tile Q (x+1, y+53) the AI
	// bulldozes and the console lays as a piece, so P turns into a run's end, then a piece open at Q. A detour down
	// column x+1 and round row y+56 keeps L2 in reach.
	local r = y + 48;
	Roads([[x + 2, r, x + 2, r + 5], [x - 3, r + 5, x + 2, r + 5], [x + 1, r + 5, x + 1, r + 8], [x + 1, r + 8, x - 3, r + 8],
			[x - 3, r + 8, x - 3, r + 5]], "block L roads");
	BuildStop(T(x + 2, r + 1), T(x + 2, r + 2), "stop L1");
	BuildStop(T(x - 2, r + 5), T(x - 1, r + 5), "stop L2");
	BuildDepot(T(x + 3, r), T(x + 2, r), "depot L");
	// Block M: lone pair S at (x+12, y+51) in a ring, its upper piece west to north and its lower east to south.
	Roads([[x + 12, r, x + 12, r + 3], [x + 8, r + 3, x + 12, r + 3], [x + 12, r + 3, x + 16, r + 3], [x + 12, r + 3, x + 12, r + 7],
			[x + 12, r, x + 16, r], [x + 16, r, x + 16, r + 3], [x + 8, r + 7, x + 12, r + 7], [x + 8, r + 3, x + 8, r + 7]], "block M roads");
	BuildStop(T(x + 14, r), T(x + 15, r), "stop M1");
	BuildStop(T(x + 10, r + 7), T(x + 11, r + 7), "stop M2");
	BuildDepot(T(x + 13, r - 1), T(x + 13, r), "depot M");
	BuildStop(T(x + 10, y - 2), T(x + 10, y - 1), "stop A1");
	BuildStop(T(x + 6, y + 9), T(x + 6, y + 10), "stop A2");
	BuildStop(T(x + 20, y - 2), T(x + 20, y - 1), "stop B1");
	BuildStop(T(x + 28, y + 6), T(x + 29, y + 6), "stop B2");
	BuildStop(T(x + 10, y + 12), T(x + 10, y + 13), "stop C1");
	BuildStop(T(x + 6, y + 23), T(x + 6, y + 24), "stop C2");
	BuildStop(T(x + 14, y + 16), T(x + 15, y + 16), "stop D1");
	BuildStop(T(x + 3, y + 10), T(x + 3, y + 11), "stop V1");
	BuildStop(T(x + 3, y + 26), T(x + 3, y + 27), "stop V2");
	BuildDepot(T(x + 11, y - 4), T(x + 10, y - 4), "depot A");
	BuildDepot(T(x + 21, y - 4), T(x + 20, y - 4), "depot B");
	BuildDepot(T(x + 11, y + 10), T(x + 10, y + 10), "depot C");
	BuildDepot(T(x + 7, y + 25), T(x + 6, y + 25), "depot P");
	BuildDepot(T(x + 4, y + 8), T(x + 3, y + 8), "depot V");
	BuildStop(T(x + 18, y + 8), T(x + 18, y + 9), "stop G1");
	BuildStop(T(x + 18, y + 6), T(x + 18, y + 7), "stop W1");
	BuildStop(T(x + 15, y + 14), T(x + 15, y + 13), "stop G2");
	BuildDepot(T(x + 19, y + 7), T(x + 18, y + 7), "depot G");
	BuildStop(T(x + 24, y + 10), T(x + 24, y + 11), "stop T1");
	BuildStop(T(x + 20, y + 26), T(x + 20, y + 25), "stop T2");
	BuildDepot(T(x + 25, y + 9), T(x + 24, y + 9), "depot T");
	BuildStop(T(x + 32, y + 10), T(x + 32, y + 11), "stop S1");
	BuildStop(T(x + 28, y + 26), T(x + 28, y + 25), "stop S2");
	BuildDepot(T(x + 33, y + 9), T(x + 32, y + 9), "depot S");
	local tram = TramType();
	if (tram == null) {
		Log("fail no tram type");
	} else {
		AIRoad.SetCurrentRoadType(tram);
		Roads([[x + 18, y + 5, x + 18, y + 9]], "tram W track");
		BuildDepot(T(x + 17, y + 5), T(x + 18, y + 5), "tram depot W");
		AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	}

	local engine = PickEngine(AIRoad.ROADTYPE_ROAD, false);
	if (engine == -1) { Log("fail no bus"); return; }
	Log("bus " + AIEngine.GetName(engine) + " " + AIEngine.GetMaxSpeed(engine) + " km/h");
	BuildBuses(engine, T(x + 11, y - 4), T(x + 10, y - 2), T(x + 6, y + 9), 2, "A");
	BuildBuses(engine, T(x + 21, y - 4), T(x + 20, y - 2), T(x + 28, y + 6), 2, "B");
	BuildBuses(engine, T(x + 11, y + 10), T(x + 10, y + 12), T(x + 6, y + 23), 3, "C");
	// Line D's shortest way between D1 and C2 is the pair's second run, so both of the pair's runs carry buses.
	BuildBuses(engine, T(x + 11, y + 10), T(x + 14, y + 16), T(x + 6, y + 23), 2, "D");
	BuildBuses(engine, T(x + 19, y + 7), T(x + 18, y + 8), T(x + 15, y + 14), 2, "G");
	BuildBuses(engine, T(x + 4, y + 8), T(x + 3, y + 10), T(x + 3, y + 26), 2, "V");
	BuildBuses(engine, T(x + 3, y + 48), T(x + 2, y + 49), T(x - 2, y + 53), 3, "L");
	BuildBuses(engine, T(x + 13, y + 47), T(x + 14, y + 48), T(x + 10, y + 55), 3, "M");
	BuildBuses(engine, T(x + 25, y + 9), T(x + 24, y + 10), T(x + 20, y + 26), 1, "T", AIOrder.OF_NON_STOP_INTERMEDIATE);
	BuildBuses(engine, T(x + 33, y + 9), T(x + 32, y + 10), T(x + 28, y + 26), 1, "S", AIOrder.OF_NON_STOP_INTERMEDIATE);
	// Line R runs articulated vehicles between depots C and P, over both carriageways of the pair.
	local semi = PickEngine(AIRoad.ROADTYPE_ROAD, true);
	if (semi == -1) {
		Log("fail no articulated road vehicle");
	} else {
		Log("articulated " + AIEngine.GetName(semi));
		BuildBuses(semi, T(x + 11, y + 10), T(x + 11, y + 10), T(x + 7, y + 25), 2, "R");
	}
	if (tram != null) {
		local tram_engine = PickEngine(tram, false);
		if (tram_engine == -1) {
			Log("fail no tram");
		} else {
			Log("tram " + AIEngine.GetName(tram_engine));
			BuildBuses(tram_engine, T(x + 17, y + 5), T(x + 18, y + 6), T(x + 18, y + 8), 1, "W", AIOrder.OF_NON_STOP_INTERMEDIATE);
		}
	}
	Log("built");

	// The steps each way between every end piece that spreads its bend into a straight and that straight's bent half,
	// and onto each carriageway of the pair.
	local marks = {};
	foreach (spread in [[10, 2, 10, 1, "A north"], [6, 5, 6, 6, "A south"], [20, 2, 20, 1, "B north"], [24, 6, 25, 6, "B east"],
			[15, 12, 15, 13, "G south"], [24, 16, 24, 15, "T north"], [20, 19, 20, 20, "T south"], [3, 16, 3, 15, "V north"],
			[3, 21, 3, 22, "V south"]]) {
		Mark(marks, x + spread[2], y + spread[3], x + spread[0], y + spread[1], "spread " + spread[4] + " in");
		Mark(marks, x + spread[0], y + spread[1], x + spread[2], y + spread[3], "spread " + spread[4] + " out");
	}
	Mark(marks, x + 10, y + 15, x + 10, y + 16, "pair 1 from north");
	Mark(marks, x + 6, y + 20, x + 6, y + 19, "pair 1 from south");
	Mark(marks, x + 11, y + 16, x + 10, y + 16, "pair 2 from north");
	Mark(marks, x + 6, y + 20, x + 7, y + 20, "pair 2 from south");
	Mark(marks, x, y + 18, x, y + 19, "V corner south");
	Mark(marks, x, y + 19, x, y + 18, "V corner north");
	Mark(marks, x + 2, y + 52, x + 2, y + 53, "L onto the piece");
	Mark(marks, x + 1, y + 53, x + 2, y + 53, "L back onto the piece");
	Mark(marks, x + 11, y + 51, x + 12, y + 51, "M upper");
	Mark(marks, x + 13, y + 51, x + 12, y + 51, "M lower");
	local counts = {};
	foreach (_, name in marks) counts[name] <- 0;
	// A G bus that came onto (x+16, y+12) from (x+16, y+11) and went back there turned on it.
	counts["G turned back"] <- 0;
	// In February the console's piece on the pair's (x+9, y+16) goes, so a bus north onto (x+9, y+17) from (x+8, y+17)
	// meets the upper carriageway's open end and turns across the median onto the lower one, out to (x+9, y+18).
	counts["pair turned"] <- 0;
	counts["late median turns"] <- 0;
	// Line R's articulated vehicles turn back every 500 ticks wherever they may, on pieces, at caps and on straights,
	// so a turn shorter than the parts' spacing never leaves a part behind.
	counts["R reversed"] <- 0;
	local r_reversed_at = {};
	local pair_gap = T(x + 9, y + 16);
	local pair_opened = false;
	local pair_closed_at = null;
	local prior = {};
	// Section times of line T's run and line S's staircase, from the step onto the first tile to the step off the last.
	local time_from = {};
	local time_to = {};
	foreach (line in [["T", 24, 20], ["S", 32, 28]]) {
		time_from[T(x + line[1], y + 15) + ":" + T(x + line[1], y + 16)] <- line[0] + " south";
		time_to[T(x + line[2], y + 19) + ":" + T(x + line[2], y + 20)] <- line[0] + " south";
		time_from[T(x + line[2], y + 20) + ":" + T(x + line[2], y + 19)] <- line[0] + " north";
		time_to[T(x + line[1], y + 16) + ":" + T(x + line[1], y + 15)] <- line[0] + " north";
	}
	local timing = {};
	local time_sum = {};
	local time_count = {};
	foreach (_, name in time_from) { time_sum[name] <- 0; time_count[name] <- 0; }
	local last = {};
	// A running vehicle that keeps its tile this long has stuck.
	local moved_at = {};
	local stuck = {};
	local next_report = AIController.GetTick() + 2000;
	// Bus A 0 stops on run A's (x+8, y+3) for the console's month 2 changes under it, and starts again in April.
	local posed = null;
	local pose_tile = T(x + 8, y + 3);
	// A G bus stops on spur G's (x+16, y+12) before the end piece the console takes up on 1 March, and runs on to its
	// open end. Another stops there in March for the piece laid again on 1 April, and both run on from the 2nd.
	local spur_in = T(x + 16, y + 11);
	local spur_end = T(x + 16, y + 12);
	local spur_posed = null;
	local spur_phase = 0;
	// A C or D bus held on the pair's (x+9, y+17) for 1500 ticks queues the buses behind it.
	local held = null;
	local held_at = 0;
	// Reversals: a B bus on run B's (x+22, y+4), and a bus on the pair's (x+9, y+17), which one-way refuses.
	// A pair's single tiles belong to its carriageways, so they refuse a reverse as its pair tiles do.
	local reversals = [[T(x + 22, y + 4), "B ", false], [T(x + 9, y + 17), "C ", false],
			[T(x + 9, y + 16), "C ", false], [T(x + 9, y + 16), "D ", false], [T(x + 10, y + 17), "C ", false], [T(x + 10, y + 17), "D ", false]];
	// An L bus stops on P from the 15th of February and of March, once no other L bus is near enough to queue on Q
	// behind it. The AI then bulldozes Q, which leaves P open at Q under it in March. The console lays Q on
	// the 1st, a piece in March and a straight in April, and the bus runs on from the 2nd.
	local lone_p = T(x + 2, y + 53);
	local lone_q = T(x + 1, y + 53);
	local lone_posed = null;
	local lone_phase = 0;
	while (true) {
		while (AIEventController.IsEventWaiting()) {
			local event = AIEventController.GetNextEvent();
			if (event.GetEventType() != AIEvent.ET_VEHICLE_LOST) continue;
			Log("lost " + AIVehicle.GetName(AIEventVehicleLost.Convert(event).GetVehicleID()) + " in month " + AIDate.GetMonth(AIDate.GetCurrentDate()));
		}
		local now = AIController.GetTick();
		foreach (v, _ in AIVehicleList()) {
			local tile = AIVehicle.GetLocation(v);
			local entered_last = v in moved_at ? moved_at[v] : now;
			if (pair_opened && pair_closed_at == null && AITile.HasTransportType(pair_gap, AITile.TRANSPORT_ROAD)) pair_closed_at = now;
			if (!(v in last) || last[v] != tile) {
				moved_at[v] <- now;
				if (v in stuck) delete stuck[v];
			} else if (AIVehicle.GetState(v) == AIVehicle.VS_RUNNING && now - moved_at[v] > 2000 && !(v in stuck)) {
				stuck[v] <- true;
				Log("stuck " + AIVehicle.GetName(v) + " " + AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile));
			}
			local name = AIVehicle.GetName(v);
			local month = AIDate.GetMonth(AIDate.GetCurrentDate());
			if (v in last && last[v] != tile) {
				local key = last[v] + ":" + tile;
				if (key in marks) counts[marks[key]]++;
				if (v in prior && prior[v] == spur_in && last[v] == spur_end && tile == spur_in) counts["G turned back"]++;
				if ((Starts(name, "C ") || Starts(name, "D ")) && v in prior && prior[v] == T(x + 8, y + 17) && last[v] == T(x + 9, y + 17) && tile == T(x + 9, y + 18)) {
					// A turn that began on the pair tile after the console laid the gap again crossed a median mid-run.
					local late = pair_closed_at != null && entered_last > pair_closed_at;
					counts[late ? "late median turns" : "pair turned"]++;
					if (late) Log("late median turn " + name + " at tick " + now);
				}
				prior[v] <- last[v];
				if (key in time_from) timing[v] <- [time_from[key], now];
				if (key in time_to && v in timing && timing[v][0] == time_to[key]) {
					time_sum[timing[v][0]] += now - timing[v][1];
					time_count[timing[v][0]]++;
					delete timing[v];
				}
				local running = AIVehicle.GetState(v) == AIVehicle.VS_RUNNING;
				local posing = (spur_phase == 0 && month < 3) || (spur_phase == 2 && month == 3 && counts["G turned back"] > 0);
				if (posing && running && Starts(name, "G ") && last[v] == spur_in && tile == spur_end) {
					Check(AIVehicle.StartStopVehicle(v), "pose " + name);
					spur_posed = v;
					spur_phase++;
					Log("posed " + name + " on " + (x + 16) + "," + (y + 12));
				}
				if (held == null && month >= 2 && running && (Starts(name, "C ") || Starts(name, "D ")) && last[v] == T(x + 10, y + 17) && tile == T(x + 9, y + 17)) {
					Check(AIVehicle.StartStopVehicle(v), "hold " + name);
					held = v;
					held_at = now;
					Log("held " + name + " on the pair");
				}
			}
			if (lone_posed == null && (lone_phase == 0 || lone_phase == 2) && month == 2 + lone_phase / 2 && AIDate.GetDayOfMonth(AIDate.GetCurrentDate()) >= 15 &&
					Starts(name, "L ") && tile == lone_p && last[v] != tile && AIVehicle.GetState(v) == AIVehicle.VS_RUNNING &&
					!OtherNear(v, "L ", lone_p, 3)) {
				Check(AIVehicle.StartStopVehicle(v), "pose " + name);
				lone_posed = v;
				lone_phase++;
				Log("posed " + name + " on the lone piece");
			}
			last[v] <- tile;
			foreach (r in reversals) {
				if (r[2] || month < 3 || tile != r[0] || !Starts(name, r[1]) || AIVehicle.GetState(v) != AIVehicle.VS_RUNNING) continue;
				r[2] = true;
				Log("reverse " + name + " on " + AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile) + " " + (AIVehicle.ReverseVehicle(v) ? "ok" : "refused"));
			}
			if (Starts(name, "R ") && AIVehicle.GetState(v) == AIVehicle.VS_RUNNING && !(v in r_reversed_at)) r_reversed_at[v] <- now;
			if (Starts(name, "R ") && AIVehicle.GetState(v) == AIVehicle.VS_RUNNING && now - r_reversed_at[v] > 500) {
				r_reversed_at[v] <- now;
				if (AIVehicle.ReverseVehicle(v)) counts["R reversed"]++;
			}
			if (posed == null && AIVehicle.GetName(v) == "A 0" && tile == pose_tile && AIVehicle.GetState(v) == AIVehicle.VS_RUNNING) {
				Check(AIVehicle.StartStopVehicle(v), "pose A 0");
				posed = v;
				Log("posed A 0 on " + (x + 8) + "," + (y + 3));
			}
		}
		local month = AIDate.GetMonth(AIDate.GetCurrentDate());
		local day = AIDate.GetDayOfMonth(AIDate.GetCurrentDate());
		// The bulldozer waits for the tile to be clear of vehicles.
		if (!pair_opened && month == 2 && AITile.DemolishTile(pair_gap)) {
			pair_opened = true;
			Log("opened the pair's upper carriageway at " + (x + 9) + "," + (y + 16));
		}
		if (posed != null && AIVehicle.GetState(posed) == AIVehicle.VS_STOPPED && month >= 4) {
			Check(AIVehicle.StartStopVehicle(posed), "restart A 0");
			moved_at[posed] <- AIController.GetTick();
			Log("restarted A 0");
		}
		// The console's changes run on the 1st, so the posed G bus waits for the 2nd.
		if ((spur_phase == 1 && month >= 3 && day >= 2) || (spur_phase == 3 && month >= 4 && day >= 2)) {
			Check(AIVehicle.StartStopVehicle(spur_posed), "restart " + AIVehicle.GetName(spur_posed));
			moved_at[spur_posed] <- now;
			spur_phase++;
			Log("restarted " + AIVehicle.GetName(spur_posed));
		}
		if (held != null && held_at != 0 && now - held_at >= 1500) {
			Check(AIVehicle.StartStopVehicle(held), "release " + AIVehicle.GetName(held));
			moved_at[held] <- now;
			held_at = 0;
			Log("released " + AIVehicle.GetName(held));
		}
		if ((lone_phase == 1 || lone_phase == 3) && lone_posed != null && AIVehicle.GetState(lone_posed) == AIVehicle.VS_STOPPED &&
				AITile.HasTransportType(lone_q, AITile.TRANSPORT_ROAD) && day < 28 && month == (lone_phase == 1 ? 2 : 3) && AITile.DemolishTile(lone_q)) {
			Log("bulldozed Q in month " + month);
		}
		if ((lone_phase == 1 && month == 3 && day >= 2) || (lone_phase == 3 && month == 4 && day >= 2)) {
			Check(AIVehicle.StartStopVehicle(lone_posed), "restart " + AIVehicle.GetName(lone_posed));
			moved_at[lone_posed] <- now;
			lone_posed = null;
			lone_phase++;
			Log("restarted the lone piece's bus");
		}
		if (now >= next_report) {
			local line = "moves stuck " + stuck.len();
			foreach (name, count in counts) line += ", " + name + " " + count;
			Log(line);
			local times = "times";
			foreach (name, count in time_count) times += ", " + name + " " + count + " runs " + (count == 0 ? "-" : (time_sum[name] / count)) + " ticks";
			Log(times);
			next_report += 2000;
		}
		this.Sleep(1);
	}
}
