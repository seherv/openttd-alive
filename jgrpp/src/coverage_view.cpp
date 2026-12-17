/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file coverage_view.cpp The coverage view, drawn on this client alone and never read by game state. */

#include "stdafx.h"
#include "coverage_view.h"
#include "company_base.h"
#include "company_func.h"
#include "industry.h"
#include "openttd.h"
#include "settings_type.h"
#include "station_base.h"
#include "station_map.h"
#include "town_map.h"
#include "viewport_func.h"
#include "window_func.h"
#include "peeps/peep.h"
#include "peeps/peep_walk.h"

#include <array>
#include <vector>

#include "safeguards.h"

static bool _coverage_pinned = false;
static std::array<uint, to_underlying(CoverageTool::End)> _coverage_tools_held{};

/** Tiles in the industry reach and in the catchment square of one of the company's freight stops, rebuilt before a draw when a catchment changed. */
static std::vector<bool> _coverage_reach;
static std::vector<bool> _coverage_squares;
static CompanyID _coverage_squares_company = CompanyID::Invalid();
static bool _coverage_squares_stale = true;

/** Whether @p tool is held with the pickers' coverage highlight on, which governs all a stop tool adds to the view. */
static bool IsToolShowing(CoverageTool tool)
{
	return _coverage_tools_held[to_underlying(tool)] > 0 && _settings_client.gui.station_show_coverage;
}

static bool IsAnyToolHeld()
{
	return std::ranges::any_of(_coverage_tools_held, [](uint held) { return held > 0; });
}

/** Whether there is a company whose stops the view can show. */
bool CanShowCoverageView()
{
	return _game_mode == GameMode::Normal && Company::IsValidID(_local_company);
}

bool IsCoverageViewPinned()
{
	return _coverage_pinned && CanShowCoverageView();
}

bool IsCoverageViewShown()
{
	if (!CanShowCoverageView()) return false;
	return _coverage_pinned || (_settings_client.gui.station_show_coverage && IsAnyToolHeld());
}

static void RedrawCoverageView()
{
	MarkWholeNonMapViewportsDirty();
	SetWindowClassesDirty(WindowClass::TownView);
}

/** Counts a hold on @p tool taken or dropped, so a picker's hold and the test console's stay apart. */
void HoldCoverageTool(CoverageTool tool, bool held)
{
	uint &count = _coverage_tools_held[to_underlying(tool)];
	if (!held && count == 0) return;
	if (held) {
		count++;
	} else {
		count--;
	}
	RedrawCoverageView();
}

void CoverageToolHold::Take(CoverageTool tool)
{
	this->Release();
	this->tool = tool;
	HoldCoverageTool(tool, true);
}

void CoverageToolHold::Release()
{
	if (!this->tool.has_value()) return;
	HoldCoverageTool(*this->tool, false);
	this->tool.reset();
}

/** Sets the stop pickers' coverage highlight, which shows or hides what a held stop tool adds to the view. A K pin stays. */
void SetStationShowCoverage(bool show)
{
	if (_settings_client.gui.station_show_coverage == show) return;
	_settings_client.gui.station_show_coverage = show;
	if (CanShowCoverageView() && IsAnyToolHeld()) RedrawCoverageView();
}

void ToggleCoverageViewPin()
{
	if (!CanShowCoverageView()) return;
	_coverage_pinned = !_coverage_pinned;
	RedrawCoverageView();
}

/** Tells the view that a station's catchment square or owner, and so an industry's nearby stations, changed. */
void NoteCoverageViewCatchmentChange()
{
	_coverage_squares_stale = true;
	if (IsCoverageViewShown()) MarkWholeNonMapViewportsDirty();
}

static bool IsFreightStop(const Station *st)
{
	return st->owner == _local_company && HasFreightPart(st);
}

static void RebuildCoverageSquares()
{
	_coverage_reach.assign(Map::Size(), false);
	_coverage_squares.assign(Map::Size(), false);
	for (const Station *st : Station::Iterate()) {
		if (!IsFreightStop(st) || st->catchment_tiles.tile == INVALID_TILE) continue;
		ForEachStationReachTile(st, [](TileIndex tile) { _coverage_reach[tile.base()] = true; });
		BitmapTileIterator it(st->catchment_tiles);
		for (TileIndex tile = it; tile != INVALID_TILE; tile = ++it) _coverage_squares[tile.base()] = true;
	}
	_coverage_squares_company = _local_company;
	_coverage_squares_stale = false;
}

