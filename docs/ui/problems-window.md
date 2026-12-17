# Problems window (2026-12-15)

The user (2026-12-15) did not know that school counts under Work in the Needs window, and asked which other names
there are unclear. They then proposed a problems window like the one RollerCoaster Tycoon has for its guests' thoughts,
so the long cause text after each need goes away.

State: built 2026-12-16 in `src/peeps/peep_problems*`, against the mockup sheets the user approved 2026-12-15 with the
save change allowed.

## Agreed (user, 2026-12-15)

- One Problems window lists every cause, biggest first. It covers all towns, with a filter to pick one.
- The list tells school apart from work. The Needs window keeps one row for both.
- Plain wording ("No route"), not people speaking.
- The town window's Needs met and Wishes met lines lose the cause text under them. The growth cause line stays.
- The Needs window shows names and percentages only, needs and wishes side by side. A click on a row opens Problems
  filtered to that row.
- Problems replaces the missed rides legend ([missed-rides.md](missed-rides.md)), and the map marks stay as they are.

## Offered

- A, one town at a time, opened from the Needs window.
- B, all towns with a town filter. Picked.
- C, B in people's own words, as RollerCoaster Tycoon does. Turned down for plain wording.

## Names in the Needs window

| Today | New | Why |
|---|---|---|
| Work | Work and school | School, lunch and school runs count here |
| Shops | Food shopping | It counts food alone |
| Goods | Goods shopping | It read as freight |
| Clinic | Clinic or hospital | Both count |
| Meals | Eating out | Meals at home do not count |
| Family | Family visits | It read as a count of families |
| Trips | Trips to other towns | Outings are trips too |
| Jobs | Jobs in town | Factories, farms and mines are left out |
| Beds | Guest beds | Guests at their family's take none |
| Moved in: 27 from Bigcity | Moved in: 27 (19 from Bigcity) | 27 is the total, Bigcity only the biggest source |

A tooltip on each row says what it counts. Work, outings, family visits and trips count only people who need a ride,
so walkers are left out. Food, goods, clinic and eating out count walkers too. A missed day of work or school counts
as 2 rides.

## Layout (mockup sheet approved by the user, 2026-12-15)

`tools/mockups/problems_window.py` draws the sheets from a clean map shot.

- Columns: For, Problem, Town, Where, Missed. Each problem shows the colour its marks have on the map. The
  Town column goes when one town is picked.
- Where names the pair of stops, or the place as the Groceries list does ("near Plaza Mayor"). A cause spread over many
  blocks names its worst ("worst 18 tiles south-west of centre"). A pair too long for the column is cut at its longer
  name, and the tooltip has it in full.
- Filters in one row: town (type to filter), needs and wishes, problem (its list is the colour key), Only my stops.
- The legend's size toggle goes, since the list is sorted by size and a picked row shows alone.
- The map shows what the list shows, or the picked row alone. A click on a row moves the view to its place, and a
  second click lets it go. Show on map turns the marks off, so the window can stay open while playing.
- The Needs window's row stays lit while Problems shows it.
- Opens from a Problems button in the town window, from the Needs window's rows, and on all towns from the towns menu
  in the main toolbar.
- An empty list says "Nobody here missed a trip lately", or "No problems with these filters".
- Only what people miss is listed. Power and building materials stay on the town window's growth line.

- The list does not say who missed a trip, since the save keeps no names.

## Blueprint (2026-12-15)

It fits the architecture: the miss store, its tallies and the map layer stay. What changes is who owns the filters.
Today the cause row that was clicked owns them, and from now on the Problems window alone does.

### Cases

One row of the list is one cause: a home town, what the trip was for and why it missed. The axes are what the trip
was for (9), why it missed (24), the shape of the place, and the state of the filters and the store.

