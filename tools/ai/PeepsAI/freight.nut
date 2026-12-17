// The freight role (docs/design/testing-ais.md): truck chains that end in the project's stores and power stations, food into
// groceries first, since no stock AI ever brought it, then goods and medicine into stores and clinics, then coal. A link
// whose producer makes its cargo from others gets a feeder link into that producer, up to FEEDER_DEPTH deep. One link per step.

const FOOD_TAKERS = 4;
const GOODS_TAKERS = 2;
const MEDS_TAKERS = 1;
const COAL_TAKERS = 2;
const TAKER_TOWNS = 8;          ///< Biggest towns whose stores a chain ends in. Medicine goes to any town's clinic, since
                                ///< few pharma labs stand within a fed chain's reach of a big town.
const PRODUCER_MIN_TILES = 8;
const PRODUCER_MAX_TILES = 90;
const FEEDER_DEPTH = 2;
const TRUCKS_PER_LINE = 2;
const PRODUCER_TRIES = 3;       ///< Producers a link tries in turn, each when the link to the one before failed.

class FreightRole {
	ai = null;
	jobs = null;    ///< Links to build in order: {chain (a name for the log), cargos (any of which the taker takes), taker
	                ///< (an industry, or -1 to pick a new store), depth (links between it and the chain's store)}.
	next = 0;
	lines_made = 0; ///< Lines the plan made, so every third one runs Headway.
	pending = null; ///< What the link being built settled so far, so a load cut mid-link builds the same one.
	start = 0;      ///< The economy month the role started in, whose industries have no output on record yet.

	constructor(ai, state) {
		this.ai = ai;
		if (state != null) {
			this.jobs = state.jobs;
			this.next = state.next;
			this.lines_made = state.lines_made;
			this.pending = state.pending;
			this.start = state.start;
			return;
		}
		this.start = EconomyMonth();
	}

	// The links in priority order, planned once a month's output is known, since FindProducer and PickTruck weigh it.
	function Plan() {
		local jobs = [];
		local chains = [
			["food", ["VEG_", "EGGS", "BRED", "DAIR", "MEAT", "BUGS", "FISH"], FOOD_TAKERS],
			["goods", ["GOOD", "CLTH", "FURN"], GOODS_TAKERS],
			["meds", ["MEDS"], MEDS_TAKERS],
			["coal", ["COAL"], COAL_TAKERS],
		];
		foreach (chain in chains) {
			local cargos = CargosOf(chain[1]);
			foreach (taker in ChainTakers(chain[0], cargos, chain[2], [])) jobs.append({chain = chain[0], cargos = cargos, taker = taker, depth = 0});
		}
		// A save while the list fills stores half of it, and the load takes that as the whole plan.
		this.jobs = jobs;
		local text = "";
		foreach (job in this.jobs) text += " " + job.chain + " " + AIIndustry.GetName(job.taker);
		Log("freight plan " + this.jobs.len() + " links:" + text);
	}

	function Save() { return {jobs = this.jobs, next = this.next, lines_made = this.lines_made, pending = this.pending, start = this.start}; }
	function Done() { return this.jobs != null && this.next >= this.jobs.len(); }

	// A line whose producer or taker closed comes back as a link to build: the same store fed from another producer, or
	// another store when its store closed. A feeder whose taker closed is left to its chain's link, which plans anew.
	function Dropped(record) {
		if (record.want == null) return;
		local job = clone record.want;
		if (!IndustryStands(job.taker, record.ends_at[1])) {
			if (job.depth > 0) return;
			job.taker = -1;
		}
		Log("replan " + job.chain + " link of " + RecordName(record));
		this.jobs.append(job);
	}

	function Step() {
		if (this.jobs == null) {
			if (EconomyMonth() == this.start) return;
			this.Plan();
		}
		if (this.Done()) return;
		local job = this.jobs[this.next];
		if (this.pending == null) this.pending = {};
		this.BuildChainLink(job);
		this.pending = null;
		this.next++;
		if (this.Done()) Log("freight plan done at tick " + AIController.GetTick() + ", lines " + AILineList().Count() + " vehicles " + AIVehicleList().Count());
	}

	function MakeLine(record) {
		local claimed = this.ai.ClaimLine(record.stops);
		if (AILine.IsValidLine(claimed)) {
			record.line = claimed;
			record.headway = AILine.GetTimetableMode(claimed) == AILine.TM_HEADWAY;
		} else {
			record.headway = this.lines_made % 3 == 2;
			if (!MakeRecordLine(record, TRUCKS_PER_LINE, AILine.SHAPE_LOOP)) return false;
		}
		this.lines_made++;
		this.ai.records.append(record);
		return true;
	}

