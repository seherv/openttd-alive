/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file townname.cpp %Town name generators. */

#include "stdafx.h"
#include "string_func.h"
#include "townname_func.h"
#include "town.h"
#include "scope.h"
#include "strings_func.h"
#include "core/random_func.hpp"
#include "genworld.h"
#include "gfx_layout.h"
#include "core/string_builder.hpp"
#include "strings_internal.h"

#include <algorithm>
#include <span>

#include "table/townname.h"
#include "table/townname_bugos.h"

#include "safeguards.h"


/**
 * Initializes this struct from town data
 * @param t town for which we will be printing name later
 */
TownNameParams::TownNameParams(const Town *t) :
		grfid(t->townnamegrfid), // by default, use supplied data
		type(t->townnametype)
{
	if (!t->townnamegrfid.Empty() && GetGRFTownName(t->townnamegrfid) == nullptr) {
		/* Fallback to the first built in town name (English). */
		this->grfid = {};
		this->type = SPECSTR_TOWNNAME_START;
		return;
	}
}


/**
 * Fills builder with specified town name.
 * @param builder       The string builder.
 * @param par           Town name parameters.
 * @param townnameparts 'Encoded' town name.
 */
static void GetTownName(StringBuilder builder, const TownNameParams *par, uint32_t townnameparts)
{
	if (par->grfid.Empty()) {
		auto tmp_params = MakeParameters(townnameparts);
		GetStringWithArgs(builder, static_cast<StringID>(par->type), tmp_params);
		return;
	}

	GRFTownNameGenerate(builder, par->grfid, par->type, townnameparts);
}

/**
 * Get the town name for the given parameters and parts.
 * @param par Town name parameters.
 * @param townnameparts 'Encoded' town name.
 * @return The town name.
 */
std::string GetTownName(const TownNameParams *par, uint32_t townnameparts)
{
	format_buffer result;
	StringBuilder builder(result);
	GetTownName(builder, par, townnameparts);
	return result.to_string();
}

/**
 * Fills builder with town's name.
 * @param builder String builder.
 * @param t       The town to get the name from.
 */
void GetTownName(StringBuilder builder, const Town *t)
{
	TownNameParams par(t);
	GetTownName(builder, &par, t->townnameparts);
}

/**
 * Get the name of the given town.
 * @param t The town to get the name for.
 * @return The town name.
 */
std::string GetTownName(const Town *t)
{
	TownNameParams par(t);
	return GetTownName(&par, t->townnameparts);
}


/**
 * Verifies the town name is valid and unique.
 * @param r random bits
 * @param par town name parameters
 * @param town_names if a name is generated, check its uniqueness with the set
 * @return true iff name is valid and unique
 */
bool VerifyTownName(uint32_t r, const TownNameParams *par, TownNames *town_names)
{
	format_buffer name;
	GetTownName(StringBuilder(name), par, r);

	/* Check size and width */
	if (Utf8StringLength(name.c_str()) >= MAX_LENGTH_TOWN_NAME_CHARS) return false;

	if (town_names != nullptr) {
		std::string str = name.to_string();
		if (town_names->find(str) != town_names->end()) return false;
		town_names->insert(std::move(str));
	} else {
		for (const Town *t : Town::Iterate()) {
			/* We can't just compare the numbers since
			 * several numbers may map to a single name. */
			if ((std::string_view)name == t->GetCachedName()) return false;
		}
	}

	return true;
}


/**
 * Generates valid town name.
 * @param randomizer the source of random data for generating the name
 * @param townnameparts if a name is generated, it's stored there
 * @param town_names if a name is generated, check its uniqueness with the set
 * @param site where the town stands, which Bugos names keep in their seed to pick fitting words
 * @return true iff a name was generated
 */
bool GenerateTownName(Randomizer &randomizer, uint32_t *townnameparts, TownNames *town_names, TownNameSite site)
{
	TownNameParams par(_settings_game.game_creation.town_name);
	const bool bugos = IsBugosTownNameStyle(_settings_game.game_creation.town_name);

	/* Do not set i too low, since when we run out of names, we loop
	 * for #tries only one time anyway - then we stop generating more
	 * towns. Do not set it too high either, since looping through all
	 * the other towns may take considerable amount of time (10000 is
	 * too much). */
	for (int i = 1000; i != 0; i--) {
		uint32_t r = randomizer.Next();
		if (bugos) r = SetBugosTownNameSite(r, site);
		if (!VerifyTownName(r, &par, town_names)) continue;

		*townnameparts = r;
		return true;
	}

	return false;
}



/**
 * Generates a number from given seed.
 * @param shift_by number of bits seed is shifted to the right
 * @param max generated number is in interval 0...max-1
 * @param seed seed
 * @return seed transformed to a number from given range
 */
static inline uint32_t SeedChance(uint8_t shift_by, size_t max, uint32_t seed)
{
	return (GB(seed, shift_by, 16) * ClampTo<uint16_t>(max)) >> 16;
}


/**
 * Generates a number from given seed. Uses different algorithm than SeedChance().
 * @param shift_by number of bits seed is shifted to the right
 * @param max generated number is in interval 0...max-1
 * @param seed seed
 * @return seed transformed to a number from given range
 */
static inline uint32_t SeedModChance(uint8_t shift_by, size_t max, uint32_t seed)
{
	/* This actually gives *MUCH* more even distribution of the values
	 * than SeedChance(), which is absolutely horrible in that. If
	 * you do not believe me, try with i.e. the Czech town names,
	 * compare the words (nicely visible on prefixes) generated by
	 * SeedChance() and SeedModChance(). Do not get discouraged by the
	 * never-use-modulo myths, which hold true only for the linear
	 * congruential generators (and Random() isn't such a generator).
	 * --pasky
	 * TODO: Perhaps we should use it for all the name generators? --pasky */
	return (seed >> shift_by) % max;
}


/**
 * Generates a number from given seed.
 * @param shift_by number of bits seed is shifted to the right
 * @param max generated number is in interval -bias...max-1
 * @param seed seed
 * @param bias minimum value that can be returned
 * @return seed transformed to a number from given range
 */
static inline int32_t SeedChanceBias(uint8_t shift_by, size_t max, uint32_t seed, int bias)
{
	return SeedChance(shift_by, max + bias, seed) - bias;
}


/**
 * Replaces a string beginning in 'org' with 'rep'.
 * @param org     string to replace
 * @param rep     string to be replaced with
 * @param str     string of the town name
 */
static void ReplaceWords(std::string_view org, std::string_view rep, std::span<char> str)
{
	assert(org.size() == rep.size());
	if (org.size() > str.size()) return;
	if (std::equal(str.begin(), str.begin() + org.size(), org.begin(), org.end())) std::copy(rep.begin(), rep.end(), str.begin());
}


/**
 * Replaces english curses and ugly letter combinations by nicer ones.
 * @param str      The string with the town name
 * @param original English (Original) generator was used
 */
static void ReplaceEnglishWords(std::span<char> str, bool original)
{
	if (original) ReplaceWords("Ce", "Ke", str);
	if (original) ReplaceWords("Ci", "Ki", str);
	ReplaceWords("Cunt", "East", str);
	ReplaceWords("Slag", "Pits", str);
	ReplaceWords("Slut", "Edin", str);
	if (!original) ReplaceWords("Fart", "Boot", str); // never happens with 'English (Original)'
	ReplaceWords("Drar", "Quar", str);
	ReplaceWords("Dreh", "Bash", str);
	ReplaceWords("Frar", "Shor", str);
	ReplaceWords("Grar", "Aber", str);
	ReplaceWords("Brar", "Over", str);
	ReplaceWords("Wrar", original ? "Inve" : "Stan", str);
}

