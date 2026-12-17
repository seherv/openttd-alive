/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_name.cpp The letters, numbers, colours and names of lines (DESIGN.md Line names). */

#include "../stdafx.h"
#include "peep_line_name.h"
#include "peep.h"
#include "peep_line.h"
#include "peep_line_cmd.h"
#include "peep_line_gui.h"
#include "../cargotype.h"
#include "../command_func.h"
#include "../company_func.h"
#include "../core/utf8.hpp"
#include "../group.h"
#include "../order_base.h"
#include "../road.h"
#include "../sl/extended_ver_sl.h"
#include "../station_base.h"
#include "../string_func.h"
#include "../strings_func.h"
#include "../town.h"
#include "../townname_func.h"
#include "../vehicle_base.h"

#include "../table/strings.h"

#include <algorithm>
#include <array>
#include <set>

#include "../safeguards.h"

/** Words that say nothing about a place, in the languages of the world's names. */
static constexpr std::string_view SMALL_WORDS[] = {"DE", "DEL", "LA", "LAS", "LOS", "EL", "Y", "OF", "THE", "ON", "IN", "UPON"};

/** Plain letters of U+00C0 to U+017F, a space where a character stands for none. */
static constexpr std::string_view PLAIN_LATIN =
		"AAAAAAACEEEEIIII" "DNOOOOO OUUUUYTS" "AAAAAAACEEEEIIII" "DNOOOOO OUUUUYTY"
		"AAAAAACCCCCCCCDD" "DDEEEEEEEEEEGGGG" "GGGGHHHHIIIIIIII" "IIIIJJKKKLLLLLLL"
		"LLLNNNNNNNNNOOOO" "OOOORRRRRRSSSSSS" "SSTTTTTTUUUUUUUU" "UUUUWWYYYZZZZZZS";
static_assert(PLAIN_LATIN.size() == 0x180 - 0xC0);

static constexpr bool IsDigit(char c)
{
	return c >= '0' && c <= '9';
}

/** The capital A to Z or the digit @p c stands for, 0 for none. */
static char PlainCapital(char32_t c)
{
	if (c >= 'a' && c <= 'z') return static_cast<char>(c - 'a' + 'A');
	if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return static_cast<char>(c);
	if (c >= 0x218 && c <= 0x21B) return c <= 0x219 ? 'S' : 'T';
	if (c < 0xC0 || c >= 0x180) return 0;
	const char plain = PLAIN_LATIN[c - 0xC0];
	return plain == ' ' ? 0 : plain;
}

/** The words of @p name that count, in capitals, with a joined name such as Casapelícano split in two. Never empty. */
static std::vector<std::string> NameWords(std::string_view name)
{
	std::vector<std::string> words;
	std::string word;
	const auto finish_word = [&]() {
		if (!word.empty() && std::ranges::find(SMALL_WORDS, word) == std::end(SMALL_WORDS)) {
			const auto splits = [&](std::string_view head) { return word.size() >= head.size() + 3 && std::ranges::equal(head, word | std::views::take(head.size()), {}, PlainCapital); };
			const auto heads = GetBugosJoinedHeads();
			const auto head = std::ranges::find_if(heads, splits);
			if (head != heads.end()) {
				words.push_back(word.substr(0, head->size()));
				word.erase(0, head->size());
			}
			words.push_back(word);
		}
		word.clear();
	};
	for (char32_t c : Utf8View(name)) {
		if (c == ' ' || c == '-' || c == 0xA0) {
			finish_word();
		} else if (const char plain = PlainCapital(c); plain != 0) {
			word += plain;
		}
	}
	finish_word();
	if (words.empty()) words.emplace_back("L");
	return words;
}

std::vector<std::string> LineRouteLetterChoices(std::string_view name)
{
	const std::vector<std::string> words = NameWords(name);
	std::vector<std::string> choices;
	if (words.size() == 1) {
		const std::string &word = words.front();
		choices.push_back(word.substr(0, 2));
		for (char c : word.substr(std::min<size_t>(2, word.size()))) choices.push_back(word.substr(0, 2) + c);
		return choices;
	}
	const std::string &first = words[0];
	const std::string &second = words[1];
	const std::string pair{first.front(), second.front()};
	choices.push_back(pair);
	if (words.size() > 2) choices.push_back(pair + words[2].front());
	for (char c : second.substr(1)) choices.push_back(pair + c);
	for (char c : first.substr(1)) choices.push_back(std::string{first.front(), c, second.front()});
	return choices;
}

