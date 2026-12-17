# Family visits, step A stage 3 (2026-10-04, commit 99dabd0)

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

- Each peep gets a family town when it moves in, never its home town.
  - Other towns weigh by residents times (reach² / (reach² + d²))². Here d is the tiles between town centres, and reach
    is 32 tiles times the square root of the home town's residents in thousands, at least 16. Squaring makes family thin
    out fast past the reach. Without it, half the family of a small town lived over 10 reaches away, since the number of
    towns grows with distance.
  - So peeps of small towns have family nearby and city peeps anywhere. On the AI save, 78% of peeps in towns under 1,000 residents have family within 64 tiles.
  - Only towns within 10 reaches count, found through the town tree, since farther ones hold under a ten-thousandth of the weight. A town with none in range keeps its family in the nearest town. Weighing every town for each new house would cost a scan of all towns per house.
  - A new game works the weights out once per town. A save from before family towns hands them out on load.
  - A removed town stops being anyone's family town.
- 5% of outings that keep to the clock visit family instead. A night owl's night outing never does.
- The commute pass counts expected visits a day per counting stop and family town, the first stop near home whose network reaches the family town (Company ratings, counting stops). Link graph jobs copy them at spawn, with each node's town, the town most of the residents and jobs it covers belong to.
- The planner sends an origin's visits to the 4 biggest nodes of the family town it can reach there and back within an
  outing's longest ride, or that lie within walking range of it. It splits the visits by size and adds demand both ways,
  except to nodes within walking range. Each station gets a family table of towns, stations, weights and ride times.
- A peep draws a station of its family town from that stop's table, among those with a ride there and back and time for the longest visit before midnight.
  - With no route to the family town at all, the visit counts as unmet town demand and the peep stays in, so a new line unlocks visits that were already wanted.
  - When routes exist but none fits in the time left, the peep takes an ordinary outing.
  - Family a walk away is visited like an outing near home, which keeps the walk back home in range.
- The home town now comes from the home tile. That freed the record's town field for the family town, so records stay 48 bytes.
- Measured on the 4-AI save at day length 24, 6 months, against the same months without family visits:
  - About 5% of outings rolled a family visit. 2.3k set off, 4.2k were too late in the day and became ordinary outings, and 110k found no route to the family town, since the AI lines reach few towns.
  - The unmet visits show in the town figures: towns made 44k passengers in the last month and 24k reached a station, against 25k and 25k without family visits.
  - The planner counted 1.08k visits a day over 6.5k station and town pairs, and 163 stations hold 1k family choices. On the largest graph (148 nodes) a plan takes 0.55 ms on the job thread, against 0.31 ms with leisure alone.
  - Cost 20.2 us per tick against 18.6, with the peak at 444 us. A new 2048 map with 880k peeps runs its first month as fast as without family towns.
  - peeps_check stayed clean every month. A v9 save reloads with identical peep state, a v8 save hands out family towns on load, and a dedicated server and a joining client stayed identical through 6 months at day length 1.
