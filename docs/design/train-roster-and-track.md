# Train roster and track types

Current rules: [Vehicles and drivers](../systems/vehicles.md). This page records how they were decided.

Built 2026-11-12. The generator and its rules are in [../sets-vehicles.md](../sets-vehicles.md), the earlier builds
in [vehicle-set-train-ship-aircraft-builds.md](vehicle-set-train-ship-aircraft-builds.md).

## Decided and built

- One track type (user, 2026-11-12): plain rail goes, since diesels already run under wires and wiring cost €75 a
  piece against €273,000 for a locomotive. Every non-maglev engine runs on electrified track (`track_type`), and the
  game offers a rail type only while a sold engine runs on it. Wagons keep plain rail, which runs under wires.
- Electrified track costs what plain rail did: €150 a tile, with stations, bridges, tunnels and upkeep unchanged. The
  money table prices a rail tile at €150 ([town-needs-money.md](town-needs-money.md)), and the base game's €225
  under wires would have raised every rail build by half. The money test checks it on the Gravita's track.
- One train per job (user, 2026-11-12): the BR 67 and the Flirt left sale. The Lint is the one local unit, the
  cheapest seat and a clear step below the Taurus. The BR 67 also stays in figures.py as a reference, so the coaches'
  pooled running keeps its value.
- The ICE 3 sells as 4-car sets that couple to the real 8 (user, 2026-11-12), not as the user's 2-car sketch: 217
  seats, 1.9 tiles, half the 8-car order price and running. Two sets make 434 seats in 3.75 tiles. Every length runs
  alike and costs the same a seat. With 2-car units high speed would open thin long lines cheaper than a Taurus with 2
  coaches (€614,000, 140 seats). With 4-car sets the Taurus keeps them and high speed is the step a busy line grows
  into. No real high-speed train is 2 cars. Short real sets are 4 (Norway's class 78) and 6 (class 395).
- The money scale did not move: every other item's price and running is the same to the euro, the ICE 3's half.

## The roster

Figures from `trainset/tools/trains.py` on 2026-11-12, at medium costs, running a year at day length 28. A game hour
is 1,800 ticks, and a train covers a tile in 2,048 / speed ticks.

| Train | Job | Top speed | Power | Carries | Price | Running a year |
|---|---|---|---|---|---|---|
| Gravita | light freight, the cheap start | 100 km/h, 88 tiles/h | 1,350 hp | up to about 12 wagons | €161,000 | €19,300 |
| Taurus | heavy freight, and passengers with coaches | 230 km/h, 202 tiles/h | 8,600 hp | 32 wagons or 6 coaches | €273,000 | €18,900 |
| Coach | behind the Taurus | 230 km/h | | 70 seats | €170,000 | €12,700 |
| Freight wagon | behind either | 120 km/h | | 25 t | €6,800 to €12,800 | €770 to €1,450 |
| Lint | local unit, 2 cars, chains | 120 km/h, 105 tiles/h | 845 hp | 146 seats | €316,000 | €26,000 |
| ICE 3 | high speed, 4 cars, couples | 330 km/h, 290 tiles/h | 5,364 hp | 217 seats, 1.9 tiles | €1,446,000 | €74,100 |

A seat costs €2,200 in the Lint, €3,100 to €4,400 behind a Taurus (6 coaches to 2) and €6,700 in an ICE 3. The
Transrapid and the L0 run on maglev track.

## Where each train wins

Stop to stop times in game minutes, full, on flat straight track, from the game's acceleration formula
(`GroundVehicle::GetAcceleration`, original braking). Computed, not timed in a game.

| Tiles between stops | 20 | 40 | 80 | 150 | 300 | 600 |
|---|---|---|---|---|---|---|
| Lint | 13 | 24 | 47 | 87 | 172 | 343 |
| Taurus + 4 coaches | 9 | 15 | 27 | 48 | 92 | 181 |
| ICE 3, any length | 10 | 15 | 24 | 39 | 70 | 132 |

- The ICE 3 needs 60 to 65 tiles to reach its speed, full under realistic acceleration, where the others need 5 to 20
  with their design trains (train_line.py's speed runs). Under 80 tiles between stops it is no faster than a Taurus, so
  its length never makes it an interurban train. Its use is long hops.
- A Taurus with 2 coaches has 45 hp a tonne and beats the Lint on time at every distance. The Lint's case is price: a
  Lint line costs about a quarter less than the same line with Taurus trains.
- Gravita against Taurus on freight: with 8 wagons the Gravita is 15 minutes slower over 100 tiles and €112,000
  cheaper. With 24 it needs 150 tiles to reach its speed, the Taurus 10.

Whole lines, 10 minutes at each end and 3 at each stop between:

| Line | Train | One way | Trains | Seats an hour | Fleet price | Running a year |
|---|---|---|---|---|---|---|
| 120 tiles, a stop every 40, every 30 min | Lint | 79 min | 6 | 292 | €1.9m | €156,000 |
| | Taurus + 2 coaches | 47 min | 4 | 280 | €2.5m | €177,000 |
| 400 tiles, one stop half way, hourly | Taurus + 4 coaches | 128 min | 5 | 280 | €4.8m | €348,000 |
| | ICE 3 | 101 min | 4 | 217 | €5.8m | €297,000 |
| 800 tiles non-stop, hourly | Taurus + 6 coaches | 242 min | 9 | 420 | €11.7m | €854,000 |
| | ICE 3, 2 sets | 173 min | 7 | 434 | €20.3m | €1,038,000 |
| | ICE 3 | 173 min | 7 | 217 | €10.1m | €519,000 |

- High speed costs about twice as much a seat and saves a quarter of the time on long hops. It pays where a line
  fills its seats, and it needs fewer trains only on long lines.

## A dropped model in a running save

- Deleting an item breaks the games that run it. Measured on a copy of the user's save (2026-11-12), whose one train
  was a Flirt: the Flirt had no seats and no cost and never left its depot.
- So a model leaves sale but stays in the set, unsold ([../sets-vehicles.md](../sets-vehicles.md)), and keeps running
  where it was bought. Replace fleet moves a line off a model no longer sold to the sold model nearest its top speed
  (`ReplacementModel`), the newer on a tie, each train at its next depot visit: the Flirt to the Lint, the BR 67 to
  the Taurus. The train heads for a wired depot, since a plain one can't build an electric replacement
  ([../lines-code.md](../lines-code.md)).
- Measured on copies of the user's save (2026-11-12): two Flirts sharing line 1 with two Tauruses both became Lints
  and the four ran 3 months with no jam. A BR 67 hauling 4 coaches drove to the wired depot, came out a Taurus with
  its coaches and ran the line 3 months beside two Tauruses: 672 departures, none run twice.
- Plain track stays in old saves, since new games can't build it. Replace fleet refuses with "electrify it first"
  while a train of the line runs on plain track, or when no depot a train reaches is wired. Both refusals were
  measured on the save copies, and the same command went through once the track and depots were wired.

## Later

- Diesel against electric gets a meaning of its own only if company fuel and grid charging (TODO.md) price the two
  energy chains apart. The Gravita and the Lint would carry that.
- The user finds the units "ridiculously expensive". Their prices follow real orders
  ([vehicle-set-figures-and-money.md](vehicle-set-figures-and-money.md)), so that is a question about the rail money
  level, to judge in play.
