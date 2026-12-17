# Town window (2026-10-05)

Since 2026-12-16 the causes of the needs and wishes live in the Problems window
([problems-window.md](problems-window.md)). The town window keeps its two share lines and the growth cause row, and
gains a Problems button. The Needs window shows shares alone, under the names listed there. What follows about cause
rows and the old names is how they were.

The town window stays the vanilla 260 px window, a viewport over a brown text panel over a button row. Picked: text lines, in the panel's own idiom, no bars.

- The population line gains visitors, "Population: 1,842  Visitors: 37  Houses: 312". Visitors are peeps in the town who live elsewhere, overnight guests included.
- Built 2026-10-06: with peeps the panel asks for the width that line needs with a six-digit population and five-digit
  visitors and houses, about 280 px at GUI scale 1, since a city's figures cut off its houses at 260. Cause rows count
  rides, "226 rides skipped, no station near Parnbridge", matching the shares.
- Two share lines under it, "Needs met: 78%" and "Wishes met: 41%", the percent in orange like the other figures. These
  are the town's own averages (DESIGN.md Town rating), which growth reads. Since company ratings (built 2026-10-09) they
  set no rating, and each company's halves show in the Local authority window (below).
- Each share has one cause row under it, indented, plain black, a sentence at most and sized for the window, like "142
  skipped, no route to Ashby". The row shows the biggest cause by count over the same window as the share, and stays
  empty from 95% Needs met, 75% Wishes met and 85% Shops, where a row naming a few stray misses would read as noise. The
  row is reserved, so the panel never changes height when a cause appears.
- The growth line gets the same cause row, like "2 houses being rebuilt" when residents dip (DESIGN.md Peeps from houses).
- Passengers, mail, growth and noise lines stay as they are. The passenger figures already count wanted trips against boardings.

Detail goes in its own window, picked over growing the town window or detail in the console only.

- A fourth button, Needs, beside Cargo Graph in the button row opens it, as Local Authority opens its window. The button
  and its window were called People until 2026-12-17, when the list of people took that name (user).
- Header line "Residents: 1,842  Jobs: 2,310  Visitors: 37 (12 staying)".
- Needs met, with one indented row per kind, each a share and a cause: Work, and Shops once stores exist (shown as "--" with "no stores yet" until then, so the row count is fixed).
- Wishes met, with rows Outings, Family and Trips (tourism), each a share and a cause.
- "Beds: 12 of 30 taken" for overnight guests, once long trips are in.
- Later stages add rows here, never to the town window: the restaurant menu. Employment from the town's side and
  tourism pull and interest moved to the destination view (user, 2026-11-19, [missed-rides.md](missed-rides.md)),
  since a figure in a row names no place.
- Columns line up, the share column and the cause column at fixed offsets, so the rows read as a table.
- Built 2026-10-06: the button row no longer gives its four buttons equal widths, since equal widths pushed the town
  window to about 340 px. Each kind's cause row follows its group's share, which is what the rating target reads, so
  every kind names its biggest miss while the group sits under its threshold. A kind's share splits the group's one
  extra met ride over the group's kinds, so the group share always lies between them, and a hamlet that missed one ride
  of each wish does not read 25% over three rows of 50%. Stores now exist but are not a need yet, so the Shops row reads
  "counted once stores keep stock".
- Built 2026-10-08 (jgrpp 316509e): every cause row counts all food misses as one cause, weighed by their sum and named
  by the biggest food, "547 shoppers found no milk in Nudworth", against each ride reason. A shopper short of one food
  misses a quarter of a trip, so a food outage spread over two or three foods otherwise lost the row to a spread town's
  standing ride misses, while the shortage item, weighing the foods together, sent nothing. The item now names the row's
  cause (DESIGN.md Needs loop, the shoppers item).
- Built 2026-10-09 (jgrpp 06d7f3f, user, first play test, DESIGN.md Town mood, cause row wording): a stop missing near
  home reads "246 rides skipped, no stop near their homes", rides inside the row's own town "7 rides skipped, no route
  across Bobridge" and "no ride back across Bobridge", and other misses of one reason sum over the towns they name, "no
  route to Grinpool and 11 other towns". A row too narrow for that, as in the town window, reads "27 rides skipped, no
  route to 5 towns". The Needs window is about a fifth wider, sized for the town's own name and "and 99 other towns" in
  every row.
- Built 2026-10-29 (jgrpp fc1d61a, user, Ginndown play test): once every lived-in home has a stop, the old misses still fading read "4
  rides skipped before their homes had a stop", so a fixed cause reads as history. The figures keep their fade, and the
  row still names the biggest cause.
- Built 2026-10-09 (jgrpp 1966b98, user, DESIGN.md Needs loop, the shoppers item): the Needs window's Shops row follows the Shops share alone, naming its cause below 85% whatever Needs met reads and blank from 85%, so it shows wherever shortage news can be under way.

Build order: the summary lines and the Needs window come with the town rating stage, which makes the shares.

Built 2026-10-15 (jgrpp e14639b, user, 2026-10-12, DESIGN.md Building materials and power): a town held back by power
reads its growth cause row as "Waiting for power: 2.0 of 5.9 t of coal a day", the coal its power stations gave, rounded
down, of what it needs, rounded up, after the needs and food rows. A town at its founding size with no coal in reach
reads "Waiting for power: no coal in reach". A home emptied for power says so first in its land info, "Emptied while
power in Pradingtown was under 50%", and adds the row while the town waits.

Built 2026-10-16 (jgrpp 71170f5, user, 2026-10-16, DESIGN.md Building materials and power, Builders' yard): a town at
its building site cap reads its growth cause row as "Building 3 homes slowly, no steel or glass", naming each material
its builders' yards together hold too little of for the oldest site, or "Building 1 home slowly, no builders' yard"
(Sontfield), after the needs, food and power rows. The decision's metal is the Steel cargo, so the row says steel. The
window widens for the row, which the food and power rows now get too.

Built 2026-10-18 (jgrpp f07afa2, user, 2026-10-16, DESIGN.md Building materials and power, Row wording built): the
growth row says "no" for a material the town's builders' yards hold none of and "short of" for one a yard's window shows
at least a tonne of but too little for the oldest site, the ones held some of first: "Building 3 homes slowly, short of
wood, no steel or glass" (Plardston), "Building 2 homes slowly, short of wood and steel, no glass" (Little Gruningwell
Ridge), "Building 2 homes slowly, short of wood, steel and glass" (Sonburg). Steel stays the material's name.

Merged 2026-11-19: a town under 75% needs met or held for power, with people it shed still waiting in another town's
containers, reads its growth cause row as "19 moving to Brightvale", naming the town most of them wait in, before
every other cause. While its growth is not held, a city whose movers went mostly to a town at most half its size
reads "Building in Elmstead too", with ", no free plots here" under 5,000 residents. That town reads "Sleeper town
of Bigcity, 27 ride there to work". The Needs window's Moves row reads "Moved in: 27 from Bigcity  Moved out: 25
to Brightvale", counted from the moved marks.

Decided (user, 2026-11-19, to build with moving house): growth cause rows that name a move and a Needs window Moves
row. Wording in [../design/moving-house.md](../design/moving-house.md) Agreed.
