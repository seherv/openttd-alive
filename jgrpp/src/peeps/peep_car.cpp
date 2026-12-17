/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_car.cpp Private cars: who owns one, the choice to drive, and the car from kerb to kerb (docs/design/private-cars.md). */

#include "../stdafx.h"
#include "peep_car.h"
#include "peep_crewboat.h"
#include "peep_internal.h"
#include "peep_walk.h"
#include "peep_walker.h"
#include "peep_world.h"
#include "../company_base.h"
#include "../console_func.h"
#include "../engine_base.h"
#include "../engine_override.h"
#include "../industry.h"
#include "../motorway.h"
#include "../newgrf.h"
#include "../road_light.h"
#include "../road_map.h"
#include "../roadveh.h"
#include "../tile_track_func.h"
#include "../town.h"
#include "../vehicle_func.h"

#include <algorithm>
#include <array>

#include "../safeguards.h"

/** Item IDs of the city car, hatchback, saloon, estate and SUV in vehicleset/tools/road_vehicles.py. */
static constexpr std::array<uint16_t, 5> PRIVATE_CAR_ITEMS = {51, 52, 53, 54, 55};
/** The paint for each value of 4 of a car's random bits, so 2 in 16 for a common paint and 1 in 16 for a rare one. */
static constexpr std::array<CarPaint, 16> PAINT_SHARES = {
	CarPaint::Ice, CarPaint::Ice, CarPaint::Silver, CarPaint::Silver, CarPaint::Wine, CarPaint::Wine, CarPaint::Navy, CarPaint::Navy,
	CarPaint::Petrol, CarPaint::Petrol, CarPaint::Tangerine, CarPaint::Tangerine, CarPaint::Lemon, CarPaint::Lemon, CarPaint::Lilac, CarPaint::Salmon,
};

/** Adults in 20 who own a car, by the town they live in. */
static constexpr uint CAR_OWNERS_CITY = 1;
static constexpr uint CAR_OWNERS_TOWN = 3;
static constexpr uint CAR_OWNERS_VILLAGE = 5;
/** Residents from which a village counts as a town. */
static constexpr uint32_t CAR_TOWN_RESIDENTS = 3000;
/** One owner in this many drives however good the line is. */
static constexpr uint CAR_ALWAYS_ONE_IN = 5;
/** The longest drive there is, as planned. */
static constexpr uint CAR_LONGEST_DRIVE_TICKS = PEEP_TICKS_PER_HOUR;
/** Tiles around a place its kerbs lie within. */
static constexpr int CAR_KERB_TILES = 4;
/** Kerbs a walk is looked up to, and kerb pairs a road is searched between, before a trip has no car way. */
static constexpr uint CAR_KERB_WALKS = 8;
static constexpr uint CAR_KERB_PAIRS = 3;
/** How often a waiting car tries to pull out, and how long until its owner gives up. */
static constexpr ScaledTickCounter CAR_RETRY_TICKS = PEEP_TICKS_PER_MINUTE;
static constexpr ScaledTickCounter CAR_WAIT_TICKS = PEEP_TICKS_PER_HOUR;
/** A car still driving after this long is stuck. */
static constexpr ScaledTickCounter CAR_GIVE_UP_TICKS = 4 * PEEP_TICKS_PER_HOUR;
/** How long a car drives on the streets of the town it leaves, and of the one it comes to, about 20 road tiles. */
static constexpr ScaledTickCounter CAR_TOWN_TICKS = 300;
/** Houses in a town for each car its streets hold on the move, about 10 road tiles. */
static constexpr uint CAR_ROOM_HOUSES = 12;
/** The PeepHash key of a peep's car, which no date or year uses. */
static constexpr uint64_t CAR_HASH_KEY = 0xCA4CA4CAULL;

/** What cars did since the game started or loaded, for the console. Never game state. */
struct PeepCarStats {
	uint64_t set_off = 0;
	uint64_t pulled_out = 0;
	uint64_t arrived = 0;
	uint64_t drove_on = 0;   ///< Arrivals at a place that had moved.
	uint64_t no_kerb = 0;
	uint64_t no_road = 0;
	uint64_t ride_won = 0;
	uint64_t beat_ride = 0;  ///< Ways driven where a ride would take over 1.5 times as long.
	uint64_t always = 0;     ///< Ways driven by an owner who always drives where a good ride goes.
	uint64_t gave_up = 0;    ///< Waits of an hour at the kerb.
	uint64_t lost = 0;
	uint64_t lifts = 0;
	uint64_t wait_queue = 0; ///< Tries that found a vehicle at the kerb.
	uint64_t wait_room = 0;  ///< Tries that found a town full.
	uint64_t wait_pool = 0;
	uint64_t plan_ticks = 0; ///< Planned ticks of the drives that arrived.
	uint64_t late = 0;       ///< Drives that took longer than planned.
	uint64_t drive_ticks = 0;
	std::array<uint64_t, PEEP_MISS_KINDS> kinds{}; ///< Drives out by what the trip is for.
	uint64_t homeward = 0;
};
static PeepCarStats _car_stats;
static bool _car_trace = false;
static bool _car_hold = false; ///< A test lets no car pull out.

