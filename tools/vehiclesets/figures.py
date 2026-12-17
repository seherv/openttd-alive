"""Draft figures for the mod's own vehicle set (DESIGN.md Vehicle set): each pick's load, speed, price and running cost
from its real class and size, on a scheduled day's work timed in the mod's build, and the work standard-save towns give it.

vehicleset/tools/road_vehicles.py builds the mod's road vehicle set from it. page.py shows it as the scouting page's Figures section,
one table per mode.
`uv run figures.py` prints the tables, the town days, the cost order, the questions and the defaults as text.
"""
import math
from dataclasses import dataclass, field, replace

YEAR_TICKS = 756_280  # a calendar year at day length 28, the year running costs count
ORIGINAL_YEAR_TICKS = 365 * 74  # the year of service a model's running cost is priced over in the game
PEEP_DAY_TICKS = 15_840
HOUR_TICKS = PEEP_DAY_TICKS / 24
PEEP_DAYS_A_YEAR = YEAR_TICKS / PEEP_DAY_TICKS
YEAR_HOURS = YEAR_TICKS / HOUR_TICKS
TILES = 30  # the money table's trip
PLANE_TILES = 150  # the table's long line, since a plane's airport stops take most of a 30 tile trip
TOWN_LEG_TILES = 8  # proposed: an edge-of-town transfer stop to the stores it feeds
FEEDER_SHARE = 0.75  # the game's feeder payment share, the user's setting too: a transfer leg is credited 75% of its own pay
LOAD_SLICES = 5  # proposed: a full load takes 5 loading slices, and unloading as many
SHIFT_HOURS = 8  # the working day that sets the money level (user, 2026-10-20)
MAIL_BAG_KG = 12.5  # a real mail sack, so mail counts in tenths as foods do (user, 2026-10-20)
FUEL_KG_L = 0.84  # real diesel and heating oil (user, 2026-10-20)
MILK_KG_L = 1.03  # real milk, which the cargo set keeps at 1 kg a litre


@dataclass(frozen=True)
class TripModel:
	"""A mode's empty round trip between two stops, timed by the TripTime AI on straight flat track (2026-10-19, day
	length 28, plane speed 1/1), plus the loading slices of a full load each way. The timing is of stock pace. Its travel
	and stops now take @p pace of those ticks, and loading as many as before."""

	tile_speed: float  # the share of its shown speed it covered tiles at
	stops: int  # ticks two stops added to an empty round trip
	slice_ticks: int
	# The share of the timed ticks a stop to stop run takes since vehicles drive twice as far a tick, measured on hops
	# near TILES (DESIGN.md Longer peep day, Faster vehicles built). A longer run nears 0.5, so measure again when TILES moves.
	pace: float
	timed: str

	def round_trip(self, speed: int, tiles: int, both_ways: bool, stops: int | None = None) -> float:
		travel = 2 * tiles * 2048 / (self.tile_speed * speed)
		slices = LOAD_SLICES * (4 if both_ways else 2)
		return self.pace * (travel + (self.stops if stops is None else stops)) + slices * self.slice_ticks

	def round_of(self, speed: int, tiles: int, drops: int) -> float:
		"""A loaded round from the maker through @p drops stops and back in a loop of legs @p tiles long. It loads one full load and
		unloads it a part at each stop."""
		legs = drops + 1
		travel = legs * tiles * 2048 / (self.tile_speed * speed)
		return self.pace * (travel + legs * self.stops / 2) + 2 * LOAD_SLICES * self.slice_ticks


ROAD_TRIP = TripModel(0.906, 589, 20, 0.6, "Foster Bus (112 km/h): 1,799 ticks at 30 tiles, 4,219 at 90")
TRIPS = {
	"rail": TripModel(1.0, 370, 40, 0.78, "Floss '47' (160 km/h) and SH/Hendry '25' (128 km/h), 4 wagons each: 1,138 and 1,332 ticks at 30 tiles, 2,674 and 3,252 at 90"),
	"road": ROAD_TRIP,
	"tram": ROAD_TRIP,
	"ship": TripModel(1.0, 600, 10, 0.52, "not timed: stops guessed near a bus's, tiles at the shown speed"),
	"air": TripModel(1.0, 1_006, 20, 1.0, "Dinger 100 (947 km/h) between small airports: 1,136 ticks at 30 tiles, 1,655 at 150"),
}
CITY_AIRPORT_STOPS = 1_283  # the Dinger 100 between city airports: 1,414 ticks at 30 tiles, 1,932 at 150


@dataclass(frozen=True)
class Cargo:
	name: str
	unit: str  # what the game shows: seats, bags, t, L or crates
	pay: float  # £ a unit over 30 tiles at the fastest delivery (DESIGN.md Money)
	tonnes: float  # mass of a unit, which the cost of moving a tonne divides by


CARGOS = {
	"PASS": Cargo("passengers", "seats", 2, 0),
	"MAIL": Cargo("mail", "bags", 3, MAIL_BAG_KG / 1000),
	"FOOD": Cargo("the four foods", "t", 20, 1),  # the grocery truck's mix, each part one food
	"BRED": Cargo("bread", "t", 20, 1),
	"VEG_": Cargo("vegetables", "t", 20, 1),
	"FISH": Cargo("fish", "t", 20, 1),
	"GRAI": Cargo("grain", "t", 20, 1),
	"LVST": Cargo("livestock", "t", 20, 1),
	"MILK": Cargo("raw milk", "L", 0.02, 0.001),
	"PETR": Cargo("fuel", "L", 0.02, FUEL_KG_L / 1000),
	"GOOD": Cargo("household goods", "crates", 4, 0.1),
	"MEDS": Cargo("medicine", "crates", 6, 0.1),
	"OIL_": Cargo("oil", "L", 0.01, 0.001),
	"COAL": Cargo("coal", "t", 10, 1),
	"IORE": Cargo("iron ore", "t", 10, 1),
	"WOOD": Cargo("wood", "t", 10, 1),
	"STEL": Cargo("steel", "t", 10, 1),
	"GLAS": Cargo("glass", "t", 10, 1),
	"SAND": Cargo("sand", "t", 10, 1),
}

# Use a head a peep day (DESIGN.md Demand model), in kg or L.
FOOD_USE = {"bread": 0.25, "dairy": 0.3, "protein": 0.2, "vegetables": 0.4}
FOOD_KG = sum(FOOD_USE.values())
FUEL_L = 1
GOODS_KG = 0.1  # household goods, beside 40 g of clothes and 50 g of furniture
COAL_KG = 4
HOUSED_T = {"steel": 1, "wood": 4, "glass": 0.1}  # a resident housed (DESIGN.md Demand model)
GROWTH_A_MONTH = 0.05  # the measured town growth (DESIGN.md Demand model)
MEAT_FROM_LIVESTOCK = 0.6
FUEL_FROM_OIL = 0.75

SHELF_DAYS = 7  # a store's room, its intake reopening at half
POWER_DAYS = 8  # a power station's room, of what its towns burn
FACTORY_ROOM_T = 200  # a factory's least room: 8 days of 25 t
CATTLE_KG = 600
SHEEP_KG = 70


def grocery_split(units: int) -> dict[str, int]:
	"""The grocery truck's parts in 100 kg units, by each food's use a head, the parts with the largest fractions rounding up."""
	shares = {food: units * kg / FOOD_KG for food, kg in FOOD_USE.items()}
	parts = {food: math.floor(share) for food, share in shares.items()}
	by_remainder = sorted(shares, key=lambda food: shares[food] - parts[food], reverse=True)
	for food in by_remainder[:units - sum(parts.values())]:
		parts[food] += 1
	return parts


LIGHT_T = 3
GROCERY_PARTS = grocery_split(LIGHT_T * 10)


@dataclass(frozen=True)
class Town:
	name: str
	residents: int
	rides: int = 0  # a peep day, from the town window (DESIGN.md Money)
	bags: int = 0

	def housed(self) -> float:
		"""How many residents it houses a peep day while growing at the measured 5% a month."""
		return self.residents * GROWTH_A_MONTH * 12 / PEEP_DAYS_A_YEAR


SONTFIELD = Town("Sontfield", 259)
PLARDSTON = Town("Plardston", 2_546)
PRADINGTOWN = Town("Pradingtown", 3_794, 122, 104)


@dataclass(frozen=True)
class Job:
	"""A day's work for one vehicle class, with every resident counted as if past the founding size."""

	what: str
	daily: float  # in the cargo's unit, a peep day, both ways together for passengers and mail
	room: float | None = None  # what the taker takes on reopening, which caps a drop; None when a load always fits
	taker: str = ""
	tiles: int | None = None  # its trip, else the mode's
	paid_tiles: float | None = None  # the trip's worth of pay the vehicle is credited, else its trip's


def shelf_job(town: Town, what: str, use: float, unit_kg: float = 1, taker: str = "") -> Job:
	daily = town.residents * use / unit_kg
	return Job(f"{town.name}'s {what}", daily, daily * SHELF_DAYS / 2, taker or f"{town.name}'s stores")


def edge_job(job: Job, town: Town) -> Job:
	"""A semi's half of a town's shelf job: the whole day's need to a transfer stop on the town's edge."""
	return Job(f"{job.what} to its edge stop", job.daily, None, f"{town.name}'s edge stop",
		paid_tiles=FEEDER_SHARE * TILES)


def town_leg(job: Job) -> Job:
	"""A light truck's half of a town's shelf job, from the edge stop into the stores, paid the whole trip's pay less the
	semi's feeder credit."""
	return replace(job, what=f"{job.what} in from the edge stop, {TOWN_LEG_TILES} tiles", tiles=TOWN_LEG_TILES,
		paid_tiles=TILES + TOWN_LEG_TILES - FEEDER_SHARE * TILES)


def factory_job(what: str, daily: float, taker: str, unit_per_t: float = 1) -> Job:
	return Job(what, daily, FACTORY_ROOM_T * unit_per_t / 2, taker)


def power_job(town: Town) -> Job:
	daily = town.residents * COAL_KG / 1000
	return Job(f"{town.name}'s power, coal", daily, daily * POWER_DAYS / 2, f"a power station for {town.name} alone")


def housed_job(town: Town, material: str) -> Job:
	return Job(f"{town.name}'s {material} growing 5% a month", town.housed() * HOUSED_T[material], None, f"{town.name}'s builders' yard")


def rides_job(town: Town) -> Job:
	return Job(f"{town.name}'s rides", town.rides)


def mail_job(town: Town) -> Job:
	return Job(f"{town.name}'s mail", town.bags)


PRADINGTOWN_RIDES = rides_job(PRADINGTOWN)
PRADINGTOWN_MAIL = mail_job(PRADINGTOWN)
SONTFIELD_FOOD = shelf_job(SONTFIELD, "food", FOOD_KG / 1000, taker="Sontfield's grocery")
PLARDSTON_FOOD = shelf_job(PLARDSTON, "food", FOOD_KG / 1000, taker="Plardston's groceries")
PRADINGTOWN_FOOD = shelf_job(PRADINGTOWN, "food", FOOD_KG / 1000, taker="Pradingtown's groceries")
PLARDSTON_FUEL = shelf_job(PLARDSTON, "fuel", FUEL_L, taker="Plardston's petrol stations")
PRADINGTOWN_FUEL = shelf_job(PRADINGTOWN, "fuel", FUEL_L, taker="Pradingtown's petrol stations")
PRADINGTOWN_GOODS = shelf_job(PRADINGTOWN, "household goods", GOODS_KG, 100, "Pradingtown's general stores")
PRADINGTOWN_VEG = shelf_job(PRADINGTOWN, "vegetables", FOOD_USE["vegetables"] / 1000, taker="Pradingtown's groceries")
PRADINGTOWN_PROTEIN = shelf_job(PRADINGTOWN, "protein as fish", FOOD_USE["protein"] / 1000, taker="Pradingtown's groceries")
PRADINGTOWN_GRAIN = factory_job("Pradingtown's bread, as grain", PRADINGTOWN.residents * FOOD_USE["bread"] / 1000, "a new bakery")
PRADINGTOWN_MILK = factory_job("Pradingtown's dairy, as milk", PRADINGTOWN.residents * FOOD_USE["dairy"], "a new dairy", 1_000)
PRADINGTOWN_LIVESTOCK = factory_job("Pradingtown's protein, as livestock",
	PRADINGTOWN.residents * FOOD_USE["protein"] / 1000 / MEAT_FROM_LIVESTOCK, "a new abattoir")
