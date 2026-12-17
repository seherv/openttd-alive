/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ship_cmd.cpp Handling of ships. */

#include "stdafx.h"
#include "ship.h"
#include "ship_depth.h"
#include "debug.h"
#include "landscape.h"
#include "timetable.h"
#include "news_func.h"
#include "company_func.h"
#include "depot_base.h"
#include "station_base.h"
#include "newgrf_engine.h"
#include "pathfinder/yapf/yapf.h"
#include "pathfinder/yapf/yapf_ship_regions.h"
#include "newgrf_sound.h"
#include "strings_func.h"
#include "window_func.h"
#include "date_func.h"
#include "vehicle_func.h"
#include "vehicle_gui.h"
#include "sound_func.h"
#include "ai/ai.hpp"
#include "game/game.hpp"
#include "engine_base.h"
#include "company_base.h"
#include "infrastructure_func.h"
#include "tunnelbridge_map.h"
#include "zoom_func.h"
#include "framerate_type.h"
#include "industry.h"
#include "industry_map.h"
#include "core/checksum_func.hpp"
#include "articulated_vehicles.h"
#include "tile_cmd.h"
#include "script/api/script_event_types.hpp"
#include "3rdparty/cpp-ring-buffer/ring_buffer.hpp"
#include "3rdparty/robin_hood/robin_hood.h"

#include "table/strings.h"
#include "peeps/peep.h"
#include "peeps/peep_crewboat.h"
#include "peeps/peep_portboat.h"

#include "safeguards.h"

/** Max distance in tiles (as the crow flies) to search for depots when user clicks "go to depot". */
constexpr int MAX_SHIP_DEPOT_SEARCH_DISTANCE = 80;

/** Directions to search towards given track bits and the ship's enter direction. */
const TrackIndexArray<DiagDirectionIndexArray<DiagDirection>> _ship_search_directions{{{
	{ DiagDirection::NE,      DiagDirection::Invalid, DiagDirection::SW,      DiagDirection::Invalid },
	{ DiagDirection::Invalid, DiagDirection::SE,      DiagDirection::Invalid, DiagDirection::NW      },
	{ DiagDirection::Invalid, DiagDirection::NE,      DiagDirection::NW,      DiagDirection::Invalid },
	{ DiagDirection::SE,      DiagDirection::Invalid, DiagDirection::Invalid, DiagDirection::SW      },
	{ DiagDirection::NW,      DiagDirection::SW,      DiagDirection::Invalid, DiagDirection::Invalid },
	{ DiagDirection::Invalid, DiagDirection::Invalid, DiagDirection::SE,      DiagDirection::NE      },
}}};

/**
 * Determine the effective #WaterClass for a ship travelling on a tile.
 * @param tile Tile of interest
 * @return the waterclass to be used by the ship.
 */
WaterClass GetEffectiveWaterClass(TileIndex tile)
{
	if (HasTileWaterClass(tile)) return GetWaterClass(tile);
	if (IsTileType(tile, TileType::TunnelBridge)) {
		dbg_assert_tile(GetTunnelBridgeTransportType(tile) == TransportType::Water, tile);
		return WaterClass::Canal;
	}
	if (IsTileType(tile, TileType::Railway)) {
		dbg_assert_tile(GetRailGroundType(tile) == RailGroundType::HalfTileWater, tile);
		return WaterClass::Sea;
	}
	NOT_REACHED();
}

static const uint16_t _ship_sprites[] = {0x0E5D, 0x0E55, 0x0E65, 0x0E6D};

/** @copydoc IsValidImageIndex */
template <>
bool IsValidImageIndex<VehicleType::Ship>(uint8_t image_index)
{
	return image_index < lengthof(_ship_sprites);
}

static inline TrackBits GetTileShipTrackStatus(TileIndex tile)
{
	return TrackdirBitsToTrackBits(GetTileTrackdirBits(tile, TransportType::Water, 0));
}

static void GetShipIcon(EngineID engine, EngineImageType image_type, VehicleSpriteSeq *result)
{
	const Engine *e = Engine::Get(engine);
	uint8_t spritenum = e->VehInfo<ShipVehicleInfo>().image_index;

	if (IsCustomVehicleSpriteNum(spritenum)) {
		GetCustomVehicleIcon(engine, Direction::W, image_type, result);
		if (result->IsValid()) return;

		spritenum = e->original_image_index;
	}

	dbg_assert(IsValidImageIndex<VehicleType::Ship>(spritenum));
	result->Set(to_underlying(Direction::W) + _ship_sprites[spritenum]);
}

void DrawShipEngine(int left, int right, int preferred_x, int y, EngineID engine, PaletteID pal, EngineImageType image_type)
{
	VehicleSpriteSeq seq;
	GetShipIcon(engine, image_type, &seq);

	Rect16 rect = seq.GetBounds();
	preferred_x = SoftClamp(preferred_x,
			left - UnScaleGUI(rect.left),
			right - UnScaleGUI(rect.right));

	seq.Draw(preferred_x, y, pal, pal == PALETTE_CRASH);
}

/**
 * Get the size of the sprite of a ship sprite heading west (used for lists).
 * @param engine The engine to get the sprite from.
 * @param[out] width The width of the sprite.
 * @param[out] height The height of the sprite.
 * @param[out] xoffs Number of pixels to shift the sprite to the right.
 * @param[out] yoffs Number of pixels to shift the sprite downwards.
 * @param image_type Context the sprite is used in.
 */
void GetShipSpriteSize(EngineID engine, uint &width, uint &height, int &xoffs, int &yoffs, EngineImageType image_type)
{
	VehicleSpriteSeq seq;
	GetShipIcon(engine, image_type, &seq);

	Rect rect = ConvertRect<Rect16, Rect>(seq.GetBounds());

	width  = UnScaleGUI(rect.Width());
	height = UnScaleGUI(rect.Height());
	xoffs  = UnScaleGUI(rect.left);
	yoffs  = UnScaleGUI(rect.top);
}

void Ship::GetImage(Direction direction, EngineImageType image_type, VehicleSpriteSeq *result) const
{
	uint8_t spritenum = this->spritenum;

	if (image_type == EngineImageType::OnMap) direction = this->rotation;

	/* Reverse the ship's visual direction if the ship is double-ended and the second end is used as the bow.
	 * The ship's sprites might not be symmetrical, this avoids them flipping around visually. */
	if (this->flags.Test(VehicleShipFlag::SecondEndFacingForward)) direction = ReverseDir(direction);

	if (IsCustomVehicleSpriteNum(spritenum)) {
		GetCustomVehicleSprite(this, direction, image_type, result);
		if (result->IsValid()) return;

		spritenum = this->GetEngine()->original_image_index;
	}

	dbg_assert(IsValidImageIndex<VehicleType::Ship>(spritenum));
	result->Set(_ship_sprites[spritenum] + to_underlying(direction));
}

static const Depot *FindClosestShipDepot(const Vehicle *v, uint max_distance)
{
	const uint max_region_distance = (max_distance / WATER_REGION_EDGE_LENGTH) + 1;

	static robin_hood::unordered_flat_set<uint32_t> visited_patch_hashes;
	static jgr::ring_buffer<WaterRegionPatchDesc> patches_to_search;
	visited_patch_hashes.clear();
	patches_to_search.clear();

	/* Step 1: find a set of reachable Water Region Patches using BFS. */
	const Ship *ship = Ship::From(v);
	const uint8_t need = ShipDepthNeed(ship);
	const std::vector<WaterRegionPatchDesc> start_patches = ShipStartPatches(ship, v->tile);
	if (start_patches.empty()) return nullptr;
	const WaterRegionPatchDesc start_patch = start_patches.front();
	for (const WaterRegionPatchDesc &patch : start_patches) {
		patches_to_search.push_back(patch);
		visited_patch_hashes.insert(CalculateWaterRegionPatchHash(patch));
	}

	while (!patches_to_search.empty()) {
		/* Remove first patch from the queue and make it the current patch. */
		const WaterRegionPatchDesc current_node = patches_to_search.front();
		patches_to_search.pop_front();

		/* Add neighbours of the current patch to the search queue. */
		VisitWaterRegionPatchCallback visit_func = [&](const WaterRegionPatchDesc &water_region_patch) {
			/* Note that we check the max distance per axis, not the total distance. */
			if (Delta(water_region_patch.x, start_patch.x) > max_region_distance ||
					Delta(water_region_patch.y, start_patch.y) > max_region_distance) return;

			const uint32_t hash = CalculateWaterRegionPatchHash(water_region_patch);
			auto res = visited_patch_hashes.insert(hash);
			if (res.second) {
				patches_to_search.push_back(water_region_patch);
			}
		};

		VisitWaterRegionPatchNeighbours(current_node, visit_func);
	}

	/* Step 2: Find the closest depot within the reachable Water Region Patches. */
	const uint max_distance_sq = max_distance * max_distance;
	const Depot *best_depot = nullptr;
	uint best_dist_sq = std::numeric_limits<uint>::max();
	for (const Depot *depot : Depot::Iterate()) {
		const TileIndex tile = depot->xy;
		if (IsShipDepotTile(tile) && IsInfraTileUsageAllowed(VehicleType::Ship, v->owner, tile)) {
			const uint dist_sq = DistanceSquare(tile, v->tile);
			/* A depot too shallow has no patch, which hashes as an aqueduct head's. */
			const WaterRegionPatchDesc depot_patch = GetWaterRegionPatchInfo(tile, need);
			if (depot_patch.label == INVALID_WATER_REGION_PATCH && need > 0) continue;
			if (dist_sq < best_dist_sq && dist_sq <= max_distance_sq &&
					visited_patch_hashes.count(CalculateWaterRegionPatchHash(depot_patch)) > 0) {
				best_dist_sq = dist_sq;
				best_depot = depot;
			}
		}
	}

	return best_depot;
}