void SetPeepCarTrace(bool on)
{
	_car_trace = on;
}

void SetPeepCarHold(bool on)
{
	_car_hold = on;
}

static void TraceCar(uint32_t peep, const PeepCar &car, std::string_view what)
{
	if (!_car_trace) return;
	auto xy = [](TileIndex tile) { return tile == INVALID_TILE ? std::string("-") : fmt::format("{} {}", TileX(tile), TileY(tile)); };
	const Peep &owner = _peep_world.peeps[peep];
	IConsolePrint(CC_INFO, "car,{},{},{},vehicle {},kerb {},to {},place {},{},purpose {},{}{}{},drive {}", _state_ticks.base(), peep, what,
			car.vehicle == VehicleID::Invalid() ? -1 : static_cast<int>(car.vehicle.base()), xy(car.kerb), xy(car.to), xy(car.place),
			owner.target == owner.home ? "homeward" : "out", to_underlying(owner.purpose), owner.night_shift ? "night" : "day",
			owner.work != INVALID_TILE && IsPeepRosterWorker(owner) ? " roster" : "",
			car.place != INVALID_TILE && IsTileType(car.place, TileType::Station) ? " stop" : "", car.drive);
}

/** The body @p peep drives, or invalid when the vehicle set has no cars. */
static EngineID PeepCarEngine(uint32_t peep)
{
	return VehicleSetEngine(PRIVATE_CAR_ITEMS[(PeepHash(peep, CAR_HASH_KEY) >> 16) % PRIVATE_CAR_ITEMS.size()]);
}

/** The car of @p peep, which has one out. */
static PeepCar &CarOf(uint32_t peep)
{
	return _peep_world.cars.find(peep)->second;
}

static RoadType PeepCarRoadType(EngineID engine)
{
	return Engine::Get(engine)->VehInfo<RoadVehicleInfo>().roadtype;
}

/** The paint of car @p v. Silver is ice while a company wears grey or white, since it can pass for that company's. */
CarPaint PeepCarPaint(const RoadVehicle *v)
{
	const CarPaint paint = PAINT_SHARES[v->random_bits % PAINT_SHARES.size()];
	if (paint != CarPaint::Silver) return paint;
	for (const Company *c : Company::Iterate()) {
		if (c->colour == Colours::Grey || c->colour == Colours::White) return CarPaint::Ice;
	}
	return CarPaint::Silver;
}

/** Whether @p peep has a car of its own at home, by its hash against its town's share, so nothing is saved and a town that grows only drops owners. */
bool OwnsPeepCar(uint32_t peep)
{
	const Peep &owner = _peep_world.peeps[peep];
	if (owner.Age() != PeepAge::Adult || owner.home == INVALID_TILE || owner.driver) return false;
	const Town *town = Town::GetIfValid(PeepHomeTown(owner));
	if (town == nullptr) return false;
	const uint village_or_town = town->cache.population < CAR_TOWN_RESIDENTS ? CAR_OWNERS_VILLAGE : CAR_OWNERS_TOWN;
	const uint share = town->larger_town ? CAR_OWNERS_CITY : village_or_town;
	if (PeepHash(peep, CAR_HASH_KEY) % 20 >= share) return false;
	return !_peep_world.stays.contains(peep) && !PeepPlatformDutyOf(peep).has_value();
}

/** Whether a car of @p roadtype can pull out and stop at @p tile: plain road with a straight way on and nothing a standing car would block. */
static bool IsCarKerb(TileIndex tile, RoadType roadtype)
{
	if (!IsNormalRoadTile(tile) || !HasTileAnyRoadType(tile, GetRoadTypeInfo(roadtype)->powered_roadtypes)) return false;
	const RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
	if (bits != ROAD_X && bits != ROAD_Y) return false;
	if (IsRoadHalfPieceTile(tile) || HasRoadWorks(tile) || IsMotorwayRoadTile(tile) || IsRoadLightTile(tile)) return false;
	return (GetTileTrackdirBits(tile, TransportType::Road, RoadTramType::Road) & STRAIGHT_ROAD_TRACKDIRS) != TRACKDIR_BIT_NONE;
}

