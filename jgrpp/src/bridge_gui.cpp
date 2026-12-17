/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file bridge_gui.cpp Graphical user interface for bridge construction. */

#include "stdafx.h"
#include "error.h"
#include "command_func.h"
#include "rail.h"
#include "road.h"
#include "strings_func.h"
#include "window_func.h"
#include "sound_func.h"
#include "gfx_func.h"
#include "tunnelbridge.h"
#include "core/geometry_func.hpp"
#include "tunnelbridge_cmd.h"
#include "tunnelbridge_map.h"
#include "road_gui.h"
#include "tilehighlight_func.h"
#include "settings_type.h"

#include "widgets/bridge_widget.h"

#include "table/strings.h"

#include "safeguards.h"

/** The type of the last built rail bridge */
static BridgeType _last_railbridge_type = INVALID_BRIDGE_TYPE;
/** The type of the last built road bridge */
static BridgeType _last_roadbridge_type = INVALID_BRIDGE_TYPE;

/**
 * Callback executed after a build Bridge CMD has been called
 *
 * @param result Whether the build succeeded
 * @param end_tile End tile of the bridge.
 * @param tile_start start tile
 * @param transport_type transport type.
 */
void CcBuildBridge(const CommandCost &result, TileIndex end_tile, TileIndex tile_start, TransportType transport_type, BridgeType bridge_type, uint8_t road_rail_type, BuildBridgeFlags build_flags)
{
	if (result.Failed()) return;
	if (_settings_client.sound.confirm) SndPlayTileFx(SND_27_CONSTRUCTION_BRIDGE, end_tile);

	if (transport_type == TransportType::Road) {
		DiagDirection end_direction = ReverseDiagDir(GetTunnelBridgeDirection(end_tile));
		ConnectRoadToStructure(end_tile, end_direction);

		DiagDirection start_direction = ReverseDiagDir(GetTunnelBridgeDirection(tile_start));
		ConnectRoadToStructure(tile_start, start_direction);
	}

	if (transport_type == TransportType::Rail) {
		StoreRailPlacementEndpoints(tile_start, end_tile, (TileX(tile_start) == TileX(end_tile)) ? TRACK_Y : TRACK_X, false);
	}
}

/** The road bridge type the player last built. A road drag across motorway builds it too. */
BridgeType GetLastRoadBridgeType()
{
	return _last_roadbridge_type;
}

/** Window class for handling the bridge-build GUI. */
class BuildBridgeWindow : public Window {
private:
	TileIndex start_tile = INVALID_TILE;
	TileIndex end_tile = INVALID_TILE;
	TransportType transport_type = TransportType::Invalid;
	uint8_t road_rail_type = 0;
	std::vector<BridgeType> bridges{}; ///< The bridges that span the drag.
	Money cost = 0; ///< What any of them costs here, since a look changes no price.
	int icon_width = 0; ///< Scaled width of the the bridge icon sprite.
	uint columns = 1; ///< Columns the list takes to fit between the toolbar and the status bar.

	/** Where the list draws its bridge at @p index, filling one column after the other. */
	Rect GetBridgeRect(const Rect &list, size_t index) const
	{
		const size_t rows = CeilDiv(static_cast<uint>(this->bridges.size()), this->columns);
		const int column = static_cast<int>(index / rows);
		const int row = static_cast<int>(index % rows);
		const int width = list.Width() / static_cast<int>(this->columns);
		const bool rtl = _current_text_dir == TD_RTL;
		const Rect first = list.WithWidth(width, rtl).WithHeight(this->resize.step_height);
		return first.Translate(rtl ? -column * width : column * width, row * this->resize.step_height);
	}

