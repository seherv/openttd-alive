/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_sites_console.cpp The hidden peeps_sites test command: lists and founds the sized industry types' sites (DESIGN.md Industry giants). */

#include "../stdafx.h"
#include "peep.h"
#include "peep_console.h"
#include "../company_func.h"
#include "../console_func.h"
#include "../core/backup_type.hpp"
#include "../core/random_func.hpp"
#include "../industry.h"
#include "../industry_map.h"
#include "../industry_sizes.h"
#include "../landscape.h"
#include "../map_func.h"
#include "../screenshot.h"
#include "../string_func.h"
#include "../strings_func.h"
#include "../town.h"
#include "../viewport_func.h"
#include "../worldgen/industry_regions.h"

#include "../table/strings.h"

#include <map>

#include "../safeguards.h"

static std::string_view RoleName(IndustryRole role)
{
	switch (role) {
		case IndustryRole::Unsized: return "unsized";
		case IndustryRole::Farm: return "farm";
		case IndustryRole::Maker: return "maker";
		case IndustryRole::Factory: return "factory";
	}
	NOT_REACHED();
}

/** The least distance between two giants of @p type, 0 with fewer than two. */
static uint GiantsApart(IndustryType type)
{
	std::vector<TileIndex> giants;
	for (const IndustryLocationCacheEntry &entry : Industry::industries[type]) {
		if (entry.selected_layout == INDUSTRY_SITE_GIANT + 1) giants.push_back(entry.tile);
	}
	uint least = 0;
	for (size_t a = 0; a < giants.size(); a++) {
		for (size_t b = a + 1; b < giants.size(); b++) {
			const uint distance = DistanceMax(giants[a], giants[b]);
			least = least == 0 ? distance : std::min(least, distance);
		}
	}
	return least;
}

/** One line per sized type, then the towns by how many tiny farms they have. */
static void PrintSizedTypes()
{
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		if (!IsSizedIndustryType(type)) continue;
		std::array<uint, INDUSTRY_SITES> standing{};
		uint share = 0;
		uint grown = 0;
		uint served = 0;
		for (const IndustryLocationCacheEntry &entry : Industry::industries[type]) {
			const Industry *i = Industry::Get(entry.id);
			const size_t site = IndustrySite(i);
			standing[site]++;
			share += IndustryShare(i);
			if (IndustryShare(i) > IndustryFoundingShare(type, site) * 21 / 20) grown++;
			if (PeepWorkedOfLimit(i, i->month_worked) > 0) served++;
		}
		IConsolePrint(CC_INFO, "site,{},{},{},shares {}/{}/{},standing {}/{}/{},share {},grown {},working {},giants apart {}", type, GetString(GetIndustrySpec(type)->name), RoleName(IndustryRoleOf(type)),
				IndustryFoundingShare(type, 0), IndustryFoundingShare(type, 1), IndustryFoundingShare(type, 2), standing[0], standing[1], standing[2], share, grown, served, GiantsApart(type));
	}
	std::map<TownID, uint> farms;
	for (const Industry *i : Industry::Iterate()) {
		if (IsTownFarm(i)) farms[i->town->index]++;
	}
	std::map<uint, uint> towns;
	for (const Town *t : Town::Iterate()) towns[farms.contains(t->index) ? farms[t->index] : 0]++;
	for (const auto &[count, number] : towns) IConsolePrint(CC_INFO, "site,towns with {} tiny farms,{}", count, number);
}

/** Founds an industry of @p type on its @p site, finished, on land of its region. Null if no draw finds room. */
Industry *FoundSite(IndustryType type, size_t site)
{
	static constexpr uint DRAWS = 10000;
	/* Without a scope every draw and check rebuilds the region map. */
	const worldgen::IndustryRegionScope regions;
	const uint32_t seed = Random();
	const AutoRestoreBackup current(_current_company, OWNER_NONE);
	Industry *industry = nullptr;
	std::map<StringID, std::pair<uint, CommandCost>> refusals;
	for (uint draw = 0; draw < DRAWS; draw++) {
		const TileIndex tile = worldgen::DrawIndustryRegionTile(type);
		if (tile == INVALID_TILE) break;
		const CommandCost built = BuildMapGenerationIndustry(tile, type, site, seed, GB(seed, 0, 16), DoCommandFlag::Execute, &industry);
		if (built.Succeeded() && industry != nullptr) break;
		refusals.try_emplace(built.GetErrorMessage(), 0, built).first->second.first++;
	}
	if (industry == nullptr) {
		IConsolePrint(CC_ERROR, "site,none,type {},site {}", type, site);
		for (const auto &[reason, refusal] : refusals) IConsolePrint(CC_ERROR, "site,refused,{},{}", refusal.first, reason == INVALID_STRING_ID ? "no reason" : ErrorText(refusal.second));
		return nullptr;
	}
	for (const TileIndex part : industry->location) {
		if (industry->TileBelongsToIndustry(part)) SetIndustryCompleted(part);
	}
	IConsolePrint(CC_INFO, "site,founded,{},type {},site {},at {}_{},{}x{}", industry->index, type, site,
			TileX(industry->location.tile), TileY(industry->location.tile), industry->location.w, industry->location.h);
	return industry;
}

