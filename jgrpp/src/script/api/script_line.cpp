/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file script_line.cpp Implementation of ScriptLine. */

#include "../../stdafx.h"
#include "script_line.hpp"
#include "script_group.hpp"
#include "../script_instance.hpp"
#include "../../company_base.h"
#include "../../group.h"
#include "../../vehicle_base.h"
#include "../../peeps/peep_line_cmd.h"

#include "../../safeguards.h"

/* static */ bool ScriptLine::IsValidLine(LineID line_id)
{
	EnforceDeityOrCompanyModeValid(false);
	const ::Line *line = ::Line::GetIfValid(line_id);
	return line != nullptr && line->GetOwner() == ScriptObject::GetCompany();
}

/* static */ ScriptCompany::CompanyID ScriptLine::GetOwner(LineID line_id)
{
	const ::Line *line = ::Line::GetIfValid(line_id);
	if (line == nullptr) return ScriptCompany::COMPANY_INVALID;
	const Owner owner = line->GetOwner();
	if (!::Company::IsValidID(owner)) return ScriptCompany::COMPANY_INVALID;
	return ScriptCompany::ToScriptCompanyID(owner);
}

/* static */ GroupID ScriptLine::GetGroup(LineID line_id)
{
	EnforcePrecondition(::GroupID::Invalid(), IsValidLine(line_id));

	return ::Line::Get(line_id)->group;
}

/* static */ LineID ScriptLine::GetLineOfGroup(GroupID group_id)
{
	EnforcePrecondition(LINE_INVALID, ScriptGroup::IsValidGroup(group_id));

	const ::Line *line = ::LineOfGroup(group_id);
	return line == nullptr ? LINE_INVALID : line->index;
}

/* static */ LineID ScriptLine::GetLineOfVehicle(VehicleID vehicle_id)
{
	EnforcePrecondition(LINE_INVALID, ScriptVehicle::IsPrimaryVehicle(vehicle_id));

	const ::Line *line = ::LineOfVehicle(::Vehicle::Get(vehicle_id));
	return line == nullptr ? LINE_INVALID : line->index;
}

/* static */ ScriptVehicle::VehicleType ScriptLine::GetVehicleType(LineID line_id)
{
	if (!IsValidLine(line_id)) return ScriptVehicle::VT_INVALID;

	return ScriptGroup::GetVehicleType(::Line::Get(line_id)->group);
}

/* static */ ScriptLine::Shape ScriptLine::GetShape(LineID line_id)
{
	if (!IsValidLine(line_id)) return SHAPE_INVALID;

	return static_cast<Shape>(::Line::Get(line_id)->shape);
}

/* static */ bool ScriptLine::IsBothWays(LineID line_id)
{
	if (!IsValidLine(line_id)) return false;

	return ::Line::Get(line_id)->both_ways;
}

/* static */ SQInteger ScriptLine::GetStopCount(LineID line_id)
{
	if (!IsValidLine(line_id)) return -1;

	return ::Line::Get(line_id)->stops.size();
}

/* static */ StationID ScriptLine::GetStop(LineID line_id, SQInteger index)
{
	EnforcePrecondition(::StationID::Invalid(), IsValidLine(line_id));
	const std::vector<::StationID> &stops = ::Line::Get(line_id)->stops;
	EnforcePrecondition(::StationID::Invalid(), index >= 0 && index < static_cast<SQInteger>(stops.size()));

	return stops[index];
}

/* static */ ScriptLine::TimetableMode ScriptLine::GetTimetableMode(LineID line_id)
{
	if (!IsValidLine(line_id)) return TM_INVALID;

	return static_cast<TimetableMode>(::LinePlanMode(::Line::Get(line_id)->Plan(::LineDays::Weekdays)));
}

/* static */ SQInteger ScriptLine::GetHeadway(LineID line_id)
{
	if (!IsValidLine(line_id)) return -1;

	return ::LinePlanHeadway(::Line::Get(line_id)->Plan(::LineDays::Weekdays));
}

/* static */ SQInteger ScriptLine::GetWindowOpen(LineID line_id)
{
	if (!IsValidLine(line_id)) return -1;

	return ::Line::Get(line_id)->Plan(::LineDays::Weekdays).open;
}

/* static */ SQInteger ScriptLine::GetWindowClose(LineID line_id)
{
	if (!IsValidLine(line_id)) return -1;

	return ::Line::Get(line_id)->Plan(::LineDays::Weekdays).close;
}

/* static */ SQInteger ScriptLine::GetVehicleCount(LineID line_id)
{
	if (!IsValidLine(line_id)) return -1;

	const ::Line *line = ::Line::Get(line_id);
	return std::ranges::count_if(line->vehicles, [&](const LineVehicle &lv) { return ::IsLineMember(*line, lv.vehicle); });
}

/* static */ SQInteger ScriptLine::GetVehiclesNeeded(LineID line_id)
{
	if (!IsValidLine(line_id)) return -1;

	const std::optional<uint> needed = ::LineVehiclesNeeded(*::Line::Get(line_id));
	return needed.has_value() ? static_cast<SQInteger>(*needed) : -1;
}

/* static */ LineID ScriptLine::MakeLine(VehicleID vehicle_id)
{
	EnforceCompanyModeValid(LINE_INVALID);
	EnforcePrecondition(LINE_INVALID, ScriptVehicle::IsPrimaryVehicle(vehicle_id));

	if (!ScriptObject::Command<Commands::MakeLine>::Do(&ScriptInstance::DoCommandReturnLineID, vehicle_id)) return LINE_INVALID;

	/* In test mode the command makes no line, so 0 stands for success. */
	return LineID::Begin();
}

