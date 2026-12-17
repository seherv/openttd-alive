/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ship_holds.cpp Ships built with a hold per part from their set's badge (docs/ship-holds-code.md). */

#include "stdafx.h"
#include "ship.h"
#include "engine_base.h"
#include "newgrf_badge.h"
#include "debug.h"


#include "safeguards.h"

/** Most holds a ship takes, as a 2x3 push convoy has six lighters. */
static constexpr uint MAX_SHIP_HOLDS = 8;

/** Each ship engine's hold count from its set's `peeps_ship_holds/<n>` badge, 0 for an engine with no badge. */
static std::vector<uint8_t> _ship_holds;

void BuildShipHolds()
{
	static constexpr std::string_view PREFIX = "peeps_ship_holds/";
	_ship_holds.clear();
	for (Engine *e : Engine::IterateType(VehicleType::Ship)) {
		for (BadgeID index : e->badges) {
			const Badge *badge = GetBadge(index);
			if (badge == nullptr) continue;
			const uint holds = BadgeLabelFigure(badge->label, PREFIX).value_or(0);
			if (holds < 2) continue;
			if (holds > MAX_SHIP_HOLDS) Debug(grf, 0, "Ship engine {} asks for {} holds, built with {}", e->index.base(), holds, MAX_SHIP_HOLDS);
			if (_ship_holds.size() <= e->index.base()) _ship_holds.resize(e->index.base() + 1);
			_ship_holds[e->index.base()] = static_cast<uint8_t>(std::min(holds, MAX_SHIP_HOLDS));
			/* Every check for parts reads this bit, and NML 0.9.0 cannot set it for a ship. GetNextArticulatedPart gives such a ship its parts before it asks the set. */
			e->info.callback_mask.Set(VehicleCallbackMask::ArticEngine);
			break;
		}
	}
}

uint ShipEngineHolds(EngineID engine)
{
	const size_t index = engine.base();
	if (index >= _ship_holds.size()) return 0;
	return _ship_holds[index];
}
