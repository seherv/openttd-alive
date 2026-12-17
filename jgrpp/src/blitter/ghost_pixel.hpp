/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ghost_pixel.hpp The pixel rule of ghost trains, vehicles under the ground drawn faint over what covers them (DESIGN.md Seeing the trains). */

#ifndef BLITTER_GHOST_PIXEL_HPP
#define BLITTER_GHOST_PIXEL_HPP

#include "../gfx_type.h"
#include "../night_grade.h"

/**
 * One ghost pixel: the vehicle's own colour, lifted so its dark detail stays visible, laid faint over the drawn scene.
 * @param c the vehicle's colour at this pixel, company colours applied
 * @param b the scene's colour under it
 * @param alpha the sprite's own alpha at this pixel
 * @param grade the night grade the scene was drawn under, or nullptr by day
 * @param rule whose ghost this is, which sets the lift and the weight
 * @return the colour to write
 */
inline Colour GhostPixel(Colour c, Colour b, uint alpha, const NightGrade *grade, GhostRule rule)
{
	if (rule != GhostRule::Sunk) {
		/* Planned ground gets no grade here, since the frame's night grade darkens it with the rest. A planned building is drawn after that. */
		if (grade != nullptr) c = NightGradeColour(c, *grade);
		const int weight = (rule == GhostRule::Planned ? 154 : 84) * alpha / 255;
		return Colour(b.r + ((c.r - b.r) * weight >> 8), b.g + ((c.g - b.g) * weight >> 8), b.b + ((c.b - b.b) * weight >> 8));
	}
	if (grade != nullptr) {
		/* Graded half way, so a ghost sits in the night yet stays brighter than the dark houses over it. */
		const Colour graded = NightGradeColour(c, *grade);
		c = Colour((c.r + graded.r) / 2, (c.g + graded.g) / 2, (c.b + graded.b) / 2);
	}
	const uint r = c.r + ((255 - c.r) >> 2);
	const uint g = c.g + ((255 - c.g) >> 2);
	const uint bl = c.b + ((255 - c.b) >> 2);
	const uint weight = 150 * alpha / 255;
	return Colour(b.r + (((int)r - b.r) * (int)weight >> 8), b.g + (((int)g - b.g) * (int)weight >> 8), b.b + (((int)bl - b.b) * (int)weight >> 8));
}

#endif /* BLITTER_GHOST_PIXEL_HPP */
