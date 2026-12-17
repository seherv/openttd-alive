/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_cases.h What a scene of a blueprint's test command reports. */

#ifndef PEEP_CASES_H
#define PEEP_CASES_H

#include "peep_console.h"
#include "../command_type.h"
#include "../core/format.hpp"
#include "../table/strings.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

enum class CaseState : uint8_t { Ok, Fail, Skip };

struct CaseResult {
	CaseState state = CaseState::Ok;
	std::string detail;
};

inline CaseResult SkipCase(std::string why)
{
	return {CaseState::Skip, std::move(why)};
}

/** The checks of one scene that did not hold, and notes printed beside the result. */
struct Checks {
	std::vector<std::string> failed;
	std::string notes;

	bool Expect(bool holds, std::string_view what)
	{
		if (!holds) this->failed.emplace_back(what);
		return holds;
	}

	bool Built(const CommandCost &ret, std::string_view what)
	{
		if (ret.Succeeded()) return true;
		this->failed.push_back(fmt::format("{} refused: {}", what, ErrorText(ret)));
		return false;
	}

	/** Expects @p ret to fail, with @p error unless that is INVALID_STRING_ID. */
	void Refused(const CommandCost &ret, StringID error, std::string_view what)
	{
		if (ret.Succeeded()) {
			this->failed.push_back(fmt::format("{} allowed", what));
		} else if (error != INVALID_STRING_ID && ret.GetErrorMessage() != error) {
			this->failed.push_back(fmt::format("{} refused for another reason: {}", what, ErrorText(ret)));
		}
	}

	void Note(std::string_view note)
	{
		if (!this->notes.empty()) this->notes += " ";
		this->notes += note;
	}

	CaseResult Result() const
	{
		if (this->failed.empty()) return {CaseState::Ok, this->notes};
		std::string text;
		for (const std::string &what : this->failed) {
			if (!text.empty()) text += "; ";
			text += what;
		}
		if (!this->notes.empty()) text += fmt::format(" ({})", this->notes);
		return {CaseState::Fail, text};
	}
};

#endif /* PEEP_CASES_H */
