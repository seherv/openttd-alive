/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_council_cmd.h Commands of the council rivalry: a bid in a tender, a lobby for a rule and a sponsored site (DESIGN.md Council rivalry). */

#ifndef PEEPS_PEEP_COUNCIL_CMD_H
#define PEEPS_PEEP_COUNCIL_CMD_H

#include "../command_type.h"
#include "peep_council.h"

DEF_CMD_TUPLE_NT(Commands::CouncilBid,   CmdCouncilBid,   {}, CommandType::OtherManagement, CmdDataT<TownID, CouncilKind, int64_t>)
DEF_CMD_TUPLE_NT(Commands::CouncilLobby, CmdCouncilLobby, {}, CommandType::MoneyManagement, CmdDataT<TownID, CouncilKind>)
DEF_CMD_TUPLE_NT(Commands::CouncilSponsor, CmdCouncilSponsor, {}, CommandType::LandscapeConstruction, CmdDataT<TownID, CouncilSite, uint16_t>)

#endif /* PEEPS_PEEP_COUNCIL_CMD_H */
