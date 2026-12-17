// Every line it logs starts with DEEPBAYSHOW, so run.sh and shots.py read the results and the scene from the run log.
// It builds yards, dead-end bus and truck stops 1 to 4 tiles deep off a street, in four rows, each a straight road
// along x with yards below it, opening up onto it, and a depot across the street from each yard stop:
// - the scene, for the screenshots: truck yards 1 to 4 deep and 2 bays wide, bus yards 2 and 3 deep.
// - the hold row: one-bay yards 1 to 4 deep each for semis, box trucks and buses alone.
// - the turn row: a semi and a bus standing at the heads of two yards on a full load, with box trucks, a semi and
//   buses calling at them behind it and at empty yards on plain orders, so each turns where it loaded.
// - the refusal row: inputs chosen to break the yard rules, each logged as a "try" line, ok or refused.
// Each yard stop is filled with vehicles on a full load that never comes, one at a time, until one fails to start
// loading: its count is the stop's hold, and the one that did not fit goes home and is sold. Last, yards off the
// streets of the only town, which grows fast, so its roads come up to their heads.
class DeepBayShow extends AIController {
	loaded = false; // a loaded game holds the scene already, and the screenshots step it alike in every build
	fills = null;
	to_sell = null;
	function Start();
	function Save() { return {scene = 1}; }
	function Load(version, data) { this.loaded = true; }
}

const DAY = 74;
const TOWN_GAP = 24;
const CONCRETE_BEAM_BRIDGE = 1;

function Log(message) { AILog.Info("DEEPBAYSHOW " + message); }
function T(x, y) { return AIMap.GetTileIndex(x, y); }
function XY(tile) { return AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile); }

function Check(ok, what) {
	if (!ok) Log("fail " + what + " " + AIError.GetLastErrorString());
	return ok;
}

// Logs an input the yard rules weigh, with whether it was built, for run.sh to compare with what it expects.
function Try(name, ok) {
	Log("try " + name + " " + (ok ? "ok" : "refused " + AIError.GetLastErrorString()));
	return ok;
}

// The vehicle of that name from the mod's road vehicle set.
function PickEngine(name) {
	foreach (engine, _ in AIEngineList(AIVehicle.VT_ROAD)) {
		if (AIEngine.IsBuildable(engine) && AIEngine.GetRoadType(engine) == AIRoad.ROADTYPE_ROAD && AIEngine.GetName(engine) == name) return engine;
	}
	return -1;
}

function IsFlatLand(tile) {
	return AITile.IsBuildable(tile) && AITile.GetSlope(tile) == AITile.SLOPE_FLAT && !AITile.HasTreeOnTile(tile) && !AITile.IsRockTile(tile) && !AITile.IsRoughTile(tile);
}

// Flat buildable land over the box, at least TOWN_GAP tiles from every town, so no passengers come to fill the buses.
function IsClear(x0, y0, x1, y1) {
	foreach (town, _ in AITownList()) {
		if (AITile.GetDistanceManhattanToTile(T((x0 + x1) / 2, (y0 + y1) / 2), AITown.GetLocation(town)) < TOWN_GAP) return false;
	}
	for (local x = x0; x <= x1; x++) {
		for (local y = y0; y <= y1; y++) {
			if (!IsFlatLand(T(x, y))) return false;
		}
	}
	return true;
}

// The west end of a clear street @p length long with @p above rows of room above it and @p below below, or null.
function FindLand(length, above, below) {
	for (local y = 12; y < AIMap.GetMapSizeY() - 12; y += 3) {
		for (local x = 12; x < AIMap.GetMapSizeX() - length - 12; x += 3) {
			if (IsClear(x - 1, y - above, x + length, y + below)) return [x, y];
		}
	}
	return null;
}

// The west end of a clear street @p length long with room for depots above and 4-deep yards below, or null.
function FindRow(length) {
	return FindLand(length, 2, 6);
}

