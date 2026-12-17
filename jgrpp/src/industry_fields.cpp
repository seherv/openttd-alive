/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file industry_fields.cpp A farm's fields as one block joined to its buildings: planting, letting go, losses and the town's answer (DESIGN.md Farm fields).
 * The block is what a flood over the farm's fields reaches from its ring, so clearing, the rim test, planting and the checks cannot disagree.
 */

#include "stdafx.h"
#include "industry_fields.h"
#include "bridge_map.h"
#include "cargo_type.h"
#include "clear_map.h"
#include "company_base.h"
#include "company_func.h"
#include "command_func.h"
#include "core/backup_type.hpp"
#include "core/format.hpp"
#include "core/random_func.hpp"
#include "economy_func.h"
#include "fields_map.h"
#include "industry_map.h"
#include "landscape.h"
#include "landscape_cmd.h"
#include "map_func.h"
#include "openttd.h"
#include "road_func.h"
#include "settings_type.h"
#include "town.h"
#include "tree_map.h"
#include "viewport_func.h"
#include "water_map.h"
#include "window_func.h"
#include "table/strings.h"
#include "peeps/peep.h"
#include "peeps/peep_town.h"

#include <algorithm>
#include <array>
#include <map>

#include "safeguards.h"

/** Fields a farm plants at its type's table rates, so 60 at half and 180 at 1.5 times. */
static constexpr uint FARM_TABLE_SIZE = 120;
/** Open land a farm site needs behind its front when its type has one size. */
static constexpr uint FARM_MIN_ROOM = 60;
/** How far the lane in front of a farm runs past its ring. */
static constexpr int FARM_LANE_LENGTH = 20;

/** Hedge looks a temperate patch picks from, as stock planting did. */
static constexpr std::array<uint8_t, 16> PATCH_HEDGES = {1, 1, 1, 1, 1, 3, 3, 4, 4, 4, 5, 5, 5, 6, 6, 6};

/** The 8 neighbours of a tile in order round it, so the sides sit at the odd places. */
static constexpr std::array<TileIndexDiffC, 8> AROUND = {{{-1, -1}, {0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}}};
/** The 4 side neighbours of a tile. */
static constexpr std::array<TileIndexDiffC, 4> SIDES = {{{-1, 0}, {1, 0}, {0, -1}, {0, 1}}};

bool IsFieldFarmType(IndustryType type)
{
	return GetIndustrySpec(type)->behaviour.Any({IndustryBehaviour::PlantFields, IndustryBehaviour::PlantOnBuild});
}

bool IsFieldFarm(const Industry *i)
{
	return IsFieldFarmType(i->type);
}

/** The farm of the field on @p tile, or nullptr when the tile holds no field or an orphan one. */
Industry *GetLivingFarm(TileIndex tile)
{
	if (!IsTileType(tile, TileType::Fields)) return nullptr;
	return Industry::GetIfValid(GetIndustryIndexOfField(tile));
}

bool IsLivingField(TileIndex tile)
{
	return GetLivingFarm(tile) != nullptr;
}

TileArea FarmBox(const Industry *i)
{
	TileArea box = i->location;
	return box.Expand(FARM_REACH);
}

uint CountFarmFields(const Industry *i)
{
	uint count = 0;
	for (const TileIndex tile : FarmBox(i)) {
		if (IsTileType(tile, TileType::Fields) && GetIndustryIndexOfField(tile) == i->index) count++;
	}
	return count;
}

/** Whether a station took any of the farm's crops last month, so the farm keeps its fields from a growing town. */
bool FarmServed(const Industry *i)
{
	return std::ranges::any_of(i->Produced(), [](const Industry::ProducedCargo &p) {
		return IsValidCargoType(p.cargo) && p.history[LAST_MONTH].transported > 0;
	});
}

uint SumProductRates(const Industry *i)
{
	uint sum = 0;
	for (const Industry::ProducedCargo &p : i->Produced()) {
		if (IsValidCargoType(p.cargo)) sum += p.rate;
	}
	return sum;
}

/** The rates its type's table gives the products of @p i, summed. */
uint SumTableRates(const Industry *i)
{
	const IndustrySpec *spec = GetIndustrySpec(i->type);
	uint table = 0;
	for (size_t slot = 0; slot < i->Produced().size(); slot++) {
		if (IsValidCargoType(i->Produced()[slot].cargo)) table += spec->production_rate[slot];
	}
	return table;
}

/** The size a farm's rates give: #FARM_TABLE_SIZE fields at its type's table rates, its products summed. */
uint16_t FarmSizeFromRates(const Industry *i)
{
	const uint table = SumTableRates(i);
	if (table == 0) return FARM_TABLE_SIZE;
	return ClampTo<uint16_t>(std::max<uint>(1, (FARM_TABLE_SIZE * SumProductRates(i) + table / 2) / table));
}

/** Keeps each rate of @p farm the editor set by hand at least 1, as every farm's (I5), and sizes the farm by them. */
void SetFarmRatesByHand(Industry *farm)
{
	for (Industry::ProducedCargo &p : farm->Produced()) {
		if (IsValidCargoType(p.cargo)) p.rate = std::max<uint8_t>(p.rate, 1);
	}
	farm->farm_size = FarmSizeFromRates(farm);
}

/** Twice a tile coordinate's offset from the middle of @p site along x and y, so a site of even width has a whole middle. */
static std::pair<int, int> DoubledOffset(const TileArea &site, TileIndex tile)
{
	const int dx = 2 * static_cast<int>(TileX(tile)) - (2 * static_cast<int>(TileX(site.tile)) + site.w - 1);
	const int dy = 2 * static_cast<int>(TileY(tile)) - (2 * static_cast<int>(TileY(site.tile)) + site.h - 1);
	return {dx, dy};
}

DiagDirection FarmFaceToward(const TileArea &site, TileIndex target)
{
	const auto [dx, dy] = DoubledOffset(site, target);
	if (std::abs(dx) >= std::abs(dy)) return dx < 0 ? DiagDirection::NE : DiagDirection::SW;
	return dy < 0 ? DiagDirection::NW : DiagDirection::SE;
}

/** The faces of @p site in the order founding tries them: toward @p target, its two sides with the nearer first, then the back. */
static std::array<DiagDirection, 4> FaceOrder(const TileArea &site, TileIndex target)
{
	const DiagDirection first = FarmFaceToward(site, target);
	const auto [dx, dy] = DoubledOffset(site, target);
	const bool along_x = DiagDirToAxis(first) == Axis::X;
	const DiagDirection side = along_x ? (dy < 0 ? DiagDirection::NW : DiagDirection::SE) : (dx < 0 ? DiagDirection::NE : DiagDirection::SW);
	return {first, side, ReverseDiagDir(side), ReverseDiagDir(first)};
}

