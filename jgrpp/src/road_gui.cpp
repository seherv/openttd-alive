/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_gui.cpp GUI for building roads. */

#include "stdafx.h"
#include "gui.h"
#include "window_gui.h"
#include "station_cmd.h"
#include "station_gui.h"
#include "terraform_gui.h"
#include "viewport_func.h"
#include "command_func.h"
#include "road_cmd.h"
#include "station_func.h"
#include "window_func.h"
#include "vehicle_func.h"
#include "sound_func.h"
#include "company_func.h"
#include "drag_ghost.h"
#include "coverage_view.h"
#include "tunnelbridge.h"
#include "tunnelbridge_cmd.h"
#include "tunnelbridge_map.h"
#include "tilehighlight_func.h"
#include "company_base.h"
#include "hotkeys.h"
#include "road_gui.h"
#include "zoom_func.h"
#include "dropdown_type.h"
#include "dropdown_func.h"
#include "engine_base.h"
#include "error.h"
#include "station_base.h"
#include "waypoint_base.h"
#include "strings_func.h"
#include "core/geometry_func.hpp"
#include "date_func.h"
#include "station_map.h"
#include "waypoint_func.h"
#include "newgrf_badge_gui.h"
#include "newgrf_roadstop.h"
#include "debug.h"
#include "newgrf_station.h"
#include "core/backup_type.hpp"
#include "picker_gui.h"
#include "toolbar_gui.h"
#include "newgrf_extension.h"
#include "waypoint_cmd.h"

#include "widgets/road_widget.h"
#include "table/strings.h"

#include <array>

#include "motorway.h"
#include "road_light.h"
#include "road_bay.h"
#include "road_yard.h"
#include "half_tile_run.h"
#include "peeps/peep_council.h"
#include "peeps/peep_council_gui.h"
#include "safeguards.h"

static void ShowRVStationPicker(Window *parent, RoadStopType rs);
static void ShowRoadDepotPicker(Window *parent);
static void ShowBuildRoadWaypointPicker(Window *parent);

static bool _remove_button_clicked;
static bool _one_way_button_clicked;

static Axis _place_road_dir;
static bool _place_road_start_half_x;
static bool _place_road_start_half_y;
static bool _place_road_end_half;
static Point _place_road_start_fract; ///< Where in its tile a diagonal drag started, which picks a one-tile click's way.

static RoadType _cur_roadtype;

static DiagDirection _road_depot_orientation;

struct RoadWaypointPickerSelection {
	RoadStopClassID sel_class; ///< Selected road waypoint class.
	uint16_t sel_type; ///< Selected road waypoint type within the class.
};
static RoadWaypointPickerSelection _waypoint_gui; ///< Settings of the road waypoint picker.

struct RoadStopPickerSelection {
	RoadStopClassID sel_class; ///< Selected road stop class.
	uint16_t sel_type; ///< Selected road stop type within the class.
	DiagDirection orientation; ///< Selected orientation of the road stop.
};
static RoadStopPickerSelection _roadstop_gui;

/** Whether the stop window's pick builds a yard: a bay-stop facing of the default stop, as CmdBuildRoadStop does. */
static bool IsYardPicked(DiagDirection orientation)
{
	if (orientation >= DiagDirection::End) return false;
	return RoadStopClass::Get(_roadstop_gui.sel_class)->GetSpec(_roadstop_gui.sel_type) == nullptr;
}

/** Where the stop window's drag began, since a yard drag that meets a street moves the selection's start. */
static Point _stop_drag_anchor;

/**
 * Trims a yard drag until no bay it makes is deeper than #YARD_MAX_DEPTH, counting the yards it would join, so the
 * highlight never shows a yard CheckYardArea refuses for its depth. A drag whose entry meets a street keeps that end
 * and trims the head, whichever end it began at. Any other drag keeps its start. A start tile already too deep, behind a
 * full yard, stays as the 1-tile highlight a click would show, and the build refuses it.
 * @param pt The drag's end in world coordinates, as the viewport passes it.
 * @param type Bus or truck.
 * @return The end to select up to, with the selection's start set to match.
 */
static Point ClampYardDrag(Point pt, StationType type)
{
	if (pt.x == -1) return pt;
	const DiagDirection facing = _roadstop_gui.orientation;
	Point start = _stop_drag_anchor;
	/* VpSelectTilesWithMethod applies this station spread clamp next. It runs first here so the bays counted are the ones shown. */
	const int spread = (_settings_game.station.station_spread - 1) * TILE_SIZE;
	pt.x = start.x + Clamp(pt.x - start.x, -spread, spread);
	pt.y = start.y + Clamp(pt.y - start.y, -spread, spread);

	const bool along_x = DiagDirToAxis(facing) == Axis::X;
	const auto along = [along_x](Point &p) -> int & { return along_x ? p.x : p.y; };
	const auto dragged = [&]() { return TileArea(TileVirtXY(start.x, start.y), TileVirtXY(pt.x, pt.y)); };
	const bool street_low = facing == DiagDirection::NE || facing == DiagDirection::NW;
	const bool start_at_head = street_low ? along(start) > along(pt) : along(start) < along(pt);
	Point *trim = &pt;
	Point *keep = &start;
	if (start_at_head && DraggedYardMeetsStreet(dragged(), facing, type)) std::swap(trim, keep);
	for (;;) {
		const TileArea area = dragged();
		const uint depth = along_x ? area.w : area.h;
		if (depth <= 1 || DeepestDraggedYardBay(area, facing, type) <= YARD_MAX_DEPTH) break;
		along(*trim) += along(*trim) > along(*keep) ? -static_cast<int>(TILE_SIZE) : static_cast<int>(TILE_SIZE);
	}
	_thd.selstart = start;
	return pt;
}

static bool IsRoadStopEverAvailable(const RoadStopSpec *spec, StationType type)
{
	if (spec == nullptr) return true;

	if (spec->flags.Test(RoadStopSpecFlag::RoadOnly) && !RoadTypeIsRoad(_cur_roadtype)) return false;
	if (spec->flags.Test(RoadStopSpecFlag::TramOnly) && !RoadTypeIsTram(_cur_roadtype)) return false;

	if (type == StationType::RoadWaypoint && spec->stop_type != ROADSTOPTYPE_ALL) {
		if (spec->grf_prop.grffile != nullptr && HasBit(spec->grf_prop.grffile->observed_feature_tests, GFTOF_ROAD_STOPS)) return true;
	}

	switch (spec->stop_type) {
		case ROADSTOPTYPE_ALL: return true;
		case ROADSTOPTYPE_PASSENGER: return type == StationType::Bus;
		case ROADSTOPTYPE_FREIGHT: return type == StationType::Truck;
		default: NOT_REACHED();
	}
}

/**
 * Check whether a road stop type can be built.
 * @param spec The specification, or \c nullptr.
 * @param type The type of road stop that is being considered.
 * @return true if building is allowed.
 */
static bool IsRoadStopAvailable(const RoadStopSpec *spec, StationType type)
{
	if (spec == nullptr) return true;
	if (!IsRoadStopEverAvailable(spec, type)) return false;

	if (!spec->callback_mask.Test(RoadStopCallbackMask::Avail)) return true;

	uint16_t cb_res = GetRoadStopCallback(CBID_STATION_AVAILABILITY, 0, 0, spec, nullptr, INVALID_TILE, _cur_roadtype, type, 0);
	if (cb_res == CALLBACK_FAILED) return true;

	return Convert8bitBooleanCallback(spec->grf_prop.grffile, CBID_STATION_AVAILABILITY, cb_res);
}

void CcPlaySound_CONSTRUCTION_OTHER(const CommandCost &result, TileIndex tile)
{
	if (result.Succeeded() && _settings_client.sound.confirm) SndPlayTileFx(SND_1F_CONSTRUCTION_OTHER, tile);
}

/**
 * Callback to start placing a bridge.
 * @param tile Start tile of the bridge.
 * @param w The window to call back to when overbuilding a bridge.
 */
static void PlaceRoad_Bridge(TileIndex tile, Window *w)
{
	if (IsBridgeTile(tile)) {
		TileIndex other_tile = GetOtherTunnelBridgeEnd(tile);
		Point pt = {0, 0};
		w->OnPlaceMouseUp(VPM_X_OR_Y, DDSP_BUILD_BRIDGE, pt, other_tile, tile);
	} else {
		VpStartPlaceSizing(tile, VPM_X_OR_Y, DDSP_BUILD_BRIDGE);
	}
}

/**
 * Callback executed after a build road tunnel command has been called.
 *
 * @param result Whether the build succeeded.
 * @param start_tile Starting tile of the tunnel.
 */
void CcBuildRoadTunnel(const CommandCost &result, TileIndex start_tile)
{
	if (result.Succeeded()) {
		if (_settings_client.sound.confirm) SndPlayTileFx(SND_1F_CONSTRUCTION_OTHER, start_tile);
		if (!_settings_client.gui.persistent_buildingtools) ResetObjectToPlace();

		DiagDirection start_direction = ReverseDiagDir(GetTunnelBridgeDirection(start_tile));
		ConnectRoadToStructure(start_tile, start_direction);

		TileIndex end_tile = GetOtherTunnelBridgeEnd(start_tile);
		DiagDirection end_direction = ReverseDiagDir(GetTunnelBridgeDirection(end_tile));
		ConnectRoadToStructure(end_tile, end_direction);
	} else {
		SetRedErrorSquare(_build_tunnel_endtile);
	}
}

/**
 * If required, connects a new structure to an existing road or tram by building the missing roadbit.
 * @param tile Tile containing the structure to connect.
 * @param direction Direction to check.
 */
void ConnectRoadToStructure(TileIndex tile, DiagDirection direction)
{
	tile += TileOffsByDiagDir(direction);
	/* if there is a roadpiece just outside of the station entrance, build a connecting route */
	if (IsNormalRoadTile(tile)) {
		if (GetRoadBits(tile, GetRoadTramType(_cur_roadtype)).Any()) {
			Command<Commands::BuildRoad>::Post(tile, DiagDirToRoadBits(ReverseDiagDir(direction)), _cur_roadtype, {}, TownID::Invalid(), BuildRoadFlags::None);
		}
	}
}

void CcRoadDepot(const CommandCost &result, TileIndex tile, RoadType rt, DiagDirection dir)
{
	if (result.Failed()) return;

	if (_settings_client.sound.confirm) SndPlayTileFx(SND_1F_CONSTRUCTION_OTHER, tile);
	if (!_settings_client.gui.persistent_buildingtools) ResetObjectToPlace();
	ConnectRoadToStructure(tile, dir);
}

/**
 * Command callback for building road stops.
 * @param result Result of the build road stop command.
 * @param tile Start tile.
 * @param width Width of the road stop.
 * @param length Length of the road stop.
 * @param is_drive_through False for normal stops, true for drive-through.
 * @param dir Entrance direction (#DiagDirection) for normal stops. Converted to the axis for drive-through stops.
 * @param spec_class Road stop spec class.
 * @param spec_index Road stop spec index.
 * @see CmdBuildRoadStop
 */
void CcRoadStop(const CommandCost &result, TileIndex tile, uint8_t width, uint8_t length, RoadStopType stop_type, bool is_drive_through,
		DiagDirection dir, RoadType rt, RoadStopClassID spec_class, uint16_t spec_index, StationID station_to_join, bool adjacent, TileIndex)
{
	if (result.Failed()) return;

	if (_settings_client.sound.confirm) SndPlayTileFx(SND_1F_CONSTRUCTION_OTHER, tile);
	if (!_settings_client.gui.persistent_buildingtools) ResetObjectToPlace();

	bool connect_to_road = true;
	if (spec_class.base() < RoadStopClass::GetClassCount() && spec_index < RoadStopClass::Get(spec_class)->GetSpecCount()) {
		const RoadStopSpec *roadstopspec = RoadStopClass::Get(spec_class)->GetSpec(spec_index);
		if (roadstopspec != nullptr && roadstopspec->flags.Test(RoadStopSpecFlag::NoAutoRoadConnection)) connect_to_road = false;
	}

	if (connect_to_road) {
		TileArea roadstop_area(tile, width, length);
		for (TileIndex cur_tile : roadstop_area) {
			ConnectRoadToStructure(cur_tile, dir);
			/* For a drive-through road stop build connecting road for other entrance. */
			if (is_drive_through) ConnectRoadToStructure(cur_tile, ReverseDiagDir(dir));
		}
	}
}

/**
 * Place a new road stop.
 * @param start_tile First tile of the area.
 * @param end_tile Last tile of the area.
 * @param stop_type Type of stop (bus/truck).
 * @param adjacent Allow stations directly adjacent to other stations.
 * @param rt The roadtypes.
 * @param err_msg Error message to show.
 * @see CcRoadStop()
 */
static void PlaceRoadStop(TileIndex start_tile, TileIndex end_tile, RoadStopType stop_type, bool adjacent, RoadType rt, StringID err_msg)
{
	TileArea ta(start_tile, end_tile);
	DiagDirection ddir = _roadstop_gui.orientation;
	bool drive_through = ddir >= DiagDirection::End;
	if (drive_through) ddir = ddir - DiagDirection::End; // Adjust picker result to actual direction.
	RoadStopClassID spec_class = _roadstop_gui.sel_class;
	uint16_t spec_index = _roadstop_gui.sel_type;
	const TileIndex for_tile = NearestReachedIndustryTile(ta);

	auto proc = [=](bool test, StationID to_join) -> bool {
		if (test) {
			return Command<Commands::BuildRoadStop>::Do(CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildRoadStop>()), ta.tile, ta.w, ta.h, stop_type, drive_through,
					ddir, rt, spec_class, spec_index, StationID::Invalid(), adjacent, for_tile).Succeeded();
		} else {
			return Command<Commands::BuildRoadStop>::Post(err_msg, CommandCallback::RoadStop, ta.tile, ta.w, ta.h, stop_type, drive_through,
					ddir, rt, spec_class, spec_index, to_join, adjacent, for_tile);
		}
	};

	ShowSelectStationIfNeeded(ta, proc);
}

/**
 * Place a road waypoint.
 * @param tile Position to start dragging a waypoint.
 */
static void PlaceRoad_Waypoint(TileIndex tile)
{
	if (_remove_button_clicked) {
		VpStartPlaceSizing(tile, VPM_X_AND_Y, DDSP_REMOVE_ROAD_WAYPOINT);
		return;
	}

	Axis axis = GetAxisForNewRoadWaypoint(tile);
	if (IsValidAxis(axis)) {
		/* Valid tile for waypoints */
		VpStartPlaceSizing(tile, axis == Axis::X ? VPM_X_LIMITED : VPM_Y_LIMITED, DDSP_BUILD_ROAD_WAYPOINT);
		VpSetPlaceSizingLimit(_settings_game.station.station_spread);
	} else {
		/* Tile where we can't build rail waypoints. This is always going to fail,
		 * but provides the user with a proper error message. */
		Command<Commands::BuildRoadWaypoint>::Post(STR_ERROR_CAN_T_BUILD_ROAD_WAYPOINT, tile, Axis::X, 1, 1, ROADSTOP_CLASS_WAYP, 0, StationID::Invalid(), false);
	}
}

/**
 * Callback for placing a bus station.
 * @param tile Position to place the station.
 */
static void PlaceRoad_BusStation(TileIndex tile)
{
	if (_remove_button_clicked) {
		VpStartPlaceSizing(tile, VPM_X_AND_Y, DDSP_REMOVE_BUSSTOP);
	} else {
		if (_roadstop_gui.orientation < DiagDirection::End && !IsYardPicked(_roadstop_gui.orientation)) { // A bay stop of a NewGRF.
			VpStartPlaceSizing(tile, (DiagDirToAxis(_roadstop_gui.orientation) == Axis::X) ? VPM_X_LIMITED : VPM_Y_LIMITED, DDSP_BUILD_BUSSTOP);
		} else {
			VpStartPlaceSizing(tile, VPM_X_AND_Y_LIMITED, DDSP_BUILD_BUSSTOP);
		}
		VpSetPlaceSizingLimit(_settings_game.station.station_spread);
		_stop_drag_anchor = _thd.selstart;
	}
}

/**
 * Callback for placing a truck station.
 * @param tile Position to place the station.
 */
