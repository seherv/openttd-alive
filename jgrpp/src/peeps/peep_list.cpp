/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_list.cpp The people of a place and what they do, read from the peeps for the People list. Changes no game state. */

#include "../stdafx.h"
#include "peep_list.h"
#include "peep_car.h"
#include "peep_gui.h"
#include "peep_internal.h"
#include "peep_line.h"
#include "peep_line_badge.h"
#include "peep_route.h"
#include "peep_van.h"
#include "peep_world.h"
#include "../house.h"
#include "../industry.h"
#include "../industry_map.h"
#include "../station_base.h"
#include "../strings_func.h"
#include "../town.h"
#include "../town_map.h"
#include "../vehicle_base.h"
#include "../table/strings.h"

#include <array>

#include "../safeguards.h"

/** A peep's line and stop with no rider record to tell them. */
static constexpr uint32_t NOWHERE = UINT32_MAX;

/** Whether @p tile is one people go to: a house, an industry, or a company building with staff. */
static bool IsBuildingTile(TileIndex tile)
{
	return IsTileType(tile, TileType::House) || IsTileType(tile, TileType::Industry) || _peep_world.buildings.contains(tile);
}

PeepListPlace IndustryPeoplePlace(const Industry *industry)
{
	return IndustryWorkTile(industry);
}

std::optional<PeepListPlace> PeepBuildingPlace(TileIndex tile)
{
	if (!IsBuildingTile(tile)) return std::nullopt;
	if (IsTileType(tile, TileType::Industry)) return IndustryPeoplePlace(Industry::GetByTile(tile));
	if (!IsTileType(tile, TileType::House)) return tile;
	HouseID house = GetHouseType(tile);
	return tile + GetHouseNorthPart(house);
}

bool IsPeepPlaceValid(const PeepListPlace &place)
{
	if (const TownID *town = std::get_if<TownID>(&place)) return Town::IsValidID(*town);
	if (const VehicleID *vehicle = std::get_if<VehicleID>(&place)) {
		const Vehicle *v = Vehicle::GetIfValid(*vehicle);
		return v != nullptr && v->IsPrimaryVehicle();
	}
	if (const StationID *station = std::get_if<StationID>(&place)) return Station::IsValidID(*station);
	if (const TileIndex *tile = std::get_if<TileIndex>(&place)) return IsBuildingTile(*tile);
	return true;
}

std::string PeepPlaceLabel(const PeepListPlace &place)
{
	if (!IsPeepPlaceValid(place)) return {};
	if (const TownID *town = std::get_if<TownID>(&place)) return GetString(STR_TOWN_NAME, *town);
	if (const VehicleID *vehicle = std::get_if<VehicleID>(&place)) {
		return GetPeepVan(*vehicle) != nullptr ? GetString(STR_PEEP_LIST_PLACE_VAN) : GetString(STR_PEEP_LIST_PLACE_VEHICLE, *vehicle);
	}
	if (const StationID *station = std::get_if<StationID>(&place)) return GetString(STR_PEEP_LIST_PLACE_STATION, *station);
	if (const TileIndex *tile = std::get_if<TileIndex>(&place)) return PeepPlaceText(*tile).value;
	return GetString(STR_PEEP_LIST_PLACE_MAP);
}

/** The one town @p v has orders for stations in. */
static TownID OnlyTownOf(const Vehicle *v)
{
	const Town *only = nullptr;
	for (const Order *order : v->Orders()) {
		const Station *st = order->IsType(OT_GOTO_STATION) ? Station::GetIfValid(order->GetDestination().ToStationID()) : nullptr;
		if (st == nullptr) continue;
		if (only != nullptr && st->town != only) return TownID::Invalid();
		only = st->town;
	}
	return only != nullptr ? only->index : TownID::Invalid();
}

TownID PeepPlaceTown(const PeepListPlace &place)
{
	if (!IsPeepPlaceValid(place)) return TownID::Invalid();
	if (const TownID *town = std::get_if<TownID>(&place)) return *town;
	if (const VehicleID *vehicle = std::get_if<VehicleID>(&place)) return OnlyTownOf(Vehicle::Get(*vehicle));
	if (const StationID *station = std::get_if<StationID>(&place)) return Station::Get(*station)->town->index;
	if (const TileIndex *tile = std::get_if<TileIndex>(&place)) return PlaceTown(*tile);
	return TownID::Invalid();
}

