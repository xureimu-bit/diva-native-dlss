[CmdletBinding()]
param(
    [string] $GamePath,
    [ValidateSet('Auto', 'Both', 'DLAA', 'Physics')]
    [string] $Components = 'Auto',
    [switch] $SkipControls,
    [switch] $Inspect,
    [switch] $GuiOutput
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2.0

if ($Inspect -or $GuiOutput) {
    [Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
}

function Write-GuiEvent([string] $Code, [object] $Data) {
    if ($Inspect -or $GuiOutput) {
        $eventData = @{ Code = $Code; Data = $Data } | ConvertTo-Json -Compress -Depth 4
        [Console]::WriteLine('DIVA_GUI ' + $eventData)
    }
}

function Stop-Setup([string] $Code, [string] $Message, [string] $Target = '') {
    $failure = [InvalidOperationException]::new($Message)
    $failure.Data['Code'] = $Code
    $failure.Data['Target'] = $Target
    throw $failure
}

function Get-Sha256([string] $Path) {
    $algorithm = [Security.Cryptography.SHA256]::Create()
    $file = [IO.File]::OpenRead($Path)
    try {
        return [BitConverter]::ToString($algorithm.ComputeHash($file)).Replace('-', '')
    } finally {
        $file.Dispose()
        $algorithm.Dispose()
    }
}

function Test-GameFolder([string] $Path) {
    return $Path -and (Test-Path -LiteralPath (Join-Path $Path 'DivaMegaMix.exe') -PathType Leaf)
}

function Find-SteamInstallations {
    $steamRoots = @(
        (Get-ItemProperty -LiteralPath 'HKCU:\Software\Valve\Steam' -Name SteamPath -ErrorAction SilentlyContinue | ForEach-Object SteamPath)
        (Get-ItemProperty -LiteralPath 'HKLM:\SOFTWARE\WOW6432Node\Valve\Steam' -Name InstallPath -ErrorAction SilentlyContinue | ForEach-Object InstallPath)
    )
    $libraries = foreach ($steam in $steamRoots) {
        if (!$steam) { continue }
        $steam
        $libraryFile = Join-Path $steam 'steamapps\libraryfolders.vdf'
        if (Test-Path -LiteralPath $libraryFile -PathType Leaf) {
            foreach ($entry in [regex]::Matches([IO.File]::ReadAllText($libraryFile), '(?m)^\s*"path"\s*"([^"]+)"')) {
                $entry.Groups[1].Value.Replace('\\', '\')
            }
        }
    }

    foreach ($library in ($libraries | Sort-Object -Unique)) {
        $apps = Join-Path $library 'steamapps'
        $manifest = Join-Path $apps 'appmanifest_1761390.acf'
        if (!(Test-Path -LiteralPath $manifest -PathType Leaf)) { continue }
        $folder = [regex]::Match([IO.File]::ReadAllText($manifest), '(?m)^\s*"installdir"\s*"([^"/\\:]+)"')
        if (!$folder.Success) { continue }
        $candidate = Join-Path (Join-Path $apps 'common') $folder.Groups[1].Value
        if (Test-GameFolder $candidate) { (Get-Item -LiteralPath $candidate).FullName }
    }
}

function Test-NvidiaRtx {
    $names = @(Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue | ForEach-Object Name)
    if (!$names) {
        $displayMap = Get-ItemProperty -LiteralPath 'HKLM:\HARDWARE\DEVICEMAP\VIDEO' -ErrorAction SilentlyContinue
        if ($displayMap) {
            $names = foreach ($entry in $displayMap.PSObject.Properties) {
                if ($entry.Name -notlike '\Device\Video*') { continue }
                $key = $entry.Value -replace '^\\Registry\\Machine\\', 'Registry::HKEY_LOCAL_MACHINE\'
                Get-ItemProperty -LiteralPath $key -Name DriverDesc -ErrorAction SilentlyContinue | ForEach-Object DriverDesc
            }
        }
    }
    return [bool] ($names | Where-Object { $_ -match '\bRTX\b' -and $_ -match '\b(NVIDIA|GeForce|Quadro)\b' })
}

function Assert-PlainTarget([string] $Relative) {
    $target = $script:game
    $parts = @($Relative -split '[\\/]')
    for ($i = 0; $i -lt $parts.Count; $i++) {
        $target = Join-Path $target $parts[$i]
        $item = Get-Item -LiteralPath $target -Force -ErrorAction SilentlyContinue
        if (!$item) { continue }
        if (($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
            Stop-Setup 'target_blocked' "The target is a link. Use the actual game folder: $target" $target
        }
        if ($item.PSIsContainer -ne ($i -lt ($parts.Count - 1))) {
            Stop-Setup 'target_blocked' "A file or folder blocks the installation: $target" $target
        }
    }
}

function Add-Payload([string] $Relative, [switch] $KeepExisting) {
    $source = Join-Path $PSScriptRoot (Join-Path 'payload' $Relative)
    $target = Join-Path $script:game $Relative
    Assert-PlainTarget $Relative
    if (!(Test-Path -LiteralPath $source -PathType Leaf)) {
        Stop-Setup 'missing_payload' "Missing package file: $Relative. Extract the entire ZIP first." $Relative
    }

    if (Test-Path -LiteralPath $target -PathType Leaf) {
        if (!$KeepExisting -and (Get-Sha256 $source) -ne (Get-Sha256 $target)) {
            Stop-Setup 'different_version' "Different version already installed: $Relative. Move that mod out of the game folder first if you want to replace it." $Relative
        }
        return
    }
    $script:additions.Add([pscustomobject]@{ Source = $source; Target = $target })
}

$script:additions = [Collections.Generic.List[object]]::new()
$installed = [Collections.Generic.List[string]]::new()
$pending = [Collections.Generic.List[string]]::new()
$tempRuntime = $null
$installMutex = $null
$lockHeld = $false
$downloadUrl = 'https://raw.githubusercontent.com/NVIDIA/DLSS/af199869c51cf2d71cc64d3db5064788ff38eb02/lib/Windows_x86_64/rel/nvngx_dlss.dll'
$runtimeHash = '139F682991C40B36695F0E9D8993901D276E0E7B1EEFD5E5C88D74AE714020D4'

try {
    if ($Inspect) {
        $installations = @()
        try { $installations = @(Find-SteamInstallations | Sort-Object -Unique) }
        catch { Write-Warning ('Steam discovery failed: ' + $_.Exception.Message) }
        if (!$GamePath -and $installations.Count -eq 1) { $GamePath = $installations[0] }
        $valid = Test-GameFolder $GamePath
        if ($valid) { $GamePath = (Get-Item -LiteralPath $GamePath).FullName }
        Write-GuiEvent 'inspection' @{
            Installations = $installations
            GamePath = $GamePath
            Valid = [bool] $valid
            Detected = [bool] ($valid -and $GamePath -in $installations)
            Loader = [bool] ($valid -and (Test-Path -LiteralPath (Join-Path $GamePath 'dinput8.dll') -PathType Leaf))
            Rtx = Test-NvidiaRtx
        }
        exit 0
    }
    if ($GuiOutput -and !$GamePath) { Stop-Setup 'invalid_game' 'Provide a valid game folder.' }
    if (!$GamePath) {
        $installations = @(Find-SteamInstallations | Sort-Object -Unique)
        if ($installations.Count -eq 1) {
            $GamePath = $installations[0]
        } else {
            if ($installations.Count -gt 1) {
                Write-Host 'Multiple Steam installations were found:'
                $installations | ForEach-Object { Write-Host "  $_" }
            }
            $GamePath = (Read-Host 'Paste the game folder (the one containing DivaMegaMix.exe)').Trim().Trim('"')
        }
    }
    if (!(Test-GameFolder $GamePath)) { Stop-Setup 'invalid_game' 'This folder does not contain DivaMegaMix.exe.' $GamePath }
    $script:game = (Get-Item -LiteralPath $GamePath).FullName
    if (Get-Process -Name DivaMegaMix -ErrorAction SilentlyContinue) {
        Stop-Setup 'game_running' 'Exit Project DIVA Mega Mix+ first, then run setup again.'
    }

    $lockHash = [Security.Cryptography.SHA256]::Create()
    try {
        $lockKey = [BitConverter]::ToString($lockHash.ComputeHash([Text.Encoding]::UTF8.GetBytes($game.ToUpperInvariant())))
    } finally {
        $lockHash.Dispose()
    }
    $installMutex = [Threading.Mutex]::new($false, "Local\Diva-Mod-Setup-$lockKey")
    try { $lockHeld = $installMutex.WaitOne(0) } catch [Threading.AbandonedMutexException] { $lockHeld = $true }
    if (!$lockHeld) { Stop-Setup 'already_running' 'Another installer is using this game folder.' }

    Write-Host "Game folder: $game"
    if (!(Test-Path -LiteralPath (Join-Path $game 'dinput8.dll') -PathType Leaf)) {
        Stop-Setup 'loader_missing' 'DivaModLoader is required. Install it through DMM or https://github.com/blueskythlikesclouds/DivaModLoader/releases, then run setup again.'
    }

    $loaderConfig = Join-Path $game 'config.toml'
    if (Test-Path -LiteralPath $loaderConfig -PathType Leaf) {
        $loaderSettings = [IO.File]::ReadAllText($loaderConfig)
        if ($loaderSettings -match '(?m)^\s*mods\s*=\s*["'']([^"'']+)["'']' -and $Matches[1] -notin @('mods', './mods', '.\mods')) {
            Stop-Setup 'custom_mods' 'This installation uses a custom mod folder. Install the files under payload\mods to your configured mod folder manually.' $Matches[1]
        }
        if ($loaderSettings -match '(?m)^\s*enabled\s*=\s*false\b') {
            Write-Warning 'The loader is disabled in the game config. Enable it before launching.'
            Write-GuiEvent 'loader_disabled' $null
        }
    }

    if ($Components -eq 'Auto') {
        if (Test-NvidiaRtx) { $Components = 'Both' }
        else {
            $Components = 'Physics'
            Write-Host 'No NVIDIA RTX adapter detected. Installing physics only. To override detection, run setup with -Components Both.'
        }
    }
    $dlss = $Components -in @('Both', 'DLAA')
    $physics = $Components -in @('Both', 'Physics')
    $controls = $false

    if ($dlss) {
        foreach ($name in @('DivaNativeDLSS.dll', 'config.toml', 'settings.ini')) {
            Add-Payload "mods\Diva Native DLSS\$name" -KeepExisting:($name -ne 'DivaNativeDLSS.dll')
        }
        Assert-PlainTarget 'nvngx_dlss.dll'
    }
    if ($physics) {
        foreach ($name in @('DivaPhysicsTiming.dll', 'config.toml', 'physics.ini')) {
            Add-Payload "mods\Diva Physics Timing\$name" -KeepExisting:($name -ne 'DivaPhysicsTiming.dll')
        }

        $reshadeConfig = Join-Path $game 'ReShade.ini'
        if (!$SkipControls -and (Test-Path -LiteralPath $reshadeConfig -PathType Leaf)) {
            $reshadeSettings = [IO.File]::ReadAllText($reshadeConfig)
            if ($reshadeSettings -match '(?m)^\s*AddonPath\s*=\s*([^\r\n]+)' -and $Matches[1].Trim() -notin @('.', '.\', './')) {
                Write-Warning 'ReShade has a custom add-on directory. Copy payload\DivaPhysicsControls.addon64 to that directory manually.'
                Write-GuiEvent 'custom_addons' $null
            } else {
                Add-Payload 'DivaPhysicsControls.addon64'
                $controls = $true
            }
        }
    }

    $runtimePath = Join-Path $game 'nvngx_dlss.dll'
    if ($dlss -and !(Test-Path -LiteralPath $runtimePath -PathType Leaf)) {
        $tempRuntime = Join-Path ([IO.Path]::GetTempPath()) ('diva-dlaa-' + [guid]::NewGuid().ToString('N') + '.tmp')
        Write-Host 'Downloading NVIDIA DLSS 310.2.1 (47 MiB) from the NVIDIA GitHub repository...'
        Write-GuiEvent 'download' $null
        try {
            $curl = Join-Path $env:SystemRoot 'System32\curl.exe'
            if (Test-Path -LiteralPath $curl -PathType Leaf) {
                $progressFlag = if ($GuiOutput) { '--silent' } else { '--progress-bar' }
                $curlArgs = @('--fail', '--location', $progressFlag, '--show-error',
                    '--connect-timeout', '20', '--max-time', '900', '--speed-limit', '512', '--speed-time', '45')
                if (!$env:HTTPS_PROXY -and !$env:ALL_PROXY) {
                    $uri = [uri] $downloadUrl
                    $proxy = [Net.WebRequest]::GetSystemWebProxy()
                    if (!$proxy.IsBypassed($uri)) {
                        $route = $proxy.GetProxy($uri)
                        if ($route -and $route.AbsoluteUri) { $curlArgs += @('--proxy', $route.AbsoluteUri) }
                    }
                }
                & $curl @curlArgs --output $tempRuntime $downloadUrl
                if ($LASTEXITCODE -ne 0) { throw "curl exited with $LASTEXITCODE" }
            } else {
                $ProgressPreference = 'SilentlyContinue'
                [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
                Invoke-WebRequest -Uri $downloadUrl -OutFile $tempRuntime -UseBasicParsing -TimeoutSec 900
            }
        } catch {
            Stop-Setup 'download_failed' "Could not download the NVIDIA runtime. Check your connection, or download it manually and place nvngx_dlss.dll next to DivaMegaMix.exe. URL: $downloadUrl" $downloadUrl
        }
        if ((Get-Sha256 $tempRuntime) -ne $runtimeHash) {
            Stop-Setup 'hash_failed' 'The NVIDIA runtime download failed SHA-256 verification.'
        }
        $additions.Insert(0, [pscustomobject]@{ Source = $tempRuntime; Target = $runtimePath })
    }

    if (Get-Process -Name DivaMegaMix -ErrorAction SilentlyContinue) {
        Stop-Setup 'game_running' 'The game started during setup. Exit it and run setup again.'
    }
    Write-GuiEvent 'copy' $null
    foreach ($entry in $additions) {
        $parent = Split-Path -Parent $entry.Target
        [IO.Directory]::CreateDirectory($parent) | Out-Null
        $stage = Join-Path $parent ('.diva-setup-' + [guid]::NewGuid().ToString('N') + '.tmp')
        $pending.Add($stage)
        [IO.File]::Copy($entry.Source, $stage, $false)
        [IO.File]::Move($stage, $entry.Target)
        $installed.Add($entry.Target)
        [void] $pending.Remove($stage)
    }

    if ($installed.Count -eq 0) { Write-Host 'Already installed. Existing settings were kept.' }
    else { Write-Host "Setup complete. Added $($installed.Count) files. Existing settings were kept." }
    Write-Host 'Refresh or reopen DMM, tick the mods you want, and launch the game from DMM.'
    if ($dlss) { Write-Host 'In a 3D PV: F4 toggles DLAA. F5 shows motion vectors.' }
    if ($physics) {
        Write-Host 'New physics settings: clothing at 30 Hz, native hair. The mod does not unlock FPS.'
        if ($controls) { Write-Host 'With add-on-enabled ReShade, look for Diva Physics Controls under Add-ons.' }
        else { Write-Host 'To change settings without ReShade, edit mods\Diva Physics Timing\physics.ini.' }
    }
    Write-GuiEvent 'success' @{ Added = $installed.Count; Controls = $controls }
} catch {
    $failure = $_.Exception
    $code = if ($failure.Data.Contains('Code')) { [string] $failure.Data['Code'] } else { 'unexpected' }
    $target = if ($failure.Data.Contains('Target')) { [string] $failure.Data['Target'] } else { '' }
    $rollbackFailed = $false
    foreach ($path in $pending) {
        try { [IO.File]::Delete($path) } catch {
            $rollbackFailed = $true
            Write-Warning ("Could not remove a temporary file: " + $path)
        }
    }
    foreach ($path in $installed) {
        try { [IO.File]::Delete($path) } catch {
            $rollbackFailed = $true
            Write-Warning ("Could not roll back a new file: " + $path)
        }
    }
    Write-GuiEvent 'error' @{ Reason = $code; Target = $target; Message = $failure.Message; RollbackFailed = $rollbackFailed }
    Write-Host ("Setup stopped: " + $failure.Message) -ForegroundColor Red
    exit 1
} finally {
    if ($tempRuntime) {
        try { [IO.File]::Delete($tempRuntime) } catch { Write-Warning 'Could not delete the temporary NVIDIA runtime.' }
    }
    if ($installMutex) {
        if ($lockHeld) { $installMutex.ReleaseMutex() }
        $installMutex.Dispose()
    }
}
