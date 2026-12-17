# Timetable periods: peak, off-peak and low traffic (picked and built 2026-12-17)

A line's day is split into periods, each with a frequency of its own, drawn from riders until the player changes it. Why
even runs all day fail riders, and what real operators do, is in [passenger-waits.md](passenger-waits.md). The window
they show in is [line-board.md](../ui/line-board.md).

## Why, and how far riders can be trusted

The user leans to a timetable drawn from riders, wants a manual override, and asked for finer controls: draw a line's
busy, average and quiet hours and say what frequency each one means. The names are the ones transport plans use (user
asked for the proper words): peak, off-peak and low traffic, in German plans HVZ, NVZ and SVZ.

Is planning by riders clairvoyance? No, it reads past days. Six lines of the San Juan save over seven days:

- The same three hours differ by 16% from one working day to the next. The mean of three days is no better than
  yesterday (22% against 21% with weekends mixed in).
- Weekends differ: the busiest line carries 3,181 people on a working day and 1,738 on a weekend day, and 1,151 against
  472 from 06:00 to 09:00. So weekdays and the weekend need a drawing each.
- Peaks differ by line: one line's is 06:00 to 09:00, another's 12:00 to 15:00. Even runs carry 725 people from 06:00 to
  09:00 and about 60 from 21:00 to 24:00 from one end of the busiest line.

Limits of any of the directions:

- "As often as possible" already has every bus out all day, so a peak adds no bus. It lets the buses bought for the peak
  rest in quiet hours, and moves a small fleet's runs to the crowd.
- Two buses on a 4 hour round cannot run more often in the peak. The window says how many buses each frequency needs.
- A new factory is seen a day or two late. So was a festival, whose date now counts (No night period, below).
- People must be counted by the hour they reach the stop, since riders per run follow the old timetable.

Picked (user, 2026-12-17): paint. Three periods, each with a frequency of its own that the player can change, and the
hours painted over the day. The game draws hours and frequencies from riders and shift starts first, and what the player
sets stays. Passed over: a frequency an hour (up to 19 numbers a line), and one set of hours for the whole company
(lines peak at different times). Weekdays and the weekend have their own hours (default).

Look. The first picture was crowded and samey. The second sorted it by one job a colour and went flat, and the
user turned it down (2026-12-17): the window's look before was nice, what failed is that the new parts looked like the
old ones. Rules from that answer:

