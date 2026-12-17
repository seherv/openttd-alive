/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_crewboat.cpp Crew boats: free company ships the game sails from a ship depot to a crew dock, out to an offshore platform and back (DESIGN.md Sea industries). */

#include "../stdafx.h"
#include "peep_crewboat.h"
#include "peep_companyship.h"
#include "peep_internal.h"
#include "../cargotype.h"
#include "../company_base.h"
#include "../depot_base.h"
#include "../depot_map.h"
#include "../engine_base.h"
#include "../engine_override.h"
#include "../industry.h"
#include "../newgrf.h"
#include "../ship.h"
#include "../ship_depth.h"
#include "../station_base.h"
#include "../vehicle_func.h"
#include "../water_map.h"
#include "../window_func.h"
#include "../debug.h"
#include "../sl/saveload_common.h"

#include "../safeguards.h"

/** The ship set's local id of the crew transfer vessel: never on sale, so only the game builds it. */
static constexpr uint16_t CREW_BOAT_LOCAL_ID = 29;
/** How far from a platform a ship depot sends its crew boats, in Manhattan tiles, about an hour's sail (DESIGN.md Sea industries, Ride time on our map). */
static constexpr uint CREW_BOAT_REACH_TILES = 64;
/** How long a crew boat lies at each stop, so walkers late by a little still board. */
static constexpr uint16_t CREW_BOAT_HALT_TICKS = 10 * PEEP_TICKS_PER_MINUTE;

/** Days of a berth's rota cycle, and of each crew's stay aboard within it (DESIGN.md Sea industries, Round 2). */
static constexpr uint ROTA_CYCLE_DAYS = 28;
static constexpr uint ROTA_STAY_DAYS = 14;
/** When a boat sails out for the day's change, and the latest it waits at the crew dock for joiners still on their way. */
static constexpr uint CREW_BOAT_OUT_MINUTE = 9 * 60;
static constexpr uint CREW_BOAT_WAIT_UNTIL_MINUTE = 11 * 60;
/** A run still out at this minute is stuck, say behind a stopped ship on its berth, so it retires and frees its platform for the next. */
static constexpr uint CREW_BOAT_LATE_MINUTE = 20 * 60;

EngineID PeepCrewBoatEngine()
{
	/* A boat with no seat could change nobody, yet would sail each day. */
	return PeepShipSetEngine(CREW_BOAT_LOCAL_ID, 1);
}

static PeepCrewBoat *FindBoat(VehicleID id)
{
	auto it = _peep_world.crew_boats.find(id);
	return it == _peep_world.crew_boats.end() ? nullptr : &it->second;
}

const PeepCrewBoat *GetPeepCrewBoat(VehicleID id)
{
	return FindBoat(id);
}

uint PeepCrewBoatsOut(IndustryID platform)
{
	return static_cast<uint>(std::ranges::count_if(_peep_world.crew_boats, [platform](const auto &entry) { return entry.second.platform == platform && !entry.second.gone; }));
}

/** Whether @p st is a dock a crew boat can lie at. */
static bool IsCrewBoatDock(const Station *st)
{
	return st != nullptr && st->facilities.Test(StationFacility::Dock) && st->docking_station.tile != INVALID_TILE;
}

/** The tile crew wait on at crew dock @p dock: its lowest land or quay tile, since its sign can stand on a tile no longer part of it. */
TileIndex PeepCrewDockTile(const Station *dock)
{
	for (const TileIndex tile : dock->ship_station) {
		if (IsDockTile(tile) && GetStationIndex(tile) == dock->index && !IsDockWaterPart(tile)) return tile;
	}
	return dock->xy;
}

/** Whether @p tile is a tile of crew dock @p dock, so crew who walked to its wait tile still count after the dock was rebuilt. */
static bool IsCrewDockTile(TileIndex tile, const Station *dock)
{
	return IsValidTile(tile) && IsTileType(tile, TileType::Station) && GetStationIndex(tile) == dock->index;
}

/** Whether a docking tile of @p st lies on the water of @p from, so a boat there can moor at it. */
bool PeepDockOnWaterOf(const Station *st, TileIndex from)
{
	const uint8_t need = ShipEngineDepthNeed(PeepCrewBoatEngine());
	for (const TileIndex tile : st->docking_station) {
		if (IsDockingTile(tile) && IsShipDestinationTile(tile, st->index) && TilesShareWater(from, tile, need)) return true;
	}
	return false;
}

/** The shore base of fish farm @p farm, its one tile on land, where its crew comes to work, or INVALID_TILE. */
TileIndex PeepFishFarmBaseTile(const Industry *farm)
{
	for (const TileIndex tile : farm->location) {
		if (farm->TileBelongsToIndustry(tile) && !IsTileOnWater(tile)) return tile;
	}
	return INVALID_TILE;
}

/**
 * The open water beside the shore base of fish farm @p farm where its workboat lies to take the crew on and off, or INVALID_TILE. Of several, the one
 * nearest the pens' dock, then the lowest index.
 */
