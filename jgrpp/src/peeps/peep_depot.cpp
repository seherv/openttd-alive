/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_depot.cpp Mechanics at depots, counted from the vehicles based there, and the visits a short depot services (DESIGN.md Company jobs, Depots). */

#include "../stdafx.h"
#include "peep_internal.h"
#include "peep_freight_wait.h"
#include "peep_line.h"
#include "peep_walkpair.h"
#include "../depot_base.h"
#include "../depot_map.h"
#include "../object_map.h"
#include "../order_func.h"
#include "../roadveh.h"
#include "../station_map.h"
#include "../town.h"
#include "../train.h"
#include "../vehicle_base.h"
#include "../window_func.h"
#include <algorithm>
#include <vector>

#include "../safeguards.h"

/** Whether the depot at @p tile employs anyone. A hangar is an airport tile, whose mechanics join the airport's staff. */
static bool IsPeepDepot(TileIndex tile)
{
	return IsDepotTile(tile) && GetDepotVehicleType(tile) != VehicleType::Aircraft;
}

/** Whether @p v can be based at a depot: a front road vehicle, train or ship, not a template's virtual train or a company van. */
static bool IsBasedVehicle(const Vehicle *v)
{
	if (!v->IsPrimaryVehicle() || v->type == VehicleType::Aircraft || v->IsCompanyVan()) return false;
	return v->type != VehicleType::Train || !Train::From(v)->IsVirtual();
}

/** Whether @p v is a company's front vehicle in service: not crashed, not a company van, and not stopped by its owner, though a line can stop it to wait in a depot. */
bool IsRunningVehicle(const Vehicle *v)
{
	if (!v->IsPrimaryVehicle() || v->IsCompanyVan() || v->vehstatus.Test(VehState::Crashed)) return false;
	if (v->type == VehicleType::Train && Train::From(v)->IsVirtual()) return false;
	return !v->vehstatus.Test(VehState::Stopped) || VehicleWaitsInDepot(v);
}

/** Loads in progress, which hold company job marks off. */
static uint _peep_marks_frozen = 0;

PeepMarksFrozen::PeepMarksFrozen()
{
	_peep_marks_frozen++;
}

PeepMarksFrozen::~PeepMarksFrozen()
{
	_peep_marks_frozen--;
}

/** Note that what a company site's jobs of the kinds @p marks are counted from changed, so the next link check recounts them. */
void MarkPeepCompanyJobs(PeepCompanyMarks marks)
{
	if (_peep_marks_frozen > 0) return;
	_peep_world.company_marks.Set(marks);
}

/** Recount the company sites marked since the last link check, and hire into those whose jobs grew. Called at each link check, the same on every client. */
uint64_t StepCompanyJobs()
{
	const PeepCompanyMarks marks = _peep_world.company_marks;
	_peep_world.company_marks = {};
	uint64_t digest = marks.base();
	if (marks.Test(PeepCompanyMark::Depots)) digest = MixDigest(digest, UpdateDepotJobs(false));
	if (marks.Test(PeepCompanyMark::Hqs)) digest = MixDigest(digest, UpdateHqJobs(false));
	if (marks.Test(PeepCompanyMark::Stations)) digest = MixDigest(digest, UpdateStationJobs(false));
	if (marks.Any({PeepCompanyMark::Depots, PeepCompanyMark::Stations, PeepCompanyMark::Drivers})) {
		digest = MixDigest(digest, UpdateDriverRosters(false));
	} else {
		digest = MixDigest(digest, DriversDigest());
	}
	digest = MixDigest(digest, _peep_world.company_hires.size());
	HireForCompanySites();
	return digest;
}

void OnPeepVehicleBased(const Vehicle *v)
{
	OnPeepAircraftBased(v);
	if (!IsBasedVehicle(v) || !IsDepotTile(v->tile)) return;
	const DepotID depot = GetDepotIndex(v->tile);
	const auto [it, fresh] = _peep_world.depot_bases.try_emplace(v->index, depot);
	if (!fresh && it->second == depot) return;
	it->second = depot;
	MarkPeepCompanyJobs(PeepCompanyMark::Depots);
}

