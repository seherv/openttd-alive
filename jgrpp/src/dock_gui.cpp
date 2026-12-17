/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file dock_gui.cpp GUI to create amazing water objects. */

#include "stdafx.h"
#include "terraform_gui.h"
#include "window_gui.h"
#include "station_cmd.h"
#include "station_gui.h"
#include "station_map.h"
#include "command_func.h"
#include "water.h"
#include "water_map.h"
#include "window_func.h"
#include "vehicle_func.h"
#include "sound_func.h"
#include "viewport_func.h"
#include "gfx_func.h"
#include "company_func.h"
#include "coverage_view.h"
#include "depth_view.h"
#include "slope_func.h"
#include "tilehighlight_func.h"
#include "company_base.h"
#include "hotkeys.h"
#include "gui.h"
#include "zoom_func.h"
#include "tunnelbridge_cmd.h"
#include "water_cmd.h"
#include "waypoint_cmd.h"
#include "peeps/peep_dredge.h"
#include "peeps/peep_dredge_cmd.h"
#include "core/backup_type.hpp"
#include "core/math_func.hpp"
#include "dropdown_type.h"
#include "dropdown_common_type.h"
#include "dropdown_func.h"
#include "strings_func.h"

#include "widgets/dock_widget.h"

#include "table/sprites.h"
#include "table/strings.h"

#include "safeguards.h"

static void ShowBuildDockStationPicker(Window *parent);
static void ShowBuildDocksDepotPicker(Window *parent);
Window *ShowBuildDocksToolbar();
Window *ShowBuildDocksScenToolbar();

static Axis _ship_depot_direction;

void CcBuildDocks(const CommandCost &result, TileIndex tile)
{
	if (result.Failed()) return;

	if (_settings_client.sound.confirm) SndPlayTileFx(SND_02_CONSTRUCTION_WATER, tile);
	if (!_settings_client.gui.persistent_buildingtools) ResetObjectToPlace();
}

void CcPlaySound_CONSTRUCTION_WATER(const CommandCost &result, TileIndex tile)
{
	if (result.Succeeded() && _settings_client.sound.confirm) SndPlayTileFx(SND_02_CONSTRUCTION_WATER, tile);
}


/**
 * Gets the other end of the aqueduct, if possible.
 * @param      tile_from The begin tile for the aqueduct.
 * @param[out] tile_to   The tile till where to show a selection for the aqueduct.
 * @return The other end of the aqueduct, or otherwise a tile in line with the aqueduct to cause the right error message.
 */
static TileIndex GetOtherAqueductEnd(TileIndex tile_from, TileIndex *tile_to = nullptr)
{
	auto [slope, z] = GetTileSlopeZ(tile_from);
	DiagDirection dir = GetInclinedSlopeDirection(slope);

	/* If the direction isn't right, just return the next tile so the command
	 * complains about the wrong slope instead of the ends not matching up.
	 * Make sure the coordinate is always a valid tile within the map, so we
	 * don't go "off" the map. That would cause the wrong error message. */
	if (!IsValidDiagDirection(dir)) return TileAddXY(tile_from, TileX(tile_from) > 2 ? -1 : 1, 0);

	/* Direction the aqueduct is built to. */
	TileIndexDiff offset = TileOffsByDiagDir(ReverseDiagDir(dir));
	/* The maximum length of the aqueduct. */
	int max_length = std::min<int>(_settings_game.construction.max_bridge_length, DistanceFromEdgeDir(tile_from, ReverseDiagDir(dir)) - 1);

	TileIndex endtile = tile_from;
	for (int length = 0; IsValidTile(endtile) && TileX(endtile) != 0 && TileY(endtile) != 0; length++) {
		endtile = TileAdd(endtile, offset);

		if (length > max_length) break;

		if (GetTileMaxZ(endtile) > z) {
			if (tile_to != nullptr) *tile_to = endtile;
			break;
		}
	}

	return endtile;
}

/**
 * Build quay or pier pieces along a drag, after the station join pick when Ctrl is held.
 * @param start The tile the drag began on.
 * @param end The tile it ended on.
 * @param kind The piece to build.
 */
static void PlaceDockPieces(TileIndex start, TileIndex end, DockPiece kind)
{
	const TileIndex for_tile = NearestReachedIndustryTile(TileArea(start, end));
	/* A terminal piece joins the station of the quay it stands behind. */
	if (IsTerminalPieceKind(kind)) {
		Command<Commands::BuildDockPieces>::Post(STR_ERROR_CAN_T_BUILD_TERMINAL_HERE, CommandCallback::BuildDocks, end, start, kind, DiagDirection::Invalid, StationID::Invalid(), false, for_tile);
		return;
	}
	const bool adjacent = _ctrl_pressed;
	const StringID error = kind == DockPiece::Pier ? STR_ERROR_CAN_T_BUILD_PIER_HERE : STR_ERROR_CAN_T_BUILD_QUAY_HERE;
	auto proc = [=](bool test, StationID to_join) -> bool {
		if (test) {
			const DoCommandFlags test_flags = CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildDockPieces>());
			return Command<Commands::BuildDockPieces>::Do(test_flags, end, start, kind, DiagDirection::Invalid, StationID::Invalid(), adjacent, for_tile).Succeeded();
		}
		return Command<Commands::BuildDockPieces>::Post(error, CommandCallback::BuildDocks, end, start, kind, DiagDirection::Invalid, to_join, adjacent, for_tile);
	};
	ShowSelectStationIfNeeded(TileArea(start, end), proc);
}

/** Widths of the dredging list's columns, shared by every row so the prices line up. */
struct DredgeListColumns {
	uint depth = 0; ///< The widest depth.
	uint price = 0; ///< The widest price, drawn right aligned.
	uint note = 0;  ///< The width of the ships mark, 0 when no row has it.
};

