param([Parameter(Mandatory)][string]$Source,[Parameter(Mandatory)][string]$Destination,[Parameter(Mandatory)][string]$Reference)
$ErrorActionPreference='Stop'
$dir=[IO.Directory]::CreateDirectory($Destination).FullName
if($dir -eq $Source -or $dir -eq $Reference){throw 'Use a separate folder'}
$env:_CL_='/MP2'
$env:TEMP=$dir
$env:TMP=$dir
$sourceFile=[IO.File]::ReadAllText("$Source\code\client\snd_dma.cpp",[Text.Encoding]::Latin1)
$marker='samplepos = SNDDMA_GetDMAPos();'
if(!$sourceFile.Contains($marker)){throw 'Unknown SP audio driver'}
$qa=@'
// QA only. Advance the mix cursor with the same clock as the client.
// Repeated mixer updates in a single frame must have the same timestamp.
if (Cvar_VariableIntegerValue("fixedtime") > 0) {
 static int anchor=0,previous=-1;
 static long long milliseconds=0;
 if(previous<0) {
  anchor=SNDDMA_GetDMAPos()/dma.channels;
  Com_Printf("SPEED_MIX simulation clock %d Hz\n",dma.speed);
 }else if(cls.realtime>previous)milliseconds+=cls.realtime-previous;
 previous=cls.realtime;
 samplepos=(int)((anchor+milliseconds*dma.speed/1000)%fullsamples)*dma.channels;
} else samplepos=SNDDMA_GetDMAPos();
'@
[IO.File]::WriteAllText("$dir\speed_dma.cpp",$sourceFile.Replace($marker,$qa),[Text.Encoding]::Latin1)
& cmake -S $Source -B $dir -G 'Visual Studio 17 2022' -A x64 '-DCMAKE_POLICY_VERSION_MINIMUM=3.5' "-DCMAKE_PROJECT_INCLUDE=$PSScriptRoot\speed-audio.cmake" -DBuildMPEngine=OFF -DBuildMPRdVanilla=OFF -DBuildMPDed=OFF -DBuildMPGame=OFF -DBuildMPCGame=OFF -DBuildMPUI=OFF -DBuildMPRend2=OFF -DBuildSPEngine=ON -DBuildSPRdVanilla=OFF -DBuildSPGame=OFF -DCMAKE_SUPPRESS_REGENERATION=ON
if($LASTEXITCODE){throw 'SP configure failed'}
& cmake --build $dir --config Release --target openjk_sp.x86_64 -- /m:1 /nodeReuse:false
if($LASTEXITCODE){throw 'SP client build failed'}
foreach($f in 'SDL2.dll','rdsp-vanilla_x86_64.dll'){
 if(!(Test-Path "$dir\Release\$f")){[IO.File]::Copy("$Reference\$f","$dir\Release\$f")}
}
Get-FileHash "$dir\Release\openjk_sp.x86_64.exe"
