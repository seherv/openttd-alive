/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file subsidy.cpp Handling of subsidies. */

#include "stdafx.h"
#include "industry.h"
#include "town.h"
#include "subsidy_base.h"
#include "subsidy_func.h"
#include "core/pool_func.hpp"

#include "table/strings.h"

#include "safeguards.h"

SubsidyPool _subsidy_pool("Subsidy"); ///< Pool for the subsidies.
INSTANTIATE_POOL_METHODS(Subsidy)

/**
 * Get the format string for a subsidy Source.
 * @returns The format string.
 */
StringID Source::GetFormat() const
{
	switch (this->type) {
		case SourceType::Industry: return STR_INDUSTRY_NAME;
		case SourceType::Town: return STR_TOWN_NAME;
		default: NOT_REACHED();
	}
}

/**
 * Delete the subsidies associated with a given cargo source type and id.
 * @param source The source to look for.
 */
void DeleteSubsidyWith(Source source)
{
	for (Subsidy *s : Subsidy::Iterate()) {
		if (s->src == source || s->dst == source) delete s;
	}
}

void Source::fmt_format_value(format_target &output) const
{
	output.format("source({}, {})", this->id, this->type);
}
