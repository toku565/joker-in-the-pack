@echo off
setlocal
pushd "%~dp0" || exit /b 1
call :run %*
set "RESULT=%errorlevel%"
popd
exit /b %RESULT%

:run
if not exist build mkdir build
cd build || exit /b 1
set "TEMP=%CD%"
set "TMP=%CD%"
set "VCENV="
for /d %%V in ("%ProgramFiles%\Microsoft Visual Studio\*") do for /d %%E in ("%%V\*") do if exist "%%E\VC\Auxiliary\Build\vcvars64.bat" set "VCENV=%%E\VC\Auxiliary\Build\vcvars64.bat"
if not defined VCENV (
    echo vcvars64.bat not found. 1>&2
    exit /b 1
)
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
call "%VCENV%" >nul || exit /b 1
set "FLAGS=/O2"
set "MODE="
:args
if /i "%~1"=="--asan" (
    set "FLAGS=/O2 /fsanitize=address /Zi"
    shift
    goto args
)
if /i "%~1"=="--checked" (
    set "FLAGS=/Od /RTC1 /MDd"
    shift
    goto args
)
if /i "%~1"=="--long" (
    set "MODE=--long"
    shift
    goto args
)
if /i "%~1"=="--transport" (
    set "MODE=--transport"
    shift
    goto args
)
if not "%~1"=="" (
    echo Usage: run_core_tests.bat [--long ^| --transport] [--asan ^| --checked] 1>&2
    exit /b 2
)
set "CORE=..\..\Source\JokerInThePack\Core"
cl /nologo /std:c++20 /utf-8 /EHsc /W4 /WX %FLAGS% /I"%CORE%" ..\core_tests.cpp "%CORE%\*.cpp" /Fe:core_tests.exe || exit /b 1
cl /nologo /std:c++20 /utf-8 /EHsc /W4 /WX %FLAGS% ..\steam_queue_tests.cpp /Fe:steam_queue_tests.exe || exit /b 1
.\steam_queue_tests.exe || exit /b 1
.\core_tests.exe %MODE%
exit /b %errorlevel%
