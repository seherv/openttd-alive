/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_reach_console.cpp The hidden peeps_reach test command: one check per case row of the freight reach blueprint, run through the real
 * commands on free lots of the map, and the scan of a generated map (DESIGN.md Freight reach of a stop).
 */

#include "../stdafx.h"
#include "peep.h"
#include "peep_console.h"
#include "peep_council.h"
#include "peep_internal.h"
#include "peep_linked.h"
#include "peep_orders.h"
#include "peep_town.h"
#include "peep_world.h"
#include "../airport.h"
#include "../airport_modular.h"
#include "../articulated_vehicles.h"
#include "../cargomonitor.h"
#include "../cargoroute.h"
#include "../bridge_map.h"
#include "../cargotype.h"
#include "../command_func.h"
#include "../company_base.h"
#include "../company_cmd.h"
#include "../company_func.h"
#include "../console_func.h"
#include "../date_func.h"
#include "../core/backup_type.hpp"
#include "../core/format.hpp"
#include "../core/random_func.hpp"
#include "../debug_desync.h"
#include "../depot_map.h"
#include "../economy_func.h"
#include "../engine_base.h"
#include "../engine_func.h"
#include "../house.h"
#include "../industry.h"
#include "../industry_cmd.h"
#include "../industry_map.h"
#include "../industry_sizes.h"
#include "../industrytype.h"
#include "../landscape_cmd.h"
#include "../map_func.h"
#include "../newgrf_airport.h"
#include "../newgrf_object.h"
#include "../newgrf_roadstop.h"
#include "../newgrf_station.h"
#include "../object_cmd.h"
#include "../object_type.h"
#include "../order_base.h"
#include "../order_cmd.h"
#include "../rail.h"
#include "../rail_cmd.h"
#include "../road.h"
#include "../road_cmd.h"
#include "../road_func.h"
#include "../script/api/script_tile.hpp"
#include "../script/api/script_tilelist.hpp"
#include "../script/squirrel.hpp"
#include "../settings_type.h"
#include "../water_map.h"
#include "../slope_func.h"
#include "../station_base.h"
#include "../station_cmd.h"
#include "../station_func.h"
#include "../station_map.h"
#include "../strings_func.h"
#include "../terraform_cmd.h"
#include "../tile_map.h"
#include "../town.h"
#include "../town_cmd.h"
#include "../train_cmd.h"
#include "../vehicle_base.h"
#include "../vehicle_cmd.h"
#include "../water_cmd.h"
#include "../worldgen/industry_regions.h"
#include "../table/strings.h"

#include <algorithm>
#include <algorithm>
#include <array>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../safeguards.h"

extern bool _ignore_industry_restrictions;

namespace {

enum class RowState : uint8_t { Ok, Fail, Skip };

struct Row {
	RowState state = RowState::Ok;
	std::string detail;
};

Row Skip(std::string why)
{
	return {RowState::Skip, std::move(why)};
}

Row Fail(std::string why)
{
	return {RowState::Fail, std::move(why)};
}

/** The checks of one row that did not hold, and notes printed beside the result. */
struct Checks {
	std::vector<std::string> failed;
	std::string notes;

	bool Expect(bool holds, std::string_view what)
	{
		if (!holds) this->failed.emplace_back(what);
		return holds;
	}

	bool Built(const CommandCost &ret, std::string_view what)
	{
		if (ret.Succeeded()) return true;
		this->failed.push_back(fmt::format("{} refused: {}", what, ErrorText(ret)));
		return false;
	}

	/** Expects @p ret to fail with @p error, naming what it did instead. */
	void Refused(const CommandCost &ret, StringID error, std::string_view what)
	{
		if (ret.Succeeded()) {
			this->failed.push_back(fmt::format("{} allowed", what));
		} else if (ret.GetErrorMessage() != error) {
			this->failed.push_back(fmt::format("{} refused for another reason: {}", what, ErrorText(ret)));
		}
	}

	void Note(std::string_view note)
	{
		if (!this->notes.empty()) this->notes += ", ";
		this->notes += note;
	}

	Row Result() const
	{
		if (this->failed.empty()) return {RowState::Ok, this->notes};
		std::string text;
		for (const std::string &what : this->failed) {
			if (!text.empty()) text += "; ";
			text += what;
		}
		if (!this->notes.empty()) text += fmt::format(" ({})", this->notes);
		return {RowState::Fail, text};
	}
};

/** The width and height of the first layout of @p type. */
std::pair<uint, uint> LayoutSize(IndustryType type)
{
	uint w = 0;
	uint h = 0;
	for (const IndustryTileLayoutTile &part : GetIndustrySpec(type)->layouts[0]) {
		w = std::max<uint>(w, part.ti.x + 1);
		h = std::max<uint>(h, part.ti.y + 1);
	}
	return {w, h};
}

/** A tile of the first layout of @p type at its largest x when @p east, else at its smallest, so the tile past it along x lies outside. */
TileIndexDiffC LayoutEdge(IndustryType type, bool east)
{
	const auto &layout = GetIndustrySpec(type)->layouts[0];
	const auto edge = std::ranges::max_element(layout, [&](const IndustryTileLayoutTile &a, const IndustryTileLayoutTile &b) { return east ? a.ti.x < b.ti.x : a.ti.x > b.ti.x; });
	return edge->ti;
}

TileIndex Offset(TileIndex tile, TileIndexDiffC diff, int dx = 0, int dy = 0)
{
	return TileAddXY(tile, diff.x + dx, diff.y + dy);
}

bool Makes(const IndustrySpec *spec, CargoType cargo)
{
	return IsValidCargoType(cargo) && std::ranges::find(spec->produced_cargo, cargo) != spec->produced_cargo.end();
}

bool Takes(const IndustrySpec *spec, CargoType cargo)
{
	return IsValidCargoType(cargo) && std::ranges::find(spec->accepts_cargo, cargo) != spec->accepts_cargo.end();
}

bool TakesAny(const IndustrySpec *spec)
{
	return std::ranges::any_of(spec->accepts_cargo, [](CargoType cargo) { return IsValidCargoType(cargo); });
}

bool MakesAny(const IndustrySpec *spec)
{
	return std::ranges::any_of(spec->produced_cargo, [](CargoType cargo) { return IsValidCargoType(cargo); });
}

Station *StationAt(TileIndex tile)
{
	return IsTileType(tile, TileType::Station) ? Station::GetByTile(tile) : nullptr;
}

/** Whether @p st lists @p industry among the industries it delivers to. */
bool Lists(const Station *st, IndustryID industry)
{
	return std::ranges::any_of(st->industries_near, [&](const IndustryListEntry &entry) { return entry.industry->index == industry; });
}

/** Whether @p industry lists @p st among the stations it reaches. */
bool Near(const Industry *industry, const Station *st)
{
	return std::ranges::find(industry->stations_near, st) != industry->stations_near.end();
}

bool ReachesIndustry(const Station *st, const Industry *industry)
{
	for (const TileIndex tile : industry->location) {
		if (industry->TileBelongsToIndustry(tile) && StationReachesIndustryTile(st, tile)) return true;
	}
	return false;
}

/** The 3 by 3 tiles round @p tile, clipped to the map. */
TileArea Around(TileIndex tile)
{
	TileArea area(tile, 1, 1);
	area.Expand(1);
	return area;
}

uint NearestTownCentre(TileIndex tile)
{
	uint nearest = UINT_MAX;
	for (const Town *t : Town::Iterate()) nearest = std::min(nearest, DistanceManhattan(t->xy, tile));
	return nearest;
}

/** The cargos but passengers whose acceptance differs between @p preview and @p built, as `name preview/built`. Passengers count by the walk zone, which the preview reads elsewhere. */
std::string AcceptanceDifference(const CargoArray &preview, const CargoArray &built)
{
	std::string text;
	for (CargoType cargo{}; cargo < NUM_CARGO; cargo++) {
		if (cargo == PeepCargo() || preview[cargo] == built[cargo]) continue;
		if (!text.empty()) text += ", ";
		text += fmt::format("{} {}/{}", GetString(CargoSpec::Get(cargo)->name), preview[cargo], built[cargo]);
	}
	return text;
}

/** What the rows share: the company that builds, the cargos and industry types they use, the lots taken, and the fixtures later rows read. */
struct Kit {
	CompanyID company = CompanyID::Invalid();
	CargoType veg = INVALID_CARGO;
	CargoType coal = INVALID_CARGO;
	CargoType mail = INVALID_CARGO;
	IndustryType greenhouse = IT_INVALID;
	IndustryType grocery = IT_INVALID;
	IndustryType cafe = IT_INVALID;
	IndustryType mine = IT_INVALID;
	IndustryType plant = IT_INVALID;
	IndustryType sand_pit = IT_INVALID;
	RoadType road = INVALID_ROADTYPE;
	RailType rail = INVALID_RAILTYPE;
	std::vector<TileArea> taken;
	uint scan = 0;
	std::string error;

	TileIndex r1_lot = INVALID_TILE;
	StationID r1_stop = StationID::Invalid();
	IndustryID r1_grocery = IndustryID::Invalid();
	uint r1_mail = 0;
	StationID r2_stop = StationID::Invalid();
	TileIndex r2_house = INVALID_TILE;
	StationID r4_stop = StationID::Invalid();
	IndustryID r4_plant = IndustryID::Invalid();
	StationID r5_stop = StationID::Invalid();
	IndustryID r5_mine = IndustryID::Invalid();
	StationID r7_quay = StationID::Invalid();
	TileIndex r9_lot = INVALID_TILE;
	IndustryID r9_greenhouse = IndustryID::Invalid();
	StationID t3_stop = StationID::Invalid();
	IndustryID t3_greenhouse = IndustryID::Invalid();
	IndustryID t3_grocery = IndustryID::Invalid();
	StationID t4_stop = StationID::Invalid();
	TileIndex t4_lot = INVALID_TILE;
	IndustryID t4_greenhouse = IndustryID::Invalid();
	TileIndex f5_ring = INVALID_TILE;

	/**
	 * Whether @p around holds only clear land or trees with no bridge or industry ring, and the edge of @p lot climbs at most one level above the
	 * sea. Generated maps scatter trees over the land, and #Level clears them. A @p rough lot takes a climb of 3, for a fixture too long to find a
	 * flat lot.
	 */
	static bool LotIsFree(const TileArea &around, const TileArea &lot, bool rough)
	{
		for (const TileIndex tile : around) {
			const bool open = IsTileType(tile, TileType::Clear) || IsTileType(tile, TileType::Trees);
			if (!open || IsBridgeAbove(tile) || InIndustryRing(tile)) return false;
		}
		TileArea edge = lot;
		edge.Expand(1);
		uint low = UINT_MAX;
		uint high = 0;
		for (const TileIndex tile : edge) {
			low = std::min(low, TileHeight(tile));
			high = std::max(high, TileHeight(tile));
		}
		return low >= 1 && high - low <= (rough ? 3u : 1u);
	}

	/** Levels @p lot and the ring round it as the editor does, trees cleared first, and tells whether every lot tile came out flat and clear. */
	static bool Level(const TileArea &lot)
	{
		TileArea edge = lot;
		edge.Expand(1);
		{
			AutoRestoreBackup mode(_game_mode, GameMode::Editor);
			AutoRestoreBackup owner(_current_company, OWNER_NONE);
			for (const TileIndex tile : edge) {
				if (IsTileType(tile, TileType::Trees)) Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, tile);
			}
			Command<Commands::LevelLand>::Do(DoCommandFlag::Execute, TileAddXY(edge.tile, edge.w, edge.h), edge.tile, false, LevelMode::Level);
		}
		const uint z = TileHeight(lot.tile);
		for (const TileIndex tile : lot) {
			if (!IsTileType(tile, TileType::Clear) || !IsTileFlat(tile) || TileHeight(tile) != z) return false;
		}
		return true;
	}

	/** The north tile of a flat, clear @p w by @p h lot, at least 3 tiles from anything built and 7 from every other lot, that @p fits. See #LotIsFree for @p rough. */
	std::optional<TileIndex> Lot(uint w, uint h, const std::function<bool(TileIndex)> &fits = {}, bool rough = false)
	{
		static constexpr uint STEP = 5;
		static constexpr uint EDGE = 16;
		const uint across = (Map::SizeX() - 2 * EDGE) / STEP;
		for (;; this->scan++) {
			const uint x = EDGE + (this->scan % across) * STEP;
			const uint y = EDGE + (this->scan / across) * STEP;
			if (y + h + EDGE >= Map::SizeY()) return std::nullopt;
			if (x + w + EDGE >= Map::SizeX()) continue;
			const TileIndex origin = TileXY(x, y);
			const TileArea lot(origin, w, h);
			TileArea around = lot;
			around.Expand(3);
			if (std::ranges::any_of(this->taken, [&](const TileArea &other) { return other.Intersects(around); })) continue;
			if (!LotIsFree(around, lot, rough)) continue;
			if (fits && !fits(origin)) continue;
			this->taken.push_back(around);
			if (!Level(lot)) continue;
			this->scan++;
			return origin;
		}
	}

	/** Founds @p type at @p tile as the editor does, finished, a store for its nearest town. */
	Industry *Found(IndustryType type, TileIndex tile)
	{
		AutoRestoreBackup mode(_game_mode, GameMode::Editor);
		AutoRestoreBackup ignore(_ignore_industry_restrictions, true);
		AutoRestoreBackup owner(_current_company, OWNER_NONE);
		Industry *industry = nullptr;
		CommandCost ret;
		if (IsPeepStoreType(type)) {
			ret = BuildTownStore(ClosestTownFromTile(tile, UINT_MAX), type, tile, false, true, DoCommandFlags{DoCommandFlag::Execute});
			if (ret.Succeeded() && IsTileType(tile, TileType::Industry)) industry = Industry::GetByTile(tile);
		} else {
			const uint32_t seed = Random();
			ret = BuildMapGenerationIndustry(tile, type, 0, seed, GB(seed, 0, 16), DoCommandFlags{DoCommandFlag::Execute}, &industry);
		}
		if (industry == nullptr) {
			this->error = fmt::format("{} at {}x{} not founded: {}", GetString(GetIndustrySpec(type)->name), TileX(tile), TileY(tile), ret.Failed() ? ErrorText(ret) : "nothing built");
			return nullptr;
		}
		for (const TileIndex part : industry->location) {
			if (industry->TileBelongsToIndustry(part)) SetIndustryCompleted(part);
		}
		return industry;
	}

