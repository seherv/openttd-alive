class TrainLine extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "TrainLine"; }
	function GetShortName()   { return "TRNL"; }
	function GetDescription() { return "Buys every train of our train set and runs each design train on its own line, full loading at one station and unloading at the other"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-10-22"; }
	function CreateInstance() { return "TrainLine"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(TrainLine());
