/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_linked.cpp Linked production: once a peep hour each supplier is asked its share of what its buyers need, first by the supply reaching it,
 * then by its spare capacity, and allowed to make its share by what it holds (DESIGN.md One demand rule, Key pass and Split).
 */

#include "../stdafx.h"
#include "peep_internal.h"
#include "peep_linked.h"
#include "../network/network.h"
#include "../core/checksum_func.hpp"
#include "../economy_func.h"
#include "../industry.h"
#include "../linkgraph/linkgraph.h"
#include "../station_base.h"
#include "../company_base.h"
#include "../3rdparty/cpp-btree/btree_set.h"

#include <algorithm>
#include <functional>
#include <span>
#include <tuple>
#include <vector>

#include "../safeguards.h"

/** Bits of the share of a whole a split hands each part. */
static constexpr uint SPLIT_BITS = 20;

/** Rounds the key pass runs at most, past the deepest chain of plants (DESIGN.md One demand rule, Key pass). */
static constexpr uint KEY_ROUNDS = 8;

/** @p part of @p whole of @p amount, rounded down, so the parts of a whole never sum past it. */
static uint64_t SplitOf(uint64_t amount, uint64_t part, uint64_t whole)
{
	part = std::min(part, whole);
	/* Keep the shifted part inside 64 bits. */
	while (whole >= (1ULL << (64 - SPLIT_BITS - 1))) {
		whole >>= 1;
		part >>= 1;
	}
	if (whole == 0) return 0;
	const uint64_t share = (part << SPLIT_BITS) / whole;
	return (amount >> SPLIT_BITS) * share + (((amount & ((1ULL << SPLIT_BITS) - 1)) * share) >> SPLIT_BITS);
}

/** The network of @p cargo at @p st, if it has one. */
static std::optional<LinkGraphID> NetworkOf(const Station *st, CargoType cargo)
{
	const LinkGraphID id = st->goods[cargo].link_graph;
	if (!LinkGraph::IsValidID(id)) return std::nullopt;
	return id;
}

/** Whether @p ind takes @p cargo dropped at @p st, switched-off takers left out. A closed intake still counts, since the taker needs what it works off. */
static bool TakesAt(const Station *st, const Industry *ind, CargoType cargo)
{
	if (ind->exclusive_supplier != INVALID_OWNER && ind->exclusive_supplier != st->owner) return false;
	return !IsPeepTakerOff(st->index, cargo, ind->index);
}

/** Whether houses by @p st take @p cargo. */
static bool HousesTakeAt(const Station *st, CargoType cargo)
{
	return st->always_accepted.Test(cargo) && st->goods[cargo].status.Test(GoodsEntry::State::Acceptance);
}

/** Stops by network, then station. */
using StopList = std::span<const std::pair<LinkGraphID, StationID>>;

/** The stops on network @p net among @p stops. */
static StopList StopsOn(StopList stops, LinkGraphID net)
{
	return std::ranges::equal_range(stops, net, {}, &std::pair<LinkGraphID, StationID>::first);
}

/**
 * Whether @p supplier can serve @p taker on a network they share. Cargo is never delivered at the stop it was loaded at, so on a network where both
 * use one and the same stop only, it cannot (DESIGN.md Freight reach of a stop).
 */
static bool CanServe(const PeepLinkedSupplier &supplier, const PeepLinkedTaker &taker)
{
	for (LinkGraphID net : supplier.networks) {
		const StopList feeds = StopsOn(supplier.stops, net);
		const StopList takes = StopsOn(taker.stops, net);
		if (takes.empty()) continue;
		if (feeds.size() != 1 || takes.size() != 1 || feeds.front().second != takes.front().second) return true;
	}
	return false;
}

/** Whether @p industry makes its products by its own set's callback, which a linked rate cannot hold back. */
static bool OwnProduction(const Industry *industry)
{
	const IndustrySpec *spec = GetIndustrySpec(industry->type);
	return spec->callback_mask.Any({IndustryCallbackMask::ProductionCargoArrival, IndustryCallbackMask::Production256Ticks});
}

