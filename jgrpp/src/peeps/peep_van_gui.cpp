/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_van_gui.cpp The company van's window, the vehicle window cut down to its view, status and Route button, and its read-only route list
 * (DESIGN.md Drivers and company vans, Van windows). Classes of their own, since vehicle window code casts every window of its classes to a vehicle window.
 */

#include "../stdafx.h"
#include "peep_list_gui.h"
#include "peep_names.h"
#include "peep_van.h"
#include "peep_world.h"
#include "../depot_base.h"
#include "../gfx_func.h"
#include "../roadveh.h"
#include "../station_map.h"
#include "../strings_func.h"
#include "../town.h"
#include "../viewport_func.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../zoom_func.h"
#include "../widgets/peep_widget.h"
#include "../table/sprites.h"
#include "../table/strings.h"

#include "../safeguards.h"

std::string PeepVanStopName(TileIndex tile)
{
	if (IsTileType(tile, TileType::Station)) return GetString(STR_STATION_NAME, GetStationIndex(tile));
	const Town *town = ClosestTownFromTile(tile, UINT_MAX);
	if (town == nullptr) return {};
	return GetString(STR_PEEP_VAN_ROAD_NEAR, town->index);
}

/** Whether the riders of @p stop name it. A drop-off at an out round's place shows the place's name instead. */
static bool IsVanStopOfRiders(const PeepVan &van, const PeepVanStop &stop)
{
	const bool at_place = stop.kind == PeepVanStopKind::DropOff && !van.home && stop.tile == van.place;
	return !stop.peeps.empty() && !at_place;
}

/** What names @p stop: its riders, its label, the depot it ends in, the station on it, or the town nearest the road it ends on. */
static std::string VanStopLabel(const PeepVan &van, const PeepVanStop &stop)
{
	if (IsVanStopOfRiders(van, stop)) {
		const std::string first = PeepName(stop.peeps.front());
		if (stop.peeps.size() == 1) return first;
		return GetString(STR_PEEP_VAN_STOP_PEEPS, first, stop.peeps.size() - 1);
	}
	if (!stop.label.empty()) return stop.label;
	if (stop.kind == PeepVanStopKind::Depot && !IsTileType(stop.tile, TileType::Station)) {
		const Depot *depot = Depot::GetIfValid(van.depot);
		if (depot != nullptr && depot->xy == stop.tile) return GetString(STR_DEPOT_NAME, VehicleType::Road, depot->index);
	}
	return PeepVanStopName(stop.tile);
}

static constexpr std::array<StringID, to_underlying(PeepVanStopKind::End)> VAN_STATUS_STRINGS = {
	STR_PEEP_VAN_STATUS_PICKING_UP, STR_PEEP_VAN_STATUS_DROPPING_OFF, STR_PEEP_VAN_STATUS_BACK_TO,
};
static constexpr std::array<StringID, to_underlying(PeepVanStopKind::End)> VAN_ROW_STRINGS = {
	STR_PEEP_VAN_ROW_PICK_UP, STR_PEEP_VAN_ROW_DROP_OFF, STR_PEEP_VAN_ROW_BACK_TO,
};

static bool DropsNamedRiders(const PeepVan &van, const PeepVanStop &stop)
{
	return stop.kind == PeepVanStopKind::DropOff && IsVanStopOfRiders(van, stop);
}

static std::string VanStopStatus(const PeepVan &van, const PeepVanStop &stop)
{
	return GetString(DropsNamedRiders(van, stop) ? STR_PEEP_VAN_STATUS_DROPPING_RIDERS : VAN_STATUS_STRINGS[to_underlying(stop.kind)], VanStopLabel(van, stop));
}

static std::string VanStopRow(const PeepVan &van, const PeepVanStop &stop)
{
	return GetString(DropsNamedRiders(van, stop) ? STR_PEEP_VAN_ROW_DROP_RIDERS : VAN_ROW_STRINGS[to_underlying(stop.kind)], VanStopLabel(van, stop));
}

