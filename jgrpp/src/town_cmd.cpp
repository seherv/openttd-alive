/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file town_cmd.cpp Handling of town tiles. */

#include "stdafx.h"
#include "misc/history_type.hpp"
#include "misc/history_func.hpp"
#include "road.h"
#include "road_internal.h" /* Cleaning up road bits */
#include "road_cmd.h"
#include "road_func.h"
#include "road_stair.h"
#include "landscape.h"
#include "landscape_cmd.h"
#include "viewport_func.h"
#include "viewport_kdtree.h"
#include "command_func.h"
#include "company_func.h"
#include "industry.h"
#include "industry_fields.h"
#include "airport_modular.h"
#include "station_base.h"
#include "waypoint_base.h"
#include "station_kdtree.h"
#include "company_base.h"
#include "news_func.h"
#include "error.h"
#include "object.h"
#include "genworld.h"
#include "newgrf_debug.h"
#include "newgrf_house.h"
#include "autoslope.h"
#include "tunnelbridge.h"
#include "tunnelbridge_cmd.h"
#include "tunnelbridge_map.h"
#include "strings_func.h"
#include "window_func.h"
#include "string_func.h"
#include "newgrf_cargo.h"
#include "cheat_type.h"
#include "animated_tile_func.h"
#include "date_func.h"
#include "subsidy_func.h"
#include "core/pool_func.hpp"
#include "town.h"
#include "town_cmd.h"
#include "town_kdtree.h"
#include "townname_func.h"
#include "core/random_func.hpp"
#include "core/backup_type.hpp"
#include "linkgraph/linkgraph.h"
#include "depot_base.h"
#include "roadveh.h"
#include "vehicle_func.h"
#include "object_map.h"
#include "object_base.h"
#include "ai/ai.hpp"
#include "game/game.hpp"
#include "zoom_func.h"
#include "zoning.h"
#include "terraform_cmd.h"
#include "clear_map.h"
#include "tree_map.h"
#include "map_func.h"
#include "tile_cmd.h"
#include "scope.h"
#include "script/api/script_event_types.hpp"
#include "3rdparty/robin_hood/robin_hood.h"

#include "table/strings.h"
#include "table/town_land.h"

#include <array>
#include <bitset>
#include <chrono>
#include <optional>

#include "peeps/peep.h"
#include "peeps/peep_gui.h"
#include "peeps/peep_line_name.h"
#include "peeps/peep_corridor.h"
#include "peeps/peep_district.h"
#include "peeps/peep_town.h"
#include "peeps/peep_walk.h"
#include "worldgen/town_skeleton.h"
#include "worldgen/towns.h"

#include "safeguards.h"

static bool _record_house_coords = false;
static Rect _record_house_rect;

/* Initialize the town-pool */
TownPool _town_pool("Town");
INSTANTIATE_POOL_METHODS(Town)

static bool CanFollowRoad(const Town *t, TileIndex tile, DiagDirection dir, TownExpandModes modes);

TownKdtree _town_kdtree{};

void RebuildTownKdtree()
{
	std::vector<TownID> townids;
	for (const Town *town : Town::Iterate()) {
		townids.push_back(town->index);
	}
	_town_kdtree.Build(townids.begin(), townids.end());
}

/** Set if a town is being generated. */
static bool _generating_town = false;

/**
 * Check if a town 'owns' a bridge.
 * Bridges do not directly have an owner, so we check the tiles adjacent to the bridge ends.
 * If either adjacent tile belongs to the town then it will be assumed that the town built
 * the bridge.
 * @param tile The bridge tile to test
 * @param t The town we are interested in
 * @return true If town 'owns' a bridge.
 */
static bool TestTownOwnsBridge(TileIndex tile, const Town *t)
{
	if (!IsTileOwner(tile, OWNER_TOWN)) return false;

	TileIndex adjacent = tile + TileOffsByDiagDir(ReverseDiagDir(GetTunnelBridgeDirection(tile)));
	bool town_owned = IsTileType(adjacent, TileType::Road) && IsTileOwner(adjacent, OWNER_TOWN) && GetTownIndex(adjacent) == t->index;

	if (!town_owned) {
		/* Or other adjacent road */
		adjacent = tile + TileOffsByDiagDir(ReverseDiagDir(GetTunnelBridgeDirection(GetOtherTunnelBridgeEnd(tile))));
		town_owned = IsTileType(adjacent, TileType::Road) && IsTileOwner(adjacent, OWNER_TOWN) && GetTownIndex(adjacent) == t->index;
	}

	return town_owned;
}

Town::Town(TownID index, TileIndex tile) : PoolItemBase(index), xy(tile) {}

Town::~Town()
{
	if (CleaningPool()) return;

	/* Delete the town's windows, its council's among them */
	CloseWindowById(WindowClass::TownView, this->index);
	CloseWindowById(WindowClass::TownAuthority, this->index);
	CloseWindowById(WindowClass::TownSettings, this->index);
	CloseWindowById(WindowClass::TownCargoGraph, this->index);
	CloseWindowById(WindowClass::TownPeople, this->index);
	ForgetLineHome(this->index);

#ifdef WITH_ASSERT
	/* Check no industry is related to us. */
	for (const Industry *i : Industry::Iterate()) {
		assert(i->town != this);
	}

	/* ... and no object is related to us. */
	for (const Object *o : Object::Iterate()) {
		assert(o->town != this);
	}

	/* Check no tile is related to us. */
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		switch (GetTileType(tile)) {
			case TileType::House:
				assert_tile(GetTownIndex(tile) != this->index, tile);
				break;

			case TileType::Road:
				assert_tile(!HasTownOwnedRoad(tile) || GetTownIndex(tile) != this->index, tile);
				break;

			case TileType::TunnelBridge:
				assert_tile(!TestTownOwnsBridge(tile, this), tile);
				break;

			default:
				break;
		}
	}
#endif /* WITH_ASSERT */

	/* Clear the persistent storage list. */
	for (auto &psa : this->psa_list) {
		delete psa;
	}
	this->psa_list.clear();

	Source src = Source::Make<SourceType::Town>(this->index);
	DeleteSubsidyWith(src);
	DeleteNewGRFInspectWindow(GrfSpecFeature::FakeTowns, this->index.base());
	CargoPacket::InvalidateAllFrom(src);
	MarkWholeScreenDirty();
}


/**
 * Invalidating of the "nearest town cache" has to be done
 * after removing item from the pool.
 * @copydoc Pool::PoolItem::PostDestructor
 */
void Town::PostDestructor([[maybe_unused]] size_t index)
{
	InvalidateWindowData(WindowClass::TownDirectory, 0, TDIWD_FORCE_REBUILD);
	UpdateNearestTownForRoadTiles(false);

	/* A town that reuses the index must not inherit this one's hamlets or family ties. */
	for (Town *t : Town::Iterate()) {
		if (t->founder.base() == index) t->founder = TownID::Invalid();
	}
	ForgetPeepTown(TownID(static_cast<TownID::BaseType>(index)));
	ForgetTownZones(TownID(static_cast<TownID::BaseType>(index)));
	/* A stop named for its road to this town falls back to a plain road word, since a new town may take the index. */
	for (Station *st : Station::Iterate()) {
		if (st->name_neighbour.base() != index) continue;
		st->name_neighbour = TownID::Invalid();
		st->cached_name.clear();
		st->UpdateVirtCoord();
	}

	/* Give objects a new home! */
	for (Object *o : Object::Iterate()) {
		if (o->town == nullptr) o->town = CalcClosestTownFromTile(o->location.tile, UINT_MAX);
	}
}

/**
 * Assign the town layout.
 * @param layout The desired layout. If TownLayout::Random, we pick one based on TileHash.
 */
void Town::InitializeLayout(TownLayout layout)
{
	if (layout != TownLayout::Random) {
		this->layout = layout;
		return;
	}

	this->layout = static_cast<TownLayout>(TileHash(TileX(this->xy), TileY(this->xy)) % (to_underlying(TownLayout::End) - 1));
}

/**
 * Return a random valid town.
 * @return A random town, or nullptr if there are no towns.
 */
/* static */ Town *Town::GetRandom()
{
	if (Town::GetNumItems() == 0) return nullptr;
	int num = RandomRange((uint16_t)Town::GetNumItems());
	size_t index = std::numeric_limits<size_t>::max();

	while (num >= 0) {
		num--;
		index++;

		/* Make sure we have a valid town */
		while (!Town::IsValidID(index)) {
			index++;
			assert(index < Town::GetPoolSize());
		}
	}

	return Town::Get(index);
}

/**
 * Updates the town label of the town after changes in rating. The colour scheme is:
 * Red: Appalling and Very poor ratings.
 * Orange: Poor and mediocre ratings.
 * Yellow: Good rating.
 * White: Very good rating (standard).
 * Green: Excellent and outstanding ratings.
 */
void Town::UpdateLabel()
{
	if (!(_game_mode == GameMode::Editor) && (_local_company < MAX_COMPANIES)) {
		if (!this->have_ratings.Test(_local_company)) {
			this->town_label_rating = to_underlying(TextColour::White);
			return;
		}

		int r = this->ratings[_local_company];
		int town_rating = 0;                     // Appalling and Very Poor
		if (r > RATING_VERYPOOR)  town_rating++; // Poor and Mediocre
		if (r > RATING_MEDIOCRE)  town_rating++; // Good
		if (r > RATING_GOOD)      town_rating++; // Very Good
		if (r > RATING_VERYGOOD)  town_rating++; // Excellent and Outstanding

		static const TextColour tcs[] = { TextColour::Red, TextColour::Orange, TextColour::Yellow, TextColour::White, TextColour::Green };
		this->town_label_rating = to_underlying(tcs[town_rating]);
	}
}

/**
 * Get the second dparam value for town viewport labels
 */
uint64_t Town::LabelParam2() const
{
	uint64_t value = this->cache.population;
	if (!(_game_mode == GameMode::Editor) && (_local_company < MAX_COMPANIES)) {
		SB(value, 32, 8, this->town_label_rating);
	} else {
		SB(value, 32, 8, to_underlying(TextColour::White));
	}
	if (_settings_client.gui.population_in_label) SetBit(value, 40);
	if (_settings_client.gui.city_in_label && this->larger_town) SetBit(value, 41);
	return value;
}

void Town::FillCachedName() const
{
	this->cached_name = GetTownName(this);
}

/**
 * Get the cost for removing this house.
 * @return The cost adjusted for inflation, etc.
 */
Money HouseSpec::GetRemovalCost() const
{
	return (_price[Price::ClearHouse] * this->removal_cost) >> 8;
}

static bool TryBuildTownHouse(Town *t, TileIndex tile, TownExpandModes modes);
/** Set while a house replaces an old one, so the new house builds at the old pace whatever its town's builders' yards hold. */
static bool _town_renewing = false;
/** The tiles of the house a renewal just cleared, empty outside renewal. */
static TileArea _town_renewed_area;
static Town *CreateRandomTown(uint attempts, uint32_t townnameparts, TownSize size, bool city, TownLayout layout);

static void TownDrawHouseLift(const TileInfo *ti)
{
	AddChildSpriteScreen(SPR_LIFT, PAL_NONE, 14, 60 - GetLiftPosition(ti->tile));
}

typedef void TownDrawTileProc(const TileInfo *ti);
static TownDrawTileProc * const _town_draw_tile_procs[1] = {
	TownDrawHouseLift
};

/** @copydoc DrawTileProc */
static void DrawTile_Town(TileInfo *ti, DrawTileProcParams params)
{
	HouseID house_id = GetHouseType(ti->tile);

	if (house_id >= NEW_HOUSE_OFFSET) {
		/* Houses don't necessarily need new graphics. If they don't have a
		 * spritegroup associated with them, then the sprite for the substitute
		 * house id is drawn instead. */
		if (HouseSpec::Get(house_id)->grf_prop.HasSpriteGroups()) {
			DrawNewHouseTile(ti, house_id);
			return;
		} else {
			house_id = HouseSpec::Get(house_id)->grf_prop.subst_id;
		}
	}

	/* Retrieve pointer to the draw town tile struct */
	const DrawBuildingsTileStruct *dcts = &_town_draw_tile_data[house_id << 4 | TileHash2Bit(ti->x, ti->y) << 2 | GetHouseBuildingStage(ti->tile)];

	if (ti->tileh != SLOPE_FLAT) DrawFoundation(ti, Foundation::Leveled);

	DrawGroundSprite(dcts->ground.sprite, dcts->ground.pal);
	DrawAllRoadCasts(ti);

	/* If houses are invisible, do not draw the upper part */
	if (IsInvisibilitySet(TransparencyOption::Houses)) return;

	/* Add a house on top of the ground? */
	SpriteID image = dcts->building.sprite;
	if (image != 0) {
		PaletteID pal = dcts->building.pal;
		HouseID north_type = GetHouseType(ti->tile);
		const PaletteID force_palette = GetHouseForcedPalette(ti->tile, ti->tile + GetHouseNorthPart(north_type));
		if (force_palette != PAL_NONE && !HasBit(image, PALETTE_MODIFIER_TRANSPARENT)) {
			SetBit(image, PALETTE_MODIFIER_COLOUR);
			pal = force_palette;
		}
		AddSortableSpriteToDraw(image, pal, *ti, *dcts, IsTransparencySet(TransparencyOption::Houses));

		if (IsTransparencySet(TransparencyOption::Houses)) return;
	}

	{
		int proc = dcts->draw_proc - 1;

		if (proc >= 0) _town_draw_tile_procs[proc](ti);
	}
}

/** @copydoc GetSlopePixelZProc */
static int GetSlopePixelZ_Town(TileIndex tile, uint x, uint y, bool ground_vehicle)
{
	return GetTileMaxPixelZ(tile);
}

/** @copydoc GetFoundationProc */
static Foundation GetFoundation_Town(TileIndex tile, Slope tileh)
{
	HouseID hid = GetHouseType(tile);

	/* For NewGRF house tiles we might not be drawing a foundation. We need to
	 * account for this, as other structures should
	 * draw the wall of the foundation in this case.
	 */
	if (hid >= NEW_HOUSE_OFFSET) {
		const HouseSpec *hs = HouseSpec::Get(hid);
		if (hs->callback_mask.Test(HouseCallbackMask::DrawFoundations)) {
			uint32_t callback_res = GetHouseCallback(CBID_HOUSE_DRAW_FOUNDATIONS, 0, 0, hid, Town::GetByTile(tile), tile);
			if (callback_res != CALLBACK_FAILED && !ConvertBooleanCallback(hs->grf_prop.grffile, CBID_HOUSE_DRAW_FOUNDATIONS, callback_res)) return Foundation::None;
		}
	}
	return FlatteningFoundation(tileh);
}

uint8_t GetAnimatedTileSpeed_Town(TileIndex tile)
{
	if (GetHouseType(tile) >= NEW_HOUSE_OFFSET) {
		return GetNewHouseTileAnimationSpeed(tile);
	}
	return 2;
}

/**
 * @copydoc AnimateTileProc
 *
 * Only certain houses can be animated.
 * The newhouses animation supersedes regular ones.
 */
void AnimateTile_Town(TileIndex tile)
{
	if (GetHouseType(tile) >= NEW_HOUSE_OFFSET) {
		AnimateNewHouseTile(tile);
		return;
	}

	if (_scaled_tick_counter & 3) return;

	/* If the house is not one with a lift anymore, then stop this animating.
	 * Not exactly sure when this happens, but probably when a house changes.
	 * Before this was just a return...so it'd leak animated tiles..
	 * That bug seems to have been here since day 1?? */
	if (!HouseSpec::Get(GetHouseType(tile))->building_flags.Test(BuildingFlag::IsAnimated)) {
		DeleteAnimatedTile(tile);
		return;
	}

	if (!LiftHasDestination(tile)) {
		uint i;

		/* Building has 6 floors, number 0 .. 6, where 1 is illegal.
		 * This is due to the fact that the first floor is, in the graphics,
		 *  the height of 2 'normal' floors.
		 * Furthermore, there are 6 lift positions from floor N (incl) to floor N + 1 (excl) */
		do {
			i = RandomRange(7);
		} while (i == 1 || i * 6 == GetLiftPosition(tile));

		SetLiftDestination(tile, i);
	}

	int pos = GetLiftPosition(tile);
	int dest = GetLiftDestination(tile) * 6;
	pos += (pos < dest) ? 1 : -1;
	SetLiftPosition(tile, pos);

	if (pos == dest) {
		HaltLift(tile);
		DeleteAnimatedTile(tile);
	}

	MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
}

/**
 * Determines if a town is close to a tile.
 * @param tile TileIndex of the tile to query.
 * @param dist The maximum distance to be accepted.
 * @returns true if the tile is within the specified distance.
 */
static bool IsCloseToTown(TileIndex tile, uint dist)
{
	if (_town_kdtree.Count() == 0) return false;
	Town *t = Town::Get(_town_kdtree.FindNearest(TileX(tile), TileY(tile)));
	return DistanceManhattan(tile, t->xy) < dist;
}

/** Resize the sign (label) of the town after it changes population. */
void Town::UpdateVirtCoord(bool only_if_label_changed)
{
	if (IsHeadless()) return;

	auto label_rating = this->town_label_rating;
	this->UpdateLabel();
	if (only_if_label_changed && label_rating == this->town_label_rating) return;

	Point pt = RemapCoords2(TileX(this->xy) * TILE_SIZE, TileY(this->xy) * TILE_SIZE);

	if (_viewport_sign_kdtree_valid && this->cache.sign.kdtree_valid()) _viewport_sign_kdtree.Remove(ViewportSignKdtreeItem::MakeTown(this->index));

	auto params = MakeParameters(this->index, this->LabelParam2());
	this->cache.sign.UpdatePosition(_display_opt.Test(DisplayOption::ShowTownNames) ? ZoomLevel::Out32x : ZoomLevel::End, pt.x, pt.y - 24 * ZOOM_BASE, params, STR_VIEWPORT_TOWN_LABEL, STR_TOWN_NAME);

	if (_viewport_sign_kdtree_valid) _viewport_sign_kdtree.Insert(ViewportSignKdtreeItem::MakeTown(this->index));

	SetWindowDirty(WindowClass::TownView, this->index);
}

/** Update the virtual coords needed to draw the town sign for all towns. */
void UpdateAllTownVirtCoords()
{
	if (IsHeadless()) return;
	for (Town *t : Town::Iterate()) {
		t->UpdateVirtCoord();
		UpdateTownDistrictSigns(t);
	}
}

/** Clear the cached_name of all towns. */
void ClearAllTownCachedNames()
{
	for (Town *t : Town::Iterate()) {
		t->cached_name.clear();
	}
}

/**
 * Change the town's population as recorded in the town cache, town label, and town directory.
 * @param t The town which has changed.
 * @param mod The population change (can be positive or negative).
 */
static void ChangePopulation(Town *t, int mod)
{
	t->cache.population += mod;
	if (_generating_town) [[unlikely]] return;

	InvalidateWindowData(WindowClass::TownView, t->index); // Cargo requirements may appear/vanish for small populations
	if (_settings_client.gui.population_in_label) t->UpdateVirtCoord();

	InvalidateWindowData(WindowClass::TownDirectory, 0, TDIWD_POPULATION_CHANGE);
}

/** Change @p t's population by @p mod when its peeps leave or refill a home that keeps standing. */
void ChangeTownPopulation(Town *t, int mod)
{
	ChangePopulation(t, mod);
}

/**
 * Determines the world population
 * Basically, count population of all towns, one by one
 * @return uint32_t the calculated population of the world
 */
uint32_t GetWorldPopulation()
{
	uint32_t pop = 0;
	for (const Town *t : Town::Iterate()) pop += t->cache.population;
	return pop;
}

/**
 * Remove stations from nearby station list if a town is no longer in the catchment area of each.
 * To improve performance only checks stations that cover the provided house area (doesn't need to contain an actual house).
 * @param t Town to work on.
 * @param tile Location of house area (north tile).
 * @param flags BuildingFlags containing the size of house area.
 */
static void RemoveNearbyStations(Town *t, TileIndex tile, BuildingFlags flags)
{
	for (StationList::iterator it = t->stations_near.begin(); it != t->stations_near.end(); /* incremented inside loop */) {
		const Station *st = *it;

		bool covers_area = st->TileIsInCatchment(tile);
		if (flags.Any(BUILDING_2_TILES_Y))   covers_area |= st->TileIsInCatchment(tile + TileDiffXY(0, 1));
		if (flags.Any(BUILDING_2_TILES_X))   covers_area |= st->TileIsInCatchment(tile + TileDiffXY(1, 0));
		if (flags.Any(BUILDING_HAS_4_TILES)) covers_area |= st->TileIsInCatchment(tile + TileDiffXY(1, 1));

		if (covers_area && !st->CatchmentCoversTown(t->index)) {
			it = t->stations_near.erase(it);
		} else {
			++it;
		}
	}
}

/**
 * Helper function for house construction stage progression.
 * @param tile TileIndex of the house (or parts of it) to construct.
 */
static void AdvanceSingleHouseConstruction(TileIndex tile)
{
	assert_tile(IsTileType(tile, TileType::House), tile);

	/* Progress in construction stages */
	IncHouseConstructionTick(tile);
	if (GetHouseConstructionTick(tile) != 0) return;

	TriggerHouseAnimation_ConstructionStageChanged(tile, false);

	if (IsHouseCompleted(tile)) {
		/* Now that construction is complete, we can add the population of the
		 * building to the town. */
		ChangePopulation(Town::GetByTile(tile), HouseResidents(HouseSpec::Get(GetHouseType(tile))));
		OnPeepHouseCompleted(tile);
		ResetHouseAge(tile);
	}
	MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
}

/**
 * Increase the construction stage of a house.
 * @param tile The tile of the house under construction.
 */
static void AdvanceHouseConstruction(TileIndex tile)
{
	BuildingFlags flags = HouseSpec::Get(GetHouseType(tile))->building_flags;
	if (flags.Any(BUILDING_HAS_1_TILE))  AdvanceSingleHouseConstruction(TileAddXY(tile, 0, 0));
	if (flags.Any(BUILDING_2_TILES_Y))   AdvanceSingleHouseConstruction(TileAddXY(tile, 0, 1));
	if (flags.Any(BUILDING_2_TILES_X))   AdvanceSingleHouseConstruction(TileAddXY(tile, 1, 0));
	if (flags.Any(BUILDING_HAS_4_TILES)) AdvanceSingleHouseConstruction(TileAddXY(tile, 1, 1));
	/* Only the north tile advances its house, so only its call can find the whole house done. */
	if (IsHouseCompleted(tile)) OnPeepHouseBuilt(tile);
}

/** Finish the unfinished house with north tile @p north at once, through every stage it has left, as when its town's builders' yards pay for it. */
void FinishTownHouse(TileIndex north)
{
	while (!IsHouseCompleted(north)) AdvanceHouseConstruction(north);
}

/**
 * Generate cargo for a town (house).
 *
 * The amount of cargo should be and will be greater than zero.
 *
 * @param t current town
 * @param cargo type of cargo to generate, usually CT_PASSENGERS or CT_MAIL
 * @param amount how many units of cargo
 * @param stations available stations for this house
 * @param affected_by_recession true if amount should be reduced during recession
 */
static void TownGenerateCargo(Town *t, CargoType cargo, uint amount, StationFinder &stations, bool affected_by_recession)
{
	if (PeepsMakePassengers(cargo)) return;

	/* When the economy flunctuates, everyone wants to stay at home */
	if (affected_by_recession && EconomyIsInRecession()) {
		amount = (amount + 1) >> 1;
	}

	amount = _town_cargo_scaler.ScaleAllowTrunc(amount);

	if (amount == 0) return;

	/* Actually generate cargo and update town statistics. */
	auto &supplied = t->GetOrCreateCargoSupplied(cargo);
	supplied.history[THIS_MONTH].production += amount;
	supplied.history[THIS_MONTH].transported += MoveGoodsToStation(cargo, amount, Source::Make<SourceType::Town>(t->index), stations.GetStations());
}

/**
 * Generate cargo for a house using the original algorithm.
 * @param t The current town.
 * @param tpe The town production effect.
 * @param rate The town's product rate for this production.
 * @param stations Available stations for this house.
 */
static void TownGenerateCargoOriginal(Town *t, TownProductionEffect tpe, uint8_t rate, StationFinder &stations)
{
	for (CargoType cid : CargoSpec::town_production_cargo_mask[tpe]) {
		const CargoSpec *cs = CargoSpec::Get(cid);
		uint32_t r = Random();
		if (GB(r, 0, 8) < rate) {
			CargoType cargo_type = cs->Index();
			uint amt = (GB(r, 0, 8) * cs->town_production_multiplier / TOWN_PRODUCTION_DIVISOR) / 8 + 1;

			TownGenerateCargo(t, cargo_type, amt, stations, true);
		}
	}
}

/**
 * Generate cargo for a house using the binomial algorithm.
 * @param t The current town.
 * @param tpe The town production effect.
 * @param rate The town's product rate for this production.
 * @param stations Available stations for this house.
 */
static void TownGenerateCargoBinomial(Town *t, TownProductionEffect tpe, uint8_t rate, StationFinder &stations)
{
	for (CargoType cargo_type : CargoSpec::town_production_cargo_mask[tpe]) {
		const CargoSpec *cs = CargoSpec::Get(cargo_type);
		uint32_t r = Random();

		/* Make a bitmask with up to 32 bits set, one for each potential pax. */
		int genmax = (rate + 7) / 8;
		uint32_t genmask = (genmax >= 32) ? 0xFFFFFFFF : ((1 << genmax) - 1);

		/* Mask random value by potential pax and count number of actual pax. */
		uint amt = CountBits(r & genmask) * cs->town_production_multiplier / TOWN_PRODUCTION_DIVISOR;

		TownGenerateCargo(t, cargo_type, amt, stations, true);
	}
}

/** @copydoc TileLoopProc */
static void TileLoop_Town(TileIndex tile)
{
	HouseID house_id = GetHouseType(tile);

	/* NewHouseTileLoop returns false if Callback 21 succeeded, i.e. the house
	 * doesn't exist any more, so don't continue here. */
	if (house_id >= NEW_HOUSE_OFFSET && !NewHouseTileLoop(tile)) return;

	if (!IsHouseCompleted(tile)) {
		/* Construction is not completed, so we advance a construction stage. */
		AdvanceHouseConstruction(tile);
		return;
	}

	const HouseSpec *hs = HouseSpec::Get(house_id);

	/* If the lift has a destination, it is already an animated tile. */
	if (hs->building_flags.Test(BuildingFlag::IsAnimated) &&
			house_id < NEW_HOUSE_OFFSET &&
			!LiftHasDestination(tile) &&
			Chance16(1, 2)) {
		AddAnimatedTile(tile);
	}

	Town *t = Town::GetByTile(tile);
	uint32_t r = Random();

	StationFinder stations(TileArea(tile, 1, 1));
	HouseID north_type = house_id;
	const bool empty_home = IsPeepHomeEmpty(tile + GetHouseNorthPart(north_type));

	if (empty_home) {
		/* Nobody lives there to post mail or make the set's cargo. */
	} else if (hs->callback_mask.Test(HouseCallbackMask::ProduceCargo)) {
		for (uint i = 0; i < 256; i++) {
			uint16_t callback = GetHouseCallback(CBID_HOUSE_PRODUCE_CARGO, i, r, house_id, t, tile);

			if (callback == CALLBACK_FAILED || callback == CALLBACK_HOUSEPRODCARGO_END) break;

			CargoType cargo = GetCargoTranslation(GB(callback, 8, 7), hs->grf_prop.grffile);
			if (cargo == INVALID_CARGO) continue;

			uint amt = GB(callback, 0, 8);
			if (amt == 0) continue;

			// XXX: no economy flunctuation for GRF cargos?
			TownGenerateCargo(t, cargo, amt, stations, false);
		}
	} else {
		switch (_settings_game.economy.town_cargogen_mode) {
			case TownCargoGenMode::Original:
				/* Original (quadratic) cargo generation algorithm */
				TownGenerateCargoOriginal(t, TownProductionEffect::Passengers, hs->population, stations);
				TownGenerateCargoOriginal(t, TownProductionEffect::Mail, hs->mail_generation, stations);
				break;

			case TownCargoGenMode::Bitcount:
				/* Binomial distribution per tick, by a series of coin flips */
				/* Reduce generation rate to a 1/4, using tile bits to spread out distribution.
				 * As tick counter is incremented by 256 between each call, we ignore the lower 8 bits. */
				if (GB(_tick_counter, 8, 2) == GB(tile.base(), 0, 2)) {
					TownGenerateCargoBinomial(t, TownProductionEffect::Passengers, hs->population, stations);
					TownGenerateCargoBinomial(t, TownProductionEffect::Mail, hs->mail_generation, stations);
				}
				break;

			default:
				NOT_REACHED();
		}
	}

	AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);

	if (hs->building_flags.Any(BUILDING_HAS_1_TILE) &&
			t->flags.Test(TownFlag::IsGrowing) &&
			CanDeleteHouse(tile) &&
			GetHouseAge(tile) >= hs->minimum_life &&
			PeepTownMayRenew(t) &&
			!InTownKeepOut(tile) &&
			!IsPeepCorridorHouse(tile) &&
			TownZoneAt(tile) != TownZoneKind::Promenade &&
			--t->time_until_rebuild == 0) {
		t->time_until_rebuild = GB(r, 16, 8) + 192;
		RenewTownHouse(t, tile, GB(r, 24, 8) >= 12);
	}
}

/**
 * Clears the house of @p t whose north tile is @p tile, as renewal does, and builds another in its place when @p rebuild says so.
 * @return Whether a house, backyard or footpath took the plot again.
 */
bool RenewTownHouse(Town *t, TileIndex tile, bool rebuild)
{
	const HouseSpec *hs = HouseSpec::Get(GetHouseType(tile));
	const bool backyard = IsPeepBackyardHouse(GetHouseType(tile));
	/* A home on a backyard's plot adds people, so it waits for a free building site as growth does. */
	if (backyard && rebuild && !PeepTownMayGrow(t)) return false;
	/* A neighbour's way in may cross the backyard, so the check must not read the backyard's plot as already built on. */
	const TileArea renewed_area = backyard ? TileArea{} :
			TileArea(tile, hs->building_flags.Any(BUILDING_2_TILES_X) ? 2 : 1, hs->building_flags.Any(BUILDING_2_TILES_Y) ? 2 : 1);
	ClearTownHouse(t, tile);
	if (!rebuild) return false;

	/* If we are multi-tile houses, make sure to replace the house
	 * closest to city center. If we do not do this, houses tend to
	 * wander away from roads and other houses. */
	if (hs->building_flags.Any(BUILDING_HAS_2_TILES)) {
		/* House tiles are always the most north tile. Move the new
		 * house to the south if we are north of the city center. */
		TileIndexDiffC grid_pos = TileIndexToTileIndexDiffC(t->xy, tile);
		int x = Clamp(grid_pos.x, 0, 1);
		int y = Clamp(grid_pos.y, 0, 1);

		if (hs->building_flags.Test(BuildingFlag::Size2x2)) {
			tile = TileAddXY(tile, x, y);
		} else if (hs->building_flags.Test(BuildingFlag::Size1x2)) {
			tile = TileAddXY(tile, 0, y);
		} else if (hs->building_flags.Test(BuildingFlag::Size2x1)) {
			tile = TileAddXY(tile, x, 0);
		}
	}

	TownExpandModes modes{TownExpandMode::Buildings};
	if (t->GetAllowBuildRoads()) modes.Set(TownExpandMode::Roads);

	AutoRestoreBackup renewing(_town_renewing, !backyard);
	AutoRestoreBackup renewing_area(_town_renewed_area, renewed_area);
	return TryBuildTownHouse(t, tile, modes);
}

/** @copydoc ClearTileProc */
static CommandCost ClearTile_Town(TileIndex tile, DoCommandFlags flags)
{
	if (flags.Test(DoCommandFlag::Auto)) return CommandCost(STR_ERROR_BUILDING_MUST_BE_DEMOLISHED);
	if (!CanDeleteHouse(tile)) return CommandCost(STR_ERROR_BUILDING_IS_PROTECTED);

	const HouseSpec *hs = HouseSpec::Get(GetHouseType(tile));
	HouseID north_type = GetHouseType(tile);
	const TileIndexDiff to_north = GetHouseNorthPart(north_type);
	const HouseSpec *north_spec = HouseSpec::Get(north_type);
	/* A set protects a house from every company by a removal rating past the maximum. No company is refused or fined over its rating (DESIGN.md Local authority). */
	const bool rated_protected = north_spec->remove_rating_decrease > RATING_MAXIMUM && Company::IsValidID(_current_company) && !_cheats.magic_bulldozer.value &&
			!flags.Test(DoCommandFlag::NoTestTownRating);
	if (rated_protected) return CommandCost(STR_ERROR_BUILDING_IS_PROTECTED);

	CommandCost cost(ExpensesType::Construction);
	cost.AddCost(CompanyHouseRemovalCost(_current_company, tile + to_north, hs->GetRemovalCost()));

	Town *t = Town::GetByTile(tile);
	if (flags.Test(DoCommandFlag::Execute)) {
		ClearTownHouse(t, tile);
	}

	return cost;
}

static void AddProducedHouseCargo(HouseID house_id, TileIndex tile, CargoArray &produced)
{
	const HouseSpec *hs = HouseSpec::Get(house_id);

	if (hs->callback_mask.Test(HouseCallbackMask::ProduceCargo)) {
		Town *t = (tile == INVALID_TILE) ? nullptr : Town::GetByTile(tile);
		for (uint i = 0; i < 256; i++) {
			uint16_t callback = GetHouseCallback(CBID_HOUSE_PRODUCE_CARGO, i, 0, house_id, t, tile);

			if (callback == CALLBACK_FAILED || callback == CALLBACK_HOUSEPRODCARGO_END) break;

			CargoType cargo = GetCargoTranslation(GB(callback, 8, 7), hs->grf_prop.grffile);

			if (cargo == INVALID_CARGO) continue;
			produced[cargo]++;
		}
	} else {
		if (hs->population > 0) {
			for (CargoType cid : CargoSpec::town_production_cargo_mask[TownProductionEffect::Passengers]) {
				produced[cid]++;
			}
		}
		if (hs->mail_generation > 0) {
			for (CargoType cid : CargoSpec::town_production_cargo_mask[TownProductionEffect::Mail]) {
				produced[cid]++;
			}
		}
	}
}

