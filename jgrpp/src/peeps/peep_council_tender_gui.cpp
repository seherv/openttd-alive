/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <http://www.gnu.org/licenses/>.
 */

/** @file peep_council_tender_gui.cpp The tender window of a council item, where companies bid to hold it alone (DESIGN.md Council rivalry). */

#include "../stdafx.h"
#include "peep_council_gui.h"
#include "peep_council.h"
#include "peep_council_cmd.h"
#include "../command_func.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../company_gui.h"
#include "../currency_func.h"
#include "../core/string_consumer.hpp"
#include "../core/utf8.hpp"
#include "../date_func.h"
#include "../gfx_func.h"
#include "../news_type.h"
#include "../string_func.h"
#include "../strings_func.h"
#include "../textbuf_gui.h"
#include "../town.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../widgets/peep_council_widget.h"
#include "../table/sprites.h"
#include "../table/strings.h"

#include <algorithm>
#include <cmath>

#include "../safeguards.h"

/** Bid rows the window keeps room for; more scroll. */
static constexpr uint COUNCIL_TENDER_ROWS = 4;
/** A step of the bid arrows, in hundredths of what the council pays. */
static constexpr int64_t COUNCIL_BID_STEP_PERCENT = 5;
/** Digits a sum keeps room for: a month's 7, a rider's 5 in hundredths. */
static constexpr uint COUNCIL_SUM_DIGITS = 7;

static constexpr std::initializer_list<NWidgetPart> _nested_council_tender_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_CT_CAPTION), SetStringTip(STR_COUNCIL_TENDER_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_CT_INFO), SetFill(1, 0), EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Brown, WID_CT_BIDS), SetFill(1, 0), SetScrollbar(WID_CT_SCROLLBAR), EndContainer(),
		NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_CT_SCROLLBAR),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_CT_REASON), SetFill(1, 0), EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PUSHIMGBTN, Colours::Brown, WID_CT_LESS), SetSpriteTip(SPR_ARROW_DOWN, STR_COUNCIL_TENDER_LESS_TOOLTIP), SetFill(0, 1), SetAspect(WidgetDimensions::ASPECT_UP_DOWN_BUTTON),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_CT_SUM), SetFill(1, 0), SetToolTip(STR_COUNCIL_TENDER_SUM_TOOLTIP),
		NWidget(WWT_PUSHIMGBTN, Colours::Brown, WID_CT_MORE), SetSpriteTip(SPR_ARROW_UP, STR_COUNCIL_TENDER_MORE_TOOLTIP), SetFill(0, 1), SetAspect(WidgetDimensions::ASPECT_UP_DOWN_BUTTON),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_CT_BID), SetFill(0, 1), SetMinimalSize(60, 0), SetStringTip(STR_COUNCIL_TENDER_BID, STR_COUNCIL_TENDER_BID_TOOLTIP),
	EndContainer(),
};

/** The calendar date shown for economy date @p date, as far from today in ticks as it is, since a wallclock calendar runs at its own rate. */
static CalTime::Date ShownDate(EconTime::Date date)
{
	const int64_t econ_days = (date - EconTime::CurDate()).base();
	const int64_t ticks = econ_days * DAY_TICKS * DayLengthFactor();
	return CalTime::CurDate() + static_cast<int32_t>(ticks / TicksPerCalendarDay());
}

/** Window number of the tender window of @p town's item of @p kind. */
static WindowNumber TenderWindowNumber(TownID town, CouncilKind kind)
{
	return town.base() * COUNCIL_KINDS + to_underlying(kind);
}

class CouncilTenderWindow : public Window {
	TownID town;
	CouncilKind kind;
	Scrollbar *vscroll = nullptr;
	int line_height = 0;
	int name_width = 0; ///< The bid rows' company column.
	int sum_width = 0;  ///< The bid rows' sum column.
	int date_width = 0; ///< The bid rows' date column.
	CouncilBidRange range{}; ///< What the viewing company may bid now, worked out on a change, not on paint.
	int64_t sum = 0;         ///< The bid the row holds.
	bool sum_set = false;    ///< The player moved or typed the sum, so it no longer follows the most allowed.

