/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file script_linelist.hpp List all the lines the company owns. */

#ifndef SCRIPT_LINELIST_HPP
#define SCRIPT_LINELIST_HPP

#include "script_list.hpp"

/**
 * Creates a list of the lines the company owns.
 * @note Neither ScriptLine.LINE_INVALID nor any line of another company is in this list.
 * @api ai game
 * @ingroup ScriptList
 */
class ScriptLineList : public ScriptList {
public:
#ifdef DOXYGEN_API
	/**
	 * @game @pre ScriptCompanyMode::IsValid().
	 */
	ScriptLineList();

	/**
	 * Apply a filter when building the list.
	 * @param filter_function The function that filters.
	 * @param ... The params to give to the filters (minus the first param,
	 *  which is always the index-value).
	 * @game @pre ScriptCompanyMode::IsValid().
	 * @note A script can write its own filters. The first parameter must be
	 *  the index-value, and the filter must return a bool.
	 * @note Example:
	 * @code
	 *  function IsType(line_id, type)
	 *  {
	 *    return ScriptLine.GetVehicleType(line_id) == type;
	 *  }
	 *  local road_lines = ScriptLineList(IsType, ScriptVehicle.VT_ROAD);
	 * @endcode
	 */
	ScriptLineList(function filter_function, ...);
#else
	/**
	 * The constructor wrapper from Squirrel.
	 */
	ScriptLineList(HSQUIRRELVM vm);
#endif /* DOXYGEN_API */
};

#endif /* SCRIPT_LINELIST_HPP */
