param([Parameter(Mandatory)][string]$GameData,[Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$maps=@{}
foreach($i in 0..3){
 $z=[IO.Compression.ZipFile]::OpenRead("$GameData\base\assets$i.pk3")
 try{foreach($e in $z.Entries){
  if($e.FullName -notmatch '^maps/([a-z0-9_]+)\.bsp$'){continue}
  $id=$matches[1].ToLowerInvariant()
  if($id -notmatch '^(academy\d|yavin\w+|t[123]_\w+|vjun\d|kor\d|taspir\d|hoth\d|tutorial)$'){continue}
  $r=[IO.BinaryReader]::new($e.Open())
  try{
   if([Text.Encoding]::ASCII.GetString($r.ReadBytes(4)) -ne 'RBSP'){throw "Unexpected map header $id"}
   [void]$r.ReadInt32()
   $a=$r.ReadInt32();$len=$r.ReadInt32();[void]$r.ReadBytes(48)
   $mo=$r.ReadInt32();$ml=$r.ReadInt32()
   if($a -lt 72 -or $len -lt 1 -or $mo -lt 72 -or $mo+$ml -gt $e.Length -or $a+$len -gt $e.Length -or $ml%40){throw "Invalid lumps $id $a $len $mo $ml"}
   $payload=$r.ReadBytes([Math]::Max(($mo+$ml),($a+$len))-72)
   $en=[Text.Encoding]::ASCII.GetString($payload,$a-72,$len)
   $md=[byte[]]::new($ml)
   [Buffer]::BlockCopy($payload,$mo-72,$md,0,$ml)
   $maps[$id]=@{text=$en;models=[Convert]::ToBase64String($md)}
  } finally {$r.Dispose()}
 }}finally{$z.Dispose()}
}
[IO.File]::WriteAllText($Output,(ConvertTo-Json $maps -Depth 3 -Compress))
"$($maps.Count) BSPs indexed"
