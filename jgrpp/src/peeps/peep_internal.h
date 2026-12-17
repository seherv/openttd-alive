/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_internal.h What the peep modules share with each other and with nothing else: the schedule wheel and the small helpers the
 * event path calls on every peep, inline since the modules build apart, the rates two modules draw from alike, and each module's entry points.
 * Each module: peep.cpp owns the records, the slots, the houses and the tick. peep_trip.cpp runs a peep's day. peep_crew.cpp runs the industries.
 * peep_mood.cpp keeps the town moods, ratings and strandings. peep_plan.cpp counts what the planner reads and installs what it plans. peep_home.cpp empties and refills homes.
 * peep_power.cpp hands the power stations' coal to the towns in reach. peep_site.cpp keeps the building sites the builders' yards finish.
 */

#ifndef PEEPS_PEEP_INTERNAL_H
#define PEEPS_PEEP_INTERNAL_H

#include "peep_world.h"
#include "peep_walk.h"
#include "peep_walkpair.h"
#include "../date_func.h"
#include "../map_func.h"

#include <optional>
#include <span>
#include <utility>
#include <vector>

struct Line;

/** What a town's character is scored from, read from the land and industries round its centre (peep_character.cpp). */
struct TownCharacterPlace {
	TownID town = TownID::Invalid();
	uint population = 0;
	uint sea_near = 0; ///< Sea tiles close by.
	uint sea_wide = 0; ///< Sea tiles farther out.
	int bay = 0;       ///< Sea share close by over the share farther out, in thousandths.
	bool mouth = false; ///< A river meets the sea within reach.
	bool river = false; ///< A river runs by the centre.
	uint height = 0;
	uint rough = 0;    ///< Spread of land heights round the centre.
	uint8_t tags = 0;  ///< Coast and mountain tags.
	uint works = 0;    ///< Industries in reach, stores aside.
};

TownCharacterPlace ReadTownCharacterPlace(const Town *town);
uint64_t PeepLastMonthTicks();
void ForgetCouncilTown(TownID town);
void ForgetCouncilIndustry(IndustryID industry, bool closed_by_game);
void ForgetCouncilStation(StationID station);
void MoveCouncilStation(StationID from, StationID to);
void ForgetCouncilCompany(CompanyID company, CompanyID successor);
void ClosePeepCouncilDay();
void ForgetCouncilBus(VehicleID vehicle);
void MoveCouncilBus(VehicleID from, VehicleID to);
bool ClosePeepCouncilTender(TownID town, CouncilKind kind);
bool AgePeepCouncilSponsorship(TownID town, CompanyID company, uint reviews);
void ShiftPeepCouncilDates(EconTime::DateDelta interval);
std::string_view TownCharacterName(TownCharacter character);
std::optional<TownCharacter> ParseTownCharacter(std::string_view name);
/** Every offset in the square of @p radius tiles either way, by Manhattan distance, so a site search tries the land nearest its point first. */
std::vector<TileIndexDiffC> SquareOffsetsNearestFirst(int radius);

/** Chance in percent that a peep without a job goes out on a given day. */
static constexpr uint OUTING_DAY_PERCENT = 50;
/** Chance in percent that a worker goes out in the evening after work, by habit. */
inline constexpr std::array<uint, to_underlying(PeepHabit::End)> OUTING_EVENING_PERCENT = {20, 40, 60};
/** Chance in percent that an outing keeping to the clock visits the peep's family town instead, on a day other than Sunday (#FamilyVisitPercent). */
static constexpr uint FAMILY_VISIT_PERCENT = 5;
/** Chance in ten-thousandths that a worker takes a workday off for a trip, so an office worker takes about 1.1 peep days off a game year at day length 24. */
static constexpr uint TOUR_DAY_OFF_CHANCE = 360;
/** Chance in ten-thousandths that a peep without a job takes a trip on a given day. */
static constexpr uint TOUR_IDLE_DAY_CHANCE = 500;
/** How often each travel appetite takes trips, in halves of the normal rate. */
/* inline, so the inline TourChance below names one array in every module. */
inline constexpr std::array<uint, PEEP_APPETITES> TOUR_APPETITE_HALVES = {1, 2, 4};
/** Peeps of a town without a park travel half again as often, in halves. */
static constexpr uint TOUR_NO_PARK_HALVES = 3;
/** A trip turned away for full beds adds this to its town's hotel demand. */
static constexpr uint32_t HOTEL_DEMAND_PER_TRIP = 256;

/** A roster worker looks up its way to a duty this long before it starts, so a rota change takes only days opening later (DESIGN.md Transport staff rebalance, Shifts). */
static constexpr uint ROSTER_PLAN_TICKS = 4 * PEEP_TICKS_PER_HOUR;
/** Spare time a roster worker leaves on top of a walk, a drive or a line's run in. */
static constexpr uint ROSTER_WALK_SLACK_TICKS = 10 * PEEP_TICKS_PER_MINUTE;
/** Spare time a roster worker leaves on top of a ride in by no line it knows the times of, whose vehicle it waits for. */
static constexpr uint ROSTER_RIDE_SLACK_TICKS = 45 * PEEP_TICKS_PER_MINUTE;
/** The most a driver whose van round out is long plans earlier than #ROSTER_PLAN_TICKS, and its van earlier than the fixed lead (PeepVanExtraLead). */
static constexpr uint DRIVER_PLAN_EXTRA_MOST_TICKS = 6 * PEEP_TICKS_PER_HOUR;
/** The most a relief comes before a duty's end, for a vehicle whose rounds take longer than twice this. */
static constexpr uint64_t RELIEF_LEAD_MAX_TICKS = 2 * PEEP_TICKS_PER_HOUR;
/** The most DriverPlanExtra gives. */
static constexpr uint64_t DRIVER_PLAN_EXTRA_BOUND_TICKS = RELIEF_LEAD_MAX_TICKS + DRIVER_PLAN_EXTRA_MOST_TICKS;

/** The rest a rota change, or a cover in place of a standby, leaves a worker between two duties where it can, the EU's daily rest. */
static constexpr int64_t ROTA_REST_TICKS = 11 * PEEP_TICKS_PER_HOUR;

/** A shopper walks twice as far as anyone else, since people walk to the shops far more often than they walk to work. */
static constexpr uint SHOP_WALK_TILES = 2 * PEEP_WALK_TILES;
/** Residents past the shopping walk from every grocery that make their town build another, whatever its store count says (DESIGN.md Needs loop, Shopping walk). */
static constexpr uint32_t FAR_SHOPPERS_FOR_GROCERY = 500;

/** What a shopper takes home of each food, in #PEEP_FOOD_DAY parts. */
static constexpr uint32_t PEEP_SHOP_PORTION = PEEP_SHOP_EVERY_DAYS * PEEP_FOOD_DAY;
/** What a goods shopper takes home of each kind, and a patient of medicine, in #PEEP_FOOD_DAY parts. */
static constexpr uint32_t PEEP_GOODS_PORTION = PEEP_GOODS_EVERY_DAYS * PEEP_FOOD_DAY;
static constexpr uint32_t PEEP_MEDICINE_PORTION = PEEP_CLINIC_EVERY_DAYS * PEEP_FOOD_DAY;
/** What a meal takes of each food its eatery serves: a third of a peep day's food over three foods (DESIGN.md Town needs: meals out). */
static constexpr uint32_t PEEP_MEAL_PORTION = PEEP_FOOD_DAY * PEEP_FOODS / (3 * PEEP_MEAL_FOODS);
/** Share of new residents who look for work. */
static constexpr uint SEEKS_WORK_PERCENT = 50;
/** A day worker eats lunch 1 shift in this many, at the shift's middle (DESIGN.md Town needs: meals out). */
static constexpr uint LUNCH_EVERY_SHIFTS = 3;

/**
 * Parts of each menu food that @p residents eat out a peep day. Sizes an eatery's room. Counts their evening meals, and lunch
 * as if every resident who looks for work held a day job, so a fed eatery has room for its lunches (DESIGN.md Town needs: meals out).
 */
inline uint64_t PeepMealUse(uint64_t residents)
{
	constexpr uint64_t scale = 100 * LUNCH_EVERY_SHIFTS * PEEP_MEAL_EVERY_DAYS;
	constexpr uint64_t meals_scaled = 100 * LUNCH_EVERY_SHIFTS + SEEKS_WORK_PERCENT * PEEP_MEAL_EVERY_DAYS;
	return residents * PEEP_MEAL_PORTION * meals_scaled / scale;
}

uint64_t GramsPerUnit(CargoType cargo);

