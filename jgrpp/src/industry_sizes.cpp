/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file industry_sizes.cpp The three site sizes of a sized industry type and how much each works (DESIGN.md Industry giants). */

#include "stdafx.h"
#include "industry_sizes.h"
#include "cargo_type.h"
#include "cargotype.h"
#include "core/math_func.hpp"
#include "industry.h"
#include "industry_fields.h"
#include "map_func.h"
#include "newgrf_badge.h"
#include "newgrf_badge_type.h"

#include "table/strings.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "safeguards.h"

using SiteShares = std::array<uint, INDUSTRY_SITES>;

/** Founding shares in #INDUSTRY_SHARE_ONE parts, smallest site first. */
static constexpr SiteShares FARM_SHARES = {32, 128, 427};
static constexpr SiteShares MAKER_SHARES = {154, 384, 1024};
static constexpr uint FACTORY_SMALL_SHARE = 128;

/** What a factory type's giant works, by the first cargo it makes. */
struct FactoryGiant {
	CargoLabel makes;
	uint share;
};
static constexpr std::array FACTORY_GIANTS = {
	FactoryGiant{CargoLabel{"STEL"}, 845},
	FactoryGiant{CargoLabel{"PLAS"}, 1024},
	FactoryGiant{CargoLabel{"PETR"}, 1280},
	FactoryGiant{CargoLabel{"GOOD"}, 1280},
	FactoryGiant{CargoLabel{"FURN"}, 1280},
	FactoryGiant{CargoLabel{"DAIR"}, 1536},
	FactoryGiant{CargoLabel{"MEAT"}, 1536},
};
static constexpr uint FACTORY_GIANT_SHARE = 1280;

/** Map tiles to each giant of a type. */
static constexpr uint GIANT_MAP_TILES = 1 << 19;
/** A type map generation wants fewer of gets no giant. */
static constexpr uint GIANTS_LEAST_WANTED = 10;

static std::array<IndustryRole, NUM_INDUSTRYTYPES> _industry_roles{};
static std::array<SiteShares, NUM_INDUSTRYTYPES> _industry_shares{};

static bool HasSiteSizes(const IndustrySpec *spec)
{
	return std::ranges::any_of(spec->badges, [](BadgeID index) {
		const Badge *badge = GetBadge(index);
		return badge != nullptr && badge->label == "peeps/site_sizes";
	});
}

static IndustryRole ReadRole(IndustryType type)
{
	const IndustrySpec *spec = GetIndustrySpec(type);
	if (spec->layouts.size() != INDUSTRY_SITES || !HasSiteSizes(spec)) return IndustryRole::Unsized;
	if (IsFieldFarmType(type)) return IndustryRole::Farm;
	const bool makes = std::ranges::any_of(spec->production_rate, [](uint8_t rate) { return rate != 0; });
	return makes ? IndustryRole::Maker : IndustryRole::Factory;
}

static SiteShares FactoryShares(const IndustrySpec *spec)
{
	const CargoType made = spec->produced_cargo[0];
	const CargoLabel label = IsValidCargoType(made) ? CargoSpec::Get(made)->label : CT_INVALID;
	const auto giant = std::ranges::find(FACTORY_GIANTS, label, &FactoryGiant::makes);
	return {FACTORY_SMALL_SHARE, INDUSTRY_SHARE_ONE, giant != FACTORY_GIANTS.end() ? giant->share : FACTORY_GIANT_SHARE};
}

/** Reads each type's role and founding shares once its set's badges and cargos are known. */
void BuildIndustrySizes()
{
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		const IndustryRole role = ReadRole(type);
		_industry_roles[type] = role;
		switch (role) {
			case IndustryRole::Unsized: _industry_shares[type].fill(INDUSTRY_SHARE_ONE); break;
			case IndustryRole::Farm: _industry_shares[type] = FARM_SHARES; break;
			case IndustryRole::Maker: _industry_shares[type] = MAKER_SHARES; break;
			case IndustryRole::Factory: _industry_shares[type] = FactoryShares(GetIndustrySpec(type)); break;
		}
	}
}

IndustryRole IndustryRoleOf(IndustryType type)
{
	return _industry_roles[type];
}

bool IsSizedIndustryType(IndustryType type)
{
	return IndustryRoleOf(type) != IndustryRole::Unsized;
}

uint IndustryFoundingShare(IndustryType type, size_t site)
{
	return _industry_shares[type][std::min(site, INDUSTRY_SITE_GIANT)];
}

/** The share past which an industry on @p site has outgrown it: halfway to the next site's by ratio, so the site drawn is the one closest to its output. */
uint IndustryGrowthShare(IndustryType type, size_t site)
{
	assert(site < INDUSTRY_SITE_GIANT);
	return IntSqrt(IndustryFoundingShare(type, site) * IndustryFoundingShare(type, site + 1));
}

uint IndustryTopShare(IndustryType type)
{
	return IndustryFoundingShare(type, INDUSTRY_SITE_GIANT) * 3 / 2;
}

/** The site an industry of @p type takes in play when no player picks one, or nullopt for an unsized type, which takes any. */
std::optional<size_t> IndustrySiteInPlay(IndustryType type)
{
	switch (IndustryRoleOf(type)) {
		case IndustryRole::Unsized: return std::nullopt;
		case IndustryRole::Farm: return 1;
		default: return 0;
	}
}

