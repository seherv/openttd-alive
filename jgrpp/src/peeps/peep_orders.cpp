/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_orders.cpp A station's switches for each industry it delivers a cargo to or takes one from (DESIGN.md Industry orders, Freight reach of a stop). */

#include "../stdafx.h"
#include "peep_orders.h"
#include "peep_world.h"
#include "../command_func.h"
#include "../company_func.h"
#include "../cargotype.h"
#include "../industry.h"
#include "../industrytype.h"
#include "../station_base.h"
#include "../window_func.h"
#include "../settings_type.h"
#include "../3rdparty/cpp-btree/btree_set.h"

#include "../safeguards.h"

bool IsPeepTakerOff(StationID station, CargoType cargo, IndustryID industry)
{
	return !_peep_world.takers_off.empty() && _peep_world.takers_off.contains({station, cargo, industry});
}

/** Whether @p industry is near @p st, so the station delivers to it. */
static bool IsNearStation(const Station *st, const Industry *industry)
{
	return std::ranges::any_of(st->industries_near, [&](const auto &close_by) { return close_by.industry == industry; });
}

std::optional<StationID> PeepTakerOffAt(const Industry *industry, CargoType cargo)
{
	for (const auto &[station, off_cargo, off_industry] : _peep_world.takers_off) {
		if (off_industry != industry->index || off_cargo != cargo) continue;
		/* A station that shrank away from the industry keeps its switch, but no longer delivers there. */
		if (IsNearStation(Station::Get(station), industry)) return station;
	}
	return std::nullopt;
}

void ForgetPeepStationTrades(StationID station)
{
	for (auto *off : {&_peep_world.takers_off, &_peep_world.suppliers_off}) {
		for (auto it = off->begin(); it != off->end();) it = std::get<StationID>(*it) == station ? off->erase(it) : std::next(it);
	}
}

void ForgetPeepIndustryTrades(IndustryID industry)
{
	for (auto *off : {&_peep_world.takers_off, &_peep_world.suppliers_off}) {
		for (auto it = off->begin(); it != off->end();) it = std::get<IndustryID>(*it) == industry ? off->erase(it) : std::next(it);
	}
	/* A station that no longer reaches it still names it, so every station is looked at (DESIGN.md Freight reach of a stop). */
	for (Station *st : Station::Iterate()) {
		if (st->built_for == industry) st->built_for = IndustryID::Invalid();
	}
}

bool IsPeepSupplierOff(StationID station, CargoType cargo, IndustryID industry)
{
	return !_peep_world.suppliers_off.empty() && _peep_world.suppliers_off.contains({station, cargo, industry});
}

bool IndustryFeedsStation(const Industry *industry, CargoType cargo, const Station *st)
{
	return industry->stations_near.contains(const_cast<Station *>(st)) && !IsPeepSupplierOff(st->index, cargo, industry->index);
}

/** Whether @p cargo can be a trade between industries at a stop: the crew cargo and mail never are. */
static bool IsTradeCargo(CargoType cargo)
{
	return IsValidCargoType(cargo) && cargo != PeepCargo() && !IsCargoInClass(cargo, CargoClass::Mail);
}

/** One side of a cargo at a stop: the industry's output when @p supplier, else its input. */
struct TradeSide {
	IndustryID industry;
	CargoType cargo;
	bool supplier;
};

/** The sides @p industry has at a stop: each trade cargo it makes, then each it takes. */
static std::vector<TradeSide> SidesOf(const Industry *industry)
{
	std::vector<TradeSide> sides;
	for (const auto &p : industry->Produced()) {
		if (IsTradeCargo(p.cargo)) sides.push_back({industry->index, p.cargo, true});
	}
	for (const auto &a : industry->Accepted()) {
		if (IsTradeCargo(a.cargo)) sides.push_back({industry->index, a.cargo, false});
	}
	return sides;
}

/** Whether @p industry trades a cargo with an industry of @p type, one making what the other takes. */
bool IndustryTradesWithType(const Industry *industry, IndustryType type)
{
	const IndustrySpec *spec = GetIndustrySpec(type);
	for (const CargoType cargo : spec->produced_cargo) {
		if (IsTradeCargo(cargo) && industry->IsCargoAccepted(cargo)) return true;
	}
	for (const CargoType cargo : spec->accepts_cargo) {
		if (IsTradeCargo(cargo) && industry->IsCargoProduced(cargo)) return true;
	}
	return false;
}

