param([Parameter(Mandatory)][string] $Package, [switch]$Online, [string]$PreviousZip)
$ErrorActionPreference = 'Stop'
$Package = (Get-Item -LiteralPath $Package).FullName
$assembly = [Reflection.Assembly]::LoadFrom((Join-Path $Package 'Diva Mod Installer.exe'))
$type = $assembly.GetType('ReleaseUpdate',$true)
$static = [Reflection.BindingFlags]'Static,NonPublic'
$inst = [Reflection.BindingFlags]'Instance,NonPublic'
function Assert-Test($test,$reason) { if (!$test) { throw $reason } }
function Compare-Update($a,$b) { $type.GetMethod('Compare',$static).Invoke($null,@($a,$b)) }
function Read-Feed($text) { $type.GetMethod('Parse',$static).Invoke($null,@($text)) }
function Get-FieldValue($obj,$name) { $type.GetProperty($name,$inst).GetValue($obj,$null) }
$token=[Threading.CancellationToken]::None
if ($Online) {
    $release = $type.GetMethod('Check',$static).Invoke($null,@($token))
    $version = Get-FieldValue $release 'Version'
    $hash = Get-FieldValue $release 'Hash'
    Write-Output "Public feed: $version $hash"
    Assert-Test ($hash -match '^[0-9a-f]{64}$') 'No valid GitHub asset digest'
    $uri=$type.GetProperty('ArchiveUrl',$inst).GetValue($release,$null)
    $bytes=$type.GetMethod('ReadHttps',$static).Invoke($null,@($uri,(Get-FieldValue $release 'Size'),$token,$null))
    $exe=$type.GetMethod('Unpack',$inst).Invoke($release,@($bytes,(Get-Location).Path,$token))
    Assert-Test (Test-Path -LiteralPath $exe) 'Download or extraction failed'
    Write-Output 'Public ZIP downloaded and checked, not executed.'
    exit 0
}
Assert-Test ((Compare-Update '1.4.0-rc.5.1' '1.4.0-rc.5') -gt 0) 'Patch level'
Assert-Test ((Compare-Update '1.4.0-rc.10' '1.4.0-rc.9') -gt 0) 'Numeric RC'
Assert-Test ((Compare-Update '1.4.0' '1.4.0-rc.10') -gt 0) 'Stable'
Assert-Test ((Compare-Update '1.5.0-rc.1' '1.4.0') -gt 0) 'Next minor'
Assert-Test ((Compare-Update '1.4.0-rc.5.2' '1.4.0-rc.5.2') -eq 0) 'Equal'
$feed='[{"tag_name":"easy-setup-v99.0.0","draft":true},{"tag_name":"v4.0.0"},{"tag_name":"easy-setup-v1.4.0-rc.5.1","prerelease":true,"assets":[{"name":"Diva-Mods-Easy-Setup-1.4.0-rc.5.1.zip","state":"uploaded","size":25,"digest":"sha256:HASH"}]},{"tag_name":"easy-setup-v1.4.0-rc.5"}]'
$release=Read-Feed ($feed.Replace('HASH',('a'*64)))
Assert-Test ((Get-FieldValue $release 'Version') -eq '1.4.0-rc.5.1') 'Selection'
Assert-Test ((Get-FieldValue $release 'Hash') -eq ('a'*64)) 'Valid digest'
Assert-Test (!$([bool](Get-FieldValue (Read-Feed $feed) 'Hash'))) 'Bad digest'
$rejected=$false
try { $null=$type.GetMethod('Unpack',$inst).Invoke($release,@([byte[]]::new(25),(Get-Location).Path,$token)) }
catch { $rejected=$_.Exception.GetBaseException().Message.Contains('SHA-256') }
Assert-Test $rejected 'Modified ZIP accepted'
$reset=[DateTimeOffset]::UtcNow.AddMinutes(15)
$limit=$type.GetMethod('RateLimitMessage',$static).Invoke($null,@($reset.ToUnixTimeSeconds().ToString()))
Assert-Test ($limit.Contains($reset.LocalDateTime.ToString('MM-dd HH:mm:ss'))) 'Reset time display'
if ($PreviousZip) {
    $old=Get-Item -LiteralPath $PreviousZip
    $digest=(Get-FileHash -LiteralPath $old.FullName).Hash
    $meta=Read-Feed ($feed.Replace('HASH',$digest).Replace('"size":25','"size":'+$old.Length))
    $zip=[IO.File]::ReadAllBytes($old.FullName)
    $path=$type.GetMethod('Unpack',$inst).Invoke($meta,@($zip,(Get-Location).Path,$token))
    Assert-Test ((Get-Item -LiteralPath $path).VersionInfo.ProductVersion -eq '1.4.0-rc.5.1') 'Real package'
    Write-Output 'PASS public rc.5.1 ZIP, payload hashes and executable version'
}
Add-Type -AssemblyName PresentationFramework, PresentationCore, WindowsBase, System.Xaml
$stream=$assembly.GetManifestResourceStream('Installer.xaml')
try { $window=[Windows.Markup.XamlReader]::Load($stream) } finally {$stream.Dispose()}
$installer = $assembly.GetType('Installer').GetConstructors()[0].Invoke([object[]]@($window))
Assert-Test ($null -ne $window.FindName('UpdateButton')) 'Missing update button'
[void][Windows.Interop.WindowInteropHelper]::new($window).EnsureHandle()
$updateWindow = $assembly.GetType('UpdateDialog').GetConstructors($inst)[0].Invoke(@($window,''))
$statusWindow = $assembly.GetType('RenderingStatusDialog').GetConstructors()[0].Invoke(@($window,''))
Assert-Test ($null -ne $statusWindow.Content -and $null -ne $updateWindow.Content) 'Dialog creation'
Write-Output 'PASS version sorting, prerelease selection, digest checks and WPF construction.'
$sync = [Windows.Threading.DispatcherSynchronizationContext]::new($window.Dispatcher)
[Threading.SynchronizationContext]::SetSynchronizationContext($sync)
foreach ($case in 'DLAA','Physics','Both') {
    $dir = Join-Path (Get-Location).Path ('test-ui-'+$case+'-'+[guid]::NewGuid().ToString('N'))
    [void][IO.Directory]::CreateDirectory($dir)
    [IO.File]::WriteAllText("$dir\DivaMegaMix.exe",'test')
    [IO.File]::WriteAllText("$dir\dinput8.dll",'test')
    foreach ($item in 'Diva Native DLSS\DivaNativeDLSS.dll','Diva Physics Timing\DivaPhysicsTiming.dll') {
        if (($case -eq 'DLAA' -and $item.Contains('Physics')) -or ($case -eq 'Physics' -and $item.Contains('Native'))) {continue}
        [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName("$dir\mods\$item"))
        [IO.File]::Copy("$Package\payload\mods\$item","$dir\mods\$item")
    }
    [void]$installer.GetType().GetMethod('Inspect',$inst).Invoke($installer,[object[]]@([string]$dir,$false))
    $deadline=[DateTime]::UtcNow.AddSeconds(25)
    while (!$window.FindName('BrowseButton').IsEnabled) {
        if ([DateTime]::UtcNow -gt $deadline) {throw 'Inspection timed out'}
        [void]$window.Dispatcher.Invoke([Action]{},[Windows.Threading.DispatcherPriority]::Background)
        Start-Sleep -Milliseconds 25
    }
    Assert-Test ($window.FindName('DlaaBox').IsChecked -eq ($case -ne 'Physics')) 'DLAA preselection'
    Assert-Test ($window.FindName('PhysicsBox').IsChecked -eq ($case -ne 'DLAA')) 'Physics preselection'
    Assert-Test ($window.FindName('UpdateButton').IsEnabled) 'Update action disabled'
    Write-Output "PASS selection $case"
}
