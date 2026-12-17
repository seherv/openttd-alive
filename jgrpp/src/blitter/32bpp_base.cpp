/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file 32bpp_base.cpp Implementation of base for 32 bpp blitters. */

#include "../stdafx.h"
#include "../debug.h"
#include "32bpp_base.hpp"
#include "common.hpp"
#include "../night_grade.h"

#if defined(__SSE2__)
#include <emmintrin.h>
#endif

#include "../safeguards.h"

void *Blitter_32bppBase::MoveTo(void *video, int x, int y)
{
	return (uint32_t *)video + x + y * _screen.pitch;
}

void Blitter_32bppBase::SetPixel(void *video, int x, int y, PixelColour colour)
{
	*((Colour *)video + x + y * _screen.pitch) = LookupColourInPalette(colour.p);
}

void Blitter_32bppBase::SetPixel32(void *video, int x, int y, PixelColour colour, uint32_t colour32)
{
	*((Colour *)video + x + y * _screen.pitch) = colour32;
}

void Blitter_32bppBase::DrawLine(void *video, int x, int y, int x2, int y2, int screen_width, int screen_height, PixelColour colour, int width, int dash)
{
	const Colour c = LookupColourInPalette(colour.p);
	this->DrawLineGeneric(x, y, x2, y2, screen_width, screen_height, width, dash, [=](int x, int y) {
		*((Colour *)video + x + y * _screen.pitch) = c;
	});
}

void Blitter_32bppBase::SetRect(void *video, int x, int y, const uint8_t *colours, uint lines, uint width, uint pitch)
{
	Colour *dst = (Colour *)video + x + y * _screen.pitch;
	do {
		uint w = width;
		do {
			*dst = LookupColourInPalette(*colours);
			dst++;
			colours++;
		} while (--w);
		dst += _screen.pitch - width;
		colours += pitch - width;
	} while (--lines);
}

void Blitter_32bppBase::SetRect32(void *video, int x, int y, const uint32_t *colours, uint lines, uint width, uint pitch)
{
	uint32_t *dst = (uint32_t *)video + x + y * _screen.pitch;
	do {
		memcpy(dst, colours, width * sizeof(uint32_t));
		dst += _screen.pitch;
		colours += pitch;
	} while (--lines);
}

void Blitter_32bppBase::SetRectNoD7(void *video, int x, int y, const uint8_t *colours, uint lines, uint width, uint pitch)
{
	Colour *dst = (Colour *)video + x + y * _screen.pitch;
	do {
		uint w = width;
		do {
			if (*colours != 0xD7) *dst = LookupColourInPalette(*colours);
			dst++;
			colours++;
		} while (--w);
		dst += _screen.pitch - width;
		colours += pitch - width;
	} while (--lines);
}

void Blitter_32bppBase::DrawRect(void *video, int width, int height, PixelColour colour)
{
	Colour colour32 = LookupColourInPalette(colour.p);

	do {
		Colour *dst = (Colour *)video;
		for (int i = width; i > 0; i--) {
			*dst = colour32;
			dst++;
		}
		video = (uint32_t *)video + _screen.pitch;
	} while (--height);
}

void Blitter_32bppBase::DrawRectAt(void *video, int x, int y, int width, int height, PixelColour colour)
{
	this->Blitter_32bppBase::DrawRect((Colour *)video + x + y * _screen.pitch, width, height, colour);
}

void Blitter_32bppBase::CopyFromBuffer(void *video, const void *src, int width, int height)
{
	uint32_t *dst = (uint32_t *)video;
	const uint32_t *usrc = (const uint32_t *)src;

	for (; height > 0; height--) {
		memcpy(dst, usrc, width * sizeof(uint32_t));
		usrc += width;
		dst += _screen.pitch;
	}
}

void Blitter_32bppBase::CopyToBuffer(const void *video, void *dst, int width, int height)
{
	uint32_t *udst = (uint32_t *)dst;
	const uint32_t *src = (const uint32_t *)video;

	for (; height > 0; height--) {
		memcpy(udst, src, width * sizeof(uint32_t));
		src += _screen.pitch;
		udst += width;
	}
}

