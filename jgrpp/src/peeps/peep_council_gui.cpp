/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_council_gui.cpp The council window, a town's ratings under what its council wants (REDESIGN.md Council window). */

#include "../stdafx.h"
#include "peep_council_gui.h"
#include "peep.h"
#include "peep_council.h"
#include "peep_town.h"
#include "../cargotype.h"
#include "../cheat_type.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../airport_modular.h"
#include "../company_gui.h"
#include "../currency_func.h"
#include "../command_func.h"
#include "../dropdown_common_type.h"
#include "../dropdown_func.h"
#include "../error.h"
#include "../gfx_func.h"
#include "../gui.h"
#include "../industry.h"
#include "../landscape.h"
#include "../road.h"
#include "../roadveh.h"
#include "../station_base.h"
#include "../sound_func.h"
#include "../strings_func.h"
#include "../town.h"
#include "../town_kdtree.h"
#include "../viewport_func.h"
#include "../zoom_func.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../widgets/town_widget.h"
#include "../table/sprites.h"
#include "../table/strings.h"
#include "peep_council_cmd.h"

#include <algorithm>
#include <chrono>
#include <optional>
#include <vector>

#include "../safeguards.h"

/** The window whose row or offer the main view outlines the target of, and the item when it outlines one. GUI state the game never reads. */
static const Window *_council_hover_owner = nullptr;
static std::optional<CouncilItem> _council_hover_item;
/** The outlined target, kept from when it was shown so it can be marked dirty after its town or industry is gone. */
static std::optional<CouncilTarget> _council_hover_target;

/** Just what tells @p item apart from its council's other items, without its month's counters. */
static CouncilItem CouncilItemKey(const CouncilItem &item)
{
	CouncilItem key{};
	key.kind = item.kind;
	key.town = item.town;
	key.named = item.named;
	key.industry = item.industry;
	key.cell_x = item.cell_x;
	key.cell_y = item.cell_y;
	return key;
}

static bool SameCouncilItem(const CouncilItem &a, const CouncilItem &b)
{
	return a.kind == b.kind && a.town == b.town && a.named == b.named && a.industry == b.industry && a.cell_x == b.cell_x && a.cell_y == b.cell_y;
}

/** Whether @p item's council still holds it. */
bool CouncilItemExists(const CouncilItem &item)
{
	if (!Town::IsValidID(item.town)) return false;
	return std::ranges::any_of(PeepCouncilItemsOf(item.town), [&item](const CouncilItem &held) { return SameCouncilItem(held, item); });
}

/** Marks the screen box of @p area dirty in every viewport. */
static void MarkCouncilAreaDirty(const TileArea &area)
{
	if (area.w == 0) return;
	const int x0 = TileX(area.tile) * TILE_SIZE;
	const int y0 = TileY(area.tile) * TILE_SIZE;
	const int x1 = x0 + area.w * TILE_SIZE;
	const int y1 = y0 + area.h * TILE_SIZE;
	int z_max = 0;
	for (const TileIndex tile : area) z_max = std::max(z_max, GetTileMaxPixelZ(tile));
	/* One box over the whole area, since a centre marked tile by tile walks every viewport 81 times. */
	const Point west = RemapCoords(x1, y0, 0);
	const Point east = RemapCoords(x0, y1, 0);
	const Point north = RemapCoords(x0, y0, z_max);
	const Point south = RemapCoords(x1, y1, 0);
	/* The shadow's width, in the virtual pixels of the farthest zoom the area outline is drawn at. */
	const int pad = ScaleByZoom(4, ZoomLevel::SpriteMax);
	MarkAllViewportsDirty(west.x - pad, north.y - pad, east.x + pad, south.y + pad);
}

static void MarkCouncilTargetDirty(const CouncilTarget &target)
{
	MarkCouncilAreaDirty(target.area);
	for (const TileArea &ring : target.rings) MarkCouncilAreaDirty(ring);
	if (target.line_from == INVALID_TILE || target.line_to == INVALID_TILE) return;
	const auto centre = [](TileIndex tile) { return RemapCoords2(TileX(tile) * TILE_SIZE + TILE_SIZE / 2, TileY(tile) * TILE_SIZE + TILE_SIZE / 2); };
	const Point from = centre(target.line_from);
	const Point to = centre(target.line_to);
	/* The line's width and shadow, in the virtual pixels of the farthest zoom it is drawn at. */
	const int pad = ScaleByZoom(4, ZoomLevel::DrawMap);
	MarkAllViewportsDirty(std::min(from.x, to.x) - pad, std::min(from.y, to.y) - pad, std::max(from.x, to.x) + pad, std::max(from.y, to.y) + pad);
}

/** Show @p target for @p owner, following @p item when given, or with no target drop the outline. */
static void ShowCouncilHover(const Window *owner, const CouncilItem *item, std::optional<CouncilTarget> target)
{
	if (_council_hover_target.has_value()) MarkCouncilTargetDirty(*_council_hover_target);
	_council_hover_owner = target.has_value() ? owner : nullptr;
	_council_hover_item = item != nullptr ? std::optional<CouncilItem>(CouncilItemKey(*item)) : std::nullopt;
	_council_hover_target = target;
	if (_council_hover_target.has_value()) MarkCouncilTargetDirty(*_council_hover_target);
}

/** Outline @p item's target on the map for @p owner's hovered or picked row, or with nullptr drop the outline @p owner shows. */
void SetCouncilHover(const Window *owner, const CouncilItem *item)
{
	if (_council_hover_owner != owner && item == nullptr) return;
	if (item == nullptr) {
		if (_council_hover_target.has_value()) ShowCouncilHover(owner, nullptr, std::nullopt);
		return;
	}
	if (_council_hover_owner == owner && _council_hover_item.has_value() && SameCouncilItem(*_council_hover_item, *item)) return;
	ShowCouncilHover(owner, item, CouncilItemTarget(*item));
}

/** Outline @p target, the plot of an offer in @p owner, or with nullptr drop the outline @p owner shows. Returns whether @p owner shows the outline now or showed the one dropped. */
static bool SetCouncilHoverArea(const Window *owner, const CouncilTarget *target)
{
	if (_council_hover_owner != owner && target == nullptr) return false;
	if (target == nullptr) {
		if (_council_hover_target.has_value()) ShowCouncilHover(owner, nullptr, std::nullopt);
		return true;
	}
	if (_council_hover_owner == owner && !_council_hover_item.has_value() && _council_hover_target == *target) return true;
	ShowCouncilHover(owner, nullptr, *target);
	return true;
}

/** Drop the outline of an item its council no longer holds, and move it with a target that changed. */
void RefreshCouncilHover()
{
	if (!_council_hover_item.has_value()) return;
	if (!CouncilItemExists(*_council_hover_item)) {
		ShowCouncilHover(_council_hover_owner, nullptr, std::nullopt);
		return;
	}
	const CouncilTarget target = CouncilItemTarget(*_council_hover_item);
	if (target == _council_hover_target) return;
	const CouncilItem item = *_council_hover_item;
	ShowCouncilHover(_council_hover_owner, &item, target);
}

/** The target the main view outlines, or nullptr. */
const CouncilTarget *CouncilHoverTarget()
{
	if (!_council_hover_target.has_value()) return nullptr;
	if (_council_hover_item.has_value() && !Town::IsValidID(_council_hover_item->town)) return nullptr;
	return &*_council_hover_target;
}

/** Open windows that ask for the old centres of the towns holding the rules in their mask of kinds: a road toolbar, a truck's or a bus's orders. */
static std::vector<std::pair<const Window *, uint16_t>> _council_centre_askers;
/** Whether a clearing tool is picked, which asks for every old centre on the map, since a company pays more to clear its houses. */
static bool _council_clearing_tool = false;
/** The old centres the map outlines: every one while a clearing tool is picked, else those of the towns holding a rule an open window asks for, else none. */
static std::vector<CouncilTarget> _council_centre_targets;

