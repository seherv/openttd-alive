/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file station_gui.cpp The GUI for stations. */

#include "stdafx.h"
#include "debug.h"
#include "gui.h"
#include "querystring_gui.h"
#include "textbuf_gui.h"
#include "company_func.h"
#include "command_func.h"
#include "vehicle_gui.h"
#include "cargotype.h"
#include "station_gui.h"
#include "ship_depth.h"
#include "water_depth.h"
#include "strings_func.h"
#include "string_func.h"
#include "window_func.h"
#include "viewport_func.h"
#include "dropdown_type.h"
#include "dropdown_func.h"
#include "station_base.h"
#include "station_func.h"
#include "station_cmd.h"
#include "waypoint_base.h"
#include "tilehighlight_func.h"
#include "company_base.h"
#include "sortlist_type.h"
#include "core/geometry_func.hpp"
#include "vehiclelist.h"
#include "sound_func.h"
#include "town.h"
#include "linkgraph/linkgraph.h"
#include "peeps/peep.h"
#include "peeps/peep_walk.h"
#include "peeps/peep_loading.h"
#include "peeps/peep_gui.h"
#include "peeps/peep_list_gui.h"
#include "peeps/peep_orders.h"
#include "industry.h"
#include "zoom_func.h"
#include "departures_gui.h"
#include "graph_gui.h"
#include "zoning.h"
#include "newgrf_debug.h"
#include "roadveh.h"
#include "cheat_func.h"
#include "newgrf_callbacks.h"
#include "newgrf_cargo.h"
#include "core/format.hpp"
#include "3rdparty/robin_hood/robin_hood.h"

#include "widgets/misc_widget.h"
#include "widgets/station_widget.h"
#include "widgets/misc_widget.h"

#include "timer/timer.h"
#include "timer/timer_window.h"
#include "table/strings.h"

#include "dropdown_common_type.h"

#include <set>
#include <vector>

#include "safeguards.h"


enum StationRatingTooltipMode {
	SRTM_OFF,
	SRTM_SIMPLE,
	SRTM_DETAILED,
};

struct StationTypeFilter
{
	using StationType = Station;

	static bool IsValidID(StationID id) { return Station::IsValidID(id); }
	static bool IsValidBaseStation(const BaseStation *st) { return Station::IsExpected(st); }
	static bool IsAcceptableWaypointTile(TileIndex) { return false; }
	static constexpr bool IsWaypoint() { return false; }
};

template <bool ROAD, TileType TILE_TYPE>
struct GenericWaypointTypeFilter
{
	using StationType = Waypoint;

	static bool IsValidID(StationID id) { return Waypoint::IsValidID(id) && HasBit(Waypoint::Get(id)->waypoint_flags, WPF_ROAD) == ROAD; }
	static bool IsValidBaseStation(const BaseStation *st) { return Waypoint::IsExpected(st) && HasBit(Waypoint::From(st)->waypoint_flags, WPF_ROAD) == ROAD; }
	static bool IsAcceptableWaypointTile(TileIndex tile) { return IsTileType(tile, TILE_TYPE); }
	static constexpr bool IsWaypoint() { return true; }
};
using RailWaypointTypeFilter = GenericWaypointTypeFilter<false, TileType::Railway>;
using RoadWaypointTypeFilter = GenericWaypointTypeFilter<true, TileType::Road>;

/**
 * Calculates and draws the accepted or supplied cargo around the selected tile(s)
 * @param r Rect where the string is to be drawn.
 * @param sct which type of cargo is to be displayed (passengers/non-passengers)
 * @param rad radius around selected tile(s) to be searched
 * @param supplies if supplied cargoes should be drawn, else accepted cargoes
 * @param type The kind of part being built, whose walk zone counts passengers when it gets one.
 * @return Returns the y value below the string that was drawn
 */
int DrawStationCoverageAreaText(const Rect &r, StationCoverageType sct, int rad, bool supplies, StationType type)
{
	TileIndex tile = TileVirtXY(_thd.pos.x, _thd.pos.y);
	CargoTypes cargo_mask{};
	if (_thd.drawstyle == HT_RECT && tile < Map::Size()) {
		CargoArray cargoes{};
		if (supplies) {
			cargoes = GetProductionAroundTiles(tile, _thd.size.x / TILE_SIZE, _thd.size.y / TILE_SIZE, rad, true);
		} else {
			cargoes = GetAcceptanceAroundTiles(tile, _thd.size.x / TILE_SIZE, _thd.size.y / TILE_SIZE, rad).first;
		}
		/* Peeps board and get off by the walk zone, so passengers count by the zone the part would get (DESIGN.md Walk zones). */
		const CargoType passengers = PeepCargo();
		const WalkZone *zone = IsValidCargoType(passengers) ? GetWalkZonePreview(type) : nullptr;
		if (zone != nullptr) {
			std::vector<TileIndex> zone_tiles;
			for (TileIndex zone_tile : zone->area) {
				if (zone->Contains(zone_tile)) zone_tiles.push_back(zone_tile);
			}
			cargoes[passengers] = supplies ? GetProductionOfTiles(zone_tiles)[passengers] : GetAcceptanceOfTiles(zone_tiles).first[passengers];
		}

		/* Convert cargo counts to a set of cargo bits, and draw the result. */
		for (CargoType cargo : EnumRange(NUM_CARGO)) {
			switch (sct) {
				case SCT_PASSENGERS_ONLY: if (!IsCargoInClass(cargo, CargoClass::Passengers)) continue; break;
				case SCT_NON_PASSENGERS_ONLY: if (IsCargoInClass(cargo, CargoClass::Passengers)) continue; break;
				case SCT_ALL: break;
				default: NOT_REACHED();
			}
			if (cargoes[cargo] >= (supplies ? 1U : 8U)) cargo_mask.Set(cargo);
		}
	}
	return DrawStringMultiLine(r, GetString(supplies ? STR_STATION_BUILD_SUPPLIES_CARGO : STR_STATION_BUILD_ACCEPTS_CARGO, cargo_mask));
}

/**
 * Find stations adjacent to the current tile highlight area, so that existing coverage
 * area can be drawn.
 */
template <typename T>
void FindStationsAroundSelection()
{
	/* With distant join we don't know which station will be selected, so don't show any */
	if (_ctrl_pressed) {
		SetViewportCatchmentSpecializedStation<typename T::StationType>(nullptr, true);
		return;
	}

	/* Tile area for TileHighlightData */
	TileArea location(TileVirtXY(_thd.pos.x, _thd.pos.y), _thd.size.x / TILE_SIZE - 1, _thd.size.y / TILE_SIZE - 1);

	/* If the current tile is already a station, then it must be the nearest station. */
	if (IsTileType(location.tile, TileType::Station) && GetTileOwner(location.tile) == _local_company) {
		typename T::StationType *st = T::StationType::GetByTile(location.tile);
		if (st != nullptr && T::IsValidBaseStation(st)) {
			SetViewportCatchmentSpecializedStation<typename T::StationType>(st, true);
			return;
		}
	}

	/* Extended area by one tile */
	uint x = TileX(location.tile);
	uint y = TileY(location.tile);

	/* Waypoints can only be built on existing rail/road tiles, so don't extend area if not highlighting a rail tile. */
	int max_c = T::IsWaypoint() && !T::IsAcceptableWaypointTile(location.tile) ? 0 : 1;
	TileArea ta(TileXY(std::max<int>(0, x - max_c), std::max<int>(0, y - max_c)), TileXY(std::min<int>(Map::MaxX(), x + location.w + max_c), std::min<int>(Map::MaxY(), y + location.h + max_c)));

	typename T::StationType *adjacent = nullptr;

	/* Direct loop instead of ForAllStationsAroundTiles as we are not interested in catchment area */
	for (TileIndex tile : ta) {
		if (IsTileType(tile, TileType::Station) && GetTileOwner(tile) == _local_company) {
			typename T::StationType *st = T::StationType::GetByTile(tile);
			if (st == nullptr || !T::IsValidBaseStation(st)) continue;
			if (adjacent != nullptr && st != adjacent) {
				/* Multiple nearby, distant join is required. */
				adjacent = nullptr;
				break;
			}
			adjacent = st;
		}
	}
	SetViewportCatchmentSpecializedStation<typename T::StationType>(adjacent, true);
}

/**
 * Check whether we need to redraw the station coverage text.
 * If it is needed actually make the window for redrawing.
 * @param w the window to check.
 */
void CheckRedrawStationCoverage(Window *w)
{
	/* Test if ctrl state changed */
	static bool _last_ctrl_pressed;
	if (_ctrl_pressed != _last_ctrl_pressed) {
		_thd.dirty = 0xff;
		_last_ctrl_pressed = _ctrl_pressed;
	}

	if (_thd.dirty & 1) {
		_thd.dirty &= ~1;
		w->SetDirty();

		if (_settings_client.gui.station_show_coverage && _thd.drawstyle == HT_RECT) {
			FindStationsAroundSelection<StationTypeFilter>();
		}
	}
	UpdateBuildForHover(w);
}

bool CheckRedrawWaypointCoverageCommon(Window *w)
{
	/* Test if ctrl state changed */
	static bool _last_ctrl_pressed;
	if (_ctrl_pressed != _last_ctrl_pressed) {
		_thd.dirty = 0xff;
		_last_ctrl_pressed = _ctrl_pressed;
	}

	if (_thd.dirty & 1) {
		_thd.dirty &= ~1;
		w->SetDirty();

		if (_thd.drawstyle == HT_RECT) {
			return true;
		}
	}

	return false;
}

void CheckRedrawRailWaypointCoverage(Window *w)
{
	if (CheckRedrawWaypointCoverageCommon(w)) FindStationsAroundSelection<RailWaypointTypeFilter>();
}

void CheckRedrawRoadWaypointCoverage(Window *w)
{
	if (CheckRedrawWaypointCoverageCommon(w)) FindStationsAroundSelection<RoadWaypointTypeFilter>();
}

/**
 * Draw small boxes of cargo amount and ratings data at the given
 * coordinates. If amount exceeds 576 units, it is shown 'full', same
 * goes for the rating: at above 90% orso (224) it is also 'full'
 *
 * @param left   left most coordinate to draw the box at
 * @param right  right most coordinate to draw the box at
 * @param y      coordinate to draw the box at
 * @param cargo  Cargo type
 * @param amount Cargo amount
 * @param rating ratings data for that particular cargo
 */
static void StationsWndShowStationRating(int left, int right, int y, CargoType cargo, uint amount, uint8_t rating)
{
	static const uint units_full  = 576; ///< number of units to show station as 'full'
	static const uint rating_full = 224; ///< rating needed so it is shown as 'full'

	const CargoSpec *cs = CargoSpec::Get(cargo);
	if (!cs->IsValid()) return;

	int padding = ScaleGUITrad(1);
	int width = right - left;
	PixelColour colour = cs->rating_colour;
	TextColour tc = GetContrastColour(colour);
	uint w = std::min(amount + 5, units_full) * width / units_full;

	int height = GetCharacterHeight(FontSize::Small) + padding - 1;

	if (amount > 30) {
		/* Draw total cargo (limited) on station */
		GfxFillRect(left, y, left + w - 1, y + height, colour);
	} else {
		/* Draw a (scaled) one pixel-wide bar of additional cargo meter, useful
		 * for stations with only a small amount (<=30) */
		uint rest = ScaleGUITrad(amount) / 5;
		if (rest != 0) {
			GfxFillRect(left, y + height - rest, left + padding - 1, y + height, colour);
		}
	}

	DrawString(left + padding, right, y, cs->abbrev, tc, {AlignmentH::Centre, AlignmentV::Middle}, false, FontSize::Small);

	/* Draw green/red ratings bar (fits under the waiting bar) */
	y += height + padding + 1;
	GfxFillRect(left + padding, y, right - padding - 1, y + padding - 1, PC_RED);
	w = std::min<uint>(rating, rating_full) * (width - padding - padding) / rating_full;
	if (w != 0) GfxFillRect(left + padding, y, left + w - 1, y + padding - 1, PC_GREEN);
}

typedef GUIList<const Station*, const CargoTypes &> GUIStationList;

/**
 * The list of stations per company.
 */
class CompanyStationsWindow : public Window {
protected:
	/** Runtime saved values. */
	struct FilterState {
		Listing last_sorting;
		StationFacilities facilities; ///< types of stations of interest
		bool include_no_rating; ///< Whether we should include stations with no cargo rating.
		CargoTypes cargoes; ///< bitmap of cargo types to include
	};

	static inline FilterState initial_state = {
		{false, 0},
		{StationFacility::Train, StationFacility::TruckStop, StationFacility::BusStop, StationFacility::Airport, StationFacility::Dock},
		true,
		ALL_CARGOTYPES,
	};

	/** Strings describing how stations are sorted. */
	static inline const StringID sorter_names[] = {
		STR_SORT_BY_NAME,
		STR_SORT_BY_FACILITY,
		STR_SORT_BY_WAITING_TOTAL,
		STR_SORT_BY_WAITING_AVAILABLE,
		STR_SORT_BY_RATING_MAX,
		STR_SORT_BY_RATING_MIN,
		STR_SORT_BY_VEHICLES_CALLING,
	};
	static const std::initializer_list<GUIStationList::SortFunction * const> sorter_funcs; ///< Functions to sort stations.

	static robin_hood::unordered_flat_map<StationID, uint> station_vehicle_calling_counts;

	StringFilter string_filter{}; ///< Filter for name
	QueryString name_editbox; ///< Filter editbox

	FilterState filter{};
	GUIStationList stations{filter.cargoes};
	Scrollbar *vscroll = nullptr;
	uint rating_width = 0;
	bool filter_expanded = false;
	std::array<uint16_t, NUM_CARGO> stations_per_cargo_type{}; ///< Number of stations with a rating for each cargo type.
	uint16_t stations_per_cargo_type_no_rating = 0; ///< Number of stations without a rating.

	/**
	 * (Re)Build station list
	 *
	 * @param owner company whose stations are to be in list
	 */
	void BuildStationsList(const Owner owner)
	{
		if (!this->stations.NeedRebuild()) return;

		Debug(misc, 3, "Building station list for company {}", owner);

		this->stations.clear();
		this->stations_per_cargo_type.fill(0);
		this->stations_per_cargo_type_no_rating = 0;

		for (const Station *st : Station::Iterate()) {
			if (this->filter.facilities.Any(st->facilities)) { // only stations with selected facilities
				if (st->owner == owner || (st->owner == OWNER_NONE && HasStationInUse(st->index, true, owner))) {
					this->string_filter.ResetState();
					this->string_filter.AddLine(st->GetCachedName());
					if (!this->string_filter.GetState()) continue;

					bool has_rating = false;
					/* Add to the station/cargo counts. */
					for (CargoType cargo : EnumRange(NUM_CARGO)) {
						if (st->goods[cargo].HasRating()) this->stations_per_cargo_type[cargo]++;
					}
					for (CargoType cargo : EnumRange(NUM_CARGO)) {
						if (st->goods[cargo].HasRating()) {
							has_rating = true;
							if (this->filter.cargoes.Test(cargo)) {
								this->stations.push_back(st);
								break;
							}
						}
					}
					/* Stations with no cargo rating. */
					if (!has_rating) {
						if (this->filter.include_no_rating) this->stations.push_back(st);
						this->stations_per_cargo_type_no_rating++;
					}
				}
			}
		}

		this->stations.RebuildDone();

		this->vscroll->SetCount(this->stations.size()); // Update the scrollbar
	}

	/** Sort stations by their name. @copydoc GUIList::SorterWithFilter */
	static bool StationNameSorter(const Station * const &a, const Station * const &b, [[maybe_unused]] const CargoTypes &filter)
	{
		int r = StrNaturalCompare(a->GetCachedName(), b->GetCachedName()); // Sort by name (natural sorting).
		if (r == 0) return a->index < b->index;
		return r < 0;
	}

	/** Sort stations by their type. @copydoc GUIList::SorterWithFilter */
	static bool StationTypeSorter(const Station * const &a, const Station * const &b, [[maybe_unused]] const CargoTypes &filter)
	{
		return a->facilities < b->facilities;
	}

	/** Sort stations by their waiting cargo. @copydoc GUIList::SorterWithFilter */
	static bool StationWaitingTotalSorter(const Station * const &a, const Station * const &b, const CargoTypes &filter)
	{
		int diff = 0;

		for (CargoType cargo : filter) {
			diff += a->goods[cargo].CargoTotalCount() - b->goods[cargo].CargoTotalCount();
		}

		return diff < 0;
	}

	/** Sort stations by their available waiting cargo. @copydoc GUIList::SorterWithFilter */
	static bool StationWaitingAvailableSorter(const Station * const &a, const Station * const &b, const CargoTypes &filter)
	{
		int diff = 0;

		for (CargoType cargo : filter) {
			diff += a->goods[cargo].CargoAvailableCount() - b->goods[cargo].CargoAvailableCount();
		}

		return diff < 0;
	}

	/** Sort stations by their rating. @copydoc GUIList::SorterWithFilter */
	static bool StationRatingMaxSorter(const Station * const &a, const Station * const &b, const CargoTypes &filter)
	{
		uint8_t maxr1 = 0;
		uint8_t maxr2 = 0;

		for (CargoType cargo : filter) {
			if (a->goods[cargo].HasRating()) maxr1 = std::max(maxr1, a->goods[cargo].rating);
			if (b->goods[cargo].HasRating()) maxr2 = std::max(maxr2, b->goods[cargo].rating);
		}

		return maxr1 < maxr2;
	}

	/** Sort stations by their rating. @copydoc GUIList::SorterWithFilter */
	static bool StationRatingMinSorter(const Station * const &a, const Station * const &b, const CargoTypes &filter)
	{
		uint8_t minr1 = 255;
		uint8_t minr2 = 255;

		for (CargoType cargo : filter) {
			if (a->goods[cargo].HasRating()) minr1 = std::min(minr1, a->goods[cargo].rating);
			if (b->goods[cargo].HasRating()) minr2 = std::min(minr2, b->goods[cargo].rating);
		}

		return minr1 > minr2;
	}

	static void PrepareStationVehiclesCallingSorter(StationFacilities facilities)
	{
		station_vehicle_calling_counts.clear();

		auto can_vehicle_use_facility = [&](const Vehicle *v) -> bool {
			switch (v->type) {
				case VehicleType::Train:
					return facilities.Test(StationFacility::Train);

				case VehicleType::Road:
					return facilities.Test(RoadVehicle::From(v)->IsBus() ? StationFacility::BusStop : StationFacility::TruckStop);

				case VehicleType::Aircraft:
					return facilities.Test(StationFacility::Airport);

				case VehicleType::Ship:
					return facilities.Test(StationFacility::Dock);

				default:
					return false;
			}
		};

		robin_hood::unordered_flat_set<StationID> seen_stations;
		for (const OrderList *l : OrderList::Iterate()) {
			if (facilities != StationFacilities{ StationFacility::Train, StationFacility::TruckStop, StationFacility::BusStop, StationFacility::Airport, StationFacility::Dock }) {
				if (!can_vehicle_use_facility(l->GetFirstSharedVehicle())) continue;
			}

			seen_stations.clear();
			for (const Order *order : l->Orders()) {
				if (order->IsType(OT_GOTO_STATION) || order->IsType(OT_IMPLICIT)) {
					seen_stations.insert(order->GetDestination().ToStationID());
				}
			}
			if (!seen_stations.empty()) {
				uint vehicles = l->GetNumVehicles();
				for (StationID id : seen_stations) {
					station_vehicle_calling_counts[id] += vehicles;
				}
			}
		}
	}

