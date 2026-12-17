class IndTest extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "IndTest"; }
	function GetShortName()   { return "INDT"; }
	function GetDescription() { return "Reports the industry set and trucks grain from an arable farm to a bug farm it funds"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-10-06"; }
	function CreateInstance() { return "IndTest"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(IndTest());
