# Roads and town streets: traffic light hold lines, room and stops

The hold line, room between lights and stop room decisions of the traffic lights, split from
[roads-junction-crosswalks-and-traffic-lights.md](roads-junction-crosswalks-and-traffic-lights.md), where the Built
bullet they continue starts. Presses, timings, tests and costs are in
[roads-traffic-light-tests.md](roads-traffic-light-tests.md).

    - Every lit arm holds its traffic at one line before its crosswalk: the crosswalk's near bar, plus the held model's
      own drawn reach (a badge its set carries), plus half a unit, measured back along the road on the tile beside the
      junction, so a van, a bus and a semi all stop the same gap short of the bar. Facing N the reach runs to the ground
      front, not the roof, where a tall roof may be drawn over the stripes behind it (the user's ground-front pick,
      2026-11-21). Held distance (2026-11-21, "what i want is consistency"): every bar sits where its held lane meets
      the paint, for either road side, J's edge and the bent band too. The stripes sit half a unit off the generator's
      bands. The art stays as drawn. Our models stand 0.5 to 1.26 units before the stripes on a straight arm and 0.52 to
      1.82 on any arm: windows one drive step wide (1 unit, 1.41 on a piece). No front is held inside its turn. The turn
      zone is where a front coming in faces away from the road drawn where it stands, so a front on a diagonal piece
      facing along the piece is not turning and holds at the bar like any other (2026-11-21). A turn round on the hold
      tile is not in the zone. Every front asks for the move it will drive, a turn as a U-turn, before the first frame
      that crosses a line or enters a held stretch's lanes. A grant locks that move till the front leaves J
      (2026-11-22). A vehicle turning back at its tile's edge on a lit arm's held stretch turns there only when its
      whole length fits between the turn and the queue heading in, else on the next tile, so no tail blocks a waiting
      front's U-turn (2026-11-21). A turn at a stop on the held stretch follows the same rule. A front already turning
      round on its hold tile when the light comes on (built or relit) gets past its line to finish the turn, and walkers
      wait for it, since it can neither stop inside its turn nor back out of it (2026-11-21). One already heading in
      past its line, past its turn or straight in, is left as never let in, like any vehicle inside when the light came
      on. A long vehicle turning back, on plain road or in a drive-through stop, keeps its parts in order: a part behind
      drives to the edge where the part ahead turns, and one whose turn is shorter than the parts' spacing follows the
      way the part ahead left by (2026-11-21). Where a model's line falls in the zone, its line moves onto the tile
      before, and an arm with none takes no light. Every model on an arm stands the same gap past its reach
      (2026-11-20). That gap is taken over the models that can drive the arm, by the road and tram types of its tiles
      (the same table as the room need below), so a road arm never waits as far back as a tram needs. Measured
      2026-11-21 on both road sides, fronts stand within a drive step of a straight arm's gap on every arm kind: 0.5 to
      1 unit from the bar on a straight, 0.7 to 1.6 on a piece, the tile before a piece or a bent arm, whether the line
      lies on the hold tile or the tile before. The arms and lines are cached, never saved, and dropped by any command
      that may write the map. A trial that writes the map and puts it back (the room test, the fall check) reads them
      fresh and stores nothing, so no client keeps an arm of a map that never was. A stock arm's crosswalk lies at the
      junction's edge, or would where none is drawn (a zebra, bare ground, snow, a motorway), so its line falls on the
      tile beside. A drive-through stop there holds like a straight, its loading spot moved back behind the line, as
      beside any drawn crosswalk. Where that tile cannot hold a vehicle mid-tile (a junction, bend, depot, level
      crossing, bridge or tunnel head, a pair of pieces, tram track other than a straight through, another lit tile) the
      arm holds at the junction's own edge, that tile's far edge as its vehicles drive. Before an unlit junction there,
      a vehicle waits before that tile, and a front on it heading in counts as the light's own mover, let in at that
      tile's edge by the light's rules. A red light brakes by the drive table frames. The room check looks up to 3 tiles
      along the way out, to the next junction: moving vehicles ahead close up behind the nearest standing vehicle,
      vehicle in a road stop, drive-through stop's loading place, stop line, lit tile, level crossing, or an unlit
      junction's edge, where crossing traffic can stop them. With no moving vehicle ahead an unlit junction holds no
      green back. A lit junction on the way out always counts as a stop line, since crossing traffic can turn it red any
      tick. A zebra counts as one only while its walk turn is due or under way, or a walker is due before a vehicle let
      in now could get there (twice its time at its top speed or the road's limit, starting at rest). Otherwise it is
      plain road, the check looks as far past it as the zebra's own, everyone ahead must fit past it, and a second zebra
      in a row is a stop line. So a zebra 2 tiles past a junction holds back no vehicle tailing close. A walker that
      presses with no warning still gets its 60 ticks of keep, which a vehicle needing longer to clear can miss. A bay
      stop on the way out with no free bay, a busy entrance or a vehicle ahead heading in counts as no room, so vehicles
      wait before the junction, and a vehicle leaving the bay waits while one on the lit tile heads in and a bay is
      free. Both lanes of a one-way road ask for one arm, which has no room while either lane lacks it. So a stop beside
      a lit junction takes one bus a lane, a second waiting inside it. A vehicle with no room claims no turn and keeps
      no press waiting. A front the light holds 1480 ticks goes in without room, save into a full bay or yard it is
      bound for, in its phase, across no move inside but one stopped, also before J. One parked
      inside, the tail of a long vehicle loading past the tile or one standing 90 ticks behind a queue ahead, lets
      crossing traffic through as unlit traffic does, and a walk turn starts beside it, as the light cannot clear it. A
      road vehicle turning back on its tile never asks. No light with a level crossing within 2 tiles along a road or a
      lit tile beside it, and a light whose neighbour becomes one goes within 64 ticks.
    - A zebra arm holds on the zebra tile by the same line (Zebra hold in
      [roads-junction-crosswalks-and-traffic-lights.md](roads-junction-crosswalks-and-traffic-lights.md)), so its room
      check counts neither the asking front nor the fronts waiting behind their line on the zebra as standing ahead of
      it.
    - Room between lights (user, 2026-11-20: "two lights must leave room between them for the longest vehicle of
      that street"): the stretch from a lit arm's hold line to the next place a vehicle may not stand (the far light's
      hold line, or the near edge of an unlit junction with a light just past it, or of a level crossing) must hold the
      street's longest vehicle. The need is per road and tram type, from every engine of the loaded sets built for the
      map's climate, available or not: total articulated length plus the exit gap of 2, plus 8 for an articulated one.
      With our sets a road needs 30 units (Road Hog's semi, 20 long) and a tramway 42 (our 4-car tram). A tile gives
      the frames driven on it, 16 plain, so two road lights need two plain tiles between and two tram lights
      three. An unlit junction right beside a lit arm holds that arm's traffic before it, so the room is measured from
      the other light's side. A light built too close is refused, and so is every build that would squeeze a lit pair
      or turn a light dark: a road or tram piece, a junction made by a new road, a zebra, a level crossing, a diagonal
      piece, tram track laid on a stretch, a road or tram type conversion, a stop or waypoint on a lit zebra, a bay stop
      or yard built onto an arm's edge. A drive-through stop elsewhere is plain road to the rule, as vehicles stand in
      it. One shared test tries the build
      on the map, checks every light within reach still stands, and undoes it. Town growth
      calls the same commands, so a refused town road builds elsewhere. Removing road is never checked. A level
      crossing inside the need is refused even with no light past it, since a long tail would stand on the rails.
      So a long vehicle let into a lit junction always stops whole before the next line.
    - Stop room (user, 2026-11-21: "Refuse short stops"): a drive-through bus or lorry stop on a lit arm's hold tile,
      or past plain straight road or other stops from it, must hold the longest vehicle that loads there with no part on a crosswalk or
      inside a junction. The need is per stop kind and road or tram type: the longest articulated length of every
      engine of the climate that can use it (a passenger cargo for a bus stop, any other for a lorry stop). With our
      sets a road needs 8 for buses and 20 for lorries, a tramway 32 for both. The room is the stop's run of in-line
      tiles of the same station and kind, measured both ways: heading in, from the loading spot moved back behind the
      line to the run's far end, less a lit crosswalk there; heading out, from the crosswalk's near bar over any plain
      road between to the run's far end. The shorter counts; past other tiles only heading out counts, as the tail
      heading in trails on them. A junction beyond the run's far end counts its crosswalk line even when none is
      drawn yet. A plain lit junction gives 14 units at one tile and 30 at two on its NE arm, 45 at three on its SW arm
      (a tail's box falls short a unit differently by heading): a bus stop of one tile, a lorry stop of two and a tram
      stop of three. A one-tile tram stop past one plain tile gives 32 on the SW arm and is built, on the NE arm it is
      refused. Heading in, the room is the run alone even with plain road past its far end, since removing that road is
      no checked command: a two-tile tram stop on the SW arm gives 32 heading out but 29 heading in and stays refused.
      Measured 2026-11-21, every refused stop beside a lit junction lacks room for its longest vehicle one way or the
      other. A front loading at a stop one plain tile before the hold tile stands behind its line, bus and tram, both
      road sides. Building or extending such a stop short, removing or bulldozing a tile so the run gets short, adding
      tram or converting a type under it so the need grows, and lighting a junction beside a short stop are all
      refused ("road stop too short for the traffic lights beside it"). A stop's kind cannot change in place. A short
      stop already in a save stays, and only a build that makes it shorter is refused.
    - Stops beside a lit arm (measured 2026-11-21, both road sides): every road bus (7 and 8 long) loads with its front
      behind the line and its tail on the stop, at a one-tile lay-by, a two-tile one and on the cross road. A second
      bus loading queued behind the first can stand with its tail off a one-tile stop, never on a lit crosswalk. An
      articulated tram (16 or 32 long) at a three-tile tram stop loads whole, behind the line and clear of J's
      crosswalk, at a lit arm with snow too. No other vehicle in the lit
      scenes stands on a lit junction's or zebra's crosswalk other than the one it waits at or is let over: the lights
      count tallies standing fronts with a part or tail on another drawn crosswalk, lit and unlit apart, and reads 0
      lit.
