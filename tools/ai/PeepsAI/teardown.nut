// Teardowns, shared by every role: what a dropped line or a refused plan built comes down once its vehicles are sold.
// A teardown outlives one wake and is saved, so a load mid-teardown finishes it. Each wake sends its vehicles to a
// depot and sells those standing there, then, once none is left, takes up its stations, depots and track no live
// line holds. Road stays, since towns and other companies drive on it, and so does the road under a drive-through stop.

const RESCUE_TICKS = 20000;  ///< Ticks a vehicle can take to reach its depot before a spare depot is built beside it.
const RESCUES = 3;           ///< Spare depot rounds before a vehicle that reaches none is left as a stray.
const BLOCKED_TICKS = 20000; ///< Ticks a vehicle in the way can hold up removal before the teardown gives up the rest.

// A teardown of what @p record's line or plan built, for @p vehicles (ids) to sell first: {name, kind, rt, path,
// stops, depots, vehicles, started (whether the first round sent them), waited (ticks since the last rescue), rescues,
// blocked (ticks a vehicle stood in the way of removal), removed (pieces taken up so far)}.
function NewTeardown(name, record, vehicles) {
	local depots = record.depot == -1 ? [] : [record.depot];
	local stops = [];
	foreach (tile in record.stops) if (tile != -1) stops.append(tile);
	return {name = name, kind = record.kind, rt = record.rt, path = record.path, stops = stops, depots = depots,
		vehicles = vehicles, started = false, waited = 0, rescues = 0, blocked = 0, removed = 0};
}

// Tear down what a plan built for @p record before its line stood.
function TearDownPlan(ai, record) {
	TearDown(ai, NewTeardown(RecordName(record) + " plan", record, []));
}

// Start to tear down @p entry from the next wake on, once the monthly round dropped its line from the records.
function TearDown(ai, entry) {
	Log("teardown " + entry.name + " vehicles " + entry.vehicles.len());
	ai.teardowns.append(entry);
}

// Tear down @p record's stop on @p tile, which its line no longer calls at.
function TearDownStop(ai, record, tile) {
	local stop = {kind = record.kind, rt = record.rt, path = [], stops = [tile], depot = -1};
	TearDown(ai, NewTeardown(RecordName(record) + " stop " + Where(tile), stop, []));
}

// Whether a teardown of @p ai already holds what @p record built, as when a save fell between queueing it and
// dropping the record.
function TeardownQueued(ai, record) {
	local stops = [];
	foreach (tile in record.stops) if (tile != -1) stops.append(tile);
	foreach (entry in ai.teardowns) {
		if (entry.kind == record.kind && entry.path.len() == record.path.len() && SameTiles(entry.stops, stops)) return true;
	}
	return false;
}

function SameTiles(a, b) {
	if (a.len() != b.len()) return false;
	foreach (k, tile in a) if (b[k] != tile) return false;
	return true;
}

// The vehicles of @p ai with no line and no teardown whose orders call at one of @p record's stops: what a line
// deleted outside the monthly round left running.
function LineStrays(ai, record) {
	local stations = [];
	foreach (tile in record.stops) {
		if (tile != -1 && AITile.IsStationTile(tile)) stations.append(AIStation.GetStationID(tile));
	}
	local strays = [];
	foreach (v, _ in AIVehicleList()) {
		if (AILine.IsValidLine(AILine.GetLineOfVehicle(v)) || InTeardown(ai, v)) continue;
		for (local k = 0; k < AIOrder.GetOrderCount(v); k++) {
			if (!AIOrder.IsGotoStationOrder(v, k)) continue;
			if (!Contains(stations, AIStation.GetStationID(AIOrder.GetOrderDestination(v, k)))) continue;
			strays.append(v);
			break;
		}
	}
	return strays;
}

// Whether vehicle @p v is one a teardown sells, so the stray round leaves it alone.
function InTeardown(ai, v) {
	foreach (entry in ai.teardowns) if (Contains(entry.vehicles, v)) return true;
	return false;
}

