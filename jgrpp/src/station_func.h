/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file station_func.h Functions related to stations. */

#ifndef STATION_FUNC_H
#define STATION_FUNC_H

#include "sprite.h"
#include "rail_type.h"
#include "road_type.h"
#include "vehicle_type.h"
#include "rail.h"
#include "road.h"
#include "linkgraph/linkgraph_type.h"
#include "industry_type.h"
#include "strings_type.h"
#include "town_type.h"
#include "cargoroute.h"
#include "source_type.h"
#include "peeps/peep_type.h"

void ModifyStationRatingAround(TileIndex tile, Owner owner, int amount, uint radius);

void ShowStationViewWindow(StationID station);
void UpdateAllStationVirtCoords();
void ClearAllStationCachedNames();

/** The rule that picked a station's generated name, for the test console. */
struct StationNameNote {
	std::string_view kind; ///< The kind the station is named as.
	std::string_view rule; ///< The step of its kind's list that named it.
	std::string_view what; ///< The thing that picked the word, when one did.
	TileIndex tile = INVALID_TILE; ///< Where that thing stands.
};
StationNameNote RegenerateStationName(Station *st);

/** A word that fits a station by the checks its founding runs, offered in the rename box (DESIGN.md Station names). */
struct StationWordIdea {
	StringID word = STR_NULL; ///< The generated name's string, from the stock block or the station words.
	uint8_t district = 0; ///< The district name, for #STR_SV_STNAME_DISTRICT.
	TownID neighbour = TownID::Invalid(); ///< The town the road leads to, for #STR_SV_STNAME_ROAD.
	bool free = false; ///< No other station of the town holds it.
	bool current = false; ///< The station's generated name is this word.

	bool SameWord(const StationWordIdea &other) const
	{
		return this->word == other.word && this->district == other.district && this->neighbour == other.neighbour;
	}
};
std::vector<StationWordIdea> ListStationWordIdeas(const Station *st);
std::string GetStationWordIdeaLabel(const Station *st, const StationWordIdea &idea);
std::string GetStationWordIdeaName(const Station *st, const StationWordIdea &idea);

CargoArray GetProductionAroundTiles(TileIndex tile, int w, int h, int rad, bool workplaces = false);
std::pair<CargoArray, CargoTypes> GetAcceptanceAroundTiles(TileIndex tile, int w, int h, int rad);
CargoArray GetProductionOfTiles(std::span<const TileIndex> tiles);
std::pair<CargoArray, CargoTypes> GetAcceptanceOfTiles(std::span<const TileIndex> tiles);
std::pair<CargoArray, CargoTypes> GetAcceptanceAroundStation(const Station *st);

void UpdateStationAcceptance(Station *st, bool show_msg);
CargoTypes GetAcceptanceMask(const Station *st);
CargoTypes GetCatchmentSupplyMask(const Station *st);
CargoTypes GetCargoWaitingMask(const Station *st);

void SetRailStationTileFlags(TileIndex tile, const StationSpec *statspec);
const DrawTileSprites *GetStationTileLayout(StationType st, uint8_t gfx);
void StationPickerDrawSprite(int x, int y, StationType st, RailType railtype, RoadType roadtype, int image);

bool HasStationInUse(StationID station, bool include_company, CompanyID company);
bool AddPeepPassengers(Station *st, CargoType cargo, uint count, PeepTrip trip, Source source);

void DeleteOilRig(TileIndex t);
void UpdateStationDockingTiles(Station *st);
void RemoveDockingTile(TileIndex t);
void ClearDockingTilesCheckingNeighbours(TileIndex tile);

void UpdateAirportsNoise();
Town *AirportHeardBy(const Station *st);

bool SplitGroundSpriteForOverlay(const TileInfo *ti, SpriteID *ground, RailTrackOffset *overlay_offset);

void IncreaseStats(Station *st, CargoType cargo, StationID next_station_id, uint capacity, uint usage, uint32_t time, EdgeUpdateModes modes);
void RerouteCargo(Station *st, CargoType cargo, StationID avoid);

void FreeTrainStationPlatformReservation(const Train *v);

Money StationMaintenanceCost(uint32_t num);
Money AirportMaintenanceCost(Owner owner);

bool ShouldShowBaseStationViewportLabel(const BaseStation *bst);

#endif /* STATION_FUNC_H */
