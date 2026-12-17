/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_sl.cpp Saving and loading of peeps as one flat record array, since a map can hold millions. */

#include "../stdafx.h"
#include "../peeps/peep_world.h"
#include "saveload.h"
#include "extended_ver_sl.h"
#include "../date_func.h"
#include "../company_base.h"
#include "../industry.h"
#include "../depot_base.h"
#include "../station_base.h"
#include "../map_func.h"
#include "../station_map.h"
#include "../town.h"
#include "../town_map.h"
#include "../vehicle_base.h"

#include <algorithm>
#include <numeric>

#include "../safeguards.h"

static constexpr size_t PEEP_HEADER_BYTES = 4 + 8 + 4 + 4 + 1;
static constexpr size_t PEEP_RECORD_BYTES = 5 * 4 + 2 * 2 + 16 * 1;
static constexpr size_t COMMUTE_HEADER_BYTES = 5 * 4;
static constexpr size_t COMMUTE_RECORD_BYTES = 2 + 2 + 4;
/** Each reach group station's record holds the town its node is named after. */
static constexpr size_t REACH_GROUP_RECORD_BYTES = 2 + 4 + 2;
static constexpr size_t GROUP_JOB_RECORD_BYTES = 4 + 4;
static constexpr size_t LEDGER_HEADER_BYTES = 4 + 4;
static constexpr size_t LEDGER_TRIP_BYTES = 2 + 2 + 4;
static constexpr size_t LEDGER_RIDER_BYTES = 4;
static constexpr size_t LEISURE_HEADER_BYTES = 4 * 4;
static constexpr size_t LEISURE_ORIGIN_BYTES = 2 + 4;
static constexpr size_t LEISURE_TABLE_BYTES = 2 + 4;
static constexpr size_t LEISURE_CHOICE_BYTES = 2 + 4 + 4;
static constexpr size_t FAMILY_HEADER_BYTES = 4 * 4;
static constexpr size_t FAMILY_ORIGIN_BYTES = 2 + 2 + 4;
static constexpr size_t FAMILY_TABLE_BYTES = 2 + 4;
static constexpr size_t FAMILY_CHOICE_BYTES = 2 + 2 + 4 + 4;
static constexpr size_t TOUR_HEADER_BYTES = 7 * 4;
static constexpr size_t TOUR_ORIGIN_BYTES = 2 + PEEP_APPETITES * 4;
static constexpr size_t TOUR_TABLE_BYTES = 2 + 4;
static constexpr size_t TOUR_CHOICE_BYTES = 2 + 2 + 1 + 4 + 4;
static constexpr size_t STAY_BYTES = 4 + 2 + 4 + 1 + 1;
static constexpr size_t INTEREST_BYTES = 2 + 2 + 4;
static constexpr size_t HOTEL_DEMAND_BYTES = 2 + 4;
static constexpr size_t MOOD_HEADER_BYTES = 4 * 4;
static constexpr size_t MOOD_BYTES = 2 + PEEP_RIDE_KINDS * 2 * 4 + 4 * 4;
/** A missed ride ends with its two ends or its one place (REDESIGN.md Where rides are missed). */
static constexpr size_t MISS_BYTES = 2 + 1 + 1 + 2 + 4 + 4 + 4;
static constexpr size_t VISITORS_BYTES = 2 + 4 + 4;
static constexpr size_t DEBT_HEADER_BYTES = 4 + 4;
static constexpr size_t DEBT_BYTES = 2 + 1 + 4;
static constexpr size_t STRANDING_BYTES = 4 + 1 + 4;
static constexpr size_t CREW_HEADER_BYTES = 4 + 4 + 4 + 4;
static constexpr size_t CREW_BYTES = 2 + 4 + 6 * 2 + 2 * 1 + 2 + 1 + 2 * 2;
static constexpr size_t STOCK_BYTES = 2 + 1 + 1 + 3 * 4 + PEEP_STOCK_DAYS * 2;
static constexpr size_t OUTPUT_CARRY_BYTES = 2 + 1 + 2;
static constexpr size_t EMPTY_HOME_HEADER_BYTES = 4;
/** An empty home holds whether the town emptied it for want of power. */
static constexpr size_t EMPTY_HOME_BYTES = 4 + 1 + 1;
static constexpr size_t STORE_HEADER_BYTES = 4;
/** A shelf keeps its use, which sets what deliveries fill first and a builders' yard's room. */
static constexpr size_t SHELF_BYTES = 4 * 4 + PEEP_SHELF_DAYS * 4 + 2;
static constexpr size_t STORE_BYTES = 4 + PEEP_FOODS * SHELF_BYTES;
static constexpr size_t SHOP_DEMAND_HEADER_BYTES = 4;
static constexpr size_t COMPANY_SHARES_HEADER_BYTES = 4 + 4;
static constexpr size_t COMPANY_MOOD_BYTES = 2 + 1 + PEEP_RIDE_KINDS * 4 + 4;
static constexpr size_t SHELF_SHARE_BYTES = 4 + 1 + 1 + 4;
/** The ware shelves are those of the stores with no shopping trip yet. */
static constexpr size_t WARE_HEADER_BYTES = 4;
static constexpr size_t WARE_SHELF_BYTES = 4 + 1 + 4 * 4 + PEEP_SHELF_DAYS * 4 + 1;
static constexpr size_t POWER_HEADER_BYTES = 4 + 4 + 4;
static constexpr size_t POWER_STATION_BYTES = 2 + 4 + 2;
/** A town's given record holds what it wanted of the station, which sets its room, and its power record the coal from stations closed since the pass. */
static constexpr size_t POWER_GIVEN_BYTES = 2 + 4 + 4;
/** A town's power record also holds what its residents past the founding size got. */
static constexpr size_t TOWN_POWER_BYTES = 2 + 4 + 4 + 4;
static constexpr size_t GROCERY_PARTS_HEADER_BYTES = 4;
static constexpr size_t GROCERY_PART_BYTES = 2 + 4 + 4;
static constexpr size_t SITES_HEADER_BYTES = 4 + 4;
static constexpr size_t SITE_BYTES = 2 + 4;
static constexpr size_t SITE_PACE_BYTES = 2 + 4 + 4;
static constexpr size_t CONTAINER_HEADER_BYTES = 4;
static constexpr size_t CONTAINER_BYTES = 4 + 2 + 1 + 1 + 4;
static constexpr size_t CORRIDOR_HEADER_BYTES = 4 + 4 + 4;
static constexpr size_t CORRIDOR_HOUSE_BYTES = 4 + 1 + 1 + 2 + 2 + 8;
static constexpr size_t CORRIDOR_ORDER_BYTES = 2 + 1 + 2;
static constexpr size_t CORRIDOR_CLEARED_BYTES = 4 + 2 + 1;
static constexpr size_t DEPOT_HEADER_BYTES = 4 + 4 + 4 + 4;
static constexpr size_t DEPOT_BYTES = 2 + 2 + 2 + 4;
static constexpr size_t DEPOT_BASE_BYTES = 4 + 2;
static constexpr size_t DEPOT_REFUSAL_BYTES = 4 + 4 + 1;
static constexpr size_t HQ_BYTES = 1 + 4 + 2 + 2;
static constexpr size_t NEW_INDUSTRY_HEADER_BYTES = 4;
static constexpr size_t NEW_INDUSTRY_BYTES = 2;
static constexpr size_t STATION_JOBS_HEADER_BYTES = 4 + 4;
static constexpr size_t STATION_JOBS_BYTES = 2 + 4 + 2 * 10 + 4;
static constexpr size_t AIRCRAFT_BASE_BYTES = 4 + 2;
static constexpr size_t COMPANY_MARKS_HEADER_BYTES = 1 + 4;
static constexpr size_t COMPANY_HIRE_BYTES = 4;
static constexpr size_t ORDERS_HEADER_BYTES = 4;
/** Before version 3 the orders block also held each product's sales, which the asked share replaced. */
static constexpr size_t SOLD_COUNT_BYTES = 4;
static constexpr size_t SOLD_BYTES = 2 + 1 + 4 + 4;
static constexpr size_t TAKER_OFF_BYTES = 2 + 1 + 2;
static constexpr size_t HELD_JOBS_HEADER_BYTES = 4;
static constexpr size_t HELD_JOBS_BYTES = 4 + 2 * 2 * COMPANY_HELD_DAYS;
static_assert(COMPANY_HELD_DAYS == 3, "the held jobs block saves 3 days a shift");
static constexpr size_t WAITS_HEADER_BYTES = 4 + 4 + 4;
static constexpr size_t COMPANY_WAIT_BYTES = 2 + 1 + 3 * 4;
static constexpr size_t STOP_WAIT_BYTES = 3 * 2 + 4;
static constexpr size_t WAIT_STAMP_BYTES = 4 + 4 + 1;
static constexpr size_t LINKED_HEADER_BYTES = 4;
static constexpr size_t LINKED_BYTES_V2 = 2 + 1 + 1 + 1 + 8;
static constexpr size_t LINKED_BYTES = LINKED_BYTES_V2 + 8 + 2 + 1;
static constexpr size_t ROSTERS_HEADER_BYTES = 4 + 4;
static constexpr size_t ROSTER_BYTES = 4 + 1 + 2 + 2 + 2 + 4 + 8 + 2 + 4;
static constexpr size_t KEPT_ROTA_BYTES = 8 + 2 + 4 + 4 + 2;
static constexpr size_t ROSTER_DUTY_BYTES = 2 + 2 + 4 + 4;
static constexpr size_t ROSTER_SEAT_BYTES_V8 = 4 + 8 + 8 + 4 + 4 + 8;
static constexpr size_t ROSTER_SEAT_BYTES = ROSTER_SEAT_BYTES_V8 + 1;
static constexpr size_t STATION_HOURS_BYTES = 2 + 2 + 2;
static constexpr size_t STATION_TRAFFIC_HEADER_BYTES = 4;
static constexpr size_t STATION_TRAFFIC_BYTES = 2 + 2 * 4 * to_underlying(PeepTrafficKind::End);
static constexpr size_t DRIVERS_HEADER_BYTES = 4 + 4 + 4;
static constexpr size_t VEHICLE_CREW_BYTES = 4 + 2 + 1 + 4 + 2 + 8 + 4 + 2 + 2;
static constexpr size_t VEHICLE_CREW_ABOARD_BYTES = 4;
static constexpr size_t DRIVER_HELD_BYTES = 4 + 2 * COMPANY_HELD_DAYS;
static constexpr size_t DRIVER_UNREACHABLE_BYTES = 4;
/** The night byte's bit of a driver, beside the night shift's. */
static constexpr uint8_t PEEP_DRIVER_BIT = 0x4;
/** The night byte's bit of the moved mark (DESIGN.md Moving house). */
static constexpr uint8_t PEEP_MOVED_BIT = 0x8;
static constexpr size_t VANS_HEADER_BYTES = 4 + 4 + 4;
static constexpr size_t VAN_BYTES = 4 + 2 + 2 + 2 + 2 + 2 + 1 + 4 + 8 + 4 + 4 + 2 + 2;
static constexpr size_t FUEL_HEADER_BYTES = 4;
/** A vehicle's fuel, then its own fuel, its burn since the last fill and this year's own burn, as litres and again as power. */
static constexpr size_t FUEL_BYTES = 4 + 4 + 4 * PEEP_FUEL_KINDS + 4 + 8 + 8 + 8 + 3 * 8 + 3 * 8;
static constexpr size_t TANK_HEADER_BYTES = 4 + 4;
/** A tank ends with its charge visits and its last charge month. */
static constexpr size_t TANK_BYTES_V2 = 2 + 8 * 6 + 4 + 2 + 2 + 1 + 2 + 2 + 4;
static constexpr size_t TANK_BYTES = TANK_BYTES_V2 + 8;
static constexpr size_t POWER_CREDIT_HEADER_BYTES = 4;
static constexpr size_t POWER_CREDIT_BYTES = 2 + 1 + 8 + 8 + 8;
/** A credit before #XSLFI_PEEPS 4, with no draw. */
static constexpr size_t POWER_CREDIT_BYTES_V3 = 2 + 1 + 8;
static constexpr size_t FUEL_MARKET_BYTES = 4 + 4 + 4 + PeepFuelMarket::MONTHS * (8 + 8);
static constexpr size_t VAN_ROUND_BYTES = 8 + 8 + 1 + 4 + 4 + 4 + 1 + 2 + 2;
static constexpr size_t VAN_PEAK_BYTES = 4 + 2 + 2;
static constexpr size_t VAN_STOP_BYTES = 4 + 1 + 8 + 2 + 2;
static constexpr size_t ERRAND_HEADER_BYTES = 4 + 4 + 4;
static constexpr size_t ERRAND_BYTES = 4 + 2;
static constexpr size_t WARE_HELD_BYTES = 4 + 1;
static constexpr size_t WARE_PART_BYTES = 4 + 1 + 1 + 4;
static constexpr size_t RESTAURANT_HEADER_BYTES = 4;
static constexpr size_t RESTAURANT_BYTES = 2 + 1;
static constexpr uint8_t RESTAURANT_DRAWS_BIT = 0x1;
static constexpr uint8_t RESTAURANT_STOCKED_BIT = 0x2;
static constexpr size_t SENT_HOME_HEADER_BYTES = 4;
static constexpr size_t SENT_HOME_BYTES = 4 + 2;

static bool OnMapOrInvalid(TileIndex tile)
{
	return tile == INVALID_TILE || tile.base() < Map::Size();
}

static void SaveTourOrigins(const TourOrigins &origins)
{
	for (const auto &[station, trips] : origins) {
		SlWriteUint16(station.base());
		for (const uint32_t count : trips) SlWriteUint32(count);
	}
}

static void LoadTourOrigins(TourOrigins &origins, uint32_t count)
{
	origins.clear();
	for (uint32_t i = 0; i < count; i++) {
		const StationID station{SlReadUint16()};
		for (uint32_t &trips : origins[station]) trips = SlReadUint32();
	}
}

static uint32_t CountTourChoices()
{
	uint32_t choices = 0;
	for (const auto &[station, table] : _peep_world.tour_tables) choices += static_cast<uint32_t>(table.size());
	return choices;
}

static void SavePeepTour()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.tours.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.tours_next.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.tour_tables.size()));
	SlWriteUint32(CountTourChoices());
	SlWriteUint32(static_cast<uint32_t>(_peep_world.stays.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.interest.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.hotel_demand.size()));
	SaveTourOrigins(_peep_world.tours);
	SaveTourOrigins(_peep_world.tours_next);
	for (const auto &[station, table] : _peep_world.tour_tables) {
		SlWriteUint16(station.base());
		SlWriteUint32(static_cast<uint32_t>(table.size()));
		for (const TourChoice &choice : table) {
			SlWriteUint16(choice.town.base());
			SlWriteUint16(choice.station.base());
			SlWriteByte(to_underlying(choice.appetite));
			SlWriteUint32(choice.weight);
			SlWriteUint32(choice.ride_ticks);
		}
	}
	for (const auto &[index, stay] : _peep_world.stays) {
		SlWriteUint32(index);
		SlWriteUint16(stay.town.base());
		SlWriteUint32(stay.bed.base());
		SlWriteByte(stay.nights);
		SlWriteByte(stay.with_family ? 1 : 0);
	}
	for (const auto &[towns, interest] : _peep_world.interest) {
		SlWriteUint16(towns.first.base());
		SlWriteUint16(towns.second.base());
		SlWriteUint32(interest);
	}
	for (const auto &[town, demand] : _peep_world.hotel_demand) {
		SlWriteUint16(town.base());
		SlWriteUint32(demand);
	}
}

/**
 * Load the tourism counts, tables, stays, interest and hotel demand.
 * @param bytes Length of the chunk from the tourism part on.
 * @param count Peeps in the chunk.
 * @return The length of the tourism part.
 */
static uint64_t LoadPeepTour(uint64_t bytes, uint32_t count)
{
	const uint32_t tours = SlReadUint32();
	const uint32_t tours_next = SlReadUint32();
	const uint32_t tables = SlReadUint32();
	const uint32_t choices = SlReadUint32();
	const uint32_t stays = SlReadUint32();
	const uint32_t interests = SlReadUint32();
	const uint32_t demands = SlReadUint32();
	const uint64_t tour_bytes = TOUR_HEADER_BYTES + (static_cast<uint64_t>(tours) + tours_next) * TOUR_ORIGIN_BYTES +
			static_cast<uint64_t>(tables) * TOUR_TABLE_BYTES + static_cast<uint64_t>(choices) * TOUR_CHOICE_BYTES + static_cast<uint64_t>(stays) * STAY_BYTES +
			static_cast<uint64_t>(interests) * INTEREST_BYTES + static_cast<uint64_t>(demands) * HOTEL_DEMAND_BYTES;
	if (bytes < tour_bytes) SlErrorCorrupt("PEEP tourism length mismatch");
	LoadTourOrigins(_peep_world.tours, tours);
	LoadTourOrigins(_peep_world.tours_next, tours_next);
	uint32_t choices_read = 0;
	for (uint32_t i = 0; i < tables; i++) {
		const StationID station{SlReadUint16()};
		const uint32_t size = SlReadUint32();
		if (size == 0 || size > choices - choices_read || _peep_world.tour_tables.contains(station)) SlErrorCorrupt("Invalid peep tourism table");
		choices_read += size;
		std::vector<TourChoice> &table = _peep_world.tour_tables[station];
		/* A draw adds up the weights of one appetite's choices in 32 bits. */
		std::array<uint64_t, PEEP_APPETITES> totals{};
		for (uint32_t j = 0; j < size; j++) {
			TourChoice &choice = table.emplace_back();
			choice.town = TownID{SlReadUint16()};
			choice.station = StationID{SlReadUint16()};
			const uint8_t appetite = SlReadByte();
			choice.weight = SlReadUint32();
			choice.ride_ticks = SlReadUint32();
			if (appetite >= PEEP_APPETITES) SlErrorCorrupt("Invalid peep tourism choice");
			choice.appetite = static_cast<PeepAppetite>(appetite);
			totals[appetite] += choice.weight;
			if (!Town::IsValidID(choice.town) || choice.weight == 0 || totals[appetite] > UINT32_MAX || choice.ride_ticks > 2 * PEEP_TOUR_MAX_RIDE_TICKS) SlErrorCorrupt("Invalid peep tourism choice");
		}
	}
	if (choices_read != choices) SlErrorCorrupt("Peep tourism choices missing");
	for (uint32_t i = 0; i < stays; i++) {
		const uint32_t index = SlReadUint32();
		PeepStay stay{TownID{SlReadUint16()}};
		stay.bed = TileIndex{SlReadUint32()};
		stay.nights = SlReadByte();
		const uint8_t with_family = SlReadByte();
		if (with_family > 1) SlErrorCorrupt("Invalid peep stay host");
		stay.with_family = with_family != 0;
		if (index >= count || !Town::IsValidID(stay.town) || _peep_world.stays.contains(index)) SlErrorCorrupt("Invalid peep stay");
		Peep &peep = _peep_world.peeps[index];
		if (peep.state == PeepState::Free || peep.purpose != PeepPurpose::Tour) SlErrorCorrupt("Peep stay for a peep not on a trip");
		if (!OnMapOrInvalid(stay.bed) || (stay.bed != INVALID_TILE && stay.nights == 0)) SlErrorCorrupt("Invalid peep stay bed");
		_peep_world.stays[index] = stay;
	}
	for (uint32_t i = 0; i < interests; i++) {
		const TownID home{SlReadUint16()};
		const TownID place{SlReadUint16()};
		const uint32_t interest = SlReadUint32();
		if (!Town::IsValidID(home) || !Town::IsValidID(place) || home == place || interest == 0 || _peep_world.interest.contains({home, place})) SlErrorCorrupt("Invalid peep interest");
		_peep_world.interest[{home, place}] = interest;
	}
	for (uint32_t i = 0; i < demands; i++) {
		const TownID town{SlReadUint16()};
		const uint32_t demand = SlReadUint32();
		if (!Town::IsValidID(town) || demand == 0 || _peep_world.hotel_demand.contains(town)) SlErrorCorrupt("Invalid peep hotel demand");
		_peep_world.hotel_demand[town] = demand;
	}
	return tour_bytes;
}

static void SaveTownVisitors(const btree::btree_map<TownID, TownVisitors> &visitors)
{
	for (const auto &[town, counts] : visitors) {
		SlWriteUint16(town.base());
		SlWriteUint32(counts.visitors);
		SlWriteUint32(counts.staying);
	}
}

static void LoadTownVisitors(btree::btree_map<TownID, TownVisitors> &visitors, uint32_t count)
{
	for (uint32_t i = 0; i < count; i++) {
		const TownID town{SlReadUint16()};
		TownVisitors counts;
		counts.visitors = SlReadUint32();
		counts.staying = SlReadUint32();
		if (!Town::IsValidID(town) || counts.staying > counts.visitors || visitors.contains(town)) SlErrorCorrupt("Invalid peep visitor count");
		visitors[town] = counts;
	}
}

static void SavePeepMood()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.moods.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.misses.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.visitors.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.visitors_next.size()));
	for (const auto &[town, mood] : _peep_world.moods) {
		SlWriteUint16(town.base());
		for (uint kind = 0; kind < PEEP_RIDE_KINDS; kind++) {
			SlWriteUint32(mood.wanted[kind]);
			SlWriteUint32(mood.met[kind]);
		}
		SlWriteUint32(mood.shop_rides);
		SlWriteUint32(mood.food_trips);
		SlWriteUint32(mood.goods_meal_rides);
		SlWriteUint32(mood.clinic_rides);
	}
	for (const auto &[key, amount] : _peep_world.misses) {
		const auto &[town, kind, miss, subject, from, to] = key;
		SlWriteUint16(town.base());
		SlWriteByte(to_underlying(kind));
		SlWriteByte(to_underlying(miss));
		SlWriteUint16(subject.base());
		SlWriteUint32(from.raw);
		SlWriteUint32(to.raw);
		SlWriteUint32(amount);
	}
	SaveTownVisitors(_peep_world.visitors);
	SaveTownVisitors(_peep_world.visitors_next);
}

static void SaveStrandingDebts()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.stranding_debts.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.strandings.size()));
	for (const auto &[key, debt] : _peep_world.stranding_debts) {
		SlWriteUint16(key.first.base());
		SlWriteByte(key.second.base());
		SlWriteUint32(static_cast<uint32_t>(debt));
	}
	for (const auto &[index, stranding] : _peep_world.strandings) {
		SlWriteUint32(index);
		SlWriteByte(stranding.company.base());
		SlWriteUint32(static_cast<uint32_t>(stranding.taken));
	}
}

/** Load the stranding debts and the strandings of peeps on their way back, from the @p bytes left in the chunk, which holds @p peeps peeps, and return how many they took. */
static uint64_t LoadStrandingDebts(uint64_t bytes, uint32_t peeps)
{
	const uint32_t count = SlReadUint32();
	const uint32_t strandings = SlReadUint32();
	const uint64_t debt_bytes = DEBT_HEADER_BYTES + static_cast<uint64_t>(count) * DEBT_BYTES + static_cast<uint64_t>(strandings) * STRANDING_BYTES;
	if (bytes < debt_bytes) SlErrorCorrupt("PEEP stranding debt length mismatch");
	for (uint32_t i = 0; i < count; i++) {
		const TownID town{SlReadUint16()};
		const CompanyID company{SlReadByte()};
		const int32_t debt = static_cast<int32_t>(SlReadUint32());
		/* Companies load before this chunk, and a debt never outgrows the rating range. */
		if (!Town::IsValidID(town) || !Company::IsValidID(company) || debt == 0 || std::abs(debt) > (RATING_INITIAL - RATING_MINIMUM) * 256 ||
				_peep_world.stranding_debts.contains({town, company})) {
			SlErrorCorrupt("Invalid peep stranding debt");
		}
		_peep_world.stranding_debts[{town, company}] = debt;
	}
	for (uint32_t i = 0; i < strandings; i++) {
		const uint32_t index = SlReadUint32();
		const CompanyID company{SlReadByte()};
		const int32_t taken = static_cast<int32_t>(SlReadUint32());
		if (index >= peeps || _peep_world.peeps[index].state == PeepState::Free || _peep_world.peeps[index].stranded_days == 0 || !Company::IsValidID(company) || taken < 0 ||
				_peep_world.strandings.contains(index)) {
			SlErrorCorrupt("Invalid peep stranding");
		}
		_peep_world.strandings[index] = PeepStranding{company, taken};
	}
	return debt_bytes;
}

static size_t PeepStockCount()
{
	size_t stocks = 0;
	for (const auto &[industry, crew] : _peep_world.crews) stocks += crew.stocks.size();
	return stocks;
}

static size_t PeepOutputCarryCount()
{
	size_t carries = 0;
	for (const auto &[industry, crew] : _peep_world.crews) carries += crew.output_carry.size();
	return carries;
}