/** @copydoc AddProducedCargoProc */
static void AddProducedCargo_Town(TileIndex tile, CargoArray &produced)
{
	AddProducedHouseCargo(GetHouseType(tile), tile, produced);
}

/**
 * Fill cargo acceptance array and always_accepted mask, if cargo type is valid.
 * @param cargo Cargo type to add.
 * @param amount Amount of cargo to add.
 * @param[out] acceptance Output array containing amount of cargo accepted.
 * @param[out] always_accepted Output mask of accepted cargo types.
 */
static void AddAcceptedCargoSetMask(CargoType cargo, uint amount, CargoArray &acceptance, CargoTypes &always_accepted)
{
	if (cargo == INVALID_CARGO || amount == 0) return;
	acceptance[cargo] += amount;
	always_accepted.Set(cargo);
}

/**
 * Determine accepted cargo for a house.
 * @param tile Tile of house, or INVALID_TILE if not yet built.
 * @param house HouseID of house.
 * @param hs HouseSpec of house.
 * @param t Town that house belongs to, or nullptr if not yet built.
 * @param[out] acceptance CargoArray to be filled with acceptance information.
 * @param[out] always_accepted Bitmask of always accepted cargo types
 */
void AddAcceptedCargoOfHouse(TileIndex tile, HouseID house, const HouseSpec *hs, Town *t, CargoArray &acceptance, CargoTypes &always_accepted)
{
	/* Houses take only passengers and mail. Every other cargo goes to an industry, stores included (DESIGN.md Town needs, Stores become industries). */
	auto add = [&](CargoType cargo, uint amount) {
		if (!IsValidCargoType(cargo) || !(IsCargoInClass(cargo, CargoClass::Passengers) || IsCargoInClass(cargo, CargoClass::Mail))) return;
		AddAcceptedCargoSetMask(cargo, amount, acceptance, always_accepted);
	};
	CargoType accepts[lengthof(hs->accepts_cargo)];

	/* Set the initial accepted cargo types */
	for (uint8_t i = 0; i < lengthof(accepts); i++) {
		accepts[i] = hs->accepts_cargo[i];
	}

	/* Check for custom accepted cargo types */
	if (hs->callback_mask.Test(HouseCallbackMask::AcceptCargo)) {
		uint16_t callback = GetHouseCallback(CBID_HOUSE_ACCEPT_CARGO, 0, 0, house, t, tile, tile == INVALID_TILE);
		if (callback != CALLBACK_FAILED) {
			/* Replace accepted cargo types with translated values from callback */
			accepts[0] = GetCargoTranslation(GB(callback,  0, 5), hs->grf_prop.grffile);
			accepts[1] = GetCargoTranslation(GB(callback,  5, 5), hs->grf_prop.grffile);
			accepts[2] = GetCargoTranslation(GB(callback, 10, 5), hs->grf_prop.grffile);
		}
	}

	/* Check for custom cargo acceptance */
	if (hs->callback_mask.Test(HouseCallbackMask::CargoAcceptance)) {
		uint16_t callback = GetHouseCallback(CBID_HOUSE_CARGO_ACCEPTANCE, 0, 0, house, t, tile, tile == INVALID_TILE);
		if (callback != CALLBACK_FAILED) {
			add(accepts[0], GB(callback, 0, 4));
			add(accepts[1], GB(callback, 4, 4));
			if (_settings_game.game_creation.landscape != LandscapeType::Temperate && HasBit(callback, 12)) {
				/* The 'S' bit indicates food instead of goods */
				add(GetCargoTypeByLabel(CT_FOOD), GB(callback, 8, 4));
			} else {
				add(accepts[2], GB(callback, 8, 4));
			}
			return;
		}
	}

	/* No custom acceptance, so fill in with the default values */
	for (uint8_t i = 0; i < lengthof(accepts); i++) {
		add(accepts[i], hs->cargo_acceptance[i]);
	}
}

/** @copydoc AddAcceptedCargoProc */
static void AddAcceptedCargo_Town(TileIndex tile, CargoArray &acceptance, CargoTypes &always_accepted)
{
	HouseID house = GetHouseType(tile);
	AddAcceptedCargoOfHouse(tile, house, HouseSpec::Get(house), Town::GetByTile(tile), acceptance, always_accepted);
}

/**
 * Get accepted cargo of a house prototype.
 * @param hs Spec of the house.
 * @return CargoArray filled with cargo accepted by the house.
 */
CargoArray GetAcceptedCargoOfHouse(const HouseSpec *hs)
{
	CargoTypes always_accepted{};
	CargoArray acceptance{};
	AddAcceptedCargoOfHouse(INVALID_TILE, hs->Index(), hs, nullptr, acceptance, always_accepted);
	return acceptance;
}

/** @copydoc GetTileDescProc */
static void GetTileDesc_Town(TileIndex tile, TileDesc &td)
{
	const HouseID house = GetHouseType(tile);
	const HouseSpec *hs = HouseSpec::Get(house);

	td.str = GetHouseName(house, tile);

	/* Show if a player has protected the house, or if the house property is set for protection.
	 * Note that houses also have a callback which overrides their property (player choice is always respected),
	 * but it's impossible to know the possible results of the callback in runtime so it's not evaluated here. */
	HouseID north_type = house;
	const TileIndex north = tile + GetHouseNorthPart(north_type);
	const HouseSpec *north_spec = HouseSpec::Get(north_type);
	td.town_can_upgrade = !IsHousePlayerProtected(tile) && !north_spec->extra_flags.Test(HouseExtraFlag::BuildingIsProtected);

	if (!IsHouseCompleted(tile)) {
		td.dparam[0] = td.str;
		td.str = STR_LAI_TOWN_INDUSTRY_DESCRIPTION_UNDER_CONSTRUCTION;
	}

	if (IsPeepHomeEmpty(north)) td.notes = PeepEmptyHomeLines(Town::GetByTile(tile), north);
	if (_game_mode == GameMode::Normal && Company::IsValidID(_local_company) && HouseInOldCentre(north)) td.notes.push_back(GetString(STR_LAI_TOWN_HOUSE_OLD_CENTRE, OLD_CENTRE_CLEAR_FACTOR));

	if (hs->grf_prop.HasGrfFile()) {
		const GRFConfig *gc = GetGRFConfig(hs->grf_prop.grfid);
		td.grf = gc->GetName();
	}

	td.owner[0] = OWNER_TOWN;
}

static bool GrowTown(Town *t, TownExpandModes modes, bool *sent = nullptr);

/**
 * Handle the town tick for a single town, by growing the town if desired.
 * @param t The town to try growing.
 */
static void TownTickHandler(Town *t)
{
	if (t->flags.Test(TownFlag::IsGrowing)) {
		TownExpandModes modes{TownExpandMode::Buildings};
		if (t->GetAllowBuildRoads()) modes.Set(TownExpandMode::Roads);
		/* A town that owes homes to residents waiting in container homes grows faster until it rehouses them. */
		int i = (int)t->grow_counter - (PeepTownOwesHomes(t->index) ? PEEP_REHOUSE_GROWTH_SPEEDUP : 1);
		if (i < 0 && !PeepTownMayGrow(t)) {
			/* Peeps hold the town back. Checked only when it would grow, which keeps the check off every tick. */
			i = std::min<uint16_t>(t->growth_rate, TOWN_GROWTH_TICKS - 1);
		} else if (i < 0) {
			TryPlantTownSatellite(t);
			TryFoundHamlet(t);
			const uint houses = t->cache.num_houses;
			bool sent = false;
			if (GrowTown(t, modes, &sent)) {
				/* Sprawl lays more road per house, so a step that only laid road takes half the wait to keep homes coming at the usual pace.
				 * A rate set by a game script stays as set. A step a sleeper town built waits in full, or retries would grow the sleeper many times over. */
				const bool full_wait = sent || t->cache.num_houses != houses || t->flags.Test(TownFlag::CustomGrowth);
				i = full_wait ? t->growth_rate : t->growth_rate / 2;
			} else {
				/* If growth failed wait a bit before retrying */
				i = std::min<uint16_t>(t->growth_rate, TOWN_GROWTH_TICKS - 1);
			}
		}
		t->grow_counter = i;
	}
}

/** Iterate through all towns and call their tick handler. */
void OnTick_Town()
{
	if (_game_mode == GameMode::Editor) return;

	for (Town *t : Town::Iterate()) {
		TownTickHandler(t);
	}
}

/**
 * Return the RoadBits of a tile, ignoring depot and bay road stops.
 * @param tile The tile to check.
 * @return The roadbits of the given tile.
 */
static RoadBits GetTownRoadBits(TileIndex tile)
{
	if (IsRoadDepotTile(tile) || IsBayRoadStopTile(tile)) return {};
	if (!MayTownModifyRoad(tile)) return {};

	return GetAnyRoadBits(tile, RoadTramType::Road, true);
}

/** The town road edges a walk that came onto @p tile heading @p in can leave by: a pair's own carriageway, a V tile's joint only where a run goes on. */
static RoadBits GetTownRoadExits(TileIndex tile, DiagDirection in)
{
	const RoadBits bits = GetTownRoadBits(tile);
	if (bits.None() || !IsNormalRoadTile(tile) || !HasRoadHalfPieces(tile)) return bits;
	return RoadExitsFrom(tile, in);
}

/** Whether towns can build @p rti now. */
static bool IsTownBuildableNow(const RoadTypeInfo *rti)
{
	if (!rti->flags.Test(RoadTypeFlag::TownBuild)) return false;
	if (rti->extra_flags.Test(RoadTypeExtraFlag::NoTownModification)) return false;
	return !IsInsideMM(rti->introduction_date, 0, CalTime::MAX_DATE.base()) || rti->introduction_date <= CalTime::CurDate();
}

/** Whether @p rt is a road type, not a tram type, that towns can build now. */
static bool IsTownLadderType(RoadType rt)
{
	return rt != INVALID_ROADTYPE && RoadTypeIsRoad(rt) && IsTownBuildableNow(GetRoadTypeInfo(rt));
}

/**
 * Get the speed ladder's road type with @p label if the road set gives towns its Street (DESIGN.md Highways).
 * Without it, towns build the fastest type they can, as JGR does.
 */
static RoadType GetTownLadderRoadType(RoadTypeLabel label)
{
	if (IsTownLadderType(GetRoadTypeByLabel(ROADTYPE_LABEL_STREET, false))) {
		const RoadType labelled = GetRoadTypeByLabel(label, false);
		if (IsTownLadderType(labelled)) return labelled;
	}

	RoadType best_rt = ROADTYPE_ROAD;
	const RoadTypeInfo *best = nullptr;
	const uint16_t assume_max_speed = 50;

	for (RoadType rt : GetMaskForRoadTramType(RoadTramType::Road).IterateSetBits()) {
		const RoadTypeInfo *rti = GetRoadTypeInfo(rt);
		if (!IsTownBuildableNow(rti)) continue;

		if (best != nullptr) {
			if ((rti->max_speed == 0 ? assume_max_speed : rti->max_speed) < (best->max_speed == 0 ? assume_max_speed : best->max_speed)) continue;
		}

		best_rt = rt;
		best = rti;
	}

	return best_rt;
}

/** The town road types for one date, since each lookup scans every road type by label. */
struct TownRoadTypes {
	bool valid = false;
	CalTime::Date date{};
	RoadType street = INVALID_ROADTYPE;
	RoadType main = INVALID_ROADTYPE;
};

static TownRoadTypes _town_road_types;

/** Forgets the cached town road types. Called wherever the road types are reset, set up or changed. */
void InvalidateTownRoadTypes()
{
	_town_road_types.valid = false;
}

/** The town road types now, looked up again each date, since introduction dates decide them. */
static const TownRoadTypes &GetTownRoadTypes()
{
	const CalTime::Date today = CalTime::CurDate();
	if (_town_road_types.valid && _town_road_types.date == today) return _town_road_types;
	_town_road_types = {true, today, GetTownLadderRoadType(ROADTYPE_LABEL_STREET), GetTownLadderRoadType(ROADTYPE_LABEL_ROAD)};
	return _town_road_types;
}

/** Get the road type towns lay their local streets in now. They may have built a different type in the past. */
RoadType GetTownStreetRoadType()
{
	return GetTownRoadTypes().street;
}

/** Get the road type towns lay their main roads in now, which JGR's public roads take too. */
RoadType GetTownMainRoadType()
{
	return GetTownRoadTypes().main;
}

/** Whether towns lay @p rt now, for their streets or their main roads. */
bool IsTownRoadType(RoadType rt)
{
	return rt == GetTownStreetRoadType() || rt == GetTownMainRoadType();
}

/**
 * The road type a town lays a new road, bridge or tunnel in that goes on from @p from toward @p dir.
 * The main road type where @p from is a plain main road running on straight that way, so street growth never leaves a gap in it, else the street type.
 */
static RoadType GetTownGrowthRoadType(TileIndex from, DiagDirection dir)
{
	const RoadType street_rt = GetTownStreetRoadType();
	if (!IsValidDiagDirection(dir) || !IsValidTile(from) || !MayHaveRoad(from)) return street_rt;
	const RoadType main_rt = GetTownMainRoadType();
	if (GetRoadTypeRoad(from) != main_rt) return street_rt;
	/* A junction or corner can take its bits from a side street, so only a half tile end or a straight goes on as main road. */
	const RoadBits bits = GetTownRoadBits(from);
	const bool straight_on = bits == DiagDirToRoadBits(ReverseDiagDir(dir)) || bits == AxisToRoadBits(DiagDirToAxis(dir));
	return straight_on ? main_rt : street_rt;
}

bool MayTownModifyRoad(TileIndex tile)
{
	if (MayHaveRoad(tile)) {
		RoadType present_road = GetRoadTypeRoad(tile);
		if (present_road != INVALID_ROADTYPE && GetRoadTypeInfo(present_road)->extra_flags.Test(RoadTypeExtraFlag::NoTownModification)) return false;
		RoadType present_tram = GetRoadTypeTram(tile);
		if (present_tram != INVALID_ROADTYPE && GetRoadTypeInfo(present_tram)->extra_flags.Test(RoadTypeExtraFlag::NoTownModification)) return false;
	}
	return true;
}

/**
 * Get the calendar date of the earliest town-buildable road type.
 * @return introduction date of earliest road type, or INT32_MAX if none available.
 */
static CalTime::Date GetTownRoadTypeFirstIntroductionDate()
{
	const RoadTypeInfo *best = nullptr;
	for (RoadType rt : GetMaskForRoadTramType(RoadTramType::Road).IterateSetBits()) {
		const RoadTypeInfo *rti = GetRoadTypeInfo(rt);

		if (!rti->flags.Test(RoadTypeFlag::TownBuild)) continue; // Town can't build this road type.

		if (best != nullptr && rti->introduction_date >= best->introduction_date) continue;
		best = rti;
	}

	if (best == nullptr) return CalTime::Date(INT32_MAX);
	return best->introduction_date;
}

/**
 * Check if towns are able to build road.
 * @return true iff the towns are currently able to build road.
 */
bool CheckTownRoadTypes()
{
	auto min_date = GetTownRoadTypeFirstIntroductionDate();
	if (min_date <= CalTime::CurDate()) return true;

	if (min_date < INT32_MAX) {
		ShowErrorMessage(
			GetEncodedString(STR_ERROR_NO_TOWN_ROADTYPES_AVAILABLE_YET),
			GetEncodedString(STR_ERROR_NO_TOWN_ROADTYPES_AVAILABLE_YET_EXPLANATION, min_date),
			WarningLevel::Critical);
	} else {
		ShowErrorMessage(
			GetEncodedString(STR_ERROR_NO_TOWN_ROADTYPES_AVAILABLE_AT_ALL),
			GetEncodedString(STR_ERROR_NO_TOWN_ROADTYPES_AVAILABLE_AT_ALL_EXPLANATION), WarningLevel::Critical);
	}
	return false;
}

/**
 * Check for parallel road inside a given distance.
 *   Assuming a road from (tile - TileOffsByDiagDir(dir)) to tile,
 *   is there a parallel road left or right of it within distance dist_multi?
 *
 * @param tile The current tile.
 * @param dir The target direction.
 * @param dist_multi The distance multiplier.
 * @return true if there is a parallel road.
 */
static bool IsNeighbourRoadTile(TileIndex tile, const DiagDirection dir, uint dist_multi)
{
	if (!IsValidTile(tile)) return false;

	/* Lookup table for the used diff values */
	const TileIndexDiff tid_lt[3] = {
		TileOffsByDiagDir(ChangeDiagDir(dir, DiagDirDiff::Right90)),
		TileOffsByDiagDir(ChangeDiagDir(dir, DiagDirDiff::Left90)),
		TileOffsByDiagDir(ReverseDiagDir(dir)),
	};

	dist_multi = (dist_multi + 1) * 4;
	for (uint pos = 4; pos < dist_multi; pos++) {
		/* Go (pos / 4) tiles to the left or the right */
		TileIndexDiff cur = tid_lt[(pos & 1) ? 0 : 1] * (pos / 4);

		/* Use the current tile as origin, or go one tile backwards */
		if (pos & 2) cur += tid_lt[2];

		/* Test for roadbit parallel to dir and facing towards the middle axis */
		const TileIndex beside = TileAdd(tile, cur);
		if (!IsValidTile(beside)) continue;
		/* A diagonal piece runs parallel to no street, so only a mixed tile's straight counts (DESIGN.md Diagonal roads, step 6). */
		const RoadBits beside_bits = IsRoadHalfPieceTile(beside) ? GetRoadHalfPieceStraight(beside) : GetTownRoadBits(beside);
		if (beside_bits.Any(DiagDirToRoadBits((pos & 2) ? dir : ReverseDiagDir(dir)))) return true;
	}
	return false;
}

/**
 * Whether @p tile holds a backyard of @p t that its growth can lay a road over. A backyard is open land to growth as to walkers (DESIGN.md Quarter
 * tiles), so a street goes on over it where it would over grass. Checks about houses beside a road still read it as a house.
 */
static bool IsTownBackyardLand(const Town *t, TileIndex tile)
{
	return IsTileType(tile, TileType::House) && GetTownIndex(tile) == t->index && IsPeepBackyardHouse(GetHouseType(tile)) && CanDeleteHouse(tile) && !IsPeepCorridorHouse(tile);
}

/** Whether a house on @p tile stops a street of @p t, which the town's own backyard does not. */
static bool IsTownHouseInWay(const Town *t, TileIndex tile)
{
	return IsTileType(tile, TileType::House) && !IsTownBackyardLand(t, tile);
}

/** The flags a town road command on @p tile takes. Only on the town's own backyard can the command clear the house, as it clears grass. */
static DoCommandFlags TownRoadFlags(const Town *t, TileIndex tile)
{
	if (IsTownBackyardLand(t, tile)) return {DoCommandFlag::NoWater};
	return {DoCommandFlag::Auto, DoCommandFlag::NoWater};
}

/**
 * Check if a Road is allowed on a given tile.
 *
 * @param t The current town.
 * @param tile The target tile.
 * @param dir The direction in which we want to extend the town.
 * @param piece The diagonal piece to lay there instead of a straight, or INVALID_TRACK.
 * @return true if it is allowed.
 */
static bool IsRoadAllowedHere(Town *t, TileIndex tile, DiagDirection dir, Track piece = INVALID_TRACK)
{
	if (DistanceFromEdge(tile) == 0) return false;
	/* The land clear test below passes on grass, so without this a street aims at a tile the road build then refuses. */
	if (InTownRoadKeepOut(tile)) return false;

	if (IsValidTrack(piece)) {
		if (IsBridgeAbove(tile) || GetTownRoadBits(tile).Any() || IsTownHouseInWay(t, tile)) return false;
		const RoadBits piece_bits = RoadHalfPiecesToRoadBits(TrackToTrackBits(piece));
		/* A road ending at a free edge would meet the piece's side, a junction no piece makes. */
		for (DiagDirection side : EnumRange(DiagDirection::End)) {
			if (piece_bits.Any(DiagDirToRoadBits(side))) continue;
			const TileIndex beside = TileAddByDiagDir(tile, side);
			if (IsValidTile(beside) && GetAnyRoadBits(beside, RoadTramType::Road, true).Any(DiagDirToRoadBits(ReverseDiagDir(side)))) return false;
		}
		return Command<Commands::BuildDiagonalRoad>::Do(TownRoadFlags(t, tile), tile, tile, GetTownStreetRoadType(), piece, false, false, false).Succeeded();
	}

	/* Prevent towns from building roads under bridges along the bridge. Looks silly. */
	if (IsBridgeAbove(tile) && GetBridgeAxis(tile) == DiagDirToAxis(dir)) return false;

	/* Check if there already is a road at this point? */
	if (GetTownRoadBits(tile).None()) {
		/* Both tests below clear with DoCommandFlag::Auto, which fails on any house but the town's own backyard. */
		if (IsTownHouseInWay(t, tile)) return false;

		/* No, try if we are able to build a road piece there.
		 * If that fails clear the land, and if that fails exit.
		 * This is to make sure that we can build a road here later. */
		RoadType rt = GetTownStreetRoadType();
		if (Command<Commands::BuildRoad>::Do(TownRoadFlags(t, tile), tile, (dir == DiagDirection::NW || dir == DiagDirection::SE) ? ROAD_Y : ROAD_X, rt, {}, t->index, BuildRoadFlags::None).Failed() &&
				Command<Commands::LandscapeClear>::Do({DoCommandFlag::Auto, DoCommandFlag::NoWater, DoCommandFlag::Town}, tile).Failed()) {
			return false;
		}
	}

	Slope cur_slope = _settings_game.construction.build_on_slopes ? std::get<Slope>(GetFoundationSlope(tile)) : GetTileSlope(tile);
	bool ret = !IsNeighbourRoadTile(tile, dir, t->layout == TownLayout::Original ? 1 : 2);
	if (cur_slope == SLOPE_FLAT) return ret;

	/* If the tile is not a slope in the right direction, then
	 * maybe terraform some. */
	Slope desired_slope = (dir == DiagDirection::NW || dir == DiagDirection::SE) ? SLOPE_NW : SLOPE_NE;
	if (desired_slope != cur_slope && ComplementSlope(desired_slope) != cur_slope) {
		if (Chance16(1, 8)) {
			CommandCost res = CMD_ERROR;
			if (!_generating_world && Chance16(1, 10)) {
				/* Note: Do not replace "^ SLOPE_ELEVATED" with ComplementSlope(). The slope might be steep. */
				res = Command<Commands::TerraformLand>::Do({DoCommandFlag::Execute, DoCommandFlag::Auto, DoCommandFlag::NoWater},
						tile, Chance16(1, 16) ? cur_slope : cur_slope ^ SLOPE_ELEVATED, false);
			}
			if (res.Failed() && Chance16(1, 3)) {
				/* We can consider building on the slope, though. */
				return ret;
			}
		}
		return false;
	}
	return ret;
}

static bool TerraformTownTile(TileIndex tile, Slope edges, int dir)
{
	assert(tile < Map::Size());

	CommandCost r = Command<Commands::TerraformLand>::Do({DoCommandFlag::Auto, DoCommandFlag::NoWater}, tile, edges, dir);
	if (r.Failed() || r.GetCost() >= (_price[Price::Terraform] + 2) * 8) return false;
	Command<Commands::TerraformLand>::Do({DoCommandFlag::Auto, DoCommandFlag::NoWater, DoCommandFlag::Execute}, tile, edges, dir);
	return true;
}

static void LevelTownLand(TileIndex tile)
{
	assert(tile < Map::Size());

	/* Don't terraform if land is plain or if there's a house there. */
	if (IsTileType(tile, TileType::House)) return;
	Slope tileh = GetTileSlope(tile);
	if (tileh == SLOPE_FLAT) return;

	/* First try up, then down */
	if (!TerraformTownTile(tile, ~tileh & SLOPE_ELEVATED, 1)) {
		TerraformTownTile(tile, tileh & SLOPE_ELEVATED, 0);
	}
}

/**
 * Generate the RoadBits of a grid tile.
 *
 * @param t The current town.
 * @param tile The tile in reference to the town.
 * @param dir The direction to which we are growing.
 * @return The RoadBit of the current tile regarding the selected town layout.
 */
static RoadBits GetTownRoadGridElement(Town *t, TileIndex tile, DiagDirection dir)
{
	/* align the grid to the downtown */
	TileIndexDiffC grid_pos = TileIndexToTileIndexDiffC(t->xy, tile); // Vector from downtown to the tile
	RoadBits rcmd{};

	switch (t->layout) {
		default: NOT_REACHED();

		case TownLayout::Grid2x2:
			if ((grid_pos.x % 3) == 0) rcmd.Set(ROAD_Y);
			if ((grid_pos.y % 3) == 0) rcmd.Set(ROAD_X);
			break;

		case TownLayout::Grid3x3:
			if ((grid_pos.x % 4) == 0) rcmd.Set(ROAD_Y);
			if ((grid_pos.y % 4) == 0) rcmd.Set(ROAD_X);
			break;
	}

	/* Optimise only X-junctions */
	if (rcmd != ROAD_ALL) return rcmd;

	RoadBits rb_template;

	switch (GetTileSlope(tile)) {
		default:       rb_template = ROAD_ALL; break;
		case SLOPE_W:  rb_template = {RoadBit::NW, RoadBit::SW}; break;
		case SLOPE_SW: rb_template = ROAD_Y | RoadBit::SW; break;
		case SLOPE_S:  rb_template = {RoadBit::SW, RoadBit::SE}; break;
		case SLOPE_SE: rb_template = ROAD_X | RoadBit::SE; break;
		case SLOPE_E:  rb_template = {RoadBit::SE, RoadBit::NE}; break;
		case SLOPE_NE: rb_template = ROAD_Y | RoadBit::NE; break;
		case SLOPE_N:  rb_template = {RoadBit::NE, RoadBit::NW}; break;
		case SLOPE_NW: rb_template = ROAD_X | RoadBit::NW; break;
		case SLOPE_STEEP_W:
		case SLOPE_STEEP_S:
		case SLOPE_STEEP_E:
		case SLOPE_STEEP_N:
			rb_template = {};
			break;
	}

	/* Stop if the template is compatible to the growth dir */
	if (DiagDirToRoadBits(ReverseDiagDir(dir)).Any(rb_template)) return rb_template;
	/* If not generate a straight road in the direction of the growth */
	return DiagDirToRoadBits(dir) | DiagDirToRoadBits(ReverseDiagDir(dir));
}

/** How a growth search treats a town's gardens. */
enum class GardenFill : uint8_t {
	Draw, ///< A search that failed tries again with the gardens open 1 time in #GARDEN_FILL_ODDS.
	Keep, ///< Gardens stay. A town's own step searches this way first and draws the garden fill itself, so it knows when a house took a free plot.
	Open, ///< Gardens fill like any plot, for a town that found nowhere else to build.
};
/** How the growth search running now treats gardens. */
static GardenFill _town_garden_fill = GardenFill::Draw;
/** One in this many failed growth searches tries again with the gardens open, so a town boxed in by water, slopes or other towns still grows. */
static constexpr uint GARDEN_FILL_ODDS = 32;

/** Tiles a plot looks along each axis for a street, to line its garden up with the plots across its block. */
static constexpr uint GARDEN_LINE_REACH = 3;

/** The roads a plot finds along one axis within GARDEN_LINE_REACH. */
struct GardenStreets {
	uint nearest = UINT_MAX; ///< Steps to the nearest road either way.
	uint before = UINT_MAX;  ///< The axis coordinate of the nearest road toward the map's origin, which every plot of the line in one block shares.
};

/** The roads from @p tile along @p axis, depots left out. */
static GardenStreets FindGardenStreets(TileIndex tile, Axis axis)
{
	const uint at = axis == Axis::X ? TileX(tile) : TileY(tile);
	const uint size = axis == Axis::X ? Map::SizeX() : Map::SizeY();
	const TileIndexDiff step = TileOffsByAxis(axis);
	const auto is_street = [](TileIndex road) { return IsTileType(road, TileType::Road) && !IsRoadDepot(road); };
	GardenStreets streets;
	for (uint steps = 1; steps <= GARDEN_LINE_REACH; steps++) {
		if (at >= steps && streets.before == UINT_MAX && is_street(tile - steps * step)) {
			streets.before = at - steps;
			streets.nearest = std::min(streets.nearest, steps);
		}
		if (at + steps < size && streets.nearest == UINT_MAX && is_street(tile + steps * step)) streets.nearest = steps;
	}
	return streets;
}

/**
 * Whether the town leaves a plot as a garden for now. The draw keys on the plot's line across its block, so a garden backs onto one on the next street
 * and the two leave a walk-through gap (DESIGN.md Stranded houses).
 * The line is the plot's x and its block's first street in y when the nearer street runs along x, and the other way round along y. A plot as near
 * to both, a corner, near to neither, or with no street toward the origin draws on its own tile. The chance stays per tile, so gaps open more often
 * away from the centre.
 */
static bool IsTownGardenPlot(const Town *t, TileIndex tile)
{
	if (_town_garden_fill == GardenFill::Open) return false;
	/* A zone plot is never left as a garden, so growth fills it with the zone's own kind. */
	if (const TownZoneKind kind = TownZoneAt(tile); kind != TownZoneKind::None && kind != TownZoneKind::Green) return false;
	const uint chance = TownPlotChance(t, tile);
	if (chance >= PLOT_CHANCE_MAX) return false;
	const GardenStreets streets_x = FindGardenStreets(tile, Axis::Y);
	const GardenStreets streets_y = FindGardenStreets(tile, Axis::X);
	uint64_t key = tile.base();
	if (streets_x.nearest < streets_y.nearest && streets_x.before != UINT_MAX) key = (1ULL << 63) | (static_cast<uint64_t>(TileX(tile)) << 32) | streets_x.before;
	if (streets_y.nearest < streets_x.nearest && streets_y.before != UINT_MAX) key = (3ULL << 62) | (static_cast<uint64_t>(TileY(tile)) << 32) | streets_y.before;
	/* The town salts a line, so neighbouring towns open their gaps on other lines. */
	uint64_t draw = (key ^ (static_cast<uint64_t>(t->index.base()) << 48)) * 0x9E3779B97F4A7C15ULL;
	draw ^= draw >> 29;
	draw *= 0xBF58476D1CE4E5B9ULL;
	draw ^= draw >> 32;
	return (draw >> 56) >= chance;
}

/**
 * Grows the town with an extra house.
 *  Check if there are enough neighbour house tiles
 *  next to the current tile. If there are enough
 *  add another house.
 *
 * @param t The current town.
 * @param tile The target tile for the extra house.
 * @param modes The parts of the town that are being grown.
 * @return true if an extra house has been added.
 */
static bool GrowTownWithExtraHouse(Town *t, TileIndex tile, TownExpandModes modes)
{
	/* We can't look further than that. */
	if (DistanceFromEdge(tile) == 0) return false;

	uint counter = 0; // counts the house neighbour tiles

	/* Check the tiles E,N,W and S of the current tile for houses */
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		/* Count both void and house tiles for checking whether there
		 * are enough houses in the area. This to make it likely that
		 * houses get build up to the edge of the map. */
		switch (GetTileType(TileAddByDiagDir(tile, dir))) {
			case TileType::House:
			case TileType::Void:
				counter++;
				break;

			default:
				break;
		}

		/* If there are enough neighbours stop here */
		if (counter >= 3) {
			if (IsTownGardenPlot(t, tile)) return false;
			return TryBuildTownHouse(t, tile, modes);
		}
	}
	return false;
}

/**
 * Grows the town with a road piece.
 *
 * @param t The current town.
 * @param tile The current tile.
 * @param rcmd The RoadBits we want to build on the tile.
 * @param rt The road type a new road tile takes. A road already there keeps its own.
 * @return true if the RoadBits have been added.
 */
static bool GrowTownWithRoad(const Town *t, TileIndex tile, RoadBits rcmd, RoadType rt)
{
	const DoCommandFlags flags = TownRoadFlags(t, tile);
	/* A nested command runs no test first, and a road refused after the backyard went leaves a bare plot. */
	if (!flags.Test(DoCommandFlag::Auto) && Command<Commands::BuildRoad>::Do(flags, tile, rcmd, rt, {}, t->index, BuildRoadFlags::None).Failed()) return false;
	return Command<Commands::BuildRoad>::Do(DoCommandFlags{flags}.Set(DoCommandFlag::Execute), tile, rcmd, rt, {}, t->index, BuildRoadFlags::None).Succeeded();
}

/** The edge piece @p piece meets other than @p edge. */
static DiagDirection PieceFarEdge(Track piece, DiagDirection edge)
{
	const RoadBits bits = RoadHalfPiecesToRoadBits(TrackToTrackBits(piece));
	for (DiagDirection other : EnumRange(DiagDirection::End)) {
		if (other != edge && bits.Any(DiagDirToRoadBits(other))) return other;
	}
	return DiagDirection::Invalid;
}

/** The half-tile track whose piece meets the edges @p a and @p b of a tile, two edges at one corner. */
static Track PieceMeetingEdges(DiagDirection a, DiagDirection b)
{
	return FindFirstTrack(RoadHalfPiecesMeeting(DiagDirToRoadBits(a)) & RoadHalfPiecesMeeting(DiagDirToRoadBits(b)));
}

/** Whether no road beside @p tile meets one of its edges outside @p meets, which a piece meeting only those would leave dead-ending. */
static bool NoRoadMeetsSides(TileIndex tile, RoadBits meets)
{
	for (DiagDirection side : EnumRange(DiagDirection::End)) {
		if (meets.Any(DiagDirToRoadBits(side))) continue;
		const TileIndex beside = TileAddByDiagDir(tile, side);
		if (IsValidTile(beside) && GetAnyRoadBits(beside, RoadTramType::Road, true).Any(DiagDirToRoadBits(ReverseDiagDir(side)))) return false;
	}
	return true;
}

