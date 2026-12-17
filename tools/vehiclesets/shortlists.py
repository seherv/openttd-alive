"""The scouting page's shortlists, hand picked by job, look and era for the mod's vehicle set (DESIGN.md Vehicle set).

Trains pick 2cc engines and units, each pulling its own wagons. The other modes pick a set's vehicle or one Gemini
would draw, and their tables show each candidate's design load, since the mod's set gives each vehicle its own load.
"""
from dataclasses import dataclass


@dataclass(frozen=True)
class Candidate:
	name: str
	why: str
	behind: str = ""  # the wagon or coach of its set the picture pulls
	count: int = 0


@dataclass(frozen=True)
class Job:
	title: str
	need: str
	candidates: tuple[Candidate, ...]
	pick: str  # a candidate's name, empty when none earns a place
	verdict: str


BOXCAR = "5th Gen Boxcar (Type 1)"
HOPPER = "5th Gen Self-discharging Hopper (Type 1)"
SHORTLIST = (
	Job("Light freight", "The cheap locomotive, pulling four 25 t wagons, 100 t of freight.", (
		Candidate("DB 261 'Gravita 10BB' (Diesel)", "Modern centre cab, short beside the heavy engines, so the cheap engine looks like the cheap one.", BOXCAR, 4),
		Candidate("EFCB ALCO RS-3 (Diesel)", "The branch line road switcher of a North American roster: a long hood, a cab and walkways.", BOXCAR, 4),
		Candidate("Western Pacific ALCO S-2 (Diesel)", "End cab switcher, the smallest of the three, 1940 art.", BOXCAR, 4),
	), "DB 261 'Gravita 10BB' (Diesel)", "its 2010 art matches the other picks, and its size tells the light engine from the heavy one."),
	Job("Heavy freight", "Long coal and ore trains, several times the light train's load.", (
		Candidate("BR 66 (Diesel)", "Full width body with a cab at each end, the freight engine of Britain and much of mainland Europe.", HOPPER, 6),
		Candidate("HVLE V490 'Maxima 40CC'(Diesel)", "Bigger and newer, a European roster's other choice. Its white sides read lighter than the BR 66.", HOPPER, 6),
		Candidate("Saudi Railways 4000 EMD SD70ACS (Diesel)", "North American wide cab hood unit, the heavy partner of the RS-3.", HOPPER, 6),
	), "", "none, decided (user, 2026-10-22). The BR 66 was picked, then dropped as redundant: the Taurus hauls heavy freight."),
	Job("Fast passenger", "Intercity trains between big towns, at 160 km/h or more.", (
		Candidate("BR 67 (Diesel)", "The BR 66's passenger twin at 200 km/h. It pulls any coach, so a fast train is built like any other.", "High Speed Coach", 3),
		Candidate("BR 43 IC125 (DMU)", "The HST, a fixed set with a power car at each end, as British as it gets."),
		Candidate("Amtrak P42DC 'Genesis' (Diesel)", "The North American intercity engine, silver, here with Amfleet coaches.", "Amfleet Intercity Coach", 3),
	), "", "none, decided (user, 2026-11-12). The BR 67 was picked, then dropped as redundant: the Taurus pulls fast passenger trains, faster."),
	Job("Local passenger unit", "Short stopping trains between small towns, bought as one unit.", (
		Candidate("Arriva Lint 41 (DMU)", "Two cars, the regional unit of Germany and the Netherlands. Company colours cover most of the body."),
		Candidate("DB 642 'Desiro' (DMU)", "Two cars, silver with company colour ends, so it reads less as the player's own."),
		Candidate("Amtrak Budd RDC (Diesel Railbus)", "One stainless car, the smallest unit, for a village line on a North American roster."),
	), "Arriva Lint 41 (DMU)", "it belongs to the same years as the Gravita, and the company colours carry."),
	Job("Shunter or light engine", "Only if the roster gets an engine cheaper than the Gravita, for one or two wagon starter lines.", (
		Candidate("DSB MaK 100 (Diesel)", "Small centre cab, a junior Gravita.", BOXCAR, 2),
		Candidate("NYC Baldwin VO-660 (Diesel)", "End cab switcher for a North American roster.", BOXCAR, 2),
	), "", "none, decided (user, 2026-10-18). The Gravita already does the light job, so a second small engine would only split it."),
	Job("Electric heavy freight", "The heavy job under wires. Electrics differ enough: pantographs and flat cab ends show at 1x, so wired track shows on the train too.", (
		Candidate("DB 185 TRAXX F140 (Electric)", "Germany's freight electric, the BR 66's partner under wires.", HOPPER, 6),
		Candidate("BC Rail GF6C (Electric)", "A North American freight electric, a hood unit with pantographs, 1983 art.", HOPPER, 6),
	), "", "none, decided (user, 2026-10-22). The TRAXX was picked, then dropped as redundant: the Taurus hauls electric freight, faster,"
		" stronger and cheaper."),
	Job("Electric fast passenger", "The fast job under wires.", (
		Candidate("DB 182 ES64U 'Taurus' (Electric)", "Rounded nose, the TRAXX's passenger sister.", "High Speed Coach", 3),
		Candidate("Amtrak ACS-64 (Electric)", "The North American electric, silver like the Genesis.", "Amfleet Intercity Coach", 3),
	), "DB 182 ES64U 'Taurus' (Electric)", "the same family look as the TRAXX, and it hauls electric freight too."),
	Job("Electric local unit", "The local job under wires.", (
		Candidate("SBB RABe 523 'Flirt' (EMU)", "Two cars, the Lint's electric counterpart, white with company colour doors."),
		Candidate("SEPTA Silverliner V (Electric Railbus)", "One car, for a North American roster."),
	), "", "none, decided (user, 2026-11-12). The Flirt was picked, then dropped as redundant: the Lint is the one local unit, and every engine runs under wires."),
)
SHORTLIST_SUMMARY = (
	"2cc draws every engine in the company's two colours, so a model's country shows only in its shape, while its era shows"
	" in its details. My pick is a modern European roster drawn 1998 to 2010: the Gravita, the Lint 41 and the Taurus."
	" The North American candidates make a railway of their own, but its light engines date from 1939 to the 1950s and"
	" its freight electrics from the 1960s to the 1980s. Each engine pulls 2cc's own wagons or coaches.")
