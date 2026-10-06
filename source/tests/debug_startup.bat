@echo off
setlocal
for %%I in ("%~dp0..\..") do set "ROOT=%%~fI"
call "%~dp0..\build.bat" --probe
if errorlevel 1 exit /b 1
if not exist "%ROOT%\build\tests" mkdir "%ROOT%\build\tests"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cl /nologo /O2 /MT /W4 /WX /EHsc /std:c++17 "%~dp0debug_startup.cpp" /Fo"%ROOT%\build\tests\debug_startup.obj" /Fe:"%ROOT%\build\tests\debug_startup.exe" /link dbghelp.lib
if errorlevel 1 exit /b 1
"%ROOT%\build\tests\debug_startup.exe" "%ROOT%\build\diagnostic\DazStudio6ChineseLauncher.exe"
