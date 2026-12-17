// Engine picks, shared by every role: the buildable model with the most capacity times speed for a cargo on a road,
// tram or rail type. Only vehicles of this project's sets load in the games this AI plays, so any buildable engine is one of them.

const TRAIN_PLATFORM = 4; ///< Platform length in tiles of a link station, which a train's length fills at most.

// Whether @p engine is a road vehicle of the road or tram kind @p tram that runs @p cargo.
function RoadEngineCarries(engine, cargo, tram) {
	if (!AIEngine.IsBuildable(engine)) return false;
	local rt = AIEngine.GetRoadType(engine);
	if ((AIRoad.GetRoadTramType(rt) == AIRoad.ROADTRAMTYPES_TRAM) != tram) return false;
	return AIEngine.GetCargoType(engine) == cargo || AIEngine.CanRefitCargo(engine, cargo);
}

function EngineScore(engine) {
	return AIEngine.GetCapacity(engine) * AIEngine.GetMaxSpeed(engine);
}

// The best road vehicle (bus, coach or truck) for @p cargo that runs on road type @p rt, or -1. An intercity line
// wants the fastest, @p fastest, since its riders sit through a long leg, before the most seats.
function PickRoadVehicle(cargo, rt, fastest = false) {
	local best = -1;
	local best_score = 0;
	foreach (engine, _ in AIEngineList(AIVehicle.VT_ROAD)) {
		if (!RoadEngineCarries(engine, cargo, false) || !AIEngine.HasPowerOnRoad(engine, rt)) continue;
		if (AIEngine.IsArticulated(engine) && !AIEngine.CanRunOnRoad(engine, rt)) continue;
		local score = fastest ? AIEngine.GetMaxSpeed(engine) * 1000 + AIEngine.GetCapacity(engine) : EngineScore(engine);
		if (best != -1 && score <= best_score) continue;
		best = engine;
		best_score = score;
	}
	return best;
}

// The truck for @p record's freight line, judged by what each model holds of its cargo when bought at its depot, since
// models count capacity in their own default cargo's units. The best of those a month of the producer's output fills,
// so a full load leaves at least monthly, else the smallest. Any size fits while the output is not known yet.
function PickTruck(record) {
	local output = record.ends == null || !AIIndustry.IsValidIndustry(record.ends[0]) ? 0 : AIIndustry.GetLastMonthProduction(record.ends[0], record.cargo);
	local best = -1;
	local best_score = 0;
	local smallest = -1;
	local smallest_load = 0;
	foreach (engine, _ in AIEngineList(AIVehicle.VT_ROAD)) {
		if (!RoadEngineCarries(engine, record.cargo, false) || !AIEngine.HasPowerOnRoad(engine, record.rt)) continue;
		if (AIEngine.IsArticulated(engine) && !AIEngine.CanRunOnRoad(engine, record.rt)) continue;
		local load = AIVehicle.GetBuildWithRefitCapacity(record.depot, engine, record.cargo);
		if (load <= 0) continue;
		if (smallest == -1 || load < smallest_load) {
			smallest = engine;
			smallest_load = load;
		}
		local score = load * AIEngine.GetMaxSpeed(engine);
		if ((output > 0 && load > output) || (best != -1 && score <= best_score)) continue;
		best = engine;
		best_score = score;
	}
	return best != -1 ? best : smallest;
}

// The best tram for @p cargo that runs on tram type @p rt, or on any tram type the company can build when it is -1.
function PickTram(cargo, rt) {
	local best = -1;
	foreach (engine, _ in AIEngineList(AIVehicle.VT_ROAD)) {
		if (!RoadEngineCarries(engine, cargo, true)) continue;
		if (rt == -1 ? !AIRoad.IsRoadTypeAvailable(AIEngine.GetRoadType(engine)) : !AIEngine.HasPowerOnRoad(engine, rt)) continue;
		if (best == -1 || EngineScore(engine) > EngineScore(best)) best = engine;
	}
	return best;
}

function RailEngineCarries(engine, cargo) {
	return AIEngine.GetCargoType(engine) == cargo || AIEngine.CanRefitCargo(engine, cargo);
}

// The best wagon for @p cargo that runs on rail type @p rt, or -1.
function PickWagon(cargo, rt) {
	local best = -1;
	foreach (engine, _ in AIEngineList(AIVehicle.VT_RAIL)) {
		if (!AIEngine.IsBuildable(engine) || !AIEngine.IsWagon(engine) || !RailEngineCarries(engine, cargo)) continue;
		if (!AIEngine.CanRunOnRail(engine, rt)) continue;
		if (best == -1 || AIEngine.GetCapacity(engine) > AIEngine.GetCapacity(best)) best = engine;
	}
	return best;
}

