/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_character.cpp Each town's character, scored from the land and industries round its centre, and the wait its people accept (DESIGN.md Town character). */

#include "../stdafx.h"
#include "peep_internal.h"
#include "../industry.h"
#include "../openttd.h"
#include "../tile_map.h"
#include "../tilearea_type.h"
#include "../town.h"
#include "../water_map.h"
#include "../table/strings.h"

#include <algorithm>

#include "../safeguards.h"

/** Shares of the towns world generation aims to give each character, in thousandths, in #TownCharacter order. */
static constexpr std::array<uint, to_underlying(TownCharacter::End)> CHARACTER_SHARES = {350, 200, 100, 150, 120, 80};
static_assert(CHARACTER_SHARES[0] + CHARACTER_SHARES[1] + CHARACTER_SHARES[2] + CHARACTER_SHARES[3] + CHARACTER_SHARES[4] + CHARACTER_SHARES[5] == 1000);

/** Tiles each way of a town's centre counted as its near sea, the reach the coast tag reads. */
static constexpr uint SEA_NEAR_RADIUS = 6;
/** Tiles each way counted as the wider sea, which a bay's near sea outweighs. */
static constexpr uint SEA_WIDE_RADIUS = 24;
/** Tiles each way a river meeting the sea makes the town a river mouth. */
static constexpr uint MOUTH_RADIUS = 12;
/** Tiles each way a river makes the town a river town. */
static constexpr uint RIVER_RADIUS = 4;
/** Tiles each way whose spread of heights tells plain from hills. */
static constexpr uint ROUGH_RADIUS = 6;
/** Industries within this many tiles, by Manhattan distance, are in the town's reach. */
static constexpr uint WORKS_REACH = 24;

/** Sea share close by over the share farther out, in thousandths, that makes a bay's head. */
static constexpr int PORT_BAY = 60;
/** Lowest centre height of a hill town, high enough for a pass, so it can be a resort without the mountain tag. */
static constexpr uint RESORT_HILL_HEIGHT = 5;
/** Highest spread of heights round the centre that still reads as a plain. */
static constexpr uint PLAIN_ROUGH = 3;
/** Fewest industries in reach for a works town. */
static constexpr uint WORKS_LEAST = 2;
/** Fewest residents for a town founded in play to be a trade or university town, since one starts small. */
static constexpr uint TRADE_FOUNDED_RESIDENTS = 2000;
/** A university keeps out of the reach of this many of each town's nearest towns, so no two are neighbours. */
static constexpr size_t UNIVERSITY_NEIGHBOURS = 4;

/** Patience by character, in peep minutes, in #TownCharacter order. */
static constexpr std::array<uint, to_underlying(TownCharacter::End)> CHARACTER_PATIENCE = {45, 20, 30, 30, 40, 30};
/** Residents from which a town waits half as long, as a city. */
static constexpr uint PATIENCE_CITY_RESIDENTS = 5000;

static constexpr std::array<std::string_view, to_underlying(TownCharacter::End)> CHARACTER_NAMES = {"country", "trade", "port", "works", "resort", "university"};

std::string_view TownCharacterName(TownCharacter character)
{
	return CHARACTER_NAMES[to_underlying(character)];
}

static_assert(STR_TOWN_CHARACTER_UNIVERSITY == STR_TOWN_CHARACTER_COUNTRY + to_underlying(TownCharacter::University));

StringID TownCharacterString(TownCharacter character)
{
	return STR_TOWN_CHARACTER_COUNTRY + to_underlying(character);
}

std::optional<TownCharacter> ParseTownCharacter(std::string_view name)
{
	const auto it = std::ranges::find(CHARACTER_NAMES, name);
	if (it == CHARACTER_NAMES.end()) return std::nullopt;
	return static_cast<TownCharacter>(it - CHARACTER_NAMES.begin());
}

static bool IsSeaTile(TileIndex tile)
{
	return IsTileType(tile, TileType::Water) && (IsSea(tile) || IsCoast(tile));
}

static bool IsRiverTile(TileIndex tile)
{
	return IsTileType(tile, TileType::Water) && IsRiver(tile);
}

static OrthogonalTileArea AreaAround(TileIndex centre, uint radius)
{
	OrthogonalTileArea area(centre, 1, 1);
	area.Expand(radius);
	return area;
}

/** Whether a river tile within #MOUTH_RADIUS of @p centre touches the sea. */
static bool HasRiverMouth(TileIndex centre)
{
	for (const TileIndex tile : AreaAround(centre, MOUTH_RADIUS)) {
		if (!IsRiverTile(tile)) continue;
		for (DiagDirection dir = DiagDirection::Begin; dir < DiagDirection::End; dir++) {
			const TileIndex next = TileAddByDiagDir(tile, dir);
			if (IsValidTile(next) && IsSeaTile(next)) return true;
		}
	}
	return false;
}