/** The lane in front of a farm on @p site facing @p front, as wide as its ring and #FARM_LANE_LENGTH long, or nullopt where it would run off the map. */
static std::optional<TileArea> FarmLane(const TileArea &site, DiagDirection front)
{
	const int ring_x0 = static_cast<int>(TileX(site.tile)) - 1;
	const int ring_y0 = static_cast<int>(TileY(site.tile)) - 1;
	const int ring_x1 = static_cast<int>(TileX(site.tile)) + site.w;
	const int ring_y1 = static_cast<int>(TileY(site.tile)) + site.h;
	int x0 = ring_x0;
	int y0 = ring_y0;
	int x1 = ring_x1;
	int y1 = ring_y1;
	switch (front) {
		case DiagDirection::NE: x0 = ring_x0 - FARM_LANE_LENGTH; x1 = ring_x0 - 1; break;
		case DiagDirection::SW: x0 = ring_x1 + 1; x1 = ring_x1 + FARM_LANE_LENGTH; break;
		case DiagDirection::NW: y0 = ring_y0 - FARM_LANE_LENGTH; y1 = ring_y0 - 1; break;
		case DiagDirection::SE: y0 = ring_y1 + 1; y1 = ring_y1 + FARM_LANE_LENGTH; break;
		default: NOT_REACHED();
	}
	if (x0 < 1 || y0 < 1 || x1 >= static_cast<int>(Map::MaxX()) || y1 >= static_cast<int>(Map::MaxY())) return std::nullopt;
	return TileArea(TileXY(x0, y0), x1 - x0 + 1, y1 - y0 + 1);
}

namespace {

/** A farm's buildings and the areas round them its fields keep to, for a standing farm or a site being founded. */
struct FarmSite {
	IndustryID farm = IndustryID::Invalid(); ///< The farm, or invalid for a site being founded.
	TileArea site{};                         ///< The area of its buildings.
	TileArea ring_area{};                    ///< The site grown by one, holding the ring.
	TileArea box{};                          ///< The site grown by #FARM_REACH, which its fields keep to.
	std::vector<TileIndex> own{};            ///< Its building tiles, sorted.
	DiagDirection front = DiagDirection::NE; ///< The face kept open toward its town.

	bool IsOwn(TileIndex tile) const
	{
		return std::ranges::binary_search(this->own, tile);
	}

	/** Whether @p tile lies in the free ring round the buildings: beside one, corners included, and no building itself. */
	bool InRing(TileIndex tile) const
	{
		if (!this->ring_area.Contains(tile) || this->IsOwn(tile)) return false;
		return std::ranges::any_of(AROUND, [&](TileIndexDiffC offset) {
			const TileIndex near = AddTileIndexDiffCWrap(tile, offset);
			return near != INVALID_TILE && this->IsOwn(near);
		});
	}

	/** Whether @p tile lies behind the front, so level with the ring's front row or farther back. */
	bool Behind(TileIndex tile) const
	{
		const uint x = TileX(tile);
		const uint y = TileY(tile);
		switch (this->front) {
			case DiagDirection::NE: return x >= TileX(this->ring_area.tile);
			case DiagDirection::SW: return x < TileX(this->ring_area.tile) + this->ring_area.w;
			case DiagDirection::NW: return y >= TileY(this->ring_area.tile);
			case DiagDirection::SE: return y < TileY(this->ring_area.tile) + this->ring_area.h;
			default: NOT_REACHED();
		}
	}

	/** Twice the squared distance of @p tile from the middle of the buildings, so planting fills in from the farmstead out. */
	int Distance(TileIndex tile) const
	{
		const auto [dx, dy] = DoubledOffset(this->site, tile);
		return dx * dx + dy * dy;
	}
};

FarmSite MakeSite(IndustryID farm, TileArea site, std::vector<TileIndex> own, DiagDirection front)
{
	std::ranges::sort(own);
	TileArea ring_area = site;
	ring_area.Expand(1);
	TileArea box = site;
	box.Expand(FARM_REACH);
	return FarmSite{farm, site, ring_area, box, std::move(own), front};
}

FarmSite SiteOfFarm(const Industry *i)
{
	std::vector<TileIndex> own;
	for (const TileIndex tile : i->location) {
		if (i->TileBelongsToIndustry(tile)) own.push_back(tile);
	}
	return MakeSite(i->index, i->location, std::move(own), i->farm_front);
}

FarmSite SiteOfLayout(TileIndex tile, const IndustryTileLayout &layout)
{
	TileArea site;
	std::vector<TileIndex> own;
	for (const IndustryTileLayoutTile &part : layout) {
		if (part.gfx == GFX_WATERTILE_SPECIALCHECK) continue;
		const TileIndex cur = tile + ToTileIndexDiff(part.ti);
		site.Add(cur);
		own.push_back(cur);
	}
	return MakeSite(IndustryID::Invalid(), site, std::move(own), DiagDirection::NE);
}

/** The lanes of every farm but @p farm that cross @p near. */
std::vector<TileArea> OtherFarmLanes(IndustryID farm, const TileArea &near)
{
	std::vector<TileArea> lanes;
	for (const Industry *other : Industry::Iterate()) {
		if (other->index == farm || !IsFieldFarm(other)) continue;
		const std::optional<TileArea> lane = FarmLane(other->location, other->farm_front);
		if (lane.has_value() && lane->Intersects(near)) lanes.push_back(*lane);
	}
	return lanes;
}

/** Stock's test for land a field can take: no snow, desert, shore or bridge, rough land and trees allowed. */
bool IsOpenForField(TileIndex tile)
{
	if (IsBridgeAbove(tile)) return false;
	if (_settings_game.game_creation.landscape == LandscapeType::Arctic && GetTileZ(tile) + 2 >= GetSnowLine()) return false;
	switch (GetTileType(tile)) {
		case TileType::Clear: return !IsSnowTile(tile) && GetClearGround(tile) != ClearGround::Desert;
		case TileType::Trees: return GetTreeGround(tile) != TreeGround::Shore;
		default: return false;
	}
}

/**
 * A wall of the ways-in floods: a living field, water, an industry but a store or the void. An orphan field fades to grass within days and a shore is land a
 * road can take, whose tile type changes as trees grow and die on it, so neither is a wall.
 */
bool IsWaysInWall(TileIndex tile)
{
	if (IsTileType(tile, TileType::Water)) return !IsCoast(tile);
	if (IsTileType(tile, TileType::Industry)) return !IsPeepStoreType(Industry::GetByTile(tile)->type);
	return IsLivingField(tile) || IsTileType(tile, TileType::Void);
}

/** Area-local walk over the box grown by one, which the ways-in floods and the planting grids share. */
struct AreaGrid {
	TileArea area{};

	explicit AreaGrid(const TileArea &box) : area(box)
	{
		this->area.Expand(1);
	}

	size_t Size() const { return static_cast<size_t>(this->area.w) * this->area.h; }

