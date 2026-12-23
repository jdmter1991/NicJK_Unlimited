@echo off
rem Builds rots_replay.exe, duel.exe and bots.exe with Visual Studio 2022, without CMake and without the engine.
rem     build.bat FOLDER [asan]
setlocal
if "%~1"=="" (echo build.bat FOLDER [asan] & exit /b 2)
if not defined VCINSTALLDIR (
	for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath`) do call "%%i\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
)
set ROOT=%~dp0..\..
set OPTIONS=/nologo /W4 /wd4100 /O2 /D_GAME /D_CRT_SECURE_NO_WARNINGS /MP2
if /i "%~2"=="asan" set OPTIONS=%OPTIONS% /fsanitize=address /Zi
if not exist "%~1\obj\qcommon" mkdir "%~1\obj\qcommon"
rem the headers of the game want the file that the build of the engine makes; nothing of it is used here
type nul > "%~1\obj\qcommon\q_version.h"
set RULES="%ROOT%\codemp\game\bg_rots.c" "%ROOT%\codemp\game\bg_rots_script.c" "%ROOT%\codemp\game\bg_rots_force.c" "%ROOT%\codemp\game\bg_rots_rules.c" "%ROOT%\codemp\qcommon\q_shared.c" "%ROOT%\shared\qcommon\q_color.c" "%ROOT%\shared\qcommon\q_math.c" "%ROOT%\shared\qcommon\q_string.c"
for %%p in (rots_replay duel bots) do (
	cl %OPTIONS% /I "%ROOT%\codemp" /I "%ROOT%\shared" /I "%ROOT%\lib\cJSON\include" /I "%~1\obj" /Fo"%~1/obj/" /Fd"%~1/obj/" /Fe"%~1/%%p.exe" "%~dp0%%p.c" %RULES% || exit /b 1
)
