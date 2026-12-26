[CmdletBinding()]
param(
 [Parameter(Mandatory)][string]$WorkRoot,
 [string]$GameData=(Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Steam\steamapps\common\Jedi Academy\GameData'),
 [string]$SPSource=(Join-Path $PSScriptRoot '..\..\..\OpenJK-Rend2-tworld-support'),
 [string]$OpenJK=(Join-Path $SPSource 'build\Release'),
 [string]$NicSource=(Join-Path $PSScriptRoot '..\..'),
 [string]$NicBuild=(Join-Path $NicSource 'build'),
 [string]$Bench=(Join-Path $WorkRoot 'bench.lock'),
 [string]$Tag=('speed-'+(Get-Date -Format 'yyyyMMdd-HHmmss')),
 [ValidateSet('sp','nic','both')][string]$Engine='both',
 [ValidateRange(1,6)][int]$Speed=6,[string]$Maps='all',
 [ValidateRange(0,2)][int]$Skill=1,[switch]$TraceEscort,
 [switch]$Resume,[switch]$PlanOnly,[switch]$Stock,[switch]$FixSPWarning,
 [switch]$TeleportTriggers,[string]$TriggerIds,[string]$RetryFrom,[switch]$InsideTriggers,[switch]$AllowDrop,
 [ValidateSet('retreat','fight','finale')][string]$RaxRoute,
 [switch]$MissionRoute,[switch]$FollowTransitions
)
$ErrorActionPreference='Stop'
$protectedRun=$env:NICJK_QA_PROTECT -eq '1'
$skipMode=$env:NICJK_QA_INTRO_SKIP
if(($MissionRoute -or $FollowTransitions) -and (!$TeleportTriggers -or $protectedRun -or $skipMode -or $RaxRoute -or $TriggerIds -or $RetryFrom -or $TraceEscort)){
 throw 'Use MissionRoute and FollowTransitions with ordinary trigger runs without a skip, manual route, retry or protection.'
}
$menuRoute=$false
if($FollowTransitions){
 $pathMaps=$Maps.ToLowerInvariant().Split(',')
 if($Maps -eq 'all' -or $pathMaps.Count -lt 2 -or @($pathMaps|Sort-Object -Unique).Count -ne $pathMaps.Count -or $Resume){
  throw 'FollowTransitions needs an explicit sequence of distinct maps and a fresh tag.'
 }
 $menuRoute=(@('yavin2,t1_sour','academy3,t2_rogue','academy5,t3_bounty','academy6,taspir1') -contains ($pathMaps[0]+','+$pathMaps[1]))
}
if($skipMode -eq 'control'){
 if(!$TeleportTriggers -or $protectedRun -or $Maps -ne 'vjun1' -or $TriggerIds -or $RetryFrom){
  throw 'Control room skip requires a single unfiltered Vjun I trigger run without protection.'
 }
}elseif($skipMode -and (!$TeleportTriggers -or $protectedRun -or $skipMode -cnotin 'early','late' -or
 ($skipMode -eq 'late' -and $Maps -ne 'taspir2') -or
 ($Maps.Split(',') | Where-Object {$_ -notin 't1_rail','t1_sour','t2_dpred','taspir2'}))){
 throw 'Choose early for supported intro maps or late for taspir2 only. Use TeleportTriggers without protection.'
}
if($protectedRun -and (!$TeleportTriggers -or $Maps -notin 'taspir2','vjun3')){
 throw 'Choose one encounter map and enable TeleportTriggers for protected runs.'
}
$null=Get-Command node -ErrorAction Stop
if($Tag -notmatch '^[a-z0-9_-]+$' -or $Maps -notmatch '^[a-z0-9_]+(,[a-z0-9_]+)*$'){throw 'Use simple map names and tag.'}
$dir=[IO.Directory]::CreateDirectory($WorkRoot).FullName
if($dir.StartsWith((Resolve-Path $GameData).Path,[StringComparison]::OrdinalIgnoreCase)){throw 'Use a separate working directory.'}
$run=Join-Path $dir $Tag
if($RaxRoute -and (!$TeleportTriggers -or $Maps -ne "t2_dpred" -or $TriggerIds -or $RetryFrom -or $skipMode)){
 throw 'RaxRoute requires a T2_Dpred trigger run without a skip, manual trigger list or retry filter.'
}
if($TraceEscort -and (!$TeleportTriggers -or $Maps -ne 't2_rancor')){throw 'TraceEscort requires TeleportTriggers and Maps t2_rancor'}
if($InsideTriggers -and !$TriggerIds){throw 'Choose the single-map TriggerIds to approach from inside.'}
if($AllowDrop -and (!$TriggerIds -or $InsideTriggers)){throw 'Choose single-map TriggerIds and only one approach option for a drop test.'}
if($RetryFrom -and (!$TeleportTriggers -or $TriggerIds -or $Resume)){throw 'Use RetryFrom only for a new trigger run without TriggerIds.'}
if($Resume){
 if($TriggerIds){throw 'Resume keeps the original trigger order. Use a fresh tag for TriggerIds.'}
 if(!(Test-Path "$run\route-plan.json")){throw 'No run to resume.'}
 if([bool]$TeleportTriggers -ne (Test-Path "$run\trigger-plan.json")){throw 'Resume requires the original TeleportTriggers setting.'}
 if($TeleportTriggers){
  $savedPlan=Get-Content "$run\trigger-plan.json" -Raw|ConvertFrom-Json
  if([bool]$savedPlan.missionRoute -ne [bool]$MissionRoute){throw 'Resume requires the original MissionRoute setting.'}
  $saved=$savedPlan.raxRoute
  if([string]$saved -ne [string]$RaxRoute){throw 'Resume requires the original RaxRoute.'}
 }
 if($TeleportTriggers -and (Get-FileHash "$run\trigger-plan.json").Hash -ne (Get-FileHash "$dir\trigger-plan.json").Hash){throw 'Site inventory changed. Use a fresh run.'}
}
if(!$Resume -and (Test-Path $run)){throw 'Use a fresh tag for the next run.'}
if(!$Resume){
 & "$PSScriptRoot\route-maps.ps1" -GameData $GameData -Output "$dir\route-raw.json"
 & "$PSScriptRoot\scene-inputs.ps1" -GameData $GameData -Output "$dir\scene-raw.json"
 & node "$PSScriptRoot\route-plan.cjs" $dir
 if($LASTEXITCODE){throw 'Map plan failed'}
 if($TeleportTriggers){
  & "$PSScriptRoot\Check-CameraPaths.ps1" -GameData $GameData -Plan "$dir\route-plan.json" -Output "$dir\path-check.csv" -Index "$dir\path-cuts.json"
  & node "$PSScriptRoot\trigger-plan.cjs" $dir "$dir\path-cuts.json"
  if($LASTEXITCODE){throw 'Trigger plan failed'}
  if($MissionRoute -or $FollowTransitions){
   & node "$PSScriptRoot\mission-route.cjs" $dir ($Maps.ToLowerInvariant()) ([int]$MissionRoute.IsPresent) ([int]$FollowTransitions.IsPresent)
   if($LASTEXITCODE){throw 'Mission route failed'}
  }elseif($RaxRoute){
   & node "$PSScriptRoot\rax-route.cjs" $dir $RaxRoute
  }elseif($RetryFrom){
   $Maps=& node "$PSScriptRoot\trigger-retry.cjs" $dir $RetryFrom $Maps
   if($LASTEXITCODE){throw 'Retry plan failed'}
   if(!$Maps){'No remaining destinations in the selected maps.';return}
   "Retry maps $Maps"
  }elseif($TriggerIds){
   if($Maps -eq 'all' -or $Maps.Contains(',') -or $TriggerIds -notmatch '^[0-9]+(,[0-9]+)*$'){throw 'Choose one map and a comma-separated trigger list'}
   $approach=if($InsideTriggers){'--inside'}elseif($AllowDrop){'--drop'}else{''}
   & node "$PSScriptRoot\trigger-filter.cjs" $dir $Maps $TriggerIds $approach
  }
 }else{
  if($TriggerIds){throw 'TriggerIds requires TeleportTriggers'}
  & node "$PSScriptRoot\speed-plan.cjs" "$dir\route-raw.json" "$dir\inputs.json"
 }
 if($LASTEXITCODE){throw 'Input plan failed'}
}
if($PlanOnly){return}
if(!(Test-Path (Split-Path $Bench -Parent))){throw 'Set Bench to a shared lock in an existing folder.'}
$stage=[IO.Directory]::CreateDirectory("$dir\stock\base").FullName
foreach($name in 'assets0.pk3','assets1.pk3','assets2.pk3','assets3.pk3','ja_SWTOR\zz_swtor_nicsithsidious_vanilla.pk3'){
 $src=Join-Path "$GameData\base" $name
 $dst=Join-Path $stage (Split-Path -Leaf $src)
 if(!(Test-Path -LiteralPath $dst)){[IO.File]::Copy($src,$dst,$false)}
 if((Get-FileHash $dst).Hash -ne (Get-FileHash $src).Hash){throw "Different file in test base $dst"}
}
$probe=if($FixSPWarning){"$dir\warning-probe"}else{"$dir\input-probe"}
$options=@{}
if($TeleportTriggers){
 $probe=if($FixSPWarning){"$dir\trigger-warning-probe"}else{"$dir\trigger-probe"}
 if($RaxRoute){$probe+='-rax';$options['TraceEscort']=$true}
 if($TraceEscort){$probe+='-escort';$options['TraceEscort']=$true}
 $options['Sites']="$dir\site-lookup.h"
}
if($Engine -ne 'nic'){
 if(!(Test-Path "$dir\sp-probe\build\Release\jagamex86_64.dll")){
  & "$PSScriptRoot\Build-SPProbe.ps1" -Source $SPSource -OpenJK $OpenJK -Destination "$dir\sp-probe"
 }
 if(!$Resume){
  & "$PSScriptRoot\Build-SpeedProbe.ps1" -Source $SPSource -Build "$dir\sp-probe\build" -Destination $probe -Engine sp -FixSPWarning:$FixSPWarning @options
 }
 if($Speed -gt 1 -or $menuRoute){
  if(!(Test-Path "$dir\simulation\Release\openjk_sp.x86_64.exe")){
   & "$PSScriptRoot\Build-SpeedAudio.ps1" -Source $SPSource -Destination "$dir\simulation" -Reference $OpenJK
  }
  $OpenJK="$dir\simulation\Release"
  if($menuRoute){
   & "$PSScriptRoot\Build-MenuEngine.ps1" -Source $SPSource -Build "$dir\simulation" -Destination "$dir\menu"
   $OpenJK="$dir\menu\Release"
  }
 }
}
if($Engine -ne 'sp' -and !$Resume){
 & "$PSScriptRoot\Build-SpeedProbe.ps1" -Source $NicSource -Build $NicBuild -Destination $probe -Engine nic @options
}
& "$PSScriptRoot\route-run.ps1" -Base "$dir\stock" -Data $dir -RunRoot $dir -OpenJK $OpenJK -NicJK "$NicBuild\Release" -Bench $Bench -SteamBin $GameData -Probe $probe -Tag $Tag -Engine $Engine -Speed $Speed -Maps $Maps -Mode speedrun -Skill $Skill -TraceEscort:$TraceEscort -Resume:$Resume -UseModelConfig:(!$Stock) -TeleportTriggers:$TeleportTriggers -FollowTransitions:$FollowTransitions
if(Test-Path "$run\STOP"){return}
if($protectedRun){
 if($Engine -ne 'both'){"Protected capture $run. Pair it using compare-protected.cjs.";return}
 [void][IO.Directory]::CreateDirectory("$run\report")
 & node "$PSScriptRoot\compare-protected.cjs" $run $run "$run\report\protected.csv"
}
elseif($skipMode){
 if($Engine -ne 'both'){"Single-engine skip capture $run. A paired run is required for comparison.";return}
 [void][IO.Directory]::CreateDirectory("$run\report")
 & node "$PSScriptRoot\compare-skips.cjs" "$run\report\skips.csv" $run
}
elseif($TeleportTriggers){& node "$PSScriptRoot\trigger-report.cjs" "$run\report" $run}
else{& node "$PSScriptRoot\speed-report.cjs" "$run\report" $run}
if($LASTEXITCODE){throw 'Report failed'}
if($FollowTransitions){
 & node "$PSScriptRoot\check-transitions.cjs" $run $Engine ($Maps.ToLowerInvariant())
 if($LASTEXITCODE){throw 'An expected level transition was not verified. See the transition report.'}
}
if($TraceEscort){& node "$PSScriptRoot\escort-report.cjs" "$run\report\escort" $run;if($LASTEXITCODE){throw 'Escort report failed'}}
"Report directory $run\report"
