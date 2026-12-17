# Ports

Checkpoint of the 2026-11-19 discuss. Read before changing docks, how ships moor or wait, or anything built on water.

Opened by the user: "just like we already have modular airports we could have more modular/(realistic?) modular water
infra too. thing is i dont know much about ships. any ideas? is it even useful at all?"

## What the engine does

- A dock is 2 tiles, a coast slope and a water tile. A station can hold several docks.
- Any number of ships moor at one dock at once and load together. Ships never block each other. Their collision
  avoidance switches off within 3 tiles of a dock (`CheckDistanceBetweenShips`, ship_cmd.cpp). A one-dock port never
  fills.
- Ships find their own way over water (YAPF), where planes follow an airport's fixed state machine, so a port needs no
  ground controller.
- Locks lift any ship between water levels.
- In our game already: 12 ships in `shipset/`
  ([vehicle-set-train-ship-aircraft-builds.md](vehicle-set-train-ship-aircraft-builds.md)), four sea-only hulls
  slowed to 0.7 on canals, 2 staff per dock ([company-jobs.md](company-jobs.md)), port towns from world generation
  with their own council weights, main rivers a ship sails to their heads
  ([world-generation-for-reach.md](world-generation-for-reach.md)), and a dock quarter waiting for art
  ([quarter-zones.md](quarter-zones.md)).

## Real ports

- A port is a row of berths along a quay. A ship takes a stretch of quay about its own length. When the berths are
  full, ships wait at anchor off the port.
- Each terminal handles one kind of cargo with its own gear: containers by gantry cranes and a stacked yard, coal, ore
  and grain by grabs and conveyors into heaps or silos, oil by pipeline to a tank farm, passengers and cars through a
  ferry terminal with a ramp.
- The land side matters as much as the water side. A terminal hands cargo to trains and lorries.
- Inland, the Rhine and the Danube carry much of Europe's bulk freight. A large Rhine barge carries about as much as
  100 lorries. The locks set the biggest ship a river takes.
- In most European ports the quays belong to a port authority, which leases them to terminal firms. Shipping lines
  only call.

## Attack

- Today a port never fills, so its size never matters and there is nothing to plan. That is a capacity problem, not a
  looks one. It is the reason to build anything here.
- Pilots, tugs and water depth: see Round 2.
- Ships are a real mode on our maps, more than planes. World generation makes main rivers that ships sail up, islands
  and port towns.
- Cheaper than airports, since ships already find their way. The new parts are who moors where, the wait at anchor,
  and the pieces.

## Directions

- A, berths. Today's dock piece, one ship at a time. The rest wait at anchor near the station and come in as a dock
  frees. More ships need more docks. Small engine work, no new art.
- B, quays and terminals. A quay is dragged along a coast or river bank like a road. Ships moor along it, each taking
  as many tiles as it is long, so one long quay takes several small ships or one big one. Pieces on the land behind it
  set what it handles and how fast: cranes for crates and goods, silos and conveyors for bulk, a tank farm for oil, a
  terminal for passengers. Each piece has staff, as airport pieces do. Ships wait at anchor when the quay is full.
- C, the town's harbour. A port town grows its own harbour in its dock quarter, and any company's ships call there and
  pay a fee per call, as real shipping lines do. The player builds no docks in a port town.
- My pick is B, with A's one-ship rule built first. A alone adds only the wait. The shape of the coast, ship sizes and
  what each terminal handles come with B.

## Round 2 (user, 2026-11-19)

- Picked: B. "c could be interesting. the game doesn't provide any prebuilt infra other than roads maybe so how could c
  work here? if it doesn't then we don't force it, but i'd like to try."
- "why not pilots and tugs? i like those"
- "what was that about water depth? our world doesn't even have water depths does it. if it's fun i wouldn't mind
  changing the world just for that, but it'd better be good"

## Round 2 answers

- C has a model in the engine: an oil rig comes with a dock no company owns, and any company's ships load there
  (`Industry::neutral_station`). Our towns also grow more than roads: stores, warehouse yards, sports fields. The hard
  part is the land side, since a company's trains and lorries cannot join a station nobody owns. Proposed trial: a
  port town grows a public passenger pier in its dock quarter from B's pieces. Any company's ferries call, and each
  call pays dues into the council's budget. Passengers walk in from the town, so the pier needs no land side. To
  check: how peeps pick a company's ferry at a stop several companies serve, by the liked company order
  ([company-ratings-liked-company-order.md](company-ratings-liked-company-order.md)). Freight quays follow only if the
  pier plays well.
