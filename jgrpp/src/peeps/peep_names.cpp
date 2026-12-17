/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_names.cpp Peep names (DESIGN.md Peep window). The peep's slot and the game's seed give a name in the language of the game's
 * town names, so it costs no save space and reads the same on every client.
 */

#include "../stdafx.h"
#include "peep_names.h"
#include "../core/bitmath_func.hpp"
#include "../core/format.hpp"
#include "../core/utf8.hpp"
#include "../settings_type.h"
#include "../string_func.h"
#include "../strings_type.h"

#include <algorithm>
#include <array>
#include <bit>
#include <ranges>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../safeguards.h"

/** A language's given names and surnames, a surname with a female form written "male|female". */
struct PeepNameSet {
	std::span<const std::string_view> male;
	std::span<const std::string_view> female;
	std::span<const std::string_view> surnames;
	bool surname_first = false;
	bool two_surnames = false; ///< The father's first surname, then the mother's, as in Spain.
};

static constexpr std::string_view ENGLISH_MALE[] = {"James", "Oliver", "Harry", "George", "Jack", "Thomas", "William", "Daniel"};
static constexpr std::string_view ENGLISH_FEMALE[] = {"Emily", "Sophie", "Grace", "Lucy", "Hannah", "Charlotte", "Olivia", "Jessica"};
static constexpr std::string_view ENGLISH_SURNAMES[] = {"Smith", "Jones", "Taylor", "Brown", "Williams", "Wilson", "Johnson", "Davies", "Robinson", "Wright",
	"Thompson", "Evans", "Walker", "White", "Hughes", "Green"};
static const PeepNameSet NAMES_ENGLISH = {.male = ENGLISH_MALE, .female = ENGLISH_FEMALE, .surnames = ENGLISH_SURNAMES};

static constexpr std::string_view FRENCH_MALE[] = {"Louis", "Gabriel", "Jules", "Lucas", "Hugo", "Arthur", "Paul", "Antoine"};
static constexpr std::string_view FRENCH_FEMALE[] = {"Camille", "Léa", "Manon", "Chloé", "Inès", "Juliette", "Margaux", "Sophie"};
static constexpr std::string_view FRENCH_SURNAMES[] = {"Martin", "Bernard", "Dubois", "Thomas", "Robert", "Richard", "Petit", "Durand", "Leroy", "Moreau",
	"Simon", "Laurent", "Lefèvre", "Michel", "Garnier", "Fournier"};
static const PeepNameSet NAMES_FRENCH = {.male = FRENCH_MALE, .female = FRENCH_FEMALE, .surnames = FRENCH_SURNAMES};

static constexpr std::string_view GERMAN_MALE[] = {"Lukas", "Felix", "Jonas", "Paul", "Maximilian", "Leon", "Tobias", "Stefan"};
static constexpr std::string_view GERMAN_FEMALE[] = {"Anna", "Lena", "Hannah", "Marie", "Laura", "Julia", "Sophie", "Katharina"};
static constexpr std::string_view GERMAN_SURNAMES[] = {"Müller", "Schmidt", "Schneider", "Fischer", "Weber", "Meyer", "Wagner", "Becker", "Schulz", "Hoffmann",
	"Koch", "Bauer", "Richter", "Klein", "Wolf", "Neumann"};
static const PeepNameSet NAMES_GERMAN = {.male = GERMAN_MALE, .female = GERMAN_FEMALE, .surnames = GERMAN_SURNAMES};

static constexpr std::string_view SPANISH_MALE[] = {"Antonio", "José", "Manuel", "Francisco", "Juan", "David", "Javier", "Daniel", "Carlos", "Jesús",
	"Alejandro", "Miguel", "Rafael", "Pedro", "Ángel", "Pablo", "Fernando", "Luis", "Sergio", "Jorge", "Alberto", "Álvaro", "Raúl", "Ramón", "Enrique",
	"Joaquín", "Vicente", "Ignacio", "Rubén", "Gonzalo", "Andrés", "Jaime"};
