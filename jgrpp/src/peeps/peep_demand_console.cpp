/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_demand_console.cpp `peeps_demand test`, one check per row of the demand rule blueprint (DESIGN.md One demand rule). The S rows split
 * made-up surveys, so they never read the map. The C rows found industries, set what they hold and are asked, and read their stock plans.
 */

#include "../stdafx.h"
#include "peep.h"
#include "peep_cases.h"
#include "peep_console.h"
#include "peep_internal.h"
#include "peep_linked.h"
#include "peep_power_pass.h"
#include "peep_world.h"
#include "../cargotype.h"
#include "../console_func.h"
#include "../core/backup_type.hpp"
#include "../core/format.hpp"
#include "../engine_base.h"
#include "../industry.h"
#include "../industrytype.h"
#include "../settings_type.h"
#include "../station_base.h"
#include "../station_func.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "../safeguards.h"

namespace {

/** One unit a peep day, as the survey counts. */
constexpr uint64_t ONE = 1ULL << OUTPUT_PART_BITS;

/** @p amount in units a peep day, for a note. */
double Units(uint64_t amount)
{
	return static_cast<double>(amount) / ONE;
}

/** Whether @p amount is @p expected, give or take a thousandth of a unit for the split's rounding. */
bool Near(uint64_t amount, uint64_t expected)
{
	const uint64_t off = amount > expected ? amount - expected : expected - amount;
	return off <= ONE / 1000;
}

/** A made-up survey: suppliers and takers on numbered networks and stops, under made-up industry ids. */
struct Scene {
	PeepLinkedNetworks survey;
	uint16_t next_id = 1000;

	/** A supplier holding key @p key and capacity @p capacity that can make @p can_make, feeding the stops @p at as (network, stop). */
	size_t Supplier(uint64_t key, uint64_t capacity, uint64_t can_make, std::initializer_list<std::pair<uint16_t, uint16_t>> at)
	{
		PeepLinkedSupplier supplier{IndustryID(this->next_id++), 0, can_make};
		supplier.capacity = capacity;
		supplier.key = key;
		supplier.any_stop = true;
		for (const auto &[net, stop] : at) {
			supplier.networks.push_back(LinkGraphID(net));
			supplier.stops.emplace_back(LinkGraphID(net), StationID(stop));
		}
		std::ranges::sort(supplier.networks);
		const auto [first, last] = std::ranges::unique(supplier.networks);
		supplier.networks.erase(first, last);
		std::ranges::sort(supplier.stops);
		this->survey.suppliers.push_back(std::move(supplier));
		return this->survey.suppliers.size() - 1;
	}

	/** A plant whose key the key pass sets, from inputs of @p ratios and @p input_capacity, the first its main input when @p main. */
	size_t Plant(uint64_t capacity, std::vector<uint16_t> ratios, std::vector<uint64_t> input_capacity, bool main, std::initializer_list<std::pair<uint16_t, uint16_t>> at)
	{
		const size_t index = this->Supplier(0, capacity, 0, at);
		PeepLinkedSupplier &plant = this->survey.suppliers[index];
		plant.from_stock = true;
		plant.ratios = std::move(ratios);
		plant.input_capacity = std::move(input_capacity);
		if (main) plant.main_input = 0;
		return index;
	}

	IndustryID IdOf(size_t supplier) const
	{
		return this->survey.suppliers[supplier].industry;
	}

	/** A taker needing @p need at the stops @p at as (network, stop): input @p input of @p industry, or a new buyer when that is invalid. */
	void TakerAt(std::initializer_list<std::pair<uint16_t, uint16_t>> at, uint64_t need, IndustryID industry = IndustryID::Invalid(), size_t input = 0, PeepBuyerKind kind = PeepBuyerKind::Factories)
	{
		if (industry == IndustryID::Invalid()) industry = IndustryID(this->next_id++);
		PeepLinkedTaker taker{PeepTakerType::Input, industry, input, INVALID_TILE, CompanyID::Invalid(), kind, need};
		for (const auto &[net, stop] : at) taker.stops.emplace_back(LinkGraphID(net), StationID(stop));
		std::ranges::sort(taker.stops);
		this->survey.takers.push_back(std::move(taker));
	}

	/** A taker needing @p need on network @p net at @p stop, as #TakerAt. */
	void Taker(uint16_t net, uint16_t stop, uint64_t need, IndustryID industry = IndustryID::Invalid(), size_t input = 0, PeepBuyerKind kind = PeepBuyerKind::Factories)
	{
		this->TakerAt({{net, stop}}, need, industry, input, kind);
	}

	/** A depot tank needing @p need on network @p net at @p stop. */
	void Tank(uint16_t net, uint16_t stop, uint64_t need)
	{
		PeepLinkedTaker taker{PeepTakerType::Tank, IndustryID::Invalid(), 0, TileIndex(this->next_id++), CompanyID::Invalid(), PeepBuyerKind::FuelTanks, need};
		taker.stops.emplace_back(LinkGraphID(net), StationID(stop));
		this->survey.takers.push_back(std::move(taker));
	}

