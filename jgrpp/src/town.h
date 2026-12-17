/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file town.h Base of the town class. */

#ifndef TOWN_H
#define TOWN_H

#include "misc/history_type.hpp"
#include "viewport_type.h"
#include "town_map.h"
#include "station_container.h"
#include "tilearea_type.h"
#include "subsidy_type.h"
#include "newgrf_storage.h"
#include "cargotype.h"
#include "table/strings.h"
#include "company_func.h"
#include "settings_type.h"
#include "core/tinystring_type.hpp"
#include "core/typed_container.hpp"
#include <array>
#include <memory>

template <typename T>
struct BuildingCounts {
	std::vector<T> id_count{};
	std::vector<T> class_count{};

	bool operator==(const BuildingCounts&) const = default;
};

static const uint CUSTOM_TOWN_NUMBER_DIFFICULTY  = 4; ///< value for custom town number in difficulty settings
static const uint CUSTOM_TOWN_MAX_NUMBER = 5000;      ///< this is the maximum number of towns a user can specify in customisation

static const uint TOWN_GROWTH_WINTER = 0xFFFFFFFE;    ///< The town only needs this cargo in the winter (any amount)
static const uint TOWN_GROWTH_DESERT = 0xFFFFFFFF;    ///< The town needs the cargo for growth when on desert (any amount)
static const uint16_t TOWN_GROWTH_RATE_NONE = 0xFFFF; ///< Special value for Town::growth_rate to disable town growth.
static const uint16_t MAX_TOWN_GROWTH_TICKS = 930;    ///< Max amount of original town ticks that still fit into uint16_t, about equal to UINT16_MAX / TOWN_GROWTH_TICKS but slightly less to simplify calculations

/** Settings for town council attitudes. */
enum TownCouncilAttitudes {
	TOWN_COUNCIL_LENIENT    = 0,
	TOWN_COUNCIL_TOLERANT   = 1,
	TOWN_COUNCIL_HOSTILE    = 2,
	TOWN_COUNCIL_PERMISSIVE = 3,
};

typedef Pool<Town, TownID, 64> TownPool;
extern TownPool _town_pool;

/** Flags controlling various town behaviours. */
enum class TownFlag : uint8_t {
	IsGrowing = 0, ///< Conditions for town growth are met. Grow according to Town::growth_rate.
//	HasChurch = 1, ///< There can be only one church by town. Replaced by church_count.
//	HasStadium = 2, ///< There can be only one stadium by town. Replaced by stadium_count.
	CustomGrowth = 3, ///< Growth rate is controlled by GS.
};

/** Bitset of \c TownFlag elements. */
using TownFlags = EnumBitSet<TownFlag, uint8_t>;

/** Data structure with cached data of towns. */
struct TownCache {
	uint32_t num_houses = 0;                                          ///< Amount of houses
	uint32_t population = 0;                                          ///< Current population of people
	TrackedViewportSign sign{};                                       ///< Location of name sign, UpdateVirtCoord updates this
	std::array<uint32_t, NUM_HOUSE_ZONES> squared_town_zone_radius{}; ///< UpdateTownRadius updates this given the house count
	BuildingCounts<uint16_t> building_counts{};                       ///< The number of each type of building in the town
};

/** Town setting override flags */
enum TownSettingOverrideFlags : uint8_t {
	TSOF_OVERRIDE_BEGIN                     = 0, // Begin marker
	TSOF_OVERRIDE_BUILD_ROADS               = 0,
	TSOF_OVERRIDE_BUILD_LEVEL_CROSSINGS     = 1,
	TSOF_OVERRIDE_BUILD_TUNNELS             = 2,
	TSOF_OVERRIDE_BUILD_INCLINED_ROADS      = 3,
	TSOF_OVERRIDE_GROWTH                    = 4,
	TSOF_OVERRIDE_BUILD_BRIDGES             = 5,
	TSOF_OVERRIDE_END, // End marker
};

/** A suburb that grows apart from its town's centre. Its houses belong to the town. */
struct TownSatellite {
	TileIndex xy = INVALID_TILE; ///< Where the suburb's growth starts.
	uint16_t houses = 0;         ///< Houses its growth built. They set how far its dense core reaches.
	uint8_t idle_steps = 0;      ///< Its growth steps in a row that built no house.
};