	/** Sort stations by the number of vehicles calling */
	static bool StationVehiclesCallingSorter(const Station * const &a, const Station * const &b, const CargoTypes &)
	{
		auto get_count = [](const Station * const &st) {
			auto iter = station_vehicle_calling_counts.find(st->index);
			return iter != station_vehicle_calling_counts.end() ? iter->second : 0;
		};

		return get_count(a) < get_count(b);
	}

	/** Sort the stations list */
	void SortStationsList()
	{
		if (this->sorter_funcs.begin()[this->stations.SortType()] == &StationVehiclesCallingSorter && this->stations.WouldSort()) {
			PrepareStationVehiclesCallingSorter(this->filter.facilities);
		}
		if (!this->stations.Sort()) return;

		/* Set the modified widget dirty */
		this->SetWidgetDirty(WID_STL_LIST);
	}

public:
	CompanyStationsWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc), name_editbox(MAX_LENGTH_STATION_NAME_CHARS * MAX_CHAR_LENGTH, MAX_LENGTH_STATION_NAME_CHARS)
	{
		this->invalidation_policy = WindowInvalidationPolicy::NoQueue;

		/* Load initial filter state. */
		this->filter = CompanyStationsWindow::initial_state;
		if (this->filter.cargoes == ALL_CARGOTYPES) this->filter.cargoes = _cargo_mask;

		this->stations.SetListing(this->filter.last_sorting);
		this->stations.SetSortFuncs(CompanyStationsWindow::sorter_funcs);
		this->stations.ForceRebuild();
		this->stations.NeedResort();
		this->SortStationsList();

		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_STL_SCROLLBAR);
		this->FinishInitNested(window_number);
		this->owner = (Owner)this->window_number;

		this->querystrings[WID_STL_FILTER] = &this->name_editbox;
		this->name_editbox.cancel_button = QueryString::ACTION_CLEAR;

		if (this->filter.cargoes == ALL_CARGOTYPES) this->filter.cargoes = _cargo_mask;

		for (StationFacility facil : this->filter.facilities.IterateSetBits()) {
			this->LowerWidget(WID_STL_TRAIN + to_underlying(facil));
		}

		this->GetWidget<NWidgetCore>(WID_STL_SORTDROPBTN)->SetString(CompanyStationsWindow::sorter_names[this->stations.SortType()]);
	}

	void Close(int data = 0) override
	{
		/* Save filter state. */
		this->filter.last_sorting = this->stations.GetListing();
		CompanyStationsWindow::initial_state = this->filter;
		this->Window::Close(data);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_STL_SORTBY: {
				Dimension d = GetStringBoundingBox(this->GetWidget<NWidgetCore>(widget)->GetString());
				d.width += padding.width + Window::SortButtonWidth() * 2; // Doubled since the string is centred and it also looks better.
				d.height += padding.height;
				size = maxdim(size, d);
				break;
			}

			case WID_STL_SORTDROPBTN: {
				Dimension d = GetStringListBoundingBox(CompanyStationsWindow::sorter_names);
				d.width += padding.width;
				d.height += padding.height;
				size = maxdim(size, d);
				break;
			}

			case WID_STL_LIST:
				fill.height = resize.height = std::max(GetCharacterHeight(FontSize::Normal), GetCharacterHeight(FontSize::Small) + ScaleGUITrad(3));
				size.height = padding.height + 5 * resize.height;

				/* Determine appropriate width for mini station rating graph */
				this->rating_width = 0;
				for (const CargoSpec *cs : _sorted_standard_cargo_specs) {
					this->rating_width = std::max(this->rating_width, GetStringBoundingBox(cs->abbrev, FontSize::Small).width);
				}
				/* Approximately match original 16 pixel wide rating bars by multiplying string width by 1.6 */
				this->rating_width = this->rating_width * 16 / 10;
				break;
		}
	}

	void OnPaint() override
	{
		this->BuildStationsList((Owner)this->window_number);
		this->SortStationsList();

		this->DrawWidgets();
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		switch (widget) {
			case WID_STL_SORTBY:
				/* draw arrow pointing up/down for ascending/descending sorting */
				this->DrawSortButton(WID_STL_SORTBY, this->stations.IsDescSortOrder());
				break;

			case WID_STL_LIST: {
				bool rtl = _current_text_dir == TD_RTL;
				Rect tr = r.Shrink(WidgetDimensions::scaled.framerect);
				uint line_height = this->GetWidget<NWidgetBase>(widget)->resize_y;
				/* Spacing between station name and first rating graph. */
				int text_spacing = WidgetDimensions::scaled.hsep_wide;
				/* Spacing between additional rating graphs. */
				int rating_spacing = WidgetDimensions::scaled.hsep_normal;

				auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->stations);
				for (auto it = first; it != last; ++it) {
					const Station *st = *it;
					assert(st->xy != INVALID_TILE);

					/* Do not do the complex check HasStationInUse here, it may be even false
					 * when the order had been removed and the station list hasn't been removed yet */
					assert(st->owner == owner || st->owner == OWNER_NONE);

					int x = DrawString(tr.left, tr.right, tr.top + (line_height - GetCharacterHeight(FontSize::Normal)) / 2, GetString(STR_STATION_LIST_STATION, st->index, st->facilities));
					x += rtl ? -text_spacing : text_spacing;

					/* show cargo waiting and station ratings */
					for (const CargoSpec *cs : _sorted_standard_cargo_specs) {
						CargoType cargo_type = cs->Index();
						if (st->goods[cargo_type].HasRating()) {
							/* For RTL we work in exactly the opposite direction. So
							 * decrement the space needed first, then draw to the left
							 * instead of drawing to the left and then incrementing
							 * the space. */
							if (rtl) {
								x -= rating_width + rating_spacing;
								if (x < tr.left) break;
							}
							/* A cargo counted in tenths fills the bar per 10 units, as station ratings count it. */
							const uint waiting = st->goods[cargo_type].CargoTotalCount() / CargoSpec::Get(cargo_type)->UnitsPerBaseUnit();
							StationsWndShowStationRating(x, x + rating_width, tr.top, cargo_type, waiting, st->goods[cargo_type].rating);
							if (!rtl) {
								x += rating_width + rating_spacing;
								if (x > tr.right) break;
							}
						}
					}
					tr.top += line_height;
				}

				if (this->vscroll->GetCount() == 0) { // company has no stations
					DrawString(tr.left, tr.right, tr.top + (line_height - GetCharacterHeight(FontSize::Normal)) / 2, STR_STATION_LIST_NONE);
					return;
				}
				break;
			}
		}
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_STL_CAPTION) {
			return GetString(STR_STATION_LIST_CAPTION, this->window_number, this->vscroll->GetCount());
		}

		if (widget == WID_STL_CARGODROPDOWN) {
			if (this->filter.cargoes.None()) return GetString(this->filter.include_no_rating ? STR_STATION_LIST_CARGO_FILTER_ONLY_NO_RATING : STR_STATION_LIST_CARGO_FILTER_NO_CARGO_TYPES);
			if (this->filter.cargoes == _cargo_mask) return GetString(this->filter.include_no_rating ? STR_STATION_LIST_CARGO_FILTER_ALL_AND_NO_RATING : STR_CARGO_TYPE_FILTER_ALL);
			if (HasExactlyOneBit(this->filter.cargoes) && !this->filter.include_no_rating) return GetString(CargoSpec::Get(*this->filter.cargoes.begin())->name);
			return GetString(STR_STATION_LIST_CARGO_FILTER_MULTIPLE);
		}

		return this->Window::GetWidgetString(widget, stringid);
	}

	DropDownList BuildCargoDropDownList(bool expanded) const
	{
		/* Define a custom item consisting of check mark, count string, icon and name string. */
		using DropDownListCargoItem = DropDownCheck<DropDownString<DropDownListIconItem, FontSize::Small, true>>;

		DropDownList list;
		list.push_back(MakeDropDownListStringItem(STR_STATION_LIST_CARGO_FILTER_SELECT_ALL, CargoFilterCriteria::CF_SELECT_ALL));
		list.push_back(MakeDropDownListDividerItem());

		bool any_hidden = false;

		uint16_t count = this->stations_per_cargo_type_no_rating;
		if (count == 0 && !expanded) {
			any_hidden = true;
		} else {
			list.push_back(std::make_unique<DropDownString<DropDownListCheckedItem, FontSize::Small, true>>(fmt::format("{}", count), 0, this->filter.include_no_rating, GetString(STR_STATION_LIST_CARGO_FILTER_NO_RATING), CargoFilterCriteria::CF_NO_RATING, false, count == 0));
		}

		Dimension d = GetLargestCargoIconSize();
		for (const CargoSpec *cs : _sorted_cargo_specs) {
			count = this->stations_per_cargo_type[cs->Index()];
			if (count == 0 && !expanded) {
				any_hidden = true;
			} else {
				list.push_back(std::make_unique<DropDownListCargoItem>(this->filter.cargoes.Test(cs->Index()), fmt::format("{}", count), d, GetCargoIconRowZoom(), cs->GetCargoIcon(), PAL_NONE, GetString(cs->name), cs->Index(), false, count == 0));
			}
		}

		if (!expanded && any_hidden) {
			if (list.size() > 2) list.push_back(MakeDropDownListDividerItem());
			list.push_back(MakeDropDownListStringItem(STR_STATION_LIST_CARGO_FILTER_EXPAND, CargoFilterCriteria::CF_EXPAND_LIST));
		}

		return list;
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_STL_LIST: {
				auto it = this->vscroll->GetScrolledItemFromWidget(this->stations, pt.y, this, WID_STL_LIST, WidgetDimensions::scaled.framerect.top);
				if (it == this->stations.end()) return; // click out of list bound

				const Station *st = *it;
				/* do not check HasStationInUse - it is slow and may be invalid */
				assert(st->owner == (Owner)this->window_number || st->owner == OWNER_NONE);

				if (_ctrl_pressed) {
					ShowExtraViewportWindow(st->xy);
				} else {
					ScrollMainWindowToTile(st->xy);
				}
				break;
			}

			case WID_STL_TRAIN:
			case WID_STL_TRUCK:
			case WID_STL_BUS:
			case WID_STL_AIRPLANE:
			case WID_STL_SHIP:
				if (_ctrl_pressed) {
					this->filter.facilities.Flip(static_cast<StationFacility>(widget - WID_STL_TRAIN));
					this->ToggleWidgetLoweredState(widget);
				} else {
					for (StationFacility facil : this->filter.facilities.IterateSetBits()) {
						this->RaiseWidget(WID_STL_TRAIN + to_underlying(facil));
					}
					this->filter.facilities = static_cast<StationFacility>(widget - WID_STL_TRAIN);
					this->LowerWidget(widget);
				}
				this->stations.ForceRebuild();
				this->SetDirty();
				SndClickBeep();
				break;

			case WID_STL_FACILALL:
				for (WidgetID i = WID_STL_TRAIN; i <= WID_STL_SHIP; i++) {
					this->LowerWidget(i);
				}

				this->filter.facilities = {StationFacility::Train, StationFacility::TruckStop, StationFacility::BusStop, StationFacility::Airport, StationFacility::Dock};
				this->stations.ForceRebuild();
				this->SetDirty();
				break;

			case WID_STL_SORTBY: // flip sorting method asc/desc
				this->stations.ToggleSortOrder();
				this->SetDirty();
				break;

			case WID_STL_SORTDROPBTN: // select sorting criteria dropdown menu
				ShowDropDownMenu(this, CompanyStationsWindow::sorter_names, this->stations.SortType(), WID_STL_SORTDROPBTN, 0, 0);
				break;

			case WID_STL_CARGODROPDOWN: {
				static std::string cargo_filter;
				this->filter_expanded = false;
				ShowDropDownList(this, this->BuildCargoDropDownList(this->filter_expanded), -1, widget, 0, {DropDownOption::Persist, DropDownOption::Filterable}, &cargo_filter);
				break;
			}
		}
	}

	void OnDropdownSelect(WidgetID widget, int index, int) override
	{
		if (widget == WID_STL_SORTDROPBTN) {
			if (this->stations.SortType() != index) {
				this->stations.SetSortType(index);

				/* Display the current sort variant */
				this->GetWidget<NWidgetCore>(WID_STL_SORTDROPBTN)->SetString(CompanyStationsWindow::sorter_names[this->stations.SortType()]);

				this->SetDirty();
			}
		}

		if (widget == WID_STL_CARGODROPDOWN) {
			FilterState oldstate = this->filter;

			if (index >= 0 && index < NUM_CARGO) {
				if (_ctrl_pressed) {
					this->filter.cargoes.Flip(static_cast<CargoType>(index));
				} else {
					this->filter.cargoes = static_cast<CargoType>(index);
					this->filter.include_no_rating = false;
				}
			} else if (index == CargoFilterCriteria::CF_NO_RATING) {
				if (_ctrl_pressed) {
					this->filter.include_no_rating = !this->filter.include_no_rating;
				} else {
					this->filter.include_no_rating = true;
					this->filter.cargoes.Reset();
				}
			} else if (index == CargoFilterCriteria::CF_SELECT_ALL) {
				this->filter.cargoes = _cargo_mask;
				this->filter.include_no_rating = true;
			} else if (index == CargoFilterCriteria::CF_EXPAND_LIST) {
				this->filter_expanded = true;
				ReplaceDropDownList(this, this->BuildCargoDropDownList(this->filter_expanded));
				return;
			}

			if (oldstate.cargoes != this->filter.cargoes || oldstate.include_no_rating != this->filter.include_no_rating) {
				this->stations.ForceRebuild();
				this->SetDirty();

				/* Only refresh the list if it's changed. */
				if (_ctrl_pressed) ReplaceDropDownList(this, this->BuildCargoDropDownList(this->filter_expanded));
			}

			/* Always close the list if ctrl is not pressed. */
			if (!_ctrl_pressed) HideDropDownMenu(this);
		}
	}

	void OnGameTick() override
	{
		if (this->stations.NeedResort()) {
			Debug(misc, 3, "Periodic rebuild station list company {}", this->window_number);
			this->SetDirty();
		}
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_STL_LIST, WidgetDimensions::scaled.framerect.Vertical());
	}

	void OnEditboxChanged(WidgetID wid) override
	{
		if (wid == WID_STL_FILTER) {
			this->string_filter.SetFilterTerm(this->name_editbox.text.GetText());
			this->InvalidateData(TDIWD_FORCE_REBUILD);
		}
	}

	/**
	 * Some data on this window has become invalid.
	 * @param data Information about the changed data.
	 * @param gui_scope Whether the call is done from GUI scope. You may not do everything when not in GUI scope. See #InvalidateWindowData() for details.
	 */
	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (data == 0) {
			/* This needs to be done in command-scope to enforce rebuilding before resorting invalid data */
			this->stations.ForceRebuild();
		} else {
			this->stations.ForceResort();
		}
	}
};

robin_hood::unordered_flat_map<StationID, uint> CompanyStationsWindow::station_vehicle_calling_counts;

/* Available station sorting functions */
const std::initializer_list<GUIStationList::SortFunction * const> CompanyStationsWindow::sorter_funcs = {
	&StationNameSorter,
	&StationTypeSorter,
	&StationWaitingTotalSorter,
	&StationWaitingAvailableSorter,
	&StationRatingMaxSorter,
	&StationRatingMinSorter,
	&StationVehiclesCallingSorter
};

static constexpr std::initializer_list<NWidgetPart> _nested_company_stations_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Grey),
		NWidget(WWT_CAPTION, Colours::Grey, WID_STL_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Grey),
		NWidget(WWT_DEFSIZEBOX, Colours::Grey),
		NWidget(WWT_STICKYBOX, Colours::Grey),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_TEXTBTN, Colours::Grey, WID_STL_TRAIN), SetAspect(WidgetDimensions::ASPECT_VEHICLE_ICON), SetStringTip(STR_TRAIN, STR_STATION_LIST_USE_CTRL_TO_SELECT_MORE_TOOLTIP), SetFill(0, 1),
		NWidget(WWT_TEXTBTN, Colours::Grey, WID_STL_TRUCK), SetAspect(WidgetDimensions::ASPECT_VEHICLE_ICON), SetStringTip(STR_LORRY, STR_STATION_LIST_USE_CTRL_TO_SELECT_MORE_TOOLTIP), SetFill(0, 1),
		NWidget(WWT_TEXTBTN, Colours::Grey, WID_STL_BUS), SetAspect(WidgetDimensions::ASPECT_VEHICLE_ICON), SetStringTip(STR_BUS, STR_STATION_LIST_USE_CTRL_TO_SELECT_MORE_TOOLTIP), SetFill(0, 1),
		NWidget(WWT_TEXTBTN, Colours::Grey, WID_STL_SHIP), SetAspect(WidgetDimensions::ASPECT_VEHICLE_ICON), SetStringTip(STR_SHIP, STR_STATION_LIST_USE_CTRL_TO_SELECT_MORE_TOOLTIP), SetFill(0, 1),
		NWidget(WWT_TEXTBTN, Colours::Grey, WID_STL_AIRPLANE), SetAspect(WidgetDimensions::ASPECT_VEHICLE_ICON), SetStringTip(STR_PLANE, STR_STATION_LIST_USE_CTRL_TO_SELECT_MORE_TOOLTIP), SetFill(0, 1),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_STL_FACILALL), SetAspect(WidgetDimensions::ASPECT_VEHICLE_ICON), SetStringTip(STR_ABBREV_ALL, STR_STATION_LIST_SELECT_ALL_FACILITIES_TOOLTIP), SetTextStyle(TextColour::Black, FontSize::Small), SetFill(0, 1),
		NWidget(WWT_PANEL, Colours::Grey), SetMinimalSize(5, 0), SetFill(0, 1), EndContainer(),
		NWidget(WWT_DROPDOWN, Colours::Grey, WID_STL_CARGODROPDOWN), SetFill(1, 0), SetToolTip(STR_STATION_LIST_USE_CTRL_TO_SELECT_MORE_TOOLTIP),
		NWidget(WWT_PANEL, Colours::Grey), SetResize(1, 0), SetFill(1, 1), EndContainer(),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_STL_SORTBY), SetMinimalSize(0, 12), SetStringTip(STR_BUTTON_SORT_BY, STR_TOOLTIP_SORT_ORDER),
		NWidget(WWT_DROPDOWN, Colours::Grey, WID_STL_SORTDROPBTN), SetMinimalSize(0, 12), SetStringTip(STR_SORT_BY_NAME, STR_TOOLTIP_SORT_CRITERIA), // widget_data gets overwritten.
		NWidget(WWT_EDITBOX, Colours::Grey, WID_STL_FILTER), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_LIST_FILTER_OSKTITLE, STR_LIST_FILTER_TOOLTIP),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Grey, WID_STL_LIST), SetMinimalSize(346, 125), SetResize(1, 10), SetToolTip(STR_STATION_LIST_TOOLTIP), SetScrollbar(WID_STL_SCROLLBAR), EndContainer(),
		NWidget(NWID_VERTICAL),
			NWidget(NWID_VSCROLLBAR, Colours::Grey, WID_STL_SCROLLBAR),
			NWidget(WWT_RESIZEBOX, Colours::Grey),
		EndContainer(),
	EndContainer(),
};

static WindowDesc _company_stations_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "list_stations", 358, 162,
	WindowClass::StationList, WindowClass::None,
	{},
	_nested_company_stations_widgets
);

/**
 * Opens window with list of company's stations
 *
 * @param company whose stations' list show
 */
void ShowCompanyStations(CompanyID company)
{
	if (!Company::IsValidID(company)) return;

	AllocateWindowDescFront<CompanyStationsWindow>(_company_stations_desc, company);
}

