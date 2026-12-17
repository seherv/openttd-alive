/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file script_line.hpp Everything to run vehicles on lines. */

#ifndef SCRIPT_LINE_HPP
#define SCRIPT_LINE_HPP

#include "script_error.hpp"
#include "script_vehicle.hpp"
#include "../../peeps/peep_line.h"

/**
 * Class that handles lines: a group of vehicles sharing one order list. The line's timetable sets when each vehicle
 *  leaves its first stop. A line owns its group, so the group's name, number and colour are the line's.
 * @api ai game
 */
class ScriptLine : public ScriptObject {
public:
	static constexpr LineID LINE_INVALID = ::LineID::Invalid(); ///< An invalid line id.

	/**
	 * All line related error messages.
	 */
	enum ErrorMessages {
		/** Base for line related errors */
		ERR_LINE_BASE = ScriptError::ERR_CAT_LINE << ScriptError::ERR_CAT_BIT_SIZE,

		/** The line, or the orders a new line runs, has fewer than two stops. */
		ERR_LINE_NEEDS_TWO_STOPS,         // [STR_ERROR_LINE_NEEDS_TWO_STOPS]

		/** A vehicle sharing these orders already runs on a line. */
		ERR_LINE_ALREADY_ON_LINE,         // [STR_ERROR_LINE_ALREADY_ON_LINE]

		/** The vehicle is not of the line's type. */
		ERR_LINE_WRONG_VEHICLE_TYPE,      // [STR_ERROR_LINE_WRONG_VEHICLE_TYPE]

		/** The vehicle cannot use one of the line's stops. */
		ERR_LINE_VEHICLE_CANT_USE_STOP,   // [STR_ERROR_LINE_VEHICLE_CANT_USE_STOP]

		/** No newer model can replace the line's vehicles, or the one that can cannot run the line. */
		ERR_LINE_NO_NEWER_MODEL,          // [STR_ERROR_LINE_NO_NEWER_MODEL, STR_ERROR_LINE_TRACK_UNPOWERED, STR_ERROR_LINE_DEPOT_UNPOWERED, STR_ERROR_LINE_STOPS_BAYS, STR_ERROR_LINE_RANGE]

		/** The shape refused the orders: a loop run both ways needs three stops, and neither it nor there and back takes conditional orders. */
		ERR_LINE_SHAPE_REFUSED,           // [STR_ERROR_LINE_BOTH_WAYS_STOPS, STR_ERROR_LINE_BOTH_WAYS_CONDITIONAL, STR_ERROR_LINE_BACK_AND_FORTH_CONDITIONAL]
	};

	/**
	 * How a line runs its stops.
	 */
	enum Shape {
		SHAPE_THERE_AND_BACK = ::to_underlying(::LineShape::ThereAndBack), ///< Out along the stops and back, a departure list at each end.
		SHAPE_LOOP = ::to_underlying(::LineShape::Loop),                   ///< Round the stops and back to the first, one departure list.
		SHAPE_INVALID = 0xFF,                                              ///< An invalid shape.
	};

	/**
	 * How a line's departures are set.
	 */
	enum TimetableMode {
		TM_FLEET = ::to_underlying(::LineTimetableMode::Fleet),     ///< Spread over the round trip by the vehicle count.
		TM_HEADWAY = ::to_underlying(::LineTimetableMode::Headway), ///< One interval from the window opening, at each terminus.
		TM_TIMES = ::to_underlying(::LineTimetableMode::Times),     ///< Typed departures.
		TM_INVALID = 0xFF,                                          ///< An invalid mode.
	};

	/**
	 * Checks whether the given line is valid and owned by the company.
	 * @param line_id The line to check.
	 * @return True if and only if the line is valid.
	 */
	static bool IsValidLine(LineID line_id);

	/**
	 * Get the owner of a line.
	 * @param line_id The line to get the owner of.
	 * @return The owner, or COMPANY_INVALID when no line has this id.
	 */
	static ScriptCompany::CompanyID GetOwner(LineID line_id);

	/**
	 * Get the group a line owns, which holds its vehicles.
	 * @param line_id The line.
	 * @pre IsValidLine(line_id).
	 * @return The group of the line.
	 */
	static GroupID GetGroup(LineID line_id);

	/**
	 * Get the line that owns a group.
	 * @param group_id The group.
	 * @pre ScriptGroup::IsValidGroup(group_id).
	 * @return The line, or LINE_INVALID when the group is no line's.
	 */
	static LineID GetLineOfGroup(GroupID group_id);

	/**
	 * Get the line a vehicle runs on.
	 * @param vehicle_id The vehicle.
	 * @pre ScriptVehicle::IsPrimaryVehicle(vehicle_id).
	 * @return The line, or LINE_INVALID when the vehicle is on no line.
	 */
	static LineID GetLineOfVehicle(VehicleID vehicle_id);

