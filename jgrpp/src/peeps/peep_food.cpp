/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_food.cpp Store shelves. Groceries and their food (DESIGN.md Needs loop): the shelves deliveries to a grocery industry fill, the intake a full shelf closes,
 * the food shoppers take home, and the search for a grocery with food in reach. The stores with no shopping trip yet (DESIGN.md Demand model) keep a shelf
 * per ware on the same rules, which the residents past the founding size drain at each town's home step. A builders' yard keeps its materials the same way,
 * which only its town's building sites take (peep_site.cpp).
 */

#include "../stdafx.h"
#include "peep_crewboat.h"
#include "peep_internal.h"
#include "peep_walkpair.h"
#include "../cargotype.h"
#include "../industry.h"
#include "../station_base.h"
#include "../station_func.h"
#include "../town.h"
#include "../viewport_func.h"
#include "../window_func.h"

#include <algorithm>
#include <numeric>

#include "../safeguards.h"

/** Each peep day moves a shelf's recent sales a quarter of the way to that day's, as a factory's deliveries do. */
static constexpr uint STORE_AVERAGE_SHIFT = 2;

/** A cargo a grocery sells and the food it is. */
struct FoodCargo {
	CargoLabel label;
	PeepFood food;
};
static constexpr std::array FOOD_CARGOS = {
	FoodCargo{CargoLabel{"BRED"}, PeepFood::Bread},
	FoodCargo{CargoLabel{"DAIR"}, PeepFood::Milk},
	FoodCargo{CargoLabel{"MEAT"}, PeepFood::Protein},
	FoodCargo{CargoLabel{"EGGS"}, PeepFood::Protein},
	FoodCargo{CargoLabel{"BUGS"}, PeepFood::Protein},
	FoodCargo{CargoLabel{"FISH"}, PeepFood::Protein},
	FoodCargo{CargoLabel{"VEG_"}, PeepFood::Vegetables},
};
/** Grams, or millilitres of milk, of each food a resident eats a peep day, as in a real day (DESIGN.md Demand model, Use per head). */
static constexpr std::array<uint32_t, PEEP_FOODS> FOOD_GRAMS_PER_HEAD = {250, 300, 200, 400};