	/** Places the first one-tile house that fits on @p tile as the editor does. */
	bool House(TileIndex tile)
	{
		AutoRestoreBackup mode(_game_mode, GameMode::Editor);
		AutoRestoreBackup owner(_current_company, OWNER_NONE);
		for (const HouseSpec &spec : HouseSpec::Specs()) {
			if (!spec.enabled || !spec.building_flags.Test(BuildingFlag::Size1x1)) continue;
			if (Command<Commands::PlaceHouse>::Do(DoCommandFlag::Execute, tile, spec.Index(), false, TownID::Invalid(), false).Succeeded()) return true;
		}
		this->error = fmt::format("no house fits at {}x{}", TileX(tile), TileY(tile));
		return false;
	}

	/** Clears @p tile as the editor does, which takes a whole industry down. */
	static CommandCost Clear(TileIndex tile)
	{
		AutoRestoreBackup mode(_game_mode, GameMode::Editor);
		AutoRestoreBackup owner(_current_company, OWNER_NONE);
		return Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, tile);
	}

	/** A one-tile truck bay facing north-east, built by @p as for the industry on @p for_tile. */
	CommandCost BayAs(CompanyID as, TileIndex tile, TileIndex for_tile, StationID join = StationID::Invalid())
	{
		ActAs acting(as);
		return Command<Commands::BuildRoadStop>::Do(DoCommandFlag::Execute, tile, 1, 1, RoadStopType::Truck, false, DiagDirection::NE, this->road, ROADSTOP_CLASS_DFLT, 0, join, false, for_tile);
	}

	CommandCost Bay(TileIndex tile, TileIndex for_tile, StationID join = StationID::Invalid())
	{
		return this->BayAs(this->company, tile, for_tile, join);
	}

	/** A one-track platform of @p length along @p axis, built for the industry on @p for_tile. */
	CommandCost Platform(TileIndex tile, Axis axis, uint8_t length, TileIndex for_tile, StationID join = StationID::Invalid())
	{
		ActAs acting(this->company);
		return Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, tile, this->rail, axis, 1, length, STAT_CLASS_DFLT, 0, join, false, for_tile);
	}
};

/* R: what a stop reaches. */

Row RowR1(Kit &kit)
{
	const std::optional<TileIndex> lot = kit.Lot(5, 2);
	if (!lot.has_value()) return Skip("no lot");
	const Industry *grocery = kit.Found(kit.grocery, *lot);
	const Industry *cafe = grocery != nullptr ? kit.Found(kit.cafe, TileAddXY(*lot, 4, 0)) : nullptr;
	if (cafe == nullptr) return Fail(kit.error);
	const TileIndex bay = TileAddXY(*lot, 1, 0);
	Checks checks;
	if (!checks.Built(kit.Bay(bay, *lot), "bay")) return checks.Result();
	const Station *st = StationAt(bay);
	kit.r1_lot = *lot;
	kit.r1_stop = st->index;
	kit.r1_grocery = grocery->index;
	kit.r1_mail = IsValidCargoType(kit.mail) ? GetAcceptanceAroundStation(st).first[kit.mail] : 0;
	checks.Expect(StationReachesIndustryTile(st, *lot), "grocery 1 away not reached");
	checks.Expect(Lists(st, grocery->index) && Near(grocery, st), "grocery missing from the lists");
	checks.Expect(!Lists(st, cafe->index) && !Near(cafe, st), "cafe 3 away listed");
	checks.Expect(!IsPeepTakerOff(st->index, kit.veg, grocery->index), "grocery vegetables off");
	checks.Expect(st->goods[kit.veg].status.Test(GoodsEntry::State::Acceptance), "stop does not accept vegetables");
	return checks.Result();
}

Row RowR2(Kit &kit)
{
	const std::optional<TileIndex> lot = kit.Lot(4, 4);
	if (!lot.has_value()) return Skip("no lot");
	const TileIndex house = TileAddXY(*lot, 0, 3);
	if (!kit.House(house)) return Fail(kit.error);
	const Industry *grocery = kit.Found(kit.grocery, TileAddXY(*lot, 2, 0));
	const Industry *cafe = grocery != nullptr ? kit.Found(kit.cafe, TileAddXY(*lot, 3, 0)) : nullptr;
	if (cafe == nullptr) return Fail(kit.error);
	Checks checks;
	if (!checks.Built(kit.Bay(*lot, INVALID_TILE), "bay")) return checks.Result();
	const Station *st = StationAt(*lot);
	kit.r2_stop = st->index;
	kit.r2_house = house;
	checks.Expect(!ReachesIndustry(st, grocery) && !Lists(st, grocery->index) && !Near(grocery, st), "grocery 2 away reached");
	checks.Expect(!ReachesIndustry(st, cafe) && !Lists(st, cafe->index) && !Near(cafe, st), "cafe 3 away reached");
	checks.Expect(st->TileIsInCatchment(house), "house 3 away out of the catchment");
	const Town *t = Town::GetByTile(house);
	checks.Expect(std::ranges::find(t->stations_near, st) != t->stations_near.end(), "town does not list the stop");
	return checks.Result();
}

Row RowR3(Kit &kit)
{
	const Station *st = Station::GetIfValid(kit.r2_stop);
	if (st == nullptr || !IsValidCargoType(kit.mail)) return Skip("R2 built nothing or no mail cargo");
	if (kit.r1_mail == 0) return Skip("stores take no mail, nothing to drop out");
	const uint house_mail = GetAcceptanceAroundTiles(kit.r2_house, 1, 1, 0).first[kit.mail];
	const uint stop_mail = GetAcceptanceAroundStation(st).first[kit.mail];
	Checks checks;
	checks.Note(fmt::format("stop {} house {} store stop {}", stop_mail, house_mail, kit.r1_mail));
	checks.Expect(stop_mail == house_mail, "stores 2 away still add mail");
	return checks.Result();
}

Row RowR4(Kit &kit)
{
	const auto [pw, ph] = LayoutSize(kit.plant);
	const std::optional<TileIndex> lot = kit.Lot(pw + 6, ph + 1);
	if (!lot.has_value()) return Skip("no lot");
	const Industry *plant = kit.Found(kit.plant, *lot);
	if (plant == nullptr) return Fail(kit.error);
	const TileArea platform(TileAddXY(*lot, pw - 1, ph), 6, 1);
	Checks checks;
	if (!checks.Built(kit.Platform(platform.tile, Axis::X, 6, plant->location.tile), "platform")) return checks.Result();
	const Station *st = StationAt(platform.tile);
	kit.r4_stop = st->index;
	kit.r4_plant = plant->index;
	uint wrong = 0;
	for (const TileIndex tile : plant->location) {
		if (!plant->TileBelongsToIndustry(tile)) continue;
		bool expected = false;
		for (const TileIndex part : platform) expected |= DistanceMax(part, tile) <= 1;
		if (StationReachesIndustryTile(st, tile) != expected) wrong++;
	}
	checks.Expect(wrong == 0, fmt::format("{} plant tiles reached wrongly", wrong));
	checks.Expect(Lists(st, plant->index) && Near(plant, st), "plant missing from the lists");
	checks.Expect(!IsPeepTakerOff(st->index, kit.coal, plant->index), "plant coal off");
	return checks.Result();
}

Row RowR5(Kit &kit)
{
	const auto [mw, mh] = LayoutSize(kit.mine);
	const std::optional<TileIndex> lot = kit.Lot(mw + 11, mh);
	if (!lot.has_value()) return Skip("no lot");
	const Industry *mine = kit.Found(kit.mine, *lot);
	if (mine == nullptr) return Fail(kit.error);
	const TileIndex bay = Offset(*lot, LayoutEdge(kit.mine, true), 1);
	const TileIndex platform = TileAddXY(*lot, mw + 10, 0);
	Checks checks;
	if (!checks.Built(kit.Bay(bay, mine->location.tile), "bay")) return checks.Result();
	Station *st = StationAt(bay);
	if (!checks.Built(kit.Platform(platform, Axis::X, 1, INVALID_TILE, st->index), "distant platform")) return checks.Result();
	kit.r5_stop = st->index;
	kit.r5_mine = mine->index;
	checks.Expect(StationAt(platform) == st, "platform not joined");
	checks.Expect(st->facilities.Test(StationFacility::Train), "station has no train facility");
	checks.Expect(IndustryFeedsStation(mine, kit.coal, st), "mine coal off");
	AutoRestoreBackup tried(st->goods[kit.coal].last_speed, static_cast<uint8_t>(1));
	checks.Expect(StationTakesGoods(st, kit.coal, mine->exclusive_consumer, Source::Make<SourceType::Industry>(mine->index)), "station does not take the mine's coal");
	return checks.Result();
}

Row RowR6(Kit &kit)
{
	Checks checks;
	StationID airport;
	{
		ActAs acting(kit.company);
		airport = BuildTestAirportNear(TileXY(Map::SizeX() / 2, Map::SizeY() / 2), Map::SizeX() / 2, MODULAR_RUNWAY_MIN_LENGTH, false);
	}
	const Station *st = Station::GetIfValid(airport);
	if (st == nullptr) {
		checks.Note("no modular airport site");
	} else {
		TileArea around = st->airport;
		around.Expand(1);
		std::optional<TileIndex> by_terminal;
		std::optional<TileIndex> by_airside;
		for (const TileIndex tile : around) {
			if (!IsTileType(tile, TileType::Clear) || !IsTileFlat(tile)) continue;
			bool terminal = false;
			bool airside = false;
			for (const TileIndex near : Around(tile)) {
				if (!IsTileType(near, TileType::Station) || GetStationIndex(near) != airport) continue;
				(IsAirsidePieceTile(near) ? airside : terminal) = true;
			}
			if (terminal && !by_terminal.has_value()) by_terminal = tile;
			if (airside && !terminal && !by_airside.has_value()) by_airside = tile;
		}
		const Industry *first = by_terminal.has_value() ? kit.Found(kit.grocery, *by_terminal) : nullptr;
		const Industry *second = by_airside.has_value() ? kit.Found(kit.cafe, *by_airside) : nullptr;
		checks.Expect(first != nullptr, "no store beside a terminal piece");
		if (first != nullptr) checks.Expect(ReachesIndustry(st, first) && Near(first, st), "store beside a terminal piece not reached");
		if (second == nullptr) checks.Note("no clear tile beside airside pieces only");
		if (second != nullptr) checks.Expect(!ReachesIndustry(st, second) && !Near(second, st), "store beside airside pieces only reached");
	}

	for (uint8_t type = 0; type < NEW_AIRPORT_OFFSET; type++) {
		if (type == AT_OILRIG) continue;
		const AirportSpec *spec = AirportSpec::Get(type);
		if (!spec->IsAvailable()) continue;
		const std::optional<TileIndex> lot = kit.Lot(spec->size_x + 1, spec->size_y);
		if (!lot.has_value()) break;
		CommandCost ret;
		{
			ActAs acting(kit.company);
			ret = Command<Commands::BuildAirport>::Do(DoCommandFlag::Execute, *lot, type, 0, StationID::Invalid(), false, INVALID_TILE);
		}
		if (ret.Failed()) {
			checks.Note(fmt::format("classic airport refused: {}", ErrorText(ret)));
			break;
		}
		const Industry *beside = kit.Found(kit.grocery, TileAddXY(*lot, spec->size_x, 0));
		if (beside == nullptr) return Fail(kit.error);
		const Station *classic = StationAt(*lot);
		checks.Expect(ReachesIndustry(classic, beside) && Near(beside, classic), "store beside a classic airport not reached");
		return checks.Result();
	}
	checks.Note("no classic airport");
	if (st == nullptr) return Skip(checks.notes);
	return checks.Result();
}

Row RowR7(Kit &kit)
{
	const std::optional<TileIndex> lot = kit.Lot(6, 4);
	if (!lot.has_value()) return Skip("no lot");
	Checks checks;
	{
		ActAs acting(kit.company);
		if (!checks.Built(Command<Commands::BuildCanal>::Do(DoCommandFlag::Execute, TileAddXY(*lot, 5, 2), TileAddXY(*lot, 0, 2), WaterClass::Canal, false), "canal")) return checks.Result();
	}
	const Industry *by_quay = kit.Found(kit.grocery, TileAddXY(*lot, 3, 0));
	const Industry *by_pier = by_quay != nullptr ? kit.Found(kit.cafe, TileAddXY(*lot, 5, 3)) : nullptr;
	if (by_pier == nullptr) return Fail(kit.error);
	const TileIndex quay = TileAddXY(*lot, 2, 1);
	const TileIndex pier = TileAddXY(*lot, 4, 2);
	{
		ActAs acting(kit.company);
		checks.Built(Command<Commands::BuildDockPieces>::Do(DoCommandFlag::Execute, quay, quay, DockPiece::Quay, DiagDirection::SE, StationID::Invalid(), false, INVALID_TILE), "quay");
		checks.Built(Command<Commands::BuildDockPieces>::Do(DoCommandFlag::Execute, pier, pier, DockPiece::Pier, DiagDirection::SE, StationID::Invalid(), false, INVALID_TILE), "pier");
	}
	if (const Station *st = StationAt(quay); st != nullptr) {
		kit.r7_quay = st->index;
		checks.Expect(ReachesIndustry(st, by_quay) && Near(by_quay, st), "store diagonal to the quay not reached");
	}
	if (const Station *st = StationAt(pier); st != nullptr) checks.Expect(ReachesIndustry(st, by_pier) && Near(by_pier, st), "store beside the pier not reached");

	/* A classic dock needs a coast slope, so it takes the first one on the map with a store site beside it. */
	uint tried = 0;
	for (TileIndex tile{0}; tile < Map::Size() && tried < 40; tile += 7) {
		if (!IsTileType(tile, TileType::Clear) || GetInclinedSlopeDirection(GetTileSlope(tile)) == DiagDirection::Invalid) continue;
		{
			ActAs acting(kit.company);
			if (Command<Commands::BuildDock>::Do({}, tile, NEW_STATION, false, INVALID_TILE).Failed()) continue;
		}
		tried++;
		std::optional<TileIndex> site;
		for (const TileIndex near : Around(tile)) {
			if (IsTileType(near, TileType::Clear) && IsTileFlat(near) && !InIndustryRing(near)) site = near;
		}
		if (!site.has_value()) continue;
		{
			ActAs acting(kit.company);
			if (!checks.Built(Command<Commands::BuildDock>::Do(DoCommandFlag::Execute, tile, NEW_STATION, false, INVALID_TILE), "classic dock")) break;
		}
		const Industry *by_dock = kit.Found(kit.grocery, *site);
		if (by_dock == nullptr) return Fail(kit.error);
		const Station *dock = StationAt(tile);
		checks.Expect(ReachesIndustry(dock, by_dock) && Near(by_dock, dock), "store beside a classic dock not reached");
		return checks.Result();
	}
	checks.Note("no classic dock site");
	return checks.Result();
}