/** A row of the dredging list: a target depth, what digging the area to it costs, and the mark of the depth the company's ships need. */
class DropDownDredgeRow : public DropDownListItem {
	std::string depth;
	std::string price;
	std::string note;
	DredgeListColumns columns;

public:
	DropDownDredgeRow(std::string &&depth, std::string &&price, std::string &&note, const DredgeListColumns &columns, int result, bool masked) :
			DropDownListItem(result, masked), depth(std::move(depth)), price(std::move(price)), note(std::move(note)), columns(columns) {}

	uint Height() const override { return GetCharacterHeight(FontSize::Normal); }

	uint Width() const override
	{
		const uint gap = WidgetDimensions::scaled.hsep_wide;
		return this->columns.depth + gap + this->columns.price + (this->columns.note > 0 ? gap + this->columns.note : 0);
	}

	void Draw(const Rect &full, const Rect &r, bool sel, int click_result, Colours bg_colour) const override
	{
		const bool rtl = _current_text_dir == TD_RTL;
		const int gap = WidgetDimensions::scaled.hsep_wide;
		const ExtendedTextColour colour = this->GetColour(sel);
		const Rect depth_rect = r.WithWidth(this->columns.depth, rtl);
		const Rect price_rect = r.Indent(this->columns.depth + gap, rtl).WithWidth(this->columns.price, rtl);
		const Rect note_rect = r.Indent(this->columns.depth + gap + this->columns.price + gap, rtl);
		DrawString(depth_rect.CentreToHeight(this->Height()), this->depth, colour, AlignmentH::End);
		DrawString(price_rect.CentreToHeight(this->Height()), this->price, colour, AlignmentH::End);
		if (!this->note.empty()) DrawString(note_rect.CentreToHeight(this->Height()), this->note, colour, AlignmentH::Start);
		this->DropDownListItem::Draw(full, r, sel, click_result, bg_colour);
	}
};

/**
 * The depths the dredging list offers for an area: each whole metre deeper than its shallowest water up to 14 m, then
 * the deepest target, and the depth the company's ships need when that is no whole metre.
 */
static std::vector<uint8_t> DredgeListTargets(const PeepDredgeCounts &counts, uint8_t ships_need)
{
	std::vector<uint8_t> targets;
	if (counts.shallowest >= DREDGE_TARGET_MAX) return targets;
	for (uint target = (counts.shallowest / 10 + 1) * 10; target < DREDGE_TARGET_MAX; target += 10) targets.push_back(static_cast<uint8_t>(target));
	targets.push_back(DREDGE_TARGET_MAX);
	const bool ships_row = ships_need > counts.shallowest && IsDredgeTarget(ships_need) && ships_need % 10 != 0 && ships_need != DREDGE_TARGET_MAX;
	if (ships_row) targets.insert(std::ranges::lower_bound(targets, ships_need), ships_need);
	return targets;
}

/**
 * Open the dredging list at the cursor for the area a drag of @p w covered, or post the command at once when no depth
 * digs anything, so its refusal says why. Reads game state for display only.
 * @param w The waterways toolbar, which gets the pick.
 * @param start The tile the drag began on.
 * @param end The tile it ended on.
 * @return Whether the list opened.
 */
static bool ShowDredgeList(Window *w, TileIndex start, TileIndex end)
{
	const PeepDredgeCounts counts = CountDredgeArea(_local_company, start, end);
	const uint8_t ships_need_raw = PeepCompanyShipsNeed(_local_company);
	const uint8_t ships_need = static_cast<uint8_t>(std::min<uint>(Ceil(ships_need_raw, DREDGE_TARGET_STEP), DREDGE_TARGET_MAX));
	const std::vector<uint8_t> targets = DredgeListTargets(counts, ships_need);
	if (targets.empty()) {
		Command<Commands::DredgeWater>::Post(STR_ERROR_CAN_T_DREDGE_HERE, CommandCallback::PlaySound_CONSTRUCTION_WATER, end, start, DREDGE_TARGET_MAX);
		return false;
	}

	struct Row {
		uint8_t target;
		std::string depth;
		std::string price;
		bool masked;
	};
	const Money available = GetAvailableMoney(_local_company);
	const Company *company = Company::GetIfValid(_local_company);
	const uint limit = company == nullptr ? 0 : GB(company->terraform_limit, 16, 16);
	std::vector<Row> rows;
	DredgeListColumns columns;
	const std::string note = GetString(STR_DREDGE_LIST_YOUR_SHIPS);
	for (const uint8_t target : targets) {
		const Money price = PeepDredgeAreaPrice(counts, target);
		const bool masked = price > available || PeepDredgeTiles(counts, target) > limit;
		Row row{target, GetString(STR_DREDGE_LIST_DEPTH, target, 1), GetString(STR_JUST_CURRENCY_LONG, price), masked};
		columns.depth = std::max(columns.depth, GetStringBoundingBox(row.depth).width);
		columns.price = std::max(columns.price, GetStringBoundingBox(row.price).width);
		if (target == ships_need) columns.note = GetStringBoundingBox(note).width;
		rows.push_back(std::move(row));
	}

	DropDownList list;
	const uint tiles = PeepDredgeTiles(counts, DREDGE_TARGET_MAX);
	list.push_back(std::make_unique<DropDownUnselectable<DropDownString<DropDownListItem>>>(GetString(STR_DREDGE_LIST_HEADER, tiles), -1));
	list.push_back(std::make_unique<DropDownDivider<DropDownListItem>>(-1));
	for (Row &row : rows) {
		std::string row_note = row.target == ships_need ? note : std::string{};
		list.push_back(std::make_unique<DropDownDredgeRow>(std::move(row.depth), std::move(row.price), std::move(row_note), columns, row.target, row.masked));
	}
	/* The list places itself by a rect in its parent's coordinates. It opens under the cursor sprite, as a tooltip does, so the
	 * sprite hides no text, or over it where the screen ends. */
	const Point cursor{_cursor.pos.x - w->left, _cursor.pos.y - w->top};
	const int sprite_top = cursor.y + _cursor.total_offs.y;
	const Rect at{cursor.x, sprite_top, cursor.x, sprite_top + _cursor.total_size.y};
	const Colours colour = w->GetWidget<NWidgetCore>(WID_DT_DREDGE)->colour;
	ShowDropDownListAt(w, std::move(list), -1, WID_DT_DREDGE, at, colour, DropDownOption::Released);
	return true;
}

