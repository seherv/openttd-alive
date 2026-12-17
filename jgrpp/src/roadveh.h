/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file roadveh.h Road vehicle states. */

#ifndef ROADVEH_H
#define ROADVEH_H

#include "ground_vehicle.hpp"
#include "engine_base.h"
#include "cargotype.h"
#include "track_func.h"
#include "road.h"
#include "road_map.h"
#include "road_bay.h"
#include "newgrf_engine.h"
#include "tile_track_func.h"
#include <array>
#include <optional>
#include <span>
#include <utility>
#include <set>
#include <map>

struct RoadVehicle;

/** Road vehicle states */
enum RoadVehicleStates : uint8_t {
	/*
	 * Lower 4 bits are used for vehicle track direction. (Trackdirs)
	 * When in a road stop (bit 5 or bit 6 set) these bits give the
	 * track direction of the entry to the road stop.
	 * As the entry direction will always be a diagonal
	 * direction (X_NE, Y_SE, X_SW or Y_NW) only bits 0 and 3
	 * are needed to hold this direction. Bit 1 is then used to show
	 * that the vehicle is using the second road stop bay.
	 * Bit 2 is then used for drive-through stops to show the vehicle
	 * is stopping at this road stop.
	 */

	/* Numeric values */
	RVSB_IN_DEPOT                = 0xFE,                      ///< The vehicle is in a depot
	RVSB_WORMHOLE                = 0xFF,                      ///< The vehicle is in a tunnel and/or bridge

	/* Bit numbers */
	RVS_USING_SECOND_BAY         =    1,                      ///< Only used while in a road stop
	RVS_ENTERED_STOP             =    2,                      ///< Only set when a vehicle has entered the stop
	RVS_DRIVE_SIDE               =    4,                      ///< Only used when retrieving move data
	RVS_IN_ROAD_STOP             =    5,                      ///< The vehicle is in a road stop
	RVS_IN_DT_ROAD_STOP          =    6,                      ///< The vehicle is in a drive-through road stop

	/* Bit sets of the above specified bits */
	RVSB_IN_ROAD_STOP            = 1 << RVS_IN_ROAD_STOP,     ///< The vehicle is in a road stop
	RVSB_IN_ROAD_STOP_END        = RVSB_IN_ROAD_STOP + TRACKDIR_END,
	RVSB_IN_DT_ROAD_STOP         = 1 << RVS_IN_DT_ROAD_STOP,  ///< The vehicle is in a drive-through road stop
	RVSB_IN_DT_ROAD_STOP_END     = RVSB_IN_DT_ROAD_STOP + TRACKDIR_END,

	RVSB_DRIVE_SIDE              = 1 << RVS_DRIVE_SIDE,       ///< The vehicle is at the opposite side of the road

	RVSB_TRACKDIR_MASK           = 0x0F,                      ///< The mask used to extract track dirs
	RVSB_ROAD_STOP_TRACKDIR_MASK = 0x09,                      ///< Only bits 0 and 3 are used to encode the trackdir for road stops
};

/** @name State information about the Road Vehicle controller.
 * @{ */
static const uint RDE_NEXT_TILE = 0x80; ///< We should enter the next tile
static const uint RDE_TURNED    = 0x40; ///< We just finished turning
/** @} */

/**
 * @name Start frames for when a vehicle enters a tile/changes its state.
 * The start frame is different for vehicles that turned around or
 * are leaving the depot as the do not start at the edge of the tile.
 * For trams there are a few different start frames as there are two
 * places where trams can turn.
 * @{
 */
static const uint RVC_DEFAULT_START_FRAME                =  0;
static const uint RVC_TURN_AROUND_START_FRAME            =  1;
static const uint RVC_DEPOT_START_FRAME                  =  6;
static const uint RVC_START_FRAME_AFTER_LONG_TRAM        = 21;
static const uint RVC_TURN_AROUND_START_FRAME_SHORT_TRAM = 16;
/** @} */

/** Stop frame for a vehicle in a drive-through stop. */
static const uint RVC_DRIVE_THROUGH_STOP_FRAME           = 11;
static const uint RVC_DEPOT_STOP_FRAME                   = 11;