FRIDGE_NOTE = (
	"2cc Wagons in NML (2ccWIN) is 2cc Trains In NML's wagons and coaches without its engines, as they stood in 2017:"
	" the same 120 names and, but for 16 mail coaches, the same design loads, some redrawn or recoloured, all drawn 2 px"
	" smaller. It has no fridge box, fridge tanker or livestock wagon either. Its boxcars start on livestock and take every food, its tankers take milk. Its"
	" refits give other loads in our build. Its tankers take milk, fuel and goods, and its open wagons and hoppers grain"
	" and soybeans, at the full design load, ten times 2cc's. Its wagons take chemicals, glass, textiles, wool, steel and"
	" wood at a tenth of 2cc's. In the depot window its wagons stand 2 px higher than a 2cc engine, as the first three"
	" trains show. Each train is the light freight pick with three wagons.")
# The engine that pulls the fridge and livestock comparison, and each wagon as set, name and year.
FRIDGE_ENGINE = "DB 261 'Gravita 10BB' (Diesel)"
FRIDGE_TRAINS = (
	("2ccwin", "5th Gen Boxcar (Type 2)", 0, "2ccWIN's white boxcar, the nearest it has to a fridge box."),
	("2ccwin", "5th Gen Tanker", 0, "2ccWIN's tanker, which takes milk, as a fridge tanker."),
	("2ccwin", "4th Gen Boxcar (Type 2)", 0, "Recoloured white with dark rows that read as gaps between boards, the nearest 2cc art to a livestock wagon."),
	("2cc", "5th Gen Boxcar (Type 2)", 0, "The same white boxcar in 2cc Trains In NML's own art: the fridge box I'd take."),
	("2cc", "5th Gen Tanker", 0, "2cc's silver tanker: the fridge tanker I'd take, leaving its 4th gen tanker for oil."),
	("ogfx", "Refrigerator wagon", 1925, "OpenGFX+'s white reefer, flatter shading than 2cc's."),
	("ogfx", "Livestock Van", 1925, "OpenGFX+'s slatted van, the only livestock art at this size: the livestock wagon I'd take."),
)

