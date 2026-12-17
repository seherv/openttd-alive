/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_day.cpp The pages of a line's day and the two ways to draw one, as bars or as a station timetable. Display only. */

#include "../stdafx.h"
#include "peep_line.h"
#include "peep_line_day.h"
#include "peep_line_gui.h"
#include "../blitter/factory.hpp"
#include "../company_func.h"
#include "../console_func.h"
#include "../core/math_func.hpp"
#include "../date_func.h"
#include "../gfx_func.h"
#include "../palette_func.h"
#include "../strings_func.h"
#include "../window_gui.h"
#include "../zoom_func.h"
#include "../table/sprites.h"
#include "../table/strings.h"

#include <algorithm>
#include <cmath>

#include "../safeguards.h"

/** Hours a page aims for. A day splits into pages as near this as whole ones come. */
static constexpr int LINE_PAGE_HOURS = 6;
/** The longest page: a day of 8 hours is still one page, and 9 hours make two. */
static constexpr int LINE_PAGE_MAX_HOURS = 8;

/** A dark ground in a company's hue, as bright and as strong for every company. */
struct GroundShade {
	int light;    ///< Its brightness, 0 to 255.
	int strength; ///< How far apart its strongest and weakest channels stand, 0 for a plain grey.
};
static constexpr std::array<GroundShade, LINE_PERIODS> PERIOD_SHADES{{{68, 76}, {46, 46}, {38, 0}}};
/** A company colour whose channels stand closer than this has no hue to show, so its grounds differ in brightness alone. */
static constexpr float GREY_COMPANY_SPREAD = 8;
static constexpr int TIMETABLE_BAND_LIFT = 10;
static constexpr int HOUR_RULE_LIFT = 34;

Colour LinePeriodColour(Colours company, LinePeriod period, int lift)
{
	const GroundShade &shade = PERIOD_SHADES[to_underlying(period)];
	const Colour base = _cur_palette.palette[GetColourGradient(company, Shade::Normal).p];
	const int light = shade.light + lift;
	const float grey = base.r * 0.3f + base.g * 0.59f + base.b * 0.11f;
	const float spread = std::max({base.r, base.g, base.b}) - std::min({base.r, base.g, base.b});
	if (spread <= GREY_COMPANY_SPREAD) {
		const uint8_t level = ClampTo<uint8_t>(light + shade.strength / 8);
		return Colour(level, level, level);
	}
	const auto channel = [&](uint8_t value) { return ClampTo<uint8_t>(std::lround(light + (value - grey) * shade.strength / spread)); };
	return Colour(channel(base.r), channel(base.g), channel(base.b));
}

void FillExact(const Rect &r, Colour colour)
{
	Blitter *blitter = BlitterFactory::GetCurrentBlitter();
	if (blitter->GetScreenDepth() == 8) {
		GfxFillRect(r, PixelColour{GetNearestColourIndex(colour)});
		return;
	}
	const DrawPixelInfo &dpi = *_cur_dpi;
	const int left = std::max(r.left - dpi.left, 0);
	const int top = std::max(r.top - dpi.top, 0);
	const int right = std::min(r.right - dpi.left, dpi.width - 1);
	const int bottom = std::min(r.bottom - dpi.top, dpi.height - 1);
	if (left > right || top > bottom) return;
	blitter->BlendRect(blitter->MoveTo(dpi.dst_ptr, left, top), right - left + 1, bottom - top + 1, colour, 255);
}

int ByHandWidth()
{
	return GetSpriteSize(SPR_LINE_PENCIL).width;
}

void DrawByHand(const Rect &r)
{
	const Dimension size = GetSpriteSize(SPR_LINE_PENCIL);
	const int x = _current_text_dir == TD_RTL ? r.right - static_cast<int>(size.width) + 1 : r.left;
	DrawSprite(SPR_LINE_PENCIL, PAL_NONE, x, CentreBounds(r.top, r.bottom, size.height));
}

int LineDay::Offset(uint16_t minute) const
{
	return (minute + static_cast<int>(LINE_DAY_MINUTES) - this->start_hour * 60) % static_cast<int>(LINE_DAY_MINUTES);
}

std::optional<int> LineDay::PageOf(uint16_t minute) const
{
	const int hour = this->Offset(minute) / 60;
	for (size_t i = 0; i < this->pages.size(); i++) {
		if (hour < this->pages[i].first + this->pages[i].hours) return static_cast<int>(i);
	}
	return std::nullopt;
}

const LineTimeCell *LineDay::Find(uint8_t terminus, int minute) const
{
	const std::vector<LineTimeCell> &lane = this->lanes[terminus];
	const auto found = std::ranges::find_if(lane, [&](const LineTimeCell &cell) { return cell.minute == minute; });
	return found == lane.end() ? nullptr : &*found;
}

/** Whether the day @p line finished last was of kind @p days, so what its departures did is still told one by one. */
static bool RanYesterday(const Line &line, LineDays days)
{
	return line.freight || line.yesterday.kind == days;
}

StringID LineLastDayText(const Line &line, LineDays days)
{
	return RanYesterday(line, days) ? STR_LINE_LAST_DAY_YESTERDAY : STR_LINE_LAST_DAY_WEEKDAYS + to_underlying(days);
}

/** Fill in what departure @p cell of @p terminus did on the last finished day of kind @p days. */
static void ReadRecord(LineTimeCell &cell, const Line &line, uint8_t terminus, LineDays days, bool loads)
{
	if (!RanYesterday(line, days)) {
		for (const LineKeptRun &run : line.kept_runs[to_underlying(days)]) {
			if (run.terminus != terminus || run.minute != cell.minute) continue;
			cell.carried = cell.carried.value_or(0) + run.riders;
			if (run.left_behind >= LINE_SHOWN_LEFT_BEHIND) cell.left_behind += run.left_behind;
		}
		return;
	}
	const int64_t yesterday = LineDayOf(line, _state_ticks) - 1;
	for (const LineTaken &entry : line.taken) {
		if (entry.departure.terminus != terminus || LineMinuteOf(entry.departure.tick) != cell.minute) continue;
		if (LineDayOf(line, entry.departure.tick) != yesterday) continue;
		if (entry.stayed_in) {
			cell.stayed_in = true;
			continue;
		}
		cell.carried = cell.carried.value_or(0) + (loads ? entry.load : entry.riders);
		if (!loads && entry.left_behind >= LINE_SHOWN_LEFT_BEHIND) cell.left_behind += entry.left_behind;
	}
	if (cell.carried.has_value()) cell.stayed_in = false;
}

