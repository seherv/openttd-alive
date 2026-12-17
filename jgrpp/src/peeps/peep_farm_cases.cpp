/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_farm_cases.cpp The scenes of `peeps_farm cases`: one per case row of the farm fields blueprint, each on a fresh farm founded on a free
 * lot and run through the real commands, then the field invariants over the whole map (DESIGN.md Farm fields).
 */

#include "../stdafx.h"
#include "peep.h"
#include "peep_cases.h"
#include "peep_console.h"
#include "peep_corridor.h"
#include "../command_func.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../economy_func.h"
#include "../openttd.h"
#include "../console_func.h"
#include "../core/backup_type.hpp"
#include "../core/format.hpp"
#include "../core/random_func.hpp"
#include "../bridge.h"
#include "../bridge_map.h"
#include "../cheat_type.h"
#include "../fields_map.h"
#include "../house.h"
#include "../industry.h"
#include "../industry_fields.h"
#include "../industry_map.h"
#include "../landscape_cmd.h"
#include "../map_func.h"
#include "../newgrf_object.h"
#include "../object_cmd.h"
#include "../object_type.h"
#include "../rail_cmd.h"
#include "../road_cmd.h"
#include "../road_func.h"
#include "../terraform_cmd.h"
#include "../tile_map.h"
#include "../town.h"
#include "../tree_cmd.h"
#include "../tunnelbridge.h"
#include "../tunnelbridge_cmd.h"
#include "../water_cmd.h"
#include "../worldgen/industry_regions.h"
#include "../table/strings.h"

#include <algorithm>
#include <array>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "../safeguards.h"

extern bool _ignore_industry_restrictions;

namespace {

/** The scenes found the small farm, since a town's tiny one keeps its fields (DESIGN.md Industry giants). */
constexpr size_t CASE_SITE = 1;

/** Whether every tile of @p area holds @p test. */
bool AllTiles(const TileArea &area, const std::function<bool(TileIndex)> &test)
{
	for (const TileIndex tile : area) {
		if (!test(tile)) return false;
	}
	return true;
}

bool IsOpenGround(TileIndex tile)
{
	return IsTileType(tile, TileType::Clear) || IsTileType(tile, TileType::Trees);
}

std::pair<uint, uint> LayoutSize(IndustryType type)
{
	uint w = 0;
	uint h = 0;
	for (const IndustryTileLayoutTile &part : GetIndustrySpec(type)->layouts[CASE_SITE]) {
		w = std::max<uint>(w, part.ti.x + 1);
		h = std::max<uint>(h, part.ti.y + 1);
	}
	return {w, h};
}

uint MadeCargos(IndustryType type)
{
	const IndustrySpec *spec = GetIndustrySpec(type);
	return static_cast<uint>(std::ranges::count_if(spec->produced_cargo, [](CargoType cargo) { return IsValidCargoType(cargo); }));
}

std::vector<uint8_t> Rates(const Industry *i)
{
	std::vector<uint8_t> rates;
	for (const Industry::ProducedCargo &p : i->Produced()) {
		if (IsValidCargoType(p.cargo)) rates.push_back(p.rate);
	}
	return rates;
}

/** Whether every rate in @p after is its rate in @p before times @p kept over @p had, rounded either way, and never under 1. */
bool RatesScaled(const std::vector<uint8_t> &before, const std::vector<uint8_t> &after, uint had, uint kept)
{
	if (before.size() != after.size() || had == 0) return false;
	for (size_t k = 0; k < before.size(); k++) {
		const uint low = std::max<uint>(1, before[k] * kept / had);
		const uint high = std::max<uint>(1, (before[k] * kept + had - 1) / had);
		if (after[k] < low || after[k] > high) return false;
	}
	return true;
}

std::vector<TileIndex> FieldsOf(const Industry *i)
{
	std::vector<TileIndex> fields;
	for (const TileIndex tile : FarmBox(i)) {
		if (IsTileType(tile, TileType::Fields) && GetIndustryIndexOfField(tile) == i->index) fields.push_back(tile);
	}
	return fields;
}

uint OrphansIn(const TileArea &box)
{
	uint count = 0;
	for (const TileIndex tile : box) {
		if (IsTileType(tile, TileType::Fields) && GetIndustryIndexOfField(tile) == IndustryID::Invalid()) count++;
	}
	return count;
}

/** Whether @p tile is free of @p i but beside one of its building tiles, corners included. */
bool InRingOf(const Industry *i, TileIndex tile)
{
	if (IsTileType(tile, TileType::Industry) && GetIndustryIndex(tile) == i->index) return false;
	TileArea around(tile, 1, 1);
	around.Expand(1);
	for (const TileIndex near : around) {
		if (IsTileType(near, TileType::Industry) && GetIndustryIndex(near) == i->index) return true;
	}
	return false;
}

/** The fields of @p i beside its ring, side by side. */
std::vector<TileIndex> AnchorsOf(const Industry *i)
{
	std::vector<TileIndex> anchors;
	for (const TileIndex field : FieldsOf(i)) {
		for (const DiagDirection side : EnumRange(DiagDirection::End)) {
			if (InRingOf(i, field + TileOffsByDiagDir(side))) {
				anchors.push_back(field);
				break;
			}
		}
	}
	return anchors;
}

int CentreDistance(const Industry *i, TileIndex tile)
{
	const int dx = 2 * static_cast<int>(TileX(tile)) - (2 * static_cast<int>(TileX(i->location.tile)) + i->location.w - 1);
	const int dy = 2 * static_cast<int>(TileY(tile)) - (2 * static_cast<int>(TileY(i->location.tile)) + i->location.h - 1);
	return dx * dx + dy * dy;
}

/** The field of @p i farthest from its farmstead whose loss cuts nothing off, or INVALID_TILE. */
TileIndex RimField(const Industry *i)
{
	std::vector<TileIndex> fields = FieldsOf(i);
	std::ranges::sort(fields, [&](TileIndex a, TileIndex b) { return CentreDistance(i, a) > CentreDistance(i, b); });
	TileIndex sloped = INVALID_TILE;
	for (const TileIndex field : fields) {
		if (FarmFieldsLostWith(field).size() != 1) continue;
		/* A canal asks for flat land before it reaches the field, so a row that builds one needs a flat rim. */
		if (IsTileFlat(field)) return field;
		if (sloped == INVALID_TILE) sloped = field;
	}
	return sloped;
}

CommandCost ClearAs(Owner owner, TileIndex tile, DoCommandFlags flags)
{
	AutoRestoreBackup current(_current_company, owner);
	return Command<Commands::LandscapeClear>::Do(flags, tile);
}

/** The tile @p depth behind the middle of @p site toward @p back, @p across to its side. */
TileIndex Behind(const TileArea &site, DiagDirection back, int depth, int across)
{
	const int cx = static_cast<int>(TileX(site.tile)) + site.w / 2;
	const int cy = static_cast<int>(TileY(site.tile)) + site.h / 2;
	switch (back) {
		case DiagDirection::NE: return TileXY(TileX(site.tile) - depth, cy + across);
		case DiagDirection::SW: return TileXY(TileX(site.tile) + site.w - 1 + depth, cy + across);
		case DiagDirection::NW: return TileXY(cx + across, TileY(site.tile) - depth);
		case DiagDirection::SE: return TileXY(cx + across, TileY(site.tile) + site.h - 1 + depth);
		default: NOT_REACHED();
	}
}

/** One step behind the farm's site, away from its front, at @p depth tiles from its buildings. */
TileIndex BehindSite(const Industry *i, int depth, int across = 0)
{
	return Behind(i->location, ReverseDiagDir(i->farm_front), depth, across);
}

/** How many tiles @p tile lies behind the farm's buildings, away from its front, or 0 and less beside or before them. */
int DepthBehind(const Industry *i, TileIndex tile)
{
	const TileArea &site = i->location;
	const int x = static_cast<int>(TileX(tile));
	const int y = static_cast<int>(TileY(tile));
	switch (ReverseDiagDir(i->farm_front)) {
		case DiagDirection::NE: return static_cast<int>(TileX(site.tile)) - x;
		case DiagDirection::SW: return x - static_cast<int>(TileX(site.tile) + site.w - 1);
		case DiagDirection::NW: return static_cast<int>(TileY(site.tile)) - y;
		case DiagDirection::SE: return y - static_cast<int>(TileY(site.tile) + site.h - 1);
		default: NOT_REACHED();
	}
}

/** A neck left in a farm's block: its first tile, how far behind the buildings and how far to the side it lies, and a field past it. */
struct Neck {
	TileIndex tile;
	int depth;
	int across;
	TileIndex past;
};

/**
 * Leaves a neck: on the line behind its buildings where its block reaches deepest, clears, as a script does, every field of @p i on a cross line
 * halfway out but @p width, so the fields past it hang on those. Empty when the block reaches less than 4 tiles behind.
 */
std::optional<Neck> MakeNeck(Industry *i, int width = 1)
{
	const auto own = [&](TileIndex tile) { return IsValidTile(tile) && IsTileType(tile, TileType::Fields) && GetIndustryIndexOfField(tile) == i->index; };
	int deepest = 0;
	int line = 0;
	for (int across = -FARM_REACH; across <= FARM_REACH; across++) {
		for (int depth = deepest + 1; depth <= FARM_REACH; depth++) {
			if (!own(BehindSite(i, depth, across)) || !own(BehindSite(i, depth, across + width - 1))) continue;
			deepest = depth;
			line = across;
		}
	}
	if (deepest < 4) return std::nullopt;
	const int depth = (deepest + 2) / 2;
	for (int across = line; across < line + width; across++) {
		if (!own(BehindSite(i, depth, across))) return std::nullopt;
	}
	for (int across = -FARM_REACH - 4; across <= FARM_REACH + 4; across++) {
		if (across >= line && across < line + width) continue;
		const TileIndex tile = BehindSite(i, depth, across);
		if (own(tile)) ClearAs(OWNER_DEITY, tile, DoCommandFlag::Execute);
	}
	const Neck neck{BehindSite(i, depth, line), depth, line, BehindSite(i, deepest, line)};
	if (!own(neck.tile) || !own(neck.past)) return std::nullopt;
	return neck;
}

/** Whether, right after its monthly try, the farm holds more fields than its size only when none may go, and fewer only when no field could join (I6). */
bool I6Holds(const Industry *i)
{
	const uint count = CountFarmFields(i);
	if (count > i->farm_size) return !FarmMayLetGo(i);
	return count == i->farm_size || !FarmHasRoom(i);
}

/** What the scenes share: the company that builds, the farm types, road and rail, and the lots taken. */
struct Kit {
	CompanyID company = CompanyID::Invalid();
	IndustryType farm = IT_INVALID;
	IndustryType mixed = IT_INVALID;
	RoadType road = INVALID_ROADTYPE;
	RailType rail = INVALID_RAILTYPE;
	std::vector<TileArea> taken;
	uint scan = 0;
	uint edge_scan = 0;
	std::string error;

