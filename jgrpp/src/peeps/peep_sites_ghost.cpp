/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_sites_ghost.cpp The peeps_sites ghost test: an industry's ghost against the founding it stands for (docs/ui/fund-window.md Blueprint). */

#include "../stdafx.h"
#include "peep.h"
#include "peep_console.h"
#include "../animated_tile.h"
#include "../command_func.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../console_func.h"
#include "../core/random_func.hpp"
#include "../drag_ghost.h"
#include "../industry.h"
#include "../industry_cmd.h"
#include "../industry_ghost.h"
#include "../industry_map.h"
#include "../industry_site.h"
#include "../industry_sizes.h"
#include "../landscape.h"
#include "../map_func.h"
#include "../object_base.h"
#include "../strings_func.h"
#include "../tile_trial.h"
#include "../town.h"
#include "../tunnel_base.h"
#include "../viewport_func.h"
#include "../worldgen/industry_regions.h"

#include "../table/sprites.h"
#include "../table/strings.h"

#include <algorithm>
#include <chrono>
#include <map>

#include "../safeguards.h"

/** The rows of the blueprint's land table that a spot can stand for. */
enum class GhostLand : uint8_t {
	Flat, ///< L1
	Levelled, ///< L2
	Sloped, ///< L3
	Water, ///< L4
	Edge, ///< L5
	End,
};
static constexpr std::array<std::string_view, to_underlying(GhostLand::End)> LAND_NAMES = {"flat", "levelled", "sloped", "water", "edge"};

/** What a plan must leave as it finds it, beside the map. */
struct GameMark {
	uint64_t map = WholeMapDigest();
	uint32_t random_first = _random.state[0];
	uint32_t random_second = _random.state[1];
	size_t animated = _animated_tiles.size();
	size_t industries = Industry::GetNumItems();

	bool operator==(const GameMark &) const = default;
};

/** The tally of one type on one layout. */
struct GhostTally {
	uint accepted = 0;
	uint refused = 0;
	uint bad = 0;
	uint compared = 0;
	uint tunnels = 0;
	std::map<std::string, uint> reasons;
	std::chrono::microseconds worst{};
	std::chrono::microseconds total{};
	uint plans = 0;

	/** Counts a failed check, and prints the first few of a layout. */
	void Fail(const IndustryHover &hover, std::string_view what)
	{
		static constexpr uint SHOWN = 4;
		if (this->bad++ >= SHOWN) return;
		IConsolePrint(CC_ERROR, "ghost,bad,type {},layout {},at {}_{},{}", hover.type, hover.layout, TileX(hover.tile), TileY(hover.tile), what);
	}
};

static bool IsMarked(const DragGhostPlan &plan, TileIndex tile)
{
	return std::ranges::any_of(plan.marks, [&](const auto &mark) { return mark.first == tile && mark.second == GhostMark::Refused; });
}

static DragGhostPlan TimedPlan(const IndustryHover &hover, GhostTally &tally)
{
	const auto start = std::chrono::steady_clock::now();
	DragGhostPlan plan = PlanIndustryGhost(hover);
	const auto took = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start);
	tally.total += took;
	tally.plans++;
	tally.worst = std::max(tally.worst, took);
	return plan;
}

