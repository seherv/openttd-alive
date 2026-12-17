/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file economy.cpp Handling of the economy. */

#include "stdafx.h"
#include "company_cmd.h"
#include "company_func.h"
#include "coverage_view.h"
#include "command_func.h"
#include "industry.h"
#include "town.h"
#include "peeps/peep.h"
#include "peeps/peep_freight_book.h"
#include "peeps/peep_line.h"
#include "peeps/peep_loading.h"
#include "peeps/peep_crewboat.h"
#include "peeps/peep_portboat.h"
#include "peeps/peep_van.h"
#include "news_func.h"
#include "network/network.h"
#include "network/network_func.h"
#include "ai/ai.hpp"
#include "aircraft.h"
#include "aircraft_modular.h"
#include "ship.h"
#include "ship_depth.h"
#include "train.h"
#include "newgrf_engine.h"
#include "engine_base.h"
#include "ground_vehicle.hpp"
#include "newgrf_cargo.h"
#include "newgrf_sound.h"
#include "newgrf_industrytiles.h"
#include "newgrf_station.h"
#include "newgrf_airporttiles.h"
#include "newgrf_roadstop.h"
#include "object.h"
#include "strings_func.h"
#include "date_func.h"
#include "vehicle_func.h"
#include "sound_func.h"
#include "autoreplace_func.h"
#include "company_gui.h"
#include "signs_base.h"
#include "subsidy_base.h"
#include "subsidy_func.h"
#include "station_base.h"
#include "waypoint_base.h"
#include "economy_base.h"
#include "core/pool_func.hpp"
#include "core/backup_type.hpp"
#include "core/container_func.hpp"
#include "infrastructure_func.h"
#include "cargo_type.h"
#include "water.h"
#include "game/game.hpp"
#include "cargomonitor.h"
#include "goal_base.h"
#include "story_base.h"
#include "linkgraph/refresh.h"
#include "tracerestrict.h"
#include "tbtr_template_vehicle.h"
#include "tbtr_template_vehicle_func.h"
#include "scope_info.h"
#include "pathfinder/yapf/yapf_cache.h"
#include "debug_desync.h"
#include "event_logs.h"
#include "plans_func.h"
#include "order_backup.h"
#include "tile_cmd.h"
#include "vehicle_cmd.h"
#include "road_layout_func.h"
#include "script/api/script_event_types.hpp"
#include "widgets/station_widget.h"
#include "widgets/vehicle_widget.h"

#include "table/strings.h"
#include "table/pricebase.h"

#include <ranges>

#include "road_light.h"
#include "safeguards.h"


/* Initialize the cargo payment-pool */
CargoPaymentPool _cargo_payment_pool("CargoPayment");
INSTANTIATE_POOL_METHODS(CargoPayment)

/**
 * Multiply two integer values and shift the results to right.
 *
 * This function multiplies two integer values. The result is
 * shifted by the amount of shift to right.
 *
 * @param a The first integer
 * @param b The second integer
 * @param shift The amount to shift the value to right.
 * @return The shifted result
 */
static inline int32_t BigMulS(const int32_t a, const int32_t b, const uint8_t shift)
{
	return (int32_t)((int64_t)a * (int64_t)b >> shift);
}

typedef std::vector<Industry *> SmallIndustryList;

/**
 * Score info, values used for computing the detailed performance rating.
 */
const EnumIndexArray<ScoreInfo, ScoreID, ScoreID::End> _score_info = {
	ScoreInfo(100, 120), // ScoreID::Vehicles
	ScoreInfo(100, 80), // ScoreID::Stations
	ScoreInfo(100, 10000), // ScoreID::MinProfit
	ScoreInfo(50, 50000), // ScoreID::MinIncome
	ScoreInfo(100, 100000), // ScoreID::MaxIncome
	ScoreInfo(400, 40000), // ScoreID::Delivered
	ScoreInfo(50, 8), // ScoreID::Cargo
	ScoreInfo(50, 10000000), // ScoreID::Money
	ScoreInfo(50, 250000), // ScoreID::Loan
	ScoreInfo(0, 0), // ScoreID::Total
};

TypedIndexContainer<std::array<EnumIndexArray<int64_t, ScoreID, ScoreID::End>, MAX_COMPANIES>, CompanyID> _score_part;
Economy _economy;
Prices _price;
Money _additional_cash_required;
static PriceMultipliers _price_base_multiplier;

CargoScaler _town_cargo_scaler;

extern int GetAmountOwnedBy(const Company *c, Owner owner);

/**
 * Calculate the value of the assets of a company.
 *
 * @param c The company to calculate the value of.
 * @return The value of the assets of the company.
 */
static Money CalculateCompanyAssetValue(const Company *c)
{
	Money owned_shares_value = 0;

	for (const Company *co : Company::Iterate()) {
		int shares_owned = GetAmountOwnedBy(co, c->index);

		if (shares_owned > 0) owned_shares_value += (CalculateCompanyValueExcludingShares(co) / 4) * shares_owned;
	}

	return owned_shares_value + CalculateCompanyValueExcludingShares(c);
}

Money CalculateCompanyValueExcludingShares(const Company *c, bool including_loan)
{
	Owner owner = c->index;

	uint num = 0;

	for (const Station *st : Station::Iterate()) {
		if (st->owner == owner) num += CountBits(st->facilities.base());
	}

	Money value = num * _price[Price::StationValue] * 25;

	for (const Vehicle *v : Vehicle::Iterate()) {
		if (v->owner != owner) continue;
		if (HasBit(v->subtype, GVSF_VIRTUAL)) continue;

		if (v->type == VehicleType::Train ||
				v->type == VehicleType::Road ||
				(v->type == VehicleType::Aircraft && Aircraft::From(v)->IsNormalAircraft()) ||
				v->type == VehicleType::Ship) {
			value += v->value * 3 >> 1;
		}
	}

	return value;
}

/**
 * Calculate the value of the company. That is the value of all
 * assets (vehicles, stations) and money (including loan),
 * except when including_loan is \c false which is useful when
 * we want to calculate the value for bankruptcy.
 * @param c the company to get the value of.
 * @param including_loan include the loan in the company value.
 * @return the value of the company.
 */
Money CalculateCompanyValue(const Company *c, bool including_loan)
{
	Money value = CalculateCompanyAssetValue(c);

	/* Add real money value */
	if (including_loan) value -= c->current_loan;
	value += c->money;

	return std::max<Money>(value, 1);
}

/**
 * Calculate what you have to pay to take over a company.
 *
 * This is different from bankruptcy and company value, and involves a few
 * more parameters to make it more realistic.
 *
 * You have to pay for:
 * - The value of all the assets in the company.
 * - The loan the company has (the investors really want their money back).
 * - The profit for the next two years (if positive) based on the last four quarters.
 *
 * And on top of that, they walk away with all the money they have in the bank.
 *
 * @param c the company to get the value of.
 * @return The value of the company.
 */
Money CalculateHostileTakeoverValue(const Company *c)
{
	Money value = CalculateCompanyAssetValue(c);

	value += c->current_loan;
	/* Negative balance is basically a loan. */
	if (c->money < 0) {
		value += -c->money;
	}

	for (int quarter = 0; quarter < 4; quarter++) {
		value += std::max<Money>(c->old_economy[quarter].income + c->old_economy[quarter].expenses, 0) * 2;
	}

	return std::max<Money>(value, 1);
}

/**
 * if update is set to true, the economy is updated with this score
 *  (also the house is updated, should only be true in the on-tick event)
 * @param update the economy with calculated score
 * @param c company been evaluated
 * @return actual score of this company
 *
 */
int UpdateCompanyRatingAndValue(Company *c, bool update)
{
	Owner owner = c->index;
	int score = 0;

	_score_part[owner].fill(0);

	/* Count vehicles */
	{
		Money min_profit = 0;
		bool min_profit_first = true;
		uint num = 0;

		for (const Vehicle *v : Vehicle::IterateFrontOnly()) {
			if (v->owner != owner) continue;
			if (IsCompanyBuildableVehicleType(v) && v->IsPrimaryVehicle() && !HasBit(v->subtype, GVSF_VIRTUAL)) {
				if (v->profit_last_year > 0) num++; // For the vehicle score only count profitable vehicles
				if (v->economy_age > VEHICLE_PROFIT_MIN_AGE) {
					/* Find the vehicle with the lowest amount of profit */
					if (min_profit_first || min_profit > v->profit_last_year) {
						min_profit = v->profit_last_year;
						min_profit_first = false;
					}
				}
			}
		}

		min_profit >>= 8; // remove the fract part

		_score_part[owner][ScoreID::Vehicles] = num;
		/* Don't allow negative min_profit to show */
		if (min_profit > 0) {
			_score_part[owner][ScoreID::MinProfit] = min_profit;
		}
	}

	/* Count stations */
	{
		uint num = 0;
		for (const Station *st : Station::Iterate()) {
			/* Only count stations that are actually serviced */
			if (st->owner == owner && (st->time_since_load <= 20 || st->time_since_unload <= 20)) num += CountBits(st->facilities.base());
		}
		_score_part[owner][ScoreID::Stations] = num;
	}

	/* Generate statistics depending on recent income statistics */
	{
		int numec = std::min<uint>(c->num_valid_stat_ent, 12u);
		if (numec != 0) {
			auto [min_income, max_income] = std::ranges::minmax(c->old_economy | std::views::take(numec) | std::views::transform([](const auto &ce) { return ce.income + ce.expenses; }));

			if (min_income > 0) _score_part[owner][ScoreID::MinIncome] = min_income;
			_score_part[owner][ScoreID::MaxIncome] = max_income;
		}
	}

	/* Generate score depending on amount of transported cargo */
	{
		int numec = std::min<uint>(c->num_valid_stat_ent, 4u);
		if (numec != 0) {
			OverflowSafeInt64 total_delivered = 0;
			for (auto &ce : c->old_economy | std::views::take(numec)) total_delivered += ce.delivered_cargo.GetSum<OverflowSafeInt64>();

			_score_part[owner][ScoreID::Delivered] = total_delivered;
		}
	}

	/* Generate score for variety of cargo */
	{
		_score_part[owner][ScoreID::Cargo] = c->old_economy[0].delivered_cargo.GetCount();
	}

	/* Generate score for company's money */
	{
		if (c->money > 0) {
			_score_part[owner][ScoreID::Money] = c->money;
		}
	}

	/* Generate score for loan */
	{
		_score_part[owner][ScoreID::Loan] = _score_info[ScoreID::Loan].needed - c->current_loan;
	}

	/* Now we calculate the score for each item.. */
	{
		int total_score = 0;
		int s;
		score = 0;
		for (ScoreID i : EnumRange(ScoreID::End)) {
			/* Skip the total */
			if (i == ScoreID::Total) continue;
			/*  Check the score */
			s = Clamp<int64_t>(_score_part[owner][i], 0, _score_info[i].needed) * _score_info[i].score / _score_info[i].needed;
			score += s;
			total_score += _score_info[i].score;
		}

		_score_part[owner][ScoreID::Total] = score;

		/*  We always want the score scaled to SCORE_MAX (1000) */
		if (total_score != SCORE_MAX) score = score * SCORE_MAX / total_score;
	}

	if (update) {
		c->old_economy[0].performance_history = score;
		UpdateCompanyHQ(c->location_of_HQ, score);
		c->old_economy[0].company_value = CalculateCompanyValue(c);
	}

	SetWindowDirty(WindowClass::PerformanceDetail, 0);
	return score;
}

/**
 * Change the ownership of all the items of a company.
 * @param old_owner The company that gets removed.
 * @param new_owner The company to merge to, or INVALID_OWNER to remove the company.
 */
void ChangeOwnershipOfCompanyItems(Owner old_owner, Owner new_owner)
{
	/* We need to set _current_company to old_owner before we try to move
	 * the client. This is needed as it needs to know whether "you" really
	 * are the current local company. */
	AutoRestoreBackup cur_company(_current_company, old_owner);
	/* In all cases, make spectators of clients connected to that company */
	if (_networking) NetworkClientsToSpectators(old_owner);
	if (old_owner == _local_company) {
		/* Single player cheated to AI company.
		 * There are no spectators in singleplayer mode, so we must pick some other company. */
		assert(!_networking);
		OrderBackup::Reset();
		Backup<CompanyID> cur_company2(_current_company, FILE_LINE);
		for (const Company *c : Company::Iterate()) {
			if (c->index != old_owner) {
				SetLocalCompany(c->index);
				break;
			}
		}
		cur_company2.Restore();
		assert(old_owner != _local_company);
	}

	ClearOrderDestinationRefcountMap();

	assert(old_owner != new_owner);
	ChangeRoadLightOwner(old_owner, new_owner);

	{
		uint i;

		/* See if the old_owner had shares in other companies */
		for (const Company *c : Company::Iterate()) {
			for (i = 0; i < 4; i++) {
				if (c->share_owners[i] == old_owner) {
					/* Sell its shares */
					CommandCost res = Command<Commands::SellShareInCompany>::Do({DoCommandFlag::Execute, DoCommandFlag::Bankrupt}, c->index);
					/* Because we are in a DoCommand, we can't just execute another one and
					 *  expect the money to be removed. We need to do it ourself! */
					SubtractMoneyFromCompany(_current_company, res);
				}
			}
		}

		/* Sell all the shares that people have on this company */
		Backup<CompanyID> cur_company2(_current_company, FILE_LINE);
		Company *c = Company::Get(old_owner);
		for (i = 0; i < 4; i++) {
			if (c->share_owners[i] == INVALID_OWNER) continue;

			if (c->bankrupt_value == 0 && c->share_owners[i] == new_owner) {
				/* You are the one buying the company; so don't sell the shares back to you. */
				c->share_owners[i] = INVALID_OWNER;
			} else {
				cur_company2.Change(c->share_owners[i]);
				/* Sell the shares */
				CommandCost res = Command<Commands::SellShareInCompany>::Do({DoCommandFlag::Execute, DoCommandFlag::Bankrupt}, old_owner);
				/* Because we are in a DoCommand, we can't just execute another one and
				 *  expect the money to be removed. We need to do it ourself! */
				SubtractMoneyFromCompany(_current_company, res);
			}
		}
		cur_company2.Restore();
	}

	/* Temporarily increase the company's money, to be sure that
	 * removing their property doesn't fail because of lack of money.
	 * Not too drastically though, because it could overflow */
	if (new_owner == INVALID_OWNER) {
		Company::Get(old_owner)->money = UINT64_MAX >> 2; // jackpot ;p
	}

	for (Subsidy *s : Subsidy::Iterate()) {
		if (s->awarded == old_owner) {
			if (new_owner == INVALID_OWNER) {
				delete s;
			} else {
				s->awarded = new_owner;
			}
		}
	}

	/* Take care of rating and transport rights in towns */
	for (Town *t : Town::Iterate()) {
		/* If a company takes over, give the ratings to that company. */
		if (new_owner != INVALID_OWNER) {
			if (t->have_ratings.Test(old_owner)) {
				if (!t->have_ratings.Test(new_owner) || t->ratings[old_owner] > t->ratings[new_owner]) HandOverPeepStrandingDebt(t->index, old_owner, new_owner);
				if (t->have_ratings.Test(new_owner)) {
					/* use max of the two ratings. */
					t->ratings[new_owner] = std::max(t->ratings[new_owner], t->ratings[old_owner]);
				} else {
					t->have_ratings.Set(new_owner);
					t->ratings[new_owner] = t->ratings[old_owner];
				}
			}
		}

		/* Reset the ratings for the old owner */
		t->ratings[old_owner] = RATING_INITIAL;
		t->have_ratings.Reset(old_owner);

		/* Transfer exclusive rights */
		if (t->exclusive_counter > 0 && t->exclusivity == old_owner) {
			if (new_owner != INVALID_OWNER) {
				t->exclusivity = new_owner;
			} else {
				t->exclusive_counter = 0;
				t->exclusivity = CompanyID::Invalid();
			}
		}
	}

	/* A van is the game's own, so it never passes to a new owner. */
	DeleteCompanyVans(old_owner);
	DeleteCompanyCrewBoats(old_owner);
	DeleteCompanyPortBoats(old_owner);

	{
		for (Vehicle *v : Vehicle::Iterate()) {
			if (v->owner == old_owner && IsCompanyBuildableVehicleType(v->type)) {
				if (new_owner == INVALID_OWNER) {
					if (v->Previous() == nullptr) {
						if (IsInfrastructureSharingEnabled(VehicleType::Train) && v->type == VehicleType::Train && Train::From(v)->IsFrontEngine() && !Train::From(v)->IsVirtual()) {
							DeleteVisibleTrain(Train::From(v));
						} else {
							delete v;
						}
					}
				} else {
					if (v->IsEngineCountable()) GroupStatistics::CountEngine(v, -1);
					if (v->IsPrimaryVehicle()) GroupStatistics::CountVehicle(v, -1);
				}
			}
		}
	}

	/* In all cases clear replace engine rules.
	 * Even if it was copied, it could interfere with new owner's rules */
	RemoveAllEngineReplacementForCompany(Company::Get(old_owner));

	if (new_owner == INVALID_OWNER) {
		RemoveAllGroupsForCompany(old_owner);
	} else {
		Company *c = Company::Get(new_owner);
		for (Group *g : Group::Iterate()) {
			if (g->owner == old_owner) {
				g->owner = new_owner;
				g->number = c->freegroups.UseID(c->freegroups.NextID());
			}
		}
	}

	/* Change ownership of vehicles */
	if (new_owner != INVALID_OWNER) {
		Company *new_company = Company::Get(new_owner);

		/* Override company settings to new company defaults in case we need to convert them.
		 * This is required as the CmdChangeServiceInt doesn't copy the supplied value when it is non-custom
		 */
		{
			Company *old_company = Company::Get(old_owner);

			old_company->settings.vehicle.servint_aircraft = new_company->settings.vehicle.servint_aircraft;
			old_company->settings.vehicle.servint_trains = new_company->settings.vehicle.servint_trains;
			old_company->settings.vehicle.servint_roadveh = new_company->settings.vehicle.servint_roadveh;
			old_company->settings.vehicle.servint_ships = new_company->settings.vehicle.servint_ships;
		}

		for (Vehicle *v : Vehicle::Iterate()) {
			if (v->owner == old_owner && IsCompanyBuildableVehicleType(v->type)) {
				/* Correct default values of interval settings while maintaining custom set ones.
				 * This prevents invalid values on mismatching company defaults being accepted.
				 */
				if (!v->ServiceIntervalIsCustom()) {
					/* Technically, passing the interval is not needed as the command will query the default value itself.
					 * However, do not rely on that behaviour.
					 */
					int interval = DefaultServiceInterval(new_company, v);
					Command<Commands::ChangeServiceInterval>::Do({DoCommandFlag::Execute, DoCommandFlag::Bankrupt}, v->index, interval, false, new_company->settings.vehicle.servint_ispercent);
				}

				v->owner = new_owner;

				/* Owner changes, clear cache */
				v->colourmap = PAL_NONE;
				v->InvalidateNewGRFCache();
				v->InvalidateImageCache();

				if (v->IsEngineCountable()) {
					GroupStatistics::CountEngine(v, 1);
				}
				if (v->IsPrimaryVehicle() && !HasBit(v->subtype, GVSF_VIRTUAL)) {
					GroupStatistics::CountVehicle(v, 1);
					auto &unitidgen = new_company->freeunits[v->type];
					v->unitnumber = unitidgen.UseID(unitidgen.NextID());
				}
			}
		}

		if (new_owner != INVALID_OWNER) GroupStatistics::UpdateAutoreplace(new_owner);
	} else {
		/* Depending on sharing settings, other companies could be affected too.
		 * Let the infrastructure sharing code handle this. */
		HandleSharingCompanyDeletion(old_owner);
	}
	TraceRestrictUpdateCompanyID(old_owner, new_owner);

	/* Change ownership of template vehicles */
	if (new_owner == INVALID_OWNER) {
		ReindexTemplateReplacementsRecursiveGuard guard;
		for (TemplateVehicle *tv : TemplateVehicle::Iterate()) {
			if (tv->owner == old_owner && tv->Prev() == nullptr) {
				RemoveTemplateReplacementsReferencingTemplate(tv->index);
				delete tv;
			}
		}
	} else {
		for (TemplateVehicle *tv : TemplateVehicle::Iterate()) {
			if (tv->owner == old_owner) tv->owner = new_owner;
		}
	}

	/*  Change ownership of tiles */
	StartRemoveOrderFromAllVehiclesBatch();
	{
		TileIndex tile(0);
		do {
			ChangeTileOwner(tile, old_owner, new_owner);
		} while (++tile != Map::Size());

		if (new_owner != INVALID_OWNER) {
			/* Update all signals because there can be new segment that was owned by two companies
			 * and signals were not propagated
			 * Similar with crossings - it is needed to bar crossings that weren't before
			 * because of different owner of crossing and approaching train */

			UpdateAllBlockSignals(new_owner);
		} else if (IsInfrastructureSharingEnabled(VehicleType::Train)) {
			/* tracks are being removed while sharing is enabled.
			 * Thus, update all signals and crossings. */
			UpdateAllBlockSignals();
		}
		/* Update any signals in the buffer */
		UpdateSignalsInBuffer();
	}
	StopRemoveOrderFromAllVehiclesBatch();

	/* Add airport infrastructure count of the old company to the new one. */
	if (new_owner != INVALID_OWNER) Company::Get(new_owner)->infrastructure.airport += Company::Get(old_owner)->infrastructure.airport;

	/* convert owner of stations (including deleted ones, but excluding buoys) */
	for (Station *st : Station::Iterate()) {
		if (st->owner == old_owner) {
			/* if a company goes bankrupt, set owner to OWNER_NONE so the sign doesn't disappear immediately
			 * also, drawing station window would cause reading invalid company's colour */
			st->owner = new_owner == INVALID_OWNER ? OWNER_NONE : new_owner;
		}
	}
	NoteCoverageViewCatchmentChange();

	/* do the same for waypoints (we need to do this here so deleted waypoints are converted too) */
	for (Waypoint *wp : Waypoint::Iterate()) {
		if (wp->owner == old_owner) {
			wp->owner = new_owner == INVALID_OWNER ? OWNER_NONE : new_owner;
		}
	}

	for (Sign *si : Sign::Iterate()) {
		if (si->owner == old_owner) si->owner = new_owner == INVALID_OWNER ? OWNER_NONE : new_owner;
	}

	/* Remove Game Script created Goals, CargoMonitors and Story pages. */
	for (Goal *g : Goal::Iterate()) {
		if (g->company == old_owner) delete g;
	}

	ClearCargoPickupMonitoring(old_owner);
	ClearCargoDeliveryMonitoring(old_owner);

	for (StoryPage *sp : StoryPage::Iterate()) {
		if (sp->company == old_owner) delete sp;
	}

	/* Change colour of existing windows */
	if (new_owner != INVALID_OWNER) ChangeWindowOwner(old_owner, new_owner);

	/* Change owner of deferred cargo payments */
	ChangeOwnershipOfCargoPacketDeferredPayments(old_owner, new_owner);

	ForgetPeepCompany(old_owner, new_owner);
	/* A merger hands the successor vehicles to run and stations its orders stop at. */
	MarkPeepCompanyJobs({PeepCompanyMark::Depots, PeepCompanyMark::Hqs, PeepCompanyMark::Stations});

	IntialiseOrderDestinationRefcountMap();

	YapfNotifyTrackLayoutChange(INVALID_TILE, INVALID_TRACK);

	NotifyRoadLayoutChanged();

	InvalidateTemplateReplacementImages();

	if (new_owner != INVALID_OWNER) {
		AppendSpecialEventsLogEntry(fmt::format("Company merge: old: {}, new {}", old_owner, new_owner));
	} else {
		AppendSpecialEventsLogEntry(fmt::format("Company deletion: old: {}", old_owner));
	}

	RegisterGameEvents(new_owner != INVALID_OWNER ? GEF_COMPANY_MERGE : GEF_COMPANY_DELETE);

	MarkWholeScreenDirty();

	extern void MarkAllViewportMapLandscapesDirty();
	MarkAllViewportMapLandscapesDirty();

	InvalidatePlanCaches();
}

