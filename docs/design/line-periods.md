# Line periods: blueprint of the data and the rules (2026-12-17, built)

What was agreed: [timetable-periods.md](timetable-periods.md). The window that shows it:
[line-period-window.md](../ui/line-period-window.md). How lines work today: [lines-timetable.md](../lines-timetable.md),
[lines-departures.md](../lines-departures.md). Buses bought during the day and the gaps they fill are an item of their
own ([passenger-waits.md](passenger-waits.md)), built on the generator of this page.

## In short

- A passenger line has three plans, one a day kind: Weekdays, Weekend, Festival. A plan has its own hours, three
  periods with a frequency each, and a period for every hour of the clock.
- The line counts each rider as they get on, in the hour they wanted to leave. After each day the game draws that day
  kind's hours and frequencies again from them. What the player set stays.
- One function makes the departures from a plan, the same for every line and every choice.
- A freight line has one plan for every day, with one frequency.

## Blueprint

### Cases

The day:

| # | Case | What happens |
|---|---|---|
| 1 | Friday to Saturday | Saturday runs the weekend plan from that plan's own opening |
| 2 | Friday closes 05:00, Saturday opens 04:00 | Friday ends at 04:00. The runs past it are cut, and as many last runs at the other end, so each end keeps its vehicles |
| 3 | Friday closes 00:00, Saturday opens 09:00 | no runs between. Vehicles wait in the depot as on any night |
| 4 | Round the clock, 05:00 to 05:00, the next day too | the new day's plan takes over at 05:00 with no hole |
| 5 | Round the clock, the next day opens at 09:00 | closed from 05:00 to 09:00, as a night |
| 6 | A day kind without a run, such as typed times left empty for the weekend | closed until the next day that has one. A vehicle takes that day's first run, up to the 7 days known |
| 7 | 05:03 on a round-the-clock line, a bus still loads for 04:50 | that run is yesterday's, still on record as it was, so the bus leaves on it |
| 8 | The opening is moved to a time already past today, today not yet begun | the day begins at once, its past departures count as missed by nobody |
| 9 | The opening is moved while the day runs | today keeps its own opening and runs, up to where tomorrow now begins. Moved back, the runs past it are there again |
| 10 | A town of the line has its festival | the Festival plan runs on those days, before weekend or weekday is asked |
| 11 | Two towns of the line, festivals on other dates | the Festival plan on the days of both |
| 12 | A stop is added in a town whose festival is today | today runs on as it began |
| 13 | A stop is added in a town whose festival is tomorrow | tomorrow turns to the Festival plan. Vehicles that held a run of tomorrow take one of the new plan |
| 14 | Freight line | every day is the same kind, with one plan |
| 15 | A line changes from freight to people or back with its first vehicle | the kind is asked again at the next day. The other plans were there all along |

Periods and departures:

| # | Case | What the generator gives |
|---|---|---|
| 16 | Low 60, peak from 06:00 every 10, the last run before at 05:30 | 05:30, 06:00, 06:10. A busier period starts right at its hour |
| 17 | Peak every 10 until 09:00, then 30 | 08:50, 09:20. The gap that crosses the hour is the new period's |
| 18 | Opening 05:30 | the first run at 05:30, hour 05 counts from there |
| 19 | Closing 00:00 | a run at 00:00 when one falls on it |
| 20 | There and back | the far end runs the same list moved by one shift for the whole day, plus a first run at the opening where that takes no vehicle more |
| 21 | One vehicle there and back, an hour each way, all "max" | 05:00 here, 06:00 at the far end, then every 2 hours |
| 22 | Three vehicles on that line | every 40 minutes, the far end's first run at 05:20 |
| 23 | One end has a run more than the other, such as 00:00 here with the far end's 00:30 past the closing | the last run of the longer list is dropped, so each end keeps its vehicles |
| 24 | Loop | one list. Loop both ways: each way its own list, on its own vehicles |
| 25 | One period "max", the others set | the shortest interval in whole minutes for which the line has enough vehicles |
| 26 | The frequencies set already need every vehicle | the max hours run every round trip over the fleet, and needs N goes over the line's count |
| 27 | One vehicle, a round trip of 4 hours, off-peak every 30 | every 30 minutes as asked, most of them orange, needs 8 |
| 28 | Round trip longer than a day, or a leg longer than the hours open | counts as the vehicles under way at the opening, so needs N is right. Each end has its own vehicle then |
| 29 | No vehicles, or a leg never measured | the estimate from the distance, as today. Fleet 0 counts as 1 for "max" |
| 30 | A leg grew by 3 minutes in a jam | the list is made again for tomorrow. A leg shorter by up to 2 minutes changes nothing |
| 31 | Typed departures | the typed lists, the hours cut what is outside them |
| 32 | Frequency longer than the hours open | the first run alone |
| 33 | Friday's 05:00 has no bus, Saturday's has | Friday's alone is orange, and riders still plan on Saturday's |
| 33a | Round trip of 30 hours and one bus a run every other day | the run shows as taken, since a bus leaves on it on some days. It is orange when none ever does |
| 34 | The player opens the Festival plan until 05:00, past the hours the line has drivers for | those runs are orange, "no drivers at that hour", until the festival item gives them drivers |

