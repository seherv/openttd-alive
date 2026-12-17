/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_council_gui.h The council window and the row texts the Councils list shares with it (REDESIGN.md Council window). */

#ifndef PEEPS_PEEP_COUNCIL_GUI_H
#define PEEPS_PEEP_COUNCIL_GUI_H

#include "../gfx_type.h"
#include "../town_type.h"

#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

struct CouncilItem;
struct CouncilRefusal;
struct CouncilTarget;
enum class CouncilKind : uint8_t;
struct NewsAllocatedData;
struct Vehicle;
struct Window;

/** What an item's Pays cell shows: its rate, or where its tender stands, the holder's name in its company's colour. */
struct CouncilPaysCell {
	std::string text;
	ExtendedTextColour colour;
};

/** Characters an item's title keeps room for in both windows, so a long industry name truncates rather than widening them. */
static constexpr uint COUNCIL_WHAT_COLUMN_CHARS = 30;

std::string CouncilRowTitle(const CouncilItem &item);
CouncilPaysCell CouncilPaysCellOf(const Town *t, const CouncilItem &item, bool about);
int CouncilPaysStateWidth(uint digits);
bool HasCouncilTender(const CouncilItem &item);
std::string CouncilRefusalLine(const CouncilRefusal &refusal);
std::string CouncilBidText(CouncilKind kind, int64_t sum);
int CouncilPaysWidth(bool about, uint digits);
int CouncilNowWidth(uint digits);
TextColour CouncilNowColour(const CouncilItem &item);
std::string CouncilEarnedText(int64_t earned);
int CouncilEarnedWidth(uint digits);
bool CouncilItemExists(const CouncilItem &item);
void SetCouncilHover(const Window *owner, const CouncilItem *item);
void RefreshCouncilHover();
const CouncilTarget *CouncilHoverTarget();
void SetCouncilCentreAsker(const Window *w, uint16_t kinds);
bool IsCouncilTruckOrdersVehicle(const Vehicle *v);
uint16_t CouncilOrdersCentreKinds(const Vehicle *v);
void SetCouncilClearingTool(bool picked);
void RefreshCouncilCentreOutline();
std::span<const CouncilTarget> CouncilCentreTargets();
void ShowCouncilTarget(const CouncilItem &item);
void ShowCouncilWindow(TownID town);
bool ClickCouncilRow(TownID town, size_t row);
bool ClickCouncilPays(TownID town, size_t row);
bool OpenCouncilOffers(TownID town, bool sponsor);
bool PickCouncilOffer(TownID town, bool sponsor, uint row);
bool HoverCouncilSponsorOffer(TownID town, uint row);
std::vector<std::string> DescribeCouncilSponsorOffers(TownID town);
void ShowCouncilTender(TownID town, CouncilKind kind);
std::unique_ptr<NewsAllocatedData> CouncilTenderNewsData(TownID town, CouncilKind kind);
bool ClickCouncilTender(TownID town, CouncilKind kind, std::string_view button, std::string_view typed);
void ShowCouncilsList();
bool ClickCouncilListHeadFold(size_t nth);

#endif /* PEEPS_PEEP_COUNCIL_GUI_H */