Row RowR8(Kit &)
{
	uint neutral = 0;
	uint lost = 0;
	for (const Industry *industry : Industry::Iterate()) {
		if (industry->neutral_station == nullptr) continue;
		neutral++;
		if (!ReachesIndustry(industry->neutral_station, industry)) lost++;
	}
	if (neutral == 0) return Skip("no neutral station on the map");
	Checks checks;
	checks.Note(fmt::format("{} neutral stations", neutral));
	checks.Expect(lost == 0, fmt::format("{} neutral stations miss their industry", lost));
	return checks.Result();
}

Row RowR9(Kit &kit)
{
	const auto [gw, gh] = LayoutSize(kit.greenhouse);
	const std::optional<TileIndex> lot = kit.Lot(2 + gw, gh);
	if (!lot.has_value()) return Skip("no lot");
	Checks checks;
	if (!checks.Built(kit.Bay(*lot, INVALID_TILE), "bay")) return checks.Result();
	const Industry *greenhouse = kit.Found(kit.greenhouse, TileAddXY(*lot, 2, 0));
	if (greenhouse == nullptr) return Fail(kit.error);
	const Station *st = StationAt(*lot);
	kit.r9_lot = *lot;
	kit.r9_greenhouse = greenhouse->index;
	const std::vector<IndustryID> reached = ReachedIndustries(st);
	checks.Expect(!Near(greenhouse, st) && !ReachesIndustry(st, greenhouse), "greenhouse 2 away reached");
	checks.Expect(std::ranges::find(reached, greenhouse->index) == reached.end(), "greenhouse in the reached set");
	return checks.Result();
}

Row RowR10(Kit &kit)
{
	const std::optional<TileIndex> lot = kit.Lot(3, 1);
	if (!lot.has_value()) return Skip("no lot");
	Checks checks;
	if (!checks.Built(kit.Bay(*lot, INVALID_TILE), "bay")) return checks.Result();
	const TileIndex near = TileAddXY(*lot, 1, 0);
	const TileIndex far = TileAddXY(*lot, 2, 0);
	if (!kit.House(near) || !kit.House(far)) return Fail(kit.error);
	const auto replace = [&](IndustryType type, TileIndex tile) -> const Industry * {
		AutoRestoreBackup owner(_current_company, OWNER_TOWN);
		const CommandCost ret = BuildTownStore(Town::GetByTile(tile), type, tile, true, true, DoCommandFlags{DoCommandFlag::Execute});
		if (ret.Failed()) checks.Built(ret, "store over a house");
		return IsTileType(tile, TileType::Industry) ? Industry::GetByTile(tile) : nullptr;
	};
	const Industry *first = replace(kit.grocery, near);
	const Industry *second = replace(kit.cafe, far);
	if (first == nullptr || second == nullptr) return checks.Result();
	const Station *st = StationAt(*lot);
	checks.Expect(Near(first, st) && Lists(st, first->index), "store over the house 1 away not reached");
	checks.Expect(!Near(second, st) && !Lists(st, second->index), "store over the house 2 away reached");
	return checks.Result();
}

Row RowR11(Kit &kit)
{
	Checks checks;
	uint compared = 0;
	for (const StationID id : {kit.r1_stop, kit.r4_stop, kit.r7_quay}) {
		const Station *st = Station::GetIfValid(id);
		if (st == nullptr) continue;
		compared++;
		const TileIndex north = TileXY(st->rect.left, st->rect.top);
		const CargoArray preview = GetAcceptanceAroundTiles(north, st->rect.right - st->rect.left + 1, st->rect.bottom - st->rect.top + 1, st->GetCatchmentRadius()).first;
		const std::string difference = AcceptanceDifference(preview, GetAcceptanceAroundStation(st).first);
		checks.Expect(difference.empty(), fmt::format("station {} accepts other than its preview: {}", id, difference));
	}
	if (compared == 0) return Skip("R1, R4 and R7 built nothing");
	checks.Note(fmt::format("{} stops", compared));
	return checks.Result();
}

Row RowR12(Kit &kit)
{
	const Industry *grocery = Industry::GetIfValid(kit.r1_grocery);
	const Industry *greenhouse = Industry::GetIfValid(kit.r9_greenhouse);
	if (grocery == nullptr || greenhouse == nullptr) return Skip("R1 or R9 built nothing");
	static constexpr SQInteger RADIUS = 3;
	const TileIndex by_grocery = TileAddXY(kit.r1_lot, 0, 1);
	const TileIndex off_grocery = TileAddXY(kit.r1_lot, 2, 0);
	const TileIndex by_greenhouse = TileAddXY(kit.r9_lot, 1, 0);
	const TileIndex off_greenhouse = kit.r9_lot;
	Checks checks;
	checks.Expect(ScriptTile::GetCargoAcceptance(by_grocery, kit.veg, 1, 1, RADIUS) > 0, "acceptance 1 away is 0");
	checks.Expect(ScriptTile::GetCargoAcceptance(off_grocery, kit.veg, 1, 1, RADIUS) == 0, "acceptance 2 away counts");
	checks.Expect(ScriptTile::GetCargoProduction(by_greenhouse, kit.veg, 1, 1, RADIUS) > 0, "production 1 away is 0");
	checks.Expect(ScriptTile::GetCargoProduction(off_greenhouse, kit.veg, 1, 1, RADIUS) == 0, "production 2 away counts");
	/* Script lists count their memory against a running engine. */
	Squirrel engine("AI");
	ScriptAllocatorScope allocating(&engine);
	{
		const ScriptTileList_IndustryAccepting accepting(grocery->index, RADIUS);
		checks.Expect(accepting.HasItem(by_grocery.base()) && !accepting.HasItem(off_grocery.base()), "IndustryAccepting past 1");
		const ScriptTileList_IndustryProducing producing(greenhouse->index, RADIUS);
		checks.Expect(producing.HasItem(by_greenhouse.base()) && !producing.HasItem(off_greenhouse.base()), "IndustryProducing past 1");
	}
	return checks.Result();
}

Row RowR13(Kit &)
{
	Checks checks;
	const uint out_of_reach = CountStationsOutOfReach();
	checks.Expect(out_of_reach == 0, fmt::format("{} stations listed past reach", out_of_reach));
	return checks.Result();
}

std::vector<std::pair<IndustryID, uint>> NearEntries(const Station *st)
{
	std::vector<std::pair<IndustryID, uint>> entries;
	for (const IndustryListEntry &entry : st->industries_near) entries.emplace_back(entry.industry->index, entry.distance);
	std::ranges::sort(entries);
	return entries;
}

Row RowR14(Kit &kit)
{
	Station *st = Station::GetIfValid(kit.r4_stop);
	if (st == nullptr) return Skip("R4 built nothing");
	const TileIndex north = TileXY(st->rect.left, st->rect.top);
	const TileIndex south = TileXY(st->rect.right, st->rect.bottom);
	const TileIndex far_end = DistanceManhattan(st->xy, north) > DistanceManhattan(st->xy, south) ? north : south;
	Checks checks;
	{
		ActAs acting(kit.company);
		if (!checks.Built(Command<Commands::MoveStationName>::Do(DoCommandFlag::Execute, st->index, far_end), "sign move")) return checks.Result();
	}
	checks.Expect(st->xy == far_end, "sign did not move");
	const auto moved = NearEntries(st);
	st->RecomputeCatchment();
	checks.Expect(moved == NearEntries(st), "industries_near after the sign move differs from a fresh one");
	return checks.Result();
}

Row RowR15(Kit &)
{
	uint lines = 0;
	CheckCaches(true, [&](std::string_view) { lines++; });
	Checks checks;
	checks.Expect(lines == 0, fmt::format("{} cache mismatches", lines));
	return checks.Result();
}

/* T: whom a stop trades for. */

Row RowT1(Kit &kit)
{
	const Station *by_plant = Station::GetIfValid(kit.r4_stop);
	const Station *by_mine = Station::GetIfValid(kit.r5_stop);
	if (by_plant == nullptr || by_mine == nullptr) return Skip("R4 or R5 built nothing");
	Checks checks;
	const auto named = [&](const Station *st, IndustryType type) {
		if (GetIndustrySpec(type)->station_name == STR_UNDEFINED || st->indtype == type) return true;
		for (const Station *other : Station::Iterate()) {
			if (other != st && other->town == st->town && other->indtype == type) return true;
		}
		return false;
	};
	checks.Expect(by_plant->built_for == kit.r4_plant, "platform not built for the plant");
	checks.Expect(by_mine->built_for == kit.r5_mine, "bay not built for the mine");
	checks.Expect(named(by_plant, kit.plant), "platform not named for the plant");
	checks.Expect(named(by_mine, kit.mine), "bay not named for the mine");
	return checks.Result();
}

Row RowT2(Kit &kit)
{
	const std::optional<TileIndex> lot = kit.Lot(3, 1);
	if (!lot.has_value()) return Skip("no lot");
	const Industry *grocery = kit.Found(kit.grocery, *lot);
	const Industry *cafe = grocery != nullptr ? kit.Found(kit.cafe, TileAddXY(*lot, 2, 0)) : nullptr;
	if (cafe == nullptr) return Fail(kit.error);
	Checks checks;
	const TileIndex bay = TileAddXY(*lot, 1, 0);
	if (!checks.Built(kit.Bay(bay, *lot), "bay")) return checks.Result();
	const Station *st = StationAt(bay);
	checks.Expect(st->built_for == grocery->index, "not built for the grocery");
	checks.Expect(!IsPeepTakerOff(st->index, kit.veg, grocery->index) && !IsPeepTakerOff(st->index, kit.veg, cafe->index), "a store's vegetables off");
	return checks.Result();
}

/** The T3 and T4 fixture: a greenhouse, a bay beside it and a grocery past the bay, the bay built for the industry on @p for_greenhouse's side. */
struct GreenhouseBay {
	TileIndex lot = INVALID_TILE;
	const Industry *greenhouse = nullptr;
	const Industry *grocery = nullptr;
	Station *st = nullptr;
};

std::optional<GreenhouseBay> BuildGreenhouseBay(Kit &kit, bool for_greenhouse, Checks &checks, CompanyID as)
{
	const auto [gw, gh] = LayoutSize(kit.greenhouse);
	const std::optional<TileIndex> lot = kit.Lot(gw + 2, gh);
	if (!lot.has_value()) {
		checks.Expect(false, "no lot");
		return std::nullopt;
	}
	GreenhouseBay fixture;
	fixture.lot = *lot;
	fixture.greenhouse = kit.Found(kit.greenhouse, *lot);
	fixture.grocery = fixture.greenhouse != nullptr ? kit.Found(kit.grocery, TileAddXY(*lot, gw + 1, 0)) : nullptr;
	if (!checks.Expect(fixture.grocery != nullptr, kit.error)) return std::nullopt;
	const TileIndex bay = TileAddXY(*lot, gw, 0);
	const TileIndex for_tile = for_greenhouse ? fixture.greenhouse->location.tile : fixture.grocery->location.tile;
	if (!checks.Built(kit.BayAs(as, bay, for_tile), "bay")) return std::nullopt;
	fixture.st = StationAt(bay);
	return fixture;
}

Row RowT3(Kit &kit)
{
	Checks checks;
	const auto fixture = BuildGreenhouseBay(kit, false, checks, kit.company);
	if (!fixture.has_value()) return checks.Result();
	kit.t3_stop = fixture->st->index;
	kit.t3_greenhouse = fixture->greenhouse->index;
	kit.t3_grocery = fixture->grocery->index;
	checks.Note(fmt::format("at {}x{}", TileX(fixture->lot), TileY(fixture->lot)));
	checks.Expect(fixture->st->built_for == fixture->grocery->index, "not built for the grocery");
	checks.Expect(fixture->st->indtype != kit.greenhouse, "named for the greenhouse");
	checks.Expect(!IsPeepTakerOff(fixture->st->index, kit.veg, fixture->grocery->index), "grocery vegetables off");
	checks.Expect(IsPeepSupplierOff(fixture->st->index, kit.veg, fixture->greenhouse->index), "greenhouse vegetables on");
	return checks.Result();
}

Row RowT4(Kit &kit)
{
	Checks checks;
	const auto fixture = BuildGreenhouseBay(kit, true, checks, kit.company);
	if (!fixture.has_value()) return checks.Result();
	kit.t4_stop = fixture->st->index;
	kit.t4_lot = fixture->lot;
	kit.t4_greenhouse = fixture->greenhouse->index;
	const StationID st = fixture->st->index;
	checks.Expect(fixture->st->built_for == fixture->greenhouse->index, "not built for the greenhouse");
	checks.Expect(!IsPeepSupplierOff(st, kit.veg, fixture->greenhouse->index), "greenhouse vegetables off");
	checks.Expect(IsPeepTakerOff(st, kit.veg, fixture->grocery->index), "grocery vegetables on");
	for (const CargoType cargo : GetIndustrySpec(kit.grocery)->accepts_cargo) {
		if (IsValidCargoType(cargo) && cargo != kit.veg) checks.Expect(!IsPeepTakerOff(st, cargo, fixture->grocery->index), "another grocery input off");
	}
	return checks.Result();
}