/** The middle one of the gaps between the departures of @p lane, a whole hour for one that has none. */
static int UsualGap(const LineDay &day, const std::vector<LineTimeCell> &lane)
{
	std::vector<int> gaps;
	for (size_t i = 1; i < lane.size(); i++) gaps.push_back(day.Offset(lane[i].minute) - day.Offset(lane[i - 1].minute));
	if (gaps.empty()) return 60;
	std::ranges::nth_element(gaps, gaps.begin() + gaps.size() / 2);
	return gaps[gaps.size() / 2];
}

/** Split @p hours whole hours into pages as even as they go, the longer ones last. */
static std::vector<LinePage> PagesOf(int hours)
{
	const int count = std::max(1, (hours + LINE_PAGE_HOURS / 2) / LINE_PAGE_HOURS);
	const int longer = hours % count;
	std::vector<LinePage> pages;
	int first = 0;
	for (int i = 0; i < count; i++) {
		const int own = hours / count + (i >= count - longer ? 1 : 0);
		pages.push_back({first, own});
		first += own;
	}
	return pages;
}

/** Whether @p line's record counts freight. Its vehicles say, and once they are all gone what they took. */
static bool CarriesLoads(const Line &line)
{
	if (LineMemberCount(line) > 0) return LineOnCall(line) || LinePassengers(line).None();
	const bool people = std::ranges::any_of(line.taken, [](const LineTaken &entry) { return entry.riders > 0; });
	const bool freight = std::ranges::any_of(line.taken, [](const LineTaken &entry) { return entry.load > 0; });
	return freight && !people;
}

LineDay BuildLineDay(const Line &line, LineDays days, const std::vector<LineUncovered> &uncovered)
{
	LineDay day;
	const LinePlan &plan = line.Plan(days);
	day.last_day = LineLastDayText(line, days);
	day.running = line.freight || line.today.kind == days;
	day.termini = line.Termini();
	day.start_hour = plan.open / 60;
	day.loads = CarriesLoads(line);
	/* Up to the hour the line closes, and one more when a departure leaves on that very minute, which still runs. */
	int hours = CeilDiv(plan.open % 60 + plan.WindowMinutes(), 60);
	if (line.stops.size() >= 2) {
		const bool no_vehicles = LineMemberCount(line) == 0;
		for (uint8_t t = 0; t < day.termini; t++) {
			std::vector<LineTimeCell> &lane = day.lanes[t];
			for (const uint16_t minute : LinePlanMinutes(line, plan, t)) {
				LineTimeCell cell;
				cell.minute = minute;
				cell.runs = LineWindowHolds(plan, minute);
				const auto missing = std::ranges::find_if(uncovered, [&](const LineUncovered &u) { return u.terminus == t && u.minute == minute; });
				cell.uncovered = no_vehicles || missing != uncovered.end();
				cell.no_drivers = missing != uncovered.end() && missing->no_drivers;
				ReadRecord(cell, line, t, days, day.loads);
				day.tallest = std::max(day.tallest, cell.Wanted());
				hours = cell.runs ? std::max(hours, day.Offset(minute) / 60 + 1) : 24;
				lane.push_back(cell);
			}
			std::ranges::sort(lane, {}, [&](const LineTimeCell &cell) { return day.Offset(cell.minute); });
			day.usual_gap[t] = UsualGap(day, lane);
		}
	}
	day.pages = PagesOf(std::min(hours, 24));
	return day;
}

std::string LineLoadText(uint64_t kilograms)
{
	return GetWeightTenthsString((kilograms + 50) / 100, true);
}

static std::string HourText(int hour)
{
	return fmt::format("{:02}", hour % 24);
}

std::string LinePageText(const LineDay &day, int page)
{
	const LinePage &shown = day.pages[page];
	const int from = day.start_hour + shown.first;
	return GetString(STR_LINE_PAGE, HourText(from), HourText(from + shown.hours));
}

static int TextWidth(std::string_view text, FontSize size = FontSize::Normal)
{
	return GetStringBoundingBox(text, size).width;
}

/** Height of an end's sign: a line of text in its frame. */
static int SignHeight()
{
	return GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.bevel.Vertical();
}

/** Height of the line of hours over the bars. */
static int AxisHeight()
{
	return GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.vsep_normal;
}

/** Space between two texts that belong to different departures. */
static int TextGap()
{
	return WidgetDimensions::scaled.hsep_normal * 2;
}

int LineBoard::Height()
{
	const int timetable = SignHeight() + LINE_PAGE_MAX_HOURS * LineListRowHeight();
	const int bar_room = ScaleGUITrad(18);
	const int lane = WidgetDimensions::scaled.vsep_normal * 2 + SignHeight() + GetCharacterHeight(FontSize::Small) + bar_room + GetCharacterHeight(FontSize::Normal);
	return std::max(timetable, AxisHeight() + 2 * lane) + WidgetDimensions::scaled.bevel.Vertical();
}

Rect LineBoard::Plot() const
{
	const Rect inner = this->area.Shrink(WidgetDimensions::scaled.bevel);
	return this->timetable ? inner : inner.Shrink(WidgetDimensions::scaled.hsep_normal, 0);
}

/** The part of the board end @p terminus has: in the bars view a band across under the hours, in the timetable a column. */
Rect LineBoard::Lane(uint8_t terminus) const
{
	const Rect plot = this->Plot();
	if (this->timetable) {
		const int gap = WidgetDimensions::scaled.hsep_normal;
		const int left = plot.left + terminus * (plot.Width() + gap) / this->day.termini;
		const int next = plot.left + (terminus + 1) * (plot.Width() + gap) / this->day.termini;
		return plot.WithX(left, next - gap - 1);
	}
	const int top = plot.top + AxisHeight();
	const int height = (plot.bottom + 1 - top) / this->day.termini;
	return plot.WithY(top + terminus * height, top + (terminus + 1) * height - 1);
}

