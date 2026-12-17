/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_crew.cpp Industry crews: the jobs an industry holds, the shifts its workers put in, the contractors covering the rest, the stocks a factory works off and the intakes that close when they are full. */

#include "../stdafx.h"
#include "peep_internal.h"
#include "peep_walkpair.h"
#include "peep_walk.h"
#include "../cargotype.h"
#include "../company_func.h"
#include "../core/backup_type.hpp"
#include "../debug.h"
#include "../industry_sizes.h"
#include "../industry.h"
#include "../industry_site.h"
#include "../industry_map.h"
#include "../newgrf_badge.h"
#include "../news_func.h"
#include "../openttd.h"
#include "../order_base.h"
#include "../ship.h"
#include "../station_base.h"
#include "../station_func.h"
#include "../strings_func.h"
#include "../viewport_func.h"
#include "../window_func.h"
#include "../worldgen/industry_regions.h"
#include "../table/strings.h"

#include <algorithm>
#include <array>
#include <numeric>
#include <optional>
#include <span>
#include <vector>

#include "../safeguards.h"

IndustryID _peep_watch_industry = IndustryID::Invalid();

/** Jobs at an industry type the table below does not know. */
static constexpr uint16_t CREW_UNKNOWN_JOBS = 8;
/** Recent deliveries count in these parts of a unit. */
static constexpr uint DELIVERY_AVERAGE_ONE = PEEP_PACE_ONE;
/** Each peep day moves recent deliveries a quarter of the way to that day's, a shift by this many bits. */
static constexpr uint DELIVERY_AVERAGE_SHIFT = 2;
/**
 * A factory or power station anyone needs input from has room for at least this many tonnes, two loads of the 26 t tipper semi. Its intake reopens at
 * half, so it then still has room for a whole load (DESIGN.md One demand rule).
 */
static constexpr uint ROOM_LEAST_TONNES = 52;
/** The most a warehouse holds, under the 16 bits a stock fits in. Deliveries stop at the room, so a stock never passes it. */
static constexpr uint WAREHOUSE_MAX = 0xC000;
/** Contractors work this share of the shifts an industry's own workers leave undone, in #PEEP_OUTPUT_ONE parts, so one nobody brings workers to runs at a quarter. */
static constexpr uint CONTRACTOR_SHARE = PEEP_OUTPUT_ONE / 4;
/** Peep days a crew falls short before contractors come. */
static constexpr uint8_t CONTRACTOR_DELAY_DAYS = 2;
/** Peep days contractors stay at least once they come. */
static constexpr uint8_t CONTRACTOR_STAY_DAYS = 10;
/** Contractors no longer needed leave this share of their surplus each peep day, in #PEEP_OUTPUT_ONE parts, at least one. */
static constexpr uint CONTRACTOR_LEAVE_SHARE = PEEP_OUTPUT_ONE / 4;
/**
 * Whether @p tile is a tile of @p industry that stays its own while it stands, so its crew can work there. A vanilla oil rig tile with another
 * below it never does, since once built it turns into the industry's dock station (MakeIndustryTileBigger), as in FIRS fishing grounds.
 */
bool IsPeepCrewTile(const Industry *industry, TileIndex tile)
{
	if (!industry->TileBelongsToIndustry(tile)) return false;
	if (GetIndustryGfx(tile) != GFX_OILRIG_1) return true;
	const TileIndex below = tile + TileDiffXY(0, 1);
	return !industry->TileBelongsToIndustry(below) || GetIndustryGfx(below) != GFX_OILRIG_1;
}

/** The tile of @p industry nearest its middle that stays its own. The southernmost of its tiles always does, so there is one. */
TileIndex IndustryMiddleTile(const Industry *industry)
{
	const TileArea &area = industry->location;
	const TileIndex middle = TileXY(TileX(area.tile) + area.w / 2, TileY(area.tile) + area.h / 2);
	TileIndex best = INVALID_TILE;
	uint best_distance = UINT_MAX;
	for (TileIndex tile : area) {
		if (!IsPeepCrewTile(industry, tile)) continue;
		const uint distance = DistanceManhattan(tile, middle);
		if (distance < best_distance) {
			best = tile;
			best_distance = distance;
		}
	}
	return best;
}

/** The tile of @p industry its workers go to: a fish farm's shore base, where the workboat takes them on, else the middle of the site. */
TileIndex IndustryWorkTile(const Industry *industry)
{
	const TileIndex base = IsPeepFishFarmType(industry->type) ? PeepFishFarmBaseTile(industry) : INVALID_TILE;
	return base != INVALID_TILE ? base : IndustryMiddleTile(industry);
}

