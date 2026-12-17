/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_council.h The town councils' items, their monthly counters and the review that pays them (DESIGN.md Council, the first wishes). */

#ifndef PEEP_COUNCIL_H
#define PEEP_COUNCIL_H

#include "../company_type.h"
#include "../date_type.h"
#include "../industry_type.h"
#include "../station_type.h"
#include "../strings_id_type.h"
#include "../tilearea_type.h"
#include "../town_type.h"
#include "../vehicle_type.h"
#include "../3rdparty/cpp-btree/btree_map.h"
#include "../3rdparty/cpp-btree/btree_set.h"
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

/** What a council item asks of the companies, in the order of the allotment table. */
enum class CouncilKind : uint8_t {
	Train,   ///< A train to a named city.
	Waits,   ///< Shorter waits at the town's stops.
	Stop,    ///< A stop in a quarter no stop reaches.
	Workers, ///< Workers brought to an industry short of them.
	Trucks,  ///< Trucks kept off the old centre.
	QuietNights,    ///< Few night landings and freight trains near homes.
	Barriers,       ///< Level crossings near homes kept open.
	StoppingTrains, ///< Passenger trains through the town stop in it.
	CleanCentre,    ///< Few diesel buses in the old centre.
	End,
};
static constexpr uint COUNCIL_KINDS = static_cast<uint>(CouncilKind::End);
static_assert(COUNCIL_KINDS <= 16, "PeepCouncils::town_kinds holds a bit per kind");

/** Bit of @p kind in a mask of kinds, such as #PeepCouncils::town_kinds. */
constexpr uint16_t CouncilKindBit(CouncilKind kind)
{
	return static_cast<uint16_t>(1U << static_cast<uint>(kind));
}

/** Residents from which a town has a council. */
static constexpr uint32_t COUNCIL_RESIDENTS = 300;
/** Months an item runs on after its first met month before it ends. */
static constexpr uint16_t COUNCIL_MET_MONTHS = 12;
static constexpr uint16_t COUNCIL_NEVER_MET = UINT16_MAX;

/** Residents from which a town puts what its council wants to tender. */
static constexpr uint32_t COUNCIL_TENDER_RESIDENTS = 2000;
/** Days a tender stays open after its first bid. */
static constexpr int COUNCIL_TENDER_DAYS = 30;
/** Reviews a tender's winner holds the item for. */
static constexpr uint8_t COUNCIL_HOLD_MONTHS = 36;
/** Short reviews in a row after which the council takes an item back from its holder. */
static constexpr uint8_t COUNCIL_SHORT_MONTHS = 3;
/** Reviews after a takeover in which every other company earns a quarter more from the item and no tender opens on it. */
static constexpr uint8_t COUNCIL_BONUS_MONTHS = 12;
/** Reviews after a lobby before any company may lobby that town again. */
static constexpr uint8_t COUNCIL_LOBBY_MONTHS = 12;
/** Months of a rule's allotment a lobby costs. */
static constexpr uint COUNCIL_LOBBY_PRICE_MONTHS = 6;

