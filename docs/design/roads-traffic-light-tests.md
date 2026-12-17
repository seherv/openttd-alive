# Roads and town streets: traffic light presses, timings, tests and costs

The presses, timings, test runs, costs and open points of the traffic lights, split from
[roads-junction-crosswalks-and-traffic-lights.md](roads-junction-crosswalks-and-traffic-lights.md), where the Built
bullet they continue starts. Hold lines, room between lights and stop room are in
[roads-traffic-light-lines.md](roads-traffic-light-lines.md).

    - Presses: a walk's leg presses each lit tile strictly between its ends, and at its corner, whose road runs across
      the leg, on the leg's own line or on the line either side, there only by the arm facing the leg, since a walker
      heads for the crossing nearest its way. Each light keeps a ring of 128 buckets of 8 ticks, 1,024 ticks or 46 tiles
      of walking ahead, as two 64-bit words, so pending presses take fixed memory and a press farther out is dropped.
      With no lights a walk costs one empty check, and with lights a binary search over the lit tiles sorted by row and
      by column, with no allocation. Clear waits at most 300 ticks for the tile to empty, then gives up and keeps the
      press for the next try.
    - Timings: amber 24 ticks, keep 60, walk turn 150, walk gap 160 (user: "2 and every 5 s makes sense for now"),
      maximum green 160. The gap counts from a walk turn's end, so vehicles get 160 ticks between walk turns, and a
      hold's turn neither ends in one nor counts its time. Over 6 months of `tools/roadlights/` against the
      unlit run, with test presses every 200 to 400 ticks at 7 junctions: a pressed cross took 50 to 100 ticks longer a trip in the median, a stop beside a lit junction made 148
      trips against 212, a stop 2 tiles past it 85 against 100, a full bay stop facing it 79 against 100, and the
      hillside T and the zebra up a slope cost nothing. The longest wait at a stop line with room was 329 ticks, at the
      full bay. No vehicle stood inside a lit tile or was inside during a walk turn, no backstop, no Clear giveup, every
      press was served within 238 ticks, and walk turns came at least 160 ticks apart.
    - Tested with `tools/roadlights/` over 6 months: a lit X and T, a straight road as a zebra, a stop beside the
      junction with a queue, a stop 2 tiles past it, a full bay stop facing it, unlit side streets 1 and 2 tiles out, a
      tram across buses, a stream of 8 buses against one, lights toggled each month with vehicles inside, a stem removed
      so the junction becomes a zebra, a lit road cut to a dead end, buses turning at a stop beside the junction, a
      hillside T, a zebra up a slope and a zebra 2 tiles past a T with 6 buses tailing close through both (the T refused
      eastbound buses 279 times in 105 entries while it counted the green zebra as a stop line, 0 since, with the same
      median trip as unlit; with presses every 230 ticks at the zebra and buses turning into the stem, no vehicle stood
      inside either light, and the mean trip took 596 ticks against 613 before), with the 4 towns' junctions and zebras
      pressed by their walkers. A dedicated server and a joining client stayed identical for 6 months on the standing
      save with every junction of its 5 biggest towns lit, zebras 2 tiles out on their straight arms and real presses. A
      v34 save with lights loaded with its lit crossing as a zebra. The standing sync, play and bench tests passed, and
      the bench's peep cost with no lights stayed 13.7 us a tick.
    - Cost, on the standing save with the 5 biggest towns' 267 junctions and 132 zebras lit (6 months at day length 28):
      the light step took 15.8 us a tick when it stepped every light, 40 ns a light. It now steps only the lights awake,
      8.5 of 399 a tick: a light sleeps at rest, in the walk gap, amber and walk turn with nothing inside or waiting,
      woken by a press, a vehicle or the bucket its phase ends in, and a light at rest costs only a check of its tile
      and neighbours every 64 ticks. The step takes 1.5 us a tick, of it 0.4 us the 64-tick check. Walks
      take 110 ns each, 2.7 us a tick, so the lights together cost about 2% of that save's tick, down
      from 8%. A build that never sleeps played the same 6 months with every light's state identical. A peep day held
      about 31,400 presses, 15,500 walks that pressed and 14,100 walk turns, 35 a light. The AIs' road vehicles there
      backed up from busy stops beside lit junctions: 971 backstops against 923 unlit, and vehicles parked inside 3 of
      the junctions for 68,900 ticks, which crossing traffic now drives through.
    - Checked in game at normal, 2x and 4x zoom: a cross at rest and in a walk turn with buses waiting, zebras on both axes with their signs, the hillside T's posts and the zebra on the slope.
    - Open for the user: no light beside another lit tile or a level crossing; only the builder takes lights off; a
      light costs one signal price a tile; the walk gap read from end to start; Clear giving up after 300 ticks; a walk
      pressing tiles one line either side of its way; presses past 46 tiles of walking dropped; a lit junction past a
      zebra counting as a stop line even while green, so vehicles tailing from a zebra toward a junction 2 tiles on wait
      at the zebra (279 refusals in 106 entries in the tailing test), since letting them through needs a guess that no
      crossing vehicle reaches the junction first; a parked vehicle inside letting crossing traffic through; one sign
      sprite per axis on both kerbs; the zebra's eighth of a tile in YAPF.