static void CheckIfShipNeedsService(Vehicle *v)
{
	if (Company::Get(v->owner)->settings.vehicle.servint_ships == 0 || !v->NeedsAutomaticServicing()) return;
	if (v->IsChainInDepot()) {
		VehicleServiceInDepot(v);
		return;
	}

	uint max_distance = _settings_game.pf.yapf.maximum_go_to_depot_penalty / YAPF_TILE_LENGTH;

	const Depot *depot = FindClosestShipDepot(v, max_distance);

	if (depot == nullptr) {
		if (v->current_order.IsType(OT_GOTO_DEPOT)) {
			v->current_order.MakeDummy();
			SetWindowWidgetDirty(WindowClass::VehicleView, v->index, WID_VV_START_STOP);
		}
		return;
	}

	v->current_order.MakeGoToDepot(depot->index, {OrderDepotTypeFlag::Service});
	v->SetDestTile(depot->xy);
	SetWindowWidgetDirty(WindowClass::VehicleView, v->index, WID_VV_START_STOP);
}

/**
 * Update the caches of this ship.
 */
void Ship::UpdateCache()
{
	const ShipVehicleInfo *svi = ShipVehInfo(this->engine_type);

	/* Get speed fraction for the current water type. Aqueducts are always canals. */
	bool is_ocean = GetEffectiveWaterClass(this->tile) == WaterClass::Sea;
	uint raw_speed = GetVehicleProperty(this, PROP_SHIP_SPEED, svi->max_speed);
	this->vcache.cached_max_speed = svi->ApplyWaterClassSpeedFrac(raw_speed, is_ocean);

	/* Update cargo aging period. */
	for (Ship *u = this; u != nullptr; u = u->Next()) {
		u->vcache.cached_cargo_age_period = GetVehicleProperty(u, PROP_SHIP_CARGO_AGE_PERIOD, EngInfo(u->engine_type)->cargo_age_period);
	}

	this->UpdateVisualEffect();

	SetBit(this->vcache.cached_veh_flags, VCF_LAST_VISUAL_EFFECT);
}

Money Ship::GetRunningCost() const
{
	const Engine *e = this->GetEngine();
	uint cost_factor = GetVehicleProperty(this, PROP_SHIP_RUNNING_COST_FACTOR, e->VehInfo<ShipVehicleInfo>().running_cost);
	Money cost = WornRunningCost(this, GetPrice(Price::RunningShip, cost_factor, e->GetGRF()));

	if (this->cur_speed == 0) {
		if (this->IsInDepot()) {
			/* running costs if in depot */
			cost = CeilDivT<Money>(cost, _settings_game.difficulty.vehicle_costs_in_depot);
		} else {
			/* running costs if stopped */
			cost = CeilDivT<Money>(cost, _settings_game.difficulty.vehicle_costs_when_stopped);
		}
	}
	return cost;
}

void Ship::OnNewDay()
{
	/* A crew boat is free: it never ages, loses value or costs anything. */
	if (!this->IsPrimaryVehicle() || this->IsCompanyVan()) return;

	if ((++this->day_counter & 7) == 0) {
		DecreaseVehicleValue(this);
	}
	if (!EconTime::UsingWallclockUnits()) AgeVehicle(this);
	EconomyAgeVehicle(this);
}

void Ship::OnPeriodic()
{
	if (!this->IsPrimaryVehicle() || this->IsCompanyVan()) return;

	CheckVehicleBreakdown(this);
	CheckIfShipNeedsService(this);

	CheckOrders(this);

	if (this->running_ticks == 0) return;

	AddVehicleWear(this);

	CommandCost cost(ExpensesType::ShipRun, this->GetRunningCost() * this->running_ticks / (DAYS_IN_YEAR * DAY_TICKS));

	this->profit_this_year -= cost.GetCost();
	this->running_ticks = 0;

	SubtractMoneyFromCompanyFract(this->owner, cost);
	ChargePeepFuel(this);

	SetWindowDirty(WindowClass::VehicleDetails, this->index);
	/* we need this for the profit */
	DirtyVehicleListWindowForVehicle(this);
}

Trackdir Ship::GetVehicleTrackdir() const
{
	if (this->vehstatus.Test(VehState::Crashed)) return INVALID_TRACKDIR;

	if (this->IsInDepot()) {
		/* We'll assume the ship is facing outwards */
		return DiagDirToDiagTrackdir(GetShipDepotDirection(this->tile));
	}

	if (this->state == TRACK_BIT_WORMHOLE) {
		/* ship on aqueduct, so just use its direction and assume a diagonal track */
		return DiagDirToDiagTrackdir(DirToDiagDir(this->direction));
	}

	return TrackDirectionToTrackdir(FindFirstTrack(this->state), this->direction);
}

void Ship::MarkDirty()
{
	this->colourmap = PAL_NONE;
	this->InvalidateImageCache();
	this->UpdateViewport(true, false);
	this->UpdateCache();
}

void Ship::PlayLeaveStationSound(bool force) const
{
	if (PlayVehicleSound(this, VSE_START, force)) return;
	SndPlayVehicleFx(ShipVehInfo(this->engine_type)->sfx, this);
}

TileIndex Ship::GetOrderStationLocation(StationID station)
{
	if (station == this->last_station_visited) this->last_station_visited = StationID::Invalid();

	const Station *st = Station::Get(station);
	if (CanVehicleUseStation(this, st)) {
		return st->xy;
	} else {
		this->IncrementRealOrderIndex();
		return {};
	}
}

void Ship::UpdateDeltaXY()
{
	if (!this->IsPrimaryVehicle()) return;

	/* A long ship's box runs its whole hull, so it sorts right against the quay or pier it lies along. */
	this->bounds = {{-3, -3, 0}, {6, 6, 6}, {}};
	if (IsDiagonalDirection(this->rotation)) {
		const int8_t half = static_cast<int8_t>(std::max<uint>(TILE_SIZE, ShipLengthTiles(this) * TILE_SIZE / 2));
		/* The sprite stays where a stock ship's box puts it, whatever the box. */
		const int8_t pin = static_cast<int8_t>(half - static_cast<int>(TILE_SIZE));
		const bool along_x = this->rotation == Direction::NE || this->rotation == Direction::SW;
		if (along_x) {
			this->bounds.origin.x = -half;
			this->bounds.extent.x = 2 * half;
			this->bounds.offset.x = pin;
		} else {
			this->bounds.origin.y = -half;
			this->bounds.extent.y = 2 * half;
			this->bounds.offset.y = pin;
		}
	}

	if (this->direction != this->rotation) {
		/* If we are rotating, then it is possible the ship was moved to its next position. In that
		 * case, because we are still showing the old direction, the ship will appear to glitch sideways
		 * slightly. We can work around this by applying an additional offset to make the ship appear
		 * where it was before it moved. */
		this->bounds.origin.x -= this->x_pos - this->rotation_x_pos;
		this->bounds.origin.y -= this->y_pos - this->rotation_y_pos;
	}
}

bool RecentreShipSpriteBounds(Vehicle *v)
{
	Ship *ship = Ship::From(v);
	if (ship->rotation != ship->cur_image_valid_dir) {
		ship->cur_image_valid_dir  = Direction::Invalid;
		ship->sprite_seq_bounds.left = -16;
		ship->sprite_seq_bounds.right = 16;
		ship->sprite_seq_bounds.top = -16;
		ship->sprite_seq_bounds.bottom = 16;
		return true;
	}
	return false;
}

int Ship::GetEffectiveMaxSpeed() const
{
	int max_speed = this->vcache.cached_max_speed;

	if (this->critical_breakdown_count == 0) return max_speed;

	for (uint i = 0; i < this->critical_breakdown_count; i++) {
		max_speed = std::min(max_speed - (max_speed / 3) + 1, max_speed);
	}

	/* clamp speed to be no less than lower of 5mph and 1/8 of base speed */
	return std::max<uint16_t>(max_speed, std::min<uint16_t>(10, (this->vcache.cached_max_speed + 7) >> 3));
}