	/** Whether @p around holds only clear land and trees, no bridge, ring or other farm's box, and climbs at most 4 levels, never at the sea. */
	static bool LotIsFree(const TileArea &around)
	{
		uint low = UINT_MAX;
		uint high = 0;
		for (const TileIndex tile : around) {
			if (!IsTileType(tile, TileType::Clear) && !IsTileType(tile, TileType::Trees)) return false;
			if (IsBridgeAbove(tile) || InIndustryRing(tile)) return false;
			low = std::min(low, TileHeight(tile));
			high = std::max(high, TileHeight(tile));
		}
		return low >= 1 && high - low <= 4;
	}

	/** Levels @p lot and its ring as the editor does, trees cleared first. */
	static void Level(const TileArea &lot)
	{
		TileArea edge = lot;
		edge.Expand(1);
		AutoRestoreBackup mode(_game_mode, GameMode::Editor);
		AutoRestoreBackup owner(_current_company, OWNER_NONE);
		for (const TileIndex tile : edge) {
			if (IsTileType(tile, TileType::Trees)) Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, tile);
		}
		Command<Commands::LevelLand>::Do(DoCommandFlag::Execute, TileAddXY(edge.tile, edge.w, edge.h), edge.tile, false, LevelMode::Level);
	}

	/** The north tile of a levelled lot for @p type with open land 12 tiles round it and no other scene's farm box near, at the map's west edge when @p edge. */
	std::optional<TileIndex> Lot(IndustryType type, bool edge = false)
	{
		const auto [w, h] = LayoutSize(type);
		static constexpr uint STEP = 9;
		const uint margin = edge ? 3 : 12;
		const uint across = (Map::SizeX() - 48) / STEP;
		uint &scan = edge ? this->edge_scan : this->scan;
		for (;; scan++) {
			uint x = 24 + (scan % across) * STEP;
			uint y = 24 + (scan / across) * STEP;
			if (edge) {
				/* Round the four edges in turn, 4 tiles in. */
				const uint along = 24 + (scan / 4) * STEP;
				if (along + 24 >= std::min(Map::SizeX(), Map::SizeY())) return std::nullopt;
				const uint side = scan % 4;
				x = side == 0 ? 4 : side == 1 ? Map::SizeX() - 4 - w : along;
				y = side == 2 ? 4 : side == 3 ? Map::SizeY() - 4 - h : along;
			} else {
				if (y + h + 24 >= Map::SizeY()) return std::nullopt;
				if (x + w + 24 >= Map::SizeX()) continue;
			}
			const TileArea lot(TileXY(x, y), w, h);
			TileArea around = lot;
			around.Expand(margin);
			TileArea box = lot;
			box.Expand(FARM_REACH + 2);
			if (std::ranges::any_of(this->taken, [&](const TileArea &other) { return other.Intersects(box); })) continue;
			if (!LotIsFree(around)) continue;
			this->taken.push_back(box);
			Level(lot);
			scan++;
			return lot.tile;
		}
	}

	/**
	 * Founds @p type at @p tile as map generation does, finished, or tells why not in @p ret. With @p editor it skips the region and ring
	 * rules as the scenario editor does, else it founds as a random spawn in play.
	 */
	static Industry *Found(IndustryType type, TileIndex tile, CommandCost &ret, bool editor = true)
	{
		AutoRestoreBackup mode(_game_mode, editor ? GameMode::Editor : _game_mode);
		AutoRestoreBackup ignore(_ignore_industry_restrictions, editor);
		AutoRestoreBackup owner(_current_company, OWNER_NONE);
		Industry *industry = nullptr;
		const uint32_t seed = Random();
		ret = BuildMapGenerationIndustry(tile, type, CASE_SITE, seed, GB(seed, 0, 16), DoCommandFlags{DoCommandFlag::Execute}, &industry);
		if (industry == nullptr) return nullptr;
		for (const TileIndex part : industry->location) {
			if (industry->TileBelongsToIndustry(part)) SetIndustryCompleted(part);
		}
		return industry;
	}

	/** A fresh farm of @p type on a free lot, its fields planted, or nullptr with the reason in #error. */
	Industry *FreshFarm(IndustryType type, bool edge = false)
	{
		const std::optional<TileIndex> lot = this->Lot(type, edge);
		if (!lot.has_value()) {
			this->error = "no lot";
			return nullptr;
		}
		CommandCost ret;
		Industry *farm = Found(type, *lot, ret);
		if (farm == nullptr) this->error = fmt::format("farm at {}x{} not founded: {}", TileX(*lot), TileY(*lot), ret.Failed() ? ErrorText(ret) : "nothing built");
		return farm;
	}

	/** Buys the land on the border of @p site grown by @p reach as the company, so it walls in what lies inside. */
	bool Enclose(const TileArea &site, uint reach)
	{
		TileArea loop = site;
		loop.Expand(reach);
		ActAs acting(this->company);
		for (const TileIndex tile : loop) {
			const bool border = TileX(tile) == TileX(loop.tile) || TileY(tile) == TileY(loop.tile) || TileX(tile) + 1 == TileX(loop.tile) + loop.w ||
					TileY(tile) + 1 == TileY(loop.tile) + loop.h;
			if (!border) continue;
			if (Command<Commands::BuildObject>::Do(DoCommandFlag::Execute, tile, OBJECT_OWNED_LAND, 0).Failed()) {
				this->error = fmt::format("land at {}x{} not bought", TileX(tile), TileY(tile));
				return false;
			}
		}
		return true;
	}
};

using CaseFn = CaseResult (*)(Kit &);

/** The founding scenes' common checks: the box's open land split by nothing, the size its rates give, and I6. */
void CheckFounding(Checks &checks, const Industry *farm, const FarmBoxLand &before, uint table_size)
{
	const uint count = CountFarmFields(farm);
	checks.Note(fmt::format("fields {} size {} front {}", count, farm->farm_size, to_underlying(farm->farm_front)));
	checks.Expect(before.StaysWhole(), "planting split open land");
	checks.Expect(count == farm->farm_size, "count is not the size");
	checks.Expect(count >= 60 || count == table_size, "founded with under 60 fields");
	checks.Expect(I6Holds(farm), "I6");
}

/** Founds @p type at @p lot, with the box's open land seen before it. */
Industry *FoundChecked(Checks &checks, IndustryType type, TileIndex lot)
{
	const auto [w, h] = LayoutSize(type);
	TileArea box(lot, w, h);
	box.Expand(FARM_REACH);
	const FarmBoxLand before(box);
	CommandCost ret;
	Industry *farm = Kit::Found(type, lot, ret);
	if (farm == nullptr) {
		checks.Built(ret, "farm");
		return nullptr;
	}
	CheckFounding(checks, farm, before, FarmSizeFromRates(farm));
	return farm;
}

