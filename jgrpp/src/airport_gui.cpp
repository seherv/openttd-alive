/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file airport_gui.cpp The GUI for airports. */

#include "stdafx.h"
#include "window_gui.h"
#include "station_cmd.h"
#include "station_gui.h"
#include "terraform_gui.h"
#include "sound_func.h"
#include "window_func.h"
#include "strings_func.h"
#include "viewport_func.h"
#include "company_func.h"
#include "coverage_view.h"
#include "tilehighlight_func.h"
#include "company_base.h"
#include "station_type.h"
#include "station_map.h"
#include "airport_modular.h"
#include "airport_look.h"
#include "drag_ghost.h"
#include "newgrf_airport.h"
#include "hotkeys.h"
#include "gui.h"
#include "command_func.h"

#include "widgets/airport_widget.h"

#include "table/strings.h"

#include "safeguards.h"


/** Builds the pieces of @p drag, after the station join pick when Ctrl is held. */
static void PlaceAirportPieces(const AirportDrag &drag)
{
	const TileIndex for_tile = NearestReachedIndustryTile(TileArea(drag.start, drag.end));

	auto proc = [=](bool test, StationID to_join) -> bool {
		if (test) {
			const DoCommandFlags test_flags = CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildAirportPieces>());
			return Command<Commands::BuildAirportPieces>::Do(test_flags, drag.end, drag.start, drag.kind, drag.dir, drag.track, StationID::Invalid(), drag.adjacent, for_tile).Succeeded();
		}
		return Command<Commands::BuildAirportPieces>::Post(STR_ERROR_CAN_T_BUILD_AIRPORT_PIECE, CommandCallback::PlaySound_CONSTRUCTION_OTHER, drag.end, drag.start, drag.kind, drag.dir, drag.track, to_join, drag.adjacent, for_tile);
	};

	TileArea area(drag.start, drag.end);
	if (drag.kind == AirportPiece::Terminal && IsValidDiagDirection(drag.dir)) {
		const TileIndex stand = TileAddByDiagDir(drag.end, drag.dir);
		if (IsValidTile(stand)) area.Add(stand);
	}
	ShowSelectStationIfNeeded(area, proc);
}

/** Airport build toolbar window handler. */
struct BuildAirToolbarWindow : Window {
	static constexpr int HOTKEY_FLIP_TERMINAL = WID_AT_REMOVE + 1; ///< Not a widget: puts a dragged terminal's stands on its other side.

	WidgetID last_user_action = INVALID_WIDGET;        ///< Last started user action.
	bool remove = false;                               ///< Whether the piece buttons remove.
	CoverageToolHold coverage_hold;                    ///< Held while the terminal or stand tool is active.
	uint terminal_turns = 0;                           ///< How often the player flipped the terminal being dragged.
	DiagDirection terminal_side = DiagDirection::SE;   ///< The stand side of the terminal being dragged.
	bool terminal_widened = false;                     ///< Whether the drag's highlight includes the stand row.
	Point drag_point{};                                ///< Where the cursor last was during a drag.

	BuildAirToolbarWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		this->InitNested(window_number);
		this->DisableWidget(WID_AT_REMOVE);
		if (_settings_client.gui.link_terraform_toolbar) ShowTerraformToolbar(this);
		SetAirportReachShown(true);
	}

	void Close([[maybe_unused]] int data = 0) override
	{
		this->coverage_hold.Release();
		ClearDragMarks();
		SetAirportReachShown(false);
		if (_settings_client.gui.link_terraform_toolbar) CloseWindowById(WindowClass::ScenarioGenerateLandscape, 0, false);
		this->Window::Close();
	}

	/** Takes what a held drag shows off the map. */
	static void ClearDragMarks()
	{
		ClearDragGhost();
		SetAirportBuildPreview(AirportPreviewKind::None, INVALID_TILE, INVALID_TILE, DiagDirection::Invalid, INVALID_TRACK);
	}

	static bool IsPieceWidget(WidgetID widget)
	{
		return widget >= WID_AT_RUNWAY && widget <= WID_AT_FUEL;
	}

	/** The piece the active tool builds. */
	AirportPiece ActivePiece() const
	{
		assert(IsPieceWidget(this->last_user_action));
		return static_cast<AirportPiece>(this->last_user_action - WID_AT_RUNWAY);
	}

	/** The stand side of a terminal row: the game's pick, turned by the player's flips. */
	DiagDirection TerminalSide(TileIndex start, TileIndex end) const
	{
		const DiagDirection picked = PickTerminalStandSide(start, end);
		const uint quarter_turns = start == end ? this->terminal_turns % 4 : (this->terminal_turns % 2) * 2;
		return ChangeDiagDir(picked, static_cast<DiagDirDiff>(quarter_turns));
	}

	/** What the active tool builds with a drag from @p start to @p end. A terminal's end is its own, not its stands'. */
	AirportDrag DragOf(TileIndex start, TileIndex end) const
	{
		const AirportPiece kind = this->ActivePiece();
		AirportDrag drag{start, end, kind, DiagDirection::Invalid, INVALID_TRACK, _ctrl_pressed};
		if (kind == AirportPiece::Terminal) drag.dir = this->terminal_side;
		if (kind != AirportPiece::Runway && kind != AirportPiece::Taxiway) return drag;

		/* The drawn highlight can lag a frame behind the drag's own track. */
		const Track track = static_cast<Track>(_thd.next_drawstyle & HT_DIR_MASK);
		if (IsHalfTileTrack(track)) {
			drag.track = track;
		} else {
			/* A single tile's runway lies along the line autorail picked under the cursor. */
			drag.dir = track == TRACK_Y ? DiagDirection::NW : DiagDirection::NE;
		}
		return drag;
	}

	/** Whether the active tool lays runs like rail, straight or diagonal. */
	bool IsRunTool() const
	{
		return this->IsWidgetLowered(WID_AT_RUNWAY) || this->IsWidgetLowered(WID_AT_TAXIWAY);
	}

	void SetRemove(bool remove)
	{
		/* A drag in progress keeps the place mode it started with, so the toggle waits for the button to come up. */
		if (this->IsRunTool() && _special_mouse_mode == SpecialMouseMode::Sizing) return;
		this->remove = remove;
		/* A run is laid along autorail's lines and removed by area, which takes its diagonal pieces too. */
		if (this->IsRunTool()) _thd.place_mode = remove ? HT_RECT : HT_RAIL | HT_TILE_BORDER;
		this->SetWidgetLoweredState(WID_AT_REMOVE, remove);
		this->SetWidgetDirty(WID_AT_REMOVE);
		SetSelectionRed(remove);
	}

	/** Shows what the active tool adds to the map: the coverage view for a terminal or stand, a terminal's walk zone at the cursor. */
	void UpdateCoverage()
	{
		const bool terminal = this->IsWidgetLowered(WID_AT_TERMINAL);
		if (terminal || this->IsWidgetLowered(WID_AT_STAND)) {
			this->coverage_hold.Take(CoverageTool::Station);
		} else {
			this->coverage_hold.Release();
		}
		if (terminal && !this->remove && _settings_client.gui.station_show_coverage) {
			const int base_radius = _settings_game.station.modified_catchment ? static_cast<int>(AirportSpec::modular.catchment) : static_cast<int>(CA_UNMODIFIED);
			SetTileSelectCoverage(StationType::Airport, base_radius + _settings_game.station.catchment_increase);
		} else {
			SetTileSelectSize(1, 1);
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		if (widget == WID_AT_REMOVE) {
			if (this->IsWidgetDisabled(WID_AT_REMOVE)) return;
			CloseWindowById(WindowClass::JoinStation, 0);
			this->SetRemove(!this->remove);
			this->UpdateCoverage();
			SndClickBeep();
			return;
		}

		switch (widget) {
			case WID_AT_RUNWAY:
			case WID_AT_TAXIWAY:
			case WID_AT_TERMINAL:
			case WID_AT_STAND:
			case WID_AT_HANGAR:
			case WID_AT_FUEL:
				if (HandlePlacePushButton(this, widget, SPR_CURSOR_AIRPORT, widget == WID_AT_RUNWAY || widget == WID_AT_TAXIWAY ? HT_RAIL | HT_TILE_BORDER : HT_RECT)) {
					this->last_user_action = widget;
					this->terminal_turns = 0;
				}
				break;

			case WID_AT_DEMOLISH:
				HandlePlacePushButton(this, WID_AT_DEMOLISH, ANIMCURSOR_DEMOLISH, HT_RECT | HT_DIAGONAL);
				this->last_user_action = widget;
				break;

			default: return;
		}

		/* Remove belongs to the piece tools, so it goes up with any other choice. */
		const bool piece_active = IsPieceWidget(widget) && this->IsWidgetLowered(widget);
		this->SetWidgetDisabledState(WID_AT_REMOVE, !piece_active);
		this->SetRemove(false);
		this->UpdateCoverage();
	}

	EventState OnHotkey(int hotkey) override
	{
		if (hotkey != HOTKEY_FLIP_TERMINAL) return this->Window::OnHotkey(hotkey);
		if (!this->IsWidgetLowered(WID_AT_TERMINAL) || this->remove) return EventState::NotHandled;

		this->terminal_turns++;
		const bool dragging = _special_mouse_mode == SpecialMouseMode::Sizing && _thd.select_proc == DDSP_AIRPORT_PIECE;
		if (dragging) this->OnPlaceDrag(_thd.select_method, _thd.select_proc, this->drag_point);
		return EventState::Handled;
	}

	void OnPlaceObject([[maybe_unused]] Point pt, TileIndex tile) override
	{
		switch (this->last_user_action) {
			case WID_AT_RUNWAY:
			case WID_AT_TAXIWAY:
				VpStartPlaceSizing(tile, this->remove ? VPM_X_AND_Y : VPM_RAILDIRS, DDSP_AIRPORT_PIECE);
				break;

			case WID_AT_TERMINAL:
			case WID_AT_STAND:
				this->terminal_widened = false;
				this->terminal_side = this->TerminalSide(tile, tile);
				VpStartPlaceSizing(tile, this->remove ? VPM_X_AND_Y : VPM_X_OR_Y, DDSP_AIRPORT_PIECE);
				break;

			case WID_AT_HANGAR:
			case WID_AT_FUEL:
				if (this->remove) {
					VpStartPlaceSizing(tile, VPM_X_AND_Y, DDSP_AIRPORT_PIECE);
				} else {
					PlaceAirportPieces(this->DragOf(tile, tile));
				}
				break;

			case WID_AT_DEMOLISH:
				PlaceProc_DemolishArea(tile);
				break;

			default: NOT_REACHED();
		}
	}

	void OnPlaceDrag(ViewportPlaceMethod select_method, ViewportDragDropSelectionProcess select_proc, Point pt) override
	{
		VpSelectTilesWithMethod(pt.x, pt.y, select_method);
		this->drag_point = pt;
		/* Off the map the drag's end is -1, which names no tile. */
		const bool placing = select_proc == DDSP_AIRPORT_PIECE && !this->remove && _thd.selend.x != -1;
		const TileIndex start = TileVirtXY(_thd.selstart.x, _thd.selstart.y);
		const TileIndex end = TileVirtXY(_thd.selend.x, _thd.selend.y);
		if (!placing) {
			ClearDragMarks();
			return;
		}
		if (this->last_user_action == WID_AT_TERMINAL) this->terminal_side = this->TerminalSide(start, end);
		const AirportDrag drag = this->DragOf(start, end);
		SetDragGhost(drag);
		if (drag.kind == AirportPiece::Runway) SetAirportBuildPreview(AirportPreviewKind::Runway, start, end, DiagDirection::Invalid, drag.track);
		if (drag.kind != AirportPiece::Terminal) return;

		/* The highlight grows by the stand row, so the player sees which side the stands take. */
		SetAirportBuildPreview(AirportPreviewKind::Terminal, start, end, this->terminal_side, INVALID_TRACK);
		const TileIndexDiffC step = TileIndexDiffCByDiagDir(this->terminal_side);
		this->terminal_widened = TileAddWrap(end, step.x, step.y) != INVALID_TILE;
		if (!this->terminal_widened) return;
		_thd.selend.x += step.x * static_cast<int>(TILE_SIZE);
		_thd.selend.y += step.y * static_cast<int>(TILE_SIZE);
	}

	Point OnInitialPosition(int16_t sm_width, [[maybe_unused]] int16_t sm_height, [[maybe_unused]] int window_number) override
	{
		return AlignInitialConstructionToolbar(sm_width);
	}

	void OnPlaceMouseUp([[maybe_unused]] ViewportPlaceMethod select_method, ViewportDragDropSelectionProcess select_proc, [[maybe_unused]] Point pt, TileIndex start_tile, TileIndex end_tile) override
	{
		ClearDragMarks();
		if (pt.x == -1) return;

		if (select_proc == DDSP_DEMOLISH_AREA) {
			GUIPlaceProcDragXY(select_proc, start_tile, end_tile);
			return;
		}
		if (select_proc != DDSP_AIRPORT_PIECE) return;

		const AirportPiece kind = this->ActivePiece();
		if (this->remove) {
			Command<Commands::RemoveAirportPieces>::Post(STR_ERROR_CAN_T_REMOVE_AIRPORT_PIECE, CommandCallback::PlaySound_CONSTRUCTION_OTHER, end_tile, start_tile, kind, INVALID_TRACK);
			return;
		}

		if (kind == AirportPiece::Terminal) {
			if (this->terminal_widened) end_tile = TileAddByDiagDir(end_tile, ReverseDiagDir(this->terminal_side));
			this->terminal_turns = 0;
		}
		PlaceAirportPieces(this->DragOf(start_tile, end_tile));
	}

	void OnRealtimeTick([[maybe_unused]] uint delta_ms) override
	{
		UpdateBuildForHover(this);
	}

	void OnPlaceObjectAbort() override
	{
		this->RaiseButtons();
		this->DisableWidget(WID_AT_REMOVE);
		this->remove = false;
		this->coverage_hold.Release();
		ClearDragMarks();

		CloseWindowById(WindowClass::JoinStation, 0);
	}

	/**
	 * Handler for global hotkeys of the BuildAirToolbarWindow.
	 * @param hotkey Hotkey
	 * @return EventState::Handled if hotkey was accepted.
	 */
	static EventState AirportToolbarGlobalHotkeys(int hotkey)
	{
		if (_game_mode != GameMode::Normal) return EventState::NotHandled;
		if (hotkey == WID_AT_REMOVE || hotkey == HOTKEY_FLIP_TERMINAL) return EventState::NotHandled;
		Window *w = ShowBuildAirToolbar();
		if (w == nullptr) return EventState::NotHandled;
		return w->OnHotkey(hotkey);
	}

	/* The classic toolbar's "airtoolbar" keys put demolish on 2, which is the taxiway here. */
	static inline HotkeyList hotkeys{"modular_airtoolbar", {
		Hotkey('1', "runway", WID_AT_RUNWAY),
		Hotkey('2', "taxiway", WID_AT_TAXIWAY),
		Hotkey('3', "terminal", WID_AT_TERMINAL),
		Hotkey('4', "stand", WID_AT_STAND),
		Hotkey('5', "hangar", WID_AT_HANGAR),
		Hotkey('6', "fuel_farm", WID_AT_FUEL),
		Hotkey('7', "demolish", WID_AT_DEMOLISH),
		Hotkey('R', "remove", WID_AT_REMOVE),
		Hotkey('F', "flip_terminal", HOTKEY_FLIP_TERMINAL),
	}, AirportToolbarGlobalHotkeys};
};

