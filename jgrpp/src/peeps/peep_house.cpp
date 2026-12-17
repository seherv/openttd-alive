/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_house.cpp Which buildings hold homes, jobs or beds, going by their badges or else by how they look, which industry types are stores, and the stores a town is due. */

#include "../stdafx.h"
#include "peep.h"
#include "../house.h"
#include "../industry.h"
#include "../newgrf_badge.h"
#include "../newgrf_type.h"
#include "../openttd.h"
#include "../settings_type.h"
#include "../town.h"
#include "../table/strings.h"

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <string_view>

#include "../safeguards.h"

extern const HouseSpec _original_house_specs[NEW_HOUSE_OFFSET];

static constexpr uint8_t HOME_JOB_PERCENT = 0;
/** A shopfront at street level with homes above. */
static constexpr uint8_t MIXED_JOB_PERCENT = 25;
static constexpr uint8_t WORK_JOB_PERCENT = 100;

/** Building names of the original houses that are homes. Everything else with people in it is a workplace. */
static constexpr std::array ORIGINAL_HOME_NAMES = {
	STR_TOWN_BUILDING_NAME_COTTAGES_1,
	STR_TOWN_BUILDING_NAME_OLD_HOUSES_1,
	STR_TOWN_BUILDING_NAME_HOUSES_1,
	STR_TOWN_BUILDING_NAME_HOUSES_2,
	STR_TOWN_BUILDING_NAME_TOWN_HOUSES_1,
	STR_TOWN_BUILDING_NAME_SMALL_BLOCK_OF_FLATS_1,
	STR_TOWN_BUILDING_NAME_FLATS_1,
	STR_TOWN_BUILDING_NAME_IGLOO_1,
	STR_TOWN_BUILDING_NAME_TEPEES_1,
	STR_TOWN_BUILDING_NAME_TEAPOT_HOUSE_1,
};

struct LocalHouseRole {
	uint16_t local_id;
	uint8_t job_percent;
};

/** Central European Towns names its substitutes after neither role nor look, so its homes and mixed buildings are listed by local ID. */
static const GrfID CET_GRFID{"DTT\x01"};
static constexpr std::array CET_ROLES = {
	LocalHouseRole{1, HOME_JOB_PERCENT},   // Farm house
	LocalHouseRole{2, HOME_JOB_PERCENT},   // Old town houses
	LocalHouseRole{3, MIXED_JOB_PERCENT},  // Shops and offices
	LocalHouseRole{6, HOME_JOB_PERCENT},   // Farm estate
	LocalHouseRole{10, HOME_JOB_PERCENT},  // Small farm
	LocalHouseRole{12, HOME_JOB_PERCENT},  // Small farm
	LocalHouseRole{14, HOME_JOB_PERCENT},  // Small farm
	LocalHouseRole{16, HOME_JOB_PERCENT},  // Small farm
	LocalHouseRole{19, HOME_JOB_PERCENT},  // Old house
	LocalHouseRole{21, HOME_JOB_PERCENT},  // House
	LocalHouseRole{23, HOME_JOB_PERCENT},  // Farm
	LocalHouseRole{27, HOME_JOB_PERCENT},  // Alley houses
	LocalHouseRole{28, HOME_JOB_PERCENT},  // House
	LocalHouseRole{31, HOME_JOB_PERCENT},  // Old town house
	LocalHouseRole{33, MIXED_JOB_PERCENT}, // Merchant house
	LocalHouseRole{34, MIXED_JOB_PERCENT}, // Shops
	LocalHouseRole{35, MIXED_JOB_PERCENT}, // Shops and offices
	LocalHouseRole{36, HOME_JOB_PERCENT},  // Mansion
	LocalHouseRole{37, HOME_JOB_PERCENT},  // Apartment building
	LocalHouseRole{38, HOME_JOB_PERCENT},  // Multi family home
	LocalHouseRole{39, HOME_JOB_PERCENT},  // Multi family home
	LocalHouseRole{56, HOME_JOB_PERCENT},  // Old town house
	LocalHouseRole{57, MIXED_JOB_PERCENT}, // Shops
	LocalHouseRole{58, MIXED_JOB_PERCENT}, // Shops and offices
	LocalHouseRole{59, HOME_JOB_PERCENT},  // Apartment building
	LocalHouseRole{60, HOME_JOB_PERCENT},  // Multi family home
	LocalHouseRole{61, MIXED_JOB_PERCENT}, // Shops and offices
	LocalHouseRole{77, HOME_JOB_PERCENT},  // Apartment block
	LocalHouseRole{80, MIXED_JOB_PERCENT}, // Apartments and shops
};

/** Share of a workplace's jobs worked at night. A hotel and a hospital are open round the clock, and a big office keeps a small crew for security and cleaning. */
static constexpr uint8_t HOTEL_NIGHT_PERCENT = 25;
static constexpr uint8_t HOSPITAL_NIGHT_PERCENT = 25;
static constexpr uint8_t OFFICE_NIGHT_PERCENT = 5;

