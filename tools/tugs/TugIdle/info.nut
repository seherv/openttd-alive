class TugIdle extends AIInfo {
	function GetAuthor()      { return "openttd-alive"; }
	function GetName()        { return "TugIdle"; }
	function GetShortName()   { return "TGID"; }
	function GetDescription() { return "A second company that does nothing, so the tug scene can delete the first as at a bankruptcy"; }
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-11-19"; }
	function CreateInstance() { return "TugIdle"; }
	function GetAPIVersion()  { return "15"; }
	function UseAsRandomAI()  { return false; }
}

RegisterAI(TugIdle());