static void SavePeepCrews()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.crews.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.group_industries.size()));
	SlWriteUint32(static_cast<uint32_t>(PeepStockCount()));
	SlWriteUint32(static_cast<uint32_t>(PeepOutputCarryCount()));
	for (const auto &[industry, crew] : _peep_world.crews) {
		SlWriteUint16(industry.base());
		SlWriteUint32(crew.tile.base());
		SlWriteUint16(crew.jobs);
		SlWriteUint16(crew.shifts);
		SlWriteUint16(crew.local_shifts);
		SlWriteUint16(crew.turnout);
		SlWriteUint16(crew.local_turnout);
		SlWriteUint16(crew.contractors);
		SlWriteByte(crew.short_days);
		SlWriteByte(crew.contractor_days);
		SlWriteUint16(crew.output);
		SlWriteByte(crew.island ? 1 : 0);
		SlWriteUint16(crew.firsts);
		SlWriteUint16(crew.local_firsts);
	}
	for (const auto &[group, tile] : _peep_world.group_industries) {
		SlWriteUint32(group);
		SlWriteUint32(tile.base());
	}
	for (const auto &[industry, crew] : _peep_world.crews) {
		for (size_t input = 0; input < crew.stocks.size(); input++) {
			const PeepStock &stock = crew.stocks[input];
			SlWriteUint16(industry.base());
			SlWriteByte(static_cast<uint8_t>(input));
			SlWriteByte(stock.closed ? 1 : 0);
			SlWriteUint32(stock.average);
			SlWriteUint32(stock.delivered);
			SlWriteUint32(stock.carry);
			for (const uint16_t age : stock.ages) SlWriteUint16(age);
		}
	}
	for (const auto &[industry, crew] : _peep_world.crews) {
		for (size_t output = 0; output < crew.output_carry.size(); output++) {
			SlWriteUint16(industry.base());
			SlWriteByte(static_cast<uint8_t>(output));
			SlWriteUint16(crew.output_carry[output]);
		}
	}
	SlWriteUint32(static_cast<uint32_t>(_peep_world.new_industries.size()));
	for (const IndustryID industry : _peep_world.new_industries) SlWriteUint16(industry.base());
}

/** Whether a loaded crew of @p industry may sit at @p tile: one of the industry's own tiles, or an oil rig station one of them turned into. */
static bool IsLoadableCrewTile(const Industry *industry, TileIndex tile)
{
	if (tile.base() >= Map::Size()) return false;
	if (IsTileType(tile, TileType::Station)) return IsOilRig(tile);
	return industry->TileBelongsToIndustry(tile);
}

/**
 * Load the industry crews, the industries job seekers search by reach group, the factories' stocks and their output left over and the industries waiting to
 * hire, from the @p bytes left in the chunk, and return how many they took.
 */
static uint64_t LoadPeepCrews(uint64_t bytes)
{
	const uint32_t count = SlReadUint32();
	const uint32_t group_industries = SlReadUint32();
	const uint32_t stocks = SlReadUint32();
	const uint32_t output_carries = SlReadUint32();
	const uint64_t crews_bytes = CREW_HEADER_BYTES + static_cast<uint64_t>(count) * CREW_BYTES + static_cast<uint64_t>(group_industries) * GROUP_JOB_RECORD_BYTES +
			static_cast<uint64_t>(stocks) * STOCK_BYTES + static_cast<uint64_t>(output_carries) * OUTPUT_CARRY_BYTES;
	if (bytes < crews_bytes) SlErrorCorrupt("PEEP crew length mismatch");
	for (uint32_t i = 0; i < count; i++) {
		const IndustryID industry{SlReadUint16()};
		PeepCrew crew;
		crew.tile = TileIndex{SlReadUint32()};
		crew.jobs = SlReadUint16();
		crew.shifts = SlReadUint16();
		crew.local_shifts = SlReadUint16();
		crew.turnout = SlReadUint16();
		crew.local_turnout = SlReadUint16();
		crew.contractors = SlReadUint16();
		crew.short_days = SlReadByte();
		crew.contractor_days = SlReadByte();
		crew.output = SlReadUint16();
		crew.island = SlReadByte() != 0;
		crew.firsts = SlReadUint16();
		crew.local_firsts = SlReadUint16();
		/* The map and industries load before this chunk. AfterLoadPeeps moves a crew whose tile became an oil rig station. */
		if (!Industry::IsValidID(industry) || !IsLoadableCrewTile(Industry::Get(industry), crew.tile) || crew.jobs == 0 ||
				crew.local_shifts > crew.shifts || crew.local_turnout > crew.turnout || crew.firsts > crew.shifts || crew.local_firsts > crew.firsts ||
				crew.local_firsts > crew.local_shifts || crew.output > PEEP_OUTPUT_ONE || _peep_world.crews.contains(industry)) {
			SlErrorCorrupt("Invalid peep industry crew");
		}
		_peep_world.crews[industry] = crew;
	}
	_peep_world.group_industries.clear();
	_peep_world.group_industries.reserve(group_industries);
	for (uint32_t i = 0; i < group_industries; i++) {
		const uint32_t group = SlReadUint32();
		const TileIndex tile{SlReadUint32()};
		if (group == NO_REACH_GROUP || tile.base() >= Map::Size()) SlErrorCorrupt("Invalid peep group industry");
		_peep_world.group_industries.emplace_back(group, tile);
	}
	for (uint32_t i = 0; i < stocks; i++) {
		const IndustryID industry{SlReadUint16()};
		const uint8_t input = SlReadByte();
		PeepStock stock;
		stock.closed = SlReadByte() != 0;
		stock.average = SlReadUint32();
		stock.delivered = SlReadUint32();
		stock.carry = SlReadUint32();
		for (uint16_t &age : stock.ages) age = SlReadUint16();
		auto crew = _peep_world.crews.find(industry);
		/* Stocks come in slot order per industry, so each slot loads once. */
		if (crew == _peep_world.crews.end() || input != crew->second.stocks.size() || input >= Industry::Get(industry)->Accepted().size()) SlErrorCorrupt("Invalid peep industry stock");
		crew->second.stocks.push_back(stock);
	}
	for (uint32_t i = 0; i < output_carries; i++) {
		const IndustryID industry{SlReadUint16()};
		const uint8_t output = SlReadByte();
		const uint16_t carry = SlReadUint16();
		auto crew = _peep_world.crews.find(industry);
		if (crew == _peep_world.crews.end() || output != crew->second.output_carry.size() || output >= Industry::Get(industry)->Produced().size()) SlErrorCorrupt("Invalid peep industry output carry");
		crew->second.output_carry.push_back(carry);
	}
	if (!std::ranges::is_sorted(_peep_world.group_industries)) SlErrorCorrupt("Peep group industries out of order");
	if (bytes < crews_bytes + NEW_INDUSTRY_HEADER_BYTES) SlErrorCorrupt("PEEP new industry length mismatch");
	const uint32_t new_industries = SlReadUint32();
	const uint64_t new_industries_bytes = NEW_INDUSTRY_HEADER_BYTES + static_cast<uint64_t>(new_industries) * NEW_INDUSTRY_BYTES;
	if (bytes < crews_bytes + new_industries_bytes) SlErrorCorrupt("PEEP new industry length mismatch");
	_peep_world.new_industries.clear();
	for (uint32_t i = 0; i < new_industries; i++) {
		const IndustryID industry{SlReadUint16()};
		/* Only industries with a crew that are not stores wait to hire, each once. */
		if (!_peep_world.crews.contains(industry) || IsPeepStoreType(Industry::Get(industry)->type) || std::ranges::find(_peep_world.new_industries, industry) != _peep_world.new_industries.end()) {
			SlErrorCorrupt("Invalid peep new industry");
		}
		_peep_world.new_industries.push_back(industry);
	}
	return crews_bytes + new_industries_bytes;
}

/**
 * Load the homes whose residents left from the @p bytes left in the chunk, and return how many they took. Houses load before this chunk, and each is a completed house.
 */
static uint64_t LoadEmptyHomes(uint64_t bytes)
{
	if (bytes < EMPTY_HOME_HEADER_BYTES) SlErrorCorrupt("PEEP empty home length mismatch");
	const uint32_t count = SlReadUint32();
	const uint64_t homes_bytes = EMPTY_HOME_HEADER_BYTES + static_cast<uint64_t>(count) * EMPTY_HOME_BYTES;
	if (bytes < homes_bytes) SlErrorCorrupt("PEEP empty home length mismatch");
	for (uint32_t i = 0; i < count; i++) {
		const TileIndex tile{SlReadUint32()};
		const uint8_t days = SlReadByte();
		const uint8_t power = SlReadByte();
		if (tile.base() >= Map::Size() || !IsTileType(tile, TileType::House) || !IsHouseCompleted(tile) || _peep_world.empty_homes.contains(tile) || power > 1) {
			SlErrorCorrupt("Invalid peep empty home");
		}
		_peep_world.empty_homes[tile] = PeepEmptyHome{days, power != 0};
	}
	return homes_bytes;
}

static void SaveCommuteMatrix(const CommuteMatrix &matrix);
static void LoadCommuteMatrix(CommuteMatrix &matrix, uint32_t count);

static void SavePeepStores()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.stores.size()));
	for (const auto &[tile, store] : _peep_world.stores) {
		SlWriteUint32(tile.base());
		for (const PeepShelf &shelf : store.shelves) {
			SlWriteUint32(shelf.stock);
			SlWriteUint32(shelf.use);
			SlWriteUint32(shelf.sales);
			SlWriteUint32(shelf.sold);
			for (const uint32_t age : shelf.ages) SlWriteUint32(age);
			SlWriteByte(shelf.closed ? 1 : 0);
			SlWriteByte(shelf.held ? 1 : 0);
		}
	}
}

/**
 * Load the groceries' stock, then the shop demand, from the @p bytes left in the chunk, and return how many they took.
 * AfterLoadPeeps drops a store on a tile that is no grocery's work tile under the loaded NewGRFs.
 */
static uint64_t LoadPeepStores(uint64_t bytes)
{
	if (bytes < STORE_HEADER_BYTES) SlErrorCorrupt("PEEP store length mismatch");
	const uint32_t count = SlReadUint32();
	const uint64_t stores_bytes = STORE_HEADER_BYTES + static_cast<uint64_t>(count) * STORE_BYTES;
	if (bytes < stores_bytes + SHOP_DEMAND_HEADER_BYTES) SlErrorCorrupt("PEEP store length mismatch");
	for (uint32_t i = 0; i < count; i++) {
		const TileIndex tile{SlReadUint32()};
		PeepStore store;
		bool valid = tile.base() < Map::Size() && !_peep_world.stores.contains(tile);
		for (PeepShelf &shelf : store.shelves) {
			shelf.stock = SlReadUint32();
			shelf.use = SlReadUint32();
			shelf.sales = SlReadUint32();
			shelf.sold = SlReadUint32();
			uint64_t aged = 0;
			for (uint32_t &age : shelf.ages) {
				age = SlReadUint32();
				aged += age;
			}
			const uint8_t closed = SlReadByte();
			const uint8_t was_held = SlReadByte();
			valid &= aged <= shelf.stock && closed <= 1 && was_held <= 1;
			shelf.closed = closed != 0;
			shelf.held = was_held != 0;
		}
		if (!valid) SlErrorCorrupt("Invalid peep store");
		_peep_world.stores[tile] = store;
	}
	const uint32_t demands = SlReadUint32();
	const uint64_t demand_bytes = stores_bytes + SHOP_DEMAND_HEADER_BYTES + static_cast<uint64_t>(demands) * COMMUTE_RECORD_BYTES;
	if (bytes < demand_bytes) SlErrorCorrupt("PEEP shop demand length mismatch");
	LoadCommuteMatrix(_peep_world.shop_demand, demands);
	return demand_bytes;
}

static size_t CountShelfShares()
{
	size_t shares = 0;
	for (const auto &[tile, store] : _peep_world.stores) {
		for (const PeepShelf &shelf : store.shelves) shares += std::ranges::count_if(shelf.company_stock, [](uint32_t part) { return part > 0; });
	}
	return shares;
}

static void SaveCompanyShares()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.company_moods.size()));
	SlWriteUint32(static_cast<uint32_t>(CountShelfShares()));
	for (const auto &[key, part] : _peep_world.company_moods) {
		SlWriteUint16(key.first.base());
		SlWriteByte(key.second.base());
		for (const uint32_t rides : part.rides) SlWriteUint32(rides);
		SlWriteUint32(part.food);
	}
	for (const auto &[tile, store] : _peep_world.stores) {
		for (uint food = 0; food < PEEP_FOODS; food++) {
			for (uint company = 0; company < MAX_COMPANIES; company++) {
				const uint32_t part = store.shelves[food].company_stock[company];
				if (part == 0) continue;
				SlWriteUint32(tile.base());
				SlWriteByte(food);
				SlWriteByte(company);
				SlWriteUint32(part);
			}
		}
	}
}

/**
 * Load each company's part of the town moods and of the food on the shelves from the @p bytes left in the chunk, and return how many they took. The stores
 * load first.
 */
static uint64_t LoadCompanyShares(uint64_t bytes)
{
	if (bytes < COMPANY_SHARES_HEADER_BYTES) SlErrorCorrupt("PEEP company share length mismatch");
	const uint32_t moods = SlReadUint32();
	const uint32_t shelves = SlReadUint32();
	const uint64_t shares_bytes = COMPANY_SHARES_HEADER_BYTES + static_cast<uint64_t>(moods) * COMPANY_MOOD_BYTES +
			static_cast<uint64_t>(shelves) * SHELF_SHARE_BYTES;
	if (bytes < shares_bytes) SlErrorCorrupt("PEEP company share length mismatch");
	for (uint32_t i = 0; i < moods; i++) {
		const TownID town{SlReadUint16()};
		const CompanyID company{SlReadByte()};
		CompanyMood part;
		for (uint32_t &rides : part.rides) rides = SlReadUint32();
		part.food = SlReadUint32();
		/* Companies and towns load before this chunk. */
		if (!Town::IsValidID(town) || !Company::IsValidID(company) || _peep_world.company_moods.contains({town, company})) SlErrorCorrupt("Invalid peep company mood");
		_peep_world.company_moods[{town, company}] = part;
	}
	for (uint32_t i = 0; i < shelves; i++) {
		const TileIndex tile{SlReadUint32()};
		const uint8_t food = SlReadByte();
		const uint8_t company = SlReadByte();
		const uint32_t part = SlReadUint32();
		auto store = _peep_world.stores.find(tile);
		if (store == _peep_world.stores.end() || food >= PEEP_FOODS || !Company::IsValidID(company) || part == 0) SlErrorCorrupt("Invalid peep shelf share");
		PeepShelf &shelf = store->second.shelves[food];
		uint32_t &share = shelf.company_stock[company];
		const uint64_t owned = std::accumulate(shelf.company_stock.begin(), shelf.company_stock.end(), uint64_t{0});
		if (share != 0 || owned + part > shelf.stock) SlErrorCorrupt("Invalid peep shelf share");
		share = part;
	}
	return shares_bytes;
}

static size_t CountPowerTowns()
{
	size_t towns = 0;
	for (const auto &[industry, station] : _peep_world.power_stations) towns += station.towns.size();
	return towns;
}

static void SavePeepPower()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.power_stations.size()));
	SlWriteUint32(static_cast<uint32_t>(CountPowerTowns()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.town_power.size()));
	for (const auto &[industry, station] : _peep_world.power_stations) {
		SlWriteUint16(industry.base());
		SlWriteUint32(station.credit);
		SlWriteUint16(static_cast<uint16_t>(station.towns.size()));
		for (const PeepPowerTown &town : station.towns) {
			SlWriteUint16(town.town.base());
			SlWriteUint32(town.burned);
			SlWriteUint32(town.wanted);
		}
	}
	for (const auto &[town, power] : _peep_world.town_power) {
		SlWriteUint16(town.base());
		SlWriteUint32(power.need);
		SlWriteUint32(power.closed);
		SlWriteUint32(power.growth_got);
	}
}

/**
 * Load the power pass's record from the @p bytes left in the chunk, and return how many it took. Each town's coal
 * comes from what the stations gave it. AfterLoadPeeps drops a station that is no power station under the loaded NewGRFs.
 */
static uint64_t LoadPeepPower(uint64_t bytes)
{
	if (bytes < POWER_HEADER_BYTES) SlErrorCorrupt("PEEP power length mismatch");
	const uint32_t stations = SlReadUint32();
	const uint32_t station_towns = SlReadUint32();
	const uint32_t towns = SlReadUint32();
	const uint64_t power_bytes = POWER_HEADER_BYTES + static_cast<uint64_t>(stations) * POWER_STATION_BYTES + static_cast<uint64_t>(station_towns) * POWER_GIVEN_BYTES +
			static_cast<uint64_t>(towns) * TOWN_POWER_BYTES;
	if (bytes < power_bytes) SlErrorCorrupt("PEEP power length mismatch");
	uint32_t towns_read = 0;
	for (uint32_t i = 0; i < stations; i++) {
		const IndustryID industry{SlReadUint16()};
		PeepPowerStation station;
		station.credit = SlReadUint32();
		const uint16_t count = SlReadUint16();
		/* A credit is under one unit of coal, which is at most a tonne. */
		if (!Industry::IsValidID(industry) || station.credit >= 1000 || count > station_towns - towns_read || _peep_world.power_stations.contains(industry)) {
			SlErrorCorrupt("Invalid peep power station");
		}
		towns_read += count;
		for (uint16_t j = 0; j < count; j++) {
			const TownID town{SlReadUint16()};
			const uint32_t burned = SlReadUint32();
			const uint32_t wanted = SlReadUint32();
			if (!Town::IsValidID(town) || (wanted == 0 && burned == 0)) SlErrorCorrupt("Invalid peep power station town");
			station.towns.push_back({town, burned, wanted});
		}
		_peep_world.power_stations.emplace(industry, std::move(station));
	}
	if (towns_read != station_towns) SlErrorCorrupt("Peep power station towns missing");
	for (uint32_t i = 0; i < towns; i++) {
		const TownID town{SlReadUint16()};
		const uint32_t need = SlReadUint32();
		const uint32_t closed = SlReadUint32();
		const uint32_t growth_got = SlReadUint32();
		if (!Town::IsValidID(town) || need == 0 || closed > need || !_peep_world.town_power.try_emplace(town, TownPower{need, closed, growth_got, closed}).second) {
			SlErrorCorrupt("Invalid peep town power");
		}
	}
	for (const auto &[industry, station] : _peep_world.power_stations) {
		for (const PeepPowerTown &town : station.towns) {
			auto power = _peep_world.town_power.find(town.town);
			if (power == _peep_world.town_power.end() || town.wanted > power->second.need || town.burned > power->second.need - power->second.got) {
				SlErrorCorrupt("Invalid peep town power");
			}
			power->second.got += town.burned;
		}
	}
	for (auto &[town, power] : _peep_world.town_power) {
		if (power.growth_got > power.got) SlErrorCorrupt("Invalid peep town power");
	}
	return power_bytes;
}

static void SaveGroceryParts()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.grocery_parts.size()));
	for (const auto &[key, part] : _peep_world.grocery_parts) {
		SlWriteUint16(key.first.base());
		SlWriteUint32(key.second.base());
		SlWriteUint32(part);
	}
}

/**
 * Load each town's part of each grocery's use from the @p bytes left in the chunk, and return how many it took.
 * AfterLoadPeeps drops a part of a grocery that is gone and sums the rest into the shelves.
 */
static uint64_t LoadGroceryParts(uint64_t bytes)
{
	if (bytes < GROCERY_PARTS_HEADER_BYTES) SlErrorCorrupt("PEEP grocery part length mismatch");
	const uint32_t count = SlReadUint32();
	const uint64_t parts_bytes = GROCERY_PARTS_HEADER_BYTES + static_cast<uint64_t>(count) * GROCERY_PART_BYTES;
	if (bytes < parts_bytes) SlErrorCorrupt("PEEP grocery part length mismatch");
	for (uint32_t i = 0; i < count; i++) {
		const TownID town{SlReadUint16()};
		const TileIndex tile{SlReadUint32()};
		const uint32_t part = SlReadUint32();
		if (!Town::IsValidID(town) || tile.base() >= Map::Size() || part == 0 || !_peep_world.grocery_parts.try_emplace({town, tile}, part).second) {
			SlErrorCorrupt("Invalid peep grocery part");
		}
	}
	return parts_bytes;
}

static size_t CountBuildingSites()
{
	size_t sites = 0;
	for (const auto &[town, list] : _peep_world.building_sites) sites += list.size();
	return sites;
}

/** Each site in its town's order, oldest first, then each town's site pace. */
static void SaveBuildingSites()
{
	SlWriteUint32(static_cast<uint32_t>(CountBuildingSites()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.site_paces.size()));
	for (const auto &[town, list] : _peep_world.building_sites) {
		for (const TileIndex tile : list) {
			SlWriteUint16(town.base());
			SlWriteUint32(tile.base());
		}
	}
	for (const auto &[town, pace] : _peep_world.site_paces) {
		SlWriteUint16(town.base());
		SlWriteUint32(pace.started);
		SlWriteUint32(pace.pace);
	}
}

/**
 * Load the building sites and site paces from the @p bytes left in the chunk, and return how many they took.
 * AfterLoadPeeps drops a site that is no unfinished house of its town.
 */
static uint64_t LoadBuildingSites(uint64_t bytes)
{
	if (bytes < SITES_HEADER_BYTES) SlErrorCorrupt("PEEP building site length mismatch");
	const uint32_t count = SlReadUint32();
	const uint32_t paces = SlReadUint32();
	const uint64_t sites_bytes = SITES_HEADER_BYTES + static_cast<uint64_t>(count) * SITE_BYTES + static_cast<uint64_t>(paces) * SITE_PACE_BYTES;
	if (bytes < sites_bytes) SlErrorCorrupt("PEEP building site length mismatch");
	for (uint32_t i = 0; i < count; i++) {
		const TownID town{SlReadUint16()};
		const TileIndex tile{SlReadUint32()};
		if (!Town::IsValidID(town) || tile.base() >= Map::Size()) SlErrorCorrupt("Invalid peep building site");
		_peep_world.building_sites[town].push_back(tile);
	}
	for (uint32_t i = 0; i < paces; i++) {
		const TownID town{SlReadUint16()};
		PeepSitePace pace;
		pace.started = SlReadUint32();
		pace.pace = SlReadUint32();
		if (!Town::IsValidID(town) || !_peep_world.site_paces.try_emplace(town, pace).second) SlErrorCorrupt("Invalid peep site pace");
	}
	return sites_bytes;
}

static void SaveContainers()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.containers.size()));
	for (const auto &[tile, container] : _peep_world.containers) {
		SlWriteUint32(tile.base());
		SlWriteUint16(container.occupants);
		SlWriteByte(container.days);
		SlWriteByte(container.company.base());
		SlWriteUint32(static_cast<uint32_t>(container.debt));
	}
}

/**
 * Load the container homes from the @p bytes left in the chunk, and return how many they took. Houses and companies load before this chunk.
 * AfterLoadPeeps drops one whose tile holds no container home now, and the debt of a company that is gone.
 */
static uint64_t LoadContainers(uint64_t bytes)
{
	_peep_world.containers.clear();
	if (bytes < CONTAINER_HEADER_BYTES) SlErrorCorrupt("PEEP container length mismatch");
	const uint32_t count = SlReadUint32();
	const uint64_t containers_bytes = CONTAINER_HEADER_BYTES + static_cast<uint64_t>(count) * CONTAINER_BYTES;
	if (bytes < containers_bytes) SlErrorCorrupt("PEEP container length mismatch");
	for (uint32_t i = 0; i < count; i++) {
		const TileIndex tile{SlReadUint32()};
		PeepContainer container;
		container.occupants = SlReadUint16();
		container.days = SlReadByte();
		container.company = CompanyID{SlReadByte()};
		container.debt = static_cast<int32_t>(SlReadUint32());
		if (tile.base() >= Map::Size() || container.occupants == 0 || std::abs(container.debt) > (RATING_INITIAL - RATING_MINIMUM) * 256 ||
				!_peep_world.containers.try_emplace(tile, container).second) {
			SlErrorCorrupt("Invalid peep container");
		}
	}
	return containers_bytes;
}

static void SaveCorridors()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.corridor_houses.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.corridor_orders.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.corridor_cleared.size()));
	for (const auto &[north, house] : _peep_world.corridor_houses) {
		SlWriteUint32(north.base());
		SlWriteByte(house.company.base());
		SlWriteByte(house.tiles);
		SlWriteUint16(house.residents);
		SlWriteUint16(house.days);
		SlWriteUint64(static_cast<uint64_t>(house.price));
	}
	for (const auto &[order, cleared] : _peep_world.corridor_orders) {
		SlWriteUint16(order.first.base());
		SlWriteByte(order.second.base());
		SlWriteUint16(cleared);
	}
	for (const auto &[tile, order] : _peep_world.corridor_cleared) {
		SlWriteUint32(tile.base());
		SlWriteUint16(order.first.base());
		SlWriteByte(order.second.base());
	}
}