- Pilots and tugs: I first skipped them because a rule like "big ships need a tug" with nothing to see is a tax. Here
  they fit as the water version of company vans ([drivers-and-vans.md](drivers-and-vans.md)). A pilot is staff, and a
  pilot boat takes the pilot out to a waiting ship. Tugs are boats the game drives, crewed by staff. They meet a big
  ship at the harbour mouth and push it to its berth. When a port has too few pilots or tugs, big ships wait at anchor
  longer. Both come after B, since they need berths and the anchorage. One morning at a port:

  ```
  06:10  the Maspalomas drops anchor off the harbour, berth 2 busy
  06:40  berth 2 frees, the pilot boat leaves the pilot station with Ana Weber
  06:55  Ana boards, the ship weighs anchor
  07:05  two tugs meet it at the harbour mouth and push it to berth 2
  07:20  moored, the tugs go back, the pilot boat takes Ana back to the pilot station
  ```

- Water depth: a cheap and a full version, moved to [water-depth.md](water-depth.md) Cheap or full.

## Round 3 (user, 2026-11-19)

- C dropped: "should we leave all the infra to the companies because yeah how do you even start using a pier as a
  company yourself?" A company can only send its ferries there, as to an oil rig, and can never build, grow or
  link it. Every port is a company's.
- Agreed: "pilots are hired people and tugs are pulled out of "thin air" by the game but still create a peep job".
  Pilot boats and tugs are free and come with the port, as vans come with a depot. Pilots and tug crews are hired
  staff.
- Water depth: "i don't understand the pracctical difference between cheap and full ... i am very curious about fun
  things that the full water depth could achieve but i don't understand what a draft or a dredge is"
  Answered in [water-depth.md](water-depth.md) Water depth explained.

## Round 4 (user, 2026-11-19)

- Full water depth agreed, as its own step after B: "yup i like the full plan and i am convinced now. i know it will
  take long, and hell, we will even have to modify the ship set too. i agree with this". Read as a yes to river barges
  and push convoys too, since only a shallow draft reaches the upper rivers.
- On the ferry braking into its dock ([longer-peep-day.md](longer-peep-day.md)): "looks fine, except for the ship
  rotating almost immediately. obviously the tugs would do that more realistically". Tugs turn a big ship at its berth
  at their own slow pace, in place of today's turn on the spot.

## Quays

Step 2, shaped 2026-11-19 once berths were built. What the engine gives:

- A dock stands on a sloped shore tile with the flat water tile in front. A ship stops on its first step into a water
  tile beside that and faces the way it came. Nothing turns it to lie along the dock.
- A straight coast is a row of sloped shore tiles, the slope a dock stands on. A river or canal bank is land beside flat
  water, sloped or level with it.
- A ship is one picture at one point, with no length. Measured from our art, the ferry, the mail boat, the barge, the
  box ship and the trawler draw about 1 tile long, the hovercraft, the small tanker, the milk tanker, the flatbed and
  the livestock ship about 2, the big tanker and the big bulk carrier about 3. The engine sorts a ship's picture in a
  box at most 2 tiles long.
- Modular airports give the model to copy: pieces as station tiles, a drag per piece, the rules for joining and
  removing, looks drawn in code and staff per piece ([airports-code.md](../airports-code.md)).

Attack:

- Speeds count a tile as 310 m. At that scale every ship is under a tile long, and each would take one quay tile. Quays
  follow the drawn hull instead, and a ship takes as many quay tiles as it draws, 1 to 3. The two 3-tile ships need a
  longer box to draw right beside quay pieces.
- A quay needs a new stop. Ships that stop on their first docking tile will bunch at the near end of the quay at odd
  angles. Each ship sails to its own stretch and stops there with its side against the quay. Where it must turn, it
  turns on the spot as today, until tugs turn it slowly in step 4.
- Generated coasts step in and out tile by tile, and a quay along the shore needs a straight run. The player levels the
  shore first, or the tool does it as the airport tool levels ground. A pier needs only open water.
- A quay alone is a row of docks that knows ship lengths. The land behind it makes the port, so terminals come right
  after, and the user judges the port in play with both.

Quay directions, on where a quay stands:

- A, quays along the shore. Dragged along a coast, river or canal bank. Ships lie end to end along it, each on its own
  stretch. A port grows along the coast, so a long straight shore is a good site, and a basin dug out of the shore and
  lined with quays makes a harbour inland, as in Hamburg and Rotterdam. Terminals stand right behind each stretch.
