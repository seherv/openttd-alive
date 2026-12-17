class JunctionShow extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "JunctionShow"; }
	function GetShortName()   { return "JNCT"; }
	function GetDescription() { return "Builds stops and buses on the arms of the diagonal road junctions the console lays, then logs each bus's trips"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-11-19"; }
	function CreateInstance() { return "JunctionShow"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(JunctionShow());
