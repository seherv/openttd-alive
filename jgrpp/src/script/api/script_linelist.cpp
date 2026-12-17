/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file script_linelist.cpp Implementation of ScriptLineList. */

#include "../../stdafx.h"
#include "script_linelist.hpp"
#include "script_error.hpp"
#include "../../peeps/peep_line.h"

#include "../../safeguards.h"

ScriptLineList::ScriptLineList(HSQUIRRELVM vm)
{
	EnforceCompanyModeValid_Void();
	::CompanyID owner = ScriptObject::GetCompany();
	ScriptList::FillList<Line>(vm, this,
		[owner](const Line *line) { return line->GetOwner() == owner; }
	);
}
