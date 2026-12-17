# Council rivalry (2026-11-17)

How two companies fight over a council: tender, takeover, lobby and sponsor, picked by the user on 2026-11-16
([../design/council-wishes.md](../design/council-wishes.md) Rivalry). The windows they act in are on
[council-window.md](council-window.md). Direction C is built, see Built below.

## Decided (user, 2026-11-17)

"all your picks for the rivalry are good": direction C, a company calls a tender, bids are open and can be
undercut, and a lobbied rule never names its company. What each of the four does in play is on
[../design/council-rivalry.md](../design/council-rivalry.md).

## What every direction shares

- A wish's row in the council window and the Councils list shows its state in the Pays column: "tender, lowest
  €4,200" while bidding, the holder's name in its company colour once held, "open, pays a quarter more" after a
  takeover.
- News lines under Councils: a tender called, a tender won, a wish taken from its holder, a rule raised, a site paid
  for.
- A sponsored site shows on the map as its own tiles. A lobby option or a sponsor option outlines its target on
  hover, as a wish row does: the old centre, or the plot the town would build on.
- The Councils list gets a Tenders toggle beside Unmet only and Mine.
- Money goes through the Council Payments row of the finance window.

## Directions

### A, on the council window

Every action sits in the window a player already has open. A click selects a wish, and a line under the list acts
on it. Two dropdown buttons sit under the ratings. A bid is typed in the game's own number box.

```
 ┌ Pradingtown council ───────────────────────────────────── [Settings] ┐
 │ Trade town, accepts waits of 20 minutes      Budget €42,000 a month  │
 │ The council wants             Pays                     Now           │
 │  Shorter waits                tender, lowest €4,200    34 min of 20  │ selected
 │  A stop in the north-east     €2,500  Rival Lines      stop, no riders│
 │  A train to Valdemoro         €1.20 a rider            no line       │
 │ [Bid under €4,200]   closes 14 Mar, Rival Lines leads                │
 │ Transport company ratings     Rides  Food  Wait    Earned            │
 │  Aberfield Transport  Good     82%   40%   34 min  €2,100            │
 │  Rival Lines          Mediocre 31%    0%   52 min  fee €440          │
 │ [Lobby for a rule ▾]  [Sponsor ▾]                                    │
 └──────────────────────────────────────────────────────────────────────┘
```

- No new window. The action line reads Call a tender, Bid under, or nothing, by the selected row's state.
- A bidding fight shows only its lowest bid, and a player in another town sees it only through the news.

### B, a dealings window for each town

The council window stays for reading. A Deal button opens one window with three tabs that holds every action.

```
 ┌ Dealings with Pradingtown council ────────────────────────────┐
 │ [Tenders] [Lobby] [Sponsor]                                   │
 │ Shorter waits               pays €6,000 a month               │
 │    lowest €4,200 by Rival Lines, closes 14 Mar                │
 │    [−] €3,990 a month [+]                          [Bid]      │
 │ A stop in the north-east    held by Rival Lines until 2029    │
 │ A train to Valdemoro        €1.20 a rider    [Call a tender]  │
 └───────────────────────────────────────────────────────────────┘
```

- One place for everything a company can do to a council, with room to say what each costs and does.
- A second window for each town, and three tabs of which two hold one or two rows today.

### C, a window for each tender, two buttons for the rest (picked)

A tender is the duel, so it gets its own small window that both players keep open: every bid in order, the days
left, and a bid field. It opens from the wish's row, from the Councils list and from the news line. Lobby and
sponsor are A's two dropdown buttons in the council window.

```
 ┌ Tender, shorter waits in Pradingtown ──────────────────┐
 │ The council pays €6,000 a month now                    │
 │ The lowest bid holds it alone for 3 years              │
 │ Closes 14 Mar 2021, in 19 days                         │
 │  Rival Lines            €4,200 a month       2 Mar     │
 │  Aberfield Transport    €4,500 a month       1 Mar     │
 │  Rival Lines            €5,400 a month      26 Feb     │
 │ [−] €3,990 a month [+]                       [Bid]     │
 └────────────────────────────────────────────────────────┘

 [Lobby for a rule ▾]                    [Sponsor ▾]
   Trucks off the old centre  €18,000      A sports field  €40,000
                                           Allotments      €15,000
```