static constexpr std::array ORIGINAL_BIG_OFFICE_NAMES = {
	STR_TOWN_BUILDING_NAME_TALL_OFFICE_BLOCK_1,
	STR_TOWN_BUILDING_NAME_TALL_OFFICE_BLOCK_2,
	STR_TOWN_BUILDING_NAME_LARGE_OFFICE_BLOCK_1,
	STR_TOWN_BUILDING_NAME_MODERN_OFFICE_BUILDING_1,
};

/**
 * The original house a building of type @p hs stands for, or NEW_HOUSE_OFFSET for none. ITL Houses keeps a substitute true to the look,
 * while a Central European Towns house can look nothing like the original it stands for, so it stands for none.
 */
static size_t OriginalHouse(const HouseSpec *hs)
{
	if (!hs->grf_prop.HasGrfFile()) return hs->Index();
	if (hs->grf_prop.grfid == CET_GRFID) return NEW_HOUSE_OFFSET;
	return hs->grf_prop.subst_id;
}

static bool IsOriginalNamed(size_t original, std::span<const StringID> names)
{
	return original < NEW_HOUSE_OFFSET && std::ranges::find(names, _original_house_specs[original].building_name) != names.end();
}

/** Percent of a building's people who work there rather than live there. A NewGRF house takes the role of the original house it substitutes, which ITL Houses keeps true to the look. */
static uint8_t JobPercent(const HouseSpec *hs)
{
	if (hs->grf_prop.HasGrfFile() && hs->grf_prop.grfid == CET_GRFID) {
		auto it = std::ranges::find(CET_ROLES, hs->grf_prop.local_id, &LocalHouseRole::local_id);
		return it != CET_ROLES.end() ? it->job_percent : WORK_JOB_PERCENT;
	}
	return IsOriginalNamed(OriginalHouse(hs), ORIGINAL_HOME_NAMES) ? HOME_JOB_PERCENT : WORK_JOB_PERCENT;
}

static constexpr std::array ORIGINAL_HOTEL_NAMES = {STR_TOWN_BUILDING_NAME_HOTEL_1};
/** Small green sights a town's peeps walk to and nearby towns without one travel to. */
static constexpr std::array ORIGINAL_PARK_NAMES = {
	STR_TOWN_BUILDING_NAME_PARK_1,
	STR_TOWN_BUILDING_NAME_FOUNTAIN_1,
	STR_TOWN_BUILDING_NAME_STATUE_1,
};
static constexpr std::array ORIGINAL_STADIUM_NAMES = {
	STR_TOWN_BUILDING_NAME_STADIUM_1,
	STR_TOWN_BUILDING_NAME_STADIUM_2,
};
/**
 * Workplaces closed at the weekend. A shops and offices block counts, since nothing tells its shop floor from its offices. Places people visit (church,
 * cinema, theatre, shopping mall, stadium) stay open every day.
 */
static constexpr std::array ORIGINAL_OFFICE_NAMES = {
	STR_TOWN_BUILDING_NAME_OFFICE_BLOCK_1,
	STR_TOWN_BUILDING_NAME_OFFICE_BLOCK_2,
	STR_TOWN_BUILDING_NAME_OFFICE_BLOCK_3,
	STR_TOWN_BUILDING_NAME_OFFICES_1,
	STR_TOWN_BUILDING_NAME_LARGE_OFFICE_BLOCK_1,
	STR_TOWN_BUILDING_NAME_MODERN_OFFICE_BUILDING_1,
	STR_TOWN_BUILDING_NAME_TALL_OFFICE_BLOCK_1,
	STR_TOWN_BUILDING_NAME_TALL_OFFICE_BLOCK_2,
	STR_TOWN_BUILDING_NAME_WAREHOUSE_1,
	STR_TOWN_BUILDING_NAME_PIGGY_BANK_1,
	STR_TOWN_BUILDING_NAME_SHOPS_AND_OFFICES_1,
	STR_TOWN_BUILDING_NAME_SHOPS_AND_OFFICES_2,
	STR_TOWN_BUILDING_NAME_SHOPS_AND_OFFICES_3,
};

/** What the engine reads from a house type. */
struct HouseRole {
	uint8_t job_percent = WORK_JOB_PERCENT;
	uint8_t night_percent = 0;
	bool hotel = false;
	bool park = false;
	bool stadium = false;
	bool office = false;
	bool container = false; ///< A container home, which the engine lays for displaced residents and takes down once they leave.
	uint16_t job_cap = UINT16_MAX; ///< Most jobs it holds, though its staff share of its people is larger.
	uint16_t people = 0; ///< People a set's peeps_people badge gives the whole building, past the 255 a house's population holds, else 0.
	PeepQuarter quarter = PeepQuarter::None;
	DiagDirection front = DiagDirection::SE; ///< The side a quarter house's front and its street lie on.
};