CaseResult CaseR19(Kit &kit)
{
	const std::optional<TileIndex> lot = kit.Lot(kit.farm);
	if (!lot.has_value()) return SkipCase("no lot");
	Checks checks;
	Industry *farm = FoundChecked(checks, kit.farm, *lot);
	if (farm == nullptr) return checks.Result();
	checks.Expect(farm->farm_front == FarmFaceToward(farm->location, farm->town->xy), "front not toward its town");
	checks.Expect(farm->farm_size == FarmSizeFromRates(farm), "size is not what its rates give");
	return checks.Result();
}

CaseResult CaseMixed(Kit &kit)
{
	if (kit.mixed == IT_INVALID) return SkipCase("no field farm makes two cargos");
	Checks checks;
	Industry *farm = kit.FreshFarm(kit.mixed);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	const std::vector<uint8_t> before = Rates(farm);
	const uint had = CountFarmFields(farm);
	const TileIndex rim = RimField(farm);
	if (rim == INVALID_TILE) return {CaseState::Fail, "no rim field"};
	{
		ActAs acting(kit.company);
		checks.Built(Command<Commands::ClearArea>::Do(DoCommandFlag::Execute, rim, rim, false), "bulldozer");
	}
	checks.Expect(RatesScaled(before, Rates(farm), had, had - 1), "rates not scaled together");
	checks.Note(fmt::format("rates {} to {}", before.size(), Rates(farm).size()));
	return checks.Result();
}

CaseResult CaseEdge(Kit &kit)
{
	Checks checks;
	const std::optional<TileIndex> lot = kit.Lot(kit.farm, true);
	if (!lot.has_value()) return SkipCase("no lot at the map's edge");
	Industry *farm = FoundChecked(checks, kit.farm, *lot);
	if (farm == nullptr) return checks.Result();
	const TileArea box = FarmBox(farm);
	const TileArea &site = farm->location;
	const bool cut = TileX(box.tile) + FARM_REACH > TileX(site.tile) || TileY(box.tile) + FARM_REACH > TileY(site.tile) ||
		box.w < site.w + 2 * FARM_REACH || box.h < site.h + 2 * FARM_REACH;
	checks.Expect(cut, "box not cut by the edge");
	return checks.Result();
}

CaseResult CaseR20(Kit &kit)
{
	const std::optional<TileIndex> lot = kit.Lot(kit.farm);
	if (!lot.has_value()) return SkipCase("no lot");
	const auto [w, h] = LayoutSize(kit.farm);
	if (!kit.Enclose(TileArea(*lot, w, h), 3)) return {CaseState::Fail, kit.error};
	Checks checks;
	CommandCost ret;
	checks.Expect(Kit::Found(kit.farm, *lot, ret) == nullptr, "farm founded with no room");
	checks.Refused(ret, STR_ERROR_NO_ROOM_FOR_FARM_FIELDS, "founding");
	return checks.Result();
}

/** The farm R21 founded inside a fence, for R23 in the same run. */
IndustryID _enclosed_farm = IndustryID::Invalid();

CaseResult CaseR21(Kit &kit)
{
	_enclosed_farm = IndustryID::Invalid();
	const auto [w, h] = LayoutSize(kit.farm);
	const std::optional<TileIndex> lot = kit.Lot(kit.farm);
	if (!lot.has_value()) return SkipCase("no lot");
	if (!kit.Enclose(TileArea(*lot, w, h), 6)) return {CaseState::Fail, kit.error};
	Checks checks;
	CommandCost ret;
	Industry *farm = Kit::Found(kit.farm, *lot, ret);
	if (farm == nullptr) {
		checks.Built(ret, "farm");
		return checks.Result();
	}
	const uint count = CountFarmFields(farm);
	const uint from_rates = FarmSizeFromRates(farm);
	const uint slack = std::max(3U, count / 10);
	checks.Note(fmt::format("fields {} size {} from rates {}", count, farm->farm_size, from_rates));
	checks.Expect(farm->farm_size == count, "size is not the count");
	checks.Expect(from_rates + slack >= count && from_rates <= count + slack, "rates not scaled to the fields planted");
	checks.Expect(I6Holds(farm), "I6");
	_enclosed_farm = farm->index;
	return checks.Result();
}

CaseResult CaseR23(Kit &)
{
	Industry *farm = Industry::GetIfValid(_enclosed_farm);
	if (farm == nullptr) return SkipCase("R21 built no farm");
	Checks checks;
	/* Founded with room for what it starts with, so first its fence fills up. */
	for (uint month = 0; month < 12 && FarmHasRoom(farm); month++) {
		farm->farm_size = CountFarmFields(farm) * 2;
		FarmMonthlyTry(farm);
	}
	checks.Expect(!FarmHasRoom(farm), "the fence never filled up");
	farm->farm_size = CountFarmFields(farm) * 2;
	const uint before = CountFarmFields(farm);
	const std::vector<TileIndex> fields_before = FieldsOf(farm);
	const bool room = FarmHasRoom(farm);
	FarmMonthlyTry(farm);
	checks.Expect(CountFarmFields(farm) == before, "planted with no room");
	checks.Note(fmt::format("room {} fields {} to {}", room, before, CountFarmFields(farm)));
	for (const TileIndex field : FieldsOf(farm)) {
		if (std::ranges::binary_search(fields_before, field)) continue;
		checks.Note(fmt::format("new {}x{} behind {}", TileX(field), TileY(field), DepthBehind(farm, field)));
		break;
	}
	checks.Expect(FarmShortOfLand(farm), "not short of land");
	checks.Expect(I6Holds(farm), "I6");
	return checks.Result();
}

CaseResult CaseR1(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	const TileIndex rim = RimField(farm);
	if (rim == INVALID_TILE) return {CaseState::Fail, "no rim field"};
	const std::vector<uint8_t> before = Rates(farm);
	const uint had = CountFarmFields(farm);
	CommandCost ret;
	{
		ActAs acting(kit.company);
		ret = Command<Commands::ClearArea>::Do(DoCommandFlag::Execute, rim, rim, false);
	}
	if (!checks.Built(ret, "bulldozer")) return checks.Result();
	checks.Expect(ret.GetCost() == _price[Price::ClearIndustry], "not one field price");
	checks.Expect(CountFarmFields(farm) == had - 1 && farm->farm_size == had - 1, "count or size not one less");
	checks.Expect(RatesScaled(before, Rates(farm), had, had - 1), "rates not scaled");
	return checks.Result();
}

CaseResult CaseR2(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	int deepest = 0;
	for (const TileIndex field : FieldsOf(farm)) deepest = std::max(deepest, DepthBehind(farm, field));
	const int depth = deepest / 2;
	if (!checks.Expect(depth > 0, fmt::format("fields only {} deep", deepest))) return checks.Result();
	const TileIndex start = BehindSite(farm, depth, -FARM_REACH - 2);
	const TileIndex end = BehindSite(farm, depth, FARM_REACH + 2);
	const uint had = CountFarmFields(farm);
	const uint orphans_before = OrphansIn(FarmBox(farm));
	CommandCost ret;
	{
		ActAs acting(kit.company);
		ret = Command<Commands::ClearArea>::Do(DoCommandFlag::Execute, end, start, false);
	}
	if (!checks.Built(ret, "bulldozer strip")) return checks.Result();
	const uint kept = CountFarmFields(farm);
	const uint orphaned = OrphansIn(FarmBox(farm)) - orphans_before;
	checks.Note(fmt::format("fields {} to {} orphaned {}", had, kept, orphaned));
	checks.Expect(orphaned > 0, "nothing past the strip orphaned");
	checks.Expect(ret.GetCost() >= _price[Price::ClearIndustry] * static_cast<int64_t>(had - kept), "under a field price for each field lost");
	checks.Expect(std::ranges::all_of(FieldsOf(farm), [&](TileIndex field) { return DepthBehind(farm, field) < depth; }), "a field past the strip still living");
	return checks.Result();
}

