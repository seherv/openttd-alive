# Line vehicle names

Asked (user, 2026-12-01): "vehicle names deserve being autorenamed after being assigned to a line, unless a human has
renamed them manually. i find myself renaming vehicles all the goddamn time". Code rules in
[../lines-code.md](../lines-code.md) Rules a new code path keeps.

## Before

- No mod code wrote a vehicle name. JGR's Vehicle names setting (client side, Modern by default) shows an unnamed
  vehicle in a group as `{group} #{unit number}`, so a line bus read "Line 1 #47". Long reads "Line 1 - Road Vehicle
  47", Traditional "Road Vehicle 47". One formatter, `SCC_VEHICLE_NAME` in `strings.cpp`, feeds window titles, news,
  stop boards and tooltips.
- The unit number counts the company's vehicles of one type, so one line's buses read #12, #13, #47.

## Decided (user, 2026-12-01): a count per line

- A line numbers its own vehicles, "Line 3 #2", now "SJ 2 #2" since [many-lines.md](many-lines.md) gave lines their
  codes. A vehicle takes the lowest number free on the line when it joins, by
  any path (bought for the line, a group move, a clone, sharing, Make line). Leaving frees its number, and nobody
  else's number changes. A vehicle moved from one line to another takes the lowest free number on the new one.
- Asked whether this covers buses bought later and buses moved between lines: yes, both, as above.
- The name is drawn from the line each time it shows, never stored in `v->name`. A typed name always wins, so a
  renamed vehicle keeps its name on any line, and an empty rename brings the line's name back.
- A renewed vehicle (autoreplace, Replace fleet, template replacement) keeps the number of the one it replaced.
- The line's own group list shows the line number in its number column and sorts by it. Other lists keep the company
  number there, with "Line 3 #2" on the name line.
- Make line numbers the first vehicles in the order of their company numbers.
- Traditional vehicle names show no group, so they show no line number either, in titles or lists.

```
Vehicle window   Line 3 #2
News             Line 3 #2 is lost

Line 3's list     1  Citaro  on time, 12 riders
                  2  Citaro  4 min late
                  3  Urbino  in depot

All buses        47  Citaro  Line 3 #2
```

## Built

- Built (2026-12-01, jgrpp 141409bfe9), save version 117. The code rule is in
  [../lines-code.md](../lines-code.md) Rules a new code path keeps.
- Checked on the standing save: a bus bought for a line took the number a leaver had freed, a bus moved from line 1
  to line 0 took 6 there and freed 4 on line 1, and Replace fleet's four new buses kept 1 to 4. The numbers came back
  the same after a reload. The vehicle window and orders titles read "Torremerluza bus #3" for unit 5, the line's own
  list counts 1 to 4, and the company list keeps 3, 5, 56, 61 beside the line names.
- Long names read "Torremerluza bus - Road Vehicle 3" in titles and list rows. The departures board, which shows
  the group in its own column and so drops it from a Long name, still shows the number on the line. Changing the
  setting rebuilds open vehicle lists, so the line's list sorts and sizes its number column again, as unit numbers
  under Traditional.
