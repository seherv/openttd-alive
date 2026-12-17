/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file industry_cmd.cpp Handling of industry tiles. */

#include "stdafx.h"
#include "misc/history_type.hpp"
#include "misc/history_func.hpp"
#include "clear_map.h"
#include "fields_map.h"
#include "industry.h"
#include "industry_fields.h"
#include "industry_growth.h"
#include "industry_site.h"
#include "industry_trial.h"
#include "industry_sizes.h"
#include "road_func.h"
#include "station_base.h"
#include "landscape.h"
#include "landscape_cmd.h"
#include "viewport_func.h"
#include "command_func.h"
#include "town.h"
#include "news_func.h"
#include "cheat_type.h"
#include "company_base.h"
#include "genworld.h"
#include "tree_map.h"
#include "tunnel_map.h"
#include "newgrf_cargo.h"
#include "newgrf_debug.h"
#include "newgrf_industrytiles.h"
#include "autoslope.h"
#include "water.h"
#include "water_depth.h"
#include "strings_func.h"
#include "window_func.h"
#include "date_func.h"
#include "vehicle_func.h"
#include "sound_func.h"
#include "animated_tile_func.h"
#include "effectvehicle_func.h"
#include "effectvehicle_base.h"
#include "ai/ai.hpp"
#include "core/pool_func.hpp"
#include "ship_depth.h"
#include "subsidy_func.h"
#include "core/backup_type.hpp"
#include "object_base.h"
#include "game/game.hpp"
#include "error.h"
#include "string_func.h"
#include "event_logs.h"
#include "core/container_func.hpp"
#include "terraform_cmd.h"
#include "map_func.h"
#include "tile_cmd.h"
#include "script/api/script_event_types.hpp"
#include "peeps/peep.h"
#include "peeps/peep_companyship.h"
#include "peeps/peep_walker.h"
#include "worldgen/industry_regions.h"

#include "table/strings.h"
#include "table/industry_land.h"
#include "table/build_industry.h"

#include <chrono>

#include "safeguards.h"

IndustryPool _industry_pool("Industry");
INSTANTIATE_POOL_METHODS(Industry)

void ShowIndustryViewWindow(IndustryID industry);
void BuildOilRig(TileIndex tile);

static uint8_t _industry_sound_ctr;
static TileIndex _industry_sound_tile;

std::array<std::vector<IndustryLocationCacheEntry>, NUM_INDUSTRYTYPES> Industry::industries;

IndustrySpec _industry_specs[NUM_INDUSTRYTYPES];
IndustryTileSpec _industry_tile_specs[NUM_INDUSTRYTILES];
IndustryBuildData _industry_builder; ///< In-game manager of industries.

static int WhoCanServiceIndustry(Industry *ind);

/**
 * This function initialize the spec arrays of both
 * industry and industry tiles.
 * It adjusts the enabling of the industry too, based on climate availability.
 * This will allow for clearer testings
 */
void ResetIndustries()
{
	auto industry_insert = std::copy(std::begin(_origin_industry_specs), std::end(_origin_industry_specs), std::begin(_industry_specs));
	std::fill(industry_insert, std::end(_industry_specs), IndustrySpec{});

	/* Enable only the current climate industries */
	for (auto it = std::begin(_industry_specs); it != industry_insert; ++it) {
		it->enabled = it->climate_availability.Test(_settings_game.game_creation.landscape);
	}

	auto industry_tile_insert = std::copy(std::begin(_origin_industry_tile_specs), std::end(_origin_industry_tile_specs), std::begin(_industry_tile_specs));
	std::fill(industry_tile_insert, std::end(_industry_tile_specs), IndustryTileSpec{});

	/* Reset any overrides that have been set. */
	_industile_mngr.ResetOverride();
	_industry_mngr.ResetOverride();
}

/**
 * Retrieve the type for this industry.  Although it is accessed by a tile,
 * it will return the general type of industry, and not the sprite index
 * as would do GetIndustryGfx.
 * @param tile that is queried
 * @pre IsTileType(tile, TileType::Industry)
 * @return general type for this industry, as defined in industry.h
 */
IndustryType GetIndustryType(TileIndex tile)
{
	assert_tile(IsTileType(tile, TileType::Industry), tile);

	const Industry *ind = Industry::GetByTile(tile);
	assert(ind != nullptr);
	return ind->type;
}

/**
 * Accessor for array _industry_specs.
 * This will ensure at once : proper access and
 * not allowing modifications of it.
 * @param thistype of industry (which is the index in _industry_specs)
 * @pre thistype < NUM_INDUSTRYTYPES
 * @return a pointer to the corresponding industry spec
 */
const IndustrySpec *GetIndustrySpec(IndustryType thistype)
{
	assert(thistype < NUM_INDUSTRYTYPES);
	return &_industry_specs[thistype];
}

/**
 * Accessor for array _industry_tile_specs.
 * This will ensure at once : proper access and
 * not allowing modifications of it.
 * @param gfx of industrytile (which is the index in _industry_tile_specs)
 * @pre gfx < INVALID_INDUSTRYTILE
 * @return a pointer to the corresponding industrytile spec
 */
const IndustryTileSpec *GetIndustryTileSpec(IndustryGfx gfx)
{
	assert(gfx < NUM_INDUSTRYTILES);
	return &_industry_tile_specs[gfx];
}

Industry::~Industry()
{
	if (CleaningPool()) return;

	/* Industry can also be destroyed when not fully initialized.
	 * This means that we do not have to clear tiles either.
	 * Also we must not decrement industry counts in that case. */
	if (this->location.w == 0) return;

	OnPeepIndustryRemoved(this);

	const bool has_neutral_station = this->neutral_station != nullptr;

	for (TileIndex tile_cur : this->location) {
		if (IsTileType(tile_cur, TileType::Industry)) {
			if (GetIndustryIndex(tile_cur) == this->index) {
				DeleteNewGRFInspectWindow(GrfSpecFeature::IndustryTiles, tile_cur.base());

				/* MakeWaterKeepingClass() can also handle 'land' */
				MakeWaterKeepingClass(tile_cur, OWNER_NONE);
			}
		} else if (IsTileType(tile_cur, TileType::Station) && IsOilRig(tile_cur)) {
			DeleteOilRig(tile_cur);
		}
	}

	if (has_neutral_station) {
		/* Remove possible docking tiles */
		for (TileIndex tile_cur : this->location) {
			ClearDockingTilesCheckingNeighbours(tile_cur);
		}
	}

	if (IsFieldFarm(this)) {
		/* Remove the farmland and convert it to regular tiles over time. */
		for (TileIndex tile_cur : FarmBox(this)) {
			if (IsTileType(tile_cur, TileType::Fields) && GetIndustryIndexOfField(tile_cur) == this->index) {
				SetIndustryIndexOfField(tile_cur, IndustryID::Invalid());
			}
		}
	}

	/* don't let any disaster vehicle target invalid industry */
	ReleaseDisastersTargetingIndustry(this->index);

	/* Clear the persistent storage. */
	delete this->psa;

	this->RemoveFromLocationCache();

	DeleteIndustryNews(this->index);
	CloseWindowById(WindowClass::IndustryView, this->index);
	CloseWindowById(WindowClass::IndustryProductionGraph, this->index);
	DeleteNewGRFInspectWindow(GrfSpecFeature::Industries, this->index.base());

	Source src = Source::Make<SourceType::Industry>(this->index);
	DeleteSubsidyWith(src);
	CargoPacket::InvalidateAllFrom(src);

	for (Station *st : this->stations_near) {
		st->RemoveIndustryToDeliver(this);
	}

	if (_game_mode == GameMode::Normal) RegisterGameEvents(GEF_INDUSTRY_DELETE);
}

/**
 * Invalidating some stuff after removing item from the pool.
 * @param index index of deleted item
 */
void Industry::PostDestructor(size_t)
{
	InvalidateWindowData(WindowClass::IndustryDirectory, 0, IDIWD_FORCE_REBUILD);
	SetWindowDirty(WindowClass::BuildIndustry, 0);
}


/**
 * Get total number of industries existing in the game, stores left out, so towns' stores leave the rates of random industry events as they were.
 * @return Number of industries currently in the game.
 */
static uint GetCurrentTotalNumberOfIndustries()
{
	uint total = 0;
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		if (!IsPeepStoreType(type)) total += static_cast<uint>(std::size(Industry::industries[type]));
	}
	return total;
}

/** What industry type @p type counts for with the builder of new industries: each by the share it was founded at, so a giant fills the place of the small ones it stands for (DESIGN.md Industry giants). */
static int CountedIndustries(IndustryType type)
{
	uint share = 0;
	for (const IndustryLocationCacheEntry &entry : Industry::industries[type]) share += IndustryFoundingShare(type, std::max<uint8_t>(entry.selected_layout, 1) - 1U);
	return (share + INDUSTRY_SHARE_ONE / 2) / INDUSTRY_SHARE_ONE;
}

/** #CountedIndustries of all types but stores, which towns found. */
static uint CountedIndustries()
{
	uint total = 0;
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		if (!IsPeepStoreType(type)) total += CountedIndustries(type);
	}
	return total;
}

/**
 * Return a random valid industry that is no store, for the random production changes and subsidies.
 * @return random industry, nullptr if there are no industries
 */
/* static */ Industry *Industry::GetRandom()
{
	const uint count = GetCurrentTotalNumberOfIndustries();
	if (count == 0) return nullptr;
	uint num = RandomRange(count);
	for (Industry *i : Industry::Iterate()) {
		if (IsPeepStoreType(i->type)) continue;
		if (num-- == 0) return i;
	}
	NOT_REACHED();
}


static void IndustryDrawSugarMine(const TileInfo *ti)
{
	if (!IsIndustryCompleted(ti->tile)) return;

	const DrawIndustryAnimationStruct *d = &_draw_industry_spec1[GetAnimationFrame(ti->tile)];

	AddChildSpriteScreen(SPR_IT_SUGAR_MINE_SIEVE + d->image_1, PAL_NONE, d->x, 0);

	if (d->image_2 != 0) {
		AddChildSpriteScreen(SPR_IT_SUGAR_MINE_CLOUDS + d->image_2 - 1, PAL_NONE, 8, 41);
	}

	if (d->image_3 != 0) {
		AddChildSpriteScreen(SPR_IT_SUGAR_MINE_PILE + d->image_3 - 1, PAL_NONE,
			_drawtile_proc1[d->image_3 - 1].x, _drawtile_proc1[d->image_3 - 1].y);
	}
}

static void IndustryDrawToffeeQuarry(const TileInfo *ti)
{
	uint8_t x = 0;

	if (IsIndustryCompleted(ti->tile)) {
		x = _industry_anim_offs_toffee[GetAnimationFrame(ti->tile)];
		if (x == 0xFF) {
			x = 0;
		}
	}

	AddChildSpriteScreen(SPR_IT_TOFFEE_QUARRY_SHOVEL, PAL_NONE, 22 - x, 24 + x);
	AddChildSpriteScreen(SPR_IT_TOFFEE_QUARRY_TOFFEE, PAL_NONE, 6, 14);
}

static void IndustryDrawBubbleGenerator( const TileInfo *ti)
{
	if (IsIndustryCompleted(ti->tile)) {
		AddChildSpriteScreen(SPR_IT_BUBBLE_GENERATOR_BUBBLE, PAL_NONE, 5, _industry_anim_offs_bubbles[GetAnimationFrame(ti->tile)]);
	}
	AddChildSpriteScreen(SPR_IT_BUBBLE_GENERATOR_SPRING, PAL_NONE, 3, 67);
}

static void IndustryDrawToyFactory(const TileInfo *ti)
{
	const DrawIndustryAnimationStruct *d = &_industry_anim_offs_toys[GetAnimationFrame(ti->tile)];

	if (d->image_1 != 0xFF) {
		AddChildSpriteScreen(SPR_IT_TOY_FACTORY_CLAY, PAL_NONE, d->x, 96 + d->image_1);
	}

	if (d->image_2 != 0xFF) {
		AddChildSpriteScreen(SPR_IT_TOY_FACTORY_ROBOT, PAL_NONE, 16 - d->image_2 * 2, 100 + d->image_2);
	}

	AddChildSpriteScreen(SPR_IT_TOY_FACTORY_STAMP, PAL_NONE, 7, d->image_3);
	AddChildSpriteScreen(SPR_IT_TOY_FACTORY_STAMP_HOLDER, PAL_NONE, 0, 42);
}

static void IndustryDrawCoalPlantSparks(const TileInfo *ti)
{
	if (IsIndustryCompleted(ti->tile)) {
		uint8_t image = GetAnimationFrame(ti->tile);

		if (image != 0 && image < 7) {
			AddChildSpriteScreen(image + SPR_IT_POWER_PLANT_TRANSFORMERS,
				PAL_NONE,
				_coal_plant_sparks[image - 1].x,
				_coal_plant_sparks[image - 1].y
			);
		}
	}
}

typedef void IndustryDrawTileProc(const TileInfo *ti);
static IndustryDrawTileProc * const _industry_draw_tile_procs[5] = {
	IndustryDrawSugarMine,
	IndustryDrawToffeeQuarry,
	IndustryDrawBubbleGenerator,
	IndustryDrawToyFactory,
	IndustryDrawCoalPlantSparks,
};

/** @copydoc DrawTileProc */
static void DrawTile_Industry(TileInfo *ti, DrawTileProcParams params)
{
	IndustryGfx gfx = GetIndustryGfx(ti->tile);
	Industry *ind = GetDrawnIndustry(ti->tile);
	const IndustryTileSpec *indts = GetIndustryTileSpec(gfx);

	/* Retrieve pointer to the draw industry tile struct */
	if (gfx >= NEW_INDUSTRYTILEOFFSET) {
		/* Draw the tile using the specialized method of newgrf industrytile.
		 * DrawNewIndustry will return false if ever the resolver could not
		 * find any sprite to display.  So in this case, we will jump on the
		 * substitute gfx instead. */
		if (indts->grf_prop.HasSpriteGroups() && DrawNewIndustryTile(ti, ind, gfx, indts)) {
			DrawWalkerSeats(ti);
			return;
		} else {
			/* No sprite group (or no valid one) found, meaning no graphics associated.
			 * Use the substitute one instead */
			if (indts->grf_prop.subst_id != INVALID_INDUSTRYTILE) {
				gfx = indts->grf_prop.subst_id;
				/* And point the industrytile spec accordingly */
				indts = GetIndustryTileSpec(gfx);
			}
		}
	}

	const DrawBuildingsTileStruct *dits = &_industry_draw_tile_data[gfx << 2 | (indts->anim_state ?
			GetAnimationFrame(ti->tile) & INDUSTRY_COMPLETED :
			GetIndustryConstructionStage(ti->tile))];

	SpriteID image = dits->ground.sprite;

	/* DrawFoundation() modifies ti->z and ti->tileh */
	if (ti->tileh != SLOPE_FLAT) DrawFoundation(ti, Foundation::Leveled);

	/* If the ground sprite is the default flat water sprite, draw also canal/river borders.
	 * Do not do this if the tile's WaterClass is 'land'. */
	if (image == SPR_FLAT_WATER_TILE && IsTileOnWater(ti->tile)) {
		DrawWaterClassGround(ti);
	} else {
		DrawGroundSprite(image, GroundSpritePaletteTransform(image, dits->ground.pal, GetColourPalette(ind->random_colour)));
		DrawAllRoadCasts(ti);
	}

	/* If industries are transparent and invisible, do not draw the upper part */
	if (IsInvisibilitySet(TransparencyOption::Industries)) return;

	/* Add industry on top of the ground? */
	image = dits->building.sprite;
	if (image != 0) {
		AddSortableSpriteToDraw(image, SpriteLayoutPaletteTransform(image, dits->building.pal, GetColourPalette(ind->random_colour)),
			*ti, *dits, IsTransparencySet(TransparencyOption::Industries));

		if (IsTransparencySet(TransparencyOption::Industries)) return;
	}

	{
		int proc = dits->draw_proc - 1;
		if (proc >= 0) _industry_draw_tile_procs[proc](ti);
	}
}

/** @copydoc GetFoundationProc */
static Foundation GetFoundation_Industry(TileIndex tile, Slope tileh)
{
	IndustryGfx gfx = GetIndustryGfx(tile);

	/* For NewGRF industry tiles we might not be drawing a foundation. We need to
	 * account for this, as other structures should
	 * draw the wall of the foundation in this case.
	 */
	if (gfx >= NEW_INDUSTRYTILEOFFSET) {
		const IndustryTileSpec *indts = GetIndustryTileSpec(gfx);
		if (indts->callback_mask.Test(IndustryTileCallbackMask::DrawFoundations)) {
			uint32_t callback_res = GetIndustryTileCallback(CBID_INDTILE_DRAW_FOUNDATIONS, 0, 0, gfx, GetDrawnIndustry(tile), tile);
			if (callback_res != CALLBACK_FAILED && !ConvertBooleanCallback(indts->grf_prop.grffile, CBID_INDTILE_DRAW_FOUNDATIONS, callback_res)) return Foundation::None;
		}
	}
	return FlatteningFoundation(tileh);
}

/** @copydoc AddAcceptedCargoProc */
static void AddAcceptedCargo_Industry(TileIndex tile, CargoArray &acceptance, CargoTypes &always_accepted)
{
	IndustryGfx gfx = GetIndustryGfx(tile);
	const IndustryTileSpec *itspec = GetIndustryTileSpec(gfx);
	const Industry *ind = Industry::GetByTile(tile);

	/* Starting point for acceptance */
	auto accepts_cargo = itspec->accepts_cargo;
	auto cargo_acceptance = itspec->acceptance;

	if (itspec->special_flags.Test(IndustryTileSpecialFlag::AcceptsAllCargo)) {
		/* Copy all accepted cargoes from industry itself */
		for (const auto &a : ind->Accepted()) {
			auto pos = std::ranges::find(accepts_cargo, a.cargo);
			if (pos == std::end(accepts_cargo)) {
				/* Not found, insert */
				pos = std::ranges::find(accepts_cargo, INVALID_CARGO);
				if (pos == std::end(accepts_cargo)) continue; // nowhere to place, give up on this one
				*pos = a.cargo;
			}
			cargo_acceptance[std::distance(std::begin(accepts_cargo), pos)] += 8;
		}
	}

	if (itspec->callback_mask.Test(IndustryTileCallbackMask::AcceptCargo)) {
		/* Try callback for accepts list, if success override all existing accepts */
		uint16_t res = GetIndustryTileCallback(CBID_INDTILE_ACCEPT_CARGO, 0, 0, gfx, Industry::GetByTile(tile), tile);
		if (res != CALLBACK_FAILED) {
			accepts_cargo.fill(INVALID_CARGO);
			for (uint i = 0; i < INDUSTRY_ORIGINAL_NUM_INPUTS; i++) accepts_cargo[i] = GetCargoTranslation(GB(res, i * 5, 5), itspec->grf_prop.grffile);
		}
	}

	if (itspec->callback_mask.Test(IndustryTileCallbackMask::CargoAcceptance)) {
		/* Try callback for acceptance list, if success override all existing acceptance */
		uint16_t res = GetIndustryTileCallback(CBID_INDTILE_CARGO_ACCEPTANCE, 0, 0, gfx, Industry::GetByTile(tile), tile);
		if (res != CALLBACK_FAILED) {
			cargo_acceptance.fill(0);
			for (uint i = 0; i < INDUSTRY_ORIGINAL_NUM_INPUTS; i++) cargo_acceptance[i] = GB(res, i * 4, 4);
		}
	}

	/* A factory with a full warehouse closes its intake, so its stations stop taking that cargo. */
	const CargoTypes refused = PeepIndustryRefusals(ind);
	/* Nobody works a ground worked from boats but their crews, a platform's crew comes by crew boat and a fish farm's by its workboat, so their tiles on water let off no passengers, even the oil rig tiles. */
	const bool at_sea_crew = IsPeepBoatCrewType(ind->type) || IsPeepPlatformType(ind->type) || (IsPeepFishFarmType(ind->type) && IsTileOnWater(tile));
	const CargoType at_sea_refuses = at_sea_crew ? PeepCargo() : INVALID_CARGO;
	for (size_t i = 0; i < std::size(itspec->accepts_cargo); i++) {
		CargoType cargo = accepts_cargo[i];
		if (cargo == INVALID_CARGO || cargo_acceptance[i] <= 0) continue; // work only with valid cargoes
		if (refused.Test(cargo) || cargo == at_sea_refuses) continue;

		/* Add accepted cargo */
		acceptance[cargo] += cargo_acceptance[i];

		/* Maybe set 'always accepted' bit (if it's not set already) */
		if (always_accepted.Test(cargo)) continue;

		/* Test whether the industry itself accepts the cargo type */
		if (ind->IsCargoAccepted(cargo)) continue;

		/* If the industry itself doesn't accept this cargo, set 'always accepted' bit */
		always_accepted.Set(cargo);
	}

	/* Every industry but one at sea has commuting workers, so its stations let them off. */
	const CargoType workers = PeepCargo();
	if (IsValidCargoType(workers) && !at_sea_crew) {
		acceptance[workers] += 8;
		if (!ind->IsCargoAccepted(workers)) always_accepted.Set(workers);
	}
}

/** @copydoc GetTileDescProc */
static void GetTileDesc_Industry(TileIndex tile, TileDesc &td)
{
	const Industry *i = Industry::GetByTile(tile);
	const IndustrySpec *is = GetIndustrySpec(i->type);

	td.owner[0] = i->owner;
	td.str = is->name;
	if (!IsIndustryCompleted(tile)) {
		td.dparam[0] = td.str;
		td.str = STR_LAI_TOWN_INDUSTRY_DESCRIPTION_UNDER_CONSTRUCTION;
	}

	if (is->grf_prop.HasGrfFile()) {
		td.grf = GetGRFConfig(is->grf_prop.grfid)->GetName();
	}
}

/** Pull down the store @p i, which costs no company its rating with the town (DESIGN.md Local authority). */
static CommandCost ClearStore(Industry *i, DoCommandFlags flags)
{
	const Money cost = GetIndustrySpec(i->type)->GetRemovalCost();
	if (flags.Test(DoCommandFlag::Execute)) {
		AI::BroadcastNewEvent(new ScriptEventIndustryClose(i->index));
		Game::NewEvent(new ScriptEventIndustryClose(i->index));
		delete i;
	}
	return CommandCost(ExpensesType::Construction, cost);
}