/** Checks a refused spot's marks against what stands on each of its tiles. */
static void CheckRefusedGhost(const IndustryHover &hover, CommandCost &cost, const DragGhostPlan &plan, GhostTally &tally)
{
	if (plan.marks.empty()) tally.Fail(hover, "refused with no red tile");
	const std::string reason = ErrorText(cost);
	tally.reasons[reason]++;
	if (plan.label.find(ShortRefusalReason(reason)) == std::string::npos) tally.Fail(hover, fmt::format("label \"{}\" for \"{}\"", plan.label, reason));
	if (cost.GetTile() != INVALID_TILE && !IsMarked(plan, cost.GetTile())) tally.Fail(hover, "the tile the command names has no mark");
	const IndustrySiteAsk ask{hover.tile, hover.type, hover.layout, static_cast<uint16_t>(GB(hover.seed, 0, 16)), _current_company};
	for (const IndustryTileLayoutTile &part : GetIndustrySpec(hover.type)->layouts[hover.layout]) {
		const TileIndex tile = TileAddWrap(hover.tile, part.ti.x, part.ti.y);
		if (tile == INVALID_TILE || part.gfx == GFX_WATERTILE_SPECIALCHECK) continue;
		const bool free = CheckIndustryTileFree(tile, part, hover.type).Succeeded() && CheckIndustryTileSlope(tile, part, ask).Succeeded();
		const bool laid = std::ranges::any_of(plan.scene, [&](const TileSceneSprite &sprite) { return sprite.tile == tile; });
		if (free != laid) tally.Fail(hover, free ? "a free tile is not laid" : "a blocked tile is laid");
		if (!free && !IsMarked(plan, tile)) tally.Fail(hover, "a blocked tile has no mark");
	}
}

/** The row of the blueprint's land table that @p hover's spot is. */
static GhostLand LandOf(const IndustryHover &hover)
{
	const IndustryTileLayout &layout = GetIndustrySpec(hover.type)->layouts[hover.layout];
	const Dimension size = IndustryLayoutSize(layout);
	static constexpr uint EDGE = 4;
	if (TileX(hover.tile) <= EDGE || TileY(hover.tile) <= EDGE || TileX(hover.tile) + size.width + EDGE >= Map::MaxX() || TileY(hover.tile) + size.height + EDGE >= Map::MaxY()) return GhostLand::Edge;
	if (std::ranges::any_of(layout, [&](const IndustryTileLayoutTile &part) { return IsWaterTile(TileAddXY(hover.tile, part.ti.x, part.ti.y)); })) return GhostLand::Water;
	const std::optional<std::vector<LevelledCorner>> levelled = PlanIndustryLevelling(hover.tile, hover.type, hover.layout);
	if (levelled.has_value()) return levelled->empty() ? GhostLand::Flat : GhostLand::Levelled;
	const bool flat = std::ranges::all_of(layout, [&](const IndustryTileLayoutTile &part) { return IsTileFlat(TileAddXY(hover.tile, part.ti.x, part.ti.y)); });
	return flat ? GhostLand::Flat : GhostLand::Sloped;
}

static std::string NameSprites(std::span<const TileSceneSprite> sprites)
{
	std::string names;
	for (const TileSceneSprite &sprite : sprites) names += fmt::format(" {:X}/{:X}@{}_{}", sprite.image, sprite.pal, sprite.x, sprite.y);
	return names;
}

/** Checks that @p built works and hires what the window's row for @p hover says, unless its founding draws its rate at random. */
static void CheckFigures(const IndustryHover &hover, const Industry *built, GhostTally &tally)
{
	const IndustrySpec *spec = GetIndustrySpec(hover.type);
	uint64_t made = 0;
	for (size_t slot = 0; slot < built->Produced().size(); slot++) {
		const CargoType cargo = built->Produced()[slot].cargo;
		if (spec->production_rate[slot] == 0 || !IsValidCargoType(cargo)) continue;
		if (!IndustryStartRate(hover.type, hover.layout, slot).has_value()) return;
		made += PeepFullCrewDay(built, slot) * 10 / CargoSpec::Get(cargo)->UnitsPerBaseUnit();
	}
	const PeepCrew *crew = PeepIndustryCrew(built->index);
	if (crew == nullptr) {
		tally.Fail(hover, "has no crew");
		return;
	}
	const PeepSiteFigures figures = PeepSiteFiguresOf(hover.type, hover.layout);
	if (crew->jobs != figures.jobs) tally.Fail(hover, fmt::format("has {} jobs, {} on its row", crew->jobs, figures.jobs));
	/* A platform's field and an island change what a site makes, and the row cannot know either. */
	if (crew->island || IsPeepPlatformType(hover.type)) return;
	const std::optional<uint64_t> limit = PeepIndustryDayTenths(built);
	/* Each slot rounds to its unit here, up to a tonne, and the row rounds their sum. */
	const uint64_t slack = limit.has_value() ? 0 : 5 * built->Produced().size();
	const uint64_t day_tenths = limit.value_or(made);
	if (std::max(day_tenths, figures.day_tenths) - std::min(day_tenths, figures.day_tenths) > slack) {
		tally.Fail(hover, fmt::format("works {} tenths of a tonne a day, {} on its row", day_tenths, figures.day_tenths));
	}
}

