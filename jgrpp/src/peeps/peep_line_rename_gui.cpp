/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_rename_gui.cpp The window that changes a line's code and name (DESIGN.md Line names). */

#include "../stdafx.h"
#include "peep_line_rename_gui.h"
#include "peep_line_cmd.h"
#include "peep_line_name.h"
#include "../command_func.h"
#include "../core/format.hpp"
#include "../core/string_consumer.hpp"
#include "../gfx_func.h"
#include "../group_type.h"
#include "../querystring_gui.h"
#include "../strings_func.h"
#include "../table/sprites.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../widgets/peep_line_widget.h"
#include "../table/strings.h"

#include <algorithm>
#include <string>
#include <vector>

#include "../safeguards.h"

/** Digits of #LINE_MAX_NUMBER. */
static constexpr uint NUMBER_DIGITS = 3;

struct LineRenameWindow : Window {
	QueryString letters_box{LINE_MAX_LETTERS * MAX_CHAR_LENGTH + 1, LINE_MAX_LETTERS + 1};
	QueryString number_box{NUMBER_DIGITS + 1};
	QueryString name_box{MAX_LENGTH_GROUP_NAME_CHARS * MAX_CHAR_LENGTH, MAX_LENGTH_GROUP_NAME_CHARS};
	std::string name_shown;   ///< The name in the box when the window opened.
	std::string name_default; ///< The name the line has without one of the player's.

	LineRenameWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		const Line &line = *Line::Get(static_cast<LineID>(number));
		const bool rail = line.IsRail();
		this->name_default = this->FillName(LineDefaultName(line));
		this->name_shown = this->FillName(rail ? LineShortName(line) : LineRouteWords(line));
		this->letters_box.text.Assign(line.letters);
		if (!rail) this->number_box.text.Assign(fmt::format("{}", line.number));
		this->number_box.text.afilter = CS_NUMERAL;
		this->querystrings[WID_LN_LETTERS] = &this->letters_box;
		this->querystrings[WID_LN_NUMBER] = &this->number_box;
		this->querystrings[WID_LN_NAME] = &this->name_box;
		for (QueryString *box : {&this->letters_box, &this->number_box, &this->name_box}) {
			box->ok_button = WID_LN_OK;
			box->cancel_button = WID_LN_CLOSE;
		}
		this->flags.Set(WindowFlag::NoTabFastForward);

