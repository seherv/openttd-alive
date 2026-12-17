# Civic buildings and offices: town halls, churches, post offices, libraries and jobs by town size

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

- Raised (user, 2026-11-14): "even small towns need some office buildings, stuff like the library, the town hall, the
  church, the mail office and other stuff that might not be directly related to the game or be strictly residential but
  still needs employees. It's totally fine if the small towns grow a bit in area because of this."

## Jobs today (measured 2026-11-14)

- House jobs per resident by town size, from `peeps_sprawl` on the user's play save (Villanueva del Toro, 2020-02, 55
  towns) and on `ai4sets.sav` (356 towns, 1971). Stores add 0.05 to 0.09 in places past 1,000.

  | Residents | Play save towns | Play save jobs per resident | ai4sets towns | ai4sets jobs per resident |
  |---|---|---|---|---|
  | under 250 | 0 | | 201 | 0.63 to 1.39 |
  | 250 to 500 | 6 | 0.50 | 42 | 0.53 |
  | 500 to 1,000 | 15 | 0.35 | 5 | 0.34 |
  | 1,000 to 2,500 | 20 | 0.23 | 88 | 0.19 |
  | 2,500 to 5,000 | 6 | 0.09 | 20 | 0.14 |
  | 5,000 and up | 8 | 0.06 | 0 | |

- Every town holds exactly one ITL 2x2 "Shopping centre" (local ID 40, the vanilla shopping mall's substitute) of 180
  people, all jobs, in both saves: 55 of 55 towns and 256 of 356. In a village of 376 it holds about as many jobs as
  the village has job seekers. 13 of the 21 villages on the play save also hold an ITL stadium (65 jobs).
- ITL churches stand in 19 of the 21 villages (5 to 12 people). ITL has no town hall, post office, library, police or
  fire station.
- Play save overall: 71,883 look for work, 31,575 employed, 40,308 jobless, 60,790 jobs at houses and stores with
  29,215 open, mostly in villages where few seekers live.
- So villages have jobs on paper, in one odd building, and lack the civic places. Towns past 2,500 and cities lack jobs
  outright: ITL's offices grow only where a station near the tile took passengers lately (town-sets.md), and a 2020 map
  starts with no stations.

## Decided (user, 2026-11-14)

- Every size gets civic buildings, and towns and cities get offices (the user's pick of three: every size with
  offices, civic buildings only, villages only). ITL's 180-job centre is cut to 40 jobs, so most villagers ride to a
  town or an industry for work.

- Civic buildings and offices are store kinds in the store set: industry types the town founds as it crosses size
  steps, counted from its industries, placed by `FindStoreSite`, with an Industry window showing staff, own Gemini art
  and no cargo but passengers and mail. School and university already work this way.
- Village looks (place under 1,000): church 1x1, 4 jobs, only where no church stands; town hall 1x1, 10 jobs, from 250
  residents; post office 1x1, 5 jobs, and library and social centre 1x1, 5 jobs, from 500.
- Town looks (from 1,000): town hall 2x1, 30 jobs; post office 1x1, 12 jobs, one per 3,000; library 1x1, 8 jobs, one
  per 5,000; police station 1x1, 15 jobs, one per 3,000; fire station 2x1, 15 jobs, one per 5,000; offices 1x1, 100 jobs (see below).
- City looks (from 5,000): city hall 2x2, 120 jobs; main post office 2x1, 50 jobs, one per 20,000; central library
  2x1, 30 jobs, from 10,000; police headquarters 2x1, 60 jobs, from 10,000, one per 20,000; office block 2x2, 600 jobs (see below).
- Offices fill the gap: a town gets small offices up to 0.45 jobs per resident and a city office blocks up to 0.6,
  counting every house, store and civic job already there, so a city served by stations, where ITL grows its own
  offices, gets fewer. Offices and town halls go nearest the centre, so city jobs sit downtown and edge homes ride in.
- Defaults: police and fire work a quarter of their jobs at night, as a hospital does. Town halls, post offices and
  offices close at weekends, as offices do now. Churches, libraries, police and fire open every day. Jobs only, with no
  visits of their own: near-home outings already walk to any workplace in reach, so villagers walk to them anyway.
- Office size (user, 2026-11-14): the office block holds 600 jobs and the town office 100, up from 200 and 40, near
  vanilla offices' 85 to 190 a tile. At 200 a fresh 2020 game gave a city of 6,400 fifteen towers in a loose cluster
  and cities over 19,000 up to 52, spread 50 tiles out, so a third as many now keeps downtown tight.
- Placement (2026-11-14): a town hall is due only below 5,000, and a city hall fills its slot. Town halls and offices
  take the clearable site nearest the centre within 16 tiles, free land or plain houses, then ranked spots elsewhere.
  Town roads and houses the set keeps leave few sites near the centre, so offices form a loose cluster.

## Built (2026-11-14)

- Set: houseset types 16-30 (main bc28819, art edc182a), tested by the store test (1a926f3). Engine: jgrpp 823db32d26
  (ITL centre cap) to f22042d30e. Code rules are in [../peeps-towns.md](../peeps-towns.md) Stores.
- A fresh 2020 game: a city of about 7,000 got 5 office blocks round its city hall, one of about 25,000 got 18. The cities
  lost 2.5 to 8.9% of their residents to the houses offices replaced.
- Offices come in three looks per size, one picked at random per site: the 2x2 office block (type 30), office tower (31)
  and office complex (32) in cities, and the 1x1 offices (25), office building (33) and business centre (34) in towns.
