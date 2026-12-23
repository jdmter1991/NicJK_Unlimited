[CmdletBinding()]
param([Parameter(Mandatory)][string]$Source,[Parameter(Mandatory)][string]$Build,
      [Parameter(Mandatory)][string]$Destination,[Parameter(Mandatory)][ValidateSet('sp','nic')]$Engine,[switch]$FixSPWarning,
      [string]$Sites,[switch]$Client,[switch]$TraceEscort)
# Recompile only the input receiver and the exit observer from a local
# Release build. Never point outputs at the reference or at the game.
$ErrorActionPreference='Stop'
$Source=(Resolve-Path $Source).Path
$Build=(Resolve-Path $Build).Path
$sp=$Engine -eq 'sp'
$target=if($sp){'jagamex86_64'}else{'jampgamex86_64'}
$sub=if($sp){'code\game'}else{'codemp\game'}
$ext=if($sp){'cpp'}else{'c'}
$suffix='dll'
if($Client){
 if($sp -or !$Sites){throw 'Only build a QA NicJK client for a trigger probe'}
 $target='nicjk.x86_64';$sub='codemp';$ext='cpp';$suffix='exe'
}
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
if($Sites){
 $Sites=(Resolve-Path $Sites).Path
 Copy-Item -LiteralPath $Sites -Destination "$out\site-lookup.h" -Force
}
Push-Location $old
try {
 $units=@('g_active','g_target','NPC_spawn')
 if($TraceEscort){
  if(!$Sites){throw 'Escort requires trigger mode'}
  $units+='g_combat'
  $units+='g_trigger'
  $units+='g_missile'
  if($sp){$units+=@('wp_blaster_rifle','wp_concussion')}else{$units+='g_weapon'}
 }
 if($Client){$units=@()}
 if($Sites -and ($sp -or $Client)){$units+=@('BlockStream','TaskManager')}
 if($sp -and $FixSPWarning){$units+='Sequencer'}
 foreach($name in $units){
  $src="$Source\$sub\$name.$ext"
  if($name -in 'BlockStream','TaskManager'){
   $icarus=if($sp){"$Source\code\icarus"}else{"$Source\codemp\icarus"}
   $src="$icarus\$name.cpp"
  }
  if($name -eq 'Sequencer'){$src="$Source\code\icarus\Sequencer.cpp"}
  $text=[IO.File]::ReadAllText($src,[Text.Encoding]::Latin1)
  if($name -in 'g_weapon','wp_concussion'){
   $pos=$text.IndexOf('missile->bounceCount = 0;', $text.IndexOf('static void WP_FireConcussion( gentity_t *ent )'))
   if($pos -lt 0){throw 'No concussion projectile hook'}
   $fn=if($sp){'gi.Printf'}else{'Com_Printf'}
   $add='if (ent && ent->NPC) REPORT("SPEED_RIFLE %d %d %s %d %d %d %d %d %d\n",level.time,ent->s.number,ent->NPC_type?ent->NPC_type:"-",ent->enemy?ent->enemy->s.number:-1,(int)vel,missile->damage,(int)missile->splashDamage,(int)missile->splashRadius,ent->NPC->currentAim);'
   $text=$text.Insert($pos,$add.Replace('REPORT',$fn)+[Environment]::NewLine)
  }
  $ix=($cl|Select-String ('^\^'+[regex]::Escape($src)+'$')|Select-Object -Last 1).LineNumber
  if(!$ix){throw "Missing CL command for $src"}
  $cmd=$cl[$ix]
  $end=$cmd.LastIndexOf($src,[StringComparison]::OrdinalIgnoreCase)
  if($end -lt 0){throw 'Unexpected compiler trace'}
  $cmd=$cmd.Substring(0,$end) -replace '/Fo"[^"]+"','' -replace '/Fd"[^"]+"',''
  $cmd+='/I"'+$Source+'\'+$sub+'" /I"'+$PSScriptRoot+'" /Fo"'+$out+'\'+$name+'.obj" /Fd"'+$out+'\speed.pdb" "'+$out+'\'+$name+'.'+$ext+'"'
  if($name -in 'BlockStream','TaskManager'){
   $cmd+=' /I"'+$icarus+'" /I"'+$out+'"'
   if($name -eq 'BlockStream'){
    $a='get->Create( b_id );'
    if($text.Split($a,[StringSplitOptions]::None).Length -ne 2){throw 'Unexpected block parser'}
    $text='#include "site-probe.h"'+"`n"+$text.Replace($a,'if(b_id==35) QA_Index(get,m_stream,(unsigned)m_fileSize,(unsigned)m_streamPos-9u); '+$a)
   }else{
    $a=[regex]::Match($text,'(?m)^[^\r\n]*"%4d camera\( ENABLE \); \[%d\]"[^\r\n]*').Value
    if(!$a){throw 'Missing camera trace'}
    $b=$a.Replace('camera( ENABLE )','QA_SITE %d').Replace('m_ownerID, task->GetTimeStamp()', 'm_ownerID, QA_Lookup(task->GetBlock()), task->GetTimeStamp()')
    if(!$b.Contains('QA_Lookup')){throw 'Camera trace arguments changed'}
    $text='extern "C" int QA_Lookup(const void *);'+"`n"+$text.Replace($a,$b+"`n"+$a)
   }
  }elseif($name -eq 'Sequencer'){
   $bad='game->DebugPrint(IGameInterface::WL_WARNING, "''%s'' : invalid affect() target\n");'
   if(($text.Split($bad,[StringSplitOptions]::None)).Length -ne 3){throw 'Unexpected SP warning count'}
   $text=$text.Replace($bad,'game->DebugPrint(IGameInterface::WL_WARNING, "''%s'' : invalid affect() target\n", p1 && *p1 ? p1 : "<unset>");')
   $cmd+=' /I"'+$Source+'\code\icarus"'
  }elseif($name -eq 'wp_concussion'){
   # The projectile hook is shared with the multiplayer game module.
  }elseif($name -in 'wp_blaster_rifle','g_weapon'){
   $idx=$text.IndexOf('void WP_FireBlasterMissile(')
   $pos=$text.IndexOf('missile->bounceCount = 8;', $idx)
   if($idx -lt 0 -or $pos -lt $idx -or $pos -gt $idx+4500){throw 'No rifle shot hook'}
   $fn=if($sp){'gi.Printf'}else{'Com_Printf'}
   $add='if (ent && ent->NPC) REPORT("SPEED_BOLT %d %d %s %d %d %d %d %d\n",level.time,ent->s.number,ent->NPC_type?ent->NPC_type:"-",ent->enemy?ent->enemy->s.number:-1,altFire,velocity,missile->damage,ent->NPC->currentAim);'
   $add+=' if(ent && ent->NPC && ent->enemy && ent->enemy->client){REPORT("SPEED_AIM %d %d %d %d %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f\n",level.time,missile->s.number,ent->s.number,ent->enemy->s.number,missile->s.pos.trBase[0],missile->s.pos.trBase[1],missile->s.pos.trBase[2],missile->s.pos.trDelta[0],missile->s.pos.trDelta[1],missile->s.pos.trDelta[2],ent->enemy->client->ps.origin[0],ent->enemy->client->ps.origin[1],ent->enemy->client->ps.origin[2]);}'
   $text=$text.Insert($pos,$add.Replace('REPORT',$fn)+[Environment]::NewLine)
  }elseif($name -eq 'g_missile'){
   $fn=if($sp){'gi.Printf'}else{'Com_Printf'}
   $idx=$text.IndexOf('void G_MissileImpact( gentity_t *ent, trace_t *trace')
   $pos=$text.IndexOf('other = &g_entities[trace->entityNum];',$idx)
   if($idx -lt 0 -or $pos -lt $idx -or $pos-$idx -gt 500){throw 'Missile impact hook changed'}
   $add='if(ent->s.weapon==WP_BLASTER){REPORT("SPEED_IMPACT %d %d %d %s %.1f %.1f %.1f\n",level.time,ent->s.number,trace->entityNum,g_entities[trace->entityNum].classname?g_entities[trace->entityNum].classname:"-",trace->endpos[0],trace->endpos[1],trace->endpos[2]);}'
   $text=$text.Insert($pos,$add.Replace('REPORT',$fn)+[Environment]::NewLine)
  }elseif($name -eq 'g_trigger'){
   $old='G_UseTargets (ent, ent->activator);'
   $at=$text.IndexOf($old)
   if($at -lt 0 -or $at -ne $text.LastIndexOf($old)){throw 'Missing or ambiguous multi-trigger dispatch'}
   $fn=if($sp){'gi.Printf'}else{'Com_Printf'}
   $add='if (ent->target && ent->activator) { gentity_t *a=ent->activator; REPORT("SPEED_DISPATCH %d %d %s %d %s %s %d %d\n",level.time,ent->s.number,ent->target,a->s.number,a->NPC_type?a->NPC_type:"-",a->script_targetname?a->script_targetname:(a->targetname?a->targetname:"-"),a->enemy?a->enemy->s.number:-1,a->health); }'
   $text=$text.Insert($at,$add.Replace('REPORT',$fn)+[Environment]::NewLine)
  }elseif($name -eq 'g_combat'){
   $old='targ->health = targ->health - take;'
   if(!$text.Contains($old)){throw 'no damage hook'}
   $fn=if($sp){'gi.Printf'}else{'Com_Printf'}
   $add='if (targ->NPC && targ->client && targ->health>0 && take && ((targ->NPC_type && !Q_stricmp(targ->NPC_type,"rax")) || (targ->targetname && !Q_stricmpn(targ->targetname,"jail",4)) || (targ->script_targetname && !Q_stricmpn(targ->script_targetname,"jail",4)))) { REPORT("SPEED_HIT %d %d %d %d %d %d %d %d %d %s %s\n",level.time,targ->s.number,targ->health,take,damage,mod,dflags,attacker?attacker->s.number:-1,attacker&&attacker->client?attacker->client->ps.weapon:-1,attacker&&attacker->NPC_type?attacker->NPC_type:"-",inflictor&&inflictor->classname?inflictor->classname:"-"); }'
   $add+=' if(!targ->s.number && targ->client){REPORT("SPEED_SHIELD %d %d %d %d %d %d %s\n",level.time,damage,asave,take,targ->client->ps.stats[STAT_ARMOR],mod,attacker&&attacker->NPC_type?attacker->NPC_type:"-");}'
   $add+=' if(!targ->s.number && take){REPORT("SPEED_WOUND %d %d %d %d %d %s %s\n",level.time,targ->health,take,mod,attacker?attacker->s.number:-1,attacker&&attacker->NPC_type?attacker->NPC_type:"-",inflictor&&inflictor->classname?inflictor->classname:"-");}'
   $text=$text.Replace($old,$add.Replace('REPORT',$fn)+"`n`t`t"+$old)
  }elseif($name -eq 'NPC_spawn'){
   $hook='client->ps.stats[STAT_MAX_HEALTH] = ent->NPC->stats.health;'
   if($text.Split($hook,[StringSplitOptions]::None).Length -ne 2){throw 'Missing unique spawn hook'}
   $fn=if($sp){'gi.Printf'}else{'Com_Printf'}
   $text=$text.Replace($hook,$hook+' if (ent->NPC_type) '+$fn+'("QA_SPAWN_HP %d %d %s %d\n",level.time,ent->s.number,ent->NPC_type,client->pers.maxHealth);')
  }elseif($name -eq 'g_active'){
   $a=if($sp){'void ClientThink_real( gentity_t *ent, usercmd_t *ucmd )'}else{'void ClientThink_real_GProfBody( gentity_t *ent ) {'}
   $b=if($sp){'qboolean	inSpinFlipAttack = PM_AdjustAnglesForSpinningFlip( ent, ucmd, qfalse );'}else{'ucmd = &ent->client->pers.cmd;'}
   if($sp){$b=[regex]::Match($text,'(?m)^\tent->client->usercmd = \*ucmd;').Value}
   if(!$b -or !$text.Contains($b) -or !$text.Contains($a)){throw 'Missing input sampling point'}
   $header='#define QA_FILE "'+($out.Replace('\','/'))+'/inputs.txt"'+"`n"+'#include "speed-input.h"'+"`n"
   if($TraceEscort){$header="#define QA_ESCORT 1`n"+$header}
   if($Sites){$header=$header.Replace('speed-input.h','trigger-input.h')}
   $text=$text.Replace($a,$header+$a)
   if($sp){$text=$text.Insert($text.LastIndexOf($b),"`tif(ent->s.number == 0) Speed_Input(ent,ucmd,in_camera);`n")}
   else{$text=$text.Replace($b,$b+"`nif(ent->s.number == 0 && level.gametype == GT_SINGLE_PLAYER) Speed_Input(ent,ucmd,G_CampaignInCamera() || G_CampaignMenuActive());")}
  }else{
   $marker='void target_level_change_use(gentity_t *self, gentity_t *other, gentity_t *activator)'
   if(!$text.Contains($marker)){throw 'Missing map transition hook'}
   $at=$text.IndexOf('{',$text.IndexOf($marker))+1
   $fn=if($sp){'gi.Printf'}else{'Com_Printf'}
   $text=$text.Insert($at,"`n"+$fn+'("SPEED_EXIT %s %d %s\n",level.mapname,level.time,self->message?self->message:"-");'+"`n")
  }
  [IO.File]::WriteAllText("$out\$name.$ext",$text,[Text.Encoding]::Latin1)
  [IO.File]::WriteAllText("$out\$name.rsp",$cmd)
  & cl.exe "@$out\$name.rsp"
  if($LASTEXITCODE){throw "Compiler failed for $name"}
  $pattern=[regex]::Escape("$target.dir\Release\$name.obj")
  if(([regex]::Matches($l,$pattern,'IgnoreCase')).Count -ne 1){throw "Expected one input for $name"}
  $l=$l -replace $pattern,('"'+$out+'\'+$name+'.obj"')
 }
 [IO.File]::WriteAllText("$out\link.rsp",$l)
 & link.exe "@$out\link.rsp"
 if($LASTEXITCODE){throw 'Link failed'}
 Get-FileHash "$out\$target.$suffix"
 if($Sites -and !$Client -and !$sp){
  & "$PSScriptRoot\Build-SpeedProbe.ps1" -Source $Source -Build $Build -Destination $Destination -Engine nic -Sites $Sites -Client
 }
}finally{Pop-Location}
