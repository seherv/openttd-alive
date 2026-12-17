class VehLine extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "VehLine"; }
	function GetShortName()   { return "VHLN"; }
	function GetDescription() { return "Runs each vehicle of our road vehicle set on its own road or tram line, full loading at one stop and unloading at the other"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-10-22"; }
	function CreateInstance() { return "VehLine"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(VehLine());
