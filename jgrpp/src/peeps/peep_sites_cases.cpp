/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_sites_cases.cpp The scenes of `peeps_sites cases`, one per growth and work limit row of the industry giants blueprint, and the checks of its
 * invariants over the whole map (DESIGN.md Industry giants).
 */

#include "../stdafx.h"
#include "peep.h"
#include "peep_cases.h"
#include "peep_console.h"
#include "peep_internal.h"
#include "../cheat_type.h"
#include "../command_func.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../console_func.h"
#include "../core/backup_type.hpp"
#include "../fields_map.h"
#include "../industry.h"
#include "../industry_fields.h"
#include "../industry_growth.h"
#include "../industry_map.h"
#include "../industry_sizes.h"
#include "../landscape.h"
#include "../landscape_cmd.h"
#include "../map_func.h"
#include "../rail_cmd.h"
#include "../station_base.h"
#include "../strings_func.h"
#include "../tile_map.h"

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "../safeguards.h"

/** Sets the share of the type's limit, or of its table rates, @p i works at. */
void SetSiteShare(Industry *i, uint share)
{
	if (IndustryRoleOf(i->type) == IndustryRole::Factory) {
		i->work_share = share;
		return;
	}
	for (int step = 0; step < 8 && IndustryShare(i) != share; step++) ScaleIndustryRates(i, std::max(1U, IndustryShare(i)), share);
}

namespace {

constexpr std::array SITE_NAMES = {"small", "middle", "giant"};

bool CanGrowSite(const Industry *i)
{
	const IndustryRole role = IndustryRoleOf(i->type);
	return (role == IndustryRole::Maker || role == IndustryRole::Factory) && IndustrySite(i) < INDUSTRY_SITE_GIANT;
}

std::vector<TileIndex> TilesOf(const Industry *i)
{
	std::vector<TileIndex> tiles;
	for (const TileIndex tile : i->location) {
		if (i->TileBelongsToIndustry(tile)) tiles.push_back(tile);
	}
	return tiles;
}

/** The first difference between the tiles of @p i and its selected layout, or nothing. */
std::string TileProblem(const Industry *i)
{
	const IndustrySpec *spec = GetIndustrySpec(i->type);
	if (i->selected_layout == 0 || i->selected_layout > spec->layouts.size()) return fmt::format("layout {} of {}", i->selected_layout, spec->layouts.size());
	uint drawn = 0;
	for (const IndustryTileLayoutTile &it : spec->layouts[i->selected_layout - 1]) {
		if (it.gfx == GFX_WATERTILE_SPECIALCHECK) continue;
		drawn++;
		const TileIndex tile = i->location.tile + ToTileIndexDiff(it.ti);
		if (!i->TileBelongsToIndustry(tile)) return fmt::format("no tile at {}_{}", TileX(tile), TileY(tile));
		if (GetCleanIndustryGfx(tile) != it.gfx) return fmt::format("wrong tile at {}_{}", TileX(tile), TileY(tile));
	}
	const size_t laid = TilesOf(i).size();
	return laid == drawn ? std::string{} : fmt::format("{} tiles for {} drawn", laid, drawn);
}

/** What breaks the giants blueprint's invariants on the map (I1, I2 and I5). */
std::vector<std::string> SiteProblems()
{
	std::vector<std::string> problems;
	for (const Industry *i : Industry::Iterate()) {
		if (!IsSizedIndustryType(i->type)) continue;
		const std::string tiles = TileProblem(i);
		if (!tiles.empty()) problems.push_back(fmt::format("industry {} type {}: {}", i->index, i->type, tiles));
		const uint share = IndustryShare(i);
		/* Rates are whole numbers, so a tiny farm's share can read one rate step under its founding share. */
		if (IsTownFarm(i) && share + INDUSTRY_SHARE_ONE / 16 < IndustryFoundingShare(i->type, 0)) problems.push_back(fmt::format("town farm {} at share {}", i->index, share));
		if (share > IndustryTopShare(i->type) * 21 / 20 + INDUSTRY_SHARE_ONE / 16) problems.push_back(fmt::format("industry {} type {} at share {} over its top", i->index, i->type, share));
		const auto &cached = Industry::industries[i->type];
		const auto entry = std::ranges::find(cached, i->index, &IndustryLocationCacheEntry::id);
		if (entry == cached.end() || entry->selected_layout != i->selected_layout) problems.push_back(fmt::format("industry {} has another size in the type's list", i->index));
	}
	return problems;
}

/** Counts of the tile kinds a growing site must never take. */
std::map<TileType, uint> LastingTiles()
{
	std::map<TileType, uint> counts;
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		const TileType type = GetTileType(tile);
		if (type != TileType::Clear && type != TileType::Trees && type != TileType::Fields && type != TileType::Industry) counts[type]++;
	}
	return counts;
}