/** Founds @p hover as a click does, and checks that it stands as its ghost showed it and costs what its row says. */
static void CompareWithFounding(const IndustryHover &hover, const DragGhostPlan &plan, GhostTally &tally)
{
	const std::optional<std::vector<LevelledCorner>> levelled = PlanIndustryLevelling(hover.tile, hover.type, hover.layout);
	const bool editor = _game_mode == GameMode::Editor;
	const Money money_before = editor ? Money{} : Money{Company::Get(_current_company)->money};
	std::vector<IndustryID> before;
	for (const Industry *i : Industry::Iterate()) before.push_back(i->index);
	bool posted = false;
	{
		const IndustryFoundingScope founding;
		posted = Command<Commands::BuildIndustry>::Post(STR_ERROR_CAN_T_CONSTRUCT_THIS_INDUSTRY, hover.tile, hover.type, hover.layout, false, hover.seed);
	}
	Industry *built = nullptr;
	for (Industry *i : Industry::Iterate()) {
		if (!std::ranges::binary_search(before, i->index)) built = i;
	}
	if (!posted || built == nullptr) {
		tally.Fail(hover, "the ghost stood and the click built nothing");
		return;
	}
	tally.compared++;
	if (built->location.tile != hover.tile && !built->location.Contains(hover.tile)) tally.Fail(hover, "built elsewhere");
	if (built->selected_layout != hover.layout + 1) tally.Fail(hover, "built on another layout");
	const Money paid = editor ? IndustryFundingCost(hover.type, hover.layout) : Money{money_before - Company::Get(_current_company)->money};
	if (paid != IndustryFundingCost(hover.type, hover.layout)) tally.Fail(hover, fmt::format("paid {} for a row of {}", paid.base(), IndustryFundingCost(hover.type, hover.layout).base()));
	CheckFigures(hover, built, tally);
	if (levelled.has_value()) {
		for (const LevelledCorner &corner : *levelled) {
			if (TileHeight(corner.tile) != corner.height) tally.Fail(hover, fmt::format("corner {}_{} is {} high, {} in the ghost", TileX(corner.tile), TileY(corner.tile), TileHeight(corner.tile), corner.height));
		}
	}
	for (const TileIndex tile : built->location) {
		if (built->TileBelongsToIndustry(tile)) SetIndustryCompleted(tile);
	}
	const std::vector<TileSceneSprite> scene = ViewportCaptureTileScene(plan.area, plan.standing);
	for (const TileIndex tile : plan.area) {
		/* A farm's fields are no part of its ghost. */
		if (IsTileType(tile, TileType::Fields)) continue;
		const auto of_tile = [&](const TileSceneSprite &sprite) { return sprite.tile == tile; };
		std::vector<TileSceneSprite> shown;
		std::vector<TileSceneSprite> stands;
		std::ranges::copy_if(plan.scene, std::back_inserter(shown), of_tile);
		std::ranges::copy_if(scene, std::back_inserter(stands), of_tile);
		const bool same = std::ranges::equal(shown, stands, [&](const TileSceneSprite &a, TileSceneSprite b) {
			/* A new store stands grey until it is supplied, and its ghost shows it open. */
			if (b.pal == PALETTE_CRASH && IsPeepStoreGrey(built)) b.pal = a.pal;
			return a.SameAs(b);
		});
		if (!same) {
			tally.Fail(hover, fmt::format("tile {}_{} shows{}, stands as{}", TileX(tile), TileY(tile), NameSprites(shown), NameSprites(stands)));
			break;
		}
	}
	delete built;
}