/** @p line's end @p terminus on its sign. On a loop run both ways the ends are one stop, so each says its way round. */
std::string LineBoard::EndText(uint8_t terminus) const
{
	if (this->line.stops.empty()) return {};
	const std::string end = this->names.Of(this->line.TerminusStation(terminus));
	if (!this->line.RunsBothWays()) return end;
	const LineWayName way = LineWayNameOf(this->line, terminus);
	const std::string via = this->names.Of(way.via);
	switch (way.turn) {
		case LineTurn::Clockwise: return GetString(this->timetable ? STR_LINE_END_CLOCKWISE_SHORT : STR_LINE_END_CLOCKWISE, end, via);
		case LineTurn::Anticlockwise: return GetString(this->timetable ? STR_LINE_END_ANTICLOCKWISE_SHORT : STR_LINE_END_ANTICLOCKWISE, end, via);
		default: return GetString(STR_LINE_END_VIA, end, via);
	}
}

/** The sign of end @p terminus: as wide as its name over the bars, across the column in the timetable. */
Rect LineBoard::Sign(uint8_t terminus) const
{
	const Rect lane = this->Lane(terminus);
	if (this->timetable) return lane.WithHeight(SignHeight());
	const int width = TextWidth(this->EndText(terminus)) + WidgetDimensions::scaled.hsep_wide * 2;
	return lane.Shrink(0, WidgetDimensions::scaled.vsep_normal, 0, 0).WithHeight(SignHeight()).WithWidth(std::min(width, lane.Width()), _current_text_dir == TD_RTL);
}

/** Where @p offset minutes after the page's start stands over the bars. Time runs left to right in every language, as on the graphs. */
int LineBoard::MinuteX(int offset) const
{
	const Rect plot = this->Plot();
	return plot.left + offset * plot.Width() / (this->day.pages[this->page].hours * 60);
}

std::string LineBoard::NoteText(const LineTimeCell &cell) const
{
	if (!cell.carried.has_value()) return {};
	return this->day.loads ? LineLoadText(*cell.carried) : GetString(STR_JUST_COMMA, *cell.carried);
}

/** Whether [@p left, @p right] keeps @p gap from every span in @p taken. Adds it when it does. */
static bool TakeSpan(std::vector<std::pair<int, int>> &taken, int left, int right, int gap)
{
	if (std::ranges::any_of(taken, [&](const auto &span) { return left <= span.second + gap && right + gap >= span.first; })) return false;
	taken.emplace_back(left, right);
	return true;
}

/** Height of the small marks that stand on the floor of the bars. */
static int FootHeight()
{
	return ScaleGUITrad(2);
}

/** Width of the dash of a departure that stayed in. */
static int DashWidth()
{
	return ScaleGUITrad(5);
}

/** The departures of end @p terminus on this page, each a bar over its minute. */
std::vector<LineDayMark> LineBoard::BarMarks(uint8_t terminus) const
{
	const std::vector<LineTimeCell> &cells = this->day.lanes[terminus];
	const LinePage &shown = this->day.pages[this->page];
	const Rect plot = this->Plot();
	const Rect lane = this->Lane(terminus);
	const Rect sign = this->Sign(terminus);
	const int text_height = GetCharacterHeight(FontSize::Normal);
	const int small_height = GetCharacterHeight(FontSize::Small);
	const int floor = lane.bottom - text_height;
	const int room = floor - sign.bottom - small_height - WidgetDimensions::scaled.vsep_normal;
	const int widest_bar = ScaleGUITrad(10);
	const int bar_gap = ScaleGUITrad(2);
	const auto offset_of = [&](size_t i) { return this->day.Offset(cells[i].minute) - shown.first * 60; };

	std::vector<LineDayMark> marks;
	for (size_t i = 0; i < cells.size(); i++) {
		const LineTimeCell &cell = cells[i];
		if (this->day.PageOf(cell.minute) != this->page) continue;
		const int offset = offset_of(i);
		const int left = this->MinuteX(offset);
		/* As wide as the gap to the next one lets it be. The day's last one takes the gap before it. */
		int gap = INT_MAX;
		if (i + 1 < cells.size()) gap = this->MinuteX(offset_of(i + 1)) - left;
		else if (i > 0) gap = left - this->MinuteX(offset_of(i - 1));
		const int width = std::clamp(gap - std::min(bar_gap, gap / 3), 1, widest_bar);
		const int bar_left = std::min(left + bar_gap / 2, plot.right - width + 1);
		LineDayMark mark;
		mark.terminus = terminus;
		mark.first = i;
		mark.hit = lane.WithX(bar_left, bar_left + width - 1);
		const auto scaled = [&](uint64_t amount) { return std::max<int>(FootHeight(), static_cast<int>(amount * room / this->day.tallest)); };
		int top = floor;
		if (cell.carried.value_or(0) > 0) {
			top -= scaled(*cell.carried);
			mark.bar = Rect{bar_left, top, bar_left + width - 1, floor - 1};
		}
		if (cell.left_behind > 0) {
			const int cap_top = std::max(top - scaled(cell.left_behind), floor - room);
			mark.cap = Rect{bar_left, cap_top, bar_left + width - 1, top - 1};
			top = cap_top;
		}
		if (cell.carried.has_value()) {
			const int note_width = TextWidth(this->NoteText(cell), FontSize::Small);
			const int note_left = Clamp(bar_left + (width - note_width) / 2, plot.left, plot.right - note_width + 1);
			/* A number with no bar leaves the foot free for its tick or dash. */
			const int note_floor = std::min(top, floor - FootHeight());
			mark.note = Rect{note_left, note_floor - small_height, note_left + note_width - 1, note_floor - 1};
		}
		const int label_width = TextWidth("00");
		const int label_left = Clamp(bar_left + (width - label_width) / 2, plot.left, plot.right - label_width + 1);
		mark.label = Rect{label_left, floor + 1, label_left + label_width - 1, floor + text_height};
		const int middle = bar_left + (width - 1) / 2;
		if (cell.stayed_in) mark.dash = Rect{middle - DashWidth() / 2, floor - FootHeight(), middle - DashWidth() / 2 + DashWidth() - 1, floor - 1};
		/* On the floor, not under it, where the numbers of the minutes beside it stand. */
		if (cell.runs && cell.uncovered) mark.tick = Rect{middle - ScaleGUITrad(1), floor - FootHeight(), middle - ScaleGUITrad(1) + ScaleGUITrad(2) - 1, floor};
		marks.push_back(mark);
	}

	/* Minutes go to the quarters first, then wherever one still fits. */
	std::vector<std::pair<int, int>> taken;
	std::vector<bool> labelled(marks.size(), false);
	for (bool quarters : {true, false}) {
		for (size_t k = 0; k < marks.size(); k++) {
			if ((this->CellOf(marks[k]).minute % 15 == 0) != quarters) continue;
			labelled[k] = TakeSpan(taken, marks[k].label->left, marks[k].label->right, TextGap());
		}
	}
	/* What they carried goes over every bar while most have room for it, else only over the peaks. */
	std::vector<size_t> noted;
	for (size_t k = 0; k < marks.size(); k++) {
		if (marks[k].note.has_value()) noted.push_back(k);
	}
	std::ranges::stable_sort(noted, std::ranges::greater{}, [&](size_t k) { return this->CellOf(marks[k]).Wanted(); });
	const auto with_room = [&](int gap) {
		taken.clear();
		std::vector<size_t> roomy;
		for (size_t k : noted) {
			if (TakeSpan(taken, marks[k].note->left, marks[k].note->right, gap)) roomy.push_back(k);
		}
		return roomy;
	};
	std::vector<size_t> written = with_room(TextGap());
	if (written.size() * 4 < noted.size() * 3) written = with_room(ScaleGUITrad(97));
	for (size_t k : noted) {
		if (std::ranges::find(written, k) == written.end()) marks[k].note.reset();
	}
	const int reach = ScaleGUITrad(7);
	for (size_t k = 0; k < marks.size(); k++) {
		(labelled[k] ? marks[k].tick : marks[k].label).reset();
	}
	/* Each is clicked up to half way to its neighbours, 24 pixels across where they leave it that. */
	std::vector<std::pair<int, int>> bars;
	for (const LineDayMark &mark : marks) bars.emplace_back(mark.hit.left, mark.hit.right);
	for (size_t k = 0; k < marks.size(); k++) {
		const int middle = (bars[k].first + bars[k].second) / 2;
		const int from = k == 0 ? plot.left : (bars[k - 1].second + bars[k].first) / 2 + 1;
		const int to = k + 1 == marks.size() ? plot.right : (bars[k].second + bars[k + 1].first) / 2;
		marks[k].hit.left = std::max(from, std::min(middle - reach, bars[k].first));
		marks[k].hit.right = std::min(to, std::max(middle + reach, bars[k].second));
	}
	return marks;
}