TileIndex PeepFishFarmLandingTile(const Industry *farm)
{
	const TileIndex base = PeepFishFarmBaseTile(farm);
	if (base == INVALID_TILE || farm->neutral_station == nullptr) return INVALID_TILE;
	TileIndex best = INVALID_TILE;
	uint best_distance = UINT_MAX;
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		const TileIndex tile = TileAddByDiagDir(base, dir);
		if (!IsValidTile(tile) || !IsWaterTile(tile) || !IsTileFlat(tile)) continue;
		const uint distance = DistanceManhattan(tile, farm->neutral_station->xy);
		if (distance < best_distance || (distance == best_distance && tile < best)) {
			best = tile;
			best_distance = distance;
		}
	}
	return best;
}

/** Whether the workboat of fish farm @p farm has a way between the water by its shore base and its pens' dock. */
bool PeepWorkboatReaches(const Industry *farm)
{
	/* A load checks the crews before it links the station back to its industry, so the farm is passed in, not read from it. */
	return farm->neutral_station != nullptr && WorkboatMooringTile(farm->neutral_station, farm, PeepFishFarmLandingTile(farm), false) != INVALID_TILE;
}

/** The dock of @p owner nearest @p to within @p reach tiles on the water of @p from, lowest index on a tie, or invalid. */
static StationID NearestCompanyDock(CompanyID owner, TileIndex to, uint reach, TileIndex from)
{
	StationID best = StationID::Invalid();
	uint best_distance = reach + 1;
	for (const Station *st : Station::Iterate()) {
		if (st->owner != owner || !IsCrewBoatDock(st) || !PeepDockOnWaterOf(st, from)) continue;
		const uint distance = DistanceManhattan(st->xy, to);
		if (distance < best_distance) {
			best = st->index;
			best_distance = distance;
		}
	}
	return best;
}

/**
 * The ship depot nearest @p platform within #CREW_BOAT_REACH_TILES on the water of its dock, whose company has a dock in reach of the platform on that
 * water too, and that dock nearest the platform.
 * A tie goes to the lower depot index, so every client picks the same.
 */
std::optional<PeepCrewBoatBase> FindPeepCrewBoatBase(const Industry *platform)
{
	if (platform->neutral_station == nullptr || PeepCrewBoatEngine() == EngineID::Invalid()) return std::nullopt;
	const TileIndex at = platform->location.tile;
	std::optional<PeepCrewBoatBase> best;
	uint best_distance = CREW_BOAT_REACH_TILES + 1;
	for (const Depot *depot : Depot::Iterate()) {
		if (!IsShipDepotTile(depot->xy)) continue;
		const uint distance = DistanceManhattan(depot->xy, at);
		if (distance >= best_distance) continue;
		const CompanyID owner = GetTileOwner(depot->xy);
		if (!Company::IsValidID(owner) || !PeepDockOnWaterOf(platform->neutral_station, depot->xy)) continue;
		const StationID dock = NearestCompanyDock(owner, at, CREW_BOAT_REACH_TILES, depot->xy);
		if (dock == StationID::Invalid()) continue;
		best = PeepCrewBoatBase{GetShipDepotNorthTile(depot->xy), owner, dock};
		best_distance = distance;
	}
	return best;
}

/** Whether @p boat's crew dock still stands as a dock of @p owner, since a removed station's index goes to the next one built. */
static bool OwnDockStands(const PeepCrewBoat &boat, CompanyID owner)
{
	const Station *st = Station::GetIfValid(boat.dock);
	return IsCrewBoatDock(st) && st->owner == owner;
}

/** Whether @p boat's depot still stands as a ship depot of @p owner, with its north tile where the boat came out. */
static bool OwnDepotStands(const PeepCrewBoat &boat, CompanyID owner)
{
	return IsShipDepotTile(boat.depot) && GetShipDepotNorthTile(boat.depot) == boat.depot && GetTileOwner(boat.depot) == owner;
}

/** The station the leg of @p boat, owned by @p owner, sails to, nullptr on the depot leg or when it is gone. */
static const Station *LegStation(const PeepCrewBoat &boat, CompanyID owner)
{
	switch (boat.leg) {
		case PeepCrewBoatLeg::ToDock:
		case PeepCrewBoatLeg::BackToDock:
			return OwnDockStands(boat, owner) ? Station::Get(boat.dock) : nullptr;
		case PeepCrewBoatLeg::ToPlatform: {
			/* A closed platform's index goes to the next industry built. */
			const Industry *platform = Industry::GetIfValid(boat.platform);
			return platform != nullptr && IsPeepPlatformType(platform->type) && platform->neutral_station != nullptr ? platform->neutral_station : nullptr;
		}
		default: return nullptr;
	}
}

static void SendRidersHome(PeepCrewBoat &boat);

static void Retire(Ship *v, PeepCrewBoat &boat, std::string_view why)
{
	if (boat.gone) return;
	boat.gone = true;
	SendRidersHome(boat);
	Debug(misc, 3, "crewboat,{},gone,{},leg {},tile {},{}", v->index, why, to_underlying(boat.leg), TileX(v->tile), TileY(v->tile));
}