/** Forget @p v as a based vehicle with a crew. */
static void ForgetBasedVehicle(const Vehicle *v)
{
	OnPeepCrewVehicleDeleted(v);
	_peep_world.depot_bases.erase(v->index);
	_peep_world.aircraft_bases.erase(v->index);
	_peep_world.depot_refusals.erase(v->index);
}

void OnPeepVehicleDeleted(const Vehicle *v)
{
	if (v->IsPrimaryVehicle()) MarkPeepCompanyJobs({PeepCompanyMark::Depots, PeepCompanyMark::Hqs, PeepCompanyMark::Stations});
	if (v->type == VehicleType::Road) ForgetCouncilBus(v->index);
	ForgetBasedVehicle(v);
}

void OnPeepFrontEngineGone(const Vehicle *v)
{
	MarkPeepCompanyJobs({PeepCompanyMark::Depots, PeepCompanyMark::Hqs, PeepCompanyMark::Stations});
	ForgetBasedVehicle(v);
}

/** The depots @p line's vehicles wait in, each once, in the order of its termini's measured drives. */
static std::vector<DepotID> LineDepots(const Line &line)
{
	std::vector<DepotID> depots;
	for (const LineDepotDrive &drive : line.depot_drives) {
		if (drive.depot == INVALID_TILE || !IsPeepDepot(drive.depot)) continue;
		const DepotID depot = GetDepotIndex(drive.depot);
		if (std::ranges::find(depots, depot) != depots.end()) continue;
		depots.push_back(depot);
	}
	return depots;
}

/**
 * Let the workers of @p workplace at @p tile past @p day_kept day and @p night_kept night workers go, so every client drops the same workers: on a roster the
 * highest slots first, else the highest peep indices of each shift first.
 */
static void FitWorkers(TileIndex tile, PeepBuilding &workplace, uint day_kept, uint night_kept)
{
	if (workplace.night_workers <= night_kept && static_cast<uint>(workplace.workers - workplace.night_workers) <= day_kept) return;
	if (const PeepRoster *roster = PeepRosterAt(SiteKey(tile)); roster != nullptr) {
		std::vector<uint32_t> seated;
		for (const PeepSeat &seat : roster->seats) {
			if (seat.peep != PEEP_NONE) seated.push_back(seat.peep);
		}
		const uint kept = day_kept + night_kept;
		for (size_t i = kept; i < seated.size(); i++) EndJob(seated[i]);
		return;
	}
	uint day_seen = 0;
	uint night_seen = 0;
	for (const uint32_t index : ListMembers(workplace.first_worker, &Peep::next_worker)) {
		const bool night = _peep_world.peeps[index].night_shift;
		const uint seen = night ? ++night_seen : ++day_seen;
		if (seen > (night ? night_kept : day_kept)) EndJob(index);
	}
}

/**
 * Set the company workplace at @p tile, listed first if new, to @p jobs, @p night_jobs of them at night, and take them into its held jobs. A @p midnight
 * count starts a new held day and lets go the workers past the highest held day of each shift. A shift that grew and is short hires at the next link check.
 * @return The site's held jobs, for the state digest.
 */