GEMINI = "gemini"


@dataclass(frozen=True)
class Drawn:
	"""One part of a vehicle Gemini drew, a cell row of art/<folder>/<folder>_sprites.png cut by vehicle_sprites.py. An option
	folder such as big_bus/modern names its sheet after its last part."""

	folder: str
	name: str
	eighths: int  # its game length, as vehicles.LENGTHS gives it


@dataclass(frozen=True)
class Option:
	"""A road, tram, ship or aircraft candidate: a set's vehicle by set key and name, or one Gemini would draw."""

	set_key: str  # GEMINI for a vehicle Gemini would draw
	name: str
	why: str
	one_car: bool = False  # a two-car tram's front car, sold alone as a half-tile tram
	size: str = ""  # the load the mod's set gives a Gemini vehicle, in place of a set's design load
	art: tuple[Drawn, ...] = ()  # a drawn Gemini vehicle's parts, front first, a semi's tractor then its trailer
	cargo: str = ""  # the cargo the job carries, when not the vehicle's default, whose refit load the table shows

	@property
	def title(self) -> str:
		return f"{self.name}, one car" if self.one_car else self.name


@dataclass(frozen=True)
class ModeJob:
	"""A job and its candidates, the pick first unless no_pick."""

	title: str
	need: str
	options: tuple[Option, ...]
	verdict: str
	no_pick: bool = False

	@property
	def pick(self) -> Option | None:
		return None if self.no_pick else self.options[0]


@dataclass(frozen=True)
class ModeShortlist:
	mode: str
	lede: str
	jobs: tuple[ModeJob, ...]


RH = "roadhog"
BUS = (Drawn("vehicle_test", "bus", 8),)
TRACTOR = Drawn("semi_boxes", "tractor", 4)


def semi_art(folder: str, trailer: str) -> tuple[Drawn, ...]:
	return (TRACTOR, Drawn(folder, trailer, 7))


