/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_cmd.cpp Commands related to road tiles. */

#include "stdafx.h"
#include <numbers>
#include "clear_map.h"
#include "road.h"
#include "road_internal.h"
#include "viewport_func.h"
#include "command_func.h"
#include "company_func.h"
#include "pathfinder/yapf/yapf_cache.h"
#include "depot_base.h"
#include "depot_bridge.h"
#include "depot_look.h"
#include "newgrf.h"
#include "autoslope.h"
#include "tunnelbridge_map.h"
#include "string_func.h"
#include "strings_func.h"
#include "vehicle_func.h"
#include "sound_func.h"
#include "tunnelbridge.h"
#include "cheat_type.h"
#include "effectvehicle_func.h"
#include "effectvehicle_base.h"
#include "elrail_func.h"
#include "roadveh.h"
#include "train.h"
#include "town.h"
#include "company_base.h"
#include "core/random_func.hpp"
#include "core/container_func.hpp"
#include "newgrf_debug.h"
#include "newgrf_railtype.h"
#include "newgrf_roadtype.h"
#include "newgrf_roadstop.h"
#include "object_base.h"
#include "date_func.h"
#include "genworld.h"
#include "company_gui.h"
#include "road_cmd.h"
#include "motorway.h"
#include "road_yard.h"
#include "road_func.h"
#include "roadstop_base.h"
#include "scope.h"
#include "landscape_cmd.h"
#include "rail_cmd.h"
#include "economy_func.h"
#include "maintenance_func.h"
#include "tile_cmd.h"
#include "road_layout_func.h"
#include "peeps/peep.h"
#include "peeps/peep_town.h"

#include "table/strings.h"
#include "table/roadtypes.h"

#include "road_bay.h"
#include "road_light.h"
#include "road_trial.h"
#include "drag_ghost.h"
#include "half_tile_run.h"
#include "night_lights.h"
#include "safeguards.h"

extern CommandCost IsRoadStopBridgeAboveOK(TileIndex tile, const RoadStopSpec *spec, StationType station_type, bool drive_through, bool yard, bool road, DiagDirection entrance, BridgeAboveInfo bridge_above);

/** Helper type for lists/vectors of road vehicles */
typedef std::vector<RoadVehicle *> RoadVehicleList;

RoadTypeInfo _roadtypes[ROADTYPE_END];
std::vector<RoadType> _sorted_roadtypes; ///< Sorted list of road types.

RoadTypes _roadtypes_hidden_mask; ///< Bitset of hidden roadtypes.
RoadTypes _roadtypes_road; ///< Bitset of road roadtypes.
RoadTypes _roadtypes_tram; ///< Bitset of tram roadtypes.

std::array<RoadTypes, RTCM_END> _collision_mode_roadtypes;
RoadTypes _roadtypes_non_train_colliding;

/**
 * Reset all road type information to its default values.
 */
void ResetRoadTypes()
{
	static_assert(std::size(_original_roadtypes) <= std::size(_roadtypes));

	auto insert = std::copy(std::begin(_original_roadtypes), std::end(_original_roadtypes), std::begin(_roadtypes));
	std::fill(insert, std::end(_roadtypes), RoadTypeInfo{});

	_roadtypes_hidden_mask = {};
	_roadtypes_road = {ROADTYPE_ROAD};
	_roadtypes_tram = {ROADTYPE_TRAM};
	InvalidateTownRoadTypes();
}

void ResolveRoadTypeGUISprites(RoadTypeInfo *rti)
{
	SpriteID cursors_base = GetCustomRoadSprite(rti, INVALID_TILE, RoadSpriteType::UI);
	if (cursors_base != 0) {
		rti->gui_sprites.build_y_road = cursors_base +  0;
		rti->gui_sprites.build_x_road = cursors_base +  1;
		rti->gui_sprites.auto_road    = cursors_base +  2;
		rti->gui_sprites.build_depot  = cursors_base +  3;
		rti->gui_sprites.build_tunnel = cursors_base +  4;
		rti->gui_sprites.convert_road = cursors_base +  5;
		rti->cursor.road_swne         = cursors_base +  6;
		rti->cursor.road_nwse         = cursors_base +  7;
		rti->cursor.autoroad          = cursors_base +  8;
		rti->cursor.depot             = cursors_base +  9;
		rti->cursor.tunnel            = cursors_base + 10;
		rti->cursor.convert_road      = cursors_base + 11;
	}
}

/**
 * Compare roadtypes based on their sorting order.
 * @param first  The roadtype to compare to.
 * @param second The roadtype to compare.
 * @return True iff the first should be sorted before the second.
 */
static bool CompareRoadTypes(const RoadType &first, const RoadType &second)
{
	if (RoadTypeIsRoad(first) == RoadTypeIsRoad(second)) {
		return GetRoadTypeInfo(first)->sorting_order < GetRoadTypeInfo(second)->sorting_order;
	}
	return RoadTypeIsTram(first) < RoadTypeIsTram(second);
}

/**
 * Resolve sprites of custom road types
 */
void InitRoadTypes()
{
	_sorted_roadtypes.clear();
	for (RoadTypeInfo &rti : _roadtypes) {
		RoadType rt = rti.Index();

		ResolveRoadTypeGUISprites(&rti);
		_roadtypes_hidden_mask.Set(rt, rti.flags.Test(RoadTypeFlag::Hidden));
		/* NML cannot set the extra flags. Scripts would build it as a two-way road, and towns would join it. */
		if (IsMotorwayRoadType(rt)) rti.extra_flags.Set({RoadTypeExtraFlag::NotAvailableAiGs, RoadTypeExtraFlag::NoTownModification});

		if (rti.label.Empty()) continue;
		_sorted_roadtypes.push_back(rt);
	}
	std::sort(_sorted_roadtypes.begin(), _sorted_roadtypes.end(), CompareRoadTypes);
	InvalidateTownRoadTypes();

	extern void ClearPublicRoadsWindowSelectedPublicRoadsType();
	ClearPublicRoadsWindowSelectedPublicRoadsType();
}

void InitRoadTypesCaches()
{
	_collision_mode_roadtypes.fill({});
	_roadtypes_non_train_colliding = {};

	for (RoadType rt : EnumRange(ROADTYPE_END)) {
		const RoadTypeInfo &rti = _roadtypes[rt];
		_collision_mode_roadtypes[rti.collision_mode].Set(rt);
		if (rti.extra_flags.Test(RoadTypeExtraFlag::NoTrainCollision)) _roadtypes_non_train_colliding.Set(rt);
	}
}

/**
 * Allocate a new road type label.
 * @param label The label of the road type.
 * @param rtt Whether it's a road or tram type.
 * @return The allocated road type, or \c INVALID_ROADTYPE upon failures.
 */
RoadType AllocateRoadType(RoadTypeLabel label, RoadTramType rtt)
{
	auto it = std::ranges::find(_roadtypes, RoadTypeLabel{}, &RoadTypeInfo::label);
	if (it == std::end(_roadtypes)) return INVALID_ROADTYPE;

	RoadTypeInfo &rti = *it;
	RoadType rt = rti.Index();

	/* Set up new road type based on default tram or road. */
	rti = _original_roadtypes[(rtt == RoadTramType::Tram) ? ROADTYPE_TRAM : ROADTYPE_ROAD];
	rti.label = label;
	rti.alternate_labels.clear();
	rti.flags = {};
	rti.extra_flags = {};
	rti.collision_mode = RTCM_NORMAL;
	rti.introduction_date = CalTime::INVALID_DATE;

	/* Make us compatible with ourself. */
	rti.powered_roadtypes = rt;

	/* We also introduce ourself. */
	rti.introduces_roadtypes = rt;

	/* Default sort order; order of allocation, but with some
	 * offsets so it's easier for NewGRF to pick a spot without
	 * changing the order of other (original) road types.
	 * The << is so you can place other roadtypes in between the
	 * other roadtypes, the 7 is to be able to place something
	 * before the first (default) road type. */
	rti.sorting_order = rt << 2 | 7;

	/* Set bitmap of road/tram types */
	_roadtypes_road.Set(rt, rtt == RoadTramType::Road);
	_roadtypes_tram.Set(rt, rtt == RoadTramType::Tram);

	return rt;
}

/**
 * Verify whether a road vehicle has been built.
 * @return \c true if at least one road vehicle has been built, \c false if not
 */
bool RoadVehiclesAreBuilt()
{
	return !RoadVehicle::Iterate().empty();
}

/**
 * Verify whether a road vehicle has been built and is not in a depot.
 * @return \c true if at least one road vehicle has been built and is not in a depot, \c false if not
 */
bool RoadVehiclesExistOutsideDepots()
{
	for (const RoadVehicle *rv : RoadVehicle::IterateFrontOnly()) {
		if (rv->IsFrontEngine() && !rv->IsChainInDepot()) return true;
	}
	return false;
}

/** The one-way directions of road on @p tile: a plain road's, a drive-through stop's or a road bridge's. */
DisallowedRoadDirections GetOneWayRoadTileDisallowedRoadDirections(TileIndex tile)
{
	if (IsNormalRoadTile(tile)) return GetDisallowedRoadDirections(tile);
	if (IsDriveThroughStopTile(tile)) return GetDriveThroughStopDisallowedRoadDirections(tile);
	if (IsRoadBridgeTile(tile)) return GetBridgeDisallowedRoadDirections(tile);
	return DRD_NONE;
}

static DiagDirection OneWaySideJunctionRoadRoadBitsToDiagDir(RoadBits bits)
{
	/*
	 * Drive on left missing bit:
	 * ROAD_SE (bit 2) -> DiagDirection::NE (0)
	 * ROAD_SW (bit 1) -> DiagDirection::SE (1)
	 * ROAD_NW (bit 0) -> DiagDirection::SW (2)
	 * ROAD_NE (bit 3) -> DiagDirection::NW (3)
	 */
	uint8_t bit = FindFirstBit((bits ^ ROAD_ALL).base());
	bit ^= 3;
	return (DiagDirection)((bit + 3 + (to_underlying(_settings_game.vehicle.road_side) * 2)) % 4);
}

inline bool IsOneWaySideJunctionRoadDRDsPresent(TileIndex tile, DiagDirection dir)
{
	const DiagDirectionIndexArray<DisallowedRoadDirections> diagdir_to_drd = { DRD_NORTHBOUND, DRD_NORTHBOUND, DRD_SOUTHBOUND, DRD_SOUTHBOUND };

	TileIndexDiffC ti = TileIndexDiffCByDiagDir(dir);
	TileIndex ahead = AddTileIndexDiffCWrap(tile, ti);
	if (ahead == INVALID_TILE || GetOneWayRoadTileDisallowedRoadDirections(ahead) != diagdir_to_drd[dir]) return false;
	TileIndex behind = AddTileIndexDiffCWrap(tile, { (int16_t)(-ti.x), (int16_t)(-ti.y) });
	if (behind == INVALID_TILE || GetOneWayRoadTileDisallowedRoadDirections(behind) != diagdir_to_drd[dir]) return false;
	return true;
}

inline bool IsRoadCachedOneWayStateInterpolatableTile(TileIndex tile)
{
	return !IsTileType(tile, TileType::Station) || IsRoadWaypointTile(tile);
}

static btree::btree_set<TileIndex> _road_cache_one_way_state_pending_tiles;
static btree::btree_set<TileIndex> _road_cache_one_way_state_pending_interpolate_tiles;
static bool _defer_update_road_cache_one_way_state = false;
bool _mark_tile_dirty_on_road_cache_one_way_state_update = false;

static void RefreshTileOnCachedOneWayStateChange(TileIndex tile)
{
	if (IsAnyRoadStopTile(tile) && IsCustomRoadStopSpecIndex(tile)) {
		MarkTileGroundDirtyByTile(tile, VMDF_NOT_MAP_MODE);
		return;
	}
	if (unlikely(_mark_tile_dirty_on_road_cache_one_way_state_update)) {
		MarkTileGroundDirtyByTile(tile, VMDF_NOT_MAP_MODE);
		return;
	}
}

static void UpdateTileRoadCachedOneWayState(TileIndex tile)
{
	RefreshTileOnCachedOneWayStateChange(tile);

	/* A piece's way is its own, in a straight's encoding. A junction tile's turns are left to its track status. */
	if (IsRoadHalfPieceTile(tile) && GetRoadHalfPieceWay(tile).Any() && GetRoadHalfPieceWayTrack(tile) != INVALID_TRACK) {
		SetRoadCachedOneWayState(tile, IsRoadHalfPieceJunctionTile(tile) ? RCOWS_NORMAL : static_cast<RoadCachedOneWayState>(GetRoadHalfPieceWay(tile).base()));
		return;
	}

	DisallowedRoadDirections drd = GetOneWayRoadTileDisallowedRoadDirections(tile);
	if (drd != DRD_NONE) {
		SetRoadCachedOneWayState(tile, (RoadCachedOneWayState)drd.base());
		return;
	}
	if (IsNormalRoadTile(tile)) {
		RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
		if (HasExactlyOneBit(bits ^ ROAD_ALL)) {
			DiagDirection dir = OneWaySideJunctionRoadRoadBitsToDiagDir(bits);
			/* A motorway or a town's avenue also joins on the side away from the kerb, where its traffic runs the other way past the missing bit (DESIGN.md Highways, Avenues). */
			const bool far_side_road = IsMotorwayRoadType(GetRoadTypeRoad(tile)) || IsRoadOwner(tile, RoadTramType::Road, OWNER_TOWN);
			const bool distant = far_side_road && !IsOneWaySideJunctionRoadDRDsPresent(tile, dir) && IsOneWaySideJunctionRoadDRDsPresent(tile, ReverseDiagDir(dir));
			if (distant || IsOneWaySideJunctionRoadDRDsPresent(tile, dir)) {
				DiagDirection side_dir = (DiagDirection)((to_underlying(dir) + 3 + (to_underlying(_settings_game.vehicle.road_side) * 2)) % 4);
				TileIndexDiffC ti = TileIndexDiffCByDiagDir(side_dir);
				TileIndex side = AddTileIndexDiffCWrap(tile, ti);

				const DiagDirectionIndexArray<DisallowedRoadDirections> diagdir_to_drd = { DRD_SOUTHBOUND, DRD_SOUTHBOUND, DRD_NORTHBOUND, DRD_NORTHBOUND };
				const bool no_exit = (GetOneWayRoadTileDisallowedRoadDirections(side) & diagdir_to_drd[side_dir]).Any();
				if (distant) {
					SetRoadCachedOneWayState(tile, no_exit ? RCOWS_SIDE_JUNCTION_FAR_NO_EXIT : RCOWS_SIDE_JUNCTION_FAR);
				} else {
					SetRoadCachedOneWayState(tile, no_exit ? RCOWS_SIDE_JUNCTION_NO_EXIT : RCOWS_SIDE_JUNCTION);
				}
				return;
			}
		}
	}
	if (IsRoadCachedOneWayStateInterpolatableTile(tile)) _road_cache_one_way_state_pending_interpolate_tiles.insert(tile);
	SetRoadCachedOneWayState(tile, RCOWS_NORMAL);
}

/* Do not re-order, see: RoadCachedOneWayState */
enum InterpolateRoadResult {
	IRR_NONE,
	IRR_OUT,
	IRR_IN
};

static TileIndex InterpolateRoadFollowTileStep(TileIndex tile, uint8_t bit)
{
	DiagDirection outgoing = (DiagDirection)(bit ^ 3);
	if (IsTileType(tile, TileType::TunnelBridge) && GetTunnelBridgeDirection(tile) == outgoing) {
		return GetOtherTunnelBridgeEnd(tile);
	}
	TileIndexDiffC ti = TileIndexDiffCByDiagDir(outgoing);
	TileIndex next = AddTileIndexDiffCWrap(tile, ti);
	if (next == INVALID_TILE) return INVALID_TILE;
	if (IsTileType(next, TileType::TunnelBridge) && GetTunnelBridgeDirection(next) == ReverseDiagDir(outgoing)) {
		return INVALID_TILE;
	}
	return next;
}

/**
 * The one-way directions a cached state chain leaving its tile by road bit @p bit reads on @p next. A piece with a way
 * set reads as the straight whose way leads the same way out of or into the chain (DESIGN.md Diagonal roads, One-way runs).
 */
static DisallowedRoadDirections ChainOneWayDirections(TileIndex next, uint8_t bit)
{
	if (!IsRoadHalfPieceTile(next) || IsRoadHalfPieceJunctionTile(next) || GetRoadHalfPieceWayTrack(next) == INVALID_TRACK) return GetOneWayRoadTileDisallowedRoadDirections(next);
	const DisallowedRoadDirections way = GetRoadHalfPieceWay(next);
	if (way.None() || way == DRD_BOTH) return way;
	const Track track = GetRoadHalfPieceWayTrack(next);
	const DiagDirection entry = ReverseDiagDir(static_cast<DiagDirection>(bit ^ 3));
	const Trackdir along = TrackToTrackdir(track);
	const Trackdir in = TrackdirToExitdir(ReverseTrackdir(along)) == entry ? along : ReverseTrackdir(along);
	if (TrackdirToExitdir(ReverseTrackdir(in)) != entry) return DRD_NONE;
	const bool in_allowed = (way == DRD_SOUTHBOUND) == (in >= TRACKDIR_X_SW);
	const DisallowedRoadDirections outgoing = bit < 2 ? DRD_SOUTHBOUND : DRD_NORTHBOUND;
	return in_allowed ? outgoing : DisallowedRoadDirections{DRD_BOTH}.Flip(outgoing);
}

static InterpolateRoadResult InterpolateRoadFollowRoadBit(TileIndex tile, uint8_t bit)
{
	const TileIndex start = tile;
	do {
		TileIndex next = InterpolateRoadFollowTileStep(tile, bit);
		if (next == INVALID_TILE) return IRR_NONE;
		DisallowedRoadDirections drd = ChainOneWayDirections(next, bit);
		if (drd == DRD_BOTH) return IRR_NONE;
		if (drd != DRD_NONE) {
			const DisallowedRoadDirections outgoing_drd_by_exit_bit[4] = { DRD_SOUTHBOUND, DRD_SOUTHBOUND, DRD_NORTHBOUND, DRD_NORTHBOUND };
			return outgoing_drd_by_exit_bit[bit] == drd ? IRR_OUT : IRR_IN;
		}
		if (!IsRoadCachedOneWayStateInterpolatableTile(next)) return IRR_NONE;
		RoadBits incoming = (RoadBits)(1 << (bit ^ 2));
		RoadBits rb = GetAnyRoadBits(next, RoadTramType::Road, true);
		if ((incoming & rb).None()) return IRR_NONE;
		RoadBits remaining = rb & ~incoming;
		if (!HasExactlyOneBit(remaining)) return IRR_NONE;
		tile = next;
		bit = FindFirstBit(remaining.base());
	} while (tile != start);
	return IRR_NONE;
}

/** How many tiles the cached one-way interpolation passes from @p tile toward @p dir before a one-way tile, as InterpolateRoadFollowRoadBit walks them. Returns std::nullopt when the chain ends, meets a junction or runs past @p reach. */
std::optional<uint> RoadChainTilesToOneWay(TileIndex tile, DiagDirection dir, uint reach)
{
	uint8_t bit = to_underlying(dir) ^ 3;
	for (uint passed = 0; passed < reach; passed++) {
		const TileIndex next = InterpolateRoadFollowTileStep(tile, bit);
		if (next == INVALID_TILE) return std::nullopt;
		const DisallowedRoadDirections drd = ChainOneWayDirections(next, bit);
		if (drd == DRD_BOTH) return std::nullopt;
		if (drd != DRD_NONE) return passed;
		if (!IsRoadCachedOneWayStateInterpolatableTile(next)) return std::nullopt;
		const RoadBits incoming = (RoadBits)(1 << (bit ^ 2));
		const RoadBits rb = GetAnyRoadBits(next, RoadTramType::Road, true);
		if ((incoming & rb).None()) return std::nullopt;
		const RoadBits remaining = rb & ~incoming;
		if (!HasExactlyOneBit(remaining)) return std::nullopt;
		tile = next;
		bit = FindFirstBit(remaining.base());
	}
	return std::nullopt;
}

static void InterpolateRoadFollowRoadBitSetState(TileIndex tile, uint8_t bit, InterpolateRoadResult irr)
{
	const TileIndex start = tile;
	do {
		if (irr == IRR_NONE) {
			SetRoadCachedOneWayState(tile, RCOWS_NORMAL);
		} else {
			uint8_t inbit = FindFirstBit((GetAnyRoadBits(tile, RoadTramType::Road, true) & ~static_cast<RoadBits>(1 << bit)).base());
			/*   inbit    bit      piece    Outgoing Trackdir       IRR_IN case
			 *
			 *    0        1       ROAD_W   TRACKDIR_LEFT_S         RCOWS_NON_JUNCTION_A
			 *    0        2       ROAD_Y   TRACKDIR_Y_SE           RCOWS_NON_JUNCTION_A
			 *    0        3       ROAD_N   TRACKDIR_UPPER_E        RCOWS_NON_JUNCTION_A
			 *
			 *    1        0       ROAD_W   TRACKDIR_LEFT_N         RCOWS_NON_JUNCTION_B
			 *    1        2       ROAD_S   TRACKDIR_LOWER_E        RCOWS_NON_JUNCTION_A
			 *    1        3       ROAD_X   TRACKDIR_X_NE           RCOWS_NON_JUNCTION_A
			 *
			 *    2        0       ROAD_Y   TRACKDIR_Y_NW           RCOWS_NON_JUNCTION_B
			 *    2        1       ROAD_S   TRACKDIR_LOWER_W        RCOWS_NON_JUNCTION_B
			 *    2        3       ROAD_E   TRACKDIR_RIGHT_N        RCOWS_NON_JUNCTION_B
			 *
			 *    3        0       ROAD_N   TRACKDIR_UPPER_W        RCOWS_NON_JUNCTION_B
			 *    3        1       ROAD_X   TRACKDIR_X_SW           RCOWS_NON_JUNCTION_B
			 *    3        2       ROAD_E   TRACKDIR_RIGHT_S        RCOWS_NON_JUNCTION_A
			 */

			const uint16_t bits_to_rcows = 0x3B10;
			SetRoadCachedOneWayState(tile, (RoadCachedOneWayState)(irr ^ (HasBit(bits_to_rcows, (inbit << 2) | bit) ? 0 : 3)));
		}
		_road_cache_one_way_state_pending_interpolate_tiles.erase(tile);
		RefreshTileOnCachedOneWayStateChange(tile);
		TileIndex next = InterpolateRoadFollowTileStep(tile, bit);
		if (next == INVALID_TILE) return;
		DisallowedRoadDirections drd = ChainOneWayDirections(next, bit);
		if (drd != DRD_NONE) {
			return;
		}
		if (!IsRoadCachedOneWayStateInterpolatableTile(next)) return;
		RoadBits incoming = (RoadBits)(1 << (bit ^ 2));
		RoadBits rb = GetAnyRoadBits(next, RoadTramType::Road, true);
		if ((incoming & rb).None()) return;
		RoadBits remaining = rb & ~incoming;
		if (!HasExactlyOneBit(remaining)) return;
		tile = next;
		bit = FindFirstBit(remaining.base());
	} while (tile != start);
}

static void InterpolateRoadCachedOneWayStates()
{
	while (!_road_cache_one_way_state_pending_interpolate_tiles.empty()) {
		auto iter = _road_cache_one_way_state_pending_interpolate_tiles.begin();
		TileIndex tile = *iter;
		_road_cache_one_way_state_pending_interpolate_tiles.erase(iter);

		const RoadBits bits = GetAnyRoadBits(tile, RoadTramType::Road, true);
		if (CountBits(bits) != 2) continue;

		uint8_t first_bit = FindFirstBit(bits.base());
		uint8_t second_bit = FindFirstBit(KillFirstBit(bits.base()));
		InterpolateRoadResult first_irr = InterpolateRoadFollowRoadBit(tile, first_bit);
		InterpolateRoadResult second_irr = first_irr;
		if (first_irr != IRR_NONE) {
			second_irr = InterpolateRoadFollowRoadBit(tile, second_bit);
			if (second_irr == IRR_NONE || second_irr == first_irr) first_irr = second_irr = IRR_NONE;
		}
		InterpolateRoadFollowRoadBitSetState(tile, first_bit, first_irr);
		InterpolateRoadFollowRoadBitSetState(tile, second_bit, second_irr);
	}
}

void RecalculateRoadCachedOneWayStates()
{
	for (TileIndex tile(0); tile != Map::Size(); tile++) {
		if (MayHaveRoad(tile)) UpdateTileRoadCachedOneWayState(tile);
	}
	InterpolateRoadCachedOneWayStates();
}

void UpdateRoadCachedOneWayStatesAroundTile(TileIndex tile)
{
	if (_generating_world) return;

	auto check_tile = [](TileIndex t) {
		if (_defer_update_road_cache_one_way_state) {
			_road_cache_one_way_state_pending_tiles.insert(t);
		} else if (MayHaveRoad(t)) {
			UpdateTileRoadCachedOneWayState(t);
		}
	};
	check_tile(tile);
	TileIndexDiff x_offset = TileDiffXY(1, 0);
	if (tile >= x_offset) check_tile(tile - x_offset);
	if (tile + x_offset < Map::Size()) check_tile(tile + x_offset);
	TileIndexDiff y_offset = TileDiffXY(0, 1);
	if (tile >= y_offset) check_tile(tile - y_offset);
	if (tile + y_offset < Map::Size()) check_tile(tile + y_offset);
	if (!_defer_update_road_cache_one_way_state) InterpolateRoadCachedOneWayStates();
}

void FlushDeferredUpdateRoadCachedOneWayStates()
{
	_defer_update_road_cache_one_way_state = false;
	for (TileIndex t : _road_cache_one_way_state_pending_tiles) {
		if (MayHaveRoad(t)) UpdateTileRoadCachedOneWayState(t);
	}
	_road_cache_one_way_state_pending_tiles.clear();
	InterpolateRoadCachedOneWayStates();
}

/**
 * Update road infrastructure counts for a company.
 * @param rt Road type to update count of.
 * @param o Owner of road piece.
 * @param count Number of road pieces to adjust.
 */
void UpdateCompanyRoadInfrastructure(RoadType rt, Owner o, int count)
{
	if (rt == INVALID_ROADTYPE) return;

	Company *c = Company::GetIfValid(o);
	if (c == nullptr) return;

	c->infrastructure.road[rt] += count;
	DirtyCompanyInfrastructureWindows(c->index);
}

/**
 * Calculates the maintenance cost of a number of road bits.
 * @param roadtype Road type to get the cost for.
 * @param num Number of road bits.
 * @param total_num Total number of road bits of all road/tram-types.
 * @return Total cost.
 */
Money RoadMaintenanceCost(RoadType roadtype, uint32_t num, uint32_t total_num)
{
	dbg_assert(roadtype < ROADTYPE_END);
	/* 33 is roughly equivalent to the polynomial maintenance cost at 1000 pieces. */
	return (_price[Price::InfrastructureRoad] * GetRoadTypeInfo(roadtype)->maintenance_multiplier * num * GetMaintenanceCostScale(total_num, 33)) >> 12;
}

/** Invalid RoadBits on slopes.  */
extern const std::array<NonSteepSlopeIndexArray<RoadBits>, 2> _invalid_tileh_slopes_road = {{
	/* The inverse of the mixable RoadBits on a leveled slope */
	{{{
		{}, // SLOPE_FLAT
		{RoadBit::NE, RoadBit::SE}, // SLOPE_W
		{RoadBit::NE, RoadBit::NW}, // SLOPE_S

		RoadBit::NE, // SLOPE_SW
		{RoadBit::NW, RoadBit::SW}, // SLOPE_E
		{}, // SLOPE_EW

		RoadBit::NW, // SLOPE_SE
		{}, // SLOPE_WSE
		{RoadBit::SE, RoadBit::SW}, // SLOPE_N

		RoadBit::SE, // SLOPE_NW
		{}, // SLOPE_NS
		{}, // SLOPE_ENW

		RoadBit::SW, // SLOPE_NE
		{}, // SLOPE_SEN
		{}, // SLOPE_NWS
	}}},
	/* The inverse of the allowed straight roads on a slope
	 * (with and without a foundation). */
	{{{
		{}, // SLOPE_FLAT
		{}, // SLOPE_W (Foundation)
		{}, // SLOPE_S (Foundation)

		ROAD_Y, // SLOPE_SW
		{}, // SLOPE_E (Foundation)
		ROAD_ALL, // SLOPE_EW

		ROAD_X, // SLOPE_SE
		ROAD_ALL, // SLOPE_WSE
		{}, // SLOPE_N (Foundation)

		ROAD_X, // SLOPE_NW
		ROAD_ALL, // SLOPE_NS
		ROAD_ALL, // SLOPE_ENW

		ROAD_Y, // SLOPE_NE
		ROAD_ALL, // SLOPE_SEN
		ROAD_ALL, // SLOPE_NW
	}}}
}};

Foundation GetRoadFoundation(Slope tileh, RoadBits bits);
static Foundation GetNormalRoadFoundation(TileIndex tile, Slope tileh);

void NotifyRoadLayoutChangedIfTileNonLeaf(TileIndex tile, RoadTramType rtt, RoadBits present_bits)
{
	uint connections = 0;
	if (present_bits.Any(ROAD_NE) && GetAnyRoadBits(TileAddXY(tile, -1,  0), rtt).Any(ROAD_SW)) connections++;
	if (present_bits.Any(ROAD_SE) && GetAnyRoadBits(TileAddXY(tile,  0,  1), rtt).Any(ROAD_NW)) connections++;
	if (present_bits.Any(ROAD_SW) && GetAnyRoadBits(TileAddXY(tile,  1,  0), rtt).Any(ROAD_NE)) connections++;
	if (present_bits.Any(ROAD_NW) && GetAnyRoadBits(TileAddXY(tile,  0, -1), rtt).Any(ROAD_SE)) connections++;
	if (connections >= 2) {
		NotifyRoadLayoutChanged();
	}
}

void NotifyRoadLayoutChangedIfSimpleTunnelBridgeNonLeaf(TileIndex start, TileIndex end, DiagDirection start_dir, RoadTramType rtt)
{
	if ((GetAnyRoadBits(TileAddByDiagDir(start, ReverseDiagDir(start_dir)), rtt) & DiagDirToRoadBits(start_dir)).None()) return;
	if ((GetAnyRoadBits(TileAddByDiagDir(end, start_dir), rtt) & DiagDirToRoadBits(ReverseDiagDir(start_dir))).None()) return;

	NotifyRoadLayoutChanged();
}

/**
 * Is it allowed to remove the given road bits from the given tile?
 * @param tile      the tile to remove the road from
 * @param remove    the roadbits that are going to be removed
 * @param owner     the actual owner of the roadbits of the tile
 * @param rtt The road type to remove the bits from.
 * @param flags     command flags
 * @param town_check Shall the town rating checked/affected
 * @return A succeeded command when it is allowed to remove the road bits, a failed command otherwise.
 */
CommandCost CheckAllowRemoveRoad(TileIndex tile, RoadBits remove, Owner owner, RoadTramType rtt, DoCommandFlags flags, bool town_check)
{
	if (_game_mode == GameMode::Editor || remove.None()) return CommandCost();

	/* Water can always flood and towns can always remove "normal" road pieces.
	 * Towns are not be allowed to remove non "normal" road pieces, like tram
	 * tracks as that would result in trams that cannot turn. */
	if (_current_company == OWNER_WATER ||
			(rtt == RoadTramType::Road && !Company::IsValidID(_current_company))) return CommandCost();

	/* Only do the special processing if the road is owned
	 * by a town */
	if (owner != OWNER_TOWN) {
		if (owner == OWNER_NONE) return CommandCost();
		CommandCost ret = CheckOwnership(owner);
		return ret;
	}

	if (!town_check) return CommandCost();

	if (_cheats.magic_bulldozer.value) return CommandCost();

	Town *t = ClosestTownFromTile(tile, UINT_MAX);
	if (t == nullptr) return CommandCost();

	/* Get a bitmask of which neighbouring roads has a tile */
	RoadBits n{};
	RoadBits present = GetAnyRoadBits(tile, rtt);
	if (present.Test(RoadBit::NE) && GetAnyRoadBits(TileAddXY(tile, -1,  0), rtt).Test(RoadBit::SW)) n.Set(RoadBit::NE);
	if (present.Test(RoadBit::SE) && GetAnyRoadBits(TileAddXY(tile,  0,  1), rtt).Test(RoadBit::NW)) n.Set(RoadBit::SE);
	if (present.Test(RoadBit::SW) && GetAnyRoadBits(TileAddXY(tile,  1,  0), rtt).Test(RoadBit::NE)) n.Set(RoadBit::SW);
	if (present.Test(RoadBit::NW) && GetAnyRoadBits(TileAddXY(tile,  0, -1), rtt).Test(RoadBit::SE)) n.Set(RoadBit::NW);

	int rating_decrease = RATING_ROAD_DOWN_STEP_EDGE;
	/* If 0 or 1 bits are set in n, or if no bits that match the bits to remove,
	 * then allow it */
	if (!HasAtMostOneBit(n) && n.Any(remove)) {
		/* you can remove all kind of roads with extra dynamite */
		if (!_settings_game.construction.extra_dynamite) {
			return CommandCostWithParam(STR_ERROR_LOCAL_AUTHORITY_REFUSES_TO_ALLOW_THIS, t->index);
		}
		rating_decrease = RATING_ROAD_DOWN_STEP_INNER;
	}
	ChangeTownRating(t, rating_decrease, RATING_ROAD_MINIMUM, flags);

	return CommandCost();
}

static void UpdateRoadStopTileDisallowedRoadDirection(TileIndex tile, DisallowedRoadDirections drd)
{
	if (IsRoadWaypoint(tile)) {
		SetDriveThroughStopDisallowedRoadDirections(tile, drd);
	} else {
		RoadStop *rs = RoadStop::GetByTile(tile, GetRoadStopType(tile));
		rs->ChangeDriveThroughDisallowedRoadDirections(drd);
	}
}

/** The tiles two edges from a tile, whose V end reads whether the piece beside them runs on (DESIGN.md Diagonal roads). */
static constexpr TileIndexDiffC HALF_PIECE_SECOND_RING[] = {{2, 0}, {-2, 0}, {0, 2}, {0, -2}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};

bool _road_keep_dead_half_pieces = false;
/** The tiles whose road changed since dead pieces were last taken up, each with the tiles beside it. */
static std::vector<TileIndex> _dead_half_piece_checks;

/** Adds @p tile and the tiles beside it to @p checks: the tiles whose pieces a change to its road can leave dead. */
static void AddDeadRoadHalfPieceChecks(std::vector<TileIndex> &checks, TileIndex tile)
{
	checks.push_back(tile);
	for (DiagDirection edge : EnumRange(DiagDirection::End)) {
		const TileIndex beyond = TileAddByDiagDir(tile, edge);
		if (IsValidTile(beyond)) checks.push_back(beyond);
	}
}

/**
 * Redraws the roads beside changed tile @p tile and re-seats the vehicles on pieces up to two edges off, since a piece's
 * end shape reads its neighbours and whether their pieces run on (DESIGN.md Diagonal roads). Near a motorway it also
 * re-seats those beside every slip whose peel the change can turn on or off.
 * @param tile The tile changed.
 * @param road_changed Whether its road changed, not only a light on it.
 */
void HalfPieceNeighboursChanged(TileIndex tile, bool road_changed)
{
	/* Road works ending strip bits with no command, and lit arms follow roads farther than their cache copies. */
	if (road_changed) {
		DropRoadLightArmsCache();
		AddDeadRoadHalfPieceChecks(_dead_half_piece_checks, tile);
	}
	ReseatRoadVehiclesNearMotorwayPeels(tile);
	ReseatRoadVehiclesOnHalfPieces(tile);
	for (DiagDirection edge : EnumRange(DiagDirection::End)) {
		const TileIndex beyond = TileAddByDiagDir(tile, edge);
		if (!IsValidTile(beyond) || !IsTileType(beyond, TileType::Road)) continue;
		/* Marked here too, since once a tile's last piece goes the dirty mark hook no longer sees a piece beside the road.
		 * A marked piece tile marks its own neighbours, so the redraw reaches two edges off. */
		MarkTileDirtyByTile(beyond);
		ReseatRoadVehiclesOnHalfPieces(beyond);
	}
	for (const TileIndexDiffC &offset : HALF_PIECE_SECOND_RING) {
		const TileIndex second = TileAddWrap(tile, offset.x, offset.y);
		if (second != INVALID_TILE) ReseatRoadVehiclesOnHalfPieces(second);
	}
	RoadLightNeighboursChanged(tile, road_changed);
}

/**
 * The trackdir on V tile @p t's other piece that carries on the run @p along drives on one piece. A run turning the
 * corner drives into the joint on one piece and out of it on the other.
 */
static Trackdir RoadHalfPieceVCounterpart(TileIndex t, Trackdir along)
{
	const DiagDirection joint = GetRoadHalfPieceJoint(t);
	const TrackBits other = GetRoadHalfPieces(t) & ~TrackToTrackBits(TrackdirToTrack(along));
	const Trackdir td = TrackToTrackdir(FindFirstTrack(other));
	const bool along_in = TrackdirToExitdir(along) == joint;
	const bool td_in = TrackdirToExitdir(td) == joint;
	return along_in != td_in ? td : ReverseTrackdir(td);
}

/** Way @p way of piece @p from on V tile @p t, read against the tile's other piece, as RoadHalfPieceVCounterpart runs on. */
static DisallowedRoadDirections RoadHalfPieceVWay(TileIndex t, Track from, DisallowedRoadDirections way)
{
	if (way == DRD_NONE || way == DRD_BOTH) return way;
	const Trackdir allowed = way == DRD_SOUTHBOUND ? ReverseTrackdir(TrackToTrackdir(from)) : TrackToTrackdir(from);
	return RoadHalfPieceVCounterpart(t, allowed) >= TRACKDIR_X_SW ? DRD_SOUTHBOUND : DRD_NORTHBOUND;
}

/**
 * Store on @p t the way @p way for its piece @p track, as GetRoadHalfPieceTrackWay reads it back. A T's branch and a
 * pair hold none.
 */
static void SetRoadHalfPieceTrackWay(TileIndex t, Track track, DisallowedRoadDirections way)
{
	const Track way_track = GetRoadHalfPieceWayTrack(t);
	if (way_track == INVALID_TRACK || (IsRoadHalfPieceTTile(t) && GetRoadHalfPieceTRun(t) != track)) {
		SetRoadHalfPieceWay(t, DRD_NONE);
		return;
	}
	SetRoadHalfPieceWay(t, track == way_track ? way : RoadHalfPieceVWay(t, track, way));
}

/** Road bits times this, by DisallowedRoadDirections, give the trackdirs a one-way road lets vehicles drive. */
static constexpr uint DRD_TO_MULTIPLIER[DRD_END.base()] = { 0x101, 0x100, 0x1, 0x0 };
/** The bend trackdirs on a road's left side, then on its right side, the side its vehicles keep to. */
static constexpr TrackdirBits LEFT_TURNS = TRACKDIR_BIT_LOWER_W | TRACKDIR_BIT_LEFT_N | TRACKDIR_BIT_UPPER_E | TRACKDIR_BIT_RIGHT_S;
static constexpr TrackdirBits RIGHT_TURNS = TRACKDIR_BIT_LOWER_E | TRACKDIR_BIT_LEFT_S | TRACKDIR_BIT_UPPER_W | TRACKDIR_BIT_RIGHT_N;

static TrackdirBits RoadHalfPiecePairDriverSide();
static TrackdirBits RoadHalfPiecePairTrackdirs(TileIndex t);
static DisallowedRoadDirections RoadHalfPieceWayAlong(Trackdir along);
static bool HalfPieceEndOpen(TileIndex t, DiagDirection side, bool trams = true);

/**
 * Writes the map bits of @p tile once some of its pieces are taken up, with road left on it.
 * @param tile A normal road tile with half-tile pieces.
 * @param remaining The pieces left.
 * @param bits_new The road bits left, the pieces' with a mixed tile's straight.
 */
static void LeaveRoadHalfPieces(TileIndex tile, TrackBits remaining, RoadBits bits_new)
{
	/* The piece left keeps the way it ran: a V corner's other piece the run's, a T's branch none. */
	const Track kept_track = HasExactlyOneBit(remaining) ? FindFirstTrack(remaining) : INVALID_TRACK;
	DisallowedRoadDirections way_kept = kept_track != INVALID_TRACK ? GetRoadHalfPieceTrackWay(tile, kept_track) : DRD_NONE;
	/* A motorway side stays one way, so the carriageway left of a pair stores the way the pair gave it. */
	if (kept_track != INVALID_TRACK && IsMotorwayRoadType(GetRoadTypeRoad(tile)) && IsRoadHalfPiecePairTile(tile)) {
		const TrackdirBits kept_way = TrackToTrackdirBits(kept_track) & RoadHalfPiecePairTrackdirs(tile);
		way_kept = RoadHalfPieceWayAlong(FindFirstTrackdir(kept_way));
	}
	SetRoadHalfPieces(tile, remaining);
	SetRoadBits(tile, bits_new, RoadTramType::Road);
	if (kept_track != INVALID_TRACK) {
		SetRoadHalfPieceTrackWay(tile, kept_track, way_kept);
	} else {
		SetRoadHalfPieceWay(tile, DRD_NONE);
	}
}

/**
 * Take up half-tile road pieces, each whole, clearing the tile when none is left.
 * @param tile A normal road tile with half-tile pieces.
 * @param flags Operation to perform.
 * @param asked The road bits asked off, whose pieces and straight are taken up.
 * @return The cost of this operation or an error.
 */
static CommandCost RemoveRoadHalfPieces(TileIndex tile, DoCommandFlags flags, RoadBits asked)
{
	const TrackBits existing = GetRoadHalfPieces(tile);
	const RoadBits straight = GetRoadHalfPieceStraight(tile);
	TrackBits removed = existing & RoadHalfPiecesMeeting(asked);
	bool straight_removed = false;
	if (IsRoadHalfPieceJunctionTile(tile)) {
		/* An element goes when its far edge is asked for, so the other keeps the joint (DESIGN.md Diagonal roads, Junctions).
		 * The joint alone takes the straight of a mixed tile, or both pieces of a V. */
		const RoadBits joint = DiagDirToRoadBits(GetRoadHalfPieceJoint(tile));
		const bool joint_only = RoadBits(asked).Reset(joint) == ROAD_NONE;
		removed = TRACK_BIT_NONE;
		for (Track track : SetTrackBitIterator(existing)) {
			if (asked.Any(RoadHalfPiecesToRoadBits(TrackToTrackBits(track)).Reset(joint))) removed |= TrackToTrackBits(track);
		}
		if (straight != ROAD_NONE) {
			straight_removed = asked.Any(RoadBits(straight).Reset(joint)) || joint_only;
		} else if (joint_only) {
			removed = existing;
		}
	}
	if (removed == TRACK_BIT_NONE && !straight_removed) return CommandCost(STR_ERROR_ROAD_DIAGONAL_NONE_HERE);
	/* A one-way T whose run piece goes turns into a corner, whose joint then strands a vehicle heading across it. */
	for (Track track : SetTrackBitIterator(removed)) {
		for (DiagDirection edge : ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER]) {
			const TileIndex beyond = TileAddByDiagDir(tile, edge);
			if (!IsValidTile(beyond) || !IsRoadHalfPieceTTile(beyond) || GetRoadHalfPieceJoint(beyond) != ReverseDiagDir(edge)) continue;
			if (GetRoadHalfPieceWay(beyond).None() || (RoadHalfPiecesOpposite(TrackToTrackBits(GetRoadHalfPieceTRun(beyond))) & removed) == TRACK_BIT_NONE) continue;
			CommandCost ret = EnsureNoVehicleOnGround(beyond);
			if (ret.Failed()) return ret;
		}
	}
	const RoadType rt = GetRoadTypeRoad(tile);
	const TrackBits remaining = existing & ~removed;
	const RoadBits straight_remaining = straight_removed ? ROAD_NONE : straight;
	const RoadBits bits_old = GetRoadBits(tile, RoadTramType::Road);
	const RoadBits bits_new = RoadHalfPiecesToRoadBits(remaining) | straight_remaining;
	const uint bits_freed = bits_old.Count() - bits_new.Count();
	if (flags.Test(DoCommandFlag::Execute)) {
		MarkMotorwayPeelsDirty(tile);
		if (RoadLayoutChangeNotificationEnabled(false)) NotifyRoadLayoutChangedIfTileNonLeaf(tile, RoadTramType::Road, bits_old);
		UpdateCompanyRoadInfrastructure(rt, GetRoadOwner(tile, RoadTramType::Road), -static_cast<int>(bits_freed));
		if (bits_new == ROAD_NONE) {
			DoClearSquare(tile);
			DeleteNewGRFInspectWindow(GrfSpecFeature::RoadTypes, tile.base());
		} else {
			LeaveRoadHalfPieces(tile, remaining, bits_new);
			MarkTileDirtyByTile(tile);
		}
		UpdateRoadCachedOneWayStatesAroundTile(tile);
		HalfPieceNeighboursChanged(tile);
	}
	/* By road bits freed, as building counts the bits it adds, so a junction's shared joint bit is paid once. */
	return CommandCost(ExpensesType::Construction, bits_freed * RoadClearCost(rt));
}

/**
 * The dead pieces of @p t: those of a junction tile whose end away from the joint no road meets, so they lead nowhere
 * and only leave a stub on the junction (DESIGN.md Diagonal junctions, Dead pieces). A motorway lays its pieces by its
 * own rules.
 */
static TrackBits DeadRoadHalfPieces(TileIndex t)
{
	if (!IsRoadHalfPieceJunctionTile(t) || IsMotorwayRoadTile(t)) return TRACK_BIT_NONE;
	const DiagDirection joint = GetRoadHalfPieceJoint(t);
	TrackBits dead = TRACK_BIT_NONE;
	for (Track track : SetTrackBitIterator(GetRoadHalfPieces(t))) {
		const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER];
		if (HalfPieceEndOpen(t, edges[0] == joint ? edges[1] : edges[0])) dead |= TrackToTrackBits(track);
	}
	return dead;
}

/** The dead pieces of @p t the game takes up now. One under a vehicle waits for the tile loop. */
static TrackBits RoadHalfPiecesToTakeUp(TileIndex t)
{
	if (_road_keep_dead_half_pieces) return TRACK_BIT_NONE;
	const TrackBits dead = DeadRoadHalfPieces(t);
	if (dead == TRACK_BIT_NONE || EnsureNoVehicleOnGround(t).Failed()) return TRACK_BIT_NONE;
	return dead;
}

/** The edge each of @p pieces reaches on junction tile @p t, away from the joint. RemoveRoadHalfPieces is told a piece by that edge. */
static RoadBits RoadHalfPieceFarEdges(TileIndex t, TrackBits pieces)
{
	return RoadHalfPiecesToRoadBits(pieces).Reset(DiagDirToRoadBits(GetRoadHalfPieceJoint(t)));
}

/**
 * Takes dead pieces @p dead off junction tile @p t in the open trial, as the game does once the build is done.
 * A trial never clears a tile, so a V with both pieces dead stays.
 * @return Whether it took them.
 */
static bool TakeUpRoadHalfPiecesInTrial(TileIndex t, TrackBits dead)
{
	const TrackBits remaining = GetRoadHalfPieces(t) & ~dead;
	const RoadBits bits_new = RoadHalfPiecesToRoadBits(remaining) | GetRoadHalfPieceStraight(t);
	if (bits_new == ROAD_NONE) return false;
	RoadBuildTrial::Keep(t);
	LeaveRoadHalfPieces(t, remaining, bits_new);
	return true;
}

/** Drops the queued checks, which belong to the map a new or loaded game replaces. A client that joins starts with none, as the server has none between ticks. */
void ForgetDeadRoadHalfPieceChecks()
{
	_dead_half_piece_checks.clear();
}

/**
 * Takes up every dead piece on the tiles whose road changed (DESIGN.md Diagonal junctions, Dead pieces). It runs once
 * a command is done, once a tick and once a world is generated, never inside a build, where a piece is dead until the
 * next one is laid. It costs nothing, since a piece only dies by a removal already paid for.
 */
void TakeUpDeadRoadHalfPieces()
{
	while (!_dead_half_piece_checks.empty()) {
		std::vector<TileIndex> tiles;
		tiles.swap(_dead_half_piece_checks);
		std::ranges::sort(tiles);
		const auto repeats = std::ranges::unique(tiles);
		tiles.erase(repeats.begin(), repeats.end());
		for (TileIndex t : tiles) {
			const TrackBits dead = RoadHalfPiecesToTakeUp(t);
			/* Taking a tile's last road frees the road across its joint, which is queued and looked at next round. */
			if (dead != TRACK_BIT_NONE) RemoveRoadHalfPieces(t, DoCommandFlag::Execute, RoadHalfPieceFarEdges(t, dead));
		}
	}
}

/** Cuts a normal road tile's road or tram down to @p bits, on the map only. The caller keeps the company's road counts. */
static void LeaveRoadBits(TileIndex tile, RoadTramType rtt, RoadBits bits)
{
	if (bits.None()) {
		if (rtt == RoadTramType::Road && IsRoadOwner(tile, rtt, OWNER_TOWN)) {
			/* Update nearest-town index */
			const Town *town = CalcClosestTownFromTile(tile);
			SetTownIndex(tile, town == nullptr ? TownID::Invalid() : town->index);
		}
		if (rtt == RoadTramType::Road) SetDisallowedRoadDirections(tile, {});
		SetRoadBits(tile, {}, rtt);
		SetRoadType(tile, rtt, INVALID_ROADTYPE);
		return;
	}
	/* When bits are removed, you *always* end up with something that
	 * is not a complete straight road tile. However, trams do not have
	 * onewayness, so they cannot remove it either. */
	/* A motorway tile whose ramp goes runs one-way again, the way its traffic ran past the ramp. */
	const DisallowedRoadDirections ramp_drd = rtt == RoadTramType::Road && IsStraightRoad(bits) ? MotorwayRampDirections(tile) : DRD_NONE;
	if (rtt == RoadTramType::Road) SetDisallowedRoadDirections(tile, ramp_drd);
	SetRoadBits(tile, bits, rtt);
}

/**
 * Delete a piece of road.
 * @param tile tile where to remove road from
 * @param flags operation to perform
 * @param pieces roadbits to remove
 * @param rtt Road type to remove.
 * @param town_check should we check if the town allows removal?
 * @return The cost or an error message.
 */
static CommandCost RemoveRoad(TileIndex tile, DoCommandFlags flags, RoadBits pieces, RoadTramType rtt, bool town_check)
{
	assert(pieces.Any());

	RoadType existing_rt = MayHaveRoad(tile) ? GetRoadType(tile, rtt) : INVALID_ROADTYPE;
	/* The tile doesn't have the given road type */
	if (existing_rt == INVALID_ROADTYPE) return CommandCost((rtt == RoadTramType::Tram) ? STR_ERROR_THERE_IS_NO_TRAMWAY : STR_ERROR_THERE_IS_NO_ROAD);

	switch (GetTileType(tile)) {
		case TileType::Road: {
			CommandCost ret = EnsureNoVehicleOnGround(tile);
			if (ret.Failed()) return ret;
			break;
		}

		case TileType::Station: {
			if (!IsDriveThroughStopTile(tile)) return CMD_ERROR;

			CommandCost ret = EnsureNoVehicleOnGround(tile);
			if (ret.Failed()) return ret;
			break;
		}

		case TileType::TunnelBridge: {
			if (GetTunnelBridgeTransportType(tile) != TransportType::Road) return CMD_ERROR;
			CommandCost ret = TunnelBridgeIsFree(tile, GetOtherTunnelBridgeEnd(tile));
			if (ret.Failed()) return ret;
			break;
		}

		default:
			return CMD_ERROR;
	}

	CommandCost ret = CheckAllowRemoveRoad(tile, pieces, GetRoadOwner(tile, rtt), rtt, flags, town_check);
	if (ret.Failed()) return ret;

	if (!IsTileType(tile, TileType::Road)) {
		const bool custom_bridge_head = IsBridgeTile(tile) &&
				HasBridgeFlatRamp(GetTileSlope(tile), DiagDirToAxis(GetTunnelBridgeDirection(tile)));

		/* If it's the last roadtype, just clear the whole tile */
		if (!custom_bridge_head && GetRoadType(tile, OtherRoadTramType(rtt)) == INVALID_ROADTYPE) return Command<Commands::LandscapeClear>::Do(flags, tile);

		CommandCost cost(ExpensesType::Construction);
		if (IsTileType(tile, TileType::TunnelBridge)) {
			const RoadBits entrance_piece = DiagDirToRoadBits(GetTunnelBridgeDirection(tile));
			const RoadBits axial_pieces = AxisToRoadBits(DiagDirToAxis(GetTunnelBridgeDirection(tile)));
			const RoadBits existing = IsBridge(tile) ? GetCustomBridgeHeadRoadBits(tile, rtt) : axial_pieces;

			/* handle case where we would otherwise leave a single bridge entrance piece */
			if ((existing & ~pieces) == entrance_piece) {
				pieces |= entrance_piece;
			}

			/* Removing any roadbit in the bridge axis removes the roadtype (that's the behaviour remove-long-roads needs) */
			if ((existing & pieces).None()) return CommandCost((rtt == RoadTramType::Tram) ? STR_ERROR_THERE_IS_NO_TRAMWAY : STR_ERROR_THERE_IS_NO_ROAD);

			if (!custom_bridge_head) pieces |= axial_pieces;

			const TileIndex other_end = GetOtherTunnelBridgeEnd(tile);
			const uint middle_len = GetTunnelBridgeLength(other_end, tile);
			uint pieces_count = 0;

			const RoadBits other_end_existing = IsBridge(other_end) ? GetCustomBridgeHeadRoadBits(other_end, rtt) : axial_pieces;
			RoadBits other_end_pieces = ROAD_NONE;
			if (pieces.Any(entrance_piece)) {
				other_end_pieces |= MirrorRoadBits(entrance_piece);
				/* if removing the other end entrance would only leave one piece, remove that too */
				if (CountBits(other_end_existing & ~other_end_pieces) == 1) {
					other_end_pieces |= other_end_existing;
				}
				pieces_count += middle_len * 2;
				if (custom_bridge_head && ((GetCustomBridgeHeadRoadBits(tile, OtherRoadTramType(rtt)) & entrance_piece) == ROAD_NONE)) {
					/* can't leave no entrance pieces for any road type */
					return Command<Commands::LandscapeClear>::Do(flags, tile);
				}
			}
			pieces_count += CountBits(pieces & existing);
			pieces_count += CountBits(other_end_pieces & other_end_existing);

			cost.AddCost(pieces_count * RoadClearCost(existing_rt));
			if (flags.Test(DoCommandFlag::Execute)) {
				SubtractRoadTunnelBridgeInfrastructure(tile, other_end);

				const RoadBits bits = existing & ~pieces;
				const RoadBits other_bits = other_end_existing & ~other_end_pieces;

				if (bits == ROAD_NONE) SetRoadType(tile, rtt, INVALID_ROADTYPE);
				if (other_bits == ROAD_NONE) SetRoadType(other_end, rtt, INVALID_ROADTYPE);

				if (IsBridge(tile)) {
					if (rtt == RoadTramType::Road) {
						SetBridgeDisallowedRoadDirections(tile, DRD_NONE);
						SetBridgeDisallowedRoadDirections(other_end, DRD_NONE);
					}
					SetCustomBridgeHeadRoadBits(tile, rtt, bits);
					SetCustomBridgeHeadRoadBits(other_end, rtt, other_bits);
				}

				if (bits == ROAD_NONE && other_bits == ROAD_NONE) {
					/* If the owner of the bridge sells all its road, also move the ownership
					 * to the owner of the other roadtype, unless the bridge owner is a town. */

					Owner other_owner = GetRoadOwner(tile, OtherRoadTramType(rtt));
					if (!IsTileOwner(tile, other_owner) && !IsTileOwner(tile, OWNER_TOWN)) {
						SetTileOwner(tile, other_owner);
						SetTileOwner(other_end, other_owner);
					}
				}

				/* Mark tiles dirty that have been repaved */
				MarkBridgeOrTunnelDirty(tile, other_end);

				AddRoadTunnelBridgeInfrastructure(tile, other_end);
				DirtyAllCompanyInfrastructureWindows();

				/* Todo: Change this to be more fine-grained if necessary */
				NotifyRoadLayoutChanged(false);
				if (rtt == RoadTramType::Road) {
					UpdateRoadCachedOneWayStatesAroundTile(tile);
					UpdateRoadCachedOneWayStatesAroundTile(other_end);
				}
				HalfPieceNeighboursChanged(tile);
				HalfPieceNeighboursChanged(other_end);
			}
		} else {
			assert_tile(IsDriveThroughStopTile(tile), tile);
			cost.AddCost(RoadClearCost(existing_rt) * 2);
			if (flags.Test(DoCommandFlag::Execute)) {
				/* A full diagonal road tile has two road bits. */
				UpdateCompanyRoadInfrastructure(existing_rt, GetRoadOwner(tile, rtt), -2);
				if (rtt == RoadTramType::Road && GetDriveThroughStopDisallowedRoadDirections(tile) != DRD_NONE) {
					UpdateRoadStopTileDisallowedRoadDirection(tile, DRD_NONE);
				}
				SetRoadType(tile, rtt, INVALID_ROADTYPE);
				MarkTileDirtyByTile(tile);
				MarkLayByNeighboursDirty(tile);
				HalfPieceNeighboursChanged(tile);
				NotifyRoadLayoutChanged(false);
				if (rtt == RoadTramType::Road) {
					UpdateRoadCachedOneWayStatesAroundTile(tile);
				}
			}
		}
		return cost;
	}

	switch (GetRoadTileType(tile)) {
		case RoadTileType::Normal: {
			if (HasRoadHalfPieces(tile)) return RemoveRoadHalfPieces(tile, flags, pieces);
			Slope tileh = GetTileSlope(tile);

			/* Steep slopes behave the same as slopes with one corner raised. */
			if (IsSteepSlope(tileh)) {
				tileh = SlopeWithOneCornerRaised(GetHighestSlopeCorner(tileh));
			}

			RoadBits present = GetRoadBits(tile, rtt);
			const RoadBits other = GetRoadBits(tile, OtherRoadTramType(rtt));
			const Foundation f = GetRoadFoundation(tileh, present);

			if (HasRoadWorks(tile) && _current_company != OWNER_WATER) return CommandCost(STR_ERROR_ROAD_WORKS_IN_PROGRESS);

			/* Autocomplete to a straight road
			 * @li if the bits of the other roadtypes result in another foundation
			 * @li if build on slopes is disabled */
			if ((IsStraightRoad(other) && other.Any(_invalid_tileh_slopes_road[0][tileh & SLOPE_ELEVATED])) ||
					(tileh != SLOPE_FLAT && !_settings_game.construction.build_on_slopes)) {
				pieces.Set(MirrorRoadBits(pieces));
			}

			/* limit the bits to delete to the existing bits. */
			pieces &= present;
			if (pieces.None()) return CommandCost((rtt == RoadTramType::Tram) ? STR_ERROR_THERE_IS_NO_TRAMWAY : STR_ERROR_THERE_IS_NO_ROAD);

			/* Now set present what it will be after the remove */
			present.Flip(pieces);

			/* Check for invalid RoadBit combinations on slopes */
			if (tileh != SLOPE_FLAT && present.Any() &&
					_invalid_tileh_slopes_road[0][tileh & SLOPE_ELEVATED].All(present)) {
				return CMD_ERROR;
			}

			if (flags.Test(DoCommandFlag::Execute)) {
				/* Before the change, while a ramp this tile holds still counts as near. */
				MarkMotorwayPeelsDirty(tile);
				if (HasRoadWorks(tile)) {
					/* flooding tile with road works, don't forget to remove the effect vehicle too */
					assert(_current_company == OWNER_WATER);
					for (EffectVehicle *v : EffectVehicle::Iterate()) {
						if (TileVirtXY(v->x_pos, v->y_pos) == tile) {
							delete v;
						}
					}
				}

				if (RoadLayoutChangeNotificationEnabled(false)) NotifyRoadLayoutChangedIfTileNonLeaf(tile, rtt, present | pieces);
				UpdateCompanyRoadInfrastructure(existing_rt, GetRoadOwner(tile, rtt), -static_cast<int>(CountBits(pieces)));

				if (present.None() && GetRoadType(tile, OtherRoadTramType(rtt)) == INVALID_ROADTYPE) {
					/* Includes MarkTileDirtyByTile() */
					DoClearSquare(tile);
					DeleteNewGRFInspectWindow(GrfSpecFeature::RoadTypes, tile.base());
				} else {
					LeaveRoadBits(tile, rtt, present);
					MarkTileDirtyByTile(tile);
				}
				if (rtt == RoadTramType::Road) {
					UpdateRoadCachedOneWayStatesAroundTile(tile);
				}
				HalfPieceNeighboursChanged(tile);
			}

			CommandCost cost(ExpensesType::Construction, CountBits(pieces) * RoadClearCost(existing_rt));
			/* If we build a foundation we have to pay for it. */
			if (f == Foundation::None && GetRoadFoundation(tileh, present) != Foundation::None) cost.AddCost(_price[Price::BuildFoundation]);

			return cost;
		}

		case RoadTileType::Crossing: {
			if (pieces.Any(ComplementRoadBits(GetCrossingRoadBits(tile)))) {
				return CMD_ERROR;
			}

			if (flags.Test(DoCommandFlag::Execute)) {
				UpdateAdjacentLevelCrossingTilesOnRemove(tile, GetCrossingRoadAxis(tile));

				/* A full diagonal road tile has two road bits. */
				UpdateCompanyRoadInfrastructure(existing_rt, GetRoadOwner(tile, rtt), -2);

				Track railtrack = GetCrossingRailTrack(tile);
				if (RoadLayoutChangeNotificationEnabled(false)) NotifyRoadLayoutChangedIfTileNonLeaf(tile, rtt, GetCrossingRoadBits(tile));
				if (GetRoadType(tile, OtherRoadTramType(rtt)) == INVALID_ROADTYPE) {
					TrackBits tracks = GetCrossingRailBits(tile);
					bool reserved = HasCrossingReservation(tile);
					MakeRailNormal(tile, GetTileOwner(tile), tracks, GetRailType(tile));
					OnPeepCouncilCrossingChanged(tile);
					if (reserved) SetTrackReservation(tile, tracks);

					/* Update rail count for level crossings. The plain track should still be accounted
					 * for, so only subtract the difference to the level crossing cost. */
					Company *c = Company::GetIfValid(GetTileOwner(tile));
					if (c != nullptr) {
						c->infrastructure.rail[GetRailType(tile)] -= LEVELCROSSING_TRACKBIT_FACTOR - 1;
						DirtyCompanyInfrastructureWindows(c->index);
					}

					if (_settings_game.vehicle.train_braking_model == TBM_REALISTIC) {
						AddTrackToSignalBuffer(tile, railtrack, GetTileOwner(tile));
						UpdateSignalsInBuffer();
					}

					DeleteNewGRFInspectWindow(GrfSpecFeature::RoadTypes, tile.base());
				} else {
					SetRoadType(tile, rtt, INVALID_ROADTYPE);
				}
				MarkTileDirtyByTile(tile);
				YapfNotifyTrackLayoutChange(tile, railtrack);
				if (rtt == RoadTramType::Road) {
					UpdateRoadCachedOneWayStatesAroundTile(tile);
				}
			}
			return CommandCost(ExpensesType::Construction, RoadClearCost(existing_rt) * 2);
		}

		default:
		case RoadTileType::Depot:
			return CMD_ERROR;
	}
}


/**
 * Calculate the costs for roads on slopes
 *  Aside modify the RoadBits to fit on the slopes
 *
 * @note The RoadBits are modified too!
 * @param tileh The current slope
 * @param pieces The RoadBits we want to add
 * @param existing The existent RoadBits of the current type
 * @param other The other existent RoadBits
 * @return The costs for these RoadBits on this slope
 */
static CommandCost CheckRoadSlope(Slope tileh, RoadBits *pieces, RoadBits existing, RoadBits other)
{
	/* Remove already build pieces */
	pieces->Reset(existing);

	/* If we can't build anything stop here */
	if (pieces->None()) return CMD_ERROR;

	/* All RoadBit combos are valid on flat land */
	if (tileh == SLOPE_FLAT) return CommandCost();

	/* Steep slopes behave the same as slopes with one corner raised. */
	if (IsSteepSlope(tileh)) {
		tileh = SlopeWithOneCornerRaised(GetHighestSlopeCorner(tileh));
	}

	/* Save the merge of all bits of the current type */
	RoadBits type_bits = existing | *pieces;

	/* Roads on slopes */
	if (_settings_game.construction.build_on_slopes && !_invalid_tileh_slopes_road[0][tileh].Any(other | type_bits)) {

		/* If we add leveling we've got to pay for it */
		if ((other | existing).None()) return CommandCost(ExpensesType::Construction, _price[Price::BuildFoundation]);

		return CommandCost();
	}

	/* Autocomplete uphill roads */
	pieces->Set(MirrorRoadBits(*pieces));
	type_bits = existing | *pieces;

	/* Uphill roads */
	if (IsStraightRoad(type_bits) && (other == type_bits || other.None()) &&
			!_invalid_tileh_slopes_road[1][tileh].Any(other | type_bits)) {

		/* Slopes with foundation ? */
		if (IsSlopeWithOneCornerRaised(tileh)) {

			/* Prevent build on slopes if it isn't allowed */
			if (_settings_game.construction.build_on_slopes) {

				/* If we add foundation we've got to pay for it */
				if ((other | existing).None()) return CommandCost(ExpensesType::Construction, _price[Price::BuildFoundation]);

				return CommandCost();
			}
		} else {
			if (HasExactlyOneBit(existing) && GetRoadFoundation(tileh, existing) == Foundation::None) return CommandCost(ExpensesType::Construction, _price[Price::BuildFoundation]);
			return CommandCost();
		}
	}
	return CMD_ERROR;
}

/**
 * Checks the tile and returns whether the current player is allowed to convert the roadtype to another roadtype without taking ownership
 * @param owner the tile owner.
 * @param rtt Road/tram type.
 * @return whether the road is convertible
 */
static bool CanConvertUnownedRoadType(Owner owner, RoadTramType rtt)
{
	return (owner == OWNER_NONE || (owner == OWNER_TOWN && rtt == RoadTramType::Road));
}

/** A road tile's shape as the junctions on a diagonal read it (DESIGN.md Diagonal roads, Junctions). */
struct RoadJunctionTileShape {
	RoadBits bits{}; ///< Its road bits, whatever kind of road tile it is.
	TrackBits pieces = TRACK_BIT_NONE; ///< Its half-tile pieces.
	RoadType rt = INVALID_ROADTYPE; ///< Its road type.
	bool normal = false; ///< Whether it is a normal road tile.
	bool plain = false; ///< Whether it is a flat normal road tile with no tram, as a straight across a joint must be.
	RoadBits tram_bits{}; ///< Its tram bits.
	RoadTileFeature feature = RoadTileFeature::Road; ///< What kind of road tile it is.
};

static RoadJunctionTileShape ReadRoadJunctionTileShape(TileIndex t)
{
	RoadJunctionTileShape shape;
	if (!IsValidTile(t) || !MayHaveRoad(t)) return shape;
	shape.bits = GetAnyRoadBits(t, RoadTramType::Road);
	shape.tram_bits = GetAnyRoadBits(t, RoadTramType::Tram);
	shape.rt = GetRoadTypeRoad(t);
	shape.normal = IsNormalRoadTile(t);
	if (IsTileType(t, TileType::Road) && IsLevelCrossing(t)) shape.feature = RoadTileFeature::Crossing;
	if (IsTileType(t, TileType::Road) && IsRoadDepot(t)) shape.feature = RoadTileFeature::Depot;
	if (IsTileType(t, TileType::Station)) shape.feature = IsRoadWaypoint(t) ? RoadTileFeature::Waypoint : RoadTileFeature::Stop;
	if (IsTileType(t, TileType::TunnelBridge)) shape.feature = IsBridge(t) ? RoadTileFeature::Bridge : RoadTileFeature::Tunnel;
	if (shape.normal) shape.pieces = GetRoadHalfPieces(t);
	shape.plain = shape.normal && GetTileSlope(t) == SLOPE_FLAT && !HasTileRoadType(t, RoadTramType::Tram);
	return shape;
}

/**
 * Why a tile shaped @p there cannot meet a diagonal motorway's piece across its edge @p toward (DESIGN.md Diagonal
 * roads, step 7). Only a straight motorway or another motorway piece meets one, and the piece run's turns and ways and
 * the straight's way are the callers' to judge, since they need the map.
 * @param there The tile's shape.
 * @param toward Its edge the piece meets.
 * @return The error, or INVALID_STRING_ID where nothing of the tile meets the piece or it may.
 */
static StringID DiagonalMotorwayMeetError(const RoadJunctionTileShape &there, DiagDirection toward)
{
	const RoadBits edge_bit = DiagDirToRoadBits(toward);
	if (!there.bits.Any(edge_bit) && !there.tram_bits.Any(edge_bit)) return INVALID_STRING_ID;
	switch (there.feature) {
		case RoadTileFeature::Crossing: return STR_ERROR_MOTORWAY_DIAGONAL_LEVEL_CROSSING;
		case RoadTileFeature::Depot: return STR_ERROR_MOTORWAY_DIAGONAL_DEPOT;
		case RoadTileFeature::Stop: return STR_ERROR_MOTORWAY_DIAGONAL_STOP;
		case RoadTileFeature::Waypoint: return STR_ERROR_MOTORWAY_DIAGONAL_GANTRY;
		case RoadTileFeature::Bridge: return STR_ERROR_MOTORWAY_DIAGONAL_BRIDGE;
		case RoadTileFeature::Tunnel: return STR_ERROR_MOTORWAY_DIAGONAL_TUNNEL;
		case RoadTileFeature::Road: break;
	}
	if (!there.bits.Any(edge_bit)) return STR_ERROR_MOTORWAY_DIAGONAL_TRAM;
	if (!IsMotorwayRoadType(there.rt)) return STR_ERROR_MOTORWAY_DIAGONAL_RAMP;
	if (there.pieces != TRACK_BIT_NONE) return INVALID_STRING_ID;
	if (there.bits.Count() == 3) return STR_ERROR_MOTORWAY_DIAGONAL_MERGE;
	if (there.bits != AxisToRoadBits(DiagDirToAxis(toward))) return STR_ERROR_MOTORWAY_DIAGONAL_TURN;
	return INVALID_STRING_ID;
}

/**
 * Why tile @p changed taking shape @p shape would meet a diagonal motorway's piece beside it with something other than
 * a straight motorway or the piece's own run. Every road, tram, stop, depot, crossing, bridge and tunnel build passes
 * here, so the refusal holds whichever is built first. A motorway piece on @p changed is judged by
 * DiagonalMotorwayPieceError, which also reads its way.
 * @param changed The tile that changes.
 * @param shape Its shape after the change.
 * @return The error, or INVALID_STRING_ID.
 */
static StringID DiagonalMotorwayShapeError(TileIndex changed, const RoadJunctionTileShape &shape)
{
	if (shape.pieces != TRACK_BIT_NONE && IsMotorwayRoadType(shape.rt)) return INVALID_STRING_ID;
	for (DiagDirection edge : EnumRange(DiagDirection::End)) {
		if (!MeetsDiagonalMotorway(changed, edge)) continue;
		const StringID error = DiagonalMotorwayMeetError(shape, edge);
		if (error != INVALID_STRING_ID) return error;
	}
	return INVALID_STRING_ID;
}

/** Why adding @p added of @p rtt to @p tile would meet a diagonal motorway's piece, so a drag can be refused whole. */
static StringID DiagonalMotorwayAddError(TileIndex tile, RoadTramType rtt, RoadBits added)
{
	RoadJunctionTileShape shape = ReadRoadJunctionTileShape(tile);
	if (rtt == RoadTramType::Road) {
		shape.bits = shape.bits | added;
	} else {
		shape.tram_bits = shape.tram_bits | added;
	}
	return DiagonalMotorwayShapeError(tile, shape);
}

/** The joint of a tile shaped @p shape when it is a junction tile, as GetRoadHalfPieceJoint reads the map. */
static std::optional<DiagDirection> RoadJunctionShapeJoint(const RoadJunctionTileShape &shape)
{
	if (!shape.normal || shape.pieces == TRACK_BIT_NONE) return std::nullopt;
	const RoadBits piece_bits = RoadHalfPiecesToRoadBits(shape.pieces);
	RoadBits shared;
	if (HasExactlyOneBit(shape.pieces)) {
		const RoadBits beyond = RoadBits(shape.bits).Reset(piece_bits);
		if (beyond == ROAD_NONE) return std::nullopt;
		shared = piece_bits & (beyond.Any(ROAD_X) ? ROAD_X : ROAD_Y);
	} else if (CountBits(shape.pieces) == 2 && shape.pieces != TRACK_BIT_HORZ && shape.pieces != TRACK_BIT_VERT) {
		shared = RoadHalfPiecesToRoadBits(TrackToTrackBits(FindFirstTrack(shape.pieces))) & RoadHalfPiecesToRoadBits(KillFirstBit(shape.pieces));
	} else {
		return std::nullopt;
	}
	for (DiagDirection edge : EnumRange(DiagDirection::End)) {
		if (shared.Any(DiagDirToRoadBits(edge))) return edge;
	}
	return std::nullopt;
}

/**
 * Why tile @p changed taking shape @p shape would leave a junction on a diagonal, on it or beside it, in a shape its art
 * does not draw (DESIGN.md Diagonal roads, Junctions). Across the joint the art draws one of four things: nothing, a
 * flat plain straight of the joint's axis (or its half at the joint, beyond a mixed tile), pieces that each carry on
 * one of the junction's, or a junction tile of the same kind sharing the joint. Both tiles take road types that draw
 * alike (`RoadTypesDrawAlike`). No two junction tiles meet across any other edge.
 * @param changed The tile that changes.
 * @param shape Its shape after the change.
 * @return The error, or INVALID_STRING_ID when every junction keeps its shape.
 */
static StringID RoadJunctionShapeError(TileIndex changed, const RoadJunctionTileShape &shape)
{
	const StringID motorway_error = DiagonalMotorwayShapeError(changed, shape);
	if (motorway_error != INVALID_STRING_ID) return motorway_error;
	auto shape_at = [&](TileIndex t) { return t == changed ? shape : ReadRoadJunctionTileShape(t); };
	auto junction_broken = [&](TileIndex junction) {
		const RoadJunctionTileShape here = shape_at(junction);
		const std::optional<DiagDirection> joint = RoadJunctionShapeJoint(here);
		if (!joint.has_value()) return false;
		for (DiagDirection edge : EnumRange(DiagDirection::End)) {
			const TileIndex beyond = TileAddByDiagDir(junction, edge);
			if (!IsValidTile(beyond)) continue;
			const RoadJunctionTileShape there = shape_at(beyond);
			const DiagDirection back = ReverseDiagDir(edge);
			if (!there.bits.Any(DiagDirToRoadBits(back)) || !here.bits.Any(DiagDirToRoadBits(edge))) continue;
			const std::optional<DiagDirection> there_joint = RoadJunctionShapeJoint(there);
			if (edge != *joint) {
				if (there_joint.has_value()) return true;
				continue;
			}
			if (!there.normal) return true;
			if (there.pieces == TRACK_BIT_NONE) {
				/* A drag's end or a removal leaves half of it, toward the joint, which draws as a stock dead end. */
				const RoadBits straight = DiagDirToAxis(edge) == Axis::X ? ROAD_X : ROAD_Y;
				const bool straight_shape = there.bits == straight || there.bits == DiagDirToRoadBits(back);
				if (!HasExactlyOneBit(here.pieces) || !there.plain || !straight_shape || !RoadTypesDrawAlike(there.rt, here.rt)) return true;
				continue;
			}
			const TrackBits here_meeting = here.pieces & RoadHalfPiecesMeeting(DiagDirToRoadBits(edge));
			const TrackBits there_meeting = there.pieces & RoadHalfPiecesMeeting(DiagDirToRoadBits(back));
			if (!RoadTypesDrawAlike(there.rt, here.rt) || (there_meeting & ~RoadHalfPiecesOpposite(here_meeting)) != TRACK_BIT_NONE) return true;
			/* A junction tile across shares the joint and is the same kind, two mixed tiles or two V tiles. */
			if (there_joint.has_value() && (*there_joint != back || HasExactlyOneBit(there.pieces) != HasExactlyOneBit(here.pieces))) return true;
		}
		return false;
	};
	if (junction_broken(changed)) return STR_ERROR_ROAD_DIAGONAL_JUNCTION_SHAPE;
	for (DiagDirection edge : EnumRange(DiagDirection::End)) {
		const TileIndex beyond = TileAddByDiagDir(changed, edge);
		if (IsValidTile(beyond) && junction_broken(beyond)) return STR_ERROR_ROAD_DIAGONAL_JUNCTION_SHAPE;
	}
	return INVALID_STRING_ID;
}

/**
 * The error of putting a stop, depot, level crossing, bridge head or tunnel mouth on tile @p tile where a junction on a
 * diagonal stands on it or across its joint from it, which keeps a plain straight there (DESIGN.md Diagonal roads,
 * Junctions), or where it would meet a diagonal motorway's piece.
 * @param tile The tile the feature goes on, bare or holding road.
 * @param rtt Whether the feature adds road or tram.
 * @param feature_bits The road or tram bits the feature adds to the tile's own.
 * @param feature What the tile is once the feature stands on it.
 * @return The error, or success.
 */
CommandCost CheckRoadJunctionTakesFeature(TileIndex tile, RoadTramType rtt, RoadBits feature_bits, RoadTileFeature feature)
{
	RoadJunctionTileShape shape = ReadRoadJunctionTileShape(tile);
	(rtt == RoadTramType::Road ? shape.bits : shape.tram_bits) |= feature_bits;
	shape.feature = feature;
	shape.pieces = TRACK_BIT_NONE;
	shape.normal = false;
	shape.plain = false;
	const StringID error = RoadJunctionShapeError(tile, shape);
	if (error != INVALID_STRING_ID) return CommandCost(error);
	return CommandCost();
}

/** Whether a junction on a diagonal stands across a joint from road tile @p tile, so a town leaves it without road works. */
static bool IsRoadJunctionAcross(TileIndex tile)
{
	RoadJunctionTileShape shape = ReadRoadJunctionTileShape(tile);
	shape.plain = false;
	return RoadJunctionShapeError(tile, shape) != INVALID_STRING_ID;
}

/**
 * The partners of junction tile or across-the-joint tile @p tile, whose road type a conversion of @p tile must draw
 * alike (DESIGN.md Diagonal roads, Junctions).
 */
static std::vector<TileIndex> RoadJunctionPartners(TileIndex tile)
{
	std::vector<TileIndex> partners;
	if (!IsNormalRoadTile(tile)) return partners;
	for (DiagDirection edge : EnumRange(DiagDirection::End)) {
		const TileIndex beyond = TileAddByDiagDir(tile, edge);
		if (!IsValidTile(beyond) || !IsNormalRoadTile(beyond)) continue;
		if (!GetRoadBits(tile, RoadTramType::Road).Any(DiagDirToRoadBits(edge))) continue;
		if (!GetRoadBits(beyond, RoadTramType::Road).Any(DiagDirToRoadBits(ReverseDiagDir(edge)))) continue;
		const bool here_joint = IsRoadHalfPieceJunctionTile(tile) && GetRoadHalfPieceJoint(tile) == edge;
		const bool there_joint = IsRoadHalfPieceJunctionTile(beyond) && GetRoadHalfPieceJoint(beyond) == ReverseDiagDir(edge);
		if (here_joint || there_joint) partners.push_back(beyond);
	}
	return partners;
}

/**
 * Why a junction cannot join the one-way piece run on @p tile (DESIGN.md Diagonal roads, One-way runs). Only a town's
 * run takes one, as a town's one-way straight takes a side street or a player's road, and keeps its way there.
 */
static CommandCost RoadHalfPieceOneWayJunctionError(TileIndex tile)
{
	if (!HasRoadHalfPieces(tile) || GetRoadHalfPieceWay(tile).None()) return CommandCost();
	if (!IsRoadOwner(tile, RoadTramType::Road, OWNER_TOWN) || IsMotorwayRoadTile(tile)) return CommandCost(STR_ERROR_ONEWAY_ROADS_CAN_T_HAVE_JUNCTION);
	return CommandCost();
}

/** What a V tile becomes (DESIGN.md Diagonal roads, One-way runs): one run's corner, a T, or half of two diagonals crossing. */
enum class RoadHalfPieceVKind : uint8_t {
	Corner,
	T,
	Crossing,
};

/** The V tile that laying @p piece beside the lone piece @p existing on @p tile makes, and its joint. */
struct RoadHalfPieceVMade {
	RoadHalfPieceVKind kind;
	DiagDirection joint;
};

/**
 * What laying @p piece beside the lone piece @p existing on @p tile makes of it, where the two pieces overlap as a V.
 * The kind is read from the tile across the new joint, as GetRoadHalfPieceTRun and IsRoadHalfPieceCrossingTile read it.
 */
static RoadHalfPieceVMade MakeRoadHalfPieceV(TileIndex tile, TrackBits existing, TrackBits piece)
{
	const RoadBits shared = RoadHalfPiecesToRoadBits(existing) & RoadHalfPiecesToRoadBits(piece);
	DiagDirection joint = DiagDirection::Invalid;
	for (DiagDirection edge : EnumRange(DiagDirection::End)) {
		if (shared.Any(DiagDirToRoadBits(edge))) joint = edge;
	}
	const TileIndex beyond = TileAddByDiagDir(tile, joint);
	if (!IsValidTile(beyond) || !IsRoadHalfPieceTile(beyond)) return {RoadHalfPieceVKind::Corner, joint};
	if (IsRoadHalfPieceVTile(beyond) && GetRoadHalfPieceJoint(beyond) == ReverseDiagDir(joint)) return {RoadHalfPieceVKind::Crossing, joint};
	const bool runs_on = (GetRoadHalfPieces(beyond) & RoadHalfPiecesOpposite(existing | piece)) != TRACK_BIT_NONE;
	return {runs_on ? RoadHalfPieceVKind::T : RoadHalfPieceVKind::Corner, joint};
}

/**
 * Whether laying the pieces @p pieces as a pair on @p tile would take a way off a one-way piece run, which a pair never
 * does (DESIGN.md Diagonal roads, One-way runs): the tile's own piece, or a lone piece beside it that meets the pair, has
 * a way set. A pair's carriageways drive by the driver's side, which can run against the run and trap its traffic.
 */
static bool RoadHalfPiecePairMeetsOneWay(TileIndex tile, TrackBits pieces)
{
	if (GetRoadHalfPieceWay(tile).Any()) return true;
	for (DiagDirection edge : EnumRange(DiagDirection::End)) {
		const TileIndex beyond = TileAddByDiagDir(tile, edge);
		if (!IsValidTile(beyond) || !IsRoadHalfPieceTile(beyond) || IsRoadHalfPieceJunctionTile(beyond)) continue;
		if (!HasExactlyOneBit(GetRoadHalfPieces(beyond)) || GetRoadHalfPieceWay(beyond).None()) continue;
		if (!RoadHalfPiecesToRoadBits(GetRoadHalfPieces(beyond)).Any(DiagDirToRoadBits(ReverseDiagDir(edge)))) continue;
		if ((pieces & RoadHalfPiecesMeeting(DiagDirToRoadBits(edge))) != TRACK_BIT_NONE) return true;
	}
	return false;
}

/**
 * Why tile @p tile cannot become a junction on a diagonal (DESIGN.md Diagonal roads, Junctions), shared by both elements'
 * commands: only flat, two-way, plain road takes one, whoever owns it, or a town's one-way piece run. A V corner is
 * one run turning, no junction, so it keeps the run's way on anyone's run.
 * @param tile A normal road tile with a piece or a plain straight.
 * @param corner Whether the tile becomes a V corner of its piece's run.
 * @return The error, or a success.
 */
static CommandCost RoadHalfPieceJunctionError(TileIndex tile, bool corner = false)
{
	if (GetTileSlope(tile) != SLOPE_FLAT) return CommandCost(STR_ERROR_LAND_SLOPED_IN_WRONG_DIRECTION);
	if (HasRoadWorks(tile)) return CommandCost(STR_ERROR_ROAD_WORKS_IN_PROGRESS);
	if (HasTileRoadType(tile, RoadTramType::Tram) || !IsRoadHalfPieceType(GetRoadTypeRoad(tile))) return CommandCost(STR_ERROR_ROAD_DIAGONAL_IN_THE_WAY);
	if (GetDisallowedRoadDirections(tile).Any()) return CommandCost(STR_ERROR_ONEWAY_ROADS_CAN_T_HAVE_JUNCTION);
	if (HasRoadHalfPieces(tile) && GetRoadHalfPieceWay(tile).Any()) {
		CommandCost ret = corner ? CommandCost() : RoadHalfPieceOneWayJunctionError(tile);
		if (ret.Failed()) return ret;
	} else if (HasRoadHalfPieces(tile) && GetRoadHalfPieceOneWayTrackdirs(tile).has_value()) {
		return CommandCost(STR_ERROR_ROAD_DIAGONAL_CROSSING);
	}
	/* A pair is a dual carriageway, which takes junctions only once diagonal motorways exist. */
	for (DiagDirection edge : EnumRange(DiagDirection::End)) {
		const TileIndex beyond = TileAddByDiagDir(tile, edge);
		if (IsValidTile(beyond) && IsRoadHalfPiecePairTile(beyond)) return CommandCost(STR_ERROR_ROAD_DIAGONAL_CROSSING);
	}
	/* Anyone adds to a town's or another company's road, as stock road bits. */
	return EnsureNoVehicleOnGround(tile);
}

/** Gives @p tile the road type a build's conversion gives it, in a test run of an open trial, since the conversion's own test run writes nothing. */
static void TrialConvertRoad(DoCommandFlags flags, TileIndex tile, RoadTramType rtt, RoadType rt)
{
	if (flags.Test(DoCommandFlag::Execute) || !RoadBuildTrial::IsOpen()) return;
	RoadBuildTrial::Keep(tile);
	SetRoadType(tile, rtt, rt);
}

/**
 * Lay the whole straight on a tile holding one piece, making a mixed junction tile (DESIGN.md Diagonal roads,
 * Junctions). A half bit asks for the whole straight, so a town's road off a diagonal makes a side street.
 * The tile keeps its road type when that powers the asked type's vehicles, else it converts to the asked type as stock
 * road does.
 * @param flags Operation to perform.
 * @param tile A normal road tile with half-tile pieces.
 * @param pieces The road bits asked for.
 * @param rt The road type asked for.
 * @return The cost of this operation or an error.
 */
static CommandCost BuildRoadHalfPieceStraight(DoCommandFlags flags, TileIndex tile, RoadBits pieces, RoadType rt)
{
	const TrackBits existing = GetRoadHalfPieces(tile);
	if (!HasExactlyOneBit(existing) || IsRoadHalfPieceMixedTile(tile)) return CommandCost(STR_ERROR_ROAD_DIAGONAL_IN_THE_WAY);
	const RoadBits piece_bits = RoadHalfPiecesToRoadBits(existing);
	const RoadBits extra = RoadBits(pieces).Reset(piece_bits);
	RoadBits straight;
	if (ROAD_X.All(extra)) {
		straight = ROAD_X;
	} else if (ROAD_Y.All(extra)) {
		straight = ROAD_Y;
	} else {
		return CommandCost(STR_ERROR_ROAD_DIAGONAL_IN_THE_WAY);
	}
	CommandCost ret = RoadHalfPieceJunctionError(tile);
	if (ret.Failed()) return ret;

	CommandCost cost(ExpensesType::Construction);
	const RoadType existing_rt = GetRoadTypeRoad(tile);
	if (HasPowerOnRoad(rt, existing_rt)) {
		rt = existing_rt;
	} else if (HasPowerOnRoad(existing_rt, rt)) {
		if (!IsRoadHalfPieceType(rt)) return CommandCost(STR_ERROR_ROAD_DIAGONAL_TYPE);
	} else {
		return CMD_ERROR;
	}
	const RoadBits bits_new = piece_bits | straight;
	RoadJunctionTileShape shape = ReadRoadJunctionTileShape(tile);
	shape.bits = bits_new;
	shape.rt = rt;
	const StringID shape_error = RoadJunctionShapeError(tile, shape);
	if (shape_error != INVALID_STRING_ID) return CommandCost(shape_error);
	const StringID light_error = RoadLightBuildError({tile}, [&]() { SetRoadBits(tile, bits_new, RoadTramType::Road); });
	if (light_error != INVALID_STRING_ID) return CommandCost(light_error);
	if (rt != existing_rt) {
		CommandCost converted = Command<Commands::ConvertRoad>::Do(flags, tile, tile, rt, false);
		if (converted.Failed()) return converted;
		cost.AddCost(converted.GetCost());
		TrialConvertRoad(flags, tile, RoadTramType::Road, rt);
	}

	const uint bits_added = bits_new.Count() - piece_bits.Count();
	if (flags.Test(DoCommandFlag::Execute) || RoadBuildTrial::IsOpen()) {
		RoadBuildTrial::Keep(tile);
		SetRoadBits(tile, bits_new, RoadTramType::Road);
	}
	if (flags.Test(DoCommandFlag::Execute)) {
		if (RoadLayoutChangeNotificationEnabled(true)) NotifyRoadLayoutChangedIfTileNonLeaf(tile, RoadTramType::Road, bits_new);
		UpdateCompanyRoadInfrastructure(rt, GetRoadOwner(tile, RoadTramType::Road), bits_added);
		UpdateRoadCachedOneWayStatesAroundTile(tile);
		MarkTileDirtyByTile(tile);
		HalfPieceNeighboursChanged(tile);
	}
	cost.AddCost(bits_added * RoadBuildCost(rt));
	return cost;
}

/**
 * Build a piece of road.
 * @param flags operation to perform
 * @param tile tile where to build road
 * @param pieces road pieces to build (RoadBits)
 * @param rt road type
 * @param toggle_drd disallowed directions to toggle
 * @param town_id the town that is building the road (TownID::Invalid() if not applicable)
 * @param build_flags build road flags
 * @return the cost of this operation or an error
 */
CommandCost CmdBuildRoad(DoCommandFlags flags, TileIndex tile, RoadBits pieces, RoadType rt, DisallowedRoadDirections toggle_drd, TownID town_id, BuildRoadFlags build_flags)
{
	CompanyID company = _current_company;
	CommandCost cost(ExpensesType::Construction);

	RoadBits existing{};
	RoadBits other_bits{};

	/* Road pieces are max 4 bitset values (NE, NW, SE, SW) and town can only be non-zero
	 * if a non-company is building the road */
	if ((Company::IsValidID(company) && town_id != TownID::Invalid()) || (company == OWNER_TOWN && !Town::IsValidID(town_id)) || (company == OWNER_DEITY && town_id != TownID::Invalid())) return CMD_ERROR;
	if (company != OWNER_TOWN) {
		const Town *town = CalcClosestTownFromTile(tile);
		town_id = (town != nullptr) ? town->index : TownID::Invalid();

		if (company == OWNER_DEITY) {
			company = OWNER_TOWN;

			/* If we are not within a town, we are not owned by the town */
			if (town == nullptr || DistanceSquare(tile, town->xy) > town->cache.squared_town_zone_radius[to_underlying(HouseZone::TownEdge)]) {
				company = OWNER_NONE;
			}
		}
	}

	/* do not allow building 'zero' road bits, code wouldn't handle it */
	if (pieces.None() || !IsValidRoadBits(pieces) || !IsValidDisallowedRoadDirections(toggle_drd)) return CMD_ERROR;
	if (!ValParamRoadType(rt)) return CMD_ERROR;
	if (flags.Test(DoCommandFlag::Town) && !MayTownModifyRoad(tile)) return CMD_ERROR;
	/* A town lays no new road in a station ring, so the station can grow. */
	const bool town_grows = _current_company == OWNER_TOWN && !HasFlag(build_flags, BuildRoadFlags::PutBack);
	if (town_grows && !IsTileType(tile, TileType::Road) && InTownRoadKeepOut(tile)) return CMD_ERROR;
	/* A town street meets a main road only between its junctions, so the main road keeps its run. It also keeps a one-way road one-way. */
	if (town_grows && !MainRoadTakesStreet(tile, pieces, rt)) return CMD_ERROR;

	Slope tileh = GetTileSlope(tile);
	RoadTramType rtt = GetRoadTramType(rt);

	/* Motorway comes only from the motorway drag, and other road joins it only at a ramp. */
	bool motorway_ramp = false;
	if (!_motorway_command) {
		if (IsMotorwayRoadType(rt)) return CommandCost(STR_ERROR_MOTORWAY_DRAG_ONLY);
		if (IsMotorwayRoadTile(tile)) {
			const StringID error = MotorwayJoinError(tile, pieces, rtt, toggle_drd);
			if (error != INVALID_STRING_ID) return CommandCost(error);
			motorway_ramp = (pieces & ~GetAnyRoadBits(tile, RoadTramType::Road)).Any();
		} else if (rtt == RoadTramType::Road) {
			const StringID error = MotorwayRoadMeetError(tile, pieces & ~GetAnyRoadBits(tile, RoadTramType::Road));
			if (error != INVALID_STRING_ID) return CommandCost(error);
		}
	}
	if (!IsRoadYardTile(tile)) {
		const StringID error = YardHeadMeetError(tile, pieces & ~GetAnyRoadBits(tile, rtt));
		if (error != INVALID_STRING_ID) return CommandCost(error);
	}

	bool need_to_clear = false;
	switch (GetTileType(tile)) {
		case TileType::Road:
			switch (GetRoadTileType(tile)) {
				case RoadTileType::Normal: {
					if (HasRoadWorks(tile)) return CommandCost(STR_ERROR_ROAD_WORKS_IN_PROGRESS);
					if (HasRoadHalfPieces(tile)) {
						if (toggle_drd.Any()) return CommandCost(STR_ERROR_ROAD_DIAGONAL_ONE_WAY);
						/* A drag that ends on a piece's open edge passes it, so a straight road can be laid up to a piece. */
						if (rtt == RoadTramType::Road && GetRoadBits(tile, rtt).All(pieces)) return CommandCost(STR_ERROR_ALREADY_BUILT);
						if (rtt != RoadTramType::Road) return CommandCost(STR_ERROR_ROAD_DIAGONAL_IN_THE_WAY);
						return BuildRoadHalfPieceStraight(flags, tile, pieces, rt);
					}

					other_bits = GetRoadBits(tile, OtherRoadTramType(rtt));
					if (!HasTileRoadType(tile, rtt)) break;

					existing = GetRoadBits(tile, rtt);
					bool crossing = !IsStraightRoad(existing | pieces);
					/* A side street or a player's road can join a town's one-way road, which clears the one-way on that tile (DESIGN.md Avenues). */
					const bool town_one_way = rtt == RoadTramType::Road && toggle_drd.None() && IsRoadOwner(tile, RoadTramType::Road, OWNER_TOWN) && !IsMotorwayRoadTile(tile);
					if (rtt == RoadTramType::Road && (GetDisallowedRoadDirections(tile).Any() || toggle_drd.Any()) && crossing && !motorway_ramp && !town_one_way) {
						/* Junctions cannot be one-way */
						return CommandCost(STR_ERROR_ONEWAY_ROADS_CAN_T_HAVE_JUNCTION);
					}
					if (existing.All(pieces)) {
						/* We only want to set the (dis)allowed road directions */
						if (toggle_drd.Any() && rtt == RoadTramType::Road) {
							Owner owner = GetRoadOwner(tile, rtt);
							if (owner != OWNER_NONE) {
								CommandCost ret = CheckOwnership(owner, tile);
								if (ret.Failed()) return ret;
							}

							DisallowedRoadDirections dis_existing = GetDisallowedRoadDirections(tile);
							DisallowedRoadDirections dis_new = GetDisallowedRoadDirections(tile).Flip(toggle_drd);

							/* We allow removing disallowed directions to break up
							 * deadlocks, but adding them can break articulated
							 * vehicles. As such, only when less is disallowed,
							 * i.e. bits are removed, we skip the vehicle check. */
							if (CountBits(dis_existing) <= CountBits(dis_new)) {
								CommandCost ret = EnsureNoVehicleOnGround(tile);
								if (ret.Failed()) return ret;
							}

							/* Ignore half built tiles */
							if ((flags.Test(DoCommandFlag::Execute) || RoadBuildTrial::IsOpen()) && IsStraightRoad(existing)) {
								RoadBuildTrial::Keep(tile);
								SetDisallowedRoadDirections(tile, dis_new);
							}
							if (flags.Test(DoCommandFlag::Execute) && IsStraightRoad(existing)) {
								MarkTileDirtyByTile(tile);
								MarkMotorwayPeelsDirty(tile);
								NotifyRoadLayoutChanged(CountBits(dis_existing) > CountBits(dis_new));
								UpdateRoadCachedOneWayStatesAroundTile(tile);
								HalfPieceNeighboursChanged(tile);
							}
							return CommandCost();
						}
						return CommandCost(STR_ERROR_ALREADY_BUILT);
					}
					/* Disallow breaking end-of-line of someone else
					 * so trams can still reverse on this tile. */
					if (rtt == RoadTramType::Tram && HasExactlyOneBit(existing)) {
						Owner owner = GetRoadOwner(tile, rtt);
						if (Company::IsValidID(owner)) {
							CommandCost ret = CheckOwnership(owner);
							if (ret.Failed()) return ret;
						}
					}
					break;
				}

				case RoadTileType::Crossing:
					if (RoadNoLevelCrossing(rt)) {
						return CommandCost(STR_ERROR_CROSSING_DISALLOWED_ROAD);
					}

					other_bits = GetCrossingRoadBits(tile);
					if (pieces.Any(ComplementRoadBits(other_bits))) goto do_clear;
					pieces = other_bits; // we need to pay for both roadbits

					if (HasTileRoadType(tile, rtt)) return CommandCost(STR_ERROR_ALREADY_BUILT);
					{
						CommandCost junction_ret = CheckRoadJunctionTakesFeature(tile, rtt, pieces, RoadTileFeature::Crossing);
						if (junction_ret.Failed()) return junction_ret;
					}
					break;

				case RoadTileType::Depot:
					if (GetAnyRoadBits(tile, rtt).All(pieces)) return CommandCost(STR_ERROR_ALREADY_BUILT);
					goto do_clear;

				default: NOT_REACHED();
			}
			break;

		case TileType::Railway: {
			if (IsSteepSlope(tileh)) {
				return CommandCost(STR_ERROR_LAND_SLOPED_IN_WRONG_DIRECTION);
			}

			/* Level crossings may only be built on these slopes */
			if (!HasBit(VALID_LEVEL_CROSSING_SLOPES, tileh)) {
				return CommandCost(STR_ERROR_LAND_SLOPED_IN_WRONG_DIRECTION);
			}

			if (!_settings_game.construction.crossing_with_competitor && company != OWNER_TOWN && company != OWNER_DEITY) {
				CommandCost ret = CheckTileOwnership(tile);
				if (ret.Failed()) return ret;
			}

			if (GetRailTileType(tile) != RailTileType::Normal) goto do_clear;

			if (RoadNoLevelCrossing(rt)) {
				return CommandCost(STR_ERROR_CROSSING_DISALLOWED_ROAD);
			}

			if (RailNoLevelCrossings(GetRailType(tile))) {
				return CommandCost(STR_ERROR_CROSSING_DISALLOWED_RAIL);
			}

			Axis roaddir;
			switch (GetTrackBits(tile)) {
				case TRACK_BIT_X:
					if (pieces.Any(ROAD_X)) goto do_clear;
					roaddir = Axis::Y;
					break;

				case TRACK_BIT_Y:
					if (pieces.Any(ROAD_Y)) goto do_clear;
					roaddir = Axis::X;
					break;

				default: goto do_clear;
			}

			/* A crossing carries the whole axis, whatever half was asked for. */
			const StringID yard_error = YardHeadMeetError(tile, AxisToRoadBits(roaddir));
			if (yard_error != INVALID_STRING_ID) return CommandCost(yard_error);
			{
				CommandCost junction_ret = CheckRoadJunctionTakesFeature(tile, rtt, AxisToRoadBits(roaddir), RoadTileFeature::Crossing);
				if (junction_ret.Failed()) return junction_ret;
			}

			CommandCost ret = EnsureNoVehicleOnGround(tile);
			if (ret.Failed()) return ret;
			const StringID light_error = RoadLightBuildError({tile}, [&]() {
				MakeRoadCrossing(tile, company, company, GetTileOwner(tile), roaddir, GetRailType(tile), rtt == RoadTramType::Road ? rt : INVALID_ROADTYPE, rtt == RoadTramType::Tram ? rt : INVALID_ROADTYPE, town_id);
			});
			if (light_error != INVALID_STRING_ID) return CommandCost(light_error);

			if (!flags.Test(DoCommandFlag::Execute) && RoadBuildTrial::IsOpen()) {
				RoadBuildTrial::Keep(tile);
				const bool reserved = HasBit(GetRailReservationTrackBits(tile), AxisToTrack(OtherAxis(roaddir)));
				MakeRoadCrossing(tile, company, company, GetTileOwner(tile), roaddir, GetRailType(tile), rtt == RoadTramType::Road ? rt : INVALID_ROADTYPE, rtt == RoadTramType::Tram ? rt : INVALID_ROADTYPE, town_id);
				SetCrossingReservation(tile, reserved);
			}
			if (flags.Test(DoCommandFlag::Execute)) {
				Track railtrack = AxisToTrack(OtherAxis(roaddir));
				YapfNotifyTrackLayoutChange(tile, railtrack);
				/* Update company infrastructure counts. A level crossing has two road bits. */
				UpdateCompanyRoadInfrastructure(rt, company, 2);

				/* Update rail count for level crossings. The plain track is already
				 * counted, so only add the difference to the level crossing cost. */
				Company *c = Company::GetIfValid(GetTileOwner(tile));
				if (c != nullptr) {
					c->infrastructure.rail[GetRailType(tile)] += LEVELCROSSING_TRACKBIT_FACTOR - 1;
					DirtyCompanyInfrastructureWindows(c->index);
				}

				/* Always add road to the roadtypes (can't draw without it) */
				bool reserved = HasBit(GetRailReservationTrackBits(tile), railtrack);
				MakeRoadCrossing(tile, company, company, GetTileOwner(tile), roaddir, GetRailType(tile), rtt == RoadTramType::Road ? rt : INVALID_ROADTYPE, (rtt == RoadTramType::Tram) ? rt : INVALID_ROADTYPE, town_id);
				SetCrossingReservation(tile, reserved);
				UpdateLevelCrossing(tile, false);
				MarkDirtyAdjacentLevelCrossingTilesOnAdd(tile, GetCrossingRoadAxis(tile));
				if (RoadLayoutChangeNotificationEnabled(true)) NotifyRoadLayoutChangedIfTileNonLeaf(tile, rtt, GetCrossingRoadBits(tile));
				if (rtt == RoadTramType::Road) {
					UpdateRoadCachedOneWayStatesAroundTile(tile);
				}
				if (_settings_game.vehicle.train_braking_model == TBM_REALISTIC) {
					AddTrackToSignalBuffer(tile, railtrack, GetTileOwner(tile));
					UpdateSignalsInBuffer();
				}
				MarkTileDirtyByTile(tile);
			}
			return CommandCost(ExpensesType::Construction, 2 * RoadBuildCost(rt));
		}

		case TileType::Station: {
			if (IsRoadYardTile(tile)) {
				if (rtt == RoadTramType::Tram) return CommandCost(STR_ERROR_YARD_NO_TRAMS);
				if (toggle_drd != DRD_NONE) return CommandCost(STR_ERROR_YARD_ONE_WAY);
			}
			if (GetAnyRoadBits(tile, rtt).All(pieces)) {
				if (toggle_drd != DRD_NONE && rtt == RoadTramType::Road && IsDriveThroughStopTile(tile)) {
					Owner owner = GetRoadOwner(tile, rtt);
					if (owner != OWNER_NONE) {
						CommandCost ret = CheckOwnership(owner, tile);
						if (ret.Failed()) return ret;
					}

					DisallowedRoadDirections dis_existing = GetDriveThroughStopDisallowedRoadDirections(tile);
					DisallowedRoadDirections dis_new      = dis_existing ^ toggle_drd;

					/* We allow removing disallowed directions to break up
					 * deadlocks, but adding them can break articulated
					 * vehicles. As such, only when less is disallowed,
					 * i.e. bits are removed, we skip the vehicle check. */
					if (CountBits(dis_existing) <= CountBits(dis_new)) {
						CommandCost ret = EnsureNoVehicleOnGround(tile);
						if (ret.Failed()) return ret;
					}

					if (flags.Test(DoCommandFlag::Execute)) {
						UpdateRoadStopTileDisallowedRoadDirection(tile, dis_new);
						MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
						NotifyRoadLayoutChanged(CountBits(dis_existing) > CountBits(dis_new));
						UpdateRoadCachedOneWayStatesAroundTile(tile);
					}
					return CommandCost();
				}
				return CommandCost(STR_ERROR_ALREADY_BUILT);
			} else {
				toggle_drd = DRD_NONE;
			}
			if (!IsDriveThroughStopTile(tile)) goto do_clear;

			RoadBits curbits = AxisToRoadBits(GetDriveThroughStopAxis(tile));
			if (pieces.Any(ComplementRoadBits(curbits))) goto do_clear;
			pieces = curbits; // we need to pay for both roadbits

			if (HasTileRoadType(tile, rtt)) return CommandCost(STR_ERROR_ALREADY_BUILT);
			{
				CommandCost junction_ret = CheckRoadJunctionTakesFeature(tile, rtt, pieces, IsRoadWaypoint(tile) ? RoadTileFeature::Waypoint : RoadTileFeature::Stop);
				if (junction_ret.Failed()) return junction_ret;
			}
			/* Road on a tram-only stop makes it a lay-by, whose furniture needs more room under a bridge. */
			if (rtt == RoadTramType::Road && IsBridgeAbove(tile)) {
				const DiagDirection entrance = AxisToDiagDir(GetDriveThroughStopAxis(tile));
				CommandCost ret = IsRoadStopBridgeAboveOK(tile, GetRoadStopSpec(tile), GetStationType(tile), true, false, true, entrance, GetBridgeAboveInfo(tile));
				if (ret.Failed()) return ret;
			}
			break;
		}

		case TileType::TunnelBridge: {
			if (GetTunnelBridgeTransportType(tile) != TransportType::Road) goto do_clear;

			const TileIndex other_end = GetOtherTunnelBridgeEnd(tile);

			if (IsBridge(tile)) {
				const DiagDirection entrance_dir = GetTunnelBridgeDirection(tile);
				const RoadBits entrance_piece = DiagDirToRoadBits(entrance_dir);
				const RoadBits axial_pieces = AxisToRoadBits(DiagDirToAxis(entrance_dir));
				existing = GetCustomBridgeHeadRoadBits(tile, rtt);

				if (!HasBridgeFlatRamp(tileh, DiagDirToAxis(entrance_dir)) || HasFlag(build_flags, BuildRoadFlags::NoCustomBridgeHeads)) {
					/* Ordinary bridge heads only */
					/* Only allow building the outer roadbit, so building long roads stops at existing bridges */
					if (MirrorRoadBits(entrance_piece) != pieces) goto do_clear;
					pieces = axial_pieces;
				}

				if (rtt == RoadTramType::Road && (GetBridgeDisallowedRoadDirections(tile) != DRD_NONE || toggle_drd != DRD_NONE) &&
						((existing | pieces) != axial_pieces || (GetCustomBridgeHeadRoadBits(other_end, rtt) & ~axial_pieces).Any())) {
					/* Junctions cannot be one-way */
					return CommandCost(STR_ERROR_ONEWAY_ROADS_CAN_T_HAVE_JUNCTION);
				}

				if ((existing & pieces) == pieces) {
					/* We only want to set the (dis)allowed road directions */
					if (toggle_drd != DRD_NONE && rtt == RoadTramType::Road) {
						if ((pieces & ~axial_pieces).Any() || GetCustomBridgeHeadRoadBits(other_end, rtt) != axial_pieces) return CommandCost(STR_ERROR_ONEWAY_ROADS_CAN_T_HAVE_JUNCTION);

						Owner owner = GetRoadOwner(tile, rtt);
						if (owner != OWNER_NONE) {
							CommandCost ret = CheckOwnership(owner, tile);
							if (ret.Failed()) return ret;
						}

						DisallowedRoadDirections dis_existing = GetBridgeDisallowedRoadDirections(tile);
						DisallowedRoadDirections dis_new      = dis_existing ^ toggle_drd;

						/* We allow removing disallowed directions to break up
						 * deadlocks, but adding them can break articulated
						 * vehicles. As such, only when less is disallowed,
						 * i.e. bits are removed, we skip the vehicle check. */
						if (CountBits(dis_existing) <= CountBits(dis_new)) {
							CommandCost ret = TunnelBridgeIsFree(tile, other_end);
							if (ret.Failed()) return ret;
						}

						/* Ignore half built tiles */
						if (flags.Test(DoCommandFlag::Execute) || RoadBuildTrial::IsOpen()) {
							RoadBuildTrial::Keep(tile);
							RoadBuildTrial::Keep(other_end);
							SetBridgeDisallowedRoadDirections(tile, dis_new);
							SetBridgeDisallowedRoadDirections(other_end, dis_new);
						}
						if (flags.Test(DoCommandFlag::Execute)) {
							MarkTileDirtyByTile(tile);
							MarkTileDirtyByTile(other_end);
							NotifyRoadLayoutChanged(CountBits(dis_existing) > CountBits(dis_new));
							UpdateRoadCachedOneWayStatesAroundTile(tile);
							UpdateRoadCachedOneWayStatesAroundTile(other_end);
						}
						return CommandCost();
					}
					return CommandCost(STR_ERROR_ALREADY_BUILT);
				}

				if ((pieces & ~axial_pieces).Any() && !_settings_game.construction.build_on_slopes) {
					return CommandCost(STR_ERROR_LAND_SLOPED_IN_WRONG_DIRECTION);
				}

				/* Steep slopes behave the same as slopes with one corner raised. */
				const Slope normalised_tileh = IsSteepSlope(tileh) ? SlopeWithOneCornerRaised(GetHighestSlopeCorner(tileh)) : tileh;

				if ((_invalid_tileh_slopes_road[0][normalised_tileh & SLOPE_ELEVATED] & (pieces & ~entrance_piece)) != ROAD_NONE) {
					return CommandCost(STR_ERROR_LAND_SLOPED_IN_WRONG_DIRECTION);
				}

				/* Don't allow adding roadtype to the bridge/tunnel when vehicles are already driving on it */
				CommandCost ret = TunnelBridgeIsFree(tile, other_end);
				if (ret.Failed()) return ret;
				{
					CommandCost junction_ret = CheckRoadJunctionTakesFeature(tile, rtt, pieces, RoadTileFeature::Bridge);
					if (junction_ret.Failed()) return junction_ret;
				}

				if ((existing | pieces) == entrance_piece) {
					/*
					 * Don't allow the custom bridge head bits to be only the entrance piece
					 * as this makes road vehicles go haywire
					 */
					pieces = axial_pieces;
				}

				RoadBits added_pieces = (existing | pieces) & ~existing;
				uint added_pieces_count = CountBits(added_pieces);

				RoadType existing_rt = GetRoadType(tile, rtt);
				if (existing_rt != INVALID_ROADTYPE && existing_rt != rt) {
					if (HasPowerOnRoad(rt, existing_rt)) {
						rt = existing_rt;
					} else if (HasPowerOnRoad(existing_rt, rt)) {
						cost.AddCost(CountBits(existing) * RoadConvertCost(existing_rt, rt));
						if (existing.Any(entrance_piece)) {
							cost.AddCost((CountBits(GetCustomBridgeHeadRoadBits(other_end, rtt)) + (GetTunnelBridgeLength(tile, other_end) * 2)) * RoadConvertCost(existing_rt, rt));
						}
					} else {
						return CMD_ERROR;
					}
				}

				RoadBits other_end_added_pieces = ROAD_NONE;
				RoadBits other_end_existing = ROAD_NONE;

				if (added_pieces.Any(entrance_piece)) {
					/* adding road to whole bridge */

					other_end_added_pieces = MirrorRoadBits(entrance_piece);
					added_pieces_count += 1 + (GetTunnelBridgeLength(tile, other_end) * 2);

					other_end_existing = GetCustomBridgeHeadRoadBits(other_end, rtt);
					assert((other_end_added_pieces & other_end_existing) == ROAD_NONE);

					if (other_end_existing == ROAD_NONE) {
						/*
						 * Don't allow the other end custom bridge head bits to be only the entrance piece
						 * as this makes road vehicles go haywire
						 */
						other_end_added_pieces = axial_pieces;
						added_pieces_count++;
					} else {
						RoadType other_end_rt = GetRoadType(other_end, rtt);
						if (other_end_rt != rt) {
							/* Also check owner of the other side of the bridge, in case it differs */
							Owner other_end_owner = GetRoadOwner(other_end, rtt);
							if (!CanConvertUnownedRoadType(other_end_owner, rtt)) {
								CommandCost ret = CheckOwnership(other_end_owner, other_end);
								if (ret.Failed()) {
									return ret;
								}
							}
							if (HasPowerOnRoad(other_end_rt, rt)) {
								cost.AddCost(CountBits(other_end_existing) * RoadConvertCost(other_end_rt, rt));
							} else {
								return CMD_ERROR;
							}
						}
					}
				}

				cost.AddCost(added_pieces_count * RoadBuildCost(rt));

				if (flags.Test(DoCommandFlag::Execute)) {
					SubtractRoadTunnelBridgeInfrastructure(tile, other_end);

					SetRoadType(tile, rtt, rt);
					if (existing.None()) {
						SetRoadOwner(tile, rtt, company);
					}
					SetCustomBridgeHeadRoadBits(tile, rtt, existing | pieces);
					if (other_end_added_pieces.Any()) {
						SetRoadType(other_end, rtt, rt);
						if (other_end_existing.None()) {
							SetRoadOwner(other_end, rtt, company);
						}
						SetCustomBridgeHeadRoadBits(other_end, rtt, other_end_existing | other_end_added_pieces);
					} else if (existing.Any(entrance_piece)) {
						SetRoadType(other_end, rtt, rt);
					}

					MarkBridgeDirty(tile, other_end);

					AddRoadTunnelBridgeInfrastructure(tile, other_end);
					NotifyRoadLayoutChanged(true);
					if (rtt == RoadTramType::Road) {
						SetBridgeDisallowedRoadDirections(tile, DRD_NONE);
						SetBridgeDisallowedRoadDirections(other_end, DRD_NONE);
						UpdateRoadCachedOneWayStatesAroundTile(tile);
						UpdateRoadCachedOneWayStatesAroundTile(other_end);
					}
					HalfPieceNeighboursChanged(tile);
					HalfPieceNeighboursChanged(other_end);
					DirtyAllCompanyInfrastructureWindows();
				}

				return cost;
			} else { // IsTunnel(tile)
				/* Only allow building the outer roadbit, so building long roads stops at existing bridges */
				if (MirrorRoadBits(DiagDirToRoadBits(GetTunnelBridgeDirection(tile))) != pieces) goto do_clear;
				if (HasTileRoadType(tile, rtt)) return CommandCost(STR_ERROR_ALREADY_BUILT);
				if (RoadNoTunnels(rt)) return CommandCost(STR_ERROR_TUNNEL_DISALLOWED_ROAD);

				/* Don't allow adding roadtype to the bridge/tunnel when vehicles are already driving on it */
				CommandCost ret = TunnelBridgeIsFree(tile, other_end);
				if (ret.Failed()) return ret;
				{
					CommandCost junction_ret = CheckRoadJunctionTakesFeature(tile, rtt, pieces, RoadTileFeature::Tunnel);
					if (junction_ret.Failed()) return junction_ret;
				}
			}
			break;
		}

		default: {
do_clear:;
			need_to_clear = true;
			break;
		}
	}

	bool slope_checked = false;
	if (other_bits != pieces) {
		/* Check the foundation/slopes when adding road/tram bits */
		CommandCost ret = CheckRoadSlope(tileh, &pieces, existing, other_bits);
		/* Return an error if we need to build a foundation (ret != 0) but the
		 * current setting is turned off */
		if (ret.Failed() || (ret.GetCost() != 0 && !_settings_game.construction.build_on_slopes)) {
			return CommandCost(STR_ERROR_LAND_SLOPED_IN_WRONG_DIRECTION);
		}
		cost.AddCost(ret.GetCost());
		slope_checked = true;
	}

	/* Before the clear and conversion, since a caller can execute with no test run first. */
	if (need_to_clear || IsNormalRoadTile(tile)) {
		/* A third road at a joint, tram or a bent straight across one breaks a junction on a diagonal. */
		RoadJunctionTileShape shape = need_to_clear ? RoadJunctionTileShape{} : ReadRoadJunctionTileShape(tile);
		shape.normal = true;
		if (rtt == RoadTramType::Road) {
			shape.bits = existing | pieces;
			shape.rt = rt;
			/* The tile keeps a road type that powers the asked one, as the conversion below does. */
			if (!need_to_clear && IsNormalRoadTile(tile)) {
				const RoadType existing_rt = GetRoadType(tile, rtt);
				if (existing_rt != INVALID_ROADTYPE && HasPowerOnRoad(rt, existing_rt)) shape.rt = existing_rt;
			}
			shape.plain = tileh == SLOPE_FLAT && (need_to_clear || !HasTileRoadType(tile, RoadTramType::Tram));
		} else {
			shape.tram_bits = existing | pieces;
			shape.plain = false;
		}
		const StringID shape_error = RoadJunctionShapeError(tile, shape);
		if (shape_error != INVALID_STRING_ID) return CommandCost(shape_error);
	}
	const StringID light_error = RoadLightBuildError({tile}, [&]() {
		if (need_to_clear) {
			MakeRoadNormal(tile, pieces, rtt == RoadTramType::Road ? rt : INVALID_ROADTYPE, rtt == RoadTramType::Tram ? rt : INVALID_ROADTYPE, town_id, company, company);
			return;
		}
		if (IsNormalRoadTile(tile)) SetRoadBits(tile, existing | pieces, rtt);
		const RoadType existing_rt = GetRoadType(tile, rtt);
		if (existing_rt == INVALID_ROADTYPE || !HasPowerOnRoad(rt, existing_rt)) SetRoadType(tile, rtt, rt);
	});
	if (light_error != INVALID_STRING_ID) return CommandCost(light_error);

	if (need_to_clear) {
		CommandCost ret = Command<Commands::LandscapeClear>::Do(flags, tile);
		if (ret.Failed()) return ret;
		cost.AddCost(ret.GetCost());
	}

	if (slope_checked) {
		/* The slope may have grown a half piece into a whole one, toward a head. */
		if (!IsRoadYardTile(tile)) {
			const StringID error = YardHeadMeetError(tile, pieces & ~GetAnyRoadBits(tile, rtt));
			if (error != INVALID_STRING_ID) return CommandCost(error);
		}
	}

	if (!need_to_clear) {
		if (IsTileType(tile, TileType::Road)) {
			/* Don't put the pieces that already exist */
			pieces.Reset(existing);

			/* Check if new road bits will have the same foundation as other existing road types */
			if (IsNormalRoad(tile)) {
				Slope slope = GetTileSlope(tile);
				Foundation found_new = GetRoadFoundation(slope, pieces | existing);

				RoadBits bits = GetRoadBits(tile, OtherRoadTramType(rtt));
				/* do not check if there are not road bits of given type */
				if (bits.Any() && GetRoadFoundation(slope, bits) != found_new) {
					return CommandCost(STR_ERROR_LAND_SLOPED_IN_WRONG_DIRECTION);
				}
			}
		}

		CommandCost ret = EnsureNoVehicleOnGround(tile);
		if (ret.Failed()) return ret;

		if (IsNormalRoadTile(tile)) {
			/* If the road types don't match, try to convert only if vehicles of
			 * the new road type are not powered on the present road type and vehicles of
			 * the present road type are powered on the new road type. */
			RoadType existing_rt = GetRoadType(tile, rtt);
			if (existing_rt != INVALID_ROADTYPE && existing_rt != rt) {
				if (HasPowerOnRoad(rt, existing_rt)) {
					rt = existing_rt;
				} else if (HasPowerOnRoad(existing_rt, rt)) {
					CommandCost ret = Command<Commands::ConvertRoad>::Do(flags, tile, tile, rt, false);
					if (ret.Failed()) return ret;
					cost.AddCost(ret.GetCost());
					TrialConvertRoad(flags, tile, rtt, rt);
				} else {
					return CMD_ERROR;
				}
			}
		}
	}

	uint num_pieces = (!need_to_clear && IsTileType(tile, TileType::TunnelBridge)) ?
			/* There are 2 pieces on *every* tile of the bridge or tunnel */
			2 * (GetTunnelBridgeLength(GetOtherTunnelBridgeEnd(tile), tile) + 2) :
			/* Count pieces */
			CountBits(pieces);

	cost.AddCost(num_pieces * RoadBuildCost(rt));

	const bool execute = flags.Test(DoCommandFlag::Execute);
	/* A trial lays the map bits of a plain road tile alone, which RoadBuildTrial puts back. Its clear ran as a test, so the
	 * tile still holds what the road replaces. */
	const bool trial = !execute && RoadBuildTrial::IsOpen() && (need_to_clear || IsNormalRoadTile(tile));
	if (execute || trial) {
		RoadBuildTrial::Keep(tile);
		switch (trial && need_to_clear ? TileType::Clear : GetTileType(tile)) {
			case TileType::Road: {
				RoadTileType rttype = GetRoadTileType(tile);
				if (existing.None() || rttype == RoadTileType::Crossing) {
					SetRoadType(tile, rtt, rt);
					SetRoadOwner(tile, rtt, company);
					if (rtt == RoadTramType::Road) SetTownIndex(tile, town_id);
				}
				if (rttype != RoadTileType::Crossing) SetRoadBits(tile, existing | pieces, rtt);
				if (execute && RoadLayoutChangeNotificationEnabled(true)) NotifyRoadLayoutChangedIfTileNonLeaf(tile, rtt, existing | pieces);
				break;
			}

			case TileType::TunnelBridge: {
				TileIndex other_end = GetOtherTunnelBridgeEnd(tile);

				SetRoadType(other_end, rtt, rt);
				SetRoadType(tile, rtt, rt);
				SetRoadOwner(other_end, rtt, company);
				SetRoadOwner(tile, rtt, company);

				/* Mark tiles dirty that have been repaved */
				if (IsBridge(tile)) {
					NOT_REACHED();
				} else {
					MarkTileDirtyByTile(other_end);
					MarkTileDirtyByTile(tile);
				}
				if (rtt == RoadTramType::Road) {
					UpdateRoadCachedOneWayStatesAroundTile(other_end);
				}
				HalfPieceNeighboursChanged(other_end);
				NotifyRoadLayoutChanged(true);
				break;
			}

			case TileType::Station: {
				assert_tile(IsDriveThroughStopTile(tile), tile);
				SetRoadType(tile, rtt, rt);
				SetRoadOwner(tile, rtt, company);
				/* Road added to a tram stop makes it a bus bay, whose tapers lie on the roads beside it. */
				MarkLayByNeighboursDirty(tile);
				HalfPieceNeighboursChanged(tile);
				NotifyRoadLayoutChanged(true);
				break;
			}

			default:
				MakeRoadNormal(tile, pieces, (rtt == RoadTramType::Road) ? rt : INVALID_ROADTYPE, (rtt == RoadTramType::Tram) ? rt : INVALID_ROADTYPE, town_id, company, company);
				if (execute && RoadLayoutChangeNotificationEnabled(true)) NotifyRoadLayoutChangedIfTileNonLeaf(tile, rtt, pieces);
				break;
		}

		if (rtt == RoadTramType::Road && IsNormalRoadTile(tile)) {
			existing.Set(pieces);
			SetDisallowedRoadDirections(tile, IsStraightRoad(existing) ?
					GetDisallowedRoadDirections(tile).Flip(toggle_drd) : DisallowedRoadDirections{});
		}
		if (!execute) return cost;

		/* Update company infrastructure count. */
		if (IsTileType(tile, TileType::TunnelBridge)) num_pieces *= TUNNELBRIDGE_TRACKBIT_FACTOR;
		UpdateCompanyRoadInfrastructure(rt, GetRoadOwner(tile, rtt), num_pieces);

		if (rtt == RoadTramType::Road) {
			UpdateRoadCachedOneWayStatesAroundTile(tile);
		}
		/* After the one-way bits, which a slip's peel reads. */
		if (IsTileType(tile, TileType::Road) || IsTileType(tile, TileType::TunnelBridge)) HalfPieceNeighboursChanged(tile);

		MarkTileDirtyByTile(tile);
		MarkMotorwayPeelsDirty(tile);
	}
	return cost;
}

/**
 * Checks whether a road or tram connection can be found when building a new road or tram.
 * @param tile Tile at which the road being built will end.
 * @param rt Roadtype of the road being built.
 * @param dir Direction that the road is following.
 * @return True if the next tile at dir direction is suitable for being connected directly by a second roadbit at the end of the road being built.
 */
static bool CanConnectToRoad(TileIndex tile, RoadType rt, DiagDirection dir)
{
	tile += TileOffsByDiagDir(dir);
	if (!IsValidTile(tile) || !MayHaveRoad(tile)) return false;

	RoadTramType rtt = GetRoadTramType(rt);
	RoadType existing = GetRoadType(tile, rtt);
	if (existing == INVALID_ROADTYPE) return false;
	if (!HasPowerOnRoad(existing, rt) && !HasPowerOnRoad(rt, existing)) return false;

	RoadBits bits = GetAnyRoadBits(tile, rtt, false);
	return bits.Any(DiagDirToRoadBits(ReverseDiagDir(dir)));
}

/** A road bridge a road drag builds over the motorway it crosses (DESIGN.md Highways: interchanges). */
struct DragBridge {
	TileIndex near_head; ///< The head the drag reaches first.
	TileIndex far_head;  ///< The head the drag goes on from.

	bool Covers(TileIndex tile) const
	{
		return DistanceManhattan(this->near_head, tile) + DistanceManhattan(tile, this->far_head) == DistanceManhattan(this->near_head, this->far_head);
	}

	bool Standing() const
	{
		if (!IsBridgeTile(this->near_head) || GetTunnelBridgeTransportType(this->near_head) != TransportType::Road) return false;
		if (GetOtherBridgeEnd(this->near_head) != this->far_head) return false;
		return HasTileRoadType(this->near_head, RoadTramType::Road) && HasTileRoadType(this->far_head, RoadTramType::Road);
	}
};

/**
 * The bridges an ordinary road drag builds where it crosses motorway: one over each run of motorway tiles lying across
 * the drag, with its heads on the tiles either side. One tile between two runs goes under the same bridge, since a head
 * there would need to be both bridges' head. A run at either end of the drag, or one with motorway along the drag, is
 * no crossing and is left to the motorway checks.
 * @param start_tile The drag's first tile.
 * @param end_tile The drag's last tile.
 * @param dir The way from the first tile to the last.
 * @return The bridges in drag order.
 */
static std::vector<DragBridge> PlanDragBridges(TileIndex start_tile, TileIndex end_tile, DiagDirection dir)
{
	std::vector<DragBridge> bridges;
	const int length = DistanceManhattan(start_tile, end_tile);
	const TileIndexDiff step = TileOffsByDiagDir(dir);
	auto at = [&](int pos) { return TileIndex(start_tile + step * pos); };
	auto motorway_at = [&](int pos) { return pos <= length && IsMotorwayRoadTile(at(pos)); };
	auto run_end = [&](int pos) {
		while (motorway_at(pos + 1) || motorway_at(pos + 2)) pos += motorway_at(pos + 1) ? 1 : 2;
		return pos;
	};
	const RoadBits along = AxisToRoadBits(DiagDirToAxis(dir));
	for (int pos = motorway_at(0) ? run_end(0) + 1 : 1; pos < length; pos++) {
		if (!motorway_at(pos)) continue;
		const int last = run_end(pos);
		if (last == length) break;
		bool across = true;
		for (int k = pos; k <= last; k++) {
			if (IsMotorwayRoadTile(at(k)) && GetAnyRoadBits(at(k), RoadTramType::Road).All(along)) across = false;
		}
		if (across) bridges.push_back({at(pos - 1), at(last + 1)});
		pos = last + 1;
	}
	return bridges;
}

/** The bridge type a road drag builds over motorway. It is the player's last road bridge pick if it spans the length, else the plain one. */
static BridgeType DragBridgeType(BridgeType wanted, uint length)
{
	return CheckBridgeAvailability(wanted, length).Succeeded() ? wanted : GetPlainBridgeType(length);
}

/**
 * Sets a slip's straights one-way, all or none: a vehicle on one straight refuses it there, and a half one-way slip
 * neither peels nor reads as two-way.
 * @param ways The straights in order from the ramp, with the one-way each takes.
 * @param flags Operation to perform.
 * @return Why none was set, with its tile, or success.
 */
CommandCost SetPeelOneWays(const std::vector<PeelOneWay> &ways, DoCommandFlags flags)
{
	std::vector<PeelOneWay> ways_to_set;
	for (const PeelOneWay &way : ways) {
		const DisallowedRoadDirections drd_existing = GetDisallowedRoadDirections(way.tile);
		if (drd_existing == way.drd) continue;
		/* A slip set one-way the other way by hand keeps it, and so does the rest of its run. */
		if (drd_existing.Any()) break;
		ways_to_set.push_back(way);
	}
	const auto set_way = [&](const PeelOneWay &way, DoCommandFlags way_flags) {
		const RoadBits way_bits = GetRoadBits(way.tile, RoadTramType::Road);
		return Command<Commands::BuildRoad>::Do(way_flags, way.tile, way_bits, GetRoadTypeRoad(way.tile), way.drd, TownID::Invalid(), BuildRoadFlags::None);
	};
	{
		/* This pass only asks, and a trial's test runs write. */
		const RoadBuildTrial::Pause pause;
		const DoCommandFlags flags_test = DoCommandFlags{flags}.Reset(DoCommandFlag::Execute);
		for (const PeelOneWay &way : ways_to_set) {
			CommandCost ret = set_way(way, flags_test);
			if (ret.Succeeded()) continue;
			ret.SetTile(way.tile);
			return ret;
		}
	}
	for (const PeelOneWay &way : ways_to_set) set_way(way, flags);
	return CommandCost();
}

/**
 * Build a long piece of road.
 * @param flags operation to perform
 * @param end_tile end tile of drag
 * @param start_tile start tile of drag
 * @param rt road type
 * @param axis direction
 * @param drd set road direction
 * @param start_half start tile starts in the 2nd half of tile. Only used if \c is_ai is set or if we are building a single tile
 * @param end_half end tile starts in the 2nd half of tile. Only used if \c is_ai is set or if we are building a single tile
 * @param is_ai defines two different behaviors for this command:
 *      - false = Build up to an obstacle. Do not build the first and last roadbits unless they can be connected to something, or if we are building a single tile
 *      - true = Fail if an obstacle is found. Always take into account start_half and end_half. This behavior is used for scripts
 * @param bridge_type The road bridge type the player last picked, for bridges over motorway. Scripts' drags build none.
 * @return the cost of this operation or an error
 */
CommandCost CmdBuildLongRoad(DoCommandFlags flags, TileIndex end_tile, TileIndex start_tile, RoadType rt, Axis axis, DisallowedRoadDirections drd, bool start_half, bool end_half, bool is_ai, BridgeType bridge_type)
{
	if (start_tile >= Map::Size()) return CMD_ERROR;

	if (!ValParamRoadType(rt) || !IsValidAxis(axis) || !IsValidDisallowedRoadDirections(drd)) return CMD_ERROR;

	/* Only drag in X or Y direction dictated by the direction variable */
	if (axis == Axis::X && TileY(start_tile) != TileY(end_tile)) return CMD_ERROR; // x-axis
	if (axis == Axis::Y && TileX(start_tile) != TileX(end_tile)) return CMD_ERROR; // y-axis

	DiagDirection dir = AxisToDiagDir(axis);

	/* Swap direction, also the half-tile drag vars. */
	if (start_tile > end_tile || (start_tile == end_tile && start_half)) {
		dir = ReverseDiagDir(dir);
		start_half = !start_half;
		end_half = !end_half;
		if (drd == DisallowedRoadDirection::Northbound || drd == DisallowedRoadDirection::Southbound) drd.Flip({DisallowedRoadDirection::Northbound, DisallowedRoadDirection::Southbound});
	}

	/* On the X-axis, we have to swap the initial bits, so they
	 * will be interpreted correctly in the GTTS. Furthermore
	 * when you just 'click' on one tile to build them. */
	if ((drd == DisallowedRoadDirection::Northbound || drd == DisallowedRoadDirection::Southbound) && (axis == Axis::Y) == (start_tile == end_tile && start_half == end_half)) drd.Flip({DisallowedRoadDirection::Northbound, DisallowedRoadDirection::Southbound});

	/* Determine which road parts should be built. */
	auto drag_bits = [&](TileIndex tile) -> RoadBits {
		RoadBits bits = AxisToRoadBits(axis);
		if (!is_ai && start_tile != end_tile) {
			/* Only build the first and last roadbit if they can connect to something. */
			if (tile == end_tile && !CanConnectToRoad(tile, rt, dir)) {
				bits = DiagDirToRoadBits(ReverseDiagDir(dir));
			} else if (tile == start_tile && !CanConnectToRoad(tile, rt, ReverseDiagDir(dir))) {
				bits = DiagDirToRoadBits(dir);
			}
		} else {
			/* Road parts only have to be built at the start tile or at the end tile. */
			if (tile == end_tile && !end_half) bits &= DiagDirToRoadBits(ReverseDiagDir(dir));
			if (tile == start_tile && start_half) bits &= DiagDirToRoadBits(dir);
		}
		return bits;
	};

	/* A player's road drag bridges the motorway it crosses, and scripts' drags keep the refusal below. */
	std::vector<DragBridge> bridges;
	if (!_motorway_command && !is_ai && GetRoadTramType(rt) == RoadTramType::Road && !IsMotorwayRoadType(rt)) bridges = PlanDragBridges(start_tile, end_tile, dir);
	auto bridged = [&](TileIndex tile) {
		return std::ranges::any_of(bridges, [&](const DragBridge &bridge) { return bridge.Covers(tile); });
	};

	/* A drag that would meet a motorway anywhere but at a ramp or a fitting road end is refused whole. A one-way drag
	 * leaves motorway tiles their own one-way, so it is refused only when every tile is motorway. */
	if (!_motorway_command) {
		bool all_motorway = true;
		for (TileIndex tile = start_tile;; tile += TileOffsByDiagDir(dir)) {
			StringID error = INVALID_STRING_ID;
			if (bridged(tile)) {
				all_motorway = false;
			} else if (IsMotorwayRoadTile(tile)) {
				error = MotorwayJoinError(tile, drag_bits(tile), GetRoadTramType(rt), DRD_NONE);
			} else {
				all_motorway = false;
				error = DiagonalMotorwayAddError(tile, GetRoadTramType(rt), drag_bits(tile));
				if (error == INVALID_STRING_ID && GetRoadTramType(rt) == RoadTramType::Road) error = MotorwayRoadMeetError(tile, drag_bits(tile) & ~GetAnyRoadBits(tile, RoadTramType::Road));
			}
			if (error != INVALID_STRING_ID) return CommandCost(error);
			if (tile == end_tile) break;
		}
		if (all_motorway && drd.Any()) return CommandCost(STR_ERROR_MOTORWAY_ONE_WAY_FIXED);
	}
	/* A drag that would lead into a yard's head is refused whole, as one meeting a motorway is. */
	for (TileIndex tile = start_tile;; tile += TileOffsByDiagDir(dir)) {
		if (!IsRoadYardTile(tile) && !bridged(tile)) {
			const StringID error = YardHeadMeetError(tile, drag_bits(tile) & ~GetAnyRoadBits(tile, GetRoadTramType(rt)));
			if (error != INVALID_STRING_ID) return CommandCost(error);
		}
		if (tile == end_tile) break;
	}

	CommandCost cost(ExpensesType::Construction);
	CommandCost last_error = CMD_ERROR;
	TileIndex tile = start_tile;
	bool had_success = false;

	_defer_update_road_cache_one_way_state = true;
	auto guard = scope_guard([]() {
		FlushDeferredUpdateRoadCachedOneWayStates();
	});

	/* Each bridge is refused before any road is built, since a drag that cannot bridge is refused whole. */
	auto build_bridge = [&](const DragBridge &bridge, DoCommandFlags bridge_flags) {
		const BridgeType type = DragBridgeType(bridge_type, GetTunnelBridgeLength(bridge.near_head, bridge.far_head));
		return Command<Commands::BuildBridge>::Do(bridge_flags, bridge.far_head, bridge.near_head, TransportType::Road, type, rt, BuildBridgeFlags::None);
	};
	for (const DragBridge &bridge : bridges) {
		if (bridge.Standing()) continue;
		const RoadBuildTrial::Pause pause;
		CommandCost ret = build_bridge(bridge, DoCommandFlags{flags}.Reset(DoCommandFlag::Execute));
		if (ret.Failed()) return ret;
	}
	auto next_bridge = bridges.begin();

	/* Start tile is the first tile clicked by the user. */
	for (;;) {
		const bool at_bridge = next_bridge != bridges.end() && tile == next_bridge->near_head;
		if (at_bridge && !next_bridge->Standing()) {
			CommandCost ret = build_bridge(*next_bridge, flags);
			if (ret.Failed()) return ret;
			had_success = true;
			cost.AddCost(ret.GetCost());
		}

		/* Each head takes its outward piece, the only one an ordinary head accepts. A bridge built in a test run with
		 * no trial open does not stand yet, so its heads wait for the executed run. Adding a head piece clears the bridge's one-way, so the near
		 * head, which sets it on both, goes last. */
		auto stops_drag = [&](CommandCost road) {
			if (road.Succeeded()) {
				had_success = true;
				cost.AddCost(road.GetCost());
				return false;
			}
			last_error = std::move(road);
			/* Keep going if no road is built yet, skipping the start of the drag */
			const bool stops = last_error.GetErrorMessage() != STR_ERROR_ALREADY_BUILT && (is_ai || had_success);
			if (stops) RoadBuildTrial::Refuse(tile, last_error);
			return stops;
		};
		bool stop = false;
		if (!at_bridge) {
			const DisallowedRoadDirections tile_drd = IsMotorwayRoadTile(tile) ? DRD_NONE : drd;
			stop = stops_drag(Command<Commands::BuildRoad>::Do(flags, tile, drag_bits(tile), rt, tile_drd, TownID::Invalid(), is_ai ? BuildRoadFlags::NoCustomBridgeHeads : BuildRoadFlags::None));
		} else if (next_bridge->Standing()) {
			const RoadBits far_outward = DiagDirToRoadBits(dir);
			const RoadBits near_outward = DiagDirToRoadBits(ReverseDiagDir(dir));
			stop = stops_drag(Command<Commands::BuildRoad>::Do(flags, next_bridge->far_head, far_outward, rt, DRD_NONE, TownID::Invalid(), BuildRoadFlags::None));
			if (!stop) stop = stops_drag(Command<Commands::BuildRoad>::Do(flags, tile, near_outward, rt, drd, TownID::Invalid(), BuildRoadFlags::None));
		}
		if (stop) {
			if (is_ai) return last_error;
			break;
		}
		if (at_bridge) {
			tile = next_bridge->far_head;
			++next_bridge;
		} else if (IsTileType(tile, TileType::TunnelBridge)) {
			/* Do not run into or across bridges/tunnels */
			if (GetTunnelBridgeDirection(tile) == dir) break;
		}

		if (tile == end_tile) break;

		tile += TileOffsByDiagDir(dir);

		/* Do not run onto a bridge/tunnel tile from below/above */
		if (IsTileType(tile, TileType::TunnelBridge)) {
			if (GetTunnelBridgeDirection(tile) == ReverseDiagDir(dir)) break;
		}
	}

	/* A player's road drag that leaves a road slip peeling off a ramp sets its straights one-way the way the carriageway runs. */
	const bool peel_drag = !_motorway_command && !is_ai && drd.None() && GetRoadTramType(rt) == RoadTramType::Road && !IsMotorwayRoadType(rt);
	if (had_success && peel_drag && (flags.Test(DoCommandFlag::Execute) || RoadBuildTrial::IsOpen())) {
		for (const std::vector<PeelOneWay> &ways : PeelOneWaysAfterDrag(start_tile, end_tile)) SetPeelOneWays(ways, flags);
	}

	return had_success ? cost : last_error;
}

/**
 * Remove a long piece of road.
 * @param flags operation to perform
 * @param end_tile end tile of drag
 * @param start_tile start tile of drag
 * @param rt road type
 * @param axis direction
 * @param start_half start tile starts in the 2nd half of tile
 * @param end_half end tile starts in the 2nd half of tile
 * @return the cost of this operation or an error
 */
CommandCost CmdRemoveLongRoad(DoCommandFlags flags, TileIndex end_tile, TileIndex start_tile, RoadType rt, Axis axis, bool start_half, bool end_half)
{
	CommandCost cost(ExpensesType::Construction);

	if (start_tile >= Map::Size()) return CMD_ERROR;
	if (!ValParamRoadType(rt) || !IsValidAxis(axis)) return CMD_ERROR;

	/* Only drag in X or Y direction dictated by the direction variable */
	if (axis == Axis::X && TileY(start_tile) != TileY(end_tile)) return CMD_ERROR; // x-axis
	if (axis == Axis::Y && TileX(start_tile) != TileX(end_tile)) return CMD_ERROR; // y-axis

	/* Swap start and ending tile, also the half-tile drag vars. */
	if (start_tile > end_tile || (start_tile == end_tile && start_half)) {
		std::swap(start_tile, end_tile);
		std::swap(start_half, end_half);
	}

	_defer_update_road_cache_one_way_state = true;
	auto guard = scope_guard([]() {
		FlushDeferredUpdateRoadCachedOneWayStates();
	});

	Money money_available = GetAvailableMoneyForCommand();
	Money money_spent = 0;
	TileIndex tile = start_tile;
	CommandCost last_error = CMD_ERROR;
	bool had_success = false;
	/* Start tile is the small number. */
	for (;;) {
		RoadBits bits = AxisToRoadBits(axis);

		if (tile == end_tile && !end_half) bits &= RoadBits{RoadBit::NW, RoadBit::NE};
		if (tile == start_tile && start_half) bits &= RoadBits{RoadBit::SE, RoadBit::SW};

		/* Only a ramp's side road comes off a motorway with the ordinary tool. */
		if (bits.Any() && !_motorway_command && IsMotorwayRoadTile(tile) && GetRoadTramType(rt) == RoadTramType::Road &&
				(GetAnyRoadBits(tile, RoadTramType::Road) & bits).Any() && !IsMotorwayRampBit(tile, bits)) {
			last_error = CommandCost(STR_ERROR_MOTORWAY_REMOVE_TOOL);
			bits = ROAD_NONE;
		}

		/* try to remove the halves. */
		if (bits.Any()) {
			RoadTramType rtt = GetRoadTramType(rt);
			CommandCost ret = RemoveRoad(tile, DoCommandFlags{flags}.Reset(DoCommandFlag::Execute), bits, rtt, true);
			if (ret.Succeeded()) {
				if (flags.Test(DoCommandFlag::Execute)) {
					money_spent += ret.GetCost();
					if (money_spent > 0 && money_spent > money_available) {
						cost.SetAdditionalCashRequired(Command<Commands::RemoveRoadLong>::Do(DoCommandFlags{flags}.Reset(DoCommandFlag::Execute), end_tile, start_tile, rt, axis, start_half, end_half).GetCost());
						return cost;
					}
					RemoveRoad(tile, flags, bits, rtt, false);
				}
				cost.AddCost(ret.GetCost());
				had_success = true;
			} else {
				/* Some errors are more equal than others. */
				switch (last_error.GetErrorMessage().base()) {
					case STR_ERROR_OWNED_BY.base():
					case STR_ERROR_LOCAL_AUTHORITY_REFUSES_TO_ALLOW_THIS.base():
						break;
					default:
						last_error = std::move(ret);
				}
			}
		}

		if (tile == end_tile) break;

		tile += TileOffsByAxis(axis);
	}

	return had_success ? cost : last_error;
}

/**
 * Change the bits of a motorway tile in place: a drag's bend or merge or split, or a junction whose joining side goes.
 * @param tile A motorway tile on plain road.
 * @param flags Operation to perform.
 * @param bits The road bits it gets.
 * @param drd The one-way bits it gets.
 * @return The cost of this operation or an error.
 */
CommandCost ReshapeMotorwayTile(TileIndex tile, DoCommandFlags flags, RoadBits bits, DisallowedRoadDirections drd)
{
	assert_tile(IsNormalRoadTile(tile), tile);
	const RoadType rt = GetRoadTypeRoad(tile);
	const Owner owner = GetRoadOwner(tile, RoadTramType::Road);
	const RoadBits existing = GetRoadBits(tile, RoadTramType::Road);
	/* A straight laid over a diagonal side's last piece takes its place. Only the tile's owner can lay it, and it costs nothing. */
	const bool takes_piece = GetRoadHalfPieces(tile) != TRACK_BIT_NONE;
	if (owner != OWNER_NONE || takes_piece) {
		CommandCost ret = CheckOwnership(owner, tile);
		if (ret.Failed()) return ret;
	}
	if (HasRoadWorks(tile)) return CommandCost(STR_ERROR_ROAD_WORKS_IN_PROGRESS);
	CommandCost ret = EnsureNoVehicleOnGround(tile);
	if (ret.Failed()) return ret;
	const Slope tileh = GetTileSlope(tile);
	if (tileh != SLOPE_FLAT && (GetRoadFoundation(tileh, bits) != Foundation::Leveled || GetRoadFoundation(tileh, existing) != Foundation::Leveled)) {
		return CommandCost(STR_ERROR_MOTORWAY_BEND_FLAT);
	}

	const RoadBits added = bits & ~existing;
	const RoadBits removed = existing & ~bits;
	const bool execute = flags.Test(DoCommandFlag::Execute);
	if (execute || RoadBuildTrial::IsOpen()) {
		RoadBuildTrial::Keep(tile);
		SetRoadHalfPieces(tile, TRACK_BIT_NONE);
		SetRoadHalfPieceWay(tile, DRD_NONE);
		SetRoadBits(tile, bits, RoadTramType::Road);
		SetDisallowedRoadDirections(tile, drd);
	}
	if (execute) {
		UpdateCompanyRoadInfrastructure(rt, owner, static_cast<int>(added.Count()) - static_cast<int>(removed.Count()));
		NotifyRoadLayoutChanged();
		UpdateRoadCachedOneWayStatesAroundTile(tile);
		MarkTileDirtyByTile(tile);
		MarkMotorwayPeelsDirty(tile);
		HalfPieceNeighboursChanged(tile);
	}
	if (takes_piece) {
		const int bits_more = static_cast<int>(bits.Count()) - static_cast<int>(existing.Count());
		return CommandCost(ExpensesType::Construction, bits_more * RoadBuildCost(rt));
	}
	return CommandCost(ExpensesType::Construction, added.Count() * RoadBuildCost(rt) + removed.Count() * RoadClearCost(rt));
}

/**
 * Take road bits off a plain road tile, for a command that lays road over what is left. Unlike the other removals, a
 * test run in an open trial takes them off the map, so the steps after it see the road gone.
 * @param tile A normal road tile with no diagonal pieces.
 * @param flags Operation to perform.
 * @param bits The road bits to take.
 * @return The cost of this operation or an error.
 */
CommandCost CutRoad(TileIndex tile, DoCommandFlags flags, RoadBits bits)
{
	assert_tile(IsNormalRoadTile(tile) && !HasRoadHalfPieces(tile), tile);
	CommandCost cost = RemoveRoad(tile, flags, bits, RoadTramType::Road, true);
	if (cost.Failed() || flags.Test(DoCommandFlag::Execute) || !RoadBuildTrial::IsOpen()) return cost;
	RoadBuildTrial::Keep(tile);
	const RoadBits left = GetRoadBits(tile, RoadTramType::Road) & ~bits;
	if (left.None() && GetRoadTypeTram(tile) == INVALID_ROADTYPE) {
		MakeClear(tile, ClearGround::Grass, 0);
	} else {
		LeaveRoadBits(tile, RoadTramType::Road, left);
	}
	return cost;
}

/**
 * Take every motorway bit off a tile, or a motorway bridge or tunnel away, for the motorway drag's remove toggle.
 * @param tile A motorway tile on plain road, or a motorway bridge or tunnel head.
 * @param flags Operation to perform.
 * @return The cost of this operation or an error.
 */
CommandCost RemoveMotorwayTile(TileIndex tile, DoCommandFlags flags)
{
	/* The auto flag would refuse to clear a bridge or tunnel. */
	if (IsTileType(tile, TileType::TunnelBridge)) return Command<Commands::LandscapeClear>::Do(DoCommandFlags{flags}.Reset(DoCommandFlag::Auto), tile);
	return RemoveRoad(tile, flags, GetRoadBits(tile, RoadTramType::Road), RoadTramType::Road, true);
}

/**
 * Whether V tile @p t is half of two diagonals crossing, so the tile across its joint is a V tile whose joint faces back,
 * as MakeRoadHalfPieceV sorts it. Its one way field cannot hold both runs' ways, so it holds none, as a stock crossroads
 * holds none. Each run stays one-way through the tiles on either side.
 */
static bool IsRoadHalfPieceCrossingTile(TileIndex t)
{
	if (!IsRoadHalfPieceVTile(t)) return false;
	const DiagDirection joint = GetRoadHalfPieceJoint(t);
	const TileIndex beyond = TileAddByDiagDir(t, joint);
	return IsValidTile(beyond) && IsRoadHalfPieceVTile(beyond) && GetRoadHalfPieceJoint(beyond) == ReverseDiagDir(joint);
}

/* Indexed by diagonal track from TRACK_UPPER. A piece's partner carriageway lies on its own tile when that is a pair
 * tile, else on the facing diagonal neighbour, and takes the partner track. */
static constexpr std::array<std::pair<int, int>, 4> MOTORWAY_FACING = {{{-1, -1}, {1, 1}, {1, -1}, {-1, 1}}};
static constexpr std::array<Track, 4> MOTORWAY_PARTNER = {TRACK_LOWER, TRACK_UPPER, TRACK_RIGHT, TRACK_LEFT};
/* Indexed by diagonal track from TRACK_UPPER, then side: the straight neighbours whose piece on the same track lies on
 * the line beside the piece, side 0 the line through the pair tile's other track, side 1 through the facing neighbour. */
static constexpr std::array<std::array<std::array<std::pair<int, int>, 2>, 2>, 4> MOTORWAY_BESIDE_STEPS = {{
	{{{{{1, 0}, {0, 1}}}, {{{-1, 0}, {0, -1}}}}},
	{{{{{-1, 0}, {0, -1}}}, {{{1, 0}, {0, 1}}}}},
	{{{{{0, 1}, {-1, 0}}}, {{{1, 0}, {0, -1}}}}},
	{{{{{1, 0}, {0, -1}}}, {{{-1, 0}, {0, 1}}}}},
}};

/** A diagonal motorway piece's place: its tile and half-tile track. */
struct MotorwayPiecePlace {
	TileIndex tile;
	Track track;
};

/** The three places on side @p side of piece @p track of @p t whose pieces run beside it, INVALID_TILE off the map. */
static std::array<MotorwayPiecePlace, 3> MotorwayPlacesBeside(TileIndex t, Track track, uint side)
{
	const uint index = track - TRACK_UPPER;
	const auto [fx, fy] = MOTORWAY_FACING[index];
	const TileIndex across = side == 0 ? t : TileAddWrap(t, fx, fy);
	const auto &steps = MOTORWAY_BESIDE_STEPS[index][side];
	return {{
		{across, MOTORWAY_PARTNER[index]},
		{TileAddWrap(t, steps[0].first, steps[0].second), track},
		{TileAddWrap(t, steps[1].first, steps[1].second), track},
	}};
}

/**
 * Whether the partner carriageway of piece @p track of @p t, on its pair tile or the facing neighbour, bends out of a
 * straight across the edge opposite @p edge: with a straight across @p edge too, the sides touch on that tile or corner
 * and part both ways (docs/roads-diagonal-motorway.md Refusals).
 */
bool PartsMotorwaySides(TileIndex t, Track track, DiagDirection edge)
{
	const uint index = track - TRACK_UPPER;
	const Track partner = MOTORWAY_PARTNER[index];
	const auto [fx, fy] = MOTORWAY_FACING[index];
	for (const TileIndex across : {t, TileAddWrap(t, fx, fy)}) {
		if (!IsDiagonalMotorwayTile(across) || !HasTrack(GetRoadHalfPieces(across), partner)) continue;
		if (MeetsStraightMotorway(across, ReverseDiagDir(edge))) return true;
	}
	return false;
}

/** Whether a diagonal motorway piece lies at @p place, or would once piece @p added is laid. */
static bool HasMotorwayPieceAt(const MotorwayPiecePlace &place, const MotorwayPiecePlace &added)
{
	if (place.tile == added.tile && place.track == added.track) return true;
	return IsDiagonalMotorwayTile(place.tile) && HasTrack(GetRoadHalfPieces(place.tile), place.track);
}

/** Whether piece @p track of @p t has a carriageway beside it on both sides once piece @p added is laid. */
static bool HasMotorwayPiecesBothSides(TileIndex t, Track track, const MotorwayPiecePlace &added)
{
	for (uint side = 0; side < 2; side++) {
		const std::array<MotorwayPiecePlace, 3> places = MotorwayPlacesBeside(t, track, side);
		const bool any = std::ranges::any_of(places, [&](const MotorwayPiecePlace &place) { return HasMotorwayPieceAt(place, added); });
		if (!any) return false;
	}
	return true;
}

/**
 * Whether laying piece @p track on @p tile puts a third carriageway beside a pair: a piece with a carriageway on both
 * sides draws one of them over its asphalt (docs/roads-diagonal-motorway.md One pairing decision).
 */
static bool AddsThirdMotorwaySide(TileIndex tile, Track track)
{
	const MotorwayPiecePlace added{tile, track};
	if (HasMotorwayPiecesBothSides(tile, track, added)) return true;
	for (uint side = 0; side < 2; side++) {
		for (const MotorwayPiecePlace &place : MotorwayPlacesBeside(tile, track, side)) {
			if (!IsDiagonalMotorwayTile(place.tile) || !HasTrack(GetRoadHalfPieces(place.tile), place.track)) continue;
			if (HasMotorwayPiecesBothSides(place.tile, place.track, added)) return true;
		}
	}
	return false;
}

/**
 * Why a diagonal motorway side cannot lay piece @p track on @p tile running along @p along (DESIGN.md Diagonal roads,
 * step 7). A side is a one-way run of lone pieces or one carriageway of a pair, and meets only its own run, the other
 * side as a pair, or a straight motorway's end it flows on from. Everything else stays on the straights.
 * @param tile The tile.
 * @param track The piece's half-tile track.
 * @param along The way the side runs on the piece.
 * @param takes_straight Whether the piece takes the place of a straight side's last tile (DiagonalMotorwayDragEnd).
 * @return The error, or INVALID_STRING_ID.
 */
static StringID DiagonalMotorwayPieceError(TileIndex tile, Track track, Trackdir along, bool takes_straight)
{
	const TrackBits piece = TrackToTrackBits(track);
	/* A straight the piece takes the place of goes, so only what meets the piece's edges counts there. */
	if (IsTileType(tile, TileType::Road) && !takes_straight) {
		if (IsLevelCrossing(tile)) return STR_ERROR_MOTORWAY_DIAGONAL_LEVEL_CROSSING;
		if (IsRoadDepot(tile)) return STR_ERROR_MOTORWAY_DIAGONAL_DEPOT;
		if (HasTileRoadType(tile, RoadTramType::Tram)) return STR_ERROR_MOTORWAY_DIAGONAL_TRAM;
		if (!HasRoadHalfPieces(tile)) return STR_ERROR_MOTORWAY_DIAGONAL_JUNCTION;
		if (!IsMotorwayRoadType(GetRoadTypeRoad(tile))) return STR_ERROR_MOTORWAY_DIAGONAL_MIXED;
		const TrackBits existing = GetRoadHalfPieces(tile);
		if ((existing & piece) != TRACK_BIT_NONE) return INVALID_STRING_ID;
		if (TracksOverlap(existing | piece)) return STR_ERROR_MOTORWAY_DIAGONAL_TURN;
		/* A pair forms only where both sides run the driver's side, which it stores for its carriageways. */
		const TrackdirBits driver_side = RoadHalfPiecePairDriverSide();
		if (!HasTrackdir(driver_side, along)) return STR_ERROR_MOTORWAY_DIAGONAL_FLOW;
		const Track existing_track = FindFirstTrack(existing);
		const Trackdir existing_way = FindFirstTrackdir(TrackToTrackdirBits(existing_track) & driver_side);
		if (GetRoadHalfPieceWay(tile) != RoadHalfPieceWayAlong(existing_way)) return STR_ERROR_MOTORWAY_DIAGONAL_FLOW;
	} else if (IsTileType(tile, TileType::Station) && IsAnyRoadStop(tile)) {
		return IsRoadWaypoint(tile) ? STR_ERROR_MOTORWAY_DIAGONAL_GANTRY : STR_ERROR_MOTORWAY_DIAGONAL_STOP;
	} else if (MayHaveRoad(tile) && GetRoadTypeTram(tile) != INVALID_ROADTYPE) {
		return STR_ERROR_MOTORWAY_DIAGONAL_TRAM;
	}

	if (AddsThirdMotorwaySide(tile, track)) return STR_ERROR_MOTORWAY_DIAGONAL_THIRD;
	for (DiagDirection edge : ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER]) {
		if (MeetsStraightMotorway(tile, edge) && PartsMotorwaySides(tile, track, edge)) return STR_ERROR_MOTORWAY_DIAGONAL_APART;
	}

	uint straights = 0;
	for (DiagDirection edge : ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER]) {
		const TileIndex beyond = TileAddByDiagDir(tile, edge);
		if (!IsValidTile(beyond)) continue;
		const DiagDirection back = ReverseDiagDir(edge);
		const RoadJunctionTileShape there = ReadRoadJunctionTileShape(beyond);
		if (!there.bits.Any(DiagDirToRoadBits(back)) && !there.tram_bits.Any(DiagDirToRoadBits(back))) continue;
		/* A ramp's side road is ordinary road, a merge or split's the other motorway. */
		const DiagDirection join_side = there.normal && there.pieces == TRACK_BIT_NONE ? MotorwayJoinSide(beyond) : DiagDirection::Invalid;
		if (join_side != DiagDirection::Invalid) return IsMotorwayRoadTile(TileAddByDiagDir(beyond, join_side)) ? STR_ERROR_MOTORWAY_DIAGONAL_MERGE : STR_ERROR_MOTORWAY_DIAGONAL_RAMP;
		const StringID meet_error = DiagonalMotorwayMeetError(there, back);
		if (meet_error != INVALID_STRING_ID) return meet_error;
		const bool out = TrackdirToExitdir(along) == edge;
		if (there.pieces != TRACK_BIT_NONE) {
			/* Only the run's own line goes on across the edge: a piece at a right angle would turn a corner. */
			const TrackBits across = there.pieces & RoadHalfPiecesMeeting(DiagDirToRoadBits(back));
			if ((across & RoadHalfPiecesOpposite(piece)) == TRACK_BIT_NONE || IsRoadHalfPieceJunctionTile(beyond)) return STR_ERROR_MOTORWAY_DIAGONAL_TURN;
			if (!DiagonalMotorwayRunsOn(beyond, back, out)) return STR_ERROR_MOTORWAY_DIAGONAL_FLOW;
			continue;
		}
		if (MotorwayFlow(beyond) != (out ? edge : back)) return STR_ERROR_MOTORWAY_DIAGONAL_FLOW;
		const StringID joint_error = MotorwayJointError(beyond, edge);
		if (joint_error != INVALID_STRING_ID) return joint_error;
		straights++;
	}
	/* A run of one piece from straight to straight has room for one joint only. */
	if (straights == 2) return STR_ERROR_MOTORWAY_DIAGONAL_SHORT;
	return INVALID_STRING_ID;
}

/** The open trial, or nullptr. */
static RoadBuildTrial *_road_build_trial = nullptr;
/** Whether a RoadBuildTrial::Pause holds the open trial's writes back. */
static bool _road_build_trial_paused = false;

/** Forgets the objects noted as cleared after the first @p count. They still stand, so the build must not take their tiles as free. */
static void ForgetClearedObjects(size_t count)
{
	if (_cleared_object_areas.size() > count) _cleared_object_areas.erase(_cleared_object_areas.begin() + count, _cleared_object_areas.end());
}

RoadBuildTrial::RoadBuildTrial(Vehicles vehicles) : outer(_road_build_trial), vehicles(vehicles), outer_paused(_road_build_trial_paused), objects_cleared(_cleared_object_areas.size()), walk_marking(_walk_zone_marking)
{
	if (this->outer != nullptr && this->outer->vehicles == Vehicles::Ignore) this->vehicles = Vehicles::Ignore;
	_road_build_trial_paused = false;
	/* Every write is put back, so no walk zone is due a mark. */
	_walk_zone_marking = false;
	_road_build_trial = this;
}

RoadBuildTrial::~RoadBuildTrial()
{
	if (this->outer != nullptr && this->outer->refused_tile == INVALID_TILE) {
		this->outer->refused_tile = this->refused_tile;
		this->outer->refused_reason = this->refused_reason;
	}
	/* A paused trial only asks, so nothing laid inside it stays. */
	if (this->keep_for_outer && this->outer != nullptr && !this->outer_paused) {
		this->outer->TakeOver(*this);
	} else {
		for (const SavedTile &saved : this->saved) {
			_m[saved.tile] = saved.m;
			_me[saved.tile] = saved.me;
		}
		ForgetClearedObjects(this->objects_cleared);
	}
	_walk_zone_marking = this->walk_marking;
	_road_build_trial_paused = this->outer_paused;
	_road_build_trial = this->outer;
}

/** Puts the tiles @p inner wrote on this trial's list, with what they held before either wrote them. */
void RoadBuildTrial::TakeOver(const RoadBuildTrial &inner)
{
	for (const SavedTile &saved : inner.saved) {
		if (!this->kept.insert(saved.tile).second) continue;
		this->saved.push_back(saved);
		this->tiles.push_back(saved.tile);
	}
}

bool RoadBuildTrial::IsOpen()
{
	return _road_build_trial != nullptr && !_road_build_trial_paused;
}

bool RoadBuildTrial::IgnoresVehicles()
{
	return _road_build_trial != nullptr && _road_build_trial->vehicles == Vehicles::Ignore;
}

bool RoadBuildTrial::Laid(TileIndex tile, Track track)
{
	if (_road_build_trial == nullptr) return false;
	for (const SavedTile &saved : _road_build_trial->saved) {
		if (saved.tile == tile) return !HasTrack(saved.pieces, track);
	}
	return false;
}

RoadBuildTrial::Pause::Pause() : was_paused(_road_build_trial_paused), objects_cleared(_cleared_object_areas.size())
{
	_road_build_trial_paused = true;
}

RoadBuildTrial::Pause::~Pause()
{
	_road_build_trial_paused = this->was_paused;
	ForgetClearedObjects(this->objects_cleared);
}

void RoadBuildTrial::Refuse(TileIndex tile, CommandCost &refusal)
{
	if (!RoadBuildTrial::IsOpen() || _road_build_trial->refused_tile != INVALID_TILE) return;
	_road_build_trial->refused_tile = tile;
	_road_build_trial->refused_reason = DescribeRefusal(refusal);
}

void RoadBuildTrial::TakeUpDeadPieces()
{
	std::vector<TileIndex> checks;
	for (TileIndex tile : this->tiles) AddDeadRoadHalfPieceChecks(checks, tile);
	/* A piece taken up can leave the next one dead, as in the game's own pass. */
	while (!checks.empty()) {
		std::vector<TileIndex> changed;
		for (TileIndex t : checks) {
			const TrackBits dead = RoadHalfPiecesToTakeUp(t);
			if (dead != TRACK_BIT_NONE && TakeUpRoadHalfPiecesInTrial(t, dead)) AddDeadRoadHalfPieceChecks(changed, t);
		}
		checks = std::move(changed);
	}
}

void RoadBuildTrial::Keep(TileIndex tile)
{
	if (!RoadBuildTrial::IsOpen()) return;
	if (!_road_build_trial->kept.insert(tile).second) return;
	const TrackBits pieces = IsNormalRoadTile(tile) ? GetRoadHalfPieces(tile) : TRACK_BIT_NONE;
	_road_build_trial->saved.push_back({tile, _m[tile], _me[tile], pieces});
	_road_build_trial->tiles.push_back(tile);
}

/** How the road on @p tile lets traffic cross its @p edge: 1 only out, -1 only in, 0 both ways or not at all. */
static int RoadFlowAcrossEdge(TileIndex tile, DiagDirection edge)
{
	const TrackdirBits ways = GetTileTrackStatus(tile, TransportType::Road, to_underlying(RoadTramType::Road)).trackdirs;
	bool out = false;
	bool in = false;
	for (Trackdir way : SetTrackdirBitIterator(ways)) {
		if (TrackdirToExitdir(way) == edge) out = true;
		if (TrackdirToExitdir(ReverseTrackdir(way)) == edge) in = true;
	}
	if (out == in) return 0;
	return out ? 1 : -1;
}

/** The way piece @p track stores to drive as the straight of @p tile does, whose place it takes. */
static DisallowedRoadDirections TakenStraightWay(TileIndex tile, Track track)
{
	const DisallowedRoadDirections way = GetDisallowedRoadDirections(tile);
	if (way == DRD_NONE || way == DRD_BOTH) return way;
	const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER];
	const bool first_on_axis = AxisToRoadBits(DiagDirToAxis(edges[0])).Any(GetRoadBits(tile, RoadTramType::Road));
	const DiagDirection joined = first_on_axis ? edges[0] : edges[1];
	const int flow = RoadFlowAcrossEdge(tile, joined);
	if (flow == 0) return DRD_NONE;
	const Trackdir first = TrackToTrackdir(track);
	const Trackdir out = TrackdirToExitdir(first) == joined ? first : ReverseTrackdir(first);
	return RoadHalfPieceWayAlong(flow > 0 ? out : ReverseTrackdir(out));
}

/**
 * Lay one half-tile road piece on a bare tile or beside the parallel piece on a road tile (DESIGN.md Diagonal roads).
 * @param flags Operation to perform.
 * @param tile The tile.
 * @param track The piece's half-tile track.
 * @param rt The road type for a new tile. A tile with a piece keeps its own.
 * @param along The piece's trackdir toward the drag's end, the way a motorway piece stores and is checked by.
 * @param takes_straight Whether the piece takes the place of the straight on the tile, a drag's end (DiagonalDragEnd).
 * @return The cost of this operation or an error.
 */
static CommandCost BuildRoadHalfPiece(DoCommandFlags flags, TileIndex tile, Track track, RoadType rt, Trackdir along, bool takes_straight = false)
{
	const TrackBits piece = TrackToTrackBits(track);
	const RoadBits piece_bits = RoadHalfPiecesToRoadBits(piece);
	CommandCost cost(ExpensesType::Construction);

	const bool motorway = IsMotorwayRoadType(rt);
	if (motorway) {
		const StringID error = DiagonalMotorwayPieceError(tile, track, along, takes_straight);
		if (error != INVALID_STRING_ID) return CommandCost(error);
	} else {
		if (IsDiagonalMotorwayTile(tile)) return CommandCost(STR_ERROR_MOTORWAY_DIAGONAL_RAMP);
		const StringID motorway_error = MotorwayRoadMeetError(tile, piece_bits);
		if (motorway_error != INVALID_STRING_ID) return CommandCost(motorway_error);
	}
	const StringID yard_error = YardHeadMeetError(tile, piece_bits);
	if (yard_error != INVALID_STRING_ID) return CommandCost(yard_error);

	TrackBits existing = TRACK_BIT_NONE;
	RoadBits straight = ROAD_NONE;
	if (IsTileType(tile, TileType::Road)) {
		if (!IsNormalRoad(tile)) return CommandCost(STR_ERROR_ROAD_DIAGONAL_ROAD_IN_THE_WAY);
		existing = GetRoadHalfPieces(tile);
		if ((existing & piece) != TRACK_BIT_NONE) return CommandCost(STR_ERROR_ALREADY_BUILT);
		const RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
		/* A piece joins a plain straight or a piece at a right angle as a junction (DESIGN.md Diagonal roads, Junctions).
		 * The half bit a drag leaves on its end tile stands for the whole straight, as a half bit onto a piece does. */
		const RoadBits whole = ROAD_X.All(bits) ? ROAD_X : (ROAD_Y.All(bits) ? ROAD_Y : ROAD_NONE);
		const bool onto_straight = existing == TRACK_BIT_NONE && bits.Any() && whole != ROAD_NONE;
		const bool onto_piece = HasExactlyOneBit(existing) && !IsRoadHalfPieceMixedTile(tile) && TracksOverlap(existing | piece);
		if (takes_straight) {
			/* Anyone bends the end of a town's road or one nobody owns, as anyone adds road bits to it. */
			const Owner owner = GetRoadOwner(tile, RoadTramType::Road);
			if (motorway || (owner != OWNER_NONE && owner != OWNER_TOWN)) {
				CommandCost ret = CheckOwnership(owner, tile);
				if (ret.Failed()) return ret;
			}
			if (HasRoadWorks(tile)) return CommandCost(STR_ERROR_ROAD_WORKS_IN_PROGRESS);
		} else if (onto_straight || onto_piece) {
			const bool corner = onto_piece && MakeRoadHalfPieceV(tile, existing, piece).kind == RoadHalfPieceVKind::Corner;
			CommandCost ret = RoadHalfPieceJunctionError(tile, corner);
			if (ret.Failed()) return ret;
			if (onto_straight) {
				straight = whole;
				/* A stub promoted to the whole straight reaches an edge the stub did not. */
				const RoadBits widened = whole & ~bits;
				const StringID widened_motorway_error = MotorwayRoadMeetError(tile, widened);
				if (widened_motorway_error != INVALID_STRING_ID) return CommandCost(widened_motorway_error);
				const StringID widened_yard_error = YardHeadMeetError(tile, widened);
				if (widened_yard_error != INVALID_STRING_ID) return CommandCost(widened_yard_error);
			}
		} else {
			if (existing == TRACK_BIT_NONE || IsRoadHalfPieceJunctionTile(tile)) return CommandCost(STR_ERROR_ROAD_DIAGONAL_ROAD_IN_THE_WAY);
			if (TracksOverlap(existing | piece)) return CommandCost(STR_ERROR_ROAD_DIAGONAL_CROSSING);
			/* A pair beside a junction would feed it a one-way piece, as a junction beside a pair is refused. */
			for (DiagDirection edge : EnumRange(DiagDirection::End)) {
				const TileIndex beyond = TileAddByDiagDir(tile, edge);
				if (IsValidTile(beyond) && IsRoadHalfPieceJunctionTile(beyond)) return CommandCost(STR_ERROR_ROAD_DIAGONAL_CROSSING);
			}
			if (!motorway && RoadHalfPiecePairMeetsOneWay(tile, existing | piece)) return CommandCost(STR_ERROR_ROAD_DIAGONAL_PAIR_ONE_WAY);
			/* Anyone adds to a town's road, as stock road bits. */
			const Owner owner = GetRoadOwner(tile, RoadTramType::Road);
			if (owner != OWNER_NONE && owner != OWNER_TOWN) {
				CommandCost ret = CheckOwnership(owner, tile);
				if (ret.Failed()) return ret;
			}
		}
		rt = GetRoadTypeRoad(tile);
	}

	const Slope tileh = GetTileSlope(tile);
	/* A motorway piece tile stays flat, since a rail on a sloped bare half steps up or down off the run (docs/roads-diagonal-motorway.md Look). */
	if (motorway && tileh != SLOPE_FLAT) return CommandCost(STR_ERROR_MOTORWAY_DIAGONAL_FLAT);
	const Foundation foundation_new = GetRoadHalfFoundation(tileh, existing | piece);
	if (foundation_new == Foundation::Invalid) return CommandCost(STR_ERROR_LAND_SLOPED_IN_WRONG_DIRECTION);
	if (foundation_new == Foundation::Leveled && GetRoadHalfFoundation(tileh, existing) != Foundation::Leveled) {
		if (!_settings_game.construction.build_on_slopes) return CommandCost(STR_ERROR_LAND_SLOPED_IN_WRONG_DIRECTION);
		cost.AddCost(_price[Price::BuildFoundation]);
	}

	/* A piece whose line runs on across a V corner's joint makes it a T, a junction on that run. */
	for (DiagDirection edge : ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER]) {
		const TileIndex beyond = TileAddByDiagDir(tile, edge);
		if (!IsValidTile(beyond) || !IsRoadHalfPieceVTile(beyond) || GetRoadHalfPieceJoint(beyond) != ReverseDiagDir(edge)) continue;
		if ((GetRoadHalfPieces(beyond) & RoadHalfPiecesOpposite(piece)) == TRACK_BIT_NONE) continue;
		CommandCost ret = RoadHalfPieceOneWayJunctionError(beyond);
		if (ret.Failed()) return ret;
	}

	const bool on_road = existing != TRACK_BIT_NONE || straight != ROAD_NONE || takes_straight;
	const RoadBits bits_old = on_road ? GetRoadBits(tile, RoadTramType::Road) : ROAD_NONE;
	const RoadBits bits_new = takes_straight ? piece_bits : bits_old | straight | piece_bits;
	RoadJunctionTileShape shape{bits_new, existing | piece, rt, true, tileh == SLOPE_FLAT};
	const StringID shape_error = RoadJunctionShapeError(tile, shape);
	if (shape_error != INVALID_STRING_ID) return CommandCost(shape_error);
	const StringID light_error = RoadLightBuildError({tile}, [&]() {
		if (on_road) {
			SetRoadBits(tile, bits_new, RoadTramType::Road);
			if (takes_straight) SetDisallowedRoadDirections(tile, DRD_NONE);
		} else {
			MakeRoadNormal(tile, piece_bits, rt, INVALID_ROADTYPE, TownID::Invalid(), OWNER_NONE, OWNER_NONE);
		}
		SetRoadHalfPieces(tile, existing | piece);
		/* A lone piece's way reads otherwise on a pair, which drives the driver's side it would store. */
		if (IsRoadHalfPiecePairTile(tile)) SetRoadHalfPieceWay(tile, DRD_NONE);
	});
	if (light_error != INVALID_STRING_ID) return CommandCost(light_error);
	if (!on_road) {
		CommandCost ret = Command<Commands::LandscapeClear>::Do(flags, tile);
		if (ret.Failed()) return ret;
		cost.AddCost(ret.GetCost());
	} else {
		CommandCost ret = EnsureNoVehicleOnGround(tile);
		if (ret.Failed()) return ret;
	}
	cost.AddCost((bits_new.Count() - bits_old.Count()) * RoadBuildCost(rt));

	const bool execute = flags.Test(DoCommandFlag::Execute);
	if (execute || RoadBuildTrial::IsOpen()) {
		RoadBuildTrial::Keep(tile);
		Owner owner = on_road ? GetRoadOwner(tile, RoadTramType::Road) : _current_company;
		const DisallowedRoadDirections way_taken = takes_straight && !motorway ? TakenStraightWay(tile, track) : DRD_NONE;
		if (!on_road) {
			const Town *town = CalcClosestTownFromTile(tile);
			const TownID town_id = town != nullptr ? town->index : TownID::Invalid();
			/* A town's piece is the town's, as its straights are. The deity's is a town's inside a town, as stock road. */
			if (owner == OWNER_DEITY) {
				const bool in_town = town != nullptr && DistanceSquare(tile, town->xy) <= town->cache.squared_town_zone_radius[to_underlying(HouseZone::TownEdge)];
				owner = in_town ? OWNER_TOWN : OWNER_NONE;
			} else if (!Company::IsValidID(owner) && owner != OWNER_TOWN) {
				owner = OWNER_NONE;
			}
			MakeRoadNormal(tile, piece_bits, rt, INVALID_ROADTYPE, town_id, owner, owner);
		} else {
			SetRoadBits(tile, bits_new, RoadTramType::Road);
			/* A piece stores its way with its pieces, never in a straight's one-way bits. */
			if (takes_straight) SetDisallowedRoadDirections(tile, DRD_NONE);
		}
		/* A crossing of two diagonals carries no way. The piece there keeps its way on a V corner, or as a T's run, but not
		 * as its branch. */
		const Track kept_track = HasExactlyOneBit(existing) ? FindFirstTrack(existing) : INVALID_TRACK;
		const DisallowedRoadDirections way_kept = kept_track != INVALID_TRACK ? GetRoadHalfPieceTrackWay(tile, kept_track) : DRD_NONE;
		SetRoadHalfPieces(tile, existing | piece);
		if (motorway) {
			/* Each side stores its way, a pair's carriageways the driver's side they run now, so a road side change
			 * turns none. */
			const Trackdir stored_along = IsRoadHalfPiecePairTile(tile) ? FindFirstTrackdir(TrackToTrackdirBits(FindFirstTrack(existing | piece)) & RoadHalfPiecePairDriverSide()) : along;
			SetRoadHalfPieceWay(tile, RoadHalfPieceWayAlong(stored_along));
		} else if (kept_track == INVALID_TRACK || IsRoadHalfPieceCrossingTile(tile)) {
			SetRoadHalfPieceWay(tile, way_taken);
		} else {
			SetRoadHalfPieceTrackWay(tile, kept_track, way_kept);
		}
		const TileIndex across = IsRoadHalfPieceCrossingTile(tile) ? TileAddByDiagDir(tile, GetRoadHalfPieceJoint(tile)) : INVALID_TILE;
		if (across != INVALID_TILE) {
			RoadBuildTrial::Keep(across);
			SetRoadHalfPieceWay(across, DRD_NONE);
		}
		/* A trial lays the map bits alone, which RoadBuildTrial puts back. */
		if (!execute) return cost;
		if (across != INVALID_TILE) {
			UpdateRoadCachedOneWayStatesAroundTile(across);
			MarkTileDirtyByTile(across);
		}
		if (takes_straight) {
			NotifyRoadLayoutChanged();
		} else if (RoadLayoutChangeNotificationEnabled(true)) {
			NotifyRoadLayoutChangedIfTileNonLeaf(tile, RoadTramType::Road, GetRoadBits(tile, RoadTramType::Road));
		}
		UpdateCompanyRoadInfrastructure(rt, owner, bits_new.Count() - bits_old.Count());
		UpdateRoadCachedOneWayStatesAroundTile(tile);
		MarkTileDirtyByTile(tile);
		MarkMotorwayPeelsDirty(tile);
		HalfPieceNeighboursChanged(tile);
	}
	return cost;
}

/**
 * Toggle the way of the piece on @p tile that a one-way diagonal drag passes along @p along, as a one-way straight drag
 * toggles a straight's (DESIGN.md Diagonal roads, One-way runs). The bit that bars the way against the drag flips, at
 * no cost, on a road the company can change. A pair is refused, since each of its carriageways already drives one way.
 * @param flags Operation to perform.
 * @param tile A tile on the drag.
 * @param along The piece's trackdir toward the drag's end.
 * @param laid_in_test Whether this test run would have laid the piece, so the tile holds none yet.
 * @param turn_corner Whether a V tile's piece off its way track toggles the way through the corner, as a one-tile
 *                    click does, instead of leaving it to the drag along the other side.
 * @return The cost of this operation or an error.
 */
static CommandCost ToggleRoadHalfPieceWay(DoCommandFlags flags, TileIndex tile, Trackdir along, bool laid_in_test, bool turn_corner)
{
	if (laid_in_test) return CommandCost();
	const Track track = TrackdirToTrack(along);
	if (!IsRoadHalfPieceTile(tile) || !HasBit(GetRoadHalfPieces(tile), track)) return CMD_ERROR;
	const bool carriageway = GetRoadHalfPieceWay(tile).None() && GetRoadHalfPieceOneWayTrackdirs(tile).has_value();
	if (IsRoadHalfPiecePairTile(tile) || carriageway) return CommandCost(STR_ERROR_ROAD_DIAGONAL_PAIR_ONE_WAY);
	/* As a stock straight, a junction is never set one way. A drag passes over a crossing, which holds no way. */
	if (IsRoadHalfPieceCrossingTile(tile)) return turn_corner ? CommandCost(STR_ERROR_ONEWAY_ROADS_CAN_T_HAVE_JUNCTION) : CommandCost();
	if (IsRoadHalfPieceMixedTile(tile) || IsRoadHalfPieceTTile(tile)) return CommandCost(STR_ERROR_ONEWAY_ROADS_CAN_T_HAVE_JUNCTION);
	/* A V tile is one run turning a corner, its way read against its upper or lower piece. A drag toggles it only along
	 * that piece, so a ring's sides dragged one by one toggle each corner once. */
	if (GetRoadHalfPieceWayTrack(tile) != track) {
		if (!turn_corner) return CommandCost();
		along = RoadHalfPieceVCounterpart(tile, along);
	}
	const DisallowedRoadDirections way_old = GetRoadHalfPieceWay(tile);
	const Owner owner = GetRoadOwner(tile, RoadTramType::Road);
	if (owner != OWNER_NONE) {
		CommandCost ret = CheckOwnership(owner, tile);
		if (ret.Failed()) return ret;
	}
	DisallowedRoadDirections way_new = way_old;
	way_new.Flip(along >= TRACKDIR_X_SW ? DRD_SOUTHBOUND : DRD_NORTHBOUND);
	/* As on a straight, only a change that bars more checks for vehicles, which it can strand. */
	if (CountBits(way_old) <= CountBits(way_new)) {
		CommandCost ret = EnsureNoVehicleOnGround(tile);
		if (ret.Failed()) return ret;
	}
	const bool execute = flags.Test(DoCommandFlag::Execute);
	if (execute || RoadBuildTrial::IsOpen()) {
		RoadBuildTrial::Keep(tile);
		SetRoadHalfPieceWay(tile, way_new);
	}
	if (execute) {
		MarkTileDirtyByTile(tile);
		NotifyRoadLayoutChanged(CountBits(way_old) > CountBits(way_new));
		UpdateRoadCachedOneWayStatesAroundTile(tile);
		HalfPieceNeighboursChanged(tile);
	}
	return CommandCost();
}

/**
 * Whether laying piece @p track on @p tile makes a junction, which a one-way drag cannot lay (DESIGN.md Diagonal roads,
 * One-way runs): a mixed tile, a T on @p tile, or a T on a V corner the piece's line runs on into. A piece that takes
 * the place of the tile's straight (@p takes_straight) makes none on the tile itself.
 */
static bool RoadHalfPieceMakesJunction(TileIndex tile, Track track, bool takes_straight)
{
	const TrackBits piece = TrackToTrackBits(track);
	DiagDirection joint_new = DiagDirection::Invalid;
	if (!takes_straight && IsNormalRoadTile(tile)) {
		const TrackBits existing = GetRoadHalfPieces(tile);
		if ((existing & piece) != TRACK_BIT_NONE) return false;
		if (existing == TRACK_BIT_NONE && GetRoadBits(tile, RoadTramType::Road).Any()) return true;
		if (HasExactlyOneBit(existing) && TracksOverlap(existing | piece)) {
			const RoadHalfPieceVMade v = MakeRoadHalfPieceV(tile, existing, piece);
			if (v.kind == RoadHalfPieceVKind::T) return true;
			joint_new = v.joint;
		}
	}
	for (DiagDirection edge : ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER]) {
		const TileIndex beyond = TileAddByDiagDir(tile, edge);
		if (edge == joint_new || !IsValidTile(beyond) || !IsRoadHalfPieceVTile(beyond) || GetRoadHalfPieceJoint(beyond) != ReverseDiagDir(edge)) continue;
		if ((GetRoadHalfPieces(beyond) & RoadHalfPiecesOpposite(piece)) != TRACK_BIT_NONE) return true;
	}
	return false;
}

/**
 * Whether a one-way drag along @p run lays a corner onto a lone one-way piece whose way runs against the drag, so the
 * drag's new side follows the corner's run instead of meeting it head on (DESIGN.md Diagonal roads, One-way runs).
 * An end the drag leaves alone (@p skip_first, @p skip_last) takes no corner.
 */
static bool RoadHalfPieceDragRunsAgainstCorner(const std::vector<std::pair<TileIndex, Track>> &run, bool skip_first, bool skip_last)
{
	if (run.size() < 2) return false;
	for (size_t i = 0; i < run.size(); i++) {
		if ((i == 0 && skip_first) || (i + 1 == run.size() && skip_last)) continue;
		const auto &[tile, track] = run[i];
		if (!IsNormalRoadTile(tile) || !IsRoadHalfPieceTile(tile)) continue;
		const TrackBits existing = GetRoadHalfPieces(tile);
		const TrackBits piece = TrackToTrackBits(track);
		if (!HasExactlyOneBit(existing) || (existing & piece) != TRACK_BIT_NONE || !TracksOverlap(existing | piece)) continue;
		const DisallowedRoadDirections way = GetRoadHalfPieceWay(tile);
		if (way != DRD_NORTHBOUND && way != DRD_SOUTHBOUND) continue;
		const RoadHalfPieceVMade v = MakeRoadHalfPieceV(tile, existing, piece);
		if (v.kind != RoadHalfPieceVKind::Corner) continue;

		const Trackdir existing_first = TrackToTrackdir(FindFirstTrack(existing));
		const Trackdir existing_allowed = way == DRD_SOUTHBOUND ? ReverseTrackdir(existing_first) : existing_first;
		const Trackdir td = TrackToTrackdir(track);
		const bool existing_in = TrackdirToExitdir(existing_allowed) == v.joint;
		const Trackdir run_along = existing_in != (TrackdirToExitdir(td) == v.joint) ? td : ReverseTrackdir(td);
		const bool forward = i + 1 < run.size() ? TrackdirToExitdir(td) == DiagdirBetweenTiles(tile, run[i + 1].first)
				: TrackdirToExitdir(ReverseTrackdir(td)) == DiagdirBetweenTiles(tile, run[i - 1].first);
		const Trackdir drag_along = forward ? td : ReverseTrackdir(td);
		return drag_along != run_along;
	}
	return false;
}

/** How a diagonal drag treats its first or last tile where that lies on a straight's end. */
enum class DiagonalDragEnd : uint8_t {
	Lay, ///< The tile gets its piece as any other.
	Skip, ///< The run goes on along the straight, which stays, and the next tile's piece joins it.
	Take, ///< The run turns off where the straight comes in, so the piece takes the place of the straight's last tile.
};

/**
 * Whether a one-way drag along @p run lays its way against the drag (DESIGN.md Diagonal roads, One-way runs). An end
 * on a straight (@p first, @p last, DiagonalRoadDragEnd) carries that road on, so a one-way road there sets the run's
 * way, the start before the end. Else a corner onto a one-way piece does.
 */
static bool RoadHalfPieceDragRunsAgainst(const std::vector<std::pair<TileIndex, Track>> &run, DiagonalDragEnd first, DiagonalDragEnd last)
{
	const size_t last_index = run.size() - 1;
	/* How the straight on end tile i drives toward the run: 1 into it, -1 out of it, 0 either way. */
	auto flow_into_run = [&](size_t i, DiagonalDragEnd end) -> int {
		if (end == DiagonalDragEnd::Lay) return 0;
		const auto &[tile, track] = run[i];
		const DiagDirection inner = DiagdirBetweenTiles(tile, run[i == 0 ? 1 : i - 1].first);
		if (end == DiagonalDragEnd::Skip) return RoadFlowAcrossEdge(tile, inner);
		/* A straight the piece takes the place of comes in at the piece's other end. */
		const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER];
		return -RoadFlowAcrossEdge(tile, edges[0] == inner ? edges[1] : edges[0]);
	};
	const int flow_first = flow_into_run(0, first);
	if (flow_first != 0) return flow_first < 0;
	const int flow_last = flow_into_run(last_index, last);
	if (flow_last != 0) return flow_last > 0;
	return RoadHalfPieceDragRunsAgainstCorner(run, first == DiagonalDragEnd::Skip, last == DiagonalDragEnd::Skip);
}

/**
 * How a diagonal motorway drag carries on the straight side its first or last tile lies on, so one side dragged in
 * two steps is one road (docs/roads-diagonal-motorway-joins.md).
 * @param run The drag's tiles and tracks.
 * @param i The first or the last index of @p run.
 */
static DiagonalDragEnd DiagonalMotorwayDragEnd(const std::vector<std::pair<TileIndex, Track>> &run, size_t i)
{
	const auto &[tile, track] = run[i];
	const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER];
	if (run.size() == 1) {
		const bool takes = IsMotorwayStraightEnd(tile, edges[0]) || IsMotorwayStraightEnd(tile, edges[1]);
		return takes ? DiagonalDragEnd::Take : DiagonalDragEnd::Lay;
	}
	const DiagDirection inner = DiagdirBetweenTiles(tile, run[i == 0 ? 1 : i - 1].first);
	if (IsMotorwayStraightAlong(tile, inner)) return DiagonalDragEnd::Skip;
	const DiagDirection outer = edges[0] == inner ? edges[1] : edges[0];
	return IsMotorwayStraightEnd(tile, outer) ? DiagonalDragEnd::Take : DiagonalDragEnd::Lay;
}

/**
 * Whether a diagonal drag's piece @p track takes the place of the straight on its end tile @p t, its run going on
 * across edge @p inner: a plain straight comes in at the piece's other end and stops on the tile, so a piece laid
 * beside it forks the road one tile short of a dead end. With the piece in its place the road bends there instead
 * (DESIGN.md Diagonal roads, junctions). Another company's road, a slope and a side street off a diagonal junction
 * keep their shape and take the fork.
 */
static bool RoadHalfPieceDragTakesEnd(TileIndex t, Track track, DiagDirection inner)
{
	if (!IsNormalRoadTile(t) || HasRoadHalfPieces(t) || HasTileRoadType(t, RoadTramType::Tram)) return false;
	if (!IsRoadHalfPieceType(GetRoadTypeRoad(t)) || IsMotorwayRoadType(GetRoadTypeRoad(t))) return false;
	if (GetTileSlope(t) != SLOPE_FLAT) return false;
	const Owner owner = GetRoadOwner(t, RoadTramType::Road);
	if (owner != OWNER_NONE && owner != OWNER_TOWN && owner != _current_company) return false;
	const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER];
	const DiagDirection joined = edges[0] == inner ? edges[1] : edges[0];
	const TileIndex before = TileAddByDiagDir(t, joined);
	if (IsValidTile(before) && IsRoadHalfPieceJunctionTile(before) && GetRoadHalfPieceJoint(before) == ReverseDiagDir(joined)) return false;
	/* The piece keeps a one-way straight's way, which a pair on the tile either side of it drives its own way. */
	const TileIndex next = TileAddByDiagDir(t, inner);
	const bool next_pairs = IsValidTile(next) && IsNormalRoadTile(next) && HasBit(GetRoadHalfPieces(next), track);
	const bool before_pairs = IsValidTile(before) && IsRoadHalfPiecePairTile(before);
	if ((next_pairs || before_pairs) && GetDisallowedRoadDirections(t).Any()) return false;
	const RoadBits bits = GetRoadBits(t, RoadTramType::Road);
	if (bits == DiagDirToRoadBits(joined)) return true;
	return bits == AxisToRoadBits(DiagDirToAxis(joined)) && HalfPieceEndOpen(t, ReverseDiagDir(joined));
}

/**
 * How an ordinary road's diagonal drag carries on the straight its first or last tile lies on, so a road dragged as
 * a straight then a diagonal bends and leaves no fork (DESIGN.md Diagonal roads, junctions). A one-tile click lays
 * its piece as any other, which towns and world generation build by.
 * @param run The drag's tiles and tracks.
 * @param i The first or the last index of @p run.
 */
static DiagonalDragEnd DiagonalRoadDragEnd(const std::vector<std::pair<TileIndex, Track>> &run, size_t i)
{
	if (run.size() == 1) return DiagonalDragEnd::Lay;
	const auto &[tile, track] = run[i];
	const DiagDirection inner = DiagdirBetweenTiles(tile, run[i == 0 ? 1 : i - 1].first);
	if (RoadHalfPieceDragSkipsEnd(tile, track, inner)) return DiagonalDragEnd::Skip;
	return RoadHalfPieceDragTakesEnd(tile, track, inner) ? DiagonalDragEnd::Take : DiagonalDragEnd::Lay;
}

/** A straight's last tile as it stood before a diagonal drag's piece took its place (DiagonalDragEnd::Take). */
struct TakenStraight {
	size_t index; ///< The tile's index in the drag's run.
	RoadBits bits; ///< The straight's road bits.
	DisallowedRoadDirections way; ///< The straight's one-way state.
	Money cost; ///< What the take cost.
	uint successes; ///< The successes the drag counted for the take.
};

/** Puts the straight of @p tile back in place of the piece that took it, with the @p bits and @p way it had. */
static void RestoreTakenStraight(DoCommandFlags flags, TileIndex tile, RoadBits bits, DisallowedRoadDirections way)
{
	const int bits_added = bits.Count() - GetRoadBits(tile, RoadTramType::Road).Count();
	RoadBuildTrial::Keep(tile);
	LeaveRoadHalfPieces(tile, TRACK_BIT_NONE, bits);
	SetDisallowedRoadDirections(tile, way);
	/* A trial lays the map bits alone, which RoadBuildTrial puts back. */
	if (!flags.Test(DoCommandFlag::Execute)) return;
	UpdateCompanyRoadInfrastructure(GetRoadTypeRoad(tile), GetRoadOwner(tile, RoadTramType::Road), bits_added);
	NotifyRoadLayoutChanged();
	UpdateRoadCachedOneWayStatesAroundTile(tile);
	MarkTileDirtyByTile(tile);
	MarkMotorwayPeelsDirty(tile);
	HalfPieceNeighboursChanged(tile);
}

/**
 * Lay or take up a run of half-tile road pieces, each tile's piece on the half-tile track the run reaches it by, as autorail
 * lays rail (DESIGN.md Diagonal roads). Laying stops at the first tile that refuses, past tiles that already hold their piece.
 * @param flags Operation to perform.
 * @param end_tile The tile the drag ended on.
 * @param start_tile The tile the drag began on.
 * @param rt The road type to lay, Street or Road.
 * @param track The half-tile track of the start tile's piece.
 * @param remove Whether to take the run up instead.
 * @param one_way Whether the one-way button is down: each tile's way then toggles toward the drag's end, as a straight's.
 * @param back On a one-tile drag, whether the click lay on the half of the piece its first trackdir enters by, so the
 *             way toggles toward that end, as a stock one-tile click picks its way by the tile half.
 * @return The cost of this operation or an error.
 */
CommandCost CmdBuildDiagonalRoad(DoCommandFlags flags, TileIndex end_tile, TileIndex start_tile, RoadType rt, Track track, bool remove, bool one_way, bool back)
{
	if (start_tile >= Map::Size() || end_tile >= Map::Size()) return CMD_ERROR;
	if (!IsValidTrack(track) || !IsHalfTileTrack(track)) return CMD_ERROR;
	if (!remove) {
		if (!ValParamRoadType(rt)) return CMD_ERROR;
		if (!CanLayRoadHalfPieces(rt)) return CommandCost(STR_ERROR_ROAD_DIAGONAL_TYPE);
	}
	/* A motorway side runs the way it is dragged, as a straight side does. */
	const bool motorway = !remove && IsMotorwayRoadType(rt);
	if (motorway && one_way) return CommandCost(STR_ERROR_MOTORWAY_ONE_WAY_FIXED);

	const std::vector<std::pair<TileIndex, Track>> run = GetHalfTileRun(start_tile, track, end_tile);
	if (run.empty()) return CommandCost(STR_ERROR_ROAD_DIAGONAL_ALONG_A_LINE);
	const size_t last = run.size() - 1;
	/* An end reads its own tile, tiles outside the run and, of the run's next tile, only a piece the drag never lays, so it holds through the drag. */
	auto drag_end = [&](size_t i) -> DiagonalDragEnd {
		if (remove) return DiagonalDragEnd::Lay;
		return motorway ? DiagonalMotorwayDragEnd(run, i) : DiagonalRoadDragEnd(run, i);
	};
	const DiagonalDragEnd end_first = drag_end(0);
	const DiagonalDragEnd end_last = drag_end(last);
	const bool skip_first = end_first == DiagonalDragEnd::Skip;
	const bool skip_last = end_last == DiagonalDragEnd::Skip;
	const bool against = one_way && !remove && RoadHalfPieceDragRunsAgainst(run, end_first, end_last);

	/* A drag the company cannot pay for in full is refused whole, as a straight drag's test run refuses it. */
	const bool execute = flags.Test(DoCommandFlag::Execute);
	const Money money = GetAvailableMoneyForCommand();
	if (execute) {
		SetTownRatingTestMode(true);
		const CommandCost estimate = CmdBuildDiagonalRoad(DoCommandFlags{flags}.Reset(DoCommandFlag::Execute), end_tile, start_tile, rt, track, remove, one_way, back);
		SetTownRatingTestMode(false);
		if (estimate.Succeeded() && estimate.GetCost() > money) {
			CommandCost refused(ExpensesType::Construction);
			refused.SetAdditionalCashRequired(estimate.GetCost());
			return refused;
		}
	}

	_defer_update_road_cache_one_way_state = true;
	auto guard = scope_guard([]() {
		FlushDeferredUpdateRoadCachedOneWayStates();
	});

	CommandCost cost(ExpensesType::Construction);
	CommandCost last_error(remove ? STR_ERROR_ROAD_DIAGONAL_NONE_HERE : STR_ERROR_ALREADY_BUILT);
	uint successes = 0;
	/* The run's tiles that got their piece from this drag, each with what laying it cost. */
	std::vector<std::pair<size_t, Money>> laid;
	/* Laying or taking up a tile can let a later tile through that the test run refused, so each tile is paid as it goes. */
	auto affordable = [&](const CommandCost &tile_test) -> bool {
		if (!execute || tile_test.Failed() || cost.GetCost() + tile_test.GetCost() <= money) return true;
		cost.SetAdditionalCashRequired(tile_test.GetCost());
		return false;
	};
	const DoCommandFlags flags_test = DoCommandFlags{flags}.Reset(DoCommandFlag::Execute);
	/* The trackdir of the piece of run tile i toward the drag's end, turned round where the drag runs against. */
	auto piece_along = [&](size_t i) -> Trackdir {
		const TileIndex tile = run[i].first;
		const Trackdir along_first = TrackToTrackdir(run[i].second);
		const bool forward = i + 1 < run.size() ? TrackdirToExitdir(along_first) == DiagdirBetweenTiles(tile, run[i + 1].first)
				: (i == 0 ? !back : TrackdirToExitdir(ReverseTrackdir(along_first)) == DiagdirBetweenTiles(tile, run[i - 1].first));
		return forward != against ? along_first : ReverseTrackdir(along_first);
	};
	/* A plain test run lays nothing. */
	const bool lays = execute || RoadBuildTrial::IsOpen();
	auto takes_straight_at = [&](size_t i) -> bool {
		return (i == 0 && end_first == DiagonalDragEnd::Take) || (i == last && end_last == DiagonalDragEnd::Take);
	};
	/* Lays run tile i, its piece or the half an end on a straight still lacks. Returns whether the drag goes on. */
	auto lay_tile = [&](size_t i) -> bool {
		const auto &[tile, piece_track] = run[i];
		if ((i == 0 && skip_first) || (i == last && skip_last)) {
			if (motorway) return true;
			const RoadBits inner_half = DiagDirToRoadBits(DiagdirBetweenTiles(tile, run[i == 0 ? 1 : i - 1].first));
			if (GetRoadBits(tile, RoadTramType::Road).Any(inner_half)) return true;
			auto lay_half = [&](DoCommandFlags half_flags) {
				return Command<Commands::BuildRoad>::Do(half_flags, tile, inner_half, rt, DRD_NONE, TownID::Invalid(), BuildRoadFlags::None);
			};
			if (execute && !affordable(lay_half(flags_test))) return false;
			CommandCost ret = lay_half(flags);
			if (ret.Failed()) {
				last_error = std::move(ret);
				RoadBuildTrial::Refuse(tile, last_error);
				return false;
			}
			cost.AddCost(ret.GetCost());
			successes++;
			return true;
		}
		const bool takes_straight = takes_straight_at(i);
		if (one_way && RoadHalfPieceMakesJunction(tile, piece_track, takes_straight)) {
			last_error = CommandCost(STR_ERROR_ONEWAY_ROADS_CAN_T_HAVE_JUNCTION);
			RoadBuildTrial::Refuse(tile, last_error);
			return false;
		}
		Trackdir along = piece_along(i);
		/* A click has one way to go where a side meets it, so it takes that way whichever half was clicked. */
		const bool click_flows_against = motorway && last == 0 && DiagonalMotorwayPieceError(tile, piece_track, along, takes_straight) == STR_ERROR_MOTORWAY_DIAGONAL_FLOW;
		if (click_flows_against) along = ReverseTrackdir(along);
		if (execute && !affordable(BuildRoadHalfPiece(flags_test, tile, piece_track, rt, along, takes_straight))) return false;
		CommandCost ret = BuildRoadHalfPiece(flags, tile, piece_track, rt, along, takes_straight);
		const bool built = ret.Succeeded();
		if (ret.Failed() && ret.GetErrorMessage() != STR_ERROR_ALREADY_BUILT) {
			last_error = std::move(ret);
			RoadBuildTrial::Refuse(tile, last_error);
			return false;
		}
		if (built) {
			cost.AddCost(ret.GetCost());
			successes++;
			laid.emplace_back(i, ret.GetCost());
		}
		if (!one_way) return true;

		/* A test run lays nothing but in a trial, so a tile it would lay is toggled from bare. */
		/* A corner the drag turns keeps its run's way, and takes the drag's where the run had none. */
		const bool corner_laid = built && IsRoadHalfPieceVTile(tile) && !IsRoadHalfPieceTTile(tile) && !IsRoadHalfPieceCrossingTile(tile);
		if (corner_laid && GetRoadHalfPieceWay(tile).Any()) return true;
		/* A one-way straight the piece took the place of keeps its way too. */
		if (built && lays && takes_straight && GetRoadHalfPieceWay(tile).Any()) return true;
		CommandCost toggled = ToggleRoadHalfPieceWay(flags, tile, along, built && !lays, run.size() == 1 || corner_laid);
		if (toggled.Failed()) {
			last_error = std::move(toggled);
			return true;
		}
		successes++;
		return true;
	};
	/* The straights' last tiles this drag's pieces took the place of, as they stood, with what each take cost and counted. */
	std::vector<TakenStraight> taken;
	for (size_t i = 0; i < run.size(); i++) {
		const auto &[tile, piece_track] = run[i];
		if (remove) {
			if (!IsRoadHalfPieceTile(tile) || !HasBit(GetRoadHalfPieces(tile), piece_track)) continue;
			const RoadBits removed = RoadHalfPiecesToRoadBits(TrackToTrackBits(piece_track));
			if (execute) {
				SetTownRatingTestMode(true);
				const CommandCost tile_test = RemoveRoad(tile, flags_test, removed, RoadTramType::Road, true);
				SetTownRatingTestMode(false);
				if (!affordable(tile_test)) break;
			}
			CommandCost ret = RemoveRoad(tile, flags, removed, RoadTramType::Road, true);
			if (ret.Failed()) {
				last_error = std::move(ret);
				continue;
			}
			cost.AddCost(ret.GetCost());
			successes++;
			continue;
		}

		if (!lays || last == 0 || !takes_straight_at(i)) {
			if (!lay_tile(i)) break;
			continue;
		}
		TakenStraight end{i, GetRoadBits(tile, RoadTramType::Road), GetDisallowedRoadDirections(tile), cost.GetCost(), successes};
		const bool goes_on = lay_tile(i);
		end.cost = cost.GetCost() - end.cost;
		end.successes = successes - end.successes;
		if (HasRoadHalfPieces(tile)) taken.push_back(end);
		if (!goes_on) break;
	}

	/* A piece this drag leaves dead comes back up at once and is not paid for: a one-tile click's, or the last one
	 * before a tile that refused. A plain test run lays nothing to read, so it prices the piece and the executed run
	 * refuses. A town lays a stub ahead of its street within one tick, so its pieces wait for the pass at the tick's end. */
	if (lays && _current_company != OWNER_TOWN) {
		for (const auto &[i, lay_cost] : laid) {
			const TileIndex tile = run[i].first;
			const TrackBits dead = RoadHalfPiecesToTakeUp(tile) & TrackToTrackBits(run[i].second);
			if (dead == TRACK_BIT_NONE) continue;
			const uint bits_laid = GetRoadBits(tile, RoadTramType::Road).Count();
			/* A piece laid on a road is charged at the tile's own type. */
			const RoadType rt_tile = GetRoadTypeRoad(tile);
			if (!execute) {
				TakeUpRoadHalfPiecesInTrial(tile, dead);
			} else if (RemoveRoadHalfPieces(tile, flags, RoadHalfPieceFarEdges(tile, dead)).Failed()) {
				continue;
			}
			const uint bits_freed = bits_laid - GetRoadBits(tile, RoadTramType::Road).Count();
			const Money refund = bits_freed * RoadBuildCost(rt_tile);
			cost.AddCost(-refund);
			/* Laying it on a stub's end also ran the stub across the tile, which stays and is paid for. */
			if (refund >= lay_cost) successes--;
			CommandCost dead_end(STR_ERROR_ROAD_DIAGONAL_DEAD_END);
			RoadBuildTrial::Refuse(tile, dead_end);
			/* A tile that refused and stopped the drag keeps its own reason. */
			if (last_error.GetErrorMessage() == STR_ERROR_ALREADY_BUILT) last_error = std::move(dead_end);
		}
	}
	/* A take reshapes road that stood, so a drag that stops short of the piece after it gives the straight back. */
	for (const TakenStraight &end : taken) {
		const TileIndex tile = run[end.index].first;
		const DiagDirection inner = DiagdirBetweenTiles(tile, run[end.index == 0 ? 1 : end.index - 1].first);
		if (!HalfPieceEndOpen(tile, inner, false)) continue;
		RestoreTakenStraight(flags, tile, end.bits, end.way);
		cost.AddCost(-end.cost);
		successes -= end.successes;
	}
	return successes != 0 || cost.GetAdditionalCashRequired() != 0 ? cost : last_error;
}

/**
 * Build a road depot.
 * @param tile tile where to build the depot
 * @param flags operation to perform
 * @param rt road type
 * @param dir entrance direction
 * @return the cost of this operation or an error
 */
CommandCost CmdBuildRoadDepot(DoCommandFlags flags, TileIndex tile, RoadType rt, DiagDirection dir)
{
	if (!ValParamRoadType(rt) || !IsValidDiagDirection(dir)) return CMD_ERROR;
	if (IsMotorwayRoadType(rt)) return CommandCost(STR_ERROR_MOTORWAY_NO_DEPOTS);
	if (GetRoadTramType(rt) == RoadTramType::Road) {
		const StringID error = MotorwayRoadMeetError(tile, DiagDirToRoadBits(dir));
		if (error != INVALID_STRING_ID) return CommandCost(error);
	}
	CommandCost junction_ret = CheckRoadJunctionTakesFeature(tile, GetRoadTramType(rt), DiagDirToRoadBits(dir), RoadTileFeature::Depot);
	if (junction_ret.Failed()) return junction_ret;
	const StringID yard_error = YardHeadMeetError(tile, DiagDirToRoadBits(dir));
	if (yard_error != INVALID_STRING_ID) return CommandCost(yard_error);

	CommandCost cost(ExpensesType::Construction);

	Slope tileh = GetTileSlope(tile);
	if (tileh != SLOPE_FLAT) {
		if (!_settings_game.construction.build_on_slopes) return CommandCost(STR_ERROR_FLAT_LAND_REQUIRED);
		if (!CanBuildDepotByTileh(dir, tileh)) return CommandCost(STR_ERROR_LAND_SLOPED_IN_WRONG_DIRECTION);
		cost.AddCost(_price[Price::BuildFoundation]);
	}

	/* Allow the user to rotate the depot instead of having to destroy it and build it again */
	bool rotate_existing_depot = false;
	if (IsRoadDepotTile(tile) && (HasRoadTypeTram(tile) ? rt == GetRoadTypeTram(tile) : rt == GetRoadTypeRoad(tile))) {
		CommandCost ret = CheckTileOwnership(tile);
		if (ret.Failed()) return ret;

		if (dir == GetRoadDepotDirection(tile)) return CommandCost();

		ret = EnsureNoVehicleOnGround(tile);
		if (ret.Failed()) return ret;

		rotate_existing_depot = true;
		cost.AddCost(_price[Price::ClearDepotRoad]);
	}

	if (!rotate_existing_depot) {
		cost.AddCost(Command<Commands::LandscapeClear>::Do(flags, tile));
		if (cost.Failed()) return cost;
	}

	if (IsBridgeAbove(tile)) {
		CommandCost ret = IsDepotBridgeAboveOK(tile, TransportType::Road, dir, GetBridgeAboveInfo(tile));
		if (ret.Failed()) return ret;
	}

	if (!rotate_existing_depot && !Depot::CanAllocateItem()) return CMD_ERROR;

	if (flags.Test(DoCommandFlag::Execute)) {
		if (rotate_existing_depot) {
			SetRoadDepotExitDirection(tile, dir);
			Depot::GetByTile(tile)->build_date = CalTime::CurDate();
		} else {
			Depot *dep = Depot::Create(tile);
			MarkPeepCompanyJobs(PeepCompanyMark::Depots);

			/* A road depot has two road bits. */
			UpdateCompanyRoadInfrastructure(rt, _current_company, ROAD_DEPOT_TRACKBIT_FACTOR);

			MakeRoadDepot(tile, _current_company, dep->index, dir, rt);
			MakeDefaultName(dep);
		}

		MarkTileDirtyByTile(tile);
		HalfPieceNeighboursChanged(tile);
		NotifyRoadLayoutChanged(true);
	}
	cost.AddCost(_price[Price::BuildDepotRoad]);
	return cost;
}

static CommandCost RemoveRoadDepot(TileIndex tile, DoCommandFlags flags)
{
	if (_current_company != OWNER_WATER) {
		CommandCost ret = CheckTileOwnership(tile);
		if (ret.Failed()) return ret;
	}

	CommandCost ret = EnsureNoVehicleOnGround(tile);
	if (ret.Failed()) return ret;

	if (flags.Test(DoCommandFlag::Execute)) {
		Company *c = Company::GetIfValid(GetTileOwner(tile));
		if (c != nullptr) {
			/* A road depot has two road bits. */
			RoadType rt = GetRoadTypeRoad(tile);
			if (rt == INVALID_ROADTYPE) rt = GetRoadTypeTram(tile);
			c->infrastructure.road[rt] -= ROAD_DEPOT_TRACKBIT_FACTOR;
			DirtyCompanyInfrastructureWindows(c->index);
		}

		delete Depot::GetByTile(tile);
		DoClearSquare(tile);
		HalfPieceNeighboursChanged(tile);

		NotifyRoadLayoutChanged(false);
		DeleteNewGRFInspectWindow(GrfSpecFeature::RoadTypes, tile.base());
	}

	return CommandCost(ExpensesType::Construction, _price[Price::ClearDepotRoad]);
}

/** @copydoc ClearTileProc */
static CommandCost ClearTile_Road(TileIndex tile, DoCommandFlags flags)
{
	switch (GetRoadTileType(tile)) {
		case RoadTileType::Normal: {
			/* Water and scripts clear as before, since the remove drag works only for a company. */
			if (IsMotorwayRoadType(GetRoadTypeRoad(tile)) && !HasRoadHalfPieces(tile) && !_motorway_command && !flags.Test(DoCommandFlag::Auto) && Company::IsValidID(_current_company)) return ClearMotorwayTile(tile, flags);
			RoadBits b = GetAllRoadBits(tile);

			/* Clear the road if only one piece is on the tile OR we are not using the DoCommandFlag::Auto flag */
			if ((HasExactlyOneBit(b) && GetRoadBits(tile, RoadTramType::Tram).None()) || !flags.Test(DoCommandFlag::Auto)) {
				CommandCost ret(ExpensesType::Construction);
				for (RoadTramType rtt : ROADTRAMTYPES_ALL) {
					if (!MayHaveRoad(tile) || GetRoadType(tile, rtt) == INVALID_ROADTYPE) continue;

					CommandCost tmp_ret = RemoveRoad(tile, flags, GetRoadBits(tile, rtt), rtt, true);
					if (tmp_ret.Failed()) return tmp_ret;
					ret.AddCost(tmp_ret.GetCost());
				}
				return ret;
			}
			return CommandCost(STR_ERROR_MUST_REMOVE_ROAD_FIRST);
		}

		case RoadTileType::Crossing: {
			CommandCost ret(ExpensesType::Construction);

			if (flags.Test(DoCommandFlag::Auto)) return CommandCost(STR_ERROR_MUST_REMOVE_ROAD_FIRST);

			/* Must iterate over the roadtypes in a reverse manner because
			 * tram tracks must be removed before the road bits. */
			for (RoadTramType rtt : { RoadTramType::Tram, RoadTramType::Road }) {
				if (!MayHaveRoad(tile) || GetRoadType(tile, rtt) == INVALID_ROADTYPE) continue;

				CommandCost tmp_ret = RemoveRoad(tile, flags, GetCrossingRoadBits(tile), rtt, true);
				if (tmp_ret.Failed()) return tmp_ret;
				ret.AddCost(tmp_ret.GetCost());
			}

			if (flags.Test(DoCommandFlag::Execute)) {
				Command<Commands::LandscapeClear>::Do(flags, tile);
			}
			return ret;
		}

		default:
		case RoadTileType::Depot:
			if (flags.Test(DoCommandFlag::Auto)) {
				return CommandCost(STR_ERROR_BUILDING_MUST_BE_DEMOLISHED);
			}
			return RemoveRoadDepot(tile, flags);
	}
}


struct DrawRoadTileStruct {
	uint16_t image;
	uint8_t subcoord_x;
	uint8_t subcoord_y;
};

#include "table/road_land.h"

/**
 * The narrowed look of a road depot drawing the base set's building, which depot_look.cpp swaps in.
 * @param default_gfx Whether the road type draws no depot art of its own.
 * @param relocation How far its depot sprites sit from the road depot's.
 * @return The look, or none for a set's own art or the tram depot with track.
 */
static std::optional<DepotLook> NarrowRoadDepotLook(bool default_gfx, int relocation)
{
	if (!default_gfx) return std::nullopt;
	if (relocation == 0 && HasNarrowDepotArt(DepotLook::Road)) return DepotLook::Road;
	if (relocation == static_cast<int>(SPR_TRAMWAY_DEPOT_NO_TRACK - SPR_ROAD_DEPOT) && HasNarrowDepotArt(DepotLook::Tram)) return DepotLook::Tram;
	return std::nullopt;
}

/**
 * Get the foundationtype of a RoadBits Slope combination
 *
 * @param tileh The Slope part
 * @param bits The RoadBits part
 * @return The resulting Foundation
 */
Foundation GetRoadFoundation(Slope tileh, RoadBits bits)
{
	/* Flat land and land without a road doesn't require a foundation */
	if (tileh == SLOPE_FLAT || bits.None()) return Foundation::None;

	/* Steep slopes behave the same as slopes with one corner raised. */
	if (IsSteepSlope(tileh)) {
		tileh = SlopeWithOneCornerRaised(GetHighestSlopeCorner(tileh));
	}

	/* Leveled RoadBits on a slope */
	if (!_invalid_tileh_slopes_road[0][tileh].Any(bits)) return Foundation::Leveled;

	/* Straight roads without foundation on a slope */
	if (!IsSlopeWithOneCornerRaised(tileh) &&
			!_invalid_tileh_slopes_road[1][tileh].Any(bits))
		return Foundation::None;

	/* Roads on steep Slopes or on Slopes with one corner raised */
	return (bits == ROAD_X ? Foundation::InclinedX : Foundation::InclinedY);
}

/**
 * The foundation of a normal road tile, by its half-tile pieces when it has them, else by its road bits.
 * @param tile A normal road tile.
 * @param tileh The tile's slope.
 * @return The resulting Foundation.
 */
static Foundation GetNormalRoadFoundation(TileIndex tile, Slope tileh)
{
	const TrackBits pieces = GetRoadHalfPieces(tile);
	if (pieces != TRACK_BIT_NONE) return GetRoadHalfFoundation(tileh, pieces);
	return GetRoadFoundation(tileh, GetAllRoadBits(tile));
}

/** Lookup table to convert tile's slope into corresponding road sprite offset. */
static constexpr NonSteepSlopeIndexArray<uint8_t> _road_sloped_sprites = {
	0xFF, // Dummy value to prevent `index - 1` while accesing.
	0,  0,  2,  0,
	0,  1,  0,  0,
	3,  0,  0,  0,
	0,  0
};

/**
 * Get the sprite offset within a spritegroup.
 * @param slope Slope
 * @param bits Roadbits
 * @return Offset for the sprite within the spritegroup.
 */
uint GetRoadSpriteOffset(Slope slope, RoadBits bits)
{
	if (slope != SLOPE_FLAT) {
		switch (slope) {
			case SLOPE_NE: return 11;
			case SLOPE_SE: return 12;
			case SLOPE_SW: return 13;
			case SLOPE_NW: return 14;
			default: NOT_REACHED();
		}
	} else {
		static const uint offsets[] = {
			0, 18, 17, 7,
			16, 0, 10, 5,
			15, 8, 1, 4,
			9, 3, 6, 2
		};
		return offsets[bits.base()];
	}
}

/**
 * Should the road be drawn as a unpaved snow/desert road?
 * By default, roads are always drawn as unpaved if they are on desert or
 * above the snow line, but NewGRFs can override this for desert.
 *
 * @param snow_or_desert Is snowy or desert tile
 * @param roadside What sort of road this is
 * @return True if snow/desert road sprites should be used.
 */
static bool DrawRoadAsSnowOrDesert(bool snow_or_desert, Roadside roadside)
{
	return (snow_or_desert &&
			!(_settings_game.game_creation.landscape == LandscapeType::Tropic && HasGrfMiscBit(GrfMiscBit::DesertPavedRoads) &&
				roadside != Roadside::Barren && roadside != Roadside::Grass && roadside != Roadside::GrassRoadWorks));
}

/**
 * Draws the catenary for the RoadType of the given tile
 * @param ti information about the tile (slopes, height etc)
 * @param rt road type to draw catenary for
 * @param rb the roadbits for the tram
 */
void DrawRoadTypeCatenary(const TileInfo *ti, RoadType rt, RoadBits rb)
{
	/* Don't draw the catenary under a low bridge */
	if (IsBridgeAbove(ti->tile) && !IsTransparencySet(TransparencyOption::Catenary)) {
		int height = GetBridgeHeight(GetNorthernBridgeEnd(ti->tile));

		if (height <= GetTileMaxZ(ti->tile) + 1) return;
	}

	if (CountBits(rb) > 2) {
		/* On junctions we check whether neighbouring tiles also have catenary, and possibly
		 * do not draw catenary towards those neighbours, which do not have catenary. */
		RoadBits rb_new{};
		for (DiagDirection dir : EnumRange(DiagDirection::End)) {
			if (rb.Any(DiagDirToRoadBits(dir))) {
				TileIndex neighbour = TileAddByDiagDir(ti->tile, dir);
				if (MayHaveRoad(neighbour)) {
					RoadType rt_road = GetRoadTypeRoad(neighbour);
					RoadType rt_tram = GetRoadTypeTram(neighbour);

					if ((rt_road != INVALID_ROADTYPE && HasRoadCatenary(rt_road)) ||
							(rt_tram != INVALID_ROADTYPE && HasRoadCatenary(rt_tram))) {
						rb_new.Set(DiagDirToRoadBits(dir));
					}
				}
			}
		}
		if (CountBits(rb_new) >= 2) rb = rb_new;
	}

	const RoadTypeInfo *rti = GetRoadTypeInfo(rt);
	SpriteID front = GetCustomRoadSprite(rti, ti->tile, RoadSpriteType::CatenaryFront);
	SpriteID back = GetCustomRoadSprite(rti, ti->tile, RoadSpriteType::CatenaryRear);

	if (front != 0 || back != 0) {
		if (front != 0) front += GetRoadSpriteOffset(ti->tileh, rb);
		if (back != 0) back += GetRoadSpriteOffset(ti->tileh, rb);
	} else if (ti->tileh != SLOPE_FLAT) {
		back = SPR_TRAMWAY_BACK_WIRES_SLOPED + _road_sloped_sprites[ti->tileh];
		front = SPR_TRAMWAY_FRONT_WIRES_SLOPED + _road_sloped_sprites[ti->tileh];
	} else {
		back  = SPR_TRAMWAY_BASE + _road_backpole_sprites_1[rb.base()];
		front = SPR_TRAMWAY_BASE + _road_frontwire_sprites_1[rb.base()];
	}

	/* Catenary uses 1st company colour to help identify owner.
	 * For tiles with OWNER_TOWN or OWNER_NONE, recolour CC to grey as a neutral colour. */
	Owner owner = GetRoadOwner(ti->tile, GetRoadTramType(rt));
	PaletteID pal = (owner == OWNER_NONE || owner == OWNER_TOWN ? GetColourPalette(Colours::Grey) : GetCompanyPalette(owner));
	uint8_t z_wires = (ti->tileh == SLOPE_FLAT ? 0 : TILE_HEIGHT) + BB_HEIGHT_UNDER_BRIDGE;
	if (back != 0) {
		/* The "back" sprite contains the west, north and east pillars.
		 * We cut the sprite at 3/8 of the west/east edges to create 3 sprites.
		 * 3/8 is chosen so that sprites can somewhat graphically extend into the tile. */
		static const int INF = 1000; ///< big number compared to sprite size
		static const SubSprite west  = { -INF, -INF, -12, INF };
		static const SubSprite north = {  -12, -INF,  12, INF };
		static const SubSprite east  = {   12, -INF, INF, INF };
		int8_t west_z = GetSlopePixelZInCorner(ti->tileh, CORNER_W);
		int8_t north_z = GetSlopePixelZInCorner(ti->tileh, CORNER_N);
		int8_t east_z = GetSlopePixelZInCorner(ti->tileh, CORNER_E);
		AddSortableSpriteToDraw(back, pal, *ti, {{15, 0, west_z}, {1, 1, z_wires}, {-15, 0, static_cast<int8_t>(-west_z)}}, IsTransparencySet(TransparencyOption::Catenary), &west);
		AddSortableSpriteToDraw(back, pal, *ti, {{0, 0, north_z}, {1, 1, z_wires}, {0, 0, static_cast<int8_t>(-north_z)}}, IsTransparencySet(TransparencyOption::Catenary), &north);
		AddSortableSpriteToDraw(back, pal, *ti, {{0, 15, east_z}, {1, 1, z_wires}, {0, -15, static_cast<int8_t>(-east_z)}}, IsTransparencySet(TransparencyOption::Catenary), &east);
	}
	if (front != 0) {
		/* Draw the "front" sprite (containing south pillar and wires) at a Z height that is both above the vehicles and above the "back" pillars. */
		AddSortableSpriteToDraw(front, pal, *ti, {{0, 0, static_cast<int8_t>(z_wires)}, {TILE_SIZE, TILE_SIZE, 1}, {0, 0, static_cast<int8_t>(-z_wires)}}, IsTransparencySet(TransparencyOption::Catenary));
	}
}

/**
 * Draws the catenary for the given tile
 * @param ti information about the tile (slopes, height etc)
 */
void DrawRoadCatenary(const TileInfo *ti)
{
	RoadBits road{};
	RoadBits tram{};

	if (IsTileType(ti->tile, TileType::Road)) {
		if (IsNormalRoad(ti->tile)) {
			road = GetRoadBits(ti->tile, RoadTramType::Road);
			tram = GetRoadBits(ti->tile, RoadTramType::Tram);
		} else if (IsLevelCrossing(ti->tile)) {
			tram = road = GetCrossingRoadBits(ti->tile);
		}
	} else if (IsTileType(ti->tile, TileType::Station)) {
		if (IsAnyRoadStop(ti->tile)) {
			if (IsDriveThroughStopTile(ti->tile)) {
				Axis axis = GetDriveThroughStopAxis(ti->tile);
				tram = road = AxisToRoadBits(axis);
			} else {
				tram = road = DiagDirToRoadBits(GetBayRoadStopDir(ti->tile));
			}
		}
	} else if (IsTileType(ti->tile, TileType::TunnelBridge)) {
		road = GetCustomBridgeHeadRoadBits(ti->tile, RoadTramType::Road);
		tram = GetCustomBridgeHeadRoadBits(ti->tile, RoadTramType::Tram);
	} else {
		/* No road here, no catenary to draw */
		return;
	}

	RoadType rt = GetRoadTypeRoad(ti->tile);
	if (rt != INVALID_ROADTYPE && HasRoadCatenaryDrawn(rt)) {
		DrawRoadTypeCatenary(ti, rt, road);
	}

	rt = GetRoadTypeTram(ti->tile);
	if (rt != INVALID_ROADTYPE && HasRoadCatenaryDrawn(rt)) {
		DrawRoadTypeCatenary(ti, rt, tram);
	}
}

/**
 * Draws details on/around the road
 * @param img the sprite to draw
 * @param ti  the tile to draw on
 * @param dx  the offset from the top of the BB of the tile
 * @param dy  the offset from the top of the BB of the tile
 * @param h   the height of the sprite to draw
 * @param transparent  whether the sprite should be transparent (used for roadside trees)
 */
static void DrawRoadDetail(SpriteID img, const TileInfo *ti, int8_t dx, int8_t dy, uint8_t h, bool transparent)
{
	int x = ti->x | dx;
	int y = ti->y | dy;
	int z = ti->z;
	if (ti->tileh != SLOPE_FLAT) z = GetSlopePixelZ(x, y);
	AddSortableSpriteToDraw(img, PAL_NONE, ti->x, ti->y, z, {{dx, dy, 0}, {2, 2, h}, {}}, transparent);
}

/**
 * Draw road underlay and overlay sprites.
 * @param ti TileInfo
 * @param pal The palette to apply to the overlays.
 * @param road_rti Road road type information
 * @param tram_rti Tram road type information
 * @param road_offset Road sprite offset (based on road bits)
 * @param tram_offset Tram sprite offset (based on road bits)
 * @param draw_underlay Whether to draw underlays
 */
void DrawRoadOverlays(const TileInfo *ti, PaletteID pal, const RoadTypeInfo *road_rti, const RoadTypeInfo *tram_rti, uint road_offset, uint tram_offset, bool draw_underlay)
{
	if (draw_underlay) {
		/* Road underlay takes precedence over tram */
		if (road_rti != nullptr) {
			if (road_rti->UsesOverlay()) {
				SpriteID ground = GetCustomRoadSprite(road_rti, ti->tile, RoadSpriteType::Ground);
				DrawGroundSprite(ground + road_offset, pal);
			}
		} else {
			if (tram_rti->UsesOverlay()) {
				SpriteID ground = GetCustomRoadSprite(tram_rti, ti->tile, RoadSpriteType::Ground);
				DrawGroundSprite(ground + tram_offset, pal);
			} else {
				DrawGroundSprite(SPR_TRAMWAY_TRAM + tram_offset, pal);
			}
		}
	}

	/* Draw road overlay */
	if (road_rti != nullptr) {
		if (road_rti->UsesOverlay()) {
			SpriteID ground = GetCustomRoadSprite(road_rti, ti->tile, RoadSpriteType::Overlay);
			if (ground != 0) DrawGroundSprite(ground + road_offset, pal);
		}
	}

	/* Draw tram overlay */
	if (tram_rti != nullptr) {
		if (tram_rti->UsesOverlay()) {
			SpriteID ground = GetCustomRoadSprite(tram_rti, ti->tile, RoadSpriteType::Overlay);
			if (ground != 0) DrawGroundSprite(ground + tram_offset, pal);
		} else if (road_rti != nullptr) {
			DrawGroundSprite(SPR_TRAMWAY_OVERLAY + tram_offset, pal);
		}
	}
}

/**
 * Get ground sprite to draw for a road tile.
 * @param ti TileInof
 * @param roadside Road side type
 * @param rti Road type info
 * @param offset Road sprite offset
 * @param[out] pal Palette to draw.
 * @return The sprite.
 */
static SpriteID GetRoadGroundSprite(const TileInfo *ti, Roadside roadside, const RoadTypeInfo *rti, uint offset, PaletteID *pal, bool snow_or_desert)
{
	/* Draw bare ground sprite if no road or road uses overlay system. */
	if (rti == nullptr || rti->UsesOverlay()) {
		if (DrawRoadAsSnowOrDesert(snow_or_desert, roadside)) {
			return SPR_FLAT_SNOW_DESERT_TILE + SlopeToSpriteOffset(ti->tileh);
		}

		switch (roadside) {
			case Roadside::Barren:
				*pal = PALETTE_TO_BARE_LAND;
			    return SPR_FLAT_GRASS_TILE + SlopeToSpriteOffset(ti->tileh);

			case Roadside::Grass:
			case Roadside::GrassRoadWorks:
				return SPR_FLAT_GRASS_TILE + SlopeToSpriteOffset(ti->tileh);

			default:
				break; // Paved
		}
	}
	/* Draw original road base sprite */
	SpriteID image = SPR_ROAD_Y + offset;
	if (DrawRoadAsSnowOrDesert(snow_or_desert, roadside)) {
		image += NUM_SLOPES;
	} else {
		switch (roadside) {
			case Roadside::Barren:
				*pal = PALETTE_TO_BARE_LAND;
				break;

			case Roadside::Grass:
			case Roadside::GrassRoadWorks:
				break;

			default:
				image -= NUM_SLOPES;
				break; // Paved
		}
	}

	return image;
}

/**
 * Whether normal road tile @p t draws a roadside that takes crosswalks: not snow or desert, which temperate, the only
 * climate the project's sets allow, never draws, and not bare land or grass under an overlay road type.
 */
static bool RoadsideTakesCrosswalks(TileIndex t)
{
	const Roadside roadside = GetRoadside(t);
	if (DrawRoadAsSnowOrDesert(IsOnSnowOrDesert(t), roadside)) return false;
	const RoadType road_rt = GetRoadTypeRoad(t);
	const bool bare_ground = road_rt == INVALID_ROADTYPE || GetRoadTypeInfo(road_rt)->UsesOverlay();
	return !bare_ground || (roadside != Roadside::Barren && roadside != Roadside::Grass && roadside != Roadside::GrassRoadWorks);
}

/**
 * The arms of a T or X junction that GetRoadGroundSprite draws with a paved or grass junction sprite, which takes
 * crosswalks. Any other tile has none.
 */
static RoadBits JunctionGroundArms(TileIndex tile)
{
	RoadBits road{};
	RoadBits tram{};
	const bool is_road_tile = IsNormalRoadTile(tile);
	/* A tile with pieces draws no stock junction, but a lone mixed tile draws the stock T. */
	if (is_road_tile && HasUnstockRoadHalfPieces(tile)) return {};
	if (is_road_tile) {
		road = GetRoadBits(tile, RoadTramType::Road);
		tram = GetRoadBits(tile, RoadTramType::Tram);
	} else if (IsRoadCustomBridgeHeadTile(tile)) {
		road = GetCustomBridgeHeadRoadBits(tile, RoadTramType::Road);
		tram = GetCustomBridgeHeadRoadBits(tile, RoadTramType::Tram);
	} else {
		return {};
	}
	const RoadBits ground = road.Any() ? road : tram;
	if (ground.Count() < 3) return {};
	/* A bridge head always draws on a paved, levelled foundation. */
	if (!is_road_tile) return ground;
	if (!RoadsideTakesCrosswalks(tile)) return {};
	Slope slope = GetTileSlope(tile);
	ApplyFoundationToSlope(GetRoadFoundation(slope, road | tram), slope);
	return slope == SLOPE_FLAT ? ground : RoadBits{};
}

/** How many tiles a junction arm's road is followed to find a motorway, a bridge or tunnel counting as one: a diamond's slip is 7 or 8. */
static constexpr uint MOTORWAY_ARM_TILES = 16;

/** What following a road through plain road stopped on. */
enum class RoadLead : uint8_t {
	Motorway, ///< A motorway tile, a ramp included.
	Junction, ///< A road tile or bridge head with 3 or more road bits, one of them back the way the follow came.
	Other,    ///< Anything else: a dead end, a level crossing, a road stop or depot, the map's edge, or the bound.
};

/** The road bits a road follow reads on @p tile: a plain road tile's, or a road bridge or tunnel head's, both ends of its axis unless customised. */
static RoadBits FollowedRoadBits(TileIndex tile)
{
	if (IsNormalRoadTile(tile)) return GetRoadBits(tile, RoadTramType::Road);
	if (IsTileType(tile, TileType::TunnelBridge)) return GetAnyRoadBits(tile, RoadTramType::Road, true);
	return {};
}

/**
 * Follows the road leaving @p tile toward @p dir through plain road: straights, bends and one-way tiles, with a road
 * bridge or tunnel as one step, for at most @p steps tiles.
 * @param tile The tile to leave.
 * @param dir The way to leave it.
 * @param steps The most tiles to follow.
 * @param jump Whether a road bridge or tunnel head @p tile is left over its span, else onto the tile under its first span.
 * @return The tile it stopped on, and what that tile is.
 */
static std::pair<TileIndex, RoadLead> FollowPlainRoad(TileIndex tile, DiagDirection dir, uint steps = MOTORWAY_ARM_TILES, bool jump = true)
{
	for (uint step = 0; step < steps; step++) {
		const bool into_bridge = (jump || step > 0) && IsTileType(tile, TileType::TunnelBridge) && GetTunnelBridgeTransportType(tile) == TransportType::Road && GetTunnelBridgeDirection(tile) == dir;
		const TileIndex next = into_bridge ? GetOtherTunnelBridgeEnd(tile) : TileBeside(tile, dir);
		if (next == INVALID_TILE) return {next, RoadLead::Other};
		/* A road under a bridge's first span or over a tunnel meets the head from behind, which never connects. */
		if (!into_bridge && IsTileType(next, TileType::TunnelBridge) && GetTunnelBridgeDirection(next) == ReverseDiagDir(dir)) return {next, RoadLead::Other};
		if (IsMotorwayRoadTile(next)) return {next, RoadLead::Motorway};
		RoadBits onward = FollowedRoadBits(next);
		const RoadBits back = DiagDirToRoadBits(ReverseDiagDir(dir));
		if (!onward.Any(back)) return {next, RoadLead::Other};
		if (onward.Count() > 2) return {next, RoadLead::Junction};
		onward.Reset(back);
		if (onward.None()) return {next, RoadLead::Other};
		for (DiagDirection way : {DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW}) {
			if (onward == DiagDirToRoadBits(way)) dir = way;
		}
		tile = next;
	}
	return {INVALID_TILE, RoadLead::Other};
}

/**
 * Whether a junction's @p arm is a motorway arm: its road leads to a motorway or its ramp within MOTORWAY_ARM_TILES, or
 * the junction is a ramp itself (user, 2026-10-29: "we dont need crosswalks on motorway arms"). Only road arms are
 * followed, as AddJunctionsLeadingTo finds only road junctions.
 */
static bool IsMotorwayArm(TileIndex tile, DiagDirection arm, uint steps = MOTORWAY_ARM_TILES)
{
	if (IsMotorwayRoadTile(tile)) return true;
	return FollowedRoadBits(tile).Any(DiagDirToRoadBits(arm)) && FollowPlainRoad(tile, arm, steps).second == RoadLead::Motorway;
}

/** A junction's arms of @p shape but its motorway arms. */
static RoadBits LessMotorwayArms(TileIndex tile, RoadBits shape)
{
	RoadBits arms = shape;
	for (DiagDirection arm : {DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW}) {
		if (arms.Any(DiagDirToRoadBits(arm)) && IsMotorwayArm(tile, arm)) arms.Reset(DiagDirToRoadBits(arm));
	}
	return arms;
}

/** Where a crosswalk round a junction on a diagonal lies on its tile, past the corners beside its arm (DESIGN.md Diagonal roads). */
enum class PieceCrosswalkSpot : uint8_t {
	StraightFar,   ///< A mixed tile's straight at its far edge, past the 45 degree corner: the stock T's crosswalk there.
	StraightJoint, ///< A plain straight across a mixed tile's joint, 4.5 to 7.5 units from the joint, past the 135 degree corner.
	StraightBeyond, ///< A plain straight a mixed tile's piece bends into, 5.625 to 8.625 units from that tile, past the bend.
	PieceBeyond,   ///< The lone piece beyond a mixed tile's piece, 2 to 5 units along from that piece, past the 45 degree corner.
	PieceJoint,    ///< A lone piece across a mixed tile's joint, 4.4 to 7.4 units along from the joint, past the 135 degree corner.
	PieceV,        ///< A V tile's piece or the lone piece across one, 6 to 9 units along from the joint, past the right angle.
};

/** One crosswalk round a junction on a diagonal: the tile's arm it crosses, where it lies, and the piece it crosses. */
struct PieceCrosswalk {
	DiagDirection arm;
	PieceCrosswalkSpot spot;
	Track track; ///< The piece crossed, INVALID_TRACK on a straight.
};

/** Whether @p t is a junction tile drawn as one scene round its joint: a mixed tile that is not lone, or a V tile something carries on across. */
bool IsRoadHalfPieceSceneTile(TileIndex t)
{
	if (!IsTileType(t, TileType::Road) || !IsNormalRoad(t) || !IsRoadHalfPieceJunctionTile(t)) return false;
	if (IsRoadHalfPieceMixedTile(t)) return !IsLoneRoadHalfPieceTile(t);
	const TileIndex beyond = TileBeside(t, GetRoadHalfPieceJoint(t));
	if (beyond == INVALID_TILE) return false;
	return IsRoadHalfPieceTTile(t) || (IsRoadHalfPieceVTile(beyond) && GetRoadHalfPieceJoint(beyond) == ReverseDiagDir(GetRoadHalfPieceJoint(t)));
}

/** The edge of piece @p track other than @p edge. */
static DiagDirection OtherPieceEdge(Track track, DiagDirection edge)
{
	const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER];
	return edges[0] == edge ? edges[1] : edges[0];
}

/** The one piece of @p t, a normal road tile with a single piece and no straight beside it, meeting edge @p side, else INVALID_TRACK. */
static Track LonePieceMeeting(TileIndex t, DiagDirection side)
{
	if (!IsTileType(t, TileType::Road) || !IsNormalRoad(t) || !IsRoadHalfPieceTile(t)) return INVALID_TRACK;
	const TrackBits pieces = GetRoadHalfPieces(t);
	if (!HasExactlyOneBit(pieces) || GetRoadHalfPieceStraight(t) != ROAD_NONE) return INVALID_TRACK;
	const TrackBits meeting = pieces & RoadHalfPiecesMeeting(DiagDirToRoadBits(side));
	return meeting == TRACK_BIT_NONE ? INVALID_TRACK : FindFirstTrack(meeting);
}

/**
 * The edge of plain straight @p tile that a mixed junction tile's piece bends into across (DESIGN.md Diagonal roads), so a
 * crosswalk or a zebra there lies past the bend, else DiagDirection::Invalid. Bent into at both ends, by any piece, none:
 * the stock middle clears both bends, and the art past one bend would cut the other's dashes.
 */
DiagDirection BentStraightCrosswalkArm(TileIndex tile)
{
	const RoadStraightBends bends = GetRoadStraightBends(tile);
	DiagDirection arm = DiagDirection::Invalid;
	for (DiagDirection side : EnumRange(DiagDirection::End)) {
		if (bends[to_underlying(side)] == INVALID_TRACK) continue;
		if (arm != DiagDirection::Invalid) return DiagDirection::Invalid;
		arm = side;
	}
	if (arm == DiagDirection::Invalid) return arm;
	const TileIndex next = TileBeside(tile, arm);
	return IsRoadHalfPieceMixedTile(next) && IsRoadHalfPieceSceneTile(next) ? arm : DiagDirection::Invalid;
}

/** Whether a road tile's ground takes a crosswalk at all: flat, no works, and a roadside that takes them. */
static bool RoadGroundTakesCrosswalks(TileIndex t)
{
	/* A lit junction scene keeps its crosswalks, where its vehicles hold. */
	return RoadsideTakesCrosswalks(t) && GetTileSlope(t) == SLOPE_FLAT && (!IsRoadLightTile(t) || IsRoadHalfPieceSceneTile(t)) && !HasRoadWorks(t);
}

/**
 * The crosswalks @p tile holds round the junctions on a diagonal it is part of (DESIGN.md Diagonal roads): as the
 * junction tile, as the tile across its joint, or as the lone piece beyond a mixed tile's piece. Each lies just past the
 * corners beside its arm, so the scene's arms all take one at the stock T's distance. None on an arm whose road leads to
 * a motorway (IsMotorwayArm), none on a piece that stops open, and none on a tile two junctions would share. With
 * @p by_ground false, the ground's drops (snow, works, slope) are left out, so the layout alone decides.
 */
static std::vector<PieceCrosswalk> PieceCrosswalks(TileIndex tile, bool by_ground = true)
{
	std::vector<PieceCrosswalk> found;
	if (!IsNormalRoadTile(tile)) return found;
	bool near_pieces = HasRoadHalfPieces(tile);
	for (DiagDirection side : EnumRange(DiagDirection::End)) {
		const TileIndex next = TileBeside(tile, side);
		if (next != INVALID_TILE && IsNormalRoadTile(next) && HasRoadHalfPieces(next)) near_pieces = true;
	}
	if (!near_pieces || (by_ground && !RoadGroundTakesCrosswalks(tile))) return found;
	const RoadBits road = GetRoadBits(tile, RoadTramType::Road);
	if (GetRoadBits(tile, RoadTramType::Tram).Any()) return found;
	if (IsRoadHalfPieceSceneTile(tile)) {
		const DiagDirection joint = GetRoadHalfPieceJoint(tile);
		const TrackBits pieces = GetRoadHalfPieces(tile);
		if (IsRoadHalfPieceMixedTile(tile)) {
			found.push_back({ReverseDiagDir(joint), PieceCrosswalkSpot::StraightFar, INVALID_TRACK});
		} else {
			for (Track track : SetTrackBitIterator(pieces)) found.push_back({OtherPieceEdge(track, joint), PieceCrosswalkSpot::PieceV, track});
		}
	} else if (!IsRoadHalfPieceJunctionTile(tile)) {
		std::vector<PieceCrosswalk> across;
		std::vector<PieceCrosswalk> beyond;
		const DiagDirection bent = BentStraightCrosswalkArm(tile);
		for (DiagDirection side : EnumRange(DiagDirection::End)) {
			const TileIndex next = TileBeside(tile, side);
			if (next == INVALID_TILE || !IsRoadHalfPieceSceneTile(next)) continue;
			const DiagDirection back = ReverseDiagDir(side);
			const Track lone = LonePieceMeeting(tile, side);
			if (GetRoadHalfPieceJoint(next) == back) {
				const bool carries_on = lone != INVALID_TRACK && (GetRoadHalfPieces(next) & RoadHalfPiecesOpposite(TrackToTrackBits(lone))) != TRACK_BIT_NONE;
				if (IsRoadHalfPieceMixedTile(next)) {
					if (!HasRoadHalfPieces(tile) && road == AxisToRoadBits(DiagDirToAxis(side))) found.push_back({side, PieceCrosswalkSpot::StraightJoint, INVALID_TRACK});
					if (carries_on) across.push_back({side, PieceCrosswalkSpot::PieceJoint, lone});
				} else if (carries_on) {
					across.push_back({OtherPieceEdge(lone, side), PieceCrosswalkSpot::PieceV, lone});
				}
				continue;
			}
			if (!IsRoadHalfPieceMixedTile(next)) continue;
			if (lone == INVALID_TRACK) {
				if (bent == side) beyond.push_back({side, PieceCrosswalkSpot::StraightBeyond, INVALID_TRACK});
				continue;
			}
			const Track piece = FindFirstTrack(GetRoadHalfPieces(next));
			if (OtherPieceEdge(piece, GetRoadHalfPieceJoint(next)) != back || !RoadHalfPieceContinuesAcross(next, back)) continue;
			beyond.push_back({side, PieceCrosswalkSpot::PieceBeyond, lone});
		}
		/* Across two joints, or beyond two pieces, the crosswalks would overlap; one across a joint wins over one beyond. */
		if (across.size() == 1) found.push_back(across.front());
		const bool straight_across = !found.empty() && found.front().spot == PieceCrosswalkSpot::StraightJoint;
		if (across.empty() && !straight_across && beyond.size() == 1) found.push_back(beyond.front());
	}
	std::erase_if(found, [&](const PieceCrosswalk &crosswalk) {
		const bool on_junction = crosswalk.spot == PieceCrosswalkSpot::StraightFar || (crosswalk.spot == PieceCrosswalkSpot::PieceV && IsRoadHalfPieceJunctionTile(tile));
		/* Off the junction tile the arm's road leads away from the junction, past the crosswalk. */
		DiagDirection away = crosswalk.arm;
		if (crosswalk.spot == PieceCrosswalkSpot::StraightJoint || crosswalk.spot == PieceCrosswalkSpot::StraightBeyond) away = ReverseDiagDir(crosswalk.arm);
		if (crosswalk.spot == PieceCrosswalkSpot::PieceJoint || crosswalk.spot == PieceCrosswalkSpot::PieceBeyond) away = OtherPieceEdge(crosswalk.track, crosswalk.arm);
		/* Off the junction tile the follow starts a step out, so it ends as far from the junction as AddJunctionsLeadingTo looks. */
		const uint motorway_steps = on_junction ? MOTORWAY_ARM_TILES : MOTORWAY_ARM_TILES - 1;
		if (!road.Any(DiagDirToRoadBits(away)) || IsMotorwayArm(tile, on_junction ? crosswalk.arm : away, motorway_steps)) return true;
		/* A piece that stops open there ends before its crosswalk would, and leads nowhere to cross toward. */
		if (crosswalk.track != INVALID_TRACK && HalfPieceEndOpen(tile, away)) return true;
		if (crosswalk.spot != PieceCrosswalkSpot::PieceBeyond && crosswalk.spot != PieceCrosswalkSpot::PieceV) return false;
		/* Its spill is drawn flat on the tile across its arm, so that tile must take one too and lead back across it. */
		const TileIndex spill = TileBeside(tile, crosswalk.arm);
		if (spill == INVALID_TILE || !IsNormalRoadTile(spill) || !RoadGroundTakesCrosswalks(spill)) return true;
		const RoadBits spill_back = DiagDirToRoadBits(ReverseDiagDir(crosswalk.arm));
		return !GetRoadBits(spill, RoadTramType::Road).Any(spill_back) || GetRoadBits(spill, RoadTramType::Tram).Any();
	});
	return found;
}

/**
 * Whether plain straight @p tile holds a crosswalk past the bend on its edge @p arm by its layout (DESIGN.md Diagonal
 * roads). Snow aside, so the stop line stays put as it comes and goes; works on it unbend it a while.
 */
bool HoldsBentStraightCrosswalk(TileIndex tile, DiagDirection arm)
{
	return std::ranges::any_of(PieceCrosswalks(tile, false), [&](const PieceCrosswalk &crosswalk) {
		return crosswalk.spot == PieceCrosswalkSpot::StraightBeyond && crosswalk.arm == arm;
	});
}

RoadBits LayoutPieceCrosswalkArms(TileIndex tile)
{
	RoadBits arms{};
	for (const PieceCrosswalk &crosswalk : PieceCrosswalks(tile, false)) arms |= DiagDirToRoadBits(crosswalk.arm);
	return arms;
}

/** Whether a crosswalk at @p spot reaches past its arm's edge, so the tile across draws that part. */
static bool PieceCrosswalkSpills(PieceCrosswalkSpot spot)
{
	return spot == PieceCrosswalkSpot::PieceBeyond || spot == PieceCrosswalkSpot::PieceV;
}

/** The arms of @p tile that hold a crosswalk round a junction on a diagonal, as PieceCrosswalks gives them. */
static RoadBits PieceCrosswalkArms(TileIndex tile)
{
	RoadBits arms{};
	for (const PieceCrosswalk &crosswalk : PieceCrosswalks(tile)) arms |= DiagDirToRoadBits(crosswalk.arm);
	return arms;
}

/** The arms whose crosswalks the engine draws on a tile: a junction's JunctionGroundArms less its motorway arms, and its PieceCrosswalkArms. */
RoadBits JunctionCrosswalkArms(TileIndex tile)
{
	const RoadBits shape = JunctionGroundArms(tile);
	const RoadBits pieces = PieceCrosswalkArms(tile);
	return shape.None() ? pieces : LessMotorwayArms(tile, shape) | pieces;
}

/**
 * Adds to @p junctions each junction whose JunctionCrosswalkArms can read @p tile: those the roads beside it lead back to
 * through plain road, and the road tiles round a junction on a diagonal that @p tile or a junction found is part of.
 * Read after a write to @p tile, it finds them for the map before the write as well, since the tiles between are
 * unchanged or marked themselves.
 */
void AddJunctionsLeadingTo(TileIndex tile, std::vector<TileIndex> &junctions)
{
	if (tile >= Map::Size()) return;
	/* A junction on a diagonal puts crosswalks on the tiles beside it, and a V tile's depends on the tile across. */
	const auto add_piece_scene = [&junctions](TileIndex middle) {
		for (DiagDirection dir : {DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW}) {
			const TileIndex next = TileBeside(middle, dir);
			if (next != INVALID_TILE) junctions.push_back(next);
		}
	};
	const auto add_lead = [&](TileIndex end, RoadLead lead) {
		if (lead != RoadLead::Junction) return;
		junctions.push_back(end);
		if (IsNormalRoadTile(end) && HasRoadHalfPieces(end)) add_piece_scene(end);
	};
	const bool head = IsTileType(tile, TileType::TunnelBridge) && GetTunnelBridgeTransportType(tile) == TransportType::Road;
	for (DiagDirection dir : {DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW}) {
		const auto [end, lead] = FollowPlainRoad(tile, dir);
		add_lead(end, lead);
		/* The road under a bridge or tunnel head's first span reaches the head from behind and stops there. */
		if (!head || GetTunnelBridgeDirection(tile) != dir) continue;
		const auto [under_end, under_lead] = FollowPlainRoad(tile, dir, MOTORWAY_ARM_TILES, false);
		add_lead(under_end, under_lead);
	}
	/*
	 * The write may have taken up the junction beside a tile that held one: a tile with pieces, or a straight across a
	 * mixed tile's joint, which points at it. Other road tiles hold one only by a tile with pieces beside them.
	 */
	for (DiagDirection dir : {DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW}) {
		const TileIndex next = TileBeside(tile, dir);
		if (next == INVALID_TILE || !IsNormalRoadTile(next)) continue;
		if (HasRoadHalfPieces(next)) {
			junctions.push_back(next);
			add_piece_scene(next);
		} else if (GetRoadBits(next, RoadTramType::Road) == AxisToRoadBits(DiagDirToAxis(dir))) {
			junctions.push_back(next);
		}
	}
}

/**
 * The axis of a road tile a lay-by beside it may taper into: a flat paved straight road, with no lights, road works or
 * street trees on it, which GetRoadGroundSprite draws with a paved straight sprite. Else Axis::Invalid.
 */
Axis LayByLeadAxis(TileIndex tile)
{
	if (!IsNormalRoadTile(tile) || HasRoadWorks(tile)) return Axis::Invalid;
	const RoadBits road = GetRoadBits(tile, RoadTramType::Road);
	if (road != ROAD_X && road != ROAD_Y) return Axis::Invalid;
	const RoadBits tram = GetRoadBits(tile, RoadTramType::Tram);
	if (tram.Any() && tram != road) return Axis::Invalid;
	const Roadside roadside = GetRoadside(tile);
	if (roadside != Roadside::Paved && roadside != Roadside::StreetLights) return Axis::Invalid;
	if (DrawRoadAsSnowOrDesert(IsOnSnowOrDesert(tile), roadside) || GetTileSlope(tile) != SLOPE_FLAT) return Axis::Invalid;
	if (IsRoadLightTile(tile)) return Axis::Invalid;
	return road == ROAD_X ? Axis::X : Axis::Y;
}

/** Height of a road tile's surface at its @p side edge, its foundation included. */
static int CrosswalkEdgeZ(TileIndex tile, DiagDirection side)
{
	if (!IsNormalRoadTile(tile)) return GetTileMaxZ(tile);
	auto [slope, z] = GetTileSlopeZ(tile);
	z += ApplyFoundationToSlope(GetNormalRoadFoundation(tile, slope), slope);
	if (IsInclinedSlope(slope) && GetInclinedSlopeDirection(slope) == side) z++;
	return z;
}

/** Whether a road tile's edge on its @p side meets the tile beside at the same height, so crosswalks there would touch. */
bool CrosswalkEdgeMeets(TileIndex tile, DiagDirection side)
{
	const TileIndex next = TileBeside(tile, side);
	return next != INVALID_TILE && CrosswalkEdgeZ(tile, side) == CrosswalkEdgeZ(next, ReverseDiagDir(side));
}

/**
 * Whether a junction draws the crosswalk on its @p arm, where the tile beside may have one on the same edge. Of two
 * junctions that touch there, a lit one keeps it, else an X over a T, else the north one. A junction leaves the edge
 * to a zebra beside it, whose stripes stay.
 * @param tile The junction.
 * @param shape Its JunctionGroundArms.
 * @param lit Whether it is lit.
 * @param arm The arm, one of its JunctionCrosswalkArms.
 */
static bool DrawsCrosswalk(TileIndex tile, RoadBits shape, bool lit, DiagDirection arm)
{
	/* Without freeform edges a road can run on the map's north rows, with an arm off the map. */
	const TileIndex next = TileBeside(tile, arm);
	if (next == INVALID_TILE) return true;
	const DiagDirection back = ReverseDiagDir(arm);
	const RoadBits next_shape = JunctionGroundArms(next);
	if (next_shape.Any(DiagDirToRoadBits(back)) && !IsMotorwayArm(next, back)) {
		if (!CrosswalkEdgeMeets(tile, arm)) return true;
		const bool next_lit = IsRoadLightTile(next);
		if (lit != next_lit) return lit;
		const bool cross = shape.Count() == 4;
		const bool next_cross = next_shape.Count() == 4;
		if (cross != next_cross) return cross;
		return tile < next;
	}
	if (lit || !IsRoadLightTile(next) || !IsZebraRoadBits(next)) return true;
	/* A tramway alone draws no zebra stripes. */
	if (GetRoadTypeRoad(next) == INVALID_ROADTYPE || !GetAllRoadBits(next).Any(DiagDirToRoadBits(back))) return true;
	return !CrosswalkEdgeMeets(tile, arm);
}

/** The arms of a junction of @p shape whose crosswalks are drawn, its JunctionCrosswalkArms less those another tile draws on the same edge. */
static RoadBits DrawnCrosswalkArms(TileIndex tile, RoadBits shape)
{
	if (shape.None()) return shape;
	const RoadBits arms = LessMotorwayArms(tile, shape);
	const bool lit = IsRoadLightTile(tile);
	RoadBits drawn{};
	for (DiagDirection arm : {DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW}) {
		const RoadBits bit = DiagDirToRoadBits(arm);
		if (arms.Any(bit) && DrawsCrosswalk(tile, shape, lit, arm)) drawn |= bit;
	}
	return drawn;
}

/**
 * Whether a mixed tile draws the crosswalk at its straight's far edge @p arm. Only a stock junction or a zebra can meet
 * it there, and either keeps its own, since neither reads the mixed tile's.
 */
static bool DrawsStraightFarCrosswalk(TileIndex tile, DiagDirection arm)
{
	const TileIndex next = TileBeside(tile, arm);
	if (next == INVALID_TILE || !CrosswalkEdgeMeets(tile, arm)) return true;
	const RoadBits back = DiagDirToRoadBits(ReverseDiagDir(arm));
	const RoadBits next_shape = JunctionGroundArms(next);
	if (next_shape.Any(back)) return !DrawnCrosswalkArms(next, next_shape).Any(back);
	return !IsRoadLightTile(next) || !IsZebraRoadBits(next) || GetRoadTypeRoad(next) == INVALID_ROADTYPE || !GetAllRoadBits(next).Any(back);
}

/**
 * The arms of a tile whose crosswalks are drawn, its JunctionCrosswalkArms less those another tile draws on the same
 * edge. With @p junction_only only those of its own junction, not of a junction beside it.
 */
static RoadBits CrosswalkArmsDrawn(TileIndex tile, bool junction_only)
{
	RoadBits drawn = DrawnCrosswalkArms(tile, JunctionGroundArms(tile));
	for (const PieceCrosswalk &crosswalk : PieceCrosswalks(tile)) {
		const bool straight_far = crosswalk.spot == PieceCrosswalkSpot::StraightFar;
		if (junction_only && !straight_far && (crosswalk.spot != PieceCrosswalkSpot::PieceV || !IsRoadHalfPieceJunctionTile(tile))) continue;
		if (!straight_far || DrawsStraightFarCrosswalk(tile, crosswalk.arm)) drawn |= DiagDirToRoadBits(crosswalk.arm);
	}
	return drawn;
}

RoadBits DrawnCrosswalkArms(TileIndex tile)
{
	return CrosswalkArmsDrawn(tile, false);
}

RoadBits DrawnJunctionCrosswalkArms(TileIndex tile)
{
	return CrosswalkArmsDrawn(tile, true);
}

/**
 * Whether road tile @p tile draws a crosswalk or a zebra, which then takes no one-way arrows: they stay on the tiles
 * either side, clear of the paint (DESIGN.md Diagonal roads).
 */
static bool DrawsCrossing(TileIndex tile)
{
	if (!IsNormalRoadTile(tile)) return false;
	if (IsRoadLightTile(tile) && IsZebraRoadBits(tile)) return true;
	return DrawnCrosswalkArms(tile).Any();
}

/**
 * The straight Y road of each set of road ground sprites: paved then grass, in road_lights.grf's order for crosswalks
 * and zebras, then the old centre's cobbles, whose crosswalks and zebras are in cobbles.grf.
 */
static constexpr std::array<SpriteID, 3> ROAD_GROUNDS{SPR_ROAD_PAVED_STRAIGHT_Y, SPR_ROAD_Y, SPR_COBBLES_GROUND};
static_assert(ROAD_GROUNDS[COBBLES_GROUND_SET] == SPR_COBBLES_GROUND);

/** Which of ROAD_GROUNDS a road ground @p image is from, if any. */
static std::optional<uint> RoadGroundSet(SpriteID image)
{
	for (uint set = 0; set < ROAD_GROUNDS.size(); set++) {
		if (IsInsideBS(image, ROAD_GROUNDS[set], NUM_SLOPES)) return set;
	}
	return std::nullopt;
}

/**
 * The crosswalk on one arm of a junction drawn from ROAD_GROUNDS[@p set]. It comes from road_lights.grf, or from
 * cobbles.grf for the cobbles. Each ground has its own set, since its asphalt has its own grain. A set follows its
 * junction sprites' order from the straight Y road + 2, each junction's arms in DiagDirection order, as
 * tools/roadset/junction_sprites.py cuts them.
 */
static SpriteID JunctionCrosswalkSprite(RoadBits arms, DiagDirection arm, uint set)
{
	static constexpr std::array<uint8_t, 5> FIRST_OF_JUNCTION{0, 4, 7, 10, 13};
	static constexpr uint CROSSWALKS_PER_SET = 16;
	uint rank = 0;
	for (uint before = 0; before < to_underlying(arm); before++) {
		if (arms.Any(DiagDirToRoadBits(static_cast<DiagDirection>(before)))) rank++;
	}
	const SpriteID first = set == COBBLES_GROUND_SET ? SPR_COBBLES_CROSSWALKS : SPR_ROAD_JUNCTION_CROSSWALKS + set * CROSSWALKS_PER_SET;
	return first + FIRST_OF_JUNCTION[GetRoadSpriteOffset(SLOPE_FLAT, arms) - 2] + rank;
}

/** Draws a junction's crosswalks over its ground, in the ground's palette, so a barren roadside's stay the same colours. */
static void DrawJunctionCrosswalks(TileIndex tile, RoadBits shape, uint set, PaletteID pal)
{
	const RoadBits drawn = DrawnCrosswalkArms(tile, shape);
	for (DiagDirection arm : {DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW}) {
		if (drawn.Any(DiagDirToRoadBits(arm))) DrawGroundSprite(JunctionCrosswalkSprite(shape, arm, set), pal);
	}
}

/**
 * Each paved block of diagonal road sprites in road_lights.grf whose asphalt the old centre's cobbles replace, in
 * SPR_COBBLES_DIAGONAL's order (tools/roadset/cobble_sprites.py diagonal_specs): its first paved sprite and its count.
 */
static constexpr std::array<std::pair<SpriteID, uint>, 12> COBBLED_DIAGONAL_BLOCKS = {{
	{SPR_ROAD_HALF_PIECES + 16, 16}, {SPR_ROAD_HALF_PIECE_V + 8, 8},
	{SPR_ROAD_HALF_PIECE_SQUARE + 8, 8}, {SPR_ROAD_JUNCTION_PIECE + 16, 16}, {SPR_ROAD_JUNCTION_MIXED + 32, 32},
	{SPR_ROAD_JUNCTION_V + 16, 16}, {SPR_ROAD_JUNCTION_PIECE_SPREAD + 8, 8}, {SPR_ROAD_HALF_PIECE_OPEN + 40, 40}, {SPR_ROAD_PIECE_CROSSWALKS, 52},
	{SPR_ROAD_BENT_STRAIGHT_CROSSWALKS, 4}, {SPR_ROAD_JUNCTION_OPEN + 176, 176},
}};
static_assert([] {
	uint total = 0;
	for (const auto &[first, count] : COBBLED_DIAGONAL_BLOCKS) total += count;
	return total;
}() == SPR_COBBLES_PIECE_FEATHERS - SPR_COBBLES_DIAGONAL);

/** Paved diagonal road sprite @p paved, or its cobbled one in cobbles.grf when @p cobbled. */
static SpriteID DiagonalRoadSprite(SpriteID paved, bool cobbled)
{
	if (!cobbled) return paved;
	SpriteID sprite = SPR_COBBLES_DIAGONAL;
	for (const auto &[first, count] : COBBLED_DIAGONAL_BLOCKS) {
		if (IsInsideBS(paved, first, count)) return sprite + paved - first;
		sprite += count;
	}
	NOT_REACHED();
}

SpriteID BentStraightCrosswalkSprite(DiagDirection arm, uint set)
{
	if (set == COBBLES_GROUND_SET) return DiagonalRoadSprite(SPR_ROAD_BENT_STRAIGHT_CROSSWALKS + to_underlying(arm), true);
	return SPR_ROAD_BENT_STRAIGHT_CROSSWALKS + set * to_underlying(DiagDirection::End) + to_underlying(arm);
}

/** Whether the paved diagonal road of @p t draws cobbled: a town road inside an old centre, as CobbledRoadGround picks. */
static bool DiagonalRoadCobbled(TileIndex t, bool paved)
{
	if (!paved || !InOldCentre(t)) return false;
	const RoadType road_rt = GetRoadTypeRoad(t);
	if (road_rt == INVALID_ROADTYPE) return false;
	const RoadTypeInfo *road_rti = GetRoadTypeInfo(road_rt);
	return !road_rti->UsesOverlay() && road_rti->label != ROADTYPE_LABEL_MOTORWAY && !IsRoadYardTile(t);
}

/** Sprites a ground holds in SPR_ROAD_PIECE_CROSSWALKS: 4 straights by arm, 8 pieces each across a mixed tile's joint, beyond its piece and on a V, then the pieces' spills. */
static constexpr uint PIECE_CROSSWALKS_A_GROUND = 52;
/** How far a piece's spill sprite lies after its own, past the 24 piece sprites less the 4 straights. */
static constexpr uint PIECE_CROSSWALK_SPILLS = 24;

/**
 * The sprite of @p crosswalk from road_lights.grf on ground set @p set, paved or grass: its straight's arm, or its
 * piece and which of the piece's edges the arm is, as tools/roadset/piece_crosswalks.py draws them.
 */
static SpriteID PieceCrosswalkSprite(const PieceCrosswalk &crosswalk, uint set)
{
	if (crosswalk.spot == PieceCrosswalkSpot::StraightBeyond) return BentStraightCrosswalkSprite(crosswalk.arm, set);
	const SpriteID first = SPR_ROAD_PIECE_CROSSWALKS + set * PIECE_CROSSWALKS_A_GROUND;
	if (crosswalk.spot == PieceCrosswalkSpot::StraightJoint) return first + to_underlying(crosswalk.arm);
	const uint end = ROAD_HALF_PIECE_EDGES[crosswalk.track - TRACK_UPPER][0] == crosswalk.arm ? 0 : 1;
	const uint piece = 2 * (crosswalk.track - TRACK_UPPER) + end;
	switch (crosswalk.spot) {
		case PieceCrosswalkSpot::PieceJoint: return first + 4 + piece;
		case PieceCrosswalkSpot::PieceBeyond: return first + 12 + piece;
		default: return first + 20 + piece;
	}
}

/** Whether @p tile or a road tile beside it has diagonal road pieces. */
static bool RoadHalfPiecesBeside(TileIndex tile)
{
	if (IsNormalRoadTile(tile) && HasRoadHalfPieces(tile)) return true;
	for (DiagDirection side : EnumRange(DiagDirection::End)) {
		const TileIndex next = TileBeside(tile, side);
		if (next != INVALID_TILE && IsNormalRoadTile(next) && HasRoadHalfPieces(next)) return true;
	}
	return false;
}

/**
 * Draws @p tile's crosswalks round junctions on a diagonal, on its ground of set @p set, paved or grass, in palette
 * @p pal, and the parts of its neighbours' that spill across its edges: a piece's crosswalk crosses an edge at 45 degrees.
 * A paved ground draws them @p cobbled on the old centre's cobbles.
 */
static void DrawPieceCrosswalks(TileIndex tile, uint set, PaletteID pal, bool cobbled)
{
	/* A crosswalk lies on or beside a tile with pieces, and only a tile with pieces spills one. */
	if (!RoadHalfPiecesBeside(tile)) return;
	for (DiagDirection side : EnumRange(DiagDirection::End)) {
		const TileIndex next = TileBeside(tile, side);
		/* Only a lone piece or a V's piece spills, so only a tile with pieces sends one. */
		if (next == INVALID_TILE || !IsNormalRoadTile(next) || !HasRoadHalfPieces(next)) continue;
		for (const PieceCrosswalk &crosswalk : PieceCrosswalks(next)) {
			if (crosswalk.arm == ReverseDiagDir(side) && PieceCrosswalkSpills(crosswalk.spot)) DrawGroundSprite(DiagonalRoadSprite(PieceCrosswalkSprite(crosswalk, set) + PIECE_CROSSWALK_SPILLS, cobbled), pal);
		}
	}
	for (const PieceCrosswalk &crosswalk : PieceCrosswalks(tile)) {
		if (crosswalk.spot != PieceCrosswalkSpot::StraightFar) {
			DrawGroundSprite(DiagonalRoadSprite(PieceCrosswalkSprite(crosswalk, set), cobbled), pal);
			continue;
		}
		if (!DrawsStraightFarCrosswalk(tile, crosswalk.arm)) continue;
		DrawGroundSprite(JunctionCrosswalkSprite(GetRoadBits(tile, RoadTramType::Road), crosswalk.arm, cobbled ? COBBLES_GROUND_SET : set), pal);
	}
}

#include "table/road_piece_strips.h"

/** Joined caps per pair and end of its first piece: both open, then only the first, then only the second, per drawing of the other (_road_pair_cap_partners). */
static constexpr uint PAIR_CAP_KINDS = 1 + 2 * PAIR_CAP_PARTNER_DRAWINGS;
static constexpr uint PAIR_CAP_SCENES = 4 * PAIR_CAP_KINDS;
static_assert(std::size(_road_pair_cap_lampless) == PAIR_CAP_SCENES);

/**
 * The joined cap of pair tile @p t, where a carriageway ends open and the asphalt joins across the median to the other
 * (DESIGN.md Diagonal roads): its index in a roadside's cap scenes, or NO_PAIR_CAP. Both carriageways end open
 * there, or one does and the other is open at neither end, running on or a fallback, then by whether that other spreads
 * at its far end into a straight or a V, which the cap's median follows. A Z tile, each carriageway open at the other
 * end, gets none. A tile holds one at most, since each open end runs on at its other end.
 */
uint PairCapIndex(TileIndex t)
{
	if (!IsRoadHalfPiecePairTile(t) || IsLoneRoadHalfPiecePairTile(t)) return NO_PAIR_CAP;
	/* No vehicle turns across a motorway's median, so a motorway pair's open end stays a dead end with no cap. */
	if (IsMotorwayRoadType(GetRoadTypeRoad(t))) return NO_PAIR_CAP;
	const bool upper_lower = HasBit(GetRoadHalfPieces(t), TRACK_UPPER);
	const Track first = upper_lower ? TRACK_UPPER : TRACK_LEFT;
	const Track second = upper_lower ? TRACK_LOWER : TRACK_RIGHT;
	const std::array<RoadPieceEnd, 2> first_ends = GetRoadPieceEnds(t, first);
	const std::array<RoadPieceEnd, 2> second_ends = GetRoadPieceEnds(t, second);
	auto open_nowhere = [](const std::array<RoadPieceEnd, 2> &ends) {
		return ends[0] != RoadPieceEnd::Open && ends[1] != RoadPieceEnd::Open;
	};
	/* After both, the first open then the second, each per drawing of the other carriageway, by its end at the cap. */
	auto one_sided = [](uint open_kind, const std::array<RoadPieceEnd, 2> &ends, uint near) -> uint {
		const uint drawing = _road_pair_cap_partners[to_underlying(ends[0])][to_underlying(ends[1])][near];
		return drawing == UINT8_MAX ? NO_PAIR_CAP : 1 + (open_kind - 1) * PAIR_CAP_PARTNER_DRAWINGS + drawing;
	};
	for (uint end = 0; end < 2; end++) {
		/* The second piece's end sharing a corner with the first's: the same on an upper and lower pair. */
		const uint second_end = upper_lower ? end : 1 - end;
		const bool first_open = first_ends[end] == RoadPieceEnd::Open;
		const bool second_open = second_ends[second_end] == RoadPieceEnd::Open;
		uint kind;
		if (first_open && second_open) {
			kind = 0;
		} else if (first_open && open_nowhere(second_ends)) {
			kind = one_sided(1, second_ends, second_end);
		} else if (second_open && open_nowhere(first_ends)) {
			kind = one_sided(2, first_ends, end);
		} else {
			continue;
		}
		if (kind == NO_PAIR_CAP) continue;
		return ((upper_lower ? 0 : 2) + end) * PAIR_CAP_KINDS + kind;
	}
	return NO_PAIR_CAP;
}

/**
 * The carriageway that the one-sided joined cap @p cap (PairCapIndex) ends. The cap's scene draws it whole as a U-turn
 * round the median's nose, so the tile leaves out its piece, strip and asphalt band (DESIGN.md Diagonal roads).
 * INVALID_TRACK for no cap or a cap on both.
 */
static Track PairCapOpenTrack(uint cap)
{
	if (cap == NO_PAIR_CAP) return INVALID_TRACK;
	const uint kind = cap % PAIR_CAP_KINDS;
	if (kind == 0) return INVALID_TRACK;
	const bool upper_lower = cap / PAIR_CAP_KINDS < 2;
	const bool first_open = kind <= PAIR_CAP_PARTNER_DRAWINGS;
	if (upper_lower) return first_open ? TRACK_UPPER : TRACK_LOWER;
	return first_open ? TRACK_LEFT : TRACK_RIGHT;
}

/**
 * Whether a vehicle reaching edge @p edge of pair tile @p t turns across the median onto the other carriageway: the
 * piece meeting the edge ends open there under the tile's joined cap (DESIGN.md Diagonal roads). The cap drawing, the
 * path finder and the vehicle all follow it, so the drawn cap, the plan and the turn agree.
 */
bool RoadHalfPiecePairTurnsAt(TileIndex t, DiagDirection edge)
{
	if (PairCapIndex(t) == NO_PAIR_CAP) return false;
	const TrackBits meeting = GetRoadHalfPieces(t) & RoadHalfPiecesMeeting(DiagDirToRoadBits(edge));
	if (meeting == TRACK_BIT_NONE) return false;
	const Track track = FindFirstTrack(meeting);
	/* A pair piece is open at one end at most, so its open end is the capped one. */
	return GetRoadPieceEnds(t, track)[ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER][0] == edge ? 0 : 1] == RoadPieceEnd::Open;
}

/** A dual carriageway's one street lamp, in the middle of its median. Its road bits read as a crossroads, which stands no lamp. */
static const DrawRoadTileStruct _road_pair_median_lamp[] = {{0x57E, 8, 8}, {0, 0, 0}};
/** A lone pair's lamp, on its median clear of the two stock corners' road, for an upper and lower pair, then a left and right one. */
static const DrawRoadTileStruct _road_lone_pair_lamp_upper_lower[] = {{0x57E, 3, 13}, {0, 0, 0}};
static const DrawRoadTileStruct _road_lone_pair_lamp_left_right[] = {{0x57E, 13, 13}, {0, 0, 0}};
static const DrawRoadTileStruct _road_no_details[] = {{0, 0, 0}};
/**
 * A single piece's street lamp, then its trees, by track from TRACK_UPPER: the stock corner's moved onto the paved
 * roadside's pavement strip clear of every end the piece can draw (PIECE_LAMPS in tools/roadset/bend_seams.py).
 */
static const DrawRoadTileStruct _road_piece_lamps[4][2] = {
	{{0x57F, 8, 9}, {0, 0, 0}}, {{0x57E, 8, 6}, {0, 0, 0}}, {{0x57F, 5, 8}, {0, 0, 0}}, {{0x57E, 6, 4}, {0, 0, 0}},
};
static const DrawRoadTileStruct _road_piece_trees[4][4] = {
	{{0x1212, 10, 2}, {0x1212, 7, 8}, {0x1212, 1, 11}, {0, 0, 0}},
	{{0x1212, 10, 2}, {0x1212, 4, 6}, {0x1212, 2, 10}, {0, 0, 0}},
	{{0x1212, 2, 2}, {0x1212, 3, 5}, {0x1212, 10, 10}, {0, 0, 0}},
	{{0x1212, 2, 2}, {0x1212, 6, 4}, {0x1212, 10, 10}, {0, 0, 0}},
};
/**
 * A junction tile's lamp, then its trees: those of its two roads still on the strip, so each road's row carries on across
 * it as on a stock T tile. A mixed tile's by its piece from TRACK_UPPER and the piece's end at the joint, a V tile's by
 * its joint (JUNCTION_MIXED_LAMPS and the rest in tools/roadset/bend_seams.py).
 */
static const DrawRoadTileStruct _road_junction_mixed_lamps[4][2][2] = {
	{{{0x57F, 8, 14}, {0, 0, 0}}, {{0x57E, 14, 8}, {0, 0, 0}}}, {{{0x57F, 1, 8}, {0, 0, 0}}, {{0x57E, 8, 1}, {0, 0, 0}}},
	{{{0x57F, 8, 14}, {0, 0, 0}}, {{0x57F, 1, 8}, {0, 0, 0}}}, {{{0x57E, 8, 1}, {0, 0, 0}}, {{0x57E, 14, 8}, {0, 0, 0}}},
};
static const DrawRoadTileStruct _road_junction_mixed_trees[4][2][4] = {
	{{{0x1212, 2, 12}, {0x1212, 10, 12}, {0, 0, 0}}, {{0x1212, 12, 2}, {0x1212, 12, 10}, {0, 0, 0}}},
	{{{0x1212, 0, 2}, {0x1212, 0, 10}, {0, 0, 0}}, {{0x1212, 2, 0}, {0x1212, 10, 0}, {0, 0, 0}}},
	{{{0x1212, 2, 12}, {0x1212, 10, 12}, {0, 0, 0}}, {{0x1212, 0, 2}, {0x1212, 0, 10}, {0, 0, 0}}},
	{{{0x1212, 2, 0}, {0x1212, 10, 0}, {0, 0, 0}}, {{0x1212, 12, 2}, {0x1212, 12, 10}, {0, 0, 0}}},
};
static const DrawRoadTileStruct _road_junction_v_lamps[4][2] = {
	{{0x57F, 8, 9}, {0, 0, 0}}, {{0x57E, 8, 6}, {0, 0, 0}}, {{0x57F, 5, 8}, {0, 0, 0}}, {{0x57F, 8, 9}, {0, 0, 0}},
};
static const DrawRoadTileStruct _road_junction_v_trees[4][4] = {
	{{0x1212, 10, 2}, {0x1212, 7, 8}, {0x1212, 10, 10}, {0, 0, 0}},
	{{0x1212, 10, 2}, {0x1212, 2, 2}, {0x1212, 6, 4}, {0, 0, 0}},
	{{0x1212, 4, 6}, {0x1212, 2, 10}, {0x1212, 2, 2}, {0, 0, 0}},
	{{0x1212, 7, 8}, {0x1212, 1, 11}, {0x1212, 10, 10}, {0, 0, 0}},
};

/** Where the street lights or trees of @p roadside stand on @p tile, whose road and tram bits are @p all. */
static const DrawRoadTileStruct *RoadDetailLayout(TileIndex tile, Roadside roadside, RoadBits all)
{
	if (IsTileType(tile, TileType::Road) && IsRoadHalfPieceJunctionTile(tile) && !IsLoneRoadHalfPieceTile(tile)) {
		if (roadside != Roadside::StreetLights && roadside != Roadside::Trees) return _road_no_details;
		const bool lamps = roadside == Roadside::StreetLights;
		const DiagDirection joint = GetRoadHalfPieceJoint(tile);
		if (!IsRoadHalfPieceMixedTile(tile)) return lamps ? _road_junction_v_lamps[to_underlying(joint)] : _road_junction_v_trees[to_underlying(joint)];
		const Track track = FindFirstTrack(GetRoadHalfPieces(tile));
		const uint joint_end = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER][0] == joint ? 0 : 1;
		return lamps ? _road_junction_mixed_lamps[track - TRACK_UPPER][joint_end] : _road_junction_mixed_trees[track - TRACK_UPPER][joint_end];
	}
	if (IsTileType(tile, TileType::Road) && IsRoadHalfPieceTile(tile) && HasExactlyOneBit(GetRoadHalfPieces(tile)) && !IsLoneRoadHalfPieceTile(tile)) {
		const uint index = FindFirstTrack(GetRoadHalfPieces(tile)) - TRACK_UPPER;
		if (roadside == Roadside::StreetLights) return _road_piece_lamps[index];
		return roadside == Roadside::Trees ? _road_piece_trees[index] : _road_no_details;
	}
	if (IsTileType(tile, TileType::Road) && IsRoadHalfPiecePairTile(tile)) {
		if (roadside != Roadside::StreetLights) return _road_no_details;
		if (const uint cap = PairCapIndex(tile); cap != NO_PAIR_CAP) {
			if (_road_pair_cap_lampless[cap]) return _road_no_details;
			return _road_pair_cap_lamps[cap / PAIR_CAP_KINDS];
		}
		if (!IsLoneRoadHalfPiecePairTile(tile)) return _road_pair_median_lamp;
		return HasBit(GetRoadHalfPieces(tile), TRACK_UPPER) ? _road_lone_pair_lamp_upper_lower : _road_lone_pair_lamp_left_right;
	}
	return _road_display_table[to_underlying(roadside)][all.base()];
}

/** A tile with no bent halves, for tiles that are not a plain straight. */
static constexpr RoadStraightBends NO_STRAIGHT_BENDS = {INVALID_TRACK, INVALID_TRACK, INVALID_TRACK, INVALID_TRACK};

/** The edges of a straight whose halves take a bend. */
static DiagDirections StraightBentSides(const RoadStraightBends &bends)
{
	DiagDirections sides;
	for (DiagDirection edge : EnumRange(DiagDirection::End)) {
		if (bends[to_underlying(edge)] != INVALID_TRACK) sides.Set(edge);
	}
	return sides;
}

/**
 * Whether spot @p x, @p y of a straight lies in a half that takes a bend, where the road can cross it. Lamps on a
 * straight stand on its middle line, so only its trees ever do.
 */
static bool InStraightBentHalf(const RoadStraightBends &bends, int x, int y)
{
	constexpr int middle = TILE_SIZE / 2;
	if (bends[to_underlying(DiagDirection::NE)] != INVALID_TRACK && x < middle) return true;
	if (bends[to_underlying(DiagDirection::SW)] != INVALID_TRACK && x > middle) return true;
	if (bends[to_underlying(DiagDirection::NW)] != INVALID_TRACK && y < middle) return true;
	return bends[to_underlying(DiagDirection::SE)] != INVALID_TRACK && y > middle;
}

/**
 * Draw the street lights or trees beside a road, leaving out those in a bent half of a straight.
 * @param ti The tile.
 * @param road Its road bits.
 * @param tram Its tram bits.
 * @param roadside Its roadside.
 * @param bends Its bent halves.
 */
static void DrawRoadDetails(const TileInfo *ti, RoadBits road, RoadBits tram, Roadside roadside, const RoadStraightBends &bends)
{
	/* Return if full detail is disabled, or we are zoomed fully out. */
	if (!_display_opt.Test(DisplayOption::FullDetail) || _cur_dpi->zoom > ZoomLevel::Detail) return;

	/* Do not draw details (street lights, trees) under low bridge */
	if (IsBridgeAbove(ti->tile) && (roadside == Roadside::Trees || roadside == Roadside::StreetLights)) {
		int height = GetBridgeHeight(GetNorthernBridgeEnd(ti->tile));
		int minz = GetTileMaxZ(ti->tile) + 2;

		if (roadside == Roadside::Trees) minz++;

		if (height < minz) return;
	}

	/* If there are no road bits, return, as there is nothing left to do */
	if (HasAtMostOneBit(road)) return;

	/* Do not draw details when invisible. */
	if (roadside == Roadside::Trees && IsInvisibilitySet(TransparencyOption::Trees)) return;
	if (roadside == Roadside::StreetLights && IsInvisibilitySet(TransparencyOption::Houses)) return;

	/* Check whether details should be transparent. */
	bool is_transparent = false;
	if (roadside == Roadside::Trees && IsTransparencySet(TransparencyOption::Trees)) {
		is_transparent = true;
	}
	if (roadside == Roadside::StreetLights && IsTransparencySet(TransparencyOption::Houses)) {
		is_transparent = true;
	}

	/* Draw extra details. */
	for (const DrawRoadTileStruct *drts = RoadDetailLayout(ti->tile, roadside, road | tram); drts->image != 0; drts++) {
		if (InStraightBentHalf(bends, drts->subcoord_x, drts->subcoord_y)) continue;
		if (RoadDetailGivesWayToPost(ti->tile, drts->subcoord_x, drts->subcoord_y)) continue;
		DrawRoadDetail(drts->image, ti, drts->subcoord_x, drts->subcoord_y, 0x10, is_transparent);
	}
}

/** Whether diagonal road pieces on a tile of @p roadside draw the paved sprites, else the grass ones. */
static bool HalfPiecesPaved(Roadside roadside, bool snow_or_desert)
{
	return !DrawRoadAsSnowOrDesert(snow_or_desert, roadside) && roadside != Roadside::Grass && roadside != Roadside::Barren;
}

/**
 * The mixed junction tile across edge @p side of @p t whose joint is that edge and whose straight carries on into
 * @p t, as a plain straight meets it, else nullopt.
 */
static std::optional<TileIndex> MixedJunctionAcross(TileIndex t, DiagDirection side)
{
	const TileIndex beyond = TileAddByDiagDir(t, side);
	if (!IsValidTile(beyond) || !IsRoadHalfPieceMixedTile(beyond) || IsLoneRoadHalfPieceTile(beyond)) return std::nullopt;
	if (GetRoadHalfPieceJoint(beyond) != ReverseDiagDir(side)) return std::nullopt;
	return beyond;
}

/**
 * Mark in @p detail_halves plain straight @p t's half at each mixed junction across its ends (DESIGN.md Diagonal roads,
 * Junctions), whose cut the junction casts onto it, so no tree stands on it.
 */
static void MarkRoadStraightJunctionHalves(TileIndex t, RoadBits road, RoadStraightBends &detail_halves)
{
	const DiagDirection first = road == ROAD_X ? DiagDirection::NE : DiagDirection::SE;
	for (DiagDirection edge : {first, ReverseDiagDir(first)}) {
		const std::optional<TileIndex> junction = MixedJunctionAcross(t, edge);
		if (junction.has_value()) detail_halves[to_underlying(edge)] = FindFirstTrack(GetRoadHalfPieces(*junction));
	}
}

/**
 * The ground a road ground @p image on @p tile is drawn with: the old centre's cobbles for the paved town road inside an
 * old centre (DESIGN.md Old centre cobbles) with no road type ground drawn over it, else @p image. Motorways and yards
 * keep @p image. On a tile with diagonal pieces it is the stock road under a lone piece, a pair or a mixed tile's
 * straight, whose pieces take their own cobbled sprites (DiagonalRoadSprite).
 */
SpriteID CobbledRoadGround(TileIndex tile, SpriteID image, const RoadTypeInfo *road_rti)
{
	if (!IsInsideBS(image, SPR_ROAD_PAVED_STRAIGHT_Y, NUM_SLOPES)) return image;
	if (road_rti == nullptr || road_rti->UsesOverlay() || road_rti->label == ROADTYPE_LABEL_MOTORWAY) return image;
	if (IsRoadYardTile(tile)) return image;
	if (!InOldCentre(tile)) return image;
	return image + SPR_COBBLES_GROUND - SPR_ROAD_PAVED_STRAIGHT_Y;
}

/**
 * The axis the cobbles' arc rows follow across the tile centre, where the arms meet, for road bits @p road: a
 * straight's or dead end's own, a T's through road, else X. Mirrors middle_axis in tools/roadset/cobble_sprites.py.
 */
static Axis CobbleMiddleAxis(RoadBits road)
{
	const bool y_through = road.All(ROAD_Y) && !road.All(ROAD_X);
	return y_through || !road.Any(ROAD_X) ? Axis::Y : Axis::X;
}

/**
 * Draws asphalt breaking up into the cobbles on each of @p arms of a road with bits @p road drawn with the cobbled
 * @p ground that leads out of the old centre, so the cobbles fade into the asphalt beyond. Nothing for any other ground.
 */
static void DrawCobbleBordersAt(const TileInfo *ti, SpriteID ground, RoadBits road, RoadBits arms, int z, const SubSprite *clip)
{
	if (!IsInsideBS(ground, SPR_COBBLES_GROUND, NUM_SLOPES)) return;
	const Axis middle = CobbleMiddleAxis(road);
	for (DiagDirection arm : {DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW}) {
		if (!arms.Any(DiagDirToRoadBits(arm))) continue;
		const TileIndex next = TileBeside(ti->tile, arm);
		if (next != INVALID_TILE && InOldCentre(next)) continue;
		if (ti->tileh == SLOPE_FLAT) {
			/* An arm across the centre's arc rows, as a T's lone arm, has its own patches cut to the setts there. */
			const uint side = DiagDirToAxis(arm) != middle ? 4 : 0;
			DrawGroundSpriteAt(SPR_COBBLES_BORDER + side + to_underlying(arm), PAL_NONE, 0, 0, z, clip);
			continue;
		}
		const DiagDirection raised = GetInclinedSlopeDirection(ti->tileh);
		DrawGroundSpriteAt(SPR_COBBLES_BORDER + 8 + 2 * to_underlying(raised) + (arm == raised ? 0 : 1), PAL_NONE, 0, 0, z, clip);
	}
}

void DrawCobbleBorders(const TileInfo *ti, SpriteID ground, RoadBits road, RoadBits arms)
{
	DrawCobbleBordersAt(ti, ground, road, arms, 0, nullptr);
}

static void DrawRoadHalfPieceArrow(const TileInfo *ti);

/**
 * Draw ground sprite and road pieces
 * @param ti TileInfo
 */
void DrawRoadBits(TileInfo *ti, RoadBits road, RoadBits tram, Roadside roadside, bool snow_or_desert, bool draw_catenary)
{
	const bool is_road_tile = IsTileType(ti->tile, TileType::Road);

	RoadType road_rt = GetRoadTypeRoad(ti->tile);
	RoadType tram_rt = GetRoadTypeTram(ti->tile);
	const RoadTypeInfo *road_rti = road_rt == INVALID_ROADTYPE ? nullptr : GetRoadTypeInfo(road_rt);
	const RoadTypeInfo *tram_rti = tram_rt == INVALID_ROADTYPE ? nullptr : GetRoadTypeInfo(tram_rt);

	if (ti->tileh != SLOPE_FLAT) {
		DrawFoundation(ti, !is_road_tile ? Foundation::Leveled : GetRoadFoundation(ti->tileh, road | tram));
		/* DrawFoundation() is_road_tile ti. */
	}

	if ((is_road_tile || IsRoadWaypointTile(ti->tile)) && IsMotorwayRoadType(road_rt) && DrawMotorwayTile(ti, snow_or_desert)) {
		DrawRoadCasts(ti, RoadCastPhase::Marks);
		return;
	}
	if (is_road_tile && !IsMotorwayRoadType(road_rt) && DrawMotorwayPeelRoad(ti, snow_or_desert)) {
		DrawLayByLeads(ti, road);
		DrawRoadCasts(ti, RoadCastPhase::Marks);
		if (HasRoadWorks(ti->tile)) {
			DrawGroundSprite(road.Any(ROAD_X) ? SPR_EXCAVATION_X : SPR_EXCAVATION_Y, PAL_NONE);
			return;
		}
		if (draw_catenary) DrawRoadCatenary(ti);
		return;
	}

	/* Determine sprite offsets */
	uint road_offset = GetRoadSpriteOffset(ti->tileh, road);
	uint tram_offset = GetRoadSpriteOffset(ti->tileh, tram);

	/* Draw baseset underlay */
	PaletteID pal = PAL_NONE;
	const SpriteID image_paved = GetRoadGroundSprite(ti, roadside, road_rti, road == ROAD_NONE ? tram_offset : road_offset, &pal, snow_or_desert);
	const SpriteID image = CobbledRoadGround(ti->tile, image_paved, road_rti);
	DrawGroundSprite(image, pal);
	const bool cobbled = IsInsideBS(image, SPR_COBBLES_GROUND, NUM_SLOPES);
	/* Only a flat plain straight of road alone takes a bend, so other tiles skip the neighbour reads. */
	const bool plain_straight = is_road_tile && ti->tileh == SLOPE_FLAT && (road == ROAD_X || road == ROAD_Y) && tram == ROAD_NONE;
	const RoadStraightBends bends = plain_straight ? GetRoadStraightBends(ti->tile) : NO_STRAIGHT_BENDS;
	const RoadBits ground = road.Any() ? road : tram;
	/* Under a bent half the arm's own border shows only past the half, which brings its own asphalt patches. A junction
	 * half has none, so its arm's border goes over it. */
	RoadBits junction_arms = ROAD_NONE;
	if (plain_straight && cobbled) {
		for (DiagDirection edge : EnumRange(DiagDirection::End)) {
			if (MixedJunctionAcross(ti->tile, edge).has_value()) junction_arms.Set(DiagDirToRoadBits(edge));
		}
	}
	RoadBits plain_arms = ground;
	DrawCobbleBorders(ti, image, ground, plain_arms.Reset(junction_arms));
	/* A paved roadside's own pavement covers its corners, but a bend's cast lays grass past its bent strip, where a pair
	 * partner's strip can cross. */
	if (!HalfPiecesPaved(roadside, snow_or_desert)) {
		DrawRoadCasts(ti, RoadCastPhase::Ground);
	} else if (const DiagDirections bent = StraightBentSides(bends); bent.Any()) {
		DrawRoadCasts(ti, RoadCastPhase::Ground, TRACK_BIT_NONE, bent);
	}
	RoadStraightBends detail_halves = bends;
	DrawRoadCasts(ti, RoadCastPhase::Road);
	if (plain_straight) MarkRoadStraightJunctionHalves(ti->tile, road, detail_halves);
	DrawCobbleBorders(ti, image, ground, junction_arms);
	/* A tramway alone takes no sign, since no truck drives it. A bent half carries its piece across at 45 degrees. */
	const RoadBits truck_signs = OldCentreTruckSignArms(ti->tile, cobbled, ground & road);
	const bool lit_tile = is_road_tile && IsRoadLightTile(ti->tile);
	if (!lit_tile) DrawOldCentreTruckSigns(ti, truck_signs, bends);
	const std::optional<uint> ground_set = RoadGroundSet(image);
	/* Offsets 2 to 6 are the T and X junctions. Of the tiles with pieces only a lone mixed tile draws one, the stock T. */
	const bool piece_tile = is_road_tile && HasUnstockRoadHalfPieces(ti->tile);
	const bool junction = ground_set.has_value() && IsInsideMM(image - ROAD_GROUNDS[*ground_set], 2, 7) && !piece_tile;
	dbg_assert(JunctionGroundArms(ti->tile) == (junction ? ground : RoadBits{}));
	if (junction) DrawJunctionCrosswalks(ti->tile, ground, *ground_set, pal);
	/* A straight across a junction on a diagonal takes its crosswalk on the ground under it. */
	if (is_road_tile && ground_set.has_value()) DrawPieceCrosswalks(ti->tile, cobbled ? 0 : *ground_set, pal, cobbled);

	DrawRoadOverlays(ti, pal, road_rti, tram_rti, road_offset, tram_offset);
	/* A ground of no set, under an overlay road type or in snow, takes the paved road's zebra. */
	if (is_road_tile) DrawRoadLightGround(ti, ground_set.value_or(0));
	if (is_road_tile) {
		dbg_assert(LayByLeadAxis(ti->tile) == Axis::Invalid || image == SPR_ROAD_PAVED_STRAIGHT_X || image == SPR_ROAD_PAVED_STRAIGHT_Y ||
				image == SPR_COBBLES_GROUND || image == SPR_COBBLES_GROUND + 1);
		DrawLayByLeads(ti, road);
	}

	/* Draw one way */
	if (road_rti != nullptr) {
		DisallowedRoadDirections drd{};
		if (is_road_tile) {
			drd = GetDisallowedRoadDirections(ti->tile);
		} else if (IsTileType(ti->tile, TileType::TunnelBridge)) {
			drd = GetBridgeDisallowedRoadDirections(ti->tile);
		}
		if (drd.Any() && (!IsMotorwayRoadType(road_rt) || DrawsMotorwayArrow(ti->tile, road == ROAD_X ? Axis::X : Axis::Y)) && !DrawsCrossing(ti->tile)) {
			OneWayRise rise = OneWayRise::Level;
			if ((ti->tileh == SLOPE_NE) || (ti->tileh == SLOPE_NW)) {
				rise = OneWayRise::North;
			} else if ((ti->tileh == SLOPE_SE) || (ti->tileh == SLOPE_SW)) {
				rise = OneWayRise::South;
			}
			const SpriteID oneway = GetOneWaySprite(road_rti, ti->tile, road == ROAD_X ? Axis::X : Axis::Y, rise, drd);
			DrawGroundSpriteAt(oneway, PAL_NONE, 8, 8, GetPartialPixelZ(8, 8, ti->tileh));
		}
	}
	/* A lone piece's arrow goes where a straight's does, under the casts' marks. */
	if (is_road_tile && IsRoadHalfPieceTile(ti->tile)) DrawRoadHalfPieceArrow(ti);
	DrawRoadCasts(ti, RoadCastPhase::Marks);

	if (is_road_tile && HasRoadWorks(ti->tile)) {
		/* Road works */
		DrawGroundSprite((road | tram).Any(ROAD_X) ? SPR_EXCAVATION_X : SPR_EXCAVATION_Y, PAL_NONE);
		return;
	}

	if (draw_catenary) {
		/* Draw road, tram catenary */
		DrawRoadCatenary(ti);
	}

	/* The lights stand on the kerb corners in place of street lights or trees. */
	if (lit_tile) {
		const RoadBits plated = DrawRoadLights(ti, truck_signs);
		DrawOldCentreTruckSigns(ti, truck_signs & ~plated, bends);
		return;
	}

	if (is_road_tile) DrawRoadLightHeldPosts(ti);
	DrawRoadDetails(ti, road, tram, roadside, detail_halves);
}

/** Spots of the street lamps DrawRoadBits stands on @p tile, so the night lights put a glow at each. */
uint StreetLampSpots(TileIndex tile, NightSpots &spots)
{
	if (!IsNormalRoadTile(tile) || GetRoadside(tile) != Roadside::StreetLights || HasRoadWorks(tile) || IsMotorwayRoadTile(tile)) return 0;
	/* Light posts stand in place of the lamps. */
	if (IsRoadLightTile(tile)) return 0;
	if (IsBridgeAbove(tile) && GetBridgeHeight(GetNorthernBridgeEnd(tile)) < GetTileMaxZ(tile) + 2) return 0;
	const RoadBits road = GetRoadBits(tile, RoadTramType::Road);
	if (HasAtMostOneBit(road)) return 0;
	const RoadBits all = road | GetRoadBits(tile, RoadTramType::Tram);
	uint count = 0;
	for (const DrawRoadTileStruct *drts = RoadDetailLayout(tile, Roadside::StreetLights, all); drts->image != 0 && count < spots.size(); drts++) {
		if (RoadDetailGivesWayToPost(tile, drts->subcoord_x, drts->subcoord_y)) continue;
		spots[count++] = {static_cast<int8_t>(drts->subcoord_x), static_cast<int8_t>(drts->subcoord_y), drts->image};
	}
	return count;
}


/** The road sprite of strip @p strip (RoadPieceStrip) on a @p paved or grass roadside. */
static SpriteID RoadPieceSprite(uint strip, bool paved)
{
	const RoadPieceStripSprite &sprite = _road_piece_strip_sprites[strip];
	return _road_piece_families[sprite.family] + (paved ? _road_piece_family_sprites[sprite.family] : 0) + sprite.place;
}

/**
 * Whether a piece across edge @p side of @p t meets that edge and draws diagonal to it, so a piece of @p t ending there
 * meets it diagonal too. A lone piece or pair draws stock corners, which meet a square end's taper.
 */
static bool HalfPieceDiagonalAcross(TileIndex t, DiagDirection side)
{
	const TileIndex across = TileAddByDiagDir(t, side);
	if (!IsValidTile(across) || !IsRoadHalfPieceTile(across) || IsLoneRoadHalfPieceTile(across) || IsLoneRoadHalfPiecePairTile(across)) return false;
	return (GetRoadHalfPieces(across) & RoadHalfPiecesMeeting(DiagDirToRoadBits(ReverseDiagDir(side)))) != TRACK_BIT_NONE;
}

/**
 * Whether no road or tram on the tile across edge @p side of @p t meets that edge, so a run stopping there ends open,
 * square across its heading and clear of the tile across (DESIGN.md Diagonal roads). Without @p trams only road
 * counts, which is what a road vehicle can drive on.
 */
static bool HalfPieceEndOpen(TileIndex t, DiagDirection side, bool trams)
{
	const TileIndex across = TileAddByDiagDir(t, side);
	if (!IsValidTile(across)) return true;
	RoadBits meeting = GetAnyRoadBits(across, RoadTramType::Road, false);
	if (trams) meeting |= GetAnyRoadBits(across, RoadTramType::Tram, false);
	/* A custom bridge head reports its bridge side too, which meets nothing at ground level. */
	if (IsTileType(across, TileType::TunnelBridge)) meeting &= ~DiagDirToRoadBits(GetTunnelBridgeDirection(across));
	return (meeting & DiagDirToRoadBits(ReverseDiagDir(side))) == ROAD_NONE;
}

/**
 * Whether a diagonal drag leaves piece @p track off its end tile @p t, its run going on across edge @p inner: road on
 * the tile meets the run at that edge, or is the half of a straight heading for it, and no road meets the piece's
 * other end, so the piece would only add a dead end half a tile long. The run's next piece then meets the tile's
 * road by itself, once the drag has laid a half straight's other half (DESIGN.md Diagonal roads, junctions).
 */
bool RoadHalfPieceDragSkipsEnd(TileIndex t, Track track, DiagDirection inner)
{
	if (!IsNormalRoadTile(t)) return false;
	if (HasRoadHalfPieces(t) && HasBit(GetRoadHalfPieces(t), track)) return false;
	const RoadBits bits = GetRoadBits(t, RoadTramType::Road);
	if (!bits.Any(DiagDirToRoadBits(inner)) && bits != DiagDirToRoadBits(ReverseDiagDir(inner))) return false;
	const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER];
	return HalfPieceEndOpen(t, edges[0] == inner ? edges[1] : edges[0]);
}

/** Whether the line of piece @p track on @p t goes on at one end at least. A single piece's does, else it is lone. */
static bool RoadHalfPieceLineGoesOn(TileIndex t, Track track)
{
	const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER];
	return HasExactlyOneBit(GetRoadHalfPieces(t)) || RoadHalfPieceContinuesAcross(t, edges[0]) || RoadHalfPieceContinuesAcross(t, edges[1]);
}

/**
 * How many ends of piece @p track of @p t, a junction's joint left out, no road or tram on the tile across meets.
 * @param t A tile with half-tile road pieces.
 * @param track One of its corner tracks.
 */
uint RoadHalfPieceOpenEnds(TileIndex t, Track track)
{
	uint open = 0;
	for (DiagDirection edge : ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER]) {
		if (!IsRoadHalfPieceJunctionJoint(t, edge) && HalfPieceEndOpen(t, edge)) open++;
	}
	return open;
}

/**
 * The strip of piece @p track, not a lone piece or pair, by its end kinds @p ends. It indexes the paved
 * strips at SPR_ROAD_PAVED_STRIPS, and RoadPieceSprite gives its sprite (DESIGN.md Diagonal roads, Bend across the joint).
 */
static uint RoadPieceStrip(Track track, const std::array<RoadPieceEnd, 2> &ends)
{
	const uint8_t strip = _road_piece_strips[to_underlying(ends[0])][to_underlying(ends[1])][track - TRACK_UPPER];
	assert(strip != ROAD_PIECE_NO_STRIP);
	return strip;
}

/** The strip of piece @p track of @p t, read off its end kinds (GetRoadPieceEnds). */
static uint RoadPieceStrip(TileIndex t, Track track)
{
	return RoadPieceStrip(track, GetRoadPieceEnds(t, track));
}

#include "table/road_piece_bands.h"

/**
 * Whether drive point @p x, @p y of piece tile @p t lies on the asphalt its sprites draw, read off the bands
 * half_piece_tables.py writes from the sprites' own rule, for the bus sampler.
 */
bool IsOnRoadHalfPieceAsphalt(TileIndex t, int x, int y)
{
	auto inside = [&](const uint16_t (&band)[16]) { return HasBit(band[y], x); };
	auto on_straight_halves = [&](RoadBits straight) {
		for (DiagDirection edge = DiagDirection::Begin; edge < DiagDirection::End; edge++) {
			if (straight.Any(DiagDirToRoadBits(edge)) && inside(_road_straight_half_bands[to_underlying(edge)])) return true;
		}
		return false;
	};
	const TrackBits pieces = GetRoadHalfPieces(t);
	const bool lone = IsLoneRoadHalfPieceTile(t) || IsLoneRoadHalfPiecePairTile(t);
	/* A lone piece with a straight draws as the stock T or crossroads its road bits make. */
	if (lone && GetRoadHalfPieceStraight(t) != ROAD_NONE) return on_straight_halves(GetRoadBits(t, RoadTramType::Road));
	const uint cap = PairCapIndex(t);
	const Track turned = PairCapOpenTrack(cap);
	for (Track track : SetTrackBitIterator(pieces)) {
		if (track == turned) continue;
		const uint16_t (&band)[16] = lone ? _road_lone_piece_bands[track - TRACK_UPPER] : _road_piece_bands[RoadPieceStrip(t, track)];
		if (inside(band)) return true;
	}
	/* Only a mixed junction tile has a straight here. */
	if (on_straight_halves(GetRoadHalfPieceStraight(t))) return true;
	return cap != NO_PAIR_CAP && inside(_road_pair_cap_bands[cap]);
}

/** Junction cuts a roadside's sprites hold, in SPR_ROAD_JUNCTION_MIXED and SPR_ROAD_JUNCTION_V. */
static constexpr uint JUNCTION_MIXED_SPRITES_A_ROADSIDE = 32;
static constexpr uint JUNCTION_V_SPRITES_A_ROADSIDE = 16;
/** Junction scenes with no piece open at its far end, mixed tiles then V tiles. */
static constexpr uint JUNCTION_CLOSED_SCENES = JUNCTION_MIXED_SPRITES_A_ROADSIDE + JUNCTION_V_SPRITES_A_ROADSIDE;
/** Mixed junction scenes whose piece's run stops open: 3 sets of open ends for each track, joint end and straight (one ending at the joint or carrying on across it). */
static constexpr uint JUNCTION_OPEN_MIXED_SCENES = 3 * 16;
/** V junction scenes with an open end, per joint: 15 with both pieces carrying on across it, 7 for each piece doing so alone, and 3 with neither. */
static constexpr uint JUNCTION_OPEN_V_SCENES_A_JOINT = 15 + 7 + 7 + 3;
/** Junction cuts a roadside's sprites hold in SPR_ROAD_JUNCTION_OPEN: the mixed tiles', then the V tiles'. */
static constexpr uint JUNCTION_OPEN_SPRITES_A_ROADSIDE = JUNCTION_OPEN_MIXED_SCENES + 4 * JUNCTION_OPEN_V_SCENES_A_JOINT;
/** Junction scenes a roadside's casts hold (RoadJunctionScene). */
static constexpr uint ROAD_JUNCTION_SCENES = JUNCTION_CLOSED_SCENES + JUNCTION_OPEN_SPRITES_A_ROADSIDE;
static_assert(SPR_ROAD_JUNCTION_OPEN + 2 * JUNCTION_OPEN_SPRITES_A_ROADSIDE == SPR_YARD_FLOORS);

/**
 * A junction's shape by whether each of its two elements carries on across the joint, the order of its overlays: a
 * mixed tile's piece then straight, a V tile's upper or lower piece then its left or right one.
 */
static uint JunctionKind(bool first_on, bool second_on)
{
	return (first_on ? 0 : 2) + (second_on ? 0 : 1);
}

/** Whether piece @p track of junction tile @p t stops open at its far end, the one off the tile's joint, as its own sprite draws it. */
static bool JunctionPieceFarEndOpen(TileIndex t, Track track)
{
	const uint far_end = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER][0] == GetRoadHalfPieceJoint(t) ? 1 : 0;
	return GetRoadPieceEnds(t, track)[far_end] == RoadPieceEnd::Open;
}

/** Whether the run that piece @p track of junction tile @p t carries on across the joint stops open one piece on, at the far end of the piece there. */
static bool JunctionPieceAcrossEndOpen(TileIndex t, Track track)
{
	const DiagDirection joint = GetRoadHalfPieceJoint(t);
	const Track parallel = TrackToOppositeTrack(track);
	const uint far_end = ROAD_HALF_PIECE_EDGES[parallel - TRACK_UPPER][0] == ReverseDiagDir(joint) ? 1 : 0;
	return GetRoadPieceEnds(TileAddByDiagDir(t, joint), parallel)[far_end] == RoadPieceEnd::Open;
}

/**
 * The junction scene of flat junction tile @p t (DESIGN.md Diagonal roads, Junctions). First the scenes with no open
 * end: a mixed tile's per track from TRACK_UPPER, joint at its first then second end, by JunctionKind, then a V tile's
 * per joint from NE, by JunctionKind. Then the scenes with an open end, where a piece stops at its far end (far) or its
 * run stops one piece past the joint (across): a mixed tile's per track, joint end, JunctionKind and set of open ends
 * (far, across, both), then a V tile's per joint, JunctionKind and set of open ends. A V tile's sets count its far
 * ends as bits from 1 while no run stops across, then all 4 sets of far ends for each set of runs that do.
 */
static uint RoadJunctionScene(TileIndex t)
{
	const DiagDirection joint = GetRoadHalfPieceJoint(t);
	const TrackBits pieces = GetRoadHalfPieces(t);
	if (IsRoadHalfPieceMixedTile(t)) {
		const Track track = FindFirstTrack(pieces);
		const uint joint_end = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER][0] == joint ? 0 : 1;
		const TileIndex beyond = TileAddByDiagDir(t, joint);
		const RoadBits back = DiagDirToRoadBits(ReverseDiagDir(joint));
		const bool straight_on = IsValidTile(beyond) && (IsRoadHalfPieceTile(beyond) ? GetRoadHalfPieceStraight(beyond).Any(back) :
				GetAnyRoadBits(beyond, RoadTramType::Road, true).Any(back));
		const bool piece_on = RoadHalfPieceRunsOnAcross(t, track, joint);
		/* Only a piece carrying on across the joint can stop open: one doing neither is lone, the stock T. */
		const uint open_ends = !piece_on ? 0 : (JunctionPieceFarEndOpen(t, track) ? 1 : 0) + (JunctionPieceAcrossEndOpen(t, track) ? 2 : 0);
		if (open_ends != 0) return JUNCTION_CLOSED_SCENES + 3 * (4 * (track - TRACK_UPPER) + 2 * joint_end + (straight_on ? 0 : 1)) + open_ends - 1;
		return 8 * (track - TRACK_UPPER) + 4 * joint_end + JunctionKind(piece_on, straight_on);
	}
	const Track first = FindFirstTrack(pieces & TRACK_BIT_HORZ);
	const Track second = FindFirstTrack(pieces & TRACK_BIT_VERT);
	const bool first_on = RoadHalfPieceRunsOnAcross(t, first, joint);
	const bool second_on = RoadHalfPieceRunsOnAcross(t, second, joint);
	const uint kind = JunctionKind(first_on, second_on);
	const uint open_far = (JunctionPieceFarEndOpen(t, first) ? 1 : 0) + (JunctionPieceFarEndOpen(t, second) ? 2 : 0);
	/* The runs stopping across, numbered among the pieces that carry on. */
	const bool first_across = first_on && JunctionPieceAcrossEndOpen(t, first);
	const bool second_across = second_on && JunctionPieceAcrossEndOpen(t, second);
	const uint open_across = first_on && second_on ? (first_across ? 1 : 0) + (second_across ? 2 : 0) : (first_across || second_across ? 1 : 0);
	if (open_far == 0 && open_across == 0) return JUNCTION_MIXED_SPRITES_A_ROADSIDE + 4 * to_underlying(joint) + kind;
	static constexpr uint KIND_FIRST[] = {0, 15, 22, 29};
	return JUNCTION_CLOSED_SCENES + JUNCTION_OPEN_MIXED_SCENES + JUNCTION_OPEN_V_SCENES_A_JOINT * to_underlying(joint) + KIND_FIRST[kind] + 4 * open_across + open_far - 1;
}

/** The sprite of flat junction tile @p t's cut over its own roads, on a @p paved roadside or grass. */
static SpriteID RoadJunctionCutSprite(TileIndex t, bool paved)
{
	const uint scene = RoadJunctionScene(t);
	if (scene >= JUNCTION_CLOSED_SCENES) return SPR_ROAD_JUNCTION_OPEN + (paved ? JUNCTION_OPEN_SPRITES_A_ROADSIDE : 0) + scene - JUNCTION_CLOSED_SCENES;
	if (scene >= JUNCTION_MIXED_SPRITES_A_ROADSIDE) return SPR_ROAD_JUNCTION_V + (paved ? JUNCTION_V_SPRITES_A_ROADSIDE : 0) + scene - JUNCTION_MIXED_SPRITES_A_ROADSIDE;
	return SPR_ROAD_JUNCTION_MIXED + (paved ? JUNCTION_MIXED_SPRITES_A_ROADSIDE : 0) + scene;
}

/** A layer of the casts, bottom to top, in the order of _road_casts' last index. */
enum class RoadCastLayer : uint8_t {
	Bend, ///< A bend's cut on the straight it spreads into, under the strips of other runs.
	Verge, ///< A run's paved strip between its two edges.
	Road, ///< A junction's scene where it differs from its roads drawn alone.
	Kerb, ///< Every scene's kerb class, over the receiving tile's marks: an open end's kerb past the tile vertex beside its open edge, a junction's or a bend's kerbs.
	End,
};

/** The phase each RoadCastLayer draws in. */
static constexpr std::array<RoadCastPhase, to_underlying(RoadCastLayer::End)> ROAD_CAST_LAYER_PHASES = {RoadCastPhase::Ground, RoadCastPhase::Ground, RoadCastPhase::Road, RoadCastPhase::Marks};

/** One layer of a diagonal road scene's cast onto a tile beside the scene's own. */
struct RoadCast {
	uint16_t sprite; ///< The cast's first sprite in SPR_ROAD_CASTS plus one, or 0 for none.
	bool sloped; ///< Whether the cast has a sprite per slope in SlopeToSpriteOffset order, else one for flat ground: its receiving tile is always flat.
	/** With toward_y, the tile beyond the receiving tile's corner the cast lies at, from the receiving tile; an edge's offset means either corner of that edge. */
	int8_t toward_x;
	int8_t toward_y;
};

#include "table/road_casts.h"
#include "table/motorway_piece_casts.h"
static_assert(std::size(_motorway_piece_rows) == ROAD_PIECE_BAND_STRIPS, "motorway_pieces.py rows every road strip");

static_assert(SPR_MOTORWAY_PIECE_ARROWS + 8 == SPR_MOTORWAY_PIECE_CASTS);
static_assert(SPR_MOTORWAY_PIECE_CASTS + MOTORWAY_PIECE_CAST_SPRITES == SPR_IMG_MOTORWAY_RAMP);
/** Each motorway strip variant comes once per kind of straight its joint bends out of (MotorwayJointBands). */
static constexpr uint MOTORWAY_JOINT_BANDS = 4;
/* MotorwayPieceCuts picks one of 4 median sides, then the partner's slot, then the band kind. */
static_assert(MOTORWAY_PIECE_VARIANTS == 4 * MOTORWAY_PIECE_SLOTS * MOTORWAY_JOINT_BANDS);
static_assert(MOTORWAY_PIECE_SHAPES == 2 * std::size(_motorway_piece_joint) + 2);

static_assert(SPR_ROAD_CASTS + ROAD_CAST_SPRITES == SPR_ROAD_LIGHTS_BASE + ROAD_LIGHTS_SPRITE_COUNT);
static_assert(SPR_COBBLES_CASTS + ROAD_CAST_COBBLED_SPRITES == SPR_COBBLES_BASE + COBBLES_SPRITE_COUNT);
/** The ground variants of the bend scenes, grass, paved and snow or desert, and the cases in each (RoadBendScene). */
static constexpr uint ROAD_BEND_VARIANTS = 3;
static constexpr uint ROAD_BEND_CASES = 8;
/** Taper scene rows per far end and ground variant: 2 kinds of stock road across the square edge (a straight, then a corner arm), each with 8 square ends counted from TRACK_UPPER's first (RoadTaperScene). */
static constexpr uint ROAD_TAPER_KINDS = 2;
static constexpr uint ROAD_TAPER_ENDS = 8;
/** The piece's far end a taper's own cut is drawn against: run on, or open. */
static constexpr uint ROAD_TAPER_FARS = 2;

/** The first row of each block of _road_casts after the strips: junctions grass then paved, bends, pair caps grass then paved, tapers. */
static constexpr uint ROAD_CAST_JUNCTION_ROWS = ROAD_PIECE_BAND_STRIPS;
static constexpr uint ROAD_CAST_BEND_ROWS = ROAD_CAST_JUNCTION_ROWS + 2 * ROAD_JUNCTION_SCENES;
static constexpr uint ROAD_CAST_CAP_ROWS = ROAD_CAST_BEND_ROWS + ROAD_BEND_VARIANTS * ROAD_BEND_CASES;
static constexpr uint ROAD_CAST_TAPER_ROWS = ROAD_CAST_CAP_ROWS + 2 * PAIR_CAP_SCENES;
static_assert(std::size(_road_casts) == ROAD_CAST_TAPER_ROWS + ROAD_TAPER_FARS * ROAD_BEND_VARIANTS * ROAD_TAPER_KINDS * ROAD_TAPER_ENDS);
static_assert(std::size(_road_casts[0][0]) == to_underlying(RoadCastLayer::End));

/** Each tile a scene casts onto, x then y from the scene's tile, the order of _road_casts: its neighbours, then its own tile, where only a pair cap or a taper casts. */
static constexpr std::array<std::pair<int, int>, 9> ROAD_CAST_DIRECTIONS = {{{-1, -1}, {0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {0, 0}}};

/**
 * Whether a cast lying toward (@p x, @p y) on its tile can reach a corner track of @p tracks: a diagonal offset lies at
 * that corner, an edge's at either corner of that edge. The X and Y tracks keep clear of every corner.
 */
static bool CastMeetsTrack(int x, int y, TrackBits tracks)
{
	if ((tracks & (TRACK_BIT_UPPER | TRACK_BIT_LOWER | TRACK_BIT_LEFT | TRACK_BIT_RIGHT)) == TRACK_BIT_NONE) return false;
	/* Corner by its direction from the tile's middle: N (-1, -1), W (1, -1), E (-1, 1), S (1, 1). */
	const auto corner_track = [](int cx, int cy) {
		if (cx < 0) return cy < 0 ? TRACK_BIT_UPPER : TRACK_BIT_RIGHT;
		return cy < 0 ? TRACK_BIT_LEFT : TRACK_BIT_LOWER;
	};
	TrackBits reached = TRACK_BIT_NONE;
	for (int cx : {-1, 1}) {
		for (int cy : {-1, 1}) {
			if ((x == 0 || x == cx) && (y == 0 || y == cy)) reached |= corner_track(cx, cy);
		}
	}
	return (tracks & reached) != TRACK_BIT_NONE;
}

/** Whether the neighbour at offset (@p x, @p y) lies beside or across one of @p sides, so its casts can reach that half. */
static bool CastTowardSides(int x, int y, DiagDirections sides)
{
	for (DiagDirection side : EnumRange(DiagDirection::End)) {
		if (!sides.Test(side)) continue;
		const TileIndexDiffC toward = TileIndexDiffCByDiagDir(side);
		if (x * toward.x + y * toward.y >= 0) return true;
	}
	return false;
}

/** Whether @p t is a tile whose diagonal road scenes cast onto its neighbours: a piece tile on a run. */
static bool CastsRoadScenes(TileIndex t)
{
	if (t == INVALID_TILE || !IsTileType(t, TileType::Road) || !IsRoadHalfPieceTile(t)) return false;
	return !IsLoneRoadHalfPieceTile(t) && !IsLoneRoadHalfPiecePairTile(t);
}

/** Whether piece tile @p t, which CastsRoadScenes, owns a junction scene: a flat junction tile. */
static bool OwnsRoadJunctionScene(TileIndex t)
{
	return IsRoadHalfPieceJunctionTile(t) && GetTileSlope(t) == SLOPE_FLAT;
}

/** The ground variant of a scene drawn over stock road tile @p t: grass, paved, then snow or desert. A barren roadside takes grass, recoloured (RoadScenePalette). */
static uint RoadSceneVariant(TileIndex t)
{
	const Roadside roadside = GetRoadside(t);
	if (DrawRoadAsSnowOrDesert(IsOnSnowOrDesert(t), roadside)) return 2;
	return roadside == Roadside::Grass || roadside == Roadside::Barren || roadside == Roadside::GrassRoadWorks ? 0 : 1;
}

/** The palette of a scene drawn over stock road tile @p t: bare land over a barren roadside's grass scene, which snow covers. */
static PaletteID RoadScenePalette(TileIndex t)
{
	return RoadSceneVariant(t) == 0 && GetRoadside(t) == Roadside::Barren ? PALETTE_TO_BARE_LAND : PAL_NONE;
}

/**
 * The scene of the bend piece @p track spreads across edge @p edge of straight @p t (DESIGN.md Diagonal roads, Bend
 * across the joint): per ground the straight draws, from grass, paved to snow or desert, per edge from NE the upper or
 * lower, then the left or right piece. A barren roadside takes the grass scene recoloured.
 */
static uint RoadBendScene(TileIndex t, DiagDirection edge, Track track)
{
	const uint variant = RoadSceneVariant(t);
	const bool left_or_right = track == TRACK_LEFT || track == TRACK_RIGHT;
	return ROAD_CAST_BEND_ROWS + ROAD_BEND_CASES * variant + 2 * to_underlying(edge) + (left_or_right ? 1 : 0);
}

/** The cast table row of joined cap @p cap (PairCapIndex) on a pair tile whose strips are @p paved, after the bends. */
static uint RoadPairCapScene(uint cap, bool paved)
{
	return ROAD_CAST_CAP_ROWS + (paved ? PAIR_CAP_SCENES : 0) + cap;
}

/** One scene a piece tile owns: its cast table row, whether it draws the cobbled twins, and the palette it draws with. */
struct OwnedRoadScene {
	uint row;
	bool cobbled;
	PaletteID pal;
};

/** The diagonal road scenes one piece tile owns, in draw order: its strips by track, its junction, its pair cap, then its tapers. */
struct OwnedRoadScenes {
	std::array<OwnedRoadScene, 12> rows{};
	uint count = 0;
};

/**
 * The taper scene of the square end of flat piece @p track of @p t at its end @p end (DESIGN.md Diagonal roads, Square
 * end meets a stock road): its cut over the stock road tile across that edge, and the plain corner side of its band on
 * its own tile, which the strip draws eased. None unless a plain road of the piece's look, ground and setts lies there,
 * going on straight or turning toward the corner the square edge shares with the piece's other edge. A dead end or a
 * turn away keeps the eased kerb. The row goes by the piece's far end (run on, then @p far_open, whose cap reaches the
 * shared corner on a one-tile stub), then that tile's ground, then its kind (a straight before a corner arm), then the
 * square end, counted from TRACK_UPPER's first.
 */
static std::optional<OwnedRoadScene> RoadTaperScene(TileIndex t, Track track, uint end, bool far_open)
{
	if (GetTileSlope(t) != SLOPE_FLAT) return std::nullopt;
	const DiagDirection square = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER][end];
	const DiagDirection run = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER][1 - end];
	const TileIndex across = TileAddByDiagDir(t, square);
	if (!IsValidTile(across) || !IsNormalRoadTile(across) || HasRoadHalfPieces(across)) return std::nullopt;
	const RoadType road_type = GetRoadTypeRoad(across);
	if (!RoadTypesDrawAlike(road_type, GetRoadTypeRoad(t)) || IsMotorwayRoadType(road_type)) return std::nullopt;
	if (GetRoadBits(across, RoadTramType::Tram) != ROAD_NONE || HasRoadWorks(across)) return std::nullopt;
	if (DrawsMotorwayPeelRoad(across)) return std::nullopt;
	if (RoadSceneVariant(across) != RoadSceneVariant(t)) return std::nullopt;
	const RoadBits bits = GetRoadBits(across, RoadTramType::Road);
	if (!bits.Any(DiagDirToRoadBits(ReverseDiagDir(square)))) return std::nullopt;
	uint kind;
	if (bits.Any(DiagDirToRoadBits(run))) {
		/* The corner arm's cut has no sloped sprites. */
		if (GetTileSlope(across) != SLOPE_FLAT) return std::nullopt;
		kind = 1;
	} else if (bits.Any(DiagDirToRoadBits(square))) {
		kind = 0;
	} else {
		return std::nullopt;
	}
	const bool cobbled = DiagonalRoadCobbled(across, HalfPiecesPaved(GetRoadside(across), IsOnSnowOrDesert(across)));
	/* One cobbled flag draws both the stock tile's cut and the piece's own. */
	if (cobbled != DiagonalRoadCobbled(t, HalfPiecesPaved(GetRoadside(t), IsOnSnowOrDesert(t)))) return std::nullopt;
	const uint far = far_open ? 1 : 0;
	const uint row = ROAD_CAST_TAPER_ROWS + ROAD_TAPER_ENDS * (ROAD_TAPER_KINDS * (ROAD_BEND_VARIANTS * far + RoadSceneVariant(across)) + kind) + 2 * (track - TRACK_UPPER) + end;
	return OwnedRoadScene{row, cobbled, RoadScenePalette(across)};
}

static bool DrawsMotorwayPieces(TileIndex t);

/** The scenes tile @p t casts onto its neighbours, none unless it CastsRoadScenes. */
static OwnedRoadScenes RoadScenesOf(TileIndex t)
{
	OwnedRoadScenes scenes;
	/* Diagonal motorway pieces cast their own cuts (MotorwayPieceCuts). */
	if (!CastsRoadScenes(t) || DrawsMotorwayPieces(t)) return scenes;
	const bool paved = HalfPiecesPaved(GetRoadside(t), IsOnSnowOrDesert(t));
	const bool cobbled = DiagonalRoadCobbled(t, paved);
	const auto add = [&](uint row) { scenes.rows[scenes.count++] = {row, cobbled, PAL_NONE}; };
	/* A grass roadside's strips cast nothing, its junctions do. */
	const TrackBits pieces = GetRoadHalfPieces(t);
	std::array<std::array<RoadPieceEnd, 2>, 4> piece_ends{};
	for (Track track : SetTrackBitIterator(pieces)) piece_ends[track - TRACK_UPPER] = GetRoadPieceEnds(t, track);
	const uint cap = PairCapIndex(t);
	const Track turned = PairCapOpenTrack(cap);
	if (paved) {
		for (Track track : SetTrackBitIterator(pieces)) {
			if (track != turned) add(RoadPieceStrip(track, piece_ends[track - TRACK_UPPER]));
		}
	}
	if (OwnsRoadJunctionScene(t)) add(ROAD_CAST_JUNCTION_ROWS + (paved ? ROAD_JUNCTION_SCENES : 0) + RoadJunctionScene(t));
	if (cap != NO_PAIR_CAP) add(RoadPairCapScene(cap, paved));
	for (Track track : SetTrackBitIterator(pieces)) {
		for (uint end = 0; end < 2; end++) {
			if (piece_ends[track - TRACK_UPPER][end] != RoadPieceEnd::Taper) continue;
			const bool far_open = piece_ends[track - TRACK_UPPER][1 - end] == RoadPieceEnd::Open;
			if (const std::optional<OwnedRoadScene> taper = RoadTaperScene(t, track, end, far_open); taper.has_value()) scenes.rows[scenes.count++] = *taper;
		}
	}
	return scenes;
}

/**
 * Whether piece @p track of diagonal motorway tile @p t has no motorway and no road at either end, on a tile whose
 * other piece, if it has one, has none either. It draws as a carriageway one piece long with a cap at each end
 * (docs/roads-diagonal-motorway-look.md K12, K13).
 */
static bool IsLoneMotorwayPiece(TileIndex t, Track track)
{
	if (IsRoadHalfPieceMixedTile(t) || RoadHalfPieceOpenEnds(t, track) != 2) return false;
	return IsLoneRoadHalfPieceTile(t) || IsLoneRoadHalfPiecePairTile(t);
}

/** The row in _motorway_piece_casts of piece @p track of @p t, UINT8_MAX where the motorway lays no strip. */
static uint MotorwayPieceRow(TileIndex t, Track track)
{
	if (IsLoneMotorwayPiece(t, track)) return MOTORWAY_PIECE_LONE_ROW + (track - TRACK_UPPER);
	const std::array<RoadPieceEnd, 2> ends = GetRoadPieceEnds(t, track);
	const uint8_t strip = _road_piece_strips[to_underlying(ends[0])][to_underlying(ends[1])][track - TRACK_UPPER];
	if (strip == ROAD_PIECE_NO_STRIP) return UINT8_MAX;
	return _motorway_piece_rows[strip];
}

/**
 * Whether diagonal motorway piece @p track of @p t runs beside its partner carriageway on the facing diagonal
 * neighbour: along a pair the two sides share every other tile, and each holds one side between them.
 */
static bool HasFacingMotorwayPartner(TileIndex t, Track track)
{
	const uint index = track - TRACK_UPPER;
	const TileIndex facing = TileAddWrap(t, MOTORWAY_FACING[index].first, MOTORWAY_FACING[index].second);
	return IsDiagonalMotorwayTile(facing) && HasTrack(GetRoadHalfPieces(facing), MOTORWAY_PARTNER[index]);
}

/** A bend piece's pair variant beside its bend partner and the partner's shape (_motorway_piece_slot). */
struct MotorwayBendPartner {
	uint variant; ///< 2 or 3, UINT_MAX for no bend partner.
	uint shape; ///< The partner's shape, _motorway_piece_bend_shape of its row.
};

/**
 * The bend partner of bend or stub piece @p track of @p owner in row @p row: the other carriageway's piece of the same
 * track on the tile _motorway_piece_partner names, in the same row or the one _motorway_piece_kin names (a bend beside
 * a stub that runs out of the same straight). That tile lies past the pair tile and the facing neighbour, which
 * MotorwayPartnerShape reads.
 */
static MotorwayBendPartner GetMotorwayBendPartner(TileIndex owner, Track track, uint row)
{
	for (uint side = 0; side < 2; side++) {
		const uint8_t direction = _motorway_piece_partner[row][side];
		if (direction == UINT8_MAX) continue;
		const auto [dx, dy] = ROAD_CAST_DIRECTIONS[direction];
		const TileIndex partner = TileAddWrap(owner, dx, dy);
		if (!IsDiagonalMotorwayTile(partner) || !HasTrack(GetRoadHalfPieces(partner), track)) continue;
		const uint partner_row = MotorwayPieceRow(partner, track);
		if (partner_row == UINT8_MAX) continue;
		if (partner_row == row || partner_row == _motorway_piece_kin[row]) return {2 + side, _motorway_piece_bend_shape[partner_row]};
	}
	return {UINT_MAX, UINT_MAX};
}

/**
 * The straight that row @p row of a piece on @p owner bends out of, INVALID_TILE for none: the joint, whose art the
 * piece's cut there copies.
 */
static TileIndex MotorwayJointStraight(TileIndex owner, uint row)
{
	const uint8_t joint = _motorway_piece_joint[row];
	if (joint == UINT8_MAX) return INVALID_TILE;
	const auto [dx, dy] = ROAD_CAST_DIRECTIONS[joint];
	return TileAddWrap(owner, dx, dy);
}

/**
 * Which long edges of the straight that row @p row of a piece on @p owner bends out of are medians, as the cut variants
 * order them: bit 0 its NW edge on X or NE on Y, bit 1 the other. A lone carriageway's straight has none. An edge facing
 * the other side's piece, where that side bends a tile sooner, keeps the kind of the straight's tile behind, so the art
 * copy runs on from it.
 */
static uint MotorwayJointBands(TileIndex owner, uint row)
{
	const TileIndex straight = MotorwayJointStraight(owner, row);
	if (straight == INVALID_TILE) return 0;
	const auto [dx, dy] = ROAD_CAST_DIRECTIONS[_motorway_piece_joint[row]];
	const TileIndex behind = TileAddWrap(straight, dx, dy);
	auto is_median = [&](DiagDirection edge) {
		if (IsMotorwayMedianEdge(straight, edge)) return true;
		if (!IsDiagonalMotorwayTile(TileAddByDiagDir(straight, edge))) return false;
		return behind != INVALID_TILE && IsMotorwayRoadTile(behind) && IsMotorwayMedianEdge(behind, edge);
	};
	/* The straight lies across an edge of the piece's tile, along its own axis. */
	const bool x = dx != 0;
	const bool low = is_median(x ? DiagDirection::NW : DiagDirection::NE);
	const bool high = is_median(x ? DiagDirection::SE : DiagDirection::SW);
	return (low ? 1 : 0) | (high ? 2 : 0);
}

/**
 * The partner shape (_motorway_piece_slot) of pair piece @p track of @p owner whose partner lies on its own tile, or
 * with @p facing on the facing diagonal neighbour: 2 * the partner piece's row, plus 1 where that piece bends with no
 * bend partner of its own. UINT_MAX where the partner is no motorway strip.
 */
static uint MotorwayPartnerShape(TileIndex owner, Track track, bool facing)
{
	const uint index = track - TRACK_UPPER;
	const TileIndex partner = facing ? TileAddWrap(owner, MOTORWAY_FACING[index].first, MOTORWAY_FACING[index].second) : owner;
	const Track partner_track = MOTORWAY_PARTNER[index];
	const uint row = MotorwayPieceRow(partner, partner_track);
	if (row == UINT8_MAX) return UINT_MAX;
	const bool alone = _motorway_piece_joint[row] != UINT8_MAX && GetMotorwayBendPartner(partner, partner_track, row).variant == UINT_MAX;
	return 2 * row + (alone ? 1 : 0);
}

/**
 * The cut variant and slot of diagonal motorway piece @p track of @p owner in row @p row: a pair's median lies toward
 * the partner and takes the slot of the partner's shape, a lone carriageway's median lies on its traffic's off side in
 * slot 0. A partner whose shape has no slot never lies beside the piece, which then draws lone.
 */
static std::pair<uint, uint> MotorwayPieceVariant(TileIndex owner, Track track, uint row)
{
	const MotorwayBendPartner bend = GetMotorwayBendPartner(owner, track, row);
	if (bend.variant != UINT_MAX && _motorway_piece_slot[row][bend.variant - 2][bend.shape] != UINT8_MAX) {
		return {bend.variant, _motorway_piece_slot[row][bend.variant - 2][bend.shape]};
	}
	const bool facing = !IsRoadHalfPiecePairTile(owner) && HasFacingMotorwayPartner(owner, track);
	if (IsRoadHalfPiecePairTile(owner) || facing) {
		/* The upper piece's normal points away from its partner on the tile, the others' toward, a facing partner's the
		 * other way. */
		const bool negative = (track == TRACK_UPPER) != facing;
		const uint variant = negative ? 3 : 2;
		const uint shape = MotorwayPartnerShape(owner, track, facing);
		const uint8_t slot = shape == UINT_MAX ? UINT8_MAX : _motorway_piece_slot[row][variant - 2][shape];
		if (slot != UINT8_MAX) return {variant, slot};
	}
	/* Whether DRD_NORTHBOUND traffic has its left at a negative `across` (the painter's signed offset from the
	 * centreline), by piece from TRACK_UPPER. */
	static constexpr std::array<bool, 4> NORTHBOUND_LEFT_NEGATIVE = {false, false, false, true};
	const DisallowedRoadDirections way = GetRoadHalfPieceTrackWay(owner, track);
	bool negative = NORTHBOUND_LEFT_NEGATIVE[track - TRACK_UPPER];
	if (way == DRD_SOUTHBOUND) negative = !negative;
	if (_settings_game.vehicle.road_side != RoadVehicleDrivingSide::Right) negative = !negative;
	return {negative ? 1 : 0, 0};
}

/** The cut variant and slot of diagonal motorway piece @p track of @p t (MotorwayPieceVariant), for the test console. */
std::pair<uint, uint> GetMotorwayPieceVariant(TileIndex t, Track track)
{
	const uint row = MotorwayPieceRow(t, track);
	if (row == UINT8_MAX) return {UINT_MAX, UINT_MAX};
	return MotorwayPieceVariant(t, track, row);
}

/**
 * The index in _motorway_piece_casts and _motorway_piece_rails of diagonal motorway piece @p track of @p owner, UINT_MAX
 * where the motorway lays no strip (docs/roads-diagonal-motorway.md Look). A cut out of a straight takes the variant
 * matching that straight's edges.
 */
static uint MotorwayPieceCuts(TileIndex owner, Track track)
{
	const uint row = MotorwayPieceRow(owner, track);
	if (row == UINT8_MAX) return UINT_MAX;
	const auto [variant, slot] = MotorwayPieceVariant(owner, track, row);
	return row * MOTORWAY_PIECE_VARIANTS + (variant * MOTORWAY_PIECE_SLOTS + slot) * MOTORWAY_JOINT_BANDS + MotorwayJointBands(owner, row);
}

/**
 * Draw one layer of the cut at @p direction of the piece at @p cuts (MotorwayPieceCuts): its ground with the tile's
 * ground, or its guardrails over every tile's ground, so a later tile's ground never wipes a rail reaching onto it.
 * @param cuts The piece's index in the cut tables.
 * @param direction The ROAD_CAST_DIRECTIONS index of the drawing tile off the piece.
 * @param slope The drawing tile's SlopeToSpriteOffset, 0 for a cut that comes flat alone.
 * @param z The height of the land the cut lies on, relative to the tile.
 * @param rails Whether to draw the guardrails, else the ground.
 */
static void DrawMotorwayPieceCut(uint cuts, uint direction, uint slope, int z, bool rails)
{
	const uint cast = (rails ? _motorway_piece_rails : _motorway_piece_casts)[cuts][direction];
	if (cast == 0) return;
	const SpriteID image = SPR_MOTORWAY_PIECE_CASTS + cast - 1 + slope;
	if (rails) {
		DrawOverGroundSpriteAt(image, PAL_NONE, 0, 0, z);
	} else {
		DrawGroundSpriteAt(image, PAL_NONE, 0, 0, z);
	}
}

/** Whether @p t is motorway road on the grid that DrawMotorwayTile draws, whose own drawing draws the motorway pieces' cuts over its art. */
static bool IsMotorwayRoadOnGrid(TileIndex t)
{
	if (IsRoadWaypointTile(t)) return IsMotorwayRoadTile(t) && DrawsMotorwayShape(t);
	return IsNormalRoadTile(t) && !HasRoadHalfPieces(t) && IsMotorwayRoadTile(t) && DrawsMotorwayShape(t);
}

/** Whether every piece of diagonal motorway tile @p t has a motorway strip, so the tile draws as motorway. */
static bool DrawsMotorwayPieces(TileIndex t)
{
	if (!IsDiagonalMotorwayTile(t)) return false;
	const bool stock_corners = IsLoneRoadHalfPieceTile(t) || IsLoneRoadHalfPiecePairTile(t);
	for (Track track : SetTrackBitIterator(GetRoadHalfPieces(t))) {
		/* A lone tile's piece draws as motorway only where no road meets it, else the tile keeps its stock corners. */
		if (stock_corners && !IsLoneMotorwayPiece(t, track)) return false;
		if (MotorwayPieceRow(t, track) == UINT8_MAX) return false;
	}
	return true;
}

/**
 * Draw on @p ti the cuts of the diagonal motorway pieces round it, each over the tile's own road and painted for its
 * slope. A motorway straight draws them over its own art, the Road phase of DrawRoadCasts on every other tile.
 * @param ti The tile.
 * @param tracks The rail tracks on the tile: a cut skips the side whose corner a corner track's ballast covers.
 * @param sides The edges whose halves take cuts, as DrawRoadCasts takes them.
 */
void DrawMotorwayPieceCasts(const TileInfo *ti, TrackBits tracks, DiagDirections sides)
{
	/* A cut lies on the land under a foundation, so the shoulder and rail run on unbroken and the wall steps up behind. */
	const auto [land_slope, land_z] = GetTilePixelSlope(ti->tile);
	const uint slope = SlopeToSpriteOffset(land_slope);
	const int below = land_z - ti->z;
	struct Cut {
		uint cuts;
		uint direction;
		uint slope;
	};
	/* A motorway tile holds at most 2 pieces, since its pieces never overlap. */
	std::array<Cut, 2 * (ROAD_CAST_DIRECTIONS.size() - 1)> cuts_round;
	uint count = 0;
	for (uint direction = 0; direction + 1 < ROAD_CAST_DIRECTIONS.size(); direction++) {
		const auto [dx, dy] = ROAD_CAST_DIRECTIONS[direction];
		/* A cut lies on the side facing its owner. */
		if (!CastTowardSides(-dx, -dy, sides) || CastMeetsTrack(-dx, -dy, tracks)) continue;
		const TileIndex owner = TileAddWrap(ti->tile, -dx, -dy);
		if (!DrawsMotorwayPieces(owner)) continue;
		for (Track track : SetTrackBitIterator(GetRoadHalfPieces(owner))) {
			/* A joint straight lies flat, so its cut comes flat alone. */
			const bool joint = direction == _motorway_piece_joint[MotorwayPieceRow(owner, track)];
			assert(count < cuts_round.size());
			cuts_round[count++] = {MotorwayPieceCuts(owner, track), direction, joint ? 0 : slope};
		}
	}
	/* Every ground before any rail: on a foundation both are its children, drawn in the order they come. */
	for (const bool rails : {false, true}) {
		for (uint i = 0; i < count; i++) DrawMotorwayPieceCut(cuts_round[i].cuts, cuts_round[i].direction, cuts_round[i].slope, below, rails);
	}
}

/**
 * Whether motorway straight @p t is a joint, where a diagonal motorway piece across an end bends out of it and paints
 * the straight's art into its own cut, so the tile draws no lanes or edges of its own (docs/roads-diagonal-motorway.md Look).
 */
bool IsMotorwayJoint(TileIndex t)
{
	const RoadStraightBends bends = GetRoadStraightBends(t);
	for (DiagDirection edge : EnumRange(DiagDirection::End)) {
		const Track track = bends[to_underlying(edge)];
		if (track == INVALID_TRACK) continue;
		const TileIndex owner = TileAddByDiagDir(t, edge);
		if (!DrawsMotorwayPieces(owner)) continue;
		const std::pair<int, int> offset = {static_cast<int>(TileX(t)) - static_cast<int>(TileX(owner)), static_cast<int>(TileY(t)) - static_cast<int>(TileY(owner))};
		const uint direction = static_cast<uint>(std::ranges::find(ROAD_CAST_DIRECTIONS, offset) - ROAD_CAST_DIRECTIONS.begin());
		if (_motorway_piece_joint[MotorwayPieceRow(owner, track)] == direction) return true;
	}
	return false;
}

/**
 * Whether a neighbour's diagonal road scene lays its road layer on @p tile, as DrawRoadCasts draws it on any slope, so no
 * tree is planted or house built there and a tree tile there draws no trees (docs/roads-diagonal-casts.md).
 */
bool TakesRoadCast(TileIndex tile)
{
	for (uint direction = 0; direction < ROAD_CAST_DIRECTIONS.size(); direction++) {
		const auto [dx, dy] = ROAD_CAST_DIRECTIONS[direction];
		const TileIndex owner = TileAddWrap(tile, -dx, -dy);
		const OwnedRoadScenes scenes = RoadScenesOf(owner);
		for (uint i = 0; i < scenes.count; i++) {
			if (_road_casts[scenes.rows[i].row][direction][to_underlying(RoadCastLayer::Road)].sprite != 0) return true;
		}
		if ((dx == 0 && dy == 0) || !DrawsMotorwayPieces(owner)) continue;
		for (Track track : SetTrackBitIterator(GetRoadHalfPieces(owner))) {
			if (HasBit(_motorway_piece_reach[MotorwayPieceRow(owner, track)], direction)) return true;
		}
	}
	return false;
}

/** The scenes of the tiles round the tile being drawn, kept over the up to 3 phases DrawRoadCasts draws it in. */
struct RoadCastOwners {
	TileIndex tile = INVALID_TILE;
	uint32_t serial = 0; ///< ViewportTileDrawSerial of the tile draw they were found in.
	uint16_t found = 0; ///< Bit per entry of ROAD_CAST_DIRECTIONS whose scenes are in.
	std::array<OwnedRoadScenes, ROAD_CAST_DIRECTIONS.size()> scenes;
};
static RoadCastOwners _road_cast_owners;

/**
 * Draw on @p ti its neighbours' diagonal road scenes where they fall on it, the layers of @p phase bottom to top
 * (docs/design/diagonal-drawing-rewrite.md, The cast pass). A diagonal run's tile corners lie inside its paved strip,
 * and an open end's kerb corner meets the tile vertex beside the open edge, so both reach tiles off the run, and a
 * junction's or a pair cap's scene reaches the tiles round its own, a cap's or a taper's its own tile too. Each tile
 * type draws the Ground phase over its ground, the Road phase over its own pieces and caps, and the Marks phase over
 * its crosswalks, but under a crossing's rails and a house's NewGRF sprites.
 * @param ti The tile, its slope after any foundation.
 * @param phase Which layers to draw.
 * @param tracks The rail tracks on the tile: a cast skips each corner a corner track's ballast covers.
 * @param sides The edges whose halves take casts: a neighbour wholly across the tile from all of them casts none.
 */
void DrawRoadCasts(const TileInfo *ti, RoadCastPhase phase, TrackBits tracks, DiagDirections sides)
{
	if (!InHalfPieceHalo(ti->tile)) return;
	const uint slope = SlopeToSpriteOffset(ti->tileh);
	/* A motorway straight's joint is drawn by the piece's own cut onto it. */
	const RoadStraightBends bends = phase == RoadCastPhase::Road || IsMotorwayRoadTile(ti->tile) ? NO_STRAIGHT_BENDS : GetRoadStraightBends(ti->tile);
	/* Kept per tile draw, not per frame: the road ghost draws a tile under a trial map and again under the real one. */
	const uint32_t serial = ViewportTileDrawSerial();
	if (_road_cast_owners.tile != ti->tile || _road_cast_owners.serial != serial) _road_cast_owners = {ti->tile, serial, 0, {}};
	for (uint direction = 0; direction < ROAD_CAST_DIRECTIONS.size(); direction++) {
		const auto [dx, dy] = ROAD_CAST_DIRECTIONS[direction];
		if (!CastTowardSides(-dx, -dy, sides) || HasBit(_road_cast_owners.found, direction)) continue;
		_road_cast_owners.scenes[direction] = RoadScenesOf(TileAddWrap(ti->tile, -dx, -dy));
		SetBit(_road_cast_owners.found, direction);
	}
	const std::array<OwnedRoadScenes, ROAD_CAST_DIRECTIONS.size()> &owners = _road_cast_owners.scenes;
	for (uint layer = 0; layer < to_underlying(RoadCastLayer::End); layer++) {
		if (ROAD_CAST_LAYER_PHASES[layer] != phase) continue;
		for (uint direction = 0; direction < ROAD_CAST_DIRECTIONS.size(); direction++) {
			const auto [dx, dy] = ROAD_CAST_DIRECTIONS[direction];
			if (!CastTowardSides(-dx, -dy, sides)) continue;
			/* An old centre's paved scene draws a cast's cobbled twin, which only the casts with asphalt have. */
			const auto draw = [&](uint scene, bool cobbled, PaletteID pal = PAL_NONE) {
				const RoadCast &cast = _road_casts[scene][direction][layer];
				if (cast.sprite == 0 || CastMeetsTrack(cast.toward_x, cast.toward_y, tracks)) return;
				const SpriteID first = cobbled && cast.sprite <= ROAD_CAST_COBBLED_SPRITES ? SPR_COBBLES_CASTS : SPR_ROAD_CASTS;
				/* A pair cap's or a taper's cut on its own tile lies flat at the tile's middle height and unrecoloured, as the tile's strips do. */
				if (dx == 0 && dy == 0) {
					DrawGroundSpriteAt(first + cast.sprite - 1, PAL_NONE, 0, 0, GetPartialPixelZ(8, 8, ti->tileh));
					return;
				}
				if (!cast.sloped && slope != 0) return;
				DrawGroundSprite(first + cast.sprite - 1 + slope, pal);
			};
			for (DiagDirection edge : EnumRange(DiagDirection::End)) {
				const Track track = bends[to_underlying(edge)];
				const TileIndexDiffC toward = TileIndexDiffCByDiagDir(edge);
				if (track == INVALID_TRACK || toward.x != -dx || toward.y != -dy) continue;
				const bool straight_cobbled = DiagonalRoadCobbled(ti->tile, HalfPiecesPaved(GetRoadside(ti->tile), IsOnSnowOrDesert(ti->tile)));
				draw(RoadBendScene(ti->tile, edge, track), straight_cobbled, RoadScenePalette(ti->tile));
			}
			const OwnedRoadScenes &scenes = owners[direction];
			for (uint i = 0; i < scenes.count; i++) draw(scenes.rows[i].row, scenes.rows[i].cobbled, scenes.rows[i].pal);
		}
	}
	if (phase == RoadCastPhase::Road && !IsMotorwayRoadOnGrid(ti->tile)) DrawMotorwayPieceCasts(ti, tracks, sides);
}

/** Draw every phase of DrawRoadCasts on @p ti, a tile with no road of its own, right after its ground and under its buildings. */
void DrawAllRoadCasts(const TileInfo *ti)
{
	DrawRoadCasts(ti, RoadCastPhase::Ground);
	DrawRoadCasts(ti, RoadCastPhase::Road);
	DrawRoadCasts(ti, RoadCastPhase::Marks);
}

/**
 * Draw OpenGFX's road of @p bits on @p ti flat, its ground and road with any road type's own, as a lone pair, a lone
 * piece on a slope or a mixed junction tile's straight draws it.
 * @param ti The tile.
 * @param bits The road bits to draw.
 * @param roadside The tile's roadside.
 * @param z The height to draw at over the tile.
 * @param clip The part of the sprites to draw, or nullptr for all.
 */
static void DrawHalfPieceStockRoad(const TileInfo *ti, RoadBits bits, Roadside roadside, int z, const SubSprite *clip)
{
	TileInfo flat = *ti;
	flat.tileh = SLOPE_FLAT;
	const RoadTypeInfo *rti = GetRoadTypeInfo(GetRoadTypeRoad(ti->tile));
	const uint offset = GetRoadSpriteOffset(SLOPE_FLAT, bits);
	PaletteID pal = PAL_NONE;
	const SpriteID ground_paved = GetRoadGroundSprite(&flat, roadside, rti, offset, &pal, IsOnSnowOrDesert(ti->tile));
	const SpriteID ground = CobbledRoadGround(ti->tile, ground_paved, rti);
	DrawGroundSpriteAt(ground, pal, 0, 0, z, clip);
	DrawCobbleBordersAt(&flat, ground, bits, bits, z, clip);
	if (!rti->UsesOverlay()) return;
	DrawGroundSpriteAt(GetCustomRoadSprite(rti, ti->tile, RoadSpriteType::Ground) + offset, pal, 0, 0, z, clip);
	const SpriteID overlay = GetCustomRoadSprite(rti, ti->tile, RoadSpriteType::Overlay);
	if (overlay != 0) DrawGroundSpriteAt(overlay + offset, pal, 0, 0, z, clip);
}

/**
 * Draw the stock corner of piece @p track cut to its own half, as a lone pair or a lone piece on a slope draws it.
 * @param ti The tile, flat or levelled when a pair.
 * @param track The piece's track.
 * @param roadside The tile's roadside.
 * @param z The height of the piece's half over the tile.
 */
static void DrawHalfPieceStockCorner(const TileInfo *ti, Track track, Roadside roadside, int z)
{
	static constexpr int INF = 1000; ///< big number compared to sprite size
	/* Cut at the tile's diagonal by whole normal zoom pixels, from TRACK_UPPER: upper keeps rows 0 to 14 of a flat ground
	 * sprite and lower 15 on, left columns 0 to 31 and right 32 on, measured from the sprite's origin at (-31, 0). */
	static constexpr SubSprite halves[] = {{-INF, -INF, INF, 14}, {-INF, 15, INF, INF}, {-INF, -INF, 0, INF}, {1, -INF, INF, INF}};
	DrawHalfPieceStockRoad(ti, RoadHalfPiecesToRoadBits(TrackToTrackBits(track)), roadside, z, &halves[track - TRACK_UPPER]);
}

/**
 * Draw the ground of a tile of diagonal road pieces: grass, snow or bare land, and on a paved roadside grass too, since
 * each piece brings its own pavement strip (docs/roads-diagonal-drawing.md, Roadside), unless @p stock_corners asks
 * for the stock corners' whole paved ground.
 * @param ti The tile.
 * @param roadside Its roadside.
 * @param stock_corners Whether its pieces draw as stock corners.
 */
static void DrawHalfPieceGround(const TileInfo *ti, Roadside roadside, bool stock_corners)
{
	const uint slope = SlopeToSpriteOffset(ti->tileh);
	if (DrawRoadAsSnowOrDesert(IsOnSnowOrDesert(ti->tile), roadside)) {
		DrawGroundSprite(SPR_FLAT_SNOW_DESERT_TILE + slope, PAL_NONE);
	} else if (stock_corners && HalfPiecesPaved(roadside, false)) {
		DrawGroundSprite(SPR_ROAD_PAVED_GROUND + slope, PAL_NONE);
	} else {
		DrawGroundSprite(SPR_FLAT_GRASS_TILE + slope, roadside == Roadside::Barren ? PALETTE_TO_BARE_LAND : PAL_NONE);
	}
}

/** Where each kind of piece end's feathers start in SPR_COBBLES_PIECE_FEATHERS, after the run-on ones. */
static constexpr uint PIECE_FEATHERS_SPREAD = 8;
static constexpr uint PIECE_FEATHERS_V = 16;

/**
 * Where the feathers of piece @p track of @p t start in SPR_COBBLES_PIECE_FEATHERS for its end @p end, when that end
 * runs on across its edge into a piece or spreads into a straight or a V there, else nullopt.
 */
static std::optional<uint> PieceEndFeathers(TileIndex t, Track track, uint end)
{
	switch (GetRoadPieceEnds(t, track)[end]) {
		case RoadPieceEnd::IntoStraight: return PIECE_FEATHERS_SPREAD;
		case RoadPieceEnd::IntoV: return PIECE_FEATHERS_V;
		case RoadPieceEnd::RunOn: return 0;
		default: return std::nullopt;
	}
}

/**
 * Draw asphalt breaking up into the cobbles of each of @p pieces on cobbled tile @p ti whose end runs on across an edge,
 * or spreads into a straight or a V there, into a tile outside the old centre, so a run fades out of the zone as a
 * straight's arm does (DrawCobbleBorders). A sloped tile's pieces lie level at their half's height.
 */
static void DrawPieceCobbleFeathers(const TileInfo *ti, TrackBits pieces)
{
	const TileIndex t = ti->tile;
	for (Track track : SetTrackBitIterator(pieces)) {
		const uint index = track - TRACK_UPPER;
		const auto [x, y] = HALF_PIECE_MIDDLES[index];
		const int z = GetPartialPixelZ(x, y, ti->tileh);
		for (uint end = 0; end < 2; end++) {
			const TileIndex beyond = TileAddByDiagDir(t, ROAD_HALF_PIECE_EDGES[index][end]);
			if (!IsValidTile(beyond) || InOldCentre(beyond)) continue;
			const std::optional<uint> first = PieceEndFeathers(t, track, end);
			if (first.has_value()) DrawGroundSpriteAt(SPR_COBBLES_PIECE_FEATHERS + *first + 2 * index + end, PAL_NONE, 0, 0, z);
		}
	}
}

/** Where a crosswalk round a junction on a diagonal starts along its piece's chord, by spot (PIECE_STARTS in tools/roadset/piece_crosswalks.py). */
static float PieceCrosswalkStart(PieceCrosswalkSpot spot)
{
	switch (spot) {
		case PieceCrosswalkSpot::PieceJoint: return 4.36f;
		case PieceCrosswalkSpot::PieceBeyond: return 13.27f - 8.0f * std::numbers::sqrt2_v<float>;
		default: return 6.0f;
	}
}

/** The midpoint of edge @p edge, in tile units. */
static std::pair<float, float> EdgeMidpoint(DiagDirection edge)
{
	switch (edge) {
		case DiagDirection::NE: return {0.0f, 8.0f};
		case DiagDirection::SE: return {8.0f, 16.0f};
		case DiagDirection::SW: return {16.0f, 8.0f};
		default: return {8.0f, 0.0f};
	}
}

/** A crosswalk across a straight's arm @p arm, from @p near to @p far units in from that edge, the whole road wide. */
static CrosswalkBand StraightCrosswalkBand(DiagDirection arm, float near, float far)
{
	const auto [x, y] = EdgeMidpoint(arm);
	const TileIndexDiffC outward = TileIndexDiffCByDiagDir(arm);
	return {x, y, static_cast<float>(-outward.x), static_cast<float>(-outward.y), near, far, 8.0f};
}

/** Piece crosswalk @p crosswalk of the tile whose north corner lies at @p shift_x, @p shift_y, 3 units deep along its piece's chord. */
static CrosswalkBand PieceCrosswalkBand(const PieceCrosswalk &crosswalk, float shift_x, float shift_y)
{
	const DiagDirection from = crosswalk.spot == PieceCrosswalkSpot::PieceV ? OtherPieceEdge(crosswalk.track, crosswalk.arm) : crosswalk.arm;
	const auto [x0, y0] = EdgeMidpoint(from);
	const auto [x1, y1] = EdgeMidpoint(OtherPieceEdge(crosswalk.track, from));
	const float unit = std::numbers::sqrt2_v<float> / 2.0f;
	const float dx = x1 > x0 ? unit : -unit;
	const float dy = y1 > y0 ? unit : -unit;
	const float start = PieceCrosswalkStart(crosswalk.spot);
	/* The road is 4.5 units either side of its middle, and a sign a unit past the kerb still stands at the bar's end. */
	return {x0 + shift_x, y0 + shift_y, dx, dy, start, start + 3.0f, 6.0f};
}

/**
 * The strips of @p tile's ground its crosswalks cover: a stock junction's at its arms' edges, those round a junction on a
 * diagonal where PieceCrosswalks puts them, and the spills of its neighbours' piece crosswalks across its edges.
 */
std::vector<CrosswalkBand> CrosswalkBandsOn(TileIndex tile)
{
	std::vector<CrosswalkBand> bands;
	if (!IsNormalRoadTile(tile)) return bands;
	const RoadBits stock = DrawnCrosswalkArms(tile, JunctionGroundArms(tile));
	for (DiagDirection arm : EnumRange(DiagDirection::End)) {
		if (stock.Any(DiagDirToRoadBits(arm))) bands.push_back(StraightCrosswalkBand(arm, 0.0f, 4.0f));
	}
	for (const PieceCrosswalk &crosswalk : PieceCrosswalks(tile)) {
		switch (crosswalk.spot) {
			case PieceCrosswalkSpot::StraightFar:
				if (DrawsStraightFarCrosswalk(tile, crosswalk.arm)) bands.push_back(StraightCrosswalkBand(crosswalk.arm, 0.0f, 4.0f));
				break;
			case PieceCrosswalkSpot::StraightJoint:
				bands.push_back(StraightCrosswalkBand(crosswalk.arm, 4.5f, 7.5f));
				break;
			case PieceCrosswalkSpot::StraightBeyond:
				bands.push_back(StraightCrosswalkBand(crosswalk.arm, 5.625f, 8.625f));
				break;
			default:
				bands.push_back(PieceCrosswalkBand(crosswalk, 0.0f, 0.0f));
				break;
		}
	}
	for (DiagDirection side : EnumRange(DiagDirection::End)) {
		const TileIndex next = TileBeside(tile, side);
		if (next == INVALID_TILE || !IsNormalRoadTile(next) || !HasRoadHalfPieces(next)) continue;
		const TileIndexDiffC offset = TileIndexDiffCByDiagDir(side);
		for (const PieceCrosswalk &crosswalk : PieceCrosswalks(next)) {
			if (crosswalk.arm != ReverseDiagDir(side) || !PieceCrosswalkSpills(crosswalk.spot)) continue;
			bands.push_back(PieceCrosswalkBand(crosswalk, 16.0f * offset.x, 16.0f * offset.y));
		}
	}
	return bands;
}

RoadBits SceneTruckSignArms(TileIndex scene)
{
	const bool paved = HalfPiecesPaved(GetRoadside(scene), IsOnSnowOrDesert(scene));
	return OldCentreTruckSignArms(scene, DiagonalRoadCobbled(scene, paved), GetRoadBits(scene, RoadTramType::Road));
}

/**
 * The piece crossing each edge of piece tile @p t at 45 degrees, from @p pieces, for where the old centre's no-trucks
 * sign stands, else INVALID_TRACK where a mixed tile's straight, a V's joint or a piece whose line goes nowhere
 * crosses it.
 */
static RoadStraightBends PieceSignCrossings(TileIndex t, TrackBits pieces)
{
	RoadStraightBends crossings = NO_STRAIGHT_BENDS;
	RoadBits square{};
	if (IsRoadHalfPieceJunctionTile(t)) square = IsRoadHalfPieceMixedTile(t) ? GetRoadHalfPieceStraight(t) : DiagDirToRoadBits(GetRoadHalfPieceJoint(t));
	for (Track track : SetTrackBitIterator(pieces)) {
		if (!RoadHalfPieceLineGoesOn(t, track)) continue;
		for (DiagDirection edge : ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER]) {
			if (IsRoadHalfPieceJunctionJoint(t, edge) || square.Any(DiagDirToRoadBits(edge))) continue;
			crossings[to_underlying(edge)] = track;
		}
	}
	return crossings;
}

/**
 * Draws the no-trucks signs of piece tile @p ti, when @p cobbled, on each arm a road vehicle drives in by from outside
 * the old centre. With @p lit a light post on the arm takes the plate in place of the sign.
 */
static void DrawPieceTruckSigns(const TileInfo *ti, TrackBits pieces, bool cobbled, bool lit)
{
	const RoadBits signs = OldCentreTruckSignArms(ti->tile, cobbled, GetRoadBits(ti->tile, RoadTramType::Road));
	const RoadBits plated = lit ? DrawRoadLights(ti, signs) : RoadBits{};
	const RoadBits standing = signs & ~plated;
	if (standing.None()) return;
	/* Stock corners meet the edge square, so they take the stock sign spot. */
	const bool stock_corners = IsLoneRoadHalfPieceTile(ti->tile) || IsLoneRoadHalfPiecePairTile(ti->tile);
	DrawOldCentreTruckSigns(ti, standing, stock_corners ? NO_STRAIGHT_BENDS : PieceSignCrossings(ti->tile, pieces));
}

/**
 * Draw a flat junction tile (DESIGN.md Diagonal roads, Junctions): a mixed tile's stock straight, or a V tile's ground,
 * then its pieces, then its junction scene where it differs from them, then its neighbours' road casts.
 * @param ti The tile.
 * @param roadside Its roadside.
 */
static void DrawRoadHalfPieceJunction(const TileInfo *ti, Roadside roadside)
{
	const TileIndex t = ti->tile;
	const bool snow = IsOnSnowOrDesert(t);
	const bool paved = HalfPiecesPaved(roadside, snow);
	const bool cobbled = DiagonalRoadCobbled(t, paved);
	const TrackBits pieces = GetRoadHalfPieces(t);
	if (IsRoadHalfPieceMixedTile(t)) {
		const Track track = FindFirstTrack(pieces);
		/* The straight's paved ground already reaches the tile's edges, so its piece needs no strip. */
		DrawHalfPieceStockRoad(ti, GetRoadHalfPieceStraight(t), roadside, 0, nullptr);
		if (!paved) DrawRoadCasts(ti, RoadCastPhase::Ground);
		DrawGroundSprite(DiagonalRoadSprite(RoadPieceSprite(RoadPieceStrip(t, track), paved), cobbled), PAL_NONE);
		/* Under the junction, whose own setts stay whole where it covers the joint. */
		if (cobbled) DrawPieceCobbleFeathers(ti, pieces);
		DrawGroundSprite(DiagonalRoadSprite(RoadJunctionCutSprite(t, paved), cobbled), PAL_NONE);
		DrawRoadCasts(ti, RoadCastPhase::Road);
		return;
	}
	DrawHalfPieceGround(ti, roadside, false);
	DrawRoadCasts(ti, RoadCastPhase::Ground);
	std::array<uint, 4> strips{};
	for (Track track : SetTrackBitIterator(pieces)) strips[track - TRACK_UPPER] = RoadPieceStrip(t, track);
	if (paved) {
		for (Track track : SetTrackBitIterator(pieces)) DrawGroundSprite(SPR_ROAD_PAVED_STRIPS + strips[track - TRACK_UPPER], PAL_NONE);
	}
	for (Track track : SetTrackBitIterator(pieces)) DrawGroundSprite(DiagonalRoadSprite(RoadPieceSprite(strips[track - TRACK_UPPER], paved), cobbled), PAL_NONE);
	if (cobbled) DrawPieceCobbleFeathers(ti, pieces);
	DrawGroundSprite(DiagonalRoadSprite(RoadJunctionCutSprite(t, paved), cobbled), PAL_NONE);
	DrawRoadCasts(ti, RoadCastPhase::Road);
}

/**
 * The one-way sprite of a straight road: the road type's own, else ours for a road open one way, else the base set's
 * no-entry sign.
 * @param rti The road type.
 * @param tile The tile the road type's sprite is resolved for.
 * @param axis The road's axis.
 * @param rise Which way the ground rises along the road.
 * @param drd The closed directions, not none.
 * @return The sprite to draw at the tile's middle.
 */
SpriteID GetOneWaySprite(const RoadTypeInfo *rti, TileIndex tile, Axis axis, OneWayRise rise, DisallowedRoadDirections drd)
{
	const uint axis_index = axis == Axis::X ? 0 : 1;
	const uint rise_index = to_underlying(rise);
	const SpriteID custom = GetCustomRoadSprite(rti, tile, RoadSpriteType::Oneway);
	if (custom != 0 || drd == DRD_BOTH) {
		static constexpr uint16_t STOCK_RISE_OFFSETS[] = {0, ONEWAY_SLOPE_N_OFFSET, ONEWAY_SLOPE_S_OFFSET};
		return (custom != 0 ? custom : SPR_ONEWAY_BASE) + STOCK_RISE_OFFSETS[rise_index] + 3 * axis_index + drd.base() - 1;
	}
	return SPR_ROAD_STRAIGHT_ARROWS + 4 * rise_index + 2 * axis_index + drd.base() - 1;
}

/** Where a stock corner's arrows sit off its half's middle: on its lanes, between its dashes, by track from upper. */
static constexpr std::array<std::pair<int, int>, 4> STOCK_CORNER_ARROW_SHIFTS = {{{3, 1}, {-3, -1}, {-1, 3}, {1, -3}}};

/**
 * Draw the one-way arrows of the piece on tile @p ti that carries a way (DESIGN.md Diagonal roads, One-way runs), on
 * its half's middle where its half lies level, as a straight draws the base set's.
 */
static void DrawRoadHalfPieceArrow(const TileInfo *ti)
{
	if (GetRoadHalfPieceWay(ti->tile).None() || DrawsCrossing(ti->tile)) return;
	const bool stock_corners = IsLoneRoadHalfPieceTile(ti->tile) || IsLoneRoadHalfPiecePairTile(ti->tile);
	for (Track piece : SetTrackBitIterator(GetRoadHalfPieces(ti->tile))) {
		const DisallowedRoadDirections way = GetRoadHalfPieceTrackWay(ti->tile, piece);
		if (way.None()) continue;
		auto [x, y] = HALF_PIECE_MIDDLES[piece - TRACK_UPPER];
		if (stock_corners) {
			x += STOCK_CORNER_ARROW_SHIFTS[piece - TRACK_UPPER].first;
			y += STOCK_CORNER_ARROW_SHIFTS[piece - TRACK_UPPER].second;
		}
		const SpriteID arrow = SPR_ROAD_HALF_PIECE_ARROWS + 3 * (piece - TRACK_UPPER) + way.base() - 1;
		DrawGroundSpriteAt(arrow, PAL_NONE, x, y, GetPartialPixelZ(x, y, ti->tileh));
	}
}

/**
 * Whether diagonal motorway piece @p track of @p t draws its one-way arrows (docs/sets-motorway.md).
 * They go on every 4th piece along a run across the screen and every 6th along one down it, by map coordinate, about
 * as far apart as a straight's, and only where the piece runs plain to both edges, so they lie on its lanes.
 */
static bool DrawsMotorwayPieceArrow(TileIndex t, Track track)
{
	/* A drag's ghost shows its way on every piece it lays. */
	if (RoadBuildTrial::Laid(t, track)) return true;
	if (IsLoneMotorwayPiece(t, track)) return false;
	for (RoadPieceEnd end : GetRoadPieceEnds(t, track)) {
		if (end != RoadPieceEnd::RunOn && end != RoadPieceEnd::Diagonal) return false;
	}
	/* Each piece on along a run counts one up or down in y - x on the upper and lower tracks, in x + y on the others. */
	if (track == TRACK_UPPER || track == TRACK_LOWER) return ((TileY(t) - TileX(t)) & 3) == 0;
	return (TileX(t) + TileY(t)) % 6 == 0;
}

/** Draw one-way arrows in the middle of each diagonal motorway piece of tile @p ti that DrawsMotorwayPieceArrow picks. */
static void DrawMotorwayPieceArrows(const TileInfo *ti, TrackBits pieces)
{
	const std::optional<TrackdirBits> ways = GetRoadHalfPieceOneWayTrackdirs(ti->tile);
	if (!ways.has_value()) return;
	for (Track piece : SetTrackBitIterator(pieces)) {
		const Trackdir low = TrackToTrackdir(piece);
		const bool runs_low = HasTrackdir(*ways, low);
		if (runs_low == HasTrackdir(*ways, ReverseTrackdir(low)) || !DrawsMotorwayPieceArrow(ti->tile, piece)) continue;
		const auto [x, y] = HALF_PIECE_MIDDLES[piece - TRACK_UPPER];
		/* DRD_NORTHBOUND's sprite points the way the piece's trackdir below 6 runs. */
		DrawGroundSpriteAt(SPR_MOTORWAY_PIECE_ARROWS + 2 * (piece - TRACK_UPPER) + (runs_low ? 1 : 0), PAL_NONE, x, y, 0);
	}
}

/**
 * Draw a tile of diagonal motorway pieces (docs/roads-diagonal-motorway.md Look): grass, each piece's own cut on its
 * flat tile, the cuts of the motorway pieces round it, then its one-way arrows.
 */
static void DrawRoadHalfPieceMotorway(TileInfo *ti, TrackBits pieces)
{
	DrawHalfPieceGround(ti, Roadside::Grass, false);
	DrawRoadCasts(ti, RoadCastPhase::Ground);
	/* A motorway piece tile is flat, so its own cut comes flat alone. */
	for (const bool rails : {false, true}) {
		for (Track track : SetTrackBitIterator(pieces)) {
			const uint cuts = MotorwayPieceCuts(ti->tile, track);
			if (cuts != UINT_MAX) DrawMotorwayPieceCut(cuts, ROAD_CAST_DIRECTIONS.size() - 1, 0, 0, rails);
		}
	}
	DrawRoadCasts(ti, RoadCastPhase::Road);
	DrawMotorwayPieceArrows(ti, pieces);
	DrawRoadCasts(ti, RoadCastPhase::Marks);
}

/**
 * Draw a tile of diagonal road pieces as a straight road draws its roadside: the ground, on a paved roadside each
 * piece's pavement strip, each piece's surface on its half at that half's height, then the street lights or trees. A
 * lone piece draws as the stock corner, a lone pair as two stock corners each cut to its half, and a junction tile its
 * own way (DrawRoadHalfPieceJunction).
 * @param ti The tile.
 */
static void DrawRoadHalfPieces(TileInfo *ti)
{
	const TrackBits pieces = GetRoadHalfPieces(ti->tile);
	if (ti->tileh != SLOPE_FLAT) DrawFoundation(ti, GetRoadHalfFoundation(ti->tileh, pieces));

	if (DrawsMotorwayPieces(ti->tile)) {
		DrawRoadHalfPieceMotorway(ti, pieces);
		return;
	}
	const Roadside roadside = GetRoadside(ti->tile);
	const bool lone = IsLoneRoadHalfPieceTile(ti->tile);
	if (lone && ti->tileh == SLOPE_FLAT) {
		DrawRoadBits(ti, GetRoadBits(ti->tile, RoadTramType::Road), GetRoadBits(ti->tile, RoadTramType::Tram), roadside, IsOnSnowOrDesert(ti->tile), true);
		return;
	}
	const uint crosswalk_set = HalfPiecesPaved(roadside, IsOnSnowOrDesert(ti->tile)) ? 0 : 1;
	if (IsRoadHalfPieceJunctionTile(ti->tile) && ti->tileh == SLOPE_FLAT) {
		DrawRoadHalfPieceJunction(ti, roadside);
		const bool junction_cobbled = DiagonalRoadCobbled(ti->tile, crosswalk_set == 0);
		DrawPieceCrosswalks(ti->tile, crosswalk_set, PAL_NONE, junction_cobbled);
		DrawRoadHalfPieceArrow(ti);
		DrawRoadCasts(ti, RoadCastPhase::Marks);
		/* A lit scene's posts stand in place of its lamps, as on a stock junction. */
		if (IsRoadLightTile(ti->tile)) {
			DrawPieceTruckSigns(ti, pieces, junction_cobbled, true);
			return;
		}
		DrawPieceTruckSigns(ti, pieces, junction_cobbled, false);
		DrawRoadDetails(ti, GetRoadBits(ti->tile, RoadTramType::Road), GetRoadBits(ti->tile, RoadTramType::Tram), roadside, NO_STRAIGHT_BENDS);
		return;
	}

	const bool stock_corners = lone || IsLoneRoadHalfPiecePairTile(ti->tile);
	const bool paved = HalfPiecesPaved(roadside, IsOnSnowOrDesert(ti->tile));
	const bool cobbled = DiagonalRoadCobbled(ti->tile, paved);
	/* A one-sided cap's own-tile cast draws its ending carriageway whole. */
	const Track turned = stock_corners ? INVALID_TRACK : PairCapOpenTrack(PairCapIndex(ti->tile));
	const TrackBits drawn = turned == INVALID_TRACK ? pieces : pieces & ~TrackToTrackBits(turned);
	DrawHalfPieceGround(ti, roadside, stock_corners);
	/* Stock corners on a paved roadside stand on paved ground, which already covers any spill. */
	if (!stock_corners || !paved) DrawRoadCasts(ti, RoadCastPhase::Ground);

	/* The slope with the corner across each half up, from TRACK_UPPER, the order of SPR_ROAD_SLOPED_STRIPS. */
	static constexpr std::array<Slope, 4> corner_up = {SLOPE_S, SLOPE_N, SLOPE_E, SLOPE_W};
	std::array<uint, 4> strips{};
	if (!stock_corners) {
		for (Track track : SetTrackBitIterator(drawn)) strips[track - TRACK_UPPER] = RoadPieceStrip(ti->tile, track);
	}
	/* Every strip goes under every piece, since a pair's strips reach over the other piece's kerb. */
	for (int pass = (paved && !stock_corners) ? 0 : 1; pass < 2; pass++) {
		for (Track track : SetTrackBitIterator(drawn)) {
			const auto [x, y] = HALF_PIECE_MIDDLES[track - TRACK_UPPER];
			const int z = GetPartialPixelZ(x, y, ti->tileh);
			if (stock_corners) {
				DrawHalfPieceStockCorner(ti, track, roadside, z);
				continue;
			}
			const uint index = strips[track - TRACK_UPPER];
			if (pass == 1) {
				DrawGroundSpriteAt(DiagonalRoadSprite(RoadPieceSprite(index, paved), cobbled), PAL_NONE, 0, 0, z);
			} else if (ti->tileh == SLOPE_FLAT) {
				DrawGroundSpriteAt(SPR_ROAD_PAVED_STRIPS + index, PAL_NONE, 0, 0, z);
			} else {
				/* The strip reaches onto the other, sloped half, so it is painted on the slope from the lowest corner. */
				DrawGroundSprite(SPR_ROAD_SLOPED_STRIPS + 2 * index + (ti->tileh == corner_up[track - TRACK_UPPER] ? 0 : 1), PAL_NONE);
			}
		}
	}
	if (cobbled && !stock_corners) DrawPieceCobbleFeathers(ti, drawn);
	DrawRoadCasts(ti, RoadCastPhase::Road);
	DrawPieceCrosswalks(ti->tile, crosswalk_set, PAL_NONE, cobbled);
	DrawRoadHalfPieceArrow(ti);
	DrawRoadCasts(ti, RoadCastPhase::Marks);
	DrawPieceTruckSigns(ti, pieces, cobbled, false);

	DrawRoadLightHeldPosts(ti);
	DrawRoadDetails(ti, GetRoadBits(ti->tile, RoadTramType::Road), GetRoadBits(ti->tile, RoadTramType::Tram), roadside, NO_STRAIGHT_BENDS);
}

void DrawRoadBitsRoad(TileInfo *ti)
{
	if (HasRoadHalfPieces(ti->tile)) {
		DrawRoadHalfPieces(ti);
		return;
	}
	DrawRoadBits(ti, GetRoadBits(ti->tile, RoadTramType::Road), GetRoadBits(ti->tile, RoadTramType::Tram), GetRoadside(ti->tile), IsOnSnowOrDesert(ti->tile), true);
}

void DrawRoadBitsTunnelBridge(TileInfo *ti)
{
	DrawRoadBits(ti, GetCustomBridgeHeadRoadBits(ti->tile, RoadTramType::Road), GetCustomBridgeHeadRoadBits(ti->tile, RoadTramType::Tram), Roadside::Paved, false, true);
}

/** @copydoc DrawTileProc */
static void DrawTile_Road(TileInfo *ti, DrawTileProcParams params)
{
	if (!IsBridgeAbove(ti->tile) && GetRoadTileType(ti->tile) != RoadTileType::Depot && params.min_visible_height > (int)((TILE_HEIGHT + BB_HEIGHT_UNDER_BRIDGE) * ZOOM_BASE)) return;

	switch (GetRoadTileType(ti->tile)) {
		case RoadTileType::Normal:
			DrawRoadBitsRoad(ti);
			break;

		case RoadTileType::Crossing: {
			if (ti->tileh != SLOPE_FLAT) DrawFoundation(ti, Foundation::Leveled);

			Axis axis = GetCrossingRailAxis(ti->tile);

			const RailTypeInfo *rti = GetRailTypeInfo(GetRailType(ti->tile));

			RoadType road_rt = GetRoadTypeRoad(ti->tile);
			RoadType tram_rt = GetRoadTypeTram(ti->tile);
			const RoadTypeInfo *road_rti = road_rt == INVALID_ROADTYPE ? nullptr : GetRoadTypeInfo(road_rt);
			const RoadTypeInfo *tram_rti = tram_rt == INVALID_ROADTYPE ? nullptr : GetRoadTypeInfo(tram_rt);

			PaletteID pal = PAL_NONE;

			/* Draw base ground */
			if (rti->UsesOverlay()) {
				SpriteID image = SPR_ROAD_Y + to_underlying(axis);

				Roadside roadside = GetRoadside(ti->tile);
				if (DrawRoadAsSnowOrDesert(IsOnSnowOrDesert(ti->tile), roadside)) {
					image += NUM_SLOPES;
				} else {
					switch (roadside) {
						case Roadside::Barren:
							pal = PALETTE_TO_BARE_LAND;
							break;

						case Roadside::Grass:
							break;

						default:
							image -= NUM_SLOPES;
							break; // Paved
					}
				}

				DrawGroundSprite(image, pal);
			} else {
				SpriteID image = rti->base_sprites.crossing + to_underlying(axis);
				if (IsCrossingBarred(ti->tile)) image += 2;

				Roadside roadside = GetRoadside(ti->tile);
				if (DrawRoadAsSnowOrDesert(IsOnSnowOrDesert(ti->tile), roadside)) {
					image += 8;
				} else {
					switch (roadside) {
						case Roadside::Barren:
							pal = PALETTE_TO_BARE_LAND;
							break;

						case Roadside::Grass:
							break;

						default:
							image += 4;
							break; // Paved
					}
				}

				DrawGroundSprite(image, pal);
			}
			if (!HalfPiecesPaved(GetRoadside(ti->tile), IsOnSnowOrDesert(ti->tile))) DrawRoadCasts(ti, RoadCastPhase::Ground);
			DrawRoadCasts(ti, RoadCastPhase::Road);

			DrawRoadOverlays(ti, pal, road_rti, tram_rti, to_underlying(axis), to_underlying(axis));
			DrawRoadCasts(ti, RoadCastPhase::Marks);

			/* Draw rail/PBS overlay */
			bool draw_pbs = _game_mode != GameMode::Menu && _settings_client.gui.show_track_reservation && HasCrossingReservation(ti->tile);
			if (rti->UsesOverlay()) {
				pal = draw_pbs ? PALETTE_CRASH : PAL_NONE;
				SpriteID rail = GetCustomRailSprite(rti, ti->tile, RailSpriteType::Crossing) + to_underlying(axis);
				DrawGroundSprite(rail, pal);

				auto is_usable_crossing = [&](TileIndex t) -> bool {
					if (HasRoadTypeRoad(t) && !_roadtypes_non_train_colliding.Test(GetRoadTypeRoad(t))) return true;
					if (HasRoadTypeTram(t) && !_roadtypes_non_train_colliding.Test(GetRoadTypeTram(t))) return true;
					return false;
				};

				if (!is_usable_crossing(ti->tile)) {
					/* Do not draw crossing overlays */
				} else if (_settings_game.vehicle.adjacent_crossings) {
					const Axis axis = GetCrossingRoadAxis(ti->tile);
					const DiagDirection dir1 = AxisToDiagDir(axis);
					const DiagDirection dir2 = ReverseDiagDir(dir1);
					DiagDirections adjacent_diagdirs{};
					for (DiagDirection dir : { dir1, dir2 }) {
						const TileIndex t = TileAddByDiagDir(ti->tile, dir);
						if (t < Map::Size() && IsLevelCrossingTile(t) && GetCrossingRoadAxis(t) == axis && is_usable_crossing(t)) {
							adjacent_diagdirs.Set(dir);
						}
					}

					switch (adjacent_diagdirs.base()) {
						case DiagDirections{}.base():
							DrawRailTileSeq(ti, &_crossing_layout, TransparencyOption::Catenary, rail, 0, PAL_NONE);
							break;

						case DiagDirections{DiagDirection::NE}.base():
							DrawRailTileSeq(ti, &_crossing_layout_SW, TransparencyOption::Catenary, rail, 0, PAL_NONE);
							break;

						case DiagDirections{DiagDirection::SE}.base():
							DrawRailTileSeq(ti, &_crossing_layout_NW, TransparencyOption::Catenary, rail, 0, PAL_NONE);
							break;

						case DiagDirections{DiagDirection::SW}.base():
							DrawRailTileSeq(ti, &_crossing_layout_NE, TransparencyOption::Catenary, rail, 0, PAL_NONE);
							break;

						case DiagDirections{DiagDirection::NW}.base():
							DrawRailTileSeq(ti, &_crossing_layout_SE, TransparencyOption::Catenary, rail, 0, PAL_NONE);
							break;

						default:
							/* Show no sprites */
							break;
					}
				} else {
					DrawRailTileSeq(ti, &_crossing_layout, TransparencyOption::Catenary, rail, 0, PAL_NONE);
				}
			} else if (draw_pbs || tram_rti != nullptr || road_rti->UsesOverlay()) {
				/* Add another rail overlay, unless there is only the base road sprite. */
				pal = draw_pbs ? PALETTE_CRASH : PAL_NONE;
				SpriteID rail = GetCrossingRoadAxis(ti->tile) == Axis::Y ? GetRailTypeInfo(GetRailType(ti->tile))->base_sprites.single_x : GetRailTypeInfo(GetRailType(ti->tile))->base_sprites.single_y;
				DrawGroundSprite(rail, pal);
			}

			/* Draw road, tram catenary */
			DrawRoadCatenary(ti);

			/* Draw rail catenary */
			if (HasRailCatenaryDrawn(GetRailType(ti->tile))) DrawRailCatenary(ti);

			break;
		}

		default:
		case RoadTileType::Depot: {
			if (ti->tileh != SLOPE_FLAT) DrawFoundation(ti, Foundation::Leveled);

			PaletteID palette = GetCompanyPalette(GetTileOwner(ti->tile));

			RoadType road_rt = GetRoadTypeRoad(ti->tile);
			RoadType tram_rt = GetRoadTypeTram(ti->tile);
			const RoadTypeInfo *rti = GetRoadTypeInfo(road_rt == INVALID_ROADTYPE ? tram_rt : road_rt);

			int relocation = GetCustomRoadSprite(rti, ti->tile, RoadSpriteType::Depot);
			bool default_gfx = relocation == 0;
			if (default_gfx) {
				if (rti->flags.Test(RoadTypeFlag::Catenary)) {
					if (_loaded_newgrf_features.tram == TramDepotReplacement::WithTrack && road_rt == INVALID_ROADTYPE && !rti->UsesOverlay()) {
						/* Sprites with track only work for default tram */
						relocation = SPR_TRAMWAY_DEPOT_WITH_TRACK - SPR_ROAD_DEPOT;
						default_gfx = false;
					} else {
						/* Sprites without track are always better, if provided */
						relocation = SPR_TRAMWAY_DEPOT_NO_TRACK - SPR_ROAD_DEPOT;
					}
				}
			} else {
				relocation -= SPR_ROAD_DEPOT;
			}

			DiagDirection dir = GetRoadDepotDirection(ti->tile);
			const std::optional<DepotLook> look = NarrowRoadDepotLook(default_gfx, relocation);
			const DrawTileSprites *dts = look.has_value() ? &GetNarrowDepotLayout(*look, dir) : &_road_depot[dir];
			DrawGroundSprite(dts->ground.sprite, PAL_NONE);

			if (default_gfx) {
				uint offset = GetRoadSpriteOffset(SLOPE_FLAT, DiagDirToRoadBits(dir));
				if (rti->UsesOverlay()) {
					SpriteID ground = GetCustomRoadSprite(rti, ti->tile, RoadSpriteType::Overlay);
					if (ground != 0) DrawGroundSprite(ground + offset, PAL_NONE);
				} else if (road_rt == INVALID_ROADTYPE) {
					DrawGroundSprite(SPR_TRAMWAY_OVERLAY + offset, PAL_NONE);
				}
			}
			DrawAllRoadCasts(ti);

			DrawRailTileSeq(ti, dts, TransparencyOption::Buildings, look.has_value() ? 0 : relocation, 0, palette);
			if (look.has_value()) DrawDepotFuelTank(ti, *look, dir);
			break;
		}
	}
	DrawBridgeMiddle(ti);
}

/**
 * Draw the road depot sprite.
 * @param x   The x offset to draw at.
 * @param y   The y offset to draw at.
 * @param dir The direction the depot must be facing.
 * @param rt  The road type of the depot to draw.
 */
void DrawRoadDepotSprite(int x, int y, DiagDirection dir, RoadType rt)
{
	PaletteID palette = GetCompanyPalette(_local_company);

	const RoadTypeInfo *rti = GetRoadTypeInfo(rt);
	int relocation = GetCustomRoadSprite(rti, INVALID_TILE, RoadSpriteType::Depot);
	bool default_gfx = relocation == 0;
	if (default_gfx) {
		if (rti->flags.Test(RoadTypeFlag::Catenary)) {
			if (_loaded_newgrf_features.tram == TramDepotReplacement::WithTrack && RoadTypeIsTram(rt) && !rti->UsesOverlay()) {
				/* Sprites with track only work for default tram */
				relocation = SPR_TRAMWAY_DEPOT_WITH_TRACK - SPR_ROAD_DEPOT;
				default_gfx = false;
			} else {
				/* Sprites without track are always better, if provided */
				relocation = SPR_TRAMWAY_DEPOT_NO_TRACK - SPR_ROAD_DEPOT;
			}
		}
	} else {
		relocation -= SPR_ROAD_DEPOT;
	}

	const std::optional<DepotLook> look = NarrowRoadDepotLook(default_gfx, relocation);
	const DrawTileSprites *dts = look.has_value() ? &GetNarrowDepotLayout(*look, dir) : &_road_depot[dir];
	DrawSprite(dts->ground.sprite, PAL_NONE, x, y);

	if (default_gfx) {
		uint offset = GetRoadSpriteOffset(SLOPE_FLAT, DiagDirToRoadBits(dir));
		if (rti->UsesOverlay()) {
			SpriteID ground = GetCustomRoadSprite(rti, INVALID_TILE, RoadSpriteType::Overlay);
			if (ground != 0) DrawSprite(ground + offset, PAL_NONE, x, y);
		} else if (RoadTypeIsTram(rt)) {
			DrawSprite(SPR_TRAMWAY_OVERLAY + offset, PAL_NONE, x, y);
		}
	}

	DrawRailTileSeqInGUI(x, y, dts, look.has_value() ? 0 : relocation, 0, palette);
	if (look.has_value()) DrawDepotFuelTankInGUI(x, y, *look, dir, palette);
}

/**
 * Updates cached nearest town for all road tiles
 * @param invalidate are we just invalidating cached data?
 * @pre invalidate == true implies _generating_world == true
 * @return Whether any road tiles were updated.
 */
bool UpdateNearestTownForRoadTiles(bool invalidate)
{
	assert(!invalidate || _generating_world);

	bool found = false;

	for (TileIndex t(0); t < Map::Size(); t++) {
		if (IsTileType(t, TileType::Road) && !IsRoadDepot(t) && !HasTownOwnedRoad(t)) {
			TownID tid = TownID::Invalid();
			if (!invalidate) {
				const Town *town = CalcClosestTownFromTile(t);
				if (town != nullptr) tid = town->index;
			}
			SetTownIndex(t, tid);
			found = true;
		}
	}

	return found;
}

/**
 * Bring road tiles up to date after a town is founded outside world generation.
 * Road tiles now nearer to it point at it, as a full recount would set them, and the one-way state around its own roads is refreshed.
 * @param town The new town.
 */
void UpdateRoadTilesForNewTown(const Town *town)
{
	_defer_update_road_cache_one_way_state = true;
	for (TileIndex t(0); t < Map::Size(); t++) {
		if (!IsTileType(t, TileType::Road) || IsRoadDepot(t)) continue;
		if (HasTownOwnedRoad(t)) {
			if (GetTownIndex(t) == town->index) UpdateRoadCachedOneWayStatesAroundTile(t);
			continue;
		}
		const Town *nearest = Town::GetIfValid(GetTownIndex(t));
		if (nearest == nullptr) {
			SetTownIndex(t, CalcClosestTownFromTile(t)->index);
			continue;
		}
		/* The town k-d tree breaks ties by the lower town ID. */
		const uint distance_old = DistanceManhattan(t, nearest->xy);
		const uint distance_new = DistanceManhattan(t, town->xy);
		if (distance_new < distance_old || (distance_new == distance_old && town->index < nearest->index)) SetTownIndex(t, town->index);
	}
	FlushDeferredUpdateRoadCachedOneWayStates();
}

/** @copydoc GetSlopePixelZProc */
static int GetSlopePixelZ_Road(TileIndex tile, uint x, uint y, [[maybe_unused]] bool ground_vehicle)
{

	if (IsNormalRoad(tile)) {
		auto [tileh, z] = GetTilePixelSlope(tile);
		if (tileh == SLOPE_FLAT) return z;

		Foundation f = GetNormalRoadFoundation(tile, tileh);
		z += ApplyPixelFoundationToSlope(f, tileh);
		return z + GetPartialPixelZ(x & 0xF, y & 0xF, tileh);
	} else {
		return GetTileMaxPixelZ(tile);
	}
}

/** @copydoc GetFoundationProc */
static Foundation GetFoundation_Road(TileIndex tile, Slope tileh)
{
	if (IsNormalRoad(tile)) {
		return GetNormalRoadFoundation(tile, tileh);
	} else {
		return FlatteningFoundation(tileh);
	}
}

static const Roadside _town_road_types[][2] = {
	{ Roadside::Grass,        Roadside::Grass },
	{ Roadside::Paved,        Roadside::Paved },
	{ Roadside::Paved,        Roadside::Paved },
	{ Roadside::Trees,        Roadside::Trees },
	{ Roadside::StreetLights, Roadside::Paved }
};

static_assert(lengthof(_town_road_types) == NUM_HOUSE_ZONES);

static const Roadside _town_road_types_2[][2] = {
	{ Roadside::Grass,        Roadside::Grass },
	{ Roadside::Paved,        Roadside::Paved },
	{ Roadside::StreetLights, Roadside::Paved },
	{ Roadside::StreetLights, Roadside::Paved },
	{ Roadside::StreetLights, Roadside::Paved }
};

static_assert(lengthof(_town_road_types_2) == NUM_HOUSE_ZONES);


static void TileLoop_Road(TileIndex tile)
{
	/* A dead piece a vehicle stood on, or one an older save holds, goes at the end of this tick. */
	if (DeadRoadHalfPieces(tile) != TRACK_BIT_NONE) _dead_half_piece_checks.push_back(tile);

	switch (_settings_game.game_creation.landscape) {
		case LandscapeType::Arctic: {
			const int snowline = GetSnowLine();
			int tile_z = TileHeight(tile);
			if (tile_z - 1 <= snowline && tile_z + 1 > snowline) {
				/* Possible tile heights is in range of snowline, calculate exact value: base height of road (with foundation applied). */
				std::tie(std::ignore, tile_z) = GetFoundationSlope(tile);
			}
			if (IsOnSnowOrDesert(tile) != (tile_z > snowline)) {
				ToggleSnowOrDesert(tile);
				MarkTileDirtyByTile(tile);
			}
			break;
		}

		case LandscapeType::Tropic:
			if (GetTropicZone(tile) == TropicZone::Desert && !IsOnSnowOrDesert(tile)) {
				ToggleSnowOrDesert(tile);
				MarkTileDirtyByTile(tile);
			}
			break;

		default:
			break;
	}

	if (IsRoadDepot(tile)) return;

	const Town *t = ClosestTownFromTile(tile, UINT_MAX);
	if (!HasRoadWorks(tile)) {
		HouseZone grp = HouseZone::TownEdge;

		if (t != nullptr) {
			grp = GetTownRadiusGroup(t, tile);

			/* Show an animation to indicate road work */
			if ((t->road_build_months != 0 || Chance16(_settings_game.economy.random_road_reconstruction, 1000)) &&
					(DistanceManhattan(t->xy, tile) < 8 || grp != HouseZone::TownEdge) &&
					IsNormalRoad(tile) && !HasAtMostOneBit(GetAllRoadBits(tile)) && !IsMotorwayRoadType(GetRoadTypeRoad(tile)) && !HasRoadHalfPieces(tile) &&
					!IsRoadJunctionAcross(tile)) {
				if (std::get<Slope>(GetFoundationSlope(tile)) == SLOPE_FLAT && EnsureNoVehicleOnGround(tile).Succeeded() && Chance16(1, 40)) {
					StartRoadWorks(tile);
					/* A piece end beside it spreads into a plain straight only, so its vehicles take the new table. */
					HalfPieceNeighboursChanged(tile);

					if (_settings_client.sound.ambient) SndPlayTileFx(SND_21_ROAD_WORKS, tile);
					CreateEffectVehicleAbove(
						TileX(tile) * TILE_SIZE + 7,
						TileY(tile) * TILE_SIZE + 7,
						0,
						EV_BULLDOZER);
					MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
					return;
				}
			}
		}

		/* A village keeps grass verges up to its centre (DESIGN.md Town generation). */
		if (t != nullptr && KeepsCountryVerge(t, GetRoadside(tile))) grp = HouseZone::TownEdge;

		{
			/* Adjust road ground type depending on 'grp' (grp is the distance to the center) */
			const Roadside *new_rs = (_settings_game.game_creation.landscape == LandscapeType::Toyland) ? _town_road_types_2[to_underlying(grp)] : _town_road_types[to_underlying(grp)];
			Roadside cur_rs = GetRoadside(tile);

			/* We have our desired type, do nothing */
			if (cur_rs == new_rs[0]) return;

			/* We have the pre-type of the desired type, switch to the desired type */
			if (cur_rs == new_rs[1]) {
				cur_rs = new_rs[0];
			/* We have barren land, install the pre-type */
			} else if (cur_rs == Roadside::Barren) {
				cur_rs = new_rs[1];
			/* We're totally off limits, remove any installation and make barren land */
			} else {
				cur_rs = Roadside::Barren;
			}
			SetRoadside(tile, cur_rs);
			MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
		}
	} else if (IncreaseRoadWorksCounter(tile)) {
		TerminateRoadWorks(tile);
		HalfPieceNeighboursChanged(tile);

		if (_settings_game.economy.mod_road_rebuild) {
			/* Generate a nicer town surface */
			RoadBits old_rb = GetAnyRoadBits(tile, RoadTramType::Road);
			RoadBits new_rb = CleanUpRoadBits(tile, old_rb);

			if (old_rb != new_rb) {
				RemoveRoad(tile, {DoCommandFlag::Execute, DoCommandFlag::Auto, DoCommandFlag::NoWater}, old_rb ^ new_rb, RoadTramType::Road, true);

				/* If new_rb is 0, there are now no road pieces left and the tile is no longer a road tile */
				if (new_rb.None()) {
					MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
					return;
				}
			}
		}

		/* Possibly change road type. Streets and main roads keep theirs, since the tile can't tell which it is. */
		if (GetRoadOwner(tile, RoadTramType::Road) == OWNER_TOWN && !IsTownRoadType(GetRoadTypeRoad(tile))) {
			SetRoadType(tile, RoadTramType::Road, GetTownStreetRoadType());
		}

		MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
	}
}

/** @copydoc ClickTileProc */
static bool ClickTile_Road(TileIndex tile)
{
	if (!IsRoadDepot(tile)) return false;

	ShowDepotWindow(tile, VehicleType::Road);
	return true;
}

/* Converts RoadBits to TrackBits */
extern const TrackBits _road_trackbits[16] = {
	TRACK_BIT_NONE,                                  // ROAD_NONE
	TRACK_BIT_NONE,                                  // RoadBit::NW
	TRACK_BIT_NONE,                                  // RoadBit::SW
	TRACK_BIT_LEFT,                                  // ROAD_W
	TRACK_BIT_NONE,                                  // RoadBit::SE
	TRACK_BIT_Y,                                     // ROAD_Y
	TRACK_BIT_LOWER,                                 // ROAD_S
	TRACK_BIT_LEFT | TRACK_BIT_LOWER | TRACK_BIT_Y,  // ROAD_Y | RoadBit::SW
	TRACK_BIT_NONE,                                  // RoadBit::NE
	TRACK_BIT_UPPER,                                 // ROAD_N
	TRACK_BIT_X,                                     // ROAD_X
	TRACK_BIT_LEFT | TRACK_BIT_UPPER | TRACK_BIT_X,  // ROAD_X | RoadBit::NW
	TRACK_BIT_RIGHT,                                 // ROAD_E
	TRACK_BIT_RIGHT | TRACK_BIT_UPPER | TRACK_BIT_Y, // ROAD_Y | RoadBit::NE
	TRACK_BIT_RIGHT | TRACK_BIT_LOWER | TRACK_BIT_X, // ROAD_X | RoadBit::SE
	TRACK_BIT_ALL,                                   // ROAD_ALL
};

/** The height of piece tile @p t, levelled by its foundation, at the corner where its edge @p edge starts, which its piece there keeps level. */
static int RoadHalfPieceEdgeZ(TileIndex t, DiagDirection edge)
{
	static constexpr Corner edge_corners[] = {CORNER_N, CORNER_E, CORNER_S, CORNER_W};
	auto [tileh, z] = GetTileSlopeZ(t);
	z += ApplyFoundationToSlope(GetRoadHalfFoundation(tileh, GetRoadHalfPieces(t)), tileh);
	return z + GetSlopeZInCorner(tileh, edge_corners[to_underlying(edge)]);
}

/**
 * Whether the tile across edge @p edge of piece tile @p t takes half the bend of the piece's end there, and how
 * (DESIGN.md Diagonal roads, Map). Read from the map only.
 * @param t A tile with half-tile pieces.
 * @param edge An edge its piece meets, whose line does not run on across it.
 * @return IntoStraight or IntoV where the tile across takes half, else Diagonal: straight to the edge.
 */
static RoadPieceEnd RoadHalfPieceSpreadAcross(TileIndex t, DiagDirection edge)
{
	const TileIndex beyond = TileAddByDiagDir(t, edge);
	if (!IsValidTile(beyond) || !IsNormalRoadTile(beyond)) return RoadPieceEnd::Diagonal;
	if (!RoadTypesDrawAlike(GetRoadTypeRoad(beyond), GetRoadTypeRoad(t))) return RoadPieceEnd::Diagonal;
	const DiagDirection back = ReverseDiagDir(edge);
	if (HasRoadHalfPieces(beyond)) {
		/* A junction's elements run straight to their edges, so no V bends into or out of one. */
		if (IsRoadHalfPieceJunctionTile(t) || IsRoadHalfPieceJunctionTile(beyond)) return RoadPieceEnd::Diagonal;
		const TrackBits across = GetRoadHalfPieces(beyond) & RoadHalfPiecesMeeting(DiagDirToRoadBits(back));
		if (across == TRACK_BIT_NONE) return RoadPieceEnd::Diagonal;
		const DiagDirection (&across_edges)[2] = ROAD_HALF_PIECE_EDGES[FindFirstTrack(across) - TRACK_UPPER];
		const DiagDirection across_other = across_edges[0] == back ? across_edges[1] : across_edges[0];
		/* A single piece open at its other end bends into a V as a run's piece does, so both sides of the V agree. */
		const bool across_open = HasExactlyOneBit(GetRoadHalfPieces(beyond)) && !IsLoneRoadHalfPieceTile(beyond);
		if (!RoadHalfPieceContinuesAcross(beyond, across_other) && !across_open) return RoadPieceEnd::Diagonal;
		return RoadHalfPieceEdgeZ(beyond, back) == RoadHalfPieceEdgeZ(t, edge) ? RoadPieceEnd::IntoV : RoadPieceEnd::Diagonal;
	}
	const RoadBits straight = DiagDirToAxis(edge) == Axis::X ? ROAD_X : ROAD_Y;
	if (GetRoadBits(beyond, RoadTramType::Road) != straight || GetRoadBits(beyond, RoadTramType::Tram) != ROAD_NONE) return RoadPieceEnd::Diagonal;
	if (HasRoadWorks(beyond) || DrawsMotorwayPeelRoad(beyond)) return RoadPieceEnd::Diagonal;
	auto [tileh, z] = GetTileSlopeZ(beyond);
	if (tileh != SLOPE_FLAT || z != RoadHalfPieceEdgeZ(t, edge)) return RoadPieceEnd::Diagonal;
	return RoadPieceEnd::IntoStraight;
}

/**
 * The end kinds of piece @p track on @p t at its first and second edge (DESIGN.md Diagonal roads, Map), the one place
 * they are read off the map. An end runs on into the opposite parallel piece, caps at its junction's joint, spreads its
 * bend into the tile across where that takes half and the tile's line goes on somewhere, meets a piece there diagonal,
 * or stops open where no road meets it. Else it tapers square when its other end runs on, stops open or caps, and runs
 * diagonal to the edge when neither end goes anywhere.
 * @param t A tile with half-tile road pieces.
 * @param track One of its corner tracks.
 */
std::array<RoadPieceEnd, 2> GetRoadPieceEnds(TileIndex t, Track track)
{
	if (IsLoneRoadHalfPieceTile(t) || IsLoneRoadHalfPiecePairTile(t)) return {RoadPieceEnd::StockCorner, RoadPieceEnd::StockCorner};
	const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER];
	const bool junction = IsRoadHalfPieceJunctionTile(t);
	const bool line_on = RoadHalfPieceLineGoesOn(t, track);
	if (!junction && !line_on) return {RoadPieceEnd::Diagonal, RoadPieceEnd::Diagonal};
	std::array<RoadPieceEnd, 2> ends;
	std::array<bool, 2> undecided{};
	for (uint end = 0; end < 2; end++) {
		const DiagDirection edge = edges[end];
		if (RoadHalfPieceRunsOnAcross(t, track, edge)) {
			ends[end] = RoadPieceEnd::RunOn;
		} else if (junction && edge == GetRoadHalfPieceJoint(t)) {
			ends[end] = RoadHalfPieceContinuesAcross(t, edge) ? RoadPieceEnd::CappedThrough : RoadPieceEnd::Capped;
		} else if (const RoadPieceEnd spread = line_on ? RoadHalfPieceSpreadAcross(t, edge) : RoadPieceEnd::Diagonal; spread != RoadPieceEnd::Diagonal) {
			ends[end] = spread;
		} else if (HalfPieceDiagonalAcross(t, edge)) {
			ends[end] = RoadPieceEnd::Diagonal;
		} else if (HalfPieceEndOpen(t, edge)) {
			ends[end] = RoadPieceEnd::Open;
		} else {
			undecided[end] = true;
		}
	}
	for (uint end = 0; end < 2; end++) {
		if (!undecided[end]) continue;
		const RoadPieceEnd other = ends[1 - end];
		const bool tapers = !undecided[1 - end] && (other == RoadPieceEnd::RunOn || other == RoadPieceEnd::Open || other == RoadPieceEnd::Capped || other == RoadPieceEnd::CappedThrough);
		ends[end] = tapers ? RoadPieceEnd::Taper : RoadPieceEnd::Diagonal;
	}
	return ends;
}

/**
 * The bent halves of a straight road tile: at each edge, the piece across whose end spreads its bend into the tile.
 * Vehicles read it each step, so it leaves early on the tile's own road bits and the neighbour's tile type.
 * @param t Any tile.
 * @return By edge, the piece's track on the tile across, else INVALID_TRACK. All INVALID_TRACK off a plain straight.
 */
RoadStraightBends GetRoadStraightBends(TileIndex t)
{
	RoadStraightBends bends;
	bends.fill(INVALID_TRACK);
	if (!IsNormalRoadTile(t)) return bends;
	const RoadBits bits = GetRoadBits(t, RoadTramType::Road);
	if (bits != ROAD_X && bits != ROAD_Y) return bends;
	const DiagDirection first = bits == ROAD_X ? DiagDirection::NE : DiagDirection::SE;
	for (DiagDirection edge : {first, ReverseDiagDir(first)}) {
		const TileIndex beyond = TileAddByDiagDir(t, edge);
		if (!IsValidTile(beyond) || !IsTileType(beyond, TileType::Road) || !IsNormalRoad(beyond) || !HasRoadHalfPieces(beyond)) continue;
		const DiagDirection back = ReverseDiagDir(edge);
		const TrackBits across = GetRoadHalfPieces(beyond) & RoadHalfPiecesMeeting(DiagDirToRoadBits(back));
		if (across == TRACK_BIT_NONE) continue;
		const Track track = FindFirstTrack(across);
		const uint end = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER][0] == back ? 0 : 1;
		if (GetRoadPieceEnds(beyond, track)[end] == RoadPieceEnd::IntoStraight) bends[to_underlying(edge)] = track;
	}
	return bends;
}

/**
 * Leave out of @p trackdirs those against way @p way of piece @p track on its edge @p edge: every trackdir through that
 * edge, the piece's own and a junction's turn or branch, must run the piece's way there.
 */
static TrackdirBits RoadHalfPieceEdgeWayTrackdirs(Track track, DisallowedRoadDirections way, DiagDirection edge, TrackdirBits trackdirs)
{
	const TrackdirBits allowed = static_cast<TrackdirBits>(TrackToTrackBits(track) * DRD_TO_MULTIPLIER[way.base()]);
	const Trackdir out = TrackdirToExitdir(TrackToTrackdir(track)) == edge ? TrackToTrackdir(track) : ReverseTrackdir(TrackToTrackdir(track));
	const bool out_ok = HasBit(allowed, out);
	const bool in_ok = HasBit(allowed, ReverseTrackdir(out));
	TrackdirBits kept = trackdirs;
	for (Trackdir td : SetTrackdirBitIterator(trackdirs)) {
		if ((!out_ok && TrackdirToExitdir(td) == edge) || (!in_ok && TrackdirToExitdir(ReverseTrackdir(td)) == edge)) ClrBit(kept, td);
	}
	return kept;
}

/**
 * The way piece @p track of @p t runs (DESIGN.md Diagonal roads, One-way runs). A V corner's two pieces are one run, so
 * each reads the stored way on. A diagonal T keeps it on the piece that runs on across its joint, and its branch is
 * two-way, as a mixed tile's side road is.
 * @param t A tile with half-tile road pieces.
 * @param track One of its pieces.
 * @return The way read against that piece, DRD_NONE where it runs both ways.
 */
DisallowedRoadDirections GetRoadHalfPieceTrackWay(TileIndex t, Track track)
{
	const Track way_track = GetRoadHalfPieceWayTrack(t);
	if (way_track == INVALID_TRACK || !HasBit(GetRoadHalfPieces(t), track)) return DRD_NONE;
	if (IsRoadHalfPieceTTile(t) && GetRoadHalfPieceTRun(t) != track) return DRD_NONE;
	const DisallowedRoadDirections way = GetRoadHalfPieceWay(t);
	return track == way_track ? way : RoadHalfPieceVWay(t, way_track, way);
}

/**
 * Leave out of @p trackdirs those against the way set on a lone piece run's tile (DESIGN.md Diagonal roads, One-way
 * runs). Each piece with a way takes it at its far edge, so a mixed tile's side road and a T's branch stay two-way, and
 * a vehicle from either can only turn the run's way. A T's run goes on across the joint, which takes its way too. A
 * corner's joint leads on only where road beyond meets it. Else it is a stub no vehicle may drive into, since it cannot
 * turn back on a one-way piece.
 * @param t A tile whose piece carries a way.
 * @param trackdirs The tile's trackdirs.
 */
static TrackdirBits RoadHalfPieceWayTrackdirs(TileIndex t, TrackdirBits trackdirs)
{
	const bool junction = IsRoadHalfPieceJunctionTile(t);
	bool joint_open = false;
	if (IsRoadHalfPieceMixedTile(t)) {
		joint_open = true;
	} else if (IsRoadHalfPieceVTile(t) && !IsRoadHalfPieceTTile(t)) {
		const DiagDirection joint = GetRoadHalfPieceJoint(t);
		const TileIndex beyond = TileAddByDiagDir(t, joint);
		joint_open = IsValidTile(beyond) && MayHaveRoad(beyond) && GetAnyRoadBits(beyond, RoadTramType::Road).Any(DiagDirToRoadBits(ReverseDiagDir(joint)));
	}
	TrackdirBits kept = trackdirs;
	for (Track piece : SetTrackBitIterator(GetRoadHalfPieces(t))) {
		const DisallowedRoadDirections way = GetRoadHalfPieceTrackWay(t, piece);
		if (way.None()) continue;
		for (DiagDirection edge : ROAD_HALF_PIECE_EDGES[piece - TRACK_UPPER]) {
			if (junction && joint_open && edge == GetRoadHalfPieceJoint(t)) continue;
			kept = RoadHalfPieceEdgeWayTrackdirs(piece, way, edge, kept);
		}
	}
	return kept;
}

/** The trackdirs a pair's carriageways run, one per piece on the driver's side, as a dual carriageway drives. */
static TrackdirBits RoadHalfPiecePairDriverSide()
{
	return _settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right ? RIGHT_TURNS : LEFT_TURNS;
}

/**
 * The trackdirs a pair's carriageways run, one per piece: a motorway pair's the ways it stored, any other's by the
 * driver's side.
 */
static TrackdirBits RoadHalfPiecePairTrackdirs(TileIndex t)
{
	const TrackBits pieces = GetRoadHalfPieces(t);
	const DisallowedRoadDirections way = GetRoadHalfPiecePairWay(t);
	if (way != DRD_NORTHBOUND && way != DRD_SOUTHBOUND) return TrackBitsToTrackdirBits(pieces) & RoadHalfPiecePairDriverSide();
	const Trackdir first = TrackToTrackdir(FindFirstTrack(pieces));
	const Trackdir second = TrackToTrackdir(FindFirstTrack(KillFirstBit(pieces)));
	/* The carriageways run opposite ways, so where the first runs its trackdir 8 to 13 the second runs its 0 to 5. */
	if (way == DRD_SOUTHBOUND) return TrackdirToTrackdirBits(ReverseTrackdir(first)) | TrackdirToTrackdirBits(second);
	return TrackdirToTrackdirBits(first) | TrackdirToTrackdirBits(ReverseTrackdir(second));
}

/** The way a lone piece's tile stores so that only @p along runs on it, in GetRoadHalfPieceWay's encoding. */
static DisallowedRoadDirections RoadHalfPieceWayAlong(Trackdir along)
{
	return along >= TRACKDIR_X_SW ? DRD_SOUTHBOUND : DRD_NORTHBOUND;
}

/**
 * The ways a dual carriageway of half-tile pieces (DESIGN.md Diagonal roads) or a lone run set one way lets vehicles
 * drive a tile. A piece with a way set takes it, on a junction tile with its turns. Each piece of a pair carries one
 * way, as RoadHalfPiecePairTrackdirs gives it. A single piece between pair tiles carries its carriageway's way on, since
 * each carriageway runs alternately through pair tiles and single ones.
 * @param t A tile.
 * @return The trackdirs, none where a way set both ways bars them all, or no value where the tile's pieces run both
 *         ways or it has none.
 */
std::optional<TrackdirBits> GetRoadHalfPieceOneWayTrackdirs(TileIndex t)
{
	if (!IsRoadHalfPieceTile(t)) return std::nullopt;
	if (GetRoadHalfPieceWay(t).Any() && GetRoadHalfPieceWayTrack(t) != INVALID_TRACK) {
		const TrackBits tracks = IsRoadHalfPieceJunctionTile(t) ? _road_trackbits[GetRoadBits(t, RoadTramType::Road).base()] : GetRoadHalfPieces(t);
		return RoadHalfPieceWayTrackdirs(t, TrackBitsToTrackdirBits(tracks));
	}
	if (IsRoadHalfPieceJunctionTile(t)) return std::nullopt;
	const TrackBits pieces = GetRoadHalfPieces(t);
	if (IsRoadHalfPiecePairTile(t)) return RoadHalfPiecePairTrackdirs(t);

	const Track piece = FindFirstTrack(pieces);
	const RoadBits edges = RoadHalfPiecesToRoadBits(pieces);
	TrackdirBits way = TrackBitsToTrackdirBits(pieces);
	bool beside_pair = false;
	for (DiagDirection edge : EnumRange(DiagDirection::End)) {
		if (!edges.Any(DiagDirToRoadBits(edge))) continue;
		const TileIndex beyond = TileAddByDiagDir(t, edge);
		if (!IsValidTile(beyond) || !IsRoadHalfPiecePairTile(beyond)) continue;
		const TrackBits across = GetRoadHalfPieces(beyond) & RoadHalfPiecesMeeting(DiagDirToRoadBits(ReverseDiagDir(edge)));
		if (across == TRACK_BIT_NONE) continue;
		beside_pair = true;
		const Trackdir across_way = FindFirstTrackdir(TrackBitsToTrackdirBits(across) & RoadHalfPiecePairTrackdirs(beyond));
		const Trackdir toward = TrackdirToExitdir(TrackToTrackdir(piece)) == edge ? TrackToTrackdir(piece) : ReverseTrackdir(TrackToTrackdir(piece));
		const bool inbound = TrackdirToExitdir(across_way) == ReverseDiagDir(edge);
		way &= TrackdirToTrackdirBits(inbound ? ReverseTrackdir(toward) : toward);
	}
	/* Two pairs that disagree, as where carriageways meet head on, leave the piece two-way. */
	if (!beside_pair || way == TRACKDIR_BIT_NONE) return std::nullopt;
	return way;
}

/**
 * The trackdirs a road vehicle that drove @p td to an edge of tile @p t may turn back onto there, where @p t is a piece
 * junction tile with a way set (DESIGN.md Diagonal roads, One-way runs): its own element's reverse alone, so it never
 * turns back onto the run beside a two-way element. The path finder and the vehicle both read it.
 * @param t A tile.
 * @param td The trackdir driven to the edge.
 * @return The trackdirs, or no value where the tile's trackdirs that reach back across the edge decide.
 */
std::optional<TrackdirBits> GetRoadHalfPieceTurnBackTrackdirs(TileIndex t, Trackdir td)
{
	if (!IsRoadHalfPieceJunctionTile(t) || !GetRoadHalfPieceOneWayTrackdirs(t).has_value()) return std::nullopt;
	return GetTileTrackdirBits(t, TransportType::Road, RoadTramType::Road) & TrackdirToTrackdirBits(ReverseTrackdir(td));
}

/**
 * The trackdirs of normal road tile @p tile for @p rtt from @p side, as GetTileTrackStatus_Road gives them, or with
 * @p through_works as if its road works were done.
 */
static TrackdirBits NormalRoadTrackdirs(TileIndex tile, RoadTramType rtt, DiagDirection side, bool through_works)
{
	TrackdirBits trackdirbits = TRACKDIR_BIT_NONE;
	const TrackdirBits no_exit_turns[4] = {
		TRACKDIR_BIT_RIGHT_S | TRACKDIR_BIT_LOWER_E, // ROAD_NW
		TRACKDIR_BIT_RIGHT_N | TRACKDIR_BIT_UPPER_E, // ROAD_SW
		TRACKDIR_BIT_LEFT_N  | TRACKDIR_BIT_UPPER_W, // ROAD_SE
		TRACKDIR_BIT_LEFT_S  | TRACKDIR_BIT_LOWER_W  // ROAD_NE
	};

	const bool works = HasRoadWorks(tile) && !through_works;
	const RoadBits bits = GetRoadBits(tile, rtt);

	/* no roadbit at this side of tile, return 0 */
	if (side != DiagDirection::Invalid && !DiagDirToRoadBits(side).Any(bits)) return TRACKDIR_BIT_NONE;

	/* Half-tile pieces drive only their own tracks, where a pair's road bits would read as a crossroads. A
	 * junction drives the stock T junction's, the extra one turning at its joint (DESIGN.md Diagonal roads). */
	const TrackBits road_tracks = HasRoadHalfPieces(tile) && !IsRoadHalfPieceJunctionTile(tile) ? GetRoadHalfPieces(tile) : _road_trackbits[bits.base()];
	if (rtt == RoadTramType::Road) {
		const std::optional<TrackdirBits> carriageway = GetRoadHalfPieceOneWayTrackdirs(tile);
		if (carriageway.has_value()) return works ? TRACKDIR_BIT_NONE : *carriageway;
	}
	if (works) return TRACKDIR_BIT_NONE;
	RoadCachedOneWayState rcows = (rtt == RoadTramType::Tram) ? RCOWS_NORMAL : GetRoadCachedOneWayState(tile);
	switch (rcows) {
		case RCOWS_NORMAL:
		case RCOWS_NON_JUNCTION_A:
		case RCOWS_NON_JUNCTION_B:
		case RCOWS_NO_ACCESS:
			trackdirbits = static_cast<TrackdirBits>(road_tracks * DRD_TO_MULTIPLIER[rcows]);
			break;

		case RCOWS_SIDE_JUNCTION:
		case RCOWS_SIDE_JUNCTION_NO_EXIT:
		case RCOWS_SIDE_JUNCTION_FAR:
		case RCOWS_SIDE_JUNCTION_FAR_NO_EXIT: {
			/* A far side junction turns across its own road to leave and join, so the other turns are the ones that run against its traffic. */
			const bool distant = rcows == RCOWS_SIDE_JUNCTION_FAR || rcows == RCOWS_SIDE_JUNCTION_FAR_NO_EXIT;
			const bool kerb_right = _settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right;
			trackdirbits = static_cast<TrackdirBits>((road_tracks * 0x101) & ~(kerb_right != distant ? LEFT_TURNS : RIGHT_TURNS));
			if (rcows == RCOWS_SIDE_JUNCTION_NO_EXIT || rcows == RCOWS_SIDE_JUNCTION_FAR_NO_EXIT) trackdirbits &= ~no_exit_turns[FindFirstBit((bits ^ ROAD_ALL).base()) & 3];
			break;
		}

		default:
			NOT_REACHED();
	}
	return trackdirbits;
}

TrackdirBits RoadTrackdirsThroughWorks(TileIndex tile, DiagDirection side)
{
	if (!IsNormalRoadTile(tile) || !HasRoadWorks(tile)) return GetTileTrackStatus(tile, TransportType::Road, to_underlying(RoadTramType::Road), side).trackdirs;
	if (!HasTileRoadType(tile, RoadTramType::Road)) return TRACKDIR_BIT_NONE;
	return NormalRoadTrackdirs(tile, RoadTramType::Road, side, true);
}

/** @copydoc GetTileTrackStatusProc */
static TrackStatus GetTileTrackStatus_Road(TileIndex tile, TransportType mode, uint sub_mode, DiagDirection side)
{
	TrackdirBits trackdirbits = TRACKDIR_BIT_NONE;
	TrackdirBits red_signals = TRACKDIR_BIT_NONE; // crossing barred
	switch (mode) {
		case TransportType::Rail:
			if (IsLevelCrossing(tile)) trackdirbits = TrackBitsToTrackdirBits(GetCrossingRailBits(tile));
			break;

		case TransportType::Road: {
			RoadTramType rtt = static_cast<RoadTramType>(GB(sub_mode, 0, 8));
			if (!HasTileRoadType(tile, rtt)) break;
			switch (GetRoadTileType(tile)) {
				case RoadTileType::Normal:
					trackdirbits = NormalRoadTrackdirs(tile, rtt, side, false);
					break;

				case RoadTileType::Crossing: {
					Axis axis = GetCrossingRoadAxis(tile);

					if (side != DiagDirection::Invalid && axis != DiagDirToAxis(side)) break;

					trackdirbits = TrackBitsToTrackdirBits(AxisToTrackBits(axis));
					auto is_non_colliding = [&]() -> bool {
						uint8_t rtfield = GB(sub_mode, 8, 8);
						if (rtfield == 0) return false;
						RoadType rt = (RoadType)(rtfield - 1);
						return _roadtypes_non_train_colliding.Test(rt);
					};
					if (!(sub_mode & TTSSM_NO_RED_SIGNALS) && IsCrossingBarred(tile) && !is_non_colliding()) {
						red_signals = trackdirbits;
						if (TrainOnCrossing(tile)) break;

						auto mask_red_signal_bits_if_crossing_barred = [&](TileIndex t, TrackdirBits mask) {
							if (IsLevelCrossingTile(t) && IsCrossingBarred(t)) red_signals &= mask;
						};
						/* Check for blocked adjacent crossing to south, keep only southbound red signal trackdirs, allow northbound traffic */
						mask_red_signal_bits_if_crossing_barred(TileAddByDiagDir(tile, AxisToDiagDir(axis)), TRACKDIR_BIT_X_SW | TRACKDIR_BIT_Y_SE);
						/* Check for blocked adjacent crossing to north, keep only northbound red signal trackdirs, allow southbound traffic */
						mask_red_signal_bits_if_crossing_barred(TileAddByDiagDir(tile, ReverseDiagDir(AxisToDiagDir(axis))), TRACKDIR_BIT_X_NE | TRACKDIR_BIT_Y_NW);
					}
					break;
				}

				default:
				case RoadTileType::Depot: {
					DiagDirection dir = GetRoadDepotDirection(tile);

					if (side != DiagDirection::Invalid && side != dir) break;

					trackdirbits = TrackBitsToTrackdirBits(DiagDirToDiagTrackBits(dir));
					break;
				}
			}
			break;
		}

		default: break;
	}
	return {trackdirbits, red_signals};
}

static const StringID _road_tile_strings[] = {
	STR_LAI_ROAD_DESCRIPTION_ROAD,
	STR_LAI_ROAD_DESCRIPTION_ROAD,
	STR_LAI_ROAD_DESCRIPTION_ROAD,
	STR_LAI_ROAD_DESCRIPTION_ROAD_WITH_STREETLIGHTS,
	STR_LAI_ROAD_DESCRIPTION_ROAD,
	STR_LAI_ROAD_DESCRIPTION_TREE_LINED_ROAD,
	STR_LAI_ROAD_DESCRIPTION_ROAD,
	STR_LAI_ROAD_DESCRIPTION_ROAD,
};

/** @copydoc GetTileDescProc */
static void GetTileDesc_Road(TileIndex tile, TileDesc &td)
{
	Owner rail_owner = INVALID_OWNER;
	Owner road_owner = INVALID_OWNER;
	Owner tram_owner = INVALID_OWNER;

	RoadType road_rt = GetRoadTypeRoad(tile);
	RoadType tram_rt = GetRoadTypeTram(tile);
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

	switch (GetRoadTileType(tile)) {
		case RoadTileType::Crossing: {
			td.str = STR_LAI_ROAD_DESCRIPTION_ROAD_RAIL_LEVEL_CROSSING;
			rail_owner = GetTileOwner(tile);

			const RailTypeInfo *rti = GetRailTypeInfo(GetRailType(tile));
			td.railtype = rti->strings.name;
			td.rail_speed = rti->max_speed;

			break;
		}

		case RoadTileType::Depot:
			td.str = STR_LAI_ROAD_DESCRIPTION_ROAD_VEHICLE_DEPOT;
			td.build_date = Depot::GetByTile(tile)->build_date;
			break;

		default: {
			td.str = (road_rt != INVALID_ROADTYPE ? _road_tile_strings[to_underlying(GetRoadside(tile))] : STR_LAI_ROAD_DESCRIPTION_TRAMWAY);
			AddRoadLightTileDesc(tile, td);
			break;
		}
	}

	/* Now we have to discover, if the tile has only one owner or many:
	 *   - Find a first_owner of the tile. (Currently road or tram must be present, but this will break when the third type becomes available)
	 *   - Compare the found owner with the other owners, and test if they differ.
	 * Note: If road exists it will be the first_owner.
	 */
	Owner first_owner = (road_owner == INVALID_OWNER ? tram_owner : road_owner);
	bool mixed_owners = (tram_owner != INVALID_OWNER && tram_owner != first_owner) || (rail_owner != INVALID_OWNER && rail_owner != first_owner);

	if (mixed_owners) {
		/* Multiple owners */
		td.owner_type[0] = (rail_owner == INVALID_OWNER ? STR_NULL : STR_LAND_AREA_INFORMATION_RAIL_OWNER);
		td.owner[0] = rail_owner;
		td.owner_type[1] = (road_owner == INVALID_OWNER ? STR_NULL : STR_LAND_AREA_INFORMATION_ROAD_OWNER);
		td.owner[1] = road_owner;
		td.owner_type[2] = (tram_owner == INVALID_OWNER ? STR_NULL : STR_LAND_AREA_INFORMATION_TRAM_OWNER);
		td.owner[2] = tram_owner;
	} else {
		/* One to rule them all */
		td.owner[0] = first_owner;
	}
}

/**
 * Given the direction the road depot is pointing, this is the direction the
 * vehicle should be travelling in in order to enter the depot.
 */
static constexpr DiagDirectionIndexArray<Trackdir> _roadveh_enter_depot_dir{
	TRACKDIR_X_SW, TRACKDIR_Y_NW, TRACKDIR_X_NE, TRACKDIR_Y_SE
};

/** @copydoc VehicleEnterTileProc */
static VehicleEnterTileStates VehicleEnterTile_Road(Vehicle *v, TileIndex tile, [[maybe_unused]] int x, [[maybe_unused]] int y)
{
	switch (GetRoadTileType(tile)) {
		case RoadTileType::Depot: {
			if (v->type != VehicleType::Road) break;

			RoadVehicle *rv = RoadVehicle::From(v);
			if (rv->frame == RVC_DEPOT_STOP_FRAME &&
					_roadveh_enter_depot_dir[GetRoadDepotDirection(tile)] == rv->state) {
				rv->InvalidateImageCache();
				rv->state = RVSB_IN_DEPOT;
				rv->vehstatus.Set(VehState::Hidden);
				rv->direction = ReverseDir(rv->direction);
				if (rv->Next() == nullptr) VehicleEnterDepot(rv->First());
				rv->tile = tile;
				rv->UpdateIsDrawn();

				InvalidateWindowData(WindowClass::VehicleDepot, rv->tile.base());
				return VehicleEnterTileState::EnteredWormhole;
			}
			break;
		}

		case RoadTileType::Crossing: {
			if (v->type != VehicleType::Road) break;
			SetCrossingOccupiedByRoadVehicle(tile, true);
			SetBit(RoadVehicle::From(v->First())->rvflags, RVF_ON_LEVEL_CROSSING);
			break;
		}

		default: break;
	}
	return {};
}


/** @copydoc ChangeTileOwnerProc */
static void ChangeTileOwner_Road(TileIndex tile, Owner old_owner, Owner new_owner)
{
	if (IsRoadDepot(tile)) {
		if (GetTileOwner(tile) == old_owner) {
			if (new_owner == INVALID_OWNER) {
				Command<Commands::LandscapeClear>::Do({DoCommandFlag::Execute, DoCommandFlag::Bankrupt}, tile);
			} else {
				/* A road depot has two road bits. No need to dirty windows here, we'll redraw the whole screen anyway. */
				RoadType rt = GetRoadTypeRoad(tile);
				if (rt == INVALID_ROADTYPE) rt = GetRoadTypeTram(tile);
				Company::Get(old_owner)->infrastructure.road[rt] -= 2;
				Company::Get(new_owner)->infrastructure.road[rt] += 2;

				SetTileOwner(tile, new_owner);
				for (RoadTramType rtt : ROADTRAMTYPES_ALL) {
					if (GetRoadOwner(tile, rtt) == old_owner) {
						SetRoadOwner(tile, rtt, new_owner);
					}
				}
			}
		}
		return;
	}

	for (RoadTramType rtt : ROADTRAMTYPES_ALL) {
		/* Update all roadtypes, no matter if they are present */
		if (GetRoadOwner(tile, rtt) == old_owner) {
			RoadType rt = GetRoadType(tile, rtt);
			if (rt != INVALID_ROADTYPE) {
				/* A level crossing has two road bits. No need to dirty windows here, we'll redraw the whole screen anyway. */
				uint num_bits = IsLevelCrossing(tile) ? 2 : CountBits(GetRoadBits(tile, rtt));
				Company::Get(old_owner)->infrastructure.road[rt] -= num_bits;
				if (new_owner != INVALID_OWNER) Company::Get(new_owner)->infrastructure.road[rt] += num_bits;
			}

			SetRoadOwner(tile, rtt, new_owner == INVALID_OWNER ? OWNER_NONE : new_owner);
		}
	}

	if (IsLevelCrossing(tile)) {
		if (GetTileOwner(tile) == old_owner) {
			if (new_owner == INVALID_OWNER) {
				Command<Commands::RemoveRail>::Do({DoCommandFlag::Execute, DoCommandFlag::Bankrupt}, tile, GetCrossingRailTrack(tile));
			} else {
				/* Update infrastructure counts. No need to dirty windows here, we'll redraw the whole screen anyway. */
				Company::Get(old_owner)->infrastructure.rail[GetRailType(tile)] -= LEVELCROSSING_TRACKBIT_FACTOR;
				Company::Get(new_owner)->infrastructure.rail[GetRailType(tile)] += LEVELCROSSING_TRACKBIT_FACTOR;

				SetTileOwner(tile, new_owner);
			}
		}
	}
}

/** @copydoc TerraformTileProc */
static CommandCost TerraformTile_Road(TileIndex tile, DoCommandFlags flags, int z_new, Slope tileh_new)
{
	if (IsNormalRoad(tile) && GetRoadHalfPieces(tile) != TRACK_BIT_NONE && tileh_new != SLOPE_FLAT) {
		const RoadType rt = GetRoadTypeRoad(tile);
		if (rt != INVALID_ROADTYPE && IsMotorwayRoadType(rt)) return CommandCost(STR_ERROR_MOTORWAY_DIAGONAL_FLAT);
	}
	if (_settings_game.construction.build_on_slopes && AutoslopeEnabled()) {
		switch (GetRoadTileType(tile)) {
			case RoadTileType::Crossing:
				if (!IsSteepSlope(tileh_new) && (GetTileMaxZ(tile) == z_new + GetSlopeMaxZ(tileh_new)) && HasBit(VALID_LEVEL_CROSSING_SLOPES, tileh_new)) return CommandCost(ExpensesType::Construction, _price[Price::BuildFoundation]);
				break;

			case RoadTileType::Depot:
				if (AutoslopeCheckForEntranceEdge(tile, z_new, tileh_new, GetRoadDepotDirection(tile))) return CommandCost(ExpensesType::Construction, _price[Price::BuildFoundation]);
				break;

			case RoadTileType::Normal: {
				const TrackBits pieces = GetRoadHalfPieces(tile);
				if (pieces != TRACK_BIT_NONE) {
					/* A junction stays on flat land. */
					if (IsRoadHalfPieceJunctionTile(tile)) break;
					if (GetRoadHalfFoundation(tileh_new, pieces) == Foundation::Invalid) break;
					auto [tileh_old, z_old] = GetTileSlopeZ(tile);
					z_old += ApplyFoundationToSlope(GetRoadHalfFoundation(tileh_old, pieces), tileh_old);
					z_new += ApplyFoundationToSlope(GetRoadHalfFoundation(tileh_new, pieces), tileh_new);
					/* As rail's half-tile tracks: the ground of the bare half can move, each piece's own corners must stay. */
					static constexpr std::array<std::array<Corner, 3>, 4> piece_corners = {{
						{CORNER_N, CORNER_W, CORNER_E}, {CORNER_W, CORNER_E, CORNER_S}, {CORNER_N, CORNER_W, CORNER_S}, {CORNER_N, CORNER_E, CORNER_S},
					}};
					bool pieces_kept = true;
					for (Track track : SetTrackBitIterator(pieces)) {
						for (Corner corner : piece_corners[track - TRACK_UPPER]) {
							if (z_old + GetSlopeZInCorner(tileh_old, corner) != z_new + GetSlopeZInCorner(tileh_new, corner)) pieces_kept = false;
						}
					}
					if (pieces_kept) return CommandCost(ExpensesType::Construction, _price[Price::BuildFoundation]);
					break;
				}
				/* The straight across a junction's joint and a motorway joint's straight stay flat, off a foundation. */
				if (IsRoadJunctionAcross(tile) || IsMotorwayJoint(tile)) break;
				RoadBits bits = GetAllRoadBits(tile);
				RoadBits bits_copy = bits;
				/* Check if the slope-road_bits combination is valid at all, i.e. it is safe to call GetRoadFoundation(). */
				if (CheckRoadSlope(tileh_new, &bits_copy, {}, {}).Succeeded()) {
					/* CheckRoadSlope() sometimes changes the road_bits, if it does not agree with them. */
					if (bits == bits_copy) {
						auto [tileh_old, z_old] = GetTileSlopeZ(tile);

						/* Get the slope on top of the foundation */
						z_old += ApplyFoundationToSlope(GetRoadFoundation(tileh_old, bits), tileh_old);
						z_new += ApplyFoundationToSlope(GetRoadFoundation(tileh_new, bits), tileh_new);

						/* The surface slope must not be changed */
						if ((z_old == z_new) && (tileh_old == tileh_new)) {
							if (flags.Test(DoCommandFlag::Execute)) MarkMotorwayPeelsDirty(tile);
							return CommandCost(ExpensesType::Construction, _price[Price::BuildFoundation]);
						}
					}
				}
				break;
			}

			default: NOT_REACHED();
		}
	}

	return Command<Commands::LandscapeClear>::Do(flags, tile);
}

/**
 * Convert the ownership of the RoadType of the tile if applicable
 * @param tile the tile of which convert ownership
 * @param num_pieces the count of the roadbits to assign to the new owner
 * @param owner the current owner of the RoadType
 * @param from_type the old road type
 * @param to_type the new road type
 */
static void ConvertRoadTypeOwner(TileIndex tile, uint num_pieces, Owner owner, RoadType from_type, RoadType to_type)
{
	/* Scenario editor, maybe? Don't touch the owners when converting roadtypes... */
	if (_current_company >= MAX_COMPANIES) return;

	/* We can't get a company from invalid owners but we can get ownership of roads without an owner */
	if (owner >= MAX_COMPANIES && owner != OWNER_NONE) return;

	assert(from_type != INVALID_ROADTYPE && to_type != INVALID_ROADTYPE);

	Company *c;

	switch (owner.base()) {
	case OWNER_NONE.base():
		SetRoadOwner(tile, GetRoadTramType(to_type), (Owner)_current_company);
		if (num_pieces > 0) UpdateCompanyRoadInfrastructure(to_type, _current_company, num_pieces);
		break;

	default:
		if (num_pieces > 0) {
			c = Company::Get(owner);
			c->infrastructure.road[from_type] -= num_pieces;
			c->infrastructure.road[to_type] += num_pieces;
			DirtyCompanyInfrastructureWindows(c->index);
		}
		break;
	}
}

/**
 * Convert one road subtype to another.
 * Not meant to convert from road to tram.
 *
 * @param flags operation to perform
 * @param tile end tile of road conversion drag
 * @param area_start start tile of drag
 * @param to_type new roadtype to convert to.
 * @param diagonal Whether a diagonal or orthogonal area is to be converted.
 * @return the cost of this operation or an error
 */
CommandCost CmdConvertRoad(DoCommandFlags flags, TileIndex tile, TileIndex area_start, RoadType to_type, bool diagonal)
{
	TileIndex area_end = tile;

	if (!ValParamRoadType(to_type)) return CMD_ERROR;
	if (area_start >= Map::Size()) return CMD_ERROR;
	if (IsMotorwayRoadType(to_type)) return CommandCost(STR_ERROR_MOTORWAY_NO_CONVERT);

	RoadVehicleList affected_rvs;
	RoadTramType rtt = GetRoadTramType(to_type);

	CommandCost cost(ExpensesType::Construction);
	CommandCost error = CommandCost((rtt == RoadTramType::Tram) ? STR_ERROR_NO_SUITABLE_TRAMWAY : STR_ERROR_NO_SUITABLE_ROAD); // by default, there is no road to convert.
	bool found_convertible_road = false; // whether we actually did convert any road/tram (see bug #7633)

	OrthogonalOrDiagonalTileIterator iter(area_start, area_end, diagonal);
	for (; (tile = *iter) != INVALID_TILE; ++iter) {
		/* Is road present on tile? */
		if (!MayHaveRoad(tile)) continue;

		/* Converting to the same subtype? */
		RoadType from_type = GetRoadType(tile, rtt);
		if (from_type == INVALID_ROADTYPE || from_type == to_type) continue;
		if (IsMotorwayRoadType(from_type)) {
			error.MakeError(STR_ERROR_MOTORWAY_NO_CONVERT);
			continue;
		}

		/* Check if there is any infrastructure on tile */
		TileType tt = GetTileType(tile);
		switch (tt) {
			case TileType::Station:
				if (!IsAnyRoadStop(tile)) continue;
				break;
			case TileType::Road:
				if (IsLevelCrossing(tile) && RoadNoLevelCrossing(to_type)) {
					error.MakeError(STR_ERROR_CROSSING_DISALLOWED_ROAD);
					continue;
				}
				if (IsRoadHalfPieceTile(tile) && !IsRoadHalfPieceType(to_type)) {
					error.MakeError(STR_ERROR_ROAD_DIAGONAL_TYPE);
					continue;
				}
				if (rtt == RoadTramType::Road) {
					/* A junction and the straight or piece across its joint keep road types that draw alike. The partner's
					 * own type counts even inside the area, since a later check can still skip the partner. */
					const std::vector<TileIndex> partners = RoadJunctionPartners(tile);
					const bool split = std::ranges::any_of(partners, [&](TileIndex partner) {
						return !RoadTypesDrawAlike(to_type, GetRoadTypeRoad(partner));
					});
					if (split) {
						error.MakeError(STR_ERROR_ROAD_DIAGONAL_JUNCTION_SHAPE);
						continue;
					}
				}
				break;
			case TileType::TunnelBridge:
				if (GetTunnelBridgeTransportType(tile) != TransportType::Road) continue;
				if (IsTunnel(tile) && RoadNoTunnels(to_type)) {
					error.MakeError(STR_ERROR_TUNNEL_DISALLOWED_ROAD);
					continue;
				}
				break;
			default: continue;
		}

		/* Trying to convert other's road */
		Owner owner = GetRoadOwner(tile, rtt);
		if (!CanConvertUnownedRoadType(owner, rtt)) {
			CommandCost ret = CheckOwnership(owner, tile);
			if (ret.Failed()) {
				error = std::move(ret);
				continue;
			}
		}

		/* Disallow converting town roads to types which do not allow houses, unless this is allowed */
		if (rtt == RoadTramType::Road && owner == OWNER_TOWN && GetRoadTypeInfo(to_type)->flags.Test(RoadTypeFlag::NoHouses)
				&& !_settings_game.construction.convert_town_road_no_houses) {
			error.MakeError(STR_ERROR_OWNED_BY);
			if (IsLocalCompany()) {
				auto params = GetParamsForOwnedBy(OWNER_TOWN, tile);
				error.SetEncodedMessage(GetEncodedStringWithArgs(STR_ERROR_OWNED_BY, params));
				error.SetErrorOwner(owner);
			}
			continue;
		}

		if (tt != TileType::TunnelBridge) {
			const StringID light_error = RoadLightBuildError({tile}, [&]() { SetRoadType(tile, rtt, to_type); });
			if (light_error != INVALID_STRING_ID) {
				error.MakeError(light_error);
				continue;
			}
		}

		/* Vehicle on the tile when not converting normal <-> powered
		 * Tunnels and bridges have special check later */
		if (tt != TileType::TunnelBridge) {
			if (!HasPowerOnRoad(from_type, to_type)) {
				CommandCost ret = EnsureNoVehicleOnGround(tile);
				if (ret.Failed()) {
					error = std::move(ret);
					continue;
				}

				if (rtt == RoadTramType::Road && owner == OWNER_TOWN) {
					error.MakeError(STR_ERROR_OWNED_BY);
					if (IsLocalCompany()) {
						auto params = GetParamsForOwnedBy(OWNER_TOWN, tile);
						error.SetEncodedMessage(GetEncodedStringWithArgs(STR_ERROR_OWNED_BY, params));
					}
					continue;
				}
			}

			uint num_pieces;
			if (IsRoadDepotTile(tile) || IsAnyRoadStopTile(tile)) {
				num_pieces = HasTileRoadType(tile, rtt) ? 2 : 0;
			} else {
				num_pieces = CountBits(GetAnyRoadBits(tile, rtt));
			}

			found_convertible_road = true;
			cost.AddCost(num_pieces * RoadConvertCost(from_type, to_type));

			if (flags.Test(DoCommandFlag::Execute)) { // we can safely convert, too
				/* Update the company infrastructure counters. */
				if (!IsAnyRoadStopTile(tile) && owner == _current_company) {
					ConvertRoadTypeOwner(tile, num_pieces, owner, from_type, to_type);
				} else {
					UpdateCompanyRoadInfrastructure(from_type, owner, -(int)num_pieces);
					UpdateCompanyRoadInfrastructure(to_type, owner, num_pieces);
				}

				/* Perform the conversion */
				SetRoadType(tile, rtt, to_type);
				MarkTileDirtyByTile(tile);
				MarkMotorwayPeelsDirty(tile);
				/* A spread bend runs only into a straight whose road type draws like its own. */
				if (rtt == RoadTramType::Road && IsNormalRoadTile(tile)) HalfPieceNeighboursChanged(tile);

				/* update power of train on this tile */
				for (RoadVehicle *rv : VehiclesOnTile<VehicleType::Road>(tile)) {
					include(affected_rvs, rv->First());
				}

				if (IsRoadDepotTile(tile)) {
					/* Update build vehicle window related to this depot */
					InvalidateWindowData(WindowClass::VehicleDepot, tile.base());
					InvalidateWindowData(WindowClass::BuildVehicle, tile.base());
				}
			}
		} else {
			TileIndex endtile = GetOtherTunnelBridgeEnd(tile);

			const bool include_middle = !IsBridge(tile) || (GetCustomBridgeHeadRoadBits(tile, rtt) & DiagDirToRoadBits(GetTunnelBridgeDirection(tile))).Any();

			/* If both ends of tunnel/bridge are in the range, do not try to convert twice -
			 * it would cause assert because of different test and exec runs */
			if (include_middle && endtile < tile) {
				if (diagonal) {
					if (DiagonalTileArea(area_start, area_end).Contains(endtile)) continue;
				} else {
					if (OrthogonalTileArea(area_start, area_end).Contains(endtile)) continue;
				}
			}

			if (IsBridge(tile) && include_middle) {
				/* Also check owner of the other side of the bridge, in case it differs */
				Owner end_owner = GetRoadOwner(endtile, rtt);
				if (!CanConvertUnownedRoadType(end_owner, rtt)) {
					CommandCost ret = CheckOwnership(end_owner, endtile);
					if (ret.Failed()) {
						error = ret;
						continue;
					}
				}
			}

			/* When not converting rail <-> el. rail, any vehicle cannot be in tunnel/bridge */
			if (!HasPowerOnRoad(from_type, to_type)) {
				CommandCost ret = TunnelBridgeIsFree(tile, endtile);
				if (ret.Failed()) {
					error = std::move(ret);
					continue;
				}

				if (rtt == RoadTramType::Road && owner == OWNER_TOWN) {
					error.MakeError(STR_ERROR_OWNED_BY);
					if (IsLocalCompany()) {
						auto params = GetParamsForOwnedBy(OWNER_TOWN, tile);
						error.SetEncodedMessage(GetEncodedStringWithArgs(STR_ERROR_OWNED_BY, params));
					}
					continue;
				}
			}

			/* There are 2 pieces on *every* tile of the bridge or tunnel */
			uint num_pieces = (GetTunnelBridgeLength(tile, endtile) + 2) * 2;
			found_convertible_road = true;
			cost.AddCost(num_pieces * RoadConvertCost(from_type, to_type));

			uint tunnel_length = GetTunnelBridgeLength(tile, endtile);
			auto num_pieces_per_side = [tunnel_length, rtt](TileIndex t, bool middle) -> uint {
				uint num_pieces = 0;
				if (IsBridge(t)) {
					const RoadBits bits = GetCustomBridgeHeadRoadBits(t, rtt);
					num_pieces += CountBits(bits) * TUNNELBRIDGE_TRACKBIT_FACTOR;
				} else {
					num_pieces += 2 * TUNNELBRIDGE_TRACKBIT_FACTOR;
				}
				if (middle) {
					num_pieces += 2 * tunnel_length * TUNNELBRIDGE_TRACKBIT_FACTOR;
				}
				return num_pieces;
			};
			uint tile_pieces = num_pieces_per_side(tile, include_middle);
			uint end_pieces = include_middle ? num_pieces_per_side(endtile, false) : 0;
			cost.AddCost((tile_pieces + end_pieces) * RoadConvertCost(from_type, to_type));

			if (flags.Test(DoCommandFlag::Execute)) {
				/* Update the company infrastructure counters. */
				SubtractRoadTunnelBridgeInfrastructure(tile, endtile);

				if (owner == _current_company) {
					ConvertRoadTypeOwner(tile, 0, owner, from_type, to_type);
					if (include_middle) {
						ConvertRoadTypeOwner(endtile, 0, owner, from_type, to_type);
						SetTunnelBridgeOwner(tile, endtile, _current_company);
					}
				}

				/* Perform the conversion */
				SetRoadType(tile, rtt, to_type);
				if (include_middle) SetRoadType(endtile, rtt, to_type);

				AddRoadTunnelBridgeInfrastructure(tile, endtile);

				for (RoadVehicle *rv : VehiclesOnTile<VehicleType::Road>(tile)) {
					include(affected_rvs, rv->First());
				}
				for (RoadVehicle *rv : VehiclesOnTile<VehicleType::Road>(endtile)) {
					include(affected_rvs, rv->First());
				}

				MarkBridgeOrTunnelDirty(tile, endtile);
			}
		}
	}

	if (flags.Test(DoCommandFlag::Execute)) {
		/* Roadtype changed, update roadvehicles as when entering different track */
		for (RoadVehicle *v : affected_rvs) {
			v->CargoChanged();
		}
		/* The road's speed limit picks routes. */
		if (found_convertible_road) NotifyRoadLayoutChanged(false);
	}

	return found_convertible_road ? cost : error;
}

/** @copydoc AddAcceptedCargoProc */
static void AddAcceptedCargo_Road(TileIndex tile, CargoArray &acceptance, CargoTypes &always_accepted)
{
	if (IsRoadDepot(tile)) AddPeepJobsAcceptance(acceptance, always_accepted);
}

/** TileTypeProcs definitions for TileType::Road tiles. */
extern const TileTypeProcs _tile_type_road_procs = {
	.draw_tile_proc = DrawTile_Road,
	.get_slope_pixel_z_proc = GetSlopePixelZ_Road,
	.clear_tile_proc = ClearTile_Road,
	.add_accepted_cargo_proc = AddAcceptedCargo_Road,
	.get_tile_desc_proc = GetTileDesc_Road,
	.get_tile_track_status_proc = GetTileTrackStatus_Road,
	.click_tile_proc = ClickTile_Road,
	.tile_loop_proc = TileLoop_Road,
	.change_tile_owner_proc = ChangeTileOwner_Road,
	.vehicle_enter_tile_proc = VehicleEnterTile_Road,
	.get_foundation_proc = GetFoundation_Road,
	.terraform_tile_proc = TerraformTile_Road,
};