std::vector<std::string> LineRailLetterChoices(std::string_view name)
{
	static constexpr std::string_view VOWELS = "AEIOU";
	const std::vector<std::string> words = NameWords(name);
	std::vector<std::string> choices;
	for (const std::string &word : words) {
		if (!IsDigit(word.front())) choices.emplace_back(1, word.front());
	}
	for (const std::string &word : words) {
		for (char c : word.substr(1)) {
			if (!IsDigit(c) && VOWELS.find(c) == std::string_view::npos) choices.emplace_back(1, c);
		}
	}
	const std::vector<std::string> pairs = LineRouteLetterChoices(name);
	choices.insert(choices.end(), pairs.begin(), pairs.end());
	return choices;
}

/** The first of @p choices that @p taken does not hold, else the first with the lowest number from 2 that makes it free. */
template <class Taken>
static std::string FirstFree(const std::vector<std::string> &choices, std::string_view before_number, Taken taken)
{
	const auto free = std::ranges::find_if_not(choices, taken);
	if (free != choices.end()) return *free;
	for (uint n = 2;; n++) {
		const std::string numbered = fmt::format("{}{}{}", choices.front(), before_number, n);
		if (!taken(numbered)) return numbered;
	}
}

/** Whether @p line was made of trains or trams, for a line with no number yet. */
static bool RunsOnRails(const Line &line)
{
	if (LineVehicleType(line) == VehicleType::Train) return true;
	return line.road_type != INVALID_ROADTYPE && RoadTypeIsTram(line.road_type);
}

static std::vector<const Line *> OtherLinesOfCompany(const Line &line)
{
	std::vector<const Line *> others;
	for (const Line *other : Line::Iterate()) {
		if (other->index != line.index && other->GetOwner() == line.GetOwner() && !other->letters.empty()) others.push_back(other);
	}
	return others;
}

std::vector<StationID> LineOpenStops(std::vector<StationID> stops)
{
	if (stops.size() > 1 && stops.back() == stops.front()) stops.pop_back();
	return stops;
}

bool LineIsLoop(const Line &line, const std::vector<StationID> &stops)
{
	if (line.shape != LineShape::Loop) return false;
	const std::vector<StationID> open = LineOpenStops(stops);
	const std::set<StationID> stations(open.begin(), open.end());
	return open.size() >= 3 && stations.size() == open.size();
}

StationID LineFarEnd(const std::vector<StationID> &stops)
{
	StationID far_end = StationID::Invalid();
	std::set<StationID> called;
	for (StationID station : stops) {
		if (called.insert(station).second) far_end = station;
	}
	return far_end;
}

static const Town *StationTown(StationID station)
{
	const Station *st = Station::GetIfValid(station);
	return st == nullptr ? nullptr : st->town;
}

/** The towns @p stops stand in, the first one's first, each once. */
static std::vector<TownID> StopTowns(const std::vector<StationID> &stops)
{
	std::vector<TownID> towns;
	for (StationID station : stops) {
		const Town *town = StationTown(station);
		if (town != nullptr && std::ranges::find(towns, town->index) == towns.end()) towns.push_back(town->index);
	}
	return towns;
}

static std::string TownText(TownID town)
{
	return Town::IsValidID(town) ? GetString(STR_TOWN_NAME, town) : std::string{};
}

std::string LineDefaultPlace(const Line &line)
{
	if (!RunsOnRails(line)) return {};
	const std::vector<StationID> stops = LineTypedStops(line);
	const StationID far_end = LineFarEnd(stops);
	const std::string far_name = Station::IsValidID(far_end) ? GetString(STR_STATION_NAME, far_end) : std::string{};
	std::string place;
	if (LineIsLoop(line, stops)) {
		place = TownText(line.home);
	} else if (LineVehicleType(line) == VehicleType::Road && StopTowns(stops).size() == 1) {
		place = StationOwnName(far_end);
	} else if (const Town *town = StationTown(far_end); town != nullptr) {
		place = TownText(town->index);
	}
	std::vector<std::string> choices;
	for (const std::string &name : {place, far_name}) {
		if (!name.empty()) choices.push_back(name);
	}
	if (choices.empty()) choices.emplace_back("L");
	const std::vector<const Line *> others = OtherLinesOfCompany(line);
	return FirstFree(choices, " ", [&](const std::string &name) { return std::ranges::find(others, name, &Line::named_for) != others.end(); });
}