	size_t Index(TileIndex tile) const
	{
		return (TileX(tile) - TileX(this->area.tile)) + static_cast<size_t>(TileY(tile) - TileY(this->area.tile)) * this->area.w;
	}

	bool OnEdge(size_t index) const
	{
		const size_t x = index % this->area.w;
		const size_t y = index / this->area.w;
		return x == 0 || y == 0 || x + 1 == this->area.w || y + 1 == this->area.h;
	}

	TileIndex TileAt(size_t index) const
	{
		return TileXY(TileX(this->area.tile) + index % this->area.w, TileY(this->area.tile) + index / this->area.w);
	}

	/** Calls @p fn with the index of each side neighbour of @p index inside the area. */
	template <typename Fn>
	void ForSides(size_t index, Fn fn) const
	{
		const size_t x = index % this->area.w;
		const size_t y = index / this->area.w;
		if (x > 0) fn(index - 1);
		if (x + 1 < this->area.w) fn(index + 1);
		if (y > 0) fn(index - this->area.w);
		if (y + 1 < this->area.h) fn(index + this->area.w);
	}
};

/** One farm's view of the land round it for one pass: which of its fields its block holds and which tiles it may plant. */
class FarmLand {
public:
	explicit FarmLand(FarmSite site) : site(std::move(site)), grid(this->site.box), lanes(OtherFarmLanes(this->site.farm, this->site.box)) {}

	const FarmSite &Site() const { return this->site; }
	const AreaGrid &Grid() const { return this->grid; }

	bool InOtherLane(TileIndex tile) const
	{
		return std::ranges::any_of(this->lanes, [&](const TileArea &lane) { return lane.Contains(tile); });
	}

	/** Whether a living field of another farm lies beside @p tile, corners included. */
	bool NearOtherField(TileIndex tile) const
	{
		return std::ranges::any_of(AROUND, [&](TileIndexDiffC offset) {
			const TileIndex near = AddTileIndexDiffCWrap(tile, offset);
			if (near == INVALID_TILE) return false;
			const Industry *farm = GetLivingFarm(near);
			return farm != nullptr && farm->index != this->site.farm;
		});
	}

	/** Whether the farm may plant @p tile, ways in aside. */
	bool Plantable(TileIndex tile) const
	{
		if (!this->site.box.Contains(tile) || !this->site.Behind(tile) || this->site.IsOwn(tile) || this->site.InRing(tile)) return false;
		if (!IsOpenForField(tile)) return false;
		if (InIndustryRing(tile) || InStationRing(tile) || TakesRoadCast(tile)) return false;
		return !this->InOtherLane(tile) && !this->NearOtherField(tile);
	}

	/** Whether @p tile is a field of this farm where a field of it may stand, so its block can hold it (I2 and I4). */
	bool InBlockDomain(TileIndex tile) const
	{
		if (!IsTileType(tile, TileType::Fields) || GetIndustryIndexOfField(tile) != this->site.farm) return false;
		if (!this->site.box.Contains(tile) || !this->site.Behind(tile) || IsBridgeAbove(tile)) return false;
		return !InIndustryRing(tile) && !this->InOtherLane(tile) && !this->NearOtherField(tile);
	}

	/** The block over the grid: this farm's fields a side-by-side flood reaches from its ring, without @p without. */
	std::vector<bool> Block(std::span<const TileIndex> without = {}) const
	{
		std::vector<bool> block(this->grid.Size(), false);
		std::vector<TileIndex> stack;
		const auto reach = [&](TileIndex tile) {
			if (tile == INVALID_TILE || !this->site.box.Contains(tile) || std::ranges::find(without, tile) != without.end()) return;
			const size_t index = this->grid.Index(tile);
			if (block[index] || !this->InBlockDomain(tile)) return;
			block[index] = true;
			stack.push_back(tile);
		};
		for (const TileIndex tile : this->site.ring_area) {
			if (!this->site.InRing(tile)) continue;
			for (const TileIndexDiffC offset : SIDES) reach(AddTileIndexDiffCWrap(tile, offset));
		}
		while (!stack.empty()) {
			const TileIndex tile = stack.back();
			stack.pop_back();
			for (const TileIndexDiffC offset : SIDES) reach(AddTileIndexDiffCWrap(tile, offset));
		}
		return block;
	}

	/** This farm's fields in its box that @p block does not hold. */
	std::vector<TileIndex> FieldsOutside(const std::vector<bool> &block) const
	{
		std::vector<TileIndex> outside;
		for (const TileIndex tile : this->site.box) {
			if (IsTileType(tile, TileType::Fields) && GetIndustryIndexOfField(tile) == this->site.farm && !block[this->grid.Index(tile)]) outside.push_back(tile);
		}
		return outside;
	}

	/**
	 * The rim test: whether taking @p tile could cut fields off. This farm's fields and its ring tiles round the tile, corners included, form runs
	 * round it. Only when more than one run touches a side can a field lose its way to the ring through this tile.
	 */
	bool MayCut(TileIndex tile) const
	{
		std::array<bool, 8> set{};
		for (size_t k = 0; k < AROUND.size(); k++) {
			const TileIndex near = AddTileIndexDiffCWrap(tile, AROUND[k]);
			set[k] = near != INVALID_TILE && (this->InBlockDomain(near) || this->site.InRing(near));
		}
		const auto gap = std::ranges::find(set, false);
		if (gap == set.end()) return false;
		const size_t start = gap - set.begin();
		uint runs = 0;
		bool in_run = false;
		bool touches_side = false;
		for (size_t step = 1; step <= set.size(); step++) {
			const size_t k = (start + step) % set.size();
			if (set[k]) {
				if (!in_run) touches_side = false;
				in_run = true;
				if (k % 2 == 1) touches_side = true;
				continue;
			}
			if (in_run && touches_side) runs++;
			in_run = false;
		}
		return runs > 1;
	}

	/** @p tile, a field of this farm, and every field of its block that taking it cuts off from the ring. */
	std::vector<TileIndex> LostWith(std::span<const TileIndex> tiles) const
	{
		std::vector<TileIndex> lost(tiles.begin(), tiles.end());
		if (tiles.size() == 1 && (!this->InBlockDomain(tiles[0]) || !this->MayCut(tiles[0]))) return lost;
		const std::vector<bool> before = this->Block();
		const std::vector<bool> after = this->Block(tiles);
		for (const TileIndex field : this->site.box) {
			const size_t index = this->grid.Index(field);
			if (before[index] && !after[index] && std::ranges::find(tiles, field) == tiles.end()) lost.push_back(field);
		}
		return lost;
	}

	std::vector<TileIndex> LostWith(TileIndex tile) const
	{
		const TileIndex alone[] = {tile};
		return this->LostWith(alone);
	}

