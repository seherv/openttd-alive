/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file townname_bugos.h Words of the Bugos town names, Spanish town shapes that each carry a creature (DESIGN.md Town names). */

#ifndef TABLE_TOWNNAME_BUGOS_H
#define TABLE_TOWNNAME_BUGOS_H

#include <string_view>

/** Where a creature or a place-of word lives, which picks the sites that can name it. */
enum class BugoWhere : uint8_t {
	Land,  ///< Everywhere.
	Sea,   ///< Ports, coasts and islands.
	Fresh, ///< Rivers and valleys.
	Water, ///< All five water sites.
};

/** A creature as it stands in a name: Spanish nouns capitalized, English title case. An empty plural marks a mass word. */
struct BugoCreature {
	std::string_view es;
	std::string_view es_plural;
	bool feminine;
	std::string_view en;
	std::string_view en_plural;
	BugoWhere where;
	bool sings; ///< Takes Canta-.
};

/* The user's list. Gaboota and péscido are in-jokes, escalopéndrido and líquen stay as the user typed them. */
static constexpr BugoCreature _bugos_creatures[] = {
	{"Gaviota",         "Gaviotas",          true,  "Seagull",      "Seagulls",      BugoWhere::Sea,   true},
	{"Gaboota",         "Gabootas",          true,  "Seagull",      "Seagulls",      BugoWhere::Sea,   true},
	{"Pelícano",        "Pelícanos",         false, "Pelican",      "Pelicans",      BugoWhere::Water, false},
	{"Garza",           "Garzas",            true,  "Heron",        "Herons",        BugoWhere::Water, false},
	{"Cuervo",          "Cuervos",           false, "Raven",        "Ravens",        BugoWhere::Land,  true},
	{"Córvido",         "Córvidos",          false, "Corvid",       "Corvids",       BugoWhere::Land,  true},
	{"Corneja",         "Cornejas",          true,  "Crow",         "Crows",         BugoWhere::Land,  true},
	{"Graja",           "Grajas",            true,  "Rook",         "Rooks",         BugoWhere::Land,  true},
	{"Pico de Zapato",  "Picos de Zapato",   false, "Shoebill",     "Shoebills",     BugoWhere::Fresh, false},
	{"Atún",            "Atunes",            false, "Tuna",         "Tuna",          BugoWhere::Sea,   false},
	{"Túnido",          "Túnidos",           false, "Tunid",        "Tunids",        BugoWhere::Sea,   false},
	{"Salmón",          "Salmones",          false, "Salmon",       "Salmon",        BugoWhere::Fresh, false},
	{"Salmónido",       "Salmónidos",        false, "Salmonid",     "Salmonids",     BugoWhere::Fresh, false},
	{"Merluza",         "Merluzas",          true,  "Hake",         "Hake",          BugoWhere::Sea,   false},
	{"Siluro",          "Siluros",           false, "Catfish",      "Catfish",       BugoWhere::Fresh, false},
	{"Pez Espada",      "Peces Espada",      false, "Swordfish",    "Swordfish",     BugoWhere::Sea,   false},
	{"Sardina",         "Sardinas",          true,  "Sardine",      "Sardines",      BugoWhere::Sea,   false},
	{"Boquerón",        "Boquerones",        false, "Anchovy",      "Anchovies",     BugoWhere::Sea,   false},
	{"Péscido",         "Péscidos",          false, "Fishid",       "Fishids",       BugoWhere::Water, false},
	{"Vaca",            "Vacas",             true,  "Cow",          "Cows",          BugoWhere::Land,  true},
	{"Toro",            "Toros",             false, "Bull",         "Bulls",         BugoWhere::Land,  true},
	{"Jabalí",          "Jabalíes",          false, "Boar",         "Boars",         BugoWhere::Land,  false},
	{"Burro",           "Burros",            false, "Donkey",       "Donkeys",       BugoWhere::Land,  true},
	{"Jabato",          "Jabatos",           false, "Boarlet",      "Boarlets",      BugoWhere::Land,  false},
	{"Foca",            "Focas",             true,  "Seal",         "Seals",         BugoWhere::Sea,   true},
	{"Grillo",          "Grillos",           false, "Cricket",      "Crickets",      BugoWhere::Land,  true},
	{"Búho",            "Búhos",             false, "Owl",          "Owls",          BugoWhere::Land,  true},
	{"Autillo",         "Autillos",          false, "Scops Owl",    "Scops Owls",    BugoWhere::Land,  true},
	{"Mochuelo",        "Mochuelos",         false, "Little Owl",   "Little Owls",   BugoWhere::Land,  true},
	{"Lechuza",         "Lechuzas",          true,  "Barn Owl",     "Barn Owls",     BugoWhere::Land,  true},
	{"Hormiga",         "Hormigas",          true,  "Ant",          "Ants",          BugoWhere::Land,  false},
	{"Cigarra",         "Cigarras",          true,  "Cicada",       "Cicadas",       BugoWhere::Land,  true},
	{"Araña",           "Arañas",            true,  "Spider",       "Spiders",       BugoWhere::Land,  false},
	{"Bugo",            "Bugos",             false, "Bugo",         "Bugos",         BugoWhere::Land,  false},
	{"Mosquito",        "Mosquitos",         false, "Mosquito",     "Mosquitoes",    BugoWhere::Land,  false},
	{"Cobugo",          "Cobugos",           false, "Cobugo",       "Cobugos",       BugoWhere::Land,  false},
	{"Bugo Hoja",       "Bugos Hoja",        false, "Leaf Bugo",    "Leaf Bugos",    BugoWhere::Land,  false},
	{"Bugo Palo",       "Bugos Palo",        false, "Stick Bugo",   "Stick Bugos",   BugoWhere::Land,  false},
	{"Escalopéndrido",  "Escalopéndridos",   false, "Scolopendrid", "Scolopendrids", BugoWhere::Land,  false},
	{"Cangrejo",        "Cangrejos",         false, "Crab",         "Crabs",         BugoWhere::Water, false},
	{"Pantera Negra",   "Panteras Negras",   true,  "Black Panther", "Black Panthers", BugoWhere::Land, false},
	{"Rana",            "Ranas",             true,  "Frog",         "Frogs",         BugoWhere::Fresh, true},
	{"Mapache",         "Mapaches",          false, "Raccoon",      "Raccoons",      BugoWhere::Land,  false},
	{"Isópodo",         "Isópodos",          false, "Isopod",       "Isopods",       BugoWhere::Land,  false},
	{"Copépodo",        "Copépodos",         false, "Copepod",      "Copepods",      BugoWhere::Water, false},
	{"Musgo",           "",                  false, "Moss",         "",              BugoWhere::Land,  false},
	{"Moss",            "",                  false, "Moss",         "",              BugoWhere::Land,  false},
	{"Líquen",          "Líquenes",          false, "Lichen",       "Lichens",       BugoWhere::Land,  false},
	{"Neoave",          "Neoaves",           true,  "Neoave",       "Neoaves",       BugoWhere::Land,  true},
	{"Paleoave",        "Paleoaves",         true,  "Paleoave",     "Paleoaves",     BugoWhere::Land,  true},
	{"Cope",            "",                  false, "Cope",         "",              BugoWhere::Land,  false},
	{"Carbón",          "",                  false, "Coal",         "",              BugoWhere::Land,  false},
	{"Goy",             "",                  false, "Goy",          "",              BugoWhere::Land,  false},
	{"Gema",            "Gemas",             true,  "Gem",          "Gems",          BugoWhere::Land,  false},
	{"Soja",            "",                  true,  "Soy",          "",              BugoWhere::Land,  false},
};

