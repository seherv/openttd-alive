# Decided

- Every resident is an individual peep with a home, a job, needs and trips. The user rejected aggregate-only and storyteller-only models.
- Jobs come from everywhere: houses (shops, offices, hospitals, cinemas), industries, airports, docks, stations, depots (mechanics), vehicles (drivers), company HQ. Concepts matter, art assets do not.
- Walkers on the map come later, as a cosmetic client-local layer that is not synced in multiplayer.
- Gameplay over spreadsheet. The player reads a few clear signals, never every variable. Simutrans-Extended is the anti-goal for complexity. OpenTTD, not SimCity: the economy stays light and tuned for feel, the core is getting people to places efficiently.
- Performance is a hard requirement: lockstep-safe, no desyncs, smooth on a large map.
- Unmet needs make peeps unhappy, and unhappy peeps move away or stop moving in. Delivery pay stays vanilla.
- Peep day ~7 real minutes at normal speed. Games run at day length 28 (user, 2026-10-06): a month is about 4 peep days
  (28 minutes) and a year 48 (5.7 hours), with town and industry cargo scaled by day length so freight keeps vanilla's
  pace per minute. The user plays for the network, not for time passing, and things that take long in life may happen
  within a day. The status bar shows the month and year with no day number, beside the peep time, as RollerCoaster
  Tycoon did, so the date never seems to jump days overnight (REDESIGN.md Status bar). A future day and night filter
  follows the peep clock.
- Staffing: towns never shrink below their founding size. Even a miserable town keeps a minimum share of residents
  willing to work. Company staff, with no drivers, are in [company-jobs.md](company-jobs.md) (user, 2026-11-14).
  Making money more interesting is deferred.
- Peeps make several trips a day to changing places: work, leisure, obligations like hospital or supermarket. Routing must handle many destinations per origin that shift through the day, not one fixed commute.
- Passengers get exact destinations and only leave the network at the station they want, through destination-aware cargodist (see Exact destinations). The user rejected statistical matching as what makes the game feel arbitrary.
- A peep rides from the nearest station near home that has a working route to a station near its destination. A destination within walking range is walked. A trip with no route that is too far to walk is skipped, the peep stays home and loses happiness.
- Walking range is 8 tiles (2026-10-02).
- Trip choice (2026-10-02): each trip picks among places the network reaches. Leisure is re-chosen every trip, jobs change rarely, homes change by moving. A new line opens new choices to the peeps it reaches. Discovery shapes tourism only and never drives trip choice.
- Tourism (2026-10-02): every attraction has a strength and a reach, measured in travel time over the network, and its
  pull fades smoothly past the reach, so trips follow odds, never hard rules. Big cities pull by size with a reach
  across the whole map. A park has a small reach and pulls hardest on nearby towns without one, a big park reaches
  further. Peeps mostly skip an attraction of a kind their own town has, now and then going for a change, and peeps in
  towns that lack one go out more often. Travel appetite stretches the reach, so adventurers sometimes take a plane or a
  ship to a remote town for its park. When adventurers visit somewhere, word of mouth raises their home town's interest
  in that place, which raises the odds of a trip there without sending whole towns, and homebodies stay home. Interest
  halves about every 20 peep days, on the peep clock since day length is a setting. Coast towns pull more in summer and
  mountain towns in winter, from town tags worked out from the land (sea near the center, height or snow line), which
  assumes a slow calendar like factor 24. A restaurant serves two random foods as its everyday menu, shown in the town
  window from the start and leaning toward foods made near the town, so a fishing village serves fish (2026-10-05), and
  one stocked with every food category, with three choices in each (or every choice the industry set has), becomes an
  attraction.
