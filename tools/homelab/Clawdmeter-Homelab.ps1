<#
.SYNOPSIS
  Feeds the Clawdmeter fork's Homelab page: Uptime Kuma services, a few server
  stats, what's playing on Jellyfin and the newest ntfy alert.

.DESCRIPTION
  Every $IntervalSec seconds this writes one small JSON object to
  %LOCALAPPDATA%\Clawdmeter\homelab.json. The Clawdmeter app (fork build)
  forwards that file to the board, which shows it on the Homelab page (swipe
  sideways on the meters) and chimes for new ntfy messages. See
  docs/homelab.md.

  Run it as the same Windows user that runs the Clawdmeter app: the file lives
  in that user's LOCALAPPDATA.

.PARAMETER Once
  Collect once, print the JSON and write the file, then exit (for testing).

.PARAMETER Install
  Register a Task Scheduler task that starts this script hidden at sign in.

.PARAMETER Uninstall
  Remove that task.

.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File .\Clawdmeter-Homelab.ps1 -Once
#>
[CmdletBinding()]
param(
    [switch]$Once,
    [switch]$Install,
    [switch]$Uninstall
)

# ============================== settings ==================================
# Uptime Kuma: make a status page (Status Pages > New) that lists the monitors
# you want on the board, and put its slug here. Its API needs no login.
$KumaUrl        = 'http://localhost:3001'
$KumaStatusSlug = 'homelab'

# Jellyfin: Dashboard > API Keys > + to make a key for this script.
$JellyfinUrl    = 'http://localhost:8096'
$JellyfinApiKey = ''
# Who is watching: 'Device' (the TV or app, handy with a shared account) or 'User'.
$JellyfinWho    = 'Device'

# ntfy: the topics whose messages should pop up on the board. Leave the token
# empty for a public topic.
$NtfyServer     = 'https://ntfy.sh'
$NtfyTopics     = @('your-ntfy-topic')
$NtfyToken      = ''
$AlertShowMin   = 10      # an alert stays in the file this long

# Stats (at most four are shown). Drives: label = drive letter.
$ShowCpu        = $true
$ShowRam        = $true
$ShowGpuTemp    = $true   # needs nvidia-smi
$Drives         = [ordered]@{ 'Pool' = 'E' }

# Shorter names for the board (Kuma monitor name = shown name).
$NameMap        = @{}

# The board flips between the meters and the Homelab page on its own every
# this many seconds while idle (alerts and the screensaver come first).
# 0 = only when you swipe.
$CycleSec       = 20

$IntervalSec    = 15
$OutFile        = Join-Path $env:LOCALAPPDATA 'Clawdmeter\homelab.json'
$StateFile      = Join-Path $env:LOCALAPPDATA 'Clawdmeter\homelab-state.json'
$MaxBytes       = 480     # the board takes 500 per write
# ==========================================================================

$ErrorActionPreference = 'Stop'
$TaskName = 'Clawdmeter Homelab'

if ($Install -or $Uninstall) {
    Unregister-ScheduledTask -TaskName $TaskName -Confirm:$false -ErrorAction SilentlyContinue
    if ($Uninstall) { Write-Host "Removed the '$TaskName' task."; return }
    $script = $MyInvocation.MyCommand.Path
    # Windows 11 opens -WindowStyle Hidden in an empty Windows Terminal window;
    # conhost --headless runs it with no window at all.
    $psArgs = "-NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File `"$script`""
    $action = New-ScheduledTaskAction -Execute 'conhost.exe' -Argument "--headless powershell.exe $psArgs"
    $trigger = New-ScheduledTaskTrigger -AtLogOn -User "$env:USERDOMAIN\$env:USERNAME"
    $settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries `
        -ExecutionTimeLimit ([TimeSpan]::Zero) -RestartCount 999 -RestartInterval (New-TimeSpan -Minutes 1) `
        -MultipleInstances IgnoreNew
    Register-ScheduledTask -TaskName $TaskName -Action $action -Trigger $trigger -Settings $settings `
        -Description 'Feeds the Clawdmeter Homelab page (homelab.json).' | Out-Null
    Start-ScheduledTask -TaskName $TaskName
    Write-Host "Registered and started '$TaskName' (runs at sign in as $env:USERNAME)."
    return
}

