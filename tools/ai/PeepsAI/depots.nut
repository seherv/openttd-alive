// Depot placement, shared by every role. A depot staffs itself from homes within a walk (docs/design/company-jobs.md),
// so a town depot goes among the houses, nearest the centre first.

// This company's road depot of road type @p rt within @p radius of @p centre, or -1, so a reloaded plan builds no second one.
function OurDepotNear(centre, radius, rt) {
	AIRoad.SetCurrentRoadType(rt);
	foreach (tile, _ in TilesAround(centre, radius)) {
		if (!AIRoad.IsRoadDepotTile(tile) || AITile.GetOwner(tile) != AICompany.ResolveCompanyID(AICompany.COMPANY_SELF)) continue;
		if (AIRoad.HasRoadType(tile, rt)) return tile;
	}
	return -1;
}

// This company's road depot of road type @p rt opening onto one of @p fronts, or -1. A depot merely near a route can
// sit on another line's road, which its vehicles never leave.
function OurDepotBeside(fronts, rt) {
	local self = AICompany.ResolveCompanyID(AICompany.COMPANY_SELF);
	foreach (front in fronts) {
		foreach (step in [AIMap.GetTileIndex(1, 0), AIMap.GetTileIndex(-1, 0), AIMap.GetTileIndex(0, 1), AIMap.GetTileIndex(0, -1)]) {
			local tile = front + step;
			if (!AIRoad.IsRoadDepotTile(tile) || AITile.GetOwner(tile) != self || !AIRoad.HasRoadType(tile, rt)) continue;
			if (AIRoad.GetRoadDepotFrontTile(tile) == front) return tile;
		}
	}
	return -1;
}

// Build a depot of the current road type on a free tile beside one of @p fronts, a road tile it opens onto, and join
// it to that tile. Tries the fronts in order. Returns the depot tile or -1.
function BuildDepotBeside(fronts) {
	local steps = [AIMap.GetTileIndex(1, 0), AIMap.GetTileIndex(-1, 0), AIMap.GetTileIndex(0, 1), AIMap.GetTileIndex(0, -1)];
	local refusals = 0;
	foreach (front in fronts) {
		if (!AIRoad.IsRoadTile(front) || AITile.IsStationTile(front) || AIRail.IsLevelCrossingTile(front)) continue;
		foreach (step in steps) {
			local tile = front + step;
			if (!AITile.IsBuildable(tile) || AITile.GetSlope(tile) != AITile.SLOPE_FLAT) continue;
			if (!AIRoad.BuildRoadDepot(tile, front)) {
				Log("depot refused " + Where(tile) + " " + LastError());
				if (++refusals >= 8) return -1;
				continue;
			}
			if (AIRoad.BuildRoad(front, tile) || AIRoad.AreRoadTilesConnected(front, tile)) return tile;
			Log("depot road refused " + Where(tile) + " " + LastError());
			AITile.DemolishTile(tile);
		}
	}
	return -1;
}

// A bus depot among @p town's homes on its streets of road type @p rt, reusing one of this company's there. Returns the tile or -1.
function TownDepot(town, radius, rt) {
	AIRoad.SetCurrentRoadType(rt);
	local centre = AITown.GetLocation(town);
	local depot = OurDepotNear(centre, radius, rt);
	if (depot != -1) return depot;
	local fronts = [];
	foreach (tile, _ in TilesAround(centre, radius)) {
		if (AIMap.DistanceManhattan(tile, centre) < 2) continue;
		if (AIRoad.IsRoadTile(tile) && AIRoad.HasRoadType(tile, rt) && AITile.GetClosestTown(tile) == town) fronts.append(tile);
	}
	depot = BuildDepotBeside(fronts);
	if (depot != -1) Log("depot " + AITown.GetName(town) + " " + Where(depot));
	return depot;
}

// This company's rail depot within @p radius of @p centre, or -1.
function OurRailDepotNear(centre, radius) {
	local self = AICompany.ResolveCompanyID(AICompany.COMPANY_SELF);
	foreach (tile, _ in TilesAround(centre, radius)) {
		if (AIRail.IsRailDepotTile(tile) && AITile.GetOwner(tile) == self) return tile;
	}
	return -1;
}
