# Compile the EV3 simulation library with the toolchain from this Windows install.
param([Parameter(Mandatory = $true)][string]$Bundle)

Set-StrictMode -Version 3.0
$ErrorActionPreference = 'Stop'

function File-Hash([string]$File) {
    return (Get-FileHash -LiteralPath $File -Algorithm SHA256).Hash.ToLowerInvariant()
}

function Invoke-Compiler([string]$Tool, [string[]]$Arguments) {
    & $Tool @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "Desktop runtime tool failed ($LASTEXITCODE): $Tool"
    }
}

function Publish-File([string]$Source, [string]$Destination) {
    if ([IO.File]::Exists($Destination)) {
        [IO.File]::Replace($Source, $Destination, "$Source.previous")
    } else {
        [IO.File]::Move($Source, $Destination)
    }
}

$bundleRoot = (Resolve-Path -LiteralPath $Bundle).Path
$runtime = Join-Path $bundleRoot 'runtime'
$manifestPath = Join-Path $bundleRoot 'toolchains/manifest.json'
$manifest = Get-Content -LiteralPath $manifestPath -Raw -Encoding UTF8 | ConvertFrom-Json
if ($manifest.format -ne 'ev3-studio-toolchains' -or $manifest.schemaVersion -ne 1 -or
    $manifest.host -ne 'windows-x86_64' -or $manifest.desktop.compiler -ne 'toolchains/desktop/bin/g++.exe') {
    throw 'Invalid Windows desktop toolchain manifest'
}

$toolchain = Join-Path $bundleRoot 'toolchains/desktop'
$compiler = Join-Path $bundleRoot $manifest.desktop.compiler
$archiver = Join-Path $toolchain 'bin/ar.exe'
$toolchainHash = File-Hash $manifestPath
$records = @{}
foreach ($record in $manifest.files) {
    if ($record.path.StartsWith('toolchains/desktop/')) {
        $records.Add($record.path, $record)
    }
}
foreach ($file in Get-ChildItem -LiteralPath $toolchain -File -Recurse -Force) {
    $relative = $file.FullName.Substring($bundleRoot.Length + 1).Replace('\', '/')
    if (!$records.ContainsKey($relative) -or $file.Length -ne $records[$relative].size -or
        (File-Hash $file.FullName) -ne $records[$relative].sha256) {
        throw "Desktop toolchain file differs from the manifest: $relative"
    }
    $records.Remove($relative)
}
if ($records.Count -ne 0 -or !(Test-Path -LiteralPath $compiler -PathType Leaf) -or
    !(Test-Path -LiteralPath $archiver -PathType Leaf)) {
    throw 'Missing files in the bundled desktop toolchain'
}

$sources = @('runtime.cpp', 'launcher.cpp')
foreach ($file in @('screen.cpp', 'screen_api.cpp', 'extra_api.cpp', 'device_config.cpp', 'sensor_api.cpp')) {
    if (Test-Path -LiteralPath (Join-Path $runtime $file) -PathType Leaf) {
        $sources += $file
    }
}
$inputs = [ordered]@{}
foreach ($source in $sources) {
    $inputs.Add($source, (File-Hash (Join-Path $runtime $source)))
}
$extensions = @('.h', '.hh', '.hpp', '.hxx', '.inc', '.inl', '.in', '.xbm')
foreach ($header in Get-ChildItem -LiteralPath $runtime -Recurse -File -Force) {
    $relative = $header.FullName.Substring($runtime.Length + 1).Replace('\', '/')
    if ($relative -notmatch '^(zmrobo|zmrobo3d|vex/sdk)/' -and $header.Extension -in $extensions -and $relative -notmatch '(^|/)(\.git|CMakeFiles|desktop-prebuilt)/') {
        $inputs.Add($relative, (File-Hash $header.FullName))
    }
}

# Resolve the driver's helpers against the same isolated tool directory as RoboMost.
$env:PATH = Split-Path -Parent $compiler
foreach ($name in @('GCC_EXEC_PREFIX', 'COMPILER_PATH', 'LIBRARY_PATH', 'CPATH', 'C_INCLUDE_PATH',
    'CPLUS_INCLUDE_PATH', 'EV3STUDIO_PORT', 'EV3STUDIO_TOKEN', 'EV3STUDIO_ROBOT')) {
    Remove-Item -LiteralPath "Env:$name" -ErrorAction SilentlyContinue
}
$flags = @('-std=c++17', '-O0', '-g0', '-pthread')
$destination = Join-Path $runtime 'desktop-prebuilt'
$perBuildDirectory = Join-Path $bundleRoot ('.desktop-runtime-' + [Guid]::NewGuid().ToString('N'))
[IO.Directory]::CreateDirectory($perBuildDirectory) | Out-Null
Push-Location -LiteralPath $perBuildDirectory
try {
    $objects = @()
    foreach ($source in $sources) {
        $object = [IO.Path]::ChangeExtension($source, '.o')
        Invoke-Compiler $compiler ($flags + @('-I', '../runtime', '-c', "../runtime/$source", '-o', $object))
        $objects += $object
    }
    Invoke-Compiler $archiver (@('rcs', 'runtime.a') + $objects)
    $smoke = @'
#include "ev3.h"

int ev3_user_main() {
    SharedValue<int> value{0};
    auto task = StartTask([&] { value.Set(42); });
    WaitTask(task);
    if (value.Get() != 42)
        return 1;
    Print("ROBOMOST_DESKTOP_RUNTIME_OK");
    return 0;
}
'@
    $encoding = New-Object System.Text.UTF8Encoding($false)
    [IO.File]::WriteAllText((Join-Path $perBuildDirectory 'smoke.cpp'), $smoke, $encoding)
    Invoke-Compiler $compiler ($flags + @('-I', '../runtime', '-c', 'smoke.cpp', '-o', 'smoke.o'))
    Invoke-Compiler $compiler @('-pthread', '-static', '-static-libgcc', '-static-libstdc++', 'smoke.o',
        'runtime.a', '-o', 'smoke.exe', '-lws2_32')
    $output = & (Join-Path $perBuildDirectory 'smoke.exe')
    if ($LASTEXITCODE -ne 0 -or !($output -join [Environment]::NewLine).Contains('ROBOMOST_DESKTOP_RUNTIME_OK')) {
        throw 'The desktop runtime smoke program did not complete'
    }
    $archive = Join-Path $perBuildDirectory 'runtime.a'
    $proofPath = Join-Path $perBuildDirectory 'proof.json'
    $proof = [ordered]@{
        format = 'robomost-desktop-runtime'
        schemaVersion = 1
        toolchainSha256 = $toolchainHash
        compileFlags = $flags
        archiveSha256 = File-Hash $archive
        windowsSmoke = $true
        inputs = $inputs
    }
    [IO.File]::WriteAllText($proofPath, ($proof | ConvertTo-Json -Depth 5), $encoding)
    [IO.Directory]::CreateDirectory($destination) | Out-Null
    Publish-File $archive (Join-Path $destination 'runtime.a')
    Publish-File $proofPath (Join-Path $destination 'proof.json')
}
finally {
    Pop-Location
    Remove-Item -LiteralPath $perBuildDirectory -Recurse -Force -ErrorAction SilentlyContinue
}