PRADINGTOWN_POWER = power_job(PRADINGTOWN)
PRADINGTOWN_GOODS_EDGE = edge_job(PRADINGTOWN_GOODS, PRADINGTOWN)
PRADINGTOWN_VEG_EDGE = edge_job(PRADINGTOWN_VEG, PRADINGTOWN)
PRADINGTOWN_FUEL_EDGE = edge_job(PRADINGTOWN_FUEL, PRADINGTOWN)
PRADINGTOWN_FOOD_EDGE = edge_job(PRADINGTOWN_FOOD, PRADINGTOWN)
DAIRY_FARM_MILK = factory_job("A dairy farm's day", 5_000, "a new dairy", 1_000)
PLARDSTON_GLASS = housed_job(PLARDSTON, "glass")
PLARDSTON_STEEL = housed_job(PLARDSTON, "steel")
PLARDSTON_WOOD = housed_job(PLARDSTON, "wood")
WELLS_OIL = factory_job("An oil wells' day", 20_000, "a new refinery", 1_000)
FIVE_WELLS_OIL = Job("Five oil wells' day", 100_000, 100_000 * POWER_DAYS / 2, "a refinery on five wells")
ORE_MINE = Job("An iron ore mine's day", 500, 500 * POWER_DAYS / 2, "a steel mill on one mine")


@dataclass(frozen=True)
class Producer:
	name: str
	daily: float  # in its cargo's unit, a peep day (DESIGN.md Demand model)
	plural: bool = False


PRODUCERS = {
	"greenhouse": Producer("A greenhouse", 5),
	"fishing": Producer("A fishing ground", 3),
	"arable": Producer("An arable farm", 5),
	"dairy": Producer("A dairy farm", 5_000),
	"mixed": Producer("A mixed farm", 2),
	"wells": Producer("Oil wells", 20_000, True),
	"five wells": Producer("Five oil wells", 100_000, True),
	"refinery": Producer("A refinery on one well", 20_000 * FUEL_FROM_OIL),
	"steel mill": Producer("A steel mill on one mine", 300),
	"coal mine": Producer("A coal mine", 500),
	"ore mine": Producer("An iron ore mine", 500),
	"forest": Producer("A forest", 100),
	"sand bank": Producer("A sand bank", 300),
}


@dataclass(frozen=True)
class Life:
	"""A real class's working life, which the set build gives each vehicle, so its wear doubles the running at half of it."""

	years: float
	source: str


@dataclass(frozen=True)
class Real:
	"""A real class's price new, its running an hour worked without capital (crew, fuel or energy, upkeep) and its working
	life, in its mode's currency, since only ratios within a mode count. A locomotive's hour is its own with its design train's
	energy, a wagon's or coach's its own upkeep."""

	price: float
	hour: float
	life: Life

	@property
	def capital(self) -> float:
		"""Its price spread over its working life, a year."""
		return self.price / self.life.years


@dataclass(frozen=True)
class Burn:
	"""A model's fuel or power a 100 km, which the game charges by distance driven at its fixed price (docs/peeps-fuel.md)."""

	kind: str  # a FUEL_PRICES key, named in the set's peeps_fuel/<kind>/<tenths> badge
	per_100km: float  # litres, or kWh for power
	source: str

	def times(self, factor: float) -> "Burn":
		return Burn(self.kind, self.per_100km * factor, self.source)

	@property
	def badge(self) -> str:
		return f"peeps_fuel/{self.kind}/{round(self.per_100km * 10)}"


# The game's 2020 base prices before inflation, in euros a litre or kWh, as peep_fuel.cpp's FUEL_SPECS. Marine gas oil is
# free of road duty, about $340 a tonne in 2020 (estimate beside Ship & Bunker's Rotterdam MGO).
FUEL_PRICES = {"diesel": 1.10, "petrol": 1.10, "jet": 0.60, "marine": 0.40, "power": 0.12}
TILE_KM = 0.31
PLANE_SPEED = 4  # the game's default plane speed setting, planes at a quarter of the trip model's timed speed
MOST_FUEL_SHARE = 0.9  # a model whose fuel would take more of its running keeps the rest as its set running, so it costs more than its mode's level


def combined(*parts: Real) -> Real:
	"""Parts bought and run together, a tractor and its trailer or a train, with the life that spreads their price as each part
	spreads its own."""
	price = sum(part.price for part in parts)
	capital = sum(part.capital for part in parts)
	years = price / capital
	life = Life(years, "the life that spreads its price as its parts spread theirs")
	return Real(price, sum(part.hour for part in parts), life)


CURRENCY = {"road": "£", "tram": "€", "rail": "€", "ship": "$", "air": "$"}

# Working lives, the years an operator keeps a vehicle in service, with sources ("estimate" where none was found).
TRAM_LIFE = Life(30, "a light rail vehicle's average service life (tuvsud.com, 2021), Luas's 30 year design life")
DIESEL_LOCO_LIFE = Life(30, "rolling stock 25-40 years (Angel Trains accounts, 2025), Polish locomotives retired at 32")
ELECTRIC_LOCO_LIFE = Life(35, "rolling stock 25-40 years (Angel Trains accounts, 2025), electrics at the longer end (estimate)")
UNIT_LIFE = Life(30, "trains 30-35 years (Rail magazine's rolling stock panel, 2018)")
WAGON_LIFE = Life(35, "Polish freight wagons retired at 35 after repairs (czasopisma.bg.ug.edu.pl)")
COACH_LIFE = Life(35, "rolling stock 25-40 years (Angel Trains, 2025), SBB coaches retired past 40")
CARGO_SHIP_LIFE = Life(28, "bulk carriers scrapped at 30 (Xclusiv, 2023), container ships at 28 (Alphaliner, 2023)")
TANKER_SHIP_LIFE = Life(25, "ships scrapped at 22-27 by type (Danish EPA study, 2003)")
FERRY_LIFE = Life(30, "Maine DOT's ferry planning life (2021)")
FAST_CRAFT_LIFE = Life(25, "about 25 years for fast ferries (Alaska DOT, 2008)")
WORKBOAT_LIFE = Life(25, "tugs depreciated over 25 years (SEC filing, 2020)")
TURBOPROP_LIFE = Life(25, "estimate, the ATR's 70,000 cycle design life outlasting it (finnair.com)")
REGIONAL_JET_LIFE = Life(22, "regional jets down to 60% active at about 20 years (Avolon, 2014)")
NARROW_BODY_LIFE = Life(23, "Ryanair's 23 years from manufacture (20-F, 2023), easyJet's 23 for the neo (2023)")
WIDE_BODY_LIFE = Life(25, "wide-bodies retired at 24.2 years (IBA, 2024)")
FREIGHTER_LIFE = Life(30, "the 777's 30 year design service objective (Boeing, 1997)")

# Road, 2024 UK, ex VAT. Diesel £1.45 a litre (RHA fleet price). Drivers with employer costs £20 an hour, HGV £24, bus
# £22 (estimates from DWP job adverts at £14-20). Euro prices at £0.87.
GBP_A_EUR = 0.87
TRUCK_LIFE = Life(12, "estimate, beside DHL's 5-20 years for its fleet (2024) and Europe's trucks averaging 14 years old (ACEA, 2026)")
LIGHT = Real(55_000, 42, TRUCK_LIFE)  # new 2024 MAN TGL 8.190 with a 21 ft box £55,000 (gumtree.com, autotrader.co.uk). Driver £20, 12.5 L £18, upkeep £4
# A fridge body and its unit add 30-60% to a 7.5 t box (estimate beside a van's £10-20k conversion on a £17-22k chassis,
# glaciervehicles.com), a direct drive unit 1 L an hour and £1 of upkeep.
LIGHT_FRIDGE = Real(77_000, 44.5, TRUCK_LIFE)
LIGHT_FUEL = Real(80_000, 43, TRUCK_LIFE)  # an ADR tank, pump and meter about £35,000 on a £45,000 chassis (estimate), upkeep £5
LIGHT_MILK = Real(75_000, 43, TRUCK_LIFE)  # a stainless insulated tank about £30,000 on the chassis (estimate), upkeep £5
# Tipper, dropside and livestock bodies come within a tenth of a box (a Transit tipper £43,000 against its box van's £44,300,
# trustford.co.uk), so they keep the box truck's price.
# Transit Custom 280 L1 Leader £32,350 list (gateway2lease.com, 2024), the 1 t van. Driver £20, 4 L £6, upkeep £2: 0.6 and 0.67
VAN = Real(33_000, 28, Life(10, "Royal Mail depreciates its vans over 9 years (whatvan.co.uk), Europe's average 12.5 years old (ACEA)"))
# DAF XF 480 FT new €99,900 (truckscout24.com, 2025), €89,900 in Poland (2024). Driver £24, 22 L £32, upkeep £6
TRACTOR = Real(87_000, 62, Life(7, "Werner depreciates tractors over 80 months (10-K, 2025), then they sell on"))
TRACTOR_TARE_T = 7.3  # a 4x2 DAF XF with fuel (estimate)
SEMI_GROSS_T = 40  # the EU's 5 axle limit, since every weight and size follows European limits (user, 2026-10-20)
# 30 seat diesel midibus, 9-10.5 m: McGill's 26 Enviro200 MMC for £4.8m, £185,000 each (cbwmagazine.com, 2018), Ilawa's 7
# Urbino 10.5 for 7.6m zloty, €245,000 each (infoilawa.pl, 2020), Otokar's 9.2 m Vectio under €217,000 (2023). Driver £22,
# 10 L £14, upkeep £5
MIDIBUS = Real(180_000, 41, Life(12, "Lothian depreciates buses over 12 years (2019), VDV counts 12, inside FirstGroup's 7-17"))
# The big bus is a diesel double decker, 72-85 seats: Bluestar's 16 Enviro400 MMC for £5m, £312,500 each (busandcoachbuyer.com,
# 2024), Bus Vannin's 6 StreetDeck for £1.44m, £239,500 each (iomtoday.co.im, 2024), a new Enviro400 £296,000 at a dealer. A 12 m
# diesel city bus costs about the same, €250-320k (Coburg, 2025, and Zawiercie's tender, €275,000 each, 2026). Driver £22, 12 L £18,
# upkeep £6
DECKER = Real(270_000, 46, Life(14, "TfL's planned working life for a London double decker (2012), FTA's 14 for a 12 m bus"))
# 12 m battery city bus, depot charged: German subsidy buys 2018-23 averaged €577,000 net list (PwC for BMWK, 2024), VDV's €570,000
# against €220,000 diesel (2019), Torun's Urbino 12 electric 2.56m zloty net. Chargers are priced apart.
E_BUS_LIST = 577_000 * GBP_A_EUR
# An operator pays the diesel's price and 20% of the gap: Germany's federal bus funding from 2021 pays 80% of the extra cost over a
# diesel (BMDV, Richtlinie zur Förderung alternativer Antriebe von Bussen im Personenverkehr), Poland's NFOSiGW grants alike (user,
# 2026-11-19). Driver £22, power £3.90 an hour (1.3 kWh/km at the decker's 29 km an hour, €0.12 a kWh), upkeep 30% under diesel £4.20 (Zenobe's
# and Klimaview's models assume 0.7, no measured European figure found). Life 15: Daimler sees 15 years with one battery change.
E_BUS = Real(DECKER.price + 0.2 * (E_BUS_LIST - DECKER.price), 30,
	Life(15, "Daimler Buses sees 15 years with one battery change, PwC for BMWK assumes 12 (2024)"))
# 12 m two-axle diesel coach: Daish's 6 Tourismo for £1.7m, £283,000 each (coachtoursuk.com, 2025), Belle Vue's 23 Yutong GT12
# £261,000 each (2024). Driver £22, 21 L £30 at its higher speed, upkeep £6
TOURING_COACH = Real(280_000, 58, Life(10, "coaches replaced at 7-10 years before 2020, 9-10 since (American Bus Association, 2023), inside National Express's 8-15"))


@dataclass(frozen=True)
class Trailer:
	"""A real 13.6 m tri-axle semi trailer: its price, its own hour (upkeep and any fridge unit's fuel), life and tare."""

	kind: str
	real: Real
	tare: float  # t
	source: str
	litres: int = 0  # a tank's size, which caps its load


def from_euros(price: float) -> float:
	return price * GBP_A_EUR


TRAILER_LIFE = Life(13, "a dry van trailer traded in at 12.6 years, a reefer at 12.8 (NPTC, 2022), Denby's Schmitz trailers planned for 15")
FLATBED_LIFE = Life(17, "a flatbed traded in at 17.5 years (NPTC, 2022)")
TANK_LIFE = Life(18, "a bulk tank traded in at 18 years (NPTC, 2022), fuel tankers run 16-20 (commercialmotor.com, 2005)")
FRIDGE_UNIT_LIFE = Life(8, "renewed at 20,000-25,000 running hours (think.ing.com, 2026), 5-10 years (TMC survey, trucknews.com)")
FRIDGE_FUEL = 2.7 * 1.45  # a trailer unit's 2.7 L an hour (commercialmotor.com, 2009)
CURTAINSIDER = Trailer("curtainsider", Real(from_euros(30_000), 2, TRAILER_LIFE), 6.5,
	"new Schmitz Curtainsider €29,900, tare 6.5 t (truckscout24.com dealer listings, 2026)")