// One round over @p ai's teardowns, @p elapsed ticks after the last.
function TeardownStep(ai, elapsed) {
	local left = [];
	foreach (entry in ai.teardowns) {
		entry.waited += elapsed;
		if (!TeardownVehicles(entry)) {
			left.append(entry);
			continue;
		}
		if (!TeardownRemove(ai, entry, elapsed)) left.append(entry);
	}
	ai.teardowns = left;
}

// Sell @p entry's vehicles standing in a depot and send the rest to one. Returns whether none is left.
function TeardownVehicles(entry) {
	local kept = [];
	foreach (v in entry.vehicles) {
		// An id sold or reused by a vehicle another line runs is no longer this teardown's.
		if (!AIVehicle.IsValidVehicle(v) || AILine.IsValidLine(AILine.GetLineOfVehicle(v))) continue;
		if (AIVehicle.IsStoppedInDepot(v)) {
			if (AIVehicle.SellVehicle(v)) continue;
			Log("sell refused " + v + " " + LastError());
		} else if (!StoppingInDepot(v) && !SendToDepot(v, -1) && !entry.started) {
			// Each round sends again, since a send can fail while the vehicle stands where it cannot turn.
			Log("teardown " + entry.name + " vehicle " + v + " finds no depot " + LastError());
		}
		kept.append(v);
	}
	entry.started = true;
	entry.vehicles = kept;
	if (kept.len() == 0) return true;
	if (entry.waited < RESCUE_TICKS) return false;
	entry.waited = 0;
	if (entry.rescues >= RESCUES) {
		Log("teardown " + entry.name + " leaves " + kept.len() + " vehicles no depot reaches");
		entry.vehicles = [];
		return true;
	}
	entry.rescues++;
	foreach (v in kept) {
		if (AIVehicle.IsInDepot(v)) continue;
		local depot = entry.kind == "train" ? RailRescueDepot(entry, v) : RoadRescueDepot(entry, v);
		Log("teardown " + entry.name + " vehicle " + v + " at " + Where(AIVehicle.GetLocation(v)) + " spare depot " + (depot == -1 ? "refused" : Where(depot)));
		if (depot != -1 && !SendToDepot(v, depot)) Log("teardown " + entry.name + " vehicle " + v + " depot order refused " + LastError());
	}
	return false;
}

// Send @p v to stop in its nearest depot, which also ends a wait for a full load, or, given @p depot, make that depot
// its only order. Returns whether it took. A send outranks the order list, a second send of the same kind cancels it,
// and a stop sent to a vehicle on a service visit turns that visit into a stop.
function SendToDepot(v, depot) {
	if (depot == -1) return AIVehicle.SendVehicleToDepot(v);
	AIOrder.UnshareOrders(v);
	for (local n = AIOrder.GetOrderCount(v); n > 0; n--) {
		if (!AIOrder.RemoveOrder(v, 0)) break;
	}
	if (!AIOrder.AppendOrder(v, depot, AIOrder.OF_STOP_IN_DEPOT)) return false;
	if (!HeadingToDepot(v)) return true;
	if (StoppingInDepot(v)) AIVehicle.SendVehicleToDepot(v);
	else AIVehicle.SendVehicleToDepotForServicing(v);
	return true;
}

// Whether @p v is on a depot visit sent outside its orders, a stop or a service.
function HeadingToDepot(v) {
	return AIOrder.IsGotoDepotOrder(v, AIOrder.ORDER_CURRENT) && !AIOrder.IsCurrentOrderPartOfOrderList(v);
}

// Whether @p v heads for a depot to stop there, sent or by its orders.
function StoppingInDepot(v) {
	if (!AIOrder.IsGotoDepotOrder(v, AIOrder.ORDER_CURRENT)) return false;
	return (AIOrder.GetOrderFlags(v, AIOrder.ORDER_CURRENT) & AIOrder.OF_STOP_IN_DEPOT) != 0;
}