/** Point @p v at the stop of the leg it is on, moving past legs whose stop is gone, or retire it when even its depot is. */
static void AimAtLeg(Ship *v, PeepCrewBoat &boat)
{
	while (boat.leg != PeepCrewBoatLeg::ToDepot) {
		if (boat.leg == PeepCrewBoatLeg::BackToDock && !OwnDockStands(boat, v->owner)) {
			/* Its crew dock went while it was out, so the leavers get off at another dock of its company. */
			const StationID other = NearestCompanyDock(v->owner, v->tile, CREW_BOAT_REACH_TILES, v->tile);
			if (other != StationID::Invalid()) boat.dock = other;
		}
		const Station *st = LegStation(boat, v->owner);
		if (st != nullptr && PeepDockOnWaterOf(st, v->tile)) {
			/* As with any ship's order, the pathfinder takes it to a free berth, or to anchor while none is. */
			v->current_order.MakeGoToStation(st->index);
			v->SetDestTile(st->xy);
			return;
		}
		Debug(misc, 3, "crewboat,{},skip leg {},no stop", v->index, to_underlying(boat.leg));
		boat.leg = static_cast<PeepCrewBoatLeg>(to_underlying(boat.leg) + 1);
	}
	if (!OwnDepotStands(boat, v->owner)) {
		Retire(v, boat, "no depot");
		return;
	}
	v->current_order.MakeGoToDepot(GetDepotIndex(boat.depot), {});
	v->SetDestTile(boat.depot);
}

static PeepPlatform *FindPlatform(IndustryID platform)
{
	auto it = _peep_world.platforms.find(platform);
	return it == _peep_world.platforms.end() ? nullptr : &it->second;
}

const PeepPlatform *GetPeepPlatform(IndustryID platform)
{
	return FindPlatform(platform);
}

/** Whether rota slot @p slot is on its stay aboard on @p day. If not, @p days_off gets the days since that stay ended. */
static bool SlotOnDuty(size_t slot, uint64_t day, uint &days_off)
{
	const uint64_t berth = slot / 2;
	const uint phase = static_cast<uint>((day + berth * ROTA_STAY_DAYS / 24) % ROTA_CYCLE_DAYS);
	const uint shifted = slot % 2 == 0 ? phase : (phase + ROTA_STAY_DAYS) % ROTA_CYCLE_DAYS;
	days_off = shifted < ROTA_STAY_DAYS ? 0 : shifted - ROTA_STAY_DAYS;
	return shifted < ROTA_STAY_DAYS;
}

/**
 * Whether rota slot @p slot of @p platform is aboard on @p day. With no food aboard nobody is, so the crew goes home on the next boat, and @p days_off
 * counts from its stay's end or from when the food ran out, whichever came first.
 */
static bool SlotAboardToday(const PeepPlatform &platform, size_t slot, uint64_t day, uint &days_off)
{
	const bool on_duty = SlotOnDuty(slot, day, days_off);
	if (platform.hungry_from == PEEP_PLATFORM_FED) return on_duty;
	days_off = std::max(days_off, static_cast<uint>(day - std::min<uint64_t>(platform.hungry_from, day)));
	return false;
}

/** The boat peep @p index sails on as platform crew, or nullptr. */
static const PeepCrewBoat *CrewBoatCarrying(uint32_t index)
{
	for (const auto &[id, boat] : _peep_world.crew_boats) {
		if (std::ranges::find(boat.riders, index) != boat.riders.end()) return &boat;
	}
	return nullptr;
}

/** The crew aboard @p vehicle when it is a platform's crew boat or a fish farm's workboat, none for any other. */
std::span<const uint32_t> PeepSeaCrewAboard(VehicleID vehicle)
{
	if (const auto boat = _peep_world.crew_boats.find(vehicle); boat != _peep_world.crew_boats.end()) return boat->second.riders;
	for (const auto &[farm, boat] : _peep_world.workboats) {
		if (boat.vehicle == vehicle) return boat.riders;
	}
	return {};
}

bool OnPeepCrewBoat(uint32_t index)
{
	return CrewBoatCarrying(index) != nullptr;
}

/** Whether @p index is on the platform whose crew work at @p crew_tile, off any boat. */
static bool OnPlatform(uint32_t index, TileIndex crew_tile)
{
	const Peep &peep = _peep_world.peeps[index];
	return peep.state == PeepState::AtWork && peep.purpose == PeepPurpose::Platform && peep.place == crew_tile && !OnPeepCrewBoat(index);
}

std::optional<PeepPlatformDuty> PeepPlatformDutyOf(uint32_t index)
{
	return PeepPlatformDutyOf(index, PeepToday());
}

/** Where platform crew @p index stands in its rota on @p day, today or later, as the rota is now. */
std::optional<PeepPlatformDuty> PeepPlatformDutyOf(uint32_t index, uint64_t day)
{
	const Peep &peep = _peep_world.peeps[index];
	if (peep.work == INVALID_TILE || !IsTileType(peep.work, TileType::Industry)) return std::nullopt;
	const IndustryID id = GetIndustryIndex(peep.work);
	const PeepPlatform *platform = FindPlatform(id);
	if (platform == nullptr || !IsPeepPlatformType(Industry::Get(id)->type)) return std::nullopt;
	/* A dock removed since midnight leaves no dock to go to, even if a new station took its index. */
	const Station *st = Station::GetIfValid(platform->dock);
	const StationID dock = IsCrewBoatDock(st) && st->owner == platform->owner ? platform->dock : StationID::Invalid();
	PeepPlatformDuty duty{id, peep.work, dock};
	/* Hired since midnight, it has no slot until the next, and stays off duty till then. */
	const auto slot = std::ranges::find(platform->slots, index);
	if (slot != platform->slots.end()) duty.on_duty = SlotAboardToday(*platform, slot - platform->slots.begin(), day, duty.days_off);
	return duty;
}

