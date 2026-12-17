/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file industry_gui.cpp GUIs related to industries. */

#include "stdafx.h"
#include <numeric>
#include <ranges>
#include "error.h"
#include "gui.h"
#include "settings_gui.h"
#include "sound_func.h"
#include "window_func.h"
#include "textbuf_gui.h"
#include "command_func.h"
#include "viewport_func.h"
#include "industry.h"
#include "drag_ghost.h"
#include "industry_fields.h"
#include "industry_ghost.h"
#include "industry_site.h"
#include "industry_sizes.h"
#include "industry_cmd.h"
#include "town.h"
#include "cargo_type.h"
#include "cheat_type.h"
#include "newgrf_badge.h"
#include "newgrf_badge_gui.h"
#include "newgrf_industries.h"
#include "newgrf_text.h"
#include "newgrf_debug.h"
#include "network/network.h"
#include "strings_func.h"
#include "company_func.h"
#include "tilehighlight_func.h"
#include "string_func.h"
#include "core/utf8.hpp"
#include "sortlist_type.h"
#include "dropdown_func.h"
#include "dropdown_common_type.h"
#include "company_base.h"
#include "core/geometry_func.hpp"
#include "core/random_func.hpp"
#include "core/backup_type.hpp"
#include "genworld.h"
#include "smallmap_gui.h"
#include "dropdown_type.h"
#include "clear_map.h"
#include "zoom_func.h"
#include "graph_gui.h"
#include "querystring_gui.h"
#include "stringfilter_type.h"
#include "hotkeys.h"
#include "core/string_consumer.hpp"
#include "timer/timer.h"
#include "timer/timer_window.h"
#include "peeps/peep.h"
#include "peeps/peep_crewboat.h"
#include "peeps/peep_gui.h"
#include "worldgen/industry_regions.h"
#include "peeps/peep_list_gui.h"

#include "widgets/industry_widget.h"

#include "table/strings.h"

#include <bitset>

#include "safeguards.h"

bool _ignore_industry_restrictions;
static std::bitset<NUM_INDUSTRYTYPES> _displayed_industries; ///< Communication from the industry chain window to the smallmap window about what industries to display.
static std::bitset<NUM_INDUSTRYTYPES> _displayed_industries_in;
static std::bitset<NUM_INDUSTRYTYPES> _displayed_industries_out;

enum IndustryLinkMode {
	ILM_ALL,
	ILM_IN,
	ILM_OUT,
};
static IndustryLinkMode _link_mode = ILM_ALL;

const std::bitset<NUM_INDUSTRYTYPES> &GetIndustryLinkDisplayIndustries()
{
	switch (_link_mode) {
		case ILM_IN:
			return _displayed_industries_in;
		case ILM_OUT:
			return _displayed_industries_out;
		default:
			return _displayed_industries;
	}
}

/** Cargo suffix type (for which window is it requested) */
enum class CargoSuffixType : uint8_t {
	Fund = 0, ///< Fund-industry window
	View = 1, ///< View-industry window
	Directory = 2, ///< Industry-directory window
};

/** Ways of displaying the cargo. */
enum class CargoSuffixDisplay : uint8_t {
	None, ///< Display the cargo without sub-type (cb37 result 401).
	Amount, ///< Display the cargo and amount (if useful), but no sub-type (cb37 result 400 or fail).
	Text, ///< Display the cargo and supplied string (cb37 result 800-BFF).
	AmountAndText, ///< Display the cargo, amount, and string (cb37 result 000-3FF).
};

/** Transfer storage of cargo suffix information. */
struct CargoSuffix {
	CargoSuffixDisplay display; ///< How to display the cargo and text.
	std::string text;           ///< Cargo suffix text.
};

extern void GenerateIndustries();
static void ShowIndustryCargoesWindow(IndustryType id);

/**
 * Gets the string to display after the cargo name (using callback 37)
 * @param cargo the cargo for which the suffix is requested, meaning depends on presence of flag 18 in prop 1A
 * @param cst the cargo suffix type (for which window is it requested). @see CargoSuffixType
 * @param ind the industry (nullptr if in fund window)
 * @param ind_type the industry type
 * @param indspec the industry spec
 * @param suffix is filled with the string to display
 */
static void GetCargoSuffix(uint cargo, CargoSuffixType cst, const Industry *ind, IndustryType ind_type, const IndustrySpec *indspec, CargoSuffix &suffix)
{
	suffix.text.clear();
	suffix.display = CargoSuffixDisplay::Amount;

	if (indspec->callback_mask.Test(IndustryCallbackMask::CargoSuffix)) {
		TileIndex t = (cst != CargoSuffixType::Fund) ? ind->location.tile : INVALID_TILE;
		uint16_t callback = GetIndustryCallback(CBID_INDUSTRY_CARGO_SUFFIX, 0, (to_underlying(cst) << 8) | cargo, const_cast<Industry *>(ind), ind_type, t);
		if (callback == CALLBACK_FAILED) return;

		if (indspec->grf_prop.grffile->grf_version < 8) {
			if (GB(callback, 0, 8) == 0xFF) return;
			if (callback < 0x400) {
				suffix.text = GetGRFStringWithTextStack(indspec->grf_prop.grffile, GRFSTR_MISC_GRF_TEXT + callback, GetRegisterRange(0x100));
				suffix.display = CargoSuffixDisplay::AmountAndText;
				return;
			}
			ErrorUnknownCallbackResult(indspec->grf_prop.grfid, CBID_INDUSTRY_CARGO_SUFFIX, callback);
			return;

		} else { // GRF version 8 or higher.
			switch (callback) {
				case 0x400:
					return;
				case 0x401:
					suffix.display = CargoSuffixDisplay::None;
					return;
				case 0x40E:
					suffix.display = CargoSuffixDisplay::Text;
					suffix.text = GetGRFStringWithTextStack(indspec->grf_prop.grffile, static_cast<GRFStringID>(GetRegister(0x100)), GetRegisterRange(0x101));
					return;
				case 0x40F:
					suffix.display = CargoSuffixDisplay::AmountAndText;
					suffix.text = GetGRFStringWithTextStack(indspec->grf_prop.grffile, static_cast<GRFStringID>(GetRegister(0x100)), GetRegisterRange(0x101));
					return;
				default:
					break;
			}
			if (callback < 0x400) {
				suffix.text = GetGRFStringWithTextStack(indspec->grf_prop.grffile, GRFSTR_MISC_GRF_TEXT + callback, GetRegisterRange(0x100));
				suffix.display = CargoSuffixDisplay::AmountAndText;
				return;
			}
			if (callback >= 0x800 && callback < 0xC00) {
				suffix.text = GetGRFStringWithTextStack(indspec->grf_prop.grffile, GRFSTR_MISC_GRF_TEXT + callback - 0x800, GetRegisterRange(0x100));
				suffix.display = CargoSuffixDisplay::Text;
				return;
			}
			ErrorUnknownCallbackResult(indspec->grf_prop.grfid, CBID_INDUSTRY_CARGO_SUFFIX, callback);
			return;
		}
	}
}

/** Cargo direction for cargo suffixes. */
enum class CargoSuffixDirection : uint8_t {
	Out = 0, ///< Get cargo suffix for output cargoes.
	In = 1, ///< Get cargo suffix for input cargoes.
};

/**
 * Gets all strings to display after the cargoes of industries (using callback 37)
 * @param use_input get suffixes for output cargoes or input cargoes?
 * @param cst the cargo suffix type (for which window is it requested). @see CargoSuffixType
 * @param ind the industry (nullptr if in fund window)
 * @param ind_type the industry type
 * @param indspec the industry spec
 * @param cargoes array with cargotypes. for INVALID_CARGO no suffix will be determined
 * @param suffixes is filled with the suffixes
 */
template <typename TC, typename TS>
static inline void GetAllCargoSuffixes(CargoSuffixDirection use_input, CargoSuffixType cst, const Industry *ind, IndustryType ind_type, const IndustrySpec *indspec, const TC &cargoes, TS &suffixes)
{
	static_assert(std::tuple_size_v<std::remove_reference_t<decltype(cargoes)>> <= std::tuple_size_v<std::remove_reference_t<decltype(suffixes)>>);

	if (indspec->behaviour.Test(IndustryBehaviour::CargoTypesUnlimited)) {
		/* Reworked behaviour with new many-in-many-out scheme */
		for (size_t j = 0; j < std::size(suffixes); j++) {
			if (cargoes[j] != INVALID_CARGO) {
				uint8_t local_id = indspec->grf_prop.grffile->cargo_map[cargoes[j]]; // should we check the value for valid?
				uint cargotype = local_id << 16 | to_underlying(use_input);
				GetCargoSuffix(cargotype, cst, ind, ind_type, indspec, suffixes[j]);
			} else {
				suffixes[j].text.clear();
				suffixes[j].display = CargoSuffixDisplay::None;
			}
		}
	} else {
		/* Compatible behaviour with old 3-in-2-out scheme */
		for (size_t j = 0; j < std::size(suffixes); j++) {
			suffixes[j].text.clear();
			suffixes[j].display = CargoSuffixDisplay::None;
		}
		switch (use_input) {
			case CargoSuffixDirection::Out:
				/* Handle INDUSTRY_ORIGINAL_NUM_OUTPUTS cargoes */
				if (cargoes[0] != INVALID_CARGO) GetCargoSuffix(3, cst, ind, ind_type, indspec, suffixes[0]);
				if (cargoes[1] != INVALID_CARGO) GetCargoSuffix(4, cst, ind, ind_type, indspec, suffixes[1]);
				break;
			case CargoSuffixDirection::In:
				/* Handle INDUSTRY_ORIGINAL_NUM_INPUTS cargoes */
				if (cargoes[0] != INVALID_CARGO) GetCargoSuffix(0, cst, ind, ind_type, indspec, suffixes[0]);
				if (cargoes[1] != INVALID_CARGO) GetCargoSuffix(1, cst, ind, ind_type, indspec, suffixes[1]);
				if (cargoes[2] != INVALID_CARGO) GetCargoSuffix(2, cst, ind, ind_type, indspec, suffixes[2]);
				break;
			default:
				NOT_REACHED();
		}
	}
}

/**
 * Gets the strings to display after the cargo of industries (using callback 37)
 * @param use_input get suffixes for output cargo or input cargo?
 * @param cst the cargo suffix type (for which window is it requested). @see CargoSuffixType
 * @param ind the industry (nullptr if in fund window)
 * @param ind_type the industry type
 * @param indspec the industry spec
 * @param cargo cargotype. for INVALID_CARGO no suffix will be determined
 * @param slot accepts/produced slot number, used for old-style 3-in/2-out industries.
 * @param suffix is filled with the suffix
 */
void GetCargoSuffix(CargoSuffixDirection use_input, CargoSuffixType cst, const Industry *ind, IndustryType ind_type, const IndustrySpec *indspec, CargoType cargo, uint8_t slot, CargoSuffix &suffix)
{
	suffix.text.clear();
	suffix.display = CargoSuffixDisplay::None;
	if (!IsValidCargoType(cargo)) return;
	if (indspec->behaviour.Test(IndustryBehaviour::CargoTypesUnlimited)) {
		uint8_t local_id = indspec->grf_prop.grffile->cargo_map[cargo]; // should we check the value for valid?
		uint cargotype = local_id << 16 | to_underlying(use_input);
		GetCargoSuffix(cargotype, cst, ind, ind_type, indspec, suffix);
	} else if (use_input == CargoSuffixDirection::In) {
		if (slot < INDUSTRY_ORIGINAL_NUM_INPUTS) GetCargoSuffix(slot, cst, ind, ind_type, indspec, suffix);
	} else if (use_input == CargoSuffixDirection::Out) {
		if (slot < INDUSTRY_ORIGINAL_NUM_OUTPUTS) GetCargoSuffix(slot + INDUSTRY_ORIGINAL_NUM_INPUTS, cst, ind, ind_type, indspec, suffix);
	}
}

std::array<IndustryType, NUM_INDUSTRYTYPES> _sorted_industry_types; ///< Industry types sorted by name.

/**
 * Initialize the list of sorted industry types.
 */
void SortIndustryTypes()
{
	std::string industry_spec_names[NUM_INDUSTRYTYPES]{};

	/* Add each industry type to the list. */
	for (IndustryType i = 0; i < NUM_INDUSTRYTYPES; i++) {
		_sorted_industry_types[i] = i;
		industry_spec_names[i] = GetString(GetIndustrySpec(i)->name);
	}

	/* Sort industry types by name. */
	std::sort(_sorted_industry_types.begin(), _sorted_industry_types.end(), [&](const IndustryType &a, const IndustryType &b) {
		int r = StrNaturalCompare(industry_spec_names[a], industry_spec_names[b]); // Sort by name (natural sorting).

		/* If the names are equal, sort by industry type. */
		return (r != 0) ? r < 0 : (a < b);
	});
}

static constexpr std::initializer_list<NWidgetPart> _nested_build_industry_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::DarkGreen),
		NWidget(WWT_CAPTION, Colours::DarkGreen), SetStringTip(STR_FUND_INDUSTRY_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::DarkGreen),
		NWidget(WWT_DEFSIZEBOX, Colours::DarkGreen),
		NWidget(WWT_STICKYBOX, Colours::DarkGreen),
	EndContainer(),
	NWidget(NWID_SELECTION, Colours::DarkGreen, WID_DPI_SCENARIO_EDITOR_PANE),
		NWidget(NWID_VERTICAL),
			NWidget(WWT_TEXTBTN, Colours::DarkGreen, WID_DPI_CREATE_RANDOM_INDUSTRIES_WIDGET), SetMinimalSize(0, 12), SetFill(1, 0), SetResize(1, 0),
					SetStringTip(STR_FUND_INDUSTRY_MANY_RANDOM_INDUSTRIES, STR_FUND_INDUSTRY_MANY_RANDOM_INDUSTRIES_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::DarkGreen, WID_DPI_REMOVE_ALL_INDUSTRIES_WIDGET), SetMinimalSize(0, 12), SetFill(1, 0), SetResize(1, 0),
					SetStringTip(STR_FUND_INDUSTRY_REMOVE_ALL_INDUSTRIES, STR_FUND_INDUSTRY_REMOVE_ALL_INDUSTRIES_TOOLTIP),
		EndContainer(),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_MATRIX, Colours::DarkGreen, WID_DPI_MATRIX_WIDGET), SetMatrixDataTip(1, 0, STR_FUND_INDUSTRY_SELECTION_TOOLTIP), SetFill(1, 0), SetResize(1, 1), SetScrollbar(WID_DPI_SCROLLBAR),
		NWidget(NWID_VSCROLLBAR, Colours::DarkGreen, WID_DPI_SCROLLBAR),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::DarkGreen), SetResize(1, 0),
		NWidget(NWID_VERTICAL),
			NWidget(WWT_EMPTY, Colours::Invalid, WID_DPI_INFOPANEL), SetFill(1, 0), SetResize(1, 0),
			NWidget(WWT_EMPTY, Colours::Invalid, WID_DPI_SIZES), SetFill(1, 0), SetResize(1, 0), SetToolTip(STR_FUND_INDUSTRY_SIZES_TOOLTIP),
		EndContainer(),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_TEXTBTN, Colours::DarkGreen, WID_DPI_DISPLAY_WIDGET), SetFill(1, 0), SetResize(1, 0),
				SetStringTip(STR_INDUSTRY_DISPLAY_CHAIN, STR_INDUSTRY_DISPLAY_CHAIN_TOOLTIP),
		NWidget(WWT_TEXTBTN, Colours::DarkGreen, WID_DPI_FUND_WIDGET), SetFill(1, 0), SetResize(1, 0),
		NWidget(WWT_RESIZEBOX, Colours::DarkGreen),
	EndContainer(),
};

static HotkeyList _build_industry_hotkeys{"buildindustry", {
	Hotkey(WKC_L_BRACKET, "prev_size", to_underlying(SpecialListHotkeys::PreviousItem)),
	Hotkey(WKC_R_BRACKET, "next_size", to_underlying(SpecialListHotkeys::NextItem)),
}};

/** Window definition of the dynamic place industries gui */
static WindowDesc _build_industry_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "build_industry", 170, 212,
	WindowClass::BuildIndustry, WindowClass::None,
	WindowDefaultFlag::Construction,
	_nested_build_industry_widgets,
	&_build_industry_hotkeys
);

/**
 * A picture of what an industry runs on and makes: a slot for each need with a slash between the cargos that fill it, a plus between slots, then an arrow
 * to its products. A slot it stops without is a lowered box, one that only adds a dashed outline (docs/ui/industry-window.md Inputs that replace each other).
 */
class RecipeStrip {
	/** Room around an icon at 100% interface scale, which the frame's bevel grows into. */
	static constexpr int CELL_MARGIN = 2;
	/* Sizes beside an icon #ICON_HEIGHT tall. They scale with the icon, which keeps one size over a range of interface scales. */
	static constexpr int ICON_HEIGHT = 18;
	static constexpr int PIECE_GAP = 6;
	static constexpr int SLASH_WIDTH = 10;
	static constexpr int PLUS_SIZE = 10;
	static constexpr int ARROW_WIDTH = 17;
	static constexpr int ARROW_HEAD = 6;
	static constexpr int STROKE = 2;
	static constexpr int DASH = 3;
	static constexpr int DASH_PERIOD = 5;

	enum class PieceKind : uint8_t { Slot, Plus, Arrow, Products };

	struct Piece {
		PieceKind kind;
		int x;
		int width;
		PeepInputNeed need = PeepInputNeed::Needed;
		std::vector<CargoType> cargos{};
	};

	std::vector<Piece> pieces{};
	ZoomLevel icon_zoom = ZoomLevel::Normal;
	int icon_height = ICON_HEIGHT;
	Dimension cell{};

	/** The size of the icons in the rows under the strip, but never their smallest, which is too coarse to tell inputs apart by picture alone. */
	static ZoomLevel IconZoom() { return std::min(GetCargoIconRowZoom(), ZoomLevel::Normal); }

	int Scaled(int size) const { return std::max(1, RoundDivSU(size * this->icon_height, ICON_HEIGHT)); }

	int Width() const { return this->pieces.empty() ? 0 : this->pieces.back().x + this->pieces.back().width; }

	void Add(Piece piece)
	{
		piece.x = this->pieces.empty() ? 0 : this->Width() + this->Scaled(PIECE_GAP);
		this->pieces.push_back(std::move(piece));
	}

	Rect PieceRect(const Rect &r, const Piece &piece) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		return r.Indent(piece.x, rtl).WithWidth(piece.width, rtl).WithHeight(this->cell.height);
	}

	void DrawDashes(const Rect &line, bool across) const
	{
		const int dash = this->Scaled(DASH);
		const int room = (across ? line.Width() : line.Height()) - dash;
		const int steps = std::max(1, RoundDivSU(room, this->Scaled(DASH_PERIOD)));
		for (int step = 0; step <= steps; step++) {
			const Rect rest = across ? line.Indent(room * step / steps, false) : line.Shrink(0, room * step / steps, 0, 0);
			GfxFillRect(across ? rest.WithWidth(dash, false) : rest.WithHeight(dash), PC_BLACK);
		}
	}

	void DrawDashedFrame(const Rect &r) const
	{
		const RectPadding &bevel = WidgetDimensions::scaled.bevel;
		DrawDashes(r.WithHeight(bevel.top), true);
		DrawDashes(r.WithHeight(bevel.bottom, true), true);
		DrawDashes(r.WithWidth(bevel.left, false), false);
		DrawDashes(r.WithWidth(bevel.right, true), false);
	}

	void DrawPlus(const Rect &r) const
	{
		const int stroke = this->Scaled(STROKE);
		const Rect square = r.WithHeight(r.Width()).Translate(0, (r.Height() - r.Width()) / 2);
		const int inset = (r.Width() - stroke) / 2;
		GfxFillRect(square.Indent(inset, false).WithWidth(stroke, false), PC_BLACK);
		GfxFillRect(square.Shrink(0, inset, 0, 0).WithHeight(stroke), PC_BLACK);
	}

	void DrawArrow(const Rect &r) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		const int stroke = this->Scaled(STROKE);
		const int head = this->Scaled(ARROW_HEAD);
		const int shaft_top = CentreBounds(r.top, r.bottom, stroke);
		GfxFillRect(r.Indent(head, !rtl).WithHeight(stroke).Translate(0, shaft_top - r.top), PC_BLACK);
		for (int step = 0; step < head; step++) {
			const Rect column = r.Indent(step, !rtl).WithWidth(1, !rtl);
			GfxFillRect(column.left, shaft_top - step, column.right, shaft_top + stroke - 1 + step, PC_BLACK);
		}
	}

	void DrawCargos(const Rect &r, const Piece &piece) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		const int slash_width = piece.kind == PieceKind::Slot ? this->Scaled(SLASH_WIDTH) : 0;
		Rect rest = r;
		for (size_t place = 0; place < piece.cargos.size(); place++) {
			if (place > 0 && slash_width > 0) {
				DrawSlash(rest.WithWidth(slash_width, rtl), this->cell.height * 2 / 3, this->Scaled(STROKE));
				rest = rest.Indent(slash_width, rtl);
			}
			const SpriteID icon = CargoSpec::Get(piece.cargos[place])->GetCargoIcon();
			const Dimension size = GetSpriteSize(icon, nullptr, this->icon_zoom);
			const Rect room = rest.WithWidth(this->cell.width, rtl);
			DrawSprite(icon, PAL_NONE, CentreBounds(room.left, room.right, size.width), CentreBounds(room.top, room.bottom, size.height), nullptr, this->icon_zoom);
			rest = rest.Indent(this->cell.width, rtl);
		}
	}

	static EncodedString SlotTooltip(const Piece &piece)
	{
		CargoTypes cargos{};
		for (const CargoType cargo : piece.cargos) cargos.Set(cargo);
		if (piece.kind == PieceKind::Products) return GetEncodedString(STR_INDUSTRY_RECIPE_TOOLTIP_MAKES, cargos);
		const bool choice = piece.cargos.size() > 1;
		switch (piece.need) {
			case PeepInputNeed::Needed: return GetEncodedString(choice ? STR_INDUSTRY_RECIPE_TOOLTIP_NEEDS_ANY : STR_INDUSTRY_RECIPE_TOOLTIP_NEEDS, cargos);
			case PeepInputNeed::Extra: return GetEncodedString(choice ? STR_INDUSTRY_RECIPE_TOOLTIP_EXTRA_ANY : STR_INDUSTRY_RECIPE_TOOLTIP_EXTRA, cargos);
			case PeepInputNeed::Shelf: return GetEncodedString(choice ? STR_INDUSTRY_RECIPE_TOOLTIP_TAKES_ANY : STR_INDUSTRY_RECIPE_TOOLTIP_TAKES, cargos);
			case PeepInputNeed::PickedShelf: return GetEncodedString(choice ? STR_INDUSTRY_RECIPE_TOOLTIP_TAKES_PICKED : STR_INDUSTRY_RECIPE_TOOLTIP_TAKES, cargos);
			default: NOT_REACHED();
		}
	}

public:
	RecipeStrip() = default;

	RecipeStrip(std::span<const PeepInputSlot> slots, std::vector<CargoType> &&products) : icon_zoom(IconZoom())
	{
		const Dimension icon = GetLargestCargoIconSize(this->icon_zoom);
		this->icon_height = static_cast<int>(icon.height);
		const uint margins = 2 * ScaleGUITrad(CELL_MARGIN);
		this->cell = {icon.width + margins, icon.height + margins};
		const int cell_width = static_cast<int>(this->cell.width);
		for (const PeepInputSlot &slot : slots) {
			if (!this->pieces.empty()) this->Add({PieceKind::Plus, 0, this->Scaled(PLUS_SIZE)});
			const int cargos = static_cast<int>(slot.cargos.size());
			this->Add({PieceKind::Slot, 0, cargos * cell_width + (cargos - 1) * this->Scaled(SLASH_WIDTH), slot.need, slot.cargos});
		}
		if (products.empty()) return;
		this->Add({PieceKind::Arrow, 0, this->Scaled(ARROW_WIDTH)});
		this->Add({PieceKind::Products, 0, static_cast<int>(products.size()) * cell_width, PeepInputNeed::Needed, std::move(products)});
	}

	/** The strip of any industry of @p type, for a window with no industry yet. */
	static RecipeStrip OfType(IndustryType type)
	{
		const IndustrySpec *spec = GetIndustrySpec(type);
		std::vector<CargoType> products;
		std::ranges::copy_if(spec->produced_cargo, std::back_inserter(products), IsValidCargoType);
		return {PeepInputSlots(type, spec->accepts_cargo), std::move(products)};
	}

	/** A slash of @p height centred in @p r, one pixel across for each two up. */
	static void DrawSlash(const Rect &r, int height, int stroke)
	{
		const int left = CentreBounds(r.left, r.right, height / 2);
		const int top = CentreBounds(r.top, r.bottom, height);
		GfxDrawLine(left, top + height - 1, left + height / 2 - 1, top, PC_BLACK, stroke);
	}

	/** Room the strip takes, nothing for an industry that takes and makes nothing. */
	Dimension Size() const { return this->pieces.empty() ? Dimension{} : Dimension{static_cast<uint>(this->Width()), this->cell.height}; }

	/** Draw the strip at the top of @p r, its slots in the window's @p colour. */
	void Draw(const Rect &r, Colours colour) const
	{
		for (const Piece &piece : this->pieces) {
			const Rect room = this->PieceRect(r, piece);
			switch (piece.kind) {
				case PieceKind::Plus: DrawPlus(room); break;
				case PieceKind::Arrow: DrawArrow(room); break;
				case PieceKind::Products: this->DrawCargos(room, piece); break;
				case PieceKind::Slot:
					if (piece.need == PeepInputNeed::Extra) {
						DrawDashedFrame(room);
					} else {
						DrawFrameRect(room, colour, FrameFlag::Lowered);
					}
					this->DrawCargos(room, piece);
					break;
			}
		}
	}

	/** What the slot or products at @p pt are, for a strip drawn at the top of @p r, or nothing between them. */
	std::optional<EncodedString> Tooltip(const Rect &r, Point pt) const
	{
		for (const Piece &piece : this->pieces) {
			if (!piece.cargos.empty() && this->PieceRect(r, piece).Contains(pt)) return SlotTooltip(piece);
		}
		return std::nullopt;
	}
};

