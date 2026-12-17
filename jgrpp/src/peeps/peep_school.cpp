/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_school.cpp Where a kid goes to school and a student to class, read from a list of the schools and universities with a crew. */

#include "../stdafx.h"
#include "peep_internal.h"
#include "../industry.h"
#include "../map_func.h"
#include "../town.h"

#include <algorithm>
#include <tuple>
#include <vector>

#include "../safeguards.h"

/** A school or university with a crew. */
struct ClassPlace {
	TownID town;         ///< The town its industry belongs to.
	TileIndex town_tile; ///< That town's centre, which a kid of a town with no school measures towns by.
	TileIndex tile;      ///< Its crew's work tile, where class is.
};

/**
 * The schools and universities with a crew, so a lookup reads a short list in place of every store industry and its crew.
 * Derived from the crews and never saved: a lookup gives what a scan of the industries would.
 */
struct ClassPlaces {
	bool listed = false;
	std::vector<ClassPlace> schools;      ///< By town, so one town's schools sit together.
	std::vector<ClassPlace> universities;
};

static ClassPlaces _class_places;

/** The farthest a university counts as in reach: a ride there over untimed links takes half the outing limit. */
static constexpr uint STUDY_REACH_TILES = PEEP_OUTING_MAX_RIDE_TICKS / 2 / PEEP_UNTIMED_LINK_TICKS_PER_TILE;

/** A crew started, moved or ended, or the store types were read again, so the next lookup lists the schools and universities afresh. */
void MarkPeepClassPlacesDirty()
{
	_class_places.listed = false;
}

static const ClassPlaces &ListedClassPlaces()
{
	ClassPlaces &places = _class_places;
	if (places.listed) return places;
	places.schools.clear();
	places.universities.clear();
	for (const IndustryType type : PeepStoreTypes()) {
		const PeepStoreKinds kinds = PeepStoreKindsOf(type);
		const bool school = kinds.Test(PeepStoreKind::School);
		const bool university = kinds.Test(PeepStoreKind::University);
		if (!school && !university) continue;
		for (const IndustryLocationCacheEntry &entry : Industry::industries[type]) {
			const PeepCrew *crew = PeepIndustryCrew(entry.id);
			if (crew == nullptr || crew->tile == INVALID_TILE) continue;
			const Town *town = Industry::Get(entry.id)->town;
			const ClassPlace place{town != nullptr ? town->index : TownID::Invalid(), town != nullptr ? town->xy : INVALID_TILE, crew->tile};
			if (university) places.universities.push_back(place);
			/* Kids go to the schools of a town, their own or another. */
			if (school && town != nullptr) places.schools.push_back(place);
		}
	}
	std::ranges::sort(places.schools, {}, [](const ClassPlace &place) { return std::pair{place.town, place.tile}; });
	places.listed = true;
	return places;
}

/** The school of @p peep's home town nearest its home, or INVALID_TILE when the town has none. */
TileIndex OwnTownSchool(const Peep &peep)
{
	const TownID town = PeepHomeTown(peep);
	if (town == TownID::Invalid()) return INVALID_TILE;
	const std::vector<ClassPlace> &schools = ListedClassPlaces().schools;
	std::pair<uint, TileIndex> nearest{UINT_MAX, INVALID_TILE};
	for (auto it = std::ranges::lower_bound(schools, town, {}, &ClassPlace::town); it != schools.end() && it->town == town; ++it) {
		nearest = std::min(nearest, std::pair{DistanceManhattan(peep.home, it->tile), it->tile});
	}
	return nearest.second;
}

/** The school nearest @p peep's home of the nearest other town with one, where a kid of a town with no school rides to, or INVALID_TILE when no town has one. */
TileIndex OtherTownSchool(const Peep &peep)
{
	const TownID own = PeepHomeTown(peep);
	/* Town distance, town, school distance. */
	std::tuple<uint, uint, uint, TileIndex> nearest{UINT_MAX, UINT_MAX, UINT_MAX, INVALID_TILE};
	for (const ClassPlace &place : ListedClassPlaces().schools) {
		if (place.town == own) continue;
		const uint town_distance = DistanceManhattan(peep.home, place.town_tile);
		if (town_distance > std::get<0>(nearest)) continue;
		const std::tuple<uint, uint, uint, TileIndex> school{town_distance, place.town.base(), DistanceManhattan(peep.home, place.tile), place.tile};
		nearest = std::min(nearest, school);
	}
	return std::get<TileIndex>(nearest);
}

/** Where a kid goes to school: its home town's school nearest home, else the nearest other town's, or INVALID_TILE when no town has one. */
TileIndex PeepSchoolFor(const Peep &peep)
{
	const TileIndex own = OwnTownSchool(peep);
	return own != INVALID_TILE ? own : OtherTownSchool(peep);
}

/** The university nearest @p peep's home within #STUDY_REACH_TILES, where a student goes to class, or INVALID_TILE when none is in reach. */
TileIndex PeepUniversityFor(const Peep &peep)
{
	std::pair<uint, TileIndex> nearest{UINT_MAX, INVALID_TILE};
	for (const ClassPlace &place : ListedClassPlaces().universities) {
		const uint distance = DistanceManhattan(peep.home, place.tile);
		if (distance <= STUDY_REACH_TILES) nearest = std::min(nearest, std::pair{distance, place.tile});
	}
	return nearest.second;
}
