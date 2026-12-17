class BayShow extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "BayShow"; }
	function GetShortName()   { return "BAYS"; }
	function GetDescription() { return "Builds lay-by stops on a town's straight roads, a one-way loop and a country road, with buses, trucks and semis calling at them and passing, for the lay-by screenshots"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-10-20"; }
	function CreateInstance() { return "BayShow"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(BayShow());
