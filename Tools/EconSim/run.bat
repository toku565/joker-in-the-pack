@echo off
setlocal
pushd "%~dp0" || exit /b 1
if not exist build mkdir build
set "TEMP=%CD%\build"
set "TMP=%TEMP%"
set "VSCMD_SKIP_SENDTELEMETRY=1"
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
set "VC="
for %%F in (Community Professional Enterprise BuildTools) do if exist "%ProgramFiles%\Microsoft Visual Studio\2022\%%F\VC\Auxiliary\Build\vcvars64.bat" set "VC=%ProgramFiles%\Microsoft Visual Studio\2022\%%F\VC\Auxiliary\Build\vcvars64.bat"
if not defined VC exit /b 1
call "%VC%" || exit /b 1
set "CORE=..\..\Source\JokerInThePack\Core"
cl /nologo /std:c++20 /EHsc /utf-8 /O2 /W4 /WX /I"%CORE%" /Fo:build\ /Fe:build\econ.exe main.cpp "%CORE%\JIPSkills.cpp" "%CORE%\JIPRules.cpp" "%CORE%\JIPMachines.cpp" "%CORE%\JIPPileModel.cpp" || exit /b 1
build\econ.exe %*
set "rc=%errorlevel%"
popd
exit /b %rc%
