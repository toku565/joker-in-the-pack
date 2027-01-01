@echo off
rem 配布用にパッケージする (Windows 64bit)。使い方: PackageGame.bat [Development|Shipping]
rem 出力: C:\Dev\Package\Shipping\Windows\JokerInThePack.exe
setlocal
set "CONFIG=Shipping"
set "STAGEFLAGS=-nodebuginfo"
if /I "%~1"=="Development" (
    set "CONFIG=Development"
    set "STAGEFLAGS="
) else if not "%~1"=="" if /I not "%~1"=="Shipping" exit /b 2
set "ARCHIVE=C:\Dev\Package\%CONFIG%"
if exist "%ARCHIVE%" (
    echo Output already exists. Move it before packaging: "%ARCHIVE%" 1>&2
    exit /b 1
)
mkdir "%ARCHIVE%" || exit /b 1
set UE=C:\Program Files\Epic Games\UE_5.8
set "PROJ=%~dp0JokerInThePack.uproject"
"%UE%\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun -project="%PROJ%" -noP4 -platform=Win64 -clientconfig=%CONFIG% %STAGEFLAGS% -build -cook -stage -pak -archive -archivedirectory="%ARCHIVE%" -utf8output -nocompileeditor
