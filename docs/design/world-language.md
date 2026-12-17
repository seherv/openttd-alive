# World language
Current rules: [World generation](../systems/world-generation.md). This page records how they were decided.

Names of things in the world read the same to every player, in the language of the world's town names, whatever
the interface language (user, 2026-11-13: "everything should follow the world's language", after "Torrevaca" showed
a "Hoopoe" district).

## The rule

- The world's language is English in a Bugos (English) world (`TOWNNAME_BUGOS_ENGLISH`) and Spanish in any other.
- In the world's language: station names with their words and map signs, district labels, depot, hangar, waypoint
  and buoy names, industry and store names (NewGRF text), company default names and the default sign text.
- In the interface language: every window and news text around those names, cargo names, engine names, vehicle and
  group default names ("Train 12"), and the house catalog. The user cares only about town things here (2026-11-13), so
  these stay.
- A name a player typed shows as typed.

## How it works

- `WorldLanguageScope` (strings.cpp) swaps a second loaded language pack in for `_langpack` and `_current_language`
  while it lives. NewGRF text picks its language from `_current_language`, so set names follow with no extra code.
  The pack loads on first use and reloads when the world's language changes. Nested scopes do nothing.
- The name handlers in `FormatString` (station, waypoint, depot, industry, sign) open the scope around the generated
  name only, so a player's own name and the text around it stay as they were.
- Map signs and labels carry a string id and two parameters, so they wrap a name string with `WorldString`: a special
  id (`SPECSTR_WORLD_STRING_START`) whose handler opens the scope. It maps our name block in english.txt (station
  words to district names, kept contiguous) and the vanilla formats listed in `WORLD_FORMATS`.
- The industry closure news names the industry through `WorldString(STR_FORMAT_INDUSTRY_NAME)`, since the industry is
  gone by the time the news shows.
- Company default names ("Transportes X", "X Transport", "y Cía.", "& Co.") are built in code, not taken from a
  language pack, since the game checks a new company name's length and that it is free. A client without the pack
  would otherwise pick another name. "Transportes " is longer than " Transport", so in a Spanish world a long town name
  passes the 32 character cap sooner and the company takes the president's name ("Allan y Cía.").
- Changing `game_creation.town_name` in a game clears the cached names and redraws, so one save shows both languages
  in a test. Existing towns keep the names they were founded with.

## Spanish formats

- The Spanish name formats read in Spanish order: "Mina de carbón de Torrevaca", "Depósito de trenes de X", "Cocheras
  de X" (road depots), "Astillero de X", "Hangar de X", "Boya de X", "Punto de ruta de X".
- Industry and store names come from `spanish.lng` in industryset and houseset (`##grflangid 0x04`). Those hold the
  names only, so cargo and badges in a Spanish interface fall back to English.