/** Founds a small one of @p type with room to grow. Null if none of 12 has it. */
Industry *FoundRoomy(IndustryType type)
{
	for (uint attempt = 0; attempt < 12; attempt++) {
		Industry *i = FoundSite(type, 0);
		if (i == nullptr) return nullptr;
		if (HasGrowthRoom(i)) return i;
		delete i;
	}
	return nullptr;
}

IndustryType FirstOfRole(IndustryRole role)
{
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		if (IndustryRoleOf(type) == role) return type;
	}
	return IT_INVALID;
}

/** S1, S6, S7, S8 and S12 on one type: each threshold moves it to the next site, finished, and nothing moves it back. */
CaseResult CaseGrowType(IndustryType type)
{
	Checks checks;
	Industry *i = FoundRoomy(type);
	if (i == nullptr) return SkipCase("no small one with room");
	for (size_t site = 0; site < INDUSTRY_SITE_GIANT; site++) {
		if (!HasGrowthRoom(i)) {
			checks.Note(fmt::format("no room past the {} site", SITE_NAMES[site]));
			return checks.Result();
		}
		const uint threshold = IndustryGrowthShare(type, site);
		SetSiteShare(i, threshold * 8 / 10);
		checks.Expect(!GrowIndustrySite(i), fmt::format("{} grew under its threshold", SITE_NAMES[site]));
		SetSiteShare(i, threshold * 11 / 10);
		checks.Expect(GrowIndustrySite(i) && IndustrySite(i) == site + 1, fmt::format("{} stayed at share {} past {}", SITE_NAMES[site], IndustryShare(i), threshold));
		checks.Expect(TileProblem(i).empty(), TileProblem(i));
		checks.Expect(std::ranges::all_of(TilesOf(i), IsIndustryCompleted), "a tile unfinished");
	}
	SetSiteShare(i, IndustryTopShare(type));
	checks.Expect(!GrowIndustrySite(i), "the giant grew");
	SetSiteShare(i, IndustryFoundingShare(type, 0));
	checks.Expect(!GrowIndustrySite(i) && IndustrySite(i) == INDUSTRY_SITE_GIANT, "a site shrank");
	return checks.Result();
}

CaseResult CaseGrowth()
{
	Checks checks;
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		if (IndustryRoleOf(type) != IndustryRole::Maker && IndustryRoleOf(type) != IndustryRole::Factory) continue;
		const CaseResult result = CaseGrowType(type);
		if (result.state == CaseState::Fail) checks.failed.push_back(fmt::format("type {}: {}", type, result.detail));
		else if (!result.detail.empty()) checks.Note(fmt::format("type {} {},", type, result.detail));
	}
	return checks.Result();
}

/** S3: tracks on every side hold the site, and its output still grows. */
CaseResult CaseS3()
{
	Industry *i = FoundRoomy(FirstOfRole(IndustryRole::Factory));
	if (i == nullptr) return SkipCase("no small factory with room");
	Checks checks;
	const CompanyID company = TestCompany();
	const RailType rail = TestRailType(company);
	uint laid = 0;
	{
		ActAs acting(company);
		for (const TileIndex tile : TileArea(i->location).Expand(1)) {
			if (i->TileBelongsToIndustry(tile)) continue;
			for (const Track track : {TRACK_X, TRACK_Y}) {
				if (Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, tile, rail, track, BuildRailTrackFlags::None).Failed()) continue;
				laid++;
				break;
			}
		}
	}
	checks.Note(fmt::format("{} tracks", laid));
	SetSiteShare(i, IndustryGrowthShare(i->type, 0) * 2);
	const uint share = IndustryShare(i);
	checks.Expect(!GrowIndustrySite(i) && IndustrySite(i) == 0, "grew through the tracks");
	i->month_worked = UINT32_MAX;
	checks.Expect(GrowServedIndustry(i) && IndustryShare(i) > share, "its output stayed");
	return checks.Result();
}

