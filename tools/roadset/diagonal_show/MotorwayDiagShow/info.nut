class MotorwayDiagShow extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "MotorwayDiagShow"; }
	function GetShortName()   { return "MDSH"; }
	function GetDescription() { return "Closes the diagonal motorway scene's ends with roads and stops and runs buses end to end"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-11-22"; }
	function CreateInstance() { return "MotorwayDiagShow"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(MotorwayDiagShow());