ROAD = ModeShortlist("road", (
	"Road freight comes in three sizes, shown by length (user, 2026-10-19): a 1 t parcel van, 3 t light rigid trucks for"
	" town deliveries and semis of 22 to 27 t, 40 t gross, from factories to a town's edge stop, where light trucks take the"
	" loads in (user, 2026-10-20). No big rigid truck, so Road Hog's 20 t trucks and its Littleduke van left the roster."
	" Gemini drew the bus, the van, the seven light trucks and one semi tractor with five trailers, each at its game length"
	" (art/light_*, art/semi_*), and every"
	" picture here is that art as the vehicle list draws it. The multi-temperature reefer and the milk tank share the reefer's"
	" and the fuel tank's trailers. Road Hog gives the double decker and the coach. Each job's title gives the load our set"
	" gives it, and a Road Hog vehicle's design load is its own set's."), (
	ModeJob("City bus, 30 seats", "Town lines and short hops between towns.", (
		Option(GEMINI, "City bus", "The test picture's modern single decker, the length every other road vehicle is drawn against.",
			size="30 seats", art=BUS),
		Option(RH, "Glenmore Coach (Diesel)", "Road Hog's only 30 seat design, a rounded 1935 coach that dates a 2023 town."),
	), "none since 2026-10-29: the big bus does its job (user). Gemini's had been picked (user, 2026-10-19).", no_pick=True),
	ModeJob("Big bus, about 70 seats", "Town and city lines, and short hops between towns.", (
		Option(RH, "Topley Bus (Diesel)", "A 1990 double decker no longer than the city bus, so its height alone says it carries more."),
		Option(RH, "Highgate Bus (Diesel)", "The 1964 double decker, rounder and older."),
	), "the Topley Bus."),
	ModeJob("Coach, about 40 seats", "Faster lines between towns, where the big bus is slow.", (
		Option(RH, "Acton Coach (Diesel)", "A 1990 touring coach with a long window band."),
		Option(RH, "Oxleas Coach (Diesel)", "The 1964 coach."),
	), "the Acton Coach, the first to drop if the road roster should shrink, since the big bus can run between towns too."),
	ModeJob("Parcel van, 1 t", "Mail and medicine. A 3,800 resident town posts about 100 bags a day, 1.3 t.", (
		Option(GEMINI, "Parcel van", "A panel van in company colour all over, half the bus's length.", size="1 t, 80 bags",
			art=(Drawn("light_vans", "parcel_van", 4),)),
		Option(RH, "Littleduke Courier Truck (Diesel)", "Road Hog's 1998 courier van, drawn at a light truck's size, so it left the roster."),
	), "Gemini's, decided (user, 2026-10-19)."),
	ModeJob("Grocery truck, 3 t", "All four foods at once in compartments, a day's food for 2,600 residents.", (
		Option(GEMINI, "Grocery truck", "A white fridge box behind a company colour cab, three quarters of the bus's length.", size="3 t",
			art=(Drawn("light_boxes", "food_truck", 6),)),
		Option(RH, "Merrivale Refrigerated Truck (Diesel)", "Road Hog's smallest reefer, drawn for 30 t, a cab and a long box."),
	), "Gemini's."),
	ModeJob("Box truck, 3 t", "Goods, clothes and furniture to the stores.", (
		Option(GEMINI, "Box truck", "The grocery truck's cab with a ribbed box in company colour, so the two tell apart in a queue.",
			size="30 crates", art=(Drawn("light_boxes", "box_truck", 6),)),
		Option(RH, "Goldmire Courier Truck (Diesel)", "Road Hog's small 1971 box van, company colour all over.", cargo="GOOD"),
	), "Gemini's."),
	ModeJob("Fuel tanker, 3,500 L", "Fuel from a refinery or an edge stop to the petrol stations.", (
		Option(GEMINI, "Fuel tanker", "A round painted tank with round ends on the light cab.", size="3,500 L",
			art=(Drawn("light_tanks", "fuel_truck", 6),)),
		Option(RH, "Greenscoe Tanker Truck (Diesel)", "Road Hog's short 1942 tanker, drawn for 30,000 L."),
	), "Gemini's."),
	ModeJob("Milk tanker, 3,000 L", "Milk from a dairy farm, which makes 5,000 L a day.", (
		Option(GEMINI, "Milk tanker", "A bare steel tank with a company colour band on the light cab.", size="3,000 L",
			art=(Drawn("light_tanks", "milk_truck", 6),)),
		Option(RH, "Silvertop Edibles Tanker Truck (Diesel)", "Every Road Hog edibles tanker pulls a trailer, drawn for 24,000 L or more."),
	), "Gemini's."),
	ModeJob("Livestock truck, 3 t", "Livestock from a mixed farm, about 5 cattle a load.", (
		Option(GEMINI, "Livestock truck", "Open slatted sides on the light cab.", size="3 t",
			art=(Drawn("light_stock", "stock_truck", 6),)),
		Option(RH, "Cowsleigh Livestock Truck (Steam)", "Road Hog's smallest livestock truck, a 1911 steam lorry and trailer drawn for 24 head."),
	), "Gemini's."),
	ModeJob("Tipper, 3 t", "Grain and beans from a farm, and coal or sand in small lots.", (
		Option(GEMINI, "Tipper", "An open tipping body on the light cab.", size="3 t",
			art=(Drawn("light_stock", "tipper_truck", 6),)),
		Option(RH, "Coleman Dump Truck (Steam)", "Road Hog's smallest tipper, a short 1920 steam lorry drawn for 24 t."),
	), "Gemini's."),
	ModeJob("Flatbed, 3 t", "Wood, steel and glass to a builders' yard.", (
		Option(GEMINI, "Flatbed", "A dropside flatbed on the light cab.", size="3 t", art=(Drawn("light_open", "flat_truck", 6),)),
		Option(RH, "Chainburn Flatbed Truck (Steam)", "Road Hog's smallest flatbed, a 1910 steam lorry and trailer drawn for 24 t."),
	), "Gemini's."),
	ModeJob("Semi, curtainsider, 260 crates", "Goods from a factory to a town's edge stop, 26 t a load.", (
		Option(GEMINI, "Curtainsider semi", "The tractor with a company colour box trailer, 1.4 times the bus's length.",
			size="260 crates", art=semi_art("semi_boxes", "box_trailer")),
		Option(RH, "Speedwell Box Truck (Diesel)", "Road Hog's 1997 rigid box truck, which left the roster with the 20 t trucks."),
	), "Gemini's."),
	ModeJob("Semi, reefer, 23 t", "One food from its maker to a town's edge stop, such as vegetables from a greenhouse.", (
		Option(GEMINI, "Reefer semi", "The tractor with a white reefer trailer.", size="23 t", art=semi_art("semi_boxes", "reefer_trailer")),
		Option(RH, "Coldfall Refrigerated Truck (Diesel)", "Road Hog's 1998 rigid reefer, which left the roster with the 20 t trucks."),
	), "Gemini's."),
	ModeJob("Semi, multi-temperature reefer, 22 t", "All four foods at once in cold zones, a day's food for 19,000 residents, as supermarkets run.", (
		Option(GEMINI, "Multi-temperature reefer semi", "The reefer's trailer, since the zones sit inside the same white box.",
			size="22 t", art=semi_art("semi_boxes", "reefer_trailer")),
	), "Gemini's, decided (user, 2026-10-20)."),
	ModeJob("Semi, fuel tank, 32,500 L", "Fuel from a refinery to a town's edge stop, 27 t at fuel's 0.84 kg a litre.", (
		Option(GEMINI, "Fuel tank semi", "The tractor with a polished tank trailer and a company colour band.", size="32,500 L",
			art=semi_art("semi_bulk", "tank_trailer")),
		Option(RH, "Cloud Hill Tanker Truck (Diesel)", "Road Hog's 2001 rigid tanker, which left the roster with the 20 t trucks."),
	), "Gemini's."),
	ModeJob("Semi, milk tank, 26,500 L", "A dairy farm's 5,000 L a day to a dairy.", (
		Option(GEMINI, "Milk tank semi", "The fuel tank's trailer, since a milk tank reads the same at 1x.", size="26,500 L",
			art=semi_art("semi_bulk", "tank_trailer")),
		Option(RH, "Silvertop Edibles Tanker Truck (Diesel)", "Road Hog's 2001 edibles tanker and trailer, drawn for 24,000 L or more."),
	), "Gemini's."),
	ModeJob("Semi, tipper, 26 t", "Coal to a power station, and ore, sand and grain from their pits and farms.", (
		Option(GEMINI, "Tipper semi", "The tractor with a high-sided company colour tipper trailer.", size="26 t",
			art=semi_art("semi_bulk", "tipper_trailer")),
		Option(RH, "Powerstock Dump Truck (Diesel)", "Road Hog's 2001 rigid tipper, which left the roster with the 20 t trucks."),
	), "Gemini's."),
	ModeJob("Semi, flatbed, 27 t", "Wood and steel to a builders' yard.", (
		Option(GEMINI, "Flatbed semi", "The tractor with a wooden flatbed trailer and a headboard.", size="27 t",
			art=semi_art("semi_bulk", "flat_trailer")),
		Option(RH, "Big Rigg Flatbed Truck (Diesel)", "Road Hog's 1997 flatbed truck and trailer, which left the roster with the 20 t trucks."),
	), "Gemini's."),
	ModeJob("Livestock semi", "Only if farms send more livestock than a light truck carries.", (
		Option(RH, "Stungun Livestock Truck (Diesel)", "Road Hog's 1999 livestock truck and trailer."),
	), "none. Livestock leaves a farm by the tonne a day, which the 3 t truck carries.", no_pick=True),
))

