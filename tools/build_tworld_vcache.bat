@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /O2 /EHsc /std:c++17 /Fo"%~dp0\" /Fe"%~dp0tworld_vcache.exe" "%~dp0tworld_vcache.cpp"
