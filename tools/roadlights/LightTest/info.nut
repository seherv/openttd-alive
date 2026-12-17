class LightTest extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "LightTest"; }
	function GetShortName()   { return "LITE"; }
	function GetDescription() { return "Builds bus and tram routes through junctions for traffic lights, times their trips and logs stuck vehicles"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-10-20"; }
	function CreateInstance() { return "LightTest"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(LightTest());
