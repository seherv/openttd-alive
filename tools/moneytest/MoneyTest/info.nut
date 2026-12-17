class MoneyTest extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "MoneyTest"; }
	function GetShortName()   { return "MONT"; }
	function GetDescription() { return "Prices the money table's road trial, train line and rail stations, then times full loads on the trial and line"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-10-22"; }
	function CreateInstance() { return "MoneyTest"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(MoneyTest());