/** Share of new residents who are retired (Eurostat 2023, EU population 65 and over). */
static constexpr uint RETIRED_PERCENT = 20;
/** A retiree breakfasts at the bar 5 days in 7 and has tapas 1 day in 2, in every town (DESIGN.md Bar culture). */
static constexpr uint BAR_BREAKFAST_DAYS = 5;
static constexpr uint BAR_WEEK_DAYS = 7;
static constexpr uint BAR_TAPAS_EVERY_DAYS = 2;

/** A retiree's bar visit from this minute on is tapas, before it breakfast, which always ends by then. */
static constexpr uint PEEP_TAPAS_FROM_MINUTE = 13 * 60;

/** Whether a bar visit at @p at is tapas rather than breakfast. */
inline bool PeepBarIsTapas(ScaledTickCounter at)
{
	return at % PEEP_TICKS_PER_DAY >= PEEP_TAPAS_FROM_MINUTE * PEEP_TICKS_PER_MINUTE;
}

/** Parts of each menu food that the retirees among @p residents eat at the bar a peep day, breakfast and tapas, which every town's eateries make room for. */
inline uint64_t PeepBarMealUse(uint64_t residents)
{
	constexpr uint64_t scale = 100 * BAR_WEEK_DAYS * BAR_TAPAS_EVERY_DAYS;
	constexpr uint64_t meals_scaled = RETIRED_PERCENT * (BAR_BREAKFAST_DAYS * BAR_TAPAS_EVERY_DAYS + BAR_WEEK_DAYS);
	return residents * PEEP_MEAL_PORTION * meals_scaled / scale;
}

/** The wished rides that count their legs, which the companies' rides half sets against the legs of goods trips. */
static constexpr std::array<PeepRideKind, 3> PEEP_RIDE_WISHES = {PeepRideKind::Outing, PeepRideKind::Family, PeepRideKind::Trip};

/** What a portion of @p ware is, a goods shopper's, a patient's or a diner's, in #PEEP_FOOD_DAY parts. */
inline uint32_t PeepWarePortion(PeepWare ware)
{
	if (IsPeepMealWare(ware)) return PEEP_MEAL_PORTION;
	return ware == PeepWare::Medicine ? PEEP_MEDICINE_PORTION : PEEP_GOODS_PORTION;
}

/** Food a shopper found on its grocery's shelves by the company that delivered it, in 256ths of a food, so a whole food from one company is 256. */
using PeepCompanyFood = std::array<uint32_t, MAX_COMPANIES>;

/** Running totals of the weights of the towns peeps of one town keep family in. */
using FamilyWeights = std::vector<std::pair<uint64_t, TownID>>;

/** One step of a module's state digest: folds @p value into @p digest (FNV-1a over 64-bit words). */
inline uint64_t MixDigest(uint64_t digest, uint64_t value)
{
	return (digest ^ value) * 0x100000001B3ULL;
}

/** A hash of @p index and @p key, which spreads a peep's days and cars over the peeps without anything saved. */
inline uint64_t PeepHash(uint32_t index, uint64_t key)
{
	uint64_t hash = (static_cast<uint64_t>(index) << 32 | (key & UINT32_MAX)) * 0x9E3779B97F4A7C15ULL;
	hash ^= hash >> 31;
	hash *= 0xBF58476D1CE4E5B9ULL;
	hash ^= hash >> 29;
	return hash;
}

/* The schedule wheel. */

inline void SchedulePeep(uint32_t index, ScaledTickCounter at)
{
	assert(at > _scaled_tick_counter && at - _scaled_tick_counter < PEEP_WHEEL_SIZE);
	uint32_t &head = _peep_world.wheel_heads[at & PEEP_WHEEL_MASK];
	_peep_world.wheel_next[index] = head;
	head = index;
}

inline void WakeAt(uint32_t index, ScaledTickCounter at)
{
	_peep_world.peeps[index].next_event = at;
	SchedulePeep(index, at);
}

inline void WakeAfter(uint32_t index, uint delay)
{
	WakeAt(index, _scaled_tick_counter + std::max(delay, 1U));
}

/** Take @p index out of the list starting at @p head and linked through @p next. */
void Unlink(uint32_t &head, uint32_t index, uint32_t Peep::*next);

inline void UnlinkFromWheel(uint32_t index)
{
	std::vector<uint32_t> &next = _peep_world.wheel_next;
	uint32_t *link = &_peep_world.wheel_heads[_peep_world.peeps[index].next_event & PEEP_WHEEL_MASK];
	while (*link != index) {
		assert(*link != PEEP_NONE);
		link = &next[*link];
	}
	*link = next[index];
	next[index] = PEEP_NONE;
}

/* Small helpers the event path calls on every peep. */

/** The bed @p index sleeps in and goes out from on a long trip, or INVALID_TILE before it checks in. */
inline TileIndex GuestBed(uint32_t index)
{
	/* Only a peep on a trip holds a stay, and the check spares most peeps a lookup on every event. */
	if (_peep_world.peeps[index].purpose != PeepPurpose::Tour) return INVALID_TILE;
	auto it = _peep_world.stays.find(index);
	return it != _peep_world.stays.end() ? it->second.bed : INVALID_TILE;
}

/** Where @p index goes out from and comes back to: its bed while it stays over, else its home. */
inline TileIndex PeepBase(uint32_t index)
{
	const TileIndex bed = GuestBed(index);
	return bed != INVALID_TILE ? bed : _peep_world.peeps[index].home;
}

/** Chance in ten-thousandths that @p peep takes a trip on a day it is @p busy at work, else on a free day, by its travel appetite and whether its town has a park. */
inline uint TourChance(const Peep &peep, bool park_at_home, bool busy)
{
	const uint chance = busy ? TOUR_DAY_OFF_CHANCE : TOUR_IDLE_DAY_CHANCE;
	return chance * TOUR_APPETITE_HALVES[peep.appetite] * (park_at_home ? 2 : TOUR_NO_PARK_HALVES) / 4;
}

/**
 * Whether @p index walks a dog, about 1 peep in 9: a quarter of European households keep one (FEDIAF Facts and Figures 2025) at about 2.3 people a
 * household (Eurostat 2023), and one of them walks it. Hashed from the index, so it is never saved and a reused slot keeps the dog.
 */
inline bool PeepHasDog(uint32_t index)
{
	return index * 2654435761U % 100 < 11;
}

/** Whether kid @p index is young enough for a parent to walk it to school, about half of them. Hashed from the index like #PeepHasDog. */
inline bool PeepIsYoungKid(uint32_t index)
{
	return index * 2246822519U % 100 < 50;
}

inline bool HasParkAtHome(const Peep &peep)
{
	return PeepTownSights(PeepHomeTown(peep)).parks > 0;
}

/** Whether a peep's outings end by midnight. A night owl without a job goes out at night and comes home whenever. */
inline bool KeepsToClock(const Peep &peep)
{
	return !peep.night_owl || peep.work != INVALID_TILE;
}

/** A worker takes a summer holiday with this chance in percent each year (DESIGN.md Weekends and summer holidays). */
static constexpr uint HOLIDAY_PERCENT = 50;
static constexpr uint PEEP_WEEKEND_FIRST_DAY = 5;
static constexpr uint PEEP_SUNDAY = 6;

inline uint64_t PeepToday()
{
	return _scaled_tick_counter / PEEP_TICKS_PER_DAY;
}

constexpr uint PeepWeekday(uint64_t day)
{
	return static_cast<uint>(day % PEEP_WEEK_DAYS);
}

/** Whether offices and schools open on peep day @p day, Monday to Friday. Every check for a workday reads this. */
constexpr bool IsPeepWorkday(uint64_t day)
{
	return PeepWeekday(day) < PEEP_WEEKEND_FIRST_DAY;
}

bool IsPeepSummer(uint64_t day);
CalTime::Date PeepDayCalendarDate(uint64_t day);

/** Festival evening crowds gather round the town centre from 19:00 to 23:00 (DESIGN.md Town festivals). */
static constexpr uint FESTIVAL_EVENING_MINUTE = 19 * 60;
static constexpr uint FESTIVAL_EVENING_END_MINUTE = 23 * 60;
bool IsPeepFestivalEvening(TownID town);
bool IsFestivalCrowdPlace(TileIndex tile);
std::optional<uint64_t> NextPeepFestival(TownID town);
void FestivalDay();
void SetPeepFestivalTest(TownID town, uint64_t start);
void ClearPeepFestivalTest();
void SetPeepGrowthTest(TownID town, bool lifted);
void ClearPeepGrowthTest();

/** Whether schools hold class on peep day @p day: a workday outside the summer holidays. */
inline bool IsPeepSchoolDay(uint64_t day)
{
	return IsPeepWorkday(day) && !IsPeepSummer(day);
}