| Case | Example | Where reads |
|---|---|---|
| Two stops | Work, No route | Plaza Mayor to Almacenes |
| A route that takes too long | Goods shopping, Ride too long | Plaza Mayor to Almacenes |
| A route with no time left to get home | Eating out, Home too late | Plaza Mayor to Almacenes |
| Family in a town with no way there | Family visits, No route | El Arrabal to Benapelícanos |
| Stop and a block with no stop | Work, No route, with the far end's only stop the one near home | Plaza Mayor to 9 tiles north of centre |
| Two blocks | both stops of the pair were removed | 4 tiles east of centre to 9 tiles north of centre |
| Two ends in one place | both stops stood in one block and went | that block |
| One block with no stop | School, No stop near home | 21 tiles south of centre |
| The same, its homes covered since | Work, No stop near home | the worst block whose homes still have none |
| The same, all of them covered since | Work, No stop near home | these homes have a stop now |
| The same, nobody left in any of them | Work, No stop near home | the worst block, as before |
| One block with a store | Food shopping, No milk | near Plaza Mayor |
| A block with two stores of the sort | Food shopping, No milk | the one still out of it, else the first |
| No store to go to | Food shopping, No food, with no grocery in range | homes 18 tiles south-west of centre |
| One stop | Outings, Stranded | Almacenes |
| A town | Trips to other towns, Guest beds full | Cangrejal de Arriba |
| A block or store in another town | Work, No stop where they go | Aldea del Carbón, 5 tiles north of centre |
| No place kept | an entry with no ends | the town the reason names |
| A cause spread over several blocks | No stop near home, No stop where they go | the same with "worst" in front |
| Under one trip left | a faded tail | no row |
| No filter passes, or nothing missed | | one of the two empty texts |
| Picked row fades, or a filter drops it | | nothing is picked, the map shows the list again |
| Picked or filtered town deleted | | the list goes back to all towns |
| A listed stop removed while the window is open | | its block, at the next draw |
| Spectator, or a switch of company | | Only my stops greyed out, or counted again for the new company |
| Show on map off | a row picked or not | the list works, the map stays clean, a click still moves the view |

Left out: which homes or peeps missed a trip (not kept), rides lost with no known place or town (they name nothing a
player can act on, as today), and the scenario editor, which has no peeps. "No place kept" is only for old saves and
a family whose town is gone. The town of a row is the one whose figures count the trip, so a guest's misses count
where it stays.

### Parts

| Part | Owns |
|---|---|
| Miss store (`peep_mood.cpp`) | The entries, with School told apart. Tells the Problems window when a stop or town it lists goes |
| `peeps/peep_problems.cpp` (new) | The rows for a filter, the marks of given rows, and the place text of a row |
| `peeps/peep_problems_gui.cpp` (new) | The window: filter, picked row, Show on map, texts, columns, openers |
| Missed rides layer (`peep_missed_gui.cpp`) | Marks, arcs, hover and tooltips of the misses it is handed. No filter, no legend, no pin |
| Needs window (`peep_gui.cpp`) | Shares and names. A click asks Problems to open, and a row asks whether Problems shows it |
| Town window and towns menu | A button and a menu entry that open Problems |

### Joins

| Where parts meet | Owner | Why both sides agree |
|---|---|---|
| Rows and map marks | `peep_problems.cpp` | Marks are made from the rows handed in, over the same entries with the same test. So no mark lacks a row |
| Row swatch, problem filter, map colour | one table by problem group | All three read the colour of the miss's group |
| Needs window row and the filter it opens | one table of 13 needs and wishes choices | A row opens a choice by its index, and is lit when the window holds that town and index |
| School and Needs met | `PeepMoodKind()` in `peep_mood.cpp` | Shares keep their 8 kinds, and School counts as Work wherever a share is written or a share's cause is read |
| List and a removed stop or town | the hooks the game calls for each | They only mark the window stale, whether or not an entry changed. It reads again before the next draw, once the stop or town is gone. It holds ids and no pointers |
| Header and row columns | one `Columns` value | Both draw from it, worked out from the window's width and the town filter at each draw |
| Where and the Groceries list | one place text function | Both call it with the store's own tile, looked up in the block. Every other block skips the "near" form, since it would read as if a stop were near |
| Where and a click | one place value | It carries the text and the tile the click goes to |
| Picked row and a fresh list | the row's key (town, kind, reason) | The pick is the key, never a row number. No row with that key means no pick |
| Window and layer | the window | Nothing else hands the layer misses, and its close takes them away |
| Save and older builds | `XSLFI_PEEPS` 5 | An older build refuses a save that can hold School. An old save loads as it is, its school misses under Work until they fade |

### Data

| Value | States needed | Values carried |
|---|---|---|
| What a missed trip was for | 9 | `PeepRideKind` with School after Meal, 9. Shares keep 8 |
| Kinds on one mark | 9 bits | `PeepMissMark::kinds`, 8 bits today, so it becomes 16 |
| Row | town, 9 kinds, 24 reasons | the key holds all three |
| Colour | 7 groups | 7 colours |
| Needs and wishes filter | 13 | an index into the 13 choices, each a set of kinds |
| Problem filter | 8 | all, or one of 7 groups |
| Where | the 14 forms above | reason, what it was for, worst place with its two ends, the town it names, count of places, and the homes and stores that stand there now |
| Town filter | all, one town, typed text that fits none or several | the dropdown's own typed filter, which lists what fits |

