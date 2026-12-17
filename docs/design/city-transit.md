# City transit: room for rail in big cities

Raised 2026-11-13 (user): every test so far ran buses in small towns of up to 10 stops. In a big city buses can't be
the main mode, and a train needs a station the packed city has no room for, with no underground or elevated rail.
Asked: what can we do, and is the squeeze bad design.

## Facts (2026-11-13)

- Green strips ([world-generation-for-reach.md](world-generation-for-reach.md)) keep a 3-5 by 8-12 patch along a main
  road for a city station, and the station ring keeps 4 tiles round a company's first station. The station fits. The
  line into it crosses the houses between the strip's outer end and the town edge.
- Bridges pass over roads, rail, tunnels and the stations and objects that allow it, and clear houses under them
  (`tunnelbridge_cmd.cpp` `CmdBuildBridge`). No station sits on a bridge.
- Tunnels pass under anything. The mouth needs an inclined slope, and the tunnel runs until the ground comes back to
  the mouth's height, terraforming the far end to fit. Under a flat city that takes a dug trench at each end.
- Trams run on town streets with no demolition. The two-car Twinhills seats 140 at 70 km/h, the big bus 72.
- Scale: our cities reach 15 to 25 thousand. Real European towns that size run buses, trams start around 40 to 60
  thousand (Gotha, Plauen) and metros around 150 thousand (Lausanne, Rennes).

## The squeeze as design

Good while each city size has an answer and the price grows the later a company comes, since space is what gives each
mode its job. If a train fit anywhere, trams and metros would have none. Bad today because the ladder has two rungs,
bus and train, and the only step up is bulldozing.

## Directions

- A, trams as the city's bulk mode: a long tram of 4 or 5 sections near 250 seats, and tram stops that hold two.
  Content and stop work, fits before the prototype.
- B, sunk tunnels: a rail tunnel starts on flat ground at a sunk portal, dragged end to end like a bridge, its track one
  level down. With the strips a train reaches a city station under the houses. Engine work: the tunnel command, train
  height on the portal, Gemini portal art, a map bit and a save version, walk zone marks. Tunnels stay straight, so a
  line turns at a station or on the surface.
- C, rail corridors: generation keeps a 2-wide corridor from each strip to the town edge as a linear park, and the
  Planning deal ([local-authority.md](local-authority.md)) buys one through growth later. Surface rail only, with the
  routes fixed in advance.
- No elevated rail: a station over a street is a new tile kind holding a road and a platform, and a line with no
  stations is the bridge we already have.

## Decided (user, 2026-11-13)

All three, each with its own job:
- A, trams carry a big city's riders. Before the prototype, as a vehicle item. Default (mine, 2026-11-13): the
  passenger tram also sells as a coupled pair, 4 cars and 280 seats, Road Hog's car repeated as the freight trams do,
  so no new art. Two of them load at once at a 4 tile tram stop. A modern long tram from Gemini art can replace the
  look later.
  - Built (2026-11-13): "Passenger tram, 4 cars", ID 50, 280 seats, 70 a car, for twice the Twinhills' price and
    running less one driver, 2,400 hp and twice its weight. The 2-car Twinhills stays as it was.
  - Measured on the frozen play build, no engine change: two 4-car trams stand in a 4 tile straight stop at once,
    fronts on its far tile and the third, and both fill to 280 together (loading from tick 2299 and 2310, out at 2399
    and 2410). A third waits on the street and enters once both leave. Four 2-car Twinhills load at once there.
  - Breaks: at a 3 tile stop both still load at once, the second's rear car standing in the street and holding traffic
    up (`LoadBehindBlocker`, docs/peeps-roads.md Lay-bys). A drive-through stop cannot sit on a corner tile, and an L of
    2 + 2 tiles loads one tram per leg, so two at once needs 4 straight tiles.
  - On a line of the two (Loop, 2 vehicles, every 25 min): both load at once, then each waits full in the stop for its
    own departure, the second 25 min behind the first. The line later respaced to 35 min and warned one left 26 min late.
  - At game scale two trams in one stop read as one 8-car tram, with no gap or cab between them.