	void BuildBridge(BridgeType type)
	{
		switch (this->transport_type) {
			case TransportType::Rail: _last_railbridge_type = type; break;
			case TransportType::Road: _last_roadbridge_type = type; break;
			default: break;
		}
		Command<Commands::BuildBridge>::Post(STR_ERROR_CAN_T_BUILD_BRIDGE_HERE, CommandCallback::BuildBridge,
					this->end_tile, this->start_tile, this->transport_type, type, this->road_rail_type, BuildBridgeFlags::None);
	}

public:
	BuildBridgeWindow(WindowDesc &desc, TileIndex start, TileIndex end, TransportType transport_type, uint8_t road_rail_type, std::vector<BridgeType> &&bridges, Money cost) : Window(desc),
		start_tile(start),
		end_tile(end),
		transport_type(transport_type),
		road_rail_type(road_rail_type),
		bridges(std::move(bridges)),
		cost(cost)
	{
		this->CreateNestedTree();
		this->FinishInitNested(transport_type); // Initializes 'this->icon_width'.

		this->parent = FindWindowById(WindowClass::BuildToolbar, transport_type);
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget != WID_BBS_CAPTION) return this->Window::GetWidgetString(widget, stringid);
		const StringID caption = this->transport_type == TransportType::Road ? STR_SELECT_ROAD_BRIDGE_CAPTION : STR_SELECT_RAIL_BRIDGE_CAPTION;
		if (_game_mode == GameMode::Editor) return GetString(caption);
		return GetString(STR_SELECT_BRIDGE_CAPTION_COST, caption, this->cost);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_BBS_BRIDGE_LIST: {
				Dimension sprite_dim = {0, 0}; // Biggest bridge sprite dimension
				Dimension text_dim   = {0, 0}; // Biggest text dimension
				for (const BridgeType bridge_type : this->bridges) {
					const BridgeSpec *spec = GetBridgeSpec(bridge_type);
					sprite_dim = maxdim(sprite_dim, GetScaledSpriteSize(spec->sprite));
					text_dim = maxdim(text_dim, GetStringBoundingBox(spec->material));
				}
				fill.height = resize.height = std::max(sprite_dim.height, text_dim.height) + padding.height; // Max of both sizes + account for matrix edges.

				this->icon_width = sprite_dim.width; // Width of bridge icon.
				const uint count = static_cast<uint>(this->bridges.size());
				const int caption_height = GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.captiontext.Vertical();
				const int list_room = GetMainViewBottom() - GetMainViewTop() - caption_height;
				const uint rows_fitting = std::max(list_room / static_cast<int>(resize.height), 1);
				this->columns = CeilDiv(count, rows_fitting);
				this->GetWidget<NWidgetCore>(widget)->SetMatrixDimension(this->columns, 0);

				size.width = this->columns * (this->icon_width + WidgetDimensions::scaled.hsep_normal + text_dim.width + padding.width);
				size.height = CeilDiv(count, this->columns) * resize.height;
				break;
			}
		}
	}

	Point OnInitialPosition(int16_t sm_width, int16_t sm_height, int window_number) override
	{
		/* Position the window so hopefully the first bridge from the list is under the mouse pointer. */
		NWidgetBase *list = this->GetWidget<NWidgetBase>(WID_BBS_BRIDGE_LIST);
		Point corner; // point of the top left corner of the window.
		const int top = GetMainViewTop();
		corner.y = Clamp(_cursor.pos.y - list->pos_y - 5, top, std::max(top, GetMainViewBottom() - sm_height));
		corner.x = Clamp(_cursor.pos.x - list->pos_x - 5, 0, std::max(0, _screen.width - sm_width));
		return corner;
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		switch (widget) {
			case WID_BBS_BRIDGE_LIST: {
				const bool rtl = _current_text_dir == TD_RTL;
				for (size_t i = 0; i < this->bridges.size(); i++) {
					const Rect tr = this->GetBridgeRect(r, i).Shrink(WidgetDimensions::scaled.matrix);
					const BridgeSpec *spec = GetBridgeSpec(this->bridges[i]);
					DrawSpriteIgnorePadding(spec->sprite, spec->pal, tr.WithWidth(this->icon_width, rtl), {AlignmentH::Centre, AlignmentV::Bottom});
					const Rect name_rect = tr.Indent(this->icon_width + WidgetDimensions::scaled.hsep_normal, rtl);
					DrawString(name_rect.left, name_rect.right, CentreBounds(name_rect.top, name_rect.bottom, GetCharacterHeight(FontSize::Normal)), spec->material, TextColour::Gold);
				}
				break;
			}
		}
	}

	EventState OnKeyPress(char32_t key, uint16_t keycode) override
	{
		const uint8_t i = keycode - '1';
		if (i < 9 && i < this->bridges.size()) {
			/* Build the requested bridge */
			this->BuildBridge(this->bridges[i]);
			this->Close();
			return EventState::Handled;
		}
		return EventState::NotHandled;
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		if (widget != WID_BBS_BRIDGE_LIST) return;
		const Rect list = this->GetWidget<NWidgetBase>(widget)->GetCurrentRect();
		for (size_t i = 0; i < this->bridges.size(); i++) {
			if (!this->GetBridgeRect(list, i).Contains(pt)) continue;
			this->BuildBridge(this->bridges[i]);
			this->Close();
			return;
		}
	}
};

