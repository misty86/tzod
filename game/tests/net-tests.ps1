# Network regression tests: several game instances on this PC, then a verdict per test.
#
#   powershell -ExecutionPolicy Bypass -File game\tests\net-tests.ps1 [-Build build-netdbg] [-Tests a,b] [-Port 1946]
#
# Build: a build directory under game\ (build - release, build-netdbg - with per-frame checksums;
#        only netdbg logs positions, so only there the tests compare the players' worlds frame by frame).
# Every test records the host's and the clients' games (--record) and replays them (--replay):
# the replay must reach the same world checksums. Recordings in game\tests\replays matching the
# build flavour (*.release.tzrec / *.netdbg.tzrec) are replayed too: they catch any change of the
# game's behaviour. Make a new one with -Tests record-golden.
# The instances use UDP port 1946 by default (1945 may be taken by a tunnel such as Porthole).
param(
  [string]$Build = 'build-netdbg',
  [string[]]$Tests = @('bad-network', 'freeze', 'host-window', 'rejoin', 'restart', 'golden'),
  [int]$Port = 1946,
  [string]$Map = 'dm1', # the map of the network games (golden replays are recorded on dm1)
  [switch]$KeepWork
)

$ErrorActionPreference = 'Stop'
$Tests = @($Tests | ForEach-Object { $_ -split ',' } | Where-Object { $_ }) # "-Tests a,b" comes as one string with -File
$game = (Resolve-Path "$PSScriptRoot\..").Path
$exe = "$game\$Build\bin\tank.exe"
if (-not (Test-Path $exe)) { throw "no $exe - build it first" }
$flavour = if ($Build -match 'netdbg') { 'netdbg' } else { 'release' }
$work = Join-Path $env:TEMP ("tzod-tests-" + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory $work | Out-Null

Add-Type -Namespace TzodTests -Name Native -MemberDefinition '[DllImport("ntdll.dll")] public static extern int NtSuspendProcess(IntPtr h); [DllImport("ntdll.dll")] public static extern int NtResumeProcess(IntPtr h); [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr w, uint m, IntPtr wp, IntPtr lp);' -ErrorAction SilentlyContinue

$script:results = @()
function Pass($test, $what) { $script:results += [pscustomobject]@{ Test = $test; Result = 'PASS'; Detail = $what } }
function Fail($test, $what) { $script:results += [pscustomobject]@{ Test = $test; Result = 'FAIL'; Detail = $what } }
function Check($test, [bool]$ok, $what) { if ($ok) { Pass $test $what } else { Fail $test $what } }

function New-Config($name, $nick, $team, $minutes = 0) {
  $f = "$work\$name.cfg"
  @"
cl_playerinfo = { nick = "$nick", team = $team, platform_class = "default", profile = "", skin = "" };
cl_fraglimit = 0;
cl_timelimit = $minutes;
cl_autolatency = true;
r_askformode = false;
r_fullscreen = false;
r_width = 640;
r_height = 480;
s_volume = -10000;
s_musicvolume = -10000;
sv_port = $Port;
ui_showmsg = true;
"@ | Set-Content $f -Encoding ascii
  $f
}

function Start-Game($name, $arguments) {
  Start-Process -FilePath $exe -WorkingDirectory $game -PassThru `
    -ArgumentList "--config `"$work\$name.cfg`" --log `"$work\$name.log`" --minimized $arguments"
}

function Stop-All($procs) {
  foreach ($p in $procs) { if ($p -and -not $p.HasExited) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue } }
  Start-Sleep -Milliseconds 700
}

function Get-Log($name) { if (Test-Path "$work\$name.log") { Get-Content "$work\$name.log" } else { @() } }

# netdbg logs every 30 frames: "frame N (t=... ms): <nick> at (x, y)"
function Get-Positions($name) {
  $map = @{}
  foreach ($l in (Get-Log $name)) {
    if ($l -match '^frame (\d+) \(t=\d+ ms\): (.*)$') { $map["$($Matches[1]) $($Matches[2])"] = $true }
  }
  $map
}

# the same frame of the same epoch must look the same; compares the lines both logs have
function Compare-Worlds($test, $a, $b) {
  if ('netdbg' -ne $flavour) { return }
  $pa = Get-Positions $a; $pb = Get-Positions $b
  if ($pb.Count -eq 0) { Fail $test "$b logged no positions"; return }
  $framesA = @{}; foreach ($k in $pa.Keys) { $framesA[$k.Split(' ')[0]] = $true }
  $common = 0; $differ = 0
  foreach ($k in $pb.Keys) {
    if (-not $framesA.ContainsKey($k.Split(' ')[0])) { continue }
    if ($pa.ContainsKey($k)) { $common++ } else { $differ++ }
  }
  Check $test ($common -gt 0 -and $differ -eq 0) "$b vs ${a}: $common positions match, $differ differ"
}