/**
 * Generates English (Original) town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeEnglishOriginalTownName(StringBuilder output_builder, uint32_t seed)
{
	format_buffer str;
	StringBuilder builder(str);
	auto guard = scope_guard([&]() {
		output_builder.Put(str);
	});

	/* optional first segment */
	int i = SeedChanceBias(0, std::size(_name_original_english_1), seed, 50);
	if (i >= 0) builder += _name_original_english_1[i];

	/* mandatory middle segments */
	builder += _name_original_english_2[SeedChance(4,  std::size(_name_original_english_2), seed)];
	builder += _name_original_english_3[SeedChance(7,  std::size(_name_original_english_3), seed)];
	builder += _name_original_english_4[SeedChance(10, std::size(_name_original_english_4), seed)];
	builder += _name_original_english_5[SeedChance(13, std::size(_name_original_english_5), seed)];

	/* optional last segment */
	i = SeedChanceBias(15, std::size(_name_original_english_6), seed, 60);
	if (i >= 0) builder += _name_original_english_6[i];

	ReplaceEnglishWords({str.data(), str.size()}, true);
}


/**
 * Generates English (Additional) town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeEnglishAdditionalTownName(StringBuilder output_builder, uint32_t seed)
{
	format_buffer str;
	StringBuilder builder(str);
	auto guard = scope_guard([&]() {
		output_builder.Put(str);
	});

	/* optional first segment */
	int i = SeedChanceBias(0, std::size(_name_additional_english_prefix), seed, 50);
	if (i >= 0) builder += _name_additional_english_prefix[i];

	if (SeedChance(3, 20, seed) >= 14) {
		builder += _name_additional_english_1a[SeedChance(6, std::size(_name_additional_english_1a), seed)];
	} else {
		builder += _name_additional_english_1b1[SeedChance(6, std::size(_name_additional_english_1b1), seed)];
		builder += _name_additional_english_1b2[SeedChance(9, std::size(_name_additional_english_1b2), seed)];
		if (SeedChance(11, 20, seed) >= 4) {
			builder += _name_additional_english_1b3a[SeedChance(12, std::size(_name_additional_english_1b3a), seed)];
		} else {
			builder += _name_additional_english_1b3b[SeedChance(12, std::size(_name_additional_english_1b3b), seed)];
		}
	}

	builder += _name_additional_english_2[SeedChance(14, std::size(_name_additional_english_2), seed)];

	/* optional last segment */
	i = SeedChanceBias(15, std::size(_name_additional_english_3), seed, 60);
	if (i >= 0) builder += _name_additional_english_3[i];

	ReplaceEnglishWords({str.data(), str.size()}, false);
}


/**
 * Generates Austrian town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeAustrianTownName(StringBuilder builder, uint32_t seed)
{
	/* Bad, Maria, Gross, ... */
	int i = SeedChanceBias(0, std::size(_name_austrian_a1), seed, 15);
	if (i >= 0) builder += _name_austrian_a1[i];

	int j = 0;

	i = SeedChance(4, 6, seed);
	if (i >= 4) {
		/* Kaisers-kirchen */
		builder += _name_austrian_a2[SeedChance( 7, std::size(_name_austrian_a2), seed)];
		builder += _name_austrian_a3[SeedChance(13, std::size(_name_austrian_a3), seed)];
	} else if (i >= 2) {
		/* St. Johann */
		builder += _name_austrian_a5[SeedChance( 7, std::size(_name_austrian_a5), seed)];
		builder += _name_austrian_a6[SeedChance( 9, std::size(_name_austrian_a6), seed)];
		j = 1; // More likely to have a " an der " or " am "
	} else {
		/* Zell */
		builder += _name_austrian_a4[SeedChance( 7, std::size(_name_austrian_a4), seed)];
	}

	i = SeedChance(1, 6, seed);
	if (i >= 4 - j) {
		/* an der Donau (rivers) */
		builder += _name_austrian_f1[SeedChance(4, std::size(_name_austrian_f1), seed)];
		builder += _name_austrian_f2[SeedChance(5, std::size(_name_austrian_f2), seed)];
	} else if (i >= 2 - j) {
		/* am Dachstein (mountains) */
		builder += _name_austrian_b1[SeedChance(4, std::size(_name_austrian_b1), seed)];
		builder += _name_austrian_b2[SeedChance(5, std::size(_name_austrian_b2), seed)];
	}
}


/**
 * Generates German town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeGermanTownName(StringBuilder builder, uint32_t seed)
{
	uint seed_derivative = SeedChance(7, 28, seed);

	/* optional prefix */
	if (seed_derivative == 12 || seed_derivative == 19) {
		uint i = SeedChance(2, std::size(_name_german_pre), seed);
		builder += _name_german_pre[i];
	}

	/* mandatory middle segments including option of hardcoded name */
	uint i = SeedChance(3, std::size(_name_german_real) + std::size(_name_german_1), seed);
	if (i < std::size(_name_german_real)) {
		builder += _name_german_real[i];
	} else {
		builder += _name_german_1[i - std::size(_name_german_real)];

		i = SeedChance(5, std::size(_name_german_2), seed);
		builder += _name_german_2[i];
	}

	/* optional suffix */
	if (seed_derivative == 24) {
		i = SeedChance(9, std::size(_name_german_4_an_der) + std::size(_name_german_4_am), seed);
		if (i < std::size(_name_german_4_an_der)) {
			builder += _name_german_3_an_der[0];
			builder += _name_german_4_an_der[i];
		} else {
			builder += _name_german_3_am[0];
			builder += _name_german_4_am[i - std::size(_name_german_4_an_der)];
		}
	}
}


/**
 * Generates Latin-American town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeSpanishTownName(StringBuilder builder, uint32_t seed)
{
	builder += _name_spanish_real[SeedChance(0, std::size(_name_spanish_real), seed)];
}


/**
 * Generates French town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeFrenchTownName(StringBuilder builder, uint32_t seed)
{
	builder += _name_french_real[SeedChance(0, std::size(_name_french_real), seed)];
}


/**
 * Generates Silly town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeSillyTownName(StringBuilder builder, uint32_t seed)
{
	builder += _name_silly_1[SeedChance( 0, std::size(_name_silly_1), seed)];
	builder += _name_silly_2[SeedChance(16, std::size(_name_silly_2), seed)];
}


/**
 * Generates Swedish town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeSwedishTownName(StringBuilder builder, uint32_t seed)
{
	/* optional first segment */
	int i = SeedChanceBias(0, std::size(_name_swedish_1), seed, 50);
	if (i >= 0) builder += _name_swedish_1[i];

	/* mandatory middle segments including option of hardcoded name */
	if (SeedChance(4, 5, seed) >= 3) {
		builder += _name_swedish_2[SeedChance( 7, std::size(_name_swedish_2), seed)];
	} else {
		builder += _name_swedish_2a[SeedChance( 7, std::size(_name_swedish_2a), seed)];
		builder += _name_swedish_2b[SeedChance(10, std::size(_name_swedish_2b), seed)];
		builder += _name_swedish_2c[SeedChance(13, std::size(_name_swedish_2c), seed)];
	}

	builder += _name_swedish_3[SeedChance(16, std::size(_name_swedish_3), seed)];
}