/** Whether the funding window lists @p type: the editor has every type that can stand, a game its raw ones only when the setting lets players found them. */
static bool IsListedForFunding(IndustryType type)
{
	const IndustrySpec *spec = GetIndustrySpec(type);
	if (!spec->enabled || spec->layouts.empty()) return false;
	return _game_mode == GameMode::Editor || !spec->IsRawIndustry() || _settings_game.construction.raw_industry_construction != 0;
}

/** Build (fund or prospect) a new industry, */
class BuildIndustryWindow : public Window {
	IndustryType selected_type = IT_INVALID; ///< industry corresponding to the above index
	std::vector<IndustryType> list{}; ///< List of industries.
	bool enabled = false; ///< Availability state of the selected industry.
	Scrollbar *vscroll = nullptr;
	Dimension legend{}; ///< Dimension of the legend 'blob'.
	GUIBadgeClasses badge_classes{};

	/** What the sizes table says of a size. */
	enum class SizeColumn : uint8_t { Name, Site, Day, Jobs, Cost, End };
	using SizeRow = std::array<std::string, to_underlying(SizeColumn::End)>;

	int size_step = 0; ///< The picked size as steps up from the one its type takes in play, kept from type to type.
	uint shape = 0; ///< The picked look of a type with one size.
	uint32_t seed = 0; ///< The random bits of the industry the next click builds, which its ghost shows.
	std::array<uint, to_underlying(SizeColumn::End)> size_columns{}; ///< The width of each column of the sizes table.
	uint size_rows = 0; ///< The most sizes a type in the list has.

	/** The largest allowed minimum-width of the window, given in line heights */
	static const int MAX_MINWIDTH_LINEHEIGHTS = 20;

	void UpdateAvailability()
	{
		this->enabled = this->selected_type != IT_INVALID && (_game_mode == GameMode::Editor || GetIndustryProbabilityCallback(this->selected_type, IndustryAvailabilityCallType::UserCreation, 1) > 0);
	}

	void SetupArrays()
	{
		this->list.clear();
		std::ranges::copy_if(_sorted_industry_types, std::back_inserter(this->list), IsListedForFunding);

		/* The first type is selected when a setting or a set reload takes the selected one away. */
		if (std::ranges::find(this->list, this->selected_type) == this->list.end()) this->selected_type = this->list.empty() ? IT_INVALID : this->list[0];

		this->UpdateAvailability();
		this->DropUselessTool();
		this->SetButtons();

		this->vscroll->SetCount(this->list.size());
	}

	/** Where the recipe strip goes in the info panel @p panel. */
	static Rect RecipeRect(const Rect &panel)
	{
		return panel.Shrink(WidgetDimensions::scaled.framerect);
	}

	/** Whether founding @p type leaves the place to a prospector. */
	static bool IsProspected(IndustryType type)
	{
		return _game_mode != GameMode::Editor && _settings_game.construction.raw_industry_construction == 2 && GetIndustrySpec(type)->IsRawIndustry();
	}

	/** The layout a click founds of the selected type. */
	size_t PickedLayout() const
	{
		const std::vector<size_t> offered = IndustryLayoutsOffered(this->selected_type);
		if (!IsSizedIndustryType(this->selected_type)) return offered[this->shape % offered.size()];
		const int in_play = static_cast<int>(IndustrySiteInPlay(this->selected_type).value_or(0));
		return static_cast<size_t>(Clamp(in_play + this->size_step, static_cast<int>(offered.front()), static_cast<int>(offered.back())));
	}

	/** The layouts the sizes table has a row for when @p type is selected. */
	std::vector<size_t> SizeRowsOf(IndustryType type) const
	{
		if (!IsSizedIndustryType(type)) return {type == this->selected_type ? this->PickedLayout() : 0};
		if (IsProspected(type)) return {*IndustrySiteInPlay(type)};
		return IndustryLayoutsOffered(type);
	}

	static SizeRow SizeRowOf(IndustryType type, size_t layout)
	{
		const PeepSiteFigures figures = PeepSiteFiguresOf(type, layout);
		const Dimension site = IndustryLayoutSize(GetIndustrySpec(type)->layouts[layout]);
		const bool sized = IsSizedIndustryType(type);
		return {
			GetString(sized ? IndustrySizeString(type, layout) : STR_FUND_INDUSTRY_ONE_SIZE),
			!sized && IsProspected(type) ? std::string{} : GetString(STR_FUND_INDUSTRY_SITE, site.width, site.height),
			figures.day_tenths == 0 ? std::string{} : GetWeightTenthsString(figures.day_tenths, true),
			GetString(STR_JUST_COMMA, figures.jobs),
			_game_mode == GameMode::Editor ? std::string{} : GetString(STR_JUST_CURRENCY_LONG, IndustryFundingCost(type, layout)),
		};
	}

	static SizeRow SizeTitles()
	{
		return {
			GetString(STR_FUND_INDUSTRY_COLUMN_SIZE), GetString(STR_FUND_INDUSTRY_COLUMN_SITE), GetString(STR_FUND_INDUSTRY_COLUMN_DAY), GetString(STR_FUND_INDUSTRY_COLUMN_JOBS),
			_game_mode == GameMode::Editor ? std::string{} : GetString(STR_FUND_INDUSTRY_COLUMN_COST),
		};
	}

	static uint SizeRowHeight()
	{
		return GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.framerect.Vertical();
	}

	/** Draws a line of the sizes table in @p r: names at the start, figures to the end of their column and the cost to the end of the line. */
	void DrawSizeRow(const Rect &r, const SizeRow &row, TextColour name, TextColour figure) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		Rect rest = r.Shrink(WidgetDimensions::scaled.framerect);
		for (size_t column = 0; column < row.size(); column++) {
			const bool first = column == to_underlying(SizeColumn::Name);
			const bool last = column == to_underlying(SizeColumn::Cost);
			DrawString(last ? rest : rest.WithWidth(this->size_columns[column], rtl), row[column], first ? name : figure, first ? AlignmentH::Start : AlignmentH::End);
			if (!last) rest = rest.Indent(this->size_columns[column] + WidgetDimensions::scaled.hsep_wide, rtl);
		}
	}

	void DrawSizes(const Rect &r) const
	{
		if (this->selected_type == IT_INVALID) return;
		Rect line = r.WithHeight(SizeRowHeight());
		this->DrawSizeRow(line, SizeTitles(), TextColour::Black, TextColour::Black);
		const size_t picked = this->PickedLayout();
		const std::vector<size_t> layouts = this->SizeRowsOf(this->selected_type);
		for (const size_t layout : layouts) {
			line = line.Translate(0, line.Height());
			const bool is_picked = layout == picked || layouts.size() == 1;
			if (is_picked) DrawFrameRect(line, Colours::DarkGreen, FrameFlag::Lowered);
			this->DrawSizeRow(line, SizeRowOf(this->selected_type, layout), is_picked ? TextColour::White : TextColour::Orange, is_picked ? TextColour::White : TextColour::Yellow);
		}
	}

	/** Picks the size on the row of the sizes table at @p y. */
	void ClickSize(int y)
	{
		if (this->selected_type == IT_INVALID || !IsSizedIndustryType(this->selected_type)) return;
		const int row = (y - this->GetWidget<NWidgetBase>(WID_DPI_SIZES)->pos_y) / static_cast<int>(SizeRowHeight()) - 1;
		const std::vector<size_t> layouts = this->SizeRowsOf(this->selected_type);
		if (row < 0 || row >= static_cast<int>(layouts.size())) return;
		SndClickBeep();
		this->PickSize(layouts[row]);
	}

	void PickSize(size_t layout)
	{
		this->size_step = static_cast<int>(layout) - static_cast<int>(IndustrySiteInPlay(this->selected_type).value_or(0));
		this->SetWidgetDirty(WID_DPI_SIZES);
	}

	/** Whether the pointer holds the funding tool. */
	bool IsPlacing() const
	{
		return _thd.GetCallbackWnd() == this;
	}

	/** Puts the funding tool away when no click can found the selected type. */
	void DropUselessTool()
	{
		if (!this->IsPlacing()) return;
		if (this->selected_type != IT_INVALID && this->enabled && !IsProspected(this->selected_type)) return;
		ResetObjectToPlace();
	}

	/** The industry a click at @p tile founds. */
	IndustryHover HoverAt(TileIndex tile) const
	{
		const size_t layout = this->PickedLayout();
		return {IndustryOriginAt(tile, this->selected_type, layout), this->selected_type, static_cast<uint32_t>(layout), this->seed};
	}

	/** Gives the next industry its looks and has its ghost look at the land afresh. */
	void ReadyNextIndustry()
	{
		this->seed = InteractiveRandom();
		worldgen::DropKeptIndustryRegions();
	}

	/** Update status of the fund and display-chain widgets. */
	void SetButtons()
	{
		this->SetWidgetDisabledState(WID_DPI_FUND_WIDGET, this->selected_type != IT_INVALID && !this->enabled);
		this->SetWidgetDisabledState(WID_DPI_DISPLAY_WIDGET, this->selected_type == IT_INVALID && this->enabled);
	}

	/**
	 * Build a string of cargo names with suffixes attached.
	 * This is distinct from the CARGO_LIST string formatting code in two ways:
	 *  - This cargo list uses the order defined by the industry, rather than alphabetic.
	 *  - NewGRF-supplied suffix strings can be attached to each cargo.
	 *
	 * @param cargolist    Array of CargoType to display
	 * @param cargo_suffix Array of suffixes to attach to each cargo
	 * @param prefixstr    String to use for the first item
	 * @return A formatted raw string
	 */
	std::string MakeCargoListString(const std::span<const CargoType> cargolist, const std::span<const CargoSuffix> cargo_suffix, StringID prefixstr) const
	{
		assert(cargolist.size() == cargo_suffix.size());

		format_buffer cargostring;
		std::string_view list_separator = GetListSeparator();

		for (size_t j = 0; j < cargolist.size(); j++) {
			if (!IsValidCargoType(cargolist[j])) continue;
			if (!cargostring.empty()) cargostring.append(list_separator);
			AppendStringInPlace(cargostring, STR_INDUSTRY_VIEW_CARGO_LIST_EXTENSION, CargoSpec::Get(cargolist[j])->name, cargo_suffix[j].text);
		}

		if (cargostring.empty()) AppendStringInPlace(cargostring, STR_JUST_NOTHING);
		return GetString(prefixstr, cargostring);
	}

public:
	BuildIndustryWindow() : Window(_build_industry_desc)
	{
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_DPI_SCROLLBAR);
		/* Show scenario editor tools in editor. */
		if (_game_mode != GameMode::Editor) {
			this->GetWidget<NWidgetStacked>(WID_DPI_SCENARIO_EDITOR_PANE)->SetDisplayedPlane(SZSP_HORIZONTAL);
		}
		this->FinishInitNested(0);
	}

	void OnInit() override
	{
		this->badge_classes = GUIBadgeClasses{GrfSpecFeature::Industries};

		/* Width of the legend blob -- slightly larger than the smallmap legend blob. */
		this->legend.height = GetCharacterHeight(FontSize::Small);
		this->legend.width = this->legend.height * 9 / 6;

		this->SetupArrays();
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_DPI_MATRIX_WIDGET: {
				Dimension count = GetStringBoundingBox(GetString(STR_JUST_COMMA, GetParamMaxDigits(4)), FontSize::Small);
				Dimension d{};
				for (const auto &indtype : this->list) {
					d = maxdim(d, GetStringBoundingBox(GetIndustrySpec(indtype)->name));
				}
				fill.height = resize.height = std::max<uint>({this->legend.height, d.height, count.height}) + padding.height;
				d.width += this->badge_classes.GetTotalColumnsWidth() + this->legend.width + WidgetDimensions::scaled.hsep_wide + WidgetDimensions::scaled.hsep_normal + count.width + padding.width;
				d.height = 5 * resize.height;
				size = maxdim(size, d);
				break;
			}

			case WID_DPI_INFOPANEL: {
				int height = 2;
				uint extra_lines_req = 0;
				uint extra_lines_prd = 0;
				uint extra_lines_newgrf = 0;
				uint max_minwidth = GetCharacterHeight(FontSize::Normal) * MAX_MINWIDTH_LINEHEIGHTS;
				Dimension d = {0, 0};
				uint recipe_height = 0;
				for (const auto &indtype : this->list) {
					const Dimension recipe = RecipeStrip::OfType(indtype).Size();
					recipe_height = std::max(recipe_height, recipe.height);
					d.width = std::max(d.width, recipe.width);
					const IndustrySpec *indsp = GetIndustrySpec(indtype);
					std::array<CargoSuffix, std::tuple_size_v<decltype(indsp->accepts_cargo)>> cargo_suffix{};

					/* Measure the accepted cargoes, if any. */
					GetAllCargoSuffixes(CargoSuffixDirection::In, CargoSuffixType::Fund, nullptr, indtype, indsp, indsp->accepts_cargo, cargo_suffix);
					std::string cargostring = this->MakeCargoListString(indsp->accepts_cargo, cargo_suffix, STR_INDUSTRY_VIEW_REQUIRES_N_CARGO);
					Dimension strdim = GetStringBoundingBox(cargostring);
					if (strdim.width > max_minwidth) {
						extra_lines_req = std::max(extra_lines_req, strdim.width / max_minwidth + 1);
						strdim.width = max_minwidth;
					}
					d = maxdim(d, strdim);

					/* Measure the produced cargoes, if any. */
					GetAllCargoSuffixes(CargoSuffixDirection::Out, CargoSuffixType::Fund, nullptr, indtype, indsp, indsp->produced_cargo, cargo_suffix);
					cargostring = this->MakeCargoListString(indsp->produced_cargo, cargo_suffix, STR_INDUSTRY_VIEW_PRODUCES_N_CARGO);
					strdim = GetStringBoundingBox(cargostring);
					if (strdim.width > max_minwidth) {
						extra_lines_prd = std::max(extra_lines_prd, strdim.width / max_minwidth + 1);
						strdim.width = max_minwidth;
					}
					d = maxdim(d, strdim);

					if (indsp->grf_prop.HasGrfFile()) {
						/* Reserve a few extra lines for text from an industry NewGRF. */
						extra_lines_newgrf = 4;
					}
				}

				/* Set it to something more sane :) */
				height += extra_lines_prd + extra_lines_req + extra_lines_newgrf;
				size.height = height * GetCharacterHeight(FontSize::Normal) + recipe_height + WidgetDimensions::scaled.vsep_normal + WidgetDimensions::scaled.framerect.Vertical();
				size.width = d.width + WidgetDimensions::scaled.framerect.Horizontal();
				break;
			}

			case WID_DPI_SIZES: {
				this->size_columns.fill(0);
				this->size_rows = 1;
				const auto measure = [this](const SizeRow &row) {
					for (size_t column = 0; column < row.size(); column++) this->size_columns[column] = std::max(this->size_columns[column], GetStringBoundingBox(row[column]).width);
				};
				measure(SizeTitles());
				for (const IndustryType type : this->list) {
					const std::vector<size_t> layouts = IndustryLayoutsOffered(type);
					for (const size_t layout : layouts) measure(SizeRowOf(type, layout));
					if (IsSizedIndustryType(type)) this->size_rows = std::max<uint>(this->size_rows, static_cast<uint>(layouts.size()));
				}
				const uint gaps = static_cast<uint>(this->size_columns.size() - 1) * WidgetDimensions::scaled.hsep_wide;
				size.width = std::accumulate(this->size_columns.begin(), this->size_columns.end(), gaps) + WidgetDimensions::scaled.framerect.Horizontal();
				size.height = (this->size_rows + 1) * SizeRowHeight();
				break;
			}

			case WID_DPI_FUND_WIDGET: {
				Dimension d = GetStringBoundingBox(STR_FUND_INDUSTRY_BUILD_NEW_INDUSTRY);
				d = maxdim(d, GetStringBoundingBox(STR_FUND_INDUSTRY_PROSPECT_NEW_INDUSTRY));
				d = maxdim(d, GetStringBoundingBox(STR_FUND_INDUSTRY_FUND_NEW_INDUSTRY));
				d.width += padding.width;
				d.height += padding.height;
				size = maxdim(size, d);
				break;
			}
		}
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		switch (widget) {
			case WID_DPI_FUND_WIDGET:
				/* Raw industries might be prospected. Show this fact by changing the string
				 * In Editor, you just build, while ingame, or you fund or you prospect */
				if (_game_mode == GameMode::Editor) {
					/* We've chosen many random industries but no industries have been specified */
					return GetString(STR_FUND_INDUSTRY_BUILD_NEW_INDUSTRY);
				}
				if (this->selected_type != IT_INVALID) {
					const IndustrySpec *indsp = GetIndustrySpec(this->selected_type);
					return GetString((_settings_game.construction.raw_industry_construction == 2 && indsp->IsRawIndustry()) ? STR_FUND_INDUSTRY_PROSPECT_NEW_INDUSTRY : STR_FUND_INDUSTRY_FUND_NEW_INDUSTRY);
				}
				return GetString(STR_FUND_INDUSTRY_FUND_NEW_INDUSTRY);

			default:
				return this->Window::GetWidgetString(widget, stringid);
		}
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		switch (widget) {
			case WID_DPI_MATRIX_WIDGET: {
				bool rtl = _current_text_dir == TD_RTL;
				Rect text = r.WithHeight(this->resize.step_height).Shrink(WidgetDimensions::scaled.matrix);
				Rect icon = text.WithWidth(this->legend.width, rtl);
				text = text.Indent(this->legend.width + WidgetDimensions::scaled.hsep_wide, rtl);

				/* Vertical offset for legend icon. */
				icon.top    = r.top + (this->resize.step_height - this->legend.height + 1) / 2;
				icon.bottom = icon.top + this->legend.height - 1;

				auto badge_column_widths = badge_classes.GetColumnWidths();

				auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->list);
				for (auto it = first; it != last; ++it) {
					IndustryType type = *it;
					bool selected = this->selected_type == type;
					const IndustrySpec *indsp = GetIndustrySpec(type);

					Rect tr = text;
					if (badge_column_widths.size() >= 1 && badge_column_widths[0] > 0) {
						DrawBadgeColumn(tr.WithWidth(badge_column_widths[0], rtl), 0, this->badge_classes, indsp->badges, GrfSpecFeature::Industries, std::nullopt, PAL_NONE);
						tr = tr.Indent(badge_column_widths[0], rtl);
					}
					if (badge_column_widths.size() >= 2 && badge_column_widths[1] > 0) {
						DrawBadgeColumn(tr.WithWidth(badge_column_widths[1], !rtl), 0, this->badge_classes, indsp->badges, GrfSpecFeature::Industries, std::nullopt, PAL_NONE);
						tr = tr.Indent(badge_column_widths[1], !rtl);
					}

					/* Draw the name of the industry in white is selected, otherwise, in orange */
					DrawString(tr, indsp->name, selected ? TextColour::White : TextColour::Orange);
					GfxFillRect(icon, selected ? PC_WHITE : PC_BLACK);
					GfxFillRect(icon.Shrink(WidgetDimensions::scaled.bevel), indsp->map_colour);
					DrawString(tr, GetString(STR_JUST_COMMA, Industry::GetIndustryTypeCount(type)), TextColour::Black, AlignmentH::End, false, FontSize::Small);

					text = text.Translate(0, this->resize.step_height);
					icon = icon.Translate(0, this->resize.step_height);
				}
				break;
			}

			case WID_DPI_INFOPANEL: {
				Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);

				if (this->selected_type == IT_INVALID) {
					DrawStringMultiLine(ir, STR_FUND_INDUSTRY_MANY_RANDOM_INDUSTRIES_TOOLTIP);
					break;
				}

				const IndustrySpec *indsp = GetIndustrySpec(this->selected_type);

				const RecipeStrip recipe = RecipeStrip::OfType(this->selected_type);
				if (const Dimension recipe_size = recipe.Size(); recipe_size.height > 0) {
					const Rect recipe_rect = RecipeRect(r);
					recipe.Draw(recipe_rect, Colours::DarkGreen);
					ir.top = recipe_rect.top + recipe_size.height + WidgetDimensions::scaled.vsep_normal;
				}

				std::array<CargoSuffix, std::tuple_size_v<decltype(indsp->accepts_cargo)>> cargo_suffix{};

				/* Draw the accepted cargoes, if any. Otherwise, will print "Nothing". */
				GetAllCargoSuffixes(CargoSuffixDirection::In, CargoSuffixType::Fund, nullptr, this->selected_type, indsp, indsp->accepts_cargo, cargo_suffix);
				std::string cargostring = this->MakeCargoListString(indsp->accepts_cargo, cargo_suffix, STR_INDUSTRY_VIEW_REQUIRES_N_CARGO);
				ir.top = DrawStringMultiLine(ir, cargostring);

				/* Draw the produced cargoes, if any. Otherwise, will print "Nothing". */
				GetAllCargoSuffixes(CargoSuffixDirection::Out, CargoSuffixType::Fund, nullptr, this->selected_type, indsp, indsp->produced_cargo, cargo_suffix);
				cargostring = this->MakeCargoListString(indsp->produced_cargo, cargo_suffix, STR_INDUSTRY_VIEW_PRODUCES_N_CARGO);
				ir.top = DrawStringMultiLine(ir, cargostring);

				ir.top = DrawBadgeNameList(ir, indsp->badges, GrfSpecFeature::Industries);

				/* Get the additional purchase info text, if it has not already been queried. */
				if (indsp->callback_mask.Test(IndustryCallbackMask::FundMoreText)) {
					uint16_t callback_res = GetIndustryCallback(CBID_INDUSTRY_FUND_MORE_TEXT, 0, 0, nullptr, this->selected_type, INVALID_TILE);
					if (callback_res != CALLBACK_FAILED && callback_res != 0x400) {
						std::string str;
						if (callback_res == 0x40F) {
							str = GetGRFStringWithTextStack(indsp->grf_prop.grffile, static_cast<GRFStringID>(GetRegister(0x100)), GetRegisterRange(0x101));
						} else if (callback_res > 0x400) {
							ErrorUnknownCallbackResult(indsp->grf_prop.grfid, CBID_INDUSTRY_FUND_MORE_TEXT, callback_res);
						} else {
							str = GetGRFStringWithTextStack(indsp->grf_prop.grffile, GRFSTR_MISC_GRF_TEXT + callback_res, GetRegisterRange(0x100));
						}
						if (!str.empty()) {
							DrawStringMultiLine(ir, str, TextColour::Yellow);
						}
					}
				}
				break;
			}

			case WID_DPI_SIZES:
				this->DrawSizes(r);
				break;
		}
	}

	bool OnTooltip(Point pt, WidgetID widget, TooltipCloseCondition close_cond) override
	{
		if (widget != WID_DPI_INFOPANEL || this->selected_type == IT_INVALID) return false;
		const Rect recipe_rect = RecipeRect(this->GetWidget<NWidgetBase>(WID_DPI_INFOPANEL)->GetCurrentRect());
		std::optional<EncodedString> tooltip = RecipeStrip::OfType(this->selected_type).Tooltip(recipe_rect, pt);
		if (!tooltip.has_value()) return false;
		GuiShowTooltips(this, std::move(*tooltip), close_cond);
		return true;
	}

	static void AskManyRandomIndustriesCallback(Window *, bool confirmed)
	{
		if (!confirmed) return;

		if (Town::GetNumItems() == 0) {
			ShowErrorMessage(GetEncodedString(STR_ERROR_CAN_T_GENERATE_INDUSTRIES), GetEncodedString(STR_ERROR_MUST_FOUND_TOWN_FIRST), WarningLevel::Info);
		} else {
			CountLandTiles();
			AutoRestoreBackup old_generating_world(_generating_world, true);
			BasePersistentStorageArray::SwitchMode(PSM_ENTER_GAMELOOP);
			GenerateIndustries();
			BasePersistentStorageArray::SwitchMode(PSM_LEAVE_GAMELOOP);
		}
	}

	static void AskRemoveAllIndustriesCallback(Window *, bool confirmed)
	{
		if (!confirmed) return;

		for (Industry *industry : Industry::Iterate()) delete industry;

		/* Clear farmland. */
		for (TileIndex tile(0); tile < Map::Size(); ++tile) {
			if (IsTileType(tile, TileType::Fields)) {
				MakeClear(tile, ClearGround::Grass, 3);
			}
		}

		MarkWholeScreenDirty();
	}

	void OnClick(Point pt, WidgetID widget, int click_count) override
	{
		switch (widget) {
			case WID_DPI_CREATE_RANDOM_INDUSTRIES_WIDGET: {
				assert(_game_mode == GameMode::Editor);
				this->HandleButtonClick(WID_DPI_CREATE_RANDOM_INDUSTRIES_WIDGET);
				ShowQuery(
					GetEncodedString(STR_FUND_INDUSTRY_MANY_RANDOM_INDUSTRIES_CAPTION),
					GetEncodedString(STR_FUND_INDUSTRY_MANY_RANDOM_INDUSTRIES_QUERY),
					nullptr, AskManyRandomIndustriesCallback);
				break;
			}

			case WID_DPI_REMOVE_ALL_INDUSTRIES_WIDGET: {
				assert(_game_mode == GameMode::Editor);
				this->HandleButtonClick(WID_DPI_REMOVE_ALL_INDUSTRIES_WIDGET);
				ShowQuery(
					GetEncodedString(STR_FUND_INDUSTRY_REMOVE_ALL_INDUSTRIES_CAPTION),
					GetEncodedString(STR_FUND_INDUSTRY_REMOVE_ALL_INDUSTRIES_QUERY),
					nullptr, AskRemoveAllIndustriesCallback);
				break;
			}

			case WID_DPI_MATRIX_WIDGET: {
				auto it = this->vscroll->GetScrolledItemFromWidget(this->list, pt.y, this, WID_DPI_MATRIX_WIDGET);
				if (it != this->list.end()) { // Is it within the boundaries of available data?
					this->SelectIndustryType(*it);
					if (this->enabled && click_count > 1) this->OnClick(pt, WID_DPI_FUND_WIDGET, 1);
				}
				break;
			}

			case WID_DPI_SIZES:
				this->ClickSize(pt.y);
				break;

			case WID_DPI_DISPLAY_WIDGET:
				if (this->selected_type != IT_INVALID) ShowIndustryCargoesWindow(this->selected_type);
				break;

			case WID_DPI_FUND_WIDGET: {
				if (this->selected_type != IT_INVALID) {
					if (IsProspected(this->selected_type)) {
						Command<Commands::BuildIndustry>::Post(STR_ERROR_CAN_T_CONSTRUCT_THIS_INDUSTRY, TileIndex{}, this->selected_type, ANY_INDUSTRY_LAYOUT, false, InteractiveRandom());
						this->HandleButtonClick(WID_DPI_FUND_WIDGET);
					} else if (HandlePlacePushButton(this, WID_DPI_FUND_WIDGET, SPR_CURSOR_INDUSTRY, HT_RECT)) {
						this->ReadyNextIndustry();
					}
				}
				break;
			}
		}
	}

	void ScrollToSelected()
	{
		auto iter = std::find(this->list.begin(), this->list.end(), this->selected_type);
		if (iter != this->list.end()) {
			this->vscroll->ScrollTowards(iter - this->list.begin());
		}
	}

	void SelectIndustryType(IndustryType type)
	{
		if (type != this->selected_type) this->shape = InteractiveRandomRange(static_cast<uint32_t>(GetIndustrySpec(type)->layouts.size()));
		this->selected_type = type;
		this->UpdateAvailability();

		this->SetDirty();
		this->DropUselessTool();
		this->SetButtons();
	}

	void OnResize() override
	{
		/* Adjust the number of items in the matrix depending of the resize */
		this->vscroll->SetCapacityFromWidget(this, WID_DPI_MATRIX_WIDGET);
	}

	void OnPlaceObject([[maybe_unused]] Point pt, TileIndex tile) override
	{
		const IndustryHover hover = this->HoverAt(tile);
		bool posted = false;
		{
			const IndustryFoundingScope founding;
			posted = Command<Commands::BuildIndustry>::Post(STR_ERROR_CAN_T_CONSTRUCT_THIS_INDUSTRY, hover.tile, hover.type, hover.layout, false, hover.seed);
		}
		if (!posted) return;
		this->ReadyNextIndustry();
		if (!_settings_client.gui.persistent_buildingtools) ResetObjectToPlace();
	}

	void OnRealtimeTick([[maybe_unused]] uint delta_ms) override
	{
		if (!this->IsPlacing()) return;
		const Point pt = GetTileBelowCursor();
		if (pt.x == -1) {
			ClearDragGhost();
			return;
		}
		SetDragGhost(this->HoverAt(TileVirtXY(pt.x, pt.y)));
		MoveMeasurementNoteToCursor();
	}

	EventState OnHotkey(int hotkey) override
	{
		if (!this->IsPlacing()) return EventState::NotHandled;
		const int step = hotkey == to_underlying(SpecialListHotkeys::NextItem) ? 1 : -1;
		const std::vector<size_t> offered = IndustryLayoutsOffered(this->selected_type);
		if (!IsSizedIndustryType(this->selected_type)) {
			this->shape = (this->shape + offered.size() + step) % offered.size();
			this->SetWidgetDirty(WID_DPI_SIZES);
			return EventState::Handled;
		}
		const int layout = static_cast<int>(this->PickedLayout()) + step;
		this->PickSize(static_cast<size_t>(Clamp(layout, static_cast<int>(offered.front()), static_cast<int>(offered.back()))));
		return EventState::Handled;
	}

	void OnHundredthTick() override
	{
		if (_game_mode == GameMode::Editor) return;
		if (this->selected_type == IT_INVALID) return;

		bool enabled = this->enabled;
		this->UpdateAvailability();
		if (enabled != this->enabled) {
			this->DropUselessTool();
			this->SetButtons();
			this->SetDirty();
		}
	}

	void OnTimeout() override
	{
		this->RaiseWidgetsWhenLowered(WID_DPI_CREATE_RANDOM_INDUSTRIES_WIDGET, WID_DPI_REMOVE_ALL_INDUSTRIES_WIDGET);
		if (!this->IsPlacing()) this->RaiseWidgetWhenLowered(WID_DPI_FUND_WIDGET);
	}

	void OnPlaceObjectAbort() override
	{
		ClearDragGhost();
		this->RaiseButtons();
	}

	/**
	 * Some data on this window has become invalid.
	 * @param data Information about the changed data.
	 * @param gui_scope Whether the call is done from GUI scope. You may not do everything when not in GUI scope. See #InvalidateWindowData() for details.
	 */
	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		const std::vector<IndustryType> list_before = this->list;
		this->SetupArrays();
		if (this->list != list_before) this->ReInit();
		this->SetDirty();
	}
};

