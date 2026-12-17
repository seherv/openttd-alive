/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_world.h The peep records, the world that holds them and the counters, for the peep code itself, its save chunk and the console.
 * Everything else reaches peeps through the hooks in peep.h, so a change here rebuilds only the files that read the world.
 */

#ifndef PEEPS_PEEP_WORLD_H
#define PEEPS_PEEP_WORLD_H

#include "peep.h"
#include "peep_car.h"
#include "peep_council.h"
#include "peep_freight_book.h"
#include "peep_freight_wait.h"
#include "peep_fuel_type.h"
#include "peep_crewboat.h"
#include "peep_portboat.h"
#include "peep_power_pass.h"
#include "peep_van.h"
#include "../depot_type.h"
#include "../station_type.h"
#include "../vehicle_type.h"
#include "../core/random_func.hpp"
#include "../date_type.h"
#include "../map_func.h"
#include "../3rdparty/cpp-btree/btree_map.h"
#include "../3rdparty/cpp-btree/btree_set.h"

#include <algorithm>
#include <array>
#include <deque>
#include <optional>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

/** What a peep is doing right now. */
enum class PeepState : uint8_t {
	Home,
	Walking,   ///< On foot to the trip target.
	ToStation, ///< On foot to the station it boards at.
	Riding,    ///< In the ledger, off the schedule until cargo handling lets it off.
	AtWork,
	Stranded,  ///< Away with no way home, looking for one once a day.
	Free,      ///< Unused slot, taken by the next peep to move in.
	Visiting,  ///< Out on a leisure trip. After Free since the state is saved by value.
	Driven,    ///< In its employer's car, a night worker the network failed.
	Away,      ///< In its bed on a long trip. Wakes each morning to go out or to head home.
	InVan,     ///< Aboard a company van, off the schedule until the van puts it down (DESIGN.md Drivers and company vans).
	InCar,     ///< In its own car or walking to it, off the schedule until it parks (docs/design/private-cars.md).
	End,
};

/** Whether a peep in @p state has no event of its own: a vehicle wakes it, or it is nobody. */
inline bool IsPeepOffSchedule(PeepState state)
{
	return state == PeepState::Riding || state == PeepState::InVan || state == PeepState::InCar || state == PeepState::Free;
}

/** Whether a peep in @p state is on its way to its target by itself, on foot or in something. */
inline bool IsPeepUnderway(PeepState state)
{
	return state == PeepState::Walking || state == PeepState::ToStation || state == PeepState::Riding || state == PeepState::InVan || state == PeepState::InCar;
}

/** Why a peep is out, or goes out next. */
enum class PeepPurpose : uint8_t {
	Work,    ///< The morning commute, or the day's plan for a peep without a job.
	Leisure, ///< An outing, drawn from the leisure choices of the station nearest home.
	Tour,    ///< A trip to another town drawn from the tourism choices of the station nearest home, a day out or several.
	Family,  ///< A trip to the family town, too far for a day out, planned for the next morning. Becomes Tour when the peep sets off.
	Shop,    ///< A trip to a grocery for food, planned for later in the day.
	Goods,   ///< A trip to general stores for goods, planned as a shopping trip is.
	Clinic,  ///< A visit to a clinic or hospital for medicine, planned as a shopping trip is.
	Meal,    ///< An evening meal at a café or restaurant, planned as a shopping trip is.
	Lunch,   ///< A day worker's lunch break, a walk from work to a café, restaurant or village shop and back.
	Stroll,  ///< A walk from home to a park or round the block and back, a dog's walk for a dog owner.
	School,  ///< A kid's day at school or a student's at a university, the way there and back included.
	Escort,  ///< A day worker walking a young kid to school, who goes on to work from there.
	Bar,     ///< A retiree's breakfast or tapas at the nearest café, restaurant or village shop in walk of home, told apart by the time of day.
	Retry,   ///< A day worker at home whose morning commute found no ride, and who looks again each peep hour until 13:00.
	Van,     ///< Booked on a company van round: waiting at home or at a stop for the van, walking to its stop, aboard, or walking in after a cut.
	Platform, ///< Offshore platform crew on its stay: on its way to the crew dock, waiting there, on the crew boat or aboard the platform.
	End,
};

/** Whether @p purpose is a goods trip, a clinic visit or a meal out, which look for wares at stores (#PeepWorld::errands). */
inline bool IsErrand(PeepPurpose purpose)
{
	return purpose == PeepPurpose::Goods || purpose == PeepPurpose::Clinic || purpose == PeepPurpose::Meal;
}

/** Whether @p purpose takes the shopping walk: food, goods and clinic trips and meals. */
inline bool IsShopping(PeepPurpose purpose)
{
	return purpose == PeepPurpose::Shop || IsErrand(purpose);
}

/** How often a worker goes out after work, drawn when the peep moves in. */
enum class PeepHabit : uint8_t {
	Regular,   ///< Goes out 1 evening in 5 after work.
	Outgoing,  ///< Goes out 2 evenings in 5 after work.
	Partygoer, ///< Goes out 3 evenings in 5 after work.
	End,
};

/** A peep's age group, drawn when it moves in and kept (DESIGN.md Peep ages). */
enum class PeepAge : uint8_t {
	Adult,   ///< Working age, the only age that holds a job.
	Kid,     ///< Goes to school on foot or by a ride like a commute, and never works.
	Retired, ///< Spends the day on strolls, shopping, visits and outings, and never works.
	Student, ///< Goes to the nearest university like a kid to school, and never works.
	End,
};

/** Peep::commute of a peep without a job, or of a worker who decides at its next departure. */
static constexpr uint8_t PEEP_COMMUTE_UNSET = UINT8_MAX;
/** Peep::commute of a worker with no walk to work, who rides when the plan offers a ride. */
static constexpr uint8_t PEEP_COMMUTE_RIDE = UINT8_MAX - 1;
static_assert(2 * PEEP_WALK_TILES < PEEP_COMMUTE_RIDE);
/** The most days Peep::stranded_days and Peep::skipped_days hold. */
static constexpr uint8_t PEEP_DAYS_COUNTED = 15;
static_assert(PEEP_STRANDED_DAYS <= PEEP_DAYS_COUNTED);

static constexpr uint32_t PEEP_NONE = UINT32_MAX;

/** One simulated resident. A value-initialized record is a free slot's. */
struct Peep {
	ScaledTickCounter next_event; ///< Tick of the next state change. Always inside the timer wheel horizon. Stale while riding.
	TileIndex home = INVALID_TILE; ///< North tile of the building the peep lives in. INVALID_TILE in a free slot, and while riding on after the home was removed.
	TileIndex work = INVALID_TILE; ///< North tile of the building the peep works in, INVALID_TILE without a job.
	TileIndex target = INVALID_TILE; ///< Where the current trip goes, INVALID_TILE between trips. At work, the job's tile while the shift's lunch is still due.
	TileIndex place = INVALID_TILE; ///< Where the peep stands while walking to board, while stranded and at work.
	uint32_t next_resident = PEEP_NONE; ///< Next peep living in the same building, PEEP_NONE at the end. Rebuilt on load.
	uint32_t next_worker = PEEP_NONE; ///< Next peep working in the same building, PEEP_NONE at the end. Rebuilt on load.
	TownID family = TownID::Invalid(); ///< Town the peep's family lives in, never its home town. Invalid when no other town has residents.
	StationID board_at = StationID::Invalid(); ///< Station a peep on its way to board heads for, and after a ride the stop it got off at. Invalid on a tour until its first ride.
	PeepState state;
	uint8_t happiness;
	uint8_t stranded_days : 4;    ///< Days stranded on the current trip, which end at PEEP_STRANDED_DAYS.
	uint8_t skipped_days : 4;     ///< Commutes or school days skipped in a row for want of a ride.
	uint8_t commute = PEEP_COMMUTE_UNSET; ///< How a worker gets to work as last decided: the walk's half tiles, PEEP_COMMUTE_RIDE, or PEEP_COMMUTE_UNSET.
	Owner last_carrier = INVALID_OWNER; ///< Company that last carried the peep, which answers for stranding it.
	bool seeks_work : 1;          ///< Takes a job in reach.
	bool night_owl : 1;           ///< Without a job, goes out between midnight and 7:00 with no time to be home by.
	bool night_shift : 1;         ///< Works nights, and its employer drives it where the network fails.
	uint8_t appetite : 2;         ///< PeepAppetite, kept in the flag byte so the record stays 48 bytes.
	bool family_visit : 1;        ///< Out to see its family, on a day visit or a trip, so its rides count as family visits until it is home.
	bool checks_rides : 1;        ///< Quit an industry job it could not ride to, so it takes industry jobs beyond walking range only where the plan offers rides both ways.
	bool starting : 1;            ///< Hired and not yet in for a first shift, so the industry window counts it as on its way.
	PeepPurpose purpose;
	uint8_t habit : 2;            ///< PeepHabit, sharing a byte with the age so the record stays 48 bytes.
	uint8_t age : 2;              ///< PeepAge.
	uint8_t driver : 1;           ///< Crews vehicles from the drivers' roster at its work tile, its depot or airport, listed in no building's workers.
	uint8_t moved : 1;            ///< Moved here from another town, its family town (DESIGN.md Moving house).

	inline PeepAppetite Appetite() const { return static_cast<PeepAppetite>(this->appetite); }
	inline PeepHabit Habit() const { return static_cast<PeepHabit>(this->habit); }
	inline PeepAge Age() const { return static_cast<PeepAge>(this->age); }
};
static_assert(to_underlying(PeepAge::End) <= 4, "Peep::age holds 2 bits");