/**
 * Check for bankruptcy of a company. Called every three months.
 * @param c Company to check.
 */
static void CompanyCheckBankrupt(Company *c)
{
	/* If "Infinite money" setting is on, companies should not go bankrupt. */
	if (_settings_game.difficulty.infinite_money) return;

	/*  If the company has money again, it does not go bankrupt */
	if (c->bankrupt_flags & CBRF_SALE) return;
	if (c->money - c->current_loan >= -c->GetMaxLoan()) {
		int previous_months_of_bankruptcy = CeilDiv(c->months_of_bankruptcy, 3);
		c->months_of_bankruptcy = 0;
		c->bankrupt_asked = CompanyMask{};
		CloseWindowById(WindowClass::BuyCompany, c->index);
		if (previous_months_of_bankruptcy != 0) CompanyAdminUpdate(c);
		return;
	}

	c->months_of_bankruptcy++;

	switch (c->months_of_bankruptcy) {
		/* All the boring cases (months) with a bad balance where no action is taken */
		case 0:
		case 1:
		case 2:
		case 3:

		case 5:
		case 6:

		case 8:
		case 9:
			break;

		/* Warn about bankruptcy after 3 months */
		case 4: {
			auto cni = std::make_unique<CompanyNewsInformation>(STR_NEWS_COMPANY_IN_TROUBLE_TITLE, c);
			EncodedString headline = GetEncodedString(STR_NEWS_COMPANY_IN_TROUBLE_DESCRIPTION, cni->company_name);
			AddCompanyNewsItem(std::move(headline), std::move(cni));
			AI::BroadcastNewEvent(new ScriptEventCompanyInTrouble(c->index));
			Game::NewEvent(new ScriptEventCompanyInTrouble(c->index));
			break;
		}

		/* Offer company for sale after 6 months */
		case 7: {
			/* Don't consider the loan */
			Money val = CalculateCompanyValue(c, false);

			c->bankrupt_value = val;
			c->bankrupt_asked = CompanyMask{}.Set(c->index); // Don't ask the owner
			c->bankrupt_timeout = 0;

			/* The company assets should always have some value */
			assert(c->bankrupt_value > 0);
			break;
		}

		/* Bankrupt company after 6 months (if the company has no value) or latest
		 * after 9 months (if it still had value after 6 months) */
		default:
		case 10: {
			if (!_networking && _local_company == c->index) {
				/* If we are in singleplayer mode, leave the company playing. Eg. there
				 * is no THE-END, otherwise mark the client as spectator to make sure
				 * they are no longer in control of this company. However... when you
				 * join another company (cheat) the "unowned" company can bankrupt. */
				c->bankrupt_asked.Set();
				break;
			}

			/* Actually remove the company, but not when we're a network client.
			 * In case of network clients we will be getting a command from the
			 * server. It is done in this way as we are called from the
			 * StateGameLoop which can't change the current company, and thus
			 * updating the local company triggers an assert later on. In the
			 * case of a network game the command will be processed at a time
			 * that changing the current company is okay. In case of single
			 * player we are sure (the above check) that we are not the local
			 * company and thus we won't be moved. */
			if (!_networking || _network_server) {
				Command<Commands::CompanyControl>::Post(CompanyCtrlAction::Delete, c->index, CompanyRemoveReason::Bankrupt, ClientID::Invalid, {});
				return;
			}
			break;
		}
	}

	if (CeilDiv(c->months_of_bankruptcy, 3) != CeilDiv(c->months_of_bankruptcy - 1, 3)) CompanyAdminUpdate(c);
}

/**
 * Update the finances of all companies.
 * Pay for the stations, update the history graph, update ratings and company values, and deal with bankruptcy.
 */
static void CompaniesGenStatistics()
{
	/* Check for bankruptcy each month */
	for (Company *c : Company::Iterate()) {
		CompanyCheckBankrupt(c);
	}

	/* Pay Infrastructure Maintenance, if enabled */
	if (_settings_game.economy.infrastructure_maintenance) {
		/* Improved monthly infrastructure costs. */
		for (const Company *c : Company::Iterate()) {
			CommandCost cost(ExpensesType::Property);
			uint32_t rail_total = c->infrastructure.GetRailTotal();
			for (RailType rt : EnumRange(RAILTYPE_END)) {
				if (c->infrastructure.rail[rt] != 0) cost.AddCost(RailMaintenanceCost(rt, c->infrastructure.rail[rt], rail_total));
			}
			cost.AddCost(SignalMaintenanceCost(c->infrastructure.signal));
			uint32_t road_total = c->infrastructure.GetRoadTotal();
			uint32_t tram_total = c->infrastructure.GetTramTotal();
			for (RoadType rt : EnumRange(ROADTYPE_END)) {
				if (c->infrastructure.road[rt] != 0) cost.AddCost(RoadMaintenanceCost(rt, c->infrastructure.road[rt], RoadTypeIsRoad(rt) ? road_total : tram_total));
			}
			cost.AddCost(CanalMaintenanceCost(c->infrastructure.water));
			cost.AddCost(StationMaintenanceCost(c->infrastructure.station));
			cost.AddCost(AirportMaintenanceCost(c->index));

			SubtractMoneyFromCompany(c->index, cost);
		}
	}

	/* Only run the economic statistics and update company stats every 3rd economy month (1st of quarter). */
	if ((EconTime::CurMonth() % 3) != 0) return;

	for (Company *c : Company::Iterate()) {
		/* Drop the oldest history off the end */
		std::copy_backward(c->old_economy.data(), c->old_economy.data() + MAX_HISTORY_QUARTERS - 1, c->old_economy.data() + MAX_HISTORY_QUARTERS);
		c->old_economy[0] = c->cur_economy;
		c->cur_economy = {};

		if (c->num_valid_stat_ent != MAX_HISTORY_QUARTERS) c->num_valid_stat_ent++;

		UpdateCompanyRatingAndValue(c, true);
		if (c->block_preview != 0) c->block_preview--;
	}

	SetWindowDirty(WindowClass::IncomeGraph, 0);
	SetWindowDirty(WindowClass::OperatingProfitGraph, 0);
	SetWindowDirty(WindowClass::DeliveredCargoGraph, 0);
	SetWindowDirty(WindowClass::PerformanceGraph, 0);
	SetWindowDirty(WindowClass::CompanyValueGraph, 0);
	SetWindowDirty(WindowClass::CompanyLeague, 0);
}

/**
 * Add monthly inflation
 * @param check_year Shall the inflation get stopped after 170 years?
 * @return true if inflation is maxed and nothing was changed
 */
bool AddInflation(bool check_year)
{
	/* The cargo payment inflation differs from the normal inflation, so the
	 * relative amount of money you make with a transport decreases slowly over
	 * the 170 years. After a few hundred years we reach a level in which the
	 * games will become unplayable as the maximum income will be less than
	 * the minimum running cost.
	 *
	 * Furthermore there are a lot of inflation related overflows all over the
	 * place. Solving them is hardly possible because inflation will always
	 * reach the overflow threshold some day. So we'll just perform the
	 * inflation mechanism during the first 170 years (the amount of years that
	 * one had in the original TTD) and stop doing the inflation after that
	 * because it only causes problems that can't be solved nicely and the
	 * inflation doesn't add anything after that either; it even makes playing
	 * it impossible due to the diverging cost and income rates.
	 */
	if (_settings_game.economy.inflation_fixed_dates) {
		if (check_year && (CalTime::CurYear() < CalTime::ORIGINAL_BASE_YEAR || CalTime::CurYear() >= CalTime::ORIGINAL_MAX_YEAR)) return true;
	} else {
		if (check_year && (CalTime::CurYear() - _settings_game.game_creation.starting_year) >= (CalTime::ORIGINAL_MAX_YEAR - CalTime::ORIGINAL_BASE_YEAR)) return true;
	}

	if (_economy.inflation_prices == MAX_INFLATION || _economy.inflation_payment == MAX_INFLATION) return true;

	/* Approximation for (100 + infl_amount)% ** (1 / 12) - 100%
	 * scaled by 65536
	 * 12 -> months per year
	 * This is only a good approximation for small values
	 */
	_economy.inflation_prices  += (_economy.inflation_prices  * _economy.infl_amount    * 54) >> 16;
	_economy.inflation_payment += (_economy.inflation_payment * _economy.infl_amount_pr * 54) >> 16;

	if (_economy.inflation_prices > MAX_INFLATION) _economy.inflation_prices = MAX_INFLATION;
	if (_economy.inflation_payment > MAX_INFLATION) _economy.inflation_payment = MAX_INFLATION;

	return false;
}

/** The price factor in eighths for a running or construction costs difficulty @p level, medium being 8. */
uint DifficultyCostEighths(uint level)
{
	switch (level) {
		case 0: return 6;
		case 1: return 8;
		case 2: return 9;
		default: NOT_REACHED();
	}
}

/**
 * Computes all prices, payments and maximum loan.
 */
void RecomputePrices()
{
	/* Setup maximum loan as a rounded down multiple of LOAN_INTERVAL. */
	_economy.max_loan = ((uint64_t)_settings_game.difficulty.max_loan * _economy.inflation_prices >> 16) / LOAN_INTERVAL * LOAN_INTERVAL;

	/* Setup price bases */
	for (Price i : EnumRange(Price::End)) {
		Money price = _price_base_specs[i].start_price;

		/* Apply difficulty settings */
		uint mod = 1;
		switch (_price_base_specs[i].category) {
			case PriceCategory::Running:
				mod = _settings_game.difficulty.vehicle_costs;
				break;

			case PriceCategory::Construction:
				mod = _settings_game.difficulty.construction_cost;
				break;

			default: break;
		}
		price *= DifficultyCostEighths(mod);

		/* Apply inflation */
		price = (int64_t)price * _economy.inflation_prices;

		/* Apply newgrf modifiers, remove fractional part of inflation, and normalise on medium difficulty. */
		int shift = _price_base_multiplier[i] - 16 - 3;
		if (shift >= 0) {
			price <<= shift;
		} else {
			price >>= -shift;
		}

		/* Make sure the price does not get reduced to zero.
		 * Zero breaks quite a few commands that use a zero
		 * cost to see whether something got changed or not
		 * and based on that cause an error. When the price
		 * is zero that fails even when things are done. */
		if (price == 0) {
			price = Clamp(_price_base_specs[i].start_price, -1, 1);
			/* No base price should be zero, but be sure. */
			assert(price != 0);
		}
		/* Store value */
		_price[i] = price;
	}

	/* Setup cargo payment */
	for (CargoSpec *cs : CargoSpec::Iterate()) {
		cs->current_payment = (cs->initial_payment * (int64_t)_economy.inflation_payment) >> 16;
	}

	SetWindowClassesDirty(WindowClass::BuildVehicle);
	SetWindowClassesDirty(WindowClass::BuildVirtualTrain);
	SetWindowClassesDirty(WindowClass::ReplaceVehicle);
	SetWindowClassesDirty(WindowClass::VehicleDetails);
	SetWindowClassesDirty(WindowClass::CompanyInfrastructure);
	InvalidateWindowData(WindowClass::CargoPaymentRatesGraph, 0);
}

/** Let all companies pay the monthly interest on their loan. */
static void CompaniesPayInterest()
{
	for (const Company *c : Company::Iterate()) {
		/* Over a year the paid interest should be "loan * interest percentage",
		 * but... as that number is likely not dividable by 12 (pay each month),
		 * one needs to account for that in the monthly fee calculations.
		 *
		 * To easily calculate what one should pay "this" month, you calculate
		 * what (total) should have been paid up to this month and you subtract
		 * whatever has been paid in the previous months. This will mean one month
		 * it'll be a bit more and the other it'll be a bit less than the average
		 * monthly fee, but on average it will be exact.
		 *
		 * In order to prevent cheating or abuse (just not paying interest by not
		 * taking a loan) we make companies pay interest on negative cash as well,
		 * except if infinite money is enabled.
		 */
		Money yearly_fee = c->current_loan * _economy.interest_rate / 100;
		Money available_money = GetAvailableMoney(c->index);
		if (available_money < 0) {
			yearly_fee += -available_money * _economy.interest_rate / 100;
		}
		Money up_to_previous_month = yearly_fee * EconTime::CurMonth() / 12;
		Money up_to_this_month = yearly_fee * (EconTime::CurMonth() + 1) / 12;

		SubtractMoneyFromCompany(c->index, CommandCost(ExpensesType::LoanInterest, up_to_this_month - up_to_previous_month));

		SubtractMoneyFromCompany(c->index, CommandCost(ExpensesType::Other, _price[Price::StationValue] >> 2));
	}
}

static void HandleEconomyFluctuations()
{
	if (_settings_game.difficulty.economy != 0) {
		/* When economy is Fluctuating, decrease counter */
		_economy.fluct--;
	} else if (EconomyIsInRecession()) {
		/* When it's Steady and we are in recession, end it now */
		_economy.fluct = -12;
	} else {
		/* No need to do anything else in other cases */
		return;
	}

	if (_economy.fluct == 0) {
		_economy.fluct = -(int)GB(Random(), 0, 2);
		AddNewsItem(GetEncodedString(STR_NEWS_BEGIN_OF_RECESSION), NewsType::Economy, NewsStyle::Normal, {});
	} else if (_economy.fluct == -12) {
		_economy.fluct = GB(Random(), 0, 8) + 312;
		AddNewsItem(GetEncodedString(STR_NEWS_END_OF_RECESSION), NewsType::Economy, NewsStyle::Normal, {});
	}
}


/**
 * Reset changes to the price base multipliers.
 */
void ResetPriceBaseMultipliers()
{
	_price_base_multiplier.fill(0);
}

/**
 * Change a price base by the given factor.
 * The price base is altered by factors of two.
 * NewBaseCost = OldBaseCost * 2^n
 * @param price Index of price base to change.
 * @param factor Amount to change by.
 */
void SetPriceBaseMultiplier(Price price, int factor)
{
	assert(price < Price::End);
	_price_base_multiplier[price] = Clamp(factor, MIN_PRICE_MODIFIER, MAX_PRICE_MODIFIER);
}

/**
 * Initialize the variables that will maintain the daily industry change system.
 * @param init_counter specifies if the counter is required to be initialized
 */
void StartupIndustryDailyChanges(bool init_counter)
{
	/* After getting map size, it needs to be scaled appropriately and divided by 31,
	 * which stands for the days in a month.
	 * Using just 31 will make it so that a monthly reset (based on the real number of days of that month)
	 * would not be needed.
	 * Since it is based on "fractional parts", the leftover days will not make much of a difference
	 * on the overall total number of changes performed */
	_economy.industry_daily_increment = (Map::Size() * _settings_game.economy.industry_event_rate) / (31 * 100);

	if (init_counter) {
		/* A new game or a savegame from an older version will require the counter to be initialized */
		_economy.industry_daily_change_counter = 0;
	}
}

void StartupEconomy()
{
	_economy.interest_rate = _settings_game.difficulty.initial_interest;
	_economy.infl_amount = _settings_game.difficulty.initial_interest;
	_economy.infl_amount_pr = std::max(0, _settings_game.difficulty.initial_interest - 1);
	_economy.fluct = GB(Random(), 0, 8) + 168;

	if (_settings_game.economy.inflation && _settings_game.economy.inflation_fixed_dates) {
		/* Apply inflation that happened before our game start year. */
		int months = (std::min(CalTime::CurYear(), CalTime::ORIGINAL_MAX_YEAR) - CalTime::ORIGINAL_BASE_YEAR).base() * 12;
		for (int i = 0; i < months; i++) {
			AddInflation(false);
		}
	}

	/* Set up prices */
	RecomputePrices();

	StartupIndustryDailyChanges(true); // As we are starting a new game, initialize the counter too

}

/**
 * Resets economy to initial values
 */
void InitializeEconomy()
{
	_economy.inflation_prices = _economy.inflation_payment = 1 << 16;
	ClearCargoPickupMonitoring();
	ClearCargoDeliveryMonitoring();
}

