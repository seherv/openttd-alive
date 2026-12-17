class DiamondShow extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "DiamondShow"; }
	function GetShortName()   { return "DIAM"; }
	function GetDescription() { return "Joins the slip roads, crossing roads, stops and buses to the two diamond interchanges the console lays, then logs which way the buses move, each exit and entry used, and speeds at the exits"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-10-29"; }
	function CreateInstance() { return "DiamondShow"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(DiamondShow());