static bool CheckReverseShip(const Ship *v, Trackdir *trackdir = nullptr)
{
	/* Ask pathfinder for best direction */
	return YapfShipCheckReverse(v, trackdir);
}

/**
 * Checks whether a ship should stay in the depot.
 * @param v Ship to check.
 * @return True if the ship should stay in the depot, false if it has to leave.
 */
static bool CheckShipStayInDepot(Ship *v)
{
	if (!v->IsChainInDepot()) return false;

	if (v->current_order.IsWaitTimetabled()) {
		v->HandleWaiting(false, true);
	}
	if (v->current_order.IsType(OT_WAITING)) {
		return true;
	}

	/* Check if we should wait here for unbunching. */
	if (v->IsWaitingForUnbunching()) return true;
	if (PeepVehicleWaitsForCrew(v)) return true;

	/* We are leaving a depot, but have to go to the exact same one; re-enter */
	if (v->current_order.IsType(OT_GOTO_DEPOT) &&
			IsShipDepotTile(v->tile) && GetDepotIndex(v->tile) == v->current_order.GetDestination()) {
		VehicleEnterDepot(v);
		return true;
	}

	/* Don't leave depot if no destination set */
	if (v->dest_tile == INVALID_TILE) return true;

	/* A ship too deep for the water round its depot stays in and is lost (DESIGN.md Water depth). */
	if (ShipStartPatches(v, v->tile).empty() || ShipStranded(v)) {
		v->HandlePathfindingResult(false);
		return true;
	}

	/* Don't leave depot if another vehicle is already entering/leaving */
	/* This helps avoid CPU load if many ships are set to start at the same time */
	if (HasVehicleOnTile<VehicleType::Ship>(v->tile, [](const Ship *u) { return u->cur_speed != 0; })) {
		return true;
	}

	const Trackdir trackdir = v->GetVehicleTrackdir();
	assert_msg(IsDiagonalTrackdir(trackdir), "{}", trackdir);
	v->direction = DiagDirToDir(TrackdirToExitdir(trackdir));
	if (CheckReverseShip(v)) v->direction = ReverseDir(v->direction);

	/* Double-ended always exit a depot with the first end facing forward, consistent with train reversal behaviour. */
	v->flags.Reset(VehicleShipFlag::SecondEndFacingForward);

	v->state = AxisToTrackBits(GetShipDepotAxis(v->tile));
	v->rotation = v->direction;
	v->vehstatus.Reset(VehState::Hidden);
	v->UpdateIsDrawn();

	v->cur_speed = 0;
	v->UpdateViewport(true, true);
	SetWindowDirty(WindowClass::VehicleDepot, v->tile.base());

	VehicleServiceInDepot(v);
	v->LeaveUnbunchingDepot();
	v->PlayLeaveStationSound();
	InvalidateWindowData(WindowClass::VehicleDepot, v->tile.base());
	DirtyVehicleListWindowForVehicle(v);

	return false;
}

static inline void UpdateShipSpeed(Vehicle *v, uint speed)
{
	if (v->cur_speed == speed) return;

	v->cur_speed = speed;

	/* updates statusbar only if speed have changed to save CPU time */
	SetWindowWidgetDirty(WindowClass::VehicleView, v->index, WID_VV_START_STOP);

	if (HasBit(v->vcache.cached_veh_flags, VCF_REDRAW_ON_SPEED_CHANGE)) {
		v->InvalidateImageCacheOfChain();
	}
}

/** Speed a ship still sails at while it brakes for its dock, so it reaches the docking tile and never stands short. */
static constexpr int SHIP_BRAKE_CRAWL = 16;

/**
 * Subspeed @p v sheds a tick when it brakes for its dock: 1.5 times what it gains a tick, as a road vehicle does for
 * its stop.
 */
static int ShipStopBraking(const Ship *v)
{
	return std::max(SoftSpeedChange(v->acceleration << 8) * 3 / 2, 1);
}

/**
 * Steps from pixel @p x, @p y to the nearest pixel of @p area. A step across both axes costs 4/3, as in
 * GetAdvanceDistance.
 */
static int ShipStepsTo(int x, int y, const TileArea &area)
{
	const int left = static_cast<int>(TileX(area.tile)) * TILE_SIZE;
	const int top = static_cast<int>(TileY(area.tile)) * TILE_SIZE;
	const int dx = std::max({left - x, x - (left + static_cast<int>(area.w * TILE_SIZE) - 1), 0});
	const int dy = std::max({top - y, y - (top + static_cast<int>(area.h * TILE_SIZE) - 1), 0});
	return std::max(dx, dy) + std::min(dx, dy) / 3;
}

static bool IsShipWater(TileIndex tile)
{
	return IsValidTile(tile) && GetTileTrackdirBits(tile, TransportType::Water, 0) != TRACKDIR_BIT_NONE;
}

/** Octile steps from @p tile to the nearest tile of @p area, the least a search step costs on the way. */
static int ShipOctileTo(TileIndex tile, const TileArea &area)
{
	const int x = static_cast<int>(TileX(tile));
	const int y = static_cast<int>(TileY(tile));
	const int left = static_cast<int>(TileX(area.tile));
	const int top = static_cast<int>(TileY(area.tile));
	const int dx = std::max({left - x, x - (left + static_cast<int>(area.w) - 1), 0});
	const int dy = std::max({top - y, y - (top + static_cast<int>(area.h) - 1), 0});
	return std::min(dx, dy) * (TILE_SIZE * 4 / 3) + (std::max(dx, dy) - std::min(dx, dy)) * TILE_SIZE;
}

/**
 * Steps on water from the edge of @p v's tile to the nearest docking tile of @p st, or INT_MAX past @p limit.
 * A step costs TILE_SIZE and a corner cut 4/3 of it, no more than a ship sails there, so the ship never brakes too
 * late. An A* search toward the station's docking area, so open water costs a corridor, not a disc.
 */
template <typename F>
static int ShipWaterStepsToDock(const Ship *v, const Station *st, F is_stop, int limit)
{
	using Node = std::pair<int, TileIndex>; // estimate, tile
	/* Ships run on the main thread, so the search reuses its storage between calls. */
	static std::vector<Node> open;
	static robin_hood::unordered_flat_map<TileIndex, int> best;
	open.clear();
	best.clear();
	const TileArea &area = st->docking_station;
	auto push = [&](TileIndex tile, int cost) {
		const int estimate = cost + ShipOctileTo(tile, area);
		if (estimate > limit) return;
		auto [it, added] = best.try_emplace(tile, cost);
		if (!added) {
			if (it->second <= cost) return;
			it->second = cost;
		}
		open.emplace_back(estimate, tile);
		std::push_heap(open.begin(), open.end(), std::greater<Node>());
	};
	push(v->tile, 0);
	while (!open.empty()) {
		std::pop_heap(open.begin(), open.end(), std::greater<Node>());
		const auto [estimate, tile] = open.back();
		open.pop_back();
		const int cost = best[tile];
		if (estimate > cost + ShipOctileTo(tile, area)) continue; // a cheaper way here came later
		if (is_stop(tile)) return cost;
		/* An aqueduct over land leads on from its far head. */
		if (IsBridgeTile(tile) && GetTunnelBridgeTransportType(tile) == TransportType::Water) {
			const TileIndex far_end = GetOtherTunnelBridgeEnd(tile);
			push(far_end, cost + DistanceManhattan(tile, far_end) * TILE_SIZE);
		}
		for (int dx = -1; dx <= 1; dx++) {
			for (int dy = -1; dy <= 1; dy++) {
				if (dx == 0 && dy == 0) continue;
				const TileIndex next = TileAddWrap(tile, dx, dy);
				if (!IsShipWater(next)) continue;
				/* A ship cuts a corner only through a water tile beside it. */
				const bool corner = dx != 0 && dy != 0;
				if (corner && !IsShipWater(TileAddWrap(tile, dx, 0)) && !IsShipWater(TileAddWrap(tile, 0, dy))) continue;
				push(next, cost + (corner ? TILE_SIZE * 4 / 3 : TILE_SIZE));
			}
		}
	}
	return INT_MAX;
}

/**
 * Highest speed @p v can sail this tick and still slow at @p braking a tick to the docking tile where it stops.
 * A ship stops dead at its dock (Vehicle::BeginLoading). Reads only saved state, so every client brakes alike
 * (DESIGN.md Faster vehicles built).
 */
