/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file industry_fields.h The rules a farm's fields keep: one block joined to its buildings, a size set by its output, an open front, and who may take a field (DESIGN.md Farm fields). */

#ifndef INDUSTRY_FIELDS_H
#define INDUSTRY_FIELDS_H

#include "command_type.h"
#include "industry.h"
#include "industrytype.h"
#include "tilearea_type.h"

#include <optional>
#include <span>
#include <string>
#include <vector>

/** How far a farm's fields reach from its buildings, so the box they keep to is its site grown by this much. */
static constexpr int FARM_REACH = 20;

bool IsFieldFarmType(IndustryType type);
bool IsFieldFarm(const Industry *i);
Industry *GetLivingFarm(TileIndex tile);
bool IsLivingField(TileIndex tile);
TileArea FarmBox(const Industry *i);
uint CountFarmFields(const Industry *i);
bool FarmServed(const Industry *i);
uint16_t FarmSizeFromRates(const Industry *i);
void SetFarmRatesByHand(Industry *farm);
DiagDirection FarmFaceToward(const TileArea &site, TileIndex target);

bool TownMayTakeField(TileIndex tile);
bool ClearForcesFields();
CommandCost WorksMayTakeFields(std::span<const TileIndex> tiles);
CommandCost WorksMayTakeFields(const TileArea &area);
void TakeWorksFields(std::span<const TileIndex> tiles);
void TakeWorksFields(const TileArea &area);
std::vector<TileIndex> FarmFieldsLostWith(TileIndex tile);
void LoseFarmFields(Industry *farm, std::span<const TileIndex> lost, bool scale);

/** What a company drag over a farm's living fields takes from it as one loss: the dragged fields first, then every field they cut off (R28). */
struct FarmDragLoss {
	IndustryID farm = IndustryID::Invalid();
	std::vector<TileIndex> lost{};
	size_t dragged = 0; ///< How many of @c lost lie in the drag.
	uint fields = 0;    ///< The farm's living fields before the loss.

	std::span<const TileIndex> Dragged() const { return std::span(this->lost).first(this->dragged); }
	std::span<const TileIndex> CutOff() const { return std::span(this->lost).subspan(this->dragged); }
	Money Price() const;
	bool Closes() const;
	uint OutputDropPercent() const;
};

std::vector<FarmDragLoss> FarmDragLosses(TileIndex tile, TileIndex start_tile, bool diagonal);

/**
 * The living fields of a company drag while it runs. The first of a farm's fields the drag clears pays a field price for each field the farm
 * loses and takes the whole loss, and its other fields clear for nothing, so a drag's test run prices what its clear takes (R28). A farm whose
 * buildings the drag clears before its fields, as the magic bulldozer can, closes there, and its fields clear as fields of no farm.
 */
class FarmDragTake {
public:
	FarmDragTake(TileIndex tile, TileIndex start_tile, bool diagonal, DoCommandFlags flags);
	~FarmDragTake();
	FarmDragTake(const FarmDragTake &) = delete;
	FarmDragTake &operator=(const FarmDragTake &) = delete;

	const std::vector<FarmDragLoss> &Losses() const { return this->losses; }
	void PriceApart();
	std::optional<CommandCost> Clear(TileIndex tile, DoCommandFlags flags);

private:
	std::vector<FarmDragLoss> losses;
	std::vector<TileIndex> razed; ///< Sorted fields of the farms the drag closes first.
	std::vector<bool> paid;
	bool execute_run;
	FarmDragTake *outer;
};

std::optional<CommandCost> ClearDragField(TileIndex tile, DoCommandFlags flags);

uint FarmRoomNeeded(IndustryType type, size_t site);
std::optional<DiagDirection> PickFarmFront(TileIndex tile, const IndustryTileLayout &layout, TileIndex toward, uint room);
void PlantNewFarm(Industry *i);
void FarmMonthlyTry(Industry *i);
bool FarmShortOfLand(const Industry *i);
bool FarmHasRoom(const Industry *i);
bool FarmMayLetGo(const Industry *i);
uint SumProductRates(const Industry *i);
uint SumTableRates(const Industry *i);
void ScaleIndustryRates(Industry *i, uint before, uint after);
void FollowFarmSize(Industry *i, uint rates_before);

std::optional<TileIndex> FarmClosedLand(const Industry *i);
std::vector<std::string> FarmCheckProblems();

/** The open land of a farm's box grown by one, labelled by the ways-in walls, so a test can check that planting split none of it. */
struct FarmBoxLand {
	TileArea box{};
	std::vector<uint16_t> labels{};
	uint16_t count = 0;

	explicit FarmBoxLand(const TileArea &box);
	bool StaysWhole() const;
};

#endif /* INDUSTRY_FIELDS_H */