static constexpr std::initializer_list<NWidgetPart> _nested_station_view_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Grey),
		NWidget(WWT_IMGBTN, Colours::Grey, WID_SV_RENAME), SetAspect(WidgetDimensions::ASPECT_RENAME), SetSpriteTip(SPR_RENAME, STR_NULL),
		NWidget(WWT_CAPTION, Colours::Grey, WID_SV_CAPTION),
		NWidget(WWT_PUSHIMGBTN, Colours::Grey, WID_SV_PEOPLE), SetAspect(WidgetDimensions::ASPECT_LOCATION), SetSpriteTip(SPR_CARGO_PASSENGERS, STR_PEEP_LIST_OPEN_TOOLTIP),
		NWidget(WWT_PUSHIMGBTN, Colours::Grey, WID_SV_LOCATION), SetAspect(WidgetDimensions::ASPECT_LOCATION), SetSpriteTip(SPR_GOTO_LOCATION, STR_STATION_VIEW_CENTER_TOOLTIP),
		NWidget(WWT_DEBUGBOX, Colours::Grey),
		NWidget(WWT_SHADEBOX, Colours::Grey),
		NWidget(WWT_DEFSIZEBOX, Colours::Grey),
		NWidget(WWT_STICKYBOX, Colours::Grey),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_TEXTBTN, Colours::Grey, WID_SV_GROUP), SetMinimalSize(81, 12), SetFill(1, 1), SetStringTip(STR_STATION_VIEW_GROUP),
		NWidget(WWT_DROPDOWN, Colours::Grey, WID_SV_GROUP_BY), SetMinimalSize(168, 12), SetResize(1, 0), SetFill(0, 1), SetToolTip(STR_TOOLTIP_GROUP_ORDER),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_SV_SORT_ORDER), SetMinimalSize(81, 12), SetFill(1, 1), SetStringTip(STR_BUTTON_SORT_BY, STR_TOOLTIP_SORT_ORDER),
		NWidget(WWT_DROPDOWN, Colours::Grey, WID_SV_SORT_BY), SetMinimalSize(168, 12), SetResize(1, 0), SetFill(0, 1), SetToolTip(STR_TOOLTIP_SORT_CRITERIA),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Grey, WID_SV_WAITING), SetMinimalSize(237, 44), SetResize(1, 10), SetScrollbar(WID_SV_SCROLLBAR), EndContainer(),
		NWidget(NWID_VSCROLLBAR, Colours::Grey, WID_SV_SCROLLBAR),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Grey, WID_SV_VEHICLES), SetMinimalSize(300, 23), SetResize(1, 0), SetToolTip(STR_STATION_VIEW_VEHICLES_TOOLTIP), EndContainer(),
	NWidget(NWID_SELECTION, Colours::Invalid, WID_SV_STAFF_SEL),
		NWidget(WWT_PANEL, Colours::Grey, WID_SV_STAFF), SetFill(1, 0), SetResize(1, 0), EndContainer(),
	EndContainer(),
	NWidget(NWID_SELECTION, Colours::Invalid, WID_SV_BUILT_FOR_SEL),
		NWidget(WWT_DROPDOWN, Colours::Grey, WID_SV_BUILT_FOR), SetMinimalSize(249, 12), SetResize(1, 0), SetFill(1, 0), SetToolTip(STR_STATION_VIEW_BUILT_FOR_TOOLTIP),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Grey, WID_SV_ACCEPT_RATING_LIST), SetMinimalSize(249, 23), SetResize(1, 0), EndContainer(),
	NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_SV_ACCEPTS_RATINGS), SetMinimalSize(46, 12), SetResize(1, 0), SetFill(1, 1),
				SetStringTip(STR_STATION_VIEW_RATINGS_BUTTON, STR_STATION_VIEW_RATINGS_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_SV_HISTORY), SetMinimalSize(60, 12), SetResize(1, 0), SetFill(1, 1),
				SetStringTip(STR_STATION_VIEW_HISTORY_BUTTON, STR_STATION_VIEW_HISTORY_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_SV_DEPARTURES), SetMinimalSize(46, 12), SetResize(1, 0), SetFill(1, 1),
				SetStringTip(STR_STATION_VIEW_DEPARTURES_BUTTON, STR_STATION_VIEW_DEPARTURES_TOOLTIP),
		NWidget(NWID_SELECTION, Colours::Invalid, WID_SV_CLOSE_AIRPORT_SEL),
			NWidget(WWT_TEXTBTN, Colours::Grey, WID_SV_CLOSE_AIRPORT), SetMinimalSize(45, 12), SetResize(1, 0), SetFill(1, 1),
					SetStringTip(STR_STATION_VIEW_CLOSE_AIRPORT, STR_STATION_VIEW_CLOSE_AIRPORT_TOOLTIP),
		EndContainer(),
		NWidget(WWT_TEXTBTN, Colours::Grey, WID_SV_CATCHMENT), SetMinimalSize(45, 12), SetResize(1, 0), SetFill(1, 1), SetStringTip(STR_BUTTON_CATCHMENT, STR_TOOLTIP_CATCHMENT),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_SV_TRAINS), SetAspect(WidgetDimensions::ASPECT_VEHICLE_ICON), SetFill(0, 1), SetStringTip(STR_TRAIN, STR_STATION_VIEW_SCHEDULED_TRAINS_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_SV_ROADVEHS), SetAspect(WidgetDimensions::ASPECT_VEHICLE_ICON), SetFill(0, 1), SetStringTip(STR_LORRY, STR_STATION_VIEW_SCHEDULED_ROAD_VEHICLES_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_SV_SHIPS), SetAspect(WidgetDimensions::ASPECT_VEHICLE_ICON), SetFill(0, 1), SetStringTip(STR_SHIP, STR_STATION_VIEW_SCHEDULED_SHIPS_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_SV_PLANES),  SetAspect(WidgetDimensions::ASPECT_VEHICLE_ICON), SetFill(0, 1), SetStringTip(STR_PLANE, STR_STATION_VIEW_SCHEDULED_AIRCRAFT_TOOLTIP),
		NWidget(WWT_RESIZEBOX, Colours::Grey),
	EndContainer(),
};

enum SortOrder : uint8_t {
	SO_DESCENDING,
	SO_ASCENDING
};

class CargoDataEntry;

/** Ways of sorting cargo in the UI. */
enum class CargoSortType : uint8_t {
	AsGrouping,    ///< by the same principle the entries are being grouped
	Count,         ///< by amount of cargo
	StationString, ///< by station name
	StationID,     ///< by station id
	CargoType,     ///< by cargo type
};

class CargoSorter {
public:
	using is_transparent = void;
	CargoSorter(CargoSortType t = CargoSortType::StationID, SortOrder o = SO_ASCENDING) : type(t), order(o) {}
	CargoSortType GetSortType() {return this->type;}
	bool operator()(const CargoDataEntry &cd1, const CargoDataEntry &cd2) const;
	bool operator()(const CargoDataEntry &cd1, const std::unique_ptr<CargoDataEntry> &cd2) const { return this->operator()(cd1, *cd2); }
	bool operator()(const std::unique_ptr<CargoDataEntry> &cd1, const CargoDataEntry &cd2) const { return this->operator()(*cd1, cd2); }
	bool operator()(const std::unique_ptr<CargoDataEntry> &cd1, const std::unique_ptr<CargoDataEntry> &cd2) const { return this->operator()(*cd1, *cd2); }

private:
	CargoSortType type;
	SortOrder order;

	template <class Tid>
	bool SortId(Tid st1, Tid st2) const;
	bool SortCount(const CargoDataEntry &cd1, const CargoDataEntry &cd2) const;
	bool SortStation(StationID st1, StationID st2) const;
};

typedef std::set<std::unique_ptr<CargoDataEntry>, CargoSorter> CargoDataSet;

/**
 * A cargo data entry representing one possible row in the station view window's
 * top part. Cargo data entries form a tree where each entry can have several
 * children. Parents keep track of the sums of their children's cargo counts.
 */
class CargoDataEntry {
public:
	CargoDataEntry();
	~CargoDataEntry();

	/**
	 * Insert a new child or retrieve an existing child using a station ID as ID.
	 * @param station ID of the station for which an entry shall be created or retrieved
	 * @return a child entry associated with the given station.
	 */
	CargoDataEntry &InsertOrRetrieve(StationID station)
	{
		return this->InsertOrRetrieve<StationID>(station);
	}

	/**
	 * Insert a new child or retrieve an existing child using a cargo type as ID.
	 * @param cargo type of the cargo for which an entry shall be created or retrieved
	 * @return a child entry associated with the given cargo.
	 */
	CargoDataEntry &InsertOrRetrieve(CargoType cargo)
	{
		return this->InsertOrRetrieve<CargoType>(cargo);
	}

	void Update(uint count);

	/**
	 * Remove a child associated with the given station.
	 * @param station ID of the station for which the child should be removed.
	 */
	void Remove(StationID station)
	{
		CargoDataEntry t(station);
		this->Remove(t);
	}

	/**
	 * Remove a child associated with the given cargo.
	 * @param cargo type of the cargo for which the child should be removed.
	 */
	void Remove(CargoType cargo)
	{
		CargoDataEntry t(cargo);
		this->Remove(t);
	}

	/**
	 * Retrieve a child for the given station. Return nullptr if it doesn't exist.
	 * @param station ID of the station the child we're looking for is associated with.
	 * @return a child entry for the given station or nullptr.
	 */
	CargoDataEntry *Retrieve(StationID station) const
	{
		CargoDataEntry t(station);
		return this->Retrieve(this->children->find(t));
	}

	/**
	 * Retrieve a child for the given cargo. Return nullptr if it doesn't exist.
	 * @param cargo type of the cargo the child we're looking for is associated with.
	 * @return a child entry for the given cargo or nullptr.
	 */
	CargoDataEntry *Retrieve(CargoType cargo) const
	{
		CargoDataEntry t(cargo);
		return this->Retrieve(this->children->find(t));
	}

	void Resort(CargoSortType type, SortOrder order);

	/**
	 * Get the station ID for this entry.
	 * @return The station this cargo is at.
	 */
	StationID GetStation() const { return this->station; }

	/**
	 * Get the cargo type for this entry.
	 * @return The type of cargo.
	 */
	CargoType GetCargo() const { return this->cargo; }

	/**
	 * Get the cargo count for this entry.
	 * @return The amount of cargo.
	 */
	uint GetCount() const { return this->count; }

	/**
	 * Get the parent entry for this entry.
	 * @return The parent entry, can be \c nullptr.
	 */
	CargoDataEntry *GetParent() const { return this->parent; }

	/**
	 * Get the number of children for this entry.
	 * @return The number of children.
	 */
	uint GetNumChildren() const { return this->num_children; }

	/**
	 * Get an iterator pointing to the begin of the set of children.
	 * @return Iterator at the begin of our children.
	 */
	CargoDataSet::iterator Begin() const { return this->children->begin(); }

	/**
	 * Get an iterator pointing to the end of the set of children.
	 * @return Iterator at the end of our children.
	 */
	CargoDataSet::iterator End() const { return this->children->end(); }

	void Clear();

	CargoDataEntry(StationID station, uint count, CargoDataEntry *parent);
	CargoDataEntry(CargoType cargo, uint count, CargoDataEntry *parent);
	CargoDataEntry(StationID station);
	CargoDataEntry(CargoType cargo);

private:
	CargoDataEntry *Retrieve(CargoDataSet::iterator i) const;

	template <class Tid>
	CargoDataEntry &InsertOrRetrieve(Tid s);

	void Remove(CargoDataEntry &entry);
	void IncrementSize();

	CargoDataEntry *parent;   ///< the parent of this entry.
	const union {
		StationID station;    ///< ID of the station this entry is associated with.
		CargoType cargo;      ///< ID of the cargo this entry is associated with.
	};
	uint num_children;        ///< the number of subentries belonging to this entry.
	uint count;               ///< sum of counts of all children or amount of cargo for this entry.
	std::unique_ptr<CargoDataSet> children;   ///< the children of this entry.
};

CargoDataEntry::CargoDataEntry() :
	parent(nullptr),
	station(StationID::Invalid()),
	num_children(0),
	count(0),
	children(std::make_unique<CargoDataSet>(CargoSorter(CargoSortType::CargoType)))
{}

CargoDataEntry::CargoDataEntry(CargoType cargo, uint count, CargoDataEntry *parent) :
	parent(parent),
	cargo(cargo),
	num_children(0),
	count(count),
	children(std::make_unique<CargoDataSet>())
{}

CargoDataEntry::CargoDataEntry(StationID station, uint count, CargoDataEntry *parent) :
	parent(parent),
	station(station),
	num_children(0),
	count(count),
	children(std::make_unique<CargoDataSet>())
{}

CargoDataEntry::CargoDataEntry(StationID station) :
	parent(nullptr),
	station(station),
	num_children(0),
	count(0),
	children(nullptr)
{}

CargoDataEntry::CargoDataEntry(CargoType cargo) :
	parent(nullptr),
	cargo(cargo),
	num_children(0),
	count(0),
	children(nullptr)
{}

CargoDataEntry::~CargoDataEntry()
{
	this->Clear();
}

/**
 * Delete all subentries, reset count and num_children and adapt parent's count.
 */
void CargoDataEntry::Clear()
{
	if (this->children != nullptr) this->children->clear();
	if (this->parent != nullptr) this->parent->count -= this->count;
	this->count = 0;
	this->num_children = 0;
}

/**
 * Remove a subentry from this one and delete it.
 * @param entry The entry to be removed. This may also be a synthetic entry
 * which only contains the ID of the entry to be removed. In this case child is
 * not deleted.
 */
void CargoDataEntry::Remove(CargoDataEntry &entry)
{
	CargoDataSet::iterator i = this->children->find(entry);
	if (i != this->children->end()) this->children->erase(i);
}

/**
 * Retrieve a subentry or insert it if it doesn't exist, yet.
 * @tparam ID type of ID: either StationID or CargoType
 * @param child_id ID of the child to be inserted or retrieved.
 * @return the new or retrieved subentry
 */
template <class Tid>
CargoDataEntry &CargoDataEntry::InsertOrRetrieve(Tid child_id)
{
	CargoDataEntry tmp(child_id);
	CargoDataSet::iterator i = this->children->find(tmp);
	if (i == this->children->end()) {
		IncrementSize();
		return **(this->children->insert(std::make_unique<CargoDataEntry>(child_id, 0, this)).first);
	} else {
		assert(this->children->value_comp().GetSortType() != CargoSortType::Count);
		return **i;
	}
}

/**
 * Update the count for this entry and propagate the change to the parent entry
 * if there is one.
 * @param count the amount to be added to this entry
 */
void CargoDataEntry::Update(uint count)
{
	this->count += count;
	if (this->parent != nullptr) this->parent->Update(count);
}

/**
 * Increment
 */
void CargoDataEntry::IncrementSize()
{
	 ++this->num_children;
	 if (this->parent != nullptr) this->parent->IncrementSize();
}

void CargoDataEntry::Resort(CargoSortType type, SortOrder order)
{
	auto new_children = std::make_unique<CargoDataSet>(CargoSorter(type, order));
	new_children->merge(*this->children);
	this->children = std::move(new_children);
}

CargoDataEntry *CargoDataEntry::Retrieve(CargoDataSet::iterator i) const
{
	if (i == this->children->end()) {
		return nullptr;
	} else {
		assert(this->children->value_comp().GetSortType() != CargoSortType::Count);
		return i->get();
	}
}

bool CargoSorter::operator()(const CargoDataEntry &cd1, const CargoDataEntry &cd2) const
{
	switch (this->type) {
		case CargoSortType::StationID:
			return this->SortId<StationID>(cd1.GetStation(), cd2.GetStation());
		case CargoSortType::CargoType:
			return this->SortId<CargoType>(cd1.GetCargo(), cd2.GetCargo());
		case CargoSortType::Count:
			return this->SortCount(cd1, cd2);
		case CargoSortType::StationString:
			return this->SortStation(cd1.GetStation(), cd2.GetStation());
		default:
			NOT_REACHED();
	}
}

template <class Tid>
bool CargoSorter::SortId(Tid st1, Tid st2) const
{
	return (this->order == SO_ASCENDING) ? st1 < st2 : st2 < st1;
}

bool CargoSorter::SortCount(const CargoDataEntry &cd1, const CargoDataEntry &cd2) const
{
	uint c1 = cd1.GetCount();
	uint c2 = cd2.GetCount();
	if (c1 == c2) {
		return this->SortStation(cd1.GetStation(), cd2.GetStation());
	} else if (this->order == SO_ASCENDING) {
		return c1 < c2;
	} else {
		return c2 < c1;
	}
}

bool CargoSorter::SortStation(StationID st1, StationID st2) const
{
	if (!Station::IsValidID(st1)) {
		return Station::IsValidID(st2) ? this->order == SO_ASCENDING : this->SortId(st1, st2);
	} else if (!Station::IsValidID(st2)) {
		return order == SO_DESCENDING;
	}

	int res = StrNaturalCompare(Station::Get(st1)->GetCachedName(), Station::Get(st2)->GetCachedName()); // Sort by name (natural sorting).
	if (res == 0) {
		return this->SortId(st1, st2);
	} else {
		return (this->order == SO_ASCENDING) ? res < 0 : res > 0;
	}
}

/**
 * The StationView window
 */
/** The words that fit a station, offered in its rename box, and the command that names it by a picked one. */
struct StationWordIdeas : QueryStringIdeas {
	StationID station;

	explicit StationWordIdeas(StationID station) : QueryStringIdeas(STR_STATION_RENAME_IDEAS_TOOLTIP, STR_STATION_RENAME_IDEAS_NONE_TOOLTIP), station(station) {}

	/** The idea's word, district and neighbour packed into one key. */
	static uint64_t Key(const StationWordIdea &idea)
	{
		return static_cast<uint64_t>(idea.word.base()) | (static_cast<uint64_t>(idea.district) << 32) | (static_cast<uint64_t>(idea.neighbour.base()) << 40);
	}

	std::vector<QueryStringIdea> List() const override
	{
		std::vector<QueryStringIdea> listed;
		const Station *st = Station::GetIfValid(this->station);
		if (st == nullptr) return listed;
		for (const StationWordIdea &idea : ListStationWordIdeas(st)) {
			if (!idea.free && !idea.current) continue;
			std::string name = GetStationWordIdeaName(st, idea);
			/* The command cannot compare names, which differ by language, so the box hides one a typed name already shows. */
			bool typed_elsewhere = false;
			for (const Station *other : Station::Iterate()) typed_elsewhere |= other->name == std::string_view{name};
			if (typed_elsewhere && !idea.current) continue;
			listed.push_back({GetStationWordIdeaLabel(st, idea), std::move(name), Key(idea), idea.current});
		}
		return listed;
	}

	void Apply(uint64_t key) const override
	{
		const StringID word{static_cast<uint32_t>(GB(key, 0, 32))};
		const uint8_t district = static_cast<uint8_t>(GB(key, 32, 8));
		const TownID neighbour{static_cast<TownID::BaseType>(GB(key, 40, 16))};
		Command<Commands::SetStationWord>::Post(STR_ERROR_CAN_T_RENAME_STATION, this->station, word, district, neighbour);
	}
};

