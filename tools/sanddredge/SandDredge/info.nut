class SandDredge extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "SandDredge"; }
	function GetShortName()   { return "SNDD"; }
	function GetDescription() { return "Funds two sand banks and a glass works on the sea map and works one bank with a dredger"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-11-19"; }
	function CreateInstance() { return "SandDredge"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(SandDredge());
