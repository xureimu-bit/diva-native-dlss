[CmdletBinding()]
param(
    [Parameter(Mandatory)][string] $OutputDirectory,
    [Parameter(Mandatory)][string] $WebViewSdk,
    [string] $Vcvars
)

$ErrorActionPreference = 'Stop'
if (!$Vcvars) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $vswhere -PathType Leaf) {
        $vsInstall = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        if ($vsInstall) { $Vcvars = Join-Path $vsInstall 'VC\Auxiliary\Build\vcvars64.bat' }
    }
}
if (!$Vcvars -or !(Test-Path -LiteralPath $Vcvars -PathType Leaf)) {
    throw 'Set -Vcvars to the Visual Studio Build Tools vcvars64.bat path.'
}

$framework = Join-Path $env:SystemRoot 'Microsoft.NET\Framework64\v4.0.30319'
$gui = Join-Path (Split-Path -Parent $PSScriptRoot) 'gui'
$destination = [IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $destination -Force | Out-Null
$staging = Join-Path $destination ('build-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $staging | Out-Null

Add-Type -AssemblyName System.IO.Compression.FileSystem
$package = [IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath $WebViewSdk).Path)
try {
    $sdkEntries = @{
        'lib/net462/Microsoft.Web.WebView2.Core.dll' = 'Microsoft.Web.WebView2.Core.dll'
        'runtimes/win-x64/native/WebView2Loader.dll' = 'WebView2Loader.dll'
        'LICENSE.txt' = 'WebView2-LICENSE.txt'
    }
    foreach ($entry in $sdkEntries.GetEnumerator()) {
        $source = $package.GetEntry($entry.Key)
        if (!$source) { throw ('WebView2 SDK is missing ' + $entry.Key) }
        [IO.Compression.ZipFileExtensions]::ExtractToFile($source, (Join-Path $staging $entry.Value))
    }
}
finally { $package.Dispose() }

$references = @(
    (Join-Path $framework 'System.dll')
    (Join-Path $framework 'System.Core.dll')
    (Join-Path $framework 'System.Drawing.dll')
    (Join-Path $framework 'System.Windows.Forms.dll')
    (Join-Path $framework 'System.Web.Extensions.dll')
    (Join-Path $staging 'Microsoft.Web.WebView2.Core.dll')
)
$arguments = @('/nologo', '/target:winexe', '/platform:x64', '/optimize+', '/codepage:65001', '/warnaserror+',
    ('/out:' + (Join-Path $staging 'Diva Mod Settings.exe')))
$arguments += $references | ForEach-Object { '/reference:' + $_ }
$arguments += Join-Path $gui 'ModSettingsFile.cs'
$arguments += Join-Path $gui 'GamePanelConfig.cs'
$arguments += Join-Path $gui 'GameSettingsPanels.cs'
$arguments += Join-Path $gui 'PanelComposition.cs'
$arguments += Join-Path $gui 'PanelRuntimeLink.cs'
& (Join-Path $framework 'csc.exe') @arguments
if ($LASTEXITCODE -ne 0) { throw "Settings panel build failed (csc $LASTEXITCODE)." }

# Build in the staging folder so compiler side products never enter the mod.
Push-Location -LiteralPath $staging
try {
    $native = Join-Path $PSScriptRoot 'DivaModPanels.cpp'
    $compile = 'call "{0}" >nul && cl /nologo /std:c++17 /W4 /WX /EHsc /MT /LD /O2 "{1}" /link /OUT:DivaModPanels.dll user32.lib' -f $Vcvars, $native
    & $env:ComSpec /d /c $compile
    if ($LASTEXITCODE -ne 0) { throw "DMM launcher build failed (cl $LASTEXITCODE)." }
}
finally { Pop-Location }

foreach ($file in @('DivaModPanels.dll', 'Diva Mod Settings.exe', 'Microsoft.Web.WebView2.Core.dll',
                     'WebView2Loader.dll', 'WebView2-LICENSE.txt')) {
    Copy-Item -LiteralPath (Join-Path $staging $file) -Destination $destination -Force
}
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'ui') -Destination $destination -Recurse -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'licenses') -Destination $destination -Recurse -Force
foreach ($file in @('config.toml', 'README.txt')) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot $file) -Destination $destination -Force
}
Copy-Item -LiteralPath (Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) 'LICENSE') -Destination $destination -Force
