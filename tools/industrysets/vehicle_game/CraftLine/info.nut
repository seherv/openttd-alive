class CraftLine extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "CraftLine"; }
	function GetShortName()   { return "CRFL"; }
	function GetDescription() { return "Buys every ship or aircraft of our sets and runs each on its own line, full loading at one stop and unloading at the other"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-10-22"; }
	function CreateInstance() { return "CraftLine"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(CraftLine());