/** Width of the column of hours at the left of the timetable. */
static int HourTextWidth()
{
	return TextWidth("00") + WidgetDimensions::scaled.hsep_wide;
}

/** The hour, the room for its pencil and a gap. */
static int HourColumnWidth()
{
	return HourTextWidth() + WidgetDimensions::scaled.hsep_normal + ByHandWidth() + WidgetDimensions::scaled.hsep_wide;
}

/** Row of the page's hour number @p hour in the timetable of end @p terminus. */
Rect LineBoard::HourRow(uint8_t terminus, int hour) const
{
	const Rect lane = this->Lane(terminus);
	const int top = lane.top + SignHeight();
	const int hours = this->day.pages[this->page].hours;
	const int room = lane.bottom + 1 - top;
	/* A short page keeps the rows of a usual one. */
	const int height = room / std::max(hours, LINE_PAGE_HOURS);
	return lane.WithY(top + hour * height, top + (hour + 1) * height - 1);
}

/**
 * Place the @p count departures from @p first on in one hour's @p row, each at its minute across it. One that would run
 * into the one before moves right, and at the row's end they move back left. What finds no room becomes "+N".
 */
void LineBoard::PlaceRow(std::vector<LineDayMark> &marks, uint8_t terminus, size_t first, size_t count, const Rect &row) const
{
	const std::vector<LineTimeCell> &cells = this->day.lanes[terminus];
	const int label_width = TextWidth("00");
	const int note_gap = WidgetDimensions::scaled.hsep_normal;
	const int gap = TextGap();
	const int left = row.left + HourColumnWidth();
	const int end = row.right + 1 - note_gap;
	const auto minute_x = [&](int minute) { return left + minute * (end - label_width - left) / 59; };
	const auto note_width = [&](const LineTimeCell &cell) {
		if (cell.stayed_in) return note_gap + DashWidth();
		return cell.carried.has_value() ? note_gap + TextWidth(this->NoteText(cell), FontSize::Small) : 0;
	};

	/* Notes stand by every minute where the usual gap has room for them, else by those that left people behind. */
	int widest_note = 0;
	for (const LineTimeCell &cell : cells) widest_note = std::max(widest_note, note_width(cell));
	const bool all_notes = minute_x(std::min(this->day.usual_gap[terminus], 59)) - left >= label_width + widest_note + gap || this->day.usual_gap[terminus] >= 60;
	std::vector<int> widths(count);
	const auto measure = [&](bool notes) {
		int total = -gap;
		for (size_t k = 0; k < count; k++) {
			const bool noted = notes || cells[first + k].left_behind > 0;
			widths[k] = label_width + (noted ? note_width(cells[first + k]) : 0);
			total += widths[k] + gap;
		}
		return total;
	};
	if (measure(all_notes) > end - left) measure(false);
	size_t shown = count;
	const auto room_for = [&](size_t many) {
		int total = -gap;
		for (size_t k = 0; k < many; k++) total += widths[k] + gap;
		if (many < count) total += gap + TextWidth(GetString(STR_LINE_DAY_MORE, count - many));
		return total <= end - left;
	};
	while (shown > 0 && !room_for(shown)) shown--;

	std::vector<int> at(shown);
	for (size_t k = 0; k < shown; k++) {
		at[k] = minute_x(cells[first + k].minute % 60);
		if (k > 0) at[k] = std::max(at[k], at[k - 1] + widths[k - 1] + gap);
	}
	const int more_width = shown < count ? TextWidth(GetString(STR_LINE_DAY_MORE, count - shown)) : 0;
	int limit = shown < count ? end - more_width - gap : end;
	for (size_t k = shown; k-- > 0;) {
		at[k] = std::min(at[k], limit - widths[k]);
		limit = at[k] - gap;
	}

	const Rect text = row.CentreToHeight(GetCharacterHeight(FontSize::Normal));
	/* Small type stands lower than the minute, so the two read apart. */
	const int small_top = text.bottom + 1 - GetCharacterHeight(FontSize::Small) + WidgetDimensions::scaled.bevel.top;
	const auto hit_of = [&](int from, int width) { return row.WithX(from - gap / 2, from + width - 1 + gap / 2); };
	for (size_t k = 0; k < shown; k++) {
		LineDayMark mark;
		mark.terminus = terminus;
		mark.first = first + k;
		mark.label = text.WithX(at[k], at[k] + label_width - 1);
		if (widths[k] > label_width) {
			const Rect beside = row.WithX(at[k] + label_width + note_gap, at[k] + widths[k] - 1);
			if (cells[first + k].stayed_in) {
				mark.dash = beside.CentreToHeight(WidgetDimensions::scaled.bevel.top);
			} else {
				mark.note = beside.WithY(small_top, small_top + GetCharacterHeight(FontSize::Small) - 1);
			}
		}
		/* A lone minute is narrower than a finger's width of mouse, so its box reaches right as far as the next one lets it. */
		const int next = k + 1 < shown ? at[k + 1] : shown < count ? end - more_width : end + gap;
		mark.hit = hit_of(at[k], std::min(std::max(widths[k], ScaleGUITrad(14) - gap), next - at[k] - gap));
		marks.push_back(mark);
	}
	if (shown == count) return;
	LineDayMark more;
	more.terminus = terminus;
	more.first = first + shown;
	more.count = count - shown;
	more.hidden = true;
	more.label = text.WithX(end - more_width, end - 1);
	more.hit = hit_of(end - more_width, more_width);
	marks.push_back(more);
}