/** What named a town's district (DESIGN.md Station names, Districts). */
enum class TownDistrictSource : uint8_t {
	Satellite, ///< A satellite suburb, named when planted.
	Zone,      ///< The largest zone a step of residents laid.
};

/** A named neighbourhood of a town, whose label the map draws and whose name the stops inside it take. */
struct TownDistrict {
	TileIndex label = INVALID_TILE; ///< The tile its label stands on.
	TileArea reach{};               ///< Where a stop founded takes its name.
	uint8_t name = 0;               ///< Index into the district names, unique in its town.
	TownDistrictSource source = TownDistrictSource::Zone;
	uint8_t level = 0;              ///< The step of residents a zone district names, 0 for 3,000, else residents / 10,000.
	TrackedViewportSign sign{};     ///< NOSAVE: Where the label is drawn.
};

/** Town data structure. */
struct Town : TownPool::PoolItem<&_town_pool> {
	TileIndex xy = INVALID_TILE; ///< town center tile

	TownCache cache{}; ///< Container for all cacheable data.

	GrfID townnamegrfid{};               ///< NewGRF id that contains the name. O is not used.
	uint16_t townnametype = 0;           ///< The style of the name.
	uint32_t townnameparts = 0;          ///< Random number that give unique town name when passed to generator.
	TinyString name{};                   ///< Custom town name. If empty, the town was not renamed and uses the generated name.
	mutable std::string cached_name{};   ///< NOSAVE: Cache of the resolved name of the town, if not using a custom town name

	TownFlags flags{};                   ///< See #TownFlags.

	uint8_t override_flags = 0;          ///< Bitmask of enabled flag overrides. See #TownSettingOverrideFlags.
	uint8_t override_values = 0;         ///< Bitmask of flag override values. See #TownSettingOverrideFlags.
	TownTunnelMode build_tunnels{};      ///< If/when towns are allowed to build road tunnels (if TSOF_OVERRIDE_BUILD_TUNNELS set in override_flags)
	uint8_t max_road_slope = 0;          ///< Maximum number of consecutive sloped road tiles which towns are allowed to build (if TSOF_OVERRIDE_BUILD_INCLINED_ROADS set in override_flags)

	uint16_t church_count = 0;           ///< Number of church buildings in the town.
	uint16_t stadium_count = 0;          ///< Number of stadium buildings in the town.

	uint16_t noise_reached = 0;                   ///< level of noise that all the airports are generating

	CompanyMask statues{};                        ///< which companies have a statue?

	/* Company ratings. */
	CompanyMask have_ratings{};                   ///< which companies have a rating
	TypedIndexContainer<std::array<uint8_t, MAX_COMPANIES>, CompanyID> unwanted{}; ///< how many months companies aren't wanted by towns (bribe)
	CompanyID exclusivity = CompanyID::Invalid(); ///< which company has exclusivity
	uint8_t exclusive_counter;                    ///< months till the exclusivity expires
	TypedIndexContainer<std::array<int16_t, MAX_COMPANIES>, CompanyID, TypedIndexContainerPolicy::AllowInteger> ratings{}; ///< ratings of each company for this town
	uint8_t town_label_rating = 0;                ///< Label dependent on _local_company rating.

	struct SuppliedHistory {
		uint32_t production = 0; ///< Total produced
		uint32_t transported = 0; ///< Total transported

		uint8_t PctTransported() const
		{
			if (this->production == 0) return 0;
			return ClampTo<uint8_t>(this->transported * 256 / this->production);
		}
	};

	struct SuppliedCargo {
		CargoType cargo = INVALID_CARGO;
		HistoryData<SuppliedHistory> history{};

		SuppliedCargo() = default;
		SuppliedCargo(CargoType cargo) : cargo(cargo) {}
	};

	/** Individual data point for accepted cargo history. */
	struct AcceptedHistory {
		uint32_t accepted = 0; ///< Total accepted.
	};

	/** Storage for accepted cargo history. */
	struct AcceptedCargo {
		CargoType cargo = INVALID_CARGO; ///< Cargo type of accepted cargo.
		HistoryData<AcceptedHistory> history{}; ///< Histor data of accepted cargo.

