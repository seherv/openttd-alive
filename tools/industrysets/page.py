# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "pillow"]
# ///
"""Builds the industry set scouting page: pictures of candidate industries by town need, and how each set covers the needs.

Run with `INDSETS_WORK=<dir> uv run page.py`. Pictures download once into <dir>/raw, the page goes to <dir>/site.
"""
import html
import os
from dataclasses import dataclass
from pathlib import Path

import httpx
from PIL import Image
import bugfarm
import greenhouse

HERE = Path(__file__).parent
WORK = Path(os.environ["INDSETS_WORK"])
RAW = WORK / "raw"
SITE = WORK / "site"
SIMUTRANS_BACKGROUND = (231, 255, 255)
OPENTTD_BLUE = (0, 0, 255)


@dataclass(frozen=True)
class Picture:
	key: str
	title: str
	source: str
	ready: str  # ready, convert, dev, concept
	scale: str  # x2, x4, x8, x1, x23 (two thirds), fit
	note: str
	crop: tuple[int, int, int, int] | None = None  # left, top, right, bottom in the downloaded file


@dataclass(frozen=True)
class Need:
	anchor: str
	name: str
	intro: str
	pictures: list[Picture]


FIRS_FAMILY = "FIRS family"
SHARED = "The same art ships in FIRS 5, XIS, AXIS and CZIS."
MOCKUP = "Mockup on FIRS art"

