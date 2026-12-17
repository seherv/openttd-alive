class TurnTest extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "TurnTest"; }
	function GetShortName()   { return "TURN"; }
	function GetDescription() { return "Builds road and tram lines whose next stop lies behind the vehicle, logs where vehicles turn and times their trips"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-10-20"; }
	function CreateInstance() { return "TurnTest"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(TurnTest());