	/** Whether @p tile, a field of this farm, may go alone. It must cut no field off and have open land beside it, so its grass keeps a way out (Ways in). */
	bool MayLetGo(TileIndex tile) const
	{
		const bool rim = std::ranges::any_of(SIDES, [&](const TileIndexDiffC offset) {
			const TileIndex near = AddTileIndexDiffCWrap(tile, offset);
			return near != INVALID_TILE && !IsWaysInWall(near);
		});
		return rim && this->LostWith(tile).size() == 1;
	}

	/**
	 * Lets fields of @p block go, the farthest from the farmstead first, until @p excess have gone or none may go. A field that goes opens land
	 * beside the fields round it, so passes repeat while one frees a field.
	 */
	void LetGo(Industry *farm, const std::vector<bool> &block, uint excess) const
	{
		std::vector<TileIndex> fields;
		for (size_t index = 0; index < block.size(); index++) {
			if (block[index]) fields.push_back(this->grid.TileAt(index));
		}
		std::ranges::sort(fields, [&](TileIndex a, TileIndex b) {
			const int da = this->site.Distance(a);
			const int db = this->site.Distance(b);
			return da != db ? da > db : a > b;
		});
		bool freed = true;
		while (excess > 0 && freed) {
			freed = false;
			for (TileIndex &tile : fields) {
				if (excess == 0) return;
				if (tile == INVALID_TILE || !this->MayLetGo(tile)) continue;
				const TileIndex alone[] = {tile};
				LoseFarmFields(farm, alone, false);
				tile = INVALID_TILE;
				excess--;
				freed = true;
			}
		}
	}

	/** Whether some field of @p block may go (MayLetGo). */
	bool AnyMayLetGo(const std::vector<bool> &block) const
	{
		for (size_t index = 0; index < block.size(); index++) {
			if (block[index] && this->MayLetGo(this->grid.TileAt(index))) return true;
		}
		return false;
	}

	/** Counts open land joined to the ring, up to @p enough tiles. */
	uint RoomBehind(uint enough) const
	{
		std::vector<bool> seen(this->grid.Size(), false);
		std::vector<TileIndex> stack;
		uint room = 0;
		const auto reach = [&](TileIndex tile) {
			if (room >= enough || tile == INVALID_TILE || !this->grid.area.Contains(tile)) return;
			const size_t index = this->grid.Index(tile);
			if (seen[index]) return;
			seen[index] = true;
			if (!this->Plantable(tile)) return;
			room++;
			stack.push_back(tile);
		};
		for (const TileIndex tile : this->site.ring_area) {
			if (!this->site.InRing(tile)) continue;
			for (const TileIndexDiffC offset : SIDES) reach(AddTileIndexDiffCWrap(tile, offset));
		}
		while (!stack.empty() && room < enough) {
			const TileIndex tile = stack.back();
			stack.pop_back();
			for (const TileIndexDiffC offset : SIDES) reach(AddTileIndexDiffCWrap(tile, offset));
		}
		return room;
	}

private:
	FarmSite site;
	AreaGrid grid;
	std::vector<TileArea> lanes;
};

/**
 * Labels the open land of @p grid side by side, a wall at @p wall taking label 0. Every area at the grid's edge takes label 1, as the land past the
 * box joins them, and the others take labels from 2 up to @p labels.
 */
std::vector<uint16_t> LabelOpenLand(const AreaGrid &grid, const std::vector<bool> &wall, uint16_t &labels)
{
	std::vector<uint16_t> label(wall.size(), 0);
	std::vector<size_t> stack;
	const auto flood = [&](uint16_t value) {
		while (!stack.empty()) {
			const size_t index = stack.back();
			stack.pop_back();
			grid.ForSides(index, [&](size_t near) {
				if (wall[near] || label[near] != 0) return;
				label[near] = value;
				stack.push_back(near);
			});
		}
	};
	labels = 1;
	for (size_t index = 0; index < wall.size(); index++) {
		if (wall[index] || !grid.OnEdge(index)) continue;
		label[index] = 1;
		stack.push_back(index);
	}
	flood(1);
	for (size_t start = 0; start < wall.size(); start++) {
		if (wall[start] || label[start] != 0) continue;
		labels++;
		label[start] = labels;
		stack.push_back(start);
		flood(labels);
	}
	return label;
}

/** The walls of the ways-in floods over @p grid. */
std::vector<bool> WaysInWalls(const AreaGrid &grid)
{
	std::vector<bool> wall(grid.Size());
	for (size_t index = 0; index < grid.Size(); index++) wall[index] = IsWaysInWall(grid.TileAt(index));
	return wall;
}

/** The first tile, by index, that the walls added cut from the rest of its area of @p before, labelled over fewer walls, or none when they split no area. */
std::optional<size_t> FirstSplit(const std::vector<bool> &wall_after, const std::vector<uint16_t> &before, uint16_t count_before, const std::vector<uint16_t> &after)
{
	std::vector<uint16_t> image(count_before + 1, 0);
	for (size_t index = 0; index < wall_after.size(); index++) {
		if (wall_after[index]) continue;
		uint16_t &mapped = image[before[index]];
		if (mapped == 0) {
			mapped = after[index];
		} else if (mapped != after[index]) {
			return index;
		}
	}
	return std::nullopt;
}

/** Plants a farm's patches on open land joined to its block, never splitting an area of open land in two (Ways in). */
class FarmPlanter {
public:
	FarmPlanter(const FarmLand &land, std::vector<bool> block) : land(land), grid(land.Grid()), block(std::move(block))
	{
		const size_t size = this->grid.Size();
		this->wall = WaysInWalls(this->grid);
		this->ring.resize(size);
		this->plantable.resize(size);
		for (size_t index = 0; index < size; index++) {
			const TileIndex tile = this->grid.TileAt(index);
			this->ring[index] = land.Site().InRing(tile);
			this->plantable[index] = land.Plantable(tile);
		}
		this->labels = LabelOpenLand(this->grid, this->wall, this->label_count);
	}

	/** Plants patches until the farm holds @p size fields or no spot takes one, @p count being what it holds now. Returns the count after. */
	uint Plant(uint count, uint size)
	{
		while (count < size) {
			const uint planted = this->PlantOnePatch(size - count);
			if (planted == 0) break;
			count += planted;
		}
		return count;
	}

	/** Whether a field could still join the block somewhere: a spot that plants alone (I6). */
	bool HasRoom() const
	{
		std::vector<uint16_t> labels_after;
		uint16_t count_after = 0;
		return std::ranges::any_of(this->Frontier(), [&](size_t spot) {
			const size_t alone[] = {spot};
			return this->CannotSplit(spot) || this->KeepsAreasWhole(alone, labels_after, count_after);
		});
	}

private:
	const FarmLand &land;
	const AreaGrid &grid;
	std::vector<bool> block;
	std::vector<bool> wall;
	std::vector<bool> ring;
	std::vector<bool> plantable;
	std::vector<uint16_t> labels;
	uint16_t label_count = 0;