/** What a primary makes of a cargo a peep day at its type's starting production rate, in kilograms or litres, sized as a large real farm, mine or well (DESIGN.md Demand model). */
struct DailyAmount {
	CargoLabel label;
	uint32_t kilograms;
};
static constexpr std::array PRODUCER_DAILY = {
	DailyAmount{CargoLabel{"GRAI"}, 5'000},   // Arable farm of 300 ha.
	DailyAmount{CargoLabel{"BEAN"}, 2'000},   // Its soy.
	DailyAmount{CargoLabel{"MILK"}, 5'000},   // Dairy farm of 200 cows.
	DailyAmount{CargoLabel{"LVST"}, 2'000},   // Mixed farm.
	DailyAmount{CargoLabel{"EGGS"}, 500},     // Its 10,000 hens.
	DailyAmount{CargoLabel{"WOOL"}, 50},
	DailyAmount{CargoLabel{"VEG_"}, 5'000},   // Greenhouse of 4 ha of tunnels.
	DailyAmount{CargoLabel{"FISH"}, 3'000},
	DailyAmount{CargoLabel{"FICR"}, 2'000},   // Cotton farm.
	DailyAmount{CargoLabel{"OIL_"}, 20'000},  // Oil wells pumping 120 barrels.
	DailyAmount{CargoLabel{"COAL"}, 500'000},
	DailyAmount{CargoLabel{"IORE"}, 500'000},
	DailyAmount{CargoLabel{"SAND"}, 300'000},
	DailyAmount{CargoLabel{"WOOD"}, 100'000}, // Forest.
};

/**
 * Jobs at an industry type, from real plants of the producer table's sizes (DESIGN.md Demand model). A type is known by the first cargo its set lists it making,
 * or with none, the first it takes, and by whether it stands at sea, so a sea type never takes a land type's row. A sea type is also known by the first cargo it takes, so a fish farm never takes the fishing grounds' row. The jobs of a boat crew type (#IsPeepBoatCrewType) are one boat's crew.
 */
struct CrewFigure {
	CargoLabel makes;
	CargoLabel takes;
	uint16_t jobs;
	bool at_sea = false;
	uint16_t day_tonnes = 0; ///< Most of its inputs a factory works a peep day at its table figures, or 0 for no limit (DESIGN.md Industry giants).
};
static constexpr std::array CREW_FIGURES = {
	CrewFigure{CargoLabel{"GRAI"}, CT_INVALID, 5},           // Arable farm.
	CrewFigure{CargoLabel{"MILK"}, CT_INVALID, 6},           // Dairy farm.
	CrewFigure{CargoLabel{"LVST"}, CT_INVALID, 8},           // Mixed farm.
	CrewFigure{CargoLabel{"VEG_"}, CT_INVALID, 20},          // Greenhouse.
	/* A Norwegian salmon site harvesting about 1,100 t a year, the fish row's 3 t a day, has 5 to 8 on site, so 6 go out on its workboat (DESIGN.md Sea industries). */
	CrewFigure{CargoLabel{"FISH"}, CargoLabel{"GRAI"}, 6, true}, // Fish farm.
	CrewFigure{CargoLabel{"FISH"}, CT_INVALID, 3, true},     // Fishing grounds: one Cape Spear Trawler's crew, which carries a ground's whole catch (DESIGN.md Sea industries).
	CrewFigure{CargoLabel{"SAND"}, CT_INVALID, 4, true},     // Sand bank: one Zeeland Hopper Dredger's crew, 2 plus 2 for its 2,000 t.
	CrewFigure{CargoLabel{"FICR"}, CT_INVALID, 6},           // Cotton farm.
	CrewFigure{CargoLabel{"OIL_"}, CT_INVALID, 10},          // Oil wells.
	/* A small manned platform of the southern North Sea has about 24 aboard. Its minimum crew runs it whatever it pumps, so the figure does not follow the wells' jobs per barrel. */
	CrewFigure{CargoLabel{"OIL_"}, CargoLabel{"BRED"}, 24, true}, // Offshore platform.
	CrewFigure{CargoLabel{"COAL"}, CT_INVALID, 120},         // Coal mine.
	CrewFigure{CargoLabel{"IORE"}, CT_INVALID, 120},         // Iron ore mine.
	CrewFigure{CargoLabel{"SAND"}, CT_INVALID, 20},          // Sand pit.
	CrewFigure{CargoLabel{"WOOD"}, CT_INVALID, 15},          // Forest.
	CrewFigure{CargoLabel{"BRED"}, CargoLabel{"GRAI"}, 25, false, 6}, // Bakery.
	CrewFigure{CargoLabel{"DAIR"}, CargoLabel{"MILK"}, 20, false, 5}, // Dairy.
	CrewFigure{CargoLabel{"MEAT"}, CargoLabel{"LVST"}, 40, false, 5}, // Abattoir.
	CrewFigure{CargoLabel{"BUGS"}, CargoLabel{"GRAI"}, 15, false, 4}, // Bug farm.
	CrewFigure{CargoLabel{"PETR"}, CargoLabel{"OIL_"}, 100, false, 22}, // Oil refinery.
	CrewFigure{CT_INVALID, CargoLabel{"COAL"}, 60},          // Power station.
	CrewFigure{CargoLabel{"STEL"}, CargoLabel{"IORE"}, 300, false, 12}, // Steel mill.
	CrewFigure{CargoLabel{"GLAS"}, CargoLabel{"SAND"}, 60, false, 5}, // Glass works.
	CrewFigure{CargoLabel{"TEXT"}, CargoLabel{"FICR"}, 80, false, 6}, // Textile mill.
	CrewFigure{CargoLabel{"PLAS"}, CargoLabel{"CHEM"}, 50, false, 4}, // Plastics plant.
	CrewFigure{CargoLabel{"CLTH"}, CargoLabel{"TEXT"}, 120, false, 6}, // Clothing factory.
	CrewFigure{CargoLabel{"FURN"}, CargoLabel{"WOOD"}, 60, false, 3}, // Furniture factory.
	CrewFigure{CargoLabel{"GOOD"}, CargoLabel{"STEL"}, 100, false, 6}, // Household goods factory.
	CrewFigure{CargoLabel{"MEDS"}, CargoLabel{"CHEM"}, 80, false, 4}, // Pharma lab.
};

/** Industry types that run on any one of their inputs: vanilla ones, stores, and those whose set gives them the peeps/any_input badge. */
static std::vector<bool> _industry_any_input;
/** By industry type, the hours its crew works, from its set's badges. */
static std::vector<PeepIndustryHours> _industry_hours;
/** Jobs by industry type, from #CREW_FIGURES. */
static std::vector<uint16_t> _industry_crew_figures;
/** By industry type, the tonnes of #CrewFigure::day_tonnes. */
static std::vector<uint16_t> _industry_day_tonnes;
/** By industry type, whether the crews of the ships loading its catch are its workers (#IsPeepBoatCrewType). */
static std::vector<bool> _industry_boat_crews;
/** By industry type, whether it is an offshore platform (#IsPeepPlatformType). */
static std::vector<bool> _industry_platform;
/** By industry type, whether it is a fish farm (#IsPeepFishFarmType). */
static std::vector<bool> _industry_fish_farm;
/** Industry types that take coal first and make nothing: the power stations, whose coal the towns in reach burn (peep_power.cpp). */
static std::vector<bool> _industry_power;
static std::vector<IndustryType> _power_types; ///< The types #_industry_power flags, so a search for power stations skips the rest.
/** By cargo type, what a primary makes of it a peep day at its type's starting rate, in #OUTPUT_PART_BITS parts of a unit, or 0 for a cargo #PRODUCER_DAILY lacks. */
static std::array<uint64_t, NUM_CARGO> _producer_daily;
/** By cargo type, the peep days of it a taker keeps in stock (#PeepStockDays). */
static std::array<uint8_t, NUM_CARGO> _stock_days;
/** Cargos a taker keeps #FRESH_STOCK_DAYS of: fresh food and livestock (DESIGN.md One demand rule). */
static constexpr std::array FRESH_CARGOS = {
	CargoLabel{"MILK"}, CargoLabel{"EGGS"}, CargoLabel{"VEG_"}, CargoLabel{"FISH"}, CargoLabel{"DAIR"}, CargoLabel{"MEAT"},
	CargoLabel{"BUGS"}, CargoLabel{"BRED"}, CargoLabel{"LVST"},
};
/** Cargos a taker keeps #MADE_STOCK_DAYS of: made goods. Every other cargo is bulk. */
static constexpr std::array MADE_CARGOS = {
	CargoLabel{"GOOD"}, CargoLabel{"CLTH"}, CargoLabel{"FURN"}, CargoLabel{"MEDS"}, CargoLabel{"GLAS"}, CargoLabel{"STEL"},
	CargoLabel{"PLAS"}, CargoLabel{"TEXT"},
};
/** What a plant has left over as it makes its main product. Its buyers never set the plant's orders or pace (docs/design/slop.md). */
static constexpr std::array BYPRODUCT_CARGOS = {
	CargoLabel{"SLOP"},
};
static CargoTypes _byproducts; ///< The cargo types of #BYPRODUCT_CARGOS in this game.
static constexpr uint8_t FRESH_STOCK_DAYS = 3;
static constexpr uint8_t MADE_STOCK_DAYS = 7;
static constexpr uint8_t BULK_STOCK_DAYS = 14;

/** Label of the first valid cargo in @p cargos, or #CT_INVALID. */
template <typename Cargos>
static CargoLabel FirstCargoLabel(const Cargos &cargos)
{
	for (const CargoType cargo : cargos) {
		if (IsValidCargoType(cargo)) return CargoSpec::Get(cargo)->label;
	}
	return CT_INVALID;
}

void BuildPeepIndustryTypes()
{
	_producer_daily.fill(0);
	for (const DailyAmount &amount : PRODUCER_DAILY) {
		const CargoType cargo = GetCargoTypeByLabel(amount.label);
		if (!IsValidCargoType(cargo)) continue;
		_producer_daily[cargo] = (static_cast<uint64_t>(amount.kilograms) * CargoSpec::Get(cargo)->UnitsPerBaseUnit() << OUTPUT_PART_BITS) / 1000;
	}

	_stock_days.fill(BULK_STOCK_DAYS);
	for (const CargoLabel label : FRESH_CARGOS) {
		const CargoType cargo = GetCargoTypeByLabel(label);
		if (IsValidCargoType(cargo)) _stock_days[cargo] = FRESH_STOCK_DAYS;
	}
	for (const CargoLabel label : MADE_CARGOS) {
		const CargoType cargo = GetCargoTypeByLabel(label);
		if (IsValidCargoType(cargo)) _stock_days[cargo] = MADE_STOCK_DAYS;
	}
	_byproducts.Reset();
	for (const CargoLabel label : BYPRODUCT_CARGOS) {
		const CargoType cargo = GetCargoTypeByLabel(label);
		if (IsValidCargoType(cargo)) _byproducts.Set(cargo);
	}

	_industry_any_input.assign(NUM_INDUSTRYTYPES, true);
	_industry_hours.assign(NUM_INDUSTRYTYPES, PeepIndustryHours::Day);
	_industry_crew_figures.assign(NUM_INDUSTRYTYPES, CREW_UNKNOWN_JOBS);
	_industry_day_tonnes.assign(NUM_INDUSTRYTYPES, 0);
	_industry_power.assign(NUM_INDUSTRYTYPES, false);
	_industry_boat_crews.assign(NUM_INDUSTRYTYPES, false);
	_industry_platform.assign(NUM_INDUSTRYTYPES, false);
	_industry_fish_farm.assign(NUM_INDUSTRYTYPES, false);
	_power_types.clear();
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		const IndustrySpec *spec = GetIndustrySpec(type);
		const bool takes_nothing = std::ranges::none_of(spec->accepts_cargo, [](CargoType cargo) { return IsValidCargoType(cargo); });
		const bool makes_cargo = std::ranges::any_of(spec->produced_cargo, [](CargoType cargo) { return IsValidCargoType(cargo); });
		const bool at_sea = spec->behaviour.Test(IndustryBehaviour::BuiltOnWater);
		_industry_boat_crews[type] = at_sea && takes_nothing && makes_cargo;
		const CargoLabel makes = FirstCargoLabel(spec->produced_cargo);
		/* Oil, so a fish farm, which also takes cargo at sea, is no platform. */
		_industry_platform[type] = at_sea && !takes_nothing && makes == CargoLabel{"OIL_"};
		_industry_fish_farm[type] = at_sea && !takes_nothing && makes == CargoLabel{"FISH"};
		const CargoLabel takes = makes == CT_INVALID ? FirstCargoLabel(spec->accepts_cargo) : CT_INVALID;
		const CargoLabel row_takes = at_sea ? FirstCargoLabel(spec->accepts_cargo) : takes;
		const auto figure = std::ranges::find_if(CREW_FIGURES, [&](const CrewFigure &f) {
			return f.makes == makes && ((makes != CT_INVALID && !at_sea) || f.takes == row_takes) && f.at_sea == at_sea;
		});
		if (figure != CREW_FIGURES.end()) {
			_industry_crew_figures[type] = figure->jobs;
			_industry_day_tonnes[type] = figure->day_tonnes;
		}
		_industry_power[type] = takes == CT_COAL;
		if (_industry_power[type]) _power_types.push_back(type);
		if (spec->grf_prop.grffile == nullptr || IsPeepStoreType(type)) continue;
		_industry_any_input[type] = false;
		for (const BadgeID index : spec->badges) {
			const Badge *badge = GetBadge(index);
			if (badge == nullptr) continue;
			if (badge->label == "peeps/any_input") _industry_any_input[type] = true;
			if (badge->label == "peeps/two_shifts") _industry_hours[type] = PeepIndustryHours::TwoShifts;
			if (badge->label == "peeps/round_the_clock") _industry_hours[type] = PeepIndustryHours::RoundTheClock;
		}
	}
}

/**
 * The hours the crews of industry @p type work, which shift plants roster by. A type its set gives no hours badge, and every store, works by day. A
 * platform reads as day too, since its crew keeps its own rota aboard (#PeepReceivingClass receives there at any hour).
 */
PeepIndustryHours PeepIndustryHoursOf(IndustryType type)
{
	if (IsPeepBoatCrewType(type)) return PeepIndustryHours::Day;
	return type < _industry_hours.size() ? _industry_hours[type] : PeepIndustryHours::Day;
}

uint PeepStockDays(CargoType cargo)
{
	if (!IsValidCargoType(cargo)) return BULK_STOCK_DAYS;
	return _stock_days[cargo];
}

bool IsPeepBoatCrewType(IndustryType type)
{
	return type < _industry_boat_crews.size() && _industry_boat_crews[type];
}

bool IsPeepPlatformType(IndustryType type)
{
	return type < _industry_platform.size() && _industry_platform[type];
}

bool IsPeepFishFarmType(IndustryType type)
{
	return type < _industry_fish_farm.size() && _industry_fish_farm[type];
}

/** The food cargos a platform takes and its crew eats: bread, dairy, meat and vegetables (DESIGN.md Sea industries). */
static constexpr std::array PLATFORM_FOODS = {CargoLabel{"BRED"}, CargoLabel{"DAIR"}, CargoLabel{"MEAT"}, CargoLabel{"VEG_"}};
/** The cargo a platform's drilling burns, the one input that is not food: diesel for the rig, cranes and generators (DESIGN.md Sea industries, Round 8). */
static constexpr CargoLabel PLATFORM_DRILLING{"PETR"};
/** Days each store aboard a platform lasts: one food alone feeds the full crew a stay, and the fuel feeds the drilling as long (default). */
static constexpr uint PLATFORM_STORE_DAYS = 14;
/**
 * Tonnes a platform's drilling burns a peep day, well under what its extra oil refines into (user, 2026-12-16).
 * One small tanker serves several platforms (DESIGN.md Sea industries, Round 8).
 */
static constexpr uint PLATFORM_DRILLING_TONNES = 1;

CargoType PeepPlatformDrillingCargo()
{
	return GetCargoTypeByLabel(PLATFORM_DRILLING);
}

static bool IsPlatformFood(CargoType cargo)
{
	return IsValidCargoType(cargo) && std::ranges::find(PLATFORM_FOODS, CargoSpec::Get(cargo)->label) != PLATFORM_FOODS.end();
}

/** Grams of food a crew member aboard a platform eats a peep day: a townsperson's four foods together (DESIGN.md Sea industries). */
static uint64_t PlatformMealGrams()
{
	uint64_t grams = 0;
	for (uint food = 0; food < PEEP_FOODS; food++) grams += PeepFoodGramsPerHead(static_cast<PeepFood>(food));
	return grams;
}

uint PeepPlatformFood(const Industry *industry)
{
	uint food = 0;
	for (const Industry::AcceptedCargo &accepted : industry->Accepted()) {
		if (IsPlatformFood(accepted.cargo)) food += accepted.waiting;
	}
	return food;
}

/** The jobs @p industry hires peeps for: all of @p crew's jobs, or none at a boat-crewed ground, which ships' crews work, or at a platform, which no crew boat reaches yet. */
uint16_t PeepCrewHiredJobs(const PeepCrew &crew, const Industry *industry)
{
	if (IsPeepBoatCrewType(industry->type)) return 0;
	/* The crew works the pens, so with no workboat way out to them nobody is hired and contractors work it (DESIGN.md Sea industries). */
	if (IsPeepFishFarmType(industry->type)) return PeepWorkboatReaches(industry) ? crew.jobs : 0;
	if (IsPeepPlatformType(industry->type)) {
		/* Two crews for each job, hired only while a crew boat base is in reach (DESIGN.md Sea industries, Round 2). */
		const PeepPlatform *platform = GetPeepPlatform(industry->index);
		return platform != nullptr && platform->dock != StationID::Invalid() ? crew.jobs * 2 : 0;
	}
	return crew.jobs;
}

bool IsPeepShiftPlantTile(TileIndex tile)
{
	if (!IsTileType(tile, TileType::Industry)) return false;
	const Industry *industry = Industry::GetByTile(tile);
	const PeepCrew *crew = PeepIndustryCrew(industry->index);
	return crew != nullptr && crew->tile == tile && PeepIndustryHoursOf(industry->type) != PeepIndustryHours::Day;
}

/** Whether industries of @p type take coal first and make nothing, so the towns in reach burn their coal. */
static bool IsPeepPowerType(IndustryType type)
{
	return type < _industry_power.size() && _industry_power[type];
}

std::span<const IndustryType> PeepPowerTypes()
{
	return _power_types;
}

/** The input slot of @p industry whose coal the towns in its reach burn, when it is a power station whose stock the engine keeps. */
std::optional<size_t> PeepPowerInput(const Industry *industry)
{
	if (!IsPeepPowerType(industry->type)) return std::nullopt;
	auto crew = _peep_world.crews.find(industry->index);
	if (crew == _peep_world.crews.end() || crew->second.stocks.empty()) return std::nullopt;
	const CargoType coal = GetCargoTypeByLabel(CT_COAL);
	const int input = IsValidCargoType(coal) ? industry->GetCargoAcceptedIndex(coal) : -1;
	if (input < 0) return std::nullopt;
	return static_cast<size_t>(input);
}

uint16_t PeepCrewFigure(IndustryType type)
{
	return type < _industry_crew_figures.size() ? _industry_crew_figures[type] : CREW_UNKNOWN_JOBS;
}

static uint64_t PeepTableDaily(CargoType cargo)
{
	return IsValidCargoType(cargo) ? _producer_daily[cargo] : 0;
}

/** The cargo of a produced slot and the rate it is made at. */
struct SlotRate {
	CargoType cargo = INVALID_CARGO;
	uint8_t rate = 0;
};

/**
 * What an industry of @p type makes of produced slot @p slot a peep day at full output off an island, in #OUTPUT_PART_BITS parts of a unit. Its cargo makes its table amount at the type's starting
 * rate and follows the rate in proportion, so each smooth economy step changes the amount by the same share as the rate. A cargo the table lacks makes its rate in units.
 */
static uint64_t DailyAtRate(IndustryType type, size_t slot, SlotRate made)
{
	if (!IsValidCargoType(made.cargo)) return 0;
	const uint base = GetIndustrySpec(type)->production_rate[slot];
	const uint64_t at_start = _producer_daily[made.cargo];
	if (base == 0 || at_start == 0) return static_cast<uint64_t>(made.rate) << OUTPUT_PART_BITS;
	return at_start * made.rate / base;
}

static uint64_t MainlandDailyProduction(const Industry *industry, size_t slot)
{
	const Industry::ProducedCargo &p = industry->Produced()[slot];
	return DailyAtRate(industry->type, slot, {p.cargo, p.rate});
}

/** Whether @p industry has a production rate, which an island multiplies. */
static bool MakesAtRate(const Industry *industry)
{
	const IndustrySpec *spec = GetIndustrySpec(industry->type);
	return std::ranges::any_of(spec->production_rate, [](uint8_t rate) { return rate != 0; });
}

/** Whether @p industry was founded on an island (DESIGN.md Industries by region). */
static bool IsIslandIndustry(const Industry *industry)
{
	const auto crew = _peep_world.crews.find(industry->index);
	return crew != _peep_world.crews.end() && crew->second.island;
}

/** What @p industry makes of produced slot @p slot a peep day at full output, in #OUTPUT_PART_BITS parts of a unit: #ISLAND_OUTPUT times the mainland amount on an island, and its field's share on a platform. */
uint64_t PeepDailyProduction(const Industry *industry, size_t slot)
{
	const uint64_t mainland = MainlandDailyProduction(industry, slot);
	if (IsPeepPlatformType(industry->type)) return mainland * PeepPlatformField(industry->index) / PEEP_PLATFORM_FIELD_ONE;
	return IsIslandIndustry(industry) ? mainland * ISLAND_OUTPUT : mainland;
}

/** Scaled ticks in a 30 day month, the span the link graph counts its monthly figures over. */
static uint64_t MonthTicks()
{
	return 30 * DAY_TICKS * static_cast<uint64_t>(DayLengthFactor());
}

/** Scaled ticks the last economy month held, the span last month's totals ran over. */
uint64_t PeepLastMonthTicks()
{
	const EconTime::YearMonthDay &today = EconTime::CurYMD();
	EconTime::Year last_year = today.year;
	EconTime::Month last_month = today.month;
	if (last_month == 0) {
		last_year--;
		last_month = 12;
	}
	last_month--;
	const int32_t days = EconTime::ConvertYMDToDate(today.year, today.month, 1).base() - EconTime::ConvertYMDToDate(last_year, last_month, 1).base();
	return static_cast<uint64_t>(std::max(days, 1)) * DAY_TICKS * DayLengthFactor();
}

uint64_t PeepDayOfLastMonth(uint64_t total, PeepDayRounding rounding)
{
	const uint64_t ticks = PeepLastMonthTicks();
	uint64_t offset = ticks / 2;
	if (rounding == PeepDayRounding::Down) offset = 0;
	if (rounding == PeepDayRounding::Up) offset = ticks - 1;
	return (total * PEEP_TICKS_PER_DAY + offset) / ticks;
}

uint64_t PeepDayOfMonth(uint64_t monthly)
{
	const uint64_t ticks = MonthTicks();
	return (monthly * PEEP_TICKS_PER_DAY + ticks / 2) / ticks;
}

/** What slot @p slot of @p industry makes over the last economy month at full output, rounded. World generation and the production edit box show it as last month's, so the window reads the day's figure. */
uint PeepLastMonthProduction(const Industry *industry, size_t slot)
{
	const uint64_t parts = PeepDailyProduction(industry, slot) * PeepLastMonthTicks() / PEEP_TICKS_PER_DAY;
	return ClampTo<uint>((parts + (1ULL << (OUTPUT_PART_BITS - 1))) >> OUTPUT_PART_BITS);
}

/** What slot @p slot of @p industry makes a peep day at full output, to the nearest unit, which the production edit box starts from. */
uint64_t PeepFullCrewDay(const Industry *industry, size_t slot)
{
	return (PeepDailyProduction(industry, slot) + (1ULL << (OUTPUT_PART_BITS - 1))) >> OUTPUT_PART_BITS;
}

/** The rate at which slot @p slot of @p industry makes @p units a peep day at full output, so the production edit box takes the amount it shows. */
uint8_t PeepRateForDay(const Industry *industry, size_t slot, uint64_t units)
{
	const Industry::ProducedCargo &p = industry->Produced()[slot];
	/* A billion units a day is far past rate 255, and keeps the shifts below inside 64 bits. */
	uint64_t daily = std::min<uint64_t>(units, 1'000'000'000) << OUTPUT_PART_BITS;
	if (IsPeepPlatformType(industry->type)) {
		daily = daily * PEEP_PLATFORM_FIELD_ONE / std::max<uint>(1, PeepPlatformField(industry->index));
	} else if (IsIslandIndustry(industry)) {
		daily /= ISLAND_OUTPUT;
	}
	const uint base = GetIndustrySpec(industry->type)->production_rate[slot];
	const uint64_t at_start = IsValidCargoType(p.cargo) ? _producer_daily[p.cargo] : 0;
	if (base == 0 || at_start == 0) return ClampTo<uint8_t>(daily >> OUTPUT_PART_BITS);
	return ClampTo<uint8_t>((daily * base + at_start / 2) / at_start);
}

/** Slot of the main input of @p industry, the first its set lists, which its other inputs wait for. Nothing for one that runs on any one input. */
static std::optional<size_t> MainInput(const Industry *industry)
{
	if (industry->type >= _industry_any_input.size() || _industry_any_input[industry->type]) return std::nullopt;
	const auto accepted = industry->Accepted();
	std::optional<size_t> main;
	uint inputs = 0;
	for (size_t input = 0; input < accepted.size(); input++) {
		if (!IsValidCargoType(accepted[input].cargo)) continue;
		if (!main.has_value()) main = input;
		inputs++;
	}
	return inputs >= 2 ? main : std::nullopt;
}

/**
 * The valid cargos of @p inputs, what an industry of @p type takes in its set's order, as slots of cargos any one of which will do
 * (docs/ui/industry-window.md). A fish farm makes half its fish with no feed, so its feed is an extra.
 */
std::vector<PeepInputSlot> PeepInputSlots(IndustryType type, std::span<const CargoType> inputs)
{
	const bool store = IsPeepStoreType(type);
	const bool platform = IsPeepPlatformType(type);
	const bool any_input = type >= _industry_any_input.size() || _industry_any_input[type];
	std::vector<PeepInputSlot> slots;
	for (const CargoType cargo : inputs) {
		if (!IsValidCargoType(cargo)) continue;
		const auto replaces = [&](const PeepInputSlot &slot) {
			const CargoType other = slot.cargos.front();
			if (store) return PeepShareShelf(type, other, cargo);
			if (platform) return IsPlatformFood(other) && IsPlatformFood(cargo);
			return any_input;
		};
		if (const auto slot = std::ranges::find_if(slots, replaces); slot != slots.end()) {
			slot->cargos.push_back(cargo);
			continue;
		}
		PeepInputNeed need = slots.empty() ? PeepInputNeed::Needed : PeepInputNeed::Extra;
		if (store) need = PeepStorePicksShelf(type) ? PeepInputNeed::PickedShelf : PeepInputNeed::Shelf;
		if (platform) need = IsPlatformFood(cargo) ? PeepInputNeed::Needed : PeepInputNeed::Extra;
		if (IsPeepFishFarmType(type)) need = PeepInputNeed::Extra;
		slots.push_back({need, {cargo}});
	}
	return slots;
}

/** Whether @p cargo spoils in stock: refrigerated cargo and livestock. */
static bool IsPerishable(CargoType cargo)
{
	return IsCargoInClass(cargo, CargoClass::Refrigerated) || CargoSpec::Get(cargo)->label == CT_LIVESTOCK;
}

/** Whether @p cargo spoils in the stock of @p industry. A platform's cold stores keep its food (default). */
static bool StockSpoils(const Industry *industry, CargoType cargo)
{
	return IsPerishable(cargo) && !IsPeepPlatformType(industry->type);
}

/**
 * Whether the engine keeps the stock of @p industry: it has inputs, and its set does not work them off in its own production callbacks. One that takes the cargo peeps ride
 * stays out, since its tiles take workers whether its intake is open or closed, and so does a store, whose cargo goes on its shelves or is used up.
 */
static bool TakesStock(const Industry *industry)
{
	if (IsPeepStoreType(industry->type)) return false;
	const IndustrySpec *spec = GetIndustrySpec(industry->type);
	if (spec->callback_mask.Any({IndustryCallbackMask::ProductionCargoArrival, IndustryCallbackMask::Production256Ticks})) return false;
	const CargoType workers = PeepCargo();
	if (IsValidCargoType(workers) && industry->IsCargoAccepted(workers)) return false;
	return industry->IsCargoAccepted();
}

/** Tonnes of all its inputs together an industry of @p type working @p work_share can work a peep day, in #DELIVERY_AVERAGE_ONE parts. Nothing for a type without a limit. */
static std::optional<uint64_t> WorkLimitAt(IndustryType type, uint work_share)
{
	const uint tonnes = type < _industry_day_tonnes.size() ? _industry_day_tonnes[type] : 0;
	if (tonnes == 0) return std::nullopt;
	return static_cast<uint64_t>(tonnes) * DELIVERY_AVERAGE_ONE * work_share / INDUSTRY_SHARE_ONE;
}

static std::optional<uint64_t> WorkLimit(const Industry *industry)
{
	return WorkLimitAt(industry->type, industry->work_share);
}

/** @p pace of @p cargo, held to the #WorkLimit of @p industry. */
static uint64_t LimitPace(const Industry *industry, CargoType cargo, uint64_t pace)
{
	const std::optional<uint64_t> limit = WorkLimit(industry);
	return limit.has_value() ? std::min<uint64_t>(pace, *limit * CargoSpec::Get(cargo)->UnitsPerBaseUnit()) : pace;
}

/** Units of @p cargo a platform's drilling burns a peep day: #PLATFORM_DRILLING_TONNES turned into units by the cargo's weight, rounded up. */
static uint PlatformDrillingDay(CargoType cargo)
{
	const CargoSpec *spec = CargoSpec::Get(cargo);
	/* A cargo's weight is in 1/16 t per base unit. */
	const uint sixteenths = PLATFORM_DRILLING_TONNES * 16 * spec->UnitsPerBaseUnit();
	const uint weight = std::max<uint>(1, spec->weight);
	return (sixteenths + weight - 1) / weight;
}

/** Units of food @p cargo platform @p industry has room for: #PLATFORM_STORE_DAYS of its full crew's eating, whatever the other foods bring. */
static uint PlatformFoodRoom(const Industry *industry, CargoType cargo)
{
	auto crew = _peep_world.crews.find(industry->index);
	const uint64_t jobs = crew != _peep_world.crews.end() ? crew->second.jobs : 0;
	return static_cast<uint>(std::min<uint64_t>(WAREHOUSE_MAX, CeilDivT<uint64_t>(jobs * PlatformMealGrams() * PLATFORM_STORE_DAYS, GramsPerUnit(cargo))));
}

static uint64_t CanMakeDay(const Industry *industry, const PeepCrew &crew, size_t slot, bool in_hand);

/** Parts in a whole share, of a plant's hour of work or of what its inputs bring and burn together. */
static constexpr uint64_t WORK_SHARE_ONE = 1 << 16;

/** Tenths of a tonne of feed a fish farm's pens eat for each tonne of fish they make (DESIGN.md One demand rule, Supply burn). */
static constexpr uint64_t FEED_TENTHS_PER_FISH = 12;

/** What a supply burn follows: what the buyers ask of the product, for the need, or what the crew is allowed to make of it, for the burn itself. */
enum class BurnBy : uint8_t {
	Asked,
	Rate,
};

/** Slot of the product a supply burn at @p industry follows, its first. */
static std::optional<size_t> BurnProduct(const Industry *industry)
{
	const auto produced = industry->Produced();
	for (size_t slot = 0; slot < produced.size(); slot++) {
		if (IsValidCargoType(produced[slot].cargo)) return slot;
	}
	return std::nullopt;
}

/**
 * What input @p input of @p industry burns a peep day to make its product, were it the only one burned, in #OUTPUT_PART_BITS parts of a unit (DESIGN.md One
 * demand rule, Supply burn): the full burn at the product's key, its can-make, and in proportion to @p by below it. A platform's drilling burns
 * #PLATFORM_DRILLING_TONNES of fuel at full, so its fuel never asks past that whatever the oil's buyers ask. A fish farm's pens eat #FEED_TENTHS_PER_FISH
 * of feed. Nothing for other inputs.
 */
static uint64_t SupplyBurnDay(const Industry *industry, const PeepCrew &crew, size_t input, BurnBy by)
{
	const std::optional<size_t> slot = BurnProduct(industry);
	if (!slot.has_value() || *slot >= crew.linked.size()) return 0;
	const CargoType cargo = industry->Accepted()[input].cargo;
	const bool fuel = IsPeepPlatformType(industry->type) && cargo == PeepPlatformDrillingCargo();
	if (!fuel && !IsPeepFishFarmType(industry->type)) return 0;
	const uint64_t key = CanMakeDay(industry, crew, *slot, false);
	if (key == 0) return 0;
	const PeepLinkRate &link = crew.linked[*slot];
	uint64_t amount = link.asked;
	if (by == BurnBy::Rate) {
		/* Before the first rate pass the crew makes all it can, and with no buyer it makes nothing it is asked for. */
		amount = link.state == PeepLinkState::Unset ? key : (link.state == PeepLinkState::Linked ? link.rate : 0);
	}
	amount = std::min(amount, key);
	if (fuel) return (static_cast<uint64_t>(PlatformDrillingDay(cargo)) << OUTPUT_PART_BITS) * amount / key;
	const CargoSpec *fish = CargoSpec::Get(industry->Produced()[*slot].cargo);
	const CargoSpec *feed = CargoSpec::Get(cargo);
	/* By weight, which counts 1/16 t per base unit. */
	return amount * FEED_TENTHS_PER_FISH * fish->weight * feed->UnitsPerBaseUnit() / (10ULL * fish->UnitsPerBaseUnit() * std::max<uint>(1, feed->weight));
}

/**
 * What input @p input of @p industry brings a peep day for its supply burn, in #OUTPUT_PART_BITS parts of a unit: the part of the burn that the other burned
 * inputs' deliveries leave, each counted up to its even share.
 */
static uint64_t SupplyBurnFlow(const Industry *industry, const PeepCrew &crew, size_t input)
{
	std::array<uint64_t, INDUSTRY_NUM_INPUTS> burns{};
	uint64_t burned = 0;
	for (size_t other = 0; other < crew.stocks.size(); other++) {
		if (!IsValidCargoType(industry->Accepted()[other].cargo)) continue;
		burns[other] = SupplyBurnDay(industry, crew, other, BurnBy::Asked);
		if (burns[other] > 0) burned++;
	}
	if (burns[input] == 0) return 0;
	/* Rounded down, so the others never cover all of the burn and this input's flow stays above 0. */
	const uint64_t even_share = WORK_SHARE_ONE / burned;
	uint64_t covered = 0;
	for (size_t other = 0; other < crew.stocks.size(); other++) {
		if (other == input || burns[other] == 0) continue;
		const uint64_t pace = (static_cast<uint64_t>(crew.stocks[other].average) << OUTPUT_PART_BITS) / DELIVERY_AVERAGE_ONE;
		covered += std::min(pace * WORK_SHARE_ONE / burns[other], even_share);
	}
	return burns[input] - burns[input] * covered / WORK_SHARE_ONE;
}

bool IsPeepByproduct(CargoType cargo)
{
	return IsValidCargoType(cargo) && _byproducts.Test(cargo);
}

/** Whether a plant works to make @p cargo, so its buyers set the plant's orders and pace. */
static bool IsMainProduct(CargoType cargo)
{
	return IsValidCargoType(cargo) && !_byproducts.Test(cargo);
}

/**
 * What input @p input of plant @p industry brings a peep day for what its buyers ask, in #DELIVERY_AVERAGE_ONE parts (DESIGN.md One demand rule, Stock plan).
 * Each input brings the same amount, its share: a product's asked over the sum of the ratios. A secondary input of a main-input plant asks its share. The main
 * input, and each input of an any-input plant, asks what the other inputs' deliveries leave, each counted up to its share. The largest product sets it,
 * by-products left out.
 */
static uint64_t PlantFlow(const Industry *industry, const PeepCrew &crew, size_t input)
{
	const IndustrySpec *spec = GetIndustrySpec(industry->type);
	const auto accepted = industry->Accepted();
	const auto produced = industry->Produced();
	const std::optional<size_t> main = MainInput(industry);
	const bool takes_rest = !main.has_value() || *main == input;
	uint64_t flow = 0;
	for (size_t slot = 0; slot < produced.size() && slot < crew.linked.size(); slot++) {
		const uint64_t ratio = spec->input_cargo_multiplier[input][slot];
		const uint64_t asked = crew.linked[slot].asked;
		if (!IsMainProduct(produced[slot].cargo) || ratio == 0 || asked == 0) continue;
		uint64_t ratios = 0;
		for (size_t other = 0; other < crew.stocks.size(); other++) {
			if (IsValidCargoType(accepted[other].cargo)) ratios += spec->input_cargo_multiplier[other][slot];
		}
		/* The multipliers count 256ths. */
		if (!takes_rest) {
			flow = std::max(flow, CeilDivT<uint64_t>(asked * 256, ratios));
			continue;
		}
		/* Rounded down, so the others never cover all of the asked and this input's flow stays above 0. */
		const uint64_t cover_share = asked * 256 / ratios;
		uint64_t covered = 0;
		for (size_t other = 0; other < crew.stocks.size(); other++) {
			const uint64_t other_ratio = spec->input_cargo_multiplier[other][slot];
			if (other == input || other_ratio == 0 || !IsValidCargoType(accepted[other].cargo)) continue;
			const uint64_t pace = (static_cast<uint64_t>(crew.stocks[other].average) << OUTPUT_PART_BITS) / DELIVERY_AVERAGE_ONE;
			covered += std::min(pace, cover_share) * other_ratio / 256;
		}
		if (covered < asked) flow = std::max(flow, CeilDivT<uint64_t>((asked - covered) * 256, ratio));
	}
	return CeilDivT<uint64_t>(flow * DELIVERY_AVERAGE_ONE, 1ULL << OUTPUT_PART_BITS);
}

/**
 * What food input @p input of platform @p industry brings a peep day, in #DELIVERY_AVERAGE_ONE parts: what its full crew @p crew eats less what the other
 * foods' deliveries bring. Nothing with no crew boat base, since nobody eats there.
 */
static uint64_t PlatformFoodFlow(const Industry *industry, const PeepCrew &crew, size_t input)
{
	const PeepPlatform *platform = GetPeepPlatform(industry->index);
	if (platform == nullptr || platform->dock == StationID::Invalid()) return 0;
	const auto accepted = industry->Accepted();
	/* Grams in #DELIVERY_AVERAGE_ONE parts, as the paces count. */
	const uint64_t eats = static_cast<uint64_t>(crew.jobs) * PlatformMealGrams() * DELIVERY_AVERAGE_ONE;
	uint64_t brought = 0;
	for (size_t other = 0; other < crew.stocks.size(); other++) {
		if (other == input || !IsPlatformFood(accepted[other].cargo)) continue;
		brought += crew.stocks[other].average * GramsPerUnit(accepted[other].cargo);
	}
	return brought < eats ? CeilDivT<uint64_t>(eats - brought, GramsPerUnit(accepted[input].cargo)) : 0;
}

/** @p parts of a unit in #OUTPUT_PART_BITS parts as #DELIVERY_AVERAGE_ONE parts, rounded up. */
static uint64_t OutputPartsAsPace(uint64_t parts)
{
	return CeilDivT<uint64_t>(parts * DELIVERY_AVERAGE_ONE, 1ULL << OUTPUT_PART_BITS);
}

/**
 * What input @p input of @p industry brings a peep day for its buyers, in #DELIVERY_AVERAGE_ONE parts: a plant its share of what its products are asked,
 * a power station what its towns wanted of it, a platform its crew's food or its drilling's burn, and a fish farm its pens' feed.
 */
static uint64_t InputFlow(const Industry *industry, const PeepCrew &crew, size_t input)
{
	const CargoType cargo = industry->Accepted()[input].cargo;
	if (IsPeepPlatformType(industry->type) && IsPlatformFood(cargo)) return PlatformFoodFlow(industry, crew, input);
	if (IsPeepPlatformType(industry->type) || IsPeepFishFarmType(industry->type)) return OutputPartsAsPace(SupplyBurnFlow(industry, crew, input));
	if (PeepPowerInput(industry) == input) return PeepPowerWanted(industry) * CargoSpec::Get(cargo)->UnitsPerBaseUnit() * DELIVERY_AVERAGE_ONE / 1000;
	return PlantFlow(industry, crew, input);
}

/** What one input of an industry orders and keeps. Need, room, want, intake, low stock and the window all read it, so they agree (DESIGN.md One demand rule). */
struct StockPlan {
	uint64_t flow = 0;   ///< What it brings a peep day for its buyers, in #DELIVERY_AVERAGE_ONE parts.
	uint64_t target = 0; ///< Units it keeps, its stock days of the flow.
	uint room = 0;       ///< Units its intake closes at.
	uint64_t need = 0;   ///< The flow plus the refill toward the target over its stock days, in #DELIVERY_AVERAGE_ONE parts.
};

/**
 * The stock plan of input @p input of @p industry with crew @p crew. Room is the target, at least #ROOM_LEAST_TONNES, while the flow is above 0, and none
 * once it is not. An input that spoils has no least room, so a big load waits aboard rather than spoiling in stock. A platform keeps #PLATFORM_STORE_DAYS
 * of everything with no least room, and room for each food whatever the flow, since its crew eats any.
 * A plant's need is held to its size limit.
 */
static StockPlan PlanStock(const Industry *industry, const PeepCrew &crew, size_t input)
{
	StockPlan plan;
	const Industry::AcceptedCargo &accepted = industry->Accepted()[input];
	if (!IsValidCargoType(accepted.cargo)) return plan;
	const bool platform = IsPeepPlatformType(industry->type);
	const uint days = platform ? PLATFORM_STORE_DAYS : PeepStockDays(accepted.cargo);
	plan.flow = InputFlow(industry, crew, input);
	plan.target = CeilDivT<uint64_t>(plan.flow * days, DELIVERY_AVERAGE_ONE);
	const bool no_least = platform || StockSpoils(industry, accepted.cargo);
	const uint64_t least = no_least ? 0 : static_cast<uint64_t>(ROOM_LEAST_TONNES) * CargoSpec::Get(accepted.cargo)->UnitsPerBaseUnit();
	if (plan.flow > 0) plan.room = static_cast<uint>(std::min<uint64_t>(WAREHOUSE_MAX, std::max(plan.target, least)));
	if (platform && IsPlatformFood(accepted.cargo)) plan.room = PlatformFoodRoom(industry, accepted.cargo);
	const int64_t refill = (static_cast<int64_t>(plan.target) - accepted.waiting) * DELIVERY_AVERAGE_ONE / static_cast<int64_t>(days);
	const int64_t need = static_cast<int64_t>(plan.flow) + refill;
	plan.need = need > 0 ? static_cast<uint64_t>(need) : 0;
	const bool plant = !platform && !IsPeepFishFarmType(industry->type) && PeepPowerInput(industry) != input;
	if (plant) plan.need = LimitPace(industry, accepted.cargo, plan.need);
	return plan;
}

/** The stock plan of input @p input of @p industry, when the engine keeps that stock. */
static std::optional<StockPlan> FindStockPlan(const Industry *industry, size_t input)
{
	auto crew = _peep_world.crews.find(industry->index);
	if (crew == _peep_world.crews.end() || input >= crew->second.stocks.size()) return std::nullopt;
	return PlanStock(industry, crew->second, input);
}

std::optional<PeepStockPlanView> PeepIndustryStockPlan(const Industry *industry, size_t input)
{
	const std::optional<StockPlan> plan = FindStockPlan(industry, input);
	if (!plan.has_value()) return std::nullopt;
	const CargoType cargo = industry->Accepted()[input].cargo;
	const uint days = IsPeepPlatformType(industry->type) ? PLATFORM_STORE_DAYS : PeepStockDays(cargo);
	return PeepStockPlanView{plan->flow, plan->target, plan->room, plan->need, days};
}

uint64_t PeepIndustryFlow(const Industry *industry, size_t input)
{
	const std::optional<StockPlan> plan = FindStockPlan(industry, input);
	return plan.has_value() ? plan->flow : 0;
}

/** Whether input @p input of @p industry feeds a main product its buyers ask for. */
static bool FeedsAsked(const Industry *industry, const PeepCrew &crew, size_t input)
{
	const IndustrySpec *spec = GetIndustrySpec(industry->type);
	const auto produced = industry->Produced();
	for (size_t slot = 0; slot < produced.size() && slot < crew.linked.size(); slot++) {
		if (IsMainProduct(produced[slot].cargo) && crew.linked[slot].asked > 0 && spec->input_cargo_multiplier[input][slot] > 0) return true;
	}
	return false;
}

std::vector<std::string> PeepStockPlanBreaks()
{
	std::vector<std::string> breaks;
	for (const auto &[id, crew] : _peep_world.crews) {
		const Industry *industry = Industry::GetIfValid(id);
		if (industry == nullptr || crew.stocks.empty()) continue;
		const auto accepted = industry->Accepted();
		const bool platform = IsPeepPlatformType(industry->type);
		const bool plant = !platform && !IsPeepFishFarmType(industry->type) && !PeepPowerInput(industry).has_value();
		for (size_t input = 0; input < crew.stocks.size() && input < accepted.size(); input++) {
			const CargoType cargo = accepted[input].cargo;
			if (!IsValidCargoType(cargo)) continue;
			const StockPlan plan = PlanStock(industry, crew, input);
			const bool platform_food = platform && IsPlatformFood(cargo);
			if (!platform_food && (plan.room == 0) != (plan.flow == 0)) {
				breaks.push_back(fmt::format("industry {} input {}: room {} with flow {}", id, input, plan.room, plan.flow));
			}
			if (plant && plan.flow == 0 && FeedsAsked(industry, crew, input)) breaks.push_back(fmt::format("industry {} input {}: no flow while asked", id, input));
			if (StockSpoils(industry, cargo) && PeepStockDays(cargo) > PEEP_STOCK_DAYS) {
				breaks.push_back(fmt::format("industry {} input {}: {} stock days past the spoil age {}", id, input, PeepStockDays(cargo), PEEP_STOCK_DAYS));
			}
		}
	}
	return breaks;
}

/** Give @p crew a stock per input of @p industry, its pace from last month's deliveries, and what already waits there as today's delivery. */
static void StartStocks(PeepCrew &crew, const Industry *industry)
{
	crew.stocks.clear();
	if (!TakesStock(industry)) return;
	const auto accepted = industry->Accepted();
	crew.stocks.resize(accepted.size());
	for (size_t input = 0; input < accepted.size(); input++) {
		if (!IsValidCargoType(accepted[input].cargo)) continue;
		PeepStock &stock = crew.stocks[input];
		if (accepted[input].history != nullptr) {
			const uint64_t month = (*accepted[input].history)[LAST_MONTH].accepted;
			stock.average = ClampTo<uint32_t>(month * DELIVERY_AVERAGE_ONE * PEEP_TICKS_PER_DAY / MonthTicks());
		}
		if (StockSpoils(industry, accepted[input].cargo)) stock.ages[0] = accepted[input].waiting;
	}
}

/**
 * Fit the stocks and output carries of a loaded @p crew to @p industry. A set that changed the industry's inputs starts them again, and ages follow a cargo
 * that became perishable or stopped being so.
 */
void FitStocks(PeepCrew &crew, const Industry *industry)
{
	crew.output_carry.resize(industry->Produced().size());
	crew.linked.resize(industry->Produced().size());
	const auto accepted = industry->Accepted();
	if (crew.stocks.size() != (TakesStock(industry) ? accepted.size() : 0)) {
		StartStocks(crew, industry);
		return;
	}
	for (size_t input = 0; input < crew.stocks.size(); input++) {
		PeepStock &stock = crew.stocks[input];
		if (!IsValidCargoType(accepted[input].cargo) || !StockSpoils(industry, accepted[input].cargo)) {
			stock.ages = {};
			continue;
		}
		const uint aged = std::accumulate(stock.ages.begin(), stock.ages.end(), 0U);
		if (aged == accepted[input].waiting) continue;
		stock.ages = {};
		stock.ages[0] = accepted[input].waiting;
	}
}

/**
 * Jobs an industry of @p type holds that makes @p slots and works @p work_share: a store's for its kind and look, else its type's figure, which a boat crew type or platform keeps. A primary's move with its production rates from
 * the starting ones, each cargo weighed by its table mass, and a factory's follow how much it can work. An island industry gets the mainland count, so its crew makes #ISLAND_OUTPUT times as much per worker.
 */
static uint16_t JobsAtRates(IndustryType type, uint work_share, std::span<const SlotRate> slots)
{
	if (const std::optional<uint16_t> store_jobs = PeepStoreJobs(type)) return *store_jobs;
	const uint16_t figure = PeepCrewFigure(type);
	/* One boat's crew staffs the whole site at any rate, and a second boat only shares the jobs. A platform's or fish farm's minimum crew runs it at any rate. */
	if (IsPeepBoatCrewType(type) || IsPeepPlatformType(type) || IsPeepFishFarmType(type)) return figure;
	const IndustrySpec *spec = GetIndustrySpec(type);
	uint64_t at_start = 0;
	uint64_t at_rate = 0;
	for (size_t slot = 0; slot < slots.size(); slot++) {
		const CargoType cargo = slots[slot].cargo;
		const uint64_t table = PeepTableDaily(cargo);
		if (spec->production_rate[slot] == 0 || table == 0) continue;
		const uint units = CargoSpec::Get(cargo)->UnitsPerBaseUnit();
		at_start += table / units;
		at_rate += DailyAtRate(type, slot, slots[slot]) / units;
	}
	if (at_start == 0) return ClampTo<uint16_t>(std::max<uint>(1, (figure * work_share + INDUSTRY_SHARE_ONE / 2) / INDUSTRY_SHARE_ONE));
	const uint64_t jobs = (static_cast<uint64_t>(figure) * at_rate + at_start / 2) / at_start;
	return ClampTo<uint16_t>(std::max<uint64_t>(1, jobs));
}

static uint16_t IndustryJobs(const Industry *industry)
{
	std::vector<SlotRate> slots;
	for (const Industry::ProducedCargo &p : industry->Produced()) slots.push_back({p.cargo, p.rate});
	return JobsAtRates(industry->type, industry->work_share, slots);
}

/**
 * The shifts @p crew works today as its output and window count them: yesterday's turnout plus today's new workers until today's shifts pass that, so a crew
 * that grows counts each arrival at once and one that shrinks only from midnight.
 */
PeepCrewDay PeepCrewToday(const PeepCrew &crew)
{
	const uint grown = crew.turnout + crew.firsts;
	const uint local_grown = crew.local_turnout + crew.local_firsts;
	if (crew.shifts > grown) return {crew.shifts, crew.local_shifts};
	return {grown, local_grown};
}

/** Workers of @p crew hired and not yet in for a first shift (#Peep::starting), whom the window counts apart from the open jobs. */
uint PeepCrewStarting(const PeepCrew &crew)
{
	const auto it = _peep_world.buildings.find(crew.tile);
	if (it == _peep_world.buildings.end()) return 0;
	uint starting = 0;
	for (uint32_t index = it->second.first_worker; index != PEEP_NONE; index = _peep_world.peeps[index].next_worker) {
		if (_peep_world.peeps[index].starting) starting++;
	}
	return starting;
}

bool PeepCrewMissedRides(const PeepCrew &crew, uint workers)
{
	const auto it = _peep_world.buildings.find(crew.tile);
	if (it == _peep_world.buildings.end()) return false;
	uint missed = 0;
	for (uint32_t index = it->second.first_worker; index != PEEP_NONE; index = _peep_world.peeps[index].next_worker) {
		if (_peep_world.peeps[index].skipped_days == 0) continue;
		/* The open jobs follow yesterday's turnout until today's passes it, so a shift skipped before both days is not one of them. */
		const ScaledTickCounter yesterday = _scaled_tick_counter - std::min<ScaledTickCounter>(_scaled_tick_counter, PEEP_TICKS_PER_DAY);
		if (!PeepRestsAt(index, _scaled_tick_counter) || !PeepRestsAt(index, yesterday)) missed++;
	}
	return missed >= workers;
}

uint PeepCrewUnseated(const PeepCrew &crew)
{
	if (const PeepRoster *roster = PeepRosterAt(SiteKey(crew.tile)); roster != nullptr) return PeepRosterUnseated(*roster, _scaled_tick_counter);
	const auto it = _peep_world.buildings.find(crew.tile);
	const uint workers = it == _peep_world.buildings.end() ? 0 : it->second.workers;
	return crew.jobs > workers ? crew.jobs - workers : 0;
}

/** The shifts a day of @p crew holds: a shift plant's duties on its roster day under way, else one a job. */
uint PeepCrewDayShifts(const PeepCrew &crew)
{
	const PeepRoster *roster = PeepRosterAt(SiteKey(crew.tile));
	if (roster == nullptr) return crew.jobs;
	return std::max(1U, PeepRosterDayDuties(*roster, _scaled_tick_counter));
}

/** A shift plant's shifts today with each one's filled share, as its window shows them, none for a day industry. */
std::vector<PeepShiftFill> PeepCrewShifts(const PeepCrew &crew)
{
	const PeepRoster *roster = PeepRosterAt(SiteKey(crew.tile));
	if (roster == nullptr) return {};
	return PeepRosterShifts(*roster, _scaled_tick_counter);
}

/** Whether the day staff of @p crew all rest on peep day @p day: a school outside its school days, the other office week stores at the weekend. */
static bool CrewRestsOn(const PeepCrew &crew, uint64_t day)
{
	if (!IsTileType(crew.tile, TileType::Industry)) return false;
	const PeepStoreKinds kinds = PeepStoreKindsOf(GetIndustryType(crew.tile));
	if (kinds.Test(PeepStoreKind::School)) return !IsPeepSchoolDay(day);
	return kinds.Any(PEEP_OFFICE_WEEK_KINDS) && !IsPeepWorkday(day);
}

/** Contractors that cover their share of the shifts of @p crew nobody worked. */
static uint16_t ContractorsForUndone(const PeepCrew &crew)
{
	const uint worked = PeepCrewToday(crew).shifts;
	const uint due = PeepCrewDayShifts(crew);
	const uint undone = due > worked ? due - worked : 0;
	return static_cast<uint16_t>(CeilDiv(undone * CONTRACTOR_SHARE, PEEP_OUTPUT_ONE));
}

/** Contractors @p crew wants on peep day @p day. None on a day its staff rest, since they cover workers who stay away, never a shut day. */
static uint16_t WantedContractors(const PeepCrew &crew, uint64_t day)
{
	return CrewRestsOn(crew, day) ? 0 : ContractorsForUndone(crew);
}

/** Contractors of @p crew working a shift: those on site, up to their share of the shifts nobody worked, so ones staying on after the jobs shrink or workers come add nothing. */
uint PeepCrewContractors(const PeepCrew &crew)
{
	return std::min<uint>(crew.contractors, WantedContractors(crew, PeepToday()));
}

/**
 * Call or send away contractors of @p crew by the turnout of @p closed_day, the peep day that just ended. A day its staff rested moves none, so a short
 * crew keeps its contractors through a weekend or the summer.
 */
static void MoveContractors(PeepCrew &crew, uint64_t closed_day)
{
	if (CrewRestsOn(crew, closed_day)) return;
	const uint16_t wanted = WantedContractors(crew, closed_day);
	if (wanted > crew.contractors) {
		if (++crew.short_days < CONTRACTOR_DELAY_DAYS) return;
		crew.contractors = wanted;
		crew.short_days = 0;
		crew.contractor_days = 0;
		return;
	}
	crew.short_days = 0;
	if (crew.contractor_days < CONTRACTOR_STAY_DAYS) crew.contractor_days++;
	if (wanted == crew.contractors || crew.contractor_days < CONTRACTOR_STAY_DAYS) return;
	const uint surplus = crew.contractors - wanted;
	crew.contractors -= static_cast<uint16_t>(std::max<uint>(1, surplus * CONTRACTOR_LEAVE_SHARE / PEEP_OUTPUT_ONE));
}

/** Whether @p industry adds Passengers to a Supplies line, by #PeepWorkplaceSuppliesPassengers. */
bool PeepIndustrySuppliesPassengers(IndustryID industry)
{
	const PeepCrew *crew = PeepIndustryCrew(industry);
	return crew != nullptr && PeepWorkplaceSuppliesPassengers(crew->tile);
}

/** Output share of @p crew: today's shifts (#PeepCrewToday) and the working contractors against the day's shifts (#PeepCrewDayShifts). Contractors work at most their share of the undone shifts, counted in parts, since at a few jobs one whole contractor would already pass it. */
static uint16_t CrewOutput(const PeepCrew &crew)
{
	const uint shifts = PeepCrewToday(crew).shifts;
	const uint day = PeepCrewDayShifts(crew);
	const uint undone = day > shifts ? day - shifts : 0;
	const uint contracted = std::min<uint>(PeepCrewContractors(crew) * PEEP_OUTPUT_ONE, undone * CONTRACTOR_SHARE);
	const uint worked = shifts * PEEP_OUTPUT_ONE + contracted;
	return static_cast<uint16_t>(std::min<uint>(PEEP_OUTPUT_ONE, worked / day));
}

/** Redraw the tiles of @p industry, whose night lights came on or went out. Each glow stays inside its tile's redraw. */
static void MarkIndustryLightsDirty(const Industry *industry)
{
	for (TileIndex tile : industry->location) {
		if (IsTileType(tile, TileType::Industry) && GetIndustryIndex(tile) == industry->index) MarkTileDirtyByTile(tile);
	}
}

/**
 * Roster the jobs of @p crew at a shift plant over its type's shifts, as a station's staff: the whole staff works 5 duties in 7 days, so a day holds 5/7 of
 * the jobs in duties, spread over the shifts earliest first (DESIGN.md Industry shifts). A day industry has no roster, nor a crew too small for a duty a day,
 * whose one worker would rest every other day.
 */
static void FitCrewRoster(const PeepCrew &crew, const Industry *industry)
{
	const PeepIndustryHours hours = PeepIndustryHoursOf(industry->type);
	if (hours == PeepIndustryHours::Day && PeepRosterAt(SiteKey(crew.tile)) == nullptr) return;
	const bool lit = PeepIndustryWorksNights(industry->index);
	const PeepHours open = hours == PeepIndustryHours::RoundTheClock ? PEEP_ALL_DAY : PeepHours{};
	PeepRoster plan = PeepPostRoster(open, 0, crew.jobs);
	if (hours == PeepIndustryHours::Day || plan.duties.empty()) {
		if (PeepRosterAt(SiteKey(crew.tile)) == nullptr) return;
		ReleasePeepRoster(SiteKey(crew.tile));
		if (PeepIndustryWorksNights(industry->index) != lit) MarkIndustryLightsDirty(industry);
		return;
	}
	std::ranges::stable_sort(plan.duties, std::greater{}, &PeepDuty::start);
	const PeepRoster *roster = PeepRosterAt(SiteKey(crew.tile));
	if (roster != nullptr && roster->open == plan.open && roster->team == plan.team && roster->duties == plan.duties) return;
	SetPeepRoster(SiteKey(crew.tile), plan.open, std::move(plan.duties), plan.team);
	if (PeepIndustryWorksNights(industry->index) != lit) MarkIndustryLightsDirty(industry);
}

/** List the workplace of @p crew at @p industry, and a store's shelves. */
void AddCrewWorkplace(const PeepCrew &crew, const Industry *industry)
{
	const bool worked_nights = PeepIndustryWorksNights(industry->index);
	RegisterIndustryWorkplace(crew.tile, PeepCrewHiredJobs(crew, industry), PeepStoreNightJobs(industry->type), IsPeepStoreType(industry->type));
	if (PeepIndustryWorksNights(industry->index) != worked_nights) MarkIndustryLightsDirty(industry);
	RegisterStore(industry, crew.tile);
}

/** Whether @p work is an industry job, which job seekers try before a house's. A store makes nothing, so its staff are hired as a house's are. */
bool IsIndustryJob(TileIndex work)
{
	return IsTileType(work, TileType::Industry) && !IsPeepStoreType(Industry::GetByTile(work)->type);
}

/** Give @p industry jobs and contractors covering their share, so it produces from its first day. */
void StartCrew(const Industry *industry)
{
	MarkPeepClassPlacesDirty();
	PeepCrew &crew = _peep_world.crews[industry->index];
	crew = {};
	crew.tile = IndustryWorkTile(industry);
	crew.island = MakesAtRate(industry) && worldgen::IsIndustryIslandTile(industry->location.tile);
	StartStocks(crew, industry);
	crew.output_carry.assign(industry->Produced().size(), 0);
	crew.linked.assign(industry->Produced().size(), {});
	crew.jobs = IndustryJobs(industry);
	AddCrewWorkplace(crew, industry);
	FitCrewRoster(crew, industry);
	crew.contractors = ContractorsForUndone(crew);
	crew.output = CrewOutput(crew);
}

/**
 * Move a loaded @p crew to the work tile of @p industry when it sits on a tile the industry lost to its oil rig station or will lose, where
 * builds older than #IsPeepCrewTile could put it. Returns the tile it left, or INVALID_TILE when it stays.
 */
TileIndex FitCrewTile(PeepCrew &crew, const Industry *industry)
{
	if (IsPeepCrewTile(industry, crew.tile)) return INVALID_TILE;
	const TileIndex lost = crew.tile;
	crew.tile = IndustryWorkTile(industry);
	MarkPeepClassPlacesDirty();
	return lost;
}

void OnPeepCatchPickedUp(Source source, CargoType cargo)
{
	if (source.type != SourceType::Industry || source.id == Source::Invalid) return;
	const PeepPickupScope *scope = CurrentPeepPickupScope();
	if (scope == nullptr || scope->front->type != VehicleType::Ship) return;
	const Industry *ground = Industry::GetIfValid(source.ToIndustryID());
	if (ground == nullptr || !IsPeepBoatCrewType(ground->type) || ground->GetCargoProducedIndex(cargo) < 0) return;
	Ship *ship = Ship::From(const_cast<Vehicle *>(scope->front));
	/* At a dock serving two grounds the ship keeps the one it works, so its crew never flips between them by packet. */
	if (ship->catch_station != scope->station || ship->catch_industry == IndustryID::Invalid()) {
		ship->catch_industry = ground->index;
		ship->catch_station = scope->station;
	}
	if (ship->catch_today) return;
	ship->catch_today = true;
	/* The day's shifts at a boat ground are its loaders so far, so a ship starting there counts at once (#PeepCrewToday). */
	auto crew = _peep_world.crews.find(ship->catch_industry);
	if (crew == _peep_world.crews.end()) return;
	const uint before = PeepCrewToday(crew->second).shifts;
	crew->second.shifts = static_cast<uint16_t>(std::min<uint>(crew->second.jobs, crew->second.shifts + PeepCrewNeed(ship)));
	if (PeepCrewToday(crew->second).shifts > before) {
		crew->second.output = CrewOutput(crew->second);
		SetWindowDirty(WindowClass::IndustryView, ship->catch_industry);
	}
}

/** Count a shift @p peep starts at an industry. When it raises the shifts worked today (#PeepCrewToday), the output and the window follow at once. */
void CountShift(const Peep &peep)
{
	PeepCrew &crew = _peep_world.crews.find(GetIndustryIndex(peep.work))->second;
	const uint before = PeepCrewToday(crew).shifts;
	const bool local = peep.home != INVALID_TILE && PeepCommuteWalk(peep, WalkPairSite::LocalShifts).has_value();
	crew.shifts++;
	if (local) crew.local_shifts++;
	if (peep.starting) {
		crew.firsts++;
		if (local) crew.local_firsts++;
	}
	if (PeepCrewToday(crew).shifts > before) crew.output = CrewOutput(crew);
}

/** Take @p amount of the stock of @p accepted, oldest first, which @p stock tracks by age when it is perishable. */
static void TakeStock(PeepStock &stock, Industry::AcceptedCargo &accepted, uint amount)
{
	accepted.waiting -= amount;
	if (!IsPerishable(accepted.cargo)) return;
	for (auto age = stock.ages.rbegin(); age != stock.ages.rend() && amount > 0; ++age) {
		const uint16_t taken = static_cast<uint16_t>(std::min<uint>(*age, amount));
		*age -= taken;
		amount -= taken;
	}
}

/** Take @p amount of input @p input of @p industry out of its stock, as its crew's work does. */
void TakePeepStock(Industry *industry, size_t input, uint amount)
{
	TakeStock(_peep_world.crews.find(industry->index)->second.stocks[input], industry->Accepted()[input], amount);
}

/**
 * Midnight aboard platform @p industry: its @p aboard crew eat a day's food, a whole unit at a time from the food it holds most of by weight, so no
 * food runs out while another is full (default). @p owed carries the grams short of a unit to the next day. Returns whether any food is left.
 */
bool EatPeepPlatformFood(Industry *industry, uint aboard, uint32_t &owed)
{
	auto crew = _peep_world.crews.find(industry->index);
	const auto accepted = industry->Accepted();
	uint64_t due = owed + static_cast<uint64_t>(aboard) * PlatformMealGrams();
	owed = 0;
	if (crew == _peep_world.crews.end() || crew->second.stocks.size() != accepted.size()) return false;
	for (;;) {
		std::optional<size_t> fullest;
		uint64_t most = 0;
		for (size_t input = 0; input < accepted.size(); input++) {
			if (!IsPlatformFood(accepted[input].cargo)) continue;
			const uint64_t held = accepted[input].waiting * GramsPerUnit(accepted[input].cargo);
			if (held <= most) continue;
			most = held;
			fullest = input;
		}
		/* What the crew did not eat is not owed once food comes back. */
		if (!fullest.has_value()) return false;
		const uint64_t unit = GramsPerUnit(accepted[*fullest].cargo);
		if (due < unit) break;
		TakeStock(crew->second.stocks[*fullest], accepted[*fullest], 1);
		due -= unit;
	}
	owed = static_cast<uint32_t>(due);
	SetWindowDirty(WindowClass::IndustryView, industry->index);
	return true;
}

/**
 * Midnight at platform @p industry: its drilling burns the day's fuel for the oil it is allowed to make, a full burn at its key (#SupplyBurnDay). It burns none
 * when its stock lacks the day's burn (DESIGN.md One demand rule, Platform field).
 */
PeepDrill DrillPeepPlatformWells(Industry *industry)
{
	auto crew = _peep_world.crews.find(industry->index);
	const auto accepted = industry->Accepted();
	if (crew == _peep_world.crews.end() || crew->second.stocks.size() != accepted.size()) return PeepDrill::Short;
	for (size_t input = 0; input < accepted.size(); input++) {
		if (!IsValidCargoType(accepted[input].cargo) || accepted[input].cargo != PeepPlatformDrillingCargo()) continue;
		const uint64_t parts = SupplyBurnDay(industry, crew->second, input, BurnBy::Rate);
		const uint burn = static_cast<uint>((parts + (1ULL << (OUTPUT_PART_BITS - 1))) >> OUTPUT_PART_BITS);
		if (burn == 0) return PeepDrill::Part;
		if (accepted[input].waiting < burn) return PeepDrill::Short;
		TakeStock(crew->second.stocks[input], accepted[input], burn);
		SetWindowDirty(WindowClass::IndustryView, industry->index);
		/* The day's parts round down by less than one, and the burn in whole units is too coarse to tell a nearly full day from a full one. */
		return parts + 1 >= static_cast<uint64_t>(PlatformDrillingDay(accepted[input].cargo)) << OUTPUT_PART_BITS ? PeepDrill::Full : PeepDrill::Part;
	}
	return PeepDrill::Short;
}

/** Close the peep day of the stocks of @p crew at @p industry: the day's deliveries move their pace, unless the intake stayed closed all day, and perishable input past its shelf life is thrown out. */
static void CloseStockDay(PeepCrew &crew, Industry *industry)
{
	const auto accepted = industry->Accepted();
	for (size_t input = 0; input < crew.stocks.size(); input++) {
		if (!IsValidCargoType(accepted[input].cargo)) continue;
		PeepStock &stock = crew.stocks[input];
		/* A vehicle that keeps its load at a closed intake never shows what it brought, so the pace stays where the deliveries left it. */
		const uint64_t day = static_cast<uint64_t>(stock.delivered) * DELIVERY_AVERAGE_ONE;
		if (!stock.closed || stock.delivered > 0) stock.average = ClampTo<uint32_t>(stock.average - (stock.average >> DELIVERY_AVERAGE_SHIFT) + (day >> DELIVERY_AVERAGE_SHIFT));
		stock.delivered = 0;
		if (!StockSpoils(industry, accepted[input].cargo)) continue;
		const uint16_t spoiled = stock.ages.back();
		accepted[input].waiting -= spoiled;
		_peep_trip_stats.spoiled += spoiled;
		std::shift_right(stock.ages.begin(), stock.ages.end(), 1);
		stock.ages[0] = 0;
	}
}

/** Make the stations near @p industry take or refuse its cargo at once after an intake opened or closed, since the game throws away cargo unloaded where every industry refuses it. */
static void UpdateIntakeStations(Industry *industry)
{
	for (Station *st : industry->stations_near) UpdateStationAcceptance(st, true);
}

/** Whether the crew of @p industry works input @p input now: it holds stock, and the main input it waits for is not out. */
static bool WorksInput(const Industry *industry, size_t input)
{
	const auto accepted = industry->Accepted();
	if (!IsValidCargoType(accepted[input].cargo) || accepted[input].waiting == 0) return false;
	const std::optional<size_t> main = MainInput(industry);
	return !main.has_value() || input == *main || accepted[*main].waiting != 0;
}

/** Input @p input's share of all @p industry works or burns now, in #WORK_SHARE_ONE parts: the inputs it works share by the tonnes of their flows, evenly when none has any. */
static uint64_t StockShare(const Industry *industry, const PeepCrew &crew, size_t input)
{
	const auto accepted = industry->Accepted();
	/* Flows go by tonnes, so a tenths cargo weighs the same as the others. */
	const auto tonnes = [&](size_t slot) { return InputFlow(industry, crew, slot) * 1000 / CargoSpec::Get(accepted[slot].cargo)->UnitsPerBaseUnit(); };
	uint64_t own = 0;
	uint64_t flows = 0;
	uint64_t worked = 0;
	for (size_t other = 0; other < crew.stocks.size(); other++) {
		if (!IsValidCargoType(accepted[other].cargo) || (other != input && !WorksInput(industry, other))) continue;
		const uint64_t flow = tonnes(other);
		if (other == input) own = flow;
		flows += flow;
		worked++;
	}
	if (worked == 0) return 0;
	return flows == 0 ? WORK_SHARE_ONE / worked : own * WORK_SHARE_ONE / flows;
}

/**
 * What a full crew of @p industry works of input @p input a peep day, in #OUTPUT_PART_BITS parts of a unit (DESIGN.md One demand rule, Work pace): its
 * #WorkLimit times its #StockShare. A type without a limit works its whole stock.
 */
static uint64_t StockWork(const Industry *industry, const PeepCrew &crew, size_t input)
{
	const Industry::AcceptedCargo &accepted = industry->Accepted()[input];
	const std::optional<uint64_t> limit = WorkLimit(industry);
	if (!limit.has_value()) return static_cast<uint64_t>(accepted.waiting) << OUTPUT_PART_BITS;
	/* In parts this fine, the shares of a small plant's limit lose no work to rounding. */
	const uint64_t day = (*limit * CargoSpec::Get(accepted.cargo)->UnitsPerBaseUnit() << OUTPUT_PART_BITS) / DELIVERY_AVERAGE_ONE;
	return day * StockShare(industry, crew, input) / WORK_SHARE_ONE;
}

/** The percent of what @p industry can work a month that it worked last month, when that was @p kilograms of its inputs. 0 for a type without a limit. */
uint PeepWorkedOfLimit(const Industry *industry, uint32_t kilograms)
{
	const std::optional<uint64_t> limit = WorkLimit(industry);
	if (!limit.has_value()) return 0;
	const uint64_t month = *limit * 1000 * PeepLastMonthTicks() / (DELIVERY_AVERAGE_ONE * PEEP_TICKS_PER_DAY);
	return month == 0 ? 0 : static_cast<uint>(kilograms * 100ULL / month);
}

/** A #WorkLimit in tenths of a tonne. */
static uint64_t DayTenths(uint64_t limit)
{
	return (limit * 10 + DELIVERY_AVERAGE_ONE / 2) / DELIVERY_AVERAGE_ONE;
}

/** The tenths of a tonne of inputs a full crew of @p industry works a peep day at most. Nothing for a type without a limit. */
std::optional<uint64_t> PeepIndustryDayTenths(const Industry *industry)
{
	const std::optional<uint64_t> limit = WorkLimit(industry);
	if (!limit.has_value()) return std::nullopt;
	return DayTenths(*limit);
}

/** The figures of an industry of @p type founded on @p layout, for its founder to compare. A type that draws its rate at random gets its table figures. */
PeepSiteFigures PeepSiteFiguresOf(IndustryType type, size_t layout)
{
	const IndustrySpec *spec = GetIndustrySpec(type);
	std::vector<SlotRate> slots;
	for (size_t slot = 0; slot < std::size(spec->produced_cargo); slot++) {
		slots.push_back({spec->produced_cargo[slot], IndustryStartRate(type, layout, slot).value_or(spec->production_rate[slot])});
	}
	const uint share = IndustryFoundingShare(type, layout);
	const uint jobs = JobsAtRates(type, share, slots);
	if (const std::optional<uint64_t> limit = WorkLimitAt(type, share); limit.has_value()) return {DayTenths(*limit), jobs};
	uint64_t day = 0;
	for (size_t slot = 0; slot < slots.size(); slot++) {
		const CargoType cargo = slots[slot].cargo;
		if (spec->production_rate[slot] == 0 || PeepTableDaily(cargo) == 0) continue;
		day += DailyAtRate(type, slot, slots[slot]) * 10 / CargoSpec::Get(cargo)->UnitsPerBaseUnit();
	}
	return {(day + (1ULL << (OUTPUT_PART_BITS - 1))) >> OUTPUT_PART_BITS, jobs};
}

/**
 * Close the intake of each input of @p crew at @p industry whose stock reached its room, and open a closed one once the stock falls to half the room
 * (DESIGN.md One demand rule, Stock plan). One with no room stays closed, since nobody needs what it would make.
 */
static void MoveIntakes(PeepCrew &crew, Industry *industry)
{
	const auto accepted = industry->Accepted();
	bool moved = false;
	for (size_t input = 0; input < crew.stocks.size(); input++) {
		if (!IsValidCargoType(accepted[input].cargo)) continue;
		PeepStock &stock = crew.stocks[input];
		const uint room = PlanStock(industry, crew, input).room;
		const uint held = accepted[input].waiting;
		if (!stock.closed && held >= room) {
			stock.closed = true;
			moved = true;
			_peep_trip_stats.intakes_closed++;
		} else if (stock.closed && held < room && held <= room / 2) {
			stock.closed = false;
			moved = true;
		}
	}
	if (moved) UpdateIntakeStations(industry);
}

void MovePeepIntakes(Industry *industry)
{
	auto crew = _peep_world.crews.find(industry->index);
	if (crew != _peep_world.crews.end()) MoveIntakes(crew->second, industry);
}

/**
 * Whether @p ship works the ground of the last fresh catch it loaded: running on orders that still load its cargo where it loaded that catch, and that stop
 * still serving the ground. Its crew then counts every peep day between two loads, at sea or waiting for a full load.
 * A ship that loaded there today counts for the day even if it now rests in a depot (#CloseBoatShifts).
 */
static bool WorksCatch(const Ship *ship)
{
	if (ship->catch_industry == IndustryID::Invalid()) return false;
	if (ship->vehstatus.Any({VehState::Stopped, VehState::Crashed}) || ship->IsInDepot()) return false;
	const Industry *ground = Industry::GetIfValid(ship->catch_industry);
	Station *st = Station::GetIfValid(ship->catch_station);
	if (ground == nullptr || st == nullptr || !IndustryFeedsStation(ground, ship->cargo_type, st)) return false;
	if (ground->GetCargoProducedIndex(ship->cargo_type) < 0) return false;
	for (const Order *order : ship->Orders()) {
		if (order->IsType(OT_GOTO_STATION) && order->GetDestination() == st->index && order->GetCargoLoadType(ship->cargo_type) != OrderLoadType::NoLoad) return true;
	}
	return false;
}

/** Close the day at the boat-crewed grounds: their shifts are the crews of the ships that loaded there today or still work them (#WorksCatch). */
static btree::btree_map<IndustryID, uint> CloseBoatShifts()
{
	btree::btree_map<IndustryID, uint> shifts;
	for (Ship *ship : Ship::Iterate()) {
		if (!ship->IsPrimaryVehicle()) continue;
		const bool worked = ship->catch_industry != IndustryID::Invalid() && (ship->catch_today || WorksCatch(ship));
		ship->catch_today = false;
		if (worked) shifts[ship->catch_industry] += PeepCrewNeed(ship);
	}
	return shifts;
}

/** Once a peep day, fit each industry's jobs to its production rates, close the day's turnout and move contractors, which sets the next day's output, then open or close the intakes. */
uint64_t UpdateCrews()
{
	uint64_t digest = 0;
	/* The pass runs on a day's first tick and closes the day before. */
	const uint64_t today = PeepToday();
	const uint64_t closed_day = today > 0 ? today - 1 : 0;
	const btree::btree_map<IndustryID, uint> boat_shifts = CloseBoatShifts();
	for (auto &[id, crew] : _peep_world.crews) {
		Industry *industry = Industry::Get(id);
		if (IsPeepBoatCrewType(industry->type)) {
			/* Boats past those its catch needs leave the ground no better staffed. */
			const auto boats = boat_shifts.find(id);
			crew.shifts = static_cast<uint16_t>(std::min<uint>(crew.jobs, boats != boat_shifts.end() ? boats->second : 0));
		}
		CloseStockDay(crew, industry);
		crew.jobs = IndustryJobs(industry);
		const bool platform = IsPeepPlatformType(industry->type);
		if (platform) OpenPeepPlatformDay(industry, crew);
		PeepBuilding &workplace = _peep_world.buildings.find(crew.tile)->second;
		workplace.jobs = PeepCrewHiredJobs(crew, industry);
		_peep_world.SetOpenJob(crew.tile, workplace.HasOpenJob());
		if (const PeepRoster *roster = PeepRosterAt(SiteKey(crew.tile)); roster != nullptr && crew.jobs >= 2) {
			/* A plant needs as many slots as jobs. The workers seated past them go and their slots close, else the team rests more than its rota says. */
			std::vector<uint32_t> past;
			for (size_t slot = crew.jobs; slot < roster->seats.size(); slot++) {
				if (roster->seats[slot].peep != PEEP_NONE) past.push_back(roster->seats[slot].peep);
			}
			for (const uint32_t index : past) EndJob(index);
		} else if (workplace.workers > workplace.jobs) {
			/* The latest workers go, so every client drops the same workers. */
			const std::vector<uint32_t> workers = ListMembers(workplace.first_worker, &Peep::next_worker);
			for (size_t i = workplace.jobs; i < workers.size(); i++) EndJob(workers[i]);
		}
		if (platform) {
			ClosePeepPlatformDay(industry, crew);
			_peep_world.SetOpenJob(crew.tile, workplace.HasOpenJob());
		}
		/* The roster follows the jobs just fitted. */
		FitCrewRoster(crew, industry);
		digest = MixDigest(digest, PeepRosterDigest(SiteKey(crew.tile)));

		crew.turnout = crew.shifts;
		crew.local_turnout = crew.local_shifts;
		/* A platform's crew aboard work there through the night, so each new day counts them again. */
		crew.shifts = platform ? static_cast<uint16_t>(PeepPlatformAboard(id)) : 0;
		crew.local_shifts = 0;
		crew.firsts = 0;
		crew.local_firsts = 0;
		MoveContractors(crew, closed_day);
		crew.output = CrewOutput(crew);
		MoveIntakes(crew, industry);
		if (id == _peep_watch_industry) {
			for (size_t input = 0; input < crew.stocks.size(); input++) {
				Debug(misc, 0, "watch,{},jobs {},workers {},output {},slot {},waiting {},pace {},closed {}", id, crew.jobs, workplace.workers, crew.output,
						input, industry->Accepted()[input].waiting, crew.stocks[input].average / DELIVERY_AVERAGE_ONE, crew.stocks[input].closed);
			}
		}
	}
	SetWindowClassesDirty(WindowClass::IndustryView);
	return digest;
}

void OnPeepIndustryBuilt(Industry *industry)
{
	/* Before the populated check, since the stores a new game starts with come before it, and before the crew, whose shelves follow the foods it takes. */
	PickPeepEateryMenu(industry);
	if (!_peep_world.populated) return;
	StartCrew(industry);
	if (IsPeepStoreType(industry->type)) {
		OpenPeepStore(industry);
		return;
	}
	/* Hired at the next link check, once the build's walk zones are fresh (DESIGN.md Jobs found online). */
	if (PeepIndustryCrew(industry->index) != nullptr) _peep_world.new_industries.push_back(industry->index);
}

/** Workers of a closed industry lose their jobs, and those at work go home. A store's stock goes with it. */
void OnPeepIndustryRemoved(const Industry *industry)
{
	std::erase(_peep_world.new_industries, industry->index);
	ForgetPeepIndustryTrades(industry->index);
	/* The game closes an industry in its monthly loop, as no company, or floods it. A company, a cheat or the scenario editor removes it. */
	const bool closed_by_game = _game_mode != GameMode::Editor &&
			(_current_company == OWNER_WATER || (_current_company == OWNER_NONE && industry->prod_level == PRODLEVEL_CLOSURE));
	ForgetCouncilIndustry(industry->index, closed_by_game);
	_peep_world.restaurants.erase(industry->index);
	/* Before the crew check, since a ship records a ground that has no crew yet, and a new ground could take the index. */
	if (IsPeepBoatCrewType(industry->type)) {
		for (Ship *ship : Ship::Iterate()) {
			if (ship->catch_industry == industry->index) ship->catch_industry = IndustryID::Invalid();
		}
	}
	auto crew = _peep_world.crews.find(industry->index);
	if (crew == _peep_world.crews.end()) return;
	UnregisterStore(industry, crew->second.tile);
	/* Its shoppers move to the town's other stores, which make room for them at once. Opening or closing their intakes waits for the town's home step, since the store's tiles still stand here and an acceptance update would read them. */
	if (IsPeepStoreType(industry->type)) {
		SetPeepShelfUse(industry->town);
		SetWindowClassesDirty(WindowClass::IndustryView);
	}
	ForgetPeepPowerStation(industry->index);
	/* Before the workers go, so the crew out at the pens is brought in first. */
	RemovePeepWorkboat(industry->index);
	/* Before the workers go, so each leaving moves no rota. */
	ClosePeepRoster(SiteKey(crew->second.tile));
	auto workplace = _peep_world.buildings.find(crew->second.tile);
	for (const uint32_t index : ListMembers(workplace->second.first_worker, &Peep::next_worker)) EndJob(index);
	UnregisterBuilding(workplace);
	_peep_world.crews.erase(crew);
	_peep_world.platforms.erase(industry->index);
	MarkPeepClassPlacesDirty();
}

const PeepCrew *PeepIndustryCrew(IndustryID industry)
{
	auto crew = _peep_world.crews.find(industry);
	return crew != _peep_world.crews.end() ? &crew->second : nullptr;
}

/**
 * Whether @p industry staffs a night shift, so it shows lights at night: night jobs, or a roster with a duty starting at night. It reads the jobs its type gives,
 * which change only when its crew is listed again. A grey hospital lacks only medicine, and its night staff still work.
 */
bool PeepIndustryWorksNights(IndustryID industry)
{
	const PeepCrew *crew = PeepIndustryCrew(industry);
	if (crew == nullptr) return false;
	auto workplace = _peep_world.buildings.find(crew->tile);
	if (workplace == _peep_world.buildings.end()) return false;
	if (workplace->second.night_jobs > 0) return true;
	const PeepRoster *roster = PeepRosterAt(SiteKey(crew->tile));
	if (roster == nullptr) return false;
	/* Drawn on every tile of the plant, so it looks at each shift once, past the duties sorted by start. */
	const std::vector<PeepDuty> &duties = roster->duties;
	for (auto duty = duties.begin(); duty != duties.end(); duty = std::upper_bound(duty, duties.end(), duty->start, [](uint16_t start, const PeepDuty &other) { return start > other.start; })) {
		if (IsPeepNightShiftStart((roster->open + duty->start) % PEEP_DAY_MINUTES)) return true;
	}
	return false;
}

/**
 * Count @p amount delivered by @p company to the input in slot @p input of @p industry, which the delivery already added to its waiting cargo.
 * A store puts food and wares on its shelves.
 */
void OnPeepIndustryDelivery(Industry *industry, size_t input, uint amount, CompanyID company)
{
	Industry::AcceptedCargo &accepted = industry->Accepted()[input];
	if (StockStoreShelf(industry, accepted.cargo, amount, company)) {
		accepted.waiting -= amount;
		SetWindowDirty(WindowClass::IndustryView, industry->index);
		return;
	}
	auto crew = _peep_world.crews.find(industry->index);
	if (crew == _peep_world.crews.end() || input >= crew->second.stocks.size()) return;
	PeepStock &stock = crew->second.stocks[input];
	stock.delivered = ClampTo<uint32_t>(static_cast<uint64_t>(stock.delivered) + amount);
	if (StockSpoils(industry, accepted.cargo)) stock.ages[0] += static_cast<uint16_t>(amount);
	SetWindowDirty(WindowClass::IndustryView, industry->index);
}

/**
 * How much more of input @p input @p industry takes now: the room its intake measures, the warehouse or shelf less what it holds, within the 16 bits a stock fits in.
 * With @p own_use a store takes only up to the cargo's stock days of its own shoppers' use. An industry whose stock the engine does not keep takes up to those 16 bits.
 */
uint PeepIndustryRoom(const Industry *industry, size_t input, bool own_use)
{
	const Industry::AcceptedCargo &accepted = industry->Accepted()[input];
	const uint limit = 0xFFFFU - accepted.waiting;
	if (const std::optional<uint> shelf_room = PeepShelfRoom(industry, accepted.cargo, own_use)) return std::min(limit, *shelf_room);
	if (!IsValidCargoType(accepted.cargo)) return limit;
	const std::optional<StockPlan> plan = FindStockPlan(industry, input);
	if (!plan.has_value()) return limit;
	return plan->room > accepted.waiting ? plan->room - accepted.waiting : 0;
}

uint PeepIndustryHolds(const Industry *industry, size_t input)
{
	if (const std::optional<PeepShelfView> shelf = PeepStoreShelf(industry, industry->Accepted()[input].cargo)) return shelf->warehouse;
	const std::optional<StockPlan> plan = FindStockPlan(industry, input);
	return plan.has_value() ? std::min<uint>(plan->room, 0xFFFF) : 0xFFFF;
}

/** Whether the crew of @p industry works off its input, so a delivery waits in stock instead of becoming output at once. */
bool PeepIndustryKeepsStock(IndustryID industry)
{
	auto crew = _peep_world.crews.find(industry);
	return crew != _peep_world.crews.end() && !crew->second.stocks.empty();
}

/**
 * The input @p industry has run out of that its output @p cargo is made from: its main input when that is out, since the others wait for it, else, when
 * every input making @p cargo is out, the one with the highest delivery pace. Nothing for an industry whose crew keeps no
 * stock, or that makes @p cargo without input.
 */
CargoType PeepMissingInput(const Industry *industry, CargoType cargo)
{
	auto crew = _peep_world.crews.find(industry->index);
	if (crew == _peep_world.crews.end() || crew->second.stocks.empty()) return INVALID_CARGO;
	const int slot = industry->GetCargoProducedIndex(cargo);
	if (slot < 0 || industry->GetProduced(slot).rate != 0) return INVALID_CARGO;
	const auto accepted = industry->Accepted();
	if (const std::optional<size_t> main = MainInput(industry); main.has_value() && accepted[*main].waiting == 0) return accepted[*main].cargo;
	const IndustrySpec *spec = GetIndustrySpec(industry->type);
	const std::vector<PeepStock> &stocks = crew->second.stocks;
	CargoType missing = INVALID_CARGO;
	uint32_t missing_pace = 0;
	for (size_t input = 0; input < accepted.size(); input++) {
		if (!IsValidCargoType(accepted[input].cargo) || spec->input_cargo_multiplier[input][slot] == 0) continue;
		if (accepted[input].waiting != 0) return INVALID_CARGO;
		const uint32_t pace = input < stocks.size() ? stocks[input].average : 0;
		if (IsValidCargoType(missing) && pace <= missing_pace) continue;
		missing = accepted[input].cargo;
		missing_pace = pace;
	}
	return missing;
}

/** Whether @p crew works slot @p slot of @p industry from its stock: an input has a ratio into it, and the stock is worked, not burned. */
static bool MadeFromStock(const Industry *industry, const PeepCrew &crew, size_t slot)
{
	/* A power station's, a platform's and a fish farm's stocks are burned, not worked into goods. */
	if (crew.stocks.empty() || PeepPowerInput(industry).has_value() || IsPeepPlatformType(industry->type) || IsPeepFishFarmType(industry->type)) return false;
	const IndustrySpec *spec = GetIndustrySpec(industry->type);
	const auto accepted = industry->Accepted();
	for (size_t input = 0; input < crew.stocks.size(); input++) {
		if (IsValidCargoType(accepted[input].cargo) && spec->input_cargo_multiplier[input][slot] > 0) return true;
	}
	return false;
}

/** Inputs of @p industry that share its size limit. */
static uint64_t ValidInputs(const Industry *industry)
{
	return std::ranges::count_if(industry->Accepted(), [](const Industry::AcceptedCargo &accepted) { return IsValidCargoType(accepted.cargo); });
}

std::optional<uint64_t> PeepInputCapacity(const Industry *industry, size_t input)
{
	const std::optional<uint64_t> limit = WorkLimit(industry);
	const CargoType cargo = industry->Accepted()[input].cargo;
	if (!limit.has_value() || !IsValidCargoType(cargo)) return std::nullopt;
	/* The limit counts #DELIVERY_AVERAGE_ONE parts of a tonne, taken as a base unit as #LimitPace does. */
	return (*limit * CargoSpec::Get(cargo)->UnitsPerBaseUnit() << OUTPUT_PART_BITS) / (DELIVERY_AVERAGE_ONE * std::max<uint64_t>(1, ValidInputs(industry)));
}

/** What by-product @p slot of plant @p industry comes to a peep day as it makes its main products at what their buyers ask, in #OUTPUT_PART_BITS parts. */
static uint64_t ByproductDay(const Industry *industry, const PeepCrew &crew, size_t slot)
{
	const IndustrySpec *spec = GetIndustrySpec(industry->type);
	const auto produced = industry->Produced();
	uint64_t day = 0;
	for (size_t main = 0; main < produced.size() && main < crew.linked.size(); main++) {
		if (!IsMainProduct(produced[main].cargo)) continue;
		for (size_t input = 0; input < crew.stocks.size(); input++) {
			const uint64_t main_ratio = spec->input_cargo_multiplier[input][main];
			if (main_ratio > 0) day = std::max(day, crew.linked[main].asked * spec->input_cargo_multiplier[input][slot] / main_ratio);
		}
	}
	return day;
}

PeepProductFigures PeepProductKeyFigures(const Industry *industry, const PeepCrew &crew, size_t slot)
{
	PeepProductFigures figures;
	const Industry::ProducedCargo &p = industry->Produced()[slot];
	if (!IsValidCargoType(p.cargo)) return figures;
	const uint64_t at_rate = p.rate != 0 ? PeepDailyProduction(industry, slot) : 0;
	figures.from_stock = MadeFromStock(industry, crew, slot);
	if (!figures.from_stock) {
		figures.capacity = at_rate;
		figures.key = CanMakeDay(industry, crew, slot, false);
		return figures;
	}
	figures.byproduct = IsPeepByproduct(p.cargo);
	if (figures.byproduct) {
		figures.capacity = ByproductDay(industry, crew, slot);
		return figures;
	}
	if (!WorkLimit(industry).has_value()) {
		figures.capacity = std::nullopt;
		return figures;
	}
	const IndustrySpec *spec = GetIndustrySpec(industry->type);
	uint64_t capacity = at_rate;
	for (size_t input = 0; input < industry->Accepted().size(); input++) {
		const uint64_t ratio = spec->input_cargo_multiplier[input][slot];
		const std::optional<uint64_t> input_capacity = PeepInputCapacity(industry, input);
		if (ratio == 0 || !input_capacity.has_value()) continue;
		/* The multiplier counts 256ths. */
		capacity += *input_capacity / 256 * ratio + *input_capacity % 256 * ratio / 256;
	}
	figures.capacity = capacity;
	return figures;
}

std::optional<size_t> PeepMainInput(const Industry *industry)
{
	return MainInput(industry);
}

/** Input @p input of @p industry that @p crew works off a peep day, in #OUTPUT_PART_BITS parts of a unit. */
static uint64_t StockDayWork(const Industry *industry, const PeepCrew &crew, size_t input)
{
	return StockWork(industry, crew, input) * crew.output / PEEP_OUTPUT_ONE;
}

/**
 * What a day's work of the stocks of @p crew makes of slot @p slot of @p industry, in #OUTPUT_PART_BITS parts of a unit. With @p in_hand, no more
 * than the stock it holds now gives. Nothing at a power station, which only its towns drain.
 */
static uint64_t StockMakeDay(const Industry *industry, const PeepCrew &crew, size_t slot, bool in_hand)
{
	/* A power station's, a platform's and a fish farm's stocks are burned, not worked into goods. */
	if (crew.stocks.empty() || PeepPowerInput(industry).has_value() || IsPeepPlatformType(industry->type) || IsPeepFishFarmType(industry->type)) return 0;
	const IndustrySpec *spec = GetIndustrySpec(industry->type);
	const auto accepted = industry->Accepted();
	uint64_t parts = 0;
	for (size_t input = 0; input < crew.stocks.size(); input++) {
		const uint64_t ratio = spec->input_cargo_multiplier[input][slot];
		if (ratio == 0 || !WorksInput(industry, input)) continue;
		const uint64_t pace = StockDayWork(industry, crew, input);
		const uint64_t work = in_hand ? std::min<uint64_t>(pace, static_cast<uint64_t>(accepted[input].waiting) << OUTPUT_PART_BITS) : pace;
		/* The multiplier counts 256ths. Split so a large pace keeps inside 64 bits. */
		parts += work / 256 * ratio + work % 256 * ratio / 256;
	}
	return parts;
}

/** Whether fish farm @p industry holds no feed, so its pens make half their fish (DESIGN.md One demand rule, Supply burn). */
static bool FeedOut(const Industry *industry)
{
	if (!IsPeepFishFarmType(industry->type)) return false;
	return std::ranges::none_of(industry->Accepted(), [](const Industry::AcceptedCargo &accepted) { return IsValidCargoType(accepted.cargo) && accepted.waiting > 0; });
}

/**
 * What @p crew makes of slot @p slot of @p industry a peep day, from its rate and its stocks, in #OUTPUT_PART_BITS parts. With @p in_hand, no more than its
 * stocks now hold give, and a fish farm out of feed half.
 */
static uint64_t CanMakeDay(const Industry *industry, const PeepCrew &crew, size_t slot, bool in_hand)
{
	const Industry::ProducedCargo &p = industry->Produced()[slot];
	if (!IsValidCargoType(p.cargo)) return 0;
	uint64_t at_rate = p.rate != 0 ? PeepDailyProduction(industry, slot) * crew.output / PEEP_OUTPUT_ONE : 0;
	if (in_hand && FeedOut(industry)) at_rate /= 2;
	return at_rate + StockMakeDay(industry, crew, slot, in_hand);
}

uint64_t PeepCanMakeDay(const Industry *industry, const PeepCrew &crew, size_t slot)
{
	return CanMakeDay(industry, crew, slot, true);
}

/** The producer store holds this many peep days of what the crew can make before an industry nobody collects from stands idle. */
static constexpr uint STORE_DAYS = 2;

/**
 * Units of slot @p slot the producer store of @p industry holds at most: #STORE_DAYS of what its crew makes at its pace. Before peeps move in, of its
 * full output, and a plant, which then works its deliveries at once, has no bound.
 */
uint PeepStoreCap(const Industry *industry, size_t slot)
{
	auto crew = _peep_world.crews.find(industry->index);
	const uint64_t day = crew != _peep_world.crews.end() ? CanMakeDay(industry, crew->second, slot, false) : PeepDailyProduction(industry, slot);
	if (crew == _peep_world.crews.end() && day == 0) return UINT16_MAX;
	return static_cast<uint>(std::min<uint64_t>((day * STORE_DAYS + (1ULL << OUTPUT_PART_BITS) - 1) >> OUTPUT_PART_BITS, UINT16_MAX));
}

/**
 * What @p crew is allowed to make of slot @p slot of @p industry this peep hour, in #OUTPUT_PART_BITS parts, by its linked rate (DESIGN.md Linked production).
 * Before the first rate pass, all it can. With no stop taking it, up to #PeepStoreCap in the store.
 */
static uint64_t AllowedHour(const Industry *industry, const PeepCrew &crew, size_t slot)
{
	const PeepLinkRate &link = crew.linked[slot];
	switch (link.state) {
		case PeepLinkState::Unset: return UINT64_MAX;
		case PeepLinkState::Linked: return link.rate * PEEP_TICKS_PER_HOUR / PEEP_TICKS_PER_DAY;
		case PeepLinkState::NoStop: {
			const Industry::ProducedCargo &p = industry->Produced()[slot];
			const uint64_t room = static_cast<uint64_t>(PeepStoreCap(industry, slot)) << OUTPUT_PART_BITS;
			const uint64_t held = (static_cast<uint64_t>(p.stored) + p.waiting) << OUTPUT_PART_BITS;
			return held < room ? room - held : 0;
		}
		default: return 0;
	}
}

/** Add @p parts of a unit of output to slot @p slot of @p industry, keeping the part of a unit left over in @p crew. */
static void AddOutput(Industry *industry, PeepCrew &crew, size_t slot, uint64_t parts)
{
	Industry::ProducedCargo &p = industry->Produced()[slot];
	const uint64_t made = parts + crew.output_carry[slot];
	p.waiting = ClampTo<uint16_t>(p.waiting + (made >> OUTPUT_PART_BITS));
	crew.output_carry[slot] = static_cast<uint16_t>(made & ((1U << OUTPUT_PART_BITS) - 1));
}

/** Parts of a unit in a stock's carry at a plant: a peep day's #StockWork times the crew's output, over the day's hours, so an hour's work is their product. */
static constexpr uint64_t WORK_PARTS = (static_cast<uint64_t>(PEEP_OUTPUT_ONE) << OUTPUT_PART_BITS) * (PEEP_TICKS_PER_DAY / PEEP_TICKS_PER_HOUR);
static_assert(PEEP_TICKS_PER_DAY % PEEP_TICKS_PER_HOUR == 0);
static_assert(WORK_PARTS <= UINT32_MAX, "a stock's carry holds a part of one unit");

/** Kilograms of @p cargo a plant's crew worked toward its next unit, from a stock's @p carry in #WORK_PARTS. */
static uint32_t CarriedKilograms(CargoType cargo, uint32_t carry)
{
	return static_cast<uint32_t>(static_cast<uint64_t>(carry) * 1000 / (WORK_PARTS * CargoSpec::Get(cargo)->UnitsPerBaseUnit()));
}

/**
 * The share of its crew's hour @p crew works off the stocks of @p industry, in #WORK_SHARE_ONE parts: the largest share any one main product's
 * @p allowed output permits, so one nobody buys never stops another (DESIGN.md Linked production). By-products come out beside them.
 */
static uint64_t WorkShare(const Industry *industry, const PeepCrew &crew, std::span<const uint64_t> allowed)
{
	uint64_t share = 0;
	bool makes = false;
	const auto produced = industry->Produced();
	for (size_t slot = 0; slot < allowed.size(); slot++) {
		if (IsPeepByproduct(produced[slot].cargo)) continue;
		const uint64_t hour = StockMakeDay(industry, crew, slot, false) * PEEP_TICKS_PER_HOUR / PEEP_TICKS_PER_DAY;
		if (hour == 0) continue;
		makes = true;
		if (allowed[slot] >= hour) return WORK_SHARE_ONE;
		share = std::max(share, allowed[slot] * WORK_SHARE_ONE / hour);
	}
	return makes ? share : WORK_SHARE_ONE;
}

/** The pens eat @p parts of a unit more of the feed @p cargo holds, its @p stock keeping the part of a unit in its carry. Returns the parts it ran short of. */
static uint64_t EatFeed(PeepStock &stock, Industry::AcceptedCargo &cargo, uint64_t parts)
{
	const uint64_t due = stock.carry + parts;
	const uint64_t held = static_cast<uint64_t>(cargo.waiting) << OUTPUT_PART_BITS;
	const bool runs_out = due >= held;
	const uint eaten = runs_out ? cargo.waiting : static_cast<uint>(due >> OUTPUT_PART_BITS);
	stock.carry = runs_out ? 0 : static_cast<uint32_t>(due & ((1ULL << OUTPUT_PART_BITS) - 1));
	if (eaten > 0) TakeStock(stock, cargo, eaten);
	return runs_out ? due - held : 0;
}

/**
 * Once a peep hour, the pens of fish farm @p industry eat an hour of the feed for the fish they are allowed to make, the feeds in stock by their #StockShare.
 * What a feed runs short of comes out of the others in the same hour, so the fish always cost their full feed while any is left.
 */
static void BurnFishFeed(Industry *industry, PeepCrew &crew)
{
	const auto accepted = industry->Accepted();
	/* The hour's feed on each input alone, and each input's share of it, read before any stock falls. */
	std::array<uint64_t, INDUSTRY_NUM_INPUTS> hours{};
	std::array<uint64_t, INDUSTRY_NUM_INPUTS> shares{};
	for (size_t input = 0; input < crew.stocks.size(); input++) {
		if (!WorksInput(industry, input)) {
			crew.stocks[input].carry = 0;
			continue;
		}
		hours[input] = SupplyBurnDay(industry, crew, input, BurnBy::Rate) * PEEP_TICKS_PER_HOUR / PEEP_TICKS_PER_DAY;
		shares[input] = StockShare(industry, crew, input);
	}
	uint64_t short_share = 0;
	for (size_t input = 0; input < crew.stocks.size(); input++) {
		if (hours[input] == 0) continue;
		const uint64_t missing = EatFeed(crew.stocks[input], accepted[input], hours[input] * shares[input] / WORK_SHARE_ONE);
		short_share += missing * WORK_SHARE_ONE / hours[input];
	}
	for (size_t input = 0; input < crew.stocks.size() && short_share > 0; input++) {
		if (hours[input] == 0 || accepted[input].waiting == 0) continue;
		const uint64_t missing = EatFeed(crew.stocks[input], accepted[input], hours[input] * short_share / WORK_SHARE_ONE);
		short_share = missing * WORK_SHARE_ONE / hours[input];
	}
	if (std::ranges::any_of(hours, [](uint64_t hour) { return hour > 0; })) SetWindowDirty(WindowClass::IndustryView, industry->index);
}

/** Once a peep hour, the crew of @p industry works off part of each stock into its output, at its pace times the day's output share and the hour's @p allowed output. Other inputs wait while the main input is out. */
static void WorkPeepIndustryStock(Industry *industry, PeepCrew &crew, std::span<const uint64_t> allowed)
{
	if (crew.stocks.empty()) return;
	/* Only the towns in a power station's reach burn its coal, at the daily power pass. */
	if (PeepPowerInput(industry).has_value()) return;
	/* A platform's crew eats its food and its drilling burns its fuel at midnight (OpenPeepPlatformDay). */
	if (IsPeepPlatformType(industry->type)) return;
	if (IsPeepFishFarmType(industry->type)) {
		BurnFishFeed(industry, crew);
		return;
	}
	const IndustrySpec *spec = GetIndustrySpec(industry->type);
	const auto accepted = industry->Accepted();
	const auto produced = industry->Produced();
	const uint64_t share = WorkShare(industry, crew, allowed);
	bool any_worked = false;
	/* Read before any stock falls, since an input that runs out leaves its part of the limit to the others. */
	std::array<uint64_t, INDUSTRY_NUM_INPUTS> works{};
	for (size_t input = 0; input < crew.stocks.size(); input++) {
		if (IsValidCargoType(accepted[input].cargo)) works[input] = StockWork(industry, crew, input);
	}
	for (size_t input = 0; input < crew.stocks.size(); input++) {
		Industry::AcceptedCargo &cargo = accepted[input];
		PeepStock &stock = crew.stocks[input];
		if (!IsValidCargoType(cargo.cargo)) continue;
		/* The month counts the work toward the next unit too, or a small plant's month reads up to a unit of each input short or over. */
		const uint32_t carried_before = CarriedKilograms(cargo.cargo, stock.carry);
		uint worked = 0;
		if (WorksInput(industry, input)) {
			const uint64_t hour = works[input] * crew.output;
			const uint64_t work = stock.carry + hour / WORK_SHARE_ONE * share + hour % WORK_SHARE_ONE * share / WORK_SHARE_ONE;
			worked = static_cast<uint>(std::min<uint64_t>(cargo.waiting, work / WORK_PARTS));
			stock.carry = worked < cargo.waiting ? static_cast<uint32_t>(work % WORK_PARTS) : 0;
		} else {
			stock.carry = 0;
		}
		const uint32_t counted = industry->month_worked + worked * 1000 / CargoSpec::Get(cargo.cargo)->UnitsPerBaseUnit() + CarriedKilograms(cargo.cargo, stock.carry);
		/* A carry last month counted can drop this month, so the count stops at 0. */
		industry->month_worked = counted - std::min(counted, carried_before);
		if (worked == 0) continue;
		any_worked = true;
		TakeStock(stock, cargo, worked);
		for (size_t output = 0; output < produced.size(); output++) {
			if (!IsValidCargoType(produced[output].cargo)) continue;
			/* The multiplier counts 256ths, 8 bits short of the carry's parts. */
			AddOutput(industry, crew, output, static_cast<uint64_t>(worked) * spec->input_cargo_multiplier[input][output] << (OUTPUT_PART_BITS - 8));
		}
	}
	if (any_worked) SetWindowDirty(WindowClass::IndustryView, industry->index);
}

/**
 * Once a peep hour, @p industry makes an hour's share of a peep day's production from its rates at its crew's output share, then works off its stocks,
 * neither past what its linked rates allow (DESIGN.md Linked production), and keeps the part of a unit left over for the next hour. Before peeps
 * move in it has no crew. It makes full output and carries nothing, so each hour's part of a unit is lost.
 */
void MakePeepIndustryGoods(Industry *industry)
{
	auto found = _peep_world.crews.find(industry->index);
	const auto produced = industry->Produced();
	if (found == _peep_world.crews.end()) {
		for (size_t slot = 0; slot < produced.size(); slot++) {
			Industry::ProducedCargo &p = produced[slot];
			if (!IsValidCargoType(p.cargo) || p.rate == 0) continue;
			const uint64_t run = PeepDailyProduction(industry, slot) * PEEP_TICKS_PER_HOUR / PEEP_TICKS_PER_DAY;
			p.waiting = ClampTo<uint16_t>(p.waiting + (run >> OUTPUT_PART_BITS));
		}
		return;
	}
	PeepCrew &crew = found->second;
	const bool feed_out = FeedOut(industry);
	std::array<uint64_t, INDUSTRY_NUM_OUTPUTS> allowed{};
	for (size_t slot = 0; slot < produced.size(); slot++) {
		Industry::ProducedCargo &p = produced[slot];
		if (!IsValidCargoType(p.cargo)) continue;
		allowed[slot] = AllowedHour(industry, crew, slot);
		if (p.rate == 0) continue;
		uint64_t run = PeepDailyProduction(industry, slot) * PEEP_TICKS_PER_HOUR / PEEP_TICKS_PER_DAY * crew.output / PEEP_OUTPUT_ONE;
		if (feed_out) run /= 2;
		const uint64_t made = std::min(run, allowed[slot]);
		allowed[slot] -= made;
		AddOutput(industry, crew, slot, made);
	}
	WorkPeepIndustryStock(industry, crew, std::span(allowed).first(produced.size()));
}

/** Close the intake of input @p input of @p industry at once, for the peeps_setstock test command. */
void ClosePeepIntake(Industry *industry, size_t input)
{
	auto crew = _peep_world.crews.find(industry->index);
	if (crew == _peep_world.crews.end() || input >= crew->second.stocks.size()) return;
	crew->second.stocks[input].closed = true;
	UpdateIntakeStations(industry);
}

PeepIntakeScan _peep_intake_scan = PeepIntakeScan::Real;

/** Whether input @p input of @p industry waits for its main input, which is out of stock. The industry window's Requires lines then say the others wait for it. */
static bool WaitsForMainInput(const Industry *industry, size_t input)
{
	const std::optional<size_t> main = MainInput(industry);
	return main.has_value() && input != *main && industry->Accepted()[*main].waiting == 0;
}

/** Cargos @p industry refuses because their intake is closed, a store's shelves included. */
CargoTypes PeepIndustryRefusals(const Industry *industry)
{
	CargoTypes refused = PeepShelfRefusals(industry);
	if (_peep_intake_scan == PeepIntakeScan::AllOpen) return refused;
	auto crew = _peep_world.crews.find(industry->index);
	if (crew == _peep_world.crews.end()) return refused;
	const auto accepted = industry->Accepted();
	for (size_t input = 0; input < crew->second.stocks.size(); input++) {
		if (!crew->second.stocks[input].closed || !IsValidCargoType(accepted[input].cargo)) continue;
		if (_peep_intake_scan != PeepIntakeScan::Real) {
			const bool waits = WaitsForMainInput(industry, input);
			const bool open = _peep_intake_scan == PeepIntakeScan::WaitingOpen ? waits : !waits;
			if (open) continue;
		}
		refused.Set(accepted[input].cargo);
	}
	return refused;
}

/** Whether the facilities of @p st can take @p cargo at all, as UpdateStationAcceptance decides. */
static bool StationFacilitiesTake(const Station *st, CargoType cargo)
{
	if (IsCargoInClass(cargo, CargoClass::Passengers)) return st->facilities.Any({StationFacility::Train, StationFacility::BusStop, StationFacility::Airport, StationFacility::Dock});
	return st->facilities.Any({StationFacility::Train, StationFacility::TruckStop, StationFacility::Airport, StationFacility::Dock});
}

/** Acceptance around @p st with the intakes @p scan counts as open. */
static CargoArray AcceptanceWithIntakes(const Station *st, PeepIntakeScan scan)
{
	AutoRestoreBackup intake_scan(_peep_intake_scan, scan);
	return GetAcceptanceAroundStation(st).first;
}

/**
 * Send the acceptance news for the cargos of @p rejects that @p st stopped taking because factories near it wait for their main input.
 * Opening their intakes would bring the cargo back, and opening every other intake would not. Each item names the nearest such factory's type
 * and the input it waits for. Returns the cargos left for the plain news. News is local to the station owner's client, so this only reads game state.
 */
CargoTypes SendPeepWaitingNews(const Station *st, CargoTypes rejects)
{
	std::array<const Industry *, NUM_CARGO> waiter{};
	CargoTypes candidates{};
	for (const CargoType cargo : rejects) {
		if (!StationFacilitiesTake(st, cargo)) continue;
		for (const IndustryListEntry &entry : st->industries_near) {
			const Industry *industry = entry.industry;
			const int input = industry->GetCargoAcceptedIndex(cargo);
			if (input < 0 || !PeepIndustryRefusals(industry).Test(cargo) || !WaitsForMainInput(industry, input)) continue;
			waiter[cargo] = industry;
			candidates.Set(cargo);
			break;
		}
	}
	if (!candidates.Any()) return rejects;

	/* The tiles in the catchment of a taker whose intake waits for its main input can fall short of the acceptance a station needs, so only a scan tells. A cargo that another closed intake,
	 * such as a full stock's, also keeps away gets the plain item, since that intake opens by itself. */
	const CargoArray acceptance_waiting_open = AcceptanceWithIntakes(st, PeepIntakeScan::WaitingOpen);
	const CargoArray acceptance_others_open = AcceptanceWithIntakes(st, PeepIntakeScan::OthersOpen);
	struct WaitingNews {
		IndustryType type;
		CargoType main;
		CargoTypes cargos;
	};
	std::vector<WaitingNews> items;
	for (const CargoType cargo : candidates) {
		if (acceptance_waiting_open[cargo] < 8 || acceptance_others_open[cargo] >= 8) continue;
		const Industry *industry = waiter[cargo];
		const CargoType main = industry->Accepted()[*MainInput(industry)].cargo;
		auto item = std::ranges::find_if(items, [&](const WaitingNews &news) { return news.type == industry->type && news.main == main; });
		if (item == items.end()) item = items.insert(items.end(), WaitingNews{industry->type, main, {}});
		item->cargos.Set(cargo);
		rejects.Reset(cargo);
	}
	for (const WaitingNews &news : items) {
		EncodedString headline = GetEncodedString(STR_NEWS_STATION_NO_LONGER_ACCEPTS_CARGO_LIST_WAITING, st->index, news.cargos, GetIndustrySpec(news.type)->name, CargoSpec::Get(news.main)->name);
		AddNewsItem(std::move(headline), NewsType::Acceptance, NewsStyle::Small, NewsFlag::InColour, st->index);
	}
	return rejects;
}

/**
 * Whether closed intakes are all that keep @p st from taking @p cargo. Freight the station refuses then waits for an intake to open.
 * A station that would not take the cargo with every intake open is one freight transfers at.
 */
bool PeepIntakesWithhold(const Station *st, CargoType cargo)
{
	if (st->goods[cargo].status.Test(GoodsEntry::State::Acceptance)) return false;
	const bool intake_closed = std::ranges::any_of(st->industries_near, [&](const IndustryListEntry &entry) {
		return PeepIndustryRefusals(entry.industry).Test(cargo);
	});
	if (!intake_closed) return false;
	/* The tiles in the catchment of a taker with a closed intake can fall short of the acceptance a station needs, so only a scan with the intakes open tells. */
	return PeepIntakesOpenAccept(st, cargo);
}

bool PeepIntakesOpenAccept(const Station *st, CargoType cargo)
{
	return AcceptanceWithIntakes(st, PeepIntakeScan::AllOpen)[cargo] >= 8;
}

/** Stocks that disagree with their industry: a crew with the wrong number of them, or one whose ages do not add up to its perishable waiting cargo. */
uint PeepStocksOff()
{
	uint off = 0;
	for (const auto &[id, crew] : _peep_world.crews) {
		const Industry *industry = Industry::Get(id);
		const auto accepted = industry->Accepted();
		if (crew.stocks.size() != (TakesStock(industry) ? accepted.size() : 0) || crew.output_carry.size() != industry->Produced().size() ||
				crew.linked.size() != industry->Produced().size()) {
			off++;
			continue;
		}
		for (size_t input = 0; input < crew.stocks.size(); input++) {
			const bool perishable = IsValidCargoType(accepted[input].cargo) && StockSpoils(industry, accepted[input].cargo);
			const uint aged = std::accumulate(crew.stocks[input].ages.begin(), crew.stocks[input].ages.end(), 0U);
			if (aged != (perishable ? accepted[input].waiting : 0U)) off++;
		}
	}
	return off;
}

/** The link of the main product input @p input of @p industry feeds that its buyers ask most of, the first on a tie, which its line names (DESIGN.md One demand rule, Window). */
static std::optional<PeepLinkRate> FedProductLink(const Industry *industry, const PeepCrew &crew, size_t input)
{
	const IndustrySpec *spec = GetIndustrySpec(industry->type);
	const auto produced = industry->Produced();
	std::optional<PeepLinkRate> fed;
	const auto consider = [&](size_t slot) {
		const PeepLinkRate &link = crew.linked[slot];
		if (link.state != PeepLinkState::Unset && (!fed.has_value() || link.asked > fed->asked)) fed = link;
	};
	for (size_t slot = 0; slot < produced.size() && slot < crew.linked.size(); slot++) {
		if (IsMainProduct(produced[slot].cargo) && spec->input_cargo_multiplier[input][slot] > 0) consider(slot);
	}
	if (fed.has_value()) return fed;
	/* A supply burn feeds the product it follows. */
	const bool burns = IsPeepFishFarmType(industry->type) || (IsPeepPlatformType(industry->type) && !IsPlatformFood(industry->Accepted()[input].cargo));
	const std::optional<size_t> burned_for = burns ? BurnProduct(industry) : std::nullopt;
	if (burned_for.has_value() && *burned_for < crew.linked.size()) consider(*burned_for);
	return fed;
}

std::optional<PeepStockView> PeepIndustryStock(const Industry *industry, size_t input)
{
	auto crew = _peep_world.crews.find(industry->index);
	if (crew == _peep_world.crews.end() || input >= crew->second.stocks.size()) return std::nullopt;
	const PeepStock &stock = crew->second.stocks[input];
	const std::optional<size_t> main = MainInput(industry);
	const bool needed = main.has_value() && *main == input && industry->Accepted()[input].waiting == 0;
	const CargoType cargo = industry->Accepted()[input].cargo;
	const StockPlan plan = PlanStock(industry, crew->second, input);
	/* Each day moves the pace a quarter of the way to that day's deliveries, rounding down, so once above 0 it never falls back to it. */
	const bool delivered = stock.average > 0 || stock.delivered > 0 || industry->Accepted()[input].waiting > 0;
	const std::optional<StationID> off_at = IsValidCargoType(cargo) ? PeepTakerOffAt(industry, cargo) : std::nullopt;
	const bool crew_food = IsPeepPlatformType(industry->type) && IsPlatformFood(cargo);
	return PeepStockView{plan.room, stock.closed, needed, delivered, stock.average, plan.need, off_at, crew_food, FedProductLink(industry, crew->second, input)};
}

/** What the full crew of platform @p industry eats a peep day, in #PEEP_PACE_ONE parts of a unit of its first food cargo, the unit the window shows. Nothing with no crew boat base. */
std::optional<std::pair<CargoType, uint64_t>> PeepPlatformFoodDraw(const Industry *industry)
{
	if (!IsPeepPlatformType(industry->type)) return std::nullopt;
	const PeepCrew *crew = PeepIndustryCrew(industry->index);
	const PeepPlatform *platform = GetPeepPlatform(industry->index);
	/* With no crew boat base nobody is hired, so nobody eats (#PlatformFoodFlow). */
	if (crew == nullptr || platform == nullptr || platform->dock == StationID::Invalid()) return std::nullopt;
	for (const Industry::AcceptedCargo &accepted : industry->Accepted()) {
		if (!IsPlatformFood(accepted.cargo)) continue;
		const uint64_t eats = static_cast<uint64_t>(crew->jobs) * PlatformMealGrams() * PEEP_PACE_ONE;
		return std::pair{accepted.cargo, CeilDivT<uint64_t>(eats, GramsPerUnit(accepted.cargo))};
	}
	return std::nullopt;
}

/**
 * How much of an input's cargo a factory asks the freight planner for, in #PEEP_WANT_EVEN parts (DESIGN.md One demand rule, Stock plan): twice an even
 * share with its stock empty, falling to #PEEP_WANT_LEAST at its target. One that needs nothing asks the least, so a stop it shares sends its freight
 * to the takers that need it.
 */
uint8_t PeepIndustryWant(const Industry *industry, size_t input)
{
	const CargoType cargo = industry->Accepted()[input].cargo;
	if (const std::optional<uint8_t> shelf_want = PeepShelfWant(industry, cargo)) return *shelf_want;
	if (!IsValidCargoType(cargo)) return PEEP_WANT_EVEN;
	const std::optional<StockPlan> plan = FindStockPlan(industry, input);
	if (!plan.has_value()) return PEEP_WANT_EVEN;
	const uint64_t held = industry->Accepted()[input].waiting;
	if (plan->need == 0 || held >= plan->target) return PEEP_WANT_LEAST;
	const uint64_t want = 2ULL * PEEP_WANT_EVEN * (plan->target - held) / plan->target;
	return static_cast<uint8_t>(std::max<uint64_t>(want, PEEP_WANT_LEAST));
}

/**
 * What input @p input of @p industry needs a peep day, in #PEEP_PACE_ONE parts (DESIGN.md One demand rule): a store its shoppers' use plus its refill,
 * and an industry whose stock the engine keeps its stock plan's need. Nothing for one whose set runs its own production.
 */
uint64_t PeepIndustryNeed(const Industry *industry, size_t input)
{
	const CargoType cargo = industry->Accepted()[input].cargo;
	if (!IsValidCargoType(cargo)) return 0;
	if (const std::optional<uint64_t> shelf_need = PeepShelfNeed(industry, cargo)) return *shelf_need;
	const std::optional<StockPlan> plan = FindStockPlan(industry, input);
	return plan.has_value() ? plan->need : 0;
}

/** @p parts of a unit as whole units, to the nearest one. */
static uint64_t RoundParts(uint64_t parts)
{
	return (parts + (1ULL << (OUTPUT_PART_BITS - 1))) >> OUTPUT_PART_BITS;
}

std::optional<PeepLinkView> PeepIndustryLink(const Industry *industry, size_t slot)
{
	auto crew = _peep_world.crews.find(industry->index);
	if (crew == _peep_world.crews.end() || slot >= crew->second.linked.size()) return std::nullopt;
	const PeepLinkRate &link = crew->second.linked[slot];
	if (link.state == PeepLinkState::Unset) return std::nullopt;
	const uint64_t can_make = RoundParts(PeepCanMakeDay(industry, crew->second, slot));
	/* Its buyers' rate holds no by-product back, so its line shows what it made. */
	const uint64_t rate = IsPeepByproduct(industry->Produced()[slot].cargo) ? can_make : RoundParts(link.rate);
	return PeepLinkView{link.state, rate, can_make};
}

/** Set what the buyers ask of output slot @p slot of @p industry, and its rate, to @p asked units a peep day in #PEEP_PACE_ONE parts, for the peeps_asked test command. The next rate pass sets both again. */
void SetPeepIndustryAsked(Industry *industry, size_t slot, uint64_t asked)
{
	auto crew = _peep_world.crews.find(industry->index);
	if (crew == _peep_world.crews.end() || slot >= crew->second.linked.size()) return;
	PeepLinkRate &link = crew->second.linked[slot];
	link.asked = (asked << OUTPUT_PART_BITS) / PEEP_PACE_ONE;
	/* A plant made Linked here with rate 0 would make nothing until the next rate pass. */
	link.rate = link.asked;
	if (link.state == PeepLinkState::Unset) link.state = PeepLinkState::Linked;
	SetWindowDirty(WindowClass::IndustryView, industry->index);
}

/** Why jobs at @p industry stay open, for its window. */
PeepCrewShortage PeepIndustryShortage(const Industry *industry)
{
	const PeepCrew *crew = PeepIndustryCrew(industry->index);
	const CargoType cargo = PeepCargo();
	if (crew == nullptr || cargo == INVALID_CARGO || PeepCrewToday(*crew).shifts + PeepCrewContractors(*crew) >= PeepCrewDayShifts(*crew)) return PeepCrewShortage::None;
	if (IsPeepBoatCrewType(industry->type)) return PeepCrewShortage::NoBoats;
	if (IsPeepFishFarmType(industry->type) && !PeepWorkboatReaches(industry)) return PeepCrewShortage::NoWorkboatWay;
	if (IsPeepPlatformType(industry->type)) {
		const PeepPlatform *platform = GetPeepPlatform(industry->index);
		if (platform == nullptr || platform->dock == StationID::Invalid()) return PeepCrewShortage::NoCrewBoat;
		return platform->hungry_from != PEEP_PLATFORM_FED ? PeepCrewShortage::NoFood : PeepCrewShortage::FewWorkers;
	}
	bool station = false;
	static std::vector<const Station *> reaching;
	WalkStationsReaching(crew->tile, reaching);
	for (const Station *st : reaching) {
		if (!IsPeepStation(st, cargo, true)) continue;
		station = true;
		const uint32_t group = ReachGroup(st->index);
		if (group == NO_REACH_GROUP) continue;
		for (const Station *other : Station::Iterate()) {
			if (other == st || ReachGroup(other->index) != group) continue;
			const bool unserved = PeepRosterAt(SiteKey(crew->tile)) != nullptr && !PeepAnyShiftServed(crew->tile);
			return unserved ? PeepCrewShortage::NoShiftRide : PeepCrewShortage::FewWorkers;
		}
	}
	return station ? PeepCrewShortage::NoLine : PeepCrewShortage::NoStation;
}

