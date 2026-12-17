/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep.h Town residents simulated one by one. A peep costs CPU only when its state changes. The hooks the rest of the game calls, and the types they carry. The world itself is in peep_world.h. */

#ifndef PEEPS_PEEP_H
#define PEEPS_PEEP_H

#include "peep_type.h"
#include "../core/enum_type.hpp"
#include "../cargo_type.h"
#include "../company_type.h"
#include "../date_type.h"
#include "../depot_type.h"
#include "../direction_type.h"
#include "../engine_type.h"
#include "../money_type.h"
#include "../source_type.h"
#include "../house_type.h"
#include "../industry_type.h"
#include "../station_type.h"
#include "../strings_type.h"
#include "../tile_type.h"
#include "../tilearea_type.h"
#include "../town_type.h"
#include "../vehicle_type.h"

#include <array>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

class CommandCost;
struct CargoPacket;
struct Depot;
struct FreightTaker;
struct HouseSpec;
struct Industry;
struct IndustryTileLayoutTile;
struct OrthogonalTileArea;
struct RoadVehicle;
struct Station;
struct TownStationCompanies;

/** Ticks per peep minute, so a peep day takes about 19.5 real minutes (DESIGN.md Longer peep day). */
static constexpr uint PEEP_TICKS_PER_MINUTE = 30;
static constexpr uint PEEP_TICKS_PER_HOUR = PEEP_TICKS_PER_MINUTE * 60;
static constexpr uint PEEP_TICKS_PER_DAY = PEEP_TICKS_PER_HOUR * 24;
/** A new game opens at 7:00 on the peep clock, in daylight as the morning commute starts. */
static constexpr uint PEEP_NEW_GAME_TICKS = PEEP_TICKS_PER_MINUTE * 7 * 60;
/** Days of the peep week, which runs from day 0, a new game's first, a Monday (DESIGN.md Weekends and summer holidays). */
static constexpr uint PEEP_WEEK_DAYS = 7;

/** The longest walk to work or on an outing, in tiles walked over the walk graph. */
static constexpr uint PEEP_WALK_TILES = 10;
/** Walking pace, 2 real seconds a tile, half a town bus's, so the longest walk takes about 25 minutes. */
static constexpr uint PEEP_WALK_TICKS_PER_TILE = 74;
/** Days a stranded peep waits for a ride home before walking. */
static constexpr uint8_t PEEP_STRANDED_DAYS = 3;
/** Travel ticks per tile assumed on a link no vehicle has timed yet, about a train's pace. */
static constexpr uint PEEP_UNTIMED_LINK_TICKS_PER_TILE = DriveTicks(VehicleType::Train, 30u);
/*
 * The ride limits stay in ticks whatever the clock's or the vehicles' pace, so faster vehicles reach farther (DESIGN.md Longer peep day). An outing that
 * leaves at 7:00 with the longest visit is home well before midnight.
 */
/** Longest ride there and back an outing takes. The planner looks no further. */
static constexpr uint PEEP_OUTING_MAX_RIDE_TICKS = 9'240;
/** Longest ride there and back a tourism day trip takes. The planner keeps homebodies within it. */
static constexpr uint PEEP_TOUR_DAY_MAX_RIDE_TICKS = 7'260;
/** Longest ride one way a tourism trip takes, well short of the time after which the vehicle sweep lets riders off. The planner looks no further. */
static constexpr uint PEEP_TOUR_MAX_RIDE_TICKS = 15'840;
/** Towns with fewer residents build no hotels, as their own beds put up their few guests. */
static constexpr uint32_t PEEP_GUESTHOUSE_MIN_TOWN_RESIDENTS = 300;
/** Towns with fewer residents build no hotel bigger than a tile, so big hotels stand in cities. */
static constexpr uint32_t PEEP_HOTEL_MIN_TOWN_RESIDENTS = 2000;
/** The share of a town's new buildings that are hotels counts in these parts. */
static constexpr uint PEEP_HOTEL_SHARE_ONE = 1024;
/** A trip an adventurer arrives on raises its town's interest in the place by this much. */
static constexpr uint32_t PEEP_INTEREST_PER_VISIT = 256;

/** Output, contractor and turnout shares count in these parts. */
static constexpr uint PEEP_OUTPUT_ONE = 256;

/** Peep days a perishable delivery to a factory keeps, including the day it came. */
static constexpr uint PEEP_STOCK_DAYS = 3;
/** Peep days perishable food keeps on a store's shelf, including the day it came. */
static constexpr uint PEEP_SHELF_DAYS = 7;

/** A station asking the freight planner for an even share of a cargo asks for this many parts. */
static constexpr uint8_t PEEP_WANT_EVEN = 16;
/** The least a station asks the freight planner for: a factory with its stock full, or a stop whose takers are all switched off. Never none, since only a closed intake turns cargo away. */
static constexpr uint8_t PEEP_WANT_LEAST = PEEP_WANT_EVEN / 8;
/** Delivery paces, sales and needs count in these parts of a unit a peep day. */
static constexpr uint PEEP_PACE_ONE = 16;

/** One input of a factory: what it works off, the deliveries that set its pace, and its intake. The stock itself is the input's waiting cargo. */
struct PeepStock {
	uint32_t average = 0;   ///< Recent deliveries per peep day, in sixteenths of a unit, which set the crew's pace and the warehouse.
	uint32_t delivered = 0; ///< Delivered so far today.
	uint32_t carry = 0;     ///< Part of a unit of work left over from the last peep hour.
	std::array<uint16_t, PEEP_STOCK_DAYS> ages{}; ///< A perishable stock by the peep day it came, today's first. Sums to the stock.
	bool closed = false;    ///< The intake is closed, so the industry refuses this cargo.
};

/** Whether a product's buyers set what its industry makes of it, and why not (DESIGN.md Linked production). */
enum class PeepLinkState : uint8_t {
	Unset,   ///< No rate pass since the industry started, so it makes what its crew can.
	NoStop,  ///< No stop takes it, so it fills the producer store.
	NoBuyer, ///< Its stops are in no network of the cargo, or no taker is in one.
	NoNeed,  ///< Takers are in reach, and none needs any.
	Linked,  ///< It makes its share of its networks' need.
	End,
};

/** Who a product's buyers are, for its plant's input line (DESIGN.md One demand rule). */
enum class PeepBuyerKind : uint8_t {
	None,
	Stores,
	Factories,
	Platforms,
	FuelTanks,
	Towns,
	Mixed, ///< Buyers of more than one kind.
	End,
};

/** What an industry is allowed to make of one product a peep day and what its buyers ask of it, set by the hourly rate pass (DESIGN.md One demand rule). */
struct PeepLinkRate {
	uint64_t rate = 0; ///< In 65536ths of a unit a peep day, never more than the crew can make at the pass.
	PeepLinkState state = PeepLinkState::Unset;
	bool held_back = false; ///< Its buyers take less than the crew can make at the pass. A later can-make check misjudges that as the crew changes.
	uint64_t asked = 0;     ///< Its share of its buyers' need, in 65536ths of a unit a peep day, never more than its capacity. Its plant orders input for it.
	uint16_t buyers = 0;    ///< Takers sharing that need, houses not counted.
	PeepBuyerKind buyer_kind = PeepBuyerKind::None;
};

/** Times its mainland amount an industry founded on an island makes for the same crew (DESIGN.md Industries by region). */
static constexpr uint ISLAND_OUTPUT = 2;

/** An industry's jobs, the shifts its workers put in and the contractors covering for the rest, which set its output. */
struct PeepCrew {
	TileIndex tile = INVALID_TILE; ///< Work tile, where its workers go and where its building entry sits.
	uint16_t jobs = 0;             ///< Set once a peep day from its type and production rates.
	uint16_t shifts = 0;           ///< Shifts started so far today.
	uint16_t local_shifts = 0;     ///< Of them, by workers living within walking range.
	uint16_t turnout = 0;          ///< Shifts worked on the last peep day.
	uint16_t local_turnout = 0;    ///< Of them, by workers living within walking range.
	uint16_t firsts = 0;           ///< Of today's shifts, the first ones of new workers (#Peep::starting), whom the turnout lacks.
	uint16_t local_firsts = 0;     ///< Of them, by workers living within walking range.
	uint16_t contractors = 0;      ///< Outside workers on site, each working a shift a day.
	uint8_t short_days = 0;        ///< Peep days in a row the contractors fell short of their share.
	uint8_t contractor_days = 0;   ///< Peep days since contractors last arrived, up to the least they stay.
	uint16_t output = PEEP_OUTPUT_ONE; ///< Share of its production the industry makes, in #PEEP_OUTPUT_ONE parts.
	bool island = false;           ///< Founded on an island, so it makes #ISLAND_OUTPUT times as much per worker.
	std::vector<PeepStock> stocks; ///< By the industry's accepted cargo slot. Empty for an industry without inputs, or one whose set runs its own production.
	std::vector<uint16_t> output_carry; ///< By produced cargo slot, the part of a unit of output left over from the last peep hour, in 65536ths.
	std::vector<PeepLinkRate> linked;       ///< By produced cargo slot.
};

