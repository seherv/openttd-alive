# Needs loop: goods and clinic trips

Current rules: [Town needs](../systems/town-needs.md). This page records how they were decided.

The slice after the other stores' shelves (DESIGN.md Stores become industries, other stores), which left fuel, goods
and medicine used up town-wide with no trips and no effect on the town.

- Built 2026-10-23 (jgrpp 515e224), save v37:
  - A resident's errand day follows its index: a clinic visit 1 day in 50, goods 1 in 7, food 1 in 3. An errand on a
    rarer one's day moves to the next day, and one that would move twice is dropped. Errands start in the evening after
    work, as shopping does. A goods ride counts only with its ride there and home inside both the outing limit and the
    time left before home time. A visit tries the 8 nearest clinics with medicine, a goods trip 4 stores.
  - A store reached from another store must have a walk or a planned ride home, or the shopper does not go on. A leg on
    that finds no way counts the rest as that ride miss. A goods or medicine shelf holds at least two portions, since
    one shopper takes a whole one. The cause row reads "N visits missed, no way to a doctor".
  - Measured on the standing save, every town's founding size halved, all goods and medicine fed, household goods in 5
    towns only: about 38 to 45 thousand goods trips a month walked, 35 to 100 ridden, 17 to 34 thousand with no ride,
    15 to 23 going on to a second store. Clinic visits: 3 to 5 thousand walked, 28 to 58 ridden, 3 to 5 thousand with no
    ride. Gindinghattan (157), with no clinic, met 3.2 of 4.1 visits by riding to another town's clinic.
  - Pradingtown (17), just past its founding size, fell from 76% to 57% Needs met when its only clinic was cleared and
    the clinic the town rebuilt had no medicine, and came back to 76% once fed. Spoiled medicine greyed Sonburg's
    clinic, with "Sonburg is short of medicine" and "Sonburg has medicine again" items.
  - A v37 save loads back clean. The regression run passed, 16 months of sync and 6 of play, and the bench took
    6.00 s against 3.95 s for stock JGR, the ratio of the day's earlier runs. After the review fixes, 4 months of sync,
    6 of play, and 4.78 s against 4.14 s, both on a machine shared with another session's tests.
  - A worker's clinic visit has no time limit, so one that comes home past its departure time skips the next shift with
    no Work miss, kept as time off unless the user objects. Medicine comes in 100 kg units, about 20 thousand
    resident-days.
- Built 2026-10-23 after it (jgrpp f90dcaf, 7cf4fd6):
  - Medicine keeps 54 to 63 peep days on a clinic's shelf, the user's 60 days (2026-10-23), since its shelf's 7 age
    slots move only every 9th peep day, so saves stay as they were. Before, it spoiled whole after 7 days, and a small
    town's clinic flipped between short and back. Now a load lasts at a small clinic while stock nobody uses still
    goes bad. In real life most medicines keep one to three years. With medicine fed each month for 4 months, the
    old build gave 19 short and 5 back items and 2 months of visits finding none (949 and 1,726), the new one none.
  - The store search reads only the shelves holding a portion, keeps only the stores a trip tries, and looks for the
    nearest store without stock only when none has any, walking out by map row. Before, it walked all of about 800
    ware shelves on the standing save, village shops' fuel and builders' yards included, for every goods trip and
    clinic visit. Peep cost over 3 months, founding sizes halved and stores fed once, two pairs side by side: 39.2 us
    a tick before, 30.0 after, against 28 before goods trips existed. The rest is the errands themselves, about 2 us.
    A same test of 3 months showed no change.
- Decided (user, 2026-10-23):
  - Two new trips, both made only by residents past their town's founding size. A goods trip goes to a general or
    department store for clothes, furniture and household goods. A clinic visit goes to a clinic or hospital. School
    waits for the School runs item, since a school day is shaped like a commute.
  - A missed goods trip counts against Wishes met, so it moves only the rating. A missed clinic visit counts against
    Needs met, under 75% of which the town stops growing and under 50% its homes empty.
  - A resident makes a goods trip every 7 peep days and a clinic visit every 50, about 7 doctor visits a year. Food
    stays every 3.
  - Each clinic visit weighs its 50 days against a food trip's 3 in Needs met, so medicine weighs as much as food. Plain
    counts made visits 1.5% of a town's need trips, too little to feel. A town just past its founding size with no
    clinic in reach loses about 20 points, enough to stall it only beside another miss, and one at four times its
    founding size reaches the 75% line on the clinic alone. Picked over a limit like power's (user, 2026-10-23), since
    in real life people go far for a doctor and complain, and missing doctors shrink a place slowly beside other lost
    services, never outright. A limit would also stall every growing village, since villages have no clinic.
  - Clinic visits have no distance limit (user: "you have to go no matter what"), so a visit misses only when no ride
    reaches a clinic with medicine. The cause row says in plain words that the town has no way to a doctor, wording
    picked at build time.
- Defaults, unless the user objects:
  - Goods reach as far as a leisure outing, as agreed on 2026-10-06, nearest store with stock first. A shopper walks
    within the 16-tile shopping walk, else rides, every leg on that range as food shopping does. Goods trips count as
    plain trips in Wishes met.
  - A company's rides half counts a clinic visit with the same weight as Needs met does.
  - A shopper takes its own share from the store it reaches: 7 days of each goods kind, 50 days of medicine. A store
    out of a kind sends its shoppers to the next store in range that holds it, so a town that gets only furniture sends
    them elsewhere for the rest. A village has no general store or clinic, so its shoppers ride to a town, and their
    use goes there.
  - Trips replace the town-wide use of goods and medicine. Fuel keeps the town-wide use, since nobody drives yet.
  - A goods trip counts a third per kind found, as a food trip counts a quarter per food. A clinic visit counts whole
    when it finds medicine.
  - A clinic or hospital with no medicine turns grey, and the shortage news names medicine as it names a food. A
    general store never turns grey and has no news, since goods are a wish.
  - The rides half of a company's rating counts both trips for their carrier. Medicine found counts in the food half
    for the companies whose deliveries stocked it, goods found in neither half.
  - The Needs window gets a Goods row and a Clinic row beside Shops, each with its share and cause.
