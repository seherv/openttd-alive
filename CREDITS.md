# Credits

openttd-alive is a people simulation mod for OpenTTD. This page names everything it is built on or ships, who made it
and under which licence. Everything in this repository is under the GNU General Public License version 2
(`COPYING`), except where this page names another licence.

## The game

The game is a modified copy of [JGR's Patchpack](https://github.com/JGRennison/OpenTTD-patches) by JGRennison and the
authors of the patches it collects, itself built on [OpenTTD](https://www.openttd.org) by the OpenTTD team. GPL v2. It
lives in `jgrpp/`, whose `CREDITS.md` names the OpenTTD team and the art openttd-alive adds to the game. The copy was
taken at JGR's commit 841809cbe5 of 1 October 2026, shortly after version 0.73.3, and the changes since then are
openttd-alive's. The libraries built into the game keep their own licences, beside their code in `jgrpp/src/3rdparty/`.
A release lists the libraries it holds besides those, with their licences, in `licences/libraries/`.

## Our sets

| Set | Licence | Whose art |
| --- | --- | --- |
| `industryset/` | GPL v2 | FIRS, and our own (below) |
| `houseset/` | GPL v2 | our own |
| `roadset/` | GPL v2 | OpenGFX 7.1's road sprites, repainted at the junctions |
| `vehicleset/` | GPL v2 | trams from Road Hog (`art/trams/CREDITS.txt`), the other vehicles our own |
| `trainset/` | GPL v2 | 2cc Trains In NML and OpenGFX+ Trains (`art/trains/CREDITS.txt`) |
| `shipset/` | GPL v2 | Squid Ate FISH, SHARK, Unsinkable Sam and our own (`art/ships/CREDITS.txt`) |
| `aircraftset/` and `art/aircraft/` | GPL v3 | World Airliners Set, with its sounds (`art/aircraft/CREDITS.txt`) |

### Industries from FIRS

[FIRS Industry Replacement Set](https://github.com/andythenorth/firs), copyright andythenorth and others, GPL v2, at
commit ad15067. `industryset/tools/firs_import.py` takes the sprites, layouts and colour schemes of 21 industries, and
`industryset/src/cargos.pnml` most of the cargo icons.

Some of it is changed or built on:
- `industryset/tools/calm_sheet.py` mutes the colours of the steel mill, coal mine, oil wells and refinery, and takes a
  pipe off the refinery's flare.
- The greenhouse's shed is the frozen food plant's, and the bug farm was drawn from that shed and its crates.
- The cotton farm's house is the arable farm's, unchanged.

The fish farm, sand bank, clothing factory, the rest of those farms and the cargo icons FIRS lacks are our own. The
offshore platform shows the oil rig of whichever base graphics the game runs.

## Our own art

Our own pictures were sketched in code, drawn by image models (Google Gemini, ByteDance Seedream) from those sketches,
then cut to the game's palette by the scripts in `tools/`. Some sprites are drawn by code alone. The models were shown
OpenGFX and FIRS sprites as examples of the style.

## Shipped unchanged with the game

| Part | Made by | Licence |
| --- | --- | --- |
| [OpenGFX](https://github.com/OpenTTD/OpenGFX) 7.1, graphics | the OpenGFX team, named in its readme | GPL v2 |
| [OpenSFX](https://github.com/OpenTTD/OpenSFX) 1.0.3, sounds | the authors named in its readme | CC BY-SA 3.0 |
| [OpenMSX](https://github.com/OpenTTD/OpenMSX) 0.4.2, music | the OpenMSX authors, named in its readme | GPL v2 |
| [ITL Houses](https://github.com/2TallTyler/itl_houses) 2.3, town houses | 2TallTyler | GPL v3 |

## In the launcher

Its font (OpenTTD Sans, by Richard Wheeler) and its icon come from the game, GPL v2. Its background
(`tools/launcher/window/assets/title.png`) is a picture of the game, and shows parts named on this page, each under its
own licence.

## Only in this repository

The test AI in `tools/ai/` uses the AyStar, Binary Heap, Rail and Road libraries in `tools/ai/library/`, by the OpenTTD
NoAI Developers Team, GPL v2.

The sheets in `art/liveries/` show sprites from World Airliners Set (`planes.png`, GPL v3), Squid Ate FISH, 2cc Trains
In NML and Road Hog (GPL v2). Screenshots and test sheets elsewhere show parts named on this page, each under its own
licence.
