# Many lines on a big map

Raised 2026-12-15 (user): a big map with lots of vehicles gets tons of lines, so names and colours need a rethink, "i'd
get inspiration from japanese cities who have tons of lines from multiple companies for just passengers". One-off
freight stays out of it ([../design/freight-waits-off-a-line.md](../design/freight-waits-off-a-line.md)).

## Before

- A line's badge is its number in its type's list on one of 16 colours. `LineFreeColour` gives dark blue to every line
  after the 16th of a company.
- The default name is "Line 47", which says nothing about where it runs.
- The Lines list is flat, by number, one list per vehicle type, with no search.

## How Japan does it

- Rail lines have a name, a colour and one or two letters, usually from the name, another letter where two would clash.
  A stop's code is the letter and its number on the line ([station numbering](https://en.wikipedia.org/wiki/Station_numbering)).
- City bus routes have no colour of their own. The code is a character and a number, in Sapporo mostly the first
  character of the start station ([Sapporo](https://www.city.sapporo.jp/sogokotsu/index/buskeitoubangou.html)).

## Directions

Direction 2 picked on the examples (user, 2026-12-16).

1. Town codes. Every line reads SJ 1, SJ 2, TM 1 from the town of its first stop. Colours repeat between lines that never
   meet. The list folds by town, with a search.
2. Town codes for buses, trucks, ships and planes, and Tokyo's way for trains and trams: a name, letters, a colour and
   numbered stops. My pick.
3. Numbers stay, with more colours, a search and sorting.

In all three another company's badges have another shape.

## The sheet (signed off by the user, 2026-12-16)

`tools/mockups/line_names.py` draws direction 2 on the user's own towns: the map, the lists, the windows and the codes.
The game must match it. How the parts fit: [../design/line-names.md](../design/line-names.md).

- Town code: the first letters of the name's first two words, small words left out and joined names such as
  Casapelícano split. A third letter comes in when the two are taken, as on German number plates. Two letters for every
  town left 32 of the user's 74 towns with letters that say little. The first town to get a line gets the short code.
- A code and its number never change by themselves, whatever happens to the stops or the town's name. The player can
  change both. Only switching a rail line between loop and there and back names it again.
- Buses, trucks, ships and planes count together in a town, so no two lines of a company read the same.
- A rail line is named for its last stop's town, or "San Juan del Goy Loop", and a tram inside one town for its last stop.
  Its letter is the first free one among the name's words, then the name's consonants, then two letters.
  A second line to the same town takes its last stop's whole name.
- Stops are numbered from the first one on, and again when a stop is put in between, as Tokyo's Hibiya line did.
- Colour: the first of the 16 that no line of any company sharing a town has. With all 16 taken, the one used least.
- A line the player named shows that name where the route stands.
- Station signs on the map show up to 4 badges and count the rest. Another company's badges have round ends.
- The road list folds by town and the train list goes by letter. Both get a search and a filter for lines short of
  vehicles.