/** The number of ticks a vehicle has for overtaking. */
static const uint8_t RV_OVERTAKE_TIMEOUT = 35;

/** Maximum segments of road vehicle path cache */
static const uint8_t RV_PATH_CACHE_SEGMENTS = 16;
static const uint8_t RV_PATH_CACHE_SEGMENT_MASK = (RV_PATH_CACHE_SEGMENTS - 1);
static_assert((RV_PATH_CACHE_SEGMENTS & RV_PATH_CACHE_SEGMENT_MASK) == 0, ""); // Must be a power of 2

void RoadVehUpdateCache(RoadVehicle *v, bool same_length = false);
/** The trackdirs of straight road, the only ones a road vehicle can be placed on mid-road. */
static constexpr TrackdirBits STRAIGHT_ROAD_TRACKDIRS = TrackdirBits{TRACKDIR_BIT_X_NE | TRACKDIR_BIT_X_SW | TRACKDIR_BIT_Y_SE | TRACKDIR_BIT_Y_NW};
/** The straight trackdir a road vehicle placed on plain road @p tile takes, and so the way it faces. */
Trackdir RoadVehicleStartTrackdir(TileIndex tile, RoadTramType rtt);
int PeepVanTurnCost();
Trackdir RoadVehTurnTrackdir(DiagDirection heading);
void CheckPeepVanTurnAtStop(RoadVehicle *v);
int PeepVanHaltFrame(const RoadVehicle *v, TileIndex tile, Trackdir td);
/** Whether a company van of @p engine, driving @p td on @p tile into its @p halt tile, halts on @p tile instead, behind a line before the halt tile. */
bool PeepVanHaltsBefore(EngineID engine, TileIndex tile, Trackdir td, TileIndex halt);
/** Frames a road vehicle drives on @p tile entered heading @p heading and left by @p way, a piece's own path included. */
int RoadWayFrames(RoadTramType rtt, TileIndex tile, DiagDirection heading, DiagDirection way);
void PlaceRoadVehicleOnRoad(RoadVehicle *v, TileIndex tile, Trackdir tdir);
void ReseatRoadVehiclesOnHalfPieces(TileIndex tile);
uint16_t RoadBlockedRetries(uint16_t ticks);
/** A point of a road lane, tile-local, with the facing a front has there as the frame step turns it. */
struct RoadLanePoint {
	uint8_t x;
	uint8_t y;
	Direction facing;
};
/**
 * Walks the road lane on @p tile a front drives entering heading @p heading and leaving heading @p way, or its turn round
 * there where @p way reverses @p heading and the road is two-way, turning it as the frame step does from @p facing.
 * @param[in,out] last The front's last point in world units, if any, so the first step onto the tile turns it too.
 * @param[out] points The lane's points, as many as fit.
 * @param[out] count How many points were written.
 * @param overtaking RVSB_DRIVE_SIDE for the overtaking lane, else 0.
 * @return The facing at the lane's last point.
 */
Direction WalkRoadLane(TileIndex tile, DiagDirection heading, DiagDirection way, Direction facing, std::optional<std::pair<int, int>> &last, std::span<RoadLanePoint> points, uint &count, uint8_t overtaking = 0);
void GetRoadVehSpriteSize(EngineID engine, uint &width, uint &height, int &xoffs, int &yoffs, EngineImageType image_type);
void CheckRoadVehTurnAtStop(RoadVehicle *v, OrderType order_type_before, DestinationID order_dest_before);
/** Road vehicle turns at stops counted for the test console. Not saved, and no game state reads them. */
struct RoadVehTurnStats {
	uint64_t checks = 0; ///< Orders advanced, or depot sends, at a stop where the vehicle may turn.
	uint64_t chosen = 0; ///< Checks whose best path started with the turn.
	uint64_t turned = 0; ///< Turns started on a drive-through stop tile, the Turn around button's included.
	uint64_t refused = 0; ///< Chosen turns that a tram's track or an overtaking start did not let happen.
	uint64_t buttons = 0; ///< Turn around commands.
	std::map<VehicleID, uint32_t> vehicle_turns; ///< Turns on a drive-through stop tile by each vehicle.
	std::array<uint64_t, 3> joint_turns{}; ///< Parts' turn backs at a junction's joint: on a mixed tile's straight, its piece, a V tile's piece.
	uint64_t joint_jumps = 0; ///< Steps over one unit as a part starts or leaves a turn back at a joint.
	uint64_t piece_jumps = 0; ///< Steps over one unit within a tile with half-tile pieces, but for the hops below.
	uint64_t piece_hops = 0; ///< Those steps right after a re-seat or lane change left no frame a unit away.
	std::set<VehicleID> hopping; ///< Parts a re-seat or lane change left with no frame a unit away, until their next step.
};
uint CountJointTurnJumps(uint &checked);
TrackdirBits JointTurnLeaveTrackdirs(TileIndex tile, uint8_t state, uint frame);
extern RoadVehTurnStats _road_veh_turn_stats;