	/** The item the window is about, or nullptr once its council dropped it. */
	const CouncilItem *GetItem() const
	{
		if (!Town::IsValidID(this->town)) return nullptr;
		const std::span<const CouncilItem> items = PeepCouncilItemsOf(this->town);
		/* The kind's tendered item, as the bid command finds it: a co-funded workers item has no tender. */
		const auto it = std::ranges::find_if(items, [this](const CouncilItem &item) { return item.kind == this->kind && !item.cofunded; });
		return it == items.end() ? nullptr : &*it;
	}

	bool CanBid() const
	{
		return Company::IsValidID(_local_company) && this->range.refusal.text == INVALID_STRING_ID;
	}

	/** Works out the viewing company's range and keeps the sum in it, following the most until the player sets it. */
	void UpdateRange(const Town *t, const CouncilItem &item)
	{
		this->range = Company::IsValidID(_local_company) ? CouncilMayBid(t, item, _local_company) : CouncilBidRange{{STR_COUNCIL_NO_COMPANY, std::nullopt}};
		const bool can_bid = this->CanBid();
		for (const WidgetID widget : {WID_CT_LESS, WID_CT_SUM, WID_CT_MORE, WID_CT_BID}) this->SetWidgetDisabledState(widget, !can_bid);
		if (!can_bid) {
			/* The row keeps a figure while it cannot bid: the lowest bid, else what the council pays. */
			this->sum = item.bids.empty() ? CouncilPaysNow(t, item) : item.bids.back().sum;
			this->sum_set = false;
			return;
		}
		this->sum = this->sum_set ? std::clamp(this->sum, this->range.least, this->range.most) : this->range.most;
		this->SetWidgetDisabledState(WID_CT_LESS, this->sum <= this->range.least);
		this->SetWidgetDisabledState(WID_CT_MORE, this->sum >= this->range.most);
	}

	void Refresh()
	{
		const CouncilItem *item = this->GetItem();
		if (item == nullptr) return;
		this->UpdateRange(Town::Get(this->town), *item);
		this->vscroll->SetCount(item->bids.size());
		this->SetDirty();
	}

	void SetSum(int64_t sum)
	{
		this->sum = std::clamp(sum, this->range.least, this->range.most);
		this->sum_set = true;
		this->SetWidgetDisabledState(WID_CT_LESS, this->sum <= this->range.least);
		this->SetWidgetDisabledState(WID_CT_MORE, this->sum >= this->range.most);
		this->SetDirty();
	}

	/** The state line: when the tender closes, who holds the item, or why no tender opens. Draws its own pieces for a holder's colour. */
	void DrawStateLine(const Rect &r, int y, const Town *t, const CouncilItem &item) const
	{
		switch (CouncilItemTenderState(t, item)) {
			case CouncilTenderState::Open:
				DrawString(r.left, r.right, y, GetString(STR_COUNCIL_TENDER_OPEN, COUNCIL_TENDER_DAYS));
				return;

			case CouncilTenderState::InTender: {
				const int days = (item.tender_close - EconTime::CurDate()).base();
				if (days <= 0) {
					DrawString(r.left, r.right, y, STR_COUNCIL_TENDER_CLOSES_TODAY);
					return;
				}
				DrawString(r.left, r.right, y, GetString(STR_COUNCIL_TENDER_CLOSES, ShownDate(item.tender_close), days));
				return;
			}

			case CouncilTenderState::Held: {
				const bool rtl = _current_text_dir == TD_RTL;
				const std::string name = GetString(STR_COMPANY_NAME, item.holder);
				const int name_width = GetStringBoundingBox(name).width;
				const Rect name_rect = r.WithWidth(name_width, rtl);
				DrawString(name_rect.left, name_rect.right, y, name, GetDrawStringCompanyColour(item.holder));
				const Rect rest = r.Indent(name_width + GetCharacterWidth(FontSize::Normal, ' '), rtl);
				DrawString(rest.left, rest.right, y, GetString(STR_COUNCIL_TENDER_HELD, CouncilBidText(item.kind, item.held_sum), item.held_months));
				return;
			}

			case CouncilTenderState::Bonus:
				DrawString(r.left, r.right, y, GetString(STR_COUNCIL_TENDER_BONUS, item.bonus_months));
				return;

			case CouncilTenderState::Closed:
				DrawString(r.left, r.right, y, GetString(STR_COUNCIL_TENDER_SMALL_TOWN, COUNCIL_TENDER_RESIDENTS));
				return;
		}
	}

