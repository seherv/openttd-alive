/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_view.cpp The person window a click on a walking figure opens: a live picture, the trip and the facts (docs/ui/people-follow.md).
 * It only reads game state, so every client shows the same.
 */

#include "../stdafx.h"
#include "peep_view.h"
#include "peep_car.h"
#include "peep_crewboat.h"
#include "peep_internal.h"
#include "peep_line.h"
#include "peep_line_badge.h"
#include "peep_names.h"
#include "peep_route.h"
#include "peep_route_map.h"
#include "peep_text.h"
#include "peep_walker.h"
#include "peep_world.h"
#include "../company_base.h"
#include "../console_func.h"
#include "../gfx_func.h"
#include "../gui.h"
#include "../landscape.h"
#include "../palette_func.h"
#include "../station_base.h"
#include "../strings_func.h"
#include "../town.h"
#include "../vehicle_base.h"
#include "../viewport_func.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../zoom_func.h"
#include "../timer/timer.h"
#include "../timer/timer_window.h"
#include "../widgets/peep_widget.h"
#include "../table/sprites.h"
#include "../table/strings.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <iterator>
#include <optional>
#include <span>
#include <string_view>

#include "../safeguards.h"

/** One fact of the window: its label, its text, and the names in it that are links, in the order the text names them. */
struct PeepRow {
	StringID label;
	std::string value;
	std::vector<PeepLink> links;
};

/** The building at @p tile and its town for a row's text. Adds the links it holds to @p links. */
static std::string PlaceInto(TileIndex tile, std::vector<PeepLink> &links)
{
	PeepText place = PeepPlaceText(tile);
	std::ranges::move(place.links, std::back_inserter(links));
	return std::move(place.value);
}

static PeepRow HomeRow(const Peep &peep)
{
	PeepRow row{STR_PEEP_VIEW_HOME, {}, {}};
	row.value = peep.home != INVALID_TILE ? PlaceInto(peep.home, row.links) : GetString(STR_PEEP_VIEW_HOME_GONE);
	return row;
}

/** The workplace @p place with when roster worker @p index works now or next, since its hours change from day to day. */
static std::string RosterWorkText(uint32_t index, const std::string &place)
{
	const std::optional<PeepDutyTime> duty = PeepDutyNowOrNext(index);
	if (!duty.has_value()) return place;
	return GetString(STR_PEEP_VIEW_WORKS_HOURS, place, PeepClockText(duty->start), PeepClockText(duty->end));
}

/** The Works row, which names a kid's school instead, a student's university, and says a retiree is retired. */
static PeepRow WorksRow(uint32_t index, const Peep &peep)
{
	if (peep.Age() == PeepAge::Kid) {
		PeepRow row{STR_PEEP_VIEW_SCHOOL, {}, {}};
		const TileIndex school = PeepSchoolFor(peep);
		row.value = school != INVALID_TILE ? PlaceInto(school, row.links) : GetString(STR_PEEP_VIEW_SCHOOL_NONE);
		return row;
	}
	PeepRow row{STR_PEEP_VIEW_WORKS, {}, {}};
	if (peep.Age() == PeepAge::Student) {
		const TileIndex university = PeepUniversityFor(peep);
		row.value = university != INVALID_TILE ? GetString(STR_PEEP_VIEW_WORKS_STUDIES, PlaceInto(university, row.links)) : GetString(STR_PEEP_VIEW_WORKS_STUDIES_ELSEWHERE);
		return row;
	}
	if (peep.Age() == PeepAge::Retired) {
		row.value = GetString(STR_PEEP_VIEW_WORKS_RETIRED);
		return row;
	}
	if (peep.work == INVALID_TILE) {
		row.value = GetString(peep.seeks_work ? STR_PEEP_VIEW_WORKS_SEEKING : STR_PEEP_VIEW_WORKS_NONE);
		return row;
	}
	const std::string place = PlaceInto(peep.work, row.links);
	if (IsPeepRosterWorker(peep)) {
		row.value = RosterWorkText(index, place);
		return row;
	}
	/* Platform crew stay aboard for days on end, so they have no shift. */
	if (PeepPlatformDutyOf(index).has_value()) {
		row.value = place;
		return row;
	}
	row.value = GetString(peep.night_shift ? STR_PEEP_VIEW_WORKS_NIGHT : STR_PEEP_VIEW_WORKS_DAY, place);
	return row;
}

