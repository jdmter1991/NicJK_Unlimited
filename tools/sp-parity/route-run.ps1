param(
 [Parameter(Mandatory)][string]$Base,[Parameter(Mandatory)][string]$OpenJK,
 [Parameter(Mandatory)][string]$NicJK,[Parameter(Mandatory)][string]$Bench,
 [Parameter(Mandatory)][ValidatePattern('^[a-z0-9_-]+$')][string]$Tag,
 [ValidateSet('sp','nic','both')][string]$Engine='both',
 [ValidateRange(0,2)][int]$Skill=1,[switch]$TraceEscort,
 [ValidateRange(1,6)][int]$Speed=4,[string]$Maps='all',
 [ValidateSet('entry','route','survey','conveyors','dark','door','audit','opening','speedrun')][string]$Mode='route',[string]$Data=$PSScriptRoot,[string]$Probe='',
 [string]$RunRoot=$PSScriptRoot,[string]$SteamBin='',[switch]$Resume,[switch]$UseModelConfig,[switch]$TeleportTriggers,[switch]$FollowTransitions,
 [switch]$ReuseArchives)
$ErrorActionPreference='Stop'
if($FollowTransitions -and (!$TeleportTriggers -or $Mode -ne 'speedrun' -or $Resume)){throw 'Use a fresh speedrun with TeleportTriggers.'}
$originalChain=$env:NICJK_QA_CHAIN
if($Mode -in 'dark','door' -and ($Maps -cne 'kor1' -or $Speed -ne 1)){throw 'Use -Maps kor1 -Speed 1 for the Korriban route'}
$Data=(Resolve-Path -LiteralPath $Data).Path
$Base=(Resolve-Path -LiteralPath $Base).Path
$OpenJK=(Resolve-Path -LiteralPath $OpenJK).Path
$NicJK=(Resolve-Path -LiteralPath $NicJK).Path
$run=Join-Path $RunRoot $Tag
if((Test-Path -LiteralPath $run) -and !$Resume){throw "Use a fresh tag for each run"}
if($Resume -and !(Test-Path -LiteralPath "$run\route-plan.json")){throw 'No run to resume'}
if(!(Test-Path -LiteralPath "$Data\route-plan.json")){throw 'Generate the route plan first'}
if(!(Test-Path -LiteralPath "$Base\base\zz_swtor_nicsithsidious_vanilla.pk3")){throw 'Missing the player model'}
$dirs=if($Engine -eq 'both'){@('sp','nic')}else{@($Engine)}
$mark="nicjk-debug: visible route test $Tag $PID"
$lock=$Bench
$deadline=(Get-Date).AddSeconds(2400)
$reserved=$false
while((Get-Date) -lt $deadline) {
 if(!(Get-Process nicjk*,jamp*,openjk_sp* -ErrorAction SilentlyContinue)){
  try{
   $f=[IO.File]::Open($lock,[IO.FileMode]::OpenOrCreate,[IO.FileAccess]::ReadWrite,[IO.FileShare]::None)
   try{if($f.Length -eq 0){
     $b=[Text.Encoding]::ASCII.GetBytes($mark+[Environment]::NewLine)
     $f.Write($b,0,$b.Length)
     $reserved=$true
   }}finally{$f.Dispose()}
  }catch [IO.IOException]{}
 }
 if($reserved){break}
 Start-Sleep -Milliseconds 500
}
if(!$reserved){throw 'Bench busy'}
$client=$null
$failedClients=@()
$failedCrane=@()
$failedEndings=@()
try{
 if($SteamBin){$env:PATH="$SteamBin;$env:PATH"}
 [void][IO.Directory]::CreateDirectory($run)
 if(!$Resume){Copy-Item -LiteralPath "$Data\route-plan.json" -Destination $run}
 if($Mode -eq 'speedrun' -and !$Resume){Copy-Item -LiteralPath "$Data\inputs.json" -Destination $run}
 if($TeleportTriggers){
  if($Mode -ne 'speedrun'){throw 'TeleportTriggers requires speedrun mode'}
  if(!$Resume){Copy-Item -LiteralPath "$Data\trigger-plan.json" -Destination $run}
 }elseif($Mode -eq 'speedrun' -and (Test-Path "$run\trigger-plan.json")){throw 'Use the original trigger mode to resume.'}
 function Copy-RouteModule([string]$src,[string]$dst){
  if(!(Test-Path -LiteralPath $dst)){[IO.File]::Copy($src,$dst,$false)}
  elseif((Get-FileHash -LiteralPath $src).Hash -ne (Get-FileHash -LiteralPath $dst).Hash){throw "Build changed during a run. Use a fresh tag."}
 }
 foreach($side in $dirs){
  $homeDir=[IO.Directory]::CreateDirectory("$run\$side").FullName
  $sp=$side -eq 'sp'
  $mod=if($sp){'base'}else{'nicjk'}
  $game=[IO.Directory]::CreateDirectory("$homeDir\$mod").FullName
  # Stage the exact hilt in each isolated search path. Do not mount the
  # rest of the Prequels folder in a stock animation comparison.
  if(!$SteamBin){throw 'Set SteamBin to the Steam GameData folder for the Sidious hilt.'}
  $saberFile='zzzsaber_sidious_hd.pk3'
  $hilt=Join-Path $SteamBin "base\ja_Prequels\$saberFile"
  $continuing=$Resume -and ($Mode -ne 'speedrun' -or (Test-Path -LiteralPath "$homeDir\attempts.jsonl"))
  if($ReuseArchives){
   # Borrow only test archives, under the exclusive bench reservation.
   # Keep configs and game outputs private. Validate each borrowed archive
   # against the installation below, just like a fresh copy.
   $pool=[IO.Directory]::CreateDirectory((Join-Path $RunRoot '.archive-cache')).FullName
   $archives=@($saberFile)
   if(!$sp){
    $archives+='japro-assets.pk3'
    if($UseModelConfig){$archives+='zz_md_humanoids.pk3'}
    else{$archives+='zzzz_qa_stock_humanoid.pk3'}
   }
   foreach($archive in $archives){
    if((Test-Path -LiteralPath "$pool\$archive" -PathType Leaf) -and !(Test-Path -LiteralPath "$game\$archive")){
     [IO.File]::Move("$pool\$archive","$game\$archive")
    }
   }
  }
  if($continuing -and !(Test-Path -LiteralPath "$game\$saberFile")){throw 'Use a fresh tag for the Sidious hilt profile.'}
  Copy-RouteModule $hilt "$game\$saberFile"
  if((Get-FileHash -LiteralPath $hilt).Hash -ne (Get-FileHash -LiteralPath "$game\$saberFile").Hash){throw 'Hilt archive verification failed.'}
  $launch=@('+set','fs_basepath',('"{0}"' -f $Base),'+set','fs_homepath',('"{0}"' -f $homeDir),'+set','logfile','2','+set','developer','1','+set','con_notifytime','-1','+set','snd_mute_losefocus','0','+set','r_fullscreen','0','+set','r_mode','-1','+set','r_customwidth','1280','+set','r_customheight','720','+set','r_ext_multisample','0','+set','r_fbo','1','+set','com_introPlayed','1','+set','com_maxfps','60','+set','cg_subtitles','1','+set','g_ICARUSDebug','5','+set','model','nicsithsidious_vanilla/default')
  if($sp){
   # A windowed reference session must leave the desktop gamma ramp alone.
   $launch+=@('+set','r_ignorehwgamma','1')
   $bin=[IO.Directory]::CreateDirectory("$homeDir\sp-bin").FullName
   foreach($file in 'openjk_sp.x86_64.exe','SDL2.dll','rdsp-vanilla_x86_64.dll'){Copy-RouteModule "$OpenJK\$file" "$bin\$file"}
   if($Mode -eq 'speedrun'){Copy-RouteModule "$Probe\sp\jagamex86_64.dll" "$game\jagamex86_64.dll"}
   else{Copy-RouteModule "$OpenJK\OpenJK\jagamex86_64.dll" "$game\jagamex86_64.dll"}
   $exe="$bin\openjk_sp.x86_64.exe"
   $launch+=@('+set','cl_renderer','rdsp-vanilla','+set','sex','m','+set','g_char_model','nicsithsidious_vanilla','+set','g_char_skin_head','model_default','+set','g_char_skin_torso','model_default','+set','g_char_skin_legs','model_default')
  }else{
   $bin=$Base;$exe="$NicJK\nicjk.x86_64.exe"
   if($TeleportTriggers){
    $exe="$Probe\nic\nicjk.x86_64.exe"
    # sv_crashStacks opens a relative path. The asset root may be read-only.
    # Keep any stack in this isolated attempt, alongside the process log.
    $bin=$homeDir
    foreach($part in 'rd-vulkant_x86_64.dll','OpenALSoft.x86_64.dll'){Copy-RouteModule "$NicJK\$part" "$Probe\nic\$part"}
   }
   if(!$SteamBin){throw 'Set SteamBin to GameData to stage the NicJK shader pack.'}
   $assetHashes=@{}
   & "$PSScriptRoot\Set-NicJKTestAssets.ps1" -GameData $SteamBin -Game $game -UseModelConfig:$UseModelConfig -Resume:$continuing -Hashes $assetHashes
   foreach($file in 'cgamex86_64.dll','jampgamex86_64.dll','uix86_64.dll'){
    if($Mode -eq 'speedrun' -and ($file -eq 'jampgamex86_64.dll' -or ($TeleportTriggers -and $file -eq 'cgamex86_64.dll'))){Copy-RouteModule "$Probe\nic\$file" "$game\$file"}
    else{Copy-RouteModule "$NicJK\$file" "$game\$file"}
   }
   $launch+=@('+set','fs_game','nicjk','+set','cl_renderer','rd-vulkant','+set','headmodel','nicsithsidious_vanilla/default','+set','sex','male','+set','g_npcspskill',([string]$Skill),'+set','g_gametype','5','+set','sv_pure','0','+set','sv_maxclients','8','+set','cg_debugAnim','-2')
   # Keep below the engine's 32-command startup limit. The local
   # server settings are applied in route.cfg before devmap.
  }
  # Keep a portable fingerprint of each replay. The reference keeps its
  # stock animation files even for a configured NicJK comparison.
  $playerArchive=Join-Path $Base 'base\zz_swtor_nicsithsidious_vanilla.pk3'
  $playerHash=(Get-FileHash -Algorithm SHA256 -LiteralPath $playerArchive).Hash
  if($env:NICJK_QA_MODEL_SHA256 -and $env:NICJK_QA_MODEL_SHA256 -ne $playerHash){
   throw 'The test player archive does not match the requested model build.'
  }
  $anim=if(!$sp -and $UseModelConfig){'configured'}else{'stock'}
  $assets=[ordered]@{
   model='nicsithsidious_vanilla/default';sex='male';saber='saber_sidious_hd';second='none'
   playerSha256=$playerHash;hiltSha256=(Get-FileHash -LiteralPath "$game\$saberFile").Hash
   animations=$anim
  }
  if($anim -eq 'configured'){
   $assets.configSha256=$assetHashes['per-model-anims-config.cfg']
   $assets.humanoidSha256=$assetHashes['zz_md_humanoids.pk3']
  }
  $profilePath=Join-Path $homeDir 'profile.json'
  $profileText=ConvertTo-Json -InputObject $assets -Compress
  if(Test-Path -LiteralPath $profilePath){
   if([IO.File]::ReadAllText($profilePath).Trim() -ne $profileText){throw 'Replay assets changed. Use a fresh tag.'}
  }elseif(!$continuing){[IO.File]::WriteAllText($profilePath,$profileText)}
  $launch+=@('+exec','route.cfg')
  $driver='route-drive.cjs'
  if($Mode -eq 'speedrun'){
   if(!$Probe -or (Test-Path -LiteralPath "$game\zzzzzz_camera_qa.pk3")){throw 'Use the speed probes and a clean home'}
   $driver='speed-drive.cjs'
   $env:NICJK_QA_CHAIN=if($FollowTransitions){'1'}else{''}
   $env:NICJK_QA_SKILL=[string]$Skill
   $env:NICJK_QA_ESCORT=if($TraceEscort){'1'}else{'0'}
   $env:NICJK_QA_INPUT=(Resolve-Path "$Probe\$side").Path
  }
  if($Mode -in 'audit','opening'){
   if($Speed -ne 1){throw 'Use speed 1 for camera measurements.'}
   $driver='camera-drive.cjs'
   if($Mode -eq 'audit'){Copy-RouteModule "$Data\zzzzzz_camera_qa.pk3" "$game\zzzzzz_camera_qa.pk3"}
   elseif(Test-Path -LiteralPath "$game\zzzzzz_camera_qa.pk3"){throw 'Native entry needs a clean profile.'}
   if(!$Resume -and !(Test-Path -LiteralPath "$run\starts.json")){Copy-Item -LiteralPath "$Data\starts.json" -Destination $run}
  }
  $startIndex=0
  do{
   if(Test-Path -LiteralPath "$run\STOP"){break}
   $opts=@("$PSScriptRoot\$driver",$run,$side,$game,$Speed,$Mode,$Maps)
   $startIndex=[int](& node @opts 'prepare')
   if($LASTEXITCODE){throw "Invalid route"}
   if($startIndex -lt 0){break}
   $oldSound=$env:SDL_AUDIODRIVER
   try {
    if($Mode -eq 'speedrun' -and $sp -and $Speed -gt 1 -and (Test-Path "$OpenJK\..\speed_dma.cpp")){$env:SDL_AUDIODRIVER='dummy'}
    $client=Start-Process -FilePath $exe -ArgumentList $launch -WorkingDirectory $bin -WindowStyle Normal -PassThru
   }finally{$env:SDL_AUDIODRIVER=$oldSound}
   "$side client $($client.Id), checkpoint $startIndex"
   & node @opts $client.Id
   $status=$LASTEXITCODE
   $forced=$false
   if(!$client.WaitForExit(30000)){
    $forced=$true
    try{$client.Kill()}catch [System.InvalidOperationException]{if(!$client.HasExited){throw}}
    if(!$client.WaitForExit(10000)){throw 'The previous test client did not exit.'}
   }
   if($Mode -eq 'speedrun'){
    "$side client exit code $($client.ExitCode)"|Add-Content -LiteralPath "$homeDir\process.log"
    [ordered]@{side=$side;checkpoint=$startIndex;pid=$client.Id;exitCode=$client.ExitCode;forced=$forced}|
     ConvertTo-Json -Compress|Add-Content -LiteralPath "$homeDir\clients.jsonl" -Encoding utf8
   }
   $client=$null
   if($status -ne 0 -and $status -ne 2){throw "Controller stopped with status $status"}
   if($Mode -eq 'speedrun' -and (Test-Path -LiteralPath "$run\STOP")){
    & node -e "require(process.argv[1]).archiveStopped(process.argv[2],process.argv[3])" "$PSScriptRoot\replay-actors.cjs" $homeDir "$game\qconsole.log"
    if($LASTEXITCODE){throw 'Could not archive completed maps after STOP'}
   }
  }while($status -eq 2)
  if($Mode -eq 'speedrun'){
   & node "$PSScriptRoot\check-client-exits.cjs" $homeDir
   if($LASTEXITCODE){$failedClients+=$side}
   # A clean exit can still hide a skipped duel or a missing credit roll.
   if($FollowTransitions -and $Maps -eq 'academy6,taspir1,taspir2,kor1,kor2'){
    & node "$PSScriptRoot\check-endings.cjs" "$homeDir\ending.csv" $run $side
    if($LASTEXITCODE){$failedEndings+=$side}
   }
   if($TeleportTriggers -and ($Maps -eq 'all' -or 't3_stamp' -in ($Maps -split ','))){
    & node "$PSScriptRoot\check-crane.cjs" $run $side --if-planned
    if($LASTEXITCODE){$failedCrane+=$side}
   }
  }
  if($ReuseArchives){
   foreach($archive in $archives){
    if(!(Test-Path -LiteralPath "$pool\$archive") -and (Test-Path -LiteralPath "$game\$archive" -PathType Leaf)){
     [IO.File]::Move("$game\$archive","$pool\$archive")
    }
   }
  }
  if(Test-Path -LiteralPath "$run\STOP"){break}
 }
 if($failedClients.Count){throw "Unexpected client termination. See process and attempt logs for $($failedClients -join ', ')"}
 if($failedEndings.Count){throw "Campaign ending incomplete for $($failedEndings -join ', '). Check the last duel, final camera sequence and credits."}
 if($failedCrane.Count){throw "Tanaab crane ending incomplete for $($failedCrane -join ', '). Check the conveyor contact, signal and return to mission selection."}
}finally{
 try{
  $env:NICJK_QA_CHAIN=$originalChain
  if($client -and !$client.HasExited){
   try{$client.Kill()}catch [System.InvalidOperationException]{if(!$client.HasExited){throw}}
   [void]$client.WaitForExit(10000)
  }
 }finally{
  # Another test session can append a reservation. Preserve its bytes.
  for($attempt=0;$attempt -lt 12;$attempt++){
   try{
    $stream=[IO.File]::Open($lock,[IO.FileMode]::Open,[IO.FileAccess]::ReadWrite,[IO.FileShare]::None)
    try{
     $buf=[byte[]]::new($stream.Length)
     if($stream.Read($buf,0,$buf.Length) -ne $buf.Length){throw 'Incomplete bench file read'}
     $content=[Text.Encoding]::Latin1.GetString($buf)
     $next=[regex]::Replace($content,'(?m)^'+[regex]::Escape($mark)+'\r?\n','')
     if($next -cne $content){
      $keep=[Text.Encoding]::Latin1.GetBytes($next)
      $stream.Position=0
      $stream.Write($keep,0,$keep.Length)
      $stream.SetLength($keep.Length)
     }
    }finally{$stream.Dispose()}
    break
   }catch [IO.IOException]{if($attempt -ge 11){throw};Start-Sleep -Milliseconds 250}
  }
 }
}
