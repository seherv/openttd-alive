/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file economy_func.h Functions related to the economy. */

#ifndef ECONOMY_FUNC_H
#define ECONOMY_FUNC_H

#include "economy_type.h"
#include "station_type.h"
#include "cargo_type.h"
#include "vehicle_type.h"
#include "company_type.h"
#include "source_type.h"
#include "station_container.h"
#include "core/typed_container.hpp"
#include "date_type.h"

#include <optional>
#include <utility>
#include <vector>

struct FreightTaker;
struct Industry;

void ResetPriceBaseMultipliers();
void SetPriceBaseMultiplier(Price price, int factor);

extern const EnumIndexArray<ScoreInfo, ScoreID, ScoreID::End> _score_info;
extern TypedIndexContainer<std::array<EnumIndexArray<int64_t, ScoreID, ScoreID::End>, MAX_COMPANIES>, CompanyID> _score_part;
extern Economy _economy;
/** Prices and also the fractional part. */
extern Prices _price;

extern CargoScaler _town_cargo_scaler;

int UpdateCompanyRatingAndValue(Company *c, bool update);
void StartupIndustryDailyChanges(bool init_counter);

Money GetTransportedGoodsIncome(uint num_pieces, uint dist, uint16_t transit_periods, CargoType cargo_type);
uint ScaleLoadAmount(const struct Engine *e, CargoType cargo, uint load_amount);
/* MoveGoodsToStation returns 0 when several stops each bank a share under a unit, so it cannot tell whether any stop took the cargo. */
bool StationTakesGoods(const Station *st, CargoType cargo, Owner exclusivity, Source source);
bool AnyStationTakesGoods(CargoType cargo, const StationList &all_stations, Owner exclusivity, Source source);
/* A producer store's pour passes paced false, so the stop's arrivals keep measuring the hourly flow. */
uint MoveGoodsToStation(CargoType cargo, uint amount, Source source, const StationList &all_stations, Owner exclusivity = INVALID_OWNER, bool paced = true);
uint8_t StationCargoWant(const Station *st, CargoType cargo);
/** Whether @p front sets its freight out at any hour, a train in the yard, a ship on the quay, a plane on the apron, so no door is shut to it (DESIGN.md Receiving hours). */
bool VehicleDropsInYard(const Vehicle *front);
uint DeliverGoodsToIndustry(const Station *st, CargoType cargo_type, uint num_pieces, IndustryID source, CompanyID company, bool yard = false, uint *filled = nullptr);
/** What a delivery at a stop gave each taker: the industries, and the company's tanks or credits, of which the top-up past their targets. */
struct StopSplit {
	uint industries = 0;
	uint tanked = 0;
	uint topped = 0;
};
/**
 * Split a delivery at a stop (DESIGN.md Where a need goes, Stop order): stores take their own room, then the industries and the company's tanks or
 * credits by need up to their targets, then evenly, then the tanks or credits fill up with the rest. Houses get what is left.
 */
StopSplit SplitAtStop(const Station *st, CargoType cargo_type, uint num_pieces, IndustryID source, CompanyID company, bool yard, uint64_t &tanked_litres, uint64_t &credited_wh);
uint StationCargoRoom(const Station *st, CargoType cargo, CompanyID company, const Vehicle *arriving, StateTicks at, bool yard);
/** A taker of @p cargo at @p st with room whose door is shut at @p at, or nullptr. Such a taker takes the freight once it opens. */
const Industry *StationShutTaker(const Station *st, CargoType cargo, StateTicks at);
/** Who keeps @p cargo of @p company delivered at @p st, with room for it now or not: the industries near it, then the company's tanks and power credits. */
std::vector<FreightTaker> StationFreightTakers(const Station *st, CargoType cargo, CompanyID company);

void PrepareUnload(Vehicle *front_v);
/** Stage for delivery the freight @p front kept aboard at its stop that the takers there have room for now, so it never leaves with freight the stop takes. */
bool UnloadKeptFreight(Vehicle *front);
/** Stage for transfer what ship @p front keeps aboard past its load cap, so it never leaves deeper than its way ahead allows. After an order edit it works the cap out again first. */
bool KeepShipUnderLoadCap(Vehicle *front);
/** Whether @p front, done unloading at its stop, may let every rider aboard off there, which a "no unload" order does not. */
bool RidersMayGetOff(const Vehicle *front);
/** Stage off the riders kept aboard @p front once its doors are shut for a wait: a night wait at its terminus that began after its arrival, or a wait at a stop with nobody aboard to drive it. */
bool PutOffRiders(Vehicle *front);
/** Open the doors of @p front, about to leave a stop, that were shut while it had nobody aboard, unless its line keeps them shut. Starts another loading round, so riders board before it leaves. */
bool OpenDoorsForCrew(Vehicle *front);
/** The shut door a vehicle at a stop waits at with freight for it aboard, and when it opens. */
struct DoorWait {
	const Industry *taker;
	StateTicks opens;
};
/** Whether @p front stays at its stop for a taker whose door is shut by the hour, to unload when it opens, and which door. */
std::optional<DoorWait> VehicleDoorWait(const Vehicle *front);
/** Make the freight @p front still holds bound for the stop it leaves look for another taker from its next stop, as refused freight does. */
void UndirectBoundHere(Vehicle *front);
void AnnounceService(Vehicle *front);
/** Write the links the orders of @p front make, at its full capacity. The refresher plans with refit_cap, which only a stop sets, so this run borrows it. */
void RefreshLinksAtFullCapacity(Vehicle *front);
void AnnounceSharedService(Vehicle *v);

/** Holds announcements while a command edits orders in several steps, so a half-written list announces no stop or link, then announces each held vehicle once. */
struct AnnounceHold {
	AnnounceHold();
	~AnnounceHold();
	AnnounceHold(const AnnounceHold &) = delete;
	AnnounceHold &operator=(const AnnounceHold &) = delete;
};
void LoadUnloadStation(Station *st);

Money GetPrice(Price index, uint cost_factor, const struct GRFFile *grf_file, int shift = 0);

void InitializeEconomy();
uint DifficultyCostEighths(uint level);
void RecomputePrices();
bool AddInflation(bool check_year = true);

/**
 * Is the economy in recession?
 * @return \c True if economy is in recession, \c false otherwise.
 */
inline bool EconomyIsInRecession()
{
	return _economy.fluct <= 0;
}

uint ScaleQuantity(uint amount, int scale_factor, bool allow_trunc = false);
uint ScaleQuantity(uint amount, int cf, int fine, bool allow_trunc = false);

int PercentageToScaleQuantityFactor(uint percentage);

void UpdateCargoScalers();

void PostAcquireCompany(Company *c);

#endif /* ECONOMY_FUNC_H */
