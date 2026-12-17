/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ship.h Base for ships. */

#ifndef SHIP_H
#define SHIP_H

#include <array>

#include "vehicle_base.h"
#include "water_map.h"
#include "3rdparty/cpp-ring-buffer/ring_buffer.hpp"

extern const TrackIndexArray<DiagDirectionIndexArray<DiagDirection>> _ship_search_directions;

void GetShipSpriteSize(EngineID engine, uint &width, uint &height, int &xoffs, int &yoffs, EngineImageType image_type);
WaterClass GetEffectiveWaterClass(TileIndex tile);

typedef jgr::ring_buffer<Trackdir> ShipPathCache;

/** Maximum segments of ship path cache */
static const uint8_t SHIP_PATH_CACHE_LENGTH = 32;
static const uint8_t SHIP_PATH_CACHE_MASK = (SHIP_PATH_CACHE_LENGTH - 1);
static_assert((SHIP_PATH_CACHE_LENGTH & SHIP_PATH_CACHE_MASK) == 0, ""); // Must be a power of 2

/** Ship flags. */
enum class VehicleShipFlag : uint8_t {
	SecondEndFacingForward = 0, ///< Whether the other end is facing forward. Only applies to dual-ended ships.
	Anchored = 1,               ///< Waits at anchor for a berth at #Ship::berth_station (ship_berth.cpp).
};
/** Bitset of the %VehicleShipFlag elements. */
using VehicleShipFlags = EnumBitSet<VehicleShipFlag, uint8_t>;

/**
 * All ships have this type.
 */
struct Ship final : public SpecializedVehicle<Ship, VehicleType::Ship, Vehicle> {
	TrackBits state{};                       ///< The "track" the ship is following.
	ShipPathCache cached_path{};             ///< Cached path.
	Direction rotation = Direction::Invalid; ///< Visible direction.
	VehicleShipFlags flags;                  ///< Ship-specific flags. @see VehicleShipFlags.
	int16_t rotation_x_pos = 0;              ///< NOSAVE: X Position before rotation.
	int16_t rotation_y_pos = 0;              ///< NOSAVE: Y Position before rotation.
	uint8_t lost_count = 0;                  ///< Count of number of failed pathfinder attempts
	uint8_t critical_breakdown_count = 0;    ///< Counter for the number of critical breakdowns since last service
	StationID berth_station = StationID::Invalid(); ///< Station whose berth the ship holds or waits for (ship_berth.cpp).
	TileIndex berth_tile = INVALID_TILE;     ///< Dock water part of the berth it holds, or first tile of its stretch, INVALID_TILE while it waits.
	uint8_t berth_len = 0;                   ///< Tiles of the quay or pier stretch it holds, 0 for a dock berth.
	DiagDirection berth_side = DiagDirection::Invalid; ///< From its stretch's water to the quay or pier, when #berth_len is set.
	StateTicks berth_wait{};                 ///< When it joined the wait at #berth_station, its place in line.
	IndustryID catch_industry = IndustryID::Invalid(); ///< Boat-crewed ground whose fresh catch it last loaded, which its crew works for (docs/peeps-industry.md Boat crews).
	StationID catch_station = StationID::Invalid();    ///< Station it loaded that catch at.
	bool catch_today = false;                          ///< Whether it loaded that catch since the last peep midnight, so its crew counts for the day.
	uint8_t load_cap_need = 0;               ///< Water in decimetres on the way to its next stop that capped its load at its last stop, 0 when uncapped (ship_depth.cpp).
	bool load_cap_stale = false;             ///< An order edit or a dredge while it loads left #load_cap_need to work out again at its next loading step.

	Ship(VehicleID index) : SpecializedVehicleBase(index) {}
	/** We want to 'destruct' the right class. */
	~Ship() override;

	void MarkDirty() override;
	void UpdateDeltaXY() override;
	ExpensesType GetExpenseType(bool income) const override { return income ? ExpensesType::ShipRevenue : ExpensesType::ShipRun; }
	void PlayLeaveStationSound(bool force = false) const override;
	bool IsPrimaryVehicle() const override { return this->Previous() == nullptr; }
	void GetImage(Direction direction, EngineImageType image_type, VehicleSpriteSeq *result) const override;
	Direction GetMapImageDirection() const { return this->rotation; }
	int GetDisplaySpeed() const  override{ return this->cur_speed / 2; }
	int GetDisplayMaxSpeed() const override{ return this->vcache.cached_max_speed / 2; }
	int GetEffectiveMaxSpeed() const;
	int GetDisplayEffectiveMaxSpeed() const { return this->GetEffectiveMaxSpeed() / 2; }
	int GetCurrentMaxSpeed() const override { return std::min<int>(this->GetEffectiveMaxSpeed(), this->current_order.GetMaxSpeed() * 2); }
	Money GetRunningCost() const override;
	bool IsInDepot() const override { return this->state == TRACK_BIT_DEPOT; }
	bool Tick() override;
	void OnNewDay() override;
	void OnPeriodic() override;
	Trackdir GetVehicleTrackdir() const override;
	TileIndex GetOrderStationLocation(StationID station) override;
	TileIndex GetCargoTile() const override { return this->First()->tile; }
	ClosestDepot FindClosestDepot() const override;
	void UpdateCache();
	void SetDestTile(TileIndex tile) override;
};

bool IsShipDestinationTile(TileIndex tile, StationID station);

/** Manhattan tiles from a station's docking tiles inside which a ship that finds no free berth drops anchor. */
static constexpr uint SHIP_ANCHOR_RANGE = 4;

TileIndex ShipBerthOfTile(TileIndex tile, const struct Station *st);
bool IsShipStopTile(const Ship *v, TileIndex tile, const struct Station *st, bool free_only);
bool IsShipBerthTile(const Ship *v, TileIndex tile, const struct Station *st);
bool ShipWouldAnchor(Ship *v, const struct Station *st);
bool ShipMayMoor(Ship *v, struct Station *st, TileIndex tile);
TileIndex WorkboatMooringTile(const struct Station *st, const struct Industry *farm, TileIndex landing, bool free_only);
bool ShipAnchorsBefore(Ship *v, TileIndex tile);
bool ShipStaysAtAnchor(Ship *v);
void ShipCheckBerth(Ship *v);
void ShipDropBerth(Ship *v);
void ForgetShipBerths(struct Station *st);
void InvalidateShipBerthGaps();
void ResetShipBerthGaps();
void InvalidateShipWaterBodies();
bool ShipReachesTile(const Ship *v, TileIndex tile);
/** Whether a ship at @p a needing @p need decimetres of water can sail to @p b, as #ShipReachesTile does for a ship at @p a. */
bool TilesShareWater(TileIndex a, TileIndex b, uint8_t need);
void AfterLoadShipBerths();
void BuildShipLengths();
void BuildShipHolds();
/** Holds of a ship engine from its `peeps_ship_holds/<n>` badge, each a part of its own engine, or 0 for an ordinary ship. */
uint ShipEngineHolds(EngineID engine);
/** A ship this many tiles long or more turns a tile off its quay and glides sideways onto its lane, as its hull facing the quay would reach over the deck. */
static constexpr uint SHIP_SIDEWAYS_TILES = 2;
uint ShipLengthTiles(const Ship *v);
uint ShipHullReach(const Ship *v);
bool IsNearDockPiece(TileIndex tile, uint reach);
bool ShipMooringTarget(const Ship *v, Point &target, Axis &along);
int QuayLoadTicks(const Vehicle *front, const struct Station *st, int ticks);

#endif /* SHIP_H */
