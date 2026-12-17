/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file ship_depth.cpp A ship sails a tile only when the water there is at least its draft plus half a metre deep. Its
 * draft runs from empty to loaded with its load (DESIGN.md Water depth, docs/water-depth-code.md Ships).
 */

#include "stdafx.h"
#include "ship_depth.h"
#include "ship.h"
#include "engine_base.h"
#include "newgrf_badge.h"
#include "water_depth.h"
#include "water_map.h"
#include "tunnelbridge_map.h"
#include "map_func.h"
#include "strings_func.h"
#include "table/strings.h"
#include "pathfinder/follow_track.hpp"
#include "pathfinder/yapf/yapf_ship_regions.h"
#include "station_base.h"
#include "waypoint_base.h"
#include "depot_base.h"
#include "window_func.h"

#include <optional>
#include <span>
#include <vector>

#include "safeguards.h"

/** Clearance under the keel a ship keeps, in decimetres. */
static constexpr uint SHIP_KEEL_CLEARANCE = 5;

/** Each ship engine's drafts from its set's `peeps_ship_draft/loaded/<dm>` and `peeps_ship_draft/empty/<dm>` badges. */
static std::vector<ShipDraft> _ship_drafts;

/** The decimetres of a badge @p label after @p prefix, or 0 when it is not one. */
static uint8_t DraftOfBadge(std::string_view label, std::string_view prefix)
{
	const uint decimetres = BadgeLabelFigure(label, prefix).value_or(0);
	return static_cast<uint8_t>(std::min<uint>(decimetres, SHIP_DEPTH_NEED_MAX - SHIP_KEEL_CLEARANCE));
}

void BuildShipDrafts()
{
	_ship_drafts.clear();
	for (const Engine *e : Engine::IterateType(VehicleType::Ship)) {
		ShipDraft draft;
		for (BadgeID index : e->badges) {
			const Badge *badge = GetBadge(index);
			if (badge == nullptr) continue;
			draft.loaded = std::max(draft.loaded, DraftOfBadge(badge->label, "peeps_ship_draft/loaded/"));
			draft.empty = std::max(draft.empty, DraftOfBadge(badge->label, "peeps_ship_draft/empty/"));
		}
		if (draft.loaded == 0 && draft.empty == 0) continue;
		/* A set that gives one figure sails at it whatever the load. */
		if (draft.loaded == 0) draft.loaded = draft.empty;
		if (draft.empty == 0 || draft.empty > draft.loaded) draft.empty = draft.loaded;
		if (_ship_drafts.size() <= e->index.base()) _ship_drafts.resize(e->index.base() + 1);
		_ship_drafts[e->index.base()] = draft;
	}
}

ShipDraft ShipEngineDraft(EngineID engine)
{
	if (engine.base() >= _ship_drafts.size()) return {};
	return _ship_drafts[engine.base()];
}

/** The water a draft of @p draft_scaled / @p scale decimetres needs, rounded up to a #SHIP_DEPTH_STEP. */
static uint8_t NeedOfDraft(uint64_t draft_scaled, uint64_t scale)
{
	const uint64_t step = SHIP_DEPTH_STEP * scale;
	const uint64_t need = (draft_scaled + SHIP_KEEL_CLEARANCE * scale + step - 1) / step * SHIP_DEPTH_STEP;
	return static_cast<uint8_t>(std::min<uint64_t>(need, SHIP_DEPTH_NEED_MAX));
}

/** The water ship engine @p engine needs fully loaded in decimetres, 0 for one that sails anywhere. */
uint8_t ShipEngineDepthNeed(EngineID engine)
{
	const ShipDraft draft = ShipEngineDraft(engine);
	if (draft.loaded == 0) return 0;
	return NeedOfDraft(draft.loaded, 1);
}

/** Mass of one unit of @p u's cargo in 1/160 t. A weightless cargo still weighs a little, so it fills a hold. */
static uint64_t HoldUnitMass(const Vehicle *u)
{
	const CargoSpec *cs = CargoSpec::Get(u->cargo_type);
	return std::max<uint64_t>(cs->weight, 1) * (10 / cs->UnitsPerBaseUnit());
}