/** The staff line's tooltip: the loading speed the current shift sets, and the jobs with the facilities and daily traffic they are for (DESIGN.md Transport staff rebalance, Counts). */
static EncodedString StaffTooltip(const std::optional<PeepStationStaffView> &view)
{
	if (!view.has_value()) return GetEncodedString(STR_STATION_VIEW_STAFF_TOOLTIP_NONE);
	std::vector<std::string> parts;
	if (view->platforms > 0) parts.push_back(GetString(STR_STATION_VIEW_STAFF_PLATFORMS, view->platforms));
	/* A lone stop employs nobody, so a station with one counts it for none. */
	if (view->road_stops > 1) parts.push_back(GetString(STR_STATION_VIEW_STAFF_ROAD_STOPS, view->road_stops));
	if (view->docks > 0) parts.push_back(GetString(STR_STATION_VIEW_STAFF_DOCKS, view->docks));
	if (view->terminal_pieces > 0) parts.push_back(GetString(STR_STATION_VIEW_STAFF_TERMINAL_PIECES, view->terminal_pieces));
	if (view->heliport) {
		parts.push_back(GetString(STR_STATION_VIEW_STAFF_HELIPORT));
	} else if (view->airport_posts > 0) {
		parts.push_back(view->stands > 0 ? GetString(STR_STATION_VIEW_STAFF_AIRPORT, view->stands) : GetString(STR_STATION_VIEW_STAFF_TOWER));
	} else if (view->stands > 0) {
		parts.push_back(GetString(STR_STATION_VIEW_STAFF_STANDS, view->stands));
	}
	if (view->passengers > 0) parts.push_back(GetString(STR_STATION_VIEW_STAFF_PASSENGERS, view->passengers));
	if (view->tonnes > 0) parts.push_back(GetString(STR_STATION_VIEW_STAFF_FREIGHT, view->tonnes));
	if (view->mechanics > 0) parts.push_back(GetString(STR_STATION_VIEW_STAFF_HANGAR, view->staff.vehicles));
	std::string facilities;
	for (size_t i = 0; i < parts.size(); i++) {
		if (i == 0) {
			facilities = parts[i];
			continue;
		}
		facilities = GetString(i + 1 == parts.size() ? STR_STATION_VIEW_STAFF_LIST_LAST : STR_STATION_VIEW_STAFF_LIST, facilities, parts[i]);
	}
	if (view->staff.jobs == 0) return PeepStaffTooltip(GetEncodedString(STR_STATION_VIEW_STAFF_TOOLTIP_NO_JOBS, view->speed_percent), view->staff);
	return PeepStaffTooltip(GetEncodedString(STR_STATION_VIEW_STAFF_TOOLTIP, view->speed_percent, view->staff.jobs, facilities), view->staff);
}

struct StationViewWindow : public Window {
	/**
	 * A row being displayed in the cargo view (as opposed to being "hidden" behind a plus sign).
	 */
	struct RowDisplay {
		RowDisplay(CargoDataEntry *f, StationID n) : filter(f), next_station(n) {}
		RowDisplay(CargoDataEntry *f, CargoType n) : filter(f), next_cargo(n) {}

		/**
		 * Parent of the cargo entry belonging to the row.
		 */
		CargoDataEntry *filter;
		union {
			/**
			 * ID of the station belonging to the entry actually displayed if it's to/from/via.
			 */
			StationID next_station;

			/**
			 * ID of the cargo belonging to the entry actually displayed if it's cargo.
			 */
			CargoType next_cargo;
		};
	};

	typedef std::vector<RowDisplay> CargoDataVector;

	static const int NUM_COLUMNS = 4; ///< Number of "columns" in the cargo view: cargo, from, via, to

	/**
	 * Type of data invalidation.
	 */
	enum Invalidation : uint16_t {
		INV_FLOWS = 0x100, ///< The planned flows have been recalculated and everything has to be updated.
		INV_CARGO = 0x200  ///< Some cargo has been added or removed.
	};

	/**
	 * Type of grouping used in each of the "columns".
	 */
	enum Grouping : uint8_t {
		GR_SOURCE,      ///< Group by source of cargo ("from").
		GR_NEXT,        ///< Group by next station ("via").
		GR_DESTINATION, ///< Group by estimated final destination ("to").
		GR_CARGO,       ///< Group by cargo type.
	};

	/**
	 * Display mode of the cargo view.
	 */
	enum Mode : uint8_t {
		MODE_WAITING, ///< Show cargo waiting at the station.
		MODE_PLANNED  ///< Show cargo planned to pass through the station.
	};

	uint expand_shrink_width = 0; ///< The width allocated to the expand/shrink 'button'
	int rating_lines = RATING_LINES; ///< Number of lines in the cargo ratings view.
	int accepts_lines = ACCEPTS_LINES; ///< Number of lines in the accepted cargo view.
	int vehicle_lines = 1; ///< Most rows the vehicles block showed, which it keeps while open.
	uint vehicle_name_width = 0; ///< Widest vehicle name the vehicles block drew.
	uint vehicle_cargo_width = 0; ///< Widest cargo name the vehicles block drew.
	std::vector<VehicleID> vehicle_rows; ///< The vehicles the block drew, top to bottom, for clicks and tooltips.
	/** A row of a cargo block in the accepts view: an industry the station sends a cargo to or takes one from, with its switch. */
	struct TradeRow {
		int top;
		CargoType cargo;
		IndustryID industry;
		bool supplier; ///< Whether the industry sends the cargo into the station, else it takes it.
	};
	mutable std::vector<TradeRow> trade_rows; ///< The rows the accepts view drew, for clicks and tooltips.
	/* Dirtying the block at each loading round repaints the whole window, so the block refreshes on its own clock instead. */
	const IntervalTimer<TimerWindow> vehicles_interval = {TimeType::Milliseconds(1000), [this](auto) { this->SetWidgetDirty(WID_SV_VEHICLES); }};
	int line_height = 0; ///< Height of a cargo line.
	static constexpr uint UNITS_PER_ICON = 10; ///< Waiting cargo each icon of a row stands for.
	Dimension cargo_icon_size{}; ///< Size of largest cargo icon.
	Scrollbar *vscroll = nullptr;

	/* Height of the #WID_SV_ACCEPT_RATING_LIST widget for different views. */
	static constexpr uint RATING_LINES = 13; ///< Height in lines of the cargo ratings view.
	static constexpr uint ACCEPTS_LINES = 3; ///< Height in lines of the accepted cargo view.
	static constexpr int VEHICLE_ROWS = 6; ///< Vehicle rows the vehicles block shows before it sums the rest.

	/** Names of the sorting options in the dropdown. */
	static inline const StringID sort_names[] = {
		STR_STATION_VIEW_WAITING_STATION,
		STR_STATION_VIEW_WAITING_AMOUNT,
		STR_STATION_VIEW_PLANNED_STATION,
		STR_STATION_VIEW_PLANNED_AMOUNT,
	};
	/** Names of the grouping options in the dropdown. */
	static inline const StringID group_names[] = {
		STR_STATION_VIEW_GROUP_S_V_D,
		STR_STATION_VIEW_GROUP_S_D_V,
		STR_STATION_VIEW_GROUP_V_S_D,
		STR_STATION_VIEW_GROUP_V_D_S,
		STR_STATION_VIEW_GROUP_D_S_V,
		STR_STATION_VIEW_GROUP_D_V_S,
	};

	/**
	 * Sort types of the different 'columns'.
	 * In fact only CargoSortType::Count and CargoSortType::AsGrouping are active and you can only
	 * sort all the columns in the same way. The other options haven't been
	 * included in the GUI due to lack of space.
	 */
	std::array<CargoSortType, NUM_COLUMNS> sortings{};

	/** Sort order (ascending/descending) for the 'columns'. */
	std::array<SortOrder, NUM_COLUMNS> sort_orders{};

	int scroll_to_row = INT_MAX;                 ///< If set, scroll the main viewport to the station pointed to by this row.
	int grouping_index = 0;                      ///< Currently selected entry in the grouping drop down.
	int ratings_list_y = 0;                      ///< Y coordinate of first line in station ratings panel.
	uint64_t widest_supply = 999;                ///< Largest daily supply the rating rows were sized for, all nines, grown as supply passes it.
	CargoTypes sized_ratings{};                  ///< Cargos whose rating rows the width was last sized for.
	uint fitted_width = 0;                       ///< Panel width a rating row drawn wider than its room asked for, since a unit conversion can draw wider digits than all nines.
	Mode current_mode{};                         ///< Currently selected display mode of cargo view.
	std::array<Grouping, NUM_COLUMNS> groupings; ///< Grouping modes for the different columns.

	CargoDataEntry expanded_rows{}; ///< Parent entry of currently expanded rows.
	CargoDataVector displayed_rows{}; ///< Parent entry of currently displayed rows (including collapsed ones).

	bool place_object_active = false;

	StationViewWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		const Station *st = Station::Get(window_number);
		this->CreateNestedTree();
		this->GetWidget<NWidgetStacked>(WID_SV_CLOSE_AIRPORT_SEL)->SetDisplayedPlane(st->facilities.Test(StationFacility::Airport) ? 0 : SZSP_NONE);
		/* A neutral station never employs anyone. */
		this->GetWidget<NWidgetStacked>(WID_SV_STAFF_SEL)->SetDisplayedPlane(Company::IsValidID(st->owner) ? 0 : SZSP_HORIZONTAL);
		this->UpdateBuiltForRow(st);
		this->vscroll = this->GetScrollbar(WID_SV_SCROLLBAR);
		/* Nested widget tree creation is done in two steps to ensure that this->GetWidget<NWidgetCore>(WID_SV_ACCEPTS_RATINGS) exists in UpdateWidgetSize(). */
		this->FinishInitNested(window_number);