/**
 * Generates Dutch town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeDutchTownName(StringBuilder builder, uint32_t seed)
{
	/* optional first segment */
	int i = SeedChanceBias(0, std::size(_name_dutch_1), seed, 50);
	if (i >= 0) builder += _name_dutch_1[i];

	/* mandatory middle segments including option of hardcoded name */
	if (SeedChance(6, 9, seed) > 4) {
		builder += _name_dutch_2[SeedChance( 9, std::size(_name_dutch_2), seed)];
	} else {
		builder += _name_dutch_3[SeedChance( 9, std::size(_name_dutch_3), seed)];
		builder += _name_dutch_4[SeedChance(12, std::size(_name_dutch_4), seed)];
	}

	builder += _name_dutch_5[SeedChance(15, std::size(_name_dutch_5), seed)];
}


/**
 * Generates Finnish town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeFinnishTownName(StringBuilder output_builder, uint32_t seed)
{
	format_buffer str;
	StringBuilder builder(str);
	auto guard = scope_guard([&]() {
		output_builder.Put(str);
	});

	/* Select randomly if town name should consists of one or two parts. */
	if (SeedChance(0, 15, seed) >= 10) {
		builder += _name_finnish_real[SeedChance(2, std::size(_name_finnish_real), seed)];
		return;
	}

	if (SeedChance(0, 15, seed) >= 5) {
		/* A two-part name by combining one of _name_finnish_1 + "la"/"lä"
		 * The reason for not having the contents of _name_finnish_{1,2} in the same table is
		 * that the ones in _name_finnish_2 are not good for this purpose. */
		uint sel = SeedChance( 0, std::size(_name_finnish_1), seed);
		builder += _name_finnish_1[sel];

		if (!str.empty() && str.back() == 'i') str.back() = 'e';

		std::string_view view = str;
		if (view.find_first_of("aouAOU") != std::string_view::npos) {
			builder += "la";
		} else {
			builder += "l\u00e4";
		}
		return;
	}

	/* A two-part name by combining one of _name_finnish_{1,2} + _name_finnish_3.
	 * Why aren't _name_finnish_{1,2} just one table? See above. */
	uint sel = SeedChance(2, std::size(_name_finnish_1) + std::size(_name_finnish_2), seed);
	if (sel >= std::size(_name_finnish_1)) {
		builder += _name_finnish_2[sel - std::size(_name_finnish_1)];
	} else {
		builder += _name_finnish_1[sel];
	}

	builder += _name_finnish_3[SeedChance(10, std::size(_name_finnish_3), seed)];
}


/**
 * Generates Polish town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakePolishTownName(StringBuilder builder, uint32_t seed)
{
	/* optional first segment */
	uint i = SeedChance(0,
			std::size(_name_polish_2_o) + std::size(_name_polish_2_m) +
			std::size(_name_polish_2_f) + std::size(_name_polish_2_n),
			seed);
	uint j = SeedChance(2, 20, seed);


	if (i < std::size(_name_polish_2_o)) {
		builder += _name_polish_2_o[SeedChance(3, std::size(_name_polish_2_o), seed)];
		return;
	}

	if (i < std::size(_name_polish_2_m) + std::size(_name_polish_2_o)) {
		if (j < 4) {
			builder += _name_polish_1_m[SeedChance(5, std::size(_name_polish_1_m), seed)];
		}

		builder += _name_polish_2_m[SeedChance(7, std::size(_name_polish_2_m), seed)];

		if (j >= 4 && j < 16) {
			builder += _name_polish_3_m[SeedChance(10, std::size(_name_polish_3_m), seed)];
		}

		return;
	}

	if (i < std::size(_name_polish_2_f) + std::size(_name_polish_2_m) + std::size(_name_polish_2_o)) {
		if (j < 4) {
			builder += _name_polish_1_f[SeedChance(5, std::size(_name_polish_1_f), seed)];
		}

		builder += _name_polish_2_f[SeedChance(7, std::size(_name_polish_2_f), seed)];

		if (j >= 4 && j < 16) {
			builder += _name_polish_3_f[SeedChance(10, std::size(_name_polish_3_f), seed)];
		}

		return;
	}

	if (j < 4) {
		builder += _name_polish_1_n[SeedChance(5, std::size(_name_polish_1_n), seed)];
	}

	builder += _name_polish_2_n[SeedChance(7, std::size(_name_polish_2_n), seed)];

	if (j >= 4 && j < 16) {
		builder += _name_polish_3_n[SeedChance(10, std::size(_name_polish_3_n), seed)];
	}

	return;
}


/**
 * Generates Czech town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeCzechTownName(StringBuilder output_builder, uint32_t seed)
{
	format_buffer str;
	StringBuilder builder(str);
	auto guard = scope_guard([&]() {
		output_builder.Put(str);
	});

	/* 1:3 chance to use a real name. */
	if (SeedModChance(0, 4, seed) == 0) {
		builder += _name_czech_real[SeedModChance(4, std::size(_name_czech_real), seed)];
		return;
	}

	/* Probability of prefixes/suffixes
	 * 0..11 prefix, 12..13 prefix+suffix, 14..17 suffix, 18..31 nothing */
	int prob_tails = SeedModChance(2, 32, seed);
	bool do_prefix = prob_tails < 12;
	bool do_suffix = prob_tails > 11 && prob_tails < 17;
	bool dynamic_subst;

	/* IDs of the respective parts */
	int prefix = 0, ending = 0, suffix = 0;
	size_t postfix = 0;
	size_t stem;

	/* The select criteria. */
	CzechGender gender;
	CzechChooseFlags choose;
	CzechAllowFlags allow;

	if (do_prefix) prefix = SeedModChance(5, std::size(_name_czech_adj) * 12, seed) / 12;
	if (do_suffix) suffix = SeedModChance(7, std::size(_name_czech_suffix), seed);
	/* 3:1 chance 3:1 to use dynamic substantive */
	stem = SeedModChance(9,
			std::size(_name_czech_subst_full) + 3 * std::size(_name_czech_subst_stem),
			seed);
	if (stem < std::size(_name_czech_subst_full)) {
		/* That was easy! */
		dynamic_subst = false;
		gender = _name_czech_subst_full[stem].gender;
		choose = _name_czech_subst_full[stem].choose;
		allow = _name_czech_subst_full[stem].allow;
	} else {
		uint map[std::size(_name_czech_subst_ending)];
		int ending_start = -1, ending_stop = -1;

		/* Load the substantive */
		dynamic_subst = true;
		stem -= std::size(_name_czech_subst_full);
		stem %= std::size(_name_czech_subst_stem);
		gender = _name_czech_subst_stem[stem].gender;
		choose = _name_czech_subst_stem[stem].choose;
		allow = _name_czech_subst_stem[stem].allow;

		/* Load the postfix (1:1 chance that a postfix will be inserted) */
		postfix = SeedModChance(14, std::size(_name_czech_subst_postfix) * 2, seed);

		if (choose.Test(CzechChooseFlag::Postfix)) {
			/* Always get a real postfix. */
			postfix %= std::size(_name_czech_subst_postfix);
		}
		if (choose.Test(CzechChooseFlag::NoPostfix)) {
			/* Always drop a postfix. */
			postfix += std::size(_name_czech_subst_postfix);
		}
		if (postfix < std::size(_name_czech_subst_postfix)) {
			choose.Set(CzechChooseFlag::Postfix);
		} else {
			choose.Set(CzechChooseFlag::NoPostfix);
		}

		/* Localize the array segment containing a good gender */
		for (ending = 0; ending < (int)std::size(_name_czech_subst_ending); ending++) {
			const CzechNameSubst *e = &_name_czech_subst_ending[ending];

			if (gender == CZG_FREE ||
					(gender == CZG_NFREE && e->gender != CZG_SNEUT && e->gender != CZG_PNEUT) ||
					 gender == e->gender) {
				if (ending_start < 0) {
					ending_start = ending;
				}
			} else if (ending_start >= 0) {
				ending_stop = ending - 1;
				break;
			}
		}
		if (ending_stop < 0) {
			/* Whoa. All the endings matched. */
			ending_stop = ending - 1;
		}

		/* Make a sequential map of the items with good mask */
		size_t i = 0;
		for (ending = ending_start; ending <= ending_stop; ending++) {
			const CzechNameSubst *e = &_name_czech_subst_ending[ending];

			if (e->choose.All(choose) && e->allow.Any(allow)) {
				map[i++] = ending;
			}
		}
		assert(i > 0);

		/* Load the ending */
		ending = map[SeedModChance(16, (int)i, seed)];
		/* Override possible CZG_*FREE; this must be a real gender,
		 * otherwise we get overflow when modifying the adjectivum. */
		gender = _name_czech_subst_ending[ending].gender;
		assert(gender != CZG_FREE && gender != CZG_NFREE);
	}

	if (do_prefix && !_name_czech_adj[prefix].choose.All(choose)) {
		/* Throw away non-matching prefix. */
		do_prefix = false;
	}

	/* Now finally construct the name */
	if (do_prefix) {
		CzechPattern pattern = _name_czech_adj[prefix].pattern;

		builder += _name_czech_adj[prefix].name;
		builder += _name_czech_patmod[gender][pattern];
		builder += ' ';
	}

	if (dynamic_subst) {
		builder += _name_czech_subst_stem[stem].name;
		if (postfix < std::size(_name_czech_subst_postfix)) {
			std::string_view poststr = _name_czech_subst_postfix[postfix];
			std::string_view endstr = _name_czech_subst_ending[ending].name;

			/* Kill the "avava" and "Jananna"-like cases */
			if (poststr[1] != 'v' || poststr[1] != endstr[1]) {
				builder += poststr;
			}
		}
		builder += _name_czech_subst_ending[ending].name;
	} else {
		builder += _name_czech_subst_full[stem].name;
	}

	if (do_suffix) {
		builder += " ";
		builder += _name_czech_suffix[suffix];
	}
}


