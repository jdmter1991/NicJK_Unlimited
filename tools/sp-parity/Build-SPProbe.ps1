[CmdletBinding()]
param(
 [Parameter(Mandatory)][string]$Source,
 [Parameter(Mandatory)][string]$OpenJK,
 [Parameter(Mandatory)][string]$Destination
)
# The output is a separate JA SP client for the route runner. Never replace
# a live jagame DLL or alter the original cg_players.cpp.
$ErrorActionPreference='Stop'
$Source=(Resolve-Path -LiteralPath $Source).Path
$OpenJK=(Resolve-Path -LiteralPath $OpenJK).Path
if(Test-Path -LiteralPath $Destination){throw 'Use a new empty destination path.'}
$dir=[IO.Directory]::CreateDirectory($Destination).FullName
$probe=Join-Path $dir 'build'
$bin=Join-Path $dir 'reference'
$previousFlag=$env:_CL_
try{
 $env:_CL_='/MP2'
 & node "$PSScriptRoot\sp-probe.cjs" $Source $probe
 if($LASTEXITCODE){throw 'SP source does not have the expected actor sampling point.'}
 & cmake -S $Source -B $probe -G 'Visual Studio 17 2022' -A x64 '-DCMAKE_POLICY_VERSION_MINIMUM=3.5' "-DCMAKE_PROJECT_INCLUDE=$PSScriptRoot\sp-probe.cmake" -DBuildMPEngine=OFF -DBuildMPRdVanilla=OFF -DBuildMPDed=OFF -DBuildMPGame=OFF -DBuildMPCGame=OFF -DBuildMPUI=OFF -DBuildMPRend2=OFF -DBuildSPEngine=OFF -DBuildSPRdVanilla=OFF -DBuildSPGame=ON -DCMAKE_SUPPRESS_REGENERATION=ON
 if($LASTEXITCODE){throw 'SP configure failed'}
 & cmake --build $probe --config Release --target jagamex86_64 -- /m:1 /nodeReuse:false /p:BuildProjectReferences=false
 if($LASTEXITCODE){throw 'SP module build failed'}
 [void][IO.Directory]::CreateDirectory("$bin\OpenJK")
 foreach($file in 'openjk_sp.x86_64.exe','SDL2.dll','rdsp-vanilla_x86_64.dll'){
  [IO.File]::Copy("$OpenJK\$file","$bin\$file",$false)
 }
 [IO.File]::Copy("$probe\Release\jagamex86_64.dll","$bin\OpenJK\jagamex86_64.dll",$false)
 "Use -OpenJK ""$bin"" with Run-CutsceneCheck.ps1"
}finally{
 $env:_CL_=$previousFlag
}
