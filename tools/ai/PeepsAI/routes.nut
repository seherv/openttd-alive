// Routes between towns and industries, shared by the link and freight roles: the vendored road and rail pathfinders,
// laying what they find, and the monthly check that a laid route still joins its ends. A route is a tile array from
// its first stop's end to its last, where two tiles apart in a row are the ends of a bridge or tunnel.

const PATH_ITERATIONS = 2000; ///< Pathfinder iterations a call, between which the search can give up.
const PATH_CALLS = 60;        ///< Calls before a search gives up, so a pair with no path costs a bounded time.
const PATH_COST_FACTOR = 4;   ///< A path can cost this many times its ends' distance in plain tiles.
// Bridge type IDs in the game's own table: the concrete beam and the concrete suspension.
const BRIDGE_BEAM = 1;
const BRIDGE_SUSPENSION = 3;

// The tiles of the pathfinder's @p path from its source to its goal.
function PathTiles(path) {
	local tiles = [];
	for (local node = path; node != null; node = node.GetParent()) tiles.append(node.GetTile());
	tiles.reverse();
	return tiles;
}

// Runs @p pf's search to its end or the call cap. Returns the route's tiles or null.
function RunSearch(pf) {
	for (local k = 0; k < PATH_CALLS; k++) {
		local path = pf.FindPath(PATH_ITERATIONS);
		if (path == null) return null;
		if (path != false) return PathTiles(path);
	}
	return null;
}

// A road route on the current road type from tile @p from to tile @p to, over roads that stand or roads to build. Null when none.
function FindRoadPath(from, to) {
	local pf = RoadPF();
	pf.cost.max_cost = max(20, AIMap.DistanceManhattan(from, to)) * pf.cost.tile * PATH_COST_FACTOR;
	pf.InitializePath([from], [to]);
	return RunSearch(pf);
}

// The rail pathfinder with no level crossing: a link train on plain track kills the buses and coaches it meets on one,
// so a road in the way is bridged.
class CrossingFreeRailPF extends RailPF {
	function _Neighbours(path, cur_node, self) {
		local kept = [];
		foreach (item in RailPF._Neighbours(path, cur_node, self)) {
			if (AIMap.DistanceManhattan(cur_node, item[0]) == 1 && AIRoad.IsRoadTile(item[0])) continue;
			kept.append(item);
		}
		return kept;
	}
}

// A rail route on the current rail type from @p from's exit to @p to's exit, sites as RailSite returns them. It starts
// and ends on the platform tiles next to the exits. Null when none.
function FindRailPath(from, to) {
	local pf = CrossingFreeRailPF();
	pf.cost.max_cost = max(20, AIMap.DistanceManhattan(from.exit, to.exit)) * pf.cost.tile * PATH_COST_FACTOR;
	pf.InitializePath([[from.exit, from.end]], [[to.exit, to.end]]);
	return RunSearch(pf);
}

// The plain bridge for a span of @p length tiles: the concrete beam, or the concrete suspension past the beam's reach. -1 if neither.
function BestBridge(length) {
	local bridges = AIBridgeList_Length(length);
	foreach (type in [BRIDGE_BEAM, BRIDGE_SUSPENSION]) {
		if (bridges.HasItem(type)) return type;
	}
	return -1;
}

// Whether a bridge or tunnel of this company or anyone's already joins @p a and @p b.
function SpanStands(a, b) {
	if (AIBridge.IsBridgeTile(a)) return AIBridge.GetOtherBridgeEnd(a) == b;
	if (AITunnel.IsTunnelTile(a)) return AITunnel.GetOtherTunnelEnd(a) == b;
	return false;
}

// Build the bridge or tunnel @p route's tiles @p a and @p b ask for, for @p vehicle_type. Returns whether it stands.
function BuildSpan(vehicle_type, a, b) {
	if (SpanStands(a, b)) return true;
	if (AITunnel.GetOtherTunnelEnd(a) == b && AITunnel.BuildTunnel(vehicle_type, a)) return true;
	local bridge = BestBridge(AIMap.DistanceManhattan(a, b) + 1);
	if (bridge != -1 && AIBridge.BuildBridge(vehicle_type, bridge, a, b)) return true;
	Log("span refused " + Where(a) + " to " + Where(b) + " " + LastError());
	return false;
}

