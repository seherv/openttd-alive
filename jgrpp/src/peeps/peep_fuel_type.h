/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_fuel_type.h A vehicle's fuel burned by distance driven (docs/peeps-fuel.md). */

#ifndef PEEPS_PEEP_FUEL_TYPE_H
#define PEEPS_PEEP_FUEL_TYPE_H

#include "../economy_type.h"
#include "../core/enum_type.hpp"

#include <algorithm>
#include <array>

/** What a model burns, from its set's peeps_fuel/<kind>/<tenths> badge. Power is drawn in kWh, the rest burned in litres. */
enum class PeepFuelKind : uint8_t {
	Diesel,
	Petrol,
	Jet,
	Marine, ///< Marine gas oil, free of road fuel duty.
	Power,
	End,
};
static constexpr size_t PEEP_FUEL_KINDS = to_underlying(PeepFuelKind::End);

/** A front vehicle's fuel: distance not yet charged, the fractions a charge carries over, and this year's burn. Saved in the PEEP chunk. */
struct PeepVehicleFuel {
	uint32_t progress = 0;                              ///< Advance units driven since the last charge, 3072 a tile of 310 m.
	std::array<uint32_t, PEEP_FUEL_KINDS> amount_rest{}; ///< Each kind's burn below a millilitre or watt hour, carried to the next charge.
	uint32_t money_rest = 0;                            ///< Cost below a 256th of a pound, carried to the next charge.
	Money cost = 0;                                     ///< Charged this year, in 256ths of a pound like profit.
	uint64_t liquid_ml = 0;                             ///< Millilitres of diesel, petrol, jet fuel and marine gas oil burned this year.
	uint64_t power_wh = 0;                              ///< Watt hours drawn this year.
	uint64_t own_ml = 0;                                ///< Millilitres aboard from a company tank, burned before any is bought.
	uint64_t since_fill_ml = 0;                         ///< Millilitres burned since the last fill, what the next fill takes from a tank.
	uint64_t own_year_ml = 0;                           ///< Millilitres of #liquid_ml this year that came from company tanks.
	uint64_t own_wh = 0;                                ///< Watt hours aboard from the company's power credits, drawn before any is bought.
	uint64_t since_fill_wh = 0;                         ///< Watt hours drawn since the last fill, what the next depot visit takes from the credits.
	uint64_t own_year_wh = 0;                           ///< Watt hours of #power_wh this year that came from the company's power credits.

	bool IsEmpty() const
	{
		return this->progress == 0 && this->money_rest == 0 && this->cost == 0 && this->liquid_ml == 0 && this->power_wh == 0 &&
				this->own_ml == 0 && this->since_fill_ml == 0 && this->own_year_ml == 0 &&
				this->own_wh == 0 && this->since_fill_wh == 0 && this->own_year_wh == 0 &&
				std::ranges::all_of(this->amount_rest, [](uint32_t rest) { return rest == 0; });
	}

	/** Clear this year's burn and keep what is not yet charged. */
	void ResetYear()
	{
		this->cost = 0;
		this->liquid_ml = 0;
		this->power_wh = 0;
		this->own_year_ml = 0;
		this->own_year_wh = 0;
	}
};

/** A company fuel tank: a depot's, or the pool of an airport's fuel farms (docs/peeps-fuel.md Tanks). Saved in the PEEP chunk. */
struct PeepFuelTank {
	uint64_t level_ml = 0;           ///< Fuel in the tank.
	uint64_t asked_today_ml = 0;     ///< Asked for by visiting vehicles since the last peep midnight, taken or not, so a dry tank still shows its use.
	uint64_t asked_day_ml = 0;       ///< The same over the last whole peep day.
	uint64_t use_ml = 0;             ///< What vehicles asked a peep day, moved a quarter of the way to each day's asking at midnight: the tank's flow (DESIGN.md One demand rule, Fuel tanks).
	uint64_t delivered_today_ml = 0; ///< Delivered since the last peep midnight.
	uint64_t delivered_day_ml = 0;   ///< Delivered over the last whole peep day.
	uint64_t delivered_month_ml = 0; ///< Delivered in economy month #month.
	uint32_t month = 0;              ///< The economy month, year times 12 plus month, #delivered_month_ml counts.
	uint16_t fills_today = 0;        ///< Visits by vehicles that burned fuel since their last fill, since the last peep midnight.
	uint16_t fills_day = 0;          ///< The same over the last whole peep day.
	uint16_t charges_today = 0;      ///< Visits by vehicles that drew power since their last fill, since the last peep midnight, which show the depot's power.
	uint16_t charges_day = 0;        ///< The same over the last whole peep day.
	uint32_t charged_month = 0;      ///< The economy month, as #month, of the last charge here, 0 for never. The depot shows its power for a year after it, so a seldom visited depot does not blink.
	bool dry = false;                ///< Vehicles emptied it after it held fuel, and no delivery came since.
};

/**
 * A company's power credit at a power station: power its coal made there, which its vehicles charge from in the station's reach. Not the towns'
 * #PeepPowerStation::credit. Saved in the PEEP chunk (docs/peeps-fuel.md Power credit).
 */
struct PeepPowerCredit {
	uint64_t wh = 0;             ///< Watt hours held.
	uint64_t draw_wh = 0;        ///< What charges drew a peep day, moved a quarter of the way to each day's draw at midnight: the credit's flow (DESIGN.md Where a need goes, Credits).
	uint64_t drawn_today_wh = 0; ///< Drawn since the last peep midnight.
};

/** The market price of liquid fuel: one factor on every company's diesel, petrol, jet and marine prices (DESIGN.md Company fuel grid and price). Saved in the PEEP chunk. */
struct PeepFuelMarket {
	static constexpr uint32_t ONE = 1 << 16; ///< A factor of 1, the 2020 prices.
	static constexpr size_t MONTHS = 3;      ///< Months the supply and burn sum over.
	static constexpr uint32_t LOWEST = ONE * 7 / 10;  ///< The factor's floor (DESIGN.md Company fuel grid and price).
	static constexpr uint32_t HIGHEST = ONE * 3 / 2;  ///< The factor's ceiling.

	uint32_t factor = ONE;   ///< In 65536ths, on the liquid prices now.
	uint32_t target = ONE;   ///< Where the factor moves at the last month's end, which says whether oil is short.
	uint32_t reported = ONE; ///< The factor the last price news gave.
	std::array<uint64_t, MONTHS> supply_ml{}; ///< Fuel the oil delivered to refineries makes, this economy month first.
	std::array<uint64_t, MONTHS> burn_ml{};   ///< Liquid fuel every company's vehicles burned, own fuel included, this economy month first.
};

#endif /* PEEPS_PEEP_FUEL_TYPE_H */
