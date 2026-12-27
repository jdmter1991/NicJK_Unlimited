param([string]$GameData, [string]$Output)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$files=@{}
foreach($i in 0,1,2,5){
 $z=[IO.Compression.ZipFile]::OpenRead("$GameData\base\0-assets$i.pk3")
 try {
 foreach($e in $z.Entries){
   if($e.FullName -notmatch '^(scripts/.+\.ibi|models/players/(?:_humanoid(?:_[^/]+)?|swoop|rancor)/animation\.cfg)$'){continue}
   $r=[IO.MemoryStream]::new()
   $s=$e.Open()
   try {$s.CopyTo($r);$files[$e.FullName.ToLowerInvariant()]=[Convert]::ToBase64String($r.ToArray())}finally{$s.Dispose();$r.Dispose()}
 }
 }finally{$z.Dispose()}
}
[IO.File]::WriteAllText($Output,(ConvertTo-Json $files -Depth 3 -Compress))
"$($files.Count) script and animation files indexed"
