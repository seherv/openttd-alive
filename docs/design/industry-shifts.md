# Industry shifts: plants that run round the clock

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

Read before changing which industries work nights or how a crew splits over shifts.

## Raised (user, 2026-11-16)

- "yeah all night industries are very much needed and welcome", in answer to the later step in
  [company-jobs.md](company-jobs.md) Shifts: plants with continuous processes on the rosters stations get.
- Today every industry crew works by day, every day. Only hospitals, police, fire stations, hotels and big offices hold
  night jobs ([night-shifts.md](night-shifts.md)). Stage 6 left night crews waiting for a badge in the industry set
  ([industry-workers-step-a-stage-6.md](industry-workers-step-a-stage-6.md)).

## Real plants

- A blast furnace runs 15 to 20 years between relines and a float glass furnace about as long. A refinery stops every
  4 to 6 years for a turnaround. Power stations, chemical and plastics plants never stop by choice. All of them run 3
  shifts every day of the year.
- Big mines dig round the clock, as the German lignite pits and LKAB's iron ore mine at Kiruna do. Spinning mills run 3
  shifts to keep their machines busy. Industrial bakeries bake through the night so bread reaches shops by morning.
- Dairies, abattoirs and many factories run an early and a late shift (my estimate for this set's plants). Farms,
  forests, sand pits and sewing shops work by day.

## Defaults (2026-11-16, unless the user objects)

- A badge in the industry set gives a type its hours, read as `peeps/any_input` is: `peeps/round_the_clock` or
  `peeps/two_shifts`, set by hand in `industryset/src/industries.pnml`, which `firs_import.py` does not write. A type
  without one works by day as today.
- Round the clock, shifts from 06:00, 14:00 and 22:00 every day: steel mill, oil refinery, power station, glass works,
  plastics plant, textile mill, bakery, coal mine, iron ore mine, oil wells.
- Two shifts, 06:00 to 14:00 and 14:00 to 22:00 every day: dairy, abattoir, household goods factory, pharma lab.
- By day as today: the farms, greenhouse, fishing grounds, forest, sand pit, bug farm, clothing and furniture
  factories.
- Crews keep their real-plant figures ([job-scale.md](job-scale.md) Round 6), which count the whole staff. A shift plant
  rosters them as a station does ([company-jobs.md](company-jobs.md) Shifts): 7/5 of a shift's crew covers the rest
  days, so a steel mill's 300 put 71 on each shift, a coal mine's 120 put 29 and a dairy's 20 put 7.
- Turnout is the shifts worked over the day's rostered shifts, and output stays 25% plus 75% of it.
- A worker arrives by its shift's start and goes home at its end, with 2 rest days a week. Every shift needs a
  service there before its start and a ride home at its end, else its workers skip as a day worker does and the plant
  makes less. The 22:00 shift is a night shift and follows the same rule (user, 2026-12-03), so a round-the-clock
  plant needs a night service. Until then the plant's employer drove that shift in a car nobody saw or paid for.
- A plant with night jobs is lit at night (`PeepIndustryWorksNights`), so mills, refineries and mines glow after dark.
- The industry window's Workers row shows each shift's filled share, as the staff line does.

## Build

- Its own step once the roster core (company jobs step 5A) is in, beside the staff counts (5B). The badges go in the industry set,
  the crew's per-shift counts are saved at the next `XSLFI_PEEPS`, and the night worker share on the standing save is
  measured before it is in. Industry orders step 1 added only sold averages to the crew code, and its step 2 slows
  work while product sits unsold, a factor beside turnout that rebases onto the rosters
  ([industry-orders.md](industry-orders.md)).

## Built (e324532ebb)

- `PeepIndustryHoursOf` gives each type its hours from the badge, and `FitCrewRoster` (peep_crew.cpp) rosters the crew
  at its start and at each daily recount, so an older save's plants roster at the first recount
  ([peeps-industry.md](../peeps-industry.md) Shift plants).
- Picked defaults (2026-11-17, unless the user objects):
  - A day holds 5/7 of the crew's jobs in duties, rounded down, spread over the shifts earliest first. A crew too
    small for a duty on each shift leaves the 22:00 shift empty and the plant dark, and a 1-job crew works by day.
  - A shift starting from 20:00 to 03:59 is a night shift, for the lights. At a company site it also gets the
    employer's car, at a plant it does not.
  - A plant's shift goes only with a service at the boarding stop when the worker leaves and one home at the
    duty's end. Else the worker skips the duty, and 5 skips in a row make it quit, as a day worker does. A ride
    that falls through on the way in gives the duty up too, and the worker waits at home for the next.
  - The Workers row reads worked of the day's duties, then each shift's start and filled share. Its local, commute and
    contractor split moves to the row's tooltip. A duty skipped or given up shows unfilled.
  - The open row names the duties whose workers stayed home apart from those nobody holds, since a plant whose
    whole crew is hired read "too few workers in reach" when its 06:00 shift had no early bus (user, 2026-11-17).
  - When the jobs fall, the workers seated past them go and new hires fill the gaps, so the team keeps its 5 days in 7.
  - The industry rosters add no save fields, since the roster chunk holds them. `XSLFI_PEEPS` 85 marks saves that hold
    them, and an older build drops them on load.
- Tested at the merge: a 4-month sync test at day length 10 stayed in sync through crew rate changes and a closure. Over
  4 months of the standing save the steel mills' turnout went from 1008 to 731 with 276 night workers, output stayed
  at 43%, and 424 plant duties were skipped for want of an early service, 808 with night service removed. Those 4
  months took 72 and 65 s against 74 and 59 s for 3965336ef0, alternated on a loaded machine. peep_bench.sh can't
  show this cost, since its new map loads none of our sets and every plant works by day there.
