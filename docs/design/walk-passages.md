# Walk passages: footpath plots through blocks

Walks with no stop follow the stop zones' walk graph (slice 3 on
[walk-zones.md](walk-zones.md)), so the house behind yours is
a walk round the whole block. On the standing save that refuses 25% of home and work pairs within range, most of them up
to 5 tiles over the limit. The user, 2026-10-25, dropping automatic zebras: "real life works like that too, you don't
just walk over your neighbor's house to get anywhere. new art is fine. and i am happy to change the town generation to
help this a bit".

- Picked 2026-10-25: footpath plots. The town leaves a plot free every few houses along a long block and lays a footpath
  through it (user: "yeah please empty plots, that will help with high density too"). Archway houses dropped ("archway
  is too much, passages are enough"). Shorter blocks from the new town generation, with a footpath where a block ends at
  no street, are wanted too, detail later under the ring roads and districts item ("3 is nice too, more detail later").
- Order: after the walk graph build for walks with no stop, so the spacing is measured on the graph that ships.
- Measured 2026-10-26 on the standing save with the walk graph on peeps (`peeps_walkpairs passages`, uncommitted on
  jgrpp-walk branch walk-passages). Refused town work walks / grocery walks: none 30.9% / 7.2%. Every house walkable,
  the floor: 7.4% / 0.2%. Fixed rule, every Nth 1x1 house along a street, corners never: 8th takes 8.1% of 1x1 houses
  for 25.4% / 3.6%, 4th 15.8% for 21.1% / 2.6%, 3rd 20.9% for 19.2% / 1.6%. Need rule, one or two houses in a row
  between walkable tiles where the walk round is at least the gain longer than through, best first, spacing apart: gain
  4 spacing 4 takes 7.0% (7.4% of residents) for 23.5% / 2.5%, 6/6 3.3% for 26.5% / 4.1%, 3/3 14.2% for 20.2% / 1.7%.
  The need rule wins about twice the walks per house. Passages close at most half the gap to the floor on these crooked
  towns, the rest waits on ring roads and districts. The census runs 729 ms with none, 603 at need 4/4, since walks that
  get through stop searching early.
- Previews 2026-10-26: the need 4/4 plots cleared in
  Pradingtown and three Gemini looks in art/passages/ (`tools/walkzone_show/passage_looks.py`): hedges (slab path,
  low hedges, a lamp), walls (cobbles between knee-high white walls, a bench), green (pocket lawn, gravel path, a tree).
- Decided 2026-10-26: the need rule at gain 4, spacing 4. The residents it takes are fine (user: "the residents we
  'lose' can be added back in the form of town spread or higher density in some parts"), which falls to the ring roads
  and districts item. The tile is a town object like a statue, walkable, touched by no road or vehicle code. A new game
  lays passages before peeps move in, and a town lays one in place of a house it builds or renews on a plot the rule
  picks, never knocking down a house younger than its renewal age. The engine side is building on walk-passages with a
  placeholder look.
- Built 2026-10-26 (jgrpp 93a106fa7b, branch walk-passages, `XSLFI_PEEPS` v41; deep bays also plan v41, so whichever
  merges second takes v42). The need 4/4 rule as decided, placeholder look concrete ground. Added in review: where no walk
  round gets there within 12 tiles, an end that is no street must reach one, else the footpath leads nowhere; and only
  plain houses go (no church, stadium, park or hotel), protected houses kept. A house never goes on a footpath's end, so
  growth never closes one. New standing saves from seed 21, 1971-01, peeps build / walk build: footpath plots 0 / 1,420
  (6.5% of 21,685 1x1 houses), residents 373,529 / 348,333 (-6.7%), refused town work walks 26.2% / 20.6%, grocery walks
  4.3% / 3.3%, industry walks 26.3% / 22.9%, census 828 / 625 ms. Start pass on the 1024 map: 148 ms for 1,338 plots.
  Growth asks about 5 us a try (676 tries for 42 plots under `peeps_grow 30`), and towns held by sites or materials
  rarely try: 35 tries in 1950 on a new map, none in 4 months of the standing save. Peep cost per tick, peeps / walk:
  bench 35.6 / 33.8 us, old standing save 32-41 / 34-43 us (noise), new saves 38-47 / 34-42 us, fewer residents.
- Look, first round dropped (user: "it looks like it's walled off to outsiders and kinda looks like a private garden.
  i'd also make it look like a footpath somehow"). Wanted: open and walkable from every side. Second round
  (art/passages/look_paved, look_lawn, look_bollards), open on all sides with the blue continental footpath sign at the
  street ends: paved (the whole plot in pale slabs, a darker band through it), lawn (two crossing paths), bollards (a path
  between open grass verges, posts at the street ends). Picked 2026-10-26: lawn.
- Art 2026-10-26 (jgrpp 4f3b65e033, walk-passages): `tools/walkzone_show/footpath_art.py` sketches the lawn tile, the lamp, a bench
  per axis and the sign per path into art/passages/footpath/, and its cut ships as footpath.grf. The bench follows the
  walk axis, a sign stands right of a path's mouth on each side a street meets, and the map draws the plot as grass.
  Gemini redrew the sketch twice ($0.14). Picked try_0: a mown lawn brighter than the game's grass and cream slab paths,
  which stand apart from the grey roads, where try_1 and the sketch's grey paths read as road.
- Merged into peeps 2026-10-26 (jgrpp 5dda628c84, 3bdcaffe1d, 3554af6656) at `XSLFI_PEEPS` v41, so deep bays take v42.
  Sync test 16 months, play test and bench passed. Bench in turns with the build before (91f10ce700), 3 runs each beside
  another build: 8.08-8.24 s against 7.87-8.00 s, the start pass's one-off, and peep cost 45.9-47.0 us a tick against
  47.5-49.0 us.
- Shape (user, 2026-10-26: "the footpath works but can you make it a bit less... boring? looks too straiight with a
  cross shape. could be an x, a cross ending in a circle or whatever"). Previews in art/passages/footpath/<layout>/
  (main f235c11, $0.21): plaza (the cross meets a round paved centre with a flower bed), corners (paths from each
  corner to a lamp in the middle) and winding (an S path with curving branches, a tree and a bench in the bends).
  Picked 2026-10-26: a mix of plaza and winding, each passage one shape chosen from where it lies so both its plots
  match and nothing is saved. Every shape shares the shipped lamp, bench and sign, and the picked shapes get a Gemini
  redraw with the shipped art's cream slabs and bright lawn.
- Shape mix built 2026-10-26 (jgrpp d98527e8ab, main 23a762e). `GetFootpathShape` anchors on the plot before along the
  axis when that is a footpath of the same axis, else the plot, and hashes the anchor: 50.07% winding over a 1024 map
  (`TileHash` mixes in 16-tile blocks, so a town's passages would mostly match). The anchor rule needs passages kept
  apart, which `WALK_PASSAGE_SPACING` does. Removing a footpath redraws the plot after it, whose shape can change.
  Gemini redrew the grounds only, with the cross's drawn tile as the colour reference, 5 draws for $0.34: winding try_1,
  plaza try_4 (earlier tries scaled the tile up to fill an empty half or copied the guide's chequered bed).
  `footpath_art.py grf <checkout>` writes the mix: plaza ground, lamp, bench X and Y, sign X and Y, winding ground X and
  Y, tree. Feet: plaza lamp (4,12), benches (13,4) and (4,3); winding lamp X (15,3) Y (3,1), benches (4,5) and (5,12),
  tree X (3,3) Y (13,5). Signs as the cross.
- Every footpath sprite takes the road art's pixel look (user, 2026-10-28: "don't forget to also do the
  pixeling/weathering effects on any sprite you work on"). Lawn and path take OpenGFX's grass speckle, about 1 in 12
  path edge pixels grass over from 2x, and every 4x sprite is its 2x cut doubled, as the crossings'.