/** Load the corridor orders from the @p bytes left in the chunk, and return how many they took. AfterLoadPeeps drops what no longer stands. */
static uint64_t LoadCorridors(uint64_t bytes)
{
	_peep_world.corridor_houses.clear();
	_peep_world.corridor_orders.clear();
	_peep_world.corridor_cleared.clear();
	if (bytes < CORRIDOR_HEADER_BYTES) SlErrorCorrupt("PEEP corridor length mismatch");
	const uint32_t houses = SlReadUint32();
	const uint32_t orders = SlReadUint32();
	const uint32_t cleared = SlReadUint32();
	const uint64_t corridor_bytes = CORRIDOR_HEADER_BYTES + static_cast<uint64_t>(houses) * CORRIDOR_HOUSE_BYTES +
			static_cast<uint64_t>(orders) * CORRIDOR_ORDER_BYTES + static_cast<uint64_t>(cleared) * CORRIDOR_CLEARED_BYTES;
	if (bytes < corridor_bytes) SlErrorCorrupt("PEEP corridor length mismatch");
	for (uint32_t i = 0; i < houses; i++) {
		const TileIndex north{SlReadUint32()};
		PeepCorridorHouse house;
		house.company = CompanyID{SlReadByte()};
		house.tiles = SlReadByte();
		house.residents = SlReadUint16();
		house.days = SlReadUint16();
		house.price = static_cast<Money>(SlReadUint64());
		if (north.base() >= Map::Size() || house.tiles == 0 || house.tiles > 0xF || house.price < 0 || !_peep_world.corridor_houses.try_emplace(north, house).second) {
			SlErrorCorrupt("Invalid peep corridor house");
		}
	}
	for (uint32_t i = 0; i < orders; i++) {
		const TownID town{SlReadUint16()};
		const CompanyID company{SlReadByte()};
		const uint16_t homes = SlReadUint16();
		if (!_peep_world.corridor_orders.try_emplace({town, company}, homes).second) SlErrorCorrupt("Invalid peep corridor order");
	}
	for (uint32_t i = 0; i < cleared; i++) {
		const TileIndex tile{SlReadUint32()};
		const TownID town{SlReadUint16()};
		const CompanyID company{SlReadByte()};
		if (tile.base() >= Map::Size() || !_peep_world.corridor_cleared.try_emplace(tile, town, company).second) SlErrorCorrupt("Invalid peep corridor tile");
	}
	return corridor_bytes;
}

static void SaveDepotJobs()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.depots.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.depot_bases.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.depot_refusals.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.hqs.size()));
	for (const auto &[id, counted] : _peep_world.depots) {
		SlWriteUint16(id.base());
		SlWriteUint16(counted.jobs);
		SlWriteUint16(counted.vehicles);
		SlWriteUint32(counted.credit);
	}
	for (const auto &[vehicle, depot] : _peep_world.depot_bases) {
		SlWriteUint32(vehicle.base());
		SlWriteUint16(depot.base());
	}
	for (const auto &[vehicle, refusal] : _peep_world.depot_refusals) {
		SlWriteUint32(vehicle.base());
		SlWriteUint32(static_cast<uint32_t>(refusal.date.base()));
		SlWriteByte(refusal.needed ? 1 : 0);
	}
	for (const auto &[company, hq] : _peep_world.hqs) {
		SlWriteByte(company.base());
		SlWriteUint32(hq.tile.base());
		SlWriteUint16(hq.jobs);
		SlWriteUint16(hq.vehicles);
	}
}

/**
 * Load the depot jobs, vehicle bases, refused visits and HQ jobs from the @p bytes left in the chunk, and return how many they took.
 * AfterLoadPeeps drops what no longer stands.
 */
static uint64_t LoadDepotJobs(uint64_t bytes)
{
	_peep_world.depots.clear();
	_peep_world.depot_bases.clear();
	_peep_world.depot_refusals.clear();
	_peep_world.hqs.clear();
	if (bytes < DEPOT_HEADER_BYTES) SlErrorCorrupt("PEEP depot length mismatch");
	const uint32_t depots = SlReadUint32();
	const uint32_t bases = SlReadUint32();
	const uint32_t refusals = SlReadUint32();
	const uint32_t hqs = SlReadUint32();
	const uint64_t depot_bytes = DEPOT_HEADER_BYTES + static_cast<uint64_t>(depots) * DEPOT_BYTES +
			static_cast<uint64_t>(bases) * DEPOT_BASE_BYTES + static_cast<uint64_t>(refusals) * DEPOT_REFUSAL_BYTES + static_cast<uint64_t>(hqs) * HQ_BYTES;
	if (bytes < depot_bytes) SlErrorCorrupt("PEEP depot length mismatch");
	for (uint32_t i = 0; i < depots; i++) {
		const DepotID id{SlReadUint16()};
		PeepDepot counted;
		counted.jobs = SlReadUint16();
		counted.vehicles = SlReadUint16();
		counted.credit = SlReadUint32();
		if (counted.credit >= DEPOT_CREDIT_FULL || !_peep_world.depots.try_emplace(id, counted).second) SlErrorCorrupt("Invalid peep depot");
	}
	for (uint32_t i = 0; i < bases; i++) {
		const VehicleID vehicle{SlReadUint32()};
		const DepotID depot{SlReadUint16()};
		if (!_peep_world.depot_bases.try_emplace(vehicle, depot).second) SlErrorCorrupt("Invalid peep depot base");
	}
	for (uint32_t i = 0; i < refusals; i++) {
		const VehicleID vehicle{SlReadUint32()};
		PeepDepotRefusal refusal;
		refusal.date = EconTime::Date{static_cast<int32_t>(SlReadUint32())};
		const uint8_t needed = SlReadByte();
		refusal.needed = needed != 0;
		if (needed > 1 || !_peep_world.depot_refusals.try_emplace(vehicle, refusal).second) SlErrorCorrupt("Invalid peep depot refusal");
	}
	for (uint32_t i = 0; i < hqs; i++) {
		const CompanyID company{SlReadByte()};
		PeepHq hq;
		hq.tile = TileIndex{SlReadUint32()};
		hq.jobs = SlReadUint16();
		hq.vehicles = SlReadUint16();
		if (hq.tile.base() >= Map::Size() || !_peep_world.hqs.try_emplace(company, hq).second) SlErrorCorrupt("Invalid peep HQ");
	}
	return depot_bytes;
}

static void SaveStationJobs()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.stations.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.aircraft_bases.size()));
	for (const auto &[id, counted] : _peep_world.stations) {
		SlWriteUint16(id.base());
		SlWriteUint32(counted.tile.base());
		for (const uint16_t figure : {counted.jobs, counted.mechanics, counted.posts, counted.heads, counted.platforms, counted.road_stops, counted.docks, counted.airport_posts,
				counted.stands, counted.aircraft}) {
			SlWriteUint16(figure);
		}
		SlWriteUint32(counted.credit);
	}
	for (const auto &[vehicle, station] : _peep_world.aircraft_bases) {
		SlWriteUint32(vehicle.base());
		SlWriteUint16(station.base());
	}
}

static void SaveCompanyMarks()
{
	SlWriteByte(_peep_world.company_marks.base());
	SlWriteUint32(static_cast<uint32_t>(_peep_world.company_hires.size()));
	for (const TileIndex tile : _peep_world.company_hires) SlWriteUint32(tile.base());
}

/** Load the company job marks and the sites waiting to hire from the @p bytes left in the chunk, and return how many they took. */
static uint64_t LoadCompanyMarks(uint64_t bytes)
{
	_peep_world.company_marks = {};
	_peep_world.company_hires.clear();
	if (bytes < COMPANY_MARKS_HEADER_BYTES) SlErrorCorrupt("PEEP company marks length mismatch");
	const uint8_t marks_raw = SlReadByte();
	const PeepCompanyMarks marks{marks_raw};
	if (marks.base() != marks_raw) SlErrorCorrupt("Invalid peep company marks");
	const uint32_t hires = SlReadUint32();
	const uint64_t marks_bytes = COMPANY_MARKS_HEADER_BYTES + static_cast<uint64_t>(hires) * COMPANY_HIRE_BYTES;
	if (bytes < marks_bytes) SlErrorCorrupt("PEEP company marks length mismatch");
	_peep_world.company_marks = marks;
	for (uint32_t i = 0; i < hires; i++) {
		const TileIndex tile{SlReadUint32()};
		if (tile.base() >= Map::Size()) SlErrorCorrupt("Invalid peep company hire");
		_peep_world.company_hires.push_back(tile);
	}
	return marks_bytes;
}

static void SaveIndustryOrders()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.takers_off.size()));
	for (const auto &[station, cargo, industry] : _peep_world.takers_off) {
		SlWriteUint16(station.base());
		SlWriteByte(cargo);
		SlWriteUint16(industry.base());
	}
}

/** Load the switched off takers from the @p bytes left in the chunk, and return how many they took. An older save's sales are skipped. */
static uint64_t LoadIndustryOrders(uint64_t bytes)
{
	_peep_world.takers_off.clear();
	const bool with_sales = !SlXvIsFeaturePresent(XSLFI_PEEPS, 3);
	const uint64_t header_bytes = ORDERS_HEADER_BYTES + (with_sales ? SOLD_COUNT_BYTES : 0);
	if (bytes < header_bytes) SlErrorCorrupt("PEEP industry orders length mismatch");
	const uint32_t sold_count = with_sales ? SlReadUint32() : 0;
	const uint32_t off_count = SlReadUint32();
	const uint64_t orders_bytes = header_bytes + static_cast<uint64_t>(sold_count) * SOLD_BYTES + static_cast<uint64_t>(off_count) * TAKER_OFF_BYTES;
	if (bytes < orders_bytes) SlErrorCorrupt("PEEP industry orders length mismatch");
	SlSkipBytes(static_cast<size_t>(sold_count) * SOLD_BYTES);
	for (uint32_t i = 0; i < off_count; i++) {
		const StationID station{SlReadUint16()};
		const CargoType cargo{SlReadByte()};
		const IndustryID industry{SlReadUint16()};
		if (cargo >= NUM_CARGO || !Station::IsValidID(station) || !Industry::IsValidID(industry)) SlErrorCorrupt("Invalid peep taker switch");
		_peep_world.takers_off.insert({station, cargo, industry});
	}
	return orders_bytes;
}

static void SaveHeldJobs()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.company_held.size()));
	for (const auto &[tile, held] : _peep_world.company_held) {
		SlWriteUint32(tile.base());
		for (const uint16_t jobs : held.day) SlWriteUint16(jobs);
		for (const uint16_t jobs : held.night) SlWriteUint16(jobs);
	}
}

/** Load the company sites' held jobs from the @p bytes left in the chunk, and return how many they took. AfterLoadPeeps holds a site missing from them at its count. */
static uint64_t LoadHeldJobs(uint64_t bytes)
{
	_peep_world.company_held.clear();
	if (bytes < HELD_JOBS_HEADER_BYTES) SlErrorCorrupt("PEEP held jobs length mismatch");
	const uint32_t sites = SlReadUint32();
	const uint64_t held_bytes = HELD_JOBS_HEADER_BYTES + static_cast<uint64_t>(sites) * HELD_JOBS_BYTES;
	if (bytes < held_bytes) SlErrorCorrupt("PEEP held jobs length mismatch");
	for (uint32_t i = 0; i < sites; i++) {
		const TileIndex tile{SlReadUint32()};
		PeepHeldJobs held;
		for (uint16_t &jobs : held.day) jobs = SlReadUint16();
		for (uint16_t &jobs : held.night) jobs = SlReadUint16();
		if (tile.base() >= Map::Size() || !_peep_world.company_held.try_emplace(tile, held).second) SlErrorCorrupt("Invalid peep held jobs");
	}
	return held_bytes;
}

/** Whether @p part holds any wait to save, since minutes waited can outlast the boarded count as both fade. */
static bool HasCompanyWaits(const CompanyMood &part)
{
	return part.boarded != 0 || part.boarded_weight != 0 || part.waited != 0;
}

static size_t CountCompanyWaits()
{
	return std::ranges::count_if(_peep_world.company_moods, [](const auto &entry) { return HasCompanyWaits(entry.second); });
}

static size_t CountWaitStamps()
{
	size_t stamps = 0;
	for (const auto &[key, queue] : _peep_world.stop_waits) stamps += queue.size();
	return stamps;
}

static void SaveWaits()
{
	SlWriteUint32(static_cast<uint32_t>(CountCompanyWaits()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.stop_waits.size()));
	SlWriteUint32(static_cast<uint32_t>(CountWaitStamps()));
	for (const auto &[key, part] : _peep_world.company_moods) {
		if (!HasCompanyWaits(part)) continue;
		SlWriteUint16(key.first.base());
		SlWriteByte(key.second.base());
		SlWriteUint32(part.boarded);
		SlWriteUint32(part.boarded_weight);
		SlWriteUint32(part.waited);
	}
	for (const auto &[key, queue] : _peep_world.stop_waits) {
		SlWriteUint16(key.first.base());
		SlWriteUint16(key.second.from.base());
		SlWriteUint16(key.second.to.base());
		SlWriteUint32(static_cast<uint32_t>(queue.size()));
		for (const PeepWaitStamp &stamp : queue) {
			SlWriteUint32(ClampTo<uint32_t>(_scaled_tick_counter - stamp.since));
			SlWriteUint32(stamp.count);
			SlWriteByte((stamp.measured ? 1 : 0) | (stamp.on_line ? 2 : 0));
		}
	}
}

/** Load the company waits and the stop queues from the @p bytes left in the chunk, after the company parts, and return how many they took. */
static uint64_t LoadWaits(uint64_t bytes)
{
	_peep_world.stop_waits.clear();
	if (bytes < WAITS_HEADER_BYTES) SlErrorCorrupt("PEEP waits length mismatch");
	const uint32_t parts = SlReadUint32();
	const uint32_t stops = SlReadUint32();
	const uint32_t stamps = SlReadUint32();
	const uint64_t waits_bytes = WAITS_HEADER_BYTES + static_cast<uint64_t>(parts) * COMPANY_WAIT_BYTES + static_cast<uint64_t>(stops) * STOP_WAIT_BYTES +
			static_cast<uint64_t>(stamps) * WAIT_STAMP_BYTES;
	if (bytes < waits_bytes) SlErrorCorrupt("PEEP waits length mismatch");
	for (uint32_t i = 0; i < parts; i++) {
		const TownID town{SlReadUint16()};
		const CompanyID company{SlReadByte()};
		const auto it = _peep_world.company_moods.find({town, company});
		if (it == _peep_world.company_moods.end()) SlErrorCorrupt("Invalid peep company wait");
		it->second.boarded = SlReadUint32();
		it->second.boarded_weight = SlReadUint32();
		it->second.waited = SlReadUint32();
	}
	uint32_t stamps_read = 0;
	for (uint32_t i = 0; i < stops; i++) {
		const StationID station{SlReadUint16()};
		const PeepTrip trip{StationID{SlReadUint16()}, StationID{SlReadUint16()}};
		const uint32_t count = SlReadUint32();
		if (!trip.IsValid() || count == 0 || count > stamps - stamps_read) SlErrorCorrupt("Invalid peep stop wait");
		stamps_read += count;
		std::deque<PeepWaitStamp> &queue = _peep_world.stop_waits[{station, trip}];
		if (!queue.empty()) SlErrorCorrupt("Invalid peep stop wait");
		for (uint32_t j = 0; j < count; j++) {
			const uint32_t age = SlReadUint32();
			const uint32_t peeps = SlReadUint32();
			const uint8_t given_back = SlReadByte();
			if (age > _scaled_tick_counter || peeps == 0 || given_back > 3) SlErrorCorrupt("Invalid peep wait stamp");
			queue.push_back({_scaled_tick_counter - age, peeps, (given_back & 1) != 0, (given_back & 2) != 0});
		}
	}
	if (stamps_read != stamps) SlErrorCorrupt("PEEP waits length mismatch");
	return waits_bytes;
}

/** Products whose linked rate a rate pass set. */
static size_t LinkedCount()
{
	size_t count = 0;
	for (const auto &[industry, crew] : _peep_world.crews) {
		count += std::ranges::count_if(crew.linked, [](const PeepLinkRate &link) { return link.state != PeepLinkState::Unset; });
	}
	return count;
}

static void SaveLinkedRates()
{
	SlWriteUint32(static_cast<uint32_t>(LinkedCount()));
	for (const auto &[industry, crew] : _peep_world.crews) {
		for (size_t slot = 0; slot < crew.linked.size(); slot++) {
			const PeepLinkRate &link = crew.linked[slot];
			if (link.state == PeepLinkState::Unset) continue;
			SlWriteUint16(industry.base());
			SlWriteByte(static_cast<uint8_t>(slot));
			SlWriteByte(to_underlying(link.state));
			SlWriteByte(link.held_back ? 1 : 0);
			SlWriteUint64(link.rate);
			SlWriteUint64(link.asked);
			SlWriteUint16(link.buyers);
			SlWriteByte(to_underlying(link.buyer_kind));
		}
	}
}

/**
 * Load the products' linked rates from the @p bytes left in the chunk, and return how many they took. A crew's slots fit its industry after load. An older
 * save's products are asked nothing until the next pass.
 */
static uint64_t LoadLinkedRates(uint64_t bytes)
{
	if (bytes < LINKED_HEADER_BYTES) SlErrorCorrupt("PEEP linked rates length mismatch");
	const uint32_t count = SlReadUint32();
	const bool with_asked = SlXvIsFeaturePresent(XSLFI_PEEPS, 3);
	const uint64_t linked_bytes = LINKED_HEADER_BYTES + static_cast<uint64_t>(count) * (with_asked ? LINKED_BYTES : LINKED_BYTES_V2);
	if (bytes < linked_bytes) SlErrorCorrupt("PEEP linked rates length mismatch");
	for (uint32_t i = 0; i < count; i++) {
		const IndustryID industry{SlReadUint16()};
		const uint8_t slot = SlReadByte();
		const uint8_t state = SlReadByte();
		const uint8_t held_back = SlReadByte();
		const uint64_t rate = SlReadUint64();
		const uint64_t asked = with_asked ? SlReadUint64() : 0;
		const uint16_t buyers = with_asked ? SlReadUint16() : 0;
		const uint8_t kind = with_asked ? SlReadByte() : 0;
		auto crew = _peep_world.crews.find(industry);
		if (crew == _peep_world.crews.end() || slot >= INDUSTRY_NUM_OUTPUTS || state == 0 || state >= to_underlying(PeepLinkState::End) || held_back > 1 ||
				kind >= to_underlying(PeepBuyerKind::End)) {
			SlErrorCorrupt("Invalid peep linked rate");
		}
		std::vector<PeepLinkRate> &linked = crew->second.linked;
		if (linked.size() <= slot) linked.resize(slot + 1);
		linked[slot] = PeepLinkRate{rate, static_cast<PeepLinkState>(state), held_back != 0, asked, buyers, static_cast<PeepBuyerKind>(kind)};
	}
	return linked_bytes;
}

static void SaveDuties(const std::vector<PeepDuty> &duties)
{
	for (const PeepDuty &duty : duties) {
		SlWriteUint16(duty.start);
		SlWriteUint16(duty.minutes);
		SlWriteUint32(duty.place.base());
		SlWriteUint32(duty.vehicle.base());
	}
}

static void LoadDuties(std::vector<PeepDuty> &duties, uint16_t count)
{
	for (uint16_t d = 0; d < count; d++) {
		PeepDuty &duty = duties.emplace_back();
		duty.start = SlReadUint16();
		duty.minutes = SlReadUint16();
		duty.place = TileIndex{SlReadUint32()};
		duty.vehicle = VehicleID{SlReadUint32()};
		if (duty.start >= PEEP_DAY_MINUTES || duty.minutes > PEEP_DAY_MINUTES || !OnMapOrInvalid(duty.place)) SlErrorCorrupt("Invalid peep roster duty");
	}
}

static void SaveRosters()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.rosters.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.station_hours.size()));
	for (const auto &[key, roster] : _peep_world.rosters) {
		SlWriteUint32(key.tile.base());
		SlWriteByte(to_underlying(key.staff));
		SlWriteUint16(roster.open);
		SlWriteUint16(roster.team);
		SlWriteUint16(static_cast<uint16_t>(roster.duties.size()));
		SlWriteUint32(static_cast<uint32_t>(roster.seats.size()));
		SlWriteUint64(static_cast<uint64_t>(roster.live_from));
		SlWriteUint16(static_cast<uint16_t>(roster.kept.size()));
		SlWriteUint32(roster.phase);
		SaveDuties(roster.duties);
		for (const PeepSeat &seat : roster.seats) {
			SlWriteUint32(seat.peep);
			SlWriteUint64(seat.duty_start);
			SlWriteUint64(seat.duty_end);
			SlWriteUint32(seat.duty_place.base());
			SlWriteUint32(seat.duty_vehicle.base());
			SlWriteUint64(seat.came_start);
			SlWriteByte(seat.bad_shifts);
		}
		for (const PeepRota &rota : roster.kept) {
			SlWriteUint64(static_cast<uint64_t>(rota.from));
			SlWriteUint16(rota.open);
			SlWriteUint32(rota.slots);
			SlWriteUint32(rota.phase);
			SlWriteUint16(static_cast<uint16_t>(rota.duties.size()));
			SaveDuties(rota.duties);
		}
	}
	for (const auto &[station, hours] : _peep_world.station_hours) {
		SlWriteUint16(station.base());
		SlWriteUint16(hours.open);
		SlWriteUint16(hours.minutes);
	}
}

/** Load the company sites' rosters and the stations' hours from the @p bytes left in the chunk, and return how many they took. AfterLoadPeeps checks them against the workers. */
static uint64_t LoadRosters(uint64_t bytes)
{
	_peep_world.rosters.clear();
	_peep_world.station_hours.clear();
	if (bytes < ROSTERS_HEADER_BYTES) SlErrorCorrupt("PEEP rosters length mismatch");
	const bool counts_bad_shifts = SlXvIsFeaturePresent(XSLFI_PEEPS, 9);
	const size_t seat_bytes = counts_bad_shifts ? ROSTER_SEAT_BYTES : ROSTER_SEAT_BYTES_V8;
	const uint32_t rosters = SlReadUint32();
	const uint32_t stations = SlReadUint32();
	uint64_t taken = ROSTERS_HEADER_BYTES + static_cast<uint64_t>(stations) * STATION_HOURS_BYTES;
	for (uint32_t i = 0; i < rosters; i++) {
		taken += ROSTER_BYTES;
		if (bytes < taken) SlErrorCorrupt("PEEP rosters length mismatch");
		const TileIndex tile{SlReadUint32()};
		const uint8_t staff = SlReadByte();
		if (staff >= to_underlying(PeepStaff::End)) SlErrorCorrupt("Invalid peep roster staff");
		const PeepRosterKey key{tile, static_cast<PeepStaff>(staff)};
		PeepRoster roster;
		roster.open = SlReadUint16();
		roster.team = SlReadUint16();
		const uint16_t duties = SlReadUint16();
		const uint32_t seats = SlReadUint32();
		roster.live_from = static_cast<int64_t>(SlReadUint64());
		const uint16_t kept = SlReadUint16();
		roster.phase = SlReadUint32();
		taken += static_cast<uint64_t>(duties) * ROSTER_DUTY_BYTES + static_cast<uint64_t>(seats) * seat_bytes;
		if (bytes < taken) SlErrorCorrupt("PEEP rosters length mismatch");
		LoadDuties(roster.duties, duties);
		for (uint32_t n = 0; n < seats; n++) {
			PeepSeat &seat = roster.seats.emplace_back();
			seat.peep = SlReadUint32();
			seat.duty_start = SlReadUint64();
			seat.duty_end = SlReadUint64();
			seat.duty_place = TileIndex{SlReadUint32()};
			seat.duty_vehicle = VehicleID{SlReadUint32()};
			seat.came_start = SlReadUint64();
			if (counts_bad_shifts) seat.bad_shifts = SlReadByte();
			if (!OnMapOrInvalid(seat.duty_place) || seat.duty_end < seat.duty_start) SlErrorCorrupt("Invalid peep roster seat");
		}
		for (uint16_t k = 0; k < kept; k++) {
			taken += KEPT_ROTA_BYTES;
			if (bytes < taken) SlErrorCorrupt("PEEP rosters length mismatch");
			PeepRota &rota = roster.kept.emplace_back();
			rota.from = static_cast<int64_t>(SlReadUint64());
			rota.open = SlReadUint16();
			rota.slots = SlReadUint32();
			rota.phase = SlReadUint32();
			const uint16_t rota_duties = SlReadUint16();
			taken += static_cast<uint64_t>(rota_duties) * ROSTER_DUTY_BYTES;
			if (bytes < taken) SlErrorCorrupt("PEEP rosters length mismatch");
			LoadDuties(rota.duties, rota_duties);
			const bool ordered = k == 0 || roster.kept[k - 1].from < rota.from;
			if (rota.open >= PEEP_DAY_MINUTES || rota.slots < rota.duties.size() || rota.phase >= std::max<uint32_t>(rota.slots, 1) || !ordered) SlErrorCorrupt("Invalid peep roster rota");
		}
		const bool kept_before = roster.kept.empty() || roster.kept.back().from < roster.live_from;
		const bool valid = tile.base() < Map::Size() && roster.open < PEEP_DAY_MINUTES && roster.phase < std::max<size_t>(roster.seats.size(), 1) && kept_before;
		if (!valid || !_peep_world.rosters.try_emplace(key, std::move(roster)).second) SlErrorCorrupt("Invalid peep roster");
	}
	if (bytes < taken) SlErrorCorrupt("PEEP rosters length mismatch");
	for (uint32_t i = 0; i < stations; i++) {
		const StationID station{SlReadUint16()};
		PeepHours hours;
		hours.open = SlReadUint16();
		hours.minutes = SlReadUint16();
		const bool valid = hours.open < PEEP_DAY_MINUTES && hours.minutes > 0 && hours.minutes <= PEEP_DAY_MINUTES;
		if (!valid || !_peep_world.station_hours.try_emplace(station, hours).second) SlErrorCorrupt("Invalid peep station hours");
	}
	return taken;
}