static void PlaceRoad_TruckStation(TileIndex tile)
{
	if (_remove_button_clicked) {
		VpStartPlaceSizing(tile, VPM_X_AND_Y, DDSP_REMOVE_TRUCKSTOP);
	} else {
		if (_roadstop_gui.orientation < DiagDirection::End && !IsYardPicked(_roadstop_gui.orientation)) { // A bay stop of a NewGRF.
			VpStartPlaceSizing(tile, (DiagDirToAxis(_roadstop_gui.orientation) == Axis::X) ? VPM_X_LIMITED : VPM_Y_LIMITED, DDSP_BUILD_TRUCKSTOP);
		} else {
			VpStartPlaceSizing(tile, VPM_X_AND_Y_LIMITED, DDSP_BUILD_TRUCKSTOP);
		}
		VpSetPlaceSizingLimit(_settings_game.station.station_spread);
		_stop_drag_anchor = _thd.selstart;
	}
}

typedef void OnButtonClick(Window *w);

/**
 * Toggles state of the Remove button of Build road toolbar
 * @param w window the button belongs to
 */
static void ToggleRoadButton_Remove(Window *w)
{
	w->ToggleWidgetLoweredState(WID_ROT_REMOVE);
	w->SetWidgetDirty(WID_ROT_REMOVE);
	_remove_button_clicked = w->IsWidgetLowered(WID_ROT_REMOVE);
	SetSelectionRed(_remove_button_clicked);
}

/**
 * Updates the Remove button because of Ctrl state change
 * @param w window the button belongs to
 * @return true iff the remove button was changed
 */
static bool RoadToolbar_CtrlChanged(Window *w)
{
	if (w->IsWidgetDisabled(WID_ROT_REMOVE)) return false;

	/* allow ctrl to switch remove mode only for these widgets */
	for (WidgetID i = WID_ROT_ROAD_NS; i <= WID_ROT_AUTOROAD; i++) {
		/* A tram toolbar has no Road N-S or E-W. */
		if (w->GetWidget<NWidgetCore>(i) == nullptr) continue;
		if (w->IsWidgetLowered(i)) {
			ToggleRoadButton_Remove(w);
			return true;
		}
	}

	return false;
}

/**
 * The direction of a motorway drag. A one-tile drag runs from the half of the tile pressed to the half the cursor is in.
 * @param start The first tile of the drag.
 * @param end The tile the cursor is on.
 * @return The direction.
 */
static DiagDirection MotorwayDragDirection(TileIndex start, TileIndex end)
{
	if (start != end) return DiagdirBetweenTiles(start, end);
	const Axis axis = _place_road_dir == Axis::Invalid ? Axis::X : _place_road_dir;
	const bool start_half = axis == Axis::Y ? _place_road_start_half_y : _place_road_start_half_x;
	const DiagDirection forward = AxisToDiagDir(axis);
	return (start_half && !_place_road_end_half) ? ReverseDiagDir(forward) : forward;
}

/** The track of the held drag of a tool that drags as the rail tools do. The drawn highlight can lag a frame behind it. */
static Track RoadDragTrack()
{
	return static_cast<Track>(_thd.next_drawstyle & HT_DIR_MASK);
}

/** The diagonal run a held drag from @p start to @p end along half-tile track @p track lays, as its command takes it. */
static RoadGhostDrag DiagonalRoadDrag(TileIndex start, TileIndex end, Track track)
{
	/* A click on one tile sets the way toward the piece's end nearer the click, as a stock one-tile click picks its half. */
	const Point fract = _place_road_start_fract;
	const bool forward_half = (track == TRACK_UPPER || track == TRACK_LOWER) ? fract.y > fract.x : fract.x + fract.y > static_cast<int>(TILE_SIZE);
	RoadGhostDrag drag;
	drag.start = start;
	drag.end = end;
	drag.roadtype = _cur_roadtype;
	drag.track = track;
	drag.one_way = _one_way_button_clicked;
	drag.back = start == end && !forward_half;
	return drag;
}

/** The straight a held drag from @p start to @p end along the placing axis lays, as its command takes it. */
static RoadGhostDrag StraightRoadDrag(TileIndex start, TileIndex end)
{
	RoadGhostDrag drag;
	drag.start = start;
	drag.end = end;
	drag.roadtype = _cur_roadtype;
	drag.track = AxisToTrack(_place_road_dir);
	drag.one_way = _one_way_button_clicked;
	drag.start_half = _place_road_dir == Axis::Y ? _place_road_start_half_y : _place_road_start_half_x;
	drag.end_half = _place_road_end_half;
	drag.bridge_type = GetLastRoadBridgeType();
	if (IsMotorwayRoadType(_cur_roadtype)) drag.flow = MotorwayDragDirection(start, end);
	return drag;
}

/**
 * Show the outline of the motorway drag in progress: both sides with their arrows, red when the drag would fail.
 * @param start The first tile of the drag.
 * @param end The tile the cursor is on.
 */
static void UpdateMotorwayPreview(TileIndex start, TileIndex end)
{
	const DiagDirection dir = MotorwayDragDirection(start, end);
	MotorwayPlan plan = PlanMotorway(start, end, dir, _remove_button_clicked);
	const bool ok = plan.error == INVALID_STRING_ID &&
			Command<Commands::BuildMotorway>::Do(CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildMotorway>()), end, start, _cur_roadtype, dir, _remove_button_clicked).Succeeded();
	if (plan.tiles.empty() && IsValidDiagDirection(dir)) {
		for (TileIndex tile = start;; tile = TileAddByDiagDir(tile, dir)) {
			plan.tiles.push_back({tile, ROAD_NONE, DiagDirection::Invalid, MotorwayStep::Keep});
			if (tile == end || DiagdirBetweenTiles(tile, end) != dir) break;
		}
	}
	SetMotorwayPreview(std::move(plan), ok, _remove_button_clicked);
}

/** The last ordinary road type a road toolbar showed, which a motorway toolbar's ramps take. */
static RoadType _last_ordinary_roadtype = INVALID_ROADTYPE;

/** The road type of the ramps a toolbar of @p roadtype builds. */
static RoadType RampRoadType(RoadType roadtype)
{
	if (!IsMotorwayRoadType(roadtype)) return roadtype;
	for (const RoadType rt : {_last_ordinary_roadtype, ROADTYPE_ROAD}) {
		if (rt != INVALID_ROADTYPE && HasRoadTypeAvail(_local_company, rt)) return rt;
	}
	const auto ordinary = std::ranges::find_if(_sorted_roadtypes, [](RoadType rt) { return RoadTypeIsRoad(rt) && !IsMotorwayRoadType(rt) && HasRoadTypeAvail(_local_company, rt); });
	return ordinary == _sorted_roadtypes.end() ? ROADTYPE_ROAD : *ordinary;
}

/** Posts the ramps the ghost shows, a refused one too, so its error names the reason. */
static void PostRampBuild(const std::optional<RampBuild> &build)
{
	if (!build.has_value()) {
		ShowErrorMessage(GetEncodedString(STR_ERROR_CAN_T_BUILD_RAMP), GetEncodedString(STR_ERROR_RAMP_DRAG_TO_ROAD), WarningLevel::Info);
		return;
	}
	if (const RampAsk *ramp = std::get_if<RampAsk>(&*build)) {
		Command<Commands::BuildRamp>::Post(STR_ERROR_CAN_T_BUILD_RAMP, CommandCallback::PlaySound_CONSTRUCTION_OTHER, ramp->join, ramp->target, ramp->roadtype, ramp->entry, ramp->square);
		return;
	}
	const CornerRampsAsk &corners = std::get<CornerRampsAsk>(*build);
	Command<Commands::BuildCrossingRamps>::Post(STR_ERROR_CAN_T_BUILD_RAMP, CommandCallback::PlaySound_CONSTRUCTION_OTHER, corners.spot, corners.roadtype, corners.corners);
}

/** Road toolbar window handler. */
struct BuildRoadToolbarWindow : Window {
	RoadType roadtype = INVALID_ROADTYPE; ///< Road type to build.
	WidgetID last_started_action = INVALID_WIDGET; ///< Last started user action.

	BuildRoadToolbarWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc), roadtype(_cur_roadtype)
	{
		this->CreateNestedTree();
		this->FinishInitNested(window_number);
		this->SetWidgetDisabledState(WID_ROT_REMOVE, true);

		if (RoadTypeIsRoad(this->roadtype)) {
			this->SetWidgetDisabledState(WID_ROT_ONE_WAY, true);
		}

		/* Asked first, since OnInvalidateData closes the window on a road type the company lacks. */
		this->AskCouncilCentreOutline();
		this->OnInvalidateData();

		if (_settings_client.gui.link_terraform_toolbar) ShowTerraformToolbar(this);
	}

	/** A game's road toolbar shows the old centres councils keep trucks or diesel buses out of, a tram toolbar the clean ones. A scenario editor toolbar shows none. */
	void AskCouncilCentreOutline() const
	{
		if (this->window_class != WindowClass::BuildToolbar) {
			SetCouncilCentreAsker(this, 0);
			return;
		}
		const uint16_t clean = CouncilKindBit(CouncilKind::CleanCentre);
		SetCouncilCentreAsker(this, RoadTypeIsRoad(this->roadtype) ? CouncilKindBit(CouncilKind::Trucks) | clean : clean);
	}

	void Close([[maybe_unused]] int data = 0) override
	{
		SetCouncilCentreAsker(this, 0);
		if (_game_mode == GameMode::Normal && (this->IsWidgetLowered(WID_ROT_BUS_STATION) || this->IsWidgetLowered(WID_ROT_TRUCK_STATION))) SetViewportCatchmentStation(nullptr, true);
		if (_game_mode == GameMode::Normal && this->IsWidgetLowered(WID_ROT_BUILD_WAYPOINT)) SetViewportCatchmentWaypoint(nullptr, true);
		if (_settings_client.gui.link_terraform_toolbar) CloseWindowById(WindowClass::ScenarioGenerateLandscape, 0, false);
		CloseWindowById(WindowClass::JoinStation, 0);
		ClearMotorwayPreview();
		ClearDragGhost();
		if (_motorway_ramp_hint) {
			_motorway_ramp_hint = false;
			MarkWholeScreenDirty();
		}
		this->Window::Close();
	}

	/**
	 * Some data on this window has become invalid.
	 * @param data Information about the changed data.
	 * @param gui_scope Whether the call is done from GUI scope. You may not do everything when not in GUI scope. See #InvalidateWindowData() for details.
	 */
	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;

		if (_cur_roadtype != this->roadtype) {
			bool close_build_station = this->ModifyRoadType(_cur_roadtype);

			/* Update cursor and all sub windows. */
			if (_thd.GetCallbackWnd() == this) SetCursor(this->GetCursorForWidget(this->last_started_action), PAL_NONE);
			for (WindowClass cls : {WindowClass::BuildBusStation, WindowClass::BuildTruckStation, WindowClass::BuildWaypoint, WindowClass::BuildDepot}) {
				SetWindowDirty(cls, TransportType::Road);
			}

			if (close_build_station) {
				CloseWindowById(WindowClass::BuildBusStation, TransportType::Road);
				CloseWindowById(WindowClass::BuildTruckStation, TransportType::Road);
			}
		}

		if (!ValParamRoadType(this->roadtype)) {
			/* Close toolbar if road type is not available. */
			this->Close();
			return;
		}

		RoadTramType rtt = GetRoadTramType(this->roadtype);

		bool can_build = CanBuildVehicleInfrastructure(VehicleType::Road, rtt);
		this->SetWidgetsDisabledState(!can_build,
			WID_ROT_DEPOT,
			WID_ROT_BUILD_WAYPOINT,
			WID_ROT_BUS_STATION,
			WID_ROT_TRUCK_STATION);
		if (!can_build) {
			CloseWindowById(WindowClass::BuildBusStation, TransportType::Road);
			CloseWindowById(WindowClass::BuildTruckStation, TransportType::Road);
			CloseWindowById(WindowClass::BuildDepot, TransportType::Road);
			CloseWindowById(WindowClass::BuildWaypoint, TransportType::Road);
		}

		if (_game_mode != GameMode::Editor) {
			if (!can_build) {
				/* Show in the tooltip why this button is disabled. */
				this->GetWidget<NWidgetCore>(WID_ROT_DEPOT)->SetToolTip(STR_TOOLBAR_DISABLED_NO_VEHICLE_AVAILABLE);
				this->GetWidget<NWidgetCore>(WID_ROT_BUILD_WAYPOINT)->SetToolTip(STR_TOOLBAR_DISABLED_NO_VEHICLE_AVAILABLE);
				this->GetWidget<NWidgetCore>(WID_ROT_BUS_STATION)->SetToolTip(STR_TOOLBAR_DISABLED_NO_VEHICLE_AVAILABLE);
				this->GetWidget<NWidgetCore>(WID_ROT_TRUCK_STATION)->SetToolTip(STR_TOOLBAR_DISABLED_NO_VEHICLE_AVAILABLE);
			} else {
				this->GetWidget<NWidgetCore>(WID_ROT_DEPOT)->SetToolTip(rtt == RoadTramType::Road ? STR_ROAD_TOOLBAR_TOOLTIP_BUILD_ROAD_VEHICLE_DEPOT : STR_ROAD_TOOLBAR_TOOLTIP_BUILD_TRAM_VEHICLE_DEPOT);
				this->GetWidget<NWidgetCore>(WID_ROT_BUILD_WAYPOINT)->SetToolTip(rtt == RoadTramType::Road ? STR_ROAD_TOOLBAR_TOOLTIP_CONVERT_ROAD_TO_WAYPOINT : STR_ROAD_TOOLBAR_TOOLTIP_CONVERT_TRAM_TO_WAYPOINT);
				this->GetWidget<NWidgetCore>(WID_ROT_BUS_STATION)->SetToolTip(rtt == RoadTramType::Road ? STR_ROAD_TOOLBAR_TOOLTIP_BUILD_BUS_STATION : STR_ROAD_TOOLBAR_TOOLTIP_BUILD_PASSENGER_TRAM_STATION);
				this->GetWidget<NWidgetCore>(WID_ROT_TRUCK_STATION)->SetToolTip(rtt == RoadTramType::Road ? STR_ROAD_TOOLBAR_TOOLTIP_BUILD_TRUCK_LOADING_BAY : STR_ROAD_TOOLBAR_TOOLTIP_BUILD_CARGO_TRAM_STATION);
			}
		}

		if (RoadTypeIsRoad(this->roadtype) && !IsMotorwayRoadType(this->roadtype)) _last_ordinary_roadtype = this->roadtype;
		this->UpdateMotorwayWidgets();
		this->UpdateHalfPieceWidgets();
		this->UpdateMotorwayRampHint();
	}

	/** Grey out Road N-S and Road E-W for a road type that has no diagonal pieces. A tram toolbar lacks them. */
	void UpdateHalfPieceWidgets()
	{
		const bool available = CanLayRoadHalfPieces(this->roadtype);
		bool tool_lost = false;
		for (WidgetID widget : {WID_ROT_ROAD_NS, WID_ROT_ROAD_EW}) {
			NWidgetCore *nw = this->GetWidget<NWidgetCore>(widget);
			if (nw == nullptr) continue;
			if (!available) tool_lost |= this->IsWidgetLowered(widget);
			if (!available) this->SetWidgetLoweredState(widget, false);
			this->SetWidgetDisabledState(widget, !available);
			nw->SetToolTip(available ? STR_ROAD_TOOLBAR_TOOLTIP_BUILD_ROAD_SECTION : STR_ROAD_TOOLBAR_TOOLTIP_NO_DIAGONAL);
		}
		if (tool_lost) ResetObjectToPlace();
		/* Autoroad's highlight follows the road type, so a switch while it is picked swaps the place mode. */
		if (_thd.GetCallbackWnd() == this && this->IsWidgetLowered(WID_ROT_AUTOROAD)) {
			_thd.place_mode = this->GetHighLightStyleForWidget(WID_ROT_AUTOROAD);
		}
	}

	/** Grey out the tools a motorway has no use for. Each tooltip says why. */
	void UpdateMotorwayWidgets()
	{
		static constexpr std::pair<WidgetID, StringID> greyed[] = {
			{WID_ROT_DEPOT, STR_ROAD_TOOLBAR_TOOLTIP_MOTORWAY_NO_DEPOTS},
			{WID_ROT_BUS_STATION, STR_ROAD_TOOLBAR_TOOLTIP_MOTORWAY_NO_STOPS},
			{WID_ROT_TRUCK_STATION, STR_ROAD_TOOLBAR_TOOLTIP_MOTORWAY_NO_STOPS},
			{WID_ROT_ONE_WAY, STR_ROAD_TOOLBAR_TOOLTIP_MOTORWAY_ONE_WAY},
			{WID_ROT_ROAD_LIGHTS, STR_ROAD_TOOLBAR_TOOLTIP_MOTORWAY_NO_LIGHTS},
		};
		const bool motorway = IsMotorwayRoadType(this->roadtype);
		bool tool_lost = false;
		for (const auto &[widget, tooltip] : greyed) {
			NWidgetCore *nw = this->GetWidget<NWidgetCore>(widget);
			if (nw == nullptr) continue;
			if (motorway) {
				tool_lost |= this->IsWidgetLowered(widget) && widget != WID_ROT_ONE_WAY;
				this->SetWidgetLoweredState(widget, false);
				this->DisableWidget(widget);
				nw->SetToolTip(tooltip);
			} else if (widget == WID_ROT_ONE_WAY) {
				/* A drag tool held through a switch from a motorway gets the button back, as a click on it gives it. */
				const bool drag_tool = this->IsWidgetLowered(WID_ROT_ROAD_NS) || this->IsWidgetLowered(WID_ROT_ROAD_X) || this->IsWidgetLowered(WID_ROT_ROAD_EW) || this->IsWidgetLowered(WID_ROT_ROAD_Y) || this->IsWidgetLowered(WID_ROT_AUTOROAD);
				this->SetWidgetDisabledState(widget, !drag_tool);
				nw->SetToolTip(STR_ROAD_TOOLBAR_TOOLTIP_TOGGLE_ONE_WAY_ROAD);
			} else if (widget == WID_ROT_ROAD_LIGHTS) {
				this->EnableWidget(widget);
				nw->SetToolTip(STR_ROAD_TOOLBAR_TOOLTIP_ROAD_LIGHTS);
			}
		}
		if (tool_lost) ResetObjectToPlace();
		if (motorway) {
			for (WindowClass cls : {WindowClass::BuildBusStation, WindowClass::BuildTruckStation, WindowClass::BuildDepot}) {
				CloseWindowById(cls, TransportType::Road);
			}
		}
		this->SetDirty();
	}

	/** Whether the ramp tool is in use. The tram and scenario toolbars have no button for it. */
	bool HoldsRampTool() const
	{
		const NWidgetCore *button = this->GetWidget<NWidgetCore>(WID_ROT_RAMP);
		return button != nullptr && button->IsLowered();
	}

	/** Light up the motorway tiles that can take a ramp while the Ramp button is in use. */
	void UpdateMotorwayRampHint()
	{
		const bool hint = this->HoldsRampTool();
		if (hint == _motorway_ramp_hint) return;
		_motorway_ramp_hint = hint;
		MarkWholeScreenDirty();
	}

	void OnInit() override
	{
		/* Configure the road toolbar for the roadtype. */
		const RoadTypeInfo *rti = GetRoadTypeInfo(this->roadtype);
		this->GetWidget<NWidgetCore>(WID_ROT_ROAD_X)->SetSprite(rti->gui_sprites.build_x_road);
		this->GetWidget<NWidgetCore>(WID_ROT_ROAD_Y)->SetSprite(rti->gui_sprites.build_y_road);
		this->GetWidget<NWidgetCore>(WID_ROT_AUTOROAD)->SetSprite(rti->gui_sprites.auto_road);
		if (_game_mode != GameMode::Editor) {
			this->GetWidget<NWidgetCore>(WID_ROT_DEPOT)->SetSprite(rti->gui_sprites.build_depot);
		}
		this->GetWidget<NWidgetCore>(WID_ROT_CONVERT_ROAD)->SetSprite(rti->gui_sprites.convert_road);
		this->GetWidget<NWidgetCore>(WID_ROT_BUILD_TUNNEL)->SetSprite(rti->gui_sprites.build_tunnel);
		if (rti->extra_flags.Test(RoadTypeExtraFlag::NoTunnels)) this->DisableWidget(WID_ROT_BUILD_TUNNEL);
	}

	/**
	 * Switch to another road type.
	 * @param roadtype New road type.
	 * @return true if RoadTramType has changed.
	 */
	bool ModifyRoadType(RoadType roadtype)
	{
		bool result = RoadTypeIsRoad(this->roadtype) != RoadTypeIsRoad(roadtype);

		this->roadtype = roadtype;
		this->ReInit();
		this->AskCouncilCentreOutline();
		return result;
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_ROT_CAPTION) {
			const RoadTypeInfo *rti = GetRoadTypeInfo(this->roadtype);
			if (rti->max_speed > 0) {
				return GetString(STR_TOOLBAR_ROADTYPE_VELOCITY, rti->strings.toolbar_caption, PackVelocity(rti->max_speed / 2, VehicleType::Road));
			}
			return GetString(rti->strings.toolbar_caption);

		}

		return this->Window::GetWidgetString(widget, stringid);
	}

	/**
	 * Update the remove button lowered state of the road toolbar
	 *
	 * @param clicked_widget The widget which the client clicked just now
	 */
	void UpdateOptionWidgetStatus(RoadToolbarWidgets clicked_widget)
	{
		/* The remove and the one way button state is driven
		 * by the other buttons so they don't act on themselves.
		 * Both are only valid if they are able to apply as options. */
		switch (clicked_widget) {
			case WID_ROT_REMOVE:
				if (RoadTypeIsRoad(this->roadtype)) {
					this->RaiseWidget(WID_ROT_ONE_WAY);
					this->SetWidgetDirty(WID_ROT_ONE_WAY);
				}

				break;

			case WID_ROT_ONE_WAY:
				this->RaiseWidget(WID_ROT_REMOVE);
				this->SetWidgetDirty(WID_ROT_REMOVE);
				break;

			case WID_ROT_BUS_STATION:
			case WID_ROT_TRUCK_STATION:
			case WID_ROT_BUILD_WAYPOINT:
				if (RoadTypeIsRoad(this->roadtype)) this->DisableWidget(WID_ROT_ONE_WAY);
				this->SetWidgetDisabledState(WID_ROT_REMOVE, !this->IsWidgetLowered(clicked_widget));
				break;

			case WID_ROT_ROAD_NS:
			case WID_ROT_ROAD_EW:
			case WID_ROT_ROAD_X:
			case WID_ROT_ROAD_Y:
			case WID_ROT_AUTOROAD:
				this->SetWidgetDisabledState(WID_ROT_REMOVE, !this->IsWidgetLowered(clicked_widget));
				if (RoadTypeIsRoad(this->roadtype) && !IsMotorwayRoadType(this->roadtype)) {
					this->SetWidgetDisabledState(WID_ROT_ONE_WAY, !this->IsWidgetLowered(clicked_widget));
				}
				break;

			default:
				/* When any other buttons than road/station, raise and
				 * disable the removal button */
				this->SetWidgetDisabledState(WID_ROT_REMOVE, true);
				this->SetWidgetLoweredState(WID_ROT_REMOVE, false);

				if (RoadTypeIsRoad(this->roadtype)) {
					this->SetWidgetDisabledState(WID_ROT_ONE_WAY, true);
					this->SetWidgetLoweredState(WID_ROT_ONE_WAY, false);
				}

				break;
		}
	}

	/**
	 * Returns corresponding cursor for provided button.
	 * @param widget Widget ID of the button.
	 * @return Corresponding cursor ID.
	 */
	CursorID GetCursorForWidget(WidgetID widget)
	{
		switch (widget) {
			case WID_ROT_ROAD_NS: return SPR_CURSOR_ROAD_NS;
			case WID_ROT_ROAD_EW: return SPR_CURSOR_ROAD_EW;
			case WID_ROT_ROAD_X: return GetRoadTypeInfo(this->roadtype)->cursor.road_nwse;
			case WID_ROT_ROAD_Y: return GetRoadTypeInfo(this->roadtype)->cursor.road_swne;
			case WID_ROT_AUTOROAD: return GetRoadTypeInfo(this->roadtype)->cursor.autoroad;
			case WID_ROT_DEMOLISH: return ANIMCURSOR_DEMOLISH;
			case WID_ROT_DEPOT: return GetRoadTypeInfo(this->roadtype)->cursor.depot;
			case WID_ROT_BUILD_WAYPOINT: return SPR_CURSOR_WAYPOINT;
			case WID_ROT_BUS_STATION: return SPR_CURSOR_BUS_STATION;
			case WID_ROT_TRUCK_STATION: return SPR_CURSOR_TRUCK_STATION;
			case WID_ROT_BUILD_BRIDGE: return SPR_CURSOR_BRIDGE;
			case WID_ROT_BUILD_TUNNEL: return GetRoadTypeInfo(this->roadtype)->cursor.tunnel;
			case WID_ROT_CONVERT_ROAD: return GetRoadTypeInfo(this->roadtype)->cursor.convert_road;
			case WID_ROT_ROAD_LIGHTS: return SPR_CURSOR_ROAD_LIGHTS;
			case WID_ROT_RAMP: return SPR_CURSOR_MOTORWAY_RAMP;
			default: NOT_REACHED();
		}
	}

	/**
	 * Returns corresponding high light style for provided button.
	 * @param widget Widget ID of the button.
	 * @return Corresponding high light style.
	 */
	HighLightStyle GetHighLightStyleForWidget(WidgetID widget) const
	{
		switch (widget) {
			case WID_ROT_ROAD_NS: return HT_LINE | HT_DIR_VL | HT_TILE_BORDER;
			case WID_ROT_ROAD_EW: return HT_LINE | HT_DIR_HL | HT_TILE_BORDER;
			case WID_ROT_ROAD_X: return HT_RECT;
			case WID_ROT_ROAD_Y: return HT_RECT;
			case WID_ROT_AUTOROAD: return CanLayRoadHalfPieces(this->roadtype) ? HT_RAIL | HT_TILE_BORDER : HT_RECT;
			case WID_ROT_DEMOLISH: return HT_RECT | HT_DIAGONAL;
			case WID_ROT_DEPOT: return HT_RECT;
			case WID_ROT_BUILD_WAYPOINT: return HT_RECT;
			case WID_ROT_BUS_STATION: return HT_RECT;
			case WID_ROT_TRUCK_STATION: return HT_RECT;
			case WID_ROT_BUILD_BRIDGE: return HT_RECT;
			case WID_ROT_BUILD_TUNNEL: return HT_SPECIAL | HT_TUNNEL;
			case WID_ROT_CONVERT_ROAD: return HT_RECT | HT_DIAGONAL;
			case WID_ROT_ROAD_LIGHTS: return HT_RECT;
			case WID_ROT_RAMP: return HT_RECT;
			default: NOT_REACHED();
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		bool started = false;
		_remove_button_clicked = false;
		_one_way_button_clicked = false;

		if (widget != WID_ROT_ONE_WAY && widget != WID_ROT_REMOVE) {
			started = HandlePlacePushButton(this, widget, this->GetCursorForWidget(widget), this->GetHighLightStyleForWidget(widget));
			this->last_started_action = widget;
		}

		switch (widget) {
			case WID_ROT_DEPOT:
				if (started) {
					ShowRoadDepotPicker(this);
				}
				break;

			case WID_ROT_BUILD_WAYPOINT:
				if (started) {
					ShowBuildRoadWaypointPicker(this);
				}
				break;

			case WID_ROT_BUS_STATION:
				if (started) {
					ShowRVStationPicker(this, RoadStopType::Bus);
				}
				break;

			case WID_ROT_TRUCK_STATION:
				if (started) {
					ShowRVStationPicker(this, RoadStopType::Truck);
				}
				break;

			case WID_ROT_ONE_WAY:
				if (this->IsWidgetDisabled(WID_ROT_ONE_WAY)) return;
				this->SetDirty();
				this->ToggleWidgetLoweredState(WID_ROT_ONE_WAY);
				SetSelectionRed(false);
				break;

			case WID_ROT_REMOVE:
				if (this->IsWidgetDisabled(WID_ROT_REMOVE)) return;

				CloseWindowById(WindowClass::JoinStation, 0);
				ToggleRoadButton_Remove(this);
				SndClickBeep();
				break;
		}
		this->UpdateOptionWidgetStatus(static_cast<RoadToolbarWidgets>(widget));
		if (_ctrl_pressed) RoadToolbar_CtrlChanged(this);
		this->UpdateMotorwayRampHint();
	}

	/**
	* Selects new RoadType based on SpecialHotkeys and order defined in _sorted_roadtypes.
	* @param hotkey Defines what action to perform.
	* @return EventState::Handled if hotkey was accepted.
	*/
	EventState ChangeRoadTypeOnHotkey(int hotkey)
	{
		auto [index, step] = GetListIndexStep(SpecialListHotkeys(hotkey), _sorted_roadtypes, this->roadtype);

		while (RoadTypeIsRoad(_sorted_roadtypes[index]) != RoadTypeIsRoad(this->roadtype) || !HasRoadTypeAvail(_local_company, _sorted_roadtypes[index])) {
			index = (index + step) % _sorted_roadtypes.size();
		}

		_cur_roadtype = _sorted_roadtypes[index];
		if (RoadTypeIsRoad(_cur_roadtype)) {
			_last_built_roadtype = _cur_roadtype;
		} else {
			_last_built_tramtype = _cur_roadtype;
		}
		this->ModifyRoadType(_cur_roadtype);
		this->OnInvalidateData();

		if (_thd.GetCallbackWnd() == this) SetCursor(this->GetCursorForWidget(this->last_started_action), PAL_NONE);
		for (WindowClass cls : {WindowClass::BuildBusStation, WindowClass::BuildTruckStation, WindowClass::BuildWaypoint, WindowClass::BuildDepot}) {
			SetWindowDirty(cls, TransportType::Road);
		}

		return EventState::Handled;
	}

	EventState OnHotkey(int hotkey) override
	{
		if (IsSpecialHotkey(hotkey)) return this->ChangeRoadTypeOnHotkey(hotkey);
		MarkTileDirtyByTile(TileVirtXY(_thd.pos.x, _thd.pos.y)); // redraw tile selection
		return Window::OnHotkey(hotkey);
	}

	void OnPlaceObject([[maybe_unused]] Point pt, TileIndex tile) override
	{
		_remove_button_clicked = this->IsWidgetLowered(WID_ROT_REMOVE);
		_one_way_button_clicked = RoadTypeIsRoad(this->roadtype) ? this->IsWidgetLowered(WID_ROT_ONE_WAY) : false;
		switch (this->last_started_action) {
			case WID_ROT_ROAD_X:
				_place_road_dir = Axis::X;
				_place_road_start_half_x = _tile_fract_coords.x >= 8;
				VpStartPlaceSizing(tile, VPM_FIX_Y, DDSP_PLACE_ROAD_X_DIR);
				this->StartMotorwayPreview(tile, _place_road_start_half_x);
				break;

			case WID_ROT_ROAD_Y:
				_place_road_dir = Axis::Y;
				_place_road_start_half_y = _tile_fract_coords.y >= 8;
				VpStartPlaceSizing(tile, VPM_FIX_X, DDSP_PLACE_ROAD_Y_DIR);
				this->StartMotorwayPreview(tile, _place_road_start_half_y);
				break;

			case WID_ROT_ROAD_NS:
				_place_road_start_fract = _tile_fract_coords;
				VpStartPlaceSizing(tile, VPM_FIX_VERTICAL | VPM_RAILDIRS, DDSP_PLACE_ROAD_RAILDIRS);
				break;

			case WID_ROT_ROAD_EW:
				_place_road_start_fract = _tile_fract_coords;
				VpStartPlaceSizing(tile, VPM_FIX_HORIZONTAL | VPM_RAILDIRS, DDSP_PLACE_ROAD_RAILDIRS);
				break;

			case WID_ROT_AUTOROAD:
				_place_road_start_fract = _tile_fract_coords;
				_place_road_dir = Axis::Invalid;
				_place_road_start_half_x = _tile_fract_coords.x >= 8;
				_place_road_start_half_y = _tile_fract_coords.y >= 8;
				if (CanLayRoadHalfPieces(this->roadtype)) {
					VpStartPlaceSizing(tile, VPM_RAILDIRS, DDSP_PLACE_ROAD_RAILDIRS);
					/* A click too short to drag ends on the half it started in. */
					_place_road_end_half = RoadDragTrack() == TRACK_Y ? _place_road_start_half_y : _place_road_start_half_x;
					break;
				}
				VpStartPlaceSizing(tile, VPM_X_OR_Y, DDSP_PLACE_AUTOROAD);
				break;

			case WID_ROT_DEMOLISH:
				PlaceProc_DemolishArea(tile);
				break;

			case WID_ROT_DEPOT:
				Command<Commands::BuildRoadDepot>::Post(GetRoadTypeInfo(this->roadtype)->strings.err_depot, CommandCallback::RoadDepot,
						tile, _cur_roadtype, _road_depot_orientation);
				break;

			case WID_ROT_BUILD_WAYPOINT:
				PlaceRoad_Waypoint(tile);
				break;

			case WID_ROT_BUS_STATION:
				PlaceRoad_BusStation(tile);
				break;

			case WID_ROT_TRUCK_STATION:
				PlaceRoad_TruckStation(tile);
				break;

			case WID_ROT_BUILD_BRIDGE:
				PlaceRoad_Bridge(tile, this);
				break;

			case WID_ROT_BUILD_TUNNEL:
				Command<Commands::BuildTunnel>::Post(STR_ERROR_CAN_T_BUILD_TUNNEL_HERE, CommandCallback::BuildRoadTunnel,
						tile, TransportType::Road, _cur_roadtype);
				break;

			case WID_ROT_CONVERT_ROAD:
				VpStartPlaceSizing(tile, VPM_X_AND_Y, DDSP_CONVERT_ROAD);
				break;

			case WID_ROT_ROAD_LIGHTS: {
				const bool remove = _road_lights.contains(tile) || IsRoadLightTile(tile);
				Command<Commands::BuildRoadLights>::Post(remove ? STR_ERROR_CAN_T_REMOVE_ROAD_LIGHTS : STR_ERROR_CAN_T_BUILD_ROAD_LIGHTS,
						CommandCallback::PlaySound_CONSTRUCTION_OTHER, tile, remove);
				break;
			}

			case WID_ROT_RAMP:
				VpStartPlaceSizing(tile, VPM_X_AND_Y, DDSP_BUILD_RAMP);
				break;

			default: NOT_REACHED();
		}
	}

	/** Show the motorway outline from the first tile of a drag. */
	void StartMotorwayPreview(TileIndex tile, bool start_half)
	{
		if (!IsMotorwayRoadType(this->roadtype)) return;
		_place_road_end_half = start_half;
		UpdateMotorwayPreview(tile, tile);
	}

	void OnPlaceObjectAbort() override
	{
		ClearMotorwayPreview();
		ClearDragGhost();
		if (_game_mode != GameMode::Editor && (this->IsWidgetLowered(WID_ROT_BUS_STATION) || this->IsWidgetLowered(WID_ROT_TRUCK_STATION))) SetViewportCatchmentStation(nullptr, true);
		if (_game_mode != GameMode::Editor && this->IsWidgetLowered(WID_ROT_BUILD_WAYPOINT)) SetViewportCatchmentWaypoint(nullptr, true);

		this->RaiseButtons();
		this->SetWidgetDisabledState(WID_ROT_REMOVE, true);
		this->SetWidgetDirty(WID_ROT_REMOVE);

		if (RoadTypeIsRoad(this->roadtype)) {
			this->SetWidgetDisabledState(WID_ROT_ONE_WAY, true);
			this->SetWidgetDirty(WID_ROT_ONE_WAY);
		}

		CloseWindowById(WindowClass::BuildBusStation, TransportType::Road);
		CloseWindowById(WindowClass::BuildTruckStation, TransportType::Road);
		CloseWindowById(WindowClass::BuildDepot, TransportType::Road);
		CloseWindowById(WindowClass::BuildWaypoint, TransportType::Road);
		CloseWindowById(WindowClass::JoinStation, 0);
		CloseWindowByClass(WindowClass::BuildBridge);
		this->UpdateMotorwayRampHint();
	}

	/** Shows the corner ramps where the ramp tool points, or takes them off the map. */
	void HoverRamp(Point pt)
	{
		const std::optional<RampHover> hover = pt.x == -1 ? std::nullopt : RampHoverAt(TileVirtXY(pt.x, pt.y), RampRoadType(this->roadtype), _ctrl_pressed);
		if (!hover.has_value()) {
			ClearDragGhost();
			return;
		}
		SetDragGhost(*hover);
		MoveMeasurementNoteToCursor();
	}

	/** Shows the ramp a drag builds. One that is still on its first tile means the corner there. */
	void DragRamp(Point pt)
	{
		_thd.selend = pt.x == -1 ? pt : Point{static_cast<int>(pt.x & ~TILE_UNIT_MASK), static_cast<int>(pt.y & ~TILE_UNIT_MASK)};
		if (pt.x == -1) {
			ClearDragGhost();
			return;
		}
		const TileIndex start_tile = TileVirtXY(_thd.selstart.x, _thd.selstart.y);
		const TileIndex end_tile = TileVirtXY(pt.x, pt.y);
		if (start_tile == end_tile) {
			this->HoverRamp(pt);
			return;
		}
		SetDragGhost(RampDrag{start_tile, end_tile, RampRoadType(this->roadtype), _ctrl_pressed});
		MoveMeasurementNoteToCursor();
	}

	void OnPlaceDrag(ViewportPlaceMethod select_method, [[maybe_unused]] ViewportDragDropSelectionProcess select_proc, [[maybe_unused]] Point pt) override
	{
		if (select_proc == DDSP_BUILD_RAMP) {
			this->DragRamp(pt);
			return;
		}
		/* Here we update the end tile flags
		 * of the road placement actions.
		 * At first we reset the end halfroad
		 * bits and if needed we set them again. */
		switch (select_proc) {
			case DDSP_PLACE_ROAD_X_DIR:
				_place_road_end_half = pt.x & 8;
				break;

			case DDSP_PLACE_ROAD_Y_DIR:
				_place_road_end_half = pt.y & 8;
				break;

			case DDSP_PLACE_AUTOROAD:
				/* For autoroad we need to update the
				 * direction of the road */
				if (_thd.size.x > _thd.size.y || (_thd.size.x == _thd.size.y &&
						( (_tile_fract_coords.x < _tile_fract_coords.y && (_tile_fract_coords.x + _tile_fract_coords.y) < 16) ||
						(_tile_fract_coords.x > _tile_fract_coords.y && (_tile_fract_coords.x + _tile_fract_coords.y) > 16) ))) {
					/* Set dir = X */
					_place_road_dir = Axis::X;
					_place_road_end_half = pt.x & 8;
				} else {
					/* Set dir = Y */
					_place_road_dir = Axis::Y;
					_place_road_end_half = pt.y & 8;
				}

				break;

			case DDSP_BUILD_BUSSTOP:
			case DDSP_BUILD_TRUCKSTOP:
				if (IsYardPicked(_roadstop_gui.orientation)) pt = ClampYardDrag(pt, select_proc == DDSP_BUILD_BUSSTOP ? StationType::Bus : StationType::Truck);
				break;

			default:
				break;
		}

		VpSelectTilesWithMethod(pt.x, pt.y, select_method);

		if (select_proc == DDSP_PLACE_ROAD_RAILDIRS) {
			/* An X or Y drag ends on the half of the tile the cursor is in, as the old autoroad did. */
			const Track track = RoadDragTrack();
			if (track == TRACK_X) _place_road_end_half = pt.x & 8;
			if (track == TRACK_Y) _place_road_end_half = pt.y & 8;
		}
		this->UpdateRoadGhost(select_proc);
		this->UpdateMotorwayDrag(select_proc);
	}

	/** Shows the outline of the straight motorway the held drag of @p select_proc lays with its arrows, or none for a diagonal drag, whose ghost shows its way. */
	void UpdateMotorwayDrag(ViewportDragDropSelectionProcess select_proc)
	{
		if (!IsMotorwayRoadType(this->roadtype)) return;
		if (select_proc == DDSP_PLACE_ROAD_RAILDIRS) {
			const Track track = RoadDragTrack();
			if (IsHalfTileTrack(track)) {
				ClearMotorwayPreview();
				return;
			}
			_place_road_dir = track == TRACK_X ? Axis::X : Axis::Y;
		} else if (select_proc != DDSP_PLACE_ROAD_X_DIR && select_proc != DDSP_PLACE_ROAD_Y_DIR) {
			return;
		}
		UpdateMotorwayPreview(TileVirtXY(_thd.selstart.x, _thd.selstart.y), TileVirtXY(_thd.selend.x, _thd.selend.y));
	}

	/** Shows the road or tramway the held drag of @p select_proc will build, or none for a drag that builds neither. */
	void UpdateRoadGhost(ViewportDragDropSelectionProcess select_proc)
	{
		const bool lays_road = !_remove_button_clicked;
		const bool road_drag = select_proc == DDSP_PLACE_ROAD_RAILDIRS || select_proc == DDSP_PLACE_ROAD_X_DIR || select_proc == DDSP_PLACE_ROAD_Y_DIR || select_proc == DDSP_PLACE_AUTOROAD;
		if (!lays_road || !road_drag) {
			ClearDragGhost();
			return;
		}
		const TileIndex start_tile = TileVirtXY(_thd.selstart.x, _thd.selstart.y);
		const TileIndex end_tile = TileVirtXY(_thd.selend.x, _thd.selend.y);
		const Track track = RoadDragTrack();
		if (select_proc == DDSP_PLACE_ROAD_RAILDIRS && IsHalfTileTrack(track)) {
			SetDragGhost(DiagonalRoadDrag(start_tile, end_tile, track));
			return;
		}
		/* A rail style drag along X or Y lays a straight, as on mouse up. */
		if (select_proc == DDSP_PLACE_ROAD_RAILDIRS) _place_road_dir = track == TRACK_X ? Axis::X : Axis::Y;
		SetDragGhost(StraightRoadDrag(start_tile, end_tile));
	}

	Point OnInitialPosition(int16_t sm_width, [[maybe_unused]] int16_t sm_height, [[maybe_unused]] int window_number) override
	{
		return AlignInitialConstructionToolbar(sm_width);
	}

	void OnPlaceMouseUp([[maybe_unused]] ViewportPlaceMethod select_method, ViewportDragDropSelectionProcess select_proc, [[maybe_unused]] Point pt, TileIndex start_tile, TileIndex end_tile) override
	{
		ClearMotorwayPreview();
		const std::optional<RampBuild> ramp_build = DragGhostBuild();
		ClearDragGhost();
		if (pt.x != -1) {
			switch (select_proc) {
				default: NOT_REACHED();
				case DDSP_BUILD_BRIDGE:
					if (!_settings_client.gui.persistent_buildingtools) ResetObjectToPlace();
					ShowBuildBridgeWindow(start_tile, end_tile, TransportType::Road, _cur_roadtype);
					break;

				case DDSP_DEMOLISH_AREA:
					GUIPlaceProcDragXY(select_proc, start_tile, end_tile);
					break;

				case DDSP_PLACE_ROAD_RAILDIRS: {
					const Track track = RoadDragTrack();
					if (IsHalfTileTrack(track)) {
						const RoadTypeInfo *rti = GetRoadTypeInfo(this->roadtype);
						const RoadGhostDrag drag = DiagonalRoadDrag(start_tile, end_tile, track);
						Command<Commands::BuildDiagonalRoad>::Post(_remove_button_clicked ? rti->strings.err_remove_road : rti->strings.err_build_road, CommandCallback::PlaySound_CONSTRUCTION_OTHER,
								drag.end, drag.start, drag.roadtype, drag.track, _remove_button_clicked, drag.one_way, drag.back);
						break;
					}
					_place_road_dir = track == TRACK_X ? Axis::X : Axis::Y;
					[[fallthrough]];
				}

				case DDSP_PLACE_ROAD_X_DIR:
				case DDSP_PLACE_ROAD_Y_DIR:
				case DDSP_PLACE_AUTOROAD: {
					const RoadGhostDrag drag = StraightRoadDrag(start_tile, end_tile);
					const bool start_half = drag.start_half;

					if (IsMotorwayRoadType(this->roadtype)) {
						Command<Commands::BuildMotorway>::Post(_remove_button_clicked ? STR_ERROR_CAN_T_REMOVE_MOTORWAY : STR_ERROR_CAN_T_BUILD_MOTORWAY, CommandCallback::PlaySound_CONSTRUCTION_OTHER,
								drag.end, drag.start, drag.roadtype, drag.flow, _remove_button_clicked);
					} else if (_remove_button_clicked) {
						Command<Commands::RemoveRoadLong>::Post(GetRoadTypeInfo(this->roadtype)->strings.err_remove_road, CommandCallback::PlaySound_CONSTRUCTION_OTHER,
								end_tile, start_tile, _cur_roadtype, _place_road_dir, start_half, _place_road_end_half);
					} else {
						Command<Commands::BuildRoadLong>::Post(GetRoadTypeInfo(this->roadtype)->strings.err_build_road, CommandCallback::PlaySound_CONSTRUCTION_OTHER,
								drag.end, drag.start, drag.roadtype, _place_road_dir, drag.one_way ? DisallowedRoadDirection::Northbound : DisallowedRoadDirections{}, drag.start_half, drag.end_half, false, drag.bridge_type);
					}
					break;
				}

				case DDSP_BUILD_ROAD_WAYPOINT:
				case DDSP_REMOVE_ROAD_WAYPOINT:
					if (this->IsWidgetLowered(WID_ROT_BUILD_WAYPOINT)) {
						if (_remove_button_clicked) {
							Command<Commands::RemoveFromRoadWaypoint>::Post(STR_ERROR_CAN_T_REMOVE_ROAD_WAYPOINT, CommandCallback::PlaySound_CONSTRUCTION_OTHER, end_tile, start_tile);
						} else {
							TileArea ta(start_tile, end_tile);
							Axis axis = select_method == VPM_X_LIMITED ? Axis::X : Axis::Y;
							bool adjacent = _ctrl_pressed;

							auto proc = [=](bool test, StationID to_join) -> bool {
								if (test) {
									return Command<Commands::BuildRoadWaypoint>::Do(CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildRoadWaypoint>()), ta.tile, axis, ta.w, ta.h, _waypoint_gui.sel_class, _waypoint_gui.sel_type, StationID::Invalid(), adjacent).Succeeded();
								} else {
									return Command<Commands::BuildRoadWaypoint>::Post(STR_ERROR_CAN_T_BUILD_ROAD_WAYPOINT, CommandCallback::PlaySound_CONSTRUCTION_OTHER, ta.tile, axis, ta.w, ta.h, _waypoint_gui.sel_class, _waypoint_gui.sel_type, to_join, adjacent);
								}
							};

							ShowSelectRoadWaypointIfNeeded(ta, proc);
						}
					}
					break;

				case DDSP_BUILD_BUSSTOP:
				case DDSP_REMOVE_BUSSTOP:
					if (this->IsWidgetLowered(WID_ROT_BUS_STATION) && GetIfClassHasNewStopsByType(RoadStopClass::Get(_roadstop_gui.sel_class), RoadStopType::Bus, _cur_roadtype)) {
						if (_remove_button_clicked) {
							TileArea ta(start_tile, end_tile);
							StringID str = GetRoadTypeInfo(this->roadtype)->strings.err_remove_station[RoadStopType::Bus];
							Command<Commands::RemoveRoadStop>::Post(str, CommandCallback::PlaySound_CONSTRUCTION_OTHER, ta.tile, ta.w, ta.h, RoadStopType::Bus, _ctrl_pressed);
						} else {
							StringID str = GetRoadTypeInfo(this->roadtype)->strings.err_build_station[RoadStopType::Bus];
							PlaceRoadStop(start_tile, end_tile, RoadStopType::Bus, _ctrl_pressed, _cur_roadtype, str);
						}
					}
					break;

				case DDSP_BUILD_TRUCKSTOP:
				case DDSP_REMOVE_TRUCKSTOP:
					if (this->IsWidgetLowered(WID_ROT_TRUCK_STATION) && GetIfClassHasNewStopsByType(RoadStopClass::Get(_roadstop_gui.sel_class), RoadStopType::Truck, _cur_roadtype)) {
						if (_remove_button_clicked) {
							TileArea ta(start_tile, end_tile);
							StringID str = GetRoadTypeInfo(this->roadtype)->strings.err_remove_station[RoadStopType::Truck];
							Command<Commands::RemoveRoadStop>::Post(str, CommandCallback::PlaySound_CONSTRUCTION_OTHER, ta.tile, ta.w, ta.h, RoadStopType::Truck, _ctrl_pressed);
						} else {
							StringID str = GetRoadTypeInfo(this->roadtype)->strings.err_build_station[RoadStopType::Truck];
							PlaceRoadStop(start_tile, end_tile, RoadStopType::Truck, _ctrl_pressed, _cur_roadtype, str);
						}
					}
					break;

				case DDSP_BUILD_RAMP:
					PostRampBuild(ramp_build);
					break;

				case DDSP_CONVERT_ROAD:
					Command<Commands::ConvertRoad>::Post(GetRoadTypeInfo(this->roadtype)->strings.err_convert_road, CommandCallback::PlaySound_CONSTRUCTION_OTHER, end_tile, start_tile, _cur_roadtype, _ctrl_pressed);
					break;
			}
		}
	}

	void OnPlacePresize([[maybe_unused]] Point pt, TileIndex tile) override
	{
		Command<Commands::BuildTunnel>::Do(DoCommandFlag::Auto, tile, TransportType::Road, _cur_roadtype);
		VpSetPresizeRange(tile, _build_tunnel_endtile == INVALID_TILE ? tile : _build_tunnel_endtile);
	}

	EventState OnCTRLStateChange() override
	{
		if (!RoadToolbar_CtrlChanged(this)) return EventState::NotHandled;
		this->UpdateMotorwayRampHint();
		return EventState::Handled;
	}

	void OnRealtimeTick(uint delta_ms) override
	{
		if (_game_mode == GameMode::Normal && this->IsWidgetLowered(WID_ROT_BUILD_WAYPOINT)) CheckRedrawRoadWaypointCoverage(this);
		if (this->HoldsRampTool() && _special_mouse_mode != SpecialMouseMode::Sizing) this->HoverRamp(GetTileBelowCursor());
	}

	/**
	 * Handler for global hotkeys of the BuildRoadToolbarWindow.
	 * @param hotkey Hotkey
	 * @param last_build Last build road type
	 * @param rtt The road/tram type.
	 * @return EventState::Handled if hotkey was accepted.
	 */
	static EventState RoadTramToolbarGlobalHotkeys(int hotkey, RoadType last_build, RoadTramType rtt)
	{
		Window *w = CreateRoadTramToolbarForRoadType(last_build, rtt);

		if (w == nullptr) return EventState::NotHandled;
		return w->OnHotkey(hotkey);
	}

	static EventState RoadToolbarGlobalHotkeys(int hotkey)
	{
		extern RoadType _last_built_roadtype;
		return RoadTramToolbarGlobalHotkeys(hotkey, _last_built_roadtype, RoadTramType::Road);
	}

	static EventState TramToolbarGlobalHotkeys(int hotkey)
	{
		extern RoadType _last_built_tramtype;
		return RoadTramToolbarGlobalHotkeys(hotkey, _last_built_tramtype, RoadTramType::Tram);
	}

	static inline HotkeyList road_hotkeys{"roadtoolbar", {
		Hotkey('1', "build_ns", WID_ROT_ROAD_NS),
		Hotkey('2', "build_x", WID_ROT_ROAD_X),
		Hotkey('3', "build_ew", WID_ROT_ROAD_EW),
		Hotkey('4', "build_y", WID_ROT_ROAD_Y),
		Hotkey('5', "autoroad", WID_ROT_AUTOROAD),
		Hotkey('6', "demolish", WID_ROT_DEMOLISH),
		Hotkey('7', "depot", WID_ROT_DEPOT),
		Hotkey('8', "waypoint", WID_ROT_BUILD_WAYPOINT),
		Hotkey('9', "bus_station", WID_ROT_BUS_STATION),
		Hotkey('0', "truck_station", WID_ROT_TRUCK_STATION),
		Hotkey('O', "oneway", WID_ROT_ONE_WAY),
		Hotkey('B', "bridge", WID_ROT_BUILD_BRIDGE),
		Hotkey('T', "tunnel", WID_ROT_BUILD_TUNNEL),
		Hotkey('R', "remove", WID_ROT_REMOVE),
		Hotkey('C', "convert", WID_ROT_CONVERT_ROAD),
		Hotkey('L', "lights", WID_ROT_ROAD_LIGHTS),
		Hotkey('J', "ramp", WID_ROT_RAMP),
		Hotkey(WKC_L_BRACKET, "prev_roadtype", to_underlying(SpecialListHotkeys::PreviousItem)),
		Hotkey(WKC_R_BRACKET, "next_roadtype", to_underlying(SpecialListHotkeys::NextItem)),
		Hotkey(WKC_L_BRACKET | WKC_CTRL, "first_roadtype", to_underlying(SpecialListHotkeys::FirstItem)),
		Hotkey(WKC_R_BRACKET | WKC_CTRL, "last_roadtype", to_underlying(SpecialListHotkeys::LastItem)),
	}, RoadToolbarGlobalHotkeys};

	static inline HotkeyList tram_hotkeys{"tramtoolbar", {
		Hotkey('2', "build_x", WID_ROT_ROAD_X),
		Hotkey('4', "build_y", WID_ROT_ROAD_Y),
		Hotkey('5', "autoroad", WID_ROT_AUTOROAD),
		Hotkey('6', "demolish", WID_ROT_DEMOLISH),
		Hotkey('7', "depot", WID_ROT_DEPOT),
		Hotkey('8', "waypoint", WID_ROT_BUILD_WAYPOINT),
		Hotkey('9', "bus_station", WID_ROT_BUS_STATION),
		Hotkey('0', "truck_station", WID_ROT_TRUCK_STATION),
		Hotkey('B', "bridge", WID_ROT_BUILD_BRIDGE),
		Hotkey('T', "tunnel", WID_ROT_BUILD_TUNNEL),
		Hotkey('R', "remove", WID_ROT_REMOVE),
		Hotkey('C', "convert", WID_ROT_CONVERT_ROAD),
		Hotkey('L', "lights", WID_ROT_ROAD_LIGHTS),
		Hotkey(WKC_L_BRACKET, "prev_tramtype", to_underlying(SpecialListHotkeys::PreviousItem)),
		Hotkey(WKC_R_BRACKET, "next_tramtype", to_underlying(SpecialListHotkeys::NextItem)),
		Hotkey(WKC_L_BRACKET | WKC_CTRL, "first_tramtype", to_underlying(SpecialListHotkeys::FirstItem)),
		Hotkey(WKC_R_BRACKET | WKC_CTRL, "last_tramtype", to_underlying(SpecialListHotkeys::LastItem)),
	}, TramToolbarGlobalHotkeys};
};