NEEDS = [
	Need("bread", "Bread", "Flour mills and bakeries. Released OpenTTD sets end every food chain in one generic FOOD cargo, so bread as its own cargo only exists in FIRS 6 work in progress and the AuzInd farm plans.", [
		Picture("axis_flour_mill", "Flour mill", FIRS_FAMILY, "ready", "fit", "Grain into flour (BAKE). " + SHARED),
		Picture("firs_commercial_bakery", "Commercial bakery, sprites in progress", "FIRS 6 dev", "dev", "x2", "Flour, fruit, additives and packaging into FOOD. Its docs page still says not drawn yet."),
		Picture("gist_flour_mill", "Flour mill", "GIST", "ready", "x2", "Part of the Food Industries extension."),
		Picture("p128_grain_mill", "Grain mill", "Simutrans pak128", "convert", "x1", "Grain into flour."),
		Picture("p128_bakery", "Bakery", "Simutrans pak128", "convert", "x1", "A 3 by 3 bakery that takes flour."),
		Picture("brit_bakery", "Bakery in a terraced row", "Simutrans pak128.Britain", "convert", "x1", "A town shop that takes flour, in 1750 and 1840 versions."),
		Picture("c192_bakery", "Bakery", "Simutrans pak192.Comic", "convert", "x23", "One of three regional bakeries in the bread chain."),
	]),
	Need("milk", "Milk", "Dairy farms and dairies are common. The FIRS family turns milk into generic FOOD, GIST into butter and cheese.", [
		Picture("axis_dairy_farm", "Dairy farm", FIRS_FAMILY, "ready", "fit", "Livestock and milk (MILK). " + SHARED),
		Picture("axis_dairy", "Dairy", FIRS_FAMILY, "ready", "fit", "Milk into FOOD. " + SHARED),
		Picture("firs_dairy", "Dairy, sprite sheet", "FIRS source", "ready", "x2", "The raw sheet the dairy is drawn from, in the FIRS repository."),
		Picture("gist_dairy", "Dairy", "GIST", "ready", "x2", "Milk into butter and cheese."),
		Picture("airs_dairy", "Dairy, sprite sheet", "AIRS", "ready", "x2", "A FIRS 4 fork with era-based economies."),
		Picture("p128_cow_farm", "Cow farm", "Simutrans pak128", "convert", "x1", "Barns and sheds for a dairy herd."),
		Picture("p128_dairy", "Dairy", "Simutrans pak128", "convert", "x1", "Takes milk."),
		Picture("brit_dairy", "Dairy", "Simutrans pak128.Britain", "convert", "x1", "Brick dairy buildings."),
		Picture("c192_cows", "Cow sheds", "Simutrans pak192.Comic", "convert", "x23", "Makes milk and cattle."),
	]),
	Need("soy", "Soy and plant milk", "Soy only exists as a crop. No set has a tofu plant, a soy milk plant or any plant milk, so that part of the chain needs new art.", [
		Picture("axis_food_processor", "Food processing plant", FIRS_FAMILY, "ready", "fit", "Beans and fruit into FOOD and edible oil. XIS names the beans Soy, the others call them Beans (BEAN). " + SHARED),
		Picture("axis_arable_farm", "Arable farm", FIRS_FAMILY, "ready", "fit", "In FIRS 5 Tropic Basic it grows beans, which the cargo text calls soybeans, plus grain."),
		Picture("ecs_foodplant", "Food plant", "ECS Agricultural", "ready", "x2", "Cereals, fruit and oil seeds into FOOD."),
		Picture("hrt_soybeans", "Soybeans cargo icon", "OpenHRT Estrogen", "ready", "x8", "This set has a Soy Farm (SOYB), but its industries still use vanilla placeholder art."),
	]),
	Need("protein", "Protein", "Meat and fish are everywhere. Eggs only appear as planned cargos and chicken art: a chicken run on the FIRS farm, pak128's chicken farm and the AuzInd poultry shed. No set anywhere has insects. The nearest thing is a pak192.Comic apiary.", [
		Picture("xis_stockyard", "Stockyard", FIRS_FAMILY, "ready", "fit", "Livestock into FOOD. XIS calls it the Abattoir. " + SHARED),
		Picture("axis_orchard_piggery", "Orchard and piggery", FIRS_FAMILY, "ready", "fit", "Fruit and pigs."),
		Picture("axis_herding_coop", "Herding co-op", "AXIS", "ready", "fit", "Farm supplies straight into FOOD."),
		Picture("firs_farm", "Chicken run", "FIRS source", "ready", "x4", "A tile from the FIRS mixed farm. FIRS has no poultry industry or egg cargo, but this is ready-made art for one.", (430, 10, 494, 62)),
		Picture("firs_farm", "Mixed farm, sprite sheet", "FIRS source", "ready", "x2", "The whole farm sheet: barns, silos, the chicken run, and pig and cattle pens."),
		Picture("axis_fish_farm", "Fish farm", FIRS_FAMILY, "ready", "fit", "Fish pens on the coast."),
		Picture("gist_animal_farm", "Animal farm", "GIST", "ready", "x2", "Milk and livestock for the dairy and meatpacking plant."),
		Picture("gist_stockyard", "Stockyard", "GIST", "ready", "x2", "Copied from FIRS."),
		Picture("ecs_animalfarm", "Animal farm", "ECS Agricultural", "ready", "x2", "One of its layouts is a chicken farm, though it makes livestock."),
		Picture("ecs_tinning", "Tinning factory", "ECS Agricultural", "ready", "x2", "Livestock, fish and steel into FOOD."),
		Picture("oi_meat_works_v2", "Meat and leather works, source art", "Open Industries", "ready", "fit", "AI-generated source art, which the set scales down to sprites."),
		Picture("auz_farms2", "Auz Farming farms", "AuzInd farm plans", "concept", "fit", "GarryG's unreleased farm set: a poultry shed with chickens, pig pens, sheep, cattle, market garden rows, a vineyard and a fish pond. Planned cargos include EGGS and FOWL."),
		Picture("auz_farms_wip", "Auz Farming, work in progress", "AuzInd farm plans", "concept", "x2", "From the April 2025 post in the AuzInd thread."),
		Picture("p128_chicken_farm", "Chicken farm", "Simutrans pak128", "convert", "x1", "Long sheds that would suit an egg farm. In pak128 it makes meat and fertiliser."),
		Picture("p128_meat_plant", "Meat packing plant", "Simutrans pak128", "convert", "x1", ""),
		Picture("p128_cannery", "Cannery", "Simutrans pak128", "convert", "x1", ""),
		Picture("p128_fish_pond", "Fish pond", "Simutrans pak128", "convert", "x1", "Makes fish."),
		Picture("brit_slaughterhouse", "Slaughterhouse", "Simutrans pak128.Britain", "convert", "x1", ""),
		Picture("brit_butchery", "Butcher's shop", "Simutrans pak128.Britain", "convert", "x1", "A terraced town shop."),
		Picture("brit_fishmongers", "Fishmonger's", "Simutrans pak128.Britain", "convert", "x1", "A terraced town shop."),
		Picture("c192_slaughter", "Slaughterhouse", "Simutrans pak192.Comic", "convert", "x23", "Feeds a sausage maker in the same set."),
		Picture("c192_apiary", "Apiary", "Simutrans pak192.Comic", "convert", "x23", "Bees making honey and wax. The closest thing to an insect farm found anywhere."),
	]),
	Need("vegetables", "Vegetables", "Vegetables as a cargo exist only in OTIS, FIRS 6 work in progress and the AuzInd plans. pak128.Britain has the fullest set of buildings for them, but Simutrans art looks out of place in OpenTTD, so our greenhouse gets Gemini art (Greenhouse looks above).", [
		Picture("axis_farm", "Mixed farm", "AXIS", "ready", "fit", "Fields beside the farm buildings."),
		Picture("axis_fruit_plantation", "Fruit plantation", "XIS, AXIS", "ready", "fit", "Fruit only."),
		Picture("ecs_farm", "Farm", "ECS Agricultural", "ready", "x2", "Cereals and fibre crops."),
		Picture("ecs_fruit", "Fruit plantation", "ECS Agricultural", "ready", "x2", "Fruit and oil seeds."),
		Picture("otis_cargo_flow", "One-tile industries in game", "OTIS", "ready", "fit", "Its Farming Lands make vegetables and potatoes as cargos, on one generic tile you dress yourself."),
		Picture("brit_arable_farm", "Arable farm house", "Simutrans pak128.Britain", "convert", "x1", "Makes vegetables, with vegetable field tiles."),
		Picture("brit_greenhouse", "Greenhouse", "Simutrans pak128.Britain", "convert", "x1", "A decorative building there, and good art for a greenhouse industry."),
		Picture("brit_greengrocers", "Greengrocer's", "Simutrans pak128.Britain", "convert", "x1", "Takes fruit and vegetables."),
		Picture("brit_market", "Market", "Simutrans pak128.Britain", "convert", "x1", "Takes fruit, vegetables, meat and fish."),
		Picture("c192_market", "Farmers' market", "Simutrans pak192.Comic", "convert", "x23", ""),
	]),
	Need("fuel", "Fuel", "Petrol stations are easy to find. In FIRS 5 only In A Hot Country has one.", [
		Picture("axis_petrol_pump", "Petrol station", FIRS_FAMILY, "ready", "fit", "Takes FOOD, goods and petroleum fuels (PETR). " + SHARED),
		Picture("firs_petrol_pump", "Petrol station, sprite sheet", "FIRS source", "ready", "x2", ""),
		Picture("airs_petrol_pump", "Petrol pump, sprite sheet", "AIRS", "ready", "x2", ""),
		Picture("airs_fuel_depot", "Fuel depot, sprite sheet", "AIRS", "ready", "x2", ""),
		Picture("gist_petrol_station", "Petrol station", "GIST", "ready", "x2", "Stockpiles petrol."),
		Picture("oi_fuel_station_v2", "Fuel station, source art", "Open Industries", "ready", "fit", "AI-generated source art."),
		Picture("ecs_petrol_1x1", "Petrol station house", "ECS Houses", "ready", "x2", "A town house that takes petrol."),
		Picture("ecs_petrol_2x1", "Larger petrol station house", "ECS Houses", "ready", "x2", ""),
		Picture("ecs_refinery", "Oil refinery", "ECS Chemical", "ready", "x2", "Oil into petrol."),
		Picture("firs_oil_refinery", "Oil refinery, sprite sheet", "FIRS source", "ready", "x2", ""),
		Picture("p128_fuel_station", "Modern fuel station", "Simutrans pak128", "convert", "x1", "Takes gasoline and ethanol."),
		Picture("brit_petrol", "Petrol station", "Simutrans pak128.Britain", "convert", "x1", "1910 and 1925 versions exist."),
		Picture("c192_tankstelle", "Petrol station", "Simutrans pak192.Comic", "convert", "x23", ""),
	]),
	Need("medical", "Medical supplies", "No OpenTTD set has a medical supplies cargo or a hospital building. pak128.Britain has a full pharmaceuticals chain from factory to chemist.", [
		Picture("gist_pharma", "Pharmaceutical plant", "GIST", "ready", "x2", "Chemicals into goods, so it needs a medical cargo of our own."),
		Picture("hrt_vials", "Vials cargo icon", "OpenHRT Estrogen", "ready", "x8", "Its pharmaceutical plant, pharmacy and clinic use vanilla placeholder art."),
		Picture("brit_pharma", "Pharmaceutical factory", "Simutrans pak128.Britain", "convert", "x1", "Vegetables into pharmaceuticals, a real medical cargo."),
		Picture("brit_chemist", "Chemist's shop", "Simutrans pak128.Britain", "convert", "x1", "Takes pharmaceuticals."),
		Picture("brit_hospital", "Modern hospital", "Simutrans pak128.Britain", "convert", "x1", "A decorative attraction there."),
		Picture("c192_hospital", "Hospital", "Simutrans pak192.Comic", "convert", "x23", "Takes patients, not supplies."),
		Picture("c192_doctor", "Doctor's house", "Simutrans pak192.Comic", "convert", "x23", "Sends patients to the hospital."),
	]),
	Need("shops", "Town shops", "Where groceries end up. A grocery store that takes several food cargos is the piece the needs design leans on most.", [
		Picture("axis_general_store", "General store", FIRS_FAMILY, "ready", "fit", "Takes FOOD, goods and alcohol. " + SHARED),
		Picture("axis_food_market", "Food market", "XIS, AXIS", "ready", "fit", "Takes FOOD and fruit."),
		Picture("airs_food_market", "Food market, sprite sheet", "AIRS", "ready", "x2", ""),
		Picture("gist_general_store", "General store", "GIST", "ready", "x2", "Takes FOOD."),
		Picture("gist_department_store", "Department store", "GIST", "ready", "x2", "Takes goods."),
		Picture("gist_hotel", "Hotel", "GIST", "ready", "x2", ""),
		Picture("oi_food_market", "Food market, source art", "Open Industries", "ready", "fit", "A town house that takes food. AI-assisted art."),
		Picture("oi_department_store", "Department store, source art", "Open Industries", "ready", "fit", "A town house. AI-assisted art."),
		Picture("oi_town_buildings", "Its town houses as sprites", "Open Industries", "ready", "x2", "Food market, department store and office at game scale."),
		Picture("p128_supermarket", "Supermarket", "Simutrans pak128", "convert", "x1", "Takes food, canned food and beer."),
		Picture("p128_shopping_mall", "Shopping mall", "Simutrans pak128", "convert", "x1", ""),
		Picture("brit_supermarket_1960", "Supermarket, 1960", "Simutrans pak128.Britain", "convert", "x1", "Takes meat, flour, pharmaceuticals, fish, fruit and vegetables."),
		Picture("brit_supermarket_1980", "Supermarket, 1980", "Simutrans pak128.Britain", "convert", "x1", ""),
		Picture("c192_supermarkt", "Supermarket", "Simutrans pak192.Comic", "convert", "x23", ""),
		Picture("frid_3", "Fridaemon's Objects", "Fridaemon's Objects", "ready", "fit", "Supermarkets, hypermarkets, shops and restaurants as decoration. They take no cargo, and the supermarkets carry real brand names."),
		Picture("frid_5", "Fridaemon's Objects, earlier release", "Fridaemon's Objects", "ready", "fit", ""),
	]),
]

