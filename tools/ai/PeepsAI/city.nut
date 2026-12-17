// The city role (docs/design/testing-ais.md): in each of the biggest towns a bus loop on its streets and a depot among
// its homes, a tram line along the main street of the two biggest, and the company HQ in the first. One town per step.

const TRAM_TOWNS = 2;
const STOP_SPACING = 3;
const TRAM_STOP_EVERY = 8;
const TRAM_STOPS_MAX = 8;

class CityRole {
	ai = null;
	towns = null;   ///< Town ids the plan serves, biggest first, fixed when the plan starts so a load resumes the same list.
	next = 0;       ///< Index in towns of the next town to build.
	lines_made = 0; ///< Lines the plan made, so every third one runs Headway.
	tram_path = null; ///< The main street of the tram being built, so a load cut mid-build lays the same track.

	constructor(ai, state) {
		this.ai = ai;
		if (state != null) {
			this.towns = state.towns;
			this.next = state.next;
			this.lines_made = state.lines_made;
			this.tram_path = state.tram_path;
			return;
		}
		local list = AITownList();
		list.Valuate(AITown.GetPopulation);
		list.Sort(AIList.SORT_BY_VALUE, AIList.SORT_DESCENDING);
		list.KeepTop(AIController.GetSetting("towns"));
		this.towns = [];
		foreach (town, _ in list) this.towns.append(town);
	}

	function Save() { return {towns = this.towns, next = this.next, lines_made = this.lines_made, tram_path = this.tram_path}; }
	function Done() { return this.next >= this.towns.len(); }
	function Dropped(record) {}

	function Step() {
		if (this.Done()) return;
		local k = this.next;
		local town = this.towns[k];
		if (AITown.IsValidTown(town)) {
			if (k < TRAM_TOWNS) {
				this.BuildTram(town, k);
				this.tram_path = null;
			}
			this.BuildBusLoop(town, k);
			if (k == 0) BuildHQ(town);
		}
		this.next = k + 1;
		if (this.Done()) Log("city plan done at tick " + AIController.GetTick() + ", lines " + AILineList().Count() + " vehicles " + AIVehicleList().Count());
	}

	// Returns whether the line stands.
	function MakeLine(record, count, shape) {
		record.headway = this.lines_made % 3 == 2;
		if (!MakeRecordLine(record, count, shape)) return false;
		this.lines_made++;
		this.ai.records.append(record);
		return true;
	}

	function BuildBusLoop(town, k) {
		if (this.ai.FindRecord(town, "bus") != null) return;
		local rt = TownRoadType(town);
		if (rt == -1) return;
		AIRoad.SetCurrentRoadType(rt);
		local radius = TownRadius(town);
		local record = NewRecord(town, "bus", rt, this.ai.cargo);
		local spare = SpareStops(town, radius, this.ai.UsedStations());
		local count = min(6, max(4, 2 + radius / 3));
		local centre = AITown.GetLocation(town);
		foreach (offset in RingOffsets(count, max(3, radius * 6 / 10))) {
			local target = Offset(centre, offset[0], offset[1]);
			if (target == -1) continue;
			local stop = NearestSpare(spare, target, record.stops);
			if (stop == -1) stop = BuildStopNear(town, target, STOP_SPACING, record.stops, AIRoad.ROADVEHTYPE_BUS);
			if (stop != -1) record.stops.append(stop);
		}
		if (record.stops.len() < 2) {
			Log("no room for a bus loop in " + AITown.GetName(town) + ", stops " + record.stops.len());
			TearDownPlan(this.ai, record);
			return;
		}
		record.depot = TownDepot(town, radius, rt);
		if (record.depot == -1) {
			Log("no room for a depot in " + AITown.GetName(town));
			TearDownPlan(this.ai, record);
			return;
		}
		if (!this.MakeLine(record, k == 0 ? 3 : 2, AILine.SHAPE_LOOP)) TearDownPlan(this.ai, record);
	}

	function BuildTram(town, k) {
		if (this.ai.FindRecord(town, "tram") != null) return;
		local engine = PickTram(this.ai.cargo, -1);
		local street_rt = TownRoadType(town);
		if (engine == -1 || street_rt == -1) {
			Log("no tram for " + AITown.GetName(town));
			return;
		}
		local tram_rt = AIEngine.GetRoadType(engine);
		local radius = TownRadius(town);
		if (this.tram_path == null) this.tram_path = MainStreet(town, radius, street_rt);
		local path = this.tram_path;
		if (path.len() < 3 * STOP_SPACING) {
			Log("no street long enough for a tram in " + AITown.GetName(town) + ", tiles " + path.len());
			return;
		}
		AIRoad.SetCurrentRoadType(tram_rt);
		local built = 1;
		while (built < path.len()) {
			if (!AIRoad.BuildRoad(path[built - 1], path[built]) && AIError.GetLastError() != AIError.ERR_ALREADY_BUILT) {
				Log("tram track refused " + Where(path[built]) + " " + LastError());
				break;
			}
			built++;
		}
		local record = NewRecord(town, "tram", tram_rt, this.ai.cargo);
		record.engine = engine;
		record.path = path.slice(0, built);
		path = record.path;
		if (built < 3 * STOP_SPACING) {
			TearDownPlan(this.ai, record);
			return;
		}

		local spare = SpareStops(town, radius, this.ai.UsedStations());
		local last = path.len() - 2;
		local wanted = min(TRAM_STOPS_MAX, max(3, path.len() / TRAM_STOP_EVERY));
		for (local s = 0; s < wanted; s++) {
			local stop = this.TramStop(path, 1 + s * (last - 1) / (wanted - 1), record.stops, spare, street_rt, tram_rt);
			if (stop != -1) record.stops.append(stop);
		}
		if (record.stops.len() < 2) {
			Log("no room for tram stops in " + AITown.GetName(town));
			TearDownPlan(this.ai, record);
			return;
		}
		record.depot = OurDepotNear(AITown.GetLocation(town), radius + 2, tram_rt);
		if (record.depot == -1) record.depot = BuildDepotBeside(path.slice(2, path.len() - 2));
		if (record.depot == -1) {
			Log("no room for a tram depot in " + AITown.GetName(town));
			TearDownPlan(this.ai, record);
			return;
		}
		Log("tram " + AITown.GetName(town) + " track " + path.len() + " tiles " + Where(path[0]) + " to " + Where(path[path.len() - 1]));
		if (!this.MakeLine(record, 2, AILine.SHAPE_THERE_AND_BACK)) TearDownPlan(this.ai, record);
	}

