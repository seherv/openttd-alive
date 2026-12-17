/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_freight_book.h The book of freight on its way: what each vehicle brings to which buyer and goes to fetch from where (DESIGN.md Freight waits off a line). */

#ifndef PEEPS_PEEP_FREIGHT_BOOK_H
#define PEEPS_PEEP_FREIGHT_BOOK_H

#include "../cargo_type.h"
#include "../company_type.h"
#include "../date_type.h"
#include "../industry_type.h"
#include "../order_type.h"
#include "../station_type.h"
#include "../vehicle_type.h"
#include "../3rdparty/cpp-btree/btree_map.h"

#include <compare>
#include <functional>
#include <span>
#include <string>
#include <utility>
#include <vector>

struct Industry;
struct Order;
struct Station;

/** Who keeps freight at the end of its trip. Saved by value. */
enum class FreightBuyerKind : uint8_t {
	Input,       ///< An industry's input, a store's shelf included.
	DepotTank,   ///< A company's fuel tank at a depot.
	AirportTank, ///< A company's fuel farms at an airport.
	Credit,      ///< A company's power credit at a power station.
	End,
};

/** One buyer of a cargo, the same from every stop that delivers to it. */
struct FreightBuyer {
	FreightBuyerKind kind = FreightBuyerKind::Input;
	CargoType cargo = INVALID_CARGO;
	CompanyID company = CompanyID::Invalid(); ///< Whose tank or credit it is.
	uint32_t place = 0;                       ///< Index of its industry, depot or station.

	auto operator<=>(const FreightBuyer &) const = default;
};

/** Where freight waits to be fetched. Saved by value. */
enum class FreightPoolKind : uint8_t {
	NextHop, ///< At a station, for one next stop.
	AnyHop,  ///< At a station, for any stop.
	Store,   ///< In its producer's own store, which pours into the stop once a vehicle comes for it.
	End,
};

/** One pool of waiting freight that vehicles claim from. */
struct FreightPool {
	FreightPoolKind kind = FreightPoolKind::NextHop;
	CargoType cargo = INVALID_CARGO;
	uint32_t place = 0;                  ///< Index of its station or industry.
	StationID next = StationID::Invalid(); ///< The next stop of #FreightPoolKind::NextHop.

	auto operator<=>(const FreightPool &) const = default;
};

/** One buyer as a stop delivers to it now, in cargo units. */
struct FreightTaker {
	FreightBuyer buyer;
	const Industry *industry = nullptr; ///< Whose door the freight goes through, nullptr for a tank or a credit, which have none.
	uint64_t room = 0;     ///< What it takes now.
	uint64_t own_room = 0; ///< The part a store takes first, for its own shoppers.
	uint64_t need = 0;     ///< What the split between takers weighs it by, under 2^31.
	uint64_t holds = 0;    ///< What it takes when empty.
	bool low = false;      ///< It holds under #TAKER_LOW_DAYS peep days of its need.
	bool running_out = false; ///< A shelf or fuel tank holding under #TAKER_RUNNING_OUT_DAYS peep days of its use. Never a factory, which uses up all it gets.
};

/** A buyer that freight aboard with no room waits for. */
struct FreightShortBuyer {
	FreightBuyer buyer;
	bool further_on = false; ///< Another vehicle will carry it there, so it holds back only vehicles that bring freight to change the same way.

	auto operator<=>(const FreightShortBuyer &) const = default;
};

/** What one vehicle brings and goes to fetch of one freight cargo, in cargo units. Kept while it has any aboard or pickups ahead. */
struct FreightPlan {
	CompanyID company = CompanyID::Invalid();
	bool waiting = false;        ///< Kept in by its call, so it has no shares and claims nothing.
	bool refused = false;        ///< Its last start failed, so until one works its freight holds no buyer for it.
	ScaledTickCounter since = 0; ///< When it was last at a stop, or began to wait.
	std::vector<std::pair<FreightBuyer, uint32_t>> shares; ///< Room set aside for it.
	std::vector<std::pair<FreightPool, uint32_t>> claims;  ///< Freight it goes to fetch.
	std::vector<StationID> fetches;                        ///< The pickups still ahead on the run it was let go for.
	uint32_t short_units = 0;                              ///< Aboard with no room set aside for it.
	std::vector<FreightShortBuyer> short_buyers;           ///< Who can take that.
};