/**
 * Determine a certain price
 * @param index Price base
 * @param cost_factor Price factor
 * @param grf_file NewGRF to use local price multipliers from.
 * @param shift Extra bit shifting after the computation
 * @return Price
 */
Money GetPrice(Price index, uint cost_factor, const GRFFile *grf_file, int shift)
{
	if (index >= Price::End) return 0;

	Money cost = _price[index] * cost_factor;
	if (grf_file != nullptr) shift += grf_file->price_base_multipliers[index];

	if (shift >= 0) {
		cost <<= shift;
	} else {
		cost >>= -shift;
	}

	return cost;
}

Money GetTransportedGoodsIncome(uint num_pieces, uint dist, uint16_t transit_periods, CargoType cargo_type)
{
	const CargoSpec *cs = CargoSpec::Get(cargo_type);
	if (!cs->IsValid()) {
		/* User changed newgrfs and some vehicle still carries some cargo which is no longer available. */
		return 0;
	}

	/* Scale transit periods according to the game setting. We also pass this scaled value to the NewGRF callback. */
	transit_periods = ScaleByPercentage<uint16_t, uint32_t>(transit_periods, _settings_game.economy.cargo_aging_rate);

	/* Use callback to calculate cargo profit, if available */
	if (cs->callback_mask.Test(CargoCallbackMask::ProfitCalc)) {
		uint32_t var18 = ClampTo<uint16_t>(dist) | (ClampTo<uint8_t>(num_pieces) << 16) | (ClampTo<uint8_t>(transit_periods) << 24);
		uint16_t callback = GetCargoCallback(CBID_CARGO_PROFIT_CALC, 0, var18, cs);
		if (callback != CALLBACK_FAILED) {
			int result = GB(callback, 0, 14);

			/* Simulate a 15 bit signed value */
			if (HasBit(callback, 14)) result -= 0x4000;

			/* "The result should be a signed multiplier that gets multiplied
			 * by the amount of cargo moved and the price factor, then gets
			 * divided by 8192." */
			return result * num_pieces * cs->current_payment / 8192;
		}
	}

	static const int MIN_TIME_FACTOR = 31;
	static const int MAX_TIME_FACTOR = 255;
	static const int TIME_FACTOR_FRAC_BITS = 4;
	static const int TIME_FACTOR_FRAC = 1 << TIME_FACTOR_FRAC_BITS;

	if (_settings_game.economy.payment_algorithm == CPA_TRADITIONAL) transit_periods = std::min<uint16_t>(transit_periods, 0xFFu);

	const int periods1 = cs->transit_periods[0];
	const int periods2 = cs->transit_periods[1];
	const int periods_over_periods1 = std::max(transit_periods - periods1, 0);
	const int periods_over_periods2 = std::max(periods_over_periods1 - periods2, 0);
	int periods_over_max = MIN_TIME_FACTOR - MAX_TIME_FACTOR;
	if (periods2 > -periods_over_max) {
		periods_over_max += transit_periods - periods1;
	} else {
		periods_over_max += 2 * (transit_periods - periods1) - periods2;
	}

	/*
	 * The time factor is calculated based on the time it took
	 * (transit_periods) compared two cargo-depending values. The
	 * range is divided into four parts:
	 *
	 *  - constant for fast transits
	 *  - linear decreasing with time with a slope of -1 for medium transports
	 *  - linear decreasing with time with a slope of -2 for slow transports
	 *  - after hitting MIN_TIME_FACTOR, the time factor will be asymptotically decreased to a limit of 1 with a scaled 1/(x+1) function.
	 *
	 */
	if (periods_over_max > 0) {
		const int time_factor = std::max(2 * MIN_TIME_FACTOR * TIME_FACTOR_FRAC * TIME_FACTOR_FRAC / (periods_over_max + 2 * TIME_FACTOR_FRAC), 1); // MIN_TIME_FACTOR / (x/(2 * TIME_FACTOR_FRAC) + 1) + 1, expressed as fixed point with TIME_FACTOR_FRAC_BITS.
		return BigMulS(dist * time_factor * num_pieces, cs->current_payment, 21 + TIME_FACTOR_FRAC_BITS);
	} else {
		const int time_factor = std::max(MAX_TIME_FACTOR - periods_over_periods1 - periods_over_periods2, MIN_TIME_FACTOR);
		return BigMulS(dist * time_factor * num_pieces, cs->current_payment, 21);
	}
}

/** The industries we've currently brought cargo to. */
static SmallIndustryList _cargo_delivery_destinations;

template <class F>
void ForAcceptingIndustries(const Station *st, CargoType cargo_type, IndustryID source, CompanyID company, F&& f) {
	for (const auto &i : st->industries_near) {
		Industry *ind = i.industry;
		if (ind->index == source) continue;

		int cargo_index = ind->GetCargoAcceptedIndex(cargo_type);
		/* Check if matching cargo has been found */
		if (cargo_index < 0) continue;

		/* Check if industry temporarily refuses acceptance */
		if (IndustryTemporarilyRefusesCargo(ind, cargo_type)) continue;

		if (ind->exclusive_supplier != INVALID_OWNER && ind->exclusive_supplier != st->owner) continue;

		/* The station's owner switched it off as a taker of this cargo (DESIGN.md Industry orders). */
		if (IsPeepTakerOff(st->index, cargo_type, ind->index)) continue;

		if (!f(ind, ind->accepted[cargo_index])) break;
	}
}

/** One taker of a delivery at a station: an industry's input with room, or the company's tanks or credits there with none, how much the split weighs it, and what it gives it. */
struct DeliveryTaker {
	Industry *ind;
	Industry::AcceptedCargo *acc;
	uint room;
	uint64_t weight;
	uint given = 0;
};

/**
 * Split @p num_pieces among @p takers by their weights, none past its room. What a full one cannot hold goes round again. A taker of weight 0 gets nothing.
 * A remainder short of a unit each goes by chance in proportion to the fractions. Unloading delivers a packet at a time, often a unit or two,
 * so the largest fractions would win every time.
 * @return What the split gave out.
 */
static uint SplitDelivery(std::span<DeliveryTaker> takers, uint num_pieces)
{
	uint left = num_pieces;
	static std::vector<DeliveryTaker *> open;
	while (left > 0) {
		open.clear();
		uint64_t total = 0;
		for (DeliveryTaker &t : takers) {
			if (t.weight == 0 || t.given >= t.room) continue;
			open.push_back(&t);
			total += t.weight;
		}
		if (open.empty()) break;
		/* Fill each taker whose share passes its room, and split again what the rest share. */
		uint filled = 0;
		for (DeliveryTaker *t : open) {
			const uint room = t->room - t->given;
			if (static_cast<uint64_t>(left) * t->weight / total < room) continue;
			t->given = t->room;
			filled += room;
		}
		if (filled > 0) {
			left -= filled;
			continue;
		}
		static std::vector<uint64_t> fractions;
		fractions.clear();
		uint given = 0;
		for (DeliveryTaker *t : open) {
			const uint64_t parts = static_cast<uint64_t>(left) * t->weight;
			const uint share = static_cast<uint>(parts / total);
			t->given += share;
			given += share;
			fractions.push_back(parts % total);
		}
		const uint rest = left - given;
		if (rest > 0) {
			/* The fractions sum to rest whole units of total. Points spaced a unit apart from a random start fall in each fraction at most once, as each is under a unit. */
			/* Two statements, since the order of two calls in one expression differs between compilers, and so would the game on a Windows client. */
			const uint64_t random_high = Random();
			const uint64_t random_wide = (random_high << 32) | Random();
			uint64_t point = random_wide % total;
			uint64_t reach = 0;
			for (size_t i = 0; i < open.size(); i++) {
				reach += fractions[i];
				if (point >= reach) continue;
				/* Each share fell short of its taker's room, so one more unit still fits. */
				open[i]->given++;
				point += total;
			}
		}
		left = 0;
	}
	return num_pieces - left;
}

/** Hand each of @p takers what the split gave it, as a delivery of @p cargo_type from @p source by @p company at @p st. */
static void HandOverDelivery(std::span<DeliveryTaker> takers, const Station *st, CargoType cargo_type, IndustryID source, CompanyID company)
{
	for (DeliveryTaker &t : takers) {
		if (t.given == 0 || t.ind == nullptr) continue;
		include(_cargo_delivery_destinations, t.ind);
		t.acc->waiting += t.given;
		t.acc->GetOrCreateHistory()[THIS_MONTH].accepted += t.given;
		t.acc->last_accepted = EconTime::CurDate();
		OnPeepIndustryDelivery(t.ind, t.acc - t.ind->accepted.get(), t.given, company);
		OnPeepRefineryDelivery(t.ind, cargo_type, t.given);
		AddCargoDelivery(cargo_type, company, t.given, Source::Make<SourceType::Industry>(source), st, t.ind->index);
	}
}

/** Whether freight of @p cargo that no taker takes stays aboard. Passengers and mail get off wherever a station takes them. */
static bool DeliveryKeepsUntaken(CargoType cargo)
{
	return !IsCargoInClass(cargo, CargoClass::Passengers) && !IsCargoInClass(cargo, CargoClass::Mail);
}

/**
 * Transfer goods from station to industry, one rule for every stop (DESIGN.md Industry orders): each store first takes up to its cargo's #PeepStockDays of its own
 * shoppers' use, split evenly. A taker whose door is shut by the hour takes no freight but a yard drop's (DESIGN.md Receiving hours). The rest splits among the takers with room by their needs, and what is left once every taker with a need is full splits evenly.
 * With @p filled, the company's tanks or power credits at the stop join that split as one taker, up to their targets (DESIGN.md Where a need goes, Stop order).
 * @param st The station that accepted the cargo
 * @param cargo_type Type of cargo delivered
 * @param num_pieces Amount of cargo delivered
 * @param source The source of the cargo
 * @param company The company delivering the cargo
 * @param yard Whether the freight is set out in the takers' yards, which no hours shut.
 * @param[out] filled When given, what the split gave the company's tanks or credits, which the caller fills them with.
 * @return actually accepted pieces of cargo, by the industries
 */
uint DeliverGoodsToIndustry(const Station *st, CargoType cargo_type, uint num_pieces, IndustryID source, CompanyID company, bool yard, uint *filled)
{
	if (filled != nullptr) *filled = 0;
	static std::vector<DeliveryTaker> takers;
	takers.clear();
	/* Only freight that waits aboard for a taker meets its hours, so passengers and mail are never lost at a shut door. */
	const bool hours = !yard && DeliveryKeepsUntaken(cargo_type);
	const auto shut = [&](const Industry *ind) { return hours && !PeepIndustryReceivesAt(ind, _state_ticks); };
	ForAcceptingIndustries(st, cargo_type, source, company, [&](Industry *ind, Industry::AcceptedCargo &acc) {
		if (!IsPeepStoreType(ind->type) || shut(ind)) return true;
		const uint room = PeepIndustryRoom(ind, &acc - ind->accepted.get(), true);
		if (room > 0) takers.push_back({ind, &acc, room, 1});
		return true;
	});
	uint accepted = SplitDelivery(takers, num_pieces);
	HandOverDelivery(takers, st, cargo_type, source, company);
	if (accepted == num_pieces) return accepted;

	takers.clear();
	ForAcceptingIndustries(st, cargo_type, source, company, [&](Industry *ind, Industry::AcceptedCargo &acc) {
		if (shut(ind)) return true;
		const size_t input = &acc - ind->accepted.get();
		const uint room = PeepIndustryRoom(ind, input);
		/* Kept under 2^31, so a share's parts fit 64 bits whatever the delivery. */
		if (room > 0) takers.push_back({ind, &acc, room, std::min<uint64_t>(PeepIndustryNeed(ind, input), INT32_MAX)});
		return true;
	});
	if (filled != nullptr) {
		/* Only one of the two holds the cargo: tanks take fuel, credits coal. */
		const PeepStopFill tanks = PeepFuelTankStopFill(st, cargo_type, company);
		const PeepStopFill credits = PeepPowerCreditStopFill(st, cargo_type, company);
		const uint room = tanks.room + credits.room;
		if (room > 0) takers.push_back({nullptr, nullptr, room, std::min<uint64_t>(tanks.need + credits.need, INT32_MAX)});
	}
	uint given = SplitDelivery(takers, num_pieces - accepted);
	if (accepted + given < num_pieces) {
		for (DeliveryTaker &t : takers) t.weight = 1;
		given += SplitDelivery(takers, num_pieces - accepted - given);
	}
	HandOverDelivery(takers, st, cargo_type, source, company);
	if (filled != nullptr && !takers.empty() && takers.back().ind == nullptr) {
		*filled = takers.back().given;
		given -= *filled;
	}
	return accepted + given;
}

StopSplit SplitAtStop(const Station *st, CargoType cargo_type, uint num_pieces, IndustryID source, CompanyID company, bool yard, uint64_t &tanked_litres, uint64_t &credited_wh)
{
	uint filled = 0;
	StopSplit split;
	split.industries = DeliverGoodsToIndustry(st, cargo_type, num_pieces, source, company, yard, &filled);
	split.tanked = FillPeepFuelTanks(st, cargo_type, company, filled, PeepFillTo::Target, tanked_litres);
	split.tanked += FillPeepPowerCredits(st, cargo_type, company, filled - split.tanked, PeepFillTo::Target, credited_wh);
	const uint spare = num_pieces - split.industries - split.tanked;
	split.topped = FillPeepFuelTanks(st, cargo_type, company, spare, PeepFillTo::Full, tanked_litres);
	split.topped += FillPeepPowerCredits(st, cargo_type, company, spare - split.topped, PeepFillTo::Full, credited_wh);
	split.tanked += split.topped;
	return split;
}

/** The input @p ind takes @p cargo at from @p st, or -1 when it takes none there, switched-off takers included. */
static int StationTakerInput(const Station *st, const Industry *ind, CargoType cargo)
{
	if (ind->exclusive_supplier != INVALID_OWNER && ind->exclusive_supplier != st->owner) return -1;
	return ind->GetCargoAcceptedIndex(cargo);
}

/**
 * How much of a cargo a station asks the freight planner for, in #PEEP_WANT_EVEN parts: the sum of its takers' wants, a grocery asking by its shelf,
 * capped at what the figure holds. A store that holds its cargo's #PeepStockDays of its own shoppers' use counts only when no other taker does.
 * A station where only houses take the cargo asks for an even share, and one whose every taker is switched off the least.
 * @param st The station.
 * @param cargo The cargo.
 * @return The want.
 */
uint8_t StationCargoWant(const Station *st, CargoType cargo)
{
	uint sum = 0;
	uint count = 0;
	uint topping_up = 0;
	uint topping_count = 0;
	ForAcceptingIndustries(st, cargo, IndustryID::Invalid(), st->owner, [&](Industry *ind, Industry::AcceptedCargo &acc) {
		const size_t input = &acc - ind->accepted.get();
		const uint8_t want = PeepIndustryWant(ind, input);
		/* A store holding its cargo's #PeepStockDays of its own shoppers' use takes only what the other takers leave, so the station asks as they do, as it does for a taker with a closed intake. */
		if (PeepIndustryRoom(ind, input, true) == 0 && PeepIndustryRoom(ind, input) > 0) {
			topping_up += want;
			topping_count++;
			return true;
		}
		sum += want;
		count++;
		return true;
	});
	if (count > 0) return ClampTo<uint8_t>(sum);
	if (topping_count > 0) return ClampTo<uint8_t>(topping_up);
	if (st->always_accepted.Test(cargo)) return PEEP_WANT_EVEN;
	/* Every industry here that takes it is switched off, so freight bound here stays aboard. */
	bool any_taker = false;
	for (const IndustryListEntry &close_by : st->industries_near) {
		if (StationTakerInput(st, close_by.industry, cargo) < 0) continue;
		if (!IsPeepTakerOff(st->index, cargo, close_by.industry->index)) return PEEP_WANT_EVEN;
		any_taker = true;
	}
	return any_taker ? PEEP_WANT_LEAST : PEEP_WANT_EVEN;
}

bool VehicleDropsInYard(const Vehicle *front)
{
	return front->type != VehicleType::Road;
}

static bool PartDeliversKept(const Vehicle *v, const Station *st);

/**
 * The freight for @p st that the vehicles standing there keep aboard for a shut door. With @p front in the loading list it counts the vehicles that
 * came before it, and @p front itself when @p own is set. With @p front not in the list, nullptr included, it counts every vehicle.
 */
static uint64_t HeldAtDoor(const Station *st, CargoType cargo, const Vehicle *front, bool own)
{
	/* The loading list is in arrival order and saved, so a vehicle that came first keeps its place at the door. */
	uint64_t held = 0;
	for (const Vehicle *other : st->loading_vehicles) {
		if (other == front && !own) break;
		/* A stopped vehicle does not unload and a yard drop never waits, so neither holds room at the door. */
		const bool holds = other == front || (!VehicleDropsInYard(other) && !other->vehstatus.Any({VehState::Stopped, VehState::Crashed}));
		for (const Vehicle *v = other; holds && v != nullptr; v = v->Next()) {
			if (v->cargo_type == cargo && PartDeliversKept(v, st)) held += v->cargo.KeptBoundFor(st->index, v->KeptFromBefore());
		}
		if (other == front) break;
	}
	return held;
}

/** The @p cargo the vehicles unloading at @p st other than @p except still have staged for delivery. */
static uint64_t StagedForDelivery(const Station *st, CargoType cargo, const Vehicle *except)
{
	uint64_t staged = 0;
	for (const Vehicle *front : st->loading_vehicles) {
		if (front == except) continue;
		for (const Vehicle *v = front; v != nullptr; v = v->Next()) {
			if (v->cargo_type == cargo) staged += v->cargo.ActionCount(VehicleCargoList::MoveToAction::Deliver);
		}
	}
	return staged;
}

/**
 * How much more of @p cargo the industries @p st delivers to whose door is open at @p at and @p company's fuel tanks there have room for, less what the
 * other vehicles unloading there still have staged for delivery, or UINT_MAX where it takes any amount: passengers, mail, and cargo a tile takes for its
 * town. A yard drop meets no shut door, so with @p yard it counts the shut takers' room as well. Room behind a door shut now is less the freight vehicles
 * waiting there hold for it.
 */
uint StationCargoRoom(const Station *st, CargoType cargo, CompanyID company, const Vehicle *arriving, StateTicks at, bool yard)
{
	if (!DeliveryKeepsUntaken(cargo) || st->always_accepted.Test(cargo)) return UINT_MAX;
	uint64_t room = PeepFuelTankRoom(st, cargo, company) + PeepPowerCreditRoom(st, cargo, company);
	uint64_t behind_doors = 0;
	ForAcceptingIndustries(st, cargo, IndustryID::Invalid(), st->owner, [&](Industry *ind, Industry::AcceptedCargo &acc) {
		if (!yard && !PeepIndustryReceivesAt(ind, at)) return true;
		const uint free = PeepIndustryRoom(ind, &acc - ind->accepted.get());
		room += free;
		/* A door open at a later arrival lets the waiting vehicles unload by then. */
		if (!PeepIndustryReceivesAt(ind, _state_ticks)) behind_doors += free;
		return true;
	});
	if (behind_doors > 0) room -= std::min(behind_doors, HeldAtDoor(st, cargo, nullptr, false));
	const uint64_t staged = StagedForDelivery(st, cargo, arriving);
	return ClampTo<uint>(room > staged ? room - staged : 0);
}

const Industry *StationShutTaker(const Station *st, CargoType cargo, StateTicks at)
{
	if (!DeliveryKeepsUntaken(cargo) || st->always_accepted.Test(cargo)) return nullptr;
	const Industry *shut = nullptr;
	ForAcceptingIndustries(st, cargo, IndustryID::Invalid(), st->owner, [&](Industry *ind, Industry::AcceptedCargo &acc) {
		if (PeepIndustryReceivesAt(ind, at) || PeepIndustryRoom(ind, &acc - ind->accepted.get()) == 0) return true;
		shut = ind;
		return false;
	});
	return shut;
}

/**
 * What the takers of @p cargo at @p st whose door is shut now have room for, which they take once they open, less the freight the vehicles that
 * came before @p front hold for them. None for a vehicle that drops in the yard, which no door is shut to.
 * @param st The station.
 * @param cargo The cargo.
 * @param front The vehicle asking.
 * @param own Whether to take off what @p front itself already holds for them as well.
 */