	/** The reason line: the range the company may bid in, else why it may not while a tender can run. */
	std::string GetReasonLine(const Town *t, const CouncilItem &item) const
	{
		if (this->CanBid()) return GetString(STR_COUNCIL_TENDER_RANGE, CouncilBidText(this->kind, this->range.least), CouncilBidText(this->kind, this->range.most));
		const CouncilTenderState state = CouncilItemTenderState(t, item);
		/* The state line already says why a held, taken back or small town's item opens no tender. */
		if (state != CouncilTenderState::Open && state != CouncilTenderState::InTender) return {};
		return CouncilRefusalLine(this->range.refusal);
	}

	/** Width of the widest line the info and reason panels can show for this kind, so the window never changes size. */
	int GetLongestLineWidth() const
	{
		const auto width = [](const std::string &text) { return static_cast<int>(GetStringBoundingBox(text).width); };
		const std::string most = CouncilBidText(this->kind, static_cast<int64_t>(GetParamMaxDigits(COUNCIL_SUM_DIGITS)));
		int longest_name = 0;
		for (const Company *c : Company::Iterate()) longest_name = std::max(longest_name, width(GetString(STR_COMPANY_NAME, c->index)));
		const int space = GetCharacterWidth(FontSize::Normal, ' ');
		int longest_date = 0;
		const CalTime::Year year = CalTime::CurYear();
		for (CalTime::Month month = 0; month < 12; month++) {
			const CalTime::Date date = CalTime::ConvertYMDToDate(year, month, 28);
			longest_date = std::max(longest_date, width(GetString(STR_COUNCIL_TENDER_CLOSES, date, COUNCIL_TENDER_DAYS)));
		}
		return std::max({
			width(GetString(STR_COUNCIL_TENDER_PAYS, most)),
			width(GetString(STR_COUNCIL_TENDER_HOLDS, COUNCIL_HOLD_MONTHS / 12)),
			width(GetString(STR_COUNCIL_TENDER_OPEN, COUNCIL_TENDER_DAYS)),
			longest_date,
			longest_name + space + width(GetString(STR_COUNCIL_TENDER_HELD, most, COUNCIL_HOLD_MONTHS)),
			width(GetString(STR_COUNCIL_TENDER_BONUS, COUNCIL_BONUS_MONTHS)),
			width(GetString(STR_COUNCIL_TENDER_SMALL_TOWN, COUNCIL_TENDER_RESIDENTS)),
			width(GetString(STR_COUNCIL_TENDER_RANGE, most, most)),
			width(CouncilRefusalLine({STR_ERROR_COUNCIL_BID_LOWEST, std::nullopt})),
			width(CouncilRefusalLine({STR_ERROR_COUNCIL_BID_NO_ROOM, std::nullopt})),
			width(CouncilRefusalLine({STR_ERROR_COUNCIL_PAYS_NOTHING, std::nullopt})),
			width(CouncilRefusalLine({STR_COUNCIL_NO_COMPANY, std::nullopt})),
		});
	}

