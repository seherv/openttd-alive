# Line names

How the agreed line names ([../ui/many-lines.md](../ui/many-lines.md), sheet signed off 2026-12-16) fit the code. The
rules and the pictures live there. This page says which part owns what.

## Blueprint

Two kinds of line. A route line (bus, truck, ship, plane) shows a code, "SJ 2". A rail line (train, tram) shows a name,
"Torregrillo Line", and its letters, "T".

### Data

On `Line`, saved from `XSLFI_PEEPS` 7, written only by commands and by the load of an older save:

| Field | Holds | Route line | Rail line |
|---|---|---|---|
| `home` | the town of the first stop when the line was made | yes | yes |
| `letters` | 1 to 4 of A to Z and 0 to 9 | SJ | T |
| `number` | its count among the company's lines with those letters | 2 | 0, which is what makes it a rail line |
| `named_for` | the place a rail line is named for, as text | empty | Torregrillo |
| `named_loop` | whether it ran round when named for it, so its name says loop | no | yes or no |
| `own_letters` | whether the player typed the letters | yes or no | yes or no |

`Group::name` holds only a name the player gave, and is empty for every other line. The colour stays the group's second
livery colour.

States against values: a line's shown text needs its kind (number 0 or not), its code (letters, number), whether the
player named it (`Group::name`) and its default words (`named_for` and `named_loop`, or the stops read live). None is worked out from
another.

Why text in `named_for` and not a town or station id: a stop can be deleted and a town renamed, and the name must stay.
Why `named_loop` beside it: a third stop on "B Line" would else read "B Loop", though a loop is named for its home.
Why nothing for a route line: its words are where it goes now, so they follow the stops.

### Parts

| Part | Owns |
|---|---|
| `peeps/peep_line_name.cpp`, rules | letters, numbers, the colour pick, `named_for`. Game state only, the same on every side |
| `peeps/peep_line_name.cpp`, texts | the code, the route words, the short and the full name, a stop's number. Display only |
| `peeps/peep_line_badge.cpp` | how a badge looks and how wide it is, and the row of badges of a station sign |
| `viewport.cpp` | where a station sign is, and asking the badge part for what follows it |
| the Lines list window, `peeps/peep_line_list_gui.cpp` | rows, folds, find, the short filter |
| the rename window, `peeps/peep_line_rename_gui.cpp` | letters, number and name boxes |
| the line window's diagram, `peeps/peep_line_diagram.cpp` | where a stop's mark stands and how wide it is, from the line's kind. It draws a rail line's mark with the badge part |

### Joins

| Where two parts meet | Owner | Why both sides agree |
|---|---|---|
| the code in a badge, a caption, a vehicle's name, a tooltip | `LineCodeText` | nobody else puts letters and number together |
| a vehicle's name and its line's | `LineShortName` | `SCC_VEHICLE_NAME` asks it for a line's vehicle and no longer reads the group's name |
| the group list and the line | `PeepLineName` | `SCC_GROUP_NAME` asks it when the group is a line's, the order export too |
| every writer of a line group's name | `CmdRenameLine` | the line window, the group list's Rename and its Ctrl+click open the rename window, a script's `SetName` keeps writing the player's name, and `CcMakeLine` writes none |
| a line's stops as shown | `LineTypedStops` | signs, stop numbers and words read the first vehicle's typed orders, or `Line::stops` with no vehicle, so an edit shows while paused |
| route or rail | `CmdJoinLine` | refuses a tram on a route line, and a bus or truck on a rail line, also one that lost its last vehicle |
| who is ours | `LineBadgeOf` | owner against `_local_company`, read once, and every badge is drawn from its result |
| a badge's width and its drawing | `LineBadgeSize`, `DrawLineBadge` | both take the same `LineBadge` value |
| a sign's badges drawn, clicked, repainted and searched for | `SignBadges` | one layout per station holds each badge's left and right edge, and all four read it |
| a stop's number on the map and in the line window | `LineStopNumber` | the place of the stop among the typed stops, each station counted once |
| letters picked in the command and the Default button | `LineDefaultLetters`, `LineDefaultNumber` | the same functions, told to leave the line itself out |
| where a joined town name splits | `townname.cpp` | one list of the nine heads, which the name maker joins from too |
| a sign's repaint and the badges beside it | `ViewportSign::MarkDirty` | badges hang off the sign's right edge. The sign keeps their width in `width_beside`, so the repaint covers the row drawn before and the new one |
| the place of a name beside a one-letter badge | `LineBadgeSize` | every code of one letter takes the widest letter's room, so a rail line that changes shape and letter moves nothing |

