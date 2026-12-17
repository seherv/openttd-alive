# Freight reach of a stop

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

Which industries a freight stop reaches. Raised by the user on 2026-12-01: now that industries stand close together
in towns, one truck stop often reaches both a greenhouse and the grocery it can feed. Agreed 2026-12-01 in rounds 4 to 7,
built 2026-12-02 in three steps (jgrpp 63a5faf9b5 to 10ed15c537).

## The ask (user, 2026-12-01)

- "a truck stop can include both the greenhouse and the grocery store. so... what do we even do in that case?"
- The user leans toward a dedicated stop per industry, asks why stock OpenTTD gave stops such a wide reach, and is
  fine changing the current design.

## What happens today

- A truck stop reaches 3 tiles round it, a 7 by 7 square for a one-tile stop. Rail reaches 4, docks 5, airports up to
  10 (`CA_*` in `src/station_type.h`). People left that square for walk zones ([walk-zones.md](walk-zones.md)), so it
  now serves only freight and mail.
- Freight never drops at the stop it loaded at (`first_station != current_station`, `src/cargopacket.cpp`). The
  greenhouse's vegetables leave on a vehicle, and the grocery gets only vegetables loaded at another stop.
- With that one stop, no line joins the two. The greenhouse reads "no buyer in reach" once its two-day store fills,
  and the grocery runs dry four tiles away.
- A second stop seldom splits them, since a stop within 3 tiles of the grocery tends to reach a greenhouse a few
  tiles off too.
- With a vegetable line to another town, the two towns swap vegetables. It works and pays by distance, and it looks
  silly.
- Rule gap: `PeepLinkedSurvey` (`src/peeps/peep_linked.cpp`) counts the grocery's need in the stop's network and the
  greenhouse as a supplier of that network, though none of the greenhouse's vegetables can drop at that stop. Where the
  grocery holds the network's only open need, the greenhouse makes for a buyer it cannot reach and its vegetables pile
  up. Worth fixing whichever direction wins.

## Why stock OpenTTD reached so far

- A station stands for a whole local yard. The farm's tractors, the plant's forklifts and the carts to the shops are
  never drawn, and the square is that last mile.
- Bus stops reached houses through the same square, so it had to cover a block of houses.
- Stock industries are big and far apart, and nothing needs a delivery. A taker swallows any amount, pay grows with
  distance, and freight never drops where it loaded. A producer and a taker in one square only meant hauling farther
  for more money. Nobody went short, so the case never mattered.
- This mod changed each of these. Stores are industries on the street, greenhouses stand within 16 tiles of a town
  centre, plants sit near towns, and a town needs what is hauled to it. The square now catches a supplier together
  with its own buyer, and a buyer runs dry beside a full supplier.

## Directions

- A, next-door reach (my pick). A stop reaches an industry, stores included, only when one of the industry's tiles
  lies within 1 tile of the stop. Houses keep the square for mail, people keep walk zones.
  - In play: a siding along the plant, a truck bay or lay-by at the store's door. A stop on a street between two shops
    reaches both. The greenhouse and grocery case becomes a short van run from the greenhouse's bay to the grocery's.
  - Freight for a town goes to each store's door, as a round from a town yard or straight from the plant. A town with
    several stores needs a bay at each, where one stop near the centre covers them today. Shared stops become rare,
    and the taker switch stays for those.
  - Cost: medium. One filter where `RecomputeCatchment` collects industries and where acceptance reads industry
    tiles, the coverage view's freight ring, PeepsAI's freight stop placement, and a standing save rebuild. Fits the
    architecture, since the catchment code already sets a reach per stop kind.
- B, the square stays and the station picks a side. The station window's switch, built for takers, gains suppliers.
  The player turns the grocery off at the greenhouse's stop and the greenhouse off at a stop near the grocery, then
  runs a van between the two.
  - In play: nothing changes until the player reads a station window, and in a dense town every stop near the grocery
    needs it.
  - Cost: small, the switch and the rule gap fix.
- C, local trade. A producer within a few tiles of a taker of its cargo sells to it by itself, with a game van on the
  street ([../peeps-vans.md](../peeps-vans.md)). The player hauls the rest and everything farther.
  - True to life, since a greenhouse runs its own van. But greenhouses stand by towns by rule, so town vegetables
    leave the player's hands, and features serve towns through what the player hauls to them.
  - Cost: medium. Not my pick.

