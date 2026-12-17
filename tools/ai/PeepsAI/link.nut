// The link role (docs/design/testing-ais.md): coaches between town pairs over the roads, where the road pathfinder builds
// the gaps, and one train on a single track between each of a few pairs of the biggest towns. One link per step.

const COACH_TOWNS = 10;     ///< Biggest towns a coach link starts from.
const COACH_LINKS = 6;
const COACH_MIN_TILES = 40;
const COACH_MAX_TILES = 120;
const COACHES_PER_LINE = 3;
const RAIL_TOWNS = 32;      ///< Biggest towns a rail link joins, enough on a 1024 map for pairs in reach.
const RAIL_LINKS = 3;
const RAIL_MIN_TILES = 20;
const RAIL_MAX_TILES = 130; ///< Close enough for a bounded rail search, far enough for towns on a 512 map, about 120 tiles apart.

class LinkRole {
	ai = null;
	jobs = null;       ///< Links to build in order, {kind ("coach" or "train"), a, b}, fixed when the plan starts.
	next = 0;
	lines_made = 0;    ///< Lines the plan made, so every third one runs Headway.
	pending = null;    ///< What the link being built settled so far, so a load cut mid-link builds the same one.

	constructor(ai, state) {
		this.ai = ai;
		if (state != null) {
			this.jobs = state.jobs;
			this.next = state.next;
			this.lines_made = state.lines_made;
			this.pending = state.pending;
			return;
		}
		this.jobs = [];
		foreach (pair in RailPairs()) this.jobs.append({kind = "train", a = pair[0], b = pair[1]});
		foreach (pair in CoachPairs()) this.jobs.append({kind = "coach", a = pair[0], b = pair[1]});
		Log("link plan " + this.jobs.len() + " links");
	}

	function Save() { return {jobs = this.jobs, next = this.next, lines_made = this.lines_made, pending = this.pending}; }
	function Done() { return this.next >= this.jobs.len(); }
	function Dropped(record) {}

	function Step() {
		if (this.Done()) return;
		local job = this.jobs[this.next];
		if (this.pending == null) this.pending = {};
		if (AITown.IsValidTown(job.a) && AITown.IsValidTown(job.b)) {
			if (job.kind == "train") this.BuildRailLink(job);
			else this.BuildCoachLink(job);
		}
		this.pending = null;
		this.next++;
		if (this.Done()) Log("link plan done at tick " + AIController.GetTick() + ", lines " + AILineList().Count() + " vehicles " + AIVehicleList().Count());
	}

	// Records @p record's line: the one a save cut off before it was recorded, read back from the map, else a new one.
	function MakeLine(record, count) {
		local claimed = this.ai.ClaimLine(record.stops);
		if (AILine.IsValidLine(claimed)) {
			record.line = claimed;
			record.headway = AILine.GetTimetableMode(claimed) == AILine.TM_HEADWAY;
		} else {
			record.headway = this.lines_made % 3 == 2;
			if (!MakeRecordLine(record, count, AILine.SHAPE_LOOP)) return false;
		}
		this.lines_made++;
		this.ai.records.append(record);
		return true;
	}

	function BuildCoachLink(job) {
		local key = "coach " + job.a + "-" + job.b;
		if (this.ai.HasKey(key)) return;
		local name = AITown.GetName(job.a) + "-" + AITown.GetName(job.b);
		local rt = TownRoadType(job.a);
		AIRoad.SetCurrentRoadType(rt);
		if (PickRoadVehicle(this.ai.cargo, rt) == -1) {
			Log("no coach for " + name);
			return;
		}
		local record = NewRecord(job.a, "coach", rt, this.ai.cargo);
		record.town2 = job.b;
		record.key = key;
		record.stops = [CoachStop(job.a), CoachStop(job.b)];
		if (record.stops[0] == -1 || record.stops[1] == -1) {
			Log("no room for a coach stop " + name);
			TearDownPlan(this.ai, record);
			return;
		}
		if (!("path" in this.pending)) {
			local path = FindRoadPath(record.stops[0], record.stops[1]);
			if (path == null) {
				Log("no road path " + name + " over " + AIMap.DistanceManhattan(record.stops[0], record.stops[1]) + " tiles");
				TearDownPlan(this.ai, record);
				return;
			}
			this.pending.path <- path;
		}
		record.path = this.pending.path;
		if (!BuildRoadPath(record.path)) {
			Log("road refused " + name);
			TearDownPlan(this.ai, record);
			return;
		}
		record.depot = TownDepot(job.a, TownRadius(job.a), rt);
		if (record.depot == -1) {
			Log("no room for a coach depot in " + AITown.GetName(job.a));
			TearDownPlan(this.ai, record);
			return;
		}
		Log("coach road " + name + " tiles " + record.path.len() + " via " + Where(record.path[record.path.len() / 2]));
		if (!this.MakeLine(record, COACHES_PER_LINE)) TearDownPlan(this.ai, record);
	}

