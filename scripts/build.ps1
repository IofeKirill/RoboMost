[CmdletBinding()]
param(
    [string]$QtRoot,
    [ValidateSet('Debug','Release','RelWithDebInfo')][string]$Configuration = 'Release',
    [string]$BuildDirectory,
    [switch]$Clean,
    [switch]$Test,
    [switch]$Run
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$projectRoot = Split-Path $PSScriptRoot -Parent
if (-not $BuildDirectory) { $BuildDirectory = Join-Path $projectRoot 'build\windows-msvc' }
$BuildDirectory = [IO.Path]::GetFullPath($BuildDirectory)

function Find-Qt([string]$Requested) {
    $candidates = @()
    if ($Requested) { $candidates += $Requested }
    if ($env:QT_ROOT) { $candidates += $env:QT_ROOT }
    if ($env:CMAKE_PREFIX_PATH) { $candidates += ($env:CMAKE_PREFIX_PATH -split ';') }
    if (Test-Path 'C:\Qt') {
        $candidates += @(Get-ChildItem 'C:\Qt' -Directory | Sort-Object Name -Descending |
            ForEach-Object { Join-Path $_.FullName 'msvc2022_64' })
    }
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path (Join-Path $candidate 'lib\cmake\Qt6\Qt6Config.cmake'))) {
            return (Resolve-Path $candidate).Path
        }
    }
    throw 'Qt 6 MSVC x64 not found. Pass -QtRoot "C:\Qt\6.x.y\msvc2022_64".'
}

$QtRoot = Find-Qt $QtRoot
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) {
    throw 'Visual Studio Installer/vswhere not found. Install the Desktop development with C++ workload.'
}
$instances = @((& $vswhere -products '*' -all -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -format json) |
    ConvertFrom-Json)
$selectedVs = $null
$selectedToolset = $null
foreach ($instance in ($instances | Sort-Object installationVersion -Descending)) {
    $toolsetsDir = Join-Path $instance.installationPath 'VC\Tools\MSVC'
    if (-not (Test-Path $toolsetsDir)) { continue }
    $toolsets = @(Get-ChildItem $toolsetsDir -Directory | Where-Object {
        $_.Name -match '^14\.(3\d|4\d)\.'
    } | Sort-Object { [version]$_.Name } -Descending)
    if ($toolsets.Count -gt 0) { $selectedVs = $instance.installationPath; $selectedToolset = $toolsets[0]; break }
}
if (-not $selectedVs) {
    throw 'MSVC v143 x64/x86 tools not found. Add MSVC v143 in Visual Studio Installer > Individual components.'
}
$toolsetVersion = ([version]$selectedToolset.Name).ToString(2)
$vcvars = Join-Path $selectedVs 'VC\Auxiliary\Build\vcvarsall.bat'
if (-not (Test-Path $vcvars)) { throw "Missing $vcvars" }
$environmentLines = & $env:ComSpec /d /s /c ('call "' + $vcvars + '" x64 -vcvars_ver=' + $toolsetVersion + ' >nul && set')
if ($LASTEXITCODE -ne 0) { throw 'MSVC environment initialization failed. Check MSVC v143 and Windows SDK.' }
foreach ($line in $environmentLines) {
    if ($line -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($matches[1], $matches[2], 'Process') }
}

