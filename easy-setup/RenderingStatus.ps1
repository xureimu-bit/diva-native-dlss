function Read-StatusText([string] $Path) {
    if ([IO.File]::Exists($Path)) { return [IO.File]::ReadAllText($Path) }
    return ''
}

function Get-TomlRoot([string] $Toml) {
    $header = [regex]::Match($Toml, '(?m)^[ \t]*\[[^\r\n]*\][ \t]*(?:#[^\r\n]*)?\r?$')
    if ($header.Success) { return $Toml.Substring(0, $header.Index) }
    return $Toml
}

function Get-EnabledSetting([string] $Toml) {
    # DMM and DML write enabled as a top-level TOML key.
    $root = Get-TomlRoot $Toml
    if ($root -match '(?m)^[ \t]*enabled[ \t]*=[ \t]*(true|false)[ \t]*(?:#[^\r\n]*)?\r?$') { return $Matches[1] }
    return 'unknown'
}

function Test-PanelConfig([string] $Text) {
    $root = Get-TomlRoot $Text
    return (Get-EnabledSetting $root) -eq 'true' -and
        $root -match '(?m)^[ \t]*dll[ \t]*=[ \t]*\[\s*["'']DivaModPanels\.dll["'']\s*,?\s*\][ \t]*(?:#[^\r\n]*)?\r?$'
}