/** The piece a quay, pier or terminal button builds. */
static std::optional<DockPiece> PieceOfWidget(WidgetID widget)
{
	switch (widget) {
		case WID_DT_QUAY: return DockPiece::Quay;
		case WID_DT_PIER: return DockPiece::Pier;
		case WID_DT_CRANES: return DockPiece::Cranes;
		case WID_DT_SILOS: return DockPiece::Silos;
		case WID_DT_TANK_FARM: return DockPiece::TankFarm;
		case WID_DT_PASSENGER_TERMINAL: return DockPiece::Passengers;
		default: return std::nullopt;
	}
}

/** Toolbar window for constructing water infrastructure. */
struct BuildDocksToolbarWindow : Window {
	WidgetID last_clicked_widget = INVALID_WIDGET; ///< Contains the last widget that has been clicked on this toolbar.
	bool remove = false;                           ///< Whether the quay and pier buttons remove.
	std::pair<TileIndex, TileIndex> dredge_area{INVALID_TILE, INVALID_TILE}; ///< The start and end tiles of the last dredging drag, which the depth list digs.
	bool dredge_area_held = false; ///< Whether this toolbar holds the tile highlight on the dragged area while the depth list is open.

	/** Hold the dragged area's outline on the map while the depth list prices it, or let the highlight follow the cursor again. */
	void HoldDredgeArea(bool hold)
	{
		if (this->dredge_area_held == hold) return;
		this->dredge_area_held = hold;
		_thd.freeze = hold;
	}

	BuildDocksToolbarWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		this->invalidation_policy = WindowInvalidationPolicy::QueueSingle;
		this->CreateNestedTree();
		if (_game_mode != GameMode::Editor) {
			this->GetWidget<NWidgetStacked>(WID_DT_RIVER_SEL)->SetDisplayedPlane(_settings_game.construction.enable_build_river ? 0 : SZSP_NONE);
		}
		this->FinishInitNested(window_number);
		if (this->HasPieces()) this->DisableWidget(WID_DT_REMOVE);
		this->OnInvalidateData();
		if (_settings_client.gui.link_terraform_toolbar) ShowTerraformToolbar(this);
	}

	void Close([[maybe_unused]] int data = 0) override
	{
		if (_game_mode == GameMode::Normal && this->IsWidgetLowered(WID_DT_STATION)) SetViewportCatchmentStation(nullptr, true);
		if (_settings_client.gui.link_terraform_toolbar) CloseWindowById(WindowClass::ScenarioGenerateLandscape, 0, false);
		this->HoldDredgeArea(false);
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

		bool can_build = CanBuildVehicleInfrastructure(VehicleType::Ship);
		this->SetWidgetsDisabledState(!can_build,
			WID_DT_DEPOT,
			WID_DT_STATION,
			WID_DT_BUOY);
		if (this->HasPieces()) this->SetWidgetsDisabledState(!can_build, WID_DT_QUAY, WID_DT_PIER, WID_DT_CRANES, WID_DT_SILOS, WID_DT_TANK_FARM, WID_DT_PASSENGER_TERMINAL, WID_DT_DREDGE);
		if (!can_build) {
			CloseWindowById(WindowClass::BuildStation, TransportType::Water);
			CloseWindowById(WindowClass::BuildDepot, TransportType::Water);
		}

		if (_game_mode != GameMode::Editor) {
			if (!can_build) {
				/* Show in the tooltip why this button is disabled. */
				this->GetWidget<NWidgetCore>(WID_DT_DEPOT)->SetToolTip(STR_TOOLBAR_DISABLED_NO_VEHICLE_AVAILABLE);
				this->GetWidget<NWidgetCore>(WID_DT_STATION)->SetToolTip(STR_TOOLBAR_DISABLED_NO_VEHICLE_AVAILABLE);
				this->GetWidget<NWidgetCore>(WID_DT_BUOY)->SetToolTip(STR_TOOLBAR_DISABLED_NO_VEHICLE_AVAILABLE);
			} else {
				this->GetWidget<NWidgetCore>(WID_DT_DEPOT)->SetToolTip(STR_WATERWAYS_TOOLBAR_BUILD_DEPOT_TOOLTIP);
				this->GetWidget<NWidgetCore>(WID_DT_STATION)->SetToolTip(STR_WATERWAYS_TOOLBAR_BUILD_DOCK_TOOLTIP);
				this->GetWidget<NWidgetCore>(WID_DT_BUOY)->SetToolTip(STR_WATERWAYS_TOOLBAR_BUOY_TOOLTIP);
			}
		}
	}

	void SetRemove(bool remove)
	{
		this->remove = remove;
		this->SetWidgetLoweredState(WID_DT_REMOVE, remove);
		this->SetWidgetDirty(WID_DT_REMOVE);
		SetSelectionRed(remove);
	}

	/** Whether this is the game's toolbar, which has the quay and pier buttons the editor's lacks. */
	bool HasPieces() const
	{
		return this->GetWidget<NWidgetCore>(WID_DT_REMOVE) != nullptr;
	}

	bool IsPieceTool() const
	{
		if (!this->HasPieces()) return false;
		for (const WidgetID widget : {WID_DT_QUAY, WID_DT_PIER, WID_DT_CRANES, WID_DT_SILOS, WID_DT_TANK_FARM, WID_DT_PASSENGER_TERMINAL}) {
			if (this->IsWidgetLowered(widget)) return true;
		}
		return false;
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		if (widget == WID_DT_REMOVE) {
			if (this->IsWidgetDisabled(WID_DT_REMOVE)) return;
			this->SetRemove(!this->remove);
			return;
		}
		switch (widget) {
			case WID_DT_QUAY:
			case WID_DT_PIER:
			case WID_DT_CRANES:
			case WID_DT_SILOS:
			case WID_DT_TANK_FARM:
			case WID_DT_PASSENGER_TERMINAL: {
				/* Switching between the piece tools aborts the old one, which turns remove off. */
				const bool removing = this->remove;
				if (HandlePlacePushButton(this, widget, SPR_CURSOR_DOCK, HT_RECT) && removing) this->SetRemove(true);
				break;
			}

			case WID_DT_DREDGE:
				HandlePlacePushButton(this, WID_DT_DREDGE, ANIMCURSOR_LOWERLAND, HT_RECT);
				break;

			case WID_DT_CANAL: // Build canal button
				if (_game_mode == GameMode::Editor) {
					HandlePlacePushButton(this, WID_DT_CANAL, SPR_CURSOR_CANAL, HT_RECT);
				} else {
					HandlePlacePushButton(this, WID_DT_CANAL, SPR_CURSOR_CANAL, HT_RECT | HT_DIAGONAL);
				}
				break;

			case WID_DT_LOCK: // Build lock button
				HandlePlacePushButton(this, WID_DT_LOCK, SPR_CURSOR_LOCK, HT_SPECIAL);
				break;

			case WID_DT_DEMOLISH: // Demolish aka dynamite button
				HandlePlacePushButton(this, WID_DT_DEMOLISH, ANIMCURSOR_DEMOLISH, HT_RECT | HT_DIAGONAL);
				break;

			case WID_DT_DEPOT: // Build depot button
				if (HandlePlacePushButton(this, WID_DT_DEPOT, SPR_CURSOR_SHIP_DEPOT, HT_RECT)) ShowBuildDocksDepotPicker(this);
				break;

			case WID_DT_STATION: // Build station button
				if (HandlePlacePushButton(this, WID_DT_STATION, SPR_CURSOR_DOCK, HT_SPECIAL)) ShowBuildDockStationPicker(this);
				break;

			case WID_DT_BUOY: // Build buoy button
				HandlePlacePushButton(this, WID_DT_BUOY, SPR_CURSOR_BUOY, HT_RECT);
				break;

			case WID_DT_RIVER: // Build river button (in scenario editor)
				if (_game_mode != GameMode::Editor && !_settings_game.construction.enable_build_river) return;
				HandlePlacePushButton(this, WID_DT_RIVER, SPR_CURSOR_RIVER, _game_mode == GameMode::Editor ? HT_RECT | HT_DIAGONAL : HT_RECT);
				break;

			case WID_DT_BUILD_AQUEDUCT: // Build aqueduct button
				HandlePlacePushButton(this, WID_DT_BUILD_AQUEDUCT, SPR_CURSOR_AQUEDUCT, HT_SPECIAL);
				break;

			default: return;
		}
		this->last_clicked_widget = widget;
		UpdateDepthView();
		if (!this->HasPieces()) return;
		const bool piece_active = this->IsPieceTool();
		this->SetWidgetDisabledState(WID_DT_REMOVE, !piece_active);
		this->SetWidgetDirty(WID_DT_REMOVE);
		if (!piece_active && this->remove) this->SetRemove(false);
	}

	void OnPlaceObject([[maybe_unused]] Point pt, TileIndex tile) override
	{
		switch (this->last_clicked_widget) {
			case WID_DT_QUAY:
			case WID_DT_PIER:
			case WID_DT_CRANES:
			case WID_DT_SILOS:
			case WID_DT_TANK_FARM:
			case WID_DT_PASSENGER_TERMINAL:
				VpStartPlaceSizing(tile, this->remove ? VPM_X_AND_Y : VPM_X_OR_Y, DDSP_DOCK_PIECE);
				break;

			case WID_DT_CANAL: // Build canal button
				VpStartPlaceSizing(tile, VPM_X_AND_Y, DDSP_CREATE_WATER);
				break;

			case WID_DT_DREDGE:
				/* A viewport click reaches the tool before the open depth list loses focus, so it only closes the list. */
				if (HideDropDownMenu(this) >= 0) break;
				VpStartPlaceSizing(tile, VPM_X_AND_Y, DDSP_DREDGE_WATER);
				break;

			case WID_DT_LOCK: // Build lock button
				Command<Commands::BuildLock>::Post(STR_ERROR_CAN_T_BUILD_LOCKS, CommandCallback::BuildDocks, tile);
				break;

			case WID_DT_DEMOLISH: // Demolish aka dynamite button
				PlaceProc_DemolishArea(tile);
				break;

			case WID_DT_DEPOT: // Build depot button
				Command<Commands::BuildShipDepot>::Post(STR_ERROR_CAN_T_BUILD_SHIP_DEPOT, CommandCallback::BuildDocks, tile, _ship_depot_direction);
				break;

			case WID_DT_STATION: { // Build station button
				/* Determine the watery part of the dock. */
				DiagDirection dir = GetInclinedSlopeDirection(GetTileSlope(tile));
				TileIndex tile_to = (dir != DiagDirection::Invalid ? TileAddByDiagDir(tile, ReverseDiagDir(dir)) : tile);

				bool adjacent = _ctrl_pressed;
				const TileIndex for_tile = NearestReachedIndustryTile(TileArea(tile, tile_to));
				auto proc = [=](bool test, StationID to_join) -> bool {
					if (test) {
						return Command<Commands::BuildDock>::Do(CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildDock>()), tile, StationID::Invalid(), adjacent, for_tile).Succeeded();
					} else {
						return Command<Commands::BuildDock>::Post(STR_ERROR_CAN_T_BUILD_DOCK_HERE, CommandCallback::BuildDocks, tile, to_join, adjacent, for_tile);
					}
				};

				ShowSelectStationIfNeeded(TileArea(tile, tile_to), proc);
				break;
			}

			case WID_DT_BUOY: // Build buoy button
				Command<Commands::BuildBuoy>::Post(STR_ERROR_CAN_T_POSITION_BUOY_HERE, CommandCallback::BuildDocks, tile);
				break;

			case WID_DT_RIVER: // Build river button (in scenario editor)
				VpStartPlaceSizing(tile, (_game_mode == GameMode::Editor) ? VPM_X_AND_Y : VPM_X_OR_Y, DDSP_CREATE_RIVER);
				break;

			case WID_DT_BUILD_AQUEDUCT: // Build aqueduct button
				Command<Commands::BuildBridge>::Post(STR_ERROR_CAN_T_BUILD_AQUEDUCT_HERE, CommandCallback::BuildBridge, tile, GetOtherAqueductEnd(tile), TransportType::Water, 0, 0, BuildBridgeFlags::None);
				break;

			default: NOT_REACHED();
		}
	}

	void OnPlaceDrag(ViewportPlaceMethod select_method, [[maybe_unused]] ViewportDragDropSelectionProcess select_proc, [[maybe_unused]] Point pt) override
	{
		VpSelectTilesWithMethod(pt.x, pt.y, select_method);
	}

	Point OnInitialPosition(int16_t sm_width, [[maybe_unused]] int16_t sm_height, [[maybe_unused]] int window_number) override
	{
		return AlignInitialConstructionToolbar(sm_width);
	}

	void OnPlaceMouseUp([[maybe_unused]] ViewportPlaceMethod select_method, ViewportDragDropSelectionProcess select_proc, [[maybe_unused]] Point pt, TileIndex start_tile, TileIndex end_tile) override
	{
		if (pt.x != -1) {
			switch (select_proc) {
				case DDSP_DEMOLISH_AREA:
					GUIPlaceProcDragXY(select_proc, start_tile, end_tile);
					break;
				case DDSP_CREATE_WATER:
					if (_game_mode == GameMode::Editor) {
						Command<Commands::BuildCanal>::Post(STR_ERROR_CAN_T_BUILD_CANALS, CommandCallback::PlaySound_CONSTRUCTION_WATER, end_tile, start_tile, _ctrl_pressed ? WaterClass::Sea : WaterClass::Canal, false);
					} else {
						Command<Commands::BuildCanal>::Post(STR_ERROR_CAN_T_BUILD_CANALS, CommandCallback::PlaySound_CONSTRUCTION_WATER, end_tile, start_tile, WaterClass::Canal, _ctrl_pressed);
					}
					break;
				case DDSP_CREATE_RIVER:
					Command<Commands::BuildCanal>::Post(STR_ERROR_CAN_T_PLACE_RIVERS, CommandCallback::PlaySound_CONSTRUCTION_WATER, end_tile, start_tile, WaterClass::River, _ctrl_pressed);
					break;
				case DDSP_DREDGE_WATER:
					this->dredge_area = {start_tile, end_tile};
					this->HoldDredgeArea(ShowDredgeList(this, start_tile, end_tile));
					break;

				case DDSP_DOCK_PIECE: {
					const DockPiece kind = PieceOfWidget(this->last_clicked_widget).value_or(DockPiece::Quay);
					if (this->remove) {
						Command<Commands::RemoveDockPieces>::Post(STR_ERROR_CAN_T_REMOVE_DOCK_PIECE, CommandCallback::PlaySound_CONSTRUCTION_WATER, end_tile, start_tile, kind);
					} else {
						PlaceDockPieces(start_tile, end_tile, kind);
					}
					break;
				}

				default: break;
			}
		}
	}

	void OnDropdownSelect(WidgetID widget, int index, int) override
	{
		if (widget != WID_DT_DREDGE || !IsDredgeTarget(index)) return;
		const auto [start, end] = this->dredge_area;
		Command<Commands::DredgeWater>::Post(STR_ERROR_CAN_T_DREDGE_HERE, CommandCallback::PlaySound_CONSTRUCTION_WATER, end, start, static_cast<uint8_t>(index));
	}

	void OnDropdownClose(Point pt, WidgetID widget, int index, int click_result, bool instant_close) override
	{
		/* The dredging button stays lowered while its tool is in hand. */
		if (widget == WID_DT_DREDGE) {
			this->HoldDredgeArea(false);
			return;
		}
		this->Window::OnDropdownClose(pt, widget, index, click_result, instant_close);
	}

	void OnPlaceObjectAbort() override
	{
		if (_game_mode != GameMode::Editor && this->IsWidgetLowered(WID_DT_STATION)) SetViewportCatchmentStation(nullptr, true);

		/* Escape drops the tool, and the depth list with it, so no pick digs with the tool gone. */
		HideDropDownMenu(this);
		this->RaiseButtons();
		if (this->remove) this->SetRemove(false);
		if (this->HasPieces()) this->DisableWidget(WID_DT_REMOVE);

		CloseWindowById(WindowClass::BuildStation, TransportType::Water);
		CloseWindowById(WindowClass::BuildDepot, TransportType::Water);
		CloseWindowById(WindowClass::JoinStation, 0);
		CloseWindowByClass(WindowClass::BuildBridge);
	}

	void OnPlacePresize([[maybe_unused]] Point pt, TileIndex tile_from) override
	{
		TileIndex tile_to = tile_from;

		if (this->last_clicked_widget == WID_DT_BUILD_AQUEDUCT) {
			GetOtherAqueductEnd(tile_from, &tile_to);
		} else if (this->IsPieceTool()) {
			/* A quay, pier or terminal piece takes only its own tile. */
		} else {
			DiagDirection dir = GetInclinedSlopeDirection(GetTileSlope(tile_from));
			if (IsValidDiagDirection(dir)) {
				/* Locks and docks always select the tile "down" the slope. */
				tile_to = TileAddByDiagDir(tile_from, ReverseDiagDir(dir));
				/* Locks also select the tile "up" the slope. */
				if (this->last_clicked_widget == WID_DT_LOCK) tile_from = TileAddByDiagDir(tile_from, dir);
			}
		}

		VpSetPresizeRange(tile_from, tile_to);
	}

	/**
	 * Handler for global hotkeys of the BuildDocksToolbarWindow.
	 * @param hotkey Hotkey
	 * @return EventState::Handled if hotkey was accepted.
	 */
	static EventState DockToolbarGlobalHotkeys(int hotkey)
	{
		if (_game_mode != GameMode::Normal) return EventState::NotHandled;
		Window *w = ShowBuildDocksToolbar();
		if (w == nullptr) return EventState::NotHandled;
		return w->OnHotkey(hotkey);
	}

	static inline HotkeyList hotkeys{"dockstoolbar", {
		Hotkey('1', "canal", WID_DT_CANAL),
		Hotkey('2', "lock", WID_DT_LOCK),
		Hotkey('3', "demolish", WID_DT_DEMOLISH),
		Hotkey('4', "depot", WID_DT_DEPOT),
		Hotkey('5', "dock", WID_DT_STATION),
		Hotkey('6', "buoy", WID_DT_BUOY),
		Hotkey('7', "river", WID_DT_RIVER),
		Hotkey({'B', '8'}, "aqueduct", WID_DT_BUILD_AQUEDUCT),
		Hotkey('9', "quay", WID_DT_QUAY),
		Hotkey('0', "pier", WID_DT_PIER),
		Hotkey('R', "remove", WID_DT_REMOVE),
	}, DockToolbarGlobalHotkeys};
};