/** The stores whose day staff keep the office week, off at the weekend. */
inline constexpr PeepStoreKinds PEEP_OFFICE_WEEK_KINDS{PeepStoreKind::School, PeepStoreKind::University, PeepStoreKind::TownHall, PeepStoreKind::PostOffice, PeepStoreKind::Offices};

bool KeepsOfficeWeek(const Peep &peep);
bool WorksAtSchool(const Peep &peep);

/** Whether @p peep goes out only on foot near home, never on a trip, a family visit or an outing by ride: a kid (DESIGN.md Weekends and summer holidays). */
inline bool StaysInTown(const Peep &peep)
{
	return peep.Age() == PeepAge::Kid;
}

/** Whether @p peep goes to class on a school day: a kid to school, a student to a university. */
inline bool AttendsClass(const Peep &peep)
{
	return peep.Age() == PeepAge::Kid || peep.Age() == PeepAge::Student;
}

/** Whether @p peep goes to work or class on a day that is a workday when @p workday and a school day when @p school_day. */
inline bool PeepBusyOn(const Peep &peep, bool workday, bool school_day)
{
	if (peep.work != INVALID_TILE && WorksAtSchool(peep)) return school_day;
	if (peep.work != INVALID_TILE) return workday || !KeepsOfficeWeek(peep);
	return AttendsClass(peep) && school_day;
}


/** Chance in percent that an outing on peep day @p day visits the peep's family town instead, twice the usual on a Sunday. */
constexpr uint FamilyVisitPercent(uint64_t day)
{
	return PeepWeekday(day) == PEEP_SUNDAY ? 2 * FAMILY_VISIT_PERCENT : FAMILY_VISIT_PERCENT;
}

inline uint32_t ReachGroup(StationID station)
{
	const std::vector<uint32_t> &groups = _peep_world.reach_groups;
	return station.base() < groups.size() ? groups[station.base()] : NO_REACH_GROUP;
}

/** Whether miss @p miss is a shopper's or a patient's want of stock, where the others are rides missed. */
inline bool IsFoodMiss(PeepMiss miss)
{
	return miss >= PeepMiss::NoFood && miss <= PeepMiss::NoMeal;
}

/* peep.cpp: records, slots, jobs, families and houses. */
PeepBuilding *RegisterHouse(TileIndex tile);
void RegisterIndustryWorkplace(TileIndex tile, uint16_t jobs, uint16_t night_jobs, bool store);
void UnregisterBuilding(PeepBuildings::iterator it);
bool CheckOut(uint32_t index);
void FreePeep(uint32_t index);
void AssignJob(uint32_t index, TileIndex tile, PeepBuilding &workplace, bool night);
bool DrawNightShift(const PeepBuilding &workplace);
void LoseJob(uint32_t index);
void EndJob(uint32_t index);
void MoveOut(uint32_t index);
void WeighFamilyTowns(const Town *home, FamilyWeights &weights);
void MoveIn(TileIndex home, PeepBuilding &building, const FamilyWeights &family);
std::vector<uint32_t> ListMembers(uint32_t head, uint32_t Peep::*next);

class LinkGraph;
uint64_t LinkTicks(const LinkGraph &graph, CargoType cargo, const Station *from, const Station *to);

/** The stations a peep boards at and gets off at. */
struct PeepRide {
	const Station *board;
	const Station *alight;
};

/* peep_trip.cpp: a peep's day, from the morning plan to the way home. */
bool ClassRunFits(const Peep &peep, CargoType cargo, const PeepRide &there, const PeepRide &back);
ScaledTickCounter NextDeparture(const Peep &peep, ScaledTickCounter now);
std::optional<uint> PeepCommuteWalk(const Peep &peep, WalkPairSite site);
bool IsPeepStation(const Station *st, CargoType cargo, bool accepting);
void CollectPeepStations(TileIndex tile, CargoType cargo, bool accepting, std::vector<const Station *> &stations);
TownID PeepJobTown(TileIndex tile);
bool OrderPeepStations(std::vector<const Station *> &stations, TileIndex tile, const Town *town, const Station *at);
const Station *PeekPeepAlight(const Peep &peep);
/** The ride the plan offers @p peep now between @p from and @p to, without the counts a trip keeps. */
std::optional<PeepRide> PeekPeepRide(const Peep &peep, TileIndex from, TileIndex to);
/** The stops after its board on @p ride's shortest planned route, its alight last. */
std::vector<StationID> PeepRideHops(const PeepRide &ride);
/** The ticks @p ride takes by its planned route, else by its direct link or the straight way. */
uint64_t PeepLegTicks(const PeepRide &ride);
/** The ticks a walk between stop @p st and @p place takes. */
uint PeepStopWalkTicks(const Station *st, TileIndex place);
/** A walk with no stop. */
struct PeepWalk {
	uint ticks;
	uint tiles; ///< The limit its way is traced within.
};
/** The walk @p peep would take between @p from and @p to, nothing when it would ride. Searched without the cache and its counts. */
std::optional<PeepWalk> PeekPeepWalk(const Peep &peep, TileIndex from, TileIndex to);
/** The walk between a car's kerb and a place, searched without the cache and its counts. */
std::optional<PeepWalk> PeekPeepKerbWalk(TileIndex from, TileIndex to);
/** How a roster worker at home gets to the duty it planned. */
enum class PeepDutyWay : uint8_t {
	None,       ///< No duty is planned, or it is a driver, whose way depends on the vans.
	Walk,
	Ride,
	Car,        ///< In its own car.
	Driven,     ///< By its employer, since no ride gets it in on time.
	NoRideIn,   ///< It stays home, since nothing gets it in on time.
	NoRideHome, ///< It stays home, since nothing takes it home after the duty.
};
/** How the roster worker @p index at home would get to the duty it planned, found as it leaves but without the counts. */
PeepDutyWay PeekPeepDutyWay(uint32_t index);
std::span<const Station *const> LeisureStops(TileIndex home, TownID town);
const Station *LeisureStation(TileIndex home, TownID town);
const Station *CountingStop(std::span<const Station *const> stops, PeepRideKind kind, TownID town);
const Station *DrawingStop(std::span<const Station *const> stops, const Station *counted, const Peep &peep, PeepRideKind kind);
void AdvancePeep(uint32_t index);
void SweepStrayPeeps(ScaledTickCounter now);
void SweepVehiclePeeps(ScaledTickCounter now);
void StartNewJob(uint32_t index);
void HirePeepPlatformCrew(TileIndex crew_tile, StationID dock, std::vector<uint32_t> &hired);
void LandPlatformCrew(uint32_t index, TileIndex crew_tile);
void LandCrewAtDock(uint32_t index, const Station *dock);
void SendPlatformCrewHome(uint32_t index);
void OpenPeepPlatformDay(Industry *industry, const PeepCrew &crew);
void ClosePeepPlatformDay(const Industry *industry, PeepCrew &crew);
/** Walk @p index from @p from to its target, as a trip on foot. */
void WalkPeepTo(uint32_t index, TileIndex from);

/* peep_school.cpp: where kids and students go to class. */
TileIndex OwnTownSchool(const Peep &peep);
TileIndex OtherTownSchool(const Peep &peep);
TileIndex PeepSchoolFor(const Peep &peep);
TileIndex PeepUniversityFor(const Peep &peep);

/* peep_crew.cpp: industry crews and stocks. */
/** Which intakes an acceptance scan counts as open, to show what a station would take without them. Outside such a scan every intake is as it is. */
enum class PeepIntakeScan : uint8_t {
	Real,        ///< Every intake as it is.
	AllOpen,     ///< Every intake open.
	WaitingOpen, ///< Only the intakes of factory inputs waiting for their main input open.
	OthersOpen,  ///< Every intake open but those waiting for a main input, store shelves included.
};
extern PeepIntakeScan _peep_intake_scan;
void StartCrew(const Industry *industry);
void AddCrewWorkplace(const PeepCrew &crew, const Industry *industry);
TileIndex FitCrewTile(PeepCrew &crew, const Industry *industry);
void FitStocks(PeepCrew &crew, const Industry *industry);
void ForgetPeepStationTrades(StationID station);
void ForgetPeepIndustryTrades(IndustryID industry);
/** The day's crew recount, which returns its shift plants' roster digest. */
uint64_t UpdateCrews();
void CountShift(const Peep &peep);
bool IsIndustryJob(TileIndex work);
/** When an industry type's crew works, by its set's badge (DESIGN.md Industry shifts). */
enum class PeepIndustryHours : uint8_t {
	Day,           ///< By day, as a house's workers do.
	TwoShifts,     ///< Rostered from 06:00 and 14:00 every day.
	RoundTheClock, ///< Rostered from 06:00, 14:00 and 22:00 every day.
};
PeepIndustryHours PeepIndustryHoursOf(IndustryType type);
/** Whether @p tile is the work tile of a shift plant's crew, which keeps its roster there. */
bool IsPeepShiftPlantTile(TileIndex tile);
uint16_t PeepCrewFigure(IndustryType type);
/** The food stock of offshore platform @p industry, in units of its food cargos together. */
uint PeepPlatformFood(const Industry *industry);
bool EatPeepPlatformFood(Industry *industry, uint aboard, uint32_t &owed);
bool PeepPlatformHungry(IndustryID platform);
PeepDrill DrillPeepPlatformWells(Industry *industry);
uint16_t PeepCrewHiredJobs(const PeepCrew &crew, const Industry *industry);
/** The innermost #PeepPickupScope, or nullptr outside loading. */
const PeepPickupScope *CurrentPeepPickupScope();