/** Timer wheel span. Must exceed the longest delay any state change schedules. */
static constexpr uint PEEP_WHEEL_BITS = 17;
static constexpr uint PEEP_WHEEL_SIZE = 1U << PEEP_WHEEL_BITS;
static constexpr uint PEEP_WHEEL_MASK = PEEP_WHEEL_SIZE - 1;
static_assert(PEEP_WHEEL_SIZE > PEEP_TICKS_PER_DAY * 2);

/** How a peep gets to work, as the commute pass sees it. */
enum class CommuteMode : uint8_t {
	Walk,      ///< Job within walking range.
	NoStation, ///< No passenger station accepting passengers covers the home or the job.
	NoRoute,   ///< Stations at both ends, but no link path joins them.
	Ride,      ///< Counted in the commute matrix.
	End,
};

/** Peeps riding from a home station to a work station. */
using CommuteMatrix = btree::btree_map<std::pair<StationID, StationID>, uint32_t>;

static constexpr uint32_t NO_REACH_GROUP = UINT32_MAX;

/** Commutes stay the same until stations change, so the pass covers all peeps once every this many ticks. */
static constexpr uint COMMUTE_PASS_TICKS = 2048;
/** Caps the pass cost per tick on huge maps, where the pass then takes longer. */
static constexpr uint COMMUTE_PASS_MAX_PEEPS_PER_TICK = 512;
/** How often the commute pass looks for a new link its reach groups miss, about a peep minute. */
static constexpr uint REACH_LINK_CHECK_TICKS = 32;

/** The peeps tied to one completed house that has homes or jobs. */
struct PeepBuilding {
	uint32_t first_resident = PEEP_NONE;
	uint32_t first_worker = PEEP_NONE;
	uint16_t places = 0;    ///< Residents the building houses.
	uint16_t residents = 0;
	uint16_t jobs = 0;
	uint16_t workers = 0;
	uint16_t night_jobs = 0;    ///< Of the jobs, those worked at night.
	uint16_t night_workers = 0;

	/** Open jobs of each shift summed, so a company site that keeps staff past one shift's jobs still opens the other's. */
	inline uint OpenJobs() const
	{
		const int day_open = (this->jobs - this->night_jobs) - (this->workers - this->night_workers);
		const int night_open = this->night_jobs - this->night_workers;
		return static_cast<uint>(std::max(day_open, 0) + std::max(night_open, 0));
	}
	inline bool HasOpenJob() const { return this->OpenJobs() > 0; }
};

/** Buildings by their north tile, the tile that holds a house's population, and industries by their work tile. */
using PeepBuildings = btree::btree_map<TileIndex, PeepBuilding>;

/** Side of the tile blocks that index workplaces, as a power of 2. At least the walk to work, so a search reads few blocks. */
static constexpr uint WORKPLACE_BLOCK_BITS = 4;
static_assert((1U << WORKPLACE_BLOCK_BITS) >= PEEP_WALK_TILES);
/** Side of the tile blocks that index groceries, as a power of 2, so the shopping search reads at most 9 blocks. */
static constexpr uint STORE_BLOCK_BITS = 5;
static_assert((1U << STORE_BLOCK_BITS) >= PEEP_SHOP_RANGE_TILES);

/**
 * Tiles by square block of the map, 1 << @p BITS a side. Each block's tiles stay in tile order, so a search near a place reads its blocks in a fixed
 * order. A row of blocks keeps its tiles in one array, block by block, so a search reads a row's blocks in one run. Sized to the map at the first insert.
 */
template <uint BITS>
class PeepBlockTiles {
public:
	size_t size() const { return this->count; }

	void clear()
	{
		this->rows.clear();
		this->wide = 0;
		this->count = 0;
	}

	void insert(TileIndex tile)
	{
		dbg_assert(tile < Map::Size());
		if (this->rows.empty()) {
			this->wide = Map::SizeX() >> BITS;
			this->rows.resize(Map::SizeY() >> BITS);
			for (BlockRow &row : this->rows) row.starts.assign(this->wide + 1, 0);
		}
		BlockRow &row = this->rows[TileY(tile) >> BITS];
		const uint block = TileX(tile) >> BITS;
		const auto last = row.tiles.begin() + row.starts[block + 1];
		const auto it = std::lower_bound(row.tiles.begin() + row.starts[block], last, tile);
		if (it != last && *it == tile) return;
		row.tiles.insert(it, tile);
		for (uint next = block + 1; next <= this->wide; next++) row.starts[next]++;
		this->count++;
	}

	void erase(TileIndex tile)
	{
		dbg_assert(tile < Map::Size());
		if (this->rows.empty()) return;
		BlockRow &row = this->rows[TileY(tile) >> BITS];
		const uint block = TileX(tile) >> BITS;
		const auto last = row.tiles.begin() + row.starts[block + 1];
		const auto it = std::lower_bound(row.tiles.begin() + row.starts[block], last, tile);
		if (it == last || *it != tile) return;
		row.tiles.erase(it);
		for (uint next = block + 1; next <= this->wide; next++) row.starts[next]--;
		this->count--;
	}

	/** The tiles of blocks @p first_x to @p last_x of block row @p block_y, block by block, each block's tiles in tile order. */
	std::span<const TileIndex> Blocks(uint block_y, uint first_x, uint last_x) const
	{
		if (this->rows.empty()) return {};
		const BlockRow &row = this->rows[block_y];
		const uint32_t first = row.starts[first_x];
		return std::span<const TileIndex>(row.tiles).subspan(first, row.starts[last_x + 1] - first);
	}

private:
	/** One row of blocks: its tiles block by block, and where each block starts, with the row's end last. */
	struct BlockRow {
		std::vector<TileIndex> tiles;
		std::vector<uint32_t> starts;
	};
	std::vector<BlockRow> rows; ///< Empty until the first insert.
	uint wide = 0;
	size_t count = 0;
};

/** Peeps aboard the packets of one trip, oldest first. Cargo counts peeps without naming them, so deliveries and losses take them from the front. */
struct PeepRiders {
	std::vector<uint32_t> peeps;
	uint32_t head = 0;

	inline uint32_t Count() const { return static_cast<uint32_t>(this->peeps.size()) - this->head; }
	inline void Push(uint32_t peep) { this->peeps.push_back(peep); }
	uint32_t Pop();
};

using PeepLedger = btree::btree_map<PeepTrip, PeepRiders>;

/** Expected outings per peep day from peeps whose nearest station is the key, in hundredths. */
using LeisureOrigins = btree::btree_map<StationID, uint32_t>;

/** The planner's leisure choices for each station, installed when a plan for its graph finishes. */
using LeisureTables = btree::btree_map<StationID, std::vector<LeisureChoice>>;

/** Expected family visits per peep day from peeps whose nearest station is the first key and whose family lives in the second, in ten-thousandths. */
using FamilyOrigins = btree::btree_map<std::pair<StationID, TownID>, uint32_t>;

/** The planner's family visit choices for each station, installed with its leisure choices. */
using FamilyTables = btree::btree_map<StationID, std::vector<FamilyChoice>>;

/** Expected tourism trips per peep day from peeps whose nearest station is the key, one count per travel appetite, in ten-thousandths. */
using TourOrigins = btree::btree_map<StationID, std::array<uint32_t, PEEP_APPETITES>>;

/** The planner's tourism choices for each station, installed with its leisure choices. */
using TourTables = btree::btree_map<StationID, std::vector<TourChoice>>;

/** The bed a peep on a long trip booked when it set off, kept until the stay ends. */
struct PeepStay {
	TownID town;
	TileIndex bed = INVALID_TILE; ///< Where the guest sleeps and goes out from, set when it checks in.
	uint8_t nights = 0;           ///< Nights left, from checking in, or from booking for a summer holiday.
	bool with_family = false;     ///< Sleeps at the family's, so it takes none of the town's beds.
};

/** The rides a town's peeps wanted and got, by kind, in 256ths of a ride. All halve about every 2 peep days, so recent days weigh most. */
struct TownMood {
	std::array<uint32_t, PEEP_RIDE_KINDS> wanted{};
	std::array<uint32_t, PEEP_RIDE_KINDS> met{};
	uint32_t shop_rides = 0; ///< Legs of shopping trips that needed a ride, met or not, which the companies' rides half counts with the work rides.
	uint32_t food_trips = 0; ///< Shopping trips that reached a grocery or found none with food in reach, and clinic visits likewise by their weight, which the companies' food half counts.
	uint32_t goods_meal_rides = 0; ///< Legs of goods trips and meals out that needed a ride, met or not, which the companies' rides half counts with the wished rides.
	uint32_t clinic_rides = 0; ///< Legs of clinic visits that needed a ride, met or not, by the visit's weight, which the companies' rides half counts with the work rides.
};

/** One company's part of a town's mood, in 256ths of a ride, fading with it (DESIGN.md Company ratings). */
struct CompanyMood {
	std::array<uint32_t, PEEP_RIDE_KINDS> rides{}; ///< Legs its vehicles delivered, by kind. Shop, Goods and Clinic count the legs of their trips, not the trips, a clinic leg by its visit's weight.
	uint32_t food = 0; ///< Shopping trips' worth of food shoppers found that it delivered, a quarter trip per food, and the medicine patients found, by a visit's weight.
	uint32_t boarded = 0;        ///< Peeps of the town its vehicles picked up at a stop, 256 each.
	uint32_t boarded_weight = 0; ///< The same pickups, each by how its wait sat with the town's patience: 256 inside it, down to 128 at 4 times it.
	uint32_t waited = 0;         ///< Their waits at the stop in peep minutes, each cut to 10 hours.
};

/** Peeps that came to wait at a stop for one trip in one tick. */
struct PeepWaitStamp {
	ScaledTickCounter since = 0;
	uint32_t count = 0;
	bool measured = false; ///< Given back by a vehicle that had picked them up, so their wait already counted.
	bool on_line = false;  ///< The line vehicle that gave them back left without them, and its run counts them.
};