static constexpr std::string_view SPANISH_FEMALE[] = {"Carmen", "María", "Pilar", "Dolores", "Isabel", "Josefa", "Ana", "Teresa", "Francisca", "Antonia",
	"Rosa", "Mercedes", "Concepción", "Manuela", "Inmaculada", "Amparo", "Rosario", "Montserrat", "Marta", "Cristina", "Laura", "Lucía", "Rocío", "Elena",
	"Raquel", "Beatriz", "Silvia", "Nuria", "Yolanda", "Paula", "Sara", "Irene"};
static constexpr std::string_view SPANISH_SURNAMES[] = {"García", "Rodríguez", "González", "Fernández", "López", "Martínez", "Sánchez", "Pérez", "Gómez",
	"Martín", "Jiménez", "Ruiz", "Hernández", "Díaz", "Moreno", "Muñoz", "Álvarez", "Romero", "Alonso", "Gutiérrez", "Navarro", "Torres", "Domínguez",
	"Vázquez", "Ramos", "Gil", "Serrano", "Blanco", "Molina", "Suárez", "Ortega", "Delgado", "Castro", "Ortiz", "Rubio", "Marín", "Sanz", "Núñez", "Iglesias",
	"Medina", "Garrido", "Cortés", "Santos", "Lozano", "Cano", "Prieto", "Calvo", "Gallego", "Pascual", "Herrero", "Crespo", "Pastor", "Sáez", "Moya", "Vidal",
	"Peña", "Montero", "Hidalgo", "Ibáñez", "Nieto", "Carrasco", "Velasco", "Esteban", "Caballero"};
static const PeepNameSet NAMES_SPANISH = {.male = SPANISH_MALE, .female = SPANISH_FEMALE, .surnames = SPANISH_SURNAMES, .two_surnames = true};

static constexpr std::string_view SWEDISH_MALE[] = {"Erik", "Lars", "Oskar", "Anders", "Johan", "Nils", "Gustav", "Axel"};
static constexpr std::string_view SWEDISH_FEMALE[] = {"Anna", "Elsa", "Maja", "Astrid", "Ingrid", "Karin", "Linnea", "Ebba"};
static constexpr std::string_view SWEDISH_SURNAMES[] = {"Andersson", "Johansson", "Karlsson", "Nilsson", "Eriksson", "Larsson", "Olsson", "Persson", "Svensson",
	"Gustafsson", "Pettersson", "Lindberg", "Lindström", "Berg", "Holm", "Sjöberg"};
static const PeepNameSet NAMES_SWEDISH = {.male = SWEDISH_MALE, .female = SWEDISH_FEMALE, .surnames = SWEDISH_SURNAMES};

static constexpr std::string_view DUTCH_MALE[] = {"Daan", "Sem", "Lucas", "Bram", "Jesse", "Thijs", "Ruben", "Pieter"};
static constexpr std::string_view DUTCH_FEMALE[] = {"Emma", "Julia", "Sophie", "Lotte", "Anouk", "Fleur", "Sanne", "Femke"};
static constexpr std::string_view DUTCH_SURNAMES[] = {"de Jong", "Jansen", "de Vries", "van den Berg", "van Dijk", "Bakker", "Janssen", "Visser", "Smit",
	"Meijer", "de Boer", "Mulder", "de Groot", "Bos", "Vos", "Peters"};
static const PeepNameSet NAMES_DUTCH = {.male = DUTCH_MALE, .female = DUTCH_FEMALE, .surnames = DUTCH_SURNAMES};

static constexpr std::string_view FINNISH_MALE[] = {"Juho", "Mikko", "Antti", "Ville", "Matti", "Eero", "Lauri", "Olli"};
static constexpr std::string_view FINNISH_FEMALE[] = {"Aino", "Emilia", "Helmi", "Sofia", "Venla", "Siiri", "Kaisa", "Laura"};
static constexpr std::string_view FINNISH_SURNAMES[] = {"Korhonen", "Virtanen", "Mäkinen", "Nieminen", "Mäkelä", "Hämäläinen", "Laine", "Heikkinen", "Koskinen",
	"Järvinen", "Lehtonen", "Lehtinen", "Saarinen", "Salminen", "Heinonen", "Niemi"};
