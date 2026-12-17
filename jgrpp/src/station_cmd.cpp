/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file station_cmd.cpp Handling of station tiles. */

#include "stdafx.h"
#include "aircraft.h"
#include "airport_look.h"
#include "airport_modular.h"
#include "bridge_map.h"
#include "road_func.h"
#include "viewport_func.h"
#include "viewport_kdtree.h"
#include "window_gui.h"
#include "zoom_func.h"
#include "command_func.h"
#include "town.h"
#include "news_func.h"
#include "train.h"
#include "ship.h"
#include "roadveh.h"
#include "industry.h"
#include "newgrf_cargo.h"
#include "newgrf_debug.h"
#include "newgrf_station.h"
#include "newgrf_canal.h" /* For the buoy */
#include "pathfinder/yapf/yapf_cache.h"
#include "road_internal.h" /* For drawing catenary/checking road removal */
#include "autoslope.h"
#include "water.h"
#include "tilehighlight_func.h"
#include "strings_func.h"
#include "clear_func.h"
#include "clear_map.h"
#include "date_func.h"
#include "vehicle_func.h"
#include "string_func.h"
#include "animated_tile_func.h"
#include "elrail_func.h"
#include "station_base.h"
#include "station_cmd.h"
#include "motorway.h"
#include "station_container.h"
#include "station_func.h"
#include "station_kdtree.h"
#include "road_bay.h"
#include "road_yard.h"
#include "roadstop_base.h"
#include "newgrf_railtype.h"
#include "newgrf_roadtype.h"
#include "waypoint_base.h"
#include "waypoint_cmd.h"
#include "waypoint_func.h"
#include "pbs.h"
#include "debug.h"
#include "core/random_func.hpp"
#include "core/container_func.hpp"
#include "company_base.h"
#include "table/airporttile_ids.h"
#include "newgrf_airporttiles.h"
#include "order_backup.h"
#include "newgrf_house.h"
#include "company_gui.h"
#include "linkgraph/linkgraph_base.h"
#include "linkgraph/refresh.h"
#include "zoning.h"
#include "tunnelbridge_map.h"
#include "cheat_type.h"
#include "newgrf_roadstop.h"
#include "core/math_func.hpp"
#include "landscape_cmd.h"
#include "rail_cmd.h"
#include "tile_cmd.h"
#include "road_layout_func.h"

#include "widgets/station_widget.h"
#include "widgets/misc_widget.h"

#include "table/strings.h"

#include "3rdparty/cpp-btree/btree_map.h"
#include "3rdparty/cpp-btree/btree_set.h"
#include "3rdparty/robin_hood/robin_hood.h"

#include <bitset>

#include "peeps/peep.h"

#include "peeps/peep_walk.h"
#include "peeps/peep_town.h"
#include "peeps/peep_district.h"

#include "road_light.h"

#include "safeguards.h"

static StationSpec::TileFlags GetStationTileFlags(StationGfx gfx, const StationSpec *statspec);

bool _town_noise_no_update = false;

/**
 * Check whether the given tile is a hangar.
 * @param t the tile to of whether it is a hangar.
 * @pre IsTileType(t, TileType::Station)
 * @return true if and only if the tile is a hangar.
 */
bool IsHangar(TileIndex t)
{
	assert_tile(IsTileType(t, TileType::Station), t);

	/* If the tile isn't an airport there's no chance it's a hangar. */
	if (!IsAirport(t)) return false;
	if (IsModularAirportTile(t)) return GetAirportPieceKind(t) == AirportPiece::Hangar;

	const Station *st = Station::GetByTile(t);
	const AirportSpec *as = st->airport.GetSpec();

	for (const auto &depot : as->depots) {
		if (st->airport.GetRotatedTileFromOffset(depot.ti) == TileIndex(t)) return true;
	}

	return false;
}

/**
 * Look for a station owned by the given company around the given tile area.
 * @param ta the area to search over
 * @param closest_station the closest owned station found so far
 * @param company the company whose stations to look for
 * @param st to 'return' the found station
 * @return Succeeded command (if zero or one station found) or failed command (for two or more stations found).
 */
template <class T, class F>
CommandCost GetStationAround(TileArea ta, StationID closest_station, CompanyID company, T **st, F filter)
{
	ta.Expand(1);

	/* check around to see if there are any stations there owned by the company */
	for (TileIndex tile_cur : ta) {
		if (IsTileType(tile_cur, TileType::Station)) {
			StationID t = GetStationIndex(tile_cur);
			if (!T::IsValidID(t) || T::Get(t)->owner != company || !filter(T::Get(t))) continue;
			if (closest_station == StationID::Invalid()) {
				closest_station = t;
			} else if (closest_station != t) {
				return CommandCost(STR_ERROR_ADJOINS_MORE_THAN_ONE_EXISTING);
			}
		}
	}
	*st = (closest_station == StationID::Invalid()) ? nullptr : T::Get(closest_station);
	return CommandCost();
}

/**
 * Function to check whether the given tile matches some criterion.
 * @param tile the tile to check
 * @return true if it matches, false otherwise
 */
typedef bool (*CMSAMatcher)(TileIndex tile);

/**
 * Counts the numbers of tiles matching a specific type in the area around
 * @param tile the center tile of the 'count area'
 * @param cmp the comparator/matcher (@see CMSAMatcher)
 * @return the number of matching tiles around
 */
static int CountMapSquareAround(TileIndex tile, CMSAMatcher cmp)
{
	int num = 0;

	for (int dx = -3; dx <= 3; dx++) {
		for (int dy = -3; dy <= 3; dy++) {
			TileIndex t = TileAddWrap(tile, dx, dy);
			if (t != INVALID_TILE && cmp(t)) num++;
		}
	}

	return num;
}

/**
 * Check whether the tile is water.
 * @param tile the tile to investigate.
 * @return true if and only if the tile is a water tile
 */
static bool CMSAWater(TileIndex tile)
{
	return IsTileType(tile, TileType::Water) && IsWater(tile);
}

/** Station types a station could be named after. The first six are the bits of a NewGRF extra name's flags. */
enum class StationNaming : uint8_t {
	Rail,     ///< Railway station.
	Bus,      ///< Bus or tram stop.
	Airport,  ///< Airport for fixed wing aircraft.
	Oilrig,   ///< Heliport of an oilrig.
	Dock,     ///< Ship dock.
	Heliport, ///< Standalone heliport.
	Truck,    ///< Truck stop, which takes the Bus flag of an extra name.
	Airfield, ///< Airport with a short strip, which takes the Airport flag of an extra name.
};

/** The bit of a NewGRF extra station name's flags that allows it for @p name_class. */
static uint ExtraNameFlag(StationNaming name_class)
{
	if (name_class == StationNaming::Truck) return to_underlying(StationNaming::Bus);
	if (name_class == StationNaming::Airfield) return to_underlying(StationNaming::Airport);
	return to_underlying(name_class);
}

/** The test console's name for @p name_class. */
static std::string_view StationNamingName(StationNaming name_class)
{
	switch (name_class) {
		case StationNaming::Rail: return "rail";
		case StationNaming::Bus: return "bus";
		case StationNaming::Airport: return "airport";
		case StationNaming::Oilrig: return "oilrig";
		case StationNaming::Dock: return "dock";
		case StationNaming::Heliport: return "heliport";
		case StationNaming::Truck: return "truck";
		case StationNaming::Airfield: return "airfield";
	}
	NOT_REACHED();
}

/** The station words, in their own saved block past the stock names (DESIGN.md Station names). */
static constexpr StringID STR_SV_STNAME_WORDS_FIRST = STR_SV_STNAME_PLAZA;
static constexpr StringID STR_SV_STNAME_WORDS_END = STR_SV_STNAME_RING + 1;
static_assert((STR_STATION_WORD_RING - STR_STATION_WORD_PLAZA).base() == (STR_SV_STNAME_RING - STR_SV_STNAME_PLAZA).base());

/** The words a bus or tram stop takes in this order once no landmark names it. */
static constexpr StringID STREET_WORDS[] = {
	STR_SV_STNAME_MAIN_STREET,
	STR_SV_STNAME_ROYAL_STREET,
	STR_SV_STNAME_NEW_STREET,
	STR_SV_STNAME_AVENUE,
	STR_SV_STNAME_PROMENADE,
	STR_SV_STNAME_ROUNDABOUT,
	STR_SV_STNAME_CHURCH_STREET,
	STR_SV_STNAME_OLD_ROAD,
};

/** Information to handle station action 0 property 24 correctly */
struct StationNameInformation {
	static constexpr uint STOCK_NAMES = (STR_SV_STNAME_FALLBACK - STR_SV_STNAME).base();
	static constexpr uint WORD_NAMES = (STR_SV_STNAME_WORDS_END - STR_SV_STNAME_WORDS_FIRST).base();

	std::bitset<STOCK_NAMES + WORD_NAMES> used_names; ///< Used default station suffixes and station words.
	std::bitset<NUM_INDUSTRYTYPES> indtypes; ///< Bit set indicating when an industry type has been found.

	/** The bit of @p str in #used_names, if it is a name a town uses once. */
	static std::optional<uint> NameBit(StringID str)
	{
		if (IsInsideMM(str, STR_SV_STNAME, STR_SV_STNAME_FALLBACK)) return (str - STR_SV_STNAME).base();
		if (IsInsideMM(str, STR_SV_STNAME_WORDS_FIRST, STR_SV_STNAME_WORDS_END)) return STOCK_NAMES + (str - STR_SV_STNAME_WORDS_FIRST).base();
		return std::nullopt;
	}

	/**
	 * Is the given station name available, and not already used?
	 * @param str The station name to check.
	 * @return \c true iff the name has not been used and is available.
	 */
	bool IsAvailable(StringID str) const
	{
		const std::optional<uint> bit = NameBit(str);
		assert(bit.has_value());
		return !this->used_names.test(*bit);
	}

	/**
	 * Mark the given station name as used.
	 * @param str The station name to mark used.
	 */
	void SetUsed(StringID str)
	{
		const std::optional<uint> bit = NameBit(str);
		assert(bit.has_value());
		this->used_names.set(*bit);
	}
};

/** Tiles round a station within which a landmark names it (DESIGN.md Station names). */
static constexpr uint STATION_LANDMARK_RADIUS = 4;
/** A station with no house this near stands outside the built-up area, the reach a town zone keeps from its houses. */
static constexpr uint STATION_BUILT_UP_REACH = 6;
/** Tiles round a dock searched for the water it serves. */
static constexpr uint STATION_DOCK_WATER_RADIUS = 2;
/** Most tiles of a water body the sea test floods before it calls it the sea, since a lake this big reads as an inland sea. */
static constexpr size_t STATION_LAKE_MOST_TILES = 65536;
/** Height levels above its town's centre from which a station stands on a hill. */
static constexpr int STATION_HILL_LEVELS = 2;

/** Whether @p tile holds water of the sea class, which a lake has too. */
static bool IsSeaClassWater(TileIndex tile)
{
	return HasTileWaterGround(tile) && GetWaterClass(tile) == WaterClass::Sea;
}

/**
 * The sea class water the sea test flooded while naming one station, each tile tagged with its body, so a body is
 * flooded once however many of its tiles lie near the station.
 */
class StationWaters {
public:
	/** @p scanned is the part of the map the naming looks at, flooded before any tile past it. */
	explicit StationWaters(const TileArea &scanned) : scanned(scanned) {}

	/** Whether the sea class water holding @p start is the sea, since a lake keeps away from the map's edge. */
	bool IsSea(TileIndex start)
	{
		if (const auto known = this->body_of.find(start); known != this->body_of.end()) return this->sea[known->second];
		const uint32_t body = static_cast<uint32_t>(this->sea.size());
		this->sea.push_back(false);
		auto answer = [&](bool sea) {
			this->sea[body] = sea;
			return sea;
		};
		this->body_of.emplace(start, body);
		/* The scanned tiles go first, so one flood tags all the water near the station before it heads off to the edge. */
		std::vector<TileIndex> scanned_tiles{start};
		std::vector<TileIndex> outer_tiles;
		size_t flooded = 1;
		while (!scanned_tiles.empty() || !outer_tiles.empty()) {
			std::vector<TileIndex> &tiles = scanned_tiles.empty() ? outer_tiles : scanned_tiles;
			const TileIndex tile = tiles.back();
			tiles.pop_back();
			if (DistanceFromEdge(tile) <= 2 || flooded >= STATION_LAKE_MOST_TILES) return answer(true);
			for (DiagDirection dir : EnumRange(DiagDirection::End)) {
				const TileIndex next = TileAddByDiagDir(tile, dir);
				if (!IsValidTile(next) || !IsSeaClassWater(next)) continue;
				const auto [tagged, added] = this->body_of.emplace(next, body);
				if (!added) {
					if (tagged->second != body) return answer(this->sea[tagged->second]);
					continue;
				}
				flooded++;
				(this->scanned.Contains(next) ? scanned_tiles : outer_tiles).push_back(next);
			}
		}
		return answer(false);
	}

private:
	TileArea scanned;
	btree::btree_map<TileIndex, uint32_t> body_of; ///< Each flooded tile's body, an index into #sea.
	std::vector<bool> sea; ///< Whether each body is the sea.
};

/** A thing of note near a station that can name it, with what it is for the test console. */
struct StationLandmark {
	StringID word = STR_NULL;
	std::string_view what;
	TileIndex tile = INVALID_TILE;
};

/**
 * The landmark @p tile holds, if any.
 * @param tile The tile to look at.
 * @param[in,out] waters The water flooded near the station so far.
 * @param zones_only Whether to look at town zones only.
 * @return The landmark, with no word when the tile holds none.
 */
static StationLandmark LandmarkAt(TileIndex tile, StationWaters &waters, bool zones_only)
{
	switch (TownZoneAt(tile)) {
		case TownZoneKind::Green: return {STR_SV_STNAME_PARK, "green strip", tile};
		case TownZoneKind::Allotment: return {STR_SV_STNAME_ALLOTMENTS, "allotments", tile};
		case TownZoneKind::Warehouse: return {STR_SV_STNAME_ESTATE, "warehouse zone", tile};
		case TownZoneKind::Pitch: return {STR_SV_STNAME_SPORTS, "pitch", tile};
		case TownZoneKind::Works:
		case TownZoneKind::Rows: return {STR_SV_STNAME_WORKS, "works quarter", tile};
		default: break;
	}
	if (zones_only) return {};
	switch (GetTileType(tile)) {
		case TileType::Industry: {
			const PeepStoreKinds kinds = PeepStoreKindsOf(GetIndustryType(tile));
			if (kinds.Test(PeepStoreKind::Hospital)) return {STR_SV_STNAME_HOSPITAL, "hospital", tile};
			if (kinds.Test(PeepStoreKind::University)) return {STR_SV_STNAME_UNIVERSITY, "university", tile};
			if (kinds.Test(PeepStoreKind::School)) return {STR_SV_STNAME_SCHOOL, "school", tile};
			if (kinds.Any({PeepStoreKind::Grocery, PeepStoreKind::GeneralStore})) return {STR_SV_STNAME_MARKET, "grocery or general store", tile};
			return {};
		}
		case TileType::House: {
			/* Beds count on the north tile only, so a hotel names a station that reaches any of its tiles. */
			HouseID house = GetHouseType(tile);
			GetHouseNorthPart(house);
			if (HouseBeds(HouseSpec::Get(house)) > 0) return {STR_SV_STNAME_HOTELS, "hotel", tile};
			return {};
		}
		case TileType::TunnelBridge:
			if (IsBridge(tile)) return {STR_SV_STNAME_BRIDGE, "bridge", tile};
			return {};
		case TileType::Water: {
			if (IsRiver(tile)) return {STR_SV_STNAME_RIVERSIDE, "river", tile};
			if (!IsSeaClassWater(tile)) return {};
			if (waters.IsSea(tile)) return {STR_SV_STNAME_BEACH, "sea", tile};
			return {STR_SV_STNAME_RIVERSIDE, "lake", tile};
		}
		case TileType::Station:
			if (IsRailStationTile(tile)) return {STR_SV_STNAME_STATION, "rail station", tile};
			return {};
		default:
			return {};
	}
}

/** The landmarks on and round @p area, nearest first, or only its town zones when @p zones_only. */
static std::vector<StationLandmark> ListStationLandmarks(const TileArea &area, bool zones_only)
{
	std::vector<StationLandmark> landmarks;
	TileArea scanned = area;
	scanned.Expand(STATION_LANDMARK_RADIUS);
	StationWaters waters(scanned);
	auto add = [&](TileIndex tile) {
		StationLandmark landmark = LandmarkAt(tile, waters, zones_only);
		if (landmark.word != STR_NULL) landmarks.push_back(landmark);
	};
	for (TileIndex tile : area) add(tile);
	for (TileIndex tile : SpiralTileSequence(TileAddByDir(area.tile, Direction::N), STATION_LANDMARK_RADIUS, area.w, area.h)) add(tile);
	return landmarks;
}

/** Whether a house of any town stands within #STATION_BUILT_UP_REACH of @p area. */
static bool IsBuiltUpAround(const TileArea &area)
{
	TileArea reach = area;
	reach.Expand(STATION_BUILT_UP_REACH);
	for (TileIndex tile : reach) {
		if (IsTileType(tile, TileType::House)) return true;
	}
	return false;
}

/**
 * The tile where ships stop at the one dock on @p area: past its flat tile, away from its slope. A dock being built
 * already had its water cleared, so this is the only water of its own a new dock still shows.
 * @return The tile, or INVALID_TILE when @p area is not a single dock.
 */
static TileIndex DockWaterTile(const TileArea &area)
{
	if (area.w * area.h != 2) return INVALID_TILE;
	const int dx = area.w == 2 ? 1 : 0;
	const int dy = area.h == 2 ? 1 : 0;
	const TileIndex low = area.tile;
	const TileIndex high = TileAddXY(low, dx, dy);
	const bool low_flat = IsTileFlat(low);
	const bool high_flat = IsTileFlat(high);
	if (high_flat && !low_flat) return TileAddWrap(high, dx, dy);
	if (low_flat && !high_flat) return TileAddWrap(low, -dx, -dy);
	return INVALID_TILE;
}

/** Whether the dock on @p area serves the sea, by its own water or else the nearest: a river, canal or lake does not. */
static bool IsSeaDock(const TileArea &area)
{
	TileArea scanned = area;
	scanned.Expand(STATION_DOCK_WATER_RADIUS);
	StationWaters waters(scanned);
	auto sea_at = [&](TileIndex tile) -> std::optional<bool> {
		if (!HasTileWaterGround(tile)) return std::nullopt;
		if (GetWaterClass(tile) != WaterClass::Sea) return false;
		return waters.IsSea(tile);
	};
	if (const TileIndex own = DockWaterTile(area); own != INVALID_TILE) {
		if (const std::optional<bool> sea = sea_at(own)) return *sea;
	}
	for (TileIndex tile : area) {
		if (const std::optional<bool> sea = sea_at(tile)) return *sea;
	}
	for (TileIndex tile : SpiralTileSequence(TileAddByDir(area.tile, Direction::N), STATION_DOCK_WATER_RADIUS, area.w, area.h)) {
		if (const std::optional<bool> sea = sea_at(tile)) return *sea;
	}
	return false;
}

/** The names the other stations of a town hold, which a station's word must not repeat. */
struct StationTownNames {
	StationNameInformation sni{};
	std::bitset<MAX_EXTRA_STATION_NAMES> extra_names;
	std::bitset<UINT8_MAX + 1> taken_districts;
	std::vector<TownID> taken_neighbours;
};

/** The names the stations of @p st's town hold, counting @p st's own only when @p force_change. */
static StationTownNames CollectStationTownNames(const Station *st, bool force_change)
{
	StationTownNames names;
	for (const Station *s : Station::Iterate()) {
		if ((!force_change && s == st) || s->town != st->town) continue;
		if (s->string_id == STR_SV_STNAME_DISTRICT) names.taken_districts.set(s->name_district);
		if (s->string_id == STR_SV_STNAME_ROAD) names.taken_neighbours.push_back(s->name_neighbour);
		if (s->indtype != IT_INVALID) {
			names.sni.indtypes[s->indtype] = true;
			StringID name = GetIndustrySpec(s->indtype)->station_name;
			if (name != STR_UNDEFINED) {
				/* Filter for other industrytypes with the same name */
				for (IndustryType it = 0; it < NUM_INDUSTRYTYPES; it++) {
					const IndustrySpec *indsp = GetIndustrySpec(it);
					if (indsp->enabled && indsp->station_name == name) names.sni.indtypes[it] = true;
				}
			}
			continue;
		}
		if (s->extra_name_index < MAX_EXTRA_STATION_NAMES) {
			names.extra_names.set(s->extra_name_index);
		}
		StringID str = s->string_id;
		if (str == STR_SV_STNAME_FOREST) str = STR_SV_STNAME_WOODS;
		/* Stock Halt and Heights read as the new Halt and Heights in English, so a save from before them gets neither twice. */
		if (str == STR_SV_STNAME_HALT) str = STR_SV_STNAME_RAIL_HALT;
		if (str == STR_SV_STNAME_HEIGHTS) str = STR_SV_STNAME_HILL;
		if (StationNameInformation::NameBit(str).has_value()) names.sni.SetUsed(str);
	}
	return names;
}

/**
 * The industry @p built_for, else the nearest industry within 7 tiles of @p tile, whose type gives station names, unless
 * a station of the town already carries that type's name. Finding any such industry marks the Oilfield and Mines words
 * used in @p sni.
 * @return The industry type and its tile, if one names the station.
 */
static std::optional<std::pair<IndustryType, TileIndex>> FindNamingIndustry(TileIndex tile, StationNameInformation &sni, IndustryID built_for)
{
	/* A stop built for an industry is named for it or by its town, never for a neighbour it may not serve (DESIGN.md Freight reach of a stop). */
	if (const Industry *built = Industry::GetIfValid(built_for)) {
		const IndustrySpec *indsp = GetIndustrySpec(built->type);
		if (indsp->station_name == STR_UNDEFINED) return std::nullopt;
		sni.SetUsed(STR_SV_STNAME_OILFIELD);
		sni.SetUsed(STR_SV_STNAME_MINES);
		if (sni.indtypes[built->type] || indsp->station_name == STR_NULL) return std::nullopt;
		return std::pair{built->type, built->location.tile};
	}
	for (TileIndex indtile : SpiralTileSequence(tile, 7)) {
		if (!IsTileType(indtile, TileType::Industry)) continue;

		/* If the station name is undefined it means that it doesn't name a station */
		IndustryType indtype = GetIndustryType(indtile);
		const IndustrySpec *indsp = GetIndustrySpec(indtype);
		if (indsp->station_name == STR_UNDEFINED) continue;

		/* In all cases if an industry that provides a name is found two of
		 * the standard names will be disabled. */
		sni.SetUsed(STR_SV_STNAME_OILFIELD);
		sni.SetUsed(STR_SV_STNAME_MINES);
		if (sni.indtypes[indtype]) continue;

		/* STR_NULL means it only disables oil rig/mines */
		if (indsp->station_name != STR_NULL) return std::pair{indtype, indtile};
		break;
	}
	return std::nullopt;
}

/** A word the founding order offers a station, or a point in that order where a NewGRF extra name may name it. */
struct StationWordOffer {
	enum class Slot : uint8_t {
		Word,        ///< A word that fits.
		ExtraChance, ///< An extra name, by chance.
		ExtraLast,   ///< An extra name, once no word was free.
	};

	Slot slot = Slot::Word;
	StationWordIdea idea{};
	std::string_view rule; ///< The step of the kind's list that offers it, for the test console.
	StationLandmark landmark{};
};

/**
 * Offer each word that fits @p area of @p st as a station of @p name_class, in the founding order, with whether its
 * town has it free. Founding takes the first free word and the rename box lists them all, so both share one order.
 * @param st The station being named, whose town it belongs to.
 * @param area The part of the station that is named.
 * @param name_class The kind the station is named as.
 * @param names The names the town's other stations hold.
 * @param take Called with each offer, returns true to stop.
 */
template <typename F>
static void OfferStationWords(const Station *st, const TileArea &area, StationNaming name_class, const StationTownNames &names, F &&take)
{
	const Town *t = st->town;
	const TileIndex tile = area.tile;
	const StationNameInformation &sni = names.sni;

	std::vector<StringID> offered;
	auto offer = [&](StringID word, std::string_view rule, const StationLandmark &landmark = {}) -> bool {
		if (std::ranges::find(offered, word) != offered.end()) return false;
		offered.push_back(word);
		const StationWordIdea idea{.word = word, .free = sni.IsAvailable(word)};
		return take(StationWordOffer{.idea = idea, .rule = rule, .landmark = landmark});
	};

	switch (name_class) {
		case StationNaming::Airport:
			if (offer(STR_SV_STNAME_AIRPORT, "kind")) return;
			break;
		case StationNaming::Airfield:
			if (offer(STR_SV_STNAME_AIRFIELD, "kind")) return;
			break;
		case StationNaming::Oilrig:
			if (offer(STR_SV_STNAME_OILFIELD, "kind")) return;
			break;
		case StationNaming::Dock: {
			const bool sea = IsSeaDock(area);
			if (offer(sea ? STR_SV_STNAME_HARBOUR : STR_SV_STNAME_LANDING, "kind", {STR_NULL, sea ? "sea" : "inland water", tile})) return;
			break;
		}
		case StationNaming::Heliport:
			if (offer(STR_SV_STNAME_HELIPORT, "kind")) return;
			break;
		default:
			break;
	}

	const bool is_central = DistanceMax(tile, t->xy) < 8;
	const bool is_stop = name_class == StationNaming::Bus || name_class == StationNaming::Truck;
	const uint suburb_radius = std::max(t->cache.squared_town_zone_radius[to_underlying(HouseZone::TownInnerSuburb)], t->cache.squared_town_zone_radius[to_underlying(HouseZone::TownOuterSuburb)]);
	/* A stop is named for its street, so only the other kinds take the bare town name, before an extra name as stock does. */
	if (!is_stop && (is_central || DistanceSquare(tile, t->xy) <= suburb_radius) && offer(STR_SV_STNAME, "town")) return;
	if (take(StationWordOffer{.slot = StationWordOffer::Slot::ExtraChance, .rule = "extra"})) return;

	const std::vector<StationLandmark> landmarks = ListStationLandmarks(area, name_class == StationNaming::Truck);
	auto nearest = [&](std::initializer_list<StringID> words) -> const StationLandmark * {
		for (const StationLandmark &landmark : landmarks) {
			if (std::ranges::find(words, landmark.word) != words.end()) return &landmark;
		}
		return nullptr;
	};
	/* A rail station near a stop names the stop only after the other landmarks. */
	auto offer_landmarks = [&]() -> bool {
		for (const StationLandmark &landmark : landmarks) {
			if (landmark.word != STR_SV_STNAME_STATION && offer(landmark.word, "landmark", landmark)) return true;
		}
		return false;
	};
	const bool on_hill = GetTileZ(tile) >= GetTileZ(t->xy) + STATION_HILL_LEVELS;
	auto offer_districts = [&]() -> bool {
		std::vector<uint8_t> offered_names;
		for (const uint16_t index : StopDistricts(t, area)) {
			const TownDistrict &district = t->districts[index];
			if (std::ranges::find(offered_names, district.name) != offered_names.end()) continue;
			offered_names.push_back(district.name);
			const StationWordIdea idea{.word = STR_SV_STNAME_DISTRICT, .district = district.name, .free = !names.taken_districts.test(district.name)};
			if (take(StationWordOffer{.idea = idea, .rule = "district", .landmark = {STR_NULL, "district", district.label}})) return true;
		}
		return false;
	};
	auto offer_roads = [&]() -> bool {
		if (IsStopOnRing(t, area) && offer(STR_SV_STNAME_RING, "ring")) return true;
		for (const TownID neighbour : StopRoadNeighbours(t, area)) {
			const bool free = std::ranges::find(names.taken_neighbours, neighbour) == names.taken_neighbours.end();
			const StationWordIdea idea{.word = STR_SV_STNAME_ROAD, .neighbour = neighbour, .free = free};
			if (take(StationWordOffer{.idea = idea, .rule = "road", .landmark = {STR_NULL, "neighbour", Town::Get(neighbour)->xy}})) return true;
		}
		return false;
	};

	switch (name_class) {
		case StationNaming::Rail: {
			const StationLandmark *zone = nearest({STR_SV_STNAME_ESTATE, STR_SV_STNAME_WORKS});
			if (zone != nullptr && offer(STR_SV_STNAME_GOODS, "goods", *zone)) return;
			if (!IsBuiltUpAround(area) && offer(STR_SV_STNAME_RAIL_HALT, "halt")) return;
			if (is_central && offer(STR_SV_STNAME_CENTRAL, "central")) return;
			if (offer_landmarks()) return;
			if (on_hill && offer(STR_SV_STNAME_HILL, "hill")) return;
			break;
		}

		case StationNaming::Bus: {
			TileArea near_centre = area;
			near_centre.Expand(STATION_LANDMARK_RADIUS);
			if (near_centre.Contains(t->xy) && offer(STR_SV_STNAME_PLAZA, "centre")) return;
			if (offer_landmarks()) return;
			if (on_hill && offer(STR_SV_STNAME_HILL, "hill")) return;
			const StationLandmark *rail = nearest({STR_SV_STNAME_STATION});
			if (rail != nullptr && offer(STR_SV_STNAME_STATION, "landmark", *rail)) return;
			if (offer_districts()) return;
			if (offer_roads()) return;
			for (StringID word : STREET_WORDS) {
				if (offer(word, "street")) return;
			}
			break;
		}

		case StationNaming::Truck: {
			const StationLandmark *zone = nearest({STR_SV_STNAME_ESTATE});
			if (zone != nullptr && offer(STR_SV_STNAME_ESTATE, "landmark", *zone)) return;
			if (offer_districts()) return;
			if (offer_roads()) return;
			if (offer(STR_SV_STNAME_DEPOT, "truck")) return;
			if (offer(STR_SV_STNAME_LOADING_BAY, "truck")) return;
			break;
		}

		default:
			if (is_central && offer(STR_SV_STNAME_CENTRAL, "central")) return;
			if (offer_landmarks()) return;
			break;
	}

	/* One compass word fits, the one on the station's side of the centre. */
	const bool west_of_centre = TileX(tile) < TileX(t->xy);
	const bool north_of_centre = TileY(tile) < TileY(t->xy);
	const StringID compass = west_of_centre ? (north_of_centre ? STR_SV_STNAME_NORTH : STR_SV_STNAME_EAST) : (north_of_centre ? STR_SV_STNAME_WEST : STR_SV_STNAME_SOUTH);
	if (offer(compass, "compass")) return;

	take(StationWordOffer{.slot = StationWordOffer::Slot::ExtraLast, .rule = "extra"});
}

/**
 * Generate a station name for the given station at the given location.
 * This checks for local industries, the station type that is built and its surroundings to come up with an appropriate name.
 * @param st The station that is being built.
 * @param area The part of the station that is being built.
 * @param name_class The type of station that is being built.
 * @param force_change Force name change.
 * @param note Filled with the rule that picked the name, for the test console.
 * @return The \c StringID with the name of the station.
 */
static StringID GenerateStationName(Station *st, const TileArea &area, StationNaming name_class, bool force_change = false, StationNameNote *note = nullptr)
{
	const TileIndex tile = area.tile;

	auto pick = [&](StringID name, std::string_view rule, const StationLandmark &landmark = {}) -> StringID {
		if (note != nullptr) *note = {StationNamingName(name_class), rule, landmark.what, landmark.tile};
		return name;
	};

	StationTownNames names = CollectStationTownNames(st, force_change);

	/* A station renamed by the generate button may carry an industry name, which would hide its new one. */
	st->indtype = IT_INVALID;
	st->extra_name_index = UINT16_MAX;
	st->name_district = 0;
	st->name_neighbour = TownID::Invalid();

	if (const auto industry = FindNamingIndustry(tile, names.sni, st->built_for)) {
		st->indtype = industry->first;
		return pick(STR_SV_STNAME_FALLBACK, "industry", {STR_NULL, "industry", industry->second});
	}

	bool use_extra_names = !_extra_station_names.empty();
	auto check_extra_names = [&]() -> bool {
		if (use_extra_names) {
			use_extra_names = false;
			const bool is_central = DistanceMax(tile, st->town->xy) < 8;
			const bool near_water = CountMapSquareAround(tile, CMSAWater) >= 5;
			std::vector<uint16_t> candidates;
			for (size_t i = 0; i < _extra_station_names.size(); i++) {
				const ExtraStationNameInfo &info = _extra_station_names[i];
				if (names.extra_names[i]) continue;
				if (!HasBit(info.flags, ExtraNameFlag(name_class))) continue;
				if (HasBit(info.flags, ESNIF_CENTRAL) && !is_central) continue;
				if (HasBit(info.flags, ESNIF_NOT_CENTRAL) && is_central) continue;
				if (HasBit(info.flags, ESNIF_NEAR_WATER) && !near_water) continue;
				if (HasBit(info.flags, ESNIF_NOT_NEAR_WATER) && near_water) continue;
				candidates.push_back(static_cast<uint16_t>(i));
			}

			if (!candidates.empty()) {
				SavedRandomSeeds saved_seeds;
				SaveRandomSeeds(&saved_seeds);
				st->extra_name_index = candidates[RandomRange((uint)candidates.size())];
				RestoreRandomSeeds(saved_seeds);
				return true;
			}
		}
		return false;
	};

	std::optional<StringID> name;
	OfferStationWords(st, area, name_class, names, [&](const StationWordOffer &offer) -> bool {
		switch (offer.slot) {
			case StationWordOffer::Slot::ExtraChance: {
				if (_extra_station_names_probability == 0) return false;
				SavedRandomSeeds saved_seeds;
				SaveRandomSeeds(&saved_seeds);
				const bool extra_name = (RandomRange(0xFF) < _extra_station_names_probability) && check_extra_names();
				RestoreRandomSeeds(saved_seeds);
				if (!extra_name) return false;
				name = pick(STR_SV_STNAME_FALLBACK, "extra");
				return true;
			}

			case StationWordOffer::Slot::ExtraLast:
				if (!check_extra_names()) return false;
				name = pick(STR_SV_STNAME_FALLBACK, "extra");
				return true;

			case StationWordOffer::Slot::Word:
				if (!offer.idea.free) return false;
				st->name_district = offer.idea.district;
				st->name_neighbour = offer.idea.neighbour;
				name = pick(offer.idea.word, offer.rule, offer.landmark);
				return true;
		}
		NOT_REACHED();
	});
	if (name.has_value()) return *name;
	return pick(STR_SV_STNAME_FALLBACK, "fallback");
}

/** The kind @p st is named by, from its facilities: an airport outranks a dock, a dock rail, rail a stop. */
static StationNaming StationNamingOf(const Station *st)
{
	if (st->facilities.Test(StationFacility::Airport)) {
		if (st->airport.type == AT_OILRIG) return StationNaming::Oilrig;
		const AirportFTAClass *fta = st->airport.GetFTA();
		if (!fta->flags.Test(AirportFTAClass::Flag::Airplanes)) return StationNaming::Heliport;
		return fta->flags.Test(AirportFTAClass::Flag::ShortStrip) ? StationNaming::Airfield : StationNaming::Airport;
	}
	if (st->facilities.Test(StationFacility::Dock)) return StationNaming::Dock;
	if (st->facilities.Test(StationFacility::Train)) return StationNaming::Rail;
	if (st->facilities.Test(StationFacility::BusStop)) return StationNaming::Bus;
	if (st->facilities.Test(StationFacility::TruckStop)) return StationNaming::Truck;
	return StationNaming::Rail;
}

/** The part of @p st of the kind it is named by, else its sign tile. */
static TileArea StationNamingArea(const Station *st, StationNaming name_class)
{
	switch (name_class) {
		case StationNaming::Rail:
			if (st->train_station.tile != INVALID_TILE) return st->train_station;
			break;
		case StationNaming::Bus:
			if (st->bus_station.tile != INVALID_TILE) return st->bus_station;
			break;
		case StationNaming::Truck:
			if (st->truck_station.tile != INVALID_TILE) return st->truck_station;
			break;
		case StationNaming::Dock:
			if (st->ship_station.tile != INVALID_TILE) return st->ship_station;
			break;
		default:
			if (st->airport.tile != INVALID_TILE) return st->airport;
			break;
	}
	return TileArea(st->xy, 1, 1);
}

/** Name @p st afresh as if founded now, for the test console, which clears the names it renames first. */
StationNameNote RegenerateStationName(Station *st)
{
	StationNameNote note;
	const StationNaming name_class = StationNamingOf(st);
	st->string_id = GenerateStationName(st, StationNamingArea(st, name_class), name_class, false, &note);
	st->cached_name.clear();
	st->UpdateVirtCoord();
	InvalidateWindowData(WindowClass::StationList, st->owner, 1);
	return note;
}

/** Whether @p st's name is the generated name @p idea gives, not a player's name, an industry's or a NewGRF extra name. */
static bool HoldsStationWord(const Station *st, const StationWordIdea &idea)
{
	if (!st->name.empty() || st->indtype != IT_INVALID || st->extra_name_index < _extra_station_names.size()) return false;
	if (st->string_id != idea.word) return false;
	if (idea.word == STR_SV_STNAME_DISTRICT) return st->name_district == idea.district;
	if (idea.word == STR_SV_STNAME_ROAD) return st->name_neighbour == idea.neighbour;
	return true;
}

/**
 * Every word that fits @p st now by the checks its founding runs, in the founding order, each with whether its town
 * has it free. The list omits the industry and NewGRF extra names, since they are not words the player can pick.
 */
std::vector<StationWordIdea> ListStationWordIdeas(const Station *st)
{
	std::vector<StationWordIdea> ideas;
	if (st->industry != nullptr) return ideas;
	StationTownNames names = CollectStationTownNames(st, false);
	const StationNaming name_class = StationNamingOf(st);
	const TileArea area = StationNamingArea(st, name_class);
	FindNamingIndustry(area.tile, names.sni, st->built_for);
	OfferStationWords(st, area, name_class, names, [&](const StationWordOffer &offer) -> bool {
		if (offer.slot != StationWordOffer::Slot::Word) return false;
		StationWordIdea idea = offer.idea;
		idea.current = HoldsStationWord(st, idea);
		ideas.push_back(idea);
		return false;
	});
	return ideas;
}

/** The words alone of the stock names a station takes, for the rename box. */
static constexpr std::pair<StringID, StringID> STOCK_STATION_WORDS[] = {
	{STR_SV_STNAME_NORTH, STR_STATION_WORD_NORTH},
	{STR_SV_STNAME_SOUTH, STR_STATION_WORD_SOUTH},
	{STR_SV_STNAME_EAST, STR_STATION_WORD_EAST},
	{STR_SV_STNAME_WEST, STR_STATION_WORD_WEST},
	{STR_SV_STNAME_CENTRAL, STR_STATION_WORD_CENTRAL},
	{STR_SV_STNAME_AIRPORT, STR_STATION_WORD_AIRPORT},
	{STR_SV_STNAME_OILFIELD, STR_STATION_WORD_OILFIELD},
	{STR_SV_STNAME_HELIPORT, STR_STATION_WORD_HELIPORT},
};

/** The word of @p idea alone in the world's language, as the rename box lists it: the town name for the bare town name, "School", "Newtown", "Oakham Road". */
std::string GetStationWordIdeaLabel(const Station *st, const StationWordIdea &idea)
{
	WorldLanguageScope world_language;
	if (idea.word == STR_SV_STNAME) return GetString(STR_TOWN_NAME, st->town->index);
	if (idea.word == STR_SV_STNAME_DISTRICT) return GetString(DistrictNameString(idea.district));
	if (idea.word == STR_SV_STNAME_ROAD) return GetString(STR_STATION_ROAD_SIGN, idea.neighbour);
	if (IsInsideMM(idea.word, STR_SV_STNAME_WORDS_FIRST, STR_SV_STNAME_WORDS_END)) return GetString(STR_STATION_WORD_PLAZA + (idea.word - STR_SV_STNAME_WORDS_FIRST).base());
	for (const auto &[name, word] : STOCK_STATION_WORDS) {
		if (name == idea.word) return GetString(word);
	}
	NOT_REACHED();
}

/** The full name @p st takes from @p idea in the world's language, as the station name formats it. */
std::string GetStationWordIdeaName(const Station *st, const StationWordIdea &idea)
{
	WorldLanguageScope world_language;
	if (idea.word == STR_SV_STNAME_DISTRICT) return GetString(idea.word, STR_TOWN_NAME, st->town->index, DistrictNameString(idea.district));
	if (idea.word == STR_SV_STNAME_ROAD) return GetString(idea.word, STR_TOWN_NAME, st->town->index, STR_TOWN_NAME, idea.neighbour);
	return GetString(idea.word, STR_TOWN_NAME, st->town->index, st->index);
}

/** The words alone that the map sign of a stop named by a station word shows, since its town stands round it, else no words. */
StationSignWord Station::GetSignWord() const
{
	if (!this->name.empty() || this->indtype != IT_INVALID || this->extra_name_index < _extra_station_names.size()) return {};
	if (!this->facilities.Any({StationFacility::BusStop, StationFacility::TruckStop})) return {};
	if (this->facilities.Any({StationFacility::Train, StationFacility::Airport, StationFacility::Dock})) return {};
	if (this->string_id == STR_SV_STNAME_DISTRICT) return {STR_VIEWPORT_STATION_WORD, STR_JUST_STRING, DistrictNameString(this->name_district).base()};
	if (this->string_id == STR_SV_STNAME_ROAD) {
		if (Town::IsValidID(this->name_neighbour)) return {WorldString(STR_VIEWPORT_STATION_ROAD), WorldString(STR_STATION_ROAD_SIGN), this->name_neighbour.base()};
		return {STR_VIEWPORT_STATION_WORD, STR_JUST_STRING, WorldString(STR_STATION_WORD_ROAD_PLAIN).base()};
	}
	if (!IsInsideMM(this->string_id, STR_SV_STNAME_WORDS_FIRST, STR_SV_STNAME_WORDS_END)) return {};
	const StringID word = STR_STATION_WORD_PLAZA + (this->string_id - STR_SV_STNAME_WORDS_FIRST).base();
	return {STR_VIEWPORT_STATION_WORD, STR_JUST_STRING, WorldString(word).base()};
}

/**
 * Find the closest deleted station of the current company
 * @param tile the tile to search from.
 * @return the closest station or nullptr if too far.
 */
static Station *GetClosestDeletedStation(TileIndex tile)
{
	uint threshold = 8;

	Station *best_station = nullptr;
	ForAllStationsRadius(tile, threshold, [&](Station *st) {
		if (!st->IsInUse() && st->owner == _current_company) {
			uint cur_dist = DistanceManhattan(tile, st->xy);

			if (cur_dist < threshold) {
				threshold = cur_dist;
				best_station = st;
			} else if (cur_dist == threshold && best_station != nullptr) {
				/* In case of a tie, lowest station ID wins */
				if (st->index < best_station->index) best_station = st;
			}
		}
	});

	return best_station;
}


TileArea Station::GetTileArea(StationType type) const
{
	switch (type) {
		case StationType::Rail: return this->train_station;
		case StationType::Airport: return this->airport;
		case StationType::Truck: return this->truck_station;
		case StationType::Bus: return this->bus_station;
		case StationType::Dock:
		case StationType::Oilrig: return this->docking_station;
		default: NOT_REACHED();
	}
}

/**
 * Update the cargo history.
 */
void Station::UpdateCargoHistory()
{
	uint storage_offset = 0;
	bool update_window = false;
	for (const CargoSpec *cs : CargoSpec::Iterate()) {
		uint amount = this->goods[cs->Index()].CargoTotalCount();
		if (!this->station_cargo_history_cargoes.Test(cs->Index())) {
			if (amount == 0) {
				/* No cargo present, and no history stored for this cargo, no work to do */
				continue;
			} else {
				if (this->station_cargo_history_cargoes.None()) update_window = true;
				this->station_cargo_history_cargoes.Set(cs->Index());
				this->station_cargo_history.emplace(this->station_cargo_history.begin() + storage_offset);
			}
		}
		this->station_cargo_history[storage_offset][this->station_cargo_history_offset] = RXCompressUint(amount);
		storage_offset++;
	}
	this->station_cargo_history_offset++;
	if (this->station_cargo_history_offset == MAX_STATION_CARGO_HISTORY_DAYS) this->station_cargo_history_offset = 0;
	if (update_window) InvalidateWindowData(WindowClass::StationView, this->index, -1);
}

static bool CheckStationCargoHistroyOverflow(const std::array<uint16_t, MAX_STATION_CARGO_HISTORY_DAYS> &history, const uint8_t history_offset)
{
	/* Sum of intra-day differences. This is a decent proxy
	 * for estimating how active the station is */
	uint32_t cumulative_diff = 0;

	uint8_t index_last = ((history_offset == 0) ? MAX_STATION_CARGO_HISTORY_DAYS : history_offset) - 1;
	uint32_t first = RXDecompressUint(history[history_offset]);
	uint32_t last = RXDecompressUint(history[index_last]);
	uint32_t prev = first;
	/* If amount of cargo decreased, don't warn. */
	if (last < first) return false;

	auto advance_index = [](uint8_t index) -> uint8_t {
		index++;
		return index == MAX_STATION_CARGO_HISTORY_DAYS ? 0 : index;
	};
	for (uint8_t i = advance_index(history_offset); i != history_offset; i = advance_index(i)) {
		uint32_t current = RXDecompressUint(history[i]);

		/* If amount of cargo was 0 at some point, don't warn. */
		if (current == 0) return false;
		cumulative_diff += Delta(current, prev);
		prev = current;
	}

	/* If there wasn't any change at all, don't warn.
	 * If sum of intra-day differences is more than 33% of total waiting amount,
	 * don't warn (regardless of change direction - the point of the warning is
	 * specifically to warn about stations with a lot of accumulated cargo
	 * relative to how active the station is). */
	return (cumulative_diff != 0 && cumulative_diff * 3 < last);
}

/**
 * Check whether cargo is overflowing
 */
void Station::CheckCargoOverflow() const
{
	/* Identify cargoes with relatively low activity and high waiting amount
	 * and warn the player about overflowing cargoes */
	uint storage_offset = 0;
	CargoTypes overflowing_cargoes{};
	for (CargoType c : this->station_cargo_history_cargoes) {
		if (CheckStationCargoHistroyOverflow(this->station_cargo_history[storage_offset], this->station_cargo_history_offset)) {
			overflowing_cargoes.Set(c);
		}
		storage_offset++;
	}

	if (overflowing_cargoes.Any()) {
		AddNewsItem(
				GetEncodedString(STR_STATION_CARGO_OVERFLOW, overflowing_cargoes, this->index),
				NewsType::CargoFlow,
				NewsStyle::Small,
				NewsFlag::InColour,
				this->index);
	}
}

/**
 * Update the virtual coords needed to draw the station sign.
 */
void Station::UpdateVirtCoord()
{
	if (IsHeadless()) return;
	Point pt = RemapCoords2(TileX(this->xy) * TILE_SIZE, TileY(this->xy) * TILE_SIZE);

	pt.y -= 32 * ZOOM_BASE;
	if (this->facilities.Test(StationFacility::Airport) && this->airport.type == AT_OILRIG) pt.y -= 16 * ZOOM_BASE;

	if (_viewport_sign_kdtree_valid && this->sign.kdtree_valid()) _viewport_sign_kdtree.Remove(ViewportSignKdtreeItem::MakeStation(this->index));

	const ZoomLevel max_zoom = ShouldShowBaseStationViewportLabel(this) ? ZoomLevel::SpriteMax : ZoomLevel::End;
	const StationSignWord word = this->GetSignWord();
	auto place_sign = [&](Point at) {
		if (word.normal == STR_NULL) {
			auto params = MakeParameters(this->index, this->facilities);
			this->sign.UpdatePosition(max_zoom, at.x, at.y, params, STR_VIEWPORT_STATION, STR_STATION_NAME);
		} else {
			auto params = MakeParameters(word.param, this->facilities);
			this->sign.UpdatePosition(max_zoom, at.x, at.y, params, word.normal, word.small);
		}
	};
	place_sign(pt);
	/* A sign off the airport, one the player moved or one on a joined stop, stays on its tile. */
	if (this->facilities.Test(StationFacility::Airport) && this->airport.IsModular() && this->TileBelongsToAirport(this->xy)) {
		/* The sign's width is known only once its text is laid out, and the place clear of the buildings depends on it. */
		const int sign_height = WidgetDimensions::scaled.fullbevel.top + GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.fullbevel.bottom + 1;
		const int half_width = ScaleByZoom(this->sign.width_normal, ZoomLevel::Normal) / 2;
		const int height = ScaleByZoom(sign_height, ZoomLevel::Normal);
		place_sign(ModularAirportSignPoint(this, half_width, height));
	}

	if (_viewport_sign_kdtree_valid) _viewport_sign_kdtree.Insert(ViewportSignKdtreeItem::MakeStation(this->index));

	SetWindowDirty(WindowClass::StationView, this->index);
}

/**
 * Move the station main coordinate somewhere else.
 * @param new_xy new tile location of the sign
 */
void Station::MoveSign(TileIndex new_xy)
{
	if (this->xy == new_xy) return;

	MarkAllViewportOverlayStationLinksDirty(this);

	_station_kdtree.Remove(this->index);

	this->BaseStation::MoveSign(new_xy);
	this->RemeasureIndustriesToDeliver();

	_station_kdtree.Insert(this->index);

	MarkAllViewportOverlayStationLinksDirty(this);
}

/** Update the virtual coords needed to draw the station sign for all stations. */
void UpdateAllStationVirtCoords()
{
	if (IsHeadless()) return;
	for (BaseStation *st : BaseStation::Iterate()) {
		st->UpdateVirtCoord();
	}
}

void BaseStation::FillCachedName() const
{
	auto tmp_params = MakeParameters(this->index);
	this->cached_name = GetStringWithArgs(Waypoint::IsExpected(this) ? STR_WAYPOINT_NAME : STR_STATION_NAME, tmp_params);
}

void ClearAllStationCachedNames()
{
	for (BaseStation *st : BaseStation::Iterate()) {
		st->cached_name.clear();
	}
}

/**
 * Get a mask of the cargo types that the station accepts.
 * @param st Station to query
 * @return the expected mask
 */
CargoTypes GetAcceptanceMask(const Station *st)
{
	CargoTypes mask{};

	for (CargoType i{}; i < NUM_CARGO; i++) {
		if (st->goods[i].status.Test(GoodsEntry::State::Acceptance)) mask.Set(i);
	}
	return mask;
}

/**
 * Get a mask of the cargo types that have cargo waiting at the station.
 * @param st Station to query
 * @return cargo types that have cargo waiting
 */
CargoTypes GetCargoWaitingMask(const Station *st)
{
	CargoTypes mask{};

	for (CargoType i{}; i < NUM_CARGO; i++) {
		if (st->goods[i].CargoTotalCount() == 0) mask.Set(i);
	}
	return mask;
}

/**
 * Add news item for when a station changes which cargoes it accepts.
 * @param st Station of cargo change.
 * @param cargoes Bit mask of cargo types to list.
 * @param reject True iff the station rejects the cargo types.
 */
static void ShowRejectOrAcceptNews(const Station *st, CargoTypes cargoes, bool reject)
{
	StringID msg = reject ? STR_NEWS_STATION_NO_LONGER_ACCEPTS_CARGO_LIST : STR_NEWS_STATION_NOW_ACCEPTS_CARGO_LIST;
	AddNewsItem(GetEncodedString(msg, st->index, cargoes), NewsType::Acceptance, NewsStyle::Small, NewsFlag::InColour, st->index);
}

/** The cargo types produced on @p tiles, as GetProductionAroundTiles counts them. With a @p footprint, an industry counts only when the footprint reaches one of its tiles. */
template <typename Tiles>
static CargoArray ProductionOfTiles(const Tiles &tiles, const TileArea *footprint, bool workplaces)
{
	CargoArray produced{};

	btree::btree_set<IndustryID> industries;
	const CargoType passengers = PeepCargo();

	/* Loop over all tiles to get the produced cargo of
	 * everything except industries */
	for (TileIndex tile : tiles) {
		if (IsTileType(tile, TileType::Industry) && (footprint == nullptr || FootprintReachesIndustryTile(*footprint, true, tile))) industries.insert(GetIndustryIndex(tile));
		AddProducedCargo(tile, produced);
	}

	/* Loop over the seen industries. They produce cargo for
	 * anything that is within 'rad' of any one of their tiles.
	 */
	for (IndustryID industry : industries) {
		const Industry *i = Industry::Get(industry);
		/* Skip industry with neutral station */
		if (i->neutral_station != nullptr && !_settings_game.station.serve_neutral_industries) continue;

		for (const auto &p : i->Produced()) {
			if (p.cargo != INVALID_CARGO) produced[p.cargo]++;
		}
		if (workplaces && IsValidCargoType(passengers) && PeepIndustrySuppliesPassengers(industry)) produced[passengers]++;
	}

	return produced;
}

/** The acceptance of cargoes on @p tiles in 1/8, as GetAcceptanceAroundTiles counts it. With a @p footprint, an industry tile counts only when the footprint reaches it. */
template <typename Tiles>
static std::pair<CargoArray, CargoTypes> AcceptanceOfTiles(const Tiles &tiles, const TileArea *footprint)
{
	CargoArray acceptance{};
	CargoTypes always_accepted{};

	for (TileIndex tile : tiles) {
		/* Ignore industry if it has a neutral station. */
		if (!_settings_game.station.serve_neutral_industries && IsTileType(tile, TileType::Industry) && Industry::GetByTile(tile)->neutral_station != nullptr) continue;
		if (footprint != nullptr && IsTileType(tile, TileType::Industry) && !FootprintReachesIndustryTile(*footprint, true, tile)) continue;

		AddAcceptedCargo(tile, acceptance, always_accepted);
	}

	return {acceptance, always_accepted};
}

/**
 * Get the cargo types being produced around the tile (in a rectangle).
 * @param north_tile Northern most tile of area
 * @param w X extent of the area
 * @param h Y extent of the area
 * @param rad Search radius in addition to the given area
 * @param workplaces Also count Passengers from each industry with jobs no walking local holds, as the station build window's Supplies line does.
 * @return Array of production per cargo type.
 */
CargoArray GetProductionAroundTiles(TileIndex north_tile, int w, int h, int rad, bool workplaces)
{
	const TileArea footprint(north_tile, w, h);
	return ProductionOfTiles(TileArea(footprint).Expand(rad), &footprint, workplaces);
}

/** GetProductionAroundTiles over a list of tiles, counting workplaces as the build window does, for the build preview's walk zone. */
CargoArray GetProductionOfTiles(std::span<const TileIndex> tiles)
{
	return ProductionOfTiles(tiles, nullptr, true);
}

/**
 * Get the acceptance of cargoes around the tile in 1/8.
 * @param center_tile Center of the search area
 * @param w X extent of area
 * @param h Y extent of area
 * @param rad Search radius in addition to given area
 * @return Cargo array of accepted cargo types and bitmask of cargo accepted by houses and headquarters.
 */
std::pair<CargoArray, CargoTypes> GetAcceptanceAroundTiles(TileIndex center_tile, int w, int h, int rad)
{
	const TileArea footprint(center_tile, w, h);
	return AcceptanceOfTiles(TileArea(footprint).Expand(rad), &footprint);
}

/** GetAcceptanceAroundTiles over a list of tiles, for the build preview's walk zone. */
std::pair<CargoArray, CargoTypes> GetAcceptanceOfTiles(std::span<const TileIndex> tiles)
{
	return AcceptanceOfTiles(tiles, nullptr);
}

/**
 * Get the acceptance of cargoes around the station in.
 * @param st Station to get acceptance of.
 * @return Cargo array of accepted cargo types and bitmask of cargo accepted by houses and headquarters.
 */
std::pair<CargoArray, CargoTypes> GetAcceptanceAroundStation(const Station *st)
{
	CargoArray acceptance{};
	CargoTypes always_accepted{};

	BitmapTileIterator it(st->catchment_tiles);
	for (TileIndex tile = it; tile != INVALID_TILE; tile = ++it) {
		if (IsTileType(tile, TileType::Industry) && !StationReachesIndustryTile(st, tile)) continue;
		AddAcceptedCargo(tile, acceptance, always_accepted);
	}

	/* Peeps get off where the walk zone reaches, so a station with one takes passengers by its zone (DESIGN.md Walk zones). */
	const CargoType passengers = PeepCargo();
	const WalkZone *zone = GetWalkZone(st->index);
	if (!IsValidCargoType(passengers) || zone == nullptr) return {acceptance, always_accepted};
	acceptance[passengers] = 0;
	always_accepted.Reset(passengers);
	for (TileIndex tile : zone->area) {
		if (!zone->Contains(tile)) continue;
		CargoArray zone_acceptance{};
		CargoTypes zone_always{};
		AddAcceptedCargo(tile, zone_acceptance, zone_always);
		acceptance[passengers] += zone_acceptance[passengers];
		if (zone_always.Test(passengers)) always_accepted.Set(passengers);
	}
	return {acceptance, always_accepted};
}

/** Adds to @p produced what @p tile hands a station for its Supplies line, noting its industry in @p industries instead. */
static void AddSuppliedCargo(TileIndex tile, CargoArray &produced, btree::btree_set<IndustryID> &industries, CargoType passengers)
{
	if (IsTileType(tile, TileType::Industry)) {
		industries.insert(GetIndustryIndex(tile));
		return;
	}
	if (IsTileType(tile, TileType::House)) {
		/* Nobody moves in or posts mail before the house is finished. */
		if (!IsHouseCompleted(tile)) return;
		HouseID north_type = GetHouseType(tile);
		const TileIndex north = tile + GetHouseNorthPart(north_type);
		if (IsPeepHomeEmpty(north)) {
			/* An empty home above a shop keeps its workers, and those who ride still come home here. */
			if (IsValidCargoType(passengers) && produced[passengers] == 0 && PeepWorkplaceSuppliesPassengers(north)) produced[passengers]++;
			return;
		}
	}
	AddProducedCargo(tile, produced);
}

/**
 * Get a mask of the cargo types a station's catchment produces, for the station window's Supplies line.
 * It reads like GetProductionAroundTiles over the station's own catchment, but takes only what the station gets: industries that hand it their production, and no unfinished house or empty home, where nobody posts mail.
 * Passengers also come from an industry it serves or an empty home with jobs no walking local holds, and from the walk zone in place of the catchment
 * when the station has one.
 * @param st Station to query.
 * @return Cargo types produced in the catchment.
 */
CargoTypes GetCatchmentSupplyMask(const Station *st)
{
	const CargoType passengers = PeepCargo();
	CargoArray produced{};
	btree::btree_set<IndustryID> industries;
	BitmapTileIterator it(st->catchment_tiles);
	for (TileIndex tile = it; tile != INVALID_TILE; tile = ++it) AddSuppliedCargo(tile, produced, industries, passengers);

	/* Peeps board where the walk zone reaches, so passengers come from it in place of the catchment. */
	const WalkZone *zone = GetWalkZone(st->index);
	CargoArray zone_produced{};
	btree::btree_set<IndustryID> zone_industries;
	if (zone != nullptr) {
		for (TileIndex tile : zone->area) {
			if (zone->Contains(tile)) AddSuppliedCargo(tile, zone_produced, zone_industries, passengers);
		}
	}
	const bool zone_passengers = IsValidCargoType(passengers) && zone != nullptr;

	CargoTypes mask{};
	for (CargoType cargo : EnumRange(NUM_CARGO)) {
		if (zone_passengers && cargo == passengers) continue;
		if (produced[cargo] > 0) mask.Set(cargo);
	}
	if (zone_passengers && zone_produced[passengers] > 0) mask.Set(passengers);
	for (IndustryID id : industries) {
		const Industry *ind = Industry::Get(id);
		/* A neutral station's industry serves that station alone. */
		if (!ind->stations_near.contains(const_cast<Station *>(st))) continue;
		for (const auto &p : ind->Produced()) {
			if (IsValidCargoType(p.cargo) && !(zone_passengers && p.cargo == passengers) && IndustryFeedsStation(ind, p.cargo, st)) mask.Set(p.cargo);
		}
		if (!zone_passengers && IsValidCargoType(passengers) && !mask.Test(passengers) && PeepIndustrySuppliesPassengers(id)) mask.Set(passengers);
	}
	if (!zone_passengers || mask.Test(passengers)) return mask;
	for (IndustryID id : zone_industries) {
		const Industry *ind = Industry::Get(id);
		if (ind->neutral_station != nullptr && ind->neutral_station != st) continue;
		const bool makes = std::ranges::any_of(ind->Produced(), [passengers](const auto &p) { return p.cargo == passengers; });
		if (makes || PeepIndustrySuppliesPassengers(id)) {
			mask.Set(passengers);
			break;
		}
	}
	return mask;
}

/**
 * Update the acceptance for a station.
 * @param st Station to update
 * @param show_msg controls whether to display a message that acceptance was changed.
 */
void UpdateStationAcceptance(Station *st, bool show_msg)
{
	/* old accepted goods types */
	CargoTypes old_acc = GetAcceptanceMask(st);

	/* And retrieve the acceptance. */
	CargoArray acceptance{};
	CargoTypes quiet{};
	if (!st->rect.IsEmpty()) {
		std::tie(acceptance, st->always_accepted) = GetAcceptanceAroundStation(st);
		quiet = AddPeepFuelTankAcceptance(st, acceptance);
		quiet.Set(AddPeepPowerCreditAcceptance(st, acceptance));
	}

	/* Adjust in case our station only accepts fewer kinds of goods */
	for (CargoType cargo : EnumRange(NUM_CARGO)) {
		uint amt = acceptance[cargo];

		/* Make sure the station can accept the goods type. */
		bool is_passengers = IsCargoInClass(cargo, CargoClass::Passengers);
		if ((!is_passengers && !st->facilities.Any({StationFacility::Train, StationFacility::TruckStop, StationFacility::Airport, StationFacility::Dock})) ||
				(is_passengers && !st->facilities.Any({StationFacility::Train, StationFacility::BusStop, StationFacility::Airport, StationFacility::Dock}))) {
			amt = 0;
		}

		GoodsEntry &ge = st->goods[cargo];
		ge.status.Set(GoodsEntry::State::Acceptance, amt >= 8);
		if (LinkGraph::IsValidID(ge.link_graph)) {
			(*LinkGraph::Get(ge.link_graph))[ge.node].SetDemand(amt / 8);
		}
	}

	/* Only show a message in case the acceptance was actually changed. */
	CargoTypes new_acc = GetAcceptanceMask(st);
	if (old_acc == new_acc) return;

	/* show a message to report that the acceptance was changed? */
	if (show_msg && st->owner == _local_company && st->IsInUse()) {
		/* Combine old and new masks to get changes */
		/* A company's own fuel tanks and power credits need no news (docs/peeps-fuel.md Tanks, Power credit). */
		CargoTypes accepts = new_acc & CargoTypes{old_acc}.Flip() & CargoTypes{quiet}.Flip();
		CargoTypes rejects = CargoTypes{new_acc}.Flip() & old_acc & CargoTypes{quiet}.Flip();

		/* Show news message if there are any changes */
		if (accepts.Any()) ShowRejectOrAcceptNews(st, accepts, false);
		if (rejects.Any()) rejects = SendPeepWaitingNews(st, rejects);
		if (rejects.Any()) ShowRejectOrAcceptNews(st, rejects, true);
	}

	/* redraw the station view since acceptance changed */
	SetWindowWidgetDirty(WindowClass::StationView, st->index, WID_SV_ACCEPT_RATING_LIST);
}

static void UpdateStationSignCoord(BaseStation *st)
{
	const StationRect *r = &st->rect;

	TileIndex new_xy;
	if (r->IsEmpty()) {
		/* A modular airport with no terminal has no rect, so its sign stays on one of its pieces. */
		if (!Station::IsExpected(st) || !Station::From(st)->airport.IsModular()) return;
		const Station *airport_station = Station::From(st);
		if (airport_station->TileBelongsToAirport(st->xy)) return;
		new_xy = *AirportTileIterator(airport_station);
	} else {
		/* clamp sign coord to be inside the station rect */
		new_xy = TileXY(ClampU(TileX(st->xy), r->left, r->right), ClampU(TileY(st->xy), r->top, r->bottom));
	}
	st->MoveSign(new_xy);

	if (!Station::IsExpected(st)) return;
	Station *full_station = Station::From(st);
	for (const GoodsEntry &ge : full_station->goods) {
		LinkGraphID lg = ge.link_graph;
		if (!LinkGraph::IsValidID(lg)) continue;
		(*LinkGraph::Get(lg))[ge.node].UpdateLocation(st->xy);
	}
}

/**
 * Common part of building various station parts and possibly attaching them to an existing one.
 * @param[in,out] st Station to attach to
 * @param flags Command flags
 * @param reuse Whether to try to reuse a deleted station (gray sign) if possible
 * @param area Area occupied by the new part
 * @param name_class Station naming class to use to generate the new station's name
 * @param test_spread Whether the part counts toward the station's spread
 * @return Command error that occurred, if any
 */
static CommandCost BuildStationPart(Station **st, DoCommandFlags flags, bool reuse, TileArea area, StationNaming name_class, IndustryID part_for, bool test_spread = true)
{
	/* Find a deleted station close to us */
	if (*st == nullptr && reuse) *st = GetClosestDeletedStation(area.tile);

	if (*st != nullptr) {
		if ((*st)->owner != _current_company) {
			return CommandCost(CMD_ERROR);
		}

		if (test_spread) {
			CommandCost ret = (*st)->rect.BeforeAddRect(area.tile, area.w, area.h, StationRect::ADD_TEST);
			if (ret.Failed()) return ret;
		}
		/* A joining part names the station's industry only when it has none. */
		if (flags.Test(DoCommandFlag::Execute) && (*st)->built_for == IndustryID::Invalid()) (*st)->built_for = part_for;
	} else {
		/* allocate and initialize new station */
		if (!Station::CanAllocateItem()) return CommandCost(STR_ERROR_TOO_MANY_STATIONS_LOADING);

		if (flags.Test(DoCommandFlag::Execute)) {
			*st = Station::Create(area.tile);
			_station_kdtree.Insert((*st)->index);

			(*st)->town = ClosestTownFromTile(area.tile, UINT_MAX);
			(*st)->built_for = part_for;
			(*st)->string_id = GenerateStationName(*st, area, name_class);

			if (Company::IsValidID(_current_company)) {
				if (_local_company == _current_company && !(*st)->town->have_ratings.Test(_current_company)) {
					ZoningTownAuthorityRatingChange();
				}
				(*st)->town->have_ratings.Set(_current_company);
				if (_cheats.town_rating.value) {
					(*st)->town->ratings[_current_company] = RATING_MAXIMUM;
				}
			}
		}
	}
	return CommandCost();
}

/** Finds or makes the station a modular airport's pieces join, a part that only counts toward the spread when @p test_spread. */
CommandCost BuildAirportStationPart(Station **st, DoCommandFlags flags, bool reuse, TileArea area, IndustryID part_for, bool test_spread)
{
	return BuildStationPart(st, flags, reuse, area, StationNaming::Airport, part_for, test_spread);
}

/**
 * This is called right after a station was deleted.
 * It checks if the whole station is free of substations, and if so, the station will be
 * deleted after a little while.
 * @param st Station
 */
static void DeleteStationIfEmpty(BaseStation *st)
{
	if (!st->IsInUse()) {
		st->delete_ctr = 0;
		if (Station::IsExpected(st)) OnPeepStationEmptied(Station::From(st));
		InvalidateWindowData(WindowClass::StationList, st->owner, 0);
	}
	/* station remains but it probably lost some parts - station sign should stay in the station boundaries */
	UpdateStationSignCoord(st);
	if (Station::IsExpected(st)) OnPeepStationTilesChanged(Station::From(st));
}

/** Settles a station after its modular airport gained or lost pieces: the sign, the staff's tile and the wait before an empty station goes. */
void AfterAirportStationPiecesChanged(Station *st)
{
	DeleteStationIfEmpty(st);
}

/**
 * After adding/removing tiles to station, update some station-related stuff.
 * @param adding True if adding tiles, false if removing them.
 * @param type StationType being modified.
 * @param part_for The built-for industry of the part just built, from ResolvePartFor, invalid when removing.
 */
void Station::AfterStationTileSetChange(bool adding, StationType type, IndustryID part_for)
{
	MarkPeepCompanyJobs(PeepCompanyMark::Stations);
	this->UpdateVirtCoord();
	DirtyCompanyInfrastructureWindows(this->owner);
	if (adding) InvalidateWindowData(WindowClass::StationList, this->owner, 0);

	switch (type) {
		case StationType::Rail:
			SetWindowWidgetDirty(WindowClass::StationView, this->index, WID_SV_TRAINS);
			break;
		case StationType::Airport:
			break;
		case StationType::Truck:
		case StationType::Bus:
			SetWindowWidgetDirty(WindowClass::StationView, this->index, WID_SV_ROADVEHS);
			break;
		case StationType::Dock:
			SetWindowWidgetDirty(WindowClass::StationView, this->index, WID_SV_SHIPS);
			break;
		default: NOT_REACHED();
	}

	if (adding) {
		/* The industries the new tiles bring into reach settle their trades here, the only place a build does (DESIGN.md Freight reach of a stop). */
		const std::vector<IndustryID> reached_before = ReachedIndustries(this);
		this->RecomputeCatchment();
		std::vector<IndustryID> added = ReachedIndustries(this);
		std::erase_if(added, [&](IndustryID id) { return std::ranges::find(reached_before, id) != reached_before.end(); });
		SettleStopTrades(this, added, part_for);
		UpdateStationAcceptance(this, false);
		InvalidateWindowData(WindowClass::JoinStation, 0, 0);
	} else {
		DeleteStationIfEmpty(this);
		this->RecomputeCatchment();
	}

}

CommandCost ClearTile_Station(TileIndex tile, DoCommandFlags flags);

/**
 * Checks if the given tile is buildable, flat and has a certain height.
 * @param tile TileIndex to check.
 * @param invalid_dirs Prohibited directions for slopes (set of #DiagDirection).
 * @param allowed_z Height allowed for the tile. If allowed_z is negative, it will be set to the height of this tile.
 * @param allow_steep Whether steep slopes are allowed.
 * @param check_bridge Check for the existence of a bridge.
 * @return The cost in case of success, or an error code if it failed.
 */
CommandCost CheckBuildableTile(TileIndex tile, DiagDirections invalid_dirs, int &allowed_z, bool allow_steep, bool check_bridge)
{
	if (check_bridge && IsBridgeAbove(tile)) {
		return CommandCost(STR_ERROR_MUST_DEMOLISH_BRIDGE_FIRST);
	}

	CommandCost ret = EnsureNoVehicleOnGround(tile);
	if (ret.Failed()) return ret;

	auto [tileh, z] = GetTileSlopeZ(tile);

	/* Prohibit building if
	 *   1) The tile is "steep" (i.e. stretches two height levels).
	 *   2) The tile is non-flat and the build_on_slopes switch is disabled.
	 */
	if ((!allow_steep && IsSteepSlope(tileh)) ||
			((!_settings_game.construction.build_on_slopes) && tileh != SLOPE_FLAT)) {
		return CommandCost(STR_ERROR_FLAT_LAND_REQUIRED);
	}

	CommandCost cost(ExpensesType::Construction);
	int flat_z = z + GetSlopeMaxZ(tileh);
	if (tileh != SLOPE_FLAT) {
		/* Forbid building if the tile faces a slope in a invalid direction. */
		for (DiagDirection dir : EnumRange(DiagDirection::End)) {
			if (invalid_dirs.Test(dir) && !CanBuildDepotByTileh(dir, tileh)) {
				return CommandCost(STR_ERROR_FLAT_LAND_REQUIRED);
			}
		}
		cost.AddCost(_price[Price::BuildFoundation]);
	}

	/* The level of this tile must be equal to allowed_z. */
	if (allowed_z < 0) {
		/* First tile. */
		allowed_z = flat_z;
	} else if (allowed_z != flat_z) {
		return CommandCost(STR_ERROR_FLAT_LAND_REQUIRED);
	}

	return cost;
}

/**
 * Get station-type-specific string for a bridge that is too low.
 * @param type Station type.
 * @return bridge too low string.
 */
static StringID GetBridgeTooLowMessageForStationType(StationType type)
{
	static constexpr EnumIndexArray<StringID, StationType, StationType::End> too_low_msgs{
		STR_ERROR_BRIDGE_TOO_LOW_FOR_STATION, // Rail
		INVALID_STRING_ID, // Airport
		STR_ERROR_BRIDGE_TOO_LOW_FOR_ROADSTOP, // Truck
		STR_ERROR_BRIDGE_TOO_LOW_FOR_ROADSTOP, // Bus
		INVALID_STRING_ID, // Oilrig
		STR_ERROR_BRIDGE_TOO_LOW_FOR_DOCK, // Dock
		STR_ERROR_BRIDGE_TOO_LOW_FOR_BUOY, // Buoy
		STR_ERROR_BRIDGE_TOO_LOW_FOR_RAIL_WAYPOINT, // RailWaypoint
		STR_ERROR_BRIDGE_TOO_LOW_FOR_ROAD_WAYPOINT, // RoadWaypoint
	};
	return too_low_msgs[type];
};

int GetBridgeTooLowHeightDifference(TileIndex tile, int height_clearance, int bridge_height)
{
	const int tile_z = GetTileMaxZ(tile);
	if (tile_z + height_clearance > bridge_height) {
		return (tile_z + height_clearance - bridge_height) * TILE_HEIGHT_STEP;
	}
	return 0;
}

CommandCost IsRailStationBridgeAboveOk(TileIndex tile, const StationSpec *statspec, StationType station_type, uint8_t layout, BridgeAboveInfo bridge_above)
{
	if (statspec != nullptr && statspec->internal_flags.Test(StationSpecIntlFlag::BridgeHeightsSet)) {
		int height_above = statspec->GetBridgeAboveFlags(layout).height;
		if (height_above == 0) return CommandCost(INVALID_STRING_ID);
		const int too_low = GetBridgeTooLowHeightDifference(tile, height_above, bridge_above.height);
		if (too_low > 0) return CommandCostWithParam(GetBridgeTooLowMessageForStationType(station_type), too_low);
	} else if (!statspec) {
		/* Default stations/waypoints */
		const int too_low = GetBridgeTooLowHeightDifference(tile, layout < 4 ? 2 : 5, bridge_above.height);
		if (too_low > 0) return CommandCostWithParam(GetBridgeTooLowMessageForStationType(station_type), too_low);
	} else {
		if (!_settings_game.construction.allow_stations_under_bridges) return CommandCost(INVALID_STRING_ID);
	}

	BridgePiecePillarFlags disallowed_pillar_flags;
	if (statspec != nullptr && statspec->internal_flags.Test(StationSpecIntlFlag::BridgeDisallowedPillarsSet)) {
		/* Pillar flags set by NewGRF */
		disallowed_pillar_flags = (BridgePiecePillarFlags) statspec->GetBridgeAboveFlags(layout).disallowed_pillars;
	} else if (!statspec) {
		/* Default stations/waypoints */
		if (layout < 8) {
			static const uint8_t st_flags[8] = { 0x50, 0xA0, 0x50, 0xA0, 0x50 | 0x26, 0xA0 | 0x1C, 0x50 | 0x89, 0xA0 | 0x43 };
			disallowed_pillar_flags = (BridgePiecePillarFlags) st_flags[layout];
		} else {
			disallowed_pillar_flags = (BridgePiecePillarFlags) 0;
		}
	} else if (GetStationTileFlags(layout, statspec).Test(StationSpec::TileFlag::Blocked)) {
		/* Non-track station tiles */
		disallowed_pillar_flags = (BridgePiecePillarFlags) 0;
	} else {
		/* Tracked station tiles */
		const Axis axis = HasBit(layout, 0) ? Axis::Y : Axis::X;
		disallowed_pillar_flags = (BridgePiecePillarFlags) (axis == Axis::X ? 0x50 : 0xA0);
	}

	if ((GetBridgeTilePillarFlags(tile, bridge_above) & disallowed_pillar_flags) == 0) {
		return CommandCost();
	} else {
		return CommandCost(STR_ERROR_BRIDGE_PILLARS_OBSTRUCT_STATION);
	}
}

CommandCost IsRailStationBridgeAboveOk(TileIndex tile, const StationSpec *statspec, StationType station_type, uint8_t layout)
{
	if (!IsBridgeAbove(tile)) return CommandCost();

	return IsRailStationBridgeAboveOk(tile, statspec, station_type, layout, GetBridgeAboveInfo(tile));
}

CommandCost IsRoadStopBridgeAboveOK(TileIndex tile, const RoadStopSpec *spec, StationType station_type, bool drive_through, bool yard, bool road, DiagDirection entrance, BridgeAboveInfo bridge_above)
{
	/* A motorway waypoint's sign gantry would clip the deck. */
	if (station_type == StationType::RoadWaypoint && IsMotorwayRoadTile(tile)) return CommandCost(STR_ERROR_MOTORWAY_WAYPOINT_UNDER_BRIDGE);
	if (spec != nullptr && spec->internal_flags.Test(RoadStopSpecIntlFlag::BridgeHeightsSet)) {
		int height = spec->bridge_height[drive_through ? (GFX_TRUCK_BUS_DRIVETHROUGH_OFFSET + to_underlying(DiagDirToAxis(entrance))) : to_underlying(entrance)];
		if (height == 0) return CommandCost(INVALID_STRING_ID);
		const int too_low = GetBridgeTooLowHeightDifference(tile, height, bridge_above.height);
		if (too_low > 0) return CommandCostWithParam(GetBridgeTooLowMessageForStationType(station_type), too_low);
	} else {
		/* A yard's truck lamps stand past 2 levels, its bus shelters and a lay-by's furniture past 1 (DESIGN.md Road stops that hold more). */
		const int yard_clearance = station_type == StationType::Truck ? 3 : 2;
		/* A drive-through stop with a road on it and no NewGRF look is a lay-by. A tram-only one keeps the stock stop's low look. */
		const bool lay_by = drive_through && road && spec == nullptr && station_type != StationType::RoadWaypoint;
		const int clearance = yard ? yard_clearance : (drive_through && !lay_by ? 1 : 2);
		const int too_low = GetBridgeTooLowHeightDifference(tile, clearance, bridge_above.height);
		if (too_low > 0) return CommandCostWithParam(GetBridgeTooLowMessageForStationType(station_type), too_low);
	}

	BridgePiecePillarFlags disallowed_pillar_flags = (BridgePiecePillarFlags) 0;
	if (spec != nullptr && spec->internal_flags.Test(RoadStopSpecIntlFlag::BridgeDisallowedPillarsSet)) {
		disallowed_pillar_flags = (BridgePiecePillarFlags) spec->bridge_disallowed_pillars[drive_through ? (GFX_TRUCK_BUS_DRIVETHROUGH_OFFSET + to_underlying(DiagDirToAxis(entrance))) : to_underlying(entrance)];
	} else if (drive_through) {
		disallowed_pillar_flags = (BridgePiecePillarFlags) (DiagDirToAxis(entrance) == Axis::X ? 0x50 : 0xA0);
	} else {
		SetBit(disallowed_pillar_flags, 4 + to_underlying(entrance));
	}
	if ((GetBridgeTilePillarFlags(tile, bridge_above) & disallowed_pillar_flags) == 0) {
		return CommandCost();
	} else {
		return CommandCost(STR_ERROR_BRIDGE_PILLARS_OBSTRUCT_STATION);
	}
}

/** Each terminal kind's height from #DockPiece::Cranes in levels, its art's top rounded up (docs/sets-ports.md). */
static constexpr std::array<int, 4> DOCK_TERMINAL_LEVELS = {6, 5, 2, 3};
/** Levels a bridge over the tiles a crane's boom reaches must clear above the crane's tile. The ne and nw booms rise a few pixels past 5. */
static constexpr int CRANE_BOOM_LEVELS = 6;
/** Tiles in front of a crane that its boom reaches over: the quay or pier root, and the next tile, where a ship moors off a quay. */
static constexpr int CRANE_BOOM_TILES = 2;

/** Whether a bridge at @p bridge_above clears @p levels above height @p z. */
static CommandCost IsBridgeAboveClear(int z, BridgeAboveInfo bridge_above, int levels)
{
	const int too_low = z + levels - bridge_above.height;
	if (too_low > 0) return CommandCostWithParam(GetBridgeTooLowMessageForStationType(StationType::Dock), too_low * TILE_HEIGHT_STEP);
	return CommandCost();
}

/** Whether a terminal piece of @p kind on @p tile fits under @p bridge_above. */
static CommandCost IsDockTerminalBridgeAboveOK(TileIndex tile, DockPiece kind, BridgeAboveInfo bridge_above)
{
	if (GetBridgeTilePillarFlags(tile, bridge_above) != 0) return CommandCost(STR_ERROR_BRIDGE_PILLARS_OBSTRUCT_STATION);
	return IsBridgeAboveClear(GetTileMaxZ(tile), bridge_above, DOCK_TERMINAL_LEVELS[to_underlying(kind) - to_underlying(DockPiece::Cranes)]);
}

/** Whether the boom of any crane piece facing @p tile clears a bridge at @p bridge_above over it. It applies on any tile type,
 * since a crane stays when its quay is removed. */
CommandCost IsCraneBoomBridgeAboveOK(TileIndex tile, BridgeAboveInfo bridge_above)
{
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		const TileIndexDiffC step = TileIndexDiffCByDiagDir(dir);
		for (int distance = 1; distance <= CRANE_BOOM_TILES; distance++) {
			const TileIndex crane = TileAddWrap(tile, distance * step.x, distance * step.y);
			if (!IsValidTile(crane) || !IsDockTerminalTile(crane) || GetDockTerminalKind(crane) != DockPiece::Cranes) continue;
			if (GetDockTerminalFront(crane) != ReverseDiagDir(dir)) continue;
			if (CommandCost ret = IsBridgeAboveClear(GetTileMaxZ(crane), bridge_above, CRANE_BOOM_LEVELS); ret.Failed()) return ret;
		}
	}
	return CommandCost();
}

CommandCost IsDockBridgeAboveOK(TileIndex tile, BridgeAboveInfo bridge_above)
{
	if (IsDockTerminalTile(tile)) return IsDockTerminalBridgeAboveOK(tile, GetDockTerminalKind(tile), bridge_above);
	if (CommandCost ret = IsCraneBoomBridgeAboveOK(tile, bridge_above); ret.Failed()) return ret;
	const int tile_min_z = GetTileZ(tile); // Height of lower/water level
	const int height_clearance = 3;
	if (tile_min_z + height_clearance > bridge_above.height) {
		return CommandCostWithParam(GetBridgeTooLowMessageForStationType(StationType::Dock), (tile_min_z + height_clearance - bridge_above.height) * TILE_HEIGHT_STEP);
	}

	return CommandCost();
}

/**
 * Checks if a rail station can be built at the given area.
 * @param tile_area Area to check.
 * @param flags Operation to perform.
 * @param axis Rail station axis.
 * @param station StationID to be queried and returned if available.
 * @param rt The rail type to check for (overbuilding rail stations over rail).
 * @param affected_vehicles List of trains with PBS reservations on the tiles
 * @param spec_class Station class.
 * @param spec_index Index into the station class.
 * @param plat_len Platform length.
 * @param numtracks Number of platforms.
 * @return The cost in case of success, or an error code if it failed.
 */
static CommandCost CheckFlatLandRailStation(TileArea tile_area, DoCommandFlags flags, Axis axis, StationID *station, RailType rt, std::vector<Train *> &affected_vehicles, StationClassID spec_class, uint16_t spec_index, uint8_t plat_len, uint8_t numtracks)
{
	CommandCost cost(ExpensesType::Construction);
	int allowed_z = -1;
	DiagDirections invalid_dirs = AxisToDiagDirs(axis);

	const StationSpec *statspec = StationClass::Get(spec_class)->GetSpec(spec_index);
	bool slope_cb = statspec != nullptr && statspec->callback_mask.Test(StationCallbackMask::SlopeCheck);

	for (TileIndex tile_cur : tile_area) {
		CommandCost ret = CheckBuildableTile(tile_cur, invalid_dirs, allowed_z, false, false);
		if (ret.Failed()) return ret;
		cost.AddCost(ret.GetCost());

		if (slope_cb) {
			/* Do slope check if requested. */
			ret = PerformStationTileSlopeCheck(tile_area.tile, tile_cur, rt, statspec, axis, plat_len, numtracks);
			if (ret.Failed()) return ret;
		}

		/* if station is set, then we have special handling to allow building on top of already existing stations.
		 * so station points to StationID::Invalid() if we can build on any station.
		 * Or it points to a station if we're only allowed to build on exactly that station. */
		if (station != nullptr && IsTileType(tile_cur, TileType::Station)) {
			if (!IsRailStation(tile_cur)) {
				return ClearTile_Station(tile_cur, DoCommandFlag::Auto); // get error message
			} else {
				StationID st = GetStationIndex(tile_cur);
				if (*station == StationID::Invalid()) {
					*station = st;
				} else if (*station != st) {
					return CommandCost(STR_ERROR_ADJOINS_MORE_THAN_ONE_EXISTING);
				}
				if (_settings_game.vehicle.train_braking_model == TBM_REALISTIC && HasStationReservation(tile_cur)) {
					CommandCost ret = CheckTrainReservationPreventsTrackModification(tile_cur, GetRailStationTrack(tile_cur));
					if (ret.Failed()) return ret;
				}
			}
		} else {
			/* If we are building a station with a valid railtype, we may be able to overbuild an existing rail tile. */
			if (rt != INVALID_RAILTYPE && IsPlainRailTile(tile_cur)) {
				/* Don't overbuild signals. */
				if (HasSignals(tile_cur)) return CommandCost(STR_ERROR_MUST_REMOVE_SIGNALS_FIRST);

				/* The current rail type must have power on the to-be-built type (e.g. convert normal rail to electrified rail). */
				if (HasPowerOnRail(GetRailType(tile_cur), rt)) {
					/* The existing track must align with the desired station axis. */
					Track track = AxisToTrack(axis);
					if (GetTrackBits(tile_cur) == TrackToTrackBits(track)) {
						/* Check for trains having a reservation for this tile. */
						if (HasBit(GetRailReservationTrackBits(tile_cur), track)) {
							Train *v = GetTrainForReservation(tile_cur, track);
							if (v != nullptr) {
								CommandCost ret = CheckTrainReservationPreventsTrackModification(v);
								if (ret.Failed()) return ret;
								affected_vehicles.push_back(v);
							}
						}
						CommandCost ret = Command<Commands::RemoveRail>::Do(flags, tile_cur, track);
						if (ret.Failed()) return ret;
						cost.AddCost(ret.GetCost());
						/* With DoCommandFlags{flags}.Reset(DoCommandFlag::Execute) CmdLandscapeClear would fail since the rail still exists */
						continue;
					}
				}
			}
			ret = Command<Commands::LandscapeClear>::Do(flags, tile_cur);
			if (ret.Failed()) return ret;
			cost.AddCost(ret.GetCost());
		}
	}

	return cost;
}

/**
 * Why building drive-through stops of @p station over @p area would leave a stop beside a lit arm too short for its
 * longest vehicle (DESIGN.md Diagonal roads), else INVALID_STRING_ID. The area is tried whole, so a run dragged out at
 * once is measured at its full length. A new station tries as StationID::Invalid(), joining no stop beside it.
 */
static StringID DriveThroughStopsLightError(const TileArea &area, StationID station, StationType station_type, Axis axis, RoadType rt)
{
	std::vector<TileIndex> tiles;
	for (TileIndex tile : area) tiles.push_back(tile);
	return RoadLightBuildError(tiles, [&]() {
		for (TileIndex tile : tiles) {
			const RoadType road_rt = MayHaveRoad(tile) && GetRoadType(tile, RoadTramType::Road) != INVALID_ROADTYPE ? GetRoadType(tile, RoadTramType::Road) : (RoadTypeIsRoad(rt) ? rt : INVALID_ROADTYPE);
			const RoadType tram_rt = MayHaveRoad(tile) && GetRoadType(tile, RoadTramType::Tram) != INVALID_ROADTYPE ? GetRoadType(tile, RoadTramType::Tram) : (RoadTypeIsTram(rt) ? rt : INVALID_ROADTYPE);
			if (IsTileType(tile, TileType::Station)) {
				SetRoadType(tile, GetRoadTramType(rt), GetRoadTramType(rt) == RoadTramType::Road ? road_rt : tram_rt);
				continue;
			}
			MakeDriveThroughRoadStop(tile, _current_company, _current_company, _current_company, station, station_type, road_rt, tram_rt, axis);
		}
	});
}

/**
 * Why removing the drive-through stops on @p tiles, leaving the road types @p kept, would leave a stop beside a lit arm
 * too short for its longest vehicle, else INVALID_STRING_ID. A light the removal turns off goes as it would.
 */
static StringID DriveThroughStopsRemoveLightError(const std::vector<TileIndex> &tiles, const std::vector<std::pair<RoadType, RoadType>> &kept)
{
	if (tiles.empty()) return INVALID_STRING_ID;
	return RoadLightBuildError(tiles, [&]() {
		for (size_t i = 0; i < tiles.size(); i++) {
			const TileIndex tile = tiles[i];
			const auto [road_rt, tram_rt] = kept[i];
			if (road_rt == INVALID_ROADTYPE && tram_rt == INVALID_ROADTYPE) {
				MakeClear(tile, ClearGround::Grass, 3);
				continue;
			}
			MakeRoadNormal(tile, AxisToRoadBits(GetDriveThroughStopAxis(tile)), road_rt, tram_rt, TownID::Invalid(), _current_company, _current_company);
		}
	}, true);
}

/**
 * Checks if a road stop can be built at the given tile.
 * @param tile_area Area to check.
 * @param spec Road stop spec.
 * @param flags Operation to perform.
 * @param invalid_dirs Prohibited directions (set of DiagDirections).
 * @param is_drive_through True if trying to build a drive-through station.
 * @param station_type Station type (bus, truck or road waypoint).
 * @param axis Axis of a drive-through road stop.
 * @param station StationID to be queried and returned if available.
 * @param rt Road type to build.
 * @param require_road Is existing road required.
 * @return The cost in case of success, or an error code if it failed.
 */
CommandCost CheckFlatLandRoadStop(TileArea tile_area, const RoadStopSpec *spec, DoCommandFlags flags, DiagDirections invalid_dirs, bool is_drive_through, StationType station_type, Axis axis, StationID *station, RoadType rt, bool require_road, DiagDirection yard_facing)
{
	CommandCost cost(ExpensesType::Construction);
	int allowed_z = -1;
	const bool yard = yard_facing != DiagDirection::Invalid;
	/* A yard's tiles are drive-through stop tiles, built on cleared land as a bay stop is. */
	const bool through = is_drive_through || yard;
	const RoadBits stop_bits = through ? AxisToRoadBits(axis) : DiagDirToRoadBits(invalid_dirs.FindFirstBit());

	for (TileIndex cur_tile : tile_area) {
		if (IsMotorwayRoadType(rt) || IsMotorwayRoadTile(cur_tile)) {
			if (station_type != StationType::RoadWaypoint) return CommandCost(IsDiagonalMotorwayTile(cur_tile) ? STR_ERROR_MOTORWAY_DIAGONAL_STOP : STR_ERROR_MOTORWAY_NO_STOPS);
			const StringID error = MotorwayWaypointError(cur_tile);
			if (error != INVALID_STRING_ID) return CommandCost(error);
		} else if (GetRoadTramType(rt) == RoadTramType::Road) {
			const StringID error = MotorwayRoadMeetError(cur_tile, stop_bits & ~GetAnyRoadBits(cur_tile, RoadTramType::Road));
			if (error != INVALID_STRING_ID) return CommandCost(error);
		}
		/* A tram stop's bits count as tram, a road stop's as road, and either ends the plain straight. */
		const RoadTileFeature stop_feature = station_type == StationType::RoadWaypoint ? RoadTileFeature::Waypoint : RoadTileFeature::Stop;
		CommandCost junction_ret = CheckRoadJunctionTakesFeature(cur_tile, GetRoadTramType(rt), stop_bits, stop_feature);
		if (junction_ret.Failed()) return junction_ret;
		/* A stop or waypoint turns a lit zebra's tile into a station, which takes no light. */
		if (is_drive_through && IsRoadLightTile(cur_tile)) return CommandCost(STR_ERROR_ROAD_LIGHTS_WOULD_GO_DARK);
		if (is_drive_through && !IsTileType(cur_tile, TileType::Station) && (rt != INVALID_ROADTYPE || IsNormalRoadTile(cur_tile))) {
			const RoadTramType rtt = rt != INVALID_ROADTYPE ? GetRoadTramType(rt) : RoadTramType::Road;
			const StringID light_error = RoadLightBuildError({cur_tile}, [&]() {
				if (!IsNormalRoadTile(cur_tile)) {
					MakeRoadNormal(cur_tile, stop_bits, rtt == RoadTramType::Road ? rt : INVALID_ROADTYPE, rtt == RoadTramType::Tram ? rt : INVALID_ROADTYPE, TownID::Invalid(), _current_company, _current_company);
					return;
				}
				SetRoadBits(cur_tile, GetRoadBits(cur_tile, rtt) | stop_bits, rtt);
				if (rt != INVALID_ROADTYPE && GetRoadType(cur_tile, rtt) == INVALID_ROADTYPE) SetRoadType(cur_tile, rtt, rt);
			});
			if (light_error != INVALID_STRING_ID) return CommandCost(light_error);
		}
		if (!yard) {
			const StringID error = YardHeadMeetError(cur_tile, stop_bits);
			if (error != INVALID_STRING_ID) return CommandCost(error);
		}

		CommandCost ret = CheckBuildableTile(cur_tile, invalid_dirs, allowed_z, !through, false);
		if (ret.Failed()) return ret;
		cost.AddCost(ret.GetCost());

		if (IsBridgeAbove(cur_tile)) {
			const bool road = (rt != INVALID_ROADTYPE && RoadTypeIsRoad(rt)) || (MayHaveRoad(cur_tile) && GetRoadTypeRoad(cur_tile) != INVALID_ROADTYPE);
			const DiagDirection entrance = yard ? yard_facing : invalid_dirs.FindFirstBit();
			CommandCost bridge_ret = IsRoadStopBridgeAboveOK(cur_tile, spec, station_type, through, yard, road, entrance, GetBridgeAboveInfo(cur_tile));
			if (bridge_ret.Failed()) return bridge_ret;
		}

		/* If station is set, then we have special handling to allow building on top of already existing stations.
		 * Station points to StationID::Invalid() if we can build on any station.
		 * Or it points to a station if we're only allowed to build on exactly that station. */
		if (station != nullptr && IsTileType(cur_tile, TileType::Station)) {
			if (!IsAnyRoadStop(cur_tile)) {
				return ClearTile_Station(cur_tile, DoCommandFlag::Auto); // Get error message.
			} else {
				if (station_type != GetStationType(cur_tile) ||
						through != IsDriveThroughStopTile(cur_tile) ||
						yard != IsRoadYardTile(cur_tile)) {
					return ClearTile_Station(cur_tile, DoCommandFlag::Auto); // Get error message.
				}
				/* Drive-through station in the wrong direction. */
				if (through && GetDriveThroughStopAxis(cur_tile) != axis) {
					return CommandCost(STR_ERROR_DRIVE_THROUGH_DIRECTION);
				}
				if (yard && GetRoadYardFacing(cur_tile) != yard_facing) return CommandCost(STR_ERROR_DRIVE_THROUGH_DIRECTION);
				StationID st = GetStationIndex(cur_tile);
				if (*station == StationID::Invalid()) {
					*station = st;
				} else if (*station != st) {
					return CommandCost(STR_ERROR_ADJOINS_MORE_THAN_ONE_EXISTING);
				}
			}
		} else {
			bool build_over_road = is_drive_through && IsNormalRoadTile(cur_tile);
			/* Road bits in the wrong direction. */
			RoadBits rb = IsNormalRoadTile(cur_tile) ? GetAllRoadBits(cur_tile) : ROAD_NONE;
			/* A pair's road bits read as a crossroads (DESIGN.md Diagonal roads). */
			if (build_over_road && HasRoadHalfPieces(cur_tile)) return CommandCost(STR_ERROR_ROAD_DIAGONAL_IN_THE_WAY);
			if (build_over_road && (rb & (axis == Axis::X ? ROAD_Y : ROAD_X)).Any()) {
				/* Someone was pedantic and *NEEDED* three fracking different error messages. */
				switch (CountBits(rb)) {
					case 1:
						return CommandCost(STR_ERROR_DRIVE_THROUGH_DIRECTION);

					case 2:
						if (rb == ROAD_X || rb == ROAD_Y) return CommandCost(STR_ERROR_DRIVE_THROUGH_DIRECTION);
						return CommandCost(STR_ERROR_DRIVE_THROUGH_CORNER);

					default: // 3 or 4
						return CommandCost(STR_ERROR_DRIVE_THROUGH_JUNCTION);
				}
			}

			if (build_over_road) {
				/* There is a road, check if we can build road+tram stop over it. */
				RoadType road_rt = GetRoadType(cur_tile, RoadTramType::Road);
				if (road_rt != INVALID_ROADTYPE) {
					Owner road_owner = GetRoadOwner(cur_tile, RoadTramType::Road);
					if (road_owner == OWNER_TOWN) {
						if (!_settings_game.construction.road_stop_on_town_road) return CommandCost(STR_ERROR_DRIVE_THROUGH_ON_TOWN_ROAD);
					} else if (!_settings_game.construction.road_stop_on_competitor_road && road_owner != OWNER_NONE) {
						ret = CheckOwnership(road_owner);
						if (ret.Failed()) return ret;
					}
					uint num_pieces = CountBits(GetRoadBits(cur_tile, RoadTramType::Road));

					if (rt != INVALID_ROADTYPE && RoadTypeIsRoad(rt) && !HasPowerOnRoad(rt, road_rt)) return CommandCost(STR_ERROR_NO_SUITABLE_ROAD);

					cost.AddCost(RoadBuildCost(road_rt) * (2 - num_pieces));
				} else if (rt != INVALID_ROADTYPE && RoadTypeIsRoad(rt)) {
					cost.AddCost(RoadBuildCost(rt) * 2);
				}

				/* There is a tram, check if we can build road+tram stop over it. */
				RoadType tram_rt = GetRoadType(cur_tile, RoadTramType::Tram);
				if (tram_rt != INVALID_ROADTYPE) {
					Owner tram_owner = GetRoadOwner(cur_tile, RoadTramType::Tram);
					if (Company::IsValidID(tram_owner) &&
							(!_settings_game.construction.road_stop_on_competitor_road ||
							/* Disallow breaking end-of-line of someone else
							 * so trams can still reverse on this tile. */
							HasExactlyOneBit(GetRoadBits(cur_tile, RoadTramType::Tram)))) {
						ret = CheckOwnership(tram_owner);
						if (ret.Failed()) return ret;
					}
					uint num_pieces = CountBits(GetRoadBits(cur_tile, RoadTramType::Tram));

					if (rt != INVALID_ROADTYPE && RoadTypeIsTram(rt) && !HasPowerOnRoad(rt, tram_rt)) return CommandCost(STR_ERROR_NO_SUITABLE_ROAD);

					cost.AddCost(RoadBuildCost(tram_rt) * (2 - num_pieces));
				} else if (rt != INVALID_ROADTYPE && RoadTypeIsTram(rt)) {
					cost.AddCost(RoadBuildCost(rt) * 2);
				}
			} else if (require_road) {
				return CommandCost(STR_ERROR_THERE_IS_NO_ROAD);
			} else {
				/* A bay stop or a yard opening onto a lit arm's edge ends that arm as no road a light holds on does. */
				if (!is_drive_through) {
					ret = Command<Commands::LandscapeClear>::Do(DoCommandFlags{flags}.Reset(DoCommandFlag::Execute), cur_tile);
					if (ret.Failed()) return ret;
					const StringID light_error = RoadLightBuildError({cur_tile}, [&]() {
						if (yard) {
							MakeDriveThroughRoadStop(cur_tile, _current_company, _current_company, _current_company, StationID::Invalid(), station_type, rt, INVALID_ROADTYPE, axis);
							MakeRoadYard(cur_tile, yard_facing);
							return;
						}
						const RoadStopType stop_type = station_type == StationType::Truck ? RoadStopType::Truck : RoadStopType::Bus;
						MakeRoadStop(cur_tile, _current_company, StationID::Invalid(), stop_type, rt, INVALID_ROADTYPE, invalid_dirs.FindFirstBit());
					});
					if (light_error != INVALID_STRING_ID) return CommandCost(light_error);
				}
				ret = Command<Commands::LandscapeClear>::Do(flags, cur_tile);
				if (ret.Failed()) return ret;
				cost.AddCost(ret.GetCost());
				cost.AddCost(RoadBuildCost(rt) * 2);
			}
		}
	}

	return cost;
}

/**
 * Checks if an airport can be built at the given location and clear the area.
 * @param tile_iter Airport tile iterator.
 * @param flags Operation to perform.
 * @param station StationID of airport allowed in search area.
 * @return The cost in case of success, or an error code if it failed.
 */
static CommandCost CheckFlatLandAirport(AirportTileTableIterator tile_iter, DoCommandFlags flags, StationID *station)
{
	CommandCost cost(ExpensesType::Construction);
	int allowed_z = -1;

	for (; tile_iter != INVALID_TILE; ++tile_iter) {
		const TileIndex tile_cur = tile_iter;
		CommandCost ret = CheckBuildableTile(tile_cur, {}, allowed_z, true, true);
		if (ret.Failed()) return ret;
		cost.AddCost(ret.GetCost());

		/* if station is set, then allow building on top of an already
		 * existing airport, either the one in *station if it is not
		 * StationID::Invalid(), or anyone otherwise and store which one
		 * in *station */
		if (station != nullptr && IsTileType(tile_cur, TileType::Station)) {
			if (!IsAirport(tile_cur)) {
				return ClearTile_Station(tile_cur, DoCommandFlag::Auto); // get error message
			} else {
				StationID st = GetStationIndex(tile_cur);
				if (*station == StationID::Invalid()) {
					*station = st;
				} else if (*station != st) {
					return CommandCost(STR_ERROR_ADJOINS_MORE_THAN_ONE_EXISTING);
				}
			}
		} else {
			ret = Command<Commands::LandscapeClear>::Do(flags, tile_cur);
			if (ret.Failed()) return ret;
			cost.AddCost(ret.GetCost());
		}
	}

	return cost;
}

/**
 * Check whether we can expand the rail part of the given station.
 * @param st the station to expand
 * @param new_ta the current (and if all is fine new) tile area of the rail part of the station
 * @return Succeeded or failed command.
 */
CommandCost CanExpandRailStation(const BaseStation *st, TileArea &new_ta)
{
	TileArea cur_ta = st->train_station;

	/* determine new size of train station region.. */
	int x = std::min(TileX(cur_ta.tile), TileX(new_ta.tile));
	int y = std::min(TileY(cur_ta.tile), TileY(new_ta.tile));
	new_ta.w = (uint16_t)std::max(TileX(cur_ta.tile) + cur_ta.w, TileX(new_ta.tile) + new_ta.w) - x;
	new_ta.h = (uint16_t)std::max(TileY(cur_ta.tile) + cur_ta.h, TileY(new_ta.tile) + new_ta.h) - y;
	new_ta.tile = TileXY(x, y);

	/* make sure the final size is not too big. */
	if (new_ta.w > _settings_game.station.station_spread || new_ta.h > _settings_game.station.station_spread) {
		return CommandCost(STR_ERROR_STATION_TOO_SPREAD_OUT);
	}

	return CommandCost();
}

static inline uint8_t *CreateSingle(uint8_t *layout, int n)
{
	int i = n;
	do *layout++ = 0; while (--i);
	layout[((n - 1) >> 1) - n] = 2;
	return layout;
}

static inline uint8_t *CreateMulti(uint8_t *layout, int n, uint8_t b)
{
	int i = n;
	do *layout++ = b; while (--i);
	if (n > 4) {
		layout[0 - n] = 0;
		layout[n - 1 - n] = 0;
	}
	return layout;
}

/**
 * Create the station layout for the given number of tracks and platform length.
 * @param layout    The layout to write to.
 * @param numtracks The number of tracks to write.
 * @param plat_len  The length of the platforms.
 * @param statspec  The specification of the station to (possibly) get the layout from.
 */
void GetStationLayout(uint8_t *layout, uint numtracks, uint plat_len, const StationSpec *statspec)
{
	if (statspec != nullptr) {
		auto found = statspec->layouts.find(GetStationLayoutKey(numtracks, plat_len));
		if (found != std::end(statspec->layouts)) {
			/* Custom layout defined, copy to buffer. */
			std::copy(std::begin(found->second), std::end(found->second), layout);
			return;
		}
	}

	if (plat_len == 1) {
		CreateSingle(layout, numtracks);
	} else {
		if (numtracks & 1) layout = CreateSingle(layout, plat_len);
		int n = numtracks >> 1;

		while (--n >= 0) {
			layout = CreateMulti(layout, plat_len, 4);
			layout = CreateMulti(layout, plat_len, 6);
		}
	}
}

/**
 * Find a nearby station that joins this station.
 * @tparam T the class to find a station for
 * @tparam F the filter functor type
 * @param error_message the error message when building a station on top of others
 * @param existing_station an existing station we build over
 * @param station_to_join the station to join to
 * @param adjacent whether adjacent stations are allowed
 * @param ta the area of the newly build station
 * @param st 'return' pointer for the found station
 * @param error_message the error message when building a station on top of others
 * @param filter The filter to remove unwanted stations.
 * @return command cost with the error or 'okay'
 */
template <class T, class F>
CommandCost FindJoiningBaseStation(StationID existing_station, StationID station_to_join, bool adjacent, TileArea ta, T **st, StringID error_message, F filter)
{
	assert(*st == nullptr);
	bool check_surrounding = true;

	if (existing_station != StationID::Invalid()) {
		if (adjacent && existing_station != station_to_join) {
			/* You can't build an adjacent station over the top of one that
			 * already exists. */
			return CommandCost(error_message);
		} else {
			/* Extend the current station, and don't check whether it will
			 * be near any other stations. */
			T *candidate = T::GetIfValid(existing_station);
			if (candidate != nullptr && filter(candidate)) *st = candidate;
			check_surrounding = (*st == nullptr);
		}
	} else {
		/* There's no station here. Don't check the tiles surrounding this
		 * one if the company wanted to build an adjacent station. */
		if (adjacent) check_surrounding = false;
	}

	if (check_surrounding) {
		/* Make sure there is no more than one other station around us that is owned by us. */
		CommandCost ret = GetStationAround(ta, existing_station, _current_company, st, filter);
		if (ret.Failed()) return ret;
	}

	/* Distant join */
	if (*st == nullptr && station_to_join != StationID::Invalid()) *st = T::GetIfValid(station_to_join);

	return CommandCost();
}

/**
 * Find a nearby station that joins this station.
 * @param existing_station an existing station we build over
 * @param station_to_join the station to join to
 * @param adjacent whether adjacent stations are allowed
 * @param ta the area of the newly build station
 * @param st 'return' pointer for the found station
 * @param error_message the error message when building a station on top of others
 * @return command cost with the error or 'okay'
 */
static CommandCost FindJoiningStation(StationID existing_station, StationID station_to_join, bool adjacent, TileArea ta, Station **st, IndustryID part_for, StringID error_message = STR_ERROR_MUST_REMOVE_RAILWAY_STATION_FIRST)
{
	/* The station under the new tiles always takes them, and a distant join names its station. */
	/* The search meets each nearby station once per tile, so the last answer is kept. */
	StationID checked = StationID::Invalid();
	bool checked_joins = false;
	return FindJoiningBaseStation<Station>(existing_station, station_to_join, adjacent, ta, st, error_message, [&](const Station *near) -> bool {
		if (near->index == existing_station) return true;
		if (near->index != checked) {
			checked = near->index;
			checked_joins = !ServesTraderOf(near, part_for);
		}
		return checked_joins;
	});
}

/**
 * Find a nearby waypoint that joins this waypoint.
 * @param existing_waypoint an existing waypoint we build over
 * @param waypoint_to_join the waypoint to join to
 * @param adjacent whether adjacent waypoints are allowed
 * @param ta the area of the newly build waypoint
 * @param wp 'return' pointer for the found waypoint
 * @return command cost with the error or 'okay'
 */
CommandCost FindJoiningWaypoint(StationID existing_waypoint, StationID waypoint_to_join, bool adjacent, TileArea ta, Waypoint **wp, bool is_road)
{
	return FindJoiningBaseStation<Waypoint>(existing_waypoint, waypoint_to_join, adjacent, ta, wp,
			is_road ? STR_ERROR_MUST_REMOVE_ROADWAYPOINT_FIRST : STR_ERROR_MUST_REMOVE_RAILWAYPOINT_FIRST,
			[is_road](Waypoint *wp) -> bool { return HasBit(wp->waypoint_flags, WPF_ROAD) == is_road; });
}

/**
 * Clear any rail station platform reservation ahead of and behind train.
 * @param v vehicle which may hold reservations
 */
void FreeTrainStationPlatformReservation(const Train *v)
{
	Train *moving_front = v->GetMovingFront();
	Train *moving_back = v->GetMovingBack();
	if (IsRailStationTile(moving_front->tile)) SetRailStationPlatformReservation(moving_front->tile, TrackdirToExitdir(moving_front->GetVehicleTrackdir()), false);
	if (IsRailStationTile(moving_back->tile)) SetRailStationPlatformReservation(moving_back->tile, TrackdirToExitdir(ReverseTrackdir(moving_back->GetVehicleTrackdir())), false);
}

/**
 * Clear platform reservation during station building/removing.
 * @param v vehicle which holds reservation
 */
static void FreeTrainReservation(Train *v)
{
	FreeTrainTrackReservation(v);
	FreeTrainStationPlatformReservation(v);
}

/**
 * Restore platform reservation during station building/removing.
 * @param v vehicle which held reservation
 */
static void RestoreTrainReservation(Train *v)
{
	Train *moving_front = v->GetMovingFront();
	Train *moving_back = v->GetMovingBack();
	if (IsRailStationTile(moving_front->tile)) SetRailStationPlatformReservation(moving_front->tile, TrackdirToExitdir(moving_front->GetVehicleTrackdir()), true);
	TryPathReserve(v, true, true);
	if (IsRailStationTile(moving_back->tile)) SetRailStationPlatformReservation(moving_back->tile, TrackdirToExitdir(ReverseTrackdir(moving_back->GetVehicleTrackdir())), true);
}

/**
 * Get station tile flags for the given StationGfx.
 * @param gfx StationGfx of station tile.
 * @param statspec Station spec of station tile.
 * @return Tile flags to apply.
 */
static StationSpec::TileFlags GetStationTileFlags(StationGfx gfx, const StationSpec *statspec)
{
	/* Default stations do not draw pylons under roofs (gfx >= 4) */
	if (statspec == nullptr || gfx >= statspec->tileflags.size()) return gfx < 4 ? StationSpec::TileFlag::Pylons : StationSpec::TileFlags{};
	return statspec->tileflags[gfx];
}

/**
 * Set rail station tile flags for the given tile.
 * @param tile Tile to set flags on.
 * @param statspec Statspec of the tile.
 */
void SetRailStationTileFlags(TileIndex tile, const StationSpec *statspec)
{
	const auto flags = GetStationTileFlags(GetStationGfx(tile), statspec);
	SetStationTileBlocked(tile, IsRailStation(tile) && flags.Test(StationSpec::TileFlag::Blocked));
	SetStationTileHavePylons(tile, flags.Test(StationSpec::TileFlag::Pylons));
	SetStationTileHaveWires(tile, !flags.Test(StationSpec::TileFlag::NoWires));
}

/** Whether a tile is a platform of the station along the axis. */
static bool IsPlatformOf(TileIndex tile, const Station *st, Axis axis)
{
	return tile != INVALID_TILE && IsRailStationTile(tile) && GetStationIndex(tile) == st->index && GetRailStationAxis(tile) == axis;
}

/**
 * What the platforms of a rail station build cost (DESIGN.md Money): a station's first platform by the tile, each further one at a flat price, so a
 * big station costs by its platforms. A track lining up with, or rebuilding, a platform the station already has lengthens it by the tile.
 * @param st The station joined, nullptr for a new one.
 * @param tile_org North tile of the build.
 * @param axis Axis of the platforms.
 * @param numtracks Number of tracks built.
 * @param plat_len Length of each track.
 * @param rt Railtype of the tracks.
 * @return The cost of the tracks, rails included.
 */
static Money RailPlatformsCost(const Station *st, TileIndex tile_org, Axis axis, uint8_t numtracks, uint8_t plat_len, RailType rt)
{
	const Money tile_price = _price[Price::BuildStationRailLength] + RailBuildCost(rt);
	const bool along_x = axis == Axis::X;
	const bool joins_platforms = st != nullptr && st->train_station.tile != INVALID_TILE;
	bool has_platform = joins_platforms;
	Money cost = 0;
	for (uint i = 0; i < numtracks; i++) {
		const TileIndex first = along_x ? TileAddWrap(tile_org, 0, i) : TileAddWrap(tile_org, i, 0);
		bool lengthens = false;
		for (int k = -1; joins_platforms && k <= plat_len && !lengthens; k++) {
			lengthens = IsPlatformOf(along_x ? TileAddWrap(first, k, 0) : TileAddWrap(first, 0, k), st, axis);
		}
		if (!has_platform || lengthens) {
			cost += tile_price * plat_len;
			has_platform = true;
		} else {
			cost += _price[Price::BuildStationRail];
		}
	}
	return cost;
}

/**
 * Build rail station
 * @param flags operation to perform
 * @param tile_org northern most position of station dragging/placement
 * @param rt railtype
 * @param axis orientation (Axis)
 * @param numtracks number of tracks
 * @param plat_len platform length
 * @param spec_class custom station class
 * @param spec_index custom station id
 * @param station_to_join station ID to join (NEW_STATION if build new one)
 * @param adjacent allow stations directly adjacent to other stations.
 * @param for_tile A tile of the industry the player built for, or invalid for the lowest index the part reaches (DESIGN.md Freight reach of a stop).
 * @return the cost of this operation or an error
 */
CommandCost CmdBuildRailStation(DoCommandFlags flags, TileIndex tile_org, RailType rt, Axis axis, uint8_t numtracks, uint8_t plat_len, StationClassID spec_class, uint16_t spec_index, StationID station_to_join, bool adjacent, TileIndex for_tile)
{
	if (!ValParamRailType(rt) || !IsValidAxis(axis)) return CMD_ERROR;

	/* Check if the given station class is valid */
	if (spec_class.base() >= StationClass::GetClassCount()) return CMD_ERROR;
	const StationClass *cls = StationClass::Get(spec_class);
	if (IsWaypointClass(*cls)) return CMD_ERROR;
	if (spec_index >= cls->GetSpecCount()) return CMD_ERROR;
	if (plat_len == 0 || numtracks == 0) return CMD_ERROR;

	int w_org, h_org;
	if (axis == Axis::X) {
		w_org = plat_len;
		h_org = numtracks;
	} else {
		h_org = plat_len;
		w_org = numtracks;
	}

	/* Check if the first tile and the last tile are valid */
	if (!IsValidTile(tile_org) || TileAddWrap(tile_org, w_org - 1, h_org - 1) == INVALID_TILE) return CMD_ERROR;

	bool reuse = (station_to_join != NEW_STATION);
	if (!reuse) station_to_join = StationID::Invalid();
	bool distant_join = (station_to_join != StationID::Invalid());

	if (distant_join && (!_settings_game.station.distant_join_stations || !Station::IsValidID(station_to_join))) return CMD_ERROR;

	if (h_org > _settings_game.station.station_spread || w_org > _settings_game.station.station_spread) return CMD_ERROR;

	/* these values are those that will be stored in train_tile and station_platforms */
	TileArea new_location(tile_org, w_org, h_org);

	/* Make sure the area below consists of clear tiles. (OR tiles belonging to a certain rail station) */
	StationID est = StationID::Invalid();
	std::vector<Train *> affected_vehicles;

	const StationSpec *statspec = StationClass::Get(spec_class)->GetSpec(spec_index);

	TileIndexDiff tile_delta = TileOffsByAxis(axis); // offset to go to the next platform tile
	TileIndexDiff track_delta = TileOffsByAxis(OtherAxis(axis)); // offset to go to the next track
	TempBufferST<uint8_t> layout_buffer(numtracks * plat_len);
	GetStationLayout(layout_buffer, numtracks, plat_len, statspec);

	{
		TileIndex tile_track = tile_org;
		uint8_t *check_layout_ptr = layout_buffer;
		for (uint i = 0; i < numtracks; i++) {
			TileIndex tile = tile_track;
			for (uint j = 0; j < plat_len; j++) {
				CommandCost ret = IsRailStationBridgeAboveOk(tile, statspec, StationType::Rail, *check_layout_ptr++);
				if (ret.Failed()) {
					return ret.GetErrorMessage() == INVALID_STRING_ID ? CommandCost(STR_ERROR_MUST_DEMOLISH_BRIDGE_FIRST) : ret;
				}
				tile += tile_delta;
			}
			tile_track += track_delta;
		}
	}

	/* Clear the land below the station. */
	CommandCost cost = CheckFlatLandRailStation(new_location, flags, axis, &est, rt, affected_vehicles, spec_class, spec_index, plat_len, numtracks);
	if (cost.Failed()) return cost;

	Station *st = nullptr;
	const IndustryID part_for = ResolvePartFor(new_location, true, for_tile);
	CommandCost ret = FindJoiningStation(est, station_to_join, adjacent, new_location, &st, part_for);
	if (ret.Failed()) return ret;
	cost.AddCost(RailPlatformsCost(st, tile_org, axis, numtracks, plat_len, rt));

	ret = BuildStationPart(&st, flags, reuse, new_location, StationNaming::Rail, part_for);
	if (ret.Failed()) return ret;

	if (st != nullptr && st->train_station.tile != INVALID_TILE) {
		ret = CanExpandRailStation(st, new_location);
		if (ret.Failed()) return ret;
	}

	/* Check if we can allocate a custom stationspec to this station */
	int specindex = AllocateSpecToStation(statspec, st, flags.Test(DoCommandFlag::Execute));
	if (specindex == -1) return CommandCost(STR_ERROR_TOO_MANY_STATION_SPECS);

	if (statspec != nullptr) {
		/* Perform NewStation checks */

		/* Check if the station size is permitted */
		if (HasBit(statspec->disallowed_platforms, std::min(numtracks - 1, 7))) return CommandCost(STR_ERROR_STATION_DISALLOWED_NUMBER_TRACKS);
		if (HasBit(statspec->disallowed_lengths, std::min(plat_len - 1, 7))) return CommandCost(STR_ERROR_STATION_DISALLOWED_LENGTH);

		/* Check if the station is buildable */
		if (statspec->callback_mask.Test(StationCallbackMask::Avail)) {
			uint16_t cb_res = GetStationCallback(CBID_STATION_AVAILABILITY, 0, 0, statspec, nullptr, INVALID_TILE, rt);
			if (cb_res != CALLBACK_FAILED && !Convert8bitBooleanCallback(statspec->grf_prop.grffile, CBID_STATION_AVAILABILITY, cb_res)) return CMD_ERROR;
		}
	}

	if (flags.Test(DoCommandFlag::Execute)) {
		st->train_station = new_location;
		st->AddFacility(StationFacility::Train, new_location.tile);

		st->rect.BeforeAddRect(tile_org, w_org, h_org, StationRect::ADD_TRY);

		if (statspec != nullptr) {
			/* Include this station spec's animation trigger bitmask
			 * in the station's cached copy. */
			st->cached_anim_triggers.Set(statspec->animation.triggers);
		}

		Track track = AxisToTrack(axis);

		uint8_t numtracks_orig = numtracks;

		Company *c = Company::Get(st->owner);
		TileIndex tile_track = tile_org;
		uint8_t *layout_ptr = layout_buffer;
		do {
			TileIndex tile = tile_track;
			int w = plat_len;
			do {
				uint8_t layout = *layout_ptr++;
				if (IsRailStationTile(tile) && HasStationReservation(tile)) {
					/* Check for trains having a reservation for this tile. */
					Train *v = GetTrainForReservation(tile, AxisToTrack(GetRailStationAxis(tile)));
					if (v != nullptr) {
						affected_vehicles.push_back(v);
						/* Not necessary to call CheckTrainReservationPreventsTrackModification as that is done by CheckFlatLandRailStation */
						FreeTrainReservation(v);
					}
				}

				/* Railtype can change when overbuilding. */
				if (IsRailStationTile(tile)) {
					if (!IsStationTileBlocked(tile)) c->infrastructure.rail[GetRailType(tile)]--;
					c->infrastructure.station--;
				}

				/* Remove animation if overbuilding */
				DeleteAnimatedTile(tile);
				uint8_t old_specindex = HasStationTileRail(tile) ? GetCustomStationSpecIndex(tile) : 0;
				MakeRailStation(tile, st->owner, st->index, axis, layout & ~1, rt);
				/* Free the spec if we overbuild something */
				if (old_specindex != specindex) DeallocateSpecFromStation(st, old_specindex);
				if (statspec == nullptr) DeleteNewGRFInspectWindow(GrfSpecFeature::Stations, tile.base());

				SetCustomStationSpecIndex(tile, specindex);
				SetStationTileRandomBits(tile, GB(Random(), 0, 4));
				SetAnimationFrame(tile, 0);

				if (statspec != nullptr) {
					uint32_t platinfo = GetPlatformInfo(GetStationGfx(tile), numtracks_orig, plat_len, numtracks_orig - numtracks, plat_len - w, false);

					/* As the station is not yet completely finished, the station does not yet exist. */
					uint16_t callback = GetStationCallback(CBID_STATION_BUILD_TILE_LAYOUT, platinfo, 0, statspec, nullptr, tile, rt);
					if (callback != CALLBACK_FAILED) {
						if (callback <= UINT8_MAX) {
							SetStationGfx(tile, (callback & ~1) + to_underlying(axis));
						} else {
							ErrorUnknownCallbackResult(statspec->grf_prop.grfid, CBID_STATION_BUILD_TILE_LAYOUT, callback);
						}
					}

					/* Trigger station animation -- after building? */
					TriggerStationAnimation(st, tile, StationAnimationTrigger::Built);
				}

				SetRailStationTileFlags(tile, statspec);

				if (!IsStationTileBlocked(tile)) c->infrastructure.rail[rt]++;
				c->infrastructure.station++;

				tile += tile_delta;
			} while (--w);
			AddTrackToSignalBuffer(tile_track, track, _current_company);
			YapfNotifyTrackLayoutChange(tile_track, track);
			tile_track += track_delta;
		} while (--numtracks);

		for (uint i = 0; i < affected_vehicles.size(); ++i) {
			/* Restore reservations of trains. */
			RestoreTrainReservation(affected_vehicles[i]);
		}

		/* Check whether we need to expand the reservation of trains already on the station. */
		TileArea update_reservation_area;
		if (axis == Axis::X) {
			update_reservation_area = TileArea(tile_org, 1, numtracks_orig);
		} else {
			update_reservation_area = TileArea(tile_org, numtracks_orig, 1);
		}

		for (TileIndex tile : update_reservation_area) {
			/* Don't even try to make eye candy parts reserved. */
			if (IsStationTileBlocked(tile)) continue;

			DiagDirection dir = AxisToDiagDir(axis);
			TileIndexDiff tile_offset = TileOffsByDiagDir(dir);
			TileIndex platform_begin = tile;
			TileIndex platform_end = tile;

			/* We can only account for tiles that are reachable from this tile, so ignore primarily blocked tiles while finding the platform begin and end. */
			for (TileIndex next_tile = platform_begin - tile_offset; IsCompatibleTrainStationTile(next_tile, platform_begin); next_tile -= tile_offset) {
				platform_begin = next_tile;
			}
			for (TileIndex next_tile = platform_end + tile_offset; IsCompatibleTrainStationTile(next_tile, platform_end); next_tile += tile_offset) {
				platform_end = next_tile;
			}

			/* If there is at least on reservation on the platform, we reserve the whole platform. */
			bool reservation = false;
			for (TileIndex t = platform_begin; !reservation && t <= platform_end; t += tile_offset) {
				reservation = HasStationReservation(t);
			}

			if (reservation) {
				SetRailStationPlatformReservation(platform_begin, dir, true);
			}
		}

		st->MarkTilesDirty(false);
		st->AfterStationTileSetChange(true, StationType::Rail, part_for);
		ZoningMarkDirtyStationCoverageArea(st);
	}

	return cost;
}

static TileArea MakeStationAreaSmaller(BaseStation *st, TileArea ta, bool (*func)(BaseStation *, TileIndex))
{
restart:

	/* too small? */
	if (ta.w != 0 && ta.h != 0) {
		/* check the left side, x = constant, y changes */
		for (uint i = 0; !func(st, ta.tile + TileDiffXY(0, i));) {
			/* the left side is unused? */
			if (++i == ta.h) {
				ta.tile += TileDiffXY(1, 0);
				ta.w--;
				goto restart;
			}
		}

		/* check the right side, x = constant, y changes */
		for (uint i = 0; !func(st, ta.tile + TileDiffXY(ta.w - 1, i));) {
			/* the right side is unused? */
			if (++i == ta.h) {
				ta.w--;
				goto restart;
			}
		}

		/* check the upper side, y = constant, x changes */
		for (uint i = 0; !func(st, ta.tile + TileDiffXY(i, 0));) {
			/* the left side is unused? */
			if (++i == ta.w) {
				ta.tile += TileDiffXY(0, 1);
				ta.h--;
				goto restart;
			}
		}

		/* check the lower side, y = constant, x changes */
		for (uint i = 0; !func(st, ta.tile + TileDiffXY(i, ta.h - 1));) {
			/* the left side is unused? */
			if (++i == ta.w) {
				ta.h--;
				goto restart;
			}
		}
	} else {
		ta.Clear();
	}

	return ta;
}

static bool TileBelongsToRailStation(BaseStation *st, TileIndex tile)
{
	return st->TileBelongsToRailStation(tile);
}

static void MakeRailStationAreaSmaller(BaseStation *st)
{
	st->train_station = MakeStationAreaSmaller(st, st->train_station, TileBelongsToRailStation);
}

static bool TileBelongsToShipStation(BaseStation *st, TileIndex tile)
{
	return IsDockTile(tile) && GetStationIndex(tile) == st->index;
}

static void MakeShipStationAreaSmaller(Station *st)
{
	st->ship_station = MakeStationAreaSmaller(st, st->ship_station, TileBelongsToShipStation);
	UpdateStationDockingTiles(st);
}

static bool TileBelongsToRoadWaypointStation(BaseStation *st, TileIndex tile)
{
	return IsRoadWaypointTile(tile) && GetStationIndex(tile) == st->index;
}

void MakeRoadWaypointStationAreaSmaller(BaseStation *st, TileArea &road_waypoint_area)
{
	road_waypoint_area = MakeStationAreaSmaller(st, road_waypoint_area, TileBelongsToRoadWaypointStation);
}

/**
 * Remove a number of tiles from any rail station within the area.
 * @param ta the area to clear station tile from.
 * @param affected_stations the stations affected.
 * @param flags the command flags.
 * @param removal_cost the cost for removing the tile, including the rail.
 * @param keep_rail whether to keep the rail of the station.
 * @tparam T the type of station to remove.
 * @return the number of cleared tiles or an error.
 */
template <class T>
CommandCost RemoveFromRailBaseStation(TileArea ta, std::vector<T *> &affected_stations, DoCommandFlags flags, Money removal_cost, bool keep_rail)
{
	/* Count of the number of tiles removed */
	int quantity = 0;
	CommandCost total_cost(ExpensesType::Construction);
	/* Accumulator for the errors seen during clearing. If no errors happen,
	 * and the quantity is 0 there is no station. Otherwise it will be one
	 * of the other error that got accumulated. */
	CommandCost error;

	/* Do the action for every tile into the area */
	for (TileIndex tile : ta) {
		/* Make sure the specified tile is a rail station */
		if (!HasStationTileRail(tile)) continue;

		/* If there is a vehicle on ground, do not allow to remove (flood) the tile */
		CommandCost ret = EnsureNoVehicleOnGround(tile);
		error.AddCost(std::move(ret));
		if (ret.Failed()) continue;

		/* Check ownership of station */
		T *st = T::GetByTile(tile);
		if (st == nullptr) continue;

		if (_current_company != OWNER_WATER) {
			ret = CheckOwnership(st->owner);
			error.AddCost(std::move(ret));
			if (ret.Failed()) continue;
		}

		Train *v = nullptr;
		Track track = GetRailStationTrack(tile);
		if (HasStationReservation(tile)) {
			v = GetTrainForReservation(tile, track);
			if (v != nullptr) {
				CommandCost ret = CheckTrainReservationPreventsTrackModification(v);
				error.AddCost(std::move(ret));
				if (ret.Failed()) continue;
				if (flags.Test(DoCommandFlag::Execute)) FreeTrainReservation(v);
			}
		}

		/* If we reached here, the tile is valid so increase the quantity of tiles we will remove */
		quantity++;

		if (keep_rail || IsStationTileBlocked(tile)) {
			/* Don't refund the 'steel' of the track when we keep the
			 *  rail, or when the tile didn't have any rail at all. */
			total_cost.AddCost(-_price[Price::ClearRail]);
		}

		if (flags.Test(DoCommandFlag::Execute)) {
			bool already_affected = include(affected_stations, st);
			if (!already_affected) ZoningMarkDirtyStationCoverageArea(st);

			/* read variables before the station tile is removed */
			uint specindex = GetCustomStationSpecIndex(tile);
			Owner owner = GetTileOwner(tile);
			RailType rt = GetRailType(tile);

			bool build_rail = keep_rail && !IsStationTileBlocked(tile);
			if (!build_rail && !IsStationTileBlocked(tile)) Company::Get(owner)->infrastructure.rail[rt]--;

			DoClearSquare(tile);
			DeleteNewGRFInspectWindow(GrfSpecFeature::Stations, tile.base());
			if (build_rail) MakeRailNormal(tile, owner, TrackToTrackBits(track), rt);
			Company::Get(owner)->infrastructure.station--;
			DirtyCompanyInfrastructureWindows(owner);

			st->tile_waiting_random_triggers.erase(tile);
			st->rect.AfterRemoveTile(st, tile);
			AddTrackToSignalBuffer(tile, track, owner);
			YapfNotifyTrackLayoutChange(tile, track);

			DeallocateSpecFromStation(st, specindex);

			if (v != nullptr) RestoreTrainReservation(v);
		}
	}

	if (quantity == 0) return error.Failed() ? error : CommandCost(STR_ERROR_THERE_IS_NO_STATION);

	for (T *st : affected_stations) {

		/* now we need to make the "spanned" area of the railway station smaller
		 * if we deleted something at the edges.
		 * we also need to adjust train_tile. */
		MakeRailStationAreaSmaller(st);
		UpdateStationSignCoord(st);
		/* Any platform tile may be the staff's workplace, not only the last one. */
		if constexpr (std::is_same_v<T, Station>) OnPeepStationTilesChanged(st);

		/* if we deleted the whole station, delete the train facility. */
		if (st->train_station.tile == INVALID_TILE) {
			st->facilities.Reset(StationFacility::Train);
			SetWindowClassesDirty(WindowClass::VehicleOrders);
			SetWindowWidgetDirty(WindowClass::StationView, st->index, WID_SV_TRAINS);
			st->UpdateVirtCoord();
			DeleteStationIfEmpty(st);
		}
	}

	total_cost.AddCost(quantity * removal_cost);
	return total_cost;
}

/**
 * Remove a single tile from a rail station.
 * This allows for custom-built station with holes and weird layouts
 * @param flags operation to perform
 * @param start tile of station piece to remove
 * @param end other edge of the rect to remove
 * @param keep_rail if set keep the rail
 * @return the cost of this operation or an error
 */
CommandCost CmdRemoveFromRailStation(DoCommandFlags flags, TileIndex start, TileIndex end, bool keep_rail)
{
	if (end == 0) end = start;
	if (start >= Map::Size() || end >= Map::Size()) return CMD_ERROR;

	TileArea ta(start, end);
	std::vector<Station *> affected_stations;

	CommandCost ret = RemoveFromRailBaseStation(ta, affected_stations, flags, _price[Price::ClearStationRail], keep_rail);
	if (ret.Failed()) return ret;

	/* Do all station specific functions here. */
	for (Station *st : affected_stations) {

		if (st->train_station.tile == INVALID_TILE) SetWindowWidgetDirty(WindowClass::StationView, st->index, WID_SV_TRAINS);
		st->MarkTilesDirty(false);
		st->RecomputeCatchment();
	}

	/* Now apply the rail cost to the number that we deleted */
	return ret;
}

/**
 * Remove a single tile from a waypoint.
 * This allows for custom-built waypoint with holes and weird layouts
 * @param flags operation to perform
 * @param start tile of waypoint piece to remove
 * @param end other edge of the rect to remove
 * @param keep_rail if set keep the rail
 * @return the cost of this operation or an error
 */
CommandCost CmdRemoveFromRailWaypoint(DoCommandFlags flags, TileIndex start, TileIndex end, bool keep_rail)
{
	if (end == 0) end = start;
	if (start >= Map::Size() || end >= Map::Size()) return CMD_ERROR;

	TileArea ta(start, end);
	std::vector<Waypoint *> affected_stations;

	return RemoveFromRailBaseStation(ta, affected_stations, flags, _price[Price::ClearWaypointRail], keep_rail);
}


/**
 * Remove a rail station/waypoint
 * @param st The station/waypoint to remove the rail part from
 * @param flags operation to perform
 * @param removal_cost the cost for removing a tile
 * @tparam T the type of station to remove
 * @return cost or failure of operation
 */
template <class T>
CommandCost RemoveRailStation(T *st, DoCommandFlags flags, Money removal_cost)
{
	/* Current company owns the station? */
	if (_current_company != OWNER_WATER) {
		CommandCost ret = CheckOwnership(st->owner);
		if (ret.Failed()) return ret;
	}

	/* determine width and height of platforms */
	TileArea ta = st->train_station;

	assert(ta.w != 0 && ta.h != 0);

	CommandCost cost(ExpensesType::Construction);
	/* clear all areas of the station */
	for (TileIndex tile : ta) {
		/* only remove tiles that are actually train station tiles */
		if (st->TileBelongsToRailStation(tile)) {
			std::vector<T*> affected_stations; // dummy
			CommandCost ret = RemoveFromRailBaseStation(TileArea(tile, 1, 1), affected_stations, flags, removal_cost, false);
			if (ret.Failed()) return ret;
			cost.AddCost(ret.GetCost());
		}
	}

	return cost;
}

/**
 * Remove a rail station
 * @param tile Tile of the station.
 * @param flags operation to perform
 * @return cost or failure of operation
 */
static CommandCost RemoveRailStation(TileIndex tile, DoCommandFlags flags)
{
	/* if there is flooding, remove platforms tile by tile */
	if (_current_company == OWNER_WATER) {
		return Command<Commands::RemoveFromRailStation>::Do(DoCommandFlag::Execute, tile, TileIndex{}, false);
	}

	Station *st = Station::GetByTile(tile);

	if (flags.Test(DoCommandFlag::Execute)) ZoningMarkDirtyStationCoverageArea(st);

	CommandCost cost = RemoveRailStation(st, flags, _price[Price::ClearStationRail]);

	if (flags.Test(DoCommandFlag::Execute)) st->RecomputeCatchment();

	return cost;
}

/**
 * Remove a rail waypoint
 * @param tile Tile of the waypoint.
 * @param flags operation to perform
 * @return cost or failure of operation
 */
static CommandCost RemoveRailWaypoint(TileIndex tile, DoCommandFlags flags)
{
	/* if there is flooding, remove waypoints tile by tile */
	if (_current_company == OWNER_WATER) {
		return Command<Commands::RemoveFromRailWaypoint>::Do(DoCommandFlag::Execute, tile, TileIndex{}, false);
	}

	return RemoveRailStation(Waypoint::GetByTile(tile), flags, _price[Price::ClearWaypointRail]);
}


/**
 * @param truck_station Determines whether a stop is #RoadStopType::Bus or #RoadStopType::Truck
 * @param st The Station to do the whole procedure for
 * @return a pointer to where to link a new RoadStop*
 */
static RoadStop **FindRoadStopSpot(bool truck_station, Station *st)
{
	RoadStop **primary_stop = (truck_station) ? &st->truck_stops : &st->bus_stops;

	if (*primary_stop == nullptr) {
		/* we have no roadstop of the type yet, so write a "primary stop" */
		return primary_stop;
	} else {
		/* there are stops already, so append to the end of the list */
		RoadStop *stop = *primary_stop;
		while (stop->next != nullptr) stop = stop->next;
		return &stop->next;
	}
}

CommandCost RemoveRoadStop(TileIndex tile, DoCommandFlags flags, int replacement_spec_index = -1);

/**
 * Find a nearby station that joins this road stop.
 * @param existing_stop an existing road stop we build over
 * @param station_to_join the station to join to
 * @param adjacent whether adjacent stations are allowed
 * @param ta the area of the newly build station
 * @param st 'return' pointer for the found station
 * @return command cost with the error or 'okay'
 */
static CommandCost FindJoiningRoadStop(StationID existing_stop, StationID station_to_join, bool adjacent, TileArea ta, Station **st, IndustryID part_for)
{
	return FindJoiningStation(existing_stop, station_to_join, adjacent, ta, st, part_for, STR_ERROR_MUST_REMOVE_ROAD_STOP_FIRST);
}

/**
 * Build a bus or truck stop.
 * @param flags Operation to perform.
 * @param tile Northernmost tile of the stop.
 * @param width Width of the road stop.
 * @param length Length of the road stop.
 * @param stop_type Type of road stop (bus/truck).
 * @param is_drive_through False for normal stops, true for drive-through.
 * @param ddir Entrance direction (#DiagDirection) for normal stops. Converted to the axis for drive-through stops.
 * @param rt The roadtype.
 * @param spec_class Road stop spec class.
 * @param spec_index Road stop spec index.
 * @param station_to_join Station ID to join (NEW_STATION if build new one).
 * @param adjacent Allow stations directly adjacent to other stations.
 * @param for_tile A tile of the industry the player built for, or invalid for the lowest index the part reaches (DESIGN.md Freight reach of a stop).
 * @return The cost of this operation or an error.
 */
CommandCost CmdBuildRoadStop(DoCommandFlags flags, TileIndex tile, uint8_t width, uint8_t length, RoadStopType stop_type, bool is_drive_through,
		DiagDirection ddir, RoadType rt, RoadStopClassID spec_class, uint16_t spec_index, StationID station_to_join, bool adjacent, TileIndex for_tile)
{
	if (!ValParamRoadType(rt) || !IsValidDiagDirection(ddir) || stop_type >= RoadStopType::End) return CMD_ERROR;
	bool reuse = (station_to_join != NEW_STATION);
	if (!reuse) station_to_join = StationID::Invalid();
	bool distant_join = (station_to_join != StationID::Invalid());

	/* Check if the given station class is valid */
	if (spec_class.base() >= RoadStopClass::GetClassCount()) return CMD_ERROR;
	const RoadStopClass *cls = RoadStopClass::Get(spec_class);
	if (IsWaypointClass(*cls)) return CMD_ERROR;
	if (spec_index >= cls->GetSpecCount()) return CMD_ERROR;

	const RoadStopSpec *roadstopspec = cls->GetSpec(spec_index);
	if (roadstopspec != nullptr) {
		if (stop_type == RoadStopType::Truck && roadstopspec->stop_type != ROADSTOPTYPE_FREIGHT && roadstopspec->stop_type != ROADSTOPTYPE_ALL) return CMD_ERROR;
		if (stop_type == RoadStopType::Bus && roadstopspec->stop_type != ROADSTOPTYPE_PASSENGER && roadstopspec->stop_type != ROADSTOPTYPE_ALL) return CMD_ERROR;
		if (!is_drive_through && roadstopspec->flags.Test(RoadStopSpecFlag::DriveThroughOnly)) return CMD_ERROR;
	}

	/* Check if the requested road stop is too big */
	if (width > _settings_game.station.station_spread || length > _settings_game.station.station_spread) return CommandCost(STR_ERROR_STATION_TOO_SPREAD_OUT);
	/* Check for incorrect width / length. */
	if (width == 0 || length == 0) return CMD_ERROR;
	/* Check if the first tile and the last tile are valid */
	if (!IsValidTile(tile) || TileAddWrap(tile, width - 1, length - 1) == INVALID_TILE) return CMD_ERROR;

	TileArea roadstop_area(tile, width, length);

	if (distant_join && (!_settings_game.station.distant_join_stations || !Station::IsValidID(station_to_join))) return CMD_ERROR;

	/* Trams only have drive through stops */
	if (!is_drive_through && RoadTypeIsTram(rt)) return CMD_ERROR;

	Axis axis = DiagDirToAxis(ddir);
	/* Every default bay stop is a yard (DESIGN.md Road stops that hold more). */
	const bool yard = !is_drive_through && roadstopspec == nullptr;
	const bool through = is_drive_through || yard;

	bool is_truck_stop = stop_type == RoadStopType::Truck;
	StationType station_type = is_truck_stop ? StationType::Truck : StationType::Bus;

	/* Total road stop cost. */
	Money unit_cost;
	if (roadstopspec != nullptr) {
		unit_cost = roadstopspec->GetBuildCost(is_truck_stop ? Price::BuildStationTruck : Price::BuildStationBus);
	} else {
		unit_cost = _price[is_truck_stop ? Price::BuildStationTruck : Price::BuildStationBus];
	}
	CommandCost cost(ExpensesType::Construction, roadstop_area.w * roadstop_area.h * unit_cost);
	StationID est = StationID::Invalid();
	CommandCost ret = CheckFlatLandRoadStop(roadstop_area, roadstopspec, flags, through ? AxisToDiagDirs(axis) : DiagDirections{ddir}, is_drive_through, station_type, axis, &est, rt, false, yard ? ddir : DiagDirection::Invalid);
	if (ret.Failed()) return ret;
	cost.AddCost(ret.GetCost());

	Station *st = nullptr;
	/* A bus stop is built for no industry. */
	const IndustryID part_for = ResolvePartFor(roadstop_area, is_truck_stop, for_tile);
	ret = FindJoiningRoadStop(est, station_to_join, adjacent, roadstop_area, &st, part_for);
	if (ret.Failed()) return ret;

	if (yard) {
		ret = CheckYardArea(roadstop_area, ddir, st != nullptr ? st->index : StationID::Invalid(), station_type);
		if (ret.Failed()) return ret;
	}

	if (is_drive_through) {
		const StringID light_error = DriveThroughStopsLightError(roadstop_area, st != nullptr ? st->index : StationID::Invalid(), station_type, axis, rt);
		if (light_error != INVALID_STRING_ID) return CommandCost(light_error);
	}

	/* Check if this number of road stops can be allocated. */
	if (!RoadStop::CanAllocateItem(static_cast<size_t>(roadstop_area.w) * roadstop_area.h)) return CommandCost(is_truck_stop ? STR_ERROR_TOO_MANY_TRUCK_STOPS : STR_ERROR_TOO_MANY_BUS_STOPS);

	ret = BuildStationPart(&st, flags, reuse, roadstop_area, is_truck_stop ? StationNaming::Truck : StationNaming::Bus, part_for);
	if (ret.Failed()) return ret;

	/* Check if we can allocate a custom stationspec to this station */
	int specindex = AllocateRoadStopSpecToStation(roadstopspec, st, flags.Test(DoCommandFlag::Execute));
	if (specindex == -1) return CommandCost(STR_ERROR_TOO_MANY_STATION_SPECS);

	if (roadstopspec != nullptr) {
		/* Perform NewGRF checks */

		/* Check if the road stop is buildable */
		if (roadstopspec->callback_mask.Test(RoadStopCallbackMask::Avail)) {
			uint16_t cb_res = GetRoadStopCallback(CBID_STATION_AVAILABILITY, 0, 0, roadstopspec, nullptr, INVALID_TILE, rt, station_type, 0);
			if (cb_res != CALLBACK_FAILED && !Convert8bitBooleanCallback(roadstopspec->grf_prop.grffile, CBID_STATION_AVAILABILITY, cb_res)) return CMD_ERROR;
		}
	}

	if (flags.Test(DoCommandFlag::Execute)) {
		/* Check every tile in the area. */
		for (TileIndex cur_tile : roadstop_area) {
			/* Get existing road types and owners before any tile clearing */
			RoadType road_rt = MayHaveRoad(cur_tile) ? GetRoadType(cur_tile, RoadTramType::Road) : INVALID_ROADTYPE;
			RoadType tram_rt = MayHaveRoad(cur_tile) ? GetRoadType(cur_tile, RoadTramType::Tram) : INVALID_ROADTYPE;
			Owner road_owner = road_rt != INVALID_ROADTYPE ? GetRoadOwner(cur_tile, RoadTramType::Road) : _current_company;
			Owner tram_owner = tram_rt != INVALID_ROADTYPE ? GetRoadOwner(cur_tile, RoadTramType::Tram) : _current_company;

			DisallowedRoadDirections drd = DRD_NONE;
			if (road_rt != INVALID_ROADTYPE) {
				if (IsNormalRoadTile(cur_tile)){
					drd = GetDisallowedRoadDirections(cur_tile);
				} else if (IsDriveThroughStopTile(cur_tile)) {
					drd = GetDriveThroughStopDisallowedRoadDirections(cur_tile);
				}
			}

			if (IsTileType(cur_tile, TileType::Station) && IsAnyRoadStop(cur_tile)) {
				RemoveRoadStop(cur_tile, flags, specindex);
			}

			if (roadstopspec != nullptr) {
				/* Include this road stop spec's animation trigger bitmask
				 * in the station's cached copy. */
				st->cached_roadstop_anim_triggers.Set(roadstopspec->animation.triggers);
			}

			RoadStop *road_stop = RoadStop::Create(cur_tile);
			/* Insert into linked list of RoadStops. */
			RoadStop **currstop = FindRoadStopSpot(is_truck_stop, st);
			*currstop = road_stop;

			if (is_truck_stop) {
				st->truck_station.Add(cur_tile);
			} else {
				st->bus_station.Add(cur_tile);
			}

			/* Initialize an empty station. */
			st->AddFacility(is_truck_stop ? StationFacility::TruckStop : StationFacility::BusStop, cur_tile);

			st->rect.BeforeAddTile(cur_tile, StationRect::ADD_TRY);

			if (through) {
				/* Update company infrastructure counts. If the current tile is a normal road tile, remove the old
				 * bits first. */
				if (IsNormalRoadTile(cur_tile)) {
					UpdateCompanyRoadInfrastructure(road_rt, road_owner, -static_cast<int>(CountBits(GetRoadBits(cur_tile, RoadTramType::Road))));
					UpdateCompanyRoadInfrastructure(tram_rt, tram_owner, -static_cast<int>(CountBits(GetRoadBits(cur_tile, RoadTramType::Tram))));
				}

				if (road_rt == INVALID_ROADTYPE && RoadTypeIsRoad(rt)) road_rt = rt;
				if (tram_rt == INVALID_ROADTYPE && RoadTypeIsTram(rt)) tram_rt = rt;

				MakeDriveThroughRoadStop(cur_tile, st->owner, road_owner, tram_owner, st->index, station_type, road_rt, tram_rt, axis);
				SetDriveThroughStopDisallowedRoadDirections(cur_tile, drd);
				/* The yard bits come first, since joining the entries of the tiles beside reads them. */
				if (yard) MakeRoadYard(cur_tile, ddir);
				road_stop->MakeDriveThrough();
			} else {
				if (road_rt == INVALID_ROADTYPE && RoadTypeIsRoad(rt)) road_rt = rt;
				if (tram_rt == INVALID_ROADTYPE && RoadTypeIsTram(rt)) tram_rt = rt;
				MakeRoadStop(cur_tile, st->owner, st->index, stop_type, road_rt, tram_rt, ddir);
			}
			UpdateCompanyRoadInfrastructure(road_rt, road_owner, ROAD_STOP_TRACKBIT_FACTOR);
			UpdateCompanyRoadInfrastructure(tram_rt, tram_owner, ROAD_STOP_TRACKBIT_FACTOR);
			Company::Get(st->owner)->infrastructure.station++;

			SetCustomRoadStopSpecIndex(cur_tile, specindex);
			if (roadstopspec != nullptr) {
				st->SetRoadStopRandomBits(cur_tile, GB(Random(), 0, 8));
				TriggerRoadStopAnimation(st, cur_tile, StationAnimationTrigger::Built);
			}

			MarkTileDirtyByTile(cur_tile);
			if (through) MarkLayByNeighboursDirty(cur_tile);
			UpdateRoadCachedOneWayStatesAroundTile(cur_tile);
			HalfPieceNeighboursChanged(cur_tile);
		}
		ZoningMarkDirtyStationCoverageArea(st);
		NotifyRoadLayoutChanged(true);

		if (st != nullptr) {
			st->AfterStationTileSetChange(true, station_type, part_for);
		}
	}
	return cost;
}

CommandCost RemoveRoadWaypointStop(TileIndex tile, DoCommandFlags flags, int replacement_spec_index)
{
	Waypoint *wp = Waypoint::GetByTile(tile);

	if (_current_company != OWNER_WATER) {
		CommandCost ret = CheckOwnership(wp->owner);
		if (ret.Failed()) return ret;
	}

	/* don't do the check for drive-through road stops when company bankrupts */
	if (!flags.Test(DoCommandFlag::Bankrupt)) {
		CommandCost ret = EnsureNoVehicleOnGround(tile);
		if (ret.Failed()) return ret;
	}

	const RoadStopSpec *spec = GetRoadStopSpec(tile);

	if (flags.Test(DoCommandFlag::Execute)) {
		/* Update company infrastructure counts. */
		for (RoadTramType rtt : ROADTRAMTYPES_ALL) {
			RoadType rt = GetRoadType(tile, rtt);
			UpdateCompanyRoadInfrastructure(rt, GetRoadOwner(tile, rtt), -static_cast<int>(ROAD_STOP_TRACKBIT_FACTOR));
		}

		Company::Get(wp->owner)->infrastructure.station--;
		DirtyCompanyInfrastructureWindows(wp->owner);

		DeleteAnimatedTile(tile);

		uint specindex = GetCustomRoadStopSpecIndex(tile);

		DeleteNewGRFInspectWindow(GrfSpecFeature::RoadStops, tile.base());

		DoClearSquare(tile);

		wp->rect.AfterRemoveTile(wp, tile);

		wp->tile_waiting_random_triggers.erase(tile);
		wp->RemoveRoadStopTileData(tile);
		if ((int)specindex != replacement_spec_index) DeallocateRoadStopSpecFromStation(wp, specindex);

		if (replacement_spec_index < 0) {
			MakeRoadWaypointStationAreaSmaller(wp, wp->road_waypoint_area);

			UpdateStationSignCoord(wp);

			/* if we deleted the whole waypoint, delete the road facility. */
			if (wp->road_waypoint_area.tile == INVALID_TILE) {
				wp->facilities.Reset(StationFacility::BusStop);
				wp->facilities.Reset(StationFacility::TruckStop);
				SetWindowWidgetDirty(WindowClass::StationView, wp->index, WID_SV_ROADVEHS);
				wp->UpdateVirtCoord();
				DeleteStationIfEmpty(wp);
			}
		}

		NotifyRoadLayoutChanged(false);
	}

	return CommandCost(ExpensesType::Construction, spec != nullptr ? spec->GetClearCost(Price::ClearStationTruck) : _price[Price::ClearStationTruck]);
}

/**
 * Remove a bus station/truck stop
 * @param tile TileIndex been queried
 * @param flags operation to perform
 * @param replacement_spec_index replacement spec index to avoid deallocating, if < 0, tile is not being replaced
 * @return cost or failure of operation
 */
CommandCost RemoveRoadStop(TileIndex tile, DoCommandFlags flags, int replacement_spec_index)
{
	if (IsRoadWaypoint(tile)) {
		return RemoveRoadWaypointStop(tile, flags, replacement_spec_index);
	}

	Station *st = Station::GetByTile(tile);

	if (_current_company != OWNER_WATER) {
		CommandCost ret = CheckOwnership(st->owner);
		if (ret.Failed()) return ret;
	}

	bool is_truck = IsTruckStop(tile);

	RoadStop **primary_stop;
	RoadStop *cur_stop;
	if (is_truck) { // truck stop
		primary_stop = &st->truck_stops;
		cur_stop = RoadStop::GetByTile(tile, RoadStopType::Truck);
	} else {
		primary_stop = &st->bus_stops;
		cur_stop = RoadStop::GetByTile(tile, RoadStopType::Bus);
	}

	assert(cur_stop != nullptr);

	/* don't do the check for drive-through road stops when company bankrupts */
	if (IsDriveThroughStopTile(tile) && flags.Test(DoCommandFlag::Bankrupt)) {
		/* remove the 'going through road stop' status from all vehicles on that tile */
		if (flags.Test(DoCommandFlag::Execute)) {
			for (RoadVehicle *rv : VehiclesOnTile<VehicleType::Road>(tile)) {
				/* Okay... we are a road vehicle on a drive through road stop.
				 * But that road stop has just been removed, so we need to make
				 * sure we are in a valid state... however, vehicles can also
				 * turn on road stop tiles, so only clear the 'road stop' state
				 * bits and only when the state was 'in road stop', otherwise
				 * we'll end up clearing the turn around bits. */
				if (HasBit(rv->state, RVS_IN_DT_ROAD_STOP)) rv->state &= RVSB_ROAD_STOP_TRACKDIR_MASK;
			}
		}
	} else {
		CommandCost ret = EnsureNoVehicleOnGround(tile);
		if (ret.Failed()) return ret;
	}

	const RoadStopSpec *spec = GetRoadStopSpec(tile);

	if (flags.Test(DoCommandFlag::Execute)) {
		ZoningMarkDirtyStationCoverageArea(st);
		if (*primary_stop == cur_stop) {
			/* removed the first stop in the list */
			*primary_stop = cur_stop->next;
			/* removed the only stop? */
			if (*primary_stop == nullptr) {
				st->facilities.Reset(is_truck ? StationFacility::TruckStop : StationFacility::BusStop);
				SetWindowClassesDirty(WindowClass::VehicleOrders);
			}
		} else {
			/* tell the predecessor in the list to skip this stop */
			RoadStop *pred = *primary_stop;
			while (pred->next != cur_stop) pred = pred->next;
			pred->next = cur_stop->next;
		}

		/* Update company infrastructure counts. */
		for (RoadTramType rtt : ROADTRAMTYPES_ALL) {
			RoadType rt = GetRoadType(tile, rtt);
			UpdateCompanyRoadInfrastructure(rt, GetRoadOwner(tile, rtt), -static_cast<int>(ROAD_STOP_TRACKBIT_FACTOR));
		}

		Company::Get(st->owner)->infrastructure.station--;
		DirtyCompanyInfrastructureWindows(st->owner);

		DeleteAnimatedTile(tile);

		uint specindex = GetCustomRoadStopSpecIndex(tile);

		DeleteNewGRFInspectWindow(GrfSpecFeature::RoadStops, tile.base());

		if (IsDriveThroughStopTile(tile)) {
			/* Clears the tile for us */
			cur_stop->ClearDriveThrough();
			MarkLayByNeighboursDirty(tile);
		} else {
			DoClearSquare(tile);
		}

		delete cur_stop;

		/* Make sure no vehicle is going to the old roadstop */
		for (RoadVehicle *v : RoadVehicle::IterateFrontOnly()) {
			if (v->current_order.IsType(OT_GOTO_STATION) && v->dest_tile == tile) {
				v->SetDestTile(v->GetOrderStationLocation(st->index));
			}
		}

		st->rect.AfterRemoveTile(st, tile);

		if (replacement_spec_index < 0) st->AfterStationTileSetChange(false, is_truck ? StationType::Truck: StationType::Bus, IndustryID::Invalid());

		st->tile_waiting_random_triggers.erase(tile);
		st->RemoveRoadStopTileData(tile);
		if ((int)specindex != replacement_spec_index) DeallocateRoadStopSpecFromStation(st, specindex);

		/* Update the tile area of the truck/bus stop */
		if (is_truck) {
			st->truck_station.Clear();
			for (const RoadStop *rs = st->truck_stops; rs != nullptr; rs = rs->next) st->truck_station.Add(rs->xy);
		} else {
			st->bus_station.Clear();
			for (const RoadStop *rs = st->bus_stops; rs != nullptr; rs = rs->next) st->bus_station.Add(rs->xy);
		}

		NotifyRoadLayoutChanged(false);
	}

	Price category = is_truck ? Price::ClearStationTruck : Price::ClearStationBus;
	return CommandCost(ExpensesType::Construction, spec != nullptr ? spec->GetClearCost(category) : _price[category]);
}

/**
 * Remove a tile area of road stop or road waypoints
 * @param flags operation to perform
 * @param roadstop_area tile area of road stop or road waypoint tiles to remove
 * @param road_waypoint Whether to remove road waypoints or road stops
 * @param remove_road Remove roads of drive-through stops?
 * @return the cost of this operation or an error
 */
static CommandCost RemoveGenericRoadStop(DoCommandFlags flags, const TileArea &roadstop_area, bool road_waypoint, bool remove_road)
{
	CommandCost cost(ExpensesType::Construction);
	CommandCost last_error(STR_ERROR_THERE_IS_NO_STATION);
	bool had_success = false;

	if (!road_waypoint && !flags.Test(DoCommandFlag::Bankrupt) && _current_company != OWNER_WATER) {
		std::vector<TileIndex> stops;
		std::vector<std::pair<RoadType, RoadType>> kept;
		for (TileIndex cur_tile : roadstop_area) {
			if (!IsTileType(cur_tile, TileType::Station) || !IsStationRoadStop(cur_tile) || !IsDriveThroughStopTile(cur_tile)) continue;
			/* The trial removes only the tiles the loop below can remove. */
			if (Station::GetByTile(cur_tile)->owner != _current_company || EnsureNoVehicleOnGround(cur_tile).Failed()) continue;
			EnumIndexArray<RoadType, RoadTramType, RoadTramType::End> keep{INVALID_ROADTYPE, INVALID_ROADTYPE};
			for (RoadTramType rtt : ROADTRAMTYPES_ALL) {
				const RoadType type = GetRoadType(cur_tile, rtt);
				const bool own = type != INVALID_ROADTYPE && GetRoadOwner(cur_tile, rtt) == _current_company;
				if (!((remove_road || IsRoadYardTile(cur_tile)) && own)) keep[rtt] = type;
			}
			stops.push_back(cur_tile);
			kept.emplace_back(keep[RoadTramType::Road], keep[RoadTramType::Tram]);
		}
		const StringID light_error = DriveThroughStopsRemoveLightError(stops, kept);
		if (light_error != INVALID_STRING_ID) return CommandCost(light_error);
	}

	for (TileIndex cur_tile : roadstop_area) {
		/* Make sure the specified tile is a road stop of the correct type */
		if (!IsTileType(cur_tile, TileType::Station) || !IsAnyRoadStop(cur_tile) || IsRoadWaypoint(cur_tile) != road_waypoint) continue;

		/* Save information on to-be-restored roads before the stop is removed. */
		RoadBits road_bits{};
		EnumIndexArray<RoadType, RoadTramType, RoadTramType::End> road_type{INVALID_ROADTYPE, INVALID_ROADTYPE};
		EnumIndexArray<Owner, RoadTramType, RoadTramType::End> road_owner{OWNER_NONE, OWNER_NONE};
		DisallowedRoadDirections drd{};
		if (IsDriveThroughStopTile(cur_tile)) {
			/* A yard's road goes with it, else it would lead into the head of the yard tiles left. */
			const bool drop_own_road = remove_road || (IsRoadYardTile(cur_tile) && !flags.Test(DoCommandFlag::Bankrupt));
			for (RoadTramType rtt : ROADTRAMTYPES_ALL) {
				road_type[rtt] = GetRoadType(cur_tile, rtt);
				if (road_type[rtt] == INVALID_ROADTYPE) continue;
				road_owner[rtt] = GetRoadOwner(cur_tile, rtt);
				/* If we don't want to preserve our roads then restore only roads of others. */
				if (drop_own_road && road_owner[rtt] == _current_company) road_type[rtt] = INVALID_ROADTYPE;
			}
			road_bits = AxisToRoadBits(GetDriveThroughStopAxis(cur_tile));
			drd = GetDriveThroughStopDisallowedRoadDirections(cur_tile);
		}

		CommandCost ret = RemoveRoadStop(cur_tile, flags);
		if (ret.Failed()) {
			last_error = std::move(ret);
			continue;
		}
		cost.AddCost(ret.GetCost());
		had_success = true;

		/* Restore roads. */
		if (flags.Test(DoCommandFlag::Execute) && (road_type[RoadTramType::Road] != INVALID_ROADTYPE || road_type[RoadTramType::Tram] != INVALID_ROADTYPE)) {
			MakeRoadNormal(cur_tile, road_bits, road_type[RoadTramType::Road], road_type[RoadTramType::Tram], ClosestTownFromTile(cur_tile, UINT_MAX)->index,
					road_owner[RoadTramType::Road], road_owner[RoadTramType::Tram]);
			if (drd != DRD_NONE) SetDisallowedRoadDirections(cur_tile, drd);

			/* Update company infrastructure counts. */
			int count = CountBits(road_bits);
			UpdateCompanyRoadInfrastructure(road_type[RoadTramType::Road], road_owner[RoadTramType::Road], count);
			UpdateCompanyRoadInfrastructure(road_type[RoadTramType::Tram], road_owner[RoadTramType::Tram], count);
		}
		if (flags.Test(DoCommandFlag::Execute)) {
			UpdateRoadCachedOneWayStatesAroundTile(cur_tile);
			HalfPieceNeighboursChanged(cur_tile);
		}
	}

	return had_success ? cost : last_error;
}

/**
 * Remove bus or truck stops.
 * @param flags Operation to perform.
 * @param tile Northernmost tile of the removal area.
 * @param width Width of the removal area.
 * @param height Height of the removal area.
 * @param stop_type Type of stop (bus/truck).
 * @param remove_road Remove roads of drive-through stops?
 * @return The cost of this operation or an error.
 */
CommandCost CmdRemoveRoadStop(DoCommandFlags flags, TileIndex tile, uint8_t width, uint8_t height, RoadStopType stop_type, bool remove_road)
{
	if (stop_type >= RoadStopType::End) return CMD_ERROR;
	/* Check for incorrect width / height. */
	if (width == 0 || height == 0) return CMD_ERROR;
	/* Check if the first tile and the last tile are valid */
	if (!IsValidTile(tile) || TileAddWrap(tile, width - 1, height - 1) == INVALID_TILE) return CMD_ERROR;
	/* Bankrupting company is not supposed to remove roads, there may be road vehicles. */
	if (remove_road && flags.Test(DoCommandFlag::Bankrupt)) return CMD_ERROR;

	TileArea roadstop_area(tile, width, height);

	return RemoveGenericRoadStop(flags, roadstop_area, false, remove_road);
}

/**
 * Remove road waypoints.
 * @param flags operation to perform
 * @param start tile of road waypoint piece to remove
 * @param end other edge of the rect to remove
 * @return the cost of this operation or an error
 */
CommandCost CmdRemoveFromRoadWaypoint(DoCommandFlags flags, TileIndex start, TileIndex end)
{
	if (end == 0) end = start;
	if (start >= Map::Size() || end >= Map::Size()) return CMD_ERROR;

	TileArea roadstop_area(start, end);

	return RemoveGenericRoadStop(flags, roadstop_area, true, false);
}

/**
 * Get a possible noise reduction factor based on distance from town center.
 * The further you get, the less noise you generate.
 * So all those folks at city council can now happily slee...  work in their offices
 * @param as airport information
 * @param distance minimum distance between town and airport
 * @return the noise that will be generated, according to distance
 */
uint8_t GetAirportNoiseLevelForDistance(const AirportSpec *as, uint distance)
{
	/* 0 cannot be accounted, and 1 is the lowest that can be reduced from town.
	 * So no need to go any further*/
	if (as->noise_level < 2) return as->noise_level;

	auto tolerance = _settings_game.difficulty.town_council_tolerance;
	if (tolerance == TOWN_COUNCIL_PERMISSIVE) tolerance = TOWN_COUNCIL_LENIENT;

	/* The steps for measuring noise reduction are based on the "magical" (and arbitrary) 8 base distance
	 * adding the town_council_tolerance 4 times, as a way to graduate, depending of the tolerance.
	 * Basically, it says that the less tolerant a town is, the bigger the distance before
	 * an actual decrease can be granted */
	uint8_t town_tolerance_distance = 8 + (tolerance * 4);

	/* now, we want to have the distance segmented using the distance judged bareable by town
	 * This will give us the coefficient of reduction the distance provides. */
	uint noise_reduction = distance / town_tolerance_distance;

	/* If the noise reduction equals the airport noise itself, don't give it for free.
	 * Otherwise, simply reduce the airport's level. */
	return noise_reduction >= as->noise_level ? 1 : as->noise_level - noise_reduction;
}

/**
 * Finds the town nearest to given airport. Based on minimal manhattan distance to any airport's tile.
 * If two towns have the same distance, town with lower index is returned.
 * @param as airport's description
 * @param rotation airport's rotation
 * @param tile origin tile (top corner of the airport)
 * @param it An iterator over all airport tiles (consumed)
 * @param[out] mindist Minimum distance to town
 * @return nearest town to airport
 */
Town *AirportGetNearestTown(const AirportSpec *as, Direction rotation, TileIndex tile, TileIterator &&it, uint &mindist)
{
	assert(Town::GetNumItems() > 0);

	Town *nearest = nullptr;

	auto width = as->size_x;
	auto height = as->size_y;
	if (rotation == Direction::E || rotation == Direction::W) std::swap(width, height);

	uint perimeter_min_x = TileX(tile);
	uint perimeter_min_y = TileY(tile);
	uint perimeter_max_x = perimeter_min_x + width - 1;
	uint perimeter_max_y = perimeter_min_y + height - 1;

	mindist = UINT_MAX - 1; // prevent overflow

	for (TileIndex cur_tile = *it; cur_tile != INVALID_TILE; cur_tile = ++it) {
		assert(IsInsideBS(TileX(cur_tile), perimeter_min_x, width));
		assert(IsInsideBS(TileY(cur_tile), perimeter_min_y, height));
		if (TileX(cur_tile) == perimeter_min_x || TileX(cur_tile) == perimeter_max_x || TileY(cur_tile) == perimeter_min_y || TileY(cur_tile) == perimeter_max_y) {
			Town *t = CalcClosestTownFromTile(cur_tile, mindist + 1);
			if (t == nullptr) continue;

			uint dist = DistanceManhattan(t->xy, cur_tile);
			if (dist == mindist && t->index < nearest->index) nearest = t;
			if (dist < mindist) {
				nearest = t;
				mindist = dist;
			}
		}
	}

	return nearest;
}

/**
 * Finds the town nearest to given existing airport. Based on minimal manhattan distance to any airport's tile.
 * If two towns have the same distance, town with lower index is returned.
 * @param st Existing station with airport.
 * @param[out] mindist Minimum distance to town
 * @return nearest town to airport
 */
static Town *AirportGetNearestTown(const Station *st, uint &mindist)
{
	if (st->airport.IsModular()) return ModularAirportGetNearestTown(st, mindist);
	return AirportGetNearestTown(st->airport.GetSpec(), st->airport.rotation, st->airport.tile, AirportTileIterator(st), mindist);
}


/** Recalculate the noise generated by the airports of each town */
void UpdateAirportsNoise()
{
	if (_town_noise_no_update) return;

	for (Town *t : Town::Iterate()) t->noise_reached = 0;

	for (const Station *st : Station::Iterate()) {
		if (st->airport.tile != INVALID_TILE && st->airport.type != AT_OILRIG) {
			uint dist;
			Town *nearest = AirportGetNearestTown(st, dist);
			nearest->noise_reached += GetAirportNoiseLevelForDistance(st->airport.GetSpec(), dist);
		}
	}
}

/**
 * The town that hears the airport of @p st, else nullptr for an oil rig or an airport too far from its nearest town.
 * Heard while the noise rules' distance reduction stays under the airport's noise level, since past it they floor the noise at 1.
 */
Town *AirportHeardBy(const Station *st)
{
	if (st->airport.tile == INVALID_TILE || st->airport.type == AT_OILRIG) return nullptr;
	uint dist;
	Town *nearest = AirportGetNearestTown(st, dist);
	if (nearest == nullptr) return nullptr;
	auto tolerance = _settings_game.difficulty.town_council_tolerance;
	if (tolerance == TOWN_COUNCIL_PERMISSIVE) tolerance = TOWN_COUNCIL_LENIENT;
	const uint tolerance_distance = 8 + tolerance * 4;
	if (dist / tolerance_distance >= st->airport.GetSpec()->noise_level) return nullptr;
	return nearest;
}


/**
 * Checks if an airport can be removed (no aircraft on it or landing)
 * @param st Station whose airport is to be removed
 * @param flags Operation to perform
 * @return Cost or failure of operation
 */
static CommandCost CanRemoveAirport(Station *st, DoCommandFlags flags)
{
	for (const Aircraft *a : Aircraft::Iterate()) {
		if (!a->IsNormalAircraft()) continue;
		if (a->targetairport == st->index && a->state != FLYING)
			return CommandCost(STR_ERROR_AIRCRAFT_IN_THE_WAY);
	}

	CommandCost cost(ExpensesType::Construction);

	for (TileIndex tile_cur : st->airport) {
		if (!st->TileBelongsToAirport(tile_cur)) continue;

		CommandCost ret = EnsureNoVehicleOnGround(tile_cur);
		if (ret.Failed()) return ret;

		cost.AddCost(_price[Price::ClearStationAirport]);
	}

	return cost;
}


/**
 * Place an Airport.
 * @param flags operation to perform
 * @param tile tile where airport will be built
 * @param airport_type airport type, @see airport.h
 * @param layout airport layout
 * @param station_to_join station ID to join (NEW_STATION if build new one)
 * @param allow_adjacent allow airports directly adjacent to other airports.
 * @param for_tile A tile of the industry the player built for, or invalid for the lowest index the part reaches (DESIGN.md Freight reach of a stop).
 * @return the cost of this operation or an error
 */
CommandCost CmdBuildAirport(DoCommandFlags flags, TileIndex tile, uint8_t airport_type, uint8_t layout, StationID station_to_join, bool allow_adjacent, TileIndex for_tile)
{
	bool reuse = (station_to_join != NEW_STATION);
	if (!reuse) station_to_join = StationID::Invalid();
	bool distant_join = (station_to_join != StationID::Invalid());

	if (distant_join && (!_settings_game.station.distant_join_stations || !Station::IsValidID(station_to_join))) return CMD_ERROR;

	if (airport_type >= NUM_AIRPORTS) return CMD_ERROR;

	/* Check if a valid, buildable airport was chosen for construction */
	const AirportSpec *as = AirportSpec::Get(airport_type);
	if (!as->IsAvailable() || layout >= as->layouts.size()) return CMD_ERROR;
	if (!as->IsWithinMapBounds(layout, tile)) return CMD_ERROR;

	Direction rotation = as->layouts[layout].rotation;
	int w = as->size_x;
	int h = as->size_y;
	if (rotation == Direction::E || rotation == Direction::W) std::swap(w, h);
	TileArea airport_area = TileArea(tile, w, h);

	if (w > _settings_game.station.station_spread || h > _settings_game.station.station_spread) {
		return CommandCost(STR_ERROR_STATION_TOO_SPREAD_OUT);
	}

	StationID est = StationID::Invalid();
	AirportTileTableIterator iter(as->layouts[layout].tiles, tile);
	CommandCost cost = CheckFlatLandAirport(iter, flags, &est);
	if (cost.Failed()) return cost;
	/* The upgrade below clears the old airport's whole area, which for a modular one holds other things. */
	if (est != StationID::Invalid() && Station::Get(est)->airport.IsModular()) return CommandCost(STR_ERROR_MUST_DEMOLISH_AIRPORT_FIRST);

	Station *st = nullptr;
	const IndustryID part_for = ResolvePartFor(airport_area, true, for_tile);
	CommandCost ret = FindJoiningStation(est, station_to_join, allow_adjacent, airport_area, &st, part_for, STR_ERROR_MUST_DEMOLISH_AIRPORT_FIRST);
	if (ret.Failed()) return ret;

	/* Distant join */
	if (st == nullptr && distant_join) st = Station::GetIfValid(station_to_join);

	const AirportFTAClass::Flags airport_flags = GetAirport(airport_type)->flags;
	StationNaming airport_naming = StationNaming::Heliport;
	if (airport_flags.Test(AirportFTAClass::Flag::Airplanes)) {
		airport_naming = airport_flags.Test(AirportFTAClass::Flag::ShortStrip) ? StationNaming::Airfield : StationNaming::Airport;
	}
	ret = BuildStationPart(&st, flags, reuse, airport_area, airport_naming, part_for);
	if (ret.Failed()) return ret;

	/* action to be performed */
	enum {
		AIRPORT_NEW,      // airport is a new station
		AIRPORT_ADD,      // add an airport to an existing station
		AIRPORT_UPGRADE,  // upgrade the airport in a station
	} action =
		(est != StationID::Invalid()) ? AIRPORT_UPGRADE :
		(st != nullptr) ? AIRPORT_ADD : AIRPORT_NEW;

	if (action == AIRPORT_ADD && st->airport.tile != INVALID_TILE) {
		return CommandCost(STR_ERROR_TOO_CLOSE_TO_ANOTHER_AIRPORT);
	}

	if (action == AIRPORT_UPGRADE && airport_type == st->airport.type && layout == st->airport.layout && st->airport.tile == tile) {
		return CommandCost(STR_ERROR_ALREADY_BUILT);
	}

	/* The noise level is the noise from the airport and reduce it to account for the distance to the town center. */
	AirportTileTableIterator nearest_town_iter = iter;
	uint dist;
	Town *nearest = AirportGetNearestTown(as, rotation, tile, std::move(nearest_town_iter), dist);
	uint newnoise_level = nearest->noise_reached + GetAirportNoiseLevelForDistance(as, dist);

	if (action == AIRPORT_UPGRADE) {
		uint old_dist;
		Town *old_nearest = AirportGetNearestTown(st, old_dist);
		if (old_nearest == nearest) {
			newnoise_level -= GetAirportNoiseLevelForDistance(st->airport.GetSpec(), old_dist);
		}
	}

	/* Check if local auth would allow a new airport */
	StringID authority_refuse_message = STR_NULL;
	Town *authority_refuse_town = nullptr;

	if (_settings_game.economy.station_noise_level) {
		/* do not allow to build a new airport if this raise the town noise over the maximum allowed by town */
		if (newnoise_level > nearest->MaxTownNoise()) {
			authority_refuse_message = STR_ERROR_LOCAL_AUTHORITY_REFUSES_NOISE;
			authority_refuse_town = nearest;
		}
	} else if (_settings_game.difficulty.town_council_tolerance != TOWN_COUNCIL_PERMISSIVE && action != AIRPORT_UPGRADE) {
		Town *t = ClosestTownFromTile(tile, UINT_MAX);
		uint num = 0;
		for (const Station *st : Station::Iterate()) {
			if (st->town == t && st->facilities.Test(StationFacility::Airport) && st->airport.type != AT_OILRIG) num++;
		}
		if (num >= 2) {
			authority_refuse_message = STR_ERROR_LOCAL_AUTHORITY_REFUSES_AIRPORT;
			authority_refuse_town = t;
		}
	}

	if (authority_refuse_message != STR_NULL) {
		return CommandCostWithParam(authority_refuse_message, authority_refuse_town->index);
	}

	if (action == AIRPORT_UPGRADE) {
		/* check that the old airport can be removed */
		CommandCost r = CanRemoveAirport(st, flags);
		if (r.Failed()) return r;
		cost.AddCost(r.GetCost());
	}

	for (AirportTileTableIterator iter(as->layouts[layout].tiles, tile); iter != INVALID_TILE; ++iter) {
		cost.AddCost(_price[Price::BuildStationAirport]);
	}

	if (flags.Test(DoCommandFlag::Execute)) {
		if (action == AIRPORT_UPGRADE) {
			/* delete old airport if upgrading */

			ZoningMarkDirtyStationCoverageArea(st);

			for (uint i = 0; i < st->airport.GetNumHangars(); ++i) {
				TileIndex tile_cur = st->airport.GetHangarTile(i);
				OrderBackup::Reset(tile_cur, false);
				CloseWindowById(WindowClass::VehicleDepot, tile_cur.base());
			}

			uint old_dist;
			Town *old_nearest = AirportGetNearestTown(st, old_dist);

			if (old_nearest != nearest) {
				old_nearest->noise_reached -= GetAirportNoiseLevelForDistance(st->airport.GetSpec(), old_dist);
				if (_settings_game.economy.station_noise_level) {
					SetWindowDirty(WindowClass::TownView, st->town->index);
				}
			}

			for (TileIndex tile_cur : st->airport) {
				DeleteAnimatedTile(tile_cur);
				DoClearSquare(tile_cur);
				DeleteNewGRFInspectWindow(GrfSpecFeature::AirportTiles, tile_cur.base());
			}

			st->rect.AfterRemoveRect(st, st->airport);
			st->airport.Clear();
		}

		/* Always add the noise, so there will be no need to recalculate when option toggles */
		nearest->noise_reached = newnoise_level;

		st->AddFacility(StationFacility::Airport, tile);
		st->airport.type = airport_type;
		st->airport.layout = layout;
		st->airport.blocks = {};
		st->airport.rotation = rotation;

		st->rect.BeforeAddRect(tile, w, h, StationRect::ADD_TRY);

		for (AirportTileTableIterator iter(as->layouts[layout].tiles, tile); iter != INVALID_TILE; ++iter) {
			MakeAirport(iter, st->owner, st->index, iter.GetStationGfx(), WaterClass::Invalid);
			SetStationTileRandomBits(iter, GB(Random(), 0, 4));
			st->airport.Add(iter);

			if (AirportTileSpec::Get(GetTranslatedAirportTileID(iter.GetStationGfx()))->animation.status != AnimationStatus::NoAnimation) AddAnimatedTile(iter);
		}

		/* Only call the animation trigger after all tiles have been built */
		for (AirportTileTableIterator iter(as->layouts[layout].tiles, tile); iter != INVALID_TILE; ++iter) {
			TriggerAirportTileAnimation(st, iter, AirportAnimationTrigger::Built);
		}

		if (action != AIRPORT_NEW) UpdateAirplanesOnNewStation(st);

		if (action == AIRPORT_UPGRADE) {
			UpdateStationSignCoord(st);
		} else {
			Company::Get(st->owner)->infrastructure.airport++;
		}

		st->AfterStationTileSetChange(true, StationType::Airport, part_for);
		ZoningMarkDirtyStationCoverageArea(st);
		InvalidateWindowData(WindowClass::StationView, st->index, -1);

		if (_settings_game.economy.station_noise_level) {
			SetWindowDirty(WindowClass::TownView, nearest->index);
		}
	}

	return cost;
}

/**
 * Remove an airport
 * @param tile TileIndex been queried
 * @param flags operation to perform
 * @return cost or failure of operation
 */
static CommandCost RemoveAirport(TileIndex tile, DoCommandFlags flags)
{
	Station *st = Station::GetByTile(tile);

	if (_current_company != OWNER_WATER) {
		CommandCost ret = CheckOwnership(st->owner);
		if (ret.Failed()) return ret;
	}

	CommandCost cost = CanRemoveAirport(st, flags);
	if (cost.Failed()) return cost;

	if (flags.Test(DoCommandFlag::Execute)) {
		for (uint i = 0; i < st->airport.GetNumHangars(); ++i) {
			TileIndex tile_cur = st->airport.GetHangarTile(i);
			OrderBackup::Reset(tile_cur, false);
			CloseWindowById(WindowClass::VehicleDepot, tile_cur.base());
		}

		ZoningMarkDirtyStationCoverageArea(st);
		/* The noise level is the noise from the airport and reduce it to account for the distance to the town center.
		 * And as for construction, always remove it, even if the setting is not set, in order to avoid the
		 * need of recalculation */
		uint dist;
		Town *nearest = AirportGetNearestTown(st, dist);
		nearest->noise_reached -= GetAirportNoiseLevelForDistance(st->airport.GetSpec(), dist);

		if (_settings_game.economy.station_noise_level) {
			SetWindowDirty(WindowClass::TownView, nearest->index);
		}

		for (TileIndex tile_cur : st->airport) {
			if (!st->TileBelongsToAirport(tile_cur)) continue;

			DeleteAnimatedTile(tile_cur);
			DoClearSquare(tile_cur);
			DeleteNewGRFInspectWindow(GrfSpecFeature::AirportTiles, tile_cur.base());
		}

		/* Clear the persistent storage. */
		delete st->airport.psa;

		st->rect.AfterRemoveRect(st, st->airport);

		st->airport.Clear();
		st->facilities.Reset(StationFacility::Airport);
		SetWindowClassesDirty(WindowClass::VehicleOrders);

		InvalidateWindowData(WindowClass::StationView, st->index, -1);

		Company::Get(st->owner)->infrastructure.airport--;

		st->AfterStationTileSetChange(false, StationType::Airport, IndustryID::Invalid());

		DeleteNewGRFInspectWindow(GrfSpecFeature::Airports, st->index.base());
	}

	return cost;
}

/**
 * Open/close an airport to incoming aircraft.
 * @param flags Operation to perform.
 * @param station_id Station ID of the airport.
 * @return the cost of this operation or an error
 */
CommandCost CmdOpenCloseAirport(DoCommandFlags flags, StationID station_id)
{
	if (!Station::IsValidID(station_id)) return CMD_ERROR;
	Station *st = Station::Get(station_id);

	if (!st->facilities.Test(StationFacility::Airport) || st->owner == OWNER_NONE) return CMD_ERROR;

	CommandCost ret = CheckOwnership(st->owner);
	if (ret.Failed()) return ret;

	if (flags.Test(DoCommandFlag::Execute)) {
		st->airport.blocks.Flip(AirportBlock::AirportClosed);
		SetWindowWidgetDirty(WindowClass::StationView, st->index, WID_SV_CLOSE_AIRPORT);
	}
	return CommandCost();
}

/**
 * Tests whether the company's vehicles have this station in orders
 * @param station station ID
 * @param include_company If true only check vehicles of \a company, if false only check vehicles of other companies
 * @param company company ID
 * @return \c true when at least one vehicle is ordered to go to this station.
 */
bool HasStationInUse(StationID station, bool include_company, CompanyID company)
{
	bool found = false;
	IterateOrderRefcountMapForDestinationID(station, [&](CompanyID cid, OrderType order_type, VehicleType veh_type, uint32_t refcount) {
		if ((cid == company) == include_company) {
			if (order_type == OT_GOTO_STATION || order_type == OT_GOTO_WAYPOINT) {
				found = true;
				return false;
			}
		}
		return true;
	});
	return found;
}

/** Offset of northern-most dock tile for each direction. */
static constexpr DiagDirectionIndexArray<TileIndexDiffC> _dock_tileoffs_chkaround{{{
	{-1,  0},
	{ 0,  0},
	{ 0,  0},
	{ 0, -1}
}}};
/** X dimension of dock for each direction.  */
static constexpr DiagDirectionIndexArray<uint8_t> _dock_w_chk{2, 1, 2, 1};
/** Y dimension of dock for each direction.  */
static constexpr DiagDirectionIndexArray<uint8_t> _dock_h_chk{1, 2, 1, 2};

/**
 * Build a dock/haven.
 * @param flags operation to perform
 * @param tile tile where dock will be built
 * @param station_to_join station ID to join (NEW_STATION if build new one)
 * @param adjacent allow docks directly adjacent to other docks.
 * @param for_tile A tile of the industry the player built for, or invalid for the lowest index the part reaches (DESIGN.md Freight reach of a stop).
 * @return the cost of this operation or an error
 */
CommandCost CmdBuildDock(DoCommandFlags flags, TileIndex tile, StationID station_to_join, bool adjacent, TileIndex for_tile)
{
	bool reuse = (station_to_join != NEW_STATION);
	if (!reuse) station_to_join = StationID::Invalid();
	bool distant_join = (station_to_join != StationID::Invalid());

	if (distant_join && (!_settings_game.station.distant_join_stations || !Station::IsValidID(station_to_join))) return CMD_ERROR;

	DiagDirection direction = GetInclinedSlopeDirection(GetTileSlope(tile));
	if (direction == DiagDirection::Invalid) return CommandCost(STR_ERROR_SITE_UNSUITABLE);
	direction = ReverseDiagDir(direction);

	/* Docks cannot be placed on rapids */
	if (HasTileWaterGround(tile)) return CommandCost(STR_ERROR_SITE_UNSUITABLE);

	if (IsBridgeAbove(tile)) {
		if (CommandCost ret = IsDockBridgeAboveOK(tile, GetBridgeAboveInfo(tile)); ret.Failed()) return ret;
	}

	CommandCost cost(ExpensesType::Construction, _price[Price::BuildStationDock]);
	CommandCost ret = Command<Commands::LandscapeClear>::Do(flags, tile);
	if (ret.Failed()) return ret;
	cost.AddCost(ret.GetCost());

	TileIndex flat_tile = tile + TileOffsByDiagDir(direction);

	if (!HasTileWaterGround(flat_tile) || !IsTileFlat(flat_tile)) {
		return CommandCost(STR_ERROR_SITE_UNSUITABLE);
	}

	if (IsBridgeAbove(flat_tile)) {
		ret = IsDockBridgeAboveOK(flat_tile, GetBridgeAboveInfo(flat_tile));
		if (ret.Failed()) return ret;
	}

	/* Get the water class of the water tile before it is cleared.*/
	WaterClass wc = GetWaterClass(flat_tile);

	bool add_cost = !IsWaterTile(flat_tile);
	ret = Command<Commands::LandscapeClear>::Do(flags | DoCommandFlag::AllowRemoveWater, flat_tile);
	if (ret.Failed()) return ret;
	if (add_cost) cost.AddCost(ret.GetCost());

	TileIndex adjacent_tile = flat_tile + TileOffsByDiagDir(direction);
	if (!IsTileType(adjacent_tile, TileType::Water) || !IsTileFlat(adjacent_tile)) {
		return CommandCost(STR_ERROR_SITE_UNSUITABLE);
	}

	TileArea dock_area = TileArea(tile + ToTileIndexDiff(_dock_tileoffs_chkaround[direction]),
			_dock_w_chk[direction], _dock_h_chk[direction]);

	/* middle */
	Station *st = nullptr;
	const IndustryID part_for = ResolvePartFor(TileArea(tile, flat_tile), true, for_tile);
	ret = FindJoiningStation(StationID::Invalid(), station_to_join, adjacent, dock_area, &st, part_for);
	if (ret.Failed()) return ret;

	/* Distant join */
	if (st == nullptr && distant_join) st = Station::GetIfValid(station_to_join);

	ret = BuildStationPart(&st, flags, reuse, dock_area, StationNaming::Dock, part_for);
	if (ret.Failed()) return ret;

	if (flags.Test(DoCommandFlag::Execute)) {
		st->ship_station.Add(tile);
		st->ship_station.Add(flat_tile);
		st->AddFacility(StationFacility::Dock, tile);

		st->rect.BeforeAddRect(dock_area.tile, dock_area.w, dock_area.h, StationRect::ADD_TRY);

		/* If the water part of the dock is on a canal, update infrastructure counts.
		 * This is needed as we've cleared that tile before.
		 * Clearing object tiles may result in water tiles which are already accounted for in the water infrastructure total.
		 * See: MakeWaterKeepingClass() */
		if (wc == WaterClass::Canal && !(HasTileWaterClass(flat_tile) && GetWaterClass(flat_tile) == WaterClass::Canal && IsTileOwner(flat_tile, _current_company))) {
			Company::Get(st->owner)->infrastructure.water++;
		}
		Company::Get(st->owner)->infrastructure.station += 2;

		MakeDock(tile, st->owner, st->index, direction, wc);
		UpdateStationDockingTiles(st);

		st->AfterStationTileSetChange(true, StationType::Dock, part_for);
		ZoningMarkDirtyStationCoverageArea(st);
	}

	return cost;
}

/**
 * Whether a quay can stand on @p tile with its water on @p side: a shore sloping down to that side, flat land level
 * with flat water there, or flat water with land behind it, where a stepped coast leaves a gap in the row.
 */
static CommandCost CheckQuayTile(TileIndex tile, DiagDirection side)
{
	const TileIndex front = TileAddByDiagDir(tile, side);
	const TileIndex behind = TileAddByDiagDir(tile, ReverseDiagDir(side));
	if (!IsValidTile(front) || !IsValidTile(behind)) return CommandCost(STR_ERROR_QUAY_NEEDS_SHORE);
	if (!IsWaterTile(front) || !IsTileFlat(front)) return CommandCost(STR_ERROR_QUAY_NEEDS_SHORE);
	const auto [slope, z] = GetTileSlopeZ(tile);
	if (HasTileWaterGround(tile)) {
		if (!IsWaterTile(tile) || slope != SLOPE_FLAT || IsWaterTile(behind)) return CommandCost(STR_ERROR_QUAY_NEEDS_SHORE);
		return CommandCost();
	}
	if (slope == SLOPE_FLAT) {
		if (GetTileZ(front) != z) return CommandCost(STR_ERROR_QUAY_NEEDS_SHORE);
		return CommandCost();
	}
	const DiagDirection up = GetInclinedSlopeDirection(slope);
	if (up == DiagDirection::Invalid || ReverseDiagDir(up) != side) return CommandCost(STR_ERROR_QUAY_NEEDS_SHORE);
	return CommandCost();
}

/** Whether a pier along @p axis can stand on @p tile: flat water, or at its root a shore sloping down along it to flat water. */
static CommandCost CheckPierTile(TileIndex tile, Axis axis)
{
	const Slope slope = GetTileSlope(tile);
	if (HasTileWaterGround(tile)) {
		if (!IsWaterTile(tile) || slope != SLOPE_FLAT) return CommandCost(STR_ERROR_PIER_NEEDS_WATER);
		return CommandCost();
	}
	const DiagDirection up = GetInclinedSlopeDirection(slope);
	if (up == DiagDirection::Invalid || DiagDirToAxis(up) != axis) return CommandCost(STR_ERROR_PIER_NEEDS_WATER);
	const TileIndex below = TileAddByDiagDir(tile, ReverseDiagDir(up));
	if (!IsValidTile(below) || !IsWaterTile(below) || !IsTileFlat(below)) return CommandCost(STR_ERROR_PIER_NEEDS_WATER);
	return CommandCost();
}

/**
 * Whether a terminal piece can stand on @p tile behind the quay or pier root of the company's station on its @p side.
 * The quay's water lies on that side too, and a pier runs out along it. Sloped land takes a foundation.
 */
static CommandCost CheckTerminalTile(TileIndex tile, DiagDirection side)
{
	const TileIndex front = TileAddByDiagDir(tile, side);
	if (!IsValidTile(front) || !IsDockPieceTile(front) || !IsTileOwner(front, _current_company)) return CommandCost(STR_ERROR_TERMINAL_NEEDS_QUAY);
	if (HasTileWaterGround(tile) || IsWaterTile(tile)) return CommandCost(STR_ERROR_TERMINAL_NEEDS_QUAY);
	const bool serves = IsPierPiece(front) ? GetDockPieceAxis(front) == DiagDirToAxis(side) : DockPieceMoorsOn(front, side);
	if (!serves) return CommandCost(STR_ERROR_TERMINAL_NEEDS_QUAY);
	const Slope slope = GetTileSlope(tile);
	if (IsSteepSlope(slope) || (slope != SLOPE_FLAT && !_settings_game.construction.build_on_slopes)) return CommandCost(STR_ERROR_FLAT_LAND_REQUIRED);
	return CommandCost();
}

/** Whether a @p kind piece can stand on @p tile with @p side as a quay's water side, a pier's axis or a terminal's front. */
static CommandCost CheckDockPieceTile(TileIndex tile, DockPiece kind, DiagDirection side)
{
	if (kind == DockPiece::Pier) return CheckPierTile(tile, DiagDirToAxis(side));
	if (IsTerminalPieceKind(kind)) return CheckTerminalTile(tile, side);
	return CheckQuayTile(tile, side);
}

/** The gfx of a @p kind piece with its water on @p side, a pier along @p side's axis, or a terminal facing @p side. */
static StationGfx DockPieceGfx(DockPiece kind, DiagDirection side)
{
	if (kind == DockPiece::Pier) return GFX_DOCK_PIER_BASE + to_underlying(DiagDirToAxis(side));
	if (IsTerminalPieceKind(kind)) return GFX_DOCK_TERMINAL_BASE + 4 * (to_underlying(kind) - to_underlying(DockPiece::Cranes)) + to_underlying(side);
	return GFX_DOCK_QUAY_BASE + to_underlying(side);
}

/**
 * The side a drag from @p start to @p end builds on: a quay's water side or, as its axis, a pier's. Of the sides the
 * drag allows, the one the most tiles fit, ties to the first.
 */
static DiagDirection PickDockPieceSide(TileIndex start, TileIndex end, DockPiece kind)
{
	const TileArea area(start, end);
	std::vector<DiagDirection> sides;
	for (DiagDirection d : EnumRange(DiagDirection::End)) {
		const Axis along = kind == DockPiece::Pier ? DiagDirToAxis(d) : OtherAxis(DiagDirToAxis(d));
		if ((area.w > 1 && along != Axis::X) || (area.h > 1 && along != Axis::Y)) continue;
		if (kind == DockPiece::Pier && std::ranges::any_of(sides, [&](DiagDirection s) { return DiagDirToAxis(s) == along; })) continue;
		sides.push_back(d);
	}
	DiagDirection best = sides.front();
	uint best_fit = 0;
	for (DiagDirection side : sides) {
		uint fit = 0;
		for (TileIndex tile : area) {
			if (CheckDockPieceTile(tile, kind, side).Succeeded()) fit++;
		}
		if (fit > best_fit) {
			best = side;
			best_fit = fit;
		}
	}
	return best;
}

/** Redraws the tile a crane piece at @p tile reaches its boom over, since the boom's sprite lies outside its own tile's dirty area. */
static void MarkCraneBoomDirty(TileIndex tile)
{
	if (!IsDockTerminalTile(tile) || GetDockTerminalKind(tile) != DockPiece::Cranes) return;
	MarkTileDirtyByTile(TileAddByDiagDir(tile, GetDockTerminalFront(tile)));
}

/**
 * Build quay or pier pieces along a drag (docs/ports-code.md Quays and piers).
 * @param flags Operation to perform.
 * @param tile End tile of the drag.
 * @param start Start tile of the drag, in line with @p tile along X or Y.
 * @param kind Quay or pier.
 * @param side A quay's water side, or for a pier either direction along its axis, or DiagDirection::Invalid to pick by the land.
 * @param station_to_join Station to join, or NEW_STATION.
 * @param adjacent Build beside other stations rather than join them.
 * @param for_tile A tile of the industry the player built for, or invalid for the lowest index the part reaches (DESIGN.md Freight reach of a stop).
 * @return The cost of this operation or an error.
 */
CommandCost CmdBuildDockPieces(DoCommandFlags flags, TileIndex tile, TileIndex start, DockPiece kind, DiagDirection side, StationID station_to_join, bool adjacent, TileIndex for_tile)
{
	if (start >= Map::Size() || kind >= DockPiece::End) return CMD_ERROR;
	if (side != DiagDirection::Invalid && !IsValidDiagDirection(side)) return CMD_ERROR;
	if (TileX(start) != TileX(tile) && TileY(start) != TileY(tile)) return CMD_ERROR;

	const bool reuse = station_to_join != NEW_STATION;
	if (!reuse) station_to_join = StationID::Invalid();
	const bool distant_join = station_to_join != StationID::Invalid();
	if (distant_join && (!_settings_game.station.distant_join_stations || !Station::IsValidID(station_to_join))) return CMD_ERROR;

	const TileArea drag(start, tile);
	if (side == DiagDirection::Invalid) side = PickDockPieceSide(start, tile, kind);
	const Axis along = kind == DockPiece::Pier ? DiagDirToAxis(side) : OtherAxis(DiagDirToAxis(side));
	if ((drag.w > 1 && along != Axis::X) || (drag.h > 1 && along != Axis::Y)) return CMD_ERROR;
	const StationGfx gfx = DockPieceGfx(kind, side);

	if (drag.w > _settings_game.station.station_spread || drag.h > _settings_game.station.station_spread) {
		return CommandCost(STR_ERROR_STATION_TOO_SPREAD_OUT);
	}

	CommandCost cost(ExpensesType::Construction);
	std::vector<std::pair<TileIndex, WaterClass>> plan;
	TileArea area;
	const bool terminal = IsTerminalPieceKind(kind);
	/* Every tile is checked before any is cleared, since a pier's root reads the water tile below it. */
	for (TileIndex t : drag) {
		if (IsDockTile(t) && GetStationGfx(t) == gfx && IsTileOwner(t, _current_company)) continue;
		if (IsTileType(t, TileType::Station)) return CommandCost(STR_ERROR_MUST_DEMOLISH_DOCK_FIRST);
		CommandCost ret = CheckDockPieceTile(t, kind, side);
		if (ret.Failed()) return ret;
		if (IsBridgeAbove(t)) {
			ret = IsTerminalPieceKind(kind) ? IsDockTerminalBridgeAboveOK(t, kind, GetBridgeAboveInfo(t)) : IsDockBridgeAboveOK(t, GetBridgeAboveInfo(t));
			if (ret.Failed()) return ret;
		}
		const TileIndexDiffC step = TileIndexDiffCByDiagDir(side);
		for (int distance = 1; kind == DockPiece::Cranes && distance <= CRANE_BOOM_TILES; distance++) {
			const TileIndex boom = TileAddWrap(t, distance * step.x, distance * step.y);
			if (!IsValidTile(boom) || !IsBridgeAbove(boom)) continue;
			ret = IsBridgeAboveClear(GetTileMaxZ(t), GetBridgeAboveInfo(boom), CRANE_BOOM_LEVELS);
			if (ret.Failed()) return ret;
		}
		plan.emplace_back(t, HasTileWaterGround(t) ? GetWaterClass(t) : WaterClass::Invalid);
		area.Add(t);
	}
	if (plan.empty()) return CommandCost(STR_ERROR_ALREADY_BUILT);
	/* A terminal joins the station of the quay it stands behind, so a drag stays behind one station's pieces. */
	Station *st = nullptr;
	if (terminal) {
		for (const auto &[t, wc] : plan) {
			Station *served = Station::GetByTile(TileAddByDiagDir(t, side));
			if (st != nullptr && served != st) return CommandCost(STR_ERROR_TERMINAL_ONE_STATION);
			st = served;
		}
	}
	for (const auto &[t, wc] : plan) {
		const bool on_water = wc != WaterClass::Invalid;
		CommandCost ret = Command<Commands::LandscapeClear>::Do(on_water ? DoCommandFlags{flags}.Set(DoCommandFlag::AllowRemoveWater) : flags, t);
		if (ret.Failed()) return ret;
		if (!on_water) cost.AddCost(ret.GetCost());
		if (terminal && !IsTileFlat(t)) cost.AddCost(_price[Price::BuildFoundation]);
		cost.AddCost(_price[Price::BuildStationDock] / 2);
	}
	const bool reaches_water = std::ranges::any_of(plan, [](const auto &entry) { return entry.second != WaterClass::Invalid; });
	if (kind == DockPiece::Pier && !reaches_water) return CommandCost(STR_ERROR_PIER_NEEDS_WATER);

	CommandCost ret;
	const IndustryID part_for = ResolvePartFor(area, true, for_tile);
	if (!terminal) {
		ret = FindJoiningStation(StationID::Invalid(), station_to_join, adjacent, area, &st, part_for);
		if (ret.Failed()) return ret;
		if (st == nullptr && distant_join) st = Station::GetIfValid(station_to_join);
	}
	ret = BuildStationPart(&st, flags, reuse || terminal, area, StationNaming::Dock, part_for);
	if (ret.Failed()) return ret;

	if (flags.Test(DoCommandFlag::Execute)) {
		/* AddFacility sets a new station's owner, which the tiles take. */
		st->AddFacility(StationFacility::Dock, plan.front().first);
		for (const auto &[t, wc] : plan) {
			st->ship_station.Add(t);
			if (wc == WaterClass::Canal && !(HasTileWaterClass(t) && GetWaterClass(t) == WaterClass::Canal && IsTileOwner(t, _current_company))) {
				Company::Get(st->owner)->infrastructure.water++;
			}
			MakeDockPiece(t, st->owner, st->index, gfx, wc);
			MarkTileDirtyByTile(t);
			MarkCraneBoomDirty(t);
		}
		st->rect.BeforeAddRect(area.tile, area.w, area.h, StationRect::ADD_TRY);
		Company::Get(st->owner)->infrastructure.station += static_cast<uint>(plan.size());
		UpdateStationDockingTiles(st);
		st->AfterStationTileSetChange(true, StationType::Dock, part_for);
		ZoningMarkDirtyStationCoverageArea(st);
	}
	return cost;
}

void RemoveDockingTile(TileIndex t)
{
	InvalidateShipBerthGaps();
	for (DiagDirection d : EnumRange(DiagDirection::End)) {
		TileIndex tile = t + TileOffsByDiagDir(d);
		if (!IsValidTile(tile)) continue;

		if (IsTileType(tile, TileType::Station)) {
			Station *st = Station::GetByTile(tile);
			if (st != nullptr) UpdateStationDockingTiles(st);
		} else if (IsTileType(tile, TileType::Industry)) {
			Station *neutral = Industry::GetByTile(tile)->neutral_station;
			if (neutral != nullptr) UpdateStationDockingTiles(neutral);
		}
	}
}

/**
 * Clear docking tile status from tiles around a removed dock, if the tile has
 * no neighbours which would keep it as a docking tile.
 * @param tile Ex-dock tile to check.
 */
void ClearDockingTilesCheckingNeighbours(TileIndex tile)
{
	assert(IsValidTile(tile));

	/* Clear and maybe re-set docking tile */
	for (DiagDirection d : EnumRange(DiagDirection::End)) {
		TileIndex docking_tile = tile + TileOffsByDiagDir(d);
		if (!IsValidTile(docking_tile)) continue;

		if (IsPossibleDockingTile(docking_tile)) {
			SetDockingTile(docking_tile, false);
			CheckForDockingTile(docking_tile);
		}
	}
}

/**
 * Find the part of a dock that is land-based
 * @param t Dock tile to find land part of
 * @return tile of land part of dock
 */
static TileIndex FindDockLandPart(TileIndex t)
{
	assert(IsDockTile(t));

	StationGfx gfx = GetStationGfx(t);
	if (gfx < GFX_DOCK_BASE_WATER_PART) return t;

	for (DiagDirection d : EnumRange(DiagDirection::End)) {
		TileIndex tile = t + TileOffsByDiagDir(d);
		if (!IsValidTile(tile)) continue;
		if (!IsDockTile(tile)) continue;
		if (GetStationGfx(tile) < GFX_DOCK_BASE_WATER_PART && tile + TileOffsByDiagDir(GetDockDirection(tile)) == t) return tile;
	}

	return INVALID_TILE;
}

/**
 * Tidies station @p st once @p tiles of its docks or dock pieces are cleared: its areas, docking tiles, counts and
 * the ships that loaded there or sail for a dock it no longer has.
 */
static void AfterDockTilesRemoved(Station *st, std::initializer_list<TileIndex> tiles)
{
	MakeShipStationAreaSmaller(st);
	if (st->ship_station.tile == INVALID_TILE) {
		st->ship_station.Clear();
		st->docking_station.Clear();
		st->docking_tiles.clear();
		st->facilities.Reset(StationFacility::Dock);
		SetWindowClassesDirty(WindowClass::VehicleOrders);
	}

	Company::Get(st->owner)->infrastructure.station -= static_cast<uint>(tiles.size());

	st->AfterStationTileSetChange(false, StationType::Dock, IndustryID::Invalid());

	for (TileIndex tile : tiles) ClearDockingTilesCheckingNeighbours(tile);

	for (Ship *s : Ship::IterateFrontOnly()) {
		/* Find all ships going to our dock. */
		if (s->current_order.GetDestination() != st->index) {
			continue;
		}

		/* Find ships that are marked as "loading" but are no longer on a
		 * docking tile. Force them to leave the station (as they were loading
		 * on the removed dock). */
		if (s->current_order.IsType(OT_LOADING) && !(IsDockingTile(s->tile) && IsShipDestinationTile(s->tile, st->index))) {
			s->LeaveStation();
		}

		/* If we no longer have a dock, mark the order as invalid and send
		 * the ship to the next order (or, if there is none, make it
		 * wander the world). */
		if (s->current_order.IsType(OT_GOTO_STATION) && !st->facilities.Test(StationFacility::Dock)) {
			s->SetDestTile(s->GetOrderStationLocation(st->index));
		}
	}
}

/** Removes one quay, pier or terminal piece at @p tile. */
static CommandCost RemoveDockPiece(TileIndex tile, DoCommandFlags flags)
{
	Station *st = Station::GetByTile(tile);
	CommandCost ret = CheckOwnership(st->owner);
	if (ret.Failed()) return ret;
	ret = EnsureNoVehicleOnGround(tile);
	if (ret.Failed()) return ret;

	if (flags.Test(DoCommandFlag::Execute)) {
		ZoningMarkDirtyStationCoverageArea(st);
		MarkCraneBoomDirty(tile);
		if (IsTileOnWater(tile)) {
			MakeWaterKeepingClass(tile, st->owner);
		} else {
			DoClearSquare(tile);
		}
		MarkTileDirtyByTile(tile);
		st->rect.AfterRemoveTile(st, tile);
		AfterDockTilesRemoved(st, {tile});
	}
	return CommandCost(ExpensesType::Construction, _price[Price::ClearStationDock] / 2);
}

/**
 * Remove the company's dock pieces of one kind from an area.
 * @param flags Operation to perform.
 * @param tile One corner of the area.
 * @param start The other corner.
 * @param kind Quay, pier or a terminal kind.
 * @return The cost of this operation or an error.
 */
CommandCost CmdRemoveDockPieces(DoCommandFlags flags, TileIndex tile, TileIndex start, DockPiece kind)
{
	if (start >= Map::Size() || kind >= DockPiece::End) return CMD_ERROR;
	const TileArea area(start, tile);
	if (area.w > _settings_game.station.station_spread || area.h > _settings_game.station.station_spread) return CMD_ERROR;
	CommandCost cost(ExpensesType::Construction);
	CommandCost last_error(STR_ERROR_THERE_IS_NO_STATION);
	bool any = false;
	for (TileIndex t : area) {
		if (!IsDockTile(t)) continue;
		if (IsTerminalPieceKind(kind) ? !IsDockTerminal(t) || GetDockTerminalKind(t) != kind : !IsDockPiece(t) || IsPierPiece(t) != (kind == DockPiece::Pier)) continue;
		CommandCost ret = RemoveDockPiece(t, flags);
		if (ret.Failed()) {
			last_error = ret;
			continue;
		}
		cost.AddCost(ret.GetCost());
		any = true;
	}
	return any ? cost : last_error;
}

/**
 * Remove a dock
 * @param tile TileIndex been queried
 * @param flags operation to perform
 * @return cost or failure of operation
 */
static CommandCost RemoveDock(TileIndex tile, DoCommandFlags flags)
{
	Station *st = Station::GetByTile(tile);
	CommandCost ret = CheckOwnership(st->owner);
	if (ret.Failed()) return ret;

	if (!IsDockTile(tile)) return CMD_ERROR;
	if (IsDockPiece(tile) || IsDockTerminal(tile)) return RemoveDockPiece(tile, flags);

	TileIndex tile1 = FindDockLandPart(tile);
	if (tile1 == INVALID_TILE) return CMD_ERROR;
	TileIndex tile2 = tile1 + TileOffsByDiagDir(GetDockDirection(tile1));

	ret = EnsureNoVehicleOnGround(tile1);
	if (ret.Succeeded()) ret = EnsureNoVehicleOnGround(tile2);
	if (ret.Failed()) return ret;

	if (flags.Test(DoCommandFlag::Execute)) {
		ZoningMarkDirtyStationCoverageArea(st);

		DoClearSquare(tile1);
		MarkTileDirtyByTile(tile1);
		MakeWaterKeepingClass(tile2, st->owner);

		st->rect.AfterRemoveTile(st, tile1);
		st->rect.AfterRemoveTile(st, tile2);

		AfterDockTilesRemoved(st, {tile1, tile2});
	}

	return CommandCost(ExpensesType::Construction, _price[Price::ClearStationDock]);
}

#include "table/station_land.h"

/**
 * Get station tile layout for a station type and its station gfx.
 * @param st Station type to draw.
 * @param gfx StationGfx of tile to draw.
 * @return Tile layout to draw.
 */
const DrawTileSprites *GetStationTileLayout(StationType st, uint8_t gfx)
{
	const auto &layouts = _station_display_datas[st];
	if (gfx >= layouts.size()) gfx &= 1;
	return layouts.data() + gfx;
}

/**
 * Check whether a sprite is a track sprite, which can be replaced by a non-track ground sprite and a rail overlay.
 * If the ground sprite is suitable, \a ground is replaced with the new non-track ground sprite, and \a overlay_offset
 * is set to the overlay to draw.
 * @param         ti             Positional info for the tile to decide snowyness etc. May be nullptr.
 * @param[in,out] ground         Groundsprite to draw.
 * @param[out]    overlay_offset Overlay to draw.
 * @return true if overlay can be drawn.
 */
bool SplitGroundSpriteForOverlay(const TileInfo *ti, SpriteID *ground, RailTrackOffset *overlay_offset)
{
	bool snow_desert;
	switch (*ground) {
		case SPR_RAIL_TRACK_X:
		case SPR_MONO_TRACK_X:
		case SPR_MGLV_TRACK_X:
			snow_desert = false;
			*overlay_offset = RTO_X;
			break;

		case SPR_RAIL_TRACK_Y:
		case SPR_MONO_TRACK_Y:
		case SPR_MGLV_TRACK_Y:
			snow_desert = false;
			*overlay_offset = RTO_Y;
			break;

		case SPR_RAIL_TRACK_X_SNOW:
		case SPR_MONO_TRACK_X_SNOW:
		case SPR_MGLV_TRACK_X_SNOW:
			snow_desert = true;
			*overlay_offset = RTO_X;
			break;

		case SPR_RAIL_TRACK_Y_SNOW:
		case SPR_MONO_TRACK_Y_SNOW:
		case SPR_MGLV_TRACK_Y_SNOW:
			snow_desert = true;
			*overlay_offset = RTO_Y;
			break;

		default:
			return false;
	}

	if (ti != nullptr) {
		/* Decide snow/desert from tile */
		switch (_settings_game.game_creation.landscape) {
			case LandscapeType::Arctic:
				snow_desert = (uint)ti->z > GetSnowLine() * TILE_HEIGHT;
				break;

			case LandscapeType::Tropic:
				snow_desert = GetTropicZone(ti->tile) == TropicZone::Desert;
				break;

			default:
				break;
		}
	}

	*ground = snow_desert ? SPR_FLAT_SNOW_DESERT_TILE : SPR_FLAT_GRASS_TILE;
	return true;
}

/**
 * Draw custom station foundations for a NewGRF station if provided.
 * @param statspec Custom NewGRF station.
 * @param st Station being drawn.
 * @param ti Tile being drawn.
 * @param gfx Graphics layout for tile.
 * @return true iff a custom foundation was drawn.
 */
static bool DrawCustomStationFoundations(const StationSpec *statspec, BaseStation *st, TileInfo *ti, StationGfx gfx)
{
	if (statspec == nullptr || !statspec->flags.Test(StationSpecFlag::CustomFoundations)) return false;

	/* Station has custom foundations.
	 * Check whether the foundation continues beyond the tile's upper sides. */
	uint edge_info = GetFoundationSpriteBlock(ti->tile);
	SpriteID image = GetCustomStationFoundationRelocation(statspec, st, ti->tile, gfx, edge_info);
	if (image == 0) return false;

	if (statspec->flags.Test(StationSpecFlag::ExtendedFoundations)) {
		/* Station provides extended foundations. */
		static constexpr uint8_t foundation_parts[] = {
			UINT8_MAX, UINT8_MAX, UINT8_MAX,         0, // Invalid,  Invalid,   Invalid,   SLOPE_SW
			UINT8_MAX,         1,         2,         3, // Invalid,  SLOPE_EW,  SLOPE_SE,  SLOPE_WSE
			UINT8_MAX,         4,         5,         6, // Invalid,  SLOPE_NW,  SLOPE_NS,  SLOPE_NWS
			        7,         8,         9,            // SLOPE_NE, SLOPE_ENW, SLOPE_SEN
		};
		assert(ti->tileh < std::size(foundation_parts));
		if (foundation_parts[ti->tileh] == UINT8_MAX) return false;

		AddSortableSpriteToDraw(image + foundation_parts[ti->tileh], PAL_NONE, *ti, {{}, {TILE_SIZE, TILE_SIZE, TILE_HEIGHT - 1}, {}});
	} else {
		/* Draw simple foundations, built up from 8 possible foundation sprites.
		 * Each set bit represents one of the eight composite sprites to be drawn.
		 * 'Invalid' entries will not drawn but are included for completeness. */
		static constexpr uint8_t composite_foundation_parts[] = {
			0b0000'0000, 0b1101'0001, 0b1110'0100, 0b1110'0000, // Invalid,  Invalid,   Invalid,   SLOPE_SW
			0b1100'1010, 0b1100'1001, 0b1100'0100, 0b1100'0000, // Invalid,  SLOPE_EW,  SLOPE_SE,  SLOPE_WSE
			0b1101'0010, 0b1001'0001, 0b1110'0100, 0b1010'0000, // Invalid,  SLOPE_NW,  SLOPE_NS,  SLOPE_NWS
			0b0100'1010, 0b0000'1001, 0b0100'0100,              // SLOPE_NE, SLOPE_ENW, SLOPE_SEN
		};
		assert(ti->tileh < std::size(composite_foundation_parts));

		uint8_t parts = composite_foundation_parts[ti->tileh];

		/* If foundations continue beyond the tile's upper sides then mask out the last two pieces. */
		if (HasBit(edge_info, 0)) ClrBit(parts, 6);
		if (HasBit(edge_info, 1)) ClrBit(parts, 7);

		/* We always have to draw at least one sprite, so if we have no parts to draw fall back to default foundation. */
		if (parts == 0) return false;

		StartSpriteCombine();
		for (uint i : SetBitIterator(parts)) {
			AddSortableSpriteToDraw(image + i, PAL_NONE, *ti, {{}, {TILE_SIZE, TILE_SIZE, TILE_HEIGHT - 1}, {}});
		}
		EndSpriteCombine();
	}

	OffsetGroundSprite(0, -static_cast<int>(TILE_HEIGHT));
	ti->z += ApplyPixelFoundationToSlope(Foundation::Leveled, ti->tileh);

	return true;
}

/** A water quay's and a pier's deck height over the water: a level, as a shore's land stands (docs/sets-ports.md). */
static constexpr int PORT_DECK_HEIGHT = TILE_HEIGHT;

/** Whether a deck at height @p deck_z on @p tile drops a level to open water on its @p side, so its wall shows. */
static bool DockDeckDropsTo(TileIndex tile, DiagDirection side, int deck_z)
{
	const TileIndex next = TileAddByDiagDir(tile, side);
	if (!IsValidTile(next) || !HasTileWaterGround(next)) return false;
	/* A quay standing in the water has its deck at this height. */
	if (IsDockPieceTile(next) && !IsPierPiece(next)) return false;
	return deck_z >= GetTileMaxPixelZ(next) + PORT_DECK_HEIGHT;
}

/** Adds a deck's quay walls under its edges the camera sees where they drop to water, its deck at @p deck_z. */
static void AddDockDeckWalls(const TileInfo *ti, int deck_z, bool transparent)
{
	const Coord3D<int32_t> deck = {ti->x, ti->y, deck_z};
	const int8_t below = -static_cast<int8_t>(PORT_DECK_HEIGHT);
	const int8_t back = 1 - static_cast<int8_t>(TILE_SIZE);
	if (DockDeckDropsTo(ti->tile, DiagDirection::SE, deck_z)) {
		AddSortableSpriteToDraw(SPR_PORT_ART_WALL_SE, PAL_NONE, deck, {{0, TILE_SIZE - 1, below}, {TILE_SIZE, 1, PORT_DECK_HEIGHT}, {0, back, PORT_DECK_HEIGHT}}, transparent);
	}
	if (DockDeckDropsTo(ti->tile, DiagDirection::SW, deck_z)) {
		AddSortableSpriteToDraw(SPR_PORT_ART_WALL_SW, PAL_NONE, deck, {{TILE_SIZE - 1, 0, below}, {1, TILE_SIZE, PORT_DECK_HEIGHT}, {back, 0, PORT_DECK_HEIGHT}}, transparent);
	}
}

/**
 * Draws a quay or pier piece. A quay on land and a pier's root are deck as ground. A quay standing in the water is its
 * deck a level over the water. A pier tile over water is its deck on piles, with its tip's end face where it ends.
 * Quay walls show where a deck drops to the water.
 */
static void DrawDockPiece(TileInfo *ti)
{
	const bool on_water = IsTileOnWater(ti->tile);
	if (on_water) {
		DrawWaterClassGround(ti);
	} else if (ti->tileh != SLOPE_FLAT) {
		DrawFoundation(ti, Foundation::Leveled);
	}
	const bool pier = IsPierPiece(ti->tile);
	const Axis axis = GetDockPieceAxis(ti->tile);
	const SpriteID deck = pier ? SPR_PORT_ART_PIER_GROUND + to_underlying(axis) : SPR_PORT_ART_QUAY + (GetStationGfx(ti->tile) - GFX_DOCK_QUAY_BASE);
	const bool invisible = IsInvisibilitySet(TransparencyOption::Buildings);
	const bool transparent = IsTransparencySet(TransparencyOption::Buildings);
	if (!on_water) {
		DrawGroundSprite(deck, PAL_NONE);
		if (!invisible) AddDockDeckWalls(ti, ti->z, transparent);
	} else if (!invisible && pier) {
		const DiagDirection tip = AxisToDiagDir(axis);
		const TileIndex beyond = TileAddByDiagDir(ti->tile, tip);
		StartSpriteCombine();
		AddSortableSpriteToDraw(SPR_PORT_ART_PIER + to_underlying(axis), PAL_NONE, *ti, {{}, {TILE_SIZE, TILE_SIZE, PORT_DECK_HEIGHT}, {}}, transparent);
		if (IsValidTile(beyond) && HasTileWaterGround(beyond) && !IsDockPieceTile(beyond)) {
			AddSortableSpriteToDraw(SPR_PORT_ART_PIER_END + to_underlying(axis), PAL_NONE, *ti, {{}, {TILE_SIZE, TILE_SIZE, PORT_DECK_HEIGHT}, {}}, transparent);
		}
		EndSpriteCombine();
	} else if (!invisible) {
		const int deck_z = ti->z + PORT_DECK_HEIGHT;
		StartSpriteCombine();
		AddSortableSpriteToDraw(deck, PAL_NONE, ti->x, ti->y, deck_z, {{}, {TILE_SIZE, TILE_SIZE, 1}, {}}, transparent);
		AddDockDeckWalls(ti, deck_z, transparent);
		EndSpriteCombine();
	}
	DrawBridgeMiddle(ti);
}

/** Each terminal kind's art height in world units from #DockPiece::Cranes, the top of its bounding box. */
static constexpr std::array<uint8_t, 4> DOCK_TERMINAL_HEIGHTS = {42, 33, 15, 17};

/** The art of terminal piece @p kind facing @p front, drawn in company colours. */
static SpriteID DockTerminalSprite(DockPiece kind, DiagDirection front)
{
	const SpriteID sprite = SPR_PORT_ART_TERMINAL + 4 * (to_underlying(kind) - to_underlying(DockPiece::Cranes)) + to_underlying(front);
	return sprite | (1U << PALETTE_MODIFIER_COLOUR);
}

/** Height in world units over its tile where a crane's boom tip box starts, just under the boom's art. */
static constexpr int8_t CRANE_BOOM_TIP_Z = 30;
/** World units the boom tip's bounding box reaches past the crane's tile, as the art's boom does (`BOOM_REACH`). */
static constexpr uint8_t CRANE_BOOM_TIP_REACH = 20;

/**
 * Draws a crane facing SE or SW as two cuts of @p image, split where its tile's corner meets the screen column. One
 * cut is the crane on its tile. The other is the boom tip past it, boxed at the boom's height over the quay. With one
 * box on its tile, a tall ship moored under the tip sorts in front of the crane and draws over the boom.
 */
static void DrawCraneWithBoomTip(SpriteID image, PaletteID palette, const TileInfo &ti, DiagDirection front, uint8_t height, bool transparent)
{
	static constexpr int SUB_MAX = 512;
	static constexpr int CORNER_X = 2 * TILE_SIZE;
	static constexpr int8_t TILE = TILE_SIZE;
	static constexpr uint8_t TIP_HEIGHT = 6;
	if (front == DiagDirection::SE) {
		static constexpr SubSprite crane_part{-SUB_MAX, -SUB_MAX, CORNER_X, SUB_MAX};
		static constexpr SubSprite tip_part{CORNER_X + 1, -SUB_MAX, SUB_MAX, SUB_MAX};
		AddSortableSpriteToDraw(image, palette, ti, {{}, {TILE_SIZE, TILE_SIZE, height}, {}}, transparent, &crane_part);
		const SpriteBounds tip_bounds{{0, TILE, CRANE_BOOM_TIP_Z}, {TILE_SIZE, CRANE_BOOM_TIP_REACH, TIP_HEIGHT}, {0, -TILE, -CRANE_BOOM_TIP_Z}};
		AddSortableSpriteToDraw(image, palette, ti, tip_bounds, transparent, &tip_part);
		return;
	}
	static constexpr SubSprite crane_part{-CORNER_X, -SUB_MAX, SUB_MAX, SUB_MAX};
	static constexpr SubSprite tip_part{-SUB_MAX, -SUB_MAX, -CORNER_X - 1, SUB_MAX};
	AddSortableSpriteToDraw(image, palette, ti, {{}, {TILE_SIZE, TILE_SIZE, height}, {}}, transparent, &crane_part);
	const SpriteBounds tip_bounds{{TILE, 0, CRANE_BOOM_TIP_Z}, {CRANE_BOOM_TIP_REACH, TILE_SIZE, TIP_HEIGHT}, {-TILE, 0, -CRANE_BOOM_TIP_Z}};
	AddSortableSpriteToDraw(image, palette, ti, tip_bounds, transparent, &tip_part);
}

/** Draws a terminal piece on port concrete, levelled on a slope. A crane's boom reaches out over its quay. */
static void DrawDockTerminal(TileInfo *ti)
{
	if (ti->tileh != SLOPE_FLAT) DrawFoundation(ti, Foundation::Leveled);
	DrawGroundSprite(SPR_PORT_ART_GROUND, PAL_NONE);
	if (!IsInvisibilitySet(TransparencyOption::Buildings)) {
		const DockPiece kind = GetDockTerminalKind(ti->tile);
		const SpriteID image = DockTerminalSprite(kind, GetDockTerminalFront(ti->tile));
		const PaletteID palette = SpriteLayoutPaletteTransform(image, PAL_NONE, GetCompanyPalette(GetTileOwner(ti->tile)));
		const uint8_t height = DOCK_TERMINAL_HEIGHTS[to_underlying(kind) - to_underlying(DockPiece::Cranes)];
		const bool transparent = IsTransparencySet(TransparencyOption::Buildings);
		const DiagDirection front = GetDockTerminalFront(ti->tile);
		if (kind != DockPiece::Cranes || (front != DiagDirection::SE && front != DiagDirection::SW)) {
			AddSortableSpriteToDraw(image, palette, *ti, {{}, {TILE_SIZE, TILE_SIZE, height}, {}}, transparent);
		} else {
			DrawCraneWithBoomTip(image, palette, *ti, front, height, transparent);
		}
	}
	DrawBridgeMiddle(ti);
}

/** @copydoc DrawTileProc */
static void DrawTile_Station(TileInfo *ti, DrawTileProcParams params)
{
	if (IsDockPieceTile(ti->tile)) {
		DrawDockPiece(ti);
		return;
	}
	if (IsDockTerminalTile(ti->tile)) {
		DrawDockTerminal(ti);
		return;
	}
	const NewGRFSpriteLayout *layout = nullptr;
	SpriteLayoutProcessor processor; // owns heap, borrowed by tmp_layout and t
	DrawTileSpriteSpan tmp_layout;
	const DrawTileSprites *t = nullptr;
	int32_t total_offset;
	const RailTypeInfo *rti = nullptr;
	uint32_t relocation = 0;
	uint32_t ground_relocation = 0;
	BaseStation *st = nullptr;
	const StationSpec *statspec = nullptr;
	uint tile_layout = 0;

	if (HasStationRail(ti->tile)) {
		rti = GetRailTypeInfo(GetRailType(ti->tile));
		total_offset = rti->GetRailtypeSpriteOffset();

		if (IsCustomStationSpecIndex(ti->tile)) {
			/* look for customization */
			st = BaseStation::GetByTile(ti->tile);
			statspec = st->speclist[GetCustomStationSpecIndex(ti->tile)].spec;

			if (statspec != nullptr) {
				tile_layout = GetStationGfx(ti->tile);

				if (statspec->callback_mask.Test(StationCallbackMask::DrawTileLayout)) {
					uint16_t callback = GetStationCallback(CBID_STATION_DRAW_TILE_LAYOUT, 0, 0, statspec, st, ti->tile, INVALID_RAILTYPE);
					if (callback != CALLBACK_FAILED) tile_layout = (callback & ~1) + to_underlying(GetRailStationAxis(ti->tile));
				}

				/* Ensure the chosen tile layout is valid for this custom station */
				if (!statspec->renderdata.empty()) {
					layout = &statspec->renderdata[tile_layout < statspec->renderdata.size() ? tile_layout : (uint)GetRailStationAxis(ti->tile)];
					if (!layout->NeedsPreprocessing()) {
						t = layout;
						layout = nullptr;
					}
				}
			}
		}
	} else {
		total_offset = 0;
	}

	StationGfx gfx = GetStationGfx(ti->tile);
	if (IsModularAirportTile(ti->tile)) {
		t = GetAirportPieceLayout(ti->tile);
	} else if (IsAirport(ti->tile)) {
		gfx = GetAirportGfx(ti->tile);
		if (gfx >= NEW_AIRPORTTILE_OFFSET) {
			const AirportTileSpec *ats = AirportTileSpec::Get(gfx);
			if (ats->grf_prop.HasSpriteGroups() && DrawNewAirportTile(ti, Station::GetByTile(ti->tile), ats)) {
				return;
			}
			/* No sprite group (or no valid one) found, meaning no graphics associated.
			 * Use the substitute one instead */
			assert(ats->grf_prop.subst_id != INVALID_AIRPORTTILE);
			gfx = ats->grf_prop.subst_id;
		}
		switch (gfx) {
			case APT_RADAR_GRASS_FENCE_SW:
				t = &_station_display_datas_airport_radar_grass_fence_sw[GetAnimationFrame(ti->tile)];
				break;
			case APT_GRASS_FENCE_NE_FLAG:
				t = &_station_display_datas_airport_flag_grass_fence_ne[GetAnimationFrame(ti->tile)];
				break;
			case APT_RADAR_FENCE_SW:
				t = &_station_display_datas_airport_radar_fence_sw[GetAnimationFrame(ti->tile)];
				break;
			case APT_RADAR_FENCE_NE:
				t = &_station_display_datas_airport_radar_fence_ne[GetAnimationFrame(ti->tile)];
				break;
			case APT_GRASS_FENCE_NE_FLAG_2:
				t = &_station_display_datas_airport_flag_grass_fence_ne_2[GetAnimationFrame(ti->tile)];
				break;
		}
	}

	Owner owner = GetTileOwner(ti->tile);

	PaletteID palette;
	if (Company::IsValidID(owner)) {
		palette = GetCompanyPalette(owner);
	} else {
		/* Some stations are not owner by a company, namely oil rigs */
		palette = PALETTE_TO_GREY;
	}

	if (layout == nullptr && t == nullptr) {
		if (IsLayByTile(ti->tile)) {
			t = LayByLayout(ti->tile);
		} else if (IsRoadYardTile(ti->tile)) {
			t = YardLayout(ti->tile);
		} else {
			t = GetStationTileLayout(GetStationType(ti->tile), gfx);
		}
	}

	/* don't show foundation for docks */
	if (ti->tileh != SLOPE_FLAT && !IsDock(ti->tile)) {
		if (!DrawCustomStationFoundations(statspec, st, ti, tile_layout)) {
			DrawFoundation(ti, Foundation::Leveled);
		}
	}

	bool draw_ground = false;

	if (IsBuoy(ti->tile)) {
		DrawWaterClassGround(ti);
		SpriteID sprite = GetCanalSprite(CanalFeature::Buoy, ti->tile);
		if (sprite != 0) total_offset = sprite - SPR_IMG_BUOY;
	} else if (IsDock(ti->tile) || (IsOilRig(ti->tile) && IsTileOnWater(ti->tile))) {
		if (ti->tileh == SLOPE_FLAT) {
			DrawWaterClassGround(ti);
		} else {
			assert_tile(IsDock(ti->tile), ti->tile);
			TileIndex water_tile = ti->tile + TileOffsByDiagDir(GetDockDirection(ti->tile));
			WaterClass wc = HasTileWaterClass(water_tile) ? GetWaterClass(water_tile) : WaterClass::Invalid;
			if (wc == WaterClass::Sea) {
				DrawShoreTile(ti->tileh);
			} else {
				DrawClearLandTile(ti, 3);
			}
		}
	} else if (IsRoadWaypointTile(ti->tile)) {
		RoadBits bits = AxisToRoadBits(GetDriveThroughStopAxis(ti->tile));
		extern void DrawRoadBits(TileInfo *ti, RoadBits road, RoadBits tram, Roadside roadside, bool snow_or_desert, bool draw_catenary);
		DrawRoadBits(ti, GetRoadTypeRoad(ti->tile) != INVALID_ROADTYPE ? bits : RoadBits{},
				GetRoadTypeTram(ti->tile) != INVALID_ROADTYPE ? bits : RoadBits{},
				GetRoadWaypointRoadside(ti->tile), IsRoadWaypointOnSnowOrDesert(ti->tile), false);
		/* A motorway waypoint is the motorway tile under a sign gantry, whatever its spec. */
		if (IsMotorwayRoadType(GetRoadTypeRoad(ti->tile))) {
			DrawMotorwayGantry(ti);
			DrawBridgeMiddle(ti);
			return;
		}
	} else {
		if (layout != nullptr) {
			/* Sprite layout which needs preprocessing */
			bool separate_ground = statspec->flags.Test(StationSpecFlag::SeparateGround);
			processor = SpriteLayoutProcessor(*layout, total_offset, rti->fallback_railtype, 0, 0, separate_ground);
			for (uint8_t var10 : processor.Var10Values()) {
				uint32_t var10_relocation = GetCustomStationRelocation(statspec, st, ti->tile, INVALID_RAILTYPE, var10);
				processor.ProcessRegisters(var10, var10_relocation);
			}
			tmp_layout = processor.GetLayout();
			t = &tmp_layout;
			total_offset = 0;
		} else if (statspec != nullptr) {
			/* Simple sprite layout */
			ground_relocation = relocation = GetCustomStationRelocation(statspec, st, ti->tile, INVALID_RAILTYPE, 0);
			if (statspec->flags.Test(StationSpecFlag::SeparateGround)) {
				ground_relocation = GetCustomStationRelocation(statspec, st, ti->tile, INVALID_RAILTYPE, 1);
			}
			ground_relocation += rti->fallback_railtype;
		}

		draw_ground = true;
	}

	if (draw_ground && !IsAnyRoadStop(ti->tile)) {
		SpriteID image = t->ground.sprite;
		PaletteID pal  = t->ground.pal;
		RailTrackOffset overlay_offset;
		if (rti != nullptr && rti->UsesOverlay() && SplitGroundSpriteForOverlay(ti, &image, &overlay_offset)) {
			SpriteID ground = GetCustomRailSprite(rti, ti->tile, RailSpriteType::Ground);
			DrawGroundSprite(image, PAL_NONE);
			DrawGroundSprite(ground + overlay_offset, PAL_NONE);

			if (_game_mode != GameMode::Menu && _settings_client.gui.show_track_reservation && HasStationReservation(ti->tile)) {
				SpriteID overlay = GetCustomRailSprite(rti, ti->tile, RailSpriteType::Overlay);
				DrawGroundSprite(overlay + overlay_offset, PALETTE_CRASH);
			}
		} else {
			image += HasBit(image, SPRITE_MODIFIER_CUSTOM_SPRITE) ? ground_relocation : total_offset;
			if (HasBit(pal, SPRITE_MODIFIER_CUSTOM_SPRITE)) pal += ground_relocation;
			DrawGroundSprite(image, GroundSpritePaletteTransform(image, pal, palette));

			/* PBS debugging, draw reserved tracks darker */
			if (_game_mode != GameMode::Menu && _settings_client.gui.show_track_reservation && HasStationRail(ti->tile) && HasStationReservation(ti->tile)) {
				DrawGroundSprite(GetRailStationAxis(ti->tile) == Axis::X ? rti->base_sprites.single_x : rti->base_sprites.single_y, PALETTE_CRASH);
			}
		}
	}

	if (HasStationRail(ti->tile) && HasRailCatenaryDrawn(GetRailType(ti->tile))) DrawRailCatenary(ti);

	if (IsAnyRoadStop(ti->tile)) {
		RoadType road_rt = GetRoadTypeRoad(ti->tile);
		RoadType tram_rt = GetRoadTypeTram(ti->tile);
		const RoadTypeInfo *road_rti = road_rt == INVALID_ROADTYPE ? nullptr : GetRoadTypeInfo(road_rt);
		const RoadTypeInfo *tram_rti = tram_rt == INVALID_ROADTYPE ? nullptr : GetRoadTypeInfo(tram_rt);

		StationGfx view = GetStationGfx(ti->tile);
		StationType type = GetStationType(ti->tile);

		const RoadStopSpec *stopspec = GetRoadStopSpec(ti->tile);
		RoadStopDrawModes stop_draw_mode{};
		if (stopspec != nullptr) {
			stop_draw_mode = stopspec->draw_mode;
			st = BaseStation::GetByTile(ti->tile);
			const TileLayoutSpriteGroup *group = GetRoadStopLayout(ti, stopspec, st, type, view);
			if (group != nullptr) {
				if (stopspec->flags.Test(RoadStopSpecFlag::DrawModeRegister)) {
					stop_draw_mode = static_cast<RoadStopDrawModes>(GetRegister(0x100));
				}
				if (type == StationType::RoadWaypoint && stop_draw_mode.Test(RoadStopDrawMode::WaypGround)) {
					draw_ground = true;
				}
				processor = group->ProcessRegisters(nullptr);
				tmp_layout = processor.GetLayout();
				t = &tmp_layout;
			}
		}

		/* Draw ground sprite */
		if (draw_ground) {
			SpriteID image = t->ground.sprite;
			PaletteID pal  = t->ground.pal;
			image += HasBit(image, SPRITE_MODIFIER_CUSTOM_SPRITE) ? ground_relocation : total_offset;
			if (IsDriveThroughStopTile(ti->tile)) image = CobbledRoadGround(ti->tile, image, road_rti);
			if (GB(image, 0, SPRITE_WIDTH) != 0) {
				if (HasBit(pal, SPRITE_MODIFIER_CUSTOM_SPRITE)) pal += ground_relocation;
				DrawGroundSprite(image, GroundSpritePaletteTransform(image, pal, palette));
			}
			if (IsDriveThroughStopTile(ti->tile)) {
				const RoadBits stop_road = AxisToRoadBits(GetDriveThroughStopAxis(ti->tile));
				DrawCobbleBorders(ti, image, stop_road, stop_road);
			}
		}

		if (IsDriveThroughStopTile(ti->tile)) {
			if (type != StationType::RoadWaypoint && (stopspec == nullptr || stop_draw_mode.Test(RoadStopDrawMode::Overlay))) {
				uint sprite_offset = GetDriveThroughStopAxis(ti->tile) == Axis::X ? 1 : 0;
				DrawRoadOverlays(ti, PAL_NONE, road_rti, tram_rti, sprite_offset, sprite_offset);
			}
			if (IsLayByTile(ti->tile)) DrawLayByGround(ti);

			DisallowedRoadDirections drd = GetDriveThroughStopDisallowedRoadDirections(ti->tile);
			if (drd != DRD_NONE && (stopspec == nullptr || !stopspec->flags.Test(RoadStopSpecFlag::NoOneWayOverlay)) && road_rt != INVALID_ROADTYPE) {
				DrawGroundSpriteAt(GetOneWaySprite(road_rti, ti->tile, GetDriveThroughStopAxis(ti->tile), OneWayRise::Level, drd), PAL_NONE, 8, 8, 0);
			}
		} else {
			/* Non-drivethrough road stops are only valid for roads. */
			assert_tile(road_rt != INVALID_ROADTYPE && tram_rt == INVALID_ROADTYPE, ti->tile);

			if ((stopspec == nullptr || stop_draw_mode.Test(RoadStopDrawMode::Road)) && road_rti->UsesOverlay()) {
				SpriteID ground = GetCustomRoadSprite(road_rti, ti->tile, RoadSpriteType::Roadstop);
				DrawGroundSprite(ground + view, PAL_NONE);
			}
		}

		if (stopspec == nullptr || !stopspec->flags.Test(RoadStopSpecFlag::NoCatenary)) {
			/* Draw road, tram catenary */
			DrawRoadCatenary(ti);
		}
	}

	if (IsRailWaypoint(ti->tile)) {
		/* Don't offset the waypoint graphics; they're always the same. */
		total_offset = 0;
	}

	/* A road waypoint draws its casts as a road does. Buoys, docks and oil rigs stand on water, which takes none. */
	const bool casts = !IsRoadWaypointTile(ti->tile) && !IsBuoy(ti->tile) && !IsDock(ti->tile) && !IsOilRig(ti->tile);
	if (casts) DrawRoadCasts(ti, RoadCastPhase::Ground);
	if (casts) DrawRoadCasts(ti, RoadCastPhase::Road);
	if (IsModularAirportTile(ti->tile)) DrawModularAirportMarks(ti);
	if (casts) DrawRoadCasts(ti, RoadCastPhase::Marks);
	DrawRailTileSeq(ti, t, TransparencyOption::Buildings, total_offset, relocation, palette);
	DrawBridgeMiddle(ti);
}

void StationPickerDrawSprite(int x, int y, StationType st, RailType railtype, RoadType roadtype, int image)
{
	int32_t total_offset = 0;
	PaletteID pal = GetCompanyPalette(_local_company);
	const DrawTileSprites *t = GetStationTileLayout(st, image);
	const RailTypeInfo *railtype_info = nullptr;

	if (railtype != INVALID_RAILTYPE) {
		railtype_info = GetRailTypeInfo(railtype);
		total_offset = railtype_info->GetRailtypeSpriteOffset();
	}

	SpriteID img = t->ground.sprite;
	RailTrackOffset overlay_offset;
	if (railtype_info != nullptr && railtype_info->UsesOverlay() && SplitGroundSpriteForOverlay(nullptr, &img, &overlay_offset)) {
		SpriteID ground = GetCustomRailSprite(railtype_info, INVALID_TILE, RailSpriteType::Ground);
		DrawSprite(img, PAL_NONE, x, y);
		DrawSprite(ground + overlay_offset, PAL_NONE, x, y);
	} else {
		DrawSprite(img + total_offset, HasBit(img, PALETTE_MODIFIER_COLOUR) ? pal : PAL_NONE, x, y);
	}

	if (roadtype != INVALID_ROADTYPE) {
		const RoadTypeInfo *roadtype_info = GetRoadTypeInfo(roadtype);
		if (image >= 4) {
			/* Drive-through stop */
			uint sprite_offset = 5 - image;

			/* Road underlay takes precedence over tram */
			if (roadtype_info->UsesOverlay()) {
				SpriteID ground = GetCustomRoadSprite(roadtype_info, INVALID_TILE, RoadSpriteType::Ground);
				DrawSprite(ground + sprite_offset, PAL_NONE, x, y);

				SpriteID overlay = GetCustomRoadSprite(roadtype_info, INVALID_TILE, RoadSpriteType::Overlay);
				if (overlay) DrawSprite(overlay + sprite_offset, PAL_NONE, x, y);
			} else if (RoadTypeIsTram(roadtype)) {
				DrawSprite(SPR_TRAMWAY_TRAM + sprite_offset, PAL_NONE, x, y);
			}
		} else {
			/* Bay stop */
			if (RoadTypeIsRoad(roadtype) && roadtype_info->UsesOverlay()) {
				SpriteID ground = GetCustomRoadSprite(roadtype_info, INVALID_TILE, RoadSpriteType::Roadstop);
				DrawSprite(ground + image, PAL_NONE, x, y);
			}
		}
	}

	/* Default waypoint has no railtype specific sprites */
	DrawRailTileSeqInGUI(x, y, t, (st == StationType::RailWaypoint || st == StationType::RoadWaypoint) ? 0 : total_offset, 0, pal);
}

/** @copydoc GetFoundationProc */
static Foundation GetFoundation_Station(TileIndex, Slope tileh)
{
	return FlatteningFoundation(tileh);
}

static void FillTileDescRoadStop(TileIndex tile, TileDesc &td)
{
	RoadType road_rt = GetRoadTypeRoad(tile);
	RoadType tram_rt = GetRoadTypeTram(tile);
	Owner road_owner = INVALID_OWNER;
	Owner tram_owner = INVALID_OWNER;
	if (road_rt != INVALID_ROADTYPE) {
		const RoadTypeInfo *rti = GetRoadTypeInfo(road_rt);
		td.roadtype = rti->strings.name;
		td.road_speed = rti->max_speed / 2;
		road_owner = GetRoadOwner(tile, RoadTramType::Road);
	}

	if (tram_rt != INVALID_ROADTYPE) {
		const RoadTypeInfo *rti = GetRoadTypeInfo(tram_rt);
		td.tramtype = rti->strings.name;
		td.tram_speed = rti->max_speed / 2;
		tram_owner = GetRoadOwner(tile, RoadTramType::Tram);
	}

	if (IsDriveThroughStopTile(tile)) {
		/* Is there a mix of owners? */
		if ((tram_owner != INVALID_OWNER && tram_owner != td.owner[0]) ||
				(road_owner != INVALID_OWNER && road_owner != td.owner[0])) {
			uint i = 1;
			if (road_owner != INVALID_OWNER) {
				td.owner_type[i] = STR_LAND_AREA_INFORMATION_ROAD_OWNER;
				td.owner[i] = road_owner;
				i++;
			}
			if (tram_owner != INVALID_OWNER) {
				td.owner_type[i] = STR_LAND_AREA_INFORMATION_TRAM_OWNER;
				td.owner[i] = tram_owner;
			}
		}
	}
}

void FillTileDescRailStation(TileIndex tile, TileDesc &td)
{
	const StationSpec *spec = GetStationSpec(tile);

	if (spec != nullptr) {
		td.station_class = StationClass::Get(spec->class_index)->name;
		td.station_name  = spec->name;

		if (spec->grf_prop.HasGrfFile()) {
			const GRFConfig *gc = GetGRFConfig(spec->grf_prop.grfid);
			td.grf = gc->GetName();
		}
	}

	const RailTypeInfo *rti = GetRailTypeInfo(GetRailType(tile));
	td.rail_speed = rti->max_speed;
	td.railtype = rti->strings.name;
}

void FillTileDescAirport(TileIndex tile, TileDesc &td)
{
	const AirportSpec *as = Station::GetByTile(tile)->airport.GetSpec();
	td.airport_class = AirportClass::Get(as->class_index)->name;
	td.airport_name = as->name;

	const AirportTileSpec *ats = AirportTileSpec::GetByTile(tile);
	td.airport_tile_name = ats->name;

	if (as->grf_prop.HasGrfFile()) {
		const GRFConfig *gc = GetGRFConfig(as->grf_prop.grfid);
		td.grf = gc->GetName();
	} else if (ats->grf_prop.HasGrfFile()) {
		const GRFConfig *gc = GetGRFConfig(ats->grf_prop.grfid);
		td.grf = gc->GetName();
	}
}

/** @copydoc GetTileDescProc */
static void GetTileDesc_Station(TileIndex tile, TileDesc &td)
{
	td.owner[0] = GetTileOwner(tile);
	td.build_date = BaseStation::GetByTile(tile)->build_date;

	if (IsAnyRoadStopTile(tile)) FillTileDescRoadStop(tile, td);
	if (HasStationRail(tile)) FillTileDescRailStation(tile, td);
	if (IsAirport(tile) && !IsModularAirportTile(tile)) FillTileDescAirport(tile, td);

	StringID str;
	switch (GetStationType(tile)) {
		default: NOT_REACHED();
		case StationType::Rail:     str = STR_LAI_STATION_DESCRIPTION_RAILROAD_STATION; break;
		case StationType::Airport:
			if (IsModularAirportTile(tile)) {
				str = GetAirportPieceName(GetAirportPieceKind(tile));
			} else {
				str = (IsHangar(tile) ? STR_LAI_STATION_DESCRIPTION_AIRCRAFT_HANGAR : STR_LAI_STATION_DESCRIPTION_AIRPORT);
			}
			break;
		case StationType::Truck:    str = STR_LAI_STATION_DESCRIPTION_TRUCK_LOADING_AREA; break;
		case StationType::Bus:      str = STR_LAI_STATION_DESCRIPTION_BUS_STATION; break;
		case StationType::Oilrig: {
			const Industry *i = Station::GetByTile(tile)->industry;
			const IndustrySpec *is = GetIndustrySpec(i->type);
			td.owner[0] = i->owner;
			str = is->name;
			if (is->grf_prop.HasGrfFile()) td.grf = GetGRFConfig(is->grf_prop.grfid)->GetName();
			break;
		}
		case StationType::Dock:
			if (IsDockTerminal(tile)) {
				str = STR_LAI_STATION_DESCRIPTION_SHIP_CRANES + (to_underlying(GetDockTerminalKind(tile)) - to_underlying(DockPiece::Cranes));
			} else {
				str = !IsDockPiece(tile) ? STR_LAI_STATION_DESCRIPTION_SHIP_DOCK : IsPierPiece(tile) ? STR_LAI_STATION_DESCRIPTION_SHIP_PIER : STR_LAI_STATION_DESCRIPTION_SHIP_QUAY;
			}
			break;
		case StationType::Buoy:         str = STR_LAI_STATION_DESCRIPTION_BUOY; break;
		case StationType::RailWaypoint: str = STR_LAI_STATION_DESCRIPTION_WAYPOINT; break;
		case StationType::RoadWaypoint: str = STR_LAI_STATION_DESCRIPTION_WAYPOINT; break;
	}
	td.str = str;
}


/** @copydoc GetTileTrackStatusProc */
static TrackStatus GetTileTrackStatus_Station(TileIndex tile, TransportType mode, uint sub_mode, DiagDirection side)
{
	TrackdirBits trackdirbits = TRACKDIR_BIT_NONE;

	switch (mode) {
		case TransportType::Rail:
			if (HasStationRail(tile) && !IsStationTileBlocked(tile)) {
				trackdirbits = TrackToTrackdirBits(GetRailStationTrack(tile));
			}
			break;

		case TransportType::Water:
			/* buoy is coded as a station, it is always on open water */
			if (IsBuoy(tile)) {
				TrackBits trackbits = TRACK_BIT_ALL;
				/* remove tracks that connect NE map edge */
				if (TileX(tile) == 0) trackbits &= ~(TRACK_BIT_X | TRACK_BIT_UPPER | TRACK_BIT_RIGHT);
				/* remove tracks that connect NW map edge */
				if (TileY(tile) == 0) trackbits &= ~(TRACK_BIT_Y | TRACK_BIT_LEFT | TRACK_BIT_UPPER);
				trackdirbits = TrackBitsToTrackdirBits(trackbits);
			}
			break;

		case TransportType::Road:
			if (IsAnyRoadStop(tile)) {
				RoadTramType rtt = static_cast<RoadTramType>(GB(sub_mode, 0, 8));
				if (!HasTileRoadType(tile, rtt)) break;

				if (IsBayRoadStopTile(tile)) {
					DiagDirection dir = GetBayRoadStopDir(tile);
					if (side != DiagDirection::Invalid && dir != side) break;
					TrackBits trackbits = DiagDirToDiagTrackBits(dir);
					trackdirbits = TrackBitsToTrackdirBits(trackbits);
				} else {
					Axis axis = GetDriveThroughStopAxis(tile);
					if (side != DiagDirection::Invalid && axis != DiagDirToAxis(side)) break;
					TrackBits trackbits = AxisToTrackBits(axis);
					const uint drd_to_multiplier[DRD_END.base()] = { 0x101, 0x100, 0x1, 0x0 };
					DisallowedRoadDirections drd = (rtt == RoadTramType::Tram) ? DRD_NONE : GetDriveThroughStopDisallowedRoadDirections(tile);
					trackdirbits = (TrackdirBits)(trackbits * drd_to_multiplier[drd.base()]);
				}
			}
			break;

		default:
			break;
	}

	return {trackdirbits, TRACKDIR_BIT_NONE};
}


/** @copydoc TileLoopProc */
static void TileLoop_Station(TileIndex tile)
{
	auto *st = BaseStation::GetByTile(tile);
	switch (GetStationType(tile)) {
		case StationType::Airport:
			TriggerAirportTileAnimation(Station::From(st), tile, AirportAnimationTrigger::TileLoop);
			break;

		case StationType::Rail:
		case StationType::RailWaypoint:
			TriggerStationAnimation(st, tile, StationAnimationTrigger::TileLoop);
			break;

		case StationType::Dock:
			if (!IsTileOnWater(tile)) break; // only handle the parts on water
			[[fallthrough]];

		case StationType::Oilrig: //(station part)
		case StationType::Buoy:
			TileLoop_Water(tile);
			break;

		case StationType::Truck:
		case StationType::Bus:
			TriggerRoadStopAnimation(st, tile, StationAnimationTrigger::TileLoop);
			break;

		case StationType::RoadWaypoint: {
			switch (_settings_game.game_creation.landscape) {
				case LandscapeType::Arctic:
					if (IsRoadWaypointOnSnowOrDesert(tile) != (GetTileZ(tile) > GetSnowLine())) {
						ToggleRoadWaypointOnSnowOrDesert(tile);
						MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
					}
					break;

				case LandscapeType::Tropic:
					if (GetTropicZone(tile) == TropicZone::Desert && !IsRoadWaypointOnSnowOrDesert(tile)) {
						ToggleRoadWaypointOnSnowOrDesert(tile);
						MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
					}
					break;

				default: break;
			}

			HouseZone new_zone = HouseZone::TownEdge;
			const Town *t = ClosestTownFromTile(tile, UINT_MAX);
			if (t != nullptr) {
				new_zone = GetTownRadiusGroup(t, tile);
			}

			/* Adjust road ground type depending on 'new_zone' */
			Roadside new_rs = new_zone != HouseZone::TownEdge ? Roadside::Paved : Roadside::Grass;
			Roadside cur_rs = GetRoadWaypointRoadside(tile);

			if (new_rs != cur_rs) {
				SetRoadWaypointRoadside(tile, cur_rs == Roadside::Barren ? new_rs : Roadside::Barren);
				MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
			}

			TriggerRoadStopAnimation(st, tile, StationAnimationTrigger::TileLoop);
			break;
		}

		default: break;
	}
}


/** @copydoc AnimateTileProc */
void AnimateTile_Station(TileIndex tile)
{
	if (HasStationRail(tile)) {
		AnimateStationTile(tile);
		return;
	}

	if (IsAirport(tile)) {
		AnimateAirportTile(tile);
		return;
	}

	if (IsAnyRoadStopTile(tile)) {
		AnimateRoadStopTile(tile);
		return;
	}
}

uint8_t GetAnimatedTileSpeed_Station(TileIndex tile)
{
	if (HasStationRail(tile)) {
		return GetStationTileAnimationSpeed(tile);
	}

	if (IsAirport(tile)) {
		return GetAirportTileAnimationSpeed(tile);
	}

	if (IsAnyRoadStopTile(tile)) {
		return GetRoadStopTileAnimationSpeed(tile);
	}
	return 0;
}


/** @copydoc ClickTileProc */
static bool ClickTile_Station(TileIndex tile)
{
	const BaseStation *bst = BaseStation::GetByTile(tile);

	if (bst->facilities.Test(StationFacility::Waypoint)) {
		ShowWaypointWindow(Waypoint::From(bst));
	} else if (IsHangar(tile)) {
		const Station *st = Station::From(bst);
		ShowDepotWindow(st->airport.GetHangarTile(st->airport.GetHangarNum(tile)), VehicleType::Aircraft);
	} else {
		ShowStationViewWindow(bst->index);
	}
	return true;
}

/** @copydoc VehicleEnterTileProc */
static VehicleEnterTileStates VehicleEnterTile_Station(Vehicle *v, TileIndex tile, int x, int y)
{
	if (v->type == VehicleType::Train) {
		Train *t = Train::From(v);
		Train *consist = t->First();
		StationID station_id = GetStationIndex(tile);
		if (t->IsMovingFront() && consist->current_order.IsType(OT_GOTO_WAYPOINT) && consist->current_order.GetDestination() == station_id && consist->current_order.GetWaypointFlags().Test(OrderWaypointFlag::Reverse)) {
			/* Reverse at waypoint. */
			if (consist->reverse_distance == 0) {
				consist->reverse_distance = consist->gcache.cached_total_length;
				if (consist->current_order.IsWaitTimetabled()) {
					consist->DeleteUnreachedImplicitOrders();
					UpdateVehicleTimetable(consist, true);
					consist->last_station_visited = station_id;
					SetWindowDirty(WindowClass::VehicleView, consist->index);
					consist->current_order.MakeWaiting();
					consist->current_order.SetNonStopType(ONSF_NO_STOP_AT_ANY_STATION);
					return {};
				}
			}
		}
		if (t->flags.Test(VehicleRailFlag::BeyondPlatformEnd)) return {};
		if (!consist->IsFrontEngine()) return {};
		{
			const Train *prev = t->GetMovingPrev();
			if (!(prev == nullptr || prev->flags.Test(VehicleRailFlag::BeyondPlatformEnd))) return {};
		}
		if (!HasStationTileRail(tile)) return {};
		if (!consist->current_order.ShouldStopAtStation(consist, station_id, IsRailWaypoint(tile))) return {};

		int station_ahead;
		int station_length;
		int stop = GetTrainStopLocation(station_id, tile, t, true, &station_ahead, &station_length);

		/* Stop whenever that amount of station ahead + the distance from the
		 * begin of the platform to the stop location is longer than the length
		 * of the platform. Station ahead 'includes' the current tile where the
		 * vehicle is on, so we need to subtract that. */
		if (stop + station_ahead - (int)TILE_SIZE >= station_length) return {};

		DiagDirection dir = DirToDiagDir(v->GetMovingDirection());

		x &= 0xF;
		y &= 0xF;

		if (DiagDirToAxis(dir) != Axis::X) std::swap(x, y);
		if (y == TILE_SIZE / 2) {
			if (dir != DiagDirection::SE && dir != DiagDirection::SW) x = TILE_SIZE - 1 - x;
			stop &= TILE_SIZE - 1;

			if (x == stop) {
				if (consist->UsingRealisticBraking() && consist->cur_speed > 15 && !(consist->lookahead != nullptr && consist->lookahead->flags.Test(TrainReservationLookAheadFlag::ApplyAdvisory))) {
					/* Travelling too fast, do not stop and report overshoot to player */
					if (consist->owner == _local_company) {
						EncodedString msg = GetEncodedString(STR_NEWS_TRAIN_OVERSHOT_STATION,
								consist->index,
								IsRailWaypointTile(tile) ? STR_WAYPOINT_NAME : STR_STATION_NAME,
								station_id);
						AddNewsItem(std::move(msg), NewsType::Advice, NewsStyle::Small, {NewsFlag::InColour, NewsFlag::VehicleParam0}, consist->index, station_id);
					}
					for (Train *u = consist; u != nullptr; u = u->Next()) {
						u->flags.Reset(VehicleRailFlag::BeyondPlatformEnd);
					}
					return {};
				}
				return VehicleEnterTileState::EnteredStation; // enter station
			} else if (x < stop) {
				if (consist->UsingRealisticBraking() && consist->cur_speed > 30) {
					/* Travelling too fast, take no action */
					return {};
				}
				consist->vehstatus.Set(VehState::TrainSlowing);
				uint16_t spd = std::max(0, (stop - x) * 20 - 15);
				if (spd < consist->cur_speed) consist->cur_speed = spd;
			}
		}
	} else if (v->type == VehicleType::Road) {
		RoadVehicle *rv = RoadVehicle::From(v);
		if (rv->state < RVSB_IN_ROAD_STOP && !IsReversingRoadTrackdir((Trackdir)rv->state) && rv->frame == 0) {
			if (IsStationRoadStop(tile) && rv->IsFrontEngine()) {
				/* Attempt to allocate a parking bay in a road stop */
				if (RoadStop::GetByTile(tile, GetRoadStopType(tile))->Enter(rv)) return {};
				return VehicleEnterTileState::CannotEnter;
			}
		}
	}

	return {};
}

/**
 * Run the watched cargo callback for all houses in the catchment area.
 * @param st Station.
 */
void TriggerWatchedCargoCallbacks(Station *st)
{
	/* Collect cargoes accepted since the last big tick. */
	CargoTypes cargoes{};
	for (CargoType cargo_type : EnumRange(NUM_CARGO)) {
		if (st->goods[cargo_type].status.Test(GoodsEntry::State::AcceptedBigtick)) cargoes.Set(cargo_type);
	}

	/* Anything to do? */
	if (cargoes.None()) return;

	/* Loop over all houses in the catchment. */
	BitmapTileIterator it(st->catchment_tiles);
	for (TileIndex tile = it; tile != INVALID_TILE; tile = ++it) {
		if (IsTileType(tile, TileType::House)) {
			TriggerHouseAnimation_WatchedCargoAccepted(tile, cargoes);
		}
	}
}

/**
 * This function is called for each station once every 250 ticks.
 * Not all stations will get the tick at the same time.
 * @param st the station receiving the tick.
 * @return true if the station is still valid (wasn't deleted)
 */
static bool StationHandleBigTick(BaseStation *st)
{
	if (!st->IsInUse()) {
		if (++st->delete_ctr >= 8) delete st;
		return false;
	}

	if (Station::IsExpected(st)) {
		TriggerWatchedCargoCallbacks(Station::From(st));

		for (GoodsEntry &ge : Station::From(st)->goods) {
			ge.status.Reset(GoodsEntry::State::AcceptedBigtick);
		}
	}


	if (!st->facilities.Test(StationFacility::Waypoint)) UpdateStationAcceptance(Station::From(st), true);

	return true;
}

static inline void byte_inc_sat(uint8_t *p)
{
	uint8_t b = *p + 1;
	if (b != 0) *p = b;
}

/** Units of freight in @p cargo waiting away from the station they were picked up at, which is @p station. */
static uint FreightAwayFromPickup(const StationCargoList &cargo, StationID station)
{
	uint away = 0;
	for (StationCargoList::ConstIterator it = cargo.Packets()->begin(); it != cargo.Packets()->end(); it++) {
		if ((*it)->GetFirstStation() != station) away += (*it)->Count();
	}
	return away;
}

/**
 * Truncate the cargo by a specific amount.
 * @param cs The type of cargo to perform the truncation for.
 * @param ge The goods entry, of the station, to truncate.
 * @param amount The amount to truncate the cargo by.
 * @param st The station the cargo waits at.
 */
static void TruncateCargo(const CargoSpec *cs, GoodsEntry *ge, const Station *st, uint amount = UINT_MAX)
{
	/* If truncating also punish the source stations' ratings to
	 * decrease the flow of incoming cargo. */

	if (ge->data == nullptr) return;

	StationCargoAmountMap waiting_per_source;
	PeepLossScope peep_loss(PeepLoss::GaveUp, st->xy, st->owner, st->index);
	const uint away = IsCargoInClass(cs->Index(), CargoClass::Passengers) ? 0 : FreightAwayFromPickup(ge->data->cargo, st->index);
	const uint moved = ge->data->cargo.Truncate(amount, &waiting_per_source);
	if (away > 0 && moved > 0) {
		/* Truncate leaves in the map what is left from each source station. */
		uint away_left = 0;
		for (const auto &[source, left] : waiting_per_source) {
			if (source != st->index) away_left += left;
		}
		if (away_left < away) _cargo_delivery_stats.rating_lost_away += away - away_left;
	}
	for (StationCargoAmountMap::iterator i(waiting_per_source.begin()); i != waiting_per_source.end(); ++i) {
		Station *source_station = Station::GetIfValid(i->first);
		if (source_station == nullptr) continue;

		GoodsEntry &source_ge = source_station->goods[cs->Index()];
		if (i->second > source_ge.max_waiting_cargo) {
			source_ge.max_waiting_cargo += (i->second - source_ge.max_waiting_cargo) / 4;
		}
	}
}

bool GetNewGrfRating(const Station *st, const CargoSpec *cs, const GoodsEntry *ge, int *new_grf_rating)
{
	*new_grf_rating = 0;
	bool is_using_newgrf_rating = false;

	/* Perform custom station rating. If it succeeds the speed, days in transit and
	 * waiting cargo ratings must not be executed. */

	/* NewGRFs expect last speed to be 0xFF when no vehicle has arrived yet. */
	uint last_speed = ge->HasVehicleEverTriedLoading() && ge->IsSupplyAllowed() ? ge->last_speed : 0xFF;

	uint32_t var18 = std::min<uint>(ge->time_since_pickup, 0xFFu)
		| (std::min<uint>(ge->max_waiting_cargo, 0xFFFFu) << 8)
		| (std::min<uint>(last_speed, 0xFFu) << 24);
	/* Convert to the 'old' vehicle types */
	uint32_t var10 = (ge->last_vehicle_type == VehicleType::Invalid) ? 0x0 : (to_underlying(ge->last_vehicle_type) + 0x10);
	uint16_t callback = GetCargoCallback(CBID_CARGO_STATION_RATING_CALC, var10, var18, cs);
	if (callback != CALLBACK_FAILED) {
		is_using_newgrf_rating = true;
		*new_grf_rating = GB(callback, 0, 14);

		/* Simulate a 15 bit signed value */
		if (HasBit(callback, 14)) *new_grf_rating -= 0x4000;
	}

	return is_using_newgrf_rating;
}

int GetSpeedRating(const GoodsEntry *ge)
{
	const int b = ge->last_speed - 85;

	return (b >= 0) ? (b >> 2) : 0;
}

int GetWaitTimeRating(const CargoSpec *cs, const GoodsEntry *ge)
{
	int rating = 0;

	uint wait_time = ge->time_since_pickup;

	if (_settings_game.station.cargo_class_rating_wait_time) {
		if (cs->classes.Test(CargoClass::Passengers)) {
			wait_time *= 3;
		} else if (cs->classes.Test(CargoClass::Refrigerated)) {
			wait_time *= 2;
		} else if (cs->classes.Any({CargoClass::Mail, CargoClass::Armoured, CargoClass::Express})) {
			wait_time += (wait_time >> 1);
		} else if (cs->classes.Any({CargoClass::Bulk, CargoClass::Liquid})) {
			wait_time >>= 2;
		}
	}

	if (ge->last_vehicle_type == VehicleType::Ship) wait_time >>= 2;
	if (wait_time <= 21) rating += 25;
	if (wait_time <= 12) rating += 25;
	if (wait_time <= 6) rating += 45;
	if (wait_time <= 3) rating += 35;

	return rating;
}

int GetWaitingCargoRating(const Station *st, const CargoSpec *cs, const GoodsEntry *ge)
{
	int rating = -90;

	/* A cargo counted in tenths meets each threshold at ten times the units of one counted whole. */
	uint normalised_max_waiting_cargo = ge->max_waiting_cargo / cs->UnitsPerBaseUnit();

	if (_settings_game.station.station_size_rating_cargo_amount) {
		normalised_max_waiting_cargo *= 8;
		if (st->station_tiles > 1) normalised_max_waiting_cargo /= st->station_tiles;
	}

	if (normalised_max_waiting_cargo <= 1500) rating += 55;
	if (normalised_max_waiting_cargo <= 1000) rating += 35;
	if (normalised_max_waiting_cargo <= 600) rating += 10;
	if (normalised_max_waiting_cargo <= 300) rating += 20;
	if (normalised_max_waiting_cargo <= 100) rating += 10;

	return rating;
}

int GetStatueRating(const Station *st)
{
	if (!Company::IsValidID(st->owner)) return 0;
	return st->town->statues.Test(st->owner) || IsPeepRatingOutstanding(st->town, st->owner) ? 26 : 0;
}

int GetVehicleAgeRating(const GoodsEntry *ge)
{
	int rating = 0;

	const uint8_t age = ge->last_age;

	if (age < 30) rating += 10;
	if (age < 20) rating += 10;
	if (age < 10) rating += 13;

	return rating;
}

int GetTargetRating(const Station *st, const CargoSpec *cs, const GoodsEntry *ge)
{
	bool skip = false;
	int rating = 0;

	if (_cheats.station_rating.value) {
		rating = 255;
		skip = true;
	} else if (cs->callback_mask.Test(CargoCallbackMask::StationRatingCalc)) {
		int new_grf_rating;

		if (GetNewGrfRating(st, cs, ge, &new_grf_rating)) {
			skip = true;
			rating = new_grf_rating;
		}
	}

	if (!skip) {
		rating += GetSpeedRating(ge);
		rating += GetWaitTimeRating(cs, ge);
		rating += GetWaitingCargoRating(st, cs, ge);
	}

	rating += GetStatueRating(st);
	rating += GetVehicleAgeRating(ge);

	return ClampTo<uint8_t>(rating);
}

static void UpdateStationRating(Station *st)
{
	bool waiting_changed = false;

	byte_inc_sat(&st->time_since_load);
	byte_inc_sat(&st->time_since_unload);

	for (const CargoSpec *cs : CargoSpec::Iterate()) {
		GoodsEntry *ge = &st->goods[cs->Index()];

		/* Slowly increase the rating back to its original level in the case we
		 *  didn't deliver cargo yet to this station. This happens when a bribe
		 *  failed while you didn't moved that cargo yet to a station. */
		if (!ge->HasRating() && ge->rating < INITIAL_STATION_RATING) {
			ge->rating++;
		}

		/* Only change the rating if we are moving this cargo */
		if (ge->HasRating()) {
			byte_inc_sat(&ge->time_since_pickup);

			if (ge->time_since_pickup == 255 && _settings_game.order.selectgoods && _settings_game.station.truncate_cargo) {
				ge->status.Reset(GoodsEntry::State::Rating);
				ge->last_speed = 0;
				TruncateCargo(cs, ge, st);
				waiting_changed = true;
				continue;
			}

			{
				int rating = GetTargetRating(st, cs, ge);

				uint waiting = ge->CargoAvailableCount();
				/* Every amount below counts whole units, so a cargo counted in tenths scales each by ten to keep its mass. */
				const uint units = cs->UnitsPerBaseUnit();

				/* num_dests is at least 1 if there is any cargo as
				 * StationID::Invalid() is also a destination.
				 */
				const uint num_dests = ge->data != nullptr ? (uint)ge->data->cargo.Packets()->MapSize() : 0;

				/* Average amount of cargo per next hop, but prefer solitary stations
				 * with only one or two next hops. They are allowed to have more
				 * cargo waiting per next hop.
				 * When no waiting cargo has a next hop waiting_avg = waiting / 2 as then
				 * StationID::Invalid() is the only destination.
				 */
				const uint waiting_avg = waiting / (num_dests + 1);

				const int old_rating = ge->rating; // old rating

				/* only modify rating in steps of -2, -1, 0, 1 or 2 */
				ge->rating = rating = ClampTo<uint8_t>(old_rating + Clamp(rating - old_rating, -2, 2));

				/* if rating is <= 64 and more than 100 items waiting on average per destination,
				 * remove some random amount of goods from the station */
				if (rating <= 64 && waiting_avg >= 100 * units) {
					int dec = Random() & 0x1F;
					if (waiting_avg < 200 * units) dec &= 7;
					waiting -= (dec + 1) * num_dests * units;
					waiting_changed = true;
				}

				/* if rating is <= 127 and there are any items waiting, maybe remove some goods. */
				if (rating <= 127 && waiting != 0) {
					uint32_t r = Random();
					if (rating <= (int)GB(r, 0, 7)) {
						/* Need to have int, otherwise it will just overflow etc. */
						waiting = std::max((int)waiting - (int)((GB(r, 8, 2) + 1) * num_dests * units), 0);
						waiting_changed = true;
					}
				}

				/* At some point we really must cap the cargo. Previously this
				 * was a strict 4095, but now we'll have a less strict, but
				 * increasingly aggressive truncation of the amount of cargo. */
				static const uint WAITING_CARGO_THRESHOLD  = 1 << 12;
				static const uint WAITING_CARGO_CUT_FACTOR = 1 <<  6;
				static const uint MAX_WAITING_CARGO        = 1 << 15;

				uint normalised_waiting_cargo_threshold = WAITING_CARGO_THRESHOLD * units;
				if (_settings_game.station.station_size_rating_cargo_amount) {
					if (st->station_tiles > 1) normalised_waiting_cargo_threshold *= st->station_tiles;
					normalised_waiting_cargo_threshold /= 8;
				}

				if (waiting > normalised_waiting_cargo_threshold) {
					const uint difference = waiting - normalised_waiting_cargo_threshold;
					waiting -= (difference / WAITING_CARGO_CUT_FACTOR);
					const uint normalised_max_waiting_cargo = normalised_waiting_cargo_threshold * (MAX_WAITING_CARGO / WAITING_CARGO_THRESHOLD);
					waiting = std::min(waiting, normalised_max_waiting_cargo);
					waiting_changed = true;
				}

				/* We can't truncate cargo that's already reserved for loading.
				 * Thus StoredCount() here. */
				if (waiting_changed && waiting < ge->CargoAvailableCount()) {
					/* Feed back the exact own waiting cargo at this station for the
					 * next rating calculation. */
					ge->max_waiting_cargo = 0;
					if (_settings_game.station.truncate_cargo) {
						TruncateCargo(cs, ge, st, ge->CargoAvailableCount() - waiting);
					}
				} else {
					/* If the average number per next hop is low, be more forgiving. */
					ge->max_waiting_cargo = waiting_avg;
				}
			}
		}
	}

	StationID index = st->index;

	if (waiting_changed) {
		SetWindowDirty(WindowClass::StationView, index); // update whole window
	} else {
		SetWindowWidgetDirty(WindowClass::StationView, index, WID_SV_ACCEPT_RATING_LIST); // update only ratings list
	}
}

/**
 * Reroute cargo of type c at station st or in any vehicles unloading there
 * whose next hop is "avoid". Directed cargo replans from this station,
 * towards its destination, else home, else it waits for the next plan.
 * @param st Station to be rerouted at.
 * @param cargo Type of cargo.
 * @param avoid Original next hop of cargo, avoid this.
 */
void RerouteCargo(Station *st, CargoType cargo, StationID avoid)
{
	GoodsEntry &ge = st->goods[cargo];

	/* Reroute cargo in station. */
	if (ge.data != nullptr) ge.data->cargo.Reroute(UINT_MAX, &ge.data->cargo, avoid, &ge, cargo, st->index);

	/* Reroute cargo staged to be transferred. */
	for (Vehicle *v : st->loading_vehicles) {
		for (Vehicle *u = v; u != nullptr; u = u->Next()) {
			if (u->cargo_type != cargo) continue;
			u->cargo.Reroute(UINT_MAX, &u->cargo, avoid, &ge, cargo, st->index);
		}
	}
}

robin_hood::unordered_flat_set<VehicleID> _delete_stale_links_vehicle_cache;

void ClearDeleteStaleLinksVehicleCache()
{
	_delete_stale_links_vehicle_cache.clear();
}

/**
 * Check all next hops of cargo packets in this station for existence of a
 * a valid link they may use to travel on. Reroute any cargo not having a valid
 * link and remove timed out links found like this from the linkgraph. We're
 * not all links here as that is expensive and useless. A link no one is using
 * doesn't hurt either.
 * @param from Station to check.
 */
void DeleteStaleLinks(Station *from)
{
	for (CargoType cargo : EnumRange(NUM_CARGO)) {
		GoodsEntry &ge = from->goods[cargo];
		LinkGraph *lg = LinkGraph::GetIfValid(ge.link_graph);
		if (lg == nullptr) continue;
		lg->MutableIterateEdgesFromNode(ge.node, [&](LinkGraph::EdgeIterationHelper edge_helper) -> LinkGraph::EdgeIterationResult {
			Edge edge = edge_helper.GetEdge();
			NodeID to_id = edge_helper.to_id;

			LinkGraph::EdgeIterationResult result = LinkGraph::EdgeIterationResult::None;

			Station *to = Station::Get((*lg)[to_id].Station());
			assert(to->goods[cargo].node == to_id);
			assert(EconTime::CurDate() >= edge.LastUpdate());
			const EconTime::DateDelta timeout{std::max<int>((LinkGraph::MIN_TIMEOUT_DISTANCE + (DistanceManhattan(from->xy, to->xy) >> 3)) / DayLengthFactor(), 1)};
			if (edge.LastAircraftUpdate() != EconTime::INVALID_DATE && (EconTime::CurDate() - edge.LastAircraftUpdate()) > timeout) {
				edge.ClearAircraft();
			}
			if ((EconTime::CurDate() - edge.LastUpdate()) > timeout) {
				bool updated = false;

				/* Have all vehicles refresh their next hops before deciding to
				 * remove the node. */
				std::vector<Vehicle *> vehicles;
				for (const OrderList *l : OrderList::Iterate()) {
					bool found_from = false;
					bool found_to = false;
					for (const Order *order : l->Orders()) {
						if (!order->IsType(OT_GOTO_STATION) && !order->IsType(OT_IMPLICIT)) continue;
						if (order->GetDestination() == from->index) {
							found_from = true;
							if (found_to) break;
						} else if (order->GetDestination() == to->index) {
							found_to = true;
							if (found_from) break;
						}
					}
					if (!found_to || !found_from) continue;
					vehicles.push_back(l->GetFirstSharedVehicle());
				}

				auto iter = vehicles.begin();
				while (iter != vehicles.end()) {
					Vehicle *v = *iter;

					auto res = _delete_stale_links_vehicle_cache.insert(v->index);
					// Only run LinkRefresher if vehicle was not already in the cache
					if (res.second) {
						/* Do not refresh links of vehicles that have been stopped in depot for a long time. */
						if (!v->IsStoppedInDepot() || (EconTime::CurDate() - v->date_of_last_service) <=
								LinkGraph::STALE_LINK_DEPOT_TIMEOUT) {
							edge_helper.RecordSize();
							LinkRefresher::Run(v, false); // Don't allow merging. Otherwise lg might get deleted.
							if (edge_helper.RefreshIterationIfSizeChanged()) {
								edge = edge_helper.GetEdge();
							}
						}
					}
					if (edge.LastUpdate() == EconTime::CurDate()) {
						updated = true;
						break;
					}

					Vehicle *next_shared = v->NextShared();
					if (next_shared) {
						*iter = next_shared;
						++iter;
					} else {
						iter = vehicles.erase(iter);
					}

					if (iter == vehicles.end()) iter = vehicles.begin();
				}

				if (!updated) {
					/* If it's still considered dead remove it. */
					result = LinkGraph::EdgeIterationResult::EraseEdge;
					MarkRoutesBroken(lg, cargo, from->index, to->index);
					RerouteCargo(from, cargo, to->index);
				}
			} else if (edge.LastUnrestrictedUpdate() != EconTime::INVALID_DATE && (EconTime::CurDate() - edge.LastUnrestrictedUpdate()) > timeout) {
				edge.Restrict();
				RerouteCargo(from, cargo, to->index);
			} else if (edge.LastRestrictedUpdate() != EconTime::INVALID_DATE && (EconTime::CurDate() - edge.LastRestrictedUpdate()) > timeout) {
				edge.Release();
			}

			return result;
		});
		assert(_scaled_tick_counter >= lg->LastCompression());
		if ((_scaled_tick_counter - lg->LastCompression()) > LinkGraph::COMPRESSION_INTERVAL) {
			lg->Compress();
		}
	}
}

/**
 * Increase capacity for a link stat given by station cargo and next hop.
 * @param st Station to get the link stats from.
 * @param cargo Cargo to increase stat for.
 * @param next_station_id Station the consist will be travelling to next.
 * @param capacity Capacity to add to link stat.
 * @param usage Usage to add to link stat.
 * @param time The travel time for the link.
 * @param modes Update modes to be applied.
 */
void IncreaseStats(Station *st, CargoType cargo, StationID next_station_id, uint capacity, uint usage, uint32_t time, EdgeUpdateModes modes)
{
	GoodsEntry &ge1 = st->goods[cargo];
	Station *st2 = Station::Get(next_station_id);
	GoodsEntry &ge2 = st2->goods[cargo];
	LinkGraph *lg = nullptr;
	if (ge1.link_graph == LinkGraphID::Invalid()) {
		if (ge2.link_graph == LinkGraphID::Invalid()) {
			if (LinkGraph::CanAllocateItem()) {
				lg = LinkGraph::Create(cargo);
				LinkGraphSchedule::instance.Queue(lg);
				ge2.link_graph = lg->index;
				ge2.node = lg->AddNode(st2);
			} else {
				Debug(misc, 0, "Can't allocate link graph");
			}
		} else {
			lg = LinkGraph::Get(ge2.link_graph);
		}
		if (lg) {
			ge1.link_graph = lg->index;
			ge1.node = lg->AddNode(st);
		}
	} else if (ge2.link_graph == LinkGraphID::Invalid()) {
		lg = LinkGraph::Get(ge1.link_graph);
		ge2.link_graph = lg->index;
		ge2.node = lg->AddNode(st2);
	} else {
		lg = LinkGraph::Get(ge1.link_graph);
		if (ge1.link_graph != ge2.link_graph) {
			LinkGraph *lg2 = LinkGraph::Get(ge2.link_graph);
			if (lg->Size() < lg2->Size()) {
				LinkGraphSchedule::instance.Dequeue(lg);
				lg2->Merge(lg); // Updates GoodsEntries of lg
				lg = lg2;
			} else {
				LinkGraphSchedule::instance.Dequeue(lg2);
				lg->Merge(lg2); // Updates GoodsEntries of lg2
			}
		}
	}
	if (lg == nullptr) return;
	/* A new node or merge always makes a new edge too. */
	if (lg->UpdateEdge(ge1.node, ge2.node, capacity, usage, time, modes)) LinkGraphSchedule::instance.Prioritise(lg);
}

/* called for every station each tick */
static void StationHandleSmallTick(BaseStation *st)
{
	if (st->facilities.Test(StationFacility::Waypoint) || !st->IsInUse()) return;

	uint8_t b = st->delete_ctr + 1;
	if (b >= STATION_RATING_TICKS) b = 0;
	st->delete_ctr = b;

	if (b == 0) UpdateStationRating(Station::From(st));
}

void UpdateAllStationRatings()
{
	for (Station *st : Station::Iterate()) {
		if (!st->IsInUse()) continue;
		UpdateStationRating(st);
	}
}

void OnTick_Station()
{
	if (_game_mode == GameMode::Editor) return;

	ClearDeleteStaleLinksVehicleCache();

	for (BaseStation *st : BaseStation::Iterate()) {
		StationHandleSmallTick(st);

		/* Clean up the link graph about once a week. */
		if (Station::IsExpected(st) && (_tick_counter + st->index) % STATION_LINKGRAPH_TICKS == 0) {
			DeleteStaleLinks(Station::From(st));
		};

		/* Run STATION_ACCEPTANCE_TICKS = 250 tick interval trigger for station animation.
		 * Station index is included so that triggers are not all done
		 * at the same time. */
		if ((_tick_counter + st->index) % STATION_ACCEPTANCE_TICKS == 0) {
			/* Stop processing this station if it was deleted */
			if (!StationHandleBigTick(st)) continue;
			TriggerStationAnimation(st, st->xy, StationAnimationTrigger::AcceptanceTick);
			TriggerRoadStopAnimation(st, st->xy, StationAnimationTrigger::AcceptanceTick);
			if (Station::IsExpected(st)) TriggerAirportAnimation(Station::From(st), AirportAnimationTrigger::AcceptanceTick);
		}
	}
}

/** Daily loop for stations. */
void StationDailyLoop()
{
	// Only record cargo history every second day.
	if (EconTime::CurDate().base() % 2 != 0) {
		for (Station *st : Station::Iterate()) {
			st->UpdateCargoHistory();
		}
		InvalidateWindowClassesData(WindowClass::StationCargoGraph);
	}
}

/** Monthly loop for stations. */
void StationMonthlyLoop()
{
	for (Station *st : Station::Iterate()) {
		for (GoodsEntry &ge : st->goods) {
			ge.status.Set(GoodsEntry::State::LastMonth, ge.status.Test(GoodsEntry::State::CurrentMonth));
			ge.status.Reset(GoodsEntry::State::CurrentMonth);
		}
		if (_settings_client.news_display.cargo_flow > 0 && st->owner == _local_company) st->CheckCargoOverflow();
	}
}


void ModifyStationRatingAround(TileIndex tile, Owner owner, int amount, uint radius)
{
	ForAllStationsRadius(tile, radius, [&](Station *st) {
		if (st->owner == owner && DistanceManhattan(tile, st->xy) <= radius) {
			for (GoodsEntry &ge : st->goods) {
				if (ge.status.Any()) {
					ge.rating = ClampTo<uint8_t>(ge.rating + amount);
				}
			}
		}
	});
}

static void NoteNewStationCargo(Station *st, CargoType cargo, uint amount);

static uint UpdateStationWaiting(Station *st, CargoType cargo, uint amount, Source source, bool paced)
{
	/* We can't allocate a CargoPacket? Then don't do anything
	 * at all; i.e. just discard the incoming cargo. */
	if (!CargoPacket::CanAllocateItem()) return 0;

	GoodsEntry &ge = st->goods[cargo];
	amount += ge.amount_fract;
	ge.amount_fract = GB(amount, 0, 8);

	amount >>= 8;
	/* No new "real" cargo item yet. */
	if (amount == 0) return 0;

	CargoPacket *packet = CargoPacket::Create(st->index, amount, source);
	RouteFinder finder(&ge, cargo, st->index);
	const StationID next = finder.Pick(packet, false);
	GoodsEntryData &ged = ge.CreateData();
	/* Append can merge the packet into another and delete it. */
	const bool directed = packet->HasDestination();
	ged.cargo.Append(packet, next);
	if (paced) ged.arrivals.Add(next, amount, directed);
	NoteNewStationCargo(st, cargo, amount);
	return amount;
}

/**
 * Update a station's link graph node, rating and animations for cargo that just appeared there.
 * @param st The station.
 * @param cargo Type of the new cargo.
 * @param amount Amount of new cargo.
 */
static void NoteNewStationCargo(Station *st, CargoType cargo, uint amount)
{
	GoodsEntry &ge = st->goods[cargo];
	LinkGraph *lg = nullptr;
	if (ge.link_graph == LinkGraphID::Invalid()) {
		if (LinkGraph::CanAllocateItem()) {
			lg = LinkGraph::Create(cargo);
			LinkGraphSchedule::instance.Queue(lg);
			ge.link_graph = lg->index;
			ge.node = lg->AddNode(st);
		} else {
			Debug(misc, 0, "Can't allocate link graph");
		}
	} else {
		lg = LinkGraph::Get(ge.link_graph);
	}
	if (lg != nullptr) (*lg)[ge.node].UpdateSupply(amount);

	if (!ge.HasRating()) {
		InvalidateWindowData(WindowClass::StationList, st->owner);
		ge.status.Set(GoodsEntry::State::Rating);
	}

	TriggerStationRandomisation(st, st->xy, StationRandomTrigger::NewCargo, cargo);
	TriggerStationAnimation(st, st->xy, StationAnimationTrigger::NewCargo, cargo);
	TriggerAirportAnimation(st, AirportAnimationTrigger::NewCargo, cargo);
	TriggerRoadStopRandomisation(st, st->xy, StationRandomTrigger::NewCargo, cargo);
	TriggerRoadStopAnimation(st, st->xy, StationAnimationTrigger::NewCargo, cargo);

	SetWindowDirty(WindowClass::StationView, st->index);
	st->MarkTilesDirty(true);
}

/**
 * Put peeps on a station as passengers bound for a destination along one of the station's own routes.
 * @param st The station the peeps board at.
 * @param cargo Type of the cargo peeps ride as.
 * @param count Number of peeps.
 * @param trip Ledger key the packet carries.
 * @param source Source of the cargo, for subsidies.
 * @return Whether the peeps are waiting at the station now.
 */
bool AddPeepPassengers(Station *st, CargoType cargo, uint count, PeepTrip trip, Source source)
{
	if (!CargoPacket::CanAllocateItem()) return false;

	GoodsEntry &ge = st->goods[cargo];
	CargoPacket *packet = CargoPacket::Create(st->index, count, source);
	packet->SetPeepTrip(trip);
	RouteFinder finder(&ge, cargo, st->index);
	const StationID next = finder.Find(packet, trip.to, {}, false);
	if (next == StationID::Invalid()) {
		delete packet;
		return false;
	}
	GoodsEntryData &ged = ge.CreateData();
	ged.cargo.Append(packet, next);
	ged.arrivals.Add(next, count, true);
	NoteNewStationCargo(st, cargo, count);
	return true;
}

static bool IsUniqueStationName(std::string_view name)
{
	for (const Station *st : Station::Iterate()) {
		if (!st->name.empty() && st->name == name) return false;
	}

	return true;
}

/**
 * Rename a station
 * @param flags operation to perform
 * @param station_id station ID that is to be renamed
 * @param generate whether to generate a new default name, if resetting name
 * @param text the new name or an empty string when resetting to the default
 * @return the cost of this operation or an error
 */
CommandCost CmdRenameStation(DoCommandFlags flags, StationID station_id, bool generate, const std::string &text)
{
	Station *st = Station::GetIfValid(station_id);
	if (st == nullptr) return CMD_ERROR;

	CommandCost ret = CheckOwnership(st->owner);
	if (ret.Failed()) return ret;

	bool reset = text.empty();

	if (!reset) {
		if (Utf8StringLength(text) >= MAX_LENGTH_STATION_NAME_CHARS) return CMD_ERROR;
		if (!IsUniqueStationName(text)) return CommandCost(STR_ERROR_NAME_MUST_BE_UNIQUE);
	}

	if (flags.Test(DoCommandFlag::Execute)) {
		st->cached_name.clear();
		if (reset) {
			st->name.clear();
			if (generate && st->industry == nullptr) {
				const StationNaming name_class = StationNamingOf(st);
				Random(); // Advance random seed each time this is called
				st->string_id = GenerateStationName(st, StationNamingArea(st, name_class), name_class, true);
			}
		} else {
			st->name = text;
		}

		st->UpdateVirtCoord();
		InvalidateWindowData(WindowClass::StationList, st->owner, 1);
		MarkWholeScreenDirty(); // Line names hold station names.
	}

	return CommandCost();
}

/**
 * Name a station by a word picked in the rename box, so its name stays generated: shown in the world's language, with
 * a stop's short map sign. The word must still fit the station and be free in its town, since the map can change while
 * the box is open.
 * @param flags type of operation
 * @param station_id id of the station
 * @param word the generated name's string
 * @param district the district name, for #STR_SV_STNAME_DISTRICT
 * @param neighbour the town the road leads to, for #STR_SV_STNAME_ROAD
 * @return the cost of this operation or an error
 */
CommandCost CmdSetStationWord(DoCommandFlags flags, StationID station_id, StringID word, uint8_t district, TownID neighbour)
{
	Station *st = Station::GetIfValid(station_id);
	if (st == nullptr) return CMD_ERROR;

	CommandCost ret = CheckOwnership(st->owner);
	if (ret.Failed()) return ret;

	if (st->industry != nullptr) return CommandCost(STR_ERROR_STATION_ATTACHED_TO_INDUSTRY);

	const StationWordIdea wanted{.word = word, .district = district, .neighbour = neighbour};
	const std::vector<StationWordIdea> ideas = ListStationWordIdeas(st);
	const auto idea = std::ranges::find_if(ideas, [&](const StationWordIdea &fit) { return fit.SameWord(wanted); });
	if (idea == ideas.end()) return CommandCost(STR_ERROR_STATION_WORD_DOES_NOT_FIT);
	if (!idea->free) return CommandCost(STR_ERROR_STATION_WORD_TAKEN);

	if (flags.Test(DoCommandFlag::Execute)) {
		st->name.clear();
		st->cached_name.clear();
		st->indtype = IT_INVALID;
		st->extra_name_index = UINT16_MAX;
		st->string_id = word;
		st->name_district = district;
		st->name_neighbour = neighbour;
		st->UpdateVirtCoord();
		InvalidateWindowData(WindowClass::StationList, st->owner, 1);
		MarkWholeScreenDirty(); // Line names hold station names.
	}

	return CommandCost();
}

/**
 * Move a station name.
 * @param flags type of operation
 * @param station_id id of the station
 * @param tile to move the station name to
 * @return the cost of this operation or an error and the station ID
 */
CommandCost CmdMoveStationName(DoCommandFlags flags, StationID station_id, TileIndex tile)
{
	Station *st = Station::GetIfValid(station_id);
	if (st == nullptr) return CMD_ERROR;

	if (st->owner != OWNER_NONE) {
		CommandCost ret = CheckOwnership(st->owner);
		if (ret.Failed()) return ret;
	}

	const StationRect *r = &st->rect;
	if (!r->PtInExtendedRect(TileX(tile), TileY(tile))) {
		return CommandCost(STR_ERROR_SITE_UNSUITABLE);
	}

	bool other_station = false;
	/* Check if the tile is the base tile of another station */
	ForAllStationsRadius(tile, 0, [&](BaseStation *s) {
		if (s != nullptr) {
			if (s != st && s->xy == tile) other_station = true;
		}
	});
	if (other_station) return CommandCost(STR_ERROR_SITE_UNSUITABLE);

	if (flags.Test(DoCommandFlag::Execute)) {
		st->MoveSign(tile);

		st->UpdateVirtCoord();
	}
	return CommandCost();
}

/**
* Callback function that is called after a name is moved
* @param result of the operation
* @param station_id ID of the changed station
*/
void CcMoveStationName(const CommandCost &result, StationID station_id, TileIndex tile)
{
	{
		if (result.Failed()) return;

		ResetObjectToPlace();
		Station *st = Station::Get(station_id);
		SetViewportStationRect(st, false);
	}
}

/**
 * Exchange station names
 * @param flags operation to perform
 * @param station_id1 station ID to exchange name with
 * @param station_id2 station ID to exchange name with
 * @return the cost of this operation or an error
 */
CommandCost CmdExchangeStationNames(DoCommandFlags flags, StationID station_id1, StationID station_id2)
{
	Station *st = Station::GetIfValid(station_id1);
	if (st == nullptr) return CMD_ERROR;

	CommandCost ret = CheckOwnership(st->owner);
	if (ret.Failed()) return ret;

	if (st->industry != nullptr) return CommandCost(STR_ERROR_STATION_ATTACHED_TO_INDUSTRY);

	Station *st2 = Station::GetIfValid(station_id2);
	if (st2 == nullptr) return CMD_ERROR;

	ret = CheckOwnership(st2->owner);
	if (ret.Failed()) return ret;

	if (st2->industry != nullptr) return CommandCost(STR_ERROR_STATION_ATTACHED_TO_INDUSTRY);

	if (st->town != st2->town) return CommandCost(STR_ERROR_STATIONS_NOT_IN_SAME_TOWN);

	if (flags.Test(DoCommandFlag::Execute)) {
		st->cached_name.clear();
		st2->cached_name.clear();
		std::swap(st->name, st2->name);
		std::swap(st->string_id, st2->string_id);
		std::swap(st->indtype, st2->indtype);
		std::swap(st->extra_name_index, st2->extra_name_index);
		std::swap(st->name_district, st2->name_district);
		std::swap(st->name_neighbour, st2->name_neighbour);
		st->UpdateVirtCoord();
		st2->UpdateVirtCoord();
		InvalidateWindowData(WindowClass::StationList, st->owner, 1);
	}

	return CommandCost();
}

/**
 * Change whether a cargo may be supplied to a station
 * @param flags operation to perform
 * @param station_id station ID
 * @param cargo cargo ID
 * @param allow whether to allow supply
 * @return the cost of this operation or an error
 */
CommandCost CmdSetStationCargoAllowedSupply(DoCommandFlags flags, StationID station_id, CargoType cargo, bool allow)
{
	Station *st = Station::GetIfValid(station_id);
	if (st == nullptr) return CMD_ERROR;

	CommandCost ret = CheckOwnership(st->owner);
	if (ret.Failed()) return ret;

	if (cargo >= NUM_CARGO) return CMD_ERROR;

	if (flags.Test(DoCommandFlag::Execute)) {
		GoodsEntry &ge = st->goods[cargo];
		ge.status.Set(GoodsEntry::State::NoCargoSupply, !allow);
		InvalidateWindowData(WindowClass::StationView, st->index, -1);
	}

	return CommandCost();
}

static void AddNearbyStationsByCatchment(TileIndex tile, StationList &stations, StationList &nearby)
{
	for (Station *st : nearby) {
		if (st->TileIsInCatchment(tile)) stations.insert(st);
	}
}

/**
 * Run a tile loop to find stations around a tile, on demand. Cache the result for further requests
 * @return pointer to a StationList containing all stations found
 */
const StationList &StationFinder::GetStations()
{
	if (this->tile != INVALID_TILE) {
		if (IsTileType(this->tile, TileType::House)) {
			/* Town nearby stations need to be filtered per tile. */
			assert(this->w == 1 && this->h == 1);
			AddNearbyStationsByCatchment(this->tile, this->stations, Town::GetByTile(this->tile)->stations_near);
		} else {
			ForAllStationsAroundTiles(*this, [this](Station *st, TileIndex) {
				this->stations.insert(st);
				return true;
			});
		}
		this->tile = INVALID_TILE;
	}
	return this->stations;
}


static bool CanMoveGoodsToStation(const Station *st, CargoType cargo)
{
	/* Is the station reserved exclusively for somebody else? */
	if (st->owner != OWNER_NONE && st->town->exclusive_counter > 0 && st->town->exclusivity != st->owner) return false;

	/* Lowest possible rating, better not to give cargo anymore. */
	if (st->goods[cargo].rating == 0) return false;

	if (!st->goods[cargo].IsSupplyAllowed()) return false;

	/* Selectively servicing stations, and not this one. */
	if (_settings_game.order.selectgoods && !st->goods[cargo].HasVehicleEverTriedLoading()) return false;

	if (IsCargoInClass(cargo, CargoClass::Passengers)) {
		/* Passengers are never served by just a truck stop. */
		if (st->facilities == StationFacility::TruckStop) return false;
	} else {
		/* Non-passengers are never served by just a bus stop. */
		if (st->facilities == StationFacility::BusStop) return false;
	}
	return true;
}

/** Whether @p st takes in @p cargo from @p source. An industry's cargo enters only where its supplier side is on (DESIGN.md Freight reach of a stop). */
bool StationTakesGoods(const Station *st, CargoType cargo, Owner exclusivity, Source source)
{
	/* Cargo from no known industry, as test commands put down, has no supplier side to check. */
	const Industry *industry = source.type == SourceType::Industry ? Industry::GetIfValid(source.ToIndustryID()) : nullptr;
	if (industry != nullptr && !IndustryFeedsStation(industry, cargo, st)) return false;
	return (exclusivity == INVALID_OWNER || exclusivity == st->owner) && CanMoveGoodsToStation(st, cargo);
}

bool AnyStationTakesGoods(CargoType cargo, const StationList &all_stations, Owner exclusivity, Source source)
{
	return std::ranges::any_of(all_stations, [&](const Station *st) { return StationTakesGoods(st, cargo, exclusivity, source); });
}

uint MoveGoodsToStation(CargoType cargo, uint amount, Source source, const StationList &all_stations, Owner exclusivity, bool paced)
{
	/* Return if nothing to do. Also the rounding below fails for 0. */
	if (all_stations.empty()) return 0;
	if (amount == 0) return 0;

	Station *first_station = nullptr;
	typedef std::pair<Station *, uint> StationInfo;
	std::vector<StationInfo> used_stations;

	for (Station *st : all_stations) {
		if (!StationTakesGoods(st, cargo, exclusivity, source)) continue;

		/* Avoid allocating a vector if there is only one station to significantly
		 * improve performance in this common case. */
		if (first_station == nullptr) {
			first_station = st;
			continue;
		}
		if (used_stations.empty()) {
			used_stations.reserve(2);
			used_stations.emplace_back(first_station, 0);
		}
		used_stations.emplace_back(st, 0);
	}

	/* no stations around at all? */
	if (first_station == nullptr) return 0;

	/* An industry sends all it makes, and ratings only split it between stops (DESIGN.md Freight flow pace). */
	const bool whole = source.type == SourceType::Industry;
	if (used_stations.empty()) {
		/* only one station around */
		amount *= whole ? 256 : first_station->goods[cargo].rating + 1;
		return UpdateStationWaiting(first_station, cargo, amount, source, paced);
	}

	TypedIndexContainer<std::array<uint32_t, OWNER_END.base()>, Owner> company_best = {};  // best rating for each company, including OWNER_NONE
	TypedIndexContainer<std::array<uint32_t, OWNER_END.base()>, Owner> company_sum = {};   // sum of ratings for each company
	uint best_rating = 0;
	uint best_sum = 0;  // sum of best ratings for each company

	for (auto &p : used_stations) {
		auto owner = p.first->owner;
		auto rating = p.first->goods[cargo].rating;
		if (rating > company_best[owner]) {
			best_sum += rating - company_best[owner];  // it's usually faster than iterating companies later
			company_best[owner] = rating;
			if (rating > best_rating) best_rating = rating;
		}
		company_sum[owner] += rating;
	}

	/* From now we'll calculate with fractional cargo amounts.
	 * First determine how much cargo we really have. */
	amount *= whole ? 256 : best_rating + 1;

	uint moving = 0;
	for (auto &p : used_stations) {
		Owner owner = p.first->owner;
		/* Multiply the amount by (company best / sum of best for each company) to get cargo allocated to a company
		 * and by (station rating / sum of ratings in a company) to get the result for a single station. */
		p.second = ((uint64_t) amount) * ((uint64_t) company_best[owner]) * ((uint64_t) p.first->goods[cargo].rating) / (best_sum * company_sum[owner]);
		moving += p.second;
	}

	/* If there is some cargo left due to rounding issues distribute it among the best rated stations. */
	if (amount > moving) {
		std::stable_sort(used_stations.begin(), used_stations.end(), [cargo](const StationInfo &a, const StationInfo &b) {
			return b.first->goods[cargo].rating < a.first->goods[cargo].rating;
		});

		uint to_deliver = amount - moving;
		uint step_size = CeilDivT<uint>(to_deliver, (uint)used_stations.size());
		for (uint i = 0; i < used_stations.size() && to_deliver > 0; i++) {
			uint delivery = std::min<uint>(to_deliver, step_size);
			used_stations[i].second += delivery;
			to_deliver -= delivery;
		}
	}

	uint moved = 0;
	for (auto &p : used_stations) {
		moved += UpdateStationWaiting(p.first, cargo, p.second, source, paced);
	}

	return moved;
}

void UpdateStationDockingTiles(Station *st)
{
	InvalidateShipBerthGaps();
	st->docking_station.Clear();
	st->docking_tiles.clear();

	/* For neutral stations, start with the industry area instead of dock area */
	const TileArea *area = st->industry != nullptr ? &st->industry->location : &st->ship_station;

	if (area->tile == INVALID_TILE) return;

	int x = TileX(area->tile);
	int y = TileY(area->tile);

	/* Expand the area by a tile on each side while
	 * making sure that we remain inside the map. */
	int x2 = std::min<int>(x + area->w + 1, Map::SizeX());
	int x1 = std::max<int>(x - 1, 0);

	int y2 = std::min<int>(y + area->h + 1, Map::SizeY());
	int y1 = std::max<int>(y - 1, 0);

	TileArea ta(TileXY(x1, y1), TileXY(x2 - 1, y2 - 1));
	for (TileIndex tile : ta) {
		if (IsValidTile(tile) && IsPossibleDockingTile(tile)) CheckForDockingTile(tile);
	}
}

void BuildOilRig(TileIndex tile)
{
	if (!Station::CanAllocateItem()) {
		Debug(misc, 0, "Can't allocate station for oilrig at 0x{:X}, reverting to oilrig only", tile);
		return;
	}

	Station *st = Station::Create(tile);
	_station_kdtree.Insert(st->index);
	st->town = ClosestTownFromTile(tile, UINT_MAX);

	st->string_id = GenerateStationName(st, TileArea(tile, 1, 1), StationNaming::Oilrig);

	assert_tile(IsTileType(tile, TileType::Industry), tile);
	/* Mark industry as associated both ways */
	st->industry = Industry::GetByTile(tile);
	st->industry->neutral_station = st;
	DeleteAnimatedTile(tile);
	MakeOilrig(tile, st->index, GetWaterClass(tile));

	st->owner = OWNER_NONE;
	st->airport.type = AT_OILRIG;
	st->airport.rotation = Direction::N;
	st->airport.Add(tile);
	st->ship_station.Add(tile);
	st->facilities = {StationFacility::Airport, StationFacility::Dock};
	st->build_date = CalTime::CurDate();
	UpdateStationDockingTiles(st);

	st->rect.BeforeAddTile(tile, StationRect::ADD_FORCE);

	st->UpdateVirtCoord();

	/* An industry tile has now been replaced with a station tile, this may change the overlap between station catchments and industry tiles.
	 * Recalculate the station catchment for all stations currently in the industry's nearby list.
	 * Clear the industry's station nearby list first because Station::RecomputeCatchment cannot remove nearby industries in this case. */
	if (_settings_game.station.serve_neutral_industries) {
		StationList nearby = std::move(st->industry->stations_near);
		st->industry->stations_near.clear();
		for (Station *st_near : nearby) {
			st_near->RecomputeCatchment(true);
			UpdateStationAcceptance(st_near, true);
		}
	}

	st->RecomputeCatchment();
	UpdateStationAcceptance(st, false);
	ZoningMarkDirtyStationCoverageArea(st);
}

void DeleteOilRig(TileIndex tile)
{
	Station *st = Station::GetByTile(tile);
	ZoningMarkDirtyStationCoverageArea(st);

	MakeWaterKeepingClass(tile, OWNER_NONE);

	/* The oil rig station is not supposed to be shared with anything else */
	[[maybe_unused]] static constexpr StationFacilities expected_facility{StationFacility::Airport, StationFacility::Dock};
	assert(st->facilities == expected_facility && st->airport.type == AT_OILRIG);
	if (st->industry != nullptr && st->industry->neutral_station == st) {
		/* Don't leave dangling neutral station pointer */
		st->industry->neutral_station = nullptr;
	}
	delete st;
}

/** @copydoc ChangeTileOwnerProc */
static void ChangeTileOwner_Station(TileIndex tile, Owner old_owner, Owner new_owner)
{
	if (IsAnyRoadStopTile(tile)) {
		for (RoadTramType rtt : ROADTRAMTYPES_ALL) {
			/* Update all roadtypes, no matter if they are present */
			if (GetRoadOwner(tile, rtt) == old_owner) {
				RoadType rt = GetRoadType(tile, rtt);
				if (rt != INVALID_ROADTYPE) {
					/* A drive-through road-stop has always two road bits. No need to dirty windows here, we'll redraw the whole screen anyway. */
					Company::Get(old_owner)->infrastructure.road[rt] -= 2;
					if (new_owner != INVALID_OWNER) Company::Get(new_owner)->infrastructure.road[rt] += 2;
				}
				SetRoadOwner(tile, rtt, new_owner == INVALID_OWNER ? OWNER_NONE : new_owner);
			}
		}
	}

	if (!IsTileOwner(tile, old_owner)) return;

	if (new_owner != INVALID_OWNER) {
		/* Update company infrastructure counts. Only do it here
		 * if the new owner is valid as otherwise the clear
		 * command will do it for us. No need to dirty windows
		 * here, we'll redraw the whole screen anyway.*/
		Company *old_company = Company::Get(old_owner);
		Company *new_company = Company::Get(new_owner);

		/* Update counts for underlying infrastructure. */
		switch (GetStationType(tile)) {
			case StationType::Rail:
			case StationType::RailWaypoint:
				if (!IsStationTileBlocked(tile)) {
					old_company->infrastructure.rail[GetRailType(tile)]--;
					new_company->infrastructure.rail[GetRailType(tile)]++;
				}
				break;

			case StationType::Bus:
			case StationType::Truck:
			case StationType::RoadWaypoint:
				/* Road stops were already handled above. */
				break;

			case StationType::Buoy:
			case StationType::Dock:
				if (GetWaterClass(tile) == WaterClass::Canal) {
					old_company->infrastructure.water--;
					new_company->infrastructure.water++;
				}
				break;

			default:
				break;
		}

		/* Update station tile count. */
		if (!IsBuoy(tile) && !IsAirport(tile)) {
			old_company->infrastructure.station--;
			new_company->infrastructure.station++;
		}

		/* for buoys, owner of tile is owner of water, st->owner == OWNER_NONE */
		SetTileOwner(tile, new_owner);
		InvalidateWindowClassesData(WindowClass::StationList, 0);
	} else {
		if (IsDriveThroughStopTile(tile)) {
			/* Remove the drive-through road stop */
			if (IsRoadWaypoint(tile)) {
				Command<Commands::RemoveFromRoadWaypoint>::Do({DoCommandFlag::Execute, DoCommandFlag::Bankrupt}, tile, tile);
			} else {
				Command<Commands::RemoveRoadStop>::Do({DoCommandFlag::Execute, DoCommandFlag::Bankrupt}, tile, 1, 1, (GetStationType(tile) == StationType::Truck) ? RoadStopType::Truck : RoadStopType::Bus, false);
			}
			assert_tile(IsTileType(tile, TileType::Road), tile);
			/* Change owner of tile and all roadtypes */
			ChangeTileOwner(tile, old_owner, new_owner);
		} else {
			Command<Commands::LandscapeClear>::Do({DoCommandFlag::Execute, DoCommandFlag::Bankrupt}, tile);
			/* Set tile owner of water under (now removed) buoy and dock to OWNER_NONE.
			 * Update owner of buoy if it was not removed (was in orders).
			 * Do not update when owned by OWNER_WATER (sea and rivers). */
			if ((IsTileType(tile, TileType::Water) || IsBuoyTile(tile)) && IsTileOwner(tile, old_owner)) SetTileOwner(tile, OWNER_NONE);
		}
	}
}

/**
 * Check if a drive-through road stop tile can be cleared.
 * Road stops built on town-owned roads check the conditions
 * that would allow clearing of the original road.
 * @param tile The road stop tile to check.
 * @param flags Command flags.
 * @return A succeeded command if the road can be removed, a failed command with the relevant error message otherwise.
 */
static CommandCost CanRemoveRoadWithStop(TileIndex tile, DoCommandFlags flags)
{
	/* Water flooding can always clear road stops. */
	if (_current_company == OWNER_WATER) return CommandCost();

	CommandCost ret;

	if (GetRoadTypeTram(tile) != INVALID_ROADTYPE) {
		Owner tram_owner = GetRoadOwner(tile, RoadTramType::Tram);
		if (tram_owner != OWNER_NONE) {
			ret = CheckOwnership(tram_owner);
			if (ret.Failed()) return ret;
		}
	}

	if (GetRoadTypeRoad(tile) != INVALID_ROADTYPE) {
		Owner road_owner = GetRoadOwner(tile, RoadTramType::Road);
		if (road_owner == OWNER_TOWN) {
			ret = CheckAllowRemoveRoad(tile, GetAnyRoadBits(tile, RoadTramType::Road), OWNER_TOWN, RoadTramType::Road, flags);
			if (ret.Failed()) return ret;
		} else if (road_owner != OWNER_NONE) {
			ret = CheckOwnership(road_owner);
			if (ret.Failed()) return ret;
		}
	}

	return CommandCost();
}

static CommandCost RemoveRoadStopAndUpdateRoadCachedOneWayState(TileIndex tile, DoCommandFlags flags)
{
	CommandCost cost = RemoveRoadStop(tile, flags);
	if ((flags.Test(DoCommandFlag::Execute)) && cost.Succeeded()) {
		UpdateRoadCachedOneWayStatesAroundTile(tile);
		HalfPieceNeighboursChanged(tile);
	}
	return cost;
}

/** @copydoc ClearTileProc */
CommandCost ClearTile_Station(TileIndex tile, DoCommandFlags flags)
{
	if (flags.Test(DoCommandFlag::Auto)) {
		switch (GetStationType(tile)) {
			default: break;
			case StationType::Rail:         return CommandCost(STR_ERROR_MUST_DEMOLISH_RAILROAD);
			case StationType::RailWaypoint: return CommandCost(STR_ERROR_BUILDING_MUST_BE_DEMOLISHED);
			case StationType::RoadWaypoint: return CommandCost(STR_ERROR_BUILDING_MUST_BE_DEMOLISHED);
			case StationType::Airport:      return CommandCost(STR_ERROR_MUST_DEMOLISH_AIRPORT_FIRST);
			case StationType::Truck:        return CommandCost(HasTileRoadType(tile, RoadTramType::Tram) ? STR_ERROR_MUST_DEMOLISH_CARGO_TRAM_STATION_FIRST : STR_ERROR_MUST_DEMOLISH_TRUCK_STATION_FIRST);
			case StationType::Bus:          return CommandCost(HasTileRoadType(tile, RoadTramType::Tram) ? STR_ERROR_MUST_DEMOLISH_PASSENGER_TRAM_STATION_FIRST : STR_ERROR_MUST_DEMOLISH_BUS_STATION_FIRST);
			case StationType::Buoy:         return CommandCost(STR_ERROR_BUOY_IN_THE_WAY);
			case StationType::Dock:         return CommandCost(STR_ERROR_MUST_DEMOLISH_DOCK_FIRST);

			case StationType::Oilrig:
				return CommandCostWithParam(STR_ERROR_GENERIC_OBJECT_IN_THE_WAY, STR_INDUSTRY_NAME_OIL_RIG);
		}
	}

	switch (GetStationType(tile)) {
		case StationType::Rail:         return RemoveRailStation(tile, flags);
		case StationType::RailWaypoint: return RemoveRailWaypoint(tile, flags);
		case StationType::Airport:      return IsModularAirportTile(tile) ? RemoveModularAirportPiece(tile, flags) : RemoveAirport(tile, flags);

		case StationType::Truck:
		case StationType::Bus:
			if (IsDriveThroughStopTile(tile)) {
				CommandCost remove_road = CanRemoveRoadWithStop(tile, flags);
				if (remove_road.Failed()) return remove_road;
				if (!flags.Test(DoCommandFlag::Bankrupt) && _current_company != OWNER_WATER) {
					CommandCost owned = CheckOwnership(Station::GetByTile(tile)->owner);
					if (owned.Failed()) return owned;
					const StringID light_error = DriveThroughStopsRemoveLightError({tile}, {{INVALID_ROADTYPE, INVALID_ROADTYPE}});
					if (light_error != INVALID_STRING_ID) return CommandCost(light_error);
				}
			}
			return RemoveRoadStopAndUpdateRoadCachedOneWayState(tile, flags);

		case StationType::Buoy:     return RemoveBuoy(tile, flags);
		case StationType::Dock:     return RemoveDock(tile, flags);

		case StationType::RoadWaypoint:
			if (IsDriveThroughStopTile(tile)) {
				CommandCost remove_road = CanRemoveRoadWithStop(tile, flags);
				if (remove_road.Failed()) return remove_road;
			}
			return RemoveRoadStopAndUpdateRoadCachedOneWayState(tile, flags);

		default:
			break;
	}

	return CMD_ERROR;
}

/** @copydoc TerraformTileProc */
static CommandCost TerraformTile_Station(TileIndex tile, DoCommandFlags flags, int z_new, Slope tileh_new)
{
	if (_settings_game.construction.build_on_slopes && AutoslopeEnabled()) {
		/* TODO: If you implement newgrf callback 149 'land slope check', you have to decide what to do with it here.
		 *       TTDP does not call it.
		 */
		if (GetTileMaxZ(tile) == z_new + GetSlopeMaxZ(tileh_new)) {
			switch (GetStationType(tile)) {
				case StationType::RailWaypoint:
				case StationType::Rail: {
					if (!AutoslopeCheckForAxis(tile, z_new, tileh_new, GetRailStationAxis(tile))) break;
					return CommandCost(ExpensesType::Construction, _price[Price::BuildFoundation]);
				}

				case StationType::Airport:
					return CommandCost(ExpensesType::Construction, _price[Price::BuildFoundation]);

				case StationType::Truck:
				case StationType::Bus:
				case StationType::RoadWaypoint: {
					if (IsDriveThroughStopTile(tile)) {
						if (!AutoslopeCheckForAxis(tile, z_new, tileh_new, GetDriveThroughStopAxis(tile))) break;
					} else {
						if (!AutoslopeCheckForEntranceEdge(tile, z_new, tileh_new, GetBayRoadStopDir(tile))) break;
					}
					return CommandCost(ExpensesType::Construction, _price[Price::BuildFoundation]);
				}

				default: break;
			}
		}
	}
	return Command<Commands::LandscapeClear>::Do(flags, tile);
}

FlowStat::iterator FlowStat::erase_item(FlowStat::iterator iter, uint flow_reduction)
{
	assert(!this->empty());
	const uint offset = iter - this->begin();
	const iterator last = this->end() - 1;
	for (; iter < last; ++iter) {
		*iter = { (iter + 1)->first - flow_reduction, (iter + 1)->second };
	}
	--this->count;
	if (this->count == 2) {
		// transition from external to internal storage
		ShareEntry *ptr = this->storage.ptr_shares.buffer;
		this->storage.inline_shares[0] = ptr[0];
		this->storage.inline_shares[1] = ptr[1];
		free(ptr);
	}
	return this->begin() + offset;
}

/**
 * Get flow for a station.
 * @param st Station to get flow for.
 * @return Flow for st.
 */
uint FlowStat::GetShare(StationID st) const
{
	uint32_t prev = 0;
	for (const_iterator it = this->begin(); it != this->end(); ++it) {
		if (it->second == st) {
			return it->first - prev;
		} else {
			prev = it->first;
		}
	}
	return 0;
}

/**
 * Get a station a package can be routed to, but exclude the given ones.
 * @param excluded StationID not to be selected.
 * @param excluded2 Another StationID not to be selected.
 * @return A station ID from the shares map.
 */
StationID FlowStat::GetVia(StationID excluded, StationID excluded2) const
{
	if (this->unrestricted == 0) return StationID::Invalid();
	assert(!this->empty());
	const_iterator it = std::upper_bound(this->data(), this->data() + this->count, RandomRange(this->unrestricted));
	assert(it != this->end() && it->first <= this->unrestricted);
	if (it->second != excluded && it->second != excluded2) return it->second;

	/* We've hit one of the excluded stations.
	 * Draw another share, from outside its range. */

	uint end = it->first;
	uint begin = (it == this->begin() ? 0 : (--it)->first);
	uint interval = end - begin;
	if (interval >= this->unrestricted) return StationID::Invalid(); // Only one station in the map.
	uint new_max = this->unrestricted - interval;
	uint rand = RandomRange(new_max);
	const_iterator it2 = (rand < begin) ? this->upper_bound(rand) :
			this->upper_bound(rand + interval);
	assert(it2 != this->end() && it2->first <= this->unrestricted);
	if (it2->second != excluded && it2->second != excluded2) return it2->second;

	/* We've hit the second excluded station.
	 * Same as before, only a bit more complicated. */

	uint end2 = it2->first;
	uint begin2 = (it2 == this->begin() ? 0 : (--it2)->first);
	uint interval2 = end2 - begin2;
	if (interval2 >= new_max) return StationID::Invalid(); // Only the two excluded stations in the map.
	new_max -= interval2;
	if (begin > begin2) {
		std::swap(begin, begin2);
		std::swap(end, end2);
		std::swap(interval, interval2);
	}
	rand = RandomRange(new_max);
	const_iterator it3 = this->upper_bound(this->unrestricted);
	if (rand < begin) {
		it3 = this->upper_bound(rand);
	} else if (rand < begin2 - interval) {
		it3 = this->upper_bound(rand + interval);
	} else {
		it3 = this->upper_bound(rand + interval + interval2);
	}
	assert(it3 != this->end() && it3->first <= this->unrestricted);
	return it3->second;
}

/**
 * Change share for specified station. By specifying INT_MIN as parameter you
 * can erase a share. Newly added flows will be unrestricted.
 * @param st Next Hop to be removed.
 * @param flow Share to be added or removed.
 */
void FlowStat::ChangeShare(StationID st, int flow)
{
	/* We assert only before changing as afterwards the shares can actually
	 * be empty. In that case the whole flow stat must be deleted then. */
	assert(!this->empty());

	uint last_share = 0;
	for (iterator it(this->begin()); it != this->end(); ++it) {
		if (it->second == st) {
			uint share = it->first - last_share;
			if (flow < 0 && (flow == INT_MIN || (uint)(-flow) >= share)) {
				if (it->first <= this->unrestricted) this->unrestricted -= share;
				this->erase_item(it, share);
				break; // remove the whole share
			}
			if (it->first <= this->unrestricted) this->unrestricted += flow;
			for (; it != this->end(); ++it) {
				it->first += flow;
			}
			flow = 0;
			break;
		}
		last_share = it->first;
	}
	if (flow > 0) {
		// must be non-empty here
		last_share = (this->end() - 1)->first;
		this->AppendShare(st, (uint)flow, true); // true to avoid changing this->unrestricted, which we fixup below
		if (this->unrestricted < last_share) {
			// Move to front to unrestrict
			this->ReleaseShare(st);
		} else {
			// First restricted item, so bump unrestricted count
			this->unrestricted += flow;
		}
	}
}

/**
 * Restrict a flow by moving it to the end of the map and decreasing the amount
 * of unrestricted flow.
 * @param st Station of flow to be restricted.
 */
void FlowStat::RestrictShare(StationID st)
{
	assert(!this->empty());
	iterator it = this->begin();
	const iterator end = this->end();
	uint last_share = 0;
	for (; it != end; ++it) {
		if (it->first > this->unrestricted) return; // Not present or already restricted.
		if (it->second == st) {
			uint flow = it->first - last_share;
			this->unrestricted -= flow;
			if (this->unrestricted == last_share) return; // No further action required
			const iterator last = end - 1;
			for (iterator jt = it; jt != last; ++jt) {
				*jt = { (jt + 1)->first - flow, (jt + 1)->second };
			}
			*last = { flow + (last - 1)->first, st };
			return;
		}
		last_share = it->first;
	}
}

/**
 * Release ("unrestrict") a flow by moving it to the begin of the map and
 * increasing the amount of unrestricted flow.
 * @param st Station of flow to be released.
 */
void FlowStat::ReleaseShare(StationID st)
{
	assert(!this->empty());
	iterator it = this->end() - 1;
	const iterator start = this->begin();
	for (; it >= start; --it) {
		if (it->first < this->unrestricted) return; // Already unrestricted
		if (it->second == st) {
			if (it - 1 >= start) {
				uint flow = it->first - (it - 1)->first;
				this->unrestricted += flow;
				if (it->first == this->unrestricted) return; // No further action required
				for (iterator jt = it; jt != start; --jt) {
					*jt = { (jt - 1)->first + flow, (jt - 1)->second };
				}
				*start = { flow, st };
			} else {
				// already at start
				this->unrestricted = it->first;
			}
			return;
		}
	}
}

/**
 * Scale all shares from link graph's runtime to monthly values.
 * @param runtime Time the link graph has been running without compression, in scaled ticks.
 * @param day_length_factor Day length factor to use.
 * @pre runtime must be greater than 0 as we don't want infinite flow values.
 */
void FlowStat::ScaleToMonthly(uint runtime, uint8_t day_length_factor)
{
	assert(runtime > 0);
	uint share = 0;
	for (iterator i = this->begin(); i != this->end(); ++i) {
		share = std::max(share + 1, ClampTo<uint>((static_cast<uint64_t>(i->first) * 30 * DAY_TICKS * day_length_factor) / runtime));
		if (this->unrestricted == i->first) this->unrestricted = share;
		i->first = share;
	}
}

/**
 * Add some flow for "key", going via "via".
 * @param key Station the flow is keyed by, the destination in a station's flow map.
 * @param via Next hop.
 * @param flow Amount of flow to be added.
 */
void FlowStatMap::AddFlow(StationID key, StationID via, uint flow)
{
	FlowStatMap::iterator key_it = this->find(key);
	if (key_it == this->end()) {
		this->insert(FlowStat(key, via, flow));
	} else {
		key_it->ChangeShare(via, flow);
		assert(!key_it->empty());
	}
}

/**
 * Pass on some flow, remembering it as invalid, for later subtraction from
 * locally consumed flow. This is necessary because we can't have negative
 * flows and we don't want to sort the flows before adding them up.
 * @param origin Origin of the flow.
 * @param via Next hop.
 * @param flow Amount of flow to be passed.
 */
void FlowStatMap::PassOnFlow(StationID key, StationID via, uint flow)
{
	FlowStatMap::iterator prev_it = this->find(key);
	if (prev_it == this->end()) {
		FlowStat fs(key, via, flow);
		fs.AppendShare(StationID::Invalid(), flow);
		this->insert(std::move(fs));
	} else {
		prev_it->ChangeShare(via, flow);
		prev_it->ChangeShare(StationID::Invalid(), flow);
		assert(!prev_it->empty());
	}
}

/**
 * Subtract invalid flows from locally consumed flow.
 * @param self ID of own station.
 */
void FlowStatMap::FinalizeLocalConsumption(StationID self)
{
	for (FlowStat &fs : *this) {
		uint local = fs.GetShare(StationID::Invalid());
		if (local > INT_MAX) { // make sure it fits in an int
			fs.ChangeShare(self, -INT_MAX);
			fs.ChangeShare(StationID::Invalid(), -INT_MAX);
			local -= INT_MAX;
		}
		fs.ChangeShare(self, -(int)local);
		fs.ChangeShare(StationID::Invalid(), -(int)local);

		/* If the local share is used up there must be a share for some
		 * remote station. */
		assert(!fs.empty());
	}
}

/**
 * Delete all flows at a station for specific cargo and next hop.
 * @param via Remote station of flows to be deleted.
 * @return Keys for which the complete FlowStat, not only a share, has been erased.
 */
StationIDVector FlowStatMap::DeleteFlows(StationID via)
{
	StationIDVector ret;
	for (FlowStatMap::iterator f_it = this->begin(); f_it != this->end();) {
		FlowStat &s_flows = *f_it;
		s_flows.ChangeShare(via, INT_MIN);
		if (s_flows.empty()) {
			ret.push_back(f_it->GetKey());
			f_it = this->erase(f_it);
		} else {
			++f_it;
		}
	}
	return ret;
}

/**
 * Restrict all flows at a station for specific cargo and destination.
 * @param via Remote station of flows to be restricted.
 */
void FlowStatMap::RestrictFlows(StationID via)
{
	for (FlowStat &it : *this) {
		it.RestrictShare(via);
	}
}

/**
 * Get the sum of all flows from this FlowStatMap.
 * @return sum of all flows.
 */
uint FlowStatMap::GetFlow() const
{
	uint ret = 0;
	for (const FlowStat &it : this->IterateUnordered()) {
		if (it.IsInvalid()) continue;
		ret += (it.end() - 1)->first;
	}
	return ret;
}

/**
 * Get the sum of flows via a specific station from this FlowStatMap.
 * @param via Remote station to look for.
 * @return all flows for 'via' added up.
 */
uint FlowStatMap::GetFlowVia(StationID via) const
{
	uint ret = 0;
	for (const FlowStat &it : this->IterateUnordered()) {
		if (it.IsInvalid()) continue;
		ret += it.GetShare(via);
	}
	return ret;
}

void FlowStatMap::SortStorage()
{
	assert(this->flows_storage.size() == this->flows_index.size());
	std::sort(this->flows_storage.begin(), this->flows_storage.end(), [](const FlowStat &a, const FlowStat &b) -> bool {
		return a.key < b.key;
	});
	uint16_t index = 0;
	for (auto &it : this->flows_index) {
		it.second = index;
		index++;
	}
}

void DumpStationFlowStats(format_target &buffer)
{
	btree::btree_map<uint, uint> count_map;
	btree::btree_map<uint, uint> invalid_map;
	for (const Station *st : Station::Iterate()) {
		for (CargoType i{}; i < NUM_CARGO; i++) {
			const GoodsEntry &ge = st->goods[i];
			if (ge.data == nullptr) continue;
			for (const auto &[id, route] : ge.data->routes) {
				count_map[(uint32_t)route.hops.size()]++;
				invalid_map[(route.stale ? 1 : 0) | (route.IsBroken() ? 2 : 0)]++;
			}
		}
	}
	buffer.append("Route length distribution:\n");
	for (const auto &it : count_map) {
		buffer.format("{:<5} {:<5}\n", it.first, it.second);
	}
	buffer.append("Route state distribution (1 stale, 2 broken):\n");
	for (const auto &it : invalid_map) {
		buffer.format("{:<2} {:<5}\n", it.first, it.second);
	}
}

void ForAllStationsAroundTilesIntl(const TileArea &ta, ForAllStationsAroundTilesIntlFunc *func, uintptr_t data)
{
	/* Not using, or don't have a nearby stations list, so we need to scan. */
	btree::btree_set<StationID> seen_stations;

	/* Scan an area around the building covering the maximum possible station
	 * to find the possible nearby stations. */
	uint max_c = _settings_game.station.modified_catchment ? MAX_CATCHMENT : CA_UNMODIFIED;
	max_c += _settings_game.station.catchment_increase;
	TileArea ta_ext = TileArea(ta).Expand(max_c);
	for (TileIndex tile : ta_ext) {
		if (IsTileType(tile, TileType::Station)) seen_stations.insert(GetStationIndex(tile));
	}

	for (StationID stationid : seen_stations) {
		Station *st = Station::GetIfValid(stationid);
		if (st == nullptr) continue; /* Waypoint */

		/* Check if station is attached to an industry */
		if (!_settings_game.station.serve_neutral_industries && st->industry != nullptr) continue;

		func(st, ta, data);
	}
}

/** A station's peep workplace tile takes its staff off, as a depot does (DESIGN.md Company jobs, Stations). */
static void AddAcceptedCargo_Station(TileIndex tile, CargoArray &acceptance, CargoTypes &always_accepted)
{
	AddPeepStationJobsAcceptance(tile, acceptance, always_accepted);
}

/** TileTypeProcs definitions for TileType::Station tiles. */
extern const TileTypeProcs _tile_type_station_procs = {
	.draw_tile_proc = DrawTile_Station,
	.get_slope_pixel_z_proc = GetSlopePixelZ_MaxZ,
	.clear_tile_proc = ClearTile_Station,
	.add_accepted_cargo_proc = AddAcceptedCargo_Station,
	.get_tile_desc_proc = GetTileDesc_Station,
	.get_tile_track_status_proc = GetTileTrackStatus_Station,
	.click_tile_proc = ClickTile_Station,
	.animate_tile_proc = AnimateTile_Station,
	.tile_loop_proc = TileLoop_Station,
	.change_tile_owner_proc = ChangeTileOwner_Station,
	.vehicle_enter_tile_proc = VehicleEnterTile_Station,
	.get_foundation_proc = GetFoundation_Station,
	.terraform_tile_proc = TerraformTile_Station,
};