/** The shifts an industry's crew works today, as its output and window count them (#PeepCrewToday). */
struct PeepCrewDay {
	uint shifts = 0;
	uint local_shifts = 0; ///< Of them, by workers living within walking range.
};

/** One shift of a roster day, and how many of its duties have a worker today. */
struct PeepShiftFill {
	uint16_t minute;
	uint16_t duties;
	uint16_t filled;
};

/** A roster site's shift now: the duties under way and how many have their worker at their post, else the last shift to start and how many kept to it. */
struct PeepShiftNow {
	uint duties = 0;
	uint filled = 0;
	bool under_way = false;
};

/** A depot's or HQ's staff as its window shows them (DESIGN.md Company jobs). */
struct PeepStaffView {
	uint jobs = 0;
	uint workers = 0;
	uint locals = 0;   ///< Workers in already, with a home within walking range.
	uint starting = 0; ///< Workers hired but not yet in for their first shift.
	uint leaving = 0;    ///< Workers past the jobs who leave at the soonest peep midnight that lets any go.
	uint leave_days = 0; ///< Peep midnights until those leave, while today's count holds.
	uint vehicles = 0; ///< Based at the depot, or run by the HQ's company.
	uint van_drivers = 0; ///< A depot's drivers who drive the vans to the others' duties.
	std::vector<PeepShiftFill> shifts; ///< A roster site's shifts from its opening on, none for HQ office hours.
	PeepShiftNow now; ///< A roster site's shift now, its share setting its loading or servicing.
};

/** A station's staff and the facilities it counts them for, as its window shows them (DESIGN.md Company jobs, Stations). */
struct PeepStationStaffView {
	PeepStaffView staff;      ///< Its vehicles are the aircraft based at its hangar.
	uint mechanics = 0;       ///< Of the jobs, the hangar's mechanics.
	uint platforms = 0;
	uint road_stops = 0;
	uint docks = 0;
	uint terminal_pieces = 0; ///< Cranes, silos, tank farms and passenger terminals behind its quays.
	uint airport_posts = 0;   ///< An airport's tower and fire crew, or a heliport's posts.
	uint stands = 0;
	bool heliport = false;
	uint heads = 0;           ///< Staff for the passengers and tonnes handled, on top of the posts.
	uint64_t passengers = 0;  ///< Passengers boarded and let off on the last whole peep day.
	uint64_t tonnes = 0;      ///< Freight and mail loaded and unloaded then, mail by weight.
	uint speed_percent = 100; ///< The loading speed the current shift's share sets.
};

/** What the industry window shows of one input's stock. */
struct PeepStockView {
	uint warehouse = 0;      ///< Stock the intake closes at.
	bool closed = false;     ///< The intake is closed.
	bool needed = false;     ///< The main input, out of stock, so the others wait for it.
	bool delivered = true;   ///< Its delivery pace rose above 0, from a delivery or, for a new crew, the industry's accepted history.
	uint64_t pace = 0;       ///< Recent deliveries a peep day, in #PEEP_PACE_ONE parts.
	uint64_t need = 0;       ///< What it needs a peep day, in #PEEP_PACE_ONE parts (#PeepIndustryNeed).
	std::optional<StationID> off_at{}; ///< A station near it switched off delivering its cargo to it.
	bool crew_food = false;  ///< A platform's food, whose crew eats any food, so its need shows once for all (#PeepPlatformFoodDraw).
	std::optional<PeepLinkRate> for_product{}; ///< The product it feeds that buyers ask most of, whose buyers its line names. None before the first rate pass or for none.
};

/** Why jobs at an industry stay open, worst first. */
enum class PeepCrewShortage : uint8_t {
	None,       ///< Every job is worked.
	NoStation,  ///< No station peeps can get off at covers it.
	NoLine,     ///< Its stations have no passenger link to another station.
	FewWorkers, ///< A line reaches it, but too few peeps in reach take its jobs.
	NoShiftRide, ///< A line reaches it, but for none of its shifts a run gets there by the start and one leaves after the end.
	NoBoats,    ///< A ground worked from boats, with too few ships working it.
	NoCrewBoat, ///< An offshore platform no crew boat reaches.
	NoFood,     ///< An offshore platform whose crew went home with no food aboard.
	NoWorkboatWay, ///< A fish farm whose workboat finds no way from its shore base to its pens.
};

/** One place peeps near a station go out to, how often against the others, and how long the ride takes. The station itself stands for an outing near home. */
struct LeisureChoice {
	StationID station;
	uint32_t weight; ///< Never 0.
	uint32_t ride_ticks; ///< There and back, 0 for the station itself.
};

/** A station of a family town that peeps near a station visit, how often against the town's other stations, and the ride there and back. */
struct FamilyChoice {
	TownID town;
	StationID station;
	uint32_t weight; ///< Never 0.
	uint32_t ride_ticks; ///< There and back, 0 for a station within walking range, which peeps walk to.
};

/** The residents and jobs a station covers, which set how hard its area pulls, and the town most of them belong to. */
struct PeepLeisureArea {
	uint32_t mass = 0;
	TownID town = TownID::Invalid();
};

/** A town peeps near a station travel to for tourism, the station they get off at, how often against the other choices for the same appetite, and the ride there and back. */
struct TourChoice {
	TownID town;
	StationID station;
	PeepAppetite appetite;
	uint32_t weight; ///< Never 0.
	uint32_t ride_ticks;
};

/** Town tags worked out from the land, which make a town pull tourists in one season. */
static constexpr uint8_t PEEP_TOWN_COAST = 1 << 0;
static constexpr uint8_t PEEP_TOWN_MOUNTAIN = 1 << 1;
/** Set only on a link graph job's copy of a town, whose festival runs on the day the job joins or the day after. */
static constexpr uint8_t PEEP_TOWN_FESTIVAL = 1 << 2;

/** What a town's houses offer tourists, and the hotel beds that add to the guests it can put up. */
struct TownSights {
	uint16_t parks = 0; ///< Parks, fountains and statues.
	uint16_t stadiums = 0;
	uint32_t hotel_beds = 0;
};

/** A kind of store a town is due by its residents, which a store industry type carries as a peeps_role badge. */
enum class PeepStoreKind : uint8_t {
	Grocery,
	Restaurant,
	GasStation,
	GeneralStore,
	School,
	Hospital,
	BuildersYard, ///< Keeps the wood, steel and glass a town's building sites take.
	University,   ///< Only in a city look, where students go to class.
	Church,       ///< Only in a village look, where no church stands (DESIGN.md Civic buildings and offices).
	TownHall,
	PostOffice,
	Library,
	Police,
	FireStation,
	Offices,      ///< Founded to fill a town's jobs gap, not by a count.
	End,
};
using PeepStoreKinds = EnumBitSet<PeepStoreKind, uint16_t>;
/** Kinds a town founds in a turn of its own, beside its stores. */
static constexpr PeepStoreKinds PEEP_CIVIC_KINDS{PeepStoreKind::Church, PeepStoreKind::TownHall, PeepStoreKind::PostOffice, PeepStoreKind::Library,
		PeepStoreKind::Police, PeepStoreKind::FireStation, PeepStoreKind::Offices};

/** Which look of its kind a store is, from its peeps_look badge. A town counts its town looks and city looks apart. */
enum class PeepStoreLook : uint8_t {
	Town,    ///< Also a store without a look badge.
	City,
	Village, ///< The one shop of a place too small to be a town, which serves several kinds.
};

/** A store of one kind and look that a town is short of. */
struct PeepStoreSlot {
	PeepStoreKind kind;
	PeepStoreLook look;
};

/** Residents a place needs to be a town with a store of each kind. A smaller place gets one village shop. */
static constexpr uint32_t PEEP_TOWN_STEP_RESIDENTS = 1000;
/** Farthest a home shops, walked or ridden. */
static constexpr uint PEEP_SHOP_RANGE_TILES = 32;

/** The foods a grocery keeps on its shelves. A town needs all four, any cargo of each (DESIGN.md Town needs). */
enum class PeepFood : uint8_t {
	Bread,
	Milk,
	Protein,
	Vegetables,
	End,
};
static constexpr uint PEEP_FOODS = to_underlying(PeepFood::End);
using PeepFoods = EnumBitSet<PeepFood, uint8_t, PeepFood::End>;