CaseResult CaseR29(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	const IndustrySpec *spec = GetIndustrySpec(farm->type);
	const bool protected_type = Industry::GetIndustryTypeCount(farm->type) <= 1 && !spec->behaviour.Test(IndustryBehaviour::CanCloseLastInstance);
	ActAs acting(kit.company);
	for (uint step = 0; step < 400 && CountFarmFields(farm) > 0; step++) {
		const std::vector<TileIndex> anchors = AnchorsOf(farm);
		if (anchors.empty()) {
			checks.Expect(false, "fields with no anchor");
			break;
		}
		if (anchors.size() == 1) {
			const uint count = CountFarmFields(farm);
			const std::vector<TileIndex> lost = FarmFieldsLostWith(anchors[0]);
			checks.Expect(lost.size() == count, "the last anchor does not take the whole block");
			const CommandCost ret = Command<Commands::ClearArea>::Do(DoCommandFlag::Execute, anchors[0], anchors[0], false);
			checks.Expect(ret.Succeeded() && ret.GetCost() == _price[Price::ClearIndustry] * static_cast<int64_t>(count), "not a field price for each field");
			break;
		}
		Command<Commands::ClearArea>::Do(DoCommandFlag::Execute, anchors[0], anchors[0], false);
	}
	if (protected_type) {
		checks.Note("last of its type");
		checks.Expect(farm->prod_level != PRODLEVEL_CLOSURE && std::ranges::all_of(Rates(farm), [](uint8_t rate) { return rate == 1; }), "protected farm not kept at rate 1");
	} else {
		checks.Expect(farm->prod_level == PRODLEVEL_CLOSURE, "farm with no fields not closing");
	}
	return checks.Result();
}

CaseResult CaseR3Last(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	farm->ctlflags.Set(IndustryControlFlag::NoClosure);
	{
		ActAs acting(kit.company);
		for (uint step = 0; step < 400 && CountFarmFields(farm) > 0; step++) {
			const std::vector<TileIndex> anchors = AnchorsOf(farm);
			if (anchors.empty()) break;
			Command<Commands::ClearArea>::Do(DoCommandFlag::Execute, anchors[0], anchors[0], false);
		}
	}
	checks.Expect(CountFarmFields(farm) == 0, "fields left");
	checks.Expect(farm->prod_level != PRODLEVEL_CLOSURE, "a farm that may not close is closing");
	checks.Expect(std::ranges::all_of(Rates(farm), [](uint8_t rate) { return rate == 1; }), "rates not 1");
	checks.Expect(farm->farm_size > 0, "size 0");
	FarmMonthlyTry(farm);
	checks.Expect(CountFarmFields(farm) > 0, "no replanting");
	checks.Note(fmt::format("replanted {}", CountFarmFields(farm)));
	return checks.Result();
}

CaseResult CaseR4(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	const TileIndex rim = RimField(farm);
	if (rim == INVALID_TILE) return {CaseState::Fail, "no rim field"};
	const uint had = CountFarmFields(farm);
	CommandCost ret;
	{
		ActAs acting(kit.company);
		ret = Command<Commands::BuildObject>::Do(DoCommandFlag::Execute, rim, OBJECT_OWNED_LAND, 0);
	}
	if (!checks.Built(ret, "buy land")) return checks.Result();
	checks.Expect(ret.GetCost() > _price[Price::ClearIndustry], "not the land's price on top of a field price");
	checks.Expect(CountFarmFields(farm) == had - 1, "count not one less");
	return checks.Result();
}

CaseResult CaseR5(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	const TileIndex rim = RimField(farm);
	if (rim == INVALID_TILE) return {CaseState::Fail, "no rim field"};
	ActAs acting(kit.company);
	checks.Refused(Command<Commands::BuildRail>::Do({}, rim, kit.rail, TRACK_X, BuildRailTrackFlags::None), STR_ERROR_FARM_FIELD_IN_THE_WAY, "rail");
	checks.Refused(Command<Commands::BuildRoad>::Do({}, rim, ROAD_X, kit.road, DRD_NONE, TownID::Invalid(), BuildRoadFlags::None), STR_ERROR_FARM_FIELD_IN_THE_WAY, "road");
	checks.Refused(Command<Commands::BuildCanal>::Do({}, rim, rim, WaterClass::Canal, false), STR_ERROR_FARM_FIELD_IN_THE_WAY, "canal");
	checks.Refused(Command<Commands::TerraformLand>::Do({}, rim, SLOPE_N, true), STR_ERROR_FARM_FIELD_IN_THE_WAY, "terraform");
	checks.Refused(Command<Commands::PlantTree>::Do({}, rim, rim, TREE_INVALID, 1, false), INVALID_STRING_ID, "tree");
	return checks.Result();
}

CaseResult CaseR6(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	const TileIndex rim = RimField(farm);
	if (rim == INVALID_TILE) return {CaseState::Fail, "no rim field"};
	ActAs acting(kit.company);
	checks.Refused(Command<Commands::LandscapeClear>::Do({}, rim), STR_ERROR_FARM_FIELD_IN_THE_WAY, "demolish without the bulldozer's flag");
	return checks.Result();
}

/** A straight run along x across the farm's fields between two tiles of open land, at most 12 long, as start and end. */
std::optional<std::pair<TileIndex, TileIndex>> SpanOverFields(const Industry *i)
{
	for (const TileIndex field : FieldsOf(i)) {
		const TileIndex start = TileAddXY(field, -1, 0);
		if (!IsTileType(start, TileType::Clear) || !IsTileFlat(start)) continue;
		for (int length = 2; length <= 12; length++) {
			const TileIndex end = TileAddXY(field, length - 1, 0);
			if (!IsValidTile(end)) break;
			if (IsTileType(end, TileType::Fields)) continue;
			if (!IsTileType(end, TileType::Clear) || !IsTileFlat(end) || TileHeight(end) != TileHeight(start)) break;
			return std::make_pair(start, end);
		}
	}
	return std::nullopt;
}

CaseResult CaseR7(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	const std::optional<std::pair<TileIndex, TileIndex>> span = SpanOverFields(farm);
	if (!span.has_value()) return SkipCase("no flat span over fields");
	const auto [start, end] = *span;
	ActAs acting(kit.company);
	checks.Refused(Command<Commands::BuildBridge>::Do({}, end, start, TransportType::Rail, GetPlainBridgeType(GetTunnelBridgeLength(start, end)), kit.rail, BuildBridgeFlags::None), STR_ERROR_FARM_FIELD_IN_THE_WAY, "bridge over fields");
	std::vector<TileIndex> orphaned;
	for (TileIndex tile = TileAddXY(start, 1, 0); tile != end; tile = TileAddXY(tile, 1, 0)) {
		if (!IsTileType(tile, TileType::Fields)) continue;
		SetIndustryIndexOfField(tile, IndustryID::Invalid());
		orphaned.push_back(tile);
	}
	checks.Built(Command<Commands::BuildBridge>::Do({}, end, start, TransportType::Rail, GetPlainBridgeType(GetTunnelBridgeLength(start, end)), kit.rail, BuildBridgeFlags::None), "bridge over orphan fields");
	for (const TileIndex tile : orphaned) SetIndustryIndexOfField(tile, farm->index);
	return checks.Result();
}

CaseResult CaseR9(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	const TileIndex rim = RimField(farm);
	if (rim == INVALID_TILE) return {CaseState::Fail, "no rim field"};
	{
		AutoRestoreBackup current(_current_company, OWNER_TOWN);
		checks.Expect(TownMayTakeField(rim), "town may not take a rim field");
	}
	{
		ActAs acting(kit.company);
		checks.Expect(!TownMayTakeField(rim), "a company's site test, such as founding a town, takes a rim field");
	}
	const std::vector<uint8_t> before = Rates(farm);
	const uint had = CountFarmFields(farm);
	checks.Built(ClearAs(OWNER_TOWN, rim, {}), "town test");
	checks.Built(ClearAs(OWNER_TOWN, rim, DoCommandFlag::Execute), "town");
	checks.Expect(CountFarmFields(farm) == had - 1, "count not one less");
	checks.Expect(RatesScaled(before, Rates(farm), had, had - 1), "rates not scaled");
	return checks.Result();
}

CaseResult CaseR10(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	const std::optional<Neck> made = MakeNeck(farm, 2);
	if (!made.has_value()) return SkipCase("no neck");
	const TileIndex neck = made->tile;
	const TileIndex beside = BehindSite(farm, made->depth, made->across + 1);
	const TileArea house(neck, beside);
	{
		AutoRestoreBackup current(_current_company, OWNER_TOWN);
		checks.Expect(TownMayTakeField(neck) && TownMayTakeField(beside), "a tile of a neck 2 wide cuts alone");
		checks.Refused(WorksMayTakeFields(house), STR_ERROR_FARM_FIELD_IN_THE_WAY, "a town house that cuts fields off");
	}
	{
		ActAs acting(kit.company);
		checks.Refused(WorksMayTakeFields(house), STR_ERROR_FARM_FIELD_IN_THE_WAY, "a company house over fields");
	}
	{
		AutoRestoreBackup current(_current_company, OWNER_DEITY);
		checks.Built(WorksMayTakeFields(house), "a script's house that cuts fields off");
	}
	if (GetTileMaxZ(neck) == GetTileMaxZ(beside)) {
		AutoRestoreBackup current(_current_company, OWNER_TOWN);
		const Town *town = ClosestTownFromTile(neck, UINT_MAX);
		const CommandCost ret = CanBuildHouseHere(house, town->index, GetTileMaxZ(neck), CanBuildHouseHereFlag::IgnoreRoadTypes);
		checks.Refused(ret, STR_ERROR_FARM_FIELD_IN_THE_WAY, "a house over both");
	} else {
		checks.Note("neck on a slope, house check not run");
	}
	const uint had = CountFarmFields(farm);
	checks.Built(ClearAs(OWNER_TOWN, neck, DoCommandFlag::Execute), "the first tile alone");
	checks.Refused(ClearAs(OWNER_TOWN, beside, DoCommandFlag::Execute), STR_ERROR_FARM_FIELD_IN_THE_WAY, "the second once it cuts alone");
	checks.Expect(CountFarmFields(farm) == had - 1, "the town took more than the first tile");
	return checks.Result();
}