/** @copydoc ClearTileProc */
static CommandCost ClearTile_Industry(TileIndex tile, DoCommandFlags flags)
{
	Industry *i = Industry::GetByTile(tile);
	const IndustrySpec *indspec = GetIndustrySpec(i->type);

	/* Players found and remove stores freely, as houses come down, while water floods them as any industry. */
	if (IsPeepStoreType(i->type) && _current_company != OWNER_WATER) {
		if (flags.Test(DoCommandFlag::Auto)) return CommandCostWithParam(STR_ERROR_GENERIC_OBJECT_IN_THE_WAY, indspec->name);
		return ClearStore(i, flags);
	}

	/* water can destroy industries
	 * in editor you can bulldoze industries
	 * with magic_bulldozer cheat you can destroy industries
	 * (area around OILRIG is water, so water shouldn't flood it
	 */
	if ((_current_company != OWNER_WATER && _game_mode != GameMode::Editor &&
			!_cheats.magic_bulldozer.value) ||
			flags.Test(DoCommandFlag::Auto) ||
			(_current_company == OWNER_WATER &&
				(indspec->behaviour.Test(IndustryBehaviour::BuiltOnWater) ||
				HasBit(GetIndustryTileSpec(GetIndustryGfx(tile))->slopes_refused, 5)))) {

		if (flags.Test(DoCommandFlag::Auto)) {
			return CommandCostWithParam(STR_ERROR_GENERIC_OBJECT_IN_THE_WAY, indspec->name);
		}
		return CommandCost(INVALID_STRING_ID);
	}

	if (flags.Test(DoCommandFlag::Execute)) {
		AI::BroadcastNewEvent(new ScriptEventIndustryClose(i->index));
		Game::NewEvent(new ScriptEventIndustryClose(i->index));
		delete i;
	}
	return CommandCost(ExpensesType::Construction, indspec->GetRemovalCost());
}

/**
 * Take the hour's output from @p p's waiting amount and count it as produced.
 * @return The amount to send, 0 while it stays at or below the spec's minimal cargo.
 */
static uint TakeHourOutput(Industry::ProducedCargo &p, uint8_t minimal_cargo)
{
	if (p.waiting <= minimal_cargo) return 0;
	uint output = p.waiting;
	p.waiting = 0;

	/* A recession halves output, and the odd unit waits for the next hour so small hourly amounts halve exactly. */
	if (EconomyIsInRecession()) {
		p.waiting = output % 2;
		output /= 2;
	}
	p.history[THIS_MONTH].production = SaturatingAdd<uint32_t>(p.history[THIS_MONTH].production, output);
	return output;
}

/** The producer store holds two peep days of what the crew can make, so it pours into a stop over that many hours. */
static constexpr uint PRODUCER_STORE_HOURS = 2 * PEEP_TICKS_PER_DAY / PEEP_TICKS_PER_HOUR;

/**
 * Move all of @p i's output to its stops, once a peep hour (DESIGN.md Freight flow pace). Output no stop takes waits in
 * the producer store, which the linked rate keeps to two peep days of what the crew can make, and pours into the stops
 * in the first hour one takes it (docs/design/producer-store.md, DESIGN.md Linked production).
 * @return Whether any cargo reached a stop.
 */
static bool TransportIndustryGoods(Industry *i)
{
	const IndustrySpec *indspec = GetIndustrySpec(i->type);
	const Source source = Source::Make<SourceType::Industry>(i->index);
	bool moved_cargo = false;
	for (auto &p : i->Produced()) {
		if (p.cargo == INVALID_CARGO) continue;

		const uint output = TakeHourOutput(p, indspec->minimal_cargo);
		if (!AnyStationTakesGoods(p.cargo, i->stations_near, i->exclusive_consumer, source)) {
			/* A store over its cap, as its crew's pace fell, keeps what it holds. */
			p.stored = static_cast<uint16_t>(std::max<uint>(p.stored, std::min<uint>(p.stored + output, PeepStoreCap(i, &p - i->produced.get()))));
			continue;
		}
		moved_cargo |= MoveGoodsToStation(p.cargo, output, source, i->stations_near, i->exclusive_consumer) != 0;
		/* One packet would send the whole store down one route. Pour it in hour-sized pieces, each drawing its own route. */
		const uint kept = p.stored;
		const uint piece = CeilDivT<uint>(kept, PRODUCER_STORE_HOURS);
		for (uint left = kept; left > 0;) {
			const uint amount = std::min(piece, left);
			moved_cargo |= MoveGoodsToStation(p.cargo, amount, source, i->stations_near, i->exclusive_consumer, false) != 0;
			left -= amount;
		}
		p.stored = 0;
	}
	return moved_cargo;
}

/** Cargo of @p p a vehicle can load now: @p i's producer store, and what waits at its stops from @p i. */
uint IndustryReadyCargo(const Industry *i, const Industry::ProducedCargo &p)
{
	uint ready = p.stored;
	const Source source = Source::Make<SourceType::Industry>(i->index);
	for (const Station *st : i->stations_near) {
		const StationCargoList &list = st->goods[p.cargo].ConstCargoList();
		for (StationCargoPacketMap::ConstMapIterator it(list.Packets()->begin()); it != list.Packets()->end(); ++it) {
			for (const CargoPacket *cp : it->second) {
				if (cp->GetSource() == source) ready += cp->Count();
			}
		}
	}
	return ready;
}

/** Show @p i at work after it sent cargo, with its NewGRF animation, else one tile's production frame. Each hour takes the next tile, as the tile loop once did. */
static void AnimateIndustryOutput(Industry *i)
{
	if (TriggerIndustryAnimation(i, IndustryAnimationTrigger::CargoDistributed)) return;

	std::vector<TileIndex> tiles;
	for (TileIndex tile : i->location) {
		if (i->TileBelongsToIndustry(tile)) tiles.push_back(tile);
	}
	if (tiles.empty()) return;
	const TileIndex tile = tiles[(_scaled_tick_counter / PEEP_TICKS_PER_HOUR) % tiles.size()];
	if (!IsIndustryCompleted(tile)) return;

	const IndustryGfx newgfx = GetIndustryTileSpec(GetIndustryGfx(tile))->anim_production;
	if (newgfx == INDUSTRYTILE_NOANIM) return;
	ResetIndustryConstructionStage(tile);
	SetIndustryCompleted(tile);
	SetIndustryGfx(tile, newgfx);
	MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
}

/**
 * Count industry output a vehicle picks up at its first stop as transported. The share an industry reads is then what left
 * by vehicle, not what reached a stop, since every stop takes all output and that share would always be whole.
 */
void OnIndustryCargoPickedUp(Source source, CargoType cargo, uint count)
{
	if (source.type != SourceType::Industry || source.id == Source::Invalid) return;
	Industry *i = Industry::GetIfValid(source.ToIndustryID());
	if (i == nullptr) return;
	const int slot = i->GetCargoProducedIndex(cargo);
	if (slot < 0) return;
	Industry::ProducedHistory &month = i->Produced()[slot].history[THIS_MONTH];
	month.transported = SaturatingAdd<uint32_t>(month.transported, count);
}

static void AnimateSugarSieve(TileIndex tile)
{
	uint8_t m = GetAnimationFrame(tile) + 1;

	if (_settings_client.sound.ambient) {
		switch (m & 7) {
			case 2: SndPlayTileFx(SND_2D_SUGAR_MINE_1, tile); break;
			case 6: SndPlayTileFx(SND_29_SUGAR_MINE_2, tile); break;
		}
	}

	if (m >= 96) {
		m = 0;
		DeleteAnimatedTile(tile);
	}
	SetAnimationFrame(tile, m);

	MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
}

static void AnimateToffeeQuarry(TileIndex tile)
{
	uint8_t m = GetAnimationFrame(tile);

	if (_industry_anim_offs_toffee[m] == 0xFF && _settings_client.sound.ambient) {
		SndPlayTileFx(SND_30_TOFFEE_QUARRY, tile);
	}

	if (++m >= 70) {
		m = 0;
		DeleteAnimatedTile(tile);
	}
	SetAnimationFrame(tile, m);

	MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
}

static void AnimateBubbleCatcher(TileIndex tile)
{
	uint8_t m = GetAnimationFrame(tile);

	if (++m >= 40) {
		m = 0;
		DeleteAnimatedTile(tile);
	}
	SetAnimationFrame(tile, m);

	MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
}

static void AnimatePowerPlantSparks(TileIndex tile)
{
	uint8_t m = GetAnimationFrame(tile);
	if (m == 6) {
		SetAnimationFrame(tile, 0);
		DeleteAnimatedTile(tile);
	} else {
		SetAnimationFrame(tile, m + 1);
		MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
	}
}

static void AnimateToyFactory(TileIndex tile)
{
	uint8_t m = GetAnimationFrame(tile) + 1;

	switch (m) {
		case  1: if (_settings_client.sound.ambient) SndPlayTileFx(SND_2C_TOY_FACTORY_1, tile); break;
		case 23: if (_settings_client.sound.ambient) SndPlayTileFx(SND_2B_TOY_FACTORY_2, tile); break;
		case 28: if (_settings_client.sound.ambient) SndPlayTileFx(SND_2A_TOY_FACTORY_3, tile); break;
		default:
			if (m >= 50) {
				int n = GetIndustryAnimationLoop(tile) + 1;
				m = 0;
				if (n >= 8) {
					n = 0;
					DeleteAnimatedTile(tile);
				}
				SetIndustryAnimationLoop(tile, n);
			}
	}

	SetAnimationFrame(tile, m);
	MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
}

static void AnimatePlasticFountain(TileIndex tile, IndustryGfx gfx)
{
	gfx = (gfx < GFX_PLASTIC_FOUNTAIN_ANIMATED_8) ? gfx + 1 : GFX_PLASTIC_FOUNTAIN_ANIMATED_1;
	SetIndustryGfx(tile, gfx);
	MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
}

static void AnimateOilWell(TileIndex tile, IndustryGfx gfx)
{
	bool b = Chance16(1, 7);
	uint8_t m = GetAnimationFrame(tile) + 1;
	if (m == 4 && (m = 0, ++gfx) == GFX_OILWELL_ANIMATED_3 + 1 && (gfx = GFX_OILWELL_ANIMATED_1, b)) {
		SetIndustryGfx(tile, GFX_OILWELL_NOT_ANIMATED);
		SetIndustryConstructionStage(tile, 3);
		DeleteAnimatedTile(tile);
	} else {
		SetAnimationFrame(tile, m);
		SetIndustryGfx(tile, gfx);
		MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
	}
}

static void AnimateMineTower(TileIndex tile)
{
	int state = _scaled_tick_counter & 0x7FF;

	if ((state -= 0x400) < 0) return;

	if (state < 0x1A0) {
		if (state < 0x20 || state >= 0x180) {
			uint8_t m = GetAnimationFrame(tile);
			if (!(m & 0x40)) {
				SetAnimationFrame(tile, m | 0x40);
				if (_settings_client.sound.ambient) SndPlayTileFx(SND_0B_MINE, tile);
			}
			if (state & 7) return;
		} else {
			if (state & 3) return;
		}
		uint8_t m = (GetAnimationFrame(tile) + 1) | 0x40;
		if (m > 0xC2) m = 0xC0;
		SetAnimationFrame(tile, m);
		MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
	} else if (state >= 0x200 && state < 0x3A0) {
		int i = (state < 0x220 || state >= 0x380) ? 7 : 3;
		if (state & i) return;

		uint8_t m = (GetAnimationFrame(tile) & 0xBF) - 1;
		if (m < 0x80) m = 0x82;
		SetAnimationFrame(tile, m);
		MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
	}
}

/** @copydoc AnimateTileProc */
void AnimateTile_Industry(TileIndex tile)
{
	IndustryGfx gfx = GetIndustryGfx(tile);

	if (GetIndustryTileSpec(gfx)->animation.status != AnimationStatus::NoAnimation) {
		AnimateNewIndustryTile(tile);
		return;
	}

	switch (gfx) {
	case GFX_SUGAR_MINE_SIEVE:
		if ((_scaled_tick_counter & 1) == 0) AnimateSugarSieve(tile);
		break;

	case GFX_TOFFEE_QUARRY:
		if ((_scaled_tick_counter & 3) == 0) AnimateToffeeQuarry(tile);
		break;

	case GFX_BUBBLE_CATCHER:
		if ((_scaled_tick_counter & 1) == 0) AnimateBubbleCatcher(tile);
		break;

	case GFX_POWERPLANT_SPARKS:
		if ((_scaled_tick_counter & 3) == 0) AnimatePowerPlantSparks(tile);
		break;

	case GFX_TOY_FACTORY:
		if ((_scaled_tick_counter & 1) == 0) AnimateToyFactory(tile);
		break;

	case GFX_PLASTIC_FOUNTAIN_ANIMATED_1: case GFX_PLASTIC_FOUNTAIN_ANIMATED_2:
	case GFX_PLASTIC_FOUNTAIN_ANIMATED_3: case GFX_PLASTIC_FOUNTAIN_ANIMATED_4:
	case GFX_PLASTIC_FOUNTAIN_ANIMATED_5: case GFX_PLASTIC_FOUNTAIN_ANIMATED_6:
	case GFX_PLASTIC_FOUNTAIN_ANIMATED_7: case GFX_PLASTIC_FOUNTAIN_ANIMATED_8:
		if ((_scaled_tick_counter & 3) == 0) AnimatePlasticFountain(tile, gfx);
		break;

	case GFX_OILWELL_ANIMATED_1:
	case GFX_OILWELL_ANIMATED_2:
	case GFX_OILWELL_ANIMATED_3:
		if ((_scaled_tick_counter & 7) == 0) AnimateOilWell(tile, gfx);
		break;

	case GFX_COAL_MINE_TOWER_ANIMATED:
	case GFX_COPPER_MINE_TOWER_ANIMATED:
	case GFX_GOLD_MINE_TOWER_ANIMATED:
		AnimateMineTower(tile);
		break;
	}
}


uint8_t GetAnimatedTileSpeed_Industry(TileIndex tile)
{
	IndustryGfx gfx = GetIndustryGfx(tile);

	if (GetIndustryTileSpec(gfx)->animation.status != AnimationStatus::NoAnimation) {
		return GetNewIndustryTileAnimationSpeed(tile);
	}

	switch (gfx) {
	case GFX_SUGAR_MINE_SIEVE:
		return 1;

	case GFX_TOFFEE_QUARRY:
		return 2;

	case GFX_BUBBLE_CATCHER:
		return 1;

	case GFX_POWERPLANT_SPARKS:
		return 2;

	case GFX_TOY_FACTORY:
		return 1;

	case GFX_PLASTIC_FOUNTAIN_ANIMATED_1: case GFX_PLASTIC_FOUNTAIN_ANIMATED_2:
	case GFX_PLASTIC_FOUNTAIN_ANIMATED_3: case GFX_PLASTIC_FOUNTAIN_ANIMATED_4:
	case GFX_PLASTIC_FOUNTAIN_ANIMATED_5: case GFX_PLASTIC_FOUNTAIN_ANIMATED_6:
	case GFX_PLASTIC_FOUNTAIN_ANIMATED_7: case GFX_PLASTIC_FOUNTAIN_ANIMATED_8:
		return 2;

	case GFX_OILWELL_ANIMATED_1:
	case GFX_OILWELL_ANIMATED_2:
	case GFX_OILWELL_ANIMATED_3:
		return 3;

	default:
		return 0;
	}
}

static void CreateChimneySmoke(TileIndex tile)
{
	uint x = TileX(tile) * TILE_SIZE;
	uint y = TileY(tile) * TILE_SIZE;
	int z = GetTileMaxPixelZ(tile);

	CreateEffectVehicle(x + 15, y + 14, z + 59, EV_CHIMNEY_SMOKE);
}

static void MakeIndustryTileBigger(TileIndex tile)
{
	uint8_t cnt = GetIndustryConstructionCounter(tile) + 1;
	if (cnt != 4) {
		SetIndustryConstructionCounter(tile, cnt);
		return;
	}

	uint8_t stage = GetIndustryConstructionStage(tile) + 1;
	SetIndustryConstructionCounter(tile, 0);
	SetIndustryConstructionStage(tile, stage);
	TriggerIndustryTileAnimation_ConstructionStageChanged(tile, false);
	if (stage == INDUSTRY_COMPLETED) SetIndustryCompleted(tile);

	MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);

	if (!IsIndustryCompleted(tile)) return;

	IndustryGfx gfx = GetIndustryGfx(tile);
	if (gfx >= NEW_INDUSTRYTILEOFFSET) {
		/* New industries are already animated on construction. */
		return;
	}

	switch (gfx) {
	case GFX_POWERPLANT_CHIMNEY:
		CreateChimneySmoke(tile);
		break;

	case GFX_OILRIG_1: {
		/* IsPeepCrewTile in peeps/peep_crew.cpp repeats this rule, so change both together. */
		/* Do not require an industry tile to be after the first two GFX_OILRIG_1
		 * tiles (like the default oil rig). Do a proper check to ensure the
		 * tiles belong to the same industry and based on that build the oil rig's
		 * station. */
		TileIndex other = tile + TileDiffXY(0, 1);

		if (IsTileType(other, TileType::Industry) &&
				GetIndustryGfx(other) == GFX_OILRIG_1 &&
				GetIndustryIndex(tile) == GetIndustryIndex(other)) {
			BuildOilRig(tile);
		}
		break;
	}

	case GFX_TOY_FACTORY:
	case GFX_BUBBLE_CATCHER:
	case GFX_TOFFEE_QUARRY:
		SetAnimationFrame(tile, 0);
		SetIndustryAnimationLoop(tile, 0);
		break;

	case GFX_PLASTIC_FOUNTAIN_ANIMATED_1: case GFX_PLASTIC_FOUNTAIN_ANIMATED_2:
	case GFX_PLASTIC_FOUNTAIN_ANIMATED_3: case GFX_PLASTIC_FOUNTAIN_ANIMATED_4:
	case GFX_PLASTIC_FOUNTAIN_ANIMATED_5: case GFX_PLASTIC_FOUNTAIN_ANIMATED_6:
	case GFX_PLASTIC_FOUNTAIN_ANIMATED_7: case GFX_PLASTIC_FOUNTAIN_ANIMATED_8:
		AddAnimatedTile(tile);
		break;
	}
}

static void TileLoopIndustry_BubbleGenerator(TileIndex tile)
{
	static const int8_t _bubble_spawn_location[3][4] = {
		{ 11,   0, -4, -14 },
		{ -4, -10, -4,   1 },
		{ 49,  59, 60,  65 },
	};

	if (_settings_client.sound.ambient) SndPlayTileFx(SND_2E_BUBBLE_GENERATOR, tile);

	int dir = Random() & 3;

	EffectVehicle *v = CreateEffectVehicleAbove(
		TileX(tile) * TILE_SIZE + _bubble_spawn_location[0][dir],
		TileY(tile) * TILE_SIZE + _bubble_spawn_location[1][dir],
		_bubble_spawn_location[2][dir],
		EV_BUBBLE
	);

	if (v != nullptr) v->animation_substate = dir;
}

/** @copydoc TileLoopProc */
static void TileLoop_Industry(TileIndex tile)
{
	if (IsTileOnWater(tile)) TileLoop_Water(tile);

	/* Normally this doesn't happen, but if an industry NewGRF is removed
	 * an industry that was previously build on water can now be flooded.
	 * If this happens the tile is no longer an industry tile after
	 * returning from TileLoop_Water. */
	if (!IsTileType(tile, TileType::Industry)) return;

	TriggerIndustryTileRandomisation(tile, IndustryRandomTrigger::TileLoop);

	if (!IsIndustryCompleted(tile)) {
		MakeIndustryTileBigger(tile);
		return;
	}

	if (_game_mode == GameMode::Editor) return;

	if (TriggerIndustryTileAnimation(tile, IndustryAnimationTrigger::TileLoop)) return;

	IndustryGfx newgfx = GetIndustryTileSpec(GetIndustryGfx(tile))->anim_next;
	if (newgfx != INDUSTRYTILE_NOANIM) {
		ResetIndustryConstructionStage(tile);
		SetIndustryGfx(tile, newgfx);
		MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
		return;
	}

	IndustryGfx gfx = GetIndustryGfx(tile);
	switch (gfx) {
	case GFX_COAL_MINE_TOWER_NOT_ANIMATED:
	case GFX_COPPER_MINE_TOWER_NOT_ANIMATED:
	case GFX_GOLD_MINE_TOWER_NOT_ANIMATED:
		if (!(_scaled_tick_counter & 0x400) && Chance16(1, 2)) {
			switch (gfx) {
				case GFX_COAL_MINE_TOWER_NOT_ANIMATED:   gfx = GFX_COAL_MINE_TOWER_ANIMATED;   break;
				case GFX_COPPER_MINE_TOWER_NOT_ANIMATED: gfx = GFX_COPPER_MINE_TOWER_ANIMATED; break;
				case GFX_GOLD_MINE_TOWER_NOT_ANIMATED:   gfx = GFX_GOLD_MINE_TOWER_ANIMATED;   break;
			}
			SetIndustryGfx(tile, gfx);
			SetAnimationFrame(tile, 0x80);
			AddAnimatedTile(tile);
		}
		break;

	case GFX_OILWELL_NOT_ANIMATED:
		if (Chance16(1, 6)) {
			SetIndustryGfx(tile, GFX_OILWELL_ANIMATED_1);
			SetAnimationFrame(tile, 0);
			AddAnimatedTile(tile);
		}
		break;

	case GFX_COAL_MINE_TOWER_ANIMATED:
	case GFX_COPPER_MINE_TOWER_ANIMATED:
	case GFX_GOLD_MINE_TOWER_ANIMATED:
		if (!(_scaled_tick_counter & 0x400)) {
			switch (gfx) {
				case GFX_COAL_MINE_TOWER_ANIMATED:   gfx = GFX_COAL_MINE_TOWER_NOT_ANIMATED;   break;
				case GFX_COPPER_MINE_TOWER_ANIMATED: gfx = GFX_COPPER_MINE_TOWER_NOT_ANIMATED; break;
				case GFX_GOLD_MINE_TOWER_ANIMATED:   gfx = GFX_GOLD_MINE_TOWER_NOT_ANIMATED;   break;
			}
			SetIndustryGfx(tile, gfx);
			SetIndustryCompleted(tile);
			SetIndustryConstructionStage(tile, 3);
			DeleteAnimatedTile(tile);
		}
		break;

	case GFX_POWERPLANT_SPARKS:
		if (Chance16(1, 3)) {
			if (_settings_client.sound.ambient) SndPlayTileFx(SND_0C_POWER_STATION, tile);
			AddAnimatedTile(tile);
		}
		break;

	case GFX_COPPER_MINE_CHIMNEY:
		CreateEffectVehicleAbove(TileX(tile) * TILE_SIZE + 6, TileY(tile) * TILE_SIZE + 6, 43, EV_COPPER_MINE_SMOKE);
		break;


	case GFX_TOY_FACTORY: {
			Industry *i = Industry::GetByTile(tile);
			if (i->was_cargo_delivered) {
				i->was_cargo_delivered = false;
				SetIndustryAnimationLoop(tile, 0);
				AddAnimatedTile(tile);
			}
		}
		break;

	case GFX_BUBBLE_GENERATOR:
		TileLoopIndustry_BubbleGenerator(tile);
		break;

	case GFX_TOFFEE_QUARRY:
		AddAnimatedTile(tile);
		break;

	case GFX_SUGAR_MINE_SIEVE:
		if (Chance16(1, 3)) AddAnimatedTile(tile);
		break;
	}
}

