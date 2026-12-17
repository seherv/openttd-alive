/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_badge.cpp How a line's badge looks and how wide it is (DESIGN.md Line names). */

#include "../stdafx.h"
#include "peep_line_badge.h"
#include "peep_line_gui.h"
#include "peep_line_name.h"
#include "../company_func.h"
#include "../core/format.hpp"
#include "../fontcache.h"
#include "../gfx_func.h"
#include "../openttd.h"
#include "../palette_func.h"
#include "../station_base.h"
#include "../strings_func.h"
#include "../window_gui.h"
#include "../zoom_func.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <ranges>
#include <tuple>
#include <utility>

#include "../safeguards.h"

/** Room beside the code, in pixels at 100%. */
static constexpr int CODE_MARGIN = 4;
/** Room beside the widest code of one letter, in pixels at 100%. */
static constexpr int LETTER_MARGIN = 2;
/** Room beside the number on its plate, in pixels at 100%. */
static constexpr int PLATE_MARGIN = 2;
/** Room beside the count of lines not shown, in pixels at 100%. */
static constexpr int MORE_MARGIN = 3;
/** Room between a sign and its first badge, in pixels at 100%. */
static constexpr int SIGN_GAP = 1;
/** How many badges a sign shows before it counts the rest. */
static constexpr size_t SIGN_MAX_BADGES = 4;

LineBadge LineBadgeOf(const Line &line, StationID stop)
{
	const uint number = line.IsRail() && stop != StationID::Invalid() ? LineStopNumber(line, stop) : 0;
	return {LineCodeText(line), LineColour(line), line.GetOwner() == _local_company, number};
}

/** Width of @p badge's number plate with the border after it, at least two digits wide. 0 without a plate. */
static int PlateWidth(const LineBadge &badge)
{
	if (badge.stop == 0) return 0;
	const uint digits = std::max(GetStringBoundingBox("00").width, GetStringBoundingBox(fmt::format("{:02}", badge.stop)).width);
	return static_cast<int>(digits) + 2 * ScaleGUITrad(PLATE_MARGIN) + WidgetDimensions::scaled.bevel.right;
}

Dimension LineBadgeSize(const LineBadge &badge)
{
	Dimension size = GetStringBoundingBox(badge.text);
	size.width += 2 * ScaleGUITrad(CODE_MARGIN);
	/* A line that changes shape gets a new letter, which must not move what stands beside its badge. */
	if (badge.text.size() == 1) size.width = GetStringBoundingBox("W").width + 2 * ScaleGUITrad(LETTER_MARGIN);
	size.width += WidgetDimensions::scaled.bevel.Horizontal() + PlateWidth(badge);
	size.height = GetCharacterHeight(FontSize::Normal);
	return size;
}

/** How far row @p row of a round end @p height pixels high starts from the end's tip. */
static int RoundEndInset(int row, int height)
{
	const double radius = height / 2.0;
	const double from_middle = std::abs(row + 0.5 - radius);
	return static_cast<int>(std::lround(radius - std::sqrt(radius * radius - from_middle * from_middle)));
}

/** Fill @p r with @p colour, and from x @p split on with white. Its ends are round when @p round. */
static void FillBadge(const Rect &r, PixelColour colour, int split, bool round)
{
	const auto fill_rows = [&](int top, int bottom, int inset) {
		GfxFillRect(r.left + inset, top, std::min(r.right - inset, split - 1), bottom, colour);
		if (split <= r.right - inset) GfxFillRect(split, top, r.right - inset, bottom, PC_WHITE);
	};
	if (!round) {
		fill_rows(r.top, r.bottom, 0);
		return;
	}
	const int height = r.Height();
	for (int row = 0; row < height; row++) fill_rows(r.top + row, r.top + row, RoundEndInset(row, height));
}