std::vector<LineDayMark> LineBoard::TimetableMarks(uint8_t terminus) const
{
	const std::vector<LineTimeCell> &cells = this->day.lanes[terminus];
	const LinePage &shown = this->day.pages[this->page];
	const auto hour_of = [&](size_t i) { return this->day.Offset(cells[i].minute) / 60 - shown.first; };
	std::vector<LineDayMark> marks;
	for (size_t i = 0; i < cells.size();) {
		const int hour = hour_of(i);
		size_t next = i + 1;
		while (next < cells.size() && hour_of(next) == hour) next++;
		if (this->day.PageOf(cells[i].minute) == this->page) this->PlaceRow(marks, terminus, i, next - i, this->HourRow(terminus, hour));
		i = next;
	}
	return marks;
}

std::vector<LineDayMark> LineBoard::Marks() const
{
	std::vector<LineDayMark> marks;
	for (uint8_t t = 0; t < this->day.termini; t++) {
		const std::vector<LineDayMark> own = this->timetable ? this->TimetableMarks(t) : this->BarMarks(t);
		marks.insert(marks.end(), own.begin(), own.end());
	}
	return marks;
}

/** The hours of the page across the top of the bars, on grounds that alternate, the one it is now lit. */
void LineBoard::DrawBarGround() const
{
	const Rect plot = this->Plot();
	const LinePage &shown = this->day.pages[this->page];
	const uint16_t clock = LineMinuteOf(_state_ticks);
	const int now = this->day.Offset(clock) - shown.first * 60;
	const bool now_shown = this->day.running && this->day.PageOf(clock) == this->page;
	const Rect inside = this->area.Shrink(WidgetDimensions::scaled.bevel);
	const Colours company = _company_colours[this->line.GetOwner()];
	for (int i = 0; i < shown.hours; i++) {
		const Rect column = plot.WithX(this->MinuteX(i * 60), this->MinuteX((i + 1) * 60) - 1);
		const int hour = this->ClockHour(i);
		if (this->look.has_value()) {
			const LinePeriod period = this->look->hours[hour];
			const Rect ground = inside.WithX(i == 0 ? inside.left : column.left, i + 1 == shown.hours ? inside.right : column.right);
			FillExact(ground, LinePeriodColour(company, period));
			if (i > 0) FillExact(ground.WithWidth(1, false), LinePeriodColour(company, period, HOUR_RULE_LIFT));
		} else if (i % 2 == 0) {
			GfxFillRect(column, BOARD_BAND);
		}
		const Rect text = column.Shrink(WidgetDimensions::scaled.hsep_normal, 0, 0, 0);
		DrawString(text, HourText(hour), now_shown && now / 60 == i ? BOARD_WHITE : BOARD_MUTED, AlignmentH::ForceLeft);
		if (!this->look.has_value() || !HasBit(this->look->by_hand, hour)) continue;
		const int after_text = TextWidth(HourText(hour)) + WidgetDimensions::scaled.hsep_normal;
		DrawByHand(text.Indent(after_text, false).WithWidth(ByHandWidth(), false).WithHeight(AxisHeight()));
	}
	for (uint8_t t = 0; t < this->day.termini; t++) {
		const int floor = this->Lane(t).bottom - GetCharacterHeight(FontSize::Normal);
		GfxFillRect(plot.left, floor, plot.right, floor, BOARD_RULE);
	}
	if (!now_shown) return;
	const int x = this->MinuteX(now);
	GfxFillRect(x, plot.top + AxisHeight(), x + WidgetDimensions::scaled.bevel.left - 1, plot.bottom, GREY_SCALE(13));
}