/**
 * Nested widget parts of docks toolbar, game version.
 * Position of #WID_DT_RIVER widget has changed.
 */
static constexpr std::initializer_list<NWidgetPart> _nested_build_docks_toolbar_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::DarkGreen),
		NWidget(WWT_CAPTION, Colours::DarkGreen), SetStringTip(STR_WATERWAYS_TOOLBAR_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_STICKYBOX, Colours::DarkGreen),
	EndContainer(),
	NWidget(NWID_HORIZONTAL_LTR),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_CANAL), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_IMG_BUILD_CANAL, STR_WATERWAYS_TOOLBAR_BUILD_CANALS_TOOLTIP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_LOCK), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_IMG_BUILD_LOCK, STR_WATERWAYS_TOOLBAR_BUILD_LOCKS_TOOLTIP),
		NWidget(WWT_PANEL, Colours::DarkGreen), SetToolbarSpacerMinimalSize(), SetFill(1, 1), EndContainer(),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_DEMOLISH), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_IMG_DYNAMITE, STR_TOOLTIP_DEMOLISH_BUILDINGS_ETC),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_DEPOT), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_IMG_SHIP_DEPOT, STR_WATERWAYS_TOOLBAR_BUILD_DEPOT_TOOLTIP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_STATION), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_IMG_SHIP_DOCK, STR_WATERWAYS_TOOLBAR_BUILD_DOCK_TOOLTIP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_QUAY), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_PORT_ICON_QUAY, STR_WATERWAYS_TOOLBAR_BUILD_QUAY_TOOLTIP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_PIER), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_PORT_ICON_PIER, STR_WATERWAYS_TOOLBAR_BUILD_PIER_TOOLTIP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_CRANES), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_PORT_ICON_CRANES, STR_WATERWAYS_TOOLBAR_BUILD_CRANES_TOOLTIP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_SILOS), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_PORT_ICON_SILOS, STR_WATERWAYS_TOOLBAR_BUILD_SILOS_TOOLTIP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_TANK_FARM), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_PORT_ICON_TANK_FARM, STR_WATERWAYS_TOOLBAR_BUILD_TANK_FARM_TOOLTIP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_PASSENGER_TERMINAL), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_PORT_ICON_PASSENGER_TERMINAL, STR_WATERWAYS_TOOLBAR_BUILD_PASSENGER_TERMINAL_TOOLTIP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_REMOVE), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_IMG_REMOVE, STR_WATERWAYS_TOOLBAR_REMOVE_PIECE_TOOLTIP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_DREDGE), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_PORT_ICON_DREDGE, STR_WATERWAYS_TOOLBAR_DREDGE_TOOLTIP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_BUOY), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_IMG_BUOY, STR_WATERWAYS_TOOLBAR_BUOY_TOOLTIP),
		NWidget(NWID_SELECTION, Colours::Invalid, WID_DT_RIVER_SEL),
			NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_RIVER), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_IMG_BUILD_RIVER, STR_WATERWAYS_TOOLBAR_CREATE_RIVER_IN_GAME_TOOLTIP),
		EndContainer(),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_BUILD_AQUEDUCT), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_IMG_AQUEDUCT, STR_WATERWAYS_TOOLBAR_BUILD_AQUEDUCT_TOOLTIP),
	EndContainer(),
};

