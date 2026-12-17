/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/gpl-2.0>.
 */

/** @file night_grade.h The night grade over the map viewports, set by the peep clock and drawn on each client only (DESIGN.md Day and night). */

#ifndef NIGHT_GRADE_H
#define NIGHT_GRADE_H

#include "gfx_type.h"

#include <array>
#include <optional>

/**
 * One frame's night grade, which a blitter applies to a map viewport's pixels after drawing them.
 * Each channel becomes (own * keep + luma * luma + luma² * high + blue excess * blue) / 256 + lift, so pixels grey and
 * darken while light ones (snow) and blue ones (water) keep more light. Weights are in 256ths, indexed red, green, blue.
 */
struct NightGrade {
	uint8_t level = 0; ///< Night amount in steps of 1 / #NIGHT_GRADE_LEVELS. At 0, in full day, no pass runs.
	std::array<uint16_t, 3> keep{}; ///< Weight of the pixel's own channel.
	std::array<uint16_t, 3> luma{}; ///< Weight of the pixel's luma, which greys it.
	uint16_t high = 0; ///< Weight of the luma squared over 256 in every channel, which keeps light pixels such as snow lighter.
	std::array<uint16_t, 3> blue{}; ///< Weight of blue above red and green, which keeps water lighter than land.
	std::array<uint16_t, 3> lift{}; ///< Night sky floor added to every pixel, in channel units.
	uint16_t anim_keep = 256; ///< Share in 256ths of its brightness an animated palette colour keeps, unless it is a light.
	std::array<uint8_t, 256> remap{}; ///< For the 8bpp blitter, each palette index's nearest graded colour.
	std::array<Colour, PALETTE_ANIM_START> palette{}; ///< For the 40bpp blitter, each unanimated palette colour graded.
};

static constexpr uint NIGHT_GRADE_LEVELS = 64;

/** Whether animated palette index @p index is a light, which stays lit at night. The lights are refinery fire, radio mast and lighthouse, the order DoPaletteAnimations writes them in. */
inline bool IsNightLitColour(uint8_t index)
{
	return index >= 232 && index <= 244;
}

/** @p colour under @p grade, the scalar form of the blitters' pass, with the same integer rounding. */
inline Colour NightGradeColour(Colour colour, const NightGrade &grade)
{
	const uint luma = (colour.r * 77 + colour.g * 150 + colour.b * 29) >> 8;
	const uint high = (luma * luma) >> 8;
	const uint red_green = std::max(colour.r, colour.g);
	const uint blue = colour.b > red_green ? colour.b - red_green : 0;
	const std::array<uint, 3> own = { colour.r, colour.g, colour.b };
	std::array<uint, 3> out;
	for (uint c = 0; c < 3; c++) {
		const uint sum = own[c] * grade.keep[c] + luma * grade.luma[c] + high * grade.high + blue * grade.blue[c];
		out[c] = std::min<uint>(255, (std::min<uint>(sum, 0xFFFF) >> 8) + grade.lift[c]);
	}
	return Colour(out[0], out[1], out[2], colour.a);
}

void UpdateNightGrade();
const NightGrade &CurrentNightGrade();
void SetNightGradeMinute(std::optional<uint> minute);
uint NightGradeMinute();

#endif /* NIGHT_GRADE_H */