// Joins a yard's entry tile to the street in front of it, as the stop window does for a player.
function Connect(street, entry) {
	AIRoad.BuildRoad(street, entry);
	return Check(AIRoad.AreRoadTilesConnected(street, entry), "entry " + XY(entry));
}

// One bay of a yard: @p depth tiles below the street at row @p y0 in column @p x, opening onto it, joining
// @p station. Returns the stop's station, or -1.
function Bay(x, y0, depth, type, station) {
	for (local k = 1; k <= depth; k++) {
		if (!Check(AIRoad.BuildRoadStation(T(x, y0 + k), T(x, y0 + k - 1), type, station), "yard " + x + "," + (y0 + k))) return -1;
		station = AIStation.GetStationID(T(x, y0 + k));
	}
	if (!Connect(T(x, y0), T(x, y0 + 1))) return -1;
	return station;
}

// A yard stop of @p width bays from column @p x, with a depot across the street from its first bay. Returns
// [station, depot, stop tile], or null.
function YardStop(x, y0, width, depth, type) {
	local station = AIStation.STATION_NEW;
	for (local k = 0; k < width; k++) {
		station = Bay(x + k, y0, depth, type, station);
		if (station == -1) return null;
	}
	local depot = T(x, y0 - 1);
	if (!Check(AIRoad.BuildRoadDepot(depot, T(x, y0)), "depot " + x)) return null;
	if (!Check(AIRoad.BuildRoad(T(x, y0), depot), "depot road " + x)) return null;
	return [station, depot, T(x, y0 + 1)];
}

// Queues a fill of a yard stop: vehicles of @p engines in turn, one at a time, until one fails to start loading.
function DeepBayShow::Fill(name, stop, engines) {
	this.fills.append({name = name, depot = stop[1], tile = stop[2], engines = engines, count = 0, vehicle = -1, stalls = 0, done = false});
}

function DeepBayShow::SendNext(fill) {
	local v = AIVehicle.BuildVehicle(fill.depot, fill.engines[fill.count % fill.engines.len()]);
	if (!Check(AIVehicle.IsValidVehicle(v), "vehicle for " + fill.name)) {
		fill.done = true;
		return;
	}
	Check(AIOrder.AppendOrder(v, fill.tile, AIOrder.OF_NON_STOP_INTERMEDIATE | AIOrder.OF_FULL_LOAD_ANY), "order for " + fill.name);
	Check(AIVehicle.StartStopVehicle(v), "start for " + fill.name);
	fill.vehicle = v;
	fill.stalls = 0;
}

// Steps every queued fill until all are full: a vehicle loading counts, one standing still elsewhere for 4 days did
// not fit, and goes home to be sold.
function DeepBayShow::RunFills() {
	foreach (fill in this.fills) this.SendNext(fill);
	local open = true;
	while (open) {
		this.Sleep(DAY / 2);
		open = false;
		foreach (fill in this.fills) {
			if (fill.done) continue;
			open = true;
			local v = fill.vehicle;
			if (AIVehicle.GetState(v) == AIVehicle.VS_AT_STATION) {
				fill.count++;
				this.SendNext(fill);
				continue;
			}
			local moving = AIVehicle.GetCurrentSpeed(v) > 0 || AIVehicle.GetState(v) == AIVehicle.VS_IN_DEPOT;
			fill.stalls = moving ? 0 : fill.stalls + 1;
			if (fill.stalls < 8) continue;
			Log("hold " + fill.name + " " + fill.count + " left " + XY(AIVehicle.GetLocation(v)));
			AIOrder.RemoveOrder(v, 0);
			AIVehicle.ReverseVehicle(v);
			AIVehicle.SendVehicleToDepot(v);
			this.to_sell.append(v);
			fill.done = true;
		}
	}
}

function DeepBayShow::SellHome() {
	local left = [];
	foreach (v in this.to_sell) {
		if (AIVehicle.IsStoppedInDepot(v)) {
			AIVehicle.SellVehicle(v);
			continue;
		}
		// A depot order lost on the way leaves it wandering with no orders into yards it never leaves.
		if (!AIOrder.IsGotoDepotOrder(v, AIOrder.ORDER_CURRENT)) AIVehicle.SendVehicleToDepot(v);
		left.append(v);
	}
	this.to_sell = left;
}

