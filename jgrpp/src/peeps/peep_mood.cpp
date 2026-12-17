/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_mood.cpp What a town's peeps think of their rides: the moods and misses behind the rating target, the stranding debts companies owe, and the People news. */

#include "../stdafx.h"
#include "peep_internal.h"
#include "peep_line.h"
#include "../airport_modular.h"
#include "../cheat_type.h"
#include "../command_type.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../depot_base.h"
#include "../depot_map.h"
#include "../economy_func.h"
#include "../industry.h"
#include "../news_func.h"
#include "../object_base.h"
#include "../object_map.h"
#include "../station_base.h"
#include "../strings_func.h"
#include "../tile_map.h"
#include "../town.h"
#include "../town_map.h"
#include "../window_func.h"
#include "../zoning.h"
#include "../table/strings.h"

#include <algorithm>

#include "../safeguards.h"

/** One ride in the town moods, in 256ths so fading keeps precision. */
static constexpr uint32_t MOOD_PER_RIDE = 256;
/** The moods keep this many 1024ths of themselves each peep day, so they halve in about 2 peep days. */
static constexpr uint32_t MOOD_DAILY_KEEP = 724;
/** Mood counts below this are dropped. */
static constexpr uint32_t MOOD_FORGOTTEN = MOOD_PER_RIDE / 16;

/** How far a company's rating moves toward its target each month. */
static constexpr int RATING_MONTHLY_STEP = 40;
/** A stranded peep-day costs this many 256ths of a rating point divided by its home town's residents, so stranding a tenth of a town for a day costs 100 points. */
static constexpr int64_t STRANDING_RATING_TOWN = 1000 * 256;
/** Stranding costs a town smaller than this as much as one this size, so a stranded hamlet does not wipe out a rating. */
static constexpr uint32_t STRANDING_MIN_RESIDENTS = 200;
/** A debt never takes more than the drop from the starting rating to the bottom. */
static constexpr int32_t STRANDING_MAX_DEBT = (RATING_INITIAL - RATING_MINIMUM) * 256;
/** A displaced resident costs this many 256ths of a rating point divided by its town's residents while it waits, so displacing a tenth of a town costs 200 points. */
static constexpr int64_t DISPLACED_RATING_TOWN = 2000 * 256;
/** Stranding debts keep this many 1024ths of themselves each peep day, so they halve in about 2 peep days. */
static constexpr int64_t STRANDING_DAILY_KEEP = 724;
/** A stranded peep-day costs the fare of a ride this long. */
static constexpr uint STRANDING_FARE_TILES = 20;
/** The town whose figures count the rides of @p index: where it stays over while it is a guest, else its home town. */
TownID FiguresTown(uint32_t index)
{
	if (GuestBed(index) != INVALID_TILE) return _peep_world.stays.find(index)->second.town;
	return PeepHomeTown(_peep_world.peeps[index]);
}

/** Count a trip that wanted a ride in the town's passenger figures, the way vanilla counts the passengers houses make. */
void NoteTownTrip(uint32_t index, bool boarded)
{
	Town *town = Town::GetIfValid(FiguresTown(index));
	if (town == nullptr) return;
	auto &supplied = town->GetOrCreateCargoSupplied(PeepCargo());
	supplied.history[THIS_MONTH].production++;
	if (boarded) supplied.history[THIS_MONTH].transported++;
}

/** The town @p tile belongs to: a house's own town, an industry's, depot's, HQ's or station workplace's as #PeepJobsByTown counts it, else the nearest. */
TownID PlaceTown(TileIndex tile)
{
	if (tile == INVALID_TILE) return TownID::Invalid();
	if (IsTileType(tile, TileType::House)) return GetTownIndex(tile);
	if (IsTileType(tile, TileType::Industry)) return Industry::GetByTile(tile)->town->index;
	const Town *built_for = nullptr;
	if (IsObjectTypeTile(tile, OBJECT_HQ)) built_for = Object::GetByTile(tile)->town;
	if (IsDepotTile(tile) && !IsHangarTile(tile)) built_for = Depot::GetByTile(tile)->town;
	if (IsTileType(tile, TileType::Station)) {
		const auto counted = _peep_world.stations.find(GetStationIndex(tile));
		if (counted != _peep_world.stations.end() && counted->second.tile == tile) built_for = Station::GetByTile(tile)->town;
	}
	if (built_for != nullptr) return built_for->index;
	const Town *town = CalcClosestTownFromTile(tile);
	return town != nullptr ? town->index : TownID::Invalid();
}

/** What the ride @p index is on, or sets off on, is for. A guest's rides out from its bed and back are outings. */
PeepRideKind RideKind(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	if (peep.purpose == PeepPurpose::School) return PeepRideKind::School;
	/* A worker's lunch walk and a parent's walk to work by the school count as a commute. */
	if (peep.purpose == PeepPurpose::Work || peep.purpose == PeepPurpose::Lunch || peep.purpose == PeepPurpose::Escort) return PeepRideKind::Work;
	if (peep.purpose == PeepPurpose::Shop) return PeepRideKind::Shop;
	if (peep.purpose == PeepPurpose::Goods) return PeepRideKind::Goods;
	if (peep.purpose == PeepPurpose::Clinic) return PeepRideKind::Clinic;
	if (peep.purpose == PeepPurpose::Meal || peep.purpose == PeepPurpose::Bar) return PeepRideKind::Meal;
	if (peep.purpose == PeepPurpose::Tour && GuestBed(index) != INVALID_TILE) return PeepRideKind::Outing;
	if (peep.family_visit) return PeepRideKind::Family;
	return peep.purpose == PeepPurpose::Leisure ? PeepRideKind::Outing : PeepRideKind::Trip;
}

/** Add @p parts to the counter @p amount, stopping at its top rather than wrapping. */
static void AddCapped(uint32_t &amount, uint64_t parts)
{
	amount = ClampTo<uint32_t>(static_cast<uint64_t>(amount) + parts);
}

static void AddMood(uint32_t &amount, uint legs)
{
	AddCapped(amount, legs * MOOD_PER_RIDE);
}

/** The legs of goods trips and meals or of clinic visits for @p kind, where the companies' rides half sets their delivered legs, or nullptr for any other kind. */
static uint32_t *ErrandRides(TownMood &mood, PeepRideKind kind)
{
	if (kind == PeepRideKind::Goods || kind == PeepRideKind::Meal) return &mood.goods_meal_rides;
	if (kind == PeepRideKind::Clinic) return &mood.clinic_rides;
	return nullptr;
}

/**
 * Count a leg the ride of @p index got it there on, in the mood of the town whose figures count its rides, and in the part of the company that carried it.
 * The town's Shops, Goods and Clinic shares count a trip once at its end instead, by what it found, so their legs count only in the companies' rides half,
 * a clinic leg by its visit's weight.
 */
void NoteRideMet(uint32_t index)
{
	const TownID town = FiguresTown(index);
	if (town == TownID::Invalid()) return;
	const PeepRideKind kind = PeepMoodKind(RideKind(index));
	const uint32_t weight = PeepTripWeight(kind);
	TownMood &mood = _peep_world.moods[town];
	if (kind == PeepRideKind::Shop) {
		AddMood(mood.shop_rides, 1);
	} else if (uint32_t *rides = ErrandRides(mood, kind); rides != nullptr) {
		AddCapped(*rides, weight);
	} else {
		AddMood(mood.wanted[to_underlying(kind)], 1);
		AddMood(mood.met[to_underlying(kind)], 1);
	}
	const Owner carrier = _peep_world.peeps[index].last_carrier;
	if (Company::IsValidID(carrier)) AddCapped(_peep_world.company_moods[{town, carrier}].rides[to_underlying(kind)], weight);
}

/** Waits older than this are dropped from a stop's queue, as peeps that left it by a way the queue missed. */
static constexpr ScaledTickCounter WAIT_KEPT_TICKS = 2 * PEEP_TICKS_PER_DAY;

static const PeepPickupScope *_peep_pickup_scope = nullptr;

PeepPickupScope::PeepPickupScope(StationID station, Owner owner, const Vehicle *front) : previous(_peep_pickup_scope), station(station), owner(owner), front(front)
{
	_peep_pickup_scope = this;
}

PeepPickupScope::~PeepPickupScope()
{
	_peep_pickup_scope = this->previous;
}

const PeepPickupScope *CurrentPeepPickupScope()
{
	return _peep_pickup_scope;
}

/** Queue @p count peeps that came to wait at @p station for @p trip now, @p measured and @p on_line as PeepWaitStamp has them. */
static void QueueStopWait(StationID station, PeepTrip trip, uint count, bool measured, bool on_line)
{
	if (count == 0) return;
	std::deque<PeepWaitStamp> &queue = _peep_world.stop_waits[{station, trip}];
	if (!queue.empty() && queue.back().since == _scaled_tick_counter && queue.back().measured == measured && queue.back().on_line == on_line) {
		AddCapped(queue.back().count, count);
		return;
	}
	queue.push_back({_scaled_tick_counter, count, measured, on_line});
}

/** Take @p count peeps from the front of the queue of @p trip at @p station, calling @p each with each stamp and how many it gave. */
template <typename Teach>
static void TakeStopWaits(StationID station, PeepTrip trip, uint count, Teach each)
{
	const auto it = _peep_world.stop_waits.find({station, trip});
	if (it == _peep_world.stop_waits.end()) return;
	std::deque<PeepWaitStamp> &queue = it->second;
	while (count > 0 && !queue.empty()) {
		PeepWaitStamp &front = queue.front();
		const uint taken = std::min<uint>(count, front.count);
		each(front, taken);
		front.count -= taken;
		count -= taken;
		if (front.count == 0) queue.pop_front();
	}
	if (queue.empty()) _peep_world.stop_waits.erase(it);
}

/** Peeps boarded or were set down for a further vehicle at @p station, to wait there for @p trip. */
void OnPeepCargoWaiting(StationID station, PeepTrip trip, uint count)
{
	QueueStopWait(station, trip, count, false, false);
}

/** Vehicle @p front gave back peeps it reserved at @p station, which wait there again without counting their wait twice. */
void OnPeepCargoReturned(StationID station, PeepTrip trip, uint count, const Vehicle *front)
{
	QueueStopWait(station, trip, count, true, OnLineRidersReturned(front, count));
}

/** Peeps left the stop @p station without a ride, as strays or as cargo that gave up. */
void OnPeepCargoLeftStop(StationID station, PeepTrip trip, uint count)
{
	TakeStopWaits(station, trip, count, [](const PeepWaitStamp &, uint) {});
}

/** How a pickup after @p minutes of waiting counts, in 256ths: full inside @p patience, then down in a straight line to half at 4 times it. */
static uint32_t WaitWeight(uint minutes, uint patience)
{
	if (minutes <= patience) return MOOD_PER_RIDE;
	const uint over = minutes - patience;
	const uint span = 3 * patience;
	if (over >= span) return MOOD_PER_RIDE / 2;
	return MOOD_PER_RIDE - MOOD_PER_RIDE / 2 * over / span;
}

/**
 * A vehicle picked up @p count peeps of @p trip, of the town @p town whose figures count the ride, at the stop on @p tile.
 * Under a PeepPickupScope, each wait counts toward the vehicle's company, by the town's patience.
 */