const PeepHeldJobs &SetCompanyJobs(TileIndex tile, uint16_t jobs, uint16_t night_jobs, bool midnight)
{
	auto found = _peep_world.buildings.find(tile);
	if (found == _peep_world.buildings.end()) {
		RegisterIndustryWorkplace(tile, 0, 0, true);
		found = _peep_world.buildings.find(tile);
	}
	PeepBuilding &workplace = found->second;
	const uint16_t day_jobs = jobs - night_jobs;
	const bool grew = day_jobs > workplace.jobs - workplace.night_jobs || night_jobs > workplace.night_jobs;
	workplace.jobs = jobs;
	workplace.night_jobs = night_jobs;
	PeepHeldJobs &held = _peep_world.company_held[tile];
	if (midnight) held.NextDay();
	held.Note(day_jobs, night_jobs);
	if (midnight) FitWorkers(tile, workplace, held.DayKept(0), held.NightKept(0));
	_peep_world.SetOpenJob(tile, workplace.HasOpenJob());
	if (grew && workplace.HasOpenJob()) _peep_world.company_hires.push_back(tile);
	return held;
}

/**
 * Close the company workplace at @p tile, a site removed or moved. Its workers leave at once, as at a closed industry. The lowest peep index goes first, so the
 * timer wheel takes them in the same order everywhere.
 */
void CloseCompanySite(TileIndex tile)
{
	CloseDriverBase(tile);
	_peep_world.company_held.erase(tile);
	ClosePeepRoster(SiteKey(tile));
	const auto workplace = _peep_world.buildings.find(tile);
	if (workplace == _peep_world.buildings.end()) return;
	for (const uint32_t index : ListMembers(workplace->second.first_worker, &Peep::next_worker)) EndJob(index);
	UnregisterBuilding(_peep_world.buildings.find(tile));
}

/** The workplace tiles of every counted company site: depots, HQs and stations. */
static btree::btree_set<TileIndex> CompanySiteTiles()
{
	btree::btree_set<TileIndex> tiles;
	for (const auto &[id, counted] : _peep_world.depots) {
		const Depot *depot = Depot::GetIfValid(id);
		if (depot != nullptr) tiles.insert(depot->xy);
	}
	for (const auto &[company, hq] : _peep_world.hqs) tiles.insert(hq.tile);
	for (const auto &[id, counted] : _peep_world.stations) tiles.insert(counted.tile);
	return tiles;
}

void AfterLoadHeldJobs()
{
	const btree::btree_set<TileIndex> sites = CompanySiteTiles();
	for (auto it = _peep_world.company_held.begin(); it != _peep_world.company_held.end();) {
		it = sites.contains(it->first) ? std::next(it) : _peep_world.company_held.erase(it);
	}
	/* A counted site the save holds no held jobs for starts holding its count today, or its staff when that is more. */
	for (const TileIndex tile : sites) {
		const auto [held, fresh] = _peep_world.company_held.try_emplace(tile);
		const auto workplace = _peep_world.buildings.find(tile);
		if (!fresh || workplace == _peep_world.buildings.end()) continue;
		const PeepBuilding &building = workplace->second;
		held->second.Note(static_cast<uint16_t>(std::max(building.jobs - building.night_jobs, building.workers - building.night_workers)), std::max(building.night_jobs, building.night_workers));
	}
}

/** Held jobs of a site no longer counted, below today's count, or missing for a counted site. */
uint PeepHeldJobsOff()
{
	const btree::btree_set<TileIndex> sites = CompanySiteTiles();
	uint off = 0;
	for (const auto &[tile, held] : _peep_world.company_held) {
		const auto workplace = _peep_world.buildings.find(tile);
		if (!sites.contains(tile) || workplace == _peep_world.buildings.end()) {
			off++;
			continue;
		}
		const PeepBuilding &building = workplace->second;
		if (held.day[0] < building.jobs - building.night_jobs || held.night[0] < building.night_jobs) off++;
	}
	for (const TileIndex tile : sites) {
		if (!_peep_world.company_held.contains(tile)) off++;
	}
	return off;
}

/** Whether the workplace at @p tile is a company site's: a depot, a station's staff or an HQ. An oil rig's crew can work on its station's tile. */
bool IsPeepCompanyWorkplace(TileIndex tile)
{
	if (IsDepotTile(tile)) return true;
	if (IsTileType(tile, TileType::Object)) return IsObjectType(tile, OBJECT_HQ);
	if (!IsTileType(tile, TileType::Station)) return false;
	const auto counted = _peep_world.stations.find(GetStationIndex(tile));
	return counted != _peep_world.stations.end() && counted->second.tile == tile;
}

