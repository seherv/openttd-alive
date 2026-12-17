/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_orders.h A station's switch for each industry it delivers a cargo to (DESIGN.md Industry orders). */

#ifndef PEEP_ORDERS_H
#define PEEP_ORDERS_H

#include "../command_type.h"
#include "../cargo_type.h"
#include "../industry_type.h"
#include "../station_type.h"
#include "../tilearea_type.h"

#include <vector>

/** An industry a new stop would reach besides the one it is built for, for the build tool's hover. */
struct StopTradePreview {
	IndustryID industry;
	CargoTypes off; ///< Cargos it would start switched off for.
	bool served; ///< Whether it would trade any cargo at all.
};

std::vector<StopTradePreview> PreviewNewStopTrades(const TileArea &area, bool reaches, IndustryID built_for);
bool StationServesIndustry(StationID station, const Industry *industry);

DEF_CMD_TUPLE_NT(Commands::SetStationTaker, CmdSetStationTaker, {}, CommandType::OtherManagement, CmdDataT<StationID, CargoType, IndustryID, bool>)
DEF_CMD_TUPLE_NT(Commands::SetStationSupplier, CmdSetStationSupplier, {}, CommandType::OtherManagement, CmdDataT<StationID, CargoType, IndustryID, bool>)
DEF_CMD_TUPLE_NT(Commands::SetStationBuiltFor, CmdSetStationBuiltFor, {}, CommandType::OtherManagement, CmdDataT<StationID, TileIndex>)

#endif /* PEEP_ORDERS_H */
