/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_fuel.cpp Fuel burned by distance driven, charged with each running cost charge as its own row (docs/peeps-fuel.md). */

#include "../stdafx.h"
#include "peep.h"
#include "peep_internal.h"
#include "peep_world.h"
#include "../aircraft.h"
#include "../bridge_map.h"
#include "../cargotype.h"
#include "../company_base.h"
#include "../command_type.h"
#include "../company_func.h"
#include "../currency_func.h"
#include "../depot_base.h"
#include "../depot_map.h"
#include "../economy_func.h"
#include "../industry.h"
#include "../news_func.h"
#include "../settings_type.h"
#include "../strings_func.h"
#include "../engine_base.h"
#include "../newgrf_badge.h"
#include "../roadveh.h"
#include "../ship.h"
#include "../station_base.h"
#include "../train.h"
#include "../vehicle_base.h"
#include "../viewport_func.h"
#include "../water_map.h"
#include "../window_func.h"
#include "../core/math_func.hpp"
#include "table/strings.h"
#include <string_view>
#include "../safeguards.h"

/** A fuel kind's badge name and its 2020 company price at medium running costs, without VAT, in pounds (euros at rate 1) a thousand litres or a MWh. */
struct PeepFuelSpec {
	std::string_view label;
	uint32_t price_thousand;
};

