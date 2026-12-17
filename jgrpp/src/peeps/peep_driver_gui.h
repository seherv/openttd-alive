/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_driver_gui.h Texts and the mark for the drivers of company vehicles, and the window of a vehicle's shifts. */

#ifndef PEEP_DRIVER_GUI_H
#define PEEP_DRIVER_GUI_H

#include "peep.h"
#include "../company_type.h"
#include "../core/geometry_type.hpp"
#include "../gfx_type.h"

#include <string>
#include <vector>

std::string PeepDriverDoingText(PeepDriverDoing doing);
/** Why the driver of @p wait is not there yet, for the words after "Waiting for driver". */
std::string PeepDriverDelayText(const PeepCrewWait &wait);
/** Every wording of #PeepDriverDelayText at its widest, to size what shows it. */
std::vector<std::string> PeepDriverDelayTexts();
/** Whether @p wait's driver misses the shift under way, or was failed by their van, which shows in orange. */
bool PeepDriverDelayed(const PeepCrewWait &wait);

Dimension DriverMarkSize();
/** Draw the driver mark, a walker facing out, in the middle of @p r. */
void DrawDriverMark(const Rect &r, PaletteID palette);
/** The driver mark's colours for a vehicle of @p owner. */
PaletteID DriverMarkPalette(Owner owner);

void ShowPeepDriversWindow(const Vehicle *v);

#endif /* PEEP_DRIVER_GUI_H */