static PeepRow MoodRow(uint32_t index, const Peep &peep)
{
	PeepRow row{STR_PEEP_VIEW_MOOD, {}, {}};
	const StringID word = PeepMoodWord(peep.happiness);
	if (peep.stranded_days > 0) {
		const auto stranding = _peep_world.strandings.find(index);
		const Owner company = stranding != _peep_world.strandings.end() ? stranding->second.company : peep.last_carrier;
		if (Company::IsValidID(company)) {
			row.value = GetString(STR_PEEP_VIEW_MOOD_STRANDED, word, peep.stranded_days, company);
			return row;
		}
	}
	if (peep.skipped_days > 0) {
		const StringID skipped = AttendsClass(peep) ? (peep.Age() == PeepAge::Kid ? STR_PEEP_VIEW_MOOD_SKIPPED_SCHOOL : STR_PEEP_VIEW_MOOD_SKIPPED_CLASS) : STR_PEEP_VIEW_MOOD_SKIPPED;
		row.value = GetString(skipped, word, peep.skipped_days);
		return row;
	}
	row.value = GetString(word);
	return row;
}

static PeepRow FamilyRow(uint32_t index, const Peep &peep)
{
	PeepRow row{STR_PEEP_VIEW_FAMILY, {}, {}};
	if (!Town::IsValidID(peep.family)) {
		row.value = GetString(STR_PEEP_VIEW_FAMILY_NONE);
		return row;
	}
	row.links.push_back(PeepTownLink(peep.family));
	const auto stay = _peep_world.stays.find(index);
	if (stay != _peep_world.stays.end() && stay->second.with_family) {
		/* A stay counts its nights from checking in, though a summer holiday books them before. */
		const uint8_t nights = stay->second.nights;
		row.value = stay->second.bed == INVALID_TILE ? GetString(STR_PEEP_VIEW_FAMILY_GOING, peep.family) : GetString(STR_PEEP_VIEW_FAMILY_STAYING, peep.family, nights);
	} else if (peep.family_visit && (peep.state == PeepState::Visiting || peep.state == PeepState::Away)) {
		row.value = GetString(STR_PEEP_VIEW_FAMILY_VISITING, peep.family);
	} else {
		row.value = GetString(STR_PEEP_VIEW_FAMILY_TOWN, peep.family);
	}
	return row;
}

static constexpr std::array PEEP_ROW_LABELS{STR_PEEP_VIEW_HOME, STR_PEEP_VIEW_WORKS, STR_PEEP_VIEW_SCHOOL, STR_PEEP_VIEW_MOOD, STR_PEEP_VIEW_FAMILY};
static constexpr int PEEP_FACT_ROWS = 4;
/** Rows kept for the trip, enough for a walk, two rides and a walk, so the window never changes size. */
static constexpr int PEEP_STEP_ROWS = 4;
static constexpr int PEEP_PICTURE_WIDTH = 300;
static constexpr int PEEP_PICTURE_HEIGHT = 112;

/** Whether @p index names a peep that lives. */
static bool IsLivePeep(uint32_t index)
{
	return index < _peep_world.peeps.size() && _peep_world.peeps[index].state != PeepState::Free;
}

/** Real milliseconds between lookups of a rider's vehicle, so the picture finds it soon after boarding at any game speed without a scan every tick. */
static constexpr uint FOLLOW_HOLDER_MS = 150;

static int StepRowHeight()
{
	const LineBadge any{"0", Colours::Grey, true};
	return std::max<int>(LineBadgeSize(any).height, GetCharacterHeight(FontSize::Normal)) + ScaleGUITrad(2);
}

/** Where peep @p index stands at work. A fish farm's crew count as at its shore base all day, so while they are out it is the pens. */
static TileIndex WorkSpotTile(uint32_t index, const Peep &peep)
{
	const std::optional<PeepSeaCrew> crew = PeepSeaCrewOf(index);
	const bool at_site = crew.has_value() && (crew->stage == PeepSeaStage::AtSea || crew->stage == PeepSeaStage::WaitsHome);
	if (at_site && crew->site != INVALID_TILE) return crew->site;
	return peep.place != INVALID_TILE ? peep.place : peep.work;
}