/**
 * Generates Romanian town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeRomanianTownName(StringBuilder builder, uint32_t seed)
{
	builder += _name_romanian_real[SeedChance(0, std::size(_name_romanian_real), seed)];
}


/**
 * Generates Slovak town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeSlovakTownName(StringBuilder builder, uint32_t seed)
{
	builder += _name_slovak_real[SeedChance(0, std::size(_name_slovak_real), seed)];
}


/**
 * Generates Norwegian town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeNorwegianTownName(StringBuilder builder, uint32_t seed)
{
	/* Use first 4 bit from seed to decide whether or not this town should
	 * have a real name 3/16 chance.  Bit 0-3 */
	if (SeedChance(0, 15, seed) < 3) {
		/* Use 7bit for the realname table index.  Bit 4-10 */
		builder += _name_norwegian_real[SeedChance(4, std::size(_name_norwegian_real), seed)];
		return;
	}

	/* Use 7bit for the first fake part.  Bit 4-10 */
	builder += _name_norwegian_1[SeedChance(4, std::size(_name_norwegian_1), seed)];
	/* Use 7bit for the last fake part.  Bit 11-17 */
	builder += _name_norwegian_2[SeedChance(11, std::size(_name_norwegian_2), seed)];
}


/**
 * Generates Hungarian town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeHungarianTownName(StringBuilder builder, uint32_t seed)
{
	if (SeedChance(12, 15, seed) < 3) {
		builder += _name_hungarian_real[SeedChance(0, std::size(_name_hungarian_real), seed)];
		return;
	}

	/* optional first segment */
	uint i = SeedChance(3, std::size(_name_hungarian_1) * 3, seed);
	if (i < std::size(_name_hungarian_1)) builder += _name_hungarian_1[i];

	/* mandatory middle segments */
	builder += _name_hungarian_2[SeedChance(3, std::size(_name_hungarian_2), seed)];
	builder += _name_hungarian_3[SeedChance(6, std::size(_name_hungarian_3), seed)];

	/* optional last segment */
	i = SeedChance(10, std::size(_name_hungarian_4) * 3, seed);
	if (i < std::size(_name_hungarian_4)) {
		builder += _name_hungarian_4[i];
	}
}


/**
 * Generates Swiss town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeSwissTownName(StringBuilder builder, uint32_t seed)
{
	builder += _name_swiss_real[SeedChance(0, std::size(_name_swiss_real), seed)];
}


/**
 * Generates Danish town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeDanishTownName(StringBuilder builder, uint32_t seed)
{
	/* optional first segment */
	int i = SeedChanceBias(0, std::size(_name_danish_1), seed, 50);
	if (i >= 0) builder += _name_danish_1[i];

	/* middle segments removed as this algorithm seems to create much more realistic names */
	builder += _name_danish_2[SeedChance( 7, std::size(_name_danish_2), seed)];
	builder += _name_danish_3[SeedChance(16, std::size(_name_danish_3), seed)];
}


/**
 * Generates Turkish town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeTurkishTownName(StringBuilder builder, uint32_t seed)
{
	uint i = SeedModChance(0, 5, seed);

	switch (i) {
		case 0:
			builder += _name_turkish_prefix[SeedModChance( 2, std::size(_name_turkish_prefix), seed)];

			/* middle segment */
			builder += _name_turkish_middle[SeedModChance( 4, std::size(_name_turkish_middle), seed)];

			/* optional suffix */
			if (SeedModChance(0, 7, seed) == 0) {
				builder += _name_turkish_suffix[SeedModChance( 10, std::size(_name_turkish_suffix), seed)];
			}
			break;

		case 1: case 2:
			builder += _name_turkish_prefix[SeedModChance( 2, std::size(_name_turkish_prefix), seed)];
			builder += _name_turkish_suffix[SeedModChance( 4, std::size(_name_turkish_suffix), seed)];
			break;

		default:
			builder += _name_turkish_real[SeedModChance( 4, std::size(_name_turkish_real), seed)];
			break;
	}
}


/**
 * Generates Italian town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeItalianTownName(StringBuilder builder, uint32_t seed)
{
	if (SeedModChance(0, 6, seed) == 0) { // real city names
		builder += _name_italian_real[SeedModChance(4, std::size(_name_italian_real), seed)];
		return;
	}

	static const std::string_view mascul_femin_italian[] = {
		"o",
		"a",
	};

	if (SeedModChance(0, 8, seed) == 0) { // prefix
		builder += _name_italian_pref[SeedModChance(11, std::size(_name_italian_pref), seed)];
	}

	uint i = SeedChance(0, 2, seed);
	if (i == 0) { // masculine form
		builder += _name_italian_1m[SeedModChance(4, std::size(_name_italian_1m), seed)];
	} else { // feminine form
		builder += _name_italian_1f[SeedModChance(4, std::size(_name_italian_1f), seed)];
	}

	if (SeedModChance(3, 3, seed) == 0) {
		builder += _name_italian_2[SeedModChance(11, std::size(_name_italian_2), seed)];
		builder += mascul_femin_italian[i];
	} else {
		builder += _name_italian_2i[SeedModChance(16, std::size(_name_italian_2i), seed)];
	}

	if (SeedModChance(15, 4, seed) == 0) {
		if (SeedModChance(5, 2, seed) == 0) { // generic suffix
			builder += _name_italian_3[SeedModChance(4, std::size(_name_italian_3), seed)];
		} else { // river name suffix
			builder += _name_italian_river1[SeedModChance(4, std::size(_name_italian_river1), seed)];
			builder += _name_italian_river2[SeedModChance(16, std::size(_name_italian_river2), seed)];
		}
	}
}


/**
 * Generates Catalan town name from given seed.
 * @param builder string builder
 * @param seed town name seed
 */