static int ShipStopCap(Ship *v, int braking)
{
	if (v->cur_speed <= SHIP_BRAKE_CRAWL || !v->current_order.IsType(OT_GOTO_STATION)) return INT_MAX;
	if (v->state == TRACK_BIT_WORMHOLE || v->state == TRACK_BIT_DEPOT) return INT_MAX;
	const Station *st = Station::GetIfValid(v->current_order.GetDestination().ToStationID());
	if (st == nullptr || !st->facilities.Test(StationFacility::Dock) || st->docking_station.tile == INVALID_TILE) {
		return INT_MAX;
	}

	const int reach = v->cur_speed * v->cur_speed / braking + TILE_SIZE;
	const int anchor_reach = reach + static_cast<int>((SHIP_ANCHOR_RANGE + 1) * TILE_SIZE);
	if (ShipStepsTo(v->x_pos, v->y_pos, st->docking_station) > anchor_reach) return INT_MAX;
	if (ShipWouldAnchor(v, st) || PeepShipBrakesForEscort(v, st)) {
		/* It stops on the last tile before the anchorage, where a big ship also waits for its pilot and tugs. A Manhattan tile counts as two thirds of a
		 * step, as on a diagonal, so the ship crawls the last stretch rather than stopping short. */
		uint nearest = UINT_MAX;
		for (TileIndex tile : st->docking_tiles) {
			if (ShipReachesTile(v, tile)) nearest = std::min(nearest, DistanceManhattan(v->tile, tile));
		}
		if (nearest == UINT_MAX) return INT_MAX;
		if (nearest <= SHIP_ANCHOR_RANGE + 1) return SHIP_BRAKE_CRAWL;
		const int anchor_dist = static_cast<int>(nearest - SHIP_ANCHOR_RANGE - 1) * TILE_SIZE * 2 / 3;
		if (anchor_dist > reach) return INT_MAX;
		const uint64_t room = IntSqrt64(static_cast<uint64_t>(braking) * anchor_dist);
		return std::max<int>(static_cast<int>(std::min<uint64_t>(room, UINT16_MAX)), SHIP_BRAKE_CRAWL);
	}
	if (ShipStepsTo(v->x_pos, v->y_pos, st->docking_station) > reach) return INT_MAX;
	/* Only the dock it holds, or before its claim any free one, so it never brakes for a taken berth. */
	auto is_stop = [&](TileIndex tile) { return IsDockingTile(tile) && IsShipStopTile(v, tile, st, true); };
	TileIndex dock = INVALID_TILE;
	int straight = INT_MAX;
	for (TileIndex tile : st->docking_station) {
		if (!is_stop(tile)) continue;
		const int steps = ShipStepsTo(v->x_pos, v->y_pos, TileArea(tile, 1, 1));
		if (steps < straight) {
			straight = steps;
			dock = tile;
		}
	}
	if (straight > reach) return INT_MAX;

	int dist = straight;
	if (!v->cached_path.empty()) {
		/* The cached path leads to the dock or to the edge of the ship's water region.
		 * From there the dock is reckoned as the crow flies. */
		TileIndex tile = v->tile;
		DiagDirection exit = VehicleExitDir(v->direction, v->state);
		int along = 0;
		bool docked = false;
		for (const Trackdir td : v->cached_path) {
			/* The path holds one entry for a whole aqueduct, the far end's. */
			const bool aqueduct = IsBridgeTile(tile) && GetTunnelBridgeTransportType(tile) == TransportType::Water;
			if (aqueduct && GetTunnelBridgeDirection(tile) == exit) {
				const TileIndex far_end = GetOtherTunnelBridgeEnd(tile);
				along += (DistanceManhattan(tile, far_end) - 1) * TILE_SIZE;
				tile = far_end;
			} else {
				tile = TileAddByDiagDir(tile, exit);
			}
			if (!IsValidTile(tile) || along > reach) break;
			if (is_stop(tile)) {
				docked = true;
				break;
			}
			along += IsDiagonalTrackdir(td) ? TILE_SIZE : TILE_SIZE * 2 / 3;
			exit = TrackdirToExitdir(td);
		}
		if (!docked && IsValidTile(tile)) {
			const int centre = TILE_SIZE / 2;
			along += ShipStepsTo(TileX(tile) * TILE_SIZE + centre, TileY(tile) * TILE_SIZE + centre, TileArea(dock, 1, 1));
		}
		dist = std::max(dist, along);
	} else {
		/* The pathfinder empties the cache in the dock's water region and on the last tile before it, so a search on
		 * water finds the way round whatever stands between the ship and the dock. */
		const int by_water = ShipWaterStepsToDock(v, st, is_stop, reach + TILE_SIZE);
		if (by_water == INT_MAX) return INT_MAX;
		dist = std::max(dist, by_water - static_cast<int>(TILE_SIZE));
	}
	if (dist > reach) return INT_MAX;

	const uint64_t room = IntSqrt64(static_cast<uint64_t>(braking) * std::max(dist, 0));
	return std::max<int>(static_cast<int>(std::min<uint64_t>(room, UINT16_MAX)), SHIP_BRAKE_CRAWL);
}

/**
 * Accelerates the ship towards its target speed.
 * @param v Ship to accelerate.
 * @return Number of steps to move the ship.
 */
static uint ShipAccelerate(Vehicle *v)
{
	Ship *ship = Ship::From(v);
	const int braking = ShipStopBraking(ship);
	const int stop_cap = ShipStopCap(ship, braking);
	uint speed;

	if (v->cur_speed > stop_cap) {
		/* Up to twice the braking catches a ship up with the cap when its dock came into reach
		 * closer than it could brake for. */
		const int subspeed_before = (v->cur_speed << 8) + v->subspeed;
		const int subspeed_braked = std::max(stop_cap << 8, subspeed_before - 2 * braking);
		v->subspeed = GB(subspeed_braked, 0, 8);
		speed = subspeed_braked >> 8;
	} else {
		/* Subspeed carries the softened change, since a stock ship gains as little as one speed unit a tick. */
		const uint subspeed = (v->cur_speed << 8) + v->subspeed + (v->acceleration << 8) / VEHICLE_SPEED_UP_DIVISOR;
		v->subspeed = GB(subspeed, 0, 8);
		speed = std::min<uint>(subspeed >> 8, stop_cap);
	}
	speed = std::min<uint>(speed, ship->GetEffectiveMaxSpeed());
	speed = std::min<uint>(speed, v->current_order.GetMaxSpeed() * 2);
	speed = std::min<uint>(speed, PeepEscortPace(ship));

	/* A power fault holds speed, but not while the ship brakes for its dock. */
	if (v->breakdown_ctr == 1 && v->breakdown_type == BREAKDOWN_LOW_POWER && v->cur_speed <= stop_cap && v->cur_speed > (v->breakdown_severity * ShipVehInfo(v->engine_type)->max_speed) >> 8) {
		if ((v->tick_counter & 0x7) == 0 && v->cur_speed > 0) {
			speed = v->cur_speed - 1;
		} else {
			speed = v->cur_speed;
		}
	}

	if (v->breakdown_ctr == 1 && v->breakdown_type == BREAKDOWN_LOW_SPEED) {
		speed = std::min<uint>(speed, v->breakdown_severity);
	}

	UpdateShipSpeed(v, speed);

	const uint advance_speed = v->GetAdvanceSpeed(speed);
	const uint number_of_steps = (advance_speed + v->progress) / v->GetAdvanceDistance();
	const uint remainder = (advance_speed + v->progress) % v->GetAdvanceDistance();
	dbg_assert(remainder <= std::numeric_limits<uint8_t>::max());
	v->progress = static_cast<uint8_t>(remainder);
	v->fuel.progress += number_of_steps * v->GetAdvanceDistance();
	return number_of_steps;
}

/**
 * Ship arrives at a dock. If it is the first time, send out a news item.
 * @param v  Ship that arrived.
 * @param st Station being visited.
 */
static void ShipArrivesAt(const Vehicle *v, Station *st)
{
	/* Check if station was ever visited before */
	if (!st->had_vehicle_of_type.Test(StationVehicleType::Ship)) {
		st->had_vehicle_of_type.Set(StationVehicleType::Ship);

		AddVehicleNewsItem(
			GetEncodedString(STR_NEWS_FIRST_SHIP_ARRIVAL, st->index),
			(v->owner == _local_company) ? NewsType::ArrivalCompany : NewsType::ArrivalOther,
			v->index,
			st->index
		);
		AI::NewEvent(v->owner, new ScriptEventStationFirstVehicle(st->index, v->index));
		Game::NewEvent(new ScriptEventStationFirstVehicle(st->index, v->index));
	}
}

/** @p v moors at its berth at @p st: a crew boat lies there for its run's stop (StepPeepCrewBoat), any other ship loads. */
static void MoorShip(Ship *v, Station *st)
{
	if (v->IsCompanyVan()) {
		OnPeepCrewBoatMoored(v);
		return;
	}
	OnPeepEscortedShipMoored(v);
	ShipArrivesAt(v, st);
	v->BeginLoading();
}


/**
 * Runs the pathfinder to choose a track to continue along.
 *
 * @param v Ship to navigate
 * @param tile Tile, the ship is about to enter
 * @param tracks Available track choices on \a tile
 * @return Track to choose, or INVALID_TRACK when to reverse.
 */
