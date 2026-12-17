/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/gpl-2.0>.
 */

/** @file night_grade.cpp The night grade's weights, rebuilt when the peep clock or the settings move it (DESIGN.md Day and night). */

#include "stdafx.h"
#include "night_grade.h"
#include "night_lights.h"
#include "openttd.h"
#include "palette_func.h"
#include "settings_type.h"
#include "viewport_type.h"
#include "window_gui.h"
#include "peeps/peep.h"

#include <cmath>

#include "safeguards.h"

static NightGrade _night_grade;
/** Peep clock minute the grade shows in place of the clock's, set by the peeps_night test command for screenshots. */
static std::optional<uint> _night_grade_minute;

/** Peep clock minutes and the night amount there, linear between them. Dusk from 20:00 and dawn until 7:00 take an hour each, then the dark deepens to full from 22:00 to 4:00. */
static constexpr std::array<std::pair<uint, float>, 8> NIGHT_KNOTS = {{
	{0, 1.0f}, {4 * 60, 1.0f}, {6 * 60, 0.7f}, {7 * 60, 0.0f}, {20 * 60, 0.0f}, {21 * 60, 0.7f}, {22 * 60, 1.0f}, {24 * 60, 1.0f},
}};

/** Night amount from 0 in day to 1 in full dark at @p minute of the peep day. */
static float NightAmount(uint minute)
{
	for (uint i = 1; i < NIGHT_KNOTS.size(); i++) {
		const auto [end, end_amount] = NIGHT_KNOTS[i];
		if (minute > end) continue;
		const auto [start, start_amount] = NIGHT_KNOTS[i - 1];
		return start_amount + (end_amount - start_amount) * (minute - start) / (end - start);
	}
	return 1.0f;
}

static uint16_t Weight(float share)
{
	return static_cast<uint16_t>(std::lround(256 * share));
}

/**
 * Sets @p grade's weights for night amount @p level, so that mid grey drops to @p brightness_percent in full dark.
 * Red falls most and blue least, pulling toward blue-grey, and a floor keeps the darkest pixels off black.
 */
static void BuildNightGrade(NightGrade &grade, uint level, uint brightness_percent)
{
	grade.level = level;
	if (level == 0) return;

	static constexpr std::array<float, 3> TINT = { 0.85f, 1.0f, 1.25f };
	static constexpr std::array<float, 3> LIFT = { 5, 8, 14 };
	static constexpr std::array<float, 3> BLUE = { 0.2f, 0.35f, 0.5f };
	static constexpr std::array<float, 3> LUMA = { 0.299f, 0.587f, 0.114f };

	const float night = static_cast<float>(level) / NIGHT_GRADE_LEVELS;
	const float bright = brightness_percent / 100.0f;
	const float desaturate = 0.4f * night;
	const float high_full = 0.7f * bright * (1 - bright);
	float tint_luma = 0;
	float lift_luma = 0;
	for (uint c = 0; c < 3; c++) {
		tint_luma += LUMA[c] * TINT[c];
		lift_luma += LUMA[c] * LIFT[c];
	}
	/* Mid grey 128 has luma squared 64, so this scale puts it at the setting's brightness with the highlight and floor added. */
	const float scale_full = std::max(0.0f, (128 * bright - 64 * high_full - lift_luma) / (128 * tint_luma));
	const float high = high_full * night;

	for (uint c = 0; c < 3; c++) {
		const float own = std::clamp(1 + night * (scale_full * TINT[c] - 1), 0.0f, 1.0f - high);
		grade.keep[c] = Weight(own * (1 - desaturate));
		grade.luma[c] = Weight(own * desaturate);
		grade.blue[c] = Weight(night * (1 - bright) * BLUE[c]);
		grade.lift[c] = static_cast<uint16_t>(std::lround(night * LIFT[c]));
	}
	grade.high = Weight(high);
	grade.anim_keep = Weight(1 - night * (1 - bright) * 0.85f);

	for (uint i = 0; i < grade.remap.size(); i++) {
		const Colour graded = NightGradeColour(_cur_palette.palette[i], grade);
		if (i < PALETTE_ANIM_START) grade.palette[i] = graded;
		const bool kept = i == 0 || IsNightLitColour(i);
		grade.remap[i] = kept ? i : GetNearestColourIndex(graded);
	}
}

/** Rebuilds the grade once a frame before drawing when the peep clock or the settings moved it, and redraws the graded viewports. */
void UpdateNightGrade()
{
	static uint8_t built_brightness = 0;
	static uint built_window_phase = 0;
	/* A new base set palette leaves the graded palette and the 8bpp remap stale. */
	static std::array<Colour, PALETTE_ANIM_START> built_palette{};

	const bool shown = _settings_client.gui.day_night && _game_mode == GameMode::Normal;
	const uint level = shown ? static_cast<uint>(std::lround(NightAmount(NightGradeMinute()) * NIGHT_GRADE_LEVELS)) : 0;
	const uint8_t brightness = _settings_client.gui.midnight_brightness;
	const auto palette_begin = std::begin(_cur_palette.palette);
	const bool palette_same = std::equal(palette_begin, palette_begin + PALETTE_ANIM_START, built_palette.begin(), [](Colour a, Colour b) { return a.data == b.data; });
	/* Lit windows go out and on in steps the grade's level does not show at full dark. */
	const uint window_phase = NightWindowPhase(NightGradeMinute());
	if (level == _night_grade.level && (level == 0 || (brightness == built_brightness && palette_same && window_phase == built_window_phase))) return;

	built_brightness = brightness;
	built_window_phase = window_phase;
	std::copy_n(palette_begin, PALETTE_ANIM_START, built_palette.begin());
	BuildNightGrade(_night_grade, level, brightness);
	/* Fills the nearest colour cache here on the main thread, so 8bpp windows drawn on the render workers only read it. */
	for (const Colour &colour : NIGHT_WINDOW_COLOURS) GetNearestColourIndex(colour.r, colour.g, colour.b);
	for (const Colour &colour : NIGHT_AIRPORT_GLASS_COLOURS) GetNearestColourIndex(colour.r, colour.g, colour.b);
	for (const Colour &colour : NIGHT_LAMP_HEAD_COLOURS) GetNearestColourIndex(colour.r, colour.g, colour.b);
	for (Window *w : Window::Iterate()) {
		if (w->viewport != nullptr && w->viewport->night_grade) w->SetDirty();
	}
}

const NightGrade &CurrentNightGrade()
{
	return _night_grade;
}

/** Shows the grade of peep clock minute @p minute in place of the clock's, or the clock's again for none. */
void SetNightGradeMinute(std::optional<uint> minute)
{
	_night_grade_minute = minute;
}

/** Minute of the peep day the grade shows. */
uint NightGradeMinute()
{
	return _night_grade_minute.value_or(PeepClockMinute());
}