struct RoadVehPathCache {
	std::array<TileIndex, RV_PATH_CACHE_SEGMENTS> tile;
	std::array<Trackdir, RV_PATH_CACHE_SEGMENTS> td;
	uint32_t layout_ctr = 0;
	uint8_t start = 0;
	uint8_t count = 0;

	inline bool empty() const { return this->count == 0; }
	inline uint8_t size() const { return this->count; }
	inline bool full() const { return this->count >= RV_PATH_CACHE_SEGMENTS; }

	inline void clear()
	{
		this->start = 0;
		this->count = 0;
	}

	inline TileIndex front_tile() const { return this->tile[this->start]; }
	inline Trackdir front_td() const { return this->td[this->start]; }

	inline uint8_t back_index() const { return (this->start + this->count - 1) & RV_PATH_CACHE_SEGMENT_MASK; }
	inline TileIndex back_tile() const { return this->tile[this->back_index()]; }
	inline Trackdir back_td() const { return this->td[this->back_index()]; }

	/* push an item to the front of the ring, if the ring is already full, the back item is overwritten */
	inline void push_front(TileIndex tile, Trackdir td)
	{
		this->start = (this->start - 1) & RV_PATH_CACHE_SEGMENT_MASK;
		if (!this->full()) this->count++;
		this->tile[this->start] = tile;
		this->td[this->start] = td;
	}

	inline void pop_front()
	{
		this->start = (this->start + 1) & RV_PATH_CACHE_SEGMENT_MASK;
		this->count--;
	}

	inline void pop_back()
	{
		this->count--;
	}
};

enum RoadVehicleFlags {
	RVF_ON_LEVEL_CROSSING             = 0, ///< One or more parts of this road vehicle are on a level crossing
	RVF_SCENE_LINE_LET_IN             = 1, ///< A lit junction scene's light let the front past its stop line on the front's tile (SceneHoldLine), until the front leaves the tile
	RVF_BOX_IN_VALID                  = 2, ///< RVF_BOX_IN_SLOT holds the slot a lit two-tile scene box let the front in by, until its last part leaves the box
	RVF_BOX_IN_SLOT                   = 3, ///< First of the two bits of that slot
	RVF_SCENE_TURN_LET_IN             = 5, ///< That line let a road vehicle's front in for a turn back short of the lit tile, which sweeps only its own arm, until its last part has turned
	RVF_LIGHT_HELD                    = 6, ///< The front stands held by a light at its line, or blocked in the queue behind one held, so its blocked count never reaches the backstop
};
static constexpr uint8_t RVF_BOX_IN_MASK = 0x1C;

/** The slot a lit two-tile scene box let a vehicle in by, from its front's @p rvflags. */
inline std::optional<DiagDirection> GetRoadVehBoxInSlot(uint8_t rvflags)
{
	if (!HasBit(rvflags, RVF_BOX_IN_VALID)) return std::nullopt;
	return static_cast<DiagDirection>(GB(rvflags, RVF_BOX_IN_SLOT, 2));
}

