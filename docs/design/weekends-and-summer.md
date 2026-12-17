# Weekends and summer holidays

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

Agreed 2026-11-01 (user), replacing the seasons proposal on
[town-needs-stores-and-house-set.md](town-needs-stores-and-house-set.md). Read before changing who goes out on which
day.

## Built

- Built in jgrpp 841dd0f57a. `PeepBusyOn` over `IsPeepWorkday` and `IsPeepSchoolDay` answers "works or studies
  today" for every reader. Status bar: `January 1971 Sun 07:50`.
- Standing save, 9 months at day length 28: a weekday starts 66,000 work trips and a weekend day 14,000 to 15,000, the
  save's industry, store and hotel workers (16,000 of 69,600 employed, so its weekend keeps less of the rush than the
  aged save would). Outings run 128,000 a weekday and 140,000 a weekend day.
- School runs, on the save's 83 kids: 30 in June, none in July or August, 39 in September.
- Holidays: 17,500 workers set off in July and 17,100 in August, together half of those employed. Only 913 and 853 booked a stay,
  since most homes have no stop whose network reaches another town, so the rest went on outings as before, and full
  towns turned away 294 and 419. Nights stayed rose from 2,800 a month to 3,800 and 5,100.
- Peep tick, back to back on the same save over two rounds: 31.4 and 32.6 us a tick before, 33.0 and 30.8 after, within
  run-to-run noise.
- Built in jgrpp 3b35a023e3: a kid's outing walks to a place near home, with no family visit, no outing or tour by
  ride, and the planner counts none for it. Errands still ride to another town's shop. Standing save, 6 months at day
  length 28: kids set off from home on 14 rides to another town before (school runs aside) and none after.
- Built in jgrpp d813aeb331. Shops with homes above (Central European Towns, a new 512 map, 4 months at day length
  28): before, a weekend day started 230 work trips there against 2,300 a weekday, only the owners upstairs. After,
  2,400 a weekend day, 2,150 of them from elsewhere, as on a weekday.
- Built in jgrpp 739cc80d75: only offices and schools close (Decided). Standing save, 3 months at day length 28: a
  weekend day starts 60,000 work trips against 66,000 a weekday, up from 14,000 to 15,000, since 33,000 of its 54,000
  day jobs at houses are at shopping centres, 19,000 at stadiums, cinemas, theatres and churches, and 1,500 at offices.
- Built in jgrpp e5b1a91045: a kid's errand or shopping uses only its own town's stores, and is left for another day
  when none there fits. Standing save, 6 months: kids set off on no rides to another town before or after, and 8 to 16
  errands a month were left undone.
- A kid's clinic visit is the exception (user, 2026-12-03). With no stocked clinic in its town, an adult of its home
  who is in with nothing more planned that day, off rosters and night shifts, rides with it to the nearest clinic in
  any town. The adult takes no medicine and stays as long as a shopper. The visit misses as an adult's does when no
  ride reaches a clinic, and waits for another day when no adult is free.
- Beyond this page: a kid off school plans its day as one without a job. A holiday books its nights at
  setting off, so a stay without a bed may hold nights. The planner averages each peep's outings over the week, counts
  holidays spread over the year, and still counts commutes for a workday. Below day length about 8 most summers hold
  few or no peep days. A wallclock calendar whose summer outlasts 64 peep days either way gives no holidays.

## Why

- Every peep day was a workday, so the morning rush ran every day, and leisure rates were set per 5 workdays
  ([leisure-trips-step-a-stage-2.md](leisure-trips-step-a-stage-2.md)).

## Decided

- The peep clock runs a 7-day week, Monday to Sunday, from the peep day number (`_scaled_tick_counter /
  PEEP_TICKS_PER_DAY`), so nothing new is saved for it. A new game starts on a Monday at 7:00. The status bar clock
  shows the weekday before the time.
- On Saturday and Sunday offices and schools close, and kids have no school. Industry crews, every other store
  (groceries, cafés, restaurants, clinics), places people visit and hotels work every day. Night shifts run every night.
- Weekend closing goes by the workplace, the same for every worker there, never by whether the worker lives in it
  (user, 2026-11-01).
- Offices and schools are told by the original house a building stands for: office blocks, offices, shops and offices,
  the warehouse and the bank close, as do the school and university stores. Churches, cinemas, theatres, shopping
  centres and stadiums stay open. A full workplace that stands for no original counts as an office (default).
- Kids stay local on days off, holidays included: they go out only in their own town (park, shops, walks), with no
  trips to other towns and no overnight stays (user, 2026-11-01).
- A peep off on a weekend day plans it as a peep without a job does: outings, shopping and family visits. On Sunday a
  family visit is twice as likely (default).
- Lunch walks happen only on days the peep works. Retirees' bar days are the same all week.
- Summer holidays run through July and August by the calendar date. Kids have no school, and a school's staff rest with
  them while a university's staff keep working (user, 2026-12-03). A worker takes one holiday
  trip with a stay of 2 to 4 nights in that window with a chance of 1 in 2 (default), drawn from the station's tour
  table, where the coast already pulls hardest in summer. A trip that finds no bed is a missed wish, as now.
- Lines keep one timetable for every day. Weekend timetables are a later item.
- At day length 28 a peep week is about 1.75 months and July and August about 8 peep days.

## Facts

- About half of jobs are at industries and stores (22,469 industry jobs of 47,632 employed on the aged save,
  [peep-ages.md](peep-ages.md)), so a weekend morning keeps about half the commute, close to the EU share of people who
  work weekends.