/** The role of the original house a building of type @p hs stands for. */
static HouseRole OriginalRole(const HouseSpec *hs)
{
	const size_t original = OriginalHouse(hs);
	HouseRole role;
	role.job_percent = JobPercent(hs);
	role.hotel = IsOriginalNamed(original, ORIGINAL_HOTEL_NAMES);
	role.night_percent = role.hotel ? HOTEL_NIGHT_PERCENT : IsOriginalNamed(original, ORIGINAL_BIG_OFFICE_NAMES) ? OFFICE_NIGHT_PERCENT : 0;
	role.park = IsOriginalNamed(original, ORIGINAL_PARK_NAMES);
	role.stadium = IsOriginalNamed(original, ORIGINAL_STADIUM_NAMES);
	/* A building that stands for no original has no look to go by, so a full workplace counts as an office. */
	role.office = original < NEW_HOUSE_OFFSET ? IsOriginalNamed(original, ORIGINAL_OFFICE_NAMES) : role.job_percent == WORK_JOB_PERCENT;
	return role;
}

using namespace std::string_view_literals;

static constexpr std::array JOB_ROLE_LABELS = {
	std::pair{"peeps_role/home"sv, HOME_JOB_PERCENT},
	std::pair{"peeps_role/home_above_shop"sv, MIXED_JOB_PERCENT},
	std::pair{"peeps_role/workplace"sv, WORK_JOB_PERCENT},
};
static constexpr std::array STORE_ROLE_LABELS = {
	std::pair{"peeps_role/grocery"sv, PeepStoreKind::Grocery},
	std::pair{"peeps_role/restaurant"sv, PeepStoreKind::Restaurant},
	std::pair{"peeps_role/gas_station"sv, PeepStoreKind::GasStation},
	std::pair{"peeps_role/general_store"sv, PeepStoreKind::GeneralStore},
	std::pair{"peeps_role/school"sv, PeepStoreKind::School},
	std::pair{"peeps_role/hospital"sv, PeepStoreKind::Hospital},
	std::pair{"peeps_role/builders_yard"sv, PeepStoreKind::BuildersYard},
	std::pair{"peeps_role/university"sv, PeepStoreKind::University},
	std::pair{"peeps_role/church"sv, PeepStoreKind::Church},
	std::pair{"peeps_role/town_hall"sv, PeepStoreKind::TownHall},
	std::pair{"peeps_role/post_office"sv, PeepStoreKind::PostOffice},
	std::pair{"peeps_role/library"sv, PeepStoreKind::Library},
	std::pair{"peeps_role/police"sv, PeepStoreKind::Police},
	std::pair{"peeps_role/fire_station"sv, PeepStoreKind::FireStation},
	std::pair{"peeps_role/offices"sv, PeepStoreKind::Offices},
};
static constexpr std::array QUARTER_LABELS = {
	std::pair{"peeps_quarter/warehouse"sv, PeepQuarter::Warehouse},
	std::pair{"peeps_quarter/works"sv, PeepQuarter::Works},
	std::pair{"peeps_quarter/row"sv, PeepQuarter::Row},
	std::pair{"peeps_quarter/backyard"sv, PeepQuarter::Backyard},
	std::pair{"peeps_quarter/allotment"sv, PeepQuarter::Allotment},
	std::pair{"peeps_quarter/pitch"sv, PeepQuarter::Pitch},
};
static constexpr std::array FRONT_LABELS = {
	std::pair{"peeps_front/ne"sv, DiagDirection::NE},
	std::pair{"peeps_front/se"sv, DiagDirection::SE},
	std::pair{"peeps_front/sw"sv, DiagDirection::SW},
	std::pair{"peeps_front/nw"sv, DiagDirection::NW},
};
static constexpr std::array LOOK_LABELS = {
	std::pair{"peeps_look/town"sv, PeepStoreLook::Town},
	std::pair{"peeps_look/city"sv, PeepStoreLook::City},
	std::pair{"peeps_look/village"sv, PeepStoreLook::Village},
};

/** The role a house set gives a building of type @p hs through its peeps_role badges, if it gives one. Its substitute only stands in for games without the set, so a restaurant that substitutes a hotel has no beds. */
static std::optional<HouseRole> BadgeRole(const HouseSpec *hs)
{
	HouseRole role;
	bool has_role = false;
	std::optional<uint8_t> job_percent;
	for (BadgeID index : hs->badges) {
		const Badge *badge = GetBadge(index);
		if (badge == nullptr) continue;
		const std::string_view label = badge->label;
		if (auto it = std::ranges::find(JOB_ROLE_LABELS, label, &decltype(JOB_ROLE_LABELS)::value_type::first); it != JOB_ROLE_LABELS.end()) {
			job_percent = std::max(job_percent.value_or(0), it->second);
			has_role = true;
		} else if (label == "peeps_role/hotel") {
			role.hotel = true;
			has_role = true;
		} else if (label == "peeps_role/sight") {
			role.park = true;
			has_role = true;
		} else if (label == "peeps_role/container_home") {
			role.container = true;
		}
	}
	if (!has_role) return std::nullopt;

	role.job_percent = job_percent.value_or(WORK_JOB_PERCENT);
	if (role.hotel) role.night_percent = HOTEL_NIGHT_PERCENT;
	role.office = !role.hotel && !role.park && role.job_percent == WORK_JOB_PERCENT;
	return role;
}