// Whether the last build can succeed on a retry: it stood already, or a vehicle stood in the way, which waits a moment.
// Returns 1 for built, 0 to retry, -1 for refused.
function RetryState(built) {
	if (built || AIError.GetLastError() == AIError.ERR_ALREADY_BUILT) return 1;
	if (AIError.GetLastError() != AIError.ERR_VEHICLE_IN_THE_WAY) return -1;
	AIController.Sleep(20);
	return 0;
}

function BuildRoadRetrying(a, b) {
	for (local tries = 0; tries < 5; tries++) {
		local state = RetryState(AIRoad.BuildRoad(a, b));
		if (state != 0) return state == 1;
	}
	return false;
}

function BuildRailRetrying(a, b, c) {
	for (local tries = 0; tries < 5; tries++) {
		local state = RetryState(AIRail.BuildRail(a, b, c));
		if (state != 0) return state == 1;
	}
	return false;
}

// Lay the road @p route asks for on the current road type, spans first, since a bridge cannot start on a tile
// that holds a road piece. Returns whether all of it stands.
function BuildRoadPath(route) {
	for (local k = 0; k + 1 < route.len(); k++) {
		if (AIMap.DistanceManhattan(route[k], route[k + 1]) > 1 && !BuildSpan(AIVehicle.VT_ROAD, route[k], route[k + 1])) return false;
	}
	for (local k = 0; k + 1 < route.len(); k++) {
		local a = route[k];
		local b = route[k + 1];
		if (AIMap.DistanceManhattan(a, b) > 1 || AIRoad.AreRoadTilesConnected(a, b)) continue;
		if (!BuildRoadRetrying(a, b)) {
			Log("road refused " + Where(a) + " to " + Where(b) + " " + LastError());
			return false;
		}
	}
	return true;
}

// Whether the rail track on @p route's tile @p k is a plain track piece to lay, not a span or a span's far end.
function IsRailPiece(route, k) {
	return AIMap.DistanceManhattan(route[k - 1], route[k]) == 1 && AIMap.DistanceManhattan(route[k], route[k + 1]) == 1;
}

// Lay the track @p route asks for on the current rail type, spans first. Its first and last tiles are platforms.
// Returns whether all of it stands.
function BuildRailPath(route) {
	for (local k = 0; k + 1 < route.len(); k++) {
		if (AIMap.DistanceManhattan(route[k], route[k + 1]) > 1 && !BuildSpan(AIVehicle.VT_RAIL, route[k], route[k + 1])) return false;
	}
	for (local k = 1; k + 1 < route.len(); k++) {
		if (!IsRailPiece(route, k)) continue;
		local a = route[k - 1];
		local b = route[k];
		local c = route[k + 1];
		if (AIRail.AreTilesConnected(a, b, c)) continue;
		if (!BuildRailRetrying(a, b, c)) {
			Log("rail refused " + Where(b) + " " + LastError());
			return false;
		}
	}
	return true;
}

// Whether @p route still joins its ends. It lays back a road piece, track piece or span that went. A route of a line
// read back from the map is empty and counts as whole.
function RepairRoute(route, rail) {
	if (route.len() < 2) return true;
	local vehicle_type = rail ? AIVehicle.VT_RAIL : AIVehicle.VT_ROAD;
	local repaired = 0;
	for (local k = 0; k + 1 < route.len(); k++) {
		local a = route[k];
		local b = route[k + 1];
		if (AIMap.DistanceManhattan(a, b) > 1) {
			if (SpanStands(a, b)) continue;
			if (!BuildSpan(vehicle_type, a, b)) return false;
			repaired++;
			continue;
		}
		if (rail) {
			if (k == 0 || !IsRailPiece(route, k)) continue;
			local c = route[k + 1];
			if (AIRail.AreTilesConnected(route[k - 1], a, c)) continue;
			if (!BuildRailRetrying(route[k - 1], a, c)) return false;
		} else {
			if (AIRoad.AreRoadTilesConnected(a, b)) continue;
			if (!BuildRoadRetrying(a, b)) return false;
		}
		repaired++;
	}
	if (repaired > 0) Log("route repaired, pieces " + repaired);
	return true;
}