/** The first enabled 2x2 house type, or #INVALID_HOUSE_ID. */
HouseID BigHouseType()
{
	for (const HouseSpec &hs : HouseSpec::Specs()) {
		if (hs.enabled && hs.building_flags.Test(BuildingFlag::Size2x2) && !IsPeepContainerHouse(hs.Index())) return hs.Index();
	}
	return INVALID_HOUSE_ID;
}

/** A level 2x2 of @p i's fields whose south tile is an outer corner of its block, so clearing the four in house order cuts that tile off last. One a town can take, if any. */
std::optional<TileArea> OuterCorner(const Industry *i)
{
	const auto own = [&](TileIndex tile) { return IsValidTile(tile) && IsLivingField(tile) && GetIndustryIndexOfField(tile) == i->index; };
	AutoRestoreBackup current(_current_company, OWNER_TOWN);
	std::optional<TileArea> first;
	for (const TileIndex corner : FieldsOf(i)) {
		const TileIndex north = AddTileIndexDiffCWrap(corner, {-1, -1});
		if (north == INVALID_TILE || own(AddTileIndexDiffCWrap(corner, {1, 0})) || own(AddTileIndexDiffCWrap(corner, {0, 1}))) continue;
		const TileArea area(north, 2, 2);
		const int z = GetTileMaxZ(corner);
		if (!AllTiles(area, [&](TileIndex tile) { return own(tile) && GetTileMaxZ(tile) == z && !IsSteepSlope(GetTileSlope(tile)); })) continue;
		if (!first.has_value()) first = area;
		if (WorksMayTakeFields(area).Succeeded()) return area;
	}
	return first;
}

CaseResult CaseR10Corner(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	const HouseID house = BigHouseType();
	if (house == INVALID_HOUSE_ID) return SkipCase("no 2x2 house type");
	const std::optional<TileArea> corner = OuterCorner(farm);
	if (!corner.has_value()) return SkipCase("no level outer corner of 2x2 fields");
	Checks checks;
	checks.Note(fmt::format("corner {}x{}", TileX(corner->tile), TileY(corner->tile)));
	Town *town = ClosestTownFromTile(corner->tile, UINT_MAX);
	const int z = GetTileMaxZ(corner->tile);
	const CanBuildHouseHereFlags flags{CanBuildHouseHereFlag::IgnoreRoadTypes};
	{
		ActAs acting(kit.company);
		checks.Refused(CanBuildHouseHere(*corner, town->index, z, flags), STR_ERROR_FARM_FIELD_IN_THE_WAY, "a company house over fields");
	}
	AutoRestoreBackup current(_current_company, OWNER_TOWN);
	if (!checks.Built(CanBuildHouseHere(*corner, town->index, z, flags), "a town house over the corner")) return checks.Result();
	const uint had = CountFarmFields(farm);
	BuildTownHouse(town, corner->tile, HouseSpec::Get(house), house, Random(), true, false);
	checks.Expect(AllTiles(*corner, [](TileIndex tile) { return IsTileType(tile, TileType::House); }), "house not built");
	checks.Expect(CountFarmFields(farm) == had - 4, "the house took other than its 4 fields");
	return checks.Result();
}

CaseResult CaseR12(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	const std::optional<Neck> made = MakeNeck(farm);
	if (!made.has_value()) return SkipCase("no neck");
	const TileIndex neck = made->tile;
	const uint had = CountFarmFields(farm);
	const DoCommandFlags build{DoCommandFlag::Execute, DoCommandFlag::Auto, DoCommandFlag::NoWater, DoCommandFlag::Town};
	{
		AutoRestoreBackup current(_current_company, OWNER_TOWN);
		checks.Expect(!TownMayTakeField(neck), "a town may take a neck");
	}
	checks.Refused(ClearAs(OWNER_TOWN, neck, {}), STR_ERROR_FARM_FIELD_IN_THE_WAY, "town test");
	checks.Refused(ClearAs(OWNER_TOWN, neck, build), STR_ERROR_FARM_FIELD_IN_THE_WAY, "town build");
	checks.Expect(CountFarmFields(farm) == had, "the town took fields");
	return checks.Result();
}

CaseResult CaseR11(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	const TileIndex rim = RimField(farm);
	if (rim == INVALID_TILE) return {CaseState::Fail, "no rim field"};
	for (Industry::ProducedCargo &p : farm->Produced()) {
		if (IsValidCargoType(p.cargo)) p.history[LAST_MONTH].transported = 1;
	}
	{
		AutoRestoreBackup current(_current_company, OWNER_TOWN);
		checks.Expect(!TownMayTakeField(rim), "town may take a served farm's field");
	}
	{
		AutoRestoreBackup current(_current_company, OWNER_DEITY);
		checks.Expect(!TownMayTakeField(rim), "a script founds a town on a served farm's field its growth will not take");
	}
	checks.Refused(ClearAs(OWNER_TOWN, rim, {}), STR_ERROR_FARM_FIELD_IN_THE_WAY, "town test");
	checks.Refused(ClearAs(OWNER_TOWN, rim, DoCommandFlag::Execute), STR_ERROR_FARM_FIELD_IN_THE_WAY, "town");
	return checks.Result();
}

/** Clears a neck as @p owner and expects the cut-off fields lost with loss scaling at the flat price. */
CaseResult ClearNeckAs(Kit &kit, Owner owner)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	const std::optional<Neck> made = MakeNeck(farm);
	if (!made.has_value()) return SkipCase("no neck");
	const TileIndex neck = made->tile;
	const uint lost = static_cast<uint>(FarmFieldsLostWith(neck).size());
	const uint had = CountFarmFields(farm);
	const std::vector<uint8_t> before = Rates(farm);
	const CommandCost ret = ClearAs(owner, neck, DoCommandFlag::Execute);
	if (!checks.Built(ret, "clear")) return checks.Result();
	checks.Expect(ret.GetCost() == _price[Price::ClearFields], "not the flat price");
	/* The cleared line spans the box, so a field past the neck has no other way to the farm. */
	checks.Expect(!IsLivingField(made->past), "a field past the neck still living");
	checks.Expect(CountFarmFields(farm) == had - lost, "cut-off fields not lost");
	checks.Expect(RatesScaled(before, Rates(farm), had, had - lost), "rates not scaled");
	checks.Note(fmt::format("lost {}", lost));
	return checks.Result();
}

CaseResult CaseR13(Kit &kit)
{
	return ClearNeckAs(kit, OWNER_WATER);
}

CaseResult CaseR15(Kit &kit)
{
	return ClearNeckAs(kit, OWNER_DEITY);
}

CaseResult CaseR14(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	const TileIndex rim = RimField(farm);
	if (rim == INVALID_TILE) return {CaseState::Fail, "no rim field"};
	checks.Refused(ClearAs(OWNER_NONE, rim, DoCommandFlag::Execute), STR_ERROR_FARM_FIELD_IN_THE_WAY, "disaster");
	checks.Expect(IsLivingField(rim), "field gone");
	return checks.Result();
}

CaseResult CaseR17(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	const TileIndex rim = RimField(farm);
	if (rim == INVALID_TILE) return {CaseState::Fail, "no rim field"};
	if (worldgen::IndustryRegionError(rim, kit.farm, false) != INVALID_STRING_ID) return SkipCase("the rim is out of the farm type's region");
	CommandCost ret;
	checks.Expect(Kit::Found(kit.farm, rim, ret, false) == nullptr, "industry founded on a field");
	checks.Refused(ret, STR_ERROR_FARM_FIELD_IN_THE_WAY, "industry on a field");
	const auto [w, h] = LayoutSize(kit.farm);
	bool tried = false;
	for (const DiagDirection side : EnumRange(DiagDirection::End)) {
		const TileIndexDiffC step = TileIndexDiffCByDiagDir(side);
		const TileIndex beside = TileAddXY(rim, step.x * (step.x < 0 ? static_cast<int>(w) : 1), step.y * (step.y < 0 ? static_cast<int>(h) : 1));
		if (!IsValidTile(beside)) continue;
		const TileArea site(beside, w, h);
		if (!AllTiles(site, IsOpenGround)) continue;
		if (worldgen::IndustryRegionError(beside, kit.farm, false) != INVALID_STRING_ID) continue;
		tried = true;
		checks.Expect(Kit::Found(kit.farm, beside, ret, false) == nullptr, "industry founded with a field in its ring");
		checks.Refused(ret, STR_ERROR_FARM_FIELD_IN_THE_WAY, "industry beside a field");
		break;
	}
	if (!tried) checks.Note("no open site beside the rim");
	return checks.Result();
}