std::vector<PeepVehicleBase> CountBasedVehicles()
{
	std::vector<PeepVehicleBase> counted;
	/* Each line's depots and its vehicles counted so far, which split them over the depots in index order. */
	struct LineSplit {
		std::vector<DepotID> depots;
		uint vehicles = 0;
	};
	btree::btree_map<LineID, LineSplit> lines;
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (!IsBasedVehicle(v) || !IsRunningVehicle(v)) continue;
		const Line *line = LineOfVehicle(v);
		DepotID base = DepotID::Invalid();
		if (line != nullptr) {
			auto [split, fresh] = lines.try_emplace(line->index);
			if (fresh) split->second.depots = LineDepots(*line);
			const std::vector<DepotID> &depots = split->second.depots;
			if (!depots.empty()) base = depots[split->second.vehicles++ % depots.size()];
		}
		/* A front made in a depot, from wagons or by selling the engine ahead, is based where it stands. */
		if (base == DepotID::Invalid() && v->IsInDepot() && IsDepotTile(v->tile)) base = GetDepotIndex(v->tile);
		if (base == DepotID::Invalid()) {
			const auto it = _peep_world.depot_bases.find(v->index);
			if (it == _peep_world.depot_bases.end()) continue;
			base = it->second;
		}
		counted.push_back({v, base, line});
	}
	return counted;
}

/** The peep time a battery bus runs between charges: a 12 m e-bus's real range at a city line's speed (DESIGN.md Electric bus). */
static constexpr uint BATTERY_SERVICE_TICKS = PEEP_TICKS_PER_HOUR * 12;

bool IsPeepBatteryVehicle(const Vehicle *v)
{
	if (v->type != VehicleType::Road || RoadTypeIsTram(RoadVehicle::From(v)->roadtype)) return false;
	return PeepConsistFuelUse(v).power;
}

/**
 * A battery vehicle's default service interval in economy days at this day length, or in wallclock minutes.
 * A service falls due a whole day after the interval runs out, so the days are one under #BATTERY_SERVICE_TICKS. A
 * minute is 30 economy days, so past day length 9 even the shortest wallclock interval runs over it.
 */
int PeepBatteryServiceInterval()
{
	const int64_t day_ticks = static_cast<int64_t>(DAY_TICKS) * DayLengthFactor();
	const int64_t days = std::max<int64_t>(1, BATTERY_SERVICE_TICKS / day_ticks - 1);
	if (EconTime::UsingWallclockUnits()) return GetServiceIntervalClamped(static_cast<int>(std::max<int64_t>(1, days / EconTime::DAYS_IN_ECONOMY_WALLCLOCK_MONTH)), false);
	return GetServiceIntervalClamped(static_cast<int>(days), false);
}

/** The days in @p v's service interval, which counts minutes of the wallclock calendar when that is on. */
static int32_t ServiceIntervalDays(const Vehicle *v)
{
	const int32_t interval = v->GetServiceInterval();
	return EconTime::UsingWallclockUnits() ? interval * EconTime::DAYS_IN_ECONOMY_WALLCLOCK_MONTH : interval;
}

/** Whether @p refusal still keeps @p v from looking for a depot: it came while @p v needed a service, and less than an interval ago. */
static bool RefusalHoldsSeek(const Vehicle *v, const PeepDepotRefusal &refusal)
{
	return refusal.needed && EconTime::CurDate() <= refusal.date + ServiceIntervalDays(v);
}

/** Moves each refusal's day with the economy date when it is shifted, so a refusal still holds for one service interval. */
void ShiftDepotRefusalDates(EconTime::DateDelta interval)
{
	for (auto &[vehicle, refusal] : _peep_world.depot_refusals) refusal.date += interval;
}

