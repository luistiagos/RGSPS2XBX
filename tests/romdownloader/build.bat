@echo off
rem Builds harness.exe: the real pcsx2\RomDownloader.cpp + stubs, linked to the "Release AVX2" common.lib and fmt.lib
rem produced by the normal UWP build (run-xbsx2.ps1). Output goes to %1 (default: tests\romdownloader\out). (AI-assisted)
setlocal
set ROOT=%~dp0..\..
set OUT=%~1
if "%OUT%"=="" set OUT=%~dp0out
if not exist "%OUT%" mkdir "%OUT%"
rem Uses cl from PATH; otherwise vcvars64.bat from VCVARS, from vswhere, or from a default Build Tools install.
where cl >nul 2>&1 && goto :build
set VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe
if not defined VCVARS if exist "%VSWHERE%" for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set VCVARS=%%i\VC\Auxiliary\Build\vcvars64.bat
if not defined VCVARS set VCVARS=%ProgramFiles(x86)%\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat
call "%VCVARS%" >nul || exit /b 1
:build
cl /nologo /std:c++20 /EHsc /MD /O2 /arch:AVX2 /utf-8 /W3 ^
  /D__WIN32__ /DWIN32 /D_WINDOWS /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /DUNICODE /D_UNICODE ^
  /DNDEBUG /D_M_X86 /D__SSE4_1__ /D_HAS_EXCEPTIONS=0 /DWINVER=0x0A00 /D_WIN32_WINNT=0x0A00 ^
  /I"%~dp0stubs" /I"%ROOT%" /I"%ROOT%\3rdparty\fmt\include" /I"%ROOT%\3rdparty\fast_float\include" ^
  /Fo"%OUT%\\" /Fe"%OUT%\harness.exe" ^
  "%~dp0harness.cpp" "%ROOT%\pcsx2\RomDownloader.cpp" ^
  /link "%ROOT%\build\lib-x64-Release AVX2\common.lib" "%ROOT%\build\3rdparty\lib-x64-Release AVX2\fmt.lib" ^
  /LTCG winhttp.lib windowsapp.lib pathcch.lib user32.lib shell32.lib ole32.lib advapi32.lib
exit /b %ERRORLEVEL%