TownCharacterPlace ReadTownCharacterPlace(const Town *town)
{
	TownCharacterPlace place;
	place.town = town->index;
	place.population = town->cache.population;
	const TileIndex centre = town->xy;
	const OrthogonalTileArea near_area = AreaAround(centre, SEA_NEAR_RADIUS);
	const OrthogonalTileArea wide_area = AreaAround(centre, SEA_WIDE_RADIUS);
	for (const TileIndex tile : near_area) place.sea_near += IsSeaTile(tile) ? 1 : 0;
	for (const TileIndex tile : wide_area) place.sea_wide += IsSeaTile(tile) ? 1 : 0;
	const int near_share = static_cast<int>(place.sea_near * 1000 / near_area.w / near_area.h);
	const int wide_share = static_cast<int>(place.sea_wide * 1000 / wide_area.w / wide_area.h);
	place.bay = near_share - wide_share;
	place.mouth = place.sea_near > 0 && HasRiverMouth(centre);
	for (const TileIndex tile : AreaAround(centre, RIVER_RADIUS)) {
		if (IsRiverTile(tile)) {
			place.river = true;
			break;
		}
	}
	uint lowest = UINT_MAX;
	uint highest = 0;
	for (const TileIndex tile : AreaAround(centre, ROUGH_RADIUS)) {
		if (IsSeaTile(tile)) continue;
		lowest = std::min(lowest, TileHeight(tile));
		highest = std::max(highest, TileHeight(tile));
	}
	place.rough = highest >= lowest ? highest - lowest : 0;
	place.height = TileHeight(centre);
	place.tags = PeepTileTags(centre);
	for (const Industry *industry : Industry::Iterate()) {
		if (IsPeepStoreType(industry->type)) continue;
		if (DistanceManhattan(industry->location.tile, centre) <= WORKS_REACH) place.works++;
	}
	return place;
}

/** On the sea, as the town tags read the coast. */
static bool IsCoastTown(const TownCharacterPlace &place)
{
	return (place.tags & PEEP_TOWN_COAST) != 0;
}

/** A bay's head or a river mouth on the sea. */
static bool CanBePort(const TownCharacterPlace &place)
{
	return IsCoastTown(place) && (place.bay >= PORT_BAY || place.mouth);
}

/** In the mountains, or high enough in the hills for a pass. */
static bool IsHillTown(const TownCharacterPlace &place)
{
	return (place.tags & PEEP_TOWN_MOUNTAIN) != 0 || place.height >= RESORT_HILL_HEIGHT;
}

/** The coast or the hills, which the tourism pull reads. */
static bool CanBeResort(const TownCharacterPlace &place)
{
	return IsCoastTown(place) || IsHillTown(place);
}

/** A plain or a river crossing. */
static bool CanBeTrade(const TownCharacterPlace &place)
{
	return place.river || place.rough <= PLAIN_ROUGH;
}

/** How good a port @p place makes: the deeper the bay the better, a mouth better still, a bigger town better. */
static int PortScore(const TownCharacterPlace &place)
{
	return place.bay + (place.mouth ? 100 : 0) + static_cast<int>(std::min<uint>(place.population, 20000) / 100);
}

/** How strongly @p place pulls visitors: its beach, and its height and slopes in the hills. */
static int ResortScore(const TownCharacterPlace &place)
{
	const int beach = static_cast<int>(place.sea_near);
	const int peaks = IsHillTown(place) ? static_cast<int>(place.height) * 8 + static_cast<int>(place.rough) * 4 : 0;
	return beach + peaks;
}

/**
 * Give the towns of @p places still #TownCharacter::End in @p picked their characters toward #CHARACTER_SHARES of the count, each from the places that fit it, best first.
 * A character runs short when too few places fit it, and the towns left over are country towns.
 * @param places Every founding town's place.
 * @param picked Each town's character, End for a town still to pick. A town founded in play passes the other towns' kept characters.
 * @param trade_least Fewest residents of a trade or university town.
 * @return The characters.
 */