/**
 * Kerbs near @p place that a walk joins to it, in the order @p peep takes them, so the owners at one building spread over them and each comes
 * back to its own. At most CAR_KERB_PAIRS.
 */
static std::vector<TileIndex> CarKerbs(uint32_t peep, TileIndex place, RoadType roadtype)
{
	std::vector<TileIndex> plain;
	TileArea around = IsTileType(place, TileType::Industry) ? Industry::GetByTile(place)->location : TileArea(place, 1, 1);
	around.Expand(CAR_KERB_TILES);
	for (const TileIndex tile : around) {
		if (IsCarKerb(tile, roadtype)) plain.push_back(tile);
	}
	std::vector<TileIndex> kerbs;
	const size_t first = plain.empty() ? 0 : (PeepHash(peep, CAR_HASH_KEY) >> 40) % plain.size();
	for (size_t i = 0; i < plain.size() && i < CAR_KERB_WALKS && kerbs.size() < CAR_KERB_PAIRS; i++) {
		const TileIndex tile = plain[(first + i) % plain.size()];
		if (VanWalkTicks(place, tile).has_value()) kerbs.push_back(tile);
	}
	return kerbs;
}

/**
 * The drive between the first pair of @p from_kerbs and @p to_kerbs that has one within CAR_LONGEST_DRIVE_TICKS, and with @p back one the other way too,
 * so nobody drives down a one-way road to a place it cannot leave.
 */
static std::optional<PeepCarWay> FindKerbRoad(const std::vector<TileIndex> &from_kerbs, const std::vector<TileIndex> &to_kerbs, RoadType roadtype, bool back)
{
	if (from_kerbs.empty() || to_kerbs.empty()) {
		_car_stats.no_kerb++;
		return std::nullopt;
	}
	for (uint pair = 0; pair < CAR_KERB_PAIRS; pair++) {
		if (pair > 0 && pair >= from_kerbs.size() && pair >= to_kerbs.size()) break;
		const TileIndex kerb = from_kerbs[pair % from_kerbs.size()];
		const TileIndex to = to_kerbs[pair % to_kerbs.size()];
		if (kerb == to || PeepVanLeastDriveTicks(DistanceManhattan(kerb, to)) > CAR_LONGEST_DRIVE_TICKS) continue;
		const std::optional<uint> drive = PeepVanDriveTicks(kerb, DiagDirection::Invalid, to, roadtype, CAR_LONGEST_DRIVE_TICKS);
		if (!drive.has_value()) continue;
		if (back && !PeepVanDriveTicks(to, DiagDirection::Invalid, kerb, roadtype, CAR_LONGEST_DRIVE_TICKS).has_value()) continue;
		return PeepCarWay{kerb, to, *drive};
	}
	_car_stats.no_road++;
	return std::nullopt;
}

const PeepCar *FindPeepCar(uint32_t peep)
{
	const auto it = _peep_world.cars.find(peep);
	return it == _peep_world.cars.end() ? nullptr : &it->second;
}

std::optional<uint32_t> PeepCarOwner(VehicleID vehicle)
{
	const auto it = _peep_world.car_drivers.find(vehicle);
	if (it == _peep_world.car_drivers.end()) return std::nullopt;
	return it->second;
}

/**
 * The way @p peep drives from @p from to @p to, none when it walks, rides or has no way.
 * @param peep The peep, whose parked car comes before anything else.
 * @param from Where it is.
 * @param to Where it goes.
 * @param ride_ticks What a ride there takes when one goes there and back, which wins unless much slower than the drive.
 * @return The kerbs and the drive between them.
 */