uint64_t ShipHoldMass(const Vehicle *u, uint units)
{
	return HoldUnitMass(u) * units;
}

/** The mass of @p v's holds when full, over all its parts. */
static uint64_t ShipCapacityMass(const Ship *v)
{
	uint64_t capacity = 0;
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) capacity += ShipHoldMass(u, u->cargo_cap);
	return capacity;
}

/** The water @p v needs at its load now in decimetres, a multiple of #SHIP_DEPTH_STEP, 0 for a ship that sails anywhere. */
uint8_t ShipDepthNeed(const Ship *v)
{
	const ShipDraft draft = ShipEngineDraft(v->engine_type);
	if (draft.loaded == 0) return 0;
	uint64_t load = 0;
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) load += ShipHoldMass(u, std::min<uint>(u->cargo.StoredCount(), u->cargo_cap));
	const uint64_t capacity = ShipCapacityMass(v);
	if (capacity == 0) return NeedOfDraft(draft.empty, 1);
	return NeedOfDraft(draft.empty * capacity + (draft.loaded - draft.empty) * load, capacity);
}

/**
 * The depth a ship meets on @p tile in decimetres. A lock or an aqueduct passes any ship the water on both sides
 * passes, so it reads full depth. A coast tile's half of water reads its shallowest water neighbour.
 */
uint8_t ShipTileDepth(TileIndex tile)
{
	if (IsTileType(tile, TileType::TunnelBridge)) return WATER_DEPTH_MAX;
	if (IsTileType(tile, TileType::Water) && IsLock(tile)) return WATER_DEPTH_MAX;
	if (HasTileWaterGround(tile)) return GetWaterDepth(tile);
	if (!IsCoastTile(tile)) return WATER_DEPTH_MAX;
	uint8_t shallowest = WATER_DEPTH_MAX;
	bool found = false;
	for (DiagDirection dir = DiagDirection::Begin; dir < DiagDirection::End; dir++) {
		const TileIndexDiffC offset = TileIndexDiffCByDiagDir(dir);
		const TileIndex beside = TileAddWrap(tile, offset.x, offset.y);
		if (beside == INVALID_TILE || !HasTileWaterGround(beside)) continue;
		shallowest = std::min(shallowest, GetWaterDepth(beside));
		found = true;
	}
	return found ? shallowest : WATER_DEPTH_FLOODED;
}

bool ShipMayEnterTile(const Ship *v, TileIndex tile)
{
	return DepthPasses(tile, ShipDepthNeed(v));
}

/**
 * The water region patches @p v sails from at @p tile for its draft now: the tile's own, or where it is too shallow,
 * as after loading at a shallow dock, those of the tiles it may sail into from there. Empty when it can go nowhere.
 * A tile with no water patch at all, such as an aqueduct head, gives its own invalid patch, as before depths.
 */
std::vector<WaterRegionPatchDesc> ShipStartPatches(const Ship *v, TileIndex tile)
{
	return ShipStartPatches(v, tile, ShipDepthNeed(v));
}

/** The water region patches @p v sails from at @p tile when it needs @p need decimetres of water. */
std::vector<WaterRegionPatchDesc> ShipStartPatches(const Ship *v, TileIndex tile, uint8_t need)
{
	const WaterRegionPatchDesc own = GetWaterRegionPatchInfo(tile, need);
	if (own.label != INVALID_WATER_REGION_PATCH || need == 0 || GetWaterRegionPatchInfo(tile).label == INVALID_WATER_REGION_PATCH) return {own};
	std::vector<WaterRegionPatchDesc> out;
	const TrackdirBits dirs = GetTileTrackdirBits(tile, TransportType::Water, 0);
	for (const Trackdir td : SetTrackdirBitIterator(dirs)) {
		CFollowTrackWater follower{v};
		follower.depth_need = need;
		if (!follower.Follow(tile, td)) continue;
		const WaterRegionPatchDesc patch = GetWaterRegionPatchInfo(follower.new_tile, need);
		if (patch.label == INVALID_WATER_REGION_PATCH || std::ranges::find(out, patch) != out.end()) continue;
		out.push_back(patch);
	}
	return out;
}