/** Months of reviews a sponsored site lifts the town's rating aim of the company that paid for it. */
static constexpr uint8_t COUNCIL_SPONSOR_MONTHS = 60;
/** Rating points a running sponsorship adds to the aim of the company that paid for it. */
static constexpr int COUNCIL_SPONSOR_LIFT = 100;
/** Residents from which a town takes a district by a station (DESIGN.md Council sponsor sites, A district by your station). */
static constexpr uint32_t COUNCIL_DISTRICT_RESIDENTS = 1000;
/** Homes a district must hold before its clock runs out. */
static constexpr uint8_t COUNCIL_DISTRICT_HOMES = 12;
/** Tiles from a district's centre to the edge of its block, 9x9, where "Paid for by" reads on the town's homes and the window's hover outlines. */
static constexpr int COUNCIL_DISTRICT_BLOCK_RADIUS = 4;
/** Reviews a district's clock runs before a short district stops and pays back. */
static constexpr uint8_t COUNCIL_DISTRICT_REVIEWS = 12;
/** Base money of a district's price that pays for its homes, the only part a short district pays back. */
static constexpr int64_t COUNCIL_DISTRICT_HOMES_PRICE = 40000;
/** Residents from which a town co-funds an industry (DESIGN.md Council sponsor sites, A co-funded industry). */
static constexpr uint32_t COUNCIL_INDUSTRY_RESIDENTS = 2000;
/** Reviews after a co-funding before any company may co-fund in that town again. */
static constexpr uint8_t COUNCIL_INDUSTRY_REST = 60;
/** Months of the town's budget the council's half of a co-funded industry is capped at, the lobby's unit. */
static constexpr int64_t COUNCIL_INDUSTRY_BUDGET_MONTHS = 6;
/** Tiles past the edge of the town's thinning plots where the site search for a co-funded industry starts. */
static constexpr uint COUNCIL_INDUSTRY_EDGE_GAP = 2;
/** Tiles the site search for a co-funded industry reaches past its first ring. */
static constexpr uint COUNCIL_INDUSTRY_REACH = 24;

/** A site a company can pay a town to lay at once. */
enum class CouncilSite : uint8_t {
	SportsField, ///< A pitch zone and its house.
	Allotments,  ///< An allotment zone and its plots.
	District,    ///< A satellite the town grows by a company's station.
	Industry,    ///< An industry the company and the council fund together, which the town sites.
	End,
};

/** A site a company paid for. The record outlives the lift as the site's plaque, until the company or the town goes. */
struct CouncilSponsorship {
	TownID town = TownID::Invalid();
	CompanyID company = CompanyID::Invalid();
	CouncilSite site = CouncilSite::End;
	TileArea area{};     ///< The zone laid, whose tiles' land information names the company.
	uint8_t months = 0;  ///< Reviews left in the rating lift, 0 once it ran out.
	StationID station = StationID::Invalid(); ///< A district's station, invalid once it went.
	TileIndex centre = INVALID_TILE; ///< A district's satellite centre.
	int64_t refund_base = 0; ///< What a refund is figured from and never passes: a district's homes money, an industry's company share, as paid.
	uint8_t reviews = 0;     ///< Reviews left on a district's clock, 0 once delivered or paid back.
	uint8_t homes = 0;       ///< Homes the district held at its last review, or when it stopped.
	IndustryID industry = IndustryID::Invalid(); ///< A co-funded industry, invalid once it went.
};

/** A bid in a council tender. */
struct CouncilBid {
	CompanyID company = CompanyID::Invalid();
	int64_t sum = 0;    ///< Base money a month for waits and a stop, hundredths of base money a rider for a train and workers.
	EconTime::Date date{};
};