- B, piers out into the water. Dragged from the shore over the water, a deck on piles. Ships moor on both sides, so a
  pier holds twice the ships per tile of shore and fits any coast. Its land side is only at the root, so cargo runs
  along it by conveyor or pipeline, as at oil jetties and ferry piers. Once water depth is in, a pier reaches past the
  shallows off a beach.
- C, both, as two pieces of one tool, the way runways and terminals are at airports. A quay where the shore is straight
  and the port needs land behind it, a pier for oil, ferries or a beach.
- My pick is C. Quays carry most cargo, since their terminals sit right behind each ship. Piers fit what pipes or walks
  out from the shore, and they cost little, since today's dock already puts a station tile on the water.

```
A, quays along the shore             B, a pier                          C, both

. . . . . . . . . . . .              . . . . . . . . . . . .            . . . . . . . . . . . . . .
= = = = = = = = . . . .              _ _ _ _ _ # _ _ _ _ _ _            = = = = = = = = _ _ # _ _ _
f T T B B B ~ ~ ~ ~ ~ ~              ~ ~ ~ ~ B # T ~ ~ ~ ~ ~            f T T B B B ~ ~ ~ B # T ~ ~
~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~              ~ ~ ~ ~ B # T ~ ~ ~ ~ ~            ~ ~ ~ ~ ~ ~ ~ ~ ~ B # T ~ ~
~ ~ ~ ~ ~ ~ ~ ~ ~ a ~ ~              ~ ~ ~ ~ B # f ~ ~ ~ ~ ~            ~ ~ ~ ~ ~ ~ ~ ~ ~ B # f ~ ~
~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~              ~ ~ ~ ~ ~ # ~ ~ ~ ~ ~ ~            ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~

. land   _ shore   ~ water   = quay   # pier
f ferry, 1 tile   T small tanker, 2 tiles   B big bulk carrier, 3 tiles
a a big bulk carrier at anchor, since the 2 free quay tiles are too short for it
```

Defaults that need no answer:

- Each ship's length in tiles is a badge in the ship set, as fuel reads badges.
- A ship takes the free stretch nearest to it that fits its length. A ship too long for every free stretch waits at
  anchor as in step 1. A ship moored 15 days leaves for a waiting ship that fits no free stretch, as step 1 does for
  docks.
- Today's dock stays as a small landing for one ship of any length.
- The tool: a Quay and a Pier button in the dock toolbar, each dragged along X or Y, joining a station by the airport
  pieces' rules.

## Terminals

Step 3. Agreed in Round 2: pieces behind the quay set what it handles and how fast, each with staff. At airports, a
plane at a stand that touches a terminal loads at full speed and one at a remote stand at half speed
([airports-rest.md](../airports-rest.md)). Attack:

- A station is one pile of cargo in the engine. A crate a train unloads is on every quay of the station at once, so a
  terminal sets only how fast a ship loads, never how cargo moves on land.
- If a cargo loaded only where its piece stands, a small port would need every kind of piece. Real small ports load
  anything with a mobile crane, slowly, so a stretch with no piece for a cargo loads it at half speed, as a remote
  stand does.

Terminal directions, on which ships a piece serves:

- 1, by the stretch. A piece serves the quay tiles in front of it, as a terminal serves the stands at its front. A ship
  loads at full speed where a piece for its cargo stands behind its stretch, so where each kind of ship lies matters,
  and a bulk carrier at the container cranes loads slowly. The piece at a pier's root serves the whole pier.
- 2, by the port. A piece anywhere in the station lets the whole quay handle its cargo at full speed. The layout
  behind the quay does not matter.
- 3, ready-made terminals. A terminal is one block of fixed size, a container terminal 4 tiles along the quay and 3
  deep with its cranes and yard, and the quay tiles in front of it are its berths.
- My pick is 1. It works like airports, and it makes the land behind the quay part of the plan.

```
1, by the stretch               2, by the port                  3, ready-made terminals

. . . . . . . . . . . .         . K . . S . . . O . . .         . +-------+ +-------+ . .
. K . S S S . O O . . .         . . . . . . . . . . . .         . | crate | | bulk  | . .
= = = = = = = = = = . .         = = = = = = = = = = . .         . +-------+ +-------+ . .
~ g ~ B B B ~ T T ~ ~ ~         g B B B T T ~ ~ ~ ~ ~ ~         = = = = = = = = = = . .

K cranes for crates   S silos and conveyors for bulk   O tank farm for oil
g box ship   B big bulk carrier   T small tanker, each moored in front of the piece for its cargo in 1
```

## Round 5 (user, 2026-11-19)

