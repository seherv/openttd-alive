class WalkShow extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "WalkShow"; }
	function GetShortName()   { return "WALK"; }
	function GetDescription() { return "Builds the walk zone scene beside a town: a bus stop beside a railway with a level crossing and a road bridge, a rail station, a lorry-only stop and a canal"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-10-23"; }
	function CreateInstance() { return "WalkShow"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(WalkShow());