/** @copydoc ClickTileProc */
static bool ClickTile_Industry(TileIndex tile)
{
	ShowIndustryViewWindow(GetIndustryIndex(tile));
	return true;
}

/** @copydoc ChangeTileOwnerProc */
static void ChangeTileOwner_Industry(TileIndex tile, Owner old_owner, Owner new_owner)
{
	/* If the founder merges, the industry was created by the merged company */
	Industry *i = Industry::GetByTile(tile);
	if (i->founder == old_owner) i->founder = (new_owner == INVALID_OWNER) ? OWNER_NONE : new_owner;

	if (i->exclusive_supplier == old_owner) i->exclusive_supplier = new_owner;
	if (i->exclusive_consumer == old_owner) i->exclusive_consumer = new_owner;
}

/**
 * Check whether the tile is a forest.
 * @param tile the tile to investigate.
 * @return true if and only if the tile is a forest
 */
bool IsTileForestIndustry(TileIndex tile)
{
	/* Check for industry tile */
	if (!IsTileType(tile, TileType::Industry)) return false;

	const Industry *ind = Industry::GetByTile(tile);

	/* Check for organic industry (i.e. not processing or extractive) */
	if (!GetIndustrySpec(ind->type)->life_type.Test(IndustryLifeType::Organic)) return false;

	/* Check for wood production */
	for (auto &p : ind->Produced()) {
		/* The industry produces wood. */
		if (p.cargo != INVALID_CARGO && CargoSpec::Get(p.cargo)->label == CT_WOOD) return true;
	}

	return false;
}

/**
 * Perform a circular search around the Lumber Mill in order to find trees to cut
 * @param i industry
 */
static void ChopLumberMillTrees(Industry *i)
{
	/* Skip production if cargo slot is invalid. */
	if (i->produced_cargo_count == 0 || i->produced[0].cargo == INVALID_CARGO) return;

	/* We only want to cut trees if all tiles are completed. */
	for (TileIndex tile_cur : i->location) {
		if (i->TileBelongsToIndustry(tile_cur)) {
			if (!IsIndustryCompleted(tile_cur)) return;
		}
	}

	for (TileIndex tile : SpiralTileSequence(i->location.tile, 40)) { // 40x40 tiles to search.
		if (!IsTileType(tile, TileType::Trees) || GetTreeGrowth(tile) < TreeGrowthStage::Grown) continue;

		/* found a tree */
		_industry_sound_ctr = 1;
		_industry_sound_tile = tile;
		if (_settings_client.sound.ambient) SndPlayTileFx(SND_38_LUMBER_MILL_1, tile);

		AutoRestoreBackup cur_company(_current_company, OWNER_NONE);
		Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, tile);

		/* Add according value to waiting cargo. */
		i->produced[0].waiting = ClampTo<uint16_t>(i->produced[0].waiting + 45);
		break;
	}
}

static void ProduceIndustryGoods(Industry *i)
{
	const IndustrySpec *indsp = GetIndustrySpec(i->type);

	/* play a sound? */
	if ((i->counter & 0x3F) == 0) {
		uint32_t r;
		if (Chance16R(1, 14, r) && !indsp->random_sounds.empty()  && _settings_client.sound.ambient) {
			for (auto &p : i->Produced()) {
				if (p.history[LAST_MONTH].production > 0) {
					/* Play sound since last month had production */
					SndPlayTileFx(
						static_cast<SoundFx>(indsp->random_sounds[((r >> 16) * indsp->random_sounds.size()) >> 16]),
						i->location.tile);
					break;
				}
			}
		}
	}

	i->counter--;

	/* produce some cargo */
	if ((i->counter % INDUSTRY_PRODUCE_TICKS) == 0) {
		if (indsp->callback_mask.Test(IndustryCallbackMask::Production256Ticks)) IndustryProductionCallback(i, 1);

		IndustryBehaviours indbehav = indsp->behaviour;

		if (indbehav.Test(IndustryBehaviour::CutTrees)) {
			uint16_t cb_res = CALLBACK_FAILED;
			if (indsp->callback_mask.Test(IndustryCallbackMask::SpecialEffect)) {
				cb_res = GetIndustryCallback(CBID_INDUSTRY_SPECIAL_EFFECT, Random(), 1, i, i->type, i->location.tile);
			}

			bool cut;
			if (cb_res != CALLBACK_FAILED) {
				cut = ConvertBooleanCallback(indsp->grf_prop.grffile, CBID_INDUSTRY_SPECIAL_EFFECT, cb_res);
			} else {
				cut = ((i->counter % INDUSTRY_CUT_TREE_TICKS) == 0);
			}

			if (cut) ChopLumberMillTrees(i);
		}

		TriggerIndustryRandomisation(i, IndustryRandomTrigger::IndustryTick);
		TriggerIndustryAnimation(i, IndustryAnimationTrigger::IndustryTick);
	}
}

void OnTick_Industry()
{
	if (_industry_sound_ctr != 0) {
		_industry_sound_ctr++;

		if (_industry_sound_ctr == 75) {
			if (_settings_client.sound.ambient) SndPlayTileFx(SND_37_LUMBER_MILL_2, _industry_sound_tile);
		} else if (_industry_sound_ctr == 160) {
			_industry_sound_ctr = 0;
			if (_settings_client.sound.ambient) SndPlayTileFx(SND_36_LUMBER_MILL_3, _industry_sound_tile);
		}
	}

	if (_game_mode == GameMode::Editor) return;

	for (Industry *i : Industry::Iterate()) {
		ProduceIndustryGoods(i);

		if ((_tick_counter + i->index) % DAY_TICKS == 0) {
			for (auto &a : i->Accepted()) a.accumulated_waiting += a.waiting;
			i->accumulated_wait_count++;
		}
	}
}

/**
 * Each tick, the industries whose index matches the tick within a peep hour make and work an hour's output and send all
 * of it to their stops. A stop then fills each hour instead of in lumps a production run apart (DESIGN.md Freight flow
 * pace). The production run keeps NewGRF callbacks, fields, trees and sounds.
 */
void OnTick_IndustryHours()
{
	if (_game_mode == GameMode::Editor) return;
	if (_scaled_tick_counter % PEEP_TICKS_PER_HOUR == 0) UpdatePeepLinkedRates();
	const size_t pool_size = Industry::GetPoolSize();
	for (size_t index = _scaled_tick_counter % PEEP_TICKS_PER_HOUR; index < pool_size; index += PEEP_TICKS_PER_HOUR) {
		Industry *i = Industry::GetIfValid(index);
		if (i == nullptr) continue;
		MakePeepIndustryGoods(i);
		if (TransportIndustryGoods(i)) AnimateIndustryOutput(i);
	}
}

/**
 * Check the conditions of #IndustryCheck::None (Always succeeds).
 * @return Succeeded or failed command.
 */
static CommandCost CheckNewIndustry_None(TileIndex)
{
	return CommandCost();
}

/**
 * Check the conditions of #IndustryCheck::Forest (Industry should be build above snow-line in arctic climate).
 * @param tile %Tile to perform the checking.
 * @return Succeeded or failed command.
 */
static CommandCost CheckNewIndustry_Forest(TileIndex tile)
{
	if (_settings_game.game_creation.landscape == LandscapeType::Arctic) {
		if (IsTileZBelow(tile, HighestSnowLine() + 2)) {
			return CommandCost(STR_ERROR_FOREST_CAN_ONLY_BE_PLANTED);
		}
	}
	return CommandCost();
}

/**
 * Check if a tile is within a distance from map edges, scaled by map dimensions independently.
 * Each dimension is checked independently, and dimensions smaller than 256 are not scaled.
 * @param tile Which tile to check distance of.
 * @param maxdist Normal distance on a 256x256 map.
 * @return True if the tile is near the map edge.
 */
static bool CheckScaledDistanceFromEdge(TileIndex tile, uint maxdist)
{
	uint maxdist_x = maxdist;
	uint maxdist_y = maxdist;

	if (Map::SizeX() > 256) maxdist_x *= Map::SizeX() / 256;
	if (Map::SizeY() > 256) maxdist_y *= Map::SizeY() / 256;

	if (DistanceFromEdgeDir(tile, DiagDirection::NE) < maxdist_x) return true;
	if (DistanceFromEdgeDir(tile, DiagDirection::NW) < maxdist_y) return true;
	if (DistanceFromEdgeDir(tile, DiagDirection::SW) < maxdist_x) return true;
	if (DistanceFromEdgeDir(tile, DiagDirection::SE) < maxdist_y) return true;

	return false;
}

/**
 * Check the conditions of #IndustryCheck::Refinery (Industry should be positioned near edge of the map).
 * @param tile %Tile to perform the checking.
 * @return Succeeded or failed command.
 */
static CommandCost CheckNewIndustry_OilRefinery(TileIndex tile)
{
	if (_game_mode == GameMode::Editor) return CommandCost();

	if (CheckScaledDistanceFromEdge(TileAddXY(tile, 1, 1), _settings_game.game_creation.oil_refinery_limit)) return CommandCost();

	return CommandCost(STR_ERROR_CAN_ONLY_BE_POSITIONED);
}

extern bool _ignore_industry_restrictions;

/**
 * Check the conditions of #IndustryCheck::OilRig (Industries at sea should be positioned near edge of the map).
 * @param tile %Tile to perform the checking.
 * @return Succeeded or failed command.
 */
static CommandCost CheckNewIndustry_OilRig(TileIndex tile)
{
	if (_game_mode == GameMode::Editor && _ignore_industry_restrictions) return CommandCost();

	if (TileHeight(tile) == 0 &&
			CheckScaledDistanceFromEdge(TileAddXY(tile, 1, 1), _settings_game.game_creation.oil_refinery_limit)) return CommandCost();

	return CommandCost(STR_ERROR_CAN_ONLY_BE_POSITIONED);
}

/**
 * Check the conditions of #IndustryCheck::Farm (Industry should be below snow-line in arctic).
 * @param tile %Tile to perform the checking.
 * @return Succeeded or failed command.
 */
static CommandCost CheckNewIndustry_Farm(TileIndex tile)
{
	if (_settings_game.game_creation.landscape == LandscapeType::Arctic) {
		if (IsTileZAbove(tile, HighestSnowLine() - 3)) {
			return CommandCost(STR_ERROR_SITE_UNSUITABLE);
		}
	}
	return CommandCost();
}

/**
 * Check the conditions of #IndustryCheck::Plantation (Industry should NOT be in the desert).
 * @param tile %Tile to perform the checking.
 * @return Succeeded or failed command.
 */
static CommandCost CheckNewIndustry_Plantation(TileIndex tile)
{
	if (GetTropicZone(tile) == TropicZone::Desert) {
		return CommandCost(STR_ERROR_SITE_UNSUITABLE);
	}
	return CommandCost();
}

/**
 * Check the conditions of #IndustryCheck::Water (Industry should be in the desert).
 * @param tile %Tile to perform the checking.
 * @return Succeeded or failed command.
 */
static CommandCost CheckNewIndustry_Water(TileIndex tile)
{
	if (GetTropicZone(tile) != TropicZone::Desert) {
		return CommandCost(STR_ERROR_CAN_ONLY_BE_BUILT_IN_DESERT);
	}
	return CommandCost();
}

/**
 * Check the conditions of #IndustryCheck::Lumbermill (Industry should be in the rainforest).
 * @param tile %Tile to perform the checking.
 * @return Succeeded or failed command.
 */
static CommandCost CheckNewIndustry_Lumbermill(TileIndex tile)
{
	if (GetTropicZone(tile) != TropicZone::Rainforest) {
		return CommandCost(STR_ERROR_CAN_ONLY_BE_BUILT_IN_RAINFOREST);
	}
	return CommandCost();
}

/**
 * Check the conditions of #IndustryCheck::BubbleGen (Industry should be in low land).
 * @param tile %Tile to perform the checking.
 * @return Succeeded or failed command.
 */
static CommandCost CheckNewIndustry_BubbleGen(TileIndex tile)
{
	if (GetTileZ(tile) > 4) {
		return CommandCost(STR_ERROR_CAN_ONLY_BE_BUILT_IN_LOW_AREAS);
	}
	return CommandCost();
}

/**
 * Industrytype check function signature.
 * @param tile %Tile to check.
 * @return Succeeded or failed command.
 */
typedef CommandCost CheckNewIndustryProc(TileIndex tile);

/** Check functions for different types of industry. */
static constexpr EnumIndexArray<CheckNewIndustryProc * const, IndustryCheck, IndustryCheck::End> _check_new_industry_procs = {
	CheckNewIndustry_None, // IndustryCheck::None
	CheckNewIndustry_Forest, // IndustryCheck::Forest
	CheckNewIndustry_OilRefinery, // IndustryCheck::Refinery
	CheckNewIndustry_Farm, // IndustryCheck::Farm
	CheckNewIndustry_Plantation, // IndustryCheck::Plantation
	CheckNewIndustry_Water, // IndustryCheck::Water
	CheckNewIndustry_Lumbermill, // IndustryCheck::Lumbermill
	CheckNewIndustry_BubbleGen, // IndustryCheck::BubbleGen
	CheckNewIndustry_OilRig, // IndustryCheck::OilRig
};

/** How near, in tiles, two industries of an island field type may stand: the distance that keeps conflicting types apart. */
static constexpr uint ISLAND_FIELD_SPACING = 14;

/**
 * Find a town for the industry, while checking for multiple industries in the same town.
 * @param tile Position of the industry to build.
 * @param type Industry type.
 * @param site Number of the layout it takes.
 * @param[out] t Pointer to return town for the new industry, \c nullptr is written if no good town can be found.
 * @return Succeeded or failed command.
 *
 * @pre \c *t != nullptr
 * @post \c *t points to a town on success, and \c nullptr on failure.
 */
static CommandCost FindTownForIndustry(TileIndex tile, IndustryType type, size_t site, Town **t)
{
	*t = ClosestTownFromTile(tile, UINT_MAX);

	if (_settings_game.economy.multiple_industry_per_town) return CommandCost();
	/* Islands are the oil fields, so wells there keep apart by distance instead of one per town (DESIGN.md Industries by region). */
	if (worldgen::IsIslandFieldTile(tile, type)) {
		for (const IndustryLocationCacheEntry &entry : Industry::industries[type]) {
			if (DistanceMax(tile, entry.tile) > ISLAND_FIELD_SPACING) continue;
			*t = nullptr;
			return CommandCost(STR_ERROR_INDUSTRY_TOO_CLOSE);
		}
		return CommandCost();
	}

	for (const IndustryLocationCacheEntry &entry : (*t)->industry_cache) {
		/* A town's tiny farm leaves room for a real one of its type. */
		if (entry.type == type && IsTownFarmSite(type, site) == IsTownFarmSite(type, std::max<uint8_t>(entry.selected_layout, 1) - 1U)) {
			*t = nullptr;
			return CommandCost(STR_ERROR_ONLY_ONE_ALLOWED_PER_TOWN);
		}
	}

	return CommandCost();
}

/** The town founding a store through #BuildTownStore, else nullptr, when a store needs a road its town built. */
static Town *_store_town = nullptr;
/** Whether the store #BuildTownStore founds can stand over houses. */
static bool _store_replaces = false;

/** How many tiles @p layout takes each way, its water checks included. */
Dimension IndustryLayoutSize(const IndustryTileLayout &layout)
{
	Dimension size{1, 1};
	for (const IndustryTileLayoutTile &it : layout) {
		size.width = static_cast<uint>(std::max<int>(size.width, it.ti.x + 1));
		size.height = static_cast<uint>(std::max<int>(size.height, it.ti.y + 1));
	}
	return size;
}

/** The bounds of @p layout with its north tile at @p tile, or nothing when they leave the map. */
std::optional<OrthogonalTileArea> IndustryLayoutArea(TileIndex tile, const IndustryTileLayout &layout)
{
	const Dimension size = IndustryLayoutSize(layout);
	if (TileX(tile) + size.width > Map::MaxX() || TileY(tile) + size.height > Map::MaxY()) return std::nullopt;
	return OrthogonalTileArea(tile, size.width, size.height);
}

/**
 * Find the town for a store at @p tile with @p layout: the town founding it, else the town whose own road borders it, without which a player cannot found one.
 * @param tile Position of the store.
 * @param layout Its tiles.
 * @param[out] t The store's town, or nullptr on failure.
 * @return Succeeded or failed command.
 */
static CommandCost FindTownForStore(TileIndex tile, const IndustryTileLayout &layout, Town **t)
{
	*t = _store_town;
	if (*t != nullptr) return CommandCost();
	const std::optional<OrthogonalTileArea> area = IndustryLayoutArea(tile, layout);
	if (!area.has_value()) return CommandCost(STR_ERROR_SITE_UNSUITABLE);
	*t = PeepStoreTownBeside(*area);
	if (*t == nullptr) return CommandCost(STR_ERROR_STORE_NEEDS_TOWN_ROAD);
	return CommandCost();
}

/** The water a sea industry stands on, in decimetres: at least @c least, and under @c below when that is not 0 (DESIGN.md Water depth). */
struct IndustryWaterDepths {
	uint8_t least = 0; ///< 0 for an industry that does not stand on water.
	uint8_t below = 0;
	StringID error = INVALID_STRING_ID;

	bool Holds(uint8_t depth) const { return depth >= this->least && (this->below == 0 || depth < this->below); }
};

static IndustryWaterDepths WaterDepthsOf(IndustryType type)
{
	if (IsPeepPlatformType(type)) return {WATER_DEPTH_DEEP, 0, STR_ERROR_INDUSTRY_NEEDS_DEEP_WATER};
	if (IsPeepBoatCrewType(type)) return {WATER_DEPTH_MEDIUM, 0, STR_ERROR_INDUSTRY_NEEDS_MEDIUM_WATER_OR_MORE};
	/* Fish farms are sheltered coastal pens, which open deep water is too rough for. */
	if (IsPeepFishFarmType(type)) return {WATER_DEPTH_MEDIUM, WATER_DEPTH_DEEP, STR_ERROR_INDUSTRY_NEEDS_MEDIUM_WATER};
	return {};
}

/** The shallowest and deepest water @p layout builds on at @p tile, or none on land. The water it only keeps clear can be any depth. */
static std::optional<std::pair<uint8_t, uint8_t>> BuiltWaterDepths(TileIndex tile, const IndustryTileLayout &layout)
{
	uint8_t shallowest = WATER_DEPTH_MAX;
	uint8_t deepest = 0;
	for (const IndustryTileLayoutTile &it : layout) {
		if (it.gfx == GFX_WATERTILE_SPECIALCHECK) continue;
		const TileIndex cur_tile = TileAddWrap(tile, it.ti.x, it.ti.y);
		if (!IsValidTile(cur_tile) || !IsTileType(cur_tile, TileType::Water) || !HasTileWaterGround(cur_tile)) continue;
		shallowest = std::min(shallowest, GetWaterDepth(cur_tile));
		deepest = std::max(deepest, GetWaterDepth(cur_tile));
	}
	if (deepest == 0) return std::nullopt;
	return std::pair{shallowest, deepest};
}

/** Whether the water under a sea industry of @p type at @p tile with @p layout is as deep as it works in. The refusal names the depth found. */
static CommandCost CheckIndustryWaterDepth(TileIndex tile, const IndustryTileLayout &layout, IndustryType type)
{
	const IndustryWaterDepths depths = WaterDepthsOf(type);
	if (depths.least == 0) return CommandCost();
	const auto built = BuiltWaterDepths(tile, layout);
	if (!built.has_value()) return CommandCost();
	const auto [shallowest, deepest] = *built;
	if (depths.Holds(shallowest) && depths.Holds(deepest)) return CommandCost();
	const uint8_t found = depths.Holds(shallowest) ? deepest : shallowest;
	CommandCost refusal(depths.error);
	if (IsLocalCompany()) refusal.SetEncodedMessage(GetEncodedString(depths.error, found, 1));
	return refusal;
}

/** Whether every tile of a store at @p tile with @p layout tops out at one height, as a house's must, since each stands on its own foundation. */
static CommandCost CheckStoreLevel(TileIndex tile, const IndustryTileLayout &layout)
{
	const int z = GetTileMaxZ(tile);
	for (const IndustryTileLayoutTile &it : layout) {
		if (GetTileMaxZ(TileAddWrap(tile, it.ti.x, it.ti.y)) != z) return CommandCost(STR_ERROR_LAND_SLOPED_IN_WRONG_DIRECTION);
	}
	return CommandCost();
}

bool IsSlopeRefused(Slope current, Slope refused)
{
	if (IsSteepSlope(current)) return true;
	if (current != SLOPE_FLAT) {
		if (IsSteepSlope(refused)) return true;

		Slope t = ComplementSlope(current);

		if ((refused & SLOPE_W) && (t & SLOPE_NW)) return true;
		if ((refused & SLOPE_S) && (t & SLOPE_NE)) return true;
		if ((refused & SLOPE_E) && (t & SLOPE_SW)) return true;
		if ((refused & SLOPE_N) && (t & SLOPE_SE)) return true;
	}

	return false;
}

/** @p refusal as one that names @p tile, which the error then marks on the map. */
static CommandCost RefusedOn(TileIndex tile, CommandCost refusal)
{
	refusal.SetTile(tile);
	return refusal;
}

/** Whether @p tile can be cleared for tile @p part of a new industry of @p type, or why not. */
CommandCost CheckIndustryTileFree(TileIndex tile, const IndustryTileLayoutTile &part, IndustryType type)
{
	if (!IsValidTile(tile)) return CommandCost(STR_ERROR_SITE_UNSUITABLE);

	const IndustryGfx gfx = GetTranslatedIndustryTileID(part.gfx);
	if (gfx == GFX_WATERTILE_SPECIALCHECK) {
		if (IsWaterTile(tile) && IsTileFlat(tile)) return CommandCost();
		return RefusedOn(tile, CommandCost(STR_ERROR_MUST_BE_BUILT_ON_WATER));
	}

	CommandCost vehicle = EnsureNoVehicleOnGround(tile);
	if (vehicle.Failed()) return RefusedOn(tile, std::move(vehicle));
	if (IsBridgeAbove(tile)) return RefusedOn(tile, CommandCost(STR_ERROR_MUST_DEMOLISH_BRIDGE_FIRST));

	const IndustryBehaviours ind_behav = GetIndustrySpec(type)->behaviour;
	const bool on_water = ind_behav.Test(IndustryBehaviour::BuiltOnWater);

	/* Perform land/water check if not disabled */
	if (!HasBit(GetIndustryTileSpec(gfx)->slopes_refused, 5) && (HasTileWaterClass(tile) && IsTileOnWater(tile)) != on_water) {
		return RefusedOn(tile, CommandCost(on_water ? STR_ERROR_MUST_BE_BUILT_ON_WATER : STR_ERROR_CAN_T_BUILD_ON_WATER));
	}

	if (ind_behav.Any({IndustryBehaviour::OnlyInTown, IndustryBehaviour::Town1200More}) || // Tile must be a house
			(ind_behav.Test(IndustryBehaviour::OnlyNearTown) && IsTileType(tile, TileType::House)) || // Tile is allowed to be a house (and it is a house)
			(_store_replaces && IsTileType(tile, TileType::House))) { // A town's store replaces its houses
		if (!IsTileType(tile, TileType::House)) return RefusedOn(tile, CommandCost(STR_ERROR_CAN_ONLY_BE_BUILT_IN_TOWNS));

		/* Clear the tiles as OWNER_TOWN to not affect town rating, and to not clear protected buildings */
		AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
		CommandCost clearing = Command<Commands::LandscapeClear>::Do({}, tile);
		return clearing.Failed() ? RefusedOn(tile, std::move(clearing)) : CommandCost();
	}

	/* Clear the tiles, but do not affect town ratings */
	DoCommandFlags flags{DoCommandFlag::Auto, DoCommandFlag::NoTestTownRating, DoCommandFlag::NoModifyTownRating, DoCommandFlag::QueryCost};
	if (on_water && IsWaterTile(tile)) flags.Set(DoCommandFlag::AllowRemoveWater);
	CommandCost clearing = Command<Commands::LandscapeClear>::Do(flags, tile);
	return clearing.Failed() ? RefusedOn(tile, std::move(clearing)) : CommandCost();
}