/** Where peep @p index is between the shore and its work at sea, none for anyone with no such job who is on no such boat. */
std::optional<PeepSeaCrew> PeepSeaCrewOf(uint32_t index)
{
	if (const std::optional<PeepSeaCrew> farmer = PeepWorkboatCrewOf(index); farmer.has_value()) return farmer;
	const Peep &peep = _peep_world.peeps[index];
	const PeepCrewBoat *boat = CrewBoatCarrying(index);
	const std::optional<PeepPlatformDuty> duty = PeepPlatformDutyOf(index);
	if (boat == nullptr && !duty.has_value()) return std::nullopt;
	PeepSeaCrew crew;
	crew.boat = PeepSeaBoat::CrewBoat;
	const StationID dock_id = boat != nullptr ? boat->dock : duty->dock;
	if (const Station *dock = Station::GetIfValid(dock_id); dock != nullptr) crew.shore = PeepCrewDockTile(dock);
	const bool on_duty = duty.has_value() && duty->on_duty;
	if (duty.has_value()) {
		crew.site = duty->crew_tile;
	} else if (const PeepCrew *site = PeepIndustryCrew(boat->platform); site != nullptr) {
		crew.site = site->tile;
	}
	if (boat != nullptr) {
		/* A boat that cannot reach its platform brings the crew it took out back to shore. */
		const bool goes_out = on_duty && (boat->leg == PeepCrewBoatLeg::ToDock || boat->leg == PeepCrewBoatLeg::ToPlatform);
		crew.stage = goes_out ? PeepSeaStage::SailsOut : PeepSeaStage::SailsHome;
		return crew;
	}
	if (peep.state != PeepState::AtWork || peep.purpose != PeepPurpose::Platform) return crew;
	if (peep.place != duty->crew_tile) {
		crew.stage = PeepSeaStage::WaitsOut;
		return crew;
	}
	crew.stage = on_duty ? PeepSeaStage::AtSea : PeepSeaStage::WaitsHome;
	if (!on_duty) return crew;
	uint64_t day = PeepToday() + 1;
	while (PeepPlatformDutyOf(index, day)->on_duty) day++;
	crew.leaves = day * PEEP_TICKS_PER_DAY;
	return crew;
}

/* A field with no new wells loses 15% of its output a year, as North Sea fields do, and drilling wins it back three times as fast (default). */
static constexpr uint16_t PLATFORM_FIELD_FALL = 32;
static constexpr uint16_t PLATFORM_FIELD_RISE = 96;
/** The share of full output a field falls to with no drilling: the wells already drilled keep giving half (default). */
static constexpr uint16_t PLATFORM_FIELD_FLOOR = PEEP_PLATFORM_FIELD_ONE / 2;

uint PeepPlatformField(IndustryID platform)
{
	const PeepPlatform *rota = FindPlatform(platform);
	return rota != nullptr ? rota->field : PEEP_PLATFORM_FIELD_ONE;
}

/** Set the field of platform @p platform to @p field, for the peeps_platform test command. Returns whether it has a rota. */
bool SetPeepPlatformField(IndustryID platform, uint16_t field)
{
	PeepPlatform *rota = FindPlatform(platform);
	if (rota == nullptr) return false;
	rota->field = field;
	return true;
}

PeepPlatformTrend PeepPlatformFieldTrend(IndustryID platform)
{
	const PeepPlatform *rota = FindPlatform(platform);
	if (rota == nullptr || (rota->drill != PeepDrill::Short && rota->field == PEEP_PLATFORM_FIELD_ONE)) return PeepPlatformTrend::Full;
	if (rota->drill == PeepDrill::Full) return PeepPlatformTrend::Rising;
	if (rota->drill == PeepDrill::Part) return PeepPlatformTrend::Holding;
	return rota->field > PLATFORM_FIELD_FLOOR ? PeepPlatformTrend::Falling : PeepPlatformTrend::Floor;
}

bool PeepPlatformHungry(IndustryID platform)
{
	const PeepPlatform *rota = FindPlatform(platform);
	return rota != nullptr && rota->hungry_from != PEEP_PLATFORM_FED;
}

uint PeepPlatformAboard(IndustryID platform)
{
	const PeepPlatform *rota = FindPlatform(platform);
	const PeepCrew *crew = PeepIndustryCrew(platform);
	if (rota == nullptr || crew == nullptr) return 0;
	return static_cast<uint>(std::ranges::count_if(rota->slots, [crew](uint32_t index) { return index != PEEP_NONE && OnPlatform(index, crew->tile); }));
}

/** Fills @p aboard with the crew on each home's platform, off any boat, by home, so the home's town does not also feed them. */
void CountPeepPlatformAboardByHome(btree::btree_map<TileIndex, uint> &aboard)
{
	aboard.clear();
	for (const auto &[id, rota] : _peep_world.platforms) {
		const PeepCrew *crew = PeepIndustryCrew(id);
		if (crew == nullptr) continue;
		for (const uint32_t index : rota.slots) {
			if (index == PEEP_NONE || !OnPlatform(index, crew->tile)) continue;
			const TileIndex home = _peep_world.peeps[index].home;
			if (home != INVALID_TILE) aboard[home]++;
		}
	}
}