static const PeepNameSet NAMES_FINNISH = {.male = FINNISH_MALE, .female = FINNISH_FEMALE, .surnames = FINNISH_SURNAMES};

static constexpr std::string_view POLISH_MALE[] = {"Jakub", "Jan", "Antoni", "Szymon", "Piotr", "Tomasz", "Krzysztof", "Michał"};
static constexpr std::string_view POLISH_FEMALE[] = {"Zuzanna", "Julia", "Maja", "Hanna", "Anna", "Katarzyna", "Magdalena", "Agnieszka"};
static constexpr std::string_view POLISH_SURNAMES[] = {"Nowak", "Wójcik", "Kowalczyk", "Woźniak", "Mazur", "Krawczyk", "Kaczmarek", "Zając", "Król",
	"Wieczorek", "Kowalski|Kowalska", "Wiśniewski|Wiśniewska", "Lewandowski|Lewandowska", "Kamiński|Kamińska", "Zieliński|Zielińska", "Szymański|Szymańska"};
static const PeepNameSet NAMES_POLISH = {.male = POLISH_MALE, .female = POLISH_FEMALE, .surnames = POLISH_SURNAMES};

static constexpr std::string_view SLOVAK_MALE[] = {"Jakub", "Samuel", "Martin", "Tomáš", "Peter", "Michal", "Ján", "Lukáš"};
static constexpr std::string_view SLOVAK_FEMALE[] = {"Sofia", "Ema", "Nina", "Viktória", "Lucia", "Zuzana", "Katarína", "Mária"};
static constexpr std::string_view SLOVAK_SURNAMES[] = {"Horváth|Horváthová", "Kováč|Kováčová", "Varga|Vargová", "Tóth|Tóthová", "Nagy|Nagyová",
	"Baláž|Balážová", "Szabó|Szabóová", "Molnár|Molnárová", "Lukáč|Lukáčová", "Novák|Nováková", "Kollár|Kollárová", "Németh|Némethová", "Kráľ|Kráľová",
	"Hudák|Hudáková", "Polák|Poláková", "Šimko|Šimková"};
static const PeepNameSet NAMES_SLOVAK = {.male = SLOVAK_MALE, .female = SLOVAK_FEMALE, .surnames = SLOVAK_SURNAMES};

static constexpr std::string_view NORWEGIAN_MALE[] = {"Jakob", "Emil", "Noah", "Filip", "Lars", "Henrik", "Magnus", "Sander"};
static constexpr std::string_view NORWEGIAN_FEMALE[] = {"Nora", "Emma", "Ingrid", "Sofie", "Ida", "Maja", "Sigrid", "Kari"};
static constexpr std::string_view NORWEGIAN_SURNAMES[] = {"Hansen", "Johansen", "Olsen", "Larsen", "Andersen", "Pedersen", "Nilsen", "Kristiansen", "Jensen",
	"Karlsen", "Johnsen", "Pettersen", "Eriksen", "Berg", "Haugen", "Hagen"};
static const PeepNameSet NAMES_NORWEGIAN = {.male = NORWEGIAN_MALE, .female = NORWEGIAN_FEMALE, .surnames = NORWEGIAN_SURNAMES};

static constexpr std::string_view HUNGARIAN_MALE[] = {"Bence", "Máté", "Levente", "Dávid", "Ádám", "Péter", "László", "Gábor"};
static constexpr std::string_view HUNGARIAN_FEMALE[] = {"Hanna", "Anna", "Zsófia", "Luca", "Réka", "Eszter", "Katalin", "Noémi"};
static constexpr std::string_view HUNGARIAN_SURNAMES[] = {"Nagy", "Kovács", "Tóth", "Szabó", "Horváth", "Varga", "Kiss", "Molnár", "Németh", "Farkas", "Balogh",
	"Papp", "Takács", "Juhász", "Lakatos", "Mészáros"};
static const PeepNameSet NAMES_HUNGARIAN = {.male = HUNGARIAN_MALE, .female = HUNGARIAN_FEMALE, .surnames = HUNGARIAN_SURNAMES, .surname_first = true};