	/**
	 * Get the vehicle type of a line.
	 * @param line_id The line.
	 * @pre IsValidLine(line_id).
	 * @return The vehicle type of the line's group.
	 */
	static ScriptVehicle::VehicleType GetVehicleType(LineID line_id);

	/**
	 * Get how a line runs its stops.
	 * @param line_id The line.
	 * @pre IsValidLine(line_id).
	 * @return The shape of the line.
	 */
	static Shape GetShape(LineID line_id);

	/**
	 * Whether a loop line also runs its stops the other way.
	 * @param line_id The line.
	 * @pre IsValidLine(line_id).
	 * @return True if and only if the line is a loop run both ways.
	 */
	static bool IsBothWays(LineID line_id);

	/**
	 * Get how many stops a line calls at.
	 * @param line_id The line.
	 * @pre IsValidLine(line_id).
	 * @return The number of stops, each call counted.
	 */
	static SQInteger GetStopCount(LineID line_id);

	/**
	 * Get a stop of a line, in the order the line calls at them.
	 * @param line_id The line.
	 * @param index The call, from 0.
	 * @pre IsValidLine(line_id).
	 * @pre 0 <= index < GetStopCount(line_id).
	 * @return The station of that call.
	 * @note The line reads its stops from its orders once a tick, so a stop removed this tick may still show.
	 */
	static StationID GetStop(LineID line_id, SQInteger index);

	/**
	 * Get how a line's departures are set. An edit runs from the next peep day, and this returns the edited mode.
	 * @param line_id The line.
	 * @pre IsValidLine(line_id).
	 * @return The timetable mode.
	 */
	static TimetableMode GetTimetableMode(LineID line_id);

	/**
	 * Get the minutes between departures in Headway mode, as GetTimetableMode reads it.
	 * @param line_id The line.
	 * @pre IsValidLine(line_id).
	 * @return The headway in peep clock minutes.
	 */
	static SQInteger GetHeadway(LineID line_id);

	/**
	 * Get the peep clock minute vehicles start leaving the line's termini, as GetTimetableMode reads it.
	 * @param line_id The line.
	 * @pre IsValidLine(line_id).
	 * @return The minute of the day the window opens.
	 */
	static SQInteger GetWindowOpen(LineID line_id);

	/**
	 * Get the peep clock minute the line's last departures leave, as GetTimetableMode reads it.
	 * @param line_id The line.
	 * @pre IsValidLine(line_id).
	 * @return The minute of the day the window closes, the same as GetWindowOpen when it runs all day.
	 */
	static SQInteger GetWindowClose(LineID line_id);

	/**
	 * Get how many vehicles run on a line.
	 * @param line_id The line.
	 * @pre IsValidLine(line_id).
	 * @return The number of vehicles on the line.
	 */
	static SQInteger GetVehicleCount(LineID line_id);

	/**
	 * Get how many vehicles the line needs to run every departure of its next day's timetable.
	 * @param line_id The line.
	 * @pre IsValidLine(line_id).
	 * @return The number of vehicles, or -1 when the line has no timetable to count yet.
	 */
	static SQInteger GetVehiclesNeeded(LineID line_id);

	/**
	 * Make a line of a vehicle's order list, run as a loop in Fleet mode. Every vehicle sharing the list joins it.
	 * @param vehicle_id A vehicle whose orders the line runs.
	 * @pre ScriptVehicle::IsPrimaryVehicle(vehicle_id).
	 * @game @pre ScriptCompanyMode::IsValid().
	 * @exception ScriptLine::ERR_LINE_NEEDS_TWO_STOPS
	 * @exception ScriptLine::ERR_LINE_ALREADY_ON_LINE
	 * @return The new line, or LINE_INVALID when it failed. In test mode it returns 0 on success.
	 */
	static LineID MakeLine(VehicleID vehicle_id);

	/**
	 * Delete a line with its group. Its vehicles keep their shared orders.
	 * @param line_id The line.
	 * @pre IsValidLine(line_id).
	 * @game @pre ScriptCompanyMode::IsValid().
	 * @return True if and only if the line was deleted.
	 */
	static bool DeleteLine(LineID line_id);

	/**
	 * Put a vehicle on a line, sharing the line's orders. A stopped vehicle stays stopped until started.
	 * @param line_id The line.
	 * @param vehicle_id The vehicle.
	 * @pre IsValidLine(line_id).
	 * @pre ScriptVehicle::IsPrimaryVehicle(vehicle_id).
	 * @pre GetLineOfVehicle(vehicle_id) != line_id.
	 * @game @pre ScriptCompanyMode::IsValid().
	 * @exception ScriptLine::ERR_LINE_WRONG_VEHICLE_TYPE
	 * @exception ScriptLine::ERR_LINE_NEEDS_TWO_STOPS
	 * @exception ScriptLine::ERR_LINE_VEHICLE_CANT_USE_STOP
	 * @return True if and only if the vehicle joined.
	 */
	static bool AddVehicle(LineID line_id, VehicleID vehicle_id);