/**
 * Are the tiles of the industry free?
 * @param tile                    Position to check.
 * @param layout                  Industry tiles table.
 * @param type                    Type of the industry.
 * @return Failed or succeeded command.
 */
static CommandCost CheckIfIndustryTilesAreFree(TileIndex tile, const IndustryTileLayout &layout, IndustryType type)
{
	for (const IndustryTileLayoutTile &part : layout) {
		CommandCost ret = CheckIndustryTileFree(TileAddWrap(tile, part.ti.x, part.ti.y), part, type);
		if (ret.Failed()) return ret;
	}
	return CommandCost();
}

/** Whether a tile of @p layout checks its own slope, so the site is built on the land as it lies. */
static bool ChecksOwnSlopes(const IndustryTileLayout &layout)
{
	return std::ranges::any_of(layout, [](const IndustryTileLayoutTile &part) {
		const IndustryGfx gfx = GetTranslatedIndustryTileID(part.gfx);
		return gfx != GFX_WATERTILE_SPECIALCHECK && GetIndustryTileSpec(gfx)->callback_mask.Test(IndustryTileCallbackMask::ShapeCheck);
	});
}

/** Whether the slope of @p tile, on the map, takes tile @p part of the site @p ask, or why not. */
CommandCost CheckIndustryTileSlope(TileIndex tile, const IndustryTileLayoutTile &part, const IndustrySiteAsk &ask)
{
	const IndustryGfx gfx = GetTranslatedIndustryTileID(part.gfx);
	if (gfx == GFX_WATERTILE_SPECIALCHECK) return CommandCost();

	const IndustryTileSpec *its = GetIndustryTileSpec(gfx);
	if (its->callback_mask.Test(IndustryTileCallbackMask::ShapeCheck)) {
		CommandCost ret = PerformIndustryTileSlopeCheck(ask.tile, tile, its, ask.type, gfx, ask.layout, ask.random_bits, ask.founder, ask.call);
		return ret.Failed() ? RefusedOn(tile, std::move(ret)) : CommandCost();
	}
	if (IsSlopeRefused(GetTileSlope(tile), its->slopes_refused)) return RefusedOn(tile, CommandCost(STR_ERROR_LAND_SLOPED_IN_WRONG_DIRECTION));
	return CommandCost();
}

/** Checks the slopes under the site @p ask with the tiles @p layout, once #CheckIfIndustryTilesAreFree has passed it. */
static CommandCost CheckIfIndustryTileSlopes(const IndustryTileLayout &layout, const IndustrySiteAsk &ask)
{
	/* It is almost impossible to have a fully flat land in TG, so what we
	 *  do is that we check if we can make the land flat later on. See
	 *  PlanIndustryLevelling(). */
	if (_settings_game.game_creation.land_generator == LG_TERRAGENESIS && _generating_world && !_ignore_industry_restrictions && !ChecksOwnSlopes(layout)) return CommandCost();

	for (const IndustryTileLayoutTile &part : layout) {
		CommandCost ret = CheckIndustryTileSlope(TileAddWrap(ask.tile, part.ti.x, part.ti.y), part, ask);
		if (ret.Failed()) return ret;
	}
	return CommandCost();
}

/**
 * Is the industry allowed to be built at this place for the town?
 * @param tile Tile to construct the industry.
 * @param type Type of the industry.
 * @param t    Town authority that the industry belongs to.
 * @return Succeeded or failed command.
 */
static CommandCost CheckIfIndustryIsAllowed(TileIndex tile, IndustryType type, const Town *t)
{
	if (GetIndustrySpec(type)->behaviour.Test(IndustryBehaviour::Town1200More) && t->cache.population < 1200) {
		return CommandCost(STR_ERROR_CAN_ONLY_BE_BUILT_IN_TOWNS_WITH_POPULATION_OF_1200);
	}

	if (GetIndustrySpec(type)->behaviour.Test(IndustryBehaviour::OnlyNearTown) && DistanceMax(t->xy, tile) > 9) {
		return CommandCost(STR_ERROR_CAN_ONLY_BE_BUILT_NEAR_TOWN_CENTER);
	}

	if (type == IT_OIL_RIG &&
			(IsTunnelInWay(tile, 0) ||
			IsTunnelInWay(tile + TileDiffXY(0, 1), 0) ||
			IsTunnelInWay(tile + TileDiffXY(1, 2), 0))) return CommandCost(STR_ERROR_NO_DRILLING_ABOVE_CHUNNEL);

	return CommandCost();
}

static bool CheckCanTerraformSurroundingTiles(TileIndex tile, uint height, int internal)
{
	/* Check if we don't leave the map */
	if (TileX(tile) == 0 || TileY(tile) == 0 || GetTileType(tile) == TileType::Void) return false;

	TileArea ta(tile - TileDiffXY(1, 1), 2, 2);
	for (TileIndex tile_walk : ta) {
		uint curh = TileHeight(tile_walk);
		/* Is the tile clear? */
		if ((GetTileType(tile_walk) != TileType::Clear) && (GetTileType(tile_walk) != TileType::Trees)) return false;

		/* Don't allow too big of a change if this is the sub-tile check */
		if (internal != 0 && Delta(curh, height) > 1) return false;

		/* Different height, so the surrounding tiles of this tile
		 *  has to be correct too (in level, or almost in level)
		 *  else you get a chain-reaction of terraforming. */
		if (internal == 0 && curh != height) {
			if (TileX(tile_walk) == 0 || TileY(tile_walk) == 0 || !CheckCanTerraformSurroundingTiles(tile_walk + TileDiffXY(-1, -1), height, internal + 1)) {
				return false;
			}
		}
	}

	return true;
}

/** The corners round @p layout at @p tile and the @p platform tiles of flat land about it, as the tiles whose north corners they are. */
static TileArea IndustryPlatformCorners(TileIndex tile, const IndustryTileLayout &layout, uint platform)
{
	int max_x = 0;
	int max_y = 0;

	/* Finds dimensions of largest variant of this industry */
	for (const IndustryTileLayoutTile &it : layout) {
		if (it.gfx == GFX_WATERTILE_SPECIALCHECK) continue; // watercheck tiles don't count for footprint size
		if (it.ti.x > max_x) max_x = it.ti.x;
		if (it.ti.y > max_y) max_y = it.ti.y;
	}

	const int border = static_cast<int>(platform);
	return TileArea(tile + TileDiffXY(-border, -border), max_x + 2 + 2 * border, max_y + 2 + 2 * border);
}

/** Whether founding @p type on @p layout levels its land where it can. Water is flat, and a sea industry's shore base may stand on a coast slope. */
static bool LevelsIndustrySite(IndustryType type, const IndustryTileLayout &layout)
{
	return !GetIndustrySpec(type)->behaviour.Test(IndustryBehaviour::BuiltOnWater) && !ChecksOwnSlopes(layout);
}

/** Tiles of flat land levelled round an industry of @p type. A flat border never meets the sea, since a shore slope lies between, so a water-side industry levels its footprint only (DESIGN.md Freight reach of a stop). */
static uint IndustryPlatform(IndustryType type)
{
	return worldgen::NeedsWaterSide(type) ? 0 : _settings_game.construction.industry_platform;
}

/**
 * The corners that founding an industry of @p type on its layout @p layout_index at @p tile gives another height, the site's own first, then the land
 * round it that follows as it does with any terraforming. Nothing when the site stands on the land as it lies, as it cannot all be levelled.
 */
std::optional<std::vector<LevelledCorner>> PlanIndustryLevelling(TileIndex tile, IndustryType type, size_t layout_index)
{
	const IndustryTileLayout &layout = GetIndustrySpec(type)->layouts[layout_index];
	if (!LevelsIndustrySite(type, layout)) return std::nullopt;
	const uint platform = IndustryPlatform(type);
	if (TileX(tile) <= platform + 1U || TileY(tile) <= platform + 1U) return std::nullopt;
	const TileArea site = IndustryPlatformCorners(tile, layout, platform);
	if (TileX(site.tile) + site.w >= Map::MaxX() || TileY(site.tile) + site.h >= Map::MaxY()) return std::nullopt;

	const int level = TileHeight(tile);
	for (const TileIndex corner : site) {
		if (static_cast<int>(TileHeight(corner)) != level && !CheckCanTerraformSurroundingTiles(corner, level, 0)) return std::nullopt;
	}

	const int site_x = TileX(site.tile);
	const int site_y = TileY(site.tile);
	std::vector<LevelledCorner> corners;
	/* A corner away from the site may differ from it by one level a step, so no ring past the first unmoved one moves. */
	for (int reach = 0;; reach++) {
		const size_t moved_before = corners.size();
		TileArea around = site;
		around.Expand(reach);
		for (const TileIndex corner : around) {
			const int x = TileX(corner);
			const int y = TileY(corner);
			const int dx = std::max({site_x - x, x - (site_x + site.w - 1), 0});
			const int dy = std::max({site_y - y, y - (site_y + site.h - 1), 0});
			if (dx + dy != reach) continue;
			const int height_before = TileHeight(corner);
			const int height = Clamp(height_before, level - reach, level + reach);
			if (height != height_before) corners.emplace_back(corner, static_cast<uint8_t>(height));
		}
		if (reach > 0 && corners.size() == moved_before) break;
	}

	/* _current_company is OWNER_NONE for randomly generated industries and in editor, or the company who funded or prospected the industry.
	 * Perform terraforming as OWNER_TOWN to disable autoslope and town ratings. */
	const AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
	if (!CanLevelLand(corners, DoCommandFlag::NoWater)) return std::nullopt;
	return corners;
}

/** Gives @p corners, as #PlanIndustryLevelling found them, their heights. It is free, since the test run of the founding names no cost for it. */
static void LevelIndustrySite(std::span<const LevelledCorner> corners)
{
	const AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
	for (const LevelledCorner &corner : corners) {
		while (TileHeight(corner.tile) != corner.height) {
			const bool up = TileHeight(corner.tile) < corner.height;
			if (Command<Commands::TerraformLand>::Do({DoCommandFlag::NoWater, DoCommandFlag::Execute}, corner.tile, SLOPE_N, up).Failed()) return;
		}
	}
}

/**
 * Check that the new industry is far enough from conflicting industries.
 * @param tile Tile to construct the industry.
 * @param type Type of the new industry.
 * @return Succeeded or failed command.
 */
static CommandCost CheckIfFarEnoughFromConflictingIndustry(TileIndex tile, IndustryType type)
{
	const IndustrySpec *indspec = GetIndustrySpec(type);

	for (IndustryType conflicting_type : indspec->conflicting) {
		if (conflicting_type == IT_INVALID) continue;

		for (const IndustryLocationCacheEntry &entry : Industry::industries[conflicting_type]) {
			/* Within 14 tiles from another industry is considered close */
			if (DistanceMax(tile, entry.tile) > 14) continue;

			return CommandCost(STR_ERROR_INDUSTRY_TOO_CLOSE);
		}
	}
	return CommandCost();
}

/**
 * Advertise about a new industry opening.
 * @param ind Industry being opened.
 */
static void AdvertiseIndustryOpening(const Industry *ind)
{
	const IndustrySpec *ind_spc = GetIndustrySpec(ind->type);
	EncodedString headline;
	if (ind_spc->new_industry_text > STR_LAST_STRINGID) {
		headline = GetEncodedString(ind_spc->new_industry_text, ind_spc->name, STR_TOWN_NAME, ind->town->index);
	} else {
		headline = GetEncodedString(ind_spc->new_industry_text, ind_spc->name, ind->town->index);
	}
	AddIndustryNewsItem(std::move(headline), NewsType::IndustryOpen, ind->index);
	AI::BroadcastNewEvent(new ScriptEventIndustryOpen(ind->index));
	Game::NewEvent(new ScriptEventIndustryOpen(ind->index));
}

/**
 * Populate an industry's list of nearby stations, and if it accepts any cargo, also
 * add the industry to each station's nearby industry list.
 * @param ind Industry
 */
void PopulateStationsNearby(Industry *ind)
{
	if (ind->neutral_station != nullptr && !_settings_game.station.serve_neutral_industries) {
		/* Industry has a neutral station. Use it and ignore any other nearby stations. */
		ind->stations_near.insert(ind->neutral_station);
		ind->neutral_station->industries_near.clear();
		ind->neutral_station->industries_near.insert(IndustryListEntry{0, ind});
		return;
	}

	ForAllStationsReachingIndustry(ind->location, ind->index, [ind](Station *st, TileIndex tile) {
		ind->stations_near.insert(st);
		st->AddIndustryToDeliver(ind, tile);
		return false;
	});
}

/** Tiles @p layout builds on, its water check tiles left out. */
static uint LayoutBuildTiles(const IndustryTileLayout &layout)
{
	return static_cast<uint>(std::ranges::count_if(layout, [](const IndustryTileLayoutTile &it) { return it.gfx != GFX_WATERTILE_SPECIALCHECK; }));
}

/** Starting rate of layout @p layout_index in 256ths of the table rate. Half at the type's smallest layout, 1.5 times at its largest, in a straight line by tile count. None when all its layouts are one size. */
static std::optional<uint> LayoutRateFactor(const IndustrySpec *indspec, size_t layout_index)
{
	uint smallest = UINT_MAX;
	uint largest = 0;
	for (const IndustryTileLayout &layout : indspec->layouts) {
		const uint tiles = LayoutBuildTiles(layout);
		smallest = std::min(smallest, tiles);
		largest = std::max(largest, tiles);
	}
	if (largest == smallest) return std::nullopt;
	const uint tiles = LayoutBuildTiles(indspec->layouts[layout_index]);
	return 128 + 256 * (tiles - smallest) / (largest - smallest);
}

/** The rate an industry of @p type founded on @p layout makes its produced slot @p slot at, or nullopt when the founding draws it at random. */
std::optional<uint8_t> IndustryStartRate(IndustryType type, size_t layout, size_t slot)
{
	if (IsSizedIndustryType(type)) return IndustryFoundingRate(type, layout, slot);
	const IndustrySpec *spec = GetIndustrySpec(type);
	const uint8_t table = spec->production_rate[slot];
	if (spec->UsesOriginalEconomy()) return table;
	const std::optional<uint> factor = LayoutRateFactor(spec, layout);
	if (!factor.has_value()) return std::nullopt;
	return ClampTo<uint8_t>(*factor * table >> 8);
}

/** Sets what the drawers and looks callbacks of @p i read, for the site @p ask in town @p t. The ghost of an industry calls it too, so both look alike (docs/ui/fund-window.md). */
void SetIndustryLook(Industry *i, const IndustrySiteAsk &ask, Town *t)
{
	i->location = TileArea(ask.tile, 1, 1);
	i->type = ask.type;
	i->town = t;
	i->founder = ask.founder;
	i->random = ask.random_bits;
	i->random_colour = static_cast<Colours>(GB(ask.random_bits, 12, 4));

	i->construction_date = CalTime::CurDate();
	i->construction_type = (_game_mode == GameMode::Editor) ? IndustryConstructionType::ScenarioEditor :
			(_generating_world ? IndustryConstructionType::MapGeneration : IndustryConstructionType::Gameplay);

	/* Adding 1 here makes it conform to specs of var44 of varaction2 for industries
	 * 0 = created prior of newindustries
	 * else, chosen layout + 1 */
	i->selected_layout = static_cast<uint8_t>(ask.layout + 1);

	i->prod_level = PRODLEVEL_DEFAULT;
}

/** Gives @p i the colour its set decides, if it does. Call it once the fields of #SetIndustryLook stand. */
void DecideIndustryColour(Industry *i)
{
	const IndustrySpec *indspec = GetIndustrySpec(i->type);
	if (!indspec->callback_mask.Test(IndustryCallbackMask::DecideColour)) return;

	const uint16_t res = GetIndustryCallback(CBID_INDUSTRY_DECIDE_COLOUR, 0, 0, i, i->type, INVALID_TILE);
	if (res == CALLBACK_FAILED) return;
	if (GB(res, 4, 11) != 0) ErrorUnknownCallbackResult(indspec->grf_prop.grfid, CBID_INDUSTRY_DECIDE_COLOUR, res);
	i->random_colour = static_cast<Colours>(GB(res, 0, 4));
}

/**
 * Put an industry on the map.
 * @param i          Just allocated poolitem, mostly empty.
 * @param ask        Its site.
 * @param t          Nearest town.
 * @param farm_front The side a farm's yard faces.
 */
static void DoCreateNewIndustry(Industry *i, const IndustrySiteAsk &ask, Town *t, DiagDirection farm_front)
{
	const IndustryType type = ask.type;
	const size_t layout_index = ask.layout;
	const IndustrySpec *indspec = GetIndustrySpec(type);

	SetIndustryLook(i, ask, t);

	i->produced_cargo_count = 0;
	for (size_t index = 0; index < std::size(indspec->produced_cargo); ++index) {
		if (IsValidCargoType(indspec->produced_cargo[index])) {
			i->produced_cargo_count = static_cast<uint8_t>(index + 1);
		}
	}
	i->produced = std::make_unique<Industry::ProducedCargo[]>(i->produced_cargo_count);
	for (uint8_t index = 0; index < i->produced_cargo_count; ++index) {
		Industry::ProducedCargo &p = i->produced[index];
		p.cargo = indspec->produced_cargo[index];
		p.rate = indspec->production_rate[index];
	}

	i->accepted_cargo_count = 0;
	for (size_t index = 0; index < std::size(indspec->accepts_cargo); ++index) {
		if (IsValidCargoType(indspec->accepts_cargo[index])) {
			i->accepted_cargo_count = static_cast<uint8_t>(index + 1);
		}
	}
	i->accepted = std::make_unique<Industry::AcceptedCargo[]>(i->accepted_cargo_count);
	for (uint8_t index = 0; index < i->accepted_cargo_count; ++index) {
		Industry::AcceptedCargo &a = i->accepted[index];
		a.cargo = indspec->accepts_cargo[index];
	}

	/* The layout sets the starting rate, so a big site makes more (DESIGN.md Industry size at a glance). A type with one size of layout keeps stock's random draw. */
	for (size_t slot = 0; slot < i->Produced().size(); slot++) {
		uint8_t &rate = i->Produced()[slot].rate;
		const std::optional<uint8_t> start = IndustryStartRate(type, layout_index, slot);
		rate = start.has_value() ? *start : ClampTo<uint8_t>((RandomRange(256) + 128) * rate >> 8);
	}
	if (IndustryRoleOf(type) == IndustryRole::Factory) i->work_share = IndustryFoundingShare(type, layout_index);

	i->owner = OWNER_NONE;

	const uint16_t r = Random();
	i->counter = GB(r, 4, 12);
	i->was_cargo_delivered = false;
	i->last_prod_year = EconTime::CurYear();
	i->ctlflags = {};

	i->exclusive_supplier = INVALID_OWNER;
	i->exclusive_consumer = INVALID_OWNER;

	/* Call callbacks after the regular fields got initialised. */

	if (indspec->callback_mask.Test(IndustryCallbackMask::ProdChangeBuild)) {
		uint16_t res = GetIndustryCallback(CBID_INDUSTRY_PROD_CHANGE_BUILD, 0, Random(), i, type, INVALID_TILE);
		if (res != CALLBACK_FAILED) {
			if (res < PRODLEVEL_MINIMUM || res > PRODLEVEL_MAXIMUM) {
				ErrorUnknownCallbackResult(indspec->grf_prop.grfid, CBID_INDUSTRY_PROD_CHANGE_BUILD, res);
			} else {
				i->prod_level = res;
				i->RecomputeProductionMultipliers();
			}
		}
	}

	if (_generating_world) {
		if (indspec->callback_mask.Test(IndustryCallbackMask::Production256Ticks)) {
			IndustryProductionCallback(i, 1);
			for (auto &p : i->Produced()) {
				if (IsValidCargoType(p.cargo)) p.history[LAST_MONTH].production = p.waiting * 8;
				p.waiting = 0;
			}
		}

		for (size_t slot = 0; slot < i->Produced().size(); slot++) {
			i->Produced()[slot].history[LAST_MONTH].production += PeepLastMonthProduction(i, slot);
		}

		UpdateValidHistory(i->valid_history, HISTORY_YEAR, EconTime::CurMonth());
	}

	DecideIndustryColour(i);

	if (indspec->callback_mask.Test(IndustryCallbackMask::InputCargoTypes)) {
		/* Clear all input cargo types */
		i->accepted_cargo_count = 0;
		i->accepted.reset();

		uint8_t cargo_count = 0;
		std::array<CargoType, INDUSTRY_NUM_INPUTS> accepts_cargo{};

		/* Query actual types */
		uint maxcargoes = indspec->behaviour.Test(IndustryBehaviour::CargoTypesUnlimited) ? INDUSTRY_NUM_INPUTS : 3;
		for (uint j = 0; j < maxcargoes; j++) {
			uint16_t res = GetIndustryCallback(CBID_INDUSTRY_INPUT_CARGO_TYPES, j, 0, i, type, INVALID_TILE);
			if (res == CALLBACK_FAILED || GB(res, 0, 8) == UINT8_MAX) break;
			if (indspec->grf_prop.grffile->grf_version >= 8 && res >= 0x100) {
				ErrorUnknownCallbackResult(indspec->grf_prop.grfid, CBID_INDUSTRY_INPUT_CARGO_TYPES, res);
				break;
			}
			CargoType cargo = GetCargoTranslation(GB(res, 0, 8), indspec->grf_prop.grffile);
			/* Industries without "unlimited" cargo types support depend on the specific order/slots of cargo types.
			 * They need to be able to blank out specific slots without aborting the callback sequence,
			 * and solve this by returning undefined cargo indexes. Skip these. */
			if (!IsValidCargoType(cargo) && !indspec->behaviour.Test(IndustryBehaviour::CargoTypesUnlimited)) {
				/* As slots are allocated as needed now, this means we do need to add a slot for the invalid cargo. */
				accepts_cargo[cargo_count] = INVALID_CARGO;
				cargo_count++;
				continue;
			}
			/* Verify valid cargo */
			if (std::ranges::find(indspec->accepts_cargo, cargo) == std::end(indspec->accepts_cargo)) {
				/* Cargo not in spec, error in NewGRF */
				ErrorUnknownCallbackResult(indspec->grf_prop.grfid, CBID_INDUSTRY_INPUT_CARGO_TYPES, res);
				break;
			}
			if (std::find(accepts_cargo.begin(), accepts_cargo.begin() + cargo_count, cargo) != accepts_cargo.begin() + cargo_count) {
				/* Duplicate cargo */
				ErrorUnknownCallbackResult(indspec->grf_prop.grfid, CBID_INDUSTRY_INPUT_CARGO_TYPES, res);
				break;
			}
			accepts_cargo[cargo_count] = cargo;
			cargo_count++;
		}

		i->accepted_cargo_count = cargo_count;
		i->accepted = std::make_unique<Industry::AcceptedCargo[]>(cargo_count);
		for (uint8_t index = 0; index < cargo_count; ++index) {
			Industry::AcceptedCargo &a = i->accepted[index];
			a.cargo = accepts_cargo[index];
		}
	}

	if (indspec->callback_mask.Test(IndustryCallbackMask::OutputCargoTypes)) {
		/* Clear all output cargo types */
		i->produced_cargo_count = 0;
		i->produced.reset();

		uint8_t cargo_count = 0;
		std::array<CargoType, INDUSTRY_NUM_INPUTS> produced_cargo{};

		/* Query actual types */
		uint maxcargoes = indspec->behaviour.Test(IndustryBehaviour::CargoTypesUnlimited) ? INDUSTRY_NUM_OUTPUTS : 2;
		for (uint j = 0; j < maxcargoes; j++) {
			uint16_t res = GetIndustryCallback(CBID_INDUSTRY_OUTPUT_CARGO_TYPES, j, 0, i, type, INVALID_TILE);
			if (res == CALLBACK_FAILED || GB(res, 0, 8) == UINT8_MAX) break;
			if (indspec->grf_prop.grffile->grf_version >= 8 && res >= 0x100) {
				ErrorUnknownCallbackResult(indspec->grf_prop.grfid, CBID_INDUSTRY_OUTPUT_CARGO_TYPES, res);
				break;
			}
			CargoType cargo = GetCargoTranslation(GB(res, 0, 8), indspec->grf_prop.grffile);
			/* Allow older GRFs to skip slots. */
			if (!IsValidCargoType(cargo) && !indspec->behaviour.Test(IndustryBehaviour::CargoTypesUnlimited)) {
				/* As slots are allocated as needed now, this means we do need to add a slot for the invalid cargo. */
				produced_cargo[cargo_count] = INVALID_CARGO;
				cargo_count++;
				continue;
			}
			/* Verify valid cargo */
			if (std::ranges::find(indspec->produced_cargo, cargo) == std::end(indspec->produced_cargo)) {
				/* Cargo not in spec, error in NewGRF */
				ErrorUnknownCallbackResult(indspec->grf_prop.grfid, CBID_INDUSTRY_OUTPUT_CARGO_TYPES, res);
				break;
			}
			if (std::find(produced_cargo.begin(), produced_cargo.begin() + cargo_count, cargo) != produced_cargo.begin() + cargo_count) {
				/* Duplicate cargo */
				ErrorUnknownCallbackResult(indspec->grf_prop.grfid, CBID_INDUSTRY_OUTPUT_CARGO_TYPES, res);
				break;
			}
			produced_cargo[cargo_count] = cargo;
			cargo_count++;
		}

		i->produced_cargo_count = cargo_count;
		i->produced = std::make_unique<Industry::ProducedCargo[]>(cargo_count);
		for (uint8_t index = 0; index < cargo_count; ++index) {
			Industry::ProducedCargo &p = i->produced[index];
			p.cargo = produced_cargo[index];
		}
	}

	PlantIndustrySite(i, ask.tile, layout_index, false);

	if (IsFieldFarm(i)) {
		i->farm_front = farm_front;
		PlantNewFarm(i);
	}
	InvalidateWindowData(WindowClass::IndustryDirectory, 0, IDIWD_FORCE_REBUILD);
	SetWindowDirty(WindowClass::BuildIndustry, 0);

	if (!_generating_world) {
		PopulateStationsNearby(i);
		/* The stops beside it settle its trades, in station index order on every client (DESIGN.md Freight reach of a stop). */
		for (Station *st : i->stations_near) SettleStopTrades(st, {i->index}, IndustryID::Invalid());
	}
	OnPeepIndustryBuilt(i);
	if (_game_mode == GameMode::Normal) RegisterGameEvents(GEF_INDUSTRY_CREATE);
}

