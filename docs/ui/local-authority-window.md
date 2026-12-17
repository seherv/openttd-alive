# Local authority window (2026-10-09)

Picked: each company's rating row shows its rides and food halves and where its rating is heading (user, 2026-10-09),
over a "Your rating" line in the town window or a Companies table in the Needs window. Ratings already live here, so
the town and Needs windows gain no rows. Comes with the company ratings build (DESIGN.md Company ratings).

- The header line gains two column heads at its right, "Transport company ratings:   Rides  Food".
- A company row reads "Aberfield Transport  Good {RIGHT_ARROW} Excellent   82%  40%". The arrow and the target's band
  show only while the target sits in another band than the rating. Rides and Food are the company's two halves, each as
  a percent of its 250 points, so the target is 500 plus 2.5 points per percent of each.
- The percents sit in right-aligned columns at fixed offsets past the widest name and band pair, so they line up row to row, and the window widens for the longest row.
- A company with a rating but no station in the town has no halves, so its row shows the rating alone.
- The town window's Needs met and Wishes met lines and the Needs window rows stay as they are.
- Built 2026-10-09 (jgrpp f06267d). The arrow is the game's small right arrow, and points at the band the rating settles
  in: the aim less what stranding took, until that fades. A company whose stations near the town are idle keeps its
  halves and heads for Mediocre, so its row can read "Good {RIGHT_ARROW} Mediocre   0%  66%". With the town rating cheat
  on no row shows an arrow, since no rating moves. The window grows when a row gets longer, as when an arrow appears,
  and never shrinks back. On the standard save a 31-letter company name and the percent columns fit beside the actions
  list.
- Town character and waits, built 2026-11-16 (jgrpp d5a8b0a9b4, [town-character.md](../design/town-character.md)).
  While peeps make the passengers, a line over the ratings names the character and its patience, "Port, accepts waits
  of 15 minutes", and a right-aligned Wait column follows Food, each company row showing its typical wait ("92 min"),
  blank for a company with no station in the town or no pickups lately. The column reserves "600 min", the most
  one pickup counts, and the window is wide enough for the character line at the longest patience, a country
  village's 90 minutes. The panel grew one row.
- The town window caption follows the name and city mark with the character in silver: "Sardinero (City)  Port".
- Became the council window 2026-11-17 ([council-window.md](council-window.md)): the actions list and Do it button went
  with the town actions, the council's wants sit between the character line and the ratings, and the ratings gained an
  Earned column. The rows above stay as built.
