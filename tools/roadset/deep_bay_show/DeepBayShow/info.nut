class DeepBayShow extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "DeepBayShow"; }
	function GetShortName()   { return "DBAY"; }
	function GetDescription() { return "Builds bus and truck yards off straight streets, fills them with semis, box trucks and buses, and tries inputs the yard rules refuse"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-10-29"; }
	function CreateInstance() { return "DeepBayShow"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(DeepBayShow());