static std::vector<CouncilTarget> CouncilCentreTargetsHeld(uint16_t kinds)
{
	std::vector<CouncilTarget> targets;
	for (const CouncilItem &item : PeepCouncilItems()) {
		if ((kinds & CouncilKindBit(item.kind)) == 0) continue;
		const CouncilTarget target = CouncilItemTarget(item);
		if (target.area.w != 0 && std::ranges::find(targets, target) == targets.end()) targets.push_back(target);
	}
	return targets;
}

static std::vector<CouncilTarget> CouncilOldCentreTargets()
{
	std::vector<CouncilTarget> targets;
	for (const TownZone &zone : _town_zones) {
		if (zone.kind != TownZoneKind::OldCentre) continue;
		const Town *t = Town::GetIfValid(zone.town);
		if (t != nullptr) targets.push_back(CouncilTarget{.anchor = t->xy, .area = zone.area});
	}
	return targets;
}

static std::vector<CouncilTarget> CouncilCentreTargetsAsked()
{
	if (_council_clearing_tool) return CouncilOldCentreTargets();
	uint16_t kinds = 0;
	for (const auto &[window, asked] : _council_centre_askers) kinds |= asked;
	if (kinds != 0) return CouncilCentreTargetsHeld(kinds);
	return {};
}

static void UpdateCouncilCentreTargets()
{
	std::vector<CouncilTarget> targets = CouncilCentreTargetsAsked();
	if (targets == _council_centre_targets) return;
	for (const CouncilTarget &target : _council_centre_targets) MarkCouncilTargetDirty(target);
	_council_centre_targets = std::move(targets);
	for (const CouncilTarget &target : _council_centre_targets) MarkCouncilTargetDirty(target);
}

/** Record the rules @p kinds whose towns' old centres @p w asks for, none to stop asking, and show or drop the outlines with it. */
void SetCouncilCentreAsker(const Window *w, uint16_t kinds)
{
	const auto found = std::ranges::find(_council_centre_askers, w, &std::pair<const Window *, uint16_t>::first);
	const bool listed = found != _council_centre_askers.end();
	if (!listed && kinds == 0) return;
	if (listed && found->second == kinds) return;
	if (!listed) {
		_council_centre_askers.emplace_back(w, kinds);
	} else if (kinds == 0) {
		_council_centre_askers.erase(found);
	} else {
		found->second = kinds;
	}
	UpdateCouncilCentreTargets();
}

/** Record whether the cursor holds a clearing tool, from any toolbar's dynamite, and show or drop every old centre with it. */
void SetCouncilClearingTool(bool picked)
{
	if (picked == _council_clearing_tool) return;
	_council_clearing_tool = picked;
	UpdateCouncilCentreTargets();
}

/** Whether @p v is a road vehicle the trucks rule counts by its cargo, never a bus, tram or mail van. */
bool IsCouncilTruckOrdersVehicle(const Vehicle *v)
{
	if (v == nullptr || v->type != VehicleType::Road) return false;
	const RoadVehicle *rv = RoadVehicle::From(v);
	if (RoadTypeIsTram(rv->roadtype) || rv->IsBus()) return false;
	for (const Vehicle *part = v; part != nullptr; part = part->Next()) {
		if (part->cargo_cap == 0) continue;
		if (!IsCargoInClass(part->cargo_type, CargoClass::Passengers) && !IsCargoInClass(part->cargo_type, CargoClass::Mail)) return true;
	}
	return false;
}

/** The rules whose old centres @p v's orders window outlines: trucks for a truck, clean centre for a bus or passenger tram, none for a company van. */
uint16_t CouncilOrdersCentreKinds(const Vehicle *v)
{
	if (IsCouncilTruckOrdersVehicle(v)) return CouncilKindBit(CouncilKind::Trucks);
	if (v == nullptr || v->type != VehicleType::Road || v->IsCompanyVan() || !RoadVehicle::From(v)->IsBus()) return 0;
	return CouncilKindBit(CouncilKind::CleanCentre);
}

/** Follow the items as councils raise and drop them, and the old centres as towns get or lose them, while the outline shows. */
void RefreshCouncilCentreOutline()
{
	if (!_council_clearing_tool && _council_centre_askers.empty()) return;
	UpdateCouncilCentreTargets();
}

/** The old centres the map outlines for a clearing tool, or for an open road toolbar or truck's orders window. */
std::span<const CouncilTarget> CouncilCentreTargets()
{
	return _council_centre_targets;
}

/** Item rows a council window keeps room for at least: the most wishes a council holds, and a lobbied rule raised past them. */
static constexpr uint COUNCIL_ROWS = 5;

static std::string CapitalisedCouncilText(std::string text)
{
	if (!text.empty() && text[0] >= 'a' && text[0] <= 'z') text[0] = static_cast<char>(text[0] - 'a' + 'A');
	return text;
}

std::string CouncilRowTitle(const CouncilItem &item)
{
	return CapitalisedCouncilText(CouncilItemTitle(item));
}

/** A command's refusal as a line of a window, its first letter capitalised, or no text when nothing refuses. */
std::string CouncilRefusalLine(const CouncilRefusal &refusal)
{
	if (refusal.text == INVALID_STRING_ID) return {};
	const std::string text = refusal.param.has_value() ? GetString(refusal.text, *refusal.param) : GetString(refusal.text);
	return CapitalisedCouncilText(text);
}

/** A rate of @p hundredths of the shown currency a rider, with @p about_worth, a month's worth, after it when given. */
static std::string ShownRiderRateText(int64_t hundredths, std::optional<int64_t> about_worth)
{
	const CurrencySpec &currency = GetCurrency();
	const std::string_view prefix = currency.symbol_pos.Test(CurrencySymbolPosition::Prefix) ? std::string_view{currency.prefix} : std::string_view{};
	const std::string_view suffix = currency.symbol_pos.Test(CurrencySymbolPosition::Suffix) ? std::string_view{currency.suffix} : std::string_view{};
	if (about_worth.has_value()) return GetString(STR_COUNCIL_PAYS_RIDER_ABOUT, prefix, hundredths, 2, suffix, *about_worth);
	return GetString(STR_COUNCIL_PAYS_RIDER, prefix, hundredths, 2, suffix);
}

std::string CouncilBidText(CouncilKind kind, int64_t sum)
{
	if (!CouncilPaysPerRider(kind)) return GetString(STR_COUNCIL_PAYS_MONTH, sum);
	return ShownRiderRateText(sum * GetCurrency().rate, std::nullopt);
}

/** What @p item pays, a month or a rider, the rider's rate as the tender window shows it, with the month's worth after it when @p about. */
static std::string CouncilPaysText(const Town *t, const CouncilItem &item, bool about)
{
	const int64_t worth = CouncilItemWorth(t, item);
	if (!CouncilPaysPerRider(item.kind) || item.wanted == 0) return GetString(STR_COUNCIL_PAYS_MONTH, worth);
	return ShownRiderRateText(CouncilPaysNow(t, item) * GetCurrency().rate, about ? std::optional<int64_t>(worth) : std::nullopt);
}

/** Whether @p item has a tender window: every item but a rule, which is never put to tender. */
bool HasCouncilTender(const CouncilItem &item)
{
	return !IsCouncilRule(item.kind) && !item.cofunded;
}

CouncilPaysCell CouncilPaysCellOf(const Town *t, const CouncilItem &item, bool about)
{
	switch (CouncilItemTenderState(t, item)) {
		case CouncilTenderState::InTender:
			return {GetString(STR_COUNCIL_PAYS_TENDER, CouncilBidText(item.kind, item.bids.back().sum)), TextColour::Black};
		case CouncilTenderState::Held:
			return {GetString(STR_COMPANY_NAME, item.holder), GetDrawStringCompanyColour(item.holder)};
		case CouncilTenderState::Bonus:
			return {GetString(STR_COUNCIL_PAYS_BONUS), TextColour::Black};
		default:
			return {CouncilPaysText(t, item, about), TextColour::Black};
	}
}