	function BuildRailLink(job) {
		local key = "train " + job.a + "-" + job.b;
		if (this.ai.HasKey(key)) return;
		local links = 0;
		foreach (record in this.ai.records) if (record.kind == "train") links++;
		if (links >= RAIL_LINKS) return;
		local name = AITown.GetName(job.a) + "-" + AITown.GetName(job.b);
		local train = PickTrain(this.ai.cargo, -1);
		if (train == null) {
			Log("no train for " + name);
			return;
		}
		AIRail.SetCurrentRailType(train.rt);
		if (!("site_a" in this.pending)) this.pending.site_a <- RailSite(job.a, job.b, this.ai.cargo);
		if (!("site_b" in this.pending)) this.pending.site_b <- RailSite(job.b, job.a, this.ai.cargo);
		local site_a = this.pending.site_a;
		local site_b = this.pending.site_b;
		local record = NewRecord(job.a, "train", train.rt, this.ai.cargo);
		record.town2 = job.b;
		if (site_a == null || site_b == null) {
			Log("no room for a station " + name);
			return;
		}
		record.depot = site_a.depot;
		record.stops = [site_a.top, site_b.top];
		if (!BuildRailSite(site_a, true) || !BuildRailSite(site_b, false)) {
			TearDownPlan(this.ai, record);
			return;
		}
		if (!("path" in this.pending)) {
			local path = FindRailPath(site_a, site_b);
			if (path == null) {
				Log("no rail path " + name + " over " + AIMap.DistanceManhattan(site_a.exit, site_b.exit) + " tiles");
				TearDownPlan(this.ai, record);
				return;
			}
			this.pending.path <- path;
		}
		record.path = this.pending.path;
		if (!BuildRailPath(record.path)) {
			Log("rail refused " + name);
			TearDownPlan(this.ai, record);
			return;
		}
		record.key = key;
		record.engine = train.engine;
		record.wagon = train.wagon;
		Log("rail " + name + " track " + record.path.len() + " tiles, exits " + Where(site_a.exit) + " and " + Where(site_b.exit));
		if (!this.MakeLine(record, 1)) TearDownPlan(this.ai, record);
	}
}

// Town ids by population, biggest first, at most @p count.
function BiggestTowns(count) {
	local list = AITownList();
	list.Valuate(AITown.GetPopulation);
	list.Sort(AIList.SORT_BY_VALUE, AIList.SORT_DESCENDING);
	list.KeepTop(count);
	local towns = [];
	foreach (town, _ in list) towns.append(town);
	return towns;
}

function HasPair(pairs, a, b) {
	foreach (pair in pairs) if ((pair[0] == a && pair[1] == b) || (pair[0] == b && pair[1] == a)) return true;
	return false;
}

// Coach pairs: each of the biggest towns with the biggest town COACH_MIN_TILES to COACH_MAX_TILES from it.
function CoachPairs() {
	local pairs = [];
	foreach (a in BiggestTowns(COACH_TOWNS)) {
		local list = AITownList();
		list.Valuate(AITown.GetDistanceManhattanToTile, AITown.GetLocation(a));
		list.KeepBetweenValue(COACH_MIN_TILES - 1, COACH_MAX_TILES + 1);
		list.Valuate(AITown.GetPopulation);
		list.Sort(AIList.SORT_BY_VALUE, AIList.SORT_DESCENDING);
		foreach (b, _ in list) {
			if (HasPair(pairs, a, b)) continue;
			pairs.append([a, b]);
			break;
		}
		if (pairs.len() >= COACH_LINKS) break;
	}
	return pairs;
}

