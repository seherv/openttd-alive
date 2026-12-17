// Every line it logs starts with STORETEST, so run.sh and check.py can grep them out of the debug output.
class StoreTest extends AIController {
	function Start();
}

function Log(message) { AILog.Info("STORETEST " + message); }

function CargoByLabel(label) {
	foreach (cargo, _ in AICargoList()) if (AICargo.GetCargoLabel(cargo) == label) return cargo;
	return -1;
}

// The store industry types, by how the names src/stores.pnml gives them start, since the café's accent fails to compare.
STORE_NAMES <- ["Village Shop", "Grocery", "Caf", "Petrol Station", "General Store", "School", "Service Station", "Restaurant",
	"Supermarket", "Department Store", "Secondary School", "Clinic", "Hospital", "Builders", "University", "Church", "Village Hall",
	"Village Post Office", "Library", "Town Hall", "Post Office", "Police Station", "Fire Station", "Offices", "City Hall",
	"Main Post Office", "Central Library", "Police Headquarters", "Office Block", "Office Tower", "Office Complex", "Office Building",
	"Business Centre"];

function StoreTypes() {
	local types = [];
	foreach (type, _ in AIIndustryTypeList()) {
		// One match each, since "Library" also starts "Library and Social Centre".
		foreach (name in STORE_NAMES) if (AIIndustryType.GetName(type).find(name) == 0) {
			types.append(type);
			break;
		}
	}
	return types;
}

// Each town's residents, and what each tile on the map accepts on its own, its town and its industry, for every tile
// that takes passengers, which every store does. Every store cargo is a probe, so check.py can tell the kinds apart and
// check their lists. Mail is a probe too. A café takes only passengers and mail, and only its mail tells it from a home.
function Census(month) {
	local probes = ["BRED", "DAIR", "MEAT", "EGGS", "BUGS", "FISH", "VEG_", "PETR", "CLTH", "FURN", "GOOD", "MEDS", "WOOD", "STEL", "GLAS", "MAIL", "PASS"];
	local cargos = [];
	foreach (label in probes) cargos.append(CargoByLabel(label));
	Log("census begin " + month);
	foreach (town, _ in AITownList()) Log("town " + town + " residents " + AITown.GetPopulation(town));
	local tiles = AITileList();
	tiles.AddRectangle(AIMap.GetTileIndex(1, 1), AIMap.GetTileIndex(AIMap.GetMapSizeX() - 2, AIMap.GetMapSizeY() - 2));
	foreach (tile, _ in tiles) {
		if (AIRoad.IsRoadTile(tile)) continue;
		local passengers = AITile.GetCargoAcceptance(tile, cargos[cargos.len() - 1], 1, 1, 0);
		if (passengers == 0) continue;
		local line = "tile " + AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile) + " ind " + AIIndustry.GetIndustryID(tile) + " height " + AITile.GetMaxHeight(tile);
		foreach (n, label in probes) line += " " + label + " " + (cargos[n] == -1 ? 0 : AITile.GetCargoAcceptance(tile, cargos[n], 1, 1, 0));
		Log(line);
	}
	Log("census end " + month);
}

// Whether a road borders the tile, as a store founded by a player needs.
function BesideRoad(tile) {
	foreach (offset in [AIMap.GetTileIndex(1, 0), AIMap.GetTileIndex(0, 1)]) {
		if (AIRoad.IsRoadTile(tile + offset) || AIRoad.IsRoadTile(tile - offset)) return true;
	}
	return false;
}

// Tiles drawn in front of a store of up to 2x2 with its north tile at the origin, or on it.
FRONT <- [];
for (local dx = 0; dx < 4; dx++) for (local dy = 0; dy < 4; dy++) if (dx + dy > 0) FRONT.append([dx, dy]);

// How much a store with its north tile here would hide behind: buildings, trees and the fences of farm fields in front.
// Roads hide nothing.
function Cover(tile) {
	local cover = 0;
	foreach (offset in FRONT) {
		local front = tile + AIMap.GetTileIndex(offset[0], offset[1]);
		if (AIRoad.IsRoadTile(front)) continue;
		if (!AITile.IsBuildable(front) || AITile.HasTreeOnTile(front) || AITile.IsFarmTile(front)) cover++;
	}
	return cover;
}

// Clear the trees in front of a store founded at the tile, so the screenshot sees it whole.
function ClearFront(tile) {
	foreach (offset in FRONT) {
		local front = tile + AIMap.GetTileIndex(offset[0], offset[1]);
		if (AITile.HasTreeOnTile(front)) AITile.DemolishTile(front);
	}
}