/**
 * Whether @p v has no tile to sail on to at its need from where it lies, as after loading in a pocket dredged only round
 * its quay or its depot. A depot's other half does not count.
 */
bool ShipStranded(const Ship *v)
{
	if (ShipDepthNeed(v) == 0) return false;
	const TrackdirBits dirs = GetTileTrackdirBits(v->tile, TransportType::Water, 0);
	for (const Trackdir td : SetTrackdirBitIterator(dirs)) {
		CFollowTrackWater follower{v};
		if (follower.Follow(v->tile, td) && !IsShipDepotTile(follower.new_tile)) return false;
	}
	return true;
}

/** The purchase and details line of @p engine's drafts in metres, empty for a ship that sails anywhere. */
std::string ShipDraftText(EngineID engine)
{
	const ShipDraft draft = ShipEngineDraft(engine);
	if (draft.loaded == 0) return {};
	if (draft.loaded == draft.empty) return GetString(STR_PURCHASE_INFO_SHIP_DRAFT_FIXED, draft.loaded, 1);
	return GetString(STR_PURCHASE_INFO_SHIP_DRAFT, draft.loaded, 1, draft.empty, 1);
}

/** The most mass @p v can carry over all its parts, in 1/160 t, while it needs at most @p need decimetres of water. */
static uint64_t ShipLoadAtNeed(const Ship *v, uint8_t need)
{
	const uint64_t capacity = ShipCapacityMass(v);
	const ShipDraft draft = ShipEngineDraft(v->engine_type);
	if (draft.loaded == 0) return capacity;
	/* ShipDepthNeed rounds up to steps, so this is the largest load whose need stays at or under @p need. */
	const int spare = static_cast<int>(need) - static_cast<int>(SHIP_KEEL_CLEARANCE) - draft.empty;
	if (spare < 0) return 0;
	const uint rise = draft.loaded - draft.empty;
	if (rise == 0) return capacity;
	return std::min<uint64_t>(capacity, static_cast<uint64_t>(spare) * capacity / rise);
}

/** The water tiles one leg of a ship's way ends on, and the wider tiles it tries when it reaches none of them. */
struct ShipLeg {
	std::vector<TileIndex> goal;
	std::vector<TileIndex> wider; ///< A station's docking tiles, for when its berths lie on other water.

	bool operator==(const ShipLeg &) const = default;
};

/** The legs of one way a ship can sail from its stop to the next station, buoys and depots on the way included. */
using ShipWay = std::vector<ShipLeg>;

/** The leg @p v sails for @p order: a dock's berth tiles, a buoy or a fixed depot. No tiles for an order with no place. */
static ShipLeg OrderLeg(const Ship *v, const Order *order)
{
	if (order->IsType(OT_GOTO_STATION)) {
		const Station *st = Station::GetIfValid(order->GetDestination().ToStationID());
		if (st == nullptr) return {};
		ShipLeg leg;
		for (const TileIndex tile : st->docking_station) {
			if (!IsDockingTile(tile) || !IsShipDestinationTile(tile, st->index)) continue;
			leg.wider.push_back(tile);
			if (IsShipBerthTile(v, tile, st)) leg.goal.push_back(tile);
		}
		return leg;
	}
	if (order->IsType(OT_GOTO_WAYPOINT)) {
		const Waypoint *wp = Waypoint::GetIfValid(order->GetDestination().ToStationID());
		if (wp == nullptr) return {};
		return {{wp->xy}, {}};
	}
	const Depot *depot = Depot::GetIfValid(order->GetDestination().ToDepotID());
	if (depot == nullptr) return {};
	return {{depot->xy}, {}};
}