/** Whether @p peep is in class, at school or at a university. */
static bool IsInClass(const Peep &peep)
{
	return peep.state == PeepState::Visiting && peep.purpose == PeepPurpose::School && !peep.family_visit;
}

/** The group of the riding peep @p rider is, null when the ledger does not list it. */
static PeepGroupKey RiderGroup(const PeepRider *rider)
{
	if (rider == nullptr) return {PeepDoing::Riding, NOWHERE, NOWHERE};
	if (rider->holder.station != StationID::Invalid()) return {PeepDoing::Waiting, rider->holder.station.base()};
	const Line *line = LineOfVehicle(Vehicle::GetIfValid(rider->holder.vehicle));
	return {PeepDoing::Riding, line != nullptr ? line->index.base() : NOWHERE, rider->trip.to.base()};
}

static PeepGroupKey GroupOf(uint32_t index, const PeepRider *rider)
{
	const Peep &peep = _peep_world.peeps[index];
	switch (peep.state) {
		case PeepState::Riding: return RiderGroup(rider);
		case PeepState::Stranded: return {PeepDoing::Stranded, PlaceTown(peep.place).base()};
		case PeepState::Walking:
		case PeepState::ToStation: return {PeepDoing::Walking, PeepGoingWhere(index).base()};
		case PeepState::InCar: return {PeepDoing::Driving, PeepGoingWhere(index).base()};
		case PeepState::Driven: return {PeepDoing::Driven, (FindPeepCar(index) != nullptr ? STR_PEEP_LIST_BY_LIFT : STR_PEEP_LIST_BY_EMPLOYER).base()};
		case PeepState::InVan: return {PeepDoing::Driven, STR_PEEP_LIST_BY_VAN.base()};
		case PeepState::AtWork:
			if (WaitsForPeepVan(peep)) return {PeepDoing::Driven, STR_PEEP_LIST_BY_VAN.base()};
			return {PeepDoing::AtWork, peep.work.base()};
		case PeepState::Visiting:
			if (IsInClass(peep)) return {PeepDoing::AtSchool, peep.place.base()};
			return {PeepDoing::Out, PeepOutFor(index).base()};
		case PeepState::Away: {
			const auto stay = _peep_world.stays.find(index);
			return {PeepDoing::Away, stay != _peep_world.stays.end() ? stay->second.town.base() : NOWHERE};
		}
		default:
			if (peep.driver && PeepVanDrivenBy(index) != VehicleID::Invalid()) return {PeepDoing::AtWork, peep.work.base()};
			return {PeepDoing::Home};
	}
}

/** Gathers the people of one place, each at most once. */
class PeopleCollector {
	std::vector<PeepListEntry> &people;
	std::vector<PeepRider> riders;
	std::vector<uint32_t> rider_of; ///< Each peep's place in #riders, NOWHERE off a ride.

	/** Add peep @p index, which rides as @p rider, null off a ride. */
	void Add(uint32_t index, const PeepRider *rider)
	{
		const StationID alight = rider != nullptr ? rider->trip.to : StationID::Invalid();
		this->people.push_back({index, _peep_world.peeps[index].happiness, alight, GroupOf(index, rider)});
	}

	void Add(uint32_t index)
	{
		const uint32_t rider = this->rider_of[index];
		this->Add(index, rider != NOWHERE ? &this->riders[rider] : nullptr);
	}

	void AddHomesOf(TownID town)
	{
		for (auto it = _peep_world.town_homes.lower_bound({town, TileIndex{0}}); it != _peep_world.town_homes.end() && it->first == town; ++it) {
			const auto building = _peep_world.buildings.find(it->second);
			if (building == _peep_world.buildings.end()) continue;
			for (uint32_t index = building->second.first_resident; index != PEEP_NONE; index = _peep_world.peeps[index].next_resident) this->Add(index);
		}
	}

	void AddAboard(VehicleID vehicle)
	{
		for (const PeepRider &rider : this->riders) {
			if (rider.holder.vehicle == vehicle) this->Add(rider.peep, &rider);
		}
		if (const auto crew = _peep_world.vehicle_crews.find(vehicle); crew != _peep_world.vehicle_crews.end()) {
			for (const uint32_t driver : crew->second.aboard) this->Add(driver);
		}
		for (const uint32_t sailor : PeepSeaCrewAboard(vehicle)) this->Add(sailor);
	}