/** One peep's life at a glance, opened by clicking its figure. */
struct PeepWindow : Window {
private:
	/** A drawn name or step that scrolls the main view when clicked. */
	struct LinkArea {
		Rect area;
		PeepLinkTarget target;
	};

	uint32_t peep;
	std::string name;
	PeepTripPlan plan;
	PeepText heading;
	std::vector<PeepStepText> steps;
	std::vector<PeepRow> facts;
	int label_width = 0;
	bool show_route = true;
	bool following = false;
	std::optional<Point> followed_to; ///< The main view's scroll destination this window last set, to tell a scroll by the player.
	ZoomLevel followed_zoom = ZoomLevel::Normal;
	uint holder_ms = 0;
	/** The links as drawn, by widget, rebuilt with each draw of it. */
	mutable std::vector<LinkArea> heading_links;
	mutable std::vector<LinkArea> fact_links;
	mutable std::vector<std::pair<Rect, LineID>> badge_links;

	void Rebuild()
	{
		const Peep &record = _peep_world.peeps[this->peep];
		this->plan = PlanPeepTrip(this->peep, this->plan.holder);
		this->heading = PeepTripHeading(this->peep, this->plan);
		this->steps.clear();
		for (size_t i = 0; i < this->plan.steps.size(); i++) this->steps.push_back(DescribePeepStep(this->peep, this->plan, i));
		this->facts = {HomeRow(record), WorksRow(this->peep, record), MoodRow(this->peep, record), FamilyRow(this->peep, record)};
		for (const WidgetID widget : {WID_PV_TRIP, WID_PV_STEPS, WID_PV_INFO}) this->SetWidgetDirty(widget);
	}

	/** How many steps get a row. When not all do, the last row tells how many more there are. */
	int ShownSteps() const
	{
		const int count = static_cast<int>(this->steps.size());
		return count <= PEEP_STEP_ROWS ? count : PEEP_STEP_ROWS - 1;
	}

	/** Where the peep is in the world: its vehicle, its figure, else the place it stands. */
	std::optional<WalkerSpot> Spot() const
	{
		if (const Vehicle *v = Vehicle::GetIfValid(this->plan.holder.vehicle); v != nullptr && v->IsPrimaryVehicle()) {
			const Vehicle *front = v->GetMovingFront();
			return WalkerSpot{front->x_pos, front->y_pos, front->z_pos};
		}
		if (const std::optional<WalkerSpot> spot = WalkerSpotOf(this->peep); spot.has_value()) return spot;
		const Peep &record = _peep_world.peeps[this->peep];
		TileIndex tile = INVALID_TILE;
		switch (record.state) {
			case PeepState::Home: tile = record.home; break;
			case PeepState::Riding:
				if (const Station *st = Station::GetIfValid(this->plan.holder.station); st != nullptr) tile = st->xy;
				break;
			case PeepState::Driven: tile = record.target; break;
			case PeepState::InCar:
				if (const PeepCar *car = FindPeepCar(this->peep); car != nullptr) tile = car->kerb;
				break;
			case PeepState::Away:
				/* A guest staying with family has no bed of the town's, so the view goes to the family's town. */
				tile = GuestBed(this->peep);
				if (tile == INVALID_TILE && Town::IsValidID(record.family)) tile = Town::Get(record.family)->xy;
				break;
			case PeepState::AtWork: tile = WorkSpotTile(this->peep, record); break;
			default: tile = record.place; break;
		}
		if (tile == INVALID_TILE || tile >= Map::Size()) return std::nullopt;
		const int x = TileX(tile) * TILE_SIZE + TILE_SIZE / 2;
		const int y = TileY(tile) * TILE_SIZE + TILE_SIZE / 2;
		return WalkerSpot{x, y, GetSlopePixelZ(x, y)};
	}