void LineBoard::DrawTimetableGround() const
{
	const LinePage &shown = this->day.pages[this->page];
	const int now = this->day.running ? this->day.Offset(LineMinuteOf(_state_ticks)) / 60 - shown.first : -1;
	const Colours company = _company_colours[this->line.GetOwner()];
	for (uint8_t t = 0; t < this->day.termini; t++) {
		for (int i = 0; i < shown.hours; i++) {
			const Rect row = this->HourRow(t, i);
			const int clock_hour = this->ClockHour(i);
			const bool band = i % 2 == 0;
			if (this->look.has_value()) {
				FillExact(row, LinePeriodColour(company, this->look->hours[clock_hour], band ? TIMETABLE_BAND_LIFT : 0));
			} else if (band) {
				GfxFillRect(row, BOARD_BAND);
			}
			const Rect hour = row.WithWidth(HourTextWidth(), false);
			if (i == now) GfxFillRect(hour, GREY_SCALE(13));
			DrawString(hour.CentreToHeight(GetCharacterHeight(FontSize::Normal)), HourText(clock_hour), i == now ? BOARD_BLACK : BOARD_MUTED, AlignmentH::Centre);
			if (this->look.has_value() && HasBit(this->look->by_hand, clock_hour)) DrawByHand(row.Indent(HourTextWidth() + WidgetDimensions::scaled.hsep_normal, false).WithWidth(ByHandWidth(), false));
		}
	}
}

/** @p cell in words from the right end of @p r: its time, then what it carried that day and what is wrong with it. */
void LineBoard::DrawReadout(const Rect &r, const LineTimeCell &cell) const
{
	std::vector<std::pair<std::string, ExtendedTextColour>> words;
	words.emplace_back(LineClockText(cell.minute), BOARD_WHITE);
	if (cell.carried.has_value()) words.emplace_back(this->day.loads ? LineLoadText(*cell.carried) : GetString(STR_LINE_PICK_PEOPLE, *cell.carried), BOARD_WHITE);
	if (cell.stayed_in) words.emplace_back(GetString(STR_LINE_TIME_STAYED_IN), BOARD_WHITE);
	if (cell.left_behind > 0) words.emplace_back(GetString(STR_LINE_PICK_LEFT_BEHIND, cell.left_behind), BOARD_ORANGE);
	if (!cell.runs) words.emplace_back(GetString(STR_LINE_PICK_OUTSIDE), BOARD_TEXT);
	if (cell.runs && cell.uncovered) words.emplace_back(cell.no_drivers ? GetString(STR_LINE_PICK_NO_DRIVERS) : GetString(STR_LINE_PICK_NO_VEHICLE, LineNounText(LineNounOf(this->line), false)), BOARD_ORANGE);
	const bool rtl = _current_text_dir == TD_RTL;
	const int gap = WidgetDimensions::scaled.hsep_wide * 2;
	int total = -gap;
	for (const auto &[text, colour] : words) total += TextWidth(text) + gap;
	/* On the board's own ground, since over the timetable it stands on the sign's colour. */
	const Rect box = r.WithWidth(std::min(r.Width(), total + gap), !rtl);
	GfxFillRect(box, BOARD_GROUND);
	Rect text_rect = box.Shrink(gap / 2, 0).CentreToHeight(GetCharacterHeight(FontSize::Normal));
	for (const auto &[text, colour] : words) {
		if (text_rect.Width() <= 0) return;
		DrawString(text_rect, text, colour);
		text_rect = text_rect.Indent(TextWidth(text) + gap, rtl);
	}
}

/** The end's name on the line's colour, as on a station sign, with the picked departure at the other side. */
void LineBoard::DrawSign(uint8_t terminus, const LinePick &pick) const
{
	const Rect sign = this->Sign(terminus);
	const Colours colour = LineColour(this->line);
	const PixelColour fill = LinePixelColour(colour);
	DrawFrameRect(sign, colour, {});
	GfxFillRect(sign.Shrink(WidgetDimensions::scaled.bevel), fill);
	const Rect text = sign.Shrink(WidgetDimensions::scaled.hsep_wide, 0).CentreToHeight(GetCharacterHeight(FontSize::Normal));
	DrawString(text, this->EndText(terminus), GetContrastColour(fill));
	if (pick.terminus != terminus) return;
	if (this->adds_times) DrawRectOutline(sign, PC_WHITE, WidgetDimensions::scaled.bevel.left);
	const LineTimeCell *cell = this->day.Find(terminus, pick.minute);
	if (cell != nullptr) this->DrawReadout(this->Lane(terminus).WithY(sign.top, sign.bottom).Shrink(this->timetable ? WidgetDimensions::scaled.bevel : RectPadding::zero), *cell);
}

void LineBoard::DrawMark(const LineDayMark &mark, const LinePick &pick) const
{
	const LineTimeCell &cell = this->CellOf(mark);
	const std::span<const LineTimeCell> cells{this->day.lanes[mark.terminus].begin() + mark.first, mark.count};
	const bool picked = mark.terminus == pick.terminus && std::ranges::any_of(cells, [&](const LineTimeCell &c) { return c.minute == pick.minute; });
	const bool uncovered = std::ranges::any_of(cells, [](const LineTimeCell &c) { return c.uncovered && c.runs; });
	const Colours colour = LineColour(this->line);
	if (this->timetable && picked) GfxFillRect(mark.hit, BOARD_PICKED);
	if (mark.bar.has_value()) {
		GfxFillRect(*mark.bar, picked ? PC_WHITE : LinePixelColour(colour));
		/* A lighter edge, so a dark line colour still reads on the dark ground. */
		if (!picked && mark.bar->Width() > 2 * WidgetDimensions::scaled.bevel.left) DrawRectOutline(*mark.bar, GetColourGradient(colour, Shade::Lighter));
	}
	if (mark.cap.has_value()) GfxFillRect(*mark.cap, PC_ORANGE);
	ExtendedTextColour label_colour = uncovered ? BOARD_ORANGE : BOARD_TEXT;
	if (!uncovered && (!cell.runs || mark.hidden)) label_colour = BOARD_MUTED;
	if (picked && !uncovered) label_colour = BOARD_WHITE;
	if (mark.label.has_value()) {
		const std::string text = mark.hidden ? GetString(STR_LINE_DAY_MORE, mark.count) : fmt::format("{:02}", cell.minute % 60);
		/* One pixel of slack, since a text as wide as its box would lose its end to dots. */
		DrawString(mark.label->left, mark.label->right + 1, mark.label->top, text, label_colour, AlignmentH::ForceLeft);
	}
	if (mark.dash.has_value()) GfxFillRect(*mark.dash, GREY_SCALE(10));
	if (mark.tick.has_value()) GfxFillRect(*mark.tick, PC_ORANGE);
	if (!mark.note.has_value()) return;
	ExtendedTextColour note_colour = this->timetable ? BOARD_MUTED : BOARD_TEXT;
	if (picked) note_colour = BOARD_WHITE;
	if (this->timetable && cell.left_behind > 0) note_colour = BOARD_ORANGE;
	DrawString(mark.note->left, mark.note->right + 1, mark.note->top, this->NoteText(cell), note_colour, AlignmentH::ForceLeft, false, FontSize::Small);
}

