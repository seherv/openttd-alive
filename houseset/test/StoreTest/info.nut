class StoreTest extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "StoreTest"; }
	function GetShortName()   { return "STRT"; }
	function GetDescription() { return "Funds buildings in every town, founds stores as a player and reports what each tile accepts"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-10-06"; }
	function CreateInstance() { return "StoreTest"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
	function GetSettings() {
		AddSetting({name = "found_month", description = "Month whose census the AI founds its stores after", min_value = 2, max_value = 1200, default_value = 2, flags = CONFIG_NONE});
	}
}

RegisterAI(StoreTest());