		this->groupings[0] = GR_CARGO;
		this->sortings[0] = CargoSortType::AsGrouping;
		this->SelectGroupBy(_settings_client.gui.station_gui_group_order);
		this->SelectSortBy(_settings_client.gui.station_gui_sort_by);
		this->sort_orders[0] = SO_ASCENDING;
		this->SelectSortOrder((SortOrder)_settings_client.gui.station_gui_sort_order);
		this->owner = st->owner;
		ZoningStationWindowOpenClose(st);
	}

	void OnInit() override
	{
		this->cargo_icon_size = GetLargestCargoIconSize();
		this->line_height = std::max<int>(GetCharacterHeight(FontSize::Normal), this->cargo_icon_size.height);
		this->expand_shrink_width = std::max(GetCharacterWidth(FontSize::Normal, '-'), GetCharacterWidth(FontSize::Normal, '+'));

		const Station *st = Station::Get(this->window_number);
		SetWidgetDisabledState(WID_SV_HISTORY, st->station_cargo_history_cargoes.None());
	}

	void Close([[maybe_unused]] int data = 0) override
	{
		ZoningStationWindowOpenClose(Station::Get(window_number));
		CloseWindowById(WindowClass::TrainList,       VehicleListIdentifier(VehicleListType::Station, VehicleType::Train,    this->owner, this->window_number).ToWindowNumber(), false);
		CloseWindowById(WindowClass::RoadVehicleList, VehicleListIdentifier(VehicleListType::Station, VehicleType::Road,     this->owner, this->window_number).ToWindowNumber(), false);
		CloseWindowById(WindowClass::ShipList,        VehicleListIdentifier(VehicleListType::Station, VehicleType::Ship,     this->owner, this->window_number).ToWindowNumber(), false);
		CloseWindowById(WindowClass::AircraftList,    VehicleListIdentifier(VehicleListType::Station, VehicleType::Aircraft, this->owner, this->window_number).ToWindowNumber(), false);

		SetViewportCatchmentStation(Station::Get(this->window_number), false);
		this->Window::Close();
	}

	/**
	 * Show a certain cargo entry characterized by source/next/dest station, cargo type and amount of cargo at the
	 * right place in the cargo view. I.e. update as many rows as are expanded following that characterization.
	 * @param data Root entry of the tree.
	 * @param cargo Cargo type of the entry to be shown.
	 * @param source Source station of the entry to be shown.
	 * @param next Next station the cargo to be shown will visit.
	 * @param dest Final destination of the cargo to be shown.
	 * @param count Amount of cargo to be shown.
	 */
	void ShowCargo(CargoDataEntry *data, CargoType cargo, StationID source, StationID next, StationID dest, uint count)
	{
		if (count == 0) return;
		const CargoDataEntry *expand = &this->expanded_rows;
		for (int i = 0; i < NUM_COLUMNS && expand != nullptr; ++i) {
			switch (groupings[i]) {
				case GR_CARGO:
					assert(i == 0);
					data = &data->InsertOrRetrieve(cargo);
					expand = expand->Retrieve(cargo);
					break;
				case GR_SOURCE:
					data = &data->InsertOrRetrieve(source);
					expand = expand->Retrieve(source);
					break;
				case GR_NEXT:
					data = &data->InsertOrRetrieve(next);
					expand = expand->Retrieve(next);
					break;
				case GR_DESTINATION:
					data = &data->InsertOrRetrieve(dest);
					expand = expand->Retrieve(dest);
					break;
			}
		}
		data->Update(count);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_SV_WAITING:
				fill.height = resize.height = this->line_height;
				size.height = 4 * resize.height + padding.height;
				break;

			case WID_SV_VEHICLES:
				size.height = (1 + this->vehicle_lines) * GetCharacterHeight(FontSize::Normal) + padding.height;
				break;

			case WID_SV_STAFF:
				size.height = GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.framerect.Vertical();
				break;

			case WID_SV_ACCEPT_RATING_LIST: {
				size.height = ((this->GetWidget<NWidgetCore>(WID_SV_ACCEPTS_RATINGS)->GetString() == STR_STATION_VIEW_RATINGS_BUTTON) ? this->accepts_lines : this->rating_lines) * GetCharacterHeight(FontSize::Normal) + padding.height;
				/* Rating rows fit the widest daily supply shown yet with any band at 100%, in both views, so the window keeps its width as they change. */
				size.width = std::max(size.width, this->fitted_width);
				const Station *st = Station::Get(this->window_number);
				this->widest_supply = std::max(this->widest_supply, WidestSupply(st));
				this->sized_ratings = RatedCargos(st);
				for (const CargoSpec *cs : _sorted_standard_cargo_specs) {
					if (!this->sized_ratings.Test(cs->Index())) continue;
					for (StringID band = STR_CARGO_RATING_APPALLING; band <= STR_CARGO_RATING_OUTSTANDING; band++) {
						const std::string widest = GetString(STR_STATION_VIEW_CARGO_SUPPLY_RATING_DAILY, cs->name, cs->Index(), this->widest_supply, band, 100);
						const uint row = GetStringBoundingBox(widest).width;
						size.width = std::max<uint>(size.width, WidgetDimensions::scaled.hsep_indent + row + WidgetDimensions::scaled.framerect.Horizontal());
					}
				}
				break;
			}

			case WID_SV_GROUP_BY:
			case WID_SV_SORT_BY: {
				uint width = 0;
				for (StringID str : StationViewWindow::group_names) {
					width = std::max(width, GetStringBoundingBox(str).width);
				}
				for (StringID str : StationViewWindow::sort_names) {
					width = std::max(width, GetStringBoundingBox(str).width);
				}
				size.width = width + padding.width;
				break;
			}
		}
	}

	bool OnTooltip(Point pt, WidgetID widget, TooltipCloseCondition close_cond) override
	{
		if (widget == WID_SV_RENAME) {
			GuiShowTooltips(this, GetEncodedString(STR_STATION_VIEW_RENAME_TOOLTIP_EXTRA, STR_STATION_VIEW_EDIT_TOOLTIP, STR_BUTTON_DEFAULT), close_cond);
			return true;
		}

		if (widget == WID_SV_STAFF) {
			GuiShowTooltips(this, StaffTooltip(PeepStationStaff(this->window_number)), close_cond);
			return true;
		}

		if (widget == WID_SV_VEHICLES) {
			const Vehicle *v = this->VehicleAtRow(pt.y);
			if (v == nullptr) return false;
			GuiShowTooltips(this, GetEncodedString(STR_JUST_RAW_STRING, GetLoadingStatus(v).StatusText()), close_cond);
			return true;
		}

		if (widget == WID_SV_ACCEPT_RATING_LIST && this->GetWidget<NWidgetCore>(WID_SV_ACCEPTS_RATINGS)->GetString() == STR_STATION_VIEW_RATINGS_BUTTON) {
			const TradeRow *row = this->TradeRowAt(pt.y);
			if (row == nullptr) return false;
			GuiShowTooltips(this, GetEncodedString(row->supplier ? STR_STATION_VIEW_SUPPLIER_TOOLTIP : STR_STATION_VIEW_TAKER_TOOLTIP), close_cond);
			return true;
		}

		if (widget != WID_SV_ACCEPT_RATING_LIST || this->GetWidget<NWidgetCore>(WID_SV_ACCEPTS_RATINGS)->GetString() == STR_STATION_VIEW_RATINGS_BUTTON ||
				_settings_client.gui.station_rating_tooltip_mode == SRTM_OFF) {
			return false;
		}

		int ofs_y = pt.y - this->ratings_list_y;
		if (ofs_y < 0) return false;

		const Station *st = Station::Get(this->window_number);
		for (const CargoSpec *cs : _sorted_standard_cargo_specs) {
			const GoodsEntry *ge = &st->goods[cs->Index()];
			if (!ge->HasRating() && ge->IsSupplyAllowed()) continue;
			ofs_y -= GetCharacterHeight(FontSize::Normal);
			if (ofs_y < 0) {
				if (ge->HasRating()) GuiShowStationRatingTooltip(this, st, cs);
				break;
			}
		}

		return true;
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_SV_STAFF) return;
		const std::optional<PeepStationStaffView> view = PeepStationStaff(this->window_number);
		const PeepStaffView staff = view.has_value() ? view->staff : PeepStaffView{};
		DrawPeepStaff(r.Shrink(WidgetDimensions::scaled.framerect), STR_STATION_VIEW_STAFF, STR_DEPOT_WORKERS_SPLIT, STR_DEPOT_WORKERS_SPLIT_STARTING, staff);
	}

	void OnPaint() override
	{
		const Station *st = Station::Get(this->window_number);
		if (this->UpdateBuiltForRow(st)) {
			this->ReInit();
			return;
		}
		CargoDataEntry cargo;
		BuildCargoList(&cargo, st);

		this->vscroll->SetCount(cargo.GetNumChildren()); // update scrollbar

		EnumBitSet<VehicleType, uint8_t> have_veh_types{};
		IterateOrderRefcountMapForDestinationID(st->index, [&](CompanyID cid, OrderType order_type, VehicleType veh_type, uint32_t refcount) {
			have_veh_types.Set(veh_type);
			return true;
		});

		/* disable some buttons */
		this->SetWidgetDisabledState(WID_SV_RENAME,   st->owner != _local_company);
		this->SetWidgetDisabledState(WID_SV_BUILT_FOR, st->owner != _local_company);
		this->SetWidgetDisabledState(WID_SV_TRAINS,   !st->facilities.Test(StationFacility::Train) && !have_veh_types.Test(VehicleType::Train));
		this->SetWidgetDisabledState(WID_SV_ROADVEHS, !st->facilities.Test(StationFacility::TruckStop) && !st->facilities.Test(StationFacility::BusStop) && !have_veh_types.Test(VehicleType::Road));
		this->SetWidgetDisabledState(WID_SV_SHIPS,    !st->facilities.Test(StationFacility::Dock) && !have_veh_types.Test(VehicleType::Ship));
		this->SetWidgetDisabledState(WID_SV_PLANES,   !st->facilities.Test(StationFacility::Airport) && !have_veh_types.Test(VehicleType::Aircraft));
		this->SetWidgetDisabledState(WID_SV_CLOSE_AIRPORT, !st->facilities.Test(StationFacility::Airport) || st->owner != _local_company || st->owner == OWNER_NONE); // Also consider SE, where _local_company == OWNER_NONE
		this->SetWidgetLoweredState(WID_SV_CLOSE_AIRPORT, st->facilities.Test(StationFacility::Airport) && st->airport.blocks.Test(AirportBlock::AirportClosed));

		extern const Station *_viewport_highlight_station;
		this->SetWidgetDisabledState(WID_SV_CATCHMENT, st->facilities.None());
		this->SetWidgetLoweredState(WID_SV_CATCHMENT, _viewport_highlight_station == st);

		this->DrawWidgets();

		if (!this->IsShaded()) {
			/* A bigger supply or a newly rated cargo can need a wider rating row. */
			if (WidestSupply(st) > this->widest_supply || !this->sized_ratings.All(RatedCargos(st))) {
				this->ReInit();
				return;
			}

			const int vehicle_rows = VehicleBlockRows(st);
			if (vehicle_rows > this->vehicle_lines) {
				this->vehicle_lines = vehicle_rows;
				this->ReInit();
				return;
			}
			this->DrawVehicles(st, this->GetWidget<NWidgetBase>(WID_SV_VEHICLES)->GetCurrentRect());

			/* Draw 'accepted cargo' or 'cargo ratings'. */
			const NWidgetBase *wid = this->GetWidget<NWidgetBase>(WID_SV_ACCEPT_RATING_LIST);
			const Rect r = wid->GetCurrentRect();
			if (this->GetWidget<NWidgetCore>(WID_SV_ACCEPTS_RATINGS)->GetString() == STR_STATION_VIEW_RATINGS_BUTTON) {
				int lines = this->DrawAcceptedCargo(r);
				if (lines > this->accepts_lines) { // Resize the widget, and perform re-initialization of the window.
					this->accepts_lines = lines;
					this->ReInit();
					return;
				}
			} else {
				int lines = this->DrawCargoRatings(r);
				if (lines > this->rating_lines || this->fitted_width > static_cast<uint>(r.Width())) { // Resize the widget, and perform re-initialization of the window.
					this->rating_lines = std::max(this->rating_lines, lines);
					this->ReInit();
					return;
				}
			}

			/* Draw arrow pointing up/down for ascending/descending sorting */
			this->DrawSortButton(WID_SV_SORT_ORDER, sort_orders[1] != SO_ASCENDING);

			int pos = this->vscroll->GetPosition();

			int maxrows = this->vscroll->GetCapacity();

			displayed_rows.clear();

			/* Draw waiting cargo. */
			NWidgetBase *nwi = this->GetWidget<NWidgetBase>(WID_SV_WAITING);
			Rect waiting_rect = nwi->GetCurrentRect().Shrink(WidgetDimensions::scaled.framerect);
			this->DrawEntries(cargo, waiting_rect, pos, maxrows, 0);
			scroll_to_row = INT_MAX;
		}
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_SV_CAPTION) {
			const Station *st = Station::Get(this->window_number);
			return GetString(STR_STATION_VIEW_CAPTION, st->index, st->facilities);
		}
		if (widget == WID_SV_BUILT_FOR) {
			const IndustryID built_for = Station::Get(this->window_number)->built_for;
			return built_for == IndustryID::Invalid() ? GetString(STR_STATION_VIEW_BUILT_FOR_NONE) : GetString(STR_STATION_VIEW_BUILT_FOR, built_for);
		}

		return this->Window::GetWidgetString(widget, stringid);
	}

	/**
	 * Build up the cargo view for PLANNED mode and a specific cargo. Every
	 * route in the link graph that passes or ends here is shown by its
	 * origin, the next hop after this station and its destination.
	 * @param cargo Cargo to show.
	 * @param entry The CargoDataEntry to save the results in.
	 */
	void BuildFlowList(CargoType cargo, CargoDataEntry *entry)
	{
		ForEachRouteThrough(this->window_number, cargo, StationID::Invalid(), [&](StationID origin, StationID next, const CargoRoute &route) {
			this->ShowCargo(entry, cargo, origin, next, route.Destination(), route.flow);
		});
	}

	/**
	 * Build up the cargo view for WAITING mode and a specific cargo.
	 * @param cargo Cargo to show.
	 * @param packets The current station's cargo list for that cargo.
	 * @param entry The CargoDataEntry to save the result in.
	 */
	void BuildCargoList(CargoType cargo, const StationCargoList &packets, CargoDataEntry *entry)
	{
		for (StationCargoList::ConstIterator it = packets.Packets()->begin(); it != packets.Packets()->end(); it++) {
			const CargoPacket *cp = *it;
			this->ShowCargo(entry, cargo, cp->GetFirstStation(), it.GetKey(), cp->GetDestination(), cp->Count());
		}
		this->ShowCargo(entry, cargo, NEW_STATION, NEW_STATION, NEW_STATION, packets.ReservedCount());
	}

	/**
	 * Build up the cargo view for all cargoes.
	 * @param entry The root cargo entry to save all results in.
	 * @param st The station to calculate the cargo view from.
	 */
	void BuildCargoList(CargoDataEntry *entry, const Station *st)
	{
		for (CargoType cargo : EnumRange(NUM_CARGO)) {
			if (this->current_mode == MODE_WAITING) {
				this->BuildCargoList(cargo, st->goods[cargo].ConstCargoList(), entry);
			} else {
				this->BuildFlowList(cargo, entry);
			}
		}
	}

	/**
	 * Mark a specific row, characterized by its CargoDataEntry, as expanded.
	 * @param entry The row to be marked as expanded.
	 */
	void SetDisplayedRow(const CargoDataEntry &entry)
	{
		std::vector<StationID> stations;
		const CargoDataEntry *parent = entry.GetParent();
		if (parent->GetParent() == nullptr) {
			this->displayed_rows.push_back(RowDisplay(&this->expanded_rows, entry.GetCargo()));
			return;
		}

		StationID next = entry.GetStation();
		while (parent->GetParent()->GetParent() != nullptr) {
			stations.push_back(parent->GetStation());
			parent = parent->GetParent();
		}

		CargoType cargo = parent->GetCargo();
		CargoDataEntry *filter = this->expanded_rows.Retrieve(cargo);
		while (!stations.empty()) {
			filter = filter->Retrieve(stations.back());
			stations.pop_back();
		}

		this->displayed_rows.push_back(RowDisplay(filter, next));
	}

	/**
	 * Select the correct string for an entry referring to the specified station.
	 * @param station Station the entry is showing cargo for.
	 * @param here String to be shown if the entry refers to the same station as this station GUI belongs to.
	 * @param other_station String to be shown if the entry refers to a specific other station.
	 * @param any String to be shown if the entry refers to "any station".
	 * @return One of the three given strings or STR_STATION_VIEW_RESERVED, depending on what station the entry refers to.
	 */
	StringID GetEntryString(StationID station, StringID here, StringID other_station, StringID any) const
	{
		if (station == this->window_number) {
			return here;
		} else if (station == StationID::Invalid()) {
			return any;
		} else if (station == NEW_STATION) {
			return STR_STATION_VIEW_RESERVED;
		} else {
			return other_station;
		}
	}

	StringID GetGroupingString(Grouping grouping, StationID station) const
	{
		switch (grouping) {
			case GR_SOURCE: return this->GetEntryString(station, STR_STATION_VIEW_FROM_HERE, STR_STATION_VIEW_FROM, STR_STATION_VIEW_FROM_ANY);
			case GR_NEXT: return this->GetEntryString(station, STR_STATION_VIEW_VIA_HERE, STR_STATION_VIEW_VIA, STR_STATION_VIEW_VIA_ANY);
			case GR_DESTINATION: return this->GetEntryString(station, STR_STATION_VIEW_TO_HERE, STR_STATION_VIEW_TO, STR_STATION_VIEW_TO_ANY);
			default: NOT_REACHED();
		}
	}

	/**
	 * Determine if we need to show the special "non-stop" string.
	 * @param cd Entry we are going to show.
	 * @param station Station the entry refers to.
	 * @param column The "column" the entry will be shown in.
	 * @return either STR_STATION_VIEW_VIA or STR_STATION_VIEW_NONSTOP.
	 */
	StringID SearchNonStop(CargoDataEntry &cd, StationID station, int column)
	{
		assert(column < NUM_COLUMNS);
		CargoDataEntry *parent = cd.GetParent();
		for (int i = column - 1; i > 0; --i) {
			if (this->groupings[i] == GR_DESTINATION) {
				if (parent->GetStation() == station) {
					return STR_STATION_VIEW_NONSTOP;
				} else {
					return STR_STATION_VIEW_VIA;
				}
			}
			parent = parent->GetParent();
		}

		if (column < NUM_COLUMNS - 1 && this->groupings[column + 1] == GR_DESTINATION) {
			CargoDataSet::iterator begin = cd.Begin();
			CargoDataSet::iterator end = cd.End();
			if (begin != end && ++(cd.Begin()) == end && (*(begin))->GetStation() == station) {
				return STR_STATION_VIEW_NONSTOP;
			} else {
				return STR_STATION_VIEW_VIA;
			}
		}

		return STR_STATION_VIEW_VIA;
	}

	/**
	* Draw icons of waiting cargo.
	* @param cargo type of cargo
	* @param waiting number of waiting units
	* @param r Rect to draw within
	*/
	void DrawCargoIcons(CargoType cargo, uint waiting, const Rect &r) const
	{
		const int width = this->cargo_icon_size.width;
		uint num = std::min<uint>((waiting + UNITS_PER_ICON / 2) / UNITS_PER_ICON, r.Width() / width);
		if (num == 0) return;

		SpriteID sprite = CargoSpec::Get(cargo)->GetCargoIcon();
		const ZoomLevel zoom = GetCargoIconRowZoom();

		int x = _current_text_dir == TD_RTL ? r.left : r.right - num * width;
		int y = CentreBounds(r.top, r.bottom, this->cargo_icon_size.height);
		do {
			DrawSprite(sprite, PAL_NONE, x, y, nullptr, zoom);
			x += width;
		} while (--num);
	}

	/**
	 * Draw the given cargo entries in the station GUI.
	 * @param entry Root entry for all cargo to be drawn.
	 * @param r Screen rectangle to draw into.
	 * @param pos Current row to be drawn to (counted down from 0 to -maxrows, same as vscroll->GetPosition()).
	 * @param maxrows Maximum row to be drawn.
	 * @param column Current "column" being drawn.
	 * @param cargo Current cargo being drawn (if cargo column has been passed).
	 * @return row (in "pos" counting) after the one we have last drawn to.
	 */
	int DrawEntries(CargoDataEntry &entry, const Rect &r, int pos, int maxrows, int column, CargoType cargo = INVALID_CARGO)
	{
		assert(column < NUM_COLUMNS);
		if (this->sortings[column] == CargoSortType::AsGrouping) {
			if (this->groupings[column] != GR_CARGO) {
				entry.Resort(CargoSortType::StationString, this->sort_orders[column]);
			}
		} else {
			entry.Resort(CargoSortType::Count, this->sort_orders[column]);
		}
		int text_y_offset = (this->line_height - GetCharacterHeight(FontSize::Normal)) / 2;
		for (CargoDataSet::iterator i = entry.Begin(); i != entry.End(); ++i) {
			CargoDataEntry &cd = **i;

			const Grouping grouping = this->groupings[column];
			if (grouping == GR_CARGO) cargo = cd.GetCargo();

			if (pos > -maxrows && pos <= 0) {
				StringID str = STR_EMPTY;
				StationID station = StationID::Invalid();
				int y = r.top - pos * this->line_height;
				if (this->groupings[column] == GR_CARGO) {
					str = STR_STATION_VIEW_WAITING_CARGO;
					this->DrawCargoIcons(cd.GetCargo(), cd.GetCount(), Rect(r.left + this->expand_shrink_width, y, r.right - this->expand_shrink_width, y + this->line_height - 1));
				} else {
					station = cd.GetStation();
					str = this->GetGroupingString(grouping, station);
					if (grouping == GR_NEXT && str == STR_STATION_VIEW_VIA) str = this->SearchNonStop(cd, station, column);

					if (pos == -this->scroll_to_row && Station::IsValidID(station)) {
						ScrollMainWindowToTile(Station::Get(station)->xy);
					}
				}

				bool rtl = _current_text_dir == TD_RTL;
				Rect text = r.Indent(column * WidgetDimensions::scaled.hsep_indent, rtl).Indent(this->expand_shrink_width, !rtl);
				Rect shrink = r.WithWidth(this->expand_shrink_width, !rtl);

				DrawString(text.left, text.right, y + text_y_offset, GetString(str, cargo, cd.GetCount(), station));

				if (column < NUM_COLUMNS - 1) {
					std::string_view sym;
					if (cd.GetNumChildren() > 0) {
						sym = "-";
					} else if (str != STR_STATION_VIEW_RESERVED) {
						sym = "+";
					}
					if (!sym.empty()) DrawString(shrink.left, shrink.right, y + text_y_offset, sym, TextColour::Yellow);
				}
				this->SetDisplayedRow(cd);
			}
			--pos;
			if (column < NUM_COLUMNS - 1) {
				pos = this->DrawEntries(cd, r, pos, maxrows, column + 1, cargo);
			}
		}
		return pos;
	}

	/** Lines the vehicles block needs below its heading: a row per vehicle up to #VEHICLE_ROWS and one that sums the rest, or the one "none" row. */
	static int VehicleBlockRows(const Station *st)
	{
		const int count = static_cast<int>(st->loading_vehicles.size());
		if (count > VEHICLE_ROWS) return VEHICLE_ROWS + 1;
		return std::max(count, 1);
	}

	/** The vehicle drawn in the vehicles block's row at window coordinate @p y, if it is still at the station. */
	const Vehicle *VehicleAtRow(int y) const
	{
		const NWidgetBase *nwid = this->GetWidget<NWidgetBase>(WID_SV_VEHICLES);
		const int offset = y - nwid->pos_y - WidgetDimensions::scaled.framerect.top;
		const int row = offset / GetCharacterHeight(FontSize::Normal) - 1;
		if (offset < 0 || row < 0 || row >= static_cast<int>(this->vehicle_rows.size())) return nullptr;
		const Vehicle *v = Vehicle::GetIfValid(this->vehicle_rows[row]);
		const Station *st = Station::Get(this->window_number);
		if (v == nullptr || std::ranges::find(st->loading_vehicles, v) == st->loading_vehicles.end()) return nullptr;
		return v;
	}

	/**
	 * Draw the vehicles at the station in the #WID_SV_VEHICLES widget: name, cargo, fill and why each waits, its state in the state's colour.
	 * @param st The station.
	 * @param r Rectangle of the widget.
	 */
	void DrawVehicles(const Station *st, const Rect &r)
	{
		const bool rtl = _current_text_dir == TD_RTL;
		const int line = GetCharacterHeight(FontSize::Normal);
		const int gap = WidgetDimensions::scaled.hsep_wide;
		Rect tr = r.Shrink(WidgetDimensions::scaled.framerect);
		DrawString(tr, STR_STATION_VIEW_VEHICLES_HERE);
		tr.top += line;
		this->vehicle_rows.clear();
		if (st->loading_vehicles.empty()) {
			DrawString(tr.Indent(WidgetDimensions::scaled.hsep_indent, rtl), STR_STATION_VIEW_VEHICLES_NONE, TextColour::Grey);
			return;
		}

		const size_t shown = std::min<size_t>(st->loading_vehicles.size(), VEHICLE_ROWS);
		for (size_t i = 0; i < shown; i++) {
			const Vehicle *v = st->loading_vehicles[i];
			this->vehicle_rows.push_back(v->index);
			this->vehicle_name_width = std::max(this->vehicle_name_width, GetStringBoundingBox(GetString(STR_STATION_VIEW_VEHICLE_NAME, v->index)).width);
		}
		const uint fill_width = GetStringBoundingBox(GetString(STR_STATION_VIEW_VEHICLE_FILL, 100)).width;
		const Rect rows = tr.Indent(WidgetDimensions::scaled.hsep_indent, rtl);
		const int name_width = std::min<int>(this->vehicle_name_width, rows.Width() / 3);

		for (VehicleID id : this->vehicle_rows) {
			const Vehicle *v = Vehicle::Get(id);
			const LoadingStatus status = GetLoadingStatus(v);
			const std::string cargo_name = IsValidCargoType(status.cargo) ? GetString(STR_STATION_VIEW_VEHICLE_CARGO, CargoSpec::Get(status.cargo)->name) : std::string{};
			this->vehicle_cargo_width = std::max(this->vehicle_cargo_width, GetStringBoundingBox(cargo_name).width);
			const Rect row = rows.WithY(tr.top, tr.top + line - 1);
			const Rect name_rect = row.WithWidth(name_width, rtl);
			const Rect cargo_rect = row.Indent(name_width + gap, rtl).WithWidth(this->vehicle_cargo_width, rtl);
			const Rect fill_rect = row.Indent(name_width + gap + this->vehicle_cargo_width + gap, rtl).WithWidth(fill_width, rtl);
			const Rect state_rect = row.Indent(name_width + gap + this->vehicle_cargo_width + gap + fill_width + gap, rtl);
			DrawString(name_rect, GetString(STR_STATION_VIEW_VEHICLE_NAME, v->index));
			DrawString(cargo_rect, cargo_name);
			DrawString(fill_rect, GetString(STR_STATION_VIEW_VEHICLE_FILL, status.percent), TextColour::FromString, AlignmentH::End);
			DrawString(state_rect, status.RowText(), status.Colour());
			tr.top += line;
		}

		const size_t rest = st->loading_vehicles.size() - shown;
		if (rest > 0) DrawString(rows.WithY(tr.top, tr.top + line - 1), GetString(STR_STATION_VIEW_VEHICLES_MORE, rest));
	}

	/**
	 * Draw accepted cargo in the #WID_SV_ACCEPT_RATING_LIST widget.
	 * @param r Rectangle of the widget.
	 * @return Number of lines needed for drawing the accepted cargo.
	 */
	int DrawAcceptedCargo(const Rect &r) const
	{
		const Station *st = Station::Get(this->window_number);
		Rect tr = r.Shrink(WidgetDimensions::scaled.framerect);

		const std::string also_serves = AlsoServesNames(st);
		if (!also_serves.empty()) tr.top = DrawStringMultiLine(tr.left, tr.right, tr.top, INT32_MAX, GetString(STR_STATION_VIEW_ALSO_SERVES, also_serves));
		tr.top = DrawStringMultiLine(tr.left, tr.right, tr.top, INT32_MAX, GetString(STR_STATION_VIEW_ACCEPTS_CARGO, GetAcceptanceMask(st)));
		tr.top = DrawStringMultiLine(tr.left, tr.right, tr.top, INT32_MAX, GetString(STR_STATION_VIEW_SUPPLIES_CARGO, GetCatchmentSupplyMask(st)));
		tr.top = DrawBerthDraft(st, tr);
		const int bottom = this->DrawTradeBlocks(st, tr);
		return CeilDiv(bottom - r.top - WidgetDimensions::scaled.framerect.top, GetCharacterHeight(FontSize::Normal));
	}

	/** Draw the deepest draft the berths of @p st take, for a station with a dock or quay, from the top of @p tr. @return The new top. */
	static int DrawBerthDraft(const Station *st, const Rect &tr)
	{
		if (!st->facilities.Test(StationFacility::Dock)) return tr.top;
		const std::optional<uint8_t> draft = StationBerthDraft(st);
		if (!draft.has_value()) return tr.top;
		const std::string text = *draft == WATER_DEPTH_MAX ? GetString(STR_STATION_VIEW_BERTH_DRAFT_ANY) : GetString(STR_STATION_VIEW_BERTH_DRAFT, *draft, 1);
		return DrawStringMultiLine(tr.left, tr.right, tr.top, INT32_MAX, text);
	}

	/** Whether the station window shows the For dropdown: at a company station that reaches an industry (DESIGN.md Freight reach of a stop). */
	static bool ShowsBuiltFor(const Station *st)
	{
		return st->industry == nullptr && !ReachedIndustries(st).empty();
	}

	/** Shows or hides the For dropdown to match ShowsBuiltFor. @return Whether it changed, so the window needs a ReInit. */
	bool UpdateBuiltForRow(const Station *st)
	{
		const int plane = ShowsBuiltFor(st) ? 0 : SZSP_HORIZONTAL;
		NWidgetStacked *selection = this->GetWidget<NWidgetStacked>(WID_SV_BUILT_FOR_SEL);
		if (selection->shown_plane == plane) return false;
		selection->SetDisplayedPlane(plane);
		return true;
	}

	/** The names of the industries @p st serves for some cargo besides the one it is built for, for the Also serves line, or empty. */
	static std::string AlsoServesNames(const Station *st)
	{
		if (st->industry != nullptr) return {};
		std::string names;
		for (IndustryID id : ReachedIndustries(st)) {
			if (id == st->built_for || !StationServesIndustry(st->index, Industry::Get(id))) continue;
			if (!names.empty()) names += GetListSeparator();
			names += GetString(STR_INDUSTRY_NAME, id);
		}
		return names;
	}

	/** A tile of @p industry, which the built-for command takes in place of its index. */
	static TileIndex IndustryTileOf(const Industry *industry)
	{
		for (TileIndex tile : industry->location) {
			if (IsTileType(tile, TileType::Industry) && GetIndustryIndex(tile) == industry->index) return tile;
		}
		return INVALID_TILE;
	}

	/** Industries near @p st that delivery hands @p cargo to, switched off ones included. */
	static std::vector<const Industry *> CargoTakers(const Station *st, CargoType cargo)
	{
		std::vector<const Industry *> takers;
		for (const auto &close_by : st->industries_near) {
			const Industry *ind = close_by.industry;
			if (ind->GetCargoAcceptedIndex(cargo) < 0) continue;
			if (ind->exclusive_supplier != INVALID_OWNER && ind->exclusive_supplier != st->owner) continue;
			takers.push_back(ind);
		}
		return takers;
	}

	/** Industries among @p reached that make @p cargo, so it enters the station unless switched off. */
	static std::vector<const Industry *> CargoSuppliers(const std::vector<IndustryID> &reached, CargoType cargo)
	{
		std::vector<const Industry *> suppliers;
		for (IndustryID id : reached) {
			const Industry *ind = Industry::Get(id);
			if (ind->GetCargoProducedIndex(cargo) >= 0) suppliers.push_back(ind);
		}
		return suppliers;
	}

	/** What a taker row says right of the industry's name: its need a day, or that it is switched off. */
	static std::string GetTakerNeedString(const Industry *ind, CargoType cargo, bool off)
	{
		if (off) return GetString(STR_STATION_VIEW_TAKER_OFF);
		const uint64_t need = PeepIndustryNeed(ind, ind->GetCargoAcceptedIndex(cargo));
		if (need == 0) return GetString(STR_STATION_VIEW_TAKER_NONE);
		return GetString(STR_STATION_VIEW_TAKER_NEED, cargo, PeepNeedUnits(need));
	}

	/** What a supplier row says right of the industry's name: what it made a day last month, as its window shows, or that it is switched off. */
	static std::string GetSupplierMakesString(const Industry *ind, CargoType cargo, bool off)
	{
		if (off) return GetString(STR_STATION_VIEW_TAKER_OFF);
		const uint64_t daily = PeepDayOfLastMonth(ind->Produced()[ind->GetCargoProducedIndex(cargo)].history[LAST_MONTH].production);
		if (daily == 0) return GetString(STR_STATION_VIEW_SUPPLIER_NONE);
		return GetString(STR_STATION_VIEW_SUPPLIER_MAKES, cargo, daily);
	}

	/**
	 * Draw under the Supplies line one block for each freight cargo two industries near @p st trade with it, or one it switched off, from the top of @p tr:
	 * the cargo's name, then a "from" row with a switch for each industry that sends it in and a "to" row for each that takes it
	 * (DESIGN.md Freight reach of a stop, docs/ui/freight-reach-views.md). The rows sit under the name, since industry names run long.
	 * @return The bottom of the last row.
	 */
	int DrawTradeBlocks(const Station *st, const Rect &tr) const
	{
		this->trade_rows.clear();
		const bool rtl = _current_text_dir == TD_RTL;
		const int line = GetCharacterHeight(FontSize::Normal);
		const Dimension box = maxdim(GetSpriteSize(SPR_BOX_EMPTY), GetSpriteSize(SPR_BOX_CHECKED));
		const int gap = WidgetDimensions::scaled.hsep_normal;
		const int indent = WidgetDimensions::scaled.hsep_indent;
		const int word_width = static_cast<int>(std::max(GetStringBoundingBox(STR_STATION_VIEW_TRADE_FROM).width, GetStringBoundingBox(STR_STATION_VIEW_TRADE_TO).width));
		const std::vector<IndustryID> reached = st->industry == nullptr ? ReachedIndustries(st) : std::vector<IndustryID>{};
		int top = tr.top;
		for (const CargoSpec *cs : _sorted_standard_cargo_specs) {
			const CargoType cargo = cs->Index();
			if (IsCargoInClass(cargo, CargoClass::Passengers) || IsCargoInClass(cargo, CargoClass::Mail)) continue;
			std::vector<TradeRow> rows;
			for (const Industry *ind : CargoSuppliers(reached, cargo)) rows.push_back({0, cargo, ind->index, true});
			for (const Industry *ind : CargoTakers(st, cargo)) rows.push_back({0, cargo, ind->index, false});
			/* A lone industry gets a row too while it is off, or nothing could switch it back on. */
			const bool any_off = std::ranges::any_of(rows, [&](const TradeRow &row) { return IsTradeRowOff(st->index, row); });
			if (rows.size() < 2 && !any_off) continue;
			DrawString(tr.WithY(top, top + line - 1), GetString(STR_STATION_VIEW_TRADE_CARGO, cs->name));
			top += line;
			for (TradeRow &row : rows) {
				const Industry *ind = Industry::Get(row.industry);
				const bool off = IsTradeRowOff(st->index, row);
				const TextColour colour = off ? TextColour::Grey : TextColour::Black;
				const Rect inside = tr.WithY(top, top + line - 1).Indent(indent, rtl);
				DrawString(inside.WithWidth(word_width, rtl), row.supplier ? STR_STATION_VIEW_TRADE_FROM : STR_STATION_VIEW_TRADE_TO, colour);
				const Rect after_word = inside.Indent(word_width + gap, rtl);
				DrawSprite(off ? SPR_BOX_EMPTY : SPR_BOX_CHECKED, PAL_NONE, after_word.WithWidth(box.width, rtl).left, top + (line - static_cast<int>(box.height)) / 2);
				const Rect text = after_word.Indent(box.width + gap, rtl);
				const std::string figure = row.supplier ? GetSupplierMakesString(ind, cargo, off) : GetTakerNeedString(ind, cargo, off);
				const int figure_width = GetStringBoundingBox(figure).width;
				DrawString(text.Indent(figure_width + gap, !rtl), GetString(STR_INDUSTRY_NAME, ind->index), colour);
				DrawString(text, figure, colour, AlignmentH::End);
				row.top = top;
				this->trade_rows.push_back(row);
				top += line;
			}
		}
		return top;
	}

	/** Whether @p row's switch is off at @p station. */
	static bool IsTradeRowOff(StationID station, const TradeRow &row)
	{
		return row.supplier ? IsPeepSupplierOff(station, row.cargo, row.industry) : IsPeepTakerOff(station, row.cargo, row.industry);
	}

	/** The cargo block row the accepts view drew at @p y, if any. */
	const TradeRow *TradeRowAt(int y) const
	{
		const int line = GetCharacterHeight(FontSize::Normal);
		for (const TradeRow &row : this->trade_rows) {
			if (y >= row.top && y < row.top + line) return &row;
		}
		return nullptr;
	}

	/** What the link graph counts @p ge supplied a peep day, from its figure per 30 days. */
	static uint64_t DailySupply(const GoodsEntry &ge)
	{
		const LinkGraph *lg = LinkGraph::GetIfValid(ge.link_graph);
		return lg != nullptr ? PeepDayOfMonth(lg->MonthlySupply(ge.node)) : 0;
	}

	/** All nines with as many digits as the biggest daily supply of a cargo @p st rates, and at least three. */
	static uint64_t WidestSupply(const Station *st)
	{
		uint64_t biggest = 0;
		for (const CargoSpec *cs : _sorted_standard_cargo_specs) {
			const GoodsEntry &ge = st->goods[cs->Index()];
			if (ge.HasRating()) biggest = std::max(biggest, DailySupply(ge));
		}
		return PeepAllNines(biggest, 999);
	}

	/** The cargos @p st has a rating for, each with a row in the ratings view. */
	static CargoTypes RatedCargos(const Station *st)
	{
		CargoTypes rated{};
		for (const CargoSpec *cs : _sorted_standard_cargo_specs) {
			if (st->goods[cs->Index()].HasRating()) rated.Set(cs->Index());
		}
		return rated;
	}

	/** The ratings view row of @p cs, its @p supply a day in the player's units and its @p rating. */
	static std::string GetSupplyRatingString(const CargoSpec *cs, uint64_t supply, uint8_t rating)
	{
		return GetString(STR_STATION_VIEW_CARGO_SUPPLY_RATING_DAILY, cs->name, cs->Index(), supply, STR_CARGO_RATING_APPALLING + (rating >> 5), ToPercent8(rating));
	}

	/**
	 * Draw cargo ratings in the #WID_SV_ACCEPT_RATING_LIST widget.
	 * @param r Rectangle of the widget.
	 * @return Number of lines needed for drawing the cargo ratings.
	 */
	int DrawCargoRatings(const Rect &r)
	{
		const Station *st = Station::Get(this->window_number);
		bool rtl = _current_text_dir == TD_RTL;
		Rect tr = r.Shrink(WidgetDimensions::scaled.framerect);

		tr.top = DrawStringMultiLine(tr.left, tr.right, tr.top, INT32_MAX, GetString(STR_STATION_VIEW_SUPPLIES_CARGO, GetCatchmentSupplyMask(st)));
		tr.top = DrawBerthDraft(st, tr);
		tr.top += WidgetDimensions::scaled.vsep_wide;

		if (st->town->exclusive_counter > 0) {
			tr.top = DrawStringMultiLine(tr, GetString(st->town->exclusivity == st->owner ? STR_STATION_VIEW_EXCLUSIVE_RIGHTS_SELF : STR_STATION_VIEW_EXCLUSIVE_RIGHTS_COMPANY, st->town->exclusivity));
			tr.top += WidgetDimensions::scaled.vsep_wide;
		}

		DrawString(tr, STR_STATION_VIEW_SUPPLY_RATINGS_TITLE);
		tr.top += GetCharacterHeight(FontSize::Normal);

		this->ratings_list_y = tr.top;

		for (const CargoSpec *cs : _sorted_standard_cargo_specs) {
			const GoodsEntry *ge = &st->goods[cs->Index()];
			if (!ge->HasRating()) {
				if (!ge->IsSupplyAllowed()) {
					Rect rating_rect = tr.Indent(WidgetDimensions::scaled.hsep_indent, rtl);
					int x = DrawString(rating_rect, cs->name, TextColour::White);
					if (x != 0) {
						int line_y = rating_rect.top + (GetCharacterHeight(FontSize::Normal) / 2) - 1;
						GfxDrawLine(rating_rect.left, line_y, x, line_y, PC_WHITE, 1);
					}
					tr.top += GetCharacterHeight(FontSize::Normal);
				}
				continue;
			}

			Rect rating_rect = tr.Indent(WidgetDimensions::scaled.hsep_indent, rtl);
			const std::string row = GetSupplyRatingString(cs, DailySupply(*ge), ge->rating);
			const int overflow = static_cast<int>(GetStringBoundingBox(row).width) - rating_rect.Width();
			if (overflow > 0) this->fitted_width = std::max<uint>(this->fitted_width, r.Width() + overflow);
			int x = DrawString(rating_rect, row);
			if (!ge->IsSupplyAllowed() && x != 0) {
				int line_y = rating_rect.top + (GetCharacterHeight(FontSize::Normal) / 2) - 1;
				GfxDrawLine(rating_rect.left, line_y, x, line_y, PC_WHITE, 1);
			}
			tr.top += GetCharacterHeight(FontSize::Normal);
		}
		return CeilDiv(tr.top - r.top - WidgetDimensions::scaled.framerect.top, GetCharacterHeight(FontSize::Normal));
	}

	/**
	 * Expand or collapse a specific row.
	 * @param filter Parent of the row.
	 * @param next ID pointing to the row.
	 */
	template <class Tid>
	void HandleCargoWaitingClick(CargoDataEntry *filter, Tid next)
	{
		if (filter->Retrieve(next) != nullptr) {
			filter->Remove(next);
		} else {
			filter->InsertOrRetrieve(next);
		}
	}

	/**
	 * Handle a click on a specific row in the cargo view.
	 * @param row Row being clicked.
	 */
	void HandleCargoWaitingClick(int row)
	{
		if (row < 0 || (uint)row >= this->displayed_rows.size()) return;
		if (_ctrl_pressed) {
			this->scroll_to_row = row;
		} else {
			RowDisplay &display = this->displayed_rows[row];
			if (display.filter == &this->expanded_rows) {
				this->HandleCargoWaitingClick<CargoType>(display.filter, display.next_cargo);
			} else {
				this->HandleCargoWaitingClick<StationID>(display.filter, display.next_station);
			}
		}
		this->SetWidgetDirty(WID_SV_WAITING);
		this->SetWidgetDirty(WID_SV_SCROLLBAR);
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		Window *w = FindWindowByClass(WindowClass::QueryString);

		switch (widget) {
			case WID_SV_VEHICLES: {
				const Vehicle *v = this->VehicleAtRow(pt.y);
				if (v != nullptr) ShowVehicleViewWindow(v);
				break;
			}

			case WID_SV_WAITING:
				this->HandleCargoWaitingClick(this->vscroll->GetScrolledRowFromWidget(pt.y, this, WID_SV_WAITING, WidgetDimensions::scaled.framerect.top) - this->vscroll->GetPosition());
				break;

			case WID_SV_CATCHMENT:
				SetViewportCatchmentStation(Station::Get(this->window_number), !this->IsWidgetLowered(WID_SV_CATCHMENT));

				if (w != nullptr && this->IsWidgetLowered(WID_SV_CATCHMENT)) {
					if (w->parent->window_class == WindowClass::StationView && w->IsWidgetLowered(WID_QS_MOVE)) SetViewportStationRect(Station::Get(w->parent->window_number), true);
					if (w->parent->window_class == WindowClass::WaypointView && w->IsWidgetLowered(WID_QS_MOVE)) SetViewportWaypointRect(Waypoint::Get(w->parent->window_number), true);
				}
				break;

			case WID_SV_PEOPLE: ShowPeepListWindow(Station::Get(this->window_number)->index); break;

			case WID_SV_LOCATION:
				if (_ctrl_pressed) {
					ShowExtraViewportWindow(Station::Get(this->window_number)->xy);
				} else {
					ScrollMainWindowToTile(Station::Get(this->window_number)->xy);
				}
				break;

			case WID_SV_ACCEPTS_RATINGS: {
				/* Swap between 'accepts' and 'ratings' view. */
				int height_change;
				NWidgetCore *nwi = this->GetWidget<NWidgetCore>(WID_SV_ACCEPTS_RATINGS);
				if (this->GetWidget<NWidgetCore>(WID_SV_ACCEPTS_RATINGS)->GetString() == STR_STATION_VIEW_RATINGS_BUTTON) {
					nwi->SetStringTip(STR_STATION_VIEW_ACCEPTS_BUTTON, STR_STATION_VIEW_ACCEPTS_TOOLTIP); // Switch to accepts view.
					height_change = this->rating_lines - this->accepts_lines;
				} else {
					nwi->SetStringTip(STR_STATION_VIEW_RATINGS_BUTTON, STR_STATION_VIEW_RATINGS_TOOLTIP); // Switch to ratings view.
					height_change = this->accepts_lines - this->rating_lines;
				}
				this->ReInit(0, height_change * GetCharacterHeight(FontSize::Normal));
				break;
			}

			case WID_SV_RENAME:
				if (_ctrl_pressed) {
					this->ToggleWidgetLoweredState(widget);
					this->SetWidgetDirty(widget);
					if (this->IsWidgetLowered(widget)) {
						this->place_object_active = true;
						SetObjectToPlaceWnd(ANIMCURSOR_PICKSTATION, PAL_NONE, HT_RECT, this);
					} else {
						ResetObjectToPlace();
					}
					break;
				}
				ResetObjectToPlace();
				this->HandleButtonClick(widget);
				ShowQueryStringIdeas(GetString(STR_STATION_NAME, this->window_number), STR_STATION_VIEW_EDIT_STATION_SIGN, MAX_LENGTH_STATION_NAME_CHARS,
						this, CS_ALPHANUMERAL, {QueryStringFlag::EnableDefault, QueryStringFlag::LengthIsInChars, QueryStringFlag::EnableMove},
						std::make_unique<StationWordIdeas>(static_cast<StationID>(this->window_number)));
				break;

			case WID_SV_CLOSE_AIRPORT:
				Command<Commands::OpenCloseAirport>::Post(this->window_number);
				break;

			case WID_SV_TRAINS:   // Show list of scheduled trains to this station
			case WID_SV_ROADVEHS: // Show list of scheduled road-vehicles to this station
			case WID_SV_SHIPS:    // Show list of scheduled ships to this station
			case WID_SV_PLANES: { // Show list of scheduled aircraft to this station
				Owner owner = Station::Get(this->window_number)->owner;
				ShowVehicleListWindow(owner, (VehicleType)(widget - WID_SV_TRAINS), (StationID)this->window_number);
				break;
			}

			case WID_SV_SORT_BY: {
				/* The initial selection is composed of current mode and
				 * sorting criteria for columns 1, 2, and 3. Column 0 is always
				 * sorted by cargo type. The others can theoretically be sorted
				 * by different things but there is no UI for that. */
				ShowDropDownMenu(this, StationViewWindow::sort_names,
						this->current_mode * 2 + (this->sortings[1] == CargoSortType::Count ? 1 : 0),
						WID_SV_SORT_BY, 0, 0);
				break;
			}

			case WID_SV_GROUP_BY: {
				ShowDropDownMenu(this, StationViewWindow::group_names, this->grouping_index, WID_SV_GROUP_BY, 0, 0);
				break;
			}

			case WID_SV_SORT_ORDER: { // flip sorting method asc/desc
				this->SelectSortOrder(this->sort_orders[1] == SO_ASCENDING ? SO_DESCENDING : SO_ASCENDING);
				this->SetTimeout();
				this->LowerWidget(WID_SV_SORT_ORDER);
				break;
			}

			case WID_SV_HISTORY: {
				ShowStationCargo((StationID)this->window_number);
				break;
			}

			case WID_SV_BUILT_FOR: {
				const Station *st = Station::Get(this->window_number);
				DropDownList list;
				for (IndustryID id : ReachedIndustries(st)) list.push_back(MakeDropDownListStringItem(GetString(STR_INDUSTRY_NAME, id), id.base()));
				ShowDropDownList(this, std::move(list), st->built_for == IndustryID::Invalid() ? -1 : st->built_for.base(), widget);
				break;
			}

			case WID_SV_DEPARTURES: {
				ShowDeparturesWindow((StationID)this->window_number);
				break;
			}

			case WID_SV_ACCEPT_RATING_LIST: {
				if (this->owner != _local_company) break;
				if (this->GetWidget<NWidgetCore>(WID_SV_ACCEPTS_RATINGS)->GetString() == STR_STATION_VIEW_RATINGS_BUTTON) {
					const TradeRow *row = this->TradeRowAt(pt.y);
					if (row == nullptr) break;
					const bool off = IsTradeRowOff(this->window_number, *row);
					if (row->supplier) {
						Command<Commands::SetStationSupplier>::Post(STR_ERROR_CAN_T_DO_THIS, this->window_number, row->cargo, row->industry, off);
					} else {
						Command<Commands::SetStationTaker>::Post(STR_ERROR_CAN_T_DO_THIS, this->window_number, row->cargo, row->industry, off);
					}
					break;
				}
				if (!_ctrl_pressed) break;
				/* Rows start below the Supplies line, the exclusive rights line and the title, as the tooltip finds them. */
				const int ofs_y = pt.y - this->ratings_list_y;
				if (ofs_y < 0) break;
				int row = ofs_y / GetCharacterHeight(FontSize::Normal);
				const Station *st = Station::Get(this->window_number);
				for (const CargoSpec *cs : _sorted_standard_cargo_specs) {
					const GoodsEntry *ge = &st->goods[cs->Index()];
					if (!ge->HasRating() && ge->IsSupplyAllowed()) continue;
					if (row == 0) {
						Command<Commands::SetStationCargoAllowedSupply>::Post(STR_ERROR_CAN_T_DO_THIS, this->window_number, cs->Index(), !ge->IsSupplyAllowed());
						break;
					}
					row--;
				}
				break;
			}
		}
	}

	void OnPlaceObject(Point pt, TileIndex tile) override
	{
		if (IsTileType(tile, TileType::Station)) {
			Command<Commands::ExchangeStationNames>::Post(STR_ERROR_CAN_T_EXCHANGE_STATION_NAMES, this->window_number, GetStationIndex(tile));
			ResetObjectToPlace();
		}
	}

	void OnPlaceObjectAbort() override
	{
		this->place_object_active = false;
		this->RaiseWidget(WID_SV_RENAME);
		this->SetWidgetDirty(WID_SV_RENAME);
	}

	void OnTimeout() override
	{
		if (!this->place_object_active) {
			this->RaiseWidget(WID_SV_RENAME);
			this->SetWidgetDirty(WID_SV_RENAME);
		}
	}

	/**
	 * Select a new sort order for the cargo view.
	 * @param order New sort order.
	 */
	void SelectSortOrder(SortOrder order)
	{
		this->sort_orders[1] = this->sort_orders[2] = this->sort_orders[3] = order;
		_settings_client.gui.station_gui_sort_order = this->sort_orders[1];
		this->SetDirty();
	}

	/**
	 * Select a new sort criterium for the cargo view.
	 * @param index Row being selected in the sort criteria drop down.
	 */
	void SelectSortBy(int index)
	{
		_settings_client.gui.station_gui_sort_by = index;
		switch (StationViewWindow::sort_names[index].base()) {
			case STR_STATION_VIEW_WAITING_STATION.base():
				this->current_mode = MODE_WAITING;
				this->sortings[1] = this->sortings[2] = this->sortings[3] = CargoSortType::AsGrouping;
				break;
			case STR_STATION_VIEW_WAITING_AMOUNT.base():
				this->current_mode = MODE_WAITING;
				this->sortings[1] = this->sortings[2] = this->sortings[3] = CargoSortType::Count;
				break;
			case STR_STATION_VIEW_PLANNED_STATION.base():
				this->current_mode = MODE_PLANNED;
				this->sortings[1] = this->sortings[2] = this->sortings[3] = CargoSortType::AsGrouping;
				break;
			case STR_STATION_VIEW_PLANNED_AMOUNT.base():
				this->current_mode = MODE_PLANNED;
				this->sortings[1] = this->sortings[2] = this->sortings[3] = CargoSortType::Count;
				break;
			default:
				NOT_REACHED();
		}
		/* Display the current sort variant */
		this->GetWidget<NWidgetCore>(WID_SV_SORT_BY)->SetString(StationViewWindow::sort_names[index]);
		this->SetDirty();
	}

	/**
	 * Select a new grouping mode for the cargo view.
	 * @param index Row being selected in the grouping drop down.
	 */
	void SelectGroupBy(int index)
	{
		this->grouping_index = index;
		_settings_client.gui.station_gui_group_order = index;
		this->GetWidget<NWidgetCore>(WID_SV_GROUP_BY)->SetString(StationViewWindow::group_names[index]);
		switch (StationViewWindow::group_names[index].base()) {
			case STR_STATION_VIEW_GROUP_S_V_D.base():
				this->groupings[1] = GR_SOURCE;
				this->groupings[2] = GR_NEXT;
				this->groupings[3] = GR_DESTINATION;
				break;
			case STR_STATION_VIEW_GROUP_S_D_V.base():
				this->groupings[1] = GR_SOURCE;
				this->groupings[2] = GR_DESTINATION;
				this->groupings[3] = GR_NEXT;
				break;
			case STR_STATION_VIEW_GROUP_V_S_D.base():
				this->groupings[1] = GR_NEXT;
				this->groupings[2] = GR_SOURCE;
				this->groupings[3] = GR_DESTINATION;
				break;
			case STR_STATION_VIEW_GROUP_V_D_S.base():
				this->groupings[1] = GR_NEXT;
				this->groupings[2] = GR_DESTINATION;
				this->groupings[3] = GR_SOURCE;
				break;
			case STR_STATION_VIEW_GROUP_D_S_V.base():
				this->groupings[1] = GR_DESTINATION;
				this->groupings[2] = GR_SOURCE;
				this->groupings[3] = GR_NEXT;
				break;
			case STR_STATION_VIEW_GROUP_D_V_S.base():
				this->groupings[1] = GR_DESTINATION;
				this->groupings[2] = GR_NEXT;
				this->groupings[3] = GR_SOURCE;
				break;
		}
		this->SetDirty();
	}

	void OnDropdownSelect(WidgetID widget, int index, int) override
	{
		if (widget == WID_SV_BUILT_FOR) {
			const Industry *industry = Industry::GetIfValid(IndustryID(static_cast<IndustryID::BaseType>(index)));
			if (industry == nullptr) return;
			Command<Commands::SetStationBuiltFor>::Post(STR_ERROR_CAN_T_DO_THIS, this->window_number, IndustryTileOf(industry));
			return;
		}
		if (widget == WID_SV_SORT_BY) {
			this->SelectSortBy(index);
		} else {
			this->SelectGroupBy(index);
		}
	}

	void OnQueryTextFinished(std::optional<std::string> str) override
	{
		if (!str.has_value()) return;

		Command<Commands::RenameStation>::Post(STR_ERROR_CAN_T_RENAME_STATION, this->window_number, _ctrl_pressed, *str);
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_SV_WAITING, WidgetDimensions::scaled.framerect.Vertical());
	}

	/**
	 * Some data on this window has become invalid.
	 * @param data Information about the changed data. A valid cargo type only needs a redraw.
	 * @param gui_scope Whether the call is done from GUI scope. You may not do everything when not in GUI scope. See #InvalidateWindowData() for details.
	 */
	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (gui_scope && !(data >= 0 && data < NUM_CARGO)) this->ReInit();
	}

	bool IsNewGRFInspectable() const override
	{
		return ::IsNewGRFInspectable(GrfSpecFeature::FakeStationStruct, this->window_number);
	}

	void ShowNewGRFInspectWindow() const override
	{
		::ShowNewGRFInspectWindow(GrfSpecFeature::FakeStationStruct, this->window_number);
	}
};

