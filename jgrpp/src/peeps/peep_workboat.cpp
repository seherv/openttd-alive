/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_workboat.cpp Fish farm workboats: a ship of the farm's own that takes its crew from the shore base out to the pens each morning and back each evening (DESIGN.md Sea industries). */

#include "../stdafx.h"
#include "peep_companyship.h"
#include "peep_crewboat.h"
#include "peep_internal.h"
#include "../industry.h"
#include "../industry_map.h"
#include "../ship.h"
#include "../station_base.h"
#include "../vehicle_func.h"
#include "../debug.h"
#include "../sl/saveload_common.h"

#include "../safeguards.h"

/** The ship set's workboat, never on sale, so only the game builds it. */
static constexpr uint16_t WORKBOAT_LOCAL_ID = 32;

/** The fish farm workboat engine of the ship set, or invalid without it. */
EngineID PeepWorkboatEngine()
{
	return PeepShipSetEngine(WORKBOAT_LOCAL_ID, 1);
}
/** When the workboat takes the crew out, and the latest it takes one who came late. One later goes home and loses the day. */
static constexpr uint WORKBOAT_OUT_MINUTE = 6 * 60 + 45;
static constexpr uint WORKBOAT_WAIT_UNTIL_MINUTE = 7 * 60 + 30;
/** When it sails to fetch the crew, and when it takes them off the pens. */
static constexpr uint WORKBOAT_FETCH_MINUTE = 15 * 60 + 45;
static constexpr uint WORKBOAT_BACK_MINUTE = 16 * 60;
/** A crew still out at this minute is stuck, for example behind a ship moored on the pens' berth, so a standby vessel brings it in. */
static constexpr uint WORKBOAT_LATE_MINUTE = 20 * 60;
/** How long it lies at the pens after dropping the crew. */
static constexpr uint16_t WORKBOAT_HALT_TICKS = 10 * PEEP_TICKS_PER_MINUTE;
/** How often a worker held by its workboat looks again whether it is. */
static constexpr uint WORKBOAT_POLL_TICKS = 15 * PEEP_TICKS_PER_MINUTE;

/** The workboat state of the vehicle @p id, and its farm, or nullptr. */
static PeepWorkboat *FindWorkboat(VehicleID id, IndustryID &farm)
{
	for (auto &[industry, boat] : _peep_world.workboats) {
		if (boat.vehicle != id) continue;
		farm = industry;
		return &boat;
	}
	return nullptr;
}

const PeepWorkboat *GetPeepWorkboat(IndustryID farm)
{
	const auto it = _peep_world.workboats.find(farm);
	return it == _peep_world.workboats.end() ? nullptr : &it->second;
}

IndustryID PeepWorkboatFarm(const Vehicle *v)
{
	IndustryID farm = IndustryID::Invalid();
	FindWorkboat(v->index, farm);
	return farm;
}

/** Whether @p work, a peep's work tile, is a fish farm's shore base, whose crew works out at the pens. */
bool IsPeepWorkboatJob(TileIndex work)
{
	return work != INVALID_TILE && IsTileType(work, TileType::Industry) && IsPeepFishFarmType(Industry::GetByTile(work)->type);
}

/** The next time a fish farm worker leaves home, in the hour before #WORKBOAT_OUT_MINUTE that leaves it time to reach the shore base. */
ScaledTickCounter NextWorkboatDeparture(ScaledTickCounter now)
{
	constexpr uint earliest_minute = WORKBOAT_OUT_MINUTE - 105;
	const ScaledTickCounter window_open = now - (now % PEEP_TICKS_PER_DAY) + earliest_minute * PEEP_TICKS_PER_MINUTE;
	const ScaledTickCounter day = now < window_open ? window_open : window_open + PEEP_TICKS_PER_DAY;
	return day + _peep_world.random.Next(60 * PEEP_TICKS_PER_MINUTE);
}

