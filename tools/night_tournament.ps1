# Night tournament: runs the three max-bots servers from the Steam install one after another
# (the .bat files in GameData), each for a full Naboo Theed -> SWTOR Korriban map cycle, with a
# spectating client, and records a 2-minute MP4 of bot combat on every map.
#   night_tournament.ps1 [-DryRun]      (-DryRun: first server only, first map only, 20 s clip)
# Output: <work>\night_tournament_<date>\  <n>_<system>_<m>_<map>.mp4, plus a log and a summary.
param(
    [switch]$DryRun,
    [string]$Name = "night_tournament",   # output folder prefix
    [switch]$Uncapped,     # client com_maxfps 0
    [switch]$FullGames,    # record each map from the client entering it until the next map loads
    [switch]$ShadowPlay,   # record with NVIDIA ShadowPlay (Alt+F9, the user's own NVIDIA App settings) instead of ffmpeg
    [int]$RecordAfterSec = 240,     # wait after a map has loaded before recording
    [int]$ClipSec = 120,
    [int]$ServerTimeoutMin = 75
)
$ErrorActionPreference = "Stop"
$G = "C:\Program Files (x86)\Steam\steamapps\common\Jedi Academy\GameData"
$W = "E:\jedi academy modding archive\TaystJK_AI_Claude_Code_improvements"
$ffmpeg = (Get-ChildItem "$W\external_tools\ffmpeg" -Recurse -Filter ffmpeg.exe | Select-Object -First 1).FullName
if (-not $ffmpeg) { throw "ffmpeg.exe not found under external_tools\ffmpeg" }
$out = Join-Path $W ($Name + "_" + (Get-Date -Format "yyyy-MM-dd") + $(if ($DryRun) { "_dryrun" } else { "" }))
New-Item -ItemType Directory -Force $out | Out-Null
$logf = Join-Path $out "night_log.txt"
function Log($m) { $l = "{0}  {1}" -f (Get-Date -Format "HH:mm:ss"), $m; Add-Content -Path $logf -Value $l; $l }