Window *CreateRoadTramToolbarForRoadType(RoadType roadtype, RoadTramType rtt)
{
	Window *w = nullptr;
	switch (_game_mode) {
		case GameMode::Normal:
			w = ShowBuildRoadToolbar(roadtype);
			break;

		case GameMode::Editor:
			if (!GetRoadTypes(true).Any(GetMaskForRoadTramType(rtt))) return nullptr;
			w = ShowBuildRoadScenToolbar(roadtype);
			break;

		default:
			break;
	}
	return w;
}

static constexpr std::initializer_list<NWidgetPart> _nested_build_road_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::DarkGreen),
		NWidget(WWT_CAPTION, Colours::DarkGreen, WID_ROT_CAPTION), SetTextStyle(TextColour::White),
		NWidget(WWT_STICKYBOX, Colours::DarkGreen),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_ROAD_NS),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_ROAD_NS, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_ROAD_SECTION),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_ROAD_X),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_ROAD_X_DIR, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_ROAD_SECTION),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_ROAD_EW),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_ROAD_EW, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_ROAD_SECTION),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_ROAD_Y),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_ROAD_Y_DIR, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_ROAD_SECTION),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_AUTOROAD),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_AUTOROAD, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_AUTOROAD),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_DEMOLISH),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_DYNAMITE, STR_TOOLTIP_DEMOLISH_BUILDINGS_ETC),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_DEPOT),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_ROAD_DEPOT, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_ROAD_VEHICLE_DEPOT),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_BUILD_WAYPOINT),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_WAYPOINT, STR_ROAD_TOOLBAR_TOOLTIP_CONVERT_ROAD_TO_WAYPOINT),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_BUS_STATION),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_BUS_STATION, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_BUS_STATION),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_TRUCK_STATION),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_TRUCK_BAY, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_TRUCK_LOADING_BAY),

		NWidget(WWT_PANEL, Colours::DarkGreen), SetFill(1, 1), EndContainer(),

		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_ONE_WAY),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_ROAD_ONE_WAY, STR_ROAD_TOOLBAR_TOOLTIP_TOGGLE_ONE_WAY_ROAD),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_ROAD_LIGHTS),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_ROAD_LIGHTS, STR_ROAD_TOOLBAR_TOOLTIP_ROAD_LIGHTS),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_RAMP),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_MOTORWAY_RAMP, STR_ROAD_TOOLBAR_TOOLTIP_RAMP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_BUILD_BRIDGE),
						SetFill(0, 1), SetToolbarMinimalSize(2), SetSpriteTip(SPR_IMG_BRIDGE, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_ROAD_BRIDGE),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_BUILD_TUNNEL),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_ROAD_TUNNEL, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_ROAD_TUNNEL),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_REMOVE),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_REMOVE, STR_ROAD_TOOLBAR_TOOLTIP_TOGGLE_BUILD_REMOVE_FOR_ROAD),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_CONVERT_ROAD),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_CONVERT_ROAD, STR_ROAD_TOOLBAR_TOOLTIP_CONVERT_ROAD),
	EndContainer(),
};