void Blitter_32bppBase::CopyImageToBuffer(const void *video, void *dst, int width, int height, int dst_pitch)
{
	uint32_t *udst = (uint32_t *)dst;
	const uint32_t *src = (const uint32_t *)video;

	for (; height > 0; height--) {
		memcpy(udst, src, width * sizeof(uint32_t));
		src += _screen.pitch;
		udst += dst_pitch;
	}
}

void Blitter_32bppBase::ScrollBuffer(void *video, int left, int top, int width, int height, int scroll_x, int scroll_y)
{
	const uint32_t *src;
	uint32_t *dst;

	if (scroll_y > 0) {
		/* Calculate pointers */
		dst = (uint32_t *)video + left + (top + height - 1) * _screen.pitch;
		src = dst - scroll_y * _screen.pitch;

		/* Decrease height and increase top */
		top += scroll_y;
		height -= scroll_y;
		assert_msg(height > 0, "{}, {}, {}, {}, {}, {}", left, top, width, height, scroll_x, scroll_y);

		/* Adjust left & width */
		if (scroll_x >= 0) {
			dst += scroll_x;
			left += scroll_x;
			width -= scroll_x;
		} else {
			src -= scroll_x;
			width += scroll_x;
		}

		for (int h = height; h > 0; h--) {
			memcpy(dst, src, width * sizeof(uint32_t));
			src -= _screen.pitch;
			dst -= _screen.pitch;
		}
	} else {
		/* Calculate pointers */
		dst = (uint32_t *)video + left + top * _screen.pitch;
		src = dst - scroll_y * _screen.pitch;

		/* Decrease height. (scroll_y is <=0). */
		height += scroll_y;
		assert_msg(height > 0, "{}, {}, {}, {}, {}, {}", left, top, width, height, scroll_x, scroll_y);

		/* Adjust left & width */
		if (scroll_x >= 0) {
			dst += scroll_x;
			left += scroll_x;
			width -= scroll_x;
		} else {
			src -= scroll_x;
			width += scroll_x;
		}

		/* the y-displacement may be 0 therefore we have to use memmove,
		 * because source and destination may overlap */
		for (int h = height; h > 0; h--) {
			memmove(dst, src, width * sizeof(uint32_t));
			src += _screen.pitch;
			dst += _screen.pitch;
		}
	}
}

size_t Blitter_32bppBase::BufferSize(uint width, uint height)
{
	return sizeof(uint32_t) * width * height;
}

void Blitter_32bppBase::PaletteAnimate(const Palette &)
{
	/* By default, 32bpp doesn't have palette animation */
}

Blitter::PaletteAnimation Blitter_32bppBase::UsePaletteAnimation()
{
	return Blitter::PaletteAnimation::None;
}

#if defined(__SSE2__)
/** A grade's weights broadcast to eight lanes, built once per pass since __m128i stores can alias the grade and would reload it. */
struct NightGradeLanes {
	__m128i keep[3], luma[3], blue[3], lift[3];
	__m128i high;

	explicit NightGradeLanes(const NightGrade &grade) : high(_mm_set1_epi16(grade.high))
	{
		for (uint c = 0; c < 3; c++) {
			this->keep[c] = _mm_set1_epi16(grade.keep[c]);
			this->luma[c] = _mm_set1_epi16(grade.luma[c]);
			this->blue[c] = _mm_set1_epi16(grade.blue[c]);
			this->lift[c] = _mm_set1_epi16(grade.lift[c]);
		}
	}
};

/** One channel of eight pixels under the grade, saturating where NightGradeColour clamps. */
static inline __m128i NightGradeChannel(__m128i own, __m128i luma, __m128i lit_high, __m128i blue, const NightGradeLanes &lanes, uint c)
{
	const __m128i base = _mm_add_epi16(_mm_mullo_epi16(own, lanes.keep[c]), _mm_mullo_epi16(luma, lanes.luma[c]));
	const __m128i lit = _mm_adds_epu16(base, lit_high);
	const __m128i sum = _mm_adds_epu16(lit, _mm_mullo_epi16(blue, lanes.blue[c]));
	return _mm_adds_epu16(_mm_srli_epi16(sum, 8), lanes.lift[c]);
}
#endif