- Long trips (2026-10-05): a tourism trip whose ride does not fit in one day lasts several days. Every town hosts a few
  overnight guests (2 per 50 residents, raised from 1 on 2026-10-06), and hotels add beds: two thirds of a hotel's
  people become beds and a third staff (93 beds, 47 jobs). A trip to a full town is not taken and counts as a missed
  wish. Workers travel too, taking a few days off now and then (about 1.6 peep days per game year at day length 24), and
  their workplace is short while they are away. Travel appetite is three levels per peep, drawn at move-in: 30%
  homebodies travel half the normal reach and never stay over, 55% travel the normal reach, 15% adventurers travel three
  times as far and spread word of mouth. Each station keeps one destination table per level, and the planner searches
  routes once and weighs them three ways. Hotels belong to cities, not villages (2026-10-06). The town's own beds cover
  small towns, and a town builds hotels only past a size. Default unless the user objects: 2,000 residents. Past that
  size, hotels follow demand (2026-10-06). A town that keeps turning trips away for full beds picks hotels more often as
  it grows. Guests do things where they stay (2026-10-06): each day of a stay a guest goes out from its bed the way a
  peep without a job goes out from home, and comes back to the bed. Its rides count in the host town's figures, since
  the host's lines carried or failed it.
- Town rating follows the town's mood (2026-10-05). The share of needed rides and of wished rides that worked sets a
  target rating: Very good while needs are under 50%, rising to the top of Excellent as needs reach 95%, and into
  Outstanding only then, as wishes rise from 25% to 75%. A company with an active station in the town moves toward the
  target by a fixed step each month, however many stations it has, and one without drifts down. The stranding penalty
  still pulls the company that stranded peeps below it. A missed wish costs 1 happiness against 4 for a skipped commute.
  A town where nobody needs a ride counts as fully covered. The town window shows both shares. Each share is an average
  that halves about every 2 peep days on the peep clock, not last month's count (2026-10-05). A month at day length 24
  is only about 3.4 peep days, so a small town's monthly share would jump, as RVG's did for towns served by ships.
- Family visits (2026-10-02): a small share of trips visit the peep's family town, regardless of pull. A peep who moves
  keeps their old town as family. At spawn, peeps in small towns get family nearby and peeps in cities get family
  anywhere on the map. Each other town weighs its population times a distance falloff whose reach grows with the home
  town's population, picked from one weight table per town built while spawning its peeps. Family ties ignore the
  network, so a new line can unlock visits that were already there. Family too far for a day out is visited on a trip
  with a stay, and most stays in the family town sleep at the family's (2026-10-06).
- Peeps come from houses next, before leisure trips (2026-10-02), so the volume experiment runs on real homes and jobs.
- Houses split into homes and workplaces by look (2026-10-02). A building that looks like a home holds residents,
  anything else (shops, offices, hotels, cinemas, churches, schools) holds jobs, and a home business looks like a
  business. Roles come from a table for vanilla houses, which ITL shares since it keeps vanilla's IDs and names, one for
  CET, and NewGRF badges for an own set. ITL Houses is the base set for now. Our own house set gets made in the industry
  set session (2026-10-06), from other sets' ideas and art, under the licence rule in docs/sets.md. Central European Towns
  is not a target. Its homes above shops are an idea to keep, but not its art.
- Apartment blocks are homes. Buildings with shopfronts below and homes above split their people, a quarter jobs and the rest residents (2026-10-03).
- Passenger distribution has no manual mode, since peeps plan their rides on the link graph (2026-10-03). Old saves and configs with manual load as asymmetric.
- No manual distribution for any cargo (user, 2026-10-09, built 2026-10-09, jgrpp a4ac8dd). Cargodist is the only way to
  play: freight needs it for the factory wants and for refused loads finding another buyer, and the user's config
  quietly started the first play test with freight on manual, where a train drops freight short of a buyer only on a
  Transfer order. Every cargo class loses the manual mode, and saves and configs with manual load as asymmetric. A
  per-cargo override set to manual loads as its class's mode. Mail and armoured keep the choice between the cargodist
  modes and default to asymmetric. Tested on the user's last autosave with freight on manual (2023-04-18), with the
  train's Transfer order at Aberfield Exchange, the user's workaround, set back to a plain order. Over 4 months the
  build before kept the Bobridge Mines ore aboard, and the Aberfield steel mill's deliveries fell from 18 t a peep day
  to none while it waited for its main input. This build loaded freight as asymmetric, routed the ore through Exchange
  to the Aberfield Steelworks truck stop from the first month, with 9 to 54 t waiting at Exchange between trucks, and
  the mill's deliveries rose to 228 t a peep day.