### Rules, every side the same

Names of towns and stations are in the world's language, the same for every player, so a command may read them. The words
"Line", "to" and "loop" are each player's own language and are never read by a rule.

1. Words of a name: accents off, split at spaces and hyphens, small words out (de, del, la, las, los, el, y, of, the, on,
   in, upon), a joined head split off when 3 letters or more follow. Anything that is not A to Z or 0 to 9 is dropped. No
   word left: "L".
2. Choices for a route line's letters, in order: two words or more give the first letters of two, of three, then a third
   letter from the second word, then from the first. One word gives its first two letters, then a third from the rest.
3. Choices for a rail line's letters: each word's first letter, the name's consonants, then rule 2, then the first letter
   with 2, 3 and on, which never runs out. A digit alone is never a choice, so "Ronda 2 Line" is N, D or R2, not 2.
4. Taken: the letters of any line of the company, route or rail. Typed letters are refused when a line of the other
   kind has them, so T 2 is never both a route and a train's second stop.
5. A route line's letters: what most of the company's route lines with that `home` have, the lowest number on a tie, then
   the first in the alphabet. With none, the first choice not taken. All taken: the first choice no rail line has, shared
   with another town.
6. `number`: the lowest from 1 no line of the company has with those letters. So two lines never read the same, also
   after a shared or typed code.
7. The far end: the last stop of the typed list whose station the list had not called at before. A, B, C, B ends at C.
   A list with one station only, A, A, ends at A.
8. A loop, for names: shape Loop, 3 stations or more and none called at twice. A new line has that shape, so A, B, C, B
   is no loop and A, B is none.
9. `named_for`: the far end's town, or `home` for a loop. A tram whose stops are all in one town takes the far end's own
   name, which is the typed one, or the word on its map sign, or its whole name. A place another rail line of the company
   is named for is taken: then the far end's whole name, then the first choice with 2, 3 and on.
10. Colour: the first of the 16 that no line of any company sharing a town has, so SJ 1 of two companies differ. All
    taken: the one fewest of them have, the first on a tie. Two lines share a town when a stop of each is in it.
11. Switching a rail line between loop and there and back names it again, its letters too unless the player typed them,
    since a new line is a loop until the player says otherwise. Nothing else changes a code, and a rail line's name stays
    through any stop edit.
12. The rules read the stops as they stand (`LineTypedStops`), not `Line::stops`, which is old until the next tick.

`CmdMakeLine` creates the line, reads its stops, and only then asks for `home`, letters, number, `named_for` and colour,
each leaving the line itself out. The load of an older save does the same late in `AfterLoadGame`, when towns and stations
are whole, for the lines in index order, and keeps their colours.

### Texts, each player's own

- What a line carries: its vehicles' cargos. Any room for passengers makes it a passenger line, an airliner's mail too.
  With no vehicle it counts as one.
- Route words, in this order:

| Case | Words | Example |
|---|---|---|
| the player named it | the name | Night bus |
| carries freight or mail, a loop of 3 stations or more for mail | cargo and loop | Mail loop |
| carries freight or mail | cargo, to, the far end's town, or its stop when that is the first stop's town | Food to Mercado |
| its vehicles carry different cargos | Food when a grocery sells all of them, else Freight | Food to Mercado |
| a loop of 3 stations or more in one town | first stop, loop | Calle Mayor loop |
| such a loop through other towns | the last of those towns, loop | Torregrillo loop |
| the far end in another town | to, its town | to Túnido-Mota |
| all in one town | first stop, to, far end | Hospital to Las Huertas |
| one station only | its name | Hospital |
| no stop left | nothing, so the code stands alone | SJ 2 |