/** Grades @p count pixels in a row, eight at a time on SSE2 with channels split into lanes, the rest through NightGradeColour. */
void Blitter_32bppBase::NightGradeColours(Colour *dst, int count, const NightGrade &grade)
{
	int i = 0;
#if defined(__SSE2__)
	const __m128i byte_mask = _mm_set1_epi32(0xFF);
	const NightGradeLanes lanes(grade);
	for (; i + 8 <= count; i += 8) {
		__m128i *block = reinterpret_cast<__m128i *>(dst + i);
		const __m128i low = _mm_loadu_si128(block);
		const __m128i top = _mm_loadu_si128(block + 1);
		auto channel = [&](int shift) {
			const __m128i low_channel = _mm_and_si128(_mm_srli_epi32(low, shift), byte_mask);
			const __m128i top_channel = _mm_and_si128(_mm_srli_epi32(top, shift), byte_mask);
			return _mm_packs_epi32(low_channel, top_channel);
		};
		const __m128i r = channel(16);
		const __m128i g = channel(8);
		const __m128i b = channel(0);
		const __m128i a = channel(24);

		const __m128i luma_sum = _mm_add_epi16(_mm_add_epi16(_mm_mullo_epi16(r, _mm_set1_epi16(77)), _mm_mullo_epi16(g, _mm_set1_epi16(150))), _mm_mullo_epi16(b, _mm_set1_epi16(29)));
		const __m128i luma = _mm_srli_epi16(luma_sum, 8);
		const __m128i lit_high = _mm_mullo_epi16(_mm_srli_epi16(_mm_mullo_epi16(luma, luma), 8), lanes.high);
		const __m128i blue = _mm_subs_epu16(b, _mm_max_epi16(r, g));

		const __m128i r_out = NightGradeChannel(r, luma, lit_high, blue, lanes, 0);
		const __m128i g_out = NightGradeChannel(g, luma, lit_high, blue, lanes, 1);
		const __m128i b_out = NightGradeChannel(b, luma, lit_high, blue, lanes, 2);

		const __m128i bg = _mm_unpacklo_epi8(_mm_packus_epi16(b_out, b_out), _mm_packus_epi16(g_out, g_out));
		const __m128i ra = _mm_unpacklo_epi8(_mm_packus_epi16(r_out, r_out), _mm_packus_epi16(a, a));
		_mm_storeu_si128(block, _mm_unpacklo_epi16(bg, ra));
		_mm_storeu_si128(block + 1, _mm_unpackhi_epi16(bg, ra));
	}
#endif
	for (; i < count; i++) {
		dst[i] = NightGradeColour(dst[i], grade);
	}
}

void Blitter_32bppBase::NightGradeRect(void *dst, int width, int height, const NightGrade &grade)
{
	Colour *row = static_cast<Colour *>(dst);
	for (; height > 0; height--) {
		NightGradeColours(row, width, grade);
		row += _screen.pitch;
	}
}

/** @p wall lit by a window of @p colour covering it by @p alpha 255ths. */
Colour Blitter_32bppBase::NightWindowColour(Colour wall, Colour colour, uint8_t alpha)
{
	const uint keep = 255 - alpha;
	return Colour((wall.r * keep + colour.r * alpha) / 255, (wall.g * keep + colour.g * alpha) / 255, (wall.b * keep + colour.b * alpha) / 255);
}

uint64_t Blitter_32bppBase::NightPixelKey(const void *video)
{
	return static_cast<const Colour *>(video)->data;
}

/** The mark is an alpha the screen never holds, since every draw writes the screen opaque. */
static constexpr uint8_t NIGHT_MARK_ALPHA = 0xFE;

void Blitter_32bppBase::NightMarkPixel(void *video, bool mark)
{
	Colour *pixel = static_cast<Colour *>(video);
	if (mark) {
		pixel->a = NIGHT_MARK_ALPHA;
		return;
	}
	if (pixel->a == NIGHT_MARK_ALPHA) pixel->a = 0xFF;
}

void Blitter_32bppBase::NightSavePixels(const void *src, int width, int height, Colour *saved)
{
	const Colour *row = static_cast<const Colour *>(src);
	for (; height > 0; height--) {
		int x = 0;
#if defined(__SSE2__)
		const __m128i opaque = _mm_set1_epi32(static_cast<int>(0xFF000000u));
		for (; x + 4 <= width; x += 4) {
			const __m128i colours = _mm_loadu_si128(reinterpret_cast<const __m128i *>(row + x));
			_mm_storeu_si128(reinterpret_cast<__m128i *>(saved + x), _mm_or_si128(colours, opaque));
		}
#endif
		for (; x < width; x++) saved[x] = Colour(row[x].r, row[x].g, row[x].b);
		row += _screen.pitch;
		saved += width;
	}
}