std::optional<PeepCarWay> FindCarWay(uint32_t peep, TileIndex from, TileIndex to, std::optional<uint64_t> ride_ticks)
{
	const EngineID engine = PeepCarEngine(peep);
	if (engine == EngineID::Invalid()) return std::nullopt;
	const RoadType roadtype = PeepCarRoadType(engine);
	if (const PeepCar *parked = FindPeepCar(peep); parked != nullptr) {
		const std::vector<TileIndex> stands = IsCarKerb(parked->kerb, roadtype) ? std::vector{parked->kerb} : CarKerbs(peep, from, roadtype);
		return FindKerbRoad(stands, CarKerbs(peep, to, roadtype), roadtype, false);
	}
	const uint distance = DistanceManhattan(from, to);
	/* Its car stands at home, so a peep out by foot or line has none to take. */
	if (from != _peep_world.peeps[peep].home || distance > PEEP_CAR_REACH_TILES || !OwnsPeepCar(peep)) return std::nullopt;
	const bool always = (PeepHash(peep, CAR_HASH_KEY) >> 8) % CAR_ALWAYS_ONE_IN == 0;
	auto good_ride = [&](uint64_t drive) { return ride_ticks.has_value() && *ride_ticks * 2 <= drive * 3; };
	if (!always && good_ride(PeepVanLeastDriveTicks(distance))) {
		_car_stats.ride_won++;
		return std::nullopt;
	}
	const std::optional<PeepCarWay> way = FindKerbRoad(CarKerbs(peep, from, roadtype), CarKerbs(peep, to, roadtype), roadtype, true);
	if (!way.has_value() || !ride_ticks.has_value()) return way;
	if (!good_ride(way->drive)) {
		_car_stats.beat_ride++;
		return way;
	}
	if (always) {
		_car_stats.always++;
		return way;
	}
	_car_stats.ride_won++;
	return std::nullopt;
}

/** #FindCarWay for the windows, which leaves the counts of the cars alone. */
std::optional<PeepCarWay> PeekCarWay(uint32_t peep, TileIndex from, TileIndex to, std::optional<uint64_t> ride_ticks)
{
	const PeepCarStats kept = _car_stats;
	const std::optional<PeepCarWay> way = FindCarWay(peep, from, to, ride_ticks);
	_car_stats = kept;
	return way;
}

/** The town whose streets a car at @p kerb fills, none outside every town. */
static TownID CarKerbTown(TileIndex kerb)
{
	const Town *town = CalcClosestTownFromTile(kerb);
	if (town == nullptr || GetTownRadiusGroup(town, kerb) == HouseZone::TownEdge) return TownID::Invalid();
	return town->index;
}

/** Cars a town's streets hold on the move, about one for 10 road tiles. */
static uint CarRoom(const Town *town)
{
	return std::max<uint>(1, town->cache.num_houses / CAR_ROOM_HOUSES);
}

/** Put @p peep, woken this tick and at @p from, in its car for @p way to its target. It walks to the kerb first. */
void SetOffByCar(uint32_t peep, TileIndex from, const PeepCarWay &way)
{
	Peep &owner = _peep_world.peeps[peep];
	const ScaledTickCounter ready = _scaled_tick_counter + VanWalkTicks(from, way.kerb).value_or(0);
	owner.state = PeepState::InCar;
	owner.place = INVALID_TILE;
	/* Its walk to the kerb shows until then. */
	owner.next_event = ready;
	PeepCar &car = _peep_world.cars[peep];
	car = PeepCar{};
	car.phase = PeepCarPhase::Waiting;
	car.kerb = way.kerb;
	car.to = way.to;
	car.place = owner.target;
	car.towns = {CarKerbTown(way.kerb), CarKerbTown(way.to)};
	car.drive = static_cast<uint16_t>(way.drive);
	car.ready = ready;
	car.since = ready;
	_peep_world.car_ready.emplace(ready, peep);
	_car_stats.set_off++;
	NoteWalkerPlaceWalk(peep, from, way.kerb, SHOP_WALK_TILES);
	TraceCar(peep, car, "set off");
}

/** Mark @p peep's car left behind while a lift takes its owner home. */
void StartPeepCarLift(uint32_t peep)
{
	PeepCar &car = _peep_world.cars[peep];
	car.phase = PeepCarPhase::Lift;
	car.to = INVALID_TILE;
	car.vehicle = VehicleID::Invalid();
	_car_stats.lifts++;
	TraceCar(peep, car, "lift");
}

/** Drop @p peep's car: its owner is home, or gone, whose car then deletes itself on its next tick. */
void ForgetPeepCar(uint32_t peep)
{
	const auto it = _peep_world.cars.find(peep);
	if (it == _peep_world.cars.end()) return;
	const PeepCar &car = it->second;
	TraceCar(peep, car, "put away");
	if (car.phase == PeepCarPhase::Driving) _peep_world.car_drivers.erase(car.vehicle);
	if (car.phase == PeepCarPhase::Waiting || car.phase == PeepCarPhase::Lost) _peep_world.car_ready.erase({car.ready, peep});
	_peep_world.cars.erase(it);
}

/** What came of a waiting car's try to pull out. */
enum class CarTry : uint8_t {
	Out,
	Later,
	Never, ///< A kerb, its road or its set is gone.
};