/** Lays diagonal piece @p piece of road type @p rt on @p tile for @p t, tested first as GrowTownWithRoad does. */
static bool GrowTownWithPiece(const Town *t, TileIndex tile, Track piece, RoadType rt)
{
	if (!IsNormalRoadTile(tile) && !NoRoadMeetsSides(tile, RoadHalfPiecesToRoadBits(TrackToTrackBits(piece)))) return false;
	const DoCommandFlags flags = TownRoadFlags(t, tile);
	if (Command<Commands::BuildDiagonalRoad>::Do(flags, tile, tile, rt, piece, false, false, false).Failed()) return false;
	if (Command<Commands::BuildDiagonalRoad>::Do(DoCommandFlags{flags}.Set(DoCommandFlag::Execute), tile, tile, rt, piece, false, false, false).Failed()) return false;
	/* The piece command gives a new tile the closest town, which a growing town's walk would then turn back from. */
	if (HasTownOwnedRoad(tile)) SetTownIndex(tile, t->index);
	return true;
}

/**
 * The piece that carries the diagonal run ending on @p end on across its edge @p dir, for a street growing that way
 * (DESIGN.md Diagonal roads, step 6): the run's one open end, a lone piece whose line goes on behind it.
 * @return The opposite parallel piece for the tile across, or INVALID_TRACK where @p end is no run's open end there.
 */
static Track RunGoesOnPiece(TileIndex end, DiagDirection dir)
{
	if (!IsValidTile(end) || !IsNormalRoadTile(end) || !HasRoadHalfPieces(end) || IsRoadHalfPieceJunctionTile(end)) return INVALID_TRACK;
	const TrackBits pieces = GetRoadHalfPieces(end);
	if (!HasExactlyOneBit(pieces) || GetRoadHalfPieceWay(end) != DRD_NONE) return INVALID_TRACK;
	const Track run = FindFirstTrack(pieces);
	if (!RoadHalfPiecesToRoadBits(pieces).Any(DiagDirToRoadBits(dir)) || !RoadHalfPieceContinuesAcross(end, PieceFarEdge(run, dir))) return INVALID_TRACK;
	return TrackToOppositeTrack(run);
}

/** Whether @p tile is a plain two-way road of @p t with no pieces, works or tram, which a run can take over. */
static bool IsPlainTownRoad(const Town *t, TileIndex tile)
{
	if (!IsValidTile(tile) || !IsNormalRoadTile(tile) || HasRoadHalfPieces(tile) || !HasTownOwnedRoad(tile) || !MayTownModifyRoad(tile)) return false;
	return GetTownIndex(tile) == t->index && !HasRoadWorks(tile) && GetRoadBits(tile, RoadTramType::Tram).None();
}

/**
 * Whether @p tile is a plain two-way corner of @p t's roads meeting exactly edges @p a and @p b, which a run can take
 * over: no road beside meets its other edges, which the piece would leave dead-ending at its side.
 */
static bool IsPlainTownCorner(const Town *t, TileIndex tile, DiagDirection a, DiagDirection b)
{
	if (!IsPlainTownRoad(t, tile)) return false;
	const RoadBits bits = DiagDirToRoadBits(a) | DiagDirToRoadBits(b);
	return GetRoadBits(tile, RoadTramType::Road) == bits && NoRoadMeetsSides(tile, bits);
}

/** The piece meeting the same two edges as the plain corner @p bits. */
static Track CornerPiece(RoadBits bits)
{
	return FindFirstTrack(RoadHalfPiecesMeeting(bits) & ~RoadHalfPiecesMeeting(ROAD_ALL & ~bits));
}

/** Whether a plain corner @p bits of road type @p rt on @p tile passes the piece command's own type and slope refusals for its piece. */
static bool CornerTakesPiece(TileIndex tile, RoadBits bits, RoadType rt)
{
	if (!IsRoadHalfPieceType(rt)) return false;
	const Foundation foundation = GetRoadHalfFoundation(GetTileSlope(tile), TrackToTrackBits(CornerPiece(bits)));
	return foundation != Foundation::Invalid && (foundation != Foundation::Leveled || _settings_game.construction.build_on_slopes);
}

/** Whether the plain corner on @p tile passes the piece command's own type and slope refusals for its piece. */
static bool CornerTakesPiece(TileIndex tile)
{
	return CornerTakesPiece(tile, GetRoadBits(tile, RoadTramType::Road), GetRoadTypeRoad(tile));
}

/** Swaps the plain corner on @p tile for the piece meeting the same two edges, keeping the corner where the piece is refused. */
static bool CornerToPiece(TileIndex tile)
{
	const RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
	const RoadType rt = GetRoadTypeRoad(tile);
	const TownID town = GetTownIndex(tile);
	const Track piece = CornerPiece(bits);
	/* The piece command's own refusals, checked before the clear, so a corner is never cut and laid again for nothing. */
	if (!CornerTakesPiece(tile)) return false;
	const DoCommandFlags execute{DoCommandFlag::Execute, DoCommandFlag::NoWater};
	if (Command<Commands::LandscapeClear>::Do(execute, tile).Failed()) return false;
	if (Command<Commands::BuildDiagonalRoad>::Do(execute, tile, tile, rt, piece, false, false, false).Succeeded()) {
		SetTownIndex(tile, town);
		return true;
	}
	Command<Commands::BuildRoad>::Do(execute, tile, bits, rt, {}, town, BuildRoadFlags::PutBack);
	return false;
}

/**
 * The stub piece for a side street leaving the diagonal run on @p tile by its free edge @p street, the 90 degree stub
 * (DESIGN.md Diagonal roads, step 6), or INVALID_TRACK where the tile is no plain two-way run tile, the run ends there or a
 * junction sits beside it along the run.
 */
static Track RunStubAt(TileIndex tile, DiagDirection street)
{
	if (!IsNormalRoadTile(tile) || !HasRoadHalfPieces(tile) || IsRoadHalfPieceJunctionTile(tile)) return INVALID_TRACK;
	const TrackBits pieces = GetRoadHalfPieces(tile);
	if (!HasExactlyOneBit(pieces) || GetRoadHalfPieceWay(tile) != DRD_NONE) return INVALID_TRACK;
	for (DiagDirection edge : EnumRange(DiagDirection::End)) {
		if (!RoadHalfPiecesToRoadBits(pieces).Any(DiagDirToRoadBits(edge))) continue;
		const TileIndex along = TileAddByDiagDir(tile, edge);
		if (IsValidTile(along) && IsNormalRoadTile(along) && IsRoadHalfPieceJunctionTile(along)) return INVALID_TRACK;
	}
	return RunStubPiece(tile, street);
}

/** Corners a stair can turn into a run at most, from the street's end back. */
static constexpr uint STAIR_RUN_MAX = 16;

/**
 * Turns the plain corner on @p end, entered heading @p in and left toward @p out, into its piece, and each alternating
 * plain corner of @p t behind it, so a one-tile stair becomes a diagonal run.
 * @return The corners turned, 0 where @p end's corner refused its piece.
 */
static uint StairToRun(const Town *t, TileIndex end, DiagDirection in, DiagDirection out)
{
	if (!CornerToPiece(end)) return 0;
	TileIndex at = end;
	uint corners = 1;
	for (; corners < STAIR_RUN_MAX; corners++) {
		const TileIndex before = TileAddByDiagDir(at, ReverseDiagDir(in));
		std::swap(in, out);
		if (!IsPlainTownCorner(t, before, ReverseDiagDir(in), out) || !CornerToPiece(before)) break;
		at = before;
	}
	return corners;
}

/**
 * Turns the one-tile staircase a street heading @p on would make on @p tile into a diagonal run (DESIGN.md Diagonal
 * roads, step 6): the street turned from @p back_to into @p on on @p end and now turns back to @p back_to. The corners
 * of the stair behind become pieces on the same edges, back to its first corner, and @p tile takes the next piece.
 * @return Whether the run was laid. Nothing changes where @p tile or @p end's corner refuses its piece.
 */
static bool LayStairAsRun(const Town *t, TileIndex tile, TileIndex end, DiagDirection on, DiagDirection back_to)
{
	const Track next = PieceMeetingEdges(ReverseDiagDir(on), back_to);
	const RoadType rt = GetRoadTypeRoad(end);
	if (!NoRoadMeetsSides(tile, RoadHalfPiecesToRoadBits(TrackToTrackBits(next)))) return false;
	if (Command<Commands::BuildDiagonalRoad>::Do(TownRoadFlags(t, tile), tile, tile, rt, next, false, false, false).Failed()) return false;
	const uint corners = StairToRun(t, end, back_to, on);
	if (corners == 0) return false;
	Debug(map, 2, "Town growth: stair at {},{} laid as a run, {} corners", TileX(tile), TileY(tile), corners);
	return GrowTownWithPiece(t, tile, next, rt);
}

/**
 * Whether the tile behind the main road corner on @p from, entered heading @p on and left toward @p dir, takes its part of
 * the run LayMainStairAsRun lays: a plain corner turning from @p dir into @p on that takes a piece, or a run's piece.
 */
static bool MainStairBehindTakesRun(const Town *t, TileIndex from, DiagDirection on, DiagDirection dir)
{
	const TileIndex before = TileAddByDiagDir(from, ReverseDiagDir(on));
	const Track run_before = PieceMeetingEdges(ReverseDiagDir(dir), on);
	const bool piece_before = IsValidTile(before) && IsNormalRoadTile(before) && GetRoadHalfPieces(before) == TrackToTrackBits(run_before) &&
			!IsRoadHalfPieceJunctionTile(before) && GetRoadHalfPieceWay(before) == DRD_NONE;
	if (piece_before) return true;
	/* A corner behind that would keep its corner leaves the new piece alone between two corners, so both must take one. */
	return IsPlainTownCorner(t, before, ReverseDiagDir(dir), on) && CornerTakesPiece(before) && EnsureNoVehicleOnGround(before).Succeeded();
}

/**
 * Turns the main road corner @p from just laid, entered heading @p on and left toward @p dir, into a piece where it
 * makes a one-tile stair (DESIGN.md Diagonal roads, step 6): the tile behind turned from @p dir into @p on, as a plain
 * corner or as a run's piece. A stair's corners behind become pieces as in LayStairAsRun, so the stair is one run.
 */
static void LayMainStairAsRun(const Town *t, TileIndex from, DiagDirection on, DiagDirection dir)
{
	if (!IsPlainTownCorner(t, from, ReverseDiagDir(on), dir) || !CornerTakesPiece(from) || !MainStairBehindTakesRun(t, from, on, dir)) return;
	const uint corners = StairToRun(t, from, on, dir);
	if (corners > 0) Debug(map, 2, "Town growth: main road stair at {},{} laid as a run, {} corners", TileX(from), TileY(from), corners);
}

/** Whether LayMainStairAsRun turns the stair a main road step from @p from makes into a run, checked before the step lays its corner. */
static bool MainStepStairTakesRun(const Town *t, TileIndex from, DiagDirection on, DiagDirection dir)
{
	const RoadBits corner = DiagDirToRoadBits(ReverseDiagDir(on)) | DiagDirToRoadBits(dir);
	return IsPlainTownRoad(t, from) && NoRoadMeetsSides(from, corner) && CornerTakesPiece(from, corner, GetTownMainRoadType()) &&
			EnsureNoVehicleOnGround(from).Succeeded() && MainStairBehindTakesRun(t, from, on, dir);
}

/**
 * Checks if a town road can be continued into the next tile.
 *  Road vehicle stations, bridges, and tunnels are fine, as long as they are facing the right direction.
 *
 * @param t The current town
 * @param tile The tile where the road would be built
 * @param road_dir The direction of the road
 * @param rt The road type the road continues in
 * @return true if the road can be continued, else false
 */
static bool CanRoadContinueIntoNextTile(const Town *t, const TileIndex tile, const DiagDirection road_dir, RoadType rt)
{
	const TileIndexDiff delta = TileOffsByDiagDir(road_dir); // +1 tile in the direction of the road
	TileIndex next_tile = tile + delta; // The tile beyond which must be connectable to the target tile

	/* Before we try anything, make sure the tile is on the map and not the void. */
	if (!IsValidTile(next_tile)) return false;

	/* If the next tile is a bridge or tunnel, allow if it's continuing in the same direction. */
	if (IsTileType(next_tile, TileType::TunnelBridge)) {
		return GetTunnelBridgeTransportType(next_tile) == TransportType::Road && GetTunnelBridgeDirection(next_tile) == road_dir;
	}

	/* If the next tile is a station, allow if it's a road station facing the proper direction. Otherwise return false. */
	if (IsTileType(next_tile, TileType::Station)) {
		/* If the next tile is a road station, allow if it can be entered by the new tunnel/bridge, otherwise disallow. */
		if (IsDriveThroughStopTile(next_tile)) return GetDriveThroughStopAxis(next_tile) == DiagDirToAxis(road_dir);
		if (IsBayRoadStopTile(next_tile)) return GetBayRoadStopDir(next_tile) == ReverseDiagDir(road_dir);
		return false;
	}

	/* If the next tile is a road depot, allow if it's facing the right way. */
	if (IsTileType(next_tile, TileType::Road)) {
		return IsRoadDepot(next_tile) && GetRoadDepotDirection(next_tile) == ReverseDiagDir(road_dir);
	}

	/* If the next tile is a railroad track, check if towns are allowed to build level crossings.
	 * If level crossing are not allowed, reject the construction. Else allow DoCommandOld to determine if the rail track is buildable. */
	if (IsTileType(next_tile, TileType::Railway) && !t->GetAllowBuildLevelCrossings()) return false;

	RoadBits rcmd = DiagDirToRoadBits(ReverseDiagDir(road_dir));

	/* If a road tile can be built, the construction is allowed. */
	return Command<Commands::BuildRoad>::Do(TownRoadFlags(t, next_tile), next_tile, rcmd, rt, {}, t->index, BuildRoadFlags::None).Succeeded();
}

/** Whether a road bridge of the look towns build spans @p tile to @p bridge_tile. */
bool CanBuildTownBridge(TileIndex tile, TileIndex bridge_tile, RoadType rt)
{
	if (CrossesTownKeepOut(tile, bridge_tile)) return false;
	const std::array<TileIndex, 2> heads{tile, bridge_tile};
	if (WorksMayTakeFields(heads).Failed()) return false;
	const uint length = GetTunnelBridgeLength(tile, bridge_tile);
	const BridgeType bridge_type = GetPlainBridgeType(length);
	if (!MayTownBuildBridgeType(bridge_type, length)) return false;
	return Command<Commands::BuildBridge>::Do(CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildBridge>()), tile, bridge_tile, TransportType::Road, bridge_type, rt, BuildBridgeFlags::None).Succeeded();
}

/**
 * Builds a road bridge of the look towns build from @p tile to @p bridge_tile.
 * @return Whether it was built.
 */
bool BuildTownBridge(TileIndex tile, TileIndex bridge_tile, RoadType rt)
{
	if (!CanBuildTownBridge(tile, bridge_tile, rt)) return false;
	/* Each head clears its own field, so the two go first as one loss. */
	const std::array<TileIndex, 2> heads{tile, bridge_tile};
	TakeWorksFields(heads);
	const BridgeType bridge_type = GetPlainBridgeType(GetTunnelBridgeLength(tile, bridge_tile));
	Command<Commands::BuildBridge>::Do(CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildBridge>()).Set(DoCommandFlag::Execute), tile, bridge_tile, TransportType::Road, bridge_type, rt, BuildBridgeFlags::None);
	return true;
}

/** Whether a town bridges over @p tile as a one-way road it cannot join. A town's own avenues it joins instead (DESIGN.md Avenues). */
static bool IsTownBridgedOneWayRoad(TileIndex tile)
{
	return IsNormalRoadTile(tile) && GetDisallowedRoadDirections(tile).Any() && !IsRoadOwner(tile, RoadTramType::Road, OWNER_TOWN);
}

/**
 * Grows the town with a bridge.
 *  At first we check if a bridge is reasonable.
 *  If so we check if we are able to build it.
 *
 * @param t The current town
 * @param tile The current tile
 * @param bridge_dir The valid direction in which to grow a bridge
 * @param rt The road type of the bridge
 * @return true if a bridge has been build else false
 */
static bool GrowTownWithBridge(const Town *t, const TileIndex tile, const DiagDirection bridge_dir, RoadType rt)
{
	assert(bridge_dir < DiagDirection::End);

	if (!t->GetAllowBuildBridges()) return false;

	const Slope slope = GetTileSlope(tile);

	/* Make sure the direction is compatible with the slope.
	 * Well we check if the slope has an up bit set in the
	 * reverse direction. */
	if (slope != SLOPE_FLAT && slope & InclinedSlope(bridge_dir)) return false;

	/* Assure that the bridge is connectable to the start side */
	if (!GetTownRoadBits(TileAddByDiagDir(tile, ReverseDiagDir(bridge_dir))).Any(DiagDirToRoadBits(bridge_dir))) return false;

	/* We are in the right direction */
	uint bridge_length = 0;       // This value stores the length of the possible bridge
	TileIndex bridge_tile = tile; // Used to store the other waterside

	const TileIndexDiff delta = TileOffsByDiagDir(bridge_dir);

	/* To prevent really small towns from building disproportionately
	 * long bridges, make the max a function of its population. */
	const uint TOWN_BRIDGE_LENGTH_CAP = 11;
	uint base_bridge_length = 5;
	uint max_bridge_length = std::min(t->cache.population / 1000 + base_bridge_length, TOWN_BRIDGE_LENGTH_CAP);

	if (slope == SLOPE_FLAT) {
		/* Bridges starting on flat tiles are only allowed when crossing rivers, rails or one-way roads. */
		do {
			if (bridge_length++ >= base_bridge_length) {
				/* Allow to cross rivers, not big lakes, nor large amounts of rails or one-way roads. */
				return false;
			}
			bridge_tile += delta;
		} while (IsValidTile(bridge_tile) && ((IsWaterTile(bridge_tile) && !IsSea(bridge_tile)) || IsPlainRailTile(bridge_tile) || IsTownBridgedOneWayRoad(bridge_tile)));
	} else {
		do {
			if (bridge_length++ >= max_bridge_length) {
				/* Ensure the bridge is not longer than the max allowed length. */
				return false;
			}
			bridge_tile += delta;
		} while (IsValidTile(bridge_tile) && (IsWaterTile(bridge_tile) || IsPlainRailTile(bridge_tile) || IsTownBridgedOneWayRoad(bridge_tile)));
	}

	/* Don't allow a bridge where the start and end tiles are adjacent with no span between. */
	if (bridge_length == 1) return false;

	if (!IsValidTile(bridge_tile) || !IsValidTile(bridge_tile + delta)) return false;
	if (!MayTownModifyRoad(bridge_tile) || !MayTownModifyRoad(bridge_tile + delta)) return false;

	/* Make sure the road can be continued past the bridge. At this point, bridge_tile holds the end tile of the bridge. */
	if (!CanRoadContinueIntoNextTile(t, bridge_tile, bridge_dir, rt)) return false;

	/* If another parallel bridge exists nearby, this one would be redundant and shouldn't be built. We don't care about flat bridges. */
	if (slope != SLOPE_FLAT) {
		for (auto search : SpiralTileSequence(tile, bridge_length, 0, 0)) {
			/* Only consider bridge head tiles. */
			if (!IsBridgeTile(search)) continue;

			/* Only consider road bridges. */
			if (GetTunnelBridgeTransportType(search) != TransportType::Road) continue;

			/* If the bridge is facing the same direction as the proposed bridge, we've found a redundant bridge. */
			if (GetTileSlope(search) & InclinedSlope(ReverseDiagDir(bridge_dir))) return false;
		}
	}

	return BuildTownBridge(tile, bridge_tile, rt);
}

/**
 * Grows the town with a tunnel.
 *  First we check if a tunnel is reasonable.
 *  If so we check if we are able to build it.
 *
 * @param t The current town
 * @param tile The current tile
 * @param tunnel_dir The valid direction in which to grow a tunnel
 * @param rt The road type of the tunnel
 * @return true if a tunnel has been built, else false
 */
static bool GrowTownWithTunnel(const Town *t, const TileIndex tile, const DiagDirection tunnel_dir, RoadType rt)
{
	assert(tunnel_dir < DiagDirection::End);

	const TownTunnelMode tunnel_mode = t->GetBuildTunnelMode();
	if (tunnel_mode == TTM_FORBIDDEN) return false;

	Slope slope = GetTileSlope(tile);

	/* Only consider building a tunnel if the starting tile is sloped properly. */
	if (slope != InclinedSlope(tunnel_dir)) return false;

	/* Assure that the tunnel is connectable to the start side */
	if (!GetTownRoadBits(TileAddByDiagDir(tile, ReverseDiagDir(tunnel_dir))).Any(DiagDirToRoadBits(tunnel_dir))) return false;

	const TileIndexDiff delta = TileOffsByDiagDir(tunnel_dir);
	int max_tunnel_length = 0;

	/* There are two conditions for building tunnels: Under a mountain and under an obstruction. */
	if (CanRoadContinueIntoNextTile(t, tile, tunnel_dir, rt)) {
		if (tunnel_mode != TTM_ALLOWED) return false;

		/* Only tunnel under a mountain if the slope is continuous for at least 4 tiles. We want tunneling to be a last resort for large hills. */
		TileIndex slope_tile = tile;
		for (uint8_t tiles = 0; tiles < 4; tiles++) {
			if (!IsValidTile(slope_tile)) return false;
			slope = GetTileSlope(slope_tile);
			if (slope != InclinedSlope(tunnel_dir) && !IsSteepSlope(slope) && !IsSlopeWithOneCornerRaised(slope)) return false;
			slope_tile += delta;
		}

		/* More population means longer tunnels, but make sure we can at least cover the smallest mountain which necessitates tunneling. */
		max_tunnel_length = (t->cache.population / 1000) + 7;
	} else {
		/* When tunneling under an obstruction, the length limit is 5, enough to tunnel under a four-track railway. */
		max_tunnel_length = 5;
	}

	uint8_t tunnel_length = 0;
	TileIndex tunnel_tile = tile; // Iterator to store the other end tile of the tunnel.

	/* Find the end tile of the tunnel for length and continuation checks. */
	do {
		if (tunnel_length++ >= max_tunnel_length) return false;
		tunnel_tile += delta;
		/* The tunnel ends when start and end tiles are the same height. */
	} while (IsValidTile(tunnel_tile) && GetTileZ(tile) != GetTileZ(tunnel_tile));

	/* Don't allow a tunnel where the start and end tiles are adjacent. */
	if (tunnel_length == 1) return false;

	/* Make sure the road can be continued past the tunnel. At this point, tunnel_tile holds the end tile of the tunnel. */
	if (!CanRoadContinueIntoNextTile(t, tunnel_tile, tunnel_dir, rt)) return false;
	if (CrossesTownKeepOut(tile, tunnel_tile)) return false;

	/* Attempt to build the tunnel. Return false if it fails to let the town build a road instead. */
	const std::array<TileIndex, 2> portals{tile, tunnel_tile};
	if (WorksMayTakeFields(portals).Failed()) return false;
	if (Command<Commands::BuildTunnel>::Do(CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildTunnel>()), tile, TransportType::Road, rt).Succeeded()) {
		TakeWorksFields(portals);
		Command<Commands::BuildTunnel>::Do(CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildTunnel>()).Set(DoCommandFlag::Execute), tile, TransportType::Road, rt);
		return true;
	}

	return false;
}

static bool TownCanGrowRoad(TileIndex tile);

/** Adds the missing ones of @p bits to the town road on @p tile, or tests that it can. A new road tile takes @p rt. A road already there keeps its own. */
static bool AddTownRoadBits(const Town *t, TileIndex tile, RoadBits bits, RoadType rt, bool execute)
{
	/* Every edge of a pair leads on along a carriageway, so no street joins it there, and a pair takes no junction. */
	if (IsNormalRoadTile(tile) && IsRoadHalfPiecePairTile(tile)) return false;
	const RoadBits missing = bits & ~GetAnyRoadBits(tile, RoadTramType::Road, true);
	if (missing.None()) return true;
	if (IsTileType(tile, TileType::Road) && !IsNormalRoad(tile)) return false;
	if (IsRoadHalfPieceTile(tile) && HasExactlyOneBit(missing.base())) {
		DiagDirection street = DiagDirection::Invalid;
		for (DiagDirection dir : EnumRange(DiagDirection::End)) {
			if (missing == DiagDirToRoadBits(dir)) street = dir;
		}
		const Track stub = RunStubAt(tile, street);
		if (IsValidTrack(stub)) {
			const CommandCost tested = Command<Commands::BuildDiagonalRoad>::Do(TownRoadFlags(t, tile), tile, tile, GetRoadTypeRoad(tile), stub, false, false, false);
			if (tested.Succeeded()) return !execute || GrowTownWithPiece(t, tile, stub, GetRoadTypeRoad(tile));
		}
	}
	if (execute) return GrowTownWithRoad(t, tile, missing, rt);
	return Command<Commands::BuildRoad>::Do(TownRoadFlags(t, tile), tile, missing, rt, {}, t->index, BuildRoadFlags::None).Succeeded();
}

/**
 * Joins each diagonal piece side that the street bits @p bits on @p tile point into, by the stub or a 45 degree T, or
 * with @p execute false tests that each joins, so a street never dead-ends at a run's side (DESIGN.md Diagonal roads, step 6).
 */
static bool JoinRunSides(const Town *t, TileIndex tile, RoadBits bits, bool execute)
{
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		if (!bits.Any(DiagDirToRoadBits(dir))) continue;
		const TileIndex beyond = TileAddByDiagDir(tile, dir);
		if (!IsValidTile(beyond) || !IsRoadHalfPieceTile(beyond)) continue;
		const RoadBits back = DiagDirToRoadBits(ReverseDiagDir(dir));
		if (GetAnyRoadBits(beyond, RoadTramType::Road, true).Any(back)) continue;
		if (!AddTownRoadBits(t, beyond, back, GetRoadTypeRoad(beyond), execute)) return false;
	}
	return true;
}

/**
 * Whether a street ends at @p tile, with at most one neighbour its road meets. Its plots are never gardens, so every close gets houses.
 * A main road's half tile end out in the country is no street end.
 */
static bool IsStreetEnd(TileIndex tile)
{
	if (!IsNormalRoadTile(tile) || HasExactlyOneBit(GetRoadBits(tile, RoadTramType::Road).base())) return false;
	uint joined = 0;
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		if (RoadMeetsNeighbour(tile, dir)) joined++;
	}
	return joined <= 1;
}

/** Whether the town street on @p from has an open end or half tile end toward @p dir that goes on into the next tile, where no water, slope or railway stops it. */
static bool StreetGoesOnTo(TileIndex from, DiagDirection dir)
{
	if (!IsValidTile(from) || !IsNormalRoadTile(from) || !HasTownOwnedRoad(from)) return false;
	const RoadBits bits = GetRoadBits(from, RoadTramType::Road);
	const bool half_end = bits == DiagDirToRoadBits(ReverseDiagDir(dir));
	if (!half_end && !bits.Any(DiagDirToRoadBits(dir))) return false;
	return !StreetStopsAt(TileAddByDiagDir(from, dir), dir);
}

/** Whether @p tile is where a street's open end or half tile end goes on, which the town keeps free of houses unless water, a slope or a railway stops the street there. */
static bool IsStreetWayOn(TileIndex tile)
{
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		if (StreetGoesOnTo(TileAddByDiagDir(tile, ReverseDiagDir(dir)), dir)) return true;
	}
	return false;
}

/** Whether a street laid on @p tile, along @p road, would have a plot beside it the town builds now or a house already there. */
static bool HasPlotBeside(const Town *t, TileIndex tile, RoadBits road)
{
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		if (road.Any(DiagDirToRoadBits(dir))) continue;
		const TileIndex side = TileAddByDiagDir(tile, dir);
		if (!IsValidTile(side) || DistanceFromEdge(side) == 0) continue;
		if (IsTileType(side, TileType::House)) return true;
		if (!IsTownOpenLand(side)) continue;
		if (HasTileWaterGround(side) || IsSteepSlope(GetTileSlope(side))) continue;
		if (!IsTownGardenPlot(t, side)) return true;
	}
	return false;
}

/** New tiles a street can lay to join a road near its end. */
static constexpr uint STREET_JOIN_REACH = 6;
/** Road steps from a street's end within which a join would only close a tiny loop on itself. */
static constexpr uint STREET_JOIN_MIN_LOOP = 8;

/** Road tiles within STREET_JOIN_MIN_LOOP steps of @p end along the roads, which a join must not reach. */
static std::vector<TileIndex> RoadTilesNear(TileIndex end)
{
	std::vector<TileIndex> close_by{end};
	size_t ring_start = 0;
	for (uint step = 0; step < STREET_JOIN_MIN_LOOP; step++) {
		const size_t ring_end = close_by.size();
		for (size_t i = ring_start; i < ring_end; i++) {
			for (DiagDirection dir : EnumRange(DiagDirection::End)) {
				if (!RoadMeetsNeighbour(close_by[i], dir)) continue;
				const TileIndex next = TileAddByDiagDir(close_by[i], dir);
				if (std::ranges::find(close_by, next) == close_by.end()) close_by.push_back(next);
			}
		}
		ring_start = ring_end;
	}
	return close_by;
}

/** Whether a street of @p t that joins a road or branches can lay a tile on @p tile: open land, the town's own backyards included. */
static bool IsStreetJoinLand(const Town *t, TileIndex tile)
{
	if (!IsValidTile(tile) || DistanceFromEdge(tile) == 0 || InTownRoadKeepOut(tile)) return false;
	if (IsTownBackyardLand(t, tile)) return !IsBridgeAbove(tile) && !IsSteepSlope(GetTileSlope(tile));
	if (!IsTownOpenLand(tile)) return false;
	if (HasTileWaterGround(tile) || IsBridgeAbove(tile)) return false;
	return !IsSteepSlope(GetTileSlope(tile));
}

/**
 * Joins the street that ends on @p end to a road a few tiles away, so streets loop back rather than stop (DESIGN.md Town streets).
 * The join starts on the tile past the end toward @p dir, crosses only open land, and never closes a tiny loop on the street itself.
 * @param t The town.
 * @param end The street's last road tile.
 * @param dir Direction the street would go on in.
 * @return true if the join was built.
 */
static bool TryJoinStreet(Town *t, TileIndex end, DiagDirection dir)
{
	const TileIndex first = TileAddByDiagDir(end, dir);
	if (!IsStreetJoinLand(t, first)) return false;

	/* Breadth first over open land, straight on tried first, so the shortest and straightest join wins. */
	struct Step { TileIndex tile; DiagDirection in; int parent; uint depth; };
	std::vector<Step> steps{{first, dir, -1, 1}};
	std::optional<std::vector<TileIndex>> close_by;
	for (size_t i = 0; i < steps.size(); i++) {
		const Step step = steps[i];
		for (DiagDirDiff turn : {DiagDirDiff::Same, DiagDirDiff::Right90, DiagDirDiff::Left90}) {
			const DiagDirection out = ChangeDiagDir(step.in, turn);
			const TileIndex next = TileAddByDiagDir(step.tile, out);
			if (!IsValidTile(next)) continue;
			if (GetTownRoadBits(next).Any()) {
				if (!close_by.has_value()) close_by = RoadTilesNear(end);
				if (std::ranges::find(*close_by, next) != close_by->end() || !TownCanGrowRoad(next)) continue;
				/* Lay the path back from the road it meets. Test every tile before building any. */
				std::vector<std::pair<TileIndex, RoadBits>> plan{{next, DiagDirToRoadBits(ReverseDiagDir(out))}};
				DiagDirection forward = out;
				for (int k = static_cast<int>(i); k >= 0; k = steps[k].parent) {
					plan.emplace_back(steps[k].tile, DiagDirToRoadBits(forward) | DiagDirToRoadBits(ReverseDiagDir(steps[k].in)));
					forward = steps[k].in;
				}
				plan.emplace_back(end, DiagDirToRoadBits(dir));
				std::vector<TileIndex> path;
				for (const auto &piece : plan) path.push_back(piece.first);
				/* Each field tile can pass the town's one-tile test alone, but together they can cut a corner off the farm's block. So the whole path asks once and takes its fields as one loss (R10). */
				if (WorksMayTakeFields(path).Failed()) continue;
				const RoadType rt = GetTownStreetRoadType();
				const bool buildable = std::ranges::all_of(plan, [t, rt](const auto &piece) { return AddTownRoadBits(t, piece.first, piece.second, rt, false); });
				if (!buildable) continue;
				TakeWorksFields(path);
				for (const auto &[tile, bits] : plan) AddTownRoadBits(t, tile, bits, rt, true);
				return true;
			}
			if (step.depth >= STREET_JOIN_REACH || !IsStreetJoinLand(t, next)) continue;
			if (std::ranges::any_of(steps, [next](const Step &s) { return s.tile == next; })) continue;
			steps.push_back({next, out, static_cast<int>(i), step.depth + 1});
		}
	}
	return false;
}

/**
 * Turns a Street tile a main road runs along or through, junctions included, into the main road type (DESIGN.md Highways).
 * The street beyond keeps its type. Only plain road tiles of the town or nobody change, which costs nothing.
 * @param tile The tile the main road now runs on.
 */
void MakeMainRoadTile(TileIndex tile)
{
	const RoadType street_rt = GetTownStreetRoadType();
	const RoadType main_rt = GetTownMainRoadType();
	if (street_rt == main_rt || !IsNormalRoadTile(tile) || GetRoadTypeRoad(tile) != street_rt) return;
	const Owner owner = GetRoadOwner(tile, RoadTramType::Road);
	if (owner != OWNER_TOWN && owner != OWNER_NONE) return;
	SetRoadType(tile, RoadTramType::Road, main_rt);
	MarkTileDirtyByTile(tile);
	/* A vehicle on the tile takes the new type's speed limit, as after a conversion. */
	for (RoadVehicle *rv : VehiclesOnTile<VehicleType::Road>(tile)) rv->First()->CargoChanged();
}

/** Tiles along a main road within which a street makes no second junction (DESIGN.md Town generation). */
static constexpr uint MAIN_ROAD_JUNCTION_GAP = 4;