CaseResult CaseR18(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	const TileIndex rim = RimField(farm);
	if (rim == INVALID_TILE) return {CaseState::Fail, "no rim field"};
	SetIndustryIndexOfField(rim, IndustryID::Invalid());
	const CommandCost ret = ClearAs(kit.company, rim, {});
	if (!checks.Built(ret, "clear an orphan")) return checks.Result();
	checks.Expect(ret.GetCost() == _price[Price::ClearFields], "not today's price");
	return checks.Result();
}

/** Multiplies every rate of @p farm by @p scale quarters, to at least 1, and sets its size from the new rates, as `peeps_setrate` does. */
void ScaleRates(Industry *farm, uint scale)
{
	for (Industry::ProducedCargo &p : farm->Produced()) {
		if (IsValidCargoType(p.cargo)) p.rate = ClampTo<uint8_t>(std::max<uint>(1, p.rate * scale / 4));
	}
	farm->farm_size = FarmSizeFromRates(farm);
}

CaseResult CaseR22(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	const uint had = CountFarmFields(farm);
	ScaleRates(farm, 6);
	FarmMonthlyTry(farm);
	checks.Note(fmt::format("fields {} to {} size {}", had, CountFarmFields(farm), farm->farm_size));
	checks.Expect(CountFarmFields(farm) > had, "planted nothing");
	checks.Expect(I6Holds(farm), "I6");
	return checks.Result();
}

CaseResult CaseR24(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	/* Canals on the open land beside the block, its ring aside, leave most fields no open land beside them, so letting one of them go would close grass in. */
	TileArea ring = farm->location;
	ring.Expand(1);
	uint canals = 0;
	{
		ActAs acting(kit.company);
		for (const TileIndex field : FieldsOf(farm)) {
			for (const DiagDirection side : {DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW}) {
				const TileIndex near = AddTileIndexDiffCWrap(field, TileIndexDiffCByDiagDir(side));
				if (near == INVALID_TILE || ring.Contains(near) || !(IsTileType(near, TileType::Clear) || IsTileType(near, TileType::Trees))) continue;
				if (Command<Commands::BuildCanal>::Do(DoCommandFlag::Execute, near, near, WaterClass::Canal, false).Succeeded()) canals++;
			}
		}
	}
	uint walled = 0;
	for (const TileIndex field : FieldsOf(farm)) {
		walled += std::ranges::none_of(std::array{DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW}, [&](DiagDirection side) {
			const TileIndex near = AddTileIndexDiffCWrap(field, TileIndexDiffCByDiagDir(side));
			return near != INVALID_TILE && !IsTileType(near, TileType::Fields) && !IsTileType(near, TileType::Water) && !IsTileType(near, TileType::Industry);
		});
	}
	checks.Note(fmt::format("canals {} walled fields {}", canals, walled));
	ScaleRates(farm, 2);
	const std::vector<uint8_t> rates = Rates(farm);
	for (uint month = 0; month < 24; month++) {
		FarmMonthlyTry(farm);
		checks.Expect(Rates(farm) == rates, "rates moved while letting go");
		checks.Expect(I6Holds(farm) || month == 0, "I6");
		checks.Expect(!FarmClosedLand(farm).has_value(), "let go a field that closes grass in");
	}
	checks.Note(fmt::format("fields {} size {}", CountFarmFields(farm), farm->farm_size));
	checks.Expect(CountFarmFields(farm) == farm->farm_size, "did not settle at its size");
	return checks.Result();
}

CaseResult CaseR25(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	TileIndex stray = INVALID_TILE;
	for (int depth = FARM_REACH - 1; depth > 4 && stray == INVALID_TILE; depth--) {
		const TileIndex tile = BehindSite(farm, depth);
		if (!IsTileType(tile, TileType::Clear)) continue;
		TileArea around(tile, 1, 1);
		around.Expand(1);
		if (AllTiles(around, [](TileIndex near) { return !IsTileType(near, TileType::Fields); })) stray = tile;
	}
	if (stray == INVALID_TILE) return SkipCase("no open tile away from the block");
	MakeField(stray, 0, farm->index);
	const uint had = CountFarmFields(farm);
	const std::vector<uint8_t> before = Rates(farm);
	FarmMonthlyTry(farm);
	checks.Expect(!IsLivingField(stray), "stray field kept");
	checks.Expect(RatesScaled(before, Rates(farm), had, had - 1), "rates not scaled for the stray");
	return checks.Result();
}

CaseResult CaseR26(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	const IndustryID id = farm->index;
	const TileArea box = FarmBox(farm);
	TileIndex building = farm->location.tile;
	for (const TileIndex part : farm->location) {
		if (farm->TileBelongsToIndustry(part)) {
			building = part;
			break;
		}
	}
	{
		AutoRestoreBackup mode(_game_mode, GameMode::Editor);
		AutoRestoreBackup owner(_current_company, OWNER_NONE);
		checks.Built(Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, building), "editor demolish");
	}
	checks.Expect(!Industry::IsValidID(id), "farm still standing");
	checks.Expect(AllTiles(box, [&](TileIndex tile) { return !IsTileType(tile, TileType::Fields) || GetIndustryIndexOfField(tile) != id; }), "fields of the closed farm left living");
	return checks.Result();
}

CaseResult CaseR27(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	const TileIndex rim = RimField(farm);
	if (rim == INVALID_TILE) return {CaseState::Fail, "no rim field"};
	{
		ActAs acting(kit.company);
		checks.Refused(Command<Commands::TerraformLand>::Do({}, rim, SLOPE_N, true), STR_ERROR_FARM_FIELD_IN_THE_WAY, "company terraform");
	}
	for (const Owner owner : {OWNER_TOWN, OWNER_DEITY}) {
		AutoRestoreBackup current(_current_company, owner);
		checks.Refused(Command<Commands::TerraformLand>::Do({}, rim, SLOPE_N, true), STR_ERROR_FARM_FIELD_IN_THE_WAY, owner == OWNER_TOWN ? "town terraform" : "script terraform");
	}
	return checks.Result();
}

/** Drags as the company across both tiles of a 2-wide neck: one loss for the farm, the same price in test and execute, every field past it gone. */
CaseResult CaseR28Neck(Kit &kit, Checks &checks)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	const std::optional<Neck> made = MakeNeck(farm, 2);
	if (!made.has_value()) return SkipCase("no neck");
	const TileIndex start = made->tile;
	const TileIndex end = BehindSite(farm, made->depth, made->across + 1);
	ActAs acting(kit.company);
	const std::vector<FarmDragLoss> losses = FarmDragLosses(end, start, false);
	if (!checks.Expect(losses.size() == 1 && losses[0].farm == farm->index, "not one loss for the farm")) return checks.Result();
	const FarmDragLoss &loss = losses[0];
	const std::span<const TileIndex> cut_off = loss.CutOff();
	checks.Expect(loss.dragged == 2, "not both neck tiles dragged");
	checks.Expect(std::ranges::find(cut_off, made->past) != cut_off.end(), "the field past the neck not cut off");
	const uint had = CountFarmFields(farm);
	const uint lost = static_cast<uint>(loss.lost.size());
	const std::vector<uint8_t> before = Rates(farm);
	const CommandCost test = Command<Commands::ClearArea>::Do({}, end, start, false);
	const CommandCost ret = Command<Commands::ClearArea>::Do(DoCommandFlag::Execute, end, start, false);
	if (!checks.Built(test, "drag test") || !checks.Built(ret, "drag")) return checks.Result();
	checks.Note(fmt::format("lost {} cut off {} test {} exec {}", lost, cut_off.size(), test.GetCost(), ret.GetCost()));
	checks.Expect(test.GetCost() == ret.GetCost(), "test and execute priced apart");
	checks.Expect(ret.GetCost() == loss.Price() && loss.Price() == _price[Price::ClearIndustry] * static_cast<int64_t>(lost), "not a field price for each field lost");
	checks.Expect(CountFarmFields(farm) == had - lost, "count not down by the loss");
	checks.Expect(!IsLivingField(made->past), "the field past the neck still living");
	checks.Expect(RatesScaled(before, Rates(farm), had, had - lost), "rates not scaled once for the whole loss");
	return checks.Result();
}