/** Width the Pays cell needs for an item in tender at a bid of @p digits, in its bonus year, or held by any company there is. */
int CouncilPaysStateWidth(uint digits)
{
	const int64_t most = static_cast<int64_t>(GetParamMaxDigits(digits));
	int width = GetStringBoundingBox(STR_COUNCIL_PAYS_BONUS).width;
	for (const CouncilKind kind : {CouncilKind::Waits, CouncilKind::Train}) {
		width = std::max<int>(width, GetStringBoundingBox(GetString(STR_COUNCIL_PAYS_TENDER, CouncilBidText(kind, most))).width);
	}
	for (const Company *c : Company::Iterate()) width = std::max<int>(width, GetStringBoundingBox(GetString(STR_COMPANY_NAME, c->index)).width);
	return width;
}

/** Width of a pays text for a month's worth of @p digits, its rate spread over 100 riders. */
int CouncilPaysWidth(bool about, uint digits)
{
	const int64_t worth = static_cast<int64_t>(GetParamMaxDigits(digits));
	const int month = GetStringBoundingBox(GetString(STR_COUNCIL_PAYS_MONTH, worth)).width;
	const std::optional<int64_t> about_worth = about ? std::optional<int64_t>(worth) : std::nullopt;
	const int rider = GetStringBoundingBox(ShownRiderRateText(worth * GetCurrency().rate, about_worth)).width;
	return std::max(month, rider);
}

int CouncilNowWidth(uint digits)
{
	const uint64_t figure = GetParamMaxDigits(digits);
	int width = 0;
	for (StringID fixed : {STR_COUNCIL_NOW_NO_LINE, STR_COUNCIL_NOW_MET, STR_COUNCIL_NOW_STOP_NO_RIDERS, STR_COUNCIL_NOW_NO_STOP, STR_COUNCIL_NOW_NO_RIDERS, STR_COUNCIL_NOW_NO_CROSSING}) {
		width = std::max<int>(width, GetStringBoundingBox(fixed).width);
	}
	for (StringID counted : {STR_COUNCIL_NOW_RIDERS, STR_COUNCIL_NOW_WAIT, STR_COUNCIL_NOW_JOBS, STR_COUNCIL_NOW_TRUCKS, STR_COUNCIL_NOW_NIGHTS, STR_COUNCIL_NOW_BARRIERS, STR_COUNCIL_NOW_STOPS}) {
		width = std::max<int>(width, GetStringBoundingBox(GetString(counted, figure, figure)).width);
	}
	return width;
}

TextColour CouncilNowColour(const CouncilItem &item)
{
	return item.met ? TextColour::Green : TextColour::Orange;
}

std::string CouncilEarnedText(int64_t earned)
{
	if (earned == 0) return {};
	if (earned < 0) return GetString(STR_COUNCIL_FEE, -earned);
	return GetString(STR_COUNCIL_EARNED, earned);
}

int CouncilEarnedWidth(uint digits)
{
	const int64_t most = static_cast<int64_t>(GetParamMaxDigits(digits));
	return std::max<int>(GetStringBoundingBox(CouncilEarnedText(most)).width, GetStringBoundingBox(CouncilEarnedText(-most)).width);
}

static constexpr std::initializer_list<NWidgetPart> _nested_council_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_TA_CAPTION),
		NWidget(WWT_TEXTBTN, Colours::Brown, WID_TA_ZONE_BUTTON), SetMinimalSize(50, 0), SetStringTip(STR_LOCAL_AUTHORITY_ZONE, STR_LOCAL_AUTHORITY_ZONE_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_TA_SETTINGS_BUTTON), SetStringTip(STR_LOCAL_AUTHORITY_SETTINGS, STR_LOCAL_AUTHORITY_SETTINGS_TOOLTIP),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_TA_INFO), SetFill(1, 0), EndContainer(),
	NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
		NWidget(WWT_DROPDOWN, Colours::Brown, WID_TA_LOBBY), SetFill(1, 0), SetStringTip(STR_COUNCIL_LOBBY, STR_COUNCIL_LOBBY_TOOLTIP),
		NWidget(WWT_DROPDOWN, Colours::Brown, WID_TA_SPONSOR), SetFill(1, 0), SetStringTip(STR_COUNCIL_SPONSOR, STR_COUNCIL_SPONSOR_TOOLTIP),
	EndContainer(),
};

/** A row of the lobby or sponsor dropdown: what is offered at its start, its price at its end. */
using CouncilOfferItem = DropDownString<DropDownSpacer<DropDownString<DropDownListItem, FontSize::Normal, true>>>;
/** A row of the sponsor dropdown, with what the site gives in play on hover. */
using CouncilSponsorItem = DropDownTooltip<CouncilOfferItem>;

/** The cause line under the rating row of a company paying for @p sponsorship, which lifts its rating while it has a station near the town. A district's clock shows while it runs. */
static std::string SponsorCauseText(const CouncilSponsorship &sponsorship, bool lifted)
{
	const std::string site = CouncilSponsorSiteText(sponsorship);
	if (sponsorship.site == CouncilSite::District && sponsorship.reviews > 0) {
		const uint homes = std::min<uint>(CouncilDistrictHomesNow(sponsorship), COUNCIL_DISTRICT_HOMES);
		return GetString(STR_COUNCIL_SPONSOR_CAUSE_DISTRICT, site, homes, COUNCIL_DISTRICT_HOMES, sponsorship.reviews);
	}
	if (!lifted) return GetString(STR_COUNCIL_SPONSOR_CAUSE_WAITS, site);
	return GetString(STR_COUNCIL_SPONSOR_CAUSE, site, sponsorship.months);
}

/** The sponsor dropdown's result for @p option: its site and target, so a pick names the same offer after the offers are worked out again. */
static int SponsorOfferResult(const CouncilSponsorOption &option)
{
	return to_underlying(option.site) << 16 | option.target;
}

/** The group of the sponsor dropdown @p site's rows go in: the town's own sites, the districts, the industries. */
static int SponsorOfferGroup(CouncilSite site)
{
	switch (site) {
		case CouncilSite::SportsField:
		case CouncilSite::Allotments: return 0;
		case CouncilSite::District: return 1;
		case CouncilSite::Industry: return 2;
		case CouncilSite::End: break;
	}
	NOT_REACHED();
}

/** The row of the sponsor dropdown offering @p option in @p t, with its tooltip. */
static std::unique_ptr<CouncilSponsorItem> MakeSponsorItem(const Town *t, const CouncilSponsorOption &option)
{
	std::string price = GetString(STR_COUNCIL_PRICE, option.price);
	const int result = SponsorOfferResult(option);
	switch (option.site) {
		case CouncilSite::District: {
			const StationID station{option.target};
			EncodedString tooltip = GetEncodedString(STR_COUNCIL_OFFER_DISTRICT_TOOLTIP, COUNCIL_DISTRICT_HOMES, station);
			return std::make_unique<CouncilSponsorItem>(std::move(tooltip), GetString(STR_COUNCIL_OFFER_DISTRICT, station, option.distance), std::move(price), result);
		}
		case CouncilSite::Industry: {
			EncodedString tooltip = GetEncodedString(STR_COUNCIL_OFFER_INDUSTRY_TOOLTIP, t->index);
			return std::make_unique<CouncilSponsorItem>(std::move(tooltip), GetString(GetIndustrySpec(static_cast<IndustryType>(option.target))->name), std::move(price), result);
		}
		default: {
			EncodedString tooltip = GetEncodedString(STR_COUNCIL_OFFER_SITE_TOOLTIP, CouncilSiteString(option.site));
			std::string site = CapitalisedCouncilText(GetString(CouncilSiteString(option.site)));
			return std::make_unique<CouncilSponsorItem>(std::move(tooltip), std::move(site), std::move(price), result);
		}
	}
}

/** A town's council: its character and budget, what it wants, and the companies it rates with what each earned from it. */
struct CouncilWindow : Window {
private:
	/** One company's row in the ratings. */
	struct RatingRow {
		CompanyID company;
		std::string text; ///< Its name and rating band, then the band its rating heads for when that differs.
		std::optional<PeepRatingHalves> halves; ///< Its rides and food halves, for a company with a station near the town.
		std::optional<uint> wait; ///< Its riders' typical wait at its stops in peep minutes, when it has halves and picked some up lately.
		int64_t earned; ///< What it earned from the council last month, less fees.
		std::string cause = {}; ///< The site it paid for and the lift left, a line under the row while the lift runs.
		std::vector<AirportNoise> noise = {}; ///< Its airports heard over the town's homes, one line each under the row.
	};