Row RowT5(Kit &kit)
{
	const auto [mw, mh] = LayoutSize(kit.mine);
	const auto [gw, gh] = LayoutSize(kit.greenhouse);
	/* A tile between the greenhouse and the grocery keeps the greenhouse's ring free. */
	const uint length = std::max(mw, gw + 2);
	const std::optional<TileIndex> lot = kit.Lot(length, mh + 1 + gh);
	if (!lot.has_value()) return Skip("no lot");
	const Industry *mine = kit.Found(kit.mine, *lot);
	const Industry *greenhouse = mine != nullptr ? kit.Found(kit.greenhouse, TileAddXY(*lot, 0, mh + 1)) : nullptr;
	const Industry *grocery = greenhouse != nullptr ? kit.Found(kit.grocery, TileAddXY(*lot, gw + 1, mh + 1)) : nullptr;
	if (grocery == nullptr) return Fail(kit.error);
	Checks checks;
	const TileIndex platform = TileAddXY(*lot, 0, mh);
	if (!checks.Built(kit.Platform(platform, Axis::X, length, mine->location.tile), "platform")) return checks.Result();
	const Station *st = StationAt(platform);
	checks.Expect(st->built_for == mine->index, "not built for the mine");
	checks.Expect(IndustryFeedsStation(mine, kit.coal, st), "mine coal off");
	const bool greenhouse_first = greenhouse->index < grocery->index;
	checks.Note(greenhouse_first ? "greenhouse has the lower index" : "grocery has the lower index");
	checks.Expect(IsPeepSupplierOff(st->index, kit.veg, greenhouse->index) != greenhouse_first, "greenhouse vegetables against the index order");
	checks.Expect(IsPeepTakerOff(st->index, kit.veg, grocery->index) == greenhouse_first, "grocery vegetables against the index order");
	return checks.Result();
}

Row RowT6(Kit &kit)
{
	const auto [gw, gh] = LayoutSize(kit.greenhouse);
	const std::optional<TileIndex> lot = kit.Lot(gw + 3, std::max<uint>(gh, 2));
	if (!lot.has_value()) return Skip("no lot");
	const Industry *greenhouse = kit.Found(kit.greenhouse, *lot);
	const Industry *grocery = greenhouse != nullptr ? kit.Found(kit.grocery, TileAddXY(*lot, gw + 1, 0)) : nullptr;
	if (grocery == nullptr) return Fail(kit.error);
	Checks checks;
	const TileIndex first = TileAddXY(*lot, gw, 0);
	const TileIndex second = TileAddXY(*lot, gw, 1);
	const TileIndex picked = TileAddXY(*lot, gw + 2, 1);
	if (!checks.Built(kit.Bay(first, grocery->location.tile), "grocery bay")) return checks.Result();
	if (!checks.Built(kit.Bay(second, greenhouse->location.tile), "greenhouse bay")) return checks.Result();
	const Station *grocery_stop = StationAt(first);
	const Station *greenhouse_stop = StationAt(second);
	checks.Expect(grocery_stop != greenhouse_stop, "greenhouse bay joined the grocery's");
	if (!checks.Built(kit.Bay(picked, grocery->location.tile, greenhouse_stop->index), "picked join")) return checks.Result();
	checks.Expect(StationAt(picked) == greenhouse_stop, "picked join went elsewhere");
	checks.Expect(IsPeepTakerOff(greenhouse_stop->index, kit.veg, grocery->index), "grocery vegetables on at the greenhouse's station");
	return checks.Result();
}

Row RowT7(Kit &kit)
{
	const auto [gw, gh] = LayoutSize(kit.greenhouse);
	const auto at_edge = [&](TileIndex origin) { return worldgen::IndustryRegionError(TileAddXY(origin, 2, 0), kit.greenhouse) == INVALID_STRING_ID; };
	std::optional<TileIndex> lot;
	{
		worldgen::IndustryRegionScope scope;
		lot = kit.Lot(gw + 2, gh, at_edge);
	}
	if (!lot.has_value()) return Skip("no lot at a town edge");
	const Industry *grocery = kit.Found(kit.grocery, *lot);
	if (grocery == nullptr) return Fail(kit.error);
	Checks checks;
	const TileIndex bay = TileAddXY(*lot, 1, 0);
	const TileIndex site = TileAddXY(*lot, 2, 0);
	if (!checks.Built(kit.Bay(bay, *lot), "bay")) return checks.Result();
	{
		ActAs acting(kit.company);
		if (!checks.Built(Command<Commands::BuildIndustry>::Do(DoCommandFlag::Execute, site, kit.greenhouse, ANY_INDUSTRY_LAYOUT, false, Random()), "funding")) return checks.Result();
	}
	const Industry *greenhouse = Industry::GetByTile(site);
	const Station *st = StationAt(bay);
	checks.Note(fmt::format("{} from the nearest centre", NearestTownCentre(site)));
	checks.Expect(IsPeepSupplierOff(st->index, kit.veg, greenhouse->index), "funded greenhouse's vegetables on");
	checks.Expect(!IsPeepTakerOff(st->index, kit.veg, grocery->index), "grocery vegetables off");
	return checks.Result();
}

/** The supplier of a synthetic network: one product slot, feeding @p stops on network 0. */
PeepLinkedSupplier SyntheticSupplier(uint64_t can_make, std::initializer_list<StationID> stops)
{
	PeepLinkedSupplier supplier{IndustryID::Invalid(), 0, can_make};
	supplier.capacity = can_make;
	supplier.key = can_make;
	supplier.any_stop = true;
	supplier.networks.push_back(LinkGraphID{0});
	for (const StationID stop : stops) supplier.stops.emplace_back(LinkGraphID{0}, stop);
	return supplier;
}

void AddTaker(PeepLinkedNetworks &survey, uint64_t need, std::initializer_list<StationID> stops)
{
	PeepLinkedTaker taker;
	taker.type = PeepTakerType::Tank;
	taker.tank = TileIndex{static_cast<uint32_t>(survey.takers.size())};
	taker.need = need;
	for (const StationID stop : stops) taker.stops.emplace_back(LinkGraphID{0}, stop);
	survey.takers.push_back(std::move(taker));
}

static constexpr uint64_t RATE_ONE = 1ULL << 16;

Row RowT18(Kit &kit)
{
	const Station *st = Station::GetIfValid(kit.t3_stop);
	const Industry *greenhouse = Industry::GetIfValid(kit.t3_greenhouse);
	if (st == nullptr || greenhouse == nullptr) return Skip("T3 built nothing");
	Checks checks;
	checks.Expect(!IndustryFeedsStation(greenhouse, kit.veg, st), "switched-off greenhouse feeds the stop");
	checks.Expect(!StationTakesGoods(st, kit.veg, greenhouse->exclusive_consumer, Source::Make<SourceType::Industry>(greenhouse->index)), "stop takes the switched-off greenhouse's vegetables");
	return checks.Result();
}

Row RowT8(Kit &kit)
{
	const Station *st = Station::GetIfValid(kit.t3_stop);
	if (st == nullptr || !Industry::IsValidID(kit.t3_greenhouse)) return Skip("T3 built nothing");
	Checks checks;
	{
		ActAs acting(kit.company);
		if (!checks.Built(Command<Commands::SetStationSupplier>::Do(DoCommandFlag::Execute, st->index, kit.veg, kit.t3_greenhouse, true), "switch on")) return checks.Result();
	}
	checks.Expect(!IsPeepSupplierOff(st->index, kit.veg, kit.t3_greenhouse), "greenhouse still off");
	checks.Expect(!IsPeepTakerOff(st->index, kit.veg, kit.t3_grocery), "grocery off");
	checks.Expect(IndustryFeedsStation(Industry::Get(kit.t3_greenhouse), kit.veg, st), "greenhouse does not feed the stop");

	PeepLinkedNetworks survey;
	AddTaker(survey, 10 * RATE_ONE, {st->index});
	survey.suppliers.push_back(SyntheticSupplier(10 * RATE_ONE, {st->index}));
	const uint64_t rate = SplitPeepLinkedNeed(survey).front().rate;
	checks.Expect(rate == 0, fmt::format("a supplier sharing the taker's only stop makes {}", rate));
	return checks.Result();
}

Row RowT9(Kit &kit)
{
	const Station *st = Station::GetIfValid(kit.t4_stop);
	if (st == nullptr || !Industry::IsValidID(kit.t4_greenhouse)) return Skip("T4 built nothing");
	const IndustryID gone = kit.t4_greenhouse;
	Checks checks;
	if (!checks.Built(Kit::Clear(kit.t4_lot), "closing the greenhouse")) return checks.Result();
	checks.Expect(!Industry::IsValidID(gone) || Industry::Get(gone)->location.tile != kit.t4_lot, "greenhouse still stands");
	checks.Expect(st->built_for == IndustryID::Invalid(), "built_for kept");
	const auto names = [&](const auto &set) { return std::ranges::any_of(set, [&](const auto &entry) { return std::get<2>(entry) == gone; }); };
	checks.Expect(!names(_peep_world.suppliers_off) && !names(_peep_world.takers_off), "switch entries kept");
	const Industry *reborn = kit.Found(kit.greenhouse, kit.t4_lot);
	if (reborn == nullptr) return Fail(kit.error);
	checks.Note(reborn->index == gone ? "ID reused" : "new ID");
	checks.Expect(st->built_for != reborn->index, "new greenhouse inherits built_for");
	return checks.Result();
}

Row RowT10(Kit &kit)
{
	const auto [gw, gh] = LayoutSize(kit.greenhouse);
	const std::optional<TileIndex> lot = kit.Lot(gw + 3, gh);
	if (!lot.has_value()) return Skip("no lot");
	const Industry *greenhouse = kit.Found(kit.greenhouse, *lot);
	if (greenhouse == nullptr) return Fail(kit.error);
	const IndustryID greenhouse_id = greenhouse->index;
	Checks checks;
	const TileIndex reaching = TileAddXY(*lot, gw, 0);
	const TileIndex past = TileAddXY(*lot, gw + 1, 0);
	if (!checks.Built(kit.Bay(reaching, *lot), "reaching bay")) return checks.Result();
	if (!checks.Built(kit.Bay(past, INVALID_TILE), "second bay")) return checks.Result();
	Station *st = StationAt(reaching);
	checks.Expect(StationAt(past) == st, "second bay not joined");
	{
		ActAs acting(kit.company);
		if (!checks.Built(Command<Commands::RemoveRoadStop>::Do(DoCommandFlag::Execute, reaching, 1, 1, RoadStopType::Truck, false), "removal")) return checks.Result();
	}
	checks.Expect(st->built_for == greenhouse_id, "built_for lost with the reaching part");
	const Industry *grocery = kit.Found(kit.grocery, TileAddXY(*lot, gw + 2, 0));
	if (grocery == nullptr) return Fail(kit.error);
	checks.Expect(!IsPeepTakerOff(st->index, kit.veg, grocery->index), "grocery vegetables off while the greenhouse is out of reach");

	/* T19: the part comes back. */
	if (!checks.Built(kit.Bay(reaching, *lot), "rebuilt bay")) return checks.Result();
	checks.Expect(StationAt(reaching) == st, "rebuilt bay not joined");
	checks.Expect(st->built_for == greenhouse_id, "built_for not restored");
	checks.Expect(!IsPeepSupplierOff(st->index, kit.veg, greenhouse_id), "greenhouse vegetables off");
	checks.Expect(IsPeepTakerOff(st->index, kit.veg, grocery->index), "grocery vegetables still on");
	return checks.Result();
}

Row RowT11(Kit &kit)
{
	const std::optional<TileIndex> lot = kit.Lot(3, 1);
	if (!lot.has_value()) return Skip("no lot");
	const Industry *cafe = kit.Found(kit.cafe, *lot);
	const Industry *grocery = cafe != nullptr ? kit.Found(kit.grocery, TileAddXY(*lot, 2, 0)) : nullptr;
	if (grocery == nullptr) return Fail(kit.error);
	Checks checks;
	const TileIndex bay = TileAddXY(*lot, 1, 0);
	if (!checks.Built(kit.Bay(bay, INVALID_TILE), "bay")) return checks.Result();
	const IndustryID lowest = std::min(cafe->index, grocery->index);
	const IndustryID highest = std::max(cafe->index, grocery->index);
	checks.Expect(StationAt(bay)->built_for == lowest, "not built for the lowest index");

	/* T16: the tile the command names no longer holds a reached industry, or holds another one. */
	const TileArea part(bay, 1, 1);
	checks.Expect(ResolvePartFor(part, true, TileAddXY(*lot, 0, 3)) == lowest, "a tile with no industry does not fall back to the lowest index");
	checks.Expect(ResolvePartFor(part, true, Industry::Get(highest)->location.tile) == highest, "the industry on the tile is not taken");
	checks.Expect(ResolvePartFor(part, false, *lot) == IndustryID::Invalid(), "a part with no catchment is built for an industry");
	return checks.Result();
}

Row RowT12(Kit &kit)
{
	const std::optional<TileIndex> lot = kit.Lot(1, 1);
	if (!lot.has_value()) return Skip("no lot");
	Checks checks;
	if (!checks.Built(kit.Bay(*lot, INVALID_TILE), "bay")) return checks.Result();
	checks.Expect(StationAt(*lot)->built_for == IndustryID::Invalid(), "built for an industry");
	return checks.Result();
}

Row RowT13(Kit &kit)
{
	const auto [gw, gh] = LayoutSize(kit.greenhouse);
	const std::optional<TileIndex> lot = kit.Lot(std::max<uint>(gw + 1, 4), 2 + gh);
	if (!lot.has_value()) return Skip("no lot");
	Checks checks;
	const TileIndex street = TileAddXY(*lot, 2, 0);
	if (!checks.Built(kit.Bay(street, INVALID_TILE), "street bay")) return checks.Result();
	const Industry *grocery = kit.Found(kit.grocery, TileAddXY(*lot, 3, 0));
	const Industry *greenhouse = grocery != nullptr ? kit.Found(kit.greenhouse, TileAddXY(*lot, 0, 2)) : nullptr;
	if (greenhouse == nullptr) return Fail(kit.error);
	const TileIndex beside = TileAddXY(*lot, gw, 1);
	if (!checks.Built(kit.Bay(beside, greenhouse->location.tile), "greenhouse bay")) return checks.Result();
	const Station *first = StationAt(street);
	checks.Expect(StationAt(beside) != first, "greenhouse bay joined the street bay");
	checks.Expect(!IsPeepTakerOff(first->index, kit.veg, grocery->index), "grocery vegetables off at the street bay");
	return checks.Result();
}