/** Whether @p other has the side of @p side's cargo that trades with it. */
static bool HasOtherSide(const Industry *other, const TradeSide &side)
{
	return side.supplier ? other->IsCargoAccepted(side.cargo) : other->IsCargoProduced(side.cargo);
}

static bool IsSideOff(StationID station, const TradeSide &side)
{
	return side.supplier ? IsPeepSupplierOff(station, side.cargo, side.industry) : IsPeepTakerOff(station, side.cargo, side.industry);
}

static void SetSide(StationID station, const TradeSide &side, bool on)
{
	auto &off = side.supplier ? _peep_world.suppliers_off : _peep_world.takers_off;
	if (on) {
		off.erase({station, side.cargo, side.industry});
	} else {
		off.insert({station, side.cargo, side.industry});
	}
}

/** Whether @p station takes or sends any cargo @p industry trades, for the station window's Also serves line. */
bool StationServesIndustry(StationID station, const Industry *industry)
{
	const std::vector<TradeSide> sides = SidesOf(industry);
	return std::ranges::any_of(sides, [&](const TradeSide &side) { return !IsSideOff(station, side); });
}

/** A station's switches as SettleTrades reads and writes them. */
struct StationSwitches {
	StationID station;

	bool IsOff(const TradeSide &side) const { return IsSideOff(this->station, side); }
	void Set(const TradeSide &side, bool on) const { SetSide(this->station, side, on); }
};

/** A new station's switches, kept aside so the build tool previews them (PreviewNewStopTrades). */
struct PreviewSwitches {
	btree::btree_set<std::tuple<IndustryID, CargoType, bool>> off;

	bool IsOff(const TradeSide &side) const { return this->off.contains({side.industry, side.cargo, side.supplier}); }
	void Set(const TradeSide &side, bool on)
	{
		if (on) {
			this->off.erase({side.industry, side.cargo, side.supplier});
		} else {
			this->off.insert({side.industry, side.cargo, side.supplier});
		}
	}
};

/**
 * Sets the starting switches of the industries @p added to a station's reached set, S1 of DESIGN.md Freight reach of a stop.
 * The station's built-for industry settles first and wins, then @p part_for, then the rest by index, each starting off where
 * the station already serves, switched on, an industry it trades that cargo with.
 * @param switches The station's switches.
 * @param added The industries it reaches now and did not before.
 * @param reached Every industry it reaches now.
 * @param built_for The station's built-for industry, or invalid.
 * @param part_for The built-for industry of the part just built, or invalid.
 */
template <typename Switches>
static void SettleTrades(Switches &switches, const std::vector<IndustryID> &added, const std::vector<IndustryID> &reached, IndustryID built_for, IndustryID part_for)
{
	std::vector<IndustryID> order = added;
	std::ranges::sort(order);
	const auto rank = [&](IndustryID id) { return id == built_for ? 0 : (id == part_for ? 1 : 2); };
	std::ranges::stable_sort(order, {}, rank);

	/* Only what stood before and the members settled ahead count as served, never a member whose switches are not set yet. */
	std::vector<IndustryID> served;
	std::ranges::copy_if(reached, std::back_inserter(served), [&](IndustryID id) { return std::ranges::find(added, id) == added.end(); });

	for (IndustryID id : order) {
		const Industry *industry = Industry::Get(id);
		if (id == built_for) {
			for (const TradeSide &side : SidesOf(industry)) {
				switches.Set(side, true);
				for (IndustryID other_id : reached) {
					if (other_id == id || !HasOtherSide(Industry::Get(other_id), side)) continue;
					switches.Set(TradeSide{other_id, side.cargo, !side.supplier}, false);
				}
			}
		} else {
			for (const TradeSide &side : SidesOf(industry)) {
				const bool traded = std::ranges::any_of(served, [&](IndustryID other_id) {
					const TradeSide other_side{other_id, side.cargo, !side.supplier};
					return other_id != id && HasOtherSide(Industry::Get(other_id), side) && !switches.IsOff(other_side);
				});
				switches.Set(side, !traded);
			}
		}
		served.push_back(id);
	}
}