/** One item a council holds. Counters run over the month and are paid out and cleared at the town's review. */
struct CouncilItem {
	CouncilKind kind = CouncilKind::End;
	TownID town = TownID::Invalid();
	TownID named = TownID::Invalid();        ///< The city a train item asks a train to.
	IndustryID industry = IndustryID::Invalid(); ///< The industry a workers item brings workers to.
	int8_t cell_x = 0;                       ///< The cell of a stop item, in 8 tile steps from the town's centre.
	int8_t cell_y = 0;
	uint32_t wanted = 0;                     ///< Riders a month a train or workers item wants, the trucks, night events or diesel buses a peep day a trucks, quiet nights or clean centre item allows, a crossing's barred minutes an hour, or the stops a peep day.
	uint16_t age = 0;                        ///< Reviews since it was raised.
	uint16_t met_age = COUNCIL_NEVER_MET;    ///< Reviews since its first met month.
	uint8_t unmet = 0;                       ///< Unmet reviews in a row.
	bool met = false;                        ///< Met at the last review.
	bool met_news = false;                   ///< The news of its first meeting went out.
	bool cofunded = false;                   ///< The workers item a co-funded industry raised, held past the town's count beside an ordinary workers item.
	uint32_t figure = 0;                     ///< What its Now reads at the last review: riders, the town's wait, residents reached, filled shifts or trucks a day.
	uint32_t figure_of = 0;                  ///< What that figure is set against: wanted riders, patience, the cell's residents, jobs or the limit.
	int64_t paid = 0;                        ///< Paid out at the last review, less fees, in base money.
	btree::btree_map<CompanyID, int64_t> earned; ///< What each company got at the last review, less fees, in base money.
	btree::btree_map<CompanyID, uint32_t> riders; ///< Train or workers riders this month by the company that carried them.
	std::vector<CouncilBid> bids;            ///< The open tender's bids in the order placed, each lower than the one before, so the last is the lowest.
	EconTime::Date tender_close{};           ///< When the open tender closes, while it has bids.
	CompanyID holder = CompanyID::Invalid(); ///< The company that won the last tender, while it holds the item.
	int64_t held_sum = 0;                    ///< The holder's winning bid, in a bid's unit.
	uint8_t held_months = 0;                 ///< Reviews left in the hold.
	uint8_t short_months = 0;                ///< The holder's short reviews in a row.
	CompanyID former = CompanyID::Invalid(); ///< The holder the council took the item from, which the bonus year leaves out.
	uint8_t bonus_months = 0;                ///< Reviews left in the bonus year after a takeover.
	uint8_t idle_months = 0;                 ///< Reviews in a row with no pass, which end a stopping trains item at 12.
};

/** A company's pickups in a town this month and the minutes they waited. */
struct CouncilWait {
	uint32_t boarded = 0;
	uint32_t minutes = 0;
};

/** A company's night and day events in a town this month: landings at an airport the town hears and freight trains entering its homes. */
struct CouncilEvents {
	uint32_t night = 0;
	uint32_t day = 0;
};

/** A company's bus days in a town's old centre this month: each bus seen there on a peep day, diesel or clean. */
struct CouncilBusDays {
	uint32_t diesel = 0;
	uint32_t clean = 0;
};

/** The bar start of a crossing that is open now. */
static constexpr ScaledTickCounter COUNCIL_NOT_BARRED = UINT64_MAX;

/** A level crossing near homes and its barred time this month, kept until the crossing goes. */
struct CouncilCrossing {
	TownID town = TownID::Invalid();
	CompanyID owner = CompanyID::Invalid();       ///< The rail owner, who pays for its barred time.
	uint32_t barred = 0;                          ///< Barred scaled ticks this month, closed bars only.
	ScaledTickCounter barred_from = COUNCIL_NOT_BARRED; ///< The bar's start while barred.
};

/** Where an item lives on the map, for the councils' windows to show and centre on. */
struct CouncilTarget {
	TileIndex anchor = INVALID_TILE; ///< The tile a click centres the view on.
	TileArea area{};                 ///< The stop's cell, the industry or the old centre, empty for a train or waits item.
	IndustryID industry = IndustryID::Invalid(); ///< For a workers item, the industry whose tiles in the area the outline keeps to.
	TileIndex line_from = INVALID_TILE; ///< A train item's own town centre, where its line starts.
	TileIndex line_to = INVALID_TILE;   ///< The named town's centre, where the line ends.
	std::vector<TileArea> rings{};      ///< The airports, crossings or stations a rule counts, each outlined on its own.

	bool operator==(const CouncilTarget &) const = default;
};

/** Tiles from a house tile within which a tile is near homes, a 5 by 5 square. */
static constexpr int NEAR_HOMES_TILES = 2;

/** Reviews a want a council gave up rests in that town before it may be raised again. */
static constexpr uint8_t COUNCIL_REST_MONTHS = 12;