/** The crew @p platform has hired, both crews of every berth. */
uint PeepPlatformHired(IndustryID platform)
{
	const PeepPlatform *rota = FindPlatform(platform);
	if (rota == nullptr) return 0;
	return static_cast<uint>(std::ranges::count_if(rota->slots, [](uint32_t peep) { return peep != PEEP_NONE; }));
}

/** The rota slots of @p platform due aboard today that nobody holds, the jobs its window counts as open for want of workers. */
uint PeepPlatformEmptyOnDuty(IndustryID platform)
{
	const PeepPlatform *rota = FindPlatform(platform);
	if (rota == nullptr) return 0;
	const uint64_t today = PeepToday();
	uint empty = 0;
	for (size_t slot = 0; slot < rota->slots.size(); slot++) {
		uint days_off = 0;
		if (rota->slots[slot] == PEEP_NONE && SlotOnDuty(slot, today, days_off)) empty++;
	}
	return empty;
}

/** Count the crew aboard @p platform into its shifts, so the turnout counts each crew member aboard once a day. */
static void CountAboard(IndustryID platform)
{
	auto crew = _peep_world.crews.find(platform);
	if (crew == _peep_world.crews.end()) return;
	crew->second.shifts = static_cast<uint16_t>(PeepPlatformAboard(platform));
	SetWindowDirty(WindowClass::IndustryView, platform);
}

/**
 * Midnight for platform @p industry with crew @p crew, before its hired jobs are set. The crew aboard eat the day's food and the drilling takes the
 * day's fuel, which keeps the field's output up. Then the platform finds whether a base is in reach and sizes its rota to two crews for each job.
 */
void OpenPeepPlatformDay(Industry *industry, const PeepCrew &crew)
{
	PeepPlatform &platform = _peep_world.platforms[industry->index];
	platform.drill = DrillPeepPlatformWells(industry);
	if (platform.drill == PeepDrill::Full) {
		platform.field = std::min<uint16_t>(PEEP_PLATFORM_FIELD_ONE, platform.field + PLATFORM_FIELD_RISE);
	} else if (platform.drill == PeepDrill::Short) {
		platform.field = std::max<uint16_t>(PLATFORM_FIELD_FLOOR, platform.field - std::min(platform.field, PLATFORM_FIELD_FALL));
	}
	const bool fed = EatPeepPlatformFood(industry, PeepPlatformAboard(industry->index), platform.food_owed);
	if (fed) {
		platform.hungry_from = PEEP_PLATFORM_FED;
	} else if (platform.hungry_from == PEEP_PLATFORM_FED) {
		platform.hungry_from = static_cast<uint32_t>(PeepToday());
	}
	const std::optional<PeepCrewBoatBase> base = FindPeepCrewBoatBase(industry);
	platform.dock = base.has_value() ? base->dock : StationID::Invalid();
	platform.owner = base.has_value() ? base->owner : CompanyID::Invalid();
	platform.slots.resize(static_cast<size_t>(crew.jobs) * 2, PEEP_NONE);
}

/**
 * Midnight for platform @p industry with crew @p crew, after workers past its jobs went. Empty the slots of those who left, seat new workers in the
 * lowest open slots by index, hire into the rest from homes in reach of the crew dock, and count those aboard as today's shifts.
 */
void ClosePeepPlatformDay(const Industry *industry, PeepCrew &crew)
{
	PeepPlatform &platform = _peep_world.platforms[industry->index];
	for (uint32_t &index : platform.slots) {
		if (index != PEEP_NONE && (index >= _peep_world.peeps.size() || _peep_world.peeps[index].work != crew.tile)) index = PEEP_NONE;
	}
	const PeepBuilding &workplace = _peep_world.buildings.find(crew.tile)->second;
	std::vector<uint32_t> workers = ListMembers(workplace.first_worker, &Peep::next_worker);
	std::ranges::sort(workers);
	if (platform.dock != StationID::Invalid() && workplace.OpenJobs() > 0) HirePeepPlatformCrew(crew.tile, platform.dock, workers);
	std::ranges::sort(workers);
	for (const uint32_t index : workers) {
		if (std::ranges::find(platform.slots, index) != platform.slots.end()) continue;
		auto open = std::ranges::find(platform.slots, PEEP_NONE);
		if (open == platform.slots.end()) break;
		*open = index;
	}
	crew.shifts = static_cast<uint16_t>(PeepPlatformAboard(industry->index));
}

/** Whether a slot of @p platform, whose crew work at @p crew_tile, has someone to change today: on duty and not aboard, or aboard and off duty. */
static bool ChangeDue(const PeepPlatform &platform, TileIndex crew_tile)
{
	const uint64_t today = PeepToday();
	for (size_t slot = 0; slot < platform.slots.size(); slot++) {
		const uint32_t index = platform.slots[slot];
		if (index == PEEP_NONE) continue;
		uint days_off;
		if (SlotAboardToday(platform, slot, today, days_off) != OnPlatform(index, crew_tile)) return true;
	}
	return false;
}