/** Whether another junction lies within MAIN_ROAD_JUNCTION_GAP tiles of @p tile along the main road through it. */
static bool HasMainJunctionNear(TileIndex tile, RoadType main_rt)
{
	for (DiagDirection first : EnumRange(DiagDirection::End)) {
		if (!RoadMeetsNeighbour(tile, first)) continue;
		TileIndex at = tile;
		DiagDirection dir = first;
		for (uint step = 0; step < MAIN_ROAD_JUNCTION_GAP; step++) {
			at = TileAddByDiagDir(at, dir);
			if (!IsNormalRoadTile(at) || GetRoadTypeRoad(at) != main_rt) break;
			const RoadBits bits = GetRoadBits(at, RoadTramType::Road);
			if (CountBits(bits.base()) >= 3) return true;
			const RoadBits on = bits & ~DiagDirToRoadBits(ReverseDiagDir(dir));
			if (!HasExactlyOneBit(on.base())) break;
			for (DiagDirection next : EnumRange(DiagDirection::End)) {
				if (on.Any(DiagDirToRoadBits(next))) dir = next;
			}
		}
	}
	return false;
}

/** Whether adding @p pieces to @p tile makes a new junction on a main road within MAIN_ROAD_JUNCTION_GAP of another. */
static bool MakesMainJunctionNear(TileIndex tile, RoadBits pieces)
{
	if (!IsNormalRoadTile(tile)) return false;
	const RoadBits existing = GetRoadBits(tile, RoadTramType::Road);
	if (CountBits(existing.base()) >= 3 || CountBits((existing | pieces).base()) < 3) return false;
	const RoadType main_rt = GetTownMainRoadType();
	return GetRoadTypeRoad(tile) == main_rt && HasMainJunctionNear(tile, main_rt);
}

/** Most corners a town junction on a corner chain of a one-way road can leave two-way, so growth still reaches past a ring boulevard's diagonals. */
static constexpr uint ONE_WAY_CORNERS_SPARED = 1;

/**
 * Whether adding @p pieces to @p tile makes a junction that leaves too much of a town one-way road two-way. That is a
 * junction on a one-way tile whose neighbours along it are not one-way straights the same way, or on a corner chain
 * between one-way tiles with more than ONE_WAY_CORNERS_SPARED other corners. The cached one-way state spans no chain
 * that meets a junction (DESIGN.md Ring boulevards). A diagonal piece run sets its way on every tile, so its junction
 * tile keeps it, and a piece without one between one-way tiles is a gap with no corner to spare.
 */
static bool MakesOneWayJunction(TileIndex tile, RoadBits pieces)
{
	if (!IsNormalRoadTile(tile)) return false;
	const RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
	const bool piece = IsRoadHalfPieceTile(tile);
	if (CountBits(bits.base()) != 2 || (bits | pieces) == bits || !IsRoadOwner(tile, RoadTramType::Road, OWNER_TOWN)) return false;
	const DisallowedRoadDirections drd = GetDisallowedRoadDirections(tile);
	std::array<DiagDirection, 2> arms{};
	size_t arm_count = 0;
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		if (bits.Any(DiagDirToRoadBits(dir))) arms[arm_count++] = dir;
	}
	if (piece && GetRoadHalfPieceWay(tile).Any()) return false;
	if (drd.None()) {
		const std::optional<uint> corners_first = RoadChainTilesToOneWay(tile, arms[0], ONE_WAY_CHAIN_REACH);
		const std::optional<uint> corners_second = RoadChainTilesToOneWay(tile, arms[1], ONE_WAY_CHAIN_REACH);
		if (!corners_first.has_value() || !corners_second.has_value()) return false;
		return piece || *corners_first + *corners_second > ONE_WAY_CORNERS_SPARED;
	}
	for (DiagDirection dir : arms) {
		const TileIndex beside = TileAddByDiagDir(tile, dir);
		if (!IsValidTile(beside) || !IsNormalRoadTile(beside) || GetRoadBits(beside, RoadTramType::Road) != bits || GetDisallowedRoadDirections(beside) != drd) return true;
	}
	return false;
}

/**
 * Whether a street that adds @p pieces to @p tile adds a staircase with either corner on a main road. That is a main
 * road stair (DESIGN.md Diagonal roads, step 6).
 */
static bool StreetMakesMainStair(TileIndex tile, RoadBits pieces)
{
	const std::array<PlannedRoadBits, 1> planned{{{tile, GetAnyRoadBits(tile, RoadTramType::Road, true) | pieces}}};
	return std::ranges::any_of(NewStairs(planned), [](const StairPair &stair) { return IsTownMainRoadTile(stair.corner) || IsTownMainRoadTile(stair.partner); });
}

/**
 * Whether a town may add @p pieces of road type @p rt to @p tile. A street adds no junction to a main road near another
 * junction along it, so a ring or main road keeps long unbroken runs and never reads as one more street of the grid.
 * A street also makes no main road stair. No town road makes a junction that leaves its one-way road two-way.
 */
bool MainRoadTakesStreet(TileIndex tile, RoadBits pieces, RoadType rt)
{
	if (MakesOneWayJunction(tile, pieces)) return false;
	if (rt == GetTownMainRoadType()) return true;
	return !MakesMainJunctionNear(tile, pieces) && !StreetMakesMainStair(tile, pieces);
}

/** Whether a town street may add @p pieces to @p tile, as MainRoadTakesStreet. */
static bool MainRoadTakesTownStreet(TileIndex tile, RoadBits pieces)
{
	return MainRoadTakesStreet(tile, pieces, GetTownStreetRoadType());
}

/** Whether a street heading @p dir may run onto @p tile, which a main road there refuses near its other junctions. */
static bool StreetMayEnter(TileIndex tile, DiagDirection dir)
{
	if (!IsValidTile(tile)) return true;
	/* A piece's free side takes a street only on a lone two-way run piece, as a stub or a 45 degree T, else the street dead-ends there. */
	if (IsRoadHalfPieceTile(tile) && !GetAnyRoadBits(tile, RoadTramType::Road, true).Any(DiagDirToRoadBits(ReverseDiagDir(dir)))) {
		if (!HasExactlyOneBit(GetRoadHalfPieces(tile)) || IsRoadHalfPieceJunctionTile(tile) || GetRoadHalfPieceWay(tile) != DRD_NONE) return false;
	}
	return MainRoadTakesTownStreet(tile, DiagDirToRoadBits(ReverseDiagDir(dir)));
}

/**
 * Whether a main road step leaves a main road stair once @p planned is laid (DESIGN.md Diagonal roads, step 6): it adds a
 * staircase with a corner on a main road, or makes main a corner of one already there, on the step's tiles or the
 * street tiles @p along it. The stair LayMainStairAsRun turns into a run is allowed.
 * @param t The town.
 * @param from The road tile the step leaves from, entered heading @p on on a plain end, else DiagDirection::Invalid.
 * @param on The heading the road came onto @p from with.
 * @param dir The heading of the step.
 * @param along The street tiles the step makes main.
 * @param planned The road bits on @p from and the tile ahead once the step is laid.
 * @return Whether the step is refused.
 */
static bool MainStepMakesStair(const Town *t, TileIndex from, DiagDirection on, DiagDirection dir, std::span<const TileIndex> along,
		std::span<const PlannedRoadBits> planned)
{
	const bool turns = on != DiagDirection::Invalid && on != dir && on != ReverseDiagDir(dir);
	const TileIndex before = turns ? TileAddByDiagDir(from, ReverseDiagDir(on)) : INVALID_TILE;
	const bool run = turns && MainStepStairTakesRun(t, from, on, dir);
	const auto laid_as_run = [&](const StairPair &stair) {
		return run && ((stair.corner == from && stair.partner == before) || (stair.corner == before && stair.partner == from));
	};
	/* A company road or another type on the path stays as it is, so it makes no main road stair. */
	const auto becomes_main = [](TileIndex tile) {
		if (!IsNormalRoadTile(tile)) return false;
		const Owner owner = GetRoadOwner(tile, RoadTramType::Road);
		return GetRoadTypeRoad(tile) == GetTownMainRoadType() ||
				(GetRoadTypeRoad(tile) == GetTownStreetRoadType() && (owner == OWNER_TOWN || owner == OWNER_NONE));
	};
	std::vector<TileIndex> made_main;
	for (const PlannedRoadBits &plan : planned) made_main.push_back(plan.tile);
	for (TileIndex tile : along) {
		if (becomes_main(tile)) made_main.push_back(tile);
	}
	const auto main_after = [&](TileIndex tile) { return IsTownMainRoadTile(tile) || std::ranges::find(made_main, tile) != made_main.end(); };
	const auto new_main_stair = [&](const StairPair &stair) { return !laid_as_run(stair) && (main_after(stair.corner) || main_after(stair.partner)); };
	if (std::ranges::any_of(NewStairs(planned), new_main_stair)) return true;
	for (TileIndex tile : made_main) {
		if (IsTownMainRoadTile(tile)) continue;
		for (RoadBits corner : RoadCornersOf(tile, planned)) {
			if (corner == ROAD_NONE) break;
			for (TileIndex partner : FindCornerPartners(tile, corner, planned).zigzag) {
				if (partner != INVALID_TILE && !laid_as_run({tile, partner})) return true;
			}
		}
	}
	return false;
}

/**
 * Lays one tile of a main road from @p from toward @p dir, or joins the road already there (DESIGN.md Town streets).
 * A step that would leave a main road stair is refused, so growth tries the next heading or end.
 * @param t The town.
 * @param from A road tile of the town's network.
 * @param dir Direction to build in.
 * @param along The street tiles between the main road and @p from, which the step makes main.
 * @return true if the road went on or joined.
 */
bool GrowTownMainRoad(Town *t, TileIndex from, DiagDirection dir, std::span<const TileIndex> along)
{
	AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
	const TileIndex next = TileAddByDiagDir(from, dir);
	if (!IsValidTile(next) || DistanceFromEdge(next) == 0 || !MayTownModifyRoad(next)) return false;
	if (IsTileType(next, TileType::Railway) && !t->GetAllowBuildLevelCrossings()) return false;
	if (!TownCanGrowRoad(from)) return false;
	const RoadBits back = DiagDirToRoadBits(ReverseDiagDir(dir));
	const RoadType rt = GetTownMainRoadType();
	/* The way the road came in on a plain end, so a turn back right after its last turn lays as a run. */
	const RoadBits from_bits = GetTownRoadBits(from);
	DiagDirection on = DiagDirection::Invalid;
	if (IsNormalRoadTile(from) && !HasRoadHalfPieces(from) && HasExactlyOneBit(from_bits.base())) {
		for (DiagDirection side : EnumRange(DiagDirection::End)) {
			if (from_bits.Any(DiagDirToRoadBits(side))) on = ReverseDiagDir(side);
		}
	}
	const auto stair_to_run = [&]() {
		if (on != DiagDirection::Invalid && on != dir && on != ReverseDiagDir(dir)) LayMainStairAsRun(t, from, on, dir);
	};
	const std::array<PlannedRoadBits, 2> planned{{{from, GetAnyRoadBits(from, RoadTramType::Road, true) | DiagDirToRoadBits(dir)},
			{next, GetAnyRoadBits(next, RoadTramType::Road, true) | back}}};
	if (MainStepMakesStair(t, from, on, dir, along, planned)) return false;
	if (GetTownRoadBits(next).Any()) {
		if (!TownCanGrowRoad(next) || RoadMeetsNeighbour(from, dir)) return false;
		if (!AddTownRoadBits(t, from, DiagDirToRoadBits(dir), rt, false) || !AddTownRoadBits(t, next, back, rt, false)) return false;
		AddTownRoadBits(t, from, DiagDirToRoadBits(dir), rt, true);
		AddTownRoadBits(t, next, back, rt, true);
		MakeMainRoadTile(from);
		MakeMainRoadTile(next);
		stair_to_run();
		return true;
	}
	if (!AddTownRoadBits(t, from, DiagDirToRoadBits(dir), rt, false)) return false;
	if (HasTileWaterGround(next)) return false;
	/* The new end is a half tile, so it points at nothing until the road goes on, straight or round a corner. */
	if (Command<Commands::BuildRoad>::Do(TownRoadFlags(t, next), next, back, rt, {}, t->index, BuildRoadFlags::None).Failed()) return false;
	AddTownRoadBits(t, from, DiagDirToRoadBits(dir), rt, true);
	MakeMainRoadTile(from);
	const bool grown = GrowTownWithBridge(t, next, dir, rt) || GrowTownWithTunnel(t, next, dir, rt) || GrowTownWithRoad(t, next, back, rt);
	if (grown) stair_to_run();
	return grown;
}

/**
 * Checks whether at least one surrounding road allows to build a house here.
 *
 * @param t The tile where the house will be built.
 * @return true if at least one surrounding roadtype allows building houses here.
 */
static inline bool RoadTypesAllowHouseHere(TileIndex t)
{
	static const TileIndexDiffC tiles[] = { {-1, -1}, {-1, 0}, {-1, 1}, {0, -1}, {0, 1}, {1, -1}, {1, 0}, {1, 1} };
	bool allow = false;

	for (const auto &ptr : tiles) {
		TileIndex cur_tile = t + ToTileIndexDiff(ptr);
		if (!IsValidTile(cur_tile)) continue;

		if (!(IsTileType(cur_tile, TileType::Road) || IsAnyRoadStopTile(cur_tile))) continue;
		allow = true;

		RoadType road_rt = GetRoadTypeRoad(cur_tile);
		if (road_rt != INVALID_ROADTYPE && !GetRoadTypeInfo(road_rt)->flags.Test(RoadTypeFlag::NoHouses)) return true;
	}

	/* If no road was found surrounding the tile we can allow building the house since there is
	 * nothing which forbids it, if a road was found but the execution reached this point, then
	 * all the found roads don't allow houses to be built */
	return !allow;
}

/** Test if town can grow road onto a specific tile.
 * @param tile Tile to build upon.
 * @return true iff the tile's road type don't prevent extending the road.
 */
static bool TownCanGrowRoad(TileIndex tile)
{
	if (!MayTownModifyRoad(tile)) return false;
	if (!IsTileType(tile, TileType::Road)) return true;

	/* Allow extending on roadtypes which can be built by town, or if the road type matches the type the town will build.
	 * If allow_town_road_branch_non_build is enabled and the road type allows houses, then allow extending. */
	RoadType rt = GetRoadTypeRoad(tile);
	if (rt == INVALID_ROADTYPE) return true;
	if (GetRoadTypeInfo(rt)->flags.Test(RoadTypeFlag::TownBuild)) return true;
	if (_settings_game.economy.allow_town_road_branch_non_build && !GetRoadTypeInfo(rt)->flags.Test(RoadTypeFlag::NoHouses)) return true;
	return IsTownRoadType(rt);
}

/**
 * Check if the town is allowed to build roads.
 * @param modes The configuration of the town growth.
 * @return true If the town is allowed to build roads.
 */
static inline bool TownAllowedToBuildRoads(TownExpandModes modes)
{
	return modes.Test(TownExpandMode::Roads);
}

/** The possible states of town growth. */
enum class TownGrowthResult {
	Succeed, ///< The town has grown.
	SearchStopped, ///< There is a reason not to try growing the town now.
	Continue, ///< The town hasn't grown yet, but try again.
	StreetEnd, ///< The street cannot go on past its end, so the search turns back.
};

/**
 * Grows the given town.
 * There are at the moment 3 possible way's for
 * the town expansion:
 *  @li Generate a random tile and check if there is a road allowed
 *  @li TownLayout::Original
 *  @li TownLayout::BetterRoads
 *  @li Check if the town geometry allows a road and which one
 *  @li TownLayout::Grid2x2
 *  @li TownLayout::Grid3x3
 *  @li Forbid roads, only build houses
 *
 * @param tile_ptr The current tile
 * @param cur_rb The current tiles RoadBits
 * @param target_dir The target road dir
 * @param t1 The current town
 * @param modes The parts of the town that are being grown.
 * @return Result so far.
 */
static TownGrowthResult GrowTownInTile(TileIndex *tile_ptr, RoadBits cur_rb, DiagDirection target_dir, Town *t1, TownExpandModes modes)
{
	RoadBits rcmd{}; // RoadBits for the road construction command
	TileIndex tile = *tile_ptr; // The main tile on which we base our growth
	bool bare_street = false; // A street tile with no plot beside it, laid only to join a road
	DiagDirection street_dir = DiagDirection::Invalid; // Direction a street extended from its end goes on in
	TileIndex branch_tile = INVALID_TILE; // First tile of a side street, laid with its junction

	assert(tile < Map::Size());

	if (cur_rb.None()) {
		/* Tile has no road.
		 * Returns TownGrowthResult::SearchStopped to say this is the last iteration, or StreetEnd to turn back. */

		if (!TownAllowedToBuildRoads(modes)) return TownGrowthResult::SearchStopped;
		if (!t1->GetAllowBuildLevelCrossings() && IsTileType(tile, TileType::Railway)) return TownGrowthResult::SearchStopped;
		if (!MayTownModifyRoad(tile) || InTownRoadKeepOut(tile)) return TownGrowthResult::StreetEnd;

		/* Remove hills etc */
		if (!_settings_game.construction.build_on_slopes || Chance16(1, 6)) LevelTownLand(tile);

		/* Is a road allowed here? */
		switch (t1->layout) {
			default: NOT_REACHED();

			case TownLayout::Grid3x3:
			case TownLayout::Grid2x2: {
				rcmd = GetTownRoadGridElement(t1, tile, target_dir);
				if (rcmd.None()) return TownGrowthResult::SearchStopped;
				/* Cross streets thin out like side streets, while the grid line itself carries on. */
				const RoadBits line = AxisToRoadBits(DiagDirToAxis(target_dir));
				if (rcmd.Any(line) && !Chance16(TownStreetChance(t1, tile), PLOT_CHANCE_MAX)) rcmd &= line;
				/* No piece points at a main road that would refuse the junction, so no stub is left beside it. */
				for (DiagDirection dir : EnumRange(DiagDirection::End)) {
					if (rcmd.Any(DiagDirToRoadBits(dir)) && !StreetMayEnter(TileAddByDiagDir(tile, dir), dir)) rcmd &= ~DiagDirToRoadBits(dir);
				}
				if (rcmd.None()) return TownGrowthResult::SearchStopped;
				break;
			}

			case TownLayout::BetterRoads:
			case TownLayout::Original: {
				const TileIndex street_end = TileAddByDiagDir(tile, ReverseDiagDir(target_dir));
				const DiagDirection street_on = target_dir;
				/* A diagonal run goes on along its line, but for the street turn chance, where it bends into a grid street. */
				const Track run_piece = RunGoesOnPiece(street_end, street_on);
				if (IsValidTrack(run_piece) && !Chance16(1, 4) && IsRoadAllowedHere(t1, tile, street_on, run_piece)) {
					const DiagDirection run_on = PieceFarEdge(run_piece, ReverseDiagDir(street_on));
					const TileIndex run_next = TileAddByDiagDir(tile, run_on);
					/* The piece points on into its next tile, so that tile must take the run or meet it, or the run dead-ends. */
					const bool next_meets = GetAnyRoadBits(run_next, RoadTramType::Road, true).Any(DiagDirToRoadBits(ReverseDiagDir(run_on)));
					const bool next_free = !IsTownHouseInWay(t1, run_next) && IsRoadAllowedHere(t1, run_next, run_on, TrackToOppositeTrack(run_piece));
					if ((next_meets || next_free) && StreetMayEnter(run_next, run_on)) {
						if (!HasPlotBeside(t1, tile, RoadHalfPiecesToRoadBits(TrackToTrackBits(run_piece)))) {
							return TryJoinStreet(t1, street_end, street_on) ? TownGrowthResult::Succeed : TownGrowthResult::StreetEnd;
						}
						if (GrowTownWithPiece(t1, tile, run_piece, GetRoadTypeRoad(street_end))) {
							Debug(map, 2, "Town growth: run on at {},{}", TileX(tile), TileY(tile));
							return TownGrowthResult::Succeed;
						}
					}
				}
				if (!IsRoadAllowedHere(t1, tile, target_dir)) {
					return TryJoinStreet(t1, street_end, street_on) ? TownGrowthResult::Succeed : TownGrowthResult::StreetEnd;
				}
				street_dir = street_on;

				DiagDirection source_dir = ReverseDiagDir(target_dir);

				if (Chance16(1, 4)) {
					/* Randomize a new target dir */
					do target_dir = RandomRange(DiagDirection::End); while (target_dir == source_dir);
				}

				const auto blocked = [&](DiagDirection dir) {
					return IsTownHouseInWay(t1, TileAddByDiagDir(tile, dir)) || !IsRoadAllowedHere(t1, TileAddByDiagDir(tile, dir), dir);
				};
				/* Turning back two tiles after a turn would make a stair of two-tile treads, so the street goes on straight. */
				const TileIndex tread_start = TileAddByDiagDir(street_end, ReverseDiagDir(street_on));
				const bool straight_end = IsNormalRoadTile(street_end) && !HasRoadHalfPieces(street_end) && GetRoadBits(street_end, RoadTramType::Road) == AxisToRoadBits(DiagDirToAxis(street_on));
				if (target_dir != street_on && straight_end && IsPlainTownCorner(t1, tread_start, ReverseDiagDir(target_dir), street_on) && !blocked(street_on)) target_dir = street_on;
				bool street_blocked = blocked(target_dir);
				/* A blocked curve goes straight on instead, since a stop there killed most walks at a few street ends near the centre. */
				if (street_blocked && target_dir != street_on) {
					target_dir = street_on;
					street_blocked = blocked(target_dir);
				}
				if (street_blocked) {
					/* A street ends in a close only where water, a slope, a railway or the map's edge stops it, with a house beside.
					 * Elsewhere it goes on into a road there, or joins one nearby. */
					const TileIndex beyond = TileAddByDiagDir(tile, target_dir);
					const bool house_beside = IsTileType(TileAddByDiagDir(tile, ChangeDiagDir(target_dir, DiagDirDiff::Right90)), TileType::House) ||
							IsTileType(TileAddByDiagDir(tile, ChangeDiagDir(target_dir, DiagDirDiff::Left90)), TileType::House);
					const bool close = house_beside && StreetStopsAt(beyond, target_dir);
					if (!close && GetTownRoadBits(beyond).None()) {
						return TryJoinStreet(t1, street_end, street_on) ? TownGrowthResult::Succeed : TownGrowthResult::StreetEnd;
					}
				}

				/* A curve a main road refuses goes straight on too, as a blocked one does. */
				if (!StreetMayEnter(TileAddByDiagDir(tile, target_dir), target_dir) && target_dir != street_on && !blocked(street_on)) target_dir = street_on;
				if (!StreetMayEnter(TileAddByDiagDir(tile, target_dir), target_dir)) {
					return TryJoinStreet(t1, street_end, street_on) ? TownGrowthResult::Succeed : TownGrowthResult::StreetEnd;
				}

				/* Turning back right after a turn makes a one-tile stair: its corners become a diagonal run instead. */
				if (target_dir != street_on && IsPlainTownCorner(t1, street_end, ReverseDiagDir(target_dir), street_on)) {
					const Track stair_piece = PieceMeetingEdges(source_dir, target_dir);
					if (IsRoadAllowedHere(t1, tile, target_dir, stair_piece) && HasPlotBeside(t1, tile, RoadHalfPiecesToRoadBits(TrackToTrackBits(stair_piece))) &&
							LayStairAsRun(t1, tile, street_end, street_on, target_dir)) {
						return TownGrowthResult::Succeed;
					}
				}

				/* A turn back near a main road's corner is a main road stair, so the street goes on straight or ends. */
				if (target_dir != street_on && StreetMakesMainStair(tile, DiagDirToRoadBits(target_dir) | DiagDirToRoadBits(source_dir))) {
					if (blocked(street_on) || !StreetMayEnter(TileAddByDiagDir(tile, street_on), street_on)) {
						return TryJoinStreet(t1, street_end, street_on) ? TownGrowthResult::Succeed : TownGrowthResult::StreetEnd;
					}
					target_dir = street_on;
				}

				rcmd = DiagDirToRoadBits(target_dir) | DiagDirToRoadBits(source_dir);
				break;
			}
		}

		/* A street goes on only past a plot the town builds now, so no stub is laid bare. Grid towns keep their grid. */
		bare_street = street_dir != DiagDirection::Invalid && !HasPlotBeside(t1, tile, rcmd);

		const uint8_t max_road_slope = t1->GetBuildMaxRoadSlope();
		if (max_road_slope > 0 && ((rcmd == ROAD_X) || (rcmd == ROAD_Y))) {
			/* Limit consecutive sloped road tiles */

			auto get_road_slope = [rcmd](TileIndex t) -> Slope {
				Slope slope = GetTileSlope(t);
				extern Foundation GetRoadFoundation(Slope tileh, RoadBits bits);
				ApplyFoundationToSlope(GetRoadFoundation(slope, rcmd), slope);
				return slope;
			};

			const Slope slope = get_road_slope(tile);
			if (slope != SLOPE_FLAT) {
				const int delta = TileOffsByDiagDir(ReverseDiagDir(target_dir));
				bool ok = false;
				TileIndex t = tile;
				for (uint i = 0; i < max_road_slope; i++) {
					t += delta;
					if (!IsValidTile(t) || !IsNormalRoadTile(t) || GetRoadBits(t, RoadTramType::Road) != rcmd || get_road_slope(t) != slope) {
						ok = true;
						break;
					}
				}
				if (!ok) {
					/* All tested tiles had the same incline, disallow road */
					return TownGrowthResult::SearchStopped;;
				}
			}
		}

	} else if (target_dir < DiagDirection::End && !cur_rb.Any(DiagDirToRoadBits(ReverseDiagDir(target_dir)))) {
		if (!TownCanGrowRoad(tile)) return TownGrowthResult::Continue;

		if (!TownAllowedToBuildRoads(modes)) return TownGrowthResult::SearchStopped;

		/* A street reaching a piece's side joins a lone run piece by the stub, and no junction tile or pair at all. */
		if (IsRoadHalfPieceTile(tile)) {
			if (IsRoadHalfPiecePairTile(tile) || IsRoadHalfPieceJunctionTile(tile)) return TownGrowthResult::Continue;
			const Track stub = RunStubAt(tile, ReverseDiagDir(target_dir));
			if (IsValidTrack(stub) && GrowTownWithPiece(t1, tile, stub, GetRoadTypeRoad(tile))) return TownGrowthResult::Succeed;
		}

		/* Continue building on a partial road.
		 * Should be always OK, so we only generate
		 * the fitting RoadBits */
		switch (t1->layout) {
			default: NOT_REACHED();

			case TownLayout::Grid3x3:
			case TownLayout::Grid2x2:
				rcmd = GetTownRoadGridElement(t1, tile, target_dir);
				break;

			case TownLayout::BetterRoads:
			case TownLayout::Original:
				rcmd = DiagDirToRoadBits(ReverseDiagDir(target_dir));
				break;
		}
	} else {
		bool allow_house = true; // Value which decides if we want to construct a house

		/* Reached a tunnel/bridge? Then continue at the other side of it, unless
		 * it is the starting tile. Half the time, we stay on this side then.
		 * For custom bridge heads decide whether or not to cross depending on the available
		 * head road bits. */
		if (IsTileType(tile, TileType::TunnelBridge)) {
			if (IsRoadCustomBridgeHeadTile(tile)) {
				if (target_dir != DiagDirection::End) {
					/* don't go back to the source direction */
					cur_rb &= ~DiagDirToRoadBits(ReverseDiagDir(target_dir));
				}

				/* randomly pick a usable head road bit */
				do {
					if (cur_rb == ROAD_NONE) return TownGrowthResult::Continue;
					RoadBits target_bits;
					do {
						target_dir = RandomRange(DiagDirection::End);
						target_bits = DiagDirToRoadBits(target_dir);
					} while (!cur_rb.Any(target_bits));
					cur_rb &= ~target_bits;
				} while (!(target_dir == GetTunnelBridgeDirection(tile) || CanFollowRoad(t1, tile, target_dir, modes)));
				if (target_dir == GetTunnelBridgeDirection(tile)) {
					/* cross the bridge */
					*tile_ptr = GetOtherTunnelBridgeEnd(tile);
				}
			} else if (GetTunnelBridgeTransportType(tile) == TransportType::Road && (target_dir != DiagDirection::End || Chance16(1, 2))) {
				*tile_ptr = GetOtherTunnelBridgeEnd(tile);
			}
			return TownGrowthResult::Continue;
		}

		/* Possibly extend the road in a direction.
		 * Randomize a direction and if it has a road, bail out. */
		target_dir = RandomRange(DiagDirection::End);
		RoadBits target_rb = DiagDirToRoadBits(target_dir);
		TileIndex house_tile; // position of a possible house

		if (cur_rb.Any(target_rb)) {
			/* If it's a road turn possibly build a house in a corner.
			 * Use intersection with straight road as an indicator
			 * that we randomised corner house position.
			 * A turn (and we check for that later) always has only
			 * one common bit with a straight road so it has the same
			 * chance to be chosen as the house on the side of a road.
			 */
			if ((cur_rb & ROAD_X) != target_rb) return TownGrowthResult::Continue;

			/* Check whether it is a turn and if so determine
			 * position of the corner tile */
			switch (cur_rb.base()) {
				case ROAD_N.base():
					house_tile = TileAddByDir(tile, Direction::S);
					break;
				case ROAD_S.base():
					house_tile = TileAddByDir(tile, Direction::N);
					break;
				case ROAD_E.base():
					house_tile = TileAddByDir(tile, Direction::W);
					break;
				case ROAD_W.base():
					house_tile = TileAddByDir(tile, Direction::E);
					break;
				default:
					return TownGrowthResult::Continue; // not a turn
			}
			target_dir = DiagDirection::End;
		} else {
			house_tile = TileAddByDiagDir(tile, target_dir);
		}

		/* Don't walk into water. */
		if (HasTileWaterGround(house_tile)) return TownGrowthResult::Continue;

		if (!IsValidTile(house_tile)) return TownGrowthResult::Continue;

		TownGrowthResult result = TownGrowthResult::Continue;

		if (target_dir != DiagDirection::End && TownAllowedToBuildRoads(modes)) {
			switch (t1->layout) {
				default: NOT_REACHED();

				case TownLayout::Grid3x3: // Use 2x2 grid afterwards!
					if (GrowTownWithExtraHouse(t1, TileAddByDiagDir(house_tile, target_dir), modes)) {
						result = TownGrowthResult::Succeed;
					}
					[[fallthrough]];

				case TownLayout::Grid2x2:
					rcmd = GetTownRoadGridElement(t1, tile, target_dir);
					allow_house = !rcmd.Any(target_rb);
					if (!allow_house && !Chance16(TownStreetChance(t1, house_tile), PLOT_CHANCE_MAX)) return result;
					break;

				case TownLayout::BetterRoads: // Use original afterwards!
					if (GrowTownWithExtraHouse(t1, TileAddByDiagDir(house_tile, target_dir), modes)) {
						result = TownGrowthResult::Succeed;
					}
					[[fallthrough]];

				case TownLayout::Original:
					/* Branch a side street 40% of the time, less where the town thins out, else allow a house.
					 * Always a house if no road is allowed or the side street would pass no plot. */
					rcmd = target_rb;
					allow_house = (!IsRoadAllowedHere(t1, house_tile, target_dir) || !Chance16(4 * TownStreetChance(t1, house_tile), 10 * PLOT_CHANCE_MAX) ||
							!HasPlotBeside(t1, house_tile, AxisToRoadBits(DiagDirToAxis(target_dir))) || !IsStreetJoinLand(t1, house_tile) ||
							IsTownHouseInWay(t1, TileAddByDiagDir(house_tile, target_dir)) || StreetStopsAt(TileAddByDiagDir(house_tile, target_dir), target_dir) ||
							!StreetMayEnter(TileAddByDiagDir(house_tile, target_dir), target_dir) ||
							(IsRoadHalfPieceTile(tile) && (IsRoadHalfPiecePairTile(tile) || IsRoadHalfPieceJunctionTile(tile))));
					if (!allow_house) branch_tile = house_tile;
					break;
			}
		}

		/* A main road near another junction takes no branch, so the step builds a house instead. */
		if (!allow_house && !MainRoadTakesTownStreet(tile, target_rb)) {
			allow_house = true;
			branch_tile = INVALID_TILE;
		}
		allow_house &= RoadTypesAllowHouseHere(house_tile);

		if (allow_house) {
			/* Build a house, but not if there already is a house there. */
			if (!IsTileType(house_tile, TileType::House)) {
				if (!IsStreetEnd(tile) && IsTownGardenPlot(t1, house_tile)) return result;

				/* Level the land if possible */
				if (InTownKeepOut(house_tile)) return result;
				/* A lone tile levelled inside a pitch, works, hall or promenade box can leave its corners apart, so the box never takes its house again. */
				const TownZoneKind zone_kind = TownZoneAt(house_tile);
				const bool multi_tile_zone = zone_kind == TownZoneKind::Pitch || zone_kind == TownZoneKind::Works || zone_kind == TownZoneKind::Warehouse || zone_kind == TownZoneKind::Promenade;
				if (Chance16(1, 6) && !multi_tile_zone) LevelTownLand(house_tile);

				/* And build a house.
				 * Set result to -1 if we managed to build it. */
				if (TryBuildTownHouse(t1, house_tile, modes)) {
					result = TownGrowthResult::Succeed;
				}
			}
			return result;
		}

		if (!TownCanGrowRoad(tile)) return result;
	}

	/* Return if a water tile */
	if (HasTileWaterGround(tile)) return TownGrowthResult::SearchStopped;

	/* Make the roads look nicer */
	rcmd = CleanUpRoadBits(tile, rcmd);
	if (rcmd.None()) return TownGrowthResult::SearchStopped;

	/* Only use the target direction for bridges and tunnels to ensure they're connected.
	 * The target_dir is as computed previously according to town layout, so
	 * it will match it perfectly. */
	const RoadType continued_rt = GetTownGrowthRoadType(TileAddByDiagDir(tile, ReverseDiagDir(target_dir)), target_dir);
	if (GrowTownWithBridge(t1, tile, target_dir, continued_rt)) {
		return TownGrowthResult::Succeed;
	}
	if (GrowTownWithTunnel(t1, tile, target_dir, continued_rt)) {
		return TownGrowthResult::Succeed;
	}

	if (bare_street) {
		const TileIndex street_end = TileAddByDiagDir(tile, ReverseDiagDir(street_dir));
		return TryJoinStreet(t1, street_end, street_dir) ? TownGrowthResult::Succeed : TownGrowthResult::StreetEnd;
	}

	if (branch_tile != INVALID_TILE) {
		/* The side street's first tile comes with its junction, so no stub is left on the street if the tile gets built on. */
		const RoadBits branch_bits = AxisToRoadBits(DiagDirToAxis(target_dir));
		const RoadType branch_rt = GetTownGrowthRoadType(tile, target_dir);
		if (!AddTownRoadBits(t1, branch_tile, branch_bits, branch_rt, false) || !JoinRunSides(t1, branch_tile, branch_bits, false)) return TownGrowthResult::SearchStopped;
		/* Off a diagonal run the street leaves by the 90 degree stub, else by a 45 degree junction as stock. */
		const Track stub = RunStubAt(tile, target_dir);
		const bool stub_laid = IsValidTrack(stub) && GrowTownWithPiece(t1, tile, stub, GetRoadTypeRoad(tile));
		if (!stub_laid && !GrowTownWithRoad(t1, tile, rcmd, branch_rt)) return TownGrowthResult::SearchStopped;
		if (stub_laid) Debug(map, 2, "Town growth: stub at {},{}", TileX(tile), TileY(tile));
		if (!stub_laid && HasRoadHalfPieces(tile)) Debug(map, 2, "Town growth: 45 degree side street at {},{}, stub {}", TileX(tile), TileY(tile), IsValidTrack(stub) ? "refused" : "not fitting");
		if (GrowTownWithRoad(t1, branch_tile, branch_bits, branch_rt)) JoinRunSides(t1, branch_tile, branch_bits, true);
		return TownGrowthResult::Succeed;
	}

	if (!JoinRunSides(t1, tile, rcmd, false) || !GrowTownWithRoad(t1, tile, rcmd, continued_rt)) return TownGrowthResult::SearchStopped;
	JoinRunSides(t1, tile, rcmd, true);
	return TownGrowthResult::Succeed;
}

