/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_type.h Types shared between peeps and the cargo they ride as. */

#ifndef PEEPS_PEEP_TYPE_H
#define PEEPS_PEEP_TYPE_H

#include "../station_type.h"

#include <compare>

/**
 * Ledger key of peeps riding together, the station they boarded at and the one they get off at.
 * A packet keeps it when cargo routing changes the packet's destination, so the ledger always finds its peeps.
 */
struct PeepTrip {
	StationID from = StationID::Invalid();
	StationID to = StationID::Invalid();

	inline bool IsValid() const { return this->from != StationID::Invalid(); }
	auto operator<=>(const PeepTrip &) const = default;
};

/** How far a peep travels for tourism, drawn when it moves in. */
enum class PeepAppetite : uint8_t {
	Homebody,   ///< Half the normal reach, never stays over.
	Normal,
	Adventurer, ///< Three times the reach, and spreads word of the places it visits.
	End,
};

/** Kinds of tourism trips a station's table holds, one per travel appetite. */
static constexpr uint PEEP_APPETITES = static_cast<uint>(PeepAppetite::End);

#endif /* PEEPS_PEEP_TYPE_H */
