/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_list_gui.h The list of a company's lines. */

#ifndef PEEPS_PEEP_LINE_LIST_GUI_H
#define PEEPS_PEEP_LINE_LIST_GUI_H

#include "../company_type.h"
#include "../gfx_type.h"
#include "../vehicle_type.h"
#include "peep_line.h"

void ShowLineListWindow(CompanyID company, VehicleType vt);
/** What names a line beside its badge, which already shows a route line's code. */
std::string LineRowName(const Line &line);
/** Drop the selection of a deleted line at once, since a line made in the same tick can take its id. */
void ForgetListedLine(LineID line);
/** Forget how the player left the lists, since another map's towns take the same ids. */
void ForgetLineListViews();
int FoldButtonSize();
/** Draw the square button of a row that folds others: a minus while they are @p open, else a plus. */
void DrawFoldButton(const Rect &button, Colours colour, bool open);
void PrintLineListWidgets(CompanyID company, VehicleType vt);

#endif /* PEEPS_PEEP_LINE_LIST_GUI_H */