| Direction | Preview |
|---|---|
| Today | `. G G G . R R .` / `= = =[T]= = = =` / T reaches both, the greenhouse's vegetables cannot drop at T |
| A | `G G G . . . R R` / `==[D]======[B]=` / D reaches the greenhouse, B the grocery, a van runs D to B |
| B | Station window: `Vegetables from [x] Invernaderos de Toro 5.0 t a day` / `to [ ] Ultramarinos, switched off here` |
| C | Industry window: `Vegetables: 5.0 t a day, 1.2 t to Ultramarinos by its own van` |

## Round 2 (user, 2026-12-01)

- Asked: do rail or airports need a reach of 2, what if generation or the player puts two industries next to each
  other with one stop touching both, and which play styles can find a bay at every store a chore. The user does
  not find them a chore.
- Reach 1 for every stop kind (my pick).
  - Rail: the player lays the platform beside the plant, and plants stand on open land near towns.
  - Airports: only terminal pieces give reach ([../airports-code.md](../airports-code.md)), so a cargo terminal goes
    beside the plant, or the freight finishes by truck, as real air freight does.
  - Docks are the one case. The coast region puts a refinery within 6 tiles of the sea, not on it, and oil wells
    anywhere on an island. Pick: industries of the coast and river bank regions are founded with a side on the water,
    as a refinery has its own jetty, so a quay or a pier's root fits beside them. A truck stop joined to the dock
    station works as a pipe, but nobody will find that trick.
- Two industries one stop touches:
  - Two buyers, as two shops across a street. The split by need and the taker switch already handle it, and one
    delivery bay serving two shops is common in real streets.
  - Two suppliers: both load there, nothing to solve.
  - A supplier and a buyer of the same cargo (pick): world generation, industry founding and the engine's store sites
    keep them at least 3 tiles apart, so no one-tile stop touches both. The player can still fund one beside the
    other or build a long stop between them. Then the stop works as today. The supplier's output leaves on vehicles,
    and the buyer gets loads from elsewhere. The station window says so on that cargo's row, and the rule gap fix keeps
    the supplier from counting that buyer.
  - Not picked: a direct hand-off between touching industries. A player can fund a greenhouse beside each grocery
    and never haul vegetables.
- Play styles where bays can be a chore:
  - Wide rural service. Every settlement has a grocery, a restaurant and a gas station, so a hamlet one stop covers
    today can need three bays, and a van round through ten villages up to thirty stops.
  - Towns that keep growing. `BuildMonthlyStore` founds up to one store per town a month, and today the old stop
    often covers it. Under A each new store can need a new bay, so a big network keeps asking for small fixes.
  - Rail only play. A station in a town centre feeds the shops off the train today. Under A every rail-fed town needs
    a truck leg from the station to the doors. Real rail freight for shops also ends on a truck.
  - Dense old centres with no room for a lay-by, where a stop in the street holds traffic while a van unloads.
  - Pick for the first two: `FindStoreSite` founds a town's stores beside its other stores where it can, a shopping
    street. A one-tile bay on it reaches up to 6 shop tiles, 3 each side, so a village's three stores share one bay
    and a new store often opens within reach of the bay already there.

## Round 3 (user, 2026-12-01)

- The user expects most freight to end its trip by truck and hopes cargodist handles it. It does. Freight has no manual
  mode and routes over every line of its cargo, so a train's freight for a store changes to a truck at the town
  station by itself ([decided.md](decided.md)). Tested 2026-10-09 on the user's autosave, ore rode a train to
  Aberfield Exchange and a truck on to the steelworks with plain orders. Linked production counts the store's need
  for the far supplier too, since both lines sit in one link graph. A step of A still runs a train, yard and van
  chain to check.
- Agreed: generation keeps a supplier 3 tiles from a buyer of its cargo. Asked: a player who funds an industry beside
  a store must not break its supply. The user floated stops built for an industry, and industries as the stops.
- 1, stops built for an industry (my pick). A freight stop serves what it touches, but for a cargo two touched
  industries trade, it serves only one of them, the one it was built for.
  - Build tool: hovering a road tile between the two outlines the industry on the cursor's side and shows "For
    Ultramarinos" by the cursor. A second stop built for the other industry stays its own station, never joined.
  - The station window names what the stop is for, with a control to switch it.
  - A later industry never takes over a stop. Founded or funded beside a stop, it starts off there for any cargo it
    trades with what the stop already serves, so the grocery's bay keeps feeding the grocery.
  - In play: a greenhouse funded beside the grocery gets its own bay, and a van runs the few tiles between them. The
    run pays almost nothing, as a trip of two tiles does.
  - Cost: small to medium. The taker switch of [industry-orders.md](industry-orders.md) gains a supplier side, the
    tool sets both on build, and the switch rule for a later industry changes from "starts on".