/** Buys as the company the land from a 2-wide neck out to the deepest fields: the corridor estimate's land and farm lines add up to the buy's price. */
CaseResult CaseR28Buy(Kit &kit, Checks &checks)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	const std::optional<Neck> made = MakeNeck(farm, 2);
	if (!made.has_value()) return SkipCase("no neck");
	AutoRestoreBackup permitted(_settings_game.construction.purchase_land_permitted, static_cast<uint8_t>(2));
	const TileIndex start = made->tile;
	const TileIndex end = BehindSite(farm, DepthBehind(farm, made->past), made->across + 1);
	ActAs acting(kit.company);
	const PeepCorridorDrag drag = EstimatePeepCorridor(start, end, false, kit.company);
	if (!checks.Expect(drag.farms.size() == 1 && drag.farms[0].farm == farm->index, "estimate has not one farm line")) return checks.Result();
	const FarmDragLoss &loss = drag.farms[0];
	const uint had = CountFarmFields(farm);
	const uint lost = static_cast<uint>(loss.lost.size());
	const CommandCost test = Command<Commands::PurchaseLandArea>::Do({}, end, start, false);
	const CommandCost ret = Command<Commands::PurchaseLandArea>::Do(DoCommandFlag::Execute, end, start, false);
	if (!checks.Built(test, "buy test") || !checks.Built(ret, "buy")) return checks.Result();
	checks.Note(fmt::format("dragged {} lost {} land {} farm {} exec {}", loss.dragged, lost, drag.open_price, loss.Price(), ret.GetCost()));
	checks.Expect(test.GetCost() == ret.GetCost(), "test and execute priced apart");
	checks.Expect(drag.open_price + loss.Price() == ret.GetCost(), "estimate lines do not add up to the buy");
	checks.Expect(CountFarmFields(farm) == had - lost, "count not down by the loss");
	return checks.Result();
}

/** Drags both neck tiles with a clear limit of 1: the test prices the loss the first tile takes, and the tile the limit leaves is cut off with it. */
CaseResult CaseR28Limit(Kit &kit, Checks &checks)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	const std::optional<Neck> made = MakeNeck(farm, 2);
	if (!made.has_value()) return SkipCase("no neck");
	const TileIndex start = made->tile;
	const TileIndex end = BehindSite(farm, made->depth, made->across + 1);
	ActAs acting(kit.company);
	AutoRestoreBackup limit(Company::Get(kit.company)->clear_limit, static_cast<uint32_t>(1 << 16));
	const std::vector<FarmDragLoss> losses = FarmDragLosses(end, start, false);
	if (!checks.Expect(losses.size() == 1, "not one loss for the farm")) return checks.Result();
	const CommandCost test = Command<Commands::ClearArea>::Do({}, end, start, false);
	const CommandCost ret = Command<Commands::ClearArea>::Do(DoCommandFlag::Execute, end, start, false);
	if (!checks.Built(test, "drag test") || !checks.Built(ret, "drag")) return checks.Result();
	checks.Note(fmt::format("test {} exec {}", test.GetCost(), ret.GetCost()));
	checks.Expect(test.GetCost() == ret.GetCost() && ret.GetCost() == losses[0].Price(), "test and execute priced apart at the limit");
	checks.Expect(!IsLivingField(start) && !IsLivingField(end), "a neck tile still living");
	return checks.Result();
}

/** A drag over @p farm's buildings and fields that reaches a building tile of the farm before its fields with @p buildings_first, else a field first. */
std::optional<std::pair<TileIndex, TileIndex>> FarmsteadDrag(const Industry *farm, bool buildings_first)
{
	const auto is_building = [&](TileIndex tile) { return IsTileType(tile, TileType::Industry) && Industry::GetByTile(tile) == farm; };
	for (const TileIndex building : farm->location) {
		if (!is_building(building)) continue;
		for (const TileIndex field : FieldsOf(farm)) {
			for (OrthogonalOrDiagonalTileIterator iter(field, building, false); *iter != INVALID_TILE; ++iter) {
				if (is_building(*iter)) {
					if (buildings_first) return std::pair{field, building};
					break;
				}
				if (GetLivingFarm(*iter) == farm) {
					if (!buildings_first) return std::pair{field, building};
					break;
				}
			}
		}
	}
	return std::nullopt;
}

/** Drags as the company with the magic bulldozer over a farm's buildings and fields, buildings or fields first: no crash, test prices the execute, nothing of the farm left. */
CaseResult CaseR28Razed(Kit &kit, Checks &checks, bool buildings_first)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	const std::optional<std::pair<TileIndex, TileIndex>> found = FarmsteadDrag(farm, buildings_first);
	if (!found.has_value()) return SkipCase(buildings_first ? "no drag meets the buildings first" : "no drag meets a field first");
	const auto [end, start] = *found;
	const IndustryID id = farm->index;
	const std::vector<TileIndex> fields = FieldsOf(farm);
	ActAs acting(kit.company);
	AutoRestoreBackup cheat(_cheats.magic_bulldozer.value, true);
	const std::vector<FarmDragLoss> losses = FarmDragLosses(end, start, false);
	checks.Expect(losses.size() == (buildings_first ? 0u : 1u), buildings_first ? "a loss for a farm the drag closes first" : "not one loss for the farm");
	const CommandCost test = Command<Commands::ClearArea>::Do({}, end, start, false);
	const CommandCost ret = Command<Commands::ClearArea>::Do(DoCommandFlag::Execute, end, start, false);
	if (!checks.Built(test, "drag test") || !checks.Built(ret, "drag")) return checks.Result();
	checks.Note(fmt::format("{} test {} exec {}", buildings_first ? "buildings first" : "field first", test.GetCost(), ret.GetCost()));
	checks.Expect(test.GetCost() == ret.GetCost(), "test and execute priced apart");
	checks.Expect(!Industry::IsValidID(id), "farm still standing");
	checks.Expect(std::ranges::none_of(fields, [&](TileIndex tile) { return IsTileType(tile, TileType::Fields) && GetIndustryIndexOfField(tile) == id; }), "fields of the razed farm left living");
	return checks.Result();
}

CaseResult CaseR28(Kit &kit)
{
	std::string details;
	const std::array<std::pair<std::string_view, std::function<CaseResult(Checks &)>>, 5> parts{{
		{"neck", [&](Checks &checks) { return CaseR28Neck(kit, checks); }},
		{"buy", [&](Checks &checks) { return CaseR28Buy(kit, checks); }},
		{"limit", [&](Checks &checks) { return CaseR28Limit(kit, checks); }},
		{"razed", [&](Checks &checks) { return CaseR28Razed(kit, checks, true); }},
		{"field first", [&](Checks &checks) { return CaseR28Razed(kit, checks, false); }},
	}};
	for (const auto &[name, part] : parts) {
		Checks checks;
		const CaseResult result = part(checks);
		if (result.state == CaseState::Fail) return {result.state, fmt::format("{}: {}", name, result.detail)};
		fmt::format_to(std::back_inserter(details), "{}{}{}: {}", details.empty() ? "" : " ", name, result.state == CaseState::Skip ? " skipped" : "", result.detail);
	}
	return {CaseState::Ok, details};
}

CaseResult CaseR30(Kit &kit)
{
	Industry *farm = kit.FreshFarm(kit.farm);
	if (farm == nullptr) return {CaseState::Fail, kit.error};
	Checks checks;
	const IndustryTileLayout &layout = GetIndustrySpec(kit.farm)->layouts[CASE_SITE];
	const auto [w, h] = LayoutSize(kit.farm);
	const TileIndex centre = TileAddXY(farm->location.tile, farm->location.w / 2, farm->location.h / 2);
	for (int depth = 12; depth <= FARM_REACH + 8; depth++) {
		const TileIndex tile = BehindSite(farm, depth);
		if (!IsValidTile(tile) || !IsValidTile(TileAddXY(tile, w + 1, h + 1))) continue;
		TileArea site(tile, w, h);
		site.Expand(1);
		if (!AllTiles(site, IsOpenGround)) continue;
		const DiagDirection toward = FarmFaceToward(TileArea(tile, w, h), centre);
		const std::optional<DiagDirection> front = PickFarmFront(tile, layout, centre, FarmRoomNeeded(kit.farm, CASE_SITE));
		checks.Note(fmt::format("site {}x{} toward {} picked {}", TileX(tile), TileY(tile), to_underlying(toward), front.has_value() ? to_underlying(*front) : 9));
		checks.Expect(!front.has_value() || *front != toward, "front faces another farm's fields");
		return checks.Result();
	}
	return SkipCase("no open site behind the farm");
}