Riders and the game's own drawing:

| # | Case | What happens |
|---|---|---|
| 35 | New line, no day on record | weekdays peak 06 to 09 and 16 to 19, off-peak between and to 21, the rest low. Weekend off-peak 10 to 21, the rest low. Festival as weekdays with peak 19 to 23. Peak max, off-peak and low 60 |
| 36 | First full day done | the day's counts are the record. Later days move it half way |
| 37 | The line's first day began at noon | hours before the line had a vehicle count as not seen, and keep their old drawing |
| 38 | Someone comes at 07:50 and gets on the 08:00 | they count at 08, the first run they could take |
| 39 | Someone comes at 07:50 and waits an hour and a half for a bus with room | they count once, as they get on, at 08, the hour of the first run after they came |
| 40 | Someone comes at 07:10 and the next run is at 09:00 | they count at 07, when they came, since that run is over 15 minutes off |
| 41 | Someone loses their seat to the bus's limit for good, or gives up at the stop | not counted. The full runs of that hour ask for 43% more seats the next day |
| 42 | Someone gets on at 08:45, 40 minutes down the line | they count by the run they are on, as if they had waited at its first stop: the 08:00 |
| 43 | Someone comes before the opening | they count in the hour of the day's first run |
| 44 | A festival run leaves at 04:40, people get on at 05:30 down the line | they count at 04 in the festival, not in the next day |
| 45 | Two lines ride from this stop to the next one, or someone with no plan of routes takes any vehicle | they count on the line they got on |
| 46 | Someone changes lines, or gets off a bus that left its first stop with them | they count again on the next vehicle, since they take a seat there too |
| 46a | Someone has a seat held on a bus that leaves without them | they count on that run, and not again on the bus they get on |
| 47 | Every hour needs the same | one period, off-peak, all day |
| 48 | Two levels are enough | peak and off-peak. Low traffic shows the off-peak frequency |
| 49 | More than the line can carry | "max" for the peak, then for the off-peak. Needs N counts the vehicles the wanted frequencies take |
| 50 | One quiet hour between two peak hours | it joins them |
| 51 | A day with 10% fewer riders | nothing changes |
| 52 | The player set 07 to 09 as peak, and nothing else | those hours stay, the rest is drawn round them |
| 53 | The player set off-peak to 20 | off-peak stays 20, the hours and the other two go on by riders |
| 54 | Everything set by hand | the game changes nothing |
| 54a | Peak set to 90 and low traffic to 60, off-peak free | off-peak and the hours go on by riders, though the two set ones are the wrong way round |
| 54b | Only hour 00 is "max" and the line runs 05:30 to 00:10 | its ten minutes of open time count as any other hour's |
| 55 | The line had no vehicle that day, or no run | the day is not counted |
| 56 | Riders after a festival | they go to the Festival record alone, so the next Monday is not drawn from them |

Old saves and other ways in:

| # | Case | What happens |
|---|---|---|
| 57 | Save with "as often as possible" | all three plans by riders, its hours in each |
| 58 | Save with "every 20 minutes" | all three frequencies 20, set by hand, in each plan |
| 59 | Save with typed times | the same typed times in each plan |
| 60 | A script sets a mode or the hours | all three plans at once. Reading gives the weekday plan |
| 61 | Workers of a 06:00 shift, seven days a week, miss it on weekdays and at the weekend | one problem row a plan that lacks the run. Its button changes that plan |

