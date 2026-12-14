@echo off
setlocal
REM Discover Gevino boards by pure UDP broadcast (no TCP discovery).
REM   Find-Gevino.bat                              -> UDP broadcast discovery
REM   Find-Gevino.bat -Broadcast 192.168.40.255
REM   Find-Gevino.bat -TargetIp 192.168.40.79      -> UDP unicast probe (diagnostic)
REM   Find-Gevino.bat -Json
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Find-Gevino.ps1" %*
exit /b %ERRORLEVEL%