static WindowDesc _build_docks_toolbar_desc(__FILE__, __LINE__,
	WindowPosition::Manual, "toolbar_water", 0, 0,
	WindowClass::BuildToolbar, WindowClass::None,
	WindowDefaultFlag::Construction,
	_nested_build_docks_toolbar_widgets,
	&BuildDocksToolbarWindow::hotkeys
);

/**
 * Open the build water toolbar window
 *
 * If the terraform toolbar is linked to the toolbar, that window is also opened.
 *
 * @return newly opened water toolbar, or nullptr if the toolbar could not be opened.
 */
Window *ShowBuildDocksToolbar()
{
	if (!Company::IsValidID(_local_company)) return nullptr;

	CloseWindowByClass(WindowClass::BuildToolbar);
	return AllocateWindowDescFront<BuildDocksToolbarWindow>(_build_docks_toolbar_desc, TransportType::Water);
}

/** Whether the tool in hand shows water as the depth chart: the dock, quay, pier, ship depot and dredging tools. */
bool DepthViewWanted()
{
	if (_thd.place_mode == HT_NONE) return false;
	const BuildDocksToolbarWindow *toolbar = dynamic_cast<const BuildDocksToolbarWindow *>(_thd.GetCallbackWnd());
	if (toolbar == nullptr) return false;
	switch (toolbar->last_clicked_widget) {
		case WID_DT_STATION:
		case WID_DT_QUAY:
		case WID_DT_PIER:
		case WID_DT_DEPOT:
		case WID_DT_DREDGE:
			return true;
		default:
			return false;
	}
}

/**
 * Nested widget parts of docks toolbar, scenario editor version.
 * Positions of #WID_DT_DEPOT, #WID_DT_STATION, and #WID_DT_BUOY widgets have changed.
 */