/**
 * Whether @p v keeps every part's cargo aboard at a stop for @p order, so the stop is one more leg of its way, like a
 * buoy. That holds for an order that unloads nothing, or a station that accepts none of the cargo on an order that
 * forces neither unload nor transfer.
 * Riders get off at any stop that does not take them, to find their own way on.
 */
static bool UnloadsNothingAt(const Ship *v, const Order *order)
{
	const Station *st = Station::GetIfValid(order->GetDestination().ToStationID());
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->cargo_cap == 0) continue;
		const OrderUnloadType unload = order->GetCargoUnloadType(u->cargo_type);
		if (unload == OrderUnloadType::NoUnload) continue;
		if (unload == OrderUnloadType::Unload || unload == OrderUnloadType::Transfer) return false;
		if (IsCargoInClass(u->cargo_type, CargoClass::Passengers)) return false;
		if (st == nullptr || st->goods[u->cargo_type].status.Test(GoodsEntry::State::Acceptance)) return false;
	}
	return true;
}

/** Ways past this many are left out. */
static constexpr size_t MAX_NEXT_WAYS = 8;
/** Conditional jumps one way follows at most, as the game does when it advances orders. */
static constexpr uint MAX_CONDITIONAL_JUMPS = 64;

/** A way still being walked: the order it reads next, the jumps it took, the orders it read and its legs so far. */
struct OpenWay {
	VehicleOrderID index;
	uint jumps;
	uint reads;
	ShipWay legs;
};

/**
 * Each way @p v can sail from its stop to the next station that unloads, through buoys, depots and stops that unload
 * nothing, which keep its cargo aboard. A way that read every order ends at the next stop all the same. A conditional
 * order and a depot order for service only if needed split the way, and a nearest depot order is left out. Each order
 * read spends one of a budget shared by all the ways.
 */
static std::vector<ShipWay> NextWays(const Ship *v)
{
	const VehicleOrderID count = v->GetNumOrders();
	if (count == 0) return {};
	const VehicleOrderID index = v->cur_real_order_index % count;
	/* At an unplanned stop the order it sails for next is still the current one. */
	const Order *current = v->GetOrder(index);
	const bool at_current = current->IsType(OT_GOTO_STATION) && current->GetDestination() == v->last_station_visited;
	std::vector<ShipWay> ways;
	std::vector<OpenWay> open{{at_current ? static_cast<VehicleOrderID>((index + 1) % count) : index, 0, 0, {}}};
	const uint max_jumps = std::min<uint>(MAX_CONDITIONAL_JUMPS, count);
	uint budget = count * MAX_NEXT_WAYS;
	while (!open.empty() && ways.size() < MAX_NEXT_WAYS) {
		OpenWay way = std::move(open.back());
		open.pop_back();
		while (budget > 0) {
			budget--;
			const Order *order = v->GetOrder(way.index);
			way.index = (way.index + 1) % count;
			way.reads++;
			if (order->IsType(OT_CONDITIONAL)) {
				if (++way.jumps > max_jumps) break;
				const VehicleOrderID target = order->GetConditionSkipToOrder() % count;
				if (order->GetConditionVariable() != OrderConditionVariable::Unconditionally) {
					open.push_back({target, way.jumps, way.reads, way.legs});
					continue;
				}
				way.index = target;
				continue;
			}
			if (order->IsType(OT_GOTO_DEPOT)) {
				/* A nearest depot order goes wherever the ship finds one, so its leg is left out. */
				if ((order->GetDepotActionType() & ODATFB_NEAREST_DEPOT) != 0) continue;
				if (order->GetDepotOrderType().Test(OrderDepotTypeFlag::Service)) open.push_back({way.index, way.jumps, way.reads, way.legs});
				way.legs.push_back(OrderLeg(v, order));
				continue;
			}
			if (order->IsType(OT_GOTO_WAYPOINT)) {
				way.legs.push_back(OrderLeg(v, order));
				continue;
			}
			if (!order->IsType(OT_GOTO_STATION)) continue;
			way.legs.push_back(OrderLeg(v, order));
			if (way.reads < count && UnloadsNothingAt(v, order)) continue;
			if (std::ranges::find(ways, way.legs) == ways.end()) ways.push_back(std::move(way.legs));
			break;
		}
	}
	return ways;
}