/** A drive under way, as the count of the cars in a town needs it. */
struct CarDrive {
	std::array<TownID, 2> towns;
	ScaledTickCounter since;
	ScaledTickCounter due; ///< When it gets to its end kerb as planned, or now once it runs late.
};

static CarDrive DriveOf(const PeepCar &car)
{
	return {car.towns, car.since, std::max(car.since + car.drive, _scaled_tick_counter)};
}

static std::vector<CarDrive> CollectCarDrives()
{
	std::vector<CarDrive> drives;
	drives.reserve(_peep_world.car_drivers.size() + 1);
	for (const auto &[vehicle, peep] : _peep_world.car_drivers) drives.push_back(DriveOf(CarOf(peep)));
	return drives;
}

/** The cars of @p drives on the streets of @p town at @p tick. Most of a long drive is on the open road, where it fills neither town. */
static uint CarsInTown(const std::vector<CarDrive> &drives, TownID town, ScaledTickCounter tick)
{
	return static_cast<uint>(std::ranges::count_if(drives, [town, tick](const CarDrive &drive) {
		const bool leaves = drive.towns[0] == town && tick < drive.since + CAR_TOWN_TICKS;
		const bool arrives = drive.towns[1] == town && tick + CAR_TOWN_TICKS > drive.due && tick < drive.due + CAR_TOWN_TICKS;
		return leaves || arrives;
	}));
}

static bool HasCarRoom(const std::vector<CarDrive> &drives, TownID id, ScaledTickCounter tick)
{
	const Town *town = Town::GetIfValid(id);
	return town == nullptr || CarsInTown(drives, id, tick) < CarRoom(town);
}

/**
 * Put waiting @p car of @p peep on the road in the lane with the quicker way, when its kerb is free, its town has room now and the one it drives to
 * has room when it gets there. It then joins @p drives.
 */
static CarTry TryPullOut(uint32_t peep, PeepCar &car, std::vector<CarDrive> &drives)
{
	const EngineID engine = PeepCarEngine(peep);
	if (engine == EngineID::Invalid()) return CarTry::Never;
	const RoadType roadtype = PeepCarRoadType(engine);
	if (!IsCarKerb(car.kerb, roadtype) || !IsCarKerb(car.to, roadtype)) return CarTry::Never;
	if (_car_hold) return CarTry::Later;
	const ScaledTickCounter arrival = _scaled_tick_counter + car.drive;
	if (!HasCarRoom(drives, car.towns[0], _scaled_tick_counter) || !HasCarRoom(drives, car.towns[1], arrival)) {
		_car_stats.wait_room++;
		return CarTry::Later;
	}
	if (HasVehicleOnTile(car.kerb, VehicleType::Road, [](const Vehicle *) { return true; })) {
		_car_stats.wait_queue++;
		return CarTry::Later;
	}
	if (!RoadVehicle::CanAllocateItem()) {
		_car_stats.wait_pool++;
		return CarTry::Later;
	}
	Trackdir lane = INVALID_TRACKDIR;
	uint quickest = UINT_MAX;
	const TrackdirBits lanes = GetTileTrackdirBits(car.kerb, TransportType::Road, RoadTramType::Road) & STRAIGHT_ROAD_TRACKDIRS;
	for (const Trackdir trackdir : SetTrackdirBitIterator(lanes)) {
		const uint most = std::min(quickest, 2 * CAR_LONGEST_DRIVE_TICKS);
		const std::optional<uint> drive = PeepVanDriveTicks(car.kerb, TrackdirToExitdir(trackdir), car.to, roadtype, most);
		if (!drive.has_value() || *drive >= quickest) continue;
		quickest = *drive;
		lane = trackdir;
	}
	if (lane == INVALID_TRACKDIR) return CarTry::Never;
	RoadVehicle *v = BuildPeepRoadVehicle(engine, OWNER_NONE, car.kerb, static_cast<uint16_t>(PeepHash(peep, CAR_HASH_KEY) >> 32));
	v->SetDestTile(car.to);
	PlaceRoadVehicleOnRoad(v, car.kerb, lane);
	InvalidateVehicleTickCaches();
	car.phase = PeepCarPhase::Driving;
	car.vehicle = v->index;
	car.drive = static_cast<uint16_t>(quickest);
	car.since = _scaled_tick_counter;
	_peep_world.car_drivers[v->index] = peep;
	drives.push_back(DriveOf(car));
	Peep &owner = _peep_world.peeps[peep];
	if (owner.purpose == PeepPurpose::Work && owner.target != owner.home) owner.skipped_days = 0;
	_car_stats.pulled_out++;
	if (owner.target == owner.home) {
		_car_stats.homeward++;
	} else {
		_car_stats.kinds[to_underlying(RideKind(peep))]++;
	}
	TraceCar(peep, car, "out");
	return CarTry::Out;
}