/* peep_depot.cpp: mechanics at depots and office staff at HQs. */
/** A vehicle a depot recount counts: the depot it is based at and its line. */
struct PeepVehicleBase {
	const Vehicle *vehicle;
	DepotID depot;
	const Line *line;
};
bool IsRunningVehicle(const Vehicle *v);
std::vector<PeepVehicleBase> CountBasedVehicles();
uint64_t UpdateDepotJobs(bool midnight);
void AfterLoadDepotJobs();
void ShiftDepotRefusalDates(EconTime::DateDelta interval);
const PeepHeldJobs &SetCompanyJobs(TileIndex tile, uint16_t jobs, uint16_t night_jobs, bool midnight);
void CloseCompanySite(TileIndex tile);
/** Drop the held jobs of sites no longer counted, and hold each counted site saved without them at its count, or its staff when more. */
void AfterLoadHeldJobs();
bool IsPeepCompanyWorkplace(TileIndex tile);
uint64_t StepCompanyJobs();
PeepStaffView PeepWorkplaceStaff(TileIndex tile, const PeepBuilding &workplace, uint jobs);
uint64_t UpdateHqJobs(bool midnight);
void AfterLoadHqJobs();

/* peep_roster.cpp: shift rosters of company sites (DESIGN.md Transport staff rebalance, Shifts). */
/** A station's full staff share, in 65536ths. */
static constexpr uint32_t PEEP_STAFF_SHARE_FULL = 1U << 16;
/** One worker's next duty: from @c start to @c end at @c place. */
struct PeepDutyTime {
	ScaledTickCounter start;
	ScaledTickCounter end;
	TileIndex place;
	VehicleID vehicle = VehicleID::Invalid();
};
/** Hold @p duty in @p seat at @p place, INVALID_TILE for one given up. */
inline void HoldPeepDuty(PeepSeat &seat, const PeepDutyTime &duty, TileIndex place)
{
	seat.duty_start = duty.start;
	seat.duty_end = duty.end;
	seat.duty_vehicle = duty.vehicle;
	seat.duty_place = place;
}
/** Clear the duty @p seat holds. */
inline void DropPeepDuty(PeepSeat &seat)
{
	seat.duty_start = 0;
	seat.duty_end = 0;
	seat.duty_vehicle = VehicleID::Invalid();
	seat.duty_place = INVALID_TILE;
}
/** A duty of one vehicle on a drivers' roster: when it runs, where it starts, and the driver whose turn it is, PEEP_NONE for an empty slot. */
struct PeepVehicleDuty {
	PeepDutyTime time;
	uint32_t peep = PEEP_NONE;
	int64_t day = 0; ///< The roster day it is on.
};
/** The hours @p line runs its departures today. */
PeepHours LinePeepHours(const Line &line);
/** Join @p hours into @p joined, from the earliest opening to the latest close on a day from 04:00, round the clock when they span it. */
void AddPeepHours(std::optional<PeepHours> &joined, PeepHours hours);
/** The fewest equal shifts of at most 9 hours that cover @p hours, as offsets from its opening. */
std::vector<PeepDuty> PeepShiftsOf(PeepHours hours);
/** Whether a shift starting at peep clock @p minute is a night shift: from 20:00 to 03:59. */
bool IsPeepNightShiftStart(uint minute);
/** A roster for one worker per post a shift through @p hours, a team of 7/5 of those duties rounded up once plus @p heads, whose duties go over the shifts in turn. */
PeepRoster PeepPostRoster(PeepHours hours, uint posts, uint heads);
/**
 * Set the roster of the company workplace at @p tile, keeping each worker's slot. A new roster seats the site's workers in index order.
 * @param tile The workplace.
 * @param open Peep clock minute each roster day starts at.
 * @param duties One roster day's duties, offsets from @p open.
 * @param team The workers the caller counts for them.
 */
void SetPeepRoster(PeepRosterKey key, uint16_t open, std::vector<PeepDuty> duties, uint16_t team);
void ClosePeepRoster(PeepRosterKey key);
/** Close the roster @p key and keep its workers as day workers. Those waiting at home for a duty wake and plan their day as day workers. */
void ReleasePeepRoster(PeepRosterKey key);
PeepRoster *PeepRosterAt(PeepRosterKey key);
/** The key of the roster of the staff working at the site on @p tile. */
inline PeepRosterKey SiteKey(TileIndex tile)
{
	return {tile, PeepStaff::Site};
}
/** The key of the roster of the drivers based at @p tile. */
inline PeepRosterKey DriversKey(TileIndex tile)
{
	return {tile, PeepStaff::Drivers};
}
/** The key of the roster @p peep works on, by its work tile and whether it drives. */
inline PeepRosterKey PeepRosterKeyOf(const Peep &peep)
{
	return {peep.work, peep.driver ? PeepStaff::Drivers : PeepStaff::Site};
}
PeepSeat *FindPeepSeat(uint32_t index);
bool IsPeepRosterWorker(const Peep &peep);
/** Seat @p index on the roster at @p tile in the empty slot farthest round the rota from the taken ones, if it has a roster and the peep no seat there. */
void TakePeepSeat(PeepRosterKey key, uint32_t index);
void LeavePeepSeat(PeepRosterKey key, uint32_t index);
/** The first duty of @p index that ends after @p from, the one under way included. */
std::optional<PeepDutyTime> NextPeepDuty(uint32_t index, ScaledTickCounter from);
/** The opening of the first rest day of @p index that opens from @p from, up to the roster day of @p before. */
std::optional<ScaledTickCounter> NextPeepRestDay(uint32_t index, ScaledTickCounter from, ScaledTickCounter before);
/** Whether @p peep has a duty on roster day @p day, true for a worker with no roster. */
bool PeepWorksRosterDay(const Peep &peep, uint64_t day);
/** Whether the roster day under way at @p tick is a rest day of @p index, false for a worker with no roster. */
bool PeepRestsAt(uint32_t index, ScaledTickCounter tick);

/** Whether @p peep goes to work or school on peep day @p day, a roster worker on the roster day that opens that day. */
inline bool PeepBusyOn(const Peep &peep, uint64_t day)
{
	if (peep.work != INVALID_TILE && IsPeepRosterWorker(peep)) return PeepWorksRosterDay(peep, day);
	return PeepBusyOn(peep, IsPeepWorkday(day), IsPeepSchoolDay(day));
}
/** The duties of the roster day under way at @p now, by the rota it runs. */
uint PeepRosterDayDuties(const PeepRoster &roster, ScaledTickCounter now);
/** @p roster's shift at @p now: its duties under way with their workers at their posts, or the latest to start with those who kept to it when none is. */
PeepShiftNow PeepRosterNow(const PeepRoster &roster, ScaledTickCounter now);
/** The share of @p roster's shift at @p now (#PeepRosterNow) filled, rounded up, in 65536ths. */
uint32_t PeepRosterShare(const PeepRoster &roster, ScaledTickCounter now);
/** The filled share of company site or shift plant @p workplace at @p tile now: its roster's shift, or its staff over its jobs with no roster, in 65536ths. */
uint32_t PeepSiteShare(TileIndex tile, const PeepBuilding &workplace);
/** The duties of @p roster's day under way at @p now whose rota slot no worker holds. */
uint PeepRosterUnseated(const PeepRoster &roster, ScaledTickCounter now);
/** Each shift of @p roster's day, from the opening on, with today's filled duties. */
std::vector<PeepShiftFill> PeepRosterShifts(const PeepRoster &roster, ScaledTickCounter now);
/** Whether a vehicle stops at company station @p station at peep clock @p minute, by its last count's hours. */
bool PeepStationServedAt(StationID station, uint minute);
/** A hop of a planned route. */
struct PeepRouteHop {
	StationID to;
	uint64_t ticks = 0; ///< What the ride over it takes.
};
/**
 * When the latest way over a planned route leaves its first stop, by the timetables of the lines that make its hops. A vehicle of no line counts as twice its
 * ride plus 45 minutes, since nothing tells when it comes.
 * @param cargo The cargo the riders travel as.
 * @param board The route's first stop.
 * @param hops Its hops.
 * @param earliest The peep tick from which the rider can board.
 * @param arrive_by The peep tick it must be at the last stop by.
 * @return None when nothing gets it there in time.
 */
