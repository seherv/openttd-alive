// The light's backstop cases (backstops.sh). Bay case at lit 40,40: a bay stop on the north arm, held full by a bus
// waiting for a full load, a bus from the south waits at its line past the backstop, and a bus from the east crosses. Before case at lit 40,90: a junction 39,90 on the west arm, buses waiting for a full
// load at 41,90 fill its exit, and the next, from the west, is held at the junction's edge until the backstop, its queue
// reaching back over a level crossing at 37,90, which the bus on it clears at once. Queue case
// at lit 40,140: a lorry waiting for a full load fills the yard on the north arm, a lorry from the west bound for it waits
// at its line holding no queue, and the lorry behind it, bound straight through, passes it after its blocked backstop and
// asks for its own move. Far yard case at lit 40,190: a yard one road tile past J on the north arm, filled by two lorries
// waiting for a full load and a third queued for it on the tile between, a semi from the west bound for it waits at its
// line until it fits past J, and the lorry behind it, bound straight through, passes it and asks for its own move.
// Box case at the box lit at 39,240, a straight crossing a diagonal (backstops.sh lays it): a yard on the box's
// north-east arm, filled by lorries waiting for a full load, an orderless lorry the light cannot tell the way of, let
// in as a U-turn, that ends up waiting inside J for the yard, a bus looping on the diagonal, and three buses between
// the straight's south-west arm and the diagonal's south-east one. Crossers pass the waiter once it is parked inside J,
// 90 ticks after it stops, with no conflict.
// Logs BKST lines.
class BackstopShow extends AIController {
	loaded = false;
	function Save() { return {built = true}; }
	function Load(version, data) { this.loaded = true; }
}

TRACE <- false;
function Log(message) { AILog.Info("BKST " + message); }
function T(x, y) { return AIMap.GetTileIndex(x, y); }
function Check(ok, what) {
	if (!ok) Log("fail " + what + " " + AIError.GetLastErrorString());
	return ok;
}
function Level(cx, cy, r) {
	local centre = T(cx, cy);
	while (AITile.GetMinHeight(centre) < 2) if (!Check(AITile.RaiseTile(centre, AITile.SLOPE_ELEVATED), "raise")) break;
	foreach (corner in [[-1, -1], [1, -1], [-1, 1], [1, 1]]) AITile.LevelTiles(centre, T(cx + corner[0] * (r + 2), cy + corner[1] * (r + 2)));
	for (local dx = -r - 1; dx <= r + 1; dx++) for (local dy = -r - 1; dy <= r + 1; dy++) if (AITile.HasTreeOnTile(T(cx + dx, cy + dy))) AITile.DemolishTile(T(cx + dx, cy + dy));
}
function Road(x0, y0, x1, y1, what) { return Check(AIRoad.BuildRoad(T(x0, y0), T(x1, y1)), what); }
function Stop(x, y, fx, fy, name, type = AIRoad.ROADVEHTYPE_BUS) {
	return Check(AIRoad.BuildDriveThroughRoadStation(T(x, y), T(fx, fy), type, AIStation.STATION_NEW), "stop " + name) ? T(x, y) : null;
}
function Depot(x, y, fx, fy, what) {
	local depot = T(x, y);
	if (Check(AIRoad.BuildRoadDepot(depot, T(fx, fy)), what) && Check(AIRoad.BuildRoad(T(fx, fy), depot), what + " road")) return depot;
	return null;
}
function Bus(depot, engine, orders, name, wait = false) {
	local v = AIVehicle.BuildVehicle(depot, engine);
	if (!Check(AIVehicle.IsValidVehicle(v), "bus " + name)) return null;
	foreach (i, tile in orders) AIOrder.AppendOrder(v, tile, AIOrder.OF_NON_STOP_INTERMEDIATE | (wait && i == 0 ? AIOrder.OF_FULL_LOAD_ANY : 0));
	Log("bus " + name + " " + v);
	return v;
}
function Go(v, name) {
	AIVehicle.StartStopVehicle(v);
	Log("go " + name + " tick " + AIController.GetTick());
}
function AIMonth() { return AIDate.GetMonth(AIDate.GetCurrentDate()); }
function At(v, x, y) { return AIVehicle.GetLocation(v) == T(x, y); }
function Still(v) { return AIVehicle.GetCurrentSpeed(v) == 0 && AIVehicle.GetState(v) == AIVehicle.VS_RUNNING; }
function Loading(v, x, y) { return At(v, x, y) && AIVehicle.GetState(v) == AIVehicle.VS_AT_STATION; }

