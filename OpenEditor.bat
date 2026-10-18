@echo off
rem Opens the built copy in C:\Dev\JokerInThePack (ASCII-only path).
rem Opening this folder directly shows "Missing Modules" because it has no build output.
if not exist "C:\Dev\JokerInThePack\Binaries\Win64\UnrealEditor-JokerInThePack.dll" goto nobuild
start "" "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" "C:\Dev\JokerInThePack\JokerInThePack.uproject"
goto end
:nobuild
echo No built copy found in C:\Dev\JokerInThePack. Run build_watch.bat first.
pause
:end
