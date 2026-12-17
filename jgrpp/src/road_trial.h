/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_trial.h A road drag laid on the map as a trial and put back (docs/ui/road-drag-ghost.md). */

#ifndef ROAD_TRIAL_H
#define ROAD_TRIAL_H

#include "command_type.h"
#include "map_func.h"
#include "road_light.h"
#include "track_type.h"
#include "3rdparty/cpp-btree/btree_set.h"

#include <string>
#include <vector>

/**
 * A trial of a road drag (docs/ui/road-drag-ghost.md). While one is open, a test run of a road build command writes the
 * map bits of each tile it would build, so its later tiles are checked against them and the drawers can draw the result.
 * Closing it puts every written tile back. A command made of several road builds opens one for its own test run, inside
 * the ghost's where one is open (docs/ui/ramp-tool.md).
 */
class RoadBuildTrial {
public:
	/** What a trial makes of vehicles on the tiles it changes. A ghost ignores them, or it comes and goes with the traffic. */
	enum class Vehicles : uint8_t { Refuse, Ignore };

	explicit RoadBuildTrial(Vehicles vehicles = Vehicles::Refuse);
	~RoadBuildTrial();
	RoadBuildTrial(const RoadBuildTrial &) = delete;
	RoadBuildTrial &operator=(const RoadBuildTrial &) = delete;

	/** Whether a trial is open, so a test run writes what it would build. */
	static bool IsOpen();
	/** Whether the open trial, or one it runs inside, ignores vehicles on the ground. */
	static bool IgnoresVehicles();
	/** Leaves what this trial laid to the trial it runs inside, which puts it back in turn. With none outside it is put back as ever. */
	void KeepForOuter() { this->keep_for_outer = true; }
	/** Whether a trial, paused or not, wrote @p tile and it held no half piece @p track before, so a drawer can tell a piece the drag lays. */
	static bool Laid(TileIndex tile, Track track);
	/** Saves @p tile before the open trial's first write to it. Does nothing with no trial open. */
	static void Keep(TileIndex tile);
	/** The tiles written so far, in the order of their first write. */
	const std::vector<TileIndex> &Tiles() const { return this->tiles; }
	/** Notes the first tile the open trial's drag is refused on, with the error's detail line. Does nothing with no trial open. */
	static void Refuse(TileIndex tile, CommandCost &refusal);
	/** The first tile the drag was refused on, or INVALID_TILE. */
	TileIndex RefusedTile() const { return this->refused_tile; }
	/** Why RefusedTile refused, as plain text. */
	const std::string &RefusedReason() const { return this->refused_reason; }
	/** Takes the dead pieces off the written tiles and the tiles beside them, as the game does once the real build is done. */
	void TakeUpDeadPieces();

	/** Holds the open trial's writes back while it lives, for a test pass that a writing pass follows. */
	class Pause {
	public:
		Pause();
		~Pause();
		Pause(const Pause &) = delete;
		Pause &operator=(const Pause &) = delete;

	private:
		bool was_paused;
		size_t objects_cleared;
	};

private:
	struct SavedTile {
		TileIndex tile;
		Tile m;
		TileExtended me;
		TrackBits pieces; ///< The half pieces it held.
	};
	void TakeOver(const RoadBuildTrial &inner);

	RoadBuildTrial *outer; ///< The trial this one runs inside, or nullptr.
	Vehicles vehicles;
	bool keep_for_outer = false;
	bool outer_paused; ///< Whether the outer trial was paused.
	size_t objects_cleared; ///< How many objects the command had noted as cleared before the trial.
	std::vector<SavedTile> saved;
	std::vector<TileIndex> tiles;
	TileIndex refused_tile = INVALID_TILE;
	std::string refused_reason;
	btree::btree_set<TileIndex> kept;
	RoadLightTrialScope light_trial; ///< Lit arms are built uncached while the map holds the trial.
	bool walk_marking; ///< _walk_zone_marking as the trial found it.
};

#endif /* ROAD_TRIAL_H */