	/** Lines @p rows take: one per company, one per running sponsorship and one per airport heard. */
	static uint CountRatingLines(std::span<const RatingRow> rows)
	{
		uint lines = 0;
		for (const RatingRow &row : rows) lines += 1 + (row.cause.empty() ? 0 : 1) + static_cast<uint>(row.noise.size());
		return lines;
	}

	/** Widths of the columns, each reserved for its widest text. */
	struct Columns {
		int what = 0;   ///< The least room an item's title gets.
		int pays = 0;
		int now = 0;
		int rating = 0; ///< Company names and bands.
		int rides = 0;
		int food = 0;
		int wait = 0;
		int earned = 0;
	};

	Town *town = nullptr;
	std::optional<CouncilItem> picked; ///< The item row last clicked, outlined on the map while no row is hovered.
	uint rating_lines = 0; ///< Rating lines the window keeps room for.
	uint item_rows = 0;    ///< Item rows the window keeps room for, none until the town has a council.
	bool shows_offer = false; ///< Whether the outline is a hovered dropdown row's.
	/* What the viewing company can pay for now, worked out when the window opens or is invalidated, since a site's offer searches for its plot. */
	std::vector<CouncilLobbyOption> lobby_offers{};
	std::vector<CouncilSponsorOption> sponsor_offers{}; ///< The field, the allotments and the districts.
	/* The industry rows need a whole-map site search, so it runs on a click on Sponsor, and its rows last while the list is open. */
	std::vector<CouncilSponsorOption> industry_offers{};
	bool industries_possible = false; ///< Whether some industry passes every check but the site search.
	bool sponsor_open = false;        ///< Whether the sponsor list is open, keeping its industry rows.
	CouncilRefusal lobby_refusal{};   ///< Why nothing is offered to lobby for.
	CouncilRefusal sponsor_refusal{}; ///< Why no site is offered.
	Dimension icon_size{};
	Dimension exclusive_size{};
	int row_height = 0;
	Columns columns{};

	static StringID GetRatingString(int rating)
	{
		if (rating > RATING_EXCELLENT) return STR_CARGO_RATING_OUTSTANDING;
		if (rating > RATING_VERYGOOD)  return STR_CARGO_RATING_EXCELLENT;
		if (rating > RATING_GOOD)      return STR_CARGO_RATING_VERY_GOOD;
		if (rating > RATING_MEDIOCRE)  return STR_CARGO_RATING_GOOD;
		if (rating > RATING_POOR)      return STR_CARGO_RATING_MEDIOCRE;
		if (rating > RATING_VERYPOOR)  return STR_CARGO_RATING_POOR;
		if (rating > RATING_APPALLING) return STR_CARGO_RATING_VERY_POOR;
		return STR_CARGO_RATING_APPALLING;
	}

	/** The ratings rows, each company the town rates, that holds its exclusive rights or whose site there lifts its rating (REDESIGN.md Local authority window). */
	std::vector<RatingRow> GetRatingRows() const
	{
		std::vector<RatingRow> rows;
		const TownStationCompanies companies = GetTownStationCompanies(this->town);
		const std::vector<AirportNoise> noise = GetTownAirportNoise(this->town);
		const std::vector<CouncilSponsorship> sponsorships = CouncilSponsorshipsOf(this->town->index);
		for (const Company *c : Company::Iterate()) {
			const auto sponsorship = std::ranges::find_if(sponsorships, [c](const CouncilSponsorship &s) { return s.company == c->index && s.months > 0; });
			const bool sponsors = sponsorship != sponsorships.end();
			if (!this->town->have_ratings.Test(c->index) && this->town->exclusivity != c->index && !sponsors) continue;
			const StringID band = GetRatingString(this->town->ratings[c->index]);
			RatingRow &row = rows.emplace_back(RatingRow{c->index, {}, std::nullopt, std::nullopt, PeepCouncilEarned(this->town->index, c->index)});
			for (const AirportNoise &airport : noise) {
				if (airport.owner == c->index) row.noise.push_back(airport);
			}
			/* The lift raises the rating's aim only with a station near the town (PeepRatingAim). */
			if (sponsors) row.cause = SponsorCauseText(*sponsorship, companies.active.Test(c->index) || companies.present.Test(c->index));
			if (!this->town->have_ratings.Test(c->index) && this->town->exclusivity != c->index) {
				row.text = GetString(STR_COUNCIL_COMPANY_UNRATED, c->index, c->index);
				continue;
			}
			const bool present = companies.present.Test(c->index);
			if (!present && !companies.heard.Test(c->index)) {
				row.text = GetString(STR_LOCAL_AUTHORITY_COMPANY_RATING, c->index, c->index, band);
				continue;
			}
			if (present) {
				row.halves = PeepCompanyHalves(PeepCompanyShares(this->town->index, c->index));
				row.wait = PeepTypicalWait(this->town->index, c->index);
			}
			/* The monthly step settles the rating at its aim less what stranding took, until that fades. */
			const int aim = PeepRatingAim(this->town, c->index, companies);
			const StringID heading = GetRatingString(std::clamp(aim - PeepStrandingDebt(this->town->index, c->index), RATING_MINIMUM, RATING_MAXIMUM));
			/* The rating cheat stops the monthly step, so no rating heads anywhere. */
			if (heading == band || _cheats.town_rating.value) {
				row.text = GetString(STR_LOCAL_AUTHORITY_COMPANY_RATING, c->index, c->index, band);
			} else {
				row.text = GetString(STR_LOCAL_AUTHORITY_COMPANY_RATING_HEADING, c->index, c->index, band, heading);
			}
		}
		return rows;
	}

	/** Width of the icons before each rating row's text. */
	int GetRatingIndent() const
	{
		return this->icon_size.width + WidgetDimensions::scaled.hsep_normal + this->exclusive_size.width + WidgetDimensions::scaled.hsep_normal;
	}

	std::string GetCharacterLine() const
	{
		return GetString(STR_LOCAL_AUTHORITY_CHARACTER, TownCharacterString(this->town->character), PeepTownPatience(this->town));
	}

	/** Item rows the window keeps room for: a council's most, more for the lobbied rules and co-funded items past it, never fewer while it has a council, or the one line of a town without one. */
	uint GetItemRows() const
	{
		if (PeepCouncilCap(this->town) == 0) return 0;
		const uint held = static_cast<uint>(PeepCouncilItemsOf(this->town->index).size());
		return std::max({COUNCIL_ROWS, held, this->item_rows});
	}

	/** Height of the panel's contents for @p ratings rating lines, inside its frame. */
	int GetContentHeight(uint ratings) const
	{
		const int gap = WidgetDimensions::scaled.vsep_wide;
		/* The character line, the wants header with its rows, and the ratings header with one row at least. */
		const uint rows = 1 + 1 + this->GetItemRows() + 1 + std::max(1U, ratings);
		return static_cast<int>(rows) * this->row_height + 2 * gap;
	}

	/** Top of the first row under the wants header, inside the frame at @p top. */
	int GetItemsTop(int top) const
	{
		return top + 2 * this->row_height + WidgetDimensions::scaled.vsep_wide;
	}