# ---------------------------- helpers -------------------------------------

# Printable ASCII only (the board's fonts): accents dropped, the rest '?'.
function ConvertTo-Ascii([string]$s, [int]$max = 0) {
    if ($null -eq $s) { return '' }
    $d = $s.Normalize([Text.NormalizationForm]::FormD)
    $sb = New-Object Text.StringBuilder
    foreach ($ch in $d.ToCharArray()) {
        $cat = [Globalization.CharUnicodeInfo]::GetUnicodeCategory($ch)
        if ($cat -eq [Globalization.UnicodeCategory]::NonSpacingMark) { continue }
        $code = [int]$ch
        if ($code -ge 0x20 -and $code -le 0x7E) { [void]$sb.Append($ch) }
        elseif ($code -eq 0x2019 -or $code -eq 0x2018) { [void]$sb.Append("'") }
        elseif ($code -eq 0x2013 -or $code -eq 0x2014) { [void]$sb.Append('-') }
        elseif ([char]::IsWhiteSpace($ch)) { [void]$sb.Append(' ') }
        else { [void]$sb.Append('?') }
    }
    $out = ($sb.ToString() -replace '\s+', ' ').Trim()
    if ($max -gt 0 -and $out.Length -gt $max) { $out = $out.Substring(0, $max) }
    return $out
}

function Js([string]$s) {
    return '"' + ($s -replace '\\', '\\' -replace '"', '\"') + '"'
}

# The board's JSON, written by hand: ConvertTo-Json in Windows PowerShell 5.1
# unrolls one-element arrays.
function Build-Json($svc, $stats, $np, $alert) {
    $parts = @('"hx":1')
    if ($svc.Count)   { $parts += '"sv":[' + (($svc   | ForEach-Object { '[' + (Js $_.Name) + ',' + $_.State + ']' }) -join ',') + ']' }
    if ($stats.Count) { $parts += '"st":[' + (($stats | ForEach-Object { '[' + (Js $_.Label) + ',' + (Js $_.Value) + ']' }) -join ',') + ']' }
    if ($np.Count)    {
        $parts += '"np":[' + (($np | ForEach-Object {
            $p = if ($null -ne $_.Pct) { ',' + [int]$_.Pct } else { '' }
            '[' + (Js $_.Title) + ',' + (Js $_.Who) + $p + ']'
        }) -join ',') + ']'
    }
    if ($alert) { $parts += '"nt":[' + $alert.Id + ',' + (Js $alert.Title) + ',' + (Js $alert.Message) + ']' }
    if ($CycleSec -gt 0) { $parts += '"cy":' + [int]$CycleSec }
    return '{' + ($parts -join ',') + '}'
}

function Get-KumaServices {
    if (-not $KumaUrl -or -not $KumaStatusSlug) { return @() }
    try {
        $page  = Invoke-RestMethod -Uri "$KumaUrl/api/status-page/$KumaStatusSlug" -TimeoutSec 20
        $beats = Invoke-RestMethod -Uri "$KumaUrl/api/status-page/heartbeat/$KumaStatusSlug" -TimeoutSec 20
    } catch {
        Write-Verbose "Uptime Kuma: $($_.Exception.Message)"
        return @([pscustomobject]@{ Name = 'Uptime Kuma'; State = 0; Order = 0 })
    }
    $list = @()
    $i = 0
    foreach ($group in $page.publicGroupList) {
        foreach ($m in $group.monitorList) {
            $hb = $beats.heartbeatList."$($m.id)"
            $state = 2
            if ($hb -and @($hb).Count) { $state = [int](@($hb)[-1].status) }
            $name = if ($NameMap.ContainsKey($m.name)) { $NameMap[$m.name] } else { $m.name }
            $list += [pscustomobject]@{ Name = (ConvertTo-Ascii $name 15); State = $state; Order = $i }
            $i++
        }
    }
    # Down first, then pending, maintenance, up: the board shows eight.
    $rank = @{ 0 = 0; 2 = 1; 3 = 2; 1 = 3 }
    return @($list | Sort-Object @{ Expression = { $rank[[int]$_.State] } }, Order | Select-Object -First 8)
}

