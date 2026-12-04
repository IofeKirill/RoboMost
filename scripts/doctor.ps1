[CmdletBinding()]
param([string]$QtRoot, [string]$DesktopCompiler, [string]$ArmCompiler,
      [string]$BuildDirectory, [string]$WebRuntimeRoot)
$ErrorActionPreference = 'Continue'
$failures = 0
$projectRoot = Split-Path $PSScriptRoot -Parent
Write-Host 'RoboMost 0.5.0 — development environment and block editor'
function Report([bool]$Ok, [string]$Label, [string]$Detail) {
    if ($Ok) { Write-Host "[OK]   $Label — $Detail" -ForegroundColor Green }
    else { Write-Host "[MISS] $Label — $Detail" -ForegroundColor Yellow; $script:failures++ }
}
function Test-WebRuntimeX64([string]$Folder) {
    foreach ($name in @('msedgewebview2.exe','msedge.dll','icudtl.dat')) {
        if (-not (Test-Path (Join-Path $Folder $name) -PathType Leaf)) { return $false }
    }
    $stream = $null
    try {
        $stream = [IO.File]::OpenRead((Join-Path $Folder 'msedgewebview2.exe'))
        $reader = New-Object IO.BinaryReader($stream)
        if ($stream.Length -lt 64 -or $reader.ReadUInt16() -ne 0x5a4d) { return $false }
        $stream.Position = 0x3c
        $offset = $reader.ReadUInt32()
        if ($offset + 6 -ge $stream.Length) { return $false }
        $stream.Position = $offset
        return ($reader.ReadUInt32() -eq 0x4550 -and $reader.ReadUInt16() -eq 0x8664)
    } catch { return $false }
    finally { if ($stream) { $stream.Dispose() } }
}
Report (([Environment]::OSVersion.Platform -eq [PlatformID]::Win32NT) -and [Environment]::Is64BitOperatingSystem) 'Windows x64' ([Environment]::OSVersion.VersionString)
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$instances = @()
if (Test-Path $vswhere) {
    $instances = @((& $vswhere -all -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -format json) | ConvertFrom-Json)
}
Report ($instances.Count -gt 0) 'Visual Studio C++' 'Desktop development with C++ workload'
$toolsets = @()
$extraPaths = @()
foreach ($instance in $instances) {
    $toolsets += @(Get-ChildItem (Join-Path $instance.installationPath 'VC\Tools\MSVC') -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match '^14\.(3\d|4\d)\.' })
    $extraPaths += Join-Path $instance.installationPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin'
    $extraPaths += Join-Path $instance.installationPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja'
}
Report ($toolsets.Count -gt 0) 'MSVC v143' (($toolsets | ForEach-Object { $_.FullName }) -join '; ')
$sdkRoot = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\Include'
$sdk = @(Get-ChildItem $sdkRoot -Directory -ErrorAction SilentlyContinue | Where-Object {
    (Test-Path (Join-Path $_.FullName 'um\Windows.h')) -and (Test-Path (Join-Path $_.FullName 'ucrt\stdio.h'))
})
Report ($sdk.Count -gt 0) 'Windows SDK' (($sdk | ForEach-Object { $_.Name }) -join ', ')
if (-not $QtRoot -and $env:QT_ROOT) { $QtRoot = $env:QT_ROOT }
if (-not $QtRoot -and (Test-Path 'C:\Qt')) {
    $candidates = @(Get-ChildItem 'C:\Qt' -Directory | Sort-Object Name -Descending | ForEach-Object {
        Join-Path $_.FullName 'msvc2022_64'
    } | Where-Object { Test-Path (Join-Path $_ 'lib\cmake\Qt6\Qt6Config.cmake') })
    if ($candidates.Count) { $QtRoot = $candidates[0] }
}
if ($QtRoot) {
    foreach ($module in @('Core','Gui','Widgets','Network')) {
        Report (Test-Path (Join-Path $QtRoot "lib\cmake\Qt6$module\Qt6${module}Config.cmake")) "Qt6 $module" $QtRoot
    }
    Report (Test-Path (Join-Path $QtRoot 'bin\Qt6Widgets.dll')) 'Qt runtime x64' (Join-Path $QtRoot 'bin')
    Report (Test-Path (Join-Path $QtRoot 'bin\windeployqt.exe')) 'windeployqt' 'Application packaging'
    $qtInstall = Split-Path (Split-Path $QtRoot -Parent) -Parent
    $extraPaths += Join-Path $qtInstall 'Tools\CMake_64\bin'
    $extraPaths += Join-Path $qtInstall 'Tools\Ninja'
} else { Report $false 'Qt6 MSVC x64' 'Pass -QtRoot C:\Qt\6.x.y\msvc2022_64' }
$env:PATH = ($extraPaths -join ';') + ';' + $env:PATH
foreach ($program in @('cmake.exe','ninja.exe')) {
    $command = Get-Command $program -ErrorAction SilentlyContinue
    Report ($null -ne $command) $program $(if ($command) { $command.Source } else { 'Add C++ CMake tools for Windows or Qt build tools' })
}
if ($DesktopCompiler) { Report (Test-Path $DesktopCompiler -PathType Leaf) 'Desktop compiler' $DesktopCompiler }
else { Write-Host '[INFO] Desktop compiler: the app can use the installed MSVC; configure it in Settings if automatic detection fails.' }
if ($ArmCompiler) { Report (Test-Path $ArmCompiler -PathType Leaf) 'EV3 ARM compiler' $ArmCompiler }
else { Write-Host '[INFO] EV3 ARM compiler: configure a validated EV3 ARM/Linux C++ toolchain before building for a real brick.' }
$sdkRoot = Join-Path $projectRoot 'src\blocks\vendor\webview2'
$loader = Join-Path $projectRoot 'resources\blocks\native\WebView2Loader.dll'
$sdkSourceFile = Join-Path $sdkRoot 'SOURCE.json'
$sdkSource = if (Test-Path $sdkSourceFile -PathType Leaf) { Get-Content -LiteralPath $sdkSourceFile -Raw | ConvertFrom-Json } else { $null }
$loaderOk = (Test-Path $loader -PathType Leaf) -and $null -ne $sdkSource
if ($loaderOk) { $loaderOk = (Get-FileHash -LiteralPath $loader -Algorithm SHA256).Hash.ToLowerInvariant() -eq $sdkSource.loaderSha256 }
Report $loaderOk 'WebView2 x64 loader' 'Bundled DLL matches resources/blocks native SDK provenance'
foreach ($relative in @('resources\blocks\vendor\LICENSE','resources\blocks\vendor\SOURCE.json',
                         'resources\blocks\native\WebView2-LICENSE.txt','src\blocks\vendor\webview2\LICENSE.txt')) {
    Report (Test-Path (Join-Path $projectRoot $relative) -PathType Leaf) 'Offline license/provenance' $relative
}
if ($BuildDirectory) {
    $executables = @(Get-ChildItem -LiteralPath $BuildDirectory -Filter RoboMost.exe -Recurse -File -ErrorAction SilentlyContinue)
    if (-not $executables.Count) { $executables = @(Get-ChildItem -LiteralPath $BuildDirectory -Filter EV3Studio.exe -Recurse -File -ErrorAction SilentlyContinue) }
    Report ($executables.Count -gt 0) 'RoboMost application' $(if($executables.Count){$executables[0].FullName}else{'Build RoboMost.exe first; EV3Studio.exe remains compatible'})
    if (-not $WebRuntimeRoot -and $executables.Count) {
        $candidate = Join-Path (Split-Path $executables[0].FullName -Parent) 'web-runtime'
        if (Test-Path $candidate -PathType Container) { $WebRuntimeRoot = $candidate }
    }
}
if (-not $WebRuntimeRoot -and (Test-Path (Join-Path $projectRoot 'web-runtime') -PathType Container)) {
    $WebRuntimeRoot = Join-Path $projectRoot 'web-runtime'
}
if ($WebRuntimeRoot) {
    if (Test-Path (Join-Path $WebRuntimeRoot 'web-runtime') -PathType Container) { $WebRuntimeRoot = Join-Path $WebRuntimeRoot 'web-runtime' }
    $runtimeDirectories = @($WebRuntimeRoot) + @(Get-ChildItem -LiteralPath $WebRuntimeRoot -Directory -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName })
    $fixedRuntime = @($runtimeDirectories | Where-Object { Test-WebRuntimeX64 $_ })
    Report ($fixedRuntime.Count -gt 0) 'Offline WebView2 runtime' $WebRuntimeRoot
} else {
    $installedRuntime = @()
    foreach ($registryRoot in @('HKLM:\SOFTWARE\Microsoft\EdgeUpdate\Clients',
                                'HKLM:\SOFTWARE\WOW6432Node\Microsoft\EdgeUpdate\Clients',
                                'HKCU:\SOFTWARE\Microsoft\EdgeUpdate\Clients')) {
        $installedRuntime += @(Get-ChildItem $registryRoot -ErrorAction SilentlyContinue | Get-ItemProperty -ErrorAction SilentlyContinue |
            Where-Object { $_.name -like '*WebView2*' -and $_.pv -and $_.pv -ne '0.0.0.0' })
    }
    if ($installedRuntime.Count) { Write-Host ('[OK]   Evergreen WebView2 — ' + (($installedRuntime | ForEach-Object { $_.pv }) -join ', ')) -ForegroundColor Green }
    else { Write-Host '[INFO] Blocks need installed Evergreen WebView2 or the offline WebRuntime add-on. Extract web-runtime beside RoboMost.exe; see resources/blocks/WEB_RUNTIME_RU.md.' }
}
Write-Host ''
if ($failures -eq 0) { Write-Host 'Development dependencies look ready.' -ForegroundColor Green }
else { Write-Host "$failures checks need attention. This script does not install or modify system components." -ForegroundColor Yellow }
exit $(if ($failures -eq 0) { 0 } else { 1 })