/** Whether @p word starts with an ASCII capital, which a fused word lower-cases byte-wise. */
static constexpr bool BugoStartsAscii(std::string_view word)
{
	return word.empty() || (word.front() >= 'A' && word.front() <= 'Z');
}

/** Whether every creature fuses cleanly and is a mass word in both languages or in neither, since only es_plural marks it. */
static constexpr bool BugoCreaturesConsistent()
{
	for (const BugoCreature &creature : _bugos_creatures) {
		if (creature.es.empty() || !BugoStartsAscii(creature.es) || !BugoStartsAscii(creature.es_plural)) return false;
		if (creature.es_plural.empty() != creature.en_plural.empty()) return false;
	}
	return true;
}
static_assert(BugoCreaturesConsistent());

/** A head before "de" and the creature, with its English word. */
struct BugoHead {
	std::string_view es;
	std::string_view en;
};

static const BugoHead _bugos_heads_land[] = {
	{"Villa", "Town"}, {"Villanueva", "Newton"}, {"Torre", "Tower"}, {"Fuente", "Spring"}, {"Casas", "Cottages"},
	{"Castillo", "Castle"}, {"Mota", "Mound"}, {"Soto", "Grove"}, {"Aldea", "Hamlet"}, {"Cuevas", "Caves"},
	{"Canillas", "Runnels"},
};
static const BugoHead _bugos_heads_port[] = {{"Puerto", "Harbour"}, {"Bahía", "Bay"}};
static const BugoHead _bugos_heads_coast[] = {{"Playa", "Beach"}, {"Cala", "Cove"}, {"Punta", "Point"}, {"Cabo", "Cape"}};
static const BugoHead _bugos_heads_island[] = {{"Isla", "Isle"}, {"Peñón", "Rock"}};
static const BugoHead _bugos_heads_river[] = {{"Puente", "Bridge"}, {"Vado", "Ford"}, {"Ribera", "Bank"}, {"Vega", "Meadow"}};
static const BugoHead _bugos_heads_valley[] = {{"Valle", "Valley"}, {"Hoya", "Hollow"}, {"Hoz", "Gorge"}};
static const BugoHead _bugos_heads_pass[] = {{"Puerto", "Pass"}, {"Peña", "Crag"}, {"Alto", "Heights"}};
static const BugoHead _bugos_heads_plain[] = {{"Campo", "Field"}, {"Llano", "Flats"}, {"Páramo", "Moor"}, {"Vega", "Meadow"}};