	/** Plantable tiles beside the block or the ring, the nearest the farmstead first. */
	std::vector<size_t> Frontier() const
	{
		std::vector<size_t> spots;
		for (size_t index = 0; index < this->grid.Size(); index++) {
			if (!this->plantable[index]) continue;
			bool joined = false;
			this->grid.ForSides(index, [&](size_t near) { joined |= this->block[near] || this->ring[near]; });
			if (joined) spots.push_back(index);
		}
		std::ranges::sort(spots, [&](size_t a, size_t b) {
			const int da = this->land.Site().Distance(this->grid.TileAt(a));
			const int db = this->land.Site().Distance(this->grid.TileAt(b));
			return da != db ? da < db : a < b;
		});
		return spots;
	}

	/** A patch at @p spot: a rectangle of 4 to 7 tiles each way running away from the farmstead, cut to its plantable tiles joined to the spot, at most @p cap. */
	std::vector<size_t> Patch(size_t spot, uint cap) const
	{
		const uint32_t r = Random();
		const int width = 4 + GB(r, 0, 2);
		const int height = 4 + GB(r, 8, 2);
		const TileIndex spot_tile = this->grid.TileAt(spot);
		const auto [dx, dy] = DoubledOffset(this->land.Site().site, spot_tile);
		const int x0 = static_cast<int>(spot % this->grid.area.w);
		const int y0 = static_cast<int>(spot / this->grid.area.w);
		const int x1 = x0 + (dx >= 0 ? width - 1 : 1 - width);
		const int y1 = y0 + (dy >= 0 ? height - 1 : 1 - height);
		const auto in_rect = [&](size_t index) {
			const int x = static_cast<int>(index % this->grid.area.w);
			const int y = static_cast<int>(index / this->grid.area.w);
			return x >= std::min(x0, x1) && x <= std::max(x0, x1) && y >= std::min(y0, y1) && y <= std::max(y0, y1);
		};
		std::vector<size_t> patch{spot};
		std::vector<bool> taken(this->grid.Size(), false);
		taken[spot] = true;
		for (size_t next = 0; next < patch.size() && patch.size() < cap; next++) {
			this->grid.ForSides(patch[next], [&](size_t near) {
				if (patch.size() >= cap || taken[near] || !this->plantable[near] || !in_rect(near)) return;
				taken[near] = true;
				patch.push_back(near);
			});
		}
		return patch;
	}

	/** Whether planting the open tile @p index alone surely splits nothing: its open neighbours form at most one run round it that touches a side. */
	bool CannotSplit(size_t index) const
	{
		if (this->grid.OnEdge(index)) return false;
		const size_t w = this->grid.area.w;
		const std::array<size_t, 8> around = {index - w - 1, index - w, index - w + 1, index + 1, index + w + 1, index + w, index + w - 1, index - 1};
		uint runs = 0;
		bool in_run = false;
		bool touches_side = false;
		const auto gap = std::ranges::find_if(around, [&](size_t near) { return this->wall[near]; });
		if (gap == around.end()) return true;
		const size_t start = gap - around.begin();
		for (size_t step = 1; step <= around.size(); step++) {
			const size_t k = (start + step) % around.size();
			if (!this->wall[around[k]]) {
				if (!in_run) touches_side = false;
				in_run = true;
				if (k % 2 == 1) touches_side = true;
				continue;
			}
			if (in_run && touches_side) runs++;
			in_run = false;
		}
		return runs <= 1;
	}

	/** Whether planting @p patch leaves every area of open land in one piece, the labels after in @p labels_after. */
	bool KeepsAreasWhole(std::span<const size_t> patch, std::vector<uint16_t> &labels_after, uint16_t &count_after) const
	{
		std::vector<bool> wall_after = this->wall;
		for (const size_t index : patch) wall_after[index] = true;
		labels_after = LabelOpenLand(this->grid, wall_after, count_after);
		return !FirstSplit(wall_after, this->labels, this->label_count, labels_after).has_value();
	}

	/** Plants the first patch a spot takes, or the spot alone, at most @p cap fields. Returns the fields planted. */
	uint PlantOnePatch(uint cap)
	{
		std::vector<uint16_t> labels_after;
		uint16_t count_after = 0;
		for (const size_t spot : this->Frontier()) {
			std::vector<size_t> patch = this->Patch(spot, cap);
			if (patch.size() > 1 && this->KeepsAreasWhole(patch, labels_after, count_after)) {
				this->Sow(patch);
				this->labels = std::move(labels_after);
				this->label_count = count_after;
				return static_cast<uint>(patch.size());
			}
			/* A tile that splits nothing leaves the labels of the open land round it right. */
			patch = {spot};
			if (this->CannotSplit(spot)) {
				this->Sow(patch);
				return 1;
			}
			if (!this->KeepsAreasWhole(patch, labels_after, count_after)) continue;
			this->Sow(patch);
			this->labels = std::move(labels_after);
			this->label_count = count_after;
			return 1;
		}
		return 0;
	}

	/** Makes @p patch fields of one crop with a hedge round it, as stock planting did. */
	void Sow(std::span<const size_t> patch)
	{
		const IndustryID farm = this->land.Site().farm;
		const uint32_t r = Random();
		const uint counter = GB(r, 5, 3);
		const uint crop = GB(r, 8, 8) * 9 >> 8;
		const LandscapeType landscape = _settings_game.game_creation.landscape;
		const uint8_t hedge = (landscape == LandscapeType::Arctic || landscape == LandscapeType::Tropic) ? 3 : PATCH_HEDGES[Random() & 0xF];

		std::vector<TileIndex> tiles;
		for (const size_t index : patch) {
			const TileIndex tile = this->grid.TileAt(index);
			MakeField(tile, crop, farm);
			SetFieldCounter(tile, counter);
			MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
			this->wall[index] = true;
			this->plantable[index] = false;
			this->block[index] = true;
			tiles.push_back(tile);
		}
		std::ranges::sort(tiles);
		for (const TileIndex tile : tiles) {
			for (const DiagDirection side : EnumRange(DiagDirection::End)) {
				const TileIndex near = tile + TileOffsByDiagDir(side);
				if (std::ranges::binary_search(tiles, near)) continue;
				if (IsTileType(near, TileType::Fields) && GetFence(near, ReverseDiagDir(side)) != 0) continue;
				SetFence(tile, side, (hedge == 1 && Chance16(1, 7)) ? 2 : hedge);
			}
		}
	}
};

/** The first tile the fields of @p farm cut off from the rest of its area of @p land's open land, or none (I8, FarmClosedLand). */
std::optional<TileIndex> ClosedLand(const FarmLand &land, IndustryID farm)
{
	const AreaGrid &grid = land.Grid();
	const std::vector<bool> wall_after = WaysInWalls(grid);
	std::vector<bool> wall_before = wall_after;
	for (size_t index = 0; index < grid.Size(); index++) {
		const TileIndex tile = grid.TileAt(index);
		if (IsTileType(tile, TileType::Fields) && GetIndustryIndexOfField(tile) == farm) wall_before[index] = false;
	}
	uint16_t count_before = 0;
	uint16_t count_after = 0;
	const std::vector<uint16_t> before = LabelOpenLand(grid, wall_before, count_before);
	const std::vector<uint16_t> after = LabelOpenLand(grid, wall_after, count_after);
	const std::optional<size_t> split = FirstSplit(wall_after, before, count_before, after);
	if (!split.has_value()) return std::nullopt;
	return grid.TileAt(*split);
}

/** The living fields among a works' tiles and their farm. Planting keeps two farms' fields apart, but an old save does not always. */
struct WorksFields {
	Industry *farm = nullptr;
	std::vector<TileIndex> taken;
	bool mixed = false;