	/** Keep the main view on the peep at @p spot. End the follow once the player scrolls it elsewhere. */
	void StepFollow(const WalkerSpot &spot)
	{
		Window *main = GetMainWindow();
		if (main == nullptr || main->viewport == nullptr) return;
		ViewportData &vp = *main->viewport;
		if (this->followed_to.has_value() && vp.zoom == this->followed_zoom && (vp.dest_scrollpos_x != this->followed_to->x || vp.dest_scrollpos_y != this->followed_to->y)) {
			this->SetFollow(false);
			return;
		}
		ScrollWindowTo(spot.x, spot.y, spot.z, main, true);
		/* The viewport clamps its destination to the map before scrolling, so compare against the clamped one. */
		Point followed_to{vp.dest_scrollpos_x, vp.dest_scrollpos_y};
		ClampViewportToMap(&vp, &followed_to.x, &followed_to.y);
		this->followed_to = followed_to;
		this->followed_zoom = vp.zoom;
	}

	/** Keep the picture, and the main view while it follows, on the peep. */
	void StepViews()
	{
		const std::optional<WalkerSpot> spot = this->Spot();
		if (!spot.has_value()) return;
		if (this->viewport != nullptr && !this->IsShaded()) ScrollWindowTo(spot->x, spot->y, spot->z, this, true);
		if (this->following) this->StepFollow(*spot);
	}

public:
	PeepWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc), peep(static_cast<uint32_t>(window_number))
	{
		this->name = PeepName(this->peep);
		this->InitNested(window_number);
		this->GetWidget<NWidgetViewport>(WID_PV_VIEW)->InitializeViewport(this, 0, ScaleZoomGUI(ZoomLevel::In2x));
		this->flags.Set(WindowFlag::DisableVpScroll);
		this->SetWidgetLoweredState(WID_PV_ROUTE, this->show_route);
		this->Rebuild();
		this->StepViews();
	}

	void Close(int data = 0) override
	{
		this->SetFollow(false);
		this->Window::Close(data);
	}

	bool IsFollowing() const { return this->following; }

	PeepRouteView RouteView() const { return {&this->plan, this->Spot(), this->show_route, this->viewport}; }

	const PeepHolder &Holder() const { return this->plan.holder; }

	/** Start or end the main view following this peep. Only one window follows at a time. */
	void SetFollow(bool follow)
	{
		if (follow == this->following) return;
		this->following = follow;
		this->followed_to.reset();
		this->SetWidgetLoweredState(WID_PV_FOLLOW, follow);
		this->SetWidgetDirty(WID_PV_FOLLOW);
		if (!follow) return;
		for (Window *w : Window::Iterate()) {
			if (w != this && w->window_class == WindowClass::PeepView) static_cast<PeepWindow *>(w)->SetFollow(false);
		}
		this->StepViews();
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_PV_CAPTION) return GetString(STR_PEEP_VIEW_CAPTION, this->name);
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_PV_TRIP:
				size.height = std::max<uint>(size.height, GetCharacterHeight(FontSize::Normal) + padding.height);
				break;

			case WID_PV_STEPS:
				size.height = PEEP_STEP_ROWS * StepRowHeight() + WidgetDimensions::scaled.framerect.Vertical();
				break;

			case WID_PV_INFO: {
				const std::string clock = GetString(STR_JUST_RAW_STRING, "00:00");
				this->label_width = std::max(GetStringBoundingBox(clock).width, GetStringBoundingBox(STR_PEEP_VIEW_STEP_THEN).width);
				for (const StringID label : PEEP_ROW_LABELS) this->label_width = std::max<int>(this->label_width, GetStringBoundingBox(label).width);
				size.height = PEEP_FACT_ROWS * GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.framerect.Vertical();
				break;
			}
		}
	}

	/** Draw @p text on @p line in pieces, its links in their own colour, and keep where each was drawn for a click. */
	static void DrawLinked(const Rect &line, std::string_view text, std::span<const PeepLink> links, std::vector<LinkArea> &areas)
	{
		const bool rtl = _current_text_dir == TD_RTL;
		int offset = 0;
		const auto piece = [&](std::string_view part, TextColour colour, const PeepLink *link) {
			if (part.empty() || offset >= line.Width()) return;
			const int width = GetStringBoundingBox(part).width;
			const Rect area = line.Indent(offset, rtl).WithWidth(std::min(width, line.Width() - offset), rtl);
			DrawString(area, part, colour);
			if (link != nullptr) areas.push_back({area, link->target});
			offset += width;
		};
		size_t cursor = 0;
		for (const PeepLink &link : links) {
			const size_t at = text.find(link.text, cursor);
			if (at == std::string::npos || link.text.empty()) continue;
			piece(text.substr(cursor, at - cursor), TextColour::Black, nullptr);
			piece(link.text, TextColour::Orange, &link);
			cursor = at + link.text.size();
		}
		piece(text.substr(cursor), TextColour::Black, nullptr);
	}

	void DrawFacts(const Rect &r) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		this->fact_links.clear();
		Rect line = r.Shrink(WidgetDimensions::scaled.framerect).WithHeight(GetCharacterHeight(FontSize::Normal));
		for (const PeepRow &row : this->facts) {
			DrawString(line.WithWidth(this->label_width, rtl), row.label, TextColour::Grey);
			DrawLinked(line.Indent(this->label_width + WidgetDimensions::scaled.hsep_wide, rtl), row.value, row.links, this->fact_links);
			line = line.Translate(0, line.Height());
		}
	}

	/** Row @p index of the steps, over their whole width. */
	static Rect StepRow(const Rect &r, int index)
	{
		const int height = StepRowHeight();
		return r.Shrink(WidgetDimensions::scaled.bevel.left, WidgetDimensions::scaled.framerect.top, WidgetDimensions::scaled.bevel.right, 0).WithHeight(height).Translate(0, index * height);
	}

	void DrawStep(const Rect &row, const PeepStepText &step, LineID line, bool now) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		if (now) GfxFillRect(row, GetColourGradient(Colours::Brown, Shade::Lighter));
		const TextColour colour = now ? TextColour::White : TextColour::Black;
		const int side = WidgetDimensions::scaled.framerect.left - WidgetDimensions::scaled.bevel.left;
		const Rect content = row.Shrink(side, 0, side, 0);
		const Rect text_line = content.CentreToHeight(GetCharacterHeight(FontSize::Normal));
		DrawString(text_line.WithWidth(this->label_width, rtl), step.when, colour);

		Rect rest = text_line.Indent(this->label_width + WidgetDimensions::scaled.hsep_wide, rtl);
		if (step.badge.has_value()) {
			const Dimension size = LineBadgeSize(*step.badge);
			const Rect badge = content.Indent(this->label_width + WidgetDimensions::scaled.hsep_wide, rtl).WithWidth(size.width, rtl).CentreToHeight(size.height);
			DrawLineBadge(badge, *step.badge);
			this->badge_links.emplace_back(badge, line);
			rest = rest.Indent(size.width + WidgetDimensions::scaled.hsep_normal * 2, rtl);
		}
		const int note_width = step.note.empty() ? 0 : GetStringBoundingBox(step.note).width;
		DrawString(rest.WithWidth(note_width, !rtl), step.note, colour, AlignmentH::End);
		DrawString(rest.Indent(note_width + WidgetDimensions::scaled.hsep_wide, !rtl), step.text, colour);
	}

	void DrawSteps(const Rect &r) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		this->badge_links.clear();
		const auto plain = [&](int row, const std::string &text) {
			const Rect content = r.Shrink(WidgetDimensions::scaled.framerect);
			const Rect line = StepRow(content, row).CentreToHeight(GetCharacterHeight(FontSize::Normal));
			const Rect in_column{content.left, line.top, content.right, line.bottom};
			DrawString(in_column.Indent(this->label_width + WidgetDimensions::scaled.hsep_wide, rtl), text, TextColour::Black);
		};
		if (this->steps.empty()) {
			plain(0, GetString(PeepNoStepsString(this->peep, this->plan)));
			return;
		}
		const int shown = this->ShownSteps();
		for (int i = 0; i < shown; i++) this->DrawStep(StepRow(r, i), this->steps[i], this->plan.steps[i].line, this->plan.underway && i == 0);
		const size_t more = this->steps.size() - shown;
		if (more > 0) plain(shown, GetString(STR_PEEP_VIEW_STEP_MORE, more));
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		switch (widget) {
			case WID_PV_TRIP:
				this->heading_links.clear();
				DrawLinked(r.CentreToHeight(GetCharacterHeight(FontSize::Normal)), this->heading.value, this->heading.links, this->heading_links);
				break;

			case WID_PV_STEPS: this->DrawSteps(r); break;
			case WID_PV_INFO: this->DrawFacts(r); break;
		}
	}

	/** Scroll the main view to @p tile, or open a viewport on it with Ctrl. */
	static void LookAt(TileIndex tile)
	{
		if (tile == INVALID_TILE || tile >= Map::Size()) return;
		if (_ctrl_pressed) {
			ShowExtraViewportWindow(tile);
		} else {
			ScrollMainWindowToTile(tile);
		}
	}

	static void LookAt(const PeepLinkTarget &target)
	{
		TileIndex tile = INVALID_TILE;
		if (const StationID *station = std::get_if<StationID>(&target); station != nullptr && Station::IsValidID(*station)) tile = Station::Get(*station)->xy;
		if (const TownID *town = std::get_if<TownID>(&target); town != nullptr && Town::IsValidID(*town)) tile = Town::Get(*town)->xy;
		if (const TileIndex *place = std::get_if<TileIndex>(&target); place != nullptr) tile = *place;
		LookAt(tile);
	}

	void ClickStep(Point pt) const
	{
		for (const auto &[area, line] : this->badge_links) {
			if (!area.Contains(pt) || !Line::IsValidID(line)) continue;
			ShowLineWindow(line);
			return;
		}
		const Rect r = this->GetWidget<NWidgetBase>(WID_PV_STEPS)->GetCurrentRect();
		for (int i = 0; i < this->ShownSteps(); i++) {
			if (StepRow(r, i).Contains(pt)) LookAt(this->plan.steps[i].to);
		}
	}

	void OnClick(Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_PV_FOLLOW: this->SetFollow(!this->following); break;

			case WID_PV_ROUTE:
				this->show_route = !this->show_route;
				this->SetWidgetLoweredState(WID_PV_ROUTE, this->show_route);
				this->SetWidgetDirty(WID_PV_ROUTE);
				break;

			case WID_PV_STEPS: this->ClickStep(pt); break;

			case WID_PV_TRIP:
			case WID_PV_INFO:
				for (const LinkArea &link : widget == WID_PV_TRIP ? this->heading_links : this->fact_links) {
					if (!link.area.Contains(pt)) continue;
					LookAt(link.target);
					return;
				}
				break;
		}
	}

	void OnResize() override
	{
		if (NWidgetViewport *picture = this->GetWidget<NWidgetViewport>(WID_PV_VIEW); picture != nullptr) picture->UpdateViewportCoordinates(this);
	}

	void OnRealtimeTick(uint delta_ms) override
	{
		this->holder_ms += delta_ms;
		if (this->holder_ms >= FOLLOW_HOLDER_MS) {
			this->holder_ms = 0;
			const PeepHolder holder = FindPeepHolder(this->peep, this->plan.holder);
			/* Boarding and getting off change the steps too, so they need not wait for the next whole look. */
			if (holder != this->plan.holder) this->Rebuild();
		}
		this->StepViews();
	}

	const IntervalTimer<TimerWindow> rebuild_interval = {TimeType::Milliseconds(1000), [this](auto) {
		this->Rebuild();
	}};

	/** Print the rows, the follow state and where its buttons are on screen, for the test console. */
	void Print() const
	{
		const Window *main = GetMainWindow();
		const Viewport *vp = main->viewport;
		const Point centre = {vp->virtual_left + vp->virtual_width / 2, vp->virtual_top + vp->virtual_height / 2};
		const std::optional<WalkerSpot> spot = this->Spot();
		const Point at = spot.has_value() ? RemapCoords(spot->x, spot->y, spot->z) : Point{0, 0};
		const auto start = std::chrono::steady_clock::now();
		PlanPeepTrip(this->peep, this->plan.holder);
		const auto plan_us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
		IConsolePrint(CC_INFO, "peepwindow,{},{},following={},vehicle={},station={},view_off={},{},plan {} us", this->peep, this->name, this->following ? 1 : 0,
				this->plan.holder.vehicle.base(), this->plan.holder.station.base(), at.x - centre.x, at.y - centre.y, plan_us);
		IConsolePrint(CC_INFO, "peeptrip,{}", this->heading.value);
		for (const PeepStepText &step : this->steps) {
			IConsolePrint(CC_INFO, "peepstep,{},{},{},{}", step.when, step.badge.has_value() ? step.badge->text : std::string{}, step.text, step.note);
		}
		if (this->steps.empty()) IConsolePrint(CC_INFO, "peepnosteps,{}", GetString(PeepNoStepsString(this->peep, this->plan)));
		for (const PeepRow &row : this->facts) IConsolePrint(CC_INFO, "peeprow,{},{}", GetString(row.label), row.value);
		for (const auto &[key, widget] : {std::pair{"peepfollow", WID_PV_FOLLOW}, std::pair{"peeproute", WID_PV_ROUTE}}) {
			const NWidgetBase *button = this->GetWidget<NWidgetBase>(widget);
			IConsolePrint(CC_INFO, "{},{},{}", key, this->left + button->pos_x + button->current_x / 2, this->top + button->pos_y + button->current_y / 2);
		}
	}
};