	std::vector<PeepLinkRate> Split()
	{
		return SplitPeepLinkedNeed(this->survey);
	}
};

/** Expects what the suppliers in @p links are asked to sum to @p need held to their capacities, as in a network whose suppliers all serve all its takers. */
void ExpectAskedSum(Checks &checks, const Scene &scene, const std::vector<PeepLinkRate> &links, uint64_t need)
{
	uint64_t asked = 0;
	uint64_t capacity = 0;
	for (size_t i = 0; i < links.size(); i++) {
		asked += links[i].asked;
		capacity += scene.survey.suppliers[i].capacity;
	}
	const uint64_t expected = std::min(need, capacity);
	checks.Expect(Near(asked, expected), fmt::format("asked sum {} of {}", Units(asked), Units(expected)));
}

CaseResult CaseS1()
{
	Scene scene;
	scene.Supplier(20 * ONE, 30 * ONE, 20 * ONE, {{0, 1}});
	scene.Taker(0, 2, 10 * ONE);
	const std::vector<PeepLinkRate> links = scene.Split();
	Checks checks;
	checks.Expect(links[0].state == PeepLinkState::Linked && Near(links[0].asked, 10 * ONE), fmt::format("asked {} of 10", Units(links[0].asked)));
	ExpectAskedSum(checks, scene, links, 10 * ONE);
	return checks.Result();
}

CaseResult CaseS2()
{
	Scene scene;
	scene.Supplier(20 * ONE, 30 * ONE, 0, {{0, 1}});
	scene.Taker(0, 2, 10 * ONE);
	const std::vector<PeepLinkRate> links = scene.Split();
	Checks checks;
	checks.Expect(Near(links[0].asked, 10 * ONE), fmt::format("empty plant asked {} of 10", Units(links[0].asked)));
	checks.Expect(links[0].rate == 0, fmt::format("empty plant rate {}", Units(links[0].rate)));
	return checks.Result();
}

CaseResult CaseS3()
{
	Scene scene;
	scene.Supplier(0, 30 * ONE, 0, {{0, 1}});
	scene.Taker(0, 2, 10 * ONE);
	const std::vector<PeepLinkRate> links = scene.Split();
	Checks checks;
	checks.Expect(Near(links[0].asked, 10 * ONE), fmt::format("unfed plant asked {} of 10 from its headroom", Units(links[0].asked)));
	return checks.Result();
}

CaseResult CaseS4()
{
	Scene scene;
	scene.Supplier(30 * ONE, 40 * ONE, 30 * ONE, {{0, 1}});
	scene.Supplier(10 * ONE, 40 * ONE, 10 * ONE, {{0, 2}});
	scene.Taker(0, 3, 20 * ONE);
	const std::vector<PeepLinkRate> links = scene.Split();
	Checks checks;
	checks.Expect(Near(links[0].asked, 15 * ONE) && Near(links[1].asked, 5 * ONE), fmt::format("asked {} and {}, not 15 and 5 by key", Units(links[0].asked), Units(links[1].asked)));
	ExpectAskedSum(checks, scene, links, 20 * ONE);
	return checks.Result();
}

CaseResult CaseS5()
{
	Scene scene;
	scene.Supplier(10 * ONE, 100 * ONE, 10 * ONE, {{0, 1}});
	scene.Supplier(15 * ONE, 20 * ONE, 15 * ONE, {{0, 2}});
	scene.Taker(0, 3, 50 * ONE);
	const std::vector<PeepLinkRate> links = scene.Split();
	Checks checks;
	/* Each its key, then the other 25 by headroom, 90 to 5. */
	const uint64_t giant = 10 * ONE + 25 * ONE * 90 / 95;
	const uint64_t small = 15 * ONE + 25 * ONE * 5 / 95;
	checks.Expect(Near(links[0].asked, giant) && Near(links[1].asked, small),
			fmt::format("giant asked {} of {}, small {} of {}", Units(links[0].asked), Units(giant), Units(links[1].asked), Units(small)));
	ExpectAskedSum(checks, scene, links, 50 * ONE);
	return checks.Result();
}

CaseResult CaseS6()
{
	Scene scene;
	scene.Supplier(20 * ONE, 30 * ONE, 20 * ONE, {{0, 1}});
	scene.Taker(0, 2, 0);
	const std::vector<PeepLinkRate> links = scene.Split();
	Checks checks;
	checks.Expect(links[0].asked == 0 && links[0].state == PeepLinkState::NoNeed, fmt::format("asked {} in state {}", Units(links[0].asked), to_underlying(links[0].state)));
	checks.Expect(links[0].held_back, "a crew that could make some not held back");
	return checks.Result();
}

CaseResult CaseS7()
{
	Scene scene;
	scene.Supplier(20 * ONE, 30 * ONE, 20 * ONE, {{0, 1}});
	scene.Taker(0, 2, 5 * ONE);
	scene.survey.houses.insert(LinkGraphID(0));
	const std::vector<PeepLinkRate> links = scene.Split();
	Checks checks;
	checks.Expect(links[0].asked == 30 * ONE && links[0].rate == 20 * ONE, fmt::format("asked {} rate {}, not 30 and 20", Units(links[0].asked), Units(links[0].rate)));
	checks.Expect(links[0].buyer_kind == PeepBuyerKind::Towns, "buyers not towns");
	return checks.Result();
}

CaseResult CaseS8()
{
	Scene scene;
	scene.Supplier(10 * ONE, 10 * ONE, 5 * ONE, {{0, 1}});
	scene.Taker(0, 2, 40 * ONE);
	const std::vector<PeepLinkRate> links = scene.Split();
	Checks checks;
	checks.Expect(links[0].asked == 10 * ONE && links[0].rate == 5 * ONE, fmt::format("half-crew mine asked {} rate {}, not 10 and 5", Units(links[0].asked), Units(links[0].rate)));
	checks.Expect(!links[0].held_back, "a mine making all it can held back");
	ExpectAskedSum(checks, scene, links, 40 * ONE);
	return checks.Result();
}

CaseResult CaseS9()
{
	Scene scene;
	scene.Supplier(10 * ONE, 10 * ONE, 10 * ONE, {{0, 1}});
	const size_t mill = scene.Plant(20 * ONE, {256}, {20 * ONE}, false, {{1, 3}});
	scene.Taker(0, 2, 8 * ONE, scene.IdOf(mill));
	const size_t factory = scene.Plant(20 * ONE, {256}, {20 * ONE}, false, {{2, 5}});
	scene.Taker(1, 4, 8 * ONE, scene.IdOf(factory));
	scene.Taker(2, 6, 8 * ONE, IndustryID::Invalid(), 0, PeepBuyerKind::Stores);
	const std::vector<PeepLinkRate> links = scene.Split();
	Checks checks;
	const PeepLinkedNetworks &survey = scene.survey;
	checks.Expect(Near(survey.suppliers[mill].key, 10 * ONE) && Near(survey.suppliers[factory].key, 10 * ONE),
			fmt::format("keys mill {} factory {}, not 10 and 10", Units(survey.suppliers[mill].key), Units(survey.suppliers[factory].key)));
	checks.Expect(survey.settled && survey.rounds == 3, fmt::format("{} rounds, settled {}, not 3 for a chain of two plants", survey.rounds, survey.settled));
	checks.Expect(Near(links[factory].asked, 8 * ONE) && links[factory].buyer_kind == PeepBuyerKind::Stores, fmt::format("factory asked {} of 8", Units(links[factory].asked)));
	return checks.Result();
}

CaseResult CaseS10()
{
	Scene scene;
	scene.Supplier(20 * ONE, 30 * ONE, 20 * ONE, {{0, 1}});
	scene.Taker(0, 1, 10 * ONE);
	const std::vector<PeepLinkRate> links = scene.Split();
	Checks checks;
	checks.Expect(links[0].asked == 0 && links[0].state == PeepLinkState::NoBuyer, fmt::format("supplier on its taker's only stop asked {} in state {}", Units(links[0].asked), to_underlying(links[0].state)));
	return checks.Result();
}

CaseResult CaseS11()
{
	Scene scene;
	scene.Supplier(20 * ONE, 30 * ONE, 20 * ONE, {{0, 1}});
	scene.Tank(0, 2, 3 * ONE);
	scene.Tank(0, 3, 4 * ONE);
	const std::vector<PeepLinkRate> links = scene.Split();
	Checks checks;
	checks.Expect(Near(links[0].asked, 7 * ONE), fmt::format("refinery asked {} of the tanks' 7", Units(links[0].asked)));
	checks.Expect(links[0].buyers == 2 && links[0].buyer_kind == PeepBuyerKind::FuelTanks, fmt::format("{} buyers of kind {}, not 2 fuel tanks", links[0].buyers, to_underlying(links[0].buyer_kind)));
	checks.Note("split only, the tank listing needs a depot between stops");
	return checks.Result();
}

CaseResult CaseS13()
{
	Scene scene;
	const size_t shared = scene.Supplier(10 * ONE, 20 * ONE, 10 * ONE, {{0, 1}, {1, 1}});
	const size_t first = scene.Supplier(10 * ONE, 20 * ONE, 10 * ONE, {{0, 2}});
	const size_t second = scene.Supplier(10 * ONE, 20 * ONE, 10 * ONE, {{1, 3}});
	scene.Taker(0, 4, 10 * ONE);
	scene.Taker(1, 5, 10 * ONE);
	const std::vector<PeepLinkRate> links = scene.Split();
	Checks checks;
	checks.Expect(Near(links[shared].asked, 10 * ONE) && Near(links[first].asked, 5 * ONE) && Near(links[second].asked, 5 * ONE),
			fmt::format("asked {}, {} and {}, not 10, 5 and 5", Units(links[shared].asked), Units(links[first].asked), Units(links[second].asked)));
	return checks.Result();
}

CaseResult CaseS14()
{
	Scene scene;
	const size_t alone = scene.Supplier(15 * ONE, 15 * ONE, 15 * ONE, {{0, 1}, {1, 1}});
	const size_t unfed = scene.Supplier(0, 20 * ONE, 0, {{1, 2}});
	scene.Taker(0, 3, 10 * ONE);
	scene.Taker(1, 4, 10 * ONE);
	const std::vector<PeepLinkRate> links = scene.Split();
	Checks checks;
	checks.Expect(Near(links[alone].asked, 15 * ONE), fmt::format("P asked {} of its key 15", Units(links[alone].asked)));
	checks.Expect(Near(links[unfed].asked, 5 * ONE / 2), fmt::format("Q asked {} of G2's rest 2.5", Units(links[unfed].asked)));
	return checks.Result();
}

CaseResult CaseS15()
{
	Scene scene;
	scene.Supplier(10 * ONE, 10 * ONE, 10 * ONE, {{0, 1}});
	const size_t small = scene.Plant(100 * ONE, {256}, {1 * ONE}, false, {{2, 9}});
	const size_t big = scene.Plant(100 * ONE, {256}, {3 * ONE}, false, {{2, 9}});
	scene.Taker(0, 2, 5 * ONE, scene.IdOf(small));
	scene.Taker(0, 3, 5 * ONE, scene.IdOf(big));
	scene.Supplier(10 * ONE, 10 * ONE, 10 * ONE, {{1, 4}});
	scene.Supplier(10 * ONE, 10 * ONE, 10 * ONE, {{1, 5}});
	const size_t third = scene.Plant(100 * ONE, {256}, {1 * ONE}, false, {{2, 9}});
	const size_t fourth = scene.Plant(100 * ONE, {256}, {1 * ONE}, false, {{2, 9}});
	scene.Taker(1, 6, 5 * ONE, scene.IdOf(third));
	scene.Taker(1, 7, 5 * ONE, scene.IdOf(fourth));
	scene.Split();
	const PeepLinkedNetworks &survey = scene.survey;
	Checks checks;
	checks.Expect(Near(survey.suppliers[small].key, 5 * ONE / 2) && Near(survey.suppliers[big].key, 15 * ONE / 2),
			fmt::format("F's key reached P1 {} and P2 {}, not 2.5 and 7.5", Units(survey.suppliers[small].key), Units(survey.suppliers[big].key)));
	checks.Expect(Near(survey.suppliers[third].key, 10 * ONE) && Near(survey.suppliers[fourth].key, 10 * ONE),
			fmt::format("G and H reached P3 {} and P4 {}, not 10 each", Units(survey.suppliers[third].key), Units(survey.suppliers[fourth].key)));
	return checks.Result();
}

CaseResult CaseS20()
{
	Scene scene;
	scene.Supplier(40 * ONE, 40 * ONE, 40 * ONE, {{0, 1}});
	scene.Supplier(40 * ONE, 40 * ONE, 40 * ONE, {{1, 3}});
	const size_t plastics_only = scene.Plant(30 * ONE, {128, 128}, {40 * ONE, 40 * ONE}, true, {{2, 5}});
	const size_t steel_fed = scene.Plant(30 * ONE, {128, 128}, {40 * ONE, 40 * ONE}, true, {{2, 6}});
	scene.Taker(0, 2, 20 * ONE, scene.IdOf(steel_fed), 0);
	scene.Taker(1, 4, 20 * ONE, scene.IdOf(plastics_only), 1);
	scene.Taker(2, 7, 10 * ONE, IndustryID::Invalid(), 0, PeepBuyerKind::Stores);
	const std::vector<PeepLinkRate> links = scene.Split();
	const PeepLinkedNetworks &survey = scene.survey;
	Checks checks;
	checks.Expect(survey.suppliers[plastics_only].key == 0, fmt::format("G1 key {} with no steel", Units(survey.suppliers[plastics_only].key)));
	checks.Expect(Near(survey.suppliers[steel_fed].key, 20 * ONE), fmt::format("G2 key {}, not 20", Units(survey.suppliers[steel_fed].key)));
	checks.Expect(Near(links[steel_fed].asked, 10 * ONE) && links[plastics_only].asked == 0,
			fmt::format("G2 asked {} and G1 {}, not 10 and 0", Units(links[steel_fed].asked), Units(links[plastics_only].asked)));
	return checks.Result();
}

CaseResult CaseS21()
{
	Scene scene;
	scene.Supplier(10 * ONE, 10 * ONE, 10 * ONE, {{0, 1}});
	const size_t factory = scene.Plant(100 * ONE, {256}, {20 * ONE}, false, {{1, 9}});
	scene.Taker(0, 2, 10 * ONE, scene.IdOf(factory));
	scene.Taker(0, 3, 2 * ONE);
	scene.Split();
	Checks checks;
	checks.Expect(Near(scene.survey.suppliers[factory].key, 8 * ONE), fmt::format("factory key {}, not the 8 the yard's 2 leave", Units(scene.survey.suppliers[factory].key)));
	return checks.Result();
}

CaseResult CaseS22()
{
	Checks checks;
	for (const auto &[store_need, plant_key] : {std::pair(3 * ONE, uint64_t{0}), std::pair(3 * ONE / 2, 3 * ONE / 2)}) {
		Scene scene;
		scene.Supplier(2 * ONE, 10 * ONE, 2 * ONE, {{0, 1}});
		scene.Supplier(1 * ONE, 10 * ONE, 1 * ONE, {{0, 2}});
		const size_t plant = scene.Plant(100 * ONE, {256}, {10 * ONE}, false, {{1, 9}});
		scene.Taker(0, 3, store_need, IndustryID::Invalid(), 0, PeepBuyerKind::Stores);
		scene.Taker(0, 4, 10 * ONE, scene.IdOf(plant));
		scene.Split();
		checks.Expect(Near(scene.survey.suppliers[plant].key, plant_key),
				fmt::format("store needing {}: plant key {}, not {}", Units(store_need), Units(scene.survey.suppliers[plant].key), Units(plant_key)));
	}
	return checks.Result();
}

CaseResult CaseS25()
{
	Scene scene;
	scene.Supplier(20 * ONE, 30 * ONE, 20 * ONE, {{0, 1}, {1, 1}});
	scene.TakerAt({{0, 2}, {1, 3}}, 10 * ONE);
	const std::vector<PeepLinkRate> links = scene.Split();
	Checks checks;
	checks.Expect(links[0].buyers == 1, fmt::format("{} buyers, not 1", links[0].buyers));
	checks.Expect(Near(links[0].asked, 10 * ONE), fmt::format("asked {}, not the taker's 10 once", Units(links[0].asked)));
	return checks.Result();
}

CaseResult CaseS27()
{
	Scene scene;
	scene.Supplier(10 * ONE, 10 * ONE, 10 * ONE, {{0, 1}});
	const IndustryID first{scene.next_id++};
	const IndustryID second{scene.next_id++};
	scene.Taker(0, 2, 8 * ONE, first);
	scene.Taker(0, 3, 8 * ONE, second);
	PeepLinkedTaker credit{PeepTakerType::Credit, IndustryID(scene.next_id++), 0, INVALID_TILE, CompanyID::Begin(), PeepBuyerKind::FuelTanks, 2 * ONE};
	credit.stops.emplace_back(LinkGraphID(0), StationID(4));
	scene.survey.takers.push_back(std::move(credit));
	scene.Split();
	const PeepCoalPools coal = PeepCoalPoolsOf(scene.survey, [&](IndustryID id, size_t) { return id == first || id == second; });
	const auto pools_of = [&](IndustryID id) { const auto it = coal.stations.find(id); return it != coal.stations.end() ? it->second : std::vector<uint32_t>{}; };
	Checks checks;
	checks.Expect(coal.parts.size() == 1 && Near(coal.parts[0], 8 * ONE), fmt::format("{} pools, the first {}, not one of the 8 the credit leaves", coal.parts.size(), coal.parts.empty() ? 0.0 : Units(coal.parts[0])));
	checks.Expect(pools_of(first) == std::vector<uint32_t>{0} && pools_of(second) == std::vector<uint32_t>{0}, "the two stations do not share the one pool");
	return checks.Result();
}

/* Power rows: kilograms of coal a peep day, stations and towns as the pass lists them, pairs nearest first. */

struct PowerScene {
	std::vector<PowerPassStation> stations;
	std::vector<uint64_t> pools;
	std::vector<PowerPassTown> towns;
	std::vector<PowerPassPair> pairs;
	std::vector<PowerPassShare> shares;

	/** A station drawing on @p pools and holding @p left. */
	void Station(std::vector<uint32_t> pools, uint64_t left, uint16_t output = PEEP_OUTPUT_ONE)
	{
		PowerPassStation &station = this->stations.emplace_back();
		station.pools = std::move(pools);
		station.left = left;
		station.output = output;
	}

	void Run()
	{
		this->shares = SplitPowerWant(this->stations, this->pools, this->towns, this->pairs);
		HandOutPower(this->stations, this->towns, this->pairs, this->shares);
	}

	uint32_t Want(size_t pair) const
	{
		return this->shares[pair].growth_want + this->shares[pair].founding_want;
	}