function Check-Logs($test, $names) {
  foreach ($n in $names) {
    $bad = Get-Log $n | Select-String -Pattern 'sync error|protocol error|checksums differ' | Select-Object -First 1
    Check $test (-not $bad) "${n}: no desync or protocol errors$(if ($bad) { " - $bad" })"
  }
}

function Get-LastFrame($name) {
  $last = 0
  foreach ($l in (Get-Log $name)) { if ($l -match '^frame (\d+) \(t=') { $last = [int]$Matches[1] } }
  $last
}

# the longest pause between frames, from the netdbg log (a line every 30 frames)
function Get-MaxGapMs($name) {
  $max = 0; $prevFrame = -1; $prevT = 0
  foreach ($l in (Get-Log $name)) {
    if ($l -match '^frame (\d+) \(t=(\d+) ms\)') {
      $f = [int]$Matches[1]; $tm = [uint32]$Matches[2]
      if ($f -le $prevFrame) { continue }
      if ($prevFrame -ge 0) { $max = [math]::Max($max, [int64]$tm - $prevT) }
      $prevFrame = $f; $prevT = $tm
    }
  }
  $max
}

# the time the client spent waiting for frames, from the 10 s summaries
function Get-WaitMs($name) {
  $ms = 0
  foreach ($l in (Get-Log $name)) { if ($l -match '^net: \d+ waits for frames in \d+ s, (\d+) ms') { $ms += [int]$Matches[1] } }
  $ms
}

function Test-Replay($test, $rec) {
  $name = [IO.Path]::GetFileNameWithoutExtension($rec) + '-replay'
  New-Config $name 'Replay' 0 | Out-Null
  $p = Start-Game $name "--replay `"$rec`""
  if (-not $p.WaitForExit(180000)) { Stop-All @($p); Fail $test "replay of $(Split-Path $rec -Leaf) did not finish in 3 minutes"; return }
  $verdict = Get-Log $name | Select-String '^replay: (OK|FAILED)' | Select-Object -Last 1
  Check $test ($p.ExitCode -eq 0) "replay of $(Split-Path $rec -Leaf): exit $($p.ExitCode); $verdict"
}

function Start-Host($extra, $minutes = 0) {
  New-Config host 'Host' 0 $minutes | Out-Null
  Start-Game host "--host `"$Map`" --bots 2 --autodrive --record `"$work\host.tzrec`" $extra"
}

# --- tests -------------------------------------------------------------------------------------

# A player with a bad connection must not slow the others down.
function Test-BadNetwork {
  $t = 'bad-network'
  New-Config good 'Good' 1 | Out-Null
  New-Config bad 'Bad' 0 | Out-Null
  $h = Start-Host '--autoready 3'; Start-Sleep 2
  $g = Start-Game good "--join 127.0.0.1:$Port --autoready 3 --autodrive --record `"$work\good.tzrec`""; Start-Sleep 1
  $b = Start-Game bad "--join 127.0.0.1:$Port --autoready 3 --autodrive --fakelag 120 --fakeloss 20"
  Start-Sleep 45
  Check $t (-not $h.HasExited) 'host is alive'
  Stop-All @($h, $g, $b)
  Check-Logs $t @('host', 'good', 'bad')
  Compare-Worlds $t 'host' 'good'; Compare-Worlds $t 'host' 'bad'
  foreach ($n in 'host', 'good') {
    $ms = Get-WaitMs $n
    Check $t ($ms -lt 1500) "${n} waited for frames $ms ms in total (the bad player must not stall it)"
  }
  Test-Replay $t "$work\host.tzrec"
  Test-Replay $t "$work\good.tzrec"
}

# A player whose game hangs for 2 s must not stop the others and must catch up.
function Test-Freeze {
  $t = 'freeze'
  New-Config good 'Good' 1 | Out-Null
  $h = Start-Host '--autoready 2'; Start-Sleep 2
  $g = Start-Game good "--join 127.0.0.1:$Port --autoready 2 --autodrive --record `"$work\good.tzrec`""
  Start-Sleep 15
  [TzodTests.Native]::NtSuspendProcess($g.Handle) | Out-Null; Start-Sleep 2; [TzodTests.Native]::NtResumeProcess($g.Handle) | Out-Null
  Start-Sleep 13
  Stop-All @($h, $g)
  Check-Logs $t @('host', 'good')
  Compare-Worlds $t 'host' 'good'
  if ('netdbg' -eq $flavour) {
    $hf = Get-LastFrame host; $gf = Get-LastFrame good
    Check $t ([math]::Abs($hf - $gf) -le 60) "the frozen client caught up: frame $gf, host $hf"
  }
  Test-Replay $t "$work\good.tzrec"
}