static KeptFreightRoom DoorRoomAt(const Station *st, CargoType cargo, const Vehicle *front, bool own = false)
{
	KeptFreightRoom room;
	if (VehicleDropsInYard(front) || !DeliveryKeepsUntaken(cargo) || st->always_accepted.Test(cargo)) return room;
	uint64_t total = 0;
	uint64_t open = 0;
	ForAcceptingIndustries(st, cargo, IndustryID::Invalid(), st->owner, [&](Industry *ind, Industry::AcceptedCargo &acc) {
		const uint free = PeepIndustryRoom(ind, &acc - ind->accepted.get());
		if (PeepIndustryReceivesAt(ind, _state_ticks)) {
			open += free;
			return true;
		}
		if (free == 0) return true;
		room.takers.emplace_back(ind->index, free);
		total += free;
		return true;
	});
	room.total = ClampTo<uint>(total);
	if (room.total == 0) return room;
	/* A vehicle still unloading a yard drop staged it past the open takers' room, and that part fills the shut ones. */
	const uint64_t staged = StagedForDelivery(st, cargo, front);
	const uint64_t in_yards = staged > open ? staged - open : 0;
	room.Use(ClampTo<uint>(HeldAtDoor(st, cargo, front, own) + in_yards), IndustryID::Invalid());
	return room;
}

std::vector<FreightTaker> StationFreightTakers(const Station *st, CargoType cargo, CompanyID company)
{
	std::vector<FreightTaker> takers;
	for (const IndustryListEntry &near : st->industries_near) {
		Industry *ind = near.industry;
		const int input = StationTakerInput(st, ind, cargo);
		if (input < 0 || IsPeepTakerOff(st->index, cargo, ind->index)) continue;
		FreightTaker &taker = takers.emplace_back();
		taker.buyer = {FreightBuyerKind::Input, cargo, CompanyID::Invalid(), ind->index.base()};
		taker.industry = ind;
		taker.holds = PeepIndustryHolds(ind, input);
		taker.low = IsPeepTakerLow(ind, input);
		/* Only a shelf runs out: a factory uses up whatever it gets, so it would always read as running out. */
		taker.running_out = PeepShelfLow(ind, cargo, TAKER_RUNNING_OUT_DAYS).value_or(false);
		/* A full taker's closed intake refuses the cargo for now but is still a taker. */
		if (IndustryTemporarilyRefusesCargo(ind, cargo)) continue;
		taker.room = PeepIndustryRoom(ind, input);
		if (IsPeepStoreType(ind->type)) taker.own_room = PeepIndustryRoom(ind, input, true);
		taker.need = std::min<uint64_t>(PeepIndustryNeed(ind, input), INT32_MAX);
	}
	AddFuelTankTakers(takers, st, cargo, company);
	AddPowerCreditTakers(takers, st, cargo, company);
	return takers;
}

/**
 * Delivers goods to industries/towns and calculates the payment
 * @param num_pieces amount of cargo delivered
 * @param cargo_type the type of cargo that is delivered
 * @param dest Station the cargo has been unloaded
 * @param distance The distance the cargo has traveled.
 * @param periods_in_transit Travel time in cargo aging periods
 * @param company The company delivering the cargo
 * @param src Source of cargo
 * @param yard Whether the vehicle sets the freight out in its takers' yards, which no hours shut.
 * @param[out] taken Cargo that left the vehicle: freight only what its takers had room for, passengers and mail all of it.
 * @param[in,out] tanked_litres Litres the company's tanks took, added to.
 * @param[in,out] credited_wh Watt hours of power credit the company's coal made, added to.
 * @return Revenue for delivering cargo
 * @note The cargo is just added to the stockpile of the industry. It is due to the caller to trigger the industry's production machinery
 */
static Money DeliverGoods(int num_pieces, CargoType cargo_type, StationID dest, uint distance, uint16_t periods_in_transit, Company *company, Source src, bool yard, uint &taken, uint64_t &tanked_litres, uint64_t &credited_wh)
{
	assert(num_pieces > 0);

	Station *st = Station::Get(dest);

	const IndustryID source = src.type == SourceType::Industry ? src.ToIndustryID() : IndustryID::Invalid();
	const StopSplit split = SplitAtStop(st, cargo_type, num_pieces, source, company->index, yard, tanked_litres, credited_wh);
	const uint accepted_ind = split.industries;
	const uint tanked = split.tanked;
	const uint selling = num_pieces - tanked;

	/* If this cargo type is always accepted, accept all */
	uint accepted_total = st->always_accepted.Test(cargo_type) ? selling : accepted_ind;
	taken = DeliveryKeepsUntaken(cargo_type) ? accepted_total + tanked : num_pieces;
	_cargo_delivery_stats.lost += taken - accepted_total - tanked;
	if (taken == 0) return 0;

	/* Update station statistics */
	if (accepted_total + tanked > 0) {
		st->goods[cargo_type].status.Set({GoodsEntry::State::EverAccepted, GoodsEntry::State::CurrentMonth, GoodsEntry::State::AcceptedBigtick});
	}

	/* Update company statistics */
	company->cur_economy.delivered_cargo[cargo_type] += accepted_total + tanked;
	OnPeepCouncilFreight(st->index, company->index, cargo_type, accepted_total);

	/* Increase town's counter for town effects */
	const CargoSpec *cs = CargoSpec::Get(cargo_type);
	st->town->received[cs->town_acceptance_effect].new_act += accepted_total;
	if (accepted_total - accepted_ind > 0) {
		/* Cargo not delivered to an industry must go to the town. */
		st->town->GetOrCreateCargoAccepted(cargo_type).history[THIS_MONTH].accepted += accepted_total - accepted_ind;
	}

	/* Determine profit */
	Money profit = GetTransportedGoodsIncome(accepted_total, distance, periods_in_transit, cargo_type);

	/* Update the cargo monitor. */
	AddCargoDelivery(cargo_type, company->index, accepted_total - accepted_ind, src, st);

	return profit;
}

/**
 * Inform the industry about just delivered cargo
 * DeliverGoodsToIndustry() silently incremented incoming_cargo_waiting, now it is time to do something with the new cargo.
 * @param i The industry to process
 */
static void TriggerIndustryProduction(Industry *i)
{
	const IndustrySpec *indspec = GetIndustrySpec(i->type);
	IndustryCallbackMasks cbm = indspec->callback_mask;

	i->was_cargo_delivered = true;

	if (cbm.Test(IndustryCallbackMask::ProductionCargoArrival) || cbm.Test(IndustryCallbackMask::Production256Ticks)) {
		if (cbm.Test(IndustryCallbackMask::ProductionCargoArrival)) {
			IndustryProductionCallback(i, 0);
		} else {
			SetWindowDirty(WindowClass::IndustryView, i->index);
		}
	} else if (!PeepIndustryKeepsStock(i->index)) {
		for (auto &acc : i->Accepted()) {
			if (acc.waiting == 0 || acc.cargo == INVALID_CARGO) continue;

			for (auto &prod : i->Produced()) {
				if (prod.cargo == INVALID_CARGO) continue;
				prod.waiting = ClampTo<uint16_t>(prod.waiting + (acc.waiting * indspec->input_cargo_multiplier[&acc - i->accepted.get()][&prod - i->produced.get()] / 256));
			}

			acc.waiting = 0;
		}
	}

	TriggerIndustryRandomisation(i, IndustryRandomTrigger::CargoReceived);
	TriggerIndustryAnimation(i, IndustryAnimationTrigger::CargoReceived);
}

/** Call the production machinery of the industries cargo was just delivered to, once each. */
void TriggerDeliveredIndustries()
{
	for (Industry *iid : _cargo_delivery_destinations) {
		TriggerIndustryProduction(iid);
	}
	_cargo_delivery_destinations.clear();
}

/**
 * Makes us a new cargo payment helper.
 * @param index The index into the cargo payment pool
 * @param front The front of the train
 */
CargoPayment::CargoPayment(CargoPaymentID index, Vehicle *front) :
	PoolItemBase(index),
	current_station(front->last_station_visited),
	front(front)
{
}

CargoPayment::~CargoPayment()
{
	if (CleaningPool()) return;

	this->front->cargo_payment = nullptr;

	if (this->visual_profit == 0 && this->visual_transfer == 0 && this->tanked_litres == 0 && this->credited_wh == 0) return;

	AutoRestoreBackup cur_company(_current_company, this->front->owner);

	SubtractMoneyFromCompany(_current_company, CommandCost(this->front->GetExpenseType(true), -this->route_profit));
	this->front->profit_this_year += (this->visual_profit + this->visual_transfer) << 8;

	const Vehicle *moving_front = this->front->GetMovingFront();
	if (this->route_profit != 0 && IsLocalCompany() && !PlayVehicleSound(this->front, VSE_LOAD_UNLOAD)) {
		SndPlayVehicleFx(SND_14_CASHTILL, this->front);
	}

	if (HasBit(_extra_display_opt, XDO_SHOW_MONEY_TEXT_EFFECTS)) {
		if ((this->tanked_litres != 0 || this->credited_wh != 0) && this->visual_transfer == 0) {
			ShowFuelTankedAnimation(moving_front->x_pos, moving_front->y_pos, moving_front->z_pos, this->tanked_litres, this->credited_wh, -this->visual_profit);
		} else if (this->visual_transfer != 0) {
			ShowFeederIncomeAnimation(moving_front->x_pos, moving_front->y_pos,
					moving_front->z_pos, this->visual_transfer, -this->visual_profit);
		} else {
			ShowCostOrIncomeAnimation(moving_front->x_pos, moving_front->y_pos,
					moving_front->z_pos, -this->visual_profit);
		}
	}
}

/**
 * Handle payment for final delivery of the given cargo packet, of the part its takers had room for.
 * @param cargo The cargo type of the cargo.
 * @param cp The cargo packet to pay for.
 * @param count The number of packets to pay for.
 * @param current_tile Current tile the payment is happening on.
 * @return The amount delivered and paid for, which leaves the vehicle.
 */
uint CargoPayment::PayFinalDelivery(CargoType cargo, CargoPacket *cp, uint count, TileIndex current_tile)
{
	/* Handle end of route payment */
	uint taken;
	Money profit = DeliverGoods(count, cargo, this->current_station, cp->GetDistance(current_tile), cp->GetPeriodsInTransit(), Company::Get(this->front->owner), cp->GetSource(), VehicleDropsInYard(this->front), taken, this->tanked_litres, this->credited_wh);
	if (taken == 0) return 0;

	if (cp->GetDestination() == StationID::Invalid()) {
		_cargo_delivery_stats.undirected += taken;
	} else if (cp->GetDestination() == this->current_station) {
		_cargo_delivery_stats.at_destination += taken;
	} else {
		_cargo_delivery_stats.elsewhere += taken;
	}

	/* Fuel into the company's own tanks sells for nothing, so its earlier legs' transfer credits come back off this vehicle. */
	profit -= cp->GetFeederShare(taken);
	if (cp->GetPeepTrip().IsValid()) NotePeepFare(this->front, profit);

	/* For Infrastructure patch. Handling transfers between other companies */
	this->route_profit += profit;
	cp->PayDeferredPayments();

	/* The vehicle's profit is whatever route profit there is minus feeder shares. */
	this->visual_profit += profit;
	return taken;
}

/**
 * Handle payment for transfer of the given cargo packet.
 * @param cargo The cargo type of the cargo.
 * @param cp The cargo packet to pay for; actual payment won't be made!.
 * @param count The number of packets to pay for.
 * @param current_tile Current tile the payment is happening on.
 * @return The amount of money paid for the transfer.
 */
Money CargoPayment::PayTransfer(CargoType cargo, CargoPacket *cp, uint count, TileIndex current_tile)
{
	_cargo_delivery_stats.transferred += count;
	/* Pay transfer vehicle the difference between the payment for the journey from
	 * the source to the current point, and the sum of the previous transfer payments */
	Money profit = -cp->GetFeederShare(count) + GetTransportedGoodsIncome(
			count,
			cp->GetDistance(current_tile),
			cp->GetPeriodsInTransit(),
			cargo);

	profit = profit * _settings_game.economy.feeder_payment_share / 100;

	/* For Infrastructure patch. Handling transfers between other companies */
	cp->RegisterDeferredCargoPayment(this->front->owner, this->front->type, profit);

	this->visual_transfer += profit; // accumulate transfer profits for whole vehicle
	return profit; // account for the (virtual) profit already made for the cargo packet
}

/**
 * Returns the load type of a vehicle.
 * In case of cargo type order, the load type returned depends on the cargo carriable by the vehicle.
 * @pre v != nullptr
 * @param v A pointer to a vehicle.
 * @return the load type of this vehicle.
 */
static OrderLoadType GetLoadType(const Vehicle *v)
{
	return v->First()->current_order.GetCargoLoadType(v->cargo_type);
}

/**
 * Returns the unload type of a vehicle.
 * In case of cargo type order, the unload type returned depends on the cargo carriable by the vehicle.
 * @pre v != nullptr
 * @param v A pointer to a vehicle.
 * @return The unload type of this vehicle.
 */
static OrderUnloadType GetUnloadType(const Vehicle *v)
{
	return v->First()->current_order.GetCargoUnloadType(v->cargo_type);
}

/** Whether @p front is a train loading through its platform, which pays for parts outside it as they pull in. */
static bool LoadsThroughPlatform(const Vehicle *front)
{
	const Order *real = front->type == VehicleType::Train ? front->GetOrder(front->cur_real_order_index) : nullptr;
	return real != nullptr && real->IsType(OT_GOTO_STATION) && real->GetStopLocation() == OrderStopLocation::Through;
}

/**
 * Stage for unloading the cargo of the parts of @p front that @p picks, at the station it stands at, for a vehicle
 * stopping at @p next_station next. Sets each part with cargo staged to unload.
 */
template <typename Picks>
static void StageParts(Vehicle *front, const CargoStationIDVectorSet &next_station, Picks picks)
{
	Station *st = Station::Get(front->last_station_visited);
	PeepIntakeCheck intakes{st};
	/* Room the takers have for each cargo, which each part's staging shrinks, so a consist leaves aboard what the room cannot take. */
	CargoTypes room_known{};
	std::array<uint, NUM_CARGO> room{};
	std::array<std::optional<KeptFreightRoom>, NUM_CARGO> doors;
	std::array<std::optional<RouteFinder>, NUM_CARGO> finders;
	std::array<std::optional<RideAhead>, NUM_CARGO> aheads;
	const bool yard = VehicleDropsInYard(front);
	for (Vehicle *v = front; v != nullptr; v = v->Next()) {
		if (GetUnloadType(v) == OrderUnloadType::NoUnload || v->cargo_cap == 0 || v->cargo.TotalCount() == 0 || !picks(v)) continue;
		const GoodsEntry *ge = &st->goods[v->cargo_type];
		const bool accepted = ge->status.Test(GoodsEntry::State::Acceptance);
		if (accepted && !room_known.Test(v->cargo_type)) {
			room_known.Set(v->cargo_type);
			room[v->cargo_type] = StationCargoRoom(st, v->cargo_type, front->owner, front, _state_ticks, yard);
			doors[v->cargo_type] = DoorRoomAt(st, v->cargo_type, front);
		}
		if (!finders[v->cargo_type].has_value()) finders[v->cargo_type].emplace(ge, v->cargo_type, st->index);
		const std::span<const StationID> next_for_cargo = next_station.Get(v->cargo_type);
		const StationID came_from = front->vehicle_flags.Test(VehicleFlag::LastLoadStationSeparate) ? v->last_loading_station : front->last_loading_station;
		if (!aheads[v->cargo_type].has_value()) aheads[v->cargo_type].emplace(front, v->cargo_type, st->index, came_from, !next_for_cargo.empty());
		KeptFreightRoom *door = accepted && !yard ? &*doors[v->cargo_type] : nullptr;
		v->cargo.Stage(
				accepted, !accepted && intakes.Withholds(v->cargo_type), room[v->cargo_type], door, *finders[v->cargo_type], *aheads[v->cargo_type],
				front->last_station_visited, next_for_cargo,
				GetUnloadType(v), ge,
				v->cargo_type, front->cargo_payment,
				v->GetMovingFront()->GetCargoTile());
		if (v->cargo.UnloadCount() > 0) v->vehicle_flags.Set(VehicleFlag::CargoUnloading);
	}
}

/**
 * Let freight stuck at @p st without a route go along with @p front, which stops at @p next_station next. A stop that
 * makes none of a cargo gets no routes for it, so freight put off there would wait forever.
 */
static void SendUnroutedFreight(const Vehicle *front, Station *st, const CargoStationIDVectorSet &next_station)
{
	std::array<uint, NUM_CARGO> room{};
	CargoTypes loads{};
	for (const Vehicle *v = front; v != nullptr; v = v->Next()) {
		if (v->cargo_cap <= v->cargo.RemainingCount() || GetLoadType(v) == OrderLoadType::NoLoad) continue;
		room[v->cargo_type] += v->cargo_cap - v->cargo.RemainingCount();
		loads.Set(v->cargo_type);
	}
	for (CargoType cargo : loads) {
		GoodsEntryData *ged = st->goods[cargo].data.get();
		const std::span<const StationID> next = next_station.Get(cargo);
		if (ged == nullptr || next.empty() || !ged->cargo.HasUnroutedFreight()) continue;
		std::vector<StationID> calls = CallsBeforeReturn(front, front->cur_implicit_order_index, st->index, std::nullopt, cargo);
		std::erase_if(calls, [cargo](StationID call) { return !Station::Get(call)->goods[cargo].status.Test(GoodsEntry::State::Acceptance); });
		ged->cargo.SendUnroutedFreight(calls, next.front(), room[cargo]);
	}
}

/**
 * Prepare the vehicle to be unloaded.
 * @param front_v the vehicle to be unloaded
 */
void PrepareUnload(Vehicle *front_v)
{
	Station *curr_station = Station::Get(front_v->last_station_visited);
	curr_station->loading_vehicles.push_back(front_v);
	SetWindowWidgetDirty(WindowClass::StationView, curr_station->index, WID_SV_VEHICLES);

	/* At this moment loading cannot be finished */
	front_v->vehicle_flags.Reset(VehicleFlag::LoadingFinished);

	/* Start unloading at the first possible moment */
	front_v->load_unload_ticks = 1;

	assert(front_v->cargo_payment == nullptr);
	/* One CargoPayment per vehicle and the vehicle limit equals the
	 * limit in number of CargoPayments. Can't go wrong. */
	static_assert(CargoPaymentPool::MAX_SIZE == VehiclePool::MAX_SIZE);
	assert(CargoPayment::CanAllocateItem());
	front_v->cargo_payment = CargoPayment::Create(front_v);

	/* A line vehicle off to wait in a depot stops nowhere next, so its riders get off to wait for the next run. */
	CargoStationIDVectorSet next_station = LineVehicleUnloadsAll(front_v) ? CargoStationIDVectorSet{} : front_v->GetNextStoppingStation();
	if (front_v->orders == nullptr || (front_v->current_order.GetUnloadType() != OrderUnloadType::NoUnload)) {
		StageParts(front_v, next_station, [](const Vehicle *) { return true; });
	}
	SendUnroutedFreight(front_v, curr_station, next_station);
	for (Vehicle *v = front_v; v != nullptr; v = v->Next()) v->kept_on_arrival = v->cargo.ActionCount(VehicleCargoList::MoveToAction::Keep);
}

/** What the takers at @p st have room for of @p cargo, for freight @p front standing there kept aboard. */
static KeptFreightRoom KeptRoomAt(const Station *st, CargoType cargo, const Vehicle *front)
{
	KeptFreightRoom room;
	const bool yard = VehicleDropsInYard(front);
	room.total = StationCargoRoom(st, cargo, front->owner, front, _state_ticks, yard);
	room.town = st->always_accepted.Test(cargo);
	if (room.total == 0 || room.town) return room;
	room.tanks = PeepFuelTankRoom(st, cargo, front->owner) + PeepPowerCreditRoom(st, cargo, front->owner);
	ForAcceptingIndustries(st, cargo, IndustryID::Invalid(), st->owner, [&](Industry *ind, Industry::AcceptedCargo &acc) {
		if (!yard && !PeepIndustryReceivesAt(ind, _state_ticks)) return true;
		const uint free = PeepIndustryRoom(ind, &acc - ind->accepted.get());
		if (free > 0) room.takers.emplace_back(ind->index, free);
		return true;
	});
	return room;
}

