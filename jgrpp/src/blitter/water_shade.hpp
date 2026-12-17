/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file water_shade.hpp The per pixel depth shading of water the 32bpp blitters share (docs/water-depth-code.md Look). */

#ifndef BLITTER_WATER_SHADE_HPP
#define BLITTER_WATER_SHADE_HPP

#include "base.hpp"

/** The animated water colours the shading lights. Other pixels of a shore sprite stay as drawn. */
static constexpr uint WATER_SHADE_FIRST_INDEX = 245;
static constexpr uint WATER_SHADE_INDEX_COUNT = 10;

inline bool IsShadedWaterIndex(uint index)
{
	return index - WATER_SHADE_FIRST_INDEX < WATER_SHADE_INDEX_COUNT;
}

/** Whether @p shade lights a pixel whose palette index is @p index. */
inline bool IsShadedPixel(const WaterShadeParams *shade, uint index)
{
	return shade != nullptr && (shade->all_pixels || IsShadedWaterIndex(index));
}

/** The shading brightness at the pixel @p column right and @p row down of the first drawn pixel, from the corners' depths read bilinearly. */
inline uint WaterShadeAt(const WaterShadeParams &shade, int column, int row)
{
	if (shade.uniform != 0) return shade.uniform;
	const uint u = static_cast<uint>(Clamp(shade.u + column * shade.u_dx + row * shade.u_dy, 0, 4096)) >> 2;
	const uint v = static_cast<uint>(Clamp(shade.v + column * shade.v_dx + row * shade.v_dy, 0, 4096)) >> 2;
	const uint north_west = shade.depth[0] * (1024 - u) + shade.depth[3] * u;
	const uint east_south = shade.depth[1] * (1024 - u) + shade.depth[2] * u;
	/* Decimetres times 2^20, so 18 bits down gives quarter decimetres. */
	return shade.brightness[(north_west * (1024 - v) + east_south * v) >> 18];
}

/** A pixel's own brightness lit by the shading, 128 being neutral for both. */
inline uint ShadeBrightness(uint brightness, uint shade)
{
	return std::min<uint>((brightness * shade) >> 7, 255);
}

#endif /* BLITTER_WATER_SHADE_HPP */