	function BuildChainLink(job) {
		if ("taker_at" in this.pending && !IndustryStands(job.taker, this.pending.taker_at)) {
			// The taker closed after a load cut this link short, so the stops built for it come down.
			this.TearDownPending(job.chain + " into " + job.taker);
			this.pending = {};
		}
		if (!AIIndustry.IsValidIndustry(job.taker)) {
			local takers = ChainTakers(job.chain, job.cargos, 1, this.Takers());
			if (takers.len() == 0) {
				Log("no store left for " + job.chain);
				return;
			}
			job.taker = takers[0];
		}
		if (!("tried" in this.pending)) this.pending = {tried = [], taker_at = AIIndustry.GetLocation(job.taker)};
		while (this.pending.tried.len() < PRODUCER_TRIES) {
			if (!("source" in this.pending)) {
				local source = FindProducer(job, this.Producers(), this.pending.tried);
				if (source == null) {
					Log("no producer for " + job.chain + " into " + AIIndustry.GetName(job.taker));
					return;
				}
				this.pending.source <- source;
			}
			local producer = this.pending.source.industry;
			local cargo = this.pending.source.cargo;
			if (!IndustryStands(producer, this.pending.source.at)) {
				// The producer closed after a load cut its link short, so the stops built for it come down.
				this.TearDownPending(AICargo.GetCargoLabel(cargo) + " " + producer);
				this.SkipProducer(producer);
				continue;
			}
			local name = AICargo.GetCargoLabel(cargo) + " " + AIIndustry.GetName(producer) + " (" + producer + ") to " +
				AIIndustry.GetName(job.taker) + " (" + job.taker + ")";
			local key = "truck " + producer + "-" + job.taker + "-" + cargo;
			if (this.ai.HasKey(key) || this.BuildTruckLink(job, producer, cargo, key, name)) {
				this.AddFeeder(job, producer);
				return;
			}
			this.SkipProducer(producer);
		}
	}

	// Leave @p producer out of this link's next try, which settles its own stops and road.
	function SkipProducer(producer) {
		this.pending = {tried = this.pending.tried, taker_at = this.pending.taker_at};
		this.pending.tried.append(producer);
	}

	// Tear down the stops built for a link cut short, logged as @p name.
	function TearDownPending(name) {
		local stops = [];
		foreach (end in ["pickup", "drop"]) if (end in this.pending && this.pending[end] != -1) stops.append(this.pending[end]);
		local built = {kind = "truck", rt = -1, path = [], stops = stops, depot = -1};
		TearDown(this.ai, NewTeardown("truck " + name + " plan", built, []));
	}

	// Returns whether the line stands.
	function BuildTruckLink(job, producer, cargo, key, name) {
		local town = AITile.GetClosestTown(AIIndustry.GetLocation(job.taker));
		local rt = TruckRoadType(cargo, TownRoadType(town));
		if (rt == -1) {
			Log("no truck for " + name);
			return false;
		}
		AIRoad.SetCurrentRoadType(rt);
		local record = NewRecord(town, "truck", rt, cargo);
		local used = this.ai.UsedStations();
		if (!("pickup" in this.pending)) this.pending.pickup <- FreightStop(producer, cargo, true, AIIndustry.GetLocation(job.taker), used);
		if (!("drop" in this.pending)) {
			// The pickup is in no line yet, so a taker beside its producer will otherwise get the pickup as its drop.
			if (this.pending.pickup != -1) used.append(AIStation.GetStationID(this.pending.pickup));
			this.pending.drop <- FreightStop(job.taker, cargo, false, AIIndustry.GetLocation(producer), used);
		}
		local stops = [this.pending.pickup, this.pending.drop];
		record.stops = stops;
		if (stops[0] == -1 || stops[1] == -1) {
			Log("no room for a truck stop " + name + " pickup " + stops[0] + " drop " + stops[1] + " taker takes " + AIIndustry.IsCargoAccepted(job.taker, cargo));
			TearDownPlan(this.ai, record);
			return false;
		}
		if (!("path" in this.pending)) {
			local path = FindRoadPath(stops[0], stops[1]);
			if (path == null) {
				Log("no road path " + name + " over " + AIMap.DistanceManhattan(stops[0], stops[1]) + " tiles");
				TearDownPlan(this.ai, record);
				return false;
			}
			this.pending.path <- path;
		}
		local path = this.pending.path;
		if (!BuildRoadPath(path)) {
			Log("road refused " + name);
			TearDownPlan(this.ai, record);
			return false;
		}
		StubStopEnds(stops[0]);
		StubStopEnds(stops[1]);
		record.key = key;
		record.path = path;
		record.ends = [producer, job.taker];
		record.ends_at = [AIIndustry.GetLocation(producer), AIIndustry.GetLocation(job.taker)];
		record.want = job;
		record.depth = job.depth;
		local fronts = path.slice(1, min(path.len(), 16));
		record.depot = OurDepotBeside(fronts, rt);
		if (record.depot == -1) record.depot = BuildDepotBeside(fronts);
		if (record.depot == -1) {
			Log("no room for a truck depot " + name);
			TearDownPlan(this.ai, record);
			return false;
		}
		Log("truck road " + name + " tiles " + path.len() + " via " + Where(path[path.len() / 2]));
		if (this.MakeLine(record)) return true;
		TearDownPlan(this.ai, record);
		return false;
	}