TRAM = ModeShortlist("tram", (
	"Road Hog draws its passenger and freight trams a tile long, most as two cars, and its courier trams as one car half a"
	" tile long. A freight tram comes in sets of 1 to 4 cars behind one driver, each car a light truck's 3 t, as Zurich's"
	" waste tram and Dresden's CarGoTram ran (user, 2026-10-20). Each freight car is the front half of Road Hog's two-car"
	" tram, as our set would draw it, and a set repeats it. The passenger tram stays two cars."), (
	ModeJob("Passenger tram", "City lines past what the 72 seat bus carries.", (
		Option(RH, "Twinhills Passenger Tram (Electric)", "Road Hog's newest, a low two-car tram, 1990."),
		Option(RH, "Northbeach Passenger Tram (Electric)", "The 1961 tram, also two cars."),
		Option(RH, "Newbold Passenger Tram (Electric)", "The 1932 tram, also two cars."),
	), "the Twinhills. Road Hog's five passenger trams are all two cars a tile long and differ by era, not size."),
	ModeJob("Mail tram, 3 t", "Town mail along a tram line, 240 bags, one car.", (
		Option(RH, "Singing River Courier Tram (Electric)", "One short car in company colour, 1990."),
		Option(RH, "Strongbox Courier Tram (Electric)", "The 1961 courier tram."),
	), "the Singing River."),
	ModeJob("Grocery tram, 3 t a car", "All four foods to the groceries along a tram line, in sets of 1 to 4 cars.", (
		Option(RH, "Sparkford Refrigerated Tram (Electric)", "One car of the 1955 reefer tram, white with a company colour stripe.", one_car=True),
		Option(RH, "Sparkford Refrigerated Tram (Electric)", "Both cars, as a set of two shows."),
	), "one Sparkford car, repeated for sets of 2 to 4."),
	ModeJob("Box tram, 3 t a car", "Goods to the stores along a tram line, 30 crates a car.", (
		Option(RH, "Colbiggan Box Tram (Electric)", "One car of the 1940 box tram, white like the reefer tram but without its stripe.", one_car=True),
		Option(RH, "Colbiggan Box Tram (Electric)", "Both cars, as a set of two shows."),
	), "one Colbiggan car, repeated for sets of 2 to 4."),
	ModeJob("Tanker tram, 3,500 L a car", "Fuel to the petrol stations along a tram line.", (
		Option(RH, "Catchcan Tanker Tram (Electric)", "One car of the 1902 tanker tram, a tank on a motor car.", one_car=True),
		Option(RH, "Oylbarral Tanker Tram (Electric)", "A 1945 motor car pulling two tanks, which does not split into one car."),
	), "one Catchcan car, repeated for sets of 2 to 4."),
	ModeJob("Milk tram, 3,000 L a car", "Milk from a farm by a tram line.", (
		Option(RH, "Bottlebrook Edibles Tanker Tram (Electric)", "One car of the 1946 edibles tanker tram.", one_car=True),
		Option(RH, "Bottlebrook Edibles Tanker Tram (Electric)", "Both cars, as a set of two shows."),
	), "one Bottlebrook car, repeated for sets of 2 to 4."),
	ModeJob("Hopper tram, 3 t a car", "Grain, coal or sand along a tram line.", (
		Option(RH, "Thurlbear Covered Hopper Tram (Electric)", "One car of the 1940 covered hopper tram.", one_car=True),
		Option(RH, "Hawkmoor Dump Tram (Electric)", "One car of the 1902 dump tram, an open body.", one_car=True),
		Option(RH, "Nettlebridge Dump Tram (Electric)", "A 1944 motor car pulling two dump cars, which does not split."),
	), "one Thurlbear car, repeated for sets of 2 to 4."),
	ModeJob("Flatbed tram, 3 t a car", "Wood, steel and glass to a builders' yard by a tram line.", (
		Option(RH, "Stancliffe Flatbed Tram (Electric)", "One car of the 1940 flatbed tram, with its stakes and load drawn.", one_car=True),
		Option(RH, "Stancliffe Flatbed Tram (Electric)", "Both cars, as a set of two shows."),
	), "one Stancliffe car, repeated for sets of 2 to 4."),
	ModeJob("Livestock tram, 3 t a car", "Livestock from a farm by a tram line.", (
		Option(RH, "Shotover Livestock Tram (Electric)", "One car of the 1941 livestock tram, a slatted white body.", one_car=True),
		Option(RH, "Shotover Livestock Tram (Electric)", "Both cars, as a set of two shows."),
	), "one Shotover car, repeated for sets of 2 to 4."),
))