static void MakeCatalanTownName(StringBuilder builder, uint32_t seed)
{
	if (SeedModChance(0, 3, seed) == 0) { // real city names
		builder += _name_catalan_real[SeedModChance(4, std::size(_name_catalan_real), seed)];
		return;
	}

	if (SeedModChance(0, 2, seed) == 0) { // prefix
		builder += _name_catalan_pref[SeedModChance(11, std::size(_name_catalan_pref), seed)];
	}

	uint i = SeedChance(0, 2, seed);
	if (i == 0) { // masculine form
		builder += _name_catalan_1m[SeedModChance(4, std::size(_name_catalan_1m), seed)];
		builder += _name_catalan_2m[SeedModChance(11, std::size(_name_catalan_2m), seed)];
	} else { // feminine form
		builder += _name_catalan_1f[SeedModChance(4, std::size(_name_catalan_1f), seed)];
		builder += _name_catalan_2f[SeedModChance(11, std::size(_name_catalan_2f), seed)];
	}

	if (SeedModChance(15, 5, seed) == 0) {
		if (SeedModChance(5, 2, seed) == 0) { // generic suffix
			builder += _name_catalan_3[SeedModChance(4, std::size(_name_catalan_3), seed)];
		} else { // river name suffix
			builder += _name_catalan_river1[SeedModChance(4, std::size(_name_catalan_river1), seed)];
		}
	}
}


/** The shapes of a Bugos name. All carry a creature but Abstract. */
enum class BugoShape : uint8_t {
	HeadOf,   ///< Valle de las Gaviotas, Seagull Valley or Valley of the Seagulls.
	Fused,    ///< Valdegaviotas, Seagulldale.
	Place,    ///< El Grajal, The Rookery.
	Saint,    ///< Santa Cruz del Grillo, Holy Cross of the Cricket.
	Alone,    ///< Los Cuervos, The Ravens.
	Canta,    ///< Cantagrillos, Cricketsong.
	Bena,     ///< Benagrillo, Cricketham.
	Casa,     ///< Casagrillo, Crickethouse.
	Abstract, ///< Rincón de la Victoria, Victory Nook.
	Hyphen,   ///< Gaviota-Cala, Seagull-Cove.
	Sibling,  ///< Drawn only: a one-word name with el Grande or el Chico, or a diminutive place-of word.
	Seaside,  ///< Drawn only: a one-word name with Pueblo inland or Costa by the sea.
};

/** A shape's share of names, before the fallbacks of a creature that cannot fill it. */
struct BugoShapeShare {
	BugoShape shape;
	uint8_t percent;
};

static constexpr BugoShapeShare BUGO_SHAPE_SHARES[] = {
	{BugoShape::HeadOf, 28}, {BugoShape::Fused, 14}, {BugoShape::Place, 9}, {BugoShape::Saint, 10},
	{BugoShape::Alone, 9}, {BugoShape::Canta, 7}, {BugoShape::Bena, 5}, {BugoShape::Casa, 4},
	{BugoShape::Sibling, 4}, {BugoShape::Abstract, 4}, {BugoShape::Hyphen, 3}, {BugoShape::Seaside, 3},
};

static constexpr uint BugoShareTotal()
{
	uint total = 0;
	for (const BugoShapeShare &share : BUGO_SHAPE_SHARES) total += share.percent;
	return total;
}
static_assert(BugoShareTotal() == 100);

/** The one-word shapes a Sibling or Seaside name builds on. */
static constexpr BugoShape BUGO_ONE_WORD_SHAPES[] = {
	BugoShape::Fused, BugoShape::Place, BugoShape::Alone, BugoShape::Canta, BugoShape::Bena, BugoShape::Casa,
};

/** What follows a name's words, or in English leads them. */
enum class BugoTail : uint8_t {
	None,
	Qualifier, ///< Viejo, Old.
	Site,      ///< The site's tail: de Mar, on Sea.
	Grande,    ///< el Grande, Great.
	Chico,     ///< el Chico, Little.
	Pueblo,    ///< Pueblo, Village.
	Costa,     ///< Costa, Coast.
};

/** The seed bits that hold a Bugos name's site. */
static constexpr uint8_t BUGOS_SITE_SHIFT = 29;
static constexpr uint8_t BUGOS_SITE_BITS = 3;
/* Every 3-bit value must name a site, since a client founding a town picks the seed bits. */
static_assert(to_underlying(TownNameSite::End) == (1 << BUGOS_SITE_BITS));
/** Set on a hamlet named after its parent, whose other bits it keeps, so its words are the parent's with Pueblo or Costa. */
static constexpr uint8_t BUGOS_SIBLING_BIT = 28;
/** With the sibling bit, Costa rather than Pueblo. */
static constexpr uint8_t BUGOS_COSTA_BIT = 27;
/** The bits the draws skip, so a sibling draws its parent's words. */
static constexpr uint32_t BUGOS_SIBLING_MASK = (1U << BUGOS_SIBLING_BIT) | (1U << BUGOS_COSTA_BIT);
static_assert(BUGOS_SIBLING_BIT < BUGOS_SITE_SHIFT && BUGOS_COSTA_BIT < BUGOS_SIBLING_BIT);

/** Draws a Bugos name's choices from its seed, the same in both languages. */
struct BugoDraws {
	uint64_t state;

	/** @return A number below n, from a splitmix64 step, so every choice spreads evenly whatever the seed bits. */
	uint32_t operator()(uint32_t n)
	{
		this->state += 0x9E3779B97F4A7C15ULL;
		uint64_t z = this->state;
		z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
		z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
		z ^= z >> 31;
		return static_cast<uint32_t>(z % n);
	}

	bool Chance(uint32_t a, uint32_t b) { return (*this)(b) < a; }
};

/** A Bugos name's choices, which both languages render. */
struct BugosName {
	BugoShape shape;
	TownNameSite site;
	const BugoCreature *creature;
	bool plural;  ///< The creature in the plural, never for a mass word.
	bool natural; ///< English head shape: Seagull Valley rather than Valley of the Seagulls.
	bool article; ///< A creature alone or a place-of word with its article.
	const BugoHead *head;
	const BugoFusedHead *fused; ///< Also Bena- and Casa-.
	const BugoPlace *place;
	const BugoSaint *saint;
	BugoTail tail;
	bool small; ///< The place-of word's diminutive: Grajalejo, Lesser Rookery.
	const BugoQualifier *qualifier; ///< Read only with BugoTail::Qualifier.
	const BugoQualifier *colour;    ///< Or nullptr for none. Shown only on a creature alone or a place-of word with no tail.
	const BugoAbstract *abstract;
	const BugoHead *abstract_head;
	bool hyphen_place; ///< A hyphen name leads with the place-of word rather than the creature.
};

static bool IsMultiWord(std::string_view word)
{
	return word.find(' ') != std::string_view::npos;
}

/** @return Whether a creature or place-of word that lives at where can name a town at site. */
static bool LivesAt(BugoWhere where, TownNameSite site)
{
	switch (where) {
		case BugoWhere::Land: return true;
		case BugoWhere::Sea: return site == TownNameSite::Port || site == TownNameSite::Coast || site == TownNameSite::Island;
		case BugoWhere::Fresh: return site == TownNameSite::River || site == TownNameSite::Valley;
		case BugoWhere::Water: return LivesAt(BugoWhere::Sea, site) || LivesAt(BugoWhere::Fresh, site);
	}
	NOT_REACHED();
}