	uint32_t Got(size_t pair) const
	{
		return this->shares[pair].growth_got + this->shares[pair].founding_got;
	}
};

constexpr uint64_t TONNE = 1000;

CaseResult CaseS17()
{
	PowerScene scene;
	scene.pools = {10 * TONNE};
	scene.Station({}, 0);
	scene.Station({0}, 100 * TONNE);
	scene.towns = {{.growth = 8 * TONNE}};
	scene.pairs = {{0, 0}, {0, 1}};
	scene.Run();
	Checks checks;
	checks.Expect(scene.Want(0) == 0 && scene.Want(1) == 8 * TONNE, fmt::format("starved wanted {} kg, fed {} kg, not 0 and 8000", scene.Want(0), scene.Want(1)));
	checks.Expect(scene.Got(1) == 8 * TONNE, fmt::format("fed one gave {} kg of 8000", scene.Got(1)));
	return checks.Result();
}

CaseResult CaseS18()
{
	PowerScene scene;
	scene.pools = {10 * TONNE};
	scene.Station({}, 0);
	scene.Station({0}, 0);
	scene.towns = {{.growth = 6 * TONNE}};
	scene.pairs = {{0, 0}, {0, 1}};
	scene.Run();
	Checks checks;
	checks.Expect(scene.Want(0) == 0 && scene.Want(1) == 6 * TONNE, fmt::format("nearest wanted {} kg, second {} kg, not 0 and 6000", scene.Want(0), scene.Want(1)));
	return checks.Result();
}

CaseResult CaseS23()
{
	PowerScene scene;
	scene.pools = {10 * TONNE, 10 * TONNE};
	scene.Station({0}, 100 * TONNE);
	scene.Station({1}, 100 * TONNE);
	scene.towns = {{.growth = 15 * TONNE}};
	scene.pairs = {{0, 0}, {0, 1}};
	scene.Run();
	Checks checks;
	checks.Expect(scene.Want(0) == 7500 && scene.Want(1) == 7500, fmt::format("wanted {} and {} kg, not 7500 and 7500", scene.Want(0), scene.Want(1)));
	checks.Expect(scene.Got(0) == 7500 && scene.Got(1) == 7500, fmt::format("burned {} and {} kg, not 7500 and 7500", scene.Got(0), scene.Got(1)));
	return checks.Result();
}

CaseResult CaseS24()
{
	PowerScene scene;
	scene.Station({}, 50 * TONNE);
	scene.Station({}, 50 * TONNE);
	scene.towns = {{.growth = 3 * TONNE, .founding = 2 * TONNE}};
	scene.pairs = {{0, 0}, {0, 1}};
	scene.Run();
	Checks checks;
	checks.Expect(scene.Want(0) == 5 * TONNE && scene.Want(1) == 0, fmt::format("wanted {} and {} kg, not all 5000 at the nearest", scene.Want(0), scene.Want(1)));
	return checks.Result();
}

CaseResult CaseS26()
{
	PowerScene scene;
	scene.pools = {10 * TONNE, 10 * TONNE};
	scene.Station({0}, 0);
	scene.Station({1}, 60 * TONNE);
	scene.towns = {{.growth = 15 * TONNE}};
	scene.pairs = {{0, 0}, {0, 1}};
	scene.Run();
	Checks checks;
	checks.Expect(scene.Want(0) == 7500 && scene.Want(1) == 7500, fmt::format("wanted {} and {} kg with S1 empty, not 7500 and 7500", scene.Want(0), scene.Want(1)));
	checks.Expect(scene.Got(1) == 15 * TONNE, fmt::format("S2 gave {} kg, not the town's 15000", scene.Got(1)));
	return checks.Result();
}

CaseResult CaseS28()
{
	PowerScene scene;
	scene.pools = {10 * TONNE, 10 * TONNE};
	scene.Station({0}, 100 * TONNE);
	scene.Station({1}, 100 * TONNE);
	scene.towns = {{.growth = 8 * TONNE}, {.growth = 8 * TONNE}};
	scene.pairs = {{0, 0}, {1, 0}, {1, 1}};
	scene.Run();
	Checks checks;
	checks.Expect(scene.Want(0) == 8 * TONNE && scene.Want(1) == 1334 && scene.Want(2) == 6666,
			fmt::format("wanted {}, {} and {} kg, not 8000, 1334 and 6666", scene.Want(0), scene.Want(1), scene.Want(2)));
	return checks.Result();
}

CaseResult CaseS29()
{
	PowerScene scene;
	scene.pools = {10 * TONNE};
	scene.Station({0}, 100 * TONNE, PEEP_OUTPUT_ONE / 2);
	scene.towns = {{.growth = 10 * TONNE}};
	scene.pairs = {{0, 0}};
	scene.Run();
	Checks checks;
	checks.Expect(scene.Got(0) == 5 * TONNE, fmt::format("half crew burned {} kg, not 5000", scene.Got(0)));
	return checks.Result();
}

CaseResult CaseS30()
{
	Checks checks;
	for (const auto &[first, want_first, want_second] : {std::tuple(uint64_t{10'000}, 4900u, 4900u), std::tuple(uint64_t{9'500}, 4775u, 5025u)}) {
		PowerScene scene;
		scene.pools = {first, 10 * TONNE};
		scene.Station({0}, 100 * TONNE);
		scene.Station({1}, 100 * TONNE);
		scene.towns = {{.growth = 9'800}};
		scene.pairs = {{0, 0}, {0, 1}};
		scene.Run();
		checks.Expect(scene.Want(0) == want_first && scene.Want(1) == want_second,
				fmt::format("first mine at {} kg: wanted {} and {} kg, not {} and {}", first, scene.Want(0), scene.Want(1), want_first, want_second));
	}
	return checks.Result();
}

CaseResult CaseS31()
{
	PowerScene scene;
	scene.pools = {20 * TONNE, 10 * TONNE};
	scene.Station({0}, 100 * TONNE);
	scene.Station({0}, 100 * TONNE);
	scene.Station({1}, 100 * TONNE);
	scene.towns = {{.growth = 4 * TONNE}, {.growth = 14 * TONNE}, {.growth = 10 * TONNE}};
	/* B at P2, A at P1, B at P4, C at P4. */
	scene.pairs = {{1, 1}, {0, 0}, {1, 2}, {2, 2}};
	scene.Run();
	Checks checks;
	checks.Expect(scene.Want(1) == 4 * TONNE && scene.Want(0) == 14 * TONNE && scene.Want(2) == 0 && scene.Want(3) == 10 * TONNE,
			fmt::format("A {} at P1, B {} at P2 and {} at P4, C {} at P4, not 4000, 14000, 0 and 10000", scene.Want(1), scene.Want(0), scene.Want(2), scene.Want(3)));
	return checks.Result();
}

CaseResult CaseS32()
{
	PowerScene scene;
	scene.pools = {10 * TONNE};
	scene.Station({0}, 0);
	scene.Station({}, 15 * TONNE);
	scene.towns = {{.growth = 10 * TONNE}, {.founding = 10 * TONNE}};
	/* T at its empty S1, T at S2, U at S2. */
	scene.pairs = {{0, 0}, {0, 1}, {1, 1}};
	scene.Run();
	Checks checks;
	checks.Expect(scene.Got(2) == 10 * TONNE && scene.Got(1) == 5 * TONNE, fmt::format("U's founding residents got {} kg, T borrowed {} kg, not 10000 and 5000", scene.Got(2), scene.Got(1)));
	return checks.Result();
}

CaseResult CaseS33()
{
	struct Slot {
		std::string_view name;
		uint64_t held;
		uint64_t line;
	};
	std::vector<Slot> slots = {{"10%", 10'000'000, 100'000'000}, {"50%", 50'000'000, 100'000'000}, {"no line", 30'000'000, 0}, {"30%", 30'000'000, 100'000'000}, {"under a litre", 0, 500}};
	std::ranges::stable_sort(slots, [](const Slot &a, const Slot &b) { return PeepLowerAgainstLine(a.held, a.line, b.held, b.line); });
	std::string order;
	for (const Slot &slot : slots) order += fmt::format("{}{}", order.empty() ? "" : ", ", slot.name);
	Checks checks;
	checks.Expect(order == "10%, 30%, 50%, no line, under a litre", fmt::format("tanks fill in the order {}", order));
	return checks.Result();
}

/* C: what one taker orders and keeps. */

bool Makes(const IndustrySpec *spec, std::string_view label)
{
	const CargoType cargo = CargoOfLabel(label);
	return IsValidCargoType(cargo) && std::ranges::find(spec->produced_cargo, cargo) != spec->produced_cargo.end();
}

bool Takes(const IndustrySpec *spec, std::string_view label)
{
	const CargoType cargo = CargoOfLabel(label);
	return IsValidCargoType(cargo) && std::ranges::find(spec->accepts_cargo, cargo) != spec->accepts_cargo.end();
}

/** The first plant type making @p makes out of every cargo of @p takes, stores, platforms and fish farms left out. */
IndustryType PlantType(std::initializer_list<std::string_view> takes, std::string_view makes)
{
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		const IndustrySpec *spec = GetIndustrySpec(type);
		if (!spec->enabled || IsPeepStoreType(type) || IsPeepPlatformType(type) || IsPeepFishFarmType(type) || !Makes(spec, makes)) continue;
		if (std::ranges::all_of(takes, [&](std::string_view label) { return Takes(spec, label); })) return type;
	}
	return IT_INVALID;
}

IndustryType FirstType(bool (*is)(IndustryType))
{
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		if (GetIndustrySpec(type)->enabled && is(type)) return type;
	}
	return IT_INVALID;
}

std::optional<size_t> InputOf(const Industry *industry, std::string_view label)
{
	const CargoType cargo = CargoOfLabel(label);
	const auto accepted = industry->Accepted();
	for (size_t input = 0; input < accepted.size(); input++) {
		if (IsValidCargoType(cargo) && accepted[input].cargo == cargo) return input;
	}
	return std::nullopt;
}

std::optional<size_t> SlotOf(const Industry *industry, std::string_view label)
{
	const CargoType cargo = CargoOfLabel(label);
	const auto produced = industry->Produced();
	for (size_t slot = 0; slot < produced.size(); slot++) {
		if (IsValidCargoType(cargo) && produced[slot].cargo == cargo) return slot;
	}
	return std::nullopt;
}

/** Units of @p label in @p tenths tenths of a tonne. */
uint64_t TenthsAsUnits(std::string_view label, uint64_t tenths)
{
	return tenths * CargoSpec::Get(CargoOfLabel(label))->UnitsPerBaseUnit() / 10;
}

/** A founded industry the row sets up, taken down when the row ends. */
struct Founded {
	Industry *industry = nullptr;
	PeepCrew *crew = nullptr;
	std::string why;
	/** The crew and stocks of a borrowed industry, put back after the row. None for one the row founded. */
	std::optional<std::pair<PeepCrew, std::vector<uint>>> borrowed{};
	/** The count the row's intake moves add to, put back after the row. */
	uint64_t intakes_closed = _peep_trip_stats.intakes_closed;

	/** Founds an industry of @p type, or borrows one on the map when no site fits, as sheltered bays are rare. */
	explicit Founded(IndustryType type)
	{
		if (type == IT_INVALID) {
			this->why = "no such type in the sets";
			return;
		}
		this->industry = FoundSite(type, 0);
		if (this->industry == nullptr) this->Borrow(type);
		if (this->industry == nullptr) {
			this->why = fmt::format("type {} not founded and none on the map", type);
			return;
		}
		auto crew = _peep_world.crews.find(this->industry->index);
		if (crew == _peep_world.crews.end() || crew->second.linked.size() < this->industry->Produced().size()) {
			this->why = "no crew";
			return;
		}
		this->crew = &crew->second;
		if (this->borrowed.has_value()) this->borrowed->first = *this->crew;
	}

	~Founded()
	{
		_peep_trip_stats.intakes_closed = this->intakes_closed;
		if (!this->borrowed.has_value()) {
			delete this->industry;
			return;
		}
		if (this->crew != nullptr) *this->crew = this->borrowed->first;
		auto accepted = this->industry->Accepted();
		for (size_t input = 0; input < accepted.size(); input++) accepted[input].waiting = static_cast<uint16_t>(this->borrowed->second[input]);
		/* The row's intake moves changed what its stations accept. */
		for (Station *st : this->industry->stations_near) UpdateStationAcceptance(st, false);
	}

	void Borrow(IndustryType type)
	{
		for (Industry *industry : Industry::Iterate()) {
			if (industry->type != type) continue;
			this->industry = industry;
			std::vector<uint> waiting;
			for (const Industry::AcceptedCargo &accepted : industry->Accepted()) waiting.push_back(accepted.waiting);
			this->borrowed.emplace(PeepCrew{}, std::move(waiting));
			IConsolePrint(CC_INFO, "site,borrowed,{},type {}", industry->index, type);
			return;
		}
	}