// The free tiles beside a road where a store could have its north tile, valued by their nearest town. Whole towns, not a
// box round each centre, since a city's middle has no free land and only its outskirts have room.
function StoreSites() {
	local tiles = AITileList();
	tiles.AddRectangle(AIMap.GetTileIndex(1, 1), AIMap.GetTileIndex(AIMap.GetMapSizeX() - 2, AIMap.GetMapSizeY() - 2));
	tiles.Valuate(AITile.IsBuildable);
	tiles.KeepValue(1);
	tiles.Valuate(BesideRoad);
	tiles.KeepValue(1);
	tiles.Valuate(AITile.GetClosestTown);
	return tiles;
}

// Found a store of @p type as a player would, on the one of @p sites with the least in front of it, so the screenshot
// shows one whole. Returns whether it stands.
function FoundOnSite(type, town, sites) {
	sites.Valuate(AITile.IsBuildable);
	sites.KeepValue(1);
	sites.Valuate(Cover);
	sites.Sort(AIList.SORT_BY_VALUE, AIList.SORT_ASCENDING);
	foreach (tile, _ in sites) {
		if (!AIIndustryType.BuildIndustry(type, tile)) continue;
		ClearFront(tile);
		// A store founded later in front would cover this one, and a short 1x1 one entirely. One founded a tile behind
		// the front reaches into it with its own 2x2.
		for (local dx = -1; dx < 4; dx++) for (local dy = -1; dy < 4; dy++) sites.RemoveItem(tile + dx + dy * AIMap.GetMapSizeX());
		Log("found " + AIIndustryType.GetName(type) + " at " + AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile) + " town " + town);
		return true;
	}
	return false;
}

// Found each type in up to 3 towns, the biggest with room first. A small town has free level land by its roads for only
// a few 2x2 stores, so each type founds its first store before any founds a second. Otherwise the types tried first
// take every site. Then one far from every town, which the game must refuse.
function FoundStores() {
	local towns = AITownList();
	towns.Valuate(AITown.GetPopulation);
	towns.Sort(AIList.SORT_BY_VALUE, AIList.SORT_DESCENDING);
	local sites_all = StoreSites();
	local sites = {};
	foreach (town, _ in towns) {
		sites[town] <- AIList();
		sites[town].AddList(sites_all);
		sites[town].KeepValue(town);
	}
	local types = StoreTypes();
	local founded_in = {};
	foreach (type in types) founded_in[type] <- {};
	for (local round = 0; round < 3; round++) {
		foreach (type in types) {
			if (founded_in[type].len() < round) continue;
			foreach (town, _ in towns) {
				if (town in founded_in[type] || !FoundOnSite(type, town, sites[town])) continue;
				founded_in[type][town] <- true;
				break;
			}
			if (founded_in[type].len() == 0) Log("found " + AIIndustryType.GetName(type) + " nowhere: " + AIError.GetLastErrorString());
		}
	}
	local wild = AITileList();
	wild.AddRectangle(AIMap.GetTileIndex(2, 2), AIMap.GetTileIndex(AIMap.GetMapSizeX() - 4, AIMap.GetMapSizeY() - 4));
	wild.Valuate(AITile.IsBuildable);
	wild.KeepValue(1);
	wild.Valuate(function(tile) { return AITown.GetDistanceManhattanToTile(AITile.GetClosestTown(tile), tile); });
	wild.KeepAboveValue(29);
	if (wild.IsEmpty()) {
		Log("wild none");
		return;
	}
	local tile = wild.Begin();
	local type = StoreTypes()[0];
	local built = AIIndustryType.BuildIndustry(type, tile);
	Log("wild " + AIIndustryType.GetName(type) + " at " + AIMap.GetTileX(tile) + "," + AIMap.GetTileY(tile) + (built ? " founded" : " refused: " + AIError.GetLastErrorString()));
}

function StoreTest::Start() {
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	Log("north height " + AITile.GetCornerHeight(AIMap.GetTileIndex(1, 1), AITile.CORNER_N) + " map " + AIMap.GetMapSizeX() + "x" + AIMap.GetMapSizeY());
	// The engine builds every store a town is due on the first tick, so census 0 shows them.
	this.Census(0);
	local month = AIDate.GetMonth(AIDate.GetCurrentDate());
	local months = 0;
	while (true) {
		while (AIDate.GetMonth(AIDate.GetCurrentDate()) == month) this.Sleep(74);
		month = AIDate.GetMonth(AIDate.GetCurrentDate());
		months++;
		this.Census(months);
		// Late, so the town builds little in front of them before the screenshot. Never before m2.scr lists what the
		// engine built by its first monthly step, so none of ours fills a slot it owed.
		if (months == AIController.GetSetting("found_month")) FoundStores();
	}
}
