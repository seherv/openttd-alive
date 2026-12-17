/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file industry_sizes.h The three site sizes of a sized industry type and how much each works (DESIGN.md Industry giants). */

#ifndef INDUSTRY_SIZES_H
#define INDUSTRY_SIZES_H

#include "core/enum_type.hpp"
#include "economy_type.h"
#include "industry_type.h"
#include "strings_type.h"

#include <array>
#include <optional>
#include <vector>

struct Industry;

/** How a type's share shows: in its fields and rates, in its rates, or in what it can work of its inputs. */
enum class IndustryRole : uint8_t {
	Unsized, ///< No `peeps/site_sizes` badge, so its layouts are only looks.
	Farm,
	Maker,
	Factory,
};

/** An industry's share at its type's table figures. */
static constexpr uint INDUSTRY_SHARE_ONE = 256;
/** Sites of a sized type: its first layout is the small one (a farm's tiny one), its last the giant. */
static constexpr size_t INDUSTRY_SITES = 3;
static constexpr size_t INDUSTRY_SITE_GIANT = INDUSTRY_SITES - 1;

/** In place of a layout's index, leaves the choice to the game: a sized type's site in play, else any layout that fits. */
static constexpr uint32_t ANY_INDUSTRY_LAYOUT = UINT32_MAX;

/** How many industries of a type map generation wants on each site. */
using IndustrySiteCounts = std::array<uint, INDUSTRY_SITES>;

void BuildIndustrySizes();
IndustryRole IndustryRoleOf(IndustryType type);
bool IsSizedIndustryType(IndustryType type);
uint IndustryFoundingShare(IndustryType type, size_t site);
uint IndustryGrowthShare(IndustryType type, size_t site);
uint IndustryTopShare(IndustryType type);
uint8_t IndustryFoundingRate(IndustryType type, size_t site, size_t slot);
std::optional<size_t> IndustrySiteInPlay(IndustryType type);
std::vector<size_t> IndustryLayoutsOffered(IndustryType type);
Money IndustryFundingCost(IndustryType type, std::optional<size_t> site = std::nullopt);
StringID IndustrySizeString(IndustryType type, size_t layout);
StringID IndustrySizedNameString(IndustryType type, size_t layout);
IndustrySiteCounts PlanBigIndustries(IndustryType type, uint wanted);
uint IndustriesToFill(IndustryType type, uint share);
uint IndustryShare(const Industry *i);
size_t IndustrySite(const Industry *i);
bool IsTownFarmSite(IndustryType type, size_t site);
bool IsTownFarm(const Industry *i);

#endif /* INDUSTRY_SIZES_H */
