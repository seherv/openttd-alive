/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file textbuf_gui.h Stuff related to the text buffer GUI. */

#ifndef TEXTBUF_GUI_H
#define TEXTBUF_GUI_H

#include "window_type.h"
#include "string_type.h"
#include "strings_id_type.h"

#include <memory>
#include <vector>

/** Flags used in ShowQueryString() call */
enum class QueryStringFlag : uint8_t {
	AcceptUnchanged, ///< return success even when the text didn't change
	EnableDefault,   ///< enable the 'Default' button ("\0" is returned)
	LengthIsInChars, ///< the length of the string is counted in characters
	EnableMove, ///< enable the 'Move' button
	Password,        ///< password entry box, show warning about password security
	DefaultIsDelete, ///< Default button is labelled 'Delete'
};

/** Bitset of \c QueryStringFlag elements. */
using QueryStringFlags = EnumBitSet<QueryStringFlag, uint8_t>;

/** Callback procedure for the ShowQuery method. */
typedef void QueryCallbackProc(Window*, bool);

/**
 * Information needed by QueryStringWindow for each editbox.
 */
struct QueryEditboxDescription
{
	/** Text to populate the editbox with initially */
	std::string_view str;
	/** Text shown in the on-screen keyboard's title bar */
	StringID caption;
	/**
	 * Text of the label in the query window before this string.
	 *
	 * Set to #INVALID_STRING_ID when not required
	 */
	StringID label;
	/** Filters out unwanted character input */
	CharSetFilter afilter;
	/**
	 * Maximum length of the text, including the terminating '\0'.
	 *
	 * Whether this is in bytes or in characters depends on QueryStringFlags.
	 */
	uint max_size;
};

void ShowQueryString(const std::span<QueryEditboxDescription, 1> &ed, StringID window_caption, Window *parent, QueryStringFlags flags);
void ShowQueryString(const std::span<QueryEditboxDescription, 2> &ed, StringID window_caption, Window *parent, QueryStringFlags flags);
void ShowQueryString(std::string_view str, StringID caption, uint max_len, Window *parent, CharSetFilter afilter, QueryStringFlags flags);
void ShowQueryString(std::string_view str, EncodedString &&caption, uint maxsize, Window *parent, CharSetFilter afilter, QueryStringFlags flags);
/** One entry of a query window's ideas list. */
struct QueryStringIdea {
	std::string label; ///< What the list shows.
	std::string text; ///< What picking it puts in the edit box.
	uint64_t key = 0; ///< The idea's identity, passed back to #QueryStringIdeas::Apply.
	bool current = false; ///< The renamed object already carries this idea.
};

/** The ideas a query window lists beside its edit box, and what OK does with one picked and left unchanged. */
struct QueryStringIdeas {
	StringID tooltip; ///< Tooltip of the ideas button.
	StringID none_tooltip; ///< Tooltip of the ideas button while no idea fits.

	QueryStringIdeas(StringID tooltip, StringID none_tooltip) : tooltip(tooltip), none_tooltip(none_tooltip) {}
	virtual ~QueryStringIdeas() = default;

	/** The ideas that fit now, in the order the list shows them. */
	virtual std::vector<QueryStringIdea> List() const = 0;

	/** Apply the idea known by @p key, in place of passing on the text. */
	virtual void Apply(uint64_t key) const = 0;
};

void ShowQueryStringIdeas(std::string_view str, StringID caption, uint max_len, Window *parent, CharSetFilter afilter, QueryStringFlags flags, std::unique_ptr<QueryStringIdeas> ideas);
void ShowQuery(EncodedString &&caption, EncodedString &&message, Window *parent, QueryCallbackProc *callback, bool focus = false);

void UpdateQueryStringDefault(std::string_view str);

/** The number of 'characters' on the on-screen keyboard. */
static const uint OSK_KEYBOARD_ENTRIES = 50;

/**
 * The number of characters has to be OSK_KEYBOARD_ENTRIES. However, these
 * have to be UTF-8 encoded, which means up to 4 bytes per character.
 */
extern std::string _keyboard_opt[2];

#endif /* TEXTBUF_GUI_H */