/** People a set's peeps_people/<count> badge gives a building whose north part is @p hs, or 0. The other parts read none, as their population is none. */
static uint16_t BadgePeople(const HouseSpec *hs)
{
	if (!hs->building_flags.Any(BUILDING_HAS_1_TILE)) return 0;
	static constexpr std::string_view PREFIX = "peeps_people/";
	for (BadgeID index : hs->badges) {
		const Badge *badge = GetBadge(index);
		if (badge == nullptr) continue;
		const std::optional<uint16_t> people = BadgeLabelFigure<uint16_t>(badge->label, PREFIX);
		if (people.has_value()) return *people;
	}
	return 0;
}

/** The value of the first badge of a building of type @p hs that @p labels lists, else @p none. */
template <typename T, size_t N>
static T BadgeLabel(const HouseSpec *hs, const std::array<std::pair<std::string_view, T>, N> &labels, T none)
{
	for (BadgeID index : hs->badges) {
		const Badge *badge = GetBadge(index);
		if (badge == nullptr) continue;
		auto it = std::ranges::find(labels, badge->label, &std::pair<std::string_view, T>::first);
		if (it != labels.end()) return it->second;
	}
	return none;
}

static const GrfID ITL_GRFID{"TT\x03\x01"};
/** ITL Houses' 2x2 shopping centre, which stands in every town as the vanilla shopping mall's substitute. */
static constexpr uint16_t ITL_SHOPPING_CENTRE = 40;
/** Its jobs, cut from its 180 people so a village's job seekers ride out to work (DESIGN.md Civic buildings and offices). */
static constexpr uint16_t ITL_SHOPPING_CENTRE_JOBS = 40;

/** The role of a building of type @p hs, read from its badges, else from the original house it stands for. */
static HouseRole ReadHouseRole(const HouseSpec *hs)
{
	HouseRole role = BadgeRole(hs).value_or(OriginalRole(hs));
	role.quarter = BadgeLabel(hs, QUARTER_LABELS, PeepQuarter::None);
	/* Quarter art drawn before the peeps_front badge faces south-east. */
	role.front = BadgeLabel(hs, FRONT_LABELS, DiagDirection::SE);
	role.people = BadgePeople(hs);
	if (hs->grf_prop.grfid == ITL_GRFID && hs->grf_prop.local_id == ITL_SHOPPING_CENTRE) role.job_cap = ITL_SHOPPING_CENTRE_JOBS;
	return role;
}

/** Roles by house type, read once the NewGRFs are loaded, since badges are slow to look up. */
static std::vector<HouseRole> _house_roles;
/** Bit per PeepQuarter that some enabled house type is. */
static uint32_t _loaded_quarters = 0;
/** Bit per PeepQuarter and front side, at quarter * 4 + side, that some enabled house type is. */
static uint32_t _loaded_fronts = 0;
static_assert(to_underlying(PeepQuarter::Pitch) * 4 + to_underlying(DiagDirection::NW) < 32);

/** Whether @p hs can stand anywhere in this game's climate, as IsHouseTypeAllowed checks per tile. */
static bool HouseFitsClimate(const HouseSpec &hs)
{
	const LandscapeType landscape = _settings_game.game_creation.landscape;
	if (landscape != LandscapeType::Arctic) return hs.building_availability.Test(HouseZone::ClimateTemperate + to_underlying(landscape));
	return hs.building_availability.Any({HouseZone::ClimateSubarcticAboveSnow, HouseZone::ClimateSubarcticBelowSnow});
}

void BuildPeepHouseRoles()
{
	_house_roles.clear();
	_loaded_quarters = 0;
	_loaded_fronts = 0;
	for (const HouseSpec &hs : HouseSpec::Specs()) {
		const HouseRole &role = _house_roles.emplace_back(ReadHouseRole(&hs));
		if (!hs.enabled || !HouseFitsClimate(hs)) continue;
		SetBit(_loaded_quarters, to_underlying(role.quarter));
		SetBit(_loaded_fronts, to_underlying(role.quarter) * 4 + to_underlying(role.front));
	}
}

/** Whether the loaded house sets have an enabled house type of @p quarter. */
bool IsPeepQuarterLoaded(PeepQuarter quarter)
{
	return HasBit(_loaded_quarters, to_underlying(quarter));
}

/** Whether the loaded house sets have an enabled house type of @p quarter whose front faces @p front. */
bool IsPeepQuarterFrontLoaded(PeepQuarter quarter, DiagDirection front)
{
	return HasBit(_loaded_fronts, to_underlying(quarter) * 4 + to_underlying(front));
}

