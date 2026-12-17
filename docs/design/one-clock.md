# One clock

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

one clock (2026-10-07). With JGR's time_in_minutes on, timetables, departure boards and scheduled dispatch show JGR's
minutes clock, which differs from the peep clock in the status bar. It is off in the user's openttd.cfg.

Decided (user, 2026-10-29): one clock, the peep clock. JGR's minutes clock is tied to it, so timetables, departure
boards, dispatch and the line window all show peep time (dawn 6, dusk 20) and the status bar agrees. Built inside
line step 1 on [timetables-and-routes.md](timetables-and-routes.md), since lines are the first thing that shows a
clock time.

Built (2026-10-30, branch `lines`): `_settings_time` is fixed to minutes at `PEEP_TICKS_PER_MINUTE`, and
`TimeSettings` counts minutes from the peep clock's midnight through `PeepClockStateTicksDelta()` (state ticks less
`_scaled_tick_counter`, constant through a game). The client and savegame clock settings are ignored and their GUI page
is gone, so no client can show another clock. Game state reads
`_settings_time` too: trace restrict and conditional order times, autofill rounding and the script API's dates. A dispatch window at 17:05 shows the line's 16:00 and 18:00 beside a status bar at
17:05 ([../../art/lines/dispatch_peep_time.png](../../art/lines/dispatch_peep_time.png)).