void OnPeepCargoPickedUp(TileIndex tile, PeepTrip trip, TownID town, uint count)
{
	const PeepPickupScope *scope = _peep_pickup_scope;
	const StationID station = scope != nullptr ? scope->station : (IsTileType(tile, TileType::Station) ? GetStationIndex(tile) : StationID::Invalid());
	if (station == StationID::Invalid()) return;
	const Town *figures = Town::GetIfValid(town);
	if (scope == nullptr) {
		OnPeepCargoLeftStop(station, trip, count);
		return;
	}
	const bool counts = figures != nullptr && Company::IsValidID(scope->owner);
	const uint patience = counts ? PeepTownPatience(figures) : 0;
	CompanyMood unkept;
	CompanyMood &part = counts ? _peep_world.company_moods[{town, scope->owner}] : unkept;
	uint queued = 0;
	uint waited = 0;
	uint64_t waited_minutes = 0;
	TakeStopWaits(station, trip, count, [&](const PeepWaitStamp &stamp, uint taken) {
		queued += taken;
		const uint minutes = ClampTo<uint>((_scaled_tick_counter - stamp.since) / PEEP_TICKS_PER_MINUTE);
		if (!stamp.on_line) OnLineRidersBoarded(scope->front, taken, minutes);
		if (stamp.measured || !counts) return;
		const uint counted = std::min(minutes, PEEP_WAIT_COUNTED_MINUTES);
		AddCapped(part.boarded, static_cast<uint64_t>(MOOD_PER_RIDE) * taken);
		AddCapped(part.boarded_weight, static_cast<uint64_t>(WaitWeight(minutes, patience)) * taken);
		AddCapped(part.waited, static_cast<uint64_t>(counted) * taken);
		waited += taken;
		waited_minutes += static_cast<uint64_t>(counted) * taken;
	});
	if (queued < count) OnLineRidersBoarded(scope->front, count - queued, 0);
	if (counts) OnPeepCouncilBoarding(town, scope->owner, station, count, waited, waited_minutes);
}

/** Forget every queued wait at @p station, which is gone. */
void ForgetPeepStopWaits(StationID station)
{
	for (auto it = _peep_world.stop_waits.lower_bound({station, PeepTrip{StationID::Begin(), StationID::Begin()}}); it != _peep_world.stop_waits.end() && it->first.first == station;) {
		it = _peep_world.stop_waits.erase(it);
	}
}

/** Drop waits older than #WAIT_KEPT_TICKS, whose peeps left by a way the queues missed. */
static void TrimStopWaits()
{
	for (auto it = _peep_world.stop_waits.begin(); it != _peep_world.stop_waits.end();) {
		std::deque<PeepWaitStamp> &queue = it->second;
		while (!queue.empty() && _scaled_tick_counter - queue.front().since > WAIT_KEPT_TICKS) queue.pop_front();
		it = queue.empty() ? _peep_world.stop_waits.erase(it) : std::next(it);
	}
}

/** The typical wait in peep minutes at the stops of @p company for riders of @p town, over the span the rides half reads, or none when it picked up none lately. */
std::optional<uint> PeepTypicalWait(TownID town, CompanyID company)
{
	const auto it = _peep_world.company_moods.find({town, company});
	if (it == _peep_world.company_moods.end() || it->second.boarded < MOOD_FORGOTTEN) return std::nullopt;
	/* Each fades with its own rounding, so the ratio can drift past the most one pickup counts. */
	return static_cast<uint>(std::min<uint64_t>(static_cast<uint64_t>(it->second.waited) * MOOD_PER_RIDE / it->second.boarded, PEEP_WAIT_COUNTED_MINUTES));
}

/** How the waits of the company's pickups sat with the town's patience, in 256ths, full when it picked up none lately. */
static uint32_t WaitShare(const CompanyMood &part)
{
	if (part.boarded < MOOD_FORGOTTEN) return MOOD_PER_RIDE;
	return static_cast<uint32_t>(static_cast<uint64_t>(part.boarded_weight) * MOOD_PER_RIDE / part.boarded);
}

PeepMissPlace PeepMissPlace::Block(TileIndex tile)
{
	if (tile == INVALID_TILE) return {};
	static constexpr uint BLOCK_MASK = ~(BLOCK_TILES - 1);
	return {TileXY(TileX(tile) & BLOCK_MASK, TileY(tile) & BLOCK_MASK).base()};
}

PeepMissPlace PeepMissPlace::StopOr(const Station *stop, TileIndex tile)
{
	return stop != nullptr ? Stop(stop->index) : Block(tile);
}

/**
 * Where a miss at @p where for @p miss is kept. A want of a stop keeps only the end that wants one, the home for no home stop, else the end with no
 * stop: the other end told nothing, and keeping it multiplied the entries by the destinations of every home block.
 */
static PeepMissWhere KeptWhere(PeepMiss miss, const PeepMissWhere &where)
{
	if (miss == PeepMiss::NoHomeStop) return {where.from, {}};
	if (miss != PeepMiss::NoStation) return where;
	/* The start before the far end, as #FindRide names the end no stop covers. */
	return {where.from.IsBlock() ? where.from : where.to, {}};
}

/** The amount @p town's misses of @p kind for @p miss naming @p subject hold at @p where, made if new. */
static uint32_t &MissAmount(TownID town, PeepRideKind kind, PeepMiss miss, TownID subject, const PeepMissWhere &where)
{
	const PeepMissWhere kept = KeptWhere(miss, where);
	return _peep_world.misses[{town, kind, miss, subject, kept.from, kept.to}];
}

/**
 * Count legs of a ride @p index wanted that did not get it there, in the mood of the town whose figures count its rides.
 * @param index The peep.
 * @param kind What the ride was for.
 * @param miss Why it missed.
 * @param subject The town the reason names.
 * @param where Its two ends, or its one place.
 * @param legs 2 for a trip skipped at the start, which misses the ride back too.
 */
void NoteRideMissed(uint32_t index, PeepRideKind kind, PeepMiss miss, TownID subject, const PeepMissWhere &where, uint legs)
{
	const TownID town = FiguresTown(index);
	if (town == TownID::Invalid()) return;
	TownMood &mood = _peep_world.moods[town];
	if (uint32_t *rides = ErrandRides(mood, kind); rides != nullptr) {
		/* An errand still under way counts here as a trip that found what it had so far, and one on its way home was counted at its last store. */
		AddCapped(*rides, static_cast<uint64_t>(legs) * PeepTripWeight(kind));
		NoteErrandEnd(index, kind, miss, subject, where);
		return;
	}
	if (kind == PeepRideKind::Shop) {
		/* For the companies, a missed ride counts in the rides half by its legs, and no food in reach in the food half as a trip. */
		if (IsFoodMiss(miss)) {
			AddMood(mood.food_trips, 1);
		} else {
			AddMood(mood.shop_rides, legs);
		}
		/* The town's Shops share counts a shopping trip once, as a trip without food. One heading home already counted at the grocery. */
		if (_peep_world.peeps[index].target == PeepBase(index)) return;
		legs = 1;
	}
	AddMood(mood.wanted[to_underlying(PeepMoodKind(kind))], legs);
	AddMood(MissAmount(town, kind, miss, subject, where), legs);
}

/**
 * Count the shopping trip of @p index at @p grocery of @p store_town that was short of @p missing, a quarter of a trip per food, in the mood of its town,
 * and the food it found in the parts of the companies that delivered it, by @p found. A grocery with nothing left counts as one miss for want of food rather than four.
 */
void NoteShopping(uint32_t index, PeepFoods missing, TileIndex grocery, TownID store_town, const PeepCompanyFood &found)
{
	const PeepMissWhere where{PeepMissPlace::Block(grocery), {}};
	const TownID town = FiguresTown(index);
	if (town == TownID::Invalid()) return;
	static constexpr uint32_t QUARTER = MOOD_PER_RIDE / PEEP_FOODS;
	TownMood &mood = _peep_world.moods[town];
	const uint kind = to_underlying(PeepRideKind::Shop);
	AddMood(mood.wanted[kind], 1);
	AddMood(mood.food_trips, 1);
	for (const Company *c : Company::Iterate()) {
		const uint32_t part = found[c->index.base()] * QUARTER / 256;
		if (part == 0) continue;
		AddCapped(_peep_world.company_moods[{town, c->index}].food, part);
	}
	AddCapped(mood.met[kind], QUARTER * (PEEP_FOODS - missing.Count()));
	if (missing.All()) {
		AddMood(MissAmount(town, PeepRideKind::Shop, PeepMiss::NoFood, store_town, where), 1);
		return;
	}
	for (uint food = 0; food < PEEP_FOODS; food++) {
		if (!missing.Test(static_cast<PeepFood>(food))) continue;
		AddCapped(MissAmount(town, PeepRideKind::Shop, static_cast<PeepMiss>(to_underlying(PeepMiss::NoBread) + food), store_town, where), QUARTER);
	}
}

/** Count a meal in @p mood of @p town, a third met per food served and a third missed for @p miss, which names @p subject, at @p where, per food of the @p unserved. */
static void CountMeal(TownMood &mood, TownID town, uint unserved, PeepMiss miss, TownID subject, const PeepMissWhere &where)
{
	const uint kind = to_underlying(PeepRideKind::Meal);
	unserved = std::min(PEEP_MEAL_FOODS, unserved);
	AddMood(mood.wanted[kind], 1);
	AddCapped(mood.met[kind], MOOD_PER_RIDE * (PEEP_MEAL_FOODS - unserved) / PEEP_MEAL_FOODS);
	if (unserved > 0) AddCapped(MissAmount(town, PeepRideKind::Meal, miss, subject, where), MOOD_PER_RIDE * unserved / PEEP_MEAL_FOODS);
}

/** Count the lunch of @p index at @p place, short of @p unserved foods, a whole meal where none in walk had stock, in the Meals kind of its town. @p subject is the eatery's town. */
void NoteLunch(uint32_t index, uint unserved, TownID subject, TileIndex place)
{
	const TownID town = FiguresTown(index);
	if (town == TownID::Invalid()) return;
	CountMeal(_peep_world.moods[town], town, unserved, PeepMiss::NoMeal, subject, {PeepMissPlace::Block(place), {}});
}

/**
 * Count the goods trip, clinic visit or meal of @p index once, by the wares it set off for and the ones it still looks for (#PeepWorld::errands), which it
 * stops looking for. It counts a third per goods kind found or food served and a visit whole by its weight, and the rest as misses for @p miss, which names
 * @p subject, at @p where. A goods trip that found nothing for want of stock counts one miss rather than three. A visit that missed only for want of
 * medicine or a doctor counts in the companies' food half, as a shopping trip does. Does nothing once the errand was counted.
 */
void NoteErrandEnd(uint32_t index, PeepRideKind kind, PeepMiss miss, TownID subject, const PeepMissWhere &where)
{
	auto open = _peep_world.errands.find(index);
	if (open == _peep_world.errands.end()) return;
	const PeepWares missing = open->second;
	_peep_world.errands.erase(open);
	const TownID town = FiguresTown(index);
	if (town == TownID::Invalid()) return;
	TownMood &mood = _peep_world.moods[town];
	if (kind == PeepRideKind::Meal) {
		/* A diner looks for every meal food until its eatery serves it, then for those of its menu it was out of. */
		CountMeal(mood, town, missing.Count(), miss, subject, where);
		return;
	}
	const bool clinic = kind == PeepRideKind::Clinic;
	const uint wares = clinic ? 1 : PEEP_GOODS_WARES.Count();
	const uint64_t weight = PeepTripWeight(kind);
	AddCapped(mood.wanted[to_underlying(kind)], weight);
	AddCapped(mood.met[to_underlying(kind)], weight * (wares - missing.Count()) / wares);
	const bool for_stock = IsFoodMiss(miss);
	if (clinic && (for_stock || missing.None())) AddCapped(mood.food_trips, weight);
	if (missing.None()) return;
	/* Misses keep plain counts, a visit as one ride, so a cause row counts patients and rides alike, and the cause ranking weighs them. */
	if (!for_stock || clinic || missing == PEEP_GOODS_WARES) {
		AddCapped(MissAmount(town, kind, miss, subject, where), MOOD_PER_RIDE * missing.Count() / (for_stock ? missing.Count() : wares));
		return;
	}
	for (uint offset = 0; offset < wares; offset++) {
		if (!missing.Test(static_cast<PeepWare>(to_underlying(PeepWare::Clothes) + offset))) continue;
		const PeepMiss kind_miss = static_cast<PeepMiss>(to_underlying(PeepMiss::NoClothes) + offset);
		AddCapped(MissAmount(town, kind, kind_miss, subject, where), PeepMissPart(kind_miss));
	}
}