static bool Holds(const PeepWorkboat &boat, uint32_t index)
{
	return std::ranges::find(boat.riders, index) != boat.riders.end() || std::ranges::find(boat.at_pens, index) != boat.at_pens.end();
}

/**
 * Whether peep @p index, at work, stays there for its farm's workboat: aboard it, out at the pens, or at the shore base waiting for the morning run. One
 * that is not goes home.
 */
bool PeepOnWorkboatShift(uint32_t index)
{
	for (const auto &[farm, boat] : _peep_world.workboats) {
		if (Holds(boat, index)) return true;
	}
	const Peep &peep = _peep_world.peeps[index];
	if (!IsPeepWorkboatJob(peep.work) || peep.place != peep.work) return false;
	const PeepWorkboat *boat = GetPeepWorkboat(GetIndustryIndex(peep.work));
	if (boat == nullptr || boat->vehicle == VehicleID::Invalid() || PeepClockMinute() >= WORKBOAT_WAIT_UNTIL_MINUTE) return false;
	/* Ashore its halt is a morning given up. Out at the pens, the boat comes back for a crew member who came late. */
	return boat->leg != PeepWorkboatLeg::Ashore || boat->halt == 0;
}

/** Where peep @p index is between its fish farm's shore base and the pens, none for anyone with no such job who is on no workboat. */
std::optional<PeepSeaCrew> PeepWorkboatCrewOf(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	const auto held = std::ranges::find_if(_peep_world.workboats, [index](const auto &entry) { return Holds(entry.second, index); });
	const bool holds = held != _peep_world.workboats.end();
	if (!holds && !IsPeepWorkboatJob(peep.work)) return std::nullopt;
	const Industry *farm = Industry::GetIfValid(holds ? held->first : GetIndustryIndex(peep.work));
	if (farm == nullptr) return std::nullopt;
	PeepSeaCrew crew;
	crew.boat = PeepSeaBoat::Workboat;
	crew.shore = PeepFishFarmBaseTile(farm);
	crew.site = IndustryMiddleTile(farm);
	if (!holds) {
		if (peep.state == PeepState::AtWork && PeepOnWorkboatShift(index)) crew.stage = PeepSeaStage::WaitsOut;
		return crew;
	}
	const PeepWorkboat &boat = held->second;
	if (std::ranges::find(boat.at_pens, index) != boat.at_pens.end()) {
		const bool works = PeepClockMinute() < WORKBOAT_BACK_MINUTE;
		crew.stage = works ? PeepSeaStage::AtSea : PeepSeaStage::WaitsHome;
		if (works) crew.leaves = PeepToday() * PEEP_TICKS_PER_DAY + WORKBOAT_BACK_MINUTE * PEEP_TICKS_PER_MINUTE;
		return crew;
	}
	const bool goes_out = boat.leg == PeepWorkboatLeg::Ashore || boat.leg == PeepWorkboatLeg::Out;
	crew.stage = goes_out ? PeepSeaStage::SailsOut : PeepSeaStage::SailsHome;
	return crew;
}

/** Poll again after #WORKBOAT_POLL_TICKS. */
void WakeWorkboatShiftLater(uint32_t index)
{
	WakeAfter(index, WORKBOAT_POLL_TICKS);
}

/** Peep @p index is gone. One that was off to the pens counts as back, so the crew out and back still add up. */
void ForgetWorkboatRider(uint32_t index)
{
	for (auto &[farm, boat] : _peep_world.workboats) {
		const bool rode_back = boat.leg == PeepWorkboatLeg::Home && std::erase(boat.riders, index) > 0;
		const bool at_pens = std::erase(boat.at_pens, index) > 0;
		std::erase(boat.riders, index);
		if (rode_back || at_pens) boat.back++;
	}
}

/**
 * Everyone @p boat holds, aboard or at the pens, is brought in by a standby vessel and is home at once. Those it dropped at the pens count as back,
 * so its crew out and back still add up.
 */