		AcceptedCargo() = default;
		/**
		 * Construct AcceptedCargo.
		 * @param cargo Cargo type of this AcceptedCargo.
		 */
		AcceptedCargo(CargoType cargo) : cargo(cargo) {}
	};

	using SuppliedCargoes = std::vector<SuppliedCargo>; ///< Type for storage of all supplied cargo history.
	using AcceptedCargoes = std::vector<AcceptedCargo>; ///< Type for storage of all accepted cargo history.

	SuppliedCargoes supplied{};                                     ///< Cargo statistics about supplied cargo.
	AcceptedCargoes accepted{};                                     ///< Cargo statistics about accepted cargo.
	EnumIndexArray<TransportedCargoStat<uint16_t>, TownAcceptanceEffect, TownAcceptanceEffect::End> received{}; ///< Cargo statistics about received cargotypes.
	EnumIndexArray<uint32_t, TownAcceptanceEffect, TownAcceptanceEffect::End> goal{}; ///< Amount of cargo required for the town to grow.
	ValidHistoryMask valid_history = 0;                             ///< Mask of valid history records.

	EncodedString text{}; ///< General text with additional information.

	inline SuppliedCargo &GetOrCreateCargoSupplied(CargoType cargo)
	{
		assert(IsValidCargoType(cargo));
		auto it = std::ranges::lower_bound(this->supplied, cargo, std::less{}, &SuppliedCargo::cargo);
		if (it == std::end(this->supplied) || it->cargo != cargo) it = this->supplied.emplace(it, cargo);
		return *it;
	}

	inline SuppliedCargoes::const_iterator GetCargoSupplied(CargoType cargo) const
	{
		if (!IsValidCargoType(cargo)) return std::end(this->supplied);
		auto it = std::ranges::lower_bound(this->supplied, cargo, std::less{}, &SuppliedCargo::cargo);
		if (it == std::end(this->supplied) || it->cargo != cargo) return std::end(this->supplied);
		return it;
	}

	/**
	 * Get or create the storage for an accepted cargo.
	 * @param cargo Cargo type to get.
	 * @return Accepted cargo storage for the cargo type.
	 */
	inline AcceptedCargo &GetOrCreateCargoAccepted(CargoType cargo)
	{
		assert(IsValidCargoType(cargo));
		auto it = std::ranges::lower_bound(this->accepted, cargo, std::less{}, &AcceptedCargo::cargo);
		if (it == std::end(this->accepted) || it->cargo != cargo) it = this->accepted.emplace(it, cargo);
		return *it;
	}

	/**
	 * Get iterator to the storage for an accepted cargo.
	 * @param cargo Cargo type to get.
	 * @return Iterator to the cargo type or end of accepted cargo if it is not present.
	 */
	inline AcceptedCargoes::const_iterator GetCargoAccepted(CargoType cargo) const
	{
		if (!IsValidCargoType(cargo)) return std::end(this->accepted);
		auto it = std::ranges::lower_bound(this->accepted, cargo, std::less{}, &AcceptedCargo::cargo);
		if (it == std::end(this->accepted) || it->cargo != cargo) return std::end(this->accepted);
		return it;
	}

	inline uint8_t GetPercentTransported(CargoType cargo_type) const
	{
		auto it = this->GetCargoSupplied(cargo_type);
		if (it == std::end(this->supplied)) return 0;

		return it->history[LAST_MONTH].PctTransported();
	}

	StationList stations_near{};          ///< NOSAVE: List of nearby stations.

	uint16_t time_until_rebuild = 0;;     ///< time until we rebuild a house

	uint16_t grow_counter = 0;;           ///< counter to count when to grow, value is smaller than or equal to growth_rate
	uint16_t growth_rate = 0;;            ///< town growth rate

	uint8_t fund_buildings_months = 0;;   ///< fund buildings program in action?
	uint8_t road_build_months = 0;;       ///< fund road reconstruction in action?

	bool larger_town = false;             ///< if this is a larger town and should grow more quickly
	TownLayout layout{};                  ///< town specific road layout

	bool show_zone = false;               ///< NOSAVE: mark town to show the local authority zone in the viewports