static constexpr std::string_view AUSTRIAN_MALE[] = {"Florian", "Lukas", "David", "Simon", "Elias", "Jakob", "Matthias", "Johannes"};
static constexpr std::string_view AUSTRIAN_FEMALE[] = {"Anna", "Lena", "Sarah", "Katharina", "Magdalena", "Theresa", "Valentina", "Johanna"};
static constexpr std::string_view AUSTRIAN_SURNAMES[] = {"Gruber", "Huber", "Bauer", "Wagner", "Pichler", "Steiner", "Moser", "Mayer", "Hofer", "Leitner",
	"Berger", "Fuchs", "Eder", "Fischer", "Schmid", "Winkler"};
static const PeepNameSet NAMES_AUSTRIAN = {.male = AUSTRIAN_MALE, .female = AUSTRIAN_FEMALE, .surnames = AUSTRIAN_SURNAMES};

/* The cedilla forms of ş and ţ, which more fonts cover than the comma below. */
static constexpr std::string_view ROMANIAN_MALE[] = {"Andrei", "Alexandru", "Ştefan", "Mihai", "Ion", "David", "Gabriel", "Matei"};
static constexpr std::string_view ROMANIAN_FEMALE[] = {"Maria", "Ioana", "Elena", "Andreea", "Ana", "Alexandra", "Ştefania", "Daria"};
static constexpr std::string_view ROMANIAN_SURNAMES[] = {"Popescu", "Ionescu", "Popa", "Pop", "Radu", "Dumitru", "Stan", "Stoica", "Gheorghe", "Matei",
	"Ciobanu", "Rusu", "Munteanu", "Constantin", "Mocanu", "Ţurcanu"};
static const PeepNameSet NAMES_ROMANIAN = {.male = ROMANIAN_MALE, .female = ROMANIAN_FEMALE, .surnames = ROMANIAN_SURNAMES};

static constexpr std::string_view CZECH_MALE[] = {"Jakub", "Jan", "Tomáš", "Matyáš", "Adam", "Ondřej", "Petr", "Lukáš"};
static constexpr std::string_view CZECH_FEMALE[] = {"Eliška", "Tereza", "Anna", "Adéla", "Natálie", "Klára", "Kateřina", "Lucie"};
static constexpr std::string_view CZECH_SURNAMES[] = {"Novák|Nováková", "Svoboda|Svobodová", "Novotný|Novotná", "Dvořák|Dvořáková", "Černý|Černá",
	"Procházka|Procházková", "Kučera|Kučerová", "Veselý|Veselá", "Horák|Horáková", "Němec|Němcová", "Pokorný|Pokorná", "Marek|Marková", "Pospíšil|Pospíšilová",
	"Hájek|Hájková", "Král|Králová", "Jelínek|Jelínková"};
static const PeepNameSet NAMES_CZECH = {.male = CZECH_MALE, .female = CZECH_FEMALE, .surnames = CZECH_SURNAMES};

static constexpr std::string_view SWISS_MALE[] = {"Noah", "Luca", "Leon", "Matteo", "Samuel", "Lars", "Reto", "Beat"};
static constexpr std::string_view SWISS_FEMALE[] = {"Mia", "Lea", "Laura", "Nina", "Sara", "Elena", "Anja", "Seraina"};
static constexpr std::string_view SWISS_SURNAMES[] = {"Müller", "Meier", "Schmid", "Keller", "Weber", "Huber", "Schneider", "Meyer", "Steiner", "Fischer",
	"Gerber", "Brunner", "Baumann", "Frei", "Zimmermann", "Moser"};
static const PeepNameSet NAMES_SWISS = {.male = SWISS_MALE, .female = SWISS_FEMALE, .surnames = SWISS_SURNAMES};