	/**
	 * Take a vehicle off a line. It keeps a copy of the line's orders and goes to the default group.
	 * @param line_id The line.
	 * @param vehicle_id The vehicle.
	 * @pre IsValidLine(line_id).
	 * @pre GetLineOfVehicle(vehicle_id) == line_id.
	 * @game @pre ScriptCompanyMode::IsValid().
	 * @return True if and only if the vehicle left.
	 */
	static bool RemoveVehicle(LineID line_id, VehicleID vehicle_id);

	/**
	 * Set how a line's departures are made, from the next peep day.
	 * @param line_id The line.
	 * @param mode Fleet, Headway or Times.
	 * @param headway Minutes between departures in Headway mode, kept for the others.
	 * @pre IsValidLine(line_id).
	 * @pre mode is TM_FLEET, TM_HEADWAY or TM_TIMES.
	 * @pre 5 <= headway <= 1440.
	 * @game @pre ScriptCompanyMode::IsValid().
	 * @return True if and only if the mode was set.
	 */
	static bool SetTimetableMode(LineID line_id, TimetableMode mode, SQInteger headway);

	/**
	 * Set the hours vehicles leave the line's termini in, from the next peep day.
	 * @param line_id The line.
	 * @param open Peep clock minute the window opens.
	 * @param close Peep clock minute it closes, the same as @a open for all day.
	 * @pre IsValidLine(line_id).
	 * @pre 0 <= open < 1440 && 0 <= close < 1440.
	 * @game @pre ScriptCompanyMode::IsValid().
	 * @return True if and only if the window was set.
	 */
	static bool SetWindow(LineID line_id, SQInteger open, SQInteger close);

	/**
	 * Add or remove a typed departure from a terminus, from the next peep day. The line must run in Times mode.
	 * @param line_id The line.
	 * @param terminus 0 for the first stop, 1 for the last on a there and back line or the other way of a loop both ways.
	 * @param add Add the departure, else remove it.
	 * @param minute Peep clock minute of the departure.
	 * @pre IsValidLine(line_id).
	 * @pre GetTimetableMode(line_id) == TM_TIMES.
	 * @pre terminus is 0, or 1 when GetShape(line_id) == SHAPE_THERE_AND_BACK or IsBothWays(line_id).
	 * @pre 0 <= minute < 1440.
	 * @game @pre ScriptCompanyMode::IsValid().
	 * @return True if and only if the departure was added or removed.
	 */
	static bool EditDeparture(LineID line_id, SQInteger terminus, bool add, SQInteger minute);

	/**
	 * Run @a count typed departures a day from a terminus of a freight line, spread over the day, and stop waiting for
	 *  full loads at its ends. A line carrying passengers refuses it.
	 * @param line_id The line.
	 * @param terminus The end the vehicles load at.
	 * @param count Departures a day from that end.
	 * @pre IsValidLine(line_id).
	 * @pre terminus is 0, or 1 when GetShape(line_id) == SHAPE_THERE_AND_BACK or IsBothWays(line_id).
	 * @pre 1 <= count <= 288.
	 * @game @pre ScriptCompanyMode::IsValid().
	 * @return True if and only if the departures were set.
	 */
	static bool FitDepartures(LineID line_id, SQInteger terminus, SQInteger count);

	/**
	 * Change a line between there and back, a loop and a loop both ways. The new shape runs at once.
	 * @param line_id The line.
	 * @param shape The new shape.
	 * @param both_ways Run a loop both ways.
	 * @pre IsValidLine(line_id).
	 * @pre shape is SHAPE_THERE_AND_BACK or SHAPE_LOOP.
	 * @pre !both_ways || shape == SHAPE_LOOP.
	 * @pre shape != GetShape(line_id) || both_ways != IsBothWays(line_id).
	 * @game @pre ScriptCompanyMode::IsValid().
	 * @exception ScriptLine::ERR_LINE_SHAPE_REFUSED
	 * @return True if and only if the shape changed.
	 */
	static bool SetShape(LineID line_id, Shape shape, bool both_ways);

	/**
	 * Set the line group's autoreplace from each model on the line to the newest that carries what it carries, so
	 *  every vehicle swaps at its next depot visit.
	 * @param line_id The line.
	 * @pre IsValidLine(line_id).
	 * @game @pre ScriptCompanyMode::IsValid().
	 * @exception ScriptLine::ERR_LINE_NO_NEWER_MODEL
	 * @return True if and only if at least one model will be replaced.
	 */
	static bool ReplaceFleet(LineID line_id);
};

#endif /* SCRIPT_LINE_HPP */