static Track ChooseShipTrack(Ship *v, TileIndex tile, TrackBits tracks)
{
	bool path_found = true;
	Track track;

	if (v->dest_tile == INVALID_TILE) {
		/* No destination, don't invoke pathfinder. */
		track = TrackBitsToTrack(v->state);
		if (!IsDiagonalTrack(track)) track = TrackToOppositeTrack(track);
		if (!HasBit(tracks, track)) track = FindFirstTrack(tracks);
		path_found = false;
	} else {
		/* Attempt to follow cached path. */
		if (!v->cached_path.empty()) {
			track = TrackdirToTrack(v->cached_path.front());

			if (HasBit(tracks, track)) {
				v->cached_path.pop_front();
				/* HandlePathfindResult() is not called here because this is not a new pathfinder result. */
				return track;
			}

			/* Cached path is invalid so continue with pathfinder. */
			v->cached_path.clear();
		}

		track = YapfShipChooseTrack(v, tile, path_found, v->cached_path);
	}
	DEBUG_UPDATESTATECHECKSUM("ChooseShipTrack: v: {}, path_found: {}, track: {}", v->index, path_found, track);
	UpdateStateChecksum((((uint64_t) v->index.base()) << 32) | (path_found << 16) | track);

	v->HandlePathfindingResult(path_found);
	return track;
}

/**
 * Get the available water tracks on a tile for a ship entering a tile, none where the water is too shallow for it.
 * @param v The ship.
 * @param tile The tile about to enter.
 * @param dir The entry direction.
 * @return The available trackbits on the next tile.
 */
static inline TrackBits GetAvailShipTracks(const Ship *v, TileIndex tile, DiagDirection dir)
{
	if (!ShipMayEnterTile(v, tile)) return TRACK_BIT_NONE;
	return GetTileShipTrackStatus(tile) & DiagdirReachesTracks(dir);
}

/** Temporary data storage for testing collisions. */
struct ShipCollideChecker {

	TrackBits track_bits;   ///< Pathfinder chosen track converted to trackbits, or is v->state of requesting ship. (one bit set)
	TileIndex search_tile;  ///< The tile that we really want to check.
	Ship *v;                ///< Ship we are testing for collision.

	bool operator()(const Ship *v) const;
};

/** Helper function for collision avoidance. */
bool ShipCollideChecker::operator()(const Ship *v) const
{
	/* Don't detect vehicles on different parallel tracks. */
	TrackBits bits = this->track_bits | v->state;
	if (bits == TRACK_BIT_HORZ || bits == TRACK_BIT_VERT) return false;

	/* Don't detect ships passing on aqueduct. */
	if (abs(v->z_pos - this->v->z_pos) >= 8) return false;

	/* Pilot boats and tugs sail beside the ships they serve. */
	if (v->IsCompanyVan() && IsPeepPortBoat(v->index)) return false;

	/* Only requested tiles are checked. avoid desync. */
	if (TileVirtXY(v->x_pos, v->y_pos) != this->search_tile) return false;

	return true;
}

/**
 * Adjust speed while on aqueducts.
 * @param search_tile  Tile that the requesting ship will check, one will be added to look in front of the bow.
 * @param ramp         Ramp tile from aqueduct.
 * @param v            Ship that does the request.
 * @return Always false.
 */
static bool HandleSpeedOnAqueduct(Ship *v, TileIndex tile, TileIndex ramp)
{
	TileIndexDiffC ti = TileIndexDiffCByDir(v->direction);

	ShipCollideChecker scc;
	scc.v = v;
	scc.track_bits = TRACK_BIT_NONE;
	scc.search_tile = TileAddWrap(tile, ti.x, ti.y);

	if (scc.search_tile == INVALID_TILE) return false;

	if (IsValidTile(scc.search_tile) &&
			(HasVehicleOnTile<VehicleType::Ship>(ramp, scc) ||
			HasVehicleOnTile<VehicleType::Ship>(GetOtherTunnelBridgeEnd(ramp), scc))) {
		UpdateShipSpeed(v, v->cur_speed / 4);
	}
	return false;
}

/**
 * If there is imminent collision or worse, direction and speed will be adjusted.
 * @param tile        Tile that the ship is about to enter.
 * @param v           Ship that does the request.
 * @param tracks      The available tracks that could be followed.
 * @param track_old   The track that the pathfinder assigned.
 * @param diagdir     The DiagDirection that tile will be entered.
 * @return The new track if found.
 */
static void CheckDistanceBetweenShips(TileIndex tile, Ship *v, TrackBits tracks, Track *track_old, DiagDirection diagdir)
{
	// No checking close to docks and depots.
	if (v->current_order.IsType(OT_GOTO_STATION)) {
		Station *st = Station::Get(v->current_order.GetDestination().ToStationID());
		if (st->IsWithinRangeOfDockingTile(tile, 3)) return;
	} else if (!v->current_order.IsType(OT_GOTO_WAYPOINT)) {
		if (DistanceManhattan(v->dest_tile, tile) <= 3) return;
	}

	Track track = *track_old;
	TrackBits track_bits = TrackToTrackBits(track);

	/* Only check for collision when pathfinder did not change direction.
	 * This is done in order to keep ships moving towards the intended target. */
	TrackBits combine = (v->state | track_bits);
	if (combine != TRACK_BIT_HORZ && combine != TRACK_BIT_VERT && combine != track_bits) return;

	TileIndexDiffC ti;
	ShipCollideChecker scc;
	scc.v = v;
	scc.track_bits = track_bits;
	scc.search_tile = tile;

	bool found = HasVehicleOnTile<VehicleType::Ship>(tile, scc);

	if (!found) {
		/* Bridge entrance */
		if (IsBridgeTile(tile) && HandleSpeedOnAqueduct(v, tile, tile)) return;

		scc.track_bits = TrackToTrackBits(IsDiagonalTrack(track) ? track : TrackToOppositeTrack(track));
		ti = TileIndexDiffCByDiagDir(_ship_search_directions[track][diagdir]);
		scc.search_tile = TileAddWrap(tile, ti.x, ti.y);
		if (scc.search_tile == INVALID_TILE) return;

		found = HasVehicleOnTile<VehicleType::Ship>(scc.search_tile, scc);
	}
	if (!found) {
		scc.track_bits = track_bits;
		ti = TileIndexDiffCByDiagDir(diagdir);
		scc.search_tile = TileAddWrap(scc.search_tile, ti.x, ti.y);
		if (scc.search_tile == INVALID_TILE) return;

		found = HasVehicleOnTile<VehicleType::Ship>(scc.search_tile, scc);
	}
	if (found) {

		/* Speed adjustment related to distance. */
		UpdateShipSpeed(v, v->cur_speed / (scc.search_tile == tile ? 8 : 2));

		/* Clean none wanted trackbits, including pathfinder track, TRACK_BIT_WORMHOLE and no 90 degree turns. */
		if (IsDiagonalTrack(track)) {
			ClrBit(tracks, track);
		} else {
			tracks &= TRACK_BIT_CROSS;
		}

		/* Just follow track 1 tile and see if there is a track to follow. (try not to bang in coast or ship) */
		while (tracks != TRACK_BIT_NONE) {
			track = RemoveFirstTrack(&tracks);

			ti = TileIndexDiffCByDiagDir(_ship_search_directions[track][diagdir]);
			TileIndex tile_check = TileAddWrap(tile, ti.x, ti.y);
			if (tile_check == INVALID_TILE) continue;

			scc.search_tile = tile_check;
			scc.track_bits = TrackToTrackBits(IsDiagonalTrack(track) ? track : TrackToOppositeTrack(track));
			if (HasVehicleOnTile<VehicleType::Ship>(scc.search_tile, scc)) continue;

			TrackBits bits = GetTileShipTrackStatus(tile_check) & DiagdirReachesTracks(_ship_search_directions[track][diagdir]);
			if (!IsDiagonalTrack(track)) bits &= TRACK_BIT_CROSS;  // No 90 degree turns.

			if (bits != TRACK_BIT_NONE) {
				*track_old = track;
				v->cached_path.clear();
				break;
			}
		}
	}
}

/**
 * Test if a ship is in the centre of a lock and should move up or down.
 * @param v Ship being tested.
 * @return 0 if ship is not moving in lock, or -1 to move down, 1 to move up.
 */
static int ShipTestUpDownOnLock(const Ship *v)
{
	/* Suitable tile? */
	if (!IsTileType(v->tile, TileType::Water) || !IsLock(v->tile) || GetLockPart(v->tile) != LockPart::Middle) return 0;

	/* Must be at the centre of the lock */
	if ((v->x_pos & 0xF) != 8 || (v->y_pos & 0xF) != 8) return 0;

	DiagDirection diagdir = GetInclinedSlopeDirection(GetTileSlope(v->tile));
	dbg_assert(IsValidDiagDirection(diagdir));

	if (DirToDiagDir(v->direction) == diagdir) {
		/* Move up */
		return (v->z_pos < GetTileMaxZ(v->tile) * (int)TILE_HEIGHT) ? 1 : 0;
	} else {
		/* Move down */
		return (v->z_pos > GetTileZ(v->tile) * (int)TILE_HEIGHT) ? -1 : 0;
	}
}

