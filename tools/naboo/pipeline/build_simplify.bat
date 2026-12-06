@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /O2 /EHsc /W3 /Fo"%~dp0\" /Fe"%~dp0simplify_lod.exe" "%~dp0..\tools\simplify_lod.cpp"