Row RowT14(Kit &kit)
{
	const auto [gw, gh] = LayoutSize(kit.greenhouse);
	const std::optional<TileIndex> lot = kit.Lot(std::max<uint>(gw, 3), 2 + gh);
	if (!lot.has_value()) return Skip("no lot");
	const Industry *cafe = kit.Found(kit.cafe, *lot);
	const Industry *grocery = cafe != nullptr ? kit.Found(kit.grocery, TileAddXY(*lot, 2, 0)) : nullptr;
	if (grocery == nullptr) return Fail(kit.error);
	Checks checks;
	const TileIndex stop = TileAddXY(*lot, 1, 0);
	if (!checks.Built(kit.Bay(stop, *lot), "cafe bay")) return checks.Result();
	const Industry *greenhouse = kit.Found(kit.greenhouse, TileAddXY(*lot, 0, 2));
	if (greenhouse == nullptr) return Fail(kit.error);
	const TileIndex part = TileAddXY(*lot, 1, 1);
	if (!checks.Built(kit.Bay(part, greenhouse->location.tile), "greenhouse bay")) return checks.Result();
	checks.Expect(StationAt(stop)->built_for == cafe->index, "first bay not built for the cafe");
	checks.Expect(StationAt(part) != StationAt(stop), "greenhouse bay joined the cafe's station");
	return checks.Result();
}

Row RowT15(Kit &kit)
{
	if (!Station::IsValidID(kit.t3_stop)) return Skip("T3 built nothing");
	Company *merged = DoStartupNewCompany(DSNC_NONE);
	Company *bankrupt = merged != nullptr ? DoStartupNewCompany(DSNC_NONE) : nullptr;
	if (bankrupt == nullptr) return Skip("no room for two more companies");
	merged->money = 1'000'000'000;
	bankrupt->money = 1'000'000'000;
	for (Town *t : Town::Iterate()) {
		for (const Company *c : {static_cast<const Company *>(merged), static_cast<const Company *>(bankrupt)}) {
			t->ratings[c->index] = RATING_MAXIMUM;
			t->have_ratings.Set(c->index);
		}
	}
	Checks checks;
	if (!BuildGreenhouseBay(kit, false, checks, merged->index).has_value()) return checks.Result();
	const auto bankrupt_bay = BuildGreenhouseBay(kit, false, checks, bankrupt->index);
	if (!bankrupt_bay.has_value()) return checks.Result();
	/* The bankruptcy removes the bankrupt company's bay, and its grey sign drops its switches (T24). */
	const StationID bankrupt_stop = bankrupt_bay->st->index;
	const uint64_t built = PeepSwitchDigest(bankrupt_stop);
	const CompanyID merged_id = merged->index;
	const CompanyID bankrupt_id = bankrupt->index;
	checks.Built(Command<Commands::CompanyControl>::Do(DoCommandFlag::Execute, CompanyCtrlAction::Merge, kit.company, CompanyRemoveReason::None, ClientID::Invalid, merged_id), "merger");
	checks.Expect(PeepSwitchDigest(bankrupt_stop) == built, "switches changed by the merger");
	checks.Built(Command<Commands::CompanyControl>::Do(DoCommandFlag::Execute, CompanyCtrlAction::Delete, bankrupt_id, CompanyRemoveReason::Bankrupt, ClientID::Invalid, {}), "bankruptcy");
	checks.Expect(PeepSwitchDigest() == built, "switches changed by the bankruptcy");
	CheckCaches(true, [](std::string_view) {});
	checks.Expect(PeepSwitchDigest() == built, "switches changed by check_caches");
	return checks.Result();
}

Row RowT17(Kit &)
{
	PeepLinkedNetworks survey;
	const StationID grocery_bay{1};
	const StationID greenhouse_bay{2};
	const StationID cafe_bay{3};
	AddTaker(survey, 10 * RATE_ONE, {grocery_bay});
	AddTaker(survey, 10 * RATE_ONE, {cafe_bay});
	survey.suppliers.push_back(SyntheticSupplier(20 * RATE_ONE, {greenhouse_bay}));
	const uint64_t rate = SplitPeepLinkedNeed(survey).front().rate;
	Checks checks;
	checks.Expect(rate == 20 * RATE_ONE, fmt::format("greenhouse feeding its own bay makes {} of 20", static_cast<double>(rate) / RATE_ONE));
	return checks.Result();
}

Row RowT20(Kit &kit)
{
	const auto [gw, gh] = LayoutSize(kit.greenhouse);
	const std::optional<TileIndex> lot = kit.Lot(gw + 2, gh + 1);
	if (!lot.has_value()) return Skip("no lot");
	const Industry *greenhouse = kit.Found(kit.greenhouse, *lot);
	const Industry *grocery = greenhouse != nullptr ? kit.Found(kit.grocery, TileAddXY(*lot, gw + 1, 0)) : nullptr;
	if (grocery == nullptr) return Fail(kit.error);
	Checks checks;
	const TileIndex platform = TileAddXY(*lot, gw, 0);
	if (!checks.Built(kit.Platform(platform, Axis::Y, gh, grocery->location.tile), "grocery platform")) return checks.Result();
	const Station *st = StationAt(platform);
	checks.Expect(IsPeepSupplierOff(st->index, kit.veg, greenhouse->index), "greenhouse vegetables on at the grocery's station");
	if (!checks.Built(kit.Platform(platform, Axis::Y, gh + 1, greenhouse->location.tile), "greenhouse platform over it")) return checks.Result();
	checks.Expect(StationAt(TileAddXY(*lot, gw, gh)) == st, "platform over the station's own tiles not joined");
	return checks.Result();
}

Row RowT21(Kit &)
{
	Checks checks;
	checks.Note(fmt::format("{} supplier off, {} taker off, digest {:016x}", _peep_world.suppliers_off.size(), _peep_world.takers_off.size(), PeepSwitchDigest()));
	return checks.Result();
}

Row RowT22(Kit &)
{
	PeepLinkedNetworks survey;
	const StationID first_bay{1};
	const StationID second_bay{2};
	AddTaker(survey, 10 * RATE_ONE, {first_bay});
	AddTaker(survey, 10 * RATE_ONE, {second_bay});
	survey.suppliers.push_back(SyntheticSupplier(10 * RATE_ONE, {first_bay}));
	survey.suppliers.push_back(SyntheticSupplier(10 * RATE_ONE, {second_bay}));
	Checks checks;
	for (const PeepLinkRate &link : SplitPeepLinkedNeed(survey)) {
		checks.Expect(link.rate == 10 * RATE_ONE, fmt::format("a greenhouse makes {} of 10", static_cast<double>(link.rate) / RATE_ONE));
	}
	return checks.Result();
}

/* F: where industries are founded. */

Row RowT24(Kit &kit)
{
	Checks checks;
	const auto fixture = BuildGreenhouseBay(kit, true, checks, kit.company);
	if (!fixture.has_value()) return checks.Result();
	Station *grey = fixture->st;
	const TileIndex bay = TileAddXY(fixture->lot, LayoutSize(kit.greenhouse).first, 0);
	{
		ActAs acting(kit.company);
		if (!checks.Built(Command<Commands::RemoveRoadStop>::Do(DoCommandFlag::Execute, bay, 1, 1, RoadStopType::Truck, false), "removal")) return checks.Result();
	}
	checks.Expect(grey->built_for == IndustryID::Invalid(), "grey sign keeps built_for");
	if (!checks.Built(kit.Bay(bay, fixture->grocery->location.tile), "rebuilt bay")) return checks.Result();
	const Station *st = StationAt(bay);
	checks.Expect(st == grey, "grey sign not reused");
	checks.Expect(st->built_for == fixture->grocery->index, "not built for the grocery");
	checks.Expect(IsPeepSupplierOff(st->index, kit.veg, fixture->greenhouse->index), "greenhouse vegetables on");
	checks.Expect(!IsPeepTakerOff(st->index, kit.veg, fixture->grocery->index), "grocery vegetables off");
	return checks.Result();
}

Row RowF1(Kit &kit)
{
	const auto [pw, ph] = LayoutSize(kit.plant);
	const std::optional<TileIndex> lot = kit.Lot(pw + 2, ph + 2);
	if (!lot.has_value()) return Skip("no lot");
	const TileIndex site = TileAddXY(*lot, 1, 1);
	const TileIndex blocker = Offset(site, LayoutEdge(kit.plant, false), -1);
	const auto &layout = GetIndustrySpec(kit.plant)->layouts[0];
	Checks checks;
	if (!kit.House(blocker)) return Fail(kit.error);
	checks.Refused(CheckIndustryRing(site, layout, kit.plant, false), STR_ERROR_BUILDING_MUST_BE_DEMOLISHED, "plant beside a house");
	if (!checks.Built(Kit::Clear(blocker), "clearing the house")) return checks.Result();
	if (kit.Found(kit.grocery, blocker) == nullptr) return Fail(kit.error);
	checks.Refused(CheckIndustryRing(site, layout, kit.plant, true), STR_ERROR_BUILDING_MUST_BE_DEMOLISHED, "plant beside a store at a chosen tile");
	return checks.Result();
}

Row RowF2(Kit &kit)
{
	const auto [pw, ph] = LayoutSize(kit.plant);
	const std::optional<TileIndex> lot = kit.Lot(pw + 1, ph);
	if (!lot.has_value()) return Skip("no lot");
	if (kit.Found(kit.plant, *lot) == nullptr) return Fail(kit.error);
	const TileIndex site = Offset(*lot, LayoutEdge(kit.plant, true), 1);
	AutoRestoreBackup owner(_current_company, OWNER_TOWN);
	Checks checks;
	checks.Refused(BuildTownStore(ClosestTownFromTile(site, UINT_MAX), kit.grocery, site, false, true, DoCommandFlags{}), STR_ERROR_INDUSTRY_TOO_CLOSE, "store in a plant's ring");
	return checks.Result();
}

Row RowF3(Kit &kit)
{
	const std::optional<TileIndex> lot = kit.Lot(2, 1);
	if (!lot.has_value()) return Skip("no lot");
	if (kit.Found(kit.grocery, *lot) == nullptr) return Fail(kit.error);
	Checks checks;
	const CommandCost ret = CheckIndustryRing(TileAddXY(*lot, 1, 0), GetIndustrySpec(kit.cafe)->layouts[0], kit.cafe, false);
	checks.Expect(ret.Succeeded(), ret.Succeeded() ? "" : fmt::format("store beside a store refused: {}", ErrorText(ret)));
	return checks.Result();
}

Row RowF4(Kit &kit)
{
	const auto [pw, ph] = LayoutSize(kit.plant);
	const std::optional<TileIndex> lot = kit.Lot(pw + 1, ph + 1);
	if (!lot.has_value()) return Skip("no lot");
	const Industry *plant = kit.Found(kit.plant, *lot);
	if (plant == nullptr) return Fail(kit.error);
	std::vector<TileIndex> ring;
	for (const TileIndex tile : TileArea(*lot, pw + 1, ph + 1)) {
		if (IsTileType(tile, TileType::Clear) && InIndustryRing(tile)) ring.push_back(tile);
	}
	if (ring.size() < 3) return Fail(fmt::format("only {} free ring tiles", ring.size()));
	Checks checks;
	{
		ActAs acting(kit.company);
		checks.Built(Command<Commands::BuildRoad>::Do(DoCommandFlag::Execute, ring[0], ROAD_X, kit.road, DRD_NONE, TownID::Invalid(), BuildRoadFlags::None), "road in the ring");
		checks.Built(Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, ring[1], kit.rail, TRACK_X, BuildRailTrackFlags::None), "rail in the ring");
		checks.Built(Command<Commands::BuildObject>::Do(DoCommandFlag::Execute, ring.back(), OBJECT_OWNED_LAND, 0), "owned land in the ring");
	}

	const std::optional<TileIndex> beside = kit.Lot(pw + 1, ph);
	if (!beside.has_value()) return checks.Result();
	const TileIndex site = TileAddXY(*beside, 1, 0);
	if (!checks.Built(kit.Bay(Offset(site, LayoutEdge(kit.plant, false), -1), INVALID_TILE), "bay")) return checks.Result();
	const CommandCost ret = CheckIndustryRing(site, GetIndustrySpec(kit.plant)->layouts[0], kit.plant, false);
	checks.Expect(ret.Succeeded(), ret.Succeeded() ? "" : fmt::format("plant beside a bay refused: {}", ErrorText(ret)));
	return checks.Result();
}

Row RowF5(Kit &kit)
{
	const auto [pw, ph] = LayoutSize(kit.plant);
	const TileIndexDiffC edge = LayoutEdge(kit.plant, true);
	const std::optional<TileIndex> lot = kit.Lot(pw + 2, std::max<uint>(ph, edge.y + 2));
	if (!lot.has_value()) return Skip("no lot");
	if (kit.Found(kit.plant, *lot) == nullptr) return Fail(kit.error);
	const TileIndex ring = Offset(*lot, edge, 1);
	kit.f5_ring = ring;
	Checks checks;
	const Town *t = ClosestTownFromTile(ring, UINT_MAX);
	checks.Refused(CanBuildHouseHere(TileArea(ring, 1, 1), t->index, GetTileMaxZ(ring), CanBuildHouseHereFlags{CanBuildHouseHereFlag::IgnoreRoadTypes}), STR_ERROR_KEPT_FREE_BESIDE_INDUSTRY, "town house");
	const auto spec = std::ranges::find_if(HouseSpec::Specs(), [](const HouseSpec &house) { return house.enabled && house.building_flags.Test(BuildingFlag::Size1x1); });
	if (spec == HouseSpec::Specs().end()) return Fail("no one-tile house");
	ActAs acting(kit.company);
	checks.Refused(Command<Commands::PlaceHouse>::Do({}, ring, spec->Index(), false, TownID::Invalid(), false), STR_ERROR_KEPT_FREE_BESIDE_INDUSTRY, "placed house");
	return checks.Result();
}