	std::vector<TownSatellite> satellites{}; ///< Suburbs apart from the centre.
	std::vector<TownDistrict> districts{};   ///< Named districts, only ever added to, so an index into it is stable.
	TownID founder = TownID::Invalid();     ///< The town this hamlet split off from.
	TownCharacter character = TownCharacter::Country; ///< Scored from the land and industries round it, a hamlet's from its founder.
	uint32_t peep_founding = 0;             ///< Residents it had when peeps first moved in or when it was founded. Leaving never takes it below this.
	uint64_t zone_steps = 0;                ///< Bit per step of residents whose zones the town laid (DESIGN.md Quarter tiles and backyards).
	uint16_t home_misses = 0;               ///< Home tries of its own growth steps in a row that found no free plot. From #SLEEPER_NO_PLOT_MISSES a step finds none, and a boxed town that fills a garden or cuts a street sets the count back to that number.
	bool growth_retry = false;              ///< The last try of its own growth built nothing, so the next one is no new step and draws no sleeper.
	uint32_t peep_far_shoppers = 0;         ///< Residents past the shopping walk from every grocery, as its home step or store step last counted. The store step counts again only where this reaches FAR_SHOPPERS_FOR_GROCERY.

	std::vector<PersistentStorage *> psa_list{};

	std::vector<struct IndustryLocationCacheEntry> industry_cache; ///< NOSAVE: Industry type and location cache

	/**
	 * Creates a new town.
	 * @param index the index within the town pool
	 * @param tile center tile of the town
	 */
	Town(TownID index, TileIndex tile = INVALID_TILE);

	/** Destroy the town. */
	~Town();

	void InitializeLayout(TownLayout layout);

	void UpdateLabel();
	uint64_t LabelParam2() const;

	/**
	 * Calculate the max town noise.
	 * The value is counted using the population divided by the content of the
	 * entry in town_noise_population corresponding to the town's tolerance.
	 * @return the maximum noise level the town will tolerate.
	 */
	inline uint16_t MaxTownNoise() const
	{
		if (_settings_game.difficulty.town_council_tolerance == TOWN_COUNCIL_PERMISSIVE) return UINT16_MAX;

		if (this->cache.population == 0) return 0; // no population? no noise

		/* 3 is added (the noise of the lowest airport), so the  user can at least build a small airfield. */
		return ClampTo<uint16_t>((this->cache.population / _settings_game.economy.town_noise_population[_settings_game.difficulty.town_council_tolerance]) + 3);
	}

	void UpdateVirtCoord(bool only_if_label_changed = false);

	inline std::string_view GetCachedName() const
	{
		if (!this->name.empty()) return this->name;
		if (this->cached_name.empty()) this->FillCachedName();
		return this->cached_name;
	}

	inline bool IsTownGrowthDisabledByOverride() const
	{
		return !(HasBit(this->override_flags, TSOF_OVERRIDE_GROWTH) ? HasBit(this->override_values, TSOF_OVERRIDE_GROWTH) : _settings_game.economy.default_allow_town_growth);
	}

	inline bool GetAllowBuildRoads() const
	{
		return HasBit(this->override_flags, TSOF_OVERRIDE_BUILD_ROADS) ? HasBit(this->override_values, TSOF_OVERRIDE_BUILD_ROADS) : _settings_game.economy.allow_town_roads;
	}

	inline bool GetAllowBuildLevelCrossings() const
	{
		return HasBit(this->override_flags, TSOF_OVERRIDE_BUILD_LEVEL_CROSSINGS) ? HasBit(this->override_values, TSOF_OVERRIDE_BUILD_LEVEL_CROSSINGS) : _settings_game.economy.allow_town_level_crossings;
	}

	inline bool GetAllowBuildBridges() const
	{
		return HasBit(this->override_flags, TSOF_OVERRIDE_BUILD_BRIDGES) ? HasBit(this->override_values, TSOF_OVERRIDE_BUILD_BRIDGES) : _settings_game.economy.allow_town_bridges;
	}

	inline TownTunnelMode GetBuildTunnelMode() const
	{
		return HasBit(this->override_flags, TSOF_OVERRIDE_BUILD_TUNNELS) ? this->build_tunnels : _settings_game.economy.town_build_tunnels;
	}