/** At #CREW_BOAT_OUT_MINUTE, send a crew boat for each platform with a change due and none out, in industry order. */
void DispatchPeepCrewBoats()
{
	if (PeepClockMinute() != CREW_BOAT_OUT_MINUTE || _scaled_tick_counter % PEEP_TICKS_PER_MINUTE != 0) return;
	for (const auto &[id, platform] : _peep_world.platforms) {
		const Industry *industry = Industry::GetIfValid(id);
		const PeepCrew *crew = PeepIndustryCrew(id);
		/* A NewGRF reload in a running game can leave the rota of a type no longer a platform until the next load. */
		if (industry == nullptr || !IsPeepPlatformType(industry->type) || crew == nullptr || platform.dock == StationID::Invalid()) continue;
		if (PeepCrewBoatsOut(id) > 0 || !ChangeDue(platform, crew->tile)) continue;
		const std::optional<PeepCrewBoatBase> base = FindPeepCrewBoatBase(industry);
		/* The crew walk to the dock found at midnight, so a base found since waits for the next midnight. */
		if (!base.has_value() || base->dock != platform.dock || base->owner != platform.owner) continue;
		std::string error;
		if (SpawnPeepCrewBoat(industry, *base, error) == VehicleID::Invalid()) Debug(misc, 3, "crewboat,platform {},no boat,{}", id, error);
	}
}

/** The crew of @p platform who wait at crew dock @p st for the boat out, by index. */
static std::vector<uint32_t> JoinersAt(const PeepPlatform &platform, const Station *st)
{
	std::vector<uint32_t> waiting;
	for (const uint32_t index : platform.slots) {
		if (index == PEEP_NONE) continue;
		const Peep &peep = _peep_world.peeps[index];
		if (peep.state == PeepState::AtWork && peep.purpose == PeepPurpose::Platform && IsCrewDockTile(peep.place, st) && !OnPeepCrewBoat(index)) waiting.push_back(index);
	}
	std::ranges::sort(waiting);
	return waiting;
}

/** The crew of every platform who wait at crew dock @p st for the boat out. */
std::vector<uint32_t> PeepSeaCrewWaitingAt(const Station *st)
{
	std::vector<uint32_t> waiting;
	for (const auto &[id, platform] : _peep_world.platforms) {
		const std::vector<uint32_t> joiners = JoinersAt(platform, st);
		waiting.insert(waiting.end(), joiners.begin(), joiners.end());
	}
	return waiting;
}

/** Board at crew dock @p st the crew of @p boat's platform waiting there, by index, up to its seats. */
static void BoardJoiners(const Ship *v, PeepCrewBoat &boat, const Station *st)
{
	const PeepPlatform *platform = FindPlatform(boat.platform);
	if (platform == nullptr) return;
	for (const uint32_t index : JoinersAt(*platform, st)) {
		if (boat.riders.size() >= PeepShipSeats(v)) break;
		boat.riders.push_back(index);
	}
}

/** Whether crew of @p boat's platform are still on their way to crew dock @p st. */
static bool JoinersComing(const PeepCrewBoat &boat, const Station *st)
{
	const PeepPlatform *platform = FindPlatform(boat.platform);
	if (platform == nullptr) return false;
	return std::ranges::any_of(platform->slots, [st](uint32_t index) {
		if (index == PEEP_NONE) return false;
		const Peep &peep = _peep_world.peeps[index];
		const bool travelling = peep.state == PeepState::Walking || peep.state == PeepState::ToStation || peep.state == PeepState::Riding;
		return travelling && peep.purpose == PeepPurpose::Platform && IsCrewDockTile(peep.target, st);
	});
}

/** At its platform, @p boat puts the joiners still working there on it, and takes on the crew whose stay ended, up to its seats. */
static void ChangeCrew(const Ship *v, PeepCrewBoat &boat)
{
	PeepPlatform *platform = FindPlatform(boat.platform);
	const PeepCrew *crew = PeepIndustryCrew(boat.platform);
	if (platform == nullptr || crew == nullptr) return;
	std::vector<uint32_t> staying;
	for (const uint32_t index : boat.riders) {
		const std::optional<PeepPlatformDuty> duty = PeepPlatformDutyOf(index);
		if (duty.has_value() && duty->platform == boat.platform && duty->on_duty) {
			LandPlatformCrew(index, crew->tile);
			platform->boarded++;
		} else {
			staying.push_back(index);
		}
	}
	boat.riders = std::move(staying);
	const uint64_t today = PeepToday();
	for (size_t slot = 0; slot < platform->slots.size(); slot++) {
		const uint32_t index = platform->slots[slot];
		uint days_off;
		if (index == PEEP_NONE || SlotAboardToday(*platform, slot, today, days_off) || !OnPlatform(index, crew->tile)) continue;
		if (boat.riders.size() >= PeepShipSeats(v)) break;
		boat.riders.push_back(index);
		platform->left++;
	}
	CountAboard(boat.platform);
}

/** @p boat's riders get off at crew dock @p st and head home. */
static void LandAll(PeepCrewBoat &boat, const Station *st)
{
	const std::vector<uint32_t> riders = std::move(boat.riders);
	boat.riders.clear();
	for (const uint32_t index : riders) LandCrewAtDock(index, st);
}

