// Monthly upkeep, shared by every role: rebuild removed stops, mend or drop a broken route, drop a freight line whose
// industry closed so its role can plan it again, replace aged models, add a vehicle where riders or cargo pile up, and
// sell vehicles no line holds. Nothing here judges profit.

const LINE_VEHICLE_CAP = 8;
const COMPANY_VEHICLE_CAP = 60;
const AGE_LEFT_REPLACE_DAYS = 365;

function RecordRoadType(record) {
	return record.kind == "tram" ? record.rt : (record.rt != -1 ? record.rt : TownRoadType(record.town));
}

function StopType(record) {
	return record.kind == "truck" ? AIStation.STATION_TRUCK_STOP : AIStation.STATION_BUS_STOP;
}

function VehicleKind(record) {
	return record.kind == "truck" ? AIRoad.ROADVEHTYPE_TRUCK : AIRoad.ROADVEHTYPE_BUS;
}

function LineStations(line) {
	local stations = [];
	for (local k = 0; k < AILine.GetStopCount(line); k++) stations.append(AILine.GetStop(line, k));
	return stations;
}

function FirstMember(line) {
	local members = AIVehicleList_Group(AILine.GetGroup(line));
	return members.IsEmpty() ? -1 : members.Begin();
}

// The order position just past the first typed row calling at @p tile on @p v, or 0 when no row does. Typed rows
// come before a line's way back rows, so the first match is a typed one.
function OrderAfter(v, tile) {
	if (tile == -1) return 0;
	local station = AIStation.GetStationID(tile);
	for (local k = 0; k < AIOrder.GetOrderCount(v); k++) {
		if (AIStation.GetStationID(AIOrder.GetOrderDestination(v, k)) == station) return k + 1;
	}
	return 0;
}

// A stop for @p record where @p tile's stood, else for a bus or coach on the nearest straight street of the town it
// stood in, away from the stops in @p kept. A tram or truck stop comes back only on its own tile: the track runs
// through a tram's, and a truck's must stay in its industry's reach and on its route. Returns the tile or -1.
function RebuildStop(record, tile, kept) {
	local step = StraightRoadStep(tile);
	if (step != 0 && BuildStopAt(tile, step, VehicleKind(record))) return tile;
	if (record.kind == "tram" || record.kind == "truck") return -1;
	local town = AITile.GetClosestTown(tile);
	if (!AITown.IsValidTown(town)) return -1;
	local taken = clone kept;
	foreach (other in record.stops) if (other != tile) taken.append(other);
	return BuildStopNear(town, tile, 3, taken, AIRoad.ROADVEHTYPE_BUS);
}

// Put back each stop of @p record that is gone or no longer called at: rebuild it where it stood and insert its call
// after the stop before it. A stop that cannot come back leaves the plan. Returns whether the line still has two stops,
// and on a truck line both its ends, since its first stop loads and its last delivers.
function RepairStops(ai, record) {
	AIRoad.SetCurrentRoadType(RecordRoadType(record));
	local stations = LineStations(record.line);
	local v = FirstMember(record.line);
	local kept = [];
	local ends_kept = true;
	foreach (index, tile in record.stops) {
		local standing = IsOurStop(tile, StopType(record));
		if (standing && Contains(stations, AIStation.GetStationID(tile))) {
			kept.append(tile);
			continue;
		}
		if (!standing) {
			local road = AIRoad.IsRoadTile(tile) ? (StraightRoadStep(tile) == 0 ? "no straight road" : "straight road") : "no road";
			Log("stop gone " + RecordName(record) + " " + Where(tile) + ", " + road + " left");
			tile = RebuildStop(record, tile, kept);
			if (tile == -1) {
				Log("stop dropped " + RecordName(record));
				ends_kept = false;
				continue;
			}
			// A stop rebuilt within the old station's grace time takes its id back, and the old call still stands.
			if (Contains(stations, AIStation.GetStationID(tile))) {
				Log("stop rebuilt " + RecordName(record) + " " + Where(tile) + ", call kept, line stops " + AILine.GetStopCount(record.line));
				kept.append(tile);
				continue;
			}
		}
		local previous = kept.len() > 0 ? kept[kept.len() - 1] : -1;
		if (v == -1 || !AIOrder.InsertOrder(v, OrderAfter(v, previous), tile, StopFlags(record, index))) {
			Log("stop call refused " + RecordName(record) + " " + Where(tile) + " " + LastError());
			TearDownStop(ai, record, tile);
			ends_kept = false;
			continue;
		}
		Log("stop rebuilt " + RecordName(record) + " " + Where(tile) + ", line stops " + AILine.GetStopCount(record.line));
		kept.append(tile);
	}
	record.stops = kept;
	if (record.kind == "truck" && !ends_kept) return false;
	return kept.len() >= 2;
}

