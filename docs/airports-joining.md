# Airports: joining

Which airport a new piece belongs to, and how two airports become one. Read this before changing the station a
build drag joins or what folds into it. The command itself is in [airports-code.md](airports-code.md) Commands.

## Why

A piece that touches no station starts an airport of its own. A runway and a terminal built a few tiles apart were
two airports, and the stock rule refuses any piece beside two stations, so no taxiway was able to link them. The user
hit this on 2026-12-16.

## Rules

- A drag touches an airport when one of its pieces lies on, beside or across the corner from a piece of it
  (`FindStationsBeside`). The bus stop of a station that has its airport elsewhere does not count as that airport.
- The airports a drag touches become one. An airport wins over any other station beside the drag, such as a bus stop.
- No airport touched keeps the stock rule: one station beside is joined, two are refused.
- With Ctrl the pieces join only the airport they lie on or the station picked, so two airports can stay apart.
- At most one of the airports can be in use, and that one keeps its station. With none in use the one started first
  does. In use (`IsAirportStationInUse`) means another facility, a plane there or on its way, an order, or a stop of
  a line. An airport whose planes and orders are gone can fold again.
- Two in use are refused (`STR_ERROR_AIRPORTS_BOTH_IN_USE`): joining them loses one
  station's ratings, waiting cargo and orders.
- Airports at different heights are refused (`STR_ERROR_AIRPORTS_DIFFERENT_HEIGHTS`), since one airport has one
  height and levelling moves built pieces.
- The kept station keeps its name. A name the player gave a folded airport carries over when the kept one has none.
- The kept station takes over the planes based in a folded hangar and a district the company paid the council for
  beside the folded airport (`OnPeepStationFolded`). The folded airport's staff leave and the kept one hires at its
  next count.
- The folded airport's freight switches are not carried over. The kept station settles the industries it newly
  reaches as any new part does ([design/freight-stop-reach.md](design/freight-stop-reach.md)).
- Joining costs nothing beyond the drag, and the council is not asked, since no airport is added.
- The whole joined airport is checked as a fresh build is: stands facing a wall, runway bends and crossings,
  the 64 tile span and the terminals' station spread.

## Code

All in `airport_modular.cpp`.

- `FindAirportJoin` fills an `AirportJoin`: the station kept and the airports folded into it.
- The checks read the airport as it will be through `PieceOnceBuilt` and `AirportJoin::Holds`, so they see the folded
  pieces before anything moves. `TilesToCheck` adds the folded airports' tiles to the drag's.
- `FoldAirportInto` hands each piece to the kept station, then deletes the folded one. It runs after the land is
  levelled, so a run that stops for money folds nothing.