std::string LineDefaultLetters(const Line &line, std::string_view place)
{
	const std::vector<const Line *> others = OtherLinesOfCompany(line);
	const auto taken = [&](const std::string &letters) { return std::ranges::find(others, letters, &Line::letters) != others.end(); };
	if (RunsOnRails(line)) return FirstFree(LineRailLetterChoices(place), {}, taken);

	/** How often the home town's lines have some letters, and the lowest number they have with them. */
	struct Use {
		std::string letters;
		uint lines;
		uint16_t lowest;
	};
	std::vector<Use> uses;
	for (const Line *other : others) {
		if (other->home != line.home || other->IsRail()) continue;
		const auto use = std::ranges::find(uses, other->letters, &Use::letters);
		if (use == uses.end()) {
			uses.emplace_back(other->letters, 1, other->number);
		} else {
			use->lines++;
			use->lowest = std::min(use->lowest, other->number);
		}
	}
	const auto better = [](const Use &a, const Use &b) {
		if (a.lines != b.lines) return a.lines > b.lines;
		return a.lowest != b.lowest ? a.lowest < b.lowest : a.letters < b.letters;
	};
	if (!uses.empty()) return std::ranges::min_element(uses, better)->letters;

	const std::vector<std::string> choices = LineRouteLetterChoices(TownText(line.home));
	const auto free = std::ranges::find_if_not(choices, taken);
	if (free != choices.end()) return *free;
	const auto taken_by_rail = [&](const std::string &letters) { return std::ranges::any_of(others, [&](const Line *other) { return other->IsRail() && other->letters == letters; }); };
	return FirstFree(choices, {}, taken_by_rail);
}

uint16_t LineDefaultNumber(const Line &line, std::string_view letters)
{
	if (RunsOnRails(line)) return 0;
	std::vector<uint16_t> used;
	for (const Line *other : OtherLinesOfCompany(line)) {
		if (other->letters == letters) used.push_back(other->number);
	}
	uint16_t number = 1;
	while (std::ranges::find(used, number) != used.end()) number++;
	return number;
}

/** Name @p line for the place the rules pick today, and say whether it runs round. */
static void NameForPlace(Line &line)
{
	line.named_for = LineDefaultPlace(line);
	line.named_loop = RunsOnRails(line) && LineIsLoop(line, LineTypedStops(line));
}

void NameLine(Line &line)
{
	const std::vector<StationID> stops = LineTypedStops(line);
	const Town *home = stops.empty() ? nullptr : StationTown(stops.front());
	line.home = home == nullptr ? TownID::Invalid() : home->index;
	NameForPlace(line);
	line.letters = LineDefaultLetters(line, line.named_for);
	line.number = LineDefaultNumber(line, line.letters);
}

void RenameRailLine(Line &line)
{
	NameForPlace(line);
	if (!line.own_letters) line.letters = LineDefaultLetters(line, line.named_for);
}

Colours LineFreeColour(const Line &line)
{
	const std::vector<TownID> towns = StopTowns(line.stops);
	std::array<uint, to_underlying(Colours::End)> uses{};
	for (const Line *other : Line::Iterate()) {
		if (other->index == line.index) continue;
		const std::vector<TownID> other_towns = StopTowns(other->stops);
		if (std::ranges::find_first_of(towns, other_towns) != towns.end()) uses[to_underlying(LineColour(*other))]++;
	}
	return static_cast<Colours>(std::ranges::min_element(uses) - uses.begin());
}

bool ValidLineLetters(std::string_view letters)
{
	const auto valid = [](char c) { return (c >= 'A' && c <= 'Z') || IsDigit(c); };
	return !letters.empty() && letters.size() <= LINE_MAX_LETTERS && std::ranges::all_of(letters, valid);
}

const Line *LineCodeHolder(const Line &line, std::string_view letters, uint16_t number)
{
	for (const Line *other : OtherLinesOfCompany(line)) {
		const bool other_kind = other->IsRail() != (number == 0);
		if (other->letters == letters && (other_kind || other->number == number)) return other;
	}
	return nullptr;
}

void ForgetLineHome(TownID town)
{
	for (Line *line : Line::Iterate()) {
		if (line->home == town) line->home = TownID::Invalid();
	}
}

/** Whether @p name is the "Line 12" that lines were given before they had codes, which no player typed. */
static bool IsOldDefaultName(std::string_view name)
{
	static constexpr std::string_view HEAD = "Line ";
	const std::string_view number = name.substr(std::min(HEAD.size(), name.size()));
	return name.starts_with(HEAD) && !number.empty() && std::ranges::all_of(number, IsDigit);
}

void AfterLoadLineNames()
{
	if (SlXvIsFeaturePresent(XSLFI_PEEPS, 7)) return;
	for (Line *line : Line::Iterate()) {
		Group *g = Group::Get(line->group);
		if (IsOldDefaultName(g->name)) g->name.clear();
		NameLine(*line);
	}
}