static constexpr uint64_t COUNCILS_HEADER_BYTES = 5 * 4;
static constexpr uint64_t COUNCIL_ITEM_BYTES = 1 + 2 + 2 + 2 + 1 + 1 + 4 + 2 + 2 + 1 + 1 + 4 + 4 + 8 + 4;
static constexpr uint64_t COUNCIL_RIDER_BYTES = 1 + 4;
static constexpr uint64_t COUNCIL_EARNED_BYTES = 1 + 8;
static constexpr uint64_t COUNCIL_COUNT_BYTES = 2 + 1 + 4;
static constexpr uint64_t COUNCIL_WAIT_BYTES = 2 + 1 + 4 + 4;
static constexpr uint64_t COUNCIL_BOARDING_BYTES = 2 + 1 + 4;
static constexpr uint64_t COUNCIL_TOWN_EARNED_BYTES = 2 + 1 + 8;
static constexpr uint64_t COUNCIL_REST_BYTES = 2 + 1 + 2 + 1;
static constexpr uint64_t COUNCIL_TENDER_BYTES = 4 + 4 + 1 + 8 + 1 + 1 + 1 + 1;
static constexpr uint64_t COUNCIL_BID_BYTES = 1 + 8 + 4;
static constexpr uint64_t COUNCIL_LOBBY_BYTES = 2 + 1;
/** A sponsorship, then its district fields (station, centre, homes money, clock and homes) and its co-funded industry. */
static constexpr uint64_t COUNCIL_SPONSOR_BYTES = 2 + 1 + 1 + 4 + 2 + 2 + 1 + 2 + 4 + 8 + 1 + 1 + 2;
static constexpr uint64_t COUNCIL_INDUSTRY_REST_BYTES = 2 + 1;
static constexpr uint64_t COUNCIL_IDLE_BYTES = 1;
static constexpr uint64_t COUNCIL_EVENTS_BYTES = 2 + 1 + 4 + 4;
static constexpr uint64_t COUNCIL_CROSSING_BYTES = 4 + 2 + 1 + 4 + 8;
static constexpr uint64_t COUNCIL_BUS_DAYS_BYTES = 2 + 1 + 4 + 4;
static constexpr uint64_t COUNCIL_BUS_SEEN_BYTES = 2 + 4 + 1;
static constexpr uint64_t COUNCIL_CENTRE_DAYS_BYTES = 2 + 2;
/** A counted crossing's bar age when it is not barred. */
static constexpr uint64_t COUNCIL_CROSSING_OPEN = UINT64_MAX;

static void SaveCouncilCounts(const btree::btree_map<std::pair<TownID, CompanyID>, uint32_t> &counts)
{
	for (const auto &[key, count] : counts) {
		SlWriteUint16(key.first.base());
		SlWriteByte(key.second.base());
		SlWriteUint32(count);
	}
}

static void SaveCouncils()
{
	const PeepCouncils &councils = _peep_world.councils;
	SlWriteUint32(static_cast<uint32_t>(councils.items.size()));
	SlWriteUint32(static_cast<uint32_t>(councils.trucks.size()));
	SlWriteUint32(static_cast<uint32_t>(councils.freight.size()));
	SlWriteUint32(static_cast<uint32_t>(councils.waits.size()));
	SlWriteUint32(static_cast<uint32_t>(councils.boardings.size()));
	for (const CouncilItem &item : councils.items) {
		SlWriteByte(to_underlying(item.kind));
		SlWriteUint16(item.town.base());
		SlWriteUint16(item.named.base());
		SlWriteUint16(item.industry.base());
		SlWriteByte(static_cast<uint8_t>(item.cell_x));
		SlWriteByte(static_cast<uint8_t>(item.cell_y));
		SlWriteUint32(item.wanted);
		SlWriteUint16(item.age);
		SlWriteUint16(item.met_age);
		SlWriteByte(item.unmet);
		SlWriteByte((item.met ? 1 : 0) | (item.met_news ? 2 : 0) | (item.cofunded ? 4 : 0));
		SlWriteUint32(item.figure);
		SlWriteUint32(item.figure_of);
		SlWriteUint64(static_cast<uint64_t>(item.paid));
		SlWriteUint32(static_cast<uint32_t>(item.riders.size()));
		for (const auto &[company, riders] : item.riders) {
			SlWriteByte(company.base());
			SlWriteUint32(riders);
		}
		SlWriteUint32(static_cast<uint32_t>(item.earned.size()));
		for (const auto &[company, earned] : item.earned) {
			SlWriteByte(company.base());
			SlWriteUint64(static_cast<uint64_t>(earned));
		}
		SlWriteUint32(static_cast<uint32_t>(item.bids.size()));
		for (const CouncilBid &bid : item.bids) {
			SlWriteByte(bid.company.base());
			SlWriteUint64(static_cast<uint64_t>(bid.sum));
			SlWriteUint32(static_cast<uint32_t>(bid.date.base()));
		}
		SlWriteUint32(static_cast<uint32_t>(item.tender_close.base()));
		SlWriteByte(item.holder.base());
		SlWriteUint64(static_cast<uint64_t>(item.held_sum));
		SlWriteByte(item.held_months);
		SlWriteByte(item.short_months);
		SlWriteByte(item.former.base());
		SlWriteByte(item.bonus_months);
		SlWriteByte(item.idle_months);
	}
	SaveCouncilCounts(councils.trucks);
	SaveCouncilCounts(councils.freight);
	for (const auto &[key, wait] : councils.waits) {
		SlWriteUint16(key.first.base());
		SlWriteByte(key.second.base());
		SlWriteUint32(wait.boarded);
		SlWriteUint32(wait.minutes);
	}
	for (const auto &[key, count] : councils.boardings) {
		SlWriteUint16(key.first.base());
		SlWriteByte(key.second.base());
		SlWriteUint32(count);
	}
	SlWriteUint32(static_cast<uint32_t>(councils.earned.size()));
	for (const auto &[key, earned] : councils.earned) {
		SlWriteUint16(key.first.base());
		SlWriteByte(key.second.base());
		SlWriteUint64(static_cast<uint64_t>(earned));
	}
	SlWriteUint32(static_cast<uint32_t>(councils.rests.size()));
	for (const auto &[want, reviews] : councils.rests) {
		SlWriteUint16(std::get<0>(want).base());
		SlWriteByte(to_underlying(std::get<1>(want)));
		SlWriteUint16(std::get<2>(want));
		SlWriteByte(reviews);
	}
	SlWriteUint32(static_cast<uint32_t>(councils.lobby_rests.size()));
	for (const auto &[town, reviews] : councils.lobby_rests) {
		SlWriteUint16(town.base());
		SlWriteByte(reviews);
	}
	SlWriteUint32(static_cast<uint32_t>(councils.sponsors.size()));
	for (const CouncilSponsorship &sponsorship : councils.sponsors) {
		SlWriteUint16(sponsorship.town.base());
		SlWriteByte(sponsorship.company.base());
		SlWriteByte(to_underlying(sponsorship.site));
		SlWriteUint32(sponsorship.area.tile.base());
		SlWriteUint16(sponsorship.area.w);
		SlWriteUint16(sponsorship.area.h);
		SlWriteByte(sponsorship.months);
		SlWriteUint16(sponsorship.station.base());
		SlWriteUint32(sponsorship.centre.base());
		SlWriteUint64(static_cast<uint64_t>(sponsorship.refund_base));
		SlWriteByte(sponsorship.reviews);
		SlWriteByte(sponsorship.homes);
		SlWriteUint16(sponsorship.industry.base());
	}
	SlWriteUint32(static_cast<uint32_t>(councils.events.size()));
	for (const auto &[key, events] : councils.events) {
		SlWriteUint16(key.first.base());
		SlWriteByte(key.second.base());
		SlWriteUint32(events.night);
		SlWriteUint32(events.day);
	}
	SlWriteUint32(static_cast<uint32_t>(councils.passes.size()));
	SaveCouncilCounts(councils.passes);
	SlWriteUint32(static_cast<uint32_t>(councils.stops.size()));
	SaveCouncilCounts(councils.stops);
	SlWriteUint32(static_cast<uint32_t>(councils.crossings.size()));
	for (const auto &[tile, crossing] : councils.crossings) {
		SlWriteUint32(tile.base());
		SlWriteUint16(crossing.town.base());
		SlWriteByte(crossing.owner.base());
		SlWriteUint32(crossing.barred);
		/* The bar's age, since the tick counter a load starts from is the save's own. */
		SlWriteUint64(crossing.barred_from == COUNCIL_NOT_BARRED ? COUNCIL_CROSSING_OPEN : _scaled_tick_counter - crossing.barred_from);
	}
	SlWriteUint32(static_cast<uint32_t>(councils.bus_days.size()));
	for (const auto &[key, days] : councils.bus_days) {
		SlWriteUint16(key.first.base());
		SlWriteByte(key.second.base());
		SlWriteUint32(days.diesel);
		SlWriteUint32(days.clean);
	}
	SlWriteUint32(static_cast<uint32_t>(councils.buses_seen.size()));
	for (const auto &[seen, clean] : councils.buses_seen) {
		SlWriteUint16(seen.first.base());
		SlWriteUint32(seen.second.base());
		SlWriteByte(clean ? 1 : 0);
	}
	SlWriteUint32(static_cast<uint32_t>(councils.centre_days.size()));
	for (const auto &[town, days] : councils.centre_days) {
		SlWriteUint16(town.base());
		SlWriteUint16(days);
	}
	SlWriteUint32(static_cast<uint32_t>(councils.industry_rests.size()));
	for (const auto &[town, reviews] : councils.industry_rests) {
		SlWriteUint16(town.base());
		SlWriteByte(reviews);
	}
}

/** Whether @p company exists, or is none where @p may_be_none, since a gone company's bids, hold and bonus are dropped. */
static bool IsCouncilCompany(CompanyID company, bool may_be_none)
{
	return Company::IsValidID(company) || (may_be_none && company == CompanyID::Invalid());
}

/** Load the tender, hold and bonus year of @p item, counting their bytes into @p councils_bytes against the @p bytes left. */
static void LoadCouncilTender(CouncilItem &item, uint64_t bytes, uint64_t &councils_bytes)
{
	councils_bytes += 4;
	if (bytes < councils_bytes) SlErrorCorrupt("Invalid peep council item");
	const uint32_t bids = SlReadUint32();
	councils_bytes += static_cast<uint64_t>(bids) * COUNCIL_BID_BYTES + COUNCIL_TENDER_BYTES - 4;
	if (bytes < councils_bytes) SlErrorCorrupt("Invalid peep council item");
	for (uint32_t j = 0; j < bids; j++) {
		CouncilBid bid;
		bid.company = CompanyID{SlReadByte()};
		bid.sum = static_cast<int64_t>(SlReadUint64());
		bid.date = EconTime::Date{static_cast<int32_t>(SlReadUint32())};
		if (!IsCouncilCompany(bid.company, false) || bid.sum <= 0) SlErrorCorrupt("Invalid peep council bid");
		item.bids.push_back(bid);
	}
	item.tender_close = EconTime::Date{static_cast<int32_t>(SlReadUint32())};
	item.holder = CompanyID{SlReadByte()};
	item.held_sum = static_cast<int64_t>(SlReadUint64());
	item.held_months = SlReadByte();
	item.short_months = SlReadByte();
	item.former = CompanyID{SlReadByte()};
	item.bonus_months = SlReadByte();
	const bool held = item.holder != CompanyID::Invalid();
	const bool tender_ok = !IsCouncilRule(item.kind) || (bids == 0 && !held && item.bonus_months == 0);
	const bool hold_ok = held ? (bids == 0 && item.held_months > 0 && item.held_months <= COUNCIL_HOLD_MONTHS) : item.held_months == 0;
	const bool months_ok = item.short_months < COUNCIL_SHORT_MONTHS && item.bonus_months <= COUNCIL_BONUS_MONTHS;
	const bool bonus_ok = item.bonus_months == 0 ? item.former == CompanyID::Invalid() : (bids == 0 && !held);
	const bool companies_ok = IsCouncilCompany(item.holder, true) && IsCouncilCompany(item.former, true);
	if (!tender_ok || !hold_ok || !months_ok || !bonus_ok || !companies_ok) SlErrorCorrupt("Invalid peep council tender");
}

/** A loaded record's industry must stand and be no earlier record's, or its close would refund twice. Its town is not
 * checked, since `Industry::town` is still an unfixed index until every chunk has loaded. */
static bool IsLoadedCouncilIndustryOk(const PeepCouncils &councils, const CouncilSponsorship &sponsorship)
{
	if (!Industry::IsValidID(sponsorship.industry)) return false;
	return std::ranges::none_of(councils.sponsors, [&sponsorship](const CouncilSponsorship &other) { return other.industry == sponsorship.industry; });
}

/** Load the sites companies paid for, counting their bytes into @p councils_bytes against the @p bytes left. */
static void LoadCouncilSponsors(PeepCouncils &councils, uint64_t bytes, uint64_t &councils_bytes)
{
	councils_bytes += 4;
	if (bytes < councils_bytes) SlErrorCorrupt("PEEP councils length mismatch");
	const uint32_t count = SlReadUint32();
	councils_bytes += static_cast<uint64_t>(count) * COUNCIL_SPONSOR_BYTES;
	if (bytes < councils_bytes) SlErrorCorrupt("PEEP councils length mismatch");
	for (uint32_t i = 0; i < count; i++) {
		CouncilSponsorship sponsorship;
		sponsorship.town = TownID{SlReadUint16()};
		sponsorship.company = CompanyID{SlReadByte()};
		sponsorship.site = static_cast<CouncilSite>(SlReadByte());
		const TileIndex tile{SlReadUint32()};
		const uint16_t w = SlReadUint16();
		const uint16_t h = SlReadUint16();
		sponsorship.months = SlReadByte();
		sponsorship.station = StationID{SlReadUint16()};
		sponsorship.centre = TileIndex{SlReadUint32()};
		sponsorship.refund_base = static_cast<int64_t>(SlReadUint64());
		sponsorship.reviews = SlReadByte();
		sponsorship.homes = SlReadByte();
		sponsorship.industry = IndustryID{SlReadUint16()};
		const bool is_district = sponsorship.site == CouncilSite::District;
		const bool district_ok = !is_district || (sponsorship.centre < Map::Size() && sponsorship.refund_base >= 0 && sponsorship.reviews <= COUNCIL_DISTRICT_REVIEWS &&
				sponsorship.homes <= COUNCIL_DISTRICT_HOMES);
		const bool is_industry = sponsorship.site == CouncilSite::Industry;
		const bool industry_standing = sponsorship.industry != IndustryID::Invalid();
		const bool industry_ok = is_industry ? sponsorship.refund_base >= 0 && (!industry_standing || IsLoadedCouncilIndustryOk(councils, sponsorship)) : !industry_standing;
		if (!industry_ok) SlErrorCorrupt("Invalid peep council industry");
		const bool second_district = is_district && sponsorship.reviews > 0 && std::ranges::any_of(councils.sponsors, [&sponsorship](const CouncilSponsorship &other) {
			return other.town == sponsorship.town && other.site == CouncilSite::District && other.reviews > 0;
		});
		if (!district_ok || second_district) SlErrorCorrupt("Invalid peep council district");
		const bool on_map = tile < Map::Size() && w > 0 && h > 0 && TileX(tile) + w <= Map::SizeX() && TileY(tile) + h <= Map::SizeY();
		const bool known = Town::IsValidID(sponsorship.town) && IsCouncilCompany(sponsorship.company, false) && sponsorship.site < CouncilSite::End;
		if (!on_map || !known || sponsorship.months > COUNCIL_SPONSOR_MONTHS) SlErrorCorrupt("Invalid peep council sponsorship");
		sponsorship.area = TileArea(tile, w, h);
		const bool second_running = sponsorship.months > 0 && std::ranges::any_of(councils.sponsors, [&sponsorship](const CouncilSponsorship &other) {
			return other.town == sponsorship.town && other.company == sponsorship.company && other.months > 0;
		});
		if (second_running) SlErrorCorrupt("Invalid peep council sponsorship");
		councils.sponsors.push_back(sponsorship);
	}
}

/** Reads a count of entries of @p entry_bytes each, counting their bytes into @p councils_bytes against the @p bytes left. */
static uint32_t LoadCouncilSize(uint64_t entry_bytes, uint64_t bytes, uint64_t &councils_bytes)
{
	councils_bytes += 4;
	if (bytes < councils_bytes) SlErrorCorrupt("PEEP councils length mismatch");
	const uint32_t count = SlReadUint32();
	councils_bytes += static_cast<uint64_t>(count) * entry_bytes;
	if (bytes < councils_bytes) SlErrorCorrupt("PEEP councils length mismatch");
	return count;
}

static void LoadCouncilCounts(btree::btree_map<std::pair<TownID, CompanyID>, uint32_t> &counts, uint32_t size)
{
	for (uint32_t i = 0; i < size; i++) {
		const TownID town{SlReadUint16()};
		const CompanyID company{SlReadByte()};
		if (!counts.emplace(std::pair{town, company}, SlReadUint32()).second) SlErrorCorrupt("Invalid peep council count");
	}
}

/** Load the council rules' month counts and counted crossings, counting their bytes into @p councils_bytes against the @p bytes left. */
static void LoadCouncilRuleCounts(PeepCouncils &councils, uint64_t bytes, uint64_t &councils_bytes)
{
	const uint32_t events = LoadCouncilSize(COUNCIL_EVENTS_BYTES, bytes, councils_bytes);
	for (uint32_t i = 0; i < events; i++) {
		const TownID town{SlReadUint16()};
		const CompanyID company{SlReadByte()};
		CouncilEvents counted;
		counted.night = SlReadUint32();
		counted.day = SlReadUint32();
		if (!councils.events.emplace(std::pair{town, company}, counted).second) SlErrorCorrupt("Invalid peep council events");
	}
	LoadCouncilCounts(councils.passes, LoadCouncilSize(COUNCIL_COUNT_BYTES, bytes, councils_bytes));
	LoadCouncilCounts(councils.stops, LoadCouncilSize(COUNCIL_COUNT_BYTES, bytes, councils_bytes));
	const uint32_t crossings = LoadCouncilSize(COUNCIL_CROSSING_BYTES, bytes, councils_bytes);
	for (uint32_t i = 0; i < crossings; i++) {
		const TileIndex tile{SlReadUint32()};
		CouncilCrossing crossing;
		crossing.town = TownID{SlReadUint16()};
		crossing.owner = CompanyID{SlReadByte()};
		crossing.barred = SlReadUint32();
		const uint64_t age = SlReadUint64();
		const bool known = tile < Map::Size() && Town::IsValidID(crossing.town) && IsCouncilCompany(crossing.owner, false);
		if (!known || (age != COUNCIL_CROSSING_OPEN && age > _scaled_tick_counter)) SlErrorCorrupt("Invalid peep council crossing");
		crossing.barred_from = age == COUNCIL_CROSSING_OPEN ? COUNCIL_NOT_BARRED : _scaled_tick_counter - age;
		if (!councils.crossings.emplace(tile, crossing).second) SlErrorCorrupt("Invalid peep council crossing");
	}
}

/** Load the clean centre rule's bus days, today's buses seen and each town's closed days, counting their bytes into @p councils_bytes against the @p bytes left. */
static void LoadCouncilBusDays(PeepCouncils &councils, uint64_t bytes, uint64_t &councils_bytes)
{
	const uint32_t bus_days = LoadCouncilSize(COUNCIL_BUS_DAYS_BYTES, bytes, councils_bytes);
	for (uint32_t i = 0; i < bus_days; i++) {
		const TownID town{SlReadUint16()};
		const CompanyID company{SlReadByte()};
		CouncilBusDays days;
		days.diesel = SlReadUint32();
		days.clean = SlReadUint32();
		if (!councils.bus_days.emplace(std::pair{town, company}, days).second) SlErrorCorrupt("Invalid peep council bus days");
	}
	const uint32_t seen = LoadCouncilSize(COUNCIL_BUS_SEEN_BYTES, bytes, councils_bytes);
	for (uint32_t i = 0; i < seen; i++) {
		const TownID town{SlReadUint16()};
		const VehicleID vehicle{SlReadUint32()};
		const uint8_t clean = SlReadByte();
		if (clean > 1 || !councils.buses_seen.emplace(std::pair{town, vehicle}, clean == 1).second) SlErrorCorrupt("Invalid peep council bus seen");
	}
	const uint32_t towns = LoadCouncilSize(COUNCIL_CENTRE_DAYS_BYTES, bytes, councils_bytes);
	for (uint32_t i = 0; i < towns; i++) {
		const TownID town{SlReadUint16()};
		const uint16_t days = SlReadUint16();
		if (!councils.centre_days.emplace(town, days).second) SlErrorCorrupt("Invalid peep council centre days");
	}
}

/** Load the council items and their month's counters from the @p bytes left in the chunk, and return how many they took. */
static uint64_t LoadCouncils(uint64_t bytes)
{
	PeepCouncils &councils = _peep_world.councils;
	councils = {};
	if (bytes < COUNCILS_HEADER_BYTES) SlErrorCorrupt("PEEP councils length mismatch");
	const uint32_t items = SlReadUint32();
	const uint32_t trucks = SlReadUint32();
	const uint32_t freight = SlReadUint32();
	const uint32_t waits = SlReadUint32();
	const uint32_t boardings = SlReadUint32();
	uint64_t councils_bytes = COUNCILS_HEADER_BYTES + static_cast<uint64_t>(items) * COUNCIL_ITEM_BYTES + (static_cast<uint64_t>(trucks) + freight) * COUNCIL_COUNT_BYTES +
			static_cast<uint64_t>(waits) * COUNCIL_WAIT_BYTES + static_cast<uint64_t>(boardings) * COUNCIL_BOARDING_BYTES;
	if (bytes < councils_bytes) SlErrorCorrupt("PEEP councils length mismatch");
	for (uint32_t i = 0; i < items; i++) {
		CouncilItem item;
		item.kind = static_cast<CouncilKind>(SlReadByte());
		item.town = TownID{SlReadUint16()};
		item.named = TownID{SlReadUint16()};
		item.industry = IndustryID{SlReadUint16()};
		item.cell_x = static_cast<int8_t>(SlReadByte());
		item.cell_y = static_cast<int8_t>(SlReadByte());
		item.wanted = SlReadUint32();
		item.age = SlReadUint16();
		item.met_age = SlReadUint16();
		item.unmet = SlReadByte();
		const uint8_t flags = SlReadByte();
		item.met = (flags & 1) != 0;
		item.met_news = (flags & 2) != 0;
		item.cofunded = (flags & 4) != 0;
		item.figure = SlReadUint32();
		item.figure_of = SlReadUint32();
		item.paid = static_cast<int64_t>(SlReadUint64());
		const uint32_t riders = SlReadUint32();
		councils_bytes += static_cast<uint64_t>(riders) * COUNCIL_RIDER_BYTES;
		const bool cofunded_ok = !item.cofunded || item.kind == CouncilKind::Workers;
		if (item.kind >= CouncilKind::End || flags > 7 || !cofunded_ok || !Town::IsValidID(item.town) || bytes < councils_bytes) SlErrorCorrupt("Invalid peep council item");
		if (!councils.items.empty() && councils.items.back().town > item.town) SlErrorCorrupt("Invalid peep council item");
		for (uint32_t j = 0; j < riders; j++) {
			const CompanyID company{SlReadByte()};
			if (!item.riders.emplace(company, SlReadUint32()).second) SlErrorCorrupt("Invalid peep council rider");
		}
		councils_bytes += 4;
		if (bytes < councils_bytes) SlErrorCorrupt("Invalid peep council item");
		const uint32_t earned = SlReadUint32();
		councils_bytes += static_cast<uint64_t>(earned) * COUNCIL_EARNED_BYTES;
		if (bytes < councils_bytes) SlErrorCorrupt("Invalid peep council item");
		for (uint32_t j = 0; j < earned; j++) {
			const CompanyID company{SlReadByte()};
			if (!item.earned.emplace(company, static_cast<int64_t>(SlReadUint64())).second) SlErrorCorrupt("Invalid peep council earning");
		}
		LoadCouncilTender(item, bytes, councils_bytes);
		councils_bytes += COUNCIL_IDLE_BYTES;
		if (bytes < councils_bytes) SlErrorCorrupt("Invalid peep council item");
		item.idle_months = SlReadByte();
		councils.items.push_back(std::move(item));
	}
	LoadCouncilCounts(councils.trucks, trucks);
	LoadCouncilCounts(councils.freight, freight);
	for (uint32_t i = 0; i < waits; i++) {
		const TownID town{SlReadUint16()};
		const CompanyID company{SlReadByte()};
		CouncilWait wait;
		wait.boarded = SlReadUint32();
		wait.minutes = SlReadUint32();
		if (!councils.waits.emplace(std::pair{town, company}, wait).second) SlErrorCorrupt("Invalid peep council wait");
	}
	for (uint32_t i = 0; i < boardings; i++) {
		const StationID station{SlReadUint16()};
		const CompanyID company{SlReadByte()};
		if (!councils.boardings.emplace(std::pair{station, company}, SlReadUint32()).second) SlErrorCorrupt("Invalid peep council boarding");
	}
	councils_bytes += 4;
	if (bytes < councils_bytes) SlErrorCorrupt("PEEP councils length mismatch");
	const uint32_t earned = SlReadUint32();
	councils_bytes += static_cast<uint64_t>(earned) * COUNCIL_TOWN_EARNED_BYTES;
	if (bytes < councils_bytes) SlErrorCorrupt("PEEP councils length mismatch");
	for (uint32_t i = 0; i < earned; i++) {
		const TownID town{SlReadUint16()};
		const CompanyID company{SlReadByte()};
		if (!councils.earned.emplace(std::pair{town, company}, static_cast<int64_t>(SlReadUint64())).second) SlErrorCorrupt("Invalid peep council town earning");
	}
	councils_bytes += 4;
	if (bytes < councils_bytes) SlErrorCorrupt("PEEP councils length mismatch");
	const uint32_t rests = SlReadUint32();
	councils_bytes += static_cast<uint64_t>(rests) * COUNCIL_REST_BYTES;
	if (bytes < councils_bytes) SlErrorCorrupt("PEEP councils length mismatch");
	for (uint32_t i = 0; i < rests; i++) {
		const TownID town{SlReadUint16()};
		const CouncilKind kind = static_cast<CouncilKind>(SlReadByte());
		const uint16_t subject = SlReadUint16();
		const uint8_t reviews = SlReadByte();
		const bool rests_kind = kind == CouncilKind::Train || kind == CouncilKind::Stop || kind == CouncilKind::Workers;
		if (!Town::IsValidID(town) || !rests_kind || reviews == 0 || reviews > COUNCIL_REST_MONTHS) SlErrorCorrupt("Invalid peep council rest");
		if (!councils.rests.emplace(CouncilWant{town, kind, subject}, reviews).second) SlErrorCorrupt("Invalid peep council rest");
	}
	councils_bytes += 4;
	if (bytes < councils_bytes) SlErrorCorrupt("PEEP councils length mismatch");
	const uint32_t lobbies = SlReadUint32();
	councils_bytes += static_cast<uint64_t>(lobbies) * COUNCIL_LOBBY_BYTES;
	if (bytes < councils_bytes) SlErrorCorrupt("PEEP councils length mismatch");
	for (uint32_t i = 0; i < lobbies; i++) {
		const TownID town{SlReadUint16()};
		const uint8_t reviews = SlReadByte();
		if (!Town::IsValidID(town) || reviews == 0 || reviews > COUNCIL_LOBBY_MONTHS) SlErrorCorrupt("Invalid peep council lobby");
		if (!councils.lobby_rests.emplace(town, reviews).second) SlErrorCorrupt("Invalid peep council lobby");
	}
	LoadCouncilSponsors(councils, bytes, councils_bytes);
	LoadCouncilRuleCounts(councils, bytes, councils_bytes);
	LoadCouncilBusDays(councils, bytes, councils_bytes);
	const uint32_t industry_rests = LoadCouncilSize(COUNCIL_INDUSTRY_REST_BYTES, bytes, councils_bytes);
	for (uint32_t i = 0; i < industry_rests; i++) {
		const TownID town{SlReadUint16()};
		const uint8_t reviews = SlReadByte();
		if (!Town::IsValidID(town) || reviews == 0 || reviews > COUNCIL_INDUSTRY_REST) SlErrorCorrupt("Invalid peep council industry rest");
		if (!councils.industry_rests.emplace(town, reviews).second) SlErrorCorrupt("Invalid peep council industry rest");
	}
	RebuildCouncilTownKinds();
	return councils_bytes;
}