/** Give up waiting at the kerb: an owner a walk from home goes back in, and any other gets a lift home. */
static void GiveUpWait(uint32_t peep)
{
	const PeepCar &car = CarOf(peep);
	_car_stats.gave_up++;
	TraceCar(peep, car, "gave up");
	const TileIndex kerb = car.kerb;
	const TileIndex home = _peep_world.peeps[peep].home;
	if (DistanceManhattan(kerb, home) <= 2 * CAR_KERB_TILES && VanWalkTicks(home, kerb).has_value()) {
		StayHomeFromCar(peep);
	} else {
		LiftPeepHome(peep, kerb);
	}
}

/** Let the cars due this tick pull out, those longest due first, and send home the owners of cars that were lost. */
void StepPeepCars()
{
	auto &ready = _peep_world.car_ready;
	const ScaledTickCounter now = _scaled_tick_counter;
	if (ready.empty() || ready.begin()->first > now) return;
	std::vector<uint32_t> due;
	while (!ready.empty() && ready.begin()->first <= now) {
		due.push_back(ready.begin()->second);
		ready.erase(ready.begin());
	}
	std::vector<CarDrive> drives = CollectCarDrives();
	/* The longest waiting goes first, so a full town's cars leave in turn. */
	std::ranges::sort(due, {}, [](uint32_t peep) { return std::pair{CarOf(peep).since, peep}; });
	for (const uint32_t peep : due) {
		PeepCar &car = CarOf(peep);
		if (car.phase == PeepCarPhase::Lost) {
			LiftPeepHome(peep, car.kerb);
			continue;
		}
		const CarTry tried = TryPullOut(peep, car, drives);
		if (tried == CarTry::Out) continue;
		if (tried == CarTry::Never || now - car.since >= CAR_WAIT_TICKS) {
			GiveUpWait(peep);
			continue;
		}
		car.ready = now + CAR_RETRY_TICKS;
		ready.emplace(car.ready, peep);
	}
}

/** Park the car of @p peep, which reached its kerb, and put its owner down there. */
static void ParkPeepCar(uint32_t peep)
{
	PeepCar &car = CarOf(peep);
	const VehicleID vehicle = car.vehicle;
	_car_stats.arrived++;
	const ScaledTickCounter took = _scaled_tick_counter - car.since;
	_car_stats.plan_ticks += car.drive;
	_car_stats.drive_ticks += took;
	if (took > car.drive) _car_stats.late++;
	if (_car_trace) IConsolePrint(CC_INFO, "cardrive,{},{},plan {},took {}", _state_ticks.base(), peep, car.drive, took);
	_peep_world.car_drivers.erase(vehicle);
	car.phase = PeepCarPhase::Parked;
	car.kerb = car.to;
	car.to = INVALID_TILE;
	car.vehicle = VehicleID::Invalid();
	TraceCar(peep, car, "parked");
	const TileIndex kerb = car.kerb;
	if (_peep_world.peeps[peep].target != car.place) {
		_car_stats.drove_on++;
		DrivePeepOn(peep, kerb);
		return;
	}
	PutCarPeepDown(peep, kerb);
	NoteWalkerFromVan(peep, vehicle);
}

/** Move a car's own state on before its vehicle drives this tick. */
PeepVanAction StepPeepCar(RoadVehicle *v)
{
	const std::optional<uint32_t> owner = PeepCarOwner(v->index);
	if (!owner.has_value()) {
		delete v;
		return PeepVanAction::Gone;
	}
	const uint32_t peep = *owner;
	const PeepCar &car = CarOf(peep);
	if (_scaled_tick_counter - car.since >= CAR_GIVE_UP_TICKS) {
		LosePeepCar(v->index, v->tile, "stuck");
		return PeepVanAction::Drive;
	}
	if (!PeepVanReached(v, car.to)) return PeepVanAction::Drive;
	ParkPeepCar(peep);
	delete v;
	return PeepVanAction::Gone;
}

std::optional<TileIndex> PeepCarHaltTile(const RoadVehicle *v)
{
	const std::optional<uint32_t> owner = PeepCarOwner(v->index);
	if (!owner.has_value()) return std::nullopt;
	return CarOf(*owner).to;
}