/** How an English fused head joins its creature. */
enum class BugoFuse : uint8_t {
	Suffix, ///< Glued after a one-word creature (Seagulldale), spaced after a longer one (Barn Owl Dale).
	After,  ///< A word after the creature (Fishid Tower).
	Before, ///< A word before the creature (Mount Cricket).
};

/** A head fused in front of a one-word creature (Valdegaviotas), with the sites it stands at. */
struct BugoFusedHead {
	std::string_view es;
	bool feminine;
	BugoFuse fuse;
	std::string_view en;        ///< The suffix or the word.
	std::string_view en_spaced; ///< The suffix as a word after a longer creature.
	uint8_t sites;              ///< Bits of TownNameSite.
};

/** Bit of a TownNameSite in a site mask. */
static constexpr uint8_t BugoSiteBit(TownNameSite site) { return static_cast<uint8_t>(1U << to_underlying(site)); }

static const BugoFusedHead _bugos_fused_heads[] = {
	{"Valde",  false, BugoFuse::Suffix, "dale",    "Dale",    static_cast<uint8_t>(BugoSiteBit(TownNameSite::Valley) | BugoSiteBit(TownNameSite::Pass) | BugoSiteBit(TownNameSite::Plain) | BugoSiteBit(TownNameSite::River))},
	{"Torre",  true,  BugoFuse::After,  "Tower",   "",        0xFF},
	{"Villa",  true,  BugoFuse::Suffix, "ton",     "Town",    static_cast<uint8_t>(BugoSiteBit(TownNameSite::Land) | BugoSiteBit(TownNameSite::Plain) | BugoSiteBit(TownNameSite::River))},
	{"Fuente", true,  BugoFuse::Suffix, "well",    "Well",    static_cast<uint8_t>(BugoSiteBit(TownNameSite::Land) | BugoSiteBit(TownNameSite::Valley) | BugoSiteBit(TownNameSite::Pass))},
	{"Castro", false, BugoFuse::Suffix, "chester", "Chester", static_cast<uint8_t>(BugoSiteBit(TownNameSite::Pass) | BugoSiteBit(TownNameSite::Land))},
	{"Monte",  false, BugoFuse::Before, "Mount",   "",        static_cast<uint8_t>(BugoSiteBit(TownNameSite::Pass) | BugoSiteBit(TownNameSite::Valley))},
};

/* English -ing, "people of", is the closer match to Bena-, "sons of", but reads as a verb after a creature (Frogging). */
static const BugoFusedHead _bugos_bena = {"Bena", false, BugoFuse::Suffix, "ham", "Ham", 0xFF};
static const BugoFusedHead _bugos_casa = {"Casa", true, BugoFuse::Suffix, "house", "House", 0xFF};
static constexpr std::string_view BUGOS_CANTA = "Canta";

/** A word for the place where a creature abounds (Grajal, the rookery), with its diminutive (Grajalejo). */
struct BugoPlace {
	std::string_view es;
	std::string_view es_small;
	bool feminine;
	bool plural;
	std::string_view en;
	BugoWhere where;
};

static const BugoPlace _bugos_places[] = {
	{"Grajal",     "Grajalejo",     false, false, "Rookery",       BugoWhere::Land},
	{"Corvera",    "Corverilla",    true,  false, "Raven Roost",   BugoWhere::Land},
	{"Hormiguero", "Hormiguerillo", false, false, "Anthill",       BugoWhere::Land},
	{"Carboneras", "Carbonerillas", true,  true,  "Coalpits",      BugoWhere::Land},
	{"Cigarral",   "Cigarralejo",   false, false, "Cicada Grove",  BugoWhere::Land},
	{"Cangrejal",  "Cangrejalejo",  false, false, "Crab Marsh",    BugoWhere::Water},
	{"Toral",      "Toralejo",      false, false, "Bullfield",     BugoWhere::Land},
	{"Vaquerizas", "Vaquericillas", true,  true,  "Cowsheds",      BugoWhere::Land},
	{"Sardinero",  "Sardinerillo",  false, false, "Sardine Wharf", BugoWhere::Sea},
	{"Buguera",    "Buguerilla",    true,  false, "Bugo Farm",     BugoWhere::Land},
	{"Pesquera",   "Pesquerilla",   true,  false, "Fishery",       BugoWhere::Water},
	{"Almadraba",  "Almadrabilla",  true,  false, "Tuna Trap",     BugoWhere::Sea},
};