	inline uint8_t GetBuildMaxRoadSlope() const
	{
		return HasBit(this->override_flags, TSOF_OVERRIDE_BUILD_INCLINED_ROADS) ? this->max_road_slope : _settings_game.economy.town_max_road_slope;
	}

	static inline Town *GetByTile(TileIndex tile)
	{
		return Town::Get(GetTownIndex(tile));
	}

	static Town *GetRandom();
	static void PostDestructor(size_t index);

private:
	void FillCachedName() const;
};

uint32_t GetWorldPopulation();

void UpdateAllTownVirtCoords();
void ClearAllTownCachedNames();
void ShowTownViewWindow(TownID town);
void ExpandTown(Town *t);

void RebuildTownKdtree();

/** Special values for town list window for the data parameter of #InvalidateWindowData. */
enum TownDirectoryInvalidateWindowData {
	TDIWD_FORCE_REBUILD,
	TDIWD_POPULATION_CHANGE,
	TDIWD_FORCE_RESORT,
	TDIWD_SHOW_GROWTH_CHANGE,
};

TileIndexDiff GetHouseNorthPart(HouseID &house);

Town *CalcClosestTownFromTile(TileIndex tile, uint threshold = UINT_MAX);

void ResetHouses();

void ClearTownHouse(Town *t, TileIndex tile);
bool RenewTownHouse(Town *t, TileIndex tile, bool rebuild);

/* Town building steps the peeps' town code (peeps/peep_town.cpp) builds on. */
enum class CanBuildHouseHereFlag : uint8_t {
	NoSlope,         ///< are slopes (foundations) disallowed
	Replace,         ///< replace existing house
	IgnoreRoadTypes, ///< ignore road types
};
using CanBuildHouseHereFlags = EnumBitSet<CanBuildHouseHereFlag, uint8_t>;
CommandCost CanBuildHouseHere(const TileArea &ta, TownID town, int maxz, CanBuildHouseHereFlags flags);
CommandCost IsHouseTypeAllowed(HouseID house, bool above_snowline, HouseZone zone);
CommandCost IsAnotherHouseTypeAllowedInTown(Town *t, HouseID house);
bool TownLayoutAllowsHouseHere(Town *t, const TileArea &ta, TownExpandModes modes);
bool TownLayoutKeepsStreets(const Town *t, const TileArea &ta, TownExpandModes modes);
CommandCost CheckCanBuildHouse(HouseID house, const Town *t);
void BuildTownHouse(Town *t, TileIndex tile, const HouseSpec *hs, HouseID house, uint8_t random_bits, bool house_completed, bool is_protected);
void FinishTownHouse(TileIndex north);
bool CanTownPlaceContainer(Town *t, TileIndex tile);
CommandCost TownCanBePlacedHere(TileIndex tile, bool city, bool check_surrounding);
bool IsTileAlignedToGrid(TileIndex tile, TownLayout layout);
bool IsTownGrowthRoad(const Town *t, TileIndex tile);
bool GrowTownFrom(Town *t, TileIndex centre, uint houses, TownExpandModes modes);
bool GrowTownMainRoad(Town *t, TileIndex from, DiagDirection dir, std::span<const TileIndex> along);
void MakeMainRoadTile(TileIndex tile);
bool MainRoadTakesStreet(TileIndex tile, RoadBits pieces, RoadType rt);
bool BuildTownBridge(TileIndex tile, TileIndex bridge_tile, RoadType rt);
bool CanBuildTownBridge(TileIndex tile, TileIndex bridge_tile, RoadType rt);
Town *FoundHamletTown(TileIndex site, uint32_t townnameparts, TownLayout layout, TownID founder);
void ChangeTownPopulation(Town *t, int mod);
void UpdateTownMaxPass(Town *t);
void UpdateTownRadius(Town *t);
void UpdateTownRadii();
Town *ClosestTownFromTile(TileIndex tile, uint threshold);
void ChangeTownRating(Town *t, int add, int max, DoCommandFlags flags);
HouseZone GetTownRadiusGroup(const Town *t, TileIndex tile);
bool KeepsCountryVerge(const Town *t, Roadside roadside);
void SetTownRatingTestMode(bool mode);

