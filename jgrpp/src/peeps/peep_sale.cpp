/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_sale.cpp A law that ends a model's sale in a year, set by its NewGRF's peeps_off_sale/<year> badge (DESIGN.md Electric bus). */

#include "../stdafx.h"
#include "peep.h"
#include "../engine_base.h"
#include "../newgrf_badge.h"
#include <string_view>

#include "../safeguards.h"

std::optional<CalTime::Year> PeepOffSaleYear(const Engine *e)
{
	static constexpr std::string_view PREFIX = "peeps_off_sale/";
	for (BadgeID index : e->badges) {
		const Badge *badge = GetBadge(index);
		if (badge == nullptr) continue;
		const std::optional<int32_t> year = BadgeLabelFigure<int32_t>(badge->label, PREFIX);
		if (year.has_value()) return CalTime::Year{*year};
	}
	return std::nullopt;
}