static WindowDesc _station_view_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "view_station", 249, 117,
	WindowClass::StationView, WindowClass::None,
	{},
	_nested_station_view_widgets
);

/**
 * Opens StationViewWindow for given station
 *
 * @param station station which window should be opened
 */
void ShowStationViewWindow(StationID station)
{
	AllocateWindowDescFront<StationViewWindow>(_station_view_desc, station);
}

/** Struct containing TileIndex and StationID */
struct TileAndStation {
	TileIndex tile;    ///< TileIndex
	StationID station; ///< StationID
};

static std::vector<TileAndStation> _deleted_stations_nearby;
static std::vector<StationID> _stations_nearby_list;

/**
 * Add station on this tile to _stations_nearby_list if it's fully within the
 * station spread.
 * @param tile Tile just being checked
 * @param ctx Pointer to TileArea context
 * @tparam T the station filter type
 */
template <class T>
static void AddNearbyStation(TileIndex tile, TileArea *ctx)
{
	/* First check if there were deleted stations here */
	for (auto it = _deleted_stations_nearby.begin(); it != _deleted_stations_nearby.end(); /* nothing */) {
		if (it->tile == tile) {
			_stations_nearby_list.push_back(it->station);
			it = _deleted_stations_nearby.erase(it);
		} else {
			++it;
		}
	}

	/* Check if own station and if we stay within station spread */
	if (!IsTileType(tile, TileType::Station)) return;

	StationID sid = GetStationIndex(tile);

	/* This station is (likely) a waypoint */
	if (!T::IsValidID(sid)) return;

	BaseStation *st = BaseStation::Get(sid);
	if (st->owner != _local_company || std::ranges::find(_stations_nearby_list, sid) != _stations_nearby_list.end()) return;

	if (st->rect.BeforeAddRect(ctx->tile, ctx->w, ctx->h, StationRect::ADD_TEST).Succeeded()) {
		_stations_nearby_list.push_back(sid);
	}
}