/** Widgets of the bridge gui. */
static constexpr std::initializer_list<NWidgetPart> _nested_build_bridge_widgets = {
	/* Header */
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::DarkGreen),
		NWidget(WWT_CAPTION, Colours::DarkGreen, WID_BBS_CAPTION), SetStringTip(STR_SELECT_RAIL_BRIDGE_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
	EndContainer(),

	NWidget(WWT_MATRIX, Colours::DarkGreen, WID_BBS_BRIDGE_LIST), SetFill(1, 0), SetMatrixDataTip(1, 0),
};

/** Window definition for the rail bridge selection window. */
static WindowDesc _build_bridge_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, nullptr, 0, 0,
	WindowClass::BuildBridge, WindowClass::BuildToolbar,
	WindowDefaultFlag::Construction,
	_nested_build_bridge_widgets
);

/**
 * Prepare the data for the build a bridge window.
 *  If we can't build a bridge under the given conditions
 *  show an error message.
 *
 * @param start The start tile of the bridge
 * @param end The end tile of the bridge
 * @param transport_type The transport type
 * @param road_rail_type The road/rail type
 */
void ShowBuildBridgeWindow(TileIndex start, TileIndex end, TransportType transport_type, uint8_t road_rail_type)
{
	CloseWindowByClass(WindowClass::BuildBridge);

	/* The bridge length without ramps. */
	const uint bridge_len = GetTunnelBridgeLength(start, end);

	/* If Ctrl is being pressed, check whether the last bridge built is available
	 * If so, return this bridge type. Otherwise continue normally.
	 * We store bridge types for each transport type, so we have to check for
	 * the transport type beforehand.
	 */
	BridgeType last_bridge_type = 0;
	switch (transport_type) {
		case TransportType::Road: last_bridge_type = _last_roadbridge_type; break;
		case TransportType::Rail: last_bridge_type = _last_railbridge_type; break;
		default: break; // water ways and air routes don't have bridge types
	}
	if (_ctrl_pressed && CheckBridgeAvailability(last_bridge_type, bridge_len).Succeeded()) {
		Command<Commands::BuildBridge>::Post(STR_ERROR_CAN_T_BUILD_BRIDGE_HERE, CommandCallback::BuildBridge, end, start, transport_type, last_bridge_type, road_rail_type, BuildBridgeFlags::None);
		return;
	}

	/* only query bridge building possibility once, result is the same for all bridges,
	 * unless the result is bridge too low for station or pillars obstruct station, in which case it is bridge-type dependent.
	 * returns CMD_ERROR on failure, and price on success */
	CommandCost ret = Command<Commands::BuildBridge>::Do(CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildBridge>()).Set(DoCommandFlag::QueryCost), end, start, transport_type, 0, road_rail_type, BuildBridgeFlags::None);

	auto is_per_bridge_type_error_string = [](StringID error_msg) -> bool {
		switch (error_msg.base()) {
			case STR_ERROR_BRIDGE_PILLARS_OBSTRUCT_STATION.base():
			case STR_ERROR_BRIDGE_PILLARS_OBSTRUCT_LOCKS.base():
			case STR_ERROR_BRIDGE_PILLARS_OBSTRUCT_TRAIN_DEPOT.base():
			case STR_ERROR_BRIDGE_PILLARS_OBSTRUCT_ROADVEH_DEPOT.base():
			case STR_ERROR_BRIDGE_PILLARS_OBSTRUCT_SHIP_DEPOT.base():
				return true;

			default:
				return false;
		}
	};

	const bool query_per_bridge_type = ret.Failed() && is_per_bridge_type_error_string(ret.GetErrorMessage());

	std::vector<BridgeType> bridges;
	Money cost = 0;
	if (ret.Succeeded() || query_per_bridge_type) {
		/* check which bridges can be built */
		const uint tot_bridgedata_len = bridge_len + 2;

		Money infra_cost = 0;
		switch (transport_type) {
			case TransportType::Road: {
				/* In case we add a new road type as well, we must be aware of those costs. */
				RoadType road_rt = INVALID_ROADTYPE;
				RoadType tram_rt = INVALID_ROADTYPE;
				if (IsBridgeTile(start)) {
					road_rt = GetRoadTypeRoad(start);
					tram_rt = GetRoadTypeTram(start);
				}
				const RoadType built_rt = GetRebuiltBridgeRoadType(start, end, static_cast<RoadType>(road_rail_type));
				if (RoadTypeIsRoad(built_rt)) {
					road_rt = built_rt;
				} else {
					tram_rt = built_rt;
				}

				if (road_rt != INVALID_ROADTYPE) infra_cost += (bridge_len + 2) * 2 * RoadBuildCost(road_rt);
				if (tram_rt != INVALID_ROADTYPE) infra_cost += (bridge_len + 2) * 2 * RoadBuildCost(tram_rt);

				break;
			}
			case TransportType::Rail: infra_cost = (bridge_len + 2) * RailBuildCost((RailType)road_rail_type); break;
			default: break;
		}

		Money site_cost = ret.GetCost();
		for (BridgeType bridge_type = 0; bridge_type != MAX_BRIDGES; bridge_type++) {
			if (CheckBridgeAvailability(bridge_type, bridge_len).Failed()) continue;
			/* Re-check bridge building possibility if initial bridge building query indicated a bridge type dependent failure */
			if (query_per_bridge_type) {
				const CommandCost type_ret = Command<Commands::BuildBridge>::Do(CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildBridge>()).Set(DoCommandFlag::QueryCost), end, start, transport_type, bridge_type, road_rail_type, BuildBridgeFlags::None);
				if (type_ret.Failed()) continue;
				site_cost = type_ret.GetCost();
			}
			/* Add to terraforming & bulldozing costs the cost of the
			 * bridge itself (not computed with DoCommandFlag::QueryCost) */
			cost = site_cost + (((int64_t)tot_bridgedata_len * _price[Price::BuildBridge] * GetBridgeSpec(bridge_type)->price) >> 8) + infra_cost;
			bridges.push_back(bridge_type);
		}
	}

	if (bridges.empty()) {
		ShowErrorMessage(GetEncodedString(STR_ERROR_CAN_T_BUILD_BRIDGE_HERE), TileX(end) * TILE_SIZE, TileY(end) * TILE_SIZE, ret);
		return;
	}
	new BuildBridgeWindow(_build_bridge_desc, start, end, transport_type, road_rail_type, std::move(bridges), cost);
}