/** Count the medicine patient @p index found, by @p found in 256ths of it from each company's deliveries, in those companies' food parts by a visit's weight. */
void NoteMedicineFound(uint32_t index, const PeepCompanyFood &found)
{
	const TownID town = FiguresTown(index);
	if (town == TownID::Invalid()) return;
	for (const Company *c : Company::Iterate()) {
		const uint64_t part = static_cast<uint64_t>(found[c->index.base()]) * PEEP_CLINIC_WEIGHT / 256;
		if (part > 0) AddCapped(_peep_world.company_moods[{town, c->index}].food, part);
	}
}

/**
 * Share in permille of the rides of @p kinds that @p town's peeps wanted and got there on.
 * One more ride counts as met, so a town that wants hardly any reads near full and one miss in a village does not read as none met.
 */
uint PeepRideShare(TownID town, std::span<const PeepRideKind> kinds)
{
	auto it = _peep_world.moods.find(town);
	if (it == _peep_world.moods.end()) return 1000;
	uint64_t wanted = MOOD_PER_RIDE;
	uint64_t met = MOOD_PER_RIDE;
	for (const PeepRideKind kind : kinds) {
		wanted += it->second.wanted[to_underlying(kind)];
		met += it->second.met[to_underlying(kind)];
	}
	return static_cast<uint>(met * 1000 / wanted);
}

/**
 * Share in permille of the rides of @p kind that @p town's peeps wanted and got there on, for a row under the share of @p group.
 * The group share's one extra met ride is split evenly over its kinds, so the group share always lies between its kinds' shares.
 */
uint PeepKindShare(TownID town, PeepRideKind kind, std::span<const PeepRideKind> group)
{
	auto it = _peep_world.moods.find(town);
	if (it == _peep_world.moods.end()) return 1000;
	const uint64_t kinds = group.size();
	const uint64_t wanted = kinds * it->second.wanted[to_underlying(kind)] + MOOD_PER_RIDE;
	const uint64_t met = kinds * it->second.met[to_underlying(kind)] + MOOD_PER_RIDE;
	return static_cast<uint>(met * 1000 / wanted);
}

/** One cause of a town's misses, summed over the towns its reason names. */
struct MissCause {
	uint64_t amount = 0;                ///< What they weigh in the shares, a clinic visit by #PEEP_CLINIC_WEIGHT.
	uint64_t count = 0;                 ///< How many, a clinic visit as one ride.
	TownID subject = TownID::Invalid(); ///< The town the reason names for most of them.
	uint32_t subject_amount = 0;
	uint32_t towns = 0;                 ///< Towns where the reason missed at least one of what the row counts.
	PeepMissWhere worst;                ///< The ends with the most of them.
	uint64_t worst_count = 0;
};
/** Causes by reason, and for a route reason whether its rides stay inside the town. */
using MissCauses = btree::btree_map<std::pair<PeepMiss, bool>, MissCause>;

/**
 * @p town's misses of @p kinds by cause, for an empty home's land info and the shortage item. Each reason sums over the kinds and the towns it names, and is
 * named by the town with the most, so misses spread over many towns weigh as one cause. A route reason splits its rides inside the town from those to
 * other towns. Misses that name no town, such as a ride lost where no place is known, are left out, since no reader can act on them. A clinic visit
 * counts as one ride and weighs as #PEEP_CLINIC_WEIGHT, as it does in the shares. @p with_worst also keeps each cause's two ends with the most of it
 * (REDESIGN.md Where rides are missed). The next call reuses the table returned.
 */
static const MissCauses &TallyMissCauses(TownID town, std::span<const PeepRideKind> kinds, bool with_worst = false)
{
	struct Total {
		uint64_t amount = 0;
		uint64_t count = 0;
	};
	static btree::btree_map<std::pair<PeepMiss, TownID>, Total> totals;
	static btree::btree_map<std::tuple<PeepMiss, bool, PeepMissPlace, PeepMissPlace>, uint64_t> pairs;
	totals.clear();
	pairs.clear();
	const auto &misses = _peep_world.misses;
	for (auto it = misses.lower_bound(FirstMissKey(town)); it != misses.end() && std::get<0>(it->first) == town; ++it) {
		const auto &[home, kind, miss, subject, from, to] = it->first;
		if (std::ranges::find(kinds, PeepMoodKind(kind)) == kinds.end() || subject == TownID::Invalid()) continue;
		Total &total = totals[{miss, subject}];
		total.amount += static_cast<uint64_t>(it->second) * PeepTripWeight(kind) / MOOD_PER_RIDE;
		total.count += it->second;
		if (with_worst) pairs[{miss, IsAcrossMiss(miss) && subject == town, from, to}] += it->second;
	}
	static MissCauses causes;
	causes.clear();
	for (const auto &[reason, total] : totals) {
		const auto [miss, subject] = reason;
		const uint32_t amount = ClampTo<uint32_t>(total.amount);
		MissCause &cause = causes[{miss, IsAcrossMiss(miss) && subject == town}];
		cause.amount += amount;
		cause.count += total.count;
		/* A town counts once it holds one of what the row counts, a ride or a shopper short of one food or goods kind, so towns whose misses faded add none. */
		if (total.count >= PeepMissPart(miss)) cause.towns++;
		if (amount > cause.subject_amount) {
			cause.subject = subject;
			cause.subject_amount = amount;
		}
	}
	for (const auto &[key, count] : pairs) {
		const auto &[miss, across, from, to] = key;
		MissCause &cause = causes[{miss, across}];
		if (count <= cause.worst_count) continue;
		cause.worst = {from, to};
		cause.worst_count = count;
	}
	return causes;
}

/**
 * Why @p town's peeps missed rides of @p kinds, the cause an empty home's land info names (#TallyMissCauses). All food misses count as one cause, weighed by
 * their sum and named by the biggest food, since a shopper short of one food misses a quarter of a trip, and two foods out would otherwise lose to a
 * spread town's standing ride misses. Food wins a tie.
 */
std::optional<PeepMissTotal> PeepTopMiss(TownID town, std::span<const PeepRideKind> kinds)
{
	uint64_t foods = 0;
	std::optional<PeepMissTotal> top_ride;
	std::optional<PeepMissTotal> top_food;
	for (const auto &[reason, cause] : TallyMissCauses(town, kinds, true)) {
		const bool food = IsFoodMiss(reason.first);
		if (food) foods += cause.amount;
		std::optional<PeepMissTotal> &top = food ? top_food : top_ride;
		const uint32_t amount = ClampTo<uint32_t>(cause.amount);
		if (top.has_value() && amount <= top->amount) continue;
		top = PeepMissTotal{reason.first, cause.subject, amount, ClampTo<uint32_t>(cause.count), cause.towns > 0 ? cause.towns - 1 : 0, cause.worst, ClampTo<uint32_t>(cause.worst_count)};
	}
	const bool food_tops = foods > 0 && (!top_ride.has_value() || foods >= top_ride->amount);
	return food_tops ? top_food : top_ride;
}

/** Move the misses at stop @p st to the block of its sign, so a station that reuses its ID starts with none and the misses still show where they were. */
void MoveMissesOffStop(const Station *st)
{
	const PeepMissPlace stop = PeepMissPlace::Stop(st->index);
	const PeepMissPlace block = PeepMissPlace::Block(st->xy);
	std::vector<std::pair<PeepMissKey, uint32_t>> moved;
	for (auto it = _peep_world.misses.begin(); it != _peep_world.misses.end();) {
		const auto &[town, kind, miss, subject, from, to] = it->first;
		if (from != stop && to != stop) {
			++it;
			continue;
		}
		moved.emplace_back(PeepMissKey{town, kind, miss, subject, from == stop ? block : from, to == stop ? block : to}, it->second);
		it = _peep_world.misses.erase(it);
	}
	for (const auto &[key, amount] : moved) AddCapped(_peep_world.misses[key], amount);
}

/**
 * Share in permille of @p wanted rides that @p met covers, with one more ride wanted that @p extra_met covers in thousandths of a mood count.
 * Flooring @p extra_met before this division changes no rounding, since the divisor is whole.
 */
static uint MoodShare(uint64_t met, uint64_t wanted, uint64_t extra_met)
{
	return static_cast<uint>(std::min<uint64_t>(1000, (met * 1000 + extra_met) / (wanted + MOOD_PER_RIDE)));
}

/**
 * What @p company's rating with @p town reads (DESIGN.md Company ratings), or without a company the town's own figures, every company's part together.
 * Its part of the needed rides counts the work rides and the shopping and clinic legs it delivered against all the town's peeps needed, and its part of
 * the wished rides likewise with the goods legs, so another company's failures cost it nothing, since a ride the other botched would have missed anyway.
 * Each share counts one more ride, met at the company's rate over all the town's wanted rides, so a company that carried nothing reads none, and a town
 * that wanted no rides reads full. Its food is what shoppers found that it delivered and the medicine patients found, against all the town's shopping
 * trips and clinic visits but those that missed a ride. A town where nobody shops reads the share of its grocery shelves holding the company's food, which
 * stands in for the one more trip the share counts, so an unfed town gives no food half.
 */