static constexpr std::string_view DANISH_MALE[] = {"Frederik", "Mads", "Mikkel", "Søren", "Rasmus", "Jens", "Magnus", "Oliver"};
static constexpr std::string_view DANISH_FEMALE[] = {"Ida", "Freja", "Emma", "Anne", "Mette", "Sofie", "Karen", "Clara"};
static constexpr std::string_view DANISH_SURNAMES[] = {"Jensen", "Nielsen", "Hansen", "Pedersen", "Andersen", "Christensen", "Larsen", "Sørensen", "Rasmussen",
	"Jørgensen", "Petersen", "Madsen", "Kristensen", "Olsen", "Thomsen", "Møller"};
static const PeepNameSet NAMES_DANISH = {.male = DANISH_MALE, .female = DANISH_FEMALE, .surnames = DANISH_SURNAMES};

static constexpr std::string_view TURKISH_MALE[] = {"Yusuf", "Mehmet", "Mustafa", "Ahmet", "Emre", "Burak", "Can", "Kerem"};
static constexpr std::string_view TURKISH_FEMALE[] = {"Zeynep", "Elif", "Ayşe", "Fatma", "Defne", "Ebru", "Selin", "Merve"};
static constexpr std::string_view TURKISH_SURNAMES[] = {"Yılmaz", "Kaya", "Demir", "Şahin", "Çelik", "Yıldız", "Yıldırım", "Öztürk", "Aydın", "Özdemir",
	"Arslan", "Doğan", "Kılıç", "Aslan", "Çetin", "Kara"};
static const PeepNameSet NAMES_TURKISH = {.male = TURKISH_MALE, .female = TURKISH_FEMALE, .surnames = TURKISH_SURNAMES};

static constexpr std::string_view ITALIAN_MALE[] = {"Leonardo", "Francesco", "Alessandro", "Lorenzo", "Matteo", "Giuseppe", "Marco", "Andrea"};
static constexpr std::string_view ITALIAN_FEMALE[] = {"Sofia", "Giulia", "Aurora", "Alice", "Chiara", "Francesca", "Elena", "Martina"};
static constexpr std::string_view ITALIAN_SURNAMES[] = {"Rossi", "Russo", "Ferrari", "Esposito", "Bianchi", "Romano", "Colombo", "Ricci", "Marino", "Greco",
	"Bruno", "Gallo", "Conti", "De Luca", "Costa", "Giordano"};
static const PeepNameSet NAMES_ITALIAN = {.male = ITALIAN_MALE, .female = ITALIAN_FEMALE, .surnames = ITALIAN_SURNAMES};

static constexpr std::string_view CATALAN_MALE[] = {"Jordi", "Marc", "Pau", "Joan", "Arnau", "Pere", "Xavier", "Oriol"};
static constexpr std::string_view CATALAN_FEMALE[] = {"Laia", "Maria", "Núria", "Montserrat", "Marta", "Anna", "Júlia", "Mireia"};
static constexpr std::string_view CATALAN_SURNAMES[] = {"Puig", "Vila", "Soler", "Ferrer", "Serra", "Font", "Roca", "Pujol", "Vidal", "Riera", "Bosch",
	"Casals", "Sala", "Canals", "Prat", "Mas"};
static const PeepNameSet NAMES_CATALAN = {.male = CATALAN_MALE, .female = CATALAN_FEMALE, .surnames = CATALAN_SURNAMES, .two_surnames = true};

/** The name set of each built-in town name generator, in its order. Silly names have no language and take the continental mix. */
static const std::array<const PeepNameSet *, BUILTIN_TOWNNAME_GENERATOR_COUNT> TOWN_NAME_SETS = {
	&NAMES_ENGLISH, &NAMES_FRENCH, &NAMES_GERMAN, &NAMES_ENGLISH, &NAMES_SPANISH, nullptr, &NAMES_SWEDISH, &NAMES_DUTCH, &NAMES_FINNISH, &NAMES_POLISH,
	&NAMES_SLOVAK, &NAMES_NORWEGIAN, &NAMES_HUNGARIAN, &NAMES_AUSTRIAN, &NAMES_ROMANIAN, &NAMES_CZECH, &NAMES_SWISS, &NAMES_DANISH, &NAMES_TURKISH,
	&NAMES_ITALIAN, &NAMES_CATALAN, &NAMES_SPANISH, &NAMES_SPANISH,
};

