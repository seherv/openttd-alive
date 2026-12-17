/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_linked.h The takers and suppliers the linked rate pass reads, shared with the console that prints them. */

#ifndef PEEP_LINKED_H
#define PEEP_LINKED_H

#include "peep_world.h"
#include "../linkgraph/linkgraph_type.h"
#include "../3rdparty/cpp-btree/btree_map.h"
#include "../3rdparty/cpp-btree/btree_set.h"

#include <functional>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

/** What a taker in the survey is (DESIGN.md Where a need goes, Survey listing). */
enum class PeepTakerType : uint8_t {
	Input,  ///< An industry input.
	Tank,   ///< A company fuel tank, by its tile.
	Credit, ///< A company power credit, by its power station and company.
};

/** A taker's identity: its type, industry, input, tank tile and company. */
using PeepTakerKey = std::tuple<PeepTakerType, IndustryID, size_t, TileIndex, CompanyID>;

/** One taker of a cargo, listed once whatever its networks. Amounts count 65536ths of a unit a peep day. */
struct PeepLinkedTaker {
	PeepTakerType type = PeepTakerType::Input;
	IndustryID industry = IndustryID::Invalid(); ///< The industry, or a credit's power station.
	size_t input = 0;                            ///< An industry's input slot.
	TileIndex tank = INVALID_TILE;               ///< A tank's tile.
	CompanyID company = CompanyID::Invalid();    ///< A credit's company.
	PeepBuyerKind kind = PeepBuyerKind::Factories;
	uint64_t need = 0;                                       ///< Its whole need.
	std::vector<std::pair<LinkGraphID, StationID>> stops{};  ///< Where it takes the cargo, by network then stop.
	std::vector<size_t> suppliers{};                         ///< The suppliers that can serve it, in the survey's order, set by the split.
};

/** One product of one industry with a crew, and the networks its stops are in. Amounts count 65536ths of a unit a peep day. */
struct PeepLinkedSupplier {
	IndustryID industry;
	size_t slot;
	uint64_t can_make;                                      ///< With the stock it holds now, which the rate splits by.
	uint64_t capacity = 0;                                  ///< The most it makes at its size limit or full crew.
	uint64_t key = 0;                                       ///< What it can make from the supply reaching it, which tier 1 splits by.
	bool from_stock = false;                                ///< A plant, whose key the key pass sets from its suppliers' keys.
	bool limited = true;                                    ///< Its capacity holds, or for a plant with no size limit follows its key.
	bool byproduct = false;                                 ///< Left over as its plant makes its main products, so it is never held back.
	bool any_stop = false;                                  ///< Whether any stop takes the product.
	std::vector<uint16_t> ratios{};                         ///< A plant's ratio from each input into the product, in 256ths.
	std::optional<size_t> main_input{};                     ///< A plant's main input, which its other inputs wait for.
	std::vector<uint64_t> input_capacity{};                 ///< What a plant works of each input at its size limit, which its suppliers' keys split by.
	std::vector<LinkGraphID> networks{};                    ///< In index order, without repeats.
	std::vector<std::pair<LinkGraphID, StationID>> stops{}; ///< The stops it feeds that are in a network, by network then station.
};

struct PeepLinkedNetworks {
	btree::btree_set<LinkGraphID> houses;      ///< Networks where houses at a stop take the cargo, so their suppliers are asked all they can make.
	std::vector<PeepLinkedTaker> takers;       ///< By #PeepTakerKey.
	std::vector<PeepLinkedSupplier> suppliers; ///< By industry, then slot.
	uint rounds = 0;                           ///< Rounds the key pass ran.
	bool settled = true;                       ///< The key pass ended with no key changing, not at its last round.
};

PeepLinkedNetworks PeepLinkedSurvey();
/** Run the key pass and split each taker group's need, as the rate pass does once the survey lists every taker and supplier. One rate per supplier, in its order. */
std::vector<PeepLinkRate> SplitPeepLinkedNeed(PeepLinkedNetworks &survey);

/**
 * The coal pools of @p survey after its key pass, and the pools each power station draws on. A pool holds one coal supplier's key, less what credits
 * and other takers that make nothing take from it first (DESIGN.md Where a need goes, Coal pools). @p is_power_input tells a power station's coal input.
 */
PeepCoalPools PeepCoalPoolsOf(const PeepLinkedNetworks &survey, const std::function<bool(IndustryID, size_t)> &is_power_input);

#endif /* PEEP_LINKED_H */
