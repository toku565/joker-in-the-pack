@echo off
rem Starts the game as a standalone window (-game). Unlike Play-In-Editor, the Esc key is NOT taken by the editor,
rem so the game can use Esc for its own menu. Uses the built copy in C:\Dev\JokerInThePack (ASCII-only path).
rem Extra options can be passed through, e.g.  PlayGame.bat -ResX=1920 -ResY=1080
if not exist "C:\Dev\JokerInThePack\Binaries\Win64\UnrealEditor-JokerInThePack.dll" goto nobuild
start "" "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" "C:\Dev\JokerInThePack\JokerInThePack.uproject" -game -windowed -ResX=1600 -ResY=900 %*
goto end
:nobuild
echo No built copy found in C:\Dev\JokerInThePack. Build it first.
pause
:end