/** Who @p industry is as a buyer, for its suppliers' input lines. */
static PeepBuyerKind BuyerKindOf(const Industry *industry)
{
	if (IsPeepStoreType(industry->type)) return PeepBuyerKind::Stores;
	if (IsPeepPlatformType(industry->type)) return PeepBuyerKind::Platforms;
	return PeepBuyerKind::Factories;
}

/** Each taker, by identity, with the stops where it takes its cargo. */
using TakerStops = btree::btree_map<PeepTakerKey, std::vector<std::pair<LinkGraphID, StationID>>>;

/**
 * Each industry input, fuel tank and power credit that takes a cargo at a stop in a network, with every such stop (DESIGN.md Where a need goes,
 * Survey listing), and the networks where houses take it.
 */
static TakerStops ListTakers(PeepLinkedNetworks &survey)
{
	TakerStops takers;
	const CargoType fuel = PeepFuelTankCargo();
	const CargoType coal = GetCargoTypeByLabel(CT_COAL);
	for (const Station *st : Station::Iterate()) {
		/* A full taker's closed intake can drop the stop's acceptance, but it still needs what it works off. Only a catchment scan tells, once a cargo. */
		CargoTypes scanned{};
		CargoTypes withheld{};
		auto stop_accepts = [&](CargoType cargo) {
			if (st->goods[cargo].status.Test(GoodsEntry::State::Acceptance)) return true;
			if (!scanned.Test(cargo)) {
				scanned.Set(cargo);
				if (PeepIntakesWithhold(st, cargo)) withheld.Set(cargo);
			}
			return withheld.Test(cargo);
		};
		for (const IndustryListEntry &near : st->industries_near) {
			const Industry *ind = near.industry;
			const auto accepted = ind->Accepted();
			for (size_t input = 0; input < accepted.size(); input++) {
				const CargoType cargo = accepted[input].cargo;
				if (!IsValidCargoType(cargo)) continue;
				const std::optional<LinkGraphID> net = NetworkOf(st, cargo);
				if (!net.has_value() || !TakesAt(st, ind, cargo) || !stop_accepts(cargo)) continue;
				takers[{PeepTakerType::Input, ind->index, input, INVALID_TILE, CompanyID::Invalid()}].emplace_back(*net, st->index);
			}
		}
		if (Company::IsValidID(st->owner)) {
			const std::optional<LinkGraphID> fuel_net = IsValidCargoType(fuel) ? NetworkOf(st, fuel) : std::nullopt;
			if (fuel_net.has_value()) {
				for (TileIndex tank : PeepStationTankTiles(st)) takers[{PeepTakerType::Tank, IndustryID::Invalid(), 0, tank, CompanyID::Invalid()}].emplace_back(*fuel_net, st->index);
			}
			const std::optional<LinkGraphID> coal_net = IsValidCargoType(coal) ? NetworkOf(st, coal) : std::nullopt;
			if (coal_net.has_value()) {
				for (const auto &[station, input] : PeepStationCreditTakers(st, coal)) {
					takers[{PeepTakerType::Credit, station, input, INVALID_TILE, st->owner}].emplace_back(*coal_net, st->index);
				}
			}
		}
		for (CargoType cargo : st->always_accepted.IterateSetBits()) {
			const std::optional<LinkGraphID> net = NetworkOf(st, cargo);
			if (net.has_value() && HousesTakeAt(st, cargo)) survey.houses.insert(*net);
		}
	}
	return takers;
}

/** The need a peep day of the taker @p key names, in 65536ths of a unit. */
static uint64_t TakerNeed(const PeepTakerKey &key)
{
	const auto &[type, industry, input, tank, company] = key;
	switch (type) {
		case PeepTakerType::Tank: return PeepFuelTankNeedParts(tank);
		case PeepTakerType::Credit: return PeepPowerCreditNeedParts(industry, company, Industry::Get(industry)->Accepted()[input].cargo);
		case PeepTakerType::Input: break;
	}
	/* Need counts #PEEP_PACE_ONE parts, rates 65536ths. */
	return (PeepIndustryNeed(Industry::Get(industry), input) << OUTPUT_PART_BITS) / PEEP_PACE_ONE;
}