std::optional<ScaledTickCounter> LatestPeepRouteBoarding(CargoType cargo, StationID board, std::span<const PeepRouteHop> hops, ScaledTickCounter earliest, ScaledTickCounter arrive_by);
/** Each shift of the roster of the site staff at @p place, laid on the roster day after the one under way. None without one. */
std::vector<PeepDutyTime> PeepSiteShifts(TileIndex place);
/** Turns a sum faded daily as the moods fade into its steady count a peep day, in thousandths. */
uint64_t FadedPerDayMilli(uint64_t faded);
/** Whether some service gets to the shift plant at @p place by the start of one of its shifts, no longer before it than a worker sets out, and one leaves as soon after its end. */
bool PeepAnyShiftServed(TileIndex place);
uint64_t PeepRosterDigest(PeepRosterKey key);
/** The first duty of vehicle @p vehicle on the roster at @p key that ends after @p from, none past the search's days. */
std::optional<PeepVehicleDuty> NextPeepVehicleDuty(PeepRosterKey key, VehicleID vehicle, ScaledTickCounter from);
/** Each duty of vehicle @p vehicle on the roster at @p key on the roster day under way at @p at, the earliest start first. */
std::vector<PeepVehicleDuty> PeepVehicleDutiesOn(PeepRosterKey key, VehicleID vehicle, ScaledTickCounter at);
/**
 * Vehicle @p vehicle's duties on the current rota of the roster at @p key, laid on the roster days before that rota runs, that end after @p from, the
 * earliest start first. A change waits for the next roster day, so these are the duties a vehicle new to the roster, or a crew grown, misses until then.
 * One the day's old rota runs at the same times is left out, and so is one overlapping an old duty at other times.
 */
std::vector<PeepDutyTime> PeepVehicleDutiesBeforeLive(PeepRosterKey key, VehicleID vehicle, ScaledTickCounter from);
/** Every duty of the roster at @p key that ends after @p from and starts before @p until, the earliest start first, then the lower peep index. */
std::vector<PeepVehicleDuty> PeepRosterDutiesIn(PeepRosterKey key, ScaledTickCounter from, ScaledTickCounter until);
/** The roster day of the roster at @p key that lists @p duty, by its times and vehicle, else the one its start falls in. */
int64_t PeepRosterDutyDay(PeepRosterKey key, const PeepDutyTime &duty);
/** Worker @p index's rota duties that come within the rota's rest gap of a duty from @p start to @p end. */
std::vector<PeepDutyTime> PeepDutiesNear(uint32_t index, ScaledTickCounter start, ScaledTickCounter end);
/** Give vehicle @p from's duties on the roster at @p key to @p to, an autoreplace's new head, in every rota and pinned seat. */
void MovePeepVehicleDuties(PeepRosterKey key, VehicleID from, VehicleID to);
/** Drop the kept rotas of roster days whose duties have all ended by @p now, checked hourly. */
void PrunePeepRotas(ScaledTickCounter now);
void AfterLoadPeepRosters();

/* peep_station.cpp: staff at stations, airports and docks, and their hangar mechanics. */
bool IsBasedAircraft(const Vehicle *v);
uint64_t UpdateStationJobs(bool midnight);
void AfterLoadStationJobs();
/** The staff share station @p id loads at now, from who is on site, full for one with no count. */
uint32_t PeepStationStaffShare(StationID id);
/** Redraw the staff line of station @p id's window. */
void MarkStationStaffDirty(StationID id);
/** Redraw the open station windows' staff lines each peep minute, since workers come in at any tick. */
void MarkStationStaffLinesDirty(ScaledTickCounter now);
void OnPeepAircraftBased(const Vehicle *v);
std::vector<std::pair<const Vehicle *, StationID>> CountBasedAircraft();

/* peep_driver.cpp: drivers of company vehicles (DESIGN.md Drivers and company vans). */
/** Whether drivers can be based at company site @p tile: a depot or an airport's staff tile, not an HQ. */
bool IsPeepDriverBase(TileIndex tile);
/** Recount each base's drivers' roster from its vehicles and hire those short. Returns a digest of the drivers' state. */
uint64_t UpdateDriverRosters(bool midnight);
uint64_t DriversDigest();
void AssignDriver(uint32_t index, TileIndex tile);
void LoseDriverJob(uint32_t index);
void CloseDriverBase(TileIndex tile);
void OnPeepCrewVehicleDeleted(const Vehicle *v);
/** Keep driver @p index on its duty, aboard or waiting for its vehicle, and schedule its next look. Returns false when it goes home. */
bool DriverStaysOn(uint32_t index);
/** Whether the driver @p index is away on a stay, or has a trip planned that takes the day. */
bool DriverAway(uint32_t index);
/** How late a driver comes in, or how long past its duty it drives on, for the drivers line to count it. */
static constexpr uint64_t DRIVER_LATE_TICKS = 3 * PEEP_TICKS_PER_HOUR;
/** Whether driver @p index can go away until @p until: on the roster days it works, its leaving adds no duty of a driver away, its own and any it covers among them, that no standby of its base can take. */
bool DriverMayGoAway(uint32_t index, ScaledTickCounter until);
/** Give each duty of a driver away, starting within a day, to a standby at home, at its hours and place, for every base. Runs hourly and returns a digest of the covers. */
uint64_t CoverAwayDrivers();
/** Driver @p index, back home, takes back the duty its seat gave up while away when no standby covers it, setting the seat's place, and drops one the rota no longer gives it. */
void DriverTakesBack(uint32_t index);
/** Whether a driver whose next duty is @p duty, a standby duty, holds a cover in @p seat on its roster day, so the standby duty is off. */
bool DriverCoveredToday(const PeepSeat &seat, const PeepDutyTime &duty);
/** The latest tick a trip booked or under way keeps peep @p index away, 0 when it has none. */
ScaledTickCounter PeepAwayUntil(uint32_t index);
/** Whether driver @p index's duty on @p vehicle has nothing to crew: the vehicle was sold, stopped or moved to another base since the roster gave it. */
bool DriverVehicleGone(uint32_t index, VehicleID vehicle);
/** Where the driver of @p seat meets its vehicle now: the depot it stands in, else its relief stop while crewed, else @p roster_place, where its duty starts. */
TileIndex DriverDutyPlace(const PeepSeat &seat, TileIndex roster_place);
/** How much earlier than #ROSTER_PLAN_TICKS roster worker @p index plans for @p duty: a driver's relief lead and the extra lead of its van round out. */
ScaledTickCounter DriverPlanExtra(uint32_t index, const PeepDutyTime &duty);
/** Whether @p peep, out, gets home too late for @p duty: out in the small hours with the duty before the morning's home time, an hour past its home time for it, or aboard a ride home that ends too late. */
bool PeepHomeTooLate(const Peep &peep, const PeepDutyTime &duty);
/**
 * Ticks until @p peep, aboard a vehicle on its ride home, gets home: the whole ride and the walk from its stop, or none while it waits at a stop or rides
 * elsewhere. The ledger lists a trip's riders oldest first and the newest wait, so the oldest ones are aboard.
 */
