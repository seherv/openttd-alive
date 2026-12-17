/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file industry_ghost.cpp The industry a click of the funding tool builds, shown before the click (docs/ui/fund-window.md). */

#include "stdafx.h"
#include "industry_ghost.h"

#include "clear_map.h"
#include "command_func.h"
#include "company_func.h"
#include "drag_ghost.h"
#include "genworld.h"
#include "industry_cmd.h"
#include "industry_sizes.h"
#include "industry_trial.h"
#include "map_func.h"
#include "object_base.h"
#include "openttd.h"
#include "strings_func.h"
#include "tile_map.h"
#include "town.h"
#include "viewport_func.h"
#include "water_map.h"
#include "worldgen/industry_regions.h"

#include "table/strings.h"

#include <algorithm>
#include <utility>

#include "safeguards.h"

extern bool _ignore_industry_restrictions;

/** Past the last index the pool gives. #IndustryID::Invalid means an industry not built yet to a set, which shows it with other sprites. */
static constexpr IndustryID TRIAL_INDUSTRY{0xFFFE};
static_assert(TRIAL_INDUSTRY != IndustryID::Invalid() && TRIAL_INDUSTRY.base() >= IndustryPool::MAX_SIZE);

static IndustryTrial *_open_trial = nullptr;

IndustryTrial::IndustryTrial(const IndustrySiteAsk &ask, Town *t) : industry(TRIAL_INDUSTRY)
{
	SetIndustryLook(&this->industry, ask, t);
	DecideIndustryColour(&this->industry);
	_open_trial = this;
}

IndustryTrial::~IndustryTrial()
{
	_open_trial = nullptr;
	/* An industry without an area was never built, so its destructor takes nothing off the map. */
	this->industry.location.w = 0;
}

IndustryTrial *IndustryTrial::Open()
{
	return _open_trial;
}

/** Moves the land's @p corners, which clears the tiles that meet at each as terraforming does. */
void IndustryTrial::Level(std::span<const LevelledCorner> corners)
{
	for (const LevelledCorner &corner : corners) {
		this->Keep(corner.tile);
		_m[corner.tile].height = corner.height;
		for (const auto &[dx, dy] : {std::pair{0, 0}, std::pair{-1, 0}, std::pair{0, -1}, std::pair{-1, -1}}) {
			const TileIndex touched = TileAddWrap(corner.tile, dx, dy);
			if (touched == INVALID_TILE || IsTileType(touched, TileType::Void)) continue;
			this->Keep(touched);
			MakeClear(touched, ClearGround::Grass, _generating_world ? 3 : 0);
			this->changed.push_back(touched);
		}
	}
}

/** Stands tile @p part of the layout on @p tile, finished, over whatever is there. */
void IndustryTrial::Lay(TileIndex tile, const IndustryTileLayoutTile &part)
{
	this->Keep(tile);
	const WaterClass water = IsWaterTile(tile) ? GetWaterClass(tile) : WaterClass::Invalid;
	MakeIndustry(tile, this->industry.index, part.gfx, 0, water);
	SetIndustryCompleted(tile);
	this->industry.location.Add(tile);
	this->changed.push_back(tile);
}

/** Every tile the trial has changed the look of, in map order. */
std::vector<TileIndex> IndustryTrial::TilesChanged() const
{
	std::vector<TileIndex> tiles = this->changed;
	std::ranges::sort(tiles);
	const auto repeats = std::ranges::unique(tiles);
	tiles.erase(repeats.begin(), repeats.end());
	return tiles;
}

IndustryFoundingScope::IndustryFoundingScope() :
	company(_current_company, _game_mode == GameMode::Editor ? OWNER_NONE : _current_company),
	generating(_generating_world, _generating_world || _game_mode == GameMode::Editor),
	unrestricted(_ignore_industry_restrictions, _ignore_industry_restrictions || _game_mode == GameMode::Editor)
{
}

/** The north tile of @p type on @p layout with its middle at @p pointed, or as near that as keeps the whole site on the map. */
TileIndex IndustryOriginAt(TileIndex pointed, IndustryType type, size_t layout)
{
	const Dimension size = IndustryLayoutSize(GetIndustrySpec(type)->layouts[layout]);
	const auto origin = [](uint middle, uint length, uint map_last) {
		const int first = static_cast<int>(middle) - static_cast<int>(length - 1) / 2;
		return static_cast<uint>(std::clamp(first, 1, static_cast<int>(map_last - length)));
	};
	return TileXY(origin(TileX(pointed), size.width, Map::MaxX()), origin(TileY(pointed), size.height, Map::MaxY()));
}

