/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_cmd.h Commands that make and change lines (DESIGN.md Lines and timetables). */

#ifndef PEEPS_PEEP_LINE_CMD_H
#define PEEPS_PEEP_LINE_CMD_H

#include "../command_type.h"
#include "peep_line.h"
#include "peep_line_name.h"

DEF_CMD_TUPLE_NT(Commands::MakeLine,          CmdMakeLine,          {}, CommandType::RouteManagement, CmdDataT<VehicleID>)
DEF_CMD_TUPLE_NT(Commands::DeleteLine,        CmdDeleteLine,        {}, CommandType::RouteManagement, CmdDataT<LineID>)
DEF_CMD_TUPLE_NT(Commands::EditLineDeparture, CmdEditLineDeparture, {}, CommandType::RouteManagement, CmdDataT<LineID, LineDays, uint8_t, bool, uint16_t>)
DEF_CMD_TUPLE_NT(Commands::SetLineWindow,     CmdSetLineWindow,     {}, CommandType::RouteManagement, CmdDataT<LineID, LineDays, uint16_t, uint16_t>)
DEF_CMD_TUPLE_NT(Commands::LineVehicle,       CmdLineVehicle,       CMD_NO_TEST, CommandType::RouteManagement, CmdDataT<LineID, VehicleID, bool>)
DEF_CMD_TUPLE_NT(Commands::SetLineTimetable,  CmdSetLineTimetable,  {}, CommandType::RouteManagement, CmdDataT<LineID, LineDays, LineTimetableMode, uint16_t, bool, bool>)
DEF_CMD_TUPLE_NT(Commands::SetLineFrequency,  CmdSetLineFrequency,  {}, CommandType::RouteManagement, CmdDataT<LineID, LineDays, LinePeriod, uint16_t>)
DEF_CMD_TUPLE_NT(Commands::SetLineHours,      CmdSetLineHours,      {}, CommandType::RouteManagement, CmdDataT<LineID, LineDays, uint32_t, LinePeriod>)
DEF_CMD_TUPLE_NT(Commands::FitLineDepartures, CmdFitLineDepartures, {}, CommandType::RouteManagement, CmdDataT<LineID, uint8_t, uint16_t>)
DEF_CMD_TUPLE_NT(Commands::SetLineRoute,      CmdSetLineRoute,      {}, CommandType::RouteManagement, CmdDataT<LineID, LineShape, bool>)
DEF_CMD_TUPLE_NT(Commands::RenameLine,        CmdRenameLine,        {}, CommandType::OtherManagement, CmdDataT<LineID, std::string, uint16_t, LineNameChoice, std::string>)
DEF_CMD_TUPLE_NT(Commands::ReplaceLineFleet,  CmdReplaceLineFleet,  {}, CommandType::VehicleManagement, CmdDataT<LineID>)

/** A group move into a line's group: @p v, and with @p shared each vehicle sharing its orders, joins the line instead. */
CommandCost JoinLineByGroup(DoCommandFlags flags, GroupID group, const Vehicle *v, bool shared);

#endif /* PEEPS_PEEP_LINE_CMD_H */