	bool Ready() const
	{
		return this->crew != nullptr;
	}

	/** Buyers of product @p slot ask @p asked a peep day, in #OUTPUT_PART_BITS parts, and number @p buyers of @p kind. */
	void Ask(size_t slot, uint64_t asked, uint16_t buyers = 1, PeepBuyerKind kind = PeepBuyerKind::Factories)
	{
		PeepLinkRate &link = this->crew->linked[slot];
		link = {};
		link.state = buyers == 0 ? PeepLinkState::NoBuyer : (asked == 0 ? PeepLinkState::NoNeed : PeepLinkState::Linked);
		link.asked = asked;
		link.rate = asked;
		link.buyers = buyers;
		link.buyer_kind = buyers == 0 ? PeepBuyerKind::None : kind;
	}

	/** Input @p input holds @p units, which a perishable stock counts as today's. */
	void Hold(size_t input, uint units)
	{
		this->industry->Accepted()[input].waiting = units;
		PeepStock &stock = this->crew->stocks[input];
		const bool aged = std::ranges::any_of(stock.ages, [](uint16_t age) { return age > 0; });
		if (aged || units == 0) stock.ages = {};
		if (aged) stock.ages[0] = static_cast<uint16_t>(units);
	}

	/** Input @p input had @p units a peep day delivered lately. */
	void Delivered(size_t input, uint64_t units)
	{
		this->crew->stocks[input].average = static_cast<uint32_t>(units * PEEP_PACE_ONE);
	}

	PeepStockPlanView Plan(size_t input) const
	{
		return PeepIndustryStockPlan(this->industry, input).value_or(PeepStockPlanView{});
	}
};

/** @p parts of a unit a peep day, in #PEEP_PACE_ONE parts, as tonnes of @p label for a note. */
double PaceTonnes(std::string_view label, uint64_t parts)
{
	return static_cast<double>(parts) / PEEP_PACE_ONE / CargoSpec::Get(CargoOfLabel(label))->UnitsPerBaseUnit();
}

/** Units of the least room, #ROOM_LEAST_TONNES of the 52 agreed, for @p label. */
uint64_t LeastRoom(std::string_view label)
{
	return TenthsAsUnits(label, 520);
}

/** The bakery of C1, C2, C9 and C25: asked 2.5 t of bread a peep day. */
struct Bakery : Founded {
	size_t grain = 0;
	size_t bread = 0;

