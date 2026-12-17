# Hotels

Current rules: [Town needs](../systems/town-needs.md). This page records how they were decided.

Raised (user, 2026-11-16): "we have no hotels yet, it's a good time to build them", while agreeing that a town's
character ([town-character.md](town-character.md)) shapes it at generation.

## Facts (2026-11-16)

- Built already ([tourism-and-long-trips-step-a-stage-4.md](tourism-and-long-trips-step-a-stage-4.md)): beds, staff
  and demand. A third of a hotel's people are staff and the rest beds. A town past 2,000 residents that turns trips
  away builds the house set's hotel, in its inner zones only.
- Missing: hotel tiles of our own, and hotels in towns under 2,000, where most turned-away trips go.

## Decided (user, 2026-11-16: "those hotels work")

Three tiles in the house set with the hotel role, art from Gemini:
- a guesthouse, 1x1, about 12 beds, for any town from 300 residents that turns trips away;
- a town hotel, 1x2, about 90 beds, as the vanilla one, past 2,000 residents;
- a resort hotel, 2x2, about 250 beds, only in a resort's hotel zone.

A resort gets a hotel zone at generation and as it grows: a promenade along the shore, or a street up the slope in
the mountains. Other characters keep hotels in the centre.

## Build order

- Art and house set tiles for all three.
- The guesthouse rule for towns from 300 residents, in the engine.
- The resort hotel zone, with the character build.

## Built (2026-11-16)

- House set `src/hotels.pnml`, art from one Gemini picture in `art/quarters/tiles/hotels/` (docs/sets-economy.md):
  - Guesthouse, id 56, 1x1: a white and timber Gasthof with geranium balconies, 18 people, 12 beds and 6 staff, every
    town zone.
  - Hotel, ids 57-58, 1x2: an ochre five storey hotel from about 1900 under a slate mansard, the vanilla hotel's 140
    people, 93 beds and 47 staff, every zone but the town edge (Further out, below).
  - Resort Hotel, ids 59-62, 2x2: a cream Belle Epoque hotel of six storeys with balconies and a parasol terrace, 375
    people, 250 beds and 125 staff. Probability 0 and protected, so only a promenade builds it.
- Every seen wall is a front with windows, since growth sets a hotel facing any street. The entrance is on the south
  west wall, badge `peeps_front/sw`.
- A house tile holds at most 255 people, and the engine disables a house type with people on a tile past its north
  one, since some code counts the north tile and some every tile. So the resort's north tile carries the badge
  `peeps_people/375`, which the peeps code reads in place of its population (`HousePeople`). The town's own
  population still counts it as 255.
- Guesthouse rule (`TryBuildTownHouse`): a town from 300 residents (`PEEP_GUESTHOUSE_MIN_TOWN_RESIDENTS`) that turns
  trips away for full beds may build a hotel of one tile, and only a town past 2,000 a bigger one. Size tells a
  guesthouse, not its id, so any set's 1x1 hotel counts.
- Test on the old ai4sets save, full demand and growth of 20 to 30%: towns of 246 and 272 residents built no hotel,
  five of 866 to 1,490 built only guesthouses, and three of 2,848 to 3,638 built guesthouses and 1x2 hotels, ours and
  ITL's.
- A store site over only a hotel's east tile: `PeopleInTheWay` already read the north tile's type, so the site is
  refused as over the north tile. The Hotels station name read the covered tile's type and now reads the north
  tile's, so a station that reaches only the east tile is named Hotels.
- Reviewed 2026-11-16: ids, substitutes, sheet order and tile naming hold. The guesthouse and the town hotel are not
  protected, so renewal can replace one, as with the vanilla hotel.
- Art notes (mine): the guesthouse's geraniums are a few red pixels, and the town hotel and the resort share a grey
  slate roof.

## Further out (2026-11-19)

- Raised (user, 2026-11-19): "might want to evaluate hotels further out too". The town hotel kept to the centre and
  inner suburb, so a big town short of beds added its beds as guesthouses of 12.