/** What a ride a peep wanted was for. Work, shopping and clinic visits are needs, the rest are wishes. */
enum class PeepRideKind : uint8_t {
	Work,
	Outing,
	Family, ///< A family visit, for the day or with a stay.
	Trip,   ///< A tourism trip to another town.
	Shop,   ///< A trip for food, counted once at the grocery or where it fell through on the way, a quarter per food found, walked or ridden.
	Goods,  ///< A trip for clothes, furniture and household goods, counted once, a third per kind found, walked or ridden.
	Clinic, ///< A visit to a clinic or hospital for medicine, counted once as #PEEP_CLINIC_WEIGHT, walked or ridden.
	Meal,   ///< An evening meal at a café or restaurant, counted once, a third per food served, walked or ridden.
	School, ///< A kid's school run or a student's way to university. Only the missed rides tell it from #Work. The town moods count it there (#PeepMoodKind).
	End,
};
/** The kinds the town moods count apart. */
static constexpr uint PEEP_RIDE_KINDS = to_underlying(PeepRideKind::School);
/** The kinds the missed rides tell apart. */
static constexpr uint PEEP_MISS_KINDS = to_underlying(PeepRideKind::End);
static constexpr std::array<PeepRideKind, 3> PEEP_NEEDS = {PeepRideKind::Work, PeepRideKind::Shop, PeepRideKind::Clinic};
static constexpr std::array<PeepRideKind, 5> PEEP_WISHES = {PeepRideKind::Outing, PeepRideKind::Family, PeepRideKind::Trip, PeepRideKind::Goods, PeepRideKind::Meal};

/** A resident past its town's founding size shops for food about once in this many peep days, for goods once in 7, eats out once in 10 and sees a doctor once in 50. */
static constexpr uint PEEP_SHOP_EVERY_DAYS = 3;
static constexpr uint PEEP_GOODS_EVERY_DAYS = 7;
static constexpr uint PEEP_MEAL_EVERY_DAYS = 10;
static constexpr uint PEEP_CLINIC_EVERY_DAYS = 50;
/** A clinic visit weighs its 50 days against a food trip's 3 in the town moods, in 256ths of a ride, so medicine weighs as much as food (DESIGN.md Goods and clinic trips). */
static constexpr uint32_t PEEP_CLINIC_WEIGHT = 256 * PEEP_CLINIC_EVERY_DAYS / PEEP_SHOP_EVERY_DAYS;

/** The 256ths of a ride one trip of @p kind weighs in the town moods. */
inline uint32_t PeepTripWeight(PeepRideKind kind)
{
	return kind == PeepRideKind::Clinic ? PEEP_CLINIC_WEIGHT : 256;
}

/** The kind that counts @p kind in the town moods. */
inline PeepRideKind PeepMoodKind(PeepRideKind kind)
{
	return kind == PeepRideKind::School ? PeepRideKind::Work : kind;
}

/** Needs met in permille under which a town above its founding size empties homes, and from which grey homes refill and the town grows. */
static constexpr uint PEEP_LEAVE_NEEDS = 500;
static constexpr uint PEEP_GROW_NEEDS = 750;
/** Power share in permille under which a town past its founding size empties a home every few peep days, and from which it grows and refills (DESIGN.md Building materials and power). */
static constexpr uint PEEP_LEAVE_POWER = 500;
static constexpr uint PEEP_GROW_POWER = 750;

/** Why a ride a peep wanted did not get it there. Each names a town, the subject. */
enum class PeepMiss : uint8_t {
	NoStation,  ///< Skipped, with no station near the far end. The subject is the town there.
	NoHomeStop, ///< Skipped, with no stop near home. The subject is the home town.
	NoRoute,    ///< Skipped, with no planned ride there. The subject is the town it wanted to go to.
	NoReturn,   ///< Skipped, with a planned ride there but none back. The subject is the town it wanted to go to.
	BedsFull,   ///< A trip turned away by the subject, whose beds were all booked.
	Failed,     ///< A ride that fell through on the way. The subject is the town where it did.
	Stranded,   ///< Walked home after waiting days for a ride. The subject is the town it waited in.
	Crash,      ///< Its vehicle crashed. The subject is the town nearest the crash.
	NoFood,     ///< A shopper found no food, at its grocery or at any grocery in reach. The subject is the grocery's town, else the shopper's.
	NoBread,    ///< A shopper's grocery was out of one food, a quarter of a trip. The subject is the grocery's town. In #PeepFood order.
	NoMilk,
	NoProtein,
	NoVegetables,
	NoGoods,     ///< A shopper found no goods of any kind, at its store or any store in reach. The subject is the store's town, else the shopper's.
	NoClothes,   ///< A shopper found no store in reach with one kind of goods, a third of a trip. The subject is the town of its last store. In #PeepWare order.
	NoFurniture,
	NoHousehold,
	NoMedicine,  ///< A patient found no medicine, at its clinic or any clinic. The subject is the clinic's town.
	NoDoctor,    ///< A patient found no clinic or hospital at all. The subject is the patient's town.
	NoMeal,      ///< A diner's eatery was out of its foods, a third of a meal each, or no eatery in reach had stock. The subject is the eatery's town, else the diner's.
	NoRideByStart,  ///< Skipped a shift, with a route there but no service at its stop in time for the start. The subject is the duty's town.
	NoRideAfterEnd, ///< Skipped a shift, with a route there but no service home when it ends. The subject is the duty's town.
	RideTooLong,    ///< Skipped class, a store or a meal, with rides there and back that together run past the outing limit. The subject is the town it wanted to go to.
	HomeTooLate,    ///< Skipped a store or a meal its rides reach within the outing limit, but not with the way home before home time. The subject is the town it wanted to go to.
	End,
};

/** The 256ths of a trip one shopper's miss of @p miss stands for: a quarter for one food, a third for one goods kind, else a whole trip. */
inline uint32_t PeepMissPart(PeepMiss miss)
{
	if (miss >= PeepMiss::NoBread && miss <= PeepMiss::NoVegetables) return 256 / PEEP_FOODS;
	if (miss >= PeepMiss::NoClothes && miss <= PeepMiss::NoHousehold) return 256 / 3;
	return 256;
}

/** Whether misses of @p miss on rides inside the town they count in make a cause of their own, apart from the same misses on rides to other towns. */
inline bool IsAcrossMiss(PeepMiss miss)
{
	return miss == PeepMiss::NoRoute || miss == PeepMiss::NoReturn;
}

/**
 * One end of a missed ride, or the one place of a miss that has no ride (REDESIGN.md Where rides are missed): a stop, the block of
 * #BLOCK_TILES square of an end no stop serves, or nowhere. Blocks keep a town of stopless homes to a few entries.
 */
struct PeepMissPlace {
	static constexpr uint32_t NOWHERE = UINT32_MAX;
	static constexpr uint32_t STOP_BIT = 1U << 31;
	static constexpr uint BLOCK_TILES = 4;

	uint32_t raw = NOWHERE;

	static PeepMissPlace Stop(StationID stop) { return {STOP_BIT | stop.base()}; }
	static PeepMissPlace Block(TileIndex tile);
	/** @p stop, or the block of @p tile without one. */
	static PeepMissPlace StopOr(const Station *stop, TileIndex tile);

	bool IsNowhere() const { return this->raw == NOWHERE; }
	bool IsStop() const { return !this->IsNowhere() && (this->raw & STOP_BIT) != 0; }
	bool IsBlock() const { return !this->IsNowhere() && (this->raw & STOP_BIT) == 0; }
	StationID GetStop() const { return StationID(static_cast<StationID::BaseType>(this->raw & ~STOP_BIT)); }
	/** The north tile of the block. */
	TileIndex GetBlock() const { return TileIndex{this->raw}; }

	auto operator<=>(const PeepMissPlace &) const = default;
};

/** The two ends of a missed ride, or its one place as @p from with @p to nowhere. */
struct PeepMissWhere {
	PeepMissPlace from;
	PeepMissPlace to;
};

/** Why a town's peeps missed the most rides of some kinds, and how many, in 256ths of a ride, summed over the towns the reason names. */
struct PeepMissTotal {
	PeepMiss miss;
	TownID subject;       ///< The town the reason names for most of them.
	uint32_t amount;      ///< What they weigh in the shares, a clinic visit by #PEEP_CLINIC_WEIGHT.
	uint32_t count;       ///< How many, a clinic visit as one ride.
	uint32_t other_towns; ///< Towns besides the subject where the reason missed at least one of what the row counts.
	PeepMissWhere worst;  ///< The two ends that missed the most of them, nowhere for misses at one place.
	uint32_t worst_count; ///< How many missed between those ends.
};

/** Missed rides of one reason between two ends, or at one place, summed over the ride kinds and towns asked for, which the map layer draws. */
struct PeepMissMark {
	PeepMissWhere where;
	PeepMiss miss;
	uint32_t count;     ///< In 256ths of a ride, a clinic visit as one ride.
	uint16_t kinds;     ///< Bit per #PeepRideKind that missed here.
};
static_assert(PEEP_MISS_KINDS <= 16, "PeepMissMark::kinds holds a bit per ride kind");

/** Peeps from elsewhere out visiting a town or staying over there. */
struct TownVisitors {
	uint32_t visitors = 0;
	uint32_t staying = 0; ///< Of them, guests on a trip with a stay.
};

/** Why peeps left the network short of a stop. */
enum class PeepLoss : uint8_t {
	GaveUp,      ///< Waited too long at a station.
	StationGone, ///< Their station was removed.
	Removed,     ///< Their vehicle was sold, refitted or shrunk.
	Crash,       ///< Their vehicle was destroyed.
	End,
};

