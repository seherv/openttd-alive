class QuayPace extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "QuayPace"; }
	function GetShortName()   { return "QYPC"; }
	function GetDescription() { return "Runs ships of 1, 2 and 3 tiles to the quays and the pier run.sh builds on the quay map"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-11-19"; }
	function CreateInstance() { return "QuayPace"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(QuayPace());
