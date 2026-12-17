# Van windows and vehicles waiting for a driver

Current rules: [Vehicles and drivers](../systems/vehicles.md). This page records how they were decided.

Read before changing a van's window, or the status line and the depot marks of a vehicle that has no driver yet. The
rounds and what was agreed are in [drivers-and-vans.md](drivers-and-vans.md).

## Van windows (picked 2026-11-16, round 2 1A)

The normal vehicle window, cut down to its view, its status and a Route button that opens a read-only stop list. A
van's window has no number, no profit and no other buttons.

```
+ Company van ---------------+   + Route ----------------------------+
| [    view of the van     ] |   |   1  Pick up Ana Weber, Lindenhof |
| Picking up Ben Kraus       |   | > 2  Pick up Ben Kraus, Lindenhof |
| [Route]                    |   |   3  Pick up Mia Braun, Oststadt  |
+----------------------------+   |   4  Drop at Nordring depot       |
                                 +-----------------------------------+
```

## A vehicle with no driver yet (B and C picked, user 2026-11-16)

Every direction shares the status line at the foot of the vehicle window, which is also its start and stop button:

- "Waiting for driver, van leaves 04:10", then "Waiting for driver, van due 05:12", in the normal text colour, since
  it is taken care of. The tooltip names the driver and where the van picks them up.
- "Waiting for driver, walking in, due 07:40" in orange, after a cut.
- "No driver can reach this depot" in red, as "Stopped" is.

Where else it shows:

- A, the status line alone. Least code, text only.
- B, the view follows the van (my pick). While the vehicle waits, its window's view follows the van bringing its
  driver, labelled with the driver's name, and clicking it centres the main view on the van. When the driver is
  aboard, the view goes back to the vehicle. The map shows it being taken care of.
- C, the depot window. Each waiting vehicle gets a small driver mark and the van's due time under its picture, and a
  line under the staff line reads "2 waiting for drivers, 2 vans out".

```
A, B: the bus window                       C: the depot window
+ Bus 14 ----------------------------+     + Nordring depot ---------------------------+
| [  view: depot (A) or van (B) ] [] |     |  [bus 14]  [bus 15]  [bus 16]  [bus 17]   |
| [   B: "Van with Ana Weber"   ] [] |     |   driver    driver                        |
| [                             ] [] |     |   05:12     05:20                         |
+------------------------------------+     | Mechanics: 3 of 6   3 local  0 ride in    |
| Waiting for driver, van due 05:12  |     | 2 waiting for drivers, 2 vans out         |
+------------------------------------+     +-------------------------------------------+
```

## Why a vehicle waits and where its driver lives (1 and 3 picked, user 2026-12-16)

The user saw "Waiting for driver, due 14:00" on a new bus and could not tell why, or where the driver lived. Only the
details window named the driver and the town, and nothing gave the reason.

- 1, the view shows the driver's home until their van is out, labelled with their name and what they do now ("Carmen
  Martín Gutiérrez, at home"). A click on the view or the label centres the main view on the house. The status line
  gives the reason in place of a bare time: "next shift 14:00", "late, still out", "on foot, due 13:52".
- 3, a Drivers button on the vehicle window opens a list of the vehicle's shifts for a day, each with its hours, its
  driver, their home town and what they do now.
- Dropped, 2: the reason in the status line's tooltip and the details line alone. It brought back the tooltip text
  dropped on 2026-11-17.

```
+ VH 2 #1 ------------------------------+   + VH 2 #1 (Drivers) ---------------------------------------+
| [       view of the house           ] |   |   14:00 to 23:00  Carmen Martín    Villahormiga  at home   |
| [ Carmen Martín Gutiérrez, at home  ] |   |   05:00 to 14:00  Lucía Ruiz Gil   Villahormiga  off today |
| Waiting for driver, next shift 14:00  |   |                                                            |
+---------------------------------------+   +------------------------------------------------------------+
```

Two bugs came out of the same save. The time shown could be that of a shift already under way, and a driver hired while
at home kept an outing planned before the hire, so they came hours late to a shift that had begun. Now a late driver
shows as late, and one free to go leaves for a shift under way at once.