/** The companies with stations near a town, as the monthly rating step and the Local authority window read them. */
struct TownStationCompanies {
	CompanyMask present; ///< With any station near the town.
	CompanyMask active;  ///< With a station near the town that loaded or unloaded in the last 20 days.
	CompanyMask heard;   ///< With an airport whose approach strips pass over the town's homes, wherever it stands.
	TypedIndexContainer<std::array<int, MAX_COMPANIES>, CompanyID> noise{}; ///< Rating points the company's airport noise over the town's homes takes.
};
TownStationCompanies GetTownStationCompanies(const Town *t);
uint GetDefaultTownsForMapSize();
bool GenerateTowns(TownLayout layout, std::optional<uint> number = std::nullopt);
Town *TryGenerateNamedTownAroundTile(TileIndex target_tile, TownSize size, bool city, TownLayout layout, std::string_view name);
const CargoSpec *FindFirstCargoWithTownAcceptanceEffect(TownAcceptanceEffect effect);
CargoArray GetAcceptedCargoOfHouse(const HouseSpec *hs);

/**
 * Set the default name for a depot/waypoint
 * @tparam T The type/class to make a default name for
 * @param obj The object/instance we want to find the name for
 */
template <class T>
void MakeDefaultName(T *obj)
{
	/* We only want to set names if it hasn't been set before, or when we're calling from afterload. */
	assert(obj->name.empty() || obj->town_cn == UINT16_MAX);

	obj->town = ClosestTownFromTile(obj->xy, UINT_MAX);

	/* Find first unused number belonging to this town. This can never fail,
	 * as long as there can be at most 65535 waypoints/depots in total.
	 *
	 * This does 'n * m' search, but with 32bit 'used' bitmap, it needs at
	 * most 'n * (1 + ceil(m / 32))' steps (n - number of waypoints in pool,
	 * m - number of waypoints near this town).
	 * Usually, it needs only 'n' steps.
	 *
	 * If it wasn't using 'used' and 'idx', it would just search for increasing 'next',
	 * but this way it is faster */

	uint32_t used = 0; // bitmap of used waypoint numbers, sliding window with 'next' as base
	uint32_t next = 0; // first number in the bitmap
	uint32_t idx  = 0; // index where we will stop
	uint32_t cid  = 0; // current index, goes to T::GetPoolSize()-1, then wraps to 0

	do {
		T *lobj = T::GetIfValid(cid);

		/* check only valid waypoints... */
		if (lobj != nullptr && obj != lobj) {
			/* only objects within the same city and with the same type */
			if (lobj->town == obj->town && lobj->IsOfType(obj)) {
				/* if lobj->town_cn < next, uint will overflow to '+inf' */
				uint i = (uint)lobj->town_cn - next;

				if (i < 32) {
					SetBit(used, i); // update bitmap
					if (i == 0) {
						/* shift bitmap while the lowest bit is '1';
						 * increase the base of the bitmap too */
						do {
							used >>= 1;
							next++;
						} while (HasBit(used, 0));
						/* when we are at 'idx' again at end of the loop and
						 * 'next' hasn't changed, then no object had town_cn == next,
						 * so we can safely use it */
						idx = cid;
					}
				}
			}
		}

		cid++;
		if (cid == T::GetPoolSize()) cid = 0; // wrap to zero...
	} while (cid != idx);

	obj->town_cn = (uint16_t)next; // set index...
}

/*
 * Converts original town ticks counters to plain game ticks. Note that
 * tick 0 is a valid tick so actual amount is one more than the counter value.
 */
inline uint16_t TownTicksToGameTicks(uint16_t ticks)
{
	return (std::min(ticks, MAX_TOWN_GROWTH_TICKS) + 1) * TOWN_GROWTH_TICKS - 1;
}


RoadType GetTownStreetRoadType();
RoadType GetTownMainRoadType();
bool IsTownRoadType(RoadType rt);
void InvalidateTownRoadTypes();
bool CheckTownRoadTypes();
std::span<const DrawBuildingsTileStruct> GetTownDrawTileData();
bool MayTownModifyRoad(TileIndex tile);

#endif /* TOWN_H */
