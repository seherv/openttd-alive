# Universities and students

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

Agreed 2026-11-01 (user), before the prototype. An accepted idea from
[town-needs-vehicle-wear-and-fuel.md](town-needs-vehicle-wear-and-fuel.md). Kids' school runs are on
[peep-ages.md](peep-ages.md), which this extends.

## Decided

- About 1 in 25 residents is a student (EU 2021: about 18.8 million tertiary students of 447 million people). A new
  age, `Student`, sits beside Kid, Adult and Retired in `PeepAge`'s 2 bits. MoveIn draws it out of the adults who do not
  seek work, so employment stays at 50% of residents.
- Each city grows a university: a new store type, `University`, in houseset, due once a town has 10,000 residents,
  or from its founding in a University town, one per town (defaults). Cities hold 15,000 to 25,000 at generation and towns 3,000 to 8,000.
- A student leaves between 8:00 and 9:30 for the nearest university, on foot when in walk, else by a ride if the rides
  there and back fit the outing limit (`PEEP_OUTING_MAX_RIDE_TICKS`), and heads home between 14:00 and 18:00.
- A student with no university within that limit stays home without a miss, as one who studies elsewhere. One with a
  university in reach but no way there misses the day, felt for the first 3 days in a row like a kid's school.
- No classes on Saturday, Sunday, or in July and August ([weekends-and-summer.md](weekends-and-summer.md)).
- The peep window's Works row shows "Studies at" the university. Students never count as jobless.
- New art from Gemini: a campus building of 2 x 2 tiles (default), built like the other stores.
- Save: the new age value. An older save keeps its peeps, and only new residents can be students.

## Built

- Built in jgrpp 36495f94eb, 0c4df391d2, 47a91abf0e, 919c54fece and ff27e09342, and the art and type in this repo's
  098da53. Shot: [students_arriving.png](../../art/store_university/students_arriving.png), Monday 08:49 in
  Drindinghead, a student's window reading "Studies at Drindinghead University" and "In class at" it. 33 walkers were
  in view at 08:30, 5 of them students on the way.
- Reach is the nearest university within `STUDY_REACH_TILES`, 154 tiles, the distance a ride covers in half the outing
  limit at the untimed link speed. Within it, rides both ways that together pass the limit count as no way there. That is
  a miss, as for a kid riding to another town's school, so a slow line never rates better than none.
- One rule, jgrpp 8e5f6bd7da: `ClassRunFits` judges a student's run and a kid's run to another town's school, and both
  the trip and the plan's count (`CountSchoolRun`) read it, by the planned stops both ways. A kid of a town with a school
  has no limit. Before this the count took every run, and the trip dropped the slow ones.
- A leg the plan does not route yet reads its direct link's timed travel, else the straight way at the untimed pace
  (default), so a run counts before its route exists. Its route needs that count, since flow comes from demand.
- Residual: a run that needs a change of vehicle reads straight before it is routed. If the routed time then passes the
  limit, the count drops, the route lapses and the run counts again. Its students miss either way.
- The peep window, jgrpp 85f3fa828c: on a class day a student with no university in reach reads "stays home, no
  university in reach" in the Today row, and a kid with no school anywhere "stays home, no school". On the standing save
  (no university), 19 of 21 students read "Tomorrow stays home, no university in reach" the evening before a school day.
- Town visitors, jgrpp 8f7501754c: a kid or student in class in another town is no visitor there. The tally feeds only
  the town window's visitor line and the consoles.
- A university has 100 jobs.
- A new 1024 map from seed 21 with our sets and no AIs, January to October 1950, had 11,944 students of 298,843
  residents (4.0%). It had 5 universities, one in each town over 10,000 (21,000 to 23,000 residents each).
- On each class day there, 221 students walk to class and none ride (no AI, so no buses). 7,012 have no university in
  reach. 4,711 have one but no way there, a miss each. No student sets off on a Saturday, a Sunday, or in July or August.
- Standing save: no town passes 3,721 residents, so it has no university, and only new residents are students (19
  after 3 months). With one founded by hand in each of its 5 biggest towns, students miss 15 to 53 times a month and
  none ride, as the AIs serve few homes.
- Ride path, 6ee4199e0f: `peeps_students 164 134 400` founds a university over Meburg's houses by RoadRunner's stop 134
  and makes 148 students by stop 164, 64 tiles away. Over 4 months, 3 Mondays of about 110 students rode, all 112 of
  the first reached class and rode home, and each ride took about 2 peep days on the AI's buses, so students ride on
  Mondays only. Every miss was for want of a ride there, by students elsewhere the new university reaches.
- Peep tick on the new map, 841dd0f57a against this build, 10 monthly averages summed: 618 against 629 us a tick
  (+1.8%). October, the class month at day length 28: 37.8 against 38.9 us.