static void SendAllHome(PeepWorkboat &boat)
{
	const size_t riders_out = boat.leg == PeepWorkboatLeg::Home ? boat.riders.size() : 0;
	boat.back += static_cast<uint32_t>(riders_out + boat.at_pens.size());
	std::vector<uint32_t> held = std::move(boat.riders);
	held.insert(held.end(), boat.at_pens.begin(), boat.at_pens.end());
	boat.riders.clear();
	boat.at_pens.clear();
	std::ranges::sort(held);
	for (const uint32_t index : held) SendPlatformCrewHome(index);
}

/** The workboat of @p farm ends: its crew goes home at once and its vehicle deletes itself on its next tick. The next hourly check builds another. */
static void Retire(PeepWorkboat &boat, IndustryID farm, std::string_view why)
{
	Debug(misc, 3, "workboat,{},gone,farm {},{},leg {},riders {},at pens {},minute {}", boat.vehicle, farm, why, to_underlying(boat.leg), boat.riders.size(), boat.at_pens.size(), PeepClockMinute());
	SendAllHome(boat);
	boat.vehicle = VehicleID::Invalid();
	boat.leg = PeepWorkboatLeg::Ashore;
	boat.halt = 0;
}

void RemovePeepWorkboat(IndustryID farm)
{
	auto it = _peep_world.workboats.find(farm);
	if (it == _peep_world.workboats.end()) return;
	/* Taken out of the map first, since a peep sent home looks through the workboats. */
	PeepWorkboat boat = std::move(it->second);
	_peep_world.workboats.erase(it);
	Debug(misc, 3, "workboat,{},removed,farm {},leg {},riders {},at pens {},minute {}", boat.vehicle, farm, to_underlying(boat.leg), boat.riders.size(), boat.at_pens.size(), PeepClockMinute());
	SendAllHome(boat);
}

static void AimAtPens(Ship *v, const Industry *farm)
{
	v->current_order.MakeGoToStation(farm->neutral_station->index);
	v->SetDestTile(farm->neutral_station->xy);
}

/** No berth at the landing: it sails for the tile with no order, and stops when it reaches it (#StepPeepWorkboat). */
static void AimAtLanding(Ship *v, TileIndex landing)
{
	v->current_order.Free();
	v->SetDestTile(landing);
}

static bool AimedAtPens(const Ship *v, const Industry *farm)
{
	return v->current_order.IsType(OT_GOTO_STATION) && v->current_order.GetDestination() == farm->neutral_station->index && v->dest_tile == farm->neutral_station->xy;
}

/** Peep @p index, @p farm's worker aboard at the pens, starts its shift there, counted as any shift at an industry. */
static void StartShiftAtPens(uint32_t index, IndustryID farm)
{
	Peep &peep = _peep_world.peeps[index];
	/* One whose job ended on the way out only rides back. */
	if (!IsPeepWorkboatJob(peep.work) || GetIndustryIndex(peep.work) != farm) return;
	CountShift(peep);
	peep.starting = false;
}

/** The crew of @p farm at its shore base, at work there and not held by @p boat, by index. */
static std::vector<uint32_t> WaitingAshore(const PeepWorkboat &boat, const PeepCrew &crew)
{
	std::vector<uint32_t> waiting;
	const auto it = _peep_world.buildings.find(crew.tile);
	if (it == _peep_world.buildings.end()) return waiting;
	for (uint32_t index = it->second.first_worker; index != PEEP_NONE; index = _peep_world.peeps[index].next_worker) {
		const Peep &peep = _peep_world.peeps[index];
		if (peep.state == PeepState::AtWork && peep.place == crew.tile && !Holds(boat, index)) waiting.push_back(index);
	}
	std::ranges::sort(waiting);
	return waiting;
}

/**
 * The morning crew of @p boat found no way out to the pens. The boat lies ashore until #WORKBOAT_WAIT_UNTIL_MINUTE
 * and searches no more, so the crew waiting at the shore base goes home and contractors cover the day.
 */