static constexpr std::initializer_list<NWidgetPart> _nested_air_toolbar_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::DarkGreen),
		NWidget(WWT_CAPTION, Colours::DarkGreen), SetStringTip(STR_TOOLBAR_AIRCRAFT_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_STICKYBOX, Colours::DarkGreen),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_AT_RUNWAY), SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_AIRPORT_ICON_RUNWAY, STR_TOOLBAR_AIRCRAFT_RUNWAY_TOOLTIP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_AT_TAXIWAY), SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_AIRPORT_ICON_TAXIWAY, STR_TOOLBAR_AIRCRAFT_TAXIWAY_TOOLTIP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_AT_TERMINAL), SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_AIRPORT_ICON_TERMINAL, STR_TOOLBAR_AIRCRAFT_TERMINAL_TOOLTIP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_AT_STAND), SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_AIRPORT_ICON_STAND, STR_TOOLBAR_AIRCRAFT_STAND_TOOLTIP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_AT_HANGAR), SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_AIRPORT_ICON_HANGAR, STR_TOOLBAR_AIRCRAFT_HANGAR_TOOLTIP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_AT_FUEL), SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_AIRPORT_ICON_FUEL_FARM, STR_TOOLBAR_AIRCRAFT_FUEL_FARM_TOOLTIP),
		NWidget(WWT_PANEL, Colours::DarkGreen), SetToolbarSpacerMinimalSize(), SetFill(1, 1), EndContainer(),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_AT_DEMOLISH), SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_DYNAMITE, STR_TOOLBAR_AIRCRAFT_DEMOLISH_TOOLTIP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_AT_REMOVE), SetFill(0, 1), SetToolbarMinimalSize(1), SetSpriteTip(SPR_IMG_REMOVE, STR_TOOLBAR_AIRCRAFT_REMOVE_TOOLTIP),
	EndContainer(),
};

static WindowDesc _air_toolbar_desc(__FILE__, __LINE__,
	WindowPosition::Manual, "toolbar_air", 0, 0,
	WindowClass::BuildToolbar, WindowClass::None,
	WindowDefaultFlag::Construction,
	_nested_air_toolbar_widgets,
	&BuildAirToolbarWindow::hotkeys
);

/**
 * Open the build airport toolbar window
 *
 * If the terraform toolbar is linked to the toolbar, that window is also opened.
 *
 * @return newly opened airport toolbar, or nullptr if the toolbar could not be opened.
 */
Window *ShowBuildAirToolbar()
{
	if (!Company::IsValidID(_local_company)) return nullptr;

	CloseWindowByClass(WindowClass::BuildToolbar);
	return AllocateWindowDescFront<BuildAirToolbarWindow>(_air_toolbar_desc, TransportType::Air);
}
