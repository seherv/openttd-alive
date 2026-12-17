# Town needs: meals out at cafés and restaurants

Current rules: [Town needs](../systems/town-needs.md). This page records how they were decided.

- Raised (user, 2026-10-29): cafés and restaurants take nothing, "they were supposed to take things from industries
  too".
- The first design gave a restaurant two random foods (town-needs-stores-and-house-set.md). The user turned food off on
  2026-10-09 "until they have a use for it", after a café with no grocery near took about 5,000 t of dairy and kept
  none (main 7375ccb). They take mail and passengers (`RESTAURANT_ACCEPTS` in `houseset/src/stores.pnml`).
- Nothing has used them since. No peep eats out, and `PeepStoreKind::Restaurant` only names the role for jobs and the
  store builder (`peep_house.cpp`). Food acceptance alone brings back the 5,000 t sink.
- Decided (user, 2026-10-29):
  - A café takes bread, dairy and one random protein, a restaurant one random protein and two other random foods. Each
    building rolls its foods once, when built, and keeps them.
  - Both workers' lunch near their job and evening meals out.
- Defaults, unless the user objects:
  - The café's protein is any of meat, eggs, bugos and fish (the user named bugos and meat as examples). A restaurant's
    other two foods come from the six left, so it may serve two proteins.
  - The engine picks each eatery's foods as it is built, leaning to foods made near its town (2026-11-19,
    [restaurant-attractions.md](restaurant-attractions.md)). Its tiles take those foods at 8/8, plus mail.
  - An eatery keeps its foods on ware shelves, as a general store keeps goods, so the shopping search, grey test and
    Shops news never take it for a grocery. Its food keeps as long as a grocery's. Its intake closes when full, so a
    station stops taking food it has no room for.
  - A meal takes a third of a peep day's food, split over the eatery's three foods. Home food use stays as it is, so
    eating out adds about a tenth to a town's food.
  - Evening meal: an errand after work, 1 day in 10, made by residents past their town's founding size as goods trips
    are. It tries the 4 nearest cafés or restaurants with stock, walked or ridden within the outing limit, as a goods
    trip does. The village shop counts as its settlement's eatery, and its meals draw bread, dairy and one protein from
    its grocery shelves.
  - Workers' lunch: 1 day shift in 3, at the shift's middle, at the nearest café or restaurant with stock within a
    10-tile walk of the job, house workplaces and industry crews alike. It is drawn on the spot, so the shift keeps its
    times. Night shifts eat no lunch.
  - A meal counts a third per food served from stock, as a goods trip counts per kind. A missed meal counts against
    Wishes met, so it moves only the rating, never growth. An eatery never turns grey and has no news, as a general
    store, since a meal out is a wish.
  - The Needs window gets a Meals row beside Goods, with its share and cause. Meal rides count in the rides half of a
    company's rating, meals found in neither food half.
- Steps: (1) the store set's menus and eatery shelves, with evening meals, (2) workers' lunch and the Meals row.
- Built step 1 (2026-10-29, jgrpp ef8af7a1cb), code rules in docs/peeps-errands.md:
  - Each café and restaurant built from now on rolls its menu as decided. One built before keeps mail and passengers and
    no menu, since the game saves what an industry takes, so tests found new ones (`peeps_foundstore`).
  - Each food's shelf at an eatery has room for 7 days of the town's meals split evenly over its eateries, at least two
    meals. The village shop's food shelves keep their grocery room, which leaves out its meals.
  - Residents with no job make the evening meal in the daytime, as they make goods trips. Workers make it after work.
  - A meal takes only a day no clinic visit, goods trip or food shopping holds, so food shopping keeps its pace. Due 1
    day in 8, it comes up about 1 day in 9.6. Letting it take a shopping day instead cut food shopping by about 5%.
  - A third of a day's food 1 day in 10 adds about a thirtieth to a town's food, not the tenth the defaults name.
    Decided (user, 2026-10-29): measure the share after step 2's lunch. Small takers are fine, since a meal out is a
    wish, not a need, and an eatery can be one more stop for a grocery truck.
  - Measured, 4 months at day length 28 on the standing save: Sahill City (2,100 residents, founding size lowered to
    1,217) with two cafés and a restaurant fed each month served about 385 meals a month on foot and 1 or 2 by ride,
    while about 220 diners found no ride to one with stock. Its meals share reached 95%, and a village shop town's 92%.
  - The Meals kind joins Wishes met, so the Needs window already shows a Meals row. Step 2 polishes it.
- Built step 2 (2026-10-29), workers' lunch, code rules in docs/peeps-errands.md:
  - The Needs window's Meals row needed nothing more: it shows share and cause like the Goods row, lunch misses
    included ("19 diners found no meal in Sahill City").
  - Defaults set (the first told to the user, 2026-10-29): with no eatery within a 10-tile walk of the job the worker
    brought lunch from home, which counts nothing. A lunch misses only when an eatery is in walk and none has stock.
  - The village shop counts as an eatery for lunch, as for the evening meal, so lunch takes from its grocery shelves.
    The job's own café or restaurant counts too.
  - Only residents past their town's founding size eat lunch, drawn as for errands, so lunches run below 1 shift in 3
    and a worker from a town at its founding size never eats one.
  - A lunch shift wakes at its middle and again at its end, each half drawn as half a shift: the same mean and longest
    shift, spread as a triangle instead of flat.
  - Measured, 4 months at day length 28 on the standing save with step 1's setup: Sahill City's residents ate 4.1% to
    4.8% of their food out (evening meals 380 to 430 resident-days a month, lunches 160 to 200, food taken home 11,200
    to 12,900). Village shop town Sabourne Cross (220 residents) ate 8% to 11% out, lunches above its evening meals.
  - Map-wide each month about 220 lunches were eaten, 4 or 5 missed at unstocked village shops and 300 brought from
    home, 30 to 50 of them by industry crews, which missed at most 1. Unfed, the same setup missed 177 to 205 lunches a
    month and Sahill City's meals share fell to 0.
- Eatery room counts lunch (2026-10-29): a shelf's room had counted only evening meals, so a café fed weekly ran out
  before its next delivery. The town's meal use and the store size floor (café 750, restaurant 5,000 residents
  until 2026-11-19) now
  share one rate, the evening meal plus lunch as if every resident who looks for work (half of them) held a day job.
  That is 2.7 times the old room and sizes above real use, where lunches ran 45% of evening meals in Sahill City.
  - Measured, the same fed 4 months (jgrpp 62f3bb8): Sahill City's cafés hold 612 resident-days a food, up from 229,
    and its restaurant 4,083, up from 1,531. Every meal and lunch count matched the build before, since the test feeds
    once a month and dairy and proteins spoil 7 peep days after they come, so both ran short in month 3 (73 partial
    lunches) with room to spare. An overfed eatery throws out more, 11,357 resident-days in month 3 against 4,690.
- Session openttd-alive-50 held the store sets and is no longer running (2026-10-29).
