# Farm loss preview

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

Step 3 of [farm-fields.md](farm-fields.md), row R28. The user picked direction B on 2026-12-03.

## What it shows

- While a company drags the bulldozer or buy land, the fields the drag cuts off from their farm are tinted red, with
  one red outline round each cut-off patch. The dragged fields keep the drag's own highlight.
- The tooltip gives one line pair per farm under the drag:

```
Bakker farm loses 23 fields, 17 cut off
€46,000, output -18%
```

- With no field cut off the first line ends after the count. A farm that may close and loses every field reads
  "loses all N fields" with "the farm closes" in red in place of the output.
- Buy land shows the corridor lines first (each town, then the other land), then the farm lines. The bulldozer shows
  the farm lines only. The lines are the drag's measurement note (`SetMeasurementNote`), under its size, and show
  with the measure tooltips switched off too. A drag over neither houses nor fields adds none.
- The output drop is the average of `ScaleFarmRates`' rounding, each rate kept at 1 or more.
- Only in play, for the local company, in every toolbar's bulldozer and in buy land. The preview reruns only for a
  new area, a new Ctrl state or a new day, since buy land asks a test command per tile.

## One loss per drag

- A drag takes each farm's fields as one loss, the flood of all its dragged fields (`FarmLand::LostWith`). The first
  dragged field of a farm the drag clears pays `Price::ClearIndustry` per field lost and runs `LoseFarmFields` once,
  so the rates scale once. The farm's other dragged fields clear for nothing.
- `FarmDragTake` holds the losses for the length of `CmdClearArea` or `CmdPurchaseLandArea` and the field clear asks
  it first (`ClearDragField`). A test run and an execute run price the same, since in an execute run only the
  execute call marks a loss paid and the commands add the test call's cost.
- The corridor estimate opens a take priced apart, so its other land line leaves the fields out and the farm lines
  carry them. It lists only farms whose dragged field it reaches before the land limit.
- A one-tile clear keeps the single click rule: `Price::ClearIndustry` per field lost with that tile.
- The magic bulldozer lets a drag clear a farm's buildings, which closes the farm at once. A drag that reaches them
  before any of the farm's fields takes no loss: its fields clear as fields of no farm (`Price::ClearFields`) and the
  preview shows no line for the farm. A drag that reaches a field first takes the loss, then closes the farm.

## Limits

- The bulldozer preview ignores the clear limit (4096 tiles a burst by default), since the drag is never that long
  over a farm. Buy land's estimate stops at the land limit as the buy does.
- A test run counts every tile it clears or buys against the limit, a farm's free fields too, and stops after the
  last tile the execute reaches, so the Shift estimate prices the same tiles.
- A drag the limit stops after a farm's first field has paid the whole loss. The dragged fields it never reached are
  cut off with the rest and go back to grass.
