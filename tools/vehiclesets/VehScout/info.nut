class VehScout extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "VehScout"; }
	function GetShortName()   { return "VSCT"; }
	function GetDescription() { return "Builds one of every buildable engine in depots and logs its stats, refit capacities and depot place"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-10-16"; }
	function CreateInstance() { return "VehScout"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(VehScout());