PeepLinkedNetworks PeepLinkedSurvey()
{
	PeepLinkedNetworks survey;
	for (auto &[key, stops] : ListTakers(survey)) {
		std::ranges::sort(stops);
		const auto [first_dup, end_dup] = std::ranges::unique(stops);
		stops.erase(first_dup, end_dup);
		const auto &[type, industry, input, tank, company] = key;
		const PeepBuyerKind kind = type == PeepTakerType::Tank ? PeepBuyerKind::FuelTanks : BuyerKindOf(Industry::Get(industry));
		survey.takers.push_back({type, industry, input, tank, company, kind, TakerNeed(key), std::move(stops)});
	}

	for (auto &[id, crew] : _peep_world.crews) {
		const Industry *industry = Industry::Get(id);
		if (OwnProduction(industry)) continue;
		const auto produced = industry->Produced();
		for (size_t slot = 0; slot < produced.size() && slot < crew.linked.size(); slot++) {
			const CargoType cargo = produced[slot].cargo;
			if (!IsValidCargoType(cargo)) continue;
			const PeepProductFigures figures = PeepProductKeyFigures(industry, crew, slot);
			PeepLinkedSupplier supplier{id, slot, PeepCanMakeDay(industry, crew, slot)};
			supplier.from_stock = figures.from_stock;
			supplier.byproduct = figures.byproduct;
			supplier.limited = figures.capacity.has_value();
			supplier.capacity = figures.capacity.value_or(0);
			supplier.key = supplier.limited ? std::min(figures.key, supplier.capacity) : figures.key;
			if (supplier.from_stock) {
				const IndustrySpec *spec = GetIndustrySpec(industry->type);
				supplier.main_input = PeepMainInput(industry);
				for (size_t input = 0; input < industry->Accepted().size(); input++) {
					supplier.ratios.push_back(spec->input_cargo_multiplier[input][slot]);
					/* A plant with no size limit takes a unit's weight, so its suppliers still reach it. */
					supplier.input_capacity.push_back(PeepInputCapacity(industry, input).value_or(1ULL << OUTPUT_PART_BITS));
				}
			}
			for (const Station *st : industry->stations_near) {
				if (!StationTakesGoods(st, cargo, industry->exclusive_consumer, Source::Make<SourceType::Industry>(id))) continue;
				supplier.any_stop = true;
				const std::optional<LinkGraphID> net = NetworkOf(st, cargo);
				if (net.has_value()) supplier.stops.emplace_back(*net, st->index);
			}
			std::ranges::sort(supplier.stops);
			for (const auto &[net, stop] : supplier.stops) {
				if (supplier.networks.empty() || supplier.networks.back() != net) supplier.networks.push_back(net);
			}
			survey.suppliers.push_back(std::move(supplier));
		}
	}
	return survey;
}

/** A plant input, by industry and input slot. */
using PlantInput = std::pair<IndustryID, size_t>;

/**
 * The key of plant product @p supplier from the supply in reaching its inputs, @p supply: each input's supply turned by its ratio, none while its
 * main input gets none, at most its capacity.
 */
static uint64_t PlantKey(const PeepLinkedSupplier &supplier, const btree::btree_map<PlantInput, uint64_t> &supply)
{
	const auto supply_of = [&](size_t input) -> uint64_t {
		const auto it = supply.find({supplier.industry, input});
		return it == supply.end() ? 0 : it->second;
	};
	if (supplier.main_input.has_value() && supply_of(*supplier.main_input) == 0) return 0;
	uint64_t key = 0;
	for (size_t input = 0; input < supplier.ratios.size(); input++) {
		const uint64_t ratio = supplier.ratios[input];
		const uint64_t amount = supply_of(input);
		/* The multiplier counts 256ths. */
		key += amount / 256 * ratio + amount % 256 * ratio / 256;
	}
	return supplier.limited ? std::min(key, supplier.capacity) : key;
}