/** S13: with the magic bulldozer on, growing keeps the industry. */
CaseResult CaseS13()
{
	Industry *i = FoundRoomy(FirstOfRole(IndustryRole::Factory));
	if (i == nullptr) return SkipCase("no small factory with room");
	Checks checks;
	const IndustryID id = i->index;
	AutoRestoreBackup cheat(_cheats.magic_bulldozer.value, true);
	SetSiteShare(i, IndustryGrowthShare(i->type, 0) * 2);
	checks.Expect(GrowIndustrySite(i), "stayed");
	checks.Expect(Industry::IsValidID(id) && TileProblem(Industry::Get(id)).empty(), "lost its tiles");
	return checks.Result();
}

void SetLastMonth(Industry *i, uint made, uint sold)
{
	for (Industry::ProducedCargo &p : i->Produced()) {
		p.history[LAST_MONTH].production = made;
		p.history[LAST_MONTH].transported = sold;
	}
}

/** R1, R3 and R5: a maker grows when it sold well, at most to its top share, and takes today's roll otherwise. */
CaseResult CaseMakerOutput()
{
	const IndustryType type = FirstOfRole(IndustryRole::Maker);
	Industry *i = FoundSite(type, 1);
	if (i == nullptr) return SkipCase("no maker founded");
	Checks checks;
	SetLastMonth(i, 100, 81);
	const uint before = SumProductRates(i);
	for (uint month = 0; month < 10; month++) checks.Expect(GrowServedIndustry(i), "a well sold maker took today's roll");
	checks.Note(fmt::format("rates {} to {} in 10 months", before, SumProductRates(i)));
	checks.Expect(SumProductRates(i) > before * 13 / 10 && SumProductRates(i) < before * 2, "its rates rose by another pace");
	for (uint month = 0; month < 100; month++) GrowServedIndustry(i);
	checks.Expect(IndustryShare(i) == IndustryTopShare(type), fmt::format("share {} is not the top {}", IndustryShare(i), IndustryTopShare(type)));
	SetLastMonth(i, 100, 80);
	checks.Expect(!GrowServedIndustry(i), "a maker that sold 80% grew");
	const uint top = SumProductRates(i);
	for (uint month = 0; month < 500 && i->prod_level != PRODLEVEL_CLOSURE; month++) {
		for (Industry::ProducedCargo &p : i->Produced()) p.rate = std::max<uint8_t>(p.rate, 10);
		ChangeIndustryOverMonth(i);
		checks.Expect(SumProductRates(i) <= top, "today's roll raised a maker");
	}
	checks.Expect(i->prod_level != PRODLEVEL_CLOSURE, "a maker closed at a healthy output");
	return checks.Result();
}

/** R2, R3 and R6: a factory grows when it worked over 80% of its limit, at most to its top share, and keeps its share otherwise. */
CaseResult CaseFactoryOutput()
{
	Checks checks;
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		if (IndustryRoleOf(type) != IndustryRole::Factory) continue;
		Industry *i = FoundSite(type, 0);
		if (i == nullptr) continue;
		uint32_t kilograms = 0;
		while (PeepWorkedOfLimit(i, kilograms) < 100 && kilograms < UINT32_MAX / 2) kilograms = kilograms * 101 / 100 + 100;
		checks.Note(fmt::format("type {} works {} t a month,", type, kilograms / 1000));
		const uint share = IndustryShare(i);
		i->month_worked = kilograms / 2;
		checks.Expect(!GrowServedIndustry(i) && IndustryShare(i) == share, fmt::format("type {} grew at half its limit", type));
		checks.Expect(i->month_worked == 0, "last month's work stayed");
		for (uint month = 0; month < 100; month++) {
			i->month_worked = UINT32_MAX;
			GrowServedIndustry(i);
			if (month == 0) checks.Expect(IndustryShare(i) == share * 21 / 20, fmt::format("type {} went from {} to {}", type, share, IndustryShare(i)));
		}
		checks.Expect(IndustryShare(i) == IndustryTopShare(type), fmt::format("type {} stopped at {}", type, IndustryShare(i)));
	}
	return checks.Result();
}