/** For town names from a NewGRF or with no language. The game is set in continental Europe, so each peep draws one of its languages. */
static const std::array<const PeepNameSet *, 12> CONTINENTAL_NAME_SETS = {
	&NAMES_FRENCH, &NAMES_GERMAN, &NAMES_DUTCH, &NAMES_ITALIAN, &NAMES_POLISH, &NAMES_CZECH, &NAMES_DANISH, &NAMES_AUSTRIAN, &NAMES_SPANISH, &NAMES_HUNGARIAN,
	&NAMES_SWEDISH, &NAMES_CATALAN,
};

static uint64_t NameHash(uint64_t value)
{
	value ^= value >> 33;
	value *= 0xff51afd7ed558ccdULL;
	value ^= value >> 33;
	value *= 0xc4ceb9fe1a85ec53ULL;
	value ^= value >> 33;
	return value;
}

/** A draw below \p count from the 16 hash bits at \p shift, so each part of a name has its own bits. */
static size_t HashDraw(uint64_t hash, uint shift, size_t count)
{
	return ((hash >> shift) & 0xFFFF) % count;
}

static std::string_view SurnameForm(std::string_view forms, bool female)
{
	const size_t split = forms.find('|');
	if (split == std::string_view::npos) return forms;
	return female ? forms.substr(split + 1) : forms.substr(0, split);
}

/** The words of a peep's name in the order it reads, the last one empty for a name of two. */
static std::array<std::string_view, 3> PeepNameWords(uint32_t index)
{
	const uint64_t hash = NameHash(static_cast<uint64_t>(_settings_game.game_creation.generation_seed) << 32 | index);
	const uint town_names = _settings_game.game_creation.town_name;
	const PeepNameSet *set = town_names < TOWN_NAME_SETS.size() ? TOWN_NAME_SETS[town_names] : nullptr;
	if (set == nullptr) set = CONTINENTAL_NAME_SETS[HashDraw(hash, 49, CONTINENTAL_NAME_SETS.size())];

	const bool female = (hash & 1) != 0;
	const std::span<const std::string_view> given_names = female ? set->female : set->male;
	const std::string_view given = given_names[HashDraw(hash, 1, given_names.size())];

	const size_t surname_count = set->surnames.size();
	const size_t first_index = HashDraw(hash, 17, surname_count);
	const std::string_view surname = SurnameForm(set->surnames[first_index], female);
	if (set->two_surnames) {
		/* Skips the first surname, since García García reads as a mistake. */
		size_t second_index = HashDraw(hash, 33, surname_count - 1);
		if (second_index >= first_index) second_index++;
		return {given, surname, SurnameForm(set->surnames[second_index], female)};
	}
	if (set->surname_first) return {surname, given, {}};
	return {given, surname, {}};
}

std::string PeepName(uint32_t index)
{
	const auto [first, second, third] = PeepNameWords(index);
	if (third.empty()) return fmt::format("{} {}", first, second);
	return fmt::format("{} {} {}", first, second, third);
}

/** Every word names are made of, by its text in the name sets, with its place among them all in alphabetical order. */
static std::unordered_map<const char *, uint16_t> RankNameWords()
{
	std::vector<std::string_view> words;
	const auto add_set = [&words](const PeepNameSet *set) {
		if (set == nullptr) return;
		words.insert(words.end(), set->male.begin(), set->male.end());
		words.insert(words.end(), set->female.begin(), set->female.end());
		for (const std::string_view forms : set->surnames) {
			words.push_back(SurnameForm(forms, false));
			words.push_back(SurnameForm(forms, true));
		}
	};
	for (const PeepNameSet *set : TOWN_NAME_SETS) add_set(set);
	for (const PeepNameSet *set : CONTINENTAL_NAME_SETS) add_set(set);
	std::ranges::sort(words, [](std::string_view a, std::string_view b) { return StrNaturalCompare(a, b) < 0; });

	std::unordered_map<const char *, uint16_t> ranks;
	uint16_t rank = 1;
	for (size_t i = 0; i < words.size(); i++) {
		if (i > 0 && words[i] != words[i - 1]) rank++;
		ranks[words[i].data()] = rank;
	}
	return ranks;
}

