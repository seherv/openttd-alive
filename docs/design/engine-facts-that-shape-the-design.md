# Engine facts that shape the design

- Passengers have no final destination. Cargodist picks the next hop at each station from flow shares keyed by origin
  station (FlowStat::GetVia), so a peep can end up at a station it did not want. The ledger assigns destinations itself
  and tolerates mismatches: a peep delivered to the wrong station walks or rides on.
- Loss paths (rating truncation, crashes, station removal, refit) only expose a count per first_station.
- Original house "population" mixes residents and workers (office blocks carry 187). Houses get split into homes and workplaces by HouseID table; NewGRF houses need a rule.
- A game day is 74 ticks. A 160 km/h train needs ~26 ticks per tile (advance 120 per tick, 3072 per tile). Even one clock minute per tick makes a 20-tile commute over 8 hours, hence the separate peep clock.
- TimerManager walks every timer each tick, so peeps need their own timer wheel keyed on _scaled_tick_counter.
- Peep code uses its own deterministic RNG, so worker-thread planning never touches Random().
- Big saves slow multiplayer joins: the server stalls while saving and the client replays catch-up ticks, bounded by network.max_join_time.