static BuildIndustryWindow *CreateBuildIndustryWindow()
{
	if (_game_mode != GameMode::Editor && !Company::IsValidID(_local_company)) return nullptr;
	Window *existing = BringWindowToFrontById(WindowClass::BuildIndustry, 0);
	if (existing != nullptr) return static_cast<BuildIndustryWindow *>(existing);
	return new BuildIndustryWindow();
}

void ShowBuildIndustryWindow()
{
	CreateBuildIndustryWindow();
}

void ShowBuildIndustryWindowForIndustryType(IndustryType industry_type)
{
	if (!IsListedForFunding(industry_type)) return;

	BuildIndustryWindow *w = CreateBuildIndustryWindow();
	if (w == nullptr) return;

	w->SelectIndustryType(industry_type);
	w->ScrollToSelected();
}

static void UpdateIndustryProduction(Industry *i);

/** @p figure to @p decimals places as a player types it, with the decimal separator and no digit group separators, so the edit box reads it back. */
static std::string TypedDecimal(int64_t figure, uint decimals)
{
	if (decimals == 0) return fmt::format("{}", figure);
	int64_t scale = 1;
	for (uint place = 0; place < decimals; place++) scale *= 10;
	const auto [separator, length] = EncodeUtf8(GetDecimalSeparatorChar());
	return fmt::format("{}{}{:0{}}", figure / scale, std::string_view(separator, length), figure % scale, decimals);
}

static inline bool IsProductionAlterable(const Industry *i)
{
	const IndustrySpec *is = GetIndustrySpec(i->type);
	bool has_prod = std::any_of(std::begin(is->production_rate), std::end(is->production_rate), [](auto rate) { return rate != 0; });
	return ((_game_mode == GameMode::Editor || _cheats.setup_prod.value) &&
			(has_prod || is->IsRawIndustry()) &&
			!_networking);
}

/** Who an input's need is for, from the buyers of the product it feeds, or nothing for an input that feeds none (DESIGN.md One demand rule, Window). */
std::string GetPeepBuyersClause(const PeepStockView &stock)
{
	if (!stock.for_product.has_value() || stock.crew_food) return {};
	const PeepLinkRate &link = *stock.for_product;
	if (link.buyer_kind == PeepBuyerKind::Towns) return GetString(STR_INDUSTRY_VIEW_BUYERS_TOWNS);
	/* For each kind, the line while it is asked for some and once others supply all its buyers need. */
	static constexpr std::array<std::pair<StringID, StringID>, 5> clauses = {{
		{STR_INDUSTRY_VIEW_BUYERS_STORES, STR_INDUSTRY_VIEW_BUYERS_STORES_SUPPLIED},
		{STR_INDUSTRY_VIEW_BUYERS_FACTORIES, STR_INDUSTRY_VIEW_BUYERS_FACTORIES_SUPPLIED},
		{STR_INDUSTRY_VIEW_BUYERS_PLATFORMS, STR_INDUSTRY_VIEW_BUYERS_PLATFORMS_SUPPLIED},
		{STR_INDUSTRY_VIEW_BUYERS_FUEL_TANKS, STR_INDUSTRY_VIEW_BUYERS_FUEL_TANKS_SUPPLIED},
		{STR_INDUSTRY_VIEW_BUYERS_MIXED, STR_INDUSTRY_VIEW_BUYERS_MIXED_SUPPLIED},
	}};
	size_t kind = 0;
	switch (link.buyer_kind) {
		case PeepBuyerKind::Stores: kind = 0; break;
		case PeepBuyerKind::Factories: kind = 1; break;
		case PeepBuyerKind::Platforms: kind = 2; break;
		case PeepBuyerKind::FuelTanks: kind = 3; break;
		case PeepBuyerKind::Mixed: kind = 4; break;
		default: return GetString(STR_INDUSTRY_VIEW_BUYERS_NONE);
	}
	if (link.buyers == 0) return GetString(STR_INDUSTRY_VIEW_BUYERS_NONE);
	return GetString(link.asked > 0 ? clauses[kind].first : clauses[kind].second, link.buyers);
}

class IndustryViewWindow : public Window
{
	/** Modes for changing production */
	enum class Editability : uint8_t {
		None, ///< Not alterable
		Multiplier, ///< Allow changing the production multiplier
		Rate, ///< Allow changing the production rates
	};

	/** Clicked cargo line in the info panel. */
	using ClickedCargoLine = int8_t;

	/* Special clicked cargo line values. */
	static constexpr ClickedCargoLine CCL_NONE = -1; ///< No cargo line has been clicked.
	static constexpr ClickedCargoLine CCL_MULTIPLIER = -2; ///< Product multiplier line is clicked.

	/** Room for the slash between the icons of a row whose cargos share a shelf, at 100% interface scale. */
	static constexpr int ROW_SLASH_WIDTH = 8;

	Dimension cargo_icon_size{}; ///< Largest cargo icon dimension.
	std::vector<PeepInputSlot> slots{}; ///< Its inputs by what stands in for what.
	RecipeStrip recipe{}; ///< The strip over its inputs.
	Rect recipe_rect{}; ///< Where the strip was last drawn in the #WID_IV_INFO panel, for its tooltips.
	Editability editable{}; ///< Mode for changing production
	ClickedCargoLine editbox_line = CCL_NONE; ///< The line clicked to open the edit box
	ClickedCargoLine clicked_line = CCL_NONE; ///< The line of the button that has been clicked
	uint8_t clicked_button = 0; ///< The button that has been clicked (to raise)
	int production_offset_y = 0; ///< The offset of the production texts/buttons
	int info_height = 0; ///< Height needed for the #WID_IV_INFO panel
	uint64_t widest_workers = 0; ///< Largest figure the workers line was sized for, all nines up to the job count.
	int workers_top = -1; ///< Top of the workers line in the #WID_IV_INFO panel, for its tooltip, or -1 with no crew.
	uint fitted_width = 0; ///< Panel width asked for by a row drawn wider than its room, which only grows so the window never shrinks under the cursor.
	int fitted_scale = 0; ///< Interface scale #fitted_width was measured at.
	int cheat_line_height = 0; ///< Height of each line for the #WID_IV_INFO panel

	/** The ready figure follows loads at the industry's stops, which mark no window dirty. */
	const IntervalTimer<TimerWindow> ready_interval = {TimeType::Milliseconds(1000), [this](auto) { this->SetWidgetDirty(WID_IV_INFO); }};

	/**
	 * A production line: the daily figure, its suffix, the share transported, and what is ready to load (docs/design/producer-store.md). A product
	 * held below what it can make shows "rate of can-make", and one with no buyer or no need says so in place of the figures (DESIGN.md Linked production).
	 */
	static std::string ProductionLine(const Industry::ProducedCargo &p, uint64_t daily, std::string_view suffix, uint percent, uint ready, std::optional<PeepLinkView> link)
	{
		const StringID name = CargoSpec::Get(p.cargo)->name;
		const PeepLinkState state = link.has_value() ? link->state : PeepLinkState::Unset;
		switch (state) {
			case PeepLinkState::NoStop:
			case PeepLinkState::NoBuyer:
				if (ready == 0) return GetString(STR_INDUSTRY_VIEW_NO_BUYER_NONE_READY, name, suffix);
				return GetString(STR_INDUSTRY_VIEW_NO_BUYER_READY, name, suffix, p.cargo, ready);
			case PeepLinkState::NoNeed:
				if (ready == 0) return GetString(STR_INDUSTRY_VIEW_NEED_NONE_NONE_READY, name, suffix);
				return GetString(STR_INDUSTRY_VIEW_NEED_NONE_READY, name, suffix, p.cargo, ready);
			case PeepLinkState::Linked:
				if (link->rate >= link->can_make) break;
				if (ready == 0) return GetString(STR_INDUSTRY_VIEW_LINKED_DAILY_NONE_READY, p.cargo, link->rate, p.cargo, link->can_make, suffix, percent);
				return GetString(STR_INDUSTRY_VIEW_LINKED_DAILY_READY, p.cargo, link->rate, p.cargo, link->can_make, suffix, percent, p.cargo, ready);
			default:
				break;
		}
		if (ready == 0) return GetString(STR_INDUSTRY_VIEW_TRANSPORTED_DAILY_NONE_READY, p.cargo, daily, suffix, percent);
		return GetString(STR_INDUSTRY_VIEW_TRANSPORTED_DAILY_READY, p.cargo, daily, suffix, percent, p.cargo, ready);
	}

public:
	IndustryViewWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		this->invalidation_policy = WindowInvalidationPolicy::QueueSingle;
		this->flags.Set(WindowFlag::DisableVpScroll);
		this->info_height = WidgetDimensions::scaled.framerect.Vertical() + 2 * GetCharacterHeight(FontSize::Normal); // Info panel has at least two lines text.

		const Industry *i = Industry::Get(window_number);

		this->InitNested(window_number);
		NWidgetViewport *nvp = this->GetWidget<NWidgetViewport>(WID_IV_VIEWPORT);
		nvp->InitializeViewport(this, i->location.GetCenterTile().base(), ScaleZoomGUI(ZoomLevel::Industry));

		if (!i->IsCargoProduced() && !i->IsCargoAccepted()) this->DisableWidget(WID_IV_GRAPH);