PeepRatingShares PeepCompanyShares(TownID town, std::optional<CompanyID> company, bool weigh_waits)
{
	static const TownMood NO_MOOD{};
	const auto found = _peep_world.moods.find(town);
	const TownMood &mood = found != _peep_world.moods.end() ? found->second : NO_MOOD;
	std::array<uint64_t, PEEP_RIDE_KINDS> rides{};
	uint64_t food = 0;
	const auto &parts = _peep_world.company_moods;
	for (auto it = parts.lower_bound({town, CompanyID::Begin()}); it != parts.end() && it->first.first == town; ++it) {
		if (company.has_value() && it->first.second != *company) continue;
		/* A company's rides count less where its riders waited past the town's patience. */
		const uint64_t share = company.has_value() && weigh_waits ? WaitShare(it->second) : MOOD_PER_RIDE;
		for (uint kind = 0; kind < PEEP_RIDE_KINDS; kind++) rides[kind] += static_cast<uint64_t>(it->second.rides[kind]) * share / MOOD_PER_RIDE;
		food += it->second.food;
	}
	if (!company.has_value()) {
		/* The town's own counts also hold rides no company carried, and every kind but the legs of shopping, goods, meal and clinic trips counts there. */
		for (const PeepRideKind kind : PEEP_RIDE_WISHES) rides[to_underlying(kind)] = mood.met[to_underlying(kind)];
		rides[to_underlying(PeepRideKind::Work)] = mood.met[to_underlying(PeepRideKind::Work)];
		food = static_cast<uint64_t>(mood.met[to_underlying(PeepRideKind::Shop)]) + mood.met[to_underlying(PeepRideKind::Clinic)];
	}
	const uint work = to_underlying(PeepRideKind::Work);
	const uint64_t needs_met = rides[work] + rides[to_underlying(PeepRideKind::Shop)] + rides[to_underlying(PeepRideKind::Clinic)];
	const uint64_t needs_wanted = static_cast<uint64_t>(mood.wanted[work]) + mood.shop_rides + mood.clinic_rides;
	/* Every count under a sixteenth of a ride wants none, since the companies' parts fade down apart and reach 0 before the town's counts do. */
	bool none_wanted = mood.wanted[work] < MOOD_FORGOTTEN && mood.shop_rides < MOOD_FORGOTTEN && mood.clinic_rides < MOOD_FORGOTTEN && mood.goods_meal_rides < MOOD_FORGOTTEN;
	uint64_t wishes_met = rides[to_underlying(PeepRideKind::Goods)] + rides[to_underlying(PeepRideKind::Meal)];
	uint64_t wishes_wanted = mood.goods_meal_rides;
	for (const PeepRideKind kind : PEEP_RIDE_WISHES) {
		wishes_met += rides[to_underlying(kind)];
		wishes_wanted += mood.wanted[to_underlying(kind)];
		none_wanted = none_wanted && mood.wanted[to_underlying(kind)] < MOOD_FORGOTTEN;
	}
	const uint64_t all_wanted = needs_wanted + wishes_wanted;
	PeepRatingShares shares{};
	if (none_wanted) {
		shares.needs = 1000;
		shares.wishes = 1000;
	} else {
		const uint64_t all_met = std::min(needs_met + wishes_met, all_wanted);
		const uint64_t extra_met = all_met * MOOD_PER_RIDE * 1000 / all_wanted;
		shares.needs = MoodShare(needs_met, needs_wanted, extra_met);
		shares.wishes = MoodShare(wishes_met, wishes_wanted, extra_met);
	}
	shares.shelves = PeepShelfShare(town, company);
	shares.food = static_cast<uint>(std::min<uint64_t>(1000, (food * 1000 + static_cast<uint64_t>(shares.shelves) * MOOD_PER_RIDE) / (mood.food_trips + MOOD_PER_RIDE)));
	return shares;
}

/**
 * The two halves of a rating target from @p shares. The rides half is linear in the company's shares, 3 fifths of it for all the needed rides and
 * the rest for all the wished ones, so companies that split a town's rides split the half. The food half follows the food share straight.
 */
PeepRatingHalves PeepCompanyHalves(const PeepRatingShares &shares)
{
	static constexpr int NEEDS_PART = PEEP_RATING_HALF * 3 / 5;
	static constexpr int WISHES_PART = PEEP_RATING_HALF - NEEDS_PART;
	const int rides = (static_cast<int>(shares.needs) * NEEDS_PART + static_cast<int>(shares.wishes) * WISHES_PART) / 1000;
	return {rides, static_cast<int>(shares.food) * PEEP_RATING_HALF / 1000};
}

/**
 * The rating, before what stranding took, that the monthly step moves a company's rating with a town toward. With an active station near the town
 * it is the start plus its two halves. With only idle stations there it is Mediocre. Both are raised by a running sponsorship and lowered by what its
 * airports' noise over the town's homes takes. With no station, as in vanilla, a rating below Mediocre climbs to it and any other stays where it is, except that noise from afar lowers it
 * to the start less that noise.
 * @param town The town.
 * @param company The company.
 * @param companies The companies with stations near the town or airports heard over it (#GetTownStationCompanies).
 * @return The rating the company's rating heads for, before what stranding took.
 */
int PeepRatingAim(const Town *town, CompanyID company, const TownStationCompanies &companies)
{
	const int noise = companies.noise[company];
	/* With no station the rating has no aim but where it stands, so a lift there would ratchet it up and outlast the sponsorship. */
	const int lift = CouncilSponsorLift(town->index, company);
	if (companies.active.Test(company)) {
		const PeepRatingHalves halves = PeepCompanyHalves(PeepCompanyShares(town->index, company));
		return RATING_INITIAL + halves.rides + halves.food + lift - noise;
	}
	if (companies.present.Test(company)) return RATING_MEDIOCRE + lift - noise;
	const int kept = std::max(town->ratings[company] + PeepStrandingDebt(town->index, company), RATING_GROWTH_MAXIMUM);
	/* Noise from an airport that serves the town nothing caps a high rating and never lifts a low one. */
	if (noise == 0) return kept;
	return std::min(kept, RATING_INITIAL - noise);
}

/** Whole rating points @p company owes @p town for peeps it stranded and residents it displaced, negative for stranded peeps it brought home. */
int PeepStrandingDebt(TownID town, CompanyID company)
{
	auto stranding = _peep_world.stranding_debts.find({town, company});
	auto displaced = _peep_world.displaced_debts.find({town, company});
	/* Each debt took its own whole points from the rating. */
	const int stranding_points = stranding != _peep_world.stranding_debts.end() ? stranding->second >> 8 : 0;
	const int displaced_points = displaced != _peep_world.displaced_debts.end() ? displaced->second >> 8 : 0;
	return stranding_points + displaced_points;
}

using RatingDebts = btree::btree_map<std::pair<TownID, CompanyID>, int32_t>;

/**
 * Add @p change, in 256ths of a rating point, to what @p company owes @p town for stranding, and lower its rating there by each whole point the debt gains, or raise it by each one the debt loses.
 * A rating at its limit takes less. A charge or credit keeps in the debt only what the rating took, so fading never gives back more than was taken.
 * A fade always shrinks the debt, so one the rating cannot take back, after something else pushed it to a limit, is not kept forever.
 * @return The change the debt kept, in 256ths of a rating point.
 */
static int32_t ChangeRatingDebt(RatingDebts &debts, Town *town, CompanyID company, int32_t change, bool fade)
{
	auto [it, inserted] = debts.try_emplace({town->index, company}, 0);
	const int32_t before = it->second;
	const int32_t wanted = std::clamp(before + change, -STRANDING_MAX_DEBT, STRANDING_MAX_DEBT);
	const int points = (wanted >> 8) - (before >> 8);
	const int rating_before = town->ratings[company];
	const int rating_after = std::clamp(rating_before - points, RATING_MINIMUM, RATING_MAXIMUM);
	const int taken = rating_before - rating_after;
	it->second = taken == points || fade ? wanted : before + taken * 256;
	const int32_t kept = it->second - before;
	if (it->second == 0) debts.erase(it);
	if (taken == 0) return kept;
	if (company == _local_company && (rating_before > 0) != (rating_after > 0)) ZoningTownAuthorityRatingChange();
	town->ratings[company] = static_cast<int16_t>(rating_after);
	town->UpdateVirtCoord(true);
	SetWindowDirty(WindowClass::TownAuthority, town->index);
	return kept;
}

static int32_t ChangeStrandingDebt(Town *town, CompanyID company, int32_t change, bool fade)
{
	return ChangeRatingDebt(_peep_world.stranding_debts, town, company, change, fade);
}

/** As #ChangeStrandingDebt, for what @p company owes @p town for residents it displaced into container homes (DESIGN.md Displaced residents). */
int32_t ChangeDisplacedDebt(Town *town, CompanyID company, int32_t change, bool fade)
{
	return ChangeRatingDebt(_peep_world.displaced_debts, town, company, change, fade);
}

/** Rating @p people residents of @p town cost while they wait in container homes, in 256ths of a point. */
int32_t DisplacedRating(const Town *town, uint people)
{
	return static_cast<int32_t>(DISPLACED_RATING_TOWN * people / std::max(town->cache.population, STRANDING_MIN_RESIDENTS));
}

/**
 * Move @p debt of what @p company owes @p town for displaced residents to its stranding debt, which fades: the residents left the map, so the town no
 * longer waits on them. The rating took it already, so only the books change.
 */
void TurnDisplacedDebtToStranding(TownID town, CompanyID company, int32_t debt)
{
	if (debt == 0) return;
	auto displaced = _peep_world.displaced_debts.find({town, company});
	assert(displaced != _peep_world.displaced_debts.end());
	displaced->second -= debt;
	if (displaced->second == 0) _peep_world.displaced_debts.erase(displaced);
	auto [stranding, inserted] = _peep_world.stranding_debts.try_emplace({town, company}, 0);
	stranding->second = std::clamp(stranding->second + debt, -STRANDING_MAX_DEBT, STRANDING_MAX_DEBT);
	if (stranding->second == 0) _peep_world.stranding_debts.erase(stranding);
}

/** Rating one stranded peep-day of @p town's residents costs, in 256ths of a point. */
static int32_t StrandingRating(const Town *town)
{
	return static_cast<int32_t>(STRANDING_RATING_TOWN / std::max(town->cache.population, STRANDING_MIN_RESIDENTS));
}

/** The fare of a 20 tile passenger ride in 256ths of a pound. At the money table's prices it is under £2, so whole pounds would round the rescue reward to nothing. */
static Money StrandingFare256()
{
	return GetTransportedGoodsIncome(256, STRANDING_FARE_TILES, 0, PeepCargo());
}

/** Fewest of one company's peeps stranded at one place over a peep day that make news for that company. */
static constexpr uint32_t STRANDED_NEWS_MIN_PEEPS = 10;
/** People news about one town and kind waits this long after the last. */
static constexpr ScaledTickCounter PEOPLE_NEWS_GAP_TICKS = 30 * PEEP_TICKS_PER_DAY;

/** One company's peeps stranded at one place over the current peep day. */
struct StrandedNews {
	uint32_t peeps = 0;
	uint8_t longest_days = 0; ///< Days the longest stranded of them has waited.
};
/* None of these maps is saved, since news is not game state, so a load or a joining client only starts a fresh day or gap. */
static btree::btree_map<std::tuple<CompanyID, StationID, TownID>, StrandedNews> _stranded_news; ///< By company, station (invalid away from one) and the town the item names.
static btree::btree_map<std::pair<TownID, PeopleNews>, ScaledTickCounter> _people_news_sent;    ///< When each town last had news of each kind.
/** A food a shortage item named, and the town whose groceries ran out of it, which its misses name. */
struct ShopsNewsFood {
	PeepMiss miss; ///< #PeepMiss::NoFood when shoppers found none, else one food.
	TownID town;
};

/** What a Shops shortage item names. */
struct ShopsShortage {
	std::vector<ShopsNewsFood> foods; ///< Biggest first, none for an item about rides alone.
	bool ride = false;                ///< Whether it names the ride misses.
	bool ride_bigger = false;         ///< Whether more shoppers missed a ride than food, so the Shops row names a ride.
};

/** A town's Shops shortage, from the first home step that found its Shops share below the shortage line until its back item goes out. */
struct ShopsNews {
	uint8_t days_below = 0;                 ///< Home steps below the line so far, that first one included, while no item has gone out.
	uint8_t back_steps = 0;                 ///< Home steps in a row, ending with the latest, that found every food of the open item back: #ride_food while told, else #told.
	bool rides_answered = false;            ///< Whether a rides-only item's own answer went out while #ride_food waits for its answer.
	bool ride_food_answered = false;        ///< Whether #ride_food went out and was answered, so another outage in the same shortage sends nothing.
	std::optional<ShopsShortage> told;      ///< What the item named, once it went out.
	std::optional<ShopsShortage> ride_food; ///< The foods a rides-only item's own food item named, until that item's own back item goes out.
};
static btree::btree_map<TownID, ShopsNews> _shops_news;
/** A town's clinic shortage, from the first home step that found its Clinic share below the shortage line until its back item goes out. */
struct ClinicNews {
	uint8_t days_below = 0;              ///< Home steps below the line so far, while no item has gone out.
	uint8_t back_steps = 0;              ///< Home steps in a row, ending with the latest, that found the medicine back.
	TownID told = TownID::Invalid();     ///< The town whose clinics ran out, once the item went out.
};
static btree::btree_map<TownID, ClinicNews> _clinic_news;
/** Towns told they are losing homes for want of power, until their back item goes out. */
static btree::btree_set<TownID> _power_news;
static bool _town_news_read = false;                        ///< Whether #_shops_news and #_power_news were read for every town since the last load.
static CompanyID _town_news_company = CompanyID::Invalid(); ///< The local company they were read for.