	Bakery() : Founded(PlantType({"GRAI"}, "BRED"))
	{
		if (!this->Ready()) return;
		const auto grain = InputOf(this->industry, "GRAI");
		const auto bread = SlotOf(this->industry, "BRED");
		if (!grain.has_value() || !bread.has_value()) {
			this->crew = nullptr;
			this->why = "bakery takes no grain or makes no bread";
			return;
		}
		this->grain = *grain;
		this->bread = *bread;
		this->Ask(this->bread, TenthsAsUnits("BRED", 25) * ONE);
	}
};

CaseResult CaseC1()
{
	Bakery bakery;
	if (!bakery.Ready()) return SkipCase(bakery.why);
	bakery.Hold(bakery.grain, 0);
	const PeepStockPlanView plan = bakery.Plan(bakery.grain);
	Checks checks;
	checks.Note(fmt::format("grain flow {:.2f} t, need {:.2f} t, target {} room {}", PaceTonnes("GRAI", plan.flow), PaceTonnes("GRAI", plan.need), plan.target, plan.room));
	checks.Expect(plan.days == 14, fmt::format("grain keeps {} days, not 14", plan.days));
	checks.Expect(plan.flow > 0, "no grain flow while asked");
	checks.Expect(plan.target == CeilDivT<uint64_t>(plan.flow * 14, PEEP_PACE_ONE), "target not 14 days of the flow");
	const uint64_t twice = 2 * plan.flow;
	checks.Expect(plan.need + PEEP_PACE_ONE >= twice && plan.need <= twice + PEEP_PACE_ONE, "need with nothing held not twice the flow");
	checks.Expect(plan.room == std::max(plan.target, LeastRoom("GRAI")), "room not the target held up to 52 t");
	checks.Expect(PeepIndustryWant(bakery.industry, bakery.grain) == 2 * PEEP_WANT_EVEN, fmt::format("want {} with nothing held", PeepIndustryWant(bakery.industry, bakery.grain)));
	return checks.Result();
}

CaseResult CaseC2()
{
	Bakery bakery;
	if (!bakery.Ready()) return SkipCase(bakery.why);
	const uint64_t target = bakery.Plan(bakery.grain).target;
	bakery.Hold(bakery.grain, static_cast<uint>(target));
	const PeepStockPlanView plan = bakery.Plan(bakery.grain);
	Checks checks;
	checks.Expect(plan.need == plan.flow, fmt::format("need {:.2f} t at the target, not the flow {:.2f} t", PaceTonnes("GRAI", plan.need), PaceTonnes("GRAI", plan.flow)));
	checks.Expect(PeepIndustryWant(bakery.industry, bakery.grain) == PEEP_WANT_LEAST, "want at the target not the least");
	return checks.Result();
}

/** The buyers clause on the grain line of @p bakery. */
std::string GrainClause(const Bakery &bakery)
{
	const std::optional<PeepStockView> view = PeepIndustryStock(bakery.industry, bakery.grain);
	return view.has_value() ? GetPeepBuyersClause(*view) : std::string{};
}

CaseResult CaseC3()
{
	Bakery bakery;
	if (!bakery.Ready()) return SkipCase(bakery.why);
	bakery.Ask(bakery.bread, 0, 0);
	bakery.Hold(bakery.grain, 0);
	const PeepStockPlanView plan = bakery.Plan(bakery.grain);
	MovePeepIntakes(bakery.industry);
	Checks checks;
	checks.Expect(plan.flow == 0 && plan.need == 0 && plan.room == 0, fmt::format("flow {} need {} room {} with no buyer", plan.flow, plan.need, plan.room));
	checks.Expect(bakery.crew->stocks[bakery.grain].closed, "intake open with no buyer");
	const std::string clause = GrainClause(bakery);
	checks.Expect(clause.find("no buyer") != std::string::npos, fmt::format("line ends '{}'", clause));
	return checks.Result();
}

CaseResult CaseC3b()
{
	Bakery bakery;
	if (!bakery.Ready()) return SkipCase(bakery.why);
	bakery.Ask(bakery.bread, 0, 3, PeepBuyerKind::Stores);
	const PeepStockPlanView plan = bakery.Plan(bakery.grain);
	Checks checks;
	checks.Expect(plan.need == 0 && plan.room == 0, fmt::format("need {} room {} with its stores supplied", plan.need, plan.room));
	const std::string clause = GrainClause(bakery);
	checks.Expect(clause.find("3 stores are supplied") != std::string::npos, fmt::format("line ends '{}'", clause));
	return checks.Result();
}

CaseResult CaseC4()
{
	Founded dairy(PlantType({"MILK"}, "DAIR"));
	if (!dairy.Ready()) return SkipCase(dairy.why);
	const size_t milk = *InputOf(dairy.industry, "MILK");
	dairy.Ask(*SlotOf(dairy.industry, "DAIR"), TenthsAsUnits("DAIR", 10) * ONE);
	const PeepStockPlanView plan = dairy.Plan(milk);
	Checks checks;
	checks.Note(fmt::format("milk flow {:.2f} t, target {} room {}", PaceTonnes("MILK", plan.flow), plan.target, plan.room));
	checks.Expect(plan.days == PEEP_STOCK_DAYS, fmt::format("milk keeps {} days", plan.days));
	checks.Expect(plan.room == plan.target && plan.room > 0, "room not the target");
	checks.Expect(plan.room < LeastRoom("MILK"), "room held up to 52 t on a spoiling input");
	return checks.Result();
}

CaseResult CaseC5()
{
	Founded furniture(PlantType({"WOOD", "STEL"}, "FURN"));
	if (!furniture.Ready()) return SkipCase(furniture.why);
	const size_t wood = *InputOf(furniture.industry, "WOOD");
	const size_t steel = *InputOf(furniture.industry, "STEL");
	const size_t slot = *SlotOf(furniture.industry, "FURN");
	const std::optional<uint64_t> capacity = PeepProductKeyFigures(furniture.industry, *furniture.crew, slot).capacity;
	if (!capacity.has_value() || *capacity == 0) return SkipCase("furniture plant has no size limit");
	furniture.Hold(wood, 0);
	furniture.Hold(steel, static_cast<uint>(TenthsAsUnits("STEL", 200)));
	/* The survey never asks past capacity. */
	const uint64_t asked = *capacity / 2;
	furniture.Ask(slot, asked);
	const IndustrySpec *spec = GetIndustrySpec(furniture.industry->type);
	const auto accepted = furniture.industry->Accepted();
	uint64_t ratios = 0;
	for (size_t input = 0; input < accepted.size(); input++) {
		if (IsValidCargoType(accepted[input].cargo)) ratios += spec->input_cargo_multiplier[input][slot];
	}
	/* Each input's share of the asked, the ratios counting 256ths, in pace parts. */
	const uint64_t share = (asked * 256 / std::max<uint64_t>(1, ratios) * PEEP_PACE_ONE) >> OUTPUT_PART_BITS;
	const PeepStockPlanView wood_plan = furniture.Plan(wood);
	const std::optional<PeepStockView> wood_view = PeepIndustryStock(furniture.industry, wood);
	Checks checks;
	checks.Note(fmt::format("wood flow {:.2f} t need {:.2f} t share {:.2f} t", PaceTonnes("WOOD", wood_plan.flow), PaceTonnes("WOOD", wood_plan.need), PaceTonnes("WOOD", share)));
	checks.Expect(share > 0 && wood_plan.flow >= share && wood_plan.need >= share, "wood out asks less than its share");
	checks.Expect(PeepMainInput(furniture.industry) == wood, "wood not the main input");
	checks.Expect(wood_view.has_value() && wood_view->needed, "steel works on with wood out");
	return checks.Result();
}

CaseResult CaseC6()
{
	Founded mill(PlantType({"IORE", "COAL"}, "STEL"));
	if (!mill.Ready()) return SkipCase(mill.why);
	const size_t ore = *InputOf(mill.industry, "IORE");
	const size_t coal = *InputOf(mill.industry, "COAL");
	mill.Hold(ore, 0);
	mill.Hold(coal, static_cast<uint>(TenthsAsUnits("COAL", 200)));
	mill.Delivered(coal, TenthsAsUnits("COAL", 50));
	mill.Ask(*SlotOf(mill.industry, "STEL"), TenthsAsUnits("STEL", 20) * ONE);
	const PeepStockPlanView plan = mill.Plan(ore);
	Checks checks;
	checks.Expect(plan.flow > 0 && plan.need > 0, fmt::format("ore flow {} need {} with coal first", plan.flow, plan.need));
	return checks.Result();
}

CaseResult CaseC7()
{
	Founded dairy(PlantType({"MILK", "BEAN"}, "DAIR"));
	if (!dairy.Ready()) return SkipCase(dairy.why);
	if (PeepMainInput(dairy.industry).has_value()) return SkipCase("the dairy has a main input");
	const size_t beans = *InputOf(dairy.industry, "BEAN");
	const size_t milk = *InputOf(dairy.industry, "MILK");
	const size_t slot = *SlotOf(dairy.industry, "DAIR");
	dairy.Delivered(beans, TenthsAsUnits("BEAN", 1000));
	dairy.Delivered(milk, 0);
	const uint64_t asked = TenthsAsUnits("DAIR", 20) * ONE;
	dairy.Ask(slot, asked);
	const uint64_t ratio = GetIndustrySpec(dairy.industry->type)->input_cargo_multiplier[beans][slot];
	const PeepStockPlanView plan = dairy.Plan(beans);
	/* The flow in #PEEP_PACE_ONE parts, turned by the ratio in 256ths, against the asked in #OUTPUT_PART_BITS parts. */
	const uint64_t makes = (plan.flow * ONE / PEEP_PACE_ONE) * ratio / 256;
	Checks checks;
	checks.Expect(makes + ONE / 100 >= asked, fmt::format("beans make {} of the asked {}", Units(makes), Units(asked)));
	return checks.Result();
}

CaseResult CaseC8()
{
	Founded refinery(PlantType({"OIL_"}, "CHEM"));
	if (!refinery.Ready()) return SkipCase(refinery.why);
	const size_t oil = *InputOf(refinery.industry, "OIL_");
	const auto petrol = SlotOf(refinery.industry, "PETR");
	const size_t chemicals = *SlotOf(refinery.industry, "CHEM");
	if (petrol.has_value()) refinery.Ask(*petrol, 0, 0);
	const uint64_t asked = TenthsAsUnits("CHEM", 20) * ONE;
	refinery.Ask(chemicals, asked);
	const PeepStockPlanView plan = refinery.Plan(oil);
	const uint64_t ratio = GetIndustrySpec(refinery.industry->type)->input_cargo_multiplier[oil][chemicals];
	if (ratio == 0) return SkipCase("oil makes no chemicals");
	/* The ratio counts 256ths, and the asked #OUTPUT_PART_BITS parts. */
	const uint64_t expected = CeilDivT<uint64_t>(CeilDivT<uint64_t>(asked * 256, ratio) * PEEP_PACE_ONE, ONE);
	Checks checks;
	checks.Note(fmt::format("oil flow {:.2f} t", PaceTonnes("OIL_", plan.flow)));
	checks.Expect(plan.flow == expected, fmt::format("oil flow not the chemicals' {:.2f} t", PaceTonnes("OIL_", expected)));
	return checks.Result();
}

CaseResult CaseC9()
{
	Bakery bakery;
	if (!bakery.Ready()) return SkipCase(bakery.why);
	bakery.Ask(bakery.bread, TenthsAsUnits("BRED", 100'000) * ONE);
	const PeepStockPlanView plan = bakery.Plan(bakery.grain);
	const std::optional<uint64_t> capacity = PeepInputCapacity(bakery.industry, bakery.grain);
	if (!capacity.has_value()) return SkipCase("the bakery has no size limit");
	uint inputs = 0;
	for (const auto &accepted : bakery.industry->Accepted()) inputs += IsValidCargoType(accepted.cargo) ? 1 : 0;
	/* The input's capacity is the limit split over the inputs, in #OUTPUT_PART_BITS parts. */
	const uint64_t limit = *capacity * inputs * PEEP_PACE_ONE / ONE;
	Checks checks;
	checks.Expect(plan.need <= limit + PEEP_PACE_ONE, fmt::format("need {:.1f} t past the limit {:.1f} t", PaceTonnes("GRAI", plan.need), PaceTonnes("GRAI", limit)));
	return checks.Result();
}

/** The platform of C11, C12 and C14, its oil asked @p share eighths of its key. */
struct Platform : Founded {
	size_t fuel = 0;
	size_t oil = 0;
	uint64_t key = 0;

	Platform() : Founded(FirstType(IsPeepPlatformType))
	{
		if (!this->Ready()) return;
		const auto fuel = InputOf(this->industry, "PETR");
		const auto oil = SlotOf(this->industry, "OIL_");
		if (!fuel.has_value() || !oil.has_value()) {
			this->crew = nullptr;
			this->why = "platform takes no drilling fuel or makes no oil";
			return;
		}
		this->fuel = *fuel;
		this->oil = *oil;
		this->key = PeepProductKeyFigures(this->industry, *this->crew, this->oil).key;
		if (this->key == 0) {
			this->crew = nullptr;
			this->why = "platform crew can make no oil";
		}
	}

	uint64_t FlowAt(uint64_t asked)
	{
		this->Ask(this->oil, asked);
		return this->Plan(this->fuel).flow;
	}
};

CaseResult CaseC11()
{
	Platform platform;
	if (!platform.Ready()) return SkipCase(platform.why);
	const uint64_t full = platform.FlowAt(platform.key);
	const uint64_t half = platform.FlowAt(platform.key / 2);
	const CargoSpec *spec = CargoSpec::Get(CargoOfLabel("PETR"));
	/* 1 t of drilling fuel a peep day, by weight in 1/16 t per base unit. */
	const uint64_t drilling = CeilDivT<uint64_t>(16ULL * spec->UnitsPerBaseUnit(), std::max<uint>(1, spec->weight)) * PEEP_PACE_ONE;
	const uint held = static_cast<uint>(2 * drilling / PEEP_PACE_ONE);
	platform.Hold(platform.fuel, held);
	const PeepDrill half_drill = DrillPeepPlatformWells(platform.industry);
	const uint half_burn = held - platform.industry->Accepted()[platform.fuel].waiting;
	const uint64_t none = platform.FlowAt(0);
	const PeepStockPlanView idle = platform.Plan(platform.fuel);
	platform.Hold(platform.fuel, held);
	const PeepDrill idle_drill = DrillPeepPlatformWells(platform.industry);
	const uint idle_burn = held - platform.industry->Accepted()[platform.fuel].waiting;
	Checks checks;
	checks.Note(fmt::format("fuel flow {} units at the key, {} at half, burn {} at half", full / PEEP_PACE_ONE, half / PEEP_PACE_ONE, half_burn));
	checks.Expect(full == drilling, fmt::format("fuel flow at the key not 1 t, {} units", drilling / PEEP_PACE_ONE));
	checks.Expect(half + 1 >= full / 2 && half <= full / 2 + 1, "fuel flow at half the key not half");
	checks.Expect(half_burn * PEEP_PACE_ONE + PEEP_PACE_ONE >= half && half_burn * PEEP_PACE_ONE <= half + PEEP_PACE_ONE, "burn at half the key not its flow");
	checks.Expect(half_drill == PeepDrill::Part, "field moves at half the key");
	checks.Expect(none == 0 && idle.room == 0, fmt::format("fuel flow {} room {} with oil asked 0", none, idle.room));
	checks.Expect(idle_burn == 0 && idle_drill == PeepDrill::Part, fmt::format("burn {} with oil asked 0, or the field moves", idle_burn));
	return checks.Result();
}

CaseResult CaseC12()
{
	Platform platform;
	if (!platform.Ready()) return SkipCase(platform.why);
	const uint64_t full = platform.FlowAt(platform.key);
	const uint64_t past = platform.FlowAt(platform.key * 3);
	Checks checks;
	checks.Expect(past == full, fmt::format("fuel flow {:.2f} t asked past the key, {:.2f} t at it", PaceTonnes("PETR", past), PaceTonnes("PETR", full)));
	return checks.Result();
}

CaseResult CaseC14()
{
	Platform platform;
	if (!platform.Ready()) return SkipCase(platform.why);
	const auto bread = InputOf(platform.industry, "BRED");
	if (!bread.has_value()) return SkipCase("platform takes no bread");
	if (platform.crew->jobs == 0) return SkipCase("platform has no jobs, so nobody eats");
	const PeepStockPlanView plan = platform.Plan(*bread);
	Checks checks;
	checks.Note(fmt::format("bread room {}", plan.room));
	checks.Expect(plan.days == 14, fmt::format("food keeps {} days", plan.days));
	checks.Expect(plan.room > 0 && plan.room < LeastRoom("BRED"), "food room not 14 days of the crew's eating with no floor");
	return checks.Result();
}

CaseResult CaseC15()
{
	Founded farm(FirstType(IsPeepFishFarmType));
	if (!farm.Ready()) return SkipCase(farm.why);
	const auto feed = InputOf(farm.industry, "GRAI");
	const auto fish = SlotOf(farm.industry, "FISH");
	if (!feed.has_value() || !fish.has_value()) return SkipCase("fish farm takes no grain or makes no fish");
	const uint64_t key = PeepProductKeyFigures(farm.industry, *farm.crew, *fish).key;
	if (key == 0) return SkipCase("fish farm crew can make no fish");
	const uint64_t asked = key / 2;
	farm.Ask(*fish, asked);
	/* A borrowed farm can have slop delivered, which takes part of the grain's flow. */
	for (PeepStock &stock : farm.crew->stocks) stock.average = 0;
	const PeepStockPlanView plan = farm.Plan(*feed);
	const CargoSpec *fish_spec = CargoSpec::Get(CargoOfLabel("FISH"));
	const CargoSpec *feed_spec = CargoSpec::Get(CargoOfLabel("GRAI"));
	/* 1.2 t of feed a tonne of fish, by weight in 1/16 t per base unit. */
	const double expected = Units(asked) * 1.2 * fish_spec->weight * feed_spec->UnitsPerBaseUnit() / (fish_spec->UnitsPerBaseUnit() * std::max<uint>(1, feed_spec->weight));
	const double flow = static_cast<double>(plan.flow) / PEEP_PACE_ONE;
	Checks checks;
	checks.Note(fmt::format("feed flow {:.3f} units, fish asked {:.3f}", flow, Units(asked)));
	checks.Expect(std::abs(flow - expected) <= 0.01 + expected / 100, fmt::format("feed flow {:.3f} not 1.2 times the fish by weight, {:.3f}", flow, expected));
	return checks.Result();
}

/** Expects each cargo of @p labels on the map to keep @p days. */
void ExpectDays(Checks &checks, std::initializer_list<std::string_view> labels, uint days)
{
	for (const std::string_view label : labels) {
		const CargoType cargo = CargoOfLabel(label);
		if (!IsValidCargoType(cargo)) continue;
		checks.Expect(PeepStockDays(cargo) == days, fmt::format("{} keeps {} days, not {}", label, PeepStockDays(cargo), days));
	}
}

CaseResult CaseC16()
{
	Checks checks;
	ExpectDays(checks, {"BRED", "DAIR", "MEAT", "VEG_", "MILK", "EGGS", "FISH"}, 3);
	return checks.Result();
}

CaseResult CaseC17()
{
	Checks checks;
	ExpectDays(checks, {"GOOD", "MEDS"}, 7);
	ExpectDays(checks, {"PETR"}, 14);
	return checks.Result();
}

CaseResult CaseC18()
{
	Checks checks;
	ExpectDays(checks, {"WOOD"}, 14);
	ExpectDays(checks, {"STEL", "GLAS"}, 7);
	return checks.Result();
}

CaseResult CaseC20()
{
	static constexpr uint64_t LITRE = 1000;
	const uint64_t need = PeepRefillNeed(2'000 * LITRE, 0, 50'000 * LITRE, 14);
	Checks checks;
	checks.Expect(need == 4'000 * LITRE, fmt::format("empty tank needs {} L, not 4000", need / LITRE));
	return checks.Result();
}

CaseResult CaseC20b()
{
	static constexpr uint64_t LITRE = 1000;
	uint64_t use = 2'000 * LITRE;
	uint64_t most = 0;
	for (uint day = 0; day < 40; day++) {
		use = PeepFlowAfterDay(use, day % 10 == 0 ? 20'000 * LITRE : 0);
		most = std::max(most, use);
	}
	Checks checks;
	checks.Note(fmt::format("use peaks at {} L", most / LITRE));
	checks.Expect(most < 10'000 * LITRE, "one fill day moved the use past half the fill");
	return checks.Result();
}

CaseResult CaseC10()
{
	const std::span<const IndustryType> types = PeepPowerTypes();
	if (types.empty()) return SkipCase("no power station type");
	Founded plant(types.front());
	if (!plant.Ready()) return SkipCase(plant.why);
	const std::optional<size_t> coal = PeepPowerInput(plant.industry);
	if (!coal.has_value()) return SkipCase("no coal input");
	const std::string_view label = "COAL";
	const IndustryID id = plant.industry->index;
	std::optional<PeepPowerStation> kept;
	if (auto old = _peep_world.power_stations.find(id); old != _peep_world.power_stations.end()) kept = old->second;
	const auto want = [&](uint32_t kg) {
		if (kg == 0) {
			_peep_world.power_stations.erase(id);
			return;
		}
		_peep_world.power_stations[id].towns = {{TownID::Begin(), 0, kg}};
	};
	Checks checks;
	want(10 * TONNE);
	plant.Hold(*coal, 0);
	const uint full = plant.Plan(*coal).room;
	checks.Expect(full == TenthsAsUnits(label, 1400), fmt::format("room {} units at 10 t wanted, not 140 t", full));
	want(1 * TONNE);
	plant.Hold(*coal, static_cast<uint>(TenthsAsUnits(label, 1400)));
	const PeepStockPlanView low = plant.Plan(*coal);
	checks.Expect(low.room == LeastRoom(label) && low.need == 0, fmt::format("room {} units, need {} at 1 t wanted and 140 t held, not 52 t and 0", low.room, low.need));
	plant.Hold(*coal, static_cast<uint>(TenthsAsUnits(label, 280)));
	const uint64_t at_28 = plant.Plan(*coal).need;
	plant.Hold(*coal, static_cast<uint>(TenthsAsUnits(label, 270)));
	const uint64_t at_27 = plant.Plan(*coal).need;
	checks.Expect(at_28 == 0 && at_27 > 0, fmt::format("need {} at 28 t and {} at 27 t, not 0 and some", at_28, at_27));
	want(0);
	checks.Expect(plant.Plan(*coal).room == 0, "room left with nothing wanted");
	if (kept.has_value()) {
		_peep_world.power_stations[id] = *kept;
	} else {
		_peep_world.power_stations.erase(id);
	}
	return checks.Result();
}

CaseResult CaseC29()
{
	static constexpr uint64_t MWH = 1'000'000;
	const uint64_t need = PeepRefillNeed(2 * MWH, 0, 500 * MWH, 14);
	Checks checks;
	checks.Expect(need == 4 * MWH, fmt::format("empty credit needs {} Wh, not the draw plus 28 MWh over 14 days", need));
	return checks.Result();
}

CaseResult CaseC30()
{
	static constexpr uint64_t MWH = 1'000'000;
	uint64_t draw = 2 * MWH;
	uint64_t most = 0;
	for (uint day = 0; day < 40; day++) {
		draw = PeepFlowAfterDay(draw, day % 10 == 0 ? 20 * MWH : 0);
		most = std::max(most, draw);
	}
	Checks checks;
	checks.Note(fmt::format("draw peaks at {} MWh", most / MWH));
	checks.Expect(most < 10 * MWH, "one draw day moved the average past half the draw");
	return checks.Result();
}

CaseResult CaseC32()
{
	static constexpr uint64_t MWH = 1'000'000;
	Checks checks;
	const std::vector<uint64_t> spread = SpreadPowerDraw(6 * MWH, {true, false, true});
	checks.Expect(spread == std::vector<uint64_t>{3 * MWH, 0, 3 * MWH}, fmt::format("fillable spread {} {} {}, not 3, 0 and 3 MWh", spread[0], spread[1], spread[2]));
	const std::vector<uint64_t> none = SpreadPowerDraw(7, {false, false});
	checks.Expect(none == std::vector<uint64_t>{4, 3}, fmt::format("spread with none fillable {} {}, not 4 and 3", none[0], none[1]));
	return checks.Result();
}

CaseResult CaseC21()
{
	Founded dairy(PlantType({"MILK"}, "DAIR"));
	if (!dairy.Ready()) return SkipCase(dairy.why);
	const size_t milk = *InputOf(dairy.industry, "MILK");
	dairy.Ask(*SlotOf(dairy.industry, "DAIR"), TenthsAsUnits("DAIR", 10) * ONE);
	const uint64_t flow = dairy.Plan(milk).flow;
	if (flow == 0) return {CaseState::Fail, "no milk flow while asked"};
	const uint two_days = static_cast<uint>(CeilDivT<uint64_t>(TAKER_LOW_DAYS * flow, PEEP_PACE_ONE));
	dairy.Hold(milk, two_days - 1);
	const bool low_under = IsPeepTakerLow(dairy.industry, milk);
	dairy.Hold(milk, two_days);
	const bool low_at = IsPeepTakerLow(dairy.industry, milk);
	Checks checks;
	checks.Expect(low_under && !low_at, fmt::format("low {} under two days of the flow, {} at it", low_under, low_at));
	return checks.Result();
}

CaseResult CaseC22()
{
	Checks checks;
	const auto clause = [](PeepBuyerKind kind, uint16_t buyers) {
		PeepStockView view;
		view.for_product = PeepLinkRate{.asked = ONE, .buyers = buyers, .buyer_kind = kind};
		return GetPeepBuyersClause(view);
	};
	const std::pair<std::string, std::string_view> lines[] = {
		{clause(PeepBuyerKind::Stores, 3), "for 3 stores"},
		{clause(PeepBuyerKind::Mixed, 4), "for 4 buyers"},
		{clause(PeepBuyerKind::FuelTanks, 2), "for 2 fuel tanks"},
		{clause(PeepBuyerKind::Towns, 0), "for towns"},
	};
	for (const auto &[line, expected] : lines) checks.Expect(line.find(expected) != std::string::npos, fmt::format("'{}' lacks '{}'", line, expected));

	Founded refinery(PlantType({"OIL_"}, "PETR"));
	if (!refinery.Ready()) return checks.Result();
	const size_t oil = *InputOf(refinery.industry, "OIL_");
	refinery.Ask(*SlotOf(refinery.industry, "PETR"), 5 * ONE, 2, PeepBuyerKind::FuelTanks);
	if (const auto chemicals = SlotOf(refinery.industry, "CHEM")) refinery.Ask(*chemicals, ONE, 1, PeepBuyerKind::Factories);
	const std::optional<PeepStockView> view = PeepIndustryStock(refinery.industry, oil);
	const std::string line = view.has_value() ? GetPeepBuyersClause(*view) : std::string{};
	checks.Expect(line.find("for 2 fuel tanks") != std::string::npos, fmt::format("refinery oil line ends '{}', not petrol's buyers", line));
	return checks.Result();
}

CaseResult CaseC24()
{
	Checks checks;
	for (const std::string_view makes : {"BRED", "BUGS", "GLAS", "TEXT", "CLTH", "MEDS"}) {
		IndustryType type = IT_INVALID;
		for (IndustryType candidate = 0; candidate < NUM_INDUSTRYTYPES && type == IT_INVALID; candidate++) {
			const IndustrySpec *spec = GetIndustrySpec(candidate);
			const bool takes = std::ranges::any_of(spec->accepts_cargo, [](CargoType cargo) { return IsValidCargoType(cargo); });
			if (spec->enabled && takes && !IsPeepStoreType(candidate) && Makes(spec, makes)) type = candidate;
		}
		Founded plant(type);
		if (!plant.Ready()) {
			checks.Note(fmt::format("{} {}", makes, plant.why));
			continue;
		}
		checks.Expect(PeepIndustryDayTenths(plant.industry).has_value(), fmt::format("the plant making {} shows no day limit", makes));
	}
	return checks.Result();
}

CaseResult CaseC25()
{
	Bakery bakery;
	if (!bakery.Ready()) return SkipCase(bakery.why);
	const uint room = bakery.Plan(bakery.grain).room;
	if (room == 0) return SkipCase("no room while asked");
	bool &closed = bakery.crew->stocks[bakery.grain].closed;
	closed = false;
	bakery.Hold(bakery.grain, room);
	MovePeepIntakes(bakery.industry);
	const bool full = closed;
	bakery.Hold(bakery.grain, room / 2 + 1);
	MovePeepIntakes(bakery.industry);
	const bool over_half = closed;
	bakery.Hold(bakery.grain, room / 2);
	MovePeepIntakes(bakery.industry);
	const bool at_half = closed;
	Checks checks;
	checks.Expect(full && over_half && !at_half, fmt::format("closed {} at its room, {} past half, {} at half", full, over_half, at_half));
	return checks.Result();
}

/** C27: a product's capacity splits the limit evenly over every input, which holds only while each input of a plant feeds each product another input feeds. */
CaseResult CaseC27()
{
	Checks checks;
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		const IndustrySpec *spec = GetIndustrySpec(type);
		if (!spec->enabled || IsPeepStoreType(type) || IsPeepPlatformType(type) || IsPeepFishFarmType(type)) continue;
		for (size_t slot = 0; slot < std::size(spec->produced_cargo); slot++) {
			if (!IsValidCargoType(spec->produced_cargo[slot])) continue;
			size_t inputs = 0;
			size_t feeding = 0;
			for (size_t input = 0; input < std::size(spec->accepts_cargo); input++) {
				if (!IsValidCargoType(spec->accepts_cargo[input])) continue;
				inputs++;
				if (spec->input_cargo_multiplier[input][slot] > 0) feeding++;
			}
			checks.Expect(feeding == 0 || feeding == inputs, fmt::format("type {} makes {} from {} of its {} inputs", type, CargoSpec::Get(spec->produced_cargo[slot])->label.AsString(), feeding, inputs));
		}
	}
	return checks.Result();
}

/* B: a by-product follows its main product and never leads it (docs/design/slop.md). */

/** The hours of a peep day. */
constexpr uint DAY_HOURS = PEEP_TICKS_PER_DAY / PEEP_TICKS_PER_HOUR;

/** What each product of @p plant comes to over a peep day at full crew, the inputs in @p held topped up to as many units each hour and the rest empty. */
std::vector<uint64_t> WorkDay(Founded &plant, std::span<const std::pair<size_t, uint>> held)
{
	const auto produced = plant.industry->Produced();
	std::vector<uint64_t> made(produced.size());
	plant.crew->output = PEEP_OUTPUT_ONE;
	for (size_t input = 0; input < plant.crew->stocks.size(); input++) plant.Hold(input, 0);
	for (Industry::ProducedCargo &p : produced) p.waiting = 0;
	for (uint hour = 0; hour < DAY_HOURS; hour++) {
		for (const auto &[input, units] : held) plant.Hold(input, units);
		MakePeepIndustryGoods(plant.industry);
		for (size_t slot = 0; slot < produced.size(); slot++) made[slot] += std::exchange(produced[slot].waiting, 0);
	}
	return made;
}

/** Whether @p amount is @p expected give or take 2 units, since a day ends with part of a unit not yet counted. */
bool NearUnits(uint64_t amount, uint64_t expected)
{
	return amount <= expected + 2 && expected <= amount + 2;
}

/** The bakery of the B rows, with the slop it has left over. */
struct SlopBakery : Bakery {
	size_t slop = 0;
	uint64_t limit = 0; ///< The bread it makes a peep day at its size limit, in #OUTPUT_PART_BITS parts.

	SlopBakery()
	{
		if (!this->Ready()) return;
		const auto slop = SlotOf(this->industry, "SLOP");
		const std::optional<uint64_t> capacity = PeepProductKeyFigures(this->industry, *this->crew, this->bread).capacity;
		if (!slop.has_value() || !capacity.has_value()) {
			this->crew = nullptr;
			this->why = "bakery makes no slop or has no size limit";
			return;
		}
		this->slop = *slop;
		this->limit = *capacity;
	}

	/** A day's bread and slop with grain always in stock. */
	std::pair<uint64_t, uint64_t> Day()
	{
		const std::pair<size_t, uint> held{this->grain, static_cast<uint>(LeastRoom("GRAI"))};
		const std::vector<uint64_t> made = WorkDay(*this, std::span(&held, 1));
		return {made[this->bread], made[this->slop]};
	}
};

CaseResult CaseB1()
{
	SlopBakery bakery;
	if (!bakery.Ready()) return SkipCase(bakery.why);
	bakery.Ask(bakery.bread, TenthsAsUnits("BRED", 20) * ONE);
	bakery.Ask(bakery.slop, 0, 0);
	const PeepStockPlanView without = bakery.Plan(bakery.grain);
	bakery.Ask(bakery.slop, TenthsAsUnits("SLOP", 20) * ONE);
	const PeepStockPlanView with = bakery.Plan(bakery.grain);
	Checks checks;
	checks.Note(fmt::format("grain flow {:.2f} t", PaceTonnes("GRAI", with.flow)));
	checks.Expect(with.flow > 0 && with.flow == without.flow && with.room == without.room && with.need == without.need,
			fmt::format("slop asked moved the grain flow from {:.2f} to {:.2f} t", PaceTonnes("GRAI", without.flow), PaceTonnes("GRAI", with.flow)));
	return checks.Result();
}

CaseResult CaseB2()
{
	SlopBakery bakery;
	if (!bakery.Ready()) return SkipCase(bakery.why);
	bakery.Ask(bakery.bread, 0, 3, PeepBuyerKind::Stores);
	bakery.Ask(bakery.slop, TenthsAsUnits("SLOP", 10) * ONE);
	const auto [bread, slop] = bakery.Day();
	const PeepStockPlanView plan = bakery.Plan(bakery.grain);
	MovePeepIntakes(bakery.industry);
	const std::string clause = GrainClause(bakery);
	Checks checks;
	checks.Expect(plan.flow == 0 && plan.need == 0 && plan.room == 0, fmt::format("flow {} need {} room {} with only slop asked", plan.flow, plan.need, plan.room));
	checks.Expect(bakery.crew->stocks[bakery.grain].closed, "intake open with only slop asked");
	checks.Expect(bread == 0 && slop == 0, fmt::format("made {} bread and {} slop nobody needed the bread of", bread, slop));
	checks.Expect(clause.find("3 stores are supplied") != std::string::npos, fmt::format("line ends '{}'", clause));
	return checks.Result();
}

CaseResult CaseB3()
{
	SlopBakery bakery;
	if (!bakery.Ready()) return SkipCase(bakery.why);
	const uint64_t half = bakery.limit / 2;
	bakery.Ask(bakery.bread, half);
	bakery.Ask(bakery.slop, bakery.limit);
	const auto [bread, slop] = bakery.Day();
	Checks checks;
	checks.Note(fmt::format("{} bread and {} slop of {:.1f} asked", bread, slop, Units(half)));
	checks.Expect(NearUnits(bread, half / ONE), "bread not the half its buyers asked");
	checks.Expect(NearUnits(slop, half / ONE / 4), "slop not a quarter of the bread");
	return checks.Result();
}

CaseResult CaseB4()
{
	SlopBakery bakery;
	if (!bakery.Ready()) return SkipCase(bakery.why);
	Checks checks;
	for (const PeepLinkState state : {PeepLinkState::NoStop, PeepLinkState::NoBuyer, PeepLinkState::NoNeed}) {
		bakery.Ask(bakery.bread, bakery.limit);
		bakery.Ask(bakery.slop, 0, 0);
		bakery.crew->linked[bakery.slop].state = state;
		const auto [bread, slop] = bakery.Day();
		checks.Expect(NearUnits(bread, bakery.limit / ONE) && NearUnits(slop, bakery.limit / ONE / 4),
				fmt::format("slop state {}: {} bread and {} slop of {:.1f} asked", to_underlying(state), bread, slop, Units(bakery.limit)));
	}
	/* The same crew behind a main product and a by-product, each with no buyer, then each asked less than it makes. */
	for (const uint64_t need : {uint64_t{0}, ONE}) {
		Scene scene;
		scene.Supplier(4 * ONE, 4 * ONE, 4 * ONE, {{1, 1}});
		scene.Supplier(4 * ONE, 4 * ONE, 4 * ONE, {{2, 1}});
		scene.survey.suppliers[1].byproduct = true;
		if (need > 0) scene.Taker(1, 2, need);
		if (need > 0) scene.Taker(2, 2, need);
		const std::vector<PeepLinkRate> links = SplitPeepLinkedNeed(scene.survey);
		checks.Expect(links[0].held_back && !links[1].held_back, fmt::format("need {}: main held back {}, by-product held back {}", Units(need), links[0].held_back, links[1].held_back));
	}
	return checks.Result();
}

CaseResult CaseB5()
{
	Founded dairy(PlantType({"MILK", "BEAN"}, "DAIR"));
	if (!dairy.Ready()) return SkipCase(dairy.why);
	const auto slop_slot = SlotOf(dairy.industry, "SLOP");
	if (!slop_slot.has_value()) return SkipCase("the dairy makes no slop");
	const size_t dairy_slot = *SlotOf(dairy.industry, "DAIR");
	const size_t milk = *InputOf(dairy.industry, "MILK");
	const size_t beans = *InputOf(dairy.industry, "BEAN");
	const std::optional<uint64_t> limit = PeepProductKeyFigures(dairy.industry, *dairy.crew, dairy_slot).capacity;
	if (!limit.has_value()) return SkipCase("the dairy has no size limit");
	dairy.Ask(dairy_slot, *limit);
	dairy.Ask(*slop_slot, 0, 0);
	const uint full = static_cast<uint>(LeastRoom("MILK"));
	const std::array<std::pair<size_t, uint>, 2> both = {{{milk, full}, {beans, full}}};
	const std::span<const std::pair<size_t, uint>> inputs = both;
	Checks checks;
	for (const auto &[name, held] : {std::pair<std::string_view, std::span<const std::pair<size_t, uint>>>{"milk", inputs.first(1)}, {"beans", inputs.last(1)}, {"both", inputs}}) {
		const std::vector<uint64_t> made = WorkDay(dairy, held);
		checks.Note(fmt::format("{}: {} dairy {} slop,", name, made[dairy_slot], made[*slop_slot]));
		checks.Expect(made[dairy_slot] > 0 && NearUnits(made[*slop_slot], made[dairy_slot] / 4), fmt::format("{} slop not a quarter", name));
	}
	return checks.Result();
}

CaseResult CaseB6()
{
	SlopBakery bakery;
	if (!bakery.Ready()) return SkipCase(bakery.why);
	const uint64_t asked = TenthsAsUnits("BRED", 10) * ONE;
	bakery.Ask(bakery.bread, asked);
	const PeepProductFigures figures = PeepProductKeyFigures(bakery.industry, *bakery.crew, bakery.slop);
	const uint64_t slop = figures.capacity.value_or(0);
	Checks checks;
	checks.Expect(figures.byproduct, "slop is no by-product");
	checks.Expect(Near(slop, asked / 4), fmt::format("slop counts for {:.2f} units beside {:.2f} of bread asked", Units(slop), Units(asked)));
	/* Grain for far more bread in reach: the key pass holds the slop to its capacity. */
	Scene scene;
	const size_t grain = scene.Supplier(60 * ONE, 60 * ONE, 60 * ONE, {{1, 1}});
	const size_t plant = scene.Plant(slop, {64}, {60 * ONE}, true, {{2, 2}});
	scene.Taker(1, 3, 60 * ONE, scene.IdOf(plant), 0);
	SplitPeepLinkedNeed(scene.survey);
	checks.Expect(scene.survey.suppliers[grain].key == 60 * ONE && scene.survey.suppliers[plant].key == slop, fmt::format("slop's key is {:.2f} units", Units(scene.survey.suppliers[plant].key)));
	return checks.Result();
}

/** The flows of grain and slop at a bugo farm asked 2.4 t of bugos, which takes 4 t of feed, with @p grain and @p slop tenths of a tonne a day delivered lately. */
CaseResult FeedSplit(uint64_t grain, uint64_t slop, uint64_t want_grain, uint64_t want_slop)
{
	Founded farm(PlantType({"GRAI", "SLOP"}, "BUGS"));
	if (!farm.Ready()) return SkipCase(farm.why);
	const size_t grain_input = *InputOf(farm.industry, "GRAI");
	const size_t slop_input = *InputOf(farm.industry, "SLOP");
	farm.Ask(*SlotOf(farm.industry, "BUGS"), TenthsAsUnits("BUGS", 24) * ONE);
	farm.Delivered(grain_input, TenthsAsUnits("GRAI", grain));
	farm.Delivered(slop_input, TenthsAsUnits("SLOP", slop));
	const double grain_tonnes = PaceTonnes("GRAI", farm.Plan(grain_input).flow);
	const double slop_tonnes = PaceTonnes("SLOP", farm.Plan(slop_input).flow);
	const auto near = [](double tonnes, uint64_t tenths) { return std::abs(tonnes - tenths / 10.0) < 0.1; };
	Checks checks;
	checks.Note(fmt::format("grain {:.2f} t, slop {:.2f} t", grain_tonnes, slop_tonnes));
	checks.Expect(!PeepMainInput(farm.industry).has_value(), "the bugo farm waits for one input");
	checks.Expect(near(grain_tonnes, want_grain) && near(slop_tonnes, want_slop), fmt::format("not {:.1f} and {:.1f} t", want_grain / 10.0, want_slop / 10.0));
	return checks.Result();
}

/** A fish farm of #RATE asked half the fish it can make, with its feeds and what they weigh a peep day. */
struct SlopFishFarm : Founded {
	/** A grown farm, since founding draws a small random rate at which a tenth of a tonne is too much of a day's feed to check a share by. */
	static constexpr uint8_t RATE = 160;
	uint8_t founded_rate = 0;
	size_t grain = 0;
	size_t slop = 0;
	size_t fish = 0;
	uint64_t key = 0;
	double fish_tonnes = 0;

	SlopFishFarm() : Founded(FirstType(IsPeepFishFarmType))
	{
		if (!this->Founded::Ready()) return;
		const auto grain_input = InputOf(this->industry, "GRAI");
		const auto slop_input = InputOf(this->industry, "SLOP");
		const auto fish_slot = SlotOf(this->industry, "FISH");
		if (!grain_input.has_value() || !slop_input.has_value() || !fish_slot.has_value()) {
			this->why = "the fish farm takes no grain or slop, or makes no fish";
			this->crew = nullptr;
			return;
		}
		this->grain = *grain_input;
		this->slop = *slop_input;
		this->fish = *fish_slot;
		this->founded_rate = std::exchange(this->industry->Produced()[this->fish].rate, RATE);
		this->crew->output = PEEP_OUTPUT_ONE;
		this->key = PeepProductKeyFigures(this->industry, *this->crew, this->fish).key;
		this->Ask(this->fish, this->key / 2);
		this->fish_tonnes = Units(this->key / 2) / CargoSpec::Get(CargoOfLabel("FISH"))->UnitsPerBaseUnit();
		this->Delivered(this->grain, 0);
		this->Delivered(this->slop, 0);
	}

	~SlopFishFarm()
	{
		if (this->Ready()) this->industry->Produced()[this->fish].rate = this->founded_rate;
	}

	/** Tonnes of feed the fish asked eat a peep day. */
	double Feed() const
	{
		return this->fish_tonnes * 1.2;
	}

	/**
	 * Tonnes of grain and of slop the pens eat over a peep day with @p grain_held and @p slop_held units in stock at its start and @p slop_hourly units of slop
	 * brought each hour, and units of fish made.
	 */
	std::tuple<double, double, uint64_t> Day(uint grain_held, uint slop_held, uint slop_hourly = 0)
	{
		for (PeepStock &stock : this->crew->stocks) stock.carry = 0;
		this->crew->output_carry[this->fish] = 0;
		this->Hold(this->grain, grain_held);
		this->Hold(this->slop, slop_held);
		Industry::ProducedCargo &p = this->industry->Produced()[this->fish];
		const uint16_t waiting = std::exchange(p.waiting, 0);
		for (uint hour = 0; hour < DAY_HOURS; hour++) {
			this->Hold(this->slop, this->industry->Accepted()[this->slop].waiting + slop_hourly);
			MakePeepIndustryGoods(this->industry);
		}
		const uint64_t made = std::exchange(p.waiting, waiting);
		const auto eaten = [&](size_t input, uint held, std::string_view label) {
			return static_cast<double>(held - this->industry->Accepted()[input].waiting) / CargoSpec::Get(CargoOfLabel(label))->UnitsPerBaseUnit();
		};
		return {eaten(this->grain, grain_held, "GRAI"), eaten(this->slop, slop_held + slop_hourly * DAY_HOURS, "SLOP"), made};
	}
};

/** The feed a fish farm asks with @p slop_percent of its feed delivered as slop lately, as percents of the feed. */
CaseResult FishFeedSplit(uint64_t slop_percent, double want_grain, double want_slop)
{
	SlopFishFarm farm;
	if (!farm.Ready()) return SkipCase(farm.why);
	const double feed = farm.Feed();
	farm.Delivered(farm.slop, TenthsAsUnits("SLOP", static_cast<uint64_t>(feed * 10 * slop_percent / 100)));
	const double grain = PaceTonnes("GRAI", farm.Plan(farm.grain).flow) * 100 / feed;
	const double slop = PaceTonnes("SLOP", farm.Plan(farm.slop).flow) * 100 / feed;
	const auto near = [](double percent, double want) { return std::abs(percent - want) < 1.5; };
	Checks checks;
	checks.Note(fmt::format("{:.2f} t of feed, grain {:.1f}%, slop {:.1f}%", feed, grain, slop));
	checks.Expect(!PeepMainInput(farm.industry).has_value(), "the fish farm waits for one feed");
	checks.Expect(near(grain, want_grain) && near(slop, want_slop), fmt::format("not {:.0f}% and {:.0f}%", want_grain, want_slop));
	return checks.Result();
}

CaseResult CaseB16()
{
	SlopFishFarm farm;
	if (!farm.Ready()) return SkipCase(farm.why);
	const double feed = farm.Feed();
	const uint stock = static_cast<uint>(TenthsAsUnits("GRAI", static_cast<uint64_t>(feed * 20)));
	/* A unit of each feed and a part of one can be in its carry at the day's end. */
	const auto near = [](double eaten, double want) { return std::abs(eaten - want) < 0.25; };
	Checks checks;
	const auto [grain_only, no_slop, fish_on_grain] = farm.Day(stock, 0);
	const auto [no_grain, slop_only, fish_on_slop] = farm.Day(0, stock);
	const auto [grain_both, slop_both, fish_on_both] = farm.Day(stock, stock);
	checks.Note(fmt::format("{:.1f} t of feed: grain {:.1f}, slop {:.1f}, both {:.1f} and {:.1f}", feed, grain_only, slop_only, grain_both, slop_both));
	checks.Expect(near(grain_only, feed) && near(slop_only, feed), "one feed alone does not feed the pens");
	checks.Expect(near(grain_both, feed / 2) && near(slop_both, feed / 2), "the two feeds do not share the burn");
	checks.Expect(fish_on_grain == fish_on_slop && fish_on_grain == fish_on_both, fmt::format("fish {} on grain, {} on slop, {} on both", fish_on_grain, fish_on_slop, fish_on_both));
	/* Slop runs out part way, or comes in hourly drops smaller than its share, so grain makes up what it lacks. */
	const auto [grain_after, slop_gone, fish_after] = farm.Day(stock, stock / 20);
	checks.Expect(slop_gone > 0 && near(grain_after + slop_gone, feed), fmt::format("ate {:.2f} t when slop ran out", grain_after + slop_gone));
	const auto [grain_rest, slop_drops, fish_on_drops] = farm.Day(stock, 0, 1);
	checks.Note(fmt::format("slop in drops {:.1f} and {:.1f}", grain_rest, slop_drops));
	checks.Expect(slop_drops > 0 && near(grain_rest + slop_drops, feed), fmt::format("ate {:.2f} t with slop in hourly drops", grain_rest + slop_drops));
	checks.Expect(fish_after == fish_on_both && fish_on_drops == fish_on_both, "fewer fish when slop ran out");
	return checks.Result();
}

CaseResult CaseB17()
{
	SlopFishFarm farm;
	if (!farm.Ready()) return SkipCase(farm.why);
	farm.Ask(farm.fish, farm.key);
	const uint stock = static_cast<uint>(TenthsAsUnits("GRAI", static_cast<uint64_t>(farm.Feed() * 40)));
	const uint64_t on_slop = std::get<2>(farm.Day(0, stock));
	const uint64_t on_none = std::get<2>(farm.Day(0, 0));
	Checks checks;
	checks.Note(fmt::format("{} fish on slop, {} on nothing", on_slop, on_none));
	checks.Expect(NearUnits(on_slop, farm.key / ONE), fmt::format("not the {} the crew can make on slop", farm.key / ONE));
	checks.Expect(NearUnits(on_none * 2, on_slop), "not half with neither feed");
	return checks.Result();
}

CaseResult CaseB9()
{
	SlopBakery bakery;
	if (!bakery.Ready()) return SkipCase(bakery.why);
	for (PeepLinkRate &link : bakery.crew->linked) link = {};
	const uint64_t slop_key = PeepProductKeyFigures(bakery.industry, *bakery.crew, bakery.slop).capacity.value_or(ONE);
	const auto [bread, slop] = bakery.Day();
	Checks checks;
	checks.Expect(NearUnits(bread, bakery.limit / ONE), fmt::format("made {} bread before the first rate pass, not {:.1f}", bread, Units(bakery.limit)));
	checks.Expect(slop_key == 0, fmt::format("slop counts for {:.2f} units before the first rate pass", Units(slop_key)));
	return checks.Result();
}

CaseResult CaseB10()
{
	if (!IsValidCargoType(GetCargoTypeByLabel(CargoLabel{"SLOP"}))) return SkipCase("the industry set has no slop");
	Checks checks;
	for (const CargoSpec *spec : CargoSpec::Iterate()) {
		const std::string label = spec->label.AsString();
		const bool byproduct = IsPeepByproduct(spec->Index());
		checks.Expect(byproduct == (label == "SLOP"), fmt::format("{} by-product {}", label, byproduct));
	}
	return checks.Result();
}

CaseResult CaseB11()
{
	SlopBakery bakery;
	if (!bakery.Ready()) return SkipCase(bakery.why);
	bakery.crew->output = PEEP_OUTPUT_ONE;
	bakery.Hold(bakery.grain, static_cast<uint>(LeastRoom("GRAI")));
	const uint cap = PeepStoreCap(bakery.industry, bakery.slop);
	Checks checks;
	checks.Expect(NearUnits(cap, 2 * bakery.limit / ONE / 4), fmt::format("the plant keeps {} units of slop, not two days of it", cap));
	bakery.Ask(bakery.bread, bakery.limit);
	bakery.Ask(bakery.slop, 0, 0);
	bakery.industry->Produced()[bakery.slop].stored = static_cast<uint16_t>(cap);
	const auto [bread, slop] = bakery.Day();
	checks.Expect(NearUnits(bread, bakery.limit / ONE) && NearUnits(slop, bakery.limit / ONE / 4),
			fmt::format("made {} bread and {} slop behind a full slop store, of {:.1f} asked", bread, slop, Units(bakery.limit)));
	return checks.Result();
}

CaseResult CaseB13()
{
	const CargoType beans = GetCargoTypeByLabel(CargoLabel{"BEAN"});
	const CargoType slop = GetCargoTypeByLabel(CargoLabel{"SLOP"});
	if (!IsValidCargoType(beans) || !IsValidCargoType(slop)) return SkipCase("the industry set has no beans or no slop");
	Checks checks;
	uint carriers = 0;
	for (const Engine *engine : Engine::Iterate()) {
		const CargoTypes refits = engine->info.refit_mask;
		if (!engine->info.climates.Test(_settings_game.game_creation.landscape) || !refits.Test(beans)) continue;
		carriers++;
		checks.Expect(refits.Test(slop), fmt::format("engine {} carries beans and no slop", engine->index.base()));
	}
	checks.Note(fmt::format("{} models carry both", carriers));
	checks.Expect(carriers > 0, "no model carries beans");
	return checks.Result();
}

struct DemandCase {
	std::string_view name;
	CaseResult (*fn)();
};

constexpr DemandCase DEMAND_CASES[] = {
	{"S1", CaseS1}, {"S2", CaseS2}, {"S3", CaseS3}, {"S4", CaseS4}, {"S5", CaseS5}, {"S6", CaseS6}, {"S7", CaseS7}, {"S8", CaseS8}, {"S9", CaseS9},
	{"S10", CaseS10}, {"S11", CaseS11},
	{"S12", [] { return SkipCase("needs a depot between two stops of one network"); }},
	{"S13", CaseS13}, {"S14", CaseS14}, {"S15", CaseS15},
	{"S16", [] { return SkipCase("peeps_reach test S16, on real stops"); }},
	{"S17", CaseS17}, {"S18", CaseS18},
	{"S19", [] { return SkipCase("peeps_reach test S19, on real stops"); }},
	{"S20", CaseS20}, {"S21", CaseS21}, {"S22", CaseS22}, {"S23", CaseS23}, {"S24", CaseS24}, {"S25", CaseS25}, {"S26", CaseS26}, {"S27", CaseS27},
	{"S28", CaseS28}, {"S29", CaseS29}, {"S30", CaseS30}, {"S31", CaseS31}, {"S32", CaseS32}, {"S33", CaseS33},
	{"C1", CaseC1}, {"C2", CaseC2}, {"C3", CaseC3}, {"C3b", CaseC3b}, {"C4", CaseC4}, {"C5", CaseC5}, {"C6", CaseC6}, {"C7", CaseC7}, {"C8", CaseC8},
	{"C9", CaseC9},
	{"C10", CaseC10},
	{"C11", CaseC11}, {"C12", CaseC12},
	{"C13", [] { return SkipCase("needs a peep day to close"); }},
	{"C14", CaseC14}, {"C15", CaseC15}, {"C16", CaseC16}, {"C17", CaseC17}, {"C18", CaseC18},
	{"C19", [] { return SkipCase("kitchens keep their foods' 3 days, C16"); }},
	{"C20", CaseC20}, {"C20b", CaseC20b}, {"C21", CaseC21}, {"C22", CaseC22},
	{"C23", [] { return SkipCase("regress.sh sync: asked and buyers feed the digest"); }},
	{"C24", CaseC24}, {"C25", CaseC25},
	{"C25b", [] { return SkipCase("the fish farm scene's window, its intake open within the peep hour"); }},
	{"C26", [] { return SkipCase("needs a peep day of work"); }},
	{"C27", CaseC27},
	{"C29", CaseC29}, {"C30", CaseC30},
	{"C32", CaseC32},
	{"B1", CaseB1}, {"B2", CaseB2}, {"B3", CaseB3}, {"B4", CaseB4}, {"B5", CaseB5}, {"B6", CaseB6},
	{"B7", [] { return FeedSplit(0, 15, 25, 40); }},
	{"B7b", [] { return FeedSplit(0, 30, 20, 40); }},
	{"B8", [] { return FeedSplit(40, 0, 40, 20); }},
	{"B9", CaseB9}, {"B10", CaseB10}, {"B11", CaseB11},
	{"B11b", [] { return SkipCase("needs a stop whose trucks stay away"); }},
	{"B12", [] { return SkipCase("needs a save from before slop"); }},
	{"B13", CaseB13},
	{"B14", [] { return FishFeedSplit(30, 70, 100); }},
	{"B15", [] { return FishFeedSplit(75, 50, 100); }},
	{"B16", CaseB16}, {"B17", CaseB17},
};

void RunDemandCases(std::string_view only)
{
	AutoRestoreBackup per_town(_settings_game.economy.multiple_industry_per_town, true);
	static constexpr std::string_view STATES[] = {"ok", "FAIL", "skip"};
	uint failed = 0;
	uint skipped = 0;
	uint run = 0;
	for (const DemandCase &row : DEMAND_CASES) {
		if (!only.empty() && row.name != only) continue;
		const CaseResult result = row.fn();
		run++;
		if (result.state == CaseState::Fail) failed++;
		if (result.state == CaseState::Skip) skipped++;
		const TextColour colour = result.state == CaseState::Fail ? CC_ERROR : (result.state == CaseState::Skip ? CC_WARNING : CC_INFO);
		IConsolePrint(colour, "demand,{},{},{}", row.name, STATES[to_underlying(result.state)], result.detail);
	}
	IConsolePrint(failed == 0 ? CC_INFO : CC_ERROR, "Demand tests {}: {} of {} rows failed, {} skipped", failed == 0 ? "ok" : "BROKEN", failed, run, skipped);
}

} // namespace

static bool ConPeepsDemand(std::span<std::string_view> argv)
{
	if (argv.size() < 2 || argv[1] != "test") {
		IConsolePrint(CC_HELP, "Demand rule tests. Usage: 'peeps_demand test [row]' runs each row of the demand rule blueprint, or the one named: S rows split made-up surveys, "
				"C and B rows found industries on the map, set what they hold and are asked, read their stock plans and take them down.");
		return true;
	}
	RunDemandCases(argv.size() > 2 ? argv[2] : std::string_view{});
	return true;
}

void RegisterPeepDemandCommands()
{
	IConsole::CmdRegister("peeps_demand", ConPeepsDemand, ConHookPeepsTest);
}