std::optional<uint64_t> PeepAboardHomeTicks(const Peep &peep);
/** Whether driver @p index lives past reach of its base, where the vans to its duties start, or is cut off for a test. */
bool DriverCannotReach(uint32_t index);
/** Let driver @p index go for want of reach, and recount so a reachable one is hired. */
void LetUnreachableDriverGo(uint32_t index);
/** How much earlier than its duty the driver of @p seat sets off, to meet its vehicle at the relief stop visit nearest the duty's start. */
uint64_t DriverReliefLead(const PeepSeat &seat);
void AfterLoadDrivers();
/** Send driver @p index, whom no van took on its trip to a duty or, when @p home, back from one, its own way: at once when due to leave, else at its own wake. */
void OnDriverVanRefused(uint32_t index, bool home);
std::optional<bool> PeepHangarServices(const Vehicle *v);
/** One stop a vehicle left, as the test console reads it. */
struct PeepStationDwell {
	VehicleID vehicle;
	uint32_t ticks;  ///< From arrival to leaving.
	uint32_t share;  ///< The station's staff share as it left, in 65536ths.
	uint8_t load_amount;  ///< Its front engine's load amount as it left.
};
/** Start logging the stops vehicles leave at @p id in place of the station watched before. False when it is watched already. */
bool WatchPeepStationDwells(StationID id);
/** The stops vehicles left at the watched station since it was first watched. */
std::span<const PeepStationDwell> PeepStationDwells();
/** The facilities of @p st that employ staff, counted from its tiles now, in a #PeepStation with no jobs set. */
PeepStation CountStationFacilities(const Station *st);
/** The fixed posts of @p counted's facilities: 1 per platform track, 1 per road stop tile past the first, 2 per dock, an airport's tower and fire crew or a heliport's posts, and 4 per stand. */
uint FacilityPosts(const PeepStation &counted);
/** The headcount on top of @p counted's posts for the passengers and tonnes @p traffic shows handled on the last whole peep day, each part rounded up. */
uint TrafficHeads(const PeepStation &counted, const PeepStationTraffic &traffic);
std::optional<size_t> PeepPowerInput(const Industry *industry);
TileIndex IndustryMiddleTile(const Industry *industry);
TileIndex IndustryWorkTile(const Industry *industry);
std::span<const IndustryType> PeepPowerTypes();
void TakePeepStock(Industry *industry, size_t input, uint amount);
/** Production, its carry and linked rates count in these parts of a unit. */
static constexpr uint OUTPUT_PART_BITS = 16;
uint64_t PeepDailyProduction(const Industry *industry, size_t slot);
uint64_t PeepCanMakeDay(const Industry *industry, const PeepCrew &crew, size_t slot);

/** What the key pass of the linked survey reads of one product (DESIGN.md One demand rule, Key pass). Amounts count #OUTPUT_PART_BITS parts a peep day. */
struct PeepProductFigures {
	bool from_stock = false;              ///< Worked from its inputs' stock, so its key follows the supply reaching them.
	std::optional<uint64_t> capacity = 0; ///< The most it makes at its size limit, or a raw producer at its full crew. None for a plant with no limit.
	uint64_t key = 0;                     ///< A raw producer's key: what its crew makes with its supplies in stock.
	bool byproduct = false;               ///< Left over as the main products are made, so it is never held back (#IsPeepByproduct).
};
/** Whether @p cargo is left over as a plant makes its main products, so its buyers never set the plant's orders or pace (docs/design/slop.md). */
bool IsPeepByproduct(CargoType cargo);
PeepProductFigures PeepProductKeyFigures(const Industry *industry, const PeepCrew &crew, size_t slot);
/** Units of input @p input @p industry works a peep day at its size limit, the limit shared evenly over its inputs, in #OUTPUT_PART_BITS parts. None with no limit. */
std::optional<uint64_t> PeepInputCapacity(const Industry *industry, size_t input);
std::optional<size_t> PeepMainInput(const Industry *industry);

/** What one input's stock plan orders and keeps, for the peeps_demand test command (DESIGN.md One demand rule, Stock plan). */
struct PeepStockPlanView {
	uint64_t flow = 0;   ///< A peep day, in #PEEP_PACE_ONE parts.
	uint64_t target = 0; ///< Units.
	uint room = 0;       ///< Units.
	uint64_t need = 0;   ///< A peep day, in #PEEP_PACE_ONE parts.
	uint days = 0;       ///< Stock days.
};
std::optional<PeepStockPlanView> PeepIndustryStockPlan(const Industry *industry, size_t input);
/** Open or close each intake of @p industry by its stock plan's room, as the crew's day pass and each rate pass do. */
void MovePeepIntakes(Industry *industry);

/* peep_receiving.cpp: the receiving hours class of each industry type. */
/** The class @p type receives by: one a test forced, else round the clock at a platform, else its badge's. */
PeepIndustryHours PeepReceivingClass(IndustryType type);
/** Force @p type's receiving class for a test, or with none go back to its badge's. Not saved, so a network test sets it on every side. */
void ForcePeepReceivingClass(IndustryType type, std::optional<PeepIndustryHours> hours);
void ClearPeepReceivingClasses();

/* peep_test_console.cpp: runs the peeps_at scripts due this tick, and drops them all when a game ends. */
void RunPeepClockScripts();
void ClearPeepClockScripts();

/* peep_airport_console.cpp: runs the 'peeps_airport when' lines whose plane phase came up, and drops them all when a game ends. */
void RunPeepAirportWatches();
void ClearPeepAirportWatches();

/* peep_mood.cpp: town moods, ratings, strandings and People news. */
TownID FiguresTown(uint32_t index);
void NoteTownTrip(uint32_t index, bool boarded);
TownID PlaceTown(TileIndex tile);
PeepRideKind RideKind(uint32_t index);
void NoteRideMet(uint32_t index);
void NoteRideMissed(uint32_t index, PeepRideKind kind, PeepMiss miss, TownID subject, const PeepMissWhere &where, uint legs = 1);
void NoteShopping(uint32_t index, PeepFoods missing, TileIndex grocery, TownID store_town, const PeepCompanyFood &found);
void NoteErrandEnd(uint32_t index, PeepRideKind kind, PeepMiss miss, TownID subject, const PeepMissWhere &where);
void NoteLunch(uint32_t index, uint unserved, TownID subject, TileIndex place);
void MoveMissesOffStop(const Station *st);
void NoteMedicineFound(uint32_t index, const PeepCompanyFood &found);
void ChargeStrandedDay(uint32_t index);
void RewardRescue(uint32_t index, Owner carrier);
void EndStranding(uint32_t index);
void FadeStrandingDebts();
int32_t DisplacedRating(const Town *town, uint people);
int32_t ChangeDisplacedDebt(Town *town, CompanyID company, int32_t change, bool fade);
void TurnDisplacedDebtToStranding(TownID town, CompanyID company, int32_t debt);
uint64_t FadeTownMoods();
void SendStrandedNews();
/** Count a worker who quit the job at @p workplace since no ride got it there towards its news. */
void NoteQuitNews(TileIndex workplace);
void SendQuitNews();
void ReadTownNews();
void SendShopsNews(const Town *town);
std::string PeepShopsNewsState(const Town *town);
void SendClinicNews(const Town *town);
std::string PeepClinicNewsState(const Town *town);
void SendPowerNews(const Town *town, bool lost_home);
void SendMovingNews(const Town *town, const Town *to);
std::string PeepPowerNewsState(const Town *town);
void ClearPeepNews();
void ForgetStrandedNewsStation(StationID station);
void ForgetPeopleNewsTown(TownID town);

/* peep_plan.cpp: the commute pass, and what the planner reads and installs. */
void CountSights(TileIndex tile, bool add);
void SpreadWord(TownID home, TownID place);
void BuildGroupTowns();
bool HasPeepLink(const Station *st);
bool ReachesPeepTown(const Station *st, TownID town);
bool ReachesOtherTown(const Station *st, TownID home);
void StepCommutePass();
void LabelReachGroups();
void HireNearNewLinks(std::span<const StationID> linked);
void HireForNewIndustries();
void HireForCompanySites();
void FadeTourMemory();
void NoteShopDemand(TileIndex home, TileIndex grocery, TownID home_town);
void FadeShopDemand();

/* peep_home.cpp: the needs loop's empty homes. */
void MarkHouseDirty(TileIndex north);
void ForgetEmptyHome(TileIndex tile);
void SetFoundingSizes();
uint64_t UpdateTownHomes(ScaledTickCounter now);

/* peep_displaced.cpp: residents a company cleared out, their container homes and the rating debt for them. */
bool IsContainerHome(TileIndex tile);
void DisplaceResidents(TileIndex tile, PeepBuilding &building);
bool PeepTownClearsHomes();
void MoveResidentsAway(TileIndex tile, PeepBuilding &building, TownID to);
void ForgetRemovedContainer(TileIndex tile);
void RehouseFromContainers(Town *town, TileIndex home, PeepBuilding &building);
void AgeContainers();
uint64_t ShedTownContainers(Town *town, uint64_t budget);
bool TakeDownOldestContainer(Town *town);
void ForgetContainerDebts(std::optional<TownID> town, CompanyID company);
void HandOverContainerDebts(TownID town, CompanyID from, CompanyID to);
void AfterLoadContainers();
void LinkIntoHome(uint32_t index, TileIndex old_home, TileIndex tile, PeepBuilding &building);

