[CmdletBinding()]
param([Parameter(Mandatory)][string]$GameData,
      [Parameter(Mandatory)][string]$Plan,
      [Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$paths=(Get-Content -LiteralPath $Plan -Raw | ConvertFrom-Json).cameraPaths
if(!$paths){throw 'Rebuild the route plan with camera paths enabled.'}
$wanted=@{}
foreach($p in $paths){$wanted[$p.path]=$null}
foreach($i in 0..3){
 $pack=[IO.Compression.ZipFile]::OpenRead("$GameData\base\assets$i.pk3")
 try{
  foreach($entry in $pack.Entries){
   if(!$wanted.ContainsKey($entry.FullName)){continue}
   $reader=[IO.BinaryReader]::new($entry.Open())
   try{
    $header=$reader.ReadBytes(20)
    if($header.Length -lt 12 -or [Text.Encoding]::ASCII.GetString($header,0,4) -cne 'ROFF'){throw "Invalid header for $($entry.FullName)"}
    $version=[BitConverter]::ToInt32($header,4)
    if($version -eq 1){
     $frames=[int][BitConverter]::ToSingle($header,8)
     $ms=100
     $end=12+24*$frames
    }elseif($version -eq 2 -and $header.Length -eq 20){
     $frames=[BitConverter]::ToInt32($header,8)
     $ms=[BitConverter]::ToInt32($header,12)
     $end=20+32*$frames
    }else{throw "Unknown camera file format in $($entry.FullName)"}
    if($frames -lt 1 -or $end -gt $entry.Length -or $ms -lt 50){throw "Invalid frame data in $($entry.FullName)"}
    $wanted[$entry.FullName]=@{Pack="assets$i.pk3";Version=$version;Frames=$frames;Ms=$ms}
   }finally{$reader.Dispose()}
  }
 }finally{$pack.Dispose()}
}
$results=foreach($p in $paths){
 $entry=$wanted[$p.path]
 [pscustomobject]@{Script=$p.script;Instruction=$p.instruction;Path=$p.path;Pack=$entry.Pack;Version=$entry.Version;Frames=$entry.Frames;FrameMs=$entry.Ms;Found=($null -ne $entry)}
}
$results|Export-Csv -LiteralPath $Output -NoTypeInformation
if($results|Where-Object {!$_.Found}){Write-Warning "Missing camera files. Check $Output"}