static constexpr std::initializer_list<NWidgetPart> _nested_build_docks_scen_toolbar_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::DarkGreen),
		NWidget(WWT_CAPTION, Colours::DarkGreen), SetStringTip(STR_WATERWAYS_TOOLBAR_CAPTION_SE, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_STICKYBOX, Colours::DarkGreen),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_CANAL), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_IMG_BUILD_CANAL, STR_WATERWAYS_TOOLBAR_CREATE_LAKE_TOOLTIP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_LOCK), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_IMG_BUILD_LOCK, STR_WATERWAYS_TOOLBAR_BUILD_LOCKS_TOOLTIP),
		NWidget(WWT_PANEL, Colours::DarkGreen), SetToolbarSpacerMinimalSize(), SetFill(1, 1), EndContainer(),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_DEMOLISH), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_IMG_DYNAMITE, STR_TOOLTIP_DEMOLISH_BUILDINGS_ETC),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_RIVER), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_IMG_BUILD_RIVER, STR_WATERWAYS_TOOLBAR_CREATE_RIVER_TOOLTIP),
		NWidget(WWT_IMGBTN, Colours::DarkGreen, WID_DT_BUILD_AQUEDUCT), SetToolbarMinimalSize(1), SetFill(0, 1), SetSpriteTip(SPR_IMG_AQUEDUCT, STR_WATERWAYS_TOOLBAR_BUILD_AQUEDUCT_TOOLTIP),
	EndContainer(),
};

/** Window definition for the build docks in scenario editor window. */
static WindowDesc _build_docks_scen_toolbar_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "toolbar_water_scen", 0, 0,
	WindowClass::ScenarioBuildToolbar, WindowClass::None,
	WindowDefaultFlag::Construction,
	_nested_build_docks_scen_toolbar_widgets
);

/**
 * Open the build water toolbar window for the scenario editor.
 *
 * @return newly opened water toolbar, or nullptr if the toolbar could not be opened.
 */
Window *ShowBuildDocksScenToolbar()
{
	return AllocateWindowDescFront<BuildDocksToolbarWindow>(_build_docks_scen_toolbar_desc, TransportType::Water);
}

/**
 * This handles canals, rivers, locks, and aqueducts by opening the toolbar.
 * For docks and buoys, it also triggers the appropriate placement tool.
 *
 * @param tile The tile that was picked.
 */
void ShowBuildDocksToolbarFromTile(TileIndex tile)
{
	BuildDocksToolbarWindow *w;

	if (_game_mode == GameMode::Editor) {
		w = static_cast<BuildDocksToolbarWindow *>(ShowBuildDocksScenToolbar());
	} else {
		w = static_cast<BuildDocksToolbarWindow *>(ShowBuildDocksToolbar());
	}
	if (w == nullptr) return;

	if (IsTileType(tile, TileType::Station)) {
		StationType station_type = GetStationType(tile);
		switch (station_type) {
			case StationType::Dock:
				if (HandlePlacePushButton(w, WID_DT_STATION, SPR_CURSOR_DOCK, HT_SPECIAL)) {
					ShowBuildDockStationPicker(w);
				}
				w->last_clicked_widget = WID_DT_STATION;
				UpdateDepthView();
				return;

			case StationType::Buoy:
				HandlePlacePushButton(w, WID_DT_BUOY, SPR_CURSOR_BUOY, HT_RECT);
				w->last_clicked_widget = WID_DT_BUOY;
				return;

			default:
				return;
		}
	}

	/* For TileType::Water tiles (canals, rivers, locks) and TileType::TunnelBridge (aqueducts),
	 * just open the toolbar without selecting a specific tool. */
}

struct BuildDocksStationWindow : public PickerWindowBase {
private:
	CoverageToolHold coverage_hold;

public:
	BuildDocksStationWindow(WindowDesc &desc, Window *parent) : PickerWindowBase(desc, parent)
	{
		this->InitNested(TransportType::Water);
		this->LowerWidget(_settings_client.gui.station_show_coverage + WID_BDSW_LT_OFF);
		this->coverage_hold.Take(CoverageTool::Station);
	}

	void Close([[maybe_unused]] int data = 0) override
	{
		this->coverage_hold.Release();
		CloseWindowById(WindowClass::JoinStation, 0);
		this->PickerWindowBase::Close();
	}

	void OnPaint() override
	{
		int rad = (_settings_game.station.modified_catchment) ? CA_DOCK : CA_UNMODIFIED;
		rad += _settings_game.station.catchment_increase;

		this->DrawWidgets();

		if (_settings_client.gui.station_show_coverage) {
			SetTileSelectCoverage(StationType::Dock, rad);
		} else {
			SetTileSelectSize(1, 1);
		}

		/* strings such as 'Size' and 'Coverage Area' */
		Rect r = this->GetWidget<NWidgetBase>(WID_BDSW_ACCEPTANCE)->GetCurrentRect();
		if (!IsRectDrawn(_cur_dpi, r)) return;
		const int bottom = r.bottom;
		r.bottom = INT_MAX; // Allow overflow as we want to know the required height.
		r.top = DrawStationCoverageAreaText(r, SCT_ALL, rad, false, StationType::Dock) + WidgetDimensions::scaled.vsep_normal;
		r.top = DrawStationCoverageAreaText(r, SCT_ALL, rad, true, StationType::Dock);
		/* Resize background if the window is too small.
		 * Never make the window smaller to avoid oscillating if the size change affects the acceptance.
		 * (This is the case, if making the window bigger moves the mouse into the window.) */
		if (r.top > bottom) {
			ResizeWindow(this, 0, r.top - bottom, false);
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_BDSW_LT_OFF:
			case WID_BDSW_LT_ON:
				this->RaiseWidget(_settings_client.gui.station_show_coverage + WID_BDSW_LT_OFF);
				SetStationShowCoverage(widget != WID_BDSW_LT_OFF);
				this->LowerWidget(_settings_client.gui.station_show_coverage + WID_BDSW_LT_OFF);
				SndClickBeep();
				this->SetDirty();
				SetViewportCatchmentStation(nullptr, true);
				break;
		}
	}

	void OnRealtimeTick([[maybe_unused]] uint delta_ms) override
	{
		CheckRedrawStationCoverage(this);
	}
};

