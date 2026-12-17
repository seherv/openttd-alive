/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_crewboat.h Crew boats: free company ships the game sails from a ship depot to a crew dock, out to an offshore platform and back (DESIGN.md Sea industries). */

#ifndef PEEPS_PEEP_CREWBOAT_H
#define PEEPS_PEEP_CREWBOAT_H

#include "../cargo_type.h"
#include "../company_type.h"
#include "../engine_type.h"
#include "../industry_type.h"
#include "../station_type.h"
#include "../tile_type.h"
#include "../vehicle_type.h"
#include "../3rdparty/cpp-btree/btree_map.h"
#include "peep_companyship.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

struct Ship;
struct Industry;

/** The legs of a crew boat's run, in order. */
enum class PeepCrewBoatLeg : uint8_t {
	ToDock,     ///< From its depot to the crew dock, where the crew starting a stay board.
	ToPlatform, ///< Out to the platform's dock, where those crew get off and the crew ending a stay board.
	BackToDock, ///< Back to the crew dock, where the leavers get off.
	ToDepot,    ///< Back into its depot, where it ends.
	End,
};

/** A crew boat out on its run, by its vehicle index. It exists only while it sails. */
struct PeepCrewBoat {
	IndustryID platform = IndustryID::Invalid();
	StationID dock = StationID::Invalid(); ///< The company's crew dock.
	TileIndex depot = INVALID_TILE;        ///< North tile of the ship depot it came out of and goes back into.
	PeepCrewBoatLeg leg = PeepCrewBoatLeg::ToDock;
	uint16_t halt = 0;                     ///< Ticks it still lies at the stop of the leg it just ended, 0 while it sails.
	std::vector<uint32_t> riders;          ///< Peeps aboard, in the order they boarded.
	bool gone = false;                     ///< Its run ended, so its next tick deletes it.
};

/** Where a platform's crew boats come from: the nearest ship depot in reach and its company's crew dock. */
struct PeepCrewBoatBase {
	TileIndex depot = INVALID_TILE;
	CompanyID owner = CompanyID::Invalid();
	StationID dock = StationID::Invalid();
};

/** Where a fish farm's workboat is in its day (DESIGN.md Sea industries, Fish farms). */
enum class PeepWorkboatLeg : uint8_t {
	Ashore, ///< Lies at the landing by the shore base, the crew there boarding at #WORKBOAT_OUT_MINUTE.
	Out,    ///< Takes the crew out to the pens.
	Return, ///< Back to the landing after dropping them, or with the crew it could not take out.
	Fetch,  ///< Out to the pens again to take the crew off at the day's end.
	Home,   ///< Brings the crew back to the landing.
	End,
};

/** A fish farm's workboat, by its farm. It belongs to the farm and no company, and lies at the landing beside the farm's shore base between trips. */
struct PeepWorkboat {
	VehicleID vehicle = VehicleID::Invalid();
	PeepWorkboatLeg leg = PeepWorkboatLeg::Ashore;
	uint16_t halt = 0;                     ///< Ticks it still lies at the pens, or ashore after a morning with no way out, 0 elsewhere.
	std::vector<uint32_t> riders;          ///< Crew aboard, by index.
	std::vector<uint32_t> at_pens;         ///< Crew it dropped at the pens today, by index.
	uint32_t out = 0;                      ///< Crew it dropped at the pens since it was built.
	uint32_t back = 0;                     ///< Crew off the pens since it was built: landed by it, brought in by a standby vessel or gone.
	uint16_t last_out = UINT16_MAX;        ///< Minute of the day of its last drop at the pens, UINT16_MAX before the first.
	uint16_t last_back = UINT16_MAX;       ///< Minute of the day of its last landing ashore, UINT16_MAX before the first.
};

/** #PeepPlatform::hungry_from of a platform with food aboard. */
static constexpr uint32_t PEEP_PLATFORM_FED = UINT32_MAX;
/** #PeepPlatform::field of a field whose wells give full output. */
static constexpr uint16_t PEEP_PLATFORM_FIELD_ONE = 10000;