YES, PART, NO, UNKNOWN = "yes", "part", "no", "?"
BUG_FARM = Need("bugfarm", "Bug farm looks", "Mockups for our own set's bug farm, a shed that turns grain or soy into protein. They all use the FIRS frozen food plant shed. The cricket and the cages are quick drawings of the idea, not final art.", [
	Picture("bugfarm_roofcricket", "Cricket on the roofs", MOCKUP, "mockup", "x2", "Current candidate. Dull gray sheds with a pale yellow cricket painted on each roof, plus two tall fly cages with flies on the mesh."),
	Picture("bugfarm_plain", "Plain shed", MOCKUP, "mockup", "x2", "The FIRS shed as it ships, for comparison."),
	Picture("bugfarm_mascot", "Giant cricket on the roof", MOCKUP, "mockup", "x2", "One small new sprite, a cricket statue on the front shed. Says bugs at a glance."),
	Picture("bugfarm_green", "Green sheds", MOCKUP, "mockup", "x2", "No new art, the shed's brown palette slots swapped for green. Tells the farm apart but does not say bugs on its own."),
	Picture("bugfarm_cages", "Fly cages", MOCKUP, "mockup", "x2", "One new tile of netted breeding cages with flies on the mesh, as soldier fly farms use. Closest to the real thing, least obvious from afar."),
])

