# Following one person, and finding people (2026-12-16)

Status: built.

The user (2026-12-16) wants to follow single people as in OpenRCT2, see the route they plan and keep the camera on
them, and to find people in a list. They picked window B with the route on the map and a switch for it, and list 2 with
all of 3 inside it. This ends "No list of all peeps" from 2026-10-29 in [walkers.md](../design/walkers.md).

Sheets: `tools/mockups/people_windows.py` draws both, into `shots/people_follow.png` and `shots/people_list.png`.

"People" means this list alone. The town window's older People button, with needs and wishes, became Needs (user,
2026-12-17).

## The build

The person's window, top to bottom:
- The live picture stays on the person, aboard and on foot. Figures show round them there as in the main view.
- The trip's heading says where they go and when they get there, with the Route switch at its right end (default on).
- The steps start with "Now", lit, then each ride and walk ahead with its time. The window keeps four rows
  for them however many there are, and the last one counts the steps that do not fit.
- Home, Works, Mood and Family as before. Company staff work hours that change from day to day, so their Works row gives
  the hours of this duty or the next, and not a shift. The title bar's Follow button still moves the main view.
- Dragging the window's corner makes the picture larger.
- A driver at the wheel is followed too, and so are the drivers of company vans. The heading says until when they drive,
  or that they wait for someone to take over. One step names the vehicle and the next one its next stop.
- The crews of offshore platforms and fish farms are followed on the boat and at sea. The boat is one step of their trip,
  out and back, and has no arrival time, since it waits for crew still on their way. On the platform the heading counts
  the days until their stay ends.
- A driver who waits for the company van reads so, with the time it is due.
- Company staff pick their ride to work 4 hours before a shift. Until then the heading names the next shift ("At home,
  on duty from 14:00"). From then on it shows the ride they take, or that their employer drives them.
- A worker no ride gets in on time reads "At home, misses work from 06:00", with the reason in the first step: no ride by
  the start of the shift, or no ride home after it.
- A person in their own car is followed on the walk to it, on the road and on the walk from it. The steps tell all
  three, before the trip as well, and say when the car waits at the kerb for room on the road.

One function plans a trip (`PlanPeepTrip`). The steps, the map route and the list's "There at" all read it, so they
cannot disagree.

The People list:
- The first filter is the place: the whole map, a town, or the vehicle, stop or building it was opened from.
- A crew boat or workboat lists the crew it carries, and a crew dock the crew waiting there for the boat out.
- The second is what people do. A town or the map opens on groups, and a vehicle, stop or building on names.
- A click on a group lists its people, and the arrow button between the two filters goes back to the groups. A click on
  a person opens their window.
- Each kind shows its 5 biggest groups. The rest fold into one row with their sums, which a click opens and closes.
- The list reorders groups every 10 seconds at most, and never while the mouse is over it, so a row does not move away
  from the pointer.
- A click on a column of the names sorts by it, and a second click turns the order round. Opening another place or group
  goes back to names from A to Z.
- The search ignores accents and capitals, and finds people whose name has every word typed: "garc mar" finds Marta
  García.
- A stop in the place's own town shows without the town's name.
- The list sorts and writes text only for rows near the ones on screen.
- The list closes when its vehicle or stop goes, since a new one can take its number at once.
- A refresh waits 50 times as long as the last one took, and at least a second, so a list of the whole map never slows
  the game.

The list opens from a person icon in the title bar of a vehicle, a stop, an industry, a town, a town's Needs window and
a company van, and from a tile's information window where a building stands. The Town menu opens it on the whole map.

## The route on the map

- It shows while the person's window is open. Walks are white dots along the pavement. A ride is the line's colour,
  straight from stop to stop, as an open line window draws it.
- A drive in their own car is a grey line, straight from the kerb where it starts to the kerb where it ends.
- A crew's boat is drawn the same way between the shore and the platform or the pens.
- The part of the ride already done turns dark. A pointer marks the person and a frame marks the tile the trip ends on.
- A person at home or at work shows the next ride to work, school or home, since its ends are fixed.

## The directions drawn for the person's window

- A: today's window with its rows unchanged.
- B (picked): a live picture that stays on the person, then the trip step by step with the current step lit, then
  Home, Works, Mood and Family. The main view stays free, and several people can be watched at once.

## The directions drawn for finding people

- 1: one row per person, with filters for the town and for what they do, and a name search.
- 2 (picked): the same window opens on groups (41 riding line C to Calle Mayor, 23 waiting at Plaza Mayor). A click
  on a group lists its people, and a click on a person opens their window. A name search skips the groups.
- 3: no list window. A vehicle, a stop or a building lists the people aboard, waiting, living or working there.

## Cost of a list

Measured in the game on the standing save, 217,000 people, on a busy machine.

| Refresh | Time |
| --- | --- |
| The whole map in groups | 6 to 7 ms |
| The whole map by name | 5 ms |
| A name search over the whole map | 7 to 8 ms |
| One town of 22,000 in groups | 2.4 ms |
| A building | 1.4 to 2 ms |
| A vehicle | 0.4 ms |

## Limits

- Which vehicle holds a rider is worked out, not stored (`FindPeepHolder`). When two vehicles carry people on the same
  trip, the window can pick the wrong one. An exact answer needs each vehicle to store its riders, a change to saves
  and to network play.
- A shopping trip or an outing picks its place when the person leaves, so before that only its time is known.
- The record keeps no start place or past times for a trip, so the steps begin with the current one.
- Names come from a generator and can repeat, so a search can return several people with one name.