static HouseRole GetHouseRole(const HouseSpec *hs)
{
	const HouseID index = hs->Index();
	if (index < _house_roles.size()) return _house_roles[index];
	return ReadHouseRole(hs);
}

/** Whether houses of type @p house are backyards, which walkers cross as open land. Cheap enough for every tile a walk zone floods. */
bool IsPeepBackyardHouse(HouseID house)
{
	return house < _house_roles.size() && _house_roles[house].quarter == PeepQuarter::Backyard;
}

/** Whether houses of type @p house are container homes (DESIGN.md Displaced residents). */
bool IsPeepContainerHouse(HouseID house)
{
	return house < _house_roles.size() && _house_roles[house].container;
}

/** The quarter tile houses of type @p house are, from the cached badge. Cheap enough for every tile town growth asks about. */
PeepQuarter PeepHouseQuarter(HouseID house)
{
	return house < _house_roles.size() ? _house_roles[house].quarter : PeepQuarter::None;
}

/** The side the front of houses of type @p house faces, where a quarter house's street lies. */
DiagDirection PeepHouseFront(HouseID house)
{
	return house < _house_roles.size() ? _house_roles[house].front : DiagDirection::SE;
}

/** People in a building of type @p hs: its population, or what a set's peeps_people badge gives a building too big for one. */
uint HousePeople(const HouseSpec *hs)
{
	const uint16_t people = GetHouseRole(hs).people;
	return people != 0 ? people : hs->population;
}

/** The part of the people in a building of type @p hs who are its staff, before its job cap. A hotel's staff are a third of its people, the rest are its beds. */
static uint StaffShare(const HouseSpec *hs)
{
	const HouseRole role = GetHouseRole(hs);
	if (role.hotel) return CeilDiv(HousePeople(hs), 3);
	return (HousePeople(hs) * role.job_percent + 50) / 100;
}

/** People who work in a building of type @p hs. */
uint HouseJobs(const HouseSpec *hs)
{
	return std::min<uint>(StaffShare(hs), GetHouseRole(hs).job_cap);
}

/** Beds for overnight guests in a building of type @p hs. */
uint HouseBeds(const HouseSpec *hs)
{
	return GetHouseRole(hs).hotel ? HousePeople(hs) - StaffShare(hs) : 0;
}

/** People who live in a building of type @p hs, the part of its population that counts towards the town's. Staff past a job cap live nowhere. */
uint HouseResidents(const HouseSpec *hs)
{
	return HousePeople(hs) - StaffShare(hs) - HouseBeds(hs);
}

/** What the north tile of a building of type @p hs adds to its town's sights. */
TownSights HouseSights(const HouseSpec *hs)
{
	const HouseRole role = GetHouseRole(hs);
	TownSights sights;
	sights.parks = role.park ? 1 : 0;
	sights.stadiums = role.stadium ? 1 : 0;
	sights.hotel_beds = HouseBeds(hs);
	return sights;
}

/** Whether a building of type @p hs is a shop with homes above, open every day of the week. */
bool IsPeepShopHouse(const HouseSpec *hs)
{
	const HouseRole role = GetHouseRole(hs);
	return !role.hotel && role.job_percent == MIXED_JOB_PERCENT;
}

/** Whether a building of type @p hs is an office, closed at the weekend, by the original house it stands for. */
bool IsPeepOfficeHouse(const HouseSpec *hs)
{
	return GetHouseRole(hs).office;
}

/** Whether a building of type @p hs is a park, fountain or statue, where peeps stroll to. */
bool IsPeepParkHouse(const HouseSpec *hs)
{
	return GetHouseRole(hs).park;
}

/** Of the jobs in a building of type @p hs, those worked at night. */
uint HouseNightJobs(const HouseSpec *hs)
{
	return (HouseJobs(hs) * GetHouseRole(hs).night_percent + 50) / 100;
}

/** What the engine reads from a store industry type's badges. */
struct StoreRole {
	PeepStoreKinds kinds{};
	PeepStoreLook look = PeepStoreLook::Town;
};

/** The store role a set gives industry type @p spec through its peeps_role badges, if it gives one. */
static std::optional<StoreRole> BadgeStoreRole(const IndustrySpec *spec)
{
	StoreRole role;
	for (BadgeID index : spec->badges) {
		const Badge *badge = GetBadge(index);
		if (badge == nullptr) continue;
		const std::string_view label = badge->label;
		if (auto it = std::ranges::find(LOOK_LABELS, label, &decltype(LOOK_LABELS)::value_type::first); it != LOOK_LABELS.end()) {
			role.look = it->second;
		} else if (auto it = std::ranges::find(STORE_ROLE_LABELS, label, &decltype(STORE_ROLE_LABELS)::value_type::first); it != STORE_ROLE_LABELS.end()) {
			role.kinds.Set(it->second);
		}
	}
	if (role.kinds.None()) return std::nullopt;
	return role;
}