		this->CreateNestedTree();
		this->GetWidget<NWidgetStacked>(WID_LN_NUMBER_SEL)->SetDisplayedPlane(rail ? SZSP_NONE : 0);
		this->FinishInitNested(number);
		this->owner = line.GetOwner();
		this->SetFocusedWidget(WID_LN_LETTERS);
	}

	/** Put @p name in its box. Returns what the box holds of it, as a long one is cut. */
	std::string FillName(std::string_view name)
	{
		this->name_box.text.Assign(name);
		return std::string{this->name_box.text.GetText()};
	}

	/** Width of a text box that shows @p widest with the caret after it, beside its clear button. */
	static uint BoxWidth(std::string_view widest)
	{
		return GetStringBoundingBox(widest).width + GetStringBoundingBox("_").width + WidgetDimensions::scaled.framerect.Horizontal() + GetScaledSpriteSize(SPR_IMG_DELETE_LEFT).width + WidgetDimensions::scaled.imgbtn.Horizontal();
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_LN_LETTERS_LABEL:
			case WID_LN_NAME_LABEL:
				size.width = std::max(GetStringBoundingBox(STR_LINE_RENAME_LETTERS).width, GetStringBoundingBox(STR_LINE_RENAME_NAME).width);
				break;
			case WID_LN_LETTERS:
				size.width = BoxWidth(std::string(LINE_MAX_LETTERS, 'W'));
				break;
			case WID_LN_NUMBER:
				size.width = BoxWidth(GetString(STR_JUST_INT, LINE_MAX_NUMBER));
				break;
			default:
				break;
		}
	}

	/** Tab goes round the boxes. */
	EventState OnKeyPress([[maybe_unused]] char32_t key, uint16_t keycode) override
	{
		if (keycode != WKC_TAB && keycode != (WKC_TAB | WKC_SHIFT)) return EventState::NotHandled;
		if (_focused_window != this) return EventState::NotHandled;
		std::vector<WidgetID> boxes = {WID_LN_LETTERS, WID_LN_NAME};
		if (this->GetWidget<NWidgetStacked>(WID_LN_NUMBER_SEL)->shown_plane == 0) boxes.insert(boxes.begin() + 1, WID_LN_NUMBER);
		const auto focused = std::ranges::find(boxes, this->nested_focus == nullptr ? INVALID_WIDGET : this->nested_focus->GetIndex());
		const size_t at = focused == boxes.end() ? boxes.size() - 1 : static_cast<size_t>(focused - boxes.begin());
		const size_t step = keycode == WKC_TAB ? 1 : boxes.size() - 1;
		this->SetFocusedWidget(boxes[(at + step) % boxes.size()]);
		this->SetDirty();
		return EventState::Handled;
	}

	void FillDefaults(const Line &line)
	{
		const std::string letters = LineDefaultLetters(line, LineDefaultPlace(line));
		this->name_default = this->FillName(LineDefaultName(line));
		this->letters_box.text.Assign(letters);
		if (!line.IsRail()) this->number_box.text.Assign(fmt::format("{}", LineDefaultNumber(line, letters)));
		this->SetDirty();
	}

	void Save(const Line &line)
	{
		std::string letters{this->letters_box.text.GetText()};
		std::ranges::transform(letters, letters.begin(), [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; });
		const uint32_t number = line.IsRail() ? 0 : ParseInteger<uint32_t>(this->number_box.text.GetText()).value_or(0);
		const std::string_view name = this->name_box.text.GetText();
		LineNameChoice choice = LineNameChoice::Own;
		if (name.empty() || name == this->name_default) {
			choice = LineNameChoice::Default;
		} else if (name == this->name_shown) {
			choice = LineNameChoice::Keep;
		}
		const std::string own_name = choice == LineNameChoice::Own ? std::string{name} : std::string{};
		if (Command<Commands::RenameLine>::Post(STR_ERROR_LINE_CAN_T_RENAME, line.index, letters, static_cast<uint16_t>(number), choice, own_name)) this->Close();
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		const Line *line = Line::GetIfValid(static_cast<LineID>(this->window_number));
		if (line == nullptr) return;
		switch (widget) {
			case WID_LN_CLOSE:
				this->Close();
				break;
			case WID_LN_DEFAULT:
				this->FillDefaults(*line);
				break;
			case WID_LN_OK:
				this->Save(*line);
				break;
			default:
				break;
		}
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_line_rename_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Grey, WID_LN_CLOSE),
		NWidget(WWT_CAPTION, Colours::Grey), SetStringTip(STR_LINE_RENAME_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::Grey),
		NWidget(WWT_STICKYBOX, Colours::Grey),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Grey),
		NWidget(NWID_VERTICAL), SetPIP(0, WidgetDimensions::unscaled.vsep_normal, 0), SetPadding(3, 8, 3, 4),
			NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_wide, 0),
				NWidget(WWT_TEXT, Colours::Invalid, WID_LN_LETTERS_LABEL), SetStringTip(STR_LINE_RENAME_LETTERS),
				NWidget(WWT_EDITBOX, Colours::Grey, WID_LN_LETTERS), SetStringTip(STR_LINE_RENAME_LETTERS_OSKTITLE, STR_LINE_RENAME_LETTERS_TOOLTIP),
				NWidget(NWID_SELECTION, Colours::Invalid, WID_LN_NUMBER_SEL),
					NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_wide, 0),
						NWidget(WWT_TEXT, Colours::Invalid), SetStringTip(STR_LINE_RENAME_NUMBER),
						NWidget(WWT_EDITBOX, Colours::Grey, WID_LN_NUMBER), SetStringTip(STR_LINE_RENAME_NUMBER_OSKTITLE, STR_LINE_RENAME_NUMBER_TOOLTIP),
					EndContainer(),
				EndContainer(),
				NWidget(NWID_SPACER), SetFill(1, 0),
			EndContainer(),
			NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_wide, 0),
				NWidget(WWT_TEXT, Colours::Invalid, WID_LN_NAME_LABEL), SetStringTip(STR_LINE_RENAME_NAME),
				NWidget(WWT_EDITBOX, Colours::Grey, WID_LN_NAME), SetMinimalSize(131, 0), SetFill(1, 0), SetStringTip(STR_LINE_RENAME_NAME_OSKTITLE, STR_LINE_RENAME_NAME_TOOLTIP),
			EndContainer(),
		EndContainer(),
	EndContainer(),
	NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_LN_DEFAULT), SetMinimalSize(0, 12), SetFill(1, 0), SetStringTip(STR_BUTTON_DEFAULT, STR_LINE_RENAME_DEFAULT_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_LN_OK), SetMinimalSize(0, 12), SetFill(1, 0), SetStringTip(STR_BUTTON_OK),
	EndContainer(),
};

static WindowDesc _line_rename_desc(__FILE__, __LINE__,
	WindowPosition::Center, {}, 0, 0,
	WindowClass::LineRename, WindowClass::None,
	{},
	_nested_line_rename_widgets
);

void ShowLineRenameWindow(const Line &line)
{
	AllocateWindowDescFront<LineRenameWindow>(_line_rename_desc, line.index);
}
