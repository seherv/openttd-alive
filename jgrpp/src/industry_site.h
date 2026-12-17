/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file industry_site.h What founding an industry does to its land and looks, which its ghost shows before the click (docs/ui/fund-window.md). */

#ifndef INDUSTRY_SITE_H
#define INDUSTRY_SITE_H

#include "command_type.h"
#include "company_type.h"
#include "core/geometry_type.hpp"
#include "industry_type.h"
#include "industrytype.h"
#include "newgrf_industries.h"
#include "terraform_cmd.h"
#include "tile_type.h"
#include "tilearea_type.h"

#include <optional>
#include <vector>

struct Industry;
struct Town;

/** A site as one build of an industry asks for it. */
struct IndustrySiteAsk {
	TileIndex tile = INVALID_TILE; ///< Its north tile.
	IndustryType type = IT_INVALID;
	size_t layout = 0;
	uint16_t random_bits = 0; ///< The industry's random bits, which its looks and its set's checks read.
	Owner founder = OWNER_NONE;
	IndustryAvailabilityCallType call = IndustryAvailabilityCallType::UserCreation;
};

CommandCost CheckIndustryTileFree(TileIndex tile, const IndustryTileLayoutTile &part, IndustryType type);
CommandCost CheckIndustryTileSlope(TileIndex tile, const IndustryTileLayoutTile &part, const IndustrySiteAsk &ask);
std::optional<std::vector<LevelledCorner>> PlanIndustryLevelling(TileIndex tile, IndustryType type, size_t layout);
Dimension IndustryLayoutSize(const IndustryTileLayout &layout);
std::optional<uint8_t> IndustryStartRate(IndustryType type, size_t layout, size_t slot);
std::optional<OrthogonalTileArea> IndustryLayoutArea(TileIndex tile, const IndustryTileLayout &layout);
void SetIndustryLook(Industry *i, const IndustrySiteAsk &ask, Town *t);
void DecideIndustryColour(Industry *i);

#endif /* INDUSTRY_SITE_H */