/** @p boat's run ended away from a crew dock, so a standby vessel brings its riders in and they are home at once. */
static void SendRidersHome(PeepCrewBoat &boat)
{
	const std::vector<uint32_t> riders = std::move(boat.riders);
	boat.riders.clear();
	for (const uint32_t index : riders) SendPlatformCrewHome(index);
}

/** @p v lies at the stop that ends its leg, where riders get on and off, and waits #CREW_BOAT_HALT_TICKS before the next leg. */
static void ArriveAtStop(Ship *v, PeepCrewBoat &boat)
{
	Debug(misc, 3, "crewboat,{},arrive,leg {},tile {},{},riders {}", v->index, to_underlying(boat.leg), TileX(v->tile), TileY(v->tile), boat.riders.size());
	boat.halt = CREW_BOAT_HALT_TICKS;
	v->cur_speed = 0;
	if (boat.leg == PeepCrewBoatLeg::ToPlatform) ChangeCrew(v, boat);
	if (boat.leg == PeepCrewBoatLeg::BackToDock) LandAll(boat, Station::Get(boat.dock));
}

/** Its halt at a stop ran out. At the crew dock it boards the joiners there, and waits on while more are coming, until #CREW_BOAT_WAIT_UNTIL_MINUTE. */
static bool HaltDone(Ship *v, PeepCrewBoat &boat)
{
	if (boat.leg != PeepCrewBoatLeg::ToDock || !OwnDockStands(boat, v->owner)) return true;
	const Station *st = Station::Get(boat.dock);
	BoardJoiners(v, boat, st);
	if (boat.riders.size() >= PeepShipSeats(v) || PeepClockMinute() >= CREW_BOAT_WAIT_UNTIL_MINUTE || !JoinersComing(boat, st)) return true;
	boat.halt = PEEP_TICKS_PER_MINUTE;
	return false;
}

PeepCompanyShipAction StepPeepCrewBoat(Ship *v)
{
	if (v->owner == OWNER_NONE) return StepPeepWorkboat(v);
	PeepCrewBoat *boat = FindBoat(v->index);
	if (boat == nullptr || boat->gone) {
		delete v;
		return PeepCompanyShipAction::Gone;
	}
	if (PeepClockMinute() == CREW_BOAT_LATE_MINUTE) {
		Retire(v, *boat, "late");
		return PeepCompanyShipAction::Halt;
	}
	if (boat->halt > 0) {
		v->cur_speed = 0;
		if (--boat->halt > 0 || !HaltDone(v, *boat)) return PeepCompanyShipAction::Halt;
		ShipDropBerth(v);
		boat->leg = static_cast<PeepCrewBoatLeg>(to_underlying(boat->leg) + 1);
		AimAtLeg(v, *boat);
		return boat->gone ? PeepCompanyShipAction::Halt : PeepCompanyShipAction::Sail;
	}
	if (boat->leg == PeepCrewBoatLeg::ToDepot) {
		/* Its depot went, changed hands or was rebuilt while it sailed there. */
		const bool aimed = OwnDepotStands(*boat, v->owner) && v->current_order.IsType(OT_GOTO_DEPOT) && v->current_order.GetDestination() == GetDepotIndex(boat->depot);
		if (!aimed) AimAtLeg(v, *boat);
		return boat->gone ? PeepCompanyShipAction::Halt : PeepCompanyShipAction::Sail;
	}
	const Station *st = LegStation(*boat, v->owner);
	const bool aimed = st != nullptr && v->current_order.IsType(OT_GOTO_STATION) && v->current_order.GetDestination() == st->index;
	if (!aimed || v->dest_tile != st->xy) AimAtLeg(v, *boat);
	return PeepCompanyShipAction::Sail;
}

/** The ship code moored @p v at its berth at the stop of its leg (MoorShip). */
void OnPeepCrewBoatMoored(Ship *v)
{
	if (v->owner == OWNER_NONE) return OnPeepWorkboatMoored(v);
	PeepCrewBoat *boat = FindBoat(v->index);
	if (boat == nullptr || boat->gone || boat->halt > 0 || boat->leg == PeepCrewBoatLeg::ToDepot) return;
	ArriveAtStop(v, *boat);
}

void OnPeepCrewBoatEnteredDepot(Ship *v)
{
	PeepCrewBoat *boat = FindBoat(v->index);
	if (boat == nullptr || boat->gone) return;
	if (boat->leg != PeepCrewBoatLeg::ToDepot || !v->current_order.IsType(OT_GOTO_DEPOT) || v->current_order.GetDestination() != GetDepotIndex(v->tile)) return;
	Retire(v, *boat, "depot");
}

/** No way to its stop: it gives the leg up and sails for the next, and with no way home it ends where it is. */
void OnPeepCrewBoatNoPath(Ship *v)
{
	if (v->owner == OWNER_NONE) return OnPeepWorkboatNoPath(v);
	PeepCrewBoat *boat = FindBoat(v->index);
	if (boat == nullptr || boat->gone || boat->halt > 0) return;
	if (boat->leg == PeepCrewBoatLeg::ToDepot) {
		Retire(v, *boat, "no path home");
		return;
	}
	Debug(misc, 3, "crewboat,{},nopath,leg {}", v->index, to_underlying(boat->leg));
	boat->leg = static_cast<PeepCrewBoatLeg>(to_underlying(boat->leg) + 1);
	AimAtLeg(v, *boat);
}

