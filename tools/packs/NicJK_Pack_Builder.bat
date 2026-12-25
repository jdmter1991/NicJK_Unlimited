@echo off
rem Makes the packages for Revenge of the Sith and The Old Republic from your own copies of these games. README.txt says more.
setlocal
title NicJK Pack Builder
cd /d "%~dp0"
set "PY="
py -3 -c "import sys; sys.exit(sys.version_info < (3, 9))" >nul 2>nul && set "PY=py -3"
if not defined PY python -c "import sys; sys.exit(sys.version_info < (3, 9))" >nul 2>nul && set "PY=python"
if not defined PY (
    echo Python 3.9 or newer is needed. It is free: https://www.python.org/downloads/
    echo In its installer tick "Add python.exe to PATH", then start this file again.
    goto end
)
%PY% -c "import numpy, PIL" >nul 2>nul && goto build
echo Two free parts of Python are missing: numpy and Pillow.
choice /m "Install them now with pip, for your user account only"
if errorlevel 2 goto end
%PY% -m pip install --user numpy pillow
if errorlevel 1 goto end
:build
%PY% nicjk_packs.py %*
:end
echo.
pause