// Rail pairs among the biggest towns, RAIL_MIN_TILES to RAIL_MAX_TILES apart, the biggest summed population first, each
// town in two pairs at most. Twice RAIL_LINKS of them, the rest spares for pairs with no path.
function RailPairs() {
	local towns = BiggestTowns(RAIL_TOWNS);
	local candidates = AIList();
	local found = [];
	foreach (i, a in towns) {
		foreach (j, b in towns) {
			if (j <= i) continue;
			local distance = AIMap.DistanceManhattan(AITown.GetLocation(a), AITown.GetLocation(b));
			if (distance < RAIL_MIN_TILES || distance > RAIL_MAX_TILES) continue;
			candidates.AddItem(found.len(), AITown.GetPopulation(a) + AITown.GetPopulation(b));
			found.append([a, b]);
		}
	}
	candidates.Sort(AIList.SORT_BY_VALUE, AIList.SORT_DESCENDING);
	Log("rail pairs in reach " + found.len());
	local pairs = [];
	local taken = [];
	foreach (k, _ in candidates) {
		local pair = found[k];
		if (Count(taken, pair[0]) >= 2 || Count(taken, pair[1]) >= 2) continue;
		pairs.append(pair);
		taken.extend(pair);
		if (pairs.len() >= RAIL_LINKS * 2) break;
	}
	return pairs;
}

// The coach stop of @p town: this company's stop nearest its centre, else a new one on the nearest straight street.
function CoachStop(town) {
	local centre = AITown.GetLocation(town);
	foreach (tile, _ in TilesAround(centre, TownRadius(town))) {
		if (IsOurStop(tile) && AITile.GetClosestTown(tile) == town) return tile;
	}
	return BuildStopNear(town, centre, 3, [], AIRoad.ROADVEHTYPE_BUS);
}

// A link station's ground in @p town facing town @p toward: a row of TRAIN_PLATFORM + 2 level free tiles along the
// axis toward it, the depot first, the platforms, then the exit the track leaves by, its platforms in reach of homes.
// Returns {top (the platforms' north tile), x (along x), depot, back (the platform at the depot), end (the platform at
// the exit), exit} or null. Nothing is built yet, so a save keeps the site before its station stands.
function RailSite(town, toward, cargo) {
	local centre = AITown.GetLocation(town);
	local dx = AIMap.GetTileX(AITown.GetLocation(toward)) - AIMap.GetTileX(centre);
	local dy = AIMap.GetTileY(AITown.GetLocation(toward)) - AIMap.GetTileY(centre);
	local along_x = abs(dx) >= abs(dy);
	local forward = along_x ? (dx >= 0 ? 1 : -1) : (dy >= 0 ? 1 : -1);
	local step = (along_x ? AIMap.GetTileIndex(1, 0) : AIMap.GetTileIndex(0, 1)) * forward;
	local radius = TownRadius(town);
	local reach = AIStation.GetCoverageRadius(AIStation.STATION_TRAIN);
	local width = along_x ? TRAIN_PLATFORM : 1;
	local height = along_x ? 1 : TRAIN_PLATFORM;
	local middle = Offset(centre, along_x ? forward * radius / 2 : 0, along_x ? 0 : forward * radius / 2);
	if (middle == -1) middle = centre;
	foreach (back, _ in TilesAround(middle, radius + 6)) {
		local depot = back - step;
		local end = back + step * (TRAIN_PLATFORM - 1);
		local exit = end + step;
		local free = true;
		for (local tile = depot; free; tile += step) {
			if (!AITile.IsBuildable(tile) || AITile.GetSlope(tile) != AITile.SLOPE_FLAT) free = false;
			if (tile == exit) break;
		}
		if (!free) continue;
		local top = forward > 0 ? back : end;
		if (AITile.GetCargoAcceptance(top, cargo, width, height, reach) < 8) continue;
		return {top = top, x = along_x, depot = depot, back = back, end = end, exit = exit};
	}
	return null;
}

// Build @p site's station, and its depot when @p with_depot, skipping what stands. Returns whether both stand.
function BuildRailSite(site, with_depot) {
	if (!AIRail.IsRailStationTile(site.top)) {
		local direction = site.x ? AIRail.RAILTRACK_NE_SW : AIRail.RAILTRACK_NW_SE;
		if (!AIRail.BuildRailStation(site.top, direction, 1, TRAIN_PLATFORM, AIStation.STATION_NEW)) {
			Log("station refused " + Where(site.top) + " " + LastError());
			return false;
		}
	}
	if (!with_depot || AIRail.IsRailDepotTile(site.depot)) return true;
	if (AIRail.BuildRailDepot(site.depot, site.back)) return true;
	Log("rail depot refused " + Where(site.depot) + " " + LastError());
	return false;
}