/** The layouts a founder can pick for @p type: every size or shape, but a town's tiny farm only in the editor. */
std::vector<size_t> IndustryLayoutsOffered(IndustryType type)
{
	std::vector<size_t> offered;
	for (size_t layout = 0; layout < GetIndustrySpec(type)->layouts.size(); layout++) {
		if (_game_mode == GameMode::Editor || !IsTownFarmSite(type, layout)) offered.push_back(layout);
	}
	return offered;
}

/** What funding an industry of @p type on @p site costs: the type's price for the output of its table figures, in proportion to the site's. With no @p site, that of the site it takes in play. */
Money IndustryFundingCost(IndustryType type, std::optional<size_t> site)
{
	const size_t site_built = site.value_or(IndustrySiteInPlay(type).value_or(0));
	return GetIndustrySpec(type)->GetConstructionCost() * IndustryFoundingShare(type, site_built) / INDUSTRY_SHARE_ONE;
}

/** The strings for the size of @p layout of a sized @p type: a farm's are tiny, small and big, any other's small, middle and giant. */
static size_t IndustrySizeRow(IndustryType type, size_t layout)
{
	return (IndustryRoleOf(type) == IndustryRole::Farm ? 0 : INDUSTRY_SITES) + std::min(layout, INDUSTRY_SITE_GIANT);
}

/** What the size of @p layout of a sized @p type is called. */
StringID IndustrySizeString(IndustryType type, size_t layout)
{
	static constexpr std::array<StringID, 2 * INDUSTRY_SITES> NAMES = {
		STR_INDUSTRY_SIZE_TINY, STR_INDUSTRY_SIZE_SMALL, STR_INDUSTRY_SIZE_BIG, STR_INDUSTRY_SIZE_SMALL, STR_INDUSTRY_SIZE_MIDDLE, STR_INDUSTRY_SIZE_GIANT,
	};
	return NAMES[IndustrySizeRow(type, layout)];
}

/** #IndustrySizeString with the type's name beside it. */
StringID IndustrySizedNameString(IndustryType type, size_t layout)
{
	static constexpr std::array<StringID, 2 * INDUSTRY_SITES> NAMES = {
		STR_INDUSTRY_SIZED_TINY, STR_INDUSTRY_SIZED_SMALL, STR_INDUSTRY_SIZED_BIG, STR_INDUSTRY_SIZED_SMALL, STR_INDUSTRY_SIZED_MIDDLE, STR_INDUSTRY_SIZED_GIANT,
	};
	return NAMES[IndustrySizeRow(type, layout)];
}

/** @p dividend over @p divisor, to the nearest whole. */
static constexpr uint DivideRound(uint dividend, uint divisor)
{
	return (dividend + divisor / 2) / divisor;
}

/** The rate slot @p slot of an industry of @p type founded on @p site starts at, at least 1 when the type makes the cargo. */
uint8_t IndustryFoundingRate(IndustryType type, size_t site, size_t slot)
{
	const uint table = GetIndustrySpec(type)->production_rate[slot];
	if (table == 0) return 0;
	return ClampTo<uint8_t>(std::max(1U, DivideRound(table * IndustryFoundingShare(type, site), INDUSTRY_SHARE_ONE)));
}

/**
 * The industries of @p type bigger than the small one that map generation asks for when it wants the output of @p wanted at the table figures
 * (DESIGN.md Industry giants). Giants never hold over two thirds of it, and #IndustriesToFill makes up the rest.
 */
IndustrySiteCounts PlanBigIndustries(IndustryType type, uint wanted)
{
	const IndustryRole role = IndustryRoleOf(type);
	if (role == IndustryRole::Unsized) return {};
	if (role == IndustryRole::Farm) return {0, 0, DivideRound(wanted, 5)};
	uint giants = wanted < GIANTS_LEAST_WANTED ? 0 : DivideRound(Map::Size(), GIANT_MAP_TILES);
	const uint giant_share = IndustryFoundingShare(type, INDUSTRY_SITE_GIANT);
	while (3 * giants * giant_share > 2 * wanted * INDUSTRY_SHARE_ONE) giants--;
	return {0, DivideRound(wanted, role == IndustryRole::Maker ? 8 : 5), giants};
}

/** How many industries of @p type founded as in play make up @p share. */
uint IndustriesToFill(IndustryType type, uint share)
{
	return DivideRound(share, IndustryFoundingShare(type, IndustrySiteInPlay(type).value_or(0)));
}

/** How much @p i works against its type's table figures now, in #INDUSTRY_SHARE_ONE parts: its rates over the table's, or a factory's own share. */
uint IndustryShare(const Industry *i)
{
	switch (IndustryRoleOf(i->type)) {
		case IndustryRole::Unsized: return INDUSTRY_SHARE_ONE;
		case IndustryRole::Factory: return i->work_share;
		default: break;
	}
	const uint table = SumTableRates(i);
	return table == 0 ? INDUSTRY_SHARE_ONE : DivideRound(SumProductRates(i) * INDUSTRY_SHARE_ONE, table);
}

/** The site @p i stands on, 0 for the smallest. */
size_t IndustrySite(const Industry *i)
{
	return i->selected_layout == 0 ? 0 : i->selected_layout - 1U;
}

/** Whether @p site of @p type is a town's tiny farm's. */
bool IsTownFarmSite(IndustryType type, size_t site)
{
	return IndustryRoleOf(type) == IndustryRole::Farm && site == 0;
}

/** Whether @p i is a town's tiny farm, which never fades or closes and keeps its fields from its town. */
bool IsTownFarm(const Industry *i)
{
	return IsTownFarmSite(i->type, IndustrySite(i));
}