/* static */ bool ScriptLine::DeleteLine(LineID line_id)
{
	EnforceCompanyModeValid(false);
	EnforcePrecondition(false, IsValidLine(line_id));

	return ScriptObject::Command<Commands::DeleteLine>::Do(line_id);
}

/* static */ bool ScriptLine::AddVehicle(LineID line_id, VehicleID vehicle_id)
{
	EnforceCompanyModeValid(false);
	EnforcePrecondition(false, IsValidLine(line_id));
	EnforcePrecondition(false, ScriptVehicle::IsPrimaryVehicle(vehicle_id));
	EnforcePrecondition(false, GetLineOfVehicle(vehicle_id) != line_id);

	return ScriptObject::Command<Commands::LineVehicle>::Do(line_id, vehicle_id, true);
}

/* static */ bool ScriptLine::RemoveVehicle(LineID line_id, VehicleID vehicle_id)
{
	EnforceCompanyModeValid(false);
	EnforcePrecondition(false, IsValidLine(line_id));
	EnforcePrecondition(false, ScriptVehicle::IsPrimaryVehicle(vehicle_id));
	EnforcePrecondition(false, GetLineOfVehicle(vehicle_id) == line_id);

	return ScriptObject::Command<Commands::LineVehicle>::Do(line_id, vehicle_id, false);
}

/* static */ bool ScriptLine::SetTimetableMode(LineID line_id, TimetableMode mode, SQInteger headway)
{
	EnforceCompanyModeValid(false);
	EnforcePrecondition(false, IsValidLine(line_id));
	EnforcePrecondition(false, mode == TM_FLEET || mode == TM_HEADWAY || mode == TM_TIMES);
	EnforcePrecondition(false, headway >= 5 && headway <= LINE_DAY_MINUTES);

	/* The mirror stays as it is, since a script types each end's times itself. */
	const bool mirror = ::Line::Get(line_id)->Plan(::LineDays::Weekdays).mirror;
	return ScriptObject::Command<Commands::SetLineTimetable>::Do(line_id, ::LineDays::End, static_cast<::LineTimetableMode>(mode), static_cast<uint16_t>(headway), mirror, false);
}

/* static */ bool ScriptLine::SetWindow(LineID line_id, SQInteger open, SQInteger close)
{
	EnforceCompanyModeValid(false);
	EnforcePrecondition(false, IsValidLine(line_id));
	EnforcePrecondition(false, open >= 0 && open < LINE_DAY_MINUTES && close >= 0 && close < LINE_DAY_MINUTES);

	return ScriptObject::Command<Commands::SetLineWindow>::Do(line_id, ::LineDays::End, static_cast<uint16_t>(open), static_cast<uint16_t>(close));
}

/* static */ bool ScriptLine::EditDeparture(LineID line_id, SQInteger terminus, bool add, SQInteger minute)
{
	EnforceCompanyModeValid(false);
	EnforcePrecondition(false, IsValidLine(line_id));
	EnforcePrecondition(false, GetTimetableMode(line_id) == TM_TIMES);
	EnforcePrecondition(false, terminus == 0 || (terminus == 1 && (GetShape(line_id) == SHAPE_THERE_AND_BACK || IsBothWays(line_id))));
	EnforcePrecondition(false, minute >= 0 && minute < LINE_DAY_MINUTES);

	return ScriptObject::Command<Commands::EditLineDeparture>::Do(line_id, ::LineDays::End, static_cast<uint8_t>(terminus), add, static_cast<uint16_t>(minute));
}

/* static */ bool ScriptLine::FitDepartures(LineID line_id, SQInteger terminus, SQInteger count)
{
	EnforceCompanyModeValid(false);
	EnforcePrecondition(false, IsValidLine(line_id));
	EnforcePrecondition(false, terminus == 0 || (terminus == 1 && (GetShape(line_id) == SHAPE_THERE_AND_BACK || IsBothWays(line_id))));
	EnforcePrecondition(false, count >= 1 && count <= static_cast<SQInteger>(::LINE_MAX_DAY_DEPARTURES));

	return ScriptObject::Command<Commands::FitLineDepartures>::Do(line_id, static_cast<uint8_t>(terminus), static_cast<uint16_t>(count));
}

/* static */ bool ScriptLine::SetShape(LineID line_id, Shape shape, bool both_ways)
{
	EnforceCompanyModeValid(false);
	EnforcePrecondition(false, IsValidLine(line_id));
	EnforcePrecondition(false, shape == SHAPE_THERE_AND_BACK || shape == SHAPE_LOOP);
	EnforcePrecondition(false, !both_ways || shape == SHAPE_LOOP);
	EnforcePrecondition(false, shape != GetShape(line_id) || both_ways != IsBothWays(line_id));

	return ScriptObject::Command<Commands::SetLineRoute>::Do(line_id, static_cast<::LineShape>(shape), both_ways);
}

/* static */ bool ScriptLine::ReplaceFleet(LineID line_id)
{
	EnforceCompanyModeValid(false);
	EnforcePrecondition(false, IsValidLine(line_id));

	return ScriptObject::Command<Commands::ReplaceLineFleet>::Do(line_id);
}
