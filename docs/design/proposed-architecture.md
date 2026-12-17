# Proposed architecture (pending agreement)

- Peep store: compact pool, 1:1 with town population, target under 48 bytes per peep.
- Event-driven: a peep costs CPU only when its state changes, through a tick-keyed timer wheel. Estimate ~300 events per tick at 1M peeps.
- Travel rides the existing passenger cargo. Packets carry a destination station (see Exact destinations). A ledger
  keyed by origin and destination station holds peeps while they are in the network, so delivery matches exactly. Cargo
  loss removes peeps from that pool. Built in step A stage 1 (see Peep trips).
- Cargodist passenger demand comes from the peep origin-destination matrix instead of station acceptance. Step B blended commutes into the configured demand, step A stage 1 replaced it with commutes alone (see Peep trips).
- Planning (job matching, trip choice) runs on a worker thread joined at a fixed tick, like link graph jobs.
- Peep clock: its own clock on the scaled tick counter, apart from the calendar and from JGR's minutes clock
  (game_time.ticks_per_minute), which timetables and departure boards follow when time_in_minutes is on. A 160 km/h
  train needs ~26 ticks per tile, so ~11 ticks per peep minute keeps a 20-tile commute under an hour. A peep day is then
  ~16k ticks, ~7 real minutes at normal speed (27 ms per tick). The calendar keeps its own pace for the economy and
  seasons. Day length 28 (above): calendar month ~28 min, year ~5.7 h.
- Save data through new XSLFI_ feature entries. Peep state feeds UpdateStateChecksum.