/** What a platform's drilling did at its last midnight, which moves its field (DESIGN.md One demand rule, Platform field). The values are saved. */
enum class PeepDrill : uint8_t {
	Short = 0, ///< Its stock lacked the day's burn, so the field falls.
	Full = 1,  ///< A full day's burn, so the field rises.
	Part = 2,  ///< Part of a day's burn, or none while its oil is not all asked for, so the field holds.
};

/**
 * An offshore platform's crew rota (DESIGN.md Sea industries, Round 2): two crews for each berth, one aboard for 14 days while the other is off. Slot s
 * holds berth s / 2, crew s % 2, and each berth's 28-day cycle starts berth * 14 / 24 days later than the one before, so a few change on each boat run.
 */
struct PeepPlatform {
	std::vector<uint32_t> slots;           ///< The peep in each slot, #PEEP_NONE while it is open.
	StationID dock = StationID::Invalid(); ///< The crew dock of its base as of midnight, invalid with no base in reach.
	CompanyID owner = CompanyID::Invalid(); ///< The company owning #dock as of midnight.
	uint32_t boarded = 0;                  ///< Crew a boat put on the platform since it opened.
	uint32_t left = 0;                     ///< Crew a boat took off it since it opened.
	uint32_t food_owed = 0;                ///< Grams the crew ate short of a whole unit of food, taken with the next.
	uint32_t hungry_from = PEEP_PLATFORM_FED; ///< The peep day its food ran out, or #PEEP_PLATFORM_FED while it has some.
	uint16_t field = PEEP_PLATFORM_FIELD_ONE; ///< Share of full oil output its wells give, in parts of #PEEP_PLATFORM_FIELD_ONE.
	PeepDrill drill = PeepDrill::Full;     ///< What the drilling did at the last midnight.
};

/** Where a platform crew member stands in its rota today. */
struct PeepPlatformDuty {
	IndustryID platform = IndustryID::Invalid();
	TileIndex crew_tile = INVALID_TILE;
	StationID dock = StationID::Invalid();
	bool on_duty = false;
	uint days_off = 0; ///< Days since its stay ended, 0 on the change day.
};

/** Where one of an offshore site's crew is between the shore and their work out at sea. */
enum class PeepSeaStage : uint8_t {
	Ashore,    ///< At home, or on the way between it and the shore.
	WaitsOut,  ///< At the crew dock or the shore base, for the boat out.
	SailsOut,
	AtSea,     ///< At work on the platform or at the pens.
	WaitsHome, ///< Still out there once their stay is over, for the boat home.
	SailsHome,
};

/** Whose boat takes someone between the shore and their work at sea. */
enum class PeepSeaBoat : uint8_t {
	None,
	CrewBoat, ///< A company's, out to a platform.
	Workboat, ///< A fish farm's own, out to its pens.
};

/** One of an offshore platform's or a fish farm's crew, for the windows that show people (docs/ui/people-follow.md). */
struct PeepSeaCrew {
	PeepSeaStage stage = PeepSeaStage::Ashore;
	PeepSeaBoat boat = PeepSeaBoat::None;
	TileIndex shore = INVALID_TILE;          ///< Where the boat takes them on and lands them, invalid while a platform has no dock in reach.
	TileIndex site = INVALID_TILE;           ///< Where the boat puts them off at sea.
	std::optional<ScaledTickCounter> leaves; ///< At sea, the day a platform crew's stay ends, or when the workboat takes a farm's crew off the pens.

	/** Whether they are aboard the boat or wait for it. */
	bool TakesBoat() const { return this->stage != PeepSeaStage::Ashore && this->stage != PeepSeaStage::AtSea; }
	bool Sails() const { return this->stage == PeepSeaStage::SailsOut || this->stage == PeepSeaStage::SailsHome; }
	bool Homeward() const { return this->stage == PeepSeaStage::WaitsHome || this->stage == PeepSeaStage::SailsHome; }
};