/** Set each taker's suppliers, those that can serve it on a network they share (DESIGN.md Where a need goes, Supplier set). */
static void LinkTakers(PeepLinkedNetworks &survey)
{
	btree::btree_map<LinkGraphID, std::vector<size_t>> on_network;
	for (size_t i = 0; i < survey.suppliers.size(); i++) {
		for (LinkGraphID net : survey.suppliers[i].networks) on_network[net].push_back(i);
	}
	for (PeepLinkedTaker &taker : survey.takers) {
		taker.suppliers.clear();
		for (size_t s = 0; s < taker.stops.size(); s++) {
			const LinkGraphID net = taker.stops[s].first;
			if (s > 0 && taker.stops[s - 1].first == net) continue;
			const auto members = on_network.find(net);
			if (members == on_network.end()) continue;
			for (size_t i : members->second) {
				if (CanServe(survey.suppliers[i], taker)) taker.suppliers.push_back(i);
			}
		}
		std::ranges::sort(taker.suppliers);
		const auto [first_dup, end_dup] = std::ranges::unique(taker.suppliers);
		taker.suppliers.erase(first_dup, end_dup);
	}
}

/**
 * Set each plant's key from its suppliers' (DESIGN.md Where a need goes, Key pass). Takers that are no plant input take their need first from their
 * suppliers, by the suppliers' keys, and the rest of each key splits over the plant inputs it serves by their capacity. Each round reads the last
 * round's keys, so the result does not hang on the order, until no key changes or #KEY_ROUNDS.
 */
static void RunKeyPass(PeepLinkedNetworks &survey)
{
	std::vector<PeepLinkedSupplier> &suppliers = survey.suppliers;
	survey.rounds = 0;
	/* Each plant's input capacities, from the first of its products. */
	btree::btree_map<IndustryID, const std::vector<uint64_t> *> plants;
	for (const PeepLinkedSupplier &supplier : suppliers) {
		if (supplier.from_stock) plants.insert({supplier.industry, &supplier.input_capacity});
	}
	if (plants.empty()) return;

	btree::btree_map<PlantInput, uint64_t> capacities;
	std::vector<std::vector<PlantInput>> feeds(suppliers.size());
	std::vector<const PeepLinkedTaker *> firsts;
	for (const PeepLinkedTaker &taker : survey.takers) {
		const auto plant = taker.type == PeepTakerType::Input ? plants.find(taker.industry) : plants.end();
		if (plant == plants.end() || taker.input >= plant->second->size()) {
			if (taker.need > 0 && !taker.suppliers.empty()) firsts.push_back(&taker);
			continue;
		}
		capacities[{taker.industry, taker.input}] = (*plant->second)[taker.input];
		for (size_t i : taker.suppliers) feeds[i].emplace_back(taker.industry, taker.input);
	}

	std::vector<uint64_t> keys(suppliers.size());
	std::vector<uint64_t> first(suppliers.size());
	for (uint round = 1; round <= KEY_ROUNDS; round++) {
		std::ranges::fill(first, 0);
		for (const PeepLinkedTaker *taker : firsts) {
			uint64_t whole = 0;
			for (size_t i : taker->suppliers) whole += suppliers[i].key;
			for (size_t i : taker->suppliers) first[i] += SplitOf(taker->need, suppliers[i].key, whole);
		}
		btree::btree_map<PlantInput, uint64_t> supply;
		for (size_t i = 0; i < suppliers.size(); i++) {
			const uint64_t rest = suppliers[i].key > first[i] ? suppliers[i].key - first[i] : 0;
			if (rest == 0) continue;
			uint64_t total = 0;
			for (const PlantInput &input : feeds[i]) total += capacities[input];
			for (const PlantInput &input : feeds[i]) supply[input] += SplitOf(rest, capacities[input], total);
		}
		bool changed = false;
		for (size_t i = 0; i < suppliers.size(); i++) {
			keys[i] = suppliers[i].from_stock ? PlantKey(suppliers[i], supply) : suppliers[i].key;
			changed |= keys[i] != suppliers[i].key;
		}
		for (size_t i = 0; i < suppliers.size(); i++) suppliers[i].key = keys[i];
		survey.rounds = round;
		survey.settled = !changed;
		if (!changed) break;
	}
	for (PeepLinkedSupplier &supplier : suppliers) {
		if (!supplier.limited) supplier.capacity = supplier.key;
	}
}