/** Where and why cargo removed while this scope lives drops peeps. Without one, lost peeps go straight home. */
class PeepLossScope {
	const PeepLossScope *previous;

public:
	const PeepLoss loss;
	const TileIndex tile;
	const Owner owner; ///< Company that answers for the peeps, INVALID_OWNER to keep the last carrier.
	const StationID station; ///< Stop whose waiting cargo is removed, so its queued waits go too.

	PeepLossScope(PeepLoss loss, TileIndex tile, Owner owner, StationID station = StationID::Invalid());
	~PeepLossScope();
	PeepLossScope(const PeepLossScope &) = delete;
	PeepLossScope &operator=(const PeepLossScope &) = delete;
};

/** The stop and the company of the vehicle that cargo loads onto while this scope lives, so a peep picked up there counts its wait. */
class PeepPickupScope {
	const PeepPickupScope *previous;

public:
	const StationID station;
	const Owner owner;
	const Vehicle *front; ///< The vehicle loading.

	PeepPickupScope(StationID station, Owner owner, const Vehicle *front);
	~PeepPickupScope();
	PeepPickupScope(const PeepPickupScope &) = delete;
	PeepPickupScope &operator=(const PeepPickupScope &) = delete;
};

void OnPeepCargoWaiting(StationID station, PeepTrip trip, uint count);
void OnPeepCargoReturned(StationID station, PeepTrip trip, uint count, const Vehicle *front);
void OnPeepCargoPickedUp(TileIndex tile, PeepTrip trip, TownID town, uint count);
void OnPeepCargoLeftStop(StationID station, PeepTrip trip, uint count);
void ForgetPeepStopWaits(StationID station);
std::optional<uint> PeepTypicalWait(TownID town, CompanyID company);
/** Longest wait one pickup adds to a company's typical wait, so a peep stuck for days does not swamp it. */
static constexpr uint PEEP_WAIT_COUNTED_MINUTES = 600;

/** The city quarter tile a house type is, from its peeps_quarter badge (DESIGN.md Quarter tiles and backyards). */
enum class PeepQuarter : uint8_t {
	None,
	Warehouse,
	Works,
	Row,
	Backyard,
	Allotment,
	Pitch,
};

uint HouseJobs(const HouseSpec *hs);
uint HouseResidents(const HouseSpec *hs);
uint HouseNightJobs(const HouseSpec *hs);
uint HouseBeds(const HouseSpec *hs);
uint HousePeople(const HouseSpec *hs);
TownSights HouseSights(const HouseSpec *hs);
bool IsPeepParkHouse(const HouseSpec *hs);
bool IsPeepShopHouse(const HouseSpec *hs);
bool IsPeepOfficeHouse(const HouseSpec *hs);
bool IsPeepBackyardHouse(HouseID house);
bool IsPeepContainerHouse(HouseID house);
PeepQuarter PeepHouseQuarter(HouseID house);
bool IsPeepQuarterLoaded(PeepQuarter quarter);
bool IsPeepQuarterFrontLoaded(PeepQuarter quarter, DiagDirection front);
DiagDirection PeepHouseFront(HouseID house);
void BuildPeepHouseRoles();
void BuildPeepStoreRoles();
void MarkPeepClassPlacesDirty();
bool IsPeepStoreType(IndustryType type);
PeepStoreKinds PeepStoreKindsOf(IndustryType type);
bool PeepShareShelf(IndustryType type, CargoType a, CargoType b);
/** Whether a store of @p type picks one food for a shared shelf as it is built, as a café does (#PickPeepEateryMenu). */
bool PeepStorePicksShelf(IndustryType type);
std::string_view PeepStoreKindLabel(PeepStoreKind kind);
bool PeepStoreFills(IndustryType type, PeepStoreSlot slot);
bool IsPeepStoreAvailable(IndustryType type);
std::span<const IndustryType> PeepStoreTypes();
std::optional<uint16_t> PeepStoreJobs(IndustryType type);
std::optional<uint32_t> PeepStoreServes(IndustryType type);
uint16_t PeepStoreNightJobs(IndustryType type);
std::vector<PeepStoreSlot> PeepStoresDue(const Town *t, uint32_t jobs);
std::pair<uint, uint> PeepStoreTotals(const Town *t, uint32_t jobs);
Town *PeepStoreTownBeside(const OrthogonalTileArea &area);

CargoType PeepCargo();
bool PeepsMakePassengers(CargoType cargo);
TileIndex PeepPlace(const Vehicle *v);
void OnPeepCargoDelivered(PeepTrip trip, uint count, StationID station, Owner carrier);
void NotePeepFare(const Vehicle *front, Money fare);
void OnPeepCargoLost(PeepTrip trip, uint count);
void OnPeepHouseCompleted(TileIndex tile);
void OnPeepHouseRemoved(TileIndex tile);
void OnPeepHouseStarted(Town *town, TileIndex north);
void OnPeepHouseBuilt(TileIndex north);
void OnPeepSiteCleared(Town *town, TileIndex north);
void ForgetPeepStation(StationID station);
std::vector<PeepLeisureArea> PeepLeisureAreas(std::span<const Station *const> stations);
uint32_t PeepLeisureReachTicks(const Station *st);
void InstallPeepLeisureTable(StationID station, std::vector<LeisureChoice> &&choices);
void InstallPeepFamilyTable(StationID station, std::vector<FamilyChoice> &&choices);
void InstallPeepTourTable(StationID station, std::vector<TourChoice> &&choices);
uint8_t PeepTownTags(const Town *town);
void AssignTownCharacters();
void GiveOldCentres();
void GivePromenades();
void ReviewPeepCouncil(Town *t);
void EndPeepCouncilMonth();
void CloseDueCouncilTenders();
std::string CouncilSponsorNote(TileIndex tile);
void ShiftPeepDates(EconTime::DateDelta interval);
void OnPeepCouncilAlighted(CargoPacket *cp, uint count, StationID station, const Vehicle *front, bool transfer);
void OnPeepCouncilWorkerArrived(TileIndex work, Owner carrier);
void OnPeepCouncilBoarding(TownID town, CompanyID company, StationID station, uint count, uint waited, uint64_t minutes);
void OnPeepCouncilFreight(StationID station, CompanyID company, CargoType cargo, uint amount);
void OnPeepCouncilRoadEntered(const RoadVehicle *v, TileIndex from, TileIndex tile);
void OnPeepCouncilTrainEntered(const Vehicle *train, TileIndex from, TileIndex tile);
void OnPeepCouncilTrainStop(const Vehicle *train);
void OnPeepCouncilLanding(const Vehicle *aircraft, const Station *st);
void OnPeepCouncilCrossingBarred(TileIndex tile, bool barred);
void OnPeepCouncilCrossingChanged(TileIndex tile);
void OnPeepCouncilHouseTile(TileIndex tile, bool built);
void RebuildCouncilNearHomes();
std::optional<TileIndex> StaleCouncilNearHomes();
void OnPeepTownCharacterFounded(Town *town);
uint PeepTownPatience(const Town *town);
uint PeepLongestPatience();
StringID TownCharacterString(TownCharacter character);
uint8_t PeepTileTags(TileIndex centre);
TownSights PeepTownSights(TownID town);
uint32_t PeepTownBeds(const Town *town);
uint PeepHotelShare(TownID town);
void OnPeepHotelStarted(TownID town, uint beds);
void ForgetPeepTown(TownID town);
uint PeepRideShare(TownID town, std::span<const PeepRideKind> kinds);
uint PeepKindShare(TownID town, PeepRideKind kind, std::span<const PeepRideKind> group);
std::optional<PeepMissTotal> PeepTopMiss(TownID town, std::span<const PeepRideKind> kinds);
bool PeepTownHomesHaveStop(TownID town);
TownVisitors PeepTownVisitors(TownID town);
bool IsPeepFestivalDay(TownID town, uint64_t day);
std::string PeepFestivalLine(const Town *town);
/** The weekday and month of peep day @p day, as the status bar shows it. */
std::string FestivalDayText(uint64_t day);
uint32_t PeepTownGuests(TownID town);
std::vector<uint32_t> PeepJobsByTown();
uint32_t PeepTownJobs(TownID town);
/**
 * What a company's rating with a town reads, in permille: its part of the rides the town's peeps needed and wished for, of the town's shopping trips by
 * the food they found, and of the town's grocery shelves holding a shopper's portion. The town's own figures read every company's part together.
 */
struct PeepRatingShares {
	uint needs;
	uint wishes;
	uint food;
	uint shelves;
};

/** A company's rides and food halves with a town, in rating points above the start, each up to #PEEP_RATING_HALF. */
struct PeepRatingHalves {
	int rides;
	int food;
};

/** Either half of a company's rating target lifts it this far above the start, so both take it from Very good to the top. */
static constexpr int PEEP_RATING_HALF = (RATING_MAXIMUM - RATING_INITIAL) / 2;