/** Whether a council picks the site being checked, in its own ring past its town's edge (DESIGN.md Council sponsor sites). */
static bool _council_site = false;
/** Whether a company funds the industry being checked at a tile it picked, which may stand by a trade partner (DESIGN.md Freight reach of a stop). */
static bool _chosen_industry_tile = false;

/**
 * Helper function for Build/Fund an industry
 * @param tile tile where industry is built
 * @param type of industry to build
 * @param flags of operations to conduct
 * @param indspec pointer to industry specifications
 * @param layout_index the index of the itsepc to build/fund
 * @param random_var8f random seed (possibly) used by industries
 * @param random_initial_bits The random bits the industry is going to have after construction.
 * @param founder Founder of the industry
 * @param creation_type The circumstances the industry is created under.
 * @param[out] ip Pointer to store newly created industry.
 * @return Succeeded or failed command.
 *
 * @post \c *ip contains the newly created industry if all checks are successful and the \a flags request actual creation, else it contains \c nullptr afterwards.
 */
static CommandCost CreateNewIndustryHelper(TileIndex tile, IndustryType type, DoCommandFlags flags, const IndustrySpec *indspec, size_t layout_index, uint32_t random_var8f, uint16_t random_initial_bits, Owner founder, IndustryAvailabilityCallType creation_type, Industry **ip)
{
	if (!Industry::CanAllocateItem()) return CommandCost(STR_ERROR_TOO_MANY_INDUSTRIES);

	assert(layout_index < indspec->layouts.size());
	const IndustryTileLayout &layout = indspec->layouts[layout_index];
	const IndustrySiteAsk ask{tile, type, layout_index, random_initial_bits, founder, creation_type};

	*ip = nullptr;

	/* 1. Cheap: Built-in checks on industry level. */
	CommandCost ret = CheckIfFarEnoughFromConflictingIndustry(tile, type);
	if (ret.Failed()) return ret;

	Town *t = nullptr;
	const bool store = IsPeepStoreType(type);
	ret = store ? FindTownForStore(tile, layout, &t) : FindTownForIndustry(tile, type, layout_index, &t);
	if (ret.Failed()) return ret;
	assert(t != nullptr);

	ret = CheckIfIndustryIsAllowed(tile, type, t);
	if (ret.Failed()) return ret;

	if (!store && _game_mode != GameMode::Editor) {
		const StringID region_error = worldgen::IndustryRegionError(tile, type, _council_site);
		if (region_error != INVALID_STRING_ID) return CommandCost(region_error);
	}

	/* 2. Built-in checks on industry tiles. */
	std::vector<ClearedObjectArea> object_areas(_cleared_object_areas);
	ret = CheckIfIndustryTilesAreFree(tile, layout, type);
	_cleared_object_areas = std::move(object_areas);
	if (ret.Failed()) return ret;
	if (!_ignore_industry_restrictions) {
		ret = CheckIndustryWaterDepth(tile, layout, type);
		if (ret.Failed()) return ret;
	}
	if (_game_mode != GameMode::Editor) {
		ret = CheckIndustryRing(tile, layout, type, _chosen_industry_tile);
		if (ret.Failed()) return ret;
	}
	if (store) {
		ret = CheckStoreLevel(tile, layout);
		if (ret.Failed()) return ret;
	}

	/* 3. NewGRF-defined checks on industry level. */
	bool deferred_location_check = false;
	const IndustrySpec *spec = GetIndustrySpec(type);
	if (spec->callback_mask.Test(IndustryCallbackMask::Location)) {
		if (spec->behaviour.Test(IndustryBehaviour::ExpensiveLocationCallback)) {
			deferred_location_check = true;
		} else {
			ret = CheckIfCallBackAllowsCreation(tile, type, layout_index, random_var8f, random_initial_bits, founder, creation_type);
		}
	} else {
		ret = _check_new_industry_procs[indspec->check_proc](tile);
	}
	if (ret.Failed()) return ret;

	/* 4. Expensive: NewGRF-defined checks on industry tiles. */
	ret = CheckIfIndustryTileSlopes(layout, ask);
	if (ret.Failed()) return ret;

	if (_settings_game.game_creation.land_generator == LG_TERRAGENESIS && _generating_world && !_ignore_industry_restrictions &&
			LevelsIndustrySite(type, layout) && !PlanIndustryLevelling(tile, type, layout_index).has_value()) {
		return CommandCost(STR_ERROR_SITE_UNSUITABLE);
	}

	/* 3a. NewGRF-defined checks on industry level (deferred). */
	if (deferred_location_check) {
		ret = CheckIfCallBackAllowsCreation(tile, type, layout_index, random_var8f, random_initial_bits, founder, creation_type);
		if (ret.Failed()) return ret;
	}

	DiagDirection farm_front = DiagDirection::NE;
	if (IsFieldFarmType(type)) {
		const std::optional<DiagDirection> front = PickFarmFront(tile, layout, t != nullptr ? t->xy : tile, FarmRoomNeeded(type, layout_index));
		if (!front.has_value()) return CommandCost(STR_ERROR_NO_ROOM_FOR_FARM_FIELDS);
		farm_front = *front;
	}

	if (flags.Test(DoCommandFlag::Execute)) {
		*ip = Industry::Create(tile);
		const std::optional<std::vector<LevelledCorner>> levelled = PlanIndustryLevelling(tile, type, layout_index);
		if (levelled.has_value()) LevelIndustrySite(*levelled);
		DoCreateNewIndustry(*ip, ask, t, farm_front);
	}

	return CommandCost();
}

/**
 * Tries @p found on the layouts a new industry of @p type that nobody picked a size for can take: the small site of a sized type founded in play, else each
 * one from the one after @p first until one works.
 */
template <typename Fn>
static CommandCost FoundOnAnyLayout(IndustryType type, size_t first, Fn found)
{
	const std::optional<size_t> site = _game_mode == GameMode::Editor ? std::nullopt : IndustrySiteInPlay(type);
	if (site.has_value()) return found(*site);
	CommandCost ret(STR_ERROR_SITE_UNSUITABLE);
	const size_t layouts = GetIndustrySpec(type)->layouts.size();
	for (size_t tried = 1; tried <= layouts; tried++) {
		ret = found((first + tried) % layouts);
		if (ret.Succeeded()) break;
	}
	return ret;
}

/**
 * Build/Fund an industry
 * @param flags of operations to conduct
 * @param tile tile where industry is built
 * @param it industry type see build_industry.h and see industry.h
 * @param layout The layout to build, one of #IndustryLayoutsOffered, or #ANY_INDUSTRY_LAYOUT
 * @param fund false = prospect, true = fund (only valid if current company is DEITY)
 * @param seed seed to use for desyncfree randomisations
 * @return the cost of this operation or an error
 */
CommandCost CmdBuildIndustry(DoCommandFlags flags, TileIndex tile, IndustryType it, uint32_t layout, bool fund, uint32_t seed)
{
	if (it >= NUM_INDUSTRYTYPES) return CMD_ERROR;

	const IndustrySpec *indspec = GetIndustrySpec(it);

	/* Check if the to-be built/founded industry is available for this climate. */
	if (!indspec->enabled || indspec->layouts.empty()) return CMD_ERROR;
	if (Town::GetNumItems() == 0) return CommandCost(STR_ERROR_MUST_FOUND_TOWN_FIRST);

	/* If the setting for raw-material industries is not on, you cannot build raw-material industries.
	 * Raw material industries are industries that do not accept cargo (at least for now) */
	if (_game_mode != GameMode::Editor && _current_company != OWNER_DEITY && _settings_game.construction.raw_industry_construction == 0 && indspec->IsRawIndustry()) {
		return CMD_ERROR;
	}

	if (_game_mode != GameMode::Editor && GetIndustryProbabilityCallback(it, _current_company == OWNER_DEITY ? IndustryAvailabilityCallType::RandomCreation : IndustryAvailabilityCallType::UserCreation, 1) == 0) {
		return CMD_ERROR;
	}

	Randomizer randomizer;
	randomizer.SetSeed(seed);
	uint16_t random_initial_bits = GB(seed, 0, 16);
	uint32_t random_var8f = randomizer.Next();
	size_t num_layouts = indspec->layouts.size();
	CommandCost ret = CommandCost(STR_ERROR_SITE_UNSUITABLE);
	const bool deity_prospect = _current_company == OWNER_DEITY && !fund;
	std::optional<size_t> site_picked;

	Industry *ind = nullptr;
	/* One read of the land serves every try and layout below, and the new industry's crew. */
	worldgen::IndustryRegionScope regions;
	if (deity_prospect || (_game_mode != GameMode::Editor && _current_company != OWNER_DEITY && _settings_game.construction.raw_industry_construction == 2 && indspec->IsRawIndustry())) {
		if (flags.Test(DoCommandFlag::Execute)) {
			/* Prospecting has a chance to fail, however we cannot guarantee that something can
			 * be built on the map, so the chance gets lower when the map is fuller, but there
			 * is nothing we can really do about that. */
			bool prospect_success = deity_prospect || Random() <= indspec->prospecting_chance;
			if (prospect_success) {
				/* Prospected industries are build as OWNER_TOWN to not e.g. be build on owned land of the founder */
				IndustryAvailabilityCallType calltype = _current_company == OWNER_DEITY ? IndustryAvailabilityCallType::RandomCreation : IndustryAvailabilityCallType::ProspectCreation;
				AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
				for (int i = 0; i < 5000; i++) {
					/* We should not have more than one Random() in a function call
					 * because parameter evaluation order is not guaranteed in the c++ standard
					 */
					tile = worldgen::DrawIndustryRegionTile(it);
					const size_t layout_random = RandomRange(static_cast<uint32_t>(num_layouts));
					ret = FoundOnAnyLayout(it, layout_random, [&](size_t tried) {
						return CreateNewIndustryHelper(tile, it, flags, indspec, tried, random_var8f, random_initial_bits, cur_company.GetOriginalValue(), calltype, &ind);
					});
					if (ret.Succeeded()) break;
				}
			}
			if (ret.Failed() && IsLocalCompany()) {
				if (prospect_success) {
					ShowErrorMessage(GetEncodedString(STR_ERROR_CAN_T_PROSPECT_INDUSTRY), GetEncodedString(STR_ERROR_NO_SUITABLE_PLACES_FOR_PROSPECTING), WarningLevel::Info);
				} else {
					ShowErrorMessage(GetEncodedString(STR_ERROR_CAN_T_PROSPECT_INDUSTRY), GetEncodedString(STR_ERROR_PROSPECTING_WAS_UNLUCKY), WarningLevel::Info);
				}
			}
		}
	} else {
		AutoRestoreBackup chosen_tile(_chosen_industry_tile, _current_company != OWNER_DEITY);

		const IndustryAvailabilityCallType calltype = _current_company == OWNER_DEITY ? IndustryAvailabilityCallType::RandomCreation : IndustryAvailabilityCallType::UserCreation;
		const auto found = [&](size_t tried) {
			return CreateNewIndustryHelper(tile, it, flags, indspec, tried, random_var8f, random_initial_bits, _current_company, calltype, &ind);
		};
		if (layout == ANY_INDUSTRY_LAYOUT) {
			ret = FoundOnAnyLayout(it, seed % num_layouts, found);
		} else {
			if (std::ranges::count(IndustryLayoutsOffered(it), size_t{layout}) == 0) return CMD_ERROR;
			site_picked = layout;
			ret = found(layout);
		}
		if (ret.Failed()) return ret;
	}

	if (flags.Test(DoCommandFlag::Execute) && ind != nullptr && _game_mode != GameMode::Editor) {
		AdvertiseIndustryOpening(ind);
	}

	return CommandCost(ExpensesType::Other, IndustryFundingCost(it, site_picked));
}


/** Whether the current company may fund @p type now, as #CmdBuildIndustry checks it, a raw type only when the raw industry setting allows funding or prospecting. A town's store is the town's own. */
bool IsCouncilFundableIndustry(IndustryType type)
{
	if (type >= NUM_INDUSTRYTYPES || IsPeepStoreType(type)) return false;
	const IndustrySpec *spec = GetIndustrySpec(type);
	if (!spec->enabled || spec->layouts.empty()) return false;
	if (_settings_game.construction.raw_industry_construction == 0 && spec->IsRawIndustry()) return false;
	return GetIndustryProbabilityCallback(type, IndustryAvailabilityCallType::UserCreation, 1) != 0;
}

/** The seed a co-funded industry's checks and build use at @p tile, the same in the test and execute runs, so the search draws nothing. */
static uint32_t CouncilIndustrySeed(TileIndex tile, IndustryType type)
{
	return tile.base() * 2654435761U ^ type;
}

/**
 * The tiles town @p t searches for a co-funded industry's site (DESIGN.md Council sponsor sites, A co-funded industry), in the order it tries them: rings
 * of @p inner to @p outer tiles from its centre, then by tile index, keeping those whose nearest town is @p t. Every type's search walks the same tiles.
 * @param t The town.
 * @param inner Tiles from the centre of the first ring.
 * @param outer Tiles from the centre of the last ring.
 * @return The tiles in search order.
 */
std::vector<TileIndex> CouncilIndustryRing(const Town *t, uint inner, uint outer)
{
	TileArea box(t->xy, 1, 1);
	box.Expand(static_cast<int>(outer));
	std::vector<TileIndex> tiles;
	for (const TileIndex tile : box) {
		if (DistanceMax(tile, t->xy) >= inner && ClosestTownFromTile(tile, UINT_MAX) == t) tiles.push_back(tile);
	}
	std::ranges::sort(tiles, {}, [t](TileIndex tile) { return std::pair{DistanceMax(tile, t->xy), tile.base()}; });
	return tiles;
}

/** The site a town picks for a co-funded industry of @p type, fundable now: the first tile of its #CouncilIndustryRing @p ring where a layout passes every check of a funded build. */
std::optional<CouncilIndustrySite> FindCouncilIndustrySite(std::span<const TileIndex> ring, IndustryType type)
{
	if (!Industry::CanAllocateItem()) return std::nullopt;
	const IndustrySpec *spec = GetIndustrySpec(type);
	/* One read of the land serves every tile and layout. */
	worldgen::IndustryRegionScope regions;
	AutoRestoreBackup council_site(_council_site, true);
	for (const TileIndex tile : ring) {
		/* The checks no layout changes, once a tile rather than in each layout's run. */
		if (worldgen::IndustryRegionError(tile, type, true) != INVALID_STRING_ID || CheckIfFarEnoughFromConflictingIndustry(tile, type).Failed()) continue;
		const uint32_t seed = CouncilIndustrySeed(tile, type);
		size_t layout_found = 0;
		const CommandCost ret = FoundOnAnyLayout(type, spec->layouts.size() - 1, [&](size_t layout) {
			layout_found = layout;
			Industry *ind = nullptr;
			return CreateNewIndustryHelper(tile, type, {}, spec, layout, seed, GB(seed, 0, 16), _current_company, IndustryAvailabilityCallType::UserCreation, &ind);
		});
		if (ret.Succeeded()) return CouncilIndustrySite{tile, layout_found};
	}
	return std::nullopt;
}

/** Builds a co-funded industry of @p type at @p site, which #FindCouncilIndustrySite found in this command's test run, founded by the current company. The council puts out its news. */
Industry *BuildCouncilIndustry(const CouncilIndustrySite &site, IndustryType type)
{
	const uint32_t seed = CouncilIndustrySeed(site.tile, type);
	Industry *ind = nullptr;
	worldgen::IndustryRegionScope regions;
	AutoRestoreBackup council_site(_council_site, true);
	const CommandCost ret = CreateNewIndustryHelper(site.tile, type, DoCommandFlag::Execute, GetIndustrySpec(type), site.layout, seed, GB(seed, 0, 16), _current_company,
			IndustryAvailabilityCallType::UserCreation, &ind);
	if (ret.Failed() || ind == nullptr) return nullptr;
	AI::BroadcastNewEvent(new ScriptEventIndustryOpen(ind->index));
	Game::NewEvent(new ScriptEventIndustryOpen(ind->index));
	return ind;
}

/**
 * Found a store of @p type for town @p t with its north tile at @p tile, as the town does: with no news, over the town's houses when @p replace, and finished at once when @p completed.
 * Residents of the houses it replaces wait in container homes, put up once it stands.
 * @param t The town.
 * @param type The store's industry type.
 * @param tile Its north tile.
 * @param replace Whether it can stand over houses.
 * @param completed Whether it stands finished at once.
 * @param flags Without DoCommandFlag::Execute it only tests the site.
 * @return The cost, or why the store cannot stand there.
 */
CommandCost BuildTownStore(Town *t, IndustryType type, TileIndex tile, bool replace, bool completed, DoCommandFlags flags)
{
	AutoRestoreBackup store_town(_store_town, t);
	AutoRestoreBackup store_replaces(_store_replaces, replace);
	const PeepTownClearing clearing;
	const uint32_t seed = flags.Test(DoCommandFlag::Execute) ? Random() : 0;
	Industry *ind = nullptr;
	const CommandCost ret = CreateNewIndustryHelper(tile, type, flags, GetIndustrySpec(type), 0, seed, GB(seed, 0, 16), OWNER_TOWN, IndustryAvailabilityCallType::RandomCreation, &ind);
	if (ret.Failed() || ind == nullptr) return ret;
	if (completed) {
		for (TileIndex part : ind->location) {
			if (!ind->TileBelongsToIndustry(part)) continue;
			SetIndustryCompleted(part);
			MarkTileDirtyByTile(part);
		}
	}
	AI::BroadcastNewEvent(new ScriptEventIndustryOpen(ind->index));
	Game::NewEvent(new ScriptEventIndustryOpen(ind->index));
	return ret;
}

/**
 * Found an industry of @p type with layout @p layout at @p tile as map generation does, with no news. The NewGRF's random bits come from @p seed and
 * @p initial_bits, so a test and the build that follows it agree.
 * @param tile Its north tile.
 * @param type The industry type.
 * @param layout The layout index.
 * @param seed Seed of its random bits.
 * @param initial_bits Its tiles' initial random bits.
 * @param flags Without DoCommandFlag::Execute it only tests the site.
 * @param[out] ind The industry built, or nullptr.
 * @return Succeeded, or why it cannot stand there.
 */