GREENHOUSE = Need("greenhouse", "Greenhouse looks", "Mockups for our own set's greenhouse, which grows vegetables near towns with no input. The packhouse is the FIRS frozen food plant shed and the growing tiles are quick drawings. The picked look goes to Gemini as the layout reference, as the bug farm did. In each look one growing tile sprite repeats on all three tiles.", [
	Picture("greenhouse_tunnels", "Polytunnels", MOCKUP, "mockup", "x2", "Picked. Two white plastic tunnels per tile with dark open ends. Gemini's redraw is cut into sprites in art/greenhouse."),
	Picture("greenhouse_venlo", "Glass hall", MOCKUP, "mockup", "x2", "Narrow glass spans side by side, as in Dutch greenhouses. The tile blocks join into one big hall."),
	Picture("greenhouse_glasshouses", "Glasshouses", MOCKUP, "mockup", "x2", "One glasshouse per tile on a low brick plinth, with tomato plants showing through the glass. Smaller and older looking."),
])

COLUMNS = ["Bread", "Dairy", "Soy", "Meat, fish", "Eggs", "Insects", "Vegetables", "Fuel", "Medical"]


@dataclass(frozen=True)
class Cell:
	mark: str
	note: str = ""


@dataclass(frozen=True)
class IndustrySet:
	anchor: str
	name: str
	kind: str
	version: str
	author: str
	licence: str
	size: str
	summary: str
	links: list[tuple[str, str]]
	cells: list[Cell]
	extra: list[str]  # picture keys shown on the set card


def row(*cells: Cell) -> list[Cell]:
	assert len(cells) == len(COLUMNS)
	return list(cells)


