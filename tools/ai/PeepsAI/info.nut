class PeepsAI extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "PeepsAI"; }
	function GetShortName()   { return "PEEP"; }
	function GetDescription() { return "Test traffic for openttd-alive: builds a fixed plan read from the map, every vehicle on a line, and keeps it running"; }
	function GetVersion()     { return 2; }
	function GetDate()        { return "2026-11-16"; }
	function CreateInstance() { return "PeepsAI"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }

	function GetSettings() {
		AddSetting({name = "role", description = "Role: 0 city buses and trams, 1 links between towns, 2 freight",
			min_value = 0, max_value = 2, default_value = 0, flags = CONFIG_NONE});
		AddLabels("role", {_0 = "city", _1 = "link", _2 = "freight"});
		AddSetting({name = "towns", description = "Towns the city role serves, biggest first",
			min_value = 1, max_value = 64, default_value = 6, flags = CONFIG_NONE});
	}
}

RegisterAI(PeepsAI());