/** The mass @p v keeps aboard and has reserved, over all its parts, in 1/160 t. */
static uint64_t ShipAboard(const Ship *v)
{
	uint64_t aboard = 0;
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) aboard += ShipHoldMass(u, u->cargo.RemainingCount());
	return aboard;
}

/**
 * Whether @p v loads nothing at its current stop, by its order or each part's cargo in it. At a stop on its orders it
 * reads that order, not the current one, since a line waiting out the night shuts its doors through the current order.
 */
static bool LoadsNothingHere(const Ship *v)
{
	const Order *order = v->GetOrder(v->cur_real_order_index);
	const bool ordered = order != nullptr && order->IsType(OT_GOTO_STATION) && order->GetDestination() == v->last_station_visited;
	const Order &loading = ordered ? *order : v->current_order;
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->cargo_cap > 0 && loading.GetCargoLoadType(u->cargo_type) != OrderLoadType::NoLoad) return false;
	}
	return true;
}

/**
 * The deepest need, in steps from @p passes up to @p fails, at which @p v finds a path from @p from to @p goal.
 * @p fails is returned when the need there passes, nothing when even @p passes does not.
 */
static std::optional<uint8_t> DeepestNeedTo(const Ship *v, TileIndex from, std::span<const TileIndex> goal, uint8_t passes, uint8_t fails)
{
	if (goal.empty()) return std::nullopt;
	if (YapfShipReachesAtNeed(v, from, fails, goal)) return fails;
	if (!YapfShipReachesAtNeed(v, from, passes, goal)) return std::nullopt;
	/* A path at one need is a path at every lower one, so halve the steps between. */
	while (fails - passes > SHIP_DEPTH_STEP) {
		const uint8_t mid = passes + (fails - passes) / SHIP_DEPTH_STEP / 2 * SHIP_DEPTH_STEP;
		if (YapfShipReachesAtNeed(v, from, mid, goal)) {
			passes = mid;
		} else {
			fails = mid;
		}
	}
	return passes;
}

/**
 * The deepest need, from @p empty up to @p loaded, at which @p v sails every leg of @p way. A leg out of reach even
 * empty leaves the ship lost there as before, so it caps nothing.
 */
static uint8_t WayNeed(const Ship *v, const ShipWay &way, uint8_t empty, uint8_t loaded)
{
	uint8_t need = loaded;
	TileIndex from = v->tile;
	for (const ShipLeg &leg : way) {
		std::optional<uint8_t> deepest = DeepestNeedTo(v, from, leg.goal, empty, need);
		if (!deepest.has_value() && leg.wider != leg.goal) deepest = DeepestNeedTo(v, from, leg.wider, empty, need);
		if (deepest.has_value()) need = *deepest;
		const std::vector<TileIndex> &ends = leg.goal.empty() ? leg.wider : leg.goal;
		if (ends.empty()) break;
		from = ends.front();
	}
	return need;
}

/**
 * The water on the way from @p v's stop to its next station that caps its load there, in decimetres: the deepest need
 * that still finds a region path over every leg. 0 when it reaches the next stop fully loaded, or not even empty, which leaves it lost
 * as before, or when it neither loads nor keeps anything here. Worked out after a stop stages its cargo (DESIGN.md Water depth, Load cap).
 */
static uint8_t ShipLoadCapNeed(const Ship *v)
{
	if (LoadsNothingHere(v) && ShipAboard(v) == 0) return 0;
	const ShipDraft draft = ShipEngineDraft(v->engine_type);
	if (draft.loaded == draft.empty) return 0;
	const uint8_t loaded = NeedOfDraft(draft.loaded, 1);
	const uint8_t empty = NeedOfDraft(draft.empty, 1);
	/* With several ways on, the shallowest decides. */
	uint8_t need = loaded;
	for (const ShipWay &way : NextWays(v)) need = std::min(need, WayNeed(v, way, empty, loaded));
	return need == loaded ? 0 : need;
}