- The window keeps its look: bars in the line's colour, stop signs, orange tool arrows, white stops on the diagram.
- A new part says what it is where it stands, with no look at a toolbar.
- Periods differ in one colour or one pattern family, never in every way at once (user, 2026-12-17: "don't overdo it in
  all dimensions").
- The hour's whole ground tells its period (picked by the user over bands, 2026-12-17), in both views of the board. In
  the timetable view the lighter and darker rows stay readable under it.
- The page buttons' small chart uses no colour for the periods (user, 2026-12-17).
- Groups are told apart by space, and every hour has a visible edge.
- A frequency is changed in a field of its own per period (agreed), typed, dragged or stepped with the wheel, with no
  arrows beside it. It stands outside the bar chart (user, 2026-12-17).
- A click gives an hour the next period, and a drag gives the hours passed the same one. No paint tools.
- A small white pencil marks hours set by hand. The buses a period takes stand beside its frequency (user), and the
  line's "needs N" stays the total.

Passed over (2026-12-17): three hues with a pattern and a weight each, on a strip with paint tools, on the board or in
thin rows. Bands over the hours, in one colour or three patterns. A teal ground, which can clash with a company's
colour.

Picked (user, 2026-12-17): the ground is the company's colour alone, stronger at peak. The first shades, greys with a
little of the colour, were turned down. Passed over: grey diagonal lines, and colour with lines. The small chart shows
the departures alone.

Also picked: the line's messages leave the header for the bottom of the window, where a browser has its console. The
whole window is rearranged around that, except the chart and the route.

Picked (user, 2026-12-17), pictures from `tools/mockups/line_hours.py` and `tools/mockups/line_layout.py`:

- Peak and off-peak in the company's own hue, darkened to the same brightness and strength for every company. Low
  traffic is plain dark grey. A grey or white company has only lightness.
- The vehicles, how many the line needs and their buttons stand together in the route's row, with room around the icons,
  since the diagram under it shows the same vehicles.
- The top bar has two columns of two rows (user). The left one says when the line runs, the Leave box over the first and
  last departure. The right one says how often: the three periods side by side, each with its frequency under its name.
- The buses a period takes are there to read, never to click. So they are plain text on the window's grey, and a
  period's name is flat on its ground with no raised edge. Only the fields have an edge. The count turns orange when the
  period takes more buses than the line has, as "needs N" does (default).
- Bars and timetable stay two icons, with no text.
- There is no Follow riders button. "As riders need" already says it.

Three messages stand at the bottom and the rest scroll (default). Passed over: a single line that opens upward, which
saves 46 px but covers the stops while open. "Timetable changes run from tomorrow" is the first message, since it
answers what the player just did.

## Where the days, the two views and the line's number stand

Picked (user, 2026-12-17: "on top, title bar"), 619 px high at 175%:

- The days are tabs in a bar of their own under the title (Weekdays, Weekend, Festival), the one on show dark like the
  chart. The two view buttons stand at the bar's right end. So the tabs head all they change, the hours and the
  frequencies too.
- The line's number is a sign in the title bar: the pencil, then the sign in the line's colour, then where the line goes.
  A station's, a town's and a vehicle's window have their pencil there too. A click on the sign opens the colour list.
  The longest code, 4 letters and 3 digits, fits. The title had the same code as plain text, and the sign takes its
  place.
- A dark strip of 10 px parts the timetable above from the route below (user asked for a break there). Lighter strips
  read as one more empty toolbar.

Passed over: the days crammed in the top bar, one bar under the chart as in Excel (24 px lower, but the hours and
frequencies it changes stand far above it), and the number at the head of the route's row, where the title would show it
twice.

The Festival tab is always there (default), so nothing moves when a date comes near and the player can fill it in long
before ([festival-nights.md](festival-nights.md)).

## No night period

Night as a fourth period was proposed and turned down (user, 2026-12-17): more than three patterns is too much, and
quiet night hours are low traffic. A night can also be the busiest time of the day, as on New Year's Eve or in a
festival week in Spain, so any hour of the 24 can have any period.

- A line runs at night when its hours reach into the night. From 05:00 to 05:00 is round the clock, as the game reads it
  today. The chart then has a fourth page. Over 19 hours a vehicle needs 3 shifts of drivers
  ([shift-rides.md](shift-rides.md)).
- The Night button goes, and the moon in the line list with it (default). The button set 22:00 to 06:00, which misses
  the night shift it was made for: workers leave home from 21:00 to 23:00 and their shift ends 8 to 9 hours after it
  starts. A line from 05:00 to 00:00 carries them both ways.
- After midnight travel only night owls without a job today, on the San Juan save at most 2,600 people a night out of
  172,000 residents. They choose stops and places as everyone does by day.
- In today's game no night is busy. Festivals will run until about 05:00, New Year's Eve with them
  ([festival-nights.md](festival-nights.md)). Their dates are known ahead, so those hours and frequencies are planned from
  the date, never from yesterday's riders.

## What the Leave box says

The user wants "as riders need" to mean the periods, as the default for every line, with the other choices as special
cases of it. They are: one frequency all day is the same number in every period, and as often as possible is every bus
out in every period. Only departures set one by one are something else.

So the box has two choices, "as riders need" and "at times I set" (default). What the player sets gets a pencil and
stays, and the rest goes on following riders. Emptying a field, or choosing "as riders need" again, hands it back.
Passed over, and a way to switch:

- Three choices, with "at frequencies I set" between them. The first change by hand makes every period the player's, and
  riders move nothing from then on.
- Today's choices as shortcuts that fill in the periods, and "by period" when none fits. Five lines in the list, and two
  places that say the same thing.

With "at times I set", Add time, Remove time and Mirror take the periods' place, and the hours have no ground.

Rules that go with it (default):

- A period's lowest frequency value is "max": every bus out.
- A frequency the game chooses never asks for more buses than the line has. "Needs N" says how many the riders would
  fill.
- Freight lines have no riders and no periods. They leave as today, on call.