void LineBoard::Draw(const LinePick &pick, const std::string &empty) const
{
	DrawFrameRect(this->area, Colours::Grey, {FrameFlag::Lowered, FrameFlag::Darkened});
	GfxFillRect(this->area.Shrink(WidgetDimensions::scaled.bevel), BOARD_GROUND);
	if (this->timetable) {
		this->DrawTimetableGround();
	} else {
		this->DrawBarGround();
	}
	if (this->line.stops.size() >= 2) {
		for (uint8_t t = 0; t < this->day.termini; t++) this->DrawSign(t, pick);
	}
	for (const LineDayMark &mark : this->Marks()) this->DrawMark(mark, pick);
	for (uint8_t t = 0; t < this->day.termini; t++) {
		if (!this->day.lanes[t].empty()) continue;
		const Rect room = this->timetable ? this->HourRow(t, (this->day.pages[this->page].hours - 1) / 2).Indent(HourColumnWidth(), false) : this->Lane(t);
		DrawString(room.CentreToHeight(GetCharacterHeight(FontSize::Normal)), empty, BOARD_TEXT, AlignmentH::Centre);
	}
}

std::optional<LinePick> LineBoard::PickAt(Point pt, const LinePick &pick) const
{
	if (this->line.stops.size() < 2) return std::nullopt;
	for (const LineDayMark &mark : this->Marks()) {
		if (!mark.hit.Contains(pt)) continue;
		const std::vector<LineTimeCell> &cells = this->day.lanes[mark.terminus];
		/* Every click on a "+N" goes one further through the ones it hides. */
		size_t chosen = mark.first;
		for (size_t i = mark.first; mark.hidden && pick.terminus == mark.terminus && i + 1 < mark.first + mark.count; i++) {
			if (cells[i].minute == pick.minute) chosen = i + 1;
		}
		return LinePick{mark.terminus, cells[chosen].minute};
	}
	for (uint8_t t = 0; t < this->day.termini; t++) {
		if (this->Lane(t).Contains(pt)) return LinePick{t, -1};
	}
	return std::nullopt;
}

int LineBoard::HourNear(Point pt) const
{
	const int hours = this->day.pages[this->page].hours;
	if (!this->timetable) {
		int hour = 0;
		while (hour + 1 < hours && pt.x >= this->MinuteX((hour + 1) * 60)) hour++;
		return hour;
	}
	const Rect first = this->HourRow(0, 0);
	return std::clamp((pt.y - first.top) / std::max(first.Height(), 1), 0, hours - 1);
}

std::optional<int> LineBoard::HourAt(Point pt) const
{
	if (!this->look.has_value() || !this->area.Contains(pt)) return std::nullopt;
	for (uint8_t t = 0; t < this->day.termini; t++) {
		if (this->Sign(t).Contains(pt)) return std::nullopt;
	}
	for (const LineDayMark &mark : this->Marks()) {
		if (mark.hit.Contains(pt)) return std::nullopt;
	}
	const int hour = this->HourNear(pt);
	if (!this->timetable) return hour;
	for (uint8_t t = 0; t < this->day.termini; t++) {
		if (this->HourRow(t, hour).Contains(pt)) return hour;
	}
	return std::nullopt;
}

std::optional<EncodedString> LineBoard::Tooltip(Point pt) const
{
	for (const LineDayMark &mark : this->Marks()) {
		if (!mark.hit.Contains(pt)) continue;
		if (mark.hidden) {
			std::string times;
			for (size_t i = mark.first; i < mark.first + mark.count; i++) times += (times.empty() ? "" : ", ") + LineClockText(this->day.lanes[mark.terminus][i].minute);
			return GetEncodedString(STR_LINE_DAY_HIDDEN_TOOLTIP, times);
		}
		const LineTimeCell &cell = this->CellOf(mark);
		const StringID last_day = this->day.last_day;
		const std::string record = cell.stayed_in ? GetString(STR_LINE_DAY_STAYED_IN, last_day)
				: !cell.carried.has_value() ? GetString(STR_LINE_DAY_NO_RECORD, last_day)
				: this->day.loads ? GetString(STR_LINE_DAY_LOADED, LineLoadText(*cell.carried), last_day)
				: cell.left_behind > 0 ? GetString(STR_LINE_DAY_BOARDED_LEFT, *cell.carried, last_day, cell.left_behind) : GetString(STR_LINE_DAY_BOARDED, *cell.carried, last_day);
		const std::string end = this->EndText(mark.terminus);
		const std::string clock = LineClockText(cell.minute);
		if (!cell.runs) return GetEncodedString(STR_LINE_DAY_TOOLTIP_WRONG, clock, end, record, GetString(STR_LINE_DAY_OUTSIDE));
		const std::string nobody = cell.no_drivers ? GetString(STR_LINE_DAY_NO_DRIVERS) : GetString(STR_LINE_DAY_NO_VEHICLE, LineNounText(LineNounOf(this->line), false));
		if (cell.uncovered) return GetEncodedString(STR_LINE_DAY_TOOLTIP_WRONG, clock, end, record, nobody);
		return GetEncodedString(STR_LINE_DAY_TOOLTIP, clock, end, record);
	}
	return std::nullopt;
}