inline void SetRoadVehBoxInSlot(uint8_t &rvflags, std::optional<DiagDirection> slot)
{
	rvflags &= ~RVF_BOX_IN_MASK;
	if (!slot.has_value()) return;
	SetBit(rvflags, RVF_BOX_IN_VALID);
	SB(rvflags, RVF_BOX_IN_SLOT, 2, to_underlying(*slot));
}

/**
 * Buses, trucks and trams belong to this class.
 */
struct RoadVehicle final : public GroundVehicle<RoadVehicle, VehicleType::Road> {
	uint8_t state = 0;                                 ///< @see RoadVehicleStates
	uint8_t frame = 0;
	uint16_t blocked_ctr = 0;
	uint8_t overtaking = 0;                            ///< Set to #RVSB_DRIVE_SIDE when overtaking, otherwise 0.
	uint8_t overtaking_ctr = 0;                        ///< The length of the current overtake attempt.
	std::unique_ptr<RoadVehPathCache> cached_path{};   ///< Cached path.
	RoadTypes compatible_roadtypes{};                  ///< Roadtypes this consist is powered on.
	uint16_t crashed_ctr = 0;                          ///< Animation counter when the vehicle has crashed. @see RoadVehIsCrashed
	uint8_t reverse_ctr = 0;
	uint8_t critical_breakdown_count = 0;              ///< Counter for the number of critical breakdowns since last service
	uint8_t rvflags = 0;                               ///< Road vehicle flags

	RoadType roadtype{};                               ///< Roadtype of this vehicle.
	LayByShift bay_shift{};                            ///< How far the vehicle is drawn moved into a lay-by, already applied to its sprite and sort box in bounds. Not saved.
	LayByShift peel_drift{};                           ///< How far the vehicle is drawn drifted across a long peel's taper, already applied to its sprite and sort box in bounds. Not saved.
	TileIndex bay_tile = INVALID_TILE;                 ///< The lay-by stop tile the vehicle last headed for or stood at, so it draws through another stop of that station unshifted. Not saved.
	StationID layby_station = StationID::Invalid();    ///< The station whose lay-by the front stands in, clear of its lane, else invalid.
	uint8_t layby_wait = 0;                            ///< Ticks the front has waited in its lay-by for a gap to pull out.

	RoadVehicle(VehicleID index) : GroundVehicleBase(index) {}
	/** We want to 'destruct' the right class. */
	~RoadVehicle() override
	{
		/* The turn stats key on the index, which the next vehicle built takes over. */
		if (!CleaningPool()) {
			_road_veh_turn_stats.vehicle_turns.erase(this->index);
			_road_veh_turn_stats.hopping.erase(this->index);
			_layby_stats.last_passed.erase(this->index);
		}
		this->PreDestructor();
	}

	friend struct GroundVehicle<RoadVehicle, VehicleType::Road>; // GroundVehicle needs to use the acceleration functions defined at RoadVehicle.

	void MarkDirty() override;
	void UpdateDeltaXY() override;
	bool UpdateBayShift();
	ExpensesType GetExpenseType(bool income) const override { return income ? ExpensesType::RoadVehRevenue : ExpensesType::RoadVehRun; }
	bool IsPrimaryVehicle() const override { return this->IsFrontEngine(); }
	void GetImage(Direction direction, EngineImageType image_type, VehicleSpriteSeq *result) const override;
	int GetDisplaySpeed() const override { return this->gcache.last_speed / 2; }
	int GetDisplayMaxSpeed() const override { return this->vcache.cached_max_speed / 2; }
	Money GetRunningCost() const override;
	int GetDisplayImageWidth(Point *offset = nullptr) const;
	bool IsInDepot() const override { return this->state == RVSB_IN_DEPOT; }
	bool Tick() override;
	void OnNewDay() override;
	void OnPeriodic() override;
	uint Crash(bool flooded = false) override;
	Trackdir GetVehicleTrackdir() const override;
	TileIndex GetOrderStationLocation(StationID station) override;
	ClosestDepot FindClosestDepot() const override;

	bool IsBus() const;

	int GetCurrentMaxSpeed() const override;
	int GetEffectiveMaxSpeed() const;
	int GetDisplayEffectiveMaxSpeed() const { return this->GetEffectiveMaxSpeed() / 2; }
	/** Speeds up toward @p max_speed, never past @p stop_cap, and brakes down to @p stop_cap at up to twice @p braking a tick. */
	int UpdateSpeed(int max_speed, int stop_cap, int braking);
	void SetDestTile(TileIndex tile) override;

