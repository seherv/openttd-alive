/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_dredge_cmd.h The command that digs plain water deeper at once (docs/design/water-depth.md Round 3). */

#ifndef PEEPS_PEEP_DREDGE_CMD_H
#define PEEPS_PEEP_DREDGE_CMD_H

#include "../command_type.h"

DEF_CMD_TUPLE(Commands::DredgeWater, CmdDredgeWater, {}, CommandType::LandscapeConstruction, CmdDataT<TileIndex, uint8_t>)

#endif /* PEEPS_PEEP_DREDGE_CMD_H */