	void ComputeColumns()
	{
		const auto width = [](auto text) { return static_cast<int>(GetStringBoundingBox(text).width); };
		Columns &c = this->columns;
		c.pays = std::max({width(STR_COUNCIL_PAYS), CouncilPaysWidth(false, 7), CouncilPaysStateWidth(7)});
		c.now = std::max(width(STR_COUNCIL_NOW), CouncilNowWidth(4));
		/* Items come and go while the window is open, so it keeps room for any title rather than for those held now. */
		const int char_width = static_cast<int>(GetCharacterWidth(FontSize::Normal, 'n'));
		c.what = std::max(width(STR_COUNCIL_WANTS) - WidgetDimensions::scaled.hsep_indent, char_width * static_cast<int>(COUNCIL_WHAT_COLUMN_CHARS));

		const std::vector<RatingRow> rows = this->GetRatingRows();
		c.rating = width(STR_LOCAL_AUTHORITY_COMPANY_RATINGS) - this->GetRatingIndent();
		for (const RatingRow &row : rows) c.rating = std::max(c.rating, width(row.text));
		const int percent = width(GetString(STR_LOCAL_AUTHORITY_COMPANY_HALF, 100));
		c.rides = std::max(width(STR_LOCAL_AUTHORITY_RIDES), percent);
		c.food = std::max(width(STR_LOCAL_AUTHORITY_FOOD), percent);
		c.wait = std::max(width(STR_LOCAL_AUTHORITY_WAIT), width(GetString(STR_LOCAL_AUTHORITY_COMPANY_WAIT, PEEP_WAIT_COUNTED_MINUTES)));
		/* A noise line also runs under the figure columns before Earned. Two digits leave room for its home count to grow while the window is open. */
		const int figures = c.rides + c.food + c.wait + 3 * WidgetDimensions::scaled.hsep_wide;
		for (const RatingRow &row : rows) {
			for (const AirportNoise &airport : row.noise) {
				const uint64_t homes = GetParamMaxValue(airport.homes, 2);
				c.rating = std::max(c.rating, width(GetString(STR_LOCAL_AUTHORITY_AIRPORT_NOISE, homes, airport.station)) - figures);
			}
		}
		/* Any company may pay for a site while the window is open, so every cause line fits. */
		for (const CouncilSite site : EnumRange(CouncilSite::End)) {
			const CouncilSponsorship longest{.site = site, .months = COUNCIL_SPONSOR_MONTHS, .reviews = COUNCIL_DISTRICT_REVIEWS, .homes = COUNCIL_DISTRICT_HOMES};
			c.rating = std::max({c.rating, width(SponsorCauseText(longest, true)) - figures, width(SponsorCauseText(longest, false)) - figures});
		}
		/* A standing co-funded industry's line names its type instead. */
		for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
			if (!IsCouncilFundableIndustry(type)) continue;
			const std::string site = GetString(STR_COUNCIL_SITE_INDUSTRY_TYPE, GetIndustrySpec(type)->name);
			c.rating = std::max({c.rating, width(GetString(STR_COUNCIL_SPONSOR_CAUSE, site, COUNCIL_SPONSOR_MONTHS)) - figures, width(GetString(STR_COUNCIL_SPONSOR_CAUSE_WAITS, site)) - figures});
		}
		c.earned = std::max(width(STR_LOCAL_AUTHORITY_EARNED), CouncilEarnedWidth(7));
	}

	/** Width the panel's rows take inside its frame. */
	int GetContentWidth() const
	{
		const Columns &c = this->columns;
		const int gap = WidgetDimensions::scaled.hsep_wide;
		const int items = WidgetDimensions::scaled.hsep_indent + c.what + c.pays + c.now + 2 * gap;
		const int ratings = this->GetRatingIndent() + c.rating + c.rides + c.food + c.wait + c.earned + 4 * gap;
		const int budget = GetStringBoundingBox(GetString(STR_COUNCIL_BUDGET, GetParamMaxDigits(7))).width;
		const int character = GetStringBoundingBox(GetString(STR_LOCAL_AUTHORITY_CHARACTER, TownCharacterString(this->town->character), PeepLongestPatience())).width;
		const int head = character + gap + budget;
		const int no_council = GetStringBoundingBox(GetString(STR_COUNCIL_NO_COUNCIL, this->town->index, COUNCIL_RESIDENTS)).width;
		const int no_ratings = this->GetRatingIndent() + GetStringBoundingBox(STR_LOCAL_AUTHORITY_NO_RATINGS).width;
		return std::max({items, ratings, head, no_council, no_ratings});
	}

	/** The Pays column of the item rows in the panel's contents @p r. */
	Rect GetPaysColumn(const Rect &r) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		const Rect row = r.Indent(WidgetDimensions::scaled.hsep_indent, rtl);
		return row.Indent(this->columns.now + WidgetDimensions::scaled.hsep_wide, !rtl).WithWidth(this->columns.pays, !rtl);
	}

	void DrawItems(const Rect &r, int top) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		const int gap = WidgetDimensions::scaled.hsep_wide;
		const int text_offset = (this->row_height - GetCharacterHeight(FontSize::Normal)) / 2;
		const Rect row = r.Indent(WidgetDimensions::scaled.hsep_indent, rtl);
		const Rect now = row.WithWidth(this->columns.now, !rtl);
		const Rect pays = this->GetPaysColumn(r);
		const Rect what = row.Indent(this->columns.now + this->columns.pays + 2 * gap, !rtl);
		const Rect head = r.Indent(this->columns.now + this->columns.pays + 2 * gap, !rtl);

		DrawString(head.left, head.right, top + text_offset, STR_COUNCIL_WANTS);
		DrawString(pays.left, pays.right, top + text_offset, STR_COUNCIL_PAYS, TextColour::FromString, AlignmentH::End);
		DrawString(now.left, now.right, top + text_offset, STR_COUNCIL_NOW);
		int y = top + this->row_height;

		const std::span<const CouncilItem> items = PeepCouncilItemsOf(this->town->index);
		if (items.empty()) {
			DrawString(row.left, row.right, y + text_offset, STR_COUNCIL_WANTS_NOTHING);
			return;
		}
		for (const CouncilItem &item : items) {
			DrawString(what.left, what.right, y + text_offset, CouncilRowTitle(item), TextColour::Black);
			const CouncilPaysCell cell = CouncilPaysCellOf(this->town, item, false);
			DrawString(pays.left, pays.right, y + text_offset, cell.text, cell.colour, AlignmentH::End);
			DrawString(now.left, now.right, y + text_offset, CouncilItemNow(item), CouncilNowColour(item));
			y += this->row_height;
		}
	}

	/** The item whose row is at @p pt_y in the info panel, or nullptr. */
	const CouncilItem *ItemAt(int pt_y) const
	{
		if (PeepCouncilCap(this->town) == 0 || this->IsShaded()) return nullptr;
		const Rect ir = this->GetWidget<NWidgetBase>(WID_TA_INFO)->GetCurrentRect().Shrink(WidgetDimensions::scaled.framerect);
		const int top = this->GetItemsTop(ir.top);
		if (pt_y < top) return nullptr;
		const std::span<const CouncilItem> items = PeepCouncilItemsOf(this->town->index);
		const size_t index = static_cast<size_t>((pt_y - top) / this->row_height);
		return index < items.size() ? &items[index] : nullptr;
	}

	/** The item whose Pays cell, a click on which opens its tender, is at @p pt in the info panel, or nullptr. */
	const CouncilItem *TenderItemAt(Point pt) const
	{
		const CouncilItem *item = this->ItemAt(pt.y);
		if (item == nullptr || !HasCouncilTender(*item)) return nullptr;
		const Rect ir = this->GetWidget<NWidgetBase>(WID_TA_INFO)->GetCurrentRect().Shrink(WidgetDimensions::scaled.framerect);
		const Rect pays = this->GetPaysColumn(ir);
		return pt.x >= pays.left && pt.x <= pays.right ? item : nullptr;
	}

	/** Works out what the viewing company can lobby for and pay for here, and why not when nothing. */
	void UpdateOffers()
	{
		this->lobby_offers.clear();
		this->sponsor_offers.clear();
		this->lobby_refusal = {};
		this->sponsor_refusal = {};
		this->industries_possible = false;
		if (!Company::IsValidID(_local_company)) {
			this->lobby_refusal = {STR_COUNCIL_NO_COMPANY, std::nullopt};
			this->sponsor_refusal = this->lobby_refusal;
		} else {
			for (const CouncilLobbyOption &option : CouncilLobbyOptions(this->town)) {
				if (option.refusal.text == INVALID_STRING_ID) {
					this->lobby_offers.push_back(option);
				} else if (this->lobby_refusal.text == INVALID_STRING_ID) {
					this->lobby_refusal = option.refusal;
				}
			}
			std::vector<CouncilSponsorOption> options = CouncilSponsorOptions(this->town, _local_company);
			std::ranges::move(CouncilDistrictOptions(this->town, _local_company), std::back_inserter(options));
			for (const CouncilSponsorOption &option : options) {
				if (option.refusal.text == INVALID_STRING_ID) {
					this->sponsor_offers.push_back(option);
				} else if (this->sponsor_refusal.text == INVALID_STRING_ID) {
					this->sponsor_refusal = option.refusal;
				}
			}
			const CouncilRefusal industry_refusal = CouncilIndustryTermsRefusal(this->town, _local_company);
			this->industries_possible = industry_refusal.text == INVALID_STRING_ID;
			/* No fundable type at all is no offer, and no reason to give. */
			const bool tells = !this->industries_possible && industry_refusal.text != STR_ERROR_COUNCIL_INDUSTRY_NOT_FUNDABLE;
			if (tells && this->sponsor_refusal.text == INVALID_STRING_ID) this->sponsor_refusal = industry_refusal;
		}
		if (!this->sponsor_open || !this->industries_possible) this->industry_offers.clear();
		this->SetWidgetDisabledState(WID_TA_LOBBY, this->lobby_offers.empty());
		this->SetWidgetDisabledState(WID_TA_SPONSOR, this->sponsor_offers.empty() && this->industry_offers.empty() && !this->industries_possible);
	}

	/** Runs the industry site search a click on Sponsor needs, a row for each type with a site. Returns why it found none, else no text. */
	CouncilRefusal SearchIndustryOffers()
	{
		this->industry_offers.clear();
		if (!this->industries_possible) return {};
		CouncilRefusal refused{};
		for (const CouncilSponsorOption &option : CouncilIndustryOptions(this->town, _local_company)) {
			if (option.refusal.text == INVALID_STRING_ID) {
				this->industry_offers.push_back(option);
			} else {
				refused = option.refusal;
			}
		}
		return refused;
	}

	/** Opens the sponsor list as a click on Sponsor does, after the industry site search. A click that finds no row shows why, as a refused command does. */
	void OpenSponsorOffers()
	{
		/* A list the test console left open closes first, as a player's click closes it, so it drops its rows now and not after the search. */
		HideDropDownMenu(this);
		this->UpdateOffers();
		if (this->IsWidgetDisabled(WID_TA_SPONSOR)) {
			this->SetDirty();
			return;
		}
		const CouncilRefusal search_refusal = this->SearchIndustryOffers();
		if (this->sponsor_offers.empty() && this->industry_offers.empty()) {
			const CouncilRefusal &refusal = search_refusal.text != INVALID_STRING_ID ? search_refusal : this->sponsor_refusal;
			if (refusal.text == INVALID_STRING_ID) return;
			EncodedString detail = refusal.param.has_value() ? GetEncodedString(refusal.text, *refusal.param) : GetEncodedString(refusal.text);
			ShowErrorMessage(GetEncodedString(STR_ERROR_COUNCIL_CAN_T_SPONSOR), std::move(detail), WarningLevel::Info);
			return;
		}
		ShowDropDownList(this, this->GetOfferList(WID_TA_SPONSOR), -1, WID_TA_SPONSOR);
		this->sponsor_open = true;
	}

	DropDownList GetOfferList(WidgetID widget) const
	{
		DropDownList list;
		if (widget == WID_TA_LOBBY) {
			for (const CouncilLobbyOption &option : this->lobby_offers) {
				CouncilItem rule{};
				rule.kind = option.kind;
				list.push_back(std::make_unique<CouncilOfferItem>(CouncilRowTitle(rule), GetString(STR_COUNCIL_PRICE, option.price), to_underlying(option.kind)));
			}
			return list;
		}
		/* The offers come grouped, so a divider goes where the group changes. */
		std::optional<int> group;
		for (const std::vector<CouncilSponsorOption> *offers : {&this->sponsor_offers, &this->industry_offers}) {
			for (const CouncilSponsorOption &option : *offers) {
				const int option_group = SponsorOfferGroup(option.site);
				if (group.has_value() && *group != option_group) list.push_back(MakeDropDownListDividerItem());
				group = option_group;
				list.push_back(MakeSponsorItem(this->town, option));
			}
		}
		return list;
	}

	/** The map target of offer @p index of the dropdown of @p widget: the old centre a rule keeps trucks or diesel buses off, another rule's rings, or a site's plot. */
	std::optional<CouncilTarget> GetOfferTarget(WidgetID widget, int index) const
	{
		if (widget == WID_TA_LOBBY) {
			const CouncilKind kind = static_cast<CouncilKind>(index);
			if (kind != CouncilKind::Trucks && kind != CouncilKind::CleanCentre) {
				CouncilItem rule{};
				rule.kind = kind;
				rule.town = this->town->index;
				return CouncilItemTarget(rule);
			}
			const TileArea area = OldCentreToCome(this->town);
			return CouncilTarget{.anchor = area.GetCenterTile(), .area = area};
		}
		const CouncilSponsorOption *option = this->FindSponsorOffer(index);
		if (option == nullptr) return std::nullopt;
		return CouncilTarget{.anchor = option->area.GetCenterTile(), .area = option->area};
	}

	/** The sponsor offer whose dropdown result is @p result, or nullptr. */
	const CouncilSponsorOption *FindSponsorOffer(int result) const
	{
		for (const std::vector<CouncilSponsorOption> *offers : {&this->sponsor_offers, &this->industry_offers}) {
			const auto option = std::ranges::find(*offers, result, SponsorOfferResult);
			if (option != offers->end()) return &*option;
		}
		return nullptr;
	}

	void DrawRatings(const Rect &r, int top, std::span<const RatingRow> rows) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		const int gap = WidgetDimensions::scaled.hsep_wide;
		const Columns &c = this->columns;
		const int text_offset = (this->row_height - GetCharacterHeight(FontSize::Normal)) / 2;
		const int icon_offset = (this->row_height - static_cast<int>(this->icon_size.height)) / 2;
		const int exclusive_offset = (this->row_height - static_cast<int>(this->exclusive_size.height)) / 2;

		const Rect icon = r.WithWidth(this->icon_size.width, rtl);
		const Rect exclusive = r.Indent(this->icon_size.width + WidgetDimensions::scaled.hsep_normal, rtl).WithWidth(this->exclusive_size.width, rtl);
		/* The figures keep to the panel's end, under the wants' figures, and the names take what is left. */
		const Rect earned = r.WithWidth(c.earned, !rtl);
		const Rect wait = r.Indent(c.earned + gap, !rtl).WithWidth(c.wait, !rtl);
		const Rect food = r.Indent(c.earned + c.wait + 2 * gap, !rtl).WithWidth(c.food, !rtl);
		const Rect rides = r.Indent(c.earned + c.wait + c.food + 3 * gap, !rtl).WithWidth(c.rides, !rtl);
		const Rect text = r.Indent(this->GetRatingIndent(), rtl).Indent(c.earned + c.wait + c.food + c.rides + 4 * gap, !rtl);
		/* A noise line runs under the figures, which it has none of, up to Earned. */
		const Rect noise = r.Indent(this->GetRatingIndent(), rtl).Indent(c.earned + gap, !rtl);

		const int head_y = top + text_offset;
		DrawString(r.left, r.right, head_y, STR_LOCAL_AUTHORITY_COMPANY_RATINGS);
		DrawString(rides.left, rides.right, head_y, STR_LOCAL_AUTHORITY_RIDES, TextColour::FromString, AlignmentH::End);
		DrawString(food.left, food.right, head_y, STR_LOCAL_AUTHORITY_FOOD, TextColour::FromString, AlignmentH::End);
		DrawString(wait.left, wait.right, head_y, STR_LOCAL_AUTHORITY_WAIT, TextColour::FromString, AlignmentH::End);
		DrawString(earned.left, earned.right, head_y, STR_LOCAL_AUTHORITY_EARNED, TextColour::FromString, AlignmentH::End);
		int y = top + this->row_height;

		if (rows.empty()) {
			const Rect line = r.Indent(this->GetRatingIndent(), rtl);
			DrawString(line.left, line.right, y + text_offset, STR_LOCAL_AUTHORITY_NO_RATINGS);
			return;
		}
		for (const RatingRow &row : rows) {
			DrawCompanyIcon(row.company, icon.left, y + icon_offset);
			if (this->town->exclusivity == row.company) {
				DrawSprite(SPR_EXCLUSIVE_TRANSPORT, GetCompanyPalette(row.company), exclusive.left, y + exclusive_offset);
			}
			DrawString(text.left, text.right, y + text_offset, row.text);
			if (row.halves.has_value()) {
				const std::string rides_percent = GetString(STR_LOCAL_AUTHORITY_COMPANY_HALF, row.halves->rides * 100 / PEEP_RATING_HALF);
				const std::string food_percent = GetString(STR_LOCAL_AUTHORITY_COMPANY_HALF, row.halves->food * 100 / PEEP_RATING_HALF);
				DrawString(rides.left, rides.right, y + text_offset, rides_percent, TextColour::FromString, AlignmentH::End);
				DrawString(food.left, food.right, y + text_offset, food_percent, TextColour::FromString, AlignmentH::End);
			}
			if (row.wait.has_value()) {
				DrawString(wait.left, wait.right, y + text_offset, GetString(STR_LOCAL_AUTHORITY_COMPANY_WAIT, *row.wait), TextColour::FromString, AlignmentH::End);
			}
			DrawString(earned.left, earned.right, y + text_offset, CouncilEarnedText(row.earned), TextColour::Orange, AlignmentH::End);
			y += this->row_height;
			if (!row.cause.empty()) {
				DrawString(noise.left, noise.right, y + text_offset, row.cause);
				y += this->row_height;
			}
			for (const AirportNoise &airport : row.noise) {
				DrawString(noise.left, noise.right, y + text_offset, GetString(STR_LOCAL_AUTHORITY_AIRPORT_NOISE, airport.homes, airport.station));
				y += this->row_height;
			}
		}
	}