PeepRatingShares PeepCompanyShares(TownID town, std::optional<CompanyID> company, bool weigh_waits = true);
PeepRatingHalves PeepCompanyHalves(const PeepRatingShares &shares);
int PeepRatingAim(const Town *town, CompanyID company, const TownStationCompanies &companies);
int PeepStrandingDebt(TownID town, CompanyID company);
void UpdatePeepTownRating(Town *town, const TownStationCompanies &companies);
bool IsPeepRatingOutstanding(const Town *town, CompanyID company);
void ForgetPeepCompany(CompanyID company, CompanyID successor);
void ForgetPeepStrandingDebt(TownID town, CompanyID company);
void OnPeepIndustryBuilt(Industry *industry);
void OnPeepIndustryRemoved(const Industry *industry);
/** What a company site's jobs are counted from, marked when it changes so the next link check recounts (DESIGN.md Company jobs, At once). */
enum class PeepCompanyMark : uint8_t {
	Depots,
	Hqs,
	Stations,
	Drivers,
	End,
};
using PeepCompanyMarks = EnumBitSet<PeepCompanyMark, uint8_t, PeepCompanyMark::End>;
void MarkPeepCompanyJobs(PeepCompanyMarks marks);
/** Holds company job marks off while a save loads, since a joining client must not mark what its server did not. */
struct PeepMarksFrozen {
	PeepMarksFrozen();
	~PeepMarksFrozen();
	PeepMarksFrozen(const PeepMarksFrozen &) = delete;
	PeepMarksFrozen &operator=(const PeepMarksFrozen &) = delete;
};
void OnPeepVehicleBased(const Vehicle *v);
void OnPeepVehicleDeleted(const Vehicle *v);
/** The train engine @p v stopped being a front engine, so its crew and base go as for a deleted vehicle. */
void OnPeepFrontEngineGone(const Vehicle *v);
void OnPeepDepotRemoved(const Depot *depot);
void OnPeepDepotVisit(const Vehicle *v);
bool PeepDepotServices(const Vehicle *v);
bool PeepDepotHoldsSeek(const Vehicle *v);
/** Whether @p v runs on a battery it charges at its depot visits: a road vehicle that burns power, not a tram under wires. */
bool IsPeepBatteryVehicle(const Vehicle *v);
int PeepBatteryServiceInterval();

/* peep_driver.cpp: drivers of company vehicles (DESIGN.md Drivers and company vans). */
/** Why a vehicle in its depot waits for its crew, for its status bar. */
enum class PeepCrewWaitState : uint8_t {
	None,        ///< Crewed, or not waiting.
	Due,         ///< Its next driver is on the way or due on a duty.
	Unknown,     ///< Short of crew with no driver on its duties yet.
	Unreachable, ///< No driver can reach its base.
};
/** Why the driver a vehicle waits for is not there yet, for the words after "Waiting for driver". */
enum class PeepDriverDelay : uint8_t {
	NextShift,  ///< Their shift has not started.
	Late,       ///< Their shift is under way and they have not set out.
	OnTheWay,   ///< Their shift is under way and they ride or are driven to the vehicle.
	OnFoot,     ///< They walk to the vehicle.
	WalksIn,    ///< They walk in after their van was cut off or missed them.
	Boarding,   ///< They are at the vehicle on their shift.
	VanPlanned, ///< They are booked on a van round not out yet.
	VanOut,     ///< A van brings them or comes for them.
	VanLate,    ///< That van is past the time it was to arrive.
};
/** What a driver does now, for a shift list row and the label of their home's view. */
enum class PeepDriverDoing : uint8_t {
	AtHome,
	Out,       ///< On an outing.
	Away,      ///< On a stay, or a trip that takes the day.
	Stranded,
	AwaitsVan,
	InVan,
	OnFoot,    ///< Walking to work.
	OnTheWay,  ///< Riding or driven to work.
	GoingHome,
	AtWork,
	Aboard,    ///< Aboard a vehicle as its driver.
};
/** A vehicle's wait for its crew: who comes next, where they are and why they are not here yet, for its window and its depot's marks. */
struct PeepCrewWait {
	PeepCrewWaitState state = PeepCrewWaitState::None;
	PeepDriverDelay delay = PeepDriverDelay::NextShift;
	PeepDriverDoing doing = PeepDriverDoing::AtHome;
	ScaledTickCounter due = 0;          ///< The time that goes with #delay, 0 when it has none.
	uint32_t driver = UINT32_MAX;
	TownID town = TownID::Invalid();    ///< The driver's home town.
	TileIndex home = INVALID_TILE;      ///< The driver's house.
	VehicleID van = VehicleID::Invalid(); ///< The van carrying the driver or on its way to it, invalid while its round is only planned or with none.
	TileIndex pick_up = INVALID_TILE;   ///< Where the van picks the driver up, invalid once aboard or with no van.
	bool pick_up_home = false;          ///< The pick-up is the road beside the driver's home.
	bool late = false;                  ///< The shift is under way and the driver has yet to get to it.
};
/** One driver's shift on a vehicle. */
struct PeepVehicleShift {
	ScaledTickCounter start = 0;
	ScaledTickCounter end = 0;    ///< Past for a driver who stays on until relieved.
	uint32_t driver = UINT32_MAX; ///< UINT32_MAX while nobody has it.
};
/** A vehicle's crew as its details window shows it. */
struct PeepCrewView {
	uint need = 0;                   ///< 0 for a vehicle no drivers' roster counts.
	uint aboard = 0;
	uint32_t first = UINT32_MAX;     ///< The lowest-index driver aboard.
	TownID first_town = TownID::Invalid();
	ScaledTickCounter until = 0;     ///< The soonest duty end of those aboard, 0 with none aboard.
	TileIndex base = INVALID_TILE;   ///< The drivers' base: a depot, or an airport's staff tile.
};
PeepCrewView GetPeepCrewView(const Vehicle *v);
/** Minute @p minute of the day as hours times 100 plus minutes, for a TIME_HHMM string parameter. */
inline uint PeepMinuteHHMM(uint minute)
{
	return (minute / 60) * 100 + minute % 60;
}
/** Peep clock time of @p tick as hours times 100 plus minutes, for a TIME_HHMM string parameter. */
uint PeepClockHHMM(ScaledTickCounter tick);
/** The drivers @p v needs aboard to leave its depot: 1, more on a plane, a ship or a long passenger train. */
uint PeepCrewNeed(const Vehicle *v);
/** Whether @p v, set to leave its depot or hangar, waits for its crew to board. */
bool PeepVehicleWaitsForCrew(const Vehicle *v);
/** Whether @p v stands in its depot or hangar short of its crew, so it counts no running ticks. Read-only, unlike PeepVehicleWaitsForCrew. */
bool PeepVehicleHeldForCrew(const Vehicle *v);
/** Whether @p v, set to leave a stop, waits there for its next crew: where its crew left it for the night, or where it stands with nobody aboard. */
bool PeepVehicleWaitsForCrewAtStop(const Vehicle *v);
/** Whether @p v stands at a stop with nobody aboard to drive it, so it boards nobody and lets its riders off. */
bool PeepVehicleEmptyAtStop(const Vehicle *v);
PeepCrewWait GetPeepCrewWait(const Vehicle *v);
PeepDriverDoing PeepDriverDoingNow(uint32_t index);
/** One day of @p v's shifts from the one under way, or the next, on: one per driver of the crew, the earliest first. */
std::vector<PeepVehicleShift> PeepVehicleShifts(const Vehicle *v);
/** The company vans out on the road for the drivers' base of the depot or hangar at @p depot. */
uint PeepDepotVansOut(TileIndex depot);
void OnPeepVehicleStarted(const Vehicle *v);
/** A train's wagons or a vehicle's refit changed its seats: recount its base's drivers when its crew size changed. */
void OnPeepVehicleSeatsChanged(const Vehicle *v);
void OnPeepVehicleAtStop(const Vehicle *v);
void OnPeepVehicleReplaced(VehicleID from, VehicleID to);
std::optional<PeepStaffView> PeepDepotWorkers(DepotID depot);
void OnPeepHqRemoved(CompanyID company);
bool PeepHqStaffed(TileIndex tile);
bool PeepHasHq(CompanyID company);
std::optional<PeepStaffView> PeepHqWorkers(CompanyID company);
void AddPeepJobsAcceptance(CargoArray &acceptance, CargoTypes &always_accepted);
void OnPeepStationRemoved(const Station *st);
void OnPeepStationFolded(StationID from, StationID into);
void OnPeepStationTilesChanged(const Station *st);
int PeepStaffedLoadTicks(const Station *st, int ticks);
void AddPeepStationJobsAcceptance(TileIndex tile, CargoArray &acceptance, CargoTypes &always_accepted);
void NotePeepStationLeft(const Vehicle *v);
void NotePeepStationHandled(const Station *st, const Vehicle *v, uint amount);
/** Whether helicopter @p v gets serviced on a helipad of an airport that services helicopters there. Its hangar's staff ration this as they ration a hangar visit. */
bool PeepHelipadServices(const Vehicle *v);
std::optional<PeepStationStaffView> PeepStationStaff(StationID id);
const PeepCrew *PeepIndustryCrew(IndustryID industry);
bool PeepIndustryWorksNights(IndustryID industry);
bool IsPeepCrewTile(const Industry *industry, TileIndex tile);
uint PeepCrewContractors(const PeepCrew &crew);
PeepCrewDay PeepCrewToday(const PeepCrew &crew);
uint PeepCrewDayShifts(const PeepCrew &crew);
std::vector<PeepShiftFill> PeepCrewShifts(const PeepCrew &crew);
uint PeepCrewStarting(const PeepCrew &crew);
/** Whether at least @p workers of @p crew's workers stay home today since no ride takes them to work. */
bool PeepCrewMissedRides(const PeepCrew &crew, uint workers);
/** The day's shifts of @p crew no hired worker holds: a shift plant's duties today with an empty rota slot, else its jobs past its workers. */
uint PeepCrewUnseated(const PeepCrew &crew);
bool PeepIndustrySuppliesPassengers(IndustryID industry);
PeepCrewShortage PeepIndustryShortage(const Industry *industry);
/** Whether industries of @p type are worked from boats: built on water, taking nothing, so the crews of the ships loading their catch are their workers (docs/peeps-industry.md Boat crews). */
bool IsPeepBoatCrewType(IndustryType type);
/** Whether @p type is an offshore platform: built on water, taking cargo and making oil. Its crew lives aboard and comes by crew boat (DESIGN.md Sea industries). */
bool IsPeepPlatformType(IndustryType type);
/** Whether @p type is a fish farm: built on water, taking cargo and making fish. Its crew commutes to its shore base and goes out by its workboat (DESIGN.md Sea industries). */
bool IsPeepFishFarmType(IndustryType type);
/** What a slot of inputs is to its industry. */
enum class PeepInputNeed : uint8_t {
	Needed, ///< With none of it the industry stops.
	Extra,  ///< It only adds to the output.
	Shelf,  ///< A store keeps it on a shelf of its own.
	PickedShelf, ///< As #Shelf, where the store settles on one of the foods as it is built.
};
/** Inputs of an industry that stand in for each other, any one of which will do. */
struct PeepInputSlot {
	PeepInputNeed need;
	std::vector<CargoType> cargos;
};
std::vector<PeepInputSlot> PeepInputSlots(IndustryType type, std::span<const CargoType> inputs);
IndustryID PeepWorkboatFarm(const Vehicle *v);
/** A fresh packet of @p cargo from @p source loads under a #PeepPickupScope: a ship loading a boat-crewed ground's catch starts working it. */
void OnPeepCatchPickedUp(Source source, CargoType cargo);
void BuildPeepIndustryTypes();
void BuildPeepFuelBurns();
struct Engine;
/** The calendar year a law ends the sale of @p e, from its set's peeps_off_sale/<year> badge, or none. */
std::optional<CalTime::Year> PeepOffSaleYear(const Engine *e);
/** Charge @p front's fuel for the distance driven since the last charge, daily beside its running cost. */
void ChargePeepFuel(Vehicle *front);
/** @p engine's fuel over an original year of service, the span its running cost counts, at its set's distance and today's price, which the buy window adds to its running cost. 0 without a burn. */
Money PeepEngineYearFuelCost(EngineID engine);
/** @p engine's burn as the buy window names it, "diesel, 41 L/100 km", or empty without one. */
std::string PeepEngineBurnText(EngineID engine);
/** Whether a consist burns litres of some fuel, and whether it draws power. */
struct PeepFuelUse {
	bool liquid = false;
	bool power = false;
	bool Any() const { return this->liquid || this->power; }
};
PeepFuelUse PeepConsistFuelUse(const Vehicle *front);
void ResetPeepFuelYear();
/* Company fuel tanks (docs/peeps-fuel.md Tanks). */
void FillPeepVehicleFuel(Vehicle *v);
/** Units of @p cargo @p company's tanks at @p st take until full. */
uint PeepFuelTankRoom(const Station *st, CargoType cargo, CompanyID company);
/** How far a delivery fills a company's tanks and credits: to their target with the industries, and once those had theirs, to full (DESIGN.md Where a need goes, Stop order). */
enum class PeepFillTo : uint8_t {
	Target,
	Full,
};
uint FillPeepFuelTanks(const Station *st, CargoType cargo, CompanyID company, uint units, PeepFillTo to, uint64_t &litres);
/** A company's tanks or power credits at a stop as one taker of a delivery there: units of room to their targets and need in #PEEP_PACE_ONE parts a day. */
struct PeepStopFill {
	uint room = 0;
	uint64_t need = 0;
};
PeepStopFill PeepFuelTankStopFill(const Station *st, CargoType cargo, CompanyID company);
PeepStopFill PeepPowerCreditStopFill(const Station *st, CargoType cargo, CompanyID company);
/** Adds each tank a delivery of fuel @p cargo by @p company at @p st fills, full or not. */
void AddFuelTankTakers(std::vector<FreightTaker> &takers, const Station *st, CargoType cargo, CompanyID company);
/** Makes @p st accept fuel where a delivery fills its owner's tanks. Returns fuel where tanks give or gave its acceptance, a change the news leaves out. */
CargoTypes AddPeepFuelTankAcceptance(const Station *st, CargoArray &acceptance);
/**
 * Makes @p st take coal through a power station's closed intake while its owner's credit there has room, since the credit fills apart from the coal stock.
 * Returns coal where a credit gives or gave the coal acceptance, so the caller sends no acceptance news for it.
 */
