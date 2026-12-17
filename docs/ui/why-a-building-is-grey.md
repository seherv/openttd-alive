# Why a building is grey (2026-10-09)

- Asked in the first play test: a grey grocery gave no reason in the game. The user picked both places (user, 2026-10-09, to build).
- Stores became industries (2026-10-09, jgrpp 070740b), so a grocery's own window shows its shelves (Industry window),
  and the land info tool explains only an empty home: "Emptied while needs met in Honningstone was under 50%", plus the
  town window's Needs met cause on a second line while the town's Needs met is below 85%.
- The Needs window gets a Groceries list, one row per grocery of the town, village shops included, 4 rows high with a scrollbar, so a city's list never grows the window. A town with none shows one row, "No groceries yet".
- Rows (user, 2026-10-09, picked over the nearest station at any distance and a compass point always): on the standard
  save only 24% of groceries sit in a station's catchment, 47% have no station within 32 tiles, and in half of the
  two-grocery towns checked both share a nearest station. So a row names a station whose catchment reaches the grocery,
  one that can deliver its food, else a compass point and distance from the town centre. Clicking a row scrolls the main
  view to the grocery and ctrl+click opens a viewport, as in the industry directory.
- The shelf part is one phrase from the test the grey look and the shortage news use, a shopper's portion on the shelf
  (user, 2026-10-09, picked over stock columns and days per food): "no food yet", "out of food", "no milk or
  vegetables", "all four foods". Figures stay in the grocery's window, and the phrase has no units, so the demand model
  leaves it alone.
  ```
  Groceries
   near Hetbridge South       no milk or vegetables
   9 tiles north of centre    no food yet
  ```
- Built 2026-10-09 (jgrpp f001e05): a row names the local company's nearest station that reaches the grocery, else the
  nearest of any company. A compass row counts the walk from the town centre to the grocery, under the nearest of 8
  compass points, "at the centre" at none. Three missing foods read "no bread, milk or protein". Rows run nearest the
  centre first, so they keep their order as stock changes. The Groceries title is the info panel's last line, and the
  phrase column sits just past the list's widest place, with a name too long for the window cut short. The list
  refreshes with the jobs figure, every 100 frames. An empty home in a town past 85% Needs met but short of food shows
  only the first line, though food is what keeps it empty.
- Decided (user, 2026-10-09, to build): an empty home's land info adds the town's food line whenever food holds its
  refill, past the founding size with no grocery holding food, at any Needs met: "Waits for food in its shops". A town
  with no food shop, such as a hamlet whose only shop was cleared, reads "Waits for a food shop to open" there and in
  the town window's growth line ("3 empty homes, waits for a food shop to open"), since its next monthly store step
  builds one.
- Built 2026-10-09 (jgrpp 0ecf6d1). One test, the one refills and growth already read, decides both texts, so the land
  info and the growth line never disagree. The food line comes last, after the Needs met cause, so an empty home under
  85% Needs met shows three lines. On the standard save a city whose two groceries were cleared read "Waits for a food
  shop to open" until the next monthly store step rebuilt one, then "Waits for food in its shops" within the window's
  refresh. Known: a town the game itself keeps from growing shows no growth cause, so there only the land info names the
  food. A town with no site for a grocery starts another due store that month and keeps the no-shop line.
