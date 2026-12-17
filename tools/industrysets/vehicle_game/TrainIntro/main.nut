class TrainIntro extends AIController {
	function Start();
}

// train_line.py writes intro.nut beside this file: LATE, the item sold from a late date, and TRACK, an item sold from the
// first day whose rail type the depot takes. Each day the AI tries to buy LATE in its depot, start it and sell it again. It
// logs each change of outcome with the date and vehicle.max_train_length, which the month scripts change, and the
// introduction date the game drew for LATE once it is sold.
require("intro.nut");

function Log(message) { AILog.Info("TRAININTRO " + message); }

function Pad(n) { return (n < 10 ? "0" : "") + n; }

function DateText(date) {
	return AIDate.GetYear(date) + "-" + Pad(AIDate.GetMonth(date)) + "-" + Pad(AIDate.GetDayOfMonth(date));
}

// The engine of that name the company can buy now, or -1. An engine not yet sold is not in the company's list at all.
function EngineNamed(name) {
	foreach (engine, _ in AIEngineList(AIVehicle.VT_RAIL)) {
		if (AIEngine.IsBuildable(engine) && AIEngine.GetName(engine) == name) return engine;
	}
	return -1;
}

function TrainIntro::Start() {
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	AIRail.SetCurrentRailType(AIEngine.GetRailType(EngineNamed(TRACK)));
	local depot = -1;
	for (local y = 8; depot == -1 && y < AIMap.GetMapSizeY() - 8; y += 4) {
		for (local x = 8; x < AIMap.GetMapSizeX() - 8; x += 4) {
			local tile = AIMap.GetTileIndex(x, y);
			local front = AIMap.GetTileIndex(x + 1, y);
			if (!AITile.IsBuildableRectangle(tile, 3, 1)) continue;
			AITile.LevelTiles(tile, AIMap.GetTileIndex(x + 3, y + 1));
			if (AIRail.BuildRailDepot(tile, front) && AIRail.BuildRail(tile, front, AIMap.GetTileIndex(x + 2, y))) {
				depot = tile;
				break;
			}
		}
	}
	if (depot == -1) {
		Log("failed|no depot|" + AIError.GetLastErrorString());
		return;
	}
	Log("depot|" + DateText(AIDate.GetCurrentDate()));
	local last = "";
	local drawn = false;
	while (true) {
		local date = AIDate.GetCurrentDate();
		local length = AIGameSettings.GetValue("vehicle.max_train_length");
		local engine = EngineNamed(LATE);
		local outcome = "not sold";
		if (engine != -1 && !drawn) {
			drawn = true;
			Log("intro|" + DateText(AIEngine.GetDesignDate(engine)));
		}
		if (engine != -1) {
			local train = AIVehicle.BuildVehicle(depot, engine);
			if (AIVehicle.IsValidVehicle(train)) {
				outcome = "bought, " + AIVehicle.GetLength(train) + " units long";
				// Started and stopped in the same tick, it is still in the depot to be sold.
				if (AIVehicle.StartStopVehicle(train)) {
					outcome += ", starts";
					AIVehicle.StartStopVehicle(train);
				} else {
					outcome += ", start refused, " + AIError.GetLastErrorString();
				}
				AIVehicle.SellVehicle(train);
			} else {
				outcome = "refused, " + AIError.GetLastErrorString();
			}
		}
		local state = "max " + length + "|" + outcome;
		if (state != last) Log("buy|" + DateText(date) + "|" + state);
		last = state;
		this.Sleep(74);
	}
}
