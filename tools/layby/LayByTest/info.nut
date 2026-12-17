class LayByTest extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "LayByTest"; }
	function GetShortName()   { return "LAYB"; }
	function GetDescription() { return "Builds roads with lay-by stops, vehicles that load in them for set times and traffic past them, and logs trips, pull outs and stuck vehicles"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-10-22"; }
	function CreateInstance() { return "LayByTest"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(LayByTest());
