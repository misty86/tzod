@echo off
rem Release build of tank.exe with the Visual Studio C++ tools (x86, Ninja), in Windows or GitHub Actions:
rem   game\make\build.cmd [build dir, default build] [version]   ->  game\<build dir>\bin\tank.exe
rem Without a version the game is a "dev" build: it does not look for updates (src/tank/Updater.cpp).
setlocal
set "BUILD=%~1"
if "%BUILD%"=="" set "BUILD=build"
set "VERSION=%~2"
set "GAME=%~dp0.."
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (
	echo Visual Studio with the C++ tools is not found
	exit /b 1
)
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=x86 -host_arch=x64 -no_logo || exit /b 1
cmake -S "%GAME%" -B "%GAME%\%BUILD%" -G Ninja -DCMAKE_BUILD_TYPE=Release "-DTZOD_VERSION=%VERSION%" || exit /b 1
cmake --build "%GAME%\%BUILD%" || exit /b 1
