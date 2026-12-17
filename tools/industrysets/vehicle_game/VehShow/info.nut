class VehShow extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "VehShow"; }
	function GetShortName()   { return "VSHW"; }
	function GetDescription() { return "Builds a pose grid, line-ups and turning semis of our road vehicle set on levelled land for screenshots"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-10-20"; }
	function CreateInstance() { return "VehShow"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(VehShow());