/**
 * The industry tile nearest the pointer's spot on the map that a part on @p footprint reaches, naming the industry the
 * player builds the part for, else INVALID_TILE. The spot inside a tile counts, so a bay between two industries goes to
 * the one on the pointer's half. The hover and the click both ask here, so the tooltip names what the click builds for.
 * The build command checks it against the part's own reach (DESIGN.md Freight reach of a stop).
 */
TileIndex NearestReachedIndustryTile(const TileArea &footprint)
{
	Point spot = GetTileBelowCursor();
	if (spot.x == -1) {
		spot.x = (TileX(footprint.tile) * 2 + footprint.w) * TILE_SIZE / 2;
		spot.y = (TileY(footprint.tile) * 2 + footprint.h) * TILE_SIZE / 2;
	}
	TileIndex nearest = INVALID_TILE;
	int nearest_distance = INT_MAX;
	for (TileIndex tile : TileArea(footprint).Expand(CA_INDUSTRY)) {
		if (!IsTileType(tile, TileType::Industry)) continue;
		const int dx = static_cast<int>(TileX(tile) * TILE_SIZE + TILE_SIZE / 2) - spot.x;
		const int dy = static_cast<int>(TileY(tile) * TILE_SIZE + TILE_SIZE / 2) - spot.y;
		const int distance = dx * dx + dy * dy;
		if (distance >= nearest_distance) continue;
		nearest = tile;
		nearest_distance = distance;
	}
	return nearest;
}

/** The hover text of a freight part's build tool: the industry it would be built for, then what it would do with each other industry it reaches. */
static std::string BuildForHoverText(const TileArea &footprint, IndustryID built_for)
{
	const std::string_view separator = GetListSeparator();
	std::string served;
	std::string unserved;
	std::vector<std::string> partly;
	for (const StopTradePreview &preview : PreviewNewStopTrades(footprint, true, built_for)) {
		if (!preview.served && preview.off.None()) continue;
		const StringID name = GetIndustrySpec(Industry::Get(preview.industry)->type)->name;
		if (preview.served && preview.off.Any()) {
			partly.push_back(GetString(STR_STATION_BUILD_ALSO_SERVES_BUT, name, preview.off));
			continue;
		}
		std::string &names = preview.served ? served : unserved;
		if (!names.empty()) names += separator;
		names += GetString(name);
	}
	std::string text = GetString(STR_STATION_BUILD_FOR, built_for);
	if (!served.empty()) text += "\n" + GetString(STR_STATION_BUILD_ALSO_SERVES, served);
	for (const std::string &line : partly) text += "\n" + line;
	if (!unserved.empty()) text += "\n" + GetString(STR_STATION_BUILD_NOT_SERVED, unserved);
	return text;
}

/**
 * Outlines the industry a freight part under placement would be built for, and names it by the pointer with what the
 * part would do with the others it reaches (docs/ui/freight-reach-views.md). A drag keeps the outline and drops the text,
 * which its size tooltip shows instead.
 */
void UpdateBuildForHover(Window *w)
{
	static std::string shown;
	static Point shown_at{-1, -1};
	const StationType type = _thd.coverage_type;
	const bool placing = (_thd.drawstyle & HT_DRAG_MASK) == HT_RECT && type != StationType::End && type != StationType::Bus && _thd.pos.x >= 0 && _thd.pos.y >= 0;
	IndustryID built_for = IndustryID::Invalid();
	std::string text;
	if (placing) {
		const TileArea footprint = GetSelectedStationArea();
		built_for = ResolvePartFor(footprint, true, NearestReachedIndustryTile(footprint));
		if (built_for != IndustryID::Invalid() && _special_mouse_mode != SpecialMouseMode::Sizing) text = BuildForHoverText(footprint, built_for);
	}
	SetBuildForHover(built_for);

	const bool tooltip_open = FindWindowById(WindowClass::ToolTips, 0) != nullptr;
	if (text.empty()) {
		if (!shown.empty() && tooltip_open) CloseWindowById(WindowClass::ToolTips, 0);
		shown.clear();
		return;
	}
	const bool moved = shown_at.x != _thd.pos.x || shown_at.y != _thd.pos.y;
	if (text == shown && !moved && tooltip_open) return;
	shown = text;
	shown_at = _thd.pos;
	/* Wide enough that a long industry name keeps its line. */
	GuiShowTooltips(w, GetEncodedString(STR_JUST_RAW_STRING, text), TooltipCloseCondition::ExitViewport, 400);
}

/**
 * Circulate around the to-be-built station to find stations we could join.
 * Make sure that only stations are returned where joining wouldn't exceed
 * station spread and are our own station.
 * @param ta Base tile area of the to-be-built station
 * @param distant_join Search for adjacent stations (false) or stations fully
 *                     within station spread
 * @tparam T the station filter type, for stations to look for
 */
template <class T>
static void FindStationsNearby(TileArea ta, bool distant_join)
{
	TileArea ctx = ta;

	_stations_nearby_list.clear();
	_stations_nearby_list.push_back(NEW_STATION);
	_deleted_stations_nearby.clear();

	/* Look for deleted stations */
	for (const BaseStation *st : BaseStation::Iterate()) {
		if (T::IsValidBaseStation(st) && !st->IsInUse() && st->owner == _local_company) {
			/* Include only within station spread (yes, it is strictly less than) */
			if (std::max(DistanceMax(ta.tile, st->xy), DistanceMax(TileAddXY(ta.tile, ta.w - 1, ta.h - 1), st->xy)) < _settings_game.station.station_spread) {
				_deleted_stations_nearby.emplace_back(st->xy, st->index);

				/* Add the station when it's within where we're going to build */
				if (IsInsideBS(TileX(st->xy), TileX(ctx.tile), ctx.w) &&
						IsInsideBS(TileY(st->xy), TileY(ctx.tile), ctx.h)) {
					AddNearbyStation<T>(st->xy, &ctx);
				}
			}
		}
	}

	/* Add stations that are within station tile area. Stations do not have to occupy all tiles */
	for (auto t : ta) {
		AddNearbyStation<T>(t, &ctx);
	}

	/* Only search tiles where we have a chance to stay within the station spread.
	 * The complete check needs to be done in the callback as we don't know the
	 * extent of the found station, yet. */
	if (distant_join && std::min(ta.w, ta.h) >= _settings_game.station.station_spread) return;
	uint max_dist = distant_join ? _settings_game.station.station_spread - std::min(ta.w, ta.h) : 1;

	for (auto tile : SpiralTileSequence(TileAddByDir(ctx.tile, Direction::N), max_dist, ta.w, ta.h)) {
		AddNearbyStation<T>(tile, &ctx);
	}
}

static constexpr std::initializer_list<NWidgetPart> _nested_select_station_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::DarkGreen),
		NWidget(WWT_CAPTION, Colours::DarkGreen, WID_JS_CAPTION), SetStringTip(STR_JOIN_STATION_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_DEFSIZEBOX, Colours::DarkGreen),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::DarkGreen, WID_JS_PANEL), SetResize(1, 0), SetScrollbar(WID_JS_SCROLLBAR), EndContainer(),
		NWidget(NWID_VERTICAL),
			NWidget(NWID_VSCROLLBAR, Colours::DarkGreen, WID_JS_SCROLLBAR),
			NWidget(WWT_RESIZEBOX, Colours::DarkGreen),
		EndContainer(),
	EndContainer(),
};

/**
 * Window for selecting stations/waypoints to (distant) join to.
 * @tparam T The type of station to join with
 */
template <class T>
struct SelectStationWindow : Window {
	StationPickerCmdProc select_station_proc{};
	TileArea area{}; ///< Location of new station
	Scrollbar *vscroll = nullptr;

	SelectStationWindow(WindowDesc &desc, TileArea ta, StationPickerCmdProc&& proc) :
		Window(desc),
		select_station_proc(std::move(proc)),
		area(ta)
	{
		this->invalidation_policy = WindowInvalidationPolicy::QueueSingle;
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_JS_SCROLLBAR);
		this->GetWidget<NWidgetCore>(WID_JS_CAPTION)->SetString(T::IsWaypoint() ? STR_JOIN_WAYPOINT_CAPTION : STR_JOIN_STATION_CAPTION);
		this->FinishInitNested(0);
		this->OnInvalidateData(0);

		_thd.freeze = true;
	}

	void Close([[maybe_unused]] int data = 0) override
	{
		SetViewportCatchmentSpecializedStation<typename T::StationType>(nullptr, true);

		_thd.freeze = false;
		this->Window::Close();
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (widget != WID_JS_PANEL) return;

		/* Determine the widest string */
		Dimension d = GetStringBoundingBox(T::IsWaypoint() ? STR_JOIN_WAYPOINT_CREATE_SPLIT_WAYPOINT : STR_JOIN_STATION_CREATE_SPLIT_STATION);
		for (const auto &station : _stations_nearby_list) {
			if (station == NEW_STATION) continue;
			const BaseStation *st = BaseStation::Get(station);
			d = maxdim(d, GetStringBoundingBox(T::IsWaypoint()
				? GetString(STR_STATION_LIST_WAYPOINT, st->index)
				: GetString(STR_STATION_LIST_STATION, st->index, st->facilities)));
		}

		fill.height = resize.height = d.height;
		d.height *= 5;
		d.width += padding.width;
		d.height += padding.height;
		size = d;
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_JS_PANEL) return;

		Rect tr = r.Shrink(WidgetDimensions::scaled.framerect);
		auto [first, last] = this->vscroll->GetVisibleRangeIterators(_stations_nearby_list);
		for (auto it = first; it != last; ++it, tr.top += this->resize.step_height) {
			if (*it == NEW_STATION) {
				DrawString(tr, T::IsWaypoint() ? STR_JOIN_WAYPOINT_CREATE_SPLIT_WAYPOINT : STR_JOIN_STATION_CREATE_SPLIT_STATION);
			} else {
				const BaseStation *st = BaseStation::Get(*it);
				DrawString(tr, T::IsWaypoint()
					? GetString(STR_STATION_LIST_WAYPOINT, st->index)
					: GetString(STR_STATION_LIST_STATION, st->index, st->facilities));
			}
		}

	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		if (widget != WID_JS_PANEL) return;

		auto it = this->vscroll->GetScrolledItemFromWidget(_stations_nearby_list, pt.y, this, WID_JS_PANEL, WidgetDimensions::scaled.framerect.top);
		if (it == _stations_nearby_list.end()) return;

		/* Execute stored Command */
		this->select_station_proc(false, *it);

		/* Close Window; this might cause double frees! */
		CloseWindowById(WindowClass::JoinStation, 0);
	}

	void OnRealtimeTick([[maybe_unused]] uint delta_ms) override
	{
		if (_thd.dirty & 2) {
			_thd.dirty &= ~2;
			this->SetDirty();
		}
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_JS_PANEL, WidgetDimensions::scaled.framerect.Vertical());
	}

	/**
	 * Some data on this window has become invalid.
	 * @param data Information about the changed data.
	 * @param gui_scope Whether the call is done from GUI scope. You may not do everything when not in GUI scope. See #InvalidateWindowData() for details.
	 */
	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		FindStationsNearby<T>(this->area, true);
		this->vscroll->SetCount(_stations_nearby_list.size());
		this->SetDirty();
	}

	void OnMouseOver([[maybe_unused]] Point pt, WidgetID widget) override
	{
		if (widget != WID_JS_PANEL) {
			SetViewportCatchmentSpecializedStation<typename T::StationType>(nullptr, true);
			return;
		}

		/* Show coverage area of station under cursor */
		auto it = this->vscroll->GetScrolledItemFromWidget(_stations_nearby_list, pt.y, this, WID_JS_PANEL, WidgetDimensions::scaled.framerect.top);
		const typename T::StationType *st = it == _stations_nearby_list.end() || *it == NEW_STATION ? nullptr : T::StationType::Get(*it);
		SetViewportCatchmentSpecializedStation<typename T::StationType>(st, true);
	}
};