	void ComputeColumns()
	{
		this->name_width = 0;
		for (const Company *c : Company::Iterate()) this->name_width = std::max<int>(this->name_width, GetStringBoundingBox(GetString(STR_COMPANY_NAME, c->index)).width);
		/* A company founded while the window is open fits a name of 20 wide letters. */
		this->name_width = std::max<int>(this->name_width, 20 * GetCharacterWidth(FontSize::Normal, 'n'));
		this->sum_width = GetStringBoundingBox(CouncilBidText(this->kind, static_cast<int64_t>(GetParamMaxDigits(COUNCIL_SUM_DIGITS)))).width;
		this->date_width = 0;
		const CalTime::Year year = CalTime::CurYear();
		for (CalTime::Month month = 0; month < 12; month++) {
			const CalTime::Date date = CalTime::ConvertYMDToDate(year, month, 28);
			this->date_width = std::max<int>(this->date_width, GetStringBoundingBox(GetString(STR_JUST_DATE_LONG, date)).width);
		}
	}

	void DrawInfo(const Rect &r) const
	{
		const Town *t = Town::GetIfValid(this->town);
		const CouncilItem *item = this->GetItem();
		if (t == nullptr || item == nullptr) return;
		int y = r.top;
		DrawString(r.left, r.right, y, GetString(STR_COUNCIL_TENDER_PAYS, CouncilBidText(item->kind, CouncilPaysNow(t, *item))));
		y += this->line_height;
		DrawString(r.left, r.right, y, GetString(STR_COUNCIL_TENDER_HOLDS, COUNCIL_HOLD_MONTHS / 12));
		y += this->line_height;
		this->DrawStateLine(r, y, t, *item);
	}

	void DrawBids(const Rect &r) const
	{
		const Town *t = Town::GetIfValid(this->town);
		const CouncilItem *item = this->GetItem();
		if (t == nullptr || item == nullptr) return;
		if (item->bids.empty()) {
			const CouncilTenderState state = CouncilItemTenderState(t, *item);
			DrawString(r.left, r.right, r.top, state == CouncilTenderState::Open ? STR_COUNCIL_TENDER_NO_BIDS : STR_COUNCIL_TENDER_NONE_OPEN);
			return;
		}
		const bool rtl = _current_text_dir == TD_RTL;
		const int gap = WidgetDimensions::scaled.hsep_wide;
		const Rect date = r.WithWidth(this->date_width, !rtl);
		const Rect sum = r.Indent(this->date_width + gap, !rtl).WithWidth(this->sum_width, !rtl);
		const Rect name = r.Indent(this->date_width + this->sum_width + 2 * gap, !rtl);
		const size_t first = this->vscroll->GetPosition();
		const size_t last = std::min<size_t>(item->bids.size(), first + this->vscroll->GetCapacity());
		int y = r.top;
		/* Each bid is lower than the one before, so the lowest is the last placed and goes on top. */
		for (size_t row = first; row < last; row++) {
			const CouncilBid &bid = item->bids[item->bids.size() - 1 - row];
			DrawString(name.left, name.right, y, GetString(STR_COMPANY_NAME, bid.company), GetDrawStringCompanyColour(bid.company));
			DrawString(sum.left, sum.right, y, CouncilBidText(item->kind, bid.sum), TextColour::Black, AlignmentH::End);
			DrawString(date.left, date.right, y, GetString(STR_JUST_DATE_LONG, ShownDate(bid.date)), TextColour::Black, AlignmentH::End);
			y += this->line_height;
		}
	}

	/** The sum as typed in the number box: whole currency a month, or a rider's rate with two decimals. */
	std::string GetTypedSum() const
	{
		const int64_t shown = this->sum * GetCurrency().rate;
		if (!CouncilPaysPerRider(this->kind)) return fmt::format("{}", shown);
		const auto [separator, length] = EncodeUtf8(GetDecimalSeparatorChar());
		return fmt::format("{}{}{:02}", shown / 100, std::string_view(separator, length), shown % 100);
	}

