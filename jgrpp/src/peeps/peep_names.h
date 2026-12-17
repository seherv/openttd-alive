/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_names.h Peep names, and ways to sort and search all of them without building each. */

#ifndef PEEPS_PEEP_NAMES_H
#define PEEPS_PEEP_NAMES_H

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

std::string PeepName(uint32_t index);
/** A key that sorts peeps by #PeepName. */
uint64_t PeepNameOrder(uint32_t index);

/**
 * Finds the peeps whose name holds every typed word, with or without its accents. Names share a few hundred words, so
 * each of those is searched once, where searching every peep's whole name takes the window seconds on a big map.
 */
class PeepNameFilter {
public:
	void SetTerm(std::string_view term);
	bool IsEmpty() const { return this->words.empty(); }
	bool Matches(uint32_t index);

private:
	std::vector<std::string> words; ///< As #PlainLetters writes them.
	std::vector<std::optional<uint64_t>> found; ///< By the place of a name's word among all: a bit for each typed word it holds.

	uint64_t FoundIn(uint16_t rank, std::string_view name_word);
};

#endif /* PEEPS_PEEP_NAMES_H */
