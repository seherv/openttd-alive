/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file industry_trial.h An industry laid on the map as a trial and put back (docs/ui/fund-window.md). */

#ifndef INDUSTRY_TRIAL_H
#define INDUSTRY_TRIAL_H

#include "industry.h"
#include "industry_map.h"
#include "industry_site.h"
#include "tile_trial.h"

#include <span>
#include <vector>

/**
 * A finished industry that stands on the map until the trial ends, so its drawers can show it. It is in no pool, and its tiles carry an index past the
 * pool's last, so a drawer reads it through #GetDrawnIndustry.
 */
class IndustryTrial : public TileTrial {
public:
	IndustryTrial(const IndustrySiteAsk &ask, Town *t);
	~IndustryTrial();

	/** The open trial, or nullptr. */
	static IndustryTrial *Open();

	void Level(std::span<const LevelledCorner> corners);
	void Lay(TileIndex tile, const IndustryTileLayoutTile &part);
	std::vector<TileIndex> TilesChanged() const;

	Industry industry;

private:
	std::vector<TileIndex> changed; ///< Each tile that looks different, in no order and some twice.
};

/** The industry on @p tile for a drawer, the open trial's among them. */
inline Industry *GetDrawnIndustry(TileIndex tile)
{
	IndustryTrial *trial = IndustryTrial::Open();
	const IndustryID index = GetIndustryIndex(tile);
	return trial != nullptr && trial->industry.index == index ? &trial->industry : Industry::Get(index);
}

#endif /* INDUSTRY_TRIAL_H */