#if defined(__SSE2__)
/** Relights 4 pixels at @p pixels as #Blitter_32bppBase::NightRelight does, to the same values. */
static void NightRelightFour(Colour *pixels, const Colour *saved, const Colour *weight)
{
	const __m128i zero = _mm_setzero_si128();
	const __m128i pixel = _mm_loadu_si128(reinterpret_cast<const __m128i *>(pixels));
	const __m128i day = _mm_loadu_si128(reinterpret_cast<const __m128i *>(saved));
	const __m128i light = _mm_loadu_si128(reinterpret_cast<const __m128i *>(weight));
	/* Each sum stays under 65536, since a weight's colour never passes its alpha. */
	auto blend = [&](__m128i pixel_half, __m128i day_half, __m128i light_half) {
		const __m128i light_alpha = _mm_shufflehi_epi16(_mm_shufflelo_epi16(light_half, _MM_SHUFFLE(3, 3, 3, 3)), _MM_SHUFFLE(3, 3, 3, 3));
		const __m128i keep = _mm_sub_epi16(_mm_set1_epi16(255), light_alpha);
		const __m128i sum = _mm_add_epi16(_mm_mullo_epi16(pixel_half, keep), _mm_mullo_epi16(day_half, light_half));
		/* x * 0x8081 >> 23 is x / 255 for every 16-bit x. */
		return _mm_srli_epi16(_mm_mulhi_epu16(sum, _mm_set1_epi16(static_cast<short>(0x8081))), 7);
	};
	const __m128i low = blend(_mm_unpacklo_epi8(pixel, zero), _mm_unpacklo_epi8(day, zero), _mm_unpacklo_epi8(light, zero));
	const __m128i high = blend(_mm_unpackhi_epi8(pixel, zero), _mm_unpackhi_epi8(day, zero), _mm_unpackhi_epi8(light, zero));
	const __m128i lit = _mm_packus_epi16(low, high);

	const __m128i unlit = _mm_or_si128(_mm_cmpeq_epi32(_mm_srli_epi32(light, 24), zero), _mm_cmpeq_epi32(_mm_srli_epi32(day, 24), zero));
	const __m128i write = _mm_andnot_si128(unlit, _mm_set1_epi32(0x00FFFFFF));
	const __m128i out = _mm_or_si128(_mm_and_si128(write, lit), _mm_andnot_si128(write, pixel));
	_mm_storeu_si128(reinterpret_cast<__m128i *>(pixels), out);
}
#endif

/** Shared by the 32bpp blitters, which differ only in what they save, so the anim ones light the same pixels the same way. */
void Blitter_32bppBase::NightRelight(void *dst, int width, int height, const Colour *saved, const Colour *weight, int weight_pitch)
{
	Colour *row = static_cast<Colour *>(dst);
	for (; height > 0; height--) {
		int x = 0;
#if defined(__SSE2__)
		for (; x + 4 <= width; x += 4) NightRelightFour(row + x, saved + x, weight + x);
#endif
		for (; x < width; x++) {
			const Colour light = weight[x];
			if (light.a == 0 || saved[x].a == 0) continue;
			const uint keep = 255 - light.a;
			Colour &pixel = row[x];
			pixel.r = (pixel.r * keep + saved[x].r * light.r) / 255;
			pixel.g = (pixel.g * keep + saved[x].g * light.g) / 255;
			pixel.b = (pixel.b * keep + saved[x].b * light.b) / 255;
		}
		row += _screen.pitch;
		saved += width;
		weight += weight_pitch;
	}
}

void Blitter_32bppBase::BlendRect(void *dst, int width, int height, Colour colour, uint8_t alpha)
{
	Colour *row = static_cast<Colour *>(dst);
	for (; height > 0; height--) {
		for (int x = 0; x < width; x++) row[x] = NightWindowColour(row[x], colour, alpha);
		row += _screen.pitch;
	}
}