std::string PeepVanStatusText(VehicleID vehicle)
{
	const PeepVan *van = GetPeepVan(vehicle);
	if (van == nullptr || van->current >= van->stops.size()) return {};
	return VanStopStatus(*van, van->stops[van->current]);
}

/** The van's view, what it does now, and the button to its route. Nothing here acts on the van, since the game drives it. */
struct PeepVanWindow : Window {
	PeepVanWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		this->InitNested(window_number);
		this->GetWidget<NWidgetViewport>(WID_PVAN_VIEWPORT)->InitializeViewport(this, this->window_number | (1 << 31), ScaleZoomGUI(ZoomLevel::Normal));
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_PVAN_CAPTION) {
			const PeepVan *van = GetPeepVan(static_cast<VehicleID>(this->window_number));
			if (van == nullptr || van->driver == UINT32_MAX) return GetString(STR_PEEP_VAN_CAPTION);
			return GetString(STR_PEEP_VAN_CAPTION_DRIVER, PeepName(van->driver));
		}
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (widget != WID_PVAN_STATUS) return;
		size.height = std::max<uint>(size.height, GetCharacterHeight(FontSize::Normal) + padding.height);
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_PVAN_STATUS) return;
		const std::string status = PeepVanStatusText(static_cast<VehicleID>(this->window_number));
		const Rect tr = r.Shrink(WidgetDimensions::scaled.framerect);
		DrawString(tr.left, tr.right, CentreBounds(tr.top, tr.bottom, GetCharacterHeight(FontSize::Normal)), status, TextColour::Black, AlignmentH::Centre);
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		if (widget == WID_PVAN_PEOPLE) ShowPeepListWindow(static_cast<VehicleID>(this->window_number));
		if (widget != WID_PVAN_ROUTE) return;
		const RoadVehicle *v = RoadVehicle::GetIfValid(static_cast<VehicleID>(this->window_number));
		if (v != nullptr) ShowPeepVanRouteWindow(v);
	}

	void OnResize() override
	{
		NWidgetViewport *nvp = this->GetWidget<NWidgetViewport>(WID_PVAN_VIEWPORT);
		if (nvp == nullptr) return;
		nvp->UpdateViewportCoordinates(this);
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_peep_van_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Grey),
		NWidget(WWT_CAPTION, Colours::Grey, WID_PVAN_CAPTION),
		NWidget(WWT_PUSHIMGBTN, Colours::Grey, WID_PVAN_PEOPLE), SetAspect(WidgetDimensions::ASPECT_LOCATION), SetSpriteTip(SPR_CARGO_PASSENGERS, STR_PEEP_LIST_OPEN_TOOLTIP),
		NWidget(WWT_SHADEBOX, Colours::Grey),
		NWidget(WWT_DEFSIZEBOX, Colours::Grey),
		NWidget(WWT_STICKYBOX, Colours::Grey),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Grey),
		NWidget(WWT_INSET, Colours::Grey), SetPadding(2, 2, 2, 2),
			NWidget(NWID_VIEWPORT, Colours::Invalid, WID_PVAN_VIEWPORT), SetMinimalSize(226, 84), SetResize(1, 1),
		EndContainer(),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Grey, WID_PVAN_STATUS), SetFill(1, 0), SetResize(1, 0), EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_PVAN_ROUTE), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_PEEP_VAN_ROUTE, STR_PEEP_VAN_ROUTE_TOOLTIP),
		NWidget(WWT_RESIZEBOX, Colours::Grey),
	EndContainer(),
};

static WindowDesc _peep_van_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "view_company_van", 250, 116,
	WindowClass::PeepVan, WindowClass::None,
	{},
	_nested_peep_van_widgets
);

void ShowPeepVanWindow(const RoadVehicle *v)
{
	if (GetPeepVan(v->index) == nullptr) return;
	AllocateWindowDescFront<PeepVanWindow>(_peep_van_desc, v->index);
}