CommandCost BuildMapGenerationIndustry(TileIndex tile, IndustryType type, size_t layout, uint32_t seed, uint16_t initial_bits, DoCommandFlags flags, Industry **ind)
{
	return CreateNewIndustryHelper(tile, type, flags, GetIndustrySpec(type), layout, seed, initial_bits, OWNER_NONE, IndustryAvailabilityCallType::MapGeneration, ind);
}

/**
 * Set industry control flags.
 * @param flags Type of operation.
 * @param ind_id IndustryID
 * @param ctlflags IndustryControlFlags
 * @return Empty cost or an error.
 */
CommandCost CmdIndustrySetFlags(DoCommandFlags flags, IndustryID ind_id, IndustryControlFlags ctlflags)
{
	if (_current_company != OWNER_DEITY) return CMD_ERROR;

	Industry *ind = Industry::GetIfValid(ind_id);
	if (ind == nullptr) return CMD_ERROR;
	if (!ctlflags.IsValid()) return CMD_ERROR;

	if (flags.Test(DoCommandFlag::Execute)) ind->ctlflags = ctlflags;

	return CommandCost();
}

/**
 * Set industry production.
 * @param flags Type of operation.
 * @param ind_id IndustryID
 * @param prod_level Production level.
 * @param show_news Show a news message on production change.
 * @param custom_news Custom news message text.
 * @return Empty cost or an error.
 */
CommandCost CmdIndustrySetProduction(DoCommandFlags flags, IndustryID ind_id, uint8_t prod_level, bool show_news, const EncodedString &custom_news)
{
	if (_current_company != OWNER_DEITY) return CMD_ERROR;
	if (prod_level < PRODLEVEL_MINIMUM || prod_level > PRODLEVEL_MAXIMUM) return CMD_ERROR;

	Industry *ind = Industry::GetIfValid(ind_id);
	if (ind == nullptr) return CMD_ERROR;

	if (flags.Test(DoCommandFlag::Execute)) {
		ind->ctlflags.Set(IndustryControlFlag::ExternalProdLevel);
		ind->prod_level = prod_level;
		ind->RecomputeProductionMultipliers();
		if (IsFieldFarm(ind)) ind->farm_size = FarmSizeFromRates(ind);

		/* Show news message if requested. */
		if (show_news && prod_level != ind->prod_level) {
			NewsType nt;
			switch (WhoCanServiceIndustry(ind)) {
				case 0: nt = NewsType::IndustryNobody;  break;
				case 1: nt = NewsType::IndustryOther;   break;
				case 2: nt = NewsType::IndustryCompany; break;
				default: NOT_REACHED();
			}

			/* Set parameters of news string */
			EncodedString headline;
			if (!custom_news.empty()) {
				headline = custom_news;
			} else {
				StringID str = (prod_level > ind->prod_level)
					? GetIndustrySpec(ind->type)->production_up_text
					: GetIndustrySpec(ind->type)->production_down_text;

				if (str > STR_LAST_STRINGID) {
					headline = GetEncodedString(str, STR_TOWN_NAME, ind->town->index, GetIndustrySpec(ind->type)->name);
				} else {
					headline = GetEncodedString(str, ind->index);
				}
			}

			AddIndustryNewsItem(std::move(headline), nt, ind->index);
		}
	}

	return CommandCost();
}

/**
 * Change exclusive consumer or supplier for the industry.
 * @param flags Type of operation.
 * @param ind_id IndustryID
 * @param company_id CompanyID to set or INVALID_OWNER (available to everyone) or
 *                   OWNER_NONE (neutral stations only) or OWNER_DEITY (no one)
 * @param consumer Set exclusive consumer if true, supplier if false.
 * @return Empty cost or an error.
 */
CommandCost CmdIndustrySetExclusivity(DoCommandFlags flags, IndustryID ind_id, Owner company_id, bool consumer)
{
	if (_current_company != OWNER_DEITY) return CMD_ERROR;

	Industry *ind = Industry::GetIfValid(ind_id);
	if (ind == nullptr) return CMD_ERROR;

	if (company_id != OWNER_NONE && company_id != INVALID_OWNER && company_id != OWNER_DEITY
		&& !Company::IsValidID(company_id)) return CMD_ERROR;

	if (flags.Test(DoCommandFlag::Execute)) {
		if (consumer) {
			ind->exclusive_consumer = company_id;
		} else {
			ind->exclusive_supplier = company_id;
		}
	}


	return CommandCost();
}

/**
 * Change additional industry text.
 * @param flags Type of operation.
 * @param ind_id IndustryID
 * @param text - Additional industry text.
 * @return Empty cost or an error.
 */
CommandCost CmdIndustrySetText(DoCommandFlags flags, IndustryID ind_id, const EncodedString &text)
{
	if (_current_company != OWNER_DEITY) return CMD_ERROR;

	Industry *ind = Industry::GetIfValid(ind_id);
	if (ind == nullptr) return CMD_ERROR;

	if (flags.Test(DoCommandFlag::Execute)) {
		ind->text.clear();
		if (!text.empty()) ind->text = text;
		InvalidateWindowData(WindowClass::IndustryView, ind->index);
	}

	return CommandCost();
}

/**
 * Create a new industry.
 * @param tile The location to build the industry.
 * @param type The industry type to build.
 * @param site The layout it takes, nothing for a random one.
 * @param creation_type The circumstances the industry is created under.
 * @return the created industry or nullptr if it failed.
 */
static Industry *CreateNewIndustry(TileIndex tile, IndustryType type, std::optional<size_t> site, IndustryAvailabilityCallType creation_type)
{
	const IndustrySpec *indspec = GetIndustrySpec(type);

	uint32_t seed = Random();
	uint32_t seed2 = Random();
	Industry *i = nullptr;
	const size_t layout_index = site.has_value() ? *site : RandomRange(static_cast<uint32_t>(indspec->layouts.size()));
	[[maybe_unused]] CommandCost ret = CreateNewIndustryHelper(tile, type, DoCommandFlag::Execute, indspec, layout_index, seed, GB(seed2, 0, 16), OWNER_NONE, creation_type, &i);
	assert(i != nullptr || ret.Failed());
	return i;
}

/**
 * Compute the appearance probability for an industry during map creation.
 * @param it Industry type to compute.
 * @param water Whether to get probability of land-based, water-based, (or both, if std::nullopt), industry types.
 * @param[out] force_at_least_one Returns whether at least one instance should be forced on map creation.
 * @return Relative probability for the industry to appear.
 */
static uint32_t GetScaledIndustryGenerationProbability(IndustryType it, std::optional<bool> water, bool *force_at_least_one)
{
	const IndustrySpec *ind_spc = GetIndustrySpec(it);
	if (water.has_value() && ind_spc->behaviour.Test(IndustryBehaviour::BuiltOnWater) != *water) return 0;

	uint32_t chance = ind_spc->appear_creation[to_underlying(_settings_game.game_creation.landscape)];
	if (!ind_spc->enabled || ind_spc->layouts.empty() ||
			(_game_mode != GameMode::Editor && _settings_game.difficulty.industry_density == IndustryDensity::FundedOnly) ||
			(_settings_game.economy.spawn_primary_industry_only && !ind_spc->IsRawIndustry()) ||
			(chance = GetIndustryProbabilityCallback(it, IndustryAvailabilityCallType::MapGeneration, chance)) == 0) {
		*force_at_least_one = false;
		return 0;
	} else {
		chance *= 16; // to increase precision
		/* We want industries appearing at coast to appear less often on bigger maps, as length of coast increases slower than map area.
		 * For simplicity we scale in both cases, though scaling the probabilities of all industries has no effect. */
		chance = (ind_spc->check_proc == IndustryCheck::Refinery || ind_spc->check_proc == IndustryCheck::OilRig) ? Map::ScaleBySize1D(chance) : Map::ScaleBySize(chance);

		*force_at_least_one = (chance > 0) && !ind_spc->behaviour.Test(IndustryBehaviour::NoBuildMapCreation) && (_game_mode != GameMode::Editor);
		return chance;
	}
}

/**
 * Compute the probability for constructing a new industry during game play.
 * @param it Industry type to compute.
 * @param[out] min_number Minimal number of industries that should exist at the map.
 * @return Relative probability for the industry to appear.
 */
static uint16_t GetIndustryGamePlayProbability(IndustryType it, uint8_t *min_number)
{
	if (_settings_game.difficulty.industry_density == IndustryDensity::FundedOnly) {
		*min_number = 0;
		return 0;
	}

	const IndustrySpec *ind_spc = GetIndustrySpec(it);
	if (_settings_game.economy.spawn_primary_industry_only && !ind_spc->IsRawIndustry()) {
		*min_number = 0;
		return 0;
	}

	uint8_t chance = ind_spc->appear_ingame[to_underlying(_settings_game.game_creation.landscape)];
	if (!ind_spc->enabled || ind_spc->layouts.empty() ||
			(ind_spc->behaviour.Test(IndustryBehaviour::Before1950) && CalTime::CurYear() > 1950) ||
			(ind_spc->behaviour.Test(IndustryBehaviour::After1960) && CalTime::CurYear() < 1960) ||
			(chance = GetIndustryProbabilityCallback(it, IndustryAvailabilityCallType::RandomCreation, chance)) == 0) {
		*min_number = 0;
		return 0;
	}
	*min_number = ind_spc->behaviour.Test(IndustryBehaviour::CanCloseLastInstance) ? 1 : 0;
	return chance;
}

/**
 * Get wanted number of industries on the map.
 * @return Wanted number of industries at the map.
 */
static uint GetNumberOfIndustries()
{
	/* Number of industries on a 256x256 map. */
	static const uint16_t numof_industry_table[] = {
		0,    // none
		0,    // minimal
		10,   // very low
		25,   // low
		55,   // normal
		80,   // high
		0,    // custom
	};

	assert(lengthof(numof_industry_table) == to_underlying(IndustryDensity::End));
	IndustryDensity density = (_game_mode != GameMode::Editor) ? _settings_game.difficulty.industry_density : IndustryDensity::VeryLow;

	if (density == IndustryDensity::Custom) return std::min<uint>(IndustryPool::MAX_SIZE, _settings_game.game_creation.custom_industry_number);

	return std::min<uint>(IndustryPool::MAX_SIZE, Map::ScaleBySize(numof_industry_table[to_underlying(density)]));
}

/** Random draws one try of a sea industry spends on average at world generation to find water it stands on. */
static constexpr uint SEA_DRAWS_PER_TRY = 256;
/** Random draws one placement of a sea industry spends in play, about what stock's tries on random tiles cost. */
static constexpr uint SEA_DRAWS_IN_PLAY = 1 << 14;

/** Whether @p tile is water ground as deep as @p depths asks. */
static bool IsSeaIndustryWater(TileIndex tile, const IndustryWaterDepths &depths)
{
	return IsTileType(tile, TileType::Water) && HasTileWaterGround(tile) && depths.Holds(GetWaterDepth(tile));
}

/** A layout of an industry type and the tile its corner stands on. */
struct IndustrySpot {
	TileIndex tile;
	size_t site;

	auto operator<=>(const IndustrySpot &) const = default;
};

/** What sea industries need to know of the map's water, read once while world generation places industries. */
class SeaWaterScope {
public:
	SeaWaterScope();
	~SeaWaterScope();
	SeaWaterScope(const SeaWaterScope &) = delete;
	SeaWaterScope &operator=(const SeaWaterScope &) = delete;

	bool Any(const IndustryWaterDepths &depths);

	/** Where the next fish farm may stand. A spot that refuses one leaves the list, since the sea hardly frees up again. */
	std::optional<std::vector<IndustrySpot>> fish_farm_spots;

private:
	std::vector<std::pair<IndustryWaterDepths, bool>> found;
};

static SeaWaterScope *_sea_water_scope = nullptr;

SeaWaterScope::SeaWaterScope()
{
	_sea_water_scope = this;
}

SeaWaterScope::~SeaWaterScope()
{
	_sea_water_scope = nullptr;
}

bool SeaWaterScope::Any(const IndustryWaterDepths &depths)
{
	for (const auto &[read, any] : this->found) {
		if (read.least == depths.least && read.below == depths.below) return any;
	}
	bool any = false;
	for (TileIndex tile(0); tile < Map::Size() && !any; tile++) any = IsSeaIndustryWater(tile, depths);
	this->found.emplace_back(depths, any);
	return any;
}

/**
 * A random tile for an industry of @p type to try, or #INVALID_TILE when @p draws_left runs out. A sea industry draws
 * until water as deep as @p depths asks, since most of the map is land or the wrong depth.
 */
static TileIndex DrawIndustryTile(IndustryType type, const IndustryWaterDepths &depths, uint &draws_left)
{
	if (depths.least == 0) return worldgen::DrawIndustryRegionTile(type);
	for (; draws_left > 0; draws_left--) {
		const TileIndex tile = RandomTile();
		if (IsSeaIndustryWater(tile, depths)) return tile;
	}
	return INVALID_TILE;
}

/** The farthest from a town's centre the industry set lets a fish farm stand. */
static constexpr int FISH_FARM_TOWN_REACH = 40;
/** Random towns a fish farm founded in play looks near, which takes a few ms. */
static constexpr uint FISH_FARM_TOWNS_IN_PLAY = 16;

/** Whether a ship that needs @p need decimetres of water can sail the water @p layout keeps clear at @p tile. */
static bool IsKeptWaterDeep(TileIndex tile, const IndustryTileLayout &layout, uint8_t need)
{
	return std::ranges::all_of(layout, [&](const IndustryTileLayoutTile &it) {
		if (it.gfx != GFX_WATERTILE_SPECIALCHECK) return true;
		const TileIndex cur_tile = TileAddWrap(tile, it.ti.x, it.ti.y);
		return cur_tile != INVALID_TILE && ShipTileDepth(cur_tile) >= need;
	});
}

/**
 * The spots near @p towns where a fish farm's pens and dock stand in water of their depth and its workboat can sail. A map has a few dozen that pass, too few
 * to find by random draws.
 */
static std::vector<IndustrySpot> FishFarmSpots(IndustryType type, const IndustryWaterDepths &depths, std::span<const Town * const> towns)
{
	const IndustrySpec *spec = GetIndustrySpec(type);
	const uint8_t workboat_need = ShipEngineDepthNeed(PeepWorkboatEngine());
	std::vector<IndustrySpot> spots;
	for (const Town *t : towns) {
		for (int dy = -FISH_FARM_TOWN_REACH; dy <= FISH_FARM_TOWN_REACH; dy++) {
			const int across = FISH_FARM_TOWN_REACH - std::abs(dy);
			for (int dx = -across; dx <= across; dx++) {
				const TileIndex tile = TileAddWrap(t->xy, dx, dy);
				if (tile == INVALID_TILE) continue;
				for (size_t site = 0; site < spec->layouts.size(); site++) {
					const IndustryTileLayout &layout = spec->layouts[site];
					const auto built = BuiltWaterDepths(tile, layout);
					if (!built.has_value() || !depths.Holds(built->first) || !depths.Holds(built->second)) continue;
					if (IsKeptWaterDeep(tile, layout, workboat_need)) spots.push_back({tile, site});
				}
			}
		}
	}
	std::ranges::sort(spots);
	const auto repeated = std::ranges::unique(spots);
	spots.erase(repeated.begin(), repeated.end());
	return spots;
}

/** The towns a new fish farm looks near: all of them at world generation, a few random ones in play. */
static std::vector<const Town *> FishFarmTowns()
{
	std::vector<const Town *> towns;
	if (_sea_water_scope != nullptr) {
		for (const Town *t : Town::Iterate()) towns.push_back(t);
		return towns;
	}
	for (uint i = 0; i < FISH_FARM_TOWNS_IN_PLAY && Town::GetNumItems() != 0; i++) towns.push_back(Town::GetRandom());
	return towns;
}

/** Founds a fish farm on a random spot that takes one. */
static Industry *PlaceFishFarm(IndustryType type, const IndustryWaterDepths &depths, IndustryAvailabilityCallType creation_type)
{
	std::optional<std::vector<IndustrySpot>> spots_in_play;
	auto &kept = _sea_water_scope != nullptr ? _sea_water_scope->fish_farm_spots : spots_in_play;
	if (!kept.has_value()) kept = FishFarmSpots(type, depths, FishFarmTowns());
	std::vector<IndustrySpot> &spots = *kept;
	while (!spots.empty()) {
		std::swap(spots.back(), spots[RandomRange(static_cast<uint32_t>(spots.size()))]);
		const IndustrySpot spot = spots.back();
		spots.pop_back();
		Industry *ind = CreateNewIndustry(spot.tile, type, spot.site, creation_type);
		if (ind != nullptr) return ind;
	}
	return nullptr;
}

/** Tiny farms of different types map generation founds at each town's edge. */
static constexpr uint TOWN_FARMS = 2;
/** Rings of tiles out from a town's edge a tiny farm looks for its place in, and its tries on each. */
static constexpr int TOWN_FARM_RINGS = 24;
static constexpr uint TOWN_FARM_TRIES = 12;
/** Other sites map creation tries for a factory or maker founded where its next size has no room. */
static constexpr uint ROOM_TRIES = 6;

/** An industry to find a place for. */
struct IndustryPlacement {
	IndustryType type;
	std::optional<size_t> site{}; ///< The layout it takes, nothing for a random one.
	uint giants_apart = 0;        ///< How far it keeps from each giant of its type.
	bool try_hard = false;        ///< Whether to try very hard to find a place.
};

/** Whether a giant of @p type stands within @p distance of @p tile. */
static bool IsGiantWithin(TileIndex tile, IndustryType type, uint distance)
{
	return std::ranges::any_of(Industry::industries[type], [&](const IndustryLocationCacheEntry &entry) {
		return entry.selected_layout == INDUSTRY_SITE_GIANT + 1 && DistanceMax(tile, entry.tile) < distance;
	});
}

/**
 * Try to place the industry in the game.
 * Since there is no feedback why placement fails, there is no other option
 * than to try a few times before concluding it does not work.
 * @param placement The industry to place.
 * @param creation_type The circumstances the industry is created under.
 * @return Pointer to created industry, or \c nullptr if creation failed.
 */
static Industry *PlaceIndustry(const IndustryPlacement &placement, IndustryAvailabilityCallType creation_type)
{
	const IndustryType type = placement.type;
	worldgen::IndustryRegionScope regions;
	const IndustryWaterDepths depths = WaterDepthsOf(type);
	if (depths.least != 0 && _sea_water_scope != nullptr && !_sea_water_scope->Any(depths)) return nullptr;
	if (IsPeepFishFarmType(type)) return PlaceFishFarm(type, depths, creation_type);
	uint tries = placement.try_hard ? 10000u : 2000u;
	uint draws_left = _sea_water_scope != nullptr ? tries * SEA_DRAWS_PER_TRY : SEA_DRAWS_IN_PLAY;
	for (; tries > 0; tries--) {
		const TileIndex tile = DrawIndustryTile(type, depths, draws_left);
		if (tile == INVALID_TILE) return nullptr;
		if (placement.giants_apart > 0 && IsGiantWithin(tile, type, placement.giants_apart)) continue;
		Industry *ind = CreateNewIndustry(tile, type, placement.site, creation_type);
		if (ind != nullptr) return ind;
	}
	return nullptr;
}

/** Reset the entry. */
void IndustryTypeBuildData::Reset()
{
	this->probability  = 0;
	this->min_number   = 0;
	this->target_count = 0;
	this->max_wait     = 1;
	this->wait_count   = 0;
}

/** Completely reset the industry build data. */
void IndustryBuildData::Reset()
{
	this->wanted_inds = CountedIndustries() << 16;

	for (IndustryType it = 0; it < NUM_INDUSTRYTYPES; it++) {
		this->builddata[it].Reset();
	}
}

/** Monthly update of industry build data. */
void IndustryBuildData::MonthlyLoop()
{
	static const int NEWINDS_PER_MONTH = 0x38000 / (10 * 12); // lower 16 bits is a float fraction, 3.5 industries per decade, divided by 10 * 12 months.
	if (_settings_game.difficulty.industry_density == IndustryDensity::FundedOnly) return; // 'no industries' setting.

	/* To prevent running out of unused industries for the player to connect,
	 * add a fraction of new industries each month, but only if the manager can keep up. */
	uint max_behind = 1 + std::min(99u, Map::ScaleBySize(3)); // At most 2 industries for small maps, and 100 at the biggest map (about 6 months industry build attempts).
	if (CountedIndustries() + max_behind >= (this->wanted_inds >> 16)) {
		this->wanted_inds += Map::ScaleBySize(NEWINDS_PER_MONTH);
	}
}

struct IndustryGenerationProbabilities {
	std::array<uint32_t, NUM_INDUSTRYTYPES> probs{};
	std::array<bool, NUM_INDUSTRYTYPES> force_one{};
	uint64_t total = 0;
	uint num_forced = 0;
};

/**
 * Get scaled industry generation probabilities.
 * @param water Whether to get land or water industry probabilities.
 * @returns Probability information.
 */
static IndustryGenerationProbabilities GetScaledProbabilities(bool water)
{
	IndustryGenerationProbabilities p{};

	for (IndustryType it = 0; it < NUM_INDUSTRYTYPES; it++) {
		p.probs[it] = GetScaledIndustryGenerationProbability(it, water, &p.force_one[it]);
		p.total += p.probs[it];
		if (p.force_one[it]) p.num_forced++;
	}

	return p;
}

/** An industry type drawn by @p odds, which hold at least one above 0. */
static IndustryType DrawIndustryType(const std::array<uint32_t, NUM_INDUSTRYTYPES> &odds)
{
	uint32_t r = RandomRange(std::accumulate(odds.begin(), odds.end(), 0U));
	IndustryType type = 0;
	while (r >= odds[type]) {
		r -= odds[type];
		type++;
		assert(type < NUM_INDUSTRYTYPES);
	}
	return type;
}

/** A random tile exactly @p distance from @p centre as #DistanceMax counts, or #INVALID_TILE off the map. */
static TileIndex RandomRingTile(TileIndex centre, int distance)
{
	const uint32_t place = RandomRange(8 * distance);
	const int along = static_cast<int>(place % (2 * distance)) - distance;
	switch (place / (2 * distance)) {
		case 0: return TileAddWrap(centre, -distance, along);
		case 1: return TileAddWrap(centre, along, distance);
		case 2: return TileAddWrap(centre, distance, -along);
		default: return TileAddWrap(centre, -along, -distance);
	}
}

/**
 * Founds the industries of map generation, the biggest sites first, so each finds room before the small ones take the land
 * (DESIGN.md Industry giants).
 */
class IndustryGenerator {
public:
	void Run(const IndustryGenerationProbabilities &p, uint total, GenWorldProgress progress);
	void Log(int64_t ms) const;

private:
	/** What generation wants and has placed of one type. */
	struct TypeCount {
		uint wanted = 0; ///< How many at the table figures.
		uint share = 0;  ///< The founding shares placed so far, summed.
		IndustrySiteCounts sites{};
	};