/**
 * Test and move a ship up or down in a lock.
 * @param v Ship to move.
 * @return true iff ship is moving up or down in a lock.
 */
static bool ShipMoveUpDownOnLock(Ship *v)
{
	/* Moving up/down through lock */
	int dz = ShipTestUpDownOnLock(v);
	if (dz == 0) return false;

	UpdateShipSpeed(v, 0);

	if ((v->tick_counter & 7) == 0) {
		v->z_pos += dz;
		v->UpdatePosition();
		v->UpdateViewport(true, true);
	}

	return true;
}

/**
 * Test if a tile is a docking tile for the given station.
 * @param tile Docking tile to test.
 * @param station Destination station.
 * @return true iff docking tile is next to station.
 */
bool IsShipDestinationTile(TileIndex tile, StationID station)
{
	dbg_assert(IsDockingTile(tile));
	/* Check each tile adjacent to docking tile. */
	for (DiagDirection d : EnumRange(DiagDirection::End)) {
		TileIndex t = tile + TileOffsByDiagDir(d);
		if (!IsValidTile(t)) continue;
		if (IsDockTile(t) && GetStationIndex(t) == station && (IsDockWaterPart(t) || (IsDockPiece(t) && DockPieceMoorsOn(t, ReverseDiagDir(d))))) return true;
		if (IsTileType(t, TileType::Industry)) {
			const Industry *i = Industry::GetByTile(t);
			if (i->neutral_station != nullptr && i->neutral_station->index == station) return true;
		}
		if (IsTileType(t, TileType::Station) && IsOilRig(t) && GetStationIndex(t) == station) return true;
	}
	return false;
}

static void ReverseShipIntoTrackdir(Ship *v, Trackdir trackdir)
{
	static constexpr TrackdirIndexArray<Direction> _trackdir_to_direction{
		Direction::NE, Direction::SE, Direction::E, Direction::E, Direction::S, Direction::S, Direction::Invalid, Direction::Invalid,
		Direction::SW, Direction::NW, Direction::W, Direction::W, Direction::N, Direction::N, Direction::Invalid, Direction::Invalid,
	};

	v->direction = _trackdir_to_direction[trackdir];
	dbg_assert(v->direction != Direction::Invalid);
	v->state = TrackdirBitsToTrackBits(TrackdirToTrackdirBits(trackdir));

	/* Double-ended ships can instantly "turn" 180 degrees by switching which end is forward-facing. */
	if (v->GetEngine()->info.extra_flags.Test(ExtraEngineFlag::IsDoubleEnded)) {
		v->rotation = ReverseDir(v->rotation);
		v->flags.Flip(VehicleShipFlag::SecondEndFacingForward);
	}

	/* Remember our current location to avoid movement glitch */
	v->rotation_x_pos = v->x_pos;
	v->rotation_y_pos = v->y_pos;
	UpdateShipSpeed(v, 0);
	v->cached_path.clear();

	v->UpdatePosition();
	v->UpdateViewport(true, true);
}

static void ReverseShip(Ship *v)
{
	v->direction = ReverseDir(v->direction);

	/* Double-ended ships can instantly "turn" 180 degrees by switching which end is forward-facing. */
	if (v->GetEngine()->info.extra_flags.Test(ExtraEngineFlag::IsDoubleEnded)) {
		v->rotation = ReverseDir(v->rotation);
		v->flags.Flip(VehicleShipFlag::SecondEndFacingForward);
	}

	/* Remember our current location to avoid movement glitch */
	v->rotation_x_pos = v->x_pos;
	v->rotation_y_pos = v->y_pos;
	UpdateShipSpeed(v, 0);
	v->cached_path.clear();

	v->UpdatePosition();
	v->UpdateViewport(true, true);
}

/** Put ship @p v on the tile under its position after a glide, and refresh its speed cap if the water class changed. */
static void ShipGlideTile(Ship *v)
{
	const TileIndex tile = TileVirtXY(v->x_pos, v->y_pos);
	const bool water_change = GetEffectiveWaterClass(tile) != GetEffectiveWaterClass(v->tile);
	v->tile = tile;
	if (water_change) v->UpdateCache();
}

/**
 * The side, -1 or 1 across @p along, of a quay or pier that long ship @p v lies beside on its tile, when the row on the
 * far side lies open under its whole hull and has no piece past it, or 0.
 */
static int ShipQuaySide(const Ship *v, Axis along)
{
	if (ShipLengthTiles(v) < SHIP_SIDEWAYS_TILES) return 0;
	const TileIndexDiff across_step = along == Axis::X ? TileDiffXY(0, 1) : TileDiffXY(1, 0);
	int side = 0;
	if (IsDockPieceTile(v->tile + across_step)) side = 1;
	if (IsDockPieceTile(v->tile - across_step)) side = side == 0 ? -1 : 0;
	if (side == 0) return 0;
	const TileIndex out = v->tile - across_step * side;
	/* A piece past the open row would send the ship straight back. */
	if (!IsValidTile(out) || IsDockPieceTile(out - across_step * side)) return 0;
	const int at = along == Axis::X ? v->x_pos : v->y_pos;
	const int half = static_cast<int>(ShipLengthTiles(v) * TILE_SIZE / 2);
	const TileIndexDiff along_step = along == Axis::X ? TileDiffXY(1, 0) : TileDiffXY(0, 1);
	const int out_at = static_cast<int>(along == Axis::X ? TileX(out) : TileY(out));
	for (int tile_at = (at - half) / static_cast<int>(TILE_SIZE); tile_at <= (at + half - 1) / static_cast<int>(TILE_SIZE); tile_at++) {
		const TileIndex tile = out + along_step * (tile_at - out_at);
		if (!IsValidTile(tile) || !IsWaterTile(tile) || !ShipMayEnterTile(v, tile)) return 0;
	}
	return side;
}

/**
 * A ship off its track's centre line, after leaving a stretch or losing it mid-glide, drifts back 1 px a tick and then
 * heads along the track, so the normal movement finds it where it expects. A long ship beside a quay or pier drifts
 * out to the next row's centre line instead, so it turns on open water and its hull never swings over the deck.
 */
static bool ShipGlidesBackToTrack(Ship *v)
{
	if (v->state != TRACK_BIT_X && v->state != TRACK_BIT_Y) return false;
	const Axis along = v->state == TRACK_BIT_X ? Axis::X : Axis::Y;
	int32_t &across = along == Axis::X ? v->y_pos : v->x_pos;
	int off = static_cast<int>(across & 0xF) - static_cast<int>(TILE_SIZE / 2);
	const bool heads_along = IsDiagonalDirection(v->direction) && DiagDirToAxis(DirToDiagDir(v->direction)) == along;
	if (off == 0 && heads_along) return false;
	/* On the centre line it checks for a quay only where it would turn, so a ship sailing along a quay sails on. */
	const int quay_side = ShipQuaySide(v, along);
	off += quay_side * static_cast<int>(TILE_SIZE);
	if (off == 0) {
		Direction want = AxisToDirection(along);
		if (DirDifference(v->direction, want) > DirDiff::Right90 && DirDifference(v->direction, want) < DirDiff::Left90) want = ReverseDir(want);
		v->direction = want;
		v->rotation_x_pos = v->x_pos;
		v->rotation_y_pos = v->y_pos;
		return true;
	}
	v->cur_speed = 0;
	v->subspeed = 0;
	across -= Clamp(off, -1, 1);
	/* Gliding out, it steps over its own tile's centre line, where it would count as back on its track. */
	if (quay_side != 0 && (across & 0xF) == TILE_SIZE / 2) across -= Clamp(off, -1, 1);
	ShipGlideTile(v);
	v->UpdatePosition();
	if (!v->vehstatus.Test(VehState::Hidden)) v->UpdateViewport(true, false);
	return true;
}

/** Ticks a towed ship waits between pixels as its tugs push it sideways, as a mask, so the push takes seconds. */
static constexpr uint SHIP_PUSH_MASK = 3;

/** Of the two ways along @p along, the one nearer @p v's heading, or toward @p ahead (its sign) when it heads straight across. */
static Direction NearerWayAlong(const Ship *v, Axis along, int ahead)
{
	Direction want = AxisToDirection(along);
	const DirDiff diff = DirDifference(v->direction, want);
	if (diff == DirDiff::Right90 || diff == DirDiff::Left90) {
		/* AxisToDirection gives SW or SE, the way toward higher tiles. */
		return ahead < 0 ? ReverseDir(want) : want;
	}
	return diff > DirDiff::Right90 && diff < DirDiff::Left90 ? ReverseDir(want) : want;
}