void DrawLineBadge(const Rect &r, const LineBadge &badge)
{
	const PixelColour colour = LinePixelColour(badge.colour);
	const Rect code = r.Indent(PlateWidth(badge), true);
	const bool plate = badge.stop != 0;
	FillBadge(r, PC_BLACK, r.right + 1, !badge.ours);
	FillBadge(r.Shrink(WidgetDimensions::scaled.bevel), colour, plate ? code.right + 1 : r.right + 1, !badge.ours);
	/* Capitals and digits have nothing below the baseline, so only the part above it is centred. */
	const int height = GetCharacterHeight(FontSize::Normal) + FontCache::Get(FontSize::Normal)->GetDescender();
	DrawString(code.CentreToHeight(height), badge.text, GetContrastColour(colour), AlignmentH::Centre);
	if (!plate) return;
	const Rect number = {code.right + 1, r.top, r.right - WidgetDimensions::scaled.bevel.right, r.bottom};
	DrawString(number.CentreToHeight(height), fmt::format("{:02}", badge.stop), TextColour::Black, AlignmentH::Centre);
}

Dimension LineButtonSize(const Line *line)
{
	Dimension size = line == nullptr ? Dimension{0, static_cast<uint>(GetCharacterHeight(FontSize::Normal))} : LineBadgeSize(LineBadgeOf(*line));
	size.width += WidgetDimensions::scaled.framerect.Horizontal();
	size.height += WidgetDimensions::scaled.framerect.Vertical();
	return size;
}

void DrawLineButton(const Rect &r, const Line &line)
{
	DrawLineBadge(r.Shrink(WidgetDimensions::scaled.framerect), LineBadgeOf(line));
}

void FitLineButton(Window &w, WidgetID widget, const Line *line)
{
	const NWidgetBase *button = w.GetWidget<NWidgetBase>(widget);
	if (line != nullptr && button != nullptr && button->smallest_x != LineButtonSize(line).width) w.ReInit();
}

/** What the badges depend on besides the lines, the liveries and the fonts, which call #MarkSignBadgesOld. */
struct SignBadgeView {
	CompanyID company = CompanyID::Invalid();
	bool competitors = false;

	bool operator==(const SignBadgeView &other) const = default;
};

static std::map<StationID, SignBadges> _sign_badges;
static SignBadgeView _sign_badge_view;
static int _widest_sign_badges = 0;
static bool _sign_badges_old = true;

static std::string MoreText(uint more)
{
	return fmt::format("+{}", more);
}

/** The row of badges for @p lines at @p station: ours first, trains and trams before the others, then by code. */
static SignBadges LayOutSignBadges(StationID station, std::vector<const Line *> &lines)
{
	std::ranges::sort(lines, {}, [](const Line *line) {
		return std::tuple(line->GetOwner() != _local_company, !line->IsRail(), std::string_view(line->letters), line->number, line->index);
	});
	SignBadges row;
	int x = ScaleGUITrad(SIGN_GAP);
	for (const Line *line : lines | std::views::take(SIGN_MAX_BADGES)) {
		LineBadge badge = LineBadgeOf(*line, station);
		const int right = x + static_cast<int>(LineBadgeSize(badge).width);
		row.badges.push_back({std::move(badge), line->index, x, right});
		row.width = right;
		x = right + WidgetDimensions::scaled.bevel.left;
	}
	if (lines.size() > SIGN_MAX_BADGES) {
		row.more = static_cast<uint>(lines.size() - SIGN_MAX_BADGES);
		row.width = x + static_cast<int>(GetStringBoundingBox(MoreText(row.more)).width) + 2 * ScaleGUITrad(MORE_MARGIN);
	}
	return row;
}

static std::map<StationID, SignBadges> BuildSignBadges(const SignBadgeView &view)
{
	std::map<StationID, std::vector<const Line *>> lines_at;
	for (const Line *line : Line::Iterate()) {
		if (!view.competitors && line->GetOwner() != view.company) continue;
		std::vector<StationID> stops = LineTypedStops(*line);
		std::ranges::sort(stops);
		const auto repeats = std::ranges::unique(stops);
		stops.erase(repeats.begin(), repeats.end());
		for (StationID stop : stops) {
			if (Station::IsValidID(stop)) lines_at[stop].push_back(line);
		}
	}
	std::map<StationID, SignBadges> rows;
	for (auto &[station, lines] : lines_at) rows.emplace(station, LayOutSignBadges(station, lines));
	return rows;
}