/** L1, L6, L7 and L8: jobs and needs follow a factory's share. */
CaseResult CaseLimits()
{
	Checks checks;
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		if (IndustryRoleOf(type) != IndustryRole::Factory) continue;
		std::array<uint, INDUSTRY_SITES> jobs{};
		std::array<uint64_t, INDUSTRY_SITES> needs{};
		for (size_t site = 0; site < INDUSTRY_SITES; site++) {
			const Industry *i = FoundSite(type, site);
			const PeepCrew *crew = i == nullptr ? nullptr : PeepIndustryCrew(i->index);
			if (crew == nullptr) continue;
			jobs[site] = crew->jobs;
			needs[site] = PeepIndustryNeed(i, 0);
		}
		checks.Note(fmt::format("type {} jobs {}/{}/{} needs {}/{}/{},", type, jobs[0], jobs[1], jobs[2], needs[0], needs[1], needs[2]));
		checks.Expect(jobs[0] < jobs[1] && jobs[1] < jobs[2], fmt::format("type {} jobs", type));
		checks.Expect(needs[0] <= needs[1] && needs[1] <= needs[2], fmt::format("type {} needs", type));
	}
	return checks.Result();
}

/** L2 and L3: a factory fed more than its limit, with a full crew and every buyer, works its limit in a month and no more. */
CaseResult CaseWorkedMonth()
{
	Checks checks;
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		if (IndustryRoleOf(type) != IndustryRole::Factory) continue;
		for (size_t site = 0; site < INDUSTRY_SITES; site++) {
			Industry *i = FoundSite(type, site);
			if (!checks.Expect(i != nullptr, fmt::format("type {} {} not founded", type, SITE_NAMES[site]))) continue;
			const auto accepted = i->Accepted();
			/* Buyers asking far past its limit open every input to the most it can work. */
			for (size_t slot = 0; slot < i->Produced().size(); slot++) SetPeepIndustryAsked(i, slot, 10000 * PEEP_PACE_ONE);
			_peep_world.crews.find(i->index)->second.output = PEEP_OUTPUT_ONE;
			i->month_worked = 0;
			const uint64_t hours = PeepLastMonthTicks() / PEEP_TICKS_PER_HOUR;
			for (uint64_t hour = 0; hour < hours; hour++) {
				for (size_t input = 0; input < accepted.size(); input++) {
					const std::optional<PeepStockView> view = PeepIndustryStock(i, input);
					if (view.has_value()) accepted[input].waiting = view->warehouse;
				}
				MakePeepIndustryGoods(i);
				for (Industry::ProducedCargo &p : i->Produced()) p.waiting = 0;
			}
			const uint worked = PeepWorkedOfLimit(i, i->month_worked);
			checks.Note(fmt::format("type {} {} worked {}% of its limit,", type, SITE_NAMES[site], worked));
			checks.Expect(worked >= 95 && worked <= 101, "it missed its limit");
		}
	}
	return checks.Result();
}

/** F1, F2 and F7: a town's tiny farm grows to a small farm's output at most, and stays with no field left. */
CaseResult CaseTownFarm()
{
	Checks checks;
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		if (IndustryRoleOf(type) != IndustryRole::Farm) continue;
		Industry *i = FoundSite(type, 0);
		if (!checks.Expect(i != nullptr, fmt::format("type {} not founded", type))) continue;
		const uint founded = IndustryShare(i);
		const uint fields = CountFarmFields(i);
		SetLastMonth(i, 100, 100);
		for (uint month = 0; month < 60; month++) {
			GrowServedIndustry(i);
			FarmMonthlyTry(i);
		}
		const uint most = IndustryFoundingShare(type, 1);
		checks.Note(fmt::format("type {} share {} to {} of {}, fields {} to {},", type, founded, IndustryShare(i), most, fields, CountFarmFields(i)));
		checks.Expect(IndustryShare(i) <= most + INDUSTRY_SHARE_ONE / 8, "it passed a small farm");
		const uint share = IndustryShare(i);
		{
			AutoRestoreBackup cheat(_cheats.magic_bulldozer.value, true);
			ActAs acting(TestCompany());
			for (const TileIndex tile : FarmBox(i)) {
				if (IsTileType(tile, TileType::Fields) && GetIndustryIndexOfField(tile) == i->index) Command<Commands::ClearArea>::Do(DoCommandFlag::Execute, tile, tile, false);
			}
		}
		checks.Expect(CountFarmFields(i) == 0, fmt::format("{} fields left", CountFarmFields(i)));
		checks.Expect(i->prod_level != PRODLEVEL_CLOSURE, "it closes");
		checks.Expect(IndustryShare(i) + INDUSTRY_SHARE_ONE / 16 >= std::min(share, IndustryFoundingShare(type, 0)), fmt::format("its share fell from {} to {}", share, IndustryShare(i)));
	}
	return checks.Result();
}