/** Whether @p front, standing loaded at its stop, may stage the freight it kept aboard there. */
static bool MayStageKept(const Vehicle *front)
{
	if (!front->current_order.IsType(OT_LOADING) || front->cargo_payment != nullptr) return false;
	if (front->orders != nullptr && front->current_order.GetUnloadType() == OrderUnloadType::NoUnload) return false;
	return !LoadsThroughPlatform(front);
}

/** Whether part @p v may unload freight it kept aboard at @p st: freight on an order that delivers it, at a stop that accepts it. */
static bool PartDeliversKept(const Vehicle *v, const Station *st)
{
	if (v->cargo_cap == 0 || !DeliveryKeepsUntaken(v->cargo_type)) return false;
	const OrderUnloadType unload = GetUnloadType(v);
	if (unload == OrderUnloadType::NoUnload || unload == OrderUnloadType::Transfer) return false;
	return st->goods[v->cargo_type].status.Test(GoodsEntry::State::Acceptance);
}

bool UnloadKeptFreight(Vehicle *front)
{
	if (!MayStageKept(front)) return false;
	Station *st = Station::Get(front->last_station_visited);
	std::array<std::optional<KeptFreightRoom>, NUM_CARGO> rooms{};
	bool staged = false;
	for (Vehicle *v = front; v != nullptr; v = v->Next()) {
		if (v->cargo.ActionCount(VehicleCargoList::MoveToAction::Keep) == 0 || !PartDeliversKept(v, st)) continue;
		std::optional<KeptFreightRoom> &room = rooms[v->cargo_type];
		if (!room.has_value()) room = KeptRoomAt(st, v->cargo_type, front);
		const uint staged_part = v->cargo.StageKept(st->index, *room, v->KeptFromBefore());
		if (staged_part == 0) continue;
		v->kept_on_arrival -= staged_part;
		v->vehicle_flags.Set(VehicleFlag::CargoUnloading);
		staged = true;
	}
	if (!staged) return false;
	front->cargo_payment = CargoPayment::Create(front);
	front->vehicle_flags.Reset(VehicleFlag::LoadingFinished);
	Debug(misc, 3, "vehicle {} unloads freight kept aboard at station {}", front->index, st->index);
	return true;
}

bool RidersMayGetOff(const Vehicle *front)
{
	if (!MayStageKept(front)) return false;
	for (const Vehicle *v = front; v != nullptr; v = v->Next()) {
		if (v->cargo_cap > 0 && v->cargo.KeepsPeeps() && GetUnloadType(v) == OrderUnloadType::NoUnload) return false;
	}
	return true;
}

/** Whether part @p v has reserved seats for riders who are not aboard yet. */
static bool ReservesRiders(const Vehicle *v)
{
	return v->cargo.ActionCount(VehicleCargoList::MoveToAction::Load) > 0 && IsCargoInClass(v->cargo_type, CargoClass::Passengers);
}

bool PutOffRiders(Vehicle *front)
{
	const bool driverless = PeepVehicleEmptyAtStop(front);
	if (driverless) front->current_order.SetLoadType(OrderLoadType::NoLoad);
	if (!MayStageKept(front) || front->current_order.GetLoadType() != OrderLoadType::NoLoad) return false;
	auto keeps_riders = [](const Vehicle *v) { return v->cargo_cap > 0 && GetUnloadType(v) != OrderUnloadType::NoUnload && v->cargo.KeepsPeeps(); };
	bool riders = false;
	bool reserved = false;
	for (const Vehicle *v = front; v != nullptr; v = v->Next()) {
		riders |= keeps_riders(v);
		reserved |= ReservesRiders(v);
	}
	if (!driverless && ((!riders && !reserved) || !LineVehicleUnloadsAll(front))) return false;
	Station *st = Station::Get(front->last_station_visited);
	/* A driverless one may wait for good, so it frees what it reserved for every cargo. */
	for (Vehicle *v = front; v != nullptr; v = v->Next()) {
		if ((!driverless && !ReservesRiders(v)) || v->cargo.ActionCount(VehicleCargoList::MoveToAction::Load) == 0) continue;
		GoodsEntry &ge = st->goods[v->cargo_type];
		v->cargo.Return(UINT_MAX, &ge.CreateData().cargo, &ge, v->cargo_type, st->index, v->GetCargoTile(), front);
	}
	if (!riders) return false;
	OnLineRidersPutOff(front);
	front->cargo_payment = CargoPayment::Create(front);
	/* Freight stays: an on-call vehicle waits the night loaded with what it took on here. */
	StageParts(front, CargoStationIDVectorSet{}, keeps_riders);
	for (Vehicle *v = front; v != nullptr; v = v->Next()) {
		if (v->vehicle_flags.Test(VehicleFlag::CargoUnloading)) v->kept_on_arrival = v->cargo.ActionCount(VehicleCargoList::MoveToAction::Keep);
	}
	front->vehicle_flags.Reset(VehicleFlag::LoadingFinished);
	Debug(misc, 3, "vehicle {} puts its riders off {} at station {}", front->index, driverless ? "with nobody aboard" : "to wait elsewhere or for the night", st->index);
	return true;
}

bool OpenDoorsForCrew(Vehicle *front)
{
	/* Only an empty crew or the line shut the doors of a vehicle at a stop, so shut doors with neither are opened here. */
	if (front->current_order.GetLoadType() != OrderLoadType::NoLoad || PeepVehicleEmptyAtStop(front) || LineVehicleDoorsShut(front)) return false;
	/* A stop off its orders loads as BeginLoading's unordered stop does. */
	const Order *order = front->GetOrder(front->cur_real_order_index);
	const bool ordered = order != nullptr && order->IsType(OT_GOTO_STATION) && order->GetDestination() == front->last_station_visited;
	const OrderLoadType load = ordered ? order->GetLoadType() : OrderLoadType::LoadIfPossible;
	if (load == OrderLoadType::NoLoad) return false;
	front->current_order.SetLoadType(load);
	front->vehicle_flags.Reset(VehicleFlag::LoadingFinished);
	Debug(misc, 3, "vehicle {} opens its doors for its crew at station {}", front->index, front->last_station_visited);
	return true;
}

std::optional<DoorWait> VehicleDoorWait(const Vehicle *front)
{
	if (VehicleDropsInYard(front) || !front->vehicle_flags.Test(VehicleFlag::LoadingFinished) || !MayStageKept(front)) return std::nullopt;
	const Station *st = Station::Get(front->last_station_visited);
	std::array<std::optional<KeptFreightRoom>, NUM_CARGO> doors{};
	std::optional<DoorWait> wait;
	for (const Vehicle *v = front; v != nullptr; v = v->Next()) {
		const uint eligible = v->KeptFromBefore();
		if (eligible == 0 || !PartDeliversKept(v, st)) continue;
		std::optional<KeptFreightRoom> &door = doors[v->cargo_type];
		if (!door.has_value()) door = DoorRoomAt(st, v->cargo_type, front);
		const CargoPacket *kept = v->cargo.FirstKeptFor(st->index, *door, eligible);
		if (kept == nullptr) continue;
		const Source source = kept->GetSource();
		for (const auto &[taker, room] : door->takers) {
			/* Freight never goes back to the industry it came from, so that door is not the one it waits for. */
			if (room == 0 || (source.type == SourceType::Industry && source.ToIndustryID() == taker)) continue;
			const Industry *ind = Industry::Get(taker);
			const StateTicks opens = PeepIndustryOpensAt(ind, _state_ticks);
			if (!wait.has_value() || opens < wait->opens) wait = DoorWait{ind, opens};
		}
	}
	return wait;
}

void UndirectBoundHere(Vehicle *front)
{
	const StationID station = front->last_station_visited;
	for (Vehicle *v = front; v != nullptr; v = v->Next()) {
		if (v->cargo_cap == 0 || !DeliveryKeepsUntaken(v->cargo_type) || GetUnloadType(v) == OrderUnloadType::NoUnload) continue;
		_cargo_delivery_stats.refused_kept += v->cargo.UndirectBoundFor(station);
	}
}

/**
 * Scale @p load_amount of engine @p e loading @p cargo the same as its capacity. With the new capacity rules, scale by the cargo's multiplier.
 * For an original vehicle, scale by how much a set changed the cargo's multiplier from the base game's.
 */
uint ScaleLoadAmount(const Engine *e, CargoType cargo, uint load_amount)
{
	if (e->info.misc_flags.Test(EngineMiscFlag::NoDefaultCargoMultiplier)) return CeilDiv(load_amount * CargoSpec::Get(cargo)->multiplier, 0x100);
	if (e->GetGRF() != nullptr || !IsValidCargoType(cargo)) return load_amount;
	const CargoSpec *cs = CargoSpec::Get(cargo);
	return CeilDiv(load_amount * cs->multiplier, OriginalCargoMultiplier(cs->label));
}

/**
 * Gets the amount of cargo the given vehicle can load in the current tick.
 * This is only about loading speed. The free capacity is ignored.
 * @param v Vehicle to be queried.
 * @return Amount of cargo the vehicle can load at once.
 */
static uint GetLoadAmount(Vehicle *v)
{
	const Engine *e = v->GetEngine();
	uint load_amount = e->info.load_amount;

	/* The default loadamount for mail is 1/4 of the load amount for passengers */
	bool air_mail = v->type == VehicleType::Aircraft && !Aircraft::From(v)->IsNormalAircraft();
	if (air_mail) load_amount = CeilDiv(load_amount, 4);

	if (_settings_game.order.gradual_loading) {
		uint16_t cb_load_amount = CALLBACK_FAILED;
		if (e->GetGRF() != nullptr && e->GetGRF()->grf_version >= 8) {
			/* Use callback 36 */
			cb_load_amount = GetVehicleProperty(v, PROP_VEHICLE_LOAD_AMOUNT, CALLBACK_FAILED);
		} else if (e->info.callback_mask.Test(VehicleCallbackMask::LoadAmount)) {
			/* Use callback 12 */
			cb_load_amount = GetVehicleCallback(CBID_VEHICLE_LOAD_AMOUNT, 0, 0, v->engine_type, v);
		}
		if (cb_load_amount != CALLBACK_FAILED) {
			if (e->GetGRF()->grf_version < 8) cb_load_amount = GB(cb_load_amount, 0, 8);
			if (cb_load_amount >= 0x100) {
				ErrorUnknownCallbackResult(e->GetGRFID(), CBID_VEHICLE_LOAD_AMOUNT, cb_load_amount);
			} else if (cb_load_amount != 0) {
				load_amount = cb_load_amount;
			}
		}
	}

	if (!air_mail) load_amount = ScaleLoadAmount(e, v->cargo_type, load_amount);

	/* Zero load amount breaks a lot of things. */
	return std::max(1u, load_amount);
}

/**
 * Iterate the articulated parts of a vehicle, also considering the special cases of "normal"
 * aircraft and double headed trains. Apply an action to each vehicle and immediately return false
 * if that action does so. Otherwise return true.
 * @tparam Taction Class of action to be applied. Must implement bool operator()([const] Vehicle *).
 * @param v First articulated part.
 * @param action Instance of Taction.
 * @param ignore_multihead_rear Don't call action on multihead rear.
 * @return false if any of the action invocations returned false, true otherwise.
 */
template <class Taction>
bool IterateVehicleParts(Vehicle *v, Taction action, bool ignore_multihead_rear = false)
{
	for (Vehicle *w = v; w != nullptr;
			w = w->HasArticulatedPart() ? w->GetNextArticulatedPart() : nullptr) {
		if (!action(w)) return false;
		if (!ignore_multihead_rear && w->type == VehicleType::Train) {
			Train *train = Train::From(w);
			if (train->IsMultiheaded() && !action(train->other_multiheaded_part)) return false;
		}
	}
	if (v->type == VehicleType::Aircraft && Aircraft::From(v)->IsNormalAircraft()) return action(v->Next());
	return true;
}

/**
 * Action to check if a vehicle has no stored cargo.
 */
struct IsEmptyAction
{
	/**
	 * Checks if the vehicle has stored cargo.
	 * @param v Vehicle to be checked.
	 * @return true if v is either empty or has only reserved cargo, false otherwise.
	 */
	bool operator()(const Vehicle *v)
	{
		return v->cargo.StoredCount() == 0;
	}
};

/**
 * Action to check if a vehicle is unloading cargo.
 */
struct IsUnloadingAction
{
	/**
	 * Checks if the vehicle is unloading cargo.
	 * @param v Vehicle to be checked.
	 * @return true if v is unloading, false otherwise.
	 */
	bool operator()(const Vehicle *v)
	{
		return v->vehicle_flags.Test(VehicleFlag::CargoUnloading);
	}
};

/**
 * Action to check whether a vehicle is wholly in the platform.
 */
struct ThroughLoadTrainInPlatformAction
{
	/**
	 * Checks if the vehicle has stored cargo.
	 * @param v Vehicle to be checked.
	 * @return true if v is either empty or has only reserved cargo, false otherwise.
	 */
	bool operator()(const Vehicle *v)
	{
		assert(v->type == VehicleType::Train);
		const Train *t = Train::From(v);
		return !t->flags.Test(VehicleRailFlag::BeyondPlatformEnd) && !t->flags.Test(VehicleRailFlag::NotYetInPlatform);
	}
};

/**
 * Refit preparation action.
 */
struct PrepareRefitAction
{
	CargoArray &consist_capleft; ///< Capacities left in the consist.
	CargoTypes &refit_mask;          ///< Bitmask of possible refit cargoes.

	/**
	 * Create a refit preparation action.
	 * @param consist_capleft Capacities left in consist, to be updated here.
	 * @param refit_mask Refit mask to be constructed from refit information of vehicles.
	 */
	PrepareRefitAction(CargoArray &consist_capleft, CargoTypes &refit_mask) :
		consist_capleft(consist_capleft), refit_mask(refit_mask) {}

	/**
	 * Prepares for refitting of a vehicle, subtracting its free capacity from consist_capleft and
	 * adding the cargoes it can refit to to the refit mask.
	 * @param v The vehicle to be refitted.
	 * @return true.
	 */
	bool operator()(const Vehicle *v)
	{
		this->consist_capleft[v->cargo_type] -= v->cargo_cap - v->cargo.ReservedCount();
		this->refit_mask.Set(EngInfo(v->engine_type)->refit_mask);
		return true;
	}
};

/**
 * Action for returning reserved cargo.
 */
struct ReturnCargoAction
{
	Station *st;        ///< Station to give the returned cargo to.
	StationID next_hop; ///< Next hop the cargo should be assigned to.

	/**
	 * Construct a cargo return action.
	 * @param st Station to give the returned cargo to.
	 * @param next_one Next hop the cargo should be assigned to.
	 */
	ReturnCargoAction(Station *st, StationID next_one) : st(st), next_hop(next_one) {}

	/**
	 * Return all reserved cargo from a vehicle.
	 * @param v Vehicle to return cargo from.
	 * @return true.
	 */
	bool operator()(Vehicle *v)
	{
		GoodsEntry &ge = this->st->goods[v->cargo_type];
		v->cargo.Return(UINT_MAX, &ge.CreateData().cargo, &ge, v->cargo_type, this->st->index, v->GetCargoTile(), v->First());
		return true;
	}
};

/**
 * What a vehicle at a stop can still take aboard: a ship what its way ahead floats (docs/water-depth-code.md Ships), and freight what its buyers have
 * room for (DESIGN.md Freight waits off a line). It lives for one loading step, so the buyers are read once per cargo, and only when there is some to take.
 */
class LoadRoom {
	const Vehicle *front;
	std::vector<std::pair<CargoType, uint>> buyers;

	uint BuyersRoom(CargoType cargo)
	{
		const uint remaining = this->Remaining(cargo);
		auto known = std::ranges::find(this->buyers, cargo, &std::pair<CargoType, uint>::first);
		if (known == this->buyers.end()) {
			const uint extra = FreightLoadRoom(this->front, cargo);
			known = this->buyers.insert(this->buyers.end(), {cargo, extra == UINT_MAX ? UINT_MAX : ClampTo<uint>(static_cast<uint64_t>(remaining) + extra)});
		}
		if (known->second == UINT_MAX) return UINT_MAX;
		return known->second > remaining ? known->second - remaining : 0;
	}

	/** @p cargo aboard that stays aboard, with what is reserved for it. */
	uint Remaining(CargoType cargo) const
	{
		uint remaining = 0;
		for (const Vehicle *v = this->front; v != nullptr; v = v->Next()) {
			if (v->cargo_type == cargo) remaining += v->cargo.RemainingCount();
		}
		return remaining;
	}

public:
	explicit LoadRoom(const Vehicle *front) : front(front) {}

	/** Units part @p v can take on top of what it keeps and has reserved, its own capacity aside. UINT_MAX with no cap. */
	uint Of(const Vehicle *v)
	{
		const uint floats = ShipLoadRoom(v);
		if (floats == 0 || !DeliveryKeepsUntaken(v->cargo_type)) return floats;
		return std::min(floats, this->BuyersRoom(v->cargo_type));
	}

	/** Whether the cap on @p cargo can rise while the vehicle stands here, which takes a buyer on its way, full or not. */
	bool CanRise(CargoType cargo) const
	{
		return !DeliveryKeepsUntaken(cargo) || FreightHasOutlet(this->front, cargo);
	}

	/** Capacity of part @p v not yet kept or reserved that it can reserve at @p st, none when nothing waits there. */
	uint Reservable(const Vehicle *v, const Station *st)
	{
		const uint free = v->cargo_cap - v->cargo.RemainingCount();
		if (free == 0 || st->goods[v->cargo_type].CargoAvailableCount() == 0) return 0;
		return std::min(free, this->Of(v));
	}
};

/**
 * Action for finalizing a refit.
 */
struct FinalizeRefitAction
{
	CargoArray &consist_capleft;  ///< Capacities left in the consist.
	Station *st;                  ///< Station to reserve cargo from.
	const CargoStationIDVectorSet &next_station; ///< Next hops to reserve cargo for.
	bool do_reserve;              ///< If the vehicle should reserve.
	Vehicle *cargo_type_loading;  ///< Non-null if vehicle should reserve if the cargo type of the vehicle is a cargo-specific full-load order using this pointer
	LoadRoom &load_room;          ///< What the vehicle may still take aboard.

	/**
	 * Create a finalizing action.
	 * @param consist_capleft Capacities left in the consist.
	 * @param st Station to reserve cargo from.
	 * @param next_station Next hops to reserve cargo for.
	 * @param do_reserve If we should reserve cargo or just add up the capacities.
	 * @param cargo_type_loading Non-null if vehicle should reserve if the cargo type of the vehicle is a cargo-specific full-load order using this pointer
	 * @param load_room What the vehicle may still take aboard.
	 */
	FinalizeRefitAction(CargoArray &consist_capleft, Station *st, const CargoStationIDVectorSet &next_station, bool do_reserve, Vehicle *cargo_type_loading, LoadRoom &load_room) :
		consist_capleft(consist_capleft), st(st), next_station(next_station), do_reserve(do_reserve), cargo_type_loading(cargo_type_loading), load_room(load_room) {}

	/**
	 * Reserve cargo from the station and update the remaining consist capacities with the
	 * vehicle's remaining free capacity.
	 * @param v Vehicle to be finalized.
	 * @return true.
	 */
	bool operator()(Vehicle *v)
	{
		if (this->do_reserve || (cargo_type_loading == nullptr || IsFullLoadOrderLoadType(cargo_type_loading->current_order.GetCargoLoadTypeRaw(v->cargo_type)))) {
			PeepPickupScope peep_pickup(this->st->index, v->owner, v->First());
			this->st->goods[v->cargo_type].CreateData().cargo.Reserve(this->load_room.Reservable(v, this->st),
					&v->cargo, v->cargo_type, this->next_station.Get(v->cargo_type), v->GetCargoTile());
		}
		this->consist_capleft[v->cargo_type] += v->cargo_cap - v->cargo.RemainingCount();
		return true;
	}
};