	void AddInVan(const PeepVan &van, VehicleID vehicle)
	{
		if (van.driver != PEEP_NONE) this->Add(van.driver);
		for (uint32_t index = 0; index < _peep_world.peeps.size(); index++) {
			if (_peep_world.peeps[index].state == PeepState::InVan && PeepVanOf(index) == vehicle) this->Add(index);
		}
	}

	void AddWaitingAt(StationID station)
	{
		for (const PeepRider &rider : this->riders) {
			if (rider.holder.station == station) this->Add(rider.peep, &rider);
		}
		if (const Station *dock = Station::GetIfValid(station); dock != nullptr) {
			for (const uint32_t joiner : PeepSeaCrewWaitingAt(dock)) this->Add(joiner);
		}
	}

	void AddBuilding(TileIndex tile)
	{
		if (const auto building = _peep_world.buildings.find(tile); building != _peep_world.buildings.end()) {
			for (uint32_t index = building->second.first_resident; index != PEEP_NONE; index = _peep_world.peeps[index].next_resident) this->Add(index);
			for (uint32_t index = building->second.first_worker; index != PEEP_NONE; index = _peep_world.peeps[index].next_worker) {
				if (_peep_world.peeps[index].home != tile) this->Add(index);
			}
		}
		for (uint32_t index = 0; index < _peep_world.peeps.size(); index++) {
			const Peep &peep = _peep_world.peeps[index];
			if (peep.state == PeepState::Free || peep.home == tile) continue;
			const bool visits = peep.state == PeepState::Visiting && peep.place == tile && peep.work != tile;
			/* Drivers are in no building's list of workers. */
			if (visits || (peep.driver && peep.work == tile)) this->Add(index);
		}
	}

public:
	explicit PeopleCollector(std::vector<PeepListEntry> &people) : people(people)
	{
		CollectPeepRiders(this->riders);
		this->rider_of.assign(_peep_world.peeps.size(), NOWHERE);
		for (uint32_t i = 0; i < this->riders.size(); i++) this->rider_of[this->riders[i].peep] = i;
	}

	void Collect(const PeepListPlace &place)
	{
		if (const TownID *town = std::get_if<TownID>(&place)) return this->AddHomesOf(*town);
		if (const VehicleID *vehicle = std::get_if<VehicleID>(&place)) {
			const PeepVan *van = GetPeepVan(*vehicle);
			return van != nullptr ? this->AddInVan(*van, *vehicle) : this->AddAboard(*vehicle);
		}
		if (const StationID *station = std::get_if<StationID>(&place)) return this->AddWaitingAt(*station);
		if (const TileIndex *tile = std::get_if<TileIndex>(&place)) return this->AddBuilding(*tile);
		for (uint32_t index = 0; index < _peep_world.peeps.size(); index++) {
			if (_peep_world.peeps[index].state != PeepState::Free) this->Add(index);
		}
	}
};

/** List the people of @p place in @p people, in no order a reader can use. */
void CollectPeople(const PeepListPlace &place, std::vector<PeepListEntry> &people)
{
	people.clear();
	if (IsPeepPlaceValid(place)) PeopleCollector{people}.Collect(place);
}

StringID PeepDoingString(PeepDoing doing)
{
	static constexpr std::array<StringID, to_underlying(PeepDoing::End)> NAMES = {
		STR_PEEP_LIST_STRANDED, STR_PEEP_LIST_RIDING, STR_PEEP_LIST_WAITING, STR_PEEP_LIST_WALKING, STR_PEEP_LIST_DRIVING,
		STR_PEEP_LIST_DRIVEN, STR_PEEP_LIST_AT_WORK, STR_PEEP_LIST_AT_SCHOOL, STR_PEEP_LIST_OUT, STR_PEEP_LIST_AWAY, STR_PEEP_LIST_AT_HOME,
	};
	return NAMES[to_underlying(doing)];
}

static std::string TownText(uint32_t town)
{
	const TownID id{static_cast<TownID::BaseType>(town)};
	return Town::IsValidID(id) ? GetString(STR_TOWN_NAME, id) : std::string{};
}

/** The badge of line @p line, none off a line. */
static std::optional<LineBadge> BadgeOf(uint32_t line)
{
	const Line *ridden = line != NOWHERE ? Line::GetIfValid(LineID{static_cast<LineID::BaseType>(line)}) : nullptr;
	if (ridden == nullptr) return std::nullopt;
	return LineBadgeOf(*ridden);
}