static void GiveUpMorning(PeepWorkboat &boat, const Industry *farm)
{
	const uint minute = PeepClockMinute();
	boat.halt = static_cast<uint16_t>(minute < WORKBOAT_WAIT_UNTIL_MINUTE ? (WORKBOAT_WAIT_UNTIL_MINUTE - minute) * PEEP_TICKS_PER_MINUTE : 0);
	const PeepCrew *crew = PeepIndustryCrew(farm->index);
	if (crew == nullptr) return;
	for (const uint32_t index : WaitingAshore(boat, *crew)) {
		UnlinkFromWheel(index);
		WakeAfter(index, 1);
	}
}

/**
 * @p boat lands its riders at the landing beside the shore base, where each ends its shift and goes home. Only riders
 * from the pens count as back. Bringing back riders it could not take out gives up the morning.
 */
static void Land(Ship *v, PeepWorkboat &boat, const Industry *farm)
{
	const TileIndex base = PeepFishFarmBaseTile(farm);
	const bool turned_back = boat.leg == PeepWorkboatLeg::Return && !boat.riders.empty();
	std::vector<uint32_t> riders = std::move(boat.riders);
	boat.riders.clear();
	std::ranges::sort(riders);
	for (const uint32_t index : riders) {
		UnlinkFromWheel(index);
		_peep_world.peeps[index].place = base;
		WakeAfter(index, 1);
	}
	if (!riders.empty() && boat.leg == PeepWorkboatLeg::Home) {
		boat.back += static_cast<uint32_t>(riders.size());
		boat.last_back = static_cast<uint16_t>(PeepClockMinute());
	}
	Debug(misc, 3, "workboat,{},landed,farm {},crew {},tile {},{}", v->index, farm->index, riders.size(), TileX(v->tile), TileY(v->tile));
	boat.leg = PeepWorkboatLeg::Ashore;
	boat.halt = 0;
	v->cur_speed = 0;
	if (turned_back) GiveUpMorning(boat, farm);
}

/** Its halt at the pens ran out: after the morning drop it goes back empty, at the day's end it takes the crew off. */
static void LeavePens(Ship *v, PeepWorkboat &boat, const Industry *farm)
{
	ShipDropBerth(v);
	if (boat.leg == PeepWorkboatLeg::Fetch) {
		boat.riders.insert(boat.riders.end(), boat.at_pens.begin(), boat.at_pens.end());
		boat.at_pens.clear();
		boat.leg = PeepWorkboatLeg::Home;
	} else {
		boat.leg = PeepWorkboatLeg::Return;
	}
	AimAtLanding(v, PeepFishFarmLandingTile(farm));
}

PeepCompanyShipAction StepPeepWorkboat(Ship *v)
{
	IndustryID id;
	PeepWorkboat *boat = FindWorkboat(v->index, id);
	if (boat == nullptr) {
		delete v;
		return PeepCompanyShipAction::Gone;
	}
	const Industry *farm = Industry::Get(id);
	switch (boat->leg) {
		case PeepWorkboatLeg::Ashore:
			v->cur_speed = 0;
			if (boat->halt > 0) boat->halt--;
			return PeepCompanyShipAction::Halt;

		case PeepWorkboatLeg::Out:
		case PeepWorkboatLeg::Fetch:
			if (farm->neutral_station == nullptr) {
				Retire(*boat, id, "no pens dock");
				return PeepCompanyShipAction::Halt;
			}
			if (boat->halt > 0) {
				v->cur_speed = 0;
				if (--boat->halt > 0) return PeepCompanyShipAction::Halt;
				LeavePens(v, *boat, farm);
				return PeepCompanyShipAction::Sail;
			}
			if (!AimedAtPens(v, farm)) AimAtPens(v, farm);
			return PeepCompanyShipAction::Sail;

		case PeepWorkboatLeg::Return:
		case PeepWorkboatLeg::Home: {
			const TileIndex landing = PeepFishFarmLandingTile(farm);
			if (landing == INVALID_TILE) {
				Retire(*boat, id, "no landing");
				return PeepCompanyShipAction::Halt;
			}
			if (v->tile == landing) {
				Land(v, *boat, farm);
				return PeepCompanyShipAction::Halt;
			}
			if (!v->current_order.IsType(OT_NOTHING) || v->dest_tile != landing) AimAtLanding(v, landing);
			return PeepCompanyShipAction::Sail;
		}

		default: NOT_REACHED();
	}
}

