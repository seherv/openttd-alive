# Station window (2026-10-09)

- A Supplies line under Accepts lists the cargos the station's catchment produces: what the industries it serves make,
  and passengers and mail when it covers houses. It mirrors the station build window's Supplies line, in the same panel
  and style, and shows the same in the Ratings view, first in the panel (user, first play test, built in jgrpp e9ddf06).
- What the station gets decides the list: an industry counts only when it hands this station its production, so a
  neutral station's oil rig or fishing grounds supply that station alone, and unfinished houses and empty homes supply
  nothing, except Passengers from an empty home's workers. Passengers also come from a workplace it serves, an industry
  or store, with jobs no walking local holds: commuters, contractors or open jobs (user, 2026-10-09). Peeps look only at
  stops a passenger vehicle serves, so before one calls, the line says workers are missing and a stop there would bring
  them, and after, it covers the commuters riding home from there. A workplace whose workers all walk adds none. In the
  Ratings view the line stays first, above the title (user, 2026-10-09).
- Built 2026-10-09 (jgrpp b9af339): a job counts by who holds it, the reading of "jobs no walking local holds" that
  agrees with "A workplace whose workers all walk adds none". A workplace lists Passengers when a commuter holds one of
  its jobs or nobody does. A walking local's day off, which the industry window shows as an open job, adds none. Counted
  from the window's figures instead, a third of the workplaces whose jobs walking locals all hold listed Passengers on
  any day. An empty home above a shop follows the same rule. The station build window's Supplies line takes it too, for
  each industry in its area, so a bus stop's preview by a far industry reads "Supplies: Passengers". On the standard
  save, industries on a new plane work line, fishing grounds and remote farms listed Passengers, and greenhouses, a
  glassworks and stores whose staff all walk listed none. A paint costs about 0.7 us a station, 3 us at most. Known: the
  build preview still counts unfinished houses and empty homes, as before.
- Built 2026-11-16 (jgrpp 176424572a, DESIGN.md Industry orders): under Supplies, each freight cargo two or more
  industries in reach take, or one whose lone taker is off, gets a line, "Soybeans go to:", and under it a row per taker: a box, the industry's name and its need a
  day at the right, "[x] Central lechera de Fuenteautillos 77,600 kg a day". The rows sit under the cargo line, not
  beside it as sketched, since beside it the name lost its town at the default width: "Granja de bugos de Fuentea...".
  An off taker draws grey with an empty box and reads "switched off". The owner clicks a row to switch it, and its
  tooltip says so. The Ratings view keeps ctrl-click.