		this->InvalidateData();
	}

	void Close(int data = 0) override
	{
		CloseWindowById(WindowClass::IndustryProductionGraph, this->window_number, false);
		this->Window::Close(data);
	}

	void OnInit() override
	{
		/* This only used when the cheat to alter industry production is enabled */
		this->cheat_line_height = std::max(SETTING_BUTTON_HEIGHT + WidgetDimensions::scaled.vsep_normal, GetCharacterHeight(FontSize::Normal));
		this->cargo_icon_size = GetLargestCargoIconSize();
		if (this->fitted_scale != _gui_scale) {
			this->fitted_scale = _gui_scale;
			this->fitted_width = 0;
		}
		const Industry *industry = Industry::Get(this->window_number);
		std::vector<CargoType> inputs;
		std::vector<CargoType> products;
		for (const auto &a : industry->Accepted()) inputs.push_back(a.cargo);
		for (const auto &p : industry->Produced()) {
			if (IsValidCargoType(p.cargo)) products.push_back(p.cargo);
		}
		this->slots = PeepInputSlots(industry->type, inputs);
		this->recipe = this->slots.empty() ? RecipeStrip{} : RecipeStrip{this->slots, std::move(products)};
	}

	/** The cargos the row of input @p cargo stands for: all that share its shelf @p shelf, else itself alone. */
	std::span<const CargoType> RowCargos(const CargoType &cargo, const std::optional<PeepShelfView> &shelf) const
	{
		if (shelf.has_value() && shelf->food.has_value()) {
			for (const PeepInputSlot &slot : this->slots) {
				if (std::ranges::find(slot.cargos, cargo) != slot.cargos.end()) return slot.cargos;
			}
		}
		return {&cargo, 1};
	}

	/** Room the icons of a row of @p cargos take before its text. The gap matches one between words, a space plus the margin a letter has and an icon lacks. */
	int RowIndent(size_t cargos) const
	{
		return static_cast<int>(cargos * this->cargo_icon_size.width + (cargos - 1) * ScaleGUITrad(ROW_SLASH_WIDTH)) + GetCharacterWidth(FontSize::Normal, ' ') + ScaleGUITrad(1);
	}

	/** Draw the icons of @p cargos at the start of row @p r, a slash between them, and return the room left for its text. */
	Rect DrawRowIcons(const Rect &r, std::span<const CargoType> cargos) const
	{
		const bool rtl = _current_text_dir == TD_RTL;
		const int slash_width = ScaleGUITrad(ROW_SLASH_WIDTH);
		const int height = GetCharacterHeight(FontSize::Normal);
		Rect rest = r;
		for (size_t place = 0; place < cargos.size(); place++) {
			if (place > 0) {
				RecipeStrip::DrawSlash(rest.WithWidth(slash_width, rtl).WithHeight(height), this->cargo_icon_size.height, ScaleGUITrad(1));
				rest = rest.Indent(slash_width, rtl);
			}
			this->DrawCargoIcon(rest, cargos[place]);
			rest = rest.Indent(this->cargo_icon_size.width, rtl);
		}
		return r.Indent(this->RowIndent(cargos.size()), rtl);
	}

	void OnPaint() override
	{
		this->DrawWidgets();

		if (this->IsShaded()) return; // Don't draw anything when the window is shaded.

		/* A job count with more digits needs a wider workers line. */
		if (const PeepCrew *crew = PeepIndustryCrew(this->window_number); crew != nullptr && WidestWorkers(*crew) != this->widest_workers) {
			this->ReInit();
			return;
		}

		const Rect r = this->GetWidget<NWidgetBase>(WID_IV_INFO)->GetCurrentRect();
		int expected = this->DrawInfo(r);
		if (expected != r.bottom || this->fitted_width > static_cast<uint>(r.Width())) {
			this->info_height = expected - r.top + 1;
			this->ReInit();
			return;
		}
	}

	void DrawCargoIcon(const Rect &r, CargoType cargo_type) const
	{
		bool rtl = _current_text_dir == TD_RTL;
		SpriteID icon = CargoSpec::Get(cargo_type)->GetCargoIcon();
		const ZoomLevel zoom = GetCargoIconRowZoom();
		Dimension d = GetSpriteSize(icon, nullptr, zoom);
		Rect ir = r.WithWidth(this->cargo_icon_size.width, rtl).WithHeight(GetCharacterHeight(FontSize::Normal));
		DrawSprite(icon, PAL_NONE, CentreBounds(ir.left, ir.right, d.width), CentreBounds(ir.top, ir.bottom, this->cargo_icon_size.height), nullptr, zoom);
	}

	std::string GetAcceptedCargoString(const Industry::AcceptedCargo &ac, const CargoSuffix &suffix) const
	{
		auto params = MakeParameters(CargoSpec::Get(ac.cargo)->name, ac.cargo, ac.waiting, suffix.text);
		switch (suffix.display) {
			case CargoSuffixDisplay::AmountAndText: return GetStringWithArgs(STR_INDUSTRY_VIEW_ACCEPT_CARGO_AMOUNT_SUFFIX, params);
			case CargoSuffixDisplay::Text: return GetStringWithArgs(STR_INDUSTRY_VIEW_ACCEPT_CARGO_SUFFIX, params);
			case CargoSuffixDisplay::Amount: return GetStringWithArgs(STR_INDUSTRY_VIEW_ACCEPT_CARGO_AMOUNT_NOSUFFIX, params);
			case CargoSuffixDisplay::None: return GetStringWithArgs(STR_INDUSTRY_VIEW_ACCEPT_CARGO_NOSUFFIX, params);
			default: NOT_REACHED();
		}
	}

	/**
	 * The Requires line of an input whose @p stock of @p cargo the crew works off, in the player's units, noting a closed intake or the main input it waits for,
	 * else what arrives a day against its need, then who the need is for (DESIGN.md Industry orders, One demand rule).
	 */
	static std::string GetStockString(CargoType cargo, uint amount, const PeepStockView &stock)
	{
		return GetStockStatus(cargo, amount, stock) + GetPeepBuyersClause(stock);
	}

	/** The Requires line of an input before its buyers clause. */
	static std::string GetStockStatus(CargoType cargo, uint amount, const PeepStockView &stock)
	{
		const StringID name = CargoSpec::Get(cargo)->name;
		if (!stock.delivered) {
			if (stock.needed) return GetString(STR_INDUSTRY_VIEW_STOCK_NO_DELIVERIES_NEEDED, name);
			/* A power station whose towns want none of its coal refuses it before any came. */
			if (stock.closed) return GetString(STR_INDUSTRY_VIEW_STOCK_NO_DELIVERIES_CLOSED, name);
			if (stock.off_at.has_value()) return GetString(STR_INDUSTRY_VIEW_STOCK_NO_DELIVERIES_OFF, name, *stock.off_at);
			if (stock.need > 0 && !stock.crew_food) return GetString(STR_INDUSTRY_VIEW_STOCK_NO_DELIVERIES_NEEDS, name, cargo, PeepNeedUnits(stock.need));
			return GetString(STR_INDUSTRY_VIEW_STOCK_NO_DELIVERIES, name);
		}
		if (stock.closed) return GetString(STR_INDUSTRY_VIEW_STOCK_CLOSED, name, cargo, amount, cargo, stock.warehouse);
		if (stock.needed) return GetString(STR_INDUSTRY_VIEW_STOCK_NEEDED, name, cargo, amount, cargo, stock.warehouse);
		if (stock.off_at.has_value()) return GetString(STR_INDUSTRY_VIEW_STOCK_OFF, name, cargo, amount, cargo, stock.warehouse, *stock.off_at);
		if (stock.crew_food) return GetString(STR_INDUSTRY_VIEW_STOCK_GETS_FOOD, name, cargo, amount, cargo, stock.warehouse, cargo, PeepPaceUnits(stock.pace));
		if (stock.need == 0) return GetString(STR_INDUSTRY_VIEW_STOCK_GETS_UNNEEDED, name, cargo, amount, cargo, stock.warehouse, cargo, PeepPaceUnits(stock.pace));
		return GetString(STR_INDUSTRY_VIEW_STOCK_GETS, name, cargo, amount, cargo, stock.warehouse, cargo, PeepPaceUnits(stock.pace), cargo, PeepNeedUnits(stock.need));
	}

	/**
	 * The Requires line of a store's @p shelf of @p cargo, in the player's units, and whether its intake is closed. A grocery's shelf reads its food, any other its cargo.
	 * A builders' yard sells nothing, so its unused shelf reads as no deliveries, and a shelf its town's oldest building site still lacks says homes wait for it.
	 */
	static std::string GetShelfString(CargoType cargo, const PeepShelfView &shelf)
	{
		static constexpr StringID FOOD_NAMES[PEEP_FOODS] = {
			STR_INDUSTRY_VIEW_SHELF_BREAD,
			STR_INDUSTRY_VIEW_SHELF_MILK,
			STR_INDUSTRY_VIEW_SHELF_PROTEIN,
			STR_INDUSTRY_VIEW_SHELF_VEGETABLES,
		};
		const StringID name = shelf.food.has_value() ? FOOD_NAMES[to_underlying(*shelf.food)] : CargoSpec::Get(cargo)->name;
		if (!shelf.used) {
			if (!shelf.material) return GetString(STR_INDUSTRY_VIEW_SHELF_NO_SALES, name);
			return GetString(shelf.homes_wait ? STR_INDUSTRY_VIEW_STOCK_NO_DELIVERIES_HOMES_WAIT : STR_INDUSTRY_VIEW_STOCK_NO_DELIVERIES, name);
		}
		StringID line = shelf.homes_wait ? STR_INDUSTRY_VIEW_STOCK_HOMES_WAIT : STR_INDUSTRY_VIEW_STOCK;
		if (shelf.closed) line = STR_INDUSTRY_VIEW_STOCK_CLOSED;
		return GetString(line, name, cargo, shelf.stock, cargo, shelf.warehouse);
	}

	/** The Requires line of a store's @p shelf of @p cargo, which a restaurant ends with its menu mark (DESIGN.md Restaurants as attractions). */
	static std::string GetMarkedShelfString(CargoType cargo, const PeepShelfView &shelf)
	{
		std::string line = GetShelfString(cargo, shelf);
		return shelf.menu ? GetString(STR_INDUSTRY_VIEW_SHELF_ON_MENU, std::move(line)) : line;
	}

	/** All nines with as many digits as the jobs of @p crew, which no figure on its workers line passes. */
	static uint64_t WidestWorkers(const PeepCrew &crew)
	{
		return PeepAllNines(crew.jobs, 9);
	}

	/** Offset of the worker split from the start of the workers line, past the widest turnout against jobs, so the split stays put as the turnout changes. */
	int WorkerSplitOffset() const
	{
		return GetStringBoundingBox(GetString(STR_INDUSTRY_VIEW_WORKERS, this->widest_workers, this->widest_workers)).width + 2 * WidgetDimensions::scaled.hsep_wide;
	}

	/** Today's figures of a crew's workers line: shifts worked of the day's, of them by locals, and the contractors working. */
	struct WorkersDay {
		uint day;
		uint shifts;
		uint local;
		uint contractors;
		uint worked;
	};

	static WorkersDay WorkersToday(const PeepCrew &crew)
	{
		const PeepCrewDay today = PeepCrewToday(crew);
		const uint day = PeepCrewDayShifts(crew);
		/* A job a worker left after its shift can take a second shift the same day, so the shifts can pass the jobs. */
		const uint shifts = std::min<uint>(today.shifts, day);
		const uint contractors = PeepCrewContractors(crew);
		return {day, shifts, std::min<uint>(today.local_shifts, shifts), contractors, std::min<uint>(day, shifts + contractors)};
	}

	/** Why jobs of @p crew stay open today: none hired with the cause, hired and not coming today, hired and not in yet. Empty with every job filled. */
	static std::string OpenJobsRow(const Industry *i, const PeepCrew &crew, const WorkersDay &today)
	{
		const uint open = today.day - today.worked;
		const uint coming = std::min(PeepCrewStarting(crew), open);
		/* A platform hires two rota slots a job, so only today's empty slots on duty count, not its jobs less its hires. */
		const uint unseated_due = IsPeepPlatformType(i->type) ? PeepPlatformEmptyOnDuty(i->index) : PeepCrewUnseated(crew);
		const uint unseated = std::min(unseated_due, open - coming);
		const uint stayed = open - coming - unseated;
		StringID cause = INVALID_STRING_ID;
		switch (PeepIndustryShortage(i)) {
			case PeepCrewShortage::None: break;
			case PeepCrewShortage::NoStation: cause = STR_INDUSTRY_VIEW_OPEN_NO_STATION; break;
			case PeepCrewShortage::NoLine: cause = STR_INDUSTRY_VIEW_OPEN_NO_LINE; break;
			case PeepCrewShortage::FewWorkers: cause = STR_INDUSTRY_VIEW_OPEN_FEW_WORKERS; break;
			case PeepCrewShortage::NoShiftRide: cause = STR_INDUSTRY_VIEW_OPEN_NO_SHIFT_RIDE; break;
			case PeepCrewShortage::NoBoats: cause = STR_INDUSTRY_VIEW_OPEN_NO_BOATS; break;
			case PeepCrewShortage::NoCrewBoat: cause = STR_INDUSTRY_VIEW_OPEN_NO_CREW_BOAT; break;
			case PeepCrewShortage::NoFood: cause = STR_INDUSTRY_VIEW_OPEN_NO_FOOD; break;
			case PeepCrewShortage::NoWorkboatWay: cause = STR_INDUSTRY_VIEW_OPEN_NO_WORKBOAT_WAY; break;
		}
		if (cause == INVALID_STRING_ID) return {};
		std::vector<std::string> parts;
		/* With no food the hired crew stays home, so every job contractors leave open is open for want of food. */
		if (cause == STR_INDUSTRY_VIEW_OPEN_NO_FOOD) return open > 0 ? GetString(cause, open) : std::string{};
		if (unseated > 0) parts.push_back(GetString(cause, unseated));
		if (stayed > 0) parts.push_back(GetString(PeepCrewMissedRides(crew, stayed) ? STR_INDUSTRY_VIEW_MISSED_RIDE : STR_INDUSTRY_VIEW_DIDNT_COME, stayed));
		if (coming > 0) parts.push_back(GetString(STR_INDUSTRY_VIEW_HIRED_NOT_IN, coming));
		if (parts.empty()) return {};
		std::string open_row = parts.front();
		for (size_t n = 1; n < parts.size(); n++) open_row = GetString(STR_INDUSTRY_VIEW_OPEN_LIST, open_row, parts[n]);
		return open_row;
	}

	/**
	 * Draw the workers line of @p crew in the info panel @p panel and the reserved row under it naming why jobs stay open. A shift plant shows its shifts
	 * filled where others show who worked.
	 */
	void DrawWorkers(const Rect &panel, Rect &ir, const Industry *i, const PeepCrew &crew)
	{
		const bool rtl = _current_text_dir == TD_RTL;
		const WorkersDay today = WorkersToday(crew);
		DrawString(ir, GetString(STR_INDUSTRY_VIEW_WORKERS, today.worked, today.day));
		const Rect split_rect = ir.Indent(this->WorkerSplitOffset(), rtl).WithHeight(GetCharacterHeight(FontSize::Normal));
		const std::vector<PeepShiftFill> shifts = PeepCrewShifts(crew);
		if (IsPeepBoatCrewType(i->type)) {
			this->DrawFittedString(panel, split_rect, GetString(STR_INDUSTRY_VIEW_WORKERS_BOATS, today.shifts, today.contractors));
		} else if (IsPeepPlatformType(i->type)) {
			this->DrawFittedString(panel, split_rect, GetString(STR_INDUSTRY_VIEW_WORKERS_ABOARD, PeepPlatformAboard(i->index), PeepPlatformHired(i->index), today.contractors));
		} else if (shifts.empty()) {
			DrawString(split_rect, GetString(STR_INDUSTRY_VIEW_WORKERS_SPLIT, today.local, today.shifts - today.local, today.contractors));
		} else {
			DrawPeepShifts(split_rect, shifts);
		}
		ir.top += GetCharacterHeight(FontSize::Normal);
		this->DrawFittedString(panel, ir.Indent(this->RowIndent(1), rtl), OpenJobsRow(i, crew, today));
		/* The row stays reserved when nothing is open. */
		ir.top += GetCharacterHeight(FontSize::Normal);
	}

	/** Draws one line under the workers of platform @p i when its field is below full output or falling, with the reason (DESIGN.md Sea industries, Round 8). */
	void DrawPlatformField(const Rect &panel, Rect &ir, const Industry *i)
	{
		StringID line = INVALID_STRING_ID;
		switch (PeepPlatformFieldTrend(i->index)) {
			case PeepPlatformTrend::Full: return;
			case PeepPlatformTrend::Rising: line = STR_INDUSTRY_VIEW_FIELD_RISING; break;
			case PeepPlatformTrend::Holding: line = STR_INDUSTRY_VIEW_FIELD_HOLDING; break;
			case PeepPlatformTrend::Falling: line = STR_INDUSTRY_VIEW_FIELD_FALLING; break;
			case PeepPlatformTrend::Floor: line = STR_INDUSTRY_VIEW_FIELD_FLOOR; break;
		}
		const uint percent = PeepPlatformField(i->index) * 100 / PEEP_PLATFORM_FIELD_ONE;
		const CargoType drilling = PeepPlatformDrillingCargo();
		const StringID drilling_name = IsValidCargoType(drilling) ? CargoSpec::Get(drilling)->name : STR_EMPTY;
		this->DrawFittedString(panel, ir, GetString(line, percent, drilling_name));
		ir.top += GetCharacterHeight(FontSize::Normal);
	}

	/** Draws @p text in @p room of the info panel @p panel, and notes the panel width it needs when it is wider than its room, for the next paint to fit. */
	void DrawFittedString(const Rect &panel, const Rect &room, const std::string &text)
	{
		const int overflow = static_cast<int>(GetStringBoundingBox(text).width) - room.Width();
		/* Two digits to spare, or the window's edge creeps a pixel at a time under a ticking figure. */
		if (overflow > 0) this->fitted_width = std::max<uint>(this->fitted_width, panel.Width() + overflow + 2 * GetDigitWidth());
		DrawString(room, text);
	}

	/** The text of the Requires row of input @p a, whose shelf is @p shelf in a store. */
	std::string AcceptedRow(const Industry *i, const Industry::AcceptedCargo &a, const std::optional<PeepShelfView> &shelf) const
	{
		if (shelf.has_value()) return GetMarkedShelfString(a.cargo, *shelf);
		const size_t slot = &a - i->accepted.get();
		if (const std::optional<PeepStockView> stock = PeepIndustryStock(i, slot); stock.has_value()) return GetStockString(a.cargo, a.waiting, *stock);

		const IndustrySpec *spec = GetIndustrySpec(i->type);
		CargoSuffix suffix;
		GetCargoSuffix(CargoSuffixDirection::In, CargoSuffixType::View, i, i->type, spec, a.cargo, slot, suffix);
		/* if the industry is not stockpiling then don't show amount in the acceptance display. */
		const bool stockpiling = spec->callback_mask.Any({IndustryCallbackMask::ProductionCargoArrival, IndustryCallbackMask::Production256Ticks});
		if (!stockpiling && suffix.display == CargoSuffixDisplay::AmountAndText) suffix.display = CargoSuffixDisplay::Text;
		if (!stockpiling && suffix.display == CargoSuffixDisplay::Amount) suffix.display = CargoSuffixDisplay::None;
		return this->GetAcceptedCargoString(a, suffix);
	}

	static std::string ReceivingHoursRow(const Industry *i)
	{
		const std::optional<PeepReceivingHours> hours = PeepIndustryReceivingHours(i);
		if (!hours.has_value()) return GetString(STR_INDUSTRY_VIEW_RECEIVING_ANY_HOUR);
		return GetString(STR_INDUSTRY_VIEW_RECEIVING_HOURS, PeepMinuteHHMM(hours->opens), PeepMinuteHHMM(hours->closes));
	}

	/** Room before the text of a production row, which the cheat's rate arrows widen. */
	int ProducedRowIndent() const
	{
		return this->RowIndent(1) + (this->editable == Editability::Rate ? SETTING_BUTTON_WIDTH + WidgetDimensions::scaled.hsep_normal : 0);
	}

	static std::string ProducedRow(const Industry *i, const Industry::ProducedCargo &p)
	{
		const size_t slot = &p - i->produced.get();
		CargoSuffix suffix;
		GetCargoSuffix(CargoSuffixDirection::Out, CargoSuffixType::View, i, i->type, GetIndustrySpec(i->type), p.cargo, slot, suffix);
		const auto &last_month = p.history[LAST_MONTH];
		return ProductionLine(p, PeepDayOfLastMonth(last_month.production), suffix.text, ToPercent8(last_month.PctTransported()), IndustryReadyCargo(i, p), PeepIndustryLink(i, slot));
	}

	/**
	 * Width of the rows as they read now, so the window opens at its size. A row that grows later, or one only the paint knows, widens it through
	 * #DrawFittedString. Room for the longest text a row could ever show would leave half the window empty.
	 */
	uint RowsWidth(const Industry *i) const
	{
		uint width = 0;
		const auto fit = [&width](int indent, const std::string &text) { width = std::max(width, indent + GetStringBoundingBox(text).width); };
		for (const auto &a : i->Accepted()) {
			if (!IsValidCargoType(a.cargo)) continue;
			const std::optional<PeepShelfView> shelf = PeepStoreShelf(i, a.cargo);
			fit(this->RowIndent(this->RowCargos(a.cargo, shelf).size()), this->AcceptedRow(i, a, shelf));
		}
		if (i->IsCargoAccepted()) fit(0, ReceivingHoursRow(i));
		for (const auto &p : i->Produced()) {
			if (IsValidCargoType(p.cargo)) fit(this->ProducedRowIndent(), ProducedRow(i, p));
		}
		if (const PeepCrew *crew = PeepIndustryCrew(i->index); crew != nullptr) fit(this->RowIndent(1), OpenJobsRow(i, *crew, WorkersToday(*crew)));
		return width;
	}

	/** Towns a power station's window names before it counts the rest. */
	static constexpr size_t POWER_ROWS = 3;

	/** Draw the towns of power station rows @p rows under a Powers row in the info panel @p panel, the nearest #POWER_ROWS of them, then how many others. */
	void DrawPowerRows(const Rect &panel, Rect &ir, std::span<const PeepPowerRow> rows)
	{
		if (rows.empty()) {
			this->DrawFittedString(panel, ir, GetString(STR_INDUSTRY_VIEW_POWERS_NONE));
			ir.top += GetCharacterHeight(FontSize::Normal);
			return;
		}
		DrawString(ir, STR_INDUSTRY_VIEW_POWERS);
		ir.top += GetCharacterHeight(FontSize::Normal);
		const int indent = this->RowIndent(1);
		const bool rtl = _current_text_dir == TD_RTL;
		for (const PeepPowerRow &power : rows.first(std::min(rows.size(), POWER_ROWS))) {
			const uint percent = power.need > 0 ? static_cast<uint>(static_cast<uint64_t>(power.burned) * 100 / power.need) : 0;
			const std::string burned = GetWeightTenthsString((power.burned + 50) / 100, true);
			this->DrawFittedString(panel, ir.Indent(indent, rtl), GetString(STR_INDUSTRY_VIEW_POWERS_TOWN, power.town, burned, percent));
			ir.top += GetCharacterHeight(FontSize::Normal);
		}
		if (rows.size() <= POWER_ROWS) return;
		this->DrawFittedString(panel, ir.Indent(indent, rtl), GetString(STR_INDUSTRY_VIEW_POWERS_OTHERS, rows.size() - POWER_ROWS));
		ir.top += GetCharacterHeight(FontSize::Normal);
	}

	/** Draw a power station's company credits, @p credits, under a Power credit row in the info panel @p panel, one row a company. */
	void DrawPowerCreditRows(const Rect &panel, Rect &ir, std::span<const std::pair<CompanyID, uint64_t>> credits)
	{
		if (credits.empty()) return;
		DrawString(ir, STR_INDUSTRY_VIEW_POWER_CREDITS);
		ir.top += GetCharacterHeight(FontSize::Normal);
		const int indent = this->RowIndent(1);
		const bool rtl = _current_text_dir == TD_RTL;
		for (const auto &[company, wh] : credits) {
			this->DrawFittedString(panel, ir.Indent(indent, rtl), GetString(STR_INDUSTRY_VIEW_POWER_CREDIT, company, (wh + 500'000) / 1'000'000));
			ir.top += GetCharacterHeight(FontSize::Normal);
		}
	}

	/**
	 * Draw the text in the #WID_IV_INFO panel.
	 * @param r Rectangle of the panel.
	 * @return Expected position of the bottom edge of the panel.
	 */
	int DrawInfo(const Rect &r)
	{
		bool rtl = _current_text_dir == TD_RTL;
		Industry *i = Industry::Get(this->window_number);
		const IndustrySpec *ind = GetIndustrySpec(i->type);
		Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
		bool first = true;
		bool has_accept = false;

		/* Use all the available space past the rect, so that we can enlarge the window if needed. */
		ir.bottom = INT_MAX;

		if (i->prod_level == PRODLEVEL_CLOSURE) {
			DrawString(ir, STR_INDUSTRY_VIEW_INDUSTRY_ANNOUNCED_CLOSURE);
			ir.top += GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.vsep_wide;
		}

		const int label_indent = this->RowIndent(1);
		/* A grocery shows one line per food, at the first cargo of that food, since the food's cargos share its shelf. */
		std::array<bool, PEEP_FOODS> shelf_drawn{};

		for (const auto &a : i->Accepted()) {
			if (a.cargo == INVALID_CARGO) continue;
			const std::optional<PeepShelfView> shelf = PeepStoreShelf(i, a.cargo);
			if (shelf.has_value() && shelf->food.has_value() && shelf_drawn[to_underlying(*shelf->food)]) continue;
			has_accept = true;
			if (first) {
				ir.top += WidgetDimensions::scaled.vsep_normal;
				this->recipe_rect = ir.WithHeight(this->recipe.Size().height);
				this->recipe.Draw(this->recipe_rect, Colours::Cream);
				ir.top = this->recipe_rect.bottom + 1 + WidgetDimensions::scaled.vsep_wide;
				/* A platform's crew eats any of its foods, so their day's draw shows once, on this line. */
				if (const auto food_draw = PeepPlatformFoodDraw(i); food_draw.has_value()) {
					this->DrawFittedString(r, ir, GetString(STR_INDUSTRY_VIEW_CREW_FOOD, food_draw->first, PeepNeedUnits(food_draw->second)));
					ir.top += GetCharacterHeight(FontSize::Normal);
				}
				first = false;
			}

			const Rect text_rect = this->DrawRowIcons(ir, this->RowCargos(a.cargo, shelf));

			if (shelf.has_value() && shelf->food.has_value()) shelf_drawn[to_underlying(*shelf->food)] = true;
			this->DrawFittedString(r, text_rect, this->AcceptedRow(i, a, shelf));
			ir.top += GetCharacterHeight(FontSize::Normal);
		}

		if (has_accept) {
			this->DrawFittedString(r, ir, ReceivingHoursRow(i));
			ir.top += GetCharacterHeight(FontSize::Normal);
			if (const std::optional<uint64_t> tenths = PeepIndustryDayTenths(i); tenths.has_value()) {
				this->DrawFittedString(r, ir, GetString(STR_INDUSTRY_VIEW_WORKS_UP_TO, GetWeightTenthsString(*tenths, true)));
				ir.top += GetCharacterHeight(FontSize::Normal);
			}
		}

		if (const std::optional<std::vector<PeepPowerRow>> powers = PeepPowerRows(i); powers.has_value()) {
			ir.top += WidgetDimensions::scaled.vsep_wide;
			this->DrawPowerRows(r, ir, *powers);
			this->DrawPowerCreditRows(r, ir, PeepPowerCreditsAt(i->index));
		}

		int line_height = this->editable == Editability::Rate ? this->cheat_line_height : GetCharacterHeight(FontSize::Normal);
		int text_y_offset = (line_height - GetCharacterHeight(FontSize::Normal)) / 2;
		int button_y_offset = (line_height - SETTING_BUTTON_HEIGHT) / 2;
		first = true;
		for (const auto &p : i->Produced()) {
			if (p.cargo == INVALID_CARGO) continue;
			if (first) {
				if (has_accept) ir.top += WidgetDimensions::scaled.vsep_wide;
				DrawString(ir, STR_INDUSTRY_VIEW_PRODUCTION_TITLE);
				ir.top += GetCharacterHeight(FontSize::Normal);
				if (this->editable == Editability::Rate) this->production_offset_y = ir.top;
				first = false;
			}

			DrawCargoIcon(ir, p.cargo);

			this->DrawFittedString(r, ir.Indent(this->ProducedRowIndent(), rtl).Translate(0, text_y_offset), ProducedRow(i, p));
			/* Let's put out those buttons.. */
			if (this->editable == Editability::Rate) {
				DrawArrowButtons(ir.Indent(label_indent, rtl).WithWidth(SETTING_BUTTON_WIDTH, rtl).left, ir.top + button_y_offset, Colours::Yellow, (this->clicked_line == (&p - i->produced.get())) ? this->clicked_button : 0,
						p.rate > 0, p.rate < 255);
			}
			ir.top += line_height;
		}

		/* Display production multiplier if editable */
		if (this->editable == Editability::Multiplier) {
			line_height = this->cheat_line_height;
			text_y_offset = (line_height - GetCharacterHeight(FontSize::Normal)) / 2;
			button_y_offset = (line_height - SETTING_BUTTON_HEIGHT) / 2;
			ir.top += WidgetDimensions::scaled.vsep_wide;
			this->production_offset_y = ir.top;
			DrawString(ir.Indent(label_indent + SETTING_BUTTON_WIDTH + WidgetDimensions::scaled.hsep_normal, rtl).Translate(0, text_y_offset),
					GetString(STR_INDUSTRY_VIEW_PRODUCTION_LEVEL, RoundDivSU(i->prod_level * 100, PRODLEVEL_DEFAULT)));
			DrawArrowButtons(ir.Indent(label_indent, rtl).WithWidth(SETTING_BUTTON_WIDTH, rtl).left, ir.top + button_y_offset, Colours::Yellow, (this->clicked_line == CCL_MULTIPLIER) ? this->clicked_button : 0,
					i->prod_level > PRODLEVEL_MINIMUM, i->prod_level < PRODLEVEL_MAXIMUM);
			ir.top += line_height;
		}

		this->workers_top = -1;
		if (const PeepCrew *crew = PeepIndustryCrew(i->index); crew != nullptr) {
			ir.top += WidgetDimensions::scaled.vsep_wide;
			this->workers_top = ir.top;
			this->DrawWorkers(r, ir, i, *crew);
		}
		if (IsPeepPlatformType(i->type)) this->DrawPlatformField(r, ir, i);

		/* Get the extra message for the GUI */
		if (ind->callback_mask.Test(IndustryCallbackMask::WindowMoreText)) {
			uint16_t callback_res = GetIndustryCallback(CBID_INDUSTRY_WINDOW_MORE_TEXT, 0, 0, i, i->type, i->location.tile);
			if (callback_res != CALLBACK_FAILED && callback_res != 0x400) {
				std::string str;
				if (callback_res == 0x40F) {
					str = GetGRFStringWithTextStack(ind->grf_prop.grffile, static_cast<GRFStringID>(GetRegister(0x100)), GetRegisterRange(0x101));
				} else if (callback_res > 0x400) {
					ErrorUnknownCallbackResult(ind->grf_prop.grfid, CBID_INDUSTRY_WINDOW_MORE_TEXT, callback_res);
				} else {
					str = GetGRFStringWithTextStack(ind->grf_prop.grffile, GRFSTR_MISC_GRF_TEXT + callback_res, GetRegisterRange(0x100));
				}
				if (!str.empty()) {
					ir.top += WidgetDimensions::scaled.vsep_wide;
					ir.top = DrawStringMultiLine(ir, str, TextColour::Yellow);
				}
			}
		}

		if (!i->text.empty()) {
			ir.top += WidgetDimensions::scaled.vsep_wide;
			ir.top = DrawStringMultiLine(ir, i->text.GetDecodedString(), TextColour::Black);
		}

		/* Return required bottom position, the last pixel row plus some padding. */
		return ir.top - 1 + WidgetDimensions::scaled.framerect.bottom;
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_IV_CAPTION) return GetString(STR_INDUSTRY_VIEW_CAPTION, this->window_number);

		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (widget != WID_IV_INFO) return;
		size.height = this->info_height;
		size.width = std::max(size.width, this->fitted_width);
		size.width = std::max<uint>(size.width, this->recipe.Size().width + WidgetDimensions::scaled.framerect.Horizontal());
		const Industry *industry = Industry::Get(this->window_number);
		size.width = std::max<uint>(size.width, this->RowsWidth(industry) + WidgetDimensions::scaled.framerect.Horizontal());
		const PeepCrew *crew = PeepIndustryCrew(this->window_number);
		if (crew == nullptr) return;
		/* The split keeps its place and its room as the turnout changes, at most its jobs' digits. */
		this->widest_workers = WidestWorkers(*crew);
		const std::vector<PeepShiftFill> shifts = PeepCrewShifts(*crew);
		const uint split = shifts.empty() ? GetStringBoundingBox(GetString(STR_INDUSTRY_VIEW_WORKERS_SPLIT, this->widest_workers, this->widest_workers, this->widest_workers)).width : PeepShiftsWidth(shifts);
		size.width = std::max<uint>(size.width, this->WorkerSplitOffset() + split + WidgetDimensions::scaled.framerect.Horizontal());
	}

	bool OnTooltip(Point pt, WidgetID widget, TooltipCloseCondition close_cond) override
	{
		if (widget != WID_IV_INFO) return false;
		if (std::optional<EncodedString> tooltip = this->recipe.Tooltip(this->recipe_rect, pt); tooltip.has_value()) {
			GuiShowTooltips(this, std::move(*tooltip), close_cond);
			return true;
		}
		/* A shift plant's workers line shows its shifts, so who worked them shows here. */
		if (this->workers_top < 0 || !IsInsideBS(pt.y, this->workers_top, GetCharacterHeight(FontSize::Normal))) return false;
		const PeepCrew *crew = PeepIndustryCrew(this->window_number);
		if (crew == nullptr || PeepCrewShifts(*crew).empty()) return false;
		const WorkersDay today = WorkersToday(*crew);
		GuiShowTooltips(this, GetEncodedString(STR_INDUSTRY_VIEW_WORKERS_TOOLTIP_SHIFTS, today.local, today.shifts - today.local, today.contractors), close_cond);
		return true;
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_IV_INFO: {
				Industry *i = Industry::Get(this->window_number);
				ClickedCargoLine line = CCL_NONE;

				switch (this->editable) {
					case Editability::None: break;

					case Editability::Multiplier:
						if (IsInsideBS(pt.y, this->production_offset_y, this->cheat_line_height)) line = CCL_MULTIPLIER;
						break;

					case Editability::Rate:
						if (pt.y >= this->production_offset_y) {
							int row = (pt.y - this->production_offset_y) / this->cheat_line_height;
							for (const auto &p : i->Produced()) {
								if (p.cargo == INVALID_CARGO) continue;
								row--;
								if (row < 0) {
									line = (&p - i->produced.get());
									break;
								}
							}
						}
						break;
				}
				if (line == CCL_NONE) return;

				bool rtl = _current_text_dir == TD_RTL;
				Rect r = this->GetWidget<NWidgetBase>(widget)->GetCurrentRect().Shrink(WidgetDimensions::scaled.framerect).Indent(this->RowIndent(1), rtl);

				if (r.WithWidth(SETTING_BUTTON_WIDTH, rtl).Contains(pt)) {
					/* Clicked buttons, decrease or increase production */
					bool decrease = r.WithWidth(SETTING_BUTTON_WIDTH / 2, rtl).Contains(pt);
					switch (this->editable) {
						case Editability::Multiplier:
							if (decrease) {
								if (i->prod_level <= PRODLEVEL_MINIMUM) return;
								i->prod_level = static_cast<uint8_t>(std::max<uint>(i->prod_level / 2, PRODLEVEL_MINIMUM));
							} else {
								if (i->prod_level >= PRODLEVEL_MAXIMUM) return;
								i->prod_level = static_cast<uint8_t>(std::min<uint>(i->prod_level * 2, PRODLEVEL_MAXIMUM));
							}
							break;

						case Editability::Rate:
							if (decrease) {
								if (i->produced[line].rate <= 0) return;
								i->produced[line].rate = std::max(i->produced[line].rate / 2, 0);
							} else {
								if (i->produced[line].rate >= 255) return;
								/* a zero production industry is unlikely to give anything but zero, so push it a little bit */
								int new_prod = i->produced[line].rate == 0 ? 1 : i->produced[line].rate * 2;
								i->produced[line].rate = ClampTo<uint8_t>(new_prod);
							}
							break;

						default: NOT_REACHED();
					}

					UpdateIndustryProduction(i);
					this->SetDirty();
					this->SetTimeout();
					this->clicked_line = line;
					this->clicked_button = (decrease ^ rtl) ? 1 : 2;
				} else if (r.Indent(SETTING_BUTTON_WIDTH + WidgetDimensions::scaled.hsep_normal, rtl).Contains(pt)) {
					/* clicked the text */
					this->editbox_line = line;
					switch (this->editable) {
						case Editability::Multiplier:
							ShowQueryString(GetString(STR_JUST_INT, RoundDivSU(i->prod_level * 100, PRODLEVEL_DEFAULT)), STR_CONFIG_GAME_PRODUCTION_LEVEL, 10, this, CS_ALPHANUMERAL, {});
							break;

						case Editability::Rate: {
							const CargoType cargo = i->Produced()[line].cargo;
							const uint64_t full_crew = PeepFullCrewDay(i, line);
							const auto [figure, decimals] = CargoDisplayAmount(cargo, full_crew);
							ShowQueryString(TypedDecimal(figure, decimals), GetEncodedString(STR_INDUSTRY_VIEW_PRODUCTION_QUERY, cargo, full_crew), 12, this, CS_NUMERAL_DECIMAL, {});
							break;
						}

						default: NOT_REACHED();
					}
				}
				break;
			}

			case WID_IV_PEOPLE: ShowPeepListWindow(IndustryPeoplePlace(Industry::Get(this->window_number))); break;

			case WID_IV_GOTO: {
				Industry *i = Industry::Get(this->window_number);
				if (_ctrl_pressed) {
					ShowExtraViewportWindow(i->location.GetCenterTile());
				} else {
					ScrollMainWindowToTile(i->location.GetCenterTile());
				}
				break;
			}

			case WID_IV_DISPLAY: {
				Industry *i = Industry::Get(this->window_number);
				ShowIndustryCargoesWindow(i->type);
				break;
			}

			case WID_IV_GRAPH:
				ShowIndustryProductionGraph(this->window_number);
				break;
		}
	}

	void OnTimeout() override
	{
		this->clicked_line = CCL_NONE;
		this->clicked_button = 0;
		this->SetDirty();
	}

	void OnResize() override
	{
		if (this->viewport != nullptr) {
			NWidgetViewport *nvp = this->GetWidget<NWidgetViewport>(WID_IV_VIEWPORT);
			nvp->UpdateViewportCoordinates(this);

			ScrollWindowToTile(Industry::Get(this->window_number)->location.GetCenterTile(), this, true); // Re-center viewport.
		}
	}

	void OnMouseWheel(int wheel, WidgetID widget) override
	{
		if (widget != WID_IV_VIEWPORT) return;
		if (_settings_client.gui.scrollwheel_scrolling != ScrollWheelScrolling::Off) {
			DoZoomInOutWindow(wheel < 0 ? ZOOM_IN : ZOOM_OUT, this);
		}
	}

	void OnQueryTextFinished(std::optional<std::string> str) override
	{
		if (!str.has_value() || str->empty()) return;

		Industry *i = Industry::Get(this->window_number);
		switch (this->editbox_line) {
			case CCL_NONE: NOT_REACHED();

			case CCL_MULTIPLIER: {
				auto value = ParseInteger(*str, 10, true);
				if (!value.has_value()) return;
				i->prod_level = ClampU(RoundDivSU(*value * PRODLEVEL_DEFAULT, 100), PRODLEVEL_MINIMUM, PRODLEVEL_MAXIMUM);
				break;
			}

			default: {
				const std::string typed = str_replace_wchar(*str, GetDecimalSeparatorChar(), '.');
				const double figure = std::atof(typed.c_str());
				const uint64_t units = CargoAmountOfDisplay(i->Produced()[this->editbox_line].cargo, figure);
				i->produced[this->editbox_line].rate = PeepRateForDay(i, this->editbox_line, units);
				break;
			}
		}
		UpdateIndustryProduction(i);
		this->SetDirty();
	}

	/**
	 * Some data on this window has become invalid.
	 * @param data Information about the changed data.
	 * @param gui_scope Whether the call is done from GUI scope. You may not do everything when not in GUI scope. See #InvalidateWindowData() for details.
	 */
	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		const Industry *i = Industry::Get(this->window_number);
		if (IsProductionAlterable(i)) {
			const IndustrySpec *ind = GetIndustrySpec(i->type);
			this->editable = ind->UsesOriginalEconomy() ? Editability::Multiplier : Editability::Rate;
		} else {
			this->editable = Editability::None;
		}
	}

	bool IsNewGRFInspectable() const override
	{
		return ::IsNewGRFInspectable(GrfSpecFeature::Industries, this->window_number);
	}

	void ShowNewGRFInspectWindow() const override
	{
		::ShowNewGRFInspectWindow(GrfSpecFeature::Industries, this->window_number);
	}
};