void OnPeepWorkboatMoored(Ship *v)
{
	IndustryID id;
	PeepWorkboat *boat = FindWorkboat(v->index, id);
	if (boat == nullptr || boat->halt > 0) return;
	v->cur_speed = 0;
	const uint minute = PeepClockMinute();
	if (boat->leg == PeepWorkboatLeg::Fetch) {
		/* Its crew works the pens until #WORKBOAT_BACK_MINUTE. */
		const uint wait_minutes = minute < WORKBOAT_BACK_MINUTE ? WORKBOAT_BACK_MINUTE - minute : 0;
		boat->halt = static_cast<uint16_t>(std::max<uint>(WORKBOAT_HALT_TICKS, wait_minutes * PEEP_TICKS_PER_MINUTE));
		return;
	}
	if (boat->leg != PeepWorkboatLeg::Out) return;
	std::vector<uint32_t> riders = std::move(boat->riders);
	boat->riders.clear();
	std::ranges::sort(riders);
	for (const uint32_t index : riders) StartShiftAtPens(index, id);
	boat->out += static_cast<uint32_t>(riders.size());
	boat->last_out = static_cast<uint16_t>(minute);
	boat->at_pens.insert(boat->at_pens.end(), riders.begin(), riders.end());
	boat->halt = WORKBOAT_HALT_TICKS;
	Debug(misc, 3, "workboat,{},dropped,farm {},crew {},tile {},{}", v->index, id, riders.size(), TileX(v->tile), TileY(v->tile));
}

/** No way to the pens: the crew aboard comes back uncounted, and the crew out there is brought in. No way back: the boat ends where it is. */
void OnPeepWorkboatNoPath(Ship *v)
{
	IndustryID id;
	PeepWorkboat *boat = FindWorkboat(v->index, id);
	if (boat == nullptr || boat->halt > 0) return;
	const Industry *farm = Industry::Get(id);
	Debug(misc, 3, "workboat,{},nopath,farm {},leg {},day {},minute {}", v->index, id, to_underlying(boat->leg), _scaled_tick_counter / PEEP_TICKS_PER_DAY, PeepClockMinute());
	switch (boat->leg) {
		case PeepWorkboatLeg::Out:
			boat->leg = PeepWorkboatLeg::Return;
			AimAtLanding(v, PeepFishFarmLandingTile(farm));
			return;
		case PeepWorkboatLeg::Fetch: {
			std::vector<uint32_t> riders = std::move(boat->riders);
			boat->riders.clear();
			SendAllHome(*boat);
			boat->riders = std::move(riders);
			boat->leg = PeepWorkboatLeg::Home;
			AimAtLanding(v, PeepFishFarmLandingTile(farm));
			return;
		}
		default: {
			const bool turned_back = boat->leg == PeepWorkboatLeg::Return && !boat->riders.empty();
			Retire(*boat, id, "no path");
			/* The next workboat, built on the hour, keeps the morning given up. */
			if (turned_back) GiveUpMorning(*boat, farm);
			return;
		}
	}
}

void OnPeepWorkboatDeleted(VehicleID id)
{
	IndustryID farm;
	PeepWorkboat *boat = FindWorkboat(id, farm);
	if (boat != nullptr) Retire(*boat, farm, "deleted");
}