	explicit WorksFields(std::span<const TileIndex> tiles)
	{
		for (const TileIndex tile : tiles) {
			Industry *owner = GetLivingFarm(tile);
			if (owner == nullptr) continue;
			this->mixed |= this->farm != nullptr && this->farm != owner;
			this->farm = owner;
			this->taken.push_back(tile);
		}
	}

	std::vector<TileIndex> Lost() const
	{
		return FarmLand(SiteOfFarm(this->farm)).LostWith(this->taken);
	}
};

std::vector<TileIndex> TilesOf(const TileArea &area)
{
	std::vector<TileIndex> tiles;
	for (const TileIndex tile : area) tiles.push_back(tile);
	return tiles;
}

} // namespace

/**
 * Whether a growing town can build on @p tile, a field of any kind, as works of that one tile (P4). A company asking, as when it founds a town,
 * gets its own answer, anyone else the town's, since the town's growth builds there later.
 */
bool TownMayTakeField(TileIndex tile)
{
	if (!IsTileType(tile, TileType::Fields)) return false;
	const Owner asker = Company::IsValidID(_current_company) ? _current_company : OWNER_TOWN;
	AutoRestoreBackup acting(_current_company, asker);
	return WorksMayTakeFields({&tile, 1}).Succeeded();
}

/** The least a loss leaves of the rate in slot @p slot of @p farm. A town's tiny farm keeps what it was founded with. */
static uint FarmRateFloor(const Industry *farm, size_t slot)
{
	return IsTownFarm(farm) ? IndustryFoundingRate(farm->type, 0, slot) : 1;
}

/** Multiplies every rate of @p i by @p after over @p before, rounding up or down at random in proportion so small changes add up, never under its floor. */
void ScaleIndustryRates(Industry *i, uint before, uint after)
{
	if (before == 0) return;
	for (size_t slot = 0; slot < i->Produced().size(); slot++) {
		Industry::ProducedCargo &p = i->Produced()[slot];
		if (!IsValidCargoType(p.cargo)) continue;
		const uint scaled = p.rate * after;
		uint rate = scaled / before;
		if (RandomRange(before) < scaled % before) rate++;
		p.rate = ClampTo<uint8_t>(std::max(rate, FarmRateFloor(i, slot)));
	}
	SetWindowDirty(WindowClass::IndustryView, i->index);
}

/** Whether whoever clears now takes a living field with every field it cuts off, unasked: the editor, a script or a flood. */
bool ClearForcesFields()
{
	return _game_mode == GameMode::Editor || _current_company == OWNER_DEITY || _current_company == OWNER_WATER;
}

/**
 * Whether works on @p tiles, such as a house, a footpath or a road row, can take the living fields among them, the one rule every works of several
 * tiles asks (DESIGN.md Farm fields). The editor or a script takes any, a company none, and a town only an unserved farm's fields whose loss cuts off
 * none outside the works, never a tiny farm's.
 */
CommandCost WorksMayTakeFields(std::span<const TileIndex> tiles)
{
	const WorksFields fields(tiles);
	if (fields.taken.empty()) return CommandCost();
	const CommandCost refused(STR_ERROR_FARM_FIELD_IN_THE_WAY);
	if (fields.mixed) return refused;
	if (ClearForcesFields()) return CommandCost();
	if (Company::IsValidID(_current_company) || FarmServed(fields.farm) || IsTownFarm(fields.farm)) return refused;
	return fields.Lost().size() > fields.taken.size() ? refused : CommandCost();
}

/** Whether a house can stand on @p area as far as its living fields go. */
CommandCost WorksMayTakeFields(const TileArea &area)
{
	return WorksMayTakeFields(TilesOf(area));
}

/** Takes the living fields on @p tiles, which #WorksMayTakeFields allowed, as one loss before the works lay their tiles one by one. */
void TakeWorksFields(std::span<const TileIndex> tiles)
{
	const WorksFields fields(tiles);
	if (fields.taken.empty()) return;
	assert(!fields.mixed);
	LoseFarmFields(fields.farm, fields.Lost(), true);
}

/** Takes the living fields on a house's @p area as one loss before it clears its tiles. */
void TakeWorksFields(const TileArea &area)
{
	TakeWorksFields(TilesOf(area));
}

/** The living field on @p tile and every field of its farm's block that taking it cuts off. */
std::vector<TileIndex> FarmFieldsLostWith(TileIndex tile)
{
	const Industry *farm = GetLivingFarm(tile);
	assert(farm != nullptr);
	return FarmLand(SiteOfFarm(farm)).LostWith(tile);
}

/**
 * Orphans @p lost, fields of @p farm, so they fade to grass. With @p scale its rates fall by the share lost and its size becomes what it keeps,
 * and a farm left with none closes, or keeps rate 1 and replants when it may not close.
 */
void LoseFarmFields(Industry *farm, std::span<const TileIndex> lost, bool scale)
{
	const uint before = scale ? CountFarmFields(farm) : 0;
	for (const TileIndex tile : lost) {
		assert(IsTileType(tile, TileType::Fields) && GetIndustryIndexOfField(tile) == farm->index);
		SetIndustryIndexOfField(tile, IndustryID::Invalid());
		MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
	}
	if (!scale) return;
	const uint after = before - std::min<uint>(before, static_cast<uint>(lost.size()));
	ScaleIndustryRates(farm, before, after);
	farm->farm_size = IsTownFarm(farm) ? FarmSizeFromRates(farm) : after;
	if (after > 0) return;
	/* A farm already closing announced it once. */
	if (farm->prod_level == PRODLEVEL_CLOSURE || CloseIndustryIfAllowed(farm, true)) return;
	farm->farm_size = FarmSizeFromRates(farm);
}

Money FarmDragLoss::Price() const
{
	return _price[Price::ClearIndustry] * static_cast<int64_t>(this->lost.size());
}

bool FarmDragLoss::Closes() const
{
	return this->lost.size() >= this->fields && IndustryMayClose(Industry::Get(this->farm));
}