static WindowDesc _select_station_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "build_station_join", 200, 180,
	WindowClass::JoinStation, WindowClass::None,
	WindowDefaultFlag::Construction,
	_nested_select_station_widgets
);


/**
 * Check whether we need to show the station selection window.
 * @param proc Callback to check whether we can build.
 * @return whether we need to show the station selection window.
 */
static bool StationJoinerNeeded(const StationPickerCmdProc &proc)
{
	/* Only show selection if distant join is enabled in the settings */
	if (!_settings_game.station.distant_join_stations) return false;

	/* If a window is already opened and we didn't ctrl-click,
	 * return true (i.e. just flash the old window) */
	Window *selection_window = FindWindowById(WindowClass::JoinStation, 0);
	if (selection_window != nullptr) {
		/* Abort current distant-join and start new one */
		selection_window->Close();
		UpdateTileSelection();
	}

	/* only show the popup, if we press ctrl */
	if (!_ctrl_pressed) return false;

	/* Now check if we could build there */
	return proc(true, StationID::Invalid());
}

/**
 * Show the station selection window when needed. If not, build the station.
 * @param ta Area to build the station in
 * @param proc Callback to check whether we can build.
 * @tparam T the class to find stations for
 */
template <class T>
void ShowSelectBaseStationIfNeeded(TileArea ta, StationPickerCmdProc&& proc)
{
	if (StationJoinerNeeded(proc)) {
		if (!_settings_client.gui.persistent_buildingtools) ResetObjectToPlace();
		FindStationsNearby<T>(ta, false);
		new SelectStationWindow<T>(_select_station_desc, ta, std::move(proc));
	} else {
		proc(false, StationID::Invalid());
	}
}

/**
 * Show the station selection window when needed. If not, build the station.
 * @param ta Area to build the station in
 * @param proc Function called to execute the build command.
 */
void ShowSelectStationIfNeeded(TileArea ta, StationPickerCmdProc proc)
{
	ShowSelectBaseStationIfNeeded<StationTypeFilter>(ta, std::move(proc));
}

/**
 * Show the rail waypoint selection window when needed. If not, build the waypoint.
 * @param ta Area to build the waypoint in
 * @param proc Function called to execute the build command.
 */
void ShowSelectRailWaypointIfNeeded(TileArea ta, StationPickerCmdProc proc)
{
	ShowSelectBaseStationIfNeeded<RailWaypointTypeFilter>(ta, std::move(proc));
}

/**
 * Show the road waypoint selection window when needed. If not, build the waypoint.
 * @param ta Area to build the waypoint in
 * @param proc Function called to execute the build command.
 */
void ShowSelectRoadWaypointIfNeeded(TileArea ta, StationPickerCmdProc proc)
{
	ShowSelectBaseStationIfNeeded<RoadWaypointTypeFilter>(ta, std::move(proc));
}

static constexpr NWidgetPart _nested_station_rating_tooltip_widgets[] = {
	NWidget(WWT_PANEL, Colours::Grey, WID_TT_BACKGROUND), SetMinimalSize(64, 32), EndContainer(),
};

static WindowDesc _station_rating_tooltip_desc(__FILE__, __LINE__,
	WindowPosition::Manual, nullptr, 0, 0,
	WindowClass::StationRatingTooltip, WindowClass::None,
	{},
	_nested_station_rating_tooltip_widgets
	);

bool GetNewGrfRating(const Station *st, const CargoSpec *cs, const GoodsEntry *ge, int *new_grf_rating);
int GetSpeedRating(const GoodsEntry *ge);
int GetWaitTimeRating(const CargoSpec *cs, const GoodsEntry *ge);
int GetWaitingCargoRating(const Station *st, const CargoSpec *cs, const GoodsEntry *ge);
int GetStatueRating(const Station *st);
int GetVehicleAgeRating(const GoodsEntry *ge);

static const TextColour _rate_colours[] = { TextColour::Orange, TextColour::Gold, TextColour::Yellow, TextColour::Green };

struct StationRatingTooltipWindow : public Window
{
private:
	const Station *st;
	const CargoSpec *cs;
	bool newgrf_rating_used = false;

	static const uint RATING_TOOLTIP_MAX_LINES = 9;
	static const uint RATING_TOOLTIP_NEWGRF_INDENT = 20;

public:
	std::string data[RATING_TOOLTIP_MAX_LINES + 1]{};

	StationRatingTooltipWindow(Window *parent, const Station *st, const CargoSpec *cs) : Window(_station_rating_tooltip_desc), st(st), cs(cs)
	{
		this->parent = parent;
		this->InitNested();
		this->flags.Reset(WindowFlag::WhiteBorder);
	}

	Point OnInitialPosition(int16_t sm_width, int16_t sm_height, int window_number) override
	{
		const int scr_top = GetMainViewTop() + 2;
		const int scr_bot = GetMainViewBottom() - 2;

		Point pt {};
		pt.y = Clamp(_cursor.pos.y + _cursor.total_size.y + _cursor.total_offs.y + 5, scr_top, scr_bot);
		if (pt.y + sm_height > scr_bot) pt.y = std::min(_cursor.pos.y + _cursor.total_offs.y - 5, scr_bot) - sm_height;
		pt.x = sm_width >= _screen.width ? 0 : Clamp(_cursor.pos.x - (sm_width >> 1), 0, _screen.width - sm_width);

		return pt;
	}

	static int RoundRating(const int rating) {
		return RoundDivSU(rating * 101, 256);
	}

	void OnInit() override
	{
		const GoodsEntry *ge = &this->st->goods[this->cs->Index()];

		this->data[0] = GetString(STR_STATION_RATING_TOOLTIP_RATING_DETAILS, this->cs->name);

		if (!ge->HasRating()) {
			this->data[1] = {};
			return;
		}

		uint line_nr = 1;

		/* Calculate target rating. */
		bool skip = false;
		int total_rating = 0;

		const bool detailed = _settings_client.gui.station_rating_tooltip_mode == SRTM_DETAILED;
		/* A cargo that shows tenths reads its waiting count in tonnes or 1,000 litres to a tenth, the measure the rating counts by. */
		const uint waiting_decimals = this->cs->ShowsTenths() ? 1 : 0;

		auto to_display_speed = [&](uint speed) -> uint {
			switch (ge->last_vehicle_type) {
				case VehicleType::Ship:
					return speed / 2;

				case VehicleType::Aircraft:
					/* Undo conversion in GetSpeedOldUnits */
					return (speed * 128) / 10;

				default:
					return speed;
			}
		};

		auto get_vtype_rating_str = [](VehicleType vt) -> StringID {
			switch (vt) {
				case VehicleType::Train:
					return STR_STATION_RATING_TOOLTIP_TRAIN;
				case VehicleType::Road:
					return STR_STATION_RATING_TOOLTIP_ROAD_VEHICLE;
				case VehicleType::Ship:
					return STR_STATION_RATING_TOOLTIP_SHIP;
				case VehicleType::Aircraft:
					return STR_STATION_RATING_TOOLTIP_AIRCRAFT;
				default:
					return STR_STATION_RATING_TOOLTIP_INVALID;
			}
		};

		if (_cheats.station_rating.value) {
			total_rating = 255;
			skip = true;
			this->data[line_nr] = GetString(STR_STATION_RATING_TOOLTIP_USING_CHEAT);
			line_nr++;
		} else if (cs->callback_mask.Test(CargoCallbackMask::StationRatingCalc)) {
			int new_grf_rating;
			this->newgrf_rating_used = GetNewGrfRating(st, cs, ge, &new_grf_rating);

			if (this->newgrf_rating_used) {
				skip = true;
				total_rating += new_grf_rating;
				new_grf_rating = RoundRating(new_grf_rating);

				this->data[line_nr] = GetString(STR_STATION_RATING_TOOLTIP_NEWGRF_RATING, STR_STATION_RATING_TOOLTIP_NEWGRF_RATING_0 + (new_grf_rating <= 0 ? 0 : 1), new_grf_rating);
				line_nr++;

				const uint last_speed = ge->HasVehicleEverTriedLoading() && ge->IsSupplyAllowed() ? ge->last_speed : 0xFF;
				this->data[line_nr] = GetString(STR_STATION_RATING_TOOLTIP_NEWGRF_SPEED, last_speed == 0xFF ? STR_STATION_RATING_TOOLTIP_AT_LEAST_VELOCITY : STR_JUST_VELOCITY, to_display_speed(last_speed), get_vtype_rating_str(ge->last_vehicle_type));
				line_nr++;

				this->data[line_nr] = GetString(STR_STATION_RATING_TOOLTIP_NEWGRF_WAITING, std::min(ge->max_waiting_cargo, 0xFFFFu), waiting_decimals);
				line_nr++;

				this->data[line_nr] = GetString(STR_STATION_RATING_TOOLTIP_NEWGRF_WAITTIME, (ge->time_since_pickup * STATION_RATING_TICKS) / DAY_TICKS);
				line_nr++;
			}
		}

		if (!skip) {
			/* Speed */
			{
				const auto speed_rating = GetSpeedRating(ge);
				const auto rounded_speed_rating = RoundRating(speed_rating);

				TextColour colour;
				if (ge->last_speed == 255) {
					colour = TextColour::Green;
				} else if (rounded_speed_rating == 0) {
					colour = TextColour::Red;
				} else {
					colour = _rate_colours[std::min(3, speed_rating / 42)];
				}
				this->data[line_nr] = GetString(STR_STATION_RATING_TOOLTIP_SPEED,
						detailed ? STR_STATION_RATING_MAX_PERCENTAGE : STR_EMPTY,
						17,
						colour,
						ge->last_speed == 0xFF ? STR_STATION_RATING_TOOLTIP_AT_LEAST_VELOCITY : STR_JUST_VELOCITY,
						to_display_speed(ge->last_speed),
						detailed ? STR_STATION_RATING_PERCENTAGE_COMMA : STR_EMPTY,
						rounded_speed_rating,
						get_vtype_rating_str(ge->last_vehicle_type));
				line_nr++;

				total_rating += speed_rating;
			}

			/* Wait time */
			{
				const auto wait_time_rating = GetWaitTimeRating(cs, ge);

				TextColour wait_time_stage = TextColour::Red;

				if (wait_time_rating >= 130) {
					wait_time_stage = TextColour::Green;
				} else if (wait_time_rating >= 95) {
					wait_time_stage = TextColour::Yellow;
				} else if (wait_time_rating >= 50) {
					wait_time_stage = TextColour::Gold;
				} else if (wait_time_rating >= 25) {
					wait_time_stage = TextColour::Orange;
				}

				this->data[line_nr] = GetString((ge->last_vehicle_type == VehicleType::Ship) ? STR_STATION_RATING_TOOLTIP_WAITTIME_SHIP : STR_STATION_RATING_TOOLTIP_WAITTIME,
						detailed ? STR_STATION_RATING_MAX_PERCENTAGE : STR_EMPTY,
						51,
						STR_STATION_RATING_TOOLTIP_WAITTIME_VALUE,
						wait_time_stage,
						(ge->time_since_pickup * STATION_RATING_TICKS) / DAY_TICKS,
						detailed ? STR_STATION_RATING_PERCENTAGE_COMMA : STR_EMPTY,
						RoundRating(wait_time_rating));
				line_nr++;

				total_rating += wait_time_rating;
			}

			/* Waiting cargo */
			{
				const auto cargo_rating = GetWaitingCargoRating(st, cs, ge);

				TextColour wait_units_stage = TextColour::Red;

				if (cargo_rating >= 40) {
					wait_units_stage = TextColour::Green;
				} else if (cargo_rating >= 30) {
					wait_units_stage = TextColour::Yellow;
				} else if (cargo_rating >= 0) {
					wait_units_stage = TextColour::Gold;
				} else if (cargo_rating >= -35) {
					wait_units_stage = TextColour::Orange;
				}

				this->data[line_nr] = GetString(STR_STATION_RATING_TOOLTIP_WAITING,
						detailed ? STR_STATION_RATING_MAX_PERCENTAGE_COMMA : STR_EMPTY,
						16,
						wait_units_stage,
						ge->max_waiting_cargo,
						waiting_decimals,
						detailed ? STR_STATION_RATING_PERCENTAGE_COMMA : STR_EMPTY,
						RoundRating(cargo_rating));
				line_nr++;

				total_rating += cargo_rating;
			}
		}

		if (!_cheats.station_rating.value) {
			/* Statue */
			const auto statue_rating = GetStatueRating(st);
			if (statue_rating > 0 || detailed) {
				StringID statue_value = STR_STATION_RATING_TOOLTIP_STATUE_NO;
				if (statue_rating > 0) {
					statue_value = st->town->statues.Test(st->owner) ? STR_STATION_RATING_TOOLTIP_STATUE_YES : STR_STATION_RATING_TOOLTIP_STATUE_OUTSTANDING;
				}
				this->data[line_nr] = GetString(STR_STATION_RATING_TOOLTIP_STATUE,
						detailed ? STR_STATION_RATING_MAX_PERCENTAGE : STR_EMPTY,
						10,
						statue_value,
						detailed ? STR_STATION_RATING_PERCENTAGE_COMMA : STR_EMPTY,
						(statue_rating > 0) ? 10 : 0);
				line_nr++;

				total_rating += statue_rating;
			}

			/* Vehicle age */
			{
				const auto age_rating = GetVehicleAgeRating(ge);

				TextColour age_stage = TextColour::Orange;

				if (age_rating >= 33) {
					age_stage = TextColour::Green;
				} else if (age_rating >= 20) {
					age_stage = TextColour::Yellow;
				} else if (age_rating >= 10) {
					age_stage = TextColour::Gold;
				}

				this->data[line_nr] = GetString(STR_STATION_RATING_TOOLTIP_AGE,
						detailed ? STR_STATION_RATING_MAX_PERCENTAGE : STR_EMPTY,
						13,
						age_stage,
						ge->last_age,
						detailed ? STR_STATION_RATING_PERCENTAGE_COMMA : STR_EMPTY,
						RoundRating(age_rating));
				line_nr++;

				total_rating += age_rating;
			}
		}

		total_rating = Clamp(total_rating, 0, 255);

		if (detailed) {
			this->data[line_nr] = GetString(STR_STATION_RATING_TOOLTIP_TOTAL_RATING, ToPercent8(total_rating));
			line_nr++;
		}

		this->data[line_nr] = {};
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, const Dimension &padding, Dimension &fill, Dimension &resize) override
	{
		if (widget != 0) return;

		size.height = WidgetDimensions::scaled.framerect.Vertical() + 2;

		for (uint i = 0; i <= RATING_TOOLTIP_MAX_LINES; i++) {
			if (this->data[i].empty()) break;

			uint width = GetStringBoundingBox(this->data[i]).width + WidgetDimensions::scaled.framerect.Horizontal() + 2;
			if (this->newgrf_rating_used && i >= 2 && i <= 4) {
				width += RATING_TOOLTIP_NEWGRF_INDENT;
			}
			size.width = std::max(size.width, width);
			size.height += GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.vsep_normal;
		}

		size.height -= WidgetDimensions::scaled.vsep_normal;
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		/* draw widget outlines */
		GfxFillRect(r.left, r.top, r.right, r.top + WidgetDimensions::scaled.bevel.top - 1, PC_BLACK);
		GfxFillRect(r.left, r.bottom - WidgetDimensions::scaled.bevel.bottom + 1, r.right, r.bottom, PC_BLACK);
		GfxFillRect(r.left, r.top, r.left + WidgetDimensions::scaled.bevel.left - 1,  r.bottom, PC_BLACK);
		GfxFillRect(r.right - WidgetDimensions::scaled.bevel.right + 1, r.top, r.right, r.bottom, PC_BLACK);

		int y = r.top + WidgetDimensions::scaled.framerect.top + 1;
		const int left0 = r.left + WidgetDimensions::scaled.framerect.left + 1;
		const int right0 = r.right - WidgetDimensions::scaled.framerect.right - 1;

		DrawString(left0, right0, y, this->data[0], TextColour::LightBlue, {AlignmentH::Centre, AlignmentV::Middle});

		y += GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.vsep_normal;

		for (uint i = 1; i <= RATING_TOOLTIP_MAX_LINES; i++) {
			if (this->data[i].empty()) break;

			int left = left0, right = right0;

			if (this->newgrf_rating_used && i >= 2 && i <= 4) {
				if (_current_text_dir == TD_RTL) {
					right -= RATING_TOOLTIP_NEWGRF_INDENT;
				} else {
					left += RATING_TOOLTIP_NEWGRF_INDENT;
				}
			}

			DrawString(left, right, y, this->data[i], TextColour::Black);

			y += GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.vsep_normal;
		}
	}

	void OnMouseLoop() override
	{
		if (!_cursor.in_window || !(_settings_client.gui.hover_delay_ms == 0 ? _right_button_down : _mouse_hovering)) {
			this->Close();
		}
	}
};

void GuiShowStationRatingTooltip(Window *parent, const Station *st, const CargoSpec *cs) {
	CloseWindowById(WindowClass::StationRatingTooltip, 0);
	new StationRatingTooltipWindow(parent, st, cs);
}

bool ShouldShowBaseStationViewportLabel(const BaseStation *bst)
{
	if (!_display_opt.Test(Station::IsExpected(bst) ? DisplayOption::ShowStationNames : DisplayOption::ShowWaypointNames)) return false;
	if (_display_opt.Test(DisplayOption::ShowCompetitorSigns) && (_local_company != bst->owner && bst->owner != OWNER_NONE)) return false;
	if (Waypoint::IsExpected(bst) && HasBit(Waypoint::From(bst)->waypoint_flags, WPF_HIDE_LABEL) && _settings_client.gui.allow_hiding_waypoint_labels &&
			!HasBit(_extra_display_opt, XDO_SHOW_HIDDEN_SIGNS)) return false;
	return true;
}
