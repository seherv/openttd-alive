import("pathfinder.road", "RoadPF", 3);
import("pathfinder.rail", "RailPF", 1);

require("util.nut");
require("engines.nut");
require("stops.nut");
require("depots.nut");
require("lines.nut");
require("routes.nut");
require("upkeep.nut");
require("teardown.nut");
require("city.nut");
require("link.nut");
require("freight.nut");

const SAVE_VERSION = 2; ///< Load gets the saving AI's info.nut GetVersion, so the two move together.
// Ticks between wakes: a plan step per wake while the plan builds, then a look at the date for the monthly round.
const PLAN_SLEEP = 10;
const IDLE_SLEEP = 200;

class PeepsAI extends AIController {
	role = 0;
	cargo = -1;
	records = null; ///< One record per line this company runs, see lines.nut.
	teardowns = null; ///< Teardowns of what dropped lines and refused plans built (teardown.nut).
	plan = null;
	loaded = null;  ///< The table Load read, used once by Start.
	delivered_read = null; ///< {quarter, total}: the quarter's delivered total at the last monthly round, for the log.

	constructor() {
		this.records = [];
		this.teardowns = [];
	}

	function Start();
	function Save();
	function Load(version, data);
	function NewPlan(state);
	function AdoptLines(saved);

	function FindRecord(town, kind) {
		foreach (record in this.records) if (record.town == town && record.kind == kind) return record;
		return null;
	}

	function HasKey(key) {
		foreach (record in this.records) if (record.key == key) return true;
		return false;
	}

	// Stations of every line this company runs.
	function UsedStations() {
		local used = [];
		foreach (line, _ in AILineList()) used.extend(LineStations(line));
		return used;
	}

	// The line whose stops are the stations of @p tiles in order, taken out of the records, or LINE_INVALID. When a
	// save fell after a plan step made its line but before it recorded it, AdoptLines reads the line back, and the step
	// finds it here and records it instead of making a second.
	function ClaimLine(tiles) {
		local stations = [];
		foreach (tile in tiles) stations.append(AIStation.GetStationID(tile));
		foreach (k, record in this.records) {
			if (record.key != null) continue;
			local calls = LineStations(record.line);
			if (calls.len() != stations.len()) continue;
			local same = true;
			foreach (n, station in stations) if (calls[n] != station) same = false;
			if (!same) continue;
			this.records.remove(k);
			Log("claimed line " + record.line);
			return record.line;
		}
		return AILine.LINE_INVALID;
	}
}

function PeepsAI::NewPlan(state) {
	if (this.role == 1) return LinkRole(this, state);
	if (this.role == 2) return FreightRole(this, state);
	return CityRole(this, state);
}

// Saved records whose lines still stand, plus a record read from the map for each line no saved record names, so a
// load cut between making a line and noting it still finds that line. Returns the records of lines gone with a closed
// end, for the plan to run again.
function PeepsAI::AdoptLines(saved) {
	local named = {};
	local gone = [];
	foreach (record in saved) {
		if (!AILine.IsValidLine(record.line)) {
			// A save fell after the line went, before a teardown took what it built or the plan took its closed end back.
			if (!TeardownQueued(this, record)) {
				local strays = LineStrays(this, record);
				TearDown(this, NewTeardown(RecordName(record), record, strays));
			}
			if (ClosedEnd(record) != null) gone.append(record);
			continue;
		}
		named[record.line] <- true;
		this.records.append(record);
	}
	foreach (line, _ in AILineList()) {
		if (line in named) continue;
		local record = RecordFromLine(line, this.cargo);
		Log("adopted line " + line + " " + RecordName(record));
		if (record.kind == "tram" && AILine.GetShape(line) != AILine.SHAPE_THERE_AND_BACK) {
			AILine.SetShape(line, AILine.SHAPE_THERE_AND_BACK, false);
		}
		this.records.append(record);
	}
	return gone;
}

function PeepsAI::Start() {
	this.role = AIController.GetSetting("role");
	if (this.loaded != null) this.role = this.loaded.role;
	this.cargo = PassengerCargo();
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	if (this.loaded == null) {
		local names = ["PeepsAI city", "PeepsAI link", "PeepsAI freight"];
		local name = names[this.role];
		for (local n = 2; !AICompany.SetName(name) && n < 10; n++) name = names[this.role] + " " + n;
	}
	// A save from before teardowns has none.
	if (this.loaded != null && "teardowns" in this.loaded) this.teardowns = this.loaded.teardowns;
	local gone = this.AdoptLines(this.loaded == null ? [] : this.loaded.records);
	this.plan = this.NewPlan(this.loaded == null ? null : this.loaded.plan);
	foreach (record in gone) Replan(this, record);
	Log("start role " + this.role + (this.loaded == null ? " new" : " loaded") + " lines " + this.records.len());
	this.loaded = null;

	local last_month = -1;
	local last_tick = this.GetTick();
	while (true) {
		DrainEvents();
		if (!this.plan.Done()) this.plan.Step();
		local tick = this.GetTick();
		if (this.teardowns.len() > 0) TeardownStep(this, tick - last_tick);
		last_tick = tick;
		local month = EconomyMonth();
		if (month != last_month) {
			if (last_month != -1) Upkeep(this);
			last_month = month;
		}
		this.Sleep(this.plan.Done() ? IDLE_SLEEP : PLAN_SLEEP);
	}
}

function PeepsAI::Save() {
	if (this.loaded != null) return this.loaded;
	return {role = this.role, plan = this.plan == null ? null : this.plan.Save(), records = this.records, teardowns = this.teardowns};
}

function PeepsAI::Load(version, data) {
	if (version != SAVE_VERSION) return;
	this.loaded = data;
}
