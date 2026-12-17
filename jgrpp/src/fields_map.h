/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file fields_map.h Map accessors for farm field tiles (DESIGN.md Farm fields). */

#ifndef FIELDS_MAP_H
#define FIELDS_MAP_H

#include "tile_map.h"
#include "industry_type.h"

/* A field keeps the bits it had as clear ground, so a save without peeps converts by its tile type alone. */

/**
 * Get the crop stage of a field, which picks its sprite.
 * @param t the field tile
 * @return the stage, 0 to 8
 */
inline uint GetFieldType(TileIndex t)
{
	dbg_assert_tile(IsTileType(t, TileType::Fields), t);
	return GB(_m[t].m3, 0, 4);
}

/**
 * Set the crop stage of a field.
 * @param t the field tile
 * @param f the stage, 0 to 8
 */
inline void SetFieldType(TileIndex t, uint f)
{
	dbg_assert_tile(IsTileType(t, TileType::Fields), t);
	SB(_m[t].m3, 0, 4, f);
}

/**
 * Get the farm that planted a field.
 * @param t the field tile
 * @return the farm, or IndustryID::Invalid() once it closed
 */
inline IndustryID GetIndustryIndexOfField(TileIndex t)
{
	dbg_assert_tile(IsTileType(t, TileType::Fields), t);
	return (IndustryID)_m[t].m2;
}

/**
 * Set the farm that planted a field.
 * @param t the field tile
 * @param i the farm, or IndustryID::Invalid()
 */
inline void SetIndustryIndexOfField(TileIndex t, IndustryID i)
{
	dbg_assert_tile(IsTileType(t, TileType::Fields), t);
	_m[t].m2 = i.base();
}

/**
 * Get the hedge on a side of a field.
 * @param t the field tile
 * @param side the side
 * @return 0 if there is no hedge, otherwise its look
 */
inline uint GetFence(TileIndex t, DiagDirection side)
{
	dbg_assert_tile(IsTileType(t, TileType::Fields), t);
	switch (side) {
		default: NOT_REACHED();
		case DiagDirection::SE: return GB(_m[t].m4, 2, 3);
		case DiagDirection::SW: return GB(_m[t].m4, 5, 3);
		case DiagDirection::NE: return GB(_m[t].m3, 5, 3);
		case DiagDirection::NW: return GB(_me[t].m6, 2, 3);
	}
}

/**
 * Set the hedge on a side of a field.
 * @param t the field tile
 * @param side the side
 * @param h 0 for no hedge, otherwise its look
 */
inline void SetFence(TileIndex t, DiagDirection side, uint h)
{
	dbg_assert_tile(IsTileType(t, TileType::Fields), t);
	switch (side) {
		default: NOT_REACHED();
		case DiagDirection::SE: SB(_m[t].m4, 2, 3, h); break;
		case DiagDirection::SW: SB(_m[t].m4, 5, 3, h); break;
		case DiagDirection::NE: SB(_m[t].m3, 5, 3, h); break;
		case DiagDirection::NW: SB(_me[t].m6, 2, 3, h); break;
	}
}

/**
 * Get the tile loop count toward a field's next crop stage.
 * @param t the field tile
 * @return the count, 0 to 7
 */
inline uint GetFieldCounter(TileIndex t)
{
	dbg_assert_tile(IsTileType(t, TileType::Fields), t);
	return GB(_m[t].m5, 5, 3);
}

/**
 * Set the tile loop count toward a field's next crop stage.
 * @param t the field tile
 * @param c the count, 0 to 7
 */
inline void SetFieldCounter(TileIndex t, uint c)
{
	dbg_assert_tile(IsTileType(t, TileType::Fields), t);
	SB(_m[t].m5, 5, 3, c);
}

/**
 * Make a farm field with no hedges.
 * @param t the tile, with no bridge above
 * @param field_type the crop stage
 * @param industry the farm that plants it
 */
inline void MakeField(TileIndex t, uint field_type, IndustryID industry)
{
	SetTileType(t, TileType::Fields);
	_m[t].m1 = 0;
	SetTileOwner(t, OWNER_NONE);
	_m[t].m2 = industry.base();
	_m[t].m3 = field_type;
	_m[t].m4 = 0;
	_m[t].m5 = 0;
	_me[t].m6 = 0;
	_me[t].m7 = 0;
	_me[t].m8 = 0;
}

#endif /* FIELDS_MAP_H */