// A rail depot on free level ground beside @p entry's track nearest train @p v, joined to that track both ways it can
// be. Returns the depot tile or -1.
function RailRescueDepot(entry, v) {
	local path = entry.path;
	local at = AIVehicle.GetLocation(v);
	local pieces = AIList();
	for (local k = 1; k + 1 < path.len(); k++) {
		if (IsRailPiece(path, k) && AIMap.DistanceManhattan(path[k], at) <= 30) pieces.AddItem(k, AIMap.DistanceManhattan(path[k], at));
	}
	pieces.Sort(AIList.SORT_BY_VALUE, AIList.SORT_ASCENDING);
	AIRail.SetCurrentRailType(entry.rt);
	local refusals = 0;
	foreach (k, _ in pieces) {
		local a = path[k - 1];
		local b = path[k];
		local c = path[k + 1];
		if (!AIRail.IsRailTile(b) || AIRail.IsLevelCrossingTile(b)) continue;
		foreach (side in Neighbours(b)) {
			if (side == a || side == c || !AITile.IsBuildable(side) || AITile.GetSlope(side) != AITile.SLOPE_FLAT) continue;
			if (!AIRail.BuildRailDepot(side, b)) {
				if (++refusals >= 8) return -1;
				continue;
			}
			local joined_a = AIRail.BuildRail(side, b, a);
			local joined_c = AIRail.BuildRail(side, b, c);
			if (joined_a || joined_c) {
				entry.depots.append(side);
				return side;
			}
			AITile.DemolishTile(side);
		}
	}
	return -1;
}

// A road depot beside a road tile near road vehicle @p v, of @p entry's road type. Returns the depot tile or -1.
function RoadRescueDepot(entry, v) {
	AIRoad.SetCurrentRoadType(entry.rt);
	local fronts = [];
	foreach (tile, _ in TilesAround(AIVehicle.GetLocation(v), 6)) {
		if (AIRoad.IsRoadTile(tile) && AIRoad.HasRoadType(tile, entry.rt)) fronts.append(tile);
	}
	local depot = BuildDepotBeside(fronts);
	if (depot != -1) entry.depots.append(depot);
	return depot;
}

function Neighbours(tile) {
	return [tile + AIMap.GetTileIndex(1, 0), tile - AIMap.GetTileIndex(1, 0), tile + AIMap.GetTileIndex(0, 1), tile - AIMap.GetTileIndex(0, 1)];
}

// The tiles a live line of @p ai holds, as a table: its route, stops and depot. Only lines of @p kind count unless it
// is null, since a bus stop on a tram street holds no tram track.
function HeldTiles(ai, kind) {
	local held = {};
	foreach (record in ai.records) {
		if (kind != null && record.kind != kind) continue;
		foreach (tile in record.path) held[tile] <- true;
		foreach (tile in record.stops) held[tile] <- true;
		if (record.depot != -1) held[record.depot] <- true;
	}
	return held;
}

// The stop tiles of @p ai's live lines.
function HeldStops(ai) {
	local held = {};
	foreach (record in ai.records) foreach (tile in record.stops) held[tile] <- true;
	return held;
}

// Whether a live train line of @p ai was read back from the map, so its track is not known and none can come up.
function UnknownTrack(ai) {
	foreach (record in ai.records) if (record.kind == "train" && record.path.len() == 0) return true;
	return false;
}

// The depots a teardown of @p ai other than @p entry still sends vehicles to.
function DepotsAwaited(ai, entry) {
	local awaited = {};
	foreach (other in ai.teardowns) {
		if (other == entry || other.vehicles.len() == 0) continue;
		foreach (depot in other.depots) awaited[depot] <- true;
	}
	return awaited;
}

// Count removal @p done in @p tally: removed, blocked when a vehicle stood in the way, which a later round retries,
// or refused.
function Tally(tally, done) {
	if (done) tally.removed++;
	else if (AIError.GetLastError() == AIError.ERR_VEHICLE_IN_THE_WAY) tally.blocked++;
	else tally.refused++;
}

