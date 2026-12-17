// Shared helpers. Every line the AI logs starts with PEEPSAI, so run.sh can grep its log out of the game's output.

function Log(message) { AILog.Info("PEEPSAI " + AIDate.GetYear(AIDate.GetCurrentDate()) + "-" + AIDate.GetMonth(AIDate.GetCurrentDate()) + " " + message); }
function Where(tile) { return AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile); }
function LastError() { return AIError.GetLastErrorString(); }

function ISqrt(n) {
	if (n <= 0) return 0;
	local r = n;
	local next = (r + 1) / 2;
	while (next < r) {
		r = next;
		next = (r + n / r) / 2;
	}
	return r;
}

// The cargo peeps ride as: the passenger class cargo labelled PASS, else the first passenger class cargo.
function PassengerCargo() {
	local first = -1;
	foreach (cargo, _ in AICargoList()) {
		if (!AICargo.HasCargoClass(cargo, AICargo.CC_PASSENGERS)) continue;
		if (AICargo.GetCargoLabel(cargo) == "PASS") return cargo;
		if (first == -1) first = cargo;
	}
	return first;
}

// How far a town's houses reach from its centre, read from its house count, at least 4 tiles.
function TownRadius(town) {
	return max(4, ISqrt(AITown.GetHouseCount(town) * 13 / 10));
}

// The street road type of a town: the road (not tram) type its centre tile has, else the first road type.
function TownRoadType(town) {
	local centre = AITown.GetLocation(town);
	local first = -1;
	foreach (rt, _ in AIRoadTypeList(AIRoad.ROADTRAMTYPES_ROAD)) {
		if (first == -1) first = rt;
		if (AIRoad.HasRoadType(centre, rt)) return rt;
	}
	return first;
}

// Offsets for @p count points spread round a circle of @p radius, as [dx, dy] pairs, every 360 / count degrees.
function RingOffsets(count, radius) {
	// Sine of 0, 15, 30 ... 345 degrees, times 1000.
	local sines = [0, 259, 500, 707, 866, 966, 1000, 966, 866, 707, 500, 259, 0, -259, -500, -707, -866, -966, -1000, -966, -866, -707, -500, -259];
	local out = [];
	for (local k = 0; k < count; k++) {
		local step = k * 24 / count;
		local sine = sines[step];
		local cosine = sines[(step + 6) % 24];
		out.append([cosine * radius / 1000, sine * radius / 1000]);
	}
	return out;
}

// The tile @p dx, @p dy from @p tile, or -1 off the map.
function Offset(tile, dx, dy) {
	local x = AIMap.GetTileX(tile) + dx;
	local y = AIMap.GetTileY(tile) + dy;
	if (x < 1 || y < 1 || x >= AIMap.GetMapSizeX() - 1 || y >= AIMap.GetMapSizeY() - 1) return -1;
	return AIMap.GetTileIndex(x, y);
}

// Tiles of the square @p radius round @p centre, nearest first.
function TilesAround(centre, radius) {
	local list = AITileList();
	local x = AIMap.GetTileX(centre);
	local y = AIMap.GetTileY(centre);
	local x0 = max(1, x - radius);
	local y0 = max(1, y - radius);
	local x1 = min(AIMap.GetMapSizeX() - 2, x + radius);
	local y1 = min(AIMap.GetMapSizeY() - 2, y + radius);
	list.AddRectangle(AIMap.GetTileIndex(x0, y0), AIMap.GetTileIndex(x1, y1));
	list.Valuate(AIMap.DistanceManhattan, centre);
	list.Sort(AIList.SORT_BY_VALUE, AIList.SORT_ASCENDING);
	return list;
}

// Empties the event queue so it never grows, and logs each lost vehicle and each crash of this company's vehicles, which
// upkeep replaces.
function DrainEvents() {
	while (AIEventController.IsEventWaiting()) {
		local event = AIEventController.GetNextEvent();
		if (event.GetEventType() == AIEvent.ET_VEHICLE_LOST) {
			local v = AIEventVehicleLost.Convert(event).GetVehicleID();
			Log("lost " + v + " at " + Where(AIVehicle.GetLocation(v)));
			continue;
		}
		if (event.GetEventType() != AIEvent.ET_VEHICLE_CRASHED) continue;
		local crash = AIEventVehicleCrashed.Convert(event);
		Log("crash " + crash.GetVehicleID() + " at " + Where(crash.GetCrashSite()) + " reason " + crash.GetCrashReason());
	}
}

function IndexOf(array, value) {
	foreach (k, item in array) if (item == value) return k;
	return -1;
}

function Contains(array, value) {
	return IndexOf(array, value) != -1;
}

function Count(array, value) {
	local count = 0;
	foreach (item in array) if (item == value) count++;
	return count;
}

// The current economy month as a single count, to tell one month from the next.
function EconomyMonth() {
	local date = AIDate.GetCurrentDate();
	return AIDate.GetYear(date) * 12 + AIDate.GetMonth(date);
}