// A vehicle of @p engine from @p depot calling at each stop tile in turn on plain orders.
function Cycle(depot, engine, tiles) {
	local v = AIVehicle.BuildVehicle(depot, engine);
	if (!Check(AIVehicle.IsValidVehicle(v), "cycler")) return;
	foreach (tile in tiles) Check(AIOrder.AppendOrder(v, tile, AIOrder.OF_NON_STOP_INTERMEDIATE), "cycler order");
	Check(AIVehicle.StartStopVehicle(v), "cycler start");
}

// The inputs the yard rules refuse, and those they allow, on a street at row @p y from column @p x.
function Refusals(x, y) {
	local truck = AIRoad.ROADVEHTYPE_TRUCK;
	// Grown at the head up to 4 deep, then one too many.
	local z = Bay(x + 1, y, 2, truck, AIStation.STATION_NEW);
	Try("extend_head_3", AIRoad.BuildRoadStation(T(x + 1, y + 3), T(x + 1, y + 2), truck, z));
	Try("extend_head_4", AIRoad.BuildRoadStation(T(x + 1, y + 4), T(x + 1, y + 3), truck, z));
	Try("extend_head_5", AIRoad.BuildRoadStation(T(x + 1, y + 5), T(x + 1, y + 4), truck, z));
	// Begun off the street, grown at its entry onto it, then at its head, then split by taking out a middle tile.
	Try("off_street", AIRoad.BuildRoadStation(T(x + 4, y + 2), T(x + 4, y + 1), truck, AIStation.STATION_NEW));
	local w = AIStation.GetStationID(T(x + 4, y + 2));
	Try("extend_entry", AIRoad.BuildRoadStation(T(x + 4, y + 1), T(x + 4, y), truck, w));
	Try("extend_head_after_entry", AIRoad.BuildRoadStation(T(x + 4, y + 3), T(x + 4, y + 2), truck, w));
	Try("extend_head_after_entry_4", AIRoad.BuildRoadStation(T(x + 4, y + 4), T(x + 4, y + 3), truck, w));
	Try("extend_head_after_entry_5", AIRoad.BuildRoadStation(T(x + 4, y + 5), T(x + 4, y + 4), truck, w));
	Try("remove_middle", AIRoad.RemoveRoadStation(T(x + 4, y + 2)));
	// Everything that would lead into the 4-deep head at (x + 1, y + 4) from beyond.
	Try("road_to_head", AIRoad.BuildRoad(T(x + 1, y + 7), T(x + 1, y + 4)));
	Try("road_full_beside_head", AIRoad.BuildRoadFull(T(x + 1, y + 5), T(x + 1, y + 6)));
	Try("road_away_from_head", AIRoad.BuildRoad(T(x + 1, y + 6), T(x + 1, y + 8)));
	Try("depot_into_head", AIRoad.BuildRoadDepot(T(x + 1, y + 5), T(x + 1, y + 4)));
	Try("stop_beside_head", AIRoad.BuildDriveThroughRoadStation(T(x + 1, y + 5), T(x + 1, y + 6), truck, AIStation.STATION_NEW));
	Try("yard_into_head", AIRoad.BuildRoadStation(T(x + 1, y + 5), T(x + 1, y + 6), truck, AIStation.STATION_NEW));
	Try("bridge_into_head", AIBridge.BuildBridge(AIVehicle.VT_ROAD, CONCRETE_BEAM_BRIDGE, T(x + 1, y + 5), T(x + 1, y + 9)));
	Try("drive_through_on_yard", AIRoad.BuildDriveThroughRoadStation(T(x + 1, y + 2), T(x + 1, y + 3), truck, AIStation.STATION_NEW));
	Try("oneway_on_yard", AIRoad.BuildOneWayRoad(T(x + 1, y + 1), T(x + 1, y + 3)));
	local trams = AIRoadTypeList(AIRoad.ROADTRAMTYPES_TRAM);
	if (!trams.IsEmpty()) {
		AIRoad.SetCurrentRoadType(trams.Begin());
		Try("tram_on_yard", AIRoad.BuildRoad(T(x + 1, y + 1), T(x + 1, y + 3)));
		AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	}
	// Heads that would meet a road, a stop on a road and another yard's head.
	Check(AIRoad.BuildRoadFull(T(x + 8, y + 4), T(x + 8, y + 6)), "stub");
	Bay(x + 8, y, 2, truck, AIStation.STATION_NEW);
	Try("head_meets_road", AIRoad.BuildRoadStation(T(x + 8, y + 3), T(x + 8, y + 2), truck, AIStation.GetStationID(T(x + 8, y + 1))));
	Check(AIRoad.BuildRoadFull(T(x + 11, y + 4), T(x + 11, y + 6)), "stop road");
	Check(AIRoad.BuildDriveThroughRoadStation(T(x + 11, y + 4), T(x + 11, y + 5), truck, AIStation.STATION_NEW), "stop");
	Bay(x + 11, y, 2, truck, AIStation.STATION_NEW);
	Try("head_meets_stop", AIRoad.BuildRoadStation(T(x + 11, y + 3), T(x + 11, y + 2), truck, AIStation.GetStationID(T(x + 11, y + 1))));
	Bay(x + 14, y, 2, truck, AIStation.STATION_NEW);
	Try("head_meets_head", AIRoad.BuildRoadStation(T(x + 14, y + 3), T(x + 14, y + 4), truck, AIStation.STATION_NEW));
	Bay(x + 17, y, 1, truck, AIStation.STATION_NEW);
	Try("join_other_facing", AIRoad.BuildRoadStation(T(x + 17, y + 2), T(x + 17, y + 3), truck, AIStation.GetStationID(T(x + 17, y + 1))));
}