	inline bool IsRoadVehicleOnLevelCrossing() const
	{
		if (_roadtypes_non_train_colliding.Test(this->roadtype)) return false;
		for (const RoadVehicle *u = this; u != nullptr; u = u->Next()) {
			if (IsLevelCrossingTile(u->tile)) return true;
		}
		return false;
	}

	inline bool IsRoadVehicleStopped() const
	{
		if (!this->vehstatus.Test(VehState::Stopped)) return false;
		return !this->IsRoadVehicleOnLevelCrossing();
	}

	inline uint GetOvertakingCounterThreshold() const
	{
		return RV_OVERTAKE_TIMEOUT + (this->gcache.cached_total_length / 2) - (VEHICLE_LENGTH / 2);
	}

	void SetRoadVehicleOvertaking(uint8_t overtaking);

	inline RoadVehPathCache &GetOrCreatePathCache()
	{
		if (!this->cached_path) this->cached_path.reset(new RoadVehPathCache());
		return *this->cached_path;
	}

protected: // These functions should not be called outside acceleration code.

	/**
	 * Allows to know the power value that this vehicle will use.
	 * @return Power value from the engine in HP, or zero if the vehicle is not powered.
	 */
	inline uint16_t GetPower() const
	{
		/* Power is not added for articulated parts */
		if (!this->IsArticulatedPart()) {
			/* Road vehicle power is in units of 10 HP. */
			return 10 * GetVehicleProperty(this, PROP_ROADVEH_POWER, RoadVehInfo(this->engine_type)->power);
		}
		return 0;
	}

	/**
	 * Returns a value if this articulated part is powered.
	 * @return Zero, because road vehicles don't have powered parts.
	 */
	inline uint16_t GetPoweredPartPower() const
	{
		return 0;
	}

	/**
	 * Allows to know the weight value that this vehicle will use (excluding cargo).
	 * @return Weight value from the engine in tonnes.
	 */
	inline uint16_t GetWeightWithoutCargo() const
	{
		uint16_t weight = 0;

		/* Vehicle weight is not added for articulated parts. */
		if (!this->IsArticulatedPart()) {
			/* Road vehicle weight is in units of 1/4 t. */
			weight += GetVehicleProperty(this, PROP_ROADVEH_WEIGHT, RoadVehInfo(this->engine_type)->weight) / 4;

			/*
			 * TODO: DIRTY HACK: at least 1 for realistic accelerate
			 */
			if (weight == 0) weight = 1;
		}

		return weight;
	}

	/**
	 * Allows to know the weight value that this vehicle will use (cargo only).
	 * @return Weight value from the engine in tonnes.
	 */
	inline uint16_t GetCargoWeight() const
	{
		return CargoSpec::Get(this->cargo_type)->WeightOfNUnits(this->cargo.StoredCount());
	}

	/**
	 * Allows to know the weight value that this vehicle will use.
	 * @return Weight value from the engine in tonnes.
	 */
	inline uint16_t GetWeight() const
	{
		return this->GetWeightWithoutCargo() + this->GetCargoWeight();
	}

	/**
	 * Calculates the weight value that this vehicle will have when fully loaded with its current cargo.
	 * @return Weight value in tonnes.
	 */
	uint16_t GetMaxWeight() const override;

	/**
	 * Allows to know the tractive effort value that this vehicle will use.
	 * @return Tractive effort value from the engine.
	 */
	inline uint8_t GetTractiveEffort() const
	{
		/* The tractive effort coefficient is in units of 1/256.  */
		return GetVehicleProperty(this, PROP_ROADVEH_TRACTIVE_EFFORT, RoadVehInfo(this->engine_type)->tractive_effort);
	}

	/**
	 * Gets the area used for calculating air drag.
	 * @return Area of the engine in m^2.
	 */
	inline uint8_t GetAirDragArea() const
	{
		return 6;
	}

