"""Builds the town set comparison page from the census logs of each run."""
import html
import os
from collections import defaultdict
from pathlib import Path

from PIL import Image

ROOT = Path(os.environ["TOWNSET_WORK"])
PAGE = ROOT / "page"
SETS = [("vanilla", "Vanilla houses"), ("itl", "ITL Houses 2.3"), ("cet", "Central European Towns 0.8.1")]
GROW = [("itl_grow", "ITL, faster growth"), ("cet_grow", "CET, faster growth")]

HOME = {
	"Small block of flats", "Town houses", "Old houses", "Cottages", "Houses", "Flats",
	"House", "Farm House", "Farm", "Multi Family Home", "Mansion", "Apartment Building",
}
NONE = {"Statue", "Fountain", "Park", "City Park"}


def role(name: str) -> str:
	if name in HOME:
		return "home"
	if name in NONE:
		return "none"
	return "work"


def census(run: str) -> dict:
	types, towns, town_roles = {}, {}, defaultdict(lambda: defaultdict(int))
	land = 0
	for line in (ROOT / run / "post" / "census.log").read_text().splitlines():
		f = line.split(",")
		if f[0] == "map":
			land = int(f[1])
		elif f[0] == "type":
			types[int(f[1])] = dict(pop=int(f[6]), buildings=int(f[7]), tiles=int(f[8]), total=int(f[9]), name=",".join(f[11:]))
		elif f[0] == "town":
			towns[int(f[1])] = dict(id=int(f[1]), pop=int(f[2]), tiles=int(f[4]), radius=int(f[5]), name=",".join(f[11:]))
		elif f[0] == "tt":
			town_roles[int(f[1])][role(types[int(f[2])]["name"])] += int(f[3])
	sums = defaultdict(lambda: defaultdict(int))
	for t in types.values():
		s = sums[role(t["name"])]
		s["people"] += t["total"]
		s["buildings"] += t["buildings"]
		s["tiles"] += t["tiles"]
	for tid, t in towns.items():
		t["residents"] = town_roles[tid]["home"]
		t["jobs"] = town_roles[tid]["work"]
	catalogue = {}
	for t in types.values():
		if t["buildings"] == 0:
			continue
		row = catalogue.setdefault(t["name"], dict(name=t["name"], role=role(t["name"]), pops=set(), buildings=0, people=0))
		row["pops"].add(t["pop"])
		row["buildings"] += t["buildings"]
		row["people"] += t["total"]
	ranked = sorted(towns.values(), key=lambda t: -t["pop"])
	tiles = sum(t["tiles"] for t in types.values())
	return dict(
		towns=ranked, land=land, tiles=tiles, home=sums["home"], work=sums["work"],
		catalogue=sorted(catalogue.values(), key=lambda r: ({"home": 0, "work": 1, "none": 2}[r["role"]], -r["people"])),
	)


def fmt(n: float) -> str:
	return f"{n:,.0f}"


def prepare_images(run: str, data: dict) -> tuple[str, str]:
	"""Crops the largest town's shot, copies the minimap, and returns their page paths."""
	(PAGE / "img").mkdir(parents=True, exist_ok=True)
	top = data["towns"][0]
	shot_src = ROOT / run / "post" / "screenshot" / f"{run}_town{top['id']}.png"
	shot_dst = f"img/{run}_town.png"
	Image.open(shot_src).convert("RGB").crop((260, 150, 1660, 1050)).quantize(colors=256).save(PAGE / shot_dst, optimize=True)
	map_dst = f"img/{run}_minimap.png"
	Image.open(ROOT / run / "post" / "screenshot" / f"{run}_minimap.png").convert("RGB").quantize(colors=128).save(PAGE / map_dst, optimize=True)
	return shot_dst, map_dst


