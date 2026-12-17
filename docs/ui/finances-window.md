# Finances window (2026-11-19)

Decided (user, 2026-11-19, [../design/company-fuel-grid-and-price.md](../design/company-fuel-grid-and-price.md)
Shown in game). Read before adding a row or a figure to the company finances window.

## Fuel price row

- Today's diesel price sits on its own row under the Fuel row, indented one step past the expense names:
  `Diesel €1.10 a litre, oil even`, or `oil short` or `oil plentiful`. The price goes through the game's currency, with
  cents.
- The window keeps its width. The row starts in the names column and runs on into the first year column, whose cell is
  blank on that row, so a long price never widens the names column. The year columns skip the row, so every amount
  stays on the line of its own expense.
- The row shows in every company's window, since one market price serves all companies.
- Built 2026-11-19 (jgrpp 458b7013cc): the row and its oil word. Oil reads short while the market's target
  factor is above 1.1, plentiful below 0.9, and even between. The window draws the row after its widgets, since
  each widget clips its drawing to itself.