/** Build the workboat of @p farm at its landing, where it lies facing the open water. */
static void SpawnWorkboat(const Industry *farm, EngineID engine)
{
	const TileIndex base = PeepFishFarmBaseTile(farm);
	const TileIndex landing = PeepFishFarmLandingTile(farm);
	Ship *v = CreatePeepFreeShip(engine, landing, OWNER_NONE, DiagdirBetweenTiles(base, landing), false);
	v->cur_speed = 0;
	v->UpdatePosition();
	v->UpdateIsDrawn();
	v->UpdateViewport(true, true);
	InvalidateVehicleTickCaches();
	PeepWorkboat &boat = _peep_world.workboats[farm->index];
	boat.vehicle = v->index;
	boat.leg = PeepWorkboatLeg::Ashore;
	Debug(misc, 3, "workboat,{},spawn,farm {},landing {},{}", v->index, farm->index, TileX(landing), TileY(landing));
}

/** Each hour, build a workboat for each fish farm whose shore base has a way out to its pens and that has none, in industry order. */
static void SpawnWorkboats()
{
	const EngineID engine = PeepWorkboatEngine();
	if (engine == EngineID::Invalid()) return;
	for (const auto &[id, crew] : _peep_world.crews) {
		const Industry *farm = Industry::GetIfValid(id);
		if (farm == nullptr || !IsPeepFishFarmType(farm->type)) continue;
		const PeepWorkboat *boat = GetPeepWorkboat(id);
		if (boat != nullptr && boat->vehicle != VehicleID::Invalid()) continue;
		if (!PeepWorkboatReaches(farm) || !Ship::CanAllocateItem()) continue;
		SpawnWorkboat(farm, engine);
	}
}

/** Whether crew of @p crew's site are still on their way to it. */
static bool JoinersComing(const PeepCrew &crew)
{
	const auto it = _peep_world.buildings.find(crew.tile);
	if (it == _peep_world.buildings.end()) return false;
	for (uint32_t index = it->second.first_worker; index != PEEP_NONE; index = _peep_world.peeps[index].next_worker) {
		const Peep &peep = _peep_world.peeps[index];
		if (IsPeepUnderway(peep.state) && peep.purpose == PeepPurpose::Work && peep.target == crew.tile) return true;
	}
	return false;
}

/** In the morning, @p boat boards the crew waiting ashore and sails once it is full, nobody else is coming or it is time. */
static void BoardMorning(Ship *v, PeepWorkboat &boat, const Industry *farm, uint minute)
{
	const PeepCrew *crew = PeepIndustryCrew(farm->index);
	if (crew == nullptr) return;
	const size_t seats = PeepShipSeats(v);
	for (const uint32_t index : WaitingAshore(boat, *crew)) {
		if (boat.riders.size() >= seats) break;
		boat.riders.push_back(index);
	}
	if (boat.riders.empty()) return;
	if (boat.riders.size() < seats && minute + 1 < WORKBOAT_WAIT_UNTIL_MINUTE && JoinersComing(*crew)) return;
	boat.leg = PeepWorkboatLeg::Out;
	AimAtPens(v, farm);
	Debug(misc, 3, "workboat,{},out,farm {},crew {}", v->index, farm->index, boat.riders.size());
}

/** Past #WORKBOAT_LATE_MINUTE, whoever @p boat still holds is brought in, and the boat goes back to its landing empty. */
static void EndLateDay(Ship *v, PeepWorkboat &boat, const Industry *farm)
{
	Debug(misc, 3, "workboat,{},late,farm {},leg {},riders {},at pens {}", v->index, farm->index, to_underlying(boat.leg), boat.riders.size(), boat.at_pens.size());
	SendAllHome(boat);
	if (boat.leg == PeepWorkboatLeg::Ashore) return;
	if (boat.halt > 0) ShipDropBerth(v);
	boat.halt = 0;
	boat.leg = PeepWorkboatLeg::Return;
	AimAtLanding(v, PeepFishFarmLandingTile(farm));
}