	std::array<TypeCount, NUM_INDUSTRYTYPES> types{};
	GenWorldProgress progress{};
	uint steps_left = 0;
	uint share_tried = 0;

	bool Place(const IndustryPlacement &placement);
	void PlaceGiants(IndustryType type, uint count);
	void PlaceShuffled(std::vector<IndustryPlacement> placements);
	void PlaceTownFarms(const std::array<uint32_t, NUM_INDUSTRYTYPES> &odds);
	bool PlaceTownFarm(IndustryType type, const Town *t);
	void Count(IndustryType type, const Industry *i);
	void Advance(uint share);
};

void IndustryGenerator::Count(IndustryType type, const Industry *i)
{
	const size_t site = std::min(IndustrySite(i), INDUSTRY_SITES - 1);
	this->types[type].sites[site]++;
	this->types[type].share += IndustryFoundingShare(type, site);
}

/** Moves the progress bar on by one for each industry at the table figures it tried to place. */
void IndustryGenerator::Advance(uint share)
{
	for (this->share_tried += share; this->share_tried >= INDUSTRY_SHARE_ONE && this->steps_left > 0; this->share_tried -= INDUSTRY_SHARE_ONE) {
		this->steps_left--;
		IncreaseGeneratingWorldProgress(this->progress);
	}
}

bool IndustryGenerator::Place(const IndustryPlacement &placement)
{
	Industry *i = PlaceIndustry(placement, IndustryAvailabilityCallType::MapGeneration);
	for (uint tries = 0; tries < ROOM_TRIES && i != nullptr && !HasGrowthRoom(i); tries++) {
		Industry *next = PlaceIndustry(placement, IndustryAvailabilityCallType::MapGeneration);
		if (next == nullptr) break;
		delete i;
		i = next;
	}
	if (i != nullptr) this->Count(placement.type, i);
	this->Advance(IndustryFoundingShare(placement.type, placement.site.value_or(0)));
	return i != nullptr;
}

/** Founds @p count giants of @p type a third of the map apart, nearer when no such site is left. */
void IndustryGenerator::PlaceGiants(IndustryType type, uint count)
{
	const uint third = std::max(Map::SizeX(), Map::SizeY()) / 3;
	for (uint n = 0; n < count; n++) {
		bool placed = false;
		for (uint apart : {third, third / 2, 0U}) {
			placed = this->Place({.type = type, .site = INDUSTRY_SITE_GIANT, .giants_apart = apart, .try_hard = true});
			/* With none standing, the distance was not what it failed on. */
			if (placed || !IsGiantWithin(TileXY(0, 0), type, UINT_MAX)) break;
		}
		/* The next one would find no site either. */
		if (!placed) return;
	}
}

/** Founds @p placements in a random order, so no type takes the land before the others. */
void IndustryGenerator::PlaceShuffled(std::vector<IndustryPlacement> placements)
{
	for (size_t n = placements.size(); n > 1; n--) std::swap(placements[n - 1], placements[RandomRange(static_cast<uint32_t>(n))]);
	for (const IndustryPlacement &placement : placements) this->Place(placement);
}

/** Founds a tiny farm of @p type at the edge of @p t, as near as the land lets it. */
bool IndustryGenerator::PlaceTownFarm(IndustryType type, const Town *t)
{
	const int edge = std::max<int>(1, IntSqrt(t->cache.squared_town_zone_radius[to_underlying(HouseZone::TownEdge)]));
	for (int distance = edge; distance < edge + TOWN_FARM_RINGS; distance++) {
		for (uint tries = 0; tries < TOWN_FARM_TRIES; tries++) {
			const TileIndex tile = RandomRingTile(t->xy, distance);
			if (tile == INVALID_TILE || (worldgen::IndustryRegionBits(tile) & (worldgen::IRB_PLAINS | worldgen::IRB_TOWN_CORE)) != worldgen::IRB_PLAINS) continue;
			if (ClosestTownFromTile(tile, UINT_MAX) != t) continue;
			const Industry *i = CreateNewIndustry(tile, type, 0, IndustryAvailabilityCallType::MapGeneration);
			if (i == nullptr) continue;
			this->Count(type, i);
			return true;
		}
	}
	return false;
}

/** Founds #TOWN_FARMS tiny farms of different types, drawn by @p odds, at the edge of every town. */
void IndustryGenerator::PlaceTownFarms(const std::array<uint32_t, NUM_INDUSTRYTYPES> &odds)
{
	std::array<uint32_t, NUM_INDUSTRYTYPES> farm_odds{};
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		if (IndustryRoleOf(type) == IndustryRole::Farm) farm_odds[type] = odds[type];
	}
	for (const Town *t : Town::Iterate()) {
		std::array<uint32_t, NUM_INDUSTRYTYPES> odds_left = farm_odds;
		for (uint n = 0; n < TOWN_FARMS; n++) {
			if (std::ranges::all_of(odds_left, [](uint32_t odd) { return odd == 0; })) break;
			const IndustryType type = DrawIndustryType(odds_left);
			odds_left[type] = 0;
			this->PlaceTownFarm(type, t);
			this->Advance(IndustryFoundingShare(type, 0));
		}
	}
}

/** Founds industries of the types in @p p worth @p total at the table figures. */
void IndustryGenerator::Run(const IndustryGenerationProbabilities &p, uint total, GenWorldProgress progress)
{
	this->progress = progress;
	this->steps_left = total;
	this->share_tried = 0;
	SetGeneratingWorldProgress(progress, total);

	/* One of each forced type is wanted whatever the odds. */
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		if (p.force_one[type]) this->types[type].wanted++;
	}
	for (uint n = p.num_forced; n < total; n++) this->types[DrawIndustryType(p.probs)].wanted++;

	std::array<IndustrySiteCounts, NUM_INDUSTRYTYPES> big{};
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		if (p.probs[type] == 0) continue;
		big[type] = PlanBigIndustries(type, this->types[type].wanted);
		if (IndustryRoleOf(type) != IndustryRole::Farm) this->PlaceGiants(type, big[type][INDUSTRY_SITE_GIANT]);
	}
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		if (IndustryRoleOf(type) != IndustryRole::Farm) continue;
		for (uint n = 0; n < big[type][INDUSTRY_SITE_GIANT]; n++) this->Place({.type = type, .site = INDUSTRY_SITE_GIANT});
	}
	this->PlaceTownFarms(p.probs);
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		if (p.force_one[type] && this->types[type].share == 0) this->Place({.type = type, .site = IndustrySiteInPlay(type), .try_hard = true});
	}

	std::vector<IndustryPlacement> middles;
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) middles.insert(middles.end(), big[type][1], {.type = type, .site = 1});
	this->PlaceShuffled(std::move(middles));

	/* Counted last, so the small ones make up for every big one that found no site. */
	std::vector<IndustryPlacement> small;
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		const uint share_wanted = this->types[type].wanted * INDUSTRY_SHARE_ONE;
		if (p.probs[type] == 0 || this->types[type].share >= share_wanted) continue;
		small.insert(small.end(), IndustriesToFill(type, share_wanted - this->types[type].share), {.type = type, .site = IndustrySiteInPlay(type)});
	}
	this->PlaceShuffled(std::move(small));
}

/** Logs, for each type, what it wanted at the table figures, what it placed on each site and the region it placed them in (DESIGN.md Industries by region). */
void IndustryGenerator::Log(int64_t ms) const
{
	uint all_wanted = 0;
	uint all_placed = 0;
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		const TypeCount &count = this->types[type];
		if (count.wanted == 0 && count.share == 0) continue;
		const uint placed = (count.share + INDUSTRY_SHARE_ONE / 2) / INDUSTRY_SHARE_ONE;
		all_wanted += count.wanted;
		all_placed += placed;
		const std::string_view region = worldgen::IndustryRegionName(worldgen::EffectiveIndustryRegion(type));
		const std::string name = GetString(GetIndustrySpec(type)->name);
		Debug(map, 1, "Industries: type {} {}: {} of {} placed on sites {} {} {}, {}", type, name, placed, count.wanted, count.sites[0], count.sites[1], count.sites[2], region);
	}
	Debug(map, 1, "Industries: {} of {} placed in {} ms", all_placed, all_wanted, ms);
}

/**
 * This function will create random industries during game creation.
 * It will scale the amount of industries by mapsize and difficulty level.
 */
void GenerateIndustries()
{
	if (_game_mode != GameMode::Editor && _settings_game.difficulty.industry_density == IndustryDensity::FundedOnly) return; // No industries in the game.

	/* Get the probabilities for all industries. This is done first as we need the total of
	 * both land and water for scaling later. */
	IndustryGenerationProbabilities lprob = GetScaledProbabilities(false);
	IndustryGenerationProbabilities wprob = GetScaledProbabilities(true);

	const auto start = std::chrono::steady_clock::now();
	worldgen::IndustryRegionScope regions;
	SeaWaterScope sea_water;
	const AutoRestoreBackup cur_company(_current_company, OWNER_NONE);
	IndustryGenerator generator;

	/* Run generation twice, for land and water industries in turn. */
	for (bool water = false;; water = true) {
		auto &p = water ? wprob : lprob;

		/* Total number of industries scaled by land/water proportion. */
		uint total_amount = 0;
		if (lprob.total + wprob.total > 0) total_amount = p.total * GetNumberOfIndustries() / (lprob.total + wprob.total);

		/* Scale land-based industries to the land proportion, unless the player has set a custom industry count. */
		if (!water && _settings_game.difficulty.industry_density != IndustryDensity::Custom) total_amount = Map::ScaleByLandProportion(total_amount);

		/* Ensure that forced industries are generated even if the scaled amounts are too low. */
		if (p.total == 0 || total_amount < p.num_forced) {
			/* Only place the forced ones */
			total_amount = p.num_forced;
		}

		generator.Run(p, total_amount, water ? GenWorldProgress::WaterIndustries : GenWorldProgress::LandIndustries);
		if (water) break;
	}

	const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
	generator.Log(ms);
	_industry_builder.Reset();
}

template <>
Industry::ProducedHistory SumHistory(std::span<const Industry::ProducedHistory> history)
{
	uint32_t production = std::accumulate(std::begin(history), std::end(history), 0, [](uint32_t r, const auto &p) { return r + p.production; });
	uint32_t transported = std::accumulate(std::begin(history), std::end(history), 0, [](uint32_t r, const auto &p) { return r + p.transported; });
	auto count = std::size(history);
	return {.production = ClampTo<uint16_t>(production / count), .transported = ClampTo<uint16_t>(transported / count)};
}

template <>
Industry::AcceptedHistory SumHistory(std::span<const Industry::AcceptedHistory> history)
{
	uint32_t accepted = std::accumulate(std::begin(history), std::end(history), 0, [](uint32_t r, const auto &a) { return r + a.accepted; });
	uint32_t waiting = std::accumulate(std::begin(history), std::end(history), 0, [](uint32_t r, const auto &a) { return r + a.waiting; });;
	auto count = std::size(history);
	return {.accepted = ClampTo<uint16_t>(accepted / count), .waiting = ClampTo<uint16_t>(waiting / count)};
}

/**
 * Monthly update of industry statistics.
 * @param i Industry to update.
 */
static void UpdateIndustryStatistics(Industry *i)
{
	auto month = EconTime::CurMonth();
	UpdateValidHistory(i->valid_history, HISTORY_YEAR, month);

	for (auto &p : i->Produced()) {
		if (p.cargo != INVALID_CARGO) {
			if (p.history[THIS_MONTH].production != 0) i->last_prod_year = EconTime::CurYear();

			RotateHistory(p.history, i->valid_history, HISTORY_YEAR, month);
		}
	}
	/* A plant its buyers hold back stands idle by their choice, so it never closes for that. */
	if (IsPeepIndustryHeldBack(i)) i->last_prod_year = EconTime::CurYear();

	for (auto &a : i->Accepted()) {
		if (!IsValidCargoType(a.cargo)) continue;
		if (a.history == nullptr) continue;

		(*a.history)[THIS_MONTH].waiting = GetAndResetAccumulatedAverage<uint16_t>(a.accumulated_waiting, i->accumulated_wait_count);
		RotateHistory(*a.history, i->valid_history, HISTORY_YEAR, month);
	}
	i->accumulated_wait_count = 0;
}

/**
 * Recompute #production_rate for current #prod_level.
 * This function is only valid when not using smooth economy.
 */
void Industry::RecomputeProductionMultipliers()
{
	assert(GetIndustrySpec(this->type)->UsesOriginalEconomy());

	/* Rates are rounded up, so e.g. oilrig always produces some passengers */
	for (size_t slot = 0; slot < this->Produced().size(); slot++) {
		const uint founding_rate = IndustryFoundingRate(this->type, IndustrySite(this), slot);
		this->Produced()[slot].rate = ClampTo<uint8_t>(CeilDiv(founding_rate * this->prod_level, PRODLEVEL_DEFAULT));
	}
}

void Industry::AddToLocationCache()
{
	this->town->industry_cache.push_back({ this->index, this->type, this->selected_layout, this->location.tile });
	Industry::industries[this->type].push_back({ this->index, this->type, this->selected_layout, this->location.tile });
}

void Industry::RemoveFromLocationCache()
{
	container_unordered_remove_once_if(this->town->industry_cache, [&](const IndustryLocationCacheEntry &entry) {
		return entry.id == this->index;
	});

	container_unordered_remove_once_if(Industry::industries[this->type], [&](const IndustryLocationCacheEntry &entry) {
		return entry.id == this->index;
	});
}

void AddIndustriesToLocationCaches()
{
	for (Industry *ind : Industry::Iterate()) {
		ind->AddToLocationCache();
	}
	/* A load lists the schools for its first move-ins before this refill, so the list read then is empty. */
	MarkPeepClassPlacesDirty();
}

void Industry::FillCachedName() const
{
	auto tmp_params = MakeParameters(this->index);
	this->cached_name = GetStringWithArgs(STR_INDUSTRY_NAME, tmp_params);
}

void ClearAllIndustryCachedNames()
{
	for (Industry *ind : Industry::Iterate()) {
		ind->cached_name.clear();
	}
}

/**
 * Set the #probability and #min_number fields for the industry type \a it for a running game.
 * @param it Industry type.
 * @return At least one of the fields has changed value.
 */
bool IndustryTypeBuildData::GetIndustryTypeData(IndustryType it)
{
	uint8_t min_number;
	uint32_t probability = GetIndustryGamePlayProbability(it, &min_number);
	bool changed = min_number != this->min_number || probability != this->probability;
	this->min_number = min_number;
	this->probability = probability;
	return changed;
}

/** Decide how many industries of each type are needed. */
void IndustryBuildData::SetupTargetCount()
{
	bool changed = false;
	uint num_planned = 0; // Number of industries planned in the industry build data.
	for (IndustryType it = 0; it < NUM_INDUSTRYTYPES; it++) {
		changed |= this->builddata[it].GetIndustryTypeData(it);
		num_planned += this->builddata[it].target_count;
	}
	uint total_amount = this->wanted_inds >> 16; // Desired total number of industries.
	changed |= num_planned != total_amount;
	if (!changed) return; // All industries are still the same, no need to re-randomize.

	/* Initialize the target counts. */
	uint force_build = 0;  // Number of industries that should always be available.
	uint32_t total_prob = 0; // Sum of probabilities.
	for (IndustryType it = 0; it < NUM_INDUSTRYTYPES; it++) {
		IndustryTypeBuildData *ibd = this->builddata + it;
		force_build += ibd->min_number;
		ibd->target_count = ibd->min_number;
		total_prob += ibd->probability;
	}

	if (total_prob == 0) return; // No buildable industries.

	/* Subtract forced industries from the number of industries available for construction. */
	total_amount = (total_amount <= force_build) ? 0 : total_amount - force_build;

	/* Assign number of industries that should be aimed for, by using the probability as a weight. */
	while (total_amount > 0) {
		uint32_t r = RandomRange(total_prob);
		IndustryType it = 0;
		while (r >= this->builddata[it].probability) {
			r -= this->builddata[it].probability;
			it++;
			assert(it < NUM_INDUSTRYTYPES);
		}
		assert(this->builddata[it].probability > 0);
		this->builddata[it].target_count++;
		total_amount--;
	}
}

/**
 * Try to create a random industry, during gameplay
 */
void IndustryBuildData::TryBuildNewIndustry()
{
	this->SetupTargetCount();

	int missing = 0;       // Number of industries that need to be build.
	uint count = 0;        // Number of industry types eligible for build.
	uint32_t total_prob = 0; // Sum of probabilities.
	IndustryType forced_build = NUM_INDUSTRYTYPES; // Industry type that should be forcibly build.
	for (IndustryType it = 0; it < NUM_INDUSTRYTYPES; it++) {
		int difference = this->builddata[it].target_count - CountedIndustries(it);
		missing += difference;
		if (this->builddata[it].wait_count > 0) continue; // This type may not be built now.
		if (difference > 0) {
			if (Industry::GetIndustryTypeCount(it) == 0 && this->builddata[it].min_number > 0) {
				/* An industry that should exist at least once, is not available. Force it, trying the most needed one first. */
				if (forced_build == NUM_INDUSTRYTYPES ||
						difference > this->builddata[forced_build].target_count - CountedIndustries(forced_build)) {
					forced_build = it;
				}
			}
			total_prob += difference;
			count++;
		}
	}

	if (EconomyIsInRecession() || (forced_build == NUM_INDUSTRYTYPES && (missing <= 0 || total_prob == 0))) count = 0; // Skip creation of an industry.

	if (count >= 1) {
		/* If not forced, pick a weighted random industry to build.
		 * For the case that count == 1, there is no need to draw a random number. */
		IndustryType it;
		if (forced_build != NUM_INDUSTRYTYPES) {
			it = forced_build;
		} else {
			/* Non-forced, select an industry type to build (weighted random). */
			uint32_t r = 0; // Initialized to silence the compiler.
			if (count > 1) r = RandomRange(total_prob);
			for (it = 0; it < NUM_INDUSTRYTYPES; it++) {
				if (this->builddata[it].wait_count > 0) continue; // Type may not be built now.
				int difference = this->builddata[it].target_count - CountedIndustries(it);
				if (difference <= 0) continue; // Too many of this kind.
				if (count == 1) break;
				if (r < (uint)difference) break;
				r -= difference;
			}
			assert(it < NUM_INDUSTRYTYPES && this->builddata[it].target_count > CountedIndustries(it));
		}

		/* Try to create the industry. */
		const Industry *ind = PlaceIndustry({.type = it, .site = IndustrySiteInPlay(it)}, IndustryAvailabilityCallType::RandomCreation);
		if (ind == nullptr) {
			this->builddata[it].wait_count = this->builddata[it].max_wait + 1; // Compensate for decrementing below.
			this->builddata[it].max_wait = std::min(1000, this->builddata[it].max_wait + 2);
		} else {
			AdvertiseIndustryOpening(ind);
			this->builddata[it].max_wait = std::max(this->builddata[it].max_wait / 2, 1); // Reduce waiting time of the industry type.
		}
	}

	/* Decrement wait counters. */
	for (IndustryType it = 0; it < NUM_INDUSTRYTYPES; it++) {
		if (this->builddata[it].wait_count > 0) this->builddata[it].wait_count--;
	}
}

/**
 * Protects an industry from closure if the appropriate flags and conditions are met
 * CanCloseLastInstance must be set (which, by default, it is not) and the
 * count of industries of this type must one (or lower) in order to be protected
 * against closure.
 * @param type IndustryType been queried
 * @result true if protection is on, false otherwise (except for oil wells)
 */
static bool CheckIndustryCloseDownProtection(IndustryType type)
{
	const IndustrySpec *indspec = GetIndustrySpec(type);

	/* oil wells (or the industries with that flag set) are always allowed to closedown */
	if (indspec->behaviour.Test(IndustryBehaviour::DontIncrProd) && _settings_game.game_creation.landscape == LandscapeType::Temperate) return false;
	return !indspec->behaviour.Test(IndustryBehaviour::CanCloseLastInstance) && Industry::GetIndustryTypeCount(type) <= 1;
}

/** Whether @p i can close, which the last of a protected type, a script's hold and a town's tiny farm forbid. */
bool IndustryMayClose(const Industry *i)
{
	return !CheckIndustryCloseDownProtection(i->type) && !i->ctlflags.Test(IndustryControlFlag::NoClosure) && !IsTownFarm(i);
}

/**
 * Starts the closure of @p i, which the next monthly loop removes, unless it is the protected last of its type or a script keeps it open.
 * @param i The industry.
 * @param announce Whether to tell players and scripts.
 * @return Whether it closes.
 */
bool CloseIndustryIfAllowed(Industry *i, bool announce)
{
	if (!IndustryMayClose(i)) return false;
	i->prod_level = PRODLEVEL_CLOSURE;
	SetWindowDirty(WindowClass::IndustryView, i->index);
	const IndustrySpec *indspec = GetIndustrySpec(i->type);
	const StringID str = indspec->closure_text;
	if (!announce || str == STR_NULL) return true;

	AI::BroadcastNewEvent(new ScriptEventIndustryClose(i->index));
	Game::NewEvent(new ScriptEventIndustryClose(i->index));
	EncodedString headline = (str > STR_LAST_STRINGID)
			? GetEncodedString(str, STR_TOWN_NAME, i->town->index, indspec->name)
			: GetEncodedString(str, WorldString(STR_FORMAT_INDUSTRY_NAME), i->town->index, indspec->name);
	AddTileNewsItem(std::move(headline), NewsType::IndustryClose, i->location.tile + TileDiffXY(1, 1));
	return true;
}

/**
 * Can given cargo type be accepted or produced by the industry?
 * @param cargo Cargo type to consider.
 * @param ind The industry to consider.
 * @param *c_accepts Pointer to boolean for acceptance of cargo
 * @param *c_produces Pointer to boolean for production of cargo
 * @post \c *c_accepts is set when industry accepts the cargo type,
 *       \c *c_produces is set when the industry produces the cargo type
 */
static void CanCargoServiceIndustry(CargoType cargo, Industry *ind, bool *c_accepts, bool *c_produces)
{
	if (cargo == INVALID_CARGO) return;

	/* Check for acceptance of cargo */
	if (ind->IsCargoAccepted(cargo) && !IndustryTemporarilyRefusesCargo(ind, cargo)) *c_accepts = true;

	/* Check for produced cargo */
	if (ind->IsCargoProduced(cargo)) *c_produces = true;
}

/**
 * Compute who can service the industry.
 *
 * Here, 'can service' means that they have trains and stations close enough
 * to the industry with the right cargo type and the right orders (ie has the
 * technical means).
 *
 * @param ind: Industry being investigated.
 *
 * @return: 0 if nobody can service the industry, 2 if the local company can
 * service the industry, and 1 otherwise (only competitors can service the
 * industry)
 */