Row RowF6(Kit &kit)
{
	if (kit.f5_ring == INVALID_TILE) return Skip("F5 built nothing");
	Checks checks;
	ActAs acting(kit.company);
	checks.Refused(Command<Commands::BuildObject>::Do({}, kit.f5_ring, OBJECT_HQ, 0), STR_ERROR_KEPT_FREE_BESIDE_INDUSTRY, "company HQ");
	for (ObjectType type = NEW_OBJECT_OFFSET; type < ObjectSpec::Count(); type++) {
		const ObjectSpec *spec = ObjectSpec::Get(type);
		if (!spec->IsAvailable() || spec->flags.Test(ObjectFlag::OnlyInScenedit) || spec->size != 0x11) continue;
		checks.Refused(Command<Commands::BuildObject>::Do({}, kit.f5_ring, type, 0), STR_ERROR_KEPT_FREE_BESIDE_INDUSTRY, "player object");
		return checks.Result();
	}
	checks.Note("no one-tile player object");
	return checks.Result();
}

Row RowF7(Kit &kit)
{
	const auto [pw, ph] = LayoutSize(kit.plant);
	const auto [gw, gh] = LayoutSize(kit.greenhouse);
	const std::optional<TileIndex> lot = kit.Lot(pw + 1 + gw, std::max(ph, gh));
	if (!lot.has_value()) return Skip("no lot");
	if (kit.Found(kit.plant, *lot) == nullptr) return Fail(kit.error);
	const CommandCost ret = CheckIndustryRing(TileAddXY(*lot, pw + 1, 0), GetIndustrySpec(kit.greenhouse)->layouts[0], kit.greenhouse, false);
	Checks checks;
	checks.Expect(ret.Succeeded(), ret.Succeeded() ? "" : fmt::format("one free tile between refused: {}", ErrorText(ret)));
	return checks.Result();
}

Row RowF8F9(Kit &kit, bool chosen)
{
	const auto [gw, gh] = LayoutSize(kit.greenhouse);
	const std::optional<TileIndex> lot = kit.Lot(2 + gw, gh);
	if (!lot.has_value()) return Skip("no lot");
	if (kit.Found(kit.grocery, *lot) == nullptr) return Fail(kit.error);
	const CommandCost ret = CheckIndustryRing(TileAddXY(*lot, 2, 0), GetIndustrySpec(kit.greenhouse)->layouts[0], kit.greenhouse, chosen);
	Checks checks;
	if (chosen) {
		checks.Expect(ret.Succeeded(), ret.Succeeded() ? "" : fmt::format("funding at a chosen tile refused: {}", ErrorText(ret)));
	} else {
		checks.Refused(ret, STR_ERROR_INDUSTRY_TOO_CLOSE, "greenhouse 2 from a grocery");
	}
	return checks.Result();
}

Row RowF8(Kit &kit)
{
	return RowF8F9(kit, false);
}

Row RowF9(Kit &kit)
{
	return RowF8F9(kit, true);
}

Row RowF10(Kit &kit)
{
	if (kit.sand_pit == IT_INVALID) return Skip("no industry needs water beside it");
	const auto [sw, sh] = LayoutSize(kit.sand_pit);
	const auto &layout = GetIndustrySpec(kit.sand_pit)->layouts[0];
	Checks checks;
	const std::optional<TileIndex> canal_lot = kit.Lot(sw + 1, sh);
	const std::optional<TileIndex> river_lot = canal_lot.has_value() ? kit.Lot(sw + 1, sh) : std::nullopt;
	if (!river_lot.has_value()) return Skip("no lot");
	checks.Refused(CheckIndustryRing(*canal_lot, layout, kit.sand_pit, false), STR_ERROR_CAN_ONLY_BE_BUILT_BESIDE_WATER, "sand pit on dry land");
	{
		ActAs acting(kit.company);
		if (!checks.Built(Command<Commands::BuildCanal>::Do(DoCommandFlag::Execute, TileAddXY(*canal_lot, sw, sh - 1), TileAddXY(*canal_lot, sw, 0), WaterClass::Canal, false), "canal")) return checks.Result();
	}
	checks.Refused(CheckIndustryRing(*canal_lot, layout, kit.sand_pit, false), STR_ERROR_CAN_ONLY_BE_BUILT_BESIDE_WATER, "sand pit beside a canal");
	{
		AutoRestoreBackup mode(_game_mode, GameMode::Editor);
		AutoRestoreBackup owner(_current_company, OWNER_NONE);
		if (!checks.Built(Command<Commands::BuildCanal>::Do(DoCommandFlag::Execute, TileAddXY(*river_lot, sw, sh - 1), TileAddXY(*river_lot, sw, 0), WaterClass::River, false), "river")) return checks.Result();
	}
	const CommandCost ret = CheckIndustryRing(*river_lot, layout, kit.sand_pit, false);
	checks.Expect(ret.Succeeded(), ret.Succeeded() ? "" : fmt::format("sand pit beside a river refused: {}", ErrorText(ret)));
	/* A sea is edged by shore tiles, never land beside clear water, so a sand pit by the sea has a shore in its ring. */
	const IndustryTileLayoutTile one_tile[] = {{TileIndexDiffC{0, 0}, layout[0].gfx}};
	TileIndex by_shore = INVALID_TILE;
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (!IsTileType(tile, TileType::Clear) || DistanceFromEdge(tile) < 2) continue;
		bool shore = false;
		bool water = false;
		for (const TileIndex near : Around(tile)) {
			if (IsTileType(near, TileType::Water) && IsCoast(near)) shore = true;
			if (IsWaterTile(near)) water = true;
		}
		if (!shore || water || CheckIndustryRing(tile, one_tile, kit.sand_pit, true).Failed()) continue;
		by_shore = tile;
		break;
	}
	checks.Expect(by_shore != INVALID_TILE, "no land tile with only a shore beside it takes a sand pit");
	return checks.Result();
}

Row RowF11(Kit &kit)
{
	worldgen::IndustryRegionScope scope;
	const worldgen::IndustryRegion region = worldgen::EffectiveIndustryRegion(kit.greenhouse);
	if (region != worldgen::IndustryRegion::TownEdge) return Skip(fmt::format("greenhouses fall back to {}", worldgen::IndustryRegionName(region)));
	uint accepted = 0;
	uint off = 0;
	for (uint y = 0; y < Map::SizeY(); y += 7) {
		for (uint x = 0; x < Map::SizeX(); x += 7) {
			const TileIndex tile = TileXY(x, y);
			if (worldgen::IndustryRegionError(tile, kit.greenhouse) != INVALID_STRING_ID) continue;
			accepted++;
			const uint nearest = NearestTownCentre(tile);
			if (nearest <= 16 || nearest > 24) off++;
		}
	}
	Checks checks;
	checks.Note(fmt::format("{} sampled tiles accepted", accepted));
	checks.Expect(accepted > 0, "no tile accepted");
	checks.Expect(off == 0, fmt::format("{} accepted tiles off the 17 to 24 band", off));
	return checks.Result();
}

Row RowF12(Kit &kit)
{
	static constexpr size_t TOWNS_TRIED = 5;
	std::vector<const Town *> widest;
	for (const Town *t : Town::Iterate()) widest.push_back(t);
	std::ranges::sort(widest, [](const Town *a, const Town *b) { return std::pair(TownThinRadius(a->cache.num_houses), b->index) > std::pair(TownThinRadius(b->cache.num_houses), a->index); });
	if (widest.size() > TOWNS_TRIED) widest.resize(TOWNS_TRIED);
	for (const Town *t : widest) {
		const uint thin = TownThinRadius(t->cache.num_houses);
		const uint inner = thin + COUNCIL_INDUSTRY_EDGE_GAP;
		std::optional<CouncilIndustrySite> site;
		{
			ActAs acting(kit.company);
			const std::vector<TileIndex> ring = CouncilIndustryRing(t, inner, inner + COUNCIL_INDUSTRY_REACH);
			site = FindCouncilIndustrySite(ring, kit.greenhouse);
		}
		if (!site.has_value()) continue;
		Checks checks;
		const uint nearest = NearestTownCentre(site->tile);
		checks.Note(fmt::format("thin radius {}, site {} from the nearest centre", thin, nearest));
		checks.Expect(nearest > 16, "council site within 16 of a centre");
		return checks.Result();
	}
	return Skip(fmt::format("no council site round the {} widest towns", widest.size()));
}

Row RowF13(Kit &kit)
{
	btree::btree_set<TownID> with_store;
	for (const Industry *industry : Industry::Iterate()) {
		if (IsPeepStoreType(industry->type)) with_store.insert(industry->town->index);
	}
	uint sites = 0;
	uint on_street = 0;
	TileIndex first_on_street = INVALID_TILE;
	for (const TownID id : with_store) {
		Town *t = Town::Get(id);
		const std::optional<TileIndex> site = FindTestStoreSite(t, kit.grocery, t->xy);
		if (!site.has_value()) continue;
		sites++;
		if (!OnShoppingStreet(TileArea(*site, 1, 1))) continue;
		on_street++;
		if (first_on_street == INVALID_TILE) first_on_street = *site;
	}
	if (sites == 0) return Skip("no town with a store has a site");
	Checks checks;
	checks.Note(fmt::format("{} of {} sites on a shopping street, the first at {}x{}", on_street, sites, TileX(first_on_street), TileY(first_on_street)));
	checks.Expect(on_street > 0, "no site beside a store");
	return checks.Result();
}

Row RowF14(Kit &kit)
{
	const std::optional<TileIndex> lot = kit.Lot(7, 5);
	if (!lot.has_value()) return Skip("no lot");
	Checks checks;
	{
		ActAs acting(kit.company);
		for (uint x = 0; x < 7; x++) {
			for (const uint y : {0U, 4U}) {
				if (!checks.Built(Command<Commands::BuildRoad>::Do(DoCommandFlag::Execute, TileAddXY(*lot, x, y), ROAD_X, kit.road, DRD_NONE, TownID::Invalid(), BuildRoadFlags::None), "street")) return checks.Result();
			}
		}
	}
	if (kit.Found(kit.grocery, TileAddXY(*lot, 2, 1)) == nullptr) return Fail(kit.error);
	checks.Expect(!OnShoppingStreet(TileArea(TileAddXY(*lot, 2, 3), 1, 1)), "site on the other street counts as a pair");
	checks.Expect(OnShoppingStreet(TileArea(TileAddXY(*lot, 4, 1), 1, 1)), "site on the same street does not count");
	return checks.Result();
}

/** Picks the cargos, industry types, road and rail the rows use, or tells what is missing. */
std::string PickKinds(Kit &kit)
{
	kit.veg = CargoOfLabel("VEG_");
	kit.coal = CargoOfLabel("COAL");
	kit.mail = CargoOfLabel("MAIL");
	if (!IsValidCargoType(kit.veg) || !IsValidCargoType(kit.coal)) return "no vegetables or coal cargo";
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		const IndustrySpec *spec = GetIndustrySpec(type);
		if (!spec->enabled || spec->layouts.empty() || spec->behaviour.Test(IndustryBehaviour::BuiltOnWater)) continue;
		const bool store = IsPeepStoreType(type);
		const auto [w, h] = LayoutSize(type);
		if (store) {
			if (w != 1 || h != 1 || !Takes(spec, kit.veg)) continue;
			if (kit.grocery == IT_INVALID) {
				kit.grocery = type;
			} else if (kit.cafe == IT_INVALID) {
				kit.cafe = type;
			}
			continue;
		}
		if (kit.greenhouse == IT_INVALID && Makes(spec, kit.veg) && !TakesAny(spec)) kit.greenhouse = type;
		if (kit.mine == IT_INVALID && Makes(spec, kit.coal) && !TakesAny(spec)) kit.mine = type;
		if (kit.plant == IT_INVALID && Takes(spec, kit.coal) && !MakesAny(spec)) kit.plant = type;
		if (kit.sand_pit == IT_INVALID && worldgen::NeedsWaterSide(type)) kit.sand_pit = type;
	}
	if (kit.greenhouse == IT_INVALID || kit.grocery == IT_INVALID || kit.cafe == IT_INVALID || kit.mine == IT_INVALID || kit.plant == IT_INVALID) {
		return "missing a greenhouse, two one-tile stores buying vegetables, a coal mine or a coal plant";
	}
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

/** Stop-order rows: a truck bay, a store taking petrol when one is asked for, and the kit company's depots in the bay's catchment. */
struct FuelStop {
	Industry *store = nullptr;
	size_t input = 0;
	const Station *st = nullptr;
	std::vector<DepotID> depots;
	CargoType petrol = INVALID_CARGO;
	uint64_t unit_ml = 0;
};

/** A store type that takes @p cargo, or #IT_INVALID. */
IndustryType StoreTaking(CargoType cargo)
{
	for (const IndustryType type : PeepStoreTypes()) {
		if (std::ranges::find(GetIndustrySpec(type)->accepts_cargo, cargo) != std::end(GetIndustrySpec(type)->accepts_cargo)) return type;
	}
	return IT_INVALID;
}