- B, sunk tunnels bring heavy rail into and out of a city under the houses. Now (user, 2026-11-13: "you could do it
  now"), before the prototype.
  - Built (2026-11-13), rail only: on flat ground the tunnel tool drags from portal to portal like a bridge, with the
    cost or the refusal in a tooltip. Portals are flat, level with each other and at height 1 or more, 20 tiles at
    most between them. The track runs one level down, and every tile between needs its ground at portal height or above.
    A house on a portal must be demolished first, houses between stay. No crossing tunnel at the same level.
    Removing either portal removes the tunnel, refused while a train is inside. Map bit: m6 bit 2 on the heads.
  - The train ramps down on the portal, hides at the mouth and comes up the far ramp. Tunnel signals work inside. Art:
    Gemini's stone cutting, the user's pick on 2026-11-14 ([../../art/tunnel_portals/](../../art/tunnel_portals/),
    plain concrete and modern looks beside it, `tools/tunnel_portals/portal_art.py grf <look>` swaps). The trough darkens toward the mouth,
    so a mouth facing away still reads as a hole.
  - Catenary: a pylon at the portal's outer edge, the wire falling with the ramp to the headwall. The cut is 8 deep and
    the wire hangs 10 over the rail, so it meets the headwall at its crown, not inside the opening.
  - Price: 4 times a hillside tunnel's per tile, portals included. Measured on the standing save in 1971: the densest
    2 by 15 strip of Pradingtown's centre holds 17 house tiles and costs 6,116 to clear; a 15 tile sunk tunnel with its
    portals costs 18,156, 2.97 times as much. Per tile 1,068, against 393 for a hillside tunnel or the dearest bridge.
  - Ghost trains: the vehicles in tunnels transparency is on by default, the cfg storing its bit inverted, so a cfg
    from before it, with 0 there, shows them. The X key leaves it alone. A train under the ground draws as glass: its
    own colours and outlines lifted toward white and laid faint over what it covers, half graded at night so it reads
    over dark roofs. 8bpp draws a checker of the train instead. Over a light grey roof only its stripes and outlines carry it.
- C, the player pays the town to clear a corridor, built 2026-11-13 as Buy land on a house: the company pays the clear
  cost and land at once, the town rehouses the people first and then clears each house into the company's land, with
  no rating loss ([../ui/corridor-deal.md](../ui/corridor-deal.md) Built).

Condition (user): seeing the trains is the point of the game. Some hiding is fine, but tunnels must not swallow the
network, and the space limit must stay fun.

## Seeing the trains (user agreed, 2026-11-13)

- No underground stations. A tunnel holds no station, so the city station stays on the surface in a strip and the train
  shows there. A station anywhere underground would also end the squeeze. Dropped with it: the metro look, which hid
  trains on station tiles, and the question of cities big enough for a metro.
- A length cap keeps a tunnel to the ring of houses between a strip and the town edge, about 15 tiles.
  `max_tunnel_length` defaults to 64. Near 20 lets a line in and stops one crossing a whole city underground.
- Ghost trains: JGRPP's transparency toolbar has a vehicles in tunnels toggle (`TransparencyOption::Tunnels`,
  `Vehicle::UpdateIsDrawn`) that draws trains inside tunnels. Drawn faint and on by default, the player watches a train
  pass under the houses.
- Open cuttings: on a cleared corridor the player lowers the track one level and carries streets over it on short
  bridges. The town keeps its streets and the trains show. Terraforming does this today once the land is clear, and the
  side slopes make a cutting wider than surface track.

## Keeping the squeeze

Each way in costs something different, so the choice stays a puzzle:
- Bulldoze: fast, pays the houses' value, and maybe mood (open item 2).
- Corridor: cheaper and slow while the town clears it, on any route the player draws.
- Tunnel: no houses lost, but the most per tile, straight and capped, and each sunk portal still needs 2 or 3 clear
  tiles in line.
- Tram: no land, but slower and fewer seats.

Corridor finding: house renewal skips keep-out tiles (`town_cmd.cpp` `TileLoop_Town`), and `RenewTownHouse(t, tile,
false)` clears a house without a rebuild. Renewal takes only one-tile houses, each about once per 82,000 ticks, so the
deal needs its own clearing clock.

## Open

- Local authority's open item decides how much demolition hurts: whether a cleared home's peeps move to other homes or
  leave. A corridor clearing houses raises the same question.