	/** @p typed read back into a bid's unit, or none when it is no number. */
	std::optional<int64_t> ParseTypedSum(std::string_view typed) const
	{
		const int64_t rate = std::max<int64_t>(1, GetCurrency().rate);
		if (!CouncilPaysPerRider(this->kind)) {
			const std::optional<uint64_t> value = ParseInteger<uint64_t>(typed);
			if (!value.has_value() || *value > static_cast<uint64_t>(INT64_MAX)) return std::nullopt;
			return (static_cast<int64_t>(*value) + rate / 2) / rate;
		}
		const std::string decimal = str_replace_wchar(typed, GetDecimalSeparatorChar(), '.');
		const double figure = std::atof(decimal.c_str());
		if (!(figure >= 0) || figure * 100 > static_cast<double>(INT64_MAX)) return std::nullopt;
		return (static_cast<int64_t>(std::llround(figure * 100)) + rate / 2) / rate;
	}

	void PlaceBid()
	{
		if (!this->CanBid()) return;
		Command<Commands::CouncilBid>::Post(STR_ERROR_COUNCIL_CAN_T_BID, this->town, this->kind, this->sum);
		this->sum_set = false;
	}

public:
	CouncilTenderWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc),
			town(static_cast<uint32_t>(window_number) / COUNCIL_KINDS), kind(static_cast<CouncilKind>(window_number % COUNCIL_KINDS))
	{
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_CT_SCROLLBAR);
		this->FinishInitNested(window_number);
		this->Refresh();
	}

	void OnInit() override
	{
		this->line_height = GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.vsep_normal;
		this->ComputeColumns();
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		switch (widget) {
			case WID_CT_CAPTION: {
				const CouncilItem *item = this->GetItem();
				if (item == nullptr) return {};
				return GetString(STR_COUNCIL_TENDER_CAPTION, CouncilItemTitle(*item), this->town);
			}
			case WID_CT_SUM:
				return CouncilBidText(this->kind, this->sum);
			default:
				return this->Window::GetWidgetString(widget, stringid);
		}
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, const Dimension &padding, [[maybe_unused]] Dimension &fill, Dimension &resize) override
	{
		const int gap = WidgetDimensions::scaled.hsep_wide;
		switch (widget) {
			case WID_CT_INFO:
				size.width = std::max<uint>(size.width, this->GetLongestLineWidth() + padding.width);
				size.height = std::max<uint>(size.height, 3 * this->line_height + padding.height);
				break;

			case WID_CT_BIDS:
				size.width = std::max<uint>(size.width, this->name_width + this->sum_width + this->date_width + 2 * gap + padding.width);
				size.height = std::max<uint>(size.height, COUNCIL_TENDER_ROWS * this->line_height + padding.height);
				resize.height = this->line_height;
				break;

			case WID_CT_REASON:
				size.height = std::max<uint>(size.height, this->line_height + padding.height);
				break;

			case WID_CT_SUM:
				size.width = std::max<uint>(size.width, this->sum_width + padding.width);
				break;
		}
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		const Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
		switch (widget) {
			case WID_CT_INFO:
				this->DrawInfo(ir);
				break;

			case WID_CT_BIDS:
				this->DrawBids(ir);
				break;

			case WID_CT_REASON: {
				const Town *t = Town::GetIfValid(this->town);
				const CouncilItem *item = this->GetItem();
				if (t == nullptr || item == nullptr) break;
				DrawString(ir.left, ir.right, ir.top, GetString(STR_COUNCIL_LINE, this->GetReasonLine(t, *item)));
				break;
			}
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		if (!this->CanBid()) return;
		const CouncilItem *item = this->GetItem();
		if (item == nullptr) return;
		const int64_t step = std::max<int64_t>(1, CouncilPaysNow(Town::Get(this->town), *item) * COUNCIL_BID_STEP_PERCENT / 100);
		switch (widget) {
			case WID_CT_LESS:
				this->SetSum(this->sum - step);
				break;

			case WID_CT_MORE:
				this->SetSum(this->sum + step);
				break;

			case WID_CT_SUM: {
				const StringID caption = CouncilPaysPerRider(this->kind) ? STR_COUNCIL_TENDER_QUERY_RIDER : STR_COUNCIL_TENDER_QUERY_MONTH;
				const CharSetFilter filter = CouncilPaysPerRider(this->kind) ? CS_NUMERAL_DECIMAL : CS_NUMERAL;
				ShowQueryString(this->GetTypedSum(), caption, 16, this, filter, {});
				break;
			}

			case WID_CT_BID:
				this->PlaceBid();
				break;
		}
	}

	void OnQueryTextFinished(std::optional<std::string> str) override
	{
		if (!str.has_value() || str->empty() || !this->CanBid()) return;
		const std::optional<int64_t> typed = this->ParseTypedSum(*str);
		if (typed.has_value()) this->SetSum(*typed);
	}

	bool OnTooltip([[maybe_unused]] Point pt, WidgetID widget, TooltipCloseCondition close_cond) override
	{
		if (widget != WID_CT_BID || !this->IsWidgetDisabled(widget)) return false;
		const std::string reason = CouncilRefusalLine(this->range.refusal);
		if (reason.empty()) return false;
		GuiShowTooltips(this, GetEncodedString(STR_COUNCIL_LINE, reason), close_cond);
		return true;
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_CT_BIDS, WidgetDimensions::scaled.framerect.Vertical());
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, bool gui_scope = true) override
	{
		if (!gui_scope) return;
		if (this->GetItem() == nullptr) {
			this->Close();
			return;
		}
		this->Refresh();
	}

	/* The days left and the council's pay move without an invalidation. */
	void OnHundredthTick() override
	{
		this->OnInvalidateData();
	}

	/** Click @p button as a player does, for the test console: less, more, bid, or sum with @p typed as typed in the number box. */
	bool ClickForTest(std::string_view button, std::string_view typed)
	{
		if (button == "less") this->OnClick({}, WID_CT_LESS, 1);
		else if (button == "more") this->OnClick({}, WID_CT_MORE, 1);
		else if (button == "bid") this->OnClick({}, WID_CT_BID, 1);
		else if (button == "sum") this->OnQueryTextFinished(std::string(typed));
		else return false;
		return true;
	}
};