REEFER_TRAILER = Trailer("reefer", combined(Real(from_euros(30_000), 2, TRAILER_LIFE), Real(from_euros(22_000), FRIDGE_FUEL + 1, FRIDGE_UNIT_LIFE)),
	9.0, "new Krone and Schmitz reefers with a Carrier Vector 1550 €49,900-57,490, tare about 9 t (truckscout24.com, 2026),"
	" the unit about €22,000 of it (estimate)")
MULTI_TEMP_TRAILER = Trailer("multi-temperature reefer",
	combined(Real(from_euros(32_000), 2.5, TRAILER_LIFE), Real(from_euros(30_000), 1.1 * FRIDGE_FUEL + 1.5, FRIDGE_UNIT_LIFE)), 9.8,
	"a reefer with 2 or 3 zones, bulkheads and a multi-temperature unit, as Tesco's and Chiltern's run, about €10,000 and 0.8 t"
	" over a plain reefer (estimate, no new price found)")
FUEL_TRAILER = Trailer("fuel tank", Real(from_euros(60_000), 2, TANK_LIFE), 5.4,
	"an aluminium ADR tank of 38,000 L in 6-8 compartments, tare 5.2-5.6 t (Feldbinder 44.6 m³ 5.2 t, truck1.com, Magyar 38 m³"
	" 5.56 t, truckscout24.com), about €60,000 new (estimate from used 2007-2012 tanks at €30,000-37,000)", 38_000)
MILK_TRAILER = Trailer("milk tank", Real(from_euros(55_000), 2, TANK_LIFE), 5.8,
	"an insulated stainless 30,000 L tank, tare 5.7-5.8 t (maschinensucher.de listings), about €55,000 new (estimate)", 30_000)
TIPPER_TRAILER = Trailer("tipper", Real(from_euros(45_000), 2.5, Life(13, "estimate, as a dry van trailer")), 6.0,
	"new Reisch aluminium tipper, 50 m³, €46,600, tare 6.0 t (truckscout24.de, 2026)")
FLATBED_TRAILER = Trailer("flatbed", Real(from_euros(28_000), 1.5, FLATBED_LIFE), 5.5,
	"a plain flat about a curtainsider's price less its curtains, tare about 5.5 t (estimate)")

# Trams, euros. Prices are contract totals over units: Bologna's Urbos €3.9m, Toulouse, Brest and Besancon's Citadis €3.5m
# (railway-technology.com, railway-news.com). Hours are estimates: driver €30, energy 3.5 kWh/km, upkeep €3/km at 20 km/h.
PASSENGER_TRAM = Real(3_700_000, 105, TRAM_LIFE)
TRAM_CAR = Real(1_250_000, 55, TRAM_LIFE)  # a one-car tram the bus's length, a third of a 33 m tram by length, its driver whole (estimate)
TRAM_DRIVER_HOUR = 30  # of the car's €55, the rest its energy and upkeep, which a set pays per car

# Rail, euros. Drivers €50 an hour with employer costs (Berliner Kurier, €25-29 gross); diesel €1.10, power €0.12 a kWh.
GRAVITA_REAL = Real(1_900_000, 210, DIESEL_LOCO_LIFE)  # DB's 130 for €250m (railwaygazette.com), 100 L €110, upkeep €50, driver
BR66_REAL = Real(3_400_000, 450, DIESEL_LOCO_LIFE)  # £3m a new diesel (DB Cargo, Rail UK 2018), 250 L €275, upkeep €2/km €120, driver
BR67_REAL = Real(3_400_000, 490, DIESEL_LOCO_LIFE)  # the 66's price, as in their orders (Wikipedia), 220 L €240, upkeep €2/km at 100 km/h, driver
TRAXX_REAL = Real(3_500_000, 350, ELECTRIC_LOCO_LIFE)  # €3.3-3.9m (Bombardier, Akiem), 2,000 kWh €240, upkeep €60, driver
TAURUS_REAL = Real(3_200_000, 350, ELECTRIC_LOCO_LIFE)  # estimate, below the Vectron's €3.5-4.1m (railjournal.com), 1,500 kWh €180, upkeep €120, driver
LINT_REAL = Real(3_700_000, 235, UNIT_LIFE)  # Bavaria's 41 for €150m (Alstom), 1 L/km €70, upkeep €100, driver at 60 km/h (estimate)
# The 8-car DB 403 at today's price, DB's 73 ICE 3neo for €2.5bn, €34m each (2024), where the 403 cost €20-25m as built
# (Stuttgarter Zeitung). 4,000 kWh €480, upkeep €4/km at 200 km/h, driver (estimates)
ICE3_REAL = Real(17_000_000, 665, UNIT_LIFE)  # half of the 8-car set's order price and hour, since it sells as 4 cars
# Shanghai's 5-section Transrapid, estimated: the order of under DM 2bn bought its line's 4 trains with the drive and control
# (de.wikipedia). 5,000 kWh €600, upkeep €4/km at 250 km/h, driver (estimates)
TRANSRAPID_REAL = Real(50_000_000, 1_650, UNIT_LIFE)
# JR Central's 16-car L0, estimated at twice the Transrapid. 30,000 kWh €3,600, upkeep €2/km at 500 km/h, driver (estimates)
L0_REAL = Real(100_000_000, 4_650, UNIT_LIFE)
FLIRT_REAL = Real(4_500_000, 200, UNIT_LIFE)  # 2 cars for its 100 seats, two thirds of GYSEV's 4 car €6.85m (railwaygazette.com), €3.3 a train-km at 60 km/h
WAGON_UPKEEP = 1.5  # €0.025/km at 60 km/h (estimate, €1,500-3,000 a wagon a year)
HOPPER_REAL = Real(120_000, WAGON_UPKEEP, WAGON_LIFE)  # wagons €90-130k, a flat €60-90k (estimates beside PCC's €145k 80 ft flats, rollingstockworld.com)
TANK_REAL = Real(120_000, WAGON_UPKEEP, WAGON_LIFE)
BOX_REAL = Real(130_000, WAGON_UPKEEP, WAGON_LIFE)
FRIDGE_BOX_REAL = Real(150_000, WAGON_UPKEEP, WAGON_LIFE)  # insulated, about 15% over its plain wagon (estimate)
FRIDGE_TANK_REAL = Real(140_000, WAGON_UPKEEP, WAGON_LIFE)
FLAT_REAL = Real(80_000, WAGON_UPKEEP, WAGON_LIFE)
LIVESTOCK_REAL = Real(110_000, WAGON_UPKEEP, WAGON_LIFE)
COACH_REAL = Real(2_000_000, 75, COACH_LIFE)  # a modern locomotive-hauled coach €2-3m, upkeep €0.75/km at 100 km/h (estimates)
# A coach's body and bogies without its seats and fit-out, below the $2.3m each of Amtrak's 130 Viewliner II cars, 55 of them
# baggage cars ($298m, CAF, 2010), upkeep €0.5/km at 100 km/h (estimates)
MAIL_COACH_REAL = Real(1_500_000, 50, COACH_LIFE)

# Ships, dollars. Cargo ships scale from a 4,000 t coaster ($11m, $3,000 a day and 5.5 t of gas oil a day) to a 37,000 t
# handysize bulker ($32m from Ciner's and others' orders, splash247.com, $5,500 a day and 22 t of fuel), estimates beside
# OpCost's and Drewry's daily costs. That gives price as tonnes to the 0.48 and an hour as tonnes to the 0.455.
COASTER_T = 4_000
COASTER_PRICE = 11_000_000
COASTER_HOUR = 295
SHIP_PRICE_POWER = 0.48
SHIP_HOUR_POWER = 0.455
SHIP_LEAST_HOUR = 60  # a crew of two and a small engine, whatever the load (estimate)
SHIP_KINDS = {"bulk": (1, 1), "tanker": (1.36, 1.15), "reefer": (1.3, 1.1), "livestock": (1.5, 1.2), "dredger": (3, 1.3)}  # price and hour against a dry ship: a coastal product tanker $12-18m, a livestock carrier $40-60m, a small hopper dredger $15-20m (estimates)
FERRY_REAL = Real(6_000_000, 220, FERRY_LIFE)  # 100 passengers, $4-8m, $2,000 a day and 150 L/h (estimates)
FAST_CRAFT_REAL = Real(12_000_000, 1_050, FAST_CRAFT_LIFE)  # 400 passengers: Austal's 450 seat AUD 16m (bairdmaritime.com), Kitsap's 300 seat $11.5m, 1,000 L/h
WORKBOAT_REAL = Real(1_000_000, 60, WORKBOAT_LIFE)  # $0.5-2m, $450 a day and 50 L/h (estimates)

# Aircraft, dollars, market values new (list prices sell at half or less). Block hours without ownership, fuel at $0.80 a kg.
ATR42_REAL = Real(19_000_000, 1_400, TURBOPROP_LIFE)  # estimate below the ATR 72-600's $20.1m market (Wikipedia) and its $1,600 an hour
E190_REAL = Real(34_000_000, 3_100, REGIONAL_JET_LIFE)  # E190-E2 market $34m (Wikipedia), 1,800 kg/h, crew $700, upkeep $1,000
A320_REAL = Real(49_000_000, 3_850, NARROW_BODY_LIFE)  # A320neo market $49m of a $110.6m list (Wikipedia), 2,300 kg/h, crew $800, upkeep $1,200
A330_REAL = Real(100_000_000, 8_900, WIDE_BODY_LIFE)  # A330-300 at 38% of a $264m list (estimate), 5,800 kg/h, crew $1,800, upkeep $2,500
BIG_FREIGHTER_REAL = Real(160_000_000, 10_000, FREIGHTER_LIFE)  # a 777F, new with the 747-400 BCF's payload, at 45% of a $352m list (estimate), 7.5 t/h


def ship_real(load: float, cargo: str, kind: str = "bulk") -> Real:
	"""A cargo ship's real figures at the mod's load, scaled from the coaster by size."""
	price_times, hour_times = SHIP_KINDS[kind]
	size = load * CARGOS[cargo].tonnes / COASTER_T
	price = COASTER_PRICE * size ** SHIP_PRICE_POWER * price_times
	hour = COASTER_HOUR * size ** SHIP_HOUR_POWER * hour_times
	life = TANKER_SHIP_LIFE if kind == "tanker" else CARGO_SHIP_LIFE
	return Real(price, max(hour, SHIP_LEAST_HOUR), life)


def amount(value: float, unit: str) -> str:
	"""An amount rounded for the page, small tonnages to a tenth, small crates and bags to a tenth below 10."""
	if value < 10 and round(value, 1) != round(value):
		return f"{value:.1f} {unit}"
	return f"{value:,.0f} {unit}"


@dataclass(frozen=True)
class Figure:
	job_title: str
	name: str
	load: float  # in its cargo's unit, the design train's for a locomotive
	cargo: str
	speed: int  # km/h
	speed_from: str  # "real" (the real model's or class's top speed), "ladder" (the set's own speed ladder), "motorway" (raised for motorways, user 2026-10-29) or the art set's figure
	work: Job
	speed_alt: str = ""  # the other figure, where it differs a lot
	load_alt: str = ""  # the design or recorded load, where ours differs, or a head count
	source: str = ""  # a PRODUCERS key
	cars: int = 0  # a locomotive's design train, wagons or coaches priced apart
	car: bool = False  # a wagon or coach
	city_airport: bool = False
	real: Real = field(kw_only=True)
	trailer: Trailer | None = field(default=None, kw_only=True)
	burn: Burn | None = field(default=None, kw_only=True)  # None for a wagon or coach
	off_sale: int | None = field(default=None, kw_only=True)  # the year a law ends its sale, the game's peeps_off_sale/<year> badge

	@property
	def both_ways(self) -> bool:
		return self.cargo in ("PASS", "MAIL")

	@property
	def tonnes(self) -> float:
		return self.load * CARGOS[self.cargo].tonnes


def head_count(tonnes: float) -> str:
	return f"about {tonnes * 1000 / CATTLE_KG:.0f} cattle or {round(tonnes * 1000 / SHEEP_KG, -1):.0f} sheep"


def litres_t(litres: float, kg_a_litre: float, what: str) -> str:
	return f"{litres * kg_a_litre / 1000:.1f} t of {what}"


WAGON_T = 25
VAN_T = 1
TRAM_T = LIGHT_T  # a freight tram car carries its light truck's load (user, 2026-10-20)
FUEL_LIGHT_L = 3_500  # a 7.5 t rigid's tank
MILK_LIGHT_L = 3_000  # a small farm collection tanker
COACH_SEATS = 70
HEAVY_WAGONS = 12
FAST_COACHES = 6
HEAVY = HEAVY_WAGONS * WAGON_T
FAST = FAST_COACHES * COACH_SEATS
MAIL_VAN_BAGS = round(VAN_T * 1000 / MAIL_BAG_KG)
MAIL_TRAM_BAGS = round(TRAM_T * 1000 / MAIL_BAG_KG)
MAIL_COACH_BAGS = round(WAGON_T * 1000 / MAIL_BAG_KG)
MAIL_BOAT_BAGS = 600  # 7.5 t, the mass the first draft's 30 bags had at 250 kg