static void UpdateIndustryProduction(Industry *i)
{
	const IndustrySpec *indspec = GetIndustrySpec(i->type);
	if (indspec->UsesOriginalEconomy()) i->RecomputeProductionMultipliers();
	if (IsFieldFarm(i)) SetFarmRatesByHand(i);

	for (size_t slot = 0; slot < i->Produced().size(); slot++) {
		i->Produced()[slot].history[LAST_MONTH].production = PeepLastMonthProduction(i, slot);
	}
}

/** Widget definition of the view industry gui */
static constexpr std::initializer_list<NWidgetPart> _nested_industry_view_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Cream),
		NWidget(WWT_CAPTION, Colours::Cream, WID_IV_CAPTION),
		NWidget(WWT_PUSHIMGBTN, Colours::Cream, WID_IV_PEOPLE), SetAspect(WidgetDimensions::ASPECT_LOCATION), SetSpriteTip(SPR_CARGO_PASSENGERS, STR_PEEP_LIST_OPEN_TOOLTIP),
		NWidget(WWT_PUSHIMGBTN, Colours::Cream, WID_IV_GOTO), SetAspect(WidgetDimensions::ASPECT_LOCATION), SetSpriteTip(SPR_GOTO_LOCATION, STR_INDUSTRY_VIEW_LOCATION_TOOLTIP),
		NWidget(WWT_DEBUGBOX, Colours::Cream),
		NWidget(WWT_SHADEBOX, Colours::Cream),
		NWidget(WWT_DEFSIZEBOX, Colours::Cream),
		NWidget(WWT_STICKYBOX, Colours::Cream),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Cream),
		NWidget(WWT_INSET, Colours::Cream), SetPadding(2, 2, 2, 2),
			NWidget(NWID_VIEWPORT, Colours::Invalid, WID_IV_VIEWPORT), SetMinimalSize(254, 86), SetFill(1, 0), SetResize(1, 1),
		EndContainer(),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Cream, WID_IV_INFO), SetMinimalSize(260, 0), SetMinimalTextLines(2, WidgetDimensions::unscaled.framerect.Vertical()), SetResize(1, 0),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PUSHTXTBTN, Colours::Cream, WID_IV_DISPLAY), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_INDUSTRY_DISPLAY_CHAIN, STR_INDUSTRY_DISPLAY_CHAIN_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Cream, WID_IV_GRAPH), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_INDUSTRY_VIEW_CARGO_GRAPH, STR_INDUSTRY_VIEW_CARGO_GRAPH_TOOLTIP),
		NWidget(WWT_RESIZEBOX, Colours::Cream),
	EndContainer(),
};

/** Window definition of the view industry gui */
static WindowDesc _industry_view_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "view_industry", 260, 120,
	WindowClass::IndustryView, WindowClass::None,
	{},
	_nested_industry_view_widgets
);

void ShowIndustryViewWindow(IndustryID industry)
{
	AllocateWindowDescFront<IndustryViewWindow>(_industry_view_desc, industry);
}

/** Widget definition of the industry directory gui */
static constexpr std::initializer_list<NWidgetPart> _nested_industry_directory_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_ID_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(NWID_VERTICAL),
			NWidget(NWID_HORIZONTAL),
				NWidget(WWT_TEXTBTN, Colours::Brown, WID_ID_DROPDOWN_ORDER), SetStringTip(STR_BUTTON_SORT_BY, STR_TOOLTIP_SORT_ORDER),
				NWidget(WWT_DROPDOWN, Colours::Brown, WID_ID_DROPDOWN_CRITERIA), SetToolTip(STR_TOOLTIP_SORT_CRITERIA),
				NWidget(WWT_EDITBOX, Colours::Brown, WID_ID_FILTER), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_LIST_FILTER_OSKTITLE, STR_LIST_FILTER_TOOLTIP),
			EndContainer(),
			NWidget(NWID_HORIZONTAL),
				NWidget(WWT_DROPDOWN, Colours::Brown, WID_ID_FILTER_BY_ACC_CARGO), SetMinimalSize(225, 12), SetFill(0, 1), SetToolTip(STR_TOOLTIP_FILTER_CRITERIA),
				NWidget(WWT_DROPDOWN, Colours::Brown, WID_ID_FILTER_BY_PROD_CARGO), SetMinimalSize(225, 12), SetFill(0, 1), SetToolTip(STR_TOOLTIP_FILTER_CRITERIA),
				NWidget(WWT_PANEL, Colours::Brown), SetResize(1, 0), EndContainer(),
			EndContainer(),
			NWidget(WWT_PANEL, Colours::Brown, WID_ID_INDUSTRY_LIST), SetToolTip(STR_INDUSTRY_DIRECTORY_LIST_TOOLTIP), SetResize(1, 1), SetScrollbar(WID_ID_VSCROLLBAR),
			EndContainer(),
		EndContainer(),
		NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_ID_VSCROLLBAR),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(NWID_HSCROLLBAR, Colours::Brown, WID_ID_HSCROLLBAR),
		NWidget(WWT_RESIZEBOX, Colours::Brown),
	EndContainer(),
};

typedef GUIList<const Industry *, const CargoType &, const std::pair<CargoType, CargoType> &> GUIIndustryList;

/** Cargo filter functions */
/**
 * Check whether an industry accepts and produces a certain cargo pair.
 * @param industry The industry whose cargoes will being checked.
 * @param cargoes The accepted and produced cargo pair to look for.
 * @return bool Whether the given cargoes accepted and produced by the industry.
 */
static bool CargoFilter(const Industry * const *industry, const std::pair<CargoType, CargoType> &cargoes)
{
	auto accepted_cargo = cargoes.first;
	auto produced_cargo = cargoes.second;

	bool accepted_cargo_matches;

	switch (accepted_cargo) {
		case CargoFilterCriteria::CF_ANY:
			accepted_cargo_matches = true;
			break;

		case CargoFilterCriteria::CF_NONE:
			accepted_cargo_matches = !(*industry)->IsCargoAccepted();
			break;

		default:
			accepted_cargo_matches = (*industry)->IsCargoAccepted(accepted_cargo);
			break;
	}

	bool produced_cargo_matches;

	switch (produced_cargo) {
		case CargoFilterCriteria::CF_ANY:
			produced_cargo_matches = true;
			break;

		case CargoFilterCriteria::CF_NONE:
			produced_cargo_matches = !(*industry)->IsCargoProduced();
			break;

		default:
			produced_cargo_matches = (*industry)->IsCargoProduced(produced_cargo);
			break;
	}

	return accepted_cargo_matches && produced_cargo_matches;
}

static GUIIndustryList::FilterFunction * const _industry_filter_funcs[] = { &CargoFilter };

/**
 * The list of industries.
 */
class IndustryDirectoryWindow : public Window {
protected:
	/* Runtime saved values */
	static Listing last_sorting;

	/** Strings describing how industries are sorted. */
	static inline const StringID sorter_names[] = {
		STR_SORT_BY_NAME,
		STR_SORT_BY_TYPE,
		STR_SORT_BY_PRODUCTION,
		STR_SORT_BY_TRANSPORTED,
	};
	static const std::initializer_list<GUIIndustryList::SortFunction * const> sorter_funcs; ///< Functions to sort industries.

	GUIIndustryList industries{IndustryDirectoryWindow::produced_cargo_filter};
	Scrollbar *vscroll{};
	Scrollbar *hscroll{};

	CargoType produced_cargo_filter_criteria{}; ///< Selected produced cargo filter index
	CargoType accepted_cargo_filter_criteria{}; ///< Selected accepted cargo filter index
	static CargoType produced_cargo_filter;

	const int MAX_FILTER_LENGTH = 16; ///< The max length of the filter, in chars
	StringFilter string_filter{}; ///< Filter for industries
	QueryString industry_editbox; ///< Filter editbox

	/** Ways to sort industries. */
	enum class SorterType : uint8_t {
		ByName, ///< Sorter type to sort by name
		ByType, ///< Sorter type to sort by type
		ByProduction, ///< Sorter type to sort by production amount
		ByTransported, ///< Sorter type to sort by transported percentage
	};

	/**
	 * Set produced cargo filter for the industry list.
	 * @param cargo_type The cargo to be set
	 */
	void SetProducedCargoFilter(CargoType cargo_type)
	{
		if (this->produced_cargo_filter_criteria != cargo_type) {
			this->produced_cargo_filter_criteria = cargo_type;
			/* deactivate filter if criteria is 'Show All', activate it otherwise */
			bool is_filtering_necessary = this->produced_cargo_filter_criteria != CargoFilterCriteria::CF_ANY || this->accepted_cargo_filter_criteria != CargoFilterCriteria::CF_ANY;

			this->industries.SetFilterState(is_filtering_necessary);
			this->industries.SetFilterType(0);
			this->industries.ForceRebuild();
		}
	}

	/**
	 * Set accepted cargo filter for the industry list.
	 * @param cargo_type The cargo to be set
	 */
	void SetAcceptedCargoFilter(CargoType cargo_type)
	{
		if (this->accepted_cargo_filter_criteria != cargo_type) {
			this->accepted_cargo_filter_criteria = cargo_type;
			/* deactivate filter if criteria is 'Show All', activate it otherwise */
			bool is_filtering_necessary = this->produced_cargo_filter_criteria != CargoFilterCriteria::CF_ANY || this->accepted_cargo_filter_criteria != CargoFilterCriteria::CF_ANY;

			this->industries.SetFilterState(is_filtering_necessary);
			this->industries.SetFilterType(0);
			this->industries.ForceRebuild();
		}
	}

	StringID GetCargoFilterLabel(CargoType cargo_type) const
	{
		switch (cargo_type) {
			case CargoFilterCriteria::CF_ANY: return STR_INDUSTRY_DIRECTORY_FILTER_ALL_TYPES;
			case CargoFilterCriteria::CF_NONE: return STR_INDUSTRY_DIRECTORY_FILTER_NONE;
			default: return CargoSpec::Get(cargo_type)->name;
		}
	}

	/**
	 * Populate the filter list and set the cargo filter criteria.
	 */
	void SetCargoFilterArray()
	{
		this->produced_cargo_filter_criteria = CargoFilterCriteria::CF_ANY;
		this->accepted_cargo_filter_criteria = CargoFilterCriteria::CF_ANY;

		this->industries.SetFilterFuncs(_industry_filter_funcs);

		bool is_filtering_necessary = this->produced_cargo_filter_criteria != CargoFilterCriteria::CF_ANY || this->accepted_cargo_filter_criteria != CargoFilterCriteria::CF_ANY;

		this->industries.SetFilterState(is_filtering_necessary);
	}

	/**
	 * Get the width needed to draw the longest industry line.
	 * @return Returns width of the longest industry line, including padding.
	 */
	uint GetIndustryListWidth() const
	{
		uint width = this->hscroll->GetCount();
		auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->industries);
		for (auto it = first; it != last; ++it) {
			width = std::max(width, GetStringBoundingBox(this->GetIndustryString(*it)).width);
		}
		return width;
	}

	/** (Re)Build industries list */
	void BuildSortIndustriesList()
	{
		if (this->industries.NeedRebuild()) {
			this->industries.clear();
			this->industries.reserve(Industry::GetNumItems());

			for (const Industry *i : Industry::Iterate()) {
				if (this->string_filter.IsEmpty()) {
					this->industries.push_back(i);
					continue;
				}
				this->string_filter.ResetState();
				this->string_filter.AddLine(i->GetCachedName());
				if (this->string_filter.GetState()) this->industries.push_back(i);
			}

			this->industries.RebuildDone();

			auto filter = std::make_pair(this->accepted_cargo_filter_criteria, this->produced_cargo_filter_criteria);

			this->industries.Filter(filter);

			this->vscroll->SetCount(this->industries.size()); // Update scrollbar as well.
		}

		IndustryDirectoryWindow::produced_cargo_filter = this->produced_cargo_filter_criteria;
		this->industries.Sort();

		this->SetDirty();
	}

	/**
	 * Returns percents of cargo transported if industry produces this cargo, else -1
	 *
	 * @param p Industry produced cargo
	 * @return percents of cargo transported, or -1 if industry doesn't use this cargo slot
	 */
	static inline int GetCargoTransportedPercentsIfValid(const Industry::ProducedCargo &p)
	{
		if (p.cargo == INVALID_CARGO) return -1;
		return ToPercent8(p.history[LAST_MONTH].PctTransported());
	}

	/**
	 * Returns value representing industry's transported cargo
	 *  percentage for industry sorting
	 *
	 * @param i industry to check
	 * @return value used for sorting
	 */
	static int GetCargoTransportedSortValue(const Industry *i)
	{
		CargoType filter = IndustryDirectoryWindow::produced_cargo_filter;
		if (filter == CargoFilterCriteria::CF_NONE) return 0;

		int percentage = 0, produced_cargo_count = 0;
		for (auto &p : i->Produced()) {
			if (filter == CargoFilterCriteria::CF_ANY) {
				int transported = GetCargoTransportedPercentsIfValid(p);
				if (transported != -1) {
					produced_cargo_count++;
					percentage += transported;
				}
				if (produced_cargo_count == 0 && &p == &i->produced[i->produced_cargo_count - 1] && percentage == 0) {
					return transported;
				}
			} else if (filter == p.cargo) {
				return GetCargoTransportedPercentsIfValid(p);
			}
		}

		if (produced_cargo_count == 0) return percentage;
		return percentage / produced_cargo_count;
	}

	/** Sort industries by name. @copydoc GUIList::SorterWithFilter */
	static bool IndustryNameSorter(const Industry * const &a, const Industry * const &b, [[maybe_unused]] const CargoType &filter)
	{
		int r = StrNaturalCompare(a->GetCachedName(), b->GetCachedName()); // Sort by name (natural sorting).
		if (r == 0) return a->index < b->index;
		return r < 0;
	}

	/** Sort industries by type and name. @copydoc GUIList::SorterWithFilter */
	static bool IndustryTypeSorter(const Industry * const &a, const Industry * const &b, const CargoType &filter)
	{
		int it_a = 0;
		while (it_a != NUM_INDUSTRYTYPES && a->type != _sorted_industry_types[it_a]) it_a++;
		int it_b = 0;
		while (it_b != NUM_INDUSTRYTYPES && b->type != _sorted_industry_types[it_b]) it_b++;
		int r = it_a - it_b;
		return (r == 0) ? IndustryNameSorter(a, b, filter) : r < 0;
	}

	/** Sort industries by production and name. @copydoc GUIList::SorterWithFilter */
	static bool IndustryProductionSorter(const Industry * const &a, const Industry * const &b, const CargoType &filter)
	{
		if (filter == CargoFilterCriteria::CF_NONE) return IndustryTypeSorter(a, b, filter);

		uint prod_a = 0, prod_b = 0;
		if (filter == CargoFilterCriteria::CF_ANY) {
			for (const auto &pa : a->Produced()) {
				if (pa.cargo != INVALID_CARGO) prod_a += pa.history[LAST_MONTH].production;
			}
			for (const auto &pb : b->Produced()) {
				if (pb.cargo != INVALID_CARGO) prod_b += pb.history[LAST_MONTH].production;
			}
		} else {
			int index_a = a->GetCargoProducedIndex(filter);
			if (index_a >= 0) prod_a = a->produced[index_a].history[LAST_MONTH].production;
			int index_b = b->GetCargoProducedIndex(filter);
			if (index_b >= 0) prod_b = b->produced[index_b].history[LAST_MONTH].production;
		}
		int r = prod_a - prod_b;

		return (r == 0) ? IndustryTypeSorter(a, b, filter) : r < 0;
	}

	/** Sort industries by transported cargo and name. @copydoc GUIList::SorterWithFilter */
	static bool IndustryTransportedCargoSorter(const Industry * const &a, const Industry * const &b, const CargoType &filter)
	{
		int r = GetCargoTransportedSortValue(a) - GetCargoTransportedSortValue(b);
		return (r == 0) ? IndustryNameSorter(a, b, filter) : r < 0;
	}

	StringID GetStringForNumCargo(size_t count) const
	{
		switch (count) {
			case 0: return STR_INDUSTRY_DIRECTORY_ITEM_NOPROD;
			case 1: return STR_INDUSTRY_DIRECTORY_ITEM_PROD1;
			case 2: return STR_INDUSTRY_DIRECTORY_ITEM_PROD2;
			case 3: return STR_INDUSTRY_DIRECTORY_ITEM_PROD3;
			default: return STR_INDUSTRY_DIRECTORY_ITEM_PRODMORE;
		}
	}

	/**
	 * Get the StringID to draw and set the appropriate DParams.
	 * @param i the industry to get the StringID of.
	 * @return the StringID.
	 */
	std::string GetIndustryString(const Industry *i) const
	{
		const IndustrySpec *indsp = GetIndustrySpec(i->type);

		/* Get industry productions (CargoType, production, suffix, transported) */
		struct CargoInfo {
			CargoType cargo_type; ///< Cargo type.
			uint32_t production;  ///< Production last month.
			uint transported;     ///< Percent transported last month.
			std::string suffix;   ///< Cargo suffix.

			CargoInfo(CargoType cargo_type, uint32_t production, uint transported, std::string &&suffix) : cargo_type(cargo_type), production(production), transported(transported), suffix(std::move(suffix)) {}
		};
		std::vector<CargoInfo> cargos;

		for (const auto &p : i->Produced()) {
			if (p.cargo == INVALID_CARGO) continue;
			CargoSuffix cargo_suffix;
			GetCargoSuffix(CargoSuffixDirection::Out, CargoSuffixType::Directory, i, i->type, indsp, p.cargo, &p - i->produced.get(), cargo_suffix);
			cargos.emplace_back(p.cargo, p.history[LAST_MONTH].production, ToPercent8(p.history[LAST_MONTH].PctTransported()), std::move(cargo_suffix.text));
		}

		switch (static_cast<IndustryDirectoryWindow::SorterType>(this->industries.SortType())) {
			case IndustryDirectoryWindow::SorterType::ByName:
			case IndustryDirectoryWindow::SorterType::ByType:
			case IndustryDirectoryWindow::SorterType::ByProduction:
				/* Sort by descending production, then descending transported */
				std::sort(cargos.begin(), cargos.end(), [](const CargoInfo &a, const CargoInfo &b) {
					if (a.production != b.production) return a.production > b.production;
					return a.transported > b.transported;
				});
				break;

			case IndustryDirectoryWindow::SorterType::ByTransported:
				/* Sort by descending transported, then descending production */
				std::sort(cargos.begin(), cargos.end(), [](const CargoInfo &a, const CargoInfo &b) {
					if (a.transported != b.transported) return a.transported > b.transported;
					return a.production > b.production;
				});
				break;
		}

		/* If the produced cargo filter is active then move the filtered cargo to the beginning of the list,
		 * because this is the one the player interested in, and that way it is not hidden in the 'n' more cargos */
		const CargoType cargo_type = this->produced_cargo_filter_criteria;
		if (cargo_type != CargoFilterCriteria::CF_ANY && cargo_type != CargoFilterCriteria::CF_NONE) {
			auto filtered_ci = std::ranges::find(cargos, cargo_type, &CargoInfo::cargo_type);
			if (filtered_ci != cargos.end()) {
				std::rotate(cargos.begin(), filtered_ci, filtered_ci + 1);
			}
		}

		static constexpr size_t MAX_DISPLAYED_CARGOES = 3;
		std::array<StringParameter, 2 + 5 * MAX_DISPLAYED_CARGOES> params{};
		auto it = params.begin();

		/* Industry name */
		*it++ = i->index;

		/* Display first MAX_DISPLAYED_CARGOES cargoes */
		for (CargoInfo &ci : cargos | std::views::take(MAX_DISPLAYED_CARGOES)) {
			*it++ = STR_INDUSTRY_DIRECTORY_ITEM_DAILY;
			*it++ = ci.cargo_type;
			*it++ = PeepDayOfLastMonth(ci.production);
			*it++ = std::move(ci.suffix);
			*it++ = ci.transported;
		}

		/* Undisplayed cargos if any */
		if (std::size(cargos) > MAX_DISPLAYED_CARGOES) *it++ = std::size(cargos) - MAX_DISPLAYED_CARGOES;

		return GetStringWithArgs(GetStringForNumCargo(std::size(cargos)), {params.begin(), it});
	}