CargoTypes AddPeepPowerCreditAcceptance(const Station *st, CargoArray &acceptance);
/** Lists the stations a power credit makes take coal. Runs once a load has rebuilt the station catchments. */
void AfterLoadPeepPowerCredits();
/** Lists the stations whose owner's tanks make them accept fuel, after the station catchments of a load. */
void AfterLoadPeepFuelTanks();
void OnPeepFuelFarmsChanged(const Station *st);
/* Company power credits from delivered coal (docs/peeps-fuel.md Power credit). */
/** Units of @p cargo @p company's credits at @p st take until full. */
uint PeepPowerCreditRoom(const Station *st, CargoType cargo, CompanyID company);
/** Adds each power credit a delivery of @p cargo by @p company at @p st fills, full or not. */
void AddPowerCreditTakers(std::vector<FreightTaker> &takers, const Station *st, CargoType cargo, CompanyID company);
uint FillPeepPowerCredits(const Station *st, CargoType cargo, CompanyID company, uint units, PeepFillTo to, uint64_t &wh);
/** Each company's power credit at power station @p industry in watt hours, by company. */
std::vector<std::pair<CompanyID, uint64_t>> PeepPowerCreditsAt(IndustryID industry);
/* The market price of liquid fuel (docs/peeps-fuel.md Market price). */
void OnPeepRefineryDelivery(const Industry *industry, CargoType cargo, uint units);
void UpdatePeepFuelMarket();
/** Today's diesel price a litre in the player's currency, with its cents. */
std::string PeepDieselPriceText();
/** Whether oil at the refineries is short, even or plentiful, by the market's last target. */
StringID PeepOilSupplyString();
/** A company tank as the depot window shows it, its figures in millilitres, with the company's power in reach of a depot. */
struct PeepFuelTankView {
	uint64_t level_ml = 0;
	uint64_t capacity_ml = 0;
	uint64_t asked_day_ml = 0;
	uint64_t delivered_day_ml = 0;
	uint64_t delivered_month_ml = 0;
	uint fills_day = 0;
	bool power = false;    ///< Whether a vehicle charged here over the last peep day, which shows the power.
	bool grid = false;     ///< Whether a power station's grid reaches the depot.
	uint64_t power_wh = 0; ///< The depot owner's power credit at every station in reach.
	IndustryID power_from = IndustryID::Invalid(); ///< The nearest station in reach where the owner holds credit, which the next charge draws from.
	uint charges_day = 0;  ///< Vehicles that charged here over the last peep day.
};
std::optional<PeepFuelTankView> GetPeepFuelTank(TileIndex tile);
/** Whether the company tank of rail, road or ship depot @p tile (not a hangar) holds fuel, which colours the tank drawn beside it. */
bool DoesPeepDepotTankHoldFuel(TileIndex tile);
void GeneratePeepPowerStations();
void MakePeepIndustryGoods(Industry *industry);
uint PeepLastMonthProduction(const Industry *industry, size_t slot);
uint64_t PeepFullCrewDay(const Industry *industry, size_t slot);
uint8_t PeepRateForDay(const Industry *industry, size_t slot, uint64_t units);
/** Which way a figure a day rounds: to the nearest unit, or down or up so a lesser month total never reads as much as a greater one. */
enum class PeepDayRounding : uint8_t { Nearest, Down, Up };
/** @p total of the last economy month as a peep day's share of it, rounded as @p rounding says, which every window shows in place of the month's. */
uint64_t PeepDayOfLastMonth(uint64_t total, PeepDayRounding rounding = PeepDayRounding::Nearest);
/** @p monthly, a figure the link graph counts per 30 days, as a peep day's share of it, rounded. */
uint64_t PeepDayOfMonth(uint64_t monthly);
void OnPeepIndustryDelivery(Industry *industry, size_t input, uint amount, CompanyID company);
bool PeepIndustryKeepsStock(IndustryID industry);
CargoType PeepMissingInput(const Industry *industry, CargoType cargo);
uint PeepIndustryRoom(const Industry *industry, size_t input, bool own_use = false);
/** What input @p input of @p industry takes at most from empty: a store's warehouse, a plant's room, else the 16 bits a stock fits in. */
uint PeepIndustryHolds(const Industry *industry, size_t input);
void ClosePeepIntake(Industry *industry, size_t input);
uint PeepWorkedOfLimit(const Industry *industry, uint32_t kilograms);
std::optional<uint64_t> PeepIndustryDayTenths(const Industry *industry);
/** What a new industry works a day and the jobs it opens with. */
struct PeepSiteFigures {
	uint64_t day_tenths = 0; ///< The tenths of a tonne it works of its inputs a peep day, or with no limit on those what it makes. 0 for neither.
	uint jobs = 0;
};
PeepSiteFigures PeepSiteFiguresOf(IndustryType type, size_t layout);
CargoTypes PeepIndustryRefusals(const Industry *industry);
bool PeepIntakesWithhold(const Station *st, CargoType cargo);
/** Whether @p st would take @p cargo with every industry intake open. */
bool PeepIntakesOpenAccept(const Station *st, CargoType cargo);
CargoTypes SendPeepWaitingNews(const Station *st, CargoTypes rejects);
/** When an industry takes deliveries, as peep clock minutes from midnight (DESIGN.md Receiving hours). */
struct PeepReceivingHours {
	uint16_t opens;
	uint16_t closes;
};
/** @p industry's receiving hours, or none when it takes deliveries at any hour. */
std::optional<PeepReceivingHours> PeepIndustryReceivingHours(const Industry *industry);
/** Whether @p industry takes deliveries at @p tick. Outside its hours its door is shut, yet it stays a taker of its inputs. */
bool PeepIndustryReceivesAt(const Industry *industry, StateTicks tick);
/** The first tick from @p tick on at which @p industry takes deliveries. */
StateTicks PeepIndustryOpensAt(const Industry *industry, StateTicks tick);

