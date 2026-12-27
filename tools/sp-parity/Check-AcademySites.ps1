[CmdletBinding()]
param([Parameter(Mandatory)][string]$Audit,[Parameter(Mandatory)][string]$Output,
 [string]$Evidence=$PSScriptRoot,[string[]]$AdditionalAudits=@())
$ErrorActionPreference='Stop'
$data=Get-Content -LiteralPath $Audit -Raw|ConvertFrom-Json
$sites=@($data.reports)
if($sites.Count -ne 115 -or ($sites.no|Sort-Object -Unique).Count -ne 115 -or ($sites.map|Sort-Object -Unique).Count -ne 34){throw 'Use the 34-map Jedi Academy audit.'}
# Join individual reports by site identity. A repeated report must never
# inflate the number of comparisons or obscure an incomplete occurrence.
$byId=@{}
$runs=@{}
foreach($s in $sites){
 $byId[[int]$s.no]=$s
 foreach($t in $s.tries){$runs[$t.run]=$true}
}
foreach($file in $AdditionalAudits){
 $more=@((Get-Content -LiteralPath $file -Raw|ConvertFrom-Json).reports)
 if($more.Count -ne $sites.Count -or ($more.no|Sort-Object -Unique).Count -ne $sites.Count){throw 'Different camera inventory'}
 $newRuns=@{}
 foreach($r in $more){
  $s=$byId[[int]$r.no]
  if(!$s -or $s.key -cne $r.key -or $s.map -cne $r.map){throw "Different camera site $($r.no)"}
  foreach($t in $r.tries){
   if(!$t.run -or $runs.ContainsKey($t.run)){throw "Repeated or missing replay name $($t.run)"}
   $newRuns[$t.run]=$true
  }
  $s.tries=@($s.tries)+@($r.tries)
  $s.sp=$s.sp -or $r.sp
  $s.nic=$s.nic -or $r.nic
 }
 foreach($tag in $newRuns.Keys){$runs[$tag]=$true}
}
$skips=@{}
# Use the unarmed retest in preference to the earlier intro batch.
foreach($n in 'NicJK-Intro-Skips.csv','NicJK-Empty-Skips.csv','NicJK-JA-Control-Skip.csv'){
 foreach($r in (Import-Csv -LiteralPath (Join-Path $Evidence $n))){
  $id=[int]$r.Site
  if(@($sites|Where-Object {$_.no -eq $id -and $_.map -ceq $r.Map -and $_.key -ceq $r.Script}).Count -ne 1){throw "Different skip site $id"}
  $skips[$id]=@{row=$r;file=$n}
 }
}
$rows=foreach($s in ($sites|Sort-Object no)){
 $id=[int]$s.no
 $matched=@($s.tries|Where-Object match)
 $within=@($matched|Where-Object state -eq 'Within limits')
 $strict=$s.tries.Count -gt 0 -and $within.Count -eq $s.tries.Count
 $skip=$skips[$id];$k=$skip.row;$ok=$false;$dispatch=$null;$duration=$null
 if($skip){
  $dispatch=[int]$k.'NicJK dispatch ms'-[int]$k.'SP dispatch ms'
  $duration=[int]$k.'NicJK transition ms'-[int]$k.'SP transition ms'
  $ok=$k.'Both returned' -eq 'true' -and $k.'Camera sequence' -eq 'true' -and
   $k.'Voice order' -eq 'true' -and $k.'Animation assignments' -eq 'true' -and
   $k.'SP weapon' -ceq $k.'NicJK weapon' -and $k.'Input ms SP' -eq $k.'Input ms NicJK'
 }
 $next=if($skip -and !$ok){'Skip state'}elseif($skip -and ([math]::Abs($dispatch) -gt 100 -or [math]::Abs($duration) -gt 100)){'Skip timing'}
 elseif($skip){'Skip tested separately'}elseif($s.key -eq 'vjun2/tempkyle#102' -and !$s.sp -and !$s.nic){'Find incoming map or script reference'}
 elseif(!$matched.Count){'Complete both routes'}elseif(!$within.Count){'Check timing, actor commands and view'}
 elseif(!$strict){'Investigate variation'}else{'Retain regression coverage'}
 [pscustomobject][ordered]@{
  ID=$id;Map=$s.map;Script=$s.key;'SP observed'=[bool]$s.sp;'NicJK observed'=[bool]$s.nic
  'Uninterrupted attempts'=$s.tries.Count;'Matched command pairs'=$matched.Count
  'Within limits pairs'=$within.Count;'Every occurrence within limits'=$strict
  'Skip evidence'=$skip.file;'Skip commands and return state'=$(if($skip){$ok})
  'Skip dispatch delta ms'=$dispatch;'Skip duration delta ms'=$duration
  'Controlled start only samples'=$s.fixture.samples;'Follow-up'=$next
 }
}
$rows|Export-Csv -LiteralPath $Output -NoTypeInformation -Encoding UTF8
$seen=@($rows|Where-Object {$_.'Matched command pairs' -gt 0}).Count
$once=@($rows|Where-Object {$_.'Within limits pairs' -gt 0}).Count
$stable=@($rows|Where-Object {$_.'Every occurrence within limits'}).Count
$passed=@($rows|Where-Object {$_.'Skip commands and return state'}).Count
"115 sites. Uninterrupted matches $seen, within limits at least once $once, every recorded occurrence $stable. Separate skip state checks $passed of $($skips.Count)."