static void UpdateCoverageSquares()
{
	const bool fits = _coverage_squares.size() == Map::Size() && _coverage_squares_company == _local_company;
	if (_coverage_squares_stale || !fits) RebuildCoverageSquares();
}

static bool IsInFreightReach(TileIndex tile)
{
	UpdateCoverageSquares();
	return _coverage_reach[tile.base()];
}

static bool IsSquareToolShowing()
{
	return IsToolShowing(CoverageTool::Truck) || IsToolShowing(CoverageTool::Station);
}

/** Whether the view draws the freight stops' houses and mail squares, one dashed outline round them all, and @p tile lies in one. */
bool IsInCoverageMailSquare(TileIndex tile)
{
	if (!IsCoverageViewShown() || !IsSquareToolShowing() || IsTileType(tile, TileType::Void)) return false;
	UpdateCoverageSquares();
	return _coverage_squares[tile.base()];
}

/** Whether one of the company's walk zones reaches the place on @p tile. */
static bool IsInWalkZone(TileIndex tile)
{
	static std::vector<const Station *> reaching;
	WalkStationsReaching(tile, reaching);
	return std::ranges::any_of(reaching, [](const Station *st) { return st->owner == _local_company; });
}

/** Whether @p ind takes or makes any cargo but its crew. */
static bool MovesFreight(const Industry *ind)
{
	const CargoType peep_cargo = PeepCargo();
	const auto is_freight = [peep_cargo](const auto &slot) { return IsValidCargoType(slot.cargo) && slot.cargo != peep_cargo; };
	return std::ranges::any_of(ind->Produced(), is_freight) || std::ranges::any_of(ind->Accepted(), is_freight);
}

static CoverageTint IndustryTint(TileIndex tile)
{
	const Industry *ind = Industry::GetByTile(tile);
	if (ind->neutral_station != nullptr) return CoverageTint::Served;

	/* A store stands on a town road among houses, so its customers walk to it. */
	const bool people = IsPeepStoreType(ind->type) || IsInWalkZone(tile);
	const bool goods = !MovesFreight(ind) || std::ranges::any_of(ind->stations_near, IsFreightStop);
	if (people && goods) return CoverageTint::Served;
	if (people) return CoverageTint::NoGoods;
	return goods ? CoverageTint::NoPeople : CoverageTint::Unserved;
}

/** The tint of @p tile, CoverageTint::None while the view is off. */
CoverageTint GetCoverageViewTint(TileIndex tile)
{
	if (!IsCoverageViewShown()) return CoverageTint::None;

	switch (GetTileType(tile)) {
		case TileType::House:
			/* Nobody lives in a backyard, so it tints as the open land it is to walkers. */
			if (IsPeepBackyardHouse(GetHouseType(tile))) break;
			return IsInWalkZone(tile) ? CoverageTint::Served : CoverageTint::Unserved;

		case TileType::Industry:
			return IndustryTint(tile);

		case TileType::Station:
			if (GetTileOwner(tile) == _local_company && Station::IsValidID(GetStationIndex(tile))) return CoverageTint::Stop;
			break;

		case TileType::Void:
			/* A catchment square runs onto the map's border. */
			return CoverageTint::None;

		default:
			break;
	}

	const bool draws_zones = IsToolShowing(CoverageTool::Bus) || IsToolShowing(CoverageTool::Station);
	if (draws_zones && IsInWalkZone(tile)) return CoverageTint::Zone;
	if (IsSquareToolShowing() && IsInFreightReach(tile)) return CoverageTint::Reach;
	return CoverageTint::None;
}

/**
 * Whether @p neighbour shows @p tint, the outlined tint of @p tile beside it, so one outline goes around both. Another
 * tile of the same industry shares it without a lookup, and a tile of a type the tint never takes never shares it.
 */
bool IsCoverageTintShared(TileIndex tile, CoverageTint tint, TileIndex neighbour)
{
	const TileType type = GetTileType(neighbour);
	const bool same_type = type == GetTileType(tile);
	if (same_type && type == TileType::Industry && GetIndustryIndex(tile) == GetIndustryIndex(neighbour)) return true;
	/* Only Unserved spans two tile types, a house and an industry. */
	const bool can_share = same_type || (tint == CoverageTint::Unserved && (type == TileType::House || type == TileType::Industry));
	return can_share && GetCoverageViewTint(neighbour) == tint;
}