$qtInstallRoot = Split-Path (Split-Path $QtRoot -Parent) -Parent
$toolPaths = @(
    (Join-Path $selectedVs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin'),
    (Join-Path $selectedVs 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja'),
    (Join-Path $qtInstallRoot 'Tools\CMake_64\bin'),
    (Join-Path $qtInstallRoot 'Tools\Ninja'),
    (Join-Path $QtRoot 'bin')
)
$env:PATH = ($toolPaths -join ';') + ';' + $env:PATH
$cmake = Get-Command cmake.exe -ErrorAction SilentlyContinue
$ninja = Get-Command ninja.exe -ErrorAction SilentlyContinue
if (-not $cmake -or -not $ninja) {
    throw 'CMake or Ninja not found. Add C++ CMake tools for Windows in Visual Studio Installer, or CMake/Ninja in Qt Installer.'
}
if ($Clean -and (Test-Path $BuildDirectory)) {
    $sourceFull = [IO.Path]::GetFullPath($projectRoot).TrimEnd('\')
    if ($BuildDirectory.TrimEnd('\') -eq $sourceFull -or
        $sourceFull.StartsWith($BuildDirectory.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) {
        throw '-Clean cannot remove the project root or a parent of it.'
    }
    Remove-Item -LiteralPath $BuildDirectory -Recurse -Force
}
# Archive updates preserve file times. Invalidate only Qt-generated code when
# source contents change so a previous MOC parse cache cannot hide new Q_OBJECTs.
$studioAutogenStamp = Join-Path $BuildDirectory '.studio-autogen.sha256'
$studioInputFiles = @((Get-Item (Join-Path $projectRoot 'CMakeLists.txt')))
$studioInputFiles += @(Get-ChildItem (Join-Path $projectRoot 'src') -Recurse -File |
    Where-Object { $_.Extension -in @('.h', '.cpp') } | Sort-Object FullName)
$studioHashText = ($studioInputFiles | ForEach-Object {
    $_.FullName + ':' + (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash
}) -join "`n"
$studioHashAlgorithm = [Security.Cryptography.SHA256]::Create()
try {
    $studioAutogenHash = [BitConverter]::ToString($studioHashAlgorithm.ComputeHash(
        [Text.Encoding]::UTF8.GetBytes($studioHashText))).Replace('-', '')
} finally { $studioHashAlgorithm.Dispose() }
if (Test-Path $BuildDirectory) {
    $studioPreviousHash = if (Test-Path $studioAutogenStamp) { [IO.File]::ReadAllText($studioAutogenStamp).Trim() } else { '' }
    if ($studioPreviousHash -ne $studioAutogenHash) {
        Get-ChildItem -LiteralPath $BuildDirectory -Directory -Filter '*_autogen' |
            Remove-Item -Recurse -Force
        $studioCMakeFiles = Join-Path $BuildDirectory 'CMakeFiles'
        if (Test-Path $studioCMakeFiles) {
            Get-ChildItem -LiteralPath $studioCMakeFiles -Directory -Filter '*_autogen.dir' |
                ForEach-Object {
                    foreach ($studioCacheName in @('ParseCache.txt', 'AutogenUsed.txt')) {
                        $studioCacheFile = Join-Path $_.FullName $studioCacheName
                        if (Test-Path $studioCacheFile) { Remove-Item -LiteralPath $studioCacheFile -Force }
                    }
                }
        }
    }
}
Write-Host "Qt: $QtRoot"
Write-Host "MSVC: $($selectedToolset.Name)"
Write-Host "Build: $BuildDirectory"
& $cmake.Source -S $projectRoot -B $BuildDirectory -G Ninja "-DCMAKE_BUILD_TYPE=$Configuration" "-DCMAKE_PREFIX_PATH=$QtRoot" "-DCMAKE_MAKE_PROGRAM=$($ninja.Source)"
if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed. Read the first error above.' }
$studioBuildArguments = @('--build', $BuildDirectory, '--parallel')
if (-not $Test) { $studioBuildArguments += @('--target', 'EV3Studio') }
& $cmake.Source @studioBuildArguments
if ($LASTEXITCODE -ne 0) { throw 'Compilation failed. Read the first compiler error above.' }
[IO.File]::WriteAllText($studioAutogenStamp, $studioAutogenHash, (New-Object Text.UTF8Encoding($false)))
if ($Test) {
    $ctest = Join-Path (Split-Path $cmake.Source -Parent) 'ctest.exe'
    if (-not (Test-Path $ctest)) { throw 'ctest.exe was not found next to cmake.exe.' }
    Write-Host 'Running local software tests (no physical EV3 is accessed)...'
    & $ctest --test-dir $BuildDirectory --output-on-failure --timeout 180 -C $Configuration
    if ($LASTEXITCODE -ne 0) {
        $studioTestLog = Join-Path $BuildDirectory 'Testing\Temporary\LastTest.log'
        Write-Host ''
        Write-Host 'The application was built, but a software test failed. Automatic launch is stopped.' -ForegroundColor Yellow
        if (Test-Path $studioTestLog) { Write-Host "Detailed test log: $studioTestLog" }
        Write-Host 'To repeat only the failed tests with details:'
        Write-Host ('& "' + $ctest + '" --test-dir "' + $BuildDirectory + '" --rerun-failed --output-on-failure --verbose -C ' + $Configuration)
        throw 'A software test failed. Read the failed test and its detailed log above.'
    }
}
$exe = Join-Path $BuildDirectory 'RoboMost.exe'
if (-not (Test-Path $exe)) {
    $found = @(Get-ChildItem $BuildDirectory -Filter RoboMost.exe -Recurse -File)
    if ($found.Count -eq 0) {
        $found = @(Get-ChildItem $BuildDirectory -Filter EV3Studio.exe -Recurse -File)
    }
    if ($found.Count -eq 0) { throw 'Build completed but RoboMost.exe was not found.' }
    $exe = $found[0].FullName
}
$exeDirectory = Split-Path $exe -Parent
$primaryExe = Join-Path $exeDirectory 'RoboMost.exe'
if ($exe -ne $primaryExe) { Copy-Item -LiteralPath $exe -Destination $primaryExe -Force }
$exe = $primaryExe
# Existing classroom shortcuts continue to open the same application binary.
Copy-Item -LiteralPath $exe -Destination (Join-Path $exeDirectory 'EV3Studio.exe') -Force
foreach ($directory in @('runtime','resources')) {
    $source = Join-Path $projectRoot $directory
    if (Test-Path $source) { Copy-Item $source (Split-Path $exe -Parent) -Recurse -Force }
}
$loader = Join-Path $projectRoot 'resources\blocks\native\WebView2Loader.dll'
if (-not (Test-Path $loader -PathType Leaf)) { throw 'The bundled x64 WebView2Loader.dll is missing from the source archive.' }
Copy-Item -LiteralPath $loader -Destination $exeDirectory -Force
$webLicenseDirectory = Join-Path $exeDirectory 'licenses\webview2'
New-Item -ItemType Directory -Path $webLicenseDirectory -Force | Out-Null
foreach ($name in @('LICENSE.txt','SOURCE.json')) {
    Copy-Item -LiteralPath (Join-Path $projectRoot ('src\blocks\vendor\webview2\' + $name)) -Destination $webLicenseDirectory -Force
}
# This is a development environment hint, not a dependency downloaded at run time.
Write-Host "Built: $exe" -ForegroundColor Green
Write-Host 'EV3Studio.exe is retained as an identical compatibility launcher.'
Write-Host 'Use scripts\package.ps1 to collect Qt DLLs for running outside this development shell.'
Write-Host 'Blocks use installed Microsoft Edge WebView2, or the optional offline web-runtime folder beside RoboMost.exe.'
if ($Run) { & $exe }