/** Fewest workers who quit one workplace for want of a ride that make news. */
static constexpr uint32_t QUIT_NEWS_MIN_WORKERS = 3;
/** How long after the last quit at a workplace its item goes out, a peep day, so those of its other shifts are in it. */
static constexpr ScaledTickCounter QUIT_NEWS_TICKS = PEEP_TICKS_PER_DAY;
/** Least time between two such items about one town, and the longest one waits while more quit, a peep week. */
static constexpr ScaledTickCounter QUIT_NEWS_GAP_TICKS = 7 * PEEP_TICKS_PER_DAY;

/** Workers who quit one workplace for want of a ride, and when the first and the last of them did. */
struct QuitNews {
	uint32_t workers = 0;
	ScaledTickCounter since = 0;
	ScaledTickCounter last = 0;
};
static btree::btree_map<TileIndex, QuitNews> _quit_news; ///< By workplace.

/** Whether @p town has a rating for the local company, as its town window lists. People news about a town goes only to such a company. */
static bool LocalCompanyRated(const Town *town)
{
	return Company::IsValidID(_local_company) && town->have_ratings.Test(_local_company);
}

/**
 * Whether People news of @p kind about @p town can go out now: its last item of the kind went out #PEOPLE_NEWS_GAP_TICKS ago (#QUIT_NEWS_GAP_TICKS for
 * quits) or never, and the town has a rating for the local company. A stranding item needs no rating, since it goes only to the company that carried the peeps, nor does one about workers
 * who quit a company's own site. If so, the gap starts again.
 */
bool TakePeopleNewsSlot(const Town *town, PeopleNews kind)
{
	if (kind != PeopleNews::Stranded && kind != PeopleNews::Quit && !LocalCompanyRated(town)) return false;
	const auto [it, inserted] = _people_news_sent.try_emplace({town->index, kind}, _scaled_tick_counter);
	if (inserted) return true;
	const ScaledTickCounter gap = kind == PeopleNews::Quit ? QUIT_NEWS_GAP_TICKS : PEOPLE_NEWS_GAP_TICKS;
	if (_scaled_tick_counter - it->second < gap) return false;
	it->second = _scaled_tick_counter;
	return true;
}

void ClearPeepNews()
{
	_stranded_news.clear();
	_quit_news.clear();
	_people_news_sent.clear();
	_shops_news.clear();
	_clinic_news.clear();
	_power_news.clear();
	_town_news_read = false;
}

/** Drop the stranding news that names @p station, which is gone. */
void ForgetStrandedNewsStation(StationID station)
{
	for (auto it = _stranded_news.begin(); it != _stranded_news.end();) {
		it = std::get<1>(it->first) == station ? _stranded_news.erase(it) : std::next(it);
	}
}

/** Drop when @p town, which is gone, last had each kind of news. */
void ForgetPeopleNewsTown(TownID town)
{
	for (auto it = _people_news_sent.begin(); it != _people_news_sent.end();) {
		it = it->first.first == town ? _people_news_sent.erase(it) : std::next(it);
	}
	_shops_news.erase(town);
	_clinic_news.erase(town);
	_power_news.erase(town);
}

/** Count stranded peep @p peep, charged to its last carrier, towards that company's stranding news. */
static void NoteStrandedNews(const Peep &peep)
{
	if (peep.place == INVALID_TILE) return;
	const Station *st = IsTileType(peep.place, TileType::Station) ? Station::GetIfValid(GetStationIndex(peep.place)) : nullptr;
	/* Peeps wait at their station's sign tile, which can belong to another station once the first shrinks, so only the station whose sign it is counts. */
	if (st != nullptr && st->xy != peep.place) st = nullptr;
	const TownID town = st != nullptr ? st->town->index : PlaceTown(peep.place);
	if (town == TownID::Invalid()) return;
	StrandedNews &news = _stranded_news[{peep.last_carrier, st != nullptr ? st->index : StationID::Invalid(), town}];
	news.peeps++;
	news.longest_days = std::max(news.longest_days, peep.stranded_days);
}

/** Tell the local company where it stranded many peeps over the peep day just ended, the biggest place first, at most one item per town. */
void SendStrandedNews()
{
	static std::vector<std::pair<std::tuple<CompanyID, StationID, TownID>, StrandedNews>> items;
	items.clear();
	for (const auto &item : _stranded_news) {
		if (std::get<0>(item.first) == _local_company && item.second.peeps >= STRANDED_NEWS_MIN_PEEPS) items.push_back(item);
	}
	_stranded_news.clear();
	std::ranges::stable_sort(items, std::greater{}, [](const auto &item) { return item.second.peeps; });
	for (const auto &[key, news] : items) {
		const auto [company, station, town] = key;
		const Station *st = Station::GetIfValid(station);
		const Town *t = Town::GetIfValid(town);
		if (t == nullptr || (station != StationID::Invalid() && st == nullptr)) continue;
		if (!TakePeopleNewsSlot(t, PeopleNews::Stranded)) continue;
		if (st != nullptr) {
			AddTileNewsItem(GetEncodedString(STR_NEWS_PEOPLE_STRANDED_AT_STATION, news.peeps, news.longest_days, station), NewsType::People, st->xy, station);
		} else {
			AddTileNewsItem(GetEncodedString(STR_NEWS_PEOPLE_STRANDED_NEAR_TOWN, news.peeps, news.longest_days, town), NewsType::People, t->xy);
		}
	}
}

void NoteQuitNews(TileIndex workplace)
{
	const auto [it, inserted] = _quit_news.try_emplace(workplace, QuitNews{0, _scaled_tick_counter, 0});
	it->second.workers++;
	it->second.last = _scaled_tick_counter;
}

/** The name of the workplace at @p tile when the local company hears about it: its own site, or an industry of a town that rates it. Nothing for any other. */
static std::string QuitNewsWorkplace(TileIndex tile)
{
	if (IsTileType(tile, TileType::Industry)) {
		const Industry *industry = Industry::GetByTile(tile);
		return LocalCompanyRated(industry->town) ? GetString(STR_INDUSTRY_NAME, industry->index) : std::string{};
	}
	if (!IsPeepCompanyWorkplace(tile) || !IsTileOwner(tile, _local_company)) return {};
	if (IsTileType(tile, TileType::Station)) return GetString(STR_STATION_NAME, GetStationIndex(tile));
	if (IsTileType(tile, TileType::Object)) return GetString(STR_NEWS_PEOPLE_QUIT_HEADQUARTERS);
	return GetString(STR_DEPOT_NAME, GetDepotVehicleType(tile), GetDepotIndex(tile));
}

/**
 * Tell the local company which workplaces lost workers for want of a ride, the most first, at most one item per town. The quits that come after an item,
 * or while its town had one lately, add up for the next.
 */
void SendQuitNews()
{
	static std::vector<std::pair<TileIndex, uint32_t>> items;
	items.clear();
	for (auto it = _quit_news.begin(); it != _quit_news.end();) {
		const QuitNews &news = it->second;
		const ScaledTickCounter quiet = _scaled_tick_counter - news.last;
		const bool enough = news.workers >= QUIT_NEWS_MIN_WORKERS;
		if (enough && (quiet >= QUIT_NEWS_TICKS || _scaled_tick_counter - news.since >= QUIT_NEWS_GAP_TICKS)) items.emplace_back(it->first, news.workers);
		/* One whose town just had an item about another workplace waits that item's whole gap. */
		it = quiet >= (enough ? 2 : 1) * QUIT_NEWS_GAP_TICKS ? _quit_news.erase(it) : std::next(it);
	}
	std::ranges::stable_sort(items, std::greater{}, &std::pair<TileIndex, uint32_t>::second);
	for (const auto &[tile, workers] : items) {
		const std::string workplace = QuitNewsWorkplace(tile);
		const TownID town = PlaceTown(tile);
		if (workplace.empty() || town == TownID::Invalid() || !TakePeopleNewsSlot(Town::Get(town), PeopleNews::Quit)) continue;
		AddTileNewsItem(GetEncodedString(STR_NEWS_PEOPLE_QUIT, workers, workplace), NewsType::People, tile);
		_quit_news.erase(tile);
	}
}

/**
 * A town's shortage item is decided #SHOPS_NEWS_WAIT_DAYS after its Shops share falls below this, in permille, the needs share where growth stops, so
 * it comes before homes empty under half. An item naming rides alone is answered once the share is past it and no ride tops the town's Shops row.
 */
static constexpr uint SHOPS_NEWS_LINE = PEEP_GROW_NEEDS;
/** Home steps, a peep day apart, from the first that finds the Shops share below the line to the one that decides the item, since a food's misses take about a day and a half to build up. */
static constexpr uint8_t SHOPS_NEWS_WAIT_DAYS = 2;
/** Home steps in a row that must find every food an item named back before its back item goes out. A grocery whose deliveries fall short of its sales holds a portion just after one, which must not end the shortage. */
static constexpr uint8_t SHOPS_BACK_STEPS = 2;

static constexpr std::array<PeepRideKind, 1> SHOPS = {PeepRideKind::Shop};
static constexpr std::array<PeepRideKind, 1> CLINICS = {PeepRideKind::Clinic};

/** Food names for the shortage news, by the shopping misses from #PeepMiss::NoFood on. */
static constexpr StringID FOOD_NEWS_STRINGS[] = {
	STR_PEOPLE_FOOD_ANY,
	STR_PEOPLE_FOOD_BREAD,
	STR_PEOPLE_FOOD_MILK,
	STR_PEOPLE_FOOD_PROTEIN,
	STR_PEOPLE_FOOD_VEGETABLES,
};
static_assert(std::size(FOOD_NEWS_STRINGS) == to_underlying(PeepMiss::NoVegetables) - to_underlying(PeepMiss::NoFood) + 1);

/** The name of what the shortage miss @p miss lacks, a food or medicine. */
static StringID FoodNewsString(PeepMiss miss)
{
	if (miss == PeepMiss::NoMedicine) return STR_PEOPLE_MEDICINE;
	assert(miss <= PeepMiss::NoVegetables);
	return FOOD_NEWS_STRINGS[to_underlying(miss) - to_underlying(PeepMiss::NoFood)];
}

/** Whether @p town's Shops share still counts at least one shopping trip. Once its shoppers are gone, as when it shrinks back to its founding size, the share climbs to full as the trips fade, with no food found. */
static bool TownStillShops(TownID town)
{
	auto it = _peep_world.moods.find(town);
	return it != _peep_world.moods.end() && it->second.wanted[to_underlying(PeepRideKind::Shop)] >= MOOD_PER_RIDE;
}

/** The food shopping miss @p miss names, none for #PeepMiss::NoFood. */
static std::optional<PeepFood> MissFood(PeepMiss miss)
{
	if (miss == PeepMiss::NoFood) return std::nullopt;
	assert(miss <= PeepMiss::NoVegetables);
	return static_cast<PeepFood>(to_underlying(miss) - to_underlying(PeepMiss::NoBread));
}