/**
 * Picks a creature or a place-of word: at a water site half the time from those of its water, else from the land ones.
 * @param items The table to pick from.
 * @param site The town's site.
 * @param draw The name's draws.
 * @return The pick.
 */
template <typename T>
static const T *PickBySite(std::span<const T> items, TownNameSite site, BugoDraws &draw)
{
	const bool water = LivesAt(BugoWhere::Water, site) && draw.Chance(1, 2);
	const auto fits = [&](const T &item) {
		return water ? (item.where != BugoWhere::Land && LivesAt(item.where, site)) : item.where == BugoWhere::Land;
	};
	uint32_t pick = draw(static_cast<uint32_t>(std::ranges::count_if(items, fits)));
	for (const T &item : items) {
		if (fits(item) && pick-- == 0) return &item;
	}
	NOT_REACHED();
}

static std::span<const BugoHead> SiteHeads(TownNameSite site)
{
	switch (site) {
		case TownNameSite::Port: return _bugos_heads_port;
		case TownNameSite::Coast: return _bugos_heads_coast;
		case TownNameSite::Island: return _bugos_heads_island;
		case TownNameSite::River: return _bugos_heads_river;
		case TownNameSite::Valley: return _bugos_heads_valley;
		case TownNameSite::Pass: return _bugos_heads_pass;
		case TownNameSite::Plain: return _bugos_heads_plain;
		default: return _bugos_heads_land;
	}
}

template <typename T, size_t N>
static const T &DrawFrom(const T (&items)[N], BugoDraws &draw)
{
	return items[draw(static_cast<uint32_t>(N))];
}

static BugoShape DrawShape(BugoDraws &draw)
{
	uint32_t roll = draw(100);
	for (const BugoShapeShare &share : BUGO_SHAPE_SHARES) {
		if (roll < share.percent) return share.shape;
		roll -= share.percent;
	}
	NOT_REACHED();
}

/** Whether a shape is one word, which a sibling's or seaside tail can follow. */
static bool IsOneWord(BugoShape shape)
{
	return std::ranges::find(BUGO_ONE_WORD_SHAPES, shape) != std::end(BUGO_ONE_WORD_SHAPES);
}

/** Whether a shape takes a qualifier or a site tail: a one-word one but the creature alone, which takes a colour instead. */
static bool TakesQualifier(BugoShape shape)
{
	return IsOneWord(shape) && shape != BugoShape::Alone;
}

/** Moves a name off a shape its creature cannot fill: a multi-word creature never fuses or takes Canta-, one that doesn't sing fuses instead. */
static void FitShapeToCreature(BugosName &name, bool tailed)
{
	const bool one_word = !IsMultiWord(name.creature->es);
	if (name.shape == BugoShape::Canta && (!name.creature->sings || !one_word)) name.shape = BugoShape::Fused;
	const bool fuses = name.shape == BugoShape::Fused || name.shape == BugoShape::Bena || name.shape == BugoShape::Casa;
	if (fuses && !one_word) name.shape = tailed ? BugoShape::Place : BugoShape::HeadOf;
	if (name.shape == BugoShape::Bena) name.fused = &_bugos_bena;
	if (name.shape == BugoShape::Casa) name.fused = &_bugos_casa;

	if (name.shape != BugoShape::Hyphen) return;
	/* Both words stand whole in both languages, so neither can hold a space. */
	const bool creature_fits = one_word && !IsMultiWord(name.creature->en);
	const bool place_fits = !IsMultiWord(name.place->en);
	if (!creature_fits && !place_fits) {
		name.shape = BugoShape::HeadOf;
		return;
	}
	if (!creature_fits) name.hyphen_place = true;
	if (!place_fits) name.hyphen_place = false;
}

/** Reads a Bugos name's choices from its seed: the site and sibling tail from its top bits, the words from a stream over the rest. */
static BugosName DecodeBugosName(uint32_t seed)
{
	BugosName name{};
	name.site = GetBugosTownNameSite(seed);
	BugoDraws draw{seed & ~BUGOS_SIBLING_MASK};

	const BugoShape drawn = DrawShape(draw);
	name.creature = PickBySite<BugoCreature>(_bugos_creatures, name.site, draw);
	name.plural = draw.Chance(1, 2) && !name.creature->es_plural.empty();
	name.natural = draw.Chance(1, 2);
	name.article = draw.Chance(1, 2);

	const bool site_heads = name.site != TownNameSite::Land && draw.Chance(2, 3);
	const std::span<const BugoHead> heads = site_heads ? SiteHeads(name.site) : std::span<const BugoHead>(_bugos_heads_land);
	name.head = &heads[draw(static_cast<uint32_t>(heads.size()))];

	const uint8_t site_bit = BugoSiteBit(name.site);
	const auto fused_fits = [&](const BugoFusedHead &head) { return (head.sites & site_bit) != 0; };
	uint32_t fused_pick = draw(static_cast<uint32_t>(std::ranges::count_if(_bugos_fused_heads, fused_fits)));
	for (const BugoFusedHead &head : _bugos_fused_heads) {
		if (fused_fits(head) && fused_pick-- == 0) name.fused = &head;
	}

	name.place = PickBySite<BugoPlace>(_bugos_places, name.site, draw);
	name.saint = &DrawFrom(_bugos_saints, draw);
	if (draw.Chance(1, 3)) {
		name.tail = draw.Chance(1, 3) ? BugoTail::Site : BugoTail::Qualifier;
		name.qualifier = &DrawFrom(_bugos_qualifiers, draw);
	}
	name.colour = draw.Chance(1, 4) ? &DrawFrom(_bugos_colours, draw) : nullptr;
	name.abstract = &DrawFrom(_bugos_abstracts, draw);
	name.abstract_head = draw.Chance(1, 2) ? &DrawFrom(_bugos_abstract_heads, draw) : name.head;
	name.hyphen_place = draw.Chance(1, 2);
	const uint32_t sibling_tail = draw(3);
	const BugoShape base = DrawFrom(BUGO_ONE_WORD_SHAPES, draw);

	const bool tailed = drawn == BugoShape::Sibling || drawn == BugoShape::Seaside;
	name.shape = tailed ? base : drawn;
	if (tailed) {
		/* A tail reads after the bare word: Grillo el Grande, not Los Grillos Negros el Grande. */
		name.article = false;
		name.plural = false;
		name.colour = nullptr;
		name.small = drawn == BugoShape::Sibling && sibling_tail == 0;
		if (name.small) name.shape = BugoShape::Place;
		name.tail = BugoTail::None;
		if (drawn == BugoShape::Seaside) name.tail = LivesAt(BugoWhere::Sea, name.site) ? BugoTail::Costa : BugoTail::Pueblo;
		if (drawn == BugoShape::Sibling && !name.small) name.tail = sibling_tail == 1 ? BugoTail::Grande : BugoTail::Chico;
	}
	FitShapeToCreature(name, tailed);
	if (!TakesQualifier(name.shape) && (name.tail == BugoTail::Qualifier || name.tail == BugoTail::Site)) name.tail = BugoTail::None;
	/* Seeds made before these bits existed carry them at random, and a tail only suits a one-word name. */
	if (HasBit(seed, BUGOS_SIBLING_BIT) && IsOneWord(name.shape)) {
		name.article = false;
		name.tail = HasBit(seed, BUGOS_COSTA_BIT) ? BugoTail::Costa : BugoTail::Pueblo;
	}
	return name;
}