def stats_rows(runs: list[tuple[str, str]], data: dict) -> str:
	def row(label: str, values: list[str], note: str = "") -> str:
		cells = "".join(f"<td>{v}</td>" for v in values)
		note_html = f'<span class="note">{note}</span>' if note else ""
		return f"<tr><th scope=\"row\">{label}{note_html}</th>{cells}</tr>"

	d = [data[r] for r, _ in runs]
	rows = [
		row("Population, as the game counts it", [fmt(x["home"]["people"] + x["work"]["people"]) for x in d]),
		row("Residents, in homes", [fmt(x["home"]["people"]) for x in d]),
		row("Jobs, in workplaces", [fmt(x["work"]["people"]) for x in d]),
		row("Jobs per resident", [f"{x['work']['people'] / x['home']['people']:.2f}" for x in d], "Real countries sit near 0.5"),
		row("People per home tile", [f"{x['home']['people'] / x['home']['tiles']:.1f}" for x in d], "A real house holds 3 to 6"),
		row("Jobs per workplace tile", [f"{x['work']['people'] / max(1, x['work']['tiles']):.1f}" for x in d]),
		row("Towns", [fmt(len(x["towns"])) for x in d]),
		row("Land under buildings", [f"{100 * x['tiles'] / x['land']:.1f}%" for x in d]),
		row("Largest town", [f"{fmt(x['towns'][0]['pop'])}, radius {x['towns'][0]['radius']}" for x in d]),
		row("Median town", [fmt(x["towns"][len(x["towns"]) // 2]["pop"]) for x in d]),
	]
	head = "".join(f"<th scope=\"col\">{html.escape(name)}</th>" for _, name in runs)
	return f"<thead><tr><th></th>{head}</tr></thead><tbody>{''.join(rows)}</tbody>"


def catalogue_table(rows: list[dict]) -> str:
	body = []
	for r in rows:
		pops = " to ".join(str(p) for p in sorted({min(r["pops"]), max(r["pops"])}))
		body.append(
			f'<tr><td><span class="chip {r["role"]}">{r["role"]}</span></td><td>{html.escape(r["name"])}</td>'
			f'<td class="num">{pops}</td><td class="num">{fmt(r["buildings"])}</td><td class="num">{fmt(r["people"])}</td></tr>'
		)
	return (
		'<table class="cat"><thead><tr><th>Role</th><th>Building</th><th class="num">Each</th>'
		f'<th class="num">Built</th><th class="num">People</th></tr></thead><tbody>{"".join(body)}</tbody></table>'
	)


def main() -> None:
	runs_all = SETS + [g for g in GROW if (ROOT / g[0] / "post" / "census.log").exists()]
	data = {run: census(run) for run, _ in runs_all}
	images = {run: prepare_images(run, data[run]) for run, _ in runs_all}

	tabs, panels = [], []
	for i, (run, name) in enumerate(runs_all):
		top = data[run]["towns"][0]
		selected = "true" if i == 1 else "false"
		tabs.append(f'<button role="tab" id="tab-{run}" aria-controls="panel-{run}" aria-selected="{selected}">{html.escape(name)}</button>')
		hidden = "" if i == 1 else " hidden"
		panels.append(
			f'<figure role="tabpanel" id="panel-{run}" aria-labelledby="tab-{run}"{hidden}>'
			f'<figcaption><b>{html.escape(top["name"])}</b><span>population {fmt(top["pop"])}</span>'
			f'<span class="home-t">residents {fmt(top["residents"])}</span><span class="work-t">jobs {fmt(top["jobs"])}</span>'
			f'<span>radius {top["radius"]} tiles</span></figcaption>'
			f'<div class="shot"><img src="{images[run][0]}" alt="{html.escape(top["name"])}, largest town with {html.escape(name)} after 20 years" width="1400" height="900"></div>'
			"</figure>"
		)

	minimaps = "".join(
		f'<figure class="mini"><img src="{images[run][1]}" alt="Whole map with {html.escape(name)}" width="512" height="512">'
		f'<figcaption>{html.escape(name)}<span>{100 * data[run]["tiles"] / data[run]["land"]:.1f}% of land</span></figcaption></figure>'
		for run, name in runs_all
	)

	grow_runs = [g for g in GROW if g[0] in data]
	grow_table = f'<div class="scroll"><table class="stats">{stats_rows(grow_runs, data)}</table></div>' if grow_runs else ""

	catalogues = "".join(
		f'<section class="catcol"><h3>{html.escape(name)}</h3>{catalogue_table(data[run]["catalogue"])}</section>'
		for run, name in SETS
	)

	page = (ROOT / "template.html").read_text()
	page = page.replace("{{STATS}}", stats_rows(SETS, data))
	page = page.replace("{{TABS}}", "".join(tabs)).replace("{{PANELS}}", "".join(panels))
	page = page.replace("{{MINIMAPS}}", minimaps).replace("{{GROW}}", grow_table)
	page = page.replace("{{CATALOGUES}}", catalogues)
	(PAGE / "index.html").write_text(page)
	for p in sorted((PAGE / "img").iterdir()):
		print(p.name, p.stat().st_size // 1024, "KB")


if __name__ == "__main__":
	main()
