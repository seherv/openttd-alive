/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_hq.cpp Office staff at a company's HQ, counted from the vehicles it runs (DESIGN.md Company jobs, Company HQ). */

#include "../stdafx.h"
#include "peep_internal.h"
#include "../company_base.h"
#include "../object_base.h"
#include "../object_map.h"
#include "../vehicle_base.h"
#include "../window_func.h"
#include <vector>

#include "../safeguards.h"

/** Office staff every built HQ employs. */
static constexpr uint HQ_BASE_STAFF = 10;
/** An HQ takes one more office worker for each this many vehicles its company runs. */
static constexpr uint HQ_VEHICLES_PER_STAFF = 10;

/** Office staff of an HQ whose company runs @p vehicles. */
static uint16_t HqJobs(uint vehicles)
{
	return ClampTo<uint16_t>(HQ_BASE_STAFF + vehicles / HQ_VEHICLES_PER_STAFF);
}

uint64_t UpdateHqJobs(bool midnight)
{
	btree::btree_map<CompanyID, uint> running;
	for (const Vehicle *v : Vehicle::IterateFrontOnly()) {
		if (IsRunningVehicle(v)) running[v->owner]++;
	}
	/* An HQ cleared or moved without its hook firing still lets its staff go here, on every side alike. */
	std::vector<CompanyID> gone;
	for (const auto &[company, hq] : _peep_world.hqs) {
		const Company *c = Company::GetIfValid(company);
		if (c == nullptr || c->location_of_HQ != hq.tile) gone.push_back(company);
	}
	for (const CompanyID company : gone) OnPeepHqRemoved(company);

	uint64_t digest = 0;
	for (const Company *c : Company::Iterate()) {
		if (c->location_of_HQ == INVALID_TILE) continue;
		const uint vehicles = running[c->index];
		PeepHq &hq = _peep_world.hqs[c->index];
		hq.tile = c->location_of_HQ;
		hq.vehicles = ClampTo<uint16_t>(vehicles);
		hq.jobs = HqJobs(vehicles);
		const PeepHeldJobs &held = SetCompanyJobs(hq.tile, hq.jobs, 0, midnight);
		digest = MixDigest(digest, (static_cast<uint64_t>(c->index.base()) << 48) | (static_cast<uint64_t>(hq.jobs) << 32) | hq.tile.base());
		digest = MixDigest(digest, held.DayKept(0));
	}
	SetWindowClassesDirty(WindowClass::Company);
	return digest;
}

/** The HQ of @p company is gone, built over, moved or cleared with the company, so its staff lose their jobs at once, as at a closed industry. */
void OnPeepHqRemoved(CompanyID company)
{
	const auto hq = _peep_world.hqs.find(company);
	if (hq == _peep_world.hqs.end()) return;
	const TileIndex tile = hq->second.tile;
	_peep_world.hqs.erase(hq);
	CloseCompanySite(tile);
	SetWindowDirty(WindowClass::Company, company);
}

/** Whether the HQ on @p tile has anyone at work, so it posts mail as a house with residents does. */
bool PeepHqStaffed(TileIndex tile)
{
	const auto hq = _peep_world.hqs.find(GetTileOwner(tile));
	if (hq == _peep_world.hqs.end()) return false;
	const auto workplace = _peep_world.buildings.find(hq->second.tile);
	return workplace != _peep_world.buildings.end() && workplace->second.workers > 0;
}

void AfterLoadHqJobs()
{
	for (auto it = _peep_world.hqs.begin(); it != _peep_world.hqs.end();) {
		const Company *c = Company::GetIfValid(it->first);
		const bool stands = c != nullptr && c->location_of_HQ == it->second.tile;
		it = stands ? std::next(it) : _peep_world.hqs.erase(it);
	}
	for (const auto &[company, hq] : _peep_world.hqs) RegisterIndustryWorkplace(hq.tile, hq.jobs, 0, true);
}

uint PeepHqsOff()
{
	uint off = 0;
	for (const auto &[company, hq] : _peep_world.hqs) {
		const Company *c = Company::GetIfValid(company);
		const auto workplace = _peep_world.buildings.find(hq.tile);
		if (c == nullptr || c->location_of_HQ != hq.tile || hq.jobs != HqJobs(hq.vehicles) || workplace == _peep_world.buildings.end() ||
				workplace->second.jobs != hq.jobs || workplace->second.night_jobs != 0 || workplace->second.night_workers != 0 || workplace->second.places != 0) {
			off++;
		}
	}
	return off;
}

/** Whether a count listed the HQ of @p company, so its window shows the staff line. */
bool PeepHasHq(CompanyID company)
{
	return _peep_world.hqs.contains(company);
}

std::optional<PeepStaffView> PeepHqWorkers(CompanyID company)
{
	const auto hq = _peep_world.hqs.find(company);
	if (hq == _peep_world.hqs.end()) return std::nullopt;
	const auto workplace = _peep_world.buildings.find(hq->second.tile);
	if (workplace == _peep_world.buildings.end()) return std::nullopt;
	PeepStaffView view = PeepWorkplaceStaff(workplace->first, workplace->second, hq->second.jobs);
	view.vehicles = hq->second.vehicles;
	return view;
}