static WindowDesc _build_road_desc(__FILE__, __LINE__,
	WindowPosition::Manual, "toolbar_road", 0, 0,
	WindowClass::BuildToolbar, WindowClass::None,
	WindowDefaultFlag::Construction,
	_nested_build_road_widgets,
	&BuildRoadToolbarWindow::road_hotkeys
);

static constexpr std::initializer_list<NWidgetPart> _nested_build_tramway_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::DarkGreen),
		NWidget(WWT_CAPTION, Colours::DarkGreen, WID_ROT_CAPTION), SetTextStyle(TextColour::White),
		NWidget(WWT_STICKYBOX, Colours::DarkGreen),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_ROAD_X),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_TRAMWAY_X_DIR, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_TRAMWAY_SECTION),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_ROAD_Y),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_TRAMWAY_Y_DIR, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_TRAMWAY_SECTION),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_AUTOROAD),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_AUTOTRAM, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_AUTOTRAM),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_DEMOLISH),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_DYNAMITE, STR_TOOLTIP_DEMOLISH_BUILDINGS_ETC),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_DEPOT),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_ROAD_DEPOT, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_TRAM_VEHICLE_DEPOT),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_BUILD_WAYPOINT),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_WAYPOINT, STR_ROAD_TOOLBAR_TOOLTIP_CONVERT_TRAM_TO_WAYPOINT),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_BUS_STATION),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_BUS_STATION, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_PASSENGER_TRAM_STATION),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_TRUCK_STATION),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_TRUCK_BAY, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_CARGO_TRAM_STATION),

		NWidget(WWT_PANEL, Colours::DarkGreen), SetFill(1, 1), EndContainer(),

		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_ROAD_LIGHTS),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_ROAD_LIGHTS, STR_ROAD_TOOLBAR_TOOLTIP_ROAD_LIGHTS),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_BUILD_BRIDGE),
						SetFill(0, 1), SetToolbarMinimalSize(2), SetSpriteTip(SPR_IMG_BRIDGE, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_TRAMWAY_BRIDGE),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_BUILD_TUNNEL),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_ROAD_TUNNEL, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_TRAMWAY_TUNNEL),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_REMOVE),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_REMOVE, STR_ROAD_TOOLBAR_TOOLTIP_TOGGLE_BUILD_REMOVE_FOR_TRAMWAYS),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_CONVERT_ROAD),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_CONVERT_ROAD, STR_ROAD_TOOLBAR_TOOLTIP_CONVERT_TRAM),
	EndContainer(),
};

static WindowDesc _build_tramway_desc(__FILE__, __LINE__,
	WindowPosition::Manual, "toolbar_tramway", 0, 0,
	WindowClass::BuildToolbar, WindowClass::None,
	WindowDefaultFlag::Construction,
	_nested_build_tramway_widgets,
	&BuildRoadToolbarWindow::tram_hotkeys
);

/**
 * Open the build road toolbar window
 *
 * If the terraform toolbar is linked to the toolbar, that window is also opened.
 *
 * @param roadtype The road type for the toolbar.
 * @return newly opened road toolbar, or nullptr if the toolbar could not be opened.
 */
Window *ShowBuildRoadToolbar(RoadType roadtype)
{
	if (!Company::IsValidID(_local_company)) return nullptr;
	if (!ValParamRoadType(roadtype)) return nullptr;

	if (GetRoadTramType(roadtype) == GetRoadTramType(_cur_roadtype)) {
		Window *w = BringWindowToFrontById(WindowClass::BuildToolbar, TransportType::Road);

		if (w != nullptr) {
			_cur_roadtype = roadtype;
			w->OnInvalidateData();
			return w;
		}
	}

	_cur_roadtype = roadtype;
	CloseWindowByClass(WindowClass::BuildToolbar);
	return AllocateWindowDescFront<BuildRoadToolbarWindow>(RoadTypeIsRoad(_cur_roadtype) ? _build_road_desc : _build_tramway_desc, TransportType::Road);
}

static constexpr std::initializer_list<NWidgetPart> _nested_build_road_scen_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::DarkGreen),
		NWidget(WWT_CAPTION, Colours::DarkGreen, WID_ROT_CAPTION), SetTextStyle(TextColour::White),
		NWidget(WWT_STICKYBOX, Colours::DarkGreen),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_ROAD_NS),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_ROAD_NS, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_ROAD_SECTION),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_ROAD_X),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_ROAD_X_DIR, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_ROAD_SECTION),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_ROAD_EW),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_ROAD_EW, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_ROAD_SECTION),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_ROAD_Y),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_ROAD_Y_DIR, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_ROAD_SECTION),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_AUTOROAD),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_AUTOROAD, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_AUTOROAD),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_DEMOLISH),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_DYNAMITE, STR_TOOLTIP_DEMOLISH_BUILDINGS_ETC),

		NWidget(WWT_PANEL, Colours::DarkGreen), SetFill(1, 1), EndContainer(),

		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_ONE_WAY),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_ROAD_ONE_WAY, STR_ROAD_TOOLBAR_TOOLTIP_TOGGLE_ONE_WAY_ROAD),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_BUILD_BRIDGE),
						SetFill(0, 1), SetToolbarMinimalSize(2), SetSpriteTip(SPR_IMG_BRIDGE, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_ROAD_BRIDGE),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_BUILD_TUNNEL),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_ROAD_TUNNEL, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_ROAD_TUNNEL),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_REMOVE),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_REMOVE, STR_ROAD_TOOLBAR_TOOLTIP_TOGGLE_BUILD_REMOVE_FOR_ROAD),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_CONVERT_ROAD),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_CONVERT_ROAD, STR_ROAD_TOOLBAR_TOOLTIP_CONVERT_ROAD),
	EndContainer(),
};

static WindowDesc _build_road_scen_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "toolbar_road_scen", 0, 0,
	WindowClass::ScenarioBuildToolbar, WindowClass::None,
	WindowDefaultFlag::Construction,
	_nested_build_road_scen_widgets,
	&BuildRoadToolbarWindow::road_hotkeys
);

static constexpr std::initializer_list<NWidgetPart> _nested_build_tramway_scen_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::DarkGreen),
		NWidget(WWT_CAPTION, Colours::DarkGreen, WID_ROT_CAPTION), SetTextStyle(TextColour::White),
		NWidget(WWT_STICKYBOX, Colours::DarkGreen),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_ROAD_X),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_TRAMWAY_X_DIR, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_TRAMWAY_SECTION),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_ROAD_Y),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_TRAMWAY_Y_DIR, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_TRAMWAY_SECTION),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_AUTOROAD),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_AUTOTRAM, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_AUTOTRAM),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_DEMOLISH),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_DYNAMITE, STR_TOOLTIP_DEMOLISH_BUILDINGS_ETC),

		NWidget(WWT_PANEL, Colours::DarkGreen), SetFill(1, 1), EndContainer(),

		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_BUILD_BRIDGE),
						SetFill(0, 1), SetToolbarMinimalSize(2), SetSpriteTip(SPR_IMG_BRIDGE, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_TRAMWAY_BRIDGE),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_BUILD_TUNNEL),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_ROAD_TUNNEL, STR_ROAD_TOOLBAR_TOOLTIP_BUILD_TRAMWAY_TUNNEL),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_REMOVE),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_REMOVE, STR_ROAD_TOOLBAR_TOOLTIP_TOGGLE_BUILD_REMOVE_FOR_TRAMWAYS),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_ROT_CONVERT_ROAD),
						SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_CONVERT_ROAD, STR_ROAD_TOOLBAR_TOOLTIP_CONVERT_TRAM),
	EndContainer(),
};

static WindowDesc _build_tramway_scen_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "toolbar_tram_scen", 0, 0,
	WindowClass::ScenarioBuildToolbar, WindowClass::None,
	WindowDefaultFlag::Construction,
	_nested_build_tramway_scen_widgets,
	&BuildRoadToolbarWindow::tram_hotkeys
);

/**
 * Show the road building toolbar in the scenario editor.
 * @param roadtype The road type for the toolbar.
 * @return The just opened toolbar, or \c nullptr if the toolbar was already open.
 */
