/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file airport_trial.h An airport drag laid on the map as a trial and put back (docs/ui/road-drag-ghost.md). */

#ifndef AIRPORT_TRIAL_H
#define AIRPORT_TRIAL_H

#include "airport_modular.h"
#include "station_type.h"
#include "tile_trial.h"
#include "tile_type.h"

#include <vector>

/**
 * A trial of an airport drag. While one is open, a test run of CmdBuildAirportPieces writes the map bits of the whole
 * airport it leaves, so its drawers can show it, and the destructor puts the map back. It makes no station: the
 * pieces of a new airport carry an invalid index, so a drawer asks the trial for their runways and never the pool.
 */
class AirportBuildTrial : public TileTrial {
public:
	AirportBuildTrial();
	~AirportBuildTrial();

	/** The open trial, or nullptr. */
	static AirportBuildTrial *Open();

	StationID station = StationID::Invalid(); ///< The index the airport's pieces carry.
	std::vector<TileIndex> pieces;            ///< Every tile of the airport with the drag laid, in map order, or none for a refused drag.
	std::vector<ModularRunway> runways;       ///< Its runways.
};

#endif /* AIRPORT_TRIAL_H */