EngineID PeepCrewBoatEngine();
std::optional<PeepCrewBoatBase> FindPeepCrewBoatBase(const Industry *platform);
VehicleID SpawnPeepCrewBoat(const Industry *platform, const PeepCrewBoatBase &base, std::string &error);
PeepCompanyShipAction StepPeepCrewBoat(Ship *v);
void OnPeepCrewBoatEnteredDepot(Ship *v);
void OnPeepCrewBoatMoored(Ship *v);
void OnPeepCrewBoatNoPath(Ship *v);
void OnPeepCrewBoatDeleted(VehicleID id);
void ForgetCrewBoatRider(uint32_t index);
void DeleteCompanyCrewBoats(CompanyID company);
const PeepCrewBoat *GetPeepCrewBoat(VehicleID id);
uint PeepCrewBoatsOut(IndustryID platform);
uint64_t PeepCrewBoatsDigest();
void AfterLoadPeepCrewBoats();

std::optional<PeepPlatformDuty> PeepPlatformDutyOf(uint32_t index);
std::optional<PeepPlatformDuty> PeepPlatformDutyOf(uint32_t index, uint64_t day);
std::optional<PeepSeaCrew> PeepSeaCrewOf(uint32_t index);
std::span<const uint32_t> PeepSeaCrewAboard(VehicleID vehicle);
std::vector<uint32_t> PeepSeaCrewWaitingAt(const Station *st);
bool OnPeepCrewBoat(uint32_t index);
uint PeepPlatformAboard(IndustryID platform);
uint PeepPlatformHired(IndustryID platform);
uint PeepPlatformEmptyOnDuty(IndustryID platform);

/** Which way a platform's field output moves (DESIGN.md Sea industries, Round 8). */
enum class PeepPlatformTrend : uint8_t {
	Full,    ///< At full output, with drilling or none needed yet.
	Rising,  ///< Below full, with drilling.
	Holding, ///< Below full, drilling only for the oil asked, so it neither rises nor falls.
	Falling, ///< Falling with no drilling.
	Floor,   ///< At the floor it falls to with no drilling.
};
CargoType PeepPlatformDrillingCargo();
PeepPlatformTrend PeepPlatformFieldTrend(IndustryID platform);
uint PeepPlatformField(IndustryID platform);
bool SetPeepPlatformField(IndustryID platform, uint16_t field);
const PeepPlatform *GetPeepPlatform(IndustryID platform);
TileIndex PeepCrewDockTile(const Station *dock);
bool PeepDockOnWaterOf(const Station *st, TileIndex from);

TileIndex PeepFishFarmBaseTile(const Industry *farm);
TileIndex PeepFishFarmLandingTile(const Industry *farm);
bool PeepWorkboatReaches(const Industry *farm);
bool IsPeepWorkboatJob(TileIndex work);
ScaledTickCounter NextWorkboatDeparture(ScaledTickCounter now);
bool PeepOnWorkboatShift(uint32_t index);
std::optional<PeepSeaCrew> PeepWorkboatCrewOf(uint32_t index);
void WakeWorkboatShiftLater(uint32_t index);
void ForgetWorkboatRider(uint32_t index);
void RemovePeepWorkboat(IndustryID farm);
PeepCompanyShipAction StepPeepWorkboat(Ship *v);
void OnPeepWorkboatMoored(Ship *v);
void OnPeepWorkboatNoPath(Ship *v);
void OnPeepWorkboatDeleted(VehicleID id);
void StepPeepWorkboats();
const PeepWorkboat *GetPeepWorkboat(IndustryID farm);
uint64_t PeepWorkboatsDigest();
void AfterLoadPeepWorkboats();
void CountPeepPlatformAboardByHome(btree::btree_map<TileIndex, uint> &aboard);
void DispatchPeepCrewBoats();

#endif /* PEEPS_PEEP_CREWBOAT_H */