static SignBadgeView CurrentSignBadgeView()
{
	return {_local_company, _display_opt.Test(DisplayOption::ShowCompetitorSigns)};
}

void MarkSignBadgesOld()
{
	_sign_badges_old = true;
}

void PrepareSignBadges()
{
	const SignBadgeView view = CurrentSignBadgeView();
	if (!_sign_badges_old && view == _sign_badge_view) return;
	const std::map<StationID, SignBadges> before = std::exchange(_sign_badges, BuildSignBadges(view));
	_sign_badge_view = view;
	_sign_badges_old = false;
	_widest_sign_badges = 0;
	for (Station *st : Station::Iterate()) {
		const auto old_row = before.find(st->index);
		const SignBadges *row = BadgesOfSign(st->index);
		const int width = row == nullptr ? 0 : row->width;
		_widest_sign_badges = std::max(_widest_sign_badges, width);
		const bool same = row == nullptr ? old_row == before.end() : old_row != before.end() && *row == old_row->second;
		if (same && st->sign.width_beside == width) continue;
		const ZoomLevel max_zoom = ShouldShowBaseStationViewportLabel(st) ? ZoomLevel::SpriteMax : ZoomLevel::End;
		st->sign.MarkDirty(max_zoom);
		st->sign.width_beside = static_cast<uint16_t>(width);
		st->sign.MarkDirty(max_zoom);
	}
}

const SignBadges *BadgesOfSign(StationID station)
{
	const auto it = _sign_badges.find(station);
	return it == _sign_badges.end() ? nullptr : &it->second;
}

int WidestSignBadges()
{
	return _widest_sign_badges;
}

LineID SignLineAt(StationID station, int x)
{
	const SignBadges *row = BadgesOfSign(station);
	if (row == nullptr) return LineID::Invalid();
	for (const SignBadge &badge : row->badges) {
		if (x >= badge.left && x < badge.right) return badge.line;
	}
	return LineID::Invalid();
}

void DrawSignBadges(const Rect &r, const SignBadges &badges, bool see_through)
{
	for (const SignBadge &sign : badges.badges) {
		const Rect box = {r.left + sign.left, r.top, r.left + sign.right - 1, r.bottom};
		if (!see_through) {
			DrawLineBadge(box, sign.badge);
			continue;
		}
		const std::string text = sign.badge.stop == 0 ? sign.badge.text : fmt::format("{} {:02}", sign.badge.text, sign.badge.stop);
		const ExtendedTextColour colour{GetColourGradient(sign.badge.colour, Shade::Lighter)};
		DrawString(box.CentreToHeight(GetCharacterHeight(FontSize::Normal)), text, colour, AlignmentH::Centre);
	}
	if (badges.more == 0) return;
	const Rect more = {r.left + badges.badges.back().right + WidgetDimensions::scaled.bevel.left, r.top, r.right, r.bottom};
	if (!see_through) GfxFillRect(more, PC_BLACK);
	DrawString(more.CentreToHeight(GetCharacterHeight(FontSize::Normal)), MoreText(badges.more), TextColour::White, AlignmentH::Centre);
}

uint CountStaleSignBadges()
{
	if (_sign_badges_old || CurrentSignBadgeView() != _sign_badge_view) return 0;
	const std::map<StationID, SignBadges> fresh = BuildSignBadges(_sign_badge_view);
	uint stale = 0;
	for (const Station *st : Station::Iterate()) {
		const auto fresh_row = fresh.find(st->index);
		const SignBadges *row = BadgesOfSign(st->index);
		const bool same = row == nullptr ? fresh_row == fresh.end() : fresh_row != fresh.end() && *row == fresh_row->second;
		if (!same || st->sign.width_beside != (row == nullptr ? 0 : row->width)) stale++;
	}
	return stale;
}