/** A cargo a store with no shopping trip yet sells, the store kind that keeps it, and what a resident uses a peep day, or a building material and what a home takes per person. */
struct WareCargo {
	CargoLabel label;
	PeepStoreKind kind;
	uint32_t grams_per_head; ///< Grams, or millilitres of fuel, a peep day (DESIGN.md Demand model, Use per head). For a material, grams per person a new home holds.
};
/** In #PeepWare order. */
static constexpr std::array<WareCargo, PEEP_WARES> WARE_CARGOS = {
	WareCargo{CargoLabel{"PETR"}, PeepStoreKind::GasStation, 1000},
	WareCargo{CargoLabel{"CLTH"}, PeepStoreKind::GeneralStore, 40},
	WareCargo{CargoLabel{"FURN"}, PeepStoreKind::GeneralStore, 50},
	WareCargo{CargoLabel{"GOOD"}, PeepStoreKind::GeneralStore, 100},
	WareCargo{CargoLabel{"MEDS"}, PeepStoreKind::Hospital, 5},
	WareCargo{CargoLabel{"WOOD"}, PeepStoreKind::BuildersYard, 4'000'000},
	WareCargo{CargoLabel{"STEL"}, PeepStoreKind::BuildersYard, 1'000'000},
	WareCargo{CargoLabel{"GLAS"}, PeepStoreKind::BuildersYard, 100'000},
	WareCargo{CargoLabel{"BRED"}, PeepStoreKind::Restaurant, 250},
	WareCargo{CargoLabel{"DAIR"}, PeepStoreKind::Restaurant, 300},
	WareCargo{CargoLabel{"MEAT"}, PeepStoreKind::Restaurant, 200},
	WareCargo{CargoLabel{"EGGS"}, PeepStoreKind::Restaurant, 200},
	WareCargo{CargoLabel{"BUGS"}, PeepStoreKind::Restaurant, 200},
	WareCargo{CargoLabel{"FISH"}, PeepStoreKind::Restaurant, 200},
	WareCargo{CargoLabel{"VEG_"}, PeepStoreKind::Restaurant, 400},
};
/** The store kinds that keep shelves, so the frequent per-tile asks skip every other industry at once. */
static constexpr PeepStoreKinds SHELF_KINDS{PeepStoreKind::Grocery, PeepStoreKind::GasStation, PeepStoreKind::GeneralStore, PeepStoreKind::Hospital, PeepStoreKind::BuildersYard, PeepStoreKind::Restaurant};

/** By cargo type, the entry of #FOOD_CARGOS it is, or none. Set once the NewGRFs are loaded. */
static std::array<int8_t, NUM_CARGO> _food_cargo_index;
/** The cargo types groceries sell. */
static CargoTypes _food_cargos;
/** By cargo type, the ware it is, or #PeepWare::End. Set once the NewGRFs are loaded. */
static std::array<PeepWare, NUM_CARGO> _ware_of_cargo;
/** By cargo type, the meal ware it is at an eatery, or #PeepWare::End. Kept apart, since a grocery keeps the same cargo as food. */
static std::array<PeepWare, NUM_CARGO> _meal_ware_of_cargo;
/** The cargo type of each ware, or none when the loaded NewGRFs lack its label. */
static std::array<CargoType, PEEP_WARES> _ware_cargo;

void BuildPeepShelfCargos()
{
	_food_cargo_index.fill(-1);
	_food_cargos = {};
	for (size_t i = 0; i < FOOD_CARGOS.size(); i++) {
		const CargoType cargo = GetCargoTypeByLabel(FOOD_CARGOS[i].label);
		if (!IsValidCargoType(cargo)) continue;
		_food_cargo_index[cargo] = static_cast<int8_t>(i);
		_food_cargos.Set(cargo);
	}
	_ware_of_cargo.fill(PeepWare::End);
	_meal_ware_of_cargo.fill(PeepWare::End);
	for (uint ware = 0; ware < PEEP_WARES; ware++) {
		const CargoType cargo = GetCargoTypeByLabel(WARE_CARGOS[ware].label);
		_ware_cargo[ware] = cargo;
		if (!IsValidCargoType(cargo)) continue;
		const PeepWare kind = static_cast<PeepWare>(ware);
		(IsPeepMealWare(kind) ? _meal_ware_of_cargo : _ware_of_cargo)[cargo] = kind;
	}
}

static const FoodCargo *GetFoodCargo(CargoType cargo)
{
	if (!IsValidCargoType(cargo) || _food_cargo_index[cargo] < 0) return nullptr;
	return &FOOD_CARGOS[_food_cargo_index[cargo]];
}

bool IsPeepFoodCargo(CargoType cargo)
{
	return GetFoodCargo(cargo) != nullptr;
}

uint32_t PeepFoodGramsPerHead(PeepFood food)
{
	return FOOD_GRAMS_PER_HEAD[to_underlying(food)];
}

uint32_t PeepWareGramsPerHead(PeepWare ware)
{
	return WARE_CARGOS[to_underlying(ware)].grams_per_head;
}

/** Days of its own use a shelf of @p ware keeps: its cargo's stock days (DESIGN.md One demand rule). */
uint PeepWareDays(PeepWare ware)
{
	return PeepStockDays(_ware_cargo[to_underlying(ware)]);
}

/** Days of its own use a grocery's food shelf keeps: the most of its foods' stock days, which are all fresh. */
uint PeepFoodShelfDays()
{
	uint days = 1;
	for (const CargoType cargo : _food_cargos.IterateSetBits()) days = std::max(days, PeepStockDays(cargo));
	return days;
}

/** The ware @p cargo is at any store but an eatery, or none. A food is none, since only an eatery keeps it as a ware. */
std::optional<PeepWare> PeepWareOf(CargoType cargo)
{
	if (!IsValidCargoType(cargo) || _ware_of_cargo[cargo] == PeepWare::End) return std::nullopt;
	return _ware_of_cargo[cargo];
}

/** The meal ware @p cargo is at a café or restaurant, or none. */
std::optional<PeepWare> PeepMealWareOf(CargoType cargo)
{
	if (!IsValidCargoType(cargo) || _meal_ware_of_cargo[cargo] == PeepWare::End) return std::nullopt;
	return _meal_ware_of_cargo[cargo];
}

/** Grams, or millilitres, in a unit of @p cargo. A unit of a cargo counted in tenths is 100 kg or 100 litres. */
uint64_t GramsPerUnit(CargoType cargo)
{
	return 1'000'000 / CargoSpec::Get(cargo)->UnitsPerBaseUnit();
}

/** Parts of a resident-day, #PEEP_FOOD_DAY to one, that @p amount of @p cargo lasts at @p grams_per_head. */
static uint64_t ShelfParts(CargoType cargo, uint amount, uint32_t grams_per_head)
{
	return static_cast<uint64_t>(amount) * PEEP_FOOD_DAY * GramsPerUnit(cargo) / grams_per_head;
}

/** Whether @p cargo spoils on a store's shelf, as refrigerated food and medicine do. */
static bool IsPerishableOnShelf(CargoType cargo)
{
	return IsCargoInClass(cargo, CargoClass::Refrigerated);
}

/** Whether @p industry is a grocery, which keeps food on shelves. */
static bool IsGrocery(const Industry *industry)
{
	return PeepStoreKindsOf(industry->type).Test(PeepStoreKind::Grocery);
}

/**
 * Peep days each age of a medicine shelf spans. Medicine spoils 54 to 63 days after it came, about the 60 days of DESIGN.md Goods and clinic trips. It counts its
 * age in the same #PEEP_SHELF_DAYS slots as food, so the save format stays as it was.
 */
static constexpr uint MEDICINE_AGE_DAYS = 9;

std::vector<std::string> PeepShelfDayBreaks()
{
	std::vector<std::string> breaks;
	if (PeepFoodShelfDays() > PEEP_SHELF_DAYS) breaks.push_back(fmt::format("food shelves: {} stock days past the spoil age {}", PeepFoodShelfDays(), PEEP_SHELF_DAYS));
	for (uint8_t ware = 0; ware < PEEP_WARES; ware++) {
		const CargoType cargo = _ware_cargo[ware];
		if (!IsValidCargoType(cargo) || !IsPerishableOnShelf(cargo)) continue;
		const uint age = static_cast<PeepWare>(ware) == PeepWare::Medicine ? PEEP_SHELF_DAYS * MEDICINE_AGE_DAYS : PEEP_SHELF_DAYS;
		const uint days = PeepWareDays(static_cast<PeepWare>(ware));
		if (days > age) breaks.push_back(fmt::format("ware {} shelves: {} stock days past the spoil age {}", ware, days, age));
	}
	return breaks;
}

/** Whether a store of type @p type is a café or restaurant, which keeps its menu's foods as meal wares. The village shop is a grocery and serves meals off its food shelves. */
static bool IsEatery(IndustryType type)
{
	const PeepStoreKinds kinds = PeepStoreKindsOf(type);
	return kinds.Test(PeepStoreKind::Restaurant) && !kinds.Test(PeepStoreKind::Grocery);
}

/** Whether a store of type @p type is a restaurant, whose kitchen takes every food and whose menu is three of them (DESIGN.md Restaurants as attractions). */
static bool IsRestaurant(IndustryType type)
{
	return IsEatery(type) && PeepStoreFills(type, {PeepStoreKind::Restaurant, PeepStoreLook::City});
}

bool PeepStorePicksShelf(IndustryType type)
{
	return IsEatery(type) && !IsRestaurant(type);
}

/** Whether stores of @p type take @p a and @p b for one shelf, as a grocery or café does any protein. A restaurant keeps a shelf for each food. */
bool PeepShareShelf(IndustryType type, CargoType a, CargoType b)
{
	const FoodCargo *food_a = GetFoodCargo(a);
	const FoodCargo *food_b = GetFoodCargo(b);
	return food_a != nullptr && food_b != nullptr && food_a->food == food_b->food && !IsRestaurant(type);
}

/** An eatery's menu is the first #PEEP_MEAL_FOODS cargos it accepts, as #PickPeepEateryMenu orders them. */
bool IsPeepKitchenWare(const Industry *industry, PeepWare ware)
{
	if (!IsPeepMealWare(ware)) return false;
	return industry->GetCargoAcceptedIndex(_ware_cargo[to_underlying(ware)]) >= static_cast<int>(PEEP_MEAL_FOODS);
}

bool IsPeepKitchenShelf(TileIndex tile, PeepWare ware)
{
	return IsPeepMealWare(ware) && IsPeepKitchenWare(Industry::GetByTile(tile), ware);
}

/** Whether diners or shoppers look for the shelf of @p ware at @p industry, so it is listed in #PeepWorld::errand_shelves. A kitchen food feeds no meal. */
static bool IsErrandShelf(const Industry *industry, PeepWare ware)
{
	return IsPeepErrandWare(ware) && !IsPeepKitchenWare(industry, ware);
}

/** Tiles from a town's centre within which an industry making a food makes it local to the town's eateries. */
static constexpr uint LOCAL_FOOD_TILES = 48;
/** How many times a local food weighs against one made further when an eatery picks its menu. */
static constexpr uint LOCAL_FOOD_WEIGHT = 4;

/** The meal wares of the foods some industry within #LOCAL_FOOD_TILES of @p town's centre makes. */
PeepWares PeepLocalMealFoods(const Town *town)
{
	PeepWares local{};
	for (const Industry *industry : Industry::Iterate()) {
		if (DistanceManhattan(industry->location.tile, town->xy) > LOCAL_FOOD_TILES) continue;
		for (const auto &p : industry->Produced()) {
			if (const std::optional<PeepWare> ware = PeepMealWareOf(p.cargo); ware.has_value()) local.Set(*ware);
		}
	}
	return local;
}

static constexpr PeepWares MEAL_PROTEINS{PeepWare::MealMeat, PeepWare::MealEggs, PeepWare::MealBugs, PeepWare::MealFish};
static constexpr PeepWares MEAL_STAPLES{static_cast<uint16_t>(PEEP_MEAL_STAPLE_BITS << to_underlying(PEEP_FIRST_MEAL_WARE))};
static_assert(MEAL_STAPLES == PeepWares{PeepWare::MealBread, PeepWare::MealDairy, PeepWare::MealVegetables});
/** Proteins a full kitchen holds, or every protein its set loads where that is fewer. */
static constexpr uint KITCHEN_PROTEINS = 3;

/** Draws for one eatery's menu from the random bits it was built with, so the menu moves no shared random stream. */
class MenuDraws {
public:
	explicit MenuDraws(uint16_t bits) : state(bits) {}

	/** A draw below @p below, by a step of splitmix64. */
	uint Next(uint below)
	{
		this->state += 0x9E3779B97F4A7C15ULL;
		uint64_t mixed = this->state;
		mixed = (mixed ^ (mixed >> 30)) * 0xBF58476D1CE4E5B9ULL;
		mixed = (mixed ^ (mixed >> 27)) * 0x94D049BB133111EBULL;
		return static_cast<uint>((mixed ^ (mixed >> 31)) % below);
	}

private:
	uint64_t state;
};

/** One of @p from, each weighing #LOCAL_FOOD_WEIGHT if in @p local and 1 if not, or none from an empty set. */
static std::optional<PeepWare> DrawMenuFood(PeepWares from, PeepWares local, MenuDraws &draws)
{
	const auto weight = [&](PeepWare ware) { return local.Test(ware) ? LOCAL_FOOD_WEIGHT : 1; };
	uint total = 0;
	for (const PeepWare ware : from.IterateSetBits()) total += weight(ware);
	if (total == 0) return std::nullopt;
	uint pick = draws.Next(total);
	for (const PeepWare ware : from.IterateSetBits()) {
		if (pick < weight(ware)) return ware;
		pick -= weight(ware);
	}
	NOT_REACHED();
}

/**
 * Set the foods the eatery @p industry takes as it is built, whatever its set's menu rolled (DESIGN.md Restaurants as attractions). A café takes bread,
 * dairy and one protein, a restaurant a protein and two other foods for its menu, then the other foods for its kitchen. Foods made near its town weigh
 * #LOCAL_FOOD_WEIGHT times. The menu comes first in the accepted cargos, which the save keeps in order, so it needs no save field of its own.
 */
void PickPeepEateryMenu(Industry *industry)
{
	if (!IsEatery(industry->type)) return;
	const IndustrySpec *spec = GetIndustrySpec(industry->type);
	PeepWares offered{};
	for (const PeepWare ware : PEEP_MEAL_WARES.IterateSetBits()) {
		const CargoType cargo = _ware_cargo[to_underlying(ware)];
		if (IsValidCargoType(cargo) && std::ranges::find(spec->accepts_cargo, cargo) != std::end(spec->accepts_cargo)) offered.Set(ware);
	}
	const PeepWares local = PeepLocalMealFoods(industry->town);
	MenuDraws draws(industry->random);
	const bool restaurant = IsRestaurant(industry->type);
	std::vector<PeepWare> foods;
	if (!restaurant) {
		for (const PeepWare staple : {PeepWare::MealBread, PeepWare::MealDairy}) {
			if (offered.Test(staple)) foods.push_back(staple);
		}
	}
	/* A restaurant with no protein loaded draws its first food from any. */
	const PeepWares proteins = offered & MEAL_PROTEINS;
	const std::optional<PeepWare> protein = DrawMenuFood(restaurant && proteins.None() ? offered : proteins, local, draws);
	if (protein.has_value()) foods.push_back(*protein);
	if (restaurant) {
		PeepWares left = offered;
		for (const PeepWare ware : foods) left.Reset(ware);
		while (foods.size() < PEEP_MEAL_FOODS) {
			const std::optional<PeepWare> other = DrawMenuFood(left, local, draws);
			if (!other.has_value()) break;
			foods.push_back(*other);
			left.Reset(*other);
		}
		for (const PeepWare ware : left.IterateSetBits()) foods.push_back(ware);
	}
	industry->accepted_cargo_count = static_cast<uint8_t>(foods.size());
	industry->accepted = std::make_unique<Industry::AcceptedCargo[]>(foods.size());
	for (size_t slot = 0; slot < foods.size(); slot++) industry->accepted[slot].cargo = _ware_cargo[to_underlying(foods[slot])];
}

/** Whether @p industry keeps a shelf of @p ware: a store of the ware's kind that takes its cargo. */
static bool KeepsWare(const Industry *industry, PeepWare ware)
{
	const CargoType cargo = _ware_cargo[to_underlying(ware)];
	if (IsPeepMealWare(ware) && !IsEatery(industry->type)) return false;
	return PeepStoreKindsOf(industry->type).Test(WARE_CARGOS[to_underlying(ware)].kind) && IsValidCargoType(cargo) && industry->IsCargoAccepted(cargo);
}

/** The ware @p cargo goes on a shelf as at @p industry, or none for a cargo it keeps as food or not at all. */
static std::optional<PeepWare> ShelfWare(const Industry *industry, CargoType cargo)
{
	if (const std::optional<PeepWare> ware = PeepWareOf(cargo); ware.has_value()) return ware;
	return IsEatery(industry->type) ? PeepMealWareOf(cargo) : std::nullopt;
}

/** Whether @p shelf of @p ware holds a goods shopper's, a patient's or a diner's portion. */
static bool HoldsWarePortion(PeepWare ware, const PeepShelfStock &shelf)
{
	return shelf.stock >= PeepWarePortion(ware);
}

/** List the goods, medicine or menu @p shelf of @p ware at @p tile in #PeepWorld::stocked_shelves while it holds a portion. Every change to its stock calls it. */
static void SyncStockedShelf(TileIndex tile, PeepWare ware, const PeepShelfStock &shelf)
{
	if (!IsPeepErrandWare(ware) || IsPeepKitchenShelf(tile, ware)) return;
	if (HoldsWarePortion(ware, shelf)) {
		_peep_world.stocked_shelves.insert({ware, tile});
	} else {
		_peep_world.stocked_shelves.erase({ware, tile});
	}
}

/**
 * List @p industry in the indexes by its work tile @p tile, where shoppers go, and give it empty shelves unless it has some:
 * a grocery's food shelves, and a shelf for each ware a store with no shopping trip yet takes. Nothing for an industry that is no such store.
 */
void RegisterStore(const Industry *industry, TileIndex tile)
{
	if (!PeepStoreKindsOf(industry->type).Any(SHELF_KINDS)) return;
	for (uint ware = 0; ware < PEEP_WARES; ware++) {
		const PeepWare kind = static_cast<PeepWare>(ware);
		if (!KeepsWare(industry, kind)) continue;
		const auto shelf = _peep_world.ware_shelves.try_emplace({tile, kind}).first;
		_peep_world.town_ware_shelves.emplace(industry->town->index, kind, tile);
		if (IsErrandShelf(industry, kind)) _peep_world.errand_shelves.insert({kind, tile});
		if (IsPeepMealWare(kind)) _peep_world.eatery_blocks.insert(tile);
		SyncStockedShelf(tile, kind, shelf->second);
	}
	if (!IsGrocery(industry)) return;
	if (PeepStoreKindsOf(industry->type).Test(PeepStoreKind::Restaurant)) {
		_peep_world.meal_groceries.insert(tile);
		_peep_world.eatery_blocks.insert(tile);
	}
	_peep_world.stores.try_emplace(tile);
	_peep_world.store_blocks.insert(tile);
	_peep_world.town_stores.emplace(industry->town->index, tile);
}

/** Drop the shelves of the store @p industry, whose work tile is @p tile, with their stock. */
void UnregisterStore(const Industry *industry, TileIndex tile)
{
	for (uint ware = 0; ware < PEEP_WARES; ware++) {
		const PeepWare kind = static_cast<PeepWare>(ware);
		if (_peep_world.ware_shelves.erase({tile, kind}) == 0) continue;
		_peep_world.town_ware_shelves.erase({industry->town->index, kind, tile});
		_peep_world.errand_shelves.erase({kind, tile});
		_peep_world.stocked_shelves.erase({kind, tile});
	}
	_peep_world.eatery_blocks.erase(tile);
	if (_peep_world.stores.erase(tile) == 0) return;
	_peep_world.meal_groceries.erase(tile);
	_peep_world.store_blocks.erase(tile);
	_peep_world.town_stores.erase({industry->town->index, tile});
	auto &parts = _peep_world.grocery_parts;
	for (auto it = parts.begin(); it != parts.end();) it = it->first.second == tile ? parts.erase(it) : std::next(it);
}

/** The shelves of @p industry, or nullptr for an industry that is no grocery. */
static PeepStore *GroceryStore(const Industry *industry)
{
	auto crew = _peep_world.crews.find(industry->index);
	if (crew == _peep_world.crews.end()) return nullptr;
	auto store = _peep_world.stores.find(crew->second.tile);
	return store != _peep_world.stores.end() ? &store->second : nullptr;
}

/** The shelf of @p ware at @p industry, or nullptr for an industry that keeps none. */
static PeepShelf *WareShelf(const Industry *industry, PeepWare ware)
{
	auto crew = _peep_world.crews.find(industry->index);
	if (crew == _peep_world.crews.end()) return nullptr;
	auto shelf = _peep_world.ware_shelves.find({crew->second.tile, ware});
	return shelf != _peep_world.ware_shelves.end() ? &shelf->second : nullptr;
}

/**
 * Give the stores registered again after a load the stock of @p loaded and @p loaded_wares, the shelves the save held.
 * A shelf on a tile that is no such store's work tile now goes, and a store the save held no shelf for starts empty.
 */
void KeepLoadedStores(const PeepStores &loaded, const PeepWareShelves &loaded_wares)
{
	for (auto &[tile, store] : _peep_world.stores) {
		auto it = loaded.find(tile);
		if (it != loaded.end()) store = it->second;
	}
	for (auto &[key, shelf] : _peep_world.ware_shelves) {
		auto it = loaded_wares.find(key);
		if (it == loaded_wares.end()) continue;
		shelf = it->second;
		SyncStockedShelf(key.first, key.second, shelf);
	}
}

/** Whether @p shelf holds a shopper's portion. */
static bool ShelfHasPortion(const PeepShelf &shelf)
{
	return shelf.stock >= PEEP_SHOP_PORTION;
}

static bool StoreHasFood(const PeepStore &store)
{
	return std::ranges::any_of(store.shelves, ShelfHasPortion);
}

/** Whether @p pred holds for the shelves of a grocery of @p town. */
template <typename Pred>
static bool AnyTownGrocery(TownID town, Pred pred)
{
	const auto &stores = _peep_world.town_stores;
	for (auto it = stores.lower_bound({town, TileIndex{0}}); it != stores.end() && it->first == town; ++it) {
		if (pred(_peep_world.stores.find(it->second)->second)) return true;
	}
	return false;
}

static bool StoreHeldFood(const PeepStore &store)
{
	return std::ranges::any_of(store.shelves, &PeepShelf::held);
}

/** Whether a grocery of @p town ever held a shopper's portion of some food. */
bool PeepTownHeldFood(TownID town)
{
	return AnyTownGrocery(town, StoreHeldFood);
}

/** Whether a grocery of @p town held @p food and now lacks a shopper's portion of it, or with no food given, held some food and now holds none. */
bool PeepTownRanOut(TownID town, std::optional<PeepFood> food)
{
	return AnyTownGrocery(town, [&](const PeepStore &store) {
		if (!food.has_value()) return StoreHeldFood(store) && !StoreHasFood(store);
		const PeepShelf &shelf = store.shelves[to_underlying(*food)];
		return shelf.held && !ShelfHasPortion(shelf);
	});
}

/** Whether a grocery of @p town holds a shopper's portion of @p food, or with no food given, of some food. */
bool PeepTownHolds(TownID town, std::optional<PeepFood> food)
{
	return AnyTownGrocery(town, [&](const PeepStore &store) { return food.has_value() ? ShelfHasPortion(store.shelves[to_underlying(*food)]) : StoreHasFood(store); });
}

/** Whether a medicine shelf holds a patient's portion. */
static bool HoldsMedicine(const PeepShelf &shelf)
{
	return shelf.stock >= PEEP_MEDICINE_PORTION;
}

/** Whether @p industry is a grocery holding no shopper's portion of any food, or a clinic or hospital holding no patient's portion of medicine, which draws it grey. */
bool IsPeepStoreGrey(const Industry *industry)
{
	/* Every industry tile asks as it draws, so the type check spares the lookups for all but groceries and clinics. */
	const PeepStoreKinds kinds = PeepStoreKindsOf(industry->type);
	if (kinds.Test(PeepStoreKind::Grocery)) {
		const PeepStore *store = GroceryStore(industry);
		return store != nullptr && !StoreHasFood(*store);
	}
	if (!kinds.Test(PeepStoreKind::Hospital)) return false;
	const PeepShelf *shelf = WareShelf(industry, PeepWare::Medicine);
	return shelf != nullptr && !HoldsMedicine(*shelf);
}

/** The groceries of @p town with the shelves the grey test reads, for the Needs window. */
std::vector<PeepGroceryView> PeepTownGroceries(TownID town)
{
	std::vector<PeepGroceryView> groceries;
	const auto &stores = _peep_world.town_stores;
	for (auto it = stores.lower_bound({town, TileIndex{0}}); it != stores.end() && it->first == town; ++it) {
		const PeepStore &store = _peep_world.stores.find(it->second)->second;
		PeepFoods missing{};
		for (uint food = 0; food < PEEP_FOODS; food++) {
			if (!ShelfHasPortion(store.shelves[food])) missing.Set(static_cast<PeepFood>(food));
		}
		groceries.push_back({it->second, missing, StoreHeldFood(store)});
	}
	return groceries;
}

/** Refresh the window of the grocery whose work tile is @p tile, whose shelf lines a sale or a day's close changed. */
static void DirtyShelfLines(TileIndex tile)
{
	SetWindowDirty(WindowClass::IndustryView, GetIndustryIndex(tile));
}

/** Redraw every tile of the store whose work tile is @p tile. */
static void MarkStoreDirty(TileIndex tile)
{
	const Industry *industry = Industry::GetByTile(tile);
	for (TileIndex part : industry->location) {
		if (industry->TileBelongsToIndustry(part)) MarkTileDirtyByTile(part);
	}
}

/** Redraw the grocery whose work tile is @p tile when a stock change moved @p store between holding food and being drawn grey. @p had says whether it held food before. */
static void RedrawIfGreyMoved(TileIndex tile, const PeepStore &store, bool had)
{
	if (StoreHasFood(store) != had) MarkStoreDirty(tile);
}

/** Redraw the clinic whose work tile is @p tile when a stock change moved its medicine @p shelf between holding a portion and not. @p had says whether it held one before. */
static void RedrawIfMedicineMoved(TileIndex tile, const PeepShelf &shelf, bool had)
{
	if (HoldsMedicine(shelf) != had) MarkStoreDirty(tile);
}

/** Whether @p pred holds for the medicine shelf of a clinic or hospital of @p town. */
template <typename Pred>
static bool AnyTownMedicineShelf(TownID town, Pred pred)
{
	const auto &index = _peep_world.town_ware_shelves;
	for (auto it = index.lower_bound({town, PeepWare::Medicine, TileIndex{0}}); it != index.end() && std::get<0>(*it) == town && std::get<1>(*it) == PeepWare::Medicine; ++it) {
		if (pred(_peep_world.ware_shelves.find({std::get<2>(*it), PeepWare::Medicine})->second)) return true;
	}
	return false;
}

/** Whether a clinic or hospital of @p town held a patient's portion of medicine and now lacks one, which the shortage news names. */
bool PeepTownRanOutOfMedicine(TownID town)
{
	return AnyTownMedicineShelf(town, [](const PeepShelf &shelf) { return shelf.held && !HoldsMedicine(shelf); });
}

/** Whether a clinic or hospital of @p town holds a patient's portion of medicine. */
bool PeepTownHoldsMedicine(TownID town)
{
	return AnyTownMedicineShelf(town, HoldsMedicine);
}

/** Whether a grocery of @p town holds a shopper's portion of some food, which lets the town grow past its founding size. */
bool PeepTownHasFood(TownID town)
{
	return PeepTownHolds(town, std::nullopt);
}

/** Whether a grocery of @p town stands, with food or without. */
bool PeepTownHasGrocery(TownID town)
{
	auto it = _peep_world.town_stores.lower_bound({town, TileIndex{0}});
	return it != _peep_world.town_stores.end() && it->first == town;
}

/** Make the stations near @p industry take or refuse its foods and wares at once after an intake opened or closed, since the game throws away cargo unloaded where nothing takes it. */
static void UpdateStoreStations(const Industry *industry)
{
	for (Station *st : industry->stations_near) UpdateStationAcceptance(st, true);
}

/** A shelf a cargo goes on, with the food it holds when it is a grocery's. */
struct ShelfOf {
	const PeepShelfStock *shelf = nullptr; ///< None for a cargo the industry keeps no shelf for.
	std::optional<PeepFood> food;
	PeepShelfGoods goods = PeepShelfGoods::Ware;
	uint32_t grams_per_head = 0; ///< What a resident uses of its food or ware a peep day.
	uint days = 0;               ///< Days of its own use it keeps (#PeepWareDays).
};

/** The shelf @p cargo goes on at @p industry. */
static ShelfOf FindShelf(const Industry *industry, CargoType cargo)
{
	if (const std::optional<PeepWare> ware = ShelfWare(industry, cargo); ware.has_value()) {
		return {WareShelf(industry, *ware), std::nullopt, PeepWareShelfGoods(industry, *ware), PeepWareGramsPerHead(*ware), PeepWareDays(*ware)};
	}
	const FoodCargo *food = GetFoodCargo(cargo);
	const PeepStore *store = food != nullptr ? GroceryStore(industry) : nullptr;
	if (store == nullptr) return {};
	return {&store->shelves[to_underlying(food->food)], food->food, PeepShelfGoods::Food, PeepFoodGramsPerHead(food->food), PeepFoodShelfDays()};
}

/** Cargos the store @p industry refuses because the intake of their food's or ware's shelf is closed. */
CargoTypes PeepShelfRefusals(const Industry *industry)
{
	CargoTypes refused{};
	/* Every industry tile asks on each acceptance scan, so the type check spares the lookups for all but stores with shelves. */
	if (!PeepStoreKindsOf(industry->type).Any(SHELF_KINDS) || _peep_intake_scan == PeepIntakeScan::AllOpen || _peep_intake_scan == PeepIntakeScan::OthersOpen) return refused;
	auto crew = _peep_world.crews.find(industry->index);
	if (crew == _peep_world.crews.end()) return refused;
	const TileIndex tile = crew->second.tile;
	const auto store = _peep_world.stores.find(tile);
	for (const auto &a : industry->Accepted()) {
		bool closed = false;
		if (const std::optional<PeepWare> ware = ShelfWare(industry, a.cargo); ware.has_value()) {
			const auto shelf = _peep_world.ware_shelves.find({tile, *ware});
			closed = shelf != _peep_world.ware_shelves.end() && shelf->second.closed;
		} else if (const FoodCargo *food = GetFoodCargo(a.cargo); food != nullptr) {
			closed = store != _peep_world.stores.end() && store->second.shelves[to_underlying(food->food)].closed;
		}
		if (closed) refused.Set(a.cargo);
	}
	return refused;
}

/** Put @p parts of @p cargo on @p shelf, as far as its stock counts, and return how many it took. */
static uint32_t AddToShelf(PeepShelfStock &shelf, CargoType cargo, uint64_t parts)
{
	const uint32_t taken = ClampTo<uint32_t>(std::min<uint64_t>(parts, UINT32_MAX - shelf.stock));
	shelf.stock += taken;
	if (IsPerishableOnShelf(cargo)) shelf.ages[0] += taken;
	return taken;
}

/** Put @p amount of @p cargo, which is @p food, on @p shelf, delivered by @p company, or by nobody for a company that is none. */
static void StockShelf(PeepShelf &shelf, const FoodCargo &food, CargoType cargo, uint amount, CompanyID company)
{
	const uint32_t parts = AddToShelf(shelf, cargo, ShelfParts(cargo, amount, FOOD_GRAMS_PER_HEAD[to_underlying(food.food)]));
	if (company.base() < MAX_COMPANIES) shelf.company_stock[company.base()] += parts;
	if (ShelfHasPortion(shelf)) shelf.held = true;
	_peep_trip_stats.food_delivered += parts;
}

/**
 * Put @p amount of @p cargo, which @p company's delivery left at the store @p industry, on the shelf of its food or ware.
 * Returns whether it took the cargo: false for a cargo the industry keeps no shelf for.
 */
bool StockStoreShelf(const Industry *industry, CargoType cargo, uint amount, CompanyID company)
{
	if (const std::optional<PeepWare> ware = ShelfWare(industry, cargo); ware.has_value()) {
		PeepShelf *shelf = WareShelf(industry, *ware);
		if (shelf == nullptr) return false;
		const bool had = HoldsMedicine(*shelf);
		const uint32_t parts = AddToShelf(*shelf, cargo, ShelfParts(cargo, amount, WARE_CARGOS[to_underlying(*ware)].grams_per_head));
		const TileIndex tile = _peep_world.crews.find(industry->index)->second.tile;
		SyncStockedShelf(tile, *ware, *shelf);
		if (parts > 0 && IsPeepMealWare(*ware) && IsRestaurant(industry->type)) _peep_world.restaurants[industry->index].stocked = true;
		if (*ware == PeepWare::Medicine) {
			/* Only medicine counts in the companies' food halves and the shortage news. */
			if (company.base() < MAX_COMPANIES) shelf->company_stock[company.base()] += parts;
			if (HoldsMedicine(*shelf)) shelf->held = true;
			RedrawIfMedicineMoved(tile, *shelf, had);
		}
		if (!IsPeepMaterial(*ware)) {
			_peep_trip_stats.ware_delivered += parts;
			return true;
		}
		_peep_trip_stats.material_delivered += parts;
		FinishPaidSites(industry->town);
		return true;
	}
	const FoodCargo *food = GetFoodCargo(cargo);
	PeepStore *store = food != nullptr ? GroceryStore(industry) : nullptr;
	if (store == nullptr) return false;
	const bool had = StoreHasFood(*store);
	StockShelf(store->shelves[to_underlying(food->food)], *food, cargo, amount, company);
	RedrawIfGreyMoved(_peep_world.crews.find(industry->index)->second.tile, *store, had);
	return true;
}

/**
 * Deliver @p amount of @p cargo straight to @p store as @p company's station would, for the peeps_feed test command. Returns how much it took:
 * up to the shelf's room, and nothing when it does not take the cargo or its intake is closed.
 */
uint DeliverPeepStoreCargo(const Industry *store, CargoType cargo, uint amount, CompanyID company)
{
	if (!store->IsCargoAccepted(cargo) || PeepShelfRefusals(store).Test(cargo)) return 0;
	const std::optional<uint> room = PeepShelfRoom(store, cargo);
	if (!room.has_value()) return 0;
	const uint taken = std::min(amount, *room);
	if (taken == 0) return 0;
	StockStoreShelf(store, cargo, taken, company);
	return taken;
}

/**
 * The warehouse of @p shelf at a store of type @p type: where its intake closes, in #PEEP_FOOD_DAY parts. @p days of what the residents the store is
 * built for use, however many shop there, so a store swamped by the shoppers of empty ones runs short (DESIGN.md Shelf room by store size).
 * At an eatery those residents eat out as #PeepMealUse and #PeepBarMealUse count, and a village shop's shelf of food, by @p goods, adds their bar
 * meals. A builders' yard's room follows its town's building sites instead, and a restaurant kitchen's its tasting meals.
 */
uint64_t PeepShelfWarehouse(const PeepShelfStock &shelf, IndustryType type, PeepShelfGoods goods, uint days)
{
	const PeepStoreKinds kinds = PeepStoreKindsOf(type);
	/* One delivered unit holds far more than a kitchen's tastings, so most of it spoils. A room past twice the use lets the intake close (#MoveShelfIntake). */
	if (kinds.Test(PeepStoreKind::BuildersYard) || goods == PeepShelfGoods::Kitchen) return static_cast<uint64_t>(shelf.use) * days;
	const uint64_t served_days = static_cast<uint64_t>(PeepStoreServes(type).value_or(0)) * days;
	const bool serves_bar_meals = IsEatery(type) || (goods == PeepShelfGoods::Food && kinds.Test(PeepStoreKind::Restaurant));
	const uint64_t bar_meals = serves_bar_meals ? PeepBarMealUse(served_days) : 0;
	return (IsEatery(type) ? PeepMealUse(served_days) : served_days * PEEP_FOOD_DAY) + bar_meals;
}

/** What the shelf of @p ware at @p industry holds, which sets its room: a restaurant's kitchen food or any other ware. */
PeepShelfGoods PeepWareShelfGoods(const Industry *industry, PeepWare ware)
{
	return IsPeepKitchenWare(industry, ware) ? PeepShelfGoods::Kitchen : PeepShelfGoods::Ware;
}

static_assert(TAKER_LOW_DAYS < PEEP_SHELF_DAYS);

/**
 * What @p shelf still holds once its next #TAKER_LOW_DAYS spoiling closes throw out their stock. Its intake, room, want and low line count only this,
 * so a shelf that sells far less than a delivery reopens and calls freight while its last delivery still lasts, not once it has all spoiled.
 */
static uint64_t ShelfKeeps(const PeepShelfStock &shelf)
{
	const uint64_t spoiling = std::reduce(shelf.ages.end() - TAKER_LOW_DAYS, shelf.ages.end(), uint64_t{0});
	return shelf.stock - std::min<uint64_t>(spoiling, shelf.stock);
}

/** What a delivery fills first at every store before a bigger one tops up to its size: @p days of the use of @p shelf, at most its warehouse. */
static uint64_t ShelfOwnWarehouse(const PeepShelfStock &shelf, IndustryType type, PeepShelfGoods goods, uint days)
{
	const uint64_t warehouse = PeepShelfWarehouse(shelf, type, goods, days);
	if (PeepStoreKindsOf(type).Test(PeepStoreKind::BuildersYard)) return warehouse;
	return std::min(static_cast<uint64_t>(shelf.use) * days, warehouse);
}

/**
 * The share of @p cargo a station asks the freight planner for when it delivers to the store @p industry: as a factory asks, by how much of the cargo's days of
 * its own shoppers' use the shelf keeps (#ShelfKeeps), since the room past that only takes what busier stores leave. Nothing for a cargo it keeps no shelf for.
 */
std::optional<uint8_t> PeepShelfWant(const Industry *industry, CargoType cargo)
{
	const ShelfOf found = FindShelf(industry, cargo);
	if (found.shelf == nullptr) return std::nullopt;
	const PeepShelfStock &shelf = *found.shelf;
	const uint64_t room = ShelfOwnWarehouse(shelf, industry->type, found.goods, found.days);
	const uint64_t keeps = ShelfKeeps(shelf);
	if (keeps >= room) return PEEP_WANT_EVEN / 8;
	const uint64_t want = 2ULL * PEEP_WANT_EVEN * (room - keeps) / room;
	return static_cast<uint8_t>(std::max<uint64_t>(want, PEEP_WANT_EVEN / 8));
}

/**
 * What the store @p industry needs of @p cargo a peep day, in #PEEP_PACE_ONE parts of a unit: its shoppers' use plus the refill toward the cargo's days of it,
 * less once it keeps more (DESIGN.md One demand rule). Nothing for a cargo it keeps no shelf for.
 */
std::optional<uint64_t> PeepShelfNeed(const Industry *industry, CargoType cargo)
{
	const ShelfOf found = FindShelf(industry, cargo);
	if (found.shelf == nullptr) return std::nullopt;
	const PeepShelfStock &shelf = *found.shelf;
	const int64_t target = static_cast<int64_t>(ShelfOwnWarehouse(shelf, industry->type, found.goods, found.days));
	const int64_t keeps = static_cast<int64_t>(ShelfKeeps(shelf));
	const int64_t parts = static_cast<int64_t>(shelf.use) + (target - keeps) / static_cast<int64_t>(found.days);
	if (parts <= 0) return 0;
	/* Rounded up, since a need of 0 tells every supplier to make nothing and a small town's store never gets stocked. */
	return CeilDivT<uint64_t>(static_cast<uint64_t>(parts) * found.grams_per_head * PEEP_PACE_ONE, static_cast<uint64_t>(PEEP_FOOD_DAY) * GramsPerUnit(cargo));
}

/**
 * The stock under which @p shelf of @p goods at a store of type @p type is low to freight on call: @p low_days of its use, at most half its
 * warehouse for #TAKER_LOW_DAYS, where its closed intake reopens, since a busy store's whole room can hold under those days. A founding draw stops at
 * this line, but can also take the stock the close right after throws out.
 */
static uint64_t ShelfLowLine(const PeepShelfStock &shelf, IndustryType type, PeepShelfGoods goods, uint days, uint low_days = TAKER_LOW_DAYS)
{
	const uint64_t warehouse_part = PeepShelfWarehouse(shelf, type, goods, days) * low_days / (2 * TAKER_LOW_DAYS);
	return std::min(static_cast<uint64_t>(shelf.use) * low_days, warehouse_part);
}

/**
 * Whether the shelf @p cargo goes on at the store @p industry is low to freight on call by what it keeps (#ShelfKeeps), in the shelf's own parts as the
 * founding draw counts. A shelf whose intake is closed takes nothing, so it is never low. Nothing for a cargo it keeps no shelf for.
 */
std::optional<bool> PeepShelfLow(const Industry *industry, CargoType cargo, uint low_days)
{
	const ShelfOf found = FindShelf(industry, cargo);
	if (found.shelf == nullptr) return std::nullopt;
	const PeepShelfStock &shelf = *found.shelf;
	return !shelf.closed && ShelfKeeps(shelf) < ShelfLowLine(shelf, industry->type, found.goods, found.days, low_days);
}

/** Units of @p cargo, to the nearest one, that @p parts of a resident-day last at @p grams_per_head: #ShelfParts turned back. */
static uint ShelfUnits(CargoType cargo, uint64_t parts, uint32_t grams_per_head)
{
	const uint64_t parts_per_unit = PEEP_FOOD_DAY * GramsPerUnit(cargo);
	return ClampTo<uint>((parts * grams_per_head + parts_per_unit / 2) / parts_per_unit);
}

/** Units of @p cargo that @p parts of a resident-day last at @p grams_per_head, rounded up, so a room of a few days of a small town's use still takes a unit. */
static uint ShelfUnitsUp(CargoType cargo, uint64_t parts, uint32_t grams_per_head)
{
	return ClampTo<uint>(CeilDivT<uint64_t>(parts * grams_per_head, PEEP_FOOD_DAY * GramsPerUnit(cargo)));
}

/**
 * How much more of @p cargo the store @p industry takes now, in units of it: its shelf's warehouse less what it keeps (#ShelfKeeps), the last unit rounded up, or with
 * @p own_use only up to the cargo's days of its own shoppers' use. Nothing for a cargo it keeps no shelf for.
 */
std::optional<uint> PeepShelfRoom(const Industry *industry, CargoType cargo, bool own_use)
{
	const ShelfOf found = FindShelf(industry, cargo);
	if (found.shelf == nullptr) return std::nullopt;
	const PeepShelfStock &shelf = *found.shelf;
	const PeepShelfGoods goods = found.goods;
	const uint64_t warehouse = own_use ? ShelfOwnWarehouse(shelf, industry->type, goods, found.days) : PeepShelfWarehouse(shelf, industry->type, goods, found.days);
	const uint64_t keeps = ShelfKeeps(shelf);
	if (keeps >= warehouse) return 0;
	return ShelfUnitsUp(cargo, warehouse - keeps, found.grams_per_head);
}

/** The shelf @p cargo goes on at the store @p industry, in units of @p cargo for its window, its room rounded up as deliveries round it, or nothing for a cargo it keeps no shelf for. */
std::optional<PeepShelfView> PeepStoreShelf(const Industry *industry, CargoType cargo)
{
	const ShelfOf found = FindShelf(industry, cargo);
	if (found.shelf == nullptr) return std::nullopt;
	const PeepShelfStock &shelf = *found.shelf;
	const uint32_t grams_per_head = found.grams_per_head;
	/* Each day moves the sales pace a quarter of the way to that day's, rounding down, so once above 0 it never falls back to it. */
	const bool used = shelf.sales > 0 || shelf.sold > 0 || shelf.stock > 0 || shelf.closed;
	const uint64_t warehouse = PeepShelfWarehouse(shelf, industry->type, found.goods, found.days);
	PeepShelfView view{found.food, ShelfUnits(cargo, shelf.stock, grams_per_head), ShelfUnitsUp(cargo, warehouse, grams_per_head), shelf.closed, used};
	if (const std::optional<PeepWare> ware = PeepWareOf(cargo); ware.has_value() && IsPeepMaterial(*ware)) {
		view.material = true;
		view.homes_wait = PeepSiteShortOf(industry->town->index).Test(*ware);
	}
	if (const std::optional<PeepWare> meal = PeepMealWareOf(cargo); meal.has_value() && IsRestaurant(industry->type)) view.menu = !IsPeepKitchenWare(industry, *meal);
	return view;
}

/**
 * Shrink each company's part of @p shelf in proportion to its stock, which fell from @p before. Parts are not kept by age, so food that spoils
 * or sells oldest first still takes from every company alike.
 */
static void ShrinkCompanyStock(PeepShelf &shelf, uint32_t before)
{
	if (before == 0 || shelf.stock == before) return;
	for (uint32_t &part : shelf.company_stock) part = static_cast<uint32_t>(static_cast<uint64_t>(part) * shelf.stock / before);
}

/** Take @p amount off @p shelf, the oldest perishable part first, and each company's part alike. */
static void TakeFromShelf(PeepShelf &shelf, uint32_t amount)
{
	const uint32_t before = shelf.stock;
	shelf.stock -= amount;
	shelf.sold += amount;
	for (auto age = shelf.ages.rbegin(); age != shelf.ages.rend() && amount > 0; ++age) {
		const uint32_t taken = std::min(*age, amount);
		*age -= taken;
		amount -= taken;
	}
	ShrinkCompanyStock(shelf, before);
}

void SellPeepWareShelf(const Industry *industry, CargoType cargo, uint amount)
{
	const std::optional<PeepWare> ware = ShelfWare(industry, cargo);
	PeepShelf *shelf = ware.has_value() ? WareShelf(industry, *ware) : nullptr;
	if (shelf == nullptr) return;
	const uint64_t parts = ShelfParts(cargo, amount, WARE_CARGOS[to_underlying(*ware)].grams_per_head);
	TakeFromShelf(*shelf, static_cast<uint32_t>(std::min<uint64_t>(shelf->stock, parts)));
}

/** Add each company's part of @p shelf, in 256ths of what a shopper takes, to @p found. */
static void AddFoundParts(PeepCompanyFood &found, const PeepShelf &shelf)
{
	for (uint company = 0; company < MAX_COMPANIES; company++) found[company] += static_cast<uint32_t>(static_cast<uint64_t>(shelf.company_stock[company]) * 256 / shelf.stock);
}

/**
 * A shopper takes home a portion of each food the grocery whose work tile is @p grocery holds, and what is left of a food short of a portion.
 * Each food it found counts into @p found for the companies that delivered it, by their part of the shelf. Returns the foods it was short of.
 */
PeepFoods BuyFood(TileIndex grocery, PeepCompanyFood &found)
{
	found.fill(0);
	auto it = _peep_world.stores.find(grocery);
	if (it == _peep_world.stores.end()) return PeepFoods{}.Set();
	const bool had = StoreHasFood(it->second);
	PeepFoods missing{};
	for (uint food = 0; food < PEEP_FOODS; food++) {
		PeepShelf &shelf = it->second.shelves[food];
		const uint32_t taken = std::min(shelf.stock, PEEP_SHOP_PORTION);
		if (taken < PEEP_SHOP_PORTION) {
			missing.Set(static_cast<PeepFood>(food));
		} else {
			AddFoundParts(found, shelf);
		}
		TakeFromShelf(shelf, taken);
		_peep_trip_stats.food_sold += taken;
	}
	RedrawIfGreyMoved(grocery, it->second, had);
	DirtyShelfLines(grocery);
	return missing;
}

/**
 * A goods shopper or a patient at the store whose work tile is @p store takes home a portion of each ware of @p wanted the store holds, and what is left
 * of one short of a portion. The medicine it found counts into @p found for the companies that delivered it, by their part of the shelf. Returns the wares it found.
 */
PeepWares BuyWares(TileIndex store, PeepWares wanted, PeepCompanyFood &found)
{
	found.fill(0);
	PeepWares bought{};
	bool sold = false;
	for (uint w = 0; w < PEEP_WARES; w++) {
		const PeepWare ware = static_cast<PeepWare>(w);
		if (!wanted.Test(ware)) continue;
		auto it = _peep_world.ware_shelves.find({store, ware});
		if (it == _peep_world.ware_shelves.end()) continue;
		PeepShelf &shelf = it->second;
		const uint32_t portion = PeepWarePortion(ware);
		const uint32_t taken = std::min(shelf.stock, portion);
		if (taken == 0) continue;
		const bool had = HoldsMedicine(shelf);
		if (taken == portion) {
			bought.Set(ware);
			if (ware == PeepWare::Medicine) AddFoundParts(found, shelf);
		}
		TakeFromShelf(shelf, taken);
		SyncStockedShelf(store, ware, shelf);
		_peep_trip_stats.errands[ware == PeepWare::Medicine ? 1 : 0].taken += taken;
		if (ware == PeepWare::Medicine) RedrawIfMedicineMoved(store, shelf, had);
		sold = true;
	}
	if (sold) DirtyShelfLines(store);
	return bought;
}

/**
 * The @p limit stores nearest @p from, never one at @p from itself, that hold a portion of some ware of @p wanted, nearest first, into @p found, only
 * those of @p town unless it is invalid. The distance has no limit, since goods trips reach as far as their rides do and patients go where they must.
 */
void FindWareStores(TileIndex from, PeepWares wanted, size_t limit, std::vector<std::pair<uint, TileIndex>> &found, TownID town)
{
	assert(limit > 0);
	found.clear();
	const auto &stocked = _peep_world.stocked_shelves;
	for (uint w = 0; w < PEEP_WARES; w++) {
		const PeepWare ware = static_cast<PeepWare>(w);
		if (!wanted.Test(ware)) continue;
		for (auto it = stocked.lower_bound({ware, TileIndex{0}}); it != stocked.end() && it->first == ware; ++it) {
			if (it->second == from) continue;
			const std::pair<uint, TileIndex> entry{DistanceManhattan(from, it->second), it->second};
			if (found.size() == limit && entry >= found.back()) continue;
			if (town != TownID::Invalid() && PlaceTown(it->second) != town) continue;
			const auto place = std::ranges::lower_bound(found, entry);
			/* A store holding several of the wares comes once. */
			if (place != found.end() && *place == entry) continue;
			found.insert(place, entry);
			if (found.size() > limit) found.pop_back();
		}
	}
}

/**
 * The store of any town nearest @p from, never one at @p from itself, keeping a shelf of some ware of @p wanted, stocked or not, or INVALID_TILE.
 * A miss for want of stock blames this store's town.
 */
TileIndex NearestWareStore(TileIndex from, PeepWares wanted)
{
	std::pair<uint, TileIndex> nearest{UINT_MAX, INVALID_TILE};
	const auto consider = [&](TileIndex tile) {
		if (tile != from) nearest = std::min(nearest, std::pair{DistanceManhattan(from, tile), tile});
	};
	/* Shelves sort by tile, so by map row. Each walk out from the row of @p from stops at a row further off than the nearest store so far, since no store beyond it is nearer. */
	const uint row = TileY(from);
	const auto &shelves = _peep_world.errand_shelves;
	for (uint w = 0; w < PEEP_WARES; w++) {
		const PeepWare ware = static_cast<PeepWare>(w);
		if (!wanted.Test(ware)) continue;
		const auto first = shelves.lower_bound({ware, TileIndex{0}});
		const auto middle = shelves.lower_bound({ware, from});
		for (auto it = middle; it != shelves.end() && it->first == ware && TileY(it->second) - row <= nearest.first; ++it) consider(it->second);
		for (auto it = middle; it != first && row - TileY(std::prev(it)->second) <= nearest.first; --it) consider(std::prev(it)->second);
	}
	return nearest.second;
}

/** The grocery food shelves a village shop serves a meal from, and the meal ware each counts as. */
static constexpr std::array<std::pair<PeepFood, PeepWare>, PEEP_MEAL_FOODS> GROCERY_MEAL = {{
	{PeepFood::Bread, PeepWare::MealBread}, {PeepFood::Milk, PeepWare::MealDairy}, {PeepFood::Protein, PeepWare::MealMeat},
}};

/** Whether the grocery @p store holds a meal's portion of some food of #GROCERY_MEAL. */
static bool HoldsGroceryMeal(const PeepStore &store)
{
	return std::ranges::any_of(GROCERY_MEAL, [&](const auto &entry) { return store.shelves[to_underlying(entry.first)].stock >= PEEP_MEAL_PORTION; });
}

/**
 * A diner at @p place, an eatery's work tile, takes a meal's portion of each food of its menu, never its kitchen's, or what is left of one short of a portion. A village shop
 * serves bread, milk and protein off its grocery shelves, which counts for no company's food half, as a goods trip's wares do not.
 * @return The menu, as meal wares, none where @p place serves no meals, with @p served set to the foods it held a portion of and @p taken_all to what it ate.
 */
PeepWares ServeMeal(TileIndex place, PeepWares &served, uint64_t &taken_all)
{
	served = {};
	PeepWares menu{};
	taken_all = 0;
	if (auto grocery = _peep_world.stores.find(place); grocery != _peep_world.stores.end() && _peep_world.meal_groceries.contains(place)) {
		const bool had = StoreHasFood(grocery->second);
		for (const auto &[food, ware] : GROCERY_MEAL) {
			PeepShelf &shelf = grocery->second.shelves[to_underlying(food)];
			const uint32_t taken = std::min(shelf.stock, PEEP_MEAL_PORTION);
			menu.Set(ware);
			if (taken == PEEP_MEAL_PORTION) served.Set(ware);
			TakeFromShelf(shelf, taken);
			taken_all += taken;
		}
		RedrawIfGreyMoved(place, grocery->second, had);
	} else {
		auto &shelves = _peep_world.ware_shelves;
		for (auto it = shelves.lower_bound({place, PEEP_FIRST_MEAL_WARE}); it != shelves.end() && it->first.first == place; ++it) {
			const PeepWare ware = it->first.second;
			if (IsPeepKitchenShelf(place, ware)) continue;
			PeepShelf &shelf = it->second;
			const uint32_t taken = std::min(shelf.stock, PEEP_MEAL_PORTION);
			menu.Set(ware);
			if (taken == PEEP_MEAL_PORTION) served.Set(ware);
			TakeFromShelf(shelf, taken);
			SyncStockedShelf(place, ware, shelf);
			taken_all += taken;
		}
	}
	if (taken_all > 0) DirtyShelfLines(place);
	return menu;
}

/** What the kitchen of the restaurant whose work tile is @p tile lacks of a tasting portion: its staple foods, and how many proteins short of #KITCHEN_PROTEINS. */
struct KitchenLack {
	PeepWares staples{};
	uint proteins = 0;
	bool any_stock = false; ///< Some shelf holds any food.
	bool any_shelf = false; ///< It has a meal shelf at all, which a restaurant built while its set loads no meal cargo lacks.

	/** Whether it lacks no food, so it draws visitors. */
	bool None() const { return this->any_shelf && this->staples.None() && this->proteins == 0; }
};

static KitchenLack ReadKitchen(TileIndex tile)
{
	KitchenLack lack;
	uint proteins_taken = 0;
	uint proteins_held = 0;
	const auto &shelves = _peep_world.ware_shelves;
	for (auto it = shelves.lower_bound({tile, PEEP_FIRST_MEAL_WARE}); it != shelves.end() && it->first.first == tile; ++it) {
		const PeepWare ware = it->first.second;
		const bool holds = it->second.stock >= PEEP_MEAL_PORTION;
		lack.any_shelf = true;
		if (it->second.stock > 0) lack.any_stock = true;
		if (MEAL_PROTEINS.Test(ware)) {
			proteins_taken++;
			if (holds) proteins_held++;
		} else if (!holds) {
			lack.staples.Set(ware);
		}
	}
	lack.proteins = std::min(proteins_taken, KITCHEN_PROTEINS) - std::min(proteins_held, KITCHEN_PROTEINS);
	return lack;
}

/** The work tile of the store @p industry, or none before its crew moves in. */
static TileIndex StoreTile(const Industry *industry)
{
	auto crew = _peep_world.crews.find(industry->index);
	return crew != _peep_world.crews.end() ? crew->second.tile : INVALID_TILE;
}

/**
 * Set the animation frame of every unanimated tile of @p industry to 1 while it draws visitors and to 0 otherwise. The house set's terrace reads
 * it to open its parasols. Nothing else writes an unanimated tile's frame, and the map carries it to a joining client.
 */
static void ShowRestaurantDraws(const Industry *industry, bool draws)
{
	const uint8_t frame = draws ? 1 : 0;
	for (const TileIndex tile : industry->location) {
		if (!industry->TileBelongsToIndustry(tile) || GetAnimationFrame(tile) == frame) continue;
		const AnimationInfo<IndustryAnimationTriggers> &animation = GetIndustryTileSpec(GetIndustryGfx(tile))->animation;
		if (animation.status != AnimationStatus::NoAnimation || animation.triggers.Any()) continue;
		SetAnimationFrame(tile, frame);
		MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
	}
}

/**
 * Once a peep day, set which restaurants draw visitors: those whose every bread, dairy and vegetable shelf and #KITCHEN_PROTEINS of their protein
 * shelves hold a tasting portion (DESIGN.md Restaurants as attractions), and show it on their tiles. Industries go by index, so every client sets the
 * same. Returns a digest.
 */
uint64_t CheckPeepRestaurantDraws()
{
	uint64_t digest = 0;
	btree::btree_map<IndustryID, PeepRestaurant> checked;
	for (const Industry *industry : Industry::Iterate()) {
		if (!IsRestaurant(industry->type)) continue;
		const TileIndex tile = StoreTile(industry);
		if (tile == INVALID_TILE) {
			ShowRestaurantDraws(industry, false);
			continue;
		}
		const auto old = _peep_world.restaurants.find(industry->index);
		PeepRestaurant restaurant = old != _peep_world.restaurants.end() ? old->second : PeepRestaurant{};
		restaurant.draws = ReadKitchen(tile).None();
		if (restaurant.draws != (old != _peep_world.restaurants.end() && old->second.draws)) DirtyShelfLines(tile);
		ShowRestaurantDraws(industry, restaurant.draws);
		if (restaurant.draws || restaurant.stocked) checked.emplace(industry->index, restaurant);
		digest = MixDigest(digest, static_cast<uint64_t>(industry->index.base()) << 2 | restaurant.draws << 1 | restaurant.stocked);
	}
	_peep_world.restaurants = std::move(checked);
	return digest;
}

uint16_t PeepTownDrawingRestaurants(TownID town)
{
	uint16_t count = 0;
	for (const auto &[id, restaurant] : _peep_world.restaurants) {
		const Industry *industry = Industry::Get(id);
		if (restaurant.draws && industry->town->index == town && IsRestaurant(industry->type)) count++;
	}
	return count;
}

/** The work tile of the restaurant of @p town drawing visitors nearest @p from, ties to the lower tile, or none. */
static TileIndex NearestDrawingRestaurant(TownID town, TileIndex from)
{
	std::pair<uint, TileIndex> best{UINT_MAX, INVALID_TILE};
	for (const auto &[id, restaurant] : _peep_world.restaurants) {
		const Industry *industry = Industry::Get(id);
		if (!restaurant.draws || industry->town->index != town || !IsRestaurant(industry->type)) continue;
		const TileIndex tile = StoreTile(industry);
		if (tile != INVALID_TILE) best = std::min(best, {DistanceManhattan(from, tile), tile});
	}
	return best.second;
}

/**
 * A tourist in @p town eats a tasting meal at its drawing restaurant nearest @p from: a meal's portion of bread, dairy and vegetables and of the
 * #KITCHEN_PROTEINS proteins it holds most of, or what is left of one short. It counts no miss, since an empty kitchen loses the town its pull at the
 * next check, and no company's food half, as a menu meal does not. Returns the food it ate, nothing where no restaurant draws.
 */
uint64_t ServePeepTastingMeal(TownID town, TileIndex from)
{
	const TileIndex place = NearestDrawingRestaurant(town, from);
	if (place == INVALID_TILE) return 0;
	auto &shelves = _peep_world.ware_shelves;
	std::vector<std::pair<uint32_t, PeepWare>> proteins;
	PeepWares eaten{};
	for (auto it = shelves.lower_bound({place, PEEP_FIRST_MEAL_WARE}); it != shelves.end() && it->first.first == place; ++it) {
		const PeepWare ware = it->first.second;
		if (MEAL_PROTEINS.Test(ware)) {
			proteins.emplace_back(it->second.stock, ware);
		} else {
			eaten.Set(ware);
		}
	}
	/* Most held first, ties to the earlier food, so every client takes the same. */
	std::ranges::sort(proteins, [](const auto &a, const auto &b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
	for (size_t i = 0; i < proteins.size() && i < KITCHEN_PROTEINS; i++) eaten.Set(proteins[i].second);
	uint64_t taken_all = 0;
	for (const PeepWare ware : eaten.IterateSetBits()) {
		PeepShelf &shelf = shelves.find({place, ware})->second;
		const uint32_t taken = std::min(shelf.stock, PEEP_MEAL_PORTION);
		TakeFromShelf(shelf, taken);
		SyncStockedShelf(place, ware, shelf);
		taken_all += taken;
	}
	if (taken_all == 0) return 0;
	DirtyShelfLines(place);
	_peep_trip_stats.tastings++;
	_peep_trip_stats.tasting_taken += taken_all;
	_peep_trip_stats.town_tastings[town]++;
	return taken_all;
}

/** The restaurants of @p town, cafés and village shops left out, with their menus and what their kitchens lack, for the Needs window. */
std::vector<PeepRestaurantView> PeepTownRestaurants(TownID town)
{
	std::vector<PeepRestaurantView> views;
	const auto &index = _peep_world.town_ware_shelves;
	btree::btree_set<TileIndex> tiles;
	for (const PeepWare ware : PEEP_MEAL_WARES.IterateSetBits()) {
		for (auto it = index.lower_bound({town, ware, TileIndex{0}}); it != index.end() && std::get<0>(*it) == town && std::get<1>(*it) == ware; ++it) tiles.insert(std::get<2>(*it));
	}
	for (const TileIndex tile : tiles) {
		const Industry *industry = Industry::GetByTile(tile);
		if (!IsRestaurant(industry->type)) continue;
		PeepRestaurantView view{tile};
		for (const auto &a : industry->Accepted()) {
			const std::optional<PeepWare> ware = PeepMealWareOf(a.cargo);
			if (ware.has_value() && !IsPeepKitchenWare(industry, *ware)) view.menu.push_back(static_cast<uint8_t>(to_underlying(*ware) - to_underlying(PEEP_FIRST_MEAL_WARE)));
		}
		const auto it = _peep_world.restaurants.find(industry->index);
		const KitchenLack lack = ReadKitchen(tile);
		view.draws = it != _peep_world.restaurants.end() && it->second.draws;
		view.stocked = lack.any_stock || (it != _peep_world.restaurants.end() && it->second.stocked);
		view.full = lack.None();
		for (const PeepWare ware : lack.staples.IterateSetBits()) view.staples_missing |= 1U << (to_underlying(ware) - to_underlying(PEEP_FIRST_MEAL_WARE));
		view.proteins_short = static_cast<uint8_t>(lack.proteins);
		views.push_back(std::move(view));
	}
	return views;
}

/**
 * Calls @p visit with each village shop but one at @p from. It walks out from its map row both ways while the row gap is at most @p reach(), the farthest
 * distance still of use. The set sorts by tile, so by row.
 */
template <typename Reach, typename Visit>
static void ForMealGroceriesOut(TileIndex from, Reach reach, Visit visit)
{
	const auto &shops = _peep_world.meal_groceries;
	const uint row = TileY(from);
	const auto middle = shops.lower_bound(from);
	for (auto it = middle; it != shops.end() && TileY(*it) - row <= reach(); ++it) {
		if (*it != from) visit(*it);
	}
	for (auto it = middle; it != shops.begin() && row - TileY(*std::prev(it)) <= reach(); --it) visit(*std::prev(it));
}

/** Add the village shops other than @p from holding a meal's portion of some food, nearest first, to the @p limit eateries in @p found. */
static void AddMealGroceries(TileIndex from, size_t limit, std::vector<std::pair<uint, TileIndex>> &found, TownID town)
{
	const auto reach = [&]() { return found.size() == limit ? found.back().first : UINT_MAX; };
	ForMealGroceriesOut(from, reach, [&](TileIndex tile) {
		if (!HoldsGroceryMeal(_peep_world.stores.find(tile)->second)) return;
		const std::pair<uint, TileIndex> entry{DistanceManhattan(from, tile), tile};
		if (found.size() == limit && entry >= found.back()) return;
		if (town != TownID::Invalid() && PlaceTown(tile) != town) return;
		found.insert(std::ranges::lower_bound(found, entry), entry);
		if (found.size() > limit) found.pop_back();
	});
}

/** Whether the café, restaurant or village shop at @p tile holds a meal's portion of some food. */
static bool HoldsMeal(TileIndex tile)
{
	if (_peep_world.meal_groceries.contains(tile)) return HoldsGroceryMeal(_peep_world.stores.find(tile)->second);
	for (uint w = to_underlying(PEEP_FIRST_MEAL_WARE); w < PEEP_WARES; w++) {
		if (_peep_world.stocked_shelves.contains({static_cast<PeepWare>(w), tile})) return true;
	}
	return false;
}

/** Whether the store with work tile @p tile holds none of what @p miss says was out of stock. The store must be of a sort that sells it. */
bool PeepStoreIsOut(TileIndex tile, PeepMiss miss)
{
	const auto lacks = [tile](PeepWare ware) { return !_peep_world.stocked_shelves.contains({ware, tile}); };
	switch (miss) {
		case PeepMiss::NoMeal: return !HoldsMeal(tile);
		case PeepMiss::NoGoods: return lacks(PeepWare::Clothes) && lacks(PeepWare::Furniture) && lacks(PeepWare::Household);
		case PeepMiss::NoClothes: return lacks(PeepWare::Clothes);
		case PeepMiss::NoFurniture: return lacks(PeepWare::Furniture);
		case PeepMiss::NoHousehold: return lacks(PeepWare::Household);
		case PeepMiss::NoMedicine: return lacks(PeepWare::Medicine);
		default: break;
	}
	const PeepStore &store = _peep_world.stores.find(tile)->second;
	if (miss == PeepMiss::NoFood) return !StoreHasFood(store);
	return !ShelfHasPortion(store.shelves[to_underlying(miss) - to_underlying(PeepMiss::NoBread)]);
}

/** The @p limit cafés, restaurants and village shops nearest @p from, never one at @p from, that hold a meal's portion of some food of their menus, into @p found, only those of @p town unless it is invalid. */
void FindMealPlaces(TileIndex from, size_t limit, std::vector<std::pair<uint, TileIndex>> &found, TownID town)
{
	FindWareStores(from, PEEP_MEAL_WARES, limit, found, town);
	AddMealGroceries(from, limit, found, town);
}

/**
 * The café, restaurant or village shop nearest by a walk within @p tiles of @p work, the job's own place too, into @p any, and of those holding a meal's
 * portion of some food into @p stocked. Ties go to the one whose place lies nearer, then the lower tile. Only the blocks a walk can reach are read.
 */
void FindWalkEateries(TileIndex work, uint tiles, GroceryWalk &any, GroceryWalk &stocked)
{
	any = {};
	stocked = {};
	const WalkPlace work_place = GetWalkPlace(work);
	static std::vector<std::tuple<uint, TileIndex, bool>> close_by;
	close_by.clear();
	ForWalkBlockTiles(_peep_world.eatery_blocks, false, work_place.box, tiles, [&](TileIndex tile) {
		const uint floor = PlaceWalkFloor(work_place, tile);
		if (floor <= 2 * tiles) close_by.emplace_back(floor, tile, HoldsMeal(tile));
		return false;
	});
	std::ranges::sort(close_by);
	for (const auto &[floor, tile, has_stock] : close_by) {
		const bool any_open = floor < any.halves;
		const bool stocked_open = floor < stocked.halves;
		if (!any_open && !stocked_open) break;
		if (!any_open && !has_stock) continue;
		const std::optional<uint> halves = PlaceWalkHalves(WalkPairSite::Lunch, work_place, work, tile, tiles);
		if (!halves.has_value()) continue;
		if (any_open && *halves < any.halves) any = {tile, *halves};
		if (stocked_open && has_stock && *halves < stocked.halves) stocked = {tile, *halves};
	}
}

/** The café, restaurant or village shop nearest @p from, stocked or not, or INVALID_TILE. A miss for want of a meal blames its town. */
TileIndex NearestMealPlace(TileIndex from)
{
	std::pair<uint, TileIndex> nearest{UINT_MAX, NearestWareStore(from, PEEP_MEAL_WARES)};
	if (nearest.second != INVALID_TILE) nearest.first = DistanceManhattan(from, nearest.second);
	ForMealGroceriesOut(from, [&]() { return nearest.first; }, [&](TileIndex tile) {
		nearest = std::min(nearest, std::pair{DistanceManhattan(from, tile), tile});
	});
	return nearest.second;
}

/** Calls @p visit with the distance and work tile of each grocery of any town within @p range tiles of @p home, in no order, until it returns true. */
template <typename Visit>
static void ForGroceriesInRange(TileIndex home, uint range, Visit visit)
{
	const uint x = TileX(home);
	const uint y = TileY(home);
	const uint first_x = (x - std::min(x, range)) >> STORE_BLOCK_BITS;
	const uint first_y = (y - std::min(y, range)) >> STORE_BLOCK_BITS;
	const uint last_x = std::min(x + range, Map::MaxX()) >> STORE_BLOCK_BITS;
	const uint last_y = std::min(y + range, Map::MaxY()) >> STORE_BLOCK_BITS;
	for (uint block_y = first_y; block_y <= last_y; block_y++) {
		for (TileIndex grocery : _peep_world.store_blocks.Blocks(block_y, first_x, last_x)) {
			const uint distance = DistanceManhattan(home, grocery);
			if (distance <= range && visit(distance, grocery)) return;
		}
	}
}

/**
 * The groceries with food within shopping range of @p home, nearest first, into @p found.
 * Returns the nearest grocery in range with or without food, or INVALID_TILE.
 */
TileIndex FindGroceries(TileIndex home, std::vector<std::pair<uint, TileIndex>> &found)
{
	found.clear();
	std::pair<uint, TileIndex> nearest{UINT_MAX, INVALID_TILE};
	ForGroceriesInRange(home, PEEP_SHOP_RANGE_TILES, [&](uint distance, TileIndex grocery) {
		const std::pair<uint, TileIndex> entry{distance, grocery};
		nearest = std::min(nearest, entry);
		if (StoreHasFood(_peep_world.stores.find(grocery)->second)) found.push_back(entry);
		return false;
	});
	std::ranges::sort(found);
	return nearest.second;
}

/**
 * The nearest grocery by walk within the shopping walk of @p home, of every grocery into @p any and of those with food into @p food, either nullptr
 * when not wanted. Ties go to the one whose place lies nearer, then the lower tile. Groceries are looked up in order of the shortest walk their place
 * allows, and the search stops once none left can beat what it found, since no walk is shorter. With @p any_first it stops at the first that walks.
 */
void FindWalkGroceries(TileIndex home, WalkPairSite site, GroceryWalk *any, GroceryWalk *food, bool any_first)
{
	static std::vector<std::tuple<uint, TileIndex, bool>> close_by;
	close_by.clear();
	for (GroceryWalk *found : {any, food}) {
		if (found != nullptr) *found = {};
	}
	const WalkPlace home_place = GetWalkPlace(home);
	ForWalkBlockTiles(_peep_world.store_blocks, false, home_place.box, SHOP_WALK_TILES, [&](TileIndex grocery) {
		const bool has_food = StoreHasFood(_peep_world.stores.find(grocery)->second);
		if (any == nullptr && !has_food) return false;
		const uint floor = PlaceWalkFloor(home_place, grocery);
		if (floor <= 2 * SHOP_WALK_TILES) close_by.emplace_back(floor, grocery, has_food);
		return false;
	});
	std::ranges::sort(close_by);
	for (const auto &[floor, grocery, has_food] : close_by) {
		const bool any_open = any != nullptr && floor < any->halves;
		const bool food_open = food != nullptr && floor < food->halves;
		if (!any_open && !food_open) break;
		if (!any_open && !has_food) continue;
		const std::optional<uint> halves = PlaceWalkHalves(site, home_place, home, grocery, SHOP_WALK_TILES);
		if (!halves.has_value()) continue;
		if (any_open && *halves < any->halves) *any = {grocery, *halves};
		if (food_open && has_food && *halves < food->halves) *food = {grocery, *halves};
		if (any_first && any != nullptr && any->tile != INVALID_TILE) return;
	}
}

/** Whether a grocery of any town, with food or without, stands within the shopping walk of @p home. */
static bool HasGroceryInWalk(TileIndex home)
{
	GroceryWalk any;
	FindWalkGroceries(home, WalkPairSite::GroceryWalk, &any, nullptr, true);
	return any.tile != INVALID_TILE;
}

/** Residents of the building at @p home ashore, leaving out its crew aboard a platform (@p aboard), who eat the platform's food (EatPeepPlatformFood). */
static uint ResidentsAshore(TileIndex home, const btree::btree_map<TileIndex, uint> &aboard)
{
	const uint living = _peep_world.buildings.find(home)->second.residents;
	const auto away = aboard.find(home);
	return away != aboard.end() ? living - std::min(living, away->second) : living;
}

/** Residents of @p town aboard a platform. The platform feeds them, so the town's eateries do not count them. */
static uint64_t TownCrewAboard(TownID town)
{
	static btree::btree_map<TileIndex, uint> aboard;
	CountPeepPlatformAboardByHome(aboard);
	uint64_t crew = 0;
	for (const auto &[home, count] : aboard) {
		if (!_peep_world.town_homes.contains({town, home})) continue;
		crew += std::min<uint>(_peep_world.buildings.find(home)->second.residents, count);
	}
	return crew;
}

/**
 * Residents of @p town by the grocery they shop at, of any town, into @p shoppers, keyed by work tile. A home counts at the nearest grocery with food,
 * where its shoppers go, and at the nearest one of all while that holds none, where they go once it is fed, so a town whose groceries all stand empty
 * splits its use as it will shop. Each is the nearest by walk, as GoShop walks, else in shopping range in a straight line, where a ride goes.
 * With @p buyers, also each home once, at the grocery it buys at today: the nearest with food, else the nearest.
 */
static void CountGroceryShoppers(TownID town, btree::btree_map<TileIndex, uint64_t> &shoppers, btree::btree_map<TileIndex, uint64_t> *buyers)
{
	shoppers.clear();
	if (buyers != nullptr) buyers->clear();
	static std::vector<std::pair<uint, TileIndex>> with_food;
	static btree::btree_map<TileIndex, uint> aboard;
	CountPeepPlatformAboardByHome(aboard);
	const auto &homes = _peep_world.town_homes;
	for (auto it = homes.lower_bound({town, TileIndex{0}}); it != homes.end() && it->first == town; ++it) {
		const uint residents = ResidentsAshore(it->second, aboard);
		if (residents == 0) continue;
		GroceryWalk walk_any;
		GroceryWalk walk_food;
		FindWalkGroceries(it->second, WalkPairSite::Shoppers, &walk_any, &walk_food);
		TileIndex nearest = walk_any.tile;
		TileIndex nearest_food = walk_food.tile;
		if (nearest == INVALID_TILE || nearest_food == INVALID_TILE) {
			const TileIndex nearest_straight = FindGroceries(it->second, with_food);
			if (nearest == INVALID_TILE) nearest = nearest_straight;
			if (nearest_food == INVALID_TILE && !with_food.empty()) nearest_food = with_food.front().second;
		}
		if (nearest == INVALID_TILE) continue;
		shoppers[nearest] += residents;
		if (nearest_food != INVALID_TILE && nearest_food != nearest) shoppers[nearest_food] += residents;
		if (buyers != nullptr) (*buyers)[nearest_food != INVALID_TILE ? nearest_food : nearest] += residents;
	}
}

/**
 * Residents of @p town whose home lies past the shopping walk from every grocery, its own or another town's, so they shop only by a ride.
 * With @p distant, also each of those homes with its residents.
 */
uint32_t FindFarShoppers(TownID town, std::vector<std::pair<TileIndex, uint>> *distant)
{
	if (distant != nullptr) distant->clear();
	uint32_t residents = 0;
	static btree::btree_map<TileIndex, uint> aboard;
	CountPeepPlatformAboardByHome(aboard);
	const auto &homes = _peep_world.town_homes;
	for (auto it = homes.lower_bound({town, TileIndex{0}}); it != homes.end() && it->first == town; ++it) {
		const uint living = ResidentsAshore(it->second, aboard);
		if (living == 0 || HasGroceryInWalk(it->second)) continue;
		residents += living;
		if (distant != nullptr) distant->emplace_back(it->second, living);
	}
	return residents;
}

/**
 * Close the intake of @p shelf of @p goods keeping @p days at a store of type @p type when what it keeps (#ShelfKeeps) fills the room, or open it at half full, or before that while @p wanted, as a
 * builders' yard's shelf is while its town's oldest building site waits for more. A busy shelf, whose day's use is half its room or more, stays open, since
 * the day's sales take it under half before the next close can reopen it, and each delivery stops at the room anyway. A shelf with no room stays shut.
 * Returns whether the intake opened or closed.
 */
static bool MoveShelfIntake(PeepShelfStock &shelf, IndustryType type, PeepShelfGoods goods, uint days, bool wanted = false)
{
	const uint64_t warehouse = PeepShelfWarehouse(shelf, type, goods, days);
	const uint64_t keeps = ShelfKeeps(shelf);
	const bool full = keeps >= warehouse;
	const bool busy = warehouse > 0 && 2 * static_cast<uint64_t>(shelf.use) >= warehouse;
	if (!shelf.closed && full && !busy) {
		shelf.closed = true;
		return true;
	}
	if (shelf.closed && (busy || (!full && (keeps <= warehouse / 2 || wanted)))) {
		shelf.closed = false;
		return true;
	}
	return false;
}

/**
 * Close the peep day of @p shelf of @p goods keeping @p days at a store of type @p type: the day's sales move its pace, perishable stock past its shelf life is thrown out when
 * @p ages_move, and the intake opens or closes by the stock left, opening early while @p wanted. Returns what spoiled, and @p moved says whether the intake opened or closed.
 */
static uint32_t CloseShelfDay(PeepShelf &shelf, IndustryType type, PeepShelfGoods goods, uint days, bool &moved, bool wanted = false, bool ages_move = true)
{
	shelf.sales = ClampTo<uint32_t>(static_cast<uint64_t>(shelf.sales) - (shelf.sales >> STORE_AVERAGE_SHIFT) + (shelf.sold >> STORE_AVERAGE_SHIFT));
	shelf.sold = 0;
	uint32_t spoiled = 0;
	if (ages_move) {
		spoiled = shelf.ages.back();
		shelf.stock -= spoiled;
		ShrinkCompanyStock(shelf, shelf.stock + spoiled);
		std::shift_right(shelf.ages.begin(), shelf.ages.end(), 1);
		shelf.ages[0] = 0;
	}
	moved = MoveShelfIntake(shelf, type, goods, days, wanted);
	return spoiled;
}

/** Whether a shelf of @p ware moves its perishable ages at today's close. */
static bool AgesMoveToday(PeepWare ware)
{
	return ware != PeepWare::Medicine || _scaled_tick_counter / PEEP_TICKS_PER_DAY % MEDICINE_AGE_DAYS == 0;
}

/** Close the peep day of each shelf of the grocery @p store of type @p type. Returns whether an intake opened or closed. */
static bool CloseStoreDay(PeepStore &store, IndustryType type)
{
	bool any_moved = false;
	for (PeepShelf &shelf : store.shelves) {
		bool moved;
		const uint32_t spoiled = CloseShelfDay(shelf, type, PeepShelfGoods::Food, PeepFoodShelfDays(), moved);
		_peep_trip_stats.food_spoiled += spoiled;
		if (moved && shelf.closed) _peep_trip_stats.store_intakes_closed++;
		any_moved |= moved;
	}
	return any_moved;
}

/** Throw out the whole stock of @p shelf as if it spoiled, for the test console. Returns what it held. */
static uint32_t ThrowOutShelf(PeepShelf &shelf)
{
	shelf.ages.fill(0);
	shelf.company_stock.fill(0);
	return std::exchange(shelf.stock, 0);
}

/** Throw out @p industry's whole stock of @p food as if it spoiled, for the test console. Returns whether @p industry is a grocery. */
bool SpoilPeepShelf(const Industry *industry, PeepFood food)
{
	PeepStore *store = GroceryStore(industry);
	if (store == nullptr) return false;
	const bool had = StoreHasFood(*store);
	_peep_trip_stats.food_spoiled += ThrowOutShelf(store->shelves[to_underlying(food)]);
	const TileIndex tile = _peep_world.crews.find(industry->index)->second.tile;
	RedrawIfGreyMoved(tile, *store, had);
	DirtyShelfLines(tile);
	return true;
}

/** Throw out the medicine on the shelf of the clinic or hospital at @p tile as if it spoiled, for the peeps_spoil test command. Returns whether it keeps one. */
bool SpoilPeepMedicine(TileIndex tile)
{
	auto it = _peep_world.ware_shelves.find({tile, PeepWare::Medicine});
	if (it == _peep_world.ware_shelves.end()) return false;
	PeepShelf *shelf = &it->second;
	const bool had = HoldsMedicine(*shelf);
	_peep_trip_stats.ware_spoiled += ThrowOutShelf(*shelf);
	SyncStockedShelf(tile, PeepWare::Medicine, *shelf);
	RedrawIfMedicineMoved(tile, *shelf, had);
	DirtyShelfLines(tile);
	return true;
}

/** Throw out the stock of an eatery's meal shelf @p ware at @p tile as if it spoiled, for the peeps_spoil test command. Returns whether it has that shelf. */
bool SpoilPeepMealShelf(TileIndex tile, PeepWare ware)
{
	auto it = _peep_world.ware_shelves.find({tile, ware});
	if (it == _peep_world.ware_shelves.end()) return false;
	PeepShelf &shelf = it->second;
	_peep_trip_stats.ware_spoiled += ThrowOutShelf(shelf);
	SyncStockedShelf(tile, ware, shelf);
	DirtyShelfLines(tile);
	return true;
}

/** Close every open intake of @p industry's shelves, foods and wares, for the peeps_setstock test command. Returns how many it closed. */
uint ClosePeepShelves(const Industry *industry)
{
	const auto crew = _peep_world.crews.find(industry->index);
	if (crew == _peep_world.crews.end()) return 0;
	const TileIndex tile = crew->second.tile;
	uint shut = 0;
	if (auto store = _peep_world.stores.find(tile); store != _peep_world.stores.end()) {
		for (PeepShelf &shelf : store->second.shelves) {
			if (shelf.closed) continue;
			shelf.closed = true;
			shut++;
		}
	}
	for (auto it = _peep_world.ware_shelves.lower_bound({tile, PeepWare{}}); it != _peep_world.ware_shelves.end() && it->first.first == tile; ++it) {
		if (it->second.closed) continue;
		it->second.closed = true;
		shut++;
	}
	if (shut > 0) {
		UpdateStoreStations(industry);
		DirtyShelfLines(tile);
	}
	return shut;
}

/** Residents of @p town past its founding size, who shop on their own trips and whose use the needs loop and growth read. */
uint32_t PeepWareShoppers(const Town *town)
{
	return town->cache.population > town->peep_founding ? town->cache.population - town->peep_founding : 0;
}

/**
 * Residents the next house of @p town will hold, whose use a shelf nobody uses counts as its own.
 * Growth draws the house later, so it counts the town's mean residents a house, workplaces included, as growth builds those too.
 */
static uint32_t PeepNextHouseResidents(const Town *town)
{
	const uint32_t houses = std::max<uint32_t>(town->cache.num_houses, 1);
	return std::max<uint32_t>(CeilDivT<uint32_t>(town->cache.population, houses), 1);
}

/** Parts of a resident-day a peep day that a shelf of @p town counts as its use while the town uses none of its cargo: its next house's use, so the first delivery lets it grow. */
static uint32_t NextHouseUse(const Town *town)
{
	return ClampTo<uint32_t>(static_cast<uint64_t>(PeepNextHouseResidents(town)) * PEEP_FOOD_DAY);
}

/**
 * What the residents of a town up to its founding size use a peep day of the ware shelf of @p ware at @p tile, which they draw at its home step
 * (DESIGN.md Town needs: everyone buys), and @p growth, the share of the residents past that size, which the shelf keeps for them.
 */
struct FoundingDraw {
	TileIndex tile;
	PeepWare ware;
	uint32_t part;
	uint32_t growth;
};

/** What the residents of a town up to its founding size use a peep day of each food at the grocery at @p tile. */
struct FoundingFoodDraw {
	TileIndex tile;
	uint32_t part;
};

/**
 * What a founding draw leaves on @p shelf of @p goods keeping @p days at a store of type @p type, at least @p floor: freight on call's #ShelfLowLine, so the draw
 * never calls a run, and a store fed to its room still feeds the founding share down to where its closed intake reopens. The other buyers keep
 * #TAKER_LOW_DAYS between loads, or at a busy store what half its room holds.
 */
static uint64_t FoundingKeep(const PeepShelfStock &shelf, IndustryType type, PeepShelfGoods goods, uint days, uint64_t floor)
{
	return std::max(ShelfLowLine(shelf, type, goods, days), floor);
}

/**
 * Take @p part off @p shelf for the residents up to their town's founding size, from what it holds past @p keep, and count it sold. They can also
 * take @p spoiling, the oldest stock that a close right after, with no sale between, throws out, since a draw takes the oldest first. They go
 * without the rest, which counts as short. Returns what they took.
 */
static uint32_t DrawFoundingPart(PeepShelf &shelf, uint32_t part, uint64_t keep, uint32_t spoiling)
{
	const uint64_t past_keep = shelf.stock > keep ? shelf.stock - keep : 0;
	const uint64_t spare = std::max<uint64_t>(past_keep, spoiling);
	const uint32_t drawn = static_cast<uint32_t>(std::min<uint64_t>(spare, part));
	_peep_trip_stats.founding_short += part - drawn;
	if (drawn == 0) return 0;
	TakeFromShelf(shelf, drawn);
	return drawn;
}

/** The @p nth store's share of @p use split evenly over @p stores, the first stores taking what the split leaves over so the shares add up to @p use. */
static uint32_t EvenShare(uint64_t use, uint64_t stores, uint64_t nth)
{
	return ClampTo<uint32_t>(use / stores + (nth < use % stores ? 1 : 0));
}

/** The cafés and restaurants of @p town, by the work tiles their meal ware shelves are on. */
static uint64_t CountTownEateries(TownID town)
{
	std::vector<TileIndex> eateries;
	const auto &index = _peep_world.town_ware_shelves;
	for (auto it = index.lower_bound({town, PEEP_FIRST_MEAL_WARE, TileIndex{0}}); it != index.end() && std::get<0>(*it) == town; ++it) eateries.push_back(std::get<2>(*it));
	std::ranges::sort(eateries);
	return std::ranges::distance(eateries.begin(), std::ranges::unique(eateries).begin());
}

/**
 * Each eatery's part of the bar meals of @p town's retirees a peep day (#PeepBarMealUse), split evenly over its cafés, restaurants and village shops,
 * @p cafes of the first two, since a retiree eats at whichever is nearest home.
 */
static uint64_t BarMealShare(const Town *town, uint64_t cafes)
{
	uint64_t eateries = cafes;
	const auto &stores = _peep_world.town_stores;
	for (auto it = stores.lower_bound({town->index, TileIndex{0}}); it != stores.end() && it->first == town->index; ++it) {
		if (_peep_world.meal_groceries.contains(it->second)) eateries++;
	}
	return eateries > 0 ? PeepBarMealUse(town->cache.population) / eateries : 0;
}

/**
 * Set the use of each ware shelf of @p town, which sets what deliveries fill first there: the use by all its residents split evenly over its stores of the ware, or the next
 * house's use while the town has none. A builders' yard's share is of what the homes the town starts at its growth pace take, and each yard has room
 * for the oldest building site's materials and the next home's whatever its share, so one yard alone can finish either. Each food of an eatery's menu
 * gets an even share of the town's meals and bar meals, whatever the others serve, and a restaurant's kitchen food what its tasting meals take. With @p draws,
 * adds each shelf but a yard's or a kitchen's with its founding draw, since the residents at the founding size eat out only off the menu.
 */
static void SetWareUse(const Town *town, std::vector<FoundingDraw> *draws)
{
	const uint64_t residents = town->cache.population;
	const uint64_t shoppers = PeepWareShoppers(town);
	const auto &index = _peep_world.town_ware_shelves;
	std::optional<std::pair<uint64_t, uint64_t>> material_use;
	std::optional<uint64_t> eateries;
	uint64_t bar_share = 0;
	uint64_t diners = 0;
	for (uint ware = 0; ware < PEEP_WARES; ware++) {
		const auto first = index.lower_bound({town->index, static_cast<PeepWare>(ware), TileIndex{0}});
		const auto last = index.lower_bound({town->index, static_cast<PeepWare>(ware + 1), TileIndex{0}});
		if (first == last) continue;
		const bool material = IsPeepMaterial(static_cast<PeepWare>(ware));
		if (material && !material_use.has_value()) {
			material_use.emplace(PeepMaterialUse(town), PeepMaterialFloor(town));
		}
		const bool meal = IsPeepMealWare(static_cast<PeepWare>(ware));
		if (meal && !eateries.has_value()) {
			eateries = CountTownEateries(town->index);
			bar_share = BarMealShare(town, *eateries);
			diners = residents - std::min(residents, TownCrewAboard(town->index));
		}
		const PeepWare kind = static_cast<PeepWare>(ware);
		const uint64_t use = material ? material_use->first : meal ? PeepMealUse(diners) : residents * PEEP_FOOD_DAY;
		const uint64_t growth_use = meal ? PeepMealUse(std::min(shoppers, diners)) : shoppers * PEEP_FOOD_DAY;
		const uint64_t stores = meal ? *eateries : std::distance(first, last);
		uint64_t nth = 0;
		for (auto it = first; it != last; ++it, ++nth) {
			const TileIndex tile = std::get<2>(*it);
			PeepShelfStock &shelf = _peep_world.ware_shelves.find({tile, kind})->second;
			if (material) {
				shelf.use = std::max(EvenShare(use, stores, nth), ClampTo<uint32_t>(CeilDivT<uint64_t>(material_use->second, PeepWareDays(kind))));
				continue;
			}
			uint32_t share = EvenShare(use, stores, nth);
			uint32_t growth_share = EvenShare(growth_use, stores, nth);
			const bool kitchen = meal && IsPeepKitchenShelf(tile, kind);
			if (kitchen) {
				shelf.use = std::max(shelf.sales, CeilDivT<uint32_t>(2 * PEEP_MEAL_PORTION, PeepWareDays(kind)));
				continue;
			}
			if (meal) {
				share = ClampTo<uint32_t>(use / stores + bar_share);
				growth_share = ClampTo<uint32_t>(growth_use / stores + bar_share);
				shelf.use = std::max({share, shelf.sales, CeilDivT<uint32_t>(2 * PEEP_MEAL_PORTION, PeepWareDays(kind))});
			} else {
				shelf.use = use > 0 ? share : NextHouseUse(town);
				/* Shoppers from other towns take from it too, so its use follows what they take once that passes its town's share. A shopper takes a
				 * whole portion at once, so the store's own days of use hold two portions. */
				if (IsPeepErrandWare(kind)) shelf.use = std::max({shelf.use, shelf.sales, CeilDivT<uint32_t>(2 * PeepWarePortion(kind), PeepWareDays(kind))});
			}
			if (draws != nullptr && use > 0) draws->push_back({tile, kind, share - growth_share, growth_share});
		}
	}
}

/**
 * Take the fuel use by the residents of @p town past its founding size off its stores' fuel shelves, each shelf's share, then the founding draws
 * @p draws, in the shelves' order, then close each shelf's day. Shoppers take goods and medicine on their own trips, and building materials only
 * go into homes. Adds the work tile of each store whose intake opened or closed to @p moved. Returns a digest of the shelves, for the tick's checksum.
 */
static uint64_t StepTownWares(const Town *town, std::span<const FoundingDraw> draws, std::vector<TileIndex> &moved)
{
	auto draw = draws.begin();
	const PeepWares short_of = PeepSiteShortOf(town->index);
	uint64_t digest = 0;
	const auto &index = _peep_world.town_ware_shelves;
	for (auto it = index.lower_bound({town->index, PeepWare{}, TileIndex{0}}); it != index.end() && std::get<0>(*it) == town->index; ++it) {
		const TileIndex tile = std::get<2>(*it);
		const PeepWare ware = std::get<1>(*it);
		PeepShelf &shelf = _peep_world.ware_shelves.find({tile, ware})->second;
		const Industry *industry = Industry::GetByTile(tile);
		const IndustryType type = industry->type;
		const bool had = HoldsMedicine(shelf);
		const bool ages_move = AgesMoveToday(ware);
		if (draw != draws.end() && draw->tile == tile && draw->ware == ware) {
			const uint32_t taken = ware == PeepWare::Fuel ? std::min(shelf.stock, draw->growth) : 0;
			TakeFromShelf(shelf, taken);
			/* An errand shelf keeps a portion too, so a clinic never greys out. */
			const uint64_t floor = IsPeepErrandWare(ware) ? PeepWarePortion(ware) : 0;
			const uint64_t keep = FoundingKeep(shelf, type, PeepShelfGoods::Ware, PeepWareDays(ware), floor);
			const uint32_t spoiling = ages_move ? shelf.ages.back() : 0;
			const uint32_t drawn = DrawFoundingPart(shelf, draw->part, keep, spoiling);
			_peep_trip_stats.founding_wares += drawn;
			if (ware == PeepWare::Fuel) _peep_trip_stats.ware_sold += taken + drawn;
			++draw;
		}
		bool intake_moved;
		const uint32_t spoiled = CloseShelfDay(shelf, type, PeepWareShelfGoods(industry, ware), PeepWareDays(ware), intake_moved, short_of.Test(ware), ages_move);
		SyncStockedShelf(tile, ware, shelf);
		_peep_trip_stats.ware_spoiled += spoiled;
		if (ware == PeepWare::Medicine) RedrawIfMedicineMoved(tile, shelf, had);
		if (intake_moved && shelf.closed && !IsPeepMaterial(ware)) _peep_trip_stats.ware_intakes_closed++;
		if (intake_moved) moved.push_back(tile);
		DirtyShelfLines(tile);
		digest = MixDigest(digest, static_cast<uint64_t>(shelf.stock) << 1 | shelf.closed);
		digest = MixDigest(digest, shelf.use);
		if (ware == PeepWare::Medicine) {
			for (const uint32_t part : shelf.company_stock) digest = MixDigest(digest, part);
		}
	}
	return digest;
}

/** Calls @p visit with the work tile and shelf of each of @p town's builders' yards' shelves of @p material, in tile order. */
template <typename Visit>
static void ForTownMaterialShelves(TownID town, PeepWare material, Visit visit)
{
	const auto &index = _peep_world.town_ware_shelves;
	for (auto it = index.lower_bound({town, material, TileIndex{0}}); it != index.end() && std::get<0>(*it) == town && std::get<1>(*it) == material; ++it) {
		visit(std::get<2>(*it), _peep_world.ware_shelves.find({std::get<2>(*it), material})->second);
	}
}

/** Whether a builders' yard of @p town keeps materials. */
bool PeepTownHasYard(TownID town)
{
	const auto &index = _peep_world.town_ware_shelves;
	const auto it = index.lower_bound({town, PEEP_FIRST_MATERIAL, TileIndex{0}});
	return it != index.end() && std::get<0>(*it) == town && IsPeepMaterial(std::get<1>(*it));
}

/** What the builders' yards of @p town hold of each material together, in #PEEP_FOOD_DAY parts of a person's share. */
PeepMaterialStock PeepTownMaterials(TownID town)
{
	PeepMaterialStock held{};
	for (uint m = 0; m < PEEP_MATERIALS; m++) {
		ForTownMaterialShelves(town, static_cast<PeepWare>(to_underlying(PEEP_FIRST_MATERIAL) + m), [&](TileIndex, const PeepShelfStock &shelf) { held[m] += shelf.stock; });
	}
	return held;
}

/** Whether a builders' yard of @p town shows at least a unit of @p material in its window, which rounds the stock to the nearest unit. */
bool PeepTownShowsMaterial(TownID town, PeepWare material)
{
	const CargoType cargo = _ware_cargo[to_underlying(material)];
	if (!IsValidCargoType(cargo)) return false;
	const uint32_t grams_per_head = PeepWareGramsPerHead(material);
	bool shown = false;
	ForTownMaterialShelves(town, material, [&](TileIndex, const PeepShelfStock &shelf) {
		if (ShelfUnits(cargo, shelf.stock, grams_per_head) > 0) shown = true;
	});
	return shown;
}

/** Take @p need parts of each material off the builders' yards of @p town, from the first yard by tile on, when they hold that much of all three together. Returns whether they did. */
bool TakePeepMaterials(TownID town, uint64_t need)
{
	const PeepMaterialStock held = PeepTownMaterials(town);
	if (std::ranges::any_of(held, [&](uint64_t stock) { return stock < need; })) return false;
	for (uint m = 0; m < PEEP_MATERIALS; m++) {
		uint64_t left = need;
		ForTownMaterialShelves(town, static_cast<PeepWare>(to_underlying(PEEP_FIRST_MATERIAL) + m), [&](TileIndex tile, PeepShelf &shelf) {
			const uint32_t taken = static_cast<uint32_t>(std::min<uint64_t>(shelf.stock, left));
			if (taken == 0) return;
			TakeFromShelf(shelf, taken);
			left -= taken;
			_peep_trip_stats.material_used += taken;
			DirtyShelfLines(tile);
		});
	}
	return true;
}

/** Open the intake of each of @p town's builders' yards' shelves of a material its oldest site lacks, adding each yard whose intake opened or closed to @p moved when given. */
void OpenWantedYardIntakes(TownID town, std::vector<TileIndex> *moved)
{
	const PeepWares short_of = PeepSiteShortOf(town);
	for (uint m = 0; m < PEEP_MATERIALS; m++) {
		const PeepWare material = static_cast<PeepWare>(to_underlying(PEEP_FIRST_MATERIAL) + m);
		if (!short_of.Test(material)) continue;
		ForTownMaterialShelves(town, material, [&](TileIndex tile, PeepShelfStock &shelf) {
			if (!MoveShelfIntake(shelf, Industry::GetByTile(tile)->type, PeepShelfGoods::Ware, PeepWareDays(material), true)) return;
			DirtyShelfLines(tile);
			if (moved != nullptr) moved->push_back(tile);
		});
	}
}

/** Add @p part to the use of every shelf of the grocery at @p tile, or with @p add false take it off. */
static void ChangeGroceryUse(TileIndex tile, uint32_t part, bool add)
{
	auto store = _peep_world.stores.find(tile);
	if (store == _peep_world.stores.end()) return;
	for (PeepShelf &shelf : store->second.shelves) {
		shelf.use = add ? ClampTo<uint32_t>(static_cast<uint64_t>(shelf.use) + part) : shelf.use - std::min(shelf.use, part);
	}
}

/** Take the parts of every grocery's use that @p town gave off them, at its home step or once it is gone. */
void ForgetPeepGroceryParts(TownID town)
{
	auto &parts = _peep_world.grocery_parts;
	auto it = parts.lower_bound({town, TileIndex{0}});
	while (it != parts.end() && it->first.first == town) {
		ChangeGroceryUse(it->first.second, it->second, false);
		it = parts.erase(it);
	}
}

/** Give the grocery at @p tile the part @p part of its use from @p town. */
static void GiveGroceryPart(TownID town, TileIndex tile, uint32_t part)
{
	if (part == 0) return;
	_peep_world.grocery_parts[{town, tile}] = part;
	ChangeGroceryUse(tile, part, true);
}

/**
 * Set the part of each grocery's use that @p town gives, which sets what deliveries fill first there: the town's food use by all its residents, split by where they shop
 * (#CountGroceryShoppers), its own groceries or another town's. Each of its own groceries that gets none, as all do while the town has nobody,
 * gets the next house's use, so a delivery there still lets the town grow. A grocery's use is the sum of the parts every town gave it when it last
 * set them. A village shop of the town adds its part of the town's bar meals (#BarMealShare). With @p draws, adds the founding draw at each
 * grocery the town buys at.
 */
static void SetGroceryUse(const Town *town, std::vector<FoundingFoodDraw> *draws)
{
	ForgetPeepGroceryParts(town->index);
	const uint64_t growth = PeepWareShoppers(town);
	const uint64_t bar_share = BarMealShare(town, CountTownEateries(town->index));
	const auto bar_part = [&](TileIndex grocery) { return _peep_world.meal_groceries.contains(grocery) && _peep_world.town_stores.contains({town->index, grocery}) ? bar_share : 0; };
	static btree::btree_map<TileIndex, uint64_t> shoppers;
	static btree::btree_map<TileIndex, uint64_t> buyers;
	shoppers.clear();
	buyers.clear();
	if (town->cache.population > 0) CountGroceryShoppers(town->index, shoppers, draws != nullptr ? &buyers : nullptr);
	for (const auto &[grocery, residents] : shoppers) {
		GiveGroceryPart(town->index, grocery, ClampTo<uint32_t>(residents * PEEP_FOOD_DAY + bar_part(grocery)));
	}
	for (const auto &[grocery, residents] : buyers) {
		/* Every resident is as likely to be one past the founding size, so that share of a grocery's buyers shop on their own trips, rounded up so a few still do. */
		const uint64_t use = residents * PEEP_FOOD_DAY;
		const uint64_t growth_use = CeilDivT<uint64_t>(growth * use, town->cache.population);
		if (use > growth_use) draws->push_back({grocery, ClampTo<uint32_t>(use - growth_use)});
	}
	const auto &stores = _peep_world.town_stores;
	for (auto it = stores.lower_bound({town->index, TileIndex{0}}); it != stores.end() && it->first == town->index; ++it) {
		if (!shoppers.contains(it->second)) GiveGroceryPart(town->index, it->second, ClampTo<uint32_t>(NextHouseUse(town) + bar_part(it->second)));
	}
}

/** After a load, drop the parts of groceries and towns that are gone, and give each grocery's shelves the sum of its parts as their use. */
void FitPeepGroceryUse()
{
	auto &parts = _peep_world.grocery_parts;
	for (auto it = parts.begin(); it != parts.end();) {
		it = !Town::IsValidID(it->first.first) || !_peep_world.stores.contains(it->first.second) ? parts.erase(it) : std::next(it);
	}
	for (auto &[tile, store] : _peep_world.stores) {
		for (PeepShelf &shelf : store.shelves) shelf.use = 0;
	}
	for (const auto &[key, part] : parts) ChangeGroceryUse(key.second, part, true);
}

/** Set the use of every shelf of @p town, which sets what deliveries fill first there: at its home step, and when a store opens or closes. */
void SetPeepShelfUse(const Town *town)
{
	SetWareUse(town, nullptr);
	SetGroceryUse(town, nullptr);
}

/**
 * Take @p draws off the groceries, of any town, where a town's residents up to its founding size buy. Each shelf keeps #FoundingKeep for its other
 * buyers and a shopper's portion, so the draw never turns a shopper away. At a grocery of @p town, whose day closes right after, the draw can also
 * take what that close throws out. Returns a digest of what they took, for the tick's checksum.
 */
static uint64_t DrawFoundingFood(std::span<const FoundingFoodDraw> draws, TownID town)
{
	uint64_t digest = 0;
	for (const FoundingFoodDraw &draw : draws) {
		auto it = _peep_world.stores.find(draw.tile);
		if (it == _peep_world.stores.end()) continue;
		PeepStore &store = it->second;
		const Industry *industry = Industry::GetByTile(draw.tile);
		const bool closes_next = industry->town->index == town;
		const bool had = StoreHasFood(store);
		uint64_t drawn = 0;
		for (PeepShelf &shelf : store.shelves) {
			const uint64_t keep = FoundingKeep(shelf, industry->type, PeepShelfGoods::Food, PeepFoodShelfDays(), PEEP_SHOP_PORTION);
			const uint32_t spoiling = closes_next ? shelf.ages.back() : 0;
			drawn += DrawFoundingPart(shelf, draw.part, keep, spoiling);
		}
		_peep_trip_stats.founding_food += drawn;
		_peep_trip_stats.food_sold += drawn;
		RedrawIfGreyMoved(draw.tile, store, had);
		if (drawn > 0) DirtyShelfLines(draw.tile);
		digest = MixDigest(digest, static_cast<uint64_t>(draw.tile.base()) << 32 | drawn);
	}
	return digest;
}

/** Set the use of every shelf of every town, when peeps move in, so no store waits for its town's home step. */
void SetEveryPeepShelfUse()
{
	for (const Town *town : Town::Iterate()) SetPeepShelfUse(town);
}

/** Add the work tile of each grocery that @p town gives a part of its use to @p tiles. */
static void ListGroceryParts(TownID town, std::vector<TileIndex> &tiles)
{
	const auto &parts = _peep_world.grocery_parts;
	for (auto it = parts.lower_bound({town, TileIndex{0}}); it != parts.end() && it->first.first == town; ++it) tiles.push_back(it->first.second);
}

/**
 * Set the use of the shelves of the new store @p industry with its town's others, so it takes deliveries from its first day, then open or close the intake of each
 * shelf whose use that changed, the new store's and those that lost shoppers to it, so no station lists a cargo its store will refuse.
 */
void OpenPeepStore(const Industry *industry)
{
	const TownID town = industry->town->index;
	std::vector<TileIndex> tiles;
	ListGroceryParts(town, tiles);
	SetPeepShelfUse(industry->town);
	ListGroceryParts(town, tiles);
	const auto &wares = _peep_world.town_ware_shelves;
	for (auto it = wares.lower_bound({town, PeepWare{}, TileIndex{0}}); it != wares.end() && std::get<0>(*it) == town; ++it) tiles.push_back(std::get<2>(*it));
	const PeepWares short_of = PeepSiteShortOf(town);
	std::ranges::sort(tiles);
	const auto [first, last] = std::ranges::unique(tiles);
	tiles.erase(first, last);
	for (const TileIndex tile : tiles) {
		bool moved = false;
		const Industry *store_industry = Industry::GetByTile(tile);
		if (auto store = _peep_world.stores.find(tile); store != _peep_world.stores.end()) {
			for (PeepShelf &shelf : store->second.shelves) moved |= MoveShelfIntake(shelf, store_industry->type, PeepShelfGoods::Food, PeepFoodShelfDays());
		}
		for (auto it = _peep_world.ware_shelves.lower_bound({tile, PeepWare{}}); it != _peep_world.ware_shelves.end() && it->first.first == tile; ++it) {
			moved |= MoveShelfIntake(it->second, store_industry->type, PeepWareShelfGoods(store_industry, it->first.second), PeepWareDays(it->first.second), short_of.Test(it->first.second));
		}
		DirtyShelfLines(tile);
		if (moved) UpdateStoreStations(store_industry);
	}
}

/**
 * Close the peep day of every grocery of @p town at its home step, after setting its shelves' use and taking the founding draws off the groceries where
 * its residents buy, and of its other stores' shelves after their use. Returns a digest of their stock, for the tick's checksum.
 */
uint64_t StepTownStores(const Town *town)
{
	std::vector<TileIndex> moved;
	StepPeepSitePace(town->index);
	/* Pays a site its yards came to hold for without a delivery, as after a NewGRF reload or a site cleared. */
	FinishPaidSites(Town::Get(town->index), &moved);
	static std::vector<FoundingDraw> ware_draws;
	static std::vector<FoundingFoodDraw> food_draws;
	ware_draws.clear();
	food_draws.clear();
	SetWareUse(town, &ware_draws);
	SetGroceryUse(town, &food_draws);
	uint64_t digest = DrawFoundingFood(food_draws, town->index);
	digest = MixDigest(digest, StepTownWares(town, ware_draws, moved));
	const auto &stores = _peep_world.town_stores;
	for (auto it = stores.lower_bound({town->index, TileIndex{0}}); it != stores.end() && it->first == town->index; ++it) {
		PeepStore &store = _peep_world.stores.find(it->second)->second;
		const bool had = StoreHasFood(store);
		if (CloseStoreDay(store, Industry::GetByTile(it->second)->type)) moved.push_back(it->second);
		RedrawIfGreyMoved(it->second, store, had);
		DirtyShelfLines(it->second);
		for (const PeepShelf &shelf : store.shelves) {
			digest = MixDigest(digest, static_cast<uint64_t>(shelf.stock) << 1 | shelf.closed);
			digest = MixDigest(digest, shelf.use);
			for (const uint32_t part : shelf.company_stock) digest = MixDigest(digest, part);
		}
	}
	digest = MixDigest(digest, PeepSitesDigest(town->index));
	/* One acceptance update a store, so a store whose intakes open or close together sends one news item. */
	std::ranges::sort(moved);
	const auto [first, last] = std::ranges::unique(moved);
	moved.erase(first, last);
	for (const TileIndex tile : moved) UpdateStoreStations(Industry::GetByTile(tile));
	return digest;
}

/**
 * Share in permille of the shelves of @p town's groceries, four to each, holding a shopper's portion of the food @p company delivered, or of any food
 * without a company. Nothing for a town with no grocery.
 */
uint PeepShelfShare(TownID town, std::optional<CompanyID> company)
{
	uint shelves = 0;
	uint holding = 0;
	const auto &stores = _peep_world.town_stores;
	for (auto it = stores.lower_bound({town, TileIndex{0}}); it != stores.end() && it->first == town; ++it) {
		for (const PeepShelf &shelf : _peep_world.stores.find(it->second)->second.shelves) {
			shelves++;
			const uint32_t held = company.has_value() ? shelf.company_stock[company->base()] : shelf.stock;
			if (held >= PEEP_SHOP_PORTION) holding++;
		}
	}
	return shelves > 0 ? holding * 1000 / shelves : 0;
}

/** Give the food and medicine @p company delivered, still on the shelves, to @p successor, which took it over, or to nobody for a successor that is none. */
void HandOverPeepShelves(CompanyID company, CompanyID successor)
{
	const auto hand_over = [&](PeepShelf &shelf) {
		const uint32_t part = std::exchange(shelf.company_stock[company.base()], 0);
		if (successor.base() < MAX_COMPANIES) shelf.company_stock[successor.base()] += part;
	};
	for (auto &[tile, store] : _peep_world.stores) std::ranges::for_each(store.shelves, hand_over);
	for (auto &[key, shelf] : _peep_world.ware_shelves) hand_over(shelf);
}

/**
 * Stores that disagree with the map: one off its grocery's work tile or missing from its town's list, a shelf whose perishable part or companies' parts
 * add up to more than its stock, a ware shelf at no store keeping that ware or a store missing one. Counts them.
 */
uint PeepStoresOff()
{
	uint off = 0;
	for (const auto &[tile, store] : _peep_world.stores) {
		const Industry *industry = IsTileType(tile, TileType::Industry) ? Industry::GetByTile(tile) : nullptr;
		auto crew = industry != nullptr ? _peep_world.crews.find(industry->index) : _peep_world.crews.end();
		const bool grocery = crew != _peep_world.crews.end() && crew->second.tile == tile && IsGrocery(industry);
		if (!grocery || !_peep_world.town_stores.contains({industry->town->index, tile})) off++;
		if (grocery && PeepStoreKindsOf(industry->type).Test(PeepStoreKind::Restaurant) != _peep_world.meal_groceries.contains(tile)) off++;
		for (const PeepShelf &shelf : store.shelves) {
			const uint64_t aged = std::accumulate(shelf.ages.begin(), shelf.ages.end(), uint64_t{0});
			const uint64_t owned = std::accumulate(shelf.company_stock.begin(), shelf.company_stock.end(), uint64_t{0});
			if (aged > shelf.stock || owned > shelf.stock) off++;
		}
	}
	if (_peep_world.town_stores.size() != _peep_world.stores.size() || _peep_world.store_blocks.size() != _peep_world.stores.size()) off++;
	if (std::ranges::any_of(_peep_world.meal_groceries, [](TileIndex tile) { return !_peep_world.stores.contains(tile); })) off++;
	/* A load rebuilds each grocery's use from the parts, so a drift desyncs a joining client. */
	btree::btree_map<TileIndex, uint64_t> uses;
	for (const auto &[key, part] : _peep_world.grocery_parts) {
		if (!Town::IsValidID(key.first) || !_peep_world.stores.contains(key.second) || part == 0) off++;
		uses[key.second] += part;
	}
	for (const auto &[tile, store] : _peep_world.stores) {
		auto use = uses.find(tile);
		const uint64_t sum = use != uses.end() ? use->second : 0;
		for (const PeepShelf &shelf : store.shelves) {
			if (shelf.use != std::min<uint64_t>(sum, UINT32_MAX)) off++;
		}
	}

	uint64_t errand_shelves = 0;
	uint64_t stocked_shelves = 0;
	for (const auto &[key, shelf] : _peep_world.ware_shelves) {
		const auto [tile, ware] = key;
		const Industry *industry = IsTileType(tile, TileType::Industry) ? Industry::GetByTile(tile) : nullptr;
		auto crew = industry != nullptr ? _peep_world.crews.find(industry->index) : _peep_world.crews.end();
		const bool keeps = crew != _peep_world.crews.end() && crew->second.tile == tile && KeepsWare(industry, ware);
		if (!keeps || !_peep_world.town_ware_shelves.contains({industry->town->index, ware, tile})) off++;
		const uint64_t aged = std::accumulate(shelf.ages.begin(), shelf.ages.end(), uint64_t{0});
		const uint64_t owned = std::accumulate(shelf.company_stock.begin(), shelf.company_stock.end(), uint64_t{0});
		if (aged > shelf.stock || owned > shelf.stock || ((owned > 0 || shelf.held) && ware != PeepWare::Medicine)) off++;
		const bool errand = keeps ? IsErrandShelf(industry, ware) : IsPeepErrandWare(ware);
		if (errand) errand_shelves++;
		if (errand && HoldsWarePortion(ware, shelf)) stocked_shelves++;
		if (errand != _peep_world.errand_shelves.contains({ware, tile})) off++;
		if ((errand && HoldsWarePortion(ware, shelf)) != _peep_world.stocked_shelves.contains({ware, tile})) off++;
	}
	if (_peep_world.town_ware_shelves.size() != _peep_world.ware_shelves.size()) off++;
	if (_peep_world.errand_shelves.size() != errand_shelves) off++;
	if (_peep_world.stocked_shelves.size() != stocked_shelves) off++;
	btree::btree_set<TileIndex> eateries(_peep_world.meal_groceries.begin(), _peep_world.meal_groceries.end());
	for (const auto &[key, shelf] : _peep_world.ware_shelves) {
		if (IsPeepMealWare(key.second)) eateries.insert(key.first);
	}
	if (_peep_world.eatery_blocks.size() != eateries.size()) off++;
	for (const auto &[index, wares] : _peep_world.errands) {
		const Peep *peep = index < _peep_world.peeps.size() ? &_peep_world.peeps[index] : nullptr;
		if (peep == nullptr || !IsErrand(peep->purpose) || peep->state == PeepState::Home || peep->state == PeepState::Free || wares.None()) off++;
	}
	if (!_peep_world.populated) return off;
	for (const Industry *industry : Industry::Iterate()) {
		auto crew = _peep_world.crews.find(industry->index);
		for (uint ware = 0; ware < PEEP_WARES; ware++) {
			if (!KeepsWare(industry, static_cast<PeepWare>(ware))) continue;
			if (crew == _peep_world.crews.end() || !_peep_world.ware_shelves.contains({crew->second.tile, static_cast<PeepWare>(ware)})) off++;
		}
	}
	return off;
}