/** Whether a grocery of @p subject held the food @p miss names, or some food for #PeepMiss::NoFood, and now lacks a shopper's portion of it, or a clinic of it medicine. */
static bool RanOutOf(PeepMiss miss, TownID subject)
{
	if (miss == PeepMiss::NoMedicine) return PeepTownRanOutOfMedicine(subject);
	return PeepTownRanOut(subject, MissFood(miss));
}

/**
 * The shortage item for @p town now, if one is due. It names each cause that costs at least one shopper's trip: every food a grocery of the town
 * its misses name ran out of, biggest first, then the ride misses, which weigh by their biggest reason as in the Shops row. All food misses weigh as
 * one cause there too, so when they top the row the item needs a food to name, and a food the town never held cannot name it. An item about rides
 * alone needs groceries of the town that held food, so a town never fed sends none. They need not hold food now. Once they run out, their shoppers
 * miss the ride to food further off.
 */
static std::optional<ShopsShortage> ShopsShortageItem(const Town *town)
{
	struct NamedFood {
		ShopsNewsFood food;
		uint64_t amount;
	};
	static std::vector<NamedFood> named;
	named.clear();
	uint64_t food_misses = 0;
	uint64_t ride_misses = 0;
	for (const auto &[reason, cause] : TallyMissCauses(town->index, SHOPS)) {
		if (!IsFoodMiss(reason.first)) {
			ride_misses = std::max(ride_misses, cause.amount);
			continue;
		}
		food_misses += cause.amount;
		if (cause.amount >= MOOD_PER_RIDE && RanOutOf(reason.first, cause.subject)) named.push_back({{reason.first, cause.subject}, cause.amount});
	}
	ShopsShortage item;
	item.ride = ride_misses >= MOOD_PER_RIDE;
	item.ride_bigger = ride_misses > food_misses;
	if (named.empty()) {
		if (!item.ride_bigger || !item.ride || !PeepTownHeldFood(town->index)) return std::nullopt;
		return item;
	}
	std::ranges::stable_sort(named, std::greater{}, &NamedFood::amount);
	for (const NamedFood &food : named) item.foods.push_back(food.food);
	return item;
}

/** The parameters of a headline's {STRING4} for @p foods: the list and four food names, or "food" alone when shoppers found none, since that word takes in the foods named beside it. */
static std::array<StringID, 5> FoodListParams(std::span<const ShopsNewsFood> foods)
{
	static constexpr StringID LISTS[] = {STR_JUST_STRING, STR_PEOPLE_FOODS_2, STR_PEOPLE_FOODS_3, STR_PEOPLE_FOODS_4};
	std::array<StringID, 5> params{STR_EMPTY, STR_EMPTY, STR_EMPTY, STR_EMPTY, STR_EMPTY};
	if (std::ranges::any_of(foods, [](const ShopsNewsFood &food) { return food.miss == PeepMiss::NoFood; })) {
		params[0] = STR_JUST_STRING;
		params[1] = STR_PEOPLE_FOOD_ANY;
		return params;
	}
	assert(!foods.empty() && foods.size() <= std::size(LISTS));
	params[0] = LISTS[foods.size() - 1];
	for (size_t i = 0; i < foods.size(); i++) params[i + 1] = FoodNewsString(foods[i].miss);
	return params;
}

/** The headline of @p town's shortage item @p item. The foods come first, and the ride part says whether more shoppers missed a ride than food. */
static EncodedString ShortageHeadline(const Town *town, const ShopsShortage &item)
{
	if (item.foods.empty()) return GetEncodedString(STR_NEWS_PEOPLE_SHOPS_UNREACHED, town->index);
	const std::array<StringID, 5> foods = FoodListParams(item.foods);
	StringID headline = STR_NEWS_PEOPLE_FOOD_SHORT;
	if (item.ride) headline = item.ride_bigger ? STR_NEWS_PEOPLE_FOOD_SHORT_MORE_UNREACHED : STR_NEWS_PEOPLE_FOOD_SHORT_SOME_UNREACHED;
	return GetEncodedString(headline, town->index, foods[0], foods[1], foods[2], foods[3], foods[4]);
}

/** Whether every grocery that ran out of a food @p told named holds a shopper's portion of it again. A grocery cleared meanwhile holds none, so another of the town must. */
static bool FoodsBack(const ShopsShortage &told)
{
	return std::ranges::all_of(told.foods, [](const ShopsNewsFood &food) { return !RanOutOf(food.miss, food.town) && PeepTownHolds(food.town, MissFood(food.miss)); });
}

/** Whether every ride reason of @p town's shoppers lies under one shopper's trip, while its residents still shop. */
static bool RidesWent(TownID town)
{
	if (!TownStillShops(town)) return false;
	for (const auto &[reason, cause] : TallyMissCauses(town, SHOPS)) {
		if (!IsFoodMiss(reason.first) && cause.amount >= MOOD_PER_RIDE) return false;
	}
	return true;
}

/** Food shopping share in permille from which no ride reason counts as keeping a town's shoppers from food. */
static constexpr uint SHOPS_RIDES_LINE = 850;

/** Whether a ride reason is what most keeps @p town's shoppers from food at food shopping share @p share. */
static bool RideTopsFoodMisses(TownID town, uint share)
{
	if (share >= SHOPS_RIDES_LINE) return false;
	const std::optional<PeepMissTotal> top = PeepTopMiss(town, SHOPS);
	return top.has_value() && !IsFoodMiss(top->miss);
}

/** @p town's back item for the foods @p item named, saying its shoppers reach its shops when @p rides_went. */
static EncodedString FoodBackHeadline(const Town *town, const ShopsShortage &item, bool rides_went)
{
	const std::array<StringID, 5> foods = FoodListParams(item.foods);
	return GetEncodedString(rides_went ? STR_NEWS_PEOPLE_FOOD_BACK_REACHED : STR_NEWS_PEOPLE_FOOD_BACK, town->index, foods[0], foods[1], foods[2], foods[3], foods[4]);
}

/** Whether the food item of @p news, told after a rides-only item, is due its answer: its foods were back at #SHOPS_BACK_STEPS home steps in a row. */
static bool RideFoodBack(const ShopsNews &news)
{
	return news.ride_food.has_value() && news.back_steps >= SHOPS_BACK_STEPS;
}

/**
 * The back item answering @p news, @p town's told shortage, if it is due at Shops share @p share. An item about rides alone is answered once the share is
 * past the line while the town still shops and no ride tops its Shops row. A food item told after it has its own answer, due once its foods were back
 * at #SHOPS_BACK_STEPS home steps in a row, whatever the rides do, and the food's answer goes first when both are due. Otherwise every food named must have been back
 * at #SHOPS_BACK_STEPS home steps in a row, whatever the share, and a ride named too must have gone, or the share be past the line. The back item names
 * the foods, and the ride only when it went.
 */
static std::optional<EncodedString> BackHeadline(const Town *town, uint share, const ShopsNews &news)
{
	const ShopsShortage &told = *news.told;
	if (told.foods.empty()) {
		if (RideFoodBack(news)) return FoodBackHeadline(town, *news.ride_food, false);
		if (news.rides_answered || share <= SHOPS_NEWS_LINE || !TownStillShops(town->index) || RideTopsFoodMisses(town->index, share)) return std::nullopt;
		return GetEncodedString(STR_NEWS_PEOPLE_SHOPS_REACHED, town->index);
	}
	if (news.back_steps < SHOPS_BACK_STEPS) return std::nullopt;
	const bool rides_went = told.ride && RidesWent(town->index);
	if (told.ride && !rides_went && share <= SHOPS_NEWS_LINE) return std::nullopt;
	return FoodBackHeadline(town, told, rides_went);
}

/**
 * The town whose clinics a clinic shortage item for @p town names now, if one is due: the one with the most of @p town's patients who found no medicine,
 * at least one, while its clinics lack a patient's portion. Patients with no way to a clinic send none, since the Clinic row names them.
 */
static std::optional<TownID> ClinicShortageTown(const Town *town)
{
	const MissCauses &causes = TallyMissCauses(town->index, CLINICS);
	auto it = causes.find({PeepMiss::NoMedicine, false});
	if (it == causes.end() || it->second.count < MOOD_PER_RIDE || !RanOutOf(PeepMiss::NoMedicine, it->second.subject)) return std::nullopt;
	return it->second.subject;
}

/** The clinic shortage item for medicine that clinics of @p out ran out of, or its back item with @p back. */
static EncodedString ClinicHeadline(const Town *town, TownID out, bool back)
{
	const ShopsShortage item{.foods = {{PeepMiss::NoMedicine, out}}};
	return back ? FoodBackHeadline(town, item, false) : ShortageHeadline(town, item);
}

/**
 * Tell the local company #SHOPS_NEWS_WAIT_DAYS after @p town's Clinic share falls below #SHOPS_NEWS_LINE that its patients find no medicine, and tell it
 * again once the clinics that ran out held a patient's portion at #SHOPS_BACK_STEPS home steps in a row. Called once a peep day per town, with the
 * Shops news's gaps and rating rule.
 */
void SendClinicNews(const Town *town)
{
	auto it = _clinic_news.find(town->index);
	if (it != _clinic_news.end() && it->second.told != TownID::Invalid()) {
		ClinicNews &news = it->second;
		const bool back = !RanOutOf(PeepMiss::NoMedicine, news.told) && PeepTownHoldsMedicine(news.told);
		news.back_steps = back ? std::min<uint8_t>(news.back_steps + 1, SHOPS_BACK_STEPS) : 0;
		if (news.back_steps < SHOPS_BACK_STEPS || !TakePeopleNewsSlot(town, PeopleNews::ClinicBack)) return;
		const TownID out = news.told;
		_clinic_news.erase(it);
		AddTileNewsItem(ClinicHeadline(town, out, true), NewsType::People, town->xy);
		return;
	}
	if (PeepKindShare(town->index, PeepRideKind::Clinic, PEEP_NEEDS) >= SHOPS_NEWS_LINE) {
		_clinic_news.erase(town->index);
		return;
	}
	ClinicNews &news = _clinic_news[town->index];
	if (news.days_below < SHOPS_NEWS_WAIT_DAYS) {
		news.days_below++;
		return;
	}
	const std::optional<TownID> out = ClinicShortageTown(town);
	if (!out.has_value() || !TakePeopleNewsSlot(town, PeopleNews::ClinicShort)) return;
	AddTileNewsItem(ClinicHeadline(town, *out, false), NewsType::People, town->xy);
	news.told = *out;
}

/** @p town's clinic news state, and the shortage item due now, for the test console. */
std::string PeepClinicNewsState(const Town *town)
{
	const uint share = PeepKindShare(town->index, PeepRideKind::Clinic, PEEP_NEEDS);
	std::string state = "untracked";
	const auto it = _clinic_news.find(town->index);
	if (it != _clinic_news.end() && it->second.told != TownID::Invalid()) {
		state = fmt::format("told,out town {},back steps {}", it->second.told, it->second.back_steps);
	} else if (it != _clinic_news.end()) {
		state = fmt::format("below {} days", it->second.days_below);
	}
	const std::optional<TownID> out = ClinicShortageTown(town);
	return fmt::format("clinicnews,town {},share {},{},item now '{}'", town->index, share, state, out.has_value() ? StrMakeValid(ClinicHeadline(town, *out, false).GetDecodedString(), {}) : "none");
}

/** Whether @p town, past its founding size, is under #PEEP_LEAVE_POWER powered, so it loses a home every few peep days. */
static bool LosingHomesForPower(const Town *town)
{
	return town->cache.population > town->peep_founding && PeepTownShedsForPower(town);
}