/** The farm's output drop in percent, averaged over its rates as #ScaleIndustryRates rounds them. */
uint FarmDragLoss::OutputDropPercent() const
{
	const uint64_t before = this->fields;
	const uint64_t after = before - std::min<uint64_t>(before, this->lost.size());
	uint64_t rates_before = 0;
	uint64_t rates_after = 0;
	const Industry *i = Industry::Get(this->farm);
	for (size_t slot = 0; slot < i->Produced().size(); slot++) {
		const Industry::ProducedCargo &p = i->Produced()[slot];
		if (!IsValidCargoType(p.cargo)) continue;
		rates_before += p.rate * before;
		rates_after += std::max<uint64_t>(p.rate * after, before * FarmRateFloor(i, slot));
	}
	if (rates_before <= rates_after) return 0;
	return static_cast<uint>((100 * (rates_before - rates_after) + rates_before / 2) / rates_before);
}

/** The fields a company drag takes: each farm's loss, in the order the drag reaches them, and the sorted fields of the farms it closes first. */
struct FarmDrag {
	std::vector<FarmDragLoss> losses;
	std::vector<TileIndex> razed;
};

/** What the current company's drag of the bulldozer or Buy land from @p start_tile to @p tile takes from the farms under it. */
static FarmDrag FarmDragOf(TileIndex tile, TileIndex start_tile, bool diagonal)
{
	FarmDrag drag;
	if (!Company::IsValidID(_current_company) || ClearForcesFields()) return drag;
	std::vector<IndustryID> razed_farms;
	const auto has_loss = [&](IndustryID farm) { return std::ranges::find(drag.losses, farm, &FarmDragLoss::farm) != drag.losses.end(); };
	const auto razed = [&](IndustryID farm) { return std::ranges::find(razed_farms, farm) != razed_farms.end(); };
	for (OrthogonalOrDiagonalTileIterator iter(tile, start_tile, diagonal); *iter != INVALID_TILE; ++iter) {
		if (IsTileType(*iter, TileType::Industry)) {
			const Industry *building = Industry::GetByTile(*iter);
			if (!IsFieldFarm(building) || has_loss(building->index) || razed(building->index)) continue;
			/* Asked of the command, since only the magic bulldozer lets a company clear a farm, which closes it at once. */
			if (Command<Commands::LandscapeClear>::Do({}, *iter).Succeeded()) razed_farms.push_back(building->index);
			continue;
		}
		const Industry *farm = GetLivingFarm(*iter);
		if (farm == nullptr) continue;
		if (razed(farm->index)) {
			drag.razed.push_back(*iter);
			continue;
		}
		auto loss = std::ranges::find(drag.losses, farm->index, &FarmDragLoss::farm);
		if (loss == drag.losses.end()) loss = drag.losses.insert(drag.losses.end(), FarmDragLoss{farm->index});
		loss->lost.push_back(*iter);
	}
	for (FarmDragLoss &loss : drag.losses) {
		const Industry *farm = Industry::Get(loss.farm);
		loss.dragged = loss.lost.size();
		loss.fields = CountFarmFields(farm);
		loss.lost = FarmLand(SiteOfFarm(farm)).LostWith(loss.lost);
	}
	std::ranges::sort(drag.razed);
	return drag;
}

/** What each farm loses when the current company drags the bulldozer or Buy land from @p start_tile to @p tile, in the order the drag reaches them. */
std::vector<FarmDragLoss> FarmDragLosses(TileIndex tile, TileIndex start_tile, bool diagonal)
{
	return FarmDragOf(tile, start_tile, diagonal).losses;
}

static FarmDragTake *_farm_drag = nullptr;

/** Starts the take of a company drag from @p start_tile to @p tile, run with @p flags. */
FarmDragTake::FarmDragTake(TileIndex tile, TileIndex start_tile, bool diagonal, DoCommandFlags flags) :
		execute_run(flags.Test(DoCommandFlag::Execute)), outer(_farm_drag)
{
	FarmDrag drag = FarmDragOf(tile, start_tile, diagonal);
	this->losses = std::move(drag.losses);
	this->razed = std::move(drag.razed);
	this->paid.assign(this->losses.size(), false);
	_farm_drag = this;
}

FarmDragTake::~FarmDragTake()
{
	_farm_drag = this->outer;
}

/** Leaves each farm's loss out of the drag's tile prices, for an estimate that shows it on a line of its own. */
void FarmDragTake::PriceApart()
{
	this->paid.assign(this->paid.size(), true);
}

/** Clears @p tile when the drag counted it as a farm's field at its start, though an earlier clear of the drag may have cut it off since. Returns nullopt for any other tile. */
std::optional<CommandCost> FarmDragTake::Clear(TileIndex tile, DoCommandFlags flags)
{
	const bool execute = flags.Test(DoCommandFlag::Execute);
	if (std::ranges::binary_search(this->razed, tile)) {
		/* By the execute the farm has closed, so the field clears as one of no farm, the price a test gives it. */
		if (execute) return std::nullopt;
		return CommandCost(ExpensesType::Construction, _price[Price::ClearFields]);
	}
	for (size_t index = 0; index < this->losses.size(); index++) {
		const FarmDragLoss &loss = this->losses[index];
		if (std::ranges::find(loss.Dragged(), tile) == loss.Dragged().end()) continue;
		CommandCost cost(ExpensesType::Construction);
		if (!this->paid[index]) {
			cost.AddCost(loss.Price());
			/* In a drag that executes, each tile's test before its clear only prices the loss. */
			if (execute || !this->execute_run) this->paid[index] = true;
			if (execute) LoseFarmFields(Industry::Get(loss.farm), loss.lost, true);
		}
		if (execute) DoClearSquare(tile);
		return cost;
	}
	return std::nullopt;
}

/** Clears @p tile as the company drag that runs takes its fields, or tells no drag holds it. */
std::optional<CommandCost> ClearDragField(TileIndex tile, DoCommandFlags flags)
{
	if (_farm_drag == nullptr) return std::nullopt;
	return _farm_drag->Clear(tile, flags);
}

/** Open land a farm of @p type needs behind its front to be founded on @p site: the fields it starts with. */
uint FarmRoomNeeded(IndustryType type, size_t site)
{
	return IsSizedIndustryType(type) ? FARM_TABLE_SIZE * IndustryFoundingShare(type, site) / INDUSTRY_SHARE_ONE : FARM_MIN_ROOM;
}

/** The face a farm founded on @p layout at @p tile keeps open: the first toward @p toward whose lane holds no living field and that has @p room tiles for its fields behind it. */
std::optional<DiagDirection> PickFarmFront(TileIndex tile, const IndustryTileLayout &layout, TileIndex toward, uint room)
{
	FarmSite site = SiteOfLayout(tile, layout);
	for (const DiagDirection face : FaceOrder(site.site, toward)) {
		const std::optional<TileArea> lane = FarmLane(site.site, face);
		if (!lane.has_value()) continue;
		bool lane_open = true;
		for (const TileIndex lane_tile : *lane) {
			if (IsLivingField(lane_tile)) {
				lane_open = false;
				break;
			}
		}
		if (!lane_open) continue;
		site.front = face;
		if (FarmLand(site).RoomBehind(room) >= room) return face;
	}
	return std::nullopt;
}

