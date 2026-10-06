@echo off
setlocal
set "ROOT=%~dp0.."
if /I "%~1"=="--package-only" goto support
call "%~dp0build.bat" --runtime-only
if errorlevel 1 exit /b 1
:support
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
if not exist "%ROOT%\build\inno" mkdir "%ROOT%\build\inno"
cl /nologo /O2 /W4 /WX /MT /LD /EHsc /std:c++17 /utf-8 /external:env:INCLUDE /external:W0 ^
 "%~dp0inno\support.cpp" /Fo"%ROOT%\build\inno\support.obj" /Fe:"%ROOT%\build\inno\support.dll" ^
 /link /IMPLIB:"%ROOT%\build\inno\support.lib" version.lib advapi32.lib shell32.lib shlwapi.lib
if errorlevel 1 exit /b 1
set "PYTHON_EXE="
if defined DAZ_PYTHON if exist "%DAZ_PYTHON%" set "PYTHON_EXE=%DAZ_PYTHON%"
if not defined PYTHON_EXE (
    python -c "import sys" >nul 2>&1
    if not errorlevel 1 set "PYTHON_EXE=python"
)
if not defined PYTHON_EXE (
    for /f "delims=" %%P in ('py -3 -c "import sys; print(sys.executable)" 2^>nul') do set "PYTHON_EXE=%%P"
)
if not defined PYTHON_EXE if exist "%USERPROFILE%\.cache\codex-runtimes\codex-primary-runtime\dependencies\python\python.exe" (
    set "PYTHON_EXE=%USERPROFILE%\.cache\codex-runtimes\codex-primary-runtime\dependencies\python\python.exe"
)
if not defined PYTHON_EXE (
    echo Python 3 is required to build the installer. Set DAZ_PYTHON to python.exe. 1>&2
    exit /b 1
)
"%PYTHON_EXE%" "%~dp0inno\package.py"
exit /b %errorlevel%