// Replace fleet on @p record's line once a member nears the end of its life or its model is off sale, unless the
// line's group already swaps that model, since members swap only at their next depot visit.
function ReplaceAged(record) {
	local group = AILine.GetGroup(record.line);
	foreach (v, _ in AIVehicleList_Group(group)) {
		local engine = AIVehicle.GetEngineType(v);
		local retired = !AIEngine.IsBuildable(engine);
		if (!retired && AIVehicle.GetAgeLeft(v) >= AGE_LEFT_REPLACE_DAYS) continue;
		if (AIEngine.IsBuildable(AIGroup.GetEngineReplacement(group, engine))) continue;
		if (AILine.ReplaceFleet(record.line)) {
			Log("replace fleet " + RecordName(record) + (retired ? " model retired" : " aged"));
			record.engine = -1;
		} else {
			Log("replace fleet refused " + RecordName(record) + " " + LastError());
		}
		return;
	}
}

function WaitingAtStops(line, cargo) {
	local waiting = 0;
	foreach (station in LineStations(line)) {
		if (AIStation.IsValidStation(station)) waiting += AIStation.GetCargoWaiting(station, cargo);
	}
	return waiting;
}

function OnBoard(line, cargo) {
	local riding = 0;
	foreach (v, _ in AIVehicleList_Group(AILine.GetGroup(line))) riding += AIVehicle.GetCargoLoad(v, cargo);
	return riding;
}

// A link train runs alone on its single track.
function LineCap(record) {
	return record.kind == "train" ? 1 : LINE_VEHICLE_CAP;
}

// One more vehicle on @p record's line when more riders or cargo wait at its stops than one vehicle holds, or when it
// lost every vehicle, within the caps.
function GrowIfPiling(record, company_vehicles) {
	local count = AILine.GetVehicleCount(record.line);
	if (count >= LineCap(record) || company_vehicles >= COMPANY_VEHICLE_CAP) return false;
	local v = FirstMember(record.line);
	if (v == -1) {
		if (!AddLineVehicle(record)) return false;
		Log("refill " + RecordName(record));
		return true;
	}
	// A member in its depot has no departure to run. Freight on call keeps trucks in while cargo piles.
	foreach (member, _ in AIVehicleList_Group(AILine.GetGroup(record.line))) {
		if (AIVehicle.IsInDepot(member)) return false;
	}
	local waiting = WaitingAtStops(record.line, record.cargo);
	if (waiting <= AIVehicle.GetCapacity(v, record.cargo)) return false;
	// A full store or a power station its towns do not draw on yet closes its intake, and more trucks will only carry the pile around.
	if (record.ends != null && AIIndustry.IsValidIndustry(record.ends[1]) && AIIndustry.IsCargoAccepted(record.ends[1], record.cargo) != AIIndustry.CAS_ACCEPTED) return false;
	if (!AddLineVehicle(record)) return false;
	Log("grow " + RecordName(record) + " waiting " + waiting + " vehicles " + (count + 1));
	return true;
}

// Send each vehicle no line or teardown of @p ai holds to its depot, and sell it once it stands there. Returns how many
// it found.
function SellStrays(ai) {
	local strays = 0;
	foreach (v, _ in AIVehicleList()) {
		if (AILine.IsValidLine(AILine.GetLineOfVehicle(v)) || InTeardown(ai, v)) continue;
		strays++;
		if (AIVehicle.IsStoppedInDepot(v)) {
			if (AIVehicle.SellVehicle(v)) Log("sold stray " + v);
			continue;
		}
		if (!StoppingInDepot(v)) AIVehicle.SendVehicleToDepot(v);
	}
	return strays;
}

// Riders on board this company's vehicles and waiting at its stops now, for the monthly log line.
function RidersNow(cargo) {
	local riding = 0;
	foreach (v, _ in AIVehicleList()) riding += AIVehicle.GetCargoLoad(v, cargo);
	local waiting = 0;
	foreach (station, _ in AIStationList(AIStation.STATION_ANY)) waiting += AIStation.GetCargoWaiting(station, cargo);
	return {riding = riding, waiting = waiting};
}