/**
 * Change a line's letters, number and name.
 * @param flags Operation to perform.
 * @param line_id The line.
 * @param letters Its letters, 1 to 4 of A to Z and 0 to 9.
 * @param number Its number, 0 on a train or tram line.
 * @param choice Whether the name stays, goes back to the default or becomes @p name.
 * @param name The player's own name, empty with any other choice.
 * @return The cost or an error.
 */
CommandCost CmdRenameLine(DoCommandFlags flags, LineID line_id, const std::string &letters, uint16_t number, LineNameChoice choice, const std::string &name)
{
	Line *line = Line::GetIfValid(line_id);
	if (line == nullptr || line->GetOwner() != _current_company || choice >= LineNameChoice::End) return CMD_ERROR;
	if (!ValidLineLetters(letters)) return CommandCost(STR_ERROR_LINE_BAD_LETTERS);
	if (line->IsRail() && number != 0) return CommandCost(STR_ERROR_LINE_RAIL_NUMBER);
	if (!line->IsRail() && number != line->number && (number == 0 || number > LINE_MAX_NUMBER)) {
		CommandCost error(STR_ERROR_LINE_BAD_NUMBER);
		error.SetEncodedMessage(GetEncodedString(STR_ERROR_LINE_BAD_NUMBER, LINE_MAX_NUMBER));
		return error;
	}
	if (name.empty() != (choice != LineNameChoice::Own) || Utf8StringLength(name) >= MAX_LENGTH_GROUP_NAME_CHARS) return CMD_ERROR;
	if (const Line *holder = LineCodeHolder(*line, letters, number); holder != nullptr) {
		CommandCost error(STR_ERROR_LINE_CODE_TAKEN);
		if (IsLocalCompany()) error.SetEncodedMessage(GetEncodedString(STR_ERROR_LINE_CODE_TAKEN, letters, PeepLineName(*holder)));
		return error;
	}
	if (!flags.Test(DoCommandFlag::Execute)) return CommandCost();

	if (choice == LineNameChoice::Default) NameForPlace(*line);
	if (letters != line->letters) line->own_letters = letters != LineDefaultLetters(*line, line->named_for);
	line->letters = letters;
	line->number = number;
	Group *g = Group::Get(line->group);
	if (choice != LineNameChoice::Keep) g->name = name;
	InvalidateGroupNameWindows(g);
	InvalidateLineWindows(line->index);
	return CommandCost();
}

std::vector<std::string> LineNameFaults()
{
	std::vector<std::string> faults;
	for (const Line *line : Line::Iterate()) {
		const std::string code = fmt::format("line {} of company {}, '{}' {} '{}'", line->index, line->GetOwner() + 1, line->letters, line->number, line->named_for);
		if (!ValidLineLetters(line->letters)) faults.push_back(code + ": bad letters");
		if (line->IsRail() != RunsOnRails(*line) || line->named_for.empty() == line->IsRail()) faults.push_back(code + ": not the kind of its vehicles");
		const Line *holder = LineCodeHolder(*line, line->letters, line->number);
		if (holder != nullptr) faults.push_back(fmt::format("{}: the code of line {}", code, holder->index));
		if (!line->IsRail()) continue;
		for (const Line *other : OtherLinesOfCompany(*line)) {
			if (other->named_for == line->named_for) faults.push_back(fmt::format("{}: named as line {}", code, other->index));
		}
	}
	return faults;
}

std::vector<StationID> LineTypedStops(const Line &line)
{
	const Vehicle *v = FirstLineMember(line);
	if (v == nullptr) return line.stops;
	std::vector<StationID> stops;
	const VehicleOrderID typed = LineTypedOrders(line, v);
	for (VehicleOrderID i = 0; i < typed; i++) {
		const Order *order = v->GetOrder(i);
		if (order->IsType(OT_GOTO_STATION)) stops.push_back(order->GetDestination().ToStationID());
	}
	return stops;
}

uint LineStopNumber(const Line &line, StationID station)
{
	std::vector<StationID> numbered;
	for (StationID stop : LineTypedStops(line)) {
		if (std::ranges::find(numbered, stop) == numbered.end()) numbered.push_back(stop);
		if (stop == station) return static_cast<uint>(std::ranges::find(numbered, stop) - numbered.begin()) + 1;
	}
	return 0;
}