uint64_t UpdateDepotJobs(bool midnight)
{
	/* A train engine joined behind another stops being a front but keeps its index, so its base goes here on every side alike. */
	for (auto it = _peep_world.depot_bases.begin(); it != _peep_world.depot_bases.end();) {
		const Vehicle *v = Vehicle::GetIfValid(it->first);
		it = v != nullptr && IsBasedVehicle(v) ? std::next(it) : _peep_world.depot_bases.erase(it);
	}
	/* A refusal outlives its visit only to hold the vehicle's next depot search back. */
	for (auto it = _peep_world.depot_refusals.begin(); it != _peep_world.depot_refusals.end();) {
		const Vehicle *v = Vehicle::GetIfValid(it->first);
		const bool keep = v != nullptr && (IsBasedVehicle(v) || IsBasedAircraft(v)) && (v->IsInDepot() || RefusalHoldsSeek(v, it->second));
		it = keep ? std::next(it) : _peep_world.depot_refusals.erase(it);
	}
	btree::btree_map<DepotID, uint> based;
	/* Mechanics keep the hours of the vehicles based with them, round the clock for one with no line. */
	btree::btree_map<DepotID, std::optional<PeepHours>> based_hours;
	for (const PeepVehicleBase &counted : CountBasedVehicles()) {
		const Vehicle *v = counted.vehicle;
		if (v->IsInDepot() && IsDepotTile(v->tile)) _peep_world.depot_bases[v->index] = GetDepotIndex(v->tile);
		based[counted.depot]++;
		AddPeepHours(based_hours[counted.depot], counted.line != nullptr ? LinePeepHours(*counted.line) : PEEP_ALL_DAY);
	}

	uint64_t digest = _peep_world.depot_refusals.size();
	for (const Depot *depot : Depot::Iterate()) {
		if (!IsPeepDepot(depot->xy)) continue;
		const uint vehicles = based[depot->index];
		PeepDepot &counted = _peep_world.depots[depot->index];
		counted.vehicles = ClampTo<uint16_t>(vehicles);
		counted.jobs = ClampTo<uint16_t>(DEPOT_BASE_MECHANICS + vehicles / DEPOT_VEHICLES_PER_MECHANIC);
		const std::optional<PeepHours> hours = based_hours[depot->index];
		PeepRoster roster = PeepPostRoster(hours.value_or(PeepHours{}), 0, counted.jobs);
		SetPeepRoster(SiteKey(depot->xy), roster.open, std::move(roster.duties), roster.team);
		const PeepHeldJobs &held = SetCompanyJobs(depot->xy, counted.jobs, 0, midnight);
		digest = MixDigest(digest, (static_cast<uint64_t>(depot->index.base()) << 48) | (static_cast<uint64_t>(counted.jobs) << 32) | counted.credit);
		digest = MixDigest(digest, held.DayKept(0));
		digest = MixDigest(digest, PeepRosterDigest(SiteKey(depot->xy)));
	}
	SetWindowClassesDirty(WindowClass::VehicleDepot);
	return digest;
}

void OnPeepDepotRemoved(const Depot *depot)
{
	/* A line's vehicles based there move to its other depots. */
	MarkPeepCompanyJobs(PeepCompanyMark::Depots);
	ForgetPeepDepotTank(depot->index);
	for (auto it = _peep_world.depot_bases.begin(); it != _peep_world.depot_bases.end();) {
		it = it->second == depot->index ? _peep_world.depot_bases.erase(it) : std::next(it);
	}
	_peep_world.depots.erase(depot->index);
	CloseCompanySite(depot->xy);
}

static_assert(DEPOT_CREDIT_FULL == PEEP_STAFF_SHARE_FULL);

