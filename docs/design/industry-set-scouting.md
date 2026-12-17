# Industry set scouting (2026-10-05)

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

`tools/industrysets/page.py` builds a page of pictures by town need, a coverage table and the gaps.

- No released set covers the needs list. Released OpenTTD sets end food chains in one generic FOOD cargo. Bread, vegetables and eggs as cargos exist only in FIRS 6 work in progress, OTIS cargo names and GarryG's unreleased AuzInd farm set.
- Nothing anywhere has an insect farm, a tofu or plant milk plant, a greenhouse industry, a medical supplies cargo in OpenTTD, or an OpenTTD hospital. Soy exists as a crop in XIS, AXIS, CZIS, FIRS 5 Tropic Basic and OpenHRT.
- Simutrans pak128.Britain comes closest in art: greengrocer, butcher, fishmonger, bakery, chemist and supermarket shops, a pharmaceuticals chain and a greenhouse. Its 128 px tiles need halving and palette mapping.
- Most FIRS-family sets (FIRS, XIS, AXIS, CZIS, GIST) share the same art. Open Industries' art is AI-generated.
- Picks (2026-10-05): soy is a farm crop. Soy milk comes from a dairy, with any dairy art, so no separate plant is
  needed. Default unless the user objects: a dairy takes milk or soybeans, and what it makes counts toward the milk need
  either way. OpenHRT was dropped (2026-10-05): its industries use vanilla placeholder art and its only own art is 8 px
  cargo icons. A soy farm can use arable farm art, as FIRS 5 Tropic Basic's bean-growing arable farm does. No FIRS
  version (1.4 to 6 dev), XIS or AXIS has a poultry industry or egg cargo. The user picked the FIRS mixed farm, pig pens
  and chicken run together. It makes livestock and eggs and hires a bigger crew than a one-animal farm. Default unless
  the user objects: livestock goes through a food plant to become meat, eggs go straight to the shops. Bugs
  (2026-10-05): a shed farm that makes a lot of protein per ton of feed, grain or slop ([slop.md](slop.md)), so one
  grain line into a city can feed both the bakery and the bug farm. The mixed farm stays the no-input protein. The user wants the shed to look
  like a bug farm with simple art. Mockups at the top of the page: plain shed, giant cricket statue on the roof, green
  sheds, fly cages, and the current candidate, gray sheds with a pale yellow cricket painted on each roof and fly cages
  in the yard. A logo on the cages was dropped, since a cage side leaves only 16x8 px. Picked look (2026-10-05),
  art/bugfarm/gemini_flash_picked.png: Gemini Flash's edit of its own render, which beat Pro because a solid cricket
  reads at 1x and its flatter shading sits closer to FIRS. Gray corrugated sheds with flat medium gray roofs, a small
  solid pale yellow cricket on one roof face (never across the ridge), and open wire cages holding brown trays. Cut into
  sprites (2026-10-05), see the next item.
- Bug farm sprites (2026-10-05): art/bugfarm/bugfarm_sprites.png, cut from the picked picture by tools/industrysets/bugfarm_sprites.py. Previews of the 2x2 farm at 1x and 3x sit next to it, and preview_context_2x.png shows it beside FIRS frozen food plant pieces.
  - Cell layout as in the FIRS sheets: cells 64 px wide and 70 px apart, flat ground cells in the row at y=10, building
    cells in the row at y=60, blue inside and white around. Ground cell 0 is concrete. Building cells: 0 shed 64x51
    (offset -31,-20, the FIRS shed's), 1 cages 64x40 (-31,-9), 2 crates 64x31 (-31,0).
  - Tiles, north first, in the cut script's coordinates (x down to the right, the game's y): (0,0) and (1,0) shed, (0,1) cages, (1,1) crates. Both sheds use one sprite, cut from the front shed, which nothing hides. The back shed in the picture matches it to a pixel.
  - The cage sprite holds only wire and trays. Its mesh gaps are transparent, so in game they show the door of the shed sprite drawn before it, or the concrete.
  - Doors use the company colour ramp (198-205), as FIRS doors do, so they take each industry's colour. The picture's door blue sits on the low end of that ramp, so the default blue looks as picked.
  - 1x only. The picture is pixel art with one 8.48 px block per game pixel, so a 2x sprite would be the 1x one doubled, which the game does on its own. FIRS has no 2x art either.
  - The palette has no warm gray near the picture's concrete, so the own ground cell comes out neutral gray, a step
    lighter than the base set concrete. Default unless the user objects: the farm stands on the base set concrete, like
    FIRS industries, so it follows the base set. Grays map to the neutral ramp only, since the cool gray ramp split the
    flat roofs into blotches.