/** The name of the station group key part @p station is, empty when there is none. */
static std::string StopText(uint32_t station, TownID local_town)
{
	const Station *st = station != NOWHERE ? Station::GetIfValid(StationID{static_cast<StationID::BaseType>(station)}) : nullptr;
	return st != nullptr ? PeepStopName(st, local_town) : std::string{};
}

PeepBadgeText PeepGroupWhere(const PeepGroupKey &group, TownID local_town)
{
	switch (group.doing) {
		case PeepDoing::Stranded:
		case PeepDoing::Away: return {std::nullopt, TownText(group.where)};
		case PeepDoing::Riding: {
			const std::string to = StopText(group.to, local_town);
			return {BadgeOf(group.where), to.empty() ? std::string{} : GetString(STR_PEEP_LIST_TO_STOP, to)};
		}
		case PeepDoing::Waiting: return {std::nullopt, StopText(group.where, local_town)};
		case PeepDoing::Out:
			if (group.where == STR_PEEP_WHERE_OUT.base()) return {};
			[[fallthrough]];
		case PeepDoing::Walking:
		case PeepDoing::Driving:
		case PeepDoing::Driven: return {std::nullopt, GetString(StringID{group.where})};
		case PeepDoing::AtWork:
		case PeepDoing::AtSchool: return {std::nullopt, PeepPlaceText(TileIndex{group.where}).value};
		default: return {};
	}
}

std::string PeepGroupLabel(const PeepGroupKey &group, TownID local_town)
{
	const PeepBadgeText where = PeepGroupWhere(group, local_town);
	const StringID doing = PeepDoingString(group.doing);
	if (where.badge.has_value()) return fmt::format("{} {}", where.badge->text, where.text);
	if (where.text.empty()) return GetString(doing);
	const bool words = (group.doing >= PeepDoing::Riding && group.doing <= PeepDoing::Driven && group.doing != PeepDoing::Waiting) || group.doing == PeepDoing::Out;
	return GetString(words ? STR_PEEP_LIST_DOING_WORDS : STR_PEEP_LIST_DOING_AT, doing, where.text);
}

/** @p doing with the place it happens at, or @p doing alone at a place with no name. */
static std::string AtPlaceText(StringID doing, TileIndex tile, TownID local_town)
{
	const std::string place = PeepPlaceName(tile, local_town).value;
	return place.empty() ? GetString(doing) : GetString(STR_PEEP_LIST_DOING_AT, doing, place);
}

static PeepBadgeText RidingText(const PeepListEntry &entry, TownID local_town)
{
	/* The group is as old as the last refresh, so it tells no ride of one who boarded since. */
	if (entry.group.doing != PeepDoing::Riding && entry.group.doing != PeepDoing::Waiting) return {std::nullopt, GetString(STR_PEEP_LIST_RIDING)};
	const StringID where = PeepGoingWhere(entry.peep);
	if (entry.group.doing == PeepDoing::Waiting) {
		const std::string at = StopText(entry.group.where, local_town);
		if (!at.empty()) return {std::nullopt, GetString(STR_PEEP_LIST_WAITING_AT, at, where)};
		return {std::nullopt, GetString(STR_PEEP_LIST_WAITING)};
	}
	const std::string to = StopText(entry.group.to, local_town);
	if (to.empty()) return {std::nullopt, GetString(STR_PEEP_LIST_RIDING)};
	std::optional<LineBadge> badge = BadgeOf(entry.group.where);
	const StringID text = badge.has_value() ? STR_PEEP_LIST_RIDES_TO : STR_PEEP_LIST_RIDING_TO;
	return {std::move(badge), GetString(text, to, where)};
}