static void SaveDrivers()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.vehicle_crews.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.driver_held.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.driver_unreachable.size()));
	for (const auto &[id, crew] : _peep_world.vehicle_crews) {
		SlWriteUint32(id.base());
		SlWriteUint16(crew.need);
		SlWriteByte(crew.fresh ? 1 : 0);
		SlWriteUint32(crew.base.base());
		SlWriteUint16(crew.relief.base());
		SlWriteUint64(crew.last_visit);
		SlWriteUint32(crew.visit_gap);
		SlWriteUint16(crew.parked.base());
		SlWriteUint16(static_cast<uint16_t>(crew.aboard.size()));
		for (const uint32_t index : crew.aboard) SlWriteUint32(index);
	}
	for (const auto &[tile, held] : _peep_world.driver_held) {
		SlWriteUint32(tile.base());
		for (const uint16_t day : held.day) SlWriteUint16(day);
	}
	for (const TileIndex tile : _peep_world.driver_unreachable) SlWriteUint32(tile.base());
}

/** Load the vehicles' crews and the driver bases' held counts from the @p bytes left in the chunk, and return how many they took. AfterLoadDrivers checks the crews against the drivers. */
static uint64_t LoadDrivers(uint64_t bytes)
{
	_peep_world.vehicle_crews.clear();
	_peep_world.driver_held.clear();
	_peep_world.driver_unreachable.clear();
	_peep_world.driver_aboard.clear();
	if (bytes < DRIVERS_HEADER_BYTES) SlErrorCorrupt("PEEP drivers length mismatch");
	const uint32_t crews = SlReadUint32();
	const uint32_t held = SlReadUint32();
	const uint32_t unreachable = SlReadUint32();
	uint64_t taken = DRIVERS_HEADER_BYTES;
	for (uint32_t i = 0; i < crews; i++) {
		taken += VEHICLE_CREW_BYTES;
		if (bytes < taken) SlErrorCorrupt("PEEP drivers length mismatch");
		const VehicleID id{SlReadUint32()};
		PeepVehicleCrew crew;
		crew.need = SlReadUint16();
		crew.fresh = SlReadByte() != 0;
		crew.base = TileIndex{SlReadUint32()};
		crew.relief = StationID{SlReadUint16()};
		crew.last_visit = SlReadUint64();
		crew.visit_gap = SlReadUint32();
		crew.parked = StationID{SlReadUint16()};
		const uint16_t aboard = SlReadUint16();
		taken += static_cast<uint64_t>(aboard) * VEHICLE_CREW_ABOARD_BYTES;
		if (bytes < taken) SlErrorCorrupt("PEEP drivers length mismatch");
		for (uint16_t n = 0; n < aboard; n++) crew.aboard.push_back(SlReadUint32());
		if (crew.need == 0 || !OnMapOrInvalid(crew.base) || !_peep_world.vehicle_crews.try_emplace(id, std::move(crew)).second) SlErrorCorrupt("Invalid peep vehicle crew");
	}
	taken += static_cast<uint64_t>(held) * DRIVER_HELD_BYTES + static_cast<uint64_t>(unreachable) * DRIVER_UNREACHABLE_BYTES;
	if (bytes < taken) SlErrorCorrupt("PEEP drivers length mismatch");
	for (uint32_t i = 0; i < held; i++) {
		const TileIndex tile{SlReadUint32()};
		PeepHeldJobs jobs;
		for (uint16_t &day : jobs.day) day = SlReadUint16();
		if (tile.base() >= Map::Size() || !_peep_world.driver_held.try_emplace(tile, jobs).second) SlErrorCorrupt("Invalid peep driver base");
	}
	for (uint32_t i = 0; i < unreachable; i++) {
		const TileIndex tile{SlReadUint32()};
		if (tile.base() >= Map::Size() || !_peep_world.driver_unreachable.insert(tile).second) SlErrorCorrupt("Invalid peep driver base");
	}
	return taken;
}

static void SaveVanStops(const std::vector<PeepVanStop> &stops)
{
	for (const PeepVanStop &stop : stops) {
		SlWriteUint32(stop.tile.base());
		SlWriteByte(to_underlying(stop.kind));
		SlWriteUint64(stop.due);
		SlWriteUint16(static_cast<uint16_t>(stop.peeps.size()));
		for (const uint32_t peep : stop.peeps) SlWriteUint32(peep);
		SlWriteUint16(static_cast<uint16_t>(stop.label.size()));
		for (const char c : stop.label) SlWriteByte(static_cast<uint8_t>(c));
	}
}

static void SavePeepVans()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.vans.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.van_rounds.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.van_peaks.size()));
	for (const auto &[id, van] : _peep_world.vans) {
		SlWriteUint32(id.base());
		SlWriteUint16(van.depot.base());
		SlWriteUint16(van.current);
		SlWriteUint16(van.halt);
		SlWriteUint16(van.driven);
		SlWriteUint16(van.waited);
		SlWriteByte((van.gone ? 1 : 0) | (van.home ? 2 : 0));
		SlWriteUint32(van.place.base());
		SlWriteUint64(van.target);
		SlWriteUint32(van.base.base());
		SlWriteUint32(van.driver);
		SlWriteUint16(static_cast<uint16_t>(van.riders.size()));
		SlWriteUint16(static_cast<uint16_t>(van.stops.size()));
		for (const uint32_t peep : van.riders) SlWriteUint32(peep);
		SaveVanStops(van.stops);
	}
	for (const PeepVanRound &round : _peep_world.van_rounds) {
		SlWriteUint64(round.leave);
		SlWriteUint64(round.target);
		SlWriteByte(round.owner.base());
		SlWriteUint32(round.start.base());
		SlWriteUint32(round.place.base());
		SlWriteUint32(round.base.base());
		SlWriteByte(round.home ? 1 : 0);
		SlWriteUint16(static_cast<uint16_t>(round.boards.size()));
		SlWriteUint16(static_cast<uint16_t>(round.stops.size()));
		for (const uint32_t peep : round.boards) SlWriteUint32(peep);
		SaveVanStops(round.stops);
	}
	for (const auto &[base, peak] : _peep_world.van_peaks) {
		SlWriteUint32(base.base());
		SlWriteUint16(peak.today);
		SlWriteUint16(peak.yesterday);
	}
}

/** Read @p count peep indexes into @p peeps, each a live peep, and count their bytes into @p used against the @p bytes left. */
static void LoadVanPeeps(uint16_t count, std::vector<uint32_t> &peeps, uint64_t &used, uint64_t bytes)
{
	used += count * 4ULL;
	if (bytes < used) SlErrorCorrupt("PEEP vans length mismatch");
	for (uint16_t i = 0; i < count; i++) {
		const uint32_t peep = SlReadUint32();
		if (peep >= _peep_world.peeps.size() || _peep_world.peeps[peep].state == PeepState::Free) SlErrorCorrupt("Peep van names no peep");
		peeps.push_back(peep);
	}
}

static void LoadVanStops(uint16_t count, std::vector<PeepVanStop> &stops, uint64_t &used, uint64_t bytes)
{
	for (uint16_t s = 0; s < count; s++) {
		used += VAN_STOP_BYTES;
		if (bytes < used) SlErrorCorrupt("PEEP vans length mismatch");
		PeepVanStop stop;
		stop.tile = TileIndex{SlReadUint32()};
		const uint8_t kind = SlReadByte();
		stop.due = SlReadUint64();
		LoadVanPeeps(SlReadUint16(), stop.peeps, used, bytes);
		const uint16_t label_size = SlReadUint16();
		used += label_size;
		if (bytes < used) SlErrorCorrupt("PEEP vans length mismatch");
		if (stop.tile.base() >= Map::Size() || kind >= to_underlying(PeepVanStopKind::End)) SlErrorCorrupt("Invalid peep van stop");
		stop.kind = static_cast<PeepVanStopKind>(kind);
		stop.label.resize(label_size);
		for (char &c : stop.label) c = static_cast<char>(SlReadByte());
		StrMakeValidInPlace(stop.label);
		stops.push_back(std::move(stop));
	}
}

/** Load the vans and planned rounds from the @p bytes left in the chunk, and return how many they took. AfterLoadPeeps drops a van whose vehicle is gone. */
static uint64_t LoadPeepVans(uint64_t bytes)
{
	_peep_world.vans.clear();
	_peep_world.van_rounds.clear();
	_peep_world.van_peaks.clear();
	if (bytes < VANS_HEADER_BYTES) SlErrorCorrupt("PEEP vans length mismatch");
	uint64_t used = VANS_HEADER_BYTES;
	const uint32_t count = SlReadUint32();
	const uint32_t rounds = SlReadUint32();
	const uint32_t peaks = SlReadUint32();
	for (uint32_t i = 0; i < count; i++) {
		used += VAN_BYTES;
		if (bytes < used) SlErrorCorrupt("PEEP vans length mismatch");
		const VehicleID id{SlReadUint32()};
		PeepVan van;
		van.depot = DepotID{SlReadUint16()};
		van.current = SlReadUint16();
		van.halt = SlReadUint16();
		van.driven = SlReadUint16();
		van.waited = SlReadUint16();
		const uint8_t flags = SlReadByte();
		van.gone = HasBit(flags, 0);
		van.home = HasBit(flags, 1);
		van.place = TileIndex{SlReadUint32()};
		van.target = SlReadUint64();
		van.base = TileIndex{SlReadUint32()};
		van.driver = SlReadUint32();
		const uint16_t riders = SlReadUint16();
		const uint16_t stops = SlReadUint16();
		LoadVanPeeps(riders, van.riders, used, bytes);
		LoadVanStops(stops, van.stops, used, bytes);
		/* Every route ends at its one Depot stop, which the van stops driving at. */
		const bool ends = !van.stops.empty() && van.stops.back().kind == PeepVanStopKind::Depot &&
				std::ranges::count(van.stops, PeepVanStopKind::Depot, &PeepVanStop::kind) == 1;
		const bool halts_at_stop = van.current < van.stops.size() && (van.halt == 0 || van.stops[van.current].kind != PeepVanStopKind::Depot);
		const bool placed = (van.place == INVALID_TILE || van.place.base() < Map::Size()) && (van.base == INVALID_TILE || van.base.base() < Map::Size());
		const bool driven = van.driver == PEEP_NONE || (van.driver < _peep_world.peeps.size() && _peep_world.peeps[van.driver].state != PeepState::Free);
		if (!ends || !halts_at_stop || !placed || !driven || !_peep_world.vans.emplace(id, std::move(van)).second) SlErrorCorrupt("Invalid peep van");
	}
	for (uint32_t i = 0; i < rounds; i++) {
		used += VAN_ROUND_BYTES;
		if (bytes < used) SlErrorCorrupt("PEEP vans length mismatch");
		PeepVanRound round;
		round.leave = SlReadUint64();
		round.target = SlReadUint64();
		round.owner = CompanyID{SlReadByte()};
		round.start = TileIndex{SlReadUint32()};
		round.place = TileIndex{SlReadUint32()};
		round.base = TileIndex{SlReadUint32()};
		round.home = SlReadByte() != 0;
		const uint16_t boards = SlReadUint16();
		const uint16_t stops = SlReadUint16();
		LoadVanPeeps(boards, round.boards, used, bytes);
		LoadVanStops(stops, round.stops, used, bytes);
		const bool on_map = round.start.base() < Map::Size() && round.place.base() < Map::Size() && (round.base == INVALID_TILE || round.base.base() < Map::Size());
		const bool in_order = _peep_world.van_rounds.empty() || _peep_world.van_rounds.back().leave <= round.leave;
		const bool plain = std::ranges::none_of(round.stops, [](const PeepVanStop &stop) { return stop.kind == PeepVanStopKind::Depot; });
		if (!on_map || !in_order || !plain) SlErrorCorrupt("Invalid planned peep van round");
		_peep_world.van_rounds.push_back(std::move(round));
	}
	used += static_cast<uint64_t>(peaks) * VAN_PEAK_BYTES;
	if (bytes < used) SlErrorCorrupt("PEEP vans length mismatch");
	for (uint32_t i = 0; i < peaks; i++) {
		const TileIndex base{SlReadUint32()};
		PeepVanPeak peak;
		peak.today = SlReadUint16();
		peak.yesterday = SlReadUint16();
		if (base.base() >= Map::Size() || !_peep_world.van_peaks.try_emplace(base, peak).second) SlErrorCorrupt("Invalid peep van peak");
	}
	/* Each peep aboard a van is aboard that one van only. */
	std::vector<bool> aboard(_peep_world.peeps.size());
	for (const auto &[id, van] : _peep_world.vans) {
		for (const uint32_t peep : van.riders) {
			if (aboard[peep] || _peep_world.peeps[peep].state != PeepState::InVan) SlErrorCorrupt("Peep van rider not in the van");
			aboard[peep] = true;
		}
	}
	for (uint32_t index = 0; index < _peep_world.peeps.size(); index++) {
		if (_peep_world.peeps[index].state == PeepState::InVan && !aboard[index]) SlErrorCorrupt("Peep in a van that does not carry it");
	}
	return used;
}

/** Load the station staff counts and aircraft bases from the @p bytes left in the chunk, and return how many they took. A station missing from them works as fully staffed. */
static uint64_t LoadStationJobs(uint64_t bytes)
{
	_peep_world.stations.clear();
	_peep_world.aircraft_bases.clear();
	if (bytes < STATION_JOBS_HEADER_BYTES) SlErrorCorrupt("PEEP station length mismatch");
	const uint32_t stations = SlReadUint32();
	const uint32_t bases = SlReadUint32();
	const uint64_t station_bytes = STATION_JOBS_HEADER_BYTES + static_cast<uint64_t>(stations) * STATION_JOBS_BYTES + static_cast<uint64_t>(bases) * AIRCRAFT_BASE_BYTES;
	if (bytes < station_bytes) SlErrorCorrupt("PEEP station length mismatch");
	for (uint32_t i = 0; i < stations; i++) {
		const StationID id{SlReadUint16()};
		PeepStation counted;
		counted.tile = TileIndex{SlReadUint32()};
		counted.jobs = SlReadUint16();
		for (uint16_t *figure : {&counted.mechanics, &counted.posts, &counted.heads, &counted.platforms, &counted.road_stops, &counted.docks, &counted.airport_posts,
				&counted.stands, &counted.aircraft}) {
			*figure = SlReadUint16();
		}
		counted.credit = SlReadUint32();
		const bool valid = counted.tile.base() < Map::Size() && counted.credit < DEPOT_CREDIT_FULL && counted.mechanics <= counted.jobs;
		if (!valid || !_peep_world.stations.try_emplace(id, counted).second) SlErrorCorrupt("Invalid peep station");
	}
	for (uint32_t i = 0; i < bases; i++) {
		const VehicleID vehicle{SlReadUint32()};
		const StationID station{SlReadUint16()};
		if (!_peep_world.aircraft_bases.try_emplace(vehicle, station).second) SlErrorCorrupt("Invalid peep aircraft base");
	}
	return station_bytes;
}

static void SaveStationTraffic()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.station_traffic.size()));
	for (const auto &[id, traffic] : _peep_world.station_traffic) {
		SlWriteUint16(id.base());
		for (const uint32_t handled : traffic.today) SlWriteUint32(handled);
		for (const uint32_t handled : traffic.last) SlWriteUint32(handled);
	}
}

/** Load each station's traffic from the @p bytes left in the chunk, and return how many it took. */
static uint64_t LoadStationTraffic(uint64_t bytes)
{
	_peep_world.station_traffic.clear();
	if (bytes < STATION_TRAFFIC_HEADER_BYTES) SlErrorCorrupt("PEEP station traffic length mismatch");
	const uint32_t stations = SlReadUint32();
	const uint64_t traffic_bytes = STATION_TRAFFIC_HEADER_BYTES + static_cast<uint64_t>(stations) * STATION_TRAFFIC_BYTES;
	if (bytes < traffic_bytes) SlErrorCorrupt("PEEP station traffic length mismatch");
	for (uint32_t i = 0; i < stations; i++) {
		const StationID id{SlReadUint16()};
		PeepStationTraffic traffic;
		for (uint32_t &handled : traffic.today) handled = SlReadUint32();
		for (uint32_t &handled : traffic.last) handled = SlReadUint32();
		if (!_peep_world.station_traffic.try_emplace(id, traffic).second) SlErrorCorrupt("Invalid peep station traffic");
	}
	return traffic_bytes;
}

static size_t CountWareHeld()
{
	return std::ranges::count_if(_peep_world.ware_shelves, [](const auto &entry) { return entry.second.held; });
}

static size_t CountWareParts()
{
	size_t parts = 0;
	for (const auto &[key, shelf] : _peep_world.ware_shelves) parts += std::ranges::count_if(shelf.company_stock, [](uint32_t part) { return part != 0; });
	return parts;
}

static size_t CountVehicleFuel()
{
	size_t count = 0;
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (!v->fuel.IsEmpty()) count++;
	}
	return count;
}

static void SaveFuelTank(uint16_t id, const PeepFuelTank &tank)
{
	SlWriteUint16(id);
	SlWriteUint64(tank.level_ml);
	SlWriteUint64(tank.asked_today_ml);
	SlWriteUint64(tank.asked_day_ml);
	SlWriteUint64(tank.delivered_today_ml);
	SlWriteUint64(tank.delivered_day_ml);
	SlWriteUint64(tank.delivered_month_ml);
	SlWriteUint32(tank.month);
	SlWriteUint16(tank.fills_today);
	SlWriteUint16(tank.fills_day);
	SlWriteByte(tank.dry ? 1 : 0);
	SlWriteUint16(tank.charges_today);
	SlWriteUint16(tank.charges_day);
	SlWriteUint32(tank.charged_month);
	SlWriteUint64(tank.use_ml);
}

/** Load a tank. One from a save before version 3 starts its use from its last day's asking. */
static std::pair<uint16_t, PeepFuelTank> LoadFuelTank(bool with_use)
{
	const uint16_t id = SlReadUint16();
	PeepFuelTank tank;
	tank.level_ml = SlReadUint64();
	tank.asked_today_ml = SlReadUint64();
	tank.asked_day_ml = SlReadUint64();
	tank.delivered_today_ml = SlReadUint64();
	tank.delivered_day_ml = SlReadUint64();
	tank.delivered_month_ml = SlReadUint64();
	tank.month = SlReadUint32();
	tank.fills_today = SlReadUint16();
	tank.fills_day = SlReadUint16();
	tank.dry = SlReadByte() != 0;
	tank.charges_today = SlReadUint16();
	tank.charges_day = SlReadUint16();
	tank.charged_month = SlReadUint32();
	tank.use_ml = with_use ? SlReadUint64() : tank.asked_day_ml;
	return {id, tank};
}

/** Each vehicle's fuel not yet charged and burned this year. */
static void SaveVehicleFuel()
{
	SlWriteUint32(static_cast<uint32_t>(CountVehicleFuel()));
	for (const Vehicle *v : Vehicle::Iterate()) {
		const PeepVehicleFuel &fuel = v->fuel;
		if (fuel.IsEmpty()) continue;
		SlWriteUint32(v->index.base());
		SlWriteUint32(fuel.progress);
		for (uint32_t rest : fuel.amount_rest) SlWriteUint32(rest);
		SlWriteUint32(fuel.money_rest);
		SlWriteUint64(static_cast<uint64_t>(fuel.cost));
		SlWriteUint64(fuel.liquid_ml);
		SlWriteUint64(fuel.power_wh);
		SlWriteUint64(fuel.own_ml);
		SlWriteUint64(fuel.since_fill_ml);
		SlWriteUint64(fuel.own_year_ml);
		SlWriteUint64(fuel.own_wh);
		SlWriteUint64(fuel.since_fill_wh);
		SlWriteUint64(fuel.own_year_wh);
	}
	SlWriteUint32(static_cast<uint32_t>(_peep_world.depot_tanks.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.farm_tanks.size()));
	for (const auto &[depot, tank] : _peep_world.depot_tanks) SaveFuelTank(depot.base(), tank);
	for (const auto &[station, tank] : _peep_world.farm_tanks) SaveFuelTank(station.base(), tank);
	SlWriteUint32(static_cast<uint32_t>(_peep_world.power_credits.size()));
	for (const auto &[key, credit] : _peep_world.power_credits) {
		SlWriteUint16(key.first.base());
		SlWriteByte(key.second.base());
		SlWriteUint64(credit.wh);
		SlWriteUint64(credit.draw_wh);
		SlWriteUint64(credit.drawn_today_wh);
	}
	const PeepFuelMarket &market = _peep_world.fuel_market;
	SlWriteUint32(market.factor);
	SlWriteUint32(market.target);
	SlWriteUint32(market.reported);
	for (uint64_t ml : market.supply_ml) SlWriteUint64(ml);
	for (uint64_t ml : market.burn_ml) SlWriteUint64(ml);
}