SQ = "squid"
SHIP = ModeShortlist("ship", (
	"Squid Ate FISH draws a ship or two of each kind and general freighters for the rest. Its smallest freighters hold 65 to"
	" 140 t by design and its smallest tanker 330,000 L, so every ship carries many truckloads, which suits what ships are"
	" for: coal, ore, oil and wood to a port, and the fish only a ship can fetch. My pick is a small and a big ship where"
	" Squid draws both and the flows run large (tankers and bulk), and one ship elsewhere. Squid's years are when it first"
	" sells a model, not when its art dates from: the Sunk Rock Ferry dates 1860 and looks modern."), (
	ModeJob("Ferry", "Passengers to an island or across a bay.", (
		Option(SQ, "Sunk Rock Ferry", "A small ferry with a white superstructure, 100 seats by design."),
		Option(SQ, "Nanaimo 70 Hovercraft", "A hovercraft of 70 seats, fast but a 1960s look."),
		Option(SQ, "Harbour Point Utility Vessel", "A launch of 27 seats, smaller than the city bus."),
	), "the Sunk Rock Ferry."),
	ModeJob("Big passenger ship", "Busy crossings between big towns.", (
		Option(SQ, "Pegwell Super 4 Hovercraft", "The cross-channel hovercraft, 400 seats, the biggest passenger craft Squid draws that is not a steamer."),
		Option(SQ, "Castle Point Steamer", "A classic steamer of 300 seats."),
		Option(SQ, "Fastnet Paddle Steamer", "A paddle steamer of 720 seats."),
	), "the Pegwell."),
	ModeJob("Mail boat", "Island mail.", (
		Option(SQ, "Harbour Point Utility Vessel", "A launch, 30 bags of mail in its own set.", cargo="MAIL"),
		Option(SQ, "Sunk Rock Ferry", "Refits to 80 bags in its own set, so the ferry could carry mail with no boat of its own.", cargo="MAIL"),
	), "the Harbour Point launch."),
	ModeJob("Box ship", "Goods to an island's stores.", (
		Option(SQ, "Meteor Freighter", "A small freighter with two holds and derricks, 1968.", cargo="GOOD"),
		Option(SQ, "Nieuwpoort Container Feeder", "A container ship, 744 crates by design, for a big goods port."),
	), "the Meteor."),
	ModeJob("Reefer", "Fish from a fishing ground, 3 t a peep day, and food to an island's groceries.", (
		Option(SQ, "Cape Spear Trawler", "A trawler, so a fish line looks like one. The reefer most lines need is small."),
		Option(SQ, "Grindavik Reefer", "A big reefer drawn for 750 t."),
		Option(SQ, "Fish Island Trawler", "The smaller, older trawler."),
	), "the Cape Spear Trawler."),
	ModeJob("Small tanker", "Fuel to a port, and oil from a well by the coast.", (
		Option(SQ, "Eddystone Tanker", "A small tanker, 330,000 L by design."),
		Option(SQ, "Provence Edibles Tanker", "The same hull in brown, Squid's edibles tanker.", cargo="MILK"),
	), "the Eddystone."),
	ModeJob("Big tanker", "Oil from a rig or a big field to a refinery.", (
		Option(SQ, "Yokohama Tanker", "A long blue hulled tanker, 1973, 1,660,000 L by design."),
		Option(SQ, "Hopetown Tanker", "The 1926 tanker, 770,000 L by design."),
	), "the Yokohama."),
	ModeJob("Milk tanker", "Milk from an island farm.", (
		Option(SQ, "Provence Edibles Tanker", "Squid's only edibles tanker, the Eddystone's hull in brown.", cargo="MILK"),
		Option(SQ, "Eddystone Tanker", "The oil tanker, which would read the same as the milk one."),
	), "the Provence."),
	ModeJob("Small bulk ship", "Coal, ore, sand or grain on rivers and canals.", (
		Option(SQ, "Whitgift Freight Barge", "A long low barge with open holds."),
		Option(SQ, "Little Cumbrae Freighter", "A black hulled coaster, 140 t by design."),
	), "the Whitgift barge."),
	ModeJob("Big bulk carrier", "Coal and ore by the thousand tonnes, from mines that make 500 t a peep day.", (
		Option(SQ, "Maspalomas Freighter", "A bulk carrier with long red holds, 1985."),
		Option(SQ, "Cadiz Freighter", "A smaller 1970 freighter with green holds."),
		Option(SQ, "Santorini Freighter", "A general freighter with cranes, 1953."),
	), "the Maspalomas."),
	ModeJob("Flatbed ship", "Wood and steel, which a general freighter's cranes lift.", (
		Option(SQ, "Marstein Freighter", "A freighter with cranes and two holds, 1968.", cargo="STEL"),
		Option(SQ, "Santorini Freighter", "The bigger freighter with cranes, 1953.", cargo="STEL"),
	), "the Marstein."),
	ModeJob("Livestock ship", "Livestock from an island farm.", (
		Option(SQ, "Shark Island Livestock Ship", "Squid's only livestock ship, 200 head by design."),
	), "the Shark Island."),
))