/**
 * Refit a vehicle in a station.
 * @param v Vehicle to be refitted.
 * @param v_start v->GetFirstEnginePart().
 * @param consist_capleft Added cargo capacities in the consist.
 * @param st Station the vehicle is loading at.
 * @param next_station Possible next stations the vehicle can travel to.
 * @param new_cargo_type Target cargo for refit.
 * @param load_room What the vehicle may still take aboard.
 */
static void HandleStationRefit(Vehicle *v, Vehicle *v_start, CargoArray &consist_capleft, Station *st, CargoStationIDVectorSet next_station, CargoType new_cid, LoadRoom &load_room)
{
	if (!IterateVehicleParts(v_start, IsEmptyAction())) return;
	if (v->type == VehicleType::Train && !IterateVehicleParts(v_start, ThroughLoadTrainInPlatformAction())) return;

	AutoRestoreBackup cur_company(_current_company, v->owner);

	CargoTypes refit_mask = v->GetEngine()->info.refit_mask;

	/* Remove old capacity from consist capacity and collect refit mask. */
	IterateVehicleParts(v_start, PrepareRefitAction(consist_capleft, refit_mask));

	bool is_auto_refit = new_cid == CARGO_AUTO_REFIT;
	bool check_order = (v->First()->current_order.GetLoadType() == OrderLoadType::CargoTypeLoad);
	if (is_auto_refit) {
		/* Get a refittable cargo type with waiting cargo for next_station or StationID::Invalid(). */
		new_cid = v_start->cargo_type;
		for (CargoType cid : refit_mask) {
			if (check_order && v->First()->current_order.GetCargoLoadType(cid) == OrderLoadType::NoLoad) continue;
			if (st->goods[cid].data != nullptr && st->goods[cid].data->cargo.HasCargoFor(next_station.Get(cid))) {
				/* Try to find out if auto-refitting would succeed. In case the refit is allowed,
				 * the returned refit capacity will be greater than zero. */
				Command<Commands::RefitVehicle>::Do(DoCommandFlag::QueryCost, v_start->index, cid, 0xFF, true, false, 1); // Auto-refit and only this vehicle including artic parts.
				/* Try to balance different loadable cargoes between parts of the consist, so that
				 * all of them can be loaded. Avoid a situation where all vehicles suddenly switch
				 * to the first loadable cargo for which there is only one packet. If the capacities
				 * are equal refit to the cargo of which most is available. This is important for
				 * consists of only a single vehicle as those will generally have a consist_capleft
				 * of 0 for all cargoes. */
				if (_returned_refit_capacity > 0 && (consist_capleft[cid] < consist_capleft[new_cid] ||
						(consist_capleft[cid] == consist_capleft[new_cid] &&
						st->goods[cid].CargoAvailableCount() > st->goods[new_cid].CargoAvailableCount()))) {
					new_cid = cid;
				}
			}
		}
	}

	/* Refit if given a valid cargo. */
	if (new_cid < NUM_CARGO && new_cid != GetOverallCargoOfArticulatedVehicle(v_start)) {
		/* StationID::Invalid() because the next hop of the vehicle says nothing if the cargo had been
		 * "via any station" before reserving. Producing more "any station" cargo is better than
		 * misrouting it. */
		IterateVehicleParts(v_start, ReturnCargoAction(st, StationID::Invalid()));
		CommandCost cost = Command<Commands::RefitVehicle>::Do(DoCommandFlag::Execute, v_start->index, new_cid, 0xFF, true, false, 1); // Auto-refit and only this vehicle including artic parts.
		if (cost.Succeeded()) v->First()->profit_this_year -= cost.GetCost() << 8;
	}

	/* Add new capacity to consist capacity and reserve cargo */
	IterateVehicleParts(v_start, FinalizeRefitAction(consist_capleft, st, next_station,
			is_auto_refit || v->First()->current_order.IsFullLoadOrder(),
			(v->First()->current_order.GetLoadType() == OrderLoadType::CargoTypeLoad) ? v->First() : nullptr, load_room));
}

/**
 * Test whether a vehicle can load cargo at a station even if exclusive transport rights are present.
 * @param st Station with cargo waiting to be loaded.
 * @param v Vehicle loading the cargo.
 * @return true when a vehicle can load the cargo.
 */
static bool MayLoadUnderExclusiveRights(const Station *st, const Vehicle *v)
{
	return st->owner != OWNER_NONE || st->town->exclusive_counter == 0 || st->town->exclusivity == v->owner;
}

struct ReserveCargoAction {
	Station *st;
	const CargoStationIDVectorSet &next_station;
	Vehicle *cargo_type_loading;
	bool through_load;
	LoadRoom &load_room;

	ReserveCargoAction(Station *st, const CargoStationIDVectorSet &next_station, Vehicle *cargo_type_loading, bool through_load, LoadRoom &load_room) :
		st(st), next_station(next_station), cargo_type_loading(cargo_type_loading), through_load(through_load), load_room(load_room) {}

	bool operator()(Vehicle *v)
	{
		/* Don't try to reserve cargo if the vehicle has already advanced beyond the station platform */
		if (v->type == VehicleType::Train && Train::From(v)->flags.Test(VehicleRailFlag::BeyondPlatformEnd)) return true;

		if (cargo_type_loading != nullptr) {
			OrderLoadType load_type = cargo_type_loading->current_order.GetCargoLoadTypeRaw(v->cargo_type);
			if (load_type == OrderLoadType::NoLoad) return true;
			if (!IsFullLoadOrderLoadType(load_type) && !through_load) return true;
		}
		const uint reservable = this->load_room.Reservable(v, st);
		if (reservable > 0 && MayLoadUnderExclusiveRights(st, v)) {
			PeepPickupScope peep_pickup(st->index, v->owner, v->First());
			st->goods[v->cargo_type].CreateData().cargo.Reserve(reservable,
					&v->cargo, v->cargo_type, next_station.Get(v->cargo_type), v->GetCargoTile());
		}

		return true;
	}

};

/**
 * Reserves cargo if the full load order and improved_load is set or if the
 * current order allows autorefit.
 * @param st Station where the consist is loading at the moment.
 * @param u Front of the loading vehicle consist.
 * @param consist_capleft If given, save free capacities after reserving there.
 * @param next_station Station(s) the vehicle will stop at next.
 * @param cargo_type_loading check cargo-specific loading type
 * @param through_load through load mode
 * @param load_room What the vehicle may still take aboard.
 */
static void ReserveConsist(Station *st, Vehicle *u, CargoArray *consist_capleft, const CargoStationIDVectorSet &next_station,
		bool cargo_type_loading, bool through_load, LoadRoom &load_room)
{
	/* If there is a cargo payment not all vehicles of the consist have tried to do the refit.
	 * In that case, only reserve if it's a fixed refit and the equivalent of "articulated chain"
	 * a vehicle belongs to already has the right cargo. */
	bool must_reserve = !u->current_order.IsRefit() || u->cargo_payment == nullptr;
	for (Vehicle *v = u->GetMovingFront(); v != nullptr; v = v->GetMovingNext()) {
		assert(v->cargo_cap >= v->cargo.RemainingCount());

		/* Exclude various ways in which the vehicle might not be the head of an equivalent of
		 * "articulated chain". Also don't do the reservation if the vehicle is going to refit
		 * to a different cargo and hasn't tried to do so, yet. */
		if (!v->IsArticulatedPart() &&
				(v->type != VehicleType::Train || !Train::From(v)->IsRearDualheaded()) &&
				(v->type != VehicleType::Aircraft || Aircraft::From(v)->IsNormalAircraft()) &&
				(must_reserve || u->current_order.GetRefitCargo() == v->cargo_type)) {
			IterateVehicleParts(v, ReserveCargoAction(st, next_station, cargo_type_loading ? u : nullptr, through_load, load_room), through_load);
		} else if (through_load && v->type == VehicleType::Train && Train::From(v)->IsRearDualheaded()) {
			ReserveCargoAction(st, next_station, cargo_type_loading ? u : nullptr, through_load, load_room)(v);
		}
		if (consist_capleft == nullptr || v->cargo_cap == 0) continue;
		if (cargo_type_loading) {
			OrderLoadType load_type = u->current_order.GetCargoLoadTypeRaw(v->cargo_type);
			if (load_type == OrderLoadType::NoLoad) continue;
			if (!IsFullLoadOrderLoadType(load_type) && !through_load) continue;
		 }
		(*consist_capleft)[v->cargo_type] += v->cargo_cap - v->cargo.RemainingCount();
	}
}

/**
 * Update the vehicle's load_unload_ticks, the time it will wait until it tries to load or unload
 * again. Adjust for overhang of trains and set it at least to 1.
 * @param front The vehicle to be updated.
 * @param st The station the vehicle is loading at.
 * @param ticks The time it would normally wait, based on cargo loaded and unloaded.
 * @param platform_length_left Platform length left, negative values indicate train is overhanging platform
 */
static void UpdateLoadUnloadTicks(Vehicle *front, const Station *st, int ticks, int platform_length_left)
{
	if (front->type == VehicleType::Train && _settings_game.order.station_length_loading_penalty) {
		/* Each platform tile is worth 2 rail vehicles. */
		int overhang = -platform_length_left;
		if (overhang > 0) {
			ticks <<= 1;
			ticks += (overhang * ticks) / 8;
		}
	}
	/* Always wait at least 1, otherwise we'll wait 'infinitively' long. */
	front->load_unload_ticks = std::max(1, ticks);
}

/**
 * Returns cargo @p front's parts reserved at @p st past its load cap with @p extra more kept aboard, since freight kept
 * aboard a ship fills its cap too (docs/water-depth-code.md Ships).
 */
static void ReturnPastShipLoadCap(Vehicle *front, Station *st, uint64_t extra)
{
	uint64_t over = ShipLoadOverCap(front, extra);
	for (Vehicle *u = front; u != nullptr && over > 0; u = u->Next()) {
		const uint back = std::min(ShipHoldUnitsOver(u, over), u->cargo.ActionCount(VehicleCargoList::MoveToAction::Load));
		if (back == 0) continue;
		GoodsEntry &ge = st->goods[u->cargo_type];
		u->cargo.Return(back, &ge.CreateData().cargo, &ge, u->cargo_type, st->index, u->GetCargoTile(), front);
		over -= std::min(over, ShipHoldMass(u, back));
	}
}

bool KeepShipUnderLoadCap(Vehicle *front)
{
	if (front->type != VehicleType::Ship) return false;
	Ship *ship = Ship::From(front);
	Station *st = Station::Get(front->last_station_visited);
	if (ship->load_cap_stale) UpdateShipLoadCap(ship);
	ReturnPastShipLoadCap(front, st, 0);
	uint64_t over = ShipLoadOverCap(front, 0);
	if (over == 0) return false;
	/* Cargo loaded here goes back unpaid, as reserved cargo does, before cargo from earlier stops gets off. */
	bool returned_any = false;
	for (Vehicle *u = front; u != nullptr && over > 0; u = u->Next()) {
		const uint loaded_here = u->cargo.ActionCount(VehicleCargoList::MoveToAction::Keep) - u->KeptFromBefore();
		if (loaded_here == 0) continue;
		GoodsEntry &ge = st->goods[u->cargo_type];
		const uint back = u->cargo.ReturnKept(std::min(ShipHoldUnitsOver(u, over), loaded_here), &ge.CreateData().cargo, &ge, u->cargo_type, st->index, u->GetCargoTile(), front);
		over -= std::min(over, ShipHoldMass(u, back));
		returned_any = true;
	}
	if (returned_any) {
		front->MarkDirty();
		SetWindowDirty(WindowClass::StationView, st->index);
	}
	if (over == 0) return false;
	if (front->cargo_payment == nullptr) front->cargo_payment = CargoPayment::Create(front);
	bool moved_any = false;
	for (Vehicle *u = front; u != nullptr && over > 0; u = u->Next()) {
		if (u->cargo.ActionCount(VehicleCargoList::MoveToAction::Keep) == 0) continue;
		const GoodsEntry *ge = &st->goods[u->cargo_type];
		RouteFinder finder(ge, u->cargo_type, st->index);
		const uint moved = u->cargo.TransferKept(ShipHoldUnitsOver(u, over), ge, finder, st->index, u->cargo_type, front->cargo_payment, u->GetCargoTile());
		if (moved == 0) continue;
		over -= std::min(over, ShipHoldMass(u, moved));
		moved_any = true;
		u->kept_on_arrival = std::min<uint>(u->kept_on_arrival, u->cargo.ActionCount(VehicleCargoList::MoveToAction::Keep));
		u->vehicle_flags.Set(VehicleFlag::CargoUnloading);
	}
	/* With the packet pool full nothing moves, and holding the ship for it would hold it for good. */
	if (!moved_any) return false;
	front->vehicle_flags.Reset(VehicleFlag::LoadingFinished);
	Debug(misc, 3, "ship {} leaves what it keeps aboard past its load cap at station {}", front->index, st->index);
	return true;
}

/**
 * Stop delivering the freight on @p v staged for delivery at @p st that the station can no longer take. Freight bound here loses its destination,
 * as freight refused on arrival does, unless @p door_room says a taker shut by the hour will take it once open. It stays aboard, but a transfer order
 * puts it off, and so does an unload order unless @p intakes_closed or @p door_room says closed intakes, full rooms or shut doors are all that keep it from the takers here.
 * @param v Vehicle part unloading.
 * @param st Station it unloads at.
 * @param ge Goods entry of the cargo at the station.
 * @param ged Its data, where reserved cargo goes back.
 * @param intakes_closed Whether closed intakes or full rooms are all that refuse the freight.
 * @param over_room Whether the takers' room ran out, rather than the station's acceptance.
 * @param door_room What the takers here whose door is shut by the hour have room for, past what the vehicle already holds for them.
 * @return Whether it kept freight aboard, so the vehicle gets another round to load.
 */
static bool KeepUndelivered(Vehicle *v, Station *st, GoodsEntry *ge, GoodsEntryData *ged, bool intakes_closed, bool over_room, uint door_room = 0)
{
	OrderUnloadType unload_type = GetUnloadType(v);
	/* A transfer puts the freight off here, where it must look for another taker. */
	const bool door = door_room > 0 && unload_type != OrderUnloadType::Transfer;
	if (!door) v->cargo.UndirectRefused(st->index);
	const uint undelivered = v->cargo.ActionCount(VehicleCargoList::MoveToAction::Deliver);
	const uint refused = IsCargoInClass(v->cargo_type, CargoClass::Passengers) ? 0 : undelivered;
	const uint at_door = door ? std::min(refused, door_room) : 0;
	/* What a door keeps past its room stays bound here, and is counted when the door opens or the vehicle leaves. */
	if (over_room && !door) _cargo_delivery_stats.over_room += refused;
	if (unload_type == OrderUnloadType::Unload && (intakes_closed || door)) unload_type = OrderUnloadType::UnloadIfPossible;
	if (unload_type == OrderUnloadType::Transfer || unload_type == OrderUnloadType::Unload) {
		/* Transfer instead of delivering. */
		_cargo_delivery_stats.refused_dropped += refused;
		v->cargo.Reassign<VehicleCargoList::MoveToAction::Deliver, VehicleCargoList::MoveToAction::Transfer>(undelivered);
		return false;
	}
	(door ? _cargo_delivery_stats.door_kept : _cargo_delivery_stats.refused_kept) += door ? at_door : refused;
	const uint new_remaining = v->cargo.RemainingCount() + undelivered;
	if (v->cargo_cap < new_remaining) {
		/* Return some of the reserved cargo to not overload the vehicle. */
		v->cargo.Return(new_remaining - v->cargo_cap, &ged->cargo, ge, v->cargo_type, st->index, v->GetCargoTile(), v->First());
	}
	ReturnPastShipLoadCap(v->First(), st, v->type == VehicleType::Ship ? ShipHoldMass(v, undelivered) : 0);
	/* A stop where it loads nothing set no cap, so the freight it keeps now needs one. */
	if (v->type == VehicleType::Ship) Ship::From(v->First())->load_cap_stale = true;
	/* Keep instead of delivering. This may lead to no cargo being unloaded, so the caller says it unloaded something, else with nothing
	 * loaded either the vehicle would count as finished at this station and get no retry for loading in the next cycle. */
	const uint kept_before = v->KeptFromBefore();
	v->cargo.Reassign<VehicleCargoList::MoveToAction::Deliver, VehicleCargoList::MoveToAction::Keep>(undelivered);
	v->kept_on_arrival = kept_before + undelivered;
	return true;
}

/** The speed a station rating credits @p front with, in the units the rating reads for its vehicle type. */
static uint8_t RatingSpeed(const Vehicle *front)
{
	switch (front->type) {
		case VehicleType::Train:
		case VehicleType::Ship:
			return ClampTo<uint8_t>(front->vcache.cached_max_speed);

		case VehicleType::Road:
			return ClampTo<uint8_t>(front->vcache.cached_max_speed / 2);

		case VehicleType::Aircraft:
			return ClampTo<uint8_t>(Aircraft::From(front)->GetSpeedOldUnits());

		default: NOT_REACHED();
	}
}

/** Record that @p front called at @p ge's station able to load its cargo, which makes the station take that cargo while order.selectgoods is on. */
static void MarkPickupVisit(GoodsEntry *ge, const Vehicle *front)
{
	/* A last speed of 0 reads as no vehicle ever visiting the station. */
	ge->last_speed = RatingSpeed(front);
	ge->last_age = ClampTo<uint8_t>(DateDeltaToYearDelta(front->age));
}

/** Open announcement holds, and the vehicles whose announcement waits for the last hold to close. */
static uint _announce_holds = 0;
static std::vector<VehicleID> _announce_held;

void RefreshLinksAtFullCapacity(Vehicle *front)
{
	std::vector<uint16_t> refit_caps;
	for (const Vehicle *v = front; v != nullptr; v = v->Next()) refit_caps.push_back(v->refit_cap);
	front->ResetRefitCaps();
	LinkRefresher::Run(front);
	auto refit_cap = refit_caps.begin();
	for (Vehicle *v = front; v != nullptr; v = v->Next()) v->refit_cap = *refit_cap++;
}

/**
 * Announce the stops where a running vehicle's orders let it load, as if it had called there, so their industries and
 * houses send cargo before it arrives, and write the links its orders make. A stopped vehicle announces nothing.
 * @param front The vehicle whose orders changed or that was started.
 */
void AnnounceService(Vehicle *front)
{
	/* Orders and starts reach here, and a stop or an order's station decides a station's staff. */
	MarkPeepCompanyJobs(PeepCompanyMark::Stations);
	if (front->orders == nullptr || front->vehstatus.Any({VehState::Stopped, VehState::Crashed})) return;
	if (_announce_holds > 0) {
		_announce_held.push_back(front->index);
		return;
	}
	CargoTypes carried{};
	for (const Vehicle *v = front; v != nullptr; v = v->Next()) {
		if (v->cargo_cap > 0) carried.Set(v->cargo_type);
	}
	for (const Order *order : front->Orders()) {
		if (!order->IsType(OT_GOTO_STATION) || (order->GetNonStopType() & ONSF_NO_STOP_AT_DESTINATION_STATION)) continue;
		Station *st = Station::GetIfValid(order->GetDestination().ToStationID());
		if (st == nullptr) continue;
		CargoTypes loads = carried;
		if (order->IsRefit() && !order->IsAutoRefit()) loads.Set(order->GetRefitCargo());
		for (CargoType cargo : loads) {
			if (order->GetCargoLoadType(cargo) == OrderLoadType::NoLoad) continue;
			GoodsEntry *ge = &st->goods[cargo];
			/* A visited entry keeps the stats of its real visits. */
			if (ge->HasVehicleEverTriedLoading()) continue;
			MarkPickupVisit(ge, front);
			ge->last_vehicle_type = front->type;
			/* The wait clock idles at 255 until cargo arrives, which would truncate that cargo at once. */
			if (!ge->HasRating()) ge->time_since_pickup = 0;
		}
	}

	RefreshLinksAtFullCapacity(front);
}