/** Load what #SaveVehicleFuel saved, from the @p bytes left in the chunk, onto the vehicles already loaded. */
static uint64_t LoadVehicleFuel(uint64_t bytes)
{
	_peep_world.depot_tanks.clear();
	_peep_world.farm_tanks.clear();
	_peep_world.power_credits.clear();
	_peep_world.fuel_market = {};
	if (bytes < FUEL_HEADER_BYTES) SlErrorCorrupt("PEEP fuel length mismatch");
	const uint32_t count = SlReadUint32();
	uint64_t used = FUEL_HEADER_BYTES + static_cast<uint64_t>(count) * FUEL_BYTES;
	if (bytes < used) SlErrorCorrupt("PEEP fuel length mismatch");
	for (uint32_t i = 0; i < count; i++) {
		Vehicle *v = Vehicle::GetIfValid(VehicleID{SlReadUint32()});
		if (v == nullptr || !v->fuel.IsEmpty()) SlErrorCorrupt("Invalid peep vehicle fuel");
		PeepVehicleFuel &fuel = v->fuel;
		fuel.progress = SlReadUint32();
		for (uint32_t &rest : fuel.amount_rest) rest = SlReadUint32();
		fuel.money_rest = SlReadUint32();
		fuel.cost = static_cast<Money>(SlReadUint64());
		fuel.liquid_ml = SlReadUint64();
		fuel.power_wh = SlReadUint64();
		fuel.own_ml = SlReadUint64();
		fuel.since_fill_ml = SlReadUint64();
		fuel.own_year_ml = SlReadUint64();
		fuel.own_wh = SlReadUint64();
		fuel.since_fill_wh = SlReadUint64();
		fuel.own_year_wh = SlReadUint64();
	}
	if (bytes < used + TANK_HEADER_BYTES) SlErrorCorrupt("PEEP fuel tank length mismatch");
	const uint32_t depot_tanks = SlReadUint32();
	const uint32_t farm_tanks = SlReadUint32();
	const bool with_use = SlXvIsFeaturePresent(XSLFI_PEEPS, 3);
	used += TANK_HEADER_BYTES + (static_cast<uint64_t>(depot_tanks) + farm_tanks) * (with_use ? TANK_BYTES : TANK_BYTES_V2);
	if (bytes < used) SlErrorCorrupt("PEEP fuel tank length mismatch");
	for (uint32_t i = 0; i < depot_tanks; i++) {
		const auto [id, tank] = LoadFuelTank(with_use);
		if (!Depot::IsValidID(id)) SlErrorCorrupt("Invalid peep depot tank");
		_peep_world.depot_tanks[DepotID{id}] = tank;
	}
	for (uint32_t i = 0; i < farm_tanks; i++) {
		const auto [id, tank] = LoadFuelTank(with_use);
		if (!Station::IsValidID(id)) SlErrorCorrupt("Invalid peep fuel farm tank");
		_peep_world.farm_tanks[StationID{id}] = tank;
	}
	if (bytes < used + POWER_CREDIT_HEADER_BYTES) SlErrorCorrupt("PEEP power credit length mismatch");
	const uint32_t credits = SlReadUint32();
	const bool with_draw = SlXvIsFeaturePresent(XSLFI_PEEPS, 4);
	used += POWER_CREDIT_HEADER_BYTES + static_cast<uint64_t>(credits) * (with_draw ? POWER_CREDIT_BYTES : POWER_CREDIT_BYTES_V3) + FUEL_MARKET_BYTES;
	if (bytes < used) SlErrorCorrupt("PEEP power credit length mismatch");
	for (uint32_t i = 0; i < credits; i++) {
		const uint16_t industry = SlReadUint16();
		const uint8_t company = SlReadByte();
		PeepPowerCredit credit;
		credit.wh = SlReadUint64();
		if (with_draw) {
			credit.draw_wh = SlReadUint64();
			credit.drawn_today_wh = SlReadUint64();
		}
		if (!Industry::IsValidID(industry) || !Company::IsValidID(company)) SlErrorCorrupt("Invalid peep power credit");
		_peep_world.power_credits[{IndustryID{industry}, CompanyID{company}}] = credit;
	}
	PeepFuelMarket &market = _peep_world.fuel_market;
	market.factor = SlReadUint32();
	market.target = SlReadUint32();
	market.reported = SlReadUint32();
	for (uint64_t &ml : market.supply_ml) ml = SlReadUint64();
	for (uint64_t &ml : market.burn_ml) ml = SlReadUint64();
	const auto in_bounds = [](uint32_t factor) { return factor >= PeepFuelMarket::LOWEST && factor <= PeepFuelMarket::HIGHEST; };
	if (!in_bounds(market.factor) || !in_bounds(market.target) || !in_bounds(market.reported)) SlErrorCorrupt("Invalid peep fuel market factor");
	return used;
}

/** The wares each errand under way still looks for, then the ware shelves that held a portion, then each company's part of a ware shelf. */
static void SavePeepErrands()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.errands.size()));
	SlWriteUint32(static_cast<uint32_t>(CountWareHeld()));
	SlWriteUint32(static_cast<uint32_t>(CountWareParts()));
	for (const auto &[index, wares] : _peep_world.errands) {
		SlWriteUint32(index);
		SlWriteUint16(wares.base());
	}
	for (const auto &[key, shelf] : _peep_world.ware_shelves) {
		if (!shelf.held) continue;
		SlWriteUint32(key.first.base());
		SlWriteByte(to_underlying(key.second));
	}
	for (const auto &[key, shelf] : _peep_world.ware_shelves) {
		for (uint company = 0; company < MAX_COMPANIES; company++) {
			if (shelf.company_stock[company] == 0) continue;
			SlWriteUint32(key.first.base());
			SlWriteByte(to_underlying(key.second));
			SlWriteByte(company);
			SlWriteUint32(shelf.company_stock[company]);
		}
	}
}

/** Load what #SavePeepErrands saved from the @p bytes left in the chunk, and return how many it took. The peeps and the ware shelves load first. */
static uint64_t LoadPeepErrands(uint64_t bytes)
{
	if (bytes < ERRAND_HEADER_BYTES) SlErrorCorrupt("PEEP errand length mismatch");
	const uint32_t errands = SlReadUint32();
	const uint32_t held = SlReadUint32();
	const uint32_t parts = SlReadUint32();
	const uint64_t used = ERRAND_HEADER_BYTES + static_cast<uint64_t>(errands) * ERRAND_BYTES + static_cast<uint64_t>(held) * WARE_HELD_BYTES + static_cast<uint64_t>(parts) * WARE_PART_BYTES;
	if (bytes < used) SlErrorCorrupt("PEEP errand length mismatch");
	for (uint32_t i = 0; i < errands; i++) {
		const uint32_t index = SlReadUint32();
		const PeepWares wares{SlReadUint16()};
		/* Only a peep out on an errand looks for wares, and only for those its errand sets off for. */
		const Peep *peep = index < _peep_world.peeps.size() ? &_peep_world.peeps[index] : nullptr;
		if (peep == nullptr || !IsErrand(peep->purpose) || peep->state == PeepState::Home || peep->state == PeepState::Free) SlErrorCorrupt("Invalid peep errand");
		PeepWares outside = wares;
		const PeepWares sought = peep->purpose == PeepPurpose::Meal ? PEEP_MEAL_WARES : peep->purpose == PeepPurpose::Clinic ? PeepWares{PeepWare::Medicine} : PEEP_GOODS_WARES;
		outside.Reset(sought);
		if (wares.None() || outside.Any() || !_peep_world.errands.try_emplace(index, wares).second) SlErrorCorrupt("Invalid peep errand");
	}
	const auto shelf_at = [](TileIndex tile, uint8_t ware) -> PeepShelf & {
		/* Only medicine shelves hold a held flag and company parts. */
		auto it = ware != to_underlying(PeepWare::Medicine) ? _peep_world.ware_shelves.end() : _peep_world.ware_shelves.find({tile, PeepWare::Medicine});
		if (it == _peep_world.ware_shelves.end()) SlErrorCorrupt("Invalid peep ware shelf part");
		return it->second;
	};
	for (uint32_t i = 0; i < held; i++) {
		const TileIndex tile{SlReadUint32()};
		PeepShelf &shelf = shelf_at(tile, SlReadByte());
		if (shelf.held) SlErrorCorrupt("Invalid peep ware shelf part");
		shelf.held = true;
	}
	for (uint32_t i = 0; i < parts; i++) {
		const TileIndex tile{SlReadUint32()};
		PeepShelf &shelf = shelf_at(tile, SlReadByte());
		const uint8_t company = SlReadByte();
		const uint32_t part = SlReadUint32();
		if (!Company::IsValidID(company) || part == 0 || shelf.company_stock[company] != 0) SlErrorCorrupt("Invalid peep ware shelf part");
		const uint64_t owned = std::accumulate(shelf.company_stock.begin(), shelf.company_stock.end(), uint64_t{0});
		if (owned + part > shelf.stock) SlErrorCorrupt("Invalid peep ware shelf part");
		shelf.company_stock[company] = part;
	}
	return used;
}

/** Each restaurant with a flag set, by industry, then its flags. */
static void SavePeepRestaurants()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.restaurants.size()));
	for (const auto &[id, restaurant] : _peep_world.restaurants) {
		SlWriteUint16(id.base());
		SlWriteByte((restaurant.draws ? RESTAURANT_DRAWS_BIT : 0) | (restaurant.stocked ? RESTAURANT_STOCKED_BIT : 0));
	}
}

/** Load what #SavePeepRestaurants saved from the @p bytes left in the chunk, and return how many it took. */
static uint64_t LoadPeepRestaurants(uint64_t bytes)
{
	_peep_world.restaurants.clear();
	if (bytes < RESTAURANT_HEADER_BYTES) SlErrorCorrupt("PEEP restaurant length mismatch");
	const uint32_t count = SlReadUint32();
	const uint64_t taken = RESTAURANT_HEADER_BYTES + static_cast<uint64_t>(count) * RESTAURANT_BYTES;
	if (bytes < taken) SlErrorCorrupt("PEEP restaurant length mismatch");
	for (uint32_t i = 0; i < count; i++) {
		const IndustryID id{SlReadUint16()};
		const uint8_t flags = SlReadByte();
		if (!Industry::IsValidID(id) || flags == 0 || (flags & ~(RESTAURANT_DRAWS_BIT | RESTAURANT_STOCKED_BIT)) != 0) SlErrorCorrupt("Invalid peep restaurant");
		const PeepRestaurant restaurant{(flags & RESTAURANT_DRAWS_BIT) != 0, (flags & RESTAURANT_STOCKED_BIT) != 0};
		if (!_peep_world.restaurants.try_emplace(id, restaurant).second) SlErrorCorrupt("Invalid peep restaurant");
	}
	return taken;
}

/** Each home a sleeper town started for a city's growth, by north tile, then that city. */
static void SaveSentHomes()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.sent_homes.size()));
	for (const auto &[tile, city] : _peep_world.sent_homes) {
		SlWriteUint32(tile.base());
		SlWriteUint16(city.base());
	}
}

/** Load what #SaveSentHomes saved from the @p bytes left in the chunk, and return how many it took. */
static uint64_t LoadSentHomes(uint64_t bytes)
{
	_peep_world.sent_homes.clear();
	if (bytes < SENT_HOME_HEADER_BYTES) SlErrorCorrupt("PEEP sent home length mismatch");
	const uint32_t count = SlReadUint32();
	const uint64_t used = SENT_HOME_HEADER_BYTES + static_cast<uint64_t>(count) * SENT_HOME_BYTES;
	if (bytes < used) SlErrorCorrupt("PEEP sent home length mismatch");
	for (uint32_t i = 0; i < count; i++) {
		const TileIndex tile{SlReadUint32()};
		const TownID city{SlReadUint16()};
		/* An unfinished house of another town, so it never fills for its own. */
		if (tile >= Map::Size() || !IsTileType(tile, TileType::House) || IsHouseCompleted(tile) || !Town::IsValidID(city) || GetTownIndex(tile) == city) SlErrorCorrupt("Invalid peep sent home");
		if (!_peep_world.sent_homes.try_emplace(tile, city).second) SlErrorCorrupt("Invalid peep sent home");
	}
	return used;
}

static constexpr size_t CREW_BOAT_HEADER_BYTES = 4;
static constexpr size_t CREW_BOAT_BYTES = 4 + 2 + 2 + 4 + 1 + 2 + 1 + 4;

static constexpr size_t PLATFORM_HEADER_BYTES = 4;
static constexpr size_t PLATFORM_BYTES = 2 + 2 + 1 + 4 + 4 + 4 + 4 + 2 + 1 + 4;
/** Fish farms' workboats (DESIGN.md Sea industries, Fish farms). */
static constexpr size_t WORKBOAT_HEADER_BYTES = 4;
static constexpr size_t WORKBOAT_BYTES = 2 + 4 + 1 + 2 + 4 + 4 + 2 + 2 + 4 + 4;

/** Crew boats out: the vehicle, platform, dock, depot, leg, halt, whether its run ended, then its riders. */
static void SavePeepCrewBoats()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.crew_boats.size()));
	for (const auto &[id, boat] : _peep_world.crew_boats) {
		SlWriteUint32(id.base());
		SlWriteUint16(boat.platform.base());
		SlWriteUint16(boat.dock.base());
		SlWriteUint32(boat.depot.base());
		SlWriteByte(to_underlying(boat.leg));
		SlWriteUint16(boat.halt);
		SlWriteByte(boat.gone ? 1 : 0);
		SlWriteUint32(static_cast<uint32_t>(boat.riders.size()));
		for (const uint32_t peep : boat.riders) SlWriteUint32(peep);
	}
	/* Then the platforms' rotas: the industry, its crew dock and its owner, who boarded and left, the food owed and the day it ran out, the field and what its drilling did, then the peep in each slot. */
	SlWriteUint32(static_cast<uint32_t>(_peep_world.platforms.size()));
	for (const auto &[id, platform] : _peep_world.platforms) {
		SlWriteUint16(id.base());
		SlWriteUint16(platform.dock.base());
		SlWriteByte(platform.owner.base());
		SlWriteUint32(platform.boarded);
		SlWriteUint32(platform.left);
		SlWriteUint32(platform.food_owed);
		SlWriteUint32(platform.hungry_from);
		SlWriteUint16(platform.field);
		SlWriteByte(to_underlying(platform.drill));
		SlWriteUint32(static_cast<uint32_t>(platform.slots.size()));
		for (const uint32_t peep : platform.slots) SlWriteUint32(peep);
	}
	/* Then the fish farms' workboats: the farm, its vehicle, leg and halt, the crew it took out and brought back and when it last did, then its riders and the crew at the pens. */
	SlWriteUint32(static_cast<uint32_t>(_peep_world.workboats.size()));
	for (const auto &[id, boat] : _peep_world.workboats) {
		SlWriteUint16(id.base());
		SlWriteUint32(boat.vehicle.base());
		SlWriteByte(to_underlying(boat.leg));
		SlWriteUint16(boat.halt);
		SlWriteUint32(boat.out);
		SlWriteUint32(boat.back);
		SlWriteUint16(boat.last_out);
		SlWriteUint16(boat.last_back);
		SlWriteUint32(static_cast<uint32_t>(boat.riders.size()));
		for (const uint32_t peep : boat.riders) SlWriteUint32(peep);
		SlWriteUint32(static_cast<uint32_t>(boat.at_pens.size()));
		for (const uint32_t peep : boat.at_pens) SlWriteUint32(peep);
	}
}

/** Load what #SavePeepCrewBoats saved within the @p bytes left in the chunk. AfterLoadPeeps drops a boat whose vehicle is gone. @return The bytes read. */
static uint64_t LoadPeepCrewBoats(uint64_t bytes)
{
	_peep_world.crew_boats.clear();
	_peep_world.platforms.clear();
	_peep_world.workboats.clear();
	if (bytes < CREW_BOAT_HEADER_BYTES) SlErrorCorrupt("PEEP crew boat length mismatch");
	const uint32_t count = SlReadUint32();
	uint64_t used = CREW_BOAT_HEADER_BYTES;
	for (uint32_t i = 0; i < count; i++) {
		used += CREW_BOAT_BYTES;
		if (bytes < used) SlErrorCorrupt("PEEP crew boat length mismatch");
		const VehicleID id{SlReadUint32()};
		PeepCrewBoat boat;
		boat.platform = IndustryID{SlReadUint16()};
		boat.dock = StationID{SlReadUint16()};
		boat.depot = TileIndex{SlReadUint32()};
		const uint8_t leg = SlReadByte();
		boat.halt = SlReadUint16();
		const uint8_t gone = SlReadByte();
		const uint32_t riders = SlReadUint32();
		used += static_cast<uint64_t>(riders) * 4;
		if (bytes < used) SlErrorCorrupt("PEEP crew boat length mismatch");
		if (leg >= to_underlying(PeepCrewBoatLeg::End) || gone > 1 || !IsValidTile(boat.depot)) SlErrorCorrupt("Invalid peep crew boat");
		boat.leg = static_cast<PeepCrewBoatLeg>(leg);
		boat.gone = gone != 0;
		for (uint32_t r = 0; r < riders; r++) {
			const uint32_t peep = SlReadUint32();
			if (peep >= _peep_world.peeps.size()) SlErrorCorrupt("Invalid peep crew boat rider");
			boat.riders.push_back(peep);
		}
		if (!_peep_world.crew_boats.try_emplace(id, std::move(boat)).second) SlErrorCorrupt("Invalid peep crew boat");
	}
	used += PLATFORM_HEADER_BYTES;
	if (bytes < used) SlErrorCorrupt("PEEP platform length mismatch");
	const uint32_t platforms = SlReadUint32();
	for (uint32_t i = 0; i < platforms; i++) {
		used += PLATFORM_BYTES;
		if (bytes < used) SlErrorCorrupt("PEEP platform length mismatch");
		const IndustryID id{SlReadUint16()};
		PeepPlatform platform;
		platform.dock = StationID{SlReadUint16()};
		platform.owner = CompanyID{SlReadByte()};
		platform.boarded = SlReadUint32();
		platform.left = SlReadUint32();
		platform.food_owed = SlReadUint32();
		platform.hungry_from = SlReadUint32();
		platform.field = SlReadUint16();
		/* A save before #PeepDrill wrote 0 or 1, which read as Short and Full. */
		const uint8_t drill = SlReadByte();
		platform.drill = static_cast<PeepDrill>(drill);
		/* The owner can be a company gone since the last midnight, so the load checks only its range. */
		const bool owner_ok = platform.owner.base() < MAX_COMPANIES || platform.owner == CompanyID::Invalid();
		if (!owner_ok || platform.field > PEEP_PLATFORM_FIELD_ONE || drill > to_underlying(PeepDrill::Part)) SlErrorCorrupt("Invalid peep platform");
		const uint32_t slots = SlReadUint32();
		used += static_cast<uint64_t>(slots) * 4;
		if (bytes < used) SlErrorCorrupt("PEEP platform length mismatch");
		for (uint32_t s = 0; s < slots; s++) {
			const uint32_t peep = SlReadUint32();
			if (peep != PEEP_NONE && peep >= _peep_world.peeps.size()) SlErrorCorrupt("Invalid peep platform slot");
			platform.slots.push_back(peep);
		}
		if (!_peep_world.platforms.try_emplace(id, std::move(platform)).second) SlErrorCorrupt("Invalid peep platform");
	}
	used += WORKBOAT_HEADER_BYTES;
	if (bytes < used) SlErrorCorrupt("PEEP workboat length mismatch");
	const uint32_t workboats = SlReadUint32();
	const auto read_crew = [&](std::vector<uint32_t> &crew) {
		const uint32_t count = SlReadUint32();
		used += static_cast<uint64_t>(count) * 4;
		if (bytes < used) SlErrorCorrupt("PEEP workboat length mismatch");
		for (uint32_t c = 0; c < count; c++) {
			const uint32_t peep = SlReadUint32();
			if (peep >= _peep_world.peeps.size()) SlErrorCorrupt("Invalid peep workboat crew");
			crew.push_back(peep);
		}
	};
	for (uint32_t i = 0; i < workboats; i++) {
		used += WORKBOAT_BYTES;
		if (bytes < used) SlErrorCorrupt("PEEP workboat length mismatch");
		const IndustryID id{SlReadUint16()};
		PeepWorkboat boat;
		boat.vehicle = VehicleID{SlReadUint32()};
		const uint8_t leg = SlReadByte();
		if (leg >= to_underlying(PeepWorkboatLeg::End)) SlErrorCorrupt("Invalid peep workboat");
		boat.leg = static_cast<PeepWorkboatLeg>(leg);
		boat.halt = SlReadUint16();
		boat.out = SlReadUint32();
		boat.back = SlReadUint32();
		boat.last_out = SlReadUint16();
		boat.last_back = SlReadUint16();
		read_crew(boat.riders);
		read_crew(boat.at_pens);
		if (!_peep_world.workboats.try_emplace(id, std::move(boat)).second) SlErrorCorrupt("Invalid peep workboat");
	}
	return used;
}

static constexpr size_t PORT_BOAT_HEADER_BYTES = 4;
static constexpr size_t PORT_BOAT_BYTES = 4 + 4 + 4 + 1 + 1 + 1;
static constexpr size_t ESCORT_HEADER_BYTES = 4;
static constexpr size_t ESCORT_BYTES = 4 + 2 + 4 + 3 * 4 + 2 + 1;

/** Pilot boats and tugs out: the vehicle, its big ship, depot, place, leg and whether its run ended. Then the escorts: the big ship, station, pilot, boats, ticks held and the alone and ready bits. */
static void SavePeepPortBoats()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.port_boats.size()));
	for (const auto &[id, boat] : _peep_world.port_boats) {
		SlWriteUint32(id.base());
		SlWriteUint32(boat.ship.base());
		SlWriteUint32(boat.depot.base());
		SlWriteByte(to_underlying(boat.place));
		SlWriteByte(to_underlying(boat.leg));
		SlWriteByte(boat.gone ? 1 : 0);
	}
	SlWriteUint32(static_cast<uint32_t>(_peep_world.escorts.size()));
	for (const auto &[ship, escort] : _peep_world.escorts) {
		SlWriteUint32(ship.base());
		SlWriteUint16(escort.station.base());
		SlWriteUint32(escort.pilot);
		for (const VehicleID boat : escort.boats) SlWriteUint32(boat.base());
		SlWriteUint16(escort.wait);
		SlWriteByte((escort.alone ? 1 : 0) | (escort.ready ? 2 : 0));
	}
}

/** Load what #SavePeepPortBoats saved within the @p bytes left in the chunk. AfterLoadPeeps drops a boat or escort whose vehicle is gone. @return The bytes read. */
static uint64_t LoadPeepPortBoats(uint64_t bytes)
{
	_peep_world.port_boats.clear();
	_peep_world.escorts.clear();
	if (bytes < PORT_BOAT_HEADER_BYTES) SlErrorCorrupt("PEEP port boat length mismatch");
	const uint32_t boats = SlReadUint32();
	uint64_t used = PORT_BOAT_HEADER_BYTES + static_cast<uint64_t>(boats) * PORT_BOAT_BYTES + ESCORT_HEADER_BYTES;
	if (bytes < used) SlErrorCorrupt("PEEP port boat length mismatch");
	for (uint32_t i = 0; i < boats; i++) {
		const VehicleID id{SlReadUint32()};
		PeepPortBoat boat;
		boat.ship = VehicleID{SlReadUint32()};
		boat.depot = TileIndex{SlReadUint32()};
		const uint8_t place = SlReadByte();
		const uint8_t leg = SlReadByte();
		const uint8_t gone = SlReadByte();
		if (place >= to_underlying(PeepPortBoatPlace::End) || leg >= to_underlying(PeepPortBoatLeg::End) || gone > 1 || !IsValidTile(boat.depot)) SlErrorCorrupt("Invalid peep port boat");
		boat.place = static_cast<PeepPortBoatPlace>(place);
		boat.leg = static_cast<PeepPortBoatLeg>(leg);
		boat.gone = gone != 0;
		if (!_peep_world.port_boats.try_emplace(id, boat).second) SlErrorCorrupt("Invalid peep port boat");
	}
	const uint32_t escorts = SlReadUint32();
	used += static_cast<uint64_t>(escorts) * ESCORT_BYTES;
	if (bytes < used) SlErrorCorrupt("PEEP port boat length mismatch");
	for (uint32_t i = 0; i < escorts; i++) {
		const VehicleID ship{SlReadUint32()};
		PeepEscort escort;
		escort.station = StationID{SlReadUint16()};
		escort.pilot = SlReadUint32();
		for (VehicleID &boat : escort.boats) boat = VehicleID{SlReadUint32()};
		escort.wait = SlReadUint16();
		const uint8_t bits = SlReadByte();
		if (bits > 3 || (escort.pilot != PEEP_NONE && escort.pilot >= _peep_world.peeps.size())) SlErrorCorrupt("Invalid peep escort");
		escort.alone = (bits & 1) != 0;
		escort.ready = (bits & 2) != 0;
		if (!_peep_world.escorts.try_emplace(ship, escort).second) SlErrorCorrupt("Invalid peep escort");
	}
	return used;
}

static constexpr size_t CARS_HEADER_BYTES = 4;
static constexpr size_t CAR_BYTES = 4 + 1 + 4 + 4 + 4 + 2 * 2 + 4 + 2 + 8 + 8;

/** Private cars out: the owner, phase, kerb, end kerb, place, both towns, vehicle, planned ticks, when due and since when. */
static void SavePeepCars()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.cars.size()));
	for (const auto &[peep, car] : _peep_world.cars) {
		SlWriteUint32(peep);
		SlWriteByte(to_underlying(car.phase));
		SlWriteUint32(car.kerb.base());
		SlWriteUint32(car.to.base());
		SlWriteUint32(car.place.base());
		for (const TownID town : car.towns) SlWriteUint16(town.base());
		SlWriteUint32(car.vehicle.base());
		SlWriteUint16(car.drive);
		SlWriteUint64(car.ready);
		SlWriteUint64(car.since);
	}
}