// The train for @p cargo as {engine, wagon, rt}: a unit that carries it alone, or a locomotive with wagons of it,
// whichever scores best, on a rail type a wagon of it runs on, so a maglev never counts as rail, and on @p only_rt
// unless it is -1. Null when none. Wagons score at four, about what a link platform holds behind a locomotive.
function PickTrain(cargo, only_rt) {
	local best = null;
	local best_score = 0;
	foreach (rt, _ in AIRailTypeList()) {
		if (!AIRail.IsRailTypeAvailable(rt) || (only_rt != -1 && rt != only_rt)) continue;
		local wagon = PickWagon(cargo, rt);
		if (wagon == -1) continue;
		foreach (engine, _ in AIEngineList(AIVehicle.VT_RAIL)) {
			if (!AIEngine.IsBuildable(engine) || AIEngine.IsWagon(engine)) continue;
			if (!AIEngine.HasPowerOnRail(engine, rt) || !AIEngine.CanRunOnRail(engine, rt)) continue;
			local carries = RailEngineCarries(engine, cargo) && AIEngine.GetCapacity(engine) > 0;
			local seats = carries ? AIEngine.GetCapacity(engine) : 4 * AIEngine.GetCapacity(wagon);
			local wagon_speed = AIEngine.GetMaxSpeed(wagon);
			local speed = (carries || wagon_speed == 0) ? AIEngine.GetMaxSpeed(engine) : min(AIEngine.GetMaxSpeed(engine), wagon_speed);
			if (seats * speed <= best_score) continue;
			best_score = seats * speed;
			best = {engine = engine, wagon = carries ? -1 : wagon, rt = rt};
		}
	}
	return best;
}

// A new vehicle of @p engine in @p depot, refitted to @p cargo when it carries another, or an invalid id.
function BuildVehicleFor(depot, engine, cargo) {
	if (AIEngine.GetCargoType(engine) == cargo) return AIVehicle.BuildVehicle(depot, engine);
	return AIVehicle.BuildVehicleWithRefit(depot, engine, cargo);
}

// A train of @p engine in @p depot, with @p wagon wagons of @p cargo behind it up to a platform's length when
// @p wagon is not -1. Returns the train. On a refusal it sells what it built and returns an invalid id.
function BuildTrain(depot, engine, wagon, cargo) {
	local v = wagon == -1 ? BuildVehicleFor(depot, engine, cargo) : AIVehicle.BuildVehicle(depot, engine);
	if (!AIVehicle.IsValidVehicle(v) || wagon == -1) return v;
	while (true) {
		local w = BuildVehicleFor(depot, wagon, cargo);
		if (!AIVehicle.IsValidVehicle(w)) break;
		if (AIVehicle.GetLength(v) + AIVehicle.GetLength(w) > TRAIN_PLATFORM * 16 || !AIVehicle.MoveWagon(w, 0, v, AIVehicle.GetNumWagons(v) - 1)) {
			AIVehicle.SellVehicle(w);
			break;
		}
	}
	if (AIVehicle.GetCapacity(v, cargo) > 0) return v;
	Log("train refused, no wagon coupled " + LastError());
	AIVehicle.SellVehicle(v);
	return AIVehicle.VEHICLE_INVALID;
}

// The model a line's vehicles are bought as now: its members' model while it is still sold, else a fresh pick.
function LineEngine(record) {
	if (record.engine != -1 && AIEngine.IsValidEngine(record.engine) && AIEngine.IsBuildable(record.engine)) {
		if (record.kind != "train" || record.wagon == -1 || AIEngine.IsBuildable(record.wagon)) return record.engine;
	}
	local engine = -1;
	if (record.kind == "train") {
		local train = PickTrain(record.cargo, record.rt);
		if (train != null) {
			engine = train.engine;
			record.wagon = train.wagon;
		}
	} else if (record.kind == "tram") {
		engine = PickTram(record.cargo, record.rt);
	} else if (record.kind == "truck") {
		engine = PickTruck(record);
	} else {
		engine = PickRoadVehicle(record.cargo, record.rt, record.kind == "coach");
	}
	if (engine != -1) record.engine = engine;
	return engine;
}

// A new vehicle for @p record's line in its depot, or an invalid id.
function BuildLineVehicle(record, engine) {
	if (record.kind == "train") return BuildTrain(record.depot, engine, record.wagon, record.cargo);
	return BuildVehicleFor(record.depot, engine, record.cargo);
}