- Greenhouse sprites (2026-10-05): art/greenhouse/greenhouse_sprites.png, cut by tools/industrysets/greenhouse_sprites.py, with previews beside it. preview_context_2x.png shows the farm on bare land, on concrete and beside the bug farm.
  - Building cells in the FIRS layout: 0 two polytunnels 64x37 (offset -31,-6), 1 the FIRS shed 64x51 (-31,-20). No ground cell.
  - Tiles, north first: (0,0) shed, the other three the tunnel cell. The cell is the picture's front tunnel, which nothing hides, drawn twice 9 units apart, where Gemini put each tile's back tunnel (the mockup had 7.5). That keeps the dark gap between them.
  - The shed is the FIRS one Gemini copied, because Gemini drew its door in the background blue, which would be a hole in game.
  - Ground comes from the base set, since Gemini's soil slab has side faces that would hang below a flat tile. Default unless the user objects: bare land under the tunnels, concrete under the shed.
- No Simutrans art (user, 2026-10-05): it looks out of place next to OpenTTD art. Where no OpenTTD set has the art, Gemini draws it from a mockup, as for the bug farm.
- More picks (2026-10-05), agreed with the user:
  - Bread: a bakery takes grain and makes bread, with no flour mill step. Art: the FIRS or GIST flour mill, since a big bakery looks like a mill with silos.
  - Vegetables: a greenhouse near towns with no input. Arable farm grain and soy already feed bread and milk, and grain protein,
    so vegetables from farms too would let one farm line cover almost every need. Greenhouses also give each town a
    short local run. Art: Gemini, from a mockup, as for the bug farm. The user picked polytunnels (2026-10-05) over a
    glass hall and glasshouses: art/greenhouse/gemini_picked.png, cut into sprites, see Greenhouse sprites.
  - Fuel: oil wells and a refinery of our own with FIRS art, the refinery making fuel and chemicals (vanilla is gone, see Economy).
  - Medical supplies: a pharma lab takes chemicals, which the refinery makes beside fuel, plus glass, plastics or textiles (2026-10-06). Art: GIST's pharmaceutical plant, which already takes chemicals.
  - Town shops: the grocery, restaurant, gas station, school and hospital are town buildings the town builds itself, not
    industries, so a player never funds a shop to get a drop point, RVG's main complaint. Their art belongs to the house
    set. Ready: the ECS petrol station houses and the Open Industries food market (AI-made). Shops without ready OpenTTD
    art get Gemini art from a mockup.
