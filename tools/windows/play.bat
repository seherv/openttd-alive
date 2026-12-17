@echo off
rem Starts the play build. PEEPS_TEST=1 shows the test console commands, for when Claude asks for a reading.
cd /d "%~dp0"
set PEEPS_TEST=1
start "" "%~dp0openttd.exe" %*
