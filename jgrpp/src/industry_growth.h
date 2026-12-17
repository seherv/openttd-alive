/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file industry_growth.h Industries that grow: their output while they are served well, then their site (DESIGN.md Industry giants). */

#ifndef INDUSTRY_GROWTH_H
#define INDUSTRY_GROWTH_H

#include "tile_type.h"

#include <cstddef>
#include <vector>

struct Industry;

void PlantIndustrySite(Industry *i, TileIndex tile, size_t site, bool finished);
bool GrowServedIndustry(Industry *i);
std::vector<TileIndex> IndustryGrowthPlaces(const Industry *i, size_t site);
bool HasGrowthRoom(const Industry *i);
bool GrowIndustrySite(Industry *i);

#endif /* INDUSTRY_GROWTH_H */