/** The car @p id was lost at @p tile, for @p why. The next car tick sends its owner home, since this runs inside deletions too. */
void LosePeepCar(VehicleID id, TileIndex tile, std::string_view why)
{
	const auto driver = _peep_world.car_drivers.find(id);
	if (driver == _peep_world.car_drivers.end()) return;
	const uint32_t peep = driver->second;
	_peep_world.car_drivers.erase(driver);
	PeepCar &car = CarOf(peep);
	TraceCar(peep, car, why);
	car.phase = PeepCarPhase::Lost;
	car.kerb = tile;
	car.to = INVALID_TILE;
	car.vehicle = VehicleID::Invalid();
	car.ready = _scaled_tick_counter;
	_peep_world.car_ready.emplace(car.ready, peep);
	_car_stats.lost++;
}

/** Rebuild the cars' lookups. A car whose vehicle did not load is lost where it pulled out. */
void AfterLoadPeepCars()
{
	_car_stats = {};
	_peep_world.car_drivers.clear();
	_peep_world.car_ready.clear();
	for (auto &[peep, car] : _peep_world.cars) {
		if (car.phase == PeepCarPhase::Driving) {
			const RoadVehicle *v = RoadVehicle::GetIfValid(car.vehicle);
			if (v != nullptr && v->IsPrivateCar()) {
				_peep_world.car_drivers[car.vehicle] = peep;
				continue;
			}
			car.phase = PeepCarPhase::Lost;
			car.to = INVALID_TILE;
			car.vehicle = VehicleID::Invalid();
			car.ready = _scaled_tick_counter;
		}
		if (car.phase == PeepCarPhase::Waiting || car.phase == PeepCarPhase::Lost) _peep_world.car_ready.emplace(car.ready, peep);
	}
}

uint64_t PeepCarsDigest()
{
	uint64_t digest = _peep_world.cars.size();
	for (const auto &[peep, car] : _peep_world.cars) {
		digest = MixDigest(digest, (static_cast<uint64_t>(peep) << 32) | (static_cast<uint64_t>(car.phase) << 16) | car.drive);
		digest = MixDigest(digest, (static_cast<uint64_t>(car.kerb.base()) << 32) | car.to.base());
		digest = MixDigest(digest, (static_cast<uint64_t>(car.place.base()) << 32) | car.vehicle.base());
		digest = MixDigest(digest, (static_cast<uint64_t>(car.towns[0].base()) << 32) | car.towns[1].base());
		digest = MixDigest(digest, car.ready);
		digest = MixDigest(digest, car.since);
	}
	return digest;
}

/** Print the cars out and what cars did since the game loaded. */
void PrintPeepCars()
{
	std::array<uint, to_underlying(PeepCarPhase::End)> phases{};
	uint lunches = 0;
	for (const auto &[peep, car] : _peep_world.cars) {
		phases[to_underlying(car.phase)]++;
		if (car.phase == PeepCarPhase::Parked && _peep_world.peeps[peep].purpose == PeepPurpose::Lunch) lunches++;
	}
	uint owners = 0;
	for (uint32_t peep = 0; peep < _peep_world.peeps.size(); peep++) {
		if (_peep_world.peeps[peep].state != PeepState::Free && OwnsPeepCar(peep)) owners++;
	}
	const PeepCarStats &stats = _car_stats;
	IConsolePrint(CC_INFO, "cars,{} owners at home or near,waiting {},driving {},parked {},parked over lunch {},lost {},lift {}", owners, phases[to_underlying(PeepCarPhase::Waiting)],
			phases[to_underlying(PeepCarPhase::Driving)], phases[to_underlying(PeepCarPhase::Parked)], lunches, phases[to_underlying(PeepCarPhase::Lost)],
			phases[to_underlying(PeepCarPhase::Lift)]);
	IConsolePrint(CC_INFO, "cartrips,set off {},pulled out {},arrived {},drove on {},gave up {},lost {},lifts {}", stats.set_off, stats.pulled_out, stats.arrived,
			stats.drove_on, stats.gave_up, stats.lost, stats.lifts);
	const auto &kinds = stats.kinds;
	const auto out = [&kinds](PeepRideKind kind) { return kinds[to_underlying(kind)]; };
	IConsolePrint(CC_INFO, "carkinds,work {},outing {},family {},shop {},goods {},clinic {},meal {},home {}", out(PeepRideKind::Work), out(PeepRideKind::Outing),
			out(PeepRideKind::Family), out(PeepRideKind::Shop), out(PeepRideKind::Goods), out(PeepRideKind::Clinic), out(PeepRideKind::Meal), stats.homeward);
	IConsolePrint(CC_INFO, "carways,ride won {},beat the ride {},always {},no kerb {},no road {},tries with a queue {},a full town {},a full pool {}", stats.ride_won, stats.beat_ride,
			stats.always, stats.no_kerb, stats.no_road, stats.wait_queue, stats.wait_room, stats.wait_pool);
	if (stats.arrived > 0) {
		IConsolePrint(CC_INFO, "cardrives,planned {},taken {},over the plan {}", stats.plan_ticks / stats.arrived, stats.drive_ticks / stats.arrived, stats.late);
	}
	const std::vector<CarDrive> drives = CollectCarDrives();
	for (const Town *town : Town::Iterate()) {
		const uint cars = CarsInTown(drives, town->index, _scaled_tick_counter);
		if (cars == 0) continue;
		IConsolePrint(CC_INFO, "cartown,{},{} driving,room {},{} houses,{} residents", town->GetCachedName(), cars, CarRoom(town), town->cache.num_houses, town->cache.population);
	}
}

