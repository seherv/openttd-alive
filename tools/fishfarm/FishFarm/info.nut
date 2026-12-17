class FishFarm extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "FishFarm"; }
	function GetShortName()   { return "FSHF"; }
	function GetDescription() { return "Funds two fish farms in the bay map, cuts one off from its shore base, and runs a feed ship to the other and a fish ship from it"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-11-19"; }
	function CreateInstance() { return "FishFarm"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }

	function GetSettings() {
		AddSetting({name = "break", description = "From April: 0 nothing, 1 cut the reached farm's shore base off, 2 stop the fish ship on the pens' berth, 3 demolish the town's houses, 4 wall the reached farm's landing in at night",
			min_value = 0, max_value = 4, default_value = 0, flags = CONFIG_NONE});
		AddSetting({name = "slop", description = "Whether the feed ship carries slop, not grain", default_value = 0, flags = CONFIG_BOOLEAN});
	}
}

RegisterAI(FishFarm());