/** Whether closed intakes are all that keep a station from taking each cargo, worked out once per cargo, since each answer can scan the catchment. */
struct PeepIntakeCheck {
	const Station *st;
	CargoTypes checked{};
	CargoTypes withheld{};

	bool Withholds(CargoType cargo)
	{
		if (!this->checked.Test(cargo)) {
			this->checked.Set(cargo);
			if (PeepIntakesWithhold(this->st, cargo)) this->withheld.Set(cargo);
		}
		return this->withheld.Test(cargo);
	}
};
std::optional<PeepStockView> PeepIndustryStock(const Industry *industry, size_t input);
/** Who an input's need is for, the clause its Requires line ends with, defined with the industry window. */
std::string GetPeepBuyersClause(const PeepStockView &stock);
std::optional<std::pair<CargoType, uint64_t>> PeepPlatformFoodDraw(const Industry *industry);

/** What the industry window's production line shows of one product's linked rate, in whole units a peep day. */
struct PeepLinkView {
	PeepLinkState state;
	uint64_t rate;     ///< What its buyers take of it.
	uint64_t can_make; ///< What its crew can make now.
};
std::optional<PeepLinkView> PeepIndustryLink(const Industry *industry, size_t slot);
uint PeepStoreCap(const Industry *industry, size_t slot);
bool IsPeepProductHeldBack(const Industry *industry, size_t slot);
bool IsPeepIndustryHeldBack(const Industry *industry);
uint64_t UpdatePeepLinkedRates();
uint8_t PeepIndustryWant(const Industry *industry, size_t input);
uint64_t PeepIndustryNeed(const Industry *industry, size_t input);
uint64_t PeepIndustryFlow(const Industry *industry, size_t input);
bool IsPeepTakerOff(StationID station, CargoType cargo, IndustryID industry);
bool IsPeepSupplierOff(StationID station, CargoType cargo, IndustryID industry);
bool IndustryFeedsStation(const Industry *industry, CargoType cargo, const Station *st);
void SettleStopTrades(Station *st, const std::vector<IndustryID> &added, IndustryID part_for);
/** A station that lost its last part (grey sign) forgets its industry and switches, so a part that brings it back is built for its own (DESIGN.md Freight reach of a stop). */
void OnPeepStationEmptied(Station *st);
bool ServesTraderOf(const Station *st, IndustryID industry);
bool IndustryTradesWithType(const Industry *industry, IndustryType type);
bool InIndustryRing(TileIndex tile, const Industry *but = nullptr);
/**
 * Why an industry of @p type cannot be founded with its north tile at @p tile and @p layout: the free ring round it and round
 * its neighbours, the water side, and the gap to its trade partners, which a company's funding at a tile it picked (@p chosen_tile) skips.
 */
CommandCost CheckIndustryRing(TileIndex tile, std::span<const IndustryTileLayoutTile> layout, IndustryType type, bool chosen_tile, const Industry *growing = nullptr);
bool IndustryRingHoldsBlocker(const Industry *industry);
bool IndustryNearTrader(const Industry *industry);
bool IndustryLacksWaterSide(const Industry *industry);
IndustryID ResolvePartFor(const TileArea &area, bool reaches, TileIndex for_tile);
/** A station near @p industry switched off delivering @p cargo to it, for its window. */
std::optional<StationID> PeepTakerOffAt(const Industry *industry, CargoType cargo);
void SetPeepIndustryAsked(Industry *industry, size_t slot, uint64_t asked);
uint PeepStocksOff();
void BuildPeepShelfCargos();
/** Whether a grocery keeps @p cargo on its shelves. */
bool IsPeepFoodCargo(CargoType cargo);
uint PeepStoresOff();
uint PeepSitesOff();
uint PeepDriversOff();
uint PeepDepotsOff();
uint PeepHqsOff();
uint PeepStationsOff();
uint PeepHeldJobsOff();
uint PeepRostersOff();
uint PeepPowerOff();
uint DeliverPeepStoreCargo(const Industry *store, CargoType cargo, uint amount, CompanyID company);
bool PeepTownHasFood(TownID town);
bool PeepTownHasGrocery(TownID town);
bool IsPeepStoreGrey(const Industry *industry);

/** What the industry window shows of a store's shelf, in units of the cargo it is shown at. */
struct PeepShelfView {
	std::optional<PeepFood> food; ///< The food a grocery's shelf holds, any of its cargos. None for a shelf of one cargo, named by it.
	uint stock;
	uint warehouse; ///< Where the intake closes.
	bool closed;
	bool used;      ///< It holds stock, sold some or has its intake closed, so its line shows the figures and the intake.
	bool material = false;   ///< A builders' yard's shelf, which sells nothing, so an unused one reads as no deliveries yet.
	bool homes_wait = false; ///< Its town's yards hold less of it than the oldest building site needs.
	bool menu = false;       ///< A food on a restaurant's menu, as against its kitchen's. A café's foods are all its menu and read as other shelves.
};
std::optional<PeepShelfView> PeepStoreShelf(const Industry *industry, CargoType cargo);
/**
 * A taker holding under this many peep days of its need is low to freight on call (DESIGN.md Freight departures on call), a store's open shelf
 * also under half its room. A founding draw stops at that line, but can also take the stock the close right after throws out.
 */
static constexpr uint TAKER_LOW_DAYS = 2;
/** A shelf or fuel tank holding under this many peep days of its use is about to run out, which starts a vehicle without a line early (DESIGN.md When a vehicle without a line leaves). */
static constexpr uint TAKER_RUNNING_OUT_DAYS = 1;
bool IsPeepTakerLow(const Industry *ind, size_t input);
std::optional<bool> PeepShelfLow(const Industry *industry, CargoType cargo, uint low_days = TAKER_LOW_DAYS);

/** A grocery of a town as the Needs window lists it, with the grey test's reading of each shelf. */
struct PeepGroceryView {
	TileIndex tile;    ///< Its work tile, where shoppers go.
	PeepFoods missing; ///< Foods short of a shopper's portion.
	bool held;         ///< Whether some shelf ever held a portion.
};
std::vector<PeepGroceryView> PeepTownGroceries(TownID town);