/** Sets @p st's starting switches for the industries @p added to its reached set, by SettleTrades, with @p part_for the built-for industry of the part just built. */
void SettleStopTrades(Station *st, const std::vector<IndustryID> &added, IndustryID part_for)
{
	if (added.empty() || st->industry != nullptr) return;
	StationSwitches switches{st->index};
	SettleTrades(switches, added, ReachedIndustries(st), st->built_for, part_for);
	SetWindowDirty(WindowClass::StationView, st->index);
}

void OnPeepStationEmptied(Station *st)
{
	st->built_for = IndustryID::Invalid();
	ForgetPeepStationTrades(st->index);
	SetWindowDirty(WindowClass::StationView, st->index);
}

/** Whether @p st serves, switched on, an industry other than @p industry that trades a cargo with it, so a part built for @p industry stays out of it, unless @p st was built for it (DESIGN.md Freight reach of a stop). */
bool ServesTraderOf(const Station *st, IndustryID industry)
{
	if (industry == IndustryID::Invalid() || st->industry != nullptr || st->built_for == industry) return false;
	const std::vector<TradeSide> sides = SidesOf(Industry::Get(industry));
	for (IndustryID other_id : ReachedIndustries(st)) {
		if (other_id == industry) continue;
		const Industry *other = Industry::Get(other_id);
		for (const TradeSide &side : sides) {
			const TradeSide other_side{other_id, side.cargo, !side.supplier};
			if (HasOtherSide(other, side) && !IsSideOff(st->index, other_side)) return true;
		}
	}
	return false;
}

/** The industries a part on @p area reaches, by index, none when @p reaches is false, as for an airside piece. A neutral industry counts only where stations may serve it. */
static btree::btree_set<IndustryID> FootprintReachedIndustries(const TileArea &area, bool reaches)
{
	btree::btree_set<IndustryID> reached;
	if (!reaches || area.tile == INVALID_TILE) return reached;
	for (TileIndex tile : TileArea(area).Expand(CA_INDUSTRY)) {
		if (!IsTileType(tile, TileType::Industry) || !FootprintReachesIndustryTile(area, reaches, tile)) continue;
		const Industry *industry = Industry::GetByTile(tile);
		if (industry->neutral_station != nullptr && !_settings_game.station.serve_neutral_industries) continue;
		reached.insert(industry->index);
	}
	return reached;
}

/**
 * The industry a part on @p area is built for: the one on @p for_tile when the part reaches it, else the lowest index it reaches, else none.
 * A tile, not an industry, comes from the client, since the industry it meant may have closed and its index gone to another by the time the command runs.
 * @param area The tiles of the part.
 * @param reaches Whether the part's kind reaches industries at all, false for an airside piece.
 * @param for_tile The tile of the industry the player built for, or invalid.
 * @return The part's built-for industry, or invalid.
 */
IndustryID ResolvePartFor(const TileArea &area, bool reaches, TileIndex for_tile)
{
	const btree::btree_set<IndustryID> reached = FootprintReachedIndustries(area, reaches);
	if (reached.empty()) return IndustryID::Invalid();
	if (IsValidTile(for_tile) && IsTileType(for_tile, TileType::Industry) && reached.contains(GetIndustryIndex(for_tile))) return GetIndustryIndex(for_tile);
	return *reached.begin();
}

/**
 * What a new station on @p area would trade with each industry it reaches besides @p built_for, as SettleStopTrades would
 * start its switches, for the build tool's hover (docs/ui/freight-reach-views.md). Joining a station is left out.
 * @param area The tiles of the part.
 * @param reaches Whether the part's kind reaches industries at all.
 * @param built_for The industry the part would be built for, from ResolvePartFor.
 * @return Each other industry it reaches by index, with the cargos it would start switched off for.
 */
