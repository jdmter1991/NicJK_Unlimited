# Smoke test of the three max-bots servers (base JKA, MB2 manual block, JK2 1.02) from the Steam install:
# each server runs with its 31 bots for -Minutes, a client joins and spectates, then both are stopped and
# the logs are checked for errors, crashes and that the bots fought (kills in games.log).
# Server and client use their own home folders, so the user's cfgs are not changed.
param(
    [string]$G = "C:\Program Files (x86)\Steam\steamapps\common\Jedi Academy\GameData",
    [int]$Minutes = 8,
    [string[]]$Only = @(),
    [string]$Suffix = "Max_bots"   # bat set: Max_bots (bots_mixed_max.cfg) or bots_mixed (bots_mixed.cfg)
)
$ErrorActionPreference = "Stop"
$W = Split-Path $PSScriptRoot
$out = Join-Path $W ("smoke_test_" + (Get-Date -Format "yyyy-MM-dd_HHmm"))
New-Item -ItemType Directory -Force $out | Out-Null
function Log($m) { $l = "{0:HH:mm:ss} {1}" -f (Get-Date), $m; Write-Host $l; Add-Content (Join-Path $out "log.txt") $l }

$servers = @(
    @{ tag = "BaseJKA";  bat = "nicjkded.x86_64_basejka_$Suffix.bat" },
    @{ tag = "MB2block"; bat = "nicjkded.x86_64_mb2block_$Suffix.bat" },
    @{ tag = "JK2_102";  bat = "nicjkded.x86_64_jk2_1.02_$Suffix.bat" }
)
if ($Only) { $servers = $servers | Where-Object { $Only -contains $_.tag } }
$results = @()
foreach ($s in $servers) {
    $sh = Join-Path $out "server_$($s.tag)"; $ch = Join-Path $out "client_$($s.tag)"
    New-Item -ItemType Directory -Force "$sh\nicjk", "$ch\nicjk" | Out-Null
    Copy-Item "$G\nicjk\nicjk.cfg" "$ch\nicjk\nicjk.cfg"
    Set-Content -Encoding ascii "$ch\nicjk\smoke_spec.cfg" ("set sm_join `"wait 1500; team s; wait 300; togglemenu; wait 200; set com_maxfps 0; vstr sm_follow`"`r`n" +
        "set sm_follow `"follownext; wait 2500; vstr sm_follow`"`r`nvstr sm_join`r`n")
    $line = (Get-Content (Join-Path $G $s.bat) | Where-Object { $_.Trim() -and $_ -notmatch '^\s*(@?echo|rem|::)' } | Select-Object -First 1).Trim()
    if ($line -notmatch '^"?([^" ]+\.exe)"?\s*(.*)$') { Log "cannot read $($s.bat)"; continue }
    $sArgs = "+set fs_homepath `"$sh`" +set logfile 2 +set g_log games.log " + $Matches[2]
    Log "=== $($s.tag): $($Matches[1]) $sArgs"
    $t0 = Get-Date
    $srv = Start-Process (Join-Path $G $Matches[1]) -ArgumentList $sArgs -WorkingDirectory $G -PassThru -WindowStyle Minimized
    $sLog = "$sh\nicjk\qconsole.log"; $gLog = "$sh\nicjk\games.log"; $cLog = "$ch\nicjk\qconsole.log"
    $client = $null; $clientStarts = 0; $note = ""
    while (((Get-Date) - $t0).TotalMinutes -lt $Minutes) {
        Start-Sleep 5
        if ($srv.HasExited) { $note = "server exited by itself (code $($srv.ExitCode))"; Log $note; break }
        if (-not $client -and (Test-Path $gLog) -and (Select-String -Path $gLog -Pattern 'InitGame' -Quiet)) {
            Start-Sleep 15
            $cArgs = "+set fs_homepath `"$ch`" +set fs_game nicjk +set net_port 29071 +set r_fullscreen 0 +set r_mode -1 +set r_customwidth 1920 " +
                "+set r_customheight 1080 +set cg_drawFPS 1 +set cl_chatBubbleUnfocused 0 +set cl_chatBubbleSelf 0 +set forcepowers 0-1-000000000000000000 " +
                "+set cl_discordRichPresence 0 +set com_maxfps 125 +set logfile 2 +connect 127.0.0.1 +exec smoke_spec.cfg"
            $client = Start-Process "$G\nicjk.x86_64.exe" -ArgumentList $cArgs -WorkingDirectory $G -PassThru; $clientStarts++
            Log "client pid $($client.Id)"
        }
        if ($client -and $client.HasExited) { $note += "client exited (code $($client.ExitCode)); "; Log "client exited (code $($client.ExitCode))"; $client = $null }
    }
    foreach ($pp in @($client, $srv)) { if ($pp -and -not $pp.HasExited) { Stop-Process -Id $pp.Id -Force; $null = $pp.WaitForExit(15000) } }
    Start-Sleep 3
    $kills = if (Test-Path $gLog) { @(Select-String -Path $gLog -Pattern '^\s*\d+:\d+ Kill:').Count } else { 0 }
    $maps = if (Test-Path $gLog) { (@(Select-String -Path $gLog -Pattern '\\mapname\\([^\\]+)' -AllMatches | ForEach-Object { $_.Matches[0].Groups[1].Value })) -join ' > ' } else { '' }
    $bad = 'ERROR|Exception|crash|out of|overflow|Hunk_|Z_Malloc|G2SLOTS|WARNING: .*G2|MAX_|exceeded|Sys_Error'
    $sErr = if (Test-Path $sLog) { @(Select-String -Path $sLog -Pattern $bad | ForEach-Object { $_.Line.Trim() } | Group-Object | ForEach-Object { "{0}x {1}" -f $_.Count, $_.Name }) } else { @("no server log") }
    $cErr = if (Test-Path $cLog) { @(Select-String -Path $cLog -Pattern $bad | ForEach-Object { $_.Line.Trim() } | Group-Object | ForEach-Object { "{0}x {1}" -f $_.Count, $_.Name }) } else { @("no client log") }
    $cg = if (Test-Path $cLog) { (@(Select-String -Path $cLog -Pattern 'CL_InitCGame:\s*([\d.]+)' | ForEach-Object { $_.Matches[0].Groups[1].Value })) -join ', ' } else { '' }
    $bots = if (Test-Path $gLog) { @(Select-String -Path $gLog -Pattern 'ClientBegin:' ).Count } else { 0 }
    Log "$($s.tag): maps [$maps], client joins $clientStarts, cgame load s [$cg], ClientBegin $bots, kills $kills; $note"
    Log "  server log flags: $($sErr.Count)"; $sErr | Select-Object -First 15 | ForEach-Object { Log "    S $_" }
    Log "  client log flags: $($cErr.Count)"; $cErr | Select-Object -First 15 | ForEach-Object { Log "    C $_" }
    $results += [pscustomobject]@{ server = $s.tag; maps = $maps; kills = $kills; begins = $bots; cgame_s = $cg; server_flags = $sErr.Count; client_flags = $cErr.Count; note = $note }
}
$results | Format-Table -AutoSize | Out-String | Tee-Object (Join-Path $out "summary.txt")
