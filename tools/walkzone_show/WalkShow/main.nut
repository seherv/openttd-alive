// Every line it logs starts with WALKSHOW, so shots.py reads where each part of the scene is from the run log.
// The scene sits east of the biggest town, so it stands in front of the town on screen. The AI clears and levels land
// and lays a railway along y. A road crosses it at a level crossing 2 rows north of the town's centre row, and a road
// bridges over it 1 row south. A road along y 2 tiles east of the railway joins the two, with a bus stop on it a row
// north of the centre, so the railway cuts the stop's walk zone and the crossing and the bridge join it. A rail
// station sits on the railway further north, a lorry-only stop on the crossing road's east end and a canal along y east
// of the bus stop. North-east of the bus stop a mixed station joins a bus stop to a rail platform 3 tiles north of it,
// so a tile just south of its bus part is far nearer that part than the platform.
class WalkShow extends AIController {
	loaded = false; // a loaded game holds the scene already
	function Start();
	function Save() { return {scene = 1}; }
	function Load(version, data) { this.loaded = true; }
}

const CONCRETE_BEAM_BRIDGE = 1; // a bridge type ID in the game's own table

function Log(message) { AILog.Info("WALKSHOW " + message); }
function T(x, y) { return AIMap.GetTileIndex(x, y); }

function Check(ok, what) {
	if (!ok) Log("fail " + what + " " + AIError.GetLastErrorString());
	return ok;
}

// Land the scene can take without demolishing: buildable and dry, sloped or not, since ClearScene levels it.
function IsOpen(x, y) {
	local tile = T(x, y);
	return AIMap.IsValidTile(tile) && AITile.IsBuildable(tile) && !AITile.IsWaterTile(tile);
}

// The railway's column: the nearest east of the town's centre where at most 30 tiles from 1 west of it to 10 east,
// over the 25 rows round the centre row, are not open land, so the town's houses stand just west of it.
function FindColumn(cx, cy) {
	for (local r = cx + 3; r < cx + 40 && r < AIMap.GetMapSizeX() - 14; r++) {
		local blocked = 0;
		for (local x = r - 1; x <= r + 10; x++) {
			for (local y = cy - 12; y <= cy + 12; y++) blocked += IsOpen(x, y) ? 0 : 1;
		}
		if (blocked > 30) continue;
		Log("column " + r + " blocked " + blocked);
		return r;
	}
	return -1;
}

// Clears and levels the scene's land from 2 tiles west of the railway to 10 east, to the height of its north-west corner.
function ClearScene(r, cy) {
	for (local x = r - 2; x <= r + 10; x++) {
		for (local y = cy - 12; y <= cy + 12; y++) {
			local tile = T(x, y);
			if (!AITile.IsBuildable(tile) || AITile.HasTreeOnTile(tile)) AITile.DemolishTile(tile);
		}
	}
	Check(AITile.LevelTiles(T(r - 2, cy - 12), T(r + 11, cy + 13)), "level");
}

// Road west from (x, y) a tile at a time until it meets the town's roads or something it cannot build over.
function RoadWest(x, y) {
	for (local k = 0; k < 16; k++) {
		local next = T(x - k - 1, y);
		local joined = AIRoad.IsRoadTile(next);
		if (!AIRoad.BuildRoad(T(x - k, y), next) || joined) return;
	}
}

function WalkShow::Start() {
	if (this.loaded) while (true) this.Sleep(1000);
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	AIRoad.SetCurrentRoadType(AIRoad.ROADTYPE_ROAD);
	local railtypes = AIRailTypeList();
	AIRail.SetCurrentRailType(railtypes.Begin());
	local towns = AITownList();
	towns.Valuate(AITown.GetPopulation);
	towns.Sort(AIList.SORT_BY_VALUE, false);
	local town = towns.Begin();
	local centre = AITown.GetLocation(town);
	local cx = AIMap.GetTileX(centre);
	local cy = AIMap.GetTileY(centre);
	Log("town " + town + " " + AITown.GetName(town) + " at " + cx + " " + cy + " population " + AITown.GetPopulation(town));
	local r = FindColumn(cx, cy);
	if (r == -1) {
		Log("fail no land east of the town");
		return;
	}
	ClearScene(r, cy);
	local north = cy - 2;
	local south = cy + 1;

	// The rail station first, on clear land, then the railway runs on from its south end.
	Check(AIRail.BuildRailStation(T(r, cy - 11), AIRail.RAILTRACK_NW_SE, 1, 4, AIStation.STATION_NEW), "rail station");
	Check(AIRail.BuildRail(T(r, cy - 8), T(r, cy - 7), T(r, cy + 12)), "railway");
	Check(AIRoad.BuildRoad(T(r + 9, north), T(r - 1, north)), "crossing road");
	Check(AIRail.IsLevelCrossingTile(T(r, north)), "level crossing");
	RoadWest(r - 1, north);
	Check(AIBridge.BuildBridge(AIVehicle.VT_ROAD, CONCRETE_BEAM_BRIDGE, T(r + 1, south), T(r - 1, south)), "bridge");
	Check(AIRoad.BuildRoad(T(r + 6, south), T(r + 1, south)), "bridge road east");
	RoadWest(r - 1, south);
	Check(AIRoad.BuildRoad(T(r + 2, north), T(r + 2, south)), "side road");
	Check(AIRoad.BuildDriveThroughRoadStation(T(r + 2, cy - 1), T(r + 2, cy), AIRoad.ROADVEHTYPE_BUS, AIStation.STATION_NEW), "bus stop");
	Check(AIRoad.BuildDriveThroughRoadStation(T(r + 8, north), T(r + 7, north), AIRoad.ROADVEHTYPE_TRUCK, AIStation.STATION_NEW), "truck stop");
	for (local y = cy + 2; y <= cy + 10; y++) Check(AIMarine.BuildCanal(T(r + 8, y)), "canal");
	Check(AIRail.BuildRailStation(T(r + 5, cy - 11), AIRail.RAILTRACK_NW_SE, 1, 3, AIStation.STATION_NEW), "mixed platform");
	local mixed = AIStation.GetStationID(T(r + 5, cy - 11));
	Check(AIRoad.BuildRoad(T(r + 3, cy - 6), T(r + 7, cy - 6)), "mixed road");
	Check(AIRoad.BuildDriveThroughRoadStation(T(r + 5, cy - 6), T(r + 6, cy - 6), AIRoad.ROADVEHTYPE_BUS, mixed), "mixed bus stop");

	Log("rail " + r + " north " + north + " south " + south + " centre " + cx + " " + cy);
	Log("bus " + AIStation.GetStationID(T(r + 2, cy - 1)) + " " + (r + 2) + " " + (cy - 1));
	Log("railstation " + AIStation.GetStationID(T(r, cy - 11)) + " " + r + " " + (cy - 11));
	Log("truck " + AIStation.GetStationID(T(r + 8, north)) + " " + (r + 8) + " " + north);
	Log("crossing " + r + " " + north);
	Log("bridge " + (r + 1) + " " + south);
	Log("canal " + (r + 8) + " " + (cy + 2) + " " + (cy + 10));
	Log("mixed " + mixed + " bus " + (r + 5) + " " + (cy - 6) + " rail " + (r + 5) + " " + (cy - 9) + " joined " + (AIStation.GetStationID(T(r + 5, cy - 6)) == mixed ? 1 : 0));
	Log("built");
	while (true) this.Sleep(1000);
}