- Full name: "SJ 2 to Túnido-Mota", "Torregrillo Line", "Torregrillo Loop" when it was a loop of 3 stations or more as
  it was named, or the player's name for a rail line.
- Short name: "SJ 2", "Torregrillo Line", or the player's name for a rail line. A route line's is its code even when
  named, as on the sheet.
- A vehicle on a line, by the vehicle names setting:

| Setting | Shown | With a parent group shown |
|---|---|---|
| short | SJ 2 #1 | Parent, then SJ 2 #1 |
| long | SJ 2 - Bus 1 | Parent, then SJ 2 - Bus 1 |
| long, where the line stands beside it | Bus 1, its number on the line | the same |
| old style | Bus 7, its company number | the same |

The rename window sends a code and one of three name choices: leave it, go back to the default, or this text. It sends
text only after the player edited the box, so a default is never saved as the player's name.

### Cases

| # | Case | Expected |
|---|---|---|
| 1 | the 74 towns of the user's map, one line each in the order of `tools/mockups/line_names_towns.txt` | the codes of sheet 4 |
| 2 | second line of a town, by bus, truck, ship or plane | the same letters, the next number |
| 3 | SJ 2 of three deleted, another made | SJ 2 again |
| 4 | the only line retyped to G 1, another made from that town | G 2 |
| 5 | a typed code another line of the company has, or letters of a line of the other kind | refused, the error names that line |
| 6 | two companies with lines in one town | SJ 1 each, colours apart from each other |
| 7 | first stop moved to another town, town renamed | code, `home` and `named_for` stay, route words follow |
| 8 | stop deleted, far end or first | code stays, words read the stops left |
| 9 | home town deleted | code stays, the list shows the line under "No town", last |
| 10 | train A to B, loop of 3, A B C B, that loop made there and back | named for B, its home's "Loop", named for C, named for C |
| 11 | tram inside one town, tram between two | named for its last stop, for the town |
| 12 | eighth rail line from names with T | letters of sheet 4's second part, then two letters, then T2 |
| 13 | 17th line of a town | the colour fewest have |
| 14 | a line far away | dark blue again |
| 15 | town named in another script, or "Ñu", or 1 letter | L, NU, the one letter |
| 16 | older save, "Line 1" and "Night bus" as names | SJ 1 unnamed, SJ 2 Night bus, colours kept |
| 17 | sign with 0, 1, 4, 5 and 12 lines | none, one, four, four and +1, four and +8 |
| 18 | sign with ours and another company's | ours first, rail before route, then by code. Theirs with round ends |
| 19 | rail line at a station | letters and a white plate with the stop's number |
| 20 | sign off screen on the left with its badges on it | the badges still show |
| 21 | zoomed out to the small signs | no badges |
| 22 | signs set transparent, hidden, or competitors' hidden | code as coloured text, nothing, only badges of ours on the signs still shown |
| 23 | click on a badge, on +3 | that line's window, the station's window |
| 24 | line deleted, recoloured, recoded, stops edited also while paused, station or town renamed, company switched, interface rescaled | the signs follow at once, and no old badge stays on the map |
| 25 | list with no line, one town, 200 lines in 30 towns | the empty text, open, folded |
| 26 | find by code, name, stop or town, the short filter, both, no hit | hits only, towns open, "No line fits" |
| 27 | a line short of vehicles, a town with 3 short over two lines | orange needs, "3 short" |
| 28 | code of 4 letters and number 999 in every badge place | fits |
| 29 | departures with ours, theirs and a vehicle on no line | one badge column, as wide as the widest |
| 30 | rename with empty letters, a space, Ñ, 5 letters, number 0 or 1000, or a number on a rail line | refused with the reason |
| 31 | Default in the rename window | fills today's defaults, saved by OK only |
| 32 | a line deleted while its rename window or a delete question is open | the window closes |
| 33 | vehicle names set to the old style | "Train 7", badges unchanged |
| 34 | an AI or a test makes a line | the same code as a player's |
| 35 | a small part of a badge row is repainted, as by a vehicle passing under it | the badges stay whole |
| 36 | an airliner with passengers and mail, a line that lost its last vehicle | to Torregrillo, the words of a passenger line |
| 37 | two trains to one town | Torregrillo Line, then the far station's whole name |
| 38 | a tram joining a bus line with no vehicle left, and the other way | refused |
| 39 | orders A, A | one name, no "to" |
| 40 | badges over a neighbour's sign | the later sign stands on top, and a click goes to what is on top |
| 41 | group and vehicle lists sorted by name, a stop moved to another town | sorted again |
| 42 | a third stop on a train's A to B, then Default | still named for B, then its home's "Loop" |
| 43 | freight that ends in its first town after a stop in another | to that last stop |
| 44 | a default name longer than the name box, letters changed, OK | still the default name |
| 45 | third and later train line to one place | no letter that is a digit alone |