	// A feeder link into @p producer right after @p job, when it makes its cargo from others and the chain can go deeper.
	function AddFeeder(job, producer) {
		local type = AIIndustry.GetIndustryType(producer);
		if (AIIndustryType.IsRawIndustry(type) || job.depth + 1 > FEEDER_DEPTH) return;
		local cargos = FeederCargos(type);
		if (cargos.len() == 0) return;
		local after = this.next + 1;
		if (after < this.jobs.len() && this.jobs[after].taker == producer) return;
		this.jobs.insert(after, {chain = job.chain, cargos = cargos, taker = producer, depth = job.depth + 1});
	}

	function Producers() {
		local producers = [];
		foreach (record in this.ai.records) if (record.ends != null) producers.append(record.ends[0]);
		return producers;
	}

	function Takers() {
		local takers = [];
		foreach (record in this.ai.records) if (record.ends != null) takers.append(record.ends[1]);
		return takers;
	}
}

function CargosOf(labels) {
	local cargos = [];
	foreach (cargo, _ in AICargoList()) if (Contains(labels, AICargo.GetCargoLabel(cargo))) cargos.append(cargo);
	return cargos;
}

// Whether industries of @p type take cargo and make none: our stores and power stations.
function IsEndType(type) {
	return AIIndustryType.GetProducedCargo(type).IsEmpty();
}

// Grocery stores first, since their shelves feed homes and no other company stocks them.
function IsGroceryType(type) {
	return Contains(["Grocery", "Supermarket", "Village Shop"], AIIndustryType.GetName(type));
}

// Up to @p count end industries that take any of @p cargos in the towns @p chain ends in, one a town, groceries first,
// then by the town's size. Leaves out @p skip and those with no producer in reach.
function ChainTakers(chain, cargos, count, skip) {
	local towns = BiggestTowns(chain == "meds" ? AITownList().Count() : TAKER_TOWNS);
	local list = AIList();
	foreach (cargo in cargos) {
		foreach (industry, _ in AIIndustryList_CargoAccepting(cargo)) {
			local type = AIIndustry.GetIndustryType(industry);
			if (!IsEndType(type) || Contains(skip, industry)) continue;
			local rank = IndexOf(towns, AITile.GetClosestTown(AIIndustry.GetLocation(industry)));
			if (rank == -1) continue;
			list.AddItem(industry, (IsGroceryType(type) ? 0 : 100000) + rank);
		}
	}
	list.Sort(AIList.SORT_BY_VALUE, AIList.SORT_ASCENDING);
	local takers = [];
	local served = [];
	foreach (industry, _ in list) {
		local town = AITile.GetClosestTown(AIIndustry.GetLocation(industry));
		if (Contains(served, town)) continue;
		if (FindProducer({cargos = cargos, taker = industry, depth = 0}, [], []) == null) continue;
		takers.append(industry);
		served.append(town);
		if (takers.len() >= count) break;
	}
	return takers;
}

