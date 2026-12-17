/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_field.h The fields of a line window that hold minutes: what they step through, read and write. */

#ifndef PEEP_LINE_FIELD_H
#define PEEP_LINE_FIELD_H

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

/** What a field of minutes holds. */
enum class LineFieldKind : uint8_t {
	Frequency, ///< Minutes between departures, or #LINE_EVERY_VEHICLE.
	Clock,     ///< A minute of the peep clock.
};

/** The value @p steps steps on from @p value. A frequency stops at the ends of its list, a clock goes round. */
uint16_t StepLineField(LineFieldKind kind, uint16_t value, int steps);
std::string LineFieldText(LineFieldKind kind, uint16_t value);
/** The value typed as @p text, none when it is no such value. */
std::optional<uint16_t> ParseLineField(LineFieldKind kind, std::string_view text);

#endif /* PEEP_LINE_FIELD_H */
