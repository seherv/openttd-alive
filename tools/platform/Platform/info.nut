class Platform extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "Platform"; }
	function GetShortName()   { return "PLTF"; }
	function GetDescription() { return "Funds two offshore platforms on the sea map, a crew dock and ship depot in reach of one, and a supply ship bringing it bread"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-11-19"; }
	function CreateInstance() { return "Platform"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(Platform());
