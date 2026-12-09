@echo off
rem Copyright (c) 2026 Henry Frodsham
rem
rem samples where the CPU time goes with Visual Studio 2022's own profiler
rem (the CPU Usage tool of Debug > Performance Profiler), without opening the
rem IDE. AGENTS.md rule 4: use it on a change that might slow the game down.
rem
rem   tools\profile_cpu.cmd                  the tests, Release build
rem   tools\profile_cpu.cmd application.exe  the game: play, then close it
rem   tools\profile_cpu.cmd tests.exe -tc="Wheel*"
rem
rem the result is a .diagsession beside the executable: open it in Visual
rem Studio (File > Open) for the call tree, hot path and flame graph. build
rem Release first; its symbols are kept, so functions have their names.
rem it waits for the program to exit, so it can run unattended
setlocal
set "COLLECTOR=%ProgramFiles%\Microsoft Visual Studio\2022\Community\Team Tools\DiagnosticsHub\Collector"
if not exist "%COLLECTOR%\VSDiagnostics.exe" (
  echo VSDiagnostics.exe not found under "%COLLECTOR%". it comes with Visual Studio 2022
  exit /b 2
)
set "BIN=%~dp0..\x64\Release"
set "TARGET=%~1"
if "%TARGET%"=="" set "TARGET=tests.exe"
if not exist "%BIN%\%TARGET%" (
  echo %BIN%\%TARGET% not found: build the Release configuration first
  exit /b 2
)
shift
set "ARGS="
:collect
if "%~1"=="" goto run
set "ARGS=%ARGS% %1"
shift
goto collect

:run
pushd "%BIN%"
set "OUTPUT=%CD%\%TARGET:.exe=%_cpu.diagsession"
"%COLLECTOR%\VSDiagnostics.exe" start 7 /launch:"%CD%\%TARGET%" /launchArgs:"%ARGS%" /loadConfig:"%COLLECTOR%\AgentConfigs\CpuUsageHigh.json"
if errorlevel 1 (
  popd
  exit /b 1
)
echo profiling %TARGET% until it exits (close the game if it is the game)
:wait
ping -n 2 127.0.0.1 >nul
tasklist /FI "IMAGENAME eq %TARGET%" 2>nul | find /I "%TARGET%" >nul
if not errorlevel 1 goto wait
"%COLLECTOR%\VSDiagnostics.exe" stop 7 /output:"%OUTPUT%"
popd
echo wrote %OUTPUT%