/** The peeps waiting at each stop for each trip, oldest first. Cargo counts peeps without naming them, so pickups and losses take them from the front. */
using PeepStopWaits = btree::btree_map<std::pair<StationID, PeepTrip>, std::deque<PeepWaitStamp>>;

/** A town, the kind of ride its peeps missed, why, the town the reason names, and where: the two ends, or one place and nowhere. */
using PeepMissKey = std::tuple<TownID, PeepRideKind, PeepMiss, TownID, PeepMissPlace, PeepMissPlace>;

/** The first key of @p town's misses, where a walk of them starts. */
inline PeepMissKey FirstMissKey(TownID town)
{
	return {town, PeepRideKind{}, PeepMiss{}, TownID::Begin(), PeepMissPlace{0}, PeepMissPlace{0}};
}

/** The company charged for stranding a peep on its current trip, and the rating that took, so a rescue pays against what was taken. */
struct PeepStranding {
	Owner company = INVALID_OWNER;
	int32_t taken = 0; ///< In 256ths of a rating point.
};

/** A store's shelf of one food or ware, counted in resident-days, #PEEP_FOOD_DAY parts each: its stock, its shoppers' use, and its intake. */
struct PeepShelfStock {
	uint32_t stock = 0;
	uint32_t use = 0;       ///< What its shoppers use a peep day, which sets what deliveries fill first and what its suppliers make: a ware shelf's share of its town's use, a grocery's the sum of its #PeepWorld::grocery_parts.
	uint32_t sales = 0;     ///< Recent sales per peep day.
	uint32_t sold = 0;      ///< Sold so far today.
	std::array<uint32_t, PEEP_SHELF_DAYS> ages{}; ///< The perishable part of the stock by the peep day it came, today's first, or on a medicine shelf by the span of days. The rest keeps.
	bool closed = false;    ///< The intake is closed, so the store refuses the cargos of this shelf.
};

/** One food on a grocery's shelves, so foods from different cargos add up, with what shortage news and the companies' food shares read. */
struct PeepShelf : PeepShelfStock {
	bool held = false;      ///< A delivery has left a shopper's portion here, so running out is a loss the town's news can report.
	/** The part of the stock each company delivered, shrinking with it in proportion, so sales and spoilage take from each alike. Never more than the stock. */
	std::array<uint32_t, MAX_COMPANIES> company_stock{};
};

/** A restaurant as an attraction (DESIGN.md Restaurants as attractions). */
struct PeepRestaurant {
	bool draws = false;   ///< Its kitchen held a tasting portion of each food at the last daily check, so it draws visitors until the next.
	bool stocked = false; ///< A delivery has reached one of its shelves, so the Needs window no longer reads "no food yet".
};

/** A grocery's shelves, one per food, by its industry's work tile. */
struct PeepStore {
	std::array<PeepShelf, PEEP_FOODS> shelves{};
};

using PeepStores = btree::btree_map<TileIndex, PeepStore>;

/**
 * What the stores other than groceries keep, one shelf per cargo (DESIGN.md Demand model, Decided before the build), and the building materials of
 * the builders' yards, which only building sites take (DESIGN.md Building materials and power, Builders' yard).
 */
enum class PeepWare : uint8_t {
	Fuel,      ///< At petrol and service stations and village shops.
	Clothes,   ///< At general and department stores, as the next two.
	Furniture,
	Household,
	Medicine,  ///< At clinics and hospitals.
	Wood,      ///< At builders' yards and merchants, as the next two.
	Steel,
	Glass,
	MealBread, ///< The foods of a café's or restaurant's menu, kept apart from a grocery's (DESIGN.md Town needs: meals out). In #FOOD_CARGOS order.
	MealDairy,
	MealMeat,
	MealEggs,
	MealBugs,
	MealFish,
	MealVegetables,
	End,
};
static constexpr uint PEEP_WARES = to_underlying(PeepWare::End);
static constexpr PeepWare PEEP_FIRST_MATERIAL = PeepWare::Wood;
static constexpr uint PEEP_MATERIALS = to_underlying(PeepWare::Glass) + 1 - to_underlying(PEEP_FIRST_MATERIAL);
static constexpr PeepWare PEEP_FIRST_MEAL_WARE = PeepWare::MealBread;
/* The meal wares come last, so a walk of a tile's or town's shelves from the first meets only them. */
static_assert(to_underlying(PeepWare::MealVegetables) + 1 == PEEP_WARES);

using PeepWares = EnumBitSet<PeepWare, uint16_t>;

inline bool IsPeepMaterial(PeepWare ware)
{
	return ware >= PEEP_FIRST_MATERIAL && ware <= PeepWare::Glass;
}

inline bool IsPeepMealWare(PeepWare ware)
{
	return ware >= PEEP_FIRST_MEAL_WARE && ware < PeepWare::End;
}

/** Every food an eatery can serve, what a diner looks for until its eatery serves it. */
static constexpr PeepWares PEEP_MEAL_WARES{PeepWare::MealBread, PeepWare::MealDairy, PeepWare::MealMeat, PeepWare::MealEggs, PeepWare::MealBugs, PeepWare::MealFish, PeepWare::MealVegetables};
/** The foods an eatery serves a meal of. */
static constexpr uint PEEP_MEAL_FOODS = 3;

/**
 * Shelves of the stores other than groceries and of the builders' yards, by their industry's work tile and ware. Only building sites read the yards' shelves
 * for growth. Only medicine shelves set #PeepShelf::held and company parts, which the shortage news and the companies' food halves read.
 */
using PeepWareShelves = btree::btree_map<std::pair<TileIndex, PeepWare>, PeepShelf>;

/** Whether shoppers take @p ware on their own trips, goods, medicine and meals, where its town uses up the rest at its home step. */
inline bool IsPeepErrandWare(PeepWare ware)
{
	return (ware >= PeepWare::Clothes && ware <= PeepWare::Medicine) || IsPeepMealWare(ware);
}

/** The goods kinds a goods trip looks for. */
static constexpr PeepWares PEEP_GOODS_WARES{PeepWare::Clothes, PeepWare::Furniture, PeepWare::Household};

/** One resident-day of one food or ware, in these parts. */
static constexpr uint32_t PEEP_FOOD_DAY = 16;

/** The people a town's new building sites will hold, as each material's parts of #PEEP_FOOD_DAY a person. */
struct PeepSitePace {
	uint32_t started = 0; ///< Since the town's last home step.
	uint32_t pace = 0;    ///< A peep day, each home step moving it a quarter of the way to that day's.
};

/**
 * A town that would burn a power station's coal at the last pass: its need the nearer stations left, of which this one gave #burned. Or a town waiting
 * at its founding size, with no need, which burned none and asked for its next house's burn. In kilograms of coal.
 */
struct PeepPowerTown {
	TownID town;
	uint32_t burned; ///< Can pass #wanted when the town's other stations lack coal.
	uint32_t wanted; ///< Its share of the town's need by coal reach, which sets the station's room. 0 only when it burned some.
};

/** A power station's part in the daily power pass (DESIGN.md Town needs, Building materials and power). */
struct PeepPowerStation {
	uint32_t credit = 0; ///< Kilograms of coal taken from its stock but not burned yet, under one unit, so towns burn it by the kilogram.
	std::vector<PeepPowerTown> towns; ///< Nearest first. What they wanted sets its room.
};

/** A home whose residents left, drawn grey until it refills or comes down. */
struct PeepEmptyHome {
	uint8_t days = 0;   ///< Peep days it stood empty.
	bool power = false; ///< Whether the town emptied it for want of power, not for unmet needs.
};

/** A container home a town put up at its edge for residents a company cleared out (DESIGN.md Displaced residents), by its tile. */
struct PeepContainer {
	uint16_t occupants = 0;                   ///< Residents it holds, its places. Rehousing moves them out and lowers it.
	uint8_t days = 0;                         ///< Peep days since its residents lost their home, carried over when they are cleared out again.
	CompanyID company = CompanyID::Invalid(); ///< Company that cleared them out, which owes the town for them. Invalid when none.
	int32_t debt = 0;                         ///< Rating the company owes the town for these residents, in 256ths of a point.
};

/** A house a company paid its town to clear (DESIGN.md Corridor deal), by its north tile. Its residents stay until the town rehouses them. */
struct PeepCorridorHouse {
	CompanyID company = CompanyID::Invalid(); ///< Company that paid.
	uint8_t tiles = 0;      ///< The house's tiles in the company's drag, a bit per tile from the north one, x first. These become its owned land.
	uint16_t residents = 0; ///< Residents left, its places. Rehousing moves them out and lowers it.
	uint16_t days = 0;      ///< Peep days since it was ordered, or since it stood empty once its residents are gone.
	Money price = 0;        ///< What the company paid for it, refunded when the order ends before the town clears it.
};

/** Parts of a whole service credit (DESIGN.md Company jobs, Depots). */
static constexpr uint32_t DEPOT_CREDIT_FULL = 1U << 16;

/** A visit a short depot did not service. */
struct PeepDepotRefusal {
	EconTime::Date date; ///< The day of the visit.
	bool needed = false; ///< Whether the vehicle needed a service then, so it turns straight back to look for a depot.
};

/** A depot's mechanics (DESIGN.md Company jobs, Depots), counted from the vehicles based there. Its workplace is the depot's tile. */
struct PeepDepot {
	uint16_t jobs = 0;     ///< Mechanics, all on day shifts.
	uint16_t vehicles = 0; ///< Vehicles in service based there.
	uint32_t credit = 0;   ///< Service credit in #DEPOT_CREDIT_FULL parts: each visit adds the filled share, and a visit services once it reaches a whole one.
};

/** Mechanics every depot or airport hangar keeps, with nothing based there. */
static constexpr uint DEPOT_BASE_MECHANICS = 2;
/** A depot or airport hangar takes one more mechanic for each this many vehicles based there. */
static constexpr uint DEPOT_VEHICLES_PER_MECHANIC = 5;

