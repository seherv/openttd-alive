class DiagonalShow extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "DiagonalShow"; }
	function GetShortName()   { return "DIAG"; }
	function GetDescription() { return "Joins roads, stops and buses to the diagonal road runs the console lays, then logs the buses crossing each run both ways"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-11-17"; }
	function CreateInstance() { return "DiagonalShow"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(DiagonalShow());