/** Plants a new farm's fields as one block, up to the size its rates give, and scales its rates down when fewer fit. */
void PlantNewFarm(Industry *i)
{
	i->farm_size = FarmSizeFromRates(i);
	const FarmLand land(SiteOfFarm(i));
	FarmPlanter planter(land, land.Block());
	const uint count = planter.Plant(0, i->farm_size);
	if (count >= i->farm_size) return;
	ScaleIndustryRates(i, i->farm_size, count);
	/* A site whose room the ways-in test closed plants none, and replants from rate 1 as a farm that lost its last field. */
	i->farm_size = count > 0 && !IsTownFarm(i) ? count : FarmSizeFromRates(i);
}

/** A farm's monthly try: lose fields its block lost, then plant up to its size or let rim fields go down to it. */
void FarmMonthlyTry(Industry *i)
{
	if (!IsFieldFarm(i) || i->prod_level == PRODLEVEL_CLOSURE) return;
	const FarmLand land(SiteOfFarm(i));
	std::vector<bool> block = land.Block();
	const std::vector<TileIndex> outside = land.FieldsOutside(block);
	if (!outside.empty()) {
		LoseFarmFields(i, outside, true);
		if (i->prod_level == PRODLEVEL_CLOSURE) return;
	}
	const uint count = static_cast<uint>(std::ranges::count(block, true));
	if (count < i->farm_size) {
		FarmPlanter planter(land, std::move(block));
		planter.Plant(count, i->farm_size);
	} else if (count > i->farm_size) {
		land.LetGo(i, block, count - i->farm_size);
	}
}

/** Whether a farm holds fewer fields than its size, which after its monthly try means it found no room, so its output may not grow (P6). */
bool FarmShortOfLand(const Industry *i)
{
	return IsFieldFarm(i) && i->prod_level != PRODLEVEL_CLOSURE && CountFarmFields(i) < i->farm_size;
}

/** Whether a field could still join the farm's block somewhere. */
bool FarmHasRoom(const Industry *i)
{
	const FarmLand land(SiteOfFarm(i));
	return FarmPlanter(land, land.Block()).HasRoom();
}

/** Whether a field of the farm's block may go alone, cutting nothing off and closing no grass in, as letting go needs. */
bool FarmMayLetGo(const Industry *i)
{
	const FarmLand land(SiteOfFarm(i));
	return land.AnyMayLetGo(land.Block());
}

/** Scales a field farm's size with its rates after a production change, from @p rates_before summed. */
void FollowFarmSize(Industry *i, uint rates_before)
{
	if (!IsFieldFarm(i) || i->prod_level == PRODLEVEL_CLOSURE || rates_before == 0) return;
	const uint rates_after = SumProductRates(i);
	if (rates_after == rates_before) return;
	i->farm_size = ClampTo<uint16_t>(std::max<uint>(1, (i->farm_size * rates_after + rates_before / 2) / rates_before));
}

/**
 * I8, the planter's own rule over a farm's whole block. Its fields must split no area of the open land the other walls leave.
 * @return The first tile its fields cut off from the rest of its area, or none.
 */
std::optional<TileIndex> FarmClosedLand(const Industry *i)
{
	return ClosedLand(FarmLand(SiteOfFarm(i)), i->index);
}

/** Every break of the field invariants I1 to I5, I7 and I8 on the map, one line each (farm_check). I6 holds only right after a try, so farm_cases checks it. */
std::vector<std::string> FarmCheckProblems()
{
	std::vector<std::string> problems;
	struct FarmView {
		FarmLand land;
		std::vector<bool> block;
	};
	std::map<IndustryID, FarmView> views;
	for (const Industry *i : Industry::Iterate()) {
		if (!IsFieldFarm(i)) continue;
		FarmLand land(SiteOfFarm(i));
		std::vector<bool> block = land.Block();
		if (i->prod_level != PRODLEVEL_CLOSURE) {
			for (const Industry::ProducedCargo &p : i->Produced()) {
				if (IsValidCargoType(p.cargo) && p.rate < 1) problems.push_back(fmt::format("I5 farm {} has a rate of 0", i->index.base()));
			}
		}

		const std::optional<TileIndex> closed = ClosedLand(land, i->index);
		if (closed.has_value()) problems.push_back(fmt::format("I8 farm {} splits off {},{}", i->index.base(), TileX(*closed), TileY(*closed)));
		views.emplace(i->index, FarmView{std::move(land), std::move(block)});
	}

	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (!IsTileType(tile, TileType::Fields)) continue;
		const IndustryID id = GetIndustryIndexOfField(tile);
		if (id == IndustryID::Invalid()) continue;
		const uint x = TileX(tile);
		const uint y = TileY(tile);
		const auto view = views.find(id);
		if (view == views.end()) {
			problems.push_back(fmt::format("I7 field {},{} of industry {} that is gone or plants none", x, y, id.base()));
			continue;
		}
		const FarmLand &land = view->second.land;
		if (IsBridgeAbove(tile)) problems.push_back(fmt::format("I2 field {},{} of farm {} under a bridge", x, y, id.base()));
		if (land.NearOtherField(tile)) problems.push_back(fmt::format("I3 field {},{} of farm {} touches another farm's", x, y, id.base()));
		if (!land.Site().box.Contains(tile)) {
			problems.push_back(fmt::format("I4 field {},{} of farm {} outside its box", x, y, id.base()));
			continue;
		}
		if (!land.Site().Behind(tile)) problems.push_back(fmt::format("I4 field {},{} of farm {} in front of its front", x, y, id.base()));
		if (InIndustryRing(tile)) problems.push_back(fmt::format("I4 field {},{} of farm {} in an industry ring", x, y, id.base()));
		if (land.InOtherLane(tile)) problems.push_back(fmt::format("I4 field {},{} of farm {} in another farm's lane", x, y, id.base()));
		if (!view->second.block[land.Grid().Index(tile)]) problems.push_back(fmt::format("I1 field {},{} of farm {} outside its block", x, y, id.base()));
	}
	return problems;
}

FarmBoxLand::FarmBoxLand(const TileArea &box) : box(box)
{
	const AreaGrid grid(box);
	this->labels = LabelOpenLand(grid, WaysInWalls(grid), this->count);
}

/** Whether the walls the map holds now split no area of open land this snapshot saw, so planting closed nothing in (Ways in). */
bool FarmBoxLand::StaysWhole() const
{
	const AreaGrid grid(this->box);
	const std::vector<bool> wall = WaysInWalls(grid);
	uint16_t count_now = 0;
	const std::vector<uint16_t> now = LabelOpenLand(grid, wall, count_now);
	return !FirstSplit(wall, this->labels, this->count, now).has_value();
}