std::string StationOwnName(StationID station)
{
	const Station *st = Station::GetIfValid(station);
	if (st == nullptr) return {};
	if (!st->name.empty()) return std::string{st->name};
	const StationSignWord word = st->GetSignWord();
	return word.small == STR_NULL ? GetString(STR_STATION_NAME, station) : GetString(word.small, word.param);
}

/** The cargos of a line that takes no passengers. Empty on one that does, or with no vehicle. */
static std::set<CargoType> LineFreight(const Line &line)
{
	std::set<CargoType> cargos;
	for (const LineVehicle &lv : line.vehicles) {
		const Vehicle *v = IsLineMember(line, lv.vehicle) ? Vehicle::Get(lv.vehicle) : nullptr;
		for (; v != nullptr; v = v->Next()) {
			if (v->cargo_cap == 0 || !IsValidCargoType(v->cargo_type)) continue;
			if (IsCargoInClass(v->cargo_type, CargoClass::Passengers)) return {};
			cargos.insert(v->cargo_type);
		}
	}
	return cargos;
}

/** One word for all of @p freight: the cargo, Food for groceries of several, else Freight. */
static std::string FreightWord(const std::set<CargoType> &freight)
{
	if (freight.size() == 1) return GetString(CargoSpec::Get(*freight.begin())->name);
	const bool all_food = std::ranges::all_of(freight, [](CargoType cargo) { return IsPeepFoodCargo(cargo); });
	return GetString(all_food ? STR_LINE_ROUTE_FOOD : STR_LINE_ROUTE_FREIGHT);
}

std::string LineCodeText(const Line &line)
{
	return line.IsRail() ? line.letters : fmt::format("{} {}", line.letters, line.number);
}

/** The name the player gave @p line, empty while it has the default one. */
static std::string_view LineOwnName(const Line &line)
{
	const Group *g = Group::GetIfValid(line.group);
	return g == nullptr ? std::string_view{} : std::string_view{g->name};
}

/** Where a route line runs, from its stops alone. */
static std::string DefaultRouteWords(const Line &line)
{
	std::vector<StationID> stops = LineTypedStops(line);
	std::erase_if(stops, [](StationID station) { return !Station::IsValidID(station); });
	if (stops.empty()) return {};

	const StationID far_end = LineFarEnd(stops);
	const bool loop = LineIsLoop(line, stops);
	const std::vector<TownID> towns = StopTowns(stops);
	const bool one_town = towns.size() == 1;
	const bool ends_at_home = StationTown(far_end)->index == towns.front();
	const std::string far_place = ends_at_home ? StationOwnName(far_end) : TownText(StationTown(far_end)->index);

	const std::set<CargoType> freight = LineFreight(line);
	if (!freight.empty()) {
		const std::string load = FreightWord(freight);
		const bool mail = freight.size() == 1 && IsCargoInClass(*freight.begin(), CargoClass::Mail);
		if (loop && mail) return GetString(STR_LINE_ROUTE_LOOP, load);
		return GetString(STR_LINE_ROUTE_BETWEEN, load, far_place);
	}
	const std::string first_stop = StationOwnName(stops.front());
	if (loop) return GetString(STR_LINE_ROUTE_LOOP, one_town ? first_stop : TownText(towns.back()));
	if (far_end == stops.front()) return first_stop;
	if (!ends_at_home) return GetString(STR_LINE_ROUTE_TO, far_place);
	return GetString(STR_LINE_ROUTE_BETWEEN, first_stop, far_place);
}

std::string LineRouteWords(const Line &line)
{
	const std::string_view own_name = LineOwnName(line);
	return own_name.empty() ? DefaultRouteWords(line) : std::string{own_name};
}

/** The default name of a rail line named for @p place. */
static std::string RailLineName(const std::string &place, bool loop)
{
	return GetString(loop ? STR_LINE_NAME_RAIL_LOOP : STR_LINE_NAME_RAIL, place);
}

std::string LineShortName(const Line &line)
{
	if (!line.IsRail()) return LineCodeText(line);
	const std::string_view own_name = LineOwnName(line);
	return own_name.empty() ? RailLineName(line.named_for, line.named_loop) : std::string{own_name};
}

std::string LineDefaultName(const Line &line)
{
	return line.IsRail() ? RailLineName(LineDefaultPlace(line), LineIsLoop(line, LineTypedStops(line))) : DefaultRouteWords(line);
}

std::string PeepLineName(const Line &line)
{
	if (line.IsRail()) return LineShortName(line);
	const std::string words = LineRouteWords(line);
	return words.empty() ? LineCodeText(line) : fmt::format("{} {}", LineCodeText(line), words);
}