static std::vector<TownCharacter> PickCharacters(std::span<const TownCharacterPlace> places, std::vector<TownCharacter> picked, uint trade_least)
{
	const size_t count = places.size();
	assert(picked.size() == count);
	const auto quota = [&](TownCharacter character) {
		return (count * CHARACTER_SHARES[to_underlying(character)] + 500) / 1000;
	};
	const auto count_of = [&](TownCharacter character) {
		return static_cast<size_t>(std::ranges::count(picked, character));
	};
	const auto take = [&](TownCharacter character, auto fits, auto score, auto allowed) {
		std::vector<size_t> order;
		for (size_t i = 0; i < count; i++) {
			if (picked[i] == TownCharacter::End && fits(places[i])) order.push_back(i);
		}
		/* Ties go to the lower town index, so a pick never draws a random number. */
		std::ranges::stable_sort(order, [&](size_t a, size_t b) { return score(places[a]) > score(places[b]); });
		size_t taken = 0;
		const size_t wanted = quota(character) - std::min(quota(character), count_of(character));
		for (const size_t i : order) {
			if (taken >= wanted) break;
			if (!allowed(i)) continue;
			picked[i] = character;
			taken++;
		}
	};
	const auto any = [](size_t) { return true; };
	const auto population = [](const TownCharacterPlace &place) { return static_cast<int64_t>(place.population); };

	take(TownCharacter::Port, CanBePort, PortScore, any);
	take(TownCharacter::Resort, CanBeResort, ResortScore, any);
	/* Coast towns the resorts left fill the ports a map short of bays wants, never an inland town. */
	take(TownCharacter::Port, IsCoastTown, PortScore, any);
	const auto can_be_trade = [trade_least](const TownCharacterPlace &place) { return CanBeTrade(place) && place.population >= trade_least; };
	take(TownCharacter::Trade, can_be_trade, population, any);

	/* The distance to each town's nearest few towns is its neighbourhood, which a second university keeps out of. */
	std::vector<uint> neighbourhood(count, UINT_MAX);
	for (size_t i = 0; i < count; i++) {
		std::vector<uint> distances;
		for (size_t j = 0; j < count; j++) {
			if (j != i) distances.push_back(DistanceManhattan(Town::Get(places[i].town)->xy, Town::Get(places[j].town)->xy));
		}
		if (distances.empty()) continue;
		const size_t nth = std::min(UNIVERSITY_NEIGHBOURS, distances.size()) - 1;
		std::ranges::nth_element(distances, distances.begin() + nth);
		neighbourhood[i] = distances[nth];
	}
	const auto apart = [&](size_t i) {
		const TileIndex xy = Town::Get(places[i].town)->xy;
		for (size_t j = 0; j < count; j++) {
			if (picked[j] != TownCharacter::University) continue;
			const uint distance = DistanceManhattan(xy, Town::Get(places[j].town)->xy);
			if (distance <= neighbourhood[i] || distance <= neighbourhood[j]) return false;
		}
		return true;
	};
	take(TownCharacter::University, can_be_trade, population, apart);

	const auto has_works = [](const TownCharacterPlace &place) { return place.works >= WORKS_LEAST; };
	const auto works = [](const TownCharacterPlace &place) { return static_cast<int64_t>(place.works) * 100000 + place.population; };
	take(TownCharacter::Works, has_works, works, any);

	for (TownCharacter &character : picked) {
		if (character == TownCharacter::End) character = TownCharacter::Country;
	}
	return picked;
}

/** The town @p town split off from, followed to the first that did not, or @p town itself. */
static const Town *FoundingTown(const Town *town)
{
	for (uint depth = 0; depth < Town::GetNumItems() && Town::IsValidID(town->founder); depth++) {
		town = Town::Get(town->founder);
	}
	return town;
}

/** Give every town its character at once, after world generation places the industries, when a scenario starts as a game, or when a save with no peeps data loads. */
void AssignTownCharacters()
{
	std::vector<TownCharacterPlace> places;
	for (const Town *town : Town::Iterate()) {
		if (FoundingTown(town) == town) places.push_back(ReadTownCharacterPlace(town));
	}
	const std::vector<TownCharacter> picked = PickCharacters(places, std::vector<TownCharacter>(places.size(), TownCharacter::End), 0);
	for (size_t i = 0; i < places.size(); i++) Town::Get(places[i].town)->character = picked[i];
	for (Town *town : Town::Iterate()) town->character = FoundingTown(town)->character;
}

/**
 * Give a town founded in play the first character in generation's order that is short of its share and that its place fits, with the other towns' kept.
 * A hamlet takes its founder's, and the scenario editor leaves its towns to #AssignTownCharacters at the scenario's start.
 */
void OnPeepTownCharacterFounded(Town *town)
{
	if (_game_mode == GameMode::Editor) return;
	const Town *founding = FoundingTown(town);
	if (founding != town) {
		town->character = founding->character;
		return;
	}
	std::vector<TownCharacterPlace> places;
	std::vector<TownCharacter> picked;
	for (const Town *other : Town::Iterate()) {
		if (other != town && FoundingTown(other) != other) continue;
		/* The picks read only the new town's place, and the others' positions through their index. */
		places.push_back(other == town ? ReadTownCharacterPlace(other) : TownCharacterPlace{.town = other->index});
		picked.push_back(other == town ? TownCharacter::End : other->character);
	}
	const auto found = std::ranges::find(places, town->index, &TownCharacterPlace::town);
	const std::vector<TownCharacter> characters = PickCharacters(places, std::move(picked), TRADE_FOUNDED_RESIDENTS);
	town->character = characters[std::distance(places.begin(), found)];
}

/** Peep minutes a rider of @p town waits at a stop before the wait costs its rides: by character, twice as long in a village and half in a city. */
uint PeepTownPatience(const Town *town)
{
	const uint base = CHARACTER_PATIENCE[to_underlying(town->character)];
	if (town->cache.population < PEEP_TOWN_STEP_RESIDENTS) return base * 2;
	if (town->cache.population >= PATIENCE_CITY_RESIDENTS) return base / 2;
	return base;
}

/** The longest patience any town has, a country village's. The local authority window reserves room for it. */
uint PeepLongestPatience()
{
	return std::ranges::max(CHARACTER_PATIENCE) * 2;
}