/** Freight of one company aboard with no room set aside, by what its vehicles do. */
struct FreightShort {
	uint64_t out = 0;
	uint64_t waiting = 0;

	auto operator<=>(const FreightShort &) const = default;
};

/** The sums of every plan, which a load works out again. */
struct FreightSums {
	btree::btree_map<FreightBuyer, uint64_t> booked; ///< Every company's shares.
	btree::btree_map<std::pair<FreightShortBuyer, CompanyID>, FreightShort> shorts;
	btree::btree_map<FreightPool, uint64_t> claimed;

	/** Add @p plan up, or take it off. A sum that comes to 0 goes. */
	void Count(const FreightPlan &plan, bool add);
};

/** Every vehicle's plan for each freight cargo. */
struct FreightBook {
	btree::btree_map<std::pair<VehicleID, CargoType>, FreightPlan> plans;
	btree::btree_map<std::pair<StationID, CargoType>, ScaledTickCounter> last_run; ///< When a vehicle last fetched a cargo from a station, for a peep day.
	FreightSums sums;

	const FreightPlan *Find(VehicleID vehicle, CargoType cargo) const;
	void Set(VehicleID vehicle, CargoType cargo, FreightPlan &&plan);
	void Drop(VehicleID vehicle, CargoType cargo);
	void Drop(VehicleID vehicle);
	/** Give the plans of @p from to @p to. */
	void Move(VehicleID from, VehicleID to);
};

/** What one lap of a vehicle's orders carries with the room and freight left to it, in cargo units. */
struct FreightDraft {
	uint aboard = 0;       ///< Of its freight aboard, what gets off on the lap.
	uint fetched = 0;      ///< What it fetches and gets off.
	uint supply = 0;       ///< What waits at its pickups that no other vehicle claims.
	bool claimed = false;  ///< Some waits there that others claim.
	bool low = false;      ///< Some of it can go to a low buyer, or gets off where no buyer's need is known.
	bool idle_day = false; ///< It fetches from a pickup nothing was fetched from for a peep day.
	bool running_out = false; ///< Some of it goes to a buyer about to run out.

	std::vector<uint64_t> placed; ///< Set aside at each taker of the lap.
	std::vector<std::pair<FreightPool, uint32_t>> claims;
	std::vector<StationID> stops; ///< The pickups it fetches from.
	std::vector<StationID> drop_stops; ///< Where it gets some off.
	std::vector<StationID> hubs;       ///< Where some gets off for another vehicle to carry on.
	std::vector<std::pair<StationID, uint32_t>> past_room; ///< By where it was loaded, what rides to takers further on past their room.

	uint Total() const { return this->aboard + this->fetched; }
};

/** A stop that freight can reach by other vehicles, and the stop it is set down at for them. */
struct OnwardStop {
	StationID hub;
	StationID station;
};

/** How freight loaded elsewhere gets off at a stop. */
enum class FreightSetDown : uint8_t {
	None,
	GoesOn, ///< Another vehicle carries it on from there.
	Taken,  ///< Somebody there takes it, or any amount gets off there.
};

/** One vehicle's next lap for one freight cargo: the stops ahead with their buyers and waiting freight, less what the book set aside for others. */
class FreightLap {
public:
	/** The lap of @p v that fetches @p cargo at @p fetches only. */
	FreightLap(const Vehicle *v, CargoType cargo, std::span<const StationID> fetches);