PeepBadgeText PeepDoingText(const PeepListEntry &entry, TownID local_town)
{
	const uint32_t index = entry.peep;
	const Peep &peep = _peep_world.peeps[index];
	const auto plain = [](std::string &&text) { return PeepBadgeText{std::nullopt, std::move(text)}; };
	switch (peep.state) {
		case PeepState::Riding: return RidingText(entry, local_town);
		case PeepState::Walking: {
			const StringID where = PeepGoingWhere(index);
			const std::string place = where == STR_PEEP_WHERE_OUT ? PeepPlaceName(peep.target, local_town).value : std::string{};
			return plain(place.empty() ? GetString(STR_PEEP_LIST_WALKING_WHERE, where) : GetString(STR_PEEP_LIST_WALKING_TO, place));
		}
		case PeepState::ToStation: {
			const Station *stop = Station::GetIfValid(peep.board_at);
			if (stop == nullptr) return plain(GetString(STR_PEEP_LIST_WALKING_WHERE, PeepGoingWhere(index)));
			return plain(GetString(STR_PEEP_LIST_WALKING_TO_STOP, PeepStopName(stop, local_town), PeepGoingWhere(index)));
		}
		case PeepState::AtWork: {
			if (WaitsForPeepVan(peep)) return plain(GetString(STR_PEEP_LIST_WAITING_VAN));
			if (const std::optional<PeepSeaCrew> crew = PeepSeaCrewOf(index); crew.has_value() && crew->TakesBoat()) {
				return plain(PeepSeaBoatText(*crew));
			}
			if (const VehicleID driven = PeepWorksAboard(index); Vehicle::IsValidID(driven)) return plain(GetString(STR_PEEP_LIST_CREWS, driven));
			return plain(AtPlaceText(STR_PEEP_LIST_AT_WORK, peep.work, local_town));
		}
		case PeepState::Stranded: {
			const std::string place = PeepPlaceName(peep.place, local_town).value;
			return plain(peep.stranded_days > 0 ? GetString(STR_PEEP_LIST_STRANDED_AT_DAYS, place, peep.stranded_days) : GetString(STR_PEEP_LIST_STRANDED_AT, place));
		}
		case PeepState::Visiting:
			if (IsInClass(peep)) return plain(AtPlaceText(STR_PEEP_LIST_AT_SCHOOL, peep.place, local_town));
			return plain(GetString(PeepVisitString(index), PeepPlaceName(peep.place, local_town).value));
		case PeepState::InCar: {
			const PeepCar *car = FindPeepCar(index);
			const bool on_foot = car != nullptr && car->phase == PeepCarPhase::Waiting && car->since > _scaled_tick_counter;
			return plain(GetString(on_foot ? STR_PEEP_LIST_WALKING_CAR : STR_PEEP_LIST_IN_CAR, PeepGoingWhere(index)));
		}
		case PeepState::Driven:
			if (FindPeepCar(index) != nullptr) return plain(GetString(STR_PEEP_LIST_LIFT));
			return plain(GetString(STR_PEEP_LIST_DRIVEN_WHERE, PeepGoingWhere(index)));
		case PeepState::InVan: return plain(GetString(STR_PEEP_LIST_IN_VAN, PeepGoingWhere(index)));
		case PeepState::Away: {
			const auto stay = _peep_world.stays.find(index);
			if (stay != _peep_world.stays.end() && Town::IsValidID(stay->second.town)) return plain(GetString(STR_PEEP_VIEW_NOW_AWAY, stay->second.town));
			return plain(GetString(STR_PEEP_LIST_AWAY));
		}
		case PeepState::Home: return plain(GetString(PeepWorksAboard(index) != VehicleID::Invalid() ? STR_PEEP_LIST_DRIVES_VAN : STR_PEEP_LIST_AT_HOME));
		default: return {};
	}
}

StringID PeepTravelsFor(const PeepListEntry &entry)
{
	if (const std::optional<PeepSeaCrew> crew = PeepSeaCrewOf(entry.peep); crew.has_value() && crew->TakesBoat()) return PeepSeaBoatGoesWhere(*crew);
	const PeepState state = _peep_world.peeps[entry.peep].state;
	/* A company van's driver keeps the state Home. */
	const bool works = state == PeepState::AtWork || state == PeepState::Home;
	return works ? STR_PEEP_LIST_ON_DUTY : PeepGoingWhere(entry.peep);
}

std::string PeepTravelsForText(const PeepListEntry &entry)
{
	const StringID travels_for = PeepTravelsFor(entry);
	return travels_for == STR_PEEP_LIST_ON_DUTY ? GetString(travels_for) : GetString(STR_PEEP_VIEW_GOING, travels_for);
}

StringID PeepHereFor(uint32_t index, TileIndex tile)
{
	const Peep &peep = _peep_world.peeps[index];
	if (peep.home == tile) return STR_PEEP_LIST_LIVES_HERE;
	return peep.work == tile ? STR_PEEP_LIST_WORKS_HERE : STR_PEEP_LIST_VISITS;
}
