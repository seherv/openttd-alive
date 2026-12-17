class FishCrews extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "FishCrews"; }
	function GetShortName()   { return "FSHC"; }
	function GetDescription() { return "Funds three fishing grounds on the sea map and works them with no, one and two trawlers"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-11-19"; }
	function CreateInstance() { return "FishCrews"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(FishCrews());