- 2, industries as the stops. Every industry and store comes with its own stop on its road front, which every company
  uses, as an oil rig has its own station. Orders name the industry. Supplier and buyer always have separate stops,
  and every store comes with its bay.
  - Against: neutral stations exist only for oil rigs and fishing grounds, served by ships. These are all new: road
    stops shared by companies, room at a built-in stop (a busy plant needs more bays than a station nobody owns
    lets the player add), a stop tile in every layout and store's art, and a road to every such stop at founding.
  - Rail, ships and planes still use the player's stations, so 1's rule is needed for them anyway. The player also
    loses the choice of where trucks stop.
  - Cost: large. Not now, and worth another look only if bays turn into a chore in play.

## Round 4 (user, 2026-12-01)

- Agreed: freight stops reach 1 tile, and a stop is built for one industry, as close to it as the stop can stand.
- Dropped: industries as the stops, since companies would have to share them.
- Asked: does a stop per industry make rail harder, and does a bay on a shopping street, where a van parks once and
  unloads for every store, break the stop per industry rule, or do one-tile stores not count.
- Rail:
  - Reach counts per station, not per platform. A station reaches an industry when any of its tiles touches it, so a
    yard of four platforms needs only its outer platform along the plant, and a long platform can run past the
    plant's end.
  - Rail freight mostly runs one station per industry already, a mine's loader to a plant's siding. The changes: the
    station stands at the plant's side, not 4 tiles off, a station in a town centre no longer feeds the shops (the
    train ends at a town station and vans do the doors, round 3), and a station between a mill and the factory it
    feeds serves one of them for that cargo.
  - Hills: a mine stands on its own flattened pad, and the tiles round it mostly slope down from the pad, so platforms
    on foundations sit at the pad's height. Where the ground is too rough, a truck stop at the mine joined to platforms
    on flatter ground up to 12 tiles off (station spread) carries the mine's output, as a conveyor to a loader does.
  - Room: town growth puts houses on any free tile, beside an industry too (`town_cmd.cpp` checks none). A town that
    grows round a plant can leave it no free side, where a stop 3 tiles off works today. Pick: no house goes on a tile
    next to an industry other than a store, so a plant keeps a one-tile yard for a road or siding.
- Shopping street:
  - Stores only take cargo (`houseset/src/stores.pnml`), so two stores never trade with each other. The built-for
    rule only acts where a supplier and a buyer of one cargo touch one stop.
  - S1, a stop also serves its neighbours (pick). A stop is built for one industry and named for it. It also serves
    every other industry it touches, except for a cargo one of them sells to the other. A bay on a shopping street
    serves each store it touches. A van drops its food there once, split by need between the grocery and the cafe
    ([shared-stop-delivery.md](shared-stop-delivery.md)), and real delivery drivers do the same with a trolley.
  - S2, a stop serves one industry only. Each store has its own bay, and the shopping street only puts the bays a few
    tiles apart, so a van calls at each in a row. A village needs 2 or 3 bays where S1 needs one, and the split by need
    and taker switch leave freight stops.
  - The user's idea, stores excepted, plays as S1 for stores and as S2 for the rest. Once generation keeps suppliers 3
    tiles from their buyers, it differs from S1 only where two plants that do not trade share a siding, as in a real
    industrial park. Not picked.
- Still open: S1 or S2, coast and river bank industries founded with a side on the water (round 2), and the house rule
  for a plant's yard.

| Direction | Preview |
|---|---|
| S1 | `G C P` / `==[B]==` / B touches grocery, cafe and petrol, one call drops food for G and C and fuel for P |
| S2 | `G C P` / `[b][b][b]` / one bay per store, a van round calls at all three |

## Round 5 (user, 2026-12-01)

- Asked: whether the hill answer means trucks, a ring free of buildings round every industry, S1 and S2 pros and cons,
  which industries the coast and river rule covers, and whether trucks could serve them. Very short feeder runs of a
  tile or two trouble the user.
- Hills: no truck drives. A truck stop beside the mine, joined to the rail station's platforms up to 12 tiles off
  (station spread), makes one station. The mine's output enters at the stop and loads on trains at the platforms, as a
  conveyor to a loader does. Stock rules, nothing to build. A lone truck stop is an odd look for it, and a loader piece
  can come later as art.
- Where very short feeders would be forced, and what avoids each:
  - A mine on rough ground to rail: the joined stop.
  - A refinery, sand pit or oil well near water to a ship: founding them with a side on the water.
  - A supplier near its buyer, as a town's greenhouse and its grocery: never forced. The run is the player's choice,
    pays almost nothing, and is 3 tiles at the least.
