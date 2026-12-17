/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file coverage_view.h The coverage view: every building on the map tinted by what the local company's stops reach (REDESIGN.md Coverage view). */

#ifndef COVERAGE_VIEW_H
#define COVERAGE_VIEW_H

#include "tile_type.h"

#include <optional>

/** A tile's tint in the coverage view. */
enum class CoverageTint : uint8_t {
	None,     ///< Not part of the view.
	Served,   ///< A house a walk zone reaches, or a store or industry with every stop it needs.
	Unserved, ///< A house no walk zone reaches, or an industry with neither stop.
	NoGoods,  ///< A store or industry no freight stop reaches.
	NoPeople, ///< An industry no walk zone reaches.
	Stop,     ///< A tile of one of the company's stations.
	Zone,     ///< Ground in a walk zone.
	Reach,    ///< Ground in a freight stop's industry reach.
};

/** Whether @p tint draws one outline around its shape, where ground reach draws a wash and a served building nothing. */
inline bool IsCoverageTintOutlined(CoverageTint tint)
{
	return tint == CoverageTint::Unserved || tint == CoverageTint::NoGoods || tint == CoverageTint::NoPeople || tint == CoverageTint::Stop;
}

/** The stop tools that show the view while held, each drawing its own reach on the ground. */
enum class CoverageTool : uint8_t {
	Bus,     ///< Bus and tram stops: walk zones.
	Truck,   ///< Truck stops: industry reaches, and their houses and mail squares in one dashed outline.
	Station, ///< Rail stations, docks and airports: both.
	End,
};

/** A stop picker's hold on the view. It lets go once, though a picker's Close() runs again from the tool it resets. */
class CoverageToolHold {
	std::optional<CoverageTool> tool;

public:
	void Take(CoverageTool tool);
	void Release();
};

void HoldCoverageTool(CoverageTool tool, bool held);
void ToggleCoverageViewPin();
bool CanShowCoverageView();
bool IsCoverageViewPinned();
bool IsCoverageViewShown();
void NoteCoverageViewCatchmentChange();
void SetStationShowCoverage(bool show);
CoverageTint GetCoverageViewTint(TileIndex tile);
bool IsInCoverageMailSquare(TileIndex tile);
bool IsCoverageTintShared(TileIndex tile, CoverageTint tint, TileIndex neighbour);

#endif /* COVERAGE_VIEW_H */