WAS = "was"
AIR = ModeShortlist("air", (
	"World Airliners draws airliners of 1967 to 2015, some plain white, others with a livery partly in the company's"
	" colour. Its Airbus A320 and A330 share one livery, as a fleet would. It marks each plane small or big: a small plane lands at any"
	" airport, a big one needs a city airport or bigger, since it risks a crash on a small or commuter airport's short"
	" runway. In a 2023 game the small airport is gone unless airports never expire, so the commuter airport is the smallest."
	" Its ranges are its own, and our set sets its own."), (
	ModeJob("Small turboprop, 48 seats", "Small towns and islands, decided: nothing under 48 seats, and no smaller island plane (user, 2026-10-20).", (
		Option(WAS, "ATR 42-300", "World Airliners' smallest airliner, a white turboprop."),
		Option(WAS, "Bombardier CRJ-100/200", "A regional jet of 50 seats, faster, in an airline's livery."),
	), "the ATR 42-300, decided (user, 2026-10-18), the smallest plane even where island legs fly half empty, as real island airlines run them."),
	ModeJob("Regional, about 100 seats", "Between mid-sized towns.", (
		Option(WAS, "Embraer 190", "A regional jet of 114 seats, 2004."),
		Option(WAS, "ATR 72-500", "The ATR 42's stretch, 74 seats, which looks the same at 1x."),
		Option(WAS, "Bombardier Dash 8 Q400", "A turboprop of 78 seats."),
	), "the Embraer 190, a jet that reads apart from the turboprop."),
	ModeJob("Narrow-body, about 180 seats", "Between big towns.", (
		Option(WAS, "Airbus A320-200", "180 seats, in the A330's livery."),
		Option(WAS, "Boeing 737-800", "189 seats, plain grey."),
		Option(WAS, "Airbus A321", "The A320's stretch, 220 seats."),
	), "the A320."),
	ModeJob("Wide-body, 300 seats or more", "Between the biggest cities.", (
		Option(WAS, "Airbus A330-300", "335 seats, the A320's big sister in the same livery."),
		Option(WAS, "Boeing 777-300", "451 seats, 1998."),
		Option(WAS, "Airbus A380-800", "644 seats, the biggest airliner."),
	), "the A330-300."),
	ModeJob("Small freighter", "Goods and medicine to a small airport.", (
		Option(WAS, "ATR 42-300F", "The ATR 42 as a freighter, about 9 t by design.", cargo="GOOD"),
		Option(WAS, "Boeing 737-300F", "A narrow-body freighter, 36 t by design.", cargo="GOOD"),
	), "the ATR 42-300F."),
	ModeJob("Big freighter", "Goods between big cities' airports.", (
		Option(WAS, "Boeing 747-400 BCF", "A converted 747, 240 t by design, 2005.", cargo="GOOD"),
		Option(WAS, "McDonnell Douglas MD-11F", "A three-engined freighter, 182 t by design.", cargo="GOOD"),
		Option(WAS, "SkyLift 150", "An airship drawn for 254 t, which lands at heliports too.", cargo="GOOD"),
	), "the 747-400 BCF."),
))
MODE_SHORTLISTS = {s.mode: s for s in (ROAD, TRAM, SHIP, AIR)}
