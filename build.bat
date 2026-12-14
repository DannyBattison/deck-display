@echo off
rem Build DeckDisplay with the Visual Studio C++ compiler (MSVC).
rem
rem   build.bat           build build\DeckDisplay.exe
rem   build.bat test      build and run the unit tests (build\tests.exe)
rem   build.bat clean     delete the build folder
rem
rem Optional environment variable BUILD_NUMBER is appended to the version (VERSION file + build number).
setlocal EnableDelayedExpansion
cd /d "%~dp0"

if /i "%~1"=="clean" ( rmdir /s /q build 2>nul & echo cleaned & exit /b 0 )

where cl >nul 2>nul
if errorlevel 1 (
  set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
  if not exist "!VSWHERE!" ( echo Could not find Visual Studio. Install the "Desktop development with C++" workload. & exit /b 1 )
  for /f "usebackq delims=" %%i in (`""!VSWHERE!" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath"`) do set "VSDIR=%%i"
  if not defined VSDIR ( echo Visual Studio C++ tools not found. & exit /b 1 )
  call "!VSDIR!\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
)

set /p BASEVER=<VERSION
if defined BUILD_NUMBER ( set "VER=%BASEVER%.%BUILD_NUMBER%" ) else ( set "VER=%BASEVER%.0-dev" )
if not exist build mkdir build

if /i "%~1"=="test" goto :tests

echo Building DeckDisplay %VER% ...
cl /nologo /O1 /MT /GS- /W3 /DDD_VERSION=\"%VER%\" /Fobuild\ /Fe:build\DeckDisplay.exe ^
   src\deckdisplay.c src\display.c src\setup.c src\hash.c src\logic.c src\windows_layout.c ^
   /link /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF ^
   user32.lib shell32.lib iphlpapi.lib advapi32.lib ws2_32.lib winhttp.lib bcrypt.lib wintrust.lib crypt32.lib setupapi.lib newdev.lib ole32.lib dwmapi.lib
if errorlevel 1 exit /b 1
echo Built build\DeckDisplay.exe
exit /b 0

:tests
echo Building tests ...
cl /nologo /Od /Zi /MT /W4 /Fobuild\ /Fe:build\tests.exe /Fdbuild\tests.pdb ^
   tests\test_logic.c src\logic.c src\hash.c ^
   /link /DEBUG bcrypt.lib
if errorlevel 1 exit /b 1
build\tests.exe
exit /b %errorlevel%