N = Cell(NO)
SETS = [
	IndustrySet("firs5", "FIRS 5", "OpenTTD", "5.2.0", "andythenorth", "GPL 2", "86 industries, 96 cargos over 5 economies",
		"Economies Temperate Basic, Arctic Basic, Tropic Basic, In A Hot Country and Steeltown, any of them in any climate. The basic economies are simple, Steeltown is deep heavy industry. FIRS 4.16 has the same economies with fewer cargos.",
		[("BaNaNaS", "https://bananas.openttd.org/package/newgrf/f1250009"), ("Docs", "https://grf.farm/firs/5.2.0/html/get_started.html"), ("Forum", "https://www.tt-forums.net/viewtopic.php?t=41607"), ("Source", "https://github.com/andythenorth/firs")],
		row(Cell(NO, "Generic FOOD only"), Cell(YES, "Temperate Basic: dairy farm and dairy"), Cell(PART, "Tropic Basic beans into FOOD"), Cell(YES, "Stockyard, fishing harbour"), Cell(PART, "Chicken run tile on the farm, no egg cargo"), N, N, Cell(PART, "In A Hot Country only"), N), []),
	IndustrySet("firs6", "FIRS 6 work in progress", "OpenTTD", "main branch", "andythenorth", "GPL 2", "72 industries in the new economy",
		"Unreleased. Its Mild Mild West economy splits food into flour, meat, vegetables, frozen food and more. Many of its industries are not drawn yet. A pharmaceuticals cargo is defined but no industry uses it.",
		[("Source", "https://github.com/andythenorth/firs")],
		row(Cell(YES, "Grain mill and commercial bakery (BAKE)"), Cell(YES), N, Cell(YES, "MEAT, FISH"), N, N, Cell(YES, "Produce packer (VEG_)"), Cell(PART, "Refinery, no petrol station in that economy"), Cell(NO, "Cargo defined, unused")), []),
	IndustrySet("xis", "XIS", "OpenTTD", "0.6.2", "EmperorJake", "GPL 2", "83 industries, 62 cargos",
		"One huge economy mixing every climate, forked from FIRS 3. Superseded by AXIS. Already downloaded here.",
		[("BaNaNaS", "https://bananas.openttd.org/package/newgrf/4a448807"), ("Forum", "https://www.tt-forums.net/viewtopic.php?t=87443"), ("Source", "https://github.com/EmperorJake/XIS")],
		row(Cell(PART, "Flour mill into FOOD"), Cell(YES), Cell(YES, "BEAN, named Soy"), Cell(YES), N, N, N, Cell(YES), N), []),
	IndustrySet("axis", "AXIS", "OpenTTD", "2.3.1", "EmperorJake", "GPL 2", "91 industries, 64 cargos",
		"Successor to XIS, forked from FIRS 4.4. Economies Extreme Classic, Steel City and Tropical Paradise. Recommends JGR. Uses all 64 cargo slots, so it cannot share a game with other cargo sets.",
		[("BaNaNaS", "https://bananas.openttd.org/package/newgrf/4a4b8808"), ("Forum", "https://www.tt-forums.net/viewtopic.php?t=87443"), ("Source", "https://github.com/EmperorJake/AXIS")],
		row(Cell(PART, "Bakery, output generic FOOD"), Cell(YES), Cell(PART, "BEAN, named Beans"), Cell(YES, "Meat packing, abattoir, fish"), N, N, N, Cell(YES), N), []),
	IndustrySet("czis", "CZIS", "OpenTTD", "3.2.1", "matematysek", "GPL 2", "about 67 industries, 63 cargos",
		"AXIS tuned for Czechia, with electricity as a cargo. Food coverage matches AXIS.",
		[("BaNaNaS", "https://bananas.openttd.org/package/newgrf/4d471002"), ("Source", "https://github.com/matematysek/CZIS")],
		row(Cell(PART), Cell(YES), Cell(PART, "BEAN"), Cell(YES), N, N, N, Cell(YES), N), []),
	IndustrySet("gist", "GIST", "OpenTTD", "0.21.15", "Uwe Domaratius", "GPL 2", "up to 64 cargos, about 100 industries",
		"German industries built from switchable extensions, so a simple chain is possible. Most art is copied from FIRS and AXIS. Has the only pharmaceutical plant in an OpenTTD set.",
		[("BaNaNaS", "https://bananas.openttd.org/package/newgrf/55440100"), ("Docs", "https://github.com/UweDomaratius/GermanIndustries/blob/main/doc/readme_english.md"), ("Source", "https://github.com/UweDomaratius/GermanIndustries")],
		row(Cell(PART, "Flour mill"), Cell(YES, "Butter and cheese"), N, Cell(YES), N, N, N, Cell(YES), Cell(PART, "Pharma plant art, outputs goods")), ["gist_chain_base", "gist_chain_food"]),
	IndustrySet("oi", "Open Industries: Temperate", "OpenTTD", "0.4.3", "DuNeSliM", "GPL 2", "28 industries, 28 cargos",
		"Stockpiled temperate chains with a food market, department store and office as cargo-taking town houses. The art is AI-generated and scaled down, per its credits file. Needs OpenTTD 15.3.",
		[("BaNaNaS", "https://bananas.openttd.org/package/newgrf/4f495431"), ("Source", "https://github.com/DuNeSliM/OpenIdustries")],
		row(N, N, N, Cell(PART, "Meat only"), N, N, N, Cell(YES, "Fuel station"), N), ["oi_site_catalog"]),
	IndustrySet("ecs", "ECS Vectors", "OpenTTD", "1.2 (2012)", "George", "CC BY-NC-ND 3.0", "35 industries, 31 cargos over all vectors",
		"Optional vectors: agricultural, chemical, town, houses and more. Short chains with stockpiles. Petrol stations come as town houses.",
		[("Wiki", "https://www.tt-wiki.net/wiki/ECS_Vectors"), ("BaNaNaS", "https://bananas.openttd.org/package/newgrf/4d656f97"), ("Forum", "https://www.tt-forums.net/viewtopic.php?t=30188")],
		row(N, N, Cell(PART, "Oil seeds"), Cell(YES, "Tinned livestock and fish"), Cell(PART, "Chicken farm layout"), N, Cell(PART, "Fruit"), Cell(YES), N), ["ecs_chain", "ecs_agri_chain"]),
	IndustrySet("otis", "OTIS", "OpenTTD", "05", "GarryG, Quast65", "GPL 2", "8 one-tile industries, 64 cargos",
		"Generic one-tile sites you dress yourself. Useful for its cargo names, not its chains.",
		[("BaNaNaS", "https://bananas.openttd.org/package/newgrf/47475154"), ("Forum", "https://www.tt-forums.net/viewtopic.php?t=88584")],
		row(Cell(PART, "Flour"), Cell(YES, "Milk and cheese"), N, Cell(YES, "Meat, fish, oysters"), N, N, Cell(YES, "Vegetables, potatoes"), Cell(YES), N), []),
	IndustrySet("auz", "AuzInd and its farm plans", "OpenTTD", "AuzInd6 v3, farm set unreleased", "GarryG", "GPL 2", "92 industries, 32 cargos released",
		"AuzInd6 is released. The coverage marks are for GarryG's planned Auz Farming set: poultry farm, market gardens, dairy, pig farm, fish farms, oysters, and cargos for eggs, fowl, flour, yeast, baked goods and soya. Ask in the forum thread for the files.",
		[("BaNaNaS", "https://bananas.openttd.org/package/newgrf/47476001"), ("Forum", "https://www.tt-forums.net/viewtopic.php?t=74471")],
		row(Cell(YES, "Flour, yeast, baked goods"), Cell(YES), Cell(PART, "Soya bean cargo"), Cell(YES, "Poultry, meat, seafood"), Cell(YES, "EGGS cargo"), N, Cell(YES, "Market gardens"), Cell(YES), N), []),
	IndustrySet("hrt", "OpenHRT Estrogen", "OpenTTD", "0.4.2", "Auxiliatrix", "GPL 2", "17 industries, 18 cargos",
		"A whole economy ending in hormones: soy, corn and yam farms, a biolab, a pharmaceutical plant, pharmacies and clinics. Its industries use vanilla placeholder art, and its only own art is 8 px cargo icons, so it offers chain ideas and no buildings.",
		[("BaNaNaS", "https://bananas.openttd.org/package/newgrf/414b3031"), ("Source", "https://github.com/Auxiliatrix/openttd-newgrf-estrogen")],
		row(N, N, Cell(PART, "Soy farm, no milk"), N, N, N, Cell(PART, "Yams, corn"), N, Cell(PART, "Vials to pharmacy and clinic")), ["hrt_cargo_flow"]),
	IndustrySet("iti", "Improved Town Industries 2", "OpenTTD", "2.18", "2TallTyler", "GPL 3", "about 16 industries, 21 cargos",
		"Temperate only. Production follows town population and the share of passengers carried, close to what our peeps do. Thin on food.",
		[("BaNaNaS", "https://bananas.openttd.org/package/newgrf/54540401"), ("Forum", "https://www.tt-forums.net/viewtopic.php?t=87332"), ("Source", "https://github.com/2TallTyler/improved_town_industries")],
		row(N, N, N, Cell(PART, "Livestock into FOOD"), N, N, N, N, N), ["iti_diagram"]),
	IndustrySet("airs", "AIRS", "OpenTTD", "1.3.2", "andybiotic", "GPL 2", "3 economies",
		"A FIRS 4 fork whose economies change with the era, from 1860 to 2000. Its farms are decoration only.",
		[("BaNaNaS", "https://bananas.openttd.org/package/newgrf/4e445903"), ("Source", "https://github.com/andybiotic/airs_andysine")],
		row(N, Cell(PART, "Dairy industry"), N, Cell(YES), N, N, N, Cell(YES), N), []),
	IndustrySet("pak128", "Simutrans pak128", "Simutrans, 128 px tiles", "master", "many, named per building", "Artistic 2.0", "art only",
		"Food buildings with readable detail. Needs cutting into views, halving and palette mapping before OpenTTD can use it.",
		[("Source", "https://github.com/simutrans/pak128")],
		row(Cell(YES, "Grain mill, bakery"), Cell(YES), N, Cell(YES, "Meat plant, fish pond, cannery"), Cell(PART, "Chicken farm art"), N, N, Cell(YES), N), []),
	IndustrySet("brit", "Simutrans pak128.Britain", "Simutrans, 128 px tiles", "master", "James Hood, Kieron Green, James Petts and others", "Artistic", "art only",
		"The closest match to the needs list: greengrocer, butcher, fishmonger, bakery, chemist and supermarket shops, a pharmaceuticals chain and a greenhouse. Needs converting.",
		[("Source", "https://github.com/aburch/simutrans-pak128.britain")],
		row(Cell(YES), Cell(YES), N, Cell(YES), N, N, Cell(YES, "Arable farm, greengrocer, market"), Cell(YES), Cell(YES, "Pharmaceuticals, chemist")), []),
	IndustrySet("c192", "Simutrans pak192.Comic", "Simutrans, 192 px tiles", "master", "Leartin, PappeTeeMaster, Cruzer and others", "CC BY-SA 3.0", "art only",
		"Cheerful comic style with bread, dairy, meat, market and hospital chains. A third bigger than the others before scaling.",
		[("Source", "https://github.com/Flemmbrav/Pak192.Comic")],
		row(Cell(YES), Cell(YES), N, Cell(PART, "Meat, sausages"), N, Cell(PART, "Bees, for honey"), Cell(PART, "Berries"), Cell(YES), Cell(PART, "Hospital takes patients")), []),
]