# Full-game recording with sound: the window is captured by ffmpeg (60 fps, NVENC) and the game client's
# own audio by LoopbackCapture.exe (Windows process loopback, so other sounds on the PC are left out).
# Both note their real start time; when the map ends they are joined with that offset into one MP4.
$loopback = Join-Path $W "tools\loopback_capture\LoopbackCapture.exe"
$inv = [Globalization.CultureInfo]::InvariantCulture
# the user's own ShadowPlay "record" hotkey (NVIDIA App settings), default Alt+F9
function Get-RecordHotkey {
    $k = "HKCU:\Software\NVIDIA Corporation\Global\ShadowPlay\NVSPCAPS"
    try {
        $p = Get-ItemProperty $k -ErrorAction Stop
        $n = [BitConverter]::ToInt32($p.ManualHKeyCount, 0)
        $keys = @(); for ($i = 0; $i -lt $n; $i++) { $keys += [byte]($p.("ManualHKey$i")[0]) }
        if ($keys.Count -gt 0) { return $keys }
    } catch {}
    return @([byte]0x12, [byte]0x78)
}
$recordKeys = Get-RecordHotkey
function Send-AltF9($hwnd) {
    [void][Night.Win]::ShowWindow($hwnd, 9); [void][Night.Win]::SetForegroundWindow($hwnd); Start-Sleep -Milliseconds 700
    foreach ($vk in $recordKeys) { [Night.Win]::keybd_event($vk, 0, 0, [UIntPtr]::Zero); Start-Sleep -Milliseconds 60 }
    Start-Sleep -Milliseconds 80
    for ($i = $recordKeys.Count - 1; $i -ge 0; $i--) { [Night.Win]::keybd_event($recordKeys[$i], 0, 2, [UIntPtr]::Zero); Start-Sleep -Milliseconds 60 }
}
function Start-Recording($file, $name, $x, $y, $w, $h, $clientPid) {
    if ($ShadowPlay) {
        $hwnd = (Get-Process -Id $clientPid).MainWindowHandle
        Send-AltF9 $hwnd
        return @{ shadow = $true; hwnd = $hwnd; file = $file; name = $name; t = Get-Date; aStart = "ShadowPlay"; proc = (Get-Process -Id $clientPid); k = -1 }
    }
    $base = [IO.Path]::ChangeExtension($file, $null).TrimEnd('.')
    $vfile = "$base.video.mp4"; $afile = "$base.audio.f32"; $report = "$base.video_report.log"
    $apsi = New-Object Diagnostics.ProcessStartInfo -ArgumentList $loopback, "-pid $clientPid"
    $apsi.UseShellExecute = $false; $apsi.RedirectStandardOutput = $true; $apsi.RedirectStandardError = $true; $apsi.CreateNoWindow = $true
    $aproc = [Diagnostics.Process]::Start($apsi)
    $null = $aproc.StandardError.ReadLine()
    $aStart = [double]::Parse(($aproc.StandardError.ReadLine() -split ' ')[1], $inv)
    $afs = [IO.File]::Create($afile)
    $acopy = $aproc.StandardOutput.BaseStream.CopyToAsync($afs)
    $vpsi = New-Object Diagnostics.ProcessStartInfo -ArgumentList $ffmpeg, ("-hide_banner -nostats -loglevel info -y -f gdigrab -framerate 60 -offset_x $x -offset_y $y -video_size ${w}x${h} -draw_mouse 0 -i desktop -t 2400 " +
        "-c:v h264_nvenc -preset p5 -rc vbr -cq 21 -b:v 16M -maxrate 30M -pix_fmt yuv420p -movflags +frag_keyframe+empty_moov+default_base_moof `"$vfile`"")
    $vpsi.UseShellExecute = $false; $vpsi.RedirectStandardInput = $true; $vpsi.RedirectStandardError = $true; $vpsi.CreateNoWindow = $true
    $vpsi.EnvironmentVariables["FFREPORT"] = "file=" + ($report -replace '\\', '/' -replace ':', '\:') + ":level=32"
    $vproc = [Diagnostics.Process]::Start($vpsi)
    $null = $vproc.StandardError.ReadToEndAsync()
    return @{ proc = $vproc; aproc = $aproc; afs = $afs; acopy = $acopy; aStart = $aStart; file = $file; name = $name; vfile = $vfile; afile = $afile; report = $report; t = Get-Date; k = -1 }
}
function Stop-Recording($rec) {
    if ($rec.shadow) {
        if (-not $rec.proc.HasExited) { Send-AltF9 $rec.hwnd } else { Log "client gone before ShadowPlay stop: $($rec.name) (ShadowPlay stops its recording when the game closes)" }
        Start-Sleep 8
        $new = Get-ChildItem ([Environment]::GetFolderPath("MyVideos")) -Recurse -Filter *.mp4 -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $rec.t } | Sort-Object LastWriteTime | Select-Object -Last 1
        $where = if ($new) { "{0} ({1:n0} MB)" -f $new.FullName, ($new.Length / 1MB) } else { "file not found under Videos; check the NVIDIA App gallery" }
        Log ("ShadowPlay recording {0}: {1:n1} min, {2}" -f $rec.name, ((Get-Date) - $rec.t).TotalMinutes, $where)
        Add-Content (Join-Path $out "recordings.txt") ("{0}`t{1:HH:mm:ss}-{2:HH:mm:ss}`t{3}" -f $rec.name, $rec.t, (Get-Date), $where)
        return
    }
    if (-not $rec.proc.HasExited) { try { $rec.proc.StandardInput.Write("q"); $rec.proc.StandardInput.Flush() } catch {}; if (-not $rec.proc.WaitForExit(60000)) { $rec.proc.Kill() } }
    if (-not $rec.aproc.HasExited) { $rec.aproc.Kill(); $null = $rec.aproc.WaitForExit(10000) }
    try { $null = $rec.acopy.Wait(10000) } catch {}
    $rec.afs.Close()
    $minutes = ((Get-Date) - $rec.t).TotalMinutes
    $vs = Select-String -Path $rec.report -Pattern "start: ([0-9.]+)" -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $vs -or -not (Test-Path $rec.vfile)) { Log "recording failed: $($rec.name) (no video start time)"; return }
    $off = $rec.aStart - [double]::Parse($vs.Matches[0].Groups[1].Value, $inv)
    $offArg = if ($off -ge 0) { "-itsoffset " + $off.ToString("F3", $inv) } else { "-ss " + (-$off).ToString("F3", $inv) }
    $mux = Start-Process $ffmpeg -ArgumentList ("-hide_banner -loglevel error -y -i `"$($rec.vfile)`" $offArg -f f32le -ar 48000 -ac 2 -i `"$($rec.afile)`" " +
        "-map 0:v -map 1:a -c:v copy -c:a aac -b:a 192k -shortest -movflags +faststart `"$($rec.file)`"") -PassThru -NoNewWindow -Wait
    if ($mux.ExitCode -eq 0 -and (Test-Path $rec.file)) {
        Remove-Item $rec.vfile, $rec.afile, $rec.report -Force -ErrorAction SilentlyContinue
        Log ("recording done: {0} ({1:n1} min, {2:n0} MB, sound offset {3:n3} s)" -f $rec.name, $minutes, ((Get-Item $rec.file).Length / 1MB), $off)
    } else {
        Log "joining picture and sound failed for $($rec.name) (ffmpeg exit $($mux.ExitCode)); the separate video and audio files are kept"
    }
}

# keep the display and the system awake while this script runs (no power setting is changed)
Add-Type -Namespace Night -Name Power -MemberDefinition '[DllImport("kernel32.dll")] public static extern uint SetThreadExecutionState(uint esFlags);'
[void][Night.Power]::SetThreadExecutionState([uint32]2147483651)   # ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED

Add-Type -Namespace Night -Name Win -MemberDefinition @'
[DllImport("user32.dll")] public static extern bool GetWindowRect(System.IntPtr h, out RECT r);
[DllImport("user32.dll")] public static extern bool GetClientRect(System.IntPtr h, out RECT r);
[DllImport("user32.dll")] public static extern bool ClientToScreen(System.IntPtr h, ref POINT p);
[DllImport("user32.dll")] public static extern bool SetForegroundWindow(System.IntPtr h);
[DllImport("user32.dll")] public static extern bool ShowWindow(System.IntPtr h, int c);
[DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, System.UIntPtr extra);
public struct RECT { public int Left, Top, Right, Bottom; }
public struct POINT { public int X, Y; }
'@

# the client: the user's own settings, copied, so the run does not change them
$clientHome = Join-Path $out "clienthome"
New-Item -ItemType Directory -Force "$clientHome\nicjk" | Out-Null
Copy-Item "$G\nicjk\nicjk.cfg" "$clientHome\nicjk\nicjk.cfg" -Force
# frame-paced: the client joins at 125 fps (uncapped, the waits would pass in a second and the menu
# close would cancel the map load); with -Uncapped it lifts the cap only once it is spectating
$uncap = if ($Uncapped) { "set com_maxfps 0; " } else { "" }
$followWait = if ($Uncapped) { 2500 } else { 1500 }
$spec = "set nt_join `"wait 1500; team s; wait 300; togglemenu; wait 200; ${uncap}vstr nt_follow`"`r`n" +
        "set nt_follow `"follownext; wait $followWait; vstr nt_follow`"`r`n" +
        "vstr nt_join`r`n"
Set-Content -Encoding ascii "$clientHome\nicjk\night_spectate.cfg" $spec

$servers = @(
    @{ n = 1; tag = "BaseJKA";   bat = "nicjkded.x86_64_basejka_Max_bots.bat" },
    @{ n = 2; tag = "MB2block";  bat = "nicjkded.x86_64_mb2block_Max_bots.bat" },
    @{ n = 3; tag = "JK2_102";   bat = "nicjkded.x86_64_jk2_1.02_Max_bots.bat" }
)
if ($DryRun) { $servers = @($servers[0]); $ClipSec = 20; $RecordAfterSec = 60 }
$gamesLog = "$G\nicjk\games.log"
$summary = @()

foreach ($s in $servers) {
    Log "=== server $($s.n) $($s.tag): $($s.bat)"
    # the server cfgs archive their cvars (seta) into nicjk_server.cfg; put the user's file back afterwards
    Copy-Item "$G\nicjk\nicjk_server.cfg" "$out\nicjk_server.cfg.before_$($s.tag)" -Force
    $logPos = if (Test-Path $gamesLog) { (Get-Item $gamesLog).Length } else { 0 }
    $t0 = Get-Date
    # the .bat's own command line (exe + arguments), started directly: "cmd /c x.bat" exits at once here
    $line = (Get-Content (Join-Path $G $s.bat) | Where-Object { $_.Trim() -and $_ -notmatch '^\s*(@?echo|rem|::)' } | Select-Object -First 1).Trim()
    if ($line -notmatch '^"?([^" ]+\.exe)"?\s*(.*)$') { Log "cannot read $($s.bat): $line"; continue }
    $cmd = $null
    $srv = Start-Process (Join-Path $G $Matches[1]) -ArgumentList $Matches[2] -WorkingDirectory $G -PassThru -WindowStyle Minimized
    Start-Sleep 5
    if ($srv.HasExited) { Log "server did not start (exit $($srv.ExitCode))"; continue }
    Log "server pid $($srv.Id)"

    $client = $null; $maps = @(); $recorded = @{}; $done = $false; $cgameInits = @(); $rec = $null
    $clientLog = Join-Path $clientHome "nicjk\qconsole.log"; Remove-Item $clientLog -ErrorAction SilentlyContinue
    while (-not $done) {
        Start-Sleep 5
        if ($srv.HasExited) { Log "server exited by itself (code $($srv.ExitCode))"; break }
        if (((Get-Date) - $t0).TotalMinutes -gt $ServerTimeoutMin) { Log "timeout after $ServerTimeoutMin min"; break }
        # new games.log lines
        $len = (Get-Item $gamesLog).Length
        if ($len -gt $logPos) {
            $fs = [IO.File]::Open($gamesLog, 'Open', 'Read', 'ReadWrite'); [void]$fs.Seek($logPos, 'Begin')
            $sr = New-Object IO.StreamReader($fs); $txt = $sr.ReadToEnd(); $sr.Close(); $logPos = $len
            foreach ($m in [regex]::Matches($txt, '\\mapname\\([^\\]+)')) {
                $maps += [pscustomobject]@{ map = $m.Groups[1].Value; t = Get-Date }
                Log "map loaded: $($m.Groups[1].Value) (load $($maps.Count))"
            }
        }
        if ($maps.Count -ge 1 -and -not $client) {
            Start-Sleep 20
            $cArgs = "+set fs_homepath `"$clientHome`" +set fs_game nicjk +set net_port 29071 +set r_fullscreen 0 +set r_mode -1 " +
                "+set r_customwidth 1920 +set r_customheight 1080 +set r_noborder 0 +set cg_drawFPS 1 +set cg_drawFPSGraph 1 +set cg_drawTimer 1 " +
                "+set cl_chatBubbleUnfocused 0 +set cl_chatBubbleSelf 0 +set forcepowers 0-1-000000000000000000 " +
                "+set cl_discordRichPresence 0 +set snd_mute_losefocus 0 " +
                "+set com_maxfps 125 +set logfile 2 +connect 127.0.0.1 +exec night_spectate.cfg"
            $client = Start-Process "$G\nicjk.x86_64.exe" -ArgumentList $cArgs -WorkingDirectory $G -PassThru
            Log "client pid $($client.Id)"
        }
        if ($client -and $client.HasExited) { Log "client exited (code $($client.ExitCode)); restarting it"; $client = $null; continue }
        # when the client has entered each map (its cgame started)
        if (Test-Path $clientLog) { $n = @(Select-String -Path $clientLog -Pattern "CL_InitCGame:").Count; while ($cgameInits.Count -lt $n) { $cgameInits += Get-Date; Log "client entered map (cgame load $($cgameInits.Count))" } }
        if ($FullGames) {
            # stop the running recording once the next map has loaded (the old map's end and scoreboard are in it)
            if ($rec -and ($maps.Count -gt $rec.k + 1 -or $rec.proc.HasExited -or ($DryRun -and ((Get-Date) - $rec.t).TotalSeconds -ge 30))) {
                Stop-Recording $rec
                $recorded[$rec.k] = $true; $rec = $null
                if ($DryRun) { $done = $true; continue }
            }
            # start recording the current map as soon as the client is in it
            $k = $maps.Count - 1
            if (-not $rec -and $k -ge 0 -and $k -lt 2 -and -not $recorded.ContainsKey($k) -and $client -and $cgameInits.Count -ge $k + 1) {
                $client.Refresh(); $h = $client.MainWindowHandle
                if ($h -ne [IntPtr]::Zero) {
                    [void][Night.Win]::ShowWindow($h, 9); [void][Night.Win]::SetForegroundWindow($h); Start-Sleep 1
                    $r = New-Object Night.Win+RECT; [void][Night.Win]::GetClientRect($h, [ref]$r)
                    $p = New-Object Night.Win+POINT; [void][Night.Win]::ClientToScreen($h, [ref]$p)
                    $wdt = ($r.Right - $r.Left) - (($r.Right - $r.Left) % 2); $hgt = ($r.Bottom - $r.Top) - (($r.Bottom - $r.Top) % 2)
                    $name = "{0}_{1}_{2}_{3}_full.mp4" -f $s.n, $s.tag, ($k + 1), $maps[$k].map
                    $file = Join-Path $out $name
                    $rec = Start-Recording $file $name $p.X $p.Y $wdt $hgt $client.Id
                    $rec.k = $k
                    Log "recording $name (full map, ${wdt}x${hgt} at $($p.X),$($p.Y), sound of client pid $($client.Id), audio start $($rec.aStart))"
                }
            }
            if ($maps.Count -ge 3 -and -not $rec) { Log "map cycle complete"; $done = $true }
            continue
        }        # record each map once: RecordAfterSec after the server loaded it, and at least 60 s after the client entered it
        for ($k = 0; $k -lt [Math]::Min($maps.Count, 2); $k++) {
            if ($recorded.ContainsKey($k)) { continue }
            if (((Get-Date) - $maps[$k].t).TotalSeconds -lt $RecordAfterSec -or -not $client) { continue }
            if ($cgameInits.Count -le $k -or ((Get-Date) - $cgameInits[$k]).TotalSeconds -lt 60) { continue }
            $client.Refresh(); $h = $client.MainWindowHandle
            if ($h -eq [IntPtr]::Zero) { continue }
            [void][Night.Win]::ShowWindow($h, 9); [void][Night.Win]::SetForegroundWindow($h); Start-Sleep 1
            $r = New-Object Night.Win+RECT; [void][Night.Win]::GetClientRect($h, [ref]$r)
            $p = New-Object Night.Win+POINT; [void][Night.Win]::ClientToScreen($h, [ref]$p)
            $wdt = ($r.Right - $r.Left) - (($r.Right - $r.Left) % 2); $hgt = ($r.Bottom - $r.Top) - (($r.Bottom - $r.Top) % 2)
            $name = "{0}_{1}_{2}_{3}.mp4" -f $s.n, $s.tag, ($k + 1), $maps[$k].map
            $file = Join-Path $out $name
            Log "recording $name ($ClipSec s, ${wdt}x${hgt} at $($p.X),$($p.Y))"
            $ff = Start-Process $ffmpeg -ArgumentList "-hide_banner -loglevel error -y -f gdigrab -framerate 60 -offset_x $($p.X) -offset_y $($p.Y) -video_size ${wdt}x${hgt} -draw_mouse 0 -i desktop -t $ClipSec -c:v h264_nvenc -preset p5 -rc vbr -cq 21 -b:v 16M -maxrate 30M -pix_fmt yuv420p -movflags +faststart `"$file`"" -PassThru -NoNewWindow -RedirectStandardError (Join-Path $out "ffmpeg_$($s.n)_$($k+1).err.txt")
            $null = $ff.WaitForExit(($ClipSec + 60) * 1000); if (-not $ff.HasExited) { Stop-Process -Id $ff.Id -Force }
            $recorded[$k] = $true
            $sz = if (Test-Path $file) { (Get-Item $file).Length / 1MB } else { 0 }
            Log ("clip done: {0} ({1:n0} MB, ffmpeg exit {2})" -f $name, $sz, $ff.ExitCode)
            if ($DryRun) { $done = $true; break }
        }
        # the cycle is complete when the third map load (Naboo again) starts
        if ($maps.Count -ge 3) { Log "map cycle complete"; $done = $true }
    }
    if ($rec) { Log "stopping the recording at the end: $($rec.name)"; Stop-Recording $rec; $rec = $null }
    foreach ($pp in @($client, $srv)) { if ($pp -and -not $pp.HasExited) { Stop-Process -Id $pp.Id -Force; $null = $pp.WaitForExit(15000) } }
    if ($cmd -and -not $cmd.HasExited) { Stop-Process -Id $cmd.Id -Force }
    Start-Sleep 3
    Copy-Item "$out\nicjk_server.cfg.before_$($s.tag)" "$G\nicjk\nicjk_server.cfg" -Force
    Log ("server $($s.tag) stopped after {0:n0} min; nicjk_server.cfg restored" -f ((Get-Date) - $t0).TotalMinutes)
    $summary += "{0} {1}: map loads {2} ({3}); clips {4}" -f $s.n, $s.tag, $maps.Count, (($maps | ForEach-Object map) -join " > "), $recorded.Count
}
$summary | Set-Content (Join-Path $out "summary.txt")
Log "ALL DONE"; $summary
[void][Night.Power]::SetThreadExecutionState([uint32]2147483648)



