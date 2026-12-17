/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file industry_ghost.h The industry a click of the funding tool builds, shown before the click (docs/ui/fund-window.md). */

#ifndef INDUSTRY_GHOST_H
#define INDUSTRY_GHOST_H

#include "command_type.h"
#include "core/backup_type.hpp"
#include "industry_type.h"
#include "company_type.h"
#include "tile_type.h"

#include <string>

/** The funding tool held over a spot, with all a click there posts. */
struct IndustryHover {
	TileIndex tile = INVALID_TILE; ///< The site's north tile.
	IndustryType type = IT_INVALID;
	uint32_t layout = 0;
	uint32_t seed = 0;

	bool operator==(const IndustryHover &) const = default;
};

/** Who founds an industry by hand: the current company, or in the editor nobody, free of the rules of play. */
class IndustryFoundingScope {
public:
	IndustryFoundingScope();

private:
	AutoRestoreBackup<CompanyID> company;
	AutoRestoreBackup<bool> generating;
	AutoRestoreBackup<bool> unrestricted;
};

TileIndex IndustryOriginAt(TileIndex pointed, IndustryType type, size_t layout);
std::string IndustrySizedName(IndustryType type, size_t layout);
CommandCost TestIndustryFounding(const IndustryHover &hover);

#endif /* INDUSTRY_GHOST_H */