/** Load what #SavePeepCars saved within the @p bytes left in the chunk. AfterLoadPeepCars loses a car whose vehicle is gone. @return The bytes read. */
static uint64_t LoadPeepCars(uint64_t bytes)
{
	if (bytes < CARS_HEADER_BYTES) SlErrorCorrupt("PEEP car length mismatch");
	const uint32_t cars = SlReadUint32();
	const uint64_t used = CARS_HEADER_BYTES + static_cast<uint64_t>(cars) * CAR_BYTES;
	if (bytes < used) SlErrorCorrupt("PEEP car length mismatch");
	for (uint32_t i = 0; i < cars; i++) {
		const uint32_t peep = SlReadUint32();
		const uint8_t phase = SlReadByte();
		PeepCar car;
		car.kerb = TileIndex{SlReadUint32()};
		car.to = TileIndex{SlReadUint32()};
		car.place = TileIndex{SlReadUint32()};
		for (TownID &town : car.towns) town = TownID{SlReadUint16()};
		car.vehicle = VehicleID{SlReadUint32()};
		car.drive = SlReadUint16();
		car.ready = SlReadUint64();
		car.since = SlReadUint64();
		if (phase >= to_underlying(PeepCarPhase::End) || peep >= _peep_world.peeps.size() || !IsValidTile(car.kerb)) SlErrorCorrupt("Invalid peep car");
		car.phase = static_cast<PeepCarPhase>(phase);
		const bool under_way = car.phase == PeepCarPhase::Waiting || car.phase == PeepCarPhase::Driving;
		const bool in_car = under_way || car.phase == PeepCarPhase::Lost;
		const PeepState state = _peep_world.peeps[peep].state;
		if (in_car != (state == PeepState::InCar) || state == PeepState::Free || state == PeepState::Home) SlErrorCorrupt("Peep car out without its owner");
		if (under_way && !IsValidTile(car.to)) SlErrorCorrupt("Peep car bound nowhere");
		if (!_peep_world.cars.try_emplace(peep, car).second) SlErrorCorrupt("Invalid peep car");
	}
	for (uint32_t peep = 0; peep < _peep_world.peeps.size(); peep++) {
		if (_peep_world.peeps[peep].state == PeepState::InCar && !_peep_world.cars.contains(peep)) SlErrorCorrupt("Peep in a car that is not out");
	}
	return used;
}

static constexpr size_t SUPPLIERS_OFF_HEADER_BYTES = 4;
static constexpr size_t SUPPLIER_OFF_BYTES = 2 + 1 + 2;

static void SaveSuppliersOff()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.suppliers_off.size()));
	for (const auto &[station, cargo, industry] : _peep_world.suppliers_off) {
		SlWriteUint16(station.base());
		SlWriteByte(cargo);
		SlWriteUint16(industry.base());
	}
}

/** Load what #SaveSuppliersOff saved within the @p bytes left in the chunk, and check that every station's built-for industry stands. @return The bytes read. */
static uint64_t LoadSuppliersOff(uint64_t bytes)
{
	_peep_world.suppliers_off.clear();
	for (const Station *st : Station::Iterate()) {
		if (st->built_for != IndustryID::Invalid() && !Industry::IsValidID(st->built_for)) SlErrorCorrupt("Invalid station built-for industry");
	}
	if (bytes < SUPPLIERS_OFF_HEADER_BYTES) SlErrorCorrupt("PEEP supplier switch length mismatch");
	const uint32_t count = SlReadUint32();
	const uint64_t used = SUPPLIERS_OFF_HEADER_BYTES + static_cast<uint64_t>(count) * SUPPLIER_OFF_BYTES;
	if (bytes < used) SlErrorCorrupt("PEEP supplier switch length mismatch");
	for (uint32_t i = 0; i < count; i++) {
		const StationID station{SlReadUint16()};
		const CargoType cargo{SlReadByte()};
		const IndustryID industry{SlReadUint16()};
		if (cargo >= NUM_CARGO || !Station::IsValidID(station) || !Industry::IsValidID(industry)) SlErrorCorrupt("Invalid peep supplier switch");
		_peep_world.suppliers_off.insert({station, cargo, industry});
	}
	return used;
}

static constexpr size_t FREIGHT_BOOK_HEADER_BYTES = 5 * 4;
static constexpr size_t FREIGHT_PLAN_BYTES = 4 + 1 + 1 + 1 + 8 + 4 + 4 * 2;
static constexpr size_t FREIGHT_BUYER_BYTES = 1 + 1 + 1 + 4;
static constexpr size_t FREIGHT_SHARE_BYTES = FREIGHT_BUYER_BYTES + 4;
static constexpr size_t FREIGHT_SHORT_BUYER_BYTES = FREIGHT_BUYER_BYTES + 1;
static constexpr size_t FREIGHT_CLAIM_BYTES = 1 + 1 + 4 + 2 + 4;
static constexpr size_t FREIGHT_FETCH_BYTES = 2;
static constexpr size_t FREIGHT_RUN_BYTES = 2 + 1 + 8;

/** How many list records a freight plan holds, or every plan together. */
struct FreightPlanCounts {
	uint32_t shares = 0;
	uint32_t claims = 0;
	uint32_t fetches = 0;
	uint32_t buyers = 0;

	uint64_t Bytes() const
	{
		return static_cast<uint64_t>(this->shares) * FREIGHT_SHARE_BYTES + static_cast<uint64_t>(this->claims) * FREIGHT_CLAIM_BYTES +
				static_cast<uint64_t>(this->fetches) * FREIGHT_FETCH_BYTES + static_cast<uint64_t>(this->buyers) * FREIGHT_SHORT_BUYER_BYTES;
	}
};

static void SaveFreightBuyer(const FreightBuyer &buyer)
{
	SlWriteByte(to_underlying(buyer.kind));
	SlWriteByte(buyer.cargo);
	SlWriteByte(buyer.company.base());
	SlWriteUint32(buyer.place);
}

/** A buyer may have closed since the plan was written, so its place is not checked. */
static FreightBuyer LoadFreightBuyer()
{
	FreightBuyer buyer;
	const uint8_t kind = SlReadByte();
	buyer.kind = static_cast<FreightBuyerKind>(kind);
	buyer.cargo = CargoType{SlReadByte()};
	buyer.company = CompanyID{SlReadByte()};
	buyer.place = SlReadUint32();
	if (kind >= to_underlying(FreightBuyerKind::End) || buyer.cargo >= NUM_CARGO) SlErrorCorrupt("Invalid freight buyer");
	return buyer;
}

/** Every vehicle's freight plans and when each cargo last left each stop. The sums of the plans are worked out again on load. */
static void SaveFreightBook()
{
	const FreightBook &book = _peep_world.freight;
	FreightPlanCounts total;
	for (const auto &[key, plan] : book.plans) {
		total.shares += static_cast<uint32_t>(plan.shares.size());
		total.claims += static_cast<uint32_t>(plan.claims.size());
		total.fetches += static_cast<uint32_t>(plan.fetches.size());
		total.buyers += static_cast<uint32_t>(plan.short_buyers.size());
	}
	SlWriteUint32(static_cast<uint32_t>(book.plans.size()));
	SlWriteUint32(total.shares);
	SlWriteUint32(total.claims);
	SlWriteUint32(total.fetches);
	SlWriteUint32(total.buyers);
	for (const auto &[key, plan] : book.plans) {
		SlWriteUint32(key.first.base());
		SlWriteByte(key.second);
		SlWriteByte(plan.company.base());
		SlWriteByte((plan.waiting ? 1 : 0) | (plan.refused ? 2 : 0));
		SlWriteUint64(plan.since);
		SlWriteUint32(plan.short_units);
		SlWriteUint16(static_cast<uint16_t>(plan.shares.size()));
		SlWriteUint16(static_cast<uint16_t>(plan.claims.size()));
		SlWriteUint16(static_cast<uint16_t>(plan.fetches.size()));
		SlWriteUint16(static_cast<uint16_t>(plan.short_buyers.size()));
		for (const auto &[buyer, units] : plan.shares) {
			SaveFreightBuyer(buyer);
			SlWriteUint32(units);
		}
		for (const auto &[pool, units] : plan.claims) {
			SlWriteByte(to_underlying(pool.kind));
			SlWriteByte(pool.cargo);
			SlWriteUint32(pool.place);
			SlWriteUint16(pool.next.base());
			SlWriteUint32(units);
		}
		for (StationID station : plan.fetches) SlWriteUint16(station.base());
		for (const FreightShortBuyer &wanted : plan.short_buyers) {
			SaveFreightBuyer(wanted.buyer);
			SlWriteByte(wanted.further_on ? 1 : 0);
		}
	}
	SlWriteUint32(static_cast<uint32_t>(book.last_run.size()));
	for (const auto &[key, tick] : book.last_run) {
		SlWriteUint16(key.first.base());
		SlWriteByte(key.second);
		SlWriteUint64(tick);
	}
}

/** Load what #SaveFreightBook saved within the @p bytes left in the chunk. @return The bytes read. */
static uint64_t LoadFreightBook(uint64_t bytes)
{
	FreightBook &book = _peep_world.freight;
	if (bytes < FREIGHT_BOOK_HEADER_BYTES) SlErrorCorrupt("PEEP freight book length mismatch");
	const uint32_t plans = SlReadUint32();
	FreightPlanCounts total;
	total.shares = SlReadUint32();
	total.claims = SlReadUint32();
	total.fetches = SlReadUint32();
	total.buyers = SlReadUint32();
	uint64_t used = FREIGHT_BOOK_HEADER_BYTES + static_cast<uint64_t>(plans) * FREIGHT_PLAN_BYTES + total.Bytes() + 4;
	if (bytes < used) SlErrorCorrupt("PEEP freight book length mismatch");
	for (uint32_t i = 0; i < plans; i++) {
		const VehicleID vehicle{SlReadUint32()};
		const CargoType cargo{SlReadByte()};
		FreightPlan plan;
		plan.company = CompanyID{SlReadByte()};
		const uint8_t state = SlReadByte();
		plan.waiting = (state & 1) != 0;
		plan.refused = (state & 2) != 0;
		plan.since = SlReadUint64();
		plan.short_units = SlReadUint32();
		FreightPlanCounts counts;
		counts.shares = SlReadUint16();
		counts.claims = SlReadUint16();
		counts.fetches = SlReadUint16();
		counts.buyers = SlReadUint16();
		if (!Vehicle::IsValidID(vehicle) || cargo >= NUM_CARGO || plan.since > _scaled_tick_counter || book.Find(vehicle, cargo) != nullptr) SlErrorCorrupt("Invalid freight plan");
		if (counts.shares > total.shares || counts.claims > total.claims || counts.fetches > total.fetches || counts.buyers > total.buyers) SlErrorCorrupt("Invalid freight plan size");
		total.shares -= counts.shares;
		total.claims -= counts.claims;
		total.fetches -= counts.fetches;
		total.buyers -= counts.buyers;
		for (uint32_t share = 0; share < counts.shares; share++) {
			const FreightBuyer buyer = LoadFreightBuyer();
			plan.shares.emplace_back(buyer, SlReadUint32());
		}
		for (uint32_t claim = 0; claim < counts.claims; claim++) {
			const uint8_t kind = SlReadByte();
			FreightPool pool;
			pool.kind = static_cast<FreightPoolKind>(kind);
			pool.cargo = CargoType{SlReadByte()};
			pool.place = SlReadUint32();
			pool.next = StationID{SlReadUint16()};
			if (kind >= to_underlying(FreightPoolKind::End) || pool.cargo >= NUM_CARGO) SlErrorCorrupt("Invalid freight claim");
			plan.claims.emplace_back(pool, SlReadUint32());
		}
		for (uint32_t fetch = 0; fetch < counts.fetches; fetch++) plan.fetches.push_back(StationID{SlReadUint16()});
		for (uint32_t i = 0; i < counts.buyers; i++) {
			const FreightBuyer buyer = LoadFreightBuyer();
			plan.short_buyers.push_back({buyer, SlReadByte() != 0});
		}
		book.Set(vehicle, cargo, std::move(plan));
	}
	const uint32_t runs = SlReadUint32();
	used += static_cast<uint64_t>(runs) * FREIGHT_RUN_BYTES;
	if (total.Bytes() != 0 || bytes < used) SlErrorCorrupt("PEEP freight book length mismatch");
	for (uint32_t i = 0; i < runs; i++) {
		const StationID station{SlReadUint16()};
		const CargoType cargo{SlReadByte()};
		const uint64_t tick = SlReadUint64();
		if (cargo >= NUM_CARGO || tick > _scaled_tick_counter) SlErrorCorrupt("Invalid freight run");
		book.last_run[std::make_pair(station, cargo)] = tick;
	}
	return used;
}

/** A saved freight wait: vehicle, state and when it came to it. */
static constexpr size_t FREIGHT_WAIT_BYTES = 4 + 1 + 8;

/** Where each freight vehicle without a line is on its wait for a call. */
static void SaveFreightWaits()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.freight_waits.size()));
	for (const auto &[vehicle, wait] : _peep_world.freight_waits) {
		SlWriteUint32(vehicle.base());
		SlWriteByte(to_underlying(wait.state));
		SlWriteUint64(wait.since);
	}
}

/** Load what #SaveFreightWaits saved within the @p bytes left in the chunk. @return The bytes read. */
static uint64_t LoadFreightWaits(uint64_t bytes)
{
	if (bytes < 4) SlErrorCorrupt("PEEP freight wait length mismatch");
	const uint32_t count = SlReadUint32();
	const uint64_t used = 4 + static_cast<uint64_t>(count) * FREIGHT_WAIT_BYTES;
	if (bytes < used) SlErrorCorrupt("PEEP freight wait length mismatch");
	for (uint32_t i = 0; i < count; i++) {
		const VehicleID vehicle{SlReadUint32()};
		const uint8_t state = SlReadByte();
		const ScaledTickCounter since = SlReadUint64();
		if (!Vehicle::IsValidID(vehicle) || state >= to_underlying(FreightWaitState::End) || since > _scaled_tick_counter) SlErrorCorrupt("Invalid freight wait");
		_peep_world.freight_waits[vehicle] = {static_cast<FreightWaitState>(state), since};
	}
	return used;
}

static void SaveWareShelves()
{
	SlWriteUint32(static_cast<uint32_t>(_peep_world.ware_shelves.size()));
	for (const auto &[key, shelf] : _peep_world.ware_shelves) {
		SlWriteUint32(key.first.base());
		SlWriteByte(to_underlying(key.second));
		SlWriteUint32(shelf.stock);
		SlWriteUint32(shelf.use);
		SlWriteUint32(shelf.sales);
		SlWriteUint32(shelf.sold);
		for (const uint32_t age : shelf.ages) SlWriteUint32(age);
		SlWriteByte(shelf.closed ? 1 : 0);
	}
}

/**
 * Load the shelves of the stores with no shopping trip yet from the @p bytes left in the chunk, and return how many they took.
 * AfterLoadPeeps drops a shelf at no store keeping its ware under the loaded NewGRFs.
 */
static uint64_t LoadWareShelves(uint64_t bytes)
{
	if (bytes < WARE_HEADER_BYTES) SlErrorCorrupt("PEEP ware shelf length mismatch");
	const uint32_t count = SlReadUint32();
	const uint64_t wares_bytes = WARE_HEADER_BYTES + static_cast<uint64_t>(count) * WARE_SHELF_BYTES;
	if (bytes < wares_bytes) SlErrorCorrupt("PEEP ware shelf length mismatch");
	for (uint32_t i = 0; i < count; i++) {
		const TileIndex tile{SlReadUint32()};
		const uint8_t ware = SlReadByte();
		PeepShelfStock shelf;
		shelf.stock = SlReadUint32();
		shelf.use = SlReadUint32();
		shelf.sales = SlReadUint32();
		shelf.sold = SlReadUint32();
		uint64_t aged = 0;
		for (uint32_t &age : shelf.ages) {
			age = SlReadUint32();
			aged += age;
		}
		const uint8_t closed = SlReadByte();
		shelf.closed = closed != 0;
		if (tile.base() >= Map::Size() || ware >= PEEP_WARES || aged > shelf.stock || closed > 1) SlErrorCorrupt("Invalid peep ware shelf");
		if (!_peep_world.ware_shelves.try_emplace({tile, static_cast<PeepWare>(ware)}, shelf).second) SlErrorCorrupt("Invalid peep ware shelf");
	}
	return wares_bytes;
}

/** Whether @p place is nowhere, a station that exists, or a block's north tile on the map, as #PeepMissPlace makes them. */
static bool IsMissPlaceValid(PeepMissPlace place)
{
	if (place.IsNowhere()) return true;
	if (place.IsStop()) return Station::IsValidID(place.GetStop()) && PeepMissPlace::Stop(place.GetStop()) == place;
	const TileIndex tile = place.GetBlock();
	return tile.base() < Map::Size() && PeepMissPlace::Block(tile) == place;
}

/**
 * Load the town moods, the rides missed and the visitor counts from the @p bytes left in the chunk, and return how many they took.
 */
static uint64_t LoadPeepMood(uint64_t bytes)
{
	const uint32_t moods = SlReadUint32();
	const uint32_t misses = SlReadUint32();
	const uint32_t visitors = SlReadUint32();
	const uint32_t visitors_next = SlReadUint32();
	const uint64_t mood_bytes = MOOD_HEADER_BYTES + static_cast<uint64_t>(moods) * MOOD_BYTES + static_cast<uint64_t>(misses) * MISS_BYTES +
			(static_cast<uint64_t>(visitors) + visitors_next) * VISITORS_BYTES;
	if (bytes < mood_bytes) SlErrorCorrupt("PEEP mood length mismatch");
	for (uint32_t i = 0; i < moods; i++) {
		const TownID town{SlReadUint16()};
		TownMood mood;
		bool valid = Town::IsValidID(town) && !_peep_world.moods.contains(town);
		for (uint kind = 0; kind < PEEP_RIDE_KINDS; kind++) {
			mood.wanted[kind] = SlReadUint32();
			mood.met[kind] = SlReadUint32();
			valid &= mood.met[kind] <= mood.wanted[kind];
		}
		mood.shop_rides = SlReadUint32();
		mood.food_trips = SlReadUint32();
		mood.goods_meal_rides = SlReadUint32();
		mood.clinic_rides = SlReadUint32();
		if (!valid) SlErrorCorrupt("Invalid peep town mood");
		_peep_world.moods[town] = mood;
	}
	for (uint32_t i = 0; i < misses; i++) {
		const TownID town{SlReadUint16()};
		const uint8_t kind = SlReadByte();
		const uint8_t miss = SlReadByte();
		const TownID subject{SlReadUint16()};
		const PeepMissPlace from{SlReadUint32()};
		const PeepMissPlace to{SlReadUint32()};
		const uint32_t amount = SlReadUint32();
		const bool where_valid = IsMissPlaceValid(from) && IsMissPlaceValid(to) && (!from.IsNowhere() || to.IsNowhere());
		if (!Town::IsValidID(town) || kind >= PEEP_MISS_KINDS || miss >= to_underlying(PeepMiss::End) || (subject != TownID::Invalid() && !Town::IsValidID(subject)) || amount == 0 || !where_valid) {
			SlErrorCorrupt("Invalid peep missed ride");
		}
		const PeepMissKey key{town, static_cast<PeepRideKind>(kind), static_cast<PeepMiss>(miss), subject, from, to};
		if (_peep_world.misses.contains(key)) SlErrorCorrupt("Invalid peep missed ride");
		_peep_world.misses[key] = amount;
	}
	LoadTownVisitors(_peep_world.visitors, visitors);
	LoadTownVisitors(_peep_world.visitors_next, visitors_next);
	return mood_bytes;
}

static void SaveLeisureOrigins(const LeisureOrigins &origins)
{
	for (const auto &[station, outings] : origins) {
		SlWriteUint16(station.base());
		SlWriteUint32(outings);
	}
}

static void LoadLeisureOrigins(LeisureOrigins &origins, uint32_t count)
{
	origins.clear();
	for (uint32_t i = 0; i < count; i++) {
		const StationID station{SlReadUint16()};
		origins[station] = SlReadUint32();
	}
}

static void SaveFamilyOrigins(const FamilyOrigins &origins)
{
	for (const auto &[key, visits] : origins) {
		SlWriteUint16(key.first.base());
		SlWriteUint16(key.second.base());
		SlWriteUint32(visits);
	}
}

static void LoadFamilyOrigins(FamilyOrigins &origins, uint32_t count)
{
	origins.clear();
	for (uint32_t i = 0; i < count; i++) {
		const StationID station{SlReadUint16()};
		const TownID town{SlReadUint16()};
		if (!Town::IsValidID(town)) SlErrorCorrupt("Peep family visits to a missing town");
		origins[{station, town}] = SlReadUint32();
	}
}

static uint32_t CountFamilyChoices()
{
	uint32_t choices = 0;
	for (const auto &[station, table] : _peep_world.family_tables) choices += static_cast<uint32_t>(table.size());
	return choices;
}

/** Load the family visit counts and tables from the @p bytes left in the chunk, and return how many they took. */
static uint64_t LoadPeepFamily(uint64_t bytes)
{
	const uint32_t origins = SlReadUint32();
	const uint32_t origins_next = SlReadUint32();
	const uint32_t tables = SlReadUint32();
	const uint32_t choices = SlReadUint32();
	const uint64_t family_bytes = FAMILY_HEADER_BYTES + (static_cast<uint64_t>(origins) + origins_next) * FAMILY_ORIGIN_BYTES + static_cast<uint64_t>(tables) * FAMILY_TABLE_BYTES +
			static_cast<uint64_t>(choices) * FAMILY_CHOICE_BYTES;
	if (bytes < family_bytes) SlErrorCorrupt("PEEP family length mismatch");
	LoadFamilyOrigins(_peep_world.family, origins);
	LoadFamilyOrigins(_peep_world.family_next, origins_next);
	uint32_t choices_read = 0;
	for (uint32_t i = 0; i < tables; i++) {
		const StationID station{SlReadUint16()};
		const uint32_t size = SlReadUint32();
		if (size == 0 || size > choices - choices_read || _peep_world.family_tables.contains(station)) SlErrorCorrupt("Invalid peep family table");
		choices_read += size;
		std::vector<FamilyChoice> &table = _peep_world.family_tables[station];
		/* A draw adds up the weights of one town's choices in 32 bits. */
		btree::btree_map<TownID, uint64_t> town_totals;
		for (uint32_t j = 0; j < size; j++) {
			FamilyChoice &choice = table.emplace_back();
			choice.town = TownID{SlReadUint16()};
			choice.station = StationID{SlReadUint16()};
			choice.weight = SlReadUint32();
			choice.ride_ticks = SlReadUint32();
			const uint64_t town_total = town_totals[choice.town] += choice.weight;
			if (!Town::IsValidID(choice.town) || choice.weight == 0 || town_total > UINT32_MAX || choice.ride_ticks > 2 * PEEP_TOUR_MAX_RIDE_TICKS) SlErrorCorrupt("Invalid peep family choice");
		}
	}
	if (choices_read != choices) SlErrorCorrupt("Peep family choices missing");
	return family_bytes;
}

static uint32_t CountLeisureChoices()
{
	uint32_t choices = 0;
	for (const auto &[station, table] : _peep_world.leisure_tables) choices += static_cast<uint32_t>(table.size());
	return choices;
}

static void SaveCommuteMatrix(const CommuteMatrix &matrix)
{
	for (const auto &[stations, peeps] : matrix) {
		SlWriteUint16(stations.first.base());
		SlWriteUint16(stations.second.base());
		SlWriteUint32(peeps);
	}
}

static void LoadCommuteMatrix(CommuteMatrix &matrix, uint32_t count)
{
	matrix.clear();
	for (uint32_t i = 0; i < count; i++) {
		const StationID home{SlReadUint16()};
		const StationID work{SlReadUint16()};
		matrix[{home, work}] = SlReadUint32();
	}
}

static uint32_t CountReachGroups()
{
	return static_cast<uint32_t>(std::ranges::count_if(_peep_world.reach_groups, [](uint32_t group) { return group != NO_REACH_GROUP; }));
}

static uint32_t CountLedgerRiders()
{
	uint32_t riders = 0;
	for (const auto &[trip, trip_riders] : _peep_world.ledger) riders += trip_riders.Count();
	return riders;
}