- Quays: "for quays, do both". C agreed, quays and piers as two pieces of one tool.
- Terminals: "i don't understand terminals, is it a thing about where other blocks can be placed? like, contiguous to
  the terminal bulding vs "the general area of the port"?" Answered: pieces go anywhere either way. The question is
  which ships a piece speeds up: only those moored at the quay tiles it touches (1), or every ship in the station (2).
  I dropped 3, since ready-made blocks go against building a port piece by piece. Under 1, a ship takes a free
  stretch in front of a piece for its cargo when there is one, else any free stretch, and loads there at half speed.

## Round 6 (user, 2026-11-19)

- Terminals 1 agreed: "oh okay yeah i want the "bonus" to affect only the ships moored immediately in front of the
  relevant piece". The look of quays, piers and terminal pieces comes next as picture previews.

## Round 7 (user, 2026-11-19)

- Look: "modern but don't forget the usual noise/dithering step". A, the modern port, for quays, piers and terminal
  pieces, with the base set's grain as all our art has.
- "its pretty weird that your example port is BIGGER than the town itself, i'm guessing not all ports will be like
  that right?" Answered: a port is as big as the player builds it, piece by piece. The preview put every kind of piece
  in one picture. Each piece's art stays inside its own tile, so a 2-tile quay with one crane looks small.

## Build plan

Defaults unless the user objects. Play each step before the next.

1. Berths: a dock takes one ship at a time. A ship that finds every dock of its station taken waits at anchor a few
   tiles out, past the 3 tiles where ships ignore each other, and the first to arrive takes the next free dock. Its
   status line shows the wait. Engine only, no art.
   - Built 2026-11-19 (jgrpp 345d3e27c3 c0af9fa3ea, `XSLFI_PEEPS` 101, code in [ports-code.md](../ports-code.md)).
     Defaults picked for the user's review: ships anchor 4 Manhattan tiles from the docking tiles, on the first clear
     open water tile, and at the latest before the 3 tiles where they ignore each other. Ships take docks in the
     order they entered that range, and of two that entered on the same tick, the lower vehicle number goes first. A
     claim takes the nearest free dock the ship can reach. A ship holds its dock until it leaves. A ship moored 15
     days while another ship waits that could take its dock and reaches no free one leaves, full load or not, since
     the waiting ship can bring the load. A stopped ship keeps only the dock it is moored at, and a broken-down one
     keeps its place. An oil rig is one berth. The status line reads "Waiting for a berth at {STATION}" in orange.
   - Tested 2026-11-19 by `tools/shippace/` (jgrpp bfb407a1a2, dd4d6f1681): a station with a sea and a lake dock,
     whose sea ship no longer brakes for the lake's queue, and a full load that yields to its feeder, which no longer
     takes its dock straight back. Default picked for the user's review: a ship that yields keeps its full load order
     and waits at anchor behind the ship it let in, then moors again and loads what that ship brought, rather than
     sail on to its next order empty.
   - Defaults approved (user, 2026-11-19): "defaults are fine". On a screenshot of ships at anchor by a loading
     ferry: "i dont see anything particularly interesting in the screenshot so... yes i guess? need something more
     complete to start judging". The port is judged in play once quays and terminals are in.
2. Quays: a quay dragged along a coast or bank. A ship takes as many quay tiles as it is long, which needs a length
   per ship in the ship set and quay art. Agreed: C, quays and piers (Round 5).
   - Built 2026-11-19 (jgrpp 8bca58926c 82d7ba0d29 3ec6a9068e, `XSLFI_PEEPS` 105, code in
     [ports-code.md](../ports-code.md) Quays and piers, scene `tools/quays/`). Quay and Pier buttons sit beside the
     dock button, with a remove toggle. Defaults picked for the user's review: a drag builds only on tiles that
     already fit (a shore slope falling to the water, flat land level with a canal or river, or a water tile in a
     stepped coast, which becomes a deck, and a pier on water, from a shore slope at its root). It names the first
     tile that does not. Each piece moors ships only on the water tile straight off its water side, so a quay's
     corners and a pier's tip take none. Water beside another station's dock or piece moors none. Water between two
     pieces moors on its lower side only. A ship takes a dock before a stretch. Of the free stretches, it takes the
     one whose two ends lie nearest it, ties to the lower tile and then the lower side. Ships take stretches in
     arrival order among those a free stretch fits, so a long ship waits while a short one behind it takes a short
     gap. A ship moors 5 px off the piece and slides in and back out at 1 px a tick. It anchors no nearer a stretch
     than half its length. A removed piece sends a ship moored at it on to its next order and a ship sailing to it
     back to the wait. Demolish removes pieces too. Staff: one post per piece tile, from 2 per dock. Art and toolbar
     icons came with step 3.
   - Edge cases fixed 2026-11-19 (jgrpp quays2). Defaults picked for the user's review: a ship longer than every
     stretch it can reach takes the longest one whole and overhangs its ends, as a dock takes any ship, but never over a
     moored ship (default). A station whose pieces have no water left to moor on, say once a rival dock stands beside
     it, takes ships on any of its docking tiles as before berths (default). A moored ship keeps its stretch until it leaves, even once a
     rival dock goes up beside it (default). A ship at anchor where a new dock or pier puts a docking tile moves off
     and anchors again clear of the docks, for docks too (default). Waiters sail only for water they may moor on.
   - Fixed 2026-11-19 (jgrpp quays3): a ship counts only the docks, quays and piers on water it can reach. A station
     whose quays lie on a basin the ship cannot reach takes it on any docking tile on its water, as when a rival dock
     takes the water (default).