/* peep_moving.cpp: where a town's shed residents move, by door-to-door time (DESIGN.md Moving house). */
TownID PickMoveTown(const Town *left, std::span<const uint32_t> residents);
void ForgetMoveSearches();
std::string PeepMoveSearchText(const Town *left);
void NoteSentHome(TileIndex north);
TownID TakeSentHome(TileIndex north);
std::vector<uint32_t> ListSleeperMovers(const Town *city, const Town *sleeper);
std::string PeepSleeperSearchText(const Town *city);
void SetPeepMoveReachMinutes(uint minutes);
void ClearPeepMoving();

/* peep_corridor.cpp: corridor orders, the houses a company paid their town to rehouse and clear. */
std::optional<uint> PeepCorridorPlaces(TileIndex north);
bool IsPeepCorridorGrey(TileIndex north);
bool PeepTownOwesCorridor(TownID town);
uint PeepTownCorridorResidents(TownID town);
void RehouseFromCorridor(Town *town, TileIndex home, PeepBuilding &building);
void AgeCorridors();
/** The test console's clear: the town clears the grey corridor house at @p north now, as at the end of its grey days. Returns whether it was grey. */
bool ClearGreyCorridorHouse(TileIndex north);
void OnCorridorHouseRemoved(TileIndex north);
void ForgetCorridorCompany(CompanyID company, CompanyID successor);
void AfterLoadCorridors();

/* peep_food.cpp: store shelves, the groceries' food and what shoppers buy, and the wares of the stores with no trip yet. */
uint32_t PeepFoodGramsPerHead(PeepFood food);
std::optional<PeepWare> PeepWareOf(CargoType cargo);
std::optional<PeepWare> PeepMealWareOf(CargoType cargo);
uint32_t PeepWareGramsPerHead(PeepWare ware);
void RegisterStore(const Industry *industry, TileIndex tile);
void UnregisterStore(const Industry *industry, TileIndex tile);
void KeepLoadedStores(const PeepStores &loaded, const PeepWareShelves &loaded_wares);
bool PeepTownHeldFood(TownID town);
bool PeepTownRanOut(TownID town, std::optional<PeepFood> food);
bool PeepTownHolds(TownID town, std::optional<PeepFood> food);
CargoTypes PeepShelfRefusals(const Industry *industry);
bool StockStoreShelf(const Industry *industry, CargoType cargo, uint amount, CompanyID company);
/** Sells @p amount units of @p cargo off the ware shelf of the store @p industry, as its shoppers would, for the test commands. */
void SellPeepWareShelf(const Industry *industry, CargoType cargo, uint amount);
std::optional<uint8_t> PeepShelfWant(const Industry *industry, CargoType cargo);
std::optional<uint64_t> PeepShelfNeed(const Industry *industry, CargoType cargo);
std::optional<uint> PeepShelfRoom(const Industry *industry, CargoType cargo, bool own_use = false);
/** What a store's shelf holds: food off a grocery's shelves, which a village shop's bar meals eat, a ware, or a food of a restaurant's kitchen, which only tasting meals eat. */
enum class PeepShelfGoods : uint8_t { Food, Ware, Kitchen };
uint64_t PeepShelfWarehouse(const PeepShelfStock &shelf, IndustryType type, PeepShelfGoods goods, uint days);
uint PeepWareDays(PeepWare ware);
uint PeepFoodShelfDays();
/** Shelves that keep a cargo longer than it lasts there, for peeps_check (DESIGN.md One demand rule, Invariants). */
std::vector<std::string> PeepShelfDayBreaks();
/** Stock plans that break their invariants, for peeps_check (DESIGN.md One demand rule, Invariants): room against flow, an asked plant's idle input, spoil ages. */
std::vector<std::string> PeepStockPlanBreaks();
/** What breaks the linked survey's rules in the state now (DESIGN.md One demand rule, Invariants), and in @p rounds how many rounds its key pass ran. */
std::vector<std::string> PeepLinkedBreaks(uint &rounds);
PeepShelfGoods PeepWareShelfGoods(const Industry *industry, PeepWare ware);
uint32_t PeepWareShoppers(const Town *town);
PeepFoods BuyFood(TileIndex grocery, PeepCompanyFood &found);
PeepWares BuyWares(TileIndex store, PeepWares wanted, PeepCompanyFood &found);
void FindWareStores(TileIndex from, PeepWares wanted, size_t limit, std::vector<std::pair<uint, TileIndex>> &found, TownID town = TownID::Invalid());
TileIndex NearestWareStore(TileIndex from, PeepWares wanted);
PeepWares ServeMeal(TileIndex place, PeepWares &served, uint64_t &taken_all);
void PickPeepEateryMenu(Industry *industry);
PeepWares PeepLocalMealFoods(const Town *town);
/** Whether the meal @p ware at the eatery @p industry is a kitchen food, which feeds no meal. */
bool IsPeepKitchenWare(const Industry *industry, PeepWare ware);
/** Whether the meal @p ware shelf at the eatery whose work tile is @p tile holds a kitchen food. */
bool IsPeepKitchenShelf(TileIndex tile, PeepWare ware);
uint64_t CheckPeepRestaurantDraws();
uint64_t ServePeepTastingMeal(TownID town, TileIndex from);
void FindMealPlaces(TileIndex from, size_t limit, std::vector<std::pair<uint, TileIndex>> &found, TownID town = TownID::Invalid());
TileIndex NearestMealPlace(TileIndex from);
bool PeepTownRanOutOfMedicine(TownID town);
bool PeepTownHoldsMedicine(TownID town);
bool PeepStoreIsOut(TileIndex tile, PeepMiss miss);
uint PeepShelfShare(TownID town, std::optional<CompanyID> company);
void HandOverPeepShelves(CompanyID company, CompanyID successor);
TileIndex FindGroceries(TileIndex home, std::vector<std::pair<uint, TileIndex>> &found);
/** A grocery a walk with no stop reaches from a home, and the walk's half tiles. */
struct GroceryWalk {
	TileIndex tile = INVALID_TILE;
	uint halves = UINT_MAX;
};
void FindWalkGroceries(TileIndex home, WalkPairSite site, GroceryWalk *any, GroceryWalk *food, bool any_first = false);
void FindWalkEateries(TileIndex work, uint tiles, GroceryWalk &any, GroceryWalk &stocked);
uint32_t FindFarShoppers(TownID town, std::vector<std::pair<TileIndex, uint>> *distant);
void SetPeepShelfUse(const Town *town);
void SetEveryPeepShelfUse();
void OpenPeepStore(const Industry *industry);
void ForgetPeepGroceryParts(TownID town);
void FitPeepGroceryUse();
uint64_t StepTownStores(const Town *town);
bool SpoilPeepShelf(const Industry *industry, PeepFood food);
bool SpoilPeepMedicine(TileIndex tile);
bool SpoilPeepMealShelf(TileIndex tile, PeepWare ware);
uint ClosePeepShelves(const Industry *industry);
/** What a town's builders' yards hold of each material, from wood on, in #PEEP_FOOD_DAY parts of a person's share. */
using PeepMaterialStock = std::array<uint64_t, PEEP_MATERIALS>;
bool PeepTownHasYard(TownID town);
PeepMaterialStock PeepTownMaterials(TownID town);
bool PeepTownShowsMaterial(TownID town, PeepWare material);
bool TakePeepMaterials(TownID town, uint64_t need);
void OpenWantedYardIntakes(TownID town, std::vector<TileIndex> *moved);

/* peep_site.cpp: the homes a town starts past its founding size, which its builders' yards' materials finish at once. */
uint HousePartCount(HouseID north);
void FinishPaidSites(Town *town, std::vector<TileIndex> *moved = nullptr);
uint64_t PeepMaterialUse(const Town *town);
void StepPeepSitePace(TownID town);
uint64_t PeepMaterialFloor(const Town *town);
PeepWares PeepSiteShortOf(TownID town);
void ForgetPeepTownSites(TownID town);
void FitPeepSites();
uint64_t PeepSitesDigest(TownID town);

/* peep_power.cpp: the power stations' coal, burned once a peep day by the towns past their founding sizes in reach. */
uint64_t UpdatePeepPower();
uint64_t PeepPowerWanted(const Industry *industry);
/** Peep days of @p cargo every taker keeps in stock: 3 of fresh food and livestock, 7 of what a factory makes, 14 of bulk. A platform keeps #PLATFORM_STORE_DAYS of all. */
uint PeepStockDays(CargoType cargo);
bool PeepTownShedsForPower(const Town *town);
void ForgetPeepPowerStation(IndustryID industry);
void ForgetPeepPowerTown(TownID town);
void FitPeepPower();
std::vector<std::pair<uint, IndustryID>> PeepTownPowerStations(TileIndex tile);
std::vector<std::pair<uint, IndustryID>> PeepGridPowerStations(TileIndex tile);
void ForgetPeepPowerCredits(IndustryID industry);
void ForgetPeepCompanyPowerCredits(CompanyID company);
bool SetPeepPowerCredit(IndustryID industry, CompanyID company, uint64_t wh);