/** A want a council gave up: the town, the kind and its subject, the named town of a train item, the industry of a workers item or the cell of a stop item. */
using CouncilWant = std::tuple<TownID, CouncilKind, uint16_t>;

/** The councils' items and the month's counters their reviews read. Saved in PEEP, since a joining client must pay alike. */
struct PeepCouncils {
	std::vector<CouncilItem> items; ///< By town, then in the order raised.
	btree::btree_map<std::pair<TownID, CompanyID>, uint32_t> trucks;  ///< Trucks that entered each town's old centre, in every town with one.
	btree::btree_map<std::pair<TownID, CompanyID>, uint32_t> freight; ///< Freight delivered to the stations of towns holding a trucks item.
	btree::btree_map<std::pair<TownID, CompanyID>, CouncilWait> waits; ///< Pickups of riders of towns holding a waits item.
	btree::btree_map<std::pair<TownID, CompanyID>, int64_t> earned; ///< What each company got from each town at its last review, less fees, ended items included.
	btree::btree_map<std::pair<StationID, CompanyID>, uint32_t> boardings; ///< Pickups at each station while any town holds a stop item, since a stop reaching a cell can belong to another town.
	btree::btree_map<CouncilWant, uint8_t> rests; ///< Each want a council gave up, with the reviews left before the town may raise it again.
	btree::btree_map<TownID, uint8_t> lobby_rests; ///< Reviews left before a town may be lobbied again. It never names the company that lobbied.
	btree::btree_map<TownID, uint8_t> industry_rests; ///< Reviews left before a town may co-fund an industry again, kept when the company that co-funded goes.
	std::vector<CouncilSponsorship> sponsors; ///< Every site paid for, in the order paid.
	btree::btree_map<std::pair<TownID, CompanyID>, CouncilEvents> events; ///< Night and day events in every town.
	btree::btree_map<std::pair<TownID, CompanyID>, uint32_t> passes; ///< Passenger trains entering each town's homes from outside.
	btree::btree_map<std::pair<TownID, CompanyID>, uint32_t> stops;  ///< Passenger train stops at stations reaching each town.
	btree::btree_map<TileIndex, CouncilCrossing> crossings; ///< Level crossings barred near homes, until the crossing goes or leaves the homes.
	btree::btree_map<std::pair<TownID, CompanyID>, CouncilBusDays> bus_days; ///< Diesel and clean bus days in the old centre of each town that counts them, added from the seen buses at each peep midnight.
	btree::btree_map<TownID, uint16_t> centre_days; ///< Peep midnights each town that counts bus days passed since its review, the days its bus days cover.
	btree::btree_map<std::pair<TownID, VehicleID>, bool> buses_seen; ///< The buses seen in each counting town's old centre today, true for one that ran clean, so a second entry the same day counts nothing. Counted and cleared at each peep midnight.
	std::vector<uint64_t> near_homes; ///< A bit per tile with a house tile within #NEAR_HOMES_TILES. Rebuilt from the map on load, never saved.
	std::vector<uint16_t> town_kinds; ///< Per town, a bit per kind it holds, so the events skip other towns at one lookup. Rebuilt from the items.
	uint16_t held_kinds = 0;          ///< A bit per kind any town holds. Stop pickups and train alightings check it first and skip their counting while no town holds the kind. Rebuilt from the items.
};

void RebuildCouncilTownKinds();
bool CouncilTownHolds(TownID town, CouncilKind kind);
CouncilItem *RaisePeepCouncilItem(Town *t, CouncilKind kind, std::optional<uint> subject);
int64_t PeepCouncilBudget(const Town *t);
uint PeepCouncilCap(const Town *t);
std::string_view CouncilKindName(CouncilKind kind);
std::string CouncilItemTitle(const CouncilItem &item);
std::string CouncilItemNow(const CouncilItem &item);
std::span<const CouncilItem> PeepCouncilItems();
std::span<const CouncilItem> PeepCouncilItemsOf(TownID town);
int64_t CouncilItemWorth(const Town *t, const CouncilItem &item);
bool CouncilPaysPerRider(CouncilKind kind);
int64_t PeepCouncilEarned(TownID town, CompanyID company);
uint CouncilItemShortfall(const CouncilItem &item);
CouncilTarget CouncilItemTarget(const CouncilItem &item, bool with_rings = true);