ALSO_CHECKED = [
	("YETI", "https://bananas.openttd.org/package/newgrf/56420303", "32bpp workers and machinery economy, little food. Art style sample below.", ["yeti_1", "yeti_4"]),
	("Pikka's Basic Industries", "https://bananas.openttd.org/package/newgrf/44440602", "Vanilla chains with stockpiles, no new food.", []),
	("OpenGFX+ Industries", "https://bananas.openttd.org/package/newgrf/4f472b33", "New art for the vanilla industries only.", []),
	("NAIS", "https://bananas.openttd.org/package/newgrf/4e4d1113", "North American FIRS 3 fork. Contents and pictures could not be confirmed.", []),
	("Temporal8 Real Industries", "https://bananas.openttd.org/package/newgrf/54454d39", "32bpp, with schools, a campus and a bistro, no food chain found.", []),
	("AuzTown Commercial Industries", "https://bananas.openttd.org/package/newgrf/47473337", "Town buildings placed as industries that take cargo. Building list not confirmed.", []),
	("Wannaroo Basic Industries", "https://github.com/jrook1445/wannaroo-basic-industries", "Adds Shop and Superstore industries.", []),
	("Town Market", "https://github.com/EmperorJake/field_spawner/tree/market", "A market that takes passengers, mail, food and goods, with no art of its own.", []),
	("Fridaemon's Objects", "https://bananas.openttd.org/package/newgrf/46520101", "Shops and supermarkets as decoration objects, shown under Town shops.", []),
]

