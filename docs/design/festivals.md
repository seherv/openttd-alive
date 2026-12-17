# Town festivals

Current rules: [Town life](../systems/town-life.md). This page records how they were decided. Agreed to change, not built:
evenings until about 05:00, and New Year's Eve ([festival-nights.md](festival-nights.md)).

Agreed 2026-11-01 (user): every town holds one. An accepted idea from
[town-needs-vehicle-wear-and-fuel.md](town-needs-vehicle-wear-and-fuel.md) ("festivals as seasonal attraction
spikes"). The pull works as in [tourism-and-long-trips-step-a-stage-4.md](tourism-and-long-trips-step-a-stage-4.md).

## Decided

- Every town holds one festival a year, 3 peep days long, from its own fixed calendar date picked from the town index:
  3 in 4 between June and September, the rest spread over the year (defaults). Nothing new is saved for the date.
- While it runs the town pulls visitors as a sight in the tour tables: strength 1,000 plus half its residents, and a
  reach of 2 hours at 1,000 residents that grows with the square root of its residents, as the city pull (defaults).
  Visitors come on day trips and stays as to any sight, and the town's beds limit the stays.
- On festival evenings, 19:00 to 23:00, residents' strolls and visitors head for the town centre, and walkers stand in
  crowds round it (client drawing, the walkers' still places on [walkers.md](walkers.md)).
- People news 2 peep days ahead names the town and its dates, for towns that rate the local company, as other People
  news. The town window shows the next festival's dates.

## Built

- Built in jgrpp 45ed53f617, `peep_festival.cpp`. Dates come from a hash of the town index, so nothing is saved; a
  festival starts on the first peep day whose calendar date reaches the town's date. Strolls from 15:00 on move to
  19:00 to 21:30 on a festival day and head for the centre, and guests staying in the town wake at 19:00 to 21:00 and
  walk there from their beds. Other riders are held at a centre only as day-trippers, below, within their time home. The
  crowd stays until 23:00 less up to 40 minutes.
- Crowd shot, Sahill City (2,434 residents) at 22:00 on its second festival day, 338 peeps at the centre.
- Standing save, 6 months at day length 28: in June, 47 towns held festivals and 12,700 strolls and guests reached a
  centre. Trips set off to the festival towns at 2.8 a day on their festival days against 1.9 on their other days, and
  5.6 against 3.1 in May. From January to April only small towns held one, and no trips reached them on either kind of
  day. Sahill City, forced with `peeps_festival`, held 55 and 74 visitors on its festival days against 31 to 48 on
  normal days.
- Peep tick, back to back against ff27e09342 over two rounds of 4 months: 39.0 and 39.8 us a tick before, 40.7 and
  39.8 after, within run-to-run noise.
- Beyond this page: the town window shows the next festival under the power rows. A link graph table keeps its
  festival pull until the graph's next join, which can be days on a map with many graphs.
- Day-trippers, jgrpp b10279d551: on a festival day a day-tripper's visit lasts until the evening when its way home
  allows it. It walks to the centre at 19:00 to 21:00 and stays until 23:00 less the jitter, or until it must leave to
  be home by midnight (20:00 after a night shift) with 60 minutes to spare (defaults).
- It joins only with at least 60 minutes in the crowd. A stop on the centre tile puts it straight into the crowd.
- Shot: [day_trippers_evening.png](../../art/festival/day_trippers_evening.png), Gredston at about 20:30.
- Way home, jgrpp e9436a5e6d: a walk home from the centre, else a walk back to the stop it got off at (`board_at`, set on
  delivery) and the ride home boarding there, else the same from the nearest stop by walk within 10 tiles with one.
  The leave time covers that walk at 74 ticks a tile, the ride and the 60 minutes.
- The walk to the stop is a place walk, so it shows as a walker where no stop's zone reaches the centre. Leaving
  takes the crowd's 40-minute jitter off the time it must leave by too, so day-trippers on one way home leave apart.
- Gredston (town 59, 2,819 residents), standing save at day length 1, festival forced: 31 day-trippers saw it. Before,
  6 had a way home that fit, 4 joined and rode from the stop whose zone reaches the centre. After, 31 held on, 29
  joined (crowd 111 at 20:02) and all 29 walked to a stop and rode: 25 to the one they came by, 4 to the nearest.
- On that save rides home from Gredston lose waiting peeps to station rating truncation before and after. Over the
  next 15 hours 22 of the 29 got home and none was stranded, against 0 of 4 home and 4 stranded before (traced
  without the jitter).
- Shot: [day_trippers_to_stop.png](../../art/festival/day_trippers_to_stop.png), Gredston at 20:58, day-trippers
  walking from the crowd at the fountain to the Gredston and Gredston South stops.
- Built in jgrpp 00fb75bb2c: no town holds a festival while a year has fewer than 12 peep days
  (`FESTIVAL_MIN_YEAR_DAYS`), below day length about 19, since a peep day then covers so much of the calendar that most
  towns would always be holding theirs.