/** Where an item stands in the rivalry, for the windows. */
enum class CouncilTenderState : uint8_t {
	Closed,   ///< No tender can open: a rule, or a town under #COUNCIL_TENDER_RESIDENTS.
	Open,     ///< A company may open a tender with the first bid.
	InTender, ///< Bids are open until the tender closes.
	Held,     ///< A company holds it.
	Bonus,    ///< In the bonus year after a takeover, with no tender.
};

/** Why a council command refuses, with the one figure or company its text names. */
struct CouncilRefusal {
	StringID text = INVALID_STRING_ID;
	std::optional<uint64_t> param;
};

/** The bids a company may place on an item: from @c least to @c most, else the refusal. */
struct CouncilBidRange {
	CouncilRefusal refusal;
	int64_t least = 0;
	int64_t most = 0;
};

/** A rule a company could lobby a town for, its price and why it is not on offer now. */
struct CouncilLobbyOption {
	CouncilKind kind = CouncilKind::End;
	int64_t price = 0; ///< Base money, at this month's budget.
	CouncilRefusal refusal;
};

/** A site a company could pay a town for: its price, why it is not on offer now, and the plot the town would lay it on. */
struct CouncilSponsorOption {
	CouncilSite site = CouncilSite::End;
	uint16_t target = 0; ///< The station a district grows by, the type a co-funded industry builds, as #CmdCouncilSponsor takes it.
	int64_t price = 0;   ///< Base money, with inflation, what the company pays.
	CouncilRefusal refusal;
	TileArea area{};     ///< Empty when refused.
	uint distance = 0;   ///< Tiles from the town's centre to a district's centre.
};

bool IsCouncilRule(CouncilKind kind);
CouncilTenderState CouncilItemTenderState(const Town *t, const CouncilItem &item);
int64_t CouncilPaysNow(const Town *t, const CouncilItem &item);
CouncilBidRange CouncilMayBid(const Town *t, const CouncilItem &item, CompanyID company);
std::vector<CouncilLobbyOption> CouncilLobbyOptions(const Town *t);
uint8_t CouncilLobbyRest(TownID town);
std::string_view CouncilSiteName(CouncilSite site);
StringID CouncilSiteString(CouncilSite site);
std::vector<CouncilSponsorOption> CouncilSponsorOptions(const Town *t, CompanyID company);
std::vector<CouncilSponsorOption> CouncilDistrictOptions(const Town *t, CompanyID company);
std::vector<CouncilSponsorOption> CouncilIndustryOptions(const Town *t, CompanyID company);
std::string CouncilSponsorSiteText(const CouncilSponsorship &sponsorship);
uint CouncilDistrictHomesNow(const CouncilSponsorship &district);
std::vector<CouncilSponsorship> CouncilSponsorshipsOf(TownID town);
int CouncilSponsorLift(TownID town, CompanyID company);
CouncilRefusal CouncilDistrictRefusal(const Town *t, CompanyID company, const Station *st, TileIndex &centre);
CouncilRefusal CouncilIndustryRefusal(const Town *t, CompanyID company, IndustryType type, TileIndex &tile);
CouncilRefusal CouncilIndustryTermsRefusal(const Town *t, CompanyID company);
int64_t CouncilIndustryShare(const Town *t, IndustryType type);
TileIndex CouncilPushedDistrict(TownID town);
void NoteDistrictSatelliteGone(TownID town, uint homes);

#endif /* PEEP_COUNCIL_H */