/**
 * Checks whether a road can be followed or is a dead end, that can not be extended to the next tile.
 * This only checks trivial but often cases.
 * @param t The town growing.
 * @param tile Start tile for road.
 * @param dir Direction for road to follow or build.
 * @param modes The parts of the town that are being grown.
 * @return true If road is or can be connected in the specified direction.
 */
static bool CanFollowRoad(const Town *t, TileIndex tile, DiagDirection dir, TownExpandModes modes)
{
	TileIndex target_tile = tile + TileOffsByDiagDir(dir);
	if (!IsValidTile(target_tile)) return false;
	if (HasTileWaterGround(target_tile)) return false;

	RoadBits target_rb = GetTownRoadExits(target_tile, dir);
	if (TownAllowedToBuildRoads(modes) && TownCanGrowRoad(target_tile)) {
		/* Check whether a road connection exists or can be build. */
		switch (GetTileType(target_tile)) {
			case TileType::Road:
				return target_rb.Any();

			case TileType::Station:
				return IsDriveThroughStopTile(target_tile) && DiagDirToAxis(dir) == GetDriveThroughStopAxis(target_tile);

			case TileType::TunnelBridge:
				return GetTunnelBridgeTransportType(target_tile) == TransportType::Road;

			case TileType::House:
				return IsTownBackyardLand(t, target_tile);

			case TileType::Industry:
			case TileType::Object:
				return false;

			default:
				/* Checked for void and water earlier */
				return true;
		}
	} else {
		/* Check whether a road connection already exists,
		 * and it leads somewhere else. */
		RoadBits back_rb = DiagDirToRoadBits(ReverseDiagDir(dir));
		return target_rb.Any(back_rb) && target_rb.Any(~back_rb);
	}
}

/**
 * Try to grow a town at a given road tile.
 * @param t The town to grow.
 * @param tile The road tile to try growing from.
 * @param modes The parts of the town that are being grown.
 * @return true if we successfully expanded the town.
 */
static bool GrowTownAtRoad(Town *t, TileIndex tile, TownExpandModes modes, uint houses)
{
	/* Special case.
	 * @see GrowTownInTile Check the else if
	 */
	DiagDirection target_dir = DiagDirection::End; // The direction in which we want to extend the town

	assert(tile < Map::Size());

	/* Number of times to search.
	 * Better roads, 2X2 and 3X3 grid grow quite fast so we give
	 * them a little handicap. The search passes gardens, so it gets twice the steps. */
	int iterations;
	switch (t->layout) {
		case TownLayout::BetterRoads:
			iterations = 10 + houses * 4 / 9;
			break;

		case TownLayout::Grid3x3:
		case TownLayout::Grid2x2:
			iterations = 10 + houses * 2 / 9;
			break;

		default:
			iterations = 10 + houses * 8 / 9;
			break;
	}

	do {
		RoadBits cur_rb = GetTownRoadExits(tile, target_dir); // The RoadBits of the current tile

		TileIndex orig_tile = tile;

		/* Try to grow the town from this point */
		const TownGrowthResult result = GrowTownInTile(&tile, cur_rb, target_dir, t, modes);
		if (result == TownGrowthResult::Succeed) return true;
		if (result == TownGrowthResult::SearchStopped) iterations = 0;

		/* A walk that stopped at every street end it could not extend ended mostly at the same few ends near the centre
		 * in a hemmed town. It turns back there and at a dead end instead. */
		if (result == TownGrowthResult::StreetEnd) {
			if (!IsValidDiagDirection(target_dir)) return false;
			tile = TileAddByDiagDir(tile, ReverseDiagDir(target_dir));
			/* Off a tunnel or bridge end the walk only steps out to the same street end again. */
			if (IsTileType(tile, TileType::TunnelBridge)) return false;
			target_dir = ReverseDiagDir(target_dir);
			cur_rb = GetTownRoadExits(tile, target_dir);
		}
		if (orig_tile == tile || result == TownGrowthResult::StreetEnd) {
			/* Exclude the source position from the bitmask, except at a dead end, where the walk came in and goes back. */
			if (IsValidDiagDirection(target_dir)) {
				const RoadBits source_rb = DiagDirToRoadBits(ReverseDiagDir(target_dir));
				if (cur_rb != source_rb || result == TownGrowthResult::StreetEnd) cur_rb.Reset(source_rb);
			}
		} else {
			/* Crossed bridge/tunnel, no need to mask bits */
			cur_rb = GetTownRoadBits(tile);
		}
		if (cur_rb.None()) return false;

		const bool custom_bridge_head = IsRoadCustomBridgeHeadTile(tile);
		if (IsTileType(tile, TileType::TunnelBridge) && !custom_bridge_head) {
			/* Only build in the direction away from the tunnel or bridge. */
			target_dir = ReverseDiagDir(GetTunnelBridgeDirection(tile));
		} else {
			if (custom_bridge_head) {
				/* Do not build into the bridge */
				cur_rb &= ~DiagDirToRoadBits(GetTunnelBridgeDirection(tile));
			}
			/* Select a random bit from the blockmask, walk a step
			 * and continue the search from there. */
			do {
				if (cur_rb.None()) return false;
				RoadBits target_bits;
				do {
					target_dir = RandomRange(DiagDirection::End);
					target_bits = DiagDirToRoadBits(target_dir);
				} while (!cur_rb.Any(target_bits));
				cur_rb.Reset(target_bits);
			} while (!CanFollowRoad(t, tile, target_dir, modes));
		}
		tile = TileAddByDiagDir(tile, target_dir);

		if (IsTileType(tile, TileType::Road) && !IsRoadDepot(tile) && HasTileRoadType(tile, RoadTramType::Road)) {
			/* Don't allow building over roads of other cities. The walk turns back as at a street end, since stopping there
			 * ended most walks of a city grown up to its neighbours. */
			if (IsRoadOwner(tile, RoadTramType::Road, OWNER_TOWN) && Town::GetByTile(tile) != t) {
				tile = TileAddByDiagDir(tile, ReverseDiagDir(target_dir));
				target_dir = ReverseDiagDir(target_dir);
				continue;
			} else if (IsRoadOwner(tile, RoadTramType::Road, OWNER_NONE) && _game_mode == GameMode::Editor) {
				/* If we are in the SE, and this road-piece has no town owner yet, it just found an
				 * owner :) (happy happy happy road now) */
				SetRoadOwner(tile, RoadTramType::Road, OWNER_TOWN);
				SetTownIndex(tile, t->index);
			}
		}

		/* Max number of times is checked. */
	} while (--iterations >= 0);

	return false;
}

/**
 * Generate a random road block.
 * The probability of a straight road
 * is somewhat higher than a curved.
 *
 * @return A RoadBits value with 2 bits set
 */
static RoadBits GenRandomRoadBits()
{
	uint32_t r = Random();
	uint a = GB(r, 0, 2);
	uint b = GB(r, 8, 2);
	if (a == b) b ^= 2;
	return static_cast<RoadBits>((RoadBits{RoadBit::NW}.base() << a) + (RoadBits{RoadBit::NW}.base() << b));
}

/** Whether the town's growth may start on this road. It never builds off another town's roads. */
bool IsTownGrowthRoad(const Town *t, TileIndex tile)
{
	if (GetTownRoadBits(tile).None()) return false;
	return !IsRoadOwner(tile, RoadTramType::Road, OWNER_TOWN) || ClosestTownFromTile(tile, UINT_MAX) == t;
}

/**
 * Grow the town from its centre or from a satellite.
 * @param t The town to grow.
 * @param centre Where the search for a road starts: the town's centre, a satellite's, or a boxed town's open street end.
 * @param houses Houses around the town's centre, which set how far the search walks.
 * @param modes The parts of the town that are being grown.
 * @return true if the town grew with a road or house.
 */
bool GrowTownFrom(Town *t, TileIndex centre, uint houses, TownExpandModes modes)
{
	static const TileIndexDiffC _town_coord_mod[] = {
		{-1,  0},
		{ 1,  1},
		{ 1, -1},
		{-1, -1},
		{-1,  0},
		{ 0,  2},
		{ 2,  0},
		{ 0, -2},
		{-1, -1},
		{-2,  2},
		{ 2,  2},
		{ 2, -2},
		{ 0,  0}
	};

	TileIndex tile = centre; // The tile we are working with ATM

	/* Find a road that we can base the construction on. */
	for (const auto &ptr : _town_coord_mod) {
		if (IsTownGrowthRoad(t, tile)) {
			if (GrowTownAtRoad(t, tile, modes, houses)) return true;
			if (_town_garden_fill != GardenFill::Draw || !Chance16(1, GARDEN_FILL_ODDS)) return false;
			AutoRestoreBackup fill_gardens(_town_garden_fill, GardenFill::Open);
			return GrowTownAtRoad(t, tile, modes, houses);
		}
		tile = TileAdd(tile, ToTileIndexDiff(ptr));
	}

	/* No road available, try to build a random road block by
	 * clearing some land and then building a road there. */
	if (TownAllowedToBuildRoads(modes)) {
		tile = centre;
		for (const auto &ptr : _town_coord_mod) {
			/* Only work with plain land that not already has a house */
			if (!IsTileType(tile, TileType::House) && IsTileFlat(tile)) {
				if (Command<Commands::LandscapeClear>::Do({DoCommandFlag::Auto, DoCommandFlag::NoWater, DoCommandFlag::Town}, tile).Succeeded()) {
					RoadType rt = GetTownStreetRoadType();
					Command<Commands::BuildRoad>::Do({DoCommandFlag::Execute, DoCommandFlag::Auto}, tile, GenRandomRoadBits(), rt, {}, t->index, BuildRoadFlags::None);
					return true;
				}
			}
			tile = TileAdd(tile, ToTileIndexDiff(ptr));
		}
	}

	return false;
}

/**
 * One growth step of @p city grows its best sleeper town from that town's centre instead, a home started there filled by city workers once built.
 * @param city The town whose growth step this is.
 * @param[out] sent Set when the sleeper started a building, which waits the full growth time. A road alone waits half, as at home.
 * @return true if the sleeper grew with a road or house.
 */
static bool GrowTownInSleeper(Town *city, bool *sent)
{
	Town *sleeper = PickSleeperTown(city);
	if (sleeper == nullptr) return false;
	TownExpandModes modes{TownExpandMode::Buildings};
	if (sleeper->GetAllowBuildRoads()) modes.Set(TownExpandMode::Roads);
	const uint houses = sleeper->cache.num_houses;
	const PeepSleeperStep step(city->index);
	const bool grew = GrowTownFrom(sleeper, sleeper->xy, houses, modes);
	*sent = sleeper->cache.num_houses != houses;
	if (step.NotedHome()) OnPeepSleeperGrew(city, sleeper);
	return grew;
}

/** Tiles a town looks out from its centre for a house to cut a street through. */
static constexpr int BOXED_CUT_REACH = 24;
/** Open land tiles straight on past the house that make a cut worth it. */
static constexpr uint BOXED_CUT_LAND = 3;
/** Streets world generation cuts in a planned town at most, which bounds the steps a town with no land left spends. */
static constexpr uint BOXED_CUTS_MAX = 4;
/** Home misses of a boxed town in play at which it cuts a street, a further #SLEEPER_NO_PLOT_MISSES in a row with its gardens open. */
static constexpr uint BOXED_CUT_MISSES = 2 * SLEEPER_NO_PLOT_MISSES;

/** A one tile house of a town beside its own road, which a street from that road can cut through. */
struct BoxedCut {
	TileIndex road;    ///< The town road the street leaves.
	DiagDirection dir; ///< From the road toward the house.
	uint distance;     ///< Squared distance from the house to the town's centre.
};

/** Whether a house of @p t can go on @p tile, a plot beside the street a cut opens. */
static bool IsCutHousePlot(const Town *t, TileIndex tile)
{
	if (!IsValidTile(tile) || DistanceFromEdge(tile) == 0 || IsTileType(tile, TileType::House) || InTownKeepOut(tile)) return false;
	return CanBuildHouseHere(TileArea(tile, 1, 1), t->index, GetTileMaxZ(tile), {}).Succeeded();
}

/**
 * Cuts the street from @p road toward @p dir through the house there into the open land behind, both its tiles tested first.
 * @param t The town.
 * @param road The town road the street leaves.
 * @param dir From the road toward the house.
 * @param road_spacing Tiles the town keeps between parallel streets.
 * @return true if the street was cut.
 */
static bool TryCutBoxedStreet(Town *t, TileIndex road, DiagDirection dir, uint road_spacing)
{
	const TileIndex house = TileAddByDiagDir(road, dir);
	if (StreetStopsAt(TileAddByDiagDir(house, dir), dir) || IsNeighbourRoadTile(house, dir, road_spacing)) return false;
	if (!MainRoadTakesTownStreet(road, DiagDirToRoadBits(dir))) return false;
	TileIndex land = house;
	bool plot_beside = false;
	for (uint k = 0; k < BOXED_CUT_LAND; k++) {
		land = TileAddByDiagDir(land, dir);
		if (!IsStreetJoinLand(t, land) || IsTileType(land, TileType::House)) return false;
		const TileIndex left = TileAddByDiagDir(land, ChangeDiagDir(dir, DiagDirDiff::Left90));
		const TileIndex right = TileAddByDiagDir(land, ChangeDiagDir(dir, DiagDirDiff::Right90));
		plot_beside = plot_beside || IsCutHousePlot(t, left) || IsCutHousePlot(t, right);
	}
	/* A station ring or green strip beside the land takes no house, and the town would lose one for a street nobody lives on. */
	if (!plot_beside) return false;
	const RoadType rt = GetTownGrowthRoadType(road, dir);
	const RoadBits junction = DiagDirToRoadBits(dir);
	if (!AddTownRoadBits(t, road, junction, rt, false)) return false;
	/* Without Auto the road command clears the house itself, so a street it refuses costs the town no house. */
	const DoCommandFlags flags{DoCommandFlag::NoWater};
	const RoadBits street = AxisToRoadBits(DiagDirToAxis(dir));
	if (Command<Commands::BuildRoad>::Do(flags, house, street, rt, {}, t->index, BuildRoadFlags::None).Failed()) return false;
	/* The family goes to the town's containers, since the town clears its home for a street, not to renew it (DESIGN.md Moving house). */
	const PeepTownClearing clearing;
	if (Command<Commands::BuildRoad>::Do(DoCommandFlags{flags}.Set(DoCommandFlag::Execute), house, street, rt, {}, t->index, BuildRoadFlags::None).Failed()) return false;
	AddTownRoadBits(t, road, junction, rt, true);
	Debug(map, 2, "Town {}: street cut through a house at {},{}", t->index, TileX(house), TileY(house));
	return true;
}

/**
 * Cuts a side street through one of a town's own one tile houses into the open land behind it. Side streets thin out
 * past a core sized by the houses. When every street end of a village stops at the shore, houses fill each plot along its
 * streets and wall off the land behind before a side street turns inland. The house nearest the centre whose street the
 * town can lay, with a plot beside it, goes. Grid towns keep to their grid, so they cut nothing.
 * @param t The town, which grew nothing for many steps in a row.
 * @return true if a street was cut.
 */
bool CutBoxedTownStreet(Town *t)
{
	if (t->layout != TownLayout::Original && t->layout != TownLayout::BetterRoads) return false;
	const uint road_spacing = t->layout == TownLayout::Original ? 1 : 2;
	std::vector<BoxedCut> cuts;
	for (TileIndex road : TileArea(t->xy, 1, 1).Expand(BOXED_CUT_REACH)) {
		if (!IsNormalRoadTile(road) || IsRoadHalfPieceTile(road) || !IsRoadOwner(road, RoadTramType::Road, OWNER_TOWN) || GetTownIndex(road) != t->index) continue;
		for (DiagDirection dir : EnumRange(DiagDirection::End)) {
			const TileIndex house = TileAddByDiagDir(road, dir);
			if (!IsValidTile(house) || !IsTileType(house, TileType::House) || GetTownIndex(house) != t->index) continue;
			if (!HouseSpec::Get(GetHouseType(house))->building_flags.Test(BuildingFlag::Size1x1) || !CanDeleteHouse(house)) continue;
			if (TownZoneAt(house) != TownZoneKind::None || InTownRoadKeepOut(house) || GetTileSlope(house) != SLOPE_FLAT || IsPeepCorridorHouse(house)) continue;
			cuts.push_back({road, dir, DistanceSquare(house, t->xy)});
		}
	}
	/* Stable, so of two houses at the same distance the one scanned first goes, the same on every client. */
	std::ranges::stable_sort(cuts, {}, &BoxedCut::distance);
	for (const BoxedCut &cut : cuts) {
		if (TryCutBoxedStreet(t, cut.road, cut.dir, road_spacing)) return true;
	}
	return false;
}

/** The road tiles of @p t within #BOXED_CUT_REACH of its centre where its street can still go on into open land, as the street a cut laid can. */
static std::vector<TileIndex> FindOpenStreetEnds(const Town *t)
{
	std::vector<TileIndex> ends;
	for (TileIndex road : TileArea(t->xy, 1, 1).Expand(BOXED_CUT_REACH)) {
		if (!IsNormalRoadTile(road) || !HasTownOwnedRoad(road) || !IsTownGrowthRoad(t, road)) continue;
		for (DiagDirection dir : EnumRange(DiagDirection::End)) {
			if (!StreetGoesOnTo(road, dir)) continue;
			const TileIndex land = TileAddByDiagDir(road, dir);
			if (IsTileType(land, TileType::House) || !IsStreetJoinLand(t, land)) continue;
			ends.push_back(road);
			break;
		}
	}
	return ends;
}

/**
 * One try of a town's own growth step: 1 step in 8 from 5,000 residents goes to a sleeper town, and every home try once #SLEEPER_NO_PLOT_MISSES in a row
 * found no plot. A sleeper that builds nothing leaves the try at home, so a town with nowhere to send grows as before.
 * @param[out] sent Set when the try built in a sleeper town.
 * @return true if the town or its sleeper grew with a road or house.
 */
static bool GrowTownOwnStep(Town *t, TownExpandModes modes, bool *sent)
{
	/* Only a step's first try draws a sleeper, so the 1 in 8 counts steps, not the many tries a big town misses. */
	bool sleeper_tried = false;
	switch (DrawTownGrowthPlace(t, !t->growth_retry)) {
		case TownGrowthPlace::Satellite: return GrowTownSatellite(t, modes);
		case TownGrowthPlace::Sleeper:
			if (GrowTownInSleeper(t, sent)) return true;
			sleeper_tried = true;
			break;
		case TownGrowthPlace::Home: break;
	}
	/* A town that found no plot for a whole streak fills a garden with each try, where 1 in 32 left a walled village nearly still. A city sends to sleepers
	 * instead, and world generation fills towns its own way. */
	const bool boxed = t->home_misses >= SLEEPER_NO_PLOT_MISSES && t->cache.population < SLEEPER_STEP_RESIDENTS && !_generating_world;
	{
		AutoRestoreBackup own_plot(_town_garden_fill, GardenFill::Keep);
		if (GrowTownFrom(t, t->xy, t->cache.num_houses, modes)) {
			/* A house at a street end a garden fill laid finds a plot too, so a boxed town leaves the state only after two plots in a row. */
			t->home_misses = boxed ? SLEEPER_NO_PLOT_MISSES - 1 : 0;
			return true;
		}
	}
	/* A filled garden is no plot found, so it counts as a miss and a town with only gardens left still reaches the streak. */
	if (t->home_misses < UINT16_MAX) t->home_misses++;
	if (boxed || Chance16(1, GARDEN_FILL_ODDS)) {
		/* From the centre the walk mostly circled a walled village's ring and missed its way out. A random end rather than the nearest, so an end
		 * growth cannot extend never takes every try. */
		const std::vector<TileIndex> ends = boxed ? FindOpenStreetEnds(t) : std::vector<TileIndex>{};
		const TileIndex start = ends.empty() ? t->xy : ends[RandomRange(static_cast<uint32_t>(ends.size()))];
		AutoRestoreBackup fill_gardens(_town_garden_fill, GardenFill::Open);
		if (GrowTownFrom(t, start, t->cache.num_houses, modes)) {
			if (boxed) t->home_misses = SLEEPER_NO_PLOT_MISSES;
			return true;
		}
	}
	/* With no garden left in reach either, a street cut through a house opens land behind, as the fill's cut does. A failed cut waits a streak too, so
	 * its scan stays rare. */
	if (boxed && t->home_misses >= BOXED_CUT_MISSES) {
		t->home_misses = SLEEPER_NO_PLOT_MISSES;
		if (TownAllowedToBuildRoads(modes) && CutBoxedTownStreet(t)) return true;
	}
	if (t->home_misses < SLEEPER_NO_PLOT_MISSES || sleeper_tried) return false;
	OnPeepHomeStepFull();
	return GrowTownInSleeper(t, sent);
}

/**
 * Grows the town's streets and houses, now and then from one of its satellites. With @p sent, a try of the town's own growth step, which may build in a
 * sleeper town and then tells whether it went there.
 * @return true if the town or its sleeper grew with a road or house.
 */
static bool GrowTownStreets(Town *t, TownExpandModes modes, bool *sent)
{
	if (sent != nullptr) {
		const bool grew = GrowTownOwnStep(t, modes, sent);
		t->growth_retry = !grew;
		return grew;
	}
	if (DrawTownGrowthPlace(t, false) == TownGrowthPlace::Satellite) return GrowTownSatellite(t, modes);
	return GrowTownFrom(t, t->xy, t->cache.num_houses, modes);
}

/**
 * Grow the town: its main roads, then its streets and houses.
 * @param t The town to grow
 * @param modes The parts of the town that are being grown.
 * @param sent Set when the step built in a sleeper town instead. Only a town's own growth step passes it, so founding and funding grow at home.
 * @return true if the town grew with a road or house.
 */
static bool GrowTown(Town *t, TownExpandModes modes, bool *sent)
{
	/* Current "company" is a town */
	AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);

	if (TownAllowedToBuildRoads(modes)) GrowTownMainRoads(t);
	return GrowTownStreets(t, modes, sent);
}

/**
 * Update the cached town zone radii of a town, based on the number of houses.
 * @param t The town to update.
 */
void UpdateTownRadius(Town *t)
{
	static const std::array<std::array<uint32_t, NUM_HOUSE_ZONES>, 23> _town_squared_town_zone_radius_data = {{
		{  4,  0,  0,  0,  0}, // 0
		{ 16,  0,  0,  0,  0},
		{ 25,  0,  0,  0,  0},
		{ 36,  0,  0,  0,  0},
		{ 49,  0,  4,  0,  0},
		{ 64,  0,  4,  0,  0}, // 20
		{ 64,  0,  9,  0,  1},
		{ 64,  0,  9,  0,  4},
		{ 64,  0, 16,  0,  4},
		{ 81,  0, 16,  0,  4},
		{ 81,  0, 16,  0,  4}, // 40
		{ 81,  0, 25,  0,  9},
		{ 81, 36, 25,  0,  9},
		{ 81, 36, 25, 16,  9},
		{ 81, 49,  0, 25,  9},
		{ 81, 64,  0, 25,  9}, // 60
		{ 81, 64,  0, 36,  9},
		{ 81, 64,  0, 36, 16},
		{100, 81,  0, 49, 16},
		{100, 81,  0, 49, 25},
		{121, 81,  0, 49, 25}, // 80
		{121, 81,  0, 49, 25},
		{121, 81,  0, 49, 36}, // 88
	}};

	if (_settings_game.economy.town_zone_calc_mode) {
		int mass = t->cache.num_houses / 8;
		if (t->larger_town) {
			t->cache.squared_town_zone_radius[0] = mass * _settings_game.economy.city_zone_0_mult;
			t->cache.squared_town_zone_radius[1] = mass * _settings_game.economy.city_zone_1_mult;
			t->cache.squared_town_zone_radius[2] = mass * _settings_game.economy.city_zone_2_mult;
			t->cache.squared_town_zone_radius[3] = mass * _settings_game.economy.city_zone_3_mult;
			t->cache.squared_town_zone_radius[4] = mass * _settings_game.economy.city_zone_4_mult;
		} else {
			t->cache.squared_town_zone_radius[0] = mass * _settings_game.economy.town_zone_0_mult;
			t->cache.squared_town_zone_radius[1] = mass * _settings_game.economy.town_zone_1_mult;
			t->cache.squared_town_zone_radius[2] = mass * _settings_game.economy.town_zone_2_mult;
			t->cache.squared_town_zone_radius[3] = mass * _settings_game.economy.town_zone_3_mult;
			t->cache.squared_town_zone_radius[4] = mass * _settings_game.economy.town_zone_4_mult;
		}
		return;
	}

	t->cache.squared_town_zone_radius = {};

	uint16_t cb_result = GetTownZonesCallback(t);
	if (cb_result == 0) {
		t->cache.squared_town_zone_radius[0] = GetRegister(0x100);
		t->cache.squared_town_zone_radius[1] = GetRegister(0x101);
		t->cache.squared_town_zone_radius[2] = GetRegister(0x102);
		t->cache.squared_town_zone_radius[3] = GetRegister(0x103);
		t->cache.squared_town_zone_radius[4] = GetRegister(0x104);
		return;
	}

	if (t->cache.num_houses < std::size(_town_squared_town_zone_radius_data) * 4) {
		t->cache.squared_town_zone_radius = _town_squared_town_zone_radius_data[t->cache.num_houses / 4];
	} else {
		int mass = t->cache.num_houses / 8;
		/* Actually we are proportional to sqrt() but that's right because we are covering an area.
		 * The offsets are to make sure the radii do not decrease in size when going from the table
		 * to the calculated value.*/
		t->cache.squared_town_zone_radius[to_underlying(HouseZone::TownEdge)] = mass * 15 - 40;
		t->cache.squared_town_zone_radius[to_underlying(HouseZone::TownOutskirt)] = mass * 9 - 15;
		t->cache.squared_town_zone_radius[to_underlying(HouseZone::TownOuterSuburb)] = 0;
		t->cache.squared_town_zone_radius[to_underlying(HouseZone::TownInnerSuburb)] = mass * 5 - 5;
		t->cache.squared_town_zone_radius[to_underlying(HouseZone::TownCentre)] = mass * 3 + 5;
	}
}

void UpdateTownRadii()
{
	for (Town *town : Town::Iterate()) {
		UpdateTownRadius(town);
	}
}

void UpdateTownMaxPass(Town *t)
{
	for (CargoType cid : CargoSpec::town_production_cargo_mask[TownProductionEffect::Passengers]) {
		uint32_t production = _town_cargo_scaler.Scale(t->cache.population >> 3);
		if (production == 0) continue;

		auto &supplied = t->GetOrCreateCargoSupplied(cid);
		supplied.history[LAST_MONTH].production = production;
	}

	for (CargoType cid : CargoSpec::town_production_cargo_mask[TownProductionEffect::Mail]) {
		uint32_t production = _town_cargo_scaler.Scale(t->cache.population >> 4);
		if (production == 0) continue;

		auto &supplied = t->GetOrCreateCargoSupplied(cid);
		supplied.history[LAST_MONTH].production = production;
	}
}

static void UpdateTownGrowthRate(Town *t);
static void UpdateTownGrowth(Town *t);

/**
 * Actually create a town.
 *
 * @param t The town.
 * @param tile Where to put it.
 * @param townnameparts The town name.
 * @param size The preset size of the town.
 * @param city Should we create a city?
 * @param layout The road layout of the town.
 * @param manual Was the town placed manually?
 */
static void DoCreateTown(Town *t, TileIndex tile, uint32_t townnameparts, TownSize size, bool city, TownLayout layout, bool manual)
{
	AutoRestoreBackup backup(_generating_town, true);

	t->xy = tile;
	t->cache.num_houses = 0;
	t->time_until_rebuild = 10;
	UpdateTownRadius(t);
	t->flags.Reset();
	t->cache.population = 0;
	InitializeBuildingCounts(t);
	/* Spread growth across ticks so even if there are many
	 * similar towns they're unlikely to grow all in one tick */
	t->grow_counter = t->index % TOWN_GROWTH_TICKS;
	t->growth_rate = TownTicksToGameTicks(250);
	t->show_zone = false;

	_town_kdtree.Insert(t->index);

	/* Set the default cargo requirement for town growth */
	switch (_settings_game.game_creation.landscape) {
		case LandscapeType::Arctic:
			if (FindFirstCargoWithTownAcceptanceEffect(TownAcceptanceEffect::Food) != nullptr) t->goal[TownAcceptanceEffect::Food] = TOWN_GROWTH_WINTER;
			break;

		case LandscapeType::Tropic:
			if (FindFirstCargoWithTownAcceptanceEffect(TownAcceptanceEffect::Food) != nullptr) t->goal[TownAcceptanceEffect::Food] = TOWN_GROWTH_DESERT;
			if (FindFirstCargoWithTownAcceptanceEffect(TownAcceptanceEffect::Water) != nullptr) t->goal[TownAcceptanceEffect::Water] = TOWN_GROWTH_DESERT;
			break;

		default:
			break;
	}

	t->fund_buildings_months = 0;

	for (uint i = 0; i != MAX_COMPANIES; i++) t->ratings[i] = RATING_INITIAL;

	t->have_ratings = {};
	t->exclusivity = CompanyID::Invalid();
	t->exclusive_counter = 0;
	t->statues = {};

	{
		TownNameParams tnp(_settings_game.game_creation.town_name);
		t->townnamegrfid = tnp.grfid;
		t->townnametype = tnp.type;
	}
	t->townnameparts = townnameparts;

	t->InitializeLayout(layout);

	t->larger_town = city;

	int x = to_underlying(size) * 16 + 3;
	if (size == TownSize::Random) x = (Random() & 0xF) + 8;
	/* Don't create huge cities when founding town in-game */
	if (city && (!manual || _game_mode == GameMode::Editor)) x *= _settings_game.economy.initial_city_size;

	t->cache.num_houses += x;
	UpdateTownRadius(t);

	int i = x * 4;
	do {
		GrowTown(t, {TownExpandMode::Buildings, TownExpandMode::Roads});
	} while (--i);

	t->UpdateVirtCoord();
	InvalidateWindowData(WindowClass::TownDirectory, 0, TDIWD_FORCE_REBUILD);

	t->cache.num_houses -= x;
	UpdateTownRadius(t);
	UpdateTownGrowthRate(t);
	UpdateTownMaxPass(t);
	UpdateAirportsNoise();
}

/**
 * Check if it's possible to place a town on a given tile.
 * @param tile The tile to check.
 * @param city Will this be a city (instead of a town).
 * @param check_surrounding Should we ensure surrounding tiles are free too?
 * @return A zero cost if allowed, otherwise an error.
 */
