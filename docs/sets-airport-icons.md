# Airport toolbar icons

How the modular airport's six toolbar icons are guided, drawn, restyled, checked and cut. Split from
[sets-airport.md](sets-airport.md), which holds the rest of the airport art.

## Toolbar icons

- Generated, never code-drawn as final art (user, 2026-11-17: code-drawn icons looked too small and plain beside the
  stock bomb). Each is 20 by 20 with a dark outline, like the base game's. The runway carries a plane lifting off and
  the stand a parked one (the user's pick B, docs/ui/airport-tool.md Toolbar icons round).
- The stock look, measured on the base game's toolbar icons (`preview` prints both): body lightness about 41 of 100,
  spread 15, Lab chroma 17, and about 0.64 of side by side pixel pairs on one surface differ by more than 3 in
  lightness. They read muted and gritty, every pixel a little off its neighbours.
- Layouts fix what each icon shows (user, 2026-11-18: "i can't tell at all which is the runway and the taxiway").
  Seedream's own sheets drew both as asphalt slabs. `airport_icon_layouts.py` code-draws five layouts in 2:1
  isometric on the 20 pixel grid, and the hangar comes from a Seedream `draw` sheet (`HANGAR`):
  - runway: a long low slab across the button, plain asphalt with white centre dashes and threshold bars, a small
    plane climbing just above its far end.
  - taxiway: a wide slab bending in an L with a yellow centre line.
  - terminal: a long low hall across the back, its long front all glass under a company band, a small plane
    parked before it, facing the other way from the stand's.
  - stand: a low concrete pad block with a yellow box and lead-in line round a small parked plane.
  - fuel farm: two round tanks with a company band on a low pad.
- The planes stay small, so the slab and the pad carry the runway and the stand. With a big plane on both, blind
  readers told them apart only by the ground under it and gave the runway 3 of 5 in 9 of 12 reads, and the
  style reader called the big white planes out of family with the stock icons' chunky blocks.
- `guide` lays them on blue as 32 pixel blocks, company parts in magenta. `refine` has Seedream redraw that as pixel
  art on the same grid (`redraw.png`). `restyle` reads the redraw back, tones its body to the stock icons' lightness,
  steps `TEXTURE` of its pixels a shade along their ramp and has Gemini redraw it beside the stock reference with
  `RESTYLE_PROMPT`: three hard shades lit from the upper left, real materials, warm greys, not cartoon. Seedream
  stayed too clean and saturated for this step. Gemini keeps each shape the guide draws, so a new shape goes into
  the guide: two restyles asked for a thin tower stem and both kept the guide's round tower.
- Two blind checks before the user sees a set (user, 2026-11-18). `check` writes `legibility.png`, the six shuffled
  and numbered as the game draws them at the user's 175 per cent, 20 pixel icons on 37 pixel buttons, since sprites
  keep normal zoom below 200 per cent. It also writes `style.png`, the set under the stock icons. Two fresh agents
  each read `legibility.png` once with no zoom, describe each button before naming it and score it 1 to 5 on its own,
  so they cannot name by elimination. A set passes when both name all six, each at 3 or more. The same reader given
  six stock road toolbar icons at that size named four, swapped the depot and the tunnel and scored the bus and lorry
  stations 2, so at game size it gives few 4s even to icons players know. One more agent scores the sets 1 to 5
  against the stock icons, both enlarged 4 times, and ranks them. A pick can take each icon from a different restyle
  (`RESTYLES`), and `restyle` given picks redraws their mix into one look.
- The pick (2026-11-19): `restyle_a.png` for four icons, `restyle_b.png` for the hangar, the only restyle whose
  door kept its company trim, and `restyle_c.png` for the terminal. The first cut read lightness 48, spread 16, chroma
  10, flicker 0.54, and the style reader ranked it first of four at 3.5. At game size both readers named all six, 7 of
  12 scores were 4 or more, and none mixed up the runway and the taxiway. `restyle_a.png` is a restyle of a mix,
  which took an older restyle's icons and the runway and stand of an older redraw.
- The terminal (user, 2026-11-19: "everything's good except for the terminal"). A hall with a control tower scored 2
  and 3, seen as a block with a chimney. Before any drawing, blind readers screened guides at game size beside the
  five finished icons: a jet bridge, a nose at the glass or tail fins over the roof read as stand, marker or flags,
  and every hall with a plane scored 2 or 3, while readers asked for a glass front or a tower. `restyle_c.png` is a
  restyle of the mix with the terminal of `redraw.png`, the Seedream redraw of the current guide. Both readers named
  all six with the terminal at 3, and the style reader gave it 3 of 5, its warm roof the brightest patch in the row.
  A restyle with a blue grey roof styled 4 but read 2, too close to the hangar. The cut reads lightness 51.
- `cut` reads the picks back one game pixel per block (`gemini_cut.fit_grid`) into `icons.png`. Background is the
  bluish pixels joined side by side to the cell's border, so an enclosed edge light stays drawn and blue never leaks
  in through a diagonal outline step. Gemini blends the outline into the blue: such a near-black bluish edge pixel
  turns outline beside the icon's body and background outside the outline. Company parts go by Lab hue 312 to 345
  (`COMPANY_HUES`), since Gemini shades magenta from plum to lilac. They go to the company slots by lightness (blue
  on a button), teal glass to slots 155 to 161 (the buildings' glass ramp, 96 to 103, reads mint at this size), the
  rest to the nearest plain slot. The same texture then runs on the cut. It spares the outline and never moves a pixel
  between company, glass and plain.
- The runway asks for mid grey asphalt, since a dark one read as a black blob under the plane.
