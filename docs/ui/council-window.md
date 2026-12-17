# Council window (2026-11-16)

Where a player meets what a council wants ([../design/council-wishes.md](../design/council-wishes.md)). Comes with
the first wishes: a train to a named city, shorter waits, a stop in a quarter, workers to an industry, and the rule
trucks off the old centre.

Picked (user, 2026-11-16): A and B together, "a and b are fine, but for b make sure the needs are at least available
as grouped per town in the ui. other grouping and sorting methods you consider useful are welcome too". The list's
shape is under The Councils list below.

## What every direction shares

- The local authority window loses its 8 actions and its Do it button. It keeps the company rows with Rides, Food
  and Wait ([local-authority-window.md](local-authority-window.md)).
- A wish shows on the map while its row is hovered or clicked, the outline decided for the old centre: a quarter
  or the old centre gets a dashed outline, an industry a ring, a named city a dashed line from this town to it.
- A click on a row centres the main view on the target, Ctrl+Click opens a viewport, as the subsidies list does.
- A news line when a council raises a wish, and one when a company first meets it.
- Council money is one row in the finance window, "Council payments", pay in and fees out.
- The sums in the previews are for shape. How each item is raised, counted and paid is on
  [../design/council-first-wishes.md](../design/council-first-wishes.md).
- Naming: the town window already says "Wishes met" for what residents want beyond their needs. Game text calls
  the council's items by the header "The council wants" and never "wishes". The docs keep the word wish.

## A row

One line each, columns aligned, nothing wraps:

```
 what it wants                  pays              now               earned last month
 A train to Valdemoro           €1.20 a rider     no line
 Shorter waits                  €6,000 a month    34 min of 20      €2,100
 A stop in Las Huertas          €2,500 a month    no stop
 Workers to the steel works     €0.80 a rider     12 of 140 jobs    €310
 Trucks off the old centre      €3,000 a month    31 a day of 20    fee €440
```

- "now" is the figure the wish reads, beside its target. It turns green when met and stays orange otherwise.
- "earned last month" is the viewing company's own sum. A rule that was broken shows the fee in red.
- A wish held by tender (later) names its holder at the row's end.

## Directions

### A, the town's own window (picked, with B)

The local authority window becomes the council window. A player opens a town to see what it wants.

```
 ┌ Pradingtown council ───────────────────────────────────────────────┐
 │ Trade town, accepts a 20 minute wait        Budget €42,000 a month │
 │                                                                    │
 │ The council wants               pays            now                │
 │  A train to Valdemoro           €1.20 a rider   no line            │
 │  Shorter waits                  €6,000 a month  34 min of 20       │
 │  A stop in Las Huertas          €2,500 a month  no stop            │
 │  Trucks off the old centre      €3,000 a month  31 a day of 20     │
 │                                                                    │
 │ Transport company ratings       Rides  Food  Wait   Earned         │
 │  Aberfield Transport  Good        82%   40%  34 min  €2,100        │
 │  Rival Lines          Mediocre    31%    0%  52 min  fee €440      │
 └────────────────────────────────────────────────────────────────────┘
```

- Everything about one town in one place, in the window players already open for ratings.
- Finding the best paying wish on the map means opening towns one by one, so A needs B's list.

### B, one list for the whole map (picked, with A)

The Subsidies window, which loses its vanilla content, becomes the list of every council's wishes. The council
window of A keeps only the ratings.

```
 ┌ Councils ──────────────────────────────────────── sort: pays ▾ ────┐
 │ Pradingtown   Shorter waits                €6,000 a month  34 of 20│
 │ Valdemoro     Trucks off the old centre    €4,500 a month  met     │
 │ San Juan      A stop in Las Huertas        €2,500 a month  no stop │
 │ Pradingtown   A train to Valdemoro         €1.20 a rider   no line │
 │ Ribera        Workers to the steel works   €0.80 a rider   12/140  │
 └────────────────────────────────────────────────────────────────────┘
```

- Sorted by pay, by town or by distance from the main view, with a filter for unmet only.
- Answers "where can I earn" at once. A single town's picture is split over two windows.

### C, on the map

A toolbar toggle draws every wish where it lives: a dashed line between two towns for a train, an outlined quarter
for a stop, a ring round an industry for workers, the old centre's outline for trucks, each with a small tag
giving the pay. Windows hold only the detail.

```
        Pradingtown ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ Valdemoro
           ┌ ─ ─ ─ ┐      €1.20 a rider
           │ stop  │
           └ ─ ─ ─ ┘  €2,500 a month         (○) steel works  €0.80 a rider
```

- The map reads as a job board, closest to how the corridor shows.
- "Shorter waits" has no place on the map. On a 1024 map with 100 towns the tags crowd each other, and drawing them
  at every zoom costs frame time.

## The Councils list (B as picked, grouping and sorting mine)

Where Subsidies was in the toolbar menu. Grouped by town when it opens, as the user asked.