/** The name of @p type with the size of @p layout in front, or on its own for a type of one size. */
std::string IndustrySizedName(IndustryType type, size_t layout)
{
	std::string name = GetString(GetIndustrySpec(type)->name);
	if (!IsSizedIndustryType(type)) return name;
	const auto is_upper = [](char letter) { return letter >= 'A' && letter <= 'Z'; };
	/* An acronym keeps its capitals. */
	for (size_t at = 0; at + 1 < name.size(); at++) {
		const bool starts_word = at == 0 || name[at - 1] == ' ';
		if (starts_word && is_upper(name[at]) && !is_upper(name[at + 1])) name[at] += 'a' - 'A';
	}
	std::string sized = GetString(IndustrySizedNameString(type, layout), name);
	if (!sized.empty() && sized[0] >= 'a' && sized[0] <= 'z') sized[0] -= 'a' - 'A';
	return sized;
}

/** Whether a click that founds @p hover works, or why not, with nothing built. Its cost is what the click takes. */
CommandCost TestIndustryFounding(const IndustryHover &hover)
{
	const DoCommandFlags flags = CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildIndustry>()).Set(DoCommandFlag::QueryCost);
	CommandCost cost = Command<Commands::BuildIndustry>::Do(flags, hover.tile, hover.type, hover.layout, false, hover.seed);
	if (cost.Succeeded() && _game_mode != GameMode::Editor) CheckCompanyHasMoney(cost);
	return cost;
}

/** The tiles of @p ask that cannot take their part of @p layout. */
static std::vector<TileIndex> BlockedTiles(const IndustrySiteAsk &ask, const IndustryTileLayout &layout)
{
	std::vector<TileIndex> blocked;
	/* Clearing an object counts for its other tiles too, which must not last past this look. */
	std::vector<ClearedObjectArea> object_areas = _cleared_object_areas;
	for (const IndustryTileLayoutTile &part : layout) {
		const TileIndex tile = TileAddWrap(ask.tile, part.ti.x, part.ti.y);
		if (tile == INVALID_TILE) continue;
		if (CheckIndustryTileFree(tile, part, ask.type).Failed() || CheckIndustryTileSlope(tile, part, ask).Failed()) blocked.push_back(tile);
	}
	_cleared_object_areas = std::move(object_areas);
	return blocked;
}

/** The tiles on the map that @p layout builds on with its north tile at @p origin. */
static std::vector<TileIndex> FootprintTiles(TileIndex origin, const IndustryTileLayout &layout)
{
	std::vector<TileIndex> tiles;
	for (const IndustryTileLayoutTile &part : layout) {
		const TileIndex tile = TileAddWrap(origin, part.ti.x, part.ti.y);
		if (part.gfx != GFX_WATERTILE_SPECIALCHECK && tile != INVALID_TILE) tiles.push_back(tile);
	}
	return tiles;
}

/** Stands the industry of @p hover on the tiles that can take it as a trial and keeps what it draws. A refusal that names no tile goes on every one. */
DragGhostPlan PlanIndustryGhost(const IndustryHover &hover)
{
	DragGhostPlan plan;
	const IndustryFoundingScope founding;
	const worldgen::KeptIndustryRegionScope regions;
	const IndustrySpec *spec = GetIndustrySpec(hover.type);
	if (hover.layout >= spec->layouts.size()) return plan;
	const IndustryTileLayout &layout = spec->layouts[hover.layout];
	const IndustrySiteAsk ask{hover.tile, hover.type, hover.layout, static_cast<uint16_t>(GB(hover.seed, 0, 16)), _current_company};

	CommandCost cost = TestIndustryFounding(hover);
	const std::string name = IndustrySizedName(hover.type, hover.layout);
	std::vector<TileIndex> blocked;
	if (cost.Failed()) {
		blocked = BlockedTiles(ask, layout);
		plan.Refuse(cost.GetTile(), DescribeRefusal(cost));
		plan.label = name + '\n' + plan.label;
		for (const TileIndex tile : blocked) plan.marks.emplace_back(tile, GhostMark::Refused);
		if (cost.GetTile() == INVALID_TILE) {
			for (const TileIndex tile : FootprintTiles(hover.tile, layout)) plan.marks.emplace_back(tile, GhostMark::Refused);
		}
	} else {
		plan.label = _game_mode == GameMode::Editor ? name : GetString(STR_FUND_INDUSTRY_GHOST, name, cost.GetCost());
	}
	Town *town = ClosestTownFromTile(hover.tile, UINT_MAX);
	if (town == nullptr) return plan;

	/* The founding levels only a site whose every tile is free, so round a blocked one the land shows as it lies. */
	const std::optional<std::vector<LevelledCorner>> levelled = blocked.empty() ? PlanIndustryLevelling(hover.tile, hover.type, hover.layout) : std::nullopt;
	IndustryTrial trial(ask, town);
	if (levelled.has_value()) trial.Level(*levelled);
	for (const IndustryTileLayoutTile &part : layout) {
		const TileIndex tile = TileAddWrap(hover.tile, part.ti.x, part.ti.y);
		if (part.gfx == GFX_WATERTILE_SPECIALCHECK || tile == INVALID_TILE) continue;
		if (std::ranges::find(blocked, tile) == blocked.end()) trial.Lay(tile, part);
	}
	plan.area = trial.TilesChanged();
	plan.standing = true;
	plan.scene = ViewportCaptureTileScene(plan.area, plan.standing);
	return plan;
}
