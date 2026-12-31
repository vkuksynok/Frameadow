@echo off
rem Builds the application, runs the tests and puts a ready-to-run copy into dist\.
rem "build.cmd quick" only builds. "build.cmd msix" also makes the package for the Microsoft Store.
setlocal
cd /d "%~dp0"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (
    echo Visual Studio with the C++ tools was not found.
    exit /b 1
)
set "PATH=%PATH%;%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cmake --preset release || exit /b 1
cmake --build --preset release || exit /b 1
if /i "%~1"=="quick" exit /b 0
ctest --test-dir build --output-on-failure --parallel 4 || exit /b 1
cmake --install build || exit /b 1
echo.
echo Done: %~dp0dist\Frameadow.exe
if /i not "%~1"=="msix" exit /b 0
cmake -P store\package\pack.cmake