/** Each peep minute: build missing workboats on the hour, and run each workboat's day by the clock. */
void StepPeepWorkboats()
{
	if (_scaled_tick_counter % PEEP_TICKS_PER_MINUTE != 0) return;
	const uint minute = PeepClockMinute();
	if (minute % 60 == 0) SpawnWorkboats();
	for (auto &[id, boat] : _peep_world.workboats) {
		Ship *v = boat.vehicle == VehicleID::Invalid() ? nullptr : Ship::GetIfValid(boat.vehicle);
		const Industry *farm = Industry::GetIfValid(id);
		if (v == nullptr) {
			/* A morning given up runs out while the next workboat waits for its hour. */
			boat.halt = boat.halt > PEEP_TICKS_PER_MINUTE ? boat.halt - PEEP_TICKS_PER_MINUTE : 0;
			continue;
		}
		if (farm == nullptr) continue;
		if (minute == WORKBOAT_LATE_MINUTE && (!boat.riders.empty() || !boat.at_pens.empty())) {
			EndLateDay(v, boat, farm);
			continue;
		}
		if (boat.leg != PeepWorkboatLeg::Ashore) continue;
		if (minute >= WORKBOAT_OUT_MINUTE && minute < WORKBOAT_WAIT_UNTIL_MINUTE && boat.halt == 0) {
			BoardMorning(v, boat, farm, minute);
		} else if (minute >= WORKBOAT_FETCH_MINUTE && minute < WORKBOAT_LATE_MINUTE && !boat.at_pens.empty()) {
			boat.leg = PeepWorkboatLeg::Fetch;
			AimAtPens(v, farm);
			Debug(misc, 3, "workboat,{},fetch,farm {},crew {}", v->index, id, boat.at_pens.size());
		}
	}
}

uint64_t PeepWorkboatsDigest()
{
	uint64_t digest = _peep_world.workboats.size();
	for (const auto &[id, boat] : _peep_world.workboats) {
		digest = MixDigest(digest, (static_cast<uint64_t>(id.base()) << 32) | boat.vehicle.base());
		digest = MixDigest(digest, (static_cast<uint64_t>(boat.halt) << 8) | to_underlying(boat.leg));
		digest = MixDigest(digest, (static_cast<uint64_t>(boat.out) << 32) | boat.back);
		digest = MixDigest(digest, (static_cast<uint64_t>(boat.last_out) << 16) | boat.last_back);
		for (const uint32_t peep : boat.riders) digest = MixDigest(digest, peep);
		digest = MixDigest(digest, UINT64_MAX);
		for (const uint32_t peep : boat.at_pens) digest = MixDigest(digest, peep);
	}
	return digest;
}

/**
 * Drop the workboats of industries no longer fish farms, whose held crew then goes home at its next look, and forget a vehicle that did not load as an
 * ownerless crew boat, which must hold nobody. Check the held crew is at work. The next tick deletes a workboat vehicle that loaded with no state.
 */
void AfterLoadPeepWorkboats()
{
	for (auto it = _peep_world.workboats.begin(); it != _peep_world.workboats.end();) {
		const Industry *farm = Industry::GetIfValid(it->first);
		if (farm == nullptr || !IsPeepFishFarmType(farm->type)) {
			it = _peep_world.workboats.erase(it);
			continue;
		}
		PeepWorkboat &boat = it->second;
		const Ship *v = Ship::GetIfValid(boat.vehicle);
		/* One retired keeps its halt. That is a morning given up, and the next workboat takes it over. */
		if (boat.vehicle != VehicleID::Invalid() && (v == nullptr || v->owner != OWNER_NONE || !v->IsCompanyVan())) {
			if (!boat.riders.empty() || !boat.at_pens.empty()) SlErrorCorrupt("Workboat with crew and no vehicle");
			boat.vehicle = VehicleID::Invalid();
			boat.leg = PeepWorkboatLeg::Ashore;
			boat.halt = 0;
		}
		for (const std::vector<uint32_t> *held : {&boat.riders, &boat.at_pens}) {
			for (const uint32_t index : *held) {
				if (_peep_world.peeps[index].state != PeepState::AtWork) SlErrorCorrupt("Workboat crew not at work");
			}
		}
		++it;
	}
}