- Cargo labels (2026-10-05). The user's answer: only our set has to work, temperate only, and no generic FOOD stands in for a food need. Labels reuse FIRS where FIRS has one, so vehicle sets know them. The rest are new.
  - Inputs: GRAI grain, BEAN soybeans, LVST livestock, MILK raw milk, OIL_ oil, CHEM chemicals (FIRS's label, made by
    the refinery beside fuel). Added 2026-10-06: FICR cotton (the registered fibre crops label, which OTIS names
    Cotton), WOOL, TEXT textiles, WOOD, COAL, IORE iron ore, STEL metal (OTIS names it Metal), SAND, GLAS, PLAS, RUBR.
  - Needs, the table the engine reads: bread BRED (new), milk DAIR (new, the dairy's output from milk or soybeans),
    protein MEAT, EGGS (new, the label the AuzInd farm plans use), BUGS (new) and FISH, vegetables VEG_, fuel PETR,
    medical MEDS (new). Goods kinds (2026-10-06): clothes CLTH (new, no label is registered), furniture FURN, household
    goods GOOD (so every vehicle set carries it). FOOD and raw MILK count toward no need.
- Economy (2026-10-06), agreed with the user: the set replaces vanilla temperate's industries, FIRS-like with more
  farming and less heavy industry. Every cargo ends with people or with the company's fleet, never in a dead end. Art
  comes from FIRS wherever it has some, Gemini draws the rest. 25 industries:
  - Farms and food: arable farm (grain, soy), mixed farm (livestock, eggs, wool), dairy farm (raw milk), cotton farm (user, Gemini art if FIRS has none), greenhouse, fishing grounds (fish goes straight to stores), bakery, dairy, abattoir (meat), bug farm. The old nine had no raw milk or fish source.
  - Energy: oil wells, refinery (fuel, chemicals), coal mine, power station. Fuel goes to gas stations and depots, the power station powers the company's electric trains (Town needs, fuel and power).
  - Materials: forest (wood), iron ore and coal into a steel mill (metal), sand pit into glass works (glass), cotton and wool into a textile mill (textiles), chemicals into a plastics plant (plastics and rubber, synthetic since natural rubber is tropical).
  - Goods by kind, as the grocery has food kinds: clothing factory (textiles, rubber), furniture factory (wood, metal, textiles, glass), household goods factory (metal, plastics, glass, rubber). The user agreed this split (2026-10-06).
  - Main inputs (user, 2026-10-06): a factory needs its main input, and the other inputs only add to it. Main inputs:
    iron ore at the steel mill, textiles at the clothing factory, wood at the furniture factory, metal at the household
    goods factory, chemicals at the pharma lab. The bug farm (grain or slop), dairy and textile mill take either of their inputs, since
    each is a whole feed alone. The set lists the main input first, and the engine reads that order. The either-input
    types carry the badge peeps/any_input (agreed with opentnd 2026-10-06, a badge travels with the set where an engine
    table would key on IDs), which the fund window shows as "Production: Runs on any one input". The engine's stock
    enforces the rule (Industry workers). Production stays plain ratios until then, every input making output alone, a
    side input at half the main input's ratio or less. Players will build side input only chains in the meantime, such
    as a coal only steel mill, so the industry window should say "needs iron ore" before the rule bites.
  - Bugos (user, 2026-10-06): the insect cargo is called Bugos, one Bugo, an in-joke and not a typo, and the farm is the
    Bugo Farm. The label stays BUGS. Bugo farms come as often as arable farms and half as often as mixed farms. One ton
    of feed makes 600 kg of bugos.
  - No vehicles cargo (user agreed): a car dealer would mean peeps own cars and drive past the network, and deliveries to depots would tax buying vehicles.
  - Built as our own NML that loads FIRS sheets and copies its layouts. FIRS secondaries keep stockpiles in production callbacks, which would fight the engine's stock and intake rules, so production stays plain and the engine owns it.
  - Built (2026-10-06): all 25 industries and 31 cargos. industryset/tools/firs_import.py writes each FIRS industry's
    sprites, layouts and fences from FIRS's own definitions, with FIRS's asphalt and gravel ground and its per industry
    colour lists, which never pick white, orange or cream. Cargo prices, classes and icons copy FIRS where it has the
    cargo, and every new cargo holds a class the default vehicles refit to, so the set plays without a vehicle set. Art
    picks: bakery on the FIRS grain mill, abattoir on the stockyard, sand pit on the quarry, plastics plant on the
    polymer products plant, household goods factory on the appliance factory, pharma lab on the chemical complex (GIST's
    pharma plant is that art). Default goods became household goods. Left out for now: animation and smoke (sprites show
    frame 0), FIRS's outpost layouts and slope aware forest trees (forest tiles sit on foundations). Fishing grounds
    keep FIRS's oil rig tiles, which build the neutral station ships load at. Greenhouses stand within 16 tiles of a
    town centre through a location check, since the game's near town flag lets an industry clear houses. Tile IDs are
    fixed (firs_import.py blocks, our own art from 200), so a save keeps its tiles when the set changes.
  - Cotton farm and clothing factory sprites (2026-10-06): Gemini Flash (3.1 Flash Image at 1K, called through
    OpenRouter by tools/industrysets/gemini_draw.py) redrew mockups from mockup_kit.py with the bug farm picture as the
    style reference, three tries each for 41 cents. Picked: art/cottonfarm and art/clothingfactory gemini_picked.png.
    The cotton farm is a gin with a cyclone, cotton modules under yellow tarps and round bales wrapped in yellow with
    white ends, beside the FIRS arable farmhouse tile. The clothing factory is a brick mill with a T-shirt billboard,
    two sawtooth sewing halls and a yard of cartons and cloth rolls. The mockups stand on plain blue with each building
    on its own layer, so art_sprites.py fits the grid from the block edges and gives each pixel to its building's tile
    with no hand measuring.