/**
 * After a load, a join or a change of local company, take every Shops shortage under way as told where its item would have gone out, and every town
 * losing homes for want of power as told, else each town would announce one at once. Called each tick, so it reads them all before the next town's home step.
 */
void ReadTownNews()
{
	if (_town_news_read && _town_news_company == _local_company) return;
	_shops_news.clear();
	_clinic_news.clear();
	_power_news.clear();
	for (const Town *town : Town::Iterate()) {
		if (!LocalCompanyRated(town)) continue;
		if (LosingHomesForPower(town)) _power_news.insert(town->index);
		if (PeepKindShare(town->index, PeepRideKind::Shop, PEEP_NEEDS) >= SHOPS_NEWS_LINE) continue;
		std::optional<ShopsShortage> item = ShopsShortageItem(town);
		if (item.has_value()) _shops_news[town->index].told = std::move(item);
	}
	for (const Town *town : Town::Iterate()) {
		if (!LocalCompanyRated(town) || PeepKindShare(town->index, PeepRideKind::Clinic, PEEP_NEEDS) >= SHOPS_NEWS_LINE) continue;
		const std::optional<TownID> out = ClinicShortageTown(town);
		if (out.has_value()) _clinic_news[town->index].told = *out;
	}
	_town_news_read = true;
	_town_news_company = _local_company;
}

/** The shortage half of #SendShopsNews, for @p town not told, at Shops share @p share. */
static void SendShopsShortNews(const Town *town, uint share)
{
	if (share >= SHOPS_NEWS_LINE) {
		_shops_news.erase(town->index);
		return;
	}
	ShopsNews &news = _shops_news[town->index];
	if (news.days_below < SHOPS_NEWS_WAIT_DAYS) {
		news.days_below++;
		return;
	}
	std::optional<ShopsShortage> item = ShopsShortageItem(town);
	if (!item.has_value() || !TakePeopleNewsSlot(town, PeopleNews::ShopsShort)) return;
	AddTileNewsItem(ShortageHeadline(town, *item), NewsType::People, town->xy);
	news.told = std::move(item);
}

/** The item of @p news whose foods #ShopsNews::back_steps counts. */
static const ShopsShortage &OpenShopsItem(const ShopsNews &news)
{
	return news.ride_food.has_value() ? *news.ride_food : *news.told;
}

/** @p news's #ShopsNews::back_steps after a home step now. */
static uint8_t BackStepsNow(const ShopsNews &news)
{
	return FoodsBack(OpenShopsItem(news)) ? std::min<uint8_t>(news.back_steps + 1, SHOPS_BACK_STEPS) : 0;
}

/**
 * The food item @p town's rides-only shortage in @p news gets now, if any: the foods #ShopsShortageItem names, without the ride, which the first item
 * told. The shortage gets one, and none once its rides are answered.
 */
static std::optional<ShopsShortage> RideFoodItem(const Town *town, const ShopsNews &news)
{
	if (news.rides_answered || news.ride_food.has_value() || news.ride_food_answered) return std::nullopt;
	std::optional<ShopsShortage> item = ShopsShortageItem(town);
	if (!item.has_value() || item->foods.empty()) return std::nullopt;
	return ShopsShortage{.foods = std::move(item->foods)};
}

/**
 * The back half of #SendShopsNews for @p town told a rides-only item in @p news, at Shops share @p share. The rides and a food that ran out after the
 * item each get their answer as it comes due, and the shortage ends once both went out. The food's item and answer keep out of both 30 peep day gaps,
 * since it is a new cause a delivery can fix, so neither holds the ride's answer. While the ride's answer is due, a food that runs out gets no item: the
 * share already says the shortage is over, even when the back gap still holds that answer.
 */
static void SendRidesBackNews(const Town *town, uint share, ShopsNews &news)
{
	std::optional<EncodedString> headline = BackHeadline(town, share, news);
	if (!headline.has_value()) {
		std::optional<ShopsShortage> food = RideFoodItem(town, news);
		if (!food.has_value() || !LocalCompanyRated(town)) return;
		news.ride_food = std::move(food);
		news.back_steps = 0;
		AddTileNewsItem(ShortageHeadline(town, *news.ride_food), NewsType::People, town->xy);
		return;
	}
	if (RideFoodBack(news)) {
		if (!LocalCompanyRated(town)) return;
		news.ride_food.reset();
		news.ride_food_answered = true;
	} else {
		if (!TakePeopleNewsSlot(town, PeopleNews::ShopsBack)) return;
		news.rides_answered = true;
	}
	const bool over = news.rides_answered && !news.ride_food.has_value();
	AddTileNewsItem(std::move(*headline), NewsType::People, town->xy);
	if (over) _shops_news.erase(town->index);
}

/** The back half of #SendShopsNews, for @p town told of the shortage in @p news, at Shops share @p share. */
static void SendShopsBackNews(const Town *town, uint share, ShopsNews &news)
{
	news.back_steps = BackStepsNow(news);
	if (news.told->foods.empty()) {
		SendRidesBackNews(town, share, news);
		return;
	}
	std::optional<EncodedString> headline = BackHeadline(town, share, news);
	if (!headline.has_value() || !TakePeopleNewsSlot(town, PeopleNews::ShopsBack)) return;
	_shops_news.erase(town->index);
	AddTileNewsItem(std::move(*headline), NewsType::People, town->xy);
}

/**
 * Tell the local company #SHOPS_NEWS_WAIT_DAYS after @p town's Shops share falls below #SHOPS_NEWS_LINE what its shoppers lack (#ShopsShortageItem),
 * and tell it again once that came back (#BackHeadline). One shortage gets one item, so causes that move or grow after it send none, except foods that run
 * out after an item about rides alone, which get one item and answer of their own (#SendRidesBackNews). Called once a peep day per town. Shortage items
 * and back items each keep their own 30 peep day gap, and the town counts as told only once an item goes out, so the items of one cause always alternate.
 * An item due while the gap runs waits for it, and goes out then only if it is still due.
 * A town without a rating for the local company counts as not told, so a company that gains one mid-shortage hears of it then.
 */
void SendShopsNews(const Town *town)
{
	const uint share = PeepKindShare(town->index, PeepRideKind::Shop, PEEP_NEEDS);
	auto it = _shops_news.find(town->index);
	if (it != _shops_news.end() && it->second.told.has_value()) {
		SendShopsBackNews(town, share, it->second);
		return;
	}
	SendShopsShortNews(town, share);
}

/** The headline telling that @p town loses homes for want of power, naming why: no power station on the map, a short crew at one with coal, none it draws from with coal, or too little coal. */
static EncodedString PowerLostHeadline(const Town *town)
{
	StringID headline = STR_NEWS_PEOPLE_POWER_LOST_SHORT;
	if (PeepTownPowerStations(town->xy).empty()) {
		headline = STR_NEWS_PEOPLE_POWER_LOST_NO_STATION;
	} else if (PeepTownPowerShortOfCrew(town)) {
		headline = STR_NEWS_PEOPLE_POWER_LOST_FEW_WORKERS;
	} else if (PeepTownPower(town->index).got == 0) {
		headline = STR_NEWS_PEOPLE_POWER_LOST_NO_COAL;
	}
	return GetEncodedString(headline, town->index);
}

/**
 * Tell the local company when @p town starts losing homes for want of power, at the home step where @p lost_home says the town emptied one, and again
 * once it is back to #PEEP_LEAVE_POWER powered. Called once a peep day per town. A town counts as told only once the first item goes out, so its items
 * alternate, and the first waits for a home step that empties another home while the 30 peep day gap or a missing rating holds it.
 */
void SendPowerNews(const Town *town, bool lost_home)
{
	if (_power_news.contains(town->index)) {
		const std::optional<uint> share = PeepTownPowerShare(town);
		if (!share.has_value() || *share < PEEP_LEAVE_POWER || !TakePeopleNewsSlot(town, PeopleNews::PowerBack)) return;
		_power_news.erase(town->index);
		AddTileNewsItem(GetEncodedString(STR_NEWS_PEOPLE_POWER_BACK, town->index), NewsType::People, town->xy);
		return;
	}
	if (!lost_home || !TakePeopleNewsSlot(town, PeopleNews::PowerLost)) return;
	_power_news.insert(town->index);
	AddTileNewsItem(PowerLostHeadline(town), NewsType::People, town->xy);
}

/** Tells that a home step of @p town sent shed residents to a container camp in @p to, at most once per 30 peep days (DESIGN.md Moving house). */
void SendMovingNews(const Town *town, const Town *to)
{
	if (!TakePeopleNewsSlot(town, PeopleNews::Leaving)) return;
	AddTileNewsItem(GetEncodedString(STR_NEWS_PEOPLE_LEAVING_FOR, town->index, to->index), NewsType::People, town->xy);
}

/** Counts a home try that found no free plot, so it looks for a sleeper town, for the test console. */
void OnPeepHomeStepFull()
{
	_peep_trip_stats.full_home_steps++;
}

/** A growth step of @p city built a home in @p sleeper, which its workers fill. The news reports it at most once in 30 peep days per sleeper (DESIGN.md Moving house). */
void OnPeepSleeperGrew(const Town *city, const Town *sleeper)
{
	_peep_trip_stats.sleeper_steps++;
	if (!TakePeopleNewsSlot(sleeper, PeopleNews::Sleeper)) return;
	AddTileNewsItem(GetEncodedString(STR_NEWS_PEOPLE_SLEEPER_TOWN, sleeper->index, city->index), NewsType::People, sleeper->xy);
}

/** @p town's power news state, and the item that would tell its loss now, for the test console. */
std::string PeepPowerNewsState(const Town *town)
{
	const std::optional<uint> share = PeepTownPowerShare(town);
	return fmt::format("powernews,town {},share {},losing homes {},told {},loss item '{}'", town->index, share.has_value() ? fmt::format("{}", *share) : std::string("none"),
			LosingHomesForPower(town), _power_news.contains(town->index), StrMakeValid(PowerLostHeadline(town).GetDecodedString(), {}));
}

/** @p town's Shops news state, and the shortage item it would get now, for the test console. */
std::string PeepShopsNewsState(const Town *town)
{
	const uint share = PeepKindShare(town->index, PeepRideKind::Shop, PEEP_NEEDS);
	std::string state = "untracked";
	std::optional<ShopsShortage> item = ShopsShortageItem(town);
	const auto it = _shops_news.find(town->index);
	if (it != _shops_news.end() && it->second.told.has_value()) {
		const ShopsNews &news = it->second;
		const ShopsShortage &told = *news.told;
		const std::string_view ride_food = news.ride_food.has_value() ? "told" : (news.ride_food_answered ? "answered" : "none");
		/* What a home step now would count and send, if the 30 peep day gap allowed it. A rides-only shortage's item now is its food item. */
		ShopsNews next = news;
		next.back_steps = BackStepsNow(next);
		const std::optional<EncodedString> back = BackHeadline(town, share, next);
		if (told.foods.empty()) item = back.has_value() ? std::nullopt : RideFoodItem(town, next);
		state = fmt::format("told,foods {},ride {},ride food {},rides answered {},foods back {},back steps {},rides went {},back due '{}'", told.foods.size(),
				told.ride ? (told.ride_bigger ? "more" : "some") : "none", ride_food, news.rides_answered, FoodsBack(OpenShopsItem(news)), news.back_steps,
				RidesWent(town->index), back.has_value() ? StrMakeValid(back->GetDecodedString(), {}) : "none");
	} else if (it != _shops_news.end()) {
		state = fmt::format("below {} days", it->second.days_below);
	}
	return fmt::format("shopsnews,town {},share {},{},item now '{}'", town->index, share, state, item.has_value() ? StrMakeValid(ShortageHeadline(town, *item).GetDecodedString(), {}) : "none");
}