static std::string_view CreatureSpanish(const BugosName &name)
{
	return name.plural ? name.creature->es_plural : name.creature->es;
}

static void AppendSpanishJoined(StringBuilder &builder, const BugosName &name)
{
	if (name.creature->feminine) {
		builder += name.plural ? " de las " : " de la ";
	} else {
		builder += name.plural ? " de los " : " del ";
	}
	builder += CreatureSpanish(name);
}

/**
 * Appends a head fused with the creature lower-cased, one letter dropped where they meet on the same one (Casarañas),
 * and an r doubled after the head's vowel (Cantarranas). BugoCreaturesConsistent holds every creature to an ASCII capital.
 */
static void AppendSpanishFused(StringBuilder &builder, std::string_view head, const BugosName &name)
{
	const std::string_view word = CreatureSpanish(name);
	const char first = static_cast<char>(word.front() - 'A' + 'a');
	builder += head.back() == first ? head.substr(0, head.size() - 1) : head;
	builder += first;
	if (first == 'r') builder += 'r';
	builder += word.substr(1);
}

/** The gender and number a qualifier or colour agrees with: the fused head's, the place-of word's or the creature's. */
struct BugoAgreement {
	bool feminine;
	bool plural;
};

static BugoAgreement SpanishAgreement(const BugosName &name)
{
	switch (name.shape) {
		case BugoShape::Fused:
		case BugoShape::Bena:
		case BugoShape::Casa:
			return {name.fused->feminine, false};
		case BugoShape::Place:
			return {name.place->feminine, name.place->plural};
		case BugoShape::Alone:
			return {name.creature->feminine, name.plural};
		default:
			return {false, false};
	}
}

static std::string_view AgreeingForm(const BugoQualifier &qualifier, BugoAgreement agreement)
{
	return qualifier.es[(agreement.feminine ? 1 : 0) + (agreement.plural ? 2 : 0)];
}

static std::string_view SpanishArticle(BugoAgreement agreement)
{
	if (agreement.feminine) return agreement.plural ? "Las " : "La ";
	return agreement.plural ? "Los " : "El ";
}

/** Whether a creature alone or a place-of word shows its colour, which only a bare one-word name takes. */
static bool ShowsColour(const BugosName &name)
{
	if (name.colour == nullptr || name.tail != BugoTail::None) return false;
	if (name.shape == BugoShape::Place) return true;
	return name.shape == BugoShape::Alone && !IsMultiWord(name.creature->es);
}

static void AppendSpanishWords(StringBuilder &builder, const BugosName &name)
{
	switch (name.shape) {
		case BugoShape::HeadOf:
			builder += name.head->es;
			AppendSpanishJoined(builder, name);
			return;

		case BugoShape::Fused:
		case BugoShape::Bena:
		case BugoShape::Casa:
			AppendSpanishFused(builder, name.fused->es, name);
			return;

		case BugoShape::Place:
			if (name.article) builder += SpanishArticle(SpanishAgreement(name));
			builder += name.small ? name.place->es_small : name.place->es;
			return;

		case BugoShape::Saint:
			builder += name.saint->es;
			AppendSpanishJoined(builder, name);
			return;

		case BugoShape::Alone:
			if (name.article) builder += SpanishArticle(SpanishAgreement(name));
			builder += CreatureSpanish(name);
			return;

		case BugoShape::Canta:
			AppendSpanishFused(builder, BUGOS_CANTA, name);
			return;

		case BugoShape::Abstract:
			builder += name.abstract_head->es;
			builder += name.abstract->feminine ? " de la " : " del ";
			builder += name.abstract->es;
			return;

		case BugoShape::Hyphen:
			builder += name.hyphen_place ? name.place->es : name.creature->es;
			builder += '-';
			builder += name.head->es;
			return;

		case BugoShape::Sibling:
		case BugoShape::Seaside:
			break;
	}
	NOT_REACHED();
}

static void MakeSpanishBugosName(StringBuilder &builder, const BugosName &name)
{
	AppendSpanishWords(builder, name);
	if (ShowsColour(name)) {
		builder += ' ';
		builder += AgreeingForm(*name.colour, SpanishAgreement(name));
	}
	switch (name.tail) {
		case BugoTail::None:
			return;
		case BugoTail::Qualifier:
			builder += ' ';
			builder += AgreeingForm(*name.qualifier, SpanishAgreement(name));
			return;
		case BugoTail::Site:
			builder += ' ';
			builder += _bugos_site_tails[to_underlying(name.site)].es;
			return;
		case BugoTail::Grande: builder += " el Grande"; return;
		case BugoTail::Chico: builder += " el Chico"; return;
		case BugoTail::Pueblo: builder += " Pueblo"; return;
		case BugoTail::Costa: builder += " Costa"; return;
	}
	NOT_REACHED();
}

/** Appends the creature glued to a suffix, or as its own word before the spaced suffix when the creature is longer than a word. */
static void AppendEnglishGlued(StringBuilder &builder, std::string_view creature, std::string_view suffix, std::string_view spaced)
{
	builder += creature;
	if (IsMultiWord(creature)) {
		builder += ' ';
		builder += spaced;
		return;
	}
	builder += suffix;
}

/** The English word a tail puts before the name, which takes the article's place, or empty for none. */
static std::string_view EnglishFrontTail(const BugosName &name)
{
	if (name.small) return "Lesser";
	switch (name.tail) {
		case BugoTail::Qualifier: return name.qualifier->en;
		case BugoTail::Grande: return "Great";
		case BugoTail::Chico: return "Little";
		default: return {};
	}
}

/** The English words a tail puts after the name, or empty for none. */
static std::string_view EnglishBackTail(const BugosName &name)
{
	switch (name.tail) {
		case BugoTail::Site: return _bugos_site_tails[to_underlying(name.site)].en;
		case BugoTail::Pueblo: return "Village";
		case BugoTail::Costa: return "Coast";
		default: return {};
	}
}

static void AppendEnglishWords(StringBuilder &builder, const BugosName &name, bool article)
{
	const BugoCreature &creature = *name.creature;
	const std::string_view creature_en = name.plural ? creature.en_plural : creature.en;
	const std::string_view colour = ShowsColour(name) ? name.colour->en : std::string_view{};
	const auto append_colour = [&]() {
		if (colour.empty()) return;
		builder += colour;
		builder += ' ';
	};
	switch (name.shape) {
		case BugoShape::HeadOf:
			if (name.natural) {
				builder += creature.en;
				builder += ' ';
				builder += name.head->en;
			} else {
				builder += name.head->en;
				builder += " of the ";
				builder += creature_en;
			}
			return;

		case BugoShape::Saint:
			builder += name.saint->en;
			builder += " of the ";
			builder += creature_en;
			return;

		case BugoShape::Alone:
			if (article) builder += "The ";
			append_colour();
			builder += creature_en;
			return;

		case BugoShape::Fused:
		case BugoShape::Bena:
		case BugoShape::Casa: {
			const BugoFusedHead &fused = *name.fused;
			switch (fused.fuse) {
				case BugoFuse::Suffix:
					AppendEnglishGlued(builder, creature.en, fused.en, fused.en_spaced);
					return;
				case BugoFuse::After:
					builder += creature.en;
					builder += ' ';
					builder += fused.en;
					return;
				case BugoFuse::Before:
					builder += fused.en;
					builder += ' ';
					builder += creature.en;
					return;
			}
			NOT_REACHED();
		}

		case BugoShape::Place:
			if (article) builder += "The ";
			append_colour();
			builder += name.place->en;
			return;

		case BugoShape::Canta:
			AppendEnglishGlued(builder, creature.en, "song", "Song");
			return;

		case BugoShape::Abstract:
			builder += name.abstract->en;
			builder += ' ';
			builder += name.abstract_head->en;
			return;

		case BugoShape::Hyphen:
			builder += name.hyphen_place ? name.place->en : creature.en;
			builder += '-';
			builder += name.head->en;
			return;

		case BugoShape::Sibling:
		case BugoShape::Seaside:
			break;
	}
	NOT_REACHED();
}