public:
	IndustryDirectoryWindow(WindowDesc &desc, WindowNumber) : Window(desc), industry_editbox(MAX_FILTER_LENGTH * MAX_CHAR_LENGTH, MAX_FILTER_LENGTH)
	{
		this->invalidation_policy = WindowInvalidationPolicy::NoQueue;

		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_ID_VSCROLLBAR);
		this->hscroll = this->GetScrollbar(WID_ID_HSCROLLBAR);

		this->industries.SetListing(this->last_sorting);
		this->industries.SetSortFuncs(IndustryDirectoryWindow::sorter_funcs);
		this->industries.ForceRebuild();

		this->FinishInitNested(0);

		this->BuildSortIndustriesList();

		this->querystrings[WID_ID_FILTER] = &this->industry_editbox;
		this->industry_editbox.cancel_button = QueryString::ACTION_CLEAR;
	}

	void Close(int data = 0) override
	{
		this->last_sorting = this->industries.GetListing();
		this->Window::Close();
	}

	void OnInit() override
	{
		this->SetCargoFilterArray();
		this->hscroll->SetCount(0);
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		switch (widget) {
			case WID_ID_CAPTION:
				return GetString(STR_INDUSTRY_DIRECTORY_CAPTION, this->vscroll->GetCount(), Industry::GetNumItems());

			case WID_ID_DROPDOWN_CRITERIA:
				return GetString(IndustryDirectoryWindow::sorter_names[this->industries.SortType()]);

			case WID_ID_FILTER_BY_ACC_CARGO:
				return GetString(STR_INDUSTRY_DIRECTORY_ACCEPTED_CARGO_FILTER, this->GetCargoFilterLabel(this->accepted_cargo_filter_criteria));

			case WID_ID_FILTER_BY_PROD_CARGO:
				return GetString(STR_INDUSTRY_DIRECTORY_PRODUCED_CARGO_FILTER, this->GetCargoFilterLabel(this->produced_cargo_filter_criteria));

			default:
				return this->Window::GetWidgetString(widget, stringid);
		}
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		switch (widget) {
			case WID_ID_DROPDOWN_ORDER:
				this->DrawSortButton(widget, this->industries.IsDescSortOrder());
				break;

			case WID_ID_INDUSTRY_LIST: {
				Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);

				/* Setup a clipping rectangle... */
				DrawPixelInfo tmp_dpi;
				if (!FillDrawPixelInfo(&tmp_dpi, ir)) return;
				/* ...but keep coordinates relative to the window. */
				tmp_dpi.left += ir.left;
				tmp_dpi.top += ir.top;

				AutoRestoreBackup dpi_backup(_cur_dpi, &tmp_dpi);

				ir = ScrollRect(ir, *this->hscroll, 1);

				if (this->industries.empty()) {
					DrawString(ir, STR_INDUSTRY_DIRECTORY_NONE);
					break;
				}
				const CargoType acf_cargo_type = this->accepted_cargo_filter_criteria;
				auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->industries);
				for (auto it = first; it != last; ++it) {
					ExtendedTextColour tc{TextColour::FromString};
					if (acf_cargo_type != CargoFilterCriteria::CF_ANY && acf_cargo_type != CargoFilterCriteria::CF_NONE) {
						Industry *ind = const_cast<Industry *>(*it);
						if (IndustryTemporarilyRefusesCargo(ind, acf_cargo_type)) {
							tc = ExtendedTextColour{TextColour::Grey, ExtendedTextColourFlag::Forced};
						}
					}
					DrawString(ir, this->GetIndustryString(*it), tc);

					ir.top += this->resize.step_height;
				}
				break;
			}
		}
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_ID_DROPDOWN_ORDER: {
				Dimension d = GetStringBoundingBox(this->GetWidget<NWidgetCore>(widget)->GetString());
				d.width += padding.width + Window::SortButtonWidth() * 2; // Doubled since the string is centred and it also looks better.
				d.height += padding.height;
				size = maxdim(size, d);
				break;
			}

			case WID_ID_DROPDOWN_CRITERIA: {
				Dimension d = GetStringListBoundingBox(IndustryDirectoryWindow::sorter_names);
				d.width += padding.width;
				d.height += padding.height;
				size = maxdim(size, d);
				break;
			}

			case WID_ID_INDUSTRY_LIST: {
				Dimension d = GetStringBoundingBox(STR_INDUSTRY_DIRECTORY_NONE);
				fill.height = resize.height = d.height;
				d.height *= 5;
				d.width += padding.width;
				d.height += padding.height;
				size = maxdim(size, d);
				break;
			}
		}
	}

	DropDownList BuildCargoDropDownList() const
	{
		DropDownList list;

		/* Add item for disabling filtering. */
		list.push_back(MakeDropDownListStringItem(this->GetCargoFilterLabel(CargoFilterCriteria::CF_ANY), CargoFilterCriteria::CF_ANY));
		/* Add item for industries not producing anything, e.g. power plants */
		list.push_back(MakeDropDownListStringItem(this->GetCargoFilterLabel(CargoFilterCriteria::CF_NONE), CargoFilterCriteria::CF_NONE));

		/* Add cargos */
		for (const CargoSpec *cs : _sorted_standard_cargo_specs) {
			list.push_back(MakeDropDownListCargoItem(cs));
		}

		return list;
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_ID_DROPDOWN_ORDER:
				this->industries.ToggleSortOrder();
				this->SetDirty();
				break;

			case WID_ID_DROPDOWN_CRITERIA:
				ShowDropDownMenu(this, IndustryDirectoryWindow::sorter_names, this->industries.SortType(), WID_ID_DROPDOWN_CRITERIA, 0, 0);
				break;

			case WID_ID_FILTER_BY_ACC_CARGO: { // Cargo filter dropdown
				static std::string acc_cargo_filter;
				ShowDropDownList(this, this->BuildCargoDropDownList(), this->accepted_cargo_filter_criteria, widget, 0, DropDownOption::Filterable, &acc_cargo_filter);
				break;
			}

			case WID_ID_FILTER_BY_PROD_CARGO: { // Cargo filter dropdown
				static std::string prod_cargo_filter;
				ShowDropDownList(this, this->BuildCargoDropDownList(), this->produced_cargo_filter_criteria, widget, 0, DropDownOption::Filterable, &prod_cargo_filter);
				break;
			}

			case WID_ID_INDUSTRY_LIST: {
				auto it = this->vscroll->GetScrolledItemFromWidget(this->industries, pt.y, this, WID_ID_INDUSTRY_LIST, WidgetDimensions::scaled.framerect.top);
				if (it != this->industries.end()) {
					if (_ctrl_pressed) {
						ShowExtraViewportWindow((*it)->location.tile);
					} else {
						ScrollMainWindowToTile((*it)->location.tile);
					}
				}
				break;
			}
		}
	}

	void OnDropdownSelect(WidgetID widget, int index, int) override
	{
		switch (widget) {
			case WID_ID_DROPDOWN_CRITERIA: {
				if (this->industries.SortType() != index) {
					this->industries.SetSortType(index);
					this->BuildSortIndustriesList();
				}
				break;
			}

			case WID_ID_FILTER_BY_ACC_CARGO: {
				this->SetAcceptedCargoFilter(static_cast<CargoType>(index));
				this->BuildSortIndustriesList();
				break;
			}

			case WID_ID_FILTER_BY_PROD_CARGO: {
				this->SetProducedCargoFilter(static_cast<CargoType>(index));
				this->BuildSortIndustriesList();
				break;
			}
		}
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_ID_INDUSTRY_LIST, WidgetDimensions::scaled.framerect.Vertical());
		this->hscroll->SetCapacityFromWidget(this, WID_ID_INDUSTRY_LIST, WidgetDimensions::scaled.framerect.Horizontal());
	}

	void OnEditboxChanged(WidgetID wid) override
	{
		if (wid == WID_ID_FILTER) {
			this->string_filter.SetFilterTerm(this->industry_editbox.text.GetText());
			this->InvalidateData(IDIWD_FORCE_REBUILD);
		}
	}

	void OnPaint() override
	{
		if (this->industries.NeedRebuild()) this->BuildSortIndustriesList();
		this->hscroll->SetCount(this->GetIndustryListWidth());
		this->DrawWidgets();
	}

	void OnHundredthTick() override
	{
		this->industries.ForceResort();
		this->BuildSortIndustriesList();
	}

	/**
	 * Some data on this window has become invalid.
	 * @param data Information about the changed data.
	 * @param gui_scope Whether the call is done from GUI scope. You may not do everything when not in GUI scope. See #InvalidateWindowData() for details.
	 */
	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		switch (data) {
			case IDIWD_FORCE_REBUILD:
				/* This needs to be done in command-scope to enforce rebuilding before resorting invalid data */
				this->industries.ForceRebuild();
				break;

			case IDIWD_PRODUCTION_CHANGE:
				if (this->industries.SortType() == 2) this->industries.ForceResort();
				break;

			default:
				this->industries.ForceResort();
				break;
		}
	}

	static inline HotkeyList hotkeys {"industrydirectory", {
		Hotkey('F', "focus_filter_box", WID_ID_FILTER),
	}};
};

Listing IndustryDirectoryWindow::last_sorting = {false, 0};

/* Available station sorting functions. */
const std::initializer_list<GUIIndustryList::SortFunction * const> IndustryDirectoryWindow::sorter_funcs = {
	&IndustryNameSorter,
	&IndustryTypeSorter,
	&IndustryProductionSorter,
	&IndustryTransportedCargoSorter
};

CargoType IndustryDirectoryWindow::produced_cargo_filter = CargoFilterCriteria::CF_ANY;


/** Window definition of the industry directory gui */
static WindowDesc _industry_directory_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "list_industries", 428, 190,
	WindowClass::IndustryDirectory, WindowClass::None,
	{},
	_nested_industry_directory_widgets,
	&IndustryDirectoryWindow::hotkeys
);

void ShowIndustryDirectory()
{
	AllocateWindowDescFront<IndustryDirectoryWindow>(_industry_directory_desc, 0);
}

/** Widgets of the industry cargoes window. */
static constexpr std::initializer_list<NWidgetPart> _nested_industry_cargoes_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_IC_CAPTION),
		NWidget(WWT_DEBUGBOX, Colours::Brown),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(NWID_VERTICAL),
			NWidget(WWT_PANEL, Colours::Brown, WID_IC_PANEL), SetResize(1, 10), SetScrollbar(WID_IC_SCROLLBAR), EndContainer(),
			NWidget(NWID_HORIZONTAL),
				NWidget(NWID_BUTTON_DROPDOWN, Colours::Brown, WID_IC_NOTIFY),
					SetStringTip(STR_INDUSTRY_CARGOES_NOTIFY_SMALLMAP, STR_INDUSTRY_CARGOES_NOTIFY_SMALLMAP_TOOLTIP),
				NWidget(WWT_PANEL, Colours::Brown), SetFill(1, 0), SetResize(0, 0), EndContainer(),
				NWidget(WWT_DROPDOWN, Colours::Brown, WID_IC_IND_DROPDOWN), SetFill(0, 0), SetResize(0, 0),
						SetStringTip(STR_INDUSTRY_CARGOES_SELECT_INDUSTRY, STR_INDUSTRY_CARGOES_SELECT_INDUSTRY_TOOLTIP),
				NWidget(WWT_DROPDOWN, Colours::Brown, WID_IC_CARGO_DROPDOWN), SetFill(0, 0), SetResize(0, 0),
						SetStringTip(STR_INDUSTRY_CARGOES_SELECT_CARGO, STR_INDUSTRY_CARGOES_SELECT_CARGO_TOOLTIP),
			EndContainer(),
		EndContainer(),
		NWidget(NWID_VERTICAL),
			NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_IC_SCROLLBAR),
			NWidget(WWT_RESIZEBOX, Colours::Brown),
		EndContainer(),
	EndContainer(),
};

/** Window description for the industry cargoes window. */
static WindowDesc _industry_cargoes_desc(__FILE__, __LINE__,
	WindowPosition::Automatic, "industry_cargoes", 300, 210,
	WindowClass::IndustryCargoes, WindowClass::None,
	{},
	_nested_industry_cargoes_widgets
);

/** Available types of field. */
enum class CargoesFieldType : uint8_t {
	Empty, ///< Empty field.
	SmallEmpty, ///< Empty small field (for the header).
	Industry, ///< Display industry.
	Cargo, ///< Display cargo connections.
	CargoLabel, ///< Display cargo labels.
	Header, ///< Header text.
};

static const uint MAX_CARGOES = 16; ///< Maximum number of cargoes carried in a #CargoesFieldType::Cargo field in #CargoesField.

/** Data about a single field in the #IndustryCargoesWindow panel. */
struct CargoesField {
	static int vert_inter_industry_space;
	static int blob_distance;

	static Dimension legend;
	static Dimension cargo_border;
	static Dimension cargo_line;
	static Dimension cargo_space;
	static Dimension cargo_stub;

	static const PixelColour INDUSTRY_LINE_COLOUR;
	static const PixelColour CARGO_LINE_COLOUR;

	static int small_height, normal_height;
	static int cargo_field_width;
	static int industry_width;
	static uint max_cargoes;

	using Cargoes = uint16_t;
	static_assert(std::numeric_limits<Cargoes>::digits >= MAX_CARGOES);

	CargoesFieldType type{}; ///< Type of field.
	union {
		struct {
			IndustryType ind_type; ///< Industry type (#NUM_INDUSTRYTYPES means 'houses').
			std::array<CargoType, MAX_CARGOES> other_produced; ///< Cargoes produced but not used in this figure.
			std::array<CargoType, MAX_CARGOES> other_accepted; ///< Cargoes accepted but not used in this figure.
		} industry; ///< Industry data (for #CargoesFieldType::Industry).
		struct {
			std::array<CargoType, MAX_CARGOES> vertical_cargoes; ///< Cargoes running from top to bottom (cargo type or #INVALID_CARGO).
			Cargoes supp_cargoes; ///< Cargoes in \c vertical_cargoes entering from the left.
			Cargoes cust_cargoes; ///< Cargoes in \c vertical_cargoes leaving to the right.
			uint8_t num_cargoes; ///< Number of cargoes.
			uint8_t top_end; ///< Stop at the top of the vertical cargoes.
			uint8_t bottom_end; ///< Stop at the bottom of the vertical cargoes.
		} cargo; ///< Cargo data (for #CargoesFieldType::Cargo).
		struct {
			std::array<CargoType, MAX_CARGOES> cargoes; ///< Cargoes to display (or #INVALID_CARGO).
			bool left_align; ///< Align all cargo texts to the left (else align to the right).
		} cargo_label;   ///< Label data (for #CargoesFieldType::CargoLabel).
		StringID header; ///< Header text (for #CargoesFieldType::Header).
	} u{}; ///< Data for each type.

	/**
	 * Make one of the empty fields (#CargoesFieldType::Empty or #CargoesFieldType::SmallEmpty).
	 * @param type Type of empty field.
	 */
	void MakeEmpty(CargoesFieldType type)
	{
		this->type = type;
	}

	/**
	 * Make an industry type field.
	 * @param ind_type Industry type (#NUM_INDUSTRYTYPES means 'houses').
	 * @note #other_accepted and #other_produced should be filled later.
	 */
	void MakeIndustry(IndustryType ind_type)
	{
		this->type = CargoesFieldType::Industry;
		this->u.industry.ind_type = ind_type;
		std::fill(std::begin(this->u.industry.other_accepted), std::end(this->u.industry.other_accepted), INVALID_CARGO);
		std::fill(std::begin(this->u.industry.other_produced), std::end(this->u.industry.other_produced), INVALID_CARGO);
	}

	/**
	 * Connect a cargo from an industry to the #CargoesFieldType::Cargo column.
	 * @param cargo Cargo to connect.
	 * @param producer Cargo is produced (if \c false, cargo is assumed to be accepted).
	 * @return Horizontal connection index, or \c -1 if not accepted at all.
	 */
	int ConnectCargo(CargoType cargo, bool producer)
	{
		assert(this->type == CargoesFieldType::Cargo);
		if (!IsValidCargoType(cargo)) return -1;

		/* Find the vertical cargo column carrying the cargo. */
		int column = -1;
		for (int i = 0; i < this->u.cargo.num_cargoes; i++) {
			if (cargo == this->u.cargo.vertical_cargoes[i]) {
				column = i;
				break;
			}
		}
		if (column < 0) return -1;

		if (producer) {
			assert(!HasBit(this->u.cargo.supp_cargoes, column));
			SetBit(this->u.cargo.supp_cargoes, column);
		} else {
			assert(!HasBit(this->u.cargo.cust_cargoes, column));
			SetBit(this->u.cargo.cust_cargoes, column);
		}
		return column;
	}

	/**
	 * Does this #CargoesFieldType::Cargo field have a horizontal connection?
	 * @return \c true if a horizontal connection exists, \c false otherwise.
	 */
	bool HasConnection()
	{
		assert(this->type == CargoesFieldType::Cargo);

		return this->u.cargo.supp_cargoes != 0 || this->u.cargo.cust_cargoes != 0;
	}

	/**
	 * Make a piece of cargo column.
	 * @param cargoes Span of #CargoType (may contain #INVALID_CARGO).
	 * @note #supp_cargoes and #cust_cargoes should be filled in later.
	 */
	void MakeCargo(const std::span<const CargoType> cargoes)
	{
		this->type = CargoesFieldType::Cargo;
		assert(std::size(cargoes) <= std::size(this->u.cargo.vertical_cargoes));
		auto insert = std::copy_if(std::begin(cargoes), std::end(cargoes), std::begin(this->u.cargo.vertical_cargoes), IsValidCargoType);
		this->u.cargo.num_cargoes = static_cast<uint8_t>(std::distance(std::begin(this->u.cargo.vertical_cargoes), insert));
		CargoTypeComparator comparator;
		std::sort(std::begin(this->u.cargo.vertical_cargoes), insert, comparator);
		std::fill(insert, std::end(this->u.cargo.vertical_cargoes), INVALID_CARGO);
		this->u.cargo.top_end = false;
		this->u.cargo.bottom_end = false;
		this->u.cargo.supp_cargoes = 0;
		this->u.cargo.cust_cargoes = 0;
	}

	/**
	 * Make a field displaying cargo type names.
	 * @param cargoes    Span of #CargoType (may contain #INVALID_CARGO).
	 * @param left_align ALign texts to the left (else to the right).
	 */
	void MakeCargoLabel(const std::span<const CargoType> cargoes, bool left_align)
	{
		this->type = CargoesFieldType::CargoLabel;
		assert(std::size(cargoes) <= std::size(this->u.cargo_label.cargoes));
		auto insert = std::copy(std::begin(cargoes), std::end(cargoes), std::begin(this->u.cargo_label.cargoes));
		std::fill(insert, std::end(this->u.cargo_label.cargoes), INVALID_CARGO);
		this->u.cargo_label.left_align = left_align;
	}

	/**
	 * Make a header above an industry column.
	 * @param textid Text to display.
	 */
	void MakeHeader(StringID textid)
	{
		this->type = CargoesFieldType::Header;
		this->u.header = textid;
	}

	/**
	 * For a #CargoesFieldType::Cargo, compute the left position of the left-most vertical cargo connection.
	 * @param xpos Left position of the field.
	 * @return Left position of the left-most vertical cargo column.
	 */
	int GetCargoBase(int xpos) const
	{
		assert(this->type == CargoesFieldType::Cargo);
		int n = this->u.cargo.num_cargoes;

		return xpos + cargo_field_width / 2 - (CargoesField::cargo_line.width * n + CargoesField::cargo_space.width * (n - 1)) / 2;
	}

	/**
	 * Draw the field.
	 * @param xpos Position of the left edge.
	 * @param ypos Position of the top edge.
	 */
	void Draw(int xpos, int ypos) const
	{
		switch (this->type) {
			case CargoesFieldType::Empty:
			case CargoesFieldType::SmallEmpty:
				break;

			case CargoesFieldType::Header:
				ypos += (small_height - GetCharacterHeight(FontSize::Normal)) / 2;
				DrawString(xpos, xpos + industry_width, ypos, this->u.header, TextColour::White, AlignmentH::Centre);
				break;

			case CargoesFieldType::Industry: {
				int ypos1 = ypos + vert_inter_industry_space / 2;
				int ypos2 = ypos + normal_height - 1 - vert_inter_industry_space / 2;
				int xpos2 = xpos + industry_width - 1;
				DrawRectOutline({xpos, ypos1, xpos2, ypos2}, INDUSTRY_LINE_COLOUR);
				ypos += (normal_height - GetCharacterHeight(FontSize::Normal)) / 2;
				if (this->u.industry.ind_type < NUM_INDUSTRYTYPES) {
					const IndustrySpec *indsp = GetIndustrySpec(this->u.industry.ind_type);
					DrawString(xpos, xpos2, ypos, indsp->name, TextColour::White, AlignmentH::Centre);

					/* Draw the industry legend. */
					int blob_left, blob_right;
					if (_current_text_dir == TD_RTL) {
						blob_right = xpos2 - blob_distance;
						blob_left  = blob_right - CargoesField::legend.width;
					} else {
						blob_left  = xpos + blob_distance;
						blob_right = blob_left + CargoesField::legend.width;
					}
					GfxFillRect(blob_left,     ypos2 - blob_distance - CargoesField::legend.height,     blob_right,     ypos2 - blob_distance,     PC_BLACK); // Border
					GfxFillRect(blob_left + 1, ypos2 - blob_distance - CargoesField::legend.height + 1, blob_right - 1, ypos2 - blob_distance - 1, indsp->map_colour);
				} else {
					DrawString(xpos, xpos2, ypos, STR_INDUSTRY_CARGOES_HOUSES, TextColour::FromString, AlignmentH::Centre);
				}

				/* Draw the other_produced/other_accepted cargoes. */
				std::span<const CargoType> other_right, other_left;
				if (_current_text_dir == TD_RTL) {
					other_right = this->u.industry.other_accepted;
					other_left  = this->u.industry.other_produced;
				} else {
					other_right = this->u.industry.other_produced;
					other_left  = this->u.industry.other_accepted;
				}
				ypos1 += CargoesField::cargo_border.height + (GetCharacterHeight(FontSize::Normal) - CargoesField::cargo_line.height) / 2;
				for (uint i = 0; i < CargoesField::max_cargoes; i++) {
					if (other_right[i] != INVALID_CARGO) {
						const CargoSpec *csp = CargoSpec::Get(other_right[i]);
						int xp = xpos + industry_width + CargoesField::cargo_stub.width;
						DrawHorConnection(xpos + industry_width, xp - 1, ypos1, csp);
						GfxDrawLine(xp, ypos1, xp, ypos1 + CargoesField::cargo_line.height - 1, CARGO_LINE_COLOUR);
					}
					if (other_left[i] != INVALID_CARGO) {
						const CargoSpec *csp = CargoSpec::Get(other_left[i]);
						int xp = xpos - CargoesField::cargo_stub.width;
						DrawHorConnection(xp + 1, xpos - 1, ypos1, csp);
						GfxDrawLine(xp, ypos1, xp, ypos1 + CargoesField::cargo_line.height - 1, CARGO_LINE_COLOUR);
					}
					ypos1 += GetCharacterHeight(FontSize::Normal) + CargoesField::cargo_space.height;
				}
				break;
			}

			case CargoesFieldType::Cargo: {
				int cargo_base = this->GetCargoBase(xpos);
				int top = ypos + (this->u.cargo.top_end ? vert_inter_industry_space / 2 + 1 : 0);
				int bot = ypos - (this->u.cargo.bottom_end ? vert_inter_industry_space / 2 + 1 : 0) + normal_height - 1;
				int colpos = cargo_base;
				for (int i = 0; i < this->u.cargo.num_cargoes; i++) {
					if (this->u.cargo.top_end) GfxDrawLine(colpos, top - 1, colpos + CargoesField::cargo_line.width - 1, top - 1, CARGO_LINE_COLOUR);
					if (this->u.cargo.bottom_end) GfxDrawLine(colpos, bot + 1, colpos + CargoesField::cargo_line.width - 1, bot + 1, CARGO_LINE_COLOUR);
					GfxDrawLine(colpos, top, colpos, bot, CARGO_LINE_COLOUR);
					colpos++;
					const CargoSpec *csp = CargoSpec::Get(this->u.cargo.vertical_cargoes[i]);
					GfxFillRect(colpos, top, colpos + CargoesField::cargo_line.width - 2, bot, csp->legend_colour, FillRectMode::Opaque);
					colpos += CargoesField::cargo_line.width - 2;
					GfxDrawLine(colpos, top, colpos, bot, CARGO_LINE_COLOUR);
					colpos += 1 + CargoesField::cargo_space.width;
				}

				Cargoes hor_left, hor_right;
				if (_current_text_dir == TD_RTL) {
					hor_left  = this->u.cargo.cust_cargoes;
					hor_right = this->u.cargo.supp_cargoes;
				} else {
					hor_left  = this->u.cargo.supp_cargoes;
					hor_right = this->u.cargo.cust_cargoes;
				}
				ypos += CargoesField::cargo_border.height + vert_inter_industry_space / 2 + (GetCharacterHeight(FontSize::Normal) - CargoesField::cargo_line.height) / 2;
				for (uint i = 0; i < MAX_CARGOES; i++) {
					if (HasBit(hor_left, i)) {
						int col = i;
						int dx = 0;
						const CargoSpec *csp = CargoSpec::Get(this->u.cargo.vertical_cargoes[col]);
						for (; col > 0; col--) {
							int lf = cargo_base + col * CargoesField::cargo_line.width + (col - 1) * CargoesField::cargo_space.width;
							DrawHorConnection(lf, lf + CargoesField::cargo_space.width - dx, ypos, csp);
							dx = 1;
						}
						DrawHorConnection(xpos, cargo_base - dx, ypos, csp);
					}
					if (HasBit(hor_right, i)) {
						int col = i;
						int dx = 0;
						const CargoSpec *csp = CargoSpec::Get(this->u.cargo.vertical_cargoes[col]);
						for (; col < this->u.cargo.num_cargoes - 1; col++) {
							int lf = cargo_base + (col + 1) * CargoesField::cargo_line.width + col * CargoesField::cargo_space.width;
							DrawHorConnection(lf + dx - 1, lf + CargoesField::cargo_space.width - 1, ypos, csp);
							dx = 1;
						}
						DrawHorConnection(cargo_base + col * CargoesField::cargo_space.width + (col + 1) * CargoesField::cargo_line.width - 1 + dx, xpos + CargoesField::cargo_field_width - 1, ypos, csp);
					}
					ypos += GetCharacterHeight(FontSize::Normal) + CargoesField::cargo_space.height;
				}
				break;
			}

			case CargoesFieldType::CargoLabel:
				ypos += CargoesField::cargo_border.height + vert_inter_industry_space / 2;
				for (uint i = 0; i < MAX_CARGOES; i++) {
					if (this->u.cargo_label.cargoes[i] != INVALID_CARGO) {
						const CargoSpec *csp = CargoSpec::Get(this->u.cargo_label.cargoes[i]);
						DrawString(xpos + WidgetDimensions::scaled.framerect.left, xpos + industry_width - 1 - WidgetDimensions::scaled.framerect.right, ypos, csp->name, TextColour::White,
								(this->u.cargo_label.left_align) ? AlignmentH::Start : AlignmentH::End);
					}
					ypos += GetCharacterHeight(FontSize::Normal) + CargoesField::cargo_space.height;
				}
				break;

			default:
				NOT_REACHED();
		}
	}

