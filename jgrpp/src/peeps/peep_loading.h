/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_loading.h Why a vehicle sits at a stop, shown by its map tag, its window's status bar and the station window (docs/ui/loading-status.md). */

#ifndef PEEP_LOADING_H
#define PEEP_LOADING_H

#include "../cargo_type.h"
#include "../date_type.h"
#include "../gfx_type.h"
#include "../industry_type.h"
#include "../station_type.h"
#include "../strings_type.h"

#include <optional>
#include <string>
#include <vector>

struct Order;
struct Station;
struct Vehicle;

enum class LoadingState : uint8_t {
	Loading,
	Unloading,
	Both,      ///< Loading one cargo and unloading another, or the same.
	NoneHere,  ///< None of the cargo reached the stop in the last 2 peep hours.
	GoesVia,   ///< The cargo waiting here is routed through another next stop.
	Departs,   ///< A line vehicle waiting for its departure.
	Holding,   ///< Freight held aboard since its taker is full.
	AtDoor,    ///< Freight held aboard for a taker whose door is shut by the hour.
	Leaving,   ///< Nothing left to load or unload.
};

/** Why a freight vehicle stays in, the first that holds. */
enum class FreightStayReason : uint8_t {
	NoBuyer,     ///< Nobody takes what it carries.
	DoorShut,    ///< A taker's door would be shut when it gets there.
	HoldsAboard, ///< No stop has room for some of what it has aboard.
	NoFreight,   ///< None waits for it.
	LeftToOther, ///< What waits, another vehicle fetches.
	NoRoom,      ///< Its buyers have room for none of what waits.
	SmallLoad,   ///< It waits for a fuller load.
	FullLoad,    ///< A full load order at one of its pickups holds it, without a line.
	Leaves,      ///< Its freight calls again, so it leaves at its next departure, or within minutes without a line.
};
/** A load against what a vehicle without a line waits for, in tenths of a whole unit, so cargoes counted in tenths and in whole units add up. */
struct FreightFill {
	uint64_t loaded = 0;
	uint64_t needed = 0;
	bool tenths = false; ///< A cargo of it shows tenths, so the figures do.
};
struct FreightStay {
	FreightStayReason reason;
	CargoType cargo = INVALID_CARGO;  ///< What it holds aboard or finds no buyer for.
	uint amount = 0;                  ///< How much of it has no room.
	IndustryType taker = IT_INVALID;  ///< The type of the taker with the shut door.
	std::optional<FreightFill> fill{}; ///< How full it is against what it waits for, without a line.
	std::optional<StateTicks> departure{}; ///< The one it waits for on a line.
};
/** Why @p v waits for its freight, when it does, on a line or off one. For the GUI. */
std::optional<FreightStay> FreightStayOf(const Vehicle *v);

/** What a vehicle at a stop is doing there, for its map tag, its status bar and its station window row. */
struct LoadingStatus {
	LoadingState state = LoadingState::Leaving;
	CargoType cargo = INVALID_CARGO;        ///< The cargo the state names.
	CargoType unload_cargo = INVALID_CARGO; ///< The cargo unloading while another loads.
	uint amount = 0;                        ///< Held aboard, or waiting for another next stop.
	StationID via = StationID::Invalid();
	IndustryType taker = IT_INVALID;        ///< The type of the full industry holding cargo aboard, or of the one shut by the hour.
	std::optional<uint> fill_hours;         ///< Hours to a full load, 0 for under one.
	uint room = 0;                          ///< Room left aboard for a full load of #cargo, for the status bar tooltip.
	uint room_ahead = 0;                    ///< Room for #cargo in the vehicles loading ahead, which fill first.
	uint64_t stop_daily = 0;                ///< #cargo reaching the stop a peep day lately for this vehicle's next stops.
	IndustryID producer = IndustryID::Invalid(); ///< The biggest producer of #cargo by the stop.
	uint producers = 0;                     ///< Producers of #cargo by the stop.
	uint64_t made_daily = 0;                ///< What they made a peep day last month.
	CargoType missing = INVALID_CARGO;      ///< The input every producer by the stop is out of, so #cargo stops coming.
	uint16_t departs_minute = 0;            ///< Peep clock minute of the line departure.
	std::optional<FreightStay> stay;        ///< Why the line vehicle stayed in for that departure.
	bool up = false;
	bool down = false;
	uint8_t percent = 0;

	TextColour Colour() const;
	std::string StatusText(int max_width = INT_MAX) const;
	std::string WhyText() const;
	std::string RowText() const;
	std::string HeldOnwardText(StationID heading) const;
	StringID TagString() const;
	uint64_t TagValue() const;
};

/** How much of the status to work out: the map tag, refreshed by a GUI timer over every tag on screen, needs only the state. */
enum class LoadingDetail : uint8_t {
	Tag,
	Full,
};

/** Why a vehicle stays in, with the departure it waits for if @p with_departure and it has one. */
std::string FreightStayText(const FreightStay &stay, bool with_departure);
/** The plural name of @p cargo in lower case, for the middle of a sentence. */
std::string CargoWord(CargoType cargo);
/** Whether @p order waits for a full load of @p cargo, by itself or among others. */
bool IsFullLoadFor(const Order &order, CargoType cargo);
/** What reaches @p st a peep day lately for vehicles stopping next at one of @p next, at the pace a full load's fill time counts. */
uint64_t StopDailyArrivals(const Station *st, CargoType cargo, const std::vector<StationID> &next);
/** What waits at @p st for vehicles stopping next at one of @p next: cargo for those stops and cargo with no destination. */
uint StopWaitingFor(const Station *st, CargoType cargo, const std::vector<StationID> &next);
/** What waits at @p st for vehicles stopping next at @p next, or with no destination where @p next is invalid. */
uint StopWaitingVia(const Station *st, CargoType cargo, StationID next);

LoadingStatus GetLoadingStatus(const Vehicle *front, LoadingDetail detail = LoadingDetail::Full);
/** Whether a vehicle on its way to a station holds freight bound for a stop whose taker's intake is closed, for its status bar. */
LoadingStatus GetHeldOnTheMove(const Vehicle *front);

#endif /* PEEP_LOADING_H */