// Tries on half pieces and yards off the street, in a row of their own since one row of every try finds no land.
function MoreRefusals(x, y) {
	local truck = AIRoad.ROADVEHTYPE_TRUCK;
	// A half piece behind a head, pointing away from it, that a slope or a level crossing would turn into a whole one.
	// A long road counts as built when any tile of it is, so these check the tile behind the head for road too.
	Bay(x + 1, y, 1, truck, AIStation.STATION_NEW);
	Check(AITile.RaiseTile(T(x + 1, y + 2), AITile.SLOPE_SE), "slope behind head");
	Try("road_away_on_slope", AIRoad.BuildRoad(T(x + 1, y + 2), T(x + 1, y + 3)) && AITile.HasTransportType(T(x + 1, y + 2), AITile.TRANSPORT_ROAD));
	AIRail.SetCurrentRailType(AIRailTypeList().Begin());
	Bay(x + 4, y, 1, truck, AIStation.STATION_NEW);
	Check(AIRoad.BuildRoad(T(x + 4, y + 2), T(x + 4, y + 3)), "half road behind head");
	Try("rail_over_half_road", AIRail.BuildRail(T(x + 3, y + 2), T(x + 4, y + 2), T(x + 5, y + 2)));
	Bay(x + 7, y, 1, truck, AIStation.STATION_NEW);
	Check(AIRail.BuildRail(T(x + 6, y + 2), T(x + 7, y + 2), T(x + 8, y + 2)), "rail behind head");
	Try("road_half_over_rail", AIRoad.BuildRoad(T(x + 7, y + 2), T(x + 7, y + 3)) && AITile.HasTransportType(T(x + 7, y + 2), AITile.TRANSPORT_ROAD));
	// Two yards opening onto each other, off the street.
	Check(AIRoad.BuildRoadStation(T(x + 10, y + 2), T(x + 10, y + 3), truck, AIStation.STATION_NEW), "yard opening away from the street");
	Try("yard_onto_yard", AIRoad.BuildRoadStation(T(x + 10, y + 3), T(x + 10, y + 2), truck, AIStation.STATION_NEW));
	// A yard whose head backs onto a tunnel portal, the tunnel running under it. A bridge head there lifts its deck
	// 1 level at most, since it shares two corners with the yard, and no yard takes a bridge that low.
	Check(AITile.LowerTile(T(x + 13, y + 2), AITile.SLOPE_SE), "portal behind head");
	Check(AITile.LowerTile(T(x + 13, y - 1), AITile.SLOPE_NW), "far portal");
	if (Check(AITunnel.BuildTunnel(AIVehicle.VT_ROAD, T(x + 13, y + 2)), "tunnel under a yard")) {
		Try("yard_over_tunnel_from_head", AIRoad.BuildRoadStation(T(x + 13, y + 1), T(x + 13, y), truck, AIStation.STATION_NEW));
	}
}