/** A restaurant of a town as the Needs window lists it (DESIGN.md Restaurants as attractions). Foods count in meal order: bread, dairy, meat, eggs, bugos, fish, vegetables. */
struct PeepRestaurantView {
	TileIndex tile;               ///< Its work tile, which a click on the row scrolls to.
	std::vector<uint8_t> menu{};  ///< Its menu foods, in the order it takes them.
	bool draws = false;           ///< It drew visitors at the last daily check.
	bool stocked = false;         ///< Some delivery reached it, or it holds food.
	bool full = false;            ///< Its kitchen holds a tasting portion of each food now, so it draws from the next check.
	uint8_t staples_missing = 0;  ///< Bits, in meal order, of the bread, dairy and vegetables it lacks a tasting portion of.
	uint8_t proteins_short = 0;   ///< Proteins short of the three a full kitchen holds.
};
/** Foods a restaurant can take, in meal order. */
static constexpr uint PEEP_MEAL_KINDS = 7;
/** Bits, in meal order, of the staple foods a full kitchen holds: bread, dairy and vegetables. */
static constexpr uint8_t PEEP_MEAL_STAPLE_BITS = 1U << 0 | 1U << 1 | 1U << 6;
std::vector<PeepRestaurantView> PeepTownRestaurants(TownID town);
/** How many restaurants of @p town drew visitors at the last daily check, for a link graph job's copy of the town. */
uint16_t PeepTownDrawingRestaurants(TownID town);
/** The share of @p town's tourist pull this month that its drawing restaurants make, in 65536ths, read on the main thread. */
uint32_t PeepRestaurantPullShare(TownID town);

/** What the residents of a town burned at the last power pass, against what they needed, in kilograms of coal. */
struct TownPower {
	uint32_t need = 0;
	uint32_t got = 0;
	uint32_t growth_got = 0; ///< Of #got, what the residents past the founding size got in their own round.
	uint32_t closed = 0; ///< Of what it got, what power stations closed since the pass gave, which it keeps until the next.
};
TownPower PeepTownPower(TownID town);
TownPower PeepTownGrowthPower(const Town *town);
bool PeepTownPowerShortOfCrew(const Town *town);

/** The power station the town window's Power row names, the one that feeds the town. */
struct PeepPowerFeeder {
	IndustryID industry;
	TileIndex work; ///< Its crew's work tile. The distance runs to it, and a click on the row scrolls to it.
	uint distance;  ///< Tiles from the town centre to the work tile. The power pass sorts by it.
};
std::optional<PeepPowerFeeder> PeepTownPowerFeeder(const Town *town);

/** A town a power station's industry window lists: the coal it burned there at the last pass, and its whole need, in kilograms. */
struct PeepPowerRow {
	TownID town;
	uint32_t burned;
	uint32_t need;
};
std::optional<std::vector<PeepPowerRow>> PeepPowerRows(const Industry *industry);

/** Kinds of People news, each sent at most once per town every 30 peep days. */
enum class PeopleNews : uint8_t {
	Hamlet,
	Stranded,
	ShopsShort, ///< A town's shoppers fall short of a food, or of a ride to their groceries.
	ShopsBack,  ///< What a shortage item named is back.
	PowerLost,  ///< A town loses homes for want of power.
	PowerBack,  ///< That town is back over half powered.
	ClinicShort, ///< A town's patients fall short of medicine.
	ClinicBack,  ///< Its clinics have medicine again.
	Festival,    ///< A town's festival starts in 2 peep days.
	Leaving,     ///< A town's shed residents move to another town.
	Sleeper,     ///< A city sends a town its growth.
	Quit,        ///< Workers quit a job no ride gets them to on time.
};
bool TakePeopleNewsSlot(const Town *town, PeopleNews kind);
void HandOverPeepStrandingDebt(TownID town, CompanyID from, CompanyID to);
bool IsPeepHomeEmpty(TileIndex tile);
bool PeepWorkplaceSuppliesPassengers(TileIndex tile);
bool IsPeepHouseGrey(TileIndex north);
uint PeepHousePopulation(TileIndex north, const HouseSpec *hs);
uint PeepHousePlaces(TileIndex north, const HouseSpec *hs);
bool PeepTownOwesHomes(TownID town);
/** People waiting in the container homes of @p town. */
uint PeepTownContainerOccupants(TownID town);
uint PeepTownOwedHomes(TownID town);
/** A town that owes homes to residents waiting in container homes counts its growth down this many times as fast (DESIGN.md Displaced residents). */
static constexpr int PEEP_REHOUSE_GROWTH_SPEEDUP = 4;

/**
 * While one stands, residents a removed house leaves waiting move into container homes only once the last one goes, after the command that cleared
 * them. A command's test and run then see the same map, and a container never goes up where the command clears next.
 */
class PeepDisplaceHold {
public:
	PeepDisplaceHold();
	~PeepDisplaceHold();
	PeepDisplaceHold(const PeepDisplaceHold &) = delete;
	PeepDisplaceHold &operator=(const PeepDisplaceHold &) = delete;
};
/** What holds a town from starting a home, checked in this order. */
enum class PeepGrowthHold : uint8_t {
	None,
	EmptyHomes, ///< An empty home to fill first.
	Needs,      ///< Too few of its needs rides met.
	Food,
	Power,
	Sites,      ///< As many building sites as its cap allows.
};
PeepGrowthHold PeepTownGrowthHold(const Town *town);

/**
 * While one stands, the town clears lived-in homes for something other than renewal: a store, office, walk passage or promenade. Their residents keep
 * their jobs and wait in container homes at its edge, with no company charged, which go up once the new building stands (DESIGN.md Moving house).
 */
class PeepTownClearing {
public:
	PeepTownClearing();
	~PeepTownClearing();
	PeepTownClearing(const PeepTownClearing &) = delete;
	PeepTownClearing &operator=(const PeepTownClearing &) = delete;
private:
	PeepDisplaceHold hold;
};

/** While one stands, the homes a town starts are a growth step of @p city sent to it, which city workers fill (DESIGN.md Moving house). */
class PeepSleeperStep {
public:
	explicit PeepSleeperStep(TownID city);
	~PeepSleeperStep();
	PeepSleeperStep(const PeepSleeperStep &) = delete;
	PeepSleeperStep &operator=(const PeepSleeperStep &) = delete;
	bool NotedHome() const;
private:
	TownID was;
	uint64_t noted_before;
};
/** From these residents a city sends 1 growth step in 8 to a sleeper town even with room at home. */
static constexpr uint SLEEPER_STEP_RESIDENTS = 5000;
/** Home tries of a town's growth in a row that built nothing, from which a step finds no free plot: above the 99.5th percentile of the runs that ended in a home. */
static constexpr uint SLEEPER_NO_PLOT_MISSES = 70;
void OnPeepHomeStepFull();
Town *PickSleeperTown(const Town *city);
void OnPeepSleeperGrew(const Town *city, const Town *sleeper);

/** The residents @p town shed who wait in container homes of another town, and the town most of them wait in (DESIGN.md Moving house). */
struct PeepTownMoving {
	uint people = 0;
	TownID to = TownID::Invalid();
};
PeepTownMoving PeepTownMovers(TownID town);
/**
 * The moved residents of a town and those who moved out of it, counted from the moved marks by home town and family town, with the town most moved from
 * and to and how many did (DESIGN.md Moving house).
 */
struct PeepTownMoves {
	uint moved_in = 0;
	TownID from = TownID::Invalid();
	uint from_count = 0;
	uint riders = 0; ///< Of those moved in from #from, the ones whose job is there.
	uint moved_out = 0;
	TownID to = TownID::Invalid();
	uint to_count = 0;
};
PeepTownMoves PeepTownMovesOf(TownID town);
bool PeepTownMayGrow(const Town *town);
/** Whether the test console lifted every peep hold on @p town's homes, its building site cap included, along with the hold on a town no station serves. */
bool PeepGrowthTested(TownID town);
bool PeepTownMayRenew(const Town *town);
bool PeepTownSitesFull(const Town *town);
/** How much of a material a town's builders' yards hold against its oldest building site's need. */
enum class PeepMaterialHeld : uint8_t {
	Enough, ///< At least the site's need, together.
	Some,   ///< Less than that, but some yard's window shows a unit of it.
	None,   ///< No yard's window shows a unit of it.
};

/** What a town's building sites wait for, for its growth cause row. */
struct PeepSiteWait {
	uint sites;                           ///< Homes it is building.
	bool yard;                            ///< It has a builders' yard.
	std::array<PeepMaterialHeld, 3> held; ///< Wood, steel and glass.
};
PeepSiteWait PeepTownSiteWait(const Town *town);
bool PeepTownWaitsForFood(const Town *town);
std::optional<uint> PeepTownPowerShare(const Town *town);
bool PeepTownWaitsForPower(const Town *town);
bool PeepHomeEmptiedForPower(TileIndex north);
uint PeepTownEmptyHomes(TownID town);
void OnPeepTownFounded(Town *town, const OrthogonalTileArea &houses);
/** Minute of the peep day, 0 at midnight. */
uint PeepClockMinute();
/** Day of the peep week, 0 on Monday to 6 on Sunday. */
uint PeepClockWeekday();
void ClearPeeps();
void AfterLoadPeeps();
void OnTick_Peeps();

#endif /* PEEPS_PEEP_H */