/** The badge label of @p kind without its peeps_role/ prefix, for the test console. */
std::string_view PeepStoreKindLabel(PeepStoreKind kind)
{
	auto it = std::ranges::find(STORE_ROLE_LABELS, kind, &decltype(STORE_ROLE_LABELS)::value_type::second);
	return it->first.substr(it->first.find('/') + 1);
}

/** Store roles by industry type, read once the NewGRFs are loaded, since badges are slow to look up. */
static std::array<std::optional<StoreRole>, NUM_INDUSTRYTYPES> _store_roles;
/** Industry types that are stores. */
static std::vector<IndustryType> _store_types;

void BuildPeepStoreRoles()
{
	MarkPeepClassPlacesDirty();
	_store_types.clear();
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		_store_roles[type] = BadgeStoreRole(GetIndustrySpec(type));
		if (!_store_roles[type].has_value()) continue;
		/* A kind in a look it has no jobs in, such as a town church, would start a crew of none, which no save loads. */
		if (*PeepStoreJobs(type) == 0) {
			_store_roles[type].reset();
			continue;
		}
		_store_types.push_back(type);
	}
}

bool IsPeepStoreType(IndustryType type)
{
	return type < _store_roles.size() && _store_roles[type].has_value();
}

PeepStoreKinds PeepStoreKindsOf(IndustryType type)
{
	return IsPeepStoreType(type) ? _store_roles[type]->kinds : PeepStoreKinds{};
}

/** Whether industry type @p type is a store of the kind and look of @p slot. */
bool PeepStoreFills(IndustryType type, PeepStoreSlot slot)
{
	return IsPeepStoreType(type) && _store_roles[type]->kinds.Test(slot.kind) && _store_roles[type]->look == slot.look;
}

/** Whether a store of type @p type can stand in this game at all. */
bool IsPeepStoreAvailable(IndustryType type)
{
	const IndustrySpec *spec = GetIndustrySpec(type);
	return spec->enabled && !spec->layouts.empty();
}

std::span<const IndustryType> PeepStoreTypes()
{
	return _store_types;
}

/**
 * Jobs at a store of each kind in its town look, its city look and its village look, in PeepStoreLook order (DESIGN.md Town needs, Store counts, and
 * Civic buildings and offices). A store's people are all jobs. A village shop serves several kinds and takes its first kind's.
 */
static constexpr std::array<std::array<uint16_t, 3>, to_underlying(PeepStoreKind::End)> STORE_JOBS = {{
	{8, 40, 4},    // Grocery, supermarket, village shop.
	{6, 20, 4},    // Cafe, restaurant.
	{3, 8, 4},     // Petrol station, service station.
	{6, 60, 4},    // General store, department store.
	{30, 80, 4},   // School, secondary school.
	{40, 150, 4},  // Clinic, hospital.
	{6, 25, 4},    // Builders' yard, builders' merchant.
	{0, 100, 0},   // University, which has only a city look.
	{0, 0, 4},     // Church, which has only a village look.
	{30, 120, 10}, // Town hall, city hall.
	{12, 50, 5},   // Post office, main post office.
	{8, 30, 5},    // Library, central library, library and social centre.
	{15, 60, 0},   // Police station, police headquarters.
	{15, 0, 0},    // Fire station, which has only a town look.
	{100, 600, 0}, // Offices, office block.
}};

/** Jobs at a store of type @p type, which sells its first kind, or nothing for an industry that is no store. */
std::optional<uint16_t> PeepStoreJobs(IndustryType type)
{
	if (!IsPeepStoreType(type)) return std::nullopt;
	const StoreRole &role = *_store_roles[type];
	const PeepStoreKind kind = *role.kinds.IterateSetBits().begin();
	return STORE_JOBS[to_underlying(kind)][to_underlying(role.look)];
}

/** Of the jobs at a store of type @p type, those worked at night: police, fire and a hospital in its city look are open round the clock, like a hotel. */
uint16_t PeepStoreNightJobs(IndustryType type)
{
	if (!IsPeepStoreType(type)) return 0;
	const StoreRole &role = *_store_roles[type];
	const bool hospital = role.kinds.Test(PeepStoreKind::Hospital) && role.look == PeepStoreLook::City;
	if (!hospital && !role.kinds.Any({PeepStoreKind::Police, PeepStoreKind::FireStation})) return 0;
	return static_cast<uint16_t>((*PeepStoreJobs(type) * HOSPITAL_NIGHT_PERCENT + 50) / 100);
}