/** Whether the visit of @p v to the depot it stands in services it, adding the depot's share to its credit, or nothing when it is no depot vehicle. */
static std::optional<bool> DepotServicesVisit(const Vehicle *v)
{
	if (!IsBasedVehicle(v) || !IsDepotTile(v->tile)) return std::nullopt;
	const DepotID id = GetDepotIndex(v->tile);
	const auto counted = _peep_world.depots.find(id);
	/* Before the first count, a link check away, a depot works as fully staffed. */
	if (counted == _peep_world.depots.end()) return true;
	const auto workplace = _peep_world.buildings.find(Depot::Get(id)->xy);
	uint32_t &credit = counted->second.credit;
	/* A visit adds the share of the shift at their posts, so with a third there the depot services every third visit. */
	if (workplace != _peep_world.buildings.end() && workplace->second.jobs > 0) credit += PeepSiteShare(workplace->first, workplace->second);
	if (credit < DEPOT_CREDIT_FULL) return false;
	credit -= DEPOT_CREDIT_FULL;
	return true;
}

/** A visit by @p v to the depot or hangar it just entered, which services it when the site's credit reaches a whole one. Called before the visit's service. */
void OnPeepDepotVisit(const Vehicle *v)
{
	if (!_peep_world.populated) return;
	const std::optional<bool> serviced = IsBasedAircraft(v) ? PeepHangarServices(v) : DepotServicesVisit(v);
	if (!serviced.has_value()) return;
	if (*serviced) {
		_peep_world.depot_refusals.erase(v->index);
	} else {
		/* Not only a due date: a pending template replacement or a critical breakdown sends a vehicle back to a depot too. */
		_peep_world.depot_refusals[v->index] = {EconTime::CurDate(), v->NeedsServicing()};
	}
}

/** Whether a service of @p v in its depot goes ahead, so a visit its depot refused stays refused until it leaves. */
bool PeepDepotServices(const Vehicle *v)
{
	return !_peep_world.depot_refusals.contains(v->index);
}

/** Whether @p v holds off looking for a depot, since one refused it while due less than a service interval ago. */
bool PeepDepotHoldsSeek(const Vehicle *v)
{
	const auto it = _peep_world.depot_refusals.find(v->index);
	return it != _peep_world.depot_refusals.end() && RefusalHoldsSeek(v, it->second);
}

void AfterLoadDepotJobs()
{
	for (auto it = _peep_world.depot_bases.begin(); it != _peep_world.depot_bases.end();) {
		const Vehicle *v = Vehicle::GetIfValid(it->first);
		const Depot *depot = Depot::GetIfValid(it->second);
		/* Keeps a base whose vehicle stopped being a front, as the server does until its next midnight. */
		const bool stands = v != nullptr && depot != nullptr && IsPeepDepot(depot->xy);
		it = stands ? std::next(it) : _peep_world.depot_bases.erase(it);
	}
	for (auto it = _peep_world.depot_refusals.begin(); it != _peep_world.depot_refusals.end();) {
		it = Vehicle::IsValidID(it->first) ? std::next(it) : _peep_world.depot_refusals.erase(it);
	}
	for (auto it = _peep_world.depots.begin(); it != _peep_world.depots.end();) {
		const Depot *depot = Depot::GetIfValid(it->first);
		const bool stands = depot != nullptr && IsPeepDepot(depot->xy);
		it = stands ? std::next(it) : _peep_world.depots.erase(it);
	}
	for (const auto &[id, counted] : _peep_world.depots) RegisterIndustryWorkplace(Depot::Get(id)->xy, counted.jobs, 0, true);
}

/** A depot or HQ has jobs, so a station covering it lets off the workers who commute there, read from the map alone as station acceptance must be. */
void AddPeepJobsAcceptance(CargoArray &acceptance, CargoTypes &always_accepted)
{
	const CargoType workers = PeepCargo();
	if (!IsValidCargoType(workers)) return;
	acceptance[workers] += 8;
	always_accepted.Set(workers);
}