/** Builds a #FuelStop with a store when @p with_store, and a road depot then a rail depot as @p depots asks, each tank empty with no use yet. */
std::optional<FuelStop> BuildFuelStop(Kit &kit, bool with_store, std::initializer_list<VehicleType> depots, Checks &checks)
{
	FuelStop fixture;
	fixture.petrol = CargoOfLabel("PETR");
	if (!checks.Expect(IsValidCargoType(fixture.petrol), "no petrol cargo")) return std::nullopt;
	fixture.unit_ml = 1'000'000 / CargoSpec::Get(fixture.petrol)->UnitsPerBaseUnit();
	const IndustryType store_type = with_store ? StoreTaking(fixture.petrol) : IT_INVALID;
	if (with_store && !checks.Expect(store_type != IT_INVALID, "no store takes petrol")) return std::nullopt;
	const auto [sw, sh] = with_store ? LayoutSize(store_type) : std::pair<uint, uint>{0, 1};
	const std::optional<TileIndex> lot = kit.Lot(sw + 3, std::max<uint>(sh, 3));
	if (!checks.Expect(lot.has_value(), "no lot")) return std::nullopt;
	if (with_store) {
		fixture.store = kit.Found(store_type, *lot);
		if (!checks.Expect(fixture.store != nullptr, kit.error)) return std::nullopt;
		fixture.input = static_cast<size_t>(fixture.store->GetCargoAcceptedIndex(fixture.petrol));
	}
	const TileIndex bay = TileAddXY(*lot, sw, 0);
	if (!checks.Built(kit.Bay(bay, with_store ? fixture.store->location.tile : INVALID_TILE), "bay")) return std::nullopt;
	fixture.st = StationAt(bay);
	const ActAs acting(kit.company);
	uint x = sw;
	for (const VehicleType type : depots) {
		const TileIndex tile = TileAddXY(*lot, x++, 2);
		const CommandCost built = type == VehicleType::Train
				? Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, tile, kit.rail, DiagDirection::SW)
				: Command<Commands::BuildRoadDepot>::Do(DoCommandFlag::Execute, tile, kit.road, DiagDirection::SW);
		if (!checks.Built(built, "depot")) return std::nullopt;
		fixture.depots.push_back(GetDepotIndex(tile));
	}
	return fixture;
}

/** Sets the tank of @p depot to hold @p level_l litres and use @p use_l litres a peep day. */
void SetTank(DepotID depot, uint64_t level_l, uint64_t use_l)
{
	PeepFuelTank &tank = _peep_world.depot_tanks[depot];
	tank.level_ml = level_l * 1000;
	tank.use_ml = use_l * 1000;
}

uint64_t TankLitres(DepotID depot)
{
	return _peep_world.depot_tanks[depot].level_ml / 1000;
}

/** Delivers @p litres of petrol at @p fixture's stop as a vehicle unloading there does, the store's opening hours aside. */
StopSplit Deliver(const FuelStop &fixture, CompanyID company, uint64_t litres)
{
	uint64_t tanked_litres = 0;
	uint64_t credited_wh = 0;
	const uint units = static_cast<uint>(litres * 1000 / fixture.unit_ml);
	/* A yard delivery skips the store's opening hours, which only the clock decides. */
	return SplitAtStop(fixture.st, fixture.petrol, units, IndustryID::Invalid(), company, true, tanked_litres, credited_wh);
}

Row RowC28(Kit &kit)
{
	Checks checks;
	const std::optional<FuelStop> fixture = BuildFuelStop(kit, true, {VehicleType::Road}, checks);
	if (!fixture.has_value()) return checks.Result();
	fixture->store->accepted[fixture->input].waiting = 0;
	const uint own_room = PeepIndustryRoom(fixture->store, fixture->input, true);
	if (own_room == 0) return Skip("the store sells no petrol");
	const DepotID depot = fixture->depots.front();
	SetTank(depot, 0, 2'000);
	const uint64_t own_l = own_room * fixture->unit_ml / 1000;
	const StopSplit split = Deliver(*fixture, kit.company, own_l + 30'000);
	const uint64_t store_l = split.industries * fixture->unit_ml / 1000;
	checks.Note(fmt::format("store own room {} L, took {} L, tank {} L, topped {} L", own_l, store_l, TankLitres(depot), split.topped * fixture->unit_ml / 1000));
	checks.Expect(store_l == own_l, fmt::format("store took {} L, not its own room {} L", store_l, own_l));
	checks.Expect(TankLitres(depot) == 30'000, fmt::format("tank holds {} L, not 28,000 to its target and 2,000 topped", TankLitres(depot)));
	checks.Expect(split.topped * fixture->unit_ml / 1000 == 2'000, "top-up not 2,000 L");
	return checks.Result();
}

Row RowC31(Kit &kit)
{
	static constexpr uint64_t DELIVERED_L = 15'000;
	static constexpr uint64_t TANK_USE_L = 10'000;
	static constexpr uint64_t STORE_SALES_L = 3'000;
	Checks checks;
	const std::optional<FuelStop> fixture = BuildFuelStop(kit, true, {VehicleType::Train}, checks);
	if (!fixture.has_value()) return checks.Result();
	fixture->store->accepted[fixture->input].waiting = 0;
	const DepotID depot = fixture->depots.front();
	SetTank(depot, 0, TANK_USE_L);
	const uint sales = static_cast<uint>(STORE_SALES_L * 1000 / fixture->unit_ml);
	std::string days;
	for (uint day = 1; day <= 14; day++) {
		const uint own_room = PeepIndustryRoom(fixture->store, fixture->input, true);
		const uint64_t tank_before = TankLitres(depot);
		const StopSplit split = Deliver(*fixture, kit.company, DELIVERED_L);
		const uint64_t store_l = split.industries * fixture->unit_ml / 1000;
		const uint64_t tank_got = TankLitres(depot) - tank_before;
		days += fmt::format(" {}:{}/{}", day, store_l, TankLitres(depot));
		checks.Expect(split.industries >= std::min<uint>(own_room, DELIVERED_L * 1000 / fixture->unit_ml), fmt::format("day {}: store took {} L under its own room", day, store_l));
		if (day > 1) checks.Expect(own_room > 0, fmt::format("day {}: the store sold nothing, so its own room was never tested again", day));
		checks.Expect(store_l + tank_got == DELIVERED_L, fmt::format("day {}: store {} L and tank {} L leave some of the {} L", day, store_l, tank_got, DELIVERED_L));
		SellPeepWareShelf(fixture->store, fixture->petrol, sales);
		SetTank(depot, TankLitres(depot) - std::min(TankLitres(depot), TANK_USE_L), TANK_USE_L);
	}
	checks.Note(fmt::format("day:store L/tank L{}", days));
	return checks.Result();
}

Row RowC33(Kit &kit)
{
	Checks checks;
	const std::optional<FuelStop> fixture = BuildFuelStop(kit, false, {VehicleType::Train, VehicleType::Road}, checks);
	if (!fixture.has_value()) return checks.Result();
	const DepotID big = fixture->depots[0];
	const DepotID busy = fixture->depots[1];
	/* The big slow tank sits at 3/4 of its 28,000 L target, the small busy one at 1/4 of its 42,000 L. */
	SetTank(big, 21'000, 2'000);
	SetTank(busy, 10'500, 3'000);
	Deliver(*fixture, kit.company, 19'200);
	checks.Expect(TankLitres(busy) == 29'700 && TankLitres(big) == 21'000,
			fmt::format("busy {} L, big {} L, not 29,700 and 21,000", TankLitres(busy), TankLitres(big)));
	return checks.Result();
}

std::string KindName(IndustryType type)
{
	if (type == IT_INVALID) return "none";
	const auto [w, h] = LayoutSize(type);
	return fmt::format("{} {}x{}", GetString(GetIndustrySpec(type)->name), w, h);
}

using RowFn = Row (*)(Kit &);

/** The rows in the order they run: a row that reads another's fixture comes after it, and T18 reads T3 before T8 switches it. */
constexpr std::pair<std::string_view, RowFn> ROWS[] = {
	{"R1", RowR1}, {"R2", RowR2}, {"R3", RowR3}, {"R4", RowR4}, {"R5", RowR5}, {"R6", RowR6}, {"R7", RowR7}, {"R8", RowR8},
	{"R9", RowR9}, {"R10", RowR10}, {"R11", RowR11}, {"R12", RowR12}, {"R13", RowR13}, {"R14", RowR14}, {"R15", RowR15},
	{"T1", RowT1}, {"T2", RowT2}, {"T3", RowT3}, {"T4", RowT4}, {"T5", RowT5}, {"T6", RowT6}, {"T7", RowT7}, {"T18", RowT18},
	{"T8", RowT8}, {"T9", RowT9}, {"T10", RowT10}, {"T11", RowT11}, {"T12", RowT12}, {"T13", RowT13}, {"T14", RowT14},
	{"T15", RowT15}, {"T17", RowT17}, {"T20", RowT20}, {"T21", RowT21}, {"T22", RowT22}, {"T24", RowT24},
	{"F1", RowF1}, {"F2", RowF2}, {"F3", RowF3}, {"F4", RowF4}, {"F5", RowF5}, {"F6", RowF6}, {"F7", RowF7}, {"F8", RowF8},
	{"F9", RowF9}, {"F10", RowF10}, {"F11", RowF11}, {"F12", RowF12}, {"F13", RowF13}, {"F14", RowF14},
	{"C28", RowC28}, {"C31", RowC31}, {"C33", RowC33},
};

void RunReachTests(std::string_view only)
{
	Kit kit;
	kit.company = TestCompany();
	const std::string missing = PickKinds(kit);
	if (!missing.empty()) {
		IConsolePrint(CC_ERROR, "Reach tests BROKEN: {}", missing);
		return;
	}
	IConsolePrint(CC_INFO, "reach,kinds,greenhouse {},grocery {},cafe {},mine {},plant {},sand pit {}", KindName(kit.greenhouse), KindName(kit.grocery), KindName(kit.cafe),
			KindName(kit.mine), KindName(kit.plant), KindName(kit.sand_pit));

	AutoRestoreBackup spread(_settings_game.station.station_spread, std::max<uint8_t>(_settings_game.station.station_spread, 16));
	AutoRestoreBackup distant(_settings_game.station.distant_join_stations, true);
	AutoRestoreBackup per_town(_settings_game.economy.multiple_industry_per_town, true);
	AutoRestoreBackup raw(_settings_game.construction.raw_industry_construction, static_cast<uint8_t>(1));
	AutoRestoreBackup houses(_settings_game.economy.place_houses, PlaceHouses::Allowed);
	Company::Get(kit.company)->money = 1'000'000'000;
	for (Town *t : Town::Iterate()) {
		t->ratings[kit.company] = RATING_MAXIMUM;
		t->have_ratings.Set(kit.company);
	}

	uint run = 0;
	uint broken = 0;
	for (const auto &[name, fn] : ROWS) {
		if (!only.empty() && name != only) continue;
		const Row row = fn(kit);
		run++;
		if (row.state == RowState::Fail) broken++;
		static constexpr std::string_view STATES[] = {"ok", "FAIL", "skip"};
		const TextColour colour = row.state == RowState::Ok ? CC_INFO : (row.state == RowState::Fail ? CC_ERROR : CC_WARNING);
		IConsolePrint(colour, "reach,{},{},{}", name, STATES[to_underlying(row.state)], row.detail);
	}
	if (broken == 0) {
		IConsolePrint(CC_INFO, "Reach tests ok: {} rows", run);
	} else {
		IConsolePrint(CC_ERROR, "Reach tests BROKEN: {} of {}", broken, run);
	}
}

/** The town round of step 3: a train brings a greenhouse's vegetables to a town platform that reaches no store, and a van takes them on to two shops' bays. */
struct RoundFixture {
	IndustryID greenhouse = IndustryID::Invalid();
	std::array<IndustryID, 2> shops{IndustryID::Invalid(), IndustryID::Invalid()};
	StationID loading = StationID::Invalid();
	StationID town = StationID::Invalid();
	std::array<StationID, 2> bays{StationID::Invalid(), StationID::Invalid()};
	VehicleID train = VehicleID::Invalid();
	VehicleID van = VehicleID::Invalid();
	CompanyID company = CompanyID::Invalid();
	std::array<int32_t, 2> delivered{}; ///< Vegetables each shop took from the company since the build.
};

/** Test state only, never saved: the play test that builds the round reads it in the same run. */
RoundFixture _round;

/** Buys the first model of @p type that the depot on @p depot takes, refitted to @p cargo when valid. */
std::optional<VehicleID> BuyFor(TileIndex depot, VehicleType type, CargoType cargo, bool wagon)
{
	for (const Engine *e : Engine::IterateType(type)) {
		if (type == VehicleType::Train && (e->VehInfo<RailVehicleInfo>().railveh_type == RailVehicleType::Wagon) != wagon) continue;
		if (IsValidCargoType(cargo) && !GetUnionOfArticulatedRefitMasks(e->index, true).Test(cargo)) continue;
		if (!IsEngineBuildable(e->index, type, _current_company)) continue;
		const CommandCost built = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, depot, e->index, true, cargo, ClientID::Invalid);
		if (built.Succeeded()) return built.GetResultData<VehicleID>();
	}
	return std::nullopt;
}

/** Gives @p v non-stop orders to @p stops as the order window makes them, stopping at the first one refused. */
CommandCost GiveOrders(VehicleID v, std::initializer_list<StationID> stops)
{
	const bool ground = Vehicle::Get(v)->IsGroundVehicle();
	VehicleOrderID position = 0;
	for (const StationID stop : stops) {
		Order order;
		order.MakeGoToStation(stop);
		/* The default near end is for trains only, a road vehicle's order with it is refused. */
		order.SetStopLocation(OrderStopLocation::FarEnd);
		if (ground) order.SetNonStopType(ONSF_NO_STOP_AT_INTERMEDIATE_STATIONS);
		const CommandCost ret = CmdInsertOrder({DoCommandFlag::Execute}, InsertOrderCmdData(v, position++, order));
		if (ret.Failed()) return ret;
	}
	return CommandCost();
}

/**
 * Lays the round on one levelled lot, a greenhouse's platform and depot, a straight line to a town platform, and a road with a
 * bay joined to that platform and two Village Shops' bays 3 tiles apart, then starts a train of 2 wagons and a van on non-stop
 * orders. The bays are drive-through, since every van that carries vegetables is articulated.
 */
Row BuildRound(Kit &kit)
{
	static constexpr int LINE = 20;
	static constexpr uint8_t PLATFORM = 4;
	static constexpr uint32_t ROUND_TOWN_RESIDENTS = 2000;
	const auto [gw, gh] = LayoutSize(kit.greenhouse);
	const int rail = static_cast<int>(gh);
	const int road = LINE - 2;
	/* A store's use is its town's residents split over the town's stores, so shops near a village sell too little for the plan to route any. */
	const auto big_town = [](TileIndex tile) {
		const Town *town = ClosestTownFromTile(tile, UINT_MAX);
		return town != nullptr && town->cache.population >= ROUND_TOWN_RESIDENTS;
	};
	const std::optional<TileIndex> lot = kit.Lot(LINE, gh + 10, big_town, true);
	if (!lot.has_value()) return Skip("no lot");
	const auto at = [&](int x, int y) { return TileAddXY(*lot, x, y); };
	const Industry *greenhouse = kit.Found(kit.greenhouse, at(1, 0));
	const Industry *first = greenhouse != nullptr ? kit.Found(kit.grocery, at(road + 1, rail + 5)) : nullptr;
	const Industry *second = first != nullptr ? kit.Found(kit.grocery, at(road + 1, rail + 8)) : nullptr;
	if (second == nullptr) return Fail(kit.error);

	Checks checks;
	const ActAs acting(kit.company);
	if (!checks.Built(Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(0, rail), kit.rail, DiagDirection::SW), "rail depot")) return checks.Result();
	if (!checks.Built(kit.Platform(at(1, rail), Axis::X, PLATFORM, greenhouse->location.tile), "greenhouse platform")) return checks.Result();
	if (!checks.Built(kit.Platform(at(LINE - PLATFORM, rail), Axis::X, PLATFORM, INVALID_TILE), "town platform")) return checks.Result();
	for (int x = 1 + PLATFORM; x < LINE - PLATFORM; x++) {
		if (!checks.Built(Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, at(x, rail), kit.rail, AxisToTrack(Axis::X), BuildRailTrackFlags::None), "rail")) return checks.Result();
	}
	const Station *loading = StationAt(at(1, rail));
	const Station *town = StationAt(at(LINE - 1, rail));

	/* One road down the column below the town platform, a dead end at each end for the van to turn, and a spur to the depot. */
	for (int y = rail + 1; y <= rail + 9; y++) {
		RoadBits bits = y == rail + 1 ? ROAD_SE : (y == rail + 9 ? ROAD_NW : ROAD_Y);
		if (y == rail + 3) bits |= ROAD_NE;
		if (!checks.Built(Command<Commands::BuildRoad>::Do(DoCommandFlag::Execute, at(road, y), bits, kit.road, {}, TownID::Invalid(), BuildRoadFlags::None), "road")) return checks.Result();
	}
	if (!checks.Built(Command<Commands::BuildRoadDepot>::Do(DoCommandFlag::Execute, at(road - 1, rail + 3), kit.road, DiagDirection::SW), "road depot")) return checks.Result();
	const auto bay = [&](int y, TileIndex for_tile, StationID join) {
		return Command<Commands::BuildRoadStop>::Do(DoCommandFlag::Execute, at(road, y), 1, 1, RoadStopType::Truck, true, AxisToDiagDir(Axis::Y), kit.road, ROADSTOP_CLASS_DFLT, 0, join, false, for_tile);
	};
	if (!checks.Built(bay(rail + 2, INVALID_TILE, town->index), "town bay")) return checks.Result();
	if (!checks.Built(bay(rail + 5, first->location.tile, NEW_STATION), "first shop bay")) return checks.Result();
	if (!checks.Built(bay(rail + 8, second->location.tile, NEW_STATION), "second shop bay")) return checks.Result();

	const std::optional<VehicleID> train = BuyFor(at(0, rail), VehicleType::Train, INVALID_CARGO, false);
	if (!checks.Expect(train.has_value(), "no engine")) return checks.Result();
	for (uint k = 0; k < 2; k++) {
		const std::optional<VehicleID> wagon = BuyFor(at(0, rail), VehicleType::Train, kit.veg, true);
		if (!checks.Expect(wagon.has_value(), "no vegetable wagon")) return checks.Result();
		if (!checks.Built(Command<Commands::MoveRailVehicle>::Do(DoCommandFlag::Execute, *wagon, *train, MoveRailVehicleFlags::None), "wagon")) return checks.Result();
	}
	const std::optional<VehicleID> van = BuyFor(at(road - 1, rail + 3), VehicleType::Road, kit.veg, false);
	if (!checks.Expect(van.has_value(), "no vegetable van")) return checks.Result();
	const StationID first_bay = GetStationIndex(at(road, rail + 5));
	const StationID second_bay = GetStationIndex(at(road, rail + 8));
	if (!checks.Built(GiveOrders(*train, {loading->index, town->index}), "train orders")) return checks.Result();
	if (!checks.Built(GiveOrders(*van, {town->index, first_bay, second_bay}), "van orders")) return checks.Result();
	checks.Built(Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, *train, false), "train start");
	checks.Built(Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, *van, false), "van start");

	checks.Expect(loading->built_for == greenhouse->index, "greenhouse platform not built for the greenhouse");
	checks.Expect(town->industries_near.empty(), "town station reaches an industry");
	checks.Expect(!town->goods[kit.veg].status.Test(GoodsEntry::State::Acceptance), "town station accepts vegetables");
	_round = {greenhouse->index, {first->index, second->index}, loading->index, town->index, {first_bay, second_bay}, *train, *van, kit.company, {}};
	for (const IndustryID shop : _round.shops) GetDeliveryAmount(EncodeCargoIndustryMonitor(kit.company, kit.veg, shop), true);
	checks.Note(fmt::format("greenhouse {},shops {} {} of a town of {},stations {} {} {} {},train {},van {}", greenhouse->index, first->index, second->index,
			first->town->cache.population, loading->index, town->index, first_bay, second_bay, *train, *van));
	return checks.Result();
}