/** Residents per town look of a kind, then the size its first city look comes at and the residents per city look after that (DESIGN.md Town needs, Store counts). */
struct StoreCount {
	uint32_t town_per;
	uint32_t city_from;
	uint32_t city_per;
};
static constexpr std::array<StoreCount, to_underlying(PeepStoreKind::End)> STORE_COUNTS = {{
	{1500, 5000, 10000},  // Grocery, then supermarket.
	{750, 3000, 5000},    // Cafe, then restaurant.
	{3000, 5000, 10000},  // Petrol station, then service station.
	{3000, 10000, 20000}, // General store, then department store.
	{2500, 5000, 10000},  // School, then secondary school.
	{5000, 5000, 10000},  // Clinic, then hospital.
	{3000, 5000, 10000},  // Builders' yard, then builders' merchant.
	{UINT32_MAX, 10000, UINT32_MAX}, // One university from 10,000 residents (DESIGN.md Universities and students).
	/* Civic buildings, with their village looks counted by VILLAGE_CIVIC_FROM (DESIGN.md Civic buildings and offices). */
	{UINT32_MAX, UINT32_MAX, UINT32_MAX}, // Church, only a village's.
	{UINT32_MAX, 5000, UINT32_MAX},       // One town hall, then one city hall in its place.
	{3000, 5000, 20000},                  // Post office, then main post office.
	{5000, 10000, UINT32_MAX},            // Library, then one central library.
	{3000, 10000, 20000},                 // Police station, then police headquarters.
	{5000, UINT32_MAX, UINT32_MAX},       // Fire station.
	{0, 0, 0},                            // Offices, which fill a jobs gap instead (OFFICE_GAPS).
}};

/** Residents a village look of each civic kind comes at, below PEEP_TOWN_STEP_RESIDENTS. A church comes only where no church stands. */
static constexpr std::array<std::pair<PeepStoreKind, uint32_t>, 4> VILLAGE_CIVIC_FROM = {{
	{PeepStoreKind::Church, 0},
	{PeepStoreKind::TownHall, 250},
	{PeepStoreKind::PostOffice, 500},
	{PeepStoreKind::Library, 500},
}};

/** Offices of one look a town is due while its jobs per resident, in percent, stay under the target. */
struct OfficeGap {
	PeepStoreLook look;
	uint32_t from;
	uint32_t below;
	uint32_t jobs_percent;
};
static constexpr std::array<OfficeGap, 2> OFFICE_GAPS = {{
	{PeepStoreLook::Town, PEEP_TOWN_STEP_RESIDENTS, 5000, 45},
	{PeepStoreLook::City, 5000, UINT32_MAX, 60},
}};

/** Residents a village shop is built for, a hamlet's or a small village's. */
static constexpr uint32_t VILLAGE_SHOP_RESIDENTS = 500;

/** Residents a store of type @p type is built for, by its first kind and look, or nothing for an industry that is no store. */
std::optional<uint32_t> PeepStoreServes(IndustryType type)
{
	if (!IsPeepStoreType(type)) return std::nullopt;
	const StoreRole &role = *_store_roles[type];
	if (role.look == PeepStoreLook::Village) return VILLAGE_SHOP_RESIDENTS;
	const PeepStoreKind kind = *role.kinds.IterateSetBits().begin();
	const StoreCount &count = STORE_COUNTS[to_underlying(kind)];
	/* A town's meals split evenly over its cafés and restaurants, so a restaurant feeds a café's share. */
	if (kind == PeepStoreKind::Restaurant) return count.town_per;
	return role.look == PeepStoreLook::City ? count.city_per : count.town_per;
}

static uint StoresDue(PeepStoreSlot slot, uint32_t residents)
{
	const StoreCount &count = STORE_COUNTS[to_underlying(slot.kind)];
	if (slot.look == PeepStoreLook::Town) {
		/* A kind a town holds one of gives way to its city look, though one built earlier stays. */
		if (count.town_per == UINT32_MAX && residents >= count.city_from) return 0;
		return std::max<uint32_t>(residents / count.town_per, 1);
	}
	if (residents < count.city_from) return 0;
	return 1 + (residents - count.city_from) / count.city_per;
}

/** Stores of one kind and look in a town, and how many it is due. */
struct StoreTally {
	PeepStoreSlot slot;
	uint built;
	uint due;
};

/**
 * The stores town @p t is due by its residents, for each kind and look a set offers, counting every store industry of the town, whoever founded it.
 * Offices go by @p jobs, the town's from PeepJobsByTown: enough offices to bring its jobs to the target per resident, to the nearest whole office.
 */