/**
 * The company that last carried stranded peep @p index pays for its day stranded, in money and in rating with the peep's home town.
 * The trip's stranding record names the company that paid last, and what the rating took.
 */
void ChargeStrandedDay(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	if (!Company::IsValidID(peep.last_carrier)) return;
	_peep_trip_stats.stranded_days++;
	NoteStrandedNews(peep);
	SubtractMoneyFromCompanyFract(peep.last_carrier, CommandCost(ExpensesType::Other, StrandingFare256()));
	PeepStranding &stranding = _peep_world.strandings[index];
	if (stranding.company != peep.last_carrier) stranding = PeepStranding{peep.last_carrier};
	Town *town = Town::GetIfValid(PeepHomeTown(peep));
	if (town == nullptr || _cheats.town_rating.value) return;
	town->have_ratings.Set(peep.last_carrier);
	stranding.taken += ChangeStrandingDebt(town, peep.last_carrier, StrandingRating(town), false);
}

/**
 * @p carrier brought stranded peep @p index back near its home or bed. If another company paid for stranding it, @p carrier earns half a stranded day's fare,
 * and half a day's rating with the peep's home town, at most half of what the stranding took, so the penalty always stays above the bonus.
 */
void RewardRescue(uint32_t index, Owner carrier)
{
	if (_peep_world.peeps[index].stranded_days == 0) return;
	auto it = _peep_world.strandings.find(index);
	if (it == _peep_world.strandings.end() || !Company::IsValidID(carrier) || carrier == it->second.company) return;
	const int32_t taken = it->second.taken;
	_peep_world.strandings.erase(it);
	_peep_trip_stats.rescued++;
	SubtractMoneyFromCompanyFract(carrier, CommandCost(ExpensesType::Other, -StrandingFare256() / 2));
	Town *town = Town::GetIfValid(PeepHomeTown(_peep_world.peeps[index]));
	if (town == nullptr || _cheats.town_rating.value) return;
	const int32_t credit = std::min(StrandingRating(town), taken) / 2;
	if (credit <= 0) return;
	town->have_ratings.Set(carrier);
	ChangeStrandingDebt(town, carrier, -credit, false);
}

/** The peep got somewhere, which ends its trip's stranding. */
void EndStranding(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	if (peep.stranded_days == 0) return;
	peep.stranded_days = 0;
	_peep_world.strandings.erase(index);
}

/**
 * Move each company's rating with @p town once a month toward its aim (#PeepRatingAim), less what it owes for stranding. One with an active station
 * there, or one whose idle stations let it drift down, moves a fixed step, and one below Mediocre climbs slowly, as in vanilla.
 * @param town The town.
 * @param companies The companies with stations near the town or airports heard over it (#GetTownStationCompanies).
 */
void UpdatePeepTownRating(Town *town, const TownStationCompanies &companies)
{
	for (const Company *c : Company::Iterate()) {
		/* The rules see the rating without what stranding took, which fading gives back. */
		const int debt = PeepStrandingDebt(town->index, c->index);
		const int rating = town->ratings[c->index] + debt;
		const bool serving = companies.active.Test(c->index);
		const int aim = PeepRatingAim(town, c->index, companies);
		const int step = serving || rating > aim ? RATING_MONTHLY_STEP : RATING_GROWTH_UP_STEP;
		const int moved = rating < aim ? std::min(rating + step, aim) : std::max(rating - step, aim);
		town->ratings[c->index] = static_cast<int16_t>(std::clamp(moved - debt, RATING_MINIMUM, RATING_MAXIMUM));
	}
}

/** Whether @p town lists @p company's rating and it reads Outstanding, which earns the company's stations there the statue bonus. */
bool IsPeepRatingOutstanding(const Town *town, CompanyID company)
{
	return town->have_ratings.Test(company) && town->ratings[company] > RATING_EXCELLENT;
}

/** Fade every stranding debt once a peep day, giving the faded part back to the rating, and drop what faded out. */
void FadeStrandingDebts()
{
	if (_cheats.town_rating.value) {
		/* The cheat holds every rating at the top, so nothing is owed. */
		_peep_world.stranding_debts.clear();
		ForgetContainerDebts(std::nullopt, CompanyID::Invalid());
		return;
	}
	/* Changing a debt can drop it from the map. */
	static std::vector<std::pair<std::pair<TownID, CompanyID>, int32_t>> debts;
	debts.assign(_peep_world.stranding_debts.begin(), _peep_world.stranding_debts.end());
	for (const auto &[key, debt] : debts) {
		const int32_t kept = static_cast<int32_t>(debt * STRANDING_DAILY_KEEP / 1024);
		ChangeStrandingDebt(Town::Get(key.first), key.second, (std::abs(kept) < static_cast<int32_t>(MOOD_FORGOTTEN) ? 0 : kept) - debt, true);
	}
}

/**
 * Drop what peeps hold against a company that is gone, and pass the peeps it last carried, its strandings, its part of the town moods and its food on
 * the shelves to @p successor, which took it over, if any, since the successor now runs the service that earned them.
 */
void ForgetPeepCompany(CompanyID company, CompanyID successor)
{
	ForgetCouncilCompany(company, successor);
	ForgetPeepCompanyPowerCredits(company);
	/* Adding to the successor's part can insert into the map, so the gone company's parts are taken out first. */
	static std::vector<std::pair<TownID, CompanyMood>> parts;
	parts.clear();
	for (auto it = _peep_world.company_moods.begin(); it != _peep_world.company_moods.end();) {
		if (it->first.second != company) {
			++it;
			continue;
		}
		parts.emplace_back(it->first.first, it->second);
		it = _peep_world.company_moods.erase(it);
	}
	if (successor != INVALID_OWNER) {
		for (const auto &[town, part] : parts) {
			CompanyMood &to = _peep_world.company_moods[{town, successor}];
			for (uint kind = 0; kind < PEEP_RIDE_KINDS; kind++) AddCapped(to.rides[kind], part.rides[kind]);
			AddCapped(to.food, part.food);
			AddCapped(to.boarded, part.boarded);
			AddCapped(to.boarded_weight, part.boarded_weight);
			AddCapped(to.waited, part.waited);
		}
	}
	HandOverPeepShelves(company, successor);
	for (auto it = _stranded_news.begin(); it != _stranded_news.end();) {
		it = std::get<0>(it->first) == company ? _stranded_news.erase(it) : std::next(it);
	}
	for (auto it = _peep_world.stranding_debts.begin(); it != _peep_world.stranding_debts.end();) {
		it = it->first.second == company ? _peep_world.stranding_debts.erase(it) : std::next(it);
	}
	ForgetContainerDebts(std::nullopt, company);
	ForgetCorridorCompany(company, successor);
	for (Peep &peep : _peep_world.peeps) {
		if (peep.last_carrier == company) peep.last_carrier = successor;
	}
	for (auto it = _peep_world.strandings.begin(); it != _peep_world.strandings.end();) {
		if (it->second.company != company) {
			++it;
		} else if (successor == INVALID_OWNER) {
			it = _peep_world.strandings.erase(it);
		} else {
			it->second.company = successor;
			++it;
		}
	}
}

/** In a merger, @p to took over the rating of @p from with @p town, so @p to also takes the stranding debt that came with that rating. */
void HandOverPeepStrandingDebt(TownID town, CompanyID from, CompanyID to)
{
	HandOverContainerDebts(town, from, to);
	const auto it = _peep_world.stranding_debts.find({town, from});
	if (it == _peep_world.stranding_debts.end()) {
		_peep_world.stranding_debts.erase({town, to});
		return;
	}
	const int32_t debt = it->second;
	_peep_world.stranding_debts[{town, to}] = debt;
}

/** Something set the rating of @p company with @p town outright, so what stranding took from the old rating is not given back. */
void ForgetPeepStrandingDebt(TownID town, CompanyID company)
{
	_peep_world.stranding_debts.erase({town, company});
	ForgetContainerDebts(town, company);
}

/**
 * Fade the rides each town's peeps wanted and got, each company's part of them and the reasons they missed some, once a peep day, and drop what faded out.
 * Returns a digest of the companies' parts and the shopping legs and trips they are measured against, which set their ratings, for the tick's checksum.
 */
uint64_t FadeTownMoods()
{
	const auto fade = [](uint32_t &amount) { amount = static_cast<uint32_t>(static_cast<uint64_t>(amount) * MOOD_DAILY_KEEP / 1024); };
	const auto forgotten = [](uint32_t amount) { return amount < MOOD_FORGOTTEN; };
	const auto faded = [](uint32_t amount) { return amount == 0; };
	uint64_t digest = 0;
	for (auto it = _peep_world.moods.begin(); it != _peep_world.moods.end();) {
		TownMood &mood = it->second;
		std::ranges::for_each(mood.wanted, fade);
		std::ranges::for_each(mood.met, fade);
		fade(mood.shop_rides);
		fade(mood.food_trips);
		fade(mood.goods_meal_rides);
		fade(mood.clinic_rides);
		const bool gone = std::ranges::all_of(mood.wanted, forgotten) && forgotten(mood.shop_rides) && forgotten(mood.food_trips) && forgotten(mood.goods_meal_rides) && forgotten(mood.clinic_rides);
		digest = MixDigest(digest, mood.shop_rides);
		digest = MixDigest(digest, mood.food_trips);
		digest = MixDigest(digest, mood.goods_meal_rides);
		digest = MixDigest(digest, mood.clinic_rides);
		it = gone ? _peep_world.moods.erase(it) : std::next(it);
	}
	for (auto it = _peep_world.company_moods.begin(); it != _peep_world.company_moods.end();) {
		CompanyMood &part = it->second;
		std::ranges::for_each(part.rides, fade);
		fade(part.food);
		fade(part.boarded);
		fade(part.boarded_weight);
		fade(part.waited);
		for (const uint32_t rides : part.rides) digest = MixDigest(digest, rides);
		for (const uint32_t amount : {part.food, part.boarded, part.boarded_weight, part.waited}) digest = MixDigest(digest, amount);
		/* Kept until it fades to nothing, as the town's counts do, so the company that carried a town's last rides reads them while the town wants them. */
		const bool gone = !_peep_world.moods.contains(it->first.first) || (std::ranges::all_of(part.rides, faded) && faded(part.food) && faded(part.boarded));
		it = gone ? _peep_world.company_moods.erase(it) : std::next(it);
	}
	TrimStopWaits();
	/* A reason forgets its places together once their sum fades under a trace, so splitting it by place keeps it as long as one entry did. */
	auto &misses = _peep_world.misses;
	const auto reason_of = [](const PeepMissKey &key) { return std::tuple{std::get<0>(key), std::get<1>(key), std::get<2>(key), std::get<3>(key)}; };
	for (auto run = misses.begin(); run != misses.end();) {
		const auto reason = reason_of(run->first);
		uint64_t sum = 0;
		for (auto it = run; it != misses.end() && reason_of(it->first) == reason; ++it) {
			fade(it->second);
			sum += it->second;
		}
		const bool reason_forgotten = sum < MOOD_FORGOTTEN;
		while (run != misses.end() && reason_of(run->first) == reason) {
			run = reason_forgotten || faded(run->second) ? misses.erase(run) : std::next(run);
		}
	}
	return digest;
}

