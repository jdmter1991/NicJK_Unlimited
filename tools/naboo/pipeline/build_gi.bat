@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /O2 /fp:fast /arch:AVX2 /EHsc /W3 /Fo"%~dp0\" /Fe"%~dp0bake_vertex_gi.exe" "%~dp0..\tools\bake_vertex_gi.cpp"