/** A saint or the cross, always followed by "de" and the creature, "of the" in English. */
struct BugoSaint {
	std::string_view es;
	std::string_view en;
};

static const BugoSaint _bugos_saints[] = {
	{"Santa María", "St Mary"}, {"Santa Cruz", "Holy Cross"}, {"San Martín", "St Martin"}, {"San Pedro", "St Peter"},
	{"San Miguel", "St Michael"}, {"San Juan", "St John"}, {"San Esteban", "St Stephen"}, {"San Vicente", "St Vincent"},
	{"San Cristóbal", "St Christopher"}, {"San Bartolomé", "St Bartholomew"}, {"Santo Domingo", "St Dominic"},
	{"Santa Marta", "St Martha"}, {"Santiago", "St James"}, {"San Antón", "St Anthony"}, {"Santa Olalla", "St Eulalia"},
	{"San Roque", "St Roch"}, {"Santa Bárbara", "St Barbara"}, {"San Telmo", "St Elmo"},
};

/** A qualifier after a one-word name, in Spanish forms masculine, feminine, masculine plural, feminine plural. English puts it first. */
struct BugoQualifier {
	std::array<std::string_view, 4> es;
	std::string_view en;
};

static const BugoQualifier _bugos_qualifiers[] = {
	{{"de Arriba", "de Arriba", "de Arriba", "de Arriba"}, "Upper"},
	{{"de Abajo", "de Abajo", "de Abajo", "de Abajo"}, "Lower"},
	{{"Real", "Real", "Reales", "Reales"}, "Kings"},
	{{"Mayor", "Mayor", "Mayores", "Mayores"}, "Much"},
	{{"del Obispo", "del Obispo", "del Obispo", "del Obispo"}, "Bishops"},
	{{"de los Frailes", "de los Frailes", "de los Frailes", "de los Frailes"}, "Friars"},
	{{"Viejo", "Vieja", "Viejos", "Viejas"}, "Old"},
	{{"Nuevo", "Nueva", "Nuevos", "Nuevas"}, "New"},
};

/** Colours after a creature alone or a place-of word (Cuervo Negro, The Black Raven), as qualifiers. */
static const BugoQualifier _bugos_colours[] = {
	{{"Negro", "Negra", "Negros", "Negras"}, "Black"},
	{{"Blanco", "Blanca", "Blancos", "Blancas"}, "White"},
	{{"Bermejo", "Bermeja", "Bermejos", "Bermejas"}, "Red"},
};

/** An abstract noun after a head and "de la" or "del" (Rincón de la Victoria), with no creature. English puts it first. */
struct BugoAbstract {
	std::string_view es;
	bool feminine;
	std::string_view en;
};

static const BugoAbstract _bugos_abstracts[] = {
	{"Victoria", true, "Victory"}, {"Frontera", true, "Border"}, {"Concepción", true, "Conception"},
	{"Esperanza", true, "Hope"}, {"Paz", true, "Peace"}, {"Soledad", true, "Solitude"}, {"Merced", true, "Mercy"},
	{"Gloria", true, "Glory"}, {"Rosario", false, "Rosary"}, {"Consuelo", false, "Solace"}, {"Triunfo", false, "Triumph"},
};

/** Heads only abstract names take, beside the site's own heads. */
static const BugoHead _bugos_abstract_heads[] = {{"Rincón", "Nook"}, {"Cortes", "Courts"}};

/** A tail after a one-word name that says where the town stands, last in both languages. */
struct BugoSiteTail {
	std::string_view es;
	std::string_view en;
};

/** The site tail of each TownNameSite, in its order. */
static const BugoSiteTail _bugos_site_tails[] = {
	{"del Campo", "in the Fields"},   // Land
	{"de Mar", "on Sea"},             // Port
	{"de Mar", "on Sea"},             // Coast
	{"de Mar", "on Sea"},             // Island
	{"del Río", "on the Water"},      // River
	{"de la Sierra", "on the Hill"},  // Valley
	{"de la Sierra", "on the Hill"},  // Pass
	{"del Campo", "in the Fields"},   // Plain
};
static_assert(std::size(_bugos_site_tails) == to_underlying(TownNameSite::End));

#endif /* TABLE_TOWNNAME_BUGOS_H */
