[CmdletBinding()]
param(
    [string] $GamePath,
    [string] $NeuralRuntimePath,
    [ValidateSet('Auto', 'Both', 'DLAA', 'Physics', 'Panels')]
    [string] $Components = 'Auto',
    [switch] $Uninstall,
    [switch] $CheckStatus,
    [switch] $CheckNeuralRuntime,
    [switch] $SkipInvalidNeuralRuntime,
    [switch] $SkipControls,
    [switch] $RepairPanels,
    [switch] $Inspect,
    [switch] $GuiOutput
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2.0

if ($Inspect -or $CheckStatus -or $CheckNeuralRuntime -or $GuiOutput) {
    [Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
}

function Write-GuiEvent([string] $Code, [object] $Data) {
    if ($Inspect -or $CheckStatus -or $CheckNeuralRuntime -or $GuiOutput) {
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
    $file = [IO.File]::OpenRead($Path)
    $algorithm = [Security.Cryptography.SHA256]::Create()
    try {
        return [BitConverter]::ToString($algorithm.ComputeHash($file)).Replace('-', '')
    } finally {
        $file.Dispose()
        $algorithm.Dispose()
    }
}

function Get-NeuralRuntime([string] $Path) {
    $result = @{ State = 'missing'; Version = ''; Sha256 = '' }
    if (![IO.File]::Exists($Path)) { return $result }
    try {
        $result.Sha256 = Get-Sha256 $Path
    } catch [IO.IOException], [UnauthorizedAccessException] {
        $result.State = 'unreadable'
        return $result
    }
    $result.State = 'invalid'
    if ($nrRuntimes.Contains($result.Sha256)) {
        $result.State = 'verified'
        $result.Version = $nrRuntimes[$result.Sha256]
    }
    return $result
}

function Test-GameFolder([string] $Path) {
    return $Path -and (Test-Path -LiteralPath (Join-Path $Path 'DivaMegaMix.exe') -PathType Leaf)
}

function Find-GameSession([string] $Folder) {
    $processes = @(Get-Process -Name DivaMegaMix -ErrorAction SilentlyContinue)
    if (!$processes.Count) { return @{ State = 'not_running' } }

    # Process.Path asks Windows to enumerate modules. Query only image path and
    # creation time so a normal installer can diagnose games launched by an elevated DMM.
    if (!('DivaSetupProcessQuery' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32.SafeHandles;

public static class DivaSetupProcessQuery
{
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern IntPtr OpenProcess(uint access, bool inherit, int pid);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool QueryFullProcessImageName(IntPtr process, uint flags, StringBuilder path, ref int size);
    [DllImport("kernel32.dll")]
    private static extern bool GetProcessTimes(IntPtr process, out long start, out long end, out long kernel, out long user);
    [DllImport("kernel32.dll")]
    private static extern bool CloseHandle(IntPtr handle);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
    private static extern uint GetFinalPathNameByHandle(SafeFileHandle file, StringBuilder path, int length, uint flags);

    public static string Read(int pid, out DateTime startUtc)
    {
        startUtc = DateTime.MinValue;
        const uint QueryLimitedInformation = 0x1000;
        IntPtr process = OpenProcess(QueryLimitedInformation, false, pid);
        if (process == IntPtr.Zero)
            return Marshal.GetLastWin32Error() == 87 ? "" : null; // A PID that has already disappeared.
        try
        {
            long start, end, kernel, user;
            if (!GetProcessTimes(process, out start, out end, out kernel, out user)) return null;
            if (end != 0) return "";
            var filename = new StringBuilder(32768);
            int length = filename.Capacity;
            if (!QueryFullProcessImageName(process, 0, filename, ref length)) return null;
            startUtc = DateTime.FromFileTimeUtc(start);
            return filename.ToString();
        }
        finally { CloseHandle(process); }
    }

    public static string Resolve(string path)
    {
        try
        {
            using (var file = File.Open(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
            {
                var fullPath = new StringBuilder(32768);
                var length = GetFinalPathNameByHandle(file.SafeFileHandle, fullPath, fullPath.Capacity, 0);
                return length > 0 && length < fullPath.Capacity ? fullPath.ToString() : null;
            }
        }
        catch (IOException) { return null; }
        catch (UnauthorizedAccessException) { return null; }
    }
}
'@
    }
    $exe = Join-Path $Folder 'DivaMegaMix.exe'
    $actualExe = [DivaSetupProcessQuery]::Resolve($exe)
    $unknown = $false
    foreach ($process in $processes) {
        $startUtc = [datetime]::MinValue
        $path = [DivaSetupProcessQuery]::Read($process.Id, [ref]$startUtc)
        if ($path -eq $exe) { return @{ State = 'running'; StartUtc = $startUtc; GamePid = $process.Id } }
        if ($path -eq '') { continue }
        $actualPath = if ($path) { [DivaSetupProcessQuery]::Resolve($path) } else { $null }
        if ($actualPath -and $actualPath -eq $actualExe) { return @{ State = 'running'; StartUtc = $startUtc; GamePid = $process.Id } }
        if (!$actualPath -or !$actualExe) { $unknown = $true }
    }
    return @{ State = if ($unknown) { 'inaccessible' } else { 'not_running' } }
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

function Assert-PlainTarget([string] $Relative, [switch] $Directory) {
    $target = $script:game
    $parts = @($Relative -split '[\\/]')
    for ($i = 0; $i -lt $parts.Count; $i++) {
        $target = Join-Path $target $parts[$i]
        $item = Get-Item -LiteralPath $target -Force -ErrorAction SilentlyContinue
        if (!$item) { continue }
        if (($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
            Stop-Setup 'target_blocked' "The target is a link. Use the actual game folder: $target" $target
        }
        if ($item.PSIsContainer -ne ($Directory -or $i -lt ($parts.Count - 1))) {
            Stop-Setup 'target_blocked' "A file or folder blocks the installation: $target" $target
        }
    }
}

function Move-Component([string] $Source, [string] $Destination, [bool] $Directory) {
    if ($Directory) { [IO.Directory]::Move($Source, $Destination) }
    else { [IO.File]::Move($Source, $Destination) }
}

function Uninstall-Components {
    # Directory moves must stay on the selected game's actual volume and never traverse links.
    $gameDirectory = [IO.DirectoryInfo]::new($game)
    for ($directory = $gameDirectory; $directory; $directory = $directory.Parent) {
        if (($directory.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
            Stop-Setup 'target_blocked' "The game path crosses a link. Select the actual game folder: $directory" $directory.FullName
        }
    }

    $selected = @($componentPaths | Where-Object { $Components -in @('Auto', 'Both', $_.Component) })
    $keepDlaa = $Components -eq 'Physics' -and (Test-Path -LiteralPath (Join-Path $game 'mods\Diva Native DLSS\DivaNativeDLSS.dll'))
    $keepPhysics = $Components -eq 'DLAA' -and (Test-Path -LiteralPath (Join-Path $game 'mods\Diva Physics Timing\DivaPhysicsTiming.dll'))
    if (!$keepDlaa -and !$keepPhysics) {
        $selected += [pscustomobject]@{ Relative = $panelsRelative; Directory = $true }
    }
    $targets = @(foreach ($entry in $selected) {
        Assert-PlainTarget $entry.Relative -Directory:$entry.Directory
        if (Test-Path -LiteralPath (Join-Path $game $entry.Relative)) { $entry }
    })
    if (!$targets.Count) {
        Write-Host 'The selected mods are already absent.'
        Write-GuiEvent 'uninstalled' @{ Removed = 0; Backup = '' }
        return
    }

    $backupName = '{0:yyyyMMdd-HHmmss}-{1}' -f (Get-Date), [guid]::NewGuid().ToString('N').Substring(0, 8)
    $backupRelative = Join-Path 'Diva Mod Installer Backups' $backupName
    Assert-PlainTarget $backupRelative -Directory
    $backup = Join-Path $game $backupRelative
    Write-GuiEvent 'uninstall' $null

    # Moving folder entries on the same volume preserves every original file, including user settings.
    foreach ($entry in $targets) {
        Assert-PlainTarget $entry.Relative -Directory:$entry.Directory
        $source = Join-Path $game $entry.Relative
        $destination = Join-Path $backup $entry.Relative
        [IO.Directory]::CreateDirectory((Split-Path -Parent $destination)) | Out-Null
        Move-Component $source $destination $entry.Directory
        $removed.Add([pscustomobject]@{ Source = $source; Destination = $destination; Directory = $entry.Directory })
    }

    Write-Host "Uninstalled the selected mods. Backup: $backup"
    Write-GuiEvent 'uninstalled' @{ Removed = $removed.Count; Backup = $backup }
}

function Add-Payload([string] $Relative, [switch] $KeepExisting, [string[]] $ReplaceHash = @(),
                     [string] $SourcePath = '', [string] $RequiredHash = '') {
    $source = if ($SourcePath) { $SourcePath } else { Join-Path $PSScriptRoot (Join-Path 'payload' $Relative) }
    $target = Join-Path $script:game $Relative
    Assert-PlainTarget $Relative
    if (!(Test-Path -LiteralPath $source -PathType Leaf)) {
        Stop-Setup 'missing_payload' "Missing package file: $Relative. Extract the entire ZIP first." $Relative
    }

    $previousHash = ''
    if (Test-Path -LiteralPath $target -PathType Leaf) {
        if ($KeepExisting -and !$ReplaceHash) { return }
        $targetHash = Get-Sha256 $target
        $sourceHash = if ($RequiredHash) { $RequiredHash } else { Get-Sha256 $source }
        if ($sourceHash -eq $targetHash) { return }
        if ($targetHash -in $ReplaceHash) {
            $previousHash = $targetHash
        } elseif ($KeepExisting) {
            return
        } else {
            Stop-Setup 'different_version' "Different version already installed: $Relative. Move that mod out of the game folder first if you want to replace it." $Relative
        }
    }
    $script:additions.Add([pscustomobject]@{
        Source = $source; Target = $target; PreviousHash = $previousHash; RequiredHash = $RequiredHash
    })
}

function Get-LoaderPriority([string] $Text) {
    # DML auto-discovers enabled mods when there is no explicit priority list.
    $root = Get-TomlRoot $Text
    $assignment = [regex]::Match($root, '(?m)^[ \t]*priority[ \t]*=[ \t]*')
    if (!$assignment.Success) { return }
    $array = [regex]::Match($root.Substring($assignment.Index + $assignment.Length),
        '^\[(?<items>(?:"(?:\\[^\r\n]|[^"\\\r\n])*"|''[^''\r\n]*''|#[^\r\n]*|[\s,])*)\]')
    if (!$array.Success) { Stop-Setup 'invalid_priority' 'Could not read the DML priority array. Check config.toml in the game directory.' $loaderConfig }
    $items = $array.Groups['items'].Value
    $valuePattern = '"(?:\\[^\r\n]|[^"\\\r\n])*"|''[^''\r\n]*'''
    $tokens = @([regex]::Matches($items, ('#[^\r\n]*|(?<name>' + $valuePattern + ')|,')) |
        Where-Object { !$_.Value.StartsWith('#') })
    if ($tokens.Count) {
        $expectName = $true
        foreach ($token in $tokens) {
            if ($token.Groups['name'].Success -ne $expectName) {
                Stop-Setup 'invalid_priority' 'Could not read the DML priority array. Check config.toml in the game directory.' $loaderConfig
            }
            $expectName = !$expectName
        }
    }
    $loaded = @($tokens | Where-Object { $_.Groups['name'].Success } | ForEach-Object { $_.Value.Substring(1, $_.Length - 2) })
    return @{ Names = $loaded; Tokens = $tokens; Start = $assignment.Index + $assignment.Length + 1 }
}

function Add-LoaderPriority([string[]] $Names) {
    Assert-PlainTarget 'config.toml'
    if (!(Test-Path -LiteralPath $loaderConfig -PathType Leaf)) { return }
    $hash = Get-Sha256 $loaderConfig
    $text = [IO.File]::ReadAllText($loaderConfig)
    $priority = Get-LoaderPriority $text
    if (!$priority) { return }
    $tokens = $priority.Tokens
    $extra = @($Names | Where-Object { $_ -notin $priority.Names })
    if (!$extra.Count) { return }
    $extraText = ($extra | ForEach-Object { '"' + $_ + '"' }) -join ', '
    $arrayStart = $priority.Start
    if (!$tokens.Count) {
        $updated = $text.Insert($arrayStart, $extraText)
    } else {
        $last = $tokens[-1]
        $insert = if ($last.Value -eq ',') { ' ' + $extraText + ',' } else { ', ' + $extraText }
        $updated = $text.Insert($arrayStart + $last.Index + $last.Length, $insert)
    }
    $script:priorityTemp = Join-Path ([IO.Path]::GetTempPath()) ('diva-priority-' + [guid]::NewGuid().ToString('N') + '.tmp')
    [IO.File]::WriteAllText($script:priorityTemp, $updated)
    $script:additions.Add([pscustomobject]@{
        Source = $script:priorityTemp; Target = $loaderConfig; PreviousHash = $hash; RequiredHash = ''
    })
}

function Get-BinaryState([string] $Folder, [string] $Relative, [string[]] $Previous) {
    if (!$Folder) { return 'absent' }
    $target = Join-Path $Folder $Relative
    if (![IO.File]::Exists($target)) { return 'absent' }
    try {
        $installedHash = Get-Sha256 $target
        if ($installedHash -eq (Get-Sha256 (Join-Path $PSScriptRoot "payload\$Relative"))) { return 'same' }
        if ($installedHash -in $Previous) { return 'upgrade' }
    } catch { return 'unknown' }
    return 'unknown'
}

function Test-ModEnabled([string] $Relative) {
    Assert-PlainTarget (Join-Path $Relative 'config.toml')
    $manifest = Join-Path $game (Join-Path $Relative 'config.toml')
    return !(Test-Path -LiteralPath $manifest -PathType Leaf) -or
        (Get-EnabledSetting ([IO.File]::ReadAllText($manifest))) -ne 'false'
}

$script:additions = [Collections.Generic.List[object]]::new()
$installed = [Collections.Generic.List[string]]::new()
$replaced = [Collections.Generic.List[object]]::new()
$removed = [Collections.Generic.List[object]]::new()
$pending = [Collections.Generic.List[string]]::new()
$tempRuntime = $null
$script:priorityTemp = $null
$installMutex = $null
$lockHeld = $false
$downloadUrl = 'https://raw.githubusercontent.com/NVIDIA/DLSS/af199869c51cf2d71cc64d3db5064788ff38eb02/lib/Windows_x86_64/rel/nvngx_dlss.dll'
$runtimeHash = '139F682991C40B36695F0E9D8993901D276E0E7B1EEFD5E5C88D74AE714020D4'
# Keep these fingerprints in sync with src/neural.cpp.
$nrRuntimes = [ordered]@{
    '4B8D19BC3EFF58A084F5ECA7489C921501C203450169FB82FF4F649A4482BA05' = '310.8.0.0'
    '984BEE0F775C277D5829B8FD6775D53A7B0F75396C852B3AAF06A18375F81014' = '310.8.0.0'
    '8270B350CD82DE5CE89806872CDD6B6A9249B80836B91BBEB3573470744CC206' = '310.8.0.0'
    '6EB209E764F39872625DEBD6ABAF45E2BB6322F6F270F781F70C059AE30B3927' = '310.8.SF.0'
    'CDFA6C1EC784867182164C7836F324F087B5C9F374D0C9FE46F54999FEABF3ED' = '310.9.16.0'
}
$oldDlaaHash = @('C098F97839E922DBDF5C7311D3B1A77BFEBA8A84AA9D3952325484B7296CC150',
                 'E41D0188153DF575D41405A5CCC6C93E1A8B3A74DCCF7A7D15E7D287C1EAD1DF', '28F4B159CCDB741B28C21C2E572922EC8490EECD27D1DC0539F8EB3706F2C656',
                 '316D404CB41A1163EB629D7ADC2D5AFA150E0E9948F0F0B4CA8DD6AA8688A49B',
                 '19998E1B3F660D65751A9BAE0D6EF7B427ED5B92BECED5554FC4862A713B9E44', '6CE6136862854752345F826544706F0071C53436C940922C03A1A0BBC01FC69A', '0614E6404A9AE92B6FB2A231661E0CD67728FF38B21A9F255F46840D1CC83977', 'D0494E9F2D6AB8BFC7C207D9545571EBAA2DE997C268ECC3EB22D58D69D9BB8C',
                 '799F4467C3D8CBB9D119217B7C57E974742F11C51481B08D18E696D187C5A3A4', '08EBDC020375CE165B81144427A8C3C727B2F3D408432868B119163CA1924CC8')
$oldPhysicsHash = 'AF23F46F1946B523EF4D812570B66D123AA0D8E2D3F8386E69547E226C463FEA'
$oldControlsHash = '2720F6011944390DF2AF2C2EF5696303FC7346C49DB0BAC9AC0AF5EF49E94FEF'
$oldDlaaConfigHash = @('1FB3CBCAABE06A83C70EFD1CD1831C5A7DD628E88E6732D83A17F70C344D1802', 'BD7468CBF324989515CB1812E4EADF72C4D75DD6FEB09889A07EC7275E7382A6',
                       'A5C3E0BDD26937CF14F610E54B4E5CC581C0BB1E7C97E8AECF801FBB9BB06F3E',
                       '5303195C507073492A55AFEC3430B68C2ECA841CFFB0DFCE7FB49DD42E437586',
                       '84457B52AA2C7737650BA9D23829FF1A439A449B255AE1C048181B0D12C48D01', 'F0F2AC96D86ECE055FBC6D5FA2D96B47E23FC5F0EFAA9FA951B47A3469365105', '3E73E8453106ED3403289415614BEC52D07DC1B19EAA617FDFFE13F33C0C3BEE', '5C5193C389B40A3C5574F62CD31C76356DDF0D45434A12670EAC6B00FDB63178',
                       '19F514D657B04A1EBB4BCB86A0BFDF2FA59BA1F0567EAFA5301CFEF7C2464E4B', 'F6A5A818D3EE3693D3CA66C0EB328A7BC786F12B6396EE5CAFE29B115282A684')
$nrRelative = 'mods\Diva Native DLSS\nr-runtime\nvngx_dlssnr.dll'
$panelsRelative = 'mods\Diva Mod Panels'
$previousPanels = @{
    'ui\fonts\font-4.woff2' = @('AF99F2505A268B02C8B2FFB3ABF7BE0C900BF8CB2E82819594B5FC82845276F8')
    'ui\fonts\font-3.woff2' = @('6C18D579FD87C3776BE068B762CBC83FDE3ACB543D49EABD3ADE842EB987E887')
    'ui\fonts\font-2.woff2' = @('51CA196F49A33E79E7870FF88EBD2829A3F627A51E7D690986618F0E7AD2B52D')
    'ui\fonts\font-1.woff2' = @('83C005D49D8A6A50474C73A5A36AC0468076E9C4A29DA7BDB14995D80560A5BE')
    'ui\tailwind-f.css' = @('2D805E53404D6929E4A45B9909445D6274A857424332371CF0DAB1323DA6057A')
    'ui\fonts.css' = @('DFD4F3E11041D75D325C174453C6FDD2F05B39B0433C1139979D866EAFAC6AE3')
    'licenses\outfit-OFL.txt' = @('C676351BF8576B9ABA743CD5EAA8C0E7EE0D51F805D720447B4DF4DDB6A2E416')
    'licenses\notosans-OFL.txt' = @('CEE9892F9F0CC8FE882C9E9537EE6A89621D86EE7CEAF70B02E2B2B1C25C061A')
    'licenses\MaterialSymbols-LICENSE.txt' = @('58D1E17FFE5109A7AE296CAAFCADFDBE6A7D176F0BC4AB01E12A689B0499D8BD')
    'licenses\jetbrainsmono-OFL.txt' = @('B2FE5E8987594E9FFD1D2CA52A2F5D73EB8335243893C5D6254B5AD69269591D')
    'WebView2Loader.dll' = @('86545B66CDB0603BC26B626FB9AD610CB6E71F28D468F5EA66DF23B03DDA96D5')
    'WebView2-LICENSE.txt' = @('0AF8F1B807512AAE39C2AC1AA4D0CAE65CABECB6FD554B8439A5162A0D6ECA55')
    'Microsoft.Web.WebView2.Core.dll' = @('4B50632E5DDFB83B185EBDDEB5E1FB233A05AEEDA9CFDEC96BEE269E11C5B49D')
    'LICENSE' = @('53E2835BA0AC555D81804EB68B3408C74E4B89658CBD25625F8B1B81755B126A')
    'DivaModPanels.dll' = @('126132ABE43A136EBAF3EDA8CCCB0D7E4F8EDB0D3C5750EC5381C1A2A757735D', 'BF8FD534895D8E141EA9FBB8F21636E6A60E32F4FFC364EF0D46D02055BE0FB0', 'E07F3B168564CC65995C69A5ECF4388AD052AEBF54BC3B5CA8EE5347A9A45369', '4B06AE2F1387800C01E5AC4D856848CEE983DE366260CB0E9A8D096AA2FAB5D3', '82C11AEC777EEF3A62B20430DFFBAE767105DAD7E804B32A914E0E766B15234E', '7A230C87AFA7EF5A1CF7D79D6ACEB978D88CC2958B66315F736D23AE01F7BA25', 'A5C2A1F6FEAFAD3914DBAEC218318F9425A94377A2B2694F16FF354FF33A89A1', '12DCE77D485B81E3AFB2DF91E5003AFCAE699047D10E7FD33428BDCEBA225186', 'AE312F61CB73B8EA58826E585061618551DC6054C89F3336F82254A2339868AB')
    'Diva Mod Settings.exe' = @('2395FA2D9C4654B9D5DE58D694D91D0512CA79911FFD3E606CC47DBA10CC6FAE', 'A05A6050A0F7798FD7227CD1C354E35A8CB5A3F327EE756BCF6549BA5299E84D', 'A7D9031E611D3F3EE6D6F84AC9199E4B926EC57898D4201A4E8CEB098DC41404', 'B55C9861A377999F8C78EC52AD77024F5EB0C68C84701A3C3A7A42475E528E89', '22B48482EB317061406668924724A182DB092A7C5CAA5A52437BBAD55047F44C', 'F5792FA7F1CAD31647BA0AFA9202FCC4C0F525A0843774BB66986FDF32087F30', 'AB43BB61F2BF586FA8F71A4F3A43D1F19D34143135DB3FB753AE1E90B5CB9A51', '57CDA1BC778AC1854496C187F622E2EA09ED0C31B73890D17507E5539DB86094', 'A46AC583304CA96B29448F5A716E910004401C92276F6B874FA160EEF1D50EEA')
    'config.toml' = @('ED375F006FF0A09EB584DC0147FBACF5DB21ADEADD2EC9B26470E03BDE562B05', 'CD74AB0813D6B23408A6325CCF2BC0171125CE21287E186E02480D9897D8B428', '6BAA10EE16CFCCEA8A411A9DA47FEB326AEFC7317A6339B23E8E76C5A6469ADA', '0B6E6E3ACC7771A6F12737888C9C59B425D3971CEFBE4B17D3059B635FE0969B', '77908B8BFF71193E0CF5CA57C35F580994ABCC880E6FB212A8FA0EFCC22F4DE7', '1174158E65825504C4A61E5CC4152C4B07558F3559A7B1C650C66E9ED4C10C8A', '73BA22C499BD41AF89856E2F5D0C560E529300B3A37713DFA1C15DC39884C131', 'B7F139AA0F4E5A780D4DD9368A9F8E5F9CB1A416006B7141F7DA661AB0BFB6B6')
    'README.txt' = @('9E10195FC8F0EC9CC5C6607AA8C6B173B14050E6EE08AE3A2036151949947724', 'F16FCAFD6537E2E62DBA90DD7C3590B77C886A203FD6BABC0B4FBE14752564D8', '03E3B43A82FE0EE691788E3DFB189131FDFFC6067381674F1A29784605153A0E', '20F5851F4FCE23DB9B2BD6FB2A46BB395A84B66F02217C58E45E6FB1A9C2C2CB', '78536BAE15F8F7AD21B0BC4934815FD6A795F396F7244B1ABA479FA8A442F1F9', 'D791810FD6CE73C2A9A1E06D2588F6ACE9CB1E0858954E51B5FBF2BCA9C12580', '299DFC711C649A6166465CB0F6703064275762EFBB8DC11092B385EF8E4B0BDE', '6E2E90891172EF19588F83E1F9139A1DAE409787649BAA6F2E42371231D0862B')
    'ui\index.html' = @('719E06D6BD46BF202FF2D2F5C1F42CEC9C8A38409EB91EEF78F025DCBCB30C26', '1D66708FD88F1D3B88D91D85112EA7E455742CB0A97A72E7B480D5DDB6A8F68B', '23B9953A4B429D208422E23AD72772219241BFA1D8DE80C89968B6BCBB58A568', '56342ADA93CFE7E204CA5EC24809B74A413460E782A5E814CCD6DDBB0CE77FFF', '59EAA36FDF852EF6DBAD3B983BE55F364C6EC507FC39EA606BC37637A1DDE614', 'B8B1CE544D7F6F35D9B804786B85B374A7FC11A4911A8A2BC46655916E4DCB1B')
    'ui\panel.js' = @('2A01E76818E9FBFFAD03CC1E57579F3BA1ED360B44C1B7CB9F7C4D27FBB06B6D', '86CB8F4EAB308801EF6A2C850359C5E4F3DDD6502C5A8EB25C17D8BEBA36F466', 'E4EB06A382626FAE56D601C6B2021D091D369015DE4C0A2823133D81A10BC399', '30E9FF54855498DFE0480A182FCBC456591F6D7BCE74C308245650180CDAD05D', '80FFA76CDAF59D3E6B6162C30A3ECB3B63562D43BBE52BD1E0997CB0763D88C0', '9DB98D09EA518CC469B25E34A933E452A09492F76B1E602BF53F4F461F6F764D')
    'ui\panel.css' = @('005D00C13ED8423F0BC953BB48BEED770C4B8F6C01B2D7CAC66E5E8CBEBD6462', '12AE3456FFF282DE818D936C86E514DC7383DFF6A878C3468A718933E6583FA8', 'A3B4CF621DEFD0587139B557D2D8B9E12B1A61ECDECB951564C3C06611BD5DDE', 'C4ED911735B4ADB9CDED0D828963C7D3A4C932D0585D7C493E3D2984BB23C684', 'F0819DCED57D4F1606D71F838EECFB6C81F4D3047260EBA1D892A711907473FE', 'B8782CF66E6605FB011C4E34A305BC8624376362E01D6982AE4EA848F095C2F1')
}
$componentPaths = @(
    [pscustomobject]@{ Component = 'DLAA'; Relative = 'mods\Diva Native DLSS'; Directory = $true }
    [pscustomobject]@{ Component = 'Physics'; Relative = 'mods\Diva Physics Timing'; Directory = $true }
    [pscustomobject]@{ Component = 'Physics'; Relative = 'DivaPhysicsControls.addon64'; Directory = $false }
)

try {
    if ($RepairPanels -and ($Components -ne 'Panels' -or $Uninstall -or $CheckStatus -or $Inspect -or $CheckNeuralRuntime)) {
        Stop-Setup 'bad_repair' 'RepairPanels requires a panel-only installation.'
    }
    . (Join-Path $PSScriptRoot 'RenderingStatus.ps1')
    if ($CheckNeuralRuntime) {
        $selection = Get-NeuralRuntime $NeuralRuntimePath
        $selection.SupportedRuntimes = ($nrRuntimes.GetEnumerator() | ForEach-Object {
            "$($_.Value)  SHA-256  $($_.Key)"
        }) -join "`n"
        Write-GuiEvent 'neural_runtime_check' $selection
        exit 0
    }
    if ($CheckStatus) {
        if (!(Test-GameFolder $GamePath)) { Stop-Setup 'invalid_game' 'This folder does not contain DivaMegaMix.exe.' $GamePath }
        Write-GuiEvent 'status' (Get-RenderingStatus (Get-Item -LiteralPath $GamePath).FullName)
        exit 0
    }
    if ($Inspect) {
        $installations = @()
        try { $installations = @(Find-SteamInstallations | Sort-Object -Unique) }
        catch { Write-Warning ('Steam discovery failed: ' + $_.Exception.Message) }
        if (!$GamePath -and $installations.Count -eq 1) { $GamePath = $installations[0] }
        $valid = Test-GameFolder $GamePath
        if ($valid) { $GamePath = (Get-Item -LiteralPath $GamePath).FullName }
        $nrFile = if ($valid) { Join-Path $GamePath $nrRelative }
        $nr = Get-NeuralRuntime $nrFile
        $folder = if ($valid) { $GamePath } else { '' }
        Write-GuiEvent 'inspection' @{
            DlaaBinary = Get-BinaryState $folder 'mods\Diva Native DLSS\DivaNativeDLSS.dll' $oldDlaaHash
            PhysicsBinary = Get-BinaryState $folder 'mods\Diva Physics Timing\DivaPhysicsTiming.dll' @($oldPhysicsHash)
            PanelBinary = Get-BinaryState $folder 'mods\Diva Mod Panels\Diva Mod Settings.exe' $previousPanels['Diva Mod Settings.exe']
            Installations = $installations
            GamePath = $GamePath
            Valid = [bool] $valid
            Detected = [bool] ($valid -and $GamePath -in $installations)
            Loader = [bool] ($valid -and (Test-Path -LiteralPath (Join-Path $GamePath 'dinput8.dll') -PathType Leaf))
            Rtx = Test-NvidiaRtx
            NeuralFilePresent = $nr.State -ne 'missing'
            NeuralFileState = $nr.State
            NeuralVersion = $nr.Version
            HasDlaa = [bool] ($valid -and (Test-Path -LiteralPath (Join-Path $GamePath 'mods\Diva Native DLSS') -PathType Container))
            HasPhysics = [bool] ($valid -and ((Test-Path -LiteralPath (Join-Path $GamePath 'mods\Diva Physics Timing') -PathType Container) -or
                         (Test-Path -LiteralPath (Join-Path $GamePath 'DivaPhysicsControls.addon64') -PathType Leaf)))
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
    if ((Find-GameSession $game).State -ne 'not_running') {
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
    if (!$Uninstall -and !(Test-Path -LiteralPath (Join-Path $game 'dinput8.dll') -PathType Leaf)) {
        Stop-Setup 'loader_missing' 'DivaModLoader is required. Install it through DMM or https://github.com/blueskythlikesclouds/DivaModLoader/releases, then run setup again.'
    }

    $loaderConfig = Join-Path $game 'config.toml'
    if (Test-Path -LiteralPath $loaderConfig -PathType Leaf) {
        $loaderSettings = [IO.File]::ReadAllText($loaderConfig)
        if ($loaderSettings -match '(?m)^\s*mods\s*=\s*["'']([^"'']+)["'']' -and $Matches[1] -notin @('mods', './mods', '.\mods')) {
            if ($Uninstall) {
                Stop-Setup 'custom_mods' 'This installation uses a custom mod folder. Move the selected mods out of that folder manually.' $Matches[1]
            }
            Stop-Setup 'custom_mods' 'This installation uses a custom mod folder. Install the files under payload\mods to your configured mod folder manually.' $Matches[1]
        }
        if ((Get-EnabledSetting $loaderSettings) -eq 'false') {
            Write-Warning 'The loader is disabled in the game config. Enable it before launching.'
            Write-GuiEvent 'loader_disabled' $null
        }
    }

    if ($Uninstall) {
        Uninstall-Components
        exit 0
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
    if ($Components -eq 'Panels' -and
        !(Test-Path -LiteralPath (Join-Path $game 'mods\Diva Native DLSS\DivaNativeDLSS.dll') -PathType Leaf) -and
        !(Test-Path -LiteralPath (Join-Path $game 'mods\Diva Physics Timing\DivaPhysicsTiming.dll') -PathType Leaf)) {
        Stop-Setup 'panels_need_mod' 'Install Diva Native DLSS or Diva Physics Timing before repairing the panels.'
    }
    $controls = $false
    if ($NeuralRuntimePath -and !$dlss) {
        Stop-Setup 'nr_needs_dlaa' 'Neural rendering requires the Diva Native DLSS component.'
    }

    $nr = @{ State = 'missing'; Version = '' }
    $nrImported = $false
    $nrSkipped = ''
    if ($dlss) {
        Add-Payload 'mods\Diva Native DLSS\DivaNativeDLSS.dll' -ReplaceHash $oldDlaaHash
        Add-Payload 'mods\Diva Native DLSS\config.toml' -KeepExisting -ReplaceHash $oldDlaaConfigHash
        Add-Payload 'mods\Diva Native DLSS\settings.ini' -KeepExisting
        Add-Payload 'mods\Diva Native DLSS\nr-shim\nvngx.dll' -ReplaceHash @('72DEF3C137C1385502F178829CA2D9F47EED2A61AD9754885DF9B263FD9F990D')
        if ($NeuralRuntimePath) {
            $selection = Get-NeuralRuntime $NeuralRuntimePath
            if ($selection.State -eq 'verified') {
                Assert-PlainTarget $nrRelative
                $runtimeTarget = Join-Path $game $nrRelative
                $existingHash = if ([IO.File]::Exists($runtimeTarget)) { Get-Sha256 $runtimeTarget } else { '' }
                Add-Payload $nrRelative -SourcePath $NeuralRuntimePath -RequiredHash $selection.Sha256 -ReplaceHash @($existingHash)
                $nrImported = $true
                $nr = $selection
            } elseif ($SkipInvalidNeuralRuntime) {
                $nrSkipped = $selection.State
                Write-Warning "Skipped the selected optional neural runtime ($nrSkipped). Installing the selected mods."
            } else {
                Stop-Setup 'nr_invalid' "The selected file could not be verified as a compatible neural runtime ($($selection.State))."
            }
        }
        if (!$nrImported) {
            $nr = Get-NeuralRuntime (Join-Path $game $nrRelative)
            if ($nr.State -in @('invalid', 'unreadable')) {
                Write-Warning 'The existing neural runtime could not be verified. Select a compatible DLL to repair neural rendering.'
            }
        }
        Assert-PlainTarget 'nvngx_dlss.dll'
    }
    if ($physics) {
        Add-Payload 'mods\Diva Physics Timing\DivaPhysicsTiming.dll' -ReplaceHash $oldPhysicsHash
        Add-Payload 'mods\Diva Physics Timing\config.toml' -KeepExisting
        Add-Payload 'mods\Diva Physics Timing\physics.ini' -KeepExisting

        $reshadeConfig = Join-Path $game 'ReShade.ini'
        if (!$SkipControls -and (Test-Path -LiteralPath $reshadeConfig -PathType Leaf)) {
            $reshadeSettings = [IO.File]::ReadAllText($reshadeConfig)
            if ($reshadeSettings -match '(?m)^\s*AddonPath\s*=\s*([^\r\n]+)' -and $Matches[1].Trim() -notin @('.', '.\', './')) {
                Write-Warning 'ReShade has a custom add-on directory. Copy payload\DivaPhysicsControls.addon64 to that directory manually.'
                Write-GuiEvent 'custom_addons' $null
            } else {
                Add-Payload 'DivaPhysicsControls.addon64' -ReplaceHash $oldControlsHash
                $controls = $true
            }
        }
    }

    $panelFiles = Get-PanelManifest
    $panelConfig = Join-Path $game (Join-Path $panelsRelative 'config.toml')
    $panelDisabled = $false
    foreach ($name in $panelFiles.Keys) {
        $relative = Join-Path $panelsRelative $name
        Assert-PlainTarget $relative
        $sourceFile = Join-Path $PSScriptRoot (Join-Path 'payload' $relative)
        if (![IO.File]::Exists($sourceFile) -or (Get-Sha256 $sourceFile) -ne $panelFiles[$name]) {
            Stop-Setup 'missing_payload' "Missing or damaged panel file: $name. Extract the entire ZIP first." $relative
        }
        $hashes = if ($previousPanels.ContainsKey($name)) { @($previousPanels[$name]) } else { @() }
        $panelTarget = Join-Path $game $relative
        if ($RepairPanels -and [IO.File]::Exists($panelTarget)) {
            # Explicit repair may replace damaged managed files. The normal
            # transaction backs up originals and checks for concurrent changes.
            $currentHash = Get-Sha256 $panelTarget
            if ($name -eq 'config.toml' -and $currentHash -notin $hashes -and (Test-PanelConfig (Read-StatusText $panelTarget))) { continue }
            $hashes = @($currentHash)
        }
        Add-Payload $relative -KeepExisting:($name -eq 'config.toml' -and !$RepairPanels) -ReplaceHash @($hashes) -RequiredHash $panelFiles[$name]
    }
    if (!$RepairPanels -and [IO.File]::Exists($panelConfig) -and !(Test-PanelConfig (Read-StatusText $panelConfig))) {
        $panelDisabled = $true
        Write-Warning 'The existing panel is disabled or its DLL entry is invalid. Use Repair and enable panels.'
        Write-GuiEvent 'panel_disabled' $null
    }
    $priorityNames = @(foreach ($name in @('Diva Native DLSS', 'Diva Physics Timing', 'Diva Mod Panels')) {
        $selected = ($name -eq 'Diva Mod Panels') -or ($dlss -and $name -eq 'Diva Native DLSS') -or
            ($physics -and $name -eq 'Diva Physics Timing')
        if ($name -eq 'Diva Mod Panels') {
            if (!$panelDisabled) { $name }
        } elseif ($selected -and (Test-ModEnabled (Join-Path 'mods' $name))) { $name }
    })
    Add-LoaderPriority $priorityNames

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
        $additions.Insert(0, [pscustomobject]@{
            Source = $tempRuntime; Target = $runtimePath; PreviousHash = ''; RequiredHash = $runtimeHash
        })
    }

    if ((Find-GameSession $game).State -ne 'not_running') {
        Stop-Setup 'game_running' 'The game started during setup. Exit it and run setup again.'
    }
    Write-GuiEvent 'copy' $null
    foreach ($entry in $additions) {
        $parent = Split-Path -Parent $entry.Target
        [IO.Directory]::CreateDirectory($parent) | Out-Null
        $stage = Join-Path $parent ('.diva-setup-' + [guid]::NewGuid().ToString('N') + '.tmp')
        $pending.Add($stage)
        [IO.File]::Copy($entry.Source, $stage, $false)
        if ($entry.RequiredHash -and (Get-Sha256 $stage) -ne $entry.RequiredHash) {
            Stop-Setup 'source_changed' 'An installation file changed after it was validated. Retry with the original file.'
        }
        if ($entry.PreviousHash) {
            if (!(Test-Path -LiteralPath $entry.Target -PathType Leaf) -or
                (Get-Sha256 $entry.Target) -ne $entry.PreviousHash) {
                Stop-Setup 'target_changed' 'A mod file changed during setup. Close any other installer and try again.'
            }
            $backup = $entry.Target + '.before-diva-setup-' + [guid]::NewGuid().ToString('N') + '.bak'
            [IO.File]::Replace($stage, $entry.Target, $backup)
            $replaced.Add([pscustomobject]@{ Target = $entry.Target; Backup = $backup })
        } else {
            [IO.File]::Move($stage, $entry.Target)
            $installed.Add($entry.Target)
        }
        [void] $pending.Remove($stage)
    }

    if ($installed.Count -eq 0 -and $replaced.Count -eq 0) { Write-Host 'Already installed. Existing settings were kept.' }
    else { Write-Host "Setup complete. Added $($installed.Count) files. Existing settings were kept." }
    if ($replaced.Count) {
        Write-Host "Updated $($replaced.Count) files from a previous version. Backups:"
        $replaced | ForEach-Object { Write-Host "  $($_.Backup)" }
    }
    if (!$panelDisabled) { Write-Host 'Launch from DMM. In the game press Ctrl+F8 for the shared settings panel.' }
    if ($dlss) { Write-Host 'Open Neural Rendering in the shared panel to control DLAA, NR and their shortcuts.' }
    if ($nrImported) { Write-Host "Verified neural rendering runtime $($nr.Version) is ready. Use only one neural rendering path." }
    if ($physics) {
        Write-Host 'New physics settings: clothing at 30 Hz, native hair. The mod does not unlock FPS.'
        if ($controls) { Write-Host 'With add-on-enabled ReShade, look for Diva Physics Controls under Add-ons.' }
    }
    Write-GuiEvent 'success' @{
        Added = $installed.Count; Updated = $replaced.Count; Controls = $controls;
        NeuralImported = $nrImported; NeuralFileState = $nr.State; NeuralVersion = $nr.Version; NeuralImportSkipped = $nrSkipped
    }
} catch {
    $failure = $_.Exception
    $code = if ($failure.Data.Contains('Code')) { [string] $failure.Data['Code'] } else { 'unexpected' }
    $target = if ($failure.Data.Contains('Target')) { [string] $failure.Data['Target'] } else { '' }
    $rollbackFailed = $false
    for ($i = $removed.Count - 1; $i -ge 0; $i--) {
        $entry = $removed[$i]
        try { Move-Component $entry.Destination $entry.Source $entry.Directory }
        catch {
            $rollbackFailed = $true
            Write-Warning ("Could not restore the original file or folder from: " + $entry.Destination)
        }
    }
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
    for ($i = $replaced.Count - 1; $i -ge 0; $i--) {
        $entry = $replaced[$i]
        try {
            if (Test-Path -LiteralPath $entry.Target -PathType Leaf) {
                [IO.File]::Replace($entry.Backup, $entry.Target, [NullString]::Value)
            } else {
                [IO.File]::Move($entry.Backup, $entry.Target)
            }
        } catch {
            $rollbackFailed = $true
            Write-Warning ("Could not restore the original file from: " + $entry.Backup)
        }
    }
    Write-GuiEvent 'error' @{ Reason = $code; Target = $target; Message = $failure.Message; RollbackFailed = $rollbackFailed }
    Write-Host ("Setup stopped: " + $failure.Message) -ForegroundColor Red
    exit 1
} finally {
    if ($script:priorityTemp) {
        try { [IO.File]::Delete($script:priorityTemp) } catch { Write-Warning 'Could not delete the temporary loader config.' }
    }
    if ($tempRuntime) {
        try { [IO.File]::Delete($tempRuntime) } catch { Write-Warning 'Could not delete the temporary NVIDIA runtime.' }
    }
    if ($installMutex) {
        if ($lockHeld) { $installMutex.ReleaseMutex() }
        $installMutex.Dispose()
    }
}