/**
 * A station's staff (DESIGN.md Company jobs, Stations), counted from the orders that stop there, with an airport's hangar
 * mechanics. Its workplace is a tile of the station's own. A station without a count works as fully staffed.
 */
struct PeepStation {
	TileIndex tile = INVALID_TILE;
	uint16_t jobs = 0;          ///< Its roster's team, hangar mechanics included.
	uint16_t mechanics = 0;     ///< Of the jobs, the hangar's.
	uint16_t posts = 0;         ///< Fixed posts, each covered on every shift.
	uint16_t heads = 0;         ///< Staff for the passengers and tonnes it handled on the last whole peep day, on top of the posts.
	uint16_t platforms = 0;     ///< Rail platform tracks counted, nothing when no order stops there.
	uint16_t road_stops = 0;    ///< Road stop tiles counted, the same.
	uint16_t docks = 0;
	uint16_t airport_posts = 0; ///< An airport's tower and fire crew, or a heliport's posts.
	uint16_t stands = 0;        ///< Airport stands, each with its ground crew.
	uint16_t aircraft = 0;      ///< Aircraft in service based at its hangar.
	uint32_t credit = 0;        ///< Hangar service credit, as a depot's.
};

/** What a station's staff handle, by how it counts (DESIGN.md Transport staff rebalance, Counts). */
enum class PeepTrafficKind : uint8_t {
	AirPassengers,   ///< Tenths of a passenger, boarded or let off an aircraft.
	RoadPassengers,  ///< Tenths of a passenger, a road vehicle's.
	OtherPassengers, ///< Tenths of a passenger, a train's or ship's.
	AirKilograms,    ///< Freight and mail loaded or unloaded from an aircraft.
	OtherKilograms,  ///< Freight and mail from trains, road vehicles and ships.
	End,
};

/** A company station's passengers and freight handled over the peep day under way and the last whole one, which its staff are counted from. */
struct PeepStationTraffic {
	std::array<uint32_t, to_underlying(PeepTrafficKind::End)> today{};
	std::array<uint32_t, to_underlying(PeepTrafficKind::End)> last{};
};

/** Peep days a company site keeps staff past a smaller count (DESIGN.md Company jobs, At once). */
static constexpr uint COMPANY_HELD_DAYS = 3;

/** A company site's highest jobs of each shift on each of the last #COMPANY_HELD_DAYS peep days, today first. Midnight lets go only the staff past them all. */
struct PeepHeldJobs {
	std::array<uint16_t, COMPANY_HELD_DAYS> day{};
	std::array<uint16_t, COMPANY_HELD_DAYS> night{};

	/** Take a count of @p day_jobs and @p night_jobs into today's highest. */
	void Note(uint16_t day_jobs, uint16_t night_jobs)
	{
		this->day[0] = std::max(this->day[0], day_jobs);
		this->night[0] = std::max(this->night[0], night_jobs);
	}
	/** Start a new peep day and drop the oldest. */
	void NextDay()
	{
		std::shift_right(this->day.begin(), this->day.end(), 1);
		std::shift_right(this->night.begin(), this->night.end(), 1);
		this->day[0] = 0;
		this->night[0] = 0;
	}
	/** The day staff that the midnight @p midnights from now keeps if today's count holds: the highest of the days still held then. @p midnights is below #COMPANY_HELD_DAYS. */
	uint16_t DayKept(uint midnights) const { return *std::max_element(this->day.begin(), this->day.end() - midnights); }
	uint16_t NightKept(uint midnights) const { return *std::max_element(this->night.begin(), this->night.end() - midnights); }
};

/** Minutes in a peep day, the length of a site open round the clock. */
static constexpr uint16_t PEEP_DAY_MINUTES = 24 * 60;

/** A company site's open hours: the peep clock minute it opens and how long it stays open (DESIGN.md Transport staff rebalance, Shifts). */
struct PeepHours {
	uint16_t open = 6 * 60;
	uint16_t minutes = 16 * 60; ///< #PEEP_DAY_MINUTES for a site open round the clock.

	bool operator==(const PeepHours &other) const = default;
};

/** A site open round the clock, whose shifts start at 06:00, 14:00 and 22:00. */
static constexpr PeepHours PEEP_ALL_DAY{6 * 60, PEEP_DAY_MINUTES};

/** One duty of a roster day: a worker's stretch from @c start minutes past the roster day's opening, reported for at @c place. */
struct PeepDuty {
	uint16_t start = 0;
	uint16_t minutes = 0;
	TileIndex place = INVALID_TILE; ///< Where the worker reports and works, INVALID_TILE for the workplace itself.
	VehicleID vehicle = VehicleID::Invalid(); ///< The vehicle a driver's duty crews, invalid for site staff and standby drivers.

	bool operator==(const PeepDuty &other) const = default;
};

/**
 * A rota slot of a roster, with the last duty its worker planned, which holds while the roster changes under it and stays after it ends until the next is
 * planned. Its place is INVALID_TILE once the worker gave it up.
 */
struct PeepSeat {
	uint32_t peep = PEEP_NONE;
	ScaledTickCounter duty_start = 0; ///< 0 while its worker has planned no duty.
	ScaledTickCounter duty_end = 0;
	TileIndex duty_place = INVALID_TILE;
	VehicleID duty_vehicle = VehicleID::Invalid();
	ScaledTickCounter came_start = 0; ///< The start of the last duty its worker came in for before its end, so the day's shifts count only duties worked.
	uint8_t bad_shifts = 0; ///< Duties in a row its worker stayed home from or came in over an hour late for, never a driver's.
};

/** A rota a roster ran or has set to run, from roster day #from until the next rota's first day. */
struct PeepRota {
	int64_t from = 0;
	uint16_t open = 6 * 60;
	std::vector<PeepDuty> duties;
	uint32_t slots = 0;
	uint32_t phase = 0;
};

/**
 * A company workplace's shift roster (DESIGN.md Transport staff rebalance, Shifts). Each roster day from @c open runs every duty once. The worker in
 * slot s works duty (s + day * duties + phase) mod slots on a day when that is below the duty count, and rests otherwise, so with 7 duties to 5 slots or fewer
 * every worker gets 2 rest days in any 7 and moves to later duties until a rest day.
 */
struct PeepRoster {
	uint16_t open = 6 * 60;       ///< Peep clock minute each roster day from #live_from starts at.
	std::vector<PeepDuty> duties; ///< One roster day's duties, the latest start first.
	uint16_t team = 0;            ///< Workers the caller counts for the duties.
	std::vector<PeepSeat> seats;  ///< The rota's slots, at least the team and 7/5 of the duties.
	int64_t live_from = 0;        ///< First roster day the current rota runs, since a change waits for a day no worker has set out for.
	std::vector<PeepRota> kept;   ///< Earlier rotas whose days run until #live_from, oldest first.
	uint32_t phase = 0;           ///< Slots the current rota is turned on, so a change leaves its workers' days off and rests between duties.
};

/** Whose roster a company site holds: its own staff, or at a depot or airport the drivers of the vehicles based there (DESIGN.md Drivers and company vans). */
enum class PeepStaff : uint8_t {
	Site,
	Drivers,
	End,
};

/** A roster's key: the workplace tile and whose roster it is, so a depot holds its mechanics' roster and its drivers' apart. */
struct PeepRosterKey {
	TileIndex tile = INVALID_TILE;
	PeepStaff staff = PeepStaff::Site;

	PeepRosterKey() = default;
	PeepRosterKey(TileIndex tile, PeepStaff staff) : tile(tile), staff(staff) {}

	bool operator==(const PeepRosterKey &other) const = default;
	bool operator<(const PeepRosterKey &other) const { return std::tie(this->tile, this->staff) < std::tie(other.tile, other.staff); }
};

/**
 * The crew aboard a vehicle that drivers run (DESIGN.md Drivers and company vans). It leaves a depot only with #need aboard, and changes drivers at its relief
 * stop, timed by the gap between its visits there.
 */
struct PeepVehicleCrew {
	std::vector<uint32_t> aboard;                ///< Drivers aboard, sorted.
	uint16_t need = 1;                           ///< Crew a duty takes, from the last count.
	bool fresh = false;                          ///< Started and not yet left with its own first driver, so no standby takes it.
	TileIndex base = INVALID_TILE;               ///< Work tile of the drivers' roster it is counted on, invalid until its first count.
	StationID relief = StationID::Invalid();     ///< The stopping station of its orders nearest its base, invalid when it stops nowhere and changes at the base.
	ScaledTickCounter last_visit = 0;            ///< Its last stop at #relief, 0 before the first.
	uint32_t visit_gap = 0;                      ///< Ticks between its last two stops at #relief, 0 until measured.
	StationID parked = StationID::Invalid();     ///< The stop its crew left it at for the night, held there until its next crew boards.
};

/** A built company HQ's office jobs (DESIGN.md Company jobs, Company HQ). Its workplace is the HQ's north tile. */
struct PeepHq {
	TileIndex tile = INVALID_TILE;
	uint16_t jobs = 0;     ///< Office staff, all on day shifts.
	uint16_t vehicles = 0; ///< Vehicles the company ran at the count.
};

/** All peeps plus the schedule that wakes them. The schedule is rebuilt from the peeps after loading, never saved. */
struct PeepWorld {
	std::vector<Peep> peeps;
	Randomizer random{}; ///< Zeroed, so a fresh world draws as one seeded with 0.
	std::vector<uint32_t> wheel_heads = std::vector<uint32_t>(PEEP_WHEEL_SIZE, PEEP_NONE); ///< First peep due on each slot, linked through #wheel_next. On the heap, since a reset builds a whole world on the stack.
	/** Per peep, the next peep due on the same slot, PEEP_NONE at the end. Apart from Peep, so walking a slot reads 4 bytes a peep, not a whole record. */
	std::vector<uint32_t> wheel_next;
	std::vector<uint32_t> due; ///< Scratch buffer for the slot being processed.
	PeepLedger ledger;         ///< Riding peeps by trip.
	PeepStopWaits stop_waits;  ///< When the peeps waiting at each stop came there.