public:
	CouncilWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		this->town = Town::Get(window_number);
		/* A month end invalidates every council window once per changed town, and each rebuild searches the town for its plots. */
		this->invalidation_policy = WindowInvalidationPolicy::QueueSingle;
		this->InitNested(window_number);
	}

	void OnInit() override
	{
		this->icon_size = GetSpriteSize(SPR_COMPANY_ICON);
		this->exclusive_size = GetSpriteSize(SPR_EXCLUSIVE_TRANSPORT);
		this->row_height = std::max({static_cast<int>(this->icon_size.height), static_cast<int>(this->exclusive_size.height), GetCharacterHeight(FontSize::Normal)}) + WidgetDimensions::scaled.vsep_normal;
		this->ComputeColumns();
		this->UpdateOffers();
	}

	void OnPaint() override
	{
		this->SetWidgetLoweredState(WID_TA_ZONE_BUTTON, this->town->show_zone);
		this->DrawWidgets();
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_TA_CAPTION) return GetString(STR_LOCAL_AUTHORITY_CAPTION, this->window_number);
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (widget != WID_TA_INFO) return;
		/* Room for every company there is, so one the town starts rating fits, and for the lines under the rows held now. */
		this->rating_lines = std::max(static_cast<uint>(Company::GetNumItems()), CountRatingLines(this->GetRatingRows()));
		this->item_rows = this->GetItemRows();
		size.width = std::max<uint>(size.width, this->GetContentWidth() + padding.width);
		size.height = std::max<uint>(size.height, this->GetContentHeight(this->rating_lines) + padding.height);
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_TA_INFO) return;
		const Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
		const bool rtl = _current_text_dir == TD_RTL;
		const int gap = WidgetDimensions::scaled.vsep_wide;
		const int text_offset = (this->row_height - GetCharacterHeight(FontSize::Normal)) / 2;
		int y = ir.top;

		Rect character = ir;
		if (PeepCouncilCap(this->town) > 0) {
			const std::string budget = GetString(STR_COUNCIL_BUDGET, PeepCouncilBudget(this->town));
			const int budget_width = GetStringBoundingBox(budget).width;
			DrawString(ir.left, ir.right, y + text_offset, budget, TextColour::FromString, AlignmentH::End);
			character = ir.Indent(budget_width + WidgetDimensions::scaled.hsep_wide, !rtl);
		}
		DrawString(character.left, character.right, y + text_offset, this->GetCharacterLine());
		y += this->row_height + gap;

		if (PeepCouncilCap(this->town) > 0) {
			this->DrawItems(ir, y);
			y += static_cast<int>(1 + std::max(COUNCIL_ROWS, this->item_rows)) * this->row_height + gap;
		} else {
			DrawString(ir.left, ir.right, y + text_offset, GetString(STR_COUNCIL_NO_COUNCIL, this->town->index, COUNCIL_RESIDENTS));
			y += this->row_height + gap;
		}

		const std::vector<RatingRow> rows = this->GetRatingRows();
		this->DrawRatings(ir, y, rows);
	}

	void Close(int data = 0) override
	{
		SetCouncilHover(this, nullptr);
		this->Window::Close(data);
	}

	void OnMouseOver(Point pt, WidgetID widget) override
	{
		const CouncilItem *item = widget == WID_TA_INFO && pt.x >= 0 ? this->ItemAt(pt.y) : nullptr;
		if (item == nullptr && this->picked.has_value()) item = &*this->picked;
		SetCouncilHover(this, item);
	}

	void OnClick(Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_TA_INFO: {
				const CouncilItem *item = this->ItemAt(pt.y);
				if (item == nullptr) return;
				this->picked = *item;
				SetCouncilHover(this, item);
				if (this->TenderItemAt(pt) != nullptr) {
					ShowCouncilTender(this->town->index, item->kind);
					break;
				}
				ShowCouncilTarget(*item);
				break;
			}

			case WID_TA_LOBBY:
				this->UpdateOffers();
				if (this->IsWidgetDisabled(widget)) {
					this->SetDirty();
					break;
				}
				ShowDropDownList(this, this->GetOfferList(widget), -1, widget);
				break;

			case WID_TA_SPONSOR:
				this->OpenSponsorOffers();
				break;

			case WID_TA_ZONE_BUTTON: {
				const bool show = !this->town->show_zone;
				const TownID index = this->town->index;
				show ? _town_local_authority_kdtree.Insert(index) : _town_local_authority_kdtree.Remove(index);
				this->town->show_zone = show;
				this->SetWidgetLoweredState(widget, show);
				this->SetWidgetDirty(widget);
				MarkWholeNonMapViewportsDirty();
				SndClickBeep();
				break;
			}

			case WID_TA_SETTINGS_BUTTON:
				ShowTownSettingsWindow(this->town->index);
				break;
		}
	}

	bool OnTooltip(Point pt, WidgetID widget, TooltipCloseCondition close_cond) override
	{
		switch (widget) {
			case WID_TA_LOBBY:
			case WID_TA_SPONSOR: {
				if (!this->IsWidgetDisabled(widget)) return false;
				const CouncilRefusal &refusal = widget == WID_TA_LOBBY ? this->lobby_refusal : this->sponsor_refusal;
				GuiShowTooltips(this, GetEncodedString(STR_COUNCIL_LINE, CouncilRefusalLine(refusal)), close_cond);
				return true;
			}

			case WID_TA_INFO:
				if (this->TenderItemAt(pt) == nullptr) return false;
				GuiShowTooltips(this, GetEncodedString(STR_COUNCIL_PAYS_TOOLTIP), close_cond);
				return true;

			default:
				return false;
		}
	}

	void OnDropdownSelect(WidgetID widget, int index, int) override
	{
		if (widget == WID_TA_LOBBY) Command<Commands::CouncilLobby>::Post(STR_ERROR_COUNCIL_CAN_T_LOBBY, this->town->index, static_cast<CouncilKind>(index));
		if (widget == WID_TA_SPONSOR) {
			const CouncilSite site = static_cast<CouncilSite>(index >> 16);
			const uint16_t target = static_cast<uint16_t>(index & 0xFFFF);
			Command<Commands::CouncilSponsor>::Post(STR_ERROR_COUNCIL_CAN_T_SPONSOR, this->town->index, site, target);
		}
	}

	void OnDropdownHover(WidgetID widget, int index) override
	{
		const std::optional<CouncilTarget> target = index < 0 ? std::nullopt : this->GetOfferTarget(widget, index);
		if (target.has_value()) {
			SetCouncilHoverArea(this, &*target);
			this->shows_offer = true;
			return;
		}
		if (!this->shows_offer) return;
		this->shows_offer = false;
		/* Another window may have taken the outline while the list was open, and keeps it. */
		const bool owned = SetCouncilHoverArea(this, nullptr);
		if (owned && this->picked.has_value()) SetCouncilHover(this, &*this->picked);
	}

	void OnDropdownClose(Point pt, WidgetID widget, int index, int click_result, bool instant_close) override
	{
		this->Window::OnDropdownClose(pt, widget, index, click_result, instant_close);
		this->OnDropdownHover(widget, -1);
		if (widget != WID_TA_SPONSOR) return;
		this->sponsor_open = false;
		this->industry_offers.clear();
	}

	/** Click item row @p row as a player does, for the test console, on its Pays cell when @p pays. Returns false when the row holds no item. */
	bool ClickItemRow(size_t row, bool pays)
	{
		const Rect ir = this->GetWidget<NWidgetBase>(WID_TA_INFO)->GetCurrentRect().Shrink(WidgetDimensions::scaled.framerect);
		const int x = pays ? this->GetPaysColumn(ir).left : ir.left;
		const Point pt{x, this->GetItemsTop(ir.top) + static_cast<int>(row) * this->row_height};
		if (this->ItemAt(pt.y) == nullptr) return false;
		this->OnClick(pt, WID_TA_INFO, 1);
		return true;
	}

	/** Open the lobby or sponsor dropdown as a click does, for the test console. Returns false when the button is disabled. */
	bool OpenOffers(bool sponsor)
	{
		const WidgetID widget = sponsor ? WID_TA_SPONSOR : WID_TA_LOBBY;
		this->OnClick({}, widget, 1);
		return !this->IsWidgetDisabled(widget);
	}

	/** Pick row @p row of the lobby or sponsor offers as the dropdown does, the sponsor list opened by a click, for the test console. Returns false past the last row. */
	bool PickOffer(bool sponsor, uint row)
	{
		const WidgetID widget = sponsor ? WID_TA_SPONSOR : WID_TA_LOBBY;
		if (sponsor) {
			this->OpenSponsorOffers();
			if (!this->sponsor_open) return false;
		} else {
			this->UpdateOffers();
		}
		const DropDownList list = this->GetOfferList(widget);
		const bool picks = row < list.size() && list[row]->Selectable();
		if (picks) this->OnDropdownSelect(widget, list[row]->result, -1);
		HideDropDownMenu(this);
		return picks;
	}

	/** Hovers row @p row of the sponsor offers as the dropdown does, opening the list by a click when shut, for the test console. Returns false past the last row or on a divider. */
	bool HoverOffer(uint row)
	{
		if (!this->sponsor_open) this->OpenSponsorOffers();
		const DropDownList list = this->GetOfferList(WID_TA_SPONSOR);
		if (row >= list.size() || !list[row]->Selectable()) return false;
		this->OnDropdownHover(WID_TA_SPONSOR, list[row]->result);
		return true;
	}

	/** Works the sponsor offers out again as an invalidation does, then opens the list as a click does, each timed, and gives one line for each row with its tooltip, for the test console. */
	std::vector<std::string> DescribeSponsorOffers()
	{
		const auto micros_since = [](std::chrono::steady_clock::time_point start) {
			return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
		};
		HideDropDownMenu(this);
		const auto rebuild_start = std::chrono::steady_clock::now();
		this->UpdateOffers();
		const auto rebuild = micros_since(rebuild_start);
		const auto click_start = std::chrono::steady_clock::now();
		this->OpenSponsorOffers();
		const auto click = micros_since(click_start);
		std::vector<std::string> lines;
		lines.push_back(fmt::format("sponsor offers {} rebuilt in {}.{:03} ms, clicked in {}.{:03} ms, list {}, refusal {}", this->sponsor_offers.size() + this->industry_offers.size(),
				rebuild / 1000, rebuild % 1000, click / 1000, click % 1000, this->sponsor_open ? "open" : "shut",
				this->sponsor_refusal.text == INVALID_STRING_ID ? std::string{"none"} : CouncilRefusalLine(this->sponsor_refusal)));
		for (const auto &item : this->GetOfferList(WID_TA_SPONSOR)) {
			if (!item->Selectable()) {
				lines.push_back("  ---");
				continue;
			}
			const EncodedString *tooltip = item->GetTooltip();
			const CouncilSponsorOption *option = this->FindSponsorOffer(item->result);
			if (option == nullptr) continue;
			lines.push_back(fmt::format("  site {} target {} price {} area {},{} {}x{} tip {}", to_underlying(option->site), option->target, option->price,
					TileX(option->area.tile), TileY(option->area.tile), option->area.w, option->area.h, tooltip != nullptr ? tooltip->GetDecodedString() : std::string{}));
		}
		return lines;
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, bool gui_scope = true) override
	{
		if (!gui_scope) return;
		if (this->Refresh()) return;
		this->UpdateOffers();
	}

	/* Offers wait for the invalidate each monthly review sends, since a site's offer searches the town for its plot. */
	void OnHundredthTick() override
	{
		this->Refresh();
	}

	/** Drop a gone picked item and redraw, growing the window for a line or a council it did not keep room for. Returns whether it grew, which redid the offers. */
	bool Refresh()
	{
		if (this->picked.has_value() && !CouncilItemExists(*this->picked)) this->picked.reset();
		RefreshCouncilHover();
		if (CountRatingLines(this->GetRatingRows()) > this->rating_lines || this->GetItemRows() != this->item_rows) {
			this->ReInit();
			return true;
		}
		this->SetDirty();
		return false;
	}
};