static std::vector<StoreTally> TallyStores(const Town *t, uint32_t jobs)
{
	auto count_built = [&](auto fills) {
		uint built = 0;
		for (const IndustryLocationCacheEntry &entry : t->industry_cache) {
			if (IsPeepStoreType(entry.type) && fills(*_store_roles[entry.type])) built++;
		}
		return built;
	};
	auto offered = [](PeepStoreSlot slot) {
		return std::ranges::any_of(_store_types, [&](IndustryType type) { return PeepStoreFills(type, slot) && IsPeepStoreAvailable(type); });
	};

	std::vector<StoreTally> tallies;
	const uint32_t residents = t->cache.population;
	/* A University town holds its university from its founding, whatever its size (DESIGN.md Town character). Its hamlets share the character and the one campus. */
	const PeepStoreSlot campus{PeepStoreKind::University, PeepStoreLook::City};
	const bool campus_town = t->character == TownCharacter::University && !Town::IsValidID(t->founder);
	if (residents < PEEP_TOWN_STEP_RESIDENTS) {
		/* A place that shrank below town size keeps the grocery it has rather than adding a village shop. */
		const PeepStoreSlot shop{PeepStoreKind::Grocery, PeepStoreLook::Village};
		const uint groceries = count_built([](const StoreRole &role) { return role.kinds.Test(PeepStoreKind::Grocery); });
		if (offered(shop)) tallies.push_back({shop, std::min<uint>(groceries, 1), 1});
		/* Likewise a civic building of any look, and an ITL church stands for the mod's church. */
		for (const auto &[kind, from] : VILLAGE_CIVIC_FROM) {
			const PeepStoreSlot slot{kind, PeepStoreLook::Village};
			if (residents < from || !offered(slot)) continue;
			uint built = count_built([&](const StoreRole &role) { return role.kinds.Test(kind); });
			if (kind == PeepStoreKind::Church) built += t->church_count;
			tallies.push_back({slot, std::min<uint>(built, 1), 1});
		}
		if (campus_town && offered(campus)) {
			const uint built = count_built([](const StoreRole &role) { return role.kinds.Test(PeepStoreKind::University); });
			tallies.push_back({campus, std::min<uint>(built, 1), 1});
		}
		return tallies;
	}
	for (uint8_t kind = 0; kind < to_underlying(PeepStoreKind::End); kind++) {
		if (static_cast<PeepStoreKind>(kind) == PeepStoreKind::Offices) continue;
		for (PeepStoreLook look : {PeepStoreLook::Town, PeepStoreLook::City}) {
			const PeepStoreSlot slot{static_cast<PeepStoreKind>(kind), look};
			const bool is_campus = campus_town && slot.kind == campus.kind && slot.look == campus.look;
			const uint due = std::max<uint>(StoresDue(slot, residents), is_campus ? 1 : 0);
			if (due == 0 || !offered(slot)) continue;
			/* A city hall stands in for the town hall, so a city that falls below 5,000 builds no second hall. A village hall does not. */
			const bool one_per_town = look == PeepStoreLook::Town && STORE_COUNTS[kind].town_per == UINT32_MAX;
			const uint built = count_built([&](const StoreRole &role) {
				return role.kinds.Test(slot.kind) && (role.look == look || (one_per_town && role.look == PeepStoreLook::City));
			});
			tallies.push_back({slot, built, due});
		}
	}
	/* Outside a game PeepJobsByTown skips houses, so every town would look short of offices. */
	if (_game_mode != GameMode::Normal) return tallies;
	for (const OfficeGap &gap : OFFICE_GAPS) {
		const PeepStoreSlot slot{PeepStoreKind::Offices, gap.look};
		if (residents < gap.from || residents >= gap.below || !offered(slot)) continue;
		const int64_t office_jobs = STORE_JOBS[to_underlying(PeepStoreKind::Offices)][to_underlying(gap.look)];
		const int64_t short_hundredths = static_cast<int64_t>(residents) * gap.jobs_percent - static_cast<int64_t>(jobs) * 100;
		if (short_hundredths <= 0) continue;
		const uint more = static_cast<uint>((short_hundredths + office_jobs * 50) / (office_jobs * 100));
		if (more == 0) continue;
		const uint built = count_built([&](const StoreRole &role) { return role.kinds.Test(slot.kind) && role.look == gap.look; });
		tallies.push_back({slot, built, built + more});
	}
	return tallies;
}

/** The stores town @p t is short of, the one furthest behind its count first, with @p jobs its jobs from PeepJobsByTown. */
std::vector<PeepStoreSlot> PeepStoresDue(const Town *t, uint32_t jobs)
{
	std::vector<StoreTally> tallies = TallyStores(t, jobs);
	std::erase_if(tallies, [](const StoreTally &tally) { return tally.built >= tally.due; });
	std::ranges::stable_sort(tallies, [](const StoreTally &a, const StoreTally &b) { return a.built * b.due < b.built * a.due; });
	std::vector<PeepStoreSlot> slots;
	for (const StoreTally &tally : tallies) slots.push_back(tally.slot);
	return slots;
}

/** Stores standing in town @p t, and how many more it is due, with @p jobs its jobs from PeepJobsByTown. */
std::pair<uint, uint> PeepStoreTotals(const Town *t, uint32_t jobs)
{
	const uint standing = static_cast<uint>(std::ranges::count_if(t->industry_cache, [](const IndustryLocationCacheEntry &entry) { return IsPeepStoreType(entry.type); }));
	uint missing = 0;
	for (const StoreTally &tally : TallyStores(t, jobs)) {
		if (tally.built < tally.due) missing += tally.due - tally.built;
	}
	return {standing, missing};
}
