class BackstopShow extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "BackstopShow"; }
	function GetShortName()   { return "BKST"; }
	function GetDescription() { return "Holds buses at two lit junctions past the light's backstop: past a full bay, and before J"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-11-22"; }
	function CreateInstance() { return "BackstopShow"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(BackstopShow());
