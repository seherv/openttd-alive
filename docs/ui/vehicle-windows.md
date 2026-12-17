# Vehicle windows (2026-10-15)

Decided (user, 2026-10-15, DESIGN.md Money, Vehicle wear):
- The vehicle details window's running cost line shows wear after the cost, "Running Cost: £10,100/yr (+44% wear)". A vehicle with no wear shows the plain line.
- The vehicle list shows each vehicle's wear on its row, "wear +44%", and gets a sort by wear, so a worn vehicle in a big fleet is easy to find.
- Company settings: autorenew renews at a wear share, "Renew at wear: +100%", in place of the months before or after the vehicle's life. The money kept after renewing stays.
- Built 2026-10-16 (jgrpp 51e31f6). The details window drops its reliability line. A list row adds ", wear +44%" after
  its profit line from +1%, on each vehicle's row, not on a shared orders group's. The sort is called Wear. The train
  details' information tab shows "Wear: +36%" under each engine, where it showed reliability and breakdowns.
- Crew (user, 2026-11-17): the details window gets one line under Profit, the driver aboard and when the shift ends,
  "Driver: Jorge Núñez Díaz from Valdebugos, until 14:00". A crew of several names the first and counts the rest,
  "Crew: Ana Ruiz Gil and 3 more, until 14:00". Other states: "Driver: Paula Álvarez Marín from Valdebugos, in the
  van", "Driver: none, no driver can reach Cocheras de Valdebugos", "Crew: 1 of 2, Ana Ruiz Gil, short until the next
  stop". The start/stop bar keeps its status text, and its tooltip loses the driver and goes back to the start/stop
  hint, keeping the loading reasons ([loading-status.md](loading-status.md)).
- Fuel: the details fuel line adds the litres from company tanks, "Fuel this year: €982 (1,792 L, 900 L own)"
  ([../design/company-fuel-tanks.md](../design/company-fuel-tanks.md)).
- Built 2026-11-17: the crew line (jgrpp 77d8f33945) and the fuel line's litres (jgrpp e57ff780da). The own litres show
  only once a vehicle has drawn from a tank this year.
- Drivers (user, 2026-12-16): while a vehicle waits for its driver, the view shows the driver's home until their van is
  out, the start/stop bar gives the reason, and a Drivers button under the details button lists the vehicle's shifts.
  Wording, colours and the list are in [../peeps-drivers.md](../peeps-drivers.md) Vehicle and depot windows, and the
  directions in [../design/drivers-van-windows.md](../design/drivers-van-windows.md).
- Buy window running cost (user, 2026-12-10): the line left fuel out, so the electric bus looked dearer to run than
  the big bus while it runs at about 64% of the cost with fuel. A model that burns fuel now shows one estimated total,
  "Running Cost: ~€3,500/year", over the line "Runs on electricity, 130 kWh/100 km". The estimate drives the model all day
  at the game's day length and buys its fuel at today's price ([../peeps-fuel.md](../peeps-fuel.md) Buy window). The
  new model preview shows the same two lines.