GAPS = [
	("Insect or bug farm", "Nothing in any OpenTTD set or Simutrans pak. The pak192.Comic apiary is the nearest art."),
	("Tofu, soy milk or any plant milk", "No industry or art anywhere. Soybeans exist as a crop in XIS, AXIS, CZIS, FIRS 5 Tropic Basic, OpenHRT and the AuzInd plans."),
	("Greenhouse as a working industry", "None. pak128.Britain has greenhouse art used as decoration, and the AuzInd plans have market garden fields."),
	("Eggs", "No set has a poultry industry or an egg cargo released. Chicken art exists: a chicken run tile on the FIRS farm, pak128's chicken farm, an ECS chicken farm layout and the AuzInd poultry shed."),
	("Medical supplies cargo", "No OpenTTD set has one. pak128.Britain carries pharmaceuticals from factory to chemist and supermarket. GIST's pharma plant makes goods, OpenHRT's makes vials."),
	("Hospital building", "None in OpenTTD. Simutrans has two: pak128.Britain decoration and a pak192.Comic hospital that takes patients."),
]

READY_LABEL = {"ready": "OpenTTD ready", "convert": "Needs converting", "dev": "Unreleased", "concept": "Concept", "mockup": "Mockup"}
SCALE_NOTE = {"x2": "shown at 2x", "x4": "shown at 4x", "x8": "shown at 8x", "x1": "shown at 1x", "x23": "shown at 2/3", "fit": ""}
SCALE_FACTOR = {"x2": 2, "x4": 4, "x8": 8, "x1": 1, "x23": 2 / 3, "fit": 1}


def load_urls() -> dict[str, str]:
	urls = {}
	for line in (HERE / "urls.txt").read_text().splitlines():
		key, url = line.split(maxsplit=1)
		urls[key] = url
	return urls


def fetch(urls: dict[str, str], keys: set[str]) -> None:
	RAW.mkdir(parents=True, exist_ok=True)
	with httpx.Client(timeout=60, follow_redirects=True) as client:
		for key in sorted(keys):
			if any(RAW.glob(f"{key}.*")):
				continue
			response = client.get(urls[key])
			response.raise_for_status()
			kind = response.headers.get("content-type", "")
			suffix = ".jpg" if "jpeg" in kind else ".png" if "png" in kind else ".gif" if "gif" in kind else None
			if suffix is None:
				raise SystemExit(f"{key}: not an image ({kind})")
			(RAW / f"{key}{suffix}").write_bytes(response.content)


def clear_background(image: Image.Image, colour: tuple[int, int, int]) -> None:
	pixels = image.load()
	for y in range(image.height):
		for x in range(image.width):
			if pixels[x, y][:3] == colour:
				pixels[x, y] = (0, 0, 0, 0)


def prepare(key: str, crop: tuple[int, int, int, int] | None) -> tuple[str, int, int]:
	"""Write the page copy of a picture, with the sprite backgrounds made transparent, and return its file name and size."""
	source = next(RAW.glob(f"{key}.*"))
	image = Image.open(source).convert("RGBA")
	if crop:
		image = image.crop(crop)
		key = f"{key}_{crop[0]}_{crop[1]}"
	if source.suffix == ".jpg":
		name = f"{key}.jpg"
		image.convert("RGB").save(SITE / "img" / name, quality=88)
		return name, image.width, image.height
	if key.startswith(("p128_", "brit_", "c192_")):
		clear_background(image, SIMUTRANS_BACKGROUND)
	clear_background(image, OPENTTD_BLUE)
	box = image.getbbox()
	if box:
		image = image.crop(box)
	name = f"{key}.png"
	image.save(SITE / "img" / name, optimize=True)
	return name, image.width, image.height


def e(text: str) -> str:
	return html.escape(text, quote=True)


def figure(picture: Picture, files: dict[tuple[str, tuple[int, int, int, int] | None], tuple[str, int, int]], urls: dict[str, str]) -> str:
	name, width, height = files[(picture.key, picture.crop)]
	shown = round(width * SCALE_FACTOR[picture.scale])
	pixelated = " pixel" if picture.scale in ("x2", "x4", "x8") else ""
	scale = SCALE_NOTE[picture.scale]
	note = f'<p class="note">{e(picture.note)}</p>' if picture.note else ""
	return f"""<article class="card" data-ready="{picture.ready}">
<button class="well" type="button" data-src="img/{name}" data-width="{shown}" data-title="{e(picture.title)}" data-source="{e(picture.source)}" data-link="{e(urls[picture.key])}" aria-label="Enlarge {e(picture.title)}">
<img src="img/{name}" alt="{e(picture.title)}, {e(picture.source)}" width="{shown}" height="{round(height * SCALE_FACTOR[picture.scale])}" class="art{pixelated}" loading="lazy" style="width:{shown}px"></button>
<div class="body"><h3>{e(picture.title)}</h3>
<div class="meta"><span class="source">{e(picture.source)}</span><span class="ready {picture.ready}">{READY_LABEL[picture.ready]}</span></div>
{note}<p class="file"><a href="{e(urls[picture.key])}" target="_blank" rel="noopener">Source file</a>{f'<span>{scale}</span>' if scale else ''}</p></div>
</article>"""