CommandCost TownCanBePlacedHere(TileIndex tile, bool city, bool check_surrounding)
{
	/* Check if too close to the edge of map */
	if (DistanceFromEdge(tile) < 12) {
		return CommandCost(STR_ERROR_TOO_CLOSE_TO_EDGE_OF_MAP);
	}

	/* Check distance to all other towns. */
	if (IsCloseToTown(tile, _settings_game.economy.town_min_distance)) {
		return CommandCost(STR_ERROR_TOO_CLOSE_TO_ANOTHER_TOWN);
	}

	/* Check max height level. */
	if (GetTileZ(tile) > _settings_game.economy.max_town_heightlevel) {
		return CommandCost(STR_ERROR_SITE_UNSUITABLE);
	}

	/* Can only build on clear flat areas, possibly with trees. */
	if (!IsTownOpenLand(tile) || !IsTileFlat(tile)) {
		return CommandCost(STR_ERROR_SITE_UNSUITABLE);
	}

	/* We might want to make sure the town has enough room. */
	if (check_surrounding) {
		constexpr uint SEARCH_DIAMETER = 5; // Center tile of town + 2 tile radius.
		/* Half of the tiles in the search must be valid for the town to build upon. */
		constexpr uint VALID_TILE_GOAL = (SEARCH_DIAMETER * SEARCH_DIAMETER) / 2;
		const int town_height = GetTileZ(tile);
		OrthogonalTileArea search_area(tile, 1, 1);
		search_area.Expand(SEARCH_DIAMETER / 2);
		uint counter = 0;
		for (TileIndex t : search_area) {
			if (counter == VALID_TILE_GOAL) break;

			switch (GetTileType(t)) {
				case TileType::Clear:
					/* Don't allow rough tiles, as they are likely wetlands. */
					if (GetClearGround(t) == ClearGround::Rough) continue;
					break;

				case TileType::Fields:
					if (!TownMayTakeField(t)) continue;
					break;

				case TileType::Trees:
					/* Don't allow rough trees, as they are likely wetlands. */
					if (GetTreeGround(t) == TreeGround::Rough) continue;
					break;

				default:
					continue;
			}

			bool elevation_similar = (GetTileMaxZ(t) <= town_height + 1) && (GetTileZ(t) >= town_height - 1);
			if (elevation_similar) counter++;
		}

		if (counter < VALID_TILE_GOAL) return CommandCost(STR_ERROR_SITE_UNSUITABLE);
	}

	uint min_land_area = city ? _settings_game.economy.min_city_land_area : _settings_game.economy.min_town_land_area;
	if (min_land_area > 0) {
		if (!EnoughContiguousTilesMatchingCondition(tile, min_land_area, [](TileIndex t, void *data) -> bool {
			if (!HasTileWaterClass(t) || GetWaterClass(t) == WaterClass::Invalid) return true;
			if (IsCoastTile(t) && !IsSlopeWithOneCornerRaised(GetTileSlope(t))) return true;
			return false;
		}, nullptr)) {
			return CommandCost(STR_ERROR_SITE_UNSUITABLE);
		}
	}

	return CommandCost(ExpensesType::Other);
}

/**
 * Verifies this custom name is unique. Only custom names are checked.
 * @param name The name to check.
 * @return true if the name is unique
 */
static bool IsUniqueTownName(std::string_view name)
{
	for (const Town *t : Town::Iterate()) {
		if (!t->name.empty() && t->name == name) return false;
	}

	return true;
}

/**
 * Found a town outside world generation through @p create, which returns it or nullptr.
 * Road tiles near it then point at it, and stations near its houses recompute their catchment.
 * Growth only looks up the nearest town of roads a town owns, and those store their owner, so other road tiles can wait until the town is built.
 */
template <typename Tcreate>
static Town *FoundTownAndRefresh(Tcreate create)
{
	_record_house_coords = !_generating_world;
	if (_record_house_coords) {
		_record_house_rect = { (int)Map::SizeX(), (int)Map::SizeY(), 0, 0 };
	}
	Backup<bool> old_generating_world(_generating_world, true, FILE_LINE);
	Town *t = create();
	old_generating_world.Restore();
	const bool built = _record_house_coords && _record_house_rect.left < _record_house_rect.right;
	const TileArea houses = built ? TileArea(TileXY(_record_house_rect.left, _record_house_rect.top), _record_house_rect.right - _record_house_rect.left, _record_house_rect.bottom - _record_house_rect.top) : TileArea();
	if (t != nullptr) {
		UpdateRoadTilesForNewTown(t);
		OnPeepTownCharacterFounded(t);
		OnPeepTownFounded(t, houses);
	}

	if (t != nullptr && built) {
		ForAllStationsAroundTiles(houses, [](Station *st, TileIndex tile) {
			st->RecomputeCatchment(true);
			return true;
		});
	}
	_record_house_coords = false;
	return t;
}

/** Found the hamlet of the town @p founder at @p site, named by @p townnameparts and laid out like its founder. */
Town *FoundHamletTown(TileIndex site, uint32_t townnameparts, TownLayout layout, TownID founder)
{
	return FoundTownAndRefresh([&]() -> Town * {
		Town *created = Town::Create(site);
		DoCreateTown(created, site, townnameparts, TownSize::Small, false, layout, false);
		/* Set before the refresh, which gives a hamlet its founder's character. */
		created->founder = founder;
		return created;
	});
}

/**
 * Create a new town.
 * @param flags The type of operation.
 * @param tile The coordinates where town is built.
 * @param size The size of the town (@see TownSize).
 * @param city Should we build a city?
 * @param layout The town road layout (@see TownLayout).
 * @param random_location Should we use a random location? (randomize \c tile )
 * @param townnameparts Town name parts.
 * @param text Custom name for the town. If empty, the town name parts will be used.
 * @return The cost of this operation or an error.
 */
CommandCost CmdFoundTown(DoCommandFlags flags, TileIndex tile, TownSize size, bool city, TownLayout layout, bool random_location, uint32_t townnameparts, const std::string &text)
{
	TownNameParams par(_settings_game.game_creation.town_name);

	if (size >= TownSize::End) return CMD_ERROR;
	if (layout >= TownLayout::End) return CMD_ERROR;

	/* Some things are allowed only in the scenario editor and for game scripts. */
	if (_game_mode != GameMode::Editor && _current_company != OWNER_DEITY) {
		if (_settings_game.economy.found_town == TownFounding::Forbidden) return CMD_ERROR;
		if (size == TownSize::Large) return CMD_ERROR;
		if (random_location) return CMD_ERROR;
		if (_settings_game.economy.found_town != TownFounding::CustomLayout && layout != _settings_game.economy.town_layout) {
			return CMD_ERROR;
		}
	} else if (_current_company == OWNER_DEITY && random_location) {
		/* Random parameter is not allowed for Game Scripts. */
		return CMD_ERROR;
	}

	if (text.empty()) {
		/* If supplied name is empty, townnameparts has to generate unique automatic name */
		if (!VerifyTownName(townnameparts, &par)) return CommandCost(STR_ERROR_NAME_MUST_BE_UNIQUE);
	} else {
		/* If name is not empty, it has to be unique custom name */
		if (Utf8StringLength(text) >= MAX_LENGTH_TOWN_NAME_CHARS) return CMD_ERROR;
		if (!IsUniqueTownName(text)) return CommandCost(STR_ERROR_NAME_MUST_BE_UNIQUE);
	}

	/* Allocate town struct */
	if (!Town::CanAllocateItem()) return CommandCost(STR_ERROR_TOO_MANY_TOWNS);

	if (!random_location) {
		CommandCost ret = TownCanBePlacedHere(tile, city, false);
		if (ret.Failed()) return ret;
	}

	static const EnumIndexArray<uint8_t, TownSize, TownSize::End> town_price_mult = {15, 25, 40, 25};
	static const EnumIndexArray<uint8_t, TownSize, TownSize::End> city_price_mult = {20, 35, 55, 35};

	CommandCost cost(ExpensesType::Other, _price[Price::BuildTown]);
	uint8_t mult = city ? city_price_mult[size] : town_price_mult[size];

	cost.MultiplyCost(mult);

	/* Create the town */
	if (flags.Test(DoCommandFlag::Execute)) {
		if (cost.GetCost() > GetAvailableMoneyForCommand()) {
			CommandCost result(ExpensesType::Other);
			result.SetAdditionalCashRequired(cost.GetCost());
			return result;
		}

		Town *t = FoundTownAndRefresh([&]() -> Town * {
			if (random_location) return CreateRandomTown(20, townnameparts, size, city, layout);
			Town *created = Town::Create(tile);
			DoCreateTown(created, tile, townnameparts, size, city, layout, true);
			return created;
		});

		if (t == nullptr) return CommandCost(STR_ERROR_NO_SPACE_FOR_TOWN);
		cost.SetResultData(t->index);

		if (!text.empty()) {
			t->name = text;
			t->UpdateVirtCoord();
		}

		if (_game_mode != GameMode::Editor) {
			/* 't' can't be nullptr since 'random' is false outside scenedit */
			assert(!random_location);

			if (_current_company == OWNER_DEITY) {
				AddTileNewsItem(GetEncodedString(STR_NEWS_NEW_TOWN_UNSPONSORED, t->index), NewsType::IndustryOpen, tile);
			} else {
				std::string company_name = GetString(STR_COMPANY_NAME, _current_company);
				AddTileNewsItem(GetEncodedString(STR_NEWS_NEW_TOWN, company_name, t->index), NewsType::IndustryOpen, tile);
			}
			AI::BroadcastNewEvent(new ScriptEventTownFounded(t->index));
			Game::NewEvent(new ScriptEventTownFounded(t->index));
		}
	}
	return cost;
}

/**
 * Towns must all be placed on the same grid or when they eventually
 * interpenetrate their road networks will not mesh nicely; this
 * function adjusts a tile so that it aligns properly.
 *
 * @param tile The tile to start at.
 * @param layout The town layout in effect.
 * @return The adjusted tile.
 */
static TileIndex AlignTileToGrid(TileIndex tile, TownLayout layout)
{
	switch (layout) {
		case TownLayout::Grid2x2: return TileXY(TileX(tile) - TileX(tile) % 3, TileY(tile) - TileY(tile) % 3);
		case TownLayout::Grid3x3: return TileXY(TileX(tile) & ~3, TileY(tile) & ~3);
		default: return tile;
	}
}

/**
 * Towns must all be placed on the same grid or when they eventually
 * interpenetrate their road networks will not mesh nicely; this
 * function tells you if a tile is properly aligned.
 *
 * @param tile The tile to start at.
 * @param layout The town layout in effect.
 * @return true if the tile is in the correct location.
 */
bool IsTileAlignedToGrid(TileIndex tile, TownLayout layout)
{
	switch (layout) {
		case TownLayout::Grid2x2: return TileX(tile) % 3 == 0 && TileY(tile) % 3 == 0;
		case TownLayout::Grid3x3: return TileX(tile) % 4 == 0 && TileY(tile) % 4 == 0;
		default: return true;
	}
}

/**
 * Given a spot on the map (presumed to be a water tile), find a good
 * coastal spot to build a city. We don't want to build too close to
 * the edge if we can help it (since that inhibits city growth) hence
 * the search within a search within a search. O(n*m^2), where n is
 * how far to search for land, and m is how far inland to look for a
 * flat spot.
 *
 * @param tile Start looking from this spot.
 * @param layout the road layout to search for
 * @return tile that was found
 */
static TileIndex FindNearestGoodCoastalTownSpot(TileIndex tile, TownLayout layout)
{
	for (auto coast : SpiralTileSequence(tile, 40)) {
		/* Find nearest land tile */
		if (!IsTileType(coast, TileType::Clear) && !TownMayTakeField(coast)) continue;

		TileIndex furthest = INVALID_TILE;
		uint max_dist = 0;
		for (auto test : SpiralTileSequence(coast, 10)) {
			if ((!IsTileType(test, TileType::Clear) && !TownMayTakeField(test)) || !IsTileFlat(test) || !IsTileAlignedToGrid(test, layout)) continue;

			uint dist = GetClosestWaterDistance(test, true);
			if (dist > max_dist) {
				furthest = test;
				max_dist = dist;
			}
		}
		return furthest;
	}

	/* if we get here just give up */
	return INVALID_TILE;
}

/**
 * Get the HouseZones climate mask for the current landscape type.
 * @return HouseZones climate mask.
 */
HouseZones GetClimateMaskForLandscape()
{
	switch (_settings_game.game_creation.landscape) {
		case LandscapeType::Temperate: return HouseZone::ClimateTemperate;
		case LandscapeType::Arctic: return {HouseZone::ClimateSubarcticAboveSnow, HouseZone::ClimateSubarcticBelowSnow};
		case LandscapeType::Tropic: return HouseZone::ClimateSubtropic;
		case LandscapeType::Toyland: return HouseZone::ClimateToyland;
		default: NOT_REACHED();
	}
}

/**
 * Scout around the original tile to find a better place for town
 * @param tile The original tile
 * @param city Are we building a city?
 * @param layout The road layout to build.
 * @return The best tile suitable to create the town.
 */
static TileIndex BetterTownPlacementTile(TileIndex tile, bool city, TownLayout layout)
{
	const int current_height = GetTileZ(tile);

	struct CandidateTile {
		int score;
		TileIndex tile;
	};
	std::vector<CandidateTile> candidates;

	/* Look around for a better place */
	for (TileIndex test_tile : SpiralTileSequence(tile, _settings_game.game_creation.better_town_placement_radius, 1, 1)) {
		if (!IsTownOpenLand(test_tile) || !IsTileFlat(test_tile) || !IsTileAlignedToGrid(test_tile, layout)) continue;

		/* Check elevation : is higher, the place isn't suitable */
		int points = (current_height - GetTileZ(test_tile));
		if (points < 0) continue;

		/* Check for water at 2 tiles far */
		for (TileIndex water_tile : SpiralTileSequence(test_tile, 2, 3, 3)) {
			if (IsTileType(water_tile, TileType::Water)) {
				points++;
			}
		}

		candidates.emplace_back(points, test_tile);
	}

	std::stable_sort(candidates.begin(), candidates.end(), [](const CandidateTile &a, const CandidateTile &b) {
		/* Sort descending */
		return a.score > b.score;
	});
	for (const auto &candidate : candidates) {
		if (TownCanBePlacedHere(candidate.tile, city, true).Succeeded()) return candidate.tile;
	}

	/* No successful candidates */
	return INVALID_TILE;
}

/**
 * Create a random town somewhere in the world.
 * @param attempts How many times should we try?
 * @param townnameparts The name of the town.
 * @param size The size preset of the town.
 * @param city Should we build a city?
 * @param layout The road layout to build.
 * @return The town object, or nullptr if we failed to create a town anywhere.
 */
static Town *CreateRandomTown(uint attempts, uint32_t townnameparts, TownSize size, bool city, TownLayout layout)
{
	assert(_game_mode == GameMode::Editor || _generating_world); // These are the preconditions for Commands::DeleteTown

	if (!Town::CanAllocateItem()) return nullptr;

	do {
		/* Generate a tile index not too close from the edge */
		TileIndex tile = AlignTileToGrid(RandomTile(), layout);

		/* If we tried to place the town on water, find a suitable land tile nearby.
		 * Otherwise, evaluate the land tile. */
		if (IsTileType(tile, TileType::Water)) {
			tile = FindNearestGoodCoastalTownSpot(tile, layout);
			if (tile == INVALID_TILE) continue;
		}

		if (_settings_game.game_creation.better_town_placement) {
			tile = BetterTownPlacementTile(tile, city, layout);
			if (tile == INVALID_TILE) continue;
		} else {
			/* Make sure town can be placed here */
			if (TownCanBePlacedHere(tile, city, true).Failed()) continue;
		}

		/* Allocate a town struct */
		Town *t = Town::Create(tile);

		DoCreateTown(t, tile, townnameparts, size, city, layout, false);

		/* if the population is still 0 at the point, then the
		 * placement is so bad it couldn't grow at all */
		if (t->cache.population > 0) return t;

		Backup<CompanyID> cur_company(_current_company, OWNER_TOWN, FILE_LINE);
		[[maybe_unused]] CommandCost rc = Command<Commands::DeleteTown>::Do(DoCommandFlag::Execute, t->index);
		cur_company.Restore();
		assert(rc.Succeeded());

		/* We already know that we can allocate a single town when
		 * entering this function. However, we create and delete
		 * a town which "resets" the allocation checks. As such we
		 * need to check again when assertions are enabled. */
		assert(Town::CanAllocateItem());
	} while (--attempts != 0);

	return nullptr;
}

/**
 * Calculate the number of towns which should be on the map according to the current "town density" newgame setting and the map size.
 * If the number of towns is set to "custom", the function will always return that value instead.
 * @return The number of towns.
 */
uint GetDefaultTownsForMapSize()
{
	static const uint8_t num_initial_towns[4] = {5, 11, 23, 46};  // very low, low, normal, high
	if (_settings_game.difficulty.number_towns == static_cast<uint>(CUSTOM_TOWN_NUMBER_DIFFICULTY)) {
		return _settings_newgame.game_creation.custom_town_number;
	}
	return Map::ScaleBySize(num_initial_towns[_settings_game.difficulty.number_towns]);
}

/** A planned town growing to its target at generation. */
struct PlannedFill {
	Town *town;
	PlannedTown plan;
	uint steps = 0;
	uint idle = 0; ///< Growth steps in a row that added no resident.
	uint cuts = 0; ///< Streets cut through the town's houses (#CutBoxedTownStreet).
	uint32_t cut_residents = 0; ///< Residents left after the last cut, which the town must pass to cut again.
	uint32_t zones_retry = 0; ///< Residents at which the town next looks for room for a step's zones.
};

/** Residents a planned town grows by before it looks again for room for a step's zones that found none. */
static constexpr uint32_t PLANNED_ZONE_RETRY = 100;

/** Growth steps a planned town takes in its turn. */
static constexpr uint PLANNED_TURN_STEPS = 16;
/** Growth steps in a row with no new resident after which a planned town is as big as its land allows. A hemmed town
 * can still find land after a long dry spell, and a limit of 1,600 stopped some short. */
static constexpr uint PLANNED_IDLE_STEPS = 4800;

/**
 * Grows each planned town to its target by the normal growth rules, round-robin a few steps at a time, so a town's
 * main roads find its neighbours already standing and generation never shapes a town growth would not.
 */
static void FillPlannedTowns(std::vector<PlannedFill> &fills)
{
	SetGeneratingWorldProgress(GenWorldProgress::Towns, static_cast<uint>(fills.size()));
	/* As in DoCreateTown, a finished house then skips its label and window updates, done once per town after the fill. */
	AutoRestoreBackup generating(_generating_town, true);
	std::vector<PlannedFill *> growing;
	for (PlannedFill &fill : fills) growing.push_back(&fill);
	std::vector<uint32_t> targets(Town::GetPoolSize(), 0);
	for (const PlannedFill &fill : fills) targets[fill.town->index.base()] = fill.plan.target;
	while (!growing.empty()) {
		/* Progress moves only as a town finishes, which on a big map leaves a cancel waiting a minute without this. */
		if (IsGeneratingWorldAborted()) HandleGeneratingWorldAbortion();
		for (PlannedFill *fill : growing) {
			Town *t = fill->town;
			AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
			for (uint k = 0; k < PLANNED_TURN_STEPS; k++) {
				const uint before = t->cache.population;
				/* A big town misses with most steps, and a main road searched each time took most of the fill, so main
				 * roads go on only after a step that grew. */
				if (fill->idle == 0) GrowTownMainRoads(t);
				GrowTownStreets(t, {TownExpandMode::Buildings, TownExpandMode::Roads}, nullptr);
				fill->steps++;
				fill->idle = t->cache.population > before ? 0 : fill->idle + 1;
			}
			/* A cut that brought no new resident shows the land behind is no use, so the town stops there. */
			const bool cut_grew = fill->cuts == 0 || t->cache.population > fill->cut_residents;
			if (fill->idle >= PLANNED_IDLE_STEPS && cut_grew && fill->cuts < BOXED_CUTS_MAX && CutBoxedTownStreet(t)) {
				fill->cuts++;
				fill->cut_residents = t->cache.population;
				fill->idle = 0;
			}
			/* Zones go in as the town crosses each step, so the older ones end nearer its centre. */
			if (t->cache.population >= fill->zones_retry) {
				fill->zones_retry = LayDueTownZones(t, targets) ? t->cache.population + PLANNED_ZONE_RETRY : 0;
			}
		}
		const auto done = [](const PlannedFill *fill) {
			return fill->town->cache.population >= fill->plan.target || fill->idle >= PLANNED_IDLE_STEPS;
		};
		for (const PlannedFill *fill : growing) {
			if (done(fill)) IncreaseGeneratingWorldProgress(GenWorldProgress::Towns);
		}
		std::erase_if(growing, done);
	}
	for (PlannedFill &fill : fills) {
		Town *t = fill.town;
		/* A town that stopped growing before its retry would never get the works quarter, which play does not lay. */
		AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
		if (fill.zones_retry != 0) LayDueTownZones(t, targets);
		FinishTownDistricts(t);
		t->UpdateVirtCoord();
		UpdateTownGrowthRate(t);
		UpdateTownMaxPass(t);
	}
}

/**
 * Founds the towns the land pass planned, each small at its site, then grows them all to their targets.
 * @param layout The road layout to build.
 * @return Whether any town stands.
 */
static bool GeneratePlannedTowns(TownLayout layout)
{
	const auto start = std::chrono::steady_clock::now();
	TownNames town_names;
	for (const Town *town : Town::Iterate()) town_names.insert(std::string{town->GetCachedName()});
	const auto name_site = [](SettlementKind kind) {
		switch (kind) {
			case SettlementKind::Port: return TownNameSite::Port;
			case SettlementKind::Plain: return TownNameSite::Plain;
			case SettlementKind::River: return TownNameSite::River;
			case SettlementKind::Coast: return TownNameSite::Coast;
			case SettlementKind::Valley: return TownNameSite::Valley;
			case SettlementKind::Pass: return TownNameSite::Pass;
			case SettlementKind::Island: return TownNameSite::Island;
			default: return TownNameSite::Land;
		}
	};
	/* Bugos names run out per site, so one site's spent names leave the others founding. */
	const bool names_per_site = IsBugosTownNameStyle(_settings_game.game_creation.town_name);

	std::vector<Town *> founded;
	const FoundTownNear found = [&](TileIndex site, SettlementKind kind, SettlementTier tier) -> Founding {
		if (IsGeneratingWorldAborted()) HandleGeneratingWorldAbortion();
		if (!Town::CanAllocateItem()) return {INVALID_TILE, true};
		const bool city = tier == SettlementTier::City;
		const bool coast = kind == SettlementKind::Port || kind == SettlementKind::Coast || kind == SettlementKind::Island;
		const uint8_t needs = coast ? PEEP_TOWN_COAST : kind == SettlementKind::Pass ? PEEP_TOWN_MOUNTAIN : 0;
		for (TileIndex tile : SpiralTileSequence(site, 9)) {
			tile = AlignTileToGrid(tile, layout);
			if (TownCanBePlacedHere(tile, city, true).Failed()) continue;
			/* The kind's tourism tag comes from the land round the centre, so the town stands where the land gives it. */
			if ((PeepTileTags(tile) & needs) != needs) continue;
			uint32_t townnameparts;
			if (!GenerateTownName(_random, &townnameparts, &town_names, name_site(kind))) return {INVALID_TILE, !names_per_site};
			Town *t = Town::Create(tile);
			DoCreateTown(t, tile, townnameparts, TownSize::Small, city, layout, false);
			if (t->cache.population > 0) {
				founded.push_back(t);
				return {tile, false};
			}
			Backup<CompanyID> cur_company(_current_company, OWNER_TOWN, FILE_LINE);
			[[maybe_unused]] CommandCost rc = Command<Commands::DeleteTown>::Do(DoCommandFlag::Execute, t->index);
			cur_company.Restore();
			return {INVALID_TILE, false};
		}
		return {INVALID_TILE, false};
	};
	const std::vector<PlannedTown> plan = FoundPlannedTowns(found);
	const auto founded_at = std::chrono::steady_clock::now();

	LayTownSkeletons(founded, plan);
	const auto laid_at = std::chrono::steady_clock::now();

	std::vector<PlannedFill> fills;
	for (size_t i = 0; i < plan.size(); i++) fills.push_back({founded[i], plan[i]});
	FillPlannedTowns(fills);
	RebuildTownKdtree();

	const auto ms = [](auto from, auto to) { return std::chrono::duration_cast<std::chrono::milliseconds>(to - from).count(); };
	const auto end = std::chrono::steady_clock::now();
	std::array<uint, 3> tier_towns{};
	std::array<uint64_t, 3> tier_residents{};
	for (const PlannedFill &fill : fills) {
		const Town *t = fill.town;
		const size_t tier = static_cast<size_t>(fill.plan.tier);
		tier_towns[tier]++;
		tier_residents[tier] += t->cache.population;
		Debug(map, 1, "Planned town {}: {} {} at {},{}, {} of {} residents, {} houses, {} steps, {} cuts, tags {}",
				t->index, tier == 0 ? "city" : tier == 1 ? "town" : "village", SettlementKindName(fill.plan.kind),
				TileX(t->xy), TileY(t->xy), t->cache.population, fill.plan.target, t->cache.num_houses, fill.steps, fill.cuts, PeepTownTags(t));
	}
	Debug(map, 1, "Planned towns: {} cities of {} residents, {} towns of {}, {} villages of {}, founded in {} ms, main roads in {} ms, grown in {} ms",
			tier_towns[0], tier_residents[0], tier_towns[1], tier_residents[1], tier_towns[2], tier_residents[2],
			ms(start, founded_at), ms(founded_at, laid_at), ms(laid_at, end));
	return !fills.empty();
}

/**
 * Generate a number of towns with a given layout.
 * This function is used by the Random Towns button in Scenario Editor as well as in world generation.
 * @param layout The road layout to build.
 * @param number The number of towns to create. std::nullopt means to use the game settings.
 * @return true if towns have been successfully created.
 */
bool GenerateTowns(TownLayout layout, std::optional<uint> number)
{
	/* The land pass places a new game's towns by its land, and the editor's random towns stay random. */
	if (!number.has_value() && HasTownPlan() && GeneratePlannedTowns(layout)) return true;

	uint current_number = 0;
	uint total;
	if (number.has_value()) {
		total = number.value();
	} else if (_settings_game.difficulty.number_towns == static_cast<uint>(CUSTOM_TOWN_NUMBER_DIFFICULTY)) {
		total = GetDefaultTownsForMapSize();
	} else {
		total = Map::ScaleByLandProportion(GetDefaultTownsForMapSize() + (Random() & 7));
	}

	total = Clamp<uint>(total, 1, TownPool::MAX_SIZE);
	uint32_t townnameparts;
	TownNames town_names;

	SetGeneratingWorldProgress(GenWorldProgress::Towns, total);

	/* Pre-populate the town names list with the names of any towns already on the map */
	for (const Town *town : Town::Iterate()) {
		town_names.insert(std::string{town->GetCachedName()});
	}

	/* Randomised offset for city status. This means with e.g. 1-in-4 towns being cities, a map with 10 towns
	 * may have 2 or 3 cities, instead of always 3. */
	uint city_random_offset = _settings_game.economy.larger_towns == 0 ? 0 : (Random() % _settings_game.economy.larger_towns);

	/* First attempt will be made at creating the suggested number of towns.
	 * Note that this is really a suggested value, not a required one.
	 * We would not like the system to lock up just because the user wanted 100 cities on a 64*64 map, would we? */
	do {
		bool city = (_settings_game.economy.larger_towns != 0 && ((city_random_offset + current_number) % _settings_game.economy.larger_towns) == 0);
		IncreaseGeneratingWorldProgress(GenWorldProgress::Towns);
		/* Get a unique name for the town. */
		if (!GenerateTownName(_random, &townnameparts, &town_names)) continue;
		/* try 20 times to create a random-sized town for the first loop. */
		if (CreateRandomTown(20, townnameparts, TownSize::Random, city, layout) != nullptr) current_number++; // If creation was successful, raise a flag.
	} while (--total);

	town_names.clear();

	/* Build the town k-d tree again to make sure it's well balanced */
	RebuildTownKdtree();

	if (current_number != 0) return true;

	/* If current_number is still zero at this point, it means that not a single town has been created.
	 * So give it a last try, but now more aggressive */
	if (GenerateTownName(_random, &townnameparts) &&
			CreateRandomTown(10000, townnameparts, TownSize::Random, _settings_game.economy.larger_towns != 0, layout) != nullptr) {
		return true;
	}

	/* If there are no towns at all and we are generating new game, bail out */
	if (Town::GetNumItems() == 0 && _game_mode != GameMode::Editor) {
		ShowErrorMessage(GetEncodedString(STR_ERROR_COULD_NOT_CREATE_TOWN), {}, WarningLevel::Critical);
	}

	return false;  // we are still without a town? we failed, simply
}

/**
 * Try to generate a named town around a tile.
 *
 * @param target_tile Target tile.
 * @param townnameparts The town name.
 * @param size The preset size of the town.
 * @param city Should we create a city?
 * @param layout The road layout of the town.
 * @param name Town name.
 * @return town or nullptr.
 */
Town *TryGenerateNamedTownAroundTile(TileIndex target_tile, TownSize size, bool city, TownLayout layout, std::string_view name)
{
	if (!Town::CanAllocateItem() || name.empty() || Utf8StringLength(name) >= MAX_LENGTH_TOWN_NAME_CHARS || !IsUniqueTownName(name)) {
		return nullptr;
	}

	/* Try founding on the target tile, and if that doesn't work, find the nearest suitable tile up to 16 tiles away.
	 * The target might be on water, blocked somehow, or on a steep slope that can't be terraformed by the founding command. */
	for (auto tile : SpiralTileSequence(target_tile, 16, 0, 0)) {
		CommandCost ret = TownCanBePlacedHere(tile, city, false);
		if (ret.Failed()) continue;

		Town *t = Town::Create(tile);
		t->name = name;
		DoCreateTown(t, tile, 0, size, city, layout, true);
		return t;
	}

	return nullptr;
}


/** Residents below which a town other than a city is a village, whose roads all keep grass verges. */
static constexpr uint COUNTRY_TOWN_RESIDENTS = 2000;
/** Residents from which a grown village paves the grass verges it has. */
static constexpr uint COUNTRY_TOWN_PAVED_RESIDENTS = 2400;

/**
 * Whether a road of @p t with verge @p roadside keeps grass verges however near the centre, so a village stays fully
 * country (DESIGN.md Town generation). A town just past the line keeps the grass it has, so one that hovers there
 * never repaves and regrasses its roads.
 */
bool KeepsCountryVerge(const Town *t, Roadside roadside)
{
	if (t->larger_town) return false;
	if (t->cache.population < COUNTRY_TOWN_RESIDENTS) return true;
	return t->cache.population < COUNTRY_TOWN_PAVED_RESIDENTS && roadside == Roadside::Grass;
}

/**
 * Returns the bit corresponding to the town zone of the specified tile
 * or HouseZone::TownEdge if the tile is either in an edge zone or outside of the town.
 *
 * @param t Town on which town zone is to be found
 * @param tile TileIndex where town zone needs to be found
 * @return the bit position of the given zone, as defined in HouseZones
 */
HouseZone GetTownRadiusGroup(const Town *t, TileIndex tile)
{
	uint dist = DistanceSquare(tile, t->xy);

	if (t->fund_buildings_months != 0 && dist <= 25) return HouseZone::TownCentre;

	HouseZone smallest = HouseZone::TownEdge;
	for (HouseZone i = HouseZone::TownEdge; i < HouseZone::TownEnd; i++) {
		if (dist < t->cache.squared_town_zone_radius[to_underlying(i)]) smallest = i;
	}

	return smallest;
}

/**
 * Clears tile and builds a house or house part.
 * @param tile The tile to build upon.
 * @param t The town which will own the house.
 * @param counter The construction stage counter for the house.
 * @param stage The current construction stage of the house.
 * @param type The type of house.
 * @param random_bits Random bits for newgrf houses to use.
 * @param is_protected Whether a player has marked the house as protected from the town upgrading it.
 * @pre The house can be built here.
 */
static inline void ClearMakeHouseTile(TileIndex tile, Town *t, uint8_t counter, uint8_t stage, HouseID type, uint8_t random_bits, bool is_protected)
{
	[[maybe_unused]] CommandCost cc = Command<Commands::LandscapeClear>::Do({DoCommandFlag::Execute, DoCommandFlag::Auto, DoCommandFlag::NoWater, DoCommandFlag::Town}, tile);
	assert(cc.Succeeded());

	IncreaseBuildingCount(t, type);
	MakeHouseTile(tile, t->index, counter, stage, type, random_bits, is_protected);
	OnPeepCouncilHouseTile(tile, true);
	if (HouseSpec::Get(type)->building_flags.Test(BuildingFlag::IsAnimated)) AddAnimatedTile(tile, false);

	MarkTileDirtyByTile(tile);
}


/**
 * Write house information into the map. For multi-tile houses, all tiles are marked.
 * @param tile The tile to build on. If a multi-tile house, this is the northern-most tile.
 * @param t The town related to this house
 * @param counter The counter of the construction stage.
 * @param type The type of house.
 * @param stage The current construction stage.
 * @param random_bits Random bits for newgrf houses to use.
 * @param is_protected Whether a player has marked the house as protected from the town upgrading it.
 * @pre The house can be built here.
 */
static void MakeTownHouse(TileIndex tile, Town *t, uint8_t counter, uint8_t stage, HouseID type, uint8_t random_bits, bool is_protected)
{
	BuildingFlags size = HouseSpec::Get(type)->building_flags;
	const TileArea area(tile, size.Any(BUILDING_2_TILES_X) ? 2 : 1, size.Any(BUILDING_2_TILES_Y) ? 2 : 1);

	TakeWorksFields(area);
	ClearMakeHouseTile(tile, t, counter, stage, type, random_bits, is_protected);
	if (size.Any(BUILDING_2_TILES_Y))   ClearMakeHouseTile(tile + TileDiffXY(0, 1), t, counter, stage, ++type, random_bits, is_protected);
	if (size.Any(BUILDING_2_TILES_X))   ClearMakeHouseTile(tile + TileDiffXY(1, 0), t, counter, stage, ++type, random_bits, is_protected);
	if (size.Any(BUILDING_HAS_4_TILES)) ClearMakeHouseTile(tile + TileDiffXY(1, 1), t, counter, stage, ++type, random_bits, is_protected);

	if (!_generating_world) {
		ForAllStationsAroundTiles(area, [t](Station *st, TileIndex tile) {
			t->stations_near.insert(st);
			return true;
		});
	}
	if (_record_house_coords) {
		_record_house_rect.left = std::min(_record_house_rect.left, (int)TileX(tile));
		_record_house_rect.top = std::min(_record_house_rect.top, (int)TileY(tile));
		_record_house_rect.right = std::max(_record_house_rect.right, (int)TileX(tile) + (size.Any(BUILDING_2_TILES_X) ? 2 : 1));
		_record_house_rect.bottom = std::max(_record_house_rect.bottom, (int)TileY(tile) + (size.Any(BUILDING_2_TILES_Y) ? 2 : 1));
	}
}

/**
 * Checks if a house can be built here. Important is slope, bridge above
 * and ability to clear the land. Living fields are left to the house's whole area.
 * @param tile tile to check
 * @param town town that is checking
 * @param flags flags for this test
 * @return success if house can be built here, error message otherwise
 */
