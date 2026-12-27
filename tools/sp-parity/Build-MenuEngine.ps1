param([Parameter(Mandatory)][string]$Source,[Parameter(Mandatory)][string]$Build,[Parameter(Mandatory)][string]$Destination)
$ErrorActionPreference='Stop'
$Source=(Resolve-Path $Source).Path
$Build=(Resolve-Path $Build).Path
$target='openjk_sp.x86_64';$sub='code';$ext='cpp';$suffix='exe';$Client=$true;$Engine='Release'
$old="$Build\$sub"
$out=[IO.Directory]::CreateDirectory("$Destination\$Engine").FullName
if($out -eq "$Build\Release" -or $out -eq "$Source\$sub"){throw 'Use an isolated directory'}
$vs=Get-ChildItem 'C:\Program Files\Microsoft Visual Studio\2022\*\Common7\Tools\Launch-VsDevShell.ps1'|Select-Object -First 1
if(!$vs){throw 'Visual Studio 2022 is required'}
if(!(Get-Command cl.exe -ErrorAction SilentlyContinue)){& $vs.FullName -Arch amd64 -HostArch amd64 -SkipAutomaticLocation}
$env:TEMP=$out
$env:TMP=$out
$int="$old\$target.dir\Release"
$cl=Get-Content "$int\*.tlog\CL.command.1.tlog" -Encoding Unicode
$link=Get-Content "$int\*.tlog\link.command.1.tlog" -Encoding Unicode
$start=($link|Select-String '^/OUT:'|Select-Object -Last 1).LineNumber-1
if($start -le 0){throw 'Missing a complete Release linker log.'}
$l=$link[$start..($link.Length-1)] -join ' '
if($l -match '\^' -or (!$Client -and $l -notmatch ' /DLL ')){throw 'Unexpected link inputs.'}
$l=$l -replace '/OUT:"[^"]+"',('/OUT:"'+$out+'\'+$target+'.'+$suffix+'"') -replace '/PDB:"[^"]+"',('/PDB:"'+$out+'\'+$target+'.pdb"') -replace '/IMPLIB:"[^"]+"',('/IMPLIB:"'+$out+'\'+$target+'.lib"')
if(!$l.Contains('/OUT:"'+$out+'\'+$target+'.'+$suffix+'"')){throw 'Wrong link destination'}
Push-Location $old
try {
 foreach($name in 'ui_main'){
  $src="$Source\code\ui\ui_main.cpp"
  $text=[IO.File]::ReadAllText($src,[Text.Encoding]::Latin1)
  $key='void _UI_Refresh( int realtime )'
  $hook='Menu_PaintAll();'
  if(!$text.Contains($key) -or !$text.Contains($hook)){throw 'Missing UI draw'}
  $text=$text.Replace($key,('#include "qa-menu-select.h"'+[char]10+$key))
  $text=$text.Insert($text.IndexOf($hook,$text.IndexOf($key))+$hook.Length,' QA_ChooseMenu(realtime);')

  $ix=($cl|Select-String ('^\^'+[regex]::Escape($src)+'$')|Select-Object -Last 1).LineNumber
  if(!$ix){throw "Missing CL command for $src"}
  $cmd=$cl[$ix]
  $end=$cmd.LastIndexOf($src,[StringComparison]::OrdinalIgnoreCase)
  if($end -lt 0){throw 'Unexpected compiler trace'}
  $cmd=$cmd.Substring(0,$end) -replace '/Fo"[^"]+"','' -replace '/Fd"[^"]+"',''
  $cmd+='/I"'+$Source+'\'+$sub+'" /I"'+$PSScriptRoot+'" /Fo"'+$out+'\'+$name+'.obj" /Fd"'+$out+'\speed.pdb" "'+$out+'\'+$name+'.'+$ext+'"'
  $cmd+=' /I"'+$Source+'\code\ui"'
  [IO.File]::WriteAllText("$out\$name.$ext",$text,[Text.Encoding]::Latin1)
  [IO.File]::WriteAllText("$out\$name.rsp",$cmd)
  & cl.exe "@$out\$name.rsp"
  if($LASTEXITCODE){throw "Compiler failed for $name"}
  $pattern=[regex]::Escape("$target.dir\Release\$name.obj")
  if(([regex]::Matches($l,$pattern,'IgnoreCase')).Count -ne 1){throw "Expected one input for $name"}
  $l=$l -replace $pattern,('"'+$out+'\'+$name+'.obj"')
 }
 $l+=' /MAP:"'+$out+'\'+$target+'.map" /MAPINFO:EXPORTS'
 [IO.File]::WriteAllText("$out\$target.link.rsp",$l)
 [IO.File]::WriteAllText("$out\link.rsp",$l)
 & link.exe "@$out\link.rsp"
 if($LASTEXITCODE){throw 'Link failed'}
 Get-FileHash "$out\$target.$suffix"
 Copy-Item "$Build\speed_dma.cpp" -Destination "$Destination\speed_dma.cpp"
 foreach($f in 'rdsp-vanilla_x86_64.dll','SDL2.dll'){Copy-Item -LiteralPath "$Build\Release\$f" -Destination $out}
}finally{Pop-Location}