std::vector<StopTradePreview> PreviewNewStopTrades(const TileArea &area, bool reaches, IndustryID built_for)
{
	const btree::btree_set<IndustryID> reached_set = FootprintReachedIndustries(area, reaches);
	const std::vector<IndustryID> reached(reached_set.begin(), reached_set.end());
	PreviewSwitches switches;
	SettleTrades(switches, reached, reached, built_for, built_for);

	std::vector<StopTradePreview> previews;
	for (IndustryID id : reached) {
		if (id == built_for) continue;
		StopTradePreview preview{id, {}, false};
		for (const TradeSide &side : SidesOf(Industry::Get(id))) {
			if (switches.IsOff(side)) {
				preview.off.Set(side.cargo);
			} else {
				preview.served = true;
			}
		}
		previews.push_back(preview);
	}
	return previews;
}

/**
 * Switch whether @p station delivers @p cargo to @p industry, the station owner's call.
 * @param flags Operation to perform.
 * @param station The station.
 * @param cargo The cargo.
 * @param industry An industry near the station that takes the cargo.
 * @param on Whether the station delivers to it.
 * @return The cost of this operation or an error.
 */
CommandCost CmdSetStationTaker(DoCommandFlags flags, StationID station, CargoType cargo, IndustryID industry, bool on)
{
	const Station *st = Station::GetIfValid(station);
	const Industry *ind = Industry::GetIfValid(industry);
	if (st == nullptr || ind == nullptr || !IsValidCargoType(cargo) || ind->GetCargoAcceptedIndex(cargo) < 0 || !IsNearStation(st, ind)) return CMD_ERROR;
	CommandCost ret = CheckOwnership(st->owner);
	if (ret.Failed()) return ret;
	if (!flags.Test(DoCommandFlag::Execute)) return CommandCost();
	SetSide(station, TradeSide{industry, cargo, false}, on);
	SetWindowDirty(WindowClass::StationView, station);
	SetWindowDirty(WindowClass::IndustryView, industry);
	return CommandCost();
}

/**
 * Switch whether @p industry's @p cargo enters @p station, the station owner's call (DESIGN.md Freight reach of a stop).
 * @param flags Operation to perform.
 * @param station The station.
 * @param cargo The cargo.
 * @param industry An industry the station reaches that makes the cargo.
 * @param on Whether its cargo enters the station.
 * @return The cost of this operation or an error.
 */
CommandCost CmdSetStationSupplier(DoCommandFlags flags, StationID station, CargoType cargo, IndustryID industry, bool on)
{
	const Station *st = Station::GetIfValid(station);
	const Industry *ind = Industry::GetIfValid(industry);
	if (st == nullptr || ind == nullptr || !IsValidCargoType(cargo) || ind->GetCargoProducedIndex(cargo) < 0 || !ind->stations_near.contains(const_cast<Station *>(st))) return CMD_ERROR;
	CommandCost ret = CheckOwnership(st->owner);
	if (ret.Failed()) return ret;
	if (!flags.Test(DoCommandFlag::Execute)) return CommandCost();
	SetSide(station, TradeSide{industry, cargo, true}, on);
	SetWindowDirty(WindowClass::StationView, station);
	SetWindowDirty(WindowClass::IndustryView, industry);
	return CommandCost();
}

/**
 * Change which industry @p station is built for, to the one on @p for_tile, the station owner's call (DESIGN.md Freight reach of a stop).
 * Only built-for changes: the name and every switch stay, so the player renames and switches by hand.
 * A tile, not an industry, comes from the client, as for ResolvePartFor.
 * @param flags Operation to perform.
 * @param station The station.
 * @param for_tile A tile of an industry the station reaches.
 * @return The cost of this operation or an error.
 */
CommandCost CmdSetStationBuiltFor(DoCommandFlags flags, StationID station, TileIndex for_tile)
{
	Station *st = Station::GetIfValid(station);
	if (st == nullptr || st->industry != nullptr || !IsValidTile(for_tile) || !IsTileType(for_tile, TileType::Industry)) return CMD_ERROR;
	const IndustryID industry = GetIndustryIndex(for_tile);
	const std::vector<IndustryID> reached = ReachedIndustries(st);
	if (std::ranges::find(reached, industry) == reached.end()) return CMD_ERROR;
	CommandCost ret = CheckOwnership(st->owner);
	if (ret.Failed()) return ret;
	if (!flags.Test(DoCommandFlag::Execute)) return CommandCost();
	st->built_for = industry;
	SetWindowDirty(WindowClass::StationView, station);
	return CommandCost();
}