/** Founds a farm on a lot after @p fixture builds on the land behind its would-be front, and checks planting split no open land. */
CaseResult FoundAfter(Kit &kit, const std::function<bool(TileIndex lot, DiagDirection back)> &fixture, std::string_view kind)
{
	const std::optional<TileIndex> lot = kit.Lot(kit.farm);
	if (!lot.has_value()) return SkipCase("no lot");
	const TileArea site(*lot, LayoutSize(kit.farm).first, LayoutSize(kit.farm).second);
	const Town *town = ClosestTownFromTile(*lot, UINT_MAX);
	const DiagDirection back = ReverseDiagDir(FarmFaceToward(site, town->xy));
	Checks checks;
	if (!fixture(*lot, back)) return {CaseState::Fail, fmt::format("{} not built: {}", kind, kit.error)};
	FoundChecked(checks, kit.farm, *lot);
	return checks.Result();
}

CaseResult CaseR32(Kit &kit)
{
	return FoundAfter(kit, [&](TileIndex lot, DiagDirection back) {
		const TileArea site(lot, LayoutSize(kit.farm).first, LayoutSize(kit.farm).second);
		ActAs acting(kit.company);
		return Command<Commands::BuildObject>::Do(DoCommandFlag::Execute, Behind(site, back, 5, 0), OBJECT_OWNED_LAND, 0).Succeeded();
	}, "owned land");
}

CaseResult CaseR33(Kit &kit)
{
	return FoundAfter(kit, [&](TileIndex lot, DiagDirection back) {
		const TileArea site(lot, LayoutSize(kit.farm).first, LayoutSize(kit.farm).second);
		ActAs acting(kit.company);
		/* A pond ring 7 across, 6 to 12 behind the farm, open on its near side for 2 tiles: the land inside is reached through that neck only. */
		Kit::Level(TileArea(Behind(site, back, 6, -3), Behind(site, back, 12, 3)));
		for (int depth = 6; depth <= 12; depth++) {
			for (int across = -3; across <= 3; across++) {
				const bool border = depth == 6 || depth == 12 || across == -3 || across == 3;
				const bool neck = depth == 6 && (across == 0 || across == 1);
				if (!border || neck) continue;
				const TileIndex tile = Behind(site, back, depth, across);
				const CommandCost ret = Command<Commands::BuildCanal>::Do(DoCommandFlag::Execute, tile, tile, WaterClass::Canal, false);
				if (ret.Failed()) {
					kit.error = fmt::format("{} at {},{}", ErrorText(ret), TileX(tile), TileY(tile));
					return false;
				}
			}
		}
		return true;
	}, "canal ring");
}

CaseResult CaseR34(Kit &kit)
{
	return FoundAfter(kit, [&](TileIndex lot, DiagDirection back) {
		const TileArea site(lot, LayoutSize(kit.farm).first, LayoutSize(kit.farm).second);
		ActAs acting(kit.company);
		const RoadBits bits = DiagDirToAxis(back) == Axis::X ? ROAD_Y : ROAD_X;
		for (int across = -FARM_REACH; across <= FARM_REACH; across++) {
			const TileIndex tile = Behind(site, back, 6, across);
			if (!IsValidTile(tile)) continue;
			Command<Commands::BuildRoad>::Do(DoCommandFlag::Execute, tile, bits, kit.road, DRD_NONE, TownID::Invalid(), BuildRoadFlags::None);
		}
		return true;
	}, "road");
}

struct FarmCase {
	std::string_view name;
	CaseFn fn;
};

constexpr FarmCase FARM_CASES[] = {
	{"R19", CaseR19},
	{"mixed", CaseMixed},
	{"edge", CaseEdge},
	{"R20", CaseR20},
	{"R21", CaseR21},
	{"R23", CaseR23},
	{"R1", CaseR1},
	{"R2", CaseR2},
	{"R29", CaseR29},
	{"R3", CaseR3Last},
	{"R4", CaseR4},
	{"R5", CaseR5},
	{"R6", CaseR6},
	{"R7", CaseR7},
	{"R8", [](Kit &) { return SkipCase("a tunnel reads no tile between its portals"); }},
	{"R9", CaseR9},
	{"R10", CaseR10},
	{"R10corner", CaseR10Corner},
	{"R11", CaseR11},
	{"R12", CaseR12},
	{"R13", CaseR13},
	{"R14", CaseR14},
	{"R15", CaseR15},
	{"R16", [](Kit &) { return SkipCase("run 'peeps_farm check' on a map generated with public roads"); }},
	{"R17", CaseR17},
	{"R18", CaseR18},
	{"R22", CaseR22},
	{"R24", CaseR24},
	{"R25", CaseR25},
	{"R26", CaseR26},
	{"R27", CaseR27},
	{"R28", CaseR28},
	{"R30", CaseR30},
	{"R31", [](Kit &) { return SkipCase("map creation places objects on clear land only, run 'peeps_farm check' on a generated map"); }},
	{"R32", CaseR32},
	{"R33", CaseR33},
	{"R34", CaseR34},
};

/** Picks the company, the farm types, road and rail, or tells what is missing. */
std::string PickKinds(Kit &kit)
{
	kit.company = TestCompany();
	Company::Get(kit.company)->money = 1'000'000'000;
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		const IndustrySpec *spec = GetIndustrySpec(type);
		if (!spec->enabled || spec->layouts.empty() || spec->behaviour.Test(IndustryBehaviour::BuiltOnWater) || IsPeepStoreType(type)) continue;
		if (IsFieldFarmType(type)) {
			if (MadeCargos(type) == 1 && kit.farm == IT_INVALID) kit.farm = type;
			if (MadeCargos(type) > 1 && kit.mixed == IT_INVALID) kit.mixed = type;
		}
	}
	if (kit.farm == IT_INVALID) kit.farm = kit.mixed;
	if (kit.farm == IT_INVALID) return "no field farm type";
	for (uint i = 0; i < ROADTYPE_END; i++) {
		const RoadType rt = static_cast<RoadType>(i);
		if (RoadTypeIsRoad(rt) && HasRoadTypeAvail(kit.company, rt)) {
			kit.road = rt;
			break;
		}
	}
	kit.rail = TestRailType(kit.company);
	if (kit.road == INVALID_ROADTYPE || kit.rail == INVALID_RAILTYPE) return "no road or rail type";
	return {};
}

/** The invariant problems over the whole map not in @p known, which then holds them too, so each is told once, by the row that made it. */
std::vector<std::string> NewProblems(std::set<std::string> &known)
{
	std::vector<std::string> fresh;
	for (std::string &problem : FarmCheckProblems()) {
		if (known.insert(problem).second) fresh.push_back(std::move(problem));
	}
	return fresh;
}

} // namespace

/** Prints the field invariants over the whole map, one line each, then a summary (farm_check). */
void RunFarmCheck()
{
	const std::vector<std::string> problems = FarmCheckProblems();
	for (size_t k = 0; k < std::min<size_t>(problems.size(), 20); k++) IConsolePrint(CC_WARNING, "farm,check,{}", problems[k]);
	uint farms = 0;
	for (const Industry *i : Industry::Iterate()) {
		if (IsFieldFarm(i)) farms++;
	}
	IConsolePrint(problems.empty() ? CC_INFO : CC_ERROR, "farm,check,{},{} problems,{} farms", problems.empty() ? "ok" : "BROKEN", problems.size(), farms);
}

/** Runs the scenes of the farm fields blueprint, or the one named @p only, each printing its result and the map's invariants after it. */
void RunFarmCases(std::string_view only)
{
	Kit kit;
	const std::string missing = PickKinds(kit);
	if (!missing.empty()) {
		IConsolePrint(CC_ERROR, "farm,cases,BROKEN,{}", missing);
		return;
	}
	IConsolePrint(CC_INFO, "farm,cases,farm {},mixed {}", kit.farm, kit.mixed == IT_INVALID ? -1 : static_cast<int>(kit.mixed));
	AutoRestoreBackup per_town(_settings_game.economy.multiple_industry_per_town, true);
	_enclosed_farm = IndustryID::Invalid();
	std::set<std::string> known;
	const size_t before = NewProblems(known).size();
	if (before > 0) IConsolePrint(CC_WARNING, "farm,cases,{} problems on the map before the rows, not counted", before);
	static constexpr std::string_view STATES[] = {"ok", "FAIL", "skip"};
	uint failed = 0;
	for (const FarmCase &row : FARM_CASES) {
		if (!only.empty() && row.name != only) continue;
		CaseResult result = row.fn(kit);
		const std::vector<std::string> fresh = NewProblems(known);
		if (!fresh.empty()) {
			result.state = CaseState::Fail;
			result.detail += fmt::format(" check broken {}: {}", fresh.size(), fresh.front());
		}
		if (result.state == CaseState::Fail) failed++;
		IConsolePrint(result.state == CaseState::Fail ? CC_ERROR : CC_INFO, "farm,case,{},{},{}", row.name, STATES[to_underlying(result.state)], result.detail);
	}
	IConsolePrint(failed == 0 ? CC_INFO : CC_ERROR, "farm,cases,{},{} failed", failed == 0 ? "ok" : "BROKEN", failed);
}