function Get-Stats {
    $out = @()
    if ($ShowCpu) {
        try {
            $cpu = (Get-CimInstance Win32_Processor | Measure-Object -Property LoadPercentage -Average).Average
            $out += [pscustomobject]@{ Label = 'CPU'; Value = ('{0}%' -f [int]$cpu) }
        } catch { }
    }
    if ($ShowRam) {
        try {
            $os = Get-CimInstance Win32_OperatingSystem
            $used = 100 - ($os.FreePhysicalMemory / $os.TotalVisibleMemorySize * 100)
            $out += [pscustomobject]@{ Label = 'RAM'; Value = ('{0}%' -f [int]$used) }
        } catch { }
    }
    if ($ShowGpuTemp) {
        try {
            $t = (& nvidia-smi --query-gpu=temperature.gpu --format=csv,noheader,nounits -i 0 2>$null | Select-Object -First 1)
            if ($t) { $out += [pscustomobject]@{ Label = 'GPU'; Value = ('{0}C' -f $t.Trim()) } }
        } catch { }
    }
    foreach ($label in $Drives.Keys) {
        try {
            $d = Get-PSDrive -Name $Drives[$label] -PSProvider FileSystem
            $free = $d.Free
            $val = if ($free -ge 1TB) { '{0:N1}T free' -f ($free / 1TB) } else { '{0:N0}G free' -f ($free / 1GB) }
            $out += [pscustomobject]@{ Label = (ConvertTo-Ascii $label 7); Value = $val }
        } catch { }
    }
    return @($out | Select-Object -First 4)
}