static WindowDesc _council_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "view_town_council", 0, 0,
	WindowClass::TownAuthority, WindowClass::None,
	{},
	_nested_council_widgets
);

/** Centre the main view on @p item's target, or with Ctrl open a viewport there. */
void ShowCouncilTarget(const CouncilItem &item)
{
	const TileIndex anchor = CouncilItemTarget(item).anchor;
	if (anchor == INVALID_TILE) return;
	if (_ctrl_pressed) {
		ShowExtraViewportWindow(anchor);
	} else {
		ScrollMainWindowToTile(anchor);
	}
}

void ShowCouncilWindow(TownID town)
{
	if (!Town::IsValidID(town)) return;
	AllocateWindowDescFront<CouncilWindow>(_council_desc, town);
}

/** The open council window of @p town, for the test console, or nullptr. */
static CouncilWindow *FindCouncilWindow(TownID town)
{
	return dynamic_cast<CouncilWindow *>(FindWindowById(WindowClass::TownAuthority, town));
}

bool ClickCouncilRow(TownID town, size_t row)
{
	CouncilWindow *w = FindCouncilWindow(town);
	return w != nullptr && w->ClickItemRow(row, false);
}

bool ClickCouncilPays(TownID town, size_t row)
{
	CouncilWindow *w = FindCouncilWindow(town);
	return w != nullptr && w->ClickItemRow(row, true);
}

bool OpenCouncilOffers(TownID town, bool sponsor)
{
	CouncilWindow *w = FindCouncilWindow(town);
	return w != nullptr && w->OpenOffers(sponsor);
}

bool PickCouncilOffer(TownID town, bool sponsor, uint row)
{
	CouncilWindow *w = FindCouncilWindow(town);
	return w != nullptr && w->PickOffer(sponsor, row);
}

bool HoverCouncilSponsorOffer(TownID town, uint row)
{
	CouncilWindow *w = FindCouncilWindow(town);
	return w != nullptr && w->HoverOffer(row);
}

std::vector<std::string> DescribeCouncilSponsorOffers(TownID town)
{
	CouncilWindow *w = FindCouncilWindow(town);
	if (w == nullptr) return {"no council window"};
	return w->DescribeSponsorOffers();
}