# The host moves its window for 5 s (the Windows move loop holds the main loop): the game
# must go on for everyone.
function Test-HostWindow {
  $t = 'host-window'
  New-Config good 'Good' 1 | Out-Null
  $h = Start-Host '--autoready 2'; Start-Sleep 2
  $g = Start-Game good "--join 127.0.0.1:$Port --autoready 2 --autodrive --record `"$work\good.tzrec`""
  Start-Sleep 12
  $h.Refresh(); $wnd = $h.MainWindowHandle
  # WM_SYSCOMMAND SC_MOVE starts moving the window with the keyboard; Esc ends it
  [TzodTests.Native]::PostMessage($wnd, 0x0112, [IntPtr]0xF010, [IntPtr]0) | Out-Null
  Start-Sleep 5
  [TzodTests.Native]::PostMessage($wnd, 0x0100, [IntPtr]0x1B, [IntPtr]0x00010001) | Out-Null
  Start-Sleep 8
  Check $t (-not $h.HasExited) 'host is alive'
  Stop-All @($h, $g)
  Check $t ([bool](Get-Log host | Select-String 'window: modal loop')) 'the host entered the window move loop'
  Check-Logs $t @('host', 'good')
  Compare-Worlds $t 'host' 'good'
  if ('netdbg' -eq $flavour) {
    foreach ($n in 'host', 'good') {
      $gap = Get-MaxGapMs $n
      Check $t ($gap -lt 1000) "${n}: longest pause between frames $gap ms (30 frames take 500 ms)"
    }
    $hf = Get-LastFrame host; $gf = Get-LastFrame good
    Check $t ($hf -ge 1000 -and [math]::Abs($hf - $gf) -le 60) "the game went on: frame $gf, host $hf"
  }
  Test-Replay $t "$work\good.tzrec"
}

# With -Tests restart-finish on dm1, wait on the scoreboard longer than the
# idle timeout before the second restart. F6 alone only works after match end.
function Test-Restart([switch]$AfterLimit) {
  $t = if ($AfterLimit) { 'restart-finish' } else { 'restart' }
  New-Config good 'Good' 1 | Out-Null
  $h = Start-Host '--autoready 2' ([int]$AfterLimit.IsPresent); Start-Sleep 2
  $g = Start-Game good "--join 127.0.0.1:$Port --autoready 2 --autodrive --record `"$work\good.tzrec`""
  try {
    Start-Sleep 9
    foreach ($epoch in 1,2) {
      $keys = 0x1B,0x75 # Esc, F6
      if ($AfterLimit -and $epoch -eq 2) {
        Start-Sleep 70
        $keys = @(0x75)
      }
      $h.Refresh()
      foreach ($key in $keys) {
        [TzodTests.Native]::PostMessage($h.MainWindowHandle, 0x0100, [IntPtr]$key, [IntPtr]1) | Out-Null
        Start-Sleep -Milliseconds 500
      }
      Start-Sleep 6
      Check $t ([bool](Get-Log host | Select-String "sv: map restarted, epoch $epoch, 2 connected")) "epoch $epoch started with both players"
    }
    Check $t (-not $h.HasExited -and -not $g.HasExited) 'original host and guest are alive'
  } finally { Stop-All @($h, $g) }
  Check-Logs $t @('host', 'good')
  foreach ($n in 'host','good') {
    $ids = @(Get-Log $n | ForEach-Object { if ($_ -match 'cl: map restarted, epoch \d+, player (\d+), time 0\.00') { $Matches[1] } })
    Check $t ($ids.Count -eq 2 -and $ids[0] -eq $ids[1]) "$n kept its player ID and reset the match clock twice"
    Test-Replay $t "$work\$n.tzrec"
    Check $t ([bool](Get-Log "$n-replay" | Select-String 'replay: OK .*last frame [1-9]\d{1,} \(epoch 2\)')) "$n replay reached the third match"
  }
}