// Yards and a lay-by under road bridges 1 to 3 levels up, built before or after the bridge. A truck yard's lamps need
// 3 levels and a bus yard's shelters 2, while a lay-by keeps the drive-through stop's 1. Each try takes its own land,
// a 3-tile street with a bridge over its middle tile from 3 rows above to 5 below, its ends raised so the street and
// yard rows stay flat. A yard built under the bridge spans 3 bays, so its middle bay draws a truck yard's lamps, not
// its shed.
function BridgeRefusals() {
	local truck = AIRoad.ROADVEHTYPE_TRUCK;
	local bus = AIRoad.ROADVEHTYPE_BUS;
	local trams = AIRoadTypeList(AIRoad.ROADTRAMTYPES_TRAM);
	if (!Check(!trams.IsEmpty(), "no tram type")) return;
	// [levels up, kind, stop built first], a null kind a lay-by and "tram" a tram-only stop
	local tries = [[3, truck, false], [2, truck, false], [2, bus, false], [1, bus, false], [2, truck, true], [3, truck, true], [1, bus, true],
		[2, bus, true], [1, null, false], [2, null, false], [1, null, true], [1, "tram", false]];
	foreach (t in tries) {
		local land = FindLand(3, 5, 7);
		if (!Check(land != null, "no land for a bridge try")) return;
		local c = land[0] + 1;
		local y = land[1];
		local tram = t[1] == "tram";
		if (tram) AIRoad.SetCurrentRoadType(trams.Begin());
		Check(AIRoad.BuildRoad(T(c - 1, y), T(c + 1, y)), "bridge try street");
		foreach (end in [T(c, y - 3), T(c, y + 5)]) {
			for (local k = 1; k < t[0]; k++) Check(AITile.RaiseTile(end, AITile.SLOPE_ELEVATED), "raise " + XY(end));
		}
		local kind = t[1] == null ? "layby" : (tram ? "tram_stop" : (t[1] == truck ? "truck_yard" : "bus_yard"));
		local name = t[2] ? kind + "_then_bridge" + t[0] : "bridge" + t[0] + "_then_" + kind;
		Log("bridgetry " + name + " " + c + "," + y);
		if (t[2]) {
			if (t[1] == null) {
				if (!Check(AIRoad.BuildDriveThroughRoadStation(T(c, y), T(c + 1, y), truck, AIStation.STATION_NEW), "lay-by " + XY(T(c, y)))) return;
			} else if (Bay(c, y, 2, t[1], AIStation.STATION_NEW) == -1) {
				return;
			}
			Try(name, AIBridge.BuildBridge(AIVehicle.VT_ROAD, CONCRETE_BEAM_BRIDGE, T(c, y - 3), T(c, y + 5)));
			continue;
		}
		if (!Check(AIBridge.BuildBridge(AIVehicle.VT_ROAD, CONCRETE_BEAM_BRIDGE, T(c, y - 3), T(c, y + 5)), "bridge " + XY(T(c, y)))) return;
		if (tram) {
			Try(name, AIRoad.BuildDriveThroughRoadStation(T(c, y), T(c + 1, y), bus, AIStation.STATION_NEW));
			AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
			// Road on the tram stop would make it a lay-by, too tall for the bridge.
			Try("road_onto_tram_stop_bridge1", AIRoad.BuildRoad(T(c - 1, y), T(c + 1, y)));
		} else if (t[1] == null) {
			Try(name, AIRoad.BuildDriveThroughRoadStation(T(c, y), T(c + 1, y), truck, AIStation.STATION_NEW));
		} else if (Try(name, AIRoad.BuildRoadStation(T(c, y + 1), T(c, y), t[1], AIStation.STATION_NEW))) {
			local station = AIStation.GetStationID(T(c, y + 1));
			foreach (x in [c - 1, c + 1]) Check(AIRoad.BuildRoadStation(T(x, y + 1), T(x, y), t[1], station), "side bay " + x);
			foreach (x in [c - 1, c, c + 1]) Connect(T(x, y), T(x, y + 1));
		}
	}
}

