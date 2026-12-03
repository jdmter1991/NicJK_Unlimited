@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /O2 /arch:AVX2 /EHsc /W3 /Fo"%~dp0\" /Fe"%~dp0shadow_raster.exe" "%~dp0..\tools\shadow_raster.cpp"
