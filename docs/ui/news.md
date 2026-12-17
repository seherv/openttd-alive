# News (2026-10-06)

Picked: one new news type, People, with its own off, summary or full setting beside the vanilla types, over spreading the items across vanilla types or no news.

- Events: a hamlet founded ("Lenford founds a hamlet, Lenford Cross"), a town's needs share crossing down past a
  threshold while peeps are still only noticing ("Ashby is short of milk, residents are starting to notice"), the same
  share crossing back up ("Ashby has milk again"), and a stranding, sent only to the company that stranded them ("48 of
  your passengers stranded 3 days at Lenford Docks").
- At most one item per town and kind per 30 peep days. Threshold crossings use hysteresis, so a share hovering at the line never repeats.
- The shortage item names the biggest cause, by the same names as the [Problems window](problems-window.md).
- Each item comes with its stage: the hamlet item with the rating stage (it has none today), shortages with stores, strandings with the stranding penalty.
- Built 2026-10-06: the hamlet and stranding items, in the thin newspaper style with a view of the place. The setting sits under Advisors as "Town people", default full. A stranding item needs at least 10 of the company's peeps stranded at one place over a peep day (DESIGN.md Town mood).
- Built 2026-10-08 (jgrpp 7d1f1ef): the shortage and back items, "Ashby is short of milk, residents are starting to
  notice" and "Ashby has milk again", with a view of the town. The food is bread, milk, protein, vegetables, or food
  when shoppers found none. The shortage item goes out below 75% Shops share and the back item past 85%, each kind with
  its own 30 peep day gap, and a town's items always alternate. The back item names the food the shortage item named
  (DESIGN.md Needs loop, slice 3).
- Built 2026-10-08 (jgrpp 345b4ab): People news about a town goes only to a company the town has a rating for, as listed
  in its town window: the shortage, back and shoppers items, and the hamlet item by the parent town. A stranding item
  still goes only to the company that stranded the peeps. A shortage item goes out only where a grocery ran out of a
  food it held. When a ride is the biggest Shops cause, "Ashby's shoppers can't reach its shops" goes out instead, and
  past 85% "Ashby's shoppers reach its shops again", each on two lines of the news window like the food items. One
  shortage gets one item, and the back item answers the cause the shortage item named (DESIGN.md Needs loop, decided
  after slice 3).
- Built 2026-10-09 (jgrpp 1966b98): the shortage item is decided a peep day after the Shops share falls below 75%, once
  the food misses build up, and names the biggest food the town ran out of, which can differ from the row's food. The
  back item goes out past 75% once the cause the item named has left the Shops row (DESIGN.md Needs loop, the shoppers
  item).
- Decided (user, 2026-10-09, to build, DESIGN.md Needs loop, the shoppers item): a shortage item names both a food and a
  ride cause when each has cost at least one shopper's trip, the bigger first, on the news window's two lines, "Prinnley
  is short of milk, and some shoppers can't reach its shops". The back item names what came back, "Prinnley has milk
  again, and its shoppers reach its shops", the ride part only when the ride misses really went.
- Decided (user, 2026-10-09, to build), the wording of that item: the food always comes first, and every food the town
  ran out of past one shopper's worth goes in the one item, "Sarhill is short of milk, protein and vegetables", with one
  back item once all are back. The ride part tells its size against the food's: "and some shoppers can't reach its
  shops" when fewer shoppers missed a ride than the food, "and even more of its shoppers can't reach its shops" when
  more. The size words are coloured, "some" orange and "even more" red, checked for contrast on the news window. The
  rule behind it (user): the item tells the player what matters most, so a later cause that outranks food may come
  first.
- Built 2026-10-09 (jgrpp 0c1a12e): the shortage item, decided two peep days after the Shops share falls below 75%,
  names every food the town ran out of past one shopper's trip of misses, then the ride part, "Sarhill is short of milk,
  protein and vegetables, and some shoppers can't reach its shops", or "food" when shoppers found none. "Some" is drawn
  brown, not orange: on the news window orange measured 1.8:1 against the paper and brown 4.7:1, the nearest text colour
  that reads. "Even more" stays red, at 4.0:1. The longest case, four foods with "even more of its shoppers" and the
  map's longest town name, fits the thin news window on four lines. The back item names the foods back and adds "and its
  shoppers reach its shops" when the ride misses went (DESIGN.md Needs loop, the shoppers item).
- Built 2026-10-15 (jgrpp e14639b, user, 2026-10-15, DESIGN.md Building materials and power): a power item only once
  homes start going, at the home step that empties a home for power, naming why: "Pradingtown is losing homes, no power
  station is in reach", "Pruninghall is losing homes, no power station in reach has coal" or "Wrenington is losing
  homes, power stations in reach have too little coal". Once the town is back over 50% at a home step, "Wrenington has
  power again". Both keep the Shops items' limits. Under 75% the growth row alone shows it.
- Quit item ([../design/shift-rides.md](../design/shift-rides.md)): "40 workers quit Túnido-Mota Airport, no ride gets
  them in on time", with a view of the place, a day after the first of 3 or more quit it. A town has one
  such item a week, and later quits add up for the next.

## Checkpoint: how much news

how much news, and where a followed town's details go (user, 2026-10-08, DESIGN.md Needs loop, Decided after slice 3).
The user wants explicit warnings but fears players will start ignoring news if there is too much of it. Details such as
a town missing one food, below the news line, should be kept somewhere for the towns a player follows and be easy to
ignore for the rest. UI, so a design pass with 2 or 3 directions and previews comes first. The Problems
window already names the missing food.

Merged 2026-11-19: "People are leaving Greyford for Brightvale", at the town left, the first time a home step of it
sends people to another town's camp, and "Elmstead grows as a sleeper town of Bigcity", at the sleeper, when a
growth step of the city starts a home there. Each at most once per 30 peep days per town.

Decided (user, 2026-11-19, to build with moving house): two Town people items, "People are leaving Greyford for
Brightvale" and "Elmstead grows as a sleeper town of Bigcity". Rules in [../design/moving-house.md](../design/moving-house.md)
Agreed.