void OnPeepCrewBoatDeleted(VehicleID id)
{
	auto it = _peep_world.crew_boats.find(id);
	if (it == _peep_world.crew_boats.end()) {
		OnPeepWorkboatDeleted(id);
		return;
	}
	/* Taken out of the map first, since a rider sent home looks through the boats. */
	PeepCrewBoat boat = std::move(it->second);
	_peep_world.crew_boats.erase(it);
	SendRidersHome(boat);
}

/** Peep @p index is freed, so take it off any crew boat it rides. */
void ForgetCrewBoatRider(uint32_t index)
{
	for (auto &[id, boat] : _peep_world.crew_boats) std::erase(boat.riders, index);
}

/** Delete every crew boat of @p company, at a bankruptcy or merger, outside any vehicle's tick. */
void DeleteCompanyCrewBoats(CompanyID company)
{
	std::vector<Ship *> doomed;
	for (const auto &[id, boat] : _peep_world.crew_boats) {
		Ship *v = Ship::GetIfValid(id);
		if (v != nullptr && v->owner == company) doomed.push_back(v);
	}
	for (Ship *v : doomed) delete v;
}

/**
 * Build a crew boat in the depot of @p base, as #CmdBuildShip does but without the command: no unit number, no cost, no group, no count. It sails to the
 * crew dock, out to @p platform and back, then into its depot.
 */
VehicleID SpawnPeepCrewBoat(const Industry *platform, const PeepCrewBoatBase &base, std::string &error)
{
	Ship *v = SpawnPeepCompanyShip(PeepCrewBoatEngine(), base.owner, base.depot, error);
	if (v == nullptr) return VehicleID::Invalid();
	PeepCrewBoat &boat = _peep_world.crew_boats[v->index];
	boat.platform = platform->index;
	boat.dock = base.dock;
	boat.depot = base.depot;
	AimAtLeg(v, boat);
	Debug(misc, 3, "crewboat,{},spawn,platform {},dock {},depot {},{}", v->index, platform->index, base.dock, TileX(base.depot), TileY(base.depot));
	return v->index;
}

uint64_t PeepCrewBoatsDigest()
{
	uint64_t digest = _peep_world.crew_boats.size();
	for (const auto &[id, boat] : _peep_world.crew_boats) {
		digest = MixDigest(digest, (static_cast<uint64_t>(id.base()) << 32) | (static_cast<uint64_t>(boat.platform.base()) << 8) | to_underlying(boat.leg));
		digest = MixDigest(digest, (static_cast<uint64_t>(boat.dock.base()) << 48) | (static_cast<uint64_t>(boat.halt) << 32) | boat.depot.base());
		digest = MixDigest(digest, boat.gone ? 1 : 0);
		for (const uint32_t peep : boat.riders) digest = MixDigest(digest, peep);
	}
	for (const auto &[id, platform] : _peep_world.platforms) {
		digest = MixDigest(digest, (static_cast<uint64_t>(id.base()) << 32) | (static_cast<uint64_t>(platform.owner.base()) << 16) | platform.dock.base());
		digest = MixDigest(digest, (static_cast<uint64_t>(platform.boarded) << 32) | platform.left);
		digest = MixDigest(digest, (static_cast<uint64_t>(platform.food_owed) << 32) | platform.hungry_from);
		digest = MixDigest(digest, (static_cast<uint64_t>(platform.field) << 2) | to_underlying(platform.drill));
		for (const uint32_t peep : platform.slots) digest = MixDigest(digest, peep);
	}
	return digest;
}

/** Drop the state of a crew boat whose vehicle did not load, which carries nobody, check the riders, and drop the rotas of industries no longer platforms. The next tick deletes a crew boat vehicle that loaded with no state. */
void AfterLoadPeepCrewBoats()
{
	for (auto it = _peep_world.crew_boats.begin(); it != _peep_world.crew_boats.end();) {
		const Ship *v = Ship::GetIfValid(it->first);
		const bool kept = v != nullptr && v->IsCompanyVan();
		if (!kept && !it->second.riders.empty()) SlErrorCorrupt("Crew boat with riders and no vehicle");
		for (const uint32_t index : it->second.riders) {
			const Peep &peep = _peep_world.peeps[index];
			if (peep.state != PeepState::AtWork || peep.purpose != PeepPurpose::Platform) SlErrorCorrupt("Crew boat rider not aboard");
		}
		it = kept ? std::next(it) : _peep_world.crew_boats.erase(it);
	}
	/* A save loaded with changed NewGRFs can make a platform's industry type no platform, so its rota goes. A reload in a running game leaves it to the
	 * next load, and dispatch and duty skip it by type. */
	for (auto it = _peep_world.platforms.begin(); it != _peep_world.platforms.end();) {
		const Industry *industry = Industry::GetIfValid(it->first);
		const bool kept = industry != nullptr && IsPeepPlatformType(industry->type) && PeepIndustryCrew(it->first) != nullptr;
		it = kept ? std::next(it) : _peep_world.platforms.erase(it);
	}
}
