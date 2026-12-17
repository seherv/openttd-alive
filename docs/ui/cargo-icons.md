# Cargo icons (picked and built 2026-12-16)

Every cargo has one outlined object, drawn like the toolbar icons. Meat is a steak with a rim and streaks of fat, as the
user asked, not a ham. The 32 older icons came from three sources, were 5 to 10 pixels high, and mixed outlined, blurred
and flat art. Scrapped: a load (crates and drums, where foods all turn into the same crate) and a sign plate.

`tools/cargoicons/cargo_icons.py` draws them on Gemini. `art/cargo_icons/drawn/` holds the pictures, and `cut` writes the
cuts beside it and the set's sheets in `industryset/gfx/`. `industryset/src/cargos.pnml` places them, the ten default
cargos included.

## Size beside text

- The sizes are 9, 18 and 36 pixels, at half, normal and double zoom. A text line is 10 pixels high at 100% and 18 at the
  user's 175%.
- `GetCargoIconRowZoom` is the one rule: beside text an icon takes the largest size no taller than the line. Lists, rows,
  waiting cargo and the line window all use it. The recipe strip does too, but never goes under 18 pixels, where its
  pictures stand with no names beside them. One size up read as huge (user, 2026-12-16).
- In the industry window's rows the name starts one word space after its icon. The wider `hsep_wide` read as a hole (user,
  2026-12-16). Drop-down lists and order rows keep a similar small gap, `hsep_normal`.
- An icon over a vehicle (Ctrl and Shift held) is one zoom step smaller than the interface, since it sits on a vehicle.
- A station row shows one icon for each 10 units waiting, side by side.
- The game shows the full colours with `support8bpp = no`, the default. The 18 pixel sheet in the 256 game colours is the
  fallback.

## Keeping the detail

The user's condition was that shrinking must not throw detail away. Three rules in the tool's `shrink`:

- Each pixel reads its whole part of the picture and leans to what differs from its surroundings, so a drum's ribs or a
  glint survive. The first cut read one dot per pixel and lost them.
- The icon keeps its drawn colours (32 bit sprites). The first cut forced them onto the game's 256 colours with added
  grain, which shifted the bread and cheese and left specks.
- A one pixel outline is redrawn at each size. A part too thin to hold colour between outlines keeps its own colour.

Drawings use few thick shapes, since a thin feeler or a fine thread is gone at 18 pixels whatever the shrink does. Round
lumps read as berries or potatoes in the blind reads, so coal and iron ore sit in a mine cart and logs show their length.
