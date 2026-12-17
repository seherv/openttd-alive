/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file tunnelbridge_cmd.h Command definitions related to tunnels and bridges. */

#ifndef TUNNELBRIDGE_CMD_H
#define TUNNELBRIDGE_CMD_H

#include "command_type.h"
#include "transport_type.h"
#include "bridge.h"
#include "rail_type.h"

enum class BuildBridgeFlags : uint8_t {
	None                  = 0,         ///< No flag set.
	ScriptCommand         = (1U << 0), ///< This is a script command, disable functionality inappropriate for scripts.
};
DECLARE_ENUM_AS_BIT_SET(BuildBridgeFlags)

/** Most tiles between a sunk tunnel's portals: enough to pass the ring of houses round a city station, too few to cross a city (DESIGN.md Seeing the trains). */
static constexpr int SUNK_TUNNEL_MAX_LENGTH = 20;
/** What a sunk tunnel tile costs, portals included, in units of #Price::BuildTunnel: 15 tiles cost 3 times clearing a 2 by 15 strip of centre houses (DESIGN.md Sunk tunnels). */
static constexpr int SUNK_TUNNEL_PRICE_FACTOR = 4;

DEF_CMD_TUPLE(Commands::BuildBridge, CmdBuildBridge, CMD_DEITY | CMD_NO_WATER | CMD_AUTO, CommandType::LandscapeConstruction, CmdDataT<TileIndex, TransportType, BridgeType, uint8_t, BuildBridgeFlags>)
DEF_CMD_TUPLE(Commands::BuildTunnel, CmdBuildTunnel,                CMD_DEITY | CMD_AUTO, CommandType::LandscapeConstruction, CmdDataT<TransportType, uint8_t>)
DEF_CMD_TUPLE(Commands::BuildSunkTunnel, CmdBuildSunkTunnel,        CMD_AUTO, CommandType::LandscapeConstruction, CmdDataT<TileIndex, RailType>)

#endif /* TUNNELBRIDGE_CMD_H */