	/** Work the lap out with the doors as #ShutDoors left them, all open before. */
	FreightDraft Draft() const;
	/** Shut each taker's door that is shut when the vehicle gets there by @p arrival, and return the type of the first with room behind it. */
	IndustryType ShutDoors(const std::function<StateTicks(StationID)> &arrival);
	/** A full load: the vehicle's space, less under a ship's depth cap or when its buyers never hold that much. */
	uint Full() const;
	/** What it can still load at @p station past what it has aboard, UINT_MAX with no cap. */
	uint ToLoadAt(StationID station) const;
	/** Whether none of its freight has anybody to take it: at a stop other than where it is loaded, or further on by another vehicle. */
	bool NobodyBuys() const;
	/** Whether anybody takes freight loaded at @p from, with room now or not. */
	bool HasOutlet(StationID from) const;
	/** How freight loaded at another stop gets off at @p here under @p row. */
	FreightSetDown SetDownAt(const Station *here, const Order &row) const;
	uint Aboard() const { return this->aboard; }
	/** Whether it has nothing aboard, not even freight its stop is still taking off. */
	bool IsEmpty() const { return this->aboard == 0 && this->leaving.empty(); }
	uint Capacity() const { return this->capacity; }

	/** Fill @p plan for a vehicle let go, or on its way. */
	void PlanOut(FreightPlan &plan) const { this->PlanOut(plan, this->Draft()); }
	void PlanOut(FreightPlan &plan, const FreightDraft &draft) const;
	/** Fill @p plan for a vehicle that waits: no share, so its freight never blocks another vehicle with freight aboard. */
	void PlanWaiting(FreightPlan &plan) const;

private:
	struct Taker : FreightTaker {
		uint64_t own_left = 0;   ///< Of #own_room, what no other vehicle fills.
		uint64_t for_aboard = 0; ///< Room left for freight already aboard.
		uint64_t for_fetch = 0;  ///< Room left for freight yet to fetch.
		bool open = true;
	};
	struct Drop {
		uint position; ///< Rows past the one the vehicle is at.
		StationID station;
		std::vector<size_t> takers; ///< In #takers, none where any amount gets off: a transfer, houses or an unload order with no taker.
	};
	struct Pickup {
		uint position;
		StationID station;
		uint most; ///< What a ship loading there takes under its depth cap.
		bool idle_day;
		std::vector<std::pair<FreightPool, uint64_t>> pools; ///< Less what others claim.
		bool claimed = false; ///< Others claim some.
	};
	/** Freight aboard that came from one stop for one destination. */
	struct Batch {
		StationID from;
		StationID to;
		uint units;
		bool goes_on = false; ///< It gets off at a stop of the vehicle for another one to carry on.
	};
	/** Freight on the vehicle until it passes #until, in rows as #Drop::position. */
	struct Carried {
		uint until;
		uint64_t units;
	};
	/** Who takes freight loaded at one stop past the lap's own takers, once other vehicles carry it on from where it is set down. */
	struct Onward {
		StationID from;
		std::vector<OnwardStop> stops; ///< Every stop it can go on to, with a taker or not.
		std::vector<StationID> hubs; ///< The vehicle's own stops it changes at to reach a taker.
		std::vector<size_t> takers;  ///< In #takers, without those the lap's own drops have.
		bool any_amount = false;     ///< Somebody further on takes any amount.
		uint64_t waiting = 0;        ///< What waits at the hubs for them that no other vehicle claims.
	};

	const Vehicle *v;
	CargoType cargo;
	uint length = 0; ///< Rows of the order list.
	uint capacity = 0;
	uint aboard = 0;
	uint depth_room = UINT_MAX; ///< A ship's units left under its depth cap while it loads.
	bool waits = false;
	std::vector<Taker> takers;
	std::vector<StationID> set_downs; ///< The stops that let the cargo off, with a taker or not.
	std::vector<Drop> drops;
	std::vector<Pickup> pickups;
	std::vector<Batch> batches;
	std::vector<Batch> leaving; ///< What its stop still has to take off for another vehicle, not part of #aboard.
	std::vector<Onward> onwards; ///< For each stop its freight aboard or its pickups come from, and the one it loads at.

	void AddBatches();
	void AddDrop(const Station *st, uint position, OrderUnloadType unload, const FreightPlan *own);
	size_t AddTaker(const FreightTaker &found, bool further_on, const FreightPlan *own);
	void AddPickup(const Station *st, uint position, const FreightPlan *own, std::vector<IndustryID> &stores_seen);

