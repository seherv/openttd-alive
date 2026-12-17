# Jobs found online: hire when a stop is served

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

Status: built (user agreed 2026-11-14), A same day with the live window and output.

## Raised (user, 2026-11-14)

"In the same spirit of buses waking up industries by simply having an order to go there, can we also make people get
jobs online? Any industry that has a served station (or is within walking range) is already known to the peep as a
prospective workplace. Right now it feels like I have to wait for buses to start going to industries to even get
workers and that lag is annoying."

## What the code does today

- Peeps already find industry jobs without a visit. `FindNetworkJob` (peep_trip.cpp) takes a job where the link graph
  joins a stop near home to a stop near the industry, and `FindWalkingWorkplace` takes one within a walk. Since the
  announce build ([service-start-lag.md](service-start-lag.md), in the play build f5814e0f9d), a line's links exist
  when its vehicles start, and the reach groups relabel within 32 ticks. No bus has to drive there first.
- The lags left, for a bus line started Monday 10:00 to a mine with 40 open jobs:
  - Job seekers look once a day, when they plan it at 05:00 to 07:00 (`TakeJob` in `Depart`). They are hired Tuesday
    morning and ride in by 09:00.
  - Day workers with a house, store or company job look 1 workday in 10 (`INDUSTRY_SWITCH_DAYS`).
  - The window's "Workers: N of M" row counts yesterday's turnout plus contractors (`DrawWorkers`), and its open row
    says "40 open, too few workers in reach" all Tuesday, though 40 are at work.
  - Output follows yesterday's turnout too (`UpdateCrews`), so the mine makes more only from Wednesday's first hourly
    run.
  - About 38 peep hours from start to a full row and full output, about 30 minutes at 1x.
- On the standing save 71k of 125k job seekers have no job, so seekers fill most openings. The morning-only look and
  the midnight turnout are the lag, not the 1-in-10 switch.

## Directions

Hire timing, when a line starts:

- A, same day (my pick). The new link hires at once. A hired peep at home before 13:00 rides in now and works a full
  shift, as a late commuter does ([service-start-lag.md](service-start-lag.md) Same-day riders). Others start the
  next morning.
- B, hired now, start tomorrow. The new link hires at once, and everyone starts at the next morning commute. No peep's
  day is moved.
- C, next morning look. Hiring stays as today.

Window and output:

- Live (my pick). The Workers row and the crew's output take today's shifts once they pass yesterday's turnout, so each
  arrival raises the row and the next hourly run (`CountShift` updates the output). A smaller crew today still drops
  them only at midnight.
- Midnight, as today.

## Defaults (unless the user objects)

- Served means the passenger network joins a stop near the industry to a stop near the peep's home, as today. A
  freight-only stop, or a line no stop near the home links to, hires nobody, since a peep who cannot ride skips the day
  and quits after 5.
- The hire pass fills openings with job seekers first, then day workers with a house, store or company job, the
  industry-first rule, nearest homes first. A peep that quit an industry job (`checks_rides`) still needs a planned ride
  both ways.
- It runs when a new link or a new industry brings an industry with openings into a home's reach. Openings that appear
  later, from a rate rise or more deliveries, fill at the next morning look, since a pass at every midnight would rescan
  every reachable industry.
- The open row counts hired workers who have not come in yet apart: "12 hired, not started yet".

## Built

- Two triggers, both in `StepCommutePass` (peep_plan.cpp). A new passenger link hires along its reach groups within 32
  ticks (`HireNearNewLinks`). A new industry is queued by `OnPeepIndustryBuilt` and hired at the next link check, once
  its build's walk zones are fresh (`HireForNewIndustries`). The queue is saved (v71). Since one network can join most
  towns, a new industry gathers the homes of its network's nearest stops first, up to 4096 homes, and the far end takes
  what is left at its morning looks.
- `HireFromHomes` (peep_trip.cpp) walks homes nearest first, job seekers first, then day workers with a house, store
  or company job. A hired peep at home on a workday before 13:00 sets off within 30 minutes and looks hourly for a ride
  until 13:00 (the Retry purpose). The others start at the next morning commute.
- The crew counts yesterday's turnout plus today's first shifts of new workers, or today's shifts once they pass that
  (`PeepCrewToday`), so each new arrival raises the Workers row and the output at once. A hired peep keeps a `starting`
  flag until its first shift (v71), and the open row reads "3 open, no passenger stop here, 6 hired, not started yet".
- Measured on the standing save, a plane line from the third largest town to industry 174 (2 jobs) started day 1 at
  10:00. Both are hired at 10:02, 1 is in by 15:00 with the output 64 to 160, both by day 2 12:00 at 256. Before, they
  were hired at day 2 00:10 and 09:00, none was in by day 2 12:00, and the output stayed 64. The second hire's ride
  needed the plan to route the new line first, so it gave up at 13:00 and came the next morning.
- 20 bakeries founded at 10:00 hire 235 peeps within 2 minutes, 216 of them the same day, all by walk. Bakery 334
  fills 25 of 25 at 10:02, 13 are in by 10:30 and all 25 by 12:00 at full output. The hire tick stays under the
  save's 1.9 ms peak tick.
- 20 plastics plants founded the same way hire 373, 330 of them the same day. On day 2 plant 2084 counts 50 of its 50
  held, 46 from the day before and 4 first shifts, and a save at 10:30 loads back with its 36 hired, not started yet.