	/**
	 * Decide which cargo was clicked at in a #CargoesFieldType::Cargo field.
	 * @param left  Left industry neighbour if available (else \c nullptr should be supplied).
	 * @param right Right industry neighbour if available (else \c nullptr should be supplied).
	 * @param pt    Click position in the cargo field.
	 * @return Cargo clicked at, or #INVALID_CARGO if none.
	 */
	CargoType CargoClickedAt(const CargoesField *left, const CargoesField *right, Point pt) const
	{
		assert(this->type == CargoesFieldType::Cargo);

		/* Vertical matching. */
		int cpos = this->GetCargoBase(0);
		uint col;
		for (col = 0; col < this->u.cargo.num_cargoes; col++) {
			if (pt.x < cpos) break;
			if (pt.x < cpos + (int)CargoesField::cargo_line.width) return this->u.cargo.vertical_cargoes[col];
			cpos += CargoesField::cargo_line.width + CargoesField::cargo_space.width;
		}
		/* col = 0 -> left of first col, 1 -> left of 2nd col, ... this->u.cargo.num_cargoes right of last-col. */

		int vpos = (vert_inter_industry_space / 2) + (CargoesField::cargo_border.width / 2);
		uint row;
		for (row = 0; row < MAX_CARGOES; row++) {
			if (pt.y < vpos) return INVALID_CARGO;
			if (pt.y < vpos + (int)CargoesField::cargo_line.height) break;
			vpos += GetCharacterHeight(FontSize::Normal) + CargoesField::cargo_space.width;
		}
		if (row == MAX_CARGOES) return INVALID_CARGO;

		/* row = 0 -> at first horizontal row, row = 1 -> second horizontal row, 2 = 3rd horizontal row. */
		if (col == 0) {
			if (HasBit(this->u.cargo.supp_cargoes, row)) return this->u.cargo.vertical_cargoes[row];
			if (left != nullptr) {
				if (left->type == CargoesFieldType::Industry) return left->u.industry.other_produced[row];
				if (left->type == CargoesFieldType::CargoLabel && !left->u.cargo_label.left_align) return left->u.cargo_label.cargoes[row];
			}
			return INVALID_CARGO;
		}
		if (col == this->u.cargo.num_cargoes) {
			if (HasBit(this->u.cargo.cust_cargoes, row)) return this->u.cargo.vertical_cargoes[row];
			if (right != nullptr) {
				if (right->type == CargoesFieldType::Industry) return right->u.industry.other_accepted[row];
				if (right->type == CargoesFieldType::CargoLabel && right->u.cargo_label.left_align) return right->u.cargo_label.cargoes[row];
			}
			return INVALID_CARGO;
		}
		if (row >= col) {
			/* Clicked somewhere in-between vertical cargo connection.
			 * Since the horizontal connection is made in the same order as the vertical list, the above condition
			 * ensures we are left-below the main diagonal, thus at the supplying side.
			 */
			if (HasBit(this->u.cargo.supp_cargoes, row)) return this->u.cargo.vertical_cargoes[row];
			return INVALID_CARGO;
		}
		/* Clicked at a customer connection. */
		if (HasBit(this->u.cargo.cust_cargoes, row)) return this->u.cargo.vertical_cargoes[row];
		return INVALID_CARGO;
	}

	/**
	 * Decide what cargo the user clicked in the cargo label field.
	 * @param pt Click position in the cargo label field.
	 * @return Cargo clicked at, or #INVALID_CARGO if none.
	 */
	CargoType CargoLabelClickedAt(Point pt) const
	{
		assert(this->type == CargoesFieldType::CargoLabel);

		int vpos = vert_inter_industry_space / 2 + CargoesField::cargo_border.height;
		uint row;
		for (row = 0; row < MAX_CARGOES; row++) {
			if (pt.y < vpos) return INVALID_CARGO;
			if (pt.y < vpos + GetCharacterHeight(FontSize::Normal)) break;
			vpos += GetCharacterHeight(FontSize::Normal) + CargoesField::cargo_space.height;
		}
		if (row == MAX_CARGOES) return INVALID_CARGO;
		return this->u.cargo_label.cargoes[row];
	}

private:
	/**
	 * Draw a horizontal cargo connection.
	 * @param left  Left-most coordinate to draw.
	 * @param right Right-most coordinate to draw.
	 * @param top   Top coordinate of the cargo connection.
	 * @param csp   Cargo to draw.
	 */
	static void DrawHorConnection(int left, int right, int top, const CargoSpec *csp)
	{
		GfxDrawLine(left, top, right, top, CARGO_LINE_COLOUR);
		GfxFillRect(left, top + 1, right, top + CargoesField::cargo_line.height - 2, csp->legend_colour, FillRectMode::Opaque);
		GfxDrawLine(left, top + CargoesField::cargo_line.height - 1, right, top + CargoesField::cargo_line.height - 1, CARGO_LINE_COLOUR);
	}
};

static_assert(MAX_CARGOES >= std::tuple_size_v<decltype(IndustrySpec::produced_cargo)>);
static_assert(MAX_CARGOES >= std::tuple_size_v<decltype(IndustrySpec::accepts_cargo)>);

Dimension CargoesField::legend;       ///< Dimension of the legend blob.
Dimension CargoesField::cargo_border; ///< Dimensions of border between cargo lines and industry boxes.
Dimension CargoesField::cargo_line;   ///< Dimensions of cargo lines.
Dimension CargoesField::cargo_space;  ///< Dimensions of space between cargo lines.
Dimension CargoesField::cargo_stub;   ///< Dimensions of cargo stub (unconnected cargo line.)

int CargoesField::small_height;      ///< Height of the header row.
int CargoesField::normal_height;     ///< Height of the non-header rows.
int CargoesField::industry_width;    ///< Width of an industry field.
int CargoesField::cargo_field_width; ///< Width of a cargo field.
uint CargoesField::max_cargoes;      ///< Largest number of cargoes actually on any industry.
int CargoesField::vert_inter_industry_space; ///< Amount of space between two industries in a column.

int CargoesField::blob_distance; ///< Distance of the industry legend colour from the edge of the industry box.

const PixelColour CargoesField::INDUSTRY_LINE_COLOUR = PC_YELLOW; ///< Line colour of the industry type box.
const PixelColour CargoesField::CARGO_LINE_COLOUR    = PC_YELLOW; ///< Line colour around the cargo.

/** A single row of #CargoesField. */
struct CargoesRow {
	CargoesField columns[5]; ///< One row of fields.

	/**
	 * Connect industry production cargoes to the cargo column after it.
	 * @param column Column of the industry.
	 */
	void ConnectIndustryProduced(int column)
	{
		CargoesField *ind_fld   = this->columns + column;
		CargoesField *cargo_fld = this->columns + column + 1;
		assert(ind_fld->type == CargoesFieldType::Industry && cargo_fld->type == CargoesFieldType::Cargo);

		std::fill(std::begin(ind_fld->u.industry.other_produced), std::end(ind_fld->u.industry.other_produced), INVALID_CARGO);

		if (ind_fld->u.industry.ind_type < NUM_INDUSTRYTYPES) {
			CargoType others[MAX_CARGOES]; // Produced cargoes not carried in the cargo column.
			int other_count = 0;

			const IndustrySpec *indsp = GetIndustrySpec(ind_fld->u.industry.ind_type);
			assert(CargoesField::max_cargoes <= std::size(indsp->produced_cargo));
			for (uint i = 0; i < CargoesField::max_cargoes; i++) {
				int col = cargo_fld->ConnectCargo(indsp->produced_cargo[i], true);
				if (col < 0) others[other_count++] = indsp->produced_cargo[i];
			}

			/* Allocate other cargoes in the empty holes of the horizontal cargo connections. */
			for (uint i = 0; i < CargoesField::max_cargoes && other_count > 0; i++) {
				if (HasBit(cargo_fld->u.cargo.supp_cargoes, i)) ind_fld->u.industry.other_produced[i] = others[--other_count];
			}
		} else {
			/* Houses only display cargo that towns produce. */
			for (uint i = 0; i < cargo_fld->u.cargo.num_cargoes; i++) {
				CargoType cargo_type = cargo_fld->u.cargo.vertical_cargoes[i];
				TownProductionEffect tpe = CargoSpec::Get(cargo_type)->town_production_effect;
				if (tpe == TownProductionEffect::Passengers || tpe == TownProductionEffect::Mail) cargo_fld->ConnectCargo(cargo_type, true);
			}
		}
	}

	/**
	 * Construct a #CargoesFieldType::CargoLabel field.
	 * @param column    Column to create the new field.
	 * @param accepting Display accepted cargo (if \c false, display produced cargo).
	 */
	void MakeCargoLabel(int column, bool accepting)
	{
		CargoType cargoes[MAX_CARGOES];
		std::fill(std::begin(cargoes), std::end(cargoes), INVALID_CARGO);

		CargoesField *label_fld = this->columns + column;
		CargoesField *cargo_fld = this->columns + (accepting ? column - 1 : column + 1);

		assert(cargo_fld->type == CargoesFieldType::Cargo && label_fld->type == CargoesFieldType::Empty);
		for (uint i = 0; i < cargo_fld->u.cargo.num_cargoes; i++) {
			int col = cargo_fld->ConnectCargo(cargo_fld->u.cargo.vertical_cargoes[i], !accepting);
			if (col >= 0) cargoes[col] = cargo_fld->u.cargo.vertical_cargoes[i];
		}
		label_fld->MakeCargoLabel(cargoes, accepting);
	}


	/**
	 * Connect industry accepted cargoes to the cargo column before it.
	 * @param column Column of the industry.
	 */
	void ConnectIndustryAccepted(int column)
	{
		CargoesField *ind_fld   = this->columns + column;
		CargoesField *cargo_fld = this->columns + column - 1;
		assert(ind_fld->type == CargoesFieldType::Industry && cargo_fld->type == CargoesFieldType::Cargo);

		std::fill(std::begin(ind_fld->u.industry.other_accepted), std::end(ind_fld->u.industry.other_accepted), INVALID_CARGO);

		if (ind_fld->u.industry.ind_type < NUM_INDUSTRYTYPES) {
			CargoType others[MAX_CARGOES]; // Accepted cargoes not carried in the cargo column.
			int other_count = 0;

			const IndustrySpec *indsp = GetIndustrySpec(ind_fld->u.industry.ind_type);
			assert(CargoesField::max_cargoes <= std::size(indsp->accepts_cargo));
			for (uint i = 0; i < CargoesField::max_cargoes; i++) {
				int col = cargo_fld->ConnectCargo(indsp->accepts_cargo[i], false);
				if (col < 0) others[other_count++] = indsp->accepts_cargo[i];
			}

			/* Allocate other cargoes in the empty holes of the horizontal cargo connections. */
			for (uint i = 0; i < CargoesField::max_cargoes && other_count > 0; i++) {
				if (!HasBit(cargo_fld->u.cargo.cust_cargoes, i)) ind_fld->u.industry.other_accepted[i] = others[--other_count];
			}
		} else {
			/* Houses only display what is demanded. */
			for (uint i = 0; i < cargo_fld->u.cargo.num_cargoes; i++) {
				for (const auto &hs : HouseSpec::Specs()) {
					if (!hs.enabled) continue;

					for (size_t j = 0; j < std::size(hs.accepts_cargo); j++) {
						if (hs.cargo_acceptance[j] > 0 && cargo_fld->u.cargo.vertical_cargoes[i] == hs.accepts_cargo[j]) {
							cargo_fld->ConnectCargo(cargo_fld->u.cargo.vertical_cargoes[i], false);
							goto next_cargo;
						}
					}
				}
next_cargo: ;
			}
		}
	}
};


/**
 * Window displaying the cargo connections around an industry (or cargo).
 *
 * The main display is constructed from 'fields', rectangles that contain an industry, piece of the cargo connection, cargo labels, or headers.
 * For a nice display, the following should be kept in mind:
 * - A #CargoesFieldType::Header is always at the top of an column of #CargoesFieldType::Industry fields.
 * - A #CargoesFieldType::CargoLabel field is also always put in a column of #CargoesFieldType::Industry fields.
 * - The top row contains #CargoesFieldType::Header and #CargoesFieldType::SmallEmpty fields.
 * - Cargo connections have a column of their own (#CargoesFieldType::Cargo fields).
 * - Cargo accepted or produced by an industry, but not carried in a cargo connection, is drawn in the space of a cargo column attached to the industry.
 *   The information however is part of the industry.
 *
 * This results in the following invariants:
 * - Width of a #CargoesFieldType::Industry column is large enough to hold all industry type labels, all cargo labels, and all header texts.
 * - Height of a #CargoesFieldType::Industry is large enough to hold a header line, or a industry type line, \c N cargo labels
 *   (where \c N is the maximum number of cargoes connected between industries), \c N connections of cargo types, and space
 *   between two industry types (1/2 above it, and 1/2 underneath it).
 * - Width of a cargo field (#CargoesFieldType::Cargo) is large enough to hold \c N vertical columns (one for each type of cargo).
 *   Also, space is needed between an industry and the leftmost/rightmost column to draw the non-carried cargoes.
 * - Height of a #CargoesFieldType::Cargo field is equally high as the height of the #CargoesFieldType::Industry.
 * - A field at the top (#CargoesFieldType::Header or #CargoesFieldType::SmallEmpty) match the width of the fields below them (#CargoesFieldType::Industry respectively
 *   #CargoesFieldType::Cargo), the height should be sufficient to display the header text.
 *
 * When displaying the cargoes around an industry type, five columns are needed (supplying industries, accepted cargoes, the industry,
 * produced cargoes, customer industries). Displaying the industries around a cargo needs three columns (supplying industries, the cargo,
 * customer industries). The remaining two columns are set to #CargoesFieldType::Empty with a width equal to the average of a cargo and an industry column.
 */
struct IndustryCargoesWindow : public Window {
	typedef std::vector<CargoesRow> Fields;

	Fields fields{}; ///< Fields to display in the #WID_IC_PANEL.
	uint ind_cargo = 0; ///< If less than #NUM_INDUSTRYTYPES, an industry type, else a cargo type + NUM_INDUSTRYTYPES.
	Dimension cargo_textsize{}; ///< Size to hold any cargo text, as well as STR_INDUSTRY_CARGOES_SELECT_CARGO.
	Dimension ind_textsize{}; ///< Size to hold any industry type text, as well as STR_INDUSTRY_CARGOES_SELECT_INDUSTRY.
	Scrollbar *vscroll = nullptr;