struct SiteCase {
	std::string_view name;
	CaseResult (*fn)();
};

constexpr SiteCase SITE_CASES[] = {
	{"S1-S8", CaseGrowth},
	{"S3", CaseS3},
	{"S13", CaseS13},
	{"R1", CaseMakerOutput},
	{"R2", CaseFactoryOutput},
	{"L", CaseLimits},
	{"L2", CaseWorkedMonth},
	{"F", CaseTownFarm},
};

} // namespace

/** Prints the giants blueprint's invariants over the whole map, one line each, then a summary. */
void RunSitesCheck()
{
	const std::vector<std::string> problems = SiteProblems();
	for (size_t k = 0; k < std::min<size_t>(problems.size(), 20); k++) IConsolePrint(CC_WARNING, "site,check,{}", problems[k]);
	IConsolePrint(problems.empty() ? CC_INFO : CC_ERROR, "site,check,{},{} problems", problems.empty() ? "ok" : "BROKEN", problems.size());
}

/** Counts per type the sites with room for the next size. With @p grow each is grown until it has no room or is a giant, and what it took is checked (S1 to S11). */
void RunSitesRoom(bool grow)
{
	const std::map<TileType, uint> lasting = LastingTiles();
	uint uneven = 0;
	uint lost_stations = 0;
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		uint sites = 0;
		uint roomy = 0;
		uint grown = 0;
		for (Industry *i : Industry::Iterate()) {
			if (i->type != type || !CanGrowSite(i)) continue;
			sites++;
			if (HasGrowthRoom(i)) roomy++;
			while (grow && CanGrowSite(i)) {
				const int height = GetTileMaxZ(i->location.tile);
				const StationList stations = i->stations_near;
				std::map<StationID, uint> trades;
				for (const Station *st : stations) trades[st->index] = static_cast<uint>(st->industries_near.size());
				SetSiteShare(i, IndustryGrowthShare(type, IndustrySite(i)) * 11 / 10);
				if (!GrowIndustrySite(i)) break;
				grown++;
				if (std::ranges::any_of(TilesOf(i), [&](TileIndex tile) { return GetTileMaxZ(tile) > height + 1; })) uneven++;
				for (Station *st : stations) {
					if (!i->stations_near.contains(st) || st->industries_near.size() < trades[st->index]) lost_stations++;
				}
			}
		}
		if (sites > 0) IConsolePrint(CC_INFO, "site,room,type {},{} of {} have room,{} steps grown", type, roomy, sites, grown);
	}
	if (!grow) return;
	const bool kept = LastingTiles() == lasting;
	const bool held = kept && uneven == 0 && lost_stations == 0;
	IConsolePrint(held ? CC_INFO : CC_ERROR, "site,grown,{},{},{} uneven,{} stations lost", held ? "ok" : "BROKEN", kept ? "nothing built was taken" : "something built was taken", uneven, lost_stations);
	RunSitesCheck();
}

/** Runs the scenes of the giants blueprint, or the one named @p only. */
void RunSitesCases(std::string_view only)
{
	AutoRestoreBackup per_town(_settings_game.economy.multiple_industry_per_town, true);
	static constexpr std::string_view STATES[] = {"ok", "FAIL", "skip"};
	uint failed = 0;
	for (const SiteCase &row : SITE_CASES) {
		if (!only.empty() && row.name != only) continue;
		const CaseResult result = row.fn();
		if (result.state == CaseState::Fail) failed++;
		IConsolePrint(result.state == CaseState::Fail ? CC_ERROR : CC_INFO, "site,case,{},{},{}", row.name, STATES[to_underlying(result.state)], result.detail);
	}
	IConsolePrint(failed == 0 ? CC_INFO : CC_ERROR, "site,cases,{},{} failed", failed == 0 ? "ok" : "BROKEN", failed);
	RunSitesCheck();
}