function Get-NowPlaying {
    if (-not $JellyfinUrl -or -not $JellyfinApiKey) { return @() }
    try {
        $headers = @{ Authorization = "MediaBrowser Token=`"$JellyfinApiKey`"" }
        $sessions = Invoke-RestMethod -Uri "$JellyfinUrl/Sessions?activeWithinSeconds=960" -Headers $headers -TimeoutSec 5
    } catch {
        Write-Verbose "Jellyfin: $($_.Exception.Message)"
        return @()
    }
    $out = @()
    foreach ($s in @($sessions | Where-Object { $_.NowPlayingItem })) {
        $it = $s.NowPlayingItem
        if ($it.Type -eq 'Episode' -and $it.SeriesName) {
            $title = '{0} S{1}E{2}' -f $it.SeriesName, $it.ParentIndexNumber, $it.IndexNumber
        } elseif ($it.Type -eq 'Audio' -and $it.AlbumArtist) {
            $title = '{0} - {1}' -f $it.AlbumArtist, $it.Name
        } else {
            $title = $it.Name
        }
        $pct = $null
        if ($it.RunTimeTicks -gt 0 -and $null -ne $s.PlayState.PositionTicks) {
            $pct = [math]::Min(100, [math]::Max(0, [int]($s.PlayState.PositionTicks / $it.RunTimeTicks * 100)))
        }
        $who = if ($JellyfinWho -eq 'User') { $s.UserName } else { $s.DeviceName }
        $who = ConvertTo-Ascii $who 12
        if ($s.PlayState.IsPaused) { $who = "$who (paused)".Trim() }
        $out += [pscustomobject]@{ Title = (ConvertTo-Ascii $title 40); Who = $who; Pct = $pct }
    }
    return @($out | Select-Object -First 2)
}

$outDir = Split-Path $OutFile
if (-not (Test-Path $outDir)) { New-Item -ItemType Directory -Path $outDir | Out-Null }

# ntfy: newest message since the last one seen, kept $AlertShowMin minutes.
# The id the board dedupes on is the message's unix time.
$state = @{ since = [string][DateTimeOffset]::UtcNow.ToUnixTimeSeconds(); alert = $null }
if (Test-Path $StateFile) {
    try {
        $saved = Get-Content $StateFile -Raw | ConvertFrom-Json
        if ($saved.since) { $state.since = [string]$saved.since }
        if ($saved.alert) { $state.alert = $saved.alert }
    } catch { }
}

function Update-Alert {
    if (-not $NtfyTopics.Count) { return }
    $headers = @{}
    if ($NtfyToken) { $headers.Authorization = "Bearer $NtfyToken" }
    $topics = ($NtfyTopics -join ',')
    try {
        $r = Invoke-WebRequest -UseBasicParsing -Uri "$NtfyServer/$topics/json?poll=1&since=$($state.since)" `
            -Headers $headers -TimeoutSec 8
        $body = if ($r.Content -is [byte[]]) { [Text.Encoding]::UTF8.GetString($r.Content) } else { [string]$r.Content }
        foreach ($line in ($body -split "`n")) {
            if (-not $line.Trim()) { continue }
            $m = $line | ConvertFrom-Json
            if ($m.event -ne 'message') { continue }
            $state.since = [string]$m.id
            $title = if ($m.title) { $m.title } else { $m.topic }
            $state.alert = [pscustomobject]@{
                Id      = [uint32]$m.time
                Time    = [int64]$m.time
                Title   = (ConvertTo-Ascii $title 30)
                Message = (ConvertTo-Ascii $m.message 90)
            }
        }
        $state | ConvertTo-Json -Compress | Set-Content -Path $StateFile -Encoding UTF8
    } catch {
        Write-Verbose "ntfy: $($_.Exception.Message)"
    }
}

function Write-Homelab {
    # @(): Windows PowerShell 5.1 hands back a lone result as a bare object,
    # and a [pscustomobject] has no .Count there, so one item would vanish.
    $svc   = @(Get-KumaServices)
    $stats = @(Get-Stats)
    $np    = @(Get-NowPlaying)
    Update-Alert
    $alert = $null
    $now = [DateTimeOffset]::UtcNow.ToUnixTimeSeconds()
    if ($state.alert -and ($now - [int64]$state.alert.Time) -lt ($AlertShowMin * 60)) { $alert = $state.alert }

    # Fit the board's write: trim the longest text first, then drop parts.
    $json = Build-Json $svc $stats $np $alert
    $enc = New-Object Text.UTF8Encoding $false
    if ($enc.GetByteCount($json) -gt $MaxBytes -and $alert) {
        $alert = [pscustomobject]@{ Id = $alert.Id; Title = $alert.Title; Message = (ConvertTo-Ascii $alert.Message 40) }
        $json = Build-Json $svc $stats $np $alert
    }
    if ($enc.GetByteCount($json) -gt $MaxBytes) {
        $np = @($np | ForEach-Object { [pscustomobject]@{ Title = (ConvertTo-Ascii $_.Title 24); Who = $_.Who; Pct = $_.Pct } })
        $json = Build-Json $svc $stats $np $alert
    }
    while ($enc.GetByteCount($json) -gt $MaxBytes -and $svc.Count -gt 4) {
        $svc = @($svc | Select-Object -First ($svc.Count - 1))
        $json = Build-Json $svc $stats $np $alert
    }
    if ($enc.GetByteCount($json) -gt $MaxBytes) { $json = Build-Json $svc @() $np $null }

    $tmp = "$OutFile.tmp"
    [IO.File]::WriteAllText($tmp, $json, $enc)
    Move-Item -Path $tmp -Destination $OutFile -Force
    return $json
}

if ($Once) {
    Write-Homelab
    return
}

while ($true) {
    try { [void](Write-Homelab) } catch { Write-Verbose $_.Exception.Message }
    Start-Sleep -Seconds $IntervalSec
}
