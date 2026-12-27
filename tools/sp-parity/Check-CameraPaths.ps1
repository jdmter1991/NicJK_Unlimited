[CmdletBinding()]
param([Parameter(Mandatory)][string]$GameData,
      [Parameter(Mandatory)][string]$Plan,
      [Parameter(Mandatory)][string]$Output,[string]$Index)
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
    $cuts=@()
    if($Index -and $version -eq 2){
     # Both engines use the first note on a frame. Never infer a cut
     # from the size of the difference between two camera positions.
     $count=[BitConverter]::ToInt32($header,16)
     if($count -lt 0 -or $count -gt ($entry.Length-$end)){throw "Invalid note count in $($entry.FullName)"}
     $body=$reader.ReadBytes($entry.Length-20)
     if($body.Length -ne $entry.Length-20){throw "Truncated camera path $($entry.FullName)"}
     $names=[Text.Encoding]::ASCII.GetString($body,$end-20,$entry.Length-$end).Split([char]0)
     if($names.Length -le $count){throw "Unterminated note in $($entry.FullName)"}
     for($j=0;$j -lt $frames;$j++){
      $note=[BitConverter]::ToInt32($body,$j*32+24)
      if($note -eq -1){continue}
      if($note -lt 0 -or $note -ge $count){throw "Invalid note reference in $($entry.FullName)"}
      if($names[$note] -cmatch '^cut(?:\s|$)'){$cuts+=($j*$ms)}
     }
    }
    $wanted[$entry.FullName]=@{Pack="assets$i.pk3";Version=$version;Frames=$frames;Ms=$ms;Cuts=$cuts}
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
if($Index){
 $data=[ordered]@{}
 foreach($key in ($wanted.Keys|Sort-Object)){
  if(!$wanted[$key]){throw "Missing camera path $key"}
  $data[$key.ToLowerInvariant()]=$wanted[$key].Cuts
 }
 [IO.File]::WriteAllText($Index,($data|ConvertTo-Json -Depth 3 -Compress),[Text.UTF8Encoding]::new($false))
}