# Each model's burn a 100 km driven, from 2020 on. A newer model burns less. Power is drawn at the pantograph.
CITY_BUS_BURN = Burn("diesel", 30, "a 10.5 m midibus in town service (estimate)")
DECKER_BURN = Burn("diesel", 41, "a Euro VI double decker on the London bus cycle, 2.4 km/L (Zemo Partnership LowCVP tests, 2021)")
E_BUS_BURN = Burn("power", 130, "German 12 m battery buses in service, 1.1 kWh/km in summer and 1.5 in winter (PwC for BMWK, 2024)")
COACH_BURN = Burn("diesel", 25, "a 12 m touring coach, 24-27 L (busnetz.de fleet figures, 2020)")
VAN_BURN = Burn("diesel", 8.4, "a 2020 Ford Transit's 7.3 L WLTP and 15% in delivery work (estimate)")
LIGHT_BURN = Burn("diesel", 18, "a 7.5 t MAN TGL in regional delivery, 17-19 L (MAN and trade tests, 2020)")
SEMI_BURN = Burn("diesel", 28, "a 40 t DAF XF in long haul, 27-29 L (DAF and trade tests, 2021)")
PASSENGER_TRAM_BURN = Burn("power", 350, "the money table's 3.5 kWh/km for a 33 m tram")
TRAM_CAR_BURN = Burn("power", 120, "a one-car tram a third of the 33 m tram's length (estimate)")
GRAVITA_BURN = Burn("diesel", 200, "a 1,000 kW light freight diesel with 4 wagons (estimate)")
BR66_BURN = Burn("diesel", 400, "a Class 66 with 12 loaded wagons, 3.5-4.5 L/km (estimate beside freight operators' figures)")
BR67_BURN = Burn("diesel", 220, "the money table's 220 L at 100 km/h")
TRAXX_BURN = Burn("power", 1_200, "a 500 t freight train at 24 Wh a gross tonne-km (estimate)")
TAURUS_BURN = Burn("power", 1_300, "a Taurus with 6 coaches at 230 km/h (estimate)")
LINT_BURN = Burn("diesel", 100, "the money table's 1 L/km for a Lint 41")
ICE3_BURN = Burn("power", 900, "half an 8-car ICE 3 at 300 km/h, 18 kWh/km for the set (estimate beside DB's figures)")
TRANSRAPID_BURN = Burn("power", 1_400, "Shanghai's Transrapid at 430 km/h, 14 kWh/km (estimate)")
L0_BURN = Burn("power", 7_400, "JR Central's 16-car L0 at 500 km/h, 74 kWh/km, three times the Tokaido Shinkansen a seat (estimate)")
FLIRT_BURN = Burn("power", 300, "a 2-car Flirt in regional service, 3 kWh/km (estimate)")
FERRY_BURN = Burn("marine", 600, "the money table's 150 L/h at 25 km/h")
FAST_CRAFT_BURN = Burn("marine", 1_500, "the money table's 1,000 L/h for a fast catamaran, at 65 km/h")
WORKBOAT_BURN = Burn("marine", 250, "the money table's 50 L/h at 20 km/h")
ATR42_BURN = Burn("jet", 175, "an ATR 42-500's block burn and 10% for the older -300 (estimate beside ATR's figures)")
E190_BURN = Burn("jet", 405, "the money table's 1,800 kg/h for an E190-E2 at 550 km/h")
A320_BURN = Burn("jet", 391, "the money table's 2,300 kg/h for an A320neo at 730 km/h")
A330_BURN = Burn("jet", 781, "the money table's 5,800 kg/h for an A330-300 at 920 km/h")
BIG_FREIGHTER_BURN = Burn("jet", 1_400, "a 747-400F's 10.5 t/h at 900 km/h (estimate)")
# A coaster burns 5.5 t of gas oil a day at 11 knots and a handysize 22 t at 14 knots (the money table's ships). Burn
# scales with tonnes to the power 0.55 between them, and no ship burns less than a workboat.
COASTER_BURN = 1_200
SHIP_BURN_POWER = 0.55
SHIP_LEAST_BURN = 150


def ship_burn(load: float, cargo: str) -> Burn:
	size = load * CARGOS[cargo].tonnes / COASTER_T
	per_100km = max(COASTER_BURN * size ** SHIP_BURN_POWER, SHIP_LEAST_BURN)
	return Burn("marine", per_100km, "scaled from a coaster by size")


GRAVITA = Figure("Light freight", "DB 261 'Gravita 10BB' (Diesel)", 4 * WAGON_T, "COAL", 100, "real", PRADINGTOWN_POWER, cars=4,
	source="coal mine", real=GRAVITA_REAL, burn=GRAVITA_BURN)
HOPPER = Figure("Hopper wagon", "2cc 5th Gen Self-discharging Hopper (Type 1)", WAGON_T, "COAL", 120, "real", PRADINGTOWN_POWER,
	load_alt="design 65 t", source="coal mine", car=True, real=HOPPER_REAL)
COACH = Figure("Coach", "2cc High Speed Coach", COACH_SEATS, "PASS", 230, "real", PRADINGTOWN_RIDES, car=True, real=COACH_REAL)
MAIL_COACH = Figure("Mail coach", "2cc High Speed Mail Coach", MAIL_COACH_BAGS, "MAIL", 230, "real", PRADINGTOWN_MAIL,
	load_alt=f"{MAIL_BAG_KG:g} kg a bag", car=True, real=MAIL_COACH_REAL)
# Never sold (user, 2026-11-12). It stays a reference beside the Taurus, so the coaches' share of running pools both trains.
FAST_TRAIN = Figure("Fast passenger", "BR 67 (Diesel)", FAST, "PASS", 200, "real", PRADINGTOWN_RIDES, cars=FAST_COACHES, real=BR67_REAL,
	burn=BR67_BURN)
LINT = Figure("Local passenger unit", "Arriva Lint 41 (DMU)", 146, "PASS", 120, "real", PRADINGTOWN_RIDES, real=LINT_REAL,
	burn=LINT_BURN)
TAURUS = Figure("Electric fast passenger", "DB 182 ES64U 'Taurus' (Electric)", FAST, "PASS", 230, "real", PRADINGTOWN_RIDES,
	cars=FAST_COACHES, real=TAURUS_REAL, burn=TAURUS_BURN)
ICE3 = Figure("High speed train", "DB 403 'ICE3' (EMU)", 217, "PASS", 330, "real", PRADINGTOWN_RIDES, real=ICE3_REAL, burn=ICE3_BURN)
TRANSRAPID = Figure("Maglev train", "Shanghai Transrapid (Maglev)", 464, "PASS", 431, "real", PRADINGTOWN_RIDES,
	real=TRANSRAPID_REAL, burn=TRANSRAPID_BURN)
L0 = Figure("Superconducting maglev train", "L0", 1_000, "PASS", 500, "real", PRADINGTOWN_RIDES, real=L0_REAL, burn=L0_BURN)
# No longer sold (user, 2026-11-12), since the Lint does its job. Its item stays so the games that bought it keep running it.
FLIRT = Figure("Electric local unit", "SBB RABe 523 'Flirt' (EMU)", 100, "PASS", 160, "real", PRADINGTOWN_RIDES, real=FLIRT_REAL,
	burn=FLIRT_BURN)
RAIL = (
	GRAVITA,
	LINT,
	TAURUS,
	ICE3,
	TRANSRAPID,
	L0,
	Figure("Box wagon", "2cc 5th Gen Boxcar (Type 1)", 250, "GOOD", 120, "real", PRADINGTOWN_GOODS, load_alt="design 63", car=True,
		real=BOX_REAL),
	Figure("Fridge box wagon", "2cc 5th Gen Boxcar (Type 2)", WAGON_T, "VEG_", 120, "real", PRADINGTOWN_VEG, load_alt="design 63",
		source="greenhouse", car=True, real=FRIDGE_BOX_REAL),
	Figure("Tanker wagon", "2cc 4th Gen Tanker", 25_000, "OIL_", 120, "ladder", WELLS_OIL, "2cc 101", "design 80,000 L", source="wells",
		car=True, real=TANK_REAL),
	Figure("Fridge tanker wagon", "2cc 5th Gen Tanker", 25_000, "MILK", 120, "real", PRADINGTOWN_MILK, load_alt="design 95,000 L",
		source="dairy", car=True, real=FRIDGE_TANK_REAL),
	HOPPER,
	Figure("Flatbed wagon", "2cc 5th Gen Flatcar", WAGON_T, "STEL", 120, "real", PLARDSTON_STEEL, load_alt="design 60 crates",
		source="steel mill", car=True, real=FLAT_REAL),
	Figure("Livestock wagon", "OpenGFX+ Livestock Van", WAGON_T, "LVST", 120, "ladder", PRADINGTOWN_LIVESTOCK, "OpenGFX+ 160",
		head_count(WAGON_T), source="mixed", car=True, real=LIVESTOCK_REAL),
	COACH,
	MAIL_COACH,
)
# What real European heavy rail freight costs: a BR 66 or a TRAXX, the engines that haul most of it, each with 12 wagons. Never
# sold. The set's Taurus does this job. These two trains are the money table's reference to reality: the diesel train sets rail's
# level, and both pool the freight wagons' share of running.
HEAVY_REFERENCE = Figure("Heavy freight", "BR 66 (Diesel)", HEAVY, "WOOD", 120, "real", PLARDSTON_WOOD, cars=HEAVY_WAGONS,
	source="forest", real=BR66_REAL, burn=BR66_BURN)
ELECTRIC_HEAVY_REFERENCE = Figure("Electric heavy freight", "DB 185 TRAXX F140 (Electric)", HEAVY, "IORE", 140, "real", ORE_MINE,
	cars=HEAVY_WAGONS, source="ore mine", real=TRAXX_REAL, burn=TRAXX_BURN)
REFERENCE_TRAINS = (HEAVY_REFERENCE, ELECTRIC_HEAVY_REFERENCE, FAST_TRAIN)
# Trains the set once sold. Their items stay, unsold, so a game that bought one keeps running it until Replace fleet swaps it.
RETIRED_RAIL = (FAST_TRAIN, FLIRT)
# Never sold, since the big bus does its job (user, 2026-10-29). Its item stays so the saves that run it load.
CITY_BUS = Figure("City bus, 30 seats", "City bus", 30, "PASS", 110, "motorway", PRADINGTOWN_RIDES, real=MIDIBUS,
	burn=CITY_BUS_BURN)
# Off sale from 2035: all new city buses zero-emission from then (Regulation (EU) 2024/1610). Coaches between towns are exempt.
BIG_BUS = Figure("Big bus, about 70 seats", "Topley Bus (Diesel)", 72, "PASS", 110, "motorway", PRADINGTOWN_RIDES, real=DECKER,
	burn=DECKER_BURN, off_sale=2035)
# Under the EU's 19.5 t gross for two-axle buses (Directive 2015/719) an eCitaro weighs 13.44 t empty and carries about 88 against
# a Citaro's 106 (Daimler's 2018 premiere and its eCitaro facts), 0.83, so the big bus's 72 gives 60. The low end is an Urbino 12
# electric tested under the old 18 t, 70 against its diesel twin's 110 (Bus Blickpunkt, 2020 and 2015). Real top speed 80 km/h.
ELECTRIC_BUS = Figure("Electric bus, about 60 riders", "Electric bus", 60, "PASS", 110, "motorway", PRADINGTOWN_RIDES,
	speed_alt="real 80 km/h", load_alt="real 88 against 106 diesel", real=E_BUS, burn=E_BUS_BURN)
ROAD_COACH = Figure("Coach, about 40 seats", "Acton Coach (Diesel)", 40, "PASS", 130, "motorway", PRADINGTOWN_RIDES, "Road Hog 144",
	real=TOURING_COACH, burn=COACH_BURN)
PARCEL_VAN = Figure("Parcel van, 1 t", "Parcel van", MAIL_VAN_BAGS, "MAIL", 130, "motorway", PRADINGTOWN_MAIL,
	load_alt=f"{MAIL_BAG_KG:g} kg a bag", real=VAN, burn=VAN_BURN)
GROCERY_TRUCK = Figure("Grocery truck, 3 t", "Grocery truck", LIGHT_T, "FOOD", 130, "motorway", PLARDSTON_FOOD, real=LIGHT_FRIDGE,
	burn=LIGHT_BURN)