/* Event times are stored relative to a base tick, so they fit in 32 bits. */
static void SavePeepBlocks()
{
	const std::vector<Peep> &peeps = _peep_world.peeps;
	const ScaledTickCounter base_tick = _scaled_tick_counter;
	const uint32_t reach_groups = CountReachGroups();
	const uint32_t ledger_riders = CountLedgerRiders();
	const auto &group_jobs = _peep_world.group_jobs;
	const uint32_t leisure_choices = CountLeisureChoices();
	const uint32_t family_choices = CountFamilyChoices();
	SlWriteUint32(static_cast<uint32_t>(peeps.size()));
	SlWriteUint64(base_tick);
	SlWriteUint32(_peep_world.random.state[0]);
	SlWriteUint32(_peep_world.random.state[1]);
	SlWriteByte(_peep_world.populated ? 1 : 0);
	for (const Peep &peep : peeps) {
		SlWriteUint32(!IsPeepOffSchedule(peep.state) ? static_cast<uint32_t>(peep.next_event - base_tick) : 0);
		SlWriteUint32(peep.home.base());
		SlWriteUint32(peep.work.base());
		SlWriteUint32(peep.target.base());
		SlWriteUint32(peep.place.base());
		SlWriteUint16(peep.family.base());
		SlWriteUint16(peep.board_at.base());
		SlWriteByte(to_underlying(peep.state));
		SlWriteByte(peep.happiness);
		SlWriteByte(peep.stranded_days);
		SlWriteByte(peep.skipped_days);
		SlWriteByte(peep.last_carrier.base());
		SlWriteByte(peep.seeks_work ? 1 : 0);
		SlWriteByte(to_underlying(peep.purpose));
		SlWriteByte(peep.habit);
		SlWriteByte(peep.night_owl ? 1 : 0);
		SlWriteByte((peep.night_shift ? 1 : 0) | (peep.driver ? PEEP_DRIVER_BIT : 0) | (peep.moved ? PEEP_MOVED_BIT : 0));
		SlWriteByte(peep.appetite);
		SlWriteByte(peep.family_visit ? 1 : 0);
		SlWriteByte(peep.checks_rides ? 1 : 0);
		SlWriteByte(peep.commute);
		SlWriteByte(peep.age);
		SlWriteByte(peep.starting ? 1 : 0);
	}
	SlWriteUint32(_peep_world.commute_cursor);
	SlWriteUint32(static_cast<uint32_t>(_peep_world.commutes.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.commutes_next.size()));
	SlWriteUint32(reach_groups);
	SlWriteUint32(static_cast<uint32_t>(group_jobs.size()));
	SaveCommuteMatrix(_peep_world.commutes);
	SaveCommuteMatrix(_peep_world.commutes_next);
	for (uint32_t station = 0; station < _peep_world.reach_groups.size(); station++) {
		const uint32_t group = _peep_world.reach_groups[station];
		if (group == NO_REACH_GROUP) continue;
		SlWriteUint16(static_cast<uint16_t>(station));
		SlWriteUint32(group);
		SlWriteUint16(_peep_world.reach_towns[station].base());
	}
	for (const auto &[group, tile] : group_jobs) {
		SlWriteUint32(group);
		SlWriteUint32(tile.base());
	}
	SlWriteUint32(static_cast<uint32_t>(_peep_world.ledger.size()));
	SlWriteUint32(ledger_riders);
	for (const auto &[trip, riders] : _peep_world.ledger) {
		SlWriteUint16(trip.from.base());
		SlWriteUint16(trip.to.base());
		SlWriteUint32(riders.Count());
		for (uint32_t i = riders.head; i < riders.peeps.size(); i++) SlWriteUint32(riders.peeps[i]);
	}
	SlWriteUint32(static_cast<uint32_t>(_peep_world.leisure.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.leisure_next.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.leisure_tables.size()));
	SlWriteUint32(leisure_choices);
	SaveLeisureOrigins(_peep_world.leisure);
	SaveLeisureOrigins(_peep_world.leisure_next);
	for (const auto &[station, table] : _peep_world.leisure_tables) {
		SlWriteUint16(station.base());
		SlWriteUint32(static_cast<uint32_t>(table.size()));
		for (const LeisureChoice &choice : table) {
			SlWriteUint16(choice.station.base());
			SlWriteUint32(choice.weight);
			SlWriteUint32(choice.ride_ticks);
		}
	}
	SlWriteUint32(static_cast<uint32_t>(_peep_world.family.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.family_next.size()));
	SlWriteUint32(static_cast<uint32_t>(_peep_world.family_tables.size()));
	SlWriteUint32(family_choices);
	SaveFamilyOrigins(_peep_world.family);
	SaveFamilyOrigins(_peep_world.family_next);
	for (const auto &[station, table] : _peep_world.family_tables) {
		SlWriteUint16(station.base());
		SlWriteUint32(static_cast<uint32_t>(table.size()));
		for (const FamilyChoice &choice : table) {
			SlWriteUint16(choice.town.base());
			SlWriteUint16(choice.station.base());
			SlWriteUint32(choice.weight);
			SlWriteUint32(choice.ride_ticks);
		}
	}
	SavePeepTour();
	SavePeepMood();
	SaveStrandingDebts();
	SavePeepCrews();
	SlWriteUint32(static_cast<uint32_t>(_peep_world.empty_homes.size()));
	for (const auto &[tile, home] : _peep_world.empty_homes) {
		SlWriteUint32(tile.base());
		SlWriteByte(home.days);
		SlWriteByte(home.power ? 1 : 0);
	}
	SavePeepStores();
	SlWriteUint32(static_cast<uint32_t>(_peep_world.shop_demand.size()));
	SaveCommuteMatrix(_peep_world.shop_demand);
	SaveCompanyShares();
	SaveWareShelves();
	SavePeepPower();
	SaveGroceryParts();
	SaveBuildingSites();
	SaveContainers();
	SaveCorridors();
	SaveDepotJobs();
	SaveStationJobs();
	SaveCompanyMarks();
	SaveIndustryOrders();
	SaveHeldJobs();
	SaveWaits();
	SaveLinkedRates();
	SaveRosters();
	SaveStationTraffic();
	SaveDrivers();
	SavePeepVans();
	SaveCouncils();
	SaveVehicleFuel();
	SavePeepErrands();
	SavePeepRestaurants();
	SaveSentHomes();
	SavePeepCrewBoats();
	SavePeepPortBoats();
	SaveSuppliersOff();
	SaveFreightBook();
	SaveFreightWaits();
	SavePeepCars();
}

static void Save_PEEP()
{
	SlAutolength(SavePeepBlocks);
}

/** Load one peep's record, saved at @p base_tick. */
static void LoadPeepRecord(Peep &peep, ScaledTickCounter base_tick)
{
	const uint32_t delay = SlReadUint32();
	peep.home = TileIndex{SlReadUint32()};
	peep.work = TileIndex{SlReadUint32()};
	peep.target = TileIndex{SlReadUint32()};
	peep.place = TileIndex{SlReadUint32()};
	peep.family = TownID{SlReadUint16()};
	peep.board_at = StationID{SlReadUint16()};
	const uint8_t state = SlReadByte();
	peep.happiness = SlReadByte();
	peep.stranded_days = std::min(SlReadByte(), PEEP_DAYS_COUNTED);
	peep.skipped_days = std::min(SlReadByte(), PEEP_DAYS_COUNTED);
	peep.last_carrier = Owner{SlReadByte()};
	peep.seeks_work = SlReadByte() != 0;
	const uint8_t purpose = SlReadByte();
	const uint8_t habit = SlReadByte();
	peep.night_owl = SlReadByte() != 0;
	const uint8_t night = SlReadByte();
	peep.night_shift = (night & 1) != 0;
	peep.driver = (night & PEEP_DRIVER_BIT) != 0;
	peep.moved = (night & PEEP_MOVED_BIT) != 0;
	const uint8_t appetite = SlReadByte();
	peep.family_visit = SlReadByte() != 0;
	peep.checks_rides = SlReadByte() != 0;
	peep.commute = SlReadByte();
	const uint8_t age = SlReadByte();
	peep.starting = SlReadByte() != 0;

	if (state >= to_underlying(PeepState::End)) SlErrorCorrupt("Invalid peep state");
	if (purpose >= to_underlying(PeepPurpose::End)) SlErrorCorrupt("Invalid peep purpose");
	if (habit >= to_underlying(PeepHabit::End)) SlErrorCorrupt("Invalid peep habit");
	if (appetite >= PEEP_APPETITES) SlErrorCorrupt("Invalid peep appetite");
	if (age >= to_underlying(PeepAge::End)) SlErrorCorrupt("Invalid peep age");
	if (purpose == to_underlying(PeepPurpose::Bar) && age != to_underlying(PeepAge::Retired)) SlErrorCorrupt("Invalid peep bar visit");
	if (peep.commute > 2 * PEEP_WALK_TILES && peep.commute < PEEP_COMMUTE_RIDE) SlErrorCorrupt("Invalid peep commute");
	peep.appetite = appetite;
	peep.purpose = static_cast<PeepPurpose>(purpose);
	peep.habit = habit;
	peep.age = age;
	peep.state = static_cast<PeepState>(state);
	/* A console save runs mid-tick, before the peeps due that tick, and a loaded game resumes at the next tick. */
	peep.next_event = base_tick + std::max<uint32_t>(delay, 1);
	peep.next_resident = PEEP_NONE;
	peep.next_worker = PEEP_NONE;
	if (peep.state == PeepState::Free) {
		/* Passes over all slots read these, so a free slot names nothing. */
		peep.home = INVALID_TILE;
		peep.work = INVALID_TILE;
		peep.target = INVALID_TILE;
		peep.place = INVALID_TILE;
		peep.family = TownID::Invalid();
		peep.board_at = StationID::Invalid();
		peep.seeks_work = false;
		peep.night_owl = false;
		peep.night_shift = false;
		peep.family_visit = false;
		peep.starting = false;
		peep.purpose = PeepPurpose::Work;
		peep.commute = PEEP_COMMUTE_UNSET;
		return;
	}

	const bool off_schedule = IsPeepOffSchedule(peep.state);
	if (!off_schedule && delay >= PEEP_WHEEL_SIZE) SlErrorCorrupt("Peep event outside the schedule horizon");
	if (!OnMapOrInvalid(peep.home) || !OnMapOrInvalid(peep.work) || !OnMapOrInvalid(peep.target) || !OnMapOrInvalid(peep.place)) SlErrorCorrupt("Peep place outside the map");
	/* Only these have no home: a peep riding when its home was removed, a driver that keeps its job until off its vehicle (#MoveOut), and a peep
	 * at work, off its vehicle, that leaves the map at its next wake. */
	const bool aboard = off_schedule && peep.state != PeepState::InCar;
	const bool leaving = peep.state != PeepState::InCar && (peep.driver || peep.state == PeepState::AtWork || (aboard && peep.work == INVALID_TILE));
	if (peep.home == INVALID_TILE && !leaving) SlErrorCorrupt("Peep without a home");
	const bool travelling = IsPeepUnderway(peep.state) || peep.state == PeepState::Stranded || peep.state == PeepState::Driven;
	if (travelling && peep.target == INVALID_TILE) SlErrorCorrupt("Travelling peep without a target");
	const bool placed = peep.state == PeepState::Stranded || peep.state == PeepState::ToStation || peep.state == PeepState::AtWork || peep.state == PeepState::Visiting ||
			peep.state == PeepState::Away;
	if (placed && peep.place == INVALID_TILE) SlErrorCorrupt("Peep without a place");
	if (peep.night_shift && peep.work == INVALID_TILE) SlErrorCorrupt("Night worker without a job");
	if (peep.starting && peep.work == INVALID_TILE) SlErrorCorrupt("Peep starting without a job");
	if (peep.commute != PEEP_COMMUTE_UNSET && peep.work == INVALID_TILE) SlErrorCorrupt("Peep commute without a job");
	if (peep.purpose == PeepPurpose::Family && peep.state != PeepState::Home) SlErrorCorrupt("Peep away before its family trip");
	const bool out_for_lunch = peep.state == PeepState::Walking || peep.state == PeepState::Visiting;
	if (peep.purpose == PeepPurpose::Lunch && (peep.work == INVALID_TILE || peep.night_shift || !out_for_lunch)) SlErrorCorrupt("Peep out for lunch without a day job");
	if (peep.family != TownID::Invalid() && !Town::IsValidID(peep.family)) SlErrorCorrupt("Peep family in a missing town");
	if (peep.Age() != PeepAge::Adult && (peep.work != INVALID_TILE || peep.seeks_work || peep.night_owl)) SlErrorCorrupt("Kid, retiree or student with a job");
	if (peep.purpose == PeepPurpose::School && peep.Age() != PeepAge::Kid && peep.Age() != PeepAge::Student) SlErrorCorrupt("Peep in class who is no kid or student");
	if (peep.purpose == PeepPurpose::Escort && (peep.state != PeepState::Walking || peep.night_shift)) SlErrorCorrupt("Peep walking a kid to school off a day's walk");
	if (peep.purpose == PeepPurpose::Retry && (peep.state != PeepState::Home || peep.Age() != PeepAge::Adult || peep.night_shift)) SlErrorCorrupt("Peep looking again for a ride to work while out");
	const bool van_state = peep.state == PeepState::Home || peep.state == PeepState::Walking || peep.state == PeepState::AtWork || peep.state == PeepState::InVan;
	const bool van_wrong = peep.purpose == PeepPurpose::Van ? !van_state : peep.state == PeepState::InVan;
	if (van_wrong) SlErrorCorrupt("Peep booked on a van while doing something else");
}

static void Load_PEEP()
{
	const size_t length = SlGetFieldLength();
	if (length < PEEP_HEADER_BYTES) SlErrorCorrupt("PEEP chunk too short");

	const uint32_t count = SlReadUint32();
	const uint64_t peep_bytes = PEEP_HEADER_BYTES + static_cast<uint64_t>(count) * PEEP_RECORD_BYTES;
	if (length < peep_bytes + COMMUTE_HEADER_BYTES + LEDGER_HEADER_BYTES) SlErrorCorrupt("PEEP chunk length mismatch");
	const ScaledTickCounter base_tick = SlReadUint64();
	/* The DATE chunk loads first, and the save was written at this tick. */
	if (base_tick != _scaled_tick_counter) SlErrorCorrupt("PEEP base tick does not match the game clock");
	_peep_world.random.state[0] = SlReadUint32();
	_peep_world.random.state[1] = SlReadUint32();
	_peep_world.populated = SlReadByte() != 0;
	if (!_peep_world.populated && count > 0) SlErrorCorrupt("Peeps saved before moving in");

	std::vector<Peep> &peeps = _peep_world.peeps;
	peeps.resize(count);
	for (Peep &peep : peeps) LoadPeepRecord(peep, base_tick);

	_peep_world.commute_cursor = SlReadUint32();
	const uint32_t commutes = SlReadUint32();
	const uint32_t commutes_next = SlReadUint32();
	const uint32_t reach_groups = SlReadUint32();
	const uint32_t group_jobs = SlReadUint32();
	const uint64_t commute_bytes = (static_cast<uint64_t>(commutes) + commutes_next) * COMMUTE_RECORD_BYTES +
			static_cast<uint64_t>(reach_groups) * REACH_GROUP_RECORD_BYTES +
			static_cast<uint64_t>(group_jobs) * GROUP_JOB_RECORD_BYTES;
	if (length < peep_bytes + COMMUTE_HEADER_BYTES + commute_bytes + LEDGER_HEADER_BYTES) SlErrorCorrupt("PEEP commute length mismatch");
	if (_peep_world.commute_cursor > count) SlErrorCorrupt("Peep commute pass past the last peep");
	LoadCommuteMatrix(_peep_world.commutes, commutes);
	LoadCommuteMatrix(_peep_world.commutes_next, commutes_next);
	_peep_world.reach_groups.clear();
	_peep_world.reach_towns.clear();
	for (uint32_t i = 0; i < reach_groups; i++) {
		const uint16_t station = SlReadUint16();
		if (station >= _peep_world.reach_groups.size()) {
			_peep_world.reach_groups.resize(station + 1, NO_REACH_GROUP);
			_peep_world.reach_towns.resize(station + 1, TownID::Invalid());
		}
		_peep_world.reach_groups[station] = SlReadUint32();
		_peep_world.reach_towns[station] = TownID{SlReadUint16()};
	}
	_peep_world.group_jobs.clear();
	_peep_world.group_jobs.reserve(group_jobs);
	for (uint32_t i = 0; i < group_jobs; i++) {
		const uint32_t group = SlReadUint32();
		const TileIndex tile{SlReadUint32()};
		if (group == NO_REACH_GROUP || tile.base() >= Map::Size()) SlErrorCorrupt("Invalid peep group job");
		_peep_world.group_jobs.emplace_back(group, tile);
	}
	if (!std::ranges::is_sorted(_peep_world.group_jobs)) SlErrorCorrupt("Peep group jobs out of order");

	const uint32_t trips = SlReadUint32();
	const uint32_t ledger_riders = SlReadUint32();
	const uint64_t ledger_bytes = static_cast<uint64_t>(trips) * LEDGER_TRIP_BYTES + static_cast<uint64_t>(ledger_riders) * LEDGER_RIDER_BYTES;
	const uint64_t before_leisure = peep_bytes + COMMUTE_HEADER_BYTES + commute_bytes + LEDGER_HEADER_BYTES + ledger_bytes;
	if (length < before_leisure + LEISURE_HEADER_BYTES) SlErrorCorrupt("PEEP ledger length mismatch");
	_peep_world.ledger.clear();
	std::vector<bool> listed(count);
	uint32_t riders_read = 0;
	for (uint32_t i = 0; i < trips; i++) {
		const PeepTrip trip{StationID{SlReadUint16()}, StationID{SlReadUint16()}};
		const uint32_t riders = SlReadUint32();
		if (!trip.IsValid() || riders == 0 || riders > ledger_riders - riders_read) SlErrorCorrupt("Invalid peep ledger trip");
		riders_read += riders;
		PeepRiders &trip_riders = _peep_world.ledger[trip];
		for (uint32_t j = 0; j < riders; j++) {
			const uint32_t index = SlReadUint32();
			if (index >= count || listed[index] || peeps[index].state != PeepState::Riding) SlErrorCorrupt("Peep ledger names a peep that is not riding");
			listed[index] = true;
			trip_riders.Push(index);
		}
	}
	const uint64_t riding = std::ranges::count_if(peeps, [](const Peep &peep) { return peep.state == PeepState::Riding; });
	if (riders_read != ledger_riders || riding != ledger_riders) SlErrorCorrupt("Riding peeps missing from the ledger");

	_peep_world.leisure.clear();
	_peep_world.leisure_next.clear();
	_peep_world.leisure_tables.clear();
	_peep_world.family.clear();
	_peep_world.family_next.clear();
	_peep_world.family_tables.clear();
	_peep_world.tours.clear();
	_peep_world.tours_next.clear();
	_peep_world.tour_tables.clear();
	_peep_world.stays.clear();
	_peep_world.interest.clear();
	_peep_world.hotel_demand.clear();
	_peep_world.moods.clear();
	_peep_world.company_moods.clear();
	_peep_world.misses.clear();
	_peep_world.visitors.clear();
	_peep_world.visitors_next.clear();
	_peep_world.stranding_debts.clear();
	_peep_world.strandings.clear();
	_peep_world.crews.clear();
	_peep_world.group_industries.clear();
	_peep_world.empty_homes.clear();
	_peep_world.stores.clear();
	_peep_world.grocery_parts.clear();
	_peep_world.ware_shelves.clear();
	_peep_world.errands.clear();
	_peep_world.power_stations.clear();
	_peep_world.town_power.clear();
	_peep_world.shop_demand.clear();

	const uint32_t leisure = SlReadUint32();
	const uint32_t leisure_next = SlReadUint32();
	const uint32_t tables = SlReadUint32();
	const uint32_t choices = SlReadUint32();
	const uint64_t leisure_bytes = (static_cast<uint64_t>(leisure) + leisure_next) * LEISURE_ORIGIN_BYTES + static_cast<uint64_t>(tables) * LEISURE_TABLE_BYTES +
			static_cast<uint64_t>(choices) * LEISURE_CHOICE_BYTES;
	const uint64_t after_leisure = before_leisure + LEISURE_HEADER_BYTES + leisure_bytes;
	if (length < after_leisure + FAMILY_HEADER_BYTES) SlErrorCorrupt("PEEP leisure length mismatch");
	LoadLeisureOrigins(_peep_world.leisure, leisure);
	LoadLeisureOrigins(_peep_world.leisure_next, leisure_next);
	uint32_t choices_read = 0;
	for (uint32_t i = 0; i < tables; i++) {
		const StationID station{SlReadUint16()};
		const uint32_t size = SlReadUint32();
		if (size == 0 || size > choices - choices_read || _peep_world.leisure_tables.contains(station)) SlErrorCorrupt("Invalid peep leisure table");
		choices_read += size;
		std::vector<LeisureChoice> &table = _peep_world.leisure_tables[station];
		uint64_t total = 0;
		for (uint32_t j = 0; j < size; j++) {
			LeisureChoice &choice = table.emplace_back();
			choice.station = StationID{SlReadUint16()};
			choice.weight = SlReadUint32();
			choice.ride_ticks = SlReadUint32();
			total += choice.weight;
			/* Draws add up the weights in 32 bits and the ride with a visit in a day. */
			if (choice.weight == 0 || total > UINT32_MAX || choice.ride_ticks > PEEP_OUTING_MAX_RIDE_TICKS) SlErrorCorrupt("Invalid peep leisure choice");
		}
	}
	if (choices_read != choices) SlErrorCorrupt("Peep leisure choices missing");

	const uint64_t after_family = after_leisure + LoadPeepFamily(length - after_leisure);
	if (length < after_family + TOUR_HEADER_BYTES) SlErrorCorrupt("PEEP family length mismatch");
	const uint64_t after_tour = after_family + LoadPeepTour(length - after_family, count);
	if (length < after_tour + MOOD_HEADER_BYTES) SlErrorCorrupt("PEEP tourism length mismatch");
	const uint64_t after_mood = after_tour + LoadPeepMood(length - after_tour);
	if (length < after_mood + DEBT_HEADER_BYTES) SlErrorCorrupt("PEEP mood length mismatch");
	const uint64_t after_debts = after_mood + LoadStrandingDebts(length - after_mood, count);
	if (length < after_debts + CREW_HEADER_BYTES) SlErrorCorrupt("PEEP stranding debt length mismatch");
	const uint64_t after_crews = after_debts + LoadPeepCrews(length - after_debts);
	const uint64_t after_homes = after_crews + LoadEmptyHomes(length - after_crews);
	const uint64_t after_stores = after_homes + LoadPeepStores(length - after_homes);
	const uint64_t after_shares = after_stores + LoadCompanyShares(length - after_stores);
	const uint64_t after_wares = after_shares + LoadWareShelves(length - after_shares);
	const uint64_t after_power = after_wares + LoadPeepPower(length - after_wares);
	const uint64_t after_parts = after_power + LoadGroceryParts(length - after_power);
	const uint64_t after_sites = after_parts + LoadBuildingSites(length - after_parts);
	const uint64_t after_containers = after_sites + LoadContainers(length - after_sites);
	const uint64_t after_corridors = after_containers + LoadCorridors(length - after_containers);
	const uint64_t after_depots = after_corridors + LoadDepotJobs(length - after_corridors);
	const uint64_t after_stations = after_depots + LoadStationJobs(length - after_depots);
	const uint64_t after_marks = after_stations + LoadCompanyMarks(length - after_stations);
	const uint64_t after_orders = after_marks + LoadIndustryOrders(length - after_marks);
	const uint64_t after_held = after_orders + LoadHeldJobs(length - after_orders);
	const uint64_t after_waits = after_held + LoadWaits(length - after_held);
	const uint64_t after_linked = after_waits + LoadLinkedRates(length - after_waits);
	const uint64_t after_rosters = after_linked + LoadRosters(length - after_linked);
	const uint64_t after_traffic = after_rosters + LoadStationTraffic(length - after_rosters);
	const uint64_t after_drivers = after_traffic + LoadDrivers(length - after_traffic);
	const uint64_t after_vans = after_drivers + LoadPeepVans(length - after_drivers);
	const uint64_t after_councils = after_vans + LoadCouncils(length - after_vans);
	const uint64_t after_fuel = after_councils + LoadVehicleFuel(length - after_councils);
	const uint64_t after_errands = after_fuel + LoadPeepErrands(length - after_fuel);
	const uint64_t after_restaurants = after_errands + LoadPeepRestaurants(length - after_errands);
	const uint64_t after_sent_homes = after_restaurants + LoadSentHomes(length - after_restaurants);
	const uint64_t after_crew_boats = after_sent_homes + LoadPeepCrewBoats(length - after_sent_homes);
	const uint64_t after_port_boats = after_crew_boats + LoadPeepPortBoats(length - after_crew_boats);
	const uint64_t after_suppliers = after_port_boats + LoadSuppliersOff(length - after_port_boats);
	_peep_world.freight = {};
	_peep_world.freight_waits.clear();
	const bool saves_freight = SlXvIsFeaturePresent(XSLFI_PEEPS, 6);
	const uint64_t after_freight = after_suppliers + (saves_freight ? LoadFreightBook(length - after_suppliers) : 0);
	const uint64_t after_freight_waits = after_freight + (saves_freight ? LoadFreightWaits(length - after_freight) : 0);
	_peep_world.cars.clear();
	const uint64_t after_cars = after_freight_waits + (SlXvIsFeaturePresent(XSLFI_PEEPS, 8) ? LoadPeepCars(length - after_freight_waits) : 0);
	if (after_cars != length) SlErrorCorrupt("PEEP chunk length mismatch");

	_peep_commute_stats = {};
	_peep_trip_stats = {};
	_peep_trip_stats.since = _scaled_tick_counter;
	RebuildPeepSchedule();
}

static const ChunkHandler peep_chunk_handlers[] = {
	{ 'PEEP', Save_PEEP, Load_PEEP, nullptr, nullptr, ChunkType::Riff },
};

extern const ChunkHandlerTable _peep_chunk_handlers(peep_chunk_handlers);