AnnounceHold::AnnounceHold()
{
	_announce_holds++;
}

AnnounceHold::~AnnounceHold()
{
	if (--_announce_holds > 0) return;
	std::vector<VehicleID> held = std::move(_announce_held);
	_announce_held.clear();
	std::ranges::sort(held);
	const auto [first_repeat, end] = std::ranges::unique(held);
	held.erase(first_repeat, end);
	for (const VehicleID id : held) {
		Vehicle *v = Vehicle::GetIfValid(id);
		if (v != nullptr && v->IsPrimaryVehicle()) AnnounceService(v);
	}
}

/** Announce the service of every running vehicle that shares @p v's orders. */
void AnnounceSharedService(Vehicle *v)
{
	for (Vehicle *u = v->FirstShared(); u != nullptr; u = u->NextShared()) AnnounceService(u);
}

/** Whether any part of @p front has @p cargo aboard. */
static bool CarriesCargo(const Vehicle *front, CargoType cargo)
{
	for (const Vehicle *v = front; v != nullptr; v = v->Next()) {
		if (v->cargo_type == cargo && v->cargo.StoredCount() > 0) return true;
	}
	return false;
}

/**
 * Loads/unload the vehicle if possible.
 * @param front the vehicle to be (un)loaded
 */
static void LoadUnloadVehicle(Vehicle *front)
{
	assert(front->current_order.IsType(OT_LOADING));

	StationID last_visited = front->last_station_visited;
	Station *st = Station::Get(last_visited);

	Vehicle *station_vehicle = front;
	if (front->type == VehicleType::Train) station_vehicle = Train::From(front)->GetStationLoadingVehicle();
	TileIndex station_tile = station_vehicle->tile;

	SCOPE_INFO_FMT([&], "LoadUnloadVehicle: {}, {}, {}, 0x{:X}", StationInfoDumper(st), VehicleInfoDumper(front), VehicleInfoDumper(station_vehicle), station_tile);

	KeepShipUnderLoadCap(front);

	bool pull_through_mode = false;
	bool load_unload_not_yet_in_station = false;
	bool unload_payment_not_yet_in_station = false;
	if (front->type == VehicleType::Train && front->cur_real_order_index < front->GetNumOrders()) {
		Order *order = front->GetOrder(front->cur_real_order_index);
		if (order->IsType(OT_GOTO_STATION) && order->GetDestination() == last_visited &&
				order->GetStopLocation() == OrderStopLocation::Through) {
			pull_through_mode = true;
			for (Vehicle *v = front; v != nullptr; v = v->Next()) {
				/* Passengers may not be through-loaded */
				if (v->cargo_cap > 0 && IsCargoInClass(v->cargo_type, CargoClass::Passengers)) {
					pull_through_mode = false;
					if (_local_company == v->owner) {
						AddNewsItem(GetEncodedString(STR_VEHICLE_LOAD_THROUGH_NOT_ALLOWED_PASSENGERS, front->index), NewsType::Advice, NewsStyle::Small, {NewsFlag::InColour, NewsFlag::VehicleParam0},
								front->index);
					}
					break;
				}
				/* Disallow through-load when any part of train is in a depot, to prevent cheating */
				if (Train::From(v)->IsInDepot()) {
					pull_through_mode = false;
					if (_local_company == v->owner) {
						EncodedString msg = GetEncodedString(STR_VEHICLE_LOAD_THROUGH_ABORTED_DEPOT, front->index, order->GetDestination());
						AddNewsItem(std::move(msg), NewsType::Advice, NewsStyle::Small, {NewsFlag::InColour, NewsFlag::VehicleParam0},
								front->index, order->GetDestination().ToStationID());
					}
					break;
				}
			}
		}
	}
	int platform_length_left = 0;
	if (pull_through_mode) {
		platform_length_left = st->GetPlatformLength(station_tile, ReverseDiagDir(DirToDiagDir(station_vehicle->GetMovingDirection()))) * TILE_SIZE - GetTileMarginInFrontOfTrain(Train::From(station_vehicle));
	} else if (front->type == VehicleType::Train) {
		platform_length_left = st->GetPlatformLength(station_tile) * TILE_SIZE - front->GetGroundVehicleCache()->cached_total_length;
	}

	CargoStationIDVectorSet next_station = front->GetNextStoppingStation();

	bool use_autorefit = front->current_order.IsRefit() && front->current_order.GetRefitCargo() == CARGO_AUTO_REFIT;
	CargoArray consist_capleft{};
	bool should_reserve_consist = false;
	bool reserve_consist_cargo_type_loading = false;
	if (_settings_game.order.improved_load && use_autorefit) {
		if (front->cargo_payment == nullptr) should_reserve_consist = true;
	} else {
		const OrderLoadType load_type = front->current_order.GetLoadType();
		if (IsFullLoadOrderLoadType(load_type) || (load_type == OrderLoadType::CargoTypeLoad) || pull_through_mode) {
			should_reserve_consist = true;
			reserve_consist_cargo_type_loading = (load_type == OrderLoadType::CargoTypeLoad);
		}
	}
	LoadRoom load_room(front);
	if (should_reserve_consist) {
		const auto reserved_count = [&]() {
			uint reserved = 0;
			for (const Vehicle *v = front; v != nullptr; v = v->Next()) reserved += v->cargo.ReservedCount();
			return reserved;
		};
		const uint reserved_before = reserved_count();
		ReserveConsist(st, front,
				(use_autorefit && front->load_unload_ticks != 0) ? &consist_capleft : nullptr,
				next_station,
				reserve_consist_cargo_type_loading,
				pull_through_mode,
				load_room);
		/* Room another vehicle asks about this tick already has the freight reserved here on its way. */
		if (reserved_count() != reserved_before) UpdateFreightPlans(front);
	}

	/* We have not waited enough time till the next round of loading/unloading */
	if (front->load_unload_ticks != 0) return;

	if (front->type == VehicleType::Train && (!IsTileType(station_tile, TileType::Station) || GetStationIndex(station_tile) != st->index)) {
		/* The train reversed in the station. Take the "easy" way
		 * out and let the train just leave as it always did. */
		front->vehicle_flags.Set(VehicleFlag::LoadingFinished);
		front->load_unload_ticks = 1;
		return;
	}

	int new_load_unload_ticks = 0;
	bool dirty_vehicle = false;
	bool dirty_station = false;

	bool completely_emptied = true;
	bool anything_unloaded  = false;
	bool anything_loaded    = false;
	PeepIntakeCheck intakes{st};
	CargoTypes full_load_amount{};
	CargoTypes cargo_not_full{};
	CargoTypes cargo_full{};
	CargoTypes reservation_left{};
	CargoTypes not_yet_in_station_cargo_not_full{};
	CargoTypes not_yet_in_station_cargo_full{};
	CargoTypes beyond_platform_end_cargo_full{};

	front->cur_speed = 0;

	UnloadKeptFreight(front);
	PutOffRiders(front);
	CargoPayment *payment = front->cargo_payment;

	uint artic_part = 0; // Articulated part we are currently trying to load. (not counting parts without capacity)
	bool suppress_artic_load = false;
	Vehicle *moving_front = front->GetMovingFront();
	for (Vehicle *v = moving_front; v != nullptr; v = v->GetMovingNext()) {
		if (pull_through_mode && Train::From(v)->flags.Test(VehicleRailFlag::BeyondPlatformEnd)) {
			if (v->cargo_cap != 0) {
				if (v->cargo.StoredCount() >= v->cargo_cap) {
					beyond_platform_end_cargo_full.Set(v->cargo_type);
				}
			}
			continue;
		}
		if (pull_through_mode && Train::From(v)->IsMovingUnitStart()) {
			Train *t = Train::From(v);
			int length = 0;
			Train *u = t;
			do {
				length += u->gcache.cached_veh_length;
				u = u->GetMovingNext();
			} while (u != nullptr && !u->IsMovingUnitStart());
			if (v != station_vehicle && !t->GetMovingPrev()->flags.Test(VehicleRailFlag::BeyondPlatformEnd) && length > platform_length_left) {
				for (Train *skip = t; skip != nullptr; skip = skip->GetMovingNext()) {
					skip->flags.Set(VehicleRailFlag::NotYetInPlatform);
					if (skip->vehicle_flags.Test(VehicleFlag::CargoUnloading)) {
						unload_payment_not_yet_in_station = true;
						load_unload_not_yet_in_station = true;
					} else if (skip->cargo.ReservedCount() || skip->cargo.UnloadCount() || (skip->cargo_cap != 0 && front->current_order.IsRefit())) {
						load_unload_not_yet_in_station = true;
					}
					if (skip->cargo_cap != 0) {
						if (skip->cargo.StoredCount() >= skip->cargo_cap) {
							not_yet_in_station_cargo_full.Set(skip->cargo_type);
						} else {
							not_yet_in_station_cargo_not_full.Set(skip->cargo_type);
						}
					}
				}
				break; // articulated vehicle won't fit in platform, no loading
			}
			platform_length_left -= length;
		}
		if (v == moving_front || (v->type == VehicleType::Train ? Train::From(v)->IsMovingUnitStart() : !v->IsArticulatedPart())) {
			artic_part = 0;
			suppress_artic_load = false;
		}
		if (v->cargo_cap == 0) continue;
		artic_part++;

		/* ge and ged must both be changed together, when the cargo is changed (e.g. after HandleStationRefit) */
		GoodsEntry *ge = &st->goods[v->cargo_type];
		GoodsEntryData *ged = &ge->CreateData();

		if (v->vehicle_flags.Test(VehicleFlag::CargoUnloading) && payment == nullptr) {
			/* Once the payment has been made, never attempt to unload again */
			v->vehicle_flags.Reset(VehicleFlag::CargoUnloading);
		}

		/* A ship puts off what it keeps past its load cap at a stop that unloads nothing too. */
		const bool puts_off = GetUnloadType(v) != OrderUnloadType::NoUnload || (v->type == VehicleType::Ship && v->cargo.ActionCount(VehicleCargoList::MoveToAction::Transfer) > 0);
		if (v->vehicle_flags.Test(VehicleFlag::CargoUnloading) && puts_off) {
			uint cargo_count = v->cargo.UnloadCount();
			uint amount_unloaded = _settings_game.order.gradual_loading ? std::min(cargo_count, GetLoadAmount(v)) : cargo_count;
			bool remaining = false; // Are there cargo entities in this vehicle that can still be unloaded here?

			if (!ge->status.Test(GoodsEntry::State::Acceptance) && v->cargo.ActionCount(VehicleCargoList::MoveToAction::Deliver) > 0) {
				/* The station no longer accepts this cargo. When an intake closes while the vehicle unloads, an unload order keeps the rest aboard,
				 * as when the intake was already closed on arrival. */
				if (KeepUndelivered(v, st, ge, ged, intakes.Withholds(v->cargo_type), false)) anything_unloaded = true;
			}

			auto prepare_transfer = [&]() {
				/* Mark the station dirty if we transfer, but not if we only deliver. */
				dirty_station = true;

				if (!ge->HasRating()) {
					/* Upon transferring cargo, make sure the station has a rating. Fake a pickup for the
					 * first unload to prevent the cargo from quickly decaying after the initial drop. */
					ge->time_since_pickup = 0;
					ge->status.Set(GoodsEntry::State::Rating);
				}
			};
			if (v->cargo.ActionCount(VehicleCargoList::MoveToAction::Transfer) > 0) prepare_transfer();

			assert(payment != nullptr);
			const uint unload_asked = amount_unloaded;
			amount_unloaded = v->cargo.Unload(amount_unloaded, &ged->cargo, &ged->arrivals, v->cargo_type, payment, v->GetCargoTile(), st->index);
			if (amount_unloaded < unload_asked && v->cargo.ActionCount(VehicleCargoList::MoveToAction::Deliver) > 0) {
				/* The takers ran out of room or shut their door since the vehicle arrived, so the rest waits aboard as at a closed intake. */
				if (KeepUndelivered(v, st, ge, ged, true, true, DoorRoomAt(st, v->cargo_type, front, true).total)) {
					anything_unloaded = true;
				} else {
					/* A transfer order puts it off this round, else it would ride on once unloading ends. */
					prepare_transfer();
					amount_unloaded += v->cargo.Unload(unload_asked - amount_unloaded, &ged->cargo, &ged->arrivals, v->cargo_type, payment, v->GetCargoTile(), st->index);
				}
			}
			remaining = v->cargo.UnloadCount() > 0;
			if (amount_unloaded > 0) {
				dirty_vehicle = true;
				anything_unloaded = true;
				new_load_unload_ticks += amount_unloaded;
				NotePeepStationHandled(st, v, amount_unloaded);

				/* Deliver goods to the station */
				st->time_since_unload = 0;
			}

			if (_settings_game.order.gradual_loading && remaining) {
				completely_emptied = false;
			} else {
				/* We have finished unloading (cargo count == 0) */
				v->vehicle_flags.Reset(VehicleFlag::CargoUnloading);
			}
			if (front->current_order.IsRefit() && front->current_order.GetRefitCargo() != v->cargo_type) {
				suppress_artic_load = true;
			}
			continue;
		}

		/* Do not pick up goods when we have no-load set or loading is stopped.
		 * Per-cargo no-load orders can only be checked after attempting to refit. */
		if (front->current_order.GetLoadType() == OrderLoadType::NoLoad || front->vehicle_flags.Test(VehicleFlag::StopLoading)) continue;

		/* This order has a refit, if this is the first vehicle part carrying cargo and the whole vehicle is empty, try refitting. */
		if (front->current_order.IsRefit() && artic_part == 1) {
			Vehicle *v_start = v->GetFirstEnginePart();
			if (front->current_order.GetRefitCargo() != v->cargo_type && IterateVehicleParts(v_start, IsUnloadingAction())) {
				suppress_artic_load = true;
				continue;
			}
			HandleStationRefit(v, v_start, consist_capleft, st, next_station, front->current_order.GetRefitCargo(), load_room);
			ge = &st->goods[v->cargo_type];
			ged = &ge->CreateData();
		}

		if (suppress_artic_load) continue;

		/* Do not pick up goods when we have no-load set. */
		if (GetLoadType(v) == OrderLoadType::NoLoad) continue;

		/* As we're loading here the following link can carry the full capacity of the vehicle. */
		v->refit_cap = v->cargo_cap;

		MarkPickupVisit(ge, front);

		assert(v->cargo_cap >= v->cargo.StoredCount());
		/* Capacity available for loading more cargo. */
		uint cap_left = v->cargo_cap - v->cargo.StoredCount();
		/* Cargo it reserved is already counted by the cap. The rest of its load must fit the cap's room. */
		const bool asks_buyers = cap_left > 0 && (ged->cargo.AvailableCount() > 0 || IsFullLoadFor(front->current_order, v->cargo_type));
		const uint cap_room = asks_buyers ? load_room.Of(v) : ShipLoadRoom(v);
		if (cap_room != UINT_MAX) cap_left = std::min(cap_left, v->cargo.ReservedCount() + cap_room);

		if (cap_left > 0) {
			/* If vehicle can load cargo, reset time_since_pickup. */
			ge->time_since_pickup = 0;
			ge->last_vehicle_type = v->type;

			/* If there's goods waiting at the station, and the vehicle
			 * has capacity for it, load it on the vehicle. */
			if ((v->cargo.ActionCount(VehicleCargoList::MoveToAction::Load) > 0 || ged->cargo.AvailableCount() > 0) && MayLoadUnderExclusiveRights(st, v)) {
				if (v->cargo.StoredCount() == 0) TriggerVehicleRandomisation(v, VehicleRandomTrigger::NewCargo);
				if (_settings_game.order.gradual_loading) cap_left = std::min(cap_left, GetLoadAmount(v));

				PeepPickupScope peep_pickup(st->index, v->owner, v->First());
				uint loaded = ged->cargo.Load(cap_left, &v->cargo, v->cargo_type, next_station.Get(v->cargo_type), v->GetCargoTile());
				if (v->cargo.ActionCount(VehicleCargoList::MoveToAction::Load) > 0) {
					/* Remember if there are reservations left so that we don't stop
					 * loading before they're loaded. */
					reservation_left.Set(v->cargo_type);
				}

				/* Store whether the maximum possible load amount was loaded or not.*/
				if (loaded == cap_left) {
					full_load_amount.Set(v->cargo_type);
				} else {
					full_load_amount.Reset(v->cargo_type);
				}

				/* TODO: Regarding this, when we do gradual loading, we
				 * should first unload all vehicles and then start
				 * loading them. Since this will cause
				 * VEHICLE_TRIGGER_EMPTY to be called at the time when
				 * the whole vehicle chain is really totally empty, the
				 * completely_emptied assignment can then be safely
				 * removed; that's how TTDPatch behaves too. --pasky */
				if (loaded > 0) {
					completely_emptied = false;
					anything_loaded = true;
					OnLineVehicleLoaded(front, v->cargo_type, loaded);
					OnFreightVehicleLoaded(front, v->cargo_type);

					st->time_since_load = 0;
					NotePeepStationHandled(st, v, loaded);

					if (ged->cargo.TotalCount() == 0) {
						TriggerStationRandomisation(st, st->xy, StationRandomTrigger::CargoTaken, v->cargo_type);
						TriggerStationAnimation(st, st->xy, StationAnimationTrigger::CargoTaken, v->cargo_type);
						TriggerAirportAnimation(st, AirportAnimationTrigger::CargoTaken, v->cargo_type);
						TriggerRoadStopRandomisation(st, st->xy, StationRandomTrigger::CargoTaken, v->cargo_type);
						TriggerRoadStopAnimation(st, st->xy, StationAnimationTrigger::CargoTaken, v->cargo_type);
					}

					new_load_unload_ticks += loaded;

					dirty_vehicle = dirty_station = true;
				}
			}
		}

		const bool cap_reached = cap_room != UINT_MAX && v->cargo.ReservedCount() == 0 && (asks_buyers ? load_room.Of(v) : ShipLoadRoom(v)) == 0;
		/* An empty vehicle told to fill up waits for its buyers' room as it waits for freight, where one with a part load has what it came for. */
		if (v->cargo.StoredCount() >= v->cargo_cap || (cap_reached && (CarriesCargo(front, v->cargo_type) || !load_room.CanRise(v->cargo_type)))) {
			cargo_full.Set(v->cargo_type);
		} else {
			cargo_not_full.Set(v->cargo_type);
		}
	}

	if (anything_loaded || anything_unloaded) {
		UpdateFreightPlans(front);
		if (front->type == VehicleType::Train) {
			TriggerStationRandomisation(st, station_tile, StationRandomTrigger::VehicleLoads);
			TriggerStationAnimation(st, station_tile, StationAnimationTrigger::VehicleLoads);
		} else if (front->type == VehicleType::Road) {
			TriggerRoadStopRandomisation(st, station_tile, StationRandomTrigger::VehicleLoads);
			TriggerRoadStopAnimation(st, station_tile, StationAnimationTrigger::VehicleLoads);
		}
	}

	/* Only set completely_emptied, if we just unloaded all remaining cargo */
	completely_emptied &= anything_unloaded;

	if (!anything_unloaded && !unload_payment_not_yet_in_station) delete payment;

	front->vehicle_flags.Reset(VehicleFlag::StopLoading);

	CargoTypes full_load_cargo_mask{};
	if (front->current_order.IsFullLoadOrder()) {
		full_load_cargo_mask = ALL_CARGOTYPES;
	} else if (front->current_order.GetLoadType() == OrderLoadType::CargoTypeLoad) {
		for (Vehicle *v = front; v != nullptr; v = v->Next()) {
			if (IsFullLoadOrderLoadType(front->current_order.GetCargoLoadTypeRaw(v->cargo_type))) {
				full_load_cargo_mask.Set(v->cargo_type);
			}
		}
	}
	/* The call of an on-call line already waits for a load worth the run, and a linked producer can make too little to fill a vehicle (DESIGN.md Freight departures on call). */
	const bool waits_for_full = full_load_cargo_mask.Any() && LineFullLoadHolds(front, front->cur_real_order_index, full_load_cargo_mask);
	auto may_leave_early = [&]() -> bool {
		switch (front->current_order.GetLeaveType()) {
			case OLT_NORMAL:
				return false;

			case OLT_LEAVE_EARLY:
				return true;

			case OLT_LEAVE_EARLY_FULL_ANY:
				return !((front->type == VehicleType::Aircraft && IsCargoInClass(front->cargo_type, CargoClass::Passengers) && front->cargo_cap > front->cargo.StoredCount()) ||
					((cargo_not_full | not_yet_in_station_cargo_not_full).Any() && ((cargo_full | beyond_platform_end_cargo_full) & ~(cargo_not_full | not_yet_in_station_cargo_not_full)).None()));

			case OLT_LEAVE_EARLY_FULL_ALL:
				return (cargo_not_full | not_yet_in_station_cargo_not_full).None();

			default:
				NOT_REACHED();
		}
	};
	if (anything_loaded || anything_unloaded) {
		if (_settings_game.order.gradual_loading) {
			/* The time it takes to load one 'slice' of cargo or passengers depends
			 * on the vehicle type - the values here are those found in TTDPatch */
			constexpr VehicleTypeIndexArray<const uint> gradual_loading_wait_time = { 40, 20, 10, 20 };

			new_load_unload_ticks = gradual_loading_wait_time[front->type];
		}
		/* Stretching the wait slows a load amount of 1 as much as any other. */
		new_load_unload_ticks = PeepStaffedLoadTicks(st, new_load_unload_ticks);
		new_load_unload_ticks = RemoteStandLoadTicks(front, new_load_unload_ticks);
		new_load_unload_ticks = QuayLoadTicks(front, st, new_load_unload_ticks);
		/* We loaded less cargo than possible for all cargo types and it's not full
		 * load and we're not supposed to wait any longer: stop loading. */
		if (!anything_unloaded && full_load_amount.None() && reservation_left.None() && !waits_for_full &&
				(front->current_order_time >= (uint)std::max<int>((int)front->current_order.GetTimetabledWait() - (int)front->lateness_counter, 0) ||
				may_leave_early())) {
			front->vehicle_flags.Set(VehicleFlag::StopLoading);
			if (may_leave_early()) {
				front->current_order.SetLeaveType(OLT_LEAVE_EARLY);
			}
		}

		UpdateLoadUnloadTicks(front, st, new_load_unload_ticks, platform_length_left);
	} else {
		UpdateLoadUnloadTicks(front, st, 20, platform_length_left); // We need the ticks for link refreshing.
		bool finished_loading = true;
		if (full_load_cargo_mask.Any()) {
			const bool full_load_any_order = front->current_order.GetLoadType() == OrderLoadType::FullLoadAny;
			if (!waits_for_full) {
				/* Only the parts outside the platform below still pull in. */
			} else if (full_load_any_order) {
				/* if the aircraft carries passengers and is NOT full, then
				 * continue loading, no matter how much mail is in */
				if ((front->type == VehicleType::Aircraft && IsCargoInClass(front->cargo_type, CargoClass::Passengers) && front->cargo_cap > front->cargo.StoredCount()) ||
						(cargo_not_full.Any() && ((cargo_full | beyond_platform_end_cargo_full) & ~cargo_not_full).None())) { // There are still non-full cargoes
					finished_loading = false;
				}
			} else if ((cargo_not_full & full_load_cargo_mask).Any()) {
				finished_loading = false;
			}
			if (finished_loading && pull_through_mode) {
				if (full_load_any_order) {
					if (not_yet_in_station_cargo_not_full.Any() &&
							((cargo_full | not_yet_in_station_cargo_full) & ~(cargo_not_full | not_yet_in_station_cargo_not_full)).None()) {
						finished_loading = false;
						Train::From(front)->flags.Set(VehicleRailFlag::AdvanceInPlatform);
					}
				} else if (not_yet_in_station_cargo_not_full.Any()) {
					finished_loading = false;
					Train::From(front)->flags.Set(VehicleRailFlag::AdvanceInPlatform);
				}
			}
		}

		if (finished_loading && pull_through_mode && load_unload_not_yet_in_station) {
			finished_loading = false;
			Train::From(front)->flags.Set(VehicleRailFlag::AdvanceInPlatform);
		}

		/* Refresh next hop stats if we're full loading to make the links
		 * known to the distribution algorithm and allow cargo to be sent
		 * along them. Otherwise the vehicle could wait for cargo
		 * indefinitely if it hasn't visited the other links yet, or if the
		 * links die while it's loading. */
		if (!finished_loading) LinkRefresher::Run(front, true, true);

		front->vehicle_flags.Set(VehicleFlag::LoadingFinished, finished_loading);

		if (finished_loading && may_leave_early()) {
			front->current_order.SetLeaveType(OLT_LEAVE_EARLY);
		}
	}

	/* Calculate the loading indicator fill percent and display
	 * In the Game Menu do not display indicators
	 * If _settings_client.gui.loading_indicators == 2, show indicators (bool can be promoted to int as 0 or 1 - results in 2 > 0,1 )
	 * if _settings_client.gui.loading_indicators == 1, _local_company must be the owner or must be a spectator to show ind., so 1 > 0
	 * if _settings_client.gui.loading_indicators == 0, do not display indicators ... 0 is never greater than anything
	 */
	if (_game_mode != GameMode::Menu && !IsHeadless() && (_settings_client.gui.loading_indicators > (uint)(front->owner != _local_company && _local_company != COMPANY_SPECTATOR))
			&& !front->current_order.IsType(OT_LOADING_ADVANCE)) {
		/* The loading status timer (peep_loading.cpp) keeps the tag up to date, so the loop only places it. */
		if (front->fill_percent_te_id == INVALID_TE_ID) {
			const StringID tag = anything_loaded ? (anything_unloaded ? STR_PERCENT_UP_DOWN : STR_PERCENT_UP) : (anything_unloaded ? STR_PERCENT_DOWN : STR_PERCENT_NONE_GREY);
			front->fill_percent_te_id = ShowFillingPercent(moving_front->x_pos, moving_front->y_pos, moving_front->z_pos + 20, CalcPercentVehicleFilled(front), tag);
		}
	}
	SetWindowWidgetDirty(WindowClass::VehicleView, front->index, WID_VV_START_STOP);

	if (completely_emptied) {
		/* Make sure the vehicle is marked dirty, since we need to update the NewGRF
		 * properties such as weight, power and TE whenever the trigger runs. */
		dirty_vehicle = true;
		TriggerVehicleRandomisation(front, VehicleRandomTrigger::Empty);
	}

	if (dirty_vehicle) {
		DirtyVehicleListWindowForVehicle(front);
		SetWindowDirty(WindowClass::VehicleDetails, front->index);
		front->MarkDirty();
	}
	if (dirty_station) {
		st->MarkTilesDirty(true);
		SetWindowDirty(WindowClass::StationView, st->index);
		SetWindowDirty(WindowClass::StationList, st->owner);
	}
}