# A player leaves and returns twice (resync); a stranger cannot join the running game.
function Test-Rejoin {
  $t = 'rejoin'
  New-Config guest 'Guest' 1 | Out-Null
  New-Config stranger 'Stranger' 1 | Out-Null
  $h = Start-Host '--autoready 2'; Start-Sleep 2
  $c = Start-Game guest "--join 127.0.0.1:$Port --autoready 2 --autodrive"; Start-Sleep 12
  Stop-All @($c); Start-Sleep 6 # the host notices a killed client after the ENet timeout (3-5 s)
  Copy-Item "$work\guest.cfg" "$work\guest2.cfg"
  $c = Start-Game guest2 "--join 127.0.0.1:$Port --autodrive --record `"$work\guest2.tzrec`""; Start-Sleep 12
  Stop-All @($c); Start-Sleep 6 # the host notices a killed client after the ENet timeout (3-5 s)
  Copy-Item "$work\guest.cfg" "$work\guest3.cfg"
  $c = Start-Game guest3 "--join 127.0.0.1:$Port --autodrive"; Start-Sleep 10
  $s = Start-Game stranger "--join 127.0.0.1:$Port"; Start-Sleep 5
  Check $t (-not $h.HasExited) 'host is alive'
  Stop-All @($h, $c, $s)
  $host_ = Get-Log host
  Check $t ((@($host_ | Select-String 'resync \d+ complete')).Count -ge 2) 'two resyncs completed'
  Check $t ((@($host_ | Select-String "cl: player 'Guest' is back")).Count -ge 2) 'the guest came back twice'
  Check $t ([bool]($host_ | Select-String 'sv: client \d+ rejected')) 'the stranger was not let in'
  Check-Logs $t @('host', 'guest2', 'guest3')
  Compare-Worlds $t 'host' 'guest2'; Compare-Worlds $t 'host' 'guest3'
  Test-Replay $t "$work\guest2.tzrec"  # starts from a snapshot
  Test-Replay $t "$work\host.tzrec"    # goes through both resyncs
}

# Recordings kept in the repository: the game must still play them the same way.
function Test-Golden {
  $t = 'golden'
  $recs = @(Get-ChildItem "$PSScriptRoot\replays\*.$flavour.tzrec" -ErrorAction SilentlyContinue)
  if (-not $recs) { Pass $t "no $flavour recordings in tests\replays"; return }
  foreach ($r in $recs) { Test-Replay $t $r.FullName }
}

# Makes a new golden recording: 60 s, host with 3 bots and a client, both driving.
function Test-RecordGolden {
  $t = 'record-golden'
  New-Config good 'Good' 1 | Out-Null
  $h = Start-Host '--autoready 2'; Start-Sleep 2
  $g = Start-Game good "--join 127.0.0.1:$Port --autoready 2 --autodrive"
  Start-Sleep 62
  Stop-All @($h, $g)
  $dst = "$PSScriptRoot\replays\dm1-host-$(Get-Date -Format yyyyMMdd).$flavour.tzrec"
  New-Item -ItemType Directory "$PSScriptRoot\replays" -Force | Out-Null
  Copy-Item "$work\host.tzrec" $dst -Force
  Test-Replay $t $dst
  Pass $t "recorded $dst ($((Get-Item $dst).Length) bytes)"
}

# --- run ---------------------------------------------------------------------------------------

if (Get-Process tank -ErrorAction SilentlyContinue) { throw 'tank.exe is running; close it first (the tests kill their own instances only)' }
$started = Get-Date
foreach ($name in $Tests) {
  Write-Host "== $name"
  switch ($name) {
    'bad-network'   { Test-BadNetwork }
    'freeze'        { Test-Freeze }
    'host-window'   { Test-HostWindow }
    'rejoin'        { Test-Rejoin }
    'restart'       { Test-Restart }
    'restart-finish' { Test-Restart -AfterLimit }
    'golden'        { Test-Golden }
    'record-golden' { Test-RecordGolden }
    default         { Fail $name 'unknown test' }
  }
}

$script:results | Format-Table -AutoSize -Wrap | Out-String -Width 200 | Write-Host
$failed = @($script:results | Where-Object Result -eq 'FAIL').Count
Write-Host ("{0} checks, {1} failed, {2:n0} s; logs and recordings in {3}" -f $script:results.Count, $failed, ((Get-Date) - $started).TotalSeconds, $work)
if (-not $KeepWork -and 0 -eq $failed) { Remove-Item $work -Recurse -Force }
exit $(if ($failed) { 1 } else { 0 })