	// A tram stop on the path tile nearest @p index whose street and track both run straight through it, at least
	// STOP_SPACING from each of @p taken, reusing a spare stop on the path. Returns the tile or -1.
	function TramStop(path, index, taken, spare, street_rt, tram_rt) {
		local refusals = 0;
		for (local d = 0; d < path.len() && refusals < 4; d++) {
			foreach (k in [index - d, index + d]) {
				if (k < 1 || k > path.len() - 2) continue;
				local tile = path[k];
				local near = false;
				foreach (other in taken) if (AIMap.DistanceManhattan(tile, other) < STOP_SPACING) near = true;
				if (near) continue;
				if (Contains(spare, tile)) return tile;
				AIRoad.SetCurrentRoadType(street_rt);
				local step = StraightRoadStep(tile);
				if (step == 0) continue;
				AIRoad.SetCurrentRoadType(tram_rt);
				if (StraightRoadStep(tile) != step) continue;
				if (BuildStopAt(tile, step, AIRoad.ROADVEHTYPE_BUS)) return tile;
				refusals++;
			}
		}
		return -1;
	}
}

// The spare stop nearest @p target within 5 tiles that keeps STOP_SPACING from @p taken, or -1.
function NearestSpare(spare, target, taken) {
	local best = -1;
	foreach (tile in spare) {
		if (Contains(taken, tile) || AIMap.DistanceManhattan(tile, target) > 5) continue;
		local near = false;
		foreach (other in taken) if (AIMap.DistanceManhattan(tile, other) < STOP_SPACING) near = true;
		if (near) continue;
		if (best == -1 || AIMap.DistanceManhattan(tile, target) < AIMap.DistanceManhattan(best, target)) best = tile;
	}
	return best;
}

// The street tiles of @p town joined to @p tile on road type @p rt, walked breadth first: from maps each tile to the
// tile it was reached from, so its links lead back to @p tile the short way, and far is the tile farthest from @p tile.
function WalkStreets(town, tile, radius, rt) {
	AIRoad.SetCurrentRoadType(rt);
	local centre = AITown.GetLocation(town);
	local steps = [AIMap.GetTileIndex(1, 0), AIMap.GetTileIndex(-1, 0), AIMap.GetTileIndex(0, 1), AIMap.GetTileIndex(0, -1)];
	local from = {};
	from[tile] <- -1;
	local queue = [tile];
	for (local head = 0; head < queue.len(); head++) {
		local here = queue[head];
		foreach (step in steps) {
			local there = here + step;
			if (there in from || AIMap.DistanceManhattan(there, centre) > radius + 2) continue;
			if (!AIRoad.AreRoadTilesConnected(here, there) || AITile.GetClosestTown(there) != town) continue;
			if (AIBridge.IsBridgeTile(there) || AITunnel.IsTunnelTile(there) || AIRail.IsLevelCrossingTile(there)) continue;
			if (!AIRoad.IsRoadTile(there) && !IsOurStop(there)) continue;
			from[there] <- here;
			queue.append(there);
		}
	}
	local far = tile;
	foreach (there, _ in from) {
		if (AIMap.DistanceManhattan(there, tile) > AIMap.DistanceManhattan(far, tile)) far = there;
	}
	return {from = from, far = far};
}

// The town's main street for a tram: the shortest walk on its streets between two far apart street tiles, the one
// farthest from the centre and the one farthest from that. Tiles in order, empty when no street.
function MainStreet(town, radius, rt) {
	local start = -1;
	foreach (tile, _ in TilesAround(AITown.GetLocation(town), 3)) {
		if (AIRoad.IsRoadTile(tile) && AIRoad.HasRoadType(tile, rt)) {
			start = tile;
			break;
		}
	}
	if (start == -1) return [];
	local end_a = WalkStreets(town, start, radius, rt).far;
	local walk = WalkStreets(town, end_a, radius, rt);
	local path = [];
	for (local tile = walk.far; tile != -1; tile = walk.from[tile]) path.append(tile);
	return path;
}

function BuildHQ(town) {
	if (AICompany.GetCompanyHQ(AICompany.COMPANY_SELF) != AIMap.TILE_INVALID) return;
	local tries = 0;
	foreach (tile, _ in TilesAround(AITown.GetLocation(town), TownRadius(town) + 4)) {
		if (!AITile.IsBuildableRectangle(tile, 2, 2)) continue;
		if (AICompany.BuildCompanyHQ(tile)) {
			Log("hq " + AITown.GetName(town) + " " + Where(tile));
			return;
		}
		if (++tries >= 12) break;
	}
	Log("hq refused in " + AITown.GetName(town) + " " + LastError());
}
