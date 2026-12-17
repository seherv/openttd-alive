# Hook points (src/)

- Peeps enter: UpdateStationWaiting station_cmd.cpp:4820 via MoveGoodsToStation :5107, fed by TownGenerateCargo town_cmd.cpp:575.
- Stay, transfer or deliver: VehicleCargoList::Stage cargopacket.cpp:646.
- Arrival: CargoPayment::PayFinalDelivery economy.cpp:1455.
- Loss: StationCargoList::Truncate cargopacket.cpp:1076, Vehicle::PreDestructor vehicle.cpp:1231, Station::~Station station.cpp:170.
- Homes and jobs appear or vanish: BuildTownHouse town_cmd.cpp:3121, ClearTownHouse :3447.
- Demand: DemandCalculator linkgraph/demands.cpp:268, node demand feed station_cmd.cpp:798.
- Worker-thread pattern: LinkGraphJob spawn and fixed-tick join, linkgraphschedule.cpp:49, :233, :349.
- Save versioning: XSLFI_ entries in sl/extended_ver_sl.h. Desync: UpdateStateChecksum, RecordSyncEvent.
