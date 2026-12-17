class ShipPace extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "ShipPace"; }
	function GetShortName()   { return "SHPC"; }
	function GetDescription() { return "Runs passenger ferries and a hovercraft between docks on the sea map and times each trip from dock to dock"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-11-19"; }
	function CreateInstance() { return "ShipPace"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(ShipPace());