/**
 * Brings @p v alongside the stretch it holds once it sails onto it: across to its lane, then along to the stretch's
 * middle, turning on the spot between, and moors there. A long hull turns first, a tile out, and then glides along
 * and sideways onto its lane, so it never swings over the quay. @return Whether it glided or moored this tick.
 */
static bool ShipGlidesToMoor(Ship *v)
{
	Point target;
	Axis along;
	if (!ShipMooringTarget(v, target, along)) return ShipGlidesBackToTrack(v);
	v->cur_speed = 0;
	v->subspeed = 0;
	v->progress = 0;
	const int dx = target.x - v->x_pos;
	const int dy = target.y - v->y_pos;
	const int along_left = along == Axis::X ? dx : dy;
	const bool sideways = ShipLengthTiles(v) >= SHIP_SIDEWAYS_TILES;
	int step_x;
	int step_y;
	if (sideways) {
		const bool along_done = along_left == 0;
		if (along_done && (v->tick_counter & SHIP_PUSH_MASK) != 0 && PeepEscortStateOf(v) == PeepEscortState::UnderTow) return true;
		step_x = (along == Axis::X || along_done) ? Clamp(dx, -1, 1) : 0;
		step_y = (along == Axis::Y || along_done) ? Clamp(dy, -1, 1) : 0;
	} else {
		const bool across_done = (along == Axis::X ? dy : dx) == 0;
		step_x = (along == Axis::Y || across_done) ? Clamp(dx, -1, 1) : 0;
		step_y = (along == Axis::X || across_done) ? Clamp(dy, -1, 1) : 0;
	}
	Direction want;
	if (sideways || (step_x == 0 && step_y == 0)) {
		/* Moored side on: of the two ways along the stretch, the one nearer its heading. */
		want = NearerWayAlong(v, along, along_left);
	} else {
		want = DiagDirToDir(step_x > 0 ? DiagDirection::SW : step_x < 0 ? DiagDirection::NE : step_y > 0 ? DiagDirection::SE : DiagDirection::NW);
	}
	if (v->direction != want) {
		v->direction = want;
		v->rotation_x_pos = v->x_pos;
		v->rotation_y_pos = v->y_pos;
		return true;
	}
	if (step_x == 0 && step_y == 0) {
		Station *st = Station::Get(v->berth_station);
		v->berth_wait = _state_ticks;
		v->last_station_visited = st->index;
		Debug(misc, 3, "[berth] moor ship {} station {} tick {} tile {}_{} len {} at {} {} dir {}", v->index, st->index, _state_ticks.base(), TileX(v->berth_tile), TileY(v->berth_tile),
				v->berth_len, v->x_pos, v->y_pos, to_underlying(v->direction));
		MoorShip(v, st);
		return true;
	}
	v->x_pos += step_x;
	v->y_pos += step_y;
	ShipGlideTile(v);
	v->state = AxisToTrackBits(along);
	v->UpdatePosition();
	if (!v->vehstatus.Test(VehState::Hidden)) v->UpdateViewport(true, false);
	return true;
}

static void ShipController(Ship *v)
{
	v->tick_counter++;
	v->current_order_time++;

	if (v->HandleBreakdown()) return;

	if (v->vehstatus.Test(VehState::Stopped)) {
		ShipCheckBerth(v);
		return;
	}

	/* A crew boat sails its peeps run instead of orders and never loads, but takes berths like any ship (StepPeepCrewBoat). */
	if (!v->IsCompanyVan()) {
		if (ProcessOrders(v) && CheckReverseShip(v)) return ReverseShip(v);

		v->HandleLoading();
	}
	ShipCheckBerth(v);
	if (v->current_order.IsType(OT_LOADING)) return;

	if (CheckShipStayInDepot(v)) return;
	if (ShipStaysAtAnchor(v)) return;
	if (!v->IsCompanyVan() && PeepShipHeldForEscort(v)) return;

	v->ShowVisualEffect(UINT_MAX);

	/* Rotating on spot, slower while tugs swing a big ship. */
	if (v->direction != v->rotation) {
		if ((v->tick_counter & PeepShipTurnMask(v)) == 0) {
			DirDiff diff = DirDifference(v->direction, v->rotation);
			v->rotation = ChangeDir(v->rotation, LimitDirDiff(diff));
			v->UpdateViewport(true, true);
		}
		return;
	}

	if (ShipGlidesToMoor(v)) return;
	if (ShipMoveUpDownOnLock(v)) return;

	uint number_of_steps = ShipAccelerate(v);
	if (number_of_steps == 0 && v->current_order.IsType(OT_LEAVESTATION)) number_of_steps = 1;
	for (uint i = 0; i < number_of_steps; ++i) {
		if (ShipMoveUpDownOnLock(v)) return;
		Point target;
		Axis along;
		if (ShipMooringTarget(v, target, along)) return;

		GetNewVehiclePosResult gp = GetNewVehiclePos(v);
		if (v->state != TRACK_BIT_WORMHOLE) {
			/* Not on a bridge */
			if (gp.old_tile == gp.new_tile) {
				/* Staying in tile */
				if (v->IsInDepot()) {
					gp.x = v->x_pos;
					gp.y = v->y_pos;
				} else {
					/* Not inside depot */
					auto vets = VehicleEnterTile(v, gp.new_tile, gp.x, gp.y);
					if (vets.Test(VehicleEnterTileState::CannotEnter)) return ReverseShip(v);

					/* A leave station order only needs one tick to get processed, so we can
					 * always skip ahead. */
					if (v->current_order.IsType(OT_LEAVESTATION)) {
						StationID station_id = v->current_order.GetDestination().ToStationID();
						v->current_order.Free();

						bool may_reverse = ProcessOrders(v);

						if (v->current_order.IsType(OT_GOTO_STATION) && v->current_order.GetDestination() == station_id &&
								IsDockingTile(gp.new_tile) && Company::Get(v->owner)->settings.remain_if_next_order_same_station) {
							Station *st = Station::Get(station_id);
							if (st->facilities.Test(StationFacility::Dock) && st->docking_station.Contains(gp.new_tile) && ShipMayMoor(v, st, gp.new_tile)) {
								v->last_station_visited = station_id;
								MoorShip(v, st);
								return;
							}
						}

						if (v->flags.Test(VehicleShipFlag::Anchored)) return;
						v->PlayLeaveStationSound();

						SetWindowWidgetDirty(WindowClass::VehicleView, v->index, WID_VV_START_STOP);
						if (may_reverse && CheckReverseShip(v)) return ReverseShip(v);
						/* Test if continuing forward would lead to a dead-end, moving into the dock. */
						const DiagDirection exitdir = VehicleExitDir(v->direction, v->state);
						const TileIndex tile = TileAddByDiagDir(v->tile, exitdir);
						if (TrackdirBitsToTrackBits(GetTileTrackdirBits(tile, TransportType::Water, 0, exitdir)) == TRACK_BIT_NONE) return ReverseShip(v);
					} else if (v->dest_tile != INVALID_TILE) {
						/* We have a target, let's see if we reached it... */
						if (v->current_order.IsType(OT_GOTO_WAYPOINT) &&
								DistanceManhattan(v->dest_tile, gp.new_tile) <= 3) {
							/* We got within 3 tiles of our target buoy, so let's skip to our
							 * next order */
							UpdateVehicleTimetable(v, true);
							v->IncrementRealOrderIndex();
							v->current_order.MakeDummy();
						} else if (v->current_order.IsType(OT_GOTO_DEPOT) &&
								v->dest_tile == gp.new_tile) {
							/* Depot orders really need to reach the tile */
							if ((gp.x & 0xF) == 8 && (gp.y & 0xF) == 8) {
								VehicleEnterDepot(v);
								return;
							}
						} else if (v->current_order.IsType(OT_GOTO_STATION) && IsDockingTile(gp.new_tile)) {
							/* Process station in the orderlist. */
							Station *st = Station::Get(v->current_order.GetDestination().ToStationID());
							if (!st->facilities.Test(StationFacility::Dock)) {
								/* Leave stations without docks right away. */
								if (st->docking_station.Contains(gp.new_tile) && IsShipDestinationTile(gp.new_tile, st->index)) {
									v->last_station_visited = st->index;
									v->current_order.MakeLeaveStation();
									v->IncrementRealOrderIndex();
								}
							} else if (st->docking_station.Contains(gp.new_tile) && ShipMayMoor(v, st, gp.new_tile)) {
								v->last_station_visited = st->index;
								MoorShip(v, st);
							} else if (v->flags.Test(VehicleShipFlag::Anchored)) {
								return;
							}
						}
					}
				}
			} else {
				/* New tile */
				if (!IsValidTile(gp.new_tile)) return ReverseShip(v);
				if (ShipAnchorsBefore(v, gp.new_tile)) return;

				const DiagDirection diagdir = DiagdirBetweenTiles(gp.old_tile, gp.new_tile);
				dbg_assert(diagdir != DiagDirection::Invalid);
				const TrackBits tracks = GetAvailShipTracks(v, gp.new_tile, diagdir);
				if (tracks == TRACK_BIT_NONE) {
					Trackdir trackdir = INVALID_TRACKDIR;
					/* Stranded by its draft: lost, and turned without a search that cannot succeed. */
					if (ShipStranded(v)) {
						v->HandlePathfindingResult(false);
						return ReverseShip(v);
					}
					CheckReverseShip(v, &trackdir);
					if (trackdir == INVALID_TRACKDIR) return ReverseShip(v);
					return ReverseShipIntoTrackdir(v, trackdir);
				}

				/* Choose a direction, and continue if we find one */
				Track track = ChooseShipTrack(v, gp.new_tile, tracks);
				if (track == INVALID_TRACK) return ReverseShip(v);

				/* Try to avoid collision and keep distance between ships. */
				if (_settings_game.vehicle.ship_collision_avoidance) CheckDistanceBetweenShips(gp.new_tile, v, tracks, &track, diagdir);

				/* Update XY to reflect the entrance to the new tile, and select the direction to use */
				Direction chosen_dir = VehicleEnterTileCoordinates(gp, diagdir, track);

				/* Call the landscape function and tell it that the vehicle entered the tile */
				auto vets = VehicleEnterTile(v, gp.new_tile, gp.x, gp.y);
				if (vets.Test(VehicleEnterTileState::CannotEnter)) return ReverseShip(v);

				if (!vets.Test(VehicleEnterTileState::EnteredWormhole)) {
					v->tile = gp.new_tile;
					v->state = TrackToTrackBits(track);

					/* Update ship cache when the water class changes. Aqueducts are always canals. */
					if (GetEffectiveWaterClass(gp.old_tile) != GetEffectiveWaterClass(gp.new_tile)) v->UpdateCache();
				}

				const Direction new_direction = chosen_dir;
				const DirDiff diff = DirDifference(new_direction, v->direction);
				switch (diff) {
					case DirDiff::Same:
					case DirDiff::Right45:
					case DirDiff::Left45:
						/* Continue at speed */
						v->rotation = v->direction = new_direction;
						break;

					default:
						/* Stop for rotation */
						UpdateShipSpeed(v, 0);
						v->direction = new_direction;
						/* Remember our current location to avoid movement glitch */
						v->rotation_x_pos = v->x_pos;
						v->rotation_y_pos = v->y_pos;
						break;
				}
			}
		} else {
			/* On a bridge */
			if (!IsTileType(gp.new_tile, TileType::TunnelBridge) || !VehicleEnterTile(v, gp.new_tile, gp.x, gp.y).Test(VehicleEnterTileState::EnteredWormhole)) {
				if (_settings_game.vehicle.ship_collision_avoidance && gp.new_tile != TileVirtXY(v->x_pos, v->y_pos)) HandleSpeedOnAqueduct(v, gp.new_tile, v->tile);
				v->x_pos = gp.x;
				v->y_pos = gp.y;
				v->UpdatePosition();
				if (!v->vehstatus.Test(VehState::Hidden)) v->UpdateViewport(true, false);
				continue;
			}
			/* Bridge exit */
			if (_settings_game.vehicle.ship_collision_avoidance && gp.new_tile != TileVirtXY(v->x_pos, v->y_pos)) HandleSpeedOnAqueduct(v, gp.new_tile, v->tile);

			/* Ship is back on the bridge head, we need to consume its path
			 * cache entry here as we didn't have to choose a ship track. */
			if (!v->cached_path.empty()) v->cached_path.pop_front();
		}

		/* update image of ship, as well as delta XY */
		v->x_pos = gp.x;
		v->y_pos = gp.y;

		v->UpdatePosition();
		v->UpdateViewport(true, true);
	}
}

