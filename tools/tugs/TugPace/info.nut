class TugPace extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "TugPace"; }
	function GetShortName()   { return "TGPC"; }
	function GetDescription() { return "Runs big and small ships to the quays tools/tugs/run.sh builds and breaks the pilot and tug runs on cue"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-11-19"; }
	function CreateInstance() { return "TugPace"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(TugPace());