/* peep_fuel.cpp: a vehicle's burn, prices and this year's fuel, for the peeps_fuel test command. */
std::string PeepFuelTestLine(const Vehicle *front);
void ForgetPeepDepotTank(DepotID depot);
void ForgetPeepFarmTank(StationID station);
uint64_t RollPeepFuelTanks();
void ShiftPeepFuelTankDates(EconTime::DateDelta interval);
std::optional<std::string> PeepFuelTankTestLine(TileIndex tile);
uint64_t PeepFuelTankNeed(TileIndex tile);
/** What a tank or power credit with a @p flow a peep day aims to hold: @p days of it, at most its @p size (DESIGN.md Where a need goes, Tanks). */
uint64_t PeepRefillTarget(uint64_t flow, uint64_t size, uint days);
/** A tank's or power credit's need a peep day, holding @p held: its @p flow plus the refill toward its #PeepRefillTarget over @p days. */
uint64_t PeepRefillNeed(uint64_t flow, uint64_t held, uint64_t size, uint days);
/**
 * What each of the power credits a charge's grid reaches records as drawn of the @p asked watt hours: an even share for each one a company stop can fill
 * (@p fillable), else for each one, the remainder to the nearest (DESIGN.md Where a need goes, Credits).
 */
std::vector<uint64_t> SpreadPowerDraw(uint64_t asked, const std::vector<bool> &fillable);
/** Whether a stop of @p company can fill its power credit at @p industry. */
bool IsPeepPowerCreditFillable(IndustryID industry, CompanyID company);
/** A tank's use or a credit's draw after a peep day in which it gave @p day. */
uint64_t PeepFlowAfterDay(uint64_t flow, uint64_t day);
/** #PeepFuelTankNeed in #OUTPUT_PART_BITS parts of a unit of the fuel cargo, as the linked survey counts. */
uint64_t PeepFuelTankNeedParts(TileIndex tile);
/** The cargo that fills every fuel tank. */
CargoType PeepFuelTankCargo();
std::vector<TileIndex> PeepFuelTankTiles();
std::vector<TileIndex> PeepStationTankTiles(const Station *st);
/** The power stations whose credits for @p st's owner its @p coal fills, with their coal input (DESIGN.md Where a need goes, Survey listing). */
std::vector<std::pair<IndustryID, size_t>> PeepStationCreditTakers(const Station *st, CargoType coal);
/** A power credit's need a peep day, in #OUTPUT_PART_BITS parts of a unit of @p coal, as the linked survey counts. */
uint64_t PeepPowerCreditNeedParts(IndustryID industry, CompanyID company, CargoType coal);
/**
 * Whether a store holding @p held_a against the line @p line_a it fills to is lower against it than one holding @p held_b against @p line_b, compared
 * in thousandths so the products fit. A line under a thousandth sorts last, since a line of 0 would tie with every store and break the sort.
 */
inline bool PeepLowerAgainstLine(uint64_t held_a, uint64_t line_a, uint64_t held_b, uint64_t line_b)
{
	const uint64_t line_a_k = line_a / 1000;
	const uint64_t line_b_k = line_b / 1000;
	if ((line_a_k == 0) != (line_b_k == 0)) return line_b_k == 0;
	if (line_a_k == 0) return false;
	return (held_a / 1000) * line_b_k < (held_b / 1000) * line_a_k;
}
/** The coal pools of this tick's linked pass, in #OUTPUT_PART_BITS parts of a unit a peep day. Surveys again when the kept pools are from an earlier tick (DESIGN.md Where a need goes, Coal pools). */
const PeepCoalPools &PeepCurrentCoalPools();
bool SetPeepFuelTankLevel(TileIndex tile, uint64_t litres);
void SetPeepOwnFuel(Vehicle *front, uint64_t litres);
std::optional<bool> PeepEngineBurnsPower(EngineID engine);

/* peep_trip.cpp: an owner's moves round its car, which peep_car.cpp decides. */
void PutCarPeepDown(uint32_t index, TileIndex kerb);
void DrivePeepOn(uint32_t index, TileIndex from);
void StayHomeFromCar(uint32_t index);
void LiftPeepHome(uint32_t index, TileIndex from);

/* peep_trip.cpp: a driver's moves on a van round, which peep_van.cpp decides. */
std::optional<uint> VanWalkTicks(TileIndex from, TileIndex to);
void BoardVanPeep(uint32_t index, TileIndex to, bool scheduled);
void WaitForVan(uint32_t index, TileIndex tile, std::optional<ScaledTickCounter> wake);
bool WalkToVan(uint32_t index, TileIndex stop, bool scheduled);
void PutVanPeepDown(uint32_t index, TileIndex tile, std::optional<ScaledTickCounter> wake, VehicleID van);
bool SendVanPeepOn(uint32_t index, TileIndex from, TileIndex to, bool scheduled);
/** Turn @p index, walking from home to its van stop, back home as far as it walked out. It is booked on no van any more. */
void TurnVanWalkerBack(uint32_t index);
/** Replan the next drivers of the vehicles whose replan waited for this tick's due peeps, once those moved. */
void ReplanDeferredDrivers();
void ReleaseVanPeep(uint32_t index);

/* peep_town.cpp: sprawl, satellites, hamlets and stores. */
uint TownSatelliteRoom(const Town *t);
bool IsTownSatelliteSite(const Town *t, TileIndex tile);
TileIndex TownDistrictCentre(const Town *t, const Station *st);
void PlantTownDistrict(Town *t, TileIndex centre);
std::vector<TileIndex> TownSatelliteRoadSites(const Town *t);
CompanyMask TownLikedLines(const Town *t);
std::vector<std::pair<const Station *, TileIndex>> SatelliteStationSites(const Town *t, CompanyMask lines);

/* Walks with no stop, peep_walkpair.cpp. */
uint PlaceAnchorReach(bool industries);

/**
 * Calls @p visit with each tile of @p blocks whose place can lie within a walk of @p tiles from the place whose box is @p box, until it returns true. A
 * place counts from its nearest tile, so the reach from @p box widens by a diagonal step and by PlaceAnchorReach: how far a place's tiles can lie from
 * the tile it is indexed by, taken over the industries other than stores when @p industries, else over houses and stores. @p visit makes the exact test.
 * A walk along a diagonal kerb gets a third further in x plus y than one along the grid.
 */
template <uint BITS, typename Visit>
void ForWalkBlockTiles(const PeepBlockTiles<BITS> &blocks, bool industries, const TileArea &box, uint tiles, Visit &&visit)
{
	const uint anchor = PlaceAnchorReach(industries);
	const uint range = tiles + 1 + anchor;
	const uint range_xy = tiles * 4 / 3 + 2 + anchor;
	const uint x1 = TileX(box.tile);
	const uint y1 = TileY(box.tile);
	const uint x2 = x1 + box.w - 1;
	const uint y2 = y1 + box.h - 1;
	const uint first_y = (y1 - std::min(y1, range)) >> BITS;
	const uint last_y = std::min(y2 + range, Map::MaxY()) >> BITS;
	for (uint block_y = first_y; block_y <= last_y; block_y++) {
		/* A row's gap to the box narrows the columns it can reach. */
		const uint row_y1 = block_y << BITS;
		const uint row_y2 = row_y1 + (1U << BITS) - 1;
		const uint row_gap = row_y2 < y1 ? y1 - row_y2 : (row_y1 > y2 ? row_y1 - y2 : 0);
		const uint reach_x = std::min(range, range_xy - row_gap);
		const uint first_x = (x1 - std::min(x1, reach_x)) >> BITS;
		const uint last_x = std::min(x2 + reach_x, Map::MaxX()) >> BITS;
		for (TileIndex tile : blocks.Blocks(block_y, first_x, last_x)) {
			const uint x = TileX(tile);
			const uint y = TileY(tile);
			const uint gap_x = x < x1 ? x1 - x : x > x2 ? x - x2 : 0;
			const uint gap_y = y < y1 ? y1 - y : y > y2 ? y - y2 : 0;
			if (gap_x <= range && gap_y <= range && gap_x + gap_y <= range_xy && visit(tile)) return;
		}
	}
}

#endif /* PEEPS_PEEP_INTERNAL_H */
