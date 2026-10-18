@echo off
rem 配布用にパッケージする (Windows 64bit)。使い方: PackageGame.bat [Development|Shipping]
rem 出力: %~dp0..\Package\Windows\JokerInThePack.exe (プロジェクトは C:\Dev にコピーしたものを使う想定。必要なら、パスを書き換える)
set CONFIG=%1
if "%CONFIG%"=="" set CONFIG=Development
set UE=C:\Program Files\Epic Games\UE_5.8
set PROJ=C:\Dev\JokerInThePack\JokerInThePack.uproject
"%UE%\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun -project="%PROJ%" -noP4 -platform=Win64 -clientconfig=%CONFIG% -build -cook -stage -pak -archive -archivedirectory=C:\Dev\Package -utf8output -nocompileeditor