// Take up @p entry's stations no line calls at, its depots and its track no live line holds, @p elapsed ticks after
// the last round. Returns whether the teardown is done: nothing was in the way, or the wait for it ran out.
function TeardownRemove(ai, entry, elapsed) {
	local self = AICompany.ResolveCompanyID(AICompany.COMPANY_SELF);
	local held = HeldTiles(ai, null);
	local held_stops = HeldStops(ai);
	local used = ai.UsedStations();
	local tally = {removed = 0, blocked = 0, refused = 0};
	foreach (tile in entry.stops) {
		if (!AITile.IsStationTile(tile)) continue;
		local station = AIStation.GetStationID(tile);
		if (!AIStation.IsValidStation(station) || Contains(used, station)) continue;
		local parts = AITileList_StationType(station, AIStation.STATION_ANY);
		local kept = false;
		// A road stop comes up with the road under it kept, so only a rail platform on a live route stays.
		foreach (part, _ in parts) kept = kept || part in held_stops || (AIRail.IsRailStationTile(part) && part in held);
		if (kept) continue;
		foreach (part, _ in parts) Tally(tally, RemoveStationPart(part));
	}
	local awaited = DepotsAwaited(ai, entry);
	local held_tram = HeldTiles(ai, "tram");
	foreach (depot in entry.depots) {
		if (depot in held || depot in awaited || AITile.GetOwner(depot) != self) continue;
		if (!AIRail.IsRailDepotTile(depot) && !AIRoad.IsRoadDepotTile(depot)) continue;
		local front = AIRoad.IsRoadDepotTile(depot) ? AIRoad.GetRoadDepotFrontTile(depot) : -1;
		local done = AITile.DemolishTile(depot);
		Tally(tally, done);
		// The tram piece laid from the route into the depot would stay as a stub on the street.
		if (!done || entry.kind != "tram" || front in held_tram) continue;
		AIRoad.SetCurrentRoadType(entry.rt);
		Tally(tally, AIRoad.RemoveRoad(front, depot));
	}
	if (entry.kind == "train" && UnknownTrack(ai)) Log("teardown " + entry.name + " keeps its track, a train line's route is unknown");
	else if (entry.kind == "train") RemoveRailRoute(entry, HeldTiles(ai, "train"), self, tally);
	if (entry.kind == "tram") RemoveTramRoute(entry, held_tram, tally);
	entry.removed += tally.removed;
	if (tally.blocked > 0) entry.blocked += elapsed;
	if (tally.blocked > 0 && entry.blocked < BLOCKED_TICKS) return false;
	local left = (tally.blocked > 0 ? ", left in the way " + tally.blocked : "") + (tally.refused > 0 ? ", refused " + tally.refused : "");
	Log("teardown " + entry.name + " done, pieces removed " + entry.removed + left);
	return true;
}

// Remove the station part on @p tile, keeping the road under a drive-through stop.
function RemoveStationPart(tile) {
	if (AIRoad.IsRoadStationTile(tile)) return AIRoad.RemoveRoadStation(tile);
	if (AIRail.IsRailStationTile(tile)) return AIRail.RemoveRailStationTileRectangle(tile, tile, false);
	return AITile.DemolishTile(tile);
}

// Take up @p entry's track and spans that this company owns and no tile of @p held holds, counted in @p tally. A level
// crossing loses only its track, since demolishing it takes the road too.
function RemoveRailRoute(entry, held, self, tally) {
	local path = entry.path;
	for (local k = 1; k + 1 < path.len(); k++) {
		local tile = path[k];
		if (tile in held || AITile.IsStationTile(tile) || AITile.GetOwner(tile) != self) continue;
		if (AIBridge.IsBridgeTile(tile) || AITunnel.IsTunnelTile(tile)) {
			local other = AIBridge.IsBridgeTile(tile) ? AIBridge.GetOtherBridgeEnd(tile) : AITunnel.GetOtherTunnelEnd(tile);
			if (!(other in held)) Tally(tally, AITile.DemolishTile(tile));
		} else if (AIRail.IsLevelCrossingTile(tile)) {
			Tally(tally, AIRail.RemoveRailTrack(tile, AIRail.GetRailTracks(tile)));
		} else if (AIRail.IsRailTile(tile)) {
			Tally(tally, AITile.DemolishTile(tile));
		}
	}
}

// Take up @p entry's tram track between route tiles no tile of @p held holds, counted in @p tally. Removal takes only
// tram pieces, so the street under them stays.
function RemoveTramRoute(entry, held, tally) {
	local path = entry.path;
	AIRoad.SetCurrentRoadType(entry.rt);
	for (local k = 1; k < path.len(); k++) {
		local a = path[k - 1];
		local b = path[k];
		if (a in held || b in held || !AIRoad.AreRoadTilesConnected(a, b)) continue;
		Tally(tally, AIRoad.RemoveRoad(a, b));
	}
}
