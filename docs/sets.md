# Our NewGRF sets

Each set is plain NML: `make` runs `cpp`, then nmlc 0.9.0 through `uvx` (the system nmlc is older), into `build/*.grf`.
nmlc's flag constants (`INDTILE_FLAG_*`, `IND_FLAG_*`, `HOUSE_FLAG_*`) are bit numbers, so a flags property takes
`bitmask(...)`. A bare `INDTILE_FLAG_ACCEPT_ALL` sets bit 0, random animation, and its tiles accept nothing extra.

Everything we ship names its makers, since the project goes public one day (user, 2026-12-15). `CREDITS.md` at the top
lists every source and its licence, and `art/<mode>/CREDITS.txt` the long ones. New art or code from someone else needs
a GPL v2 compatible licence (GPL v3 only in `aircraftset/`, never CC BY-NC), its line there and in the set's
`STR_GRF_DESC`. Art in the game's own files goes in `jgrpp/CREDITS.md`. A new set gets a `COPYING`.

Per-set pages, each fact on one page:
- [docs/sets-economy.md](sets-economy.md): `industryset/` (economy, cargos, units) and `houseset/` (the stores and quarter houses).
  Read before changing industries, cargos, store or house types or their tests.
- [docs/sets-vehicles.md](sets-vehicles.md): `vehicleset/` (road vehicles, trams), `trainset/`, `shipset/`,
  `aircraftset/`. Read before changing a vehicle generator, its art cut, item IDs or money factors.
- [docs/sets-road.md](sets-road.md): `roadset/` road types, junction and crosswalk art, lay-bys, yards, light posts and
  the bay, deep bay and light shows. Read before changing road art or those scenes.
- [docs/sets-motorway.md](sets-motorway.md): `roadset/` motorway art, peels, arrows, `motorway_grf.py` and the motorway,
  diamond and peel shows. Read before changing motorway tiles or those scenes.
- [docs/sets-airport.md](sets-airport.md): modular airport art (paving, terminals, hangars, fuel farm, tug, apron bus),
  its cut tools and `airport_grf.py`. Read before changing airport art or its slots.
- [docs/sets-airport-icons.md](sets-airport-icons.md): the modular airport's six toolbar icons (guides, Seedream and
  Gemini redraws, blind legibility checks, the cut). Read before changing them.
- [docs/sets-ports.md](sets-ports.md): port art (quay and pier decks, terminal pieces, toolbar icons), its tools and
  `port_grf.py`. Read before changing port art or its slots.
- [docs/sets-water.md](sets-water.md): the tidal flats overlay sprites for water depth, its tools and how to rerun them.
- [docs/sets-depot.md](sets-depot.md): the depot fuel tank and the narrowed base set depots, `depot_art.py` and how the
  engine places them. Read before changing that art or how a depot draws.

Set folders: `industryset/`, `houseset/`, `vehicleset/`, `trainset/`, `shipset/`, `aircraftset/`, `roadset/`.
Generators write `src/` (`tools/firs_import.py`, `tools/<name>.py` per vehicle set). Rerun a generator, never edit its
output. After a set change, run `tools/play_sets.sh`, or user games never see it. Code past `play/BUILD` waits for the
next `freeze.sh play`.