BOX_TRUCK = Figure("Box truck, 3 t", "Box truck", 30, "GOOD", 130, "motorway", PRADINGTOWN_GOODS, real=LIGHT, burn=LIGHT_BURN)
FUEL_TRUCK = Figure("Fuel tanker, 3,500 L", "Fuel tanker", FUEL_LIGHT_L, "PETR", 130, "motorway", PLARDSTON_FUEL,
	load_alt=litres_t(FUEL_LIGHT_L, FUEL_KG_L, "fuel"), source="refinery", real=LIGHT_FUEL, burn=LIGHT_BURN)


def semi_load(trailer: Trailer, cargo: str) -> float:
	"""What the trailer carries at the semi's gross weight, a tank no more than its litres, in whole tonnes, tens of crates or
	500 L."""
	unit = CARGOS[cargo]
	payload = SEMI_GROSS_T - TRACTOR_TARE_T - trailer.tare
	if trailer.litres:
		return min(trailer.litres, payload / unit.tonnes // 500 * 500)
	step = 10 if unit.unit == "crates" else 1
	return payload / unit.tonnes // step * step


def semi(trailer: Trailer, cargo: str, work: Job, source: str = "", load_alt: str = "") -> Figure:
	"""A semi: the tractor and one trailer, bought and run together."""
	load = semi_load(trailer, cargo)
	title = f"Semi, {trailer.kind}, {amount(load, CARGOS[cargo].unit)}"
	return Figure(title, f"Semi tractor, {trailer.kind}", load, cargo, 110, "motorway", work, load_alt=load_alt, source=source,
		real=combined(TRACTOR, trailer.real), trailer=trailer, burn=SEMI_BURN)


BOX_SEMI = semi(CURTAINSIDER, "GOOD", PRADINGTOWN_GOODS_EDGE)
REEFER_SEMI = semi(REEFER_TRAILER, "VEG_", PRADINGTOWN_VEG_EDGE, "greenhouse")
GROCERY_SEMI = semi(MULTI_TEMP_TRAILER, "FOOD", PRADINGTOWN_FOOD_EDGE)
FUEL_SEMI = semi(FUEL_TRAILER, "PETR", PRADINGTOWN_FUEL_EDGE, "refinery",
	litres_t(semi_load(FUEL_TRAILER, "PETR"), FUEL_KG_L, "fuel"))
MILK_SEMI = semi(MILK_TRAILER, "MILK", DAIRY_FARM_MILK, "dairy")
TIPPER_SEMI = semi(TIPPER_TRAILER, "COAL", PRADINGTOWN_POWER, "coal mine")
FLATBED_SEMI = semi(FLATBED_TRAILER, "STEL", PLARDSTON_STEEL, "steel mill")
SEMIS = (BOX_SEMI, REEFER_SEMI, GROCERY_SEMI, FUEL_SEMI, MILK_SEMI, TIPPER_SEMI, FLATBED_SEMI)
ROAD = (
	BIG_BUS,
	ELECTRIC_BUS,
	ROAD_COACH,
	PARCEL_VAN,
	GROCERY_TRUCK,
	BOX_TRUCK,
	FUEL_TRUCK,
	Figure("Milk tanker, 3,000 L", "Milk tanker", MILK_LIGHT_L, "MILK", 130, "motorway", PRADINGTOWN_MILK, source="dairy", real=LIGHT_MILK,
		burn=LIGHT_BURN),
	Figure("Livestock truck, 3 t", "Livestock truck", LIGHT_T, "LVST", 130, "motorway", PRADINGTOWN_LIVESTOCK, load_alt=head_count(LIGHT_T),
		source="mixed", real=LIGHT, burn=LIGHT_BURN),
	Figure("Tipper, 3 t", "Tipper", LIGHT_T, "GRAI", 130, "motorway", PRADINGTOWN_GRAIN, source="arable", real=LIGHT,
		burn=LIGHT_BURN),
	Figure("Flatbed, 3 t", "Flatbed", LIGHT_T, "GLAS", 130, "motorway", PLARDSTON_GLASS, real=LIGHT, burn=LIGHT_BURN),
	*SEMIS,
)
RECORDED_TRAM = "recorded about 10 t"
PASSENGER_TRAM_FIGURE = Figure("Passenger tram", "Twinhills Passenger Tram (Electric)", 140, "PASS", 70, "real", PRADINGTOWN_RIDES,
	"Road Hog 96", real=PASSENGER_TRAM, burn=PASSENGER_TRAM_BURN)
# Two Twinhills coupled under one driver, so a big city's line carries 280 seats at once (DESIGN.md City transit).
PASSENGER_TRAM_PAIR = replace(PASSENGER_TRAM_FIGURE, job_title="Passenger tram, 4 cars", name="Twinhills Passenger Tram (Electric), coupled pair",
	load=2 * PASSENGER_TRAM_FIGURE.load, real=Real(2 * PASSENGER_TRAM.price, 2 * PASSENGER_TRAM.hour - TRAM_DRIVER_HOUR, TRAM_LIFE),
	burn=PASSENGER_TRAM_BURN.times(2))
GROCERY_TRAM = Figure("Grocery tram, 3 t", "Sparkford Refrigerated Tram, one car", TRAM_T, "FOOD", 70, "ladder", PLARDSTON_FOOD,
	load_alt=RECORDED_TRAM, real=TRAM_CAR, burn=TRAM_CAR_BURN)
TRAM = (
	PASSENGER_TRAM_FIGURE,
	PASSENGER_TRAM_PAIR,
	Figure("Mail tram", "Singing River Courier Tram (Electric)", MAIL_TRAM_BAGS, "MAIL", 70, "real", PRADINGTOWN_MAIL, "Road Hog 96",
		"design 72 bags", real=TRAM_CAR, burn=TRAM_CAR_BURN),
	GROCERY_TRAM,
	Figure("Box tram, 3 t", "Colbiggan Box Tram, one car", 10 * TRAM_T, "GOOD", 70, "ladder", PRADINGTOWN_GOODS, load_alt=RECORDED_TRAM,
		real=TRAM_CAR, burn=TRAM_CAR_BURN),
	Figure("Tanker tram, 3,500 L", "Catchcan Tanker Tram, one car", FUEL_LIGHT_L, "PETR", 70, "ladder", PLARDSTON_FUEL, "Road Hog 56",
		"recorded about 10,000 L", source="refinery", real=TRAM_CAR, burn=TRAM_CAR_BURN),
	Figure("Milk tram, 3,000 L", "Bottlebrook Edibles Tanker Tram, one car", MILK_LIGHT_L, "MILK", 70, "ladder", PRADINGTOWN_MILK,
		load_alt="recorded about 10,000 L", source="dairy", real=TRAM_CAR, burn=TRAM_CAR_BURN),
	Figure("Hopper tram, 3 t", "Thurlbear Covered Hopper Tram, one car", TRAM_T, "GRAI", 70, "ladder", PRADINGTOWN_GRAIN,
		load_alt=RECORDED_TRAM, source="arable", real=TRAM_CAR, burn=TRAM_CAR_BURN),
	Figure("Flatbed tram, 3 t", "Stancliffe Flatbed Tram, one car", TRAM_T, "GLAS", 70, "ladder", PLARDSTON_GLASS, load_alt=RECORDED_TRAM,
		real=TRAM_CAR, burn=TRAM_CAR_BURN),
	Figure("Livestock tram, 3 t", "Shotover Livestock Tram, one car", TRAM_T, "LVST", 70, "ladder", PRADINGTOWN_LIVESTOCK,
		load_alt=RECORDED_TRAM, source="mixed", real=TRAM_CAR, burn=TRAM_CAR_BURN),
)
TRAM_SET_CARS = (1, 2, 4)  # the page's sets, of the 1 to 4 the set sells
FREIGHT_TRAMS = tuple(f for f in TRAM if f.cargo not in ("PASS", "MAIL"))


def tram_set(car: Figure, cars: int) -> Figure:
	"""A freight tram of @p cars behind one driver, each car the one-car figure's load, priced by length."""
	hour = TRAM_DRIVER_HOUR + cars * (TRAM_CAR.hour - TRAM_DRIVER_HOUR)
	real = Real(cars * TRAM_CAR.price, hour, TRAM_CAR.life)
	cars_text = f"{cars} car{'s' if cars > 1 else ''}"
	kind = car.job_title.split(",")[0]
	title = f"{kind}, {cars_text}, {amount(cars * car.load, CARGOS[car.cargo].unit)}"
	name = f"{car.name.removesuffix(', one car')}, {cars_text}"
	burn = car.burn.times(cars) if car.burn else None
	return replace(car, job_title=title, name=name, load=cars * car.load, load_alt="", real=real, burn=burn)


TRAM_SETS = tuple(replace(tram_set(GROCERY_TRAM, cars), work=PRADINGTOWN_FOOD) for cars in TRAM_SET_CARS)
# FISH's 100 t on the river barges' load rule, a 1960s two-hold coaster of about 830 t.
BOX_SHIP = Figure("Box ship", "Meteor Freighter", 1_000, "GOOD", 42, "Squid", PRADINGTOWN_GOODS, "real 28", "real 830 t",
	real=ship_real(1_000, "GOOD"), burn=ship_burn(1_000, "GOOD"))
SMALL_BULK_SHIP = Figure("Small bulk ship", "Whitgift Freight Barge", 65, "COAL", 29, "Squid", PRADINGTOWN_POWER, "real 15",
	source="coal mine", real=ship_real(65, "COAL"), burn=ship_burn(65, "COAL"))
BIG_BULK_SHIP = Figure("Big bulk carrier", "Maspalomas Freighter", 1_440, "IORE", 42, "Squid", ORE_MINE, "real 28", source="ore mine",
	real=ship_real(1_440, "IORE"), burn=ship_burn(1_440, "IORE"))
# River barges (docs/design/river-barges.md), each load 65 t times the root of its real tonnes over the Whitgift's 350.
EUROPA_BARGE = Figure("Europa barge", "Heilbronn Europa Barge", 128, "COAL", 20, "real", PRADINGTOWN_POWER, "", "real 1,350 t",
	source="coal mine", real=ship_real(128, "COAL"), burn=ship_burn(128, "COAL"))
BIG_BARGE = Figure("Large motor barge", "Duisburg Large Motor Barge", 190, "IORE", 20, "real", ORE_MINE, "", "real 3,000 t",
	source="ore mine", real=ship_real(190, "IORE"), burn=ship_burn(190, "IORE"))
TANK_BARGE = Figure("Tank barge", "Pernis Tank Barge", 184_000, "OIL_", 20, "real", WELLS_OIL, "", "real 2,800 t",
	source="wells", real=ship_real(184_000, "OIL_", "tanker"), burn=ship_burn(184_000, "OIL_"))
CONTAINER_BARGE = Figure("Container barge", "Nijmegen Container Barge", 1_550, "GOOD", 20, "real", PRADINGTOWN_GOODS, "",
	"real 208 TEU, 2,000 t", real=ship_real(1_550, "GOOD"), burn=ship_burn(1_550, "GOOD"))
# Push convoys of 2,800 t Europa II lighters, 184 t a lighter on the load rule, each lighter a hold of its own.
CONVOY_LIGHTER_T = 184
PUSH_CONVOY_2 = Figure("Push convoy, 2 lighters", "Ruhrort Push Convoy, 2 Lighters", 2 * CONVOY_LIGHTER_T, "COAL", 15, "real",
	PRADINGTOWN_POWER, "", "real 2 x 2,800 t", source="coal mine", real=ship_real(2 * CONVOY_LIGHTER_T, "COAL"),
	burn=ship_burn(2 * CONVOY_LIGHTER_T, "COAL"))
PUSH_CONVOY_4 = Figure("Push convoy, 4 lighters", "Ruhrort Push Convoy, 4 Lighters", 4 * CONVOY_LIGHTER_T, "IORE", 14, "real",
	ORE_MINE, "", "real 4 x 2,800 t", source="ore mine", real=ship_real(4 * CONVOY_LIGHTER_T, "IORE"),
	burn=ship_burn(4 * CONVOY_LIGHTER_T, "IORE"))
FERRY = Figure("Ferry", "Sunk Rock Ferry", 100, "PASS", 32, "Squid", PRADINGTOWN_RIDES, real=FERRY_REAL, burn=FERRY_BURN)
FAST_CRAFT = Figure("Big passenger ship", "Pegwell Super 4 Hovercraft", 400, "PASS", 112, "Squid", PRADINGTOWN_RIDES, real=FAST_CRAFT_REAL,
	burn=FAST_CRAFT_BURN)
SHIP = (
	FERRY,
	FAST_CRAFT,
	Figure("Mail boat", "Harbour Point Utility Vessel", MAIL_BOAT_BAGS, "MAIL", 30, "Squid", PRADINGTOWN_MAIL, real=WORKBOAT_REAL, burn=WORKBOAT_BURN),
	BOX_SHIP,
	Figure("Reefer", "Cape Spear Trawler", 20, "FISH", 34, "Squid", PRADINGTOWN_PROTEIN, "real 22", "design 124 t", source="fishing",
		real=ship_real(20, "FISH", "reefer"), burn=ship_burn(20, "FISH")),
	Figure("Small tanker", "Eddystone Tanker", 140_000, "OIL_", 32, "Squid", WELLS_OIL, "real 28", "design 330,000 L", source="wells",
		real=ship_real(140_000, "OIL_", "tanker"), burn=ship_burn(140_000, "OIL_")),
	Figure("Big tanker", "Yokohama Tanker", 700_000, "OIL_", 42, "Squid", FIVE_WELLS_OIL, "real 28", "design 1,660,000 L",
		source="five wells", real=ship_real(700_000, "OIL_", "tanker"), burn=ship_burn(700_000, "OIL_")),
	Figure("Milk tanker", "Provence Edibles Tanker", 35_000, "MILK", 42, "Squid", PRADINGTOWN_MILK, "real 28", "design 330,000 L",
		source="dairy", real=ship_real(35_000, "MILK", "tanker"), burn=ship_burn(35_000, "MILK")),
	SMALL_BULK_SHIP,
	BIG_BULK_SHIP,
	Figure("Flatbed ship", "Marstein Freighter", 270, "WOOD", 42, "Squid", PLARDSTON_WOOD, "real 28", source="forest", real=ship_real(270, "WOOD"), burn=ship_burn(270, "WOOD")),
	Figure("Livestock ship", "Shark Island Livestock Ship", 15, "LVST", 42, "Squid", PRADINGTOWN_LIVESTOCK, "real 28",
		f"design 200 head, ours {head_count(15)}", source="mixed", real=ship_real(15, "LVST", "livestock"), burn=ship_burn(15, "LVST")),
	Figure("Hopper dredger", "Zeeland Hopper Dredger", 2_000, "SAND", 22, "real", PLARDSTON_GLASS, "real 12 kn", "a 1,500 m³ hopper",
		source="sand bank", real=ship_real(2_000, "SAND", "dredger"), burn=ship_burn(2_000, "SAND")),
	EUROPA_BARGE,
	BIG_BARGE,
	TANK_BARGE,
	CONTAINER_BARGE,
	PUSH_CONVOY_2,
	PUSH_CONVOY_4,
)
ATR42 = Figure("Small turboprop, 48 seats", "ATR 42-300", 48, "PASS", 486, "real", PRADINGTOWN_RIDES, real=ATR42_REAL,
	burn=ATR42_BURN)
A320 = Figure("Narrow-body, about 180 seats", "Airbus A320-200", 180, "PASS", 896, "real", PRADINGTOWN_RIDES, real=A320_REAL, burn=A320_BURN)
SMALL_FREIGHTER = Figure("Small freighter", "ATR 42-300F", 90, "GOOD", 486, "real", PRADINGTOWN_GOODS, real=ATR42_REAL,
	burn=ATR42_BURN)
BIG_FREIGHTER = Figure("Big freighter", "Boeing 747-400 BCF", 1_130, "GOOD", 972, "real", PRADINGTOWN_GOODS,
	load_alt="real 113 t, design 240 t", city_airport=True, real=BIG_FREIGHTER_REAL,
	burn=BIG_FREIGHTER_BURN)
AIR = (
	ATR42,
	Figure("Regional, about 100 seats", "Embraer 190", 114, "PASS", 883, "real", PRADINGTOWN_RIDES, real=E190_REAL, burn=E190_BURN),
	A320,
	Figure("Wide-body, 300 seats or more", "Airbus A330-300", 335, "PASS", 908, "real", PRADINGTOWN_RIDES, city_airport=True,
		real=A330_REAL, burn=A330_BURN),
	SMALL_FREIGHTER,
	BIG_FREIGHTER,
)
FIGURES = {"rail": RAIL, "road": ROAD, "tram": TRAM, "ship": SHIP, "air": AIR}
VAN_FREIGHT = replace(PARCEL_VAN, load=10, cargo="MEDS")  # the van's one-way freight, 1 t of medicine


def trip_tiles(mode: str) -> int:
	return PLANE_TILES if mode == "air" else TILES


def round_trip(mode: str, f: Figure, tiles: int | None = None) -> float:
	stops = CITY_AIRPORT_STOPS if f.city_airport else None
	return TRIPS[mode].round_trip(f.speed, tiles or trip_tiles(mode), f.both_ways, stops)


def unit_pay(mode: str, cargo: str, tiles: float | None = None) -> float:
	"""A unit's pay over @p tiles, else the mode's trip."""
	return CARGOS[cargo].pay * (tiles or trip_tiles(mode)) / TILES


def hauled(f: Figure) -> Figure:
	"""What a figure's trips run at: a wagon or coach behind the Gravita, a locomotive's design train at its cars' speed
	where they are slower, else the figure itself."""
	if f.car:
		return replace(f, speed=GRAVITA.speed)
	if not f.cars:
		return f
	return replace(f, speed=min(f.speed, design_car(f).speed))


def design_car(f: Figure) -> Figure:
	return COACH if f.both_ways else HOPPER


def train_real(loco: Figure, net: bool = False) -> Real:
	"""A locomotive's design train as one real price and hour, less its fuel when @p net."""
	car = design_car(loco)
	train = combined(loco.real, *[car.real] * loco.cars)
	if not net:
		return train
	return Real(train.price, train.hour - fuel_hour("rail", loco), train.life)


def rail_hour(f: Figure, net: bool = False) -> float:
	"""A rail figure's real hour with design trains' running split by price: a locomotive at its own train's rate, a wagon or
	coach at the pooled rate of every design or reference train that hauls its kind. With @p net, less the trains' fuel."""
	if f.car:
		trains = [train_real(loco, net) for loco in (*RAIL, *REFERENCE_TRAINS) if loco.cars and loco.both_ways == f.both_ways]
		return f.real.price * sum(t.hour for t in trains) / sum(t.price for t in trains)
	if not f.cars:
		return f.real.hour - (fuel_hour("rail", f) if net else 0)
	train = train_real(f, net)
	return f.real.price * train.hour / train.price


def rounded(value: float) -> int:
	"""To three significant figures, as a draft's figures read."""
	digits = max(len(str(int(abs(value)))) - 3, 0)
	return int(round(value, -digits))


@dataclass(frozen=True)
class Priced:
	price: float
	running: float  # a year of driving, which a vehicle pays only for the hours it runs
	capital: float  # its price spread over its working life, a year
	basis: str


LIGHT_PRICE = 6_590  # the money level: a light truck at an 8 hour day's work, as drafted at the agreed scale
PRICE_PER_REAL = LIGHT_PRICE / LIGHT.price
# The light truck's year of driving costs its price, as in that draft.
HOUR_PER_REAL = LIGHT_PRICE / YEAR_HOURS / LIGHT.hour


def priced(mode: str, f: Figure, level: float | None = None) -> Priced:
	"""A figure's price and year of driving from its real class at its mode's level, or at @p level."""
	times = MODE_LEVELS[mode] if level is None else level
	hour = rail_hour(f) if mode == "rail" else f.real.hour
	money_sign = CURRENCY[mode]
	what = "its share by price of its train's" if mode == "rail" and (f.car or f.cars) else "its"
	basis = (f"real {money_sign}{rounded(f.real.price):,} and {what} {money_sign}{hour:,.0f} an hour worked, at {times:.3g} times"
		" road's money level")
	price = f.real.price * PRICE_PER_REAL * times
	return Priced(price, hour * HOUR_PER_REAL * YEAR_HOURS * times, f.real.capital * PRICE_PER_REAL * times, basis)


def year_km(mode: str, f: Figure) -> float:
	"""Km a year of the trips the money table prices drives, a plane's legs flown at the game's plane speed."""
	hauled_figure = hauled(f)
	trip = TRIPS[mode]
	tiles = trip_tiles(mode)
	travel = 2 * tiles * 2048 / (trip.tile_speed * hauled_figure.speed)
	slowed = travel * (PLANE_SPEED - 1) if mode == "air" else 0
	trips = YEAR_TICKS / (round_trip(mode, hauled_figure) + slowed)
	return trips * 2 * tiles * TILE_KM


def fuel_year(mode: str, f: Figure) -> float:
	"""What the game charges for @p f's fuel over a year of its trips, in game money, none without a burn."""
	if f.burn is None:
		return 0
	return year_km(mode, f) * f.burn.per_100km / 100 * FUEL_PRICES[f.burn.kind]


def fuel_hour(mode: str, f: Figure) -> float:
	"""@p f's fuel a year as real money an hour at its mode's level, so a set takes it off the real hour it charges."""
	return fuel_year(mode, f) / (HOUR_PER_REAL * YEAR_HOURS * MODE_LEVELS[mode])


def set_running(mode: str, f: Figure) -> float:
	"""A year of driving less the fuel the game charges by distance, which a set gives as its running cost. A rail figure
	takes its share by price of its trains' fuel, as it takes its share of their hours. Fuel is charged at its real price
	whatever the mode's level, so a thirsty model of a cheap mode keeps the floor #MOST_FUEL_SHARE leaves."""
	cost = priced(mode, f)
	if mode == "rail":
		hour = rail_hour(f)
		net = rail_hour(f, net=True)
		running = cost.running * net / hour
	else:
		running = cost.running - fuel_year(mode, f)
	return max(running, cost.running * (1 - MOST_FUEL_SHARE))


def fuel_note(mode: str, f: Figure) -> str:
	"""The generators' report of what a set takes off @p f's running for its fuel."""
	if f.burn is None:
		return ""
	floored = set_running(mode, f) == priced(mode, f).running * (1 - MOST_FUEL_SHARE)
	kept = f", more than its running, which keeps {1 - MOST_FUEL_SHARE:.0%}" if floored else ""
	return f"  less fuel £{fuel_year(mode, f):,.0f} at {year_km(mode, f):,.0f} km a year{kept}"


def original_year_km(mode: str, f: Figure) -> int:
	"""Km @p f drives in a year of service as the game prices its running cost. Its fuel was taken off for this distance,
	and the buy window's fuel estimate scales it to the game's day length."""
	return max(1, round(year_km(mode, f) * ORIGINAL_YEAR_TICKS / YEAR_TICKS))


def figure_badges(mode: str, f: Figure) -> list[str]:
	"""The badges the game reads from @p f's item: its burn, charged as fuel, the km it drives an original year for the buy
	window's fuel estimate, and the year its sale ends."""
	burn = [f.burn.badge, f"peeps_year_km/{original_year_km(mode, f)}"] if f.burn else []
	off_sale = [f"peeps_off_sale/{f.off_sale}"] if f.off_sale else []
	return burn + off_sale


def item_badges(mode: str, f: Figure) -> str:
	"""An item's badges property for @p f, or nothing without one."""
	labels = ", ".join(f'"{label}"' for label in figure_badges(mode, f))
	return f"badges: [{labels}];" if labels else ""


def badge_table(mode: str, figs: list[Figure]) -> str:
	"""A set's badgetable of its items' badges, which nmlc needs before an item names one. The badges stay unnamed, so the
	game shows no badge filter for them."""
	labels = list(dict.fromkeys(f'"{label}"' for f in figs for label in figure_badges(mode, f)))
	return f"badgetable {{ {', '.join(labels)} }}\n" if labels else ""


def train_priced(f: Figure, level: float | None = None) -> Priced:
	"""What the vehicle that does the job costs: a locomotive with its design train, a car or anything else alone."""
	cost = priced("rail", f, level)
	if not f.cars:
		return cost
	car = priced("rail", design_car(f), level)
	return Priced(cost.price + f.cars * car.price, cost.running + f.cars * car.running, cost.capital + f.cars * car.capital,
		cost.basis)


def vehicle_priced(mode: str, f: Figure, level: float | None = None) -> Priced:
	return train_priced(f, level) if mode == "rail" else priced(mode, f, level)


def moved_cost(mode: str, f: Figure, level: float | None = None) -> float:
	"""£ a tonne, or a seat's rider, costs over a full trip of the mode's length: the running for the trip plus its share of
	the price, spread over the 8 hour days of its working life."""
	cost = vehicle_priced(mode, f, level)
	trip = round_trip(mode, hauled(f)) / YEAR_TICKS
	carried = 2 * f.load if f.both_ways else f.tonnes
	return trip * (24 / SHIFT_HOURS * cost.capital + cost.running) / carried


@dataclass(frozen=True)
class Level:
	"""How a mode's money level is set: its reference figure moves a unit a tile at @p times what a road figure does, the
	real ratio of their costs a tonne-km or a seat-km, or with @p per_trip each over its own mode's trip. The road figure
	runs at its real @p against_kmh, so raising road speeds for motorways moves no other mode's prices."""

	figure: Figure
	against: Figure
	against_kmh: int
	times: float
	why: str
	per_trip: bool = False


BIG_FREIGHTER_SEMIS = 1.4  # a 777F about $0.15 a tonne-km with its ownership ($0.12 without, full), a semi $0.11 (estimates)
LEVELS = {
	"rail": Level(HEAVY_REFERENCE, BOX_SEMI, 90, 0.4, "rail freight about €0.04 a tonne-km against a semi's €0.10 (estimates beside US"
		" Class I rail's 3.0 US cents, Statista)"),
	"ship": Level(BIG_BULK_SHIP, BOX_SEMI, 90, 0.15, "short sea and inland shipping about $0.015 a tonne-km against a semi's $0.11"
		" (estimates)"),
	"air": Level(BIG_FREIGHTER, VAN_FREIGHT, 90, 1.1, "the dearest way to move a tonne, a tenth over the van, where a 777F's real $0.15"
		f" a tonne-km with its ownership, {BIG_FREIGHTER_SEMIS} semis a tile, would put it under the van", per_trip=True),
	"tram": Level(PASSENGER_TRAM_FIGURE, BIG_BUS, 80, 1.0, "a tram and a big bus both about £0.02-0.03 a place-km (estimates)"),
}


def solve_level(mode: str, level: Level) -> float:
	"""The mode's level that puts its reference at its ratio to the road figure, per tile unless per trip."""
	against = moved_cost("road", replace(level.against, speed=level.against_kmh), 1)
	reference = moved_cost(mode, level.figure, 1)
	tiles = 1 if level.per_trip else trip_tiles(mode) / TILES
	return level.times * against * tiles / reference


MODE_LEVELS: dict[str, float] = {"road": 1}
MODE_LEVELS.update({mode: solve_level(mode, level) for mode, level in LEVELS.items()})


@dataclass(frozen=True)
class Day:
	"""A figure's scheduled day on its job, waiting in its depot between trips."""

	trips: float  # round trips a peep day
	hours: float  # of the 24 hour peep day, driving and loading
	vehicles: int
	income: float  # a year
	running: float  # a year, for the hours driven
	payback: float | None  # years of income less running to pay its price, None when that never happens


def scheduled_day(mode: str, f: Figure, level: float | None = None) -> Day:
	job = f.work
	tiles = job.tiles
	working = hauled(f)
	cost = vehicle_priced(mode, f, level)
	drop = f.load if job.room is None or f.both_ways else min(f.load, job.room)
	trips = job.daily / (2 * drop if f.both_ways else drop)
	driven = trips * round_trip(mode, working, tiles) / HOUR_TICKS
	vehicles = max(1, math.ceil(driven / 24))
	income = job.daily * unit_pay(mode, f.cargo, job.paid_tiles or tiles) * PEEP_DAYS_A_YEAR
	running = driven / 24 * cost.running
	net = income - running
	# A car's price leaves out the locomotive that hauls it, so it has no payback of its own.
	payback = vehicles * cost.price / net if net > 0 and not f.car else None
	return Day(trips, driven, vehicles, income, running, payback)


def payback_text(payback: float | None) -> str:
	if payback is None:
		return "never pays back"
	if payback >= 100:
		return f"pays back in {rounded(payback):,} years, so in effect never"
	return f"pays back in {payback:.1f} years"


def days_text(days: float) -> str:
	if days < 1:
		return f"{days * 24:.0f} hours"
	if round(days, 1) == 1:
		return "a day"
	return f"{days:.1f}".removesuffix(".0") + " days"


def times_text(times: float) -> str:
	return f"{times:.0f}" if times >= 10 else f"{times:.1f}".removesuffix(".0")


def source_line(f: Figure) -> str:
	if not f.source:
		return ""
	producer = PRODUCERS[f.source]
	fills = producer.daily / f.load
	verb = "fill" if producer.plural else "fills"
	if fills >= 1.5:
		return f"{producer.name} {verb} it {times_text(fills)} times a day."
	return f"{producer.name} {verb} it in {days_text(1 / fills)}."


def sentence_start(text: str) -> str:
	return text[:1].upper() + text[1:]


def taker_line(f: Figure) -> str:
	job = f.work
	if f.both_ways or not job.taker:
		return ""
	if job.room is None:
		return f"{sentence_start(job.taker)}: takes the whole load."
	unit = CARGOS[f.cargo].unit
	aboard = f.load - job.room
	if aboard <= 0:
		return f"{sentence_start(job.taker)}: all of it fits on reopening."
	return f"{sentence_start(job.taker)}: room for {amount(job.room, unit)} on reopening, {amount(aboard, unit)} left aboard."


def grocery_line(f: Figure) -> str:
	if f.cargo != "FOOD":
		return ""
	parts = ", ".join(f"{food} {units / 10:.1f} t" for food, units in grocery_split(round(f.load * 10)).items())
	return f"Four parts, by use a head: {parts}. One load is a day of {f.load * 1000 / FOOD_KG:,.0f} residents' food."


def day_line(mode: str, f: Figure, day: Day) -> str:
	unit = CARGOS[f.cargo].unit if not f.both_ways else ("rides" if f.cargo == "PASS" else "bags")
	trips = f"{times_text(day.trips)} round trips" if day.trips >= 1.05 else (
		"one round trip" if day.trips >= 0.95 else f"a round trip every {days_text(1 / day.trips)}")
	fleet = f" on {day.vehicles} vehicles" if day.vehicles > 1 else ""
	return (f"{f.work.what}, {amount(f.work.daily, unit)} a day: {trips}, {day.hours:.1f} hours a day{fleet}, earning"
		f" £{rounded(day.income):,} a year against £{rounded(day.running):,} of running.")


@dataclass(frozen=True)
class Row:
	"""A figure as the page shows it."""

	figure: Figure
	trip_hours: float  # a full round trip
	price: float
	running: float  # a year of driving
	life: float  # years
	basis: str
	day: Day
	work: str
	fit: tuple[str, ...]


def figure_row(mode: str, f: Figure) -> Row:
	cost = priced(mode, f)
	day = scheduled_day(mode, f)
	trip_hours = round_trip(mode, hauled(f)) / HOUR_TICKS
	fit = tuple(line for line in (grocery_line(f), source_line(f), taker_line(f)) if line)
	return Row(f, trip_hours, cost.price, cost.running, f.real.life.years, cost.basis, day, day_line(mode, f, day), fit)


def rows(mode: str) -> list[Row]:
	return [figure_row(mode, f) for f in FIGURES[mode]]


def tram_set_rows() -> list[Row]:
	return [figure_row("tram", f) for f in TRAM_SETS]


@dataclass(frozen=True)
class TownWork:
	"""One vehicle doing one of a standard-save town's daily jobs, for the town days."""

	vehicle: Figure
	job: Job


TOWN_WORK = (
	TownWork(GROCERY_TRUCK, SONTFIELD_FOOD),
	TownWork(GROCERY_TRUCK, PLARDSTON_FOOD),
	TownWork(FUEL_TRUCK, PLARDSTON_FUEL),
	TownWork(GROCERY_TRUCK, PRADINGTOWN_FOOD),
	TownWork(BIG_BUS, PRADINGTOWN_RIDES),
	TownWork(PARCEL_VAN, PRADINGTOWN_MAIL),
	TownWork(FUEL_SEMI, PRADINGTOWN_FUEL_EDGE),
	TownWork(FUEL_TRUCK, town_leg(PRADINGTOWN_FUEL)),
	TownWork(REEFER_SEMI, PRADINGTOWN_VEG_EDGE),
	TownWork(GROCERY_SEMI, PRADINGTOWN_FOOD_EDGE),
	TownWork(GROCERY_TRUCK, town_leg(PRADINGTOWN_FOOD)),
	TownWork(TIPPER_SEMI, PRADINGTOWN_POWER),
	TownWork(FLATBED_SEMI, PLARDSTON_STEEL),
)


ROUND_TOWNS = (PRADINGTOWN, PLARDSTON, SONTFIELD)  # proposed: each edge stop the money table's 30 tiles from the last


@dataclass(frozen=True)
class SemiRound:
	"""A semi's day's work on a round of edge stops: a full load from its maker, each town's part dropped in turn while the
	later towns' cargo stays aboard, as cargo destinations route it."""

	semi: Figure
	what: str
	use: float  # a head a peep day, in the semi's cargo unit

	def need(self, town: Town) -> float:
		return town.residents * self.use

	@property
	def every(self) -> float:
		"""Peep days between full loads leaving the maker, at the towns' whole need."""
		return self.semi.load / sum(self.need(town) for town in ROUND_TOWNS)

	@property
	def one_town_every(self) -> float:
		return self.semi.load / self.need(ROUND_TOWNS[0])

	@property
	def hours(self) -> float:
		return ROAD_TRIP.round_of(self.semi.speed, TILES, len(ROUND_TOWNS)) / HOUR_TICKS


SEMI_ROUNDS = (
	SemiRound(BOX_SEMI, "household goods", GOODS_KG / 100),
	SemiRound(REEFER_SEMI, "vegetables", FOOD_USE["vegetables"] / 1000),
	SemiRound(GROCERY_SEMI, "the four foods", FOOD_KG / 1000),
)


def round_line(r: SemiRound) -> str:
	unit = CARGOS[r.semi.cargo].unit
	parts = ", ".join(f"{town.name} {amount(r.need(town) * r.every, unit)}" for town in ROUND_TOWNS)
	return (f"{r.semi.job_title} on {r.what}: a full load leaves the maker every {days_text(r.every)}, against"
		f" {days_text(r.one_town_every)} for {ROUND_TOWNS[0].name} alone. The round takes {r.hours:.1f} hours and drops {parts}"
		f" at their edge stops, each {days_text(r.every)} of its town's use.")


def town_day(work: TownWork) -> Day:
	return scheduled_day("road", replace(work.vehicle, work=work.job))


def town_rows() -> list[tuple[TownWork, Priced, Day]]:
	return [(w, priced("road", w.vehicle), town_day(w)) for w in TOWN_WORK]


@dataclass(frozen=True)
class Moved:
	"""One vehicle's cost to move a tonne or a seat's rider over its mode's trip, for the cost order."""

	label: str
	mode: str
	figure: Figure

	@property
	def cost(self) -> float:
		return moved_cost(self.mode, self.figure)


TONNE_ORDER = (
	Moved("Big bulk carrier, 1,440 t", "ship", BIG_BULK_SHIP),
	Moved("Small bulk ship, 65 t", "ship", SMALL_BULK_SHIP),
	Moved(f"Box ship, {BOX_SHIP.tonnes:g} t", "ship", BOX_SHIP),
	Moved("Heavy freight reference, BR 66 and 12 wagons", "rail", HEAVY_REFERENCE),
	Moved("Light freight train, Gravita and 4 wagons", "rail", GRAVITA),
	Moved(f"Semi, curtainsider, {BOX_SEMI.tonnes:g} t", "road", BOX_SEMI),
	Moved("Light truck, 3 t", "road", BOX_TRUCK),
	Moved("Freight tram, 1 car, 3 t", "tram", TRAM_SETS[0]),
	Moved("Freight tram, 4 cars, 12 t", "tram", TRAM_SETS[-1]),
	Moved("Van, 1 t", "road", VAN_FREIGHT),
	Moved("Big freighter, 113 t, 150 tiles", "air", BIG_FREIGHTER),
	Moved("Small freighter, 9 t, 150 tiles", "air", SMALL_FREIGHTER),
)
SEAT_ORDER = (
	Moved("Coach, 40 seats", "road", ROAD_COACH),
	Moved("Big bus, 72 seats", "road", BIG_BUS),
	Moved("Passenger tram, 140 seats", "tram", PASSENGER_TRAM_FIGURE),
	Moved("Passenger tram, 4 cars, 280 seats", "tram", PASSENGER_TRAM_PAIR),
	Moved("Local unit, Lint 41, 146 seats", "rail", LINT),
	Moved("Fast train reference, BR 67 and 6 coaches", "rail", FAST_TRAIN),
	Moved("Electric fast train, Taurus and 6 coaches", "rail", TAURUS),
	Moved("Ferry, 100 seats", "ship", FERRY),
	Moved("Hovercraft, 400 seats", "ship", FAST_CRAFT),
	Moved("ATR 42, 150 tiles", "air", ATR42),
	Moved("A320, 150 tiles", "air", A320),
)
SEMI_COST = moved_cost("road", BOX_SEMI)
BUS_COST = moved_cost("road", BIG_BUS)


LIVES = (
	("Van", VAN.life),
	("Light truck", TRUCK_LIFE),
	("Semi tractor", TRACTOR.life),
	("Curtainsider trailer", TRAILER_LIFE),
	("Reefer trailer's box", TRAILER_LIFE),
	("Reefer trailer's fridge unit", FRIDGE_UNIT_LIFE),
	("Fuel and milk tank trailers", TANK_LIFE),
	("Tipper trailer", TIPPER_TRAILER.real.life),
	("Flatbed trailer", FLATBED_LIFE),
	("Double decker", DECKER.life),
	("Touring coach", TOURING_COACH.life),
	("Passenger and freight trams", TRAM_LIFE),
	("Diesel locomotives", DIESEL_LOCO_LIFE),
	("Electric locomotives", ELECTRIC_LOCO_LIFE),
	("Multiple units", UNIT_LIFE),
	("Wagons", WAGON_LIFE),
	("Rail coaches", COACH_LIFE),
	("Cargo ships", CARGO_SHIP_LIFE),
	("Tankers", TANKER_SHIP_LIFE),
	("Ferries", FERRY_LIFE),
	("Fast craft", FAST_CRAFT_LIFE),
	("Workboats", WORKBOAT_LIFE),
	("Turboprops", TURBOPROP_LIFE),
	("Regional jets", REGIONAL_JET_LIFE),
	("Narrow-bodies", NARROW_BODY_LIFE),
	("Wide-bodies", WIDE_BODY_LIFE),
	("Freighters", FREIGHTER_LIFE),
)


@dataclass(frozen=True)
class Used:
	"""A real class's price new beside dealers' asking prices for it second-hand, by age in years."""

	what: str
	currency: str
	new: int
	ages: tuple[tuple[int, int], ...]  # (years old, asking price)
	source: str


USED = (
	Used("Midibus, Enviro200 MMC 10.8 m", "£", 185_000, ((3, 140_000), (8, 114_000), (11, 43_000)),
		"chartwellbussales.co.uk, ex VAT, 2026; new from McGill's order"),
	Used("City bus, Citaro and Urbanway 12 m", "€", 300_000, ((8, 89_500), (9, 99_000), (10, 37_000), (11, 69_000)),
		"truckscout24 asking prices, 2026"),
	Used("Touring coach, Tourismo", "€", 330_000, ((3, 289_500), (7, 174_000), (10, 129_000), (12, 99_700)),
		"truckscout24 asking prices, 2026, the 7 and 10 year olds near 1 million km"),
	Used("Semi tractor, DAF XF 480", "€", 99_900, ((3, 85_000), (5, 41_800), (10, 12_500)),
		"truckscout24 asking prices, 2026, 400,000-600,000 km at 5 years, 700,000-790,000 at 10"),
	Used("Light truck, MAN TGL 8.190 box", "€", 64_000, ((6, 20_200),), "truckscout24 asking prices, 2026, 200,000-325,000 km"),
	Used("Reefer trailer, Schmitz with a Thermo King unit", "€", 52_000, ((6, 30_700),), "truckscout24 asking prices, 2026"),
)


def used_ages(u: Used) -> str:
	return ", ".join(f"{years} years {u.currency}{price:,} ({price / u.new:.0%})" for years, price in u.ages)


@dataclass(frozen=True)
class Question:
	"""An open point for the user, in game terms, with a worked example and the options."""

	title: str
	ask: str
	options: tuple[str, ...]
	pick: str  # empty when the draft leaves it open


def money(value: float) -> str:
	return f"£{rounded(value):,}"


def pennies(value: float) -> str:
	return f"£{value:.2f}" if value < 10 else money(value)


QUESTIONS: tuple[Question, ...] = ()


def grocery_default() -> str:
	parts = ", ".join(f"{food} {units / 10:.1f} t" for food, units in GROCERY_PARTS.items())
	return (f"The grocery truck splits its 3 t by each food's use a head: {parts}. One load is a day's food for about"
		f" {LIGHT_T * 1000 / FOOD_KG:,.0f} residents, Plardston's size. A truck that loads at a bakery alone carries 0.7 t,"
		" so it fills on a round of the four food makers or at a stop where their semis drop.")


def body_default() -> str:
	fridge = money(priced("road", GROCERY_TRUCK).price)
	fuel = money(priced("road", FUEL_TRUCK).price)
	milk = money(priced("road", replace(GROCERY_TRUCK, real=LIGHT_MILK)).price)
	semis = ", ".join(f"{money(priced('road', f).price)} with a {f.trailer.kind}" for f in SEMIS if f.trailer)
	return (f"Bodies at their real prices where they differ by more than about 15%: the box truck, tipper, flatbed and livestock"
		f" truck {money(LIGHT_PRICE)}, the grocery truck with its fridge {fridge}, the fuel tanker {fuel}, the milk tanker {milk}."
		" The van keeps one price, since it carries only mail and medicine. A semi is the tractor and its trailer, each at its"
		f" real price, so a semi costs {semis}.")


def semi_life_default() -> str:
	lives = ", ".join(f"with a {f.trailer.kind} ({f.trailer.real.life.years:.0f}) {f.real.life.years:.0f}" for f in SEMIS
		if f.trailer)
	return (f"A semi is one vehicle in the game, so its life spreads its price as the tractor ({TRACTOR.life.years:g} years)"
		f" and its trailer each spread theirs. A semi's life in years, the trailer's own in brackets: {lives}. A reefer's unit"
		" wears out before its box, so its trailer counts the two apart.")


def multi_temp_default() -> str:
	parts = ", ".join(f"{food} {units / 10:.1f} t" for food, units in grocery_split(round(GROCERY_SEMI.load * 10)).items())
	return (f"The multi-temperature reefer splits its {GROCERY_SEMI.load:g} t as the grocery truck does, by each food's use a"
		f" head: {parts}, in 2 or 3 cold zones. One load is a day's food for about {GROCERY_SEMI.load * 1000 / FOOD_KG:,.0f}"
		f" residents, so it fills {GROCERY_SEMI.load / LIGHT_T:.1f} grocery trucks at an edge stop.")


DEFAULTS = (
	grocery_default(),
	multi_temp_default(),
	f"Tankers in real litres: the light fuel tanker {FUEL_LIGHT_L:,} L ({litres_t(FUEL_LIGHT_L, FUEL_KG_L, 'fuel')}), the light"
	f" milk tanker {MILK_LIGHT_L:,} L. The semi's fuel tank holds {FUEL_TRAILER.litres:,} L and carries {FUEL_SEMI.load:,.0f} L at"
	f" {SEMI_GROSS_T} t, the milk tank {MILK_TRAILER.litres:,} L and carries {MILK_SEMI.load:,.0f} L. Milk stays at our cargo"
	f" set's 1 kg a litre against real milk's {MILK_KG_L}, which no window tells apart. Oil stays at 1 kg too.",
	f"Livestock counts in tonnes, as our cargo set has it. The light truck's 3 t is {head_count(LIGHT_T)}, a wagon's 25 t"
	f" {head_count(WAGON_T)} by weight, where a real cattle wagon's floor takes about 25.",
	"The parcel van carries mail and medicine. Our cargo sets have no parcels cargo. A 100 kg crate of medicine is 5 days"
	" of Pradingtown's, so the van drops it a crate at a time.",
	"Speeds raised so motorways matter (user, 2026-10-29): buses and semis 110 km/h, under the wagons' 120, and the coach,"
	" the parcel van and light trucks the motorway's 130. Every tram keeps 70, the passenger tram's. Price does not follow"
	" speed, so a faster vehicle of a class costs the same and fits more trips in a day.",
	body_default(),
	semi_life_default(),
	"Every class has its real working life, which the set gives it, so wear doubles its running at half of it. What moving a"
	" tonne costs spreads a vehicle's price over the 8 hour days of that life.",
	f"Freight trams come in sets of 1 to 4 cars behind one driver, the page showing 1, 2 and 4. Each car costs {money(priced('tram', TRAM_SETS[0]).price)}"
	f" by its length, and a set runs at the driver's €{TRAM_DRIVER_HOUR} an hour once plus €{TRAM_CAR.hour - TRAM_DRIVER_HOUR:g}"
	" of energy and upkeep a car. The passenger and mail trams stay as drafted, the mail tram one car. The passenger tram also"
	" sells coupled, 4 cars at twice its price and running less one driver.",
	f"A train's running splits by price between its locomotive and cars, a locomotive at its own design train's rate and a"
	f" wagon or coach at the rate of every design train hauling its kind, so a longer train costs more to run, as a heavier"
	f" one burns more. A design train's parts then add up to within a tenth of its real hour. A hopper"
	f" runs {money(priced('rail', HOPPER).running)} a year of driving, a coach {money(priced('rail', COACH).running)}.",
	"Cargo ships scale from a coaster's real figures by load, price as tonnes to the 0.48 and an hour to the 0.455, never"
	" under $60 an hour, tankers, reefers and livestock ships dearer. So small ships move a tonne at about a semi's cost,"
	" and only the big ones are the cheapest. Ship loads stay as drafted. The mail boat carries"
	f" {MAIL_BOAT_BAGS} bags, 7.5 t, the mass its first draft's 30 bags had at 250 kg, about"
	f" {MAIL_BOAT_BAGS / PRADINGTOWN.bags:.0f} days of Pradingtown's posted mail.",
	"Aircraft at market values new, about half their list prices. The 747-400 BCF carries its real 113 t, 1,130 crates,"
	" priced as the new freighter of that payload, a 777F.",
	f"Semis drop at an edge stop {TOWN_LEG_TILES} tiles from the stores it feeds. The game's 75% feeder share credits the"
	f" semi three quarters of its 30 tiles' pay and the light truck the rest of the {TILES + TOWN_LEG_TILES} tiles'.",
	f"A semi's round runs from its maker to the edge stops of {', '.join(t.name for t in ROUND_TOWNS[:-1])} and {ROUND_TOWNS[-1].name}"
	f" and back in a loop, each leg {TILES} tiles, with a full load leaving the maker as soon as the towns' use fills one.",
	"Trams' level puts the passenger tram's cost a seat at the big bus's, since both run about £0.02-0.03 a place-km.",
	"A full load takes 5 loading slices, and so does unloading.",
	"A vehicle waits in its depot between trips, else a wait at a station runs up running cost. The purchase list's"
	" running cost is a year of driving, so a vehicle on an 8 hour day pays a third of it.",
)


def food_job_running(f: Figure, tonnes: float = 25) -> float:
	"""The running a road class pays to move @p tonnes of food 30 tiles in full loads."""
	cost = priced("road", f)
	trip_years = round_trip("road", f) / YEAR_TICKS
	return tonnes / f.tonnes * trip_years * cost.running


def main() -> None:
	for mode, mode_figures in FIGURES.items():
		print(f"== {mode} (level {MODE_LEVELS[mode]:.3g})")
		for row in rows(mode):
			f = row.figure
			unit = CARGOS[f.cargo].unit
			print(f"{f.job_title:32} {amount(f.load, unit):>12} {f.speed:>4} km/h {row.trip_hours:4.1f} h  price {money(row.price):>10}"
				f"  running {money(row.running):>10}  | {row.work}")
	print("== freight tram sets")
	for row in tram_set_rows():
		f = row.figure
		print(f"{f.job_title:32} price {money(row.price):>10}  running {money(row.running):>8}  {moved_cost('tram', f) / SEMI_COST:5.2f} semis"
			f" a tonne  | {row.work}")
	print("== semi trailers")
	for f in SEMIS:
		cost = priced("road", f)
		t = f.trailer
		assert t
		print(f"{t.kind:26} real £{rounded(t.real.price):>7,} tare {t.tare:4.1f} t life {t.real.life.years:4.1f}  load"
			f" {amount(f.load, CARGOS[f.cargo].unit):>10}  semi {money(cost.price):>8} running {money(cost.running):>8}"
			f" life {f.real.life.years:4.1f}")
	print("== lives")
	for label, life in LIVES:
		print(f"{label:36} {life.years:4g}  {life.source}")
	print("== second-hand against new")
	for u in USED:
		print(f"{u.what:48} new {u.currency}{u.new:,}  {used_ages(u)}  {u.source}")
	print("== towns")
	for work, cost, day in town_rows():
		payback = payback_text(day.payback)
		print(f"{work.vehicle.job_title:30} {work.job.what:58} trips {day.trips:4.2f} hours {day.hours:4.1f} income {money(day.income):>8}"
			f" running {money(day.running):>7} price {money(cost.price):>8} {payback}")
	print("== semi rounds")
	for r in SEMI_ROUNDS:
		print(round_line(r))
	print("== 25 t of food over 30 tiles, £500 of pay")
	for f in (VAN_FREIGHT, GROCERY_TRUCK, REEFER_SEMI):
		print(f"{f.job_title:32} running {money(food_job_running(f))}")
	print("== a tonne over the mode's trip")
	for moved in TONNE_ORDER:
		print(f"{moved.label:45} {pennies(moved.cost):>8}  {moved.cost / SEMI_COST:5.2f} semis")
	print("== a seat's rider over the mode's trip")
	for moved in SEAT_ORDER:
		print(f"{moved.label:45} {pennies(moved.cost):>8}  {moved.cost / BUS_COST:5.2f} big buses")
	for q in QUESTIONS:
		print(f"\n## {q.title}\n{q.ask}")
		for letter, option in zip("ABC", q.options):
			print(f"  {letter}. {option}")
		print(f"  Pick: {q.pick}")
	print()
	for d in DEFAULTS:
		print(f"- {d}")


if __name__ == "__main__":
	main()