/** Print the owners in each town, and how many of them work where no walk leads. */
void PrintPeepCarOwners()
{
	struct Count {
		uint adults = 0;
		uint owners = 0;
		uint far = 0;
	};
	btree::btree_map<TownID, Count> counts;
	for (uint32_t peep = 0; peep < _peep_world.peeps.size(); peep++) {
		const Peep &owner = _peep_world.peeps[peep];
		if (owner.state == PeepState::Free || owner.Age() != PeepAge::Adult || owner.home == INVALID_TILE) continue;
		Count &count = counts[PeepHomeTown(owner)];
		count.adults++;
		if (!OwnsPeepCar(peep)) continue;
		count.owners++;
		if (owner.work != INVALID_TILE && owner.commute > 2 * PEEP_WALK_TILES) count.far++;
	}
	for (const auto &[id, count] : counts) {
		const Town *town = Town::GetIfValid(id);
		if (town == nullptr) continue;
		IConsolePrint(CC_INFO, "carowners,{},city {},{} residents,{} houses,room {},{} adults,{} owners,{} with no walk to work", town->GetCachedName(),
				town->larger_town ? 1 : 0, town->cache.population, town->cache.num_houses, CarRoom(town), count.adults, count.owners, count.far);
	}
}

/** Print the kerbs and the road of @p peep's way to work by car. */
void PrintPeepCarWay(uint32_t peep)
{
	const Peep &owner = _peep_world.peeps[peep];
	if (owner.home == INVALID_TILE || owner.work == INVALID_TILE) {
		IConsolePrint(CC_INFO, "carway,{},no job", peep);
		return;
	}
	const std::optional<PeepCarWay> way = FindCarWay(peep, owner.home, owner.work, std::nullopt);
	if (!way.has_value()) {
		IConsolePrint(CC_INFO, "carway,{},none,owns {}", peep, OwnsPeepCar(peep) ? 1 : 0);
		return;
	}
	IConsolePrint(CC_INFO, "carway,{},from {} {},to {} {},drive {}", peep, TileX(way->kerb), TileY(way->kerb), TileX(way->to), TileY(way->to), way->drive);
}

/** Count, and print the first few of, what the cars' records, their owners' states and their vehicles disagree on, for peeps_check. */
uint PeepCarsOff()
{
	uint off = 0;
	auto report = [&](uint32_t peep, std::string_view what) {
		if (off++ < 10) IConsolePrint(CC_ERROR, "Peep {}'s car: {}", peep, what);
	};
	for (const auto &[peep, car] : _peep_world.cars) {
		const PeepState state = _peep_world.peeps[peep].state;
		const bool in_car = car.phase == PeepCarPhase::Waiting || car.phase == PeepCarPhase::Driving || car.phase == PeepCarPhase::Lost;
		if (in_car != (state == PeepState::InCar)) report(peep, "its owner's state does not match its phase");
		if (state == PeepState::Home || state == PeepState::Free || state == PeepState::Stranded) report(peep, "out while its owner is home, gone or stranded");
		if ((car.phase == PeepCarPhase::Driving) != (car.vehicle != VehicleID::Invalid())) report(peep, "a vehicle without a drive or the other way round");
		if (car.phase != PeepCarPhase::Driving) continue;
		const RoadVehicle *v = RoadVehicle::GetIfValid(car.vehicle);
		if (v == nullptr || !v->IsPrivateCar() || PeepCarOwner(car.vehicle) != peep) report(peep, "its vehicle is not its own");
	}
	for (uint32_t peep = 0; peep < _peep_world.peeps.size(); peep++) {
		if (_peep_world.peeps[peep].state == PeepState::InCar && FindPeepCar(peep) == nullptr) report(peep, "its owner sits in a car that is not out");
	}
	return off;
}