/** Raises a ridge past the south side of @p hover's flat land, high enough for the levelling to take a tile two levels down. */
static void RaiseRidge(const IndustryHover &hover, TileTrial &trial)
{
	static constexpr int RISE = 3;
	const Dimension size = IndustryLayoutSize(GetIndustrySpec(hover.type)->layouts[hover.layout]);
	const TileIndex ridge = TileAddWrap(hover.tile, size.width + _settings_game.construction.industry_platform + 1, 0);
	if (ridge == INVALID_TILE) return;
	const int top = static_cast<int>(TileHeight(hover.tile)) + RISE;
	const int ridge_x = TileX(ridge);
	const int ridge_y = TileY(ridge);
	for (const TileIndex tile : TileArea(ridge, 1, 2).Expand(RISE - 1)) {
		const int y = TileY(tile);
		const int away = std::abs(static_cast<int>(TileX(tile)) - ridge_x) + std::max({ridge_y - y, y - ridge_y - 1, 0});
		if (static_cast<int>(TileHeight(tile)) >= top - away) continue;
		trial.Keep(tile);
		_m[tile].height = static_cast<uint8_t>(top - away);
	}
}

/** Puts a tunnel halfway down a tile that founding @p hover beside a ridge lowers by two levels, and checks that the founding then leaves the land as it lies. */
static void CheckTunnelUnderLevelling(const IndustryHover &hover, GhostTally &tally)
{
	TileTrial trial;
	RaiseRidge(hover, trial);
	const std::optional<std::vector<LevelledCorner>> levelled = PlanIndustryLevelling(hover.tile, hover.type, hover.layout);
	if (!levelled.has_value() || !Tunnel::CanAllocateItem()) return;
	const auto height_after = [&](TileIndex corner) {
		const auto moved = std::ranges::find(*levelled, corner, &LevelledCorner::tile);
		return static_cast<int>(moved == levelled->end() ? TileHeight(corner) : moved->height);
	};
	for (const LevelledCorner &corner : *levelled) {
		const TileIndex tile = corner.tile;
		const int low_before = GetTileZ(tile);
		const int low_after = std::min({height_after(tile), height_after(tile + TileDiffXY(1, 0)), height_after(tile + TileDiffXY(0, 1)), height_after(tile + TileDiffXY(1, 1))});
		if (low_before - low_after < 2) continue;
		const Tunnel *tunnel = Tunnel::Create(tile, tile, static_cast<uint8_t>(low_before - 1), false);
		if (PlanIndustryLevelling(hover.tile, hover.type, hover.layout).has_value()) tally.Fail(hover, "levels through a tunnel");
		delete tunnel;
		tally.tunnels++;
		return;
	}
}

/** A spot for the test: mostly where the type can stand, some at the map's edge and some anywhere. */
static TileIndex DrawSpot(const IndustryHover &hover, uint draw)
{
	static constexpr uint EDGE_EVERY = 10;
	static constexpr uint ANY_EVERY = 5;
	TileIndex pointed = draw % ANY_EVERY == 0 ? RandomTile() : worldgen::DrawIndustryRegionTile(hover.type);
	if (draw % EDGE_EVERY == 1) pointed = draw % (2 * EDGE_EVERY) == 1 ? TileXY(Map::MaxX(), TileY(pointed)) : TileXY(TileX(pointed), 0);
	return IndustryOriginAt(pointed, hover.type, hover.layout);
}