Window *ShowBuildRoadScenToolbar(RoadType roadtype)
{
	CloseWindowById(WindowClass::ScenarioBuildToolbar, TransportType::Road);
	_cur_roadtype = roadtype;

	return AllocateWindowDescFront<BuildRoadToolbarWindow>(RoadTypeIsRoad(_cur_roadtype) ? _build_road_scen_desc : _build_tramway_scen_desc, TransportType::Road);
}

struct BuildRoadDepotWindow : public PickerWindowBase {
	BuildRoadDepotWindow(WindowDesc &desc, Window *parent) : PickerWindowBase(desc, parent)
	{
		this->CreateNestedTree();

		this->LowerWidget(WID_BROD_DEPOT_NE + _road_depot_orientation);
		if (RoadTypeIsTram(_cur_roadtype)) {
			this->GetWidget<NWidgetCore>(WID_BROD_CAPTION)->SetString(STR_BUILD_DEPOT_TRAM_ORIENTATION_CAPTION);
			for (WidgetID i = WID_BROD_DEPOT_NE; i <= WID_BROD_DEPOT_NW; i++) {
				this->GetWidget<NWidgetCore>(i)->SetToolTip(STR_BUILD_DEPOT_TRAM_ORIENTATION_SELECT_TOOLTIP);
			}
		}

		this->FinishInitNested(TransportType::Road);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (!IsInsideMM(widget, WID_BROD_DEPOT_NE, WID_BROD_DEPOT_NW + 1)) return;

		size.width  = ScaleGUITrad(64) + WidgetDimensions::scaled.fullbevel.Horizontal();
		size.height = ScaleGUITrad(48) + WidgetDimensions::scaled.fullbevel.Vertical();
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (!IsInsideMM(widget, WID_BROD_DEPOT_NE, WID_BROD_DEPOT_NW + 1)) return;

		DrawPixelInfo tmp_dpi;
		Rect ir = r.Shrink(WidgetDimensions::scaled.bevel);
		if (FillDrawPixelInfo(&tmp_dpi, ir)) {
			AutoRestoreBackup dpi_backup(_cur_dpi, &tmp_dpi);
			int x = (ir.Width()  - ScaleSpriteTrad(64)) / 2 + ScaleSpriteTrad(31);
			int y = (ir.Height() + ScaleSpriteTrad(48)) / 2 - ScaleSpriteTrad(31);
			DrawRoadDepotSprite(x, y, static_cast<DiagDirection>(widget - WID_BROD_DEPOT_NE + to_underlying(DiagDirection::NE)), _cur_roadtype);
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_BROD_DEPOT_NW:
			case WID_BROD_DEPOT_NE:
			case WID_BROD_DEPOT_SW:
			case WID_BROD_DEPOT_SE:
				this->RaiseWidget(WID_BROD_DEPOT_NE + _road_depot_orientation);
				_road_depot_orientation = (DiagDirection)(widget - WID_BROD_DEPOT_NE);
				this->LowerWidget(WID_BROD_DEPOT_NE + _road_depot_orientation);
				SndClickBeep();
				this->SetDirty();
				break;

			default:
				break;
		}
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_build_road_depot_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::DarkGreen),
		NWidget(WWT_CAPTION, Colours::DarkGreen, WID_BROD_CAPTION), SetStringTip(STR_BUILD_DEPOT_ROAD_ORIENTATION_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::DarkGreen),
		NWidget(NWID_HORIZONTAL_LTR), SetPIP(0, WidgetDimensions::unscaled.hsep_normal, 0), SetPIPRatio(1, 0, 1), SetPadding(WidgetDimensions::unscaled.picker),
			NWidget(NWID_VERTICAL), SetPIP(0, WidgetDimensions::unscaled.vsep_normal, 0),
				NWidget(WWT_TEXTBTN, Colours::Grey, WID_BROD_DEPOT_NW), SetFill(0, 0), SetToolTip(STR_BUILD_DEPOT_ROAD_ORIENTATION_SELECT_TOOLTIP),
				NWidget(WWT_TEXTBTN, Colours::Grey, WID_BROD_DEPOT_SW), SetFill(0, 0), SetToolTip(STR_BUILD_DEPOT_ROAD_ORIENTATION_SELECT_TOOLTIP),
			EndContainer(),
			NWidget(NWID_VERTICAL), SetPIP(0, WidgetDimensions::unscaled.vsep_normal, 0),
				NWidget(WWT_TEXTBTN, Colours::Grey, WID_BROD_DEPOT_NE), SetFill(0, 0), SetToolTip(STR_BUILD_DEPOT_ROAD_ORIENTATION_SELECT_TOOLTIP),
				NWidget(WWT_TEXTBTN, Colours::Grey, WID_BROD_DEPOT_SE), SetFill(0, 0), SetToolTip(STR_BUILD_DEPOT_ROAD_ORIENTATION_SELECT_TOOLTIP),
			EndContainer(),
		EndContainer(),
		NWidget(NWID_SPACER), SetMinimalSize(0, 3),
	EndContainer(),
};

/** Window definition for the build road depot window. */
static WindowDesc _build_road_depot_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, nullptr, 0, 0,
	WindowClass::BuildDepot, WindowClass::BuildToolbar,
	WindowDefaultFlag::Construction,
	_nested_build_road_depot_widgets
);

static void ShowRoadDepotPicker(Window *parent)
{
	new BuildRoadDepotWindow(_build_road_depot_desc, parent);
}

template <RoadStopType roadstoptype>
class RoadStopPickerCallbacks : public PickerCallbacksNewGRFClass<RoadStopClass> {
public:
	RoadStopPickerCallbacks(const std::string &ini_group) : PickerCallbacksNewGRFClass<RoadStopClass>(ini_group) {}

	GrfSpecFeature GetFeature() const override { return GrfSpecFeature::RoadStops; }

	StringID GetClassTooltip() const override;
	StringID GetTypeTooltip() const override;
	StringID GetRandomTooltip() const override;
	StringID GetCollectionTooltip() const override;

	bool IsActive() const override
	{
		for (const auto &cls : RoadStopClass::Classes()) {
			if (IsWaypointClass(cls)) continue;
			for (const auto *spec : cls.Specs()) {
				if (spec == nullptr) continue;
				if (roadstoptype == RoadStopType::Truck && spec->stop_type != ROADSTOPTYPE_FREIGHT && spec->stop_type != ROADSTOPTYPE_ALL) continue;
				if (roadstoptype == RoadStopType::Bus && spec->stop_type != ROADSTOPTYPE_PASSENGER && spec->stop_type != ROADSTOPTYPE_ALL) continue;
				return true;
			}
		}
		return false;
	}

	static bool IsClassChoice(const RoadStopClass &cls)
	{
		return !IsWaypointClass(cls) && GetIfClassHasNewStopsByType(&cls, roadstoptype, _cur_roadtype);
	}

	bool HasClassChoice() const override
	{
		return std::ranges::count_if(RoadStopClass::Classes(), IsClassChoice);
	}

	int GetSelectedClass() const override { return _roadstop_gui.sel_class.base(); }
	void SetSelectedClass(int id) const override { _roadstop_gui.sel_class = this->GetClassIndex(id); }

	StringID GetClassName(int id) const override
	{
		const auto *rsc = this->GetClass(id);
		if (!IsClassChoice(*rsc)) return INVALID_STRING_ID;
		return rsc->name;
	}

	int GetSelectedType() const override { return _roadstop_gui.sel_type; }
	void SetSelectedType(int id) const override { _roadstop_gui.sel_type = id; }

	StringID GetTypeName(int cls_id, int id) const override
	{
		const auto *spec = this->GetSpec(cls_id, id);
		if (!IsRoadStopEverAvailable(spec, roadstoptype == RoadStopType::Bus ? StationType::Bus : StationType::Truck)) return INVALID_STRING_ID;
		return (spec == nullptr) ? STR_STATION_CLASS_DFLT_ROADSTOP : spec->name;
	}

	std::span<const BadgeID> GetTypeBadges(int cls_id, int id) const override
	{
		const auto *spec = this->GetSpec(cls_id, id);
		if (!IsRoadStopEverAvailable(spec, roadstoptype == RoadStopType::Bus ? StationType::Bus : StationType::Truck)) return {};
		if (spec == nullptr) return {};
		return spec->badges;
	}

	bool IsTypeAvailable(int cls_id, int id) const override
	{
		const auto *spec = this->GetSpec(cls_id, id);
		return IsRoadStopAvailable(spec, roadstoptype == RoadStopType::Bus ? StationType::Bus : StationType::Truck);
	}

	void DrawType(int x, int y, int cls_id, int id) const override
	{
		const auto *spec = this->GetSpec(cls_id, id);
		const StationType station_type = roadstoptype == RoadStopType::Bus ? StationType::Bus : StationType::Truck;
		if (spec == nullptr && _roadstop_gui.orientation < DiagDirection::End) {
			DrawYardPicture(x, y, station_type, _cur_roadtype, _roadstop_gui.orientation);
		} else if (spec == nullptr && RoadTypeIsRoad(_cur_roadtype)) {
			const Axis axis = to_underlying(_roadstop_gui.orientation) == RSV_DRIVE_THROUGH_X ? Axis::X : Axis::Y;
			DrawLayByPicture(x, y, roadstoptype, _cur_roadtype, axis);
		} else if (spec == nullptr) {
			StationPickerDrawSprite(x, y, station_type, INVALID_RAILTYPE, _cur_roadtype, to_underlying(_roadstop_gui.orientation));
		} else {
			DiagDirection orientation = _roadstop_gui.orientation;
			if (orientation < DiagDirection::End && spec->flags.Test(RoadStopSpecFlag::DriveThroughOnly)) orientation = DiagDirection::End;
			DrawRoadStopTile(x, y, _cur_roadtype, spec, roadstoptype == RoadStopType::Bus ? StationType::Bus : StationType::Truck, to_underlying(orientation));
		}
	}

	void SetSelectedCollection([[maybe_unused]] const btree::btree_set<PickerItem> &items) const override { return; }

	void FillUsedItems(btree::btree_set<PickerItem> &items) override
	{
		for (const Station *st : Station::Iterate()) {
			if (st->owner != _local_company) continue;
			if (roadstoptype == RoadStopType::Truck && !st->facilities.Test(StationFacility::TruckStop)) continue;
			if (roadstoptype == RoadStopType::Bus && !st->facilities.Test(StationFacility::BusStop)) continue;
			items.insert({GrfID{}, 0, ROADSTOP_CLASS_DFLT.base(), 0}); // We would need to scan the map to find out if default is used.
			for (const auto &sm : st->roadstop_speclist) {
				if (sm.spec == nullptr) continue;
				if (roadstoptype == RoadStopType::Truck && sm.spec->stop_type != ROADSTOPTYPE_FREIGHT && sm.spec->stop_type != ROADSTOPTYPE_ALL) continue;
				if (roadstoptype == RoadStopType::Bus && sm.spec->stop_type != ROADSTOPTYPE_PASSENGER && sm.spec->stop_type != ROADSTOPTYPE_ALL) continue;
				items.insert({sm.grfid, sm.localidx, sm.spec->class_index.base(), sm.spec->index});
			}
		}
	}
};

template <> StringID RoadStopPickerCallbacks<RoadStopType::Bus>::GetClassTooltip() const { return STR_PICKER_ROADSTOP_BUS_CLASS_TOOLTIP; }
template <> StringID RoadStopPickerCallbacks<RoadStopType::Bus>::GetTypeTooltip() const { return STR_PICKER_ROADSTOP_BUS_TYPE_TOOLTIP; }
template <> StringID RoadStopPickerCallbacks<RoadStopType::Bus>::GetRandomTooltip() const { return STR_PICKER_ROADSTOP_BUS_RANDOM_TOOLTIP; }
template <> StringID RoadStopPickerCallbacks<RoadStopType::Bus>::GetCollectionTooltip() const { return STR_PICKER_ROADSTOP_BUS_COLLECTION_TOOLTIP; }

template <> StringID RoadStopPickerCallbacks<RoadStopType::Truck>::GetClassTooltip() const { return STR_PICKER_ROADSTOP_TRUCK_CLASS_TOOLTIP; }
template <> StringID RoadStopPickerCallbacks<RoadStopType::Truck>::GetTypeTooltip() const { return STR_PICKER_ROADSTOP_TRUCK_TYPE_TOOLTIP; }
template <> StringID RoadStopPickerCallbacks<RoadStopType::Truck>::GetRandomTooltip() const { return STR_PICKER_ROADSTOP_TRUCK_RANDOM_TOOLTIP; }
template <> StringID RoadStopPickerCallbacks<RoadStopType::Truck>::GetCollectionTooltip() const { return STR_PICKER_ROADSTOP_TRUCK_COLLECTION_TOOLTIP; }

static RoadStopPickerCallbacks<RoadStopType::Bus> _bus_callback_instance("fav_passenger_roadstops");
static RoadStopPickerCallbacks<RoadStopType::Truck> _truck_callback_instance("fav_freight_roadstops");

static PickerCallbacks &GetRoadStopPickerCallbacks(RoadStopType rs)
{
	return rs == RoadStopType::Bus ? static_cast<PickerCallbacks &>(_bus_callback_instance) : static_cast<PickerCallbacks &>(_truck_callback_instance);
}

struct BuildRoadStationWindow : public PickerWindow {
private:
	uint coverage_height = 0; ///< Height of the coverage texts.
	RoadStopType stop_type; ///< Bus or truck.
	CoverageToolHold coverage_hold;

	/** Names a yard on the 4 facing pictures while the default stop is picked, else the road type's own tooltip. */
	void SetOrientationTooltips()
	{
		const RoadTypeInfo *rti = GetRoadTypeInfo(_cur_roadtype);
		const StringID yard_tooltip = this->stop_type == RoadStopType::Bus ? STR_STATION_BUILD_BUS_YARD_TOOLTIP : STR_STATION_BUILD_TRUCK_YARD_TOOLTIP;
		const bool yard = IsYardPicked(DiagDirection::NE);
		for (WidgetID i = RoadTypeIsTram(_cur_roadtype) ? WID_BROS_STATION_X : WID_BROS_STATION_NE; i < WID_BROS_LT_OFF; i++) {
			const bool facing = i < WID_BROS_STATION_X;
			this->GetWidget<NWidgetCore>(i)->SetToolTip(yard && facing ? yard_tooltip : rti->strings.picker_tooltip[this->stop_type]);
		}
	}

	void CheckOrientationValid()
	{
		const RoadStopSpec *spec = RoadStopClass::Get(_roadstop_gui.sel_class)->GetSpec(_roadstop_gui.sel_type);
		this->SetOrientationTooltips();

		/* Raise and lower to ensure the correct widget is lowered after changing displayed orientation plane. */
		if (RoadTypeIsRoad(_cur_roadtype)) {
			this->RaiseWidget(WID_BROS_STATION_NE + _roadstop_gui.orientation);
			this->GetWidget<NWidgetStacked>(WID_BROS_AVAILABLE_ORIENTATIONS)->SetDisplayedPlane((spec != nullptr && spec->flags.Test(RoadStopSpecFlag::DriveThroughOnly)) ? 1 : 0);
			this->LowerWidget(WID_BROS_STATION_NE + _roadstop_gui.orientation);
		}

		if (_roadstop_gui.orientation >= DiagDirection::End) return;

		if (spec != nullptr && spec->flags.Test(RoadStopSpecFlag::DriveThroughOnly)) {
			this->RaiseWidget(WID_BROS_STATION_NE + _roadstop_gui.orientation);
			_roadstop_gui.orientation = DiagDirection::End;
			this->LowerWidget(WID_BROS_STATION_NE + _roadstop_gui.orientation);
			this->SetDirty();
			CloseWindowById(WindowClass::JoinStation, 0);
		}
	}

public:
	BuildRoadStationWindow(WindowDesc &desc, Window *parent, RoadStopType rs) : PickerWindow(desc, parent, TransportType::Road, GetRoadStopPickerCallbacks(rs)), stop_type(rs)
	{
		this->coverage_height = 2 * GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.vsep_normal;

		/* Trams don't have non-drivethrough stations */
		if (RoadTypeIsTram(_cur_roadtype) && _roadstop_gui.orientation < DiagDirection::End) {
			_roadstop_gui.orientation = DiagDirection::End;
		}
		this->ConstructWindow();

		const RoadTypeInfo *rti = GetRoadTypeInfo(_cur_roadtype);
		this->GetWidget<NWidgetCore>(WID_BROS_CAPTION)->SetString(rti->strings.picker_title[rs]);

		this->SetOrientationTooltips();

		this->LowerWidget(WID_BROS_STATION_NE + _roadstop_gui.orientation);
		this->LowerWidget(WID_BROS_LT_OFF + _settings_client.gui.station_show_coverage);

		this->ChangeWindowClass((rs == RoadStopType::Bus) ? WindowClass::BuildBusStation : WindowClass::BuildTruckStation);
		this->coverage_hold.Take(rs == RoadStopType::Bus ? CoverageTool::Bus : CoverageTool::Truck);
	}

