class PeelShow extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "PeelShow"; }
	function GetShortName()   { return "PEEL"; }
	function GetDescription() { return "Owns the company the peel scene's console drags build as, and runs buses round both diamonds for the screenshot"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-10-29"; }
	function CreateInstance() { return "PeelShow"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(PeelShow());
