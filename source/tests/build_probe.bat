@echo off
setlocal
for %%I in ("%~dp0..\..") do set "ROOT=%%~fI"
set "QT=%ROOT%\..\_ThirdParty\Qt\6.8.3\msvc2022_64"
if not exist "%ROOT%\build\tests" mkdir "%ROOT%\build\tests"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cl /nologo /O2 /MD /LD /W4 /WX /EHsc /std:c++17 /Zc:__cplusplus /permissive- /utf-8 /I"%QT%\include" "%~dp0window_probe.cpp" /Fo"%ROOT%\build\tests\window_probe.obj" /Fe:"%ROOT%\build\tests\window_probe2.dll" /link "%QT%\lib\Qt6Core.lib" "%QT%\lib\Qt6Gui.lib" "%QT%\lib\Qt6Widgets.lib"
if errorlevel 1 exit /b 1
cl /nologo /O2 /MT /W4 /WX /EHsc /std:c++17 /utf-8 "%~dp0inject_probe.cpp" /Fo"%ROOT%\build\tests\inject_probe.obj" /Fe:"%ROOT%\build\tests\inject_probe.exe" /link version.lib user32.lib
exit /b %ERRORLEVEL%