/** Takers the same suppliers can serve, which share their need as one (DESIGN.md One demand rule, Split). */
struct TakerGroup {
	std::vector<size_t> suppliers; ///< Indices into the survey's suppliers, in its order.
	uint64_t need = 0;
};

/**
 * Split what each group in @p groups still needs, @p needs, over its suppliers by @p weight, each supplier's shares scaled down to its @p cap. What a
 * supplier is handed comes off its groups' needs. Returns what each supplier is handed.
 */
static std::vector<uint64_t> SplitGroups(std::span<const TakerGroup> groups, std::vector<uint64_t> &needs, std::span<const uint64_t> weight, std::span<const uint64_t> cap)
{
	std::vector<std::vector<uint64_t>> shares(groups.size());
	std::vector<uint64_t> handed(weight.size());
	for (size_t g = 0; g < groups.size(); g++) {
		uint64_t whole = 0;
		for (size_t i : groups[g].suppliers) whole += weight[i];
		shares[g].assign(groups[g].suppliers.size(), 0);
		if (whole == 0) continue;
		for (size_t k = 0; k < groups[g].suppliers.size(); k++) {
			const size_t i = groups[g].suppliers[k];
			shares[g][k] = SplitOf(needs[g], weight[i], whole);
			handed[i] += shares[g][k];
		}
	}
	std::vector<uint64_t> given(weight.size());
	for (size_t g = 0; g < groups.size(); g++) {
		for (size_t k = 0; k < groups[g].suppliers.size(); k++) {
			const size_t i = groups[g].suppliers[k];
			uint64_t share = shares[g][k];
			if (handed[i] > cap[i]) share = SplitOf(share, cap[i], handed[i]);
			given[i] += share;
			needs[g] -= share;
		}
	}
	return given;
}

/** The id of @p taker among a supplier's buyers. A credit's coal goes to its power station, so the station and its credits count as one buyer. */
static uint64_t BuyerId(const PeepLinkedTaker &taker)
{
	if (taker.type == PeepTakerType::Tank) return (1ULL << 40) | taker.tank.base();
	return (static_cast<uint64_t>(taker.industry.base()) << 8) | taker.input;
}