static inline CommandCost CanBuildHouseTile(TileIndex tile, TownID town, CanBuildHouseHereFlags flags)
{
	/* cannot build on these slopes... */
	if (flags.Test(CanBuildHouseHereFlag::NoSlope)) {
		if (!IsTileFlat(tile)) return CommandCost(STR_ERROR_FLAT_LAND_REQUIRED);
	} else {
		if (IsSteepSlope(GetTileSlope(tile))) return CommandCost(STR_ERROR_LAND_SLOPED_IN_WRONG_DIRECTION);
	}

	if (!flags.Test(CanBuildHouseHereFlag::IgnoreRoadTypes)) {
		/* at least one RoadType allows building the house here? */
		if (!RoadTypesAllowHouseHere(tile)) return CommandCost(STR_ERROR_NO_SUITABLE_ROAD);
	}

	/* building under a bridge? */
	if (IsBridgeAbove(tile)) return CommandCost(STR_ERROR_MUST_DEMOLISH_BRIDGE_FIRST);
	/* A diagonal road scene lays its road here. */
	if (TakesRoadCast(tile)) return CommandCost(STR_ERROR_SITE_UNSUITABLE);
	/* An industry but a store keeps a free ring for its road or siding (DESIGN.md Freight reach of a stop). */
	if (_game_mode != GameMode::Editor && InIndustryRing(tile)) return CommandCost(STR_ERROR_KEPT_FREE_BESIDE_INDUSTRY);

	/* We might be replacing an existing house, otherwise check if we can clear land. */
	if (!(flags.Test(CanBuildHouseHereFlag::Replace) && GetTileType(tile) == TileType::House) && !IsLivingField(tile)) {
		CommandCost ret = Command<Commands::LandscapeClear>::Do({DoCommandFlag::Auto, DoCommandFlag::NoWater, DoCommandFlag::Town}, tile);
		if (ret.Failed()) return ret;
	}

	/* do not try to build over house owned by another town */
	if (IsTileType(tile, TileType::House) && GetTownIndex(tile) != town) return CMD_ERROR;

	return CommandCost();
}


/**
 * Checks if a house can be built here. Important is slope, bridge above
 * and ability to clear the land.
 *
 * @param ta tile area to check
 * @param town town that is checking
 * @param maxz z level of the house, check if all tiles have this max z level
 * @param flags flags for this test
 * @return success if house can be built here, error message otherwise
 *
 * @see TownLayoutAllowsHouseHere
 */
CommandCost CanBuildHouseHere(const TileArea &ta, TownID town, int maxz, CanBuildHouseHereFlags flags)
{
	for (TileIndex tile : ta) {
		CommandCost ret = CanBuildHouseTile(tile, town, flags);
		/* if building on slopes is allowed, there will be flattening foundation (to tile max z) */
		if (ret.Succeeded() && GetTileMaxZ(tile) != maxz) ret = CommandCost(STR_ERROR_LAND_SLOPED_IN_WRONG_DIRECTION);
		if (ret.Failed()) return ret;
	}
	return WorksMayTakeFields(ta);
}

/** Checks if a one tile house can be built on @p tile, for @p town with @p flags. */
static inline CommandCost CanBuildHouseHere(TileIndex tile, TownID town, CanBuildHouseHereFlags flags)
{
	return CanBuildHouseHere(TileArea(tile, 1, 1), town, GetTileMaxZ(tile), flags);
}


/**
 * Test whether houses of given type are available in current game.
 *
 * The function will check whether the house is available at all e.g. is not overridden.
 * Also availability for current climate and given house zone will be tested.
 *
 * @param house house type
 * @param above_snowline true to test availability above the snow line, false for below (arctic climate only)
 * @param zone return error if houses are forbidden in this house zone
 * @return success if house is available, error message otherwise
 */
CommandCost IsHouseTypeAllowed(HouseID house, bool above_snowline, HouseZone zone)
 {
	const HouseSpec *hs = HouseSpec::Get(house);
	/* Disallow disabled and replaced houses. */
	if (!hs->enabled || hs->grf_prop.override_id != INVALID_HOUSE_ID) return CMD_ERROR;

	/* Check if we can build this house in current climate. */
	if (_settings_game.game_creation.landscape != LandscapeType::Arctic) {
		if (!hs->building_availability.Test(HouseZone::ClimateTemperate + to_underlying(_settings_game.game_creation.landscape))) return CMD_ERROR;
	} else if (above_snowline) {
		if (!hs->building_availability.Test(HouseZone::ClimateSubarcticAboveSnow)) return CommandCost(STR_ERROR_BUILDING_NOT_ALLOWED_ABOVE_SNOW_LINE);
	} else {
		if (!hs->building_availability.Test(HouseZone::ClimateSubarcticBelowSnow)) return CommandCost(STR_ERROR_BUILDING_NOT_ALLOWED_BELOW_SNOW_LINE);
	}

	/* Check if the house zone is allowed for this type of houses. */
	if (!hs->building_availability.Test(zone)) {
		return CommandCost(STR_ERROR_BUILDING_NOT_ALLOWED_IN_THIS_TOWN_ZONE);
	}

	return CommandCost();
}


/**
 * Check whether a town can hold more house types.
 * @param t the town we want to check
 * @param house type of the house we want to add
 * @return success if houses of this type are allowed, error message otherwise
 */
CommandCost IsAnotherHouseTypeAllowedInTown(Town *t, HouseID house)
{
	const HouseSpec *hs = HouseSpec::Get(house);

	/* Don't let these counters overflow. Global counters are 32bit, there will never be that many houses. */
	if (hs->class_id != HOUSE_NO_CLASS) {
		/* id_count is always <= class_count, so it doesn't need to be checked */
		if (t->cache.building_counts.class_count[hs->class_id] == UINT16_MAX) return CommandCost(STR_ERROR_TOO_MANY_HOUSE_SETS);
	} else {
		/* If the house has no class, check id_count instead */
		if (t->cache.building_counts.id_count[house] == UINT16_MAX) return CommandCost(STR_ERROR_TOO_MANY_HOUSE_TYPES);
	}

	return CommandCost();
}

/**
 * Checks if current town layout allows building here
 * @param t town
 * @param ta tile area to check
 * @param modes The parts of the town that are being grown.
 * @return true iff town layout allows building here
 * @note see layouts
 */
bool TownLayoutAllowsHouseHere(Town *t, const TileArea &ta, TownExpandModes modes)
{
	if (!modes.Test(TownExpandMode::Buildings)) return false;

	/* A house at a footpath's end closes the passage, a station ring stays clear for its station and a zone takes only its own kind. */
	for (TileIndex tile : ta) {
		if (IsWalkPassageEnd(tile) || InStationRing(tile) || TownZoneAt(tile) != TownZoneKind::None) return false;
	}
	return TownLayoutKeepsStreets(t, ta, modes);
}

/** Whether the town's road layout leaves the streets it will lay off @p ta. */
bool TownLayoutKeepsStreets(const Town *t, const TileArea &ta, TownExpandModes modes)
{
	/* Allow towns everywhere when we don't build roads */
	if (!TownAllowedToBuildRoads(modes)) return true;

	TileIndexDiffC grid_pos = TileIndexToTileIndexDiffC(t->xy, ta.tile);

	const uint overflow = 3 * 4 * UINT16_MAX; // perform "floor division"
	switch (t->layout) {
		case TownLayout::Grid2x2: return (uint)(grid_pos.x + overflow) % 3 >= ta.w && (uint)(grid_pos.y + overflow) % 3 >= ta.h;
		case TownLayout::Grid3x3: return (uint)(grid_pos.x + overflow) % 4 >= ta.w && (uint)(grid_pos.y + overflow) % 4 >= ta.h;
		default:
			for (TileIndex tile : ta) {
				if (IsStreetWayOn(tile)) return false;
			}
			return true;
	}
}


/**
 * Find a suitable place (free of any obstacles) for a new town house. Search around a given location
 * taking into account the layout of the town.
 *
 * @param tile tile that must be included by the building
 * @param t the town we are building in
 * @param house house type
 * @return where the building can be placed, INVALID_TILE if no lacation was found
 *
 * @pre CanBuildHouseHere(tile, t->index, {})
 *
 * @see CanBuildHouseHere
 */
static TileIndex FindPlaceForTownHouseAroundTile(TileIndex tile, Town *t, HouseID house, TownExpandModes modes)
{
	if (!modes.Test(TownExpandMode::Buildings)) return INVALID_TILE;

	const HouseSpec *hs = HouseSpec::Get(house);
	bool noslope = hs->building_flags.Test(BuildingFlag::NotSloped);

	TileArea ta(tile, 1, 1);
	DiagDirection dir;
	uint count;
	if (hs->building_flags.Test(BuildingFlag::Size2x2)) {
		ta.w = ta.h = 2;
		dir = DiagDirection::NW; // 'd' goes through DiagDirection::NW, DiagDirection::NE, DiagDirection::SE
		count = 4;
	} else if (hs->building_flags.Test(BuildingFlag::Size2x1)) {
		ta.w = 2;
		dir = DiagDirection::NE;
		count = 2;
	} else if (hs->building_flags.Test(BuildingFlag::Size1x2)) {
		ta.h = 2;
		dir = DiagDirection::NW;
		count = 2;
	} else { // TILE_SIZE_1x1
		/* CanBuildHouseHere(tile, t->index, {}) already checked */
		if (noslope && !IsTileFlat(tile)) return INVALID_TILE;
		return tile;
	}

	CanBuildHouseHereFlags build_flags{};
	if (noslope) build_flags.Set(CanBuildHouseHereFlag::NoSlope);

	int maxz = GetTileMaxZ(tile);
	/* Drift around the tile and find a place for the house. For 1x2 and 2x1 houses just two
	 * positions will be checked (at the exact tile and the other). In case of 2x2 houses
	 * 4 positions have to be checked (clockwise). */
	while (count-- > 0) {
		if (TownLayoutAllowsHouseHere(t, ta, modes) && CanBuildHouseHere(ta, t->index, maxz, build_flags).Succeeded()) return ta.tile;
		ta.tile += TileOffsByDiagDir(dir);
		dir = ChangeDiagDir(dir, DiagDirDiff::Right90);
	}

	return INVALID_TILE;
}


/**
 * Check if a given house can be built in a given town.
 * @param house house type
 * @param t the town
 * @return success if house can be built, error message otherwise
 */
CommandCost CheckCanBuildHouse(HouseID house, const Town *t)
{
	const HouseSpec *hs = HouseSpec::Get(house);

	if (!_generating_world && _game_mode != GameMode::Editor && hs->extra_flags.Test(HouseExtraFlag::BuildingIsHistorical)) {
		return CMD_ERROR;
	}

	if (CalTime::CurYear() > hs->max_year) return CommandCost(STR_ERROR_BUILDING_IS_TOO_OLD);
	if (CalTime::CurYear() < hs->min_year) return CommandCost(STR_ERROR_BUILDING_IS_TOO_MODERN);

	/* Special houses that there can be only one of. */
	if (hs->building_flags.Test(BuildingFlag::IsChurch)) {
		if (t->church_count >= 1) return CommandCost(STR_ERROR_ONLY_ONE_BUILDING_ALLOWED_PER_TOWN);
	} else if (hs->building_flags.Test(BuildingFlag::IsStadium)) {
		if (t->stadium_count >= 1) return CommandCost(STR_ERROR_ONLY_ONE_BUILDING_ALLOWED_PER_TOWN);
	}

	return CommandCost();
}


/**
 * Build a house at this tile.
 * @param t The town the house will belong to.
 * @param tile The tile to try building on.
 * @param hs The @a HouseSpec of the house.
 * @param house The @a HouseID of the house.
 * @param random_bits The random data to be associated with the house.
 * @param house_completed Should the house be placed already complete, instead of under construction?
 * @param is_protected Whether a player has marked the house as protected from the town upgrading it.
 */
void BuildTownHouse(Town *t, TileIndex tile, const HouseSpec *hs, HouseID house, uint8_t random_bits, bool house_completed, bool is_protected)
{
	t->cache.num_houses++;

	/* Special houses that there can be only one of. */
	if (hs->building_flags.Test(BuildingFlag::IsChurch)) {
		t->church_count++;
	} else if (hs->building_flags.Test(BuildingFlag::IsStadium)) {
		t->stadium_count++;
	}

	uint8_t construction_counter = 0;
	uint8_t construction_stage = 0;

	if (_generating_world || _game_mode == GameMode::Editor || house_completed) {
		uint32_t construction_random = Random();

		construction_stage = TOWN_HOUSE_COMPLETED;
		if (_generating_world && !house_completed && !hs->extra_flags.Test(HouseExtraFlag::BuildingIsHistorical) && Chance16(1, 7)) construction_stage = GB(construction_random, 0, 2);

		if (construction_stage == TOWN_HOUSE_COMPLETED) {
			/* A container home holds the residents it is put up for, not its type's population. */
			ChangePopulation(t, PeepHousePopulation(tile, hs));
		} else {
			construction_counter = GB(construction_random, 2, 2);
		}
	}

	MakeTownHouse(tile, t, construction_counter, construction_stage, house, random_bits, is_protected);
	if (construction_stage == TOWN_HOUSE_COMPLETED) OnPeepHouseCompleted(tile);
	UpdateTownRadius(t);
	UpdateTownGrowthRate(t);

	BuildingFlags size = hs->building_flags;

	TriggerHouseAnimation_ConstructionStageChanged(tile, true);
	if (size.Any(BUILDING_2_TILES_Y)) TriggerHouseAnimation_ConstructionStageChanged(tile + TileDiffXY(0, 1), true);
	if (size.Any(BUILDING_2_TILES_X)) TriggerHouseAnimation_ConstructionStageChanged(tile + TileDiffXY(1, 0), true);
	if (size.Any(BUILDING_HAS_4_TILES)) TriggerHouseAnimation_ConstructionStageChanged(tile + TileDiffXY(1, 1), true);
}

/**
 * Whether a town can build a house on @p tile (DESIGN.md Stranded houses): the plot has a way in to a street, and building on it takes no back house's
 * last way in. Every growth path, renewal and the bend corner included, asks here. A multi-tile house round the plot keeps the plot's way in, since it
 * only shortens the open land.
 */
static bool TownPlotKeepsWaysIn(TileIndex tile)
{
	const TileArea plot(tile, 1, 1);
	if (!PlotHasWayIn(plot)) return false;
	return PlotKeepsNeighbourWaysIn(plot, _town_renewed_area);
}

/**
 * Whether @p t can put a container home on @p tile (DESIGN.md Displaced residents): a plot its growth can build a house on, outside its keep-outs,
 * with a way in that takes no neighbour's.
 */
bool CanTownPlaceContainer(Town *t, TileIndex tile)
{
	TownExpandModes modes{TownExpandMode::Buildings};
	if (t->GetAllowBuildRoads()) modes.Set(TownExpandMode::Roads);
	if (!TownLayoutAllowsHouseHere(t, TileArea(tile, 1, 1), modes)) return false;
	if (CanBuildHouseHere(tile, t->index, {}).Failed()) return false;
	return TownPlotKeepsWaysIn(tile);
}

/**
 * Lays a backyard on @p tile, a plot of @p t that a house would leave with no way in or that would take a neighbour's (DESIGN.md Quarter tiles and
 * backyards). Walkers cross a backyard as open land, so it takes no way in. False when the loaded sets have no backyard that can stand here.
 */
static bool TryBuildTownBackyard(Town *t, TileIndex tile)
{
	const bool above_snowline = _settings_game.game_creation.landscape == LandscapeType::Arctic && IsTileMaxZAbove(tile, HighestSnowLine());
	const HouseZone zone = GetTownRadiusGroup(t, tile);
	static std::vector<HouseID> backyards;
	backyards.clear();
	for (const HouseSpec &hs : HouseSpec::Specs()) {
		if (!IsPeepBackyardHouse(hs.Index()) || !hs.building_flags.Test(BuildingFlag::Size1x1)) continue;
		if (hs.building_flags.Test(BuildingFlag::NotSloped) && !IsTileFlat(tile)) continue;
		if (IsHouseTypeAllowed(hs.Index(), above_snowline, zone).Failed() || IsAnotherHouseTypeAllowedInTown(t, hs.Index()).Failed()) continue;
		if (CheckCanBuildHouse(hs.Index(), t).Failed()) continue;
		backyards.push_back(hs.Index());
	}
	/* Draw only once a backyard can stand here, so a refused plot with none leaves the game's random stream as it was. */
	if (backyards.empty()) return false;
	const uint8_t random_bits = Random();
	std::erase_if(backyards, [&](HouseID house) { return !HouseAllowsConstruction(house, tile, t, random_bits); });
	if (backyards.empty()) return false;

	const HouseID house = backyards[RandomRange(static_cast<uint32_t>(backyards.size()))];
	BuildTownHouse(t, tile, HouseSpec::Get(house), house, random_bits, false, false);
	return true;
}

/**
 * Grows the kind of the zone @p tile lies in, or leaves the plot empty (DESIGN.md Quarter tiles and backyards). Halls stay off the streets the
 * layout lays, and a row plot behind the rows takes a backyard.
 */
static bool TryBuildZoneHouse(Town *t, TileIndex tile, TownExpandModes modes)
{
	if (!modes.Test(TownExpandMode::Buildings) || IsWalkPassageEnd(tile) || InTownKeepOut(tile)) return false;
	if (TownZoneOn(tile)->town != t->index) return false;
	if (CanBuildHouseHere(tile, t->index, {}).Failed()) return false;
	return BuildZoneHouse(t, tile, _town_renewed_area, !_town_renewing, modes);
}

/**
 * Tries to build a house at this tile.
 * @param t The town the house will belong to.
 * @param tile The tile to try building on.
 * @param modes The parts of the town that are being grown.
 * @return false iff no house can be built on this tile.
 */
static bool TryBuildTownHouse(Town *t, TileIndex tile, TownExpandModes modes)
{
	/* A growth step can start a second house beside a new road, and expanding a town calls this directly, so the site cap holds here. */
	if (!_town_renewing && PeepTownSitesFull(t)) return false;

	if (TownZoneAt(tile) != TownZoneKind::None) return TryBuildZoneHouse(t, tile, modes);

	/* forbidden building here by town layout */
	if (!TownLayoutAllowsHouseHere(t, TileArea(tile, 1, 1), modes)) return false;

	/* no house allowed at all, bail out */
	if (CanBuildHouseHere(tile, t->index, {}).Failed()) return false;

	if (TryLayTownPassage(t, tile)) return true;

	if (!TownPlotKeepsWaysIn(tile)) return TryBuildTownBackyard(t, tile);

	bool above_snowline = _settings_game.game_creation.landscape == LandscapeType::Arctic && IsTileMaxZAbove(tile, HighestSnowLine());
	HouseZone zone = GetTownRadiusGroup(t, tile);
	/* Outside the town's inner zones, workplaces thin out faster than homes, so jobs gather in the centre. */
	const bool thin_workplaces = zone < HouseZone::TownInnerSuburb;
	const uint plot_chance = TownPlotChance(t, tile);
	/* Hotels follow the trips the town turns away for full beds, so a town nobody comes to builds none. */
	const uint hotel_share = t->cache.population >= PEEP_GUESTHOUSE_MIN_TOWN_RESIDENTS ? PeepHotelShare(t->index) : 0;
	const bool big_hotels = t->cache.population >= PEEP_HOTEL_MIN_TOWN_RESIDENTS;

	/* bits 0-4 are used
	 * bits 11-15 are used
	 * bits 5-10 are not used. */
	static std::vector<std::pair<HouseID, uint>> probs;
	probs.clear();

	uint probability_max = 0;
	uint64_t hotel_probability = 0;

	/* Generate a list of all possible houses that can be built. */
	for (const auto &hs : HouseSpec::Specs()) {
		if (IsHouseTypeAllowed(hs.Index(), above_snowline, zone).Failed()) continue;
		if (IsAnotherHouseTypeAllowedInTown(t, hs.Index()).Failed()) continue;
		const bool hotel = HouseBeds(&hs) > 0;
		if (hotel && (hotel_share == 0 || (!big_hotels && !hs.building_flags.Test(BuildingFlag::Size1x1)))) continue;

		const bool workplace = HouseResidents(&hs) * 2 < hs.population;
		const uint cur_prob = hs.probability * (thin_workplaces && workplace ? plot_chance : PLOT_CHANCE_MAX);
		probability_max += cur_prob;
		if (hotel) hotel_probability += cur_prob;
		probs.emplace_back(hs.Index(), cur_prob);
	}

	/* Hotels take their share of the draw whatever chance the house set gives them. Where only a hotel fits, the share is the chance of building one. */
	const uint64_t other_probability = probability_max - hotel_probability;
	if (hotel_probability > 0 && other_probability == 0 && RandomRange(PEEP_HOTEL_SHARE_ONE) >= hotel_share) return false;
	if (hotel_probability > 0 && other_probability > 0) {
		const uint64_t hotel_target = std::max<uint64_t>(other_probability * hotel_share / (PEEP_HOTEL_SHARE_ONE - hotel_share), 1);
		probability_max = 0;
		for (auto &[house, prob] : probs) {
			if (prob > 0 && HouseBeds(HouseSpec::Get(house)) > 0) prob = static_cast<uint>(std::max<uint64_t>(prob * hotel_target / hotel_probability, 1));
			probability_max += prob;
		}
	}

	TileIndex base_tile = tile;

	while (probability_max > 0) {
		/* Building a multitile building can change the location of tile.
		 * The building would still be built partially on that tile, but
		 * its northern tile would be elsewhere. However, if the callback
		 * fails we would be basing further work from the changed tile.
		 * So a next 1x1 tile building could be built on the wrong tile. */
		tile = base_tile;

		uint r = RandomRange(probability_max);
		uint i;
		for (i = 0; i < probs.size(); i++) {
			if (probs[i].second > r) break;
			r -= probs[i].second;
		}

		HouseID house = probs[i].first;
		probability_max -= probs[i].second;

		/* remove tested house from the set */
		probs[i] = probs.back();
		probs.pop_back();

		CommandCost ret = CheckCanBuildHouse(house, t);
		if (ret.Failed()) continue;

		tile = FindPlaceForTownHouseAroundTile(tile, t, house, modes);
		if (tile == INVALID_TILE) continue;

		const BuildingFlags house_flags = HouseSpec::Get(house)->building_flags;
		if (house_flags.Any(BUILDING_HAS_2_TILES)) {
			const TileArea house_area(tile, house_flags.Any(BUILDING_2_TILES_X) ? 2 : 1, house_flags.Any(BUILDING_2_TILES_Y) ? 2 : 1);
			if (!PlotKeepsNeighbourWaysIn(house_area, _town_renewed_area)) continue;
		}

		uint8_t random_bits = Random();

		/* Check if GRF allows this house */
		if (!HouseAllowsConstruction(house, tile, t, random_bits)) continue;

		const HouseSpec *hs = HouseSpec::Get(house);
		BuildTownHouse(t, tile, hs, house, random_bits, false, false);
		if (const uint beds = HouseBeds(hs); beds > 0) OnPeepHotelStarted(t->index, beds);
		if (!_town_renewing) OnPeepHouseStarted(t, tile);
		return true;
	}

	return false;
}

/**
 * Place an individual house.
 * @param flags Type of operation.
 * @param tile Tile on which to place the house.
 * @param house The HouseID of the house spec.
 * @param is_protected Whether a player has marked the house as protected from the town upgrading it.
 * @param town_id Town ID, or TownID::Invalid() to pick a town automatically.
 * @param replace Whether to automatically demolish an existing house on this tile, if present.
 * @return Empty cost or an error.
 */
CommandCost CmdPlaceHouse(DoCommandFlags flags, TileIndex tile, HouseID house, bool is_protected, TownID town_id, bool replace)
{
	if (_game_mode != GameMode::Editor && _settings_game.economy.place_houses == PlaceHouses::Forbidden) return CMD_ERROR;

	if (Town::GetNumItems() == 0) return CommandCost(STR_ERROR_MUST_FOUND_TOWN_FIRST);

	if (static_cast<size_t>(house) >= HouseSpec::Specs().size()) return CMD_ERROR;
	const HouseSpec *hs = HouseSpec::Get(house);
	if (!hs->enabled || IsPeepContainerHouse(house)) return CMD_ERROR;

	Town *t;
	if (town_id == TownID::Invalid()) {
		t = ClosestTownFromTile(tile, UINT_MAX);
	} else {
		t = Town::GetIfValid(town_id);
		if (t == nullptr) return CMD_ERROR;
	}

	int max_z = GetTileMaxZ(tile);

	/* Make sure there is no slope? */
	CanBuildHouseHereFlags build_flags{CanBuildHouseHereFlag::IgnoreRoadTypes};
	if (replace) build_flags.Set(CanBuildHouseHereFlag::Replace);
	if (hs->building_flags.Test(BuildingFlag::NotSloped)) build_flags.Set(CanBuildHouseHereFlag::NoSlope);

	CommandCost cost = IsAnotherHouseTypeAllowedInTown(t, house);
	if (!cost.Succeeded()) return cost;

	const uint w = hs->building_flags.Any(BUILDING_2_TILES_X) ? 2 : 1;
	const uint h = hs->building_flags.Any(BUILDING_2_TILES_Y) ? 2 : 1;
	const TileArea ta(tile, w, h);

	cost = CanBuildHouseHere(ta, t->index, max_z, build_flags);
	if (!cost.Succeeded()) return cost;

	if (flags.Test(DoCommandFlag::Execute)) {
		/* If replacing, clear any existing houses first. */
		if (replace) {
			/* As the town's own renewal, so the residents move out rather than wait in containers on the company. */
			AutoRestoreBackup town_company(_current_company, OWNER_TOWN);
			for (TileIndex subtile : ta) {
				if (GetTileType(subtile) == TileType::House) ClearTownHouse(Town::GetByTile(subtile), subtile);
			}
		}

		bool house_completed = _settings_game.economy.place_houses == PlaceHouses::AllowedConstructed;
		BuildTownHouse(t, tile, hs, house, Random(), house_completed, is_protected);
	}

	return CommandCost();
}

/**
 * Construct multiple houses in an area
 * @param flags Type of operation.
 * @param tile End tile of area dragging.
 * @param start_tile Start tile of area dragging.
 * @param house_ids List of HouseID values for house specs.
 * @param is_protected Whether a player has marked the house as protected from the town upgrading it.
 * @param replace Whether we can replace existing houses.
 * @param diagonal Whether to use the Diagonal or Orthogonal tile iterator.
 * @return Empty cost or an error.
 */
CommandCost CmdPlaceHouseArea(DoCommandFlags flags, TileIndex tile, TileIndex start_tile, const HouseIDCmdVector &house_ids, bool is_protected, TownID town_id, bool replace, bool diagonal)
{
	if (start_tile >= Map::Size()) return CMD_ERROR;

	if (_game_mode != GameMode::Editor && _settings_game.economy.place_houses == PlaceHouses::Forbidden) return CMD_ERROR;

	if (Town::GetNumItems() == 0) return CommandCost(STR_ERROR_MUST_FOUND_TOWN_FIRST);

	const std::vector<HouseID> &houses = house_ids.ids;
	if (houses.empty() || houses.size() > HouseIDCmdVector::MAX_HOUSE_IDS) return CMD_ERROR;
	if (std::any_of(houses.begin(), houses.end(), [](HouseID house) { return static_cast<size_t>(house) >= HouseSpec::Specs().size(); })) return CMD_ERROR;

	for (const HouseID &house : houses) {
		const HouseSpec *hs = HouseSpec::Get(house);
		if (!hs->enabled) return CMD_ERROR;

		/* Only allow placing an area of 1x1 houses. */
		if (!hs->building_flags.Test(BuildingFlag::Size1x1)) return CMD_ERROR;
	}

	/* Use the built object limit to rate limit house placement. */
	const Company *c = Company::GetIfValid(_current_company);
	int limit = (c == nullptr ? INT32_MAX : GB(c->build_object_limit, 16, 16));

	CommandCost last_error = CMD_ERROR;
	bool had_success = false;

	SavedRandomSeeds saved_seeds;
	SaveRandomSeeds(&saved_seeds);

	auto guard = scope_guard([&]() {
		if (!flags.Test(DoCommandFlag::Execute)) RestoreRandomSeeds(saved_seeds);
	});

	OrthogonalOrDiagonalTileIterator iter(tile, start_tile, diagonal);
	for (; *iter != INVALID_TILE; ++iter) {
		TileIndex t = *iter;
		const HouseID house = houses.at(RandomRange(static_cast<uint32_t>(houses.size())));
		CommandCost ret = Command<Commands::PlaceHouse>::Do(DoCommandFlags{flags}.Reset(DoCommandFlag::Execute), t, house, is_protected, town_id, replace);

		/* If we've reached the limit, stop building (or testing). */
		if (c != nullptr && limit-- <= 0) break;

		if (ret.Failed()) {
			last_error = std::move(ret);
			continue;
		}

		if (flags.Test(DoCommandFlag::Execute)) Command<Commands::PlaceHouse>::Do(flags, t, house, is_protected, town_id, replace);
		had_success = true;
	}

	return had_success ? CommandCost{} : last_error;
}

void HouseIDCmdVector::Serialise(BufferSerialisationRef buffer) const
{
	buffer.Send_generic_integer(this->ids.size());
	for (HouseID id : this->ids) {
		buffer.Send_generic_integer(id);
	}
}

bool HouseIDCmdVector::Deserialise(DeserialisationBuffer &buffer, StringValidationSettings default_string_validation)
{
	size_t size{};
	buffer.Recv_generic_integer(size);
	if (size > MAX_HOUSE_IDS) return false;
	this->ids.resize(size);
	for (HouseID &id : this->ids) {
		buffer.Recv_generic_integer(id);
	}
	return true;
}

void HouseIDCmdVector::fmt_format_value(struct format_target &buf) const
{
	buf.format("{} ids: [", this->ids.size());
	for (size_t idx = 0; idx < this->ids.size(); idx++) {
		if (idx >= 3) {
			buf.append("...");
			break;
		}
		if (idx > 0) buf.append(", ");
		buf.format("{}", this->ids[idx]);
	}
	buf.push_back(']');
}

/**
 * Update data structures when a house is removed
 * @param tile  Tile of the house
 * @param t     Town owning the house
 * @param house House type
 */
static void DoClearTownHouseHelper(TileIndex tile, Town *t, HouseID house)
{
	assert_tile(IsTileType(tile, TileType::House), tile);
	DecreaseBuildingCount(t, house);
	DoClearSquare(tile);
	OnPeepCouncilHouseTile(tile, false);
	DeleteAnimatedTile(tile);

	DeleteNewGRFInspectWindow(GrfSpecFeature::Houses, tile.base());
}

/**
 * Determines if a given HouseID is part of a multitile house.
 * The given ID is set to the ID of the north tile and the TileDiff to the north tile is returned.
 *
 * @param house Is changed to the HouseID of the north tile of the same house
 * @return TileDiff from the tile of the given HouseID to the north tile
 */
TileIndexDiff GetHouseNorthPart(HouseID &house)
{
	if (house >= 3) { // house id 0,1,2 MUST be single tile houses, or this code breaks.
		if (HouseSpec::Get(house - 1)->building_flags.Test(BuildingFlag::Size2x1)) {
			house--;
			return TileDiffXY(-1, 0);
		} else if (HouseSpec::Get(house - 1)->building_flags.Any(BUILDING_2_TILES_Y)) {
			house--;
			return TileDiffXY(0, -1);
		} else if (HouseSpec::Get(house - 2)->building_flags.Any(BUILDING_HAS_4_TILES)) {
			house -= 2;
			return TileDiffXY(-1, 0);
		} else if (HouseSpec::Get(house - 3)->building_flags.Any(BUILDING_HAS_4_TILES)) {
			house -= 3;
			return TileDiffXY(-1, -1);
		}
	}
	return TileDiffXY(0, 0);
}

/**
 * Clear a town house.
 * @param t The town which owns the house.
 * @param tile The tile to clear.
 */
void ClearTownHouse(Town *t, TileIndex tile)
{
	assert_tile(IsTileType(tile, TileType::House), tile);
	/* Displaced residents get their container homes once the house is gone, or once the command that clears it ends. */
	PeepDisplaceHold displace_hold;

	HouseID house = GetHouseType(tile);

	/* The northernmost tile of the house is the main house. */
	tile += GetHouseNorthPart(house);

	const HouseSpec *hs = HouseSpec::Get(house);

	/* Remove population from the town if the house is finished. An empty home took its population off when its residents left. */
	const bool completed = IsHouseCompleted(tile);
	if (completed) {
		const uint residents = PeepHousePopulation(tile, hs);
		if (residents > 0) ChangePopulation(t, -static_cast<int>(residents));
		OnPeepHouseRemoved(tile);
	}

	t->cache.num_houses--;

	/* Clear flags for houses that only may exist once/town. */
	if (hs->building_flags.Test(BuildingFlag::IsChurch)) {
		t->church_count--;
	} else if (hs->building_flags.Test(BuildingFlag::IsStadium)) {
		t->stadium_count--;
	}

	/* Do the actual clearing of tiles */
	DoClearTownHouseHelper(tile, t, house);
	if (hs->building_flags.Any(BUILDING_2_TILES_Y))   DoClearTownHouseHelper(tile + TileDiffXY(0, 1), t, ++house);
	if (hs->building_flags.Any(BUILDING_2_TILES_X))   DoClearTownHouseHelper(tile + TileDiffXY(1, 0), t, ++house);
	if (hs->building_flags.Any(BUILDING_HAS_4_TILES)) DoClearTownHouseHelper(tile + TileDiffXY(1, 1), t, ++house);

	RemoveNearbyStations(t, tile, hs->building_flags);

	UpdateTownRadius(t);
	if (!completed) OnPeepSiteCleared(t, tile);
}

/**
 * Rename a town (server-only).
 * @param flags type of operation
 * @param town_id town ID to rename
 * @param text the new name or an empty string when resetting to the default
 * @return the cost of this operation or an error
 */