uint PeepDepotsOff()
{
	uint off = 0;
	for (const auto &[id, counted] : _peep_world.depots) {
		const Depot *depot = Depot::GetIfValid(id);
		if (depot == nullptr || !IsPeepDepot(depot->xy)) {
			off++;
			continue;
		}
		const auto workplace = _peep_world.buildings.find(depot->xy);
		const bool counted_off = counted.jobs != DEPOT_BASE_MECHANICS + counted.vehicles / DEPOT_VEHICLES_PER_MECHANIC || counted.credit >= DEPOT_CREDIT_FULL;
		if (workplace == _peep_world.buildings.end() || counted_off || workplace->second.jobs != counted.jobs || workplace->second.night_jobs != 0 ||
				workplace->second.night_workers != 0 || workplace->second.places != 0) {
			off++;
		}
	}
	for (const auto &[vehicle, depot] : _peep_world.depot_bases) {
		const Vehicle *v = Vehicle::GetIfValid(vehicle);
		const Depot *base = Depot::GetIfValid(depot);
		if (v == nullptr || base == nullptr || !IsPeepDepot(base->xy)) off++;
	}
	for (const auto &[vehicle, refusal] : _peep_world.depot_refusals) {
		if (!Vehicle::IsValidID(vehicle)) off++;
	}
	return off;
}

/**
 * The staff of the company workplace @p workplace at @p tile with its @p jobs. Locals are workers in already with a walk to work, and the leaving those
 * past a shift's jobs that the soonest midnight lets go.
 */
PeepStaffView PeepWorkplaceStaff(TileIndex tile, const PeepBuilding &workplace, uint jobs)
{
	PeepStaffView view;
	view.jobs = jobs;
	view.workers = workplace.workers;
	for (uint32_t index = workplace.first_worker; index != PEEP_NONE; index = _peep_world.peeps[index].next_worker) {
		const Peep &peep = _peep_world.peeps[index];
		if (peep.starting) {
			view.starting++;
		} else if (peep.home != INVALID_TILE && PeepCommuteWalk(peep, WalkPairSite::Locals).has_value()) {
			view.locals++;
		}
	}
	if (const PeepRoster *roster = PeepRosterAt(SiteKey(tile)); roster != nullptr) {
		view.shifts = PeepRosterShifts(*roster, _scaled_tick_counter);
		view.now = PeepRosterNow(*roster, _scaled_tick_counter);
	} else {
		view.now = {jobs, std::min(view.workers, jobs), true};
	}
	const auto held = _peep_world.company_held.find(tile);
	if (held == _peep_world.company_held.end()) return view;
	const int day_workers = workplace.workers - workplace.night_workers;
	for (uint midnights = 1; midnights <= COMPANY_HELD_DAYS; midnights++) {
		/* By the last midnight, today's count fills every held day. */
		const bool last = midnights == COMPANY_HELD_DAYS;
		const int day_kept = last ? workplace.jobs - workplace.night_jobs : held->second.DayKept(midnights);
		const int night_kept = last ? workplace.night_jobs : held->second.NightKept(midnights);
		const int leaving = std::max(day_workers - day_kept, 0) + std::max(workplace.night_workers - night_kept, 0);
		if (leaving == 0) continue;
		view.leaving = leaving;
		view.leave_days = midnights;
		break;
	}
	return view;
}

std::optional<PeepStaffView> PeepDepotWorkers(DepotID depot)
{
	const auto counted = _peep_world.depots.find(depot);
	if (counted == _peep_world.depots.end()) return std::nullopt;
	const auto workplace = _peep_world.buildings.find(Depot::Get(depot)->xy);
	if (workplace == _peep_world.buildings.end()) return std::nullopt;
	PeepStaffView view = PeepWorkplaceStaff(workplace->first, workplace->second, counted->second.jobs);
	view.vehicles = counted->second.vehicles;
	view.van_drivers = PeepVanCrew(Depot::Get(depot)->xy);
	return view;
}