/** Writes a picture of @p industry and a tile around it to site_<type>_<site>.png. */
static void ShootSite(const Industry *industry)
{
	static constexpr int MARGIN = TILE_SIZE;
	static constexpr int TALLEST = 100 * ZOOM_BASE;
	const int x = TileX(industry->location.tile) * TILE_SIZE - MARGIN;
	const int y = TileY(industry->location.tile) * TILE_SIZE - MARGIN;
	const int x_end = x + industry->location.w * TILE_SIZE + 2 * MARGIN;
	const int y_end = y + industry->location.h * TILE_SIZE + 2 * MARGIN;
	const int height = TileHeight(industry->location.tile) * TILE_HEIGHT;
	const int left = RemapCoords(x_end, y, height).x;
	const int right = RemapCoords(x, y_end, height).x;
	const int top = RemapCoords(x, y, height).y - TALLEST;
	const int bottom = RemapCoords(x_end, y_end, height).y;
	const std::string name = fmt::format("site_{}_{}", industry->type, industry->selected_layout - 1);
	MakeAreaScreenshot(name, std::min(left, right), top, std::abs(right - left), bottom - top, ZoomLevel::Normal, [](bool written, std::string_view path) {
		IConsolePrint(written ? CC_INFO : CC_ERROR, "site,shot,{},{}", written ? "written" : "failed", path);
	});
}

static bool ConPeepsSites(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "List, found or photograph the sites of the industry types that come in three sizes. Usage: 'peeps_sites' (a line per type) | "
				"'peeps_sites found <type> <site 0-2> [share in 256ths]' (founds one and scrolls to it) | "
				"'peeps_sites shoot' (founds every site of every type and writes a picture of each) | "
				"'peeps_sites check' (the invariants over the map) | 'peeps_sites room' (how many sites have room for their next size) | "
				"'peeps_sites grow' (grows every site as far as it has room) | 'peeps_sites cases [name]' (a scene per row of the blueprint) | "
				"'peeps_sites ghost [spots] [type]' (plans the funding ghost on that many spots per type and size, 300 if not given, as a company and as the editor, and founds some to compare)");
		return true;
	}
	if (argv.size() == 1) {
		PrintSizedTypes();
		return true;
	}
	if (argv[1] == "shoot" && argv.size() == 2) {
		for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
			for (size_t site = 0; IsSizedIndustryType(type) && site < INDUSTRY_SITES; site++) {
				const Industry *industry = FoundSite(type, site);
				if (industry != nullptr) ShootSite(industry);
			}
		}
		return true;
	}
	if (argv[1] == "check" && argv.size() == 2) {
		RunSitesCheck();
		return true;
	}
	if ((argv[1] == "room" || argv[1] == "grow") && argv.size() == 2) {
		RunSitesRoom(argv[1] == "grow");
		return true;
	}
	if (argv[1] == "cases" && argv.size() <= 3) {
		RunSitesCases(argv.size() == 3 ? argv[2] : std::string_view{});
		return true;
	}
	if (argv[1] == "ghost" && argv.size() <= 4) {
		static constexpr uint SPOTS = 300;
		const std::optional<uint> only = argv.size() == 4 ? ParseArg<uint>(argv[3]) : std::nullopt;
		RunSitesGhost(argv.size() >= 3 ? ParseArg<uint>(argv[2]).value_or(SPOTS) : SPOTS, only.has_value() ? std::optional<IndustryType>(static_cast<IndustryType>(*only)) : std::nullopt);
		return true;
	}
	if (argv[1] != "found" || argv.size() < 4 || argv.size() > 5) return false;
	const std::optional<uint> type = ParseArg<uint>(argv[2]);
	const std::optional<uint> site = ParseArg<uint>(argv[3]);
	if (!type.has_value() || *type >= NUM_INDUSTRYTYPES || !site.has_value() || *site >= GetIndustrySpec(*type)->layouts.size()) return false;
	const std::optional<uint> share = argv.size() == 5 ? ParseArg<uint>(argv[4]) : std::nullopt;
	if (argv.size() == 5 && !share.has_value()) return false;
	Industry *industry = FoundSite(*type, *site);
	if (industry == nullptr) return true;
	if (share.has_value()) SetSiteShare(industry, *share);
	ScrollMainWindowToTile(industry->location.GetCenterTile(), true);
	return true;
}

void RegisterPeepSitesCommands()
{
	IConsole::CmdRegister("peeps_sites", ConPeepsSites, ConHookPeepsTest);
}