	PeepBuildings buildings;         ///< Rebuilt on load.
	std::vector<uint64_t> open_jobs; ///< A bit per tile, set where a building has a job open, so a hiring search skips full ones without a lookup. Rebuilt on load.
	PeepBlockTiles<WORKPLACE_BLOCK_BITS> workplace_blocks; ///< Houses and stores with jobs by 16x16 tile block, so a search within walking range reads a few blocks, not every tile. Rebuilt on load.
	PeepBlockTiles<WORKPLACE_BLOCK_BITS> industry_blocks;  ///< Industries other than stores, by the block of their work tile, kept apart so the frequent industry searches skip the houses. Rebuilt on load.
	btree::btree_set<std::pair<TownID, TileIndex>> town_homes; ///< Buildings with residents by town, so a town's home step reads only its own. Rebuilt on load.
	btree::btree_set<uint32_t> free; ///< Free peep slots. The lowest is taken first, so every client numbers new peeps alike. Rebuilt on load.
	bool populated = false;          ///< Peeps have moved into the map's houses. A new game, a scenario or a save without peeps gets them on its first tick.

	CommuteMatrix commutes;          ///< From the last finished pass. Link graph jobs read it for passenger demand.
	CommuteMatrix commutes_next;     ///< The pass in progress.
	CommuteMatrix shop_demand;       ///< Shopping trips and errand legs a day needing a ride between a home station and a store's, in 256ths, halving about every 2 peep days. Link graph jobs read it as commutes.
	std::vector<uint32_t> reach_groups; ///< Per station, the linked part of its passenger link graph at the last labelling (pass start, or a new link mid-pass). Graphs never split, so membership alone does not prove a path.
	std::vector<TownID> reach_towns;    ///< Per station with a reach group, the town most of the people it covers belong to at the last labelling, as the planner names a node's town.
	std::vector<std::pair<uint32_t, TileIndex>> group_jobs; ///< Houses and stores with jobs near a station of each reach group at the last labelling, sorted. Where job seekers look beyond walking range.
	std::vector<std::pair<uint32_t, TileIndex>> group_industries; ///< Industries other than stores, near a station of each reach group at the last labelling, sorted, which job seekers try first.
	std::vector<IndustryID> new_industries; ///< Industries other than stores built since the last link check, which hire from the homes in reach at the next (#HireForNewIndustries).
	std::vector<std::pair<uint32_t, TownID>> group_towns; ///< Each reach group with the towns of its stations, sorted. Rebuilt from reach_groups and reach_towns whenever they change, so never saved.
	std::vector<uint32_t> linked_groups; ///< Reach groups of two or more stations, sorted. Rebuilt with group_towns.
	uint32_t commute_cursor = 0;     ///< Next peep the pass looks at.

	LeisureOrigins leisure;          ///< From the last finished pass. Link graph jobs read it for passenger demand.
	LeisureOrigins leisure_next;     ///< The pass in progress.
	LeisureTables leisure_tables;
	FamilyOrigins family;            ///< From the last finished pass, like leisure.
	FamilyOrigins family_next;       ///< The pass in progress.
	FamilyTables family_tables;
	TourOrigins tours;               ///< From the last finished pass, like leisure.
	TourOrigins tours_next;          ///< The pass in progress.
	TourTables tour_tables;
	btree::btree_map<uint32_t, PeepStay> stays; ///< Peeps on a long trip and the bed they booked, from setting off until the stay ends.
	btree::btree_map<TownID, uint32_t> guests; ///< Beds booked in each town, counted from the stays of guests not with family. Rebuilt on load.
	btree::btree_map<TownID, uint32_t> hotel_demand; ///< Trips each town turned away for full beds that no hotel it started answers yet, in 256ths of a trip.
	btree::btree_map<std::pair<TownID, TownID>, uint32_t> interest; ///< How much peeps of the first town have heard of the second from their adventurers, in 256ths of a visit.
	btree::btree_map<TownID, TownSights> sights; ///< Rebuilt on load.
	PeepBlockTiles<WORKPLACE_BLOCK_BITS> park_blocks; ///< The north tiles of completed parks, fountains and statues, so a stroll reads a few blocks. Rebuilt on load.
	btree::btree_map<TownID, TownMood> moods;    ///< By the town whose figures count the rides, see FiguresTown.
	btree::btree_map<std::pair<TownID, CompanyID>, CompanyMood> company_moods; ///< Each company's part of the moods, which sets its rating target.
	btree::btree_map<PeepMissKey, uint32_t> misses; ///< Rides missed, in 256ths of a ride, fading with the moods.
	PeepCouncils councils; ///< The town councils' items and the month's counters they pay by.
	btree::btree_map<TownID, TownVisitors> visitors;      ///< From the last finished commute pass.
	btree::btree_map<TownID, TownVisitors> visitors_next; ///< The pass in progress.
	/** Rating each company owes each town for its peeps it stranded, in 256ths of a point, fading back. Negative for stranded peeps it brought home. */
	btree::btree_map<std::pair<TownID, CompanyID>, int32_t> stranding_debts;
	btree::btree_map<uint32_t, PeepStranding> strandings; ///< Peeps stranded on their current trip whose last carrier paid for it. Each has stranded days.
	btree::btree_map<IndustryID, PeepCrew> crews; ///< One per industry once peeps have moved in.
	btree::btree_map<TileIndex, PeepEmptyHome> empty_homes; ///< By north tile.
	btree::btree_map<TownID, uint32_t> empty_home_towns; ///< Empty homes per town, so the growth check reads no list. Rebuilt on load.
	btree::btree_map<TileIndex, PeepContainer> containers; ///< Container homes by tile.
	btree::btree_map<TileIndex, TownID> sent_homes; ///< Homes a city's growth step started in a sleeper town, by north tile, with that city, until they fill.
	/** Container homes by town, the homes each town owes, which a later corridor deal can add to. Rebuilt on load. */
	btree::btree_set<std::pair<TownID, TileIndex>> town_containers;
	btree::btree_map<std::pair<TownID, CompanyID>, int32_t> displaced_debts; ///< Sum of the containers' debts by town and company. Rebuilt on load.
	btree::btree_map<TileIndex, PeepCorridorHouse> corridor_houses; ///< Houses ordered cleared, by north tile.
	btree::btree_map<std::pair<TownID, CompanyID>, uint16_t> corridor_orders; ///< Each running corridor order with the homes its town cleared so far.
	btree::btree_map<TileIndex, std::pair<TownID, CompanyID>> corridor_cleared; ///< Owned land a running order cleared, drawn in its outline until the order ends.
	btree::btree_set<std::pair<TownID, TileIndex>> town_corridor; ///< Ordered houses with residents left, by town. Rebuilt on load.
	std::vector<std::pair<TileIndex, CompanyID>> corridor_tiles; ///< Tiles the corridor outlines go round, sorted, with the company whose colour draws each. Rebuilt on load.
	btree::btree_map<DepotID, PeepDepot> depots; ///< Depots with jobs, from the first link check after each is built.
	btree::btree_map<DepotID, PeepFuelTank> depot_tanks; ///< Depot fuel tanks, from their first delivery or fill. Every other depot's is empty.
	btree::btree_map<StationID, PeepFuelTank> farm_tanks; ///< The pool of each airport's fuel farms, from its first delivery or fill.
	btree::btree_set<StationID> tank_accepting; ///< Stations whose owner's tanks made them accept fuel at their last acceptance update, for the news. Not saved.
	btree::btree_set<StationID> credit_holding; ///< Stations a power credit made take coal at their last acceptance update, for the news. Not saved.
	PeepCoalPools coal_pools;                         ///< The coal pools the hourly pass set. Not saved, read only in its tick.
	std::optional<ScaledTickCounter> coal_pools_tick; ///< When the hourly pass set #coal_pools.
	btree::btree_map<std::pair<IndustryID, CompanyID>, PeepPowerCredit> power_credits; ///< By power station and company, from the company's first charge in the station's reach.
	PeepFuelMarket fuel_market; ///< The market price of liquid fuel.
	btree::btree_map<VehicleID, PeepDepotRefusal> depot_refusals; ///< Vehicles a short depot did not service on their last visit.
	btree::btree_map<CompanyID, PeepHq> hqs; ///< Built HQs with jobs, from the first link check after each is built.
	btree::btree_map<StationID, PeepStation> stations; ///< Stations with jobs, from the first link check after an order stops there or a hangar opens.
	btree::btree_map<VehicleID, StationID> aircraft_bases; ///< The airport whose hangar each aircraft was last built in or entered.
	PeepCompanyMarks company_marks; ///< What changed since the last link check that a company site's jobs are counted from.
	std::vector<TileIndex> company_hires; ///< Company workplaces whose jobs grew or that opened since the last link check, which hire at the next.
	btree::btree_set<std::tuple<StationID, CargoType, IndustryID>> takers_off; ///< Industries a station no longer delivers a cargo to. Every other taker is on.
	btree::btree_set<std::tuple<StationID, CargoType, IndustryID>> suppliers_off; ///< Industries whose cargo a station no longer takes in. Every other supplier is on.
	btree::btree_map<TileIndex, PeepHeldJobs> company_held; ///< Each counted company site's recent highest jobs, by workplace tile.
	btree::btree_map<PeepRosterKey, PeepRoster> rosters; ///< Shift rosters of company sites, by workplace tile and staff.
	btree::btree_map<VehicleID, PeepVehicleCrew> vehicle_crews; ///< Crews of the vehicles drivers run, from their count or their start.
	btree::btree_map<TileIndex, PeepHeldJobs> driver_held; ///< Each drivers' roster's recent highest team, day array only, by its workplace tile.
	btree::btree_set<TileIndex> driver_unreachable; ///< Drivers' rosters whose last hire found nobody who can reach their duties.
	btree::btree_map<uint32_t, VehicleID> driver_aboard; ///< The vehicle each driver aboard one crews, from #vehicle_crews. Rebuilt on load.
	btree::btree_set<uint32_t> driver_test_cut; ///< Drivers a test command cut off from their duties. Not saved.
	btree::btree_set<TileIndex> driver_test_cut_sites; ///< Drivers' rosters a test command cut off from every home. Not saved.
	btree::btree_map<StationID, uint> port_escorts_test; ///< A test command's count of escorts a port runs at once in place of its staff's, by station, under an invalid id for every port. Not saved.
	bool driver_test_waived = false; ///< A test command lets every vehicle leave without its crew, for set line checks on maps with no homes. Not saved.
	btree::btree_map<StationID, PeepHours> station_hours; ///< The hours a running vehicle stops at each company station, from the last count.
	btree::btree_map<StationID, PeepStationTraffic> station_traffic; ///< Passengers and freight each company station handled, today and on the last whole peep day.
	btree::btree_map<VehicleID, DepotID> depot_bases; ///< The depot each front vehicle was last built in or entered, where it is based unless its line waits in its own.
	PeepStores stores; ///< Groceries by work tile, with their stock.
	PeepBlockTiles<STORE_BLOCK_BITS> store_blocks; ///< Groceries by 32x32 tile block, so the shopping search reads a few blocks. Rebuilt on load.
	btree::btree_set<std::pair<TownID, TileIndex>> town_stores;    ///< Groceries by town, so a town's step and its growth check read only its own. Rebuilt on load.
	/** Each town's part of each grocery's use a peep day, whatever town the grocery is, set at the town's home step and when one of its stores opens or closes. Each shelf of a grocery holds the sum as its use. */
	btree::btree_map<std::pair<TownID, TileIndex>, uint32_t> grocery_parts;
	PeepWareShelves ware_shelves; ///< Kept apart from the groceries, whose indexes the shopping search, growth and news read.
	btree::btree_set<std::tuple<TownID, PeepWare, TileIndex>> town_ware_shelves; ///< The same by town and ware, so a town's step splits each ware's use over its stores. Rebuilt on load.
	btree::btree_set<std::pair<PeepWare, TileIndex>> errand_shelves; ///< The goods, medicine and meal shelves by ware, for the nearest store keeping one when none holds a portion. Rebuilt on load.
	btree::btree_set<std::pair<PeepWare, TileIndex>> stocked_shelves; ///< Those of them holding a portion, so a goods trip or clinic visit reads only stores it can buy from. Rebuilt on load.
	btree::btree_set<TileIndex> meal_groceries; ///< Groceries that serve meals off their food shelves, as the village shop does. Rebuilt on load.
	PeepBlockTiles<STORE_BLOCK_BITS> eatery_blocks; ///< Cafés and restaurants with a meal shelf, and the meal groceries, so a walk to a meal reads a few blocks. Rebuilt on load.
	btree::btree_map<IndustryID, PeepRestaurant> restaurants; ///< Restaurants with a flag set, by industry.
	btree::btree_map<IndustryID, PeepPowerStation> power_stations; ///< Power stations that a town wanted coal of at the last pass or that hold part of a unit of coal.
	btree::btree_map<TownID, TownPower> town_power; ///< Every town with residents at the last power pass, its need the whole town's.
	/** The north tiles of the homes each town started at or past its founding size that still stand unfinished, oldest first, which its yards' materials finish. */
	btree::btree_map<TownID, std::vector<TileIndex>> building_sites;
	btree::btree_map<TownID, PeepSitePace> site_paces; ///< How fast each town starts sites, which sizes its builders' yards' rooms. None for a town at 0.
	/** The wares each peep out on a goods trip or clinic visit still looks for, from setting off until the trip is counted, so a store out of one sends it on to the next. */
	btree::btree_map<uint32_t, PeepWares> errands;
	btree::btree_map<VehicleID, PeepVan> vans; ///< Company vans out on their routes, by vehicle (DESIGN.md Drivers and company vans).
	btree::btree_map<uint32_t, PeepCar> cars; ///< Private cars out, by their owner (docs/design/private-cars.md).
	btree::btree_map<VehicleID, uint32_t> car_drivers; ///< Who drives each private car on the road. Rebuilt on load.
	btree::btree_set<std::pair<ScaledTickCounter, uint32_t>> car_ready; ///< When each waiting or lost car is due, with its owner. Rebuilt on load.
	std::vector<PeepVanRound> van_rounds; ///< Planned van rounds not yet out, by leave tick, those of one tick in planning order.
	btree::btree_map<VehicleID, PeepCrewBoat> crew_boats; ///< Crew boats out on their runs, by vehicle (DESIGN.md Sea industries).
	btree::btree_map<IndustryID, PeepWorkboat> workboats; ///< Fish farms' workboats, by farm (DESIGN.md Sea industries).
	btree::btree_map<IndustryID, PeepPlatform> platforms; ///< Offshore platforms' crew rotas, by industry, one for each platform crew.
	btree::btree_map<VehicleID, PeepPortBoat> port_boats; ///< Pilot boats and tugs out on their runs, by vehicle (docs/design/ports.md Build plan step 4).
	btree::btree_map<VehicleID, PeepEscort> escorts;      ///< Big ships' calls with pilot and tugs, by the big ship.
	btree::btree_map<TileIndex, PeepVanPeak> van_peaks; ///< Each drivers' base's most vans out at once, today and yesterday, which sets its van crew.
	FreightWaits freight_waits; ///< Where each freight vehicle without a line is on its wait for a call (DESIGN.md Freight waits off a line).
	FreightBook freight; ///< What each vehicle brings to which buyer and goes to fetch (DESIGN.md Freight waits off a line).