def matrix() -> str:
	head = "".join(f"<th scope=\"col\">{e(c)}</th>" for c in COLUMNS)
	rows = []
	for s in SETS:
		cells = "".join(
			f'<td><span class="mark {c.mark if c.mark != UNKNOWN else "unknown"}" title="{e(c.note)}">{c.mark}</span>{f"<small>{e(c.note)}</small>" if c.note else ""}</td>'
			for c in s.cells)
		rows.append(f'<tr><th scope="row"><a href="#set-{s.anchor}">{e(s.name)}</a><small>{e(s.kind)}</small></th>{cells}</tr>')
	return f'<div class="table-wrap"><table class="matrix"><thead><tr><th scope="col">Set</th>{head}</tr></thead><tbody>{"".join(rows)}</tbody></table></div>'


def set_cards(files: dict[tuple[str, tuple[int, int, int, int] | None], tuple[str, int, int]], urls: dict[str, str]) -> str:
	cards = []
	for s in SETS:
		links = "".join(f'<a href="{e(u)}" target="_blank" rel="noopener">{e(t)}</a>' for t, u in s.links)
		extras = "".join(
			f'<button class="thumb" type="button" data-src="img/{files[(k, None)][0]}" data-width="{files[(k, None)][1]}" data-title="{e(s.name)}" data-source="{e(s.name)}" data-link="{e(urls[k])}" aria-label="Enlarge {e(s.name)} diagram"><img src="img/{files[(k, None)][0]}" alt="{e(s.name)} chart" loading="lazy"></button>'
			for k in s.extra)
		cards.append(f"""<article class="set" id="set-{s.anchor}">
<h3>{e(s.name)}</h3>
<dl><div><dt>Version</dt><dd>{e(s.version)}</dd></div><div><dt>Author</dt><dd>{e(s.author)}</dd></div><div><dt>Licence</dt><dd>{e(s.licence)}</dd></div><div><dt>Size</dt><dd>{e(s.size)}</dd></div></dl>
<p>{e(s.summary)}</p>
<p class="links">{links}</p>{f'<div class="thumbs">{extras}</div>' if extras else ''}
</article>""")
	return "".join(cards)


def also_checked(files: dict[tuple[str, tuple[int, int, int, int] | None], tuple[str, int, int]], urls: dict[str, str]) -> str:
	items = []
	for name, link, note, pictures in ALSO_CHECKED:
		thumbs = "".join(
			f'<button class="thumb" type="button" data-src="img/{files[(k, None)][0]}" data-width="{files[(k, None)][1]}" data-title="{e(name)}" data-source="{e(name)}" data-link="{e(urls[k])}" aria-label="Enlarge {e(name)} art"><img src="img/{files[(k, None)][0]}" alt="{e(name)} art" loading="lazy"></button>'
			for k in pictures)
		items.append(f'<li><a href="{e(link)}" target="_blank" rel="noopener">{e(name)}</a><span>{e(note)}</span>{f"<div class=\"thumbs\">{thumbs}</div>" if thumbs else ""}</li>')
	return f'<ul class="also">{"".join(items)}</ul>'


def need_section(need: Need, files: dict[tuple[str, tuple[int, int, int, int] | None], tuple[str, int, int]], urls: dict[str, str]) -> str:
	figures = "".join(figure(p, files, urls) for p in need.pictures)
	return f'<section class="need" id="{need.anchor}"><header><h2>{e(need.name)}</h2><p>{e(need.intro)}</p></header><div class="grid">{figures}</div></section>'


def page(files: dict[tuple[str, tuple[int, int, int, int] | None], tuple[str, int, int]], urls: dict[str, str]) -> str:
	nav = "".join(f'<a href="#{n.anchor}">{e(n.name)}</a>' for n in NEEDS)
	sections = "".join(need_section(n, files, urls) for n in NEEDS)
	gaps = "".join(f"<li><strong>{e(g)}</strong><span>{e(t)}</span></li>" for g, t in GAPS)
	count = sum(len(n.pictures) for n in NEEDS)
	return (HERE / "template.html").read_text().replace("{{NAV}}", nav).replace("{{MOCKUPS}}", need_section(BUG_FARM, files, urls) + need_section(GREENHOUSE, files, urls)).replace("{{MATRIX}}", matrix()).replace("{{GAPS}}", gaps) \
		.replace("{{SECTIONS}}", sections).replace("{{SETS}}", set_cards(files, urls)).replace("{{ALSO}}", also_checked(files, urls)) \
		.replace("{{COUNT}}", str(count))


def main() -> None:
	urls = load_urls()
	shown = {(p.key, p.crop) for n in [BUG_FARM, GREENHOUSE, *NEEDS] for p in n.pictures} | {(k, None) for s in SETS for k in s.extra} | {(k, None) for *_, ks in ALSO_CHECKED for k in ks}
	keys = {key for key, _ in shown}
	missing = keys - urls.keys()
	if missing:
		raise SystemExit(f"no URL for {sorted(missing)}")
	fetch(urls, {bugfarm.BASE})
	bugfarm.draw(RAW)
	greenhouse.draw(RAW)
	fetch(urls, keys)
	(SITE / "img").mkdir(parents=True, exist_ok=True)
	files = {(key, crop): prepare(key, crop) for key, crop in sorted(shown, key=str)}
	(SITE / "index.html").write_text(page(files, urls))
	print(f"{len(files)} pictures, page at {SITE / 'index.html'}")


if __name__ == "__main__":
	main()