// The monthly line of a link or freight line: vehicles, riders or cargo on board and waiting, and on a freight line
// what left its producer last month in all companies' vehicles, on a link the riders a month the link graph plans from
// each stop, and whether the taker's intake is closed. What reached a store shows in the month logs' peeps_info.
function ReportLine(record) {
	local text = "report " + RecordName(record) + " vehicles " + AILine.GetVehicleCount(record.line) + " on board " +
		OnBoard(record.line, record.cargo) + " waiting " + WaitingAtStops(record.line, record.cargo);
	if (record.ends == null) {
		text += " planned";
		foreach (station in LineStations(record.line)) {
			if (AIStation.IsValidStation(station)) text += " " + AIStation.GetCargoPlanned(station, record.cargo);
		}
	} else if (AIIndustry.IsValidIndustry(record.ends[0]) && AIIndustry.IsValidIndustry(record.ends[1])) {
		local producer = record.ends[0];
		text += " moved " + AIIndustry.GetLastMonthTransported(producer, record.cargo) + " of " + AIIndustry.GetLastMonthProduction(producer, record.cargo);
		if (AIIndustry.IsCargoAccepted(record.ends[1], record.cargo) != AIIndustry.CAS_ACCEPTED) text += ", taker shut";
	}
	Log(text);
}

// What this company delivered over the month just ended, from the quarter's running total @p ai last read, or the
// quarter's total so far on the first round after a start or load.
function DeliveredLastMonth(ai) {
	local now = AICompany.GetQuarterlyCargoDelivered(AICompany.COMPANY_SELF, AICompany.CURRENT_QUARTER);
	local quarter = (EconomyMonth() - 1) / 3;
	local month = now;
	if (ai.delivered_read != null) {
		if (quarter == ai.delivered_read.quarter) {
			month = now - ai.delivered_read.total;
		} else {
			month = AICompany.GetQuarterlyCargoDelivered(AICompany.COMPANY_SELF, AICompany.CURRENT_QUARTER + 1) - ai.delivered_read.total + now;
		}
	}
	ai.delivered_read = {quarter = quarter, total = now};
	return month;
}

// Delete @p record's line and tear down what it built, its vehicles first. A line whose industry closed goes back to
// its role's plan, which can run it elsewhere.
function DropLine(ai, record, why, replan) {
	Log("line dropped " + RecordName(record) + ", " + why);
	local vehicles = [];
	foreach (v, _ in AIVehicleList_Group(AILine.GetGroup(record.line))) {
		// Deleting the line starts the vehicles idling in a depot, so this loop sells them first.
		if (AIVehicle.IsStoppedInDepot(v) && AIVehicle.SellVehicle(v)) continue;
		vehicles.append(v);
	}
	AILine.DeleteLine(record.line);
	TearDown(ai, NewTeardown(RecordName(record), record, vehicles));
	if (replan) Replan(ai, record);
}

// Hand @p record's line back to its role's plan, once, since a load cut short in a drop runs the drop again.
function Replan(ai, record) {
	if (record.replanned) return;
	record.replanned = true;
	ai.plan.Dropped(record);
}

// Whether industry @p industry still stands at @p tile. A new industry can take a closed one's id at once.
function IndustryStands(industry, tile) {
	return AIIndustry.IsValidIndustry(industry) && AIIndustry.GetLocation(industry) == tile;
}

// Why @p record's freight line can no longer run on its ends, or null while both stand.
function ClosedEnd(record) {
	if (record.ends == null) return null;
	if (!IndustryStands(record.ends[0], record.ends_at[0])) return "producer closed";
	if (!IndustryStands(record.ends[1], record.ends_at[1])) return "taker closed";
	return null;
}

// One round over every line @p ai's records plan. What a line gone built comes down, and a line whose stops, route or
// industries cannot be kept goes. Keeps the records still standing.
function Upkeep(ai) {
	local standing = [];
	local company_vehicles = AIVehicleList().Count();
	foreach (record in ai.records) {
		if (!AILine.IsValidLine(record.line)) {
			Log("line gone " + RecordName(record));
			TearDown(ai, NewTeardown(RecordName(record), record, LineStrays(ai, record)));
			if (ClosedEnd(record) != null) Replan(ai, record);
			continue;
		}
		local closed = ClosedEnd(record);
		if (closed != null) {
			DropLine(ai, record, closed, true);
			continue;
		}
		if (record.kind != "train" && !RepairStops(ai, record)) {
			DropLine(ai, record, "stops left " + record.stops.len(), false);
			continue;
		}
		if (record.kind == "train") AIRail.SetCurrentRailType(record.rt);
		if (!RepairRoute(record.path, record.kind == "train")) {
			DropLine(ai, record, "route broken " + LastError(), false);
			continue;
		}
		ReplaceAged(record);
		if (GrowIfPiling(record, company_vehicles)) company_vehicles++;
		if (record.kind != "bus" && record.kind != "tram") ReportLine(record);
		standing.append(record);
	}
	ai.records = standing;
	local strays = SellStrays(ai);
	local riders = RidersNow(ai.cargo);
	Log("month lines " + standing.len() + " vehicles " + AIVehicleList().Count() + " off a line " + strays + " riding " + riders.riding +
		" waiting " + riders.waiting + " delivered last month " + DeliveredLastMonth(ai));
}