/**
 * Load/unload the vehicles in this station according to the order
 * they entered.
 * @param st the station to do the loading/unloading for
 */
void LoadUnloadStation(Station *st)
{
	/* No vehicle is here... */
	if (st->loading_vehicles.empty()) return;

	Vehicle *last_loading = nullptr;

	/* Check if anything will be loaded at all. Otherwise we don't need to reserve either. */
	for (Vehicle *v : st->loading_vehicles) {
		if (v->vehstatus.Any({VehState::Stopped, VehState::Crashed}) || v->current_order.IsType(OT_LOADING_ADVANCE)) continue;

		assert(v->load_unload_ticks != 0);
		if (--v->load_unload_ticks == 0) last_loading = v;
	}

	/* We only need to reserve and load/unload up to the last loading vehicle.
	 * Anything else will be forgotten anyway after returning from this function.
	 *
	 * Especially this means we do _not_ need to reserve cargo for a single
	 * consist in a station which is not allowed to load yet because its
	 * load_unload_ticks is still not 0.
	 */
	if (last_loading == nullptr) return;

	for (Vehicle *v : st->loading_vehicles) {
		if (!v->vehstatus.Any({VehState::Stopped, VehState::Crashed}) && !v->current_order.IsType(OT_LOADING_ADVANCE)) LoadUnloadVehicle(v);
		if (v == last_loading) break;
	}

	TriggerDeliveredIndustries();
}

/**
 * Monthly update of the economic data (of the companies as well as economic fluctuations).
 */
void CompaniesCalendarMonthlyLoop()
{
	if (_settings_game.economy.inflation) {
		AddInflation();
		RecomputePrices();
	}
}

/**
 * Monthly update of the economic data (of the companies as well as economic fluctuations).
 */
void CompaniesEconomyMonthlyLoop()
{
	CompaniesPayInterest();
	CompaniesGenStatistics();
	HandleEconomyFluctuations();
	UpdatePeepFuelMarket();
}

static void DoAcquireCompany(Company *c, bool hostile_takeover)
{
	CompanyID ci = c->index;

	Debug(desync, 1, "buy_company: {}, buyer: {}, bought: {}", debug_date_dumper().HexDate(), _current_company, ci);

	auto cni = std::make_unique<CompanyNewsInformation>(STR_NEWS_COMPANY_MERGER_TITLE, c, Company::Get(_current_company));
	EncodedString headline = hostile_takeover
		? GetEncodedString(STR_NEWS_MERGER_TAKEOVER_TITLE, cni->company_name, cni->other_company_name)
		: GetEncodedString(STR_NEWS_COMPANY_MERGER_DESCRIPTION, cni->company_name, cni->other_company_name, c->bankrupt_value);
	AddCompanyNewsItem(std::move(headline), std::move(cni));
	AI::BroadcastNewEvent(new ScriptEventCompanyMerger(ci, _current_company));
	Game::NewEvent(new ScriptEventCompanyMerger(ci, _current_company));

	ChangeOwnershipOfCompanyItems(ci, _current_company);

	PostAcquireCompany(c);
}

void PostAcquireCompany(Company *c)
{
	if (c->is_ai) AI::Stop(c->index);

	c->bankrupt_asked = CompanyMask{};

	CloseCompanyWindows(c->index);
	InvalidateWindowClassesData(WindowClass::TrainList, 0);
	InvalidateWindowClassesData(WindowClass::TraceRestrictSlots, 0);
	InvalidateWindowClassesData(WindowClass::ShipList, 0);
	InvalidateWindowClassesData(WindowClass::RoadVehicleList, 0);
	InvalidateWindowClassesData(WindowClass::AircraftList, 0);
	InvalidateWindowClassesData(WindowClass::DepartureBoard, 0);
	/* The bought company's lines moved to the buyer with their groups. */
	InvalidateWindowClassesData(WindowClass::LineList, 0);
	InvalidateWindowClassesData(WindowClass::LineView, 0);
	InvalidateWindowClassesData(WindowClass::LineStops, VIWD_MODIFY_ORDERS);
	InvalidateWindowData(WindowClass::NetworkClientList, 0);

	delete c;

	CheckCaches(true, nullptr, CHECK_CACHE_ALL | CHECK_CACHE_EMIT_LOG);
}

/**
 * Acquire shares in an opposing company.
 * @param flags type of operation
 * @param target_company company to buy the shares from
 * @return the cost of this operation or an error
 */
CommandCost CmdBuyShareInCompany(DoCommandFlags flags, CompanyID target_company)
{
	CommandCost cost(ExpensesType::Other);
	Company *c = Company::GetIfValid(target_company);

	/* Check if buying shares is allowed (protection against modified clients)
	 * Cannot buy own shares */
	if (c == nullptr || !_settings_game.economy.allow_shares || _current_company == target_company) return CMD_ERROR;

	/* Protect new companies from hostile takeovers */
	if (c->age_years < _settings_game.economy.min_years_for_shares) return CommandCost(STR_ERROR_PROTECTED);

	/* Those lines are here for network-protection (clients can be slow) */
	if (GetAmountOwnedBy(c, COMPANY_SPECTATOR) == 0) return cost;

	if (GetAmountOwnedBy(c, COMPANY_SPECTATOR) == 1) {
		if (!c->is_ai) return cost; //  We can not buy out a real company (temporarily). TODO: well, enable it obviously.

		if (GetAmountOwnedBy(c, _current_company) == 3 && !CheckTakeoverVehicleLimit(_current_company, target_company)) return CommandCost(STR_ERROR_TOO_MANY_VEHICLES_IN_GAME);
	}


	cost.AddCost(CalculateCompanyValue(c) >> 2);
	if (flags.Test(DoCommandFlag::Execute)) {
		auto unowned_share = std::find(c->share_owners.begin(), c->share_owners.end(), INVALID_OWNER);
		assert(unowned_share != c->share_owners.end()); // share owners is guaranteed to contain at least one INVALID_OWNER, i.e. unowned share
		*unowned_share = _current_company;

		auto current_company_owns_share = [](auto share_owner) { return share_owner == _current_company; };
		if (std::all_of(c->share_owners.begin(), c->share_owners.end(), current_company_owns_share)) {
			DoAcquireCompany(c, true);
		}
		InvalidateWindowData(WindowClass::Company, target_company);
		CompanyAdminUpdate(c);
	}
	return cost;
}

/**
 * Sell shares in an opposing company.
 * @param flags type of operation
 * @param target_company company to sell the shares from
 * @return the cost of this operation or an error
 */
CommandCost CmdSellShareInCompany(DoCommandFlags flags, CompanyID target_company)
{
	Company *c = Company::GetIfValid(target_company);

	/* Cannot sell own shares */
	if (c == nullptr || _current_company == target_company) return CMD_ERROR;

	/* Check if selling shares is allowed (protection against modified clients).
	 * However, we must sell shares of companies being closed down. */
	if (!_settings_game.economy.allow_shares && !flags.Test(DoCommandFlag::Bankrupt)) return CMD_ERROR;

	/* Those lines are here for network-protection (clients can be slow) */
	if (GetAmountOwnedBy(c, _current_company) == 0) return CommandCost();

	/* adjust it a little to make it less profitable to sell and buy */
	Money cost = CalculateCompanyValue(c) >> 2;
	cost = -(cost - (cost >> 7));

	if (flags.Test(DoCommandFlag::Execute)) {
		auto our_owner = std::find(c->share_owners.begin(), c->share_owners.end(), _current_company);
		assert(our_owner != c->share_owners.end()); // share owners is guaranteed to contain at least one INVALID_OWNER
		*our_owner = INVALID_OWNER;
		InvalidateWindowData(WindowClass::Company, target_company);
		CompanyAdminUpdate(c);
	}
	return CommandCost(ExpensesType::Other, cost);
}

/**
 * Buy up another company.
 * When a competing company is gone bankrupt you get the chance to purchase
 * that company.
 * @todo currently this only works for AI companies
 * @param flags type of operation
 * @param target_company company to buy up
 * @param hostile_takeover whether to buy up the company even if it is not bankrupt
 * @return the cost of this operation or an error
 */
CommandCost CmdBuyCompany(DoCommandFlags flags, CompanyID target_company, bool hostile_takeover)
{
	Company *c = Company::GetIfValid(target_company);
	if (c == nullptr) return CMD_ERROR;

	if (hostile_takeover && _settings_game.economy.allow_shares) return CMD_ERROR;

	/* If you do a hostile takeover but the company went bankrupt, buy it via bankruptcy rules. */
	if (hostile_takeover && c->bankrupt_asked.Test(_current_company)) hostile_takeover = false;

	/* Disable takeovers when not asked */
	if (!hostile_takeover && !c->bankrupt_asked.Test(_current_company)) return CMD_ERROR;

	/* Only allow hostile takeover of AI companies and when in single player */
	if (hostile_takeover && !c->is_ai) return CMD_ERROR;
	if (hostile_takeover && _networking) return CMD_ERROR;

	/* Disable taking over the local company in singleplayer mode */
	if (!_networking && _local_company == c->index) return CMD_ERROR;

	/* Do not allow companies to take over themselves */
	if (target_company == _current_company) return CMD_ERROR;

	/* Do not allow takeover if the resulting company would have too many vehicles. */
	if (!CheckTakeoverVehicleLimit(_current_company, target_company)) return CommandCost(STR_ERROR_TOO_MANY_VEHICLES_IN_GAME);

	/* Get the cost here as the company is deleted in DoAcquireCompany.
	 * For bankruptcy this amount is calculated when the offer was made;
	 * for hostile takeover you pay the current price. */
	CommandCost cost(ExpensesType::Other, hostile_takeover ? CalculateHostileTakeoverValue(c) : c->bankrupt_value);

	if (flags.Test(DoCommandFlag::Execute)) {
		DoAcquireCompany(c, hostile_takeover);
	}
	return cost;
}

/**
 * Decline to buy up another company.
 * When a competing company is gone bankrupt you get the chance to purchase
 * that company, actively decline the offer.
 * @param flags type of operation
 * @param target_company company to decline to buy up
 * @return the cost of this operation or an error
 */
CommandCost CmdDeclineBuyCompany(DoCommandFlags flags, CompanyID target_company)
{
	Company *c = Company::GetIfValid(target_company);
	if (c == nullptr) return CommandCost();

	if (flags.Test(DoCommandFlag::Execute)) {
		if (c->bankrupt_last_asked == _current_company) {
			c->bankrupt_timeout = 0;
		}
	}
	return CommandCost();
}

uint ScaleQuantity(uint amount, int scale_factor, bool allow_trunc)
{
	scale_factor += 200; // ensure factor is positive
	assert(scale_factor >= 0);
	int cf = (scale_factor / 10) - 20;
	int fine = scale_factor % 10;
	return ScaleQuantity(amount, cf, fine, allow_trunc);
}

uint ScaleQuantity(uint amount, int cf, int fine, bool allow_trunc)
{
	if (fine != 0) {
		// 2^0.1 << 16 to 2^0.9 << 16
		const uint32_t adj[9] = {70239, 75281, 80684, 86475, 92681, 99334, 106463, 114104, 122294};
		uint64_t scaled_amount = ((uint64_t) amount) * ((uint64_t) adj[fine - 1]);
		amount = scaled_amount >> 16;
	}

	// apply scale factor
	if (cf < 0) {
		// approx (amount / 2^cf)
		// when allow_trunc is false: adjust with a constant offset of {(2 ^ cf) - 1} (i.e. add cf * 1-bits) before dividing to ensure that it doesn't become zero
		// this skews the curve a little so that isn't entirely exponential, but will still decrease
		// when allow_trunc is true: adjust with a randomised offset
		uint offset = ((1 << -cf) - 1);
		if (allow_trunc) offset &= Random();
		amount = (amount + offset) >> -cf;
	} else if (cf > 0) {
		// approx (amount * 2^cf)
		amount = amount << cf;
	}

	return amount;
}

int PercentageToScaleQuantityFactor(uint percentage)
{
	const uint32_t adj[11] = {65536, 70239, 75281, 80684, 86475, 92681, 99334, 106463, 114104, 122294, 65536 * 2};

	const uint64_t base = (((uint64_t)1) << 32);
	uint64_t scale = CeilDivT<uint64_t>(base, 100) * percentage;
	const uint8_t first_bit = FindLastBit(scale);
	if (first_bit >= 16) {
		scale >>= (first_bit - 16);
	} else {
		scale <<= (16 - first_bit);
	}

	uint32_t best_distance = INT32_MAX;
	int best = 0;
	for (int i = 0; i < 11; i++) {
		uint32_t distance = Delta((uint32_t)scale, adj[i]);
		if (distance < best_distance) {
			best = i;
			best_distance = distance;
		}
	}

	return ((((int)first_bit) - 32) * 10) + best;
}

uint CargoScaler::ScaleAllowTrunc(uint num)
{
	return this->ScaleWithBias(num, Random() & 0xFFFF);
}

void UpdateCargoScalers()
{
	uint town_scale = _settings_game.economy.town_cargo_scale;
	if (_settings_game.economy.town_cargo_scale_mode == CSM_DAYLENGTH) {
		town_scale = Clamp<uint>(town_scale * DayLengthFactor(), 1, 5000);
	}
	_town_cargo_scaler.SetScale((town_scale << 16) / 100);
}