static uint64_t OrderOfWords(const std::array<std::string_view, 3> &words)
{
	static const std::unordered_map<const char *, uint16_t> ranks = RankNameWords();
	uint64_t order = 0;
	for (const std::string_view word : words) order = order << 16 | (word.empty() ? 0 : ranks.at(word.data()));
	return order;
}

uint64_t PeepNameOrder(uint32_t index)
{
	/* A name hangs on these two and the peep's number alone. */
	static std::pair<uint32_t, uint> named_by{};
	static std::vector<uint64_t> orders;
	const std::pair<uint32_t, uint> names_now{_settings_game.game_creation.generation_seed, _settings_game.game_creation.town_name};
	if (named_by != names_now) orders.clear();
	named_by = names_now;
	if (index >= orders.size()) orders.resize(index + 1);
	if (orders[index] == 0) orders[index] = OrderOfWords(PeepNameWords(index));
	return orders[index];
}

/** The plain small letter for each from U+00C0 to U+017F. */
static constexpr std::string_view PLAIN_LETTERS =
		"aaaaaaaceeeeiiiidnooooo*ouuuuyps"
		"aaaaaaaceeeeiiiidnooooo/ouuuuypy"
		"aaaaaaccccccccddddeeeeeeeeeegggg"
		"gggghhhhiiiiiiiiiiiijjkkklllllll"
		"lllnnnnnnnnnoooooooorrrrrrssssss"
		"ssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
static_assert(PLAIN_LETTERS.size() == 0x180 - 0xC0);

/** \p text in small letters with no accents, since few players type those to find a name. */
static std::string PlainLetters(std::string_view text)
{
	std::string plain;
	for (const char32_t c : Utf8View(text)) {
		if (c >= 'A' && c <= 'Z') {
			plain += static_cast<char>(c - 'A' + 'a');
		} else if (c >= 0xC0 && c < 0x180) {
			plain += PLAIN_LETTERS[c - 0xC0];
		} else if (c >= 0x218 && c <= 0x21B) {
			/* Romanian keyboards type these, and the names use the older cedilla forms. */
			plain += c < 0x21A ? 's' : 't';
		} else {
			const auto [bytes, length] = EncodeUtf8(c);
			plain.append(bytes, length);
		}
	}
	return plain;
}

void PeepNameFilter::SetTerm(std::string_view term)
{
	this->words.clear();
	this->found.clear();
	for (const auto word : std::views::split(PlainLetters(term), ' ')) {
		if (!word.empty() && this->words.size() < 64) this->words.emplace_back(word.begin(), word.end());
	}
}

uint64_t PeepNameFilter::FoundIn(uint16_t rank, std::string_view name_word)
{
	if (rank >= this->found.size()) this->found.resize(rank + 1);
	std::optional<uint64_t> &held = this->found[rank];
	if (held.has_value()) return *held;
	held = 0;
	const std::string plain = PlainLetters(name_word);
	for (size_t i = 0; i < this->words.size(); i++) {
		if (plain.find(this->words[i]) != std::string::npos) SetBit(*held, static_cast<uint8_t>(i));
	}
	return *held;
}

bool PeepNameFilter::Matches(uint32_t index)
{
	const uint64_t order = PeepNameOrder(index);
	const std::array<uint16_t, 3> ranks = {static_cast<uint16_t>(order >> 32), static_cast<uint16_t>(order >> 16), static_cast<uint16_t>(order)};
	uint64_t held = 0;
	for (size_t i = 0; i < ranks.size(); i++) {
		if (ranks[i] == 0) continue;
		const bool searched = ranks[i] < this->found.size() && this->found[ranks[i]].has_value();
		held |= searched ? *this->found[ranks[i]] : this->FoundIn(ranks[i], PeepNameWords(index)[i]);
	}
	return static_cast<size_t>(std::popcount(held)) == this->words.size();
}
