class TrainIntro extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "TrainIntro"; }
	function GetShortName()   { return "TRNI"; }
	function GetDescription() { return "Tries each day to buy a train set item sold from a late date, and logs when it can and what train length allows it"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-10-22"; }
	function CreateInstance() { return "TrainIntro"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(TrainIntro());