- Missed counts what the cause rows count today: rides for a ride, shoppers for a food, patients for a doctor. The list
  sorts by that shown number, then by key, so equal rows hold still. The footer adds up the shown numbers.
- A row shows from one trip up, and a mark from one trip up at its place. So a row whose trips are spread thin can
  have no mark, and a click still goes to its worst place.
- The 32 lines drawn at most count per home town, so a town's lines are the same alone and among all towns. A block or
  diamond two towns share adds up both.
- What a block means follows the reason, in one function. For want of stock it is the store that ran out, or for food,
  goods, a meal or a doctor also the homes with no store to go to. For a family visit it is the family's town. Else it is where a stop is wanted or was.
- Places are worked out for the rows on screen only, and kept until the next refresh. So is whether a block's homes
  have a stop, since several rows ask it of the same homes.
- The tooltip counts the places, or pairs of places, that missed a trip or more, with the misses of one place added
  up over the towns they name.
- A lunch and a school run by an adult count under Work, as they do in the share.

### Invariants

| Holds in every case | Check |
|---|---|
| With no filter, the rows plus the tails under one trip add up to the store | `peeps_missed check` |
| Every mark's entries are in a listed row, or in the picked one | `peeps_missed check`, over every filter choice |
| No share, rating or growth figure moves with School told apart | `same_test.sh` against the old build, 20 months. Passed 2026-12-16, only cause counts moved, by 1 or 2 of 13,000 from rounding |
| The window keeps its size and no control moves on any click | Screenshots before and after each toggle. Off again gives the same pixels back |
| The list changes no game state | Sync test with the window open on one side. Passed 2026-12-16, 6 months |
| A refresh on all towns stays under 5 ms on the standing save, the layer included | `peeps_missed time`, 1.3 ms on 2026-12-16. Asking every home of every town for a stop adds 2.2 ms at worst |
| Frames keep their time with all towns marked and traffic moving | frame times zoomed out, 1.2 ms with 730 lines and 4,216 blocks drawn, 0.5 ms with the marks off |
| School misses survive a save and load | `peeps_missed count` each month in the sync test, whose client loads the server's save |

The layer compares each new mark with each old one, which is fine for one town and too slow for the thousands of blocks
of all towns. It sorts both lists and compares them in one pass from now on.

### Test scenes

`peeps_missed cases <town>` puts one cause per place form in a town's store, so one screenshot of the list and the map
shows them all. `peeps_missed state` and `list` print the list, the pick and the count of marks after each action case.

- A town goes only with `peeps_zones remove <town>`, and only one with no depot or station.
- A removed stop keeps its sign for 2,000 ticks, and its rows keep its name that long. Day length 76 makes that slow,
  so set `economy.day_length_factor` to 1 first. An AI may rebuild the stop, so `stop_ai` its company.

### Settled here

- Names for the reasons the sheet does not show: No stop where they go, Ride fell through, Crash, No food, No protein,
  No vegetables, No goods, No clothes, No household goods, No medicine.
- A clinic visit with no stop or route to a known clinic reads as that stop or route, so the name, the colour and the
  filter agree. No way to a doctor is only for a patient with no clinic or hospital to go to.
- A second click on a lit Needs window row closes Problems, as it let go of the marks before.
- Opening from a row or button sets the town and the need or wish, and puts the problem filter back to all. Only my
  stops lasts the session, and Show on map starts on.
- Esc leaves the marks alone and drops the tool in hand, as in the base game, since the window now stays open while the
  player builds.
- Ctrl+click on a row opens its place in a new view, as in the Groceries list.
- The total reads "Missed", the column's word, since a shopper short of three foods counts in three rows.
- Only my stops also keeps a shop that one of the player's stops reaches, since its shelves are theirs to fill.
- A goods trip or a meal out dropped for a ride that takes too long said "No route". It now says Ride too long, for
  rides past the outing limit at any hour.
- Home too late is its own reason (user, 2026-12-16). The rides fit the outing limit, but the shopper would be home
  after it is due. It shares the colour and the filter of Ride too long, which now reads "Ride too long or too
  late". The council counts both as it counts No route, so its wishes do not move.
- Stops read by the short name on their map sign in their own town, and in full elsewhere.
- The Needs window stays about 975 px wide where the sheet drew 720, since its longest restaurant row needs it.
- An empty typing field in a list reads "Type to filter" in gray (user, 2026-12-16), here and in every other list
  that filters by typing, since they share one control.
- Problems stands last in the towns menu.
- A thin School reason fades on its own. The council adds up its misses over all kinds, so nothing is grouped back.
