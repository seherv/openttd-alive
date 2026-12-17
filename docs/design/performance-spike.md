# Performance spike (done 2026-10-01, commit 0f418bb on branch peeps)

Synthetic peeps on real houses, commute times faked per tile, no cargo routing yet. 1024x1024 map, 575k town residents, Ryzen 9 5950X.

| 1M peeps | Result |
|---|---|
| Tick cost | 26 us average, 0.23 ms peak, budget is 27 ms |
| Events per tick | 214 average, ~1000 peak in the morning rush |
| Memory | 23 MB peeps, 0.1 MB schedule |
| Save | 6.4 MB vs 1.0 MB without peeps |
| Save pause | +15 to 20 ms main-thread dump, compression is threaded |
| Load | +0.15 s |
| Multiplayer join, localhost | ~0.5 s including map transfer |
| Sync | full peep day, ~124 sync checks passed; a client with a perturbed peep checksum was flagged at the first check |

| 4M peeps, 2048x2048 map, 2.57M residents | Result |
|---|---|
| Tick cost | 119 us average, 1.05 ms peak |
| Memory | 92 MB peeps |
| Save | 29.6 MB, slow to send to a joining friend on a home upload |

Cost is linear in peeps, roughly 140 ns per event, dominated by cache misses. Save size is the first real limit: sorting peeps by home and storing work as an offset from home should shrink it.

Stock JGR loads saves from this build and drops the PEEP chunk (XSCF_IGNORABLE_UNKNOWN), verified with an untouched build.

Lessons: departures on whole-minute ticks spiked to 6800 events in one tick, so departures get sub-minute jitter. Per-slot vectors kept their peak capacity (40 MB), so the wheel is an intrusive list. Column-layout saves compressed worse than records.