```
 ┌ Councils ──────────────────────────────────────────────────────────────────┐
 │ Group by [Town ▾]   Sort by [Worth ▾][↓]   [Unmet only] [Mine]   [filter ] │
 ├────────────────────────────────────────────────────────────────────────────┤
 │ ▾ Pradingtown   Trade town     1 of 3 met                 earned €2,100    │
 │     Shorter waits              €6,000 a month             34 min of 20     │
 │     A train to Valdemoro       €1.20 a rider, about €3,400 no line         │
 │     Trucks off the old centre  €3,000 a month             met              │
 │ ▸ Valdemoro     Port           2 of 2 met                 earned €4,500    │
 │ ▾ San Juan      Resort         0 of 1 met                                  │
 │     A stop in Las Huertas      €2,500 a month             no stop          │
 └────────────────────────────────────────────────────────────────────────────┘
```

- Controls are the ones the vehicle lists already have: a Group by dropdown, a Sort by dropdown with its direction
  button, toggle buttons and a filter box. The window keeps its size, the rows scroll.
- Group by:
  - Town (default). The head row gives the town, its character, how many items are met and what the viewing company
    earned there last month. A click on the arrow folds the group, a click on the name opens that council's window.
  - Kind: every train wish together, every stop wish, every rule. For a player out to build one kind of thing.
  - None: one flat list, each row led by its town, the preview under B above.
- Sort by, applied to the rows inside a group and to the groups by their best row:
  - Worth: what the item would pay in a month. A per rider item has no monthly sum, so the council gives its own
    estimate from the riders it counts ("about €3,400"), which also lets the two kinds of pay be compared.
  - Distance from the centre of the main view, nearest first, for "what can I do round here".
  - Shortfall: how far the item is from met, so the nearly met ones come first.
  - Earned last month by the viewing company.
  - Town name, and town size.
- Unmet only hides met items, and a town with nothing left unmet. Mine keeps the items the viewing company earned
  from or pays a fee on. The filter box matches town names.
- A row behaves as in the council window: hover outlines its target, click centres on it, Ctrl+Click opens a
  viewport. Groups a player folded stay folded while the window is open.
- Empty states: "No council wants anything yet" on a fresh map, "Nothing matches" under a filter.

## Built

Built 2026-11-17 on jgrpp branch `council-ui` (council window, Councils list, map outlines).

- The council window is the local authority window (`peep_council_gui.cpp`): a character line with the budget at its
  right ("Port, accepts waits of 15 minutes"), "The council wants" with Pays and Now columns, then the ratings with Rides, Food, Wait and Earned. The
  caption is "Pradingtown council". It keeps room for 5 item rows in a town with a council, the 4 wishes a council
  holds and a lobbied rule raised past them, and grows a row for each item held past 5 (more lobbied rules, a
  co-funded industry's workers item), never shrinking while open. A town without a council gets one line, "Fuentegrillo has
  no council until it reaches 300 residents". A town with no rated company reads "No company is rated here yet".
- Town setting overrides moved to a Town settings window behind a Settings button in the caption bar, since the
  actions they sat under are gone.
- The Councils list (`peep_council_list_gui.cpp`) replaced the Subsidies window and its toolbar entry, hotkey F6. A
  fixed row of column names (Town and Wants where items carry a town, Pays, Now, Earned) sits over the rows. Head
  rows carry the fold arrow, the name in white, a character column and "1 of 3 met", and the viewing company's earned
  sum when it has one. In Kind grouping a click anywhere on a head folds it. Item rows sit one fold step in from the
  head's name and carry the town when not grouped by town, then what, pays, now and earned.
- The town column keeps room for the map's widest town name. Titles truncate at 30 characters, and the council
  window always keeps room for 30, since items come and go while it is open. Pays, now and earned
  keep room for 5 digit figures, and grow to the widest figure held, taking the room from the what column. The list
  opens as wide as its grouping needs and widens, never narrows, when a pick of grouping needs a town column.
- Shortfall sorts by how far an item is from met, in thousandths: a train by riders against half its wanted, a wait
  by minutes over patience, a stop with no riders half way, workers by unfilled jobs, trucks by the excess.
- Now is never blank: a raised item reads its figures at once, the review's figures without the pay. A waits item
  whose month had no boardings reads "no riders". A waits item's "of" figure is the town's patience at the last
  review or the raise.
- A hovered item row outlines its target in white dashes over a black shadow, the corridor outline's look: the stop's
  8 by 8 cell, the industry's own tiles, the old centre, or a line between the two town centres for a train. A waits
  item has none. A clicked row stays outlined while no row is hovered, and the click centres the main view on the
  target, Ctrl+Click opens a viewport there. One outline shows at a time, from the window the mouse last left. The
  outline is GUI state the game never reads, and drops when its item, town or window goes.
- The rivalry's tender window, the Pays states, the lobby and sponsor dropdowns and the cause line are built as
  [council-rivalry.md](council-rivalry.md) Built says.
- While a road toolbar (not a tram or scenario editor one) or the orders of a road vehicle with a freight cargo are
  open, every town holding the trucks item shows its old centre in the hover outline's look, drawn by the same code,
  with the hover outline over it. The centres are listed when the first such window opens and when the items change,
  and the list drops when the last one closes, so a frame walks only that list.
- While a clearing tool is picked in a game, every old centre on the map shows in the same look, and a house inside
  one says "Old centre: clearing costs 4 times as much" in its land information (shot `old_centre_clear.png`).

## Why A and B

The council window holds one town, the Councils list the whole map, both built from the same row. The hover outline
gives the map its part without C's crowding. C's toggle can come later for the kinds that have a place.