Left out: a merged company's lines, since its groups and lines are deleted with it. Case 9 outside a test, since a town
goes only in the editor.

### The map signs

- `SignBadges` is built on the main thread for all stations at once, before any drawing job is queued, beside the open
  lines' routes. Signs are collected on drawing threads, so it is never built there or on demand.
- It is marked old when a line's stops, code or name changed, a line was made or deleted, any livery or company colour
  was set, or the local company, the interface scale or the game changed. It repaints the signs that changed. It is
  display only and never saved.
- Switching company or competitors' signs makes it old too, since `PrepareSignBadges` compares the view it was built for.
- A badge's place is kept from the sign's right edge, so a renamed or moved sign takes its badges along.
- The widest row of badges adds to the search margin the sign drawing uses, so case 20 holds. The test for a sign inside
  the drawn part counts its badges as part of it, so case 35 holds.

### The Lines list

- Rows: a town header or a line. Both orders are there for every vehicle type: "By town" folds, "By letter" is flat. Road,
  ships and planes start by town, trains by letter.
- A company with up to 15 lines of the type starts with all towns open, else folded. A fold stays as the player left it
  until the game closes. Ctrl+click folds or opens all.
- While a filter is on, every town with a hit is open and has no fold button.
- Within a town: route lines by code, then rail lines by letters. Towns by name.
- Group and vehicle lists sort by the shown name, so a stop that changes a line's words sorts them again.
- The rename window: the letters and the number share a row, a rail line has no number. Enter saves, Escape closes, and an
  emptied name goes back to the default.
- The night moon after the name, the Delete button and the resize corner stay as today.

### Invariants

| Holds | Check |
|---|---|
| no two lines of a company have the same letters and number | `peeps_check`, each month of a test |
| letters are 1 to 4 of A to Z and 0 to 9, `number` is 0 exactly on trains and trams, `named_for` filled exactly there | the same |
| a joining client has the same codes | `sync_test.sh`, the code in the line part of the log |
| no two rail lines of a company are named for the same text | the same |
| `SignBadges` equals one built fresh | `peeps_line signs check`, after each of case 24 |
| a part repaint draws what a full one does | a screenshot after repainting one block, equal to the full one |
| drawing 100 signs costs no measurable frame time | the frame rate window's viewport line before and after |

### Skeleton

1. Rules, fields, save, command, texts and the console commands that print them. Cases 1 to 16, 34 and 36 to 39 as a
   test script before anything is drawn: the codes of sheet 4 compared with the game's own, and lines made by the command
   from real vehicles, since a call to the rules alone skips the command's order.
2. The badge part, and every place that draws a badge today moved onto it, crude: cases 18, 19, 28, 29.
3. The map signs: cases 17 to 24, 35 and 40.
4. The Lines list: cases 25 to 27 and 41.
5. The rename window, and the diagram's stop marks: cases 30 to 33.
6. Each step's screen beside its sheet, then `regress.sh`, speed and review.