	void Close([[maybe_unused]] int data = 0) override
	{
		this->coverage_hold.Release();
		CloseWindowById(WindowClass::JoinStation, 0);
		this->PickerWindow::Close();
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		this->PickerWindow::OnInvalidateData(data, gui_scope);

		if (gui_scope) {
			this->CheckOrientationValid();
		}
	}

	void OnPaint() override
	{
		const RoadStopSpec *spec = RoadStopClass::Get(_roadstop_gui.sel_class)->GetSpec(_roadstop_gui.sel_type);

		this->DrawWidgets();

		int rad = _settings_game.station.modified_catchment ? ((this->window_class == WindowClass::BuildBusStation) ? CA_BUS : CA_TRUCK) : CA_UNMODIFIED;
		rad += _settings_game.station.catchment_increase;
		const StationType type = this->window_class == WindowClass::BuildBusStation ? StationType::Bus : StationType::Truck;
		if (_settings_client.gui.station_show_coverage) {
			SetTileSelectCoverage(type, rad);
		} else {
			SetTileSelectSize(1, 1);
		}

		if (this->IsShaded()) return;

		/* 'Accepts' and 'Supplies' texts. */
		Rect r = this->GetWidget<NWidgetBase>(WID_BROS_ACCEPTANCE)->GetCurrentRect();
		if (!IsRectDrawn(_cur_dpi, r)) return;
		StationCoverageType sct = (this->window_class == WindowClass::BuildBusStation) ? SCT_PASSENGERS_ONLY : SCT_NON_PASSENGERS_ONLY;
		const int bottom = r.bottom;
		r.bottom = INT_MAX; // Allow overflow as we want to know the required height.
		if (spec != nullptr) r.top = DrawBadgeNameList(r, spec->badges, GrfSpecFeature::RoadStops);
		r.top = DrawStationCoverageAreaText(r, sct, rad, false, type) + WidgetDimensions::scaled.vsep_normal;
		r.top = DrawStationCoverageAreaText(r, sct, rad, true, type);
		/* Resize background if the window is too small.
		 * Never make the window smaller to avoid oscillating if the size change affects the acceptance.
		 * (This is the case, if making the window bigger moves the mouse into the window.) */
		if (r.top > bottom) {
			this->coverage_height += r.top - bottom;
			this->ReInit();
		}
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_BROS_STATION_NE:
			case WID_BROS_STATION_SE:
			case WID_BROS_STATION_SW:
			case WID_BROS_STATION_NW:
			case WID_BROS_STATION_X:
			case WID_BROS_STATION_Y:
				size.width  = ScaleGUITrad(PREVIEW_WIDTH) + WidgetDimensions::scaled.fullbevel.Horizontal();
				size.height = ScaleGUITrad(PREVIEW_HEIGHT) + WidgetDimensions::scaled.fullbevel.Vertical();
				break;

			case WID_BROS_ACCEPTANCE:
				size.height = this->coverage_height;
				break;

			default:
				this->PickerWindow::UpdateWidgetSize(widget, size, padding, fill, resize);
				break;
		}
	}

	/**
	 * Simply to have a easier way to get the StationType for bus, truck and trams from the WindowClass.
	 * @param window_class The window class to get the type for.
	 * @return The associated station type.
	 */
	StationType GetRoadStationTypeByWindowClass(WindowClass window_class) const
	{
		switch (window_class) {
			case WindowClass::BuildBusStation: return StationType::Bus;
			case WindowClass::BuildTruckStation: return StationType::Truck;
			default: NOT_REACHED();
		}
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		switch (widget) {
			case WID_BROS_STATION_NE:
			case WID_BROS_STATION_SE:
			case WID_BROS_STATION_SW:
			case WID_BROS_STATION_NW:
			case WID_BROS_STATION_X:
			case WID_BROS_STATION_Y: {
				StationType st = GetRoadStationTypeByWindowClass(this->window_class);
				const RoadStopSpec *spec = RoadStopClass::Get(_roadstop_gui.sel_class)->GetSpec(_roadstop_gui.sel_type);
				DrawPixelInfo tmp_dpi;
				Rect ir = r.Shrink(WidgetDimensions::scaled.bevel);
				if (FillDrawPixelInfo(&tmp_dpi, ir)) {
					AutoRestoreBackup dpi_backup(_cur_dpi, &tmp_dpi);
					int x = (ir.Width()  - ScaleSpriteTrad(PREVIEW_WIDTH)) / 2 + ScaleSpriteTrad(PREVIEW_LEFT);
					int y = (ir.Height() + ScaleSpriteTrad(PREVIEW_HEIGHT)) / 2 - ScaleSpriteTrad(PREVIEW_BOTTOM);
					if (spec == nullptr && widget < WID_BROS_STATION_X) {
						DrawYardPicture(x, y, st, _cur_roadtype, static_cast<DiagDirection>(widget - WID_BROS_STATION_NE));
					} else if (spec == nullptr && RoadTypeIsRoad(_cur_roadtype)) {
						const RoadStopType type = st == StationType::Bus ? RoadStopType::Bus : RoadStopType::Truck;
						DrawLayByPicture(x, y, type, _cur_roadtype, widget == WID_BROS_STATION_X ? Axis::X : Axis::Y);
					} else if (spec == nullptr) {
						StationPickerDrawSprite(x, y, st, INVALID_RAILTYPE, _cur_roadtype, widget - WID_BROS_STATION_NE);
					} else {
						DrawRoadStopTile(x, y, _cur_roadtype, spec, st, widget - WID_BROS_STATION_NE);
					}
				}
				break;
			}

			default:
				this->PickerWindow::DrawWidget(r, widget);
				break;
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_BROS_STATION_NE:
			case WID_BROS_STATION_SE:
			case WID_BROS_STATION_SW:
			case WID_BROS_STATION_NW:
			case WID_BROS_STATION_X:
			case WID_BROS_STATION_Y:
				if (widget < WID_BROS_STATION_X) {
					const RoadStopSpec *spec = RoadStopClass::Get(_roadstop_gui.sel_class)->GetSpec(_roadstop_gui.sel_type);
					if (spec != nullptr && spec->flags.Test(RoadStopSpecFlag::DriveThroughOnly)) return;
				}
				this->RaiseWidget(WID_BROS_STATION_NE + _roadstop_gui.orientation);
				_roadstop_gui.orientation = (DiagDirection)(widget - WID_BROS_STATION_NE);
				this->LowerWidget(WID_BROS_STATION_NE + _roadstop_gui.orientation);
				SndClickBeep();
				this->SetDirty();
				CloseWindowById(WindowClass::JoinStation, 0);
				break;

			case WID_BROS_LT_OFF:
			case WID_BROS_LT_ON:
				this->RaiseWidget(_settings_client.gui.station_show_coverage + WID_BROS_LT_OFF);
				SetStationShowCoverage(widget != WID_BROS_LT_OFF);
				this->LowerWidget(_settings_client.gui.station_show_coverage + WID_BROS_LT_OFF);
				SndClickBeep();
				this->SetDirty();
				SetViewportCatchmentStation(nullptr, true);
				break;

			default:
				this->PickerWindow::OnClick(pt, widget, click_count);
				break;
		}
	}

	void OnRealtimeTick([[maybe_unused]] uint delta_ms) override
	{
		CheckRedrawStationCoverage(this);
	}

	inline void PickItem(RoadStopClassID cls_id, int id)
	{
		this->PickerWindow::PickItem(cls_id.base(), id);
	}

	static inline HotkeyList road_hotkeys{"buildroadstop", {
		Hotkey('F', "focus_filter_box", PCWHK_FOCUS_FILTER_BOX),
	}};

	static inline HotkeyList tram_hotkeys{"buildtramstop", {
		Hotkey('F', "focus_filter_box", PCWHK_FOCUS_FILTER_BOX),
	}};
};

/** Widget definition of the build road station window */
static constexpr std::initializer_list<NWidgetPart> _nested_road_station_picker_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::DarkGreen),
		NWidget(WWT_CAPTION,  Colours::DarkGreen, WID_BROS_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::DarkGreen),
		NWidget(WWT_DEFSIZEBOX, Colours::DarkGreen),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(NWID_VERTICAL),
			NWidgetFunction(MakePickerClassWidgets),
			NWidget(WWT_PANEL, Colours::DarkGreen),
				NWidget(NWID_VERTICAL), SetPIP(0, WidgetDimensions::unscaled.vsep_picker, 0), SetPadding(WidgetDimensions::unscaled.picker),
					NWidget(NWID_SELECTION, Colours::Invalid, WID_BROS_AVAILABLE_ORIENTATIONS),
						/* 6-orientation plane. */
						NWidget(NWID_VERTICAL), SetPIP(0, WidgetDimensions::unscaled.vsep_normal, 0),
							NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_normal, 0), SetPIPRatio(1, 0, 1),
								NWidget(NWID_HORIZONTAL_LTR), SetPIP(0, WidgetDimensions::unscaled.hsep_normal, 0),
									NWidget(WWT_PANEL, Colours::Grey, WID_BROS_STATION_NW), SetFill(0, 0), EndContainer(),
									NWidget(WWT_PANEL, Colours::Grey, WID_BROS_STATION_NE), SetFill(0, 0), EndContainer(),
								EndContainer(),
								NWidget(WWT_PANEL, Colours::Grey, WID_BROS_STATION_X), SetFill(0, 0), EndContainer(),
							EndContainer(),
							NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_normal, 0), SetPIPRatio(1, 0, 1),
								NWidget(NWID_HORIZONTAL_LTR), SetPIP(0, WidgetDimensions::unscaled.hsep_normal, 0),
									NWidget(WWT_PANEL, Colours::Grey, WID_BROS_STATION_SW), SetFill(0, 0), EndContainer(),
									NWidget(WWT_PANEL, Colours::Grey, WID_BROS_STATION_SE), SetFill(0, 0), EndContainer(),
								EndContainer(),
								NWidget(WWT_PANEL, Colours::Grey, WID_BROS_STATION_Y), SetFill(0, 0), EndContainer(),
							EndContainer(),
						EndContainer(),
						/* 2-orientation plane. */
						NWidget(NWID_VERTICAL), SetPIPRatio(0, 0, 1),
							NWidget(NWID_HORIZONTAL_LTR), SetPIP(0, WidgetDimensions::unscaled.hsep_normal, 0), SetPIPRatio(1, 0, 1),
								NWidget(WWT_PANEL, Colours::Grey, WID_BROS_STATION_X), SetFill(0, 0), EndContainer(),
								NWidget(WWT_PANEL, Colours::Grey, WID_BROS_STATION_Y), SetFill(0, 0), EndContainer(),
							EndContainer(),
						EndContainer(),
					EndContainer(),
					NWidget(WWT_LABEL, Colours::Invalid), SetStringTip(STR_STATION_BUILD_COVERAGE_AREA_TITLE), SetFill(1, 0),
					NWidget(NWID_HORIZONTAL), SetPIPRatio(1, 0, 1),
						NWidget(WWT_TEXTBTN, Colours::Grey, WID_BROS_LT_OFF), SetMinimalSize(60, 12),
								SetStringTip(STR_STATION_BUILD_COVERAGE_OFF, STR_STATION_BUILD_COVERAGE_AREA_OFF_TOOLTIP),
						NWidget(WWT_TEXTBTN, Colours::Grey, WID_BROS_LT_ON), SetMinimalSize(60, 12),
								SetStringTip(STR_STATION_BUILD_COVERAGE_ON, STR_STATION_BUILD_COVERAGE_AREA_ON_TOOLTIP),
					EndContainer(),
					NWidget(WWT_EMPTY, Colours::Invalid, WID_BROS_ACCEPTANCE), SetFill(1, 1), SetResize(1, 0), SetMinimalTextLines(2, 0),
				EndContainer(),
			EndContainer(),
		EndContainer(),
		NWidgetFunction(MakePickerTypeWidgets),
	EndContainer(),
};

static WindowDesc _road_station_picker_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "build_station_road", 0, 0,
	WindowClass::BuildBusStation, WindowClass::BuildToolbar,
	WindowDefaultFlag::Construction,
	_nested_road_station_picker_widgets,
	&BuildRoadStationWindow::road_hotkeys
);

/** Widget definition of the build tram station window */
static constexpr std::initializer_list<NWidgetPart> _nested_tram_station_picker_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::DarkGreen),
		NWidget(WWT_CAPTION,  Colours::DarkGreen, WID_BROS_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::DarkGreen),
		NWidget(WWT_DEFSIZEBOX, Colours::DarkGreen),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(NWID_VERTICAL),
			NWidgetFunction(MakePickerClassWidgets),
			NWidget(WWT_PANEL, Colours::DarkGreen),
				NWidget(NWID_VERTICAL), SetPIP(0, WidgetDimensions::unscaled.vsep_picker, 0), SetPadding(WidgetDimensions::unscaled.picker),
					NWidget(NWID_HORIZONTAL_LTR), SetPIP(0, WidgetDimensions::unscaled.hsep_normal, 0), SetPIPRatio(1, 0, 1),
						NWidget(WWT_PANEL, Colours::Grey, WID_BROS_STATION_X), SetFill(0, 0), EndContainer(),
						NWidget(WWT_PANEL, Colours::Grey, WID_BROS_STATION_Y), SetFill(0, 0), EndContainer(),
					EndContainer(),
					NWidget(WWT_LABEL, Colours::Invalid), SetStringTip(STR_STATION_BUILD_COVERAGE_AREA_TITLE), SetFill(1, 0),
					NWidget(NWID_HORIZONTAL), SetPIPRatio(1, 0, 1),
						NWidget(WWT_TEXTBTN, Colours::Grey, WID_BROS_LT_OFF), SetMinimalSize(60, 12),
								SetStringTip(STR_STATION_BUILD_COVERAGE_OFF, STR_STATION_BUILD_COVERAGE_AREA_OFF_TOOLTIP),
						NWidget(WWT_TEXTBTN, Colours::Grey, WID_BROS_LT_ON), SetMinimalSize(60, 12),
								SetStringTip(STR_STATION_BUILD_COVERAGE_ON, STR_STATION_BUILD_COVERAGE_AREA_ON_TOOLTIP),
					EndContainer(),
					NWidget(WWT_EMPTY, Colours::Invalid, WID_BROS_ACCEPTANCE), SetFill(1, 1), SetResize(1, 0), SetMinimalTextLines(2, 0),
				EndContainer(),
			EndContainer(),
		EndContainer(),
		NWidgetFunction(MakePickerTypeWidgets),
	EndContainer(),
};

static WindowDesc _tram_station_picker_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "build_station_tram", 0, 0,
	WindowClass::BuildBusStation, WindowClass::BuildToolbar,
	WindowDefaultFlag::Construction,
	_nested_tram_station_picker_widgets,
	&BuildRoadStationWindow::tram_hotkeys
);

static void ShowRVStationPicker(Window *parent, RoadStopType rs)
{
	new BuildRoadStationWindow(RoadTypeIsRoad(_cur_roadtype) ? _road_station_picker_desc : _tram_station_picker_desc, parent, rs);
}

class RoadWaypointPickerCallbacks : public PickerCallbacksNewGRFClass<RoadStopClass> {
public:
	RoadWaypointPickerCallbacks() : PickerCallbacksNewGRFClass<RoadStopClass>("fav_road_waypoints") {}

	GrfSpecFeature GetFeature() const override { return GrfSpecFeature::RoadStops; }

	StringID GetClassTooltip() const override { return STR_PICKER_WAYPOINT_CLASS_TOOLTIP; }
	StringID GetTypeTooltip() const override { return STR_PICKER_WAYPOINT_TYPE_TOOLTIP; }
	StringID GetRandomTooltip() const override { return STR_PICKER_WAYPOINT_RANDOM_TOOLTIP; }
	StringID GetCollectionTooltip() const override { return STR_PICKER_WAYPOINT_COLLECTION_TOOLTIP; }

	bool IsActive() const override
	{
		for (const auto &cls : RoadStopClass::Classes()) {
			if (!IsWaypointClass(cls)) continue;
			for (const auto *spec : cls.Specs()) {
				if (spec != nullptr) return true;
			}
		}
		return false;
	}