bool Ship::Tick()
{
	DEBUG_UPDATESTATECHECKSUM("Ship::Tick: v: {}, x: {}, y: {}", this->index, this->x_pos, this->y_pos);
	UpdateStateChecksum((((uint64_t) this->x_pos) << 32) | this->y_pos);
	if (!(this->vehstatus.Test(VehState::Stopped) || this->IsWaitingInDepot() || PeepVehicleHeldForCrew(this))) this->running_ticks++;

	if (this->IsCompanyVan()) {
		const PeepCompanyShipAction action = IsPeepPortBoat(this->index) ? StepPeepPortBoat(this) : StepPeepCrewBoat(this);
		if (action == PeepCompanyShipAction::Gone) return false;
		if (action == PeepCompanyShipAction::Halt) return true;
	}
	ShipController(this);
	PeepCheckShipHull(this);

	return true;
}

void Ship::SetDestTile(TileIndex tile)
{
	if (tile == this->dest_tile) return;
	this->cached_path.clear();
	this->dest_tile = tile;
}

/**
 * Build a ship.
 * @param tile     tile of the depot where ship is built.
 * @param flags    type of operation.
 * @param e        the engine to build.
 * @param[out] ret the vehicle that has been built.
 * @return the cost of this operation or an error.
 */
CommandCost CmdBuildShip(TileIndex tile, DoCommandFlags flags, const Engine *e, Vehicle **ret)
{
	tile = GetShipDepotNorthTile(tile);
	if (flags.Test(DoCommandFlag::Execute)) {
		int x;
		int y;

		const ShipVehicleInfo *svi = &e->VehInfo<ShipVehicleInfo>();

		Ship *v = Ship::Create();
		*ret = v;

		v->owner = _current_company;
		v->tile = tile;
		x = TileX(tile) * TILE_SIZE + TILE_SIZE / 2;
		y = TileY(tile) * TILE_SIZE + TILE_SIZE / 2;
		v->x_pos = x;
		v->y_pos = y;
		v->z_pos = GetSlopePixelZ(x, y);

		v->direction = DiagDirToDir(GetShipDepotDirection(tile));

		/* UpdateDeltaXY() requires rotation to be initialised as well. */
		v->rotation = v->direction;
		v->UpdateDeltaXY();

		v->vehstatus = {VehState::Hidden, VehState::Stopped, VehState::DefaultPalette};

		v->spritenum = svi->image_index;
		v->cargo_type = e->GetDefaultCargoType();
		assert(IsValidCargoType(v->cargo_type));
		v->cargo_cap = svi->capacity;
		v->refit_cap = 0;

		v->last_station_visited = StationID::Invalid();
		v->last_loading_station = StationID::Invalid();
		v->engine_type = e->index;

		v->reliability = e->reliability;
		v->reliability_spd_dec = e->reliability_spd_dec;
		v->breakdown_chance_factor = 64; // ships have a 50% lower breakdown chance than normal
		v->max_age = e->GetLifeLengthInDays();

		v->state = TRACK_BIT_DEPOT;

		v->SetServiceInterval(Company::Get(_current_company)->settings.vehicle.servint_ships);
		v->date_of_last_service = EconTime::CurDate();
		v->date_of_last_service_newgrf = CalTime::CurDate();
		v->build_year = CalTime::CurYear();
		v->sprite_seq.Set(SPR_IMG_QUERY);
		v->random_bits = Random();

		v->acceleration = svi->acceleration;

		if (e->flags.Test(EngineFlag::ExclusivePreview)) v->vehicle_flags.Set(VehicleFlag::BuiltAsPrototype);
		v->SetServiceIntervalIsPercent(Company::Get(_current_company)->settings.vehicle.servint_ispercent);
		v->vehicle_flags.Set(VehicleFlag::AutomateTimetable, Company::Get(_current_company)->settings.vehicle.auto_timetable_by_default);
		v->vehicle_flags.Set(VehicleFlag::TimetableSeparation, Company::Get(_current_company)->settings.vehicle.auto_separation_by_default);

		v->InvalidateNewGRFCacheOfChain();

		v->cargo_cap = e->DetermineCapacity(v);

		AddArticulatedParts(v);
		v->InvalidateNewGRFCacheOfChain();
		/* A hold starts at its engine's capacity property, so the capacity callback gives it the front's figure. */
		for (Ship *u = v->Next(); u != nullptr; u = u->Next()) {
			u->cargo_cap = u->GetEngine()->DetermineCapacity(u);
			u->InvalidateNewGRFCache();
		}
		/* After the parts, since it sets each hold's cargo age period. */
		v->UpdateCache();

		v->UpdatePosition();
		InvalidateVehicleTickCaches();
	}

	return CommandCost();
}

ClosestDepot Ship::FindClosestDepot() const
{
	const Depot *depot = FindClosestShipDepot(this, MAX_SHIP_DEPOT_SEARCH_DISTANCE);
	if (depot == nullptr) return ClosestDepot();

	return ClosestDepot(depot->xy, depot->index);
}