	IndustryCargoesWindow(int id) : Window(_industry_cargoes_desc)
	{
		this->OnInit();
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_IC_SCROLLBAR);
		this->FinishInitNested(0);
		this->OnInvalidateData(id);
	}

	void OnInit() override
	{
		/* Initialize static CargoesField size variables. */
		Dimension d = GetStringBoundingBox(STR_INDUSTRY_CARGOES_PRODUCERS);
		d = maxdim(d, GetStringBoundingBox(STR_INDUSTRY_CARGOES_CUSTOMERS));
		d.width  += WidgetDimensions::scaled.frametext.Horizontal();
		d.height += WidgetDimensions::scaled.frametext.Vertical();
		CargoesField::small_height = d.height;

		/* Size of the legend blob -- slightly larger than the smallmap legend blob. */
		CargoesField::legend.height = GetCharacterHeight(FontSize::Small);
		CargoesField::legend.width = CargoesField::legend.height * 9 / 6;

		/* Size of cargo lines. */
		CargoesField::cargo_line.width = ScaleGUITrad(6);
		CargoesField::cargo_line.height = CargoesField::cargo_line.width;

		/* Size of border between cargo lines and industry boxes. */
		CargoesField::cargo_border.width = CargoesField::cargo_line.width * 3 / 2;
		CargoesField::cargo_border.height = CargoesField::cargo_line.width / 2;

		/* Size of space between cargo lines. */
		CargoesField::cargo_space.width = CargoesField::cargo_line.width / 2;
		CargoesField::cargo_space.height = CargoesField::cargo_line.height / 2;

		/* Size of cargo stub (unconnected cargo line.) */
		CargoesField::cargo_stub.width = CargoesField::cargo_line.width / 2;
		CargoesField::cargo_stub.height = CargoesField::cargo_line.height; /* Unused */

		CargoesField::vert_inter_industry_space = WidgetDimensions::scaled.vsep_wide;
		CargoesField::blob_distance = WidgetDimensions::scaled.hsep_normal;

		/* Decide about the size of the box holding the text of an industry type. */
		this->ind_textsize.width = 0;
		this->ind_textsize.height = 0;
		CargoesField::max_cargoes = 0;
		for (IndustryType it = 0; it < NUM_INDUSTRYTYPES; it++) {
			const IndustrySpec *indsp = GetIndustrySpec(it);
			if (!indsp->enabled) continue;
			this->ind_textsize = maxdim(this->ind_textsize, GetStringBoundingBox(indsp->name));
			CargoesField::max_cargoes = std::max<uint>(CargoesField::max_cargoes, std::ranges::count_if(indsp->accepts_cargo, IsValidCargoType));
			CargoesField::max_cargoes = std::max<uint>(CargoesField::max_cargoes, std::ranges::count_if(indsp->produced_cargo, IsValidCargoType));
		}
		d.width = std::max(d.width, this->ind_textsize.width);
		d.height = this->ind_textsize.height;
		this->ind_textsize = maxdim(this->ind_textsize, GetStringBoundingBox(STR_INDUSTRY_CARGOES_SELECT_INDUSTRY));

		/* Compute max size of the cargo texts. */
		this->cargo_textsize.width = 0;
		this->cargo_textsize.height = 0;
		for (const CargoSpec *csp : CargoSpec::Iterate()) {
			this->cargo_textsize = maxdim(this->cargo_textsize, GetStringBoundingBox(csp->name));
		}
		d = maxdim(d, this->cargo_textsize); // Box must also be wide enough to hold any cargo label.
		this->cargo_textsize = maxdim(this->cargo_textsize, GetStringBoundingBox(STR_INDUSTRY_CARGOES_SELECT_CARGO));

		d.width += WidgetDimensions::scaled.frametext.Horizontal();
		/* Ensure the height is enough for the industry type text, for the horizontal connections, and for the cargo labels. */
		uint min_ind_height = CargoesField::cargo_border.height * 2 + CargoesField::max_cargoes * GetCharacterHeight(FontSize::Normal) + (CargoesField::max_cargoes - 1) * CargoesField::cargo_space.height;
		d.height = std::max(d.height + WidgetDimensions::scaled.frametext.Vertical(), min_ind_height);

		CargoesField::industry_width = d.width;
		CargoesField::normal_height = d.height + CargoesField::vert_inter_industry_space;

		/* Width of a #CargoesFieldType::Cargo field. */
		CargoesField::cargo_field_width = CargoesField::cargo_border.width * 2 + CargoesField::cargo_line.width * CargoesField::max_cargoes + CargoesField::cargo_space.width * (CargoesField::max_cargoes - 1);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_IC_PANEL:
				fill.height = resize.height = CargoesField::normal_height;
				size.width = CargoesField::industry_width * 3 + CargoesField::cargo_field_width * 2 + WidgetDimensions::scaled.frametext.Horizontal();
				size.height = CargoesField::small_height + 2 * resize.height + WidgetDimensions::scaled.frametext.Vertical();
				break;

			case WID_IC_IND_DROPDOWN:
				size.width = std::max(size.width, this->ind_textsize.width + padding.width);
				break;

			case WID_IC_CARGO_DROPDOWN:
				size.width = std::max(size.width, this->cargo_textsize.width + padding.width);
				break;
		}
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget != WID_IC_CAPTION) return this->Window::GetWidgetString(widget, stringid);

		if (this->ind_cargo < NUM_INDUSTRYTYPES) {
			const IndustrySpec *indsp = GetIndustrySpec(this->ind_cargo);
			return GetString(STR_INDUSTRY_CARGOES_INDUSTRY_CAPTION, indsp->name);
		} else {
			const CargoSpec *csp = CargoSpec::Get(this->ind_cargo - NUM_INDUSTRYTYPES);
			return GetString(STR_INDUSTRY_CARGOES_CARGO_CAPTION, csp->name);
		}
	}

	/**
	 * Do the two sets of cargoes have a valid cargo in common?
	 * @param cargoes1 Span of the first cargo list.
	 * @param cargoes2 Span of the second cargo list.
	 * @return Arrays have at least one valid cargo in common.
	 */
	static bool HasCommonValidCargo(const std::span<const CargoType> cargoes1, const std::span<const CargoType> cargoes2)
	{
		for (const CargoType cargo_type1 : cargoes1) {
			if (!IsValidCargoType(cargo_type1)) continue;
			for (const CargoType cargo_type2 : cargoes2) {
				if (cargo_type1 == cargo_type2) return true;
			}
		}
		return false;
	}

	/**
	 * Can houses be used to supply one of the cargoes?
	 * @param cargoes Span of cargo list.
	 * @return Houses can supply at least one of the cargoes.
	 */
	static bool HousesCanSupply(const std::span<const CargoType> cargoes)
	{
		for (const CargoType cargo_type : cargoes) {
			if (!IsValidCargoType(cargo_type)) continue;
			TownProductionEffect tpe = CargoSpec::Get(cargo_type)->town_production_effect;
			if (tpe == TownProductionEffect::Passengers || tpe == TownProductionEffect::Mail) return true;
		}
		return false;
	}

	/**
	 * Can houses be used as customers of the produced cargoes?
	 * @param cargoes Span of cargo list.
	 * @return Houses can accept at least one of the cargoes.
	 */
	static bool HousesCanAccept(const std::span<const CargoType> cargoes)
	{
		HouseZones climate_mask = GetClimateMaskForLandscape();

		for (const CargoType cargo_type : cargoes) {
			if (!IsValidCargoType(cargo_type)) continue;

			for (const auto &hs : HouseSpec::Specs()) {
				if (!hs.enabled || !hs.building_availability.Any(climate_mask)) continue;

				for (size_t j = 0; j < std::size(hs.accepts_cargo); j++) {
					if (hs.cargo_acceptance[j] > 0 && cargo_type == hs.accepts_cargo[j]) return true;
				}
			}
		}
		return false;
	}

	/**
	 * Count how many industries have accepted cargoes in common with one of the supplied set.
	 * @param cargoes Cargoes to search.
	 * @return Number of industries that have an accepted cargo in common with the supplied set.
	 */
	static int CountMatchingAcceptingIndustries(const std::span<const CargoType> cargoes)
	{
		int count = 0;
		for (IndustryType it = 0; it < NUM_INDUSTRYTYPES; it++) {
			const IndustrySpec *indsp = GetIndustrySpec(it);
			if (!indsp->enabled) continue;

			if (HasCommonValidCargo(cargoes, indsp->accepts_cargo)) count++;
		}
		return count;
	}

	/**
	 * Count how many industries have produced cargoes in common with one of the supplied set.
	 * @param cargoes Cargoes to search.
	 * @return Number of industries that have a produced cargo in common with the supplied set.
	 */
	static int CountMatchingProducingIndustries(const std::span<const CargoType> cargoes)
	{
		int count = 0;
		for (IndustryType it = 0; it < NUM_INDUSTRYTYPES; it++) {
			const IndustrySpec *indsp = GetIndustrySpec(it);
			if (!indsp->enabled) continue;

			if (HasCommonValidCargo(cargoes, indsp->produced_cargo)) count++;
		}
		return count;
	}

	/**
	 * Shorten the cargo column to just the part between industries.
	 * @param column Column number of the cargo column.
	 * @param top    Current top row.
	 * @param bottom Current bottom row.
	 */
	void ShortenCargoColumn(int column, int top, int bottom)
	{
		while (top < bottom && !this->fields[top].columns[column].HasConnection()) {
			this->fields[top].columns[column].MakeEmpty(CargoesFieldType::Empty);
			top++;
		}
		this->fields[top].columns[column].u.cargo.top_end = true;

		while (bottom > top && !this->fields[bottom].columns[column].HasConnection()) {
			this->fields[bottom].columns[column].MakeEmpty(CargoesFieldType::Empty);
			bottom--;
		}
		this->fields[bottom].columns[column].u.cargo.bottom_end = true;
	}

	/**
	 * Place an industry in the fields.
	 * @param row Row of the new industry.
	 * @param col Column of the new industry.
	 * @param it  Industry to place.
	 */
	void PlaceIndustry(int row, int col, IndustryType it)
	{
		assert(this->fields[row].columns[col].type == CargoesFieldType::Empty);
		this->fields[row].columns[col].MakeIndustry(it);
		if (col == 0) {
			this->fields[row].ConnectIndustryProduced(col);
		} else {
			this->fields[row].ConnectIndustryAccepted(col);
		}
	}

	/**
	 * Notify smallmap that new displayed industries have been selected (in #_displayed_industries).
	 */
	void NotifySmallmap()
	{
		if (!this->IsWidgetLowered(WID_IC_NOTIFY)) return;

		UpdateSmallMapSelectedIndustries();
	}

	/**
	 * Compute what and where to display for industry type \a it.
	 * @param displayed_it Industry type to display.
	 */
	void ComputeIndustryDisplay(IndustryType displayed_it)
	{
		this->ind_cargo = displayed_it;
		_displayed_industries.reset();
		_displayed_industries_in.reset();
		_displayed_industries_out.reset();
		_displayed_industries.set(displayed_it);
		_displayed_industries_in.set(displayed_it);
		_displayed_industries_out.set(displayed_it);

		this->fields.clear();
		CargoesRow &first_row = this->fields.emplace_back();
		first_row.columns[0].MakeHeader(STR_INDUSTRY_CARGOES_PRODUCERS);
		first_row.columns[1].MakeEmpty(CargoesFieldType::SmallEmpty);
		first_row.columns[2].MakeEmpty(CargoesFieldType::SmallEmpty);
		first_row.columns[3].MakeEmpty(CargoesFieldType::SmallEmpty);
		first_row.columns[4].MakeHeader(STR_INDUSTRY_CARGOES_CUSTOMERS);

		const IndustrySpec *central_sp = GetIndustrySpec(displayed_it);
		bool houses_supply = HousesCanSupply(central_sp->accepts_cargo);
		bool houses_accept = HousesCanAccept(central_sp->produced_cargo);
		/* Make a field consisting of two cargo columns. */
		int num_supp = CountMatchingProducingIndustries(central_sp->accepts_cargo) + houses_supply;
		int num_cust = CountMatchingAcceptingIndustries(central_sp->produced_cargo) + houses_accept;
		int num_indrows = std::max(3, std::max(num_supp, num_cust)); // One is needed for the 'it' industry, and 2 for the cargo labels.
		for (int i = 0; i < num_indrows; i++) {
			CargoesRow &row = this->fields.emplace_back();
			row.columns[0].MakeEmpty(CargoesFieldType::Empty);
			row.columns[1].MakeCargo(central_sp->accepts_cargo);
			row.columns[2].MakeEmpty(CargoesFieldType::Empty);
			row.columns[3].MakeCargo(central_sp->produced_cargo);
			row.columns[4].MakeEmpty(CargoesFieldType::Empty);
		}
		/* Add central industry. */
		int central_row = 1 + num_indrows / 2;
		this->fields[central_row].columns[2].MakeIndustry(displayed_it);
		this->fields[central_row].ConnectIndustryProduced(2);
		this->fields[central_row].ConnectIndustryAccepted(2);

		/* Add cargo labels. */
		this->fields[central_row - 1].MakeCargoLabel(2, true);
		this->fields[central_row + 1].MakeCargoLabel(2, false);

		/* Add suppliers and customers of the 'it' industry. */
		int supp_count = 0;
		int cust_count = 0;
		for (IndustryType it : _sorted_industry_types) {
			const IndustrySpec *indsp = GetIndustrySpec(it);
			if (!indsp->enabled) continue;

			if (HasCommonValidCargo(central_sp->accepts_cargo, indsp->produced_cargo)) {
				this->PlaceIndustry(1 + supp_count * num_indrows / num_supp, 0, it);
				_displayed_industries.set(it);
				_displayed_industries_in.set(it);
				supp_count++;
			}
			if (HasCommonValidCargo(central_sp->produced_cargo, indsp->accepts_cargo)) {
				this->PlaceIndustry(1 + cust_count * num_indrows / num_cust, 4, it);
				_displayed_industries.set(it);
				_displayed_industries_out.set(it);
				cust_count++;
			}
		}
		if (houses_supply) {
			this->PlaceIndustry(1 + supp_count * num_indrows / num_supp, 0, NUM_INDUSTRYTYPES);
			supp_count++;
		}
		if (houses_accept) {
			this->PlaceIndustry(1 + cust_count * num_indrows / num_cust, 4, NUM_INDUSTRYTYPES);
			cust_count++;
		}

		this->ShortenCargoColumn(1, 1, num_indrows);
		this->ShortenCargoColumn(3, 1, num_indrows);
		this->vscroll->SetCount(num_indrows);
		this->SetDirty();
		this->NotifySmallmap();
	}

	/**
	 * Compute what and where to display for cargo type \a cargo_type.
	 * @param cargo_type Cargo type to display.
	 */
	void ComputeCargoDisplay(CargoType cargo_type)
	{
		this->ind_cargo = cargo_type + NUM_INDUSTRYTYPES;
		_displayed_industries.reset();
		_displayed_industries_in.reset();
		_displayed_industries_out.reset();

		this->fields.clear();
		CargoesRow &first_row = this->fields.emplace_back();
		first_row.columns[0].MakeHeader(STR_INDUSTRY_CARGOES_PRODUCERS);
		first_row.columns[1].MakeEmpty(CargoesFieldType::SmallEmpty);
		first_row.columns[2].MakeHeader(STR_INDUSTRY_CARGOES_CUSTOMERS);
		first_row.columns[3].MakeEmpty(CargoesFieldType::SmallEmpty);
		first_row.columns[4].MakeEmpty(CargoesFieldType::SmallEmpty);

		auto cargoes = std::span(&cargo_type, 1);
		bool houses_supply = HousesCanSupply(cargoes);
		bool houses_accept = HousesCanAccept(cargoes);
		int num_supp = CountMatchingProducingIndustries(cargoes) + houses_supply + 1; // Ensure room for the cargo label.
		int num_cust = CountMatchingAcceptingIndustries(cargoes) + houses_accept;
		int num_indrows = std::max(num_supp, num_cust);
		for (int i = 0; i < num_indrows; i++) {
			CargoesRow &row = this->fields.emplace_back();
			row.columns[0].MakeEmpty(CargoesFieldType::Empty);
			row.columns[1].MakeCargo(cargoes);
			row.columns[2].MakeEmpty(CargoesFieldType::Empty);
			row.columns[3].MakeEmpty(CargoesFieldType::Empty);
			row.columns[4].MakeEmpty(CargoesFieldType::Empty);
		}

		this->fields[num_indrows].MakeCargoLabel(0, false); // Add cargo labels at the left bottom.

		/* Add suppliers and customers of the cargo. */
		int supp_count = 0;
		int cust_count = 0;
		for (IndustryType it : _sorted_industry_types) {
			const IndustrySpec *indsp = GetIndustrySpec(it);
			if (!indsp->enabled) continue;

			if (HasCommonValidCargo(cargoes, indsp->produced_cargo)) {
				this->PlaceIndustry(1 + supp_count * num_indrows / num_supp, 0, it);
				_displayed_industries.set(it);
				_displayed_industries_in.set(it);
				supp_count++;
			}
			if (HasCommonValidCargo(cargoes, indsp->accepts_cargo)) {
				this->PlaceIndustry(1 + cust_count * num_indrows / num_cust, 2, it);
				_displayed_industries.set(it);
				_displayed_industries_out.set(it);
				cust_count++;
			}
		}
		if (houses_supply) {
			this->PlaceIndustry(1 + supp_count * num_indrows / num_supp, 0, NUM_INDUSTRYTYPES);
			supp_count++;
		}
		if (houses_accept) {
			this->PlaceIndustry(1 + cust_count * num_indrows / num_cust, 2, NUM_INDUSTRYTYPES);
			cust_count++;
		}

		this->ShortenCargoColumn(1, 1, num_indrows);
		this->vscroll->SetCount(num_indrows);
		this->SetDirty();
		this->NotifySmallmap();
	}

	/**
	 * Some data on this window has become invalid.
	 * @param data Information about the changed data.
	 * - data = 0 .. NUM_INDUSTRYTYPES - 1: Display the chain around the given industry.
	 * - data = NUM_INDUSTRYTYPES: Stop sending updates to the smallmap window.
	 * @param gui_scope Whether the call is done from GUI scope. You may not do everything when not in GUI scope. See #InvalidateWindowData() for details.
	 */
	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		if (data == NUM_INDUSTRYTYPES) {
			this->RaiseWidgetWhenLowered(WID_IC_NOTIFY);
			return;
		}

		assert(data >= 0 && data < NUM_INDUSTRYTYPES);
		this->ComputeIndustryDisplay(data);
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_IC_PANEL) return;

		Rect ir = r.Shrink(WidgetDimensions::scaled.bevel);
		DrawPixelInfo tmp_dpi;
		if (!FillDrawPixelInfo(&tmp_dpi, ir)) return;
		AutoRestoreBackup dpi_backup(_cur_dpi, &tmp_dpi);

		int left_pos = WidgetDimensions::scaled.frametext.left - WidgetDimensions::scaled.bevel.left;
		if (this->ind_cargo >= NUM_INDUSTRYTYPES) left_pos += (CargoesField::industry_width + CargoesField::cargo_field_width) / 2;
		int last_column = (this->ind_cargo < NUM_INDUSTRYTYPES) ? 4 : 2;

		const NWidgetBase *nwp = this->GetWidget<NWidgetBase>(WID_IC_PANEL);
		int vpos = WidgetDimensions::scaled.frametext.top - WidgetDimensions::scaled.bevel.top - this->vscroll->GetPosition() * nwp->resize_y;
		int row_height = CargoesField::small_height;
		for (const auto &field : this->fields) {
			if (vpos + row_height >= 0) {
				int xpos = left_pos;
				int col, dir;
				if (_current_text_dir == TD_RTL) {
					col = last_column;
					dir = -1;
				} else {
					col = 0;
					dir = 1;
				}
				while (col >= 0 && col <= last_column) {
					field.columns[col].Draw(xpos, vpos);
					xpos += (col & 1) ? CargoesField::cargo_field_width : CargoesField::industry_width;
					col += dir;
				}
			}
			vpos += row_height;
			if (vpos >= height) break;
			row_height = CargoesField::normal_height;
		}
	}

	/**
	 * Calculate in which field was clicked, and within the field, at what position.
	 * @param pt Clicked position in the #WID_IC_PANEL widget.
	 * @param fieldxy If \c true is returned, field x/y coordinate of \a pt.
	 * @param xy      If \c true is returned, x/y coordinate with in the field.
	 * @return Clicked at a valid position.
	 */
	bool CalculatePositionInWidget(Point pt, Point *fieldxy, Point *xy)
	{
		const NWidgetBase *nw = this->GetWidget<NWidgetBase>(WID_IC_PANEL);
		pt.x -= nw->pos_x;
		pt.y -= nw->pos_y;

		int vpos = WidgetDimensions::scaled.frametext.top + CargoesField::small_height - this->vscroll->GetPosition() * nw->resize_y;
		if (pt.y < vpos) return false;

		int row = (pt.y - vpos) / CargoesField::normal_height; // row is relative to row 1.
		if (row + 1 >= (int)this->fields.size()) return false;
		vpos = pt.y - vpos - row * CargoesField::normal_height; // Position in the row + 1 field
		row++; // rebase row to match index of this->fields.

		int xpos = 2 * WidgetDimensions::scaled.frametext.left + ((this->ind_cargo < NUM_INDUSTRYTYPES) ? 0 :  (CargoesField::industry_width + CargoesField::cargo_field_width) / 2);
		if (pt.x < xpos) return false;
		int column;
		for (column = 0; column <= 5; column++) {
			int width = (column & 1) ? CargoesField::cargo_field_width : CargoesField::industry_width;
			if (pt.x < xpos + width) break;
			xpos += width;
		}
		int num_columns = (this->ind_cargo < NUM_INDUSTRYTYPES) ? 4 : 2;
		if (column > num_columns) return false;
		xpos = pt.x - xpos;

		/* Return both positions, compensating for RTL languages (which works due to the equal symmetry in both displays). */
		fieldxy->y = row;
		xy->y = vpos;
		if (_current_text_dir == TD_RTL) {
			fieldxy->x = num_columns - column;
			xy->x = ((column & 1) ? CargoesField::cargo_field_width : CargoesField::industry_width) - xpos;
		} else {
			fieldxy->x = column;
			xy->x = xpos;
		}
		return true;
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_IC_PANEL: {
				Point fieldxy, xy;
				if (!CalculatePositionInWidget(pt, &fieldxy, &xy)) return;

				const CargoesField *fld = this->fields[fieldxy.y].columns + fieldxy.x;
				switch (fld->type) {
					case CargoesFieldType::Industry:
						if (fld->u.industry.ind_type < NUM_INDUSTRYTYPES) this->ComputeIndustryDisplay(fld->u.industry.ind_type);
						break;

					case CargoesFieldType::Cargo: {
						CargoesField *lft = (fieldxy.x > 0) ? this->fields[fieldxy.y].columns + fieldxy.x - 1 : nullptr;
						CargoesField *rgt = (fieldxy.x < 4) ? this->fields[fieldxy.y].columns + fieldxy.x + 1 : nullptr;
						CargoType cid = fld->CargoClickedAt(lft, rgt, xy);
						if (cid != INVALID_CARGO) this->ComputeCargoDisplay(cid);
						break;
					}

					case CargoesFieldType::CargoLabel: {
						CargoType cargo_type = fld->CargoLabelClickedAt(xy);
						if (IsValidCargoType(cargo_type)) this->ComputeCargoDisplay(cargo_type);
						break;
					}

					default:
						break;
				}
				break;
			}

			case WID_IC_NOTIFY:
				if (this->GetWidget<NWidgetLeaf>(widget)->ButtonHit(pt)) {
					this->ToggleWidgetLoweredState(WID_IC_NOTIFY);
					this->SetWidgetDirty(WID_IC_NOTIFY);
					SndClickBeep();

					if (this->IsWidgetLowered(WID_IC_NOTIFY)) {
						_link_mode = ILM_ALL;
						if (FindWindowByClass(WindowClass::SmallMap) == nullptr) ShowSmallMap();
						this->NotifySmallmap();
					}
				} else {
					DropDownList list;
					auto add_item = [&](StringID string, int result) {
						std::unique_ptr<DropDownListStringItem> item = std::make_unique<DropDownListStringItem>(GetString(string), result, false);
						item->SetColourFlags(ExtendedTextColourFlag::Forced);
						list.emplace_back(std::move(item));
					};
					add_item(STR_INDUSTRY_CARGOES_NOTIFY_SMALLMAP_ALL, ILM_ALL);
					add_item(STR_INDUSTRY_CARGOES_PRODUCERS, ILM_IN);
					add_item(STR_INDUSTRY_CARGOES_CUSTOMERS, ILM_OUT);
					int selected = (this->IsWidgetLowered(WID_IC_NOTIFY)) ? (int)_link_mode : -1;
					ShowDropDownList(this, std::move(list), selected, WID_IC_NOTIFY);
				}
				break;

			case WID_IC_CARGO_DROPDOWN: {
				DropDownList lst;
				for (const CargoSpec *cs : _sorted_standard_cargo_specs) {
					lst.push_back(MakeDropDownListCargoItem(cs));
				}
				if (!lst.empty()) {
					static std::string cargo_filter;
					int selected = (this->ind_cargo >= NUM_INDUSTRYTYPES) ? (int)(this->ind_cargo - NUM_INDUSTRYTYPES) : -1;
					ShowDropDownList(this, std::move(lst), selected, WID_IC_CARGO_DROPDOWN, 0, DropDownOption::Filterable, &cargo_filter);
				}
				break;
			}

			case WID_IC_IND_DROPDOWN: {
				DropDownList lst;
				for (IndustryType ind : _sorted_industry_types) {
					const IndustrySpec *indsp = GetIndustrySpec(ind);
					if (!indsp->enabled) continue;
					lst.push_back(MakeDropDownListStringItem(indsp->name, ind));
				}
				if (!lst.empty()) {
					static std::string cargo_filter;
					int selected = (this->ind_cargo < NUM_INDUSTRYTYPES) ? (int)this->ind_cargo : -1;
					ShowDropDownList(this, std::move(lst), selected, WID_IC_IND_DROPDOWN, 0, DropDownOption::Filterable, &cargo_filter);
				}
				break;
			}
		}
	}

	void OnDropdownSelect(WidgetID widget, int index, int) override
	{
		if (index < 0) return;

		switch (widget) {
			case WID_IC_CARGO_DROPDOWN:
				this->ComputeCargoDisplay(static_cast<CargoType>(index));
				break;

			case WID_IC_IND_DROPDOWN:
				this->ComputeIndustryDisplay(index);
				break;

			case WID_IC_NOTIFY:
				_link_mode = (IndustryLinkMode)index;
				this->LowerWidget(WID_IC_NOTIFY);
				this->SetWidgetDirty(WID_IC_NOTIFY);
				if (FindWindowByClass(WindowClass::SmallMap) == nullptr) ShowSmallMap();
				this->NotifySmallmap();
				break;
		}
	}

	bool OnTooltip([[maybe_unused]] Point pt, WidgetID widget, TooltipCloseCondition close_cond) override
	{
		if (widget != WID_IC_PANEL) return false;

		Point fieldxy, xy;
		if (!CalculatePositionInWidget(pt, &fieldxy, &xy)) return false;

		const CargoesField *fld = this->fields[fieldxy.y].columns + fieldxy.x;
		CargoType cargo_type = INVALID_CARGO;
		switch (fld->type) {
			case CargoesFieldType::Cargo: {
				CargoesField *lft = (fieldxy.x > 0) ? this->fields[fieldxy.y].columns + fieldxy.x - 1 : nullptr;
				CargoesField *rgt = (fieldxy.x < 4) ? this->fields[fieldxy.y].columns + fieldxy.x + 1 : nullptr;
				cargo_type = fld->CargoClickedAt(lft, rgt, xy);
				break;
			}

			case CargoesFieldType::CargoLabel: {
				cargo_type = fld->CargoLabelClickedAt(xy);
				break;
			}

			case CargoesFieldType::Industry:
				if (fld->u.industry.ind_type < NUM_INDUSTRYTYPES && (this->ind_cargo >= NUM_INDUSTRYTYPES || fieldxy.x != 2)) {
					GuiShowTooltips(this, GetEncodedString(STR_INDUSTRY_CARGOES_INDUSTRY_TOOLTIP), close_cond);
				}
				return true;

			default:
				break;
		}
		if (cargo_type != INVALID_CARGO && (this->ind_cargo < NUM_INDUSTRYTYPES || cargo_type != this->ind_cargo - NUM_INDUSTRYTYPES)) {
			const CargoSpec *csp = CargoSpec::Get(cargo_type);
			GuiShowTooltips(this, GetEncodedString(STR_INDUSTRY_CARGOES_CARGO_TOOLTIP, csp->name), close_cond);
			return true;
		}

		return false;
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_IC_PANEL, WidgetDimensions::scaled.framerect.Vertical() + CargoesField::small_height);
	}

	bool IsNewGRFInspectable() const override
	{
		return true;
	}

	void ShowNewGRFInspectWindow() const override
	{
		if (this->ind_cargo < NUM_INDUSTRYTYPES) {
			::ShowNewGRFInspectWindow(GrfSpecFeature::Industries, this->ind_cargo | (1 << 26));
		} else {
			::ShowNewGRFInspectWindow(GrfSpecFeature::Cargoes, this->ind_cargo - NUM_INDUSTRYTYPES);
		}
	}
};

/**
 * Open the industry and cargoes window.
 * @param id Industry type to display, \c NUM_INDUSTRYTYPES selects a default industry type.
 */
static void ShowIndustryCargoesWindow(IndustryType id)
{
	if (id >= NUM_INDUSTRYTYPES) {
		for (IndustryType ind : _sorted_industry_types) {
			const IndustrySpec *indsp = GetIndustrySpec(ind);
			if (indsp->enabled) {
				id = ind;
				break;
			}
		}
		if (id >= NUM_INDUSTRYTYPES) return;
	}

	Window *w = BringWindowToFrontById(WindowClass::IndustryCargoes, 0);
	if (w != nullptr) {
		w->InvalidateData(id);
		return;
	}
	new IndustryCargoesWindow(id);
}

/** Open the industry and cargoes window with an industry. */
void ShowIndustryCargoesWindow()
{
	ShowIndustryCargoesWindow(NUM_INDUSTRYTYPES);
}

void ShowIndustryTooltip(Window *w, const TileIndex tile)
{
	if (!_settings_client.gui.industry_tooltip_show) return;
	if (!(_settings_client.gui.industry_tooltip_show_name || _settings_client.gui.industry_tooltip_show_produced ||
			_settings_client.gui.industry_tooltip_show_required || _settings_client.gui.industry_tooltip_show_stockpiled)) return;

	const Industry *industry = Industry::GetByTile(tile);
	const IndustrySpec *industry_spec = GetIndustrySpec(industry->type);

	std::string msg;

	if (_settings_client.gui.industry_tooltip_show_name) {
		// Print out the name of the industry.
		msg = GetString(STR_INDUSTRY_VIEW_NAME_TOOLTIP, industry_spec->name);
	}

	if (_settings_client.gui.industry_tooltip_show_required || _settings_client.gui.industry_tooltip_show_stockpiled) {
		// Have to query the stockpiling right now, in case callback 37 returns fail.
		bool stockpiling = industry_spec->callback_mask.Test(IndustryCallbackMask::ProductionCargoArrival) ||
				industry_spec->callback_mask.Test(IndustryCallbackMask::Production256Ticks);

		if (_settings_client.gui.industry_tooltip_show_required) {
			// Print out required cargo.
			bool first = true;
			std::string required_cargo_list;

			for (const auto &a : industry->Accepted()) {
				if (a.cargo == INVALID_CARGO) {
					continue;
				}

				CargoSuffix suffix;
				GetCargoSuffix(CargoSuffixDirection::In, CargoSuffixType::View, industry, industry->type, industry_spec, a.cargo, &a - industry->accepted.get(), suffix);

				const bool is_stockpile_with_suffix = (suffix.display == CargoSuffixDisplay::AmountAndText);
				const bool is_stockpile_without_suffix = (suffix.display == CargoSuffixDisplay::Amount);
				const bool is_proper_stockpile_without_suffix = (is_stockpile_without_suffix && stockpiling); // If callback 37 fails, the result is interpreted as a stockpile, for some reason.
				if (is_stockpile_with_suffix || is_proper_stockpile_without_suffix) {
					if (_settings_client.gui.industry_tooltip_show_stockpiled) continue;
				}

				StringID format = STR_INDUSTRY_VIEW_REQUIRED_TOOLTIP_NEXT;
				if (first) {
					format = STR_INDUSTRY_VIEW_REQUIRED_TOOLTIP_FIRST;
					first = false;
				}

				required_cargo_list += GetString(format, CargoSpec::Get(a.cargo)->name, suffix.text);
			}

			if (!required_cargo_list.empty()) {
				if (!msg.empty()) msg += '\n';
				msg += required_cargo_list;
			}
		}

		// Print out stockpiled cargo.

		if (stockpiling && _settings_client.gui.industry_tooltip_show_stockpiled) {
			for (const auto &a : industry->Accepted()) {
				if (a.cargo == INVALID_CARGO) continue;

				CargoSuffix suffix;
				GetCargoSuffix(CargoSuffixDirection::In, CargoSuffixType::View, industry, industry->type, industry_spec, a.cargo, &a - industry->accepted.get(), suffix);

				if (suffix.display == CargoSuffixDisplay::None || suffix.display == CargoSuffixDisplay::Text) {
					continue;
				}

				if (!msg.empty()) msg += '\n';

				msg += GetString(STR_INDUSTRY_VIEW_STOCKPILED_TOOLTIP, a.cargo, a.waiting, suffix.text);
			}
		}
	}

	if (_settings_client.gui.industry_tooltip_show_produced) {
		// Print out amounts of produced cargo.

		for (const auto &p : industry->Produced()) {
			if (p.cargo == INVALID_CARGO) continue;

			if (!msg.empty()) msg += '\n';

			CargoSuffix suffix;
			GetCargoSuffix(CargoSuffixDirection::Out, CargoSuffixType::View, industry, industry->type, industry_spec, p.cargo, &p - industry->produced.get(), suffix);

			msg += GetString(STR_INDUSTRY_VIEW_TRANSPORTED_TOOLTIP_DAILY,
					p.cargo, PeepDayOfLastMonth(p.history[LAST_MONTH].production), suffix.text, ToPercent8(p.history[LAST_MONTH].PctTransported()));
		}
	}

	if (!msg.empty()) {
		GuiShowTooltips(w, GetEncodedRawString(msg), TooltipCloseCondition::HoverViewport);
	}
}
