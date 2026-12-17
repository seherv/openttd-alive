class BendsIdle extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "BendsIdle"; }
	function GetShortName()   { return "BIDL"; }
	function GetDescription() { return "Only owns the company the bends scene's console builds as, since a headless game has none"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-11-19"; }
	function CreateInstance() { return "BendsIdle"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(BendsIdle());