- Measured on the standing save, every town's founding size raised, its demand set to 4,000 trips (`peeps_zones
  demand`), grown twice by 20% and played 4 months at day length 76. Letting the town hotel into the outskirts built
  380 of them against 106, 109,744 beds against 96,027 from 5,721 hotels started against 6,439, and towns past 2,000
  still turning trips away fell from 17 to 11.
- The default zone setting gives the outer suburb no radius (`town_cmd.cpp`), so a set that adds only that zone
  changes nothing. The outskirts ring is the one past the inner suburb.
- Decided (user, 2026-11-19): the town hotel stands in every zone but the town edge.

## Resort hotel zone

Built 2026-11-17 (jgrpp `src/peeps/peep_promenade.cpp`). Each number below is a default, to tune by playing.
- The zone is a `TownZoneKind::Promenade` in `_town_zones`, saved in `GRNS` with no new version, since a load before
  it refuses the kind. It is 3 tiles deep: a road row and two rows of 2x2 plots behind it, 12 tiles long under 2,000
  residents and 20 from there, cut down to 4 where the longest has no room.
- A resort from 300 residents gets one when the world is made, and in play at the monthly loop once it has the
  residents, which also gives one to every resort of a save from before promenades. A town that falls under 300 keeps
  its zone and builds nothing there until it is back.
- Place, first that fits: with the sea or its coast within 6 tiles of a house of the town, a road along the sea with
  the hotels inland, at any length before the other shore shape. Along the sea means sea or coast within 2 tiles of the
  road row, toward the sea, along at least half the row, so a straight row fits a ragged shore. The row nearest the sea
  wins, then the one nearest the centre, so no strip is left for houses between road and sea. Else a town street inland
  with the hotels between it and the sea, the sea within the plots or 2 tiles past them along half the row, best just
  past the plots. With no sea in reach, the town street that climbs most from its centre end. Else beside a main road
  past the core, outermost first, else any street there.
- Last resort, only when every place above fails: the same rules reach 12 tiles from a house instead of 6, the spur
  reaches 8 tiles instead of 4, and plain farm fields count as open land that the town clears, never an industry's
  tiles. A road along the sea comes first at any length, then the shortest box, 4 long, in the order above. The debug
  line and the console mark such a zone `far`.
- Seafront: with a road along the sea, the land between the road row and the sea, up to 2 tiles deep over the row's
  length, is a `TownZoneKind::Seafront` zone saved beside it, shrunk until it overlaps no other zone and no house
  still being built, which `peeps_check` would count as a house built there. The town builds
  no house or road there, so the promenade keeps its open view of the water. Companies may still build there. Houses
  standing on it when the zone is laid stay until a company or the player pulls them down, since only hotels replace
  houses. A road with the hotels on the sea side gets no seafront.
- Every land tile lies within 6 tiles of a house of the town outside zones, and no tile is an industry, a station or
  its ring, rail, an object, a bridge end or a bridge above, part of a house reaching past the box, or the old centre
  any town near has or the one it gets at its present size, so a centre laid later at 1,000 residents finds its square
  clear. A shore zone may hold sea, sea rocks and coast off its road row, which is wholly land. That water is never
  built on, terraformed or counted as a plot, a coast tile under trees takes no hotel either, and town roads keep off
  it with the rest of the plot rows. Other zones hold no water. Like the quarter zones, it keeps one tile off every
  other zone, and the spur never crosses one. A place needs room for 2 big hotels, on level land or old houses of the
  town it may pull down, and its road row must join a street, at its row or by a spur from one end inland to a road
  within 4 tiles. The town lays the row's road and the spur. The road row may run over at most 3 tiles of old houses of
  the town, pulled down when the road is laid, since a resort's shore is often built up.
- Across 11 test maps of 1,024 tiles (seeds 1 to 11), 18 of 23 coastal resorts got a road along the sea and 2 more a
  street with the hotels on the sea, against 10 on the shore before this rule. Seed 7 town 14 and seed 10 town 15 are
  built to the water, their open shore lies past 6 tiles of their houses or 7 from a road, and they went beside a main
  road. Seed 2 town 17, 454 residents on a point ringed by oil wells and fields, fit nowhere until the last resort,
  which gives it a road along the sea 10 long, 12 tiles out. So 19 of 23 now lie on the sea, and every resort of 300
  residents or more has a zone. The other zones kept their place.
- On seeds 2, 4, 10 and 11, with 3 big hotels forced and 8 months of growth at 15 % of the houses a month, no house
  went up on a seafront, while the same towns before it built 2 to 4 houses between road and sea. Save and load keep
  the zones.
- A resort that fits nowhere retries each month. The whole search, last resort included, takes about 4 ms against 2
  ms before it (town 22 of the standing save made a resort).
- Town roads keep off the plot rows. Growth on the zone builds hotels only, with the chance `PeepHotelShare` gives as
  the guesthouse rule does: the resort hotel on the 2x2 plot nearest the centre that takes it, else a town hotel or
  guesthouse where no big one fits. Each month the town may build one more the same way, on empty plots while it may
  grow and over its old houses while it may renew once no empty plot takes a big one, so houses go one plot at a time. The resort hotel is never built
  outside a zone.
- Other characters get no zone and keep their hotels in the centre.
- A resort also builds guesthouses and town hotels anywhere in town, as other characters do (user, 2026-11-17).