std::vector<PeepLinkRate> SplitPeepLinkedNeed(PeepLinkedNetworks &survey)
{
	LinkTakers(survey);
	RunKeyPass(survey);
	const std::vector<PeepLinkedSupplier> &suppliers = survey.suppliers;
	const size_t count = suppliers.size();

	/* A supplier on a network where houses take the cargo is asked all it can make, so it joins no group. */
	std::vector<bool> houses(count);
	for (size_t i = 0; i < count; i++) {
		houses[i] = std::ranges::any_of(suppliers[i].networks, [&](LinkGraphID net) { return survey.houses.contains(net); });
	}

	btree::btree_map<std::vector<size_t>, uint64_t> by_set;
	std::vector<std::vector<uint64_t>> buyers(count);
	std::vector<std::vector<PeepBuyerKind>> kinds(count);
	std::vector<bool> needed(count);
	for (const PeepLinkedTaker &taker : survey.takers) {
		std::vector<size_t> set;
		for (size_t i : taker.suppliers) {
			buyers[i].push_back(BuyerId(taker));
			kinds[i].push_back(taker.kind);
			if (taker.need > 0) needed[i] = true;
			if (!houses[i]) set.push_back(i);
		}
		if (!set.empty()) by_set[set] += taker.need;
	}
	std::vector<TakerGroup> groups;
	for (const auto &[set, need] : by_set) groups.push_back({set, need});

	std::vector<uint64_t> keys(count);
	std::vector<uint64_t> headroom(count);
	std::vector<uint64_t> can_make(count);
	for (size_t i = 0; i < count; i++) {
		keys[i] = suppliers[i].key;
		headroom[i] = suppliers[i].capacity > keys[i] ? suppliers[i].capacity - keys[i] : 0;
		can_make[i] = suppliers[i].can_make;
	}
	std::vector<uint64_t> needs(groups.size());
	for (size_t g = 0; g < groups.size(); g++) needs[g] = groups[g].need;
	const std::vector<uint64_t> tier1 = SplitGroups(groups, needs, keys, keys);
	const std::vector<uint64_t> tier2 = SplitGroups(groups, needs, headroom, headroom);
	for (size_t g = 0; g < groups.size(); g++) needs[g] = groups[g].need;
	const std::vector<uint64_t> rates = SplitGroups(groups, needs, can_make, can_make);

	std::vector<PeepLinkRate> links(count);
	for (size_t i = 0; i < count; i++) {
		const PeepLinkedSupplier &supplier = suppliers[i];
		PeepLinkRate &link = links[i];
		std::ranges::sort(buyers[i]);
		link.buyers = ClampTo<uint16_t>(std::ranges::distance(buyers[i].begin(), std::ranges::unique(buyers[i]).begin()));
		if (houses[i]) {
			link.buyer_kind = PeepBuyerKind::Towns;
		} else if (!kinds[i].empty()) {
			const bool one_kind = std::ranges::all_of(kinds[i], [&](PeepBuyerKind kind) { return kind == kinds[i].front(); });
			link.buyer_kind = one_kind ? kinds[i].front() : PeepBuyerKind::Mixed;
		}
		if (!supplier.any_stop) {
			link.state = PeepLinkState::NoStop;
			continue;
		}
		if (houses[i]) {
			link.state = PeepLinkState::Linked;
			link.asked = supplier.capacity;
			link.rate = supplier.can_make;
			continue;
		}
		/* A crew that can make nothing is idle for want of input, not held back. */
		if (!needed[i]) {
			link.state = buyers[i].empty() ? PeepLinkState::NoBuyer : PeepLinkState::NoNeed;
			link.held_back = !supplier.byproduct && supplier.can_make > 0;
			continue;
		}
		link.state = PeepLinkState::Linked;
		link.asked = std::min(tier1[i] + tier2[i], supplier.capacity);
		link.rate = std::min(rates[i], supplier.can_make);
		link.held_back = !supplier.byproduct && link.rate < supplier.can_make;
	}
	return links;
}

/**
 * Whether the buyers of slot @p slot of @p industry held it back at the last rate pass: none takes it, or they take less than its crew can make.
 * Production changes and closure for idleness skip it (DESIGN.md Linked production).
 */
bool IsPeepProductHeldBack(const Industry *industry, size_t slot)
{
	auto crew = _peep_world.crews.find(industry->index);
	if (crew == _peep_world.crews.end() || slot >= crew->second.linked.size()) return false;
	return crew->second.linked[slot].held_back;
}

/** Whether the buyers of any product of @p industry hold it back. */
bool IsPeepIndustryHeldBack(const Industry *industry)
{
	const auto produced = industry->Produced();
	for (size_t slot = 0; slot < produced.size(); slot++) {
		if (IsValidCargoType(produced[slot].cargo) && IsPeepProductHeldBack(industry, slot)) return true;
	}
	return false;
}

std::vector<std::string> PeepLinkedBreaks(uint &rounds)
{
	std::vector<std::string> breaks;
	PeepLinkedNetworks survey = PeepLinkedSurvey();
	const std::vector<PeepLinkRate> links = SplitPeepLinkedNeed(survey);
	rounds = survey.rounds;
	if (!survey.settled) breaks.push_back(fmt::format("the key pass still moved keys after {} rounds", survey.rounds));
	for (size_t i = 0; i < links.size(); i++) {
		const PeepLinkedSupplier &supplier = survey.suppliers[i];
		if (links[i].asked > supplier.capacity) breaks.push_back(fmt::format("industry {} slot {} asked {} past its capacity {}", supplier.industry, supplier.slot, links[i].asked, supplier.capacity));
		if (links[i].rate > supplier.can_make) breaks.push_back(fmt::format("industry {} slot {} rate {} past its can-make {}", supplier.industry, supplier.slot, links[i].rate, supplier.can_make));
	}
	return breaks;
}

