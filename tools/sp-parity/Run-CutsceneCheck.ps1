[CmdletBinding()]
param(
 [Parameter(Mandatory)][string]$WorkRoot,
 [string]$GameData=(Join-Path ${env:ProgramFiles(x86)} 'Steam\steamapps\common\Jedi Academy\GameData'),
 [string]$OpenJK=$env:NICJK_QA_OPENJK,
 [string]$NicJK=$env:NICJK_QA_NICJK,
 [string]$Bench=$env:NICJK_QA_BENCH,
 [string]$Tag=('pair-'+(Get-Date -Format 'yyyyMMdd-HHmmss')),
 [ValidateSet('route','entry','survey','conveyors','dark','door','audit','opening')][string]$Mode='route',
 [ValidateRange(1,6)][int]$Speed=1,[string]$Maps='academy3',
 [switch]$Resume,[switch]$PlanOnly,[switch]$UseModelConfig
)
$ErrorActionPreference='Stop'
$null=Get-Command node -ErrorAction Stop
if($Tag -notmatch '^[A-Za-z0-9_-]+$'){throw 'Use a simple alphanumeric tag'}
if($Maps -notmatch '^[a-z0-9_]+(,[a-z0-9_]+)*$'){throw 'Use comma-separated map names without spaces'}
# Resolve relative arguments in the caller's PowerShell location. The
# child process and the managed file APIs can have another working directory.
$WorkRoot=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($WorkRoot)
$GameData=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($GameData)
if(!$PlanOnly){
 if(!$OpenJK){$OpenJK=Join-Path $PSScriptRoot 'probe\reference'}
 if(!$NicJK){$NicJK=Join-Path $PSScriptRoot '..\..\build\Release'}
 if(!$Bench){
  # Use an existing shared workspace lock when available. Do not silently
  # reserve an unrelated file inside a temporary test checkout.
  $parent=[IO.DirectoryInfo]$PSScriptRoot
  while($parent){
   $candidate=Join-Path $parent.FullName 'bench.lock'
   if([IO.File]::Exists($candidate)){$Bench=$candidate;break}
   $parent=$parent.Parent
  }
  if(!$Bench){throw 'Supply -Bench or set NICJK_QA_BENCH to the shared lock file.'}
 }
 $Bench=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Bench)
 if(!(Test-Path -LiteralPath (Split-Path $Bench -Parent) -PathType Container) -or
    (Test-Path -LiteralPath $Bench -PathType Container)){throw 'Supply a bench lock file in an existing directory'}
 foreach($program in @(@('OpenJK',$OpenJK,'openjk_sp.x86_64.exe'),@('NicJK',$NicJK,'nicjk.x86_64.exe'))){
  if(!(Test-Path -LiteralPath (Join-Path $program[1] $program[2]) -PathType Leaf)){
   throw "Missing $($program[2]) under $($program[1]). Supply -$($program[0]) for this build."
  }
 }
 $OpenJK=(Resolve-Path -LiteralPath $OpenJK).ProviderPath
 $NicJK=(Resolve-Path -LiteralPath $NicJK).ProviderPath
}
$dir=[IO.Directory]::CreateDirectory($WorkRoot).FullName
$stage=[IO.Directory]::CreateDirectory("$dir\stock\base").FullName
$run=Join-Path $dir $Tag
if(!$Resume){
 & "$PSScriptRoot\route-maps.ps1" -GameData $GameData -Output "$dir\route-raw.json"
 & "$PSScriptRoot\scene-inputs.ps1" -GameData $GameData -Output "$dir\scene-raw.json"
 & node "$PSScriptRoot\route-plan.cjs" $dir
 if($LASTEXITCODE){throw 'Map plan failed'}
 & "$PSScriptRoot\Check-CameraPaths.ps1" -GameData $GameData -Plan "$dir\route-plan.json" -Output "$dir\camera-assets.csv"
 if($Mode -in 'audit','opening'){
  if($Speed -ne 1){throw 'Use speed 1 for camera measurements.'}
  if(Test-Path -LiteralPath "$dir\overlay"){throw 'Choose a new WorkRoot to generate an isolated camera fixture.'}
  & node "$PSScriptRoot\camera-starts.cjs" $dir
  if($LASTEXITCODE){throw 'Camera plan failed'}
  if($Mode -eq 'audit'){
   Add-Type -AssemblyName System.IO.Compression.FileSystem
   [IO.Compression.ZipFile]::CreateFromDirectory("$dir\overlay","$dir\zzzzzz_camera_qa.pk3")
  }
 }
}
if($PlanOnly){return}
foreach($name in 'assets0.pk3','assets1.pk3','assets2.pk3','assets3.pk3','ja_SWTOR\zz_swtor_nicsithsidious_vanilla.pk3'){
 $src=Join-Path "$GameData\base" $name
 $dst=Join-Path $stage (Split-Path -Leaf $src)
 if(!(Test-Path -LiteralPath $dst)){[IO.File]::Copy($src,$dst,$false)}
 elseif((Get-FileHash -LiteralPath $dst).Hash -ne (Get-FileHash -LiteralPath $src).Hash){throw "Different stock pack in $stage. Use another work root."}
}
& "$PSScriptRoot\route-run.ps1" -Base "$dir\stock" -Data $dir -RunRoot $dir -OpenJK $OpenJK -NicJK $NicJK -Bench $Bench -SteamBin $GameData -Tag $Tag -Engine both -Speed $Speed -Maps $Maps -Mode $Mode -Resume:$Resume -UseModelConfig:$UseModelConfig
if($Mode -in 'audit','opening'){
 if(Test-Path -LiteralPath "$run\STOP"){return}
 if($Mode -eq 'audit'){& node "$PSScriptRoot\camera-compare.cjs" $dir $run $run "$run\report"}
 else{& node "$PSScriptRoot\camera-opening.cjs" $run $run "$run\report"}
 if($LASTEXITCODE){throw 'Camera comparison failed'}
 "Report directory $run\report"
 return
}
& node "$PSScriptRoot\route-compare.cjs" $run
if($LASTEXITCODE){throw 'Comparison failed'}
if(Test-Path -LiteralPath "$run\nic\attempts.jsonl"){
 & node "$PSScriptRoot\route-poses.cjs" $run
 if($LASTEXITCODE){throw 'Pose review failed'}
 & node "$PSScriptRoot\route-actors.cjs" $run
 if($LASTEXITCODE){throw 'Actor review failed'}
}
& node "$PSScriptRoot\route-hilts.cjs" $run
if($LASTEXITCODE){throw "Check the selected hilt in $run\report\hilts.csv"}
if($Mode -in 'dark','door'){
 foreach($engine in 'sp','nic'){
  $steps=@(Get-Content "$run\$engine\attempts.jsonl" | ForEach-Object {$_ | ConvertFrom-Json})
  if(!$steps.Count -or $steps[0].status -ne 'disabled'){throw "Dark-side opening not verified for $engine"}
  if($Mode -eq 'door' -and ($steps.Count -ne 2 -or $steps[1].status -ne 'disabled')){throw "Door sequence not verified for $engine"}
 }
}
"Report directory $run\report"