	/** Set whether the building at @p tile has a job open, after its jobs or workers change or it goes. */
	void SetOpenJob(TileIndex tile, bool open)
	{
		if (this->open_jobs.empty()) this->open_jobs.resize(Map::Size() / 64);
		AssignBit(this->open_jobs[tile.base() / 64], tile.base() % 64, open);
	}

	/** Whether a building at @p tile has a job open, false where none stands. */
	bool HasOpenJobAt(TileIndex tile) const
	{
		return !this->open_jobs.empty() && HasBit(this->open_jobs[tile.base() / 64], tile.base() % 64);
	}
};

/** Commute pass counters for the console. Never feeds game state. */
struct PeepCommuteStats {
	std::array<uint32_t, to_underlying(CommuteMode::End)> last{}; ///< Last finished pass. After a load, the first one only counts peeps seen since the load.
	std::array<uint32_t, to_underlying(CommuteMode::End)> next{};
};

/** Trip counters for the console since the last reset or load. Never feeds game state. */
struct PeepTripStats {
	ScaledTickCounter since = 0;
	uint64_t walked = 0;      ///< Trips on foot all the way.
	uint64_t no_station = 0;  ///< Trips skipped at home for lack of a station near home or the job.
	uint64_t no_route = 0;    ///< Trips skipped at home because the plan has no ride there.
	uint64_t no_return = 0;   ///< Trips skipped at home because the plan has no ride back.
	uint64_t retries = 0;     ///< Later looks for a ride to work by commuters who skipped the morning for want of a route.
	uint64_t late_rides = 0;  ///< Of those, the looks that found a ride both ways and set off.
	uint64_t boarded = 0;     ///< Passengers made.
	uint64_t arrived = 0;     ///< Let off at the stop they boarded for.
	int64_t bus_fares = 0;    ///< Fares peep riders paid at the end of a ride by road vehicle.
	uint64_t elsewhere = 0;   ///< Let off at another stop, or left waiting with no route.
	std::array<uint64_t, to_underlying(PeepLoss::End)> lost{};
	uint64_t stranded = 0;    ///< Strandings started.
	uint64_t walked_home = 0; ///< Stranded peeps who gave up waiting.
	uint64_t outings_near = 0;     ///< Outings on foot to a place near home.
	uint64_t outings_walked = 0;   ///< Outings to a station's area within walking range.
	uint64_t outings_ridden = 0;   ///< Outings that set off for a ride.
	uint64_t outings_no_ride = 0;  ///< Outings dropped because the plan has no ride there and back.
	uint64_t outings_stayed = 0;   ///< Outings dropped for want of anywhere to go near home.
	uint64_t strolls_park = 0;     ///< Strolls to a park in walk of home.
	uint64_t strolls_block = 0;    ///< Strolls round the block, to a building in walk and straight back.
	uint64_t strolls_stayed = 0;   ///< Strolls dropped for want of anywhere in walk.
	uint64_t dog_walks = 0;        ///< Of the strolls, dog owners'.
	uint64_t school_walked = 0;    ///< Kids who walked to school.
	uint64_t school_escorted = 0;  ///< Of those, young kids a parent walked there on the way to work.
	uint64_t school_rode = 0;      ///< Kids who rode to school.
	uint64_t school_rode_away = 0; ///< Of those, kids of a town with no school who rode to another town's.
	uint64_t school_rode_home = 0; ///< Kids who rode home from school.
	uint64_t school_none = 0;      ///< Kids home for want of a school in any town.
	uint64_t school_no_way = 0;    ///< Kids home for want of a walk or a ride both ways to school.
	uint64_t study_walked = 0;     ///< Students who walked to a university.
	uint64_t study_rode = 0;       ///< Students who rode to a university.
	uint64_t study_arrived = 0;    ///< Students who reached class.
	uint64_t study_rode_home = 0;  ///< Students who rode home from class.
	uint64_t study_none = 0;       ///< Students home with no university in reach, who study elsewhere.
	uint64_t study_far = 0;        ///< Students who missed class because the rides there and back are untimed or pass the outing limit.
	uint64_t study_no_way = 0;     ///< Students who missed class for want of a walk or a ride both ways.
	uint64_t study_no_back = 0;    ///< Of those, students with a ride there but none back.
	uint64_t family_visits = 0;    ///< Outings to a family town, counted in the outing kinds above too.
	uint64_t family_no_route = 0;  ///< Family visits dropped because the plan has no route to the family town.
	uint64_t family_late = 0;      ///< Family visits put off because no ride there fits before midnight, made ordinary outings instead.
	uint64_t driven = 0;           ///< Night shift trips the employer drove from home or work, for want of a planned ride.
	uint64_t roster_on_time = 0;   ///< Roster workers in by their duty's start.
	uint64_t roster_late = 0;      ///< Roster workers in after it.
	uint64_t roster_late_ticks = 0;
	uint64_t roster_very_late = 0; ///< Of the late, those over an hour late, drivers left out.
	uint64_t roster_late_quits = 0; ///< Roster workers who quit after too many shifts in a row missed or over an hour late.
	uint64_t roster_driven = 0;    ///< Roster trips the employer drove, to a duty or home from one, for want of a ride or of a service at that hour.
	uint64_t roster_unserved = 0;  ///< Of them, those with a planned ride whose stop no vehicle served at that hour.
	uint64_t roster_rest_days = 0; ///< Rest days roster workers planned.
	uint64_t roster_missed = 0;    ///< Roster duties missed by workers home only once they were under way.
	uint64_t roster_skipped = 0;   ///< Duties skipped since nothing got the worker there on time, or home from a shift plant.
	uint64_t roster_skipped_early = 0; ///< Of them, duties starting before noon.
	uint64_t drivers_hired = 0;    ///< Peeps hired to drive company vehicles.
	uint64_t drivers_let_go = 0;   ///< Drivers let go because their duty is out of their reach.
	uint64_t driver_reliefs = 0;   ///< Drivers relieved aboard by the next one.
	uint64_t standby_covers = 0;   ///< Standbys who took a duty whose driver was not in.
	uint64_t first_duties = 0;     ///< Drivers sent to a duty of a vehicle new to its base's roster, before the roster gives it one.
	uint64_t drivers_late_in = 0;  ///< Drivers in for a vehicle duty 3 h or more after its start.
	uint64_t drivers_kept_on = 0;  ///< Drivers relieved or let off 3 h or more past their duty's end.
	uint64_t driver_holidays = 0;  ///< Drivers whose summer holiday their base booked.
	uint64_t driver_trips_refused = 0; ///< Holidays and family trips of drivers refused for want of a standby to cover their duties.
	uint64_t away_duties = 0;      ///< Duties of drivers away that their seat gave up for a standby to cover.
	uint64_t away_covers = 0;      ///< Standbys sent to such a duty.
	uint64_t driver_handovers = 0; ///< Drivers who left their vehicle at a stop for the night.
	uint64_t home_from_stop_walked = 0; ///< Drivers off at a stop who went home on foot, for want of a van.
	uint64_t home_from_stop_van = 0;    ///< Drivers off at a stop whom a van's home round took home.
	uint64_t parked_on_time = 0;   ///< Drivers who boarded a vehicle left at a stop for the night by their duty's start.
	uint64_t parked_late = 0;      ///< Drivers who boarded it after their duty's start.
	uint64_t picked_up = 0;        ///< Night workers the employer picked up after a ride fell through.
	uint64_t days_off = 0;         ///< Workers who took the day off for a trip.
	uint64_t holidays = 0;         ///< Workers who set off on their summer holiday.
	uint64_t festival_strolls = 0;  ///< Strolls to a festival in the town centre.
	uint64_t festival_guests = 0;   ///< Guests who walked from their bed to a festival evening.
	uint64_t festival_day_trippers = 0; ///< Day-trippers who walked from their visit to a festival evening.
	uint64_t festival_day_trip_visits = 0;   ///< Visits day-trippers began in another town on its festival day.
	uint64_t festival_day_trip_evenings = 0; ///< Of those, visits held on for the evening crowd.
	std::array<uint64_t, 3> festival_crowd_leaves{}; ///< Day-trippers leaving a festival crowd for home on foot, by ride, and with no way home.
	uint64_t festival_arrivals = 0; ///< Peeps who reached a centre on its festival evening, by any way.
	uint64_t tours_festival = 0;    ///< Tourism trips that set off for a town on its festival days.
	uint64_t holiday_stays = 0;    ///< Of those, the holidays that booked a stay.
	std::array<uint64_t, PEEP_WEEK_DAYS> week_days{};   ///< Peep days begun, by day of the week.
	std::array<uint64_t, PEEP_WEEK_DAYS> work_trips{};  ///< Workers who set off for their job, by day of the week.
	std::array<uint64_t, PEEP_WEEK_DAYS> outings_out{}; ///< Outings begun from home or a bed, by day of the week.
	std::array<uint64_t, PEEP_WEEK_DAYS> school_runs{}; ///< Kids who set off for school, by day of the week.
	std::array<uint64_t, PEEP_WEEK_DAYS> study_runs{};  ///< Students who set off for a university, by day of the week.
	std::array<uint64_t, PEEP_WEEK_DAYS> shop_work_trips{};    ///< Of the work trips, those to a shop with homes above, by day of the week.
	std::array<uint64_t, PEEP_WEEK_DAYS> shop_outside_trips{}; ///< Of those, the workers who live elsewhere.
	uint64_t kids_away = 0;        ///< Kids who set off from home on a ride to another town, school runs aside.
	uint64_t kids_away_errands = 0; ///< Of those, kids on an errand.
	uint64_t kids_clinic_escorted = 0; ///< Kids an adult of their home took to a clinic in another town, with none stocked in their own.
	uint64_t kids_clinic_no_adult = 0; ///< Kids' clinic visits left for another day, with none stocked in their town and no adult of their home free to go.
	uint64_t kids_errands_skipped = 0; ///< Kids' errands and shopping left undone, with no store of their kind holding stock in the kid's town.
	uint64_t tours_day = 0;        ///< Tourism trips there and back in a day that set off.
	uint64_t tours_overnight = 0;  ///< Tourism trips with a stay that set off.
	uint64_t tours_full = 0;       ///< Tourism trips dropped because every bed in the town was booked.
	uint64_t tours_no_ride = 0;    ///< Tourism trips dropped because the plan has no ride there and back.
	uint64_t tours_none = 0;       ///< Tourism trips with no town to go to, made ordinary outings instead.
	uint64_t tours_turned_back = 0; ///< Trips with a stay that turned back before the guest reached its bed, which gave the bed back at once.
	uint64_t family_trips = 0;     ///< Family visits too far for a day, planned as a trip the next morning.
	uint64_t family_stays = 0;     ///< Trips with a stay that sleep at the family's, taking no bed.
	uint64_t hotels_started = 0;   ///< Hotels towns started building.
	uint64_t stores_started = 0;   ///< Stores towns started building, due by their count or for homes past the shopping walk.
	uint64_t stores_replacing = 0; ///< Of those, stores built over homes and workplaces for want of free land.
	uint64_t stores_no_site = 0;   ///< Store steps that found nowhere to build any store the town is due.
	uint64_t far_groceries = 0;    ///< Of the stores started, groceries for residents past the shopping walk from every grocery.
	uint64_t far_groceries_no_site = 0; ///< Steps that found nowhere for such a grocery that brings one of those homes within the walk.
	std::array<uint64_t, 2> satellite_steps{};    ///< Growth steps of towns with room for a satellite, second where the town likes a company's line there.
	uint64_t satellite_liked_looks = 0;           ///< Steps that looked for a site by the liked companies' stations alone.
	uint64_t satellites_liked = 0;                ///< Satellites those looks started.
	std::array<uint64_t, 2> satellite_searches{}; ///< Steps that searched by any company's station, else a road, as without liking, second in towns that like a line there.
	std::array<std::array<uint64_t, 2>, 2> satellites_started{}; ///< Satellites those searches started, first index as above, second on a road in the band (0) or by a station (1).
	uint64_t nights = 0;           ///< Nights guests stayed over.
	uint64_t guest_outings = 0;    ///< Outings guests set off on from their beds, counted in the outing kinds above too.
	uint64_t stays_given_up = 0;   ///< Guests who could not get back to their bed and went home early.
	uint64_t worker_days_away = 0; ///< Workdays workers spent on trips, one per trip plus one per night away.
	uint64_t stranded_days = 0;    ///< Days peeps spent stranded that their last carrier paid for.
	uint64_t rescued = 0;          ///< Stranded peeps brought back by a company other than the one that stranded them.
	std::array<uint64_t, 2> zone_walks{};          ///< Walks to a stop (first) and from one (second) timed along the stop's walk zone.
	std::array<uint64_t, 2> zone_walk_ticks{};     ///< Their ticks.
	std::array<uint64_t, 2> zone_walk_line_ticks{}; ///< The ticks the same walks took in a straight line from the station sign.
	std::array<uint64_t, 2> line_stop_walks{};     ///< Walks to or from a stop whose other end the zone does not reach, timed in a straight line.
	uint64_t zone_walks_gained = 0;   ///< Peeps at a stop that walked on since its zone reaches the target, where the straight walk would not.
	uint64_t zone_walks_lost = 0;     ///< Peeps at a stop that did not walk on since its zone misses the target, where the straight walk would.
	uint64_t zone_walks_lost_shopping = 0; ///< Of those, shoppers, whose straight walk is SHOP_WALK_TILES.
	uint64_t rating_moved = 0;     ///< Ride searches, there or back, where the home town's ratings picked another stop than the nearest with a ride.
	std::array<uint64_t, PEEP_RIDE_KINDS> later_stops{}; ///< Outing, family and trip draws that read a stop past the one they count at, which the plan has not reached.
	uint64_t industry_hires = 0;   ///< Job seekers who took an industry job.
	uint64_t industry_switches = 0; ///< Workers who left a house job for an industry job.
	uint64_t online_hires = 0;     ///< Job seekers a new link or industry hired at once (DESIGN.md Jobs found online).
	uint64_t online_switches = 0;  ///< Workers a new link or industry moved from a house job to an industry job at once.
	uint64_t online_same_day = 0;  ///< Of the peeps hired or moved at once, those who look for their way to the new job that day.
	uint64_t walks_broken = 0;     ///< Workers whose kept walk to work failed its daily check.
	uint64_t walks_broke_ride = 0; ///< Of those, the workers who rode to the same job, or were driven to a night shift.
	std::array<uint64_t, 2> walk_job_switches{}; ///< Of those, the workers with no ride there who found another job that day, then workers near a job with no walk there who found one after a skipped day.
	uint64_t walks_broke_skipped = 0; ///< Of those, the workers who found neither and skipped the day.
	uint64_t spoiled = 0;          ///< Perishable input thrown out for passing its shelf life.
	uint64_t intakes_closed = 0;     ///< Times a factory closed its intake to a cargo.
	uint64_t homes_emptied = 0;    ///< Homes whose residents all left for unmet needs or want of power.
	uint64_t homes_emptied_power = 0; ///< Of those, the homes emptied for want of power.
	uint64_t homes_refilled = 0;   ///< Empty homes peeps moved back into.
	uint64_t homes_demolished = 0; ///< Empty homes that came down.
	uint64_t residents_displaced = 0; ///< Residents a company, no one or their town clearing for a new building cleared out of their homes.
	uint64_t residents_moved = 0;     ///< Residents a shedding town sent to a container camp in another town.
	uint64_t sleeper_steps = 0;       ///< Growth steps a city sent to a sleeper town that built a home there.
	uint64_t full_home_steps = 0;     ///< Home tries that found no free plot, so they looked for a sleeper town.
	uint64_t sleeper_movers = 0;      ///< City workers who moved into a sleeper town's home, each swapped for a newcomer in the city.
	uint64_t containers_built = 0;    ///< Container homes put up for them.
	uint64_t residents_rehoused = 0;  ///< Residents who moved from a container home into a new home.
	uint64_t displaced_left = 0;      ///< Displaced residents who left the map: no land for a container, waited too long, or shed.
	uint64_t corridor_rehoused = 0;   ///< Residents who moved from a house ordered cleared into a new home.
	uint64_t corridor_cleared = 0;    ///< Ordered houses the town cleared once their residents were gone.
	uint64_t shop_walked = 0;      ///< Shopping trips that set off on foot.
	uint64_t shop_ridden = 0;      ///< Shopping trips that set off to ride.
	uint64_t shop_no_ride = 0;     ///< Shopping trips dropped because no grocery with food in range could be walked or ridden to.
	uint64_t shop_no_food = 0;     ///< Shopping trips dropped because no grocery in range had food.
	uint64_t shop_full = 0;        ///< Shoppers who found every food.
	uint64_t shop_short = 0;       ///< Shoppers who found some foods but not all.
	uint64_t shop_empty = 0;       ///< Shoppers whose grocery had nothing left, or was gone, when they got there.
	/** Goods trips (first) and clinic visits (second): set off walking or riding, dropped for want of a ride or of stock in reach, went on to another store, then found all, some or none. */
	struct ErrandStats {
		uint64_t walked = 0;
		uint64_t ridden = 0;
		uint64_t no_ride = 0;
		uint64_t no_stock = 0;
		uint64_t went_on = 0;
		uint64_t full = 0;
		uint64_t some = 0;
		uint64_t none = 0;
		uint64_t taken = 0; ///< Wares they took home, in #PEEP_FOOD_DAY parts.
	};
	std::array<ErrandStats, 3> errands{}; ///< Goods trips, clinic visits and meals out.
	/** Workers' lunches: eaten with every food, with some, missed at an eatery in walk with no stock, or brought from home with none in walk. */
	struct LunchStats {
		uint64_t full = 0;
		uint64_t some = 0;
		uint64_t missed = 0;
		uint64_t brought = 0;
		uint64_t walked = 0; ///< Lunches eaten away from the job's own place, walked to and back.
		uint64_t taken = 0; ///< Food they ate, in #PEEP_FOOD_DAY parts.
		uint64_t crew_missed = 0; ///< Of the missed, industry crews'.
		uint64_t crew_brought = 0; ///< Of the brought, industry crews'.
	};
	LunchStats lunches{};
	uint64_t tastings = 0;       ///< Tourists' tasting meals at restaurants that draw visitors.
	uint64_t tasting_taken = 0;  ///< Food they ate, in #PEEP_FOOD_DAY parts.
	btree::btree_map<TownID, uint64_t> town_tastings{}; ///< The tasting meals by the restaurant's town.
	/** Retirees' breakfasts and tapas at the bar, each counted as a lunch is, or eaten at home with no eatery in walk. */
	struct BarStats {
		uint64_t walked = 0;
		uint64_t full = 0;
		uint64_t some = 0;
		uint64_t missed = 0;
		uint64_t at_home = 0;
	};
	std::array<BarStats, 2> bar{}; ///< Breakfasts, then tapas.
	uint64_t bar_taken = 0; ///< Food they ate at the bar, in #PEEP_FOOD_DAY parts.
	/** By home town, the food its residents took home from groceries, ate at evening meals and ate at lunch or the bar, in #PEEP_FOOD_DAY parts. */
	btree::btree_map<TownID, std::array<uint64_t, 3>> town_food{};
	/** Each town's trips that set off for it on its festival days, those days, the trips on its other days and those days. */
	btree::btree_map<TownID, std::array<uint64_t, 4>> festival_trips{};
	uint64_t food_delivered = 0;   ///< Food stations delivered to groceries, in #PEEP_FOOD_DAY parts.
	uint64_t food_sold = 0;        ///< Food shoppers took home and the residents up to the founding sizes drew, in #PEEP_FOOD_DAY parts.
	uint64_t food_spoiled = 0;     ///< Perishable food thrown out past its shelf life, in #PEEP_FOOD_DAY parts.
	uint64_t store_intakes_closed = 0; ///< Times a grocery closed its intake to a food.
	uint64_t ware_delivered = 0;   ///< Wares stations delivered to stores, in #PEEP_FOOD_DAY parts. Building materials count apart.
	uint64_t ware_sold = 0;        ///< Fuel residents used up at their towns' home steps, in #PEEP_FOOD_DAY parts.
	uint64_t founding_food = 0;    ///< Food the residents up to the founding sizes drew off the groceries' shelves, in #PEEP_FOOD_DAY parts.
	uint64_t founding_wares = 0;   ///< Fuel, goods, medicine and meals they drew off the stores' shelves, in the same parts.
	uint64_t founding_short = 0;   ///< What they wanted to draw and the shelves did not leave them, in the same parts.
	uint64_t ware_spoiled = 0;     ///< Perishable wares thrown out past their shelf life, in #PEEP_FOOD_DAY parts.
	uint64_t ware_intakes_closed = 0; ///< Times a store closed its intake to a ware other than a building material.
	uint64_t material_delivered = 0; ///< Building materials stations delivered to builders' yards, in #PEEP_FOOD_DAY parts of a person's share.
	uint64_t material_used = 0;    ///< Building materials sites took, in the same parts.
	uint64_t sites_started = 0;    ///< Homes started as building sites.
	uint64_t sites_paid = 0;       ///< Sites their yards' materials finished at once.
	uint64_t sites_built = 0;      ///< Sites that finished at the old pace.
	uint64_t sites_cleared = 0;    ///< Sites pulled down before they finished.
	uint64_t power_burned = 0;     ///< Coal power stations burned for the towns in their reach, in kilograms.
	uint64_t power_short = 0;      ///< Coal the towns needed at the power passes and did not get, in kilograms.
	uint64_t power_founding = 0;   ///< Of the coal burned, what the residents up to the founding sizes got, in kilograms.
};