/** English puts a qualifier or a sibling's size first, where it replaces the article, and a site tail, Village or Coast last. */
static void MakeEnglishBugosName(StringBuilder &builder, const BugosName &name)
{
	std::string_view front = EnglishFrontTail(name);
	format_buffer words_buffer;
	StringBuilder words(words_buffer);
	AppendEnglishWords(words, name, name.article && front.empty());
	const std::string_view words_view = words_buffer;
	/* Mochuelo is Little Owl in English. */
	if (front == "Little" && words_view.starts_with("Little ")) front = "Lesser";
	if (!front.empty()) {
		builder += front;
		builder += ' ';
	}
	builder += words_view;
	const std::string_view back = EnglishBackTail(name);
	if (back.empty()) return;
	builder += ' ';
	builder += back;
}

/**
 * Writes where a town stands into a Bugos name's seed, so the name stays a function of the seed.
 * Clears the sibling bits, so the name is the town's own, no sibling's.
 * @param townnameparts The seed.
 * @param site Where the town stands.
 * @return The seed with the site.
 */
uint32_t SetBugosTownNameSite(uint32_t townnameparts, TownNameSite site)
{
	SB(townnameparts, BUGOS_SITE_SHIFT, BUGOS_SITE_BITS, to_underlying(site));
	return townnameparts & ~BUGOS_SIBLING_MASK;
}

TownNameSite GetBugosTownNameSite(uint32_t townnameparts)
{
	return static_cast<TownNameSite>(GB(townnameparts, BUGOS_SITE_SHIFT, BUGOS_SITE_BITS));
}

/**
 * Names a hamlet after the town that founded it, the parent's words with Pueblo inland or Costa by the sea (Mijas Pueblo, Mijas Costa).
 * The hamlet's seed is the parent's with the sibling bits, so it keeps the parent's site too.
 * @param parent The founding town.
 * @param coastal Whether the hamlet stands by the sea.
 * @param[out] townnameparts The hamlet's seed, when the parent's name can be shared.
 * @return Whether the parent's name is a one-word Bugos name of this world's style, and the sibling's is short and unique.
 */
bool GenerateBugosSiblingTownName(const Town *parent, bool coastal, uint32_t *townnameparts)
{
	const uint8_t style = _settings_game.game_creation.town_name;
	if (!IsBugosTownNameStyle(style) || !parent->name.empty()) return false;
	const TownNameParams par(style);
	const TownNameParams parent_par(parent);
	if (!parent_par.grfid.Empty() || parent_par.type != par.type) return false;
	if (!IsOneWord(DecodeBugosName(parent->townnameparts).shape)) return false;

	uint32_t seed = parent->townnameparts;
	SetBit(seed, BUGOS_SIBLING_BIT);
	AssignBit(seed, BUGOS_COSTA_BIT, coastal);
	if (!VerifyTownName(seed, &par)) return false;
	*townnameparts = seed;
	return true;
}

std::span<const std::string_view> GetBugosJoinedHeads()
{
	static const std::vector<std::string_view> heads = [] {
		std::vector<std::string_view> words{_bugos_bena.es, _bugos_casa.es, BUGOS_CANTA};
		for (const BugoFusedHead &head : _bugos_fused_heads) words.push_back(head.es);
		return words;
	}();
	return heads;
}

/**
 * The shape a Bugos seed's name takes, for the sample command.
 * @param townnameparts The seed.
 * @return The shape's name.
 */
std::string_view GetBugosTownNameShape(uint32_t townnameparts)
{
	const BugosName name = DecodeBugosName(townnameparts);
	switch (name.tail) {
		case BugoTail::Grande:
		case BugoTail::Chico:
			return "sibling";
		case BugoTail::Pueblo:
		case BugoTail::Costa:
			return "seaside";
		default:
			break;
	}
	if (name.small) return "sibling";
	switch (name.shape) {
		case BugoShape::HeadOf: return "headof";
		case BugoShape::Fused: return "fused";
		case BugoShape::Place: return "place";
		case BugoShape::Saint: return "saint";
		case BugoShape::Alone: return "alone";
		case BugoShape::Canta: return "canta";
		case BugoShape::Bena: return "bena";
		case BugoShape::Casa: return "casa";
		case BugoShape::Abstract: return "abstract";
		case BugoShape::Hyphen: return "hyphen";
		case BugoShape::Sibling:
		case BugoShape::Seaside:
			break;
	}
	NOT_REACHED();
}

static void MakeBugosTownName(StringBuilder &builder, uint32_t seed, TownNameLanguage language)
{
	const BugosName name = DecodeBugosName(seed);
	if (language == TownNameLanguage::English) {
		MakeEnglishBugosName(builder, name);
	} else {
		MakeSpanishBugosName(builder, name);
	}
}

/**
 * Renders a Bugos name in either language, for the sample command that shows both.
 * @param townnameparts The seed.
 * @param language The language.
 * @return The name.
 */
std::string GetBugosTownName(uint32_t townnameparts, TownNameLanguage language)
{
	format_buffer result;
	StringBuilder builder(result);
	MakeBugosTownName(builder, townnameparts, language);
	return result.to_string();
}

static void MakeBugosSpanishTownName(StringBuilder builder, uint32_t seed)
{
	MakeBugosTownName(builder, seed, TownNameLanguage::Spanish);
}

static void MakeBugosEnglishTownName(StringBuilder builder, uint32_t seed)
{
	MakeBugosTownName(builder, seed, TownNameLanguage::English);
}


/**
 * Type for all town name generator functions.
 * @param builder The builder to write the name to.
 * @param seed The seed of the town name.
 */
typedef void TownNameGenerator(StringBuilder builder, uint32_t seed);

/** Town name generators */
static TownNameGenerator *const _town_name_generators[] = {
	MakeEnglishOriginalTownName,  // replaces first 4 characters of name
	MakeFrenchTownName,
	MakeGermanTownName,
	MakeEnglishAdditionalTownName, // replaces first 4 characters of name
	MakeSpanishTownName,
	MakeSillyTownName,
	MakeSwedishTownName,
	MakeDutchTownName,
	MakeFinnishTownName, // _name_finnish_1
	MakePolishTownName,
	MakeSlovakTownName,
	MakeNorwegianTownName,
	MakeHungarianTownName,
	MakeAustrianTownName,
	MakeRomanianTownName,
	MakeCzechTownName, // _name_czech_adj + _name_czech_patmod + 1 + _name_czech_subst_stem + _name_czech_subst_postfix
	MakeSwissTownName,
	MakeDanishTownName,
	MakeTurkishTownName,
	MakeItalianTownName,
	MakeCatalanTownName,
	MakeBugosSpanishTownName,
	MakeBugosEnglishTownName,
};
static_assert(std::size(_town_name_generators) == BUILTIN_TOWNNAME_GENERATOR_COUNT);


/**
 * Generates town name from given seed.
 * @param builder string builder to write to
 * @param lang    town name language
 * @param seed    generation seed
 */
void GenerateTownNameString(StringBuilder builder, size_t lang, uint32_t seed)
{
	assert(lang < std::size(_town_name_generators));
	return _town_name_generators[lang](builder, seed);
}