3. Terminals: pieces behind the quay set what it handles and how fast (cranes, silos and conveyors, a tank farm, a
   passenger terminal), each with staff as airport pieces have. Needs art. Agreed: 1, by the stretch (Round 6).
   Their look comes next as picture previews.
   - Built 2026-11-19 (jgrpp b12d3c2bcf, code in [ports-code.md](../ports-code.md) Terminals, scene `tools/quays/`).
     Four buttons beside Quay and Pier drag pieces along the land behind a quay.
     Defaults picked for the user's review: each piece is one tile right behind a quay tile, or behind a pier's root,
     and joins that quay's station (default). Cranes serve every cargo that is not bulk, liquid, passengers or mail,
     silos bulk, the tank farm liquids, the passenger terminal passengers and mail (default). A ship loads at full speed
     only when pieces for every cargo it carries stand behind the quay tiles its stretch lies along, its overhang not
     counted, else at half speed (default). A ship takes a free stretch at full speed for its cargo before the nearest
     one (Round 5). Staff: cranes 4 posts, the others 2 (default). A piece on a slope gets a levelled foundation, and a
     piece left when its quay goes stands and serves nothing (default).
   - Art built 2026-11-19 (jgrpp d17a3f53eb c538fd182a 42277c4c65 e6d7712f90 93b247af88,
     [sets-ports.md](../sets-ports.md)): the modern look, a ship crane whose boom reaches over its quay to a moored
     ship, over containers, silos with a conveyor, white tanks with a pipe and a glass hall, in company colours.
     Concrete quay and pier decks with a yellow edge line, bollards, fendered walls and a pier on piles, and toolbar
     icons. The hall's glass lights at night, and a bridge over a piece clears its art's height.
4. Pilots and tugs: pilot boats and tugs come free with the port, crewed by hired staff. Big ships wait at anchor
   for them, and tugs push them to the berth and turn them there.
   - Built 2026-11-19 (jgrpp 24a8c24eb3 9470a13dcc, `XSLFI_PEEPS` 111, code in [ports-code.md](../ports-code.md) Pilots
     and tugs, scene `tools/tugs/`). A ship of 3 tiles or more is big (default). It claims its berth, then lies at
     anchor while a pilot boat and two tugs sail out from the company's ship depot nearest the station, within 64 tiles
     on the ship's water (default). They come alongside on the side away from the quay: tugs near bow and stern, the
     pilot boat astern and a little to the side, clear of a ship moored behind. The ship then sails in
     at tug pace and turns four times slower than alone. Once it moors they go home. A station with quays or piers gets
     6 more staff posts: 2 pilots and 2 tugs of 2 crew (default). Its staff on shift set how many escorts run at once,
     at least one while anyone is hired, so big ships wait in turn when staff run short (default). With no depot in
     reach, no staff, or boats that never come, the ship comes in alone (default), and so does one calling at a classic
     dock or claiming its stretch from the quay's own water. The boats are free company ships on the crew boat code,
     which now shares its spawn with them (default). They never take a berth (default), and pass through moored ships.
     Pilot boat and tug models are the ship set's items 30 and 31, never on sale. The tugs turn a ship of 2 tiles or
     more a tile out from its quay, then push it sideways onto its berth, so its hull never crosses the deck. A ship of
     2 tiles or more that leaves a quay or pier drifts a tile out the same way before it turns. A ship held for its
     boats slows over its braking distance as at a berth.
5. Water depth, designed in [water-depth.md](water-depth.md): depth from world generation, drafts and the path check,
   the look, dredging, then river barges and push convoys.