- The ring (user's idea): nothing the game builds goes within 1 tile of an industry. Pick:
  - Every industry but a store keeps a 1-tile ring free of buildings (houses, stores, other industries, objects), at
    generation, at founding by the game or a player, and in town growth. Roads and rails may cross it, so a town road
    along a plant is its way in, and a player can fund a plant against their own station.
  - Stores are excepted, since a store's way in is the street it faces, and a ring would break up a shopping street.
  - Industries then stand at least 1 tile apart, so a stop in the gap can touch two. S1 handles that.
  - Limit: houses just past the ring can still wall it off from the roads, and pulling down one house opens a way.
- Coast and river rule covers sand pits (low river banks and the coast), the oil refinery (coast) and oil wells
  (islands), `REGION_RULES` in `src/worldgen/industry_regions.cpp`. Fishing grounds stand at sea already. A dock and
  a truck run reach them today, as the very short feeder above, so founding on the water stays the pick.
- S1, a stop also serves its neighbours:
  - For: a village's stores share one bay, so a van round makes one call per village, and a busy centre needs fewer
    bays where road room is short. A siding between two plants that do not trade serves both. A player can still
    build a bay per store and switch the others off, so S1 allows S2's style. The split by need and switch stay.
  - Against: two things to read, who the stop is for and who else it serves, and the station window shows both. A
    drop split by need is harder to follow than a drop for one store. A store founded later beside the bay takes a
    share until switched off.
- S2, one industry per stop:
  - For: one rule, the stop is the grocery's in its name, window and orders. All it gets goes to the grocery. A
    supplier and buyer never share a stop, so the built-for rule and the switch go. Each served store shows its bay.
  - Against: a village needs 2 or 3 bays, ten villages up to 30 calls. Each bay takes a road tile or lay-by, in streets
    that may lack room. A bay touching three shops serves one. A plant cluster needs a station per plant.
- Still open: S1 or S2, the ring, and coast industries on the water.

## Round 6 (user, 2026-12-01)

- Agreed: S1, the ring round every industry but stores, and sand pits, the refinery and oil wells founded with a side on
  the water.
- Asked: how to avoid very short feeders, as a van loading at a greenhouse, driving one tile and unloading at the
  grocery. The user wants a concept that makes sense, not only a game rule.
- Right next door can no longer happen. The ring leaves at least 1 free tile between a greenhouse and a store, a
  player's founding included, and generation leaves 2.
- Rounds (pick, nothing to build). A real delivery to the shop down the street is one call of a round, as a bakery
  van, a market gardener's van or a brewery's lorry makes, never a trip of its own. Town freight runs the same way, a
  van loading at the greenhouse and calling at each store bay in town, then the next village, with the grocery near
  the greenhouse as its first call. A van line runs a round today, cargodist drops by need at each call, and freight on
  call reads every store on the line ([../lines-on-call.md](../lines-on-call.md)).
- Greenhouses at the town's edge (pick). The greenhouse is the only producer founded inside towns, within 16 tiles of
  a town centre by its set's location check, picked 2026-10-05 to give each town a short local run
  ([industry-set-scouting.md](industry-set-scouting.md)). Plants already stand on plains within 32 tiles of a centre
  (`PlainsNearTown`). Founded on open land at the edge, as real market gardens are, the local run goes from the edge
  to the centre's shops. As the town grows round it, the ring keeps houses off and the 3-tile gap keeps stores off.
- Not picked:
  - Carrying by hand between neighbours. Rejected in rounds 1 and 2, since a player could fund a greenhouse beside each
    grocery and never haul vegetables, and towns must be served by what the player hauls.
  - A wholesale market, as Spanish cities run Mercamadrid and Mercabarna. Producers sell to the market and stores buy
    only from it. True to life, but a new building and one more leg on every food chain, and the player's town yard
    already plays that part through cargodist transfers.
- Still open: greenhouses at the town's edge.

## Round 7 (user, 2026-12-01)

- Agreed: greenhouses founded on open land at the town's edge, since they need more room. Every point is agreed, and
  the build starts with a blueprint of how the parts fit.
- Asked: mail, since one stop per house would be silly and mail vans need reach like a bus stop's.
- Mail keeps the whole square (3 tiles for a road stop, 4 for rail, `CA_*`). Reach 1 filters industry tiles only.
  Houses make and take mail through the square as today, and walk zones stay for people only
  ([walk-zones.md](walk-zones.md)). Stores and civic buildings take a little mail per tile (2/8) as industries do, so
  past 1 tile their share drops out and houses carry the mail acceptance.
