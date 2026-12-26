[CmdletBinding()]
param([Parameter(Mandatory)][string]$GameData,
      [Parameter(Mandatory)][string]$Game,
      [switch]$UseModelConfig,[switch]$Resume,[hashtable]$Hashes)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$srcDir=[IO.Path]::GetFullPath((Join-Path $GameData 'nicjk'))
$dest=[IO.Path]::GetFullPath($Game)
if($dest.TrimEnd('\','/') -eq $srcDir.TrimEnd('\','/')){throw 'Use an isolated NicJK home directory.'}
[void][IO.Directory]::CreateDirectory($dest)
$stock=Join-Path $dest 'zzzz_qa_stock_humanoid.pk3'
$config='per-model-anims-config.cfg','zz_md_humanoids.pk3'
if($UseModelConfig -and (Test-Path -LiteralPath $stock)){throw 'Pick a fresh tag for the configured profile.'}
if(!$UseModelConfig -and ($config|Where-Object {Test-Path -LiteralPath "$dest\$_"})){throw 'This run needs -UseModelConfig.'}
$files=@('japro-assets.pk3')
if($UseModelConfig){$files+=$config}
foreach($file in $files){
 $src=Join-Path $srcDir $file
 $dst=Join-Path $dest $file
 $expected=(Get-FileHash -Algorithm SHA256 -LiteralPath $src).Hash
 if(!(Test-Path -LiteralPath $dst)){
  if($Resume){throw "Missing $file. Use a fresh tag."}
  [IO.File]::Copy($src,$dst,$false)
 }
 $actual=(Get-FileHash -Algorithm SHA256 -LiteralPath $dst).Hash
 if($expected -ne $actual){throw "Different $file. Use a fresh tag."}
 if($null -ne $Hashes){$Hashes[$file]=$actual}
}
if($UseModelConfig){return}
# The shader pack also ships a replacement humanoid. Override just the
# animation files in the local test profile, leaving both inputs intact.
$source=[IO.Compression.ZipFile]::OpenRead("$GameData\base\assets1.pk3")
$names='models/players/_humanoid/_humanoid.gla','models/players/_humanoid/animation.cfg','models/players/_humanoid/animevents.cfg'
try{
 if(!(Test-Path -LiteralPath $stock)){
  if($Resume){throw 'Missing the stock overlay. Use a fresh tag.'}
  $zip=[IO.Compression.ZipFile]::Open($stock,'Create')
  try{
   foreach($name in $names){
    $entry=$source.GetEntry($name)
    if(!$entry){throw "Stock asset missing $name"}
    $a=$entry.Open()
    try{$b=$zip.CreateEntry($name,[IO.Compression.CompressionLevel]::Fastest).Open()
        try{$a.CopyTo($b)}finally{$b.Dispose()}}finally{$a.Dispose()}
   }
  }finally{$zip.Dispose()}
 }
 $test=[IO.Compression.ZipFile]::OpenRead($stock)
 try{
  if($test.Entries.Count -ne $names.Count){throw 'Unexpected stock overlay files.'}
  foreach($name in $names){
   $a=$source.GetEntry($name).Open()
   try{$b=$test.GetEntry($name).Open()
       try{if((Get-FileHash -InputStream $a).Hash -ne (Get-FileHash -InputStream $b).Hash){throw "Stock file differs $name"}}finally{$b.Dispose()}}finally{$a.Dispose()}
  }
 }finally{$test.Dispose()}
}finally{$source.Dispose()}
Write-Host 'Verified NicJK shader pack and stock humanoid overlay.'