/* The market factor moves the liquid prices (DESIGN.md Company fuel grid and price). Power keeps its price. */
static constexpr std::array<PeepFuelSpec, PEEP_FUEL_KINDS> FUEL_SPECS{{
	{"diesel", 1'100},
	{"petrol", 1'100},
	{"jet", 600},
	{"marine", 400},
	{"power", 120},
}};

/** An advance unit times a burn in twentieths of a litre or kWh a 100 km makes this many parts of a millilitre or Wh: 3072 units a tile of 310 m, so 31/614,400. */
static constexpr uint64_t FUEL_PARTS_PER_AMOUNT = 614'400;
static constexpr uint64_t FUEL_PARTS_PER_UNIT_BURN = 31;
/** A millilitre or Wh times a price in 256ths of a pound a thousand litres or MWh makes this many parts of a 256th. */
static constexpr uint64_t FUEL_MONEY_PARTS = 1'000'000;

/** A model's burn and the distance its set's money table drives it, read from its badges. */
struct PeepEngineBurn {
	PeepFuelKind kind = PeepFuelKind::End;
	uint32_t tenths = 0; ///< Tenths of a litre or kWh a 100 km.
	uint32_t year_km = 0; ///< Km an original year of service, which the buy window's fuel estimate assumes.
};

/** Burns by engine, read once the NewGRFs are loaded, since badges are slow to look up. */
static std::vector<PeepEngineBurn> _engine_burns;

/** The kind and burn a set's peeps_fuel/<kind>/<tenths> badge @p label names, or none. */
static std::optional<PeepEngineBurn> FuelBadge(std::string_view label)
{
	static constexpr std::string_view PREFIX = "peeps_fuel/";
	if (!label.starts_with(PREFIX)) return std::nullopt;
	const std::string_view rest = label.substr(PREFIX.size());
	const size_t slash = rest.find('/');
	if (slash == std::string_view::npos) return std::nullopt;
	const auto spec = std::ranges::find(FUEL_SPECS, rest.substr(0, slash), &PeepFuelSpec::label);
	if (spec == FUEL_SPECS.end()) return std::nullopt;
	const std::optional<uint32_t> tenths = BadgeLabelFigure<uint32_t>(rest.substr(slash + 1), {});
	if (!tenths.has_value()) return std::nullopt;
	return PeepEngineBurn{static_cast<PeepFuelKind>(spec - FUEL_SPECS.begin()), *tenths};
}

/** The burn a set's peeps_fuel/<kind>/<tenths> badge gives @p e, with the km of its peeps_year_km/<km> badge, or none. */
static PeepEngineBurn BadgeBurn(const Engine *e)
{
	static constexpr std::string_view YEAR_KM_PREFIX = "peeps_year_km/";
	PeepEngineBurn burn;
	uint32_t year_km = 0;
	for (BadgeID index : e->badges) {
		const Badge *badge = GetBadge(index);
		if (badge == nullptr) continue;
		if (const std::optional<PeepEngineBurn> fuel = FuelBadge(badge->label); fuel.has_value()) burn = *fuel;
		if (const std::optional<uint32_t> km = BadgeLabelFigure<uint32_t>(badge->label, YEAR_KM_PREFIX); km.has_value()) year_km = *km;
	}
	burn.year_km = year_km;
	return burn;
}

void BuildPeepFuelBurns()
{
	_engine_burns.clear();
	for (const Engine *e : Engine::Iterate()) {
		const PeepEngineBurn burn = BadgeBurn(e);
		if (burn.tenths == 0) continue;
		if (_engine_burns.size() <= e->index.base()) _engine_burns.resize(e->index.base() + 1);
		_engine_burns[e->index.base()] = burn;
	}
}

static PeepEngineBurn EngineBurn(EngineID engine)
{
	if (engine.base() >= _engine_burns.size()) return {};
	return _engine_burns[engine.base()];
}

using PeepFuelRates = std::array<uint64_t, PEEP_FUEL_KINDS>;

/** Twentieths of a litre or kWh a 100 km @p front's consist burns by kind. A train sums its parts and halves a multiheaded part, as its running cost does. */
static PeepFuelRates ConsistRates(const Vehicle *front)
{
	PeepFuelRates rates{};
	if (front->type != VehicleType::Train) {
		const PeepEngineBurn burn = EngineBurn(front->engine_type);
		if (burn.tenths != 0) rates[to_underlying(burn.kind)] = 2 * burn.tenths;
		return rates;
	}
	for (const Train *part = Train::From(front); part != nullptr; part = part->GetNextVehicle()) {
		const PeepEngineBurn burn = EngineBurn(part->engine_type);
		if (burn.tenths == 0) continue;
		rates[to_underlying(burn.kind)] += part->IsMultiheaded() ? burn.tenths : 2 * burn.tenths;
	}
	return rates;
}

PeepFuelUse PeepConsistFuelUse(const Vehicle *front)
{
	const PeepFuelRates rates = ConsistRates(front);
	PeepFuelUse use;
	for (size_t kind = 0; kind < PEEP_FUEL_KINDS; kind++) {
		if (rates[kind] == 0) continue;
		if (static_cast<PeepFuelKind>(kind) == PeepFuelKind::Power) {
			use.power = true;
		} else {
			use.liquid = true;
		}
	}
	return use;
}

/** @p kind's price now in 256ths of a pound a thousand litres or MWh: its 2020 base scaled by the running costs difficulty and risen with inflation as running costs are, a liquid's times the market factor. */
static uint64_t FuelPrice(PeepFuelKind kind)
{
	/* 256ths are 32 times eighths, so the difficulty's eighths scale the base exactly. */
	const uint64_t eighths = DifficultyCostEighths(_settings_game.difficulty.vehicle_costs);
	const uint64_t base = (static_cast<uint64_t>(FUEL_SPECS[to_underlying(kind)].price_thousand) * 32 * eighths * _economy.inflation_prices) >> 16;
	if (kind == PeepFuelKind::Power) return base;
	return base * _peep_world.fuel_market.factor / PeepFuelMarket::ONE;
}

Money PeepEngineYearFuelCost(EngineID engine)
{
	const PeepEngineBurn burn = EngineBurn(engine);
	if (burn.tenths == 0 || burn.year_km == 0) return 0;
	/* A km at a tenth of a litre or kWh a 100 km burns a millilitre or Wh. */
	const uint64_t amount = static_cast<uint64_t>(burn.year_km) * burn.tenths;
	return static_cast<Money>((amount * FuelPrice(burn.kind) + FUEL_MONEY_PARTS * 128) / (FUEL_MONEY_PARTS * 256));
}

std::string PeepEngineBurnText(EngineID engine)
{
	static constexpr std::array<StringID, PEEP_FUEL_KINDS> KIND_NAMES{{
		STR_PEEP_FUEL_KIND_DIESEL, STR_PEEP_FUEL_KIND_PETROL, STR_PEEP_FUEL_KIND_JET, STR_PEEP_FUEL_KIND_MARINE, STR_PEEP_FUEL_KIND_POWER,
	}};
	const PeepEngineBurn burn = EngineBurn(engine);
	if (burn.tenths == 0) return {};
	const StringID text = burn.kind == PeepFuelKind::Power ? STR_PEEP_FUEL_BURN_KWH : STR_PEEP_FUEL_BURN_LITRES;
	const bool whole = burn.tenths % 10 == 0;
	return GetString(text, KIND_NAMES[to_underlying(burn.kind)], whole ? burn.tenths / 10 : burn.tenths, whole ? 0 : 1);
}

void ChargePeepFuel(Vehicle *front)
{
	PeepVehicleFuel &fuel = front->fuel;
	if (fuel.progress == 0) return;
	const uint64_t progress = std::exchange(fuel.progress, 0);
	const PeepFuelRates rates = ConsistRates(front);

	uint64_t money = fuel.money_rest;
	for (size_t kind = 0; kind < PEEP_FUEL_KINDS; kind++) {
		if (rates[kind] == 0) continue;
		const uint64_t parts = progress * rates[kind] * FUEL_PARTS_PER_UNIT_BURN + fuel.amount_rest[kind];
		const uint64_t amount = parts / FUEL_PARTS_PER_AMOUNT;
		fuel.amount_rest[kind] = static_cast<uint32_t>(parts % FUEL_PARTS_PER_AMOUNT);
		uint64_t bought = amount;
		if (static_cast<PeepFuelKind>(kind) == PeepFuelKind::Power) {
			const uint64_t own = std::min(fuel.own_wh, amount);
			fuel.own_wh -= own;
			fuel.own_year_wh += own;
			fuel.since_fill_wh += amount;
			fuel.power_wh += amount;
			bought -= own;
		} else {
			/* Every liquid kind burns from the one pool a tank filled. */
			const uint64_t own = std::min(fuel.own_ml, amount);
			fuel.own_ml -= own;
			fuel.own_year_ml += own;
			fuel.since_fill_ml += amount;
			fuel.liquid_ml += amount;
			_peep_world.fuel_market.burn_ml[0] += amount;
			bought -= own;
		}
		money += bought * FuelPrice(static_cast<PeepFuelKind>(kind));
	}
	fuel.money_rest = static_cast<uint32_t>(money % FUEL_MONEY_PARTS);
	const Money cost = money / FUEL_MONEY_PARTS;
	if (cost == 0) return;

	fuel.cost += cost;
	front->profit_this_year -= cost;
	SubtractMoneyFromCompanyFract(front->owner, CommandCost(ExpensesType::Fuel, cost));
}

void ResetPeepFuelYear()
{
	for (Vehicle *v : Vehicle::Iterate()) {
		if (v->fuel.cost == 0 && v->fuel.liquid_ml == 0 && v->fuel.power_wh == 0 && v->fuel.own_year_ml == 0 && v->fuel.own_year_wh == 0) continue;
		v->fuel.ResetYear();
		SetWindowDirty(WindowClass::VehicleDetails, v->index);
	}
}

std::string PeepFuelTestLine(const Vehicle *front)
{
	const PeepFuelRates rates = ConsistRates(front);
	const PeepVehicleFuel &fuel = front->fuel;
	std::string burns;
	/* Advance units driven this year, worked back from the burn, which a test checks against the vehicle's moves. Exact for a consist of one kind. */
	uint64_t units = fuel.progress;
	for (size_t kind = 0; kind < PEEP_FUEL_KINDS; kind++) {
		if (rates[kind] == 0) continue;
		burns += fmt::format(",{} {:.1f}/100km at {:.4f}", FUEL_SPECS[kind].label, rates[kind] / 20.0, FuelPrice(static_cast<PeepFuelKind>(kind)) / 256'000.0);
		const uint64_t amount = static_cast<PeepFuelKind>(kind) == PeepFuelKind::Power ? fuel.power_wh : fuel.liquid_ml;
		units += (amount * FUEL_PARTS_PER_AMOUNT + fuel.amount_rest[kind]) / (rates[kind] * FUEL_PARTS_PER_UNIT_BURN);
	}
	return fmt::format("fuel,{},type {},owner {},engine {}{},litres {:.3f},kwh {:.3f},cost {:.2f},profit {},units {},uncharged {},at {} {},dir {},own {:.3f},since fill {:.3f},own year {:.3f},"
			"own kwh {:.3f},since fill kwh {:.3f},own year kwh {:.3f}",
			front->index, to_underlying(front->type), front->owner.base() + 1, front->engine_type, burns,
			fuel.liquid_ml / 1000.0, fuel.power_wh / 1000.0, fuel.cost.base() / 256.0, front->profit_this_year.base() >> 8,
			units, fuel.progress, front->x_pos, front->y_pos, to_underlying(front->direction),
			fuel.own_ml / 1000.0, fuel.since_fill_ml / 1000.0, fuel.own_year_ml / 1000.0,
			fuel.own_wh / 1000.0, fuel.since_fill_wh / 1000.0, fuel.own_year_wh / 1000.0);
}

/* Company fuel tanks (docs/peeps-fuel.md Tanks). */

static constexpr uint64_t ROAD_DEPOT_TANK_ML = 50'000'000;
static constexpr uint64_t RAIL_DEPOT_TANK_ML = 150'000'000;
static constexpr uint64_t SHIP_DEPOT_TANK_ML = 300'000'000;
static constexpr uint64_t FUEL_FARM_TANK_ML = 1'000'000'000;

/** The refinery's fuel, which fills every tank. */
static CargoType TankCargo()
{
	return GetCargoTypeByLabel(CargoLabel{"PETR"});
}

/** Millilitres in a unit of @p cargo: a base unit is 1,000 L, so a tenth 100 L. */
static uint64_t UnitMl(CargoType cargo)
{
	return 1'000'000 / CargoSpec::Get(cargo)->UnitsPerBaseUnit();
}

static uint64_t DepotTankCapacity(TileIndex tile)
{
	switch (GetDepotVehicleType(tile)) {
		case VehicleType::Train: return RAIL_DEPOT_TANK_ML;
		case VehicleType::Road: return ROAD_DEPOT_TANK_ML;
		case VehicleType::Ship: return SHIP_DEPOT_TANK_ML;
		default: return 0;
	}
}

static uint64_t FarmCapacity(const Station *st)
{
	if (!st->airport.IsModular()) return 0;
	return st->airport.modular.fuel_farms.size() * FUEL_FARM_TANK_ML;
}

/** A tank a delivery at a station can fill, the station's own farms where the depot is invalid. */
struct FuelTankSlot {
	DepotID depot;
	uint64_t level_ml;
	uint64_t capacity_ml;
	uint64_t use_ml; ///< What its vehicles asked a peep day, which sets its target.
	bool low;        ///< It is dry or holds under #TAKER_LOW_DAYS peep days of that.
	bool running_out; ///< It is dry or holds under #TAKER_RUNNING_OUT_DAYS peep days of that.
};

/** @p tank, nullptr before its first delivery, of @p depot or a station's farms, as a delivery sees it. */
static FuelTankSlot TankSlot(DepotID depot, const PeepFuelTank *tank, uint64_t capacity_ml)
{
	if (tank == nullptr) return {depot, 0, capacity_ml, 0, false, false};
	const bool low = tank->dry || tank->level_ml < TAKER_LOW_DAYS * tank->use_ml;
	return {depot, tank->level_ml, capacity_ml, tank->use_ml, low, tank->dry || tank->level_ml < TAKER_RUNNING_OUT_DAYS * tank->use_ml};
}

/** Whether @p tile is a depot of @p company with a tank, either tile of a ship depot. */
static bool IsTankDepotTile(TileIndex tile, CompanyID company)
{
	return IsDepotTile(tile) && !IsHangarTile(tile) && GetTileOwner(tile) == company;
}

/** Whether a delivery of fuel by the owner of @p st fills any tank, stopping at the first, since the acceptance update runs for every station. */
static bool HasStationTank(const Station *st)
{
	if (FarmCapacity(st) > 0) return true;
	BitmapTileIterator it(st->catchment_tiles);
	for (TileIndex tile = it; tile != INVALID_TILE; tile = ++it) {
		if (IsTankDepotTile(tile, st->owner)) return true;
	}
	return false;
}

/** The tanks a delivery of fuel by @p company at @p st fills: the station's own fuel farms, then its owner's depots in its catchment, in index order. Another company's station fills none. */
static std::vector<FuelTankSlot> StationTanks(const Station *st, CompanyID company)
{
	std::vector<FuelTankSlot> slots;
	if (company != st->owner) return slots;
	const uint64_t farms = FarmCapacity(st);
	if (farms > 0) {
		const auto tank = _peep_world.farm_tanks.find(st->index);
		slots.push_back(TankSlot(DepotID::Invalid(), tank != _peep_world.farm_tanks.end() ? &tank->second : nullptr, farms));
	}
	/* Walking the catchment beats the depot pool, since every acceptance update and fuel delivery asks. */
	std::vector<DepotID> depots;
	BitmapTileIterator it(st->catchment_tiles);
	for (TileIndex tile = it; tile != INVALID_TILE; tile = ++it) {
		if (IsTankDepotTile(tile, company)) depots.push_back(GetDepotIndex(tile));
	}
	std::ranges::sort(depots);
	const auto [repeats, depots_end] = std::ranges::unique(depots);
	depots.erase(repeats, depots_end);
	for (DepotID depot : depots) {
		const auto tank = _peep_world.depot_tanks.find(depot);
		slots.push_back(TankSlot(depot, tank != _peep_world.depot_tanks.end() ? &tank->second : nullptr, DepotTankCapacity(Depot::Get(depot)->xy)));
	}
	return slots;
}

/** The millilitres the tank of @p slot fills @p to: its target or its size. */
static uint64_t SlotLine(const FuelTankSlot &slot, PeepFillTo to)
{
	return to == PeepFillTo::Full ? slot.capacity_ml : PeepRefillTarget(slot.use_ml, slot.capacity_ml, PeepStockDays(TankCargo()));
}

/** Whole units of @p unit_ml the tank of @p slot takes filled @p to its target or full, the last one part spilled past that line. */
static uint64_t SlotRoomUnits(const FuelTankSlot &slot, uint64_t unit_ml, PeepFillTo to)
{
	const uint64_t line = SlotLine(slot, to);
	if (slot.level_ml >= line) return 0;
	return (line - slot.level_ml + unit_ml - 1) / unit_ml;
}

PeepStopFill PeepFuelTankStopFill(const Station *st, CargoType cargo, CompanyID company)
{
	PeepStopFill fill;
	if (cargo != TankCargo() || !IsValidCargoType(cargo)) return fill;
	const uint64_t unit_ml = UnitMl(cargo);
	const uint days = PeepStockDays(cargo);
	uint64_t room = 0;
	for (const FuelTankSlot &slot : StationTanks(st, company)) {
		const uint64_t slot_room = SlotRoomUnits(slot, unit_ml, PeepFillTo::Target);
		if (slot_room == 0) continue;
		room += slot_room;
		fill.need += PeepRefillNeed(slot.use_ml, slot.level_ml, slot.capacity_ml, days) * PEEP_PACE_ONE / unit_ml;
	}
	fill.room = ClampTo<uint>(room);
	return fill;
}

uint PeepFuelTankRoom(const Station *st, CargoType cargo, CompanyID company)
{
	if (cargo != TankCargo() || !IsValidCargoType(cargo)) return 0;
	const uint64_t unit_ml = UnitMl(cargo);
	uint64_t room = 0;
	for (const FuelTankSlot &slot : StationTanks(st, company)) room += SlotRoomUnits(slot, unit_ml, PeepFillTo::Full);
	return ClampTo<uint>(room);
}

void AddFuelTankTakers(std::vector<FreightTaker> &takers, const Station *st, CargoType cargo, CompanyID company)
{
	if (cargo != TankCargo() || !IsValidCargoType(cargo)) return;
	const uint64_t unit_ml = UnitMl(cargo);
	for (const FuelTankSlot &slot : StationTanks(st, company)) {
		const uint64_t need = PeepRefillNeed(slot.use_ml, slot.level_ml, slot.capacity_ml, PeepStockDays(cargo)) * PEEP_PACE_ONE / unit_ml;
		FreightTaker &taker = takers.emplace_back();
		taker.buyer = {FreightBuyerKind::DepotTank, cargo, company, slot.depot.base()};
		if (slot.depot == DepotID::Invalid()) taker.buyer = {FreightBuyerKind::AirportTank, cargo, company, st->index.base()};
		taker.room = SlotRoomUnits(slot, unit_ml, PeepFillTo::Full);
		taker.need = std::min<uint64_t>(need, INT32_MAX);
		taker.holds = slot.capacity_ml / unit_ml;
		taker.low = slot.low;
		taker.running_out = slot.running_out;
	}
}

/** Whether fuel delivered at @p st fills its owner's tanks, which makes it accept fuel. */
static bool TanksAccept(const Station *st)
{
	return Company::IsValidID(st->owner) && HasStationTank(st);
}

CargoTypes AddPeepFuelTankAcceptance(const Station *st, CargoArray &acceptance)
{
	const CargoType cargo = TankCargo();
	if (!IsValidCargoType(cargo)) return {};
	const bool tanks = TanksAccept(st);
	const bool had_tanks = tanks ? !_peep_world.tank_accepting.insert(st->index).second : _peep_world.tank_accepting.erase(st->index) > 0;
	/* Eight eighths make a station accept a cargo. */
	if (tanks) acceptance[cargo] = std::max<uint>(acceptance[cargo], 8);
	return tanks || had_tanks ? CargoTypes{cargo} : CargoTypes{};
}

void AfterLoadPeepFuelTanks()
{
	_peep_world.tank_accepting.clear();
	if (!IsValidCargoType(TankCargo())) return;
	for (const Station *st : Station::Iterate()) {
		if (TanksAccept(st)) _peep_world.tank_accepting.insert(st->index);
	}
}

/** Redraw the depot windows reading the tank of @p depot, and its tank on the map, or every hangar window of @p st where it is invalid. */
static void MarkTankDirty(DepotID depot, const Station *st)
{
	if (depot != DepotID::Invalid()) {
		const TileIndex tile = Depot::Get(depot)->xy;
		SetWindowDirty(WindowClass::VehicleDepot, tile.base());
		MarkTileDirtyByTile(tile);
		if (IsShipDepotTile(tile)) MarkTileDirtyByTile(GetOtherShipDepotTile(tile));
		return;
	}
	for (TileIndex hangar : st->airport.modular.hangars) SetWindowDirty(WindowClass::VehicleDepot, hangar.base());
}

/** The economy month a tank's month counter runs over. */
static uint32_t TankMonth()
{
	return static_cast<uint32_t>(EconTime::CurYear().base() * 12 + EconTime::CurMonth());
}

/** Month key @p key, year times 12 plus month, moved as far as a date shift of @p interval moves it, or 0 when it falls before the first date. */
static uint32_t ShiftMonthKey(uint32_t key, EconTime::DateDelta interval)
{
	/* Shifted from mid month, so a jump by whole years keeps the month whether the caller shifts before or after setting the new date. */
	const EconTime::Year year{static_cast<int32_t>(key / 12)};
	const EconTime::Date shifted = EconTime::ConvertYMDToDate(year, static_cast<EconTime::Month>(key % 12), 15) + interval;
	if (shifted < EconTime::Date{0}) return 0;
	const EconTime::YearMonthDay shifted_ymd = EconTime::ConvertDateToYMD(shifted);
	return static_cast<uint32_t>(shifted_ymd.year.base() * 12 + shifted_ymd.month);
}

/** Move @p tank's month keys as far as a date shift of @p interval moves them. */
static void ShiftTankMonth(PeepFuelTank &tank, EconTime::DateDelta interval)
{
	if (tank.charged_month != 0) tank.charged_month = ShiftMonthKey(tank.charged_month, interval);
	if (tank.delivered_month_ml == 0) return;
	tank.month = ShiftMonthKey(tank.month, interval);
	if (tank.month == 0) tank.delivered_month_ml = 0;
}

void ShiftPeepFuelTankDates(EconTime::DateDelta interval)
{
	for (auto &[depot, tank] : _peep_world.depot_tanks) ShiftTankMonth(tank, interval);
	for (auto &[station, tank] : _peep_world.farm_tanks) ShiftTankMonth(tank, interval);
}

uint FillPeepFuelTanks(const Station *st, CargoType cargo, CompanyID company, uint units, PeepFillTo to, uint64_t &litres)
{
	if (units == 0 || cargo != TankCargo() || !IsValidCargoType(cargo)) return 0;
	std::vector<FuelTankSlot> slots = StationTanks(st, company);
	if (slots.empty()) return 0;
	/* Lowest against the line it fills to first. Ties keep farms, then depot order. */
	std::ranges::stable_sort(slots, [to](const FuelTankSlot &a, const FuelTankSlot &b) {
		return PeepLowerAgainstLine(a.level_ml, SlotLine(a, to), b.level_ml, SlotLine(b, to));
	});
	const uint64_t unit_ml = UnitMl(cargo);
	const uint32_t month = TankMonth();
	uint left = units;
	for (const FuelTankSlot &slot : slots) {
		if (left == 0) break;
		const uint take = static_cast<uint>(std::min<uint64_t>(left, SlotRoomUnits(slot, unit_ml, to)));
		if (take == 0) continue;
		left -= take;
		PeepFuelTank &tank = slot.depot == DepotID::Invalid() ? _peep_world.farm_tanks[st->index] : _peep_world.depot_tanks[slot.depot];
		const uint64_t added = std::min<uint64_t>(take * unit_ml, slot.capacity_ml - tank.level_ml);
		tank.level_ml += added;
		tank.delivered_today_ml += added;
		if (tank.month != month) tank.delivered_month_ml = 0;
		tank.month = month;
		tank.delivered_month_ml += added;
		litres += added / 1000;
		tank.dry = false;
		MarkTankDirty(slot.depot, st);
	}
	return units - left;
}

/** Fill @p v's own fuel at @p tank from what it burned since its last fill, as much as the tank holds. */
static void FillLiquid(Vehicle *v, PeepFuelTank &tank, DepotID depot, const Station *st)
{
	PeepVehicleFuel &fuel = v->fuel;
	if (fuel.since_fill_ml == 0) return;
	tank.fills_today = static_cast<uint16_t>(std::min<uint>(tank.fills_today + 1, UINT16_MAX));
	const uint64_t asked = std::exchange(fuel.since_fill_ml, 0);
	tank.asked_today_ml += asked;
	const uint64_t take = std::min(asked, tank.level_ml);
	if (take == 0) return;
	tank.level_ml -= take;
	fuel.own_ml += take;
	if (tank.level_ml == 0) tank.dry = true;
	MarkTankDirty(depot, st);
	SetWindowDirty(WindowClass::VehicleDetails, v->index);
}

/**
 * Charge @p v at its company's depot @p depot from the company's power credits in reach, nearest station first, for the power it drew since its last fill.
 * Its company's first visit in a station's reach opens its credit there (DESIGN.md Company fuel grid and price).
 */
static void ChargePower(Vehicle *v, PeepFuelTank &tank, DepotID depot)
{
	const TileIndex tile = Depot::Get(depot)->xy;
	const std::vector<std::pair<uint, IndustryID>> grid = PeepGridPowerStations(tile);
	for (const auto &[distance, station] : grid) {
		if (_peep_world.power_credits.try_emplace({station, v->owner}).second) SetWindowDirty(WindowClass::IndustryView, station);
	}
	PeepVehicleFuel &fuel = v->fuel;
	if (fuel.since_fill_wh == 0) return;
	tank.charges_today = static_cast<uint16_t>(std::min<uint>(tank.charges_today + 1, UINT16_MAX));
	tank.charged_month = TankMonth();
	uint64_t asked = std::exchange(fuel.since_fill_wh, 0);
	for (const auto &[distance, station] : grid) {
		if (asked == 0) break;
		PeepPowerCredit &credit = _peep_world.power_credits[{station, v->owner}];
		const uint64_t take = std::min(asked, credit.wh);
		if (take == 0) continue;
		credit.wh -= take;
		credit.drawn_today_wh += take;
		asked -= take;
		fuel.own_wh += take;
		SetWindowDirty(WindowClass::IndustryView, station);
		/* Every depot of the company in this station's reach reads the credit. */
		SetWindowClassesDirty(WindowClass::VehicleDepot);
	}
	/* What no credit held still counts as drawn, spread over the credits a stop can fill, so an empty credit asks for coal (DESIGN.md Where a need goes, Credits). */
	if (asked > 0) {
		std::vector<bool> fillable;
		for (const auto &[distance, station] : grid) fillable.push_back(IsPeepPowerCreditFillable(station, v->owner));
		const std::vector<uint64_t> draws = SpreadPowerDraw(asked, fillable);
		for (size_t i = 0; i < grid.size(); i++) _peep_world.power_credits[{grid[i].second, v->owner}].drawn_today_wh += draws[i];
	}
	MarkTankDirty(depot, nullptr);
	SetWindowDirty(WindowClass::VehicleDetails, v->index);
}

void FillPeepVehicleFuel(Vehicle *v)
{
	if (!v->IsPrimaryVehicle() || v->IsCompanyVan()) return;
	const PeepFuelUse use = PeepConsistFuelUse(v);
	if (!use.Any()) return;
	const TileIndex tile = v->tile;
	if (IsHangarTile(tile)) {
		const Station *st = Station::GetByTile(tile);
		if (!use.liquid || st->owner != v->owner || FarmCapacity(st) == 0) return;
		ChargePeepFuel(v);
		FillLiquid(v, _peep_world.farm_tanks[st->index], DepotID::Invalid(), st);
		return;
	}
	if (!IsDepotTile(tile) || GetTileOwner(tile) != v->owner) return;
	const DepotID depot = GetDepotIndex(tile);
	PeepFuelTank &tank = _peep_world.depot_tanks[depot];
	/* Charge the burn so far first, so the fill takes all of it and the charge burns what it held before. */
	ChargePeepFuel(v);
	if (use.liquid) FillLiquid(v, tank, depot, nullptr);
	if (use.power) ChargePower(v, tank, depot);
}

/** The tank of depot or hangar @p tile, read only, with its capacity, or nullptr for no tank yet. */
static std::pair<const PeepFuelTank *, uint64_t> TankAt(TileIndex tile)
{
	if (IsHangarTile(tile)) {
		const Station *st = Station::GetByTile(tile);
		const auto tank = _peep_world.farm_tanks.find(st->index);
		return {tank == _peep_world.farm_tanks.end() ? nullptr : &tank->second, FarmCapacity(st)};
	}
	if (!IsDepotTile(tile)) return {nullptr, 0};
	const auto tank = _peep_world.depot_tanks.find(GetDepotIndex(tile));
	return {tank == _peep_world.depot_tanks.end() ? nullptr : &tank->second, DepotTankCapacity(tile)};
}

std::optional<PeepFuelTankView> GetPeepFuelTank(TileIndex tile)
{
	const auto [tank, capacity] = TankAt(tile);
	if (capacity == 0) return std::nullopt;
	PeepFuelTankView view;
	view.capacity_ml = capacity;
	if (tank == nullptr) return view;
	view.level_ml = tank->level_ml;
	view.asked_day_ml = tank->asked_day_ml;
	view.delivered_day_ml = tank->delivered_day_ml;
	view.delivered_month_ml = tank->month == TankMonth() ? tank->delivered_month_ml : 0;
	view.fills_day = tank->fills_day;
	view.charges_day = tank->charges_day;
	static constexpr uint32_t POWER_SHOWN_MONTHS = 12;
	if (IsHangarTile(tile) || tank->charged_month == 0 || TankMonth() - tank->charged_month >= POWER_SHOWN_MONTHS) return view;
	view.power = true;
	const Owner owner = GetTileOwner(tile);
	for (const auto &[distance, station] : PeepGridPowerStations(tile)) {
		view.grid = true;
		const auto credit = _peep_world.power_credits.find({station, owner});
		if (credit == _peep_world.power_credits.end()) continue;
		view.power_wh += credit->second.wh;
		if (credit->second.wh > 0 && view.power_from == IndustryID::Invalid()) view.power_from = station;
	}
	return view;
}

/**
 * Millilitres a peep day the tank of depot or hangar @p tile needs (DESIGN.md One demand rule, Fuel tanks): its use plus the refill toward the smaller
 * of the fuel's stock days of use and its size, over those days. Its deliveries still fill it to its size.
 */
uint64_t PeepFuelTankNeed(TileIndex tile)
{
	const auto [tank, capacity] = TankAt(tile);
	const CargoType cargo = TankCargo();
	if (tank == nullptr || capacity == 0 || !IsValidCargoType(cargo)) return 0;
	return PeepRefillNeed(tank->use_ml, tank->level_ml, capacity, PeepStockDays(cargo));
}

uint64_t PeepRefillTarget(uint64_t flow, uint64_t size, uint days)
{
	return std::min(flow * days, size);
}

uint64_t PeepRefillNeed(uint64_t flow, uint64_t held, uint64_t size, uint days)
{
	const int64_t target = static_cast<int64_t>(PeepRefillTarget(flow, size, days));
	const int64_t need = static_cast<int64_t>(flow) + (target - static_cast<int64_t>(held)) / static_cast<int64_t>(days);
	return static_cast<uint64_t>(std::max<int64_t>(need, 0));
}

std::vector<uint64_t> SpreadPowerDraw(uint64_t asked, const std::vector<bool> &fillable)
{
	std::vector<uint64_t> draws(fillable.size());
	const size_t open = std::ranges::count(fillable, true);
	const size_t over = open > 0 ? open : fillable.size();
	if (over == 0) return draws;
	uint64_t rest = asked % over;
	for (size_t i = 0; i < fillable.size(); i++) {
		if (open > 0 && !fillable[i]) continue;
		/* The remainder goes to the nearest, so the draws sum to what was asked. */
		draws[i] = asked / over + (rest > 0 ? 1 : 0);
		if (rest > 0) rest--;
	}
	return draws;
}

uint64_t PeepFlowAfterDay(uint64_t flow, uint64_t day)
{
	/* A quarter a day, so a depot whose trucks all fill on one day in ten still asks for its average use. */
	return (flow * 3 + day) / 4;
}

CargoType PeepFuelTankCargo()
{
	return TankCargo();
}

uint64_t PeepFuelTankNeedParts(TileIndex tile)
{
	const CargoType cargo = TankCargo();
	if (!IsValidCargoType(cargo)) return 0;
	return (PeepFuelTankNeed(tile) << OUTPUT_PART_BITS) / UnitMl(cargo);
}

bool DoesPeepDepotTankHoldFuel(TileIndex tile)
{
	const auto tank = _peep_world.depot_tanks.find(GetDepotIndex(tile));
	return tank != _peep_world.depot_tanks.end() && tank->second.level_ml > 0;
}

void OnPeepFuelFarmsChanged(const Station *st)
{
	const auto tank = _peep_world.farm_tanks.find(st->index);
	if (tank == _peep_world.farm_tanks.end()) return;
	const uint64_t capacity = FarmCapacity(st);
	if (capacity == 0) {
		_peep_world.farm_tanks.erase(tank);
		return;
	}
	tank->second.level_ml = std::min(tank->second.level_ml, capacity);
}

void ForgetPeepDepotTank(DepotID depot)
{
	_peep_world.depot_tanks.erase(depot);
}

void ForgetPeepFarmTank(StationID station)
{
	_peep_world.farm_tanks.erase(station);
	_peep_world.tank_accepting.erase(station);
}

std::optional<std::string> PeepFuelTankTestLine(TileIndex tile)
{
	const auto [tank, capacity] = TankAt(tile);
	if (capacity == 0) return std::nullopt;
	const PeepFuelTank empty;
	const PeepFuelTank &shown = tank != nullptr ? *tank : empty;
	const PeepFuelTankView view = *GetPeepFuelTank(tile);
	return fmt::format("tank,{},{},litres {:.3f},capacity {},dry {},asked day {:.3f},delivered day {:.3f},delivered month {:.3f},fills day {},asked today {:.3f},delivered today {:.3f},fills today {},"
			"charges day {},charges today {},power {},grid {},power mwh {:.3f},power from {},use day {:.3f},need day {:.3f}",
			TileX(tile), TileY(tile), shown.level_ml / 1000.0, capacity / 1000, shown.dry ? 1 : 0, shown.asked_day_ml / 1000.0, shown.delivered_day_ml / 1000.0,
			shown.month == TankMonth() ? shown.delivered_month_ml / 1000.0 : 0.0, shown.fills_day, shown.asked_today_ml / 1000.0, shown.delivered_today_ml / 1000.0, shown.fills_today,
			shown.charges_day, shown.charges_today, view.power ? 1 : 0, view.grid ? 1 : 0, view.power_wh / 1'000'000.0,
			view.power_from == IndustryID::Invalid() ? -1 : static_cast<int>(view.power_from.base()), shown.use_ml / 1000.0, PeepFuelTankNeed(tile) / 1000.0);
}

/** A tile of each tank there is: its depot's, or the first hangar of a farm pool's airport. */
std::vector<TileIndex> PeepFuelTankTiles()
{
	std::vector<TileIndex> tiles;
	for (const auto &[depot, tank] : _peep_world.depot_tanks) tiles.push_back(Depot::Get(depot)->xy);
	for (const auto &[station, tank] : _peep_world.farm_tanks) {
		const Station *st = Station::Get(station);
		if (!st->airport.modular.hangars.empty()) tiles.push_back(st->airport.modular.hangars.front());
	}
	return tiles;
}

/** A tile of each tank a delivery by the owner of @p st fills, in the order they are listed before the emptiest goes first. */
std::vector<TileIndex> PeepStationTankTiles(const Station *st)
{
	std::vector<TileIndex> tiles;
	for (const FuelTankSlot &slot : StationTanks(st, st->owner)) {
		if (slot.depot != DepotID::Invalid()) {
			tiles.push_back(Depot::Get(slot.depot)->xy);
		} else if (!st->airport.modular.hangars.empty()) {
			tiles.push_back(st->airport.modular.hangars.front());
		}
	}
	return tiles;
}

/** Set the tank of depot or hangar @p tile to @p litres, clamped to its size. Emptying a tank that held fuel leaves it dry, as a draw would. */
bool SetPeepFuelTankLevel(TileIndex tile, uint64_t litres)
{
	const uint64_t capacity = TankAt(tile).second;
	if (capacity == 0) return false;
	const Station *st = IsHangarTile(tile) ? Station::GetByTile(tile) : nullptr;
	const DepotID depot = st == nullptr ? GetDepotIndex(tile) : DepotID::Invalid();
	PeepFuelTank &tank = st != nullptr ? _peep_world.farm_tanks[st->index] : _peep_world.depot_tanks[depot];
	const bool held = tank.level_ml > 0;
	tank.level_ml = std::min(litres, capacity / 1000) * 1000;
	if (tank.level_ml > 0) tank.dry = false;
	if (tank.level_ml == 0 && held) tank.dry = true;
	MarkTankDirty(depot, st);
	return true;
}

/** Whether @p engine burns power, a liquid, or nothing when empty, for a test that builds a train of both. */
std::optional<bool> PeepEngineBurnsPower(EngineID engine)
{
	const PeepEngineBurn burn = EngineBurn(engine);
	if (burn.tenths == 0) return std::nullopt;
	return burn.kind == PeepFuelKind::Power;
}

void SetPeepOwnFuel(Vehicle *front, uint64_t litres)
{
	front->fuel.own_ml = litres * 1000;
	SetWindowDirty(WindowClass::VehicleDetails, front->index);
}

/** Close the peep day of each tank's counts, and digest the tanks for the state checksum. */
uint64_t RollPeepFuelTanks()
{
	uint64_t digest = (static_cast<uint64_t>(_peep_world.depot_tanks.size()) << 32) | _peep_world.farm_tanks.size();
	auto roll = [&](uint64_t key, PeepFuelTank &tank) {
		tank.asked_day_ml = std::exchange(tank.asked_today_ml, 0);
		tank.use_ml = PeepFlowAfterDay(tank.use_ml, tank.asked_day_ml);
		tank.delivered_day_ml = std::exchange(tank.delivered_today_ml, 0);
		tank.fills_day = std::exchange(tank.fills_today, 0);
		tank.charges_day = std::exchange(tank.charges_today, 0);
		digest = MixDigest(digest, key);
		digest = MixDigest(digest, tank.level_ml ^ (static_cast<uint64_t>(tank.dry) << 63));
		digest = MixDigest(digest, tank.use_ml);
	};
	for (auto &[depot, tank] : _peep_world.depot_tanks) roll(depot.base(), tank);
	for (auto &[station, tank] : _peep_world.farm_tanks) roll(static_cast<uint64_t>(station.base()) << 32, tank);
	for (auto &[key, credit] : _peep_world.power_credits) {
		credit.draw_wh = PeepFlowAfterDay(credit.draw_wh, std::exchange(credit.drawn_today_wh, 0));
		digest = MixDigest(digest, (static_cast<uint64_t>(key.first.base()) << 8) | key.second.base());
		digest = MixDigest(digest, credit.wh);
		digest = MixDigest(digest, credit.draw_wh);
	}
	const PeepFuelMarket &market = _peep_world.fuel_market;
	digest = MixDigest(digest, (static_cast<uint64_t>(market.factor) << 32) | market.target);
	digest = MixDigest(digest, market.reported);
	for (size_t month = 0; month < PeepFuelMarket::MONTHS; month++) {
		digest = MixDigest(digest, market.supply_ml[month]);
		digest = MixDigest(digest, market.burn_ml[month]);
	}
	SetWindowClassesDirty(WindowClass::VehicleDepot);
	return digest;
}

/* The market's oil states, in 65536ths (DESIGN.md Company fuel grid and price). */
static constexpr uint32_t OIL_SHORT_ABOVE = PeepFuelMarket::ONE * 11 / 10;
static constexpr uint32_t OIL_PLENTIFUL_BELOW = PeepFuelMarket::ONE * 9 / 10;
/** Litres of fuel a litre of oil makes at a refinery, in hundredths. */
static constexpr uint64_t FUEL_HUNDREDTHS_PER_OIL = 75;

void OnPeepRefineryDelivery(const Industry *industry, CargoType cargo, uint units)
{
	const CargoType fuel = TankCargo();
	if (units == 0 || !IsValidCargoType(fuel) || cargo != GetCargoTypeByLabel(CT_OIL)) return;
	if (industry->GetCargoProducedIndex(fuel) < 0) return;
	_peep_world.fuel_market.supply_ml[0] += units * UnitMl(cargo) * FUEL_HUNDREDTHS_PER_OIL / 100;
}

/** Where the factor moves: the square root of the burn over the supply of the last months, held to the market's bounds. */
static uint32_t MarketTarget(const PeepFuelMarket &market)
{
	uint64_t burn = 0;
	uint64_t supply = 0;
	for (size_t month = 0; month < PeepFuelMarket::MONTHS; month++) {
		burn += market.burn_ml[month];
		supply += market.supply_ml[month];
	}
	if (burn == 0) return supply > 0 ? PeepFuelMarket::LOWEST : PeepFuelMarket::ONE;
	if (supply == 0) return PeepFuelMarket::HIGHEST;
	/* Both shift alike until the burn times 2^32 fits, which keeps their ratio. */
	while (burn >= (uint64_t{1} << 31)) {
		burn >>= 1;
		supply >>= 1;
	}
	if (supply == 0) return PeepFuelMarket::HIGHEST;
	/* The square root of the ratio in 2^32ths is the root in 65536ths. */
	const uint64_t root = IntSqrt64((burn << 32) / supply);
	return static_cast<uint32_t>(std::clamp<uint64_t>(root, PeepFuelMarket::LOWEST, PeepFuelMarket::HIGHEST));
}

void UpdatePeepFuelMarket()
{
	PeepFuelMarket &market = _peep_world.fuel_market;
	market.target = MarketTarget(market);
	const uint32_t step = market.factor / 10;
	market.factor = market.target > market.factor ? std::min(market.target, market.factor + step) : std::max(market.target, market.factor - step);
	std::shift_right(market.supply_ml.begin(), market.supply_ml.end(), 1);
	std::shift_right(market.burn_ml.begin(), market.burn_ml.end(), 1);
	market.supply_ml[0] = 0;
	market.burn_ml[0] = 0;
	SetWindowClassesDirty(WindowClass::Finances);
	/* The buy windows' running cost and their sorts count fuel at today's price. Autoreplace rebuilds its left list on data 1, its right on 0. */
	InvalidateWindowClassesData(WindowClass::BuildVehicle);
	InvalidateWindowClassesData(WindowClass::BuildVirtualTrain);
	InvalidateWindowClassesData(WindowClass::ReplaceVehicle, 0);
	InvalidateWindowClassesData(WindowClass::ReplaceVehicle, 1);

	const uint32_t moved = market.factor > market.reported ? market.factor - market.reported : market.reported - market.factor;
	/* Rounded down as the step is, so one full step from the reported factor is news. */
	if (moved < market.reported / 10) return;
	const StringID headline = market.factor > market.reported ? STR_NEWS_FUEL_PRICE_RISE : STR_NEWS_FUEL_PRICE_FALL;
	const StringID oil = market.target > OIL_SHORT_ABOVE ? STR_NEWS_FUEL_PRICE_OIL_SHORT : market.target < OIL_PLENTIFUL_BELOW ? STR_NEWS_FUEL_PRICE_OIL_PLENTIFUL : STR_EMPTY;
	market.reported = market.factor;
	AddNewsItem(GetEncodedString(headline, PeepDieselPriceText(), oil), NewsType::Economy, NewsStyle::Normal, {});
}

std::string PeepDieselPriceText()
{
	const CurrencySpec &currency = GetCurrency();
	const uint64_t cents = (FuelPrice(PeepFuelKind::Diesel) * currency.rate * 100 + 128'000) / 256'000;
	std::string text;
	if (currency.symbol_pos.Test(CurrencySymbolPosition::Prefix)) text += currency.prefix;
	text += GetString(STR_JUST_DECIMAL, cents, 2);
	if (currency.symbol_pos.Test(CurrencySymbolPosition::Suffix)) text += currency.suffix;
	return text;
}

StringID PeepOilSupplyString()
{
	const uint32_t target = _peep_world.fuel_market.target;
	if (target > OIL_SHORT_ABOVE) return STR_FINANCES_OIL_SHORT;
	if (target < OIL_PLENTIFUL_BELOW) return STR_FINANCES_OIL_PLENTIFUL;
	return STR_FINANCES_OIL_EVEN;
}