/** Vegetables @p v carries, all its parts. */
uint CarriedOf(const Vehicle *v, CargoType cargo)
{
	uint carried = 0;
	for (const Vehicle *part = v; part != nullptr; part = part->Next()) {
		if (part->cargo_type == cargo) carried += part->cargo.StoredCount();
	}
	return carried;
}

/** Where @p v stands and what it does, so a stuck round shows why. */
std::string VehicleState(const Vehicle *v)
{
	return fmt::format("at {} {},order {} type {},stopped {},depot {}", TileX(v->tile), TileY(v->tile), v->cur_real_order_index,
			to_underlying(v->current_order.GetType()), v->vehstatus.Test(VehState::Stopped) ? "yes" : "no", v->IsStoppedInDepot() ? "yes" : "no");
}

/** Where the round's vegetables are, and whether both shops took some through their bays while the town station took none. */
void CheckRound(CargoType veg)
{
	const Industry *greenhouse = Industry::GetIfValid(_round.greenhouse);
	const Station *loading = Station::GetIfValid(_round.loading);
	const Station *town = Station::GetIfValid(_round.town);
	const Vehicle *train = Vehicle::GetIfValid(_round.train);
	const Vehicle *van = Vehicle::GetIfValid(_round.van);
	if (greenhouse == nullptr || loading == nullptr || town == nullptr || train == nullptr || van == nullptr) {
		IConsolePrint(CC_ERROR, "Round BROKEN: not built in this run");
		return;
	}
	const auto waiting = [&](StationID id) { return Station::IsValidID(id) ? Station::Get(id)->goods[veg].CargoTotalCount() : 0; };
	std::string shops;
	bool all_took = true;
	for (size_t k = 0; k < _round.shops.size(); k++) {
		_round.delivered[k] += GetDeliveryAmount(EncodeCargoIndustryMonitor(_round.company, veg, _round.shops[k]), true);
		all_took &= _round.delivered[k] > 0;
		shops += fmt::format(",shop {} took {}", _round.shops[k], _round.delivered[k]);
	}
	uint made = 0;
	for (const auto &p : greenhouse->Produced()) {
		if (p.cargo == veg) made = p.history[THIS_MONTH].production + p.history[LAST_MONTH].production;
	}
	const GoodsEntry &ge = loading->goods[veg];
	IConsolePrint(CC_INFO, "roundstate,greenhouse made {} in two months,rating {},train {},van {}", made, ge.HasRating() ? fmt::format("{}", ge.rating) : "none",
			VehicleState(train), VehicleState(van));
	const auto plan = [&](StationID id) {
		const Station *st = Station::GetIfValid(id);
		if (st == nullptr || st->goods[veg].data == nullptr) return std::string{"none"};
		const GoodsEntryData &data = *st->goods[veg].data;
		std::string via;
		for (const auto &[hop, flow] : data.planned_via) via += fmt::format(" {}:{}", hop, flow);
		std::string ends;
		for (const auto &entry : data.routes) ends += fmt::format(" {}:{}{}", entry.second.Destination(), entry.second.flow, entry.second.Usable() ? "" : " unusable");
		return fmt::format("via{} routes{}", via, ends);
	};
	IConsolePrint(CC_INFO, "roundplan,loading {},town {},first bay {}", plan(_round.loading), plan(_round.town), plan(_round.bays[0]));
	const bool town_accepts = town->goods[veg].status.Test(GoodsEntry::State::Acceptance);
	const auto bay_state = [&](StationID id) {
		const Station *st = Station::GetIfValid(id);
		if (st == nullptr) return std::string{"gone"};
		std::string reached;
		for (const IndustryListEntry &entry : st->industries_near) reached += fmt::format(" {}", entry.industry->index);
		return fmt::format("{} accepts {},reaches{}", id, st->goods[veg].status.Test(GoodsEntry::State::Acceptance) ? "yes" : "no", reached);
	};
	uint van_capacity = 0;
	for (const Vehicle *part = van; part != nullptr; part = part->Next()) {
		if (part->cargo_type == veg) van_capacity += part->cargo_cap;
	}
	IConsolePrint(CC_INFO, "roundbays,{},{},van holds {},last stop {}", bay_state(_round.bays[0]), bay_state(_round.bays[1]), van_capacity, van->last_station_visited);
	IConsolePrint(CC_INFO, "round,waiting loading {},town {},bays {} {},train {},van {},town accepts {}{}", waiting(_round.loading), waiting(_round.town),
			waiting(_round.bays[0]), waiting(_round.bays[1]), CarriedOf(train, veg), CarriedOf(van, veg), town_accepts ? "yes" : "no", shops);
	if (town_accepts || !town->industries_near.empty()) {
		IConsolePrint(CC_ERROR, "Round BROKEN: the town station takes vegetables");
	} else if (all_took) {
		IConsolePrint(CC_INFO, "Round ok: both shops took vegetables through their bays");
	} else {
		IConsolePrint(CC_INFO, "Round waiting");
	}
}

void RunReachRound(bool build)
{
	Kit kit;
	kit.company = TestCompany();
	const std::string missing = PickKinds(kit);
	if (!missing.empty()) {
		IConsolePrint(CC_ERROR, "Round BROKEN: {}", missing);
		return;
	}
	if (!build) {
		CheckRound(kit.veg);
		return;
	}
	Company::Get(kit.company)->money = 1'000'000'000;
	AutoRestoreBackup distant(_settings_game.station.distant_join_stations, true);
	const Row row = BuildRound(kit);
	static constexpr std::string_view STATES[] = {"ok", "FAIL", "skip"};
	IConsolePrint(row.state == RowState::Ok ? CC_INFO : CC_ERROR, "reach,round,{},{}", STATES[to_underlying(row.state)], row.detail);
}

/** The generation scan: stations past reach, buildings in rings, traders too close, water sides missing and greenhouses off the town edge. */
void RunReachScan()
{
	std::vector<std::string> crowded;
	std::vector<std::string> near_trader;
	std::vector<std::string> dry;
	std::vector<std::string> off_band;
	const auto name = [](const Industry *industry) { return fmt::format("{} {} at {}x{}", GetString(GetIndustrySpec(industry->type)->name), industry->index, TileX(industry->location.tile), TileY(industry->location.tile)); };
	worldgen::IndustryRegionScope scope;
	for (const Industry *industry : Industry::Iterate()) {
		if (IndustryRingHoldsBlocker(industry)) crowded.push_back(name(industry));
		if (IndustryNearTrader(industry)) near_trader.push_back(name(industry));
		if (IndustryLacksWaterSide(industry)) dry.push_back(name(industry));
		if (worldgen::EffectiveIndustryRegion(industry->type) != worldgen::IndustryRegion::TownEdge) continue;
		const uint nearest = NearestTownCentre(industry->location.tile);
		if (nearest <= 16 || nearest > 24) off_band.push_back(fmt::format("{} {} from a centre", name(industry), nearest));
	}
	for (const auto *list : {&crowded, &near_trader, &dry, &off_band}) {
		for (size_t i = 0; i < std::min<size_t>(list->size(), 5); i++) IConsolePrint(CC_WARNING, "  {}", (*list)[i]);
	}
	const uint out_of_reach = CountStationsOutOfReach();
	const bool ok = out_of_reach == 0 && crowded.empty() && near_trader.empty() && dry.empty() && off_band.empty();
	IConsolePrint(ok ? CC_INFO : CC_ERROR, "Reach scan {}: {} stations out of reach, {} rings crowded, {} beside a trader, {} without water, {} town edge industries off the band",
			ok ? "ok" : "BROKEN", out_of_reach, crowded.size(), near_trader.size(), dry.size(), off_band.size());
}

} // namespace

static bool ConPeepsReach(std::span<std::string_view> argv)
{
	if (argv.size() < 2 || (argv[1] != "test" && argv[1] != "scan" && argv[1] != "round")) {
		IConsolePrint(CC_HELP, "Freight reach tests. Usage: 'peeps_reach test [row]' builds one fixture per blueprint row on free lots and checks it, 'peeps_reach scan' checks the map as generated, "
				"'peeps_reach round' lays a train from a greenhouse to a town platform and a van on to two shops' bays, on a lot by a town of 2000 or more, 'peeps_reach round check' prints where the vegetables are and whether both shops took some.");
		return true;
	}
	if (argv[1] == "round") {
		RunReachRound(argv.size() < 3 || argv[2] != "check");
	} else if (argv[1] == "scan") {
		RunReachScan();
	} else {
		RunReachTests(argv.size() > 2 ? argv[2] : std::string_view{});
	}
	return true;
}

void RegisterPeepReachCommands()
{
	IConsole::CmdRegister("peeps_reach", ConPeepsReach, ConHookPeepsTest);
}