function Get-PanelManifest {
    $manifest = Join-Path $PSScriptRoot 'SHA256SUMS.txt'
    $files = @{}
    foreach ($line in (Read-StatusText $manifest) -split '\r?\n') {
        if ($line -match '^([0-9a-f]{64})  payload/mods/Diva Mod Panels/(.+)$') {
            $key = $Matches[2].Replace('/', '\')
            $value = $Matches[1]
            if ($key -notmatch '^(?:(?:ui\\(?:fonts\\)?|licenses\\))?[a-z0-9][a-z0-9 ._-]*[a-z0-9]$' -or
                $files.ContainsKey($key)) { Stop-Setup 'missing_payload' 'Invalid panel file in SHA256SUMS.txt.' }
            $files[$key] = $value
        }
    }
    foreach ($required in @('config.toml','DivaModPanels.dll','Diva Mod Settings.exe','WebView2Loader.dll',
                            'Microsoft.Web.WebView2.Core.dll','ui\index.html','ui\panel.js','ui\panel.css','ui\fonts.css')) {
        if (!$files.ContainsKey($required)) { Stop-Setup 'missing_payload' "Missing checksum for $required." }
    }
    return $files
}

function Get-WebViewState {
    $id = 'Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}'
    foreach ($path in @("HKEY_LOCAL_MACHINE\SOFTWARE\WOW6432Node\$id", "HKEY_CURRENT_USER\SOFTWARE\$id")) {
        try {
            $version = [version]'0.0'
            if ([version]::TryParse([string][Microsoft.Win32.Registry]::GetValue($path, 'pv', ''), [ref]$version) -and
                $version -gt [version]'0.0.0.0') { return 'present' }
        } catch { return 'unknown' }
    }
    return 'missing'
}

function Get-PanelSession([string] $Folder, $Session) {
    if ($Session.State -ne 'running') { return $Session.State }
    $log = Get-CurrentLog (Join-Path $Folder 'DivaModPanels.log') $Session.StartUtc ("^\[game " + $Session.GamePid + "\] ")
    if ($log.Session -ne 'current') { return $log.Session }
    if ($log.Text -match 'WebView2') { return 'webview_error' }
    if ($log.Text -match 'missing; Win32 error|failed') { return 'launch_failed' }
    if ($log.Text -notmatch 'settings (?:prewarmed|process started) (\d+)') { return 'starting' }
    $panelPid = [int]$Matches[1]
    $process = Get-Process -Id $panelPid -ErrorAction SilentlyContinue
    if (!$process) { return 'exited' }
    try {
        $started = [datetime]::MinValue
        $file = [DivaSetupProcessQuery]::Read($panelPid, [ref]$started)
        if (!$file) { return 'inaccessible' }
        if ($started -lt $Session.StartUtc -or $file -ne (Join-Path $Folder 'Diva Mod Settings.exe')) { return 'exited' }
        # Process creation alone cannot prove that the WebView has painted.
        return 'process_alive'
    } finally { $process.Dispose() }
}

function Add-PanelStatus($Report, [string] $Game, [string] $LoaderText, $Session) {
    $folder = Join-Path $Game 'mods\Diva Mod Panels'
    $Report.PanelFiles = 'missing'
    $Report.PanelSession = 'unchecked'
    $Report.PanelConfig = 'missing'
    $Report.PanelDetail = ''
    $Report.WebView = Get-WebViewState
    if (![IO.Directory]::Exists($folder)) { return }
    try {
        $manifest = Get-PanelManifest
        $Report.PanelFiles = 'present'
        $firstDifference = ''
        foreach ($name in ($manifest.Keys | Sort-Object)) {
            $path = Join-Path $folder $name
            if (![IO.File]::Exists($path)) {
                $Report.PanelFiles = 'incomplete'
                $Report.PanelDetail = $name
                break
            }
            if ($name -ne 'config.toml' -and !$firstDifference -and (Get-Sha256 $path) -ne $manifest[$name]) {
                $firstDifference = $name
            }
        }
        if ($firstDifference -and $Report.PanelFiles -eq 'present') {
            $Report.PanelFiles = 'different'
            $Report.PanelDetail = $firstDifference
        }
        $config = Read-StatusText (Join-Path $folder 'config.toml')
        if ((Get-EnabledSetting $config) -eq 'false') { $Report.PanelConfig = 'disabled' }
        elseif (!(Test-PanelConfig $config)) { $Report.PanelConfig = 'invalid' }
        else {
            $priority = Get-LoaderPriority $LoaderText
            $Report.PanelConfig = if ($priority -and 'Diva Mod Panels' -notin $priority.Names) { 'unlisted' } else { 'enabled' }
        }
        $Report.PanelSession = Get-PanelSession $folder $Session
    } catch {
        $Report.PanelSession = 'inaccessible'
        if ($_.Exception.Data['Code'] -eq 'missing_payload') { $Report.PanelFiles = 'package_error' }
        elseif ($_.Exception.Data['Code'] -eq 'invalid_priority') { $Report.PanelConfig = 'invalid_priority' }
        else { $Report.PanelFiles = 'unknown' }
    }
}

function Read-SessionLog([string] $Path, [string] $StartPattern) {
    # Read a bounded tail while the game can append, then discard partial lines and older sessions.
    $sharing = [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete
    $file = [IO.File]::Open($Path, [IO.FileMode]::Open, [IO.FileAccess]::Read, $sharing)
    try {
        $offset = [Math]::Max(0, $file.Length - 1MB)
        $file.Position = $offset
        $reader = [IO.StreamReader]::new($file)
        try { $tail = $reader.ReadToEnd() } finally { $reader.Dispose() }
    } finally { $file.Dispose() }

    $lastNewline = $tail.LastIndexOf("`n")
    if ($lastNewline -lt 0) { return '' }
    $first = if ($offset) { $tail.IndexOf("`n") + 1 } else { 0 }
    if ($first -gt $lastNewline) { return '' }
    $tail = $tail.Substring($first, $lastNewline + 1 - $first)
    $start = [regex]::Match($tail, $StartPattern, 'Multiline, RightToLeft')
    if ($start.Success) { return $tail.Substring($start.Index) }
    if ($offset) { return $tail }
    return ''
}

function Get-ModuleInstallation([string] $Directory, [string] $Dll) {
    $hasDll = [IO.File]::Exists((Join-Path $Directory $Dll))
    $hasConfig = [IO.File]::Exists((Join-Path $Directory 'config.toml'))
    if ($hasDll -and $hasConfig) { return 'present' }
    if ($hasDll -or $hasConfig) { return 'incomplete' }
    return 'missing'
}

function Get-CurrentLog([string] $Path, [datetime] $Start, [string] $Marker) {
    if ([IO.File]::GetLastWriteTimeUtc($Path) -lt $Start) { return @{ Session = 'no_log'; Text = '' } }
    try { $log = Read-SessionLog $Path $Marker }
    catch [IO.IOException] { return @{ Session = 'log_busy'; Text = '' } }
    catch [UnauthorizedAccessException] { return @{ Session = 'inaccessible'; Text = '' } }
    if (!$log) { return @{ Session = 'no_log'; Text = '' } }
    return @{ Session = 'current'; Text = $log }
}

function Get-NativeVersion([string] $Directory, [string] $Config) {
    # Upgrades keep an edited config.toml, so its version field can predate the DLL.
    # The DLL embeds its startup log line; read that first.
    $dll = Join-Path $Directory 'DivaNativeDLSS.dll'
    try {
        if ([IO.File]::Exists($dll)) {
            $text = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($dll))
            $embedded = [regex]::Match($text, 'DivaNativeDLSS (\d+\.\d+\.\d+) [ -~]*?loaded;')
            if ($embedded.Success) { return [version]$embedded.Groups[1].Value }
        }
    } catch [IO.IOException] { } catch [UnauthorizedAccessException] { }
    if ($Config -match '(?m)^\s*version\s*=\s*["''](\d+\.\d+\.\d+)["'']') { return [version]$Matches[1] }
    return [version]'0.0'
}

function Get-PhysicsResult([string] $Log, [string] $Initial) {
    $status = $Initial
    switch -Regex ($Log -split '\r?\n') {
        '^\[\d+\] REFUSED:' { $status = 'failed' }
        '^\[\d+\] (?:ARMED:.*\bMode=|MODE=)([01])\b' {
            $status = if ($Matches[1] -eq '0') { 'off' } else { 'pending' }
        }
        '^\[\d+\] STATS .*\bmode=([01]) .*\bticks=(\d+)\b' {
            if ($Matches[1] -eq '0') { $status = 'off' }
            elseif ([long]$Matches[2] -gt 0) { $status = 'active' }
        }
    }
    return $status
}

function Get-RenderingStatus([string] $Game) {
    $native = Join-Path $Game 'mods\Diva Native DLSS'
    $physics = Join-Path $Game 'mods\Diva Physics Timing'
    $config = Read-StatusText (Join-Path $native 'config.toml')
    $physicsConfig = Read-StatusText (Join-Path $physics 'config.toml')
    $loaderConfig = Read-StatusText (Join-Path $Game 'config.toml')
    $version = Get-NativeVersion $native $config
    $supportsNeural = [IO.File]::Exists((Join-Path $native 'nr-shim\nvngx.dll')) -or $version -ge [version]'0.2.5'
    $supportsColor = $version -ge [version]'0.2.8'
    $colorIni = Read-StatusText (Join-Path $native 'color.ini')
    $colorRequested = $colorIni -match '(?ims)^\s*\[Color\][^\[]*?^\s*Enabled\s*=\s*1\b'
    $physicsIni = Read-StatusText (Join-Path $physics 'physics.ini')
    $physicsRequested = $physicsIni -match '(?ims)^\s*\[Physics\][^\[]*?^\s*Mode\s*=\s*1\b'
    $report = @{
        Installation = Get-ModuleInstallation $native 'DivaNativeDLSS.dll'
        PhysicsInstallation = Get-ModuleInstallation $physics 'DivaPhysicsTiming.dll'
        Loader = Get-EnabledSetting $loaderConfig
        Mod = Get-EnabledSetting $config
        PhysicsMod = Get-EnabledSetting $physicsConfig
        Session = 'not_running'; PhysicsSession = 'not_running'
        Dlaa = 'pending'; Neural = 'pending'; NrFrames = 0; Failure = ''
        Color = if (!$supportsColor) { 'unsupported' } elseif ($colorRequested) { 'pending' } else { 'off' }
        Physics = if ($physicsRequested) { 'pending' } else { 'off' }
        NeuralFile = 'missing'
    }

    if ($loaderConfig -match '(?m)^\s*mods\s*=\s*["'']([^"'']+)["'']' -and $Matches[1] -notin @('mods', './mods', '.\mods')) {
        $report.Loader = 'custom'
        foreach ($key in @('Installation','PhysicsInstallation','Mod','PhysicsMod','Dlaa','Neural','Color','Physics')) {
            $report[$key] = 'unknown'
        }
        $report.Session = $report.PhysicsSession = 'unchecked'
        return $report
    }
    if (![IO.File]::Exists((Join-Path $Game 'dinput8.dll'))) { $report.Loader = 'missing' }
    if ($supportsNeural) {
        $report.NeuralFile = (Get-NeuralRuntime (Join-Path $native 'nr-runtime\nvngx_dlssnr.dll')).State
    }
    if (!$supportsNeural) { $report.Neural = 'unsupported' }
    elseif ($report.NeuralFile -eq 'missing') { $report.Neural = 'missing_runtime' }
    elseif ($report.NeuralFile -in @('invalid','unreadable')) { $report.Neural = 'invalid_runtime' }
    if ($report.Installation -eq 'missing') { $report.Dlaa = $report.Neural = $report.Color = 'unknown' }
    if ($report.PhysicsInstallation -eq 'missing') { $report.Physics = 'unknown' }

    $gameSession = Find-GameSession $Game
    Add-PanelStatus $report $Game $loaderConfig $gameSession
    if ($gameSession.State -ne 'running') {
        $report.Session = $report.PhysicsSession = $gameSession.State
        return $report
    }
    $gameStart = $gameSession.StartUtc
    if ($report.PhysicsInstallation -ne 'missing') {
        $physicsLog = Get-CurrentLog (Join-Path $physics 'DivaPhysicsTiming.log') $gameStart '^\[\d+\] Diva Physics Timing '
        $report.PhysicsSession = $physicsLog.Session
        if ($physicsLog.Session -eq 'current') { $report.Physics = Get-PhysicsResult $physicsLog.Text $report.Physics }
    }
    if ($report.Installation -eq 'missing') { return $report }

    $renderLog = Get-CurrentLog (Join-Path $native 'DivaNativeDLSS.log') $gameStart '^DivaNativeDLSS [^\r\n]*\bloaded;'
    $report.Session = $renderLog.Session
    if ($renderLog.Session -ne 'current') { return $report }
    $loaded = [regex]::Match($renderLog.Text, '^DivaNativeDLSS (\d+\.\d+\.\d+) ')
    $sessionVersion = if ($loaded.Success) { [version]$loaded.Groups[1].Value } else { $version }
    $mapped = $sessionVersion -ge [version]'0.2.13'
    if ($loaded.Success -and ([version]$loaded.Groups[1].Value -ge [version]'0.2.8') -ne $supportsColor) {
        $supportsColor = !$supportsColor
        $report.Color = if (!$supportsColor) { 'unsupported' } elseif ($colorRequested) { 'pending' } else { 'off' }
    }

    $ini = Read-StatusText (Join-Path $native 'settings.ini')
    $dlssSection = [regex]::Match($ini, '(?im)^\s*\[DLSS\]\s*\r?\n([^\[]*)').Groups[1].Value
    $debug = $dlssSection -match '(?m)^\s*DebugMotion\s*=\s*1\b'
    $diagnostic = $dlssSection -match '(?m)^\s*(?:TraceOnly|CaptureOnly)\s*=\s*1\b'
    $dlaa = if ($dlssSection -match '(?m)^\s*Enable\s*=\s*0\b') { 'off' } else { 'pending' }
    $neuralOff = $dlssSection -match '(?m)^\s*NeuralRendering\s*=\s*0\b'
    $nrFrames = 0L
    $nrFailure = ''
    $nrActive = $false
    $screen = $null
    $scene = ''
    $geometry = $false

    switch -Regex ($renderLog.Text -split '\r?\n') {
        # A resize logs a new extent; earlier viewports describe the old swap chain.
        '^game backbuffer extent=' {
            $screen = $null; $scene = ''; $geometry = $false
            if ($dlaa -eq 'active' -or $dlaa -like 'capture_*') { $dlaa = 'pending'; $nrActive = $false }
        }
        '^scene capture blocked code=(1[1-6]) ' {
            if ($dlaa -notin @('off','failed')) { $dlaa = 'capture_' + $Matches[1]; $nrActive = $false }
        }
        '^scene capture active extent=\d+x\d+ nr=([01])' {
            if (!$debug -and !$diagnostic -and $dlaa -notin @('off','failed')) {
                $dlaa = 'active'
                $nrActive = $Matches[1] -eq '1'
            }
        }
        '^draw viewport=(\d+)x(\d+) origin=\S+ screen=(\d+)x(\d+) ' {
            # Only older builds require exact dimensions. A large viewport
            # alone is not a diagnosis for builds that remap scene data.
            if ($mapped) { continue }
            $w = [long]$Matches[1]; $h = [long]$Matches[2]; $sw = [long]$Matches[3]; $sh = [long]$Matches[4]
            if (($w -ne $sw -or $h -ne $sh) -and $w * 4 -ge $sw * 3 -and $h * 4 -ge $sh * 3 -and
                ($w * 9 -eq $h * 16 -or $w * $sh -eq $h * $sw)) { $scene = "${w}x$h"; $screen = "${sw}x$sh" }
        }
        '^frame=\d+ .*\bgeometry=([1-9]\d*) ' { $geometry = $true }
        '^settings enable=([01]) debug=([01]) trace=([01]) capture=([01])' {
            $dlaa = if ($Matches[1] -eq '1') { 'pending' } else { 'off' }
            $debug = $Matches[2] -eq '1'
            $diagnostic = $Matches[3] -eq '1' -or $Matches[4] -eq '1'
            $nrActive = $false
        }
        '^DLSS toggle=([01])' {
            $dlaa = if ($Matches[1] -eq '1') { 'pending' } else { 'off' }
            $nrActive = $false
        }
        '^motion debug=([01])' {
            $debug = $Matches[1] -eq '1'
            if ($dlaa -eq 'active') { $dlaa = 'pending' }
            $nrActive = $false
        }
        '^DLSS unavailable;' { $dlaa = 'failed'; $nrActive = $false }
        '^frame=\d+ .*\bevaluate=00000001 publish=1 (?:held=0 )?extent=' {
            if (!$debug -and !$diagnostic -and $dlaa -notin @('off', 'failed')) { $dlaa = 'active' }
        }
        '^NR requested=([01])' { $neuralOff = $Matches[1] -eq '0'; $nrActive = $false }
        '^NR successful frames=(\d+);' {
            $nrFrames = [long] $Matches[1]
            $nrActive = $nrFrames -gt 0
        }
        '^NR (.+) failed=([0-9A-F]{8}); using DLAA for the rest of this session' {
            $nrFailure = "$($Matches[1]) (0x$($Matches[2]))"
        }
        '^Color grading effective=([01])' {
            if ($supportsColor) {
                $report.Color = if ($Matches[1] -eq '1') { 'pending' } elseif ($colorRequested) { 'neutral' } else { 'off' }
            }
        }
        '^DIVA color grading applied before game UI' {
            if ($supportsColor -and $colorRequested) { $report.Color = 'active' }
        }
    }

    if ($dlaa -eq 'pending' -and $scene -and !$geometry) {
        $dlaa = 'extent_mismatch'
        $report.SceneExtent = $scene
        $report.ScreenExtent = $screen
    }
    $report.Dlaa = if ($debug) { 'motion_debug' } elseif ($diagnostic) { 'diagnostic' } else { $dlaa }
    $report.NrFrames = $nrFrames
    $report.Failure = $nrFailure
    if ($nrFailure -and $report.NeuralFile -eq 'verified') {
        $report.Neural = if ($neuralOff) { 'off' } elseif ($nrFailure.StartsWith('external neural add-on')) { 'external' } else { 'failed' }
    } elseif ($report.NeuralFile -eq 'verified') {
        $report.Neural = if ($neuralOff) { 'off' } elseif ($report.Dlaa -like 'capture_*' -or $report.Dlaa -in @('off', 'motion_debug', 'diagnostic', 'failed', 'extent_mismatch')) { 'needs_dlaa' }
                         elseif ($nrActive -and $dlaa -eq 'active') { 'active' } else { 'pending' }
    }
    return $report
}