function BackstopShow::Start() {
	if (this.loaded) while (true) this.Sleep(1000);
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	local pass = -1;
	foreach (cargo, _ in AICargoList()) if (AICargo.HasCargoClass(cargo, AICargo.CC_PASSENGERS)) pass = cargo;
	local engine = -1, lorry = -1, lorry2 = -1, semi = -1;
	foreach (e, _ in AIEngineList(AIVehicle.VT_ROAD)) {
		if (!AIEngine.IsBuildable(e) || AIEngine.GetRoadType(e) != AIRoad.ROADTYPE_ROAD) continue;
		local cargo = AIEngine.GetCargoType(e);
		if (AIEngine.IsArticulated(e)) {
			if (semi == -1 && AIRoad.GetRoadVehicleTypeForCargo(cargo) == AIRoad.ROADVEHTYPE_TRUCK) semi = e;
			continue;
		}
		if (engine == -1 && cargo == pass) engine = e;
		if (AIRoad.GetRoadVehicleTypeForCargo(cargo) != AIRoad.ROADVEHTYPE_TRUCK) continue;
		if (lorry == -1) lorry = e;
		else if (AIEngine.GetName(e) != AIEngine.GetName(lorry)) lorry2 = e;
	}
	// A second model stands at its own line, a frame or more off the first's.
	if (lorry2 == -1) lorry2 = lorry;
	Log("lorries " + AIEngine.GetName(lorry) + " and " + AIEngine.GetName(lorry2) + ", semi " + (semi == -1 ? "none" : AIEngine.GetName(semi)));
	// Bay case.
	Level(40, 40, 12);
	Road(28, 40, 52, 40, "bay main");
	Road(40, 40, 40, 52, "bay south arm");
	local bay = T(40, 39);
	Check(AIRoad.BuildRoadStation(bay, T(40, 40), AIRoad.ROADVEHTYPE_BUS, AIStation.STATION_NEW), "bay");
	Road(40, 40, 40, 39, "bay link");
	local aw = Stop(30, 40, 31, 40, "AW"), ae = Stop(50, 40, 51, 40, "AE"), as = Stop(40, 50, 40, 51, "AS");
	local dw = Depot(29, 41, 29, 40, "bay west depot"), de = Depot(51, 41, 51, 40, "bay east depot"), ds = Depot(41, 51, 40, 51, "bay south depot");
	// Before case.
	Level(40, 90, 12);
	Road(28, 90, 52, 90, "before main");
	Road(40, 84, 40, 96, "before cross");
	Road(39, 90, 39, 93, "before junction stub");
	local bx = Stop(41, 90, 42, 90, "BX"), bw = Stop(30, 90, 31, 90, "BW"), be = Stop(50, 90, 51, 90, "BE");
	local bdw = Depot(29, 91, 29, 90, "before west depot");
	local rails = AIRailTypeList();
	if (!rails.IsEmpty()) AIRail.SetCurrentRailType(rails.Begin());
	Check(!rails.IsEmpty() && AIRail.BuildRailTrack(T(37, 90), AIRail.RAILTRACK_NW_SE), "before crossing");
	// Queue case.
	Level(40, 140, 12);
	Road(28, 140, 52, 140, "queue main");
	Road(40, 140, 40, 152, "queue south arm");
	local yard = T(40, 139);
	Check(AIRoad.BuildRoadStation(yard, T(40, 140), AIRoad.ROADVEHTYPE_TRUCK, AIStation.STATION_NEW), "queue yard");
	Road(40, 140, 40, 139, "queue yard link");
	local cw = Stop(30, 140, 31, 140, "CW", AIRoad.ROADVEHTYPE_TRUCK), ce = Stop(50, 140, 51, 140, "CE", AIRoad.ROADVEHTYPE_TRUCK);
	local cdw = Depot(29, 141, 29, 140, "queue west depot"), cde = Depot(51, 141, 51, 140, "queue east depot");
	// Far yard case.
	Level(40, 190, 12);
	Road(28, 190, 52, 190, "far main");
	Road(40, 190, 40, 202, "far south arm");
	Road(40, 190, 40, 189, "far yard road");
	local far_yard = T(40, 188);
	Check(AIRoad.BuildRoadStation(far_yard, T(40, 189), AIRoad.ROADVEHTYPE_TRUCK, AIStation.STATION_NEW), "far yard");
	Road(40, 189, 40, 188, "far yard link");
	local fw = Stop(30, 190, 31, 190, "FW", AIRoad.ROADVEHTYPE_TRUCK), fe = Stop(50, 190, 51, 190, "FE", AIRoad.ROADVEHTYPE_TRUCK);
	local fdw = Depot(29, 191, 29, 190, "far west depot"), fde = Depot(51, 191, 51, 190, "far east depot");
	// Box case, on the box backstops.sh lays, the arm past the yard cleared, as a yard takes no road beyond it.
	while (!AIRoad.IsRoadTile(T(45, 240))) this.Sleep(10);
	local box_yard = T(38, 240);
	for (local x = 34; x <= 38; x++) Check(AITile.DemolishTile(T(x, 240)), "box yard clear");
	Check(AIRoad.BuildRoadStation(box_yard, T(39, 240), AIRoad.ROADVEHTYPE_TRUCK, AIStation.STATION_NEW), "box yard");
	local en = Stop(41, 236, 41, 237, "EN"), es = Stop(38, 244, 38, 245, "ES"), ew = Stop(42, 240, 43, 240, "EW");
	local edl = Depot(44, 241, 44, 240, "box lorry depot"), edb = Depot(42, 235, 41, 235, "box bus depot");
	if (!AIStation.IsValidStation(AIStation.GetStationID(box_yard)) || en == null || es == null || edl == null || edb == null || ew == null) {
		Log("fail box scene");
		while (true) this.Sleep(1000);
	}
	if (semi == -1 || fw == null || fe == null || fdw == null || fde == null) {
		Log("fail far yard scene");
		while (true) this.Sleep(1000);
	}
	if (lorry == -1 || cw == null || ce == null || cdw == null || cde == null) {
		Log("fail queue scene");
		while (true) this.Sleep(1000);
	}
	if (engine == -1 || bay == null || aw == null || ae == null || as == null || dw == null || de == null || ds == null || bx == null || bw == null || be == null || bdw == null) {
		Log("fail scene");
		while (true) this.Sleep(1000);
	}
	local a1 = Bus(de, engine, [bay, ae], "a1", true);
	local a3 = Bus(ds, engine, [bay, as], "a3"), a4 = Bus(de, engine, [aw, ae], "a4");
	// Two buses waiting for a full load at BX, just past J, then the held one and one behind it.
	local queue = [];
	for (local i = 0; i < 6; i++) queue.append(Bus(bdw, engine, [bx, be], "b" + i, true));
	local c1 = Bus(cde, lorry, [yard, ce], "c1", true), cf = Bus(cdw, lorry, [yard, cw], "cf"), cg = Bus(cdw, lorry2, [ce, cw], "cg");
	local d1 = Bus(fde, lorry, [far_yard, fe], "d1", true), d2 = Bus(fde, lorry, [far_yard, fe], "d2", true);
	local d3 = Bus(fde, lorry, [far_yard, fe], "d3", true);
	local df = Bus(fdw, semi, [far_yard, fw], "df"), dg = Bus(fdw, semi, [fe, fw], "dg");
	// Lorries waiting for a full load fill the yard.
	local fill = [];
	for (local i = 0; i < 4; i++) fill.append(Bus(edl, lorry, [box_yard], "e" + i, true));
	local eo = Bus(edb, lorry2, [], "eo"), eb = Bus(edb, engine, [en, es], "eb");
	local cross = [];
	for (local i = 0; i < 3; i++) cross.append(Bus(edl, engine, i % 2 == 0 ? [es, ew] : [ew, es], "ec" + i));
	// Before the lights, so d1 and d2 fill both bays.
	Go(d1, "d1");
	this.Sleep(40);
	Go(d2, "d2");
	foreach (i, v in fill) {
		Go(v, "e" + i);
		this.Sleep(40);
	}
	// The lights go in on 1 February (backstops.sh).
	while (AIDate.GetMonth(AIDate.GetCurrentDate()) < 2) this.Sleep(20);
	Go(a1, "a1");
	Go(c1, "c1");
	this.Sleep(60);
	foreach (i, v in queue) {
		Go(v, "b" + i);
		this.Sleep(60);
	}
	local a3_go = false, a3_still = -1, a4_go = false, a4_tile = -1, a4_past = false, a_free = false, a3_bay = false, a3_in = false;
	local b_still = -1, b_free = false, b_past = false, rail_stand = {}, rail_longest = 0;
	local cf_go = false, cf_still = -1, cg_go_at = -1, cg_still = -1, cg_in = -1, cg_past = false, c_free = false, cf_in = false, cf_yard = false;
	local trace_n = 0;
	local cross_go = 0, cross_tick = 0, eo_go = false, eb_go = false, eo_wait = -1, eo_logged = false, eb_tile = -1, eb_cross = 0, eb_month = -1;
	local d3_go = false, d2_free = false, df_go = false, df_still = -1, dg_go_at = -1, dg_still = -1, dg_in = -1, dg_past = false, d1_free = false, d_free = false, df_in = false, df_yard = false;
	while (true) {
		local tick = AIController.GetTick();
		if (!a3_go && Loading(a1, 40, 39)) { Go(a3, "a3"); a3_go = true; }
		if (a3_go && a3_still < 0 && At(a3, 40, 40) && Still(a3)) { a3_still = tick; Log("a3 waits inside J tick " + tick); }
		if (a3_go && a3_still < 0 && At(a3, 40, 41) && Still(a3)) { a3_still = tick; Log("a3 waits at its line tick " + tick); }
		if (a3_still >= 0 && !a4_go && tick - a3_still > 100) { Go(a4, "a4"); a4_go = true; }
		if (a4_go && AIVehicle.GetLocation(a4) != a4_tile) {
			a4_tile = AIVehicle.GetLocation(a4);
			local x = AIMap.GetTileX(a4_tile);
			if (x >= 38 && x <= 42) Log("a4 at " + x + "," + AIMap.GetTileY(a4_tile) + " tick " + tick + " a3 at " + AIMap.GetTileX(AIVehicle.GetLocation(a3)) + "," + AIMap.GetTileY(AIVehicle.GetLocation(a3)));
			if (x < 39 && !a4_past) a4_past = true;
		}
		if (!a_free && !a3_in && a3_still >= 0 && At(a3, 40, 40)) { a3_in = true; Log("a3 inside J before the bay frees tick " + tick); }
		// Past the light's backstop, which keeps the room into the bay, so a3 still waits at its line.
		if (!a_free && a3_still >= 0 && ((a4_past && tick - a3_still > 700) || tick - a3_still > 12000)) {
			// To a depot, since its orders would bring it back to wait at the bay for ever.
			AIVehicle.SendVehicleToDepot(a1);
			a_free = true;
			Log("free a1 tick " + tick);
		}
		if (a_free && !a3_bay && At(a3, 40, 39)) { Log("a3 in bay tick " + tick); a3_bay = true; }
		local inside = -1;
		foreach (i, v in queue) if (At(v, 40, 90) && Still(v)) inside = i;
		foreach (i, v in queue) {
			if (!At(v, 37, 90) || !Still(v)) {
				if (i in rail_stand) delete rail_stand[i];
				continue;
			}
			if (!(i in rail_stand)) rail_stand[i] <- tick;
			if (tick - rail_stand[i] > rail_longest) rail_longest = tick - rail_stand[i];
		}
		if (b_still < 0 && inside >= 0) { b_still = tick; Log("b" + inside + " waits inside J tick " + tick); }
		if (!b_free && b_still >= 0 && tick - b_still > 300) {
			foreach (v in queue) AIVehicle.SendVehicleToDepot(v);
			b_free = true;
			Log("free the queue tick " + tick);
		}
		if (b_free && !b_past) {
			b_past = true;
			foreach (v in queue) if (AIVehicle.GetState(v) != AIVehicle.VS_IN_DEPOT) b_past = false;
			if (b_past) Log("queue in depot tick " + tick + ", longest stand on the crossing " + rail_longest + " ticks");
		}
		if (!cf_go && Loading(c1, 40, 139)) {
			Go(cf, "cf");
			cf_go = true;
			cg_go_at = tick + 60;
		}
		if (cg_go_at >= 0 && tick >= cg_go_at) { Go(cg, "cg"); cg_go_at = -1; }
		if (cf_go && cf_still < 0 && At(cf, 39, 140) && Still(cf)) { cf_still = tick; Log("cf waits at its line tick " + tick); }
		if (cf_still >= 0 && cg_still < 0 && AIMap.GetTileY(AIVehicle.GetLocation(cg)) == 140 && Still(cg)) { cg_still = tick; Log("cg waits behind cf tick " + tick); }
		if (cg_still >= 0 && cg_in < 0 && At(cg, 40, 140)) { cg_in = tick; Log("cg in J after " + (tick - cg_still) + " ticks behind cf, cf at " + AIMap.GetTileX(AIVehicle.GetLocation(cf)) + "," + AIMap.GetTileY(AIVehicle.GetLocation(cf))); }
		if (cg_in >= 0 && !cg_past && AIMap.GetTileX(AIVehicle.GetLocation(cg)) >= 42) { cg_past = true; Log("cg past J tick " + tick); }
		if (!c_free && !cf_in && cf_still >= 0 && At(cf, 40, 140)) { cf_in = true; Log("cf inside J before the yard frees tick " + tick); }
		if (!c_free && cf_still >= 0 && ((cg_past && tick - cg_in > 300) || tick - cf_still > 8000)) {
			AIOrder.SkipToOrder(c1, 1);
			c_free = true;
			Log("free c1 tick " + tick);
		}
		if (c_free && !cf_yard && At(cf, 40, 139)) { cf_yard = true; Log("cf in yard tick " + tick); }
		if (!d3_go && Loading(d1, 40, 188) && Loading(d2, 40, 188) && AIMonth() >= 2) { Go(d3, "d3"); d3_go = true; }
		// df goes once d3 queues on the tile between, before d3's blocked backstop takes it into the full yard.
		if (!df_go && d3_go && At(d3, 40, 189) && Still(d3)) {
			Log("d3 queued at 40,189 tick " + tick);
			Go(df, "df");
			df_go = true;
			dg_go_at = tick + 60;
		}
		if (dg_go_at >= 0 && tick >= dg_go_at) { Go(dg, "dg"); dg_go_at = -1; }
		if (df_go && df_still < 0 && At(df, 39, 190) && Still(df)) { df_still = tick; Log("df waits at its line tick " + tick); }
		if (df_still >= 0 && dg_still < 0 && AIMap.GetTileY(AIVehicle.GetLocation(dg)) == 190 && AIMap.GetTileX(AIVehicle.GetLocation(dg)) > 33 && Still(dg)) { dg_still = tick; Log("dg waits behind df at " + AIMap.GetTileX(AIVehicle.GetLocation(dg)) + ",190 tick " + tick); }
		if (dg_still >= 0 && dg_in < 0 && At(dg, 40, 190)) { dg_in = tick; Log("dg in J after " + (tick - dg_still) + " ticks behind df, df at " + AIMap.GetTileX(AIVehicle.GetLocation(df)) + "," + AIMap.GetTileY(AIVehicle.GetLocation(df))); }
		if (dg_in >= 0 && !dg_past && AIMap.GetTileX(AIVehicle.GetLocation(dg)) >= 42) { dg_past = true; Log("dg past J tick " + tick); }
		if (!d_free && !df_in && df_still >= 0 && At(df, 40, 190)) { df_in = true; Log("df inside J before the yard frees tick " + tick); }
		// Long enough after dg for a second backstop wait, which still keeps df out of the full yard.
		if (!d1_free && df_still >= 0 && ((dg_past && tick - dg_in > 600) || tick - df_still > 8000)) {
			AIOrder.SkipToOrder(d1, 1);
			d1_free = true;
			Log("free d1 tick " + tick);
		}
		if (d1_free && !d2_free && Loading(d2, 40, 188)) {
			AIOrder.SkipToOrder(d2, 1);
			d2_free = true;
			Log("free d2 tick " + tick);
		}
		if (d2_free && !d_free && Loading(d3, 40, 188)) {
			AIOrder.SkipToOrder(d3, 1);
			d_free = true;
			Log("free d3 tick " + tick);
		}
		if (d_free && !df_yard && At(df, 40, 188)) { df_yard = true; Log("df in yard tick " + tick); }
		if (!eb_go && AIMonth() >= 2) { Go(eb, "eb"); eb_go = true; }
		if (!eo_go && AIMonth() >= 2) {
			local loading = 0;
			foreach (v in fill) if (Loading(v, 38, 240)) loading++;
			if (loading == fill.len()) { Go(eo, "eo"); eo_go = true; }
		}
		if (eo_go && At(eo, 39, 240) && Still(eo)) {
			if (eo_wait < 0) eo_wait = tick;
			if (!eo_logged && tick - eo_wait > 200) { eo_logged = true; Log("eo waits inside J at the full yard since tick " + eo_wait); }
		} else if (!eo_logged) eo_wait = -1;
		if (eo_go && cross_go < cross.len() && tick >= cross_tick) { Go(cross[cross_go], "ec" + cross_go); cross_go++; cross_tick = tick + 90; }
		if (eb_go && AIVehicle.GetLocation(eb) != eb_tile) {
			eb_tile = AIVehicle.GetLocation(eb);
			if (eo_logged && (eb_tile == T(39, 241) || eb_tile == T(40, 239))) eb_cross++;
		}
		if (eo_logged && AIMonth() != eb_month) { eb_month = AIMonth(); Log("eb left the box " + eb_cross + " times since eo waits, month " + eb_month); }
		trace_n++;
		if (TRACE && trace_n % 20 == 0) {
			local where = "";
			local all = [a1, a3, a4, c1, cf, cg, d1, d2, df, dg, eo, eb, d3];
			all.extend(cross);
			all.extend(fill);
			all.extend(queue);
			foreach (v in all) where += " " + AIMap.GetTileX(AIVehicle.GetLocation(v)) + "," + AIMap.GetTileY(AIVehicle.GetLocation(v)) + ":" + AIVehicle.GetCurrentSpeed(v) + ":" + AIVehicle.GetState(v);
			Log("at tick " + tick + where);
		}
		this.Sleep(10);
	}
}