/** What departure @p cell of @p day recorded. */
static std::string RecordText(const LineDay &day, const LineTimeCell &cell)
{
	if (cell.stayed_in) return "stayed in";
	if (!cell.carried.has_value()) return "-";
	return fmt::format("{} {} left {}", day.loads ? "load" : "riders", *cell.carried, cell.left_behind);
}

void PrintLineDay(LineBoard board, Point window)
{
	const LineDay &day = board.day;
	IConsolePrint(CC_INFO, "lineboard,{},page {} of {},area {} {} {} {}", board.timetable ? "timetable" : "bars", board.page, day.pages.size(),
			window.x + board.area.left, window.y + board.area.top, board.area.Width(), board.area.Height());
	std::array<size_t, 2> marked{};
	size_t overlaps = 0;
	for (board.page = 0; board.page < static_cast<int>(day.pages.size()); board.page++) {
		const std::vector<LineDayMark> marks = board.Marks();
		for (size_t k = 0; k < marks.size(); k++) {
			const LineDayMark &mark = marks[k];
			marked[mark.terminus] += mark.count;
			for (size_t j = 0; j < k; j++) {
				if (marks[j].hit.left <= mark.hit.right && mark.hit.left <= marks[j].hit.right && marks[j].hit.top <= mark.hit.bottom && mark.hit.top <= marks[j].hit.bottom) overlaps++;
			}
			for (size_t i = mark.first; i < mark.first + mark.count; i++) {
				const LineTimeCell &cell = day.lanes[mark.terminus][i];
				const std::string shown = mark.hidden ? fmt::format("in +{}", mark.count) : mark.label.has_value() ? "label" : "bar";
				IConsolePrint(CC_INFO, "linetime,page {},{},{},{},{},{},{},{},{},{}", board.page, mark.terminus, LineClockText(cell.minute), window.x + (mark.hit.left + mark.hit.right) / 2,
						window.y + (mark.hit.top + mark.hit.bottom) / 2, mark.hit.Width(), cell.runs ? "runs" : "outside", cell.uncovered ? "uncovered" : "covered", shown, RecordText(day, cell));
			}
		}
	}
	for (uint8_t t = 0; t < day.termini; t++) IConsolePrint(CC_INFO, "linelane,{},{},departures {},marked {}", t, board.EndText(t), day.lanes[t].size(), marked[t]);
	IConsolePrint(CC_INFO, "lineoverlaps,{}", overlaps);
}

Rect LinePageButton(const Rect &area, const LineDay &day, int page)
{
	const int count = static_cast<int>(day.pages.size());
	return area.WithX(area.left + page * area.Width() / count, area.left + (page + 1) * area.Width() / count - 1);
}

void DrawLinePager(const Rect &area, const Line &line, const LineDay &day, int page)
{
	const PixelColour colour = LinePixelColour(LineColour(line));
	const uint16_t now = LineMinuteOf(_state_ticks);
	const int thin = WidgetDimensions::scaled.bevel.left;
	const int label_width = TextWidth(GetString(STR_LINE_PAGE, "00", "00"));
	for (size_t i = 0; i < day.pages.size(); i++) {
		const LinePage &shown = day.pages[i];
		const Rect button = LinePageButton(area, day, static_cast<int>(i));
		const bool current = static_cast<int>(i) == page;
		DrawFrameRect(button, Colours::Grey, current ? FrameFlags{FrameFlag::Lowered} : FrameFlags{});
		const Rect inner = button.Shrink(WidgetDimensions::scaled.bevel);
		if (current) GfxFillRect(inner, BOARD_GROUND);
		const Rect label = inner.Shrink(WidgetDimensions::scaled.hsep_wide, 0).CentreToHeight(GetCharacterHeight(FontSize::Normal));
		DrawString(label, LinePageText(day, static_cast<int>(i)), current ? BOARD_WHITE : ExtendedTextColour{TextColour::Black}, AlignmentH::ForceLeft);

		const Rect chart = inner.Shrink(WidgetDimensions::scaled.hsep_wide * 2 + label_width, WidgetDimensions::scaled.bevel.top, WidgetDimensions::scaled.hsep_wide, WidgetDimensions::scaled.bevel.bottom);
		if (chart.Width() < shown.hours) continue;
		const auto x_of = [&](int offset) { return chart.left + (offset - shown.first * 60) * (chart.Width() - 3 * thin) / (shown.hours * 60); };
		const auto on_page = [&](uint16_t minute) { return day.PageOf(minute) == static_cast<int>(i); };
		const auto height_of = [&](uint64_t amount) { return static_cast<int>(amount * (chart.Height() - 1) / day.tallest); };
		/* Orange goes on last, since the two ends share the pixels and it is what the pager must not hide. */
		for (bool trouble : {false, true}) {
			for (uint8_t t = 0; t < day.termini; t++) {
				for (const LineTimeCell &cell : day.lanes[t]) {
					if (!on_page(cell.minute)) continue;
					const int left = x_of(day.Offset(cell.minute)) + t * thin;
					const int top = chart.bottom + 1 - height_of(cell.carried.value_or(0));
					if (!trouble) {
						if (cell.carried.value_or(0) > 0) GfxFillRect(left, std::min(top, chart.bottom), left + thin - 1, chart.bottom, colour);
						continue;
					}
					if (cell.left_behind > 0) GfxFillRect(left, std::max(chart.top, std::min(chart.bottom + 1 - height_of(cell.Wanted()), top - 2 * thin)), left + thin - 1, top - 1, PC_ORANGE);
					if (cell.uncovered && cell.runs) GfxFillRect(left, chart.bottom + 1 - 2 * thin, left + thin - 1, chart.bottom, PC_ORANGE);
				}
			}
		}
		if (day.running && on_page(now)) GfxFillRect(x_of(day.Offset(now)), inner.top, x_of(day.Offset(now)) + thin - 1, inner.bottom, PC_WHITE);
	}
}
