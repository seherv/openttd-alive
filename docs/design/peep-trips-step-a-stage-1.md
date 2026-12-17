# Peep trips, step A stage 1 (2026-10-02)

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

- Peeps make the town passengers, and houses stop making them. Homes and jobs come from houses, see Peeps from houses.
- A peep with a job sets off in a 6:00 to 9:00 window, and nobody sets off twice in one morning. A job within 8 tiles is
  walked. Otherwise the peep needs a ride there and a ride back, or it skips the day and loses happiness. A ride is the
  station nearest the start whose own planned routes reach an accepting station near the end, the one nearest the end.
  The shift lasts 8 hours, then the peep comes home the same way.
- Boarding adds one passenger at the station on one of its own routes, tagged with the trip key (boarding station,
  alighting station). The key never changes, because cargo routing rewrites a packet's destination when it sends cargo
  back to its first station. The ledger lists riding peeps per key, oldest first. Packets carry counts, not names, so
  deliveries and losses take peeps from the front, which mostly matches who rode since loading also takes the oldest
  first.
- Let off at the planned stop, a peep walks to its target. Let off elsewhere, or left waiting at a station with no route
  on, it walks if the target is close, rides on if it can, else heads home: on foot when close, by a ride, else stranded
  there. Peeps never wait at a station for the next plan, a sweep picks them up from every station once per 256 ticks.
- Removed cargo drops its peeps where and why the removal happens: gave up waiting (low rating), station removed,
  vehicle sold, refitted or shrunk. Those peeps head home from that place. Peeps in a crash go straight home, less
  happy. A vehicle stopped in a depot lets its peeps off there, and a trip past 3 peep days ends wherever the vehicle
  is, since only a vehicle that never lets peeps off (a loop through a no-unloading stop) keeps them that long. A route
  that breaks lets peeps off where they are, instead of carrying them back to where they boarded.
- A stranded peep looks for a ride home once a peep day and walks home after 3 days. The last company that carried a peep is recorded for the stranding penalty of stage 5.
- Demand: each commute pair both ways, as trips over the span the graph's supply covers, so it compares with link capacity. The configured demand is skipped for passengers. Demand from station supply would deadlock, since a peep only boards where a planned route already exists.
- Peeps only use stations that accept passengers to get off, since vehicles only deliver there.
- Town passenger figures count trips that wanted a ride as made and boardings as transported, so the town window shows the unmet demand.
- Measured on the 20-year 4-AI save at day length 24, 400k peeps on 632k residents, spike jobs, 9 months (about 28 peep
  days): of 368k employed, 290k walk, about 70k skip every day for lack of a station near home or job, about 4.5k for
  lack of a planned ride (no link path), and about 3.2k ride. Boardings rose to 0.29 per tick in the last month and are
  still rising, since peeps spawned into a running game queue behind 240k vanilla passengers already waiting. The riders
  allow about 0.41 per tick. Vanilla on the same save delivers 3.2 per tick to stations, so peep commuters alone make
  about a tenth.
- About 0.9% of boardings gave up waiting at a low-rated station. A forced break (station with 146 waiting removed,
  vehicles deleted and crashed) stranded 85 peeps, all walked home after 3 days. The ledger matched the tagged cargo
  exactly every month, through a save and reload and the breaks. A dedicated server and a joining client stayed in sync
  with identical peep state.
- Cost: 17.8 us per tick average and 129 us peak at 400k peeps, 120 us average and 850 us peak at 4M (the morning departure peak, about 3% of a tick). Peep records are 40 bytes, 153 MB at 4M.