- Town population stays residents, and the town window shows visitors beside it (2026-10-02). Subsidies, the bank's 1200
  minimum, NewGRF town variables and the population cache check all read population. With the house split, residents are
  only the people in homes, so NewGRF rules that read population (ITL's 10,000 for a stadium, CET's village to town to
  city steps) trigger later. Airport noise limits, town bridge and tunnel lengths and the population scripts see also
  follow residents, and towns from a town data file grow more houses to reach their listed population.
- Peeps join passengers in two steps (2026-10-02). Step B: peep commutes shape passenger demand while vanilla towns still make the passengers. Step A: peep trips make the passengers, with a ledger of peeps in the network.
- Step A volume (2026-10-02): vanilla town passengers are switched off entirely, and peep trip rates get tuned toward a
  target found by experiment. Expected: very low volume from towns, very high from cities. Remote towns still need
  service, since their peeps staff the economy. Mail stays vanilla. Oil rig passengers become its workers.
- Industry workers (2026-10-02): industries need workers to produce. Jobs fill in order: peeps living within walking
  range, commuters the network brings in, outside temporary workers who fill part of what is left after a delay, then
  open jobs cut output. Industries are not the player's, so the fallback costs output, not money. Job counts stay modest
  and follow production level. A reasonable share of peeps is busy with work or school across a mix of employers, and a
  town feeding one factory can happen without being the rule. Peeps with no job in reach start unemployed and take
  reachable jobs quickly. Towns and industries show employment numbers so the player can find workers, and the industry
  window lists jobs as locals, commuters, contractors and open. Unemployment counts as an unmet need, and the
  founding-size floor means a jobless town stops growing instead of collapsing. Tuned for feel. Output follows turnout
  (2026-10-03): the people who worked a shift there that peep day, against its jobs. Contractors come once a shortfall
  has lasted some days, stay for weeks, and leave when locals and commuters cover the jobs again. Factories keep a stock
  of delivered input that the crew works off, at a capacity that follows recent deliveries on a flattening curve.
  Perishables spoil within days, the rest sits in a warehouse with a cap. A factory that sees its warehouse filling
  stops taking that cargo, so surplus is refused, never thrown away. Asymmetric and symmetric (and JGR's asymmetric
  variants) are cargodist modes, set per cargo class in the game settings. Freight takes "Distribution mode for other
  cargo classes". Under cargodist a filling factory also asks for a smaller share of the cargo before the intake closes,
  and a nearly empty one for a bigger share (2026-10-04). Under cargodist a load refused at a closed intake picks a new
  buyer on the spot if the plan has one, and heads back only when nobody else takes that cargo (2026-10-04). The whole
  design needs freight on a cargodist mode, asymmetric for one-way freight, and no cargo has a manual mode (2026-10-09,
  Decided).
- Town sprawl (2026-10-03): towns thin out toward the edge, so a stop catches fewer people. A plot's chance of being
  built falls with its distance from the center, measured against the town's size, so old suburbs fill in as the town
  grows. Skipped plots stay grass, since cutting trees near a town costs rating (2026-10-04). The edge keeps 1 in 8
  (2026-10-04). Workplaces lean to the center and homes to the edge. Big towns also grow satellite suburbs out along
  their roads, at a station on a passenger line out of the town when there is one (2026-10-04), and hamlets form as
  splinters from a town or a busy industry rather than being founded alone. A hamlet is a small town of its own, with
  its own name and rating (2026-10-04). Tuned carefully, by screenshots.
- Stranded peeps (2026-10-02): a peep whose trip fails away from home waits there for a route home, and after a few peep
  days walks home unhappy. A failed trip near home ends with a walk home. A peep notes the last company that carried it,
  and that company pays each day the peep is stranded, in money and in rating with the peep's home town. Rating lost to
  stranding fades back on the peep clock, half in about 2 peep days, since people forget. Where stops of several
  companies have a route, a company with a poor rating in the peep's town counts as farther away, so the grudge only
  bites where there is a choice. Another company that brings it home gets a fare bonus and rating. The penalty stays
  above the bonus, so two companies cannot farm it.
- Crashes stay as in vanilla (2026-10-02). Peeps aboard a vehicle that is destroyed survive and go home less happy, and crash news reports injuries, not deaths.
