class MotorwayShow extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "MotorwayShow"; }
	function GetShortName()   { return "MWAY"; }
	function GetDescription() { return "Joins roads, stops and buses to the motorway the console lays, then logs which way the buses move and the ramps, bends, slip, bridges and tunnels they use"; }
	function GetVersion()     { return 3; }
	function GetDate()        { return "2026-10-23"; }
	function CreateInstance() { return "MotorwayShow"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(MotorwayShow());