// The producer @p job's taker gets its cargo from, as {industry, cargo}: within PRODUCER_MIN_TILES to
// PRODUCER_MAX_TILES, not on water, and a processing one only while it makes something or the feeders the chain has
// left can bring it its main input. Raw before processing, a producer not in @p used before one in it, then the
// nearest by distance over output, so a busy producer a bit further fills its trucks sooner. Leaves out @p skip. Null
// when none.
function FindProducer(job, used, skip) {
	local best = null;
	local best_score = 0;
	local taker_tile = AIIndustry.GetLocation(job.taker);
	foreach (cargo in job.cargos) {
		if (AIIndustry.IsCargoAccepted(job.taker, cargo) == AIIndustry.CAS_NOT_ACCEPTED) continue;
		foreach (industry, _ in AIIndustryList_CargoProducing(cargo)) {
			if (industry == job.taker || AIIndustry.IsBuiltOnWater(industry) || Contains(skip, industry)) continue;
			local distance = AIIndustry.GetDistanceManhattanToTile(industry, taker_tile);
			if (distance < PRODUCER_MIN_TILES || distance > PRODUCER_MAX_TILES) continue;
			local output = AIIndustry.GetLastMonthProduction(industry, cargo);
			local raw = AIIndustryType.IsRawIndustry(AIIndustry.GetIndustryType(industry));
			if (!raw && output == 0 && !HasInputInReach(industry, FEEDER_DEPTH - job.depth)) continue;
			local score = (raw ? 0 : 2000) + (Contains(used, industry) ? 1000 : 0) + distance * 100 / (100 + output);
			if (best != null && score >= best_score) continue;
			best = {industry = industry, cargo = cargo, at = AIIndustry.GetLocation(industry)};
			best_score = score;
		}
	}
	return best;
}

// Whether feeders @p levels deep can bring @p industry its main input: a raw producer of it in feeder reach, or a
// processing one that makes it now or is fed in turn one level further down.
function HasInputInReach(industry, levels) {
	if (levels <= 0) return false;
	local tile = AIIndustry.GetLocation(industry);
	foreach (cargo in FeederCargos(AIIndustry.GetIndustryType(industry))) {
		foreach (producer, _ in AIIndustryList_CargoProducing(cargo)) {
			if (producer == industry || AIIndustry.IsBuiltOnWater(producer)) continue;
			local distance = AIIndustry.GetDistanceManhattanToTile(producer, tile);
			if (distance < PRODUCER_MIN_TILES || distance > PRODUCER_MAX_TILES) continue;
			if (AIIndustryType.IsRawIndustry(AIIndustry.GetIndustryType(producer))) return true;
			if (AIIndustry.GetLastMonthProduction(producer, cargo) > 0 || HasInputInReach(producer, levels - 1)) return true;
		}
	}
	return false;
}

// Main inputs of the industry set's factories with several inputs, by local id. A factory works its other inputs only
// while its main input is in stock (docs/design/industry-workers-step-a-stage-6.md), and the script API does not list
// the main input first, so a feeder of another input would fill an intake that never opens. The list omits types marked
// peeps/any_input and types with one input.
const INDUSTRY_SET_GRFID = 0x4F414901; ///< "OAI\x01", industryset/src/peeps_industries.pnml.
::MAIN_INPUT_LABELS <- [[16, "IORE"], [21, "TEXT"], [22, "WOOD"], [23, "STEL"], [24, "CHEM"]];
::main_inputs <- null; ///< Resolved MAIN_INPUT_LABELS, {industry type: cargo}, made on first use.

// The cargos a feeder brings an industry of @p type: its main input, else each cargo it takes.
function FeederCargos(type) {
	if (::main_inputs == null) {
		::main_inputs = {};
		foreach (pair in MAIN_INPUT_LABELS) {
			local resolved = AIIndustryType.ResolveNewGRFID(INDUSTRY_SET_GRFID, pair[0]);
			local cargos = CargosOf([pair[1]]);
			if (AIIndustryType.IsValidIndustryType(resolved) && cargos.len() == 1) ::main_inputs[resolved] <- cargos[0];
		}
	}
	if (type in ::main_inputs) return [::main_inputs[type]];
	local cargos = [];
	foreach (cargo, _ in AIIndustryType.GetAcceptedCargo(type)) cargos.append(cargo);
	return cargos;
}

// A road type a truck for @p cargo runs on, @p preferred first. -1 when none.
function TruckRoadType(cargo, preferred) {
	if (preferred != -1 && PickRoadVehicle(cargo, preferred) != -1) return preferred;
	foreach (rt, _ in AIRoadTypeList(AIRoad.ROADTRAMTYPES_ROAD)) {
		if (AIRoad.IsRoadTypeAvailable(rt) && PickRoadVehicle(cargo, rt) != -1) return rt;
	}
	return -1;
}
