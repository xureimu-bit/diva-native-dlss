[CmdletBinding()]
param(
    [string] $OutputPath = (Join-Path (Split-Path -Parent $PSScriptRoot) 'Diva Mod Installer.exe')
)

$ErrorActionPreference = 'Stop'
$framework = Join-Path $env:SystemRoot 'Microsoft.NET\Framework64\v4.0.30319'
$compiler = Join-Path $framework 'csc.exe'
if (!(Test-Path -LiteralPath $compiler -PathType Leaf)) {
    throw 'The Windows .NET Framework 4.x compiler was not found.'
}

$wpf = Join-Path $framework 'WPF'
$references = @(
    (Join-Path $framework 'System.dll')
    (Join-Path $framework 'System.Core.dll')
    (Join-Path $framework 'System.IO.Compression.dll')
    (Join-Path $framework 'System.Xaml.dll')
    (Join-Path $framework 'System.Windows.Forms.dll')
    (Join-Path $framework 'System.Web.Extensions.dll')
    (Join-Path $wpf 'WindowsBase.dll')
    (Join-Path $wpf 'PresentationCore.dll')
    (Join-Path $wpf 'PresentationFramework.dll')
)
$arguments = @('/nologo', '/target:winexe', '/platform:x64', '/optimize+', '/codepage:65001', '/warnaserror+',
    ('/out:' + $OutputPath),
    ('/resource:' + (Join-Path $PSScriptRoot 'Installer.xaml') + ',Installer.xaml'),
    ('/resource:' + (Join-Path $PSScriptRoot 'ModSettingsTheme.xaml') + ',ModSettingsTheme.xaml'))
$arguments += $references | ForEach-Object { '/reference:' + $_ }
foreach ($name in @('stage.png', 'dlaa-card.png', 'physics-card.png')) {
    $artwork = Join-Path $PSScriptRoot ('art\' + $name)
    $arguments += '/resource:' + $artwork + ',' + $name
}
$arguments += Join-Path $PSScriptRoot 'Installer.cs'
$arguments += Join-Path $PSScriptRoot 'RenderingStatusDialog.cs'
$arguments += Join-Path $PSScriptRoot 'ReleaseUpdate.cs'
$arguments += Join-Path $PSScriptRoot 'UpdateDialog.cs'
& $compiler @arguments
if ($LASTEXITCODE -ne 0) { throw "GUI build failed (csc $LASTEXITCODE)." }