A queue at the end stop:

| # | Case | What happens |
|---|---|---|
| 62 | A bus waits 50 minutes at its end stop, others of any line are stuck behind it, the depot is 13 minutes away | its riders get off, it waits in the depot and comes back for the same departure |
| 63 | The same with 25 minutes left, and the one behind is on its line with no departure yet | the one behind takes that departure and the riders, the first takes the next it can be back for |
| 64 | The same with 25 minutes left, and the one behind is on another line | it stays, for half an hour at most |
| 65 | Under 10 minutes left, no depot in reach, mail aboard, a freight line, or riders its order keeps aboard at that stop | it stays |
| 66 | Both bays of a stop hold waiting buses and a third waits for a bay | the one with the later departure leaves |
| 67 | Only private cars are stuck behind it | it stays |
| 68 | Riders who got on, or had a seat held, and were put off so | they count once, on the bus that leaves with them |

Left out: hours per way of a loop both ways, trains and ships stuck behind a waiting one, and a fourth kind for school holidays, since peeps have none.

### Parts

1. **Plan** (`LinePlan`, saved): the hours, the choice between riders and typed times, periods, frequencies, what is set
   by hand, the typed lists, the runs made from them, and the legs and fleet they were made for. A run is a minute after
   the opening and whether a vehicle takes it.
2. **Day** (`Line::today` and `Line::yesterday`, saved): a day's number, kind, opening and runs, copied when it began,
   and whether its count is closed. Only the mark whether a vehicle takes a run changes later. Nothing is cut in it.
3. **Calendar** (`LineDayKind`, `LineDayStart`, `LineDayOf`, `TimetableOfDay`): which plan a day runs and when it begins.
   It keeps the kinds of the 7 days ahead, saved. `TimetableOfDay` gives a day's runs up to the start of the next one,
   as many at each end, so a later start of tomorrow gives today its runs back.
4. **Generator** (`src/peeps/peep_line_plan.cpp`, `MakeDepartures`): a plan, legs, fleet in. Runs, the interval of
   "max" and the vehicles needed out. Reads no game state.
5. **Counter** (`src/peeps/peep_line_riders.cpp`): riders by hour of the running day and of the one before until that
   closes, and the averages a day kind. One call counts, `OnPeepCargoPickedUp`, which already has the vehicle and each
   rider's wait from the stop's queue. Someone given back counts again, unless their queue stamp says a run already has
   them (row 46a). Someone who gets on the next day's first run before that day begins goes to `Line::early`, which the
   turn of the day moves into it.
