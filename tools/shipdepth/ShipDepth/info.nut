class ShipDepth extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "ShipDepth"; }
	function GetShortName()   { return "SHDP"; }
	function GetDescription() { return "Runs shallow and deep ships between docks on the sea map with carved depths and logs where each one sails"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-11-21"; }
	function CreateInstance() { return "ShipDepth"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
	function GetSettings() {
		AddSetting({name = "scene", description = "0 the sea scene (run.sh), 1 the river barges on the shoal inlet (barges.sh), 2 the push convoys (convoys.sh), 3 the sea scene with the dredge route (run.sh dredge)",
			min_value = 0, max_value = 3, default_value = 0, flags = AICONFIG_NONE});
	}
}

RegisterAI(ShipDepth());