PeepCoalPools PeepCoalPoolsOf(const PeepLinkedNetworks &survey, const std::function<bool(IndustryID, size_t)> &is_power_input)
{
	PeepCoalPools coal;
	btree::btree_map<size_t, uint32_t> pool_of;
	for (const PeepLinkedTaker &taker : survey.takers) {
		if (taker.type != PeepTakerType::Input || !is_power_input(taker.industry, taker.input)) continue;
		std::vector<uint32_t> &own = coal.stations[taker.industry];
		for (size_t i : taker.suppliers) {
			const auto [pool, added] = pool_of.try_emplace(i, static_cast<uint32_t>(coal.parts.size()));
			if (added) coal.parts.push_back(survey.suppliers[i].key);
			own.push_back(pool->second);
		}
	}
	if (coal.parts.empty()) return coal;
	/* The key pass hands every taker but a plant input its need first, by its suppliers' keys, so what a credit takes is no power station's. */
	btree::btree_map<IndustryID, size_t> plant_inputs;
	for (const PeepLinkedSupplier &supplier : survey.suppliers) {
		if (supplier.from_stock) plant_inputs.insert({supplier.industry, supplier.input_capacity.size()});
	}
	for (const PeepLinkedTaker &taker : survey.takers) {
		if (taker.need == 0) continue;
		if (taker.type == PeepTakerType::Input) {
			if (is_power_input(taker.industry, taker.input)) continue;
			const auto plant = plant_inputs.find(taker.industry);
			if (plant != plant_inputs.end() && taker.input < plant->second) continue;
		}
		uint64_t whole = 0;
		for (size_t i : taker.suppliers) whole += survey.suppliers[i].key;
		for (size_t i : taker.suppliers) {
			const auto pool = pool_of.find(i);
			if (pool == pool_of.end()) continue;
			uint64_t &parts = coal.parts[pool->second];
			parts -= std::min(parts, SplitOf(taker.need, survey.suppliers[i].key, whole));
		}
	}
	return coal;
}

/** Keep the coal pools of a survey after its key pass for the power pass of this tick (DESIGN.md Where a need goes, Coal pools). */
static void SetCoalPools(const PeepLinkedNetworks &survey)
{
	_peep_world.coal_pools = PeepCoalPoolsOf(survey, [](IndustryID industry, size_t input) { return PeepPowerInput(Industry::Get(industry)) == input; });
	_peep_world.coal_pools_tick = _scaled_tick_counter;
}

const PeepCoalPools &PeepCurrentCoalPools()
{
	/* A peep midnight runs the hourly pass in the same tick before the power pass, so only a console run surveys again. */
	if (_peep_world.coal_pools_tick != _scaled_tick_counter) {
		PeepLinkedNetworks survey = PeepLinkedSurvey();
		SplitPeepLinkedNeed(survey);
		SetCoalPools(survey);
	}
	return _peep_world.coal_pools;
}

uint64_t UpdatePeepLinkedRates()
{
	PeepLinkedNetworks survey = PeepLinkedSurvey();
	const std::vector<PeepLinkRate> links = SplitPeepLinkedNeed(survey);
	SetCoalPools(survey);
	uint64_t digest = survey.suppliers.size();
	for (size_t i = 0; i < links.size(); i++) {
		const PeepLinkedSupplier &supplier = survey.suppliers[i];
		const PeepLinkRate &link = links[i];
		_peep_world.crews.find(supplier.industry)->second.linked[supplier.slot] = link;
		digest = MixDigest(digest, link.rate ^ (static_cast<uint64_t>(link.state) << 60) ^ (static_cast<uint64_t>(link.held_back) << 59));
		digest = MixDigest(digest, link.asked ^ (static_cast<uint64_t>(link.buyers) << 48) ^ (static_cast<uint64_t>(link.buyer_kind) << 40));
	}
	/* The asked sets each input's room, so a plant a buyer just reached opens its intake within the hour, not at the next peep midnight. */
	for (const auto &[id, crew] : _peep_world.crews) {
		if (!crew.stocks.empty()) MovePeepIntakes(Industry::Get(id));
	}
	UpdateStateChecksum(digest);
	return survey.suppliers.size();
}