static WindowDesc _council_tender_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "view_council_tender", 0, 0,
	WindowClass::CouncilTender, WindowClass::None,
	{},
	_nested_council_tender_widgets
);

void ShowCouncilTender(TownID town, CouncilKind kind)
{
	if (!Town::IsValidID(town) || IsCouncilRule(kind)) return;
	const std::span<const CouncilItem> items = PeepCouncilItemsOf(town);
	const bool open_item = std::ranges::any_of(items, [kind](const CouncilItem &item) { return item.kind == kind && !item.cofunded; });
	if (!open_item) return;
	AllocateWindowDescFront<CouncilTenderWindow>(_council_tender_desc, TenderWindowNumber(town, kind));
}

bool ClickCouncilTender(TownID town, CouncilKind kind, std::string_view button, std::string_view typed)
{
	CouncilTenderWindow *w = dynamic_cast<CouncilTenderWindow *>(FindWindowById(WindowClass::CouncilTender, TenderWindowNumber(town, kind)));
	return w != nullptr && w->ClickForTest(button, typed);
}

/** A tender's news, whose click opens the tender window. */
struct CouncilTenderNews : NewsAllocatedData {
	TownID town;
	CouncilKind kind;

	CouncilTenderNews(TownID town, CouncilKind kind) : town(town), kind(kind) {}

	void OnClick() const override
	{
		ShowCouncilTender(this->town, this->kind);
	}
};

std::unique_ptr<NewsAllocatedData> CouncilTenderNewsData(TownID town, CouncilKind kind)
{
	return std::make_unique<CouncilTenderNews>(town, kind);
}