/** Runs @p spots spots of @p hover's type and layout. */
static GhostTally TestGhostLayout(IndustryHover hover, uint spots)
{
	static constexpr uint COMPARED_EACH = 2;
	GhostTally tally;
	std::array<uint, to_underlying(GhostLand::End)> compared{};
	/* The draws read the region map, which the plans must not see from here. */
	std::vector<TileIndex> tiles;
	{
		const worldgen::IndustryRegionScope regions;
		for (uint draw = 0; draw < spots; draw++) tiles.push_back(DrawSpot(hover, draw));
	}
	std::vector<IndustryHover> to_found;
	const GameMark before;
	const uint plans_before = tally.plans;
	for (const TileIndex tile : tiles) {
		hover.tile = tile;
		hover.seed = tile.base() * 2654435761U;
		const DragGhostPlan plan = TimedPlan(hover, tally);
		const IndustryFoundingScope founding;
		CommandCost cost = [&] {
			const worldgen::KeptIndustryRegionScope regions;
			return TestIndustryFounding(hover);
		}();
		if (cost.Failed()) {
			tally.refused++;
			CheckRefusedGhost(hover, cost, plan, tally);
			continue;
		}
		tally.accepted++;
		if (!plan.marks.empty()) tally.Fail(hover, "accepted with a red tile");
		if (plan.scene.empty()) tally.Fail(hover, "accepted and shows nothing");
		uint &of_land = compared[to_underlying(LandOf(hover))];
		if (of_land++ < COMPARED_EACH) to_found.push_back(hover);
		CheckTunnelUnderLevelling(hover, tally);
	}
	if (tally.plans != plans_before && !(GameMark{} == before)) tally.Fail(hover, "the plans changed the game");
	for (const IndustryHover &spot : to_found) {
		worldgen::DropKeptIndustryRegions();
		const DragGhostPlan plan = TimedPlan(spot, tally);
		const IndustryFoundingScope founding;
		if (!plan.marks.empty()) continue; // An earlier founding took its land.
		CompareWithFounding(spot, plan, tally);
	}
	std::string lands;
	for (size_t land = 0; land < compared.size(); land++) {
		if (compared[land] != 0) lands += fmt::format("{}{} {}", lands.empty() ? "" : " ", LAND_NAMES[land], compared[land]);
	}
	IConsolePrint(tally.bad == 0 ? CC_INFO : CC_ERROR, "ghost,{},type {} {},layout {},accepted {},refused {},founded {},tunnels {},{},us {} worst {}", tally.bad == 0 ? "ok" : "bad", hover.type,
			IndustrySizedName(hover.type, hover.layout), hover.layout, tally.accepted, tally.refused, tally.compared, tally.tunnels, lands, tally.plans == 0 ? 0 : tally.total.count() / tally.plans, tally.worst.count());
	return tally;
}

/** Every type and layout a founder can pick, as the local company and then as the editor, on @p spots spots each. */
void RunSitesGhost(uint spots, std::optional<IndustryType> only)
{
	const CompanyID company = TestCompany();
	Company::Get(company)->money = INT64_MAX / 4;
	const AutoRestoreBackup raw_types(_settings_game.construction.raw_industry_construction, uint8_t{1});
	std::map<std::string, uint> reasons;
	uint bad = 0;
	uint layouts = 0;
	for (const bool editor : {false, true}) {
		const AutoRestoreBackup mode(_game_mode, editor ? GameMode::Editor : _game_mode);
		const ActAs acting(company);
		const AutoRestoreBackup local(_local_company, editor ? CompanyID{OWNER_NONE} : _local_company);
		for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
			if (!GetIndustrySpec(type)->enabled || (only.has_value() && type != *only)) continue;
			for (const size_t layout : IndustryLayoutsOffered(type)) {
				const GhostTally tally = TestGhostLayout({INVALID_TILE, type, static_cast<uint32_t>(layout), 0}, editor ? spots / 4 : spots);
				for (const auto &[reason, count] : tally.reasons) reasons[reason] += count;
				bad += tally.bad;
				layouts++;
			}
		}
		IConsolePrint(CC_INFO, "ghost,done as {}", editor ? "editor" : "company");
	}
	for (const auto &[reason, count] : reasons) IConsolePrint(CC_INFO, "ghost,refused {},{}", count, reason);
	IConsolePrint(bad == 0 ? CC_INFO : CC_ERROR, "ghost,{},layouts {},bad {}", bad == 0 ? "all ok" : "failed", layouts, bad);
}