CommandCost CmdRenameTown(DoCommandFlags flags, TownID town_id, const std::string &text)
{
	Town *t = Town::GetIfValid(town_id);
	if (t == nullptr) return CMD_ERROR;

	bool reset = text.empty();

	if (!reset) {
		if (Utf8StringLength(text) >= MAX_LENGTH_TOWN_NAME_CHARS) return CMD_ERROR;
		if (!IsUniqueTownName(text)) return CommandCost(STR_ERROR_NAME_MUST_BE_UNIQUE);
	}

	if (flags.Test(DoCommandFlag::Execute)) {
		t->cached_name.clear();
		if (reset) {
			t->name.clear();
		} else {
			t->name = text;
		}

		t->UpdateVirtCoord();
		InvalidateWindowData(WindowClass::TownDirectory, 0, TDIWD_FORCE_RESORT);
		ClearAllStationCachedNames();
		ClearAllIndustryCachedNames();
		UpdateAllStationVirtCoords();
		MarkWholeScreenDirty(); // Line names hold town names.
	}
	return CommandCost();
}


/**
 * Rename a town (non-admin use).
 * @param flags type of operation
 * @param town_id town ID to rename
 * @param text the new name or an empty string when resetting to the default
 * @return the cost of this operation or an error
 */
CommandCost CmdRenameTownNonAdmin(DoCommandFlags flags, TownID town_id, const std::string &text)
{
	if (_networking && !_settings_game.difficulty.rename_towns_in_multiplayer) return CMD_ERROR;

	return CmdRenameTown(flags, town_id, text);
}

/**
 * Determines the first cargo with a certain town effect
 * @param effect Town effect of interest
 * @return first active cargo slot with that effect
 */
const CargoSpec *FindFirstCargoWithTownAcceptanceEffect(TownAcceptanceEffect effect)
{
	for (const CargoSpec *cs : CargoSpec::Iterate()) {
		if (cs->town_acceptance_effect == effect) return cs;
	}
	return nullptr;
}

/**
 * Change the cargo goal of a town.
 * @param flags Type of operation.
 * @param town_id Town ID to cargo game of.
 * @param tae TownEffect to change the game of.
 * @param goal The new goal value.
 * @return Empty cost or an error.
 */
CommandCost CmdTownCargoGoal(DoCommandFlags flags, TownID town_id, TownAcceptanceEffect tae, uint32_t goal)
{
	if (_current_company != OWNER_DEITY) return CMD_ERROR;

	if (tae < TownAcceptanceEffect::Begin || tae >= TownAcceptanceEffect::End) return CMD_ERROR;

	Town *t = Town::GetIfValid(town_id);
	if (t == nullptr) return CMD_ERROR;

	/* Validate if there is a cargo which is the requested TownAcceptanceEffect */
	const CargoSpec *cargo = FindFirstCargoWithTownAcceptanceEffect(tae);
	if (cargo == nullptr) return CMD_ERROR;

	if (flags.Test(DoCommandFlag::Execute)) {
		t->goal[tae] = goal;
		UpdateTownGrowth(t);
		InvalidateWindowData(WindowClass::TownView, town_id);
	}

	return CommandCost();
}

/**
 * Set a custom text in the Town window.
 * @param flags Type of operation.
 * @param town_id Town ID to change the text of.
 * @param text The new text (empty to remove the text).
 * @return Empty cost or an error.
 */
CommandCost CmdTownSetText(DoCommandFlags flags, TownID town_id, const EncodedString &text)
{
	if (_current_company != OWNER_DEITY) return CMD_ERROR;
	Town *t = Town::GetIfValid(town_id);
	if (t == nullptr) return CMD_ERROR;

	if (flags.Test(DoCommandFlag::Execute)) {
		t->text.clear();
		if (!text.empty()) t->text = text;
		InvalidateWindowData(WindowClass::TownView, town_id);
	}

	return CommandCost();
}

/**
 * Change the growth rate of the town.
 * @param flags Type of operation.
 * @param town_id Town ID to cargo game of.
 * @param growth_rate Amount of days between growth, or TOWN_GROWTH_RATE_NONE, or 0 to reset custom growth rate.
 * @return Empty cost or an error.
 */
CommandCost CmdTownGrowthRate(DoCommandFlags flags, TownID town_id, uint16_t growth_rate)
{
	if (_current_company != OWNER_DEITY) return CMD_ERROR;

	Town *t = Town::GetIfValid(town_id);
	if (t == nullptr) return CMD_ERROR;

	if (flags.Test(DoCommandFlag::Execute)) {
		if (growth_rate == 0) {
			/* Just clear the flag, UpdateTownGrowth will determine a proper growth rate */
			t->flags.Reset(TownFlag::CustomGrowth);
		} else {
			uint old_rate = t->growth_rate;
			if (t->grow_counter >= old_rate) {
				/* This also catches old_rate == 0 */
				t->grow_counter = growth_rate;
			} else {
				/* Scale grow_counter, so half finished houses stay half finished */
				t->grow_counter = t->grow_counter * growth_rate / old_rate;
			}
			t->growth_rate = growth_rate;
			t->flags.Set(TownFlag::CustomGrowth);
		}
		UpdateTownGrowth(t);
		InvalidateWindowData(WindowClass::TownView, town_id);
	}

	return CommandCost();
}

/**
 * Change the rating of a company in a town
 * @param flags Type of operation.
 * @param town_id Town ID to change, bit 16..23 =
 * @param company_id Company ID to change.
 * @param rating New rating of company (signed int16_t).
 * @return Empty cost or an error.
 */
CommandCost CmdTownRating(DoCommandFlags flags, TownID town_id, CompanyID company_id, int16_t rating)
{
	if (_current_company != OWNER_DEITY) return CMD_ERROR;

	Town *t = Town::GetIfValid(town_id);
	if (t == nullptr) return CMD_ERROR;

	if (!Company::IsValidID(company_id)) return CMD_ERROR;

	int16_t new_rating = Clamp(rating, RATING_MINIMUM, RATING_MAXIMUM);
	if (_cheats.town_rating.value) {
		new_rating = RATING_MAXIMUM;
	}
	if (flags.Test(DoCommandFlag::Execute)) {
		t->ratings[company_id] = new_rating;
		ForgetPeepStrandingDebt(town_id, company_id);
		InvalidateWindowData(WindowClass::TownAuthority, town_id);
	}

	return CommandCost();
}

/**
 * Expand a town (scenario editor only).
 * @param flags Type of operation.
 * @param town_id Town ID to expand.
 * @param modes The parts of the town that are being grown.
 * @param grow_amount Amount to grow, or 0 to grow a random size up to the current amount of houses.
 * @return Empty cost or an error.
 */
CommandCost CmdExpandTown(DoCommandFlags flags, TownID town_id, uint32_t grow_amount, TownExpandModes modes)
{
	if (_game_mode != GameMode::Editor && _current_company != OWNER_DEITY) return CMD_ERROR;
	if (modes.None()) return CMD_ERROR;
	Town *t = Town::GetIfValid(town_id);
	if (t == nullptr) return CMD_ERROR;

	if (flags.Test(DoCommandFlag::Execute)) {
		/* The more houses, the faster we grow */
		if (grow_amount == 0) {
			uint amount = RandomRange(ClampTo<uint16_t>(t->cache.num_houses / 10)) + 3;
			t->cache.num_houses += amount;
			UpdateTownRadius(t);

			uint n = amount * 10;
			do GrowTown(t, modes); while (--n);

			t->cache.num_houses -= amount;
		} else {
			for (; grow_amount > 0; grow_amount--) {
				/* Try several times to grow, as we are really suppose to grow */
				for (uint i = 0; i < 25; i++) if (GrowTown(t, modes)) break;
			}
		}
		UpdateTownRadius(t);

		UpdateTownMaxPass(t);
	}

	return CommandCost();
}

/**
 * Delete a town (scenario editor or worldgen only).
 * @param flags Type of operation.
 * @param town_id Town ID to delete.
 * @return Empty cost or an error.
 */
CommandCost CmdDeleteTown(DoCommandFlags flags, TownID town_id)
{
	if (_game_mode != GameMode::Editor && !_generating_world) return CMD_ERROR;
	Town *t = Town::GetIfValid(town_id);
	if (t == nullptr) return CMD_ERROR;

	/* Stations refer to towns. */
	for (const Station *st : Station::Iterate()) {
		if (st->town == t) {
			/* Non-oil rig stations are always a problem. */
			if (!st->facilities.Test(StationFacility::Airport) || st->airport.type != AT_OILRIG) return CMD_ERROR;
			/* We can only automatically delete oil rigs *if* there's no vehicle on them. */
			CommandCost ret = Command<Commands::LandscapeClear>::Do(flags, st->airport.tile);
			if (ret.Failed()) return ret;
		}
	}

	/* Waypoints refer to towns. */
	for (const Waypoint *wp : Waypoint::Iterate()) {
		if (wp->town == t) return CMD_ERROR;
	}

	/* Depots refer to towns. */
	for (const Depot *d : Depot::Iterate()) {
		if (d->town == t) return CMD_ERROR;
	}

	/* Check all tiles for town ownership. First check for bridge tiles, as
	 * these do not directly have an owner so we need to check adjacent
	 * tiles. This won't work correctly in the same loop if the adjacent
	 * tile was already deleted earlier in the loop. */
	for (TileIndex current_tile{0}; current_tile < Map::Size(); ++current_tile) {
		if (IsTileType(current_tile, TileType::TunnelBridge) && TestTownOwnsBridge(current_tile, t)) {
			CommandCost ret = Command<Commands::LandscapeClear>::Do(flags, current_tile);
			if (ret.Failed()) return ret;
		}
	}

	/* Check all remaining tiles for town ownership. */
	for (TileIndex current_tile{0}; current_tile < Map::Size(); ++current_tile) {
		bool try_clear = false;
		switch (GetTileType(current_tile)) {
			case TileType::Road:
				try_clear = HasTownOwnedRoad(current_tile) && GetTownIndex(current_tile) == t->index;
				break;

			case TileType::House:
				try_clear = GetTownIndex(current_tile) == t->index;
				break;

			case TileType::Industry:
				try_clear = Industry::GetByTile(current_tile)->town == t;
				break;

			case TileType::Object:
				if (Town::GetNumItems() == 1) {
					/* No towns will be left, remove it! */
					try_clear = true;
				} else {
					Object *o = Object::GetByTile(current_tile);
					if (o->town == t) {
						if (o->type == OBJECT_STATUE || o->type == OBJECT_FOOTPATH) {
							/* Statue or footpath... always remove. */
							try_clear = true;
						} else {
							/* Tell to find a new town. */
							if (flags.Test(DoCommandFlag::Execute)) o->town = nullptr;
						}
					}
				}
				break;

			default:
				break;
		}
		if (try_clear) {
			CommandCost ret = Command<Commands::LandscapeClear>::Do(flags, current_tile);
			if (ret.Failed()) return ret;
		}
	}

	/* The town destructor will delete the other things related to the town. */
	if (flags.Test(DoCommandFlag::Execute)) {
		_town_kdtree.Remove(t->index);
		if (_viewport_sign_kdtree_valid && t->cache.sign.kdtree_valid()) _viewport_sign_kdtree.Remove(ViewportSignKdtreeItem::MakeTown(t->index));
		RemoveTownDistrictSigns(t);
		delete t;
	}

	return CommandCost();
}

/**
 * Override a town setting
 * @param flags type of operation
 * @param town town to do the action at
 * @param setting what setting to change
 * @param is_override whether to override the value, or use the default
 * @param value the value to apply, if is_override is true
 * @return the cost of this operation or an error
 */
CommandCost CmdOverrideTownSetting(DoCommandFlags flags, TownID town, TownSettingOverrideFlags setting, bool is_override, uint8_t value)
{
	Town *t = Town::GetIfValid(town);
	if (t == nullptr) return CMD_ERROR;

	switch (setting) {
		case TSOF_OVERRIDE_GROWTH:
		case TSOF_OVERRIDE_BUILD_ROADS:
		case TSOF_OVERRIDE_BUILD_LEVEL_CROSSINGS:
		case TSOF_OVERRIDE_BUILD_BRIDGES:
			if (is_override && value != 0 && value != 1) return CMD_ERROR;
			break;
		case TSOF_OVERRIDE_BUILD_TUNNELS:
			if (is_override && value >= TTM_END) return CMD_ERROR;
			break;
		case TSOF_OVERRIDE_BUILD_INCLINED_ROADS:
			if (is_override && value > 8) return CMD_ERROR;
			break;
		default:
			return CMD_ERROR;
	}

	if (flags.Test(DoCommandFlag::Execute)) {
		AssignBit(t->override_flags, setting, is_override);
		if (is_override) {
			switch (setting) {
				case TSOF_OVERRIDE_GROWTH:
				case TSOF_OVERRIDE_BUILD_ROADS:
				case TSOF_OVERRIDE_BUILD_LEVEL_CROSSINGS:
				case TSOF_OVERRIDE_BUILD_BRIDGES:
					AssignBit(t->override_values, setting, value & 1);
					break;
				case TSOF_OVERRIDE_BUILD_TUNNELS:
					t->build_tunnels = (TownTunnelMode)value;
					break;
				case TSOF_OVERRIDE_BUILD_INCLINED_ROADS:
					t->max_road_slope = value;
					break;
				default:
					NOT_REACHED();
			}
		}
		SetWindowDirty(WindowClass::TownSettings, town);
		if (setting == TSOF_OVERRIDE_GROWTH) UpdateTownGrowth(t);
	}

	return CommandCost();
}

/**
 * Override a town setting (non-admin use)
 * @param flags type of operation
 * @param town town to do the action at
 * @param setting what setting to change
 * @param is_override whether to override the value, or use the default
 * @param value the value to apply, if is_override is true
 * @return the cost of this operation or an error
 */
CommandCost CmdOverrideTownSettingNonAdmin(DoCommandFlags flags, TownID town, TownSettingOverrideFlags setting, bool is_override, uint8_t value)
{
	if (_networking && !_settings_game.difficulty.override_town_settings_in_multiplayer) return CMD_ERROR;

	return CmdOverrideTownSetting(flags, town, setting, is_override, value);
}

template <typename Func>
static void ForAllStationsNearTown(const Town *t, Func func)
{
	/* Ideally the search radius should be close to the actual town zone 0 radius.
	 * The true radius is not stored or calculated anywhere, only the squared radius. */
	/* The efficiency of this search might be improved for large towns and many stations on the map,
	 * by using an integer square root approximation giving a value not less than the true square root. */
	uint search_radius = t->cache.squared_town_zone_radius[to_underlying(HouseZone::TownEdge)] / 2;
	ForAllStationsRadius(t->xy, search_radius, [&](const Station * st) {
		if (DistanceSquare(st->xy, t->xy) <= t->cache.squared_town_zone_radius[to_underlying(HouseZone::TownEdge)]) {
			func(st);
		}
	});
}

TownStationCompanies GetTownStationCompanies(const Town *t)
{
	TownStationCompanies companies;
	ForAllStationsNearTown(t, [&](const Station *st) {
		if (!Company::IsValidID(st->owner)) return;
		companies.present.Set(st->owner);
		if (st->time_since_load <= 20 || st->time_since_unload <= 20) companies.active.Set(st->owner);
	});
	AddTownAirportNoise(t, companies);
	return companies;
}

/**
 * Monthly callback to update town and station ratings.
 * @param t The town to update.
 */
static void UpdateTownRating(Town *t)
{
	if (_cheats.town_rating.value) return;

	if (PeepsMakePassengers(PeepCargo())) {
		const TownStationCompanies companies = GetTownStationCompanies(t);
		/* A town hears an airport's planes over its homes even when the company has no station in it. */
		t->have_ratings.Set(companies.heard);
		UpdatePeepTownRating(t, companies);
		t->UpdateVirtCoord(true);
		SetWindowDirty(WindowClass::TownAuthority, t->index);
		return;
	}

	/* Increase company ratings if they're low */
	for (const Company *c : Company::Iterate()) {
		if (t->ratings[c->index] < RATING_GROWTH_MAXIMUM) {
			t->ratings[c->index] = std::min((int)RATING_GROWTH_MAXIMUM, t->ratings[c->index] + RATING_GROWTH_UP_STEP);
		}
	}

	ForAllStationsNearTown(t, [&](const Station *st) {
		if (st->time_since_load <= 20 || st->time_since_unload <= 20) {
			if (Company::IsValidID(st->owner)) {
				int new_rating = t->ratings[st->owner] + RATING_STATION_UP_STEP;
				t->ratings[st->owner] = std::min<int>(new_rating, INT16_MAX); // do not let it overflow
			}
		} else {
			if (Company::IsValidID(st->owner)) {
				int new_rating = t->ratings[st->owner] + RATING_STATION_DOWN_STEP;
				t->ratings[st->owner] = std::max(new_rating, INT16_MIN);
			}
		}
	});

	/* clamp all ratings to valid values */
	for (uint i = 0; i < MAX_COMPANIES; i++) {
		t->ratings[i] = Clamp(t->ratings[i], RATING_MINIMUM, RATING_MAXIMUM);
	}

	t->UpdateVirtCoord(true);
	SetWindowDirty(WindowClass::TownAuthority, t->index);
}


/**
 * Updates town grow counter after growth rate change.
 * Preserves relative house building progress whenever it can.
 * @param t The town to calculate grow counter for
 * @param prev_growth_rate Town growth rate before it changed (one that was used with grow counter to be updated)
 */
static void UpdateTownGrowCounter(Town *t, uint16_t prev_growth_rate)
{
	if (t->growth_rate == TOWN_GROWTH_RATE_NONE || t->IsTownGrowthDisabledByOverride()) return;
	if (prev_growth_rate == TOWN_GROWTH_RATE_NONE) {
		t->grow_counter = std::min<uint16_t>(t->growth_rate, t->grow_counter);
		return;
	}
	t->grow_counter = RoundDivSU((uint32_t)t->grow_counter * (t->growth_rate + 1), prev_growth_rate + 1);
}

/**
 * Calculates amount of active stations in the range of town (HZB_TOWN_EDGE).
 * @param t The town to calculate stations for
 * @returns Amount of active stations
 */
static int CountActiveStations(Town *t)
{
	int n = 0;
	ForAllStationsNearTown(t, [&](const Station * st) {
		if (st->time_since_load <= 20 || st->time_since_unload <= 20) {
			n++;
		}
	});
	return n;
}

/**
 * Calculates town growth rate in normal conditions (custom growth rate not set).
 * If town growth speed is set to None(0) returns the same rate as if it was Normal(2).
 * @param t The town to calculate growth rate for
 * @returns Calculated growth rate
 */
static uint GetNormalGrowthRate(Town *t)
{
	/**
	 * Note:
	 * Unserviced+unfunded towns get an additional malus in UpdateTownGrowth(),
	 * so the "320" is actually not better than the "420".
	 */
	static const uint16_t _grow_count_values[2][6] = {
		{ 120, 120, 120, 100,  80,  60 }, // Fund new buildings has been activated
		{ 320, 420, 300, 220, 160, 100 }  // Normal values
	};

	int n = CountActiveStations(t);
	uint16_t m = _grow_count_values[t->fund_buildings_months != 0 ? 0 : 1][std::min(n, 5)];

	int growth_multiplier;
	if (_settings_game.economy.town_growth_rate == 0) {
		growth_multiplier = 1;
	} else if (_settings_game.economy.town_growth_rate > 0) {
		growth_multiplier = _settings_game.economy.town_growth_rate - 1;
	} else {
		growth_multiplier = _settings_game.economy.town_growth_rate;
	}

	if (growth_multiplier < 0) {
		m <<= (-growth_multiplier);
	} else {
		m >>= growth_multiplier;
	}
	if (t->larger_town) m /= 2;

	if (_settings_game.economy.town_growth_cargo_transported > 0) {
		/* The standard growth rate here is proportional to 1/m.
		 * town_growth_cargo_transported percent of the growth rate is multiplied by the proportion of town cargoes transported.
		 * The growth rate can only be decreased by this setting, not increased.
		 */
		uint32_t inverse_m = UINT32_MAX / m;

		uint32_t cargo_ratio_fix16 = 0;
		for (auto tpe : {TownProductionEffect::Passengers, TownProductionEffect::Mail}) {
			uint32_t old_max = 0;
			uint32_t old_act = 0;
			for (CargoType cid : CargoSpec::town_production_cargo_mask[tpe]) {
				auto it = t->GetCargoSupplied(cid);
				if (it != std::end(t->supplied)) {
					old_max += it->history[LAST_MONTH].production;
					old_act += it->history[LAST_MONTH].transported;
				}
			}
			cargo_ratio_fix16 += old_max ? ((uint64_t) (old_act << 15)) / old_max : 1 << 15;
		}

		uint64_t cargo_dependant_part = (((uint64_t) cargo_ratio_fix16) * ((uint64_t) inverse_m) * _settings_game.economy.town_growth_cargo_transported) >> 16;
		uint64_t non_cargo_dependant_part = ((uint64_t) inverse_m) * (100 - _settings_game.economy.town_growth_cargo_transported);
		uint64_t total = (cargo_dependant_part + non_cargo_dependant_part);
		if (total == 0) {
			t->flags.Reset(TownFlag::IsGrowing);
			return UINT16_MAX;
		}
		m = ((uint64_t) UINT32_MAX * 100) / total;
	}

	return TownTicksToGameTicks(m / (t->cache.num_houses / 50 + 1));
}

/**
 * Updates town growth rate.
 * @param t The town to update growth rate for
 */
static void UpdateTownGrowthRate(Town *t)
{
	if (t->flags.Test(TownFlag::CustomGrowth)) return;
	if (t->IsTownGrowthDisabledByOverride()) return;
	uint old_rate = t->growth_rate;
	t->growth_rate = GetNormalGrowthRate(t);
	UpdateTownGrowCounter(t, old_rate);
	SetWindowDirty(WindowClass::TownView, t->index);
}

/**
 * Updates town growth state (whether it is growing or not).
 * @param t The town to update growth for
 */
static void UpdateTownGrowth(Town *t)
{
	auto guard = scope_guard([t]() {
		SetWindowDirty(WindowClass::TownView, t->index);
	});

	t->flags.Set(TownFlag::IsGrowing);
	UpdateTownGrowthRate(t);
	if (!t->flags.Test(TownFlag::IsGrowing)) return;

	t->flags.Reset(TownFlag::IsGrowing);

	if (t->IsTownGrowthDisabledByOverride()) return;

	if (_settings_game.economy.town_growth_rate == 0 && t->fund_buildings_months == 0) return;

	if (t->fund_buildings_months == 0) {
		/* Check if all goals are reached for this town to grow (given we are not funding it) */
		for (TownAcceptanceEffect i : EnumRange(TownAcceptanceEffect::End)) {
			switch (t->goal[i]) {
				case TOWN_GROWTH_WINTER:
					if (TileHeight(t->xy) >= GetSnowLine() && t->received[i].old_act == 0 && t->cache.population > 90) return;
					break;
				case TOWN_GROWTH_DESERT:
					if (GetTropicZone(t->xy) == TropicZone::Desert && t->received[i].old_act == 0 && t->cache.population > 60) return;
					break;
				default:
					if (t->goal[i] > t->received[i].old_act) return;
					break;
			}
		}
	}

	if (t->flags.Test(TownFlag::CustomGrowth)) {
		if (t->growth_rate != TOWN_GROWTH_RATE_NONE) t->flags.Set(TownFlag::IsGrowing);
		return;
	}

	if (t->fund_buildings_months == 0 && CountActiveStations(t) == 0 && !PeepGrowthTested(t->index) && !Chance16(1, 12)) return;

	t->flags.Set(TownFlag::IsGrowing);
}

/**
 * Return the town closest to the given tile within \a threshold.
 * @param tile      Starting point of the search.
 * @param threshold Biggest allowed distance to the town.
 * @return Closest town to \a tile within \a threshold, or \c nullptr if there is no such town.
 *
 * @note This function only uses distance, the #ClosestTownFromTile function also takes town ownership into account.
 */
Town *CalcClosestTownFromTile(TileIndex tile, uint threshold)
{
	if (Town::GetNumItems() == 0) return nullptr;

	TownID tid = _town_kdtree.FindNearest(TileX(tile), TileY(tile));
	Town *town = Town::Get(tid);
	if (threshold == UINT_MAX || DistanceManhattan(tile, town->xy) < threshold) return town;
	return nullptr;
}

/**
 * Return the town closest (in distance or ownership) to a given tile, within a given threshold.
 * @param tile      Starting point of the search.
 * @param threshold Biggest allowed distance to the town.
 * @return Closest town to \a tile within \a threshold, or \c nullptr if there is no such town.
 *
 * @note If you only care about distance, you can use the #CalcClosestTownFromTile function.
 */
Town *ClosestTownFromTile(TileIndex tile, uint threshold)
{
	switch (GetTileType(tile)) {
		case TileType::Road:
			if (IsRoadDepot(tile)) return CalcClosestTownFromTile(tile, threshold);

			if (!HasTownOwnedRoad(tile)) {
				TownID tid = GetTownIndex(tile);

				if (tid == TownID::Invalid()) {
					/* in the case we are generating "many random towns", this value may be TownID::Invalid() */
					if (_generating_world) return CalcClosestTownFromTile(tile, threshold);
					assert(Town::GetNumItems() == 0);
					return nullptr;
				}

				assert(Town::IsValidID(tid));
				Town *town = Town::Get(tid);

				if (threshold != UINT_MAX && DistanceManhattan(tile, town->xy) >= threshold) town = nullptr;

				return town;
			}
			[[fallthrough]];

		case TileType::House:
			return Town::GetByTile(tile);

		default:
			return CalcClosestTownFromTile(tile, threshold);
	}
}

static bool _town_rating_test = false; ///< If \c true, town rating is in test-mode.
static robin_hood::unordered_flat_map<const Town *, int> _town_test_ratings; ///< Map of towns to modified ratings, while in town rating test-mode.

/**
 * Switch the town rating to test-mode, to allow commands to be tested without affecting current ratings.
 * The function is safe to use in nested calls.
 * @param mode Test mode switch (\c true means go to test-mode, \c false means leave test-mode).
 */
void SetTownRatingTestMode(bool mode)
{
	static int ref_count = 0; // Number of times test-mode is switched on.
	if (mode) {
		if (ref_count == 0) {
			_town_test_ratings.clear();
		}
		ref_count++;
	} else {
		assert(ref_count > 0);
		ref_count--;
	}
	_town_rating_test = !(ref_count == 0);
}

/**
 * Get the rating of a town for the #_current_company.
 * @param t Town to get the rating from.
 * @return Rating of the current company in the given town.
 */
static int GetRating(const Town *t)
{
	if (_town_rating_test) {
		auto it = _town_test_ratings.find(t);
		if (it != _town_test_ratings.end()) {
			return it->second;
		}
	}
	return t->ratings[_current_company];
}

/**
 * Changes town rating of the current company
 * @param t Town to affect
 * @param add Value to add
 * @param max Minimum (add < 0) resp. maximum (add > 0) rating that should be achievable with this change.
 * @param flags Command flags, especially DoCommandFlag::NoModifyTownRating is tested
 */
void ChangeTownRating(Town *t, int add, int max, DoCommandFlags flags)
{
	/* if magic_bulldozer cheat is active, town doesn't penalize for removing stuff */
	if (t == nullptr || flags.Test(DoCommandFlag::NoModifyTownRating) ||
			!Company::IsValidID(_current_company) ||
			((_cheats.magic_bulldozer.value || _cheats.town_rating.value) && add < 0)) {
		return;
	}

	const int prev_rating = GetRating(t);
	int rating = prev_rating;
	if (_cheats.town_rating.value) {
		rating = RATING_MAXIMUM;
	} else if (add < 0) {
		if (rating > max) {
			rating += add;
			if (rating < max) rating = max;
		}
	} else {
		if (rating < max) {
			rating += add;
			if (rating > max) rating = max;
		}
	}
	if (_town_rating_test) {
		_town_test_ratings[t] = rating;
	} else {
		if (_local_company == _current_company && (!t->have_ratings.Test(_current_company) || ((prev_rating > 0) != (rating > 0)))) {
			ZoningTownAuthorityRatingChange();
		}
		t->have_ratings.Set(_current_company);
		t->ratings[_current_company] = rating;
		t->UpdateVirtCoord();
		SetWindowDirty(WindowClass::TownAuthority, t->index);
	}
}


void UpdateAllTownRatings()
{
	if (_cheats.town_rating.value) {
		for (Town *t : Town::Iterate()) {
			if (Company::IsValidID(_local_company) && t->have_ratings.Test(_local_company) && t->ratings[_local_company] <= 0) {
				ZoningTownAuthorityRatingChange();
			}
			for (CompanyID c : t->have_ratings.IterateSetBits()) {
				t->ratings[c] = RATING_MAXIMUM;
			}
			if (t->have_ratings.Any()) {
				t->UpdateVirtCoord();
				SetWindowDirty(WindowClass::TownAuthority, t->index);
			}
		}
	}
}

/**
 * Sum history for town supplied cargo.
 * @param history History to be summed.
 * @return Summary data.
 */
template <>
Town::SuppliedHistory SumHistory(std::span<const Town::SuppliedHistory> history)
{
	uint32_t production = std::accumulate(std::begin(history), std::end(history), 0, [](uint32_t r, const auto &s) { return r + s.production; });
	uint32_t transported = std::accumulate(std::begin(history), std::end(history), 0, [](uint32_t r, const auto &s) { return r + s.transported; });
	uint32_t count = static_cast<uint32_t>(std::size(history));
	return {.production = production / count, .transported = transported / count};
}

/**
 * Sum history for town accepted cargo.
 * @param history History to be summed.
 * @return Summary data.
 */
template <>
Town::AcceptedHistory SumHistory(std::span<const Town::AcceptedHistory> history)
{
	uint64_t accepted = std::accumulate(std::begin(history), std::end(history), 0, [](uint64_t r, const auto &s) { return r + s.accepted; });
	auto count = std::size(history);
	return {.accepted = ClampTo<uint32_t>(accepted / count)};
}

void TownsMonthlyLoop()
{
	std::vector<uint32_t> town_jobs = PeepJobsByTown();
	for (Town *t : Town::Iterate()) {
		/* Check for active town actions and decrement their counters. */
		if (t->road_build_months != 0) t->road_build_months--;
		if (t->fund_buildings_months != 0) t->fund_buildings_months--;

		if (t->exclusive_counter != 0) {
			if (--t->exclusive_counter == 0) t->exclusivity = CompanyID::Invalid();
		}

		/* Check for active failed bribe cooloff periods and decrement them. */
		for (const Company *c : Company::Iterate()) {
			if (t->unwanted[c->index] > 0) t->unwanted[c->index]--;
		}

		UpdateValidHistory(t->valid_history, HISTORY_YEAR, EconTime::CurMonth());

		/* Update cargo statistics. */
		for (auto &s : t->supplied) RotateHistory(s.history, t->valid_history, HISTORY_YEAR, EconTime::CurMonth());
		for (auto &a : t->accepted) RotateHistory(a.history, t->valid_history, HISTORY_YEAR, EconTime::CurMonth());
		for (auto &received : t->received) received.NewMonth();

		UpdateTownGrowth(t);
		UpdateTownRating(t);
		BuildMonthlyStore(t, town_jobs[t->index.base()]);
		{
			AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
			LayDueTownZones(t);
			TendPromenade(t);
		}
		ReviewPeepCouncil(t);

		SetWindowDirty(WindowClass::TownView, t->index);
	}
	EndPeepCouncilMonth();
}

void TownsYearlyLoop()
{
	/* Increment house ages */
	for (TileIndex t(0); t < Map::Size(); t++) {
		if (!IsTileType(t, TileType::House)) continue;
		IncrementHouseAge(t);
	}
}

/** @copydoc TerraformTileProc */
static CommandCost TerraformTile_Town(TileIndex tile, DoCommandFlags flags, int z_new, Slope tileh_new)
{
	if (AutoslopeEnabled()) {
		HouseID house = GetHouseType(tile);
		GetHouseNorthPart(house); // modifies house to the ID of the north tile
		const HouseSpec *hs = HouseSpec::Get(house);

		/* Here we differ from TTDP by checking BuildingFlag::NotSloped */
		if (!hs->building_flags.Test(BuildingFlag::NotSloped) && !IsSteepSlope(tileh_new) &&
				(GetTileMaxZ(tile) == z_new + GetSlopeMaxZ(tileh_new))) {
			bool allow_terraform = true;

			/* Call the autosloping callback per tile, not for the whole building at once. */
			house = GetHouseType(tile);
			hs = HouseSpec::Get(house);
			if (hs->callback_mask.Test(HouseCallbackMask::Autoslope)) {
				/* If the callback fails, allow autoslope. */
				uint16_t res = GetHouseCallback(CBID_HOUSE_AUTOSLOPE, 0, 0, house, Town::GetByTile(tile), tile);
				if (res != CALLBACK_FAILED && ConvertBooleanCallback(hs->grf_prop.grffile, CBID_HOUSE_AUTOSLOPE, res)) allow_terraform = false;
			}

			if (allow_terraform) return CommandCost(ExpensesType::Construction, _price[Price::BuildFoundation]);
		}
	}

	return Command<Commands::LandscapeClear>::Do(flags, tile);
}

void UpdateTownGrowthForAllTowns()
{
	for (Town *t : Town::Iterate()) {
		UpdateTownGrowth(t);
	}
	SetWindowClassesDirty(WindowClass::TownAuthority);
}

/** TileTypeProcs definitions for TileType::Town tiles. */
extern const TileTypeProcs _tile_type_town_procs = {
	.draw_tile_proc = DrawTile_Town,
	.get_slope_pixel_z_proc = GetSlopePixelZ_Town,
	.clear_tile_proc = ClearTile_Town,
	.add_accepted_cargo_proc = AddAcceptedCargo_Town,
	.get_tile_desc_proc = GetTileDesc_Town,
	.animate_tile_proc = AnimateTile_Town,
	.tile_loop_proc = TileLoop_Town,
	.add_produced_cargo_proc = AddProducedCargo_Town,
	.get_foundation_proc = GetFoundation_Town,
	.terraform_tile_proc = TerraformTile_Town,
};

std::span<const DrawBuildingsTileStruct> GetTownDrawTileData()
{
	return _town_draw_tile_data;
}