/** Wall-clock cost of the peep tick, for the console report only. Never feeds game state. */
struct PeepTickStats {
	uint64_t ticks = 0;
	uint64_t events = 0;
	uint32_t max_events = 0;
	double total_us = 0;
	double max_us = 0;
	double power_us = 0;     ///< The last daily power pass.
	double power_max_us = 0;
	double power_total_us = 0;
	uint64_t power_passes = 0;
	double homes_total_us = 0; ///< Time spent in home steps, each step timing all its towns at once.
	double homes_max_us = 0;
	uint64_t home_steps = 0;
	double company_max_us = 0;  ///< The dearest link check recount and hire of company sites.
	double midnight_jobs_max_us = 0; ///< The dearest midnight recount of company sites.
	std::array<double, 5> max_parts_us{}; ///< The peak tick's cost by part: events, sweeps, commute pass, town homes, the rest.
	uint32_t max_tick_events = 0; ///< Events on the peak tick.
	ScaledTickCounter max_tick = 0;
};

extern PeepWorld _peep_world;
extern PeepTickStats _peep_tick_stats;
extern PeepCommuteStats _peep_commute_stats;
extern PeepTripStats _peep_trip_stats;
/** Industry whose crew and stocks the daily update logs, for the peeps_watch test command. Never feeds game state. */
extern IndustryID _peep_watch_industry;

TownID PeepHomeTown(const Peep &peep);

void RebuildPeepSchedule();

#endif /* PEEPS_PEEP_WORLD_H */