6. **Drawing** (`DrawPeriods`, in the generator's file): riders an hour in runs and what is set by hand in, periods and
   frequencies out. Reads no game state. `DrawPlan` in the counter's file feeds it from the averages.
7. **Change** (`LinePlansChanged`): the one function after an edit, a drawing, a new leg or fleet, or a day that changed
   its kind. It makes the runs again, marks those no vehicle takes and drops the runs vehicles hold that are gone.
8. **Commands**: one per thing set, each with the day kind.

### The turn of a day

On the very tick `LineDayStart` of the new day comes:

1. `yesterday` becomes today's copy, with its runs up to this tick, and `today` the new day's plan.
2. The kinds move up by one, and the seventh is asked.

Later, in the line's own 256 tick pass: once the new day has run for 12 hours, or 5 hours before the next one begins if
that is sooner, the day before closes its count. The averages take it in, its plan is drawn, `LinePlansChanged` runs, and
the day keeps a mark that it is closed, saved, so a load or a measured leg cannot close it twice.

So a drawing changes only days that have not begun, as an edit does, and never a run somebody is on. No worker has planned
on it yet, since they plan 4 hours ahead at most and the next day of any plan is further off.

### Joins

| Join | Owner | Why both sides agree |
|---|---|---|
| End of a day and start of the next | `LineDayStart(next)` | `TimetableOfDay` ends at that tick each time it is read, so no edit leaves two days' runs side by side |
| Closed or a short gap between runs | Calendar | closed is from a day's last run to the next opening, read from the two days and not from a window's length |
| What ran yesterday, runs now and runs later | `TimetableOfDay(day)` | the two copies for yesterday and today, the plan of its kind with the cut for a day ahead. Holds, boards and riders' planning all read it |
| What runs and what the window shows as tomorrow | plan | the day is a copy of it, taken by one function |
| Runs nobody takes, in the window, on boards, and for riders | the mark on the run | one mark a run in its own plan, so a weekday's never hides a Saturday's |
| A departure's period and the ground behind it | `LinePlan::PeriodAt(minute)` | generator and window ask the same function |
| Time of a leg, in generator, simulation, stop times | `LineLegMinutes` | one whole number of minutes a way. Two sources that round apart would mark runs orange for nothing |
| Needs N and the departures | generator | it counts the vehicles while it lays the runs. The three day simulation stays for typed times and as a check |
| The buses a period shows and needs N | generator | a period's count is the vehicles its frequency takes by itself, at most the plan's. N is the most any of the line's day plans takes, so it can be over all three shown |
| A rider and their line, way and hour | counter | counted once, as they get on. The vehicle names the line and the way, and its run's minute less their wait is when they came. Nothing is guessed from stops or leg times |
| How many of a day's riders sit in the bus at once | counter | the day's fullest loads over the day's boardings. A loop's rider who stays on past its end fills a seat in two runs, so there it goes up to 2 |
| Hour a rider counts in and the runs of the day | counter | an earlier run counts only for someone who came up to 15 minutes before it. With a longer reach the riders of hours with no run went to those with one, and the drawing followed the runs |
| A waiting bus and the queue behind it | `GiveWay` in the line's tick | the road code only reports who is stuck behind whom. The line decides once a minute, and its trip to the depot is the one an idle bus makes, without the rest there |
| Riders who get on at an end stop and the run they count on | `LineVehicle::boarding` | they go to the day's count as the bus leaves on its departure, so those put off or given back before that never counted |
| Hand set and drawn | the hand bits | `DrawPlan` skips a set hour or frequency, a command that hands back clears the bit and draws at once |
| Frequency and the limit on ways round | `FindLineHopHeadways` | the time between two buses, averaged over the riders by the hour they come, so quiet hours do not make the peak look slow |
| Drivers' hours and the plans | `LinePeepHours` | weekdays and weekend joined. A festival is left out until its own item, else every line hires a third shift for 3 days |
| A shift and the plan it misses | `LineShiftMisses` | tried against each plan that has a day the site works, and the problem keeps the day kind |
| Server and a client that joins | saved legs and fleet in the plan | a list is made again only when they differ from now, so a joining client never makes one the server did not |
| Records of past days and a tab | `LineTaken` day number | the board asks for the last day of its kind, kept until a newer one is complete |

### The generator

- First run at the opening. The next one is the first minute that is at least its own period's frequency after the last.
- The far end runs that list moved by a shift of 0 up to the longest frequency. All shifts are tried, each with and
  without a first run at the opening. The fewest vehicles win, then the one with that first run, then a shift on whole 5
  minutes, then the shortest.
- Vehicles needed: at each end the largest number of runs left minus vehicles back by then, plus those still under way
  at the opening, on a day that repeats.
- "Max" tries intervals upward from the round trip over the fleet until the vehicles suffice, at the latest the round
  trip itself, which one vehicle runs. From 10 minutes on it takes whole 5 minutes unless that leaves a vehicle over.
- Under 5 minutes is never offered, as today.

### The drawing

- Need of an hour: riders by way, the larger way, times the share aboard at the fullest point, over 70% of the line's
  average seats. Out of it the longest of 5, 6, 10, 12, 15, 20, 30 and 60 minutes that carries them.
- Three frequencies from that list are tried in all ways. Each free hour takes the longest that carries it. The one with
  the fewest people left over wins, then the fewest runs, then the fewest periods.
- An hour alone under two busier ones that share a period joins them.
- Two drawings as good as each other take the one with more off-peak hours, then the one with more peak hours.
- Frequencies that do not fit the fleet become "max" from the shortest on. The plan keeps the wanted ones for needs N.
  A quieter period never runs more often than a busier one can, so it becomes "max" too.
- A period no rider asks for keeps its frequency while hours not seen yet use it. Else it shows the off-peak one.
- A new drawing replaces the old one only when an hour would be over 15% too full, or the day has 15% fewer runs. Both are
  asked of the frequencies wanted, not of those the fleet allows, else a line short of buses is drawn again every day.

### Data

| Part | States | Values | Source |
|---|---|---|---|
| Hour's period | 3, by hand or not | `LinePeriod` and a bit | command or drawing |
| Frequency | max, 5 to 1440 minutes, by hand or not | minutes, 0 for max, and a bit | command or drawing |
| Frequency fitted to the fleet | max, 5 to 60, per period | `LinePlan::fitted`, minutes | the wanted one with what the fleet allows, for the runs. Needs N reads the wanted one |
| Choice | riders, typed | flag | command |
| Runs | up to 288 an end, each taken, no vehicle or no drivers | minute after the opening and 3 marks | generator or typed, marked by the three day simulation |
| Made for | legs of 2 ways, fleet of 2 ways | minutes, counts | generator's input |
| Day | today and yesterday | number, `LineDays`, opening, runs, count closed or not | copy of a plan |
| Days ahead | 7 kinds | `LineDays` each | calendar, changed only by `LinePlansChanged` |
| Riders by hour | 2 ways x 24, two running days, the early ones and 3 averages with "seen" a bit an hour | 32 bits, averages in tenths | counter |
| Fullest load of the run under way | a vehicle | 16 bits, saved and in the digest | each stop it leaves |
| Share aboard | a day kind and way, 0 to 200% | sums of fullest loads and of boardings | counter, as a run ends |
| Record | which day | day number | `RecordTaken` |

The plan of a freight line uses one period for all hours and one frequency. `Line::next`, `next_from` and `uncovered` go.

### Invariants

| What holds | Check |
|---|---|
| Both ends have the same number of runs, all inside the hours | test command over random plans |
| The generator's count equals the three day simulation for a riders' plan | same command, 10,000 random plans of every shape |
| Two plans back to back miss no run when the night between is two legs long | same command, the fleet the larger one needs, wild plans too |
| Two ordinary plans with a shorter night miss a run in under 1 of 20 pairs | same command. Ordinary is periods of 2 hours or more, openings within 4 hours, legs up to 3 hours |
| "Max" never needs more vehicles than the line has, and one interval less does | same command, fleets from 1 |
| At the first end a gap inside one period equals its frequency, at the far end too but for its first run and the shift at an hour where the period changes | same command |
| The riders of a day by hour sum to the riders of its runs | `peeps_check` as the count closes, against the records of the runs, which another function counts |
| Nothing set by hand changes by itself | 30 days on the San Juan save, plans compared |
| A plan settles: it stops changing after a week, and the riders a day stay within 5% of the same 30 days with every bus out all day | 30 day log of both |
| No later than before for work on the San Juan save, fewer people over an hour at a stop | `late_run` before and after |
| Server and joining client agree | `regress.sh`, plans, kinds, counts and loads in the tick digest |
| Planning costs no tick a player sees | generator timed: an edit under 2 ms, the turns spread by line |

### Skeleton

1. Generator alone with its test command: every row 16 to 32 printed, the random checks run. No line uses it yet.
2. Plans, days, calendar and the turn in the line with save, commands and the old modes turned over. Rows 1 to 15, 29 to
   34 and 57 to 61 by a script on the standing save. The window goes on as it is, on the weekday plan.
3. Counter and drawing. Rows 35 to 56 on the San Juan save, then the 30 days.
4. The window ([line-period-window.md](../ui/line-period-window.md)).

## Decided while planning

- Riders' plans run at least once an hour. A quiet line so runs less than today, when every bus is out all day. An hour
  with one run has at most 70% of a bus of people, and the player sets "max" where that is not enough.
- The count follows the timetable a little, since a worker comes for a run that gets them in on time. An hour with one run
  still counts everyone who wants it. The check against a line with every bus out shows whether riders are lost.
- A plan's change shows its first day: "from tomorrow", or "from Saturday".
- Choosing "as riders need" while it is on clears what was set by hand. Coming back to it from typed times keeps it.
- Two lines on the same stops share people as their runs do today, and each keeps the share it has. Neither takes over.
- Riders are counted as they get on and not as they come to the stop. The other way round needs the line guessed, a share
  for each line that fits, and a record against counting twice, and it broke in both checks of this page.
- Runs cut or orange on the day two plans meet are accepted in a few cases, rather than an extra empty run at night.