int WhoCanServiceIndustry(Industry *ind)
{
	if (ind->stations_near.empty()) return 0; // No stations found at all => nobody services

	int result = 0;
	for (const Vehicle *v : Vehicle::Iterate()) {
		/* Is it worthwhile to try this vehicle? */
		if (v->owner != _local_company && result != 0) continue;

		/* Check whether it accepts the right kind of cargo */
		bool c_accepts = false;
		bool c_produces = false;
		if (v->type == VehicleType::Train && v->IsFrontEngine() && !HasBit(v->subtype, GVSF_VIRTUAL)) {
			for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
				CanCargoServiceIndustry(u->cargo_type, ind, &c_accepts, &c_produces);
			}
		} else if (v->type == VehicleType::Road || v->type == VehicleType::Ship || v->type == VehicleType::Aircraft) {
			CanCargoServiceIndustry(v->cargo_type, ind, &c_accepts, &c_produces);
		} else {
			continue;
		}
		if (!c_accepts && !c_produces) continue; // Wrong cargo

		/* Check orders of the vehicle.
		 * We cannot check the first of shared orders only, since the first vehicle in such a chain
		 * may have a different cargo type.
		 */
		for (const Order *o : v->Orders()) {
			if (o->IsType(OT_GOTO_STATION) && o->GetUnloadType() != OrderUnloadType::Transfer) {
				/* Vehicle visits a station to load or unload */
				Station *st = Station::Get(o->GetDestination().ToStationID());
				assert(st != nullptr);

				/* Same cargo produced by industry is dropped here => not serviced by vehicle v */
				if ((o->GetUnloadType() == OrderUnloadType::NoUnload) && !c_accepts) break;

				if (ind->stations_near.find(st) != ind->stations_near.end()) {
					if (v->owner == _local_company) return 2; // Company services industry
					result = 1; // Competitor services industry
				}
			}
		}
	}
	return result;
}

/**
 * Report news that industry production has changed significantly
 *
 * @param ind Industry with changed production
 * @param cargo Cargo type that has changed
 * @param percent Percentage of change (>0 means increase, <0 means decrease)
 */
static void ReportNewsProductionChangeIndustry(Industry *ind, CargoType cargo, int percent)
{
	NewsType nt;

	switch (WhoCanServiceIndustry(ind)) {
		case 0: nt = NewsType::IndustryNobody;  break;
		case 1: nt = NewsType::IndustryOther;   break;
		case 2: nt = NewsType::IndustryCompany; break;
		default: NOT_REACHED();
	}
	AddIndustryNewsItem(
		GetEncodedString(percent >= 0 ? STR_NEWS_INDUSTRY_PRODUCTION_INCREASE_SMOOTH : STR_NEWS_INDUSTRY_PRODUCTION_DECREASE_SMOOTH,
			CargoSpec::Get(cargo)->name, ind->index, abs(percent)
		),
		nt,
		ind->index
	);
}

static const uint PERCENT_TRANSPORTED_60 = 153;
static const uint PERCENT_TRANSPORTED_80 = 204;

/**
 * Change industry production or do closure
 * @param i Industry for which changes are performed
 * @param monthly true if it's the monthly call, false if it's the random call
 */
static void ChangeIndustryProduction(Industry *i, bool monthly)
{
	StringID str = STR_NULL;
	bool closeit = false;
	const IndustrySpec *indspec = GetIndustrySpec(i->type);
	bool standard = false;
	bool suppress_message = false;
	bool recalculate_multipliers = false; ///< reinitialize production_rate to match prod_level
	/* use original economy for industries using production related callbacks */
	bool original_economy = indspec->UsesOriginalEconomy();
	uint8_t div = 0;
	uint8_t mul = 0;
	int8_t increment = 0;
	/* A farm short of land for its fields grows no output (DESIGN.md Farm fields). */
	/* A sized type only grows through #GrowServedIndustry. */
	const bool hold_growth = IsSizedIndustryType(i->type) || FarmShortOfLand(i);

	bool callback_enabled = indspec->callback_mask.Test(monthly ? IndustryCallbackMask::MonthlyProdChange : IndustryCallbackMask::ProductionChange);
	if (callback_enabled) {
		uint16_t res = GetIndustryCallback(monthly ? CBID_INDUSTRY_MONTHLYPROD_CHANGE : CBID_INDUSTRY_PRODUCTION_CHANGE, 0, Random(), i, i->type, i->location.tile);
		if (res != CALLBACK_FAILED) { // failed callback means "do nothing"
			suppress_message = HasBit(res, 7);
			/* Get the custom message if any */
			if (HasBit(res, 8)) str = MapGRFStringID(indspec->grf_prop.grffile, GRFStringID(GB(GetRegister(0x100), 0, 16)));
			res = GB(res, 0, 4);
			switch (res) {
				default: NOT_REACHED();
				case 0x0: break;                  // Do nothing, but show the custom message if any
				case 0x1: div = 1; break;         // Halve industry production. If production reaches the quarter of the default, the industry is closed instead.
				case 0x2: mul = 1; break;         // Double industry production if it hasn't reached eight times of the original yet.
				case 0x3: closeit = true; break;  // The industry announces imminent closure, and is physically removed from the map next month.
				case 0x4: standard = true; break; // Do the standard random production change as if this industry was a primary one.
				case 0x5: case 0x6: case 0x7:     // Divide production by 4, 8, 16
				case 0x8: div = res - 0x3; break; // Divide production by 32
				case 0x9: case 0xA: case 0xB:     // Multiply production by 4, 8, 16
				case 0xC: mul = res - 0x7; break; // Multiply production by 32
				case 0xD:                         // decrement production
				case 0xE:                         // increment production
					increment = res == 0x0D ? -1 : 1;
					break;
				case 0xF:                         // Set production to third byte of register 0x100
					i->prod_level = Clamp(GB(GetRegister(0x100), 16, 8), PRODLEVEL_MINIMUM, PRODLEVEL_MAXIMUM);
					recalculate_multipliers = true;
					break;
			}
		}
	} else {
		if (monthly == original_economy) return;
		if (!original_economy && _settings_game.economy.type == EconomyType::Frozen) return;
		if (indspec->life_type == INDUSTRYLIFE_BLACK_HOLE) return;
	}

	if (standard || (!callback_enabled && indspec->life_type.Any({IndustryLifeType::Organic, IndustryLifeType::Extractive}))) {
		/* decrease or increase */
		bool only_decrease = indspec->behaviour.Test(IndustryBehaviour::DontIncrProd) && _settings_game.game_creation.landscape == LandscapeType::Temperate;

		if (original_economy) {
			if (only_decrease || Chance16(1, 3)) {
				/* If more than 60% transported, 66% chance of increase, else 33% chance of increase */
				if (!only_decrease && (i->GetProduced(0).history[LAST_MONTH].PctTransported() > PERCENT_TRANSPORTED_60) != Chance16(1, 3)) {
					mul = 1; // Increase production
				} else {
					div = 1; // Decrease production
				}
			}
		} else if (_settings_game.economy.type == EconomyType::Smooth) {
			closeit = !i->ctlflags.Any({IndustryControlFlag::NoClosure, IndustryControlFlag::NoProductionDecrease});
			for (auto &p : i->Produced()) {
				if (!IsValidCargoType(p.cargo)) continue;
				/* A held-back product only drifts on a transported share its buyers set. It holds its rate and keeps the industry open. */
				if (IsPeepProductHeldBack(i, &p - i->produced.get())) {
					closeit = false;
					continue;
				}
				uint32_t r = Random();
				int old_prod, new_prod, percent;
				new_prod = old_prod = p.rate;

				/* 1 in 22 chance to change production rate, randomly up/down depending on percent transported last month */
				if (Chance16I(1, 22, r >> 16)) {
					int prod_change_direction;
					if (only_decrease) {
						prod_change_direction = -1;
					} else if (p.history[LAST_MONTH].PctTransported() <= PERCENT_TRANSPORTED_60) {
						prod_change_direction = Chance16I(1, 3, r) ? 1 : -1;
					} else if (p.history[LAST_MONTH].PctTransported() <= PERCENT_TRANSPORTED_80) {
						prod_change_direction = Chance16I(2, 3, r) ? 1 : -1;
					} else {
						prod_change_direction = Chance16I(5, 6, r) ? 1 : -1;
					}
					new_prod += prod_change_direction * (std::max(((RandomRange(50) + 10) * old_prod) >> 8, 1U));
				}

				/* Prevent production to overflow or Oil Rig passengers to be over-"produced" */
				const size_t slot = &p - i->produced.get();
				new_prod = Clamp(new_prod, IsTownFarm(i) ? IndustryFoundingRate(i->type, 0, slot) : 1, 255);
				if (IsValidCargoType(p.cargo) && p.cargo == GetCargoTypeByLabel(CT_PASSENGERS) && !indspec->behaviour.Test(IndustryBehaviour::NoPaxProdClamp)) {
					new_prod = Clamp(new_prod, 0, 16);
				}

				/* If override flags are set, prevent actually changing production if any was decided on */
				if (i->ctlflags.Test(IndustryControlFlag::NoProductionDecrease) && new_prod < old_prod) continue;
				if ((i->ctlflags.Test(IndustryControlFlag::NoProductionIncrease) || hold_growth) && new_prod > old_prod) new_prod = old_prod;

				/* Do not stop closing the industry when it has the lowest possible production rate */
				if (new_prod == old_prod && old_prod > 1) {
					closeit = false;
					continue;
				}

				percent = (old_prod == 0) ? 100 : (new_prod * 100 / old_prod - 100);
				p.rate = new_prod;

				/* Close the industry when it has the lowest possible production rate */
				if (new_prod > 1) closeit = false;

				if (abs(percent) >= 10) {
					ReportNewsProductionChangeIndustry(i, p.cargo, percent);
				}
			}
		}
	}

	/* If override flags are set, prevent actually changing production if any was decided on */
	if (i->ctlflags.Test(IndustryControlFlag::NoProductionDecrease) && (div > 0 || increment < 0)) return;
	if ((i->ctlflags.Test(IndustryControlFlag::NoProductionIncrease) || hold_growth) && (mul > 0 || increment > 0)) return;
	if (i->ctlflags.Test(IndustryControlFlag::ExternalProdLevel)) {
		div = 0;
		mul = 0;
		increment = 0;
	}

	if (!callback_enabled && indspec->life_type.Test(IndustryLifeType::Processing)) {
		if ((EconTime::CurYear() - i->last_prod_year) >= PROCESSING_INDUSTRY_ABANDONMENT_YEARS && Chance16(1, original_economy ? 2 : 180)) {
			closeit = true;
		}
	}

	/* Increase if needed */
	while (mul-- != 0 && i->prod_level < PRODLEVEL_MAXIMUM) {
		i->prod_level = std::min<int>(i->prod_level * 2, PRODLEVEL_MAXIMUM);
		recalculate_multipliers = true;
		if (str == STR_NULL) str = indspec->production_up_text;
	}

	/* Decrease if needed */
	while (div-- != 0 && !closeit) {
		if (i->prod_level == PRODLEVEL_MINIMUM) {
			closeit = true;
			break;
		} else {
			i->prod_level = std::max<int>(i->prod_level / 2, PRODLEVEL_MINIMUM);
			recalculate_multipliers = true;
			if (str == STR_NULL) str = indspec->production_down_text;
		}
	}

	/* Increase or Decreasing the production level if needed */
	if (increment != 0) {
		if (increment < 0 && i->prod_level == PRODLEVEL_MINIMUM) {
			closeit = true;
		} else {
			i->prod_level = ClampU(i->prod_level + increment, PRODLEVEL_MINIMUM, PRODLEVEL_MAXIMUM);
			recalculate_multipliers = true;
		}
	}

	/* Recalculate production_rate
	 * For non-smooth economy these should always be synchronized with prod_level */
	if (recalculate_multipliers) i->RecomputeProductionMultipliers();

	if (closeit && CloseIndustryIfAllowed(i, !suppress_message)) return;

	if (!suppress_message && str != STR_NULL) {
		NewsType nt;
		/* Compute news category */
		if (closeit) {
			nt = NewsType::IndustryClose;
			AI::BroadcastNewEvent(new ScriptEventIndustryClose(i->index));
			Game::NewEvent(new ScriptEventIndustryClose(i->index));
		} else {
			switch (WhoCanServiceIndustry(i)) {
				case 0: nt = NewsType::IndustryNobody;  break;
				case 1: nt = NewsType::IndustryOther;   break;
				case 2: nt = NewsType::IndustryCompany; break;
				default: NOT_REACHED();
			}
		}
		/* Set parameters of news string */
		EncodedString headline;
		if (str > STR_LAST_STRINGID) {
			headline = GetEncodedString(str, STR_TOWN_NAME, i->town->index, indspec->name);
		} else if (closeit) {
			headline = GetEncodedString(str, WorldString(STR_FORMAT_INDUSTRY_NAME), i->town->index, indspec->name);
		} else {
			headline = GetEncodedString(str, i->index);
		}
		/* and report the news to the user */
		if (closeit) {
			AddTileNewsItem(std::move(headline), nt, i->location.tile + TileDiffXY(1, 1));
		} else {
			AddIndustryNewsItem(std::move(headline), nt, i->index);
		}
	}
}

/** Changes the production of @p i as #ChangeIndustryProduction does, a field farm's size following its rates. */
static void ChangeProductionAndFarmSize(Industry *i, bool monthly)
{
	const uint rates_before = SumProductRates(i);
	ChangeIndustryProduction(i, monthly);
	FollowFarmSize(i, rates_before);
}

/**
 * Daily handler for the industry changes
 * Taking the original map size of 256*256, the number of random changes was always of just one unit.
 * But it cannot be the same on smaller or bigger maps. That number has to be scaled up or down.
 * For small maps, it implies that less than one change per month is required, while on bigger maps,
 * it would be way more. The daily loop handles those changes.
 */
void IndustryDailyLoop()
{
	_economy.industry_daily_change_counter += _economy.industry_daily_increment;

	/* Bits 16-31 of industry_construction_counter contain the number of industries to change/create today,
	 * the lower 16 bit are a fractional part that might accumulate over several days until it
	 * is sufficient for an industry. */
	uint16_t change_loop = _economy.industry_daily_change_counter >> 16;

	/* Reset the active part of the counter, just keeping the "fractional part" */
	_economy.industry_daily_change_counter &= 0xFFFF;

	if (change_loop == 0) {
		return;  // Nothing to do? get out
	}

	AutoRestoreBackup cur_company(_current_company, OWNER_NONE);

	/* perform the required industry changes for the day */

	uint perc = 3; // Between 3% and 9% chance of creating a new industry.
	const uint standing = CountedIndustries();
	if ((_industry_builder.wanted_inds >> 16) > standing) {
		perc = std::min(9u, perc + (_industry_builder.wanted_inds >> 16) - standing);
	}
	for (uint16_t j = 0; j < change_loop; j++) {
		if (Chance16(perc, 100)) {
			_industry_builder.TryBuildNewIndustry();
		} else {
			Industry *i = Industry::GetRandom();
			if (i != nullptr) {
				ChangeProductionAndFarmSize(i, false);
				SetWindowDirty(WindowClass::IndustryView, i->index);
			}
		}
	}

	/* production-change */
	InvalidateWindowData(WindowClass::IndustryDirectory, 0, IDIWD_PRODUCTION_CHANGE);
}

/** The change a month brings to the output, fields and site of @p i, which can announce its closure. */
void ChangeIndustryOverMonth(Industry *i)
{
	FarmMonthlyTry(i);
	if (i->prod_level != PRODLEVEL_CLOSURE && !GrowServedIndustry(i)) ChangeProductionAndFarmSize(i, true);
	GrowIndustrySite(i);
	SetWindowDirty(WindowClass::IndustryView, i->index);
}

void IndustryMonthlyLoop()
{
	AutoRestoreBackup cur_company(_current_company, OWNER_NONE);

	_industry_builder.MonthlyLoop();

	for (Industry *i : Industry::Iterate()) {
		UpdateIndustryStatistics(i);
		if (i->prod_level == PRODLEVEL_CLOSURE) {
			delete i;
		} else {
			ChangeIndustryOverMonth(i);
		}
	}

	/* production-change */
	InvalidateWindowData(WindowClass::IndustryDirectory, 0, IDIWD_PRODUCTION_CHANGE);
}


void InitializeIndustries()
{
	Industry::industries.fill({});
	_industry_sound_tile = TileIndex{};

	_industry_builder.Reset();
}

/** Verify whether the generated industries are complete, and warn the user if not. */
void CheckIndustries()
{
	int count = 0;
	for (IndustryType it = 0; it < NUM_INDUSTRYTYPES; it++) {
		if (Industry::GetIndustryTypeCount(it) > 0) continue; // Types of existing industries can be skipped.

		bool force_at_least_one;
		uint32_t chance = GetScaledIndustryGenerationProbability(it, std::nullopt, &force_at_least_one);
		if (chance == 0 || !force_at_least_one) continue; // Types that are not available can be skipped.

		const IndustrySpec *is = GetIndustrySpec(it);
		ShowErrorMessage(GetEncodedString(STR_ERROR_NO_SUITABLE_PLACES_FOR_INDUSTRIES, is->name),
			GetEncodedString(STR_ERROR_NO_SUITABLE_PLACES_FOR_INDUSTRIES_EXPLANATION), WarningLevel::Warning);

		count++;
		if (count >= 3) break; // Don't swamp the user with errors.
	}
}

/**
 * Is an industry with the spec a raw industry?
 * @return true if it should be handled as a raw industry
 */
bool IndustrySpec::IsRawIndustry() const
{
	return this->life_type.Any({IndustryLifeType::Extractive, IndustryLifeType::Organic});
}

/**
 * Is an industry with the spec a processing industry?
 * @return true if it should be handled as a processing industry
 */
bool IndustrySpec::IsProcessingIndustry() const
{
	/* Lumber mills are neither raw nor processing */
	return this->life_type.Test(IndustryLifeType::Processing) &&
			!this->behaviour.Test(IndustryBehaviour::CutTrees);
}

/**
 * Get the cost for constructing this industry
 * @return the cost (inflation corrected etc)
 */
Money IndustrySpec::GetConstructionCost() const
{
	/* Building raw industries like secondary uses different price base */
	return (_price[(_settings_game.construction.raw_industry_construction == 1 && this->IsRawIndustry()) ?
			Price::BuildIndustryRaw : Price::BuildIndustry] * this->cost_multiplier) >> 8;
}

/**
 * Get the cost for removing this industry
 * Take note that the cost will always be zero for non-grf industries.
 * Only if the grf author did specified a cost will it be applicable.
 * @return the cost (inflation corrected etc)
 */
Money IndustrySpec::GetRemovalCost() const
{
	return (_price[Price::ClearIndustry] * this->removal_cost_multiplier) >> 8;
}

/**
 * Determines whether this industrytype uses standard/newgrf production changes.
 * @return true if original economy is used.
 */
bool IndustrySpec::UsesOriginalEconomy() const
{
	return _settings_game.economy.type == EconomyType::Original ||
		this->callback_mask.Any({
			IndustryCallbackMask::Production256Ticks,
			IndustryCallbackMask::ProductionCargoArrival, // production callbacks
			IndustryCallbackMask::MonthlyProdChange,
			IndustryCallbackMask::ProductionChange,
			IndustryCallbackMask::ProdChangeBuild}); // production change callbacks
}

/** @copydoc TerraformTileProc */
static CommandCost TerraformTile_Industry(TileIndex tile, DoCommandFlags flags, int z_new, Slope tileh_new)
{
	if (AutoslopeEnabled()) {
		/* We imitate here TTDP's behaviour:
		 *  - Both new and old slope must not be steep.
		 *  - TileMaxZ must not be changed.
		 *  - Allow autoslope by default.
		 *  - Disallow autoslope if callback succeeds and returns non-zero.
		 */
		Slope tileh_old = GetTileSlope(tile);
		/* TileMaxZ must not be changed. Slopes must not be steep. */
		if (!IsSteepSlope(tileh_old) && !IsSteepSlope(tileh_new) && (GetTileMaxZ(tile) == z_new + GetSlopeMaxZ(tileh_new))) {
			const IndustryGfx gfx = GetIndustryGfx(tile);
			const IndustryTileSpec *itspec = GetIndustryTileSpec(gfx);

			/* Call callback 3C 'disable autosloping for industry tiles'. */
			if (itspec->callback_mask.Test(IndustryTileCallbackMask::Autoslope)) {
				/* If the callback fails, allow autoslope. */
				uint16_t res = GetIndustryTileCallback(CBID_INDTILE_AUTOSLOPE, 0, 0, gfx, Industry::GetByTile(tile), tile);
				if (res == CALLBACK_FAILED || !ConvertBooleanCallback(itspec->grf_prop.grffile, CBID_INDTILE_AUTOSLOPE, res)) return CommandCost(ExpensesType::Construction, _price[Price::BuildFoundation]);
			} else {
				/* allow autoslope */
				return CommandCost(ExpensesType::Construction, _price[Price::BuildFoundation]);
			}
		}
	}
	return Command<Commands::LandscapeClear>::Do(flags, tile);
}

/** TileTypeProcs definitions for TileType::Industry tiles. */
extern const TileTypeProcs _tile_type_industry_procs = {
	.draw_tile_proc = DrawTile_Industry,
	.get_slope_pixel_z_proc = GetSlopePixelZ_MaxZ,
	.clear_tile_proc = ClearTile_Industry,
	.add_accepted_cargo_proc = AddAcceptedCargo_Industry,
	.get_tile_desc_proc = GetTileDesc_Industry,
	.click_tile_proc = ClickTile_Industry,
	.animate_tile_proc = AnimateTile_Industry,
	.tile_loop_proc = TileLoop_Industry,
	.change_tile_owner_proc = ChangeTileOwner_Industry,
	.get_foundation_proc = GetFoundation_Industry,
	.terraform_tile_proc = TerraformTile_Industry,
};

bool IndustryCompare::operator() (const IndustryListEntry &lhs, const IndustryListEntry &rhs) const
{
	/* Compare by distance first and use index as a tiebreaker. */
	return std::tie(lhs.distance, lhs.industry->index) < std::tie(rhs.distance, rhs.industry->index);
}

/**
 * Remove unused industry accepted/produced slots -- entries after the last slot with valid cargo.
 * @param ind Industry to trim slots.
 */
void TrimIndustryAcceptedProduced(Industry *ind)
{
	uint8_t accepted_cargo_count = 0;
	for (uint8_t j = 0; j < ind->accepted_cargo_count; j++) {
		if (ind->accepted[j].cargo != INVALID_CARGO) accepted_cargo_count = j + 1;
	}
	ind->accepted_cargo_count = accepted_cargo_count;

	uint8_t produced_cargo_count = 0;
	for (uint8_t j = 0; j < ind->produced_cargo_count; j++) {
		if (ind->produced[j].cargo != INVALID_CARGO) produced_cargo_count = j + 1;
	}
	ind->produced_cargo_count = produced_cargo_count;
}