/** Works out @p v's load cap for the stop it starts loading at, and refits its details window when the cap line comes or goes. */
void UpdateShipLoadCap(Ship *v)
{
	v->load_cap_stale = false;
	const uint8_t need = ShipLoadCapNeed(v);
	if (need == v->load_cap_need) return;
	v->load_cap_need = need;
	InvalidateWindowData(WindowClass::VehicleDetails, v->index);
}

/** An order edit reached @p v: while it loads, its next loading step works out its cap again, once the edit is done. */
void MarkShipLoadCapStale(const Vehicle *v)
{
	if (v->type != VehicleType::Ship || !v->current_order.IsType(OT_LOADING)) return;
	Ship::Get(v->index)->load_cap_stale = true;
}

/**
 * Units of @p hold's cargo its ship can still take aboard under its load cap, counting cargo it keeps or reserved in
 * any hold but not cargo it unloads here. UINT_MAX with no cap.
 */
uint ShipLoadRoom(const Vehicle *hold)
{
	if (hold->type != VehicleType::Ship) return UINT_MAX;
	const Ship *v = Ship::From(hold->First());
	if (v->load_cap_need == 0) return UINT_MAX;
	const uint64_t most = ShipLoadAtNeed(v, v->load_cap_need);
	const uint64_t aboard = ShipAboard(v);
	if (most <= aboard) return 0;
	return static_cast<uint>(std::min<uint64_t>((most - aboard) / HoldUnitMass(hold), UINT_MAX - 1));
}

/** How much mass, in 1/160 t, @p front's load with @p extra more kept aboard runs past its load cap, 0 when it fits or nothing caps it. */
uint64_t ShipLoadOverCap(const Vehicle *front, uint64_t extra)
{
	if (front->type != VehicleType::Ship) return 0;
	const Ship *v = Ship::From(front);
	if (v->load_cap_need == 0) return 0;
	const uint64_t most = ShipLoadAtNeed(v, v->load_cap_need);
	const uint64_t aboard = ShipAboard(v) + extra;
	return aboard > most ? aboard - most : 0;
}

uint ShipHoldUnitsOver(const Vehicle *u, uint64_t mass)
{
	const uint64_t unit = HoldUnitMass(u);
	return static_cast<uint>(std::min<uint64_t>((mass + unit - 1) / unit, UINT_MAX));
}

/** The details line of @p v's load cap, as "Loaded to 60%, 8 m on the way", empty when its last stop did not cap it. */
std::string ShipLoadCapText(const Ship *v)
{
	if (v->load_cap_need == 0) return {};
	const uint64_t capacity = ShipCapacityMass(v);
	if (capacity == 0) return {};
	const uint percent = static_cast<uint>(ShipLoadAtNeed(v, v->load_cap_need) * 100 / capacity);
	return GetString(STR_VEHICLE_DETAILS_SHIP_LOAD_CAP, percent, v->load_cap_need, 1);
}

/** The deepest draft in decimetres any berth of @p st takes, #WATER_DEPTH_MAX when one takes any ship, none with no berth. */
std::optional<uint8_t> StationBerthDraft(const Station *st)
{
	std::optional<uint8_t> deepest;
	for (const TileIndex tile : st->docking_station) {
		if (!IsDockingTile(tile) || !IsShipDestinationTile(tile, st->index)) continue;
		deepest = std::max(deepest.value_or(0), ShipTileDepth(tile));
	}
	if (!deepest.has_value()) return std::nullopt;
	if (*deepest == WATER_DEPTH_MAX) return WATER_DEPTH_MAX;
	/* A draft passes where the water reaches it plus the clearance, rounded up to a step. */
	const uint step_depth = *deepest / SHIP_DEPTH_STEP * SHIP_DEPTH_STEP;
	return step_depth > SHIP_KEEL_CLEARANCE ? static_cast<uint8_t>(step_depth - SHIP_KEEL_CLEARANCE) : 0;
}