/** Nested widget parts of a build dock station window. */
static constexpr std::initializer_list<NWidgetPart> _nested_build_dock_station_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::DarkGreen),
		NWidget(WWT_CAPTION, Colours::DarkGreen), SetStringTip(STR_STATION_BUILD_DOCK_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::DarkGreen, WID_BDSW_BACKGROUND),
		NWidget(NWID_VERTICAL), SetPIP(0, WidgetDimensions::unscaled.vsep_normal, 0), SetPadding(WidgetDimensions::unscaled.picker),
			NWidget(NWID_VERTICAL), SetPIP(0, WidgetDimensions::unscaled.vsep_picker, 0),
				NWidget(WWT_LABEL, Colours::Invalid, WID_BDSW_INFO), SetStringTip(STR_STATION_BUILD_COVERAGE_AREA_TITLE), SetFill(1, 0),
				NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize), SetPIP(14, 0, 14),
					NWidget(WWT_TEXTBTN, Colours::Grey, WID_BDSW_LT_OFF), SetMinimalSize(60, 12), SetFill(1, 0), SetStringTip(STR_STATION_BUILD_COVERAGE_OFF, STR_STATION_BUILD_COVERAGE_AREA_OFF_TOOLTIP),
					NWidget(WWT_TEXTBTN, Colours::Grey, WID_BDSW_LT_ON), SetMinimalSize(60, 12), SetFill(1, 0), SetStringTip(STR_STATION_BUILD_COVERAGE_ON, STR_STATION_BUILD_COVERAGE_AREA_ON_TOOLTIP),
				EndContainer(),
			EndContainer(),
			NWidget(WWT_EMPTY, Colours::Invalid, WID_BDSW_ACCEPTANCE), SetResize(0, 1), SetMinimalTextLines(2, WidgetDimensions::unscaled.vsep_normal),
		EndContainer(),
	EndContainer(),
};

/** Window definition for the dock building window. */
static WindowDesc _build_dock_station_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, nullptr, 0, 0,
	WindowClass::BuildStation, WindowClass::BuildToolbar,
	WindowDefaultFlag::Construction,
	_nested_build_dock_station_widgets
);

static void ShowBuildDockStationPicker(Window *parent)
{
	new BuildDocksStationWindow(_build_dock_station_desc, parent);
}

struct BuildDocksDepotWindow : public PickerWindowBase {
private:
	static void UpdateDocksDirection()
	{
		if (_ship_depot_direction != Axis::X) {
			SetTileSelectSize(1, 2);
		} else {
			SetTileSelectSize(2, 1);
		}
	}

public:
	BuildDocksDepotWindow(WindowDesc &desc, Window *parent) : PickerWindowBase(desc, parent)
	{
		this->InitNested(TransportType::Water);
		this->LowerWidget(WID_BDD_X + _ship_depot_direction);
		UpdateDocksDirection();
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_BDD_X:
			case WID_BDD_Y:
				size.width  = ScaleGUITrad(96) + WidgetDimensions::scaled.fullbevel.Horizontal();
				size.height = ScaleGUITrad(64) + WidgetDimensions::scaled.fullbevel.Vertical();
				break;
		}
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		DrawPixelInfo tmp_dpi;

		switch (widget) {
			case WID_BDD_X:
			case WID_BDD_Y: {
				Axis axis = widget == WID_BDD_X ? Axis::X : Axis::Y;

				Rect ir = r.Shrink(WidgetDimensions::scaled.bevel);
				if (FillDrawPixelInfo(&tmp_dpi, ir)) {
					AutoRestoreBackup dpi_backup(_cur_dpi, &tmp_dpi);
					int x = (ir.Width()  - ScaleSpriteTrad(96)) / 2;
					int y = (ir.Height() - ScaleSpriteTrad(64)) / 2;
					int x1 = ScaleSpriteTrad(63);
					int x2 = ScaleSpriteTrad(31);
					DrawShipDepotSprite(x + (axis == Axis::X ? x1 : x2), y + ScaleSpriteTrad(17), axis, DepotPart::North);
					DrawShipDepotSprite(x + (axis == Axis::X ? x2 : x1), y + ScaleSpriteTrad(33), axis, DepotPart::South);
				}
				break;
			}
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_BDD_X:
			case WID_BDD_Y:
				this->RaiseWidget(WID_BDD_X + _ship_depot_direction);
				_ship_depot_direction = (widget == WID_BDD_X ? Axis::X : Axis::Y);
				this->LowerWidget(WID_BDD_X + _ship_depot_direction);
				SndClickBeep();
				UpdateDocksDirection();
				this->SetDirty();
				break;
		}
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_build_docks_depot_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::DarkGreen),
		NWidget(WWT_CAPTION, Colours::DarkGreen), SetStringTip(STR_DEPOT_BUILD_SHIP_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::DarkGreen, WID_BDD_BACKGROUND),
		NWidget(NWID_HORIZONTAL_LTR), SetPIP(0, WidgetDimensions::unscaled.hsep_normal, 0), SetPIPRatio(1, 0, 1), SetPadding(WidgetDimensions::unscaled.picker),
			NWidget(WWT_TEXTBTN, Colours::Grey, WID_BDD_X), SetToolTip(STR_DEPOT_BUILD_SHIP_ORIENTATION_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Grey, WID_BDD_Y), SetToolTip(STR_DEPOT_BUILD_SHIP_ORIENTATION_TOOLTIP),
		EndContainer(),
		NWidget(NWID_SPACER), SetMinimalSize(0, 3),
	EndContainer(),
};

/** Window definition for the ship depot window. */
static WindowDesc _build_docks_depot_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, nullptr, 0, 0,
	WindowClass::BuildDepot, WindowClass::BuildToolbar,
	WindowDefaultFlag::Construction,
	_nested_build_docks_depot_widgets
);


static void ShowBuildDocksDepotPicker(Window *parent)
{
	new BuildDocksDepotWindow(_build_docks_depot_desc, parent);
}


void InitializeDockGui()
{
	_ship_depot_direction = Axis::X;
}