// Up to 6 two-deep yards off the town's streets near its centre, each its own stop, opening onto the street.
function TownYards(town) {
	local centre = AITown.GetLocation(town);
	local cx = AIMap.GetTileX(centre);
	local cy = AIMap.GetTileY(centre);
	local steps = [[-1, 0], [0, 1], [1, 0], [0, -1]];
	local built = 0;
	for (local r = 2; r <= 9 && built < 6; r++) {
		for (local dx = -r; dx <= r && built < 6; dx++) {
			foreach (step in steps) {
				local dy = r - abs(dx);
				local x = cx + dx;
				local y = cy + (built % 2 == 0 ? dy : -dy);
				local front = T(x + step[0], y + step[1]);
				local head = T(x - step[0], y - step[1]);
				local behind = T(x - 2 * step[0], y - 2 * step[1]);
				if (!IsFlatLand(T(x, y)) || !IsFlatLand(head) || !IsFlatLand(behind)) continue;
				if (!AIRoad.IsRoadTile(front) || AIRoad.IsRoadStationTile(front) || AIRoad.IsRoadDepotTile(front)) continue;
				if (!AIRoad.BuildRoadStation(T(x, y), front, AIRoad.ROADVEHTYPE_TRUCK, AIStation.STATION_NEW)) continue;
				if (!AIRoad.BuildRoadStation(head, T(x, y), AIRoad.ROADVEHTYPE_TRUCK, AIStation.GetStationID(T(x, y)))) {
					AIRoad.RemoveRoadStation(T(x, y));
					continue;
				}
				Connect(front, T(x, y));
				// Scripts see a yard as a bay stop opening toward the street, whichever way it faces.
				Try("script_front_tile", AIRoad.GetRoadStationFrontTile(T(x, y)) == front && AIRoad.GetRoadStationFrontTile(head) == T(x, y) && !AIRoad.IsDriveThroughRoadStationTile(head));
				Log("townyard " + XY(T(x, y)) + " head " + XY(head));
				built++;
				break;
			}
		}
	}
	Log("townyards " + built);
}