	bool HasDrop(StationID from) const;
	bool TakesAnyAmount(StationID from, const Onward *onward) const;
	void AddOnward(StationID from, size_t lap_takers, const FreightPlan *own);
	std::vector<OnwardStop> OnwardStops(StationID from) const;
	const Onward *OnwardFrom(StationID from) const;
	uint64_t OnwardRoom(const Onward &onward, bool fetch, const FreightDraft &draft) const;
	bool RidesPast(const Batch &batch) const;
	bool GoesOn(const Batch &batch) const;
	const Onward *OnwardOf(const Batch &batch) const { return batch.goes_on ? this->OnwardFrom(batch.from) : nullptr; }
	bool IsBound(const Batch &batch) const;
	std::vector<StationID> GivingStops() const;
	uint64_t Place(std::span<const size_t> takers, uint64_t units, bool fetch, FreightDraft &draft) const;
	uint64_t PlaceAlong(size_t first, uint after, StationID from, uint64_t units, bool fetch, FreightDraft &draft, std::vector<Carried> &carried) const;
	uint64_t PlaceFurtherOn(const Onward *onward, uint64_t units, bool fetch, FreightDraft &draft) const;
	uint64_t PlaceAtHubs(const Onward *onward, uint64_t units, bool fetch, FreightDraft &draft, std::vector<Carried> &carried) const;
	void PlaceAboard(FreightDraft &draft, std::vector<Carried> &carried) const;
	std::vector<FreightShortBuyer> BuyersAboard() const;
};

/** Whether a freight vehicle runs for its freight now. */
enum class FreightStance : uint8_t {
	Out,   ///< Running, or standing at a stop on its run.
	Waits, ///< Kept in by its call, in a depot, on its way to one or at a stop.
	Off,   ///< Stopped by its owner or wrecked, so it brings nothing.
};

/** Whether @p cargo follows industry needs, rather than the towns passengers and mail belong to. */
bool IsFreightCargo(CargoType cargo);
/** Whether @p order stops at a station, rather than pass it as a via. */
bool IsCallOrder(const Order &order);
/** The freight cargoes @p v has room for, each once. */
std::vector<CargoType> FreightCargoesOf(const Vehicle *v);
/** The stops @p v loads @p cargo at, each once, without @p passed. */
std::vector<StationID> FreightPickups(const Vehicle *v, CargoType cargo, StationID passed = StationID::Invalid());
/** Whether @p cargo comes from @p st under @p order: some waits there, or a producer brings it. An order allows loading at every stop, so it says nothing. */
bool StopGivesFreight(const Station *st, const Order &order, CargoType cargo);
/** Whether @p v has waited a peep day with @p cargo aboard. */
bool FreightWaitedDay(const Vehicle *v, CargoType cargo);
/** What @p front, loading @p cargo at its stop, can still load past what it has aboard, UINT_MAX with no cap. */
uint FreightLoadRoom(const Vehicle *front, CargoType cargo);
/** Whether anybody on the way of @p front takes @p cargo loaded at the stop it stands at, with room now or not. */
bool FreightHasOutlet(const Vehicle *front, CargoType cargo);

/* Writers, from the game loop only. */
/** Plan the run @p v was let go for: room for its freight and a claim on what it goes to fetch. It leaves @p passed without loading. */
void PlanFreightRun(const Vehicle *v, StationID passed = StationID::Invalid());
/** Write the plans of @p v again by what it has aboard and does now. At a stop their age starts over. */
void UpdateFreightPlans(const Vehicle *v);
/** @p v could not start from the depot it waits in. */
void OnFreightStartRefused(const Vehicle *v);
void OnFreightVehicleLoaded(const Vehicle *front, CargoType cargo);
/** @p v leaves the stop it is at, so it fetches nothing more there. */
void OnFreightVehicleLeaves(const Vehicle *v);
/** @p to leads the vehicle @p from led, and takes over its plans. */
void OnFreightVehicleReplaced(VehicleID from, VehicleID to);
void OnFreightVehicleDeleted(VehicleID vehicle);
void OnTick_FreightBook();

/** What in the book disagrees with the vehicles or with its own sums, for peeps_check. */
std::vector<std::string> FreightBookBreaks();
/** The plans of @p v as text, one a line, for the test commands. */
std::vector<std::string> FreightPlanLines(const Vehicle *v);

#endif /* PEEPS_PEEP_FREIGHT_BOOK_H */