PeepHolder ShownPeepHolder(uint32_t index)
{
	const Window *w = FindWindowById(WindowClass::PeepView, index);
	return w != nullptr ? static_cast<const PeepWindow *>(w)->Holder() : PeepHolder{};
}

std::vector<PeepRouteView> OpenPeepRouteViews()
{
	std::vector<PeepRouteView> views;
	for (const Window *w : Window::Iterate()) {
		if (w->window_class != WindowClass::PeepView) continue;
		views.push_back(static_cast<const PeepWindow *>(w)->RouteView());
	}
	return views;
}

static constexpr std::initializer_list<NWidgetPart> _nested_peep_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_PV_CAPTION),
		NWidget(WWT_IMGBTN, Colours::Brown, WID_PV_FOLLOW), SetAspect(WidgetDimensions::ASPECT_LOCATION), SetSpriteTip(SPR_GOTO_LOCATION, STR_PEEP_VIEW_FOLLOW_TOOLTIP),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown),
		NWidget(WWT_INSET, Colours::Brown), SetPadding(1),
			NWidget(NWID_VIEWPORT, Colours::Invalid, WID_PV_VIEW), SetMinimalSize(PEEP_PICTURE_WIDTH, PEEP_PICTURE_HEIGHT), SetFill(1, 1), SetResize(1, 1), SetPadding(1),
		EndContainer(),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown),
		NWidget(NWID_VERTICAL),
			NWidget(NWID_HORIZONTAL),
				NWidget(WWT_EMPTY, Colours::Invalid, WID_PV_TRIP), SetFill(1, 1), SetResize(1, 0), SetPadding(WidgetDimensions::unscaled.framerect),
				NWidget(WWT_TEXTBTN, Colours::Brown, WID_PV_ROUTE), SetStringTip(STR_PEEP_VIEW_ROUTE, STR_PEEP_VIEW_ROUTE_TOOLTIP),
			EndContainer(),
			NWidget(WWT_EMPTY, Colours::Invalid, WID_PV_STEPS), SetFill(1, 0), SetResize(1, 0), SetToolTip(STR_PEEP_VIEW_STEPS_TOOLTIP),
		EndContainer(),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_EMPTY, Colours::Invalid, WID_PV_INFO), SetFill(1, 0), SetResize(1, 0),
			NWidget(NWID_VERTICAL),
				NWidget(NWID_SPACER), SetFill(0, 1),
				NWidget(WWT_RESIZEBOX, Colours::Brown), SetResizeWidgetTypeTip(ResizeWidgetType::HideBevel, STR_TOOLTIP_RESIZE),
			EndContainer(),
		EndContainer(),
	EndContainer(),
};

static WindowDesc _peep_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "view_peep", 0, 0,
	WindowClass::PeepView, WindowClass::None,
	{},
	_nested_peep_widgets
);

void ShowPeepWindow(uint32_t index)
{
	if (!IsLivePeep(index)) return;
	AllocateWindowDescFront<PeepWindow>(_peep_desc, static_cast<WindowNumber>(index));
}

void PrintPeepWindowInfo()
{
	bool any = false;
	for (const Window *w : Window::Iterate()) {
		if (w->window_class != WindowClass::PeepView) continue;
		static_cast<const PeepWindow *>(w)->Print();
		any = true;
	}
	if (!any) IConsolePrint(CC_WARNING, "No peep window is open.");
}

bool ClickPeepWindowFollow()
{
	for (Window *w : Window::Iterate()) {
		if (w->window_class != WindowClass::PeepView) continue;
		PeepWindow *window = static_cast<PeepWindow *>(w);
		window->SetFollow(!window->IsFollowing());
		return true;
	}
	return false;
}