function DeepBayShow::Start() {
	if (this.loaded) while (true) this.Sleep(1000);
	this.fills = [];
	this.to_sell = [];
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	local bus = PickEngine("Big bus");
	local semi = PickEngine("Curtainsider semi");
	local box = PickEngine("Box truck");
	Log("engines " + bus + " " + semi + " " + box);
	if (!Check(bus != -1 && semi != -1 && box != -1, "engines")) return;
	local truck = AIRoad.ROADVEHTYPE_TRUCK;
	local bustype = AIRoad.ROADVEHTYPE_BUS;

	local scene = FindRow(18);
	if (!Check(scene != null, "no land for the scene")) return;
	local sx = scene[0];
	local sy = scene[1];
	Check(AIRoad.BuildRoad(T(sx, sy), T(sx + 17, sy)), "scene road");
	// [column, bays, depth, truck]
	local scene_stops = [[1, 2, 1, true], [4, 2, 2, true], [7, 2, 3, true], [10, 2, 4, true], [13, 2, 2, false], [16, 1, 3, false]];
	foreach (s in scene_stops) {
		local stop = YardStop(sx + s[0], sy, s[1], s[2], s[3] ? truck : bustype);
		if (stop == null) return;
		this.Fill("scene_" + (s[3] ? "truck" : "bus") + s[2], stop, s[3] ? [semi, box] : [bus]);
	}
	// The box the screenshots frame: the street and its yards.
	Log("scene " + sx + "," + sy + " to " + (sx + 17) + "," + (sy + 4));

	local hold = FindRow(25);
	if (!Check(hold != null, "no land for the hold row")) return;
	Check(AIRoad.BuildRoad(T(hold[0], hold[1]), T(hold[0] + 24, hold[1])), "hold road");
	local column = 1;
	foreach (kind in [["semi", semi, truck], ["box", box, truck], ["bus", bus, bustype]]) {
		for (local depth = 1; depth <= 4; depth++) {
			local stop = YardStop(hold[0] + column, hold[1], 1, depth, kind[2]);
			if (stop == null) return;
			this.Fill(kind[0] + depth, stop, [kind[1]]);
			column += 2;
		}
	}

	local turn = FindRow(12);
	if (!Check(turn != null, "no land for the turn row")) return;
	local tx = turn[0];
	local ty = turn[1];
	Check(AIRoad.BuildRoad(T(tx, ty), T(tx + 11, ty)), "turn road");
	local p = YardStop(tx + 1, ty, 1, 4, truck);
	local q = YardStop(tx + 4, ty, 1, 2, truck);
	local r = YardStop(tx + 7, ty, 1, 3, bustype);
	local s = YardStop(tx + 10, ty, 1, 2, bustype);
	if (p == null || q == null || r == null || s == null) return;
	Log("turnrow " + tx + "," + ty);

	local refuse = FindRow(20);
	if (!Check(refuse != null, "no land for the refusal row")) return;
	Check(AIRoad.BuildRoad(T(refuse[0], refuse[1]), T(refuse[0] + 19, refuse[1])), "refusal road");
	Refusals(refuse[0], refuse[1]);
	local more = FindRow(15);
	if (!Check(more != null, "no land for the second refusal row")) return;
	Check(AIRoad.BuildRoad(T(more[0], more[1]), T(more[0] + 14, more[1])), "second refusal road");
	MoreRefusals(more[0], more[1]);
	Log("refusalrow " + refuse[0] + "," + refuse[1]);
	// After every other row, since raising the bridge ends slopes the land round them.
	BridgeRefusals();

	local towns = AITownList();
	local town = towns.Begin();
	TownYards(town);

	// The leaders stand at the heads of the turn row's yards for good, so every caller behind them loads and turns there.
	// The reefer's short tractor puts its rear part nearest the tile edge behind it, the hardest leader to queue behind.
	local reefer = PickEngine("Multi-temperature reefer semi");
	local lead_truck = AIVehicle.BuildVehicle(p[1], reefer != -1 ? reefer : semi);
	Log("lead truck " + (reefer != -1 ? "reefer" : "semi"));
	local lead_bus = AIVehicle.BuildVehicle(r[1], bus);
	Check(AIOrder.AppendOrder(lead_truck, p[2], AIOrder.OF_NON_STOP_INTERMEDIATE | AIOrder.OF_FULL_LOAD_ANY), "lead truck");
	Check(AIOrder.AppendOrder(lead_bus, r[2], AIOrder.OF_NON_STOP_INTERMEDIATE | AIOrder.OF_FULL_LOAD_ANY), "lead bus");
	AIVehicle.StartStopVehicle(lead_truck);
	AIVehicle.StartStopVehicle(lead_bus);

	this.RunFills();
	Log("fills done");
	foreach (engine in [box, box, semi]) {
		Cycle(p[1], engine, [p[2], q[2]]);
		this.Sleep(DAY * 2);
	}
	foreach (engine in [bus, bus]) {
		Cycle(r[1], engine, [r[2], s[2]]);
		this.Sleep(DAY * 2);
	}
	Log("built");
	while (true) {
		this.SellHome();
		this.Sleep(DAY * 10);
	}
}

