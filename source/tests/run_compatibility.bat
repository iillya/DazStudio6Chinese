@echo off
setlocal
for %%I in ("%~dp0..\..") do set "ROOT=%%~fI"
if not exist "%ROOT%\build\tests" mkdir "%ROOT%\build\tests"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cl /nologo /O2 /MT /W4 /WX /EHsc /std:c++17 /utf-8 "%~dp0compatibility.cpp" /Fo"%ROOT%\build\tests\compatibility.obj" /Fe:"%ROOT%\build\tests\compatibility.exe" /link /SUBSYSTEM:CONSOLE version.lib user32.lib
if errorlevel 1 exit /b 1
"%ROOT%\build\tests\compatibility.exe" "%ROOT%\build\out\DazStudio6ChineseHook.dll" "%ROOT%\..\_ThirdParty\Qt\6.8.3\msvc2022_64\bin"
if errorlevel 1 exit /b 1
"%ROOT%\build\tests\compatibility.exe" "%ROOT%\build\out\DazStudio6ChineseHook.dll" "C:\Program Files\DAZ 3D\DAZStudio6"
exit /b %ERRORLEVEL%