/** The van's stops in order, numbered as orders are, with an arrow at the one it drives to. */
struct PeepVanRouteWindow : Window {
	Scrollbar *vscroll = nullptr;

	PeepVanRouteWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_PVR_SCROLLBAR);
		this->FinishInitNested(window_number);
	}

	const PeepVan *Van() const
	{
		return GetPeepVan(static_cast<VehicleID>(this->window_number));
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_PVR_CAPTION) return GetString(STR_PEEP_VAN_ROUTE_CAPTION);
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (widget != WID_PVR_LIST) return;
		resize.height = GetCharacterHeight(FontSize::Normal);
		size.height = 6 * resize.height + padding.height;
		size.width = std::max<uint>(size.width, 300);
	}

	void OnPaint() override
	{
		const PeepVan *van = this->Van();
		this->vscroll->SetCount(van == nullptr ? 0 : van->stops.size());
		this->DrawWidgets();
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_PVR_LIST) return;
		const PeepVan *van = this->Van();
		if (van == nullptr) return;
		const bool rtl = _current_text_dir == TD_RTL;
		const SpriteID arrow = rtl ? SPR_ARROW_LEFT : SPR_ARROW_RIGHT;
		const Dimension arrow_size = GetSpriteSize(arrow);
		const int index_width = GetStringBoundingBox(GetString(STR_ORDER_INDEX, GetParamMaxValue(van->stops.size()))).width;
		const int line_height = GetCharacterHeight(FontSize::Normal);
		Rect tr = r.Shrink(WidgetDimensions::scaled.framerect).WithHeight(line_height);
		auto [first, last] = this->vscroll->GetVisibleRangeIterators(van->stops);
		for (auto it = first; it != last; ++it) {
			const size_t index = std::distance(van->stops.begin(), it);
			const bool current = index == van->current;
			const Rect arrow_rect = tr.WithWidth(arrow_size.width, rtl);
			if (current) DrawSprite(arrow, PAL_NONE, arrow_rect.left, CentreBounds(tr.top, tr.bottom, arrow_size.height));
			const Rect index_rect = tr.Indent(arrow_size.width + WidgetDimensions::scaled.hsep_normal, rtl).WithWidth(index_width, rtl);
			DrawString(index_rect, GetString(STR_ORDER_INDEX, index + 1), current ? TextColour::White : TextColour::Black, AlignmentH::End);
			const Rect text_rect = tr.Indent(arrow_size.width + WidgetDimensions::scaled.hsep_normal + index_width, rtl);
			const std::string row = VanStopRow(*van, *it);
			DrawString(text_rect, row, current ? TextColour::White : TextColour::Black);
			tr = tr.Translate(0, line_height);
		}
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_PVR_LIST, WidgetDimensions::scaled.framerect.Vertical());
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_peep_van_route_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Grey),
		NWidget(WWT_CAPTION, Colours::Grey, WID_PVR_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Grey),
		NWidget(WWT_DEFSIZEBOX, Colours::Grey),
		NWidget(WWT_STICKYBOX, Colours::Grey),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Grey, WID_PVR_LIST), SetFill(1, 1), SetResize(1, 1), SetScrollbar(WID_PVR_SCROLLBAR), EndContainer(),
		NWidget(NWID_VERTICAL),
			NWidget(NWID_VSCROLLBAR, Colours::Grey, WID_PVR_SCROLLBAR),
			NWidget(WWT_RESIZEBOX, Colours::Grey),
		EndContainer(),
	EndContainer(),
};

static WindowDesc _peep_van_route_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "company_van_route", 300, 100,
	WindowClass::PeepVanRoute, WindowClass::PeepVan,
	{},
	_nested_peep_van_route_widgets
);

void ShowPeepVanRouteWindow(const RoadVehicle *v)
{
	if (GetPeepVan(v->index) == nullptr) return;
	AllocateWindowDescFront<PeepVanRouteWindow>(_peep_van_route_desc, v->index);
}