- The fight reads at a glance and follows the player across the map. Bid steps keep the 5% rule without typing.
- A row that cannot be bought is left out of a dropdown, and an empty dropdown's button is greyed with the reason
  in its tooltip ("Pradingtown raised a rule this year").
- One more window kind, small and fixed in size, the bids scrolling inside it.

## Built

Built 2026-11-17, jgrpp a5c0e3dcfd, direction C. Every action posts `CmdCouncilBid`, `CmdCouncilLobby`
or `CmdCouncilSponsor`, and every window reads the same functions the commands check.

- The tender window (`peep_council_tender_gui.cpp`), one per wish, caption "Tender, shorter waits at its stops in
  Villavaca". Three lines: what the council pays now, "The lowest bid holds it alone for 3 years", and the state:
  - before a bid, "The first bid opens the tender for 30 days", and the bids box reads "No company has bid yet";
  - in tender, "Closes 30th Jul 2020, in 29 days", the long date as the rest of the game writes it;
  - held, the holder in its company colour, then "holds it at €7.00 a rider, 35 months left";
  - in the bonus year, "Taken back, pays a quarter more and opens no tender for 12 more months";
  - in a town under the tender size, the residents it needs.
- Bids show lowest first: the company in its colour, the sum, the date. The box keeps 4 rows and scrolls, and the
  window opens as wide as its longest line and keeps that size.
- The bid row is the game's down and up arrow buttons round a sum button, then Bid, at one height in every state.
  The arrows stand for − and +, drawn with the game's own arrow sprites rather than new glyphs. The sum opens at the
  most the company can bid and steps by 5% of what the council pays, held to the `CouncilMayBid` range. An arrow
  greys at its end. A click on the sum opens the number box, and its typed figure is held to the range too. Bid
  alone places it.
- A line over the bid row gives the range ("You may bid from €593 a month to €5,928 a month"), or the refusal while
  the wish is open or in tender ("Your bid is the lowest, so wait until another company undercuts it"). Then all
  four controls grey, the sum shows the lowest bid or the pay, and Bid's tooltip repeats the refusal. The line stays
  empty when held, in the bonus year or in a small town, since the state line already says why.
- The window opens from a click on a wish's Pays cell, in the council window and in the Councils list, since the
  rest of the row already centres the view. A click on the news of a tender called, won or taken opens it too,
  through a new `NewsAllocatedData::OnClick`. A rule has no tender, so its cell opens nothing.
- The Pays column keeps room for its longest state: the tender text and the bonus text at 7 digit figures, and
  every company name. The holder's name shows in its company colour, the other states in the column's colour.
- The Councils list's Tenders toggle keeps the wishes in tender, the ones with a bid. An open wish already shows its
  pay, and a held one its holder.
- Lobby for a rule and Sponsor are two dropdown buttons of equal width under the ratings. A row gives the rule or
  site and its price at the right, and the list leaves out rows that cannot be bought. With no row left the button
  greys and its tooltip gives the refusal ("The town has no room for it"). The window works out the rows when it opens,
  on each invalidate (the town's monthly review sends one, and so does a switch of company) and before the list
  drops. The redraw every hundredth tick keeps the old rows, since a site's row searches the town for its plot. A
  pick posts the command at once.
- A hovered dropdown row outlines its target with the wish outline's look. The dropdown calls a new
  `Window::OnDropdownHover` on its parent. The trucks rule outlines the town's old centre, or, before the town has
  one, the square the rule would mark at the town's size now. A site outlines its plot. The outline goes when the
  list closes. The picked wish row's outline comes back unless another window took the outline meanwhile.
- Under a company's rating row a grey cause line names its site: "Paid for a sports field, rating lifted for 59
  more months", or "the lift waits for its first station here" while the company has no station in the town. A
  company the town does not rate yet shows its name with no band above that line.
- A tender's close and bid dates show on the calendar: the window counts the ticks to the economy date and shows
  the calendar date that many ticks away, so the dates hold under wallclock timekeeping too.

## Sponsor sites, a district and an industry

The user picked one Sponsor list for both new deals (2026-11-19), over a second list and a pick on the map, since
these deals stay rare: a row for each station that can take a district, a row for each industry type with a site,
in groups split by the dropdown divider. One click buys and hover outlines the block or site, as for the field. Rows,
tooltips and the cause line are in [council-sponsor-sites.md](../design/council-sponsor-sites.md) UI defaults.