	/**
	 * Gets the air drag coefficient of this vehicle.
	 * @return Air drag value from the engine.
	 */
	inline uint8_t GetAirDrag() const
	{
		return RoadVehInfo(this->engine_type)->air_drag;
	}

	/**
	 * Checks the current acceleration status of this vehicle.
	 * @return Acceleration status.
	 */
	inline AccelStatus GetAccelerationStatus() const
	{
		return this->IsRoadVehicleStopped() ? AS_BRAKE : AS_ACCEL;
	}

	/**
	 * Calculates the current speed of this vehicle.
	 * @return Current speed in km/h-ish.
	 */
	inline uint16_t GetCurrentSpeed() const
	{
		return this->cur_speed / 2;
	}

	/**
	 * Returns the rolling friction coefficient of this vehicle.
	 * @return Rolling friction coefficient in [1e-4].
	 */
	inline uint32_t GetRollingFriction() const
	{
		/* Trams have a slightly greater friction coefficient than trains.
		 * The rest of road vehicles have bigger values. */
		uint32_t coeff = RoadTypeIsTram(this->roadtype) ? 40 : 75;
		/* The friction coefficient increases with speed in a way that
		 * it doubles at 128 km/h, triples at 256 km/h and so on. */
		return coeff * (128 + this->GetCurrentSpeed()) / 128;
	}

	/**
	 * Allows to know the acceleration type of a vehicle.
	 * @return \c VehicleAccelerationModel::Normal, road vehicles always use a normal acceleration method.
	 */
	inline VehicleAccelerationModel GetAccelerationType() const
	{
		return VehicleAccelerationModel::Normal;
	}

	/**
	 * Gets the maximum speed allowed by the track for this vehicle.
	 * @return Since roads don't limit road vehicle speed, it returns always zero.
	 */
	inline uint16_t GetMaxTrackSpeed() const
	{
		return GetRoadTypeInfo(GetRoadType(this->tile, GetRoadTramType(this->roadtype)))->max_speed;
	}

	/**
	 * Checks if the vehicle is at a tile that can be sloped.
	 * @return True if the tile can be sloped.
	 */
	inline bool TileMayHaveSlopedTrack() const
	{
		TrackBits trackbits = TrackdirBitsToTrackBits(GetTileTrackdirBits(this->tile, TransportType::Road, GetRoadTramType(this->roadtype)));

		return trackbits == TRACK_BIT_X || trackbits == TRACK_BIT_Y;
	}

	/**
	 * Road vehicles have to use GetSlopePixelZ() to compute their height
	 * if they are reversing because in that case, their direction
	 * is not parallel with the road. It is safe to return \c true
	 * even if it is not reversing.
	 * @return are we (possibly) reversing?
	 */
	inline bool HasToUseGetSlopePixelZ()
	{
		const RoadVehicle *rv = this->First();

		/* Check if this vehicle is in the same direction as the road under.
		 * We already know it has either GroundVehicleFlag::GoingUp or GroundVehicleFlag::GoingDown set. */

		if (rv->state <= RVSB_TRACKDIR_MASK && IsReversingRoadTrackdir((Trackdir)rv->state)) {
			/* If the first vehicle is reversing, this vehicle may be reversing too
			 * (especially if this is the first, and maybe the only, vehicle).*/
			return true;
		}

		while (rv != this) {
			/* If any previous vehicle has different direction,
			 * we may be in the middle of reversing. */
			if (this->direction != rv->direction) return true;
			rv = rv->Next();
		}

		return false;
	}
};

/** Frame of drive-through stop @p tile, driven on @p td, where front @p v stops for its order: behind the line before a crosswalk beyond (DriveThroughStopLine), else the stock frame. */
int DriveThroughStopFrame(const RoadVehicle *v, TileIndex tile, Trackdir td);
/** Hundredths of a unit from drive-through stop @p tile's exit edge on @p td back to where a @p rtt front stops there for @p line (DriveThroughStopFrame), the stock frame for none. */
int DriveThroughStopFrontUnits(TileIndex tile, Trackdir td, RoadTramType rtt, std::optional<int> line);

#endif /* ROADVEH_H */
