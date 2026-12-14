@echo off
setlocal
REM Wrapper around Build-GevinoOta.ps1
REM
REM   Build-GevinoOta.bat                          -> fresh rebuild + package (default)
REM   Build-GevinoOta.bat -Upload -BoardIp 192.168.40.79
REM   Build-GevinoOta.bat -Flash -Port COM4       -> also flash raw .bin over USB
REM   Build-GevinoOta.bat -Help                   -> full help
REM   Build-GevinoOta.bat ".\fw.bin"              -> explicit binary (no rebuild)

set "PS=powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Build-GevinoOta.ps1""

if "%~1"=="" (
  %PS%
  exit /b %ERRORLEVEL%
)

REM If the first argument looks like a file path, consume it as -Binary.
set "FIRST=%~1"
if "%FIRST:~0,1%"=="-" (
  %PS% %*
  exit /b %ERRORLEVEL%
)

set "BIN=%~1"
shift
%PS% -Binary "%BIN%" %1 %2 %3 %4 %5 %6 %7 %8 %9
exit /b %ERRORLEVEL%
