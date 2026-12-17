// Line making, shared by every role. A record holds what the AI planned for one line, so upkeep can rebuild a stop where
// it stood and check its route: {line, town, kind ("bus", "tram", "coach", "train", "truck"), depot, stops (tiles in
// call order), rt, engine, headway, cargo, wagon (a train's wagon model or -1), town2 (a link's far town), ends (a
// freight line's producer and taker), ends_at (their location tiles), want (the chain a freight line serves), depth
// (links between it and the chain's store), path (the route tiles a link, freight line or tram laid, empty when the
// line came from the map), key (the plan step that made it, null on a line read back from the map)}.

const HEADWAY_MINUTES = 20;
// Departures run from 05:30 to 23:00 on a Headway line, against the Fleet default of 06:00 to 22:00.
const HEADWAY_OPEN = 330;
const HEADWAY_CLOSE = 1380;

function NewRecord(town, kind, rt, cargo) {
	return {line = AILine.LINE_INVALID, town = town, kind = kind, depot = -1, stops = [], rt = rt, engine = -1,
		headway = false, cargo = cargo, wagon = -1, town2 = -1, ends = null, ends_at = null, want = null, depth = 0, path = [], key = null,
		replanned = false};
}

function RecordName(record) {
	if (record.town == -1 || !AITown.IsValidTown(record.town)) return record.kind + " line " + record.line;
	local name = AITown.GetName(record.town);
	if (record.town2 != -1 && AITown.IsValidTown(record.town2)) name += "-" + AITown.GetName(record.town2);
	if (record.kind == "truck") return name + " " + AICargo.GetCargoLabel(record.cargo) + " truck";
	return name + " " + record.kind;
}

// The order flags of @p record's stop @p index: a freight line waits for a full load at its producer and loads
// nothing where it delivers.
function StopFlags(record, index) {
	local flags = AIOrder.OF_NON_STOP_INTERMEDIATE;
	if (record.kind != "truck") return flags;
	if (index == 0) return flags | AIOrder.OF_FULL_LOAD_ANY;
	return flags | AIOrder.OF_NO_LOAD;
}

// Buy a vehicle for @p record's line at its depot, put it on the line and start it. Returns whether it runs.
function AddLineVehicle(record) {
	local engine = LineEngine(record);
	if (engine == -1) {
		Log("no engine for " + RecordName(record));
		return false;
	}
	local v = BuildLineVehicle(record, engine);
	if (!AIVehicle.IsValidVehicle(v)) {
		Log("buy refused " + RecordName(record) + " " + LastError());
		return false;
	}
	if (!AILine.AddVehicle(record.line, v)) {
		Log("join refused " + RecordName(record) + " " + LastError());
		AIVehicle.SellVehicle(v);
		return false;
	}
	AIVehicle.StartStopVehicle(v);
	return true;
}

// The line of @p record: a first vehicle with the stops as orders, made a line, then @p count vehicles in all. A
// there and back @p shape runs the way back, and a Headway record its interval and window. Returns whether it stands.
function MakeRecordLine(record, count, shape) {
	local engine = LineEngine(record);
	if (engine == -1) {
		Log("no engine for " + RecordName(record));
		return false;
	}
	local v = BuildLineVehicle(record, engine);
	if (!AIVehicle.IsValidVehicle(v)) {
		Log("buy refused " + RecordName(record) + " " + LastError());
		return false;
	}
	foreach (k, tile in record.stops) AIOrder.AppendOrder(v, tile, StopFlags(record, k));
	local line = AILine.MakeLine(v);
	if (!AILine.IsValidLine(line)) {
		Log("line refused " + RecordName(record) + " " + LastError());
		AIVehicle.SellVehicle(v);
		return false;
	}
	record.line = line;
	AIGroup.SetName(AILine.GetGroup(line), RecordName(record));
	if (shape == AILine.SHAPE_THERE_AND_BACK && !AILine.SetShape(line, shape, false)) Log("shape refused " + RecordName(record) + " " + LastError());
	if (record.headway) {
		AILine.SetTimetableMode(line, AILine.TM_HEADWAY, HEADWAY_MINUTES);
		AILine.SetWindow(line, HEADWAY_OPEN, HEADWAY_CLOSE);
	}
	AIVehicle.StartStopVehicle(v);
	for (local k = 1; k < count; k++) AddLineVehicle(record);
	local mode = AILine.GetTimetableMode(line) == AILine.TM_HEADWAY ? "headway" : "fleet";
	local tiles = "";
	foreach (tile in record.stops) tiles += " " + Where(tile);
	Log("line " + line + " " + RecordName(record) + " vehicles " + AILine.GetVehicleCount(line) + " engine " +
		AIEngine.GetName(engine) + " " + mode + " stops" + tiles);
	return true;
}

// A record for @p line read back from the map, for a line no saved record names: its stops' tiles, its kind and cargo
// from a vehicle on it, and the towns of its first and last stops. A freight line's ends stay unknown, so no closure drops it.
function RecordFromLine(line, passengers) {
	local record = NewRecord(-1, "bus", -1, passengers);
	record.line = line;
	for (local k = 0; k < AILine.GetStopCount(line); k++) {
		local station = AILine.GetStop(line, k);
		if (AIStation.IsValidStation(station)) record.stops.append(AIStation.GetLocation(station));
	}
	record.headway = AILine.GetTimetableMode(line) == AILine.TM_HEADWAY;
	local members = AIVehicleList_Group(AILine.GetGroup(line));
	// With no vehicle the kind is unknown, so the record names no town and stands in for no plan's line.
	if (members.IsEmpty() || record.stops.len() == 0) return record;
	local v = members.Begin();
	record.engine = AIVehicle.GetEngineType(v);
	local first = record.stops[0];
	local last = record.stops[record.stops.len() - 1];
	record.town = AITile.GetClosestTown(first);
	if (AIVehicle.GetVehicleType(v) == AIVehicle.VT_RAIL) {
		record.kind = "train";
		record.rt = AIRail.GetRailType(first);
		record.town2 = AITile.GetClosestTown(last);
		if (AIVehicle.GetNumWagons(v) > 1) record.wagon = AIVehicle.GetWagonEngineType(v, AIVehicle.GetNumWagons(v) - 1);
		record.depot = OurRailDepotNear(first, 8);
		return record;
	}
	record.rt = AIVehicle.GetRoadType(v);
	if (AIVehicle.GetCapacity(v, passengers) <= 0) {
		record.kind = "truck";
		foreach (cargo, _ in AICargoList()) if (AIVehicle.GetCapacity(v, cargo) > 0) record.cargo = cargo;
	} else if (AIRoad.GetRoadTramType(record.rt) == AIRoad.ROADTRAMTYPES_TRAM) {
		record.kind = "tram";
	} else if (AITile.GetClosestTown(last) != record.town) {
		record.kind = "coach";
		record.town2 = AITile.GetClosestTown(last);
	}
	record.depot = OurDepotNear(first, 30, record.rt);
	return record;
}