	static bool IsWaypointClassChoice(const RoadStopClass &cls)
	{
		return IsWaypointClass(cls);
	}

	bool HasClassChoice() const override
	{
		return std::ranges::count_if(RoadStopClass::Classes(), IsWaypointClassChoice) > 1;
	}

	void Close(int) override { ResetObjectToPlace(); }
	int GetSelectedClass() const override { return _waypoint_gui.sel_class.base(); }
	void SetSelectedClass(int id) const override { _waypoint_gui.sel_class = this->GetClassIndex(id); }

	StringID GetClassName(int id) const override
	{
		const auto *sc = GetClass(id);
		if (!IsWaypointClass(*sc)) return INVALID_STRING_ID;
		return sc->name;
	}

	int GetSelectedType() const override { return _waypoint_gui.sel_type; }
	void SetSelectedType(int id) const override { _waypoint_gui.sel_type = id; }

	StringID GetTypeName(int cls_id, int id) const override
	{
		const auto *spec = this->GetSpec(cls_id, id);
		return (spec == nullptr) ? STR_STATION_CLASS_WAYP_WAYPOINT : spec->name;
	}

	std::span<const BadgeID> GetTypeBadges(int cls_id, int id) const override
	{
		const auto *spec = this->GetSpec(cls_id, id);
		if (spec == nullptr) return {};
		return spec->badges;
	}

	bool IsTypeAvailable(int cls_id, int id) const override
	{
		return IsRoadStopAvailable(this->GetSpec(cls_id, id), StationType::RoadWaypoint);
	}

	void SetSelectedCollection([[maybe_unused]] const btree::btree_set<PickerItem> &items) const override { return; }

	void DrawType(int x, int y, int cls_id, int id) const override
	{
		const auto *spec = this->GetSpec(cls_id, id);
		if (spec == nullptr) {
			StationPickerDrawSprite(x, y, StationType::RoadWaypoint, INVALID_RAILTYPE, _cur_roadtype, RSV_DRIVE_THROUGH_X);
		} else {
			DrawRoadStopTile(x, y, _cur_roadtype, spec, StationType::RoadWaypoint, RSV_DRIVE_THROUGH_X);
		}
	}

	void FillUsedItems(btree::btree_set<PickerItem> &items) override
	{
		for (const Waypoint *wp : Waypoint::Iterate()) {
			if (wp->owner != _local_company || !HasBit(wp->waypoint_flags, WPF_ROAD)) continue;
			items.insert({GrfID{}, 0, ROADSTOP_CLASS_WAYP.base(), 0}); // We would need to scan the map to find out if default is used.
			for (const auto &sm : wp->roadstop_speclist) {
				if (sm.spec == nullptr) continue;
				items.insert({sm.grfid, sm.localidx, sm.spec->class_index.base(), sm.spec->index});
			}
		}
	}

	static RoadWaypointPickerCallbacks instance;
};
/* static */ RoadWaypointPickerCallbacks RoadWaypointPickerCallbacks::instance;

struct BuildRoadWaypointWindow : public PickerWindow {
	BuildRoadWaypointWindow(WindowDesc &desc, Window *parent) : PickerWindow(desc, parent, TransportType::Road, RoadWaypointPickerCallbacks::instance)
	{
		this->ConstructWindow();
	}

	inline void PickItem(RoadStopClassID cls_id, int id)
	{
		this->PickerWindow::PickItem(cls_id.base(), id);
	}

	static inline HotkeyList hotkeys{"buildroadwaypoint", {
		Hotkey('F', "focus_filter_box", PCWHK_FOCUS_FILTER_BOX),
	}};
};

/** Nested widget definition for the build NewGRF road waypoint window */
static constexpr std::initializer_list<NWidgetPart> _nested_build_road_waypoint_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::DarkGreen),
		NWidget(WWT_CAPTION, Colours::DarkGreen), SetStringTip(STR_WAYPOINT_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::DarkGreen),
		NWidget(WWT_DEFSIZEBOX, Colours::DarkGreen),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidgetFunction(MakePickerClassWidgets),
		NWidgetFunction(MakePickerTypeWidgets),
	EndContainer(),
};

static WindowDesc _build_road_waypoint_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "build_road_waypoint", 0, 0,
	WindowClass::BuildWaypoint, WindowClass::BuildToolbar,
	WindowDefaultFlag::Construction,
	_nested_build_road_waypoint_widgets,
	&BuildRoadWaypointWindow::hotkeys
);

static void ShowBuildRoadWaypointPicker(Window *parent)
{
	if (!RoadWaypointPickerCallbacks::instance.IsActive()) return;
	new BuildRoadWaypointWindow(_build_road_waypoint_desc, parent);
}

void InitializeRoadGui()
{
	_road_depot_orientation = DiagDirection::NW;
	_roadstop_gui.orientation = DiagDirection::NW;
	_waypoint_gui.sel_class = ROADSTOP_CLASS_WAYP;
	_waypoint_gui.sel_type = 0;
}

/** Set the initial (default) road and tram types to use */
void SetDefaultRoadGui()
{
	extern RoadType _last_built_roadtype;
	extern RoadType _last_built_tramtype;

	/* Clean old GUI values; railtype is (re)set by rail_gui.cpp */
	_last_built_roadtype = ROADTYPE_ROAD;
	_last_built_tramtype = ROADTYPE_TRAM;
	_last_ordinary_roadtype = INVALID_ROADTYPE;

	DefaultRailRoadType default_mode = _settings_client.gui.default_rail_road_type;

	if (default_mode == DefaultRailRoadType::MostUsed && (_local_company == COMPANY_SPECTATOR || !Company::IsValidID(_local_company))) {
		default_mode = DefaultRailRoadType::FirstAvailable;
	}

	auto get_first_road_type = [](RoadTramType rtt, RoadType &out) {
		auto it = std::find_if(_sorted_roadtypes.begin(), _sorted_roadtypes.end(),
				[&](RoadType r){ return GetRoadTramType(r) == rtt && HasRoadTypeAvail(_local_company, r); });
		if (it != _sorted_roadtypes.end()) out = *it;
	};
	auto get_last_road_type = [](RoadTramType rtt, RoadType &out) {
		auto it = std::find_if(_sorted_roadtypes.rbegin(), _sorted_roadtypes.rend(),
				[&](RoadType r){ return GetRoadTramType(r) == rtt && HasRoadTypeAvail(_local_company, r); });
		if (it != _sorted_roadtypes.rend()) out = *it;
	};

	switch (default_mode) {
		case DefaultRailRoadType::MostUsed: {
			/* Find the most used types */
			const Company *c = Company::Get(_local_company);
			auto get_best_road_type = [&](RoadTramType rtt, RoadType &out) {
				uint highest = 0;
				for (RoadType rt : GetMaskForRoadTramType(rtt).IterateSetBits()) {
					const auto count = c->infrastructure.road[rt];
					if (count > highest && HasRoadTypeAvail(_local_company, rt)) {
						out = rt;
						highest = count;
					}
				}
				if (highest == 0) get_first_road_type(rtt, out);
			};
			get_best_road_type(RoadTramType::Road, _last_built_roadtype);
			get_best_road_type(RoadTramType::Tram, _last_built_tramtype);
			break;
		}
		case DefaultRailRoadType::FirstAvailable: {
			/* Use first available types */
			get_first_road_type(RoadTramType::Road, _last_built_roadtype);
			get_first_road_type(RoadTramType::Tram, _last_built_tramtype);
			break;
		}
		case DefaultRailRoadType::LastAvailable: {
			/* Use last available type */
			get_last_road_type(RoadTramType::Road, _last_built_roadtype);
			get_last_road_type(RoadTramType::Tram, _last_built_tramtype);
			break;
		}
		default:
			NOT_REACHED();
	}
}

/**
 * I really don't know why rail_gui.cpp has this too, shouldn't be included in the other one?
 */
void InitializeRoadGUI()
{
	SetDefaultRoadGui();

	BuildRoadToolbarWindow *w = dynamic_cast<BuildRoadToolbarWindow *>(FindWindowById(WindowClass::BuildToolbar, TransportType::Road));
	if (w != nullptr) w->ModifyRoadType(_cur_roadtype);
}

DropDownList GetRoadTypeDropDownList(RoadTramTypes rtts, bool for_replacement, bool all_option)
{
	RoadTypes used_roadtypes;
	RoadTypes avail_roadtypes;

	const Company *c = Company::Get(_local_company);

	/* Find the used roadtypes. */
	if (for_replacement) {
		avail_roadtypes = GetCompanyRoadTypes(c->index, false);
		used_roadtypes  = GetRoadTypes(false);
	} else {
		avail_roadtypes = c->avail_roadtypes;
		used_roadtypes  = GetRoadTypes(true);
	}

	/* Filter listed road types */
	if (!rtts.Test(RoadTramType::Road)) used_roadtypes.Reset(GetMaskForRoadTramType(RoadTramType::Road));
	if (!rtts.Test(RoadTramType::Tram)) used_roadtypes.Reset(GetMaskForRoadTramType(RoadTramType::Tram));

	DropDownList list;

	if (all_option) {
		list.push_back(MakeDropDownListStringItem(STR_REPLACE_ALL_ROADTYPE, INVALID_ROADTYPE));
	}

	Dimension d = { 0, 0 };
	/* Get largest icon size, to ensure text is aligned on each menu item. */
	if (!for_replacement) {
		used_roadtypes.Reset(_roadtypes_hidden_mask);
		for (const auto &rt : _sorted_roadtypes) {
			if (!used_roadtypes.Test(rt)) continue;
			const RoadTypeInfo *rti = GetRoadTypeInfo(rt);
			d = maxdim(d, GetSpriteSize(rti->gui_sprites.build_x_road));
		}
	}

	/* Shared list so that each item can take ownership. */
	auto badge_class_list = std::make_shared<GUIBadgeClasses>(GrfSpecFeature::RoadTypes);

	for (const auto &rt : _sorted_roadtypes) {
		/* If it's not used ever, don't show it to the user. */
		if (!used_roadtypes.Test(rt)) continue;

		const RoadTypeInfo *rti = GetRoadTypeInfo(rt);

		if (for_replacement) {
			list.push_back(MakeDropDownListBadgeItem(badge_class_list, rti->badges, GrfSpecFeature::RoadTypes, rti->introduction_date, false, RoadBuildCost(rt), GetString(rti->strings.replace_text), rt, !avail_roadtypes.Test(rt)));
		} else {
			std::string str = rti->max_speed > 0
				? GetString(STR_TOOLBAR_ROADTYPE_VELOCITY, rti->strings.menu_text, rti->max_speed / 2)
				: GetString(rti->strings.menu_text);
			list.push_back(MakeDropDownListBadgeIconItem(badge_class_list, rti->badges, GrfSpecFeature::RoadTypes, rti->introduction_date, true, RoadBuildCost(rt), d, rti->gui_sprites.build_x_road, PAL_NONE, std::move(str), rt, !avail_roadtypes.Test(rt)));
		}
	}

	if (list.empty()) {
		/* Empty dropdowns are not allowed */
		list.push_back(MakeDropDownListStringItem(STR_NONE, INVALID_ROADTYPE, true));
	}

	return list;
}

DropDownList GetScenRoadTypeDropDownList(RoadTramTypes rtts, bool show_cost, bool use_name)
{
	RoadTypes avail_roadtypes = GetRoadTypes(false);
	avail_roadtypes = AddDateIntroducedRoadTypes(avail_roadtypes, CalTime::CurDate());
	RoadTypes used_roadtypes = GetRoadTypes(true);

	/* Filter listed road types */
	used_roadtypes.Reset(_roadtypes_hidden_mask);
	if (!rtts.Test(RoadTramType::Road)) used_roadtypes.Reset(GetMaskForRoadTramType(RoadTramType::Road));
	if (!rtts.Test(RoadTramType::Tram)) used_roadtypes.Reset(GetMaskForRoadTramType(RoadTramType::Tram));

	DropDownList list;

	/* If it's not used ever, don't show it to the user. */
	Dimension d = { 0, 0 };
	for (const auto &rt : _sorted_roadtypes) {
		if (!used_roadtypes.Test(rt)) continue;
		const RoadTypeInfo *rti = GetRoadTypeInfo(rt);
		d = maxdim(d, GetSpriteSize(rti->gui_sprites.build_x_road));
	}

	/* Shared list so that each item can take ownership. */
	auto badge_class_list = std::make_shared<GUIBadgeClasses>(GrfSpecFeature::RoadTypes);

	for (const auto &rt : _sorted_roadtypes) {
		if (!used_roadtypes.Test(rt)) continue;

		const RoadTypeInfo *rti = GetRoadTypeInfo(rt);

		StringID name = use_name ? rti->strings.name : rti->strings.menu_text;
		std::string str = rti->max_speed > 0
			? GetString(STR_TOOLBAR_ROADTYPE_VELOCITY, name, rti->max_speed / 2)
			: GetString(name);
		list.push_back(MakeDropDownListBadgeIconItem(badge_class_list, rti->badges, GrfSpecFeature::RoadTypes, rti->introduction_date, show_cost, RoadBuildCost(rt), d, rti->gui_sprites.build_x_road, PAL_NONE, std::move(str), rt, !avail_roadtypes.Test(rt)));
	}

	if (list.empty()) {
		/* Empty dropdowns are not allowed */
		list.push_back(MakeDropDownListStringItem(STR_NONE, -1, true));
	}

	return list;
}

static BuildRoadToolbarWindow *GetRoadToolbarWindowForRoadStop(const RoadStopSpec *spec, RoadTramType rtt_preferred)
{
	extern RoadType _last_built_roadtype;
	extern RoadType _last_built_tramtype;

	BuildRoadToolbarWindow *w = dynamic_cast<BuildRoadToolbarWindow *>(FindWindowById(_game_mode == GameMode::Editor ? WindowClass::ScenarioBuildToolbar : WindowClass::BuildToolbar, TransportType::Road));
	if (w != nullptr) {
		if (spec != nullptr && ((spec->flags.Test(RoadStopSpecFlag::RoadOnly) && !RoadTypeIsRoad(_cur_roadtype)) ||
				(spec->flags.Test(RoadStopSpecFlag::TramOnly) && !RoadTypeIsTram(_cur_roadtype)))) {
			w->Close();
		} else {
			return w;
		}
	}

	return dynamic_cast<BuildRoadToolbarWindow *>(CreateRoadTramToolbarForRoadType(rtt_preferred == RoadTramType::Tram ? _last_built_tramtype : _last_built_roadtype, rtt_preferred));
}

void ShowBuildRoadStopPickerAndSelect(StationType station_type, const RoadStopSpec *spec, RoadTramType rtt_preferred)
{
	if (!IsRoadStopAvailable(spec, station_type)) return;

	RoadStopClassID class_index;
	uint16_t spec_index;
	if (spec != nullptr) {
		if (IsWaypointClass(*RoadStopClass::Get(spec->class_index)) != (station_type == StationType::RoadWaypoint)) return;
		class_index = spec->class_index;
		spec_index = spec->index;
	} else {
		class_index = (station_type == StationType::RoadWaypoint) ? ROADSTOP_CLASS_WAYP : ROADSTOP_CLASS_DFLT;
		spec_index = 0;
	}

	BuildRoadToolbarWindow *w = GetRoadToolbarWindowForRoadStop(spec, rtt_preferred);
	if (w == nullptr) return;

	auto trigger_widget = [&](WidgetID widget_id) {
		const NWidgetCore *widget = w->GetWidget<NWidgetCore>(widget_id);
		if (widget != nullptr && !widget->IsLowered()) {
			w->OnHotkey(widget_id);
		}
	};

	if (station_type == StationType::RoadWaypoint) {
		trigger_widget(WID_ROT_BUILD_WAYPOINT);

		BuildRoadWaypointWindow *waypoint_window = dynamic_cast<BuildRoadWaypointWindow *>(FindWindowById(WindowClass::BuildWaypoint, TransportType::Road));
		if (waypoint_window != nullptr) waypoint_window->PickItem(class_index, spec_index);
	} else {
		trigger_widget((station_type == StationType::Bus) ? WID_ROT_BUS_STATION : WID_ROT_TRUCK_STATION);

		BuildRoadStationWindow *roadstop_window = dynamic_cast<BuildRoadStationWindow *>(FindWindowById((station_type == StationType::Bus) ? WindowClass::BuildBusStation : WindowClass::BuildTruckStation, TransportType::Road));
		if (roadstop_window != nullptr) roadstop_window->PickItem(class_index, spec_index);
	}
}
