class RampDrive extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "RampDrive"; }
	function GetShortName()   { return "RMPD"; }
	function GetDescription() { return "Owns the company the ramp drive scene's console drags build as, and runs buses between its interchanges"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-12-16"; }
	function CreateInstance() { return "RampDrive"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(RampDrive());
