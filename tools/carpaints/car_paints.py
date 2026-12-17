# /// script
# requires-python = ">=3.12"
# ///
"""The nine paints of private cars, built into car_paints.grf (docs/design/private-cars.md Paint).

  uv run tools/carpaints/car_paints.py <jgrpp dir>

Writes <jgrpp>/media/baseset/car_paints/car_paints.nfo and car_paints.grf, which jgrpp loads at SPR_CAR_PAINTS_BASE in
PAINTS' order. Each paint is a recolour sprite that swaps the company colour slots for its own 8 steps.
"""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

COMPANY_SLOTS = range(198, 206)
# Palette entries from dark to light. The game's CarPaint names them in this order.
PAINTS: dict[str, tuple[int, ...]] = {
	"ice": (156, 157, 214, 213, 213, 212, 211, 210),
	"silver": (17, 18, 19, 20, 21, 22, 23, 15),
	"wine": (70, 40, 41, 42, 43, 44, 45, 46),
	"navy": (198, 198, 198, 199, 200, 201, 202, 203),
	"petrol": (16, 154, 154, 155, 156, 157, 158, 159),
	"tangerine": (61, 62, 62, 185, 185, 186, 187, 188),
	"lemon": (64, 65, 66, 67, 51, 52, 68, 69),
	"lilac": (170, 171, 172, 172, 173, 174, 175, 176),
	"salmon": (74, 75, 76, 77, 165, 166, 167, 168),
}

NFO_HEADER = """// Written by tools/carpaints/car_paints.py, rerun it instead of editing.
// (Info version 32)
// Escapes: 2+ 2- 2< 2> 2u< 2u> 2/ 2% 2u/ 2u% 2* 2& 2| 2^ 2sto = 2s 2rst = 2r 2psto 2ror = 2rot 2cmp 2ucmp 2<< 2u>> 2>>
// Escapes: 71 70 7= 7! 7< 7> 7G 7g 7gG 7GG 7gg 7c 7C
// Escapes: D= = DR D+ = DF D- = DC Du* = DM D* = DnF Du<< = DnC D<< = DO D& D| Du/ D/ Du% D%
// Format: spritenum imagefile depth xpos ypos xsize ysize xrel yrel zoom flags
"""


def recolour_sprite(number: int, name: str, paint: tuple[int, ...]) -> str:
	"""A recolour sprite's nfo lines: a zero byte, then what each of the 256 palette entries turns into."""
	swaps = dict(zip(COMPANY_SLOTS, paint, strict=True))
	entries = [swaps.get(entry, entry) for entry in range(256)]
	rows = [" ".join(f"{value:02X}" for value in entries[start:start + 32]) for start in range(0, 256, 32)]
	return f"// {name}\n{number:5} * 257\t 00\n" + "".join(f"\t {row}\n" for row in rows)


def main(jgrpp: Path) -> None:
	source_dir = jgrpp / "media/baseset/car_paints"
	source_dir.mkdir(parents=True, exist_ok=True)
	sprites = [recolour_sprite(number, name, paint) for number, (name, paint) in enumerate(PAINTS.items())]
	(source_dir / "car_paints.nfo").write_text(NFO_HEADER + "".join(sprites))
	with tempfile.TemporaryDirectory() as work_dir:
		work = Path(work_dir)
		shutil.copytree(source_dir, work / "sprites")
		grfcodec = ["grfcodec", "-e", "-g", "2", "car_paints.grf"]
		encoded = subprocess.run(grfcodec, cwd=work, capture_output=True, text=True, stdin=subprocess.DEVNULL, timeout=60, check=False)
		if encoded.returncode != 0:
			raise SystemExit(f"grfcodec failed:\n{encoded.stdout}{encoded.stderr}")
		shutil.copy(work / "car_paints.grf", jgrpp / "media/baseset/car_paints.grf")
	print(f"{len(sprites)} paints")


if __name__ == "__main__":
	if len(sys.argv) != 2:
		raise SystemExit(__doc__)
	main(Path(sys.argv[1]).resolve())
