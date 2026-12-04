[CmdletBinding()]
param(
    [string]$QtRoot,
    [string]$BuildDirectory,
    [string]$OutputDirectory,
    [string]$ToolchainRoot,
    [string]$WebRuntimeRoot,
    [switch]$CandidateOnly,
    [switch]$SkipArchive
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$projectRoot = Split-Path $PSScriptRoot -Parent
if (-not $BuildDirectory) { $BuildDirectory = Join-Path $projectRoot 'build\windows-msvc' }
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $projectRoot 'dist\RoboMost-win64' }
$BuildDirectory = [IO.Path]::GetFullPath($BuildDirectory)
$OutputDirectory = [IO.Path]::GetFullPath($OutputDirectory)
$sourceFull = [IO.Path]::GetFullPath($projectRoot).TrimEnd('\','/')
if ($OutputDirectory.TrimEnd('\','/') -eq $sourceFull -or
    $sourceFull.StartsWith($OutputDirectory.TrimEnd('\','/') + [IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)) {
    throw 'The package output must not replace the source project or one of its parent folders.'
}
$executables = @(Get-ChildItem -LiteralPath $BuildDirectory -Filter RoboMost.exe -Recurse -File)
if (-not $executables.Count) { throw 'RoboMost.exe not found. Build the Windows app first, or pass -BuildDirectory containing the prebuilt Windows app.' }
$versionMatch = [regex]::Match([IO.File]::ReadAllText((Join-Path $projectRoot 'CMakeLists.txt')), 'set\(\s*ROBOMOST_WINDOWS_VERSION\s+"([0-9.]+)"\s*\)')
if (-not $versionMatch.Success) { throw 'Could not read the RoboMost Windows version from CMakeLists.txt.' }
$packageVersion = $versionMatch.Groups[1].Value
$exe = $executables[0].FullName
$exeDirectory = Split-Path $exe -Parent
$stage = $OutputDirectory + '.staging-' + [Guid]::NewGuid().ToString('N')
New-Item -ItemType Directory -Path $stage -Force | Out-Null
try {
    Copy-Item -LiteralPath $exe -Destination (Join-Path $stage 'RoboMost.exe') -Force
    if (-not $QtRoot -and $env:QT_ROOT) { $QtRoot = $env:QT_ROOT }
    $predeployed = (Test-Path (Join-Path $exeDirectory 'Qt6Core.dll')) -and (Test-Path (Join-Path $exeDirectory 'platforms\qwindows.dll'))
    if (-not $QtRoot -and $predeployed) {
        Get-ChildItem -LiteralPath $exeDirectory -Filter '*.dll' -File | ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $stage -Force }
        foreach ($folder in @('platforms','imageformats','iconengines','styles','tls','translations','networkinformation','licenses')) {
            $from=Join-Path $exeDirectory $folder
            if (Test-Path $from -PathType Container) { Copy-Item -LiteralPath $from -Destination $stage -Recurse -Force }
        }
        foreach ($name in @('qt.conf','qt6.conf')) { $from=Join-Path $exeDirectory $name; if(Test-Path $from){Copy-Item -LiteralPath $from -Destination $stage -Force} }
    } else {
        if (-not $QtRoot -and (Test-Path 'C:\Qt')) {
            foreach ($version in (Get-ChildItem 'C:\Qt' -Directory | Sort-Object Name -Descending)) {
                foreach ($kit in @('msvc2022_64','mingw_64')) {
                    $candidate=Join-Path $version.FullName $kit
                    if (Test-Path (Join-Path $candidate 'bin\windeployqt.exe')) { $QtRoot=$candidate; break }
                }
                if($QtRoot){break}
            }
        }
        if (-not $QtRoot -or -not (Test-Path (Join-Path $QtRoot 'bin\windeployqt.exe'))) { throw 'The matching Windows Qt kit is missing. Pass -QtRoot, or provide an app folder already containing Qt DLLs and platforms\qwindows.dll.' }
        if ([Environment]::OSVersion.Platform -ne [PlatformID]::Win32NT) { throw 'windeployqt must run on Windows. For cross-packaging, provide an already deployed Windows application folder.' }
        & (Join-Path $QtRoot 'bin\windeployqt.exe') --release --compiler-runtime (Join-Path $stage 'RoboMost.exe')
        if ($LASTEXITCODE -ne 0) { throw 'windeployqt failed. Use the same Windows Qt kit that built this executable.' }
    }
    if (-not (Test-Path (Join-Path $stage 'Qt6Core.dll')) -or -not (Test-Path (Join-Path $stage 'platforms\qwindows.dll'))) { throw 'Qt deployment is incomplete; refusing to package an application that needs Qt installed by the user.' }
    foreach ($directory in @('runtime','resources','docs')) {
        $from=Join-Path $projectRoot $directory
        if (-not (Test-Path $from -PathType Container)) { throw "Missing application folder: $from" }
        Copy-Item -LiteralPath $from -Destination $stage -Recurse -Force
    }
    foreach ($name in @('README.md','LICENSE','LICENSE.md','LICENSE.txt','COPYING','RoboMost-LICENSE.txt','THIRD_PARTY_NOTICES.md')) {
        $from=Join-Path $projectRoot $name
        if(Test-Path $from -PathType Leaf){Copy-Item -LiteralPath $from -Destination $stage -Force}
    }
    # These local components are part of the source archive. Packaging never
    # downloads a browser, changes its installed version, or updates compilers.
    $blocksRoot = Join-Path $projectRoot 'resources\blocks'
    $sdkRoot = Join-Path $projectRoot 'src\blocks\vendor\webview2'
    $sdkSource = Get-Content -LiteralPath (Join-Path $sdkRoot 'SOURCE.json') -Raw | ConvertFrom-Json
    $loader = Join-Path $blocksRoot 'native\WebView2Loader.dll'
    if (-not (Test-Path $loader -PathType Leaf)) { throw 'Missing bundled x64 WebView2Loader.dll.' }
    if ((Get-FileHash -LiteralPath $loader -Algorithm SHA256).Hash.ToLowerInvariant() -ne $sdkSource.loaderSha256) {
        throw 'WebView2Loader.dll does not match its offline SDK provenance record.'
    }
    Copy-Item -LiteralPath $loader -Destination (Join-Path $stage 'WebView2Loader.dll') -Force
    $webLicenseDirectory = Join-Path $stage 'licenses\webview2'
    $blocksLicenseDirectory = Join-Path $stage 'licenses\blocks'
    New-Item -ItemType Directory -Path $webLicenseDirectory,$blocksLicenseDirectory -Force | Out-Null
    foreach ($name in @('LICENSE.txt','SOURCE.json')) {
        Copy-Item -LiteralPath (Join-Path $sdkRoot $name) -Destination $webLicenseDirectory -Force
    }
    foreach ($name in @('LICENSE','SOURCE.json')) {
        Copy-Item -LiteralPath (Join-Path $blocksRoot ('vendor\' + $name)) -Destination $blocksLicenseDirectory -Force
    }
    Copy-Item -LiteralPath (Join-Path $blocksRoot 'THIRD_PARTY_NOTICES.md') -Destination $blocksLicenseDirectory -Force
    Copy-Item -LiteralPath (Join-Path $blocksRoot 'WEB_RUNTIME_RU.md') -Destination $stage -Force
    if (-not $WebRuntimeRoot) {
        foreach ($candidate in @((Join-Path $exeDirectory 'web-runtime'),(Join-Path $projectRoot 'web-runtime'))) {
            if (Test-Path $candidate -PathType Container) { $WebRuntimeRoot = $candidate; break }
        }
    }
    $fixedRuntimeIncluded = $false
    if ($WebRuntimeRoot) {
        $WebRuntimeRoot = [IO.Path]::GetFullPath($WebRuntimeRoot)
        $runtimeSupplementRoot = $WebRuntimeRoot
        if (Test-Path (Join-Path $WebRuntimeRoot 'web-runtime') -PathType Container) {
            $WebRuntimeRoot = Join-Path $WebRuntimeRoot 'web-runtime'
        } elseif ((Split-Path $WebRuntimeRoot -Leaf) -eq 'web-runtime') {
            $runtimeSupplementRoot = Split-Path $WebRuntimeRoot -Parent
        }
        if (-not (Test-Path $WebRuntimeRoot -PathType Container)) { throw "Missing WebView2 runtime folder: $WebRuntimeRoot" }
        $runtimeDirectories = @($WebRuntimeRoot) + @(Get-ChildItem -LiteralPath $WebRuntimeRoot -Directory | ForEach-Object { $_.FullName })
        $runtimeDirectory = @($runtimeDirectories | Where-Object { Test-Path (Join-Path $_ 'msedgewebview2.exe') -PathType Leaf } | Select-Object -First 1)
        if (-not $runtimeDirectory.Count) { throw 'The fixed WebView2 runtime folder has no msedgewebview2.exe (directly or in a version subfolder).' }
        foreach ($name in @('msedge.dll','icudtl.dat')) {
            if (-not (Test-Path (Join-Path $runtimeDirectory[0] $name) -PathType Leaf)) { throw "Incomplete fixed WebView2 runtime: missing $name" }
        }
        $runtimeStream = [IO.File]::OpenRead((Join-Path $runtimeDirectory[0] 'msedgewebview2.exe'))
        try {
            $runtimeReader = New-Object IO.BinaryReader($runtimeStream)
            if ($runtimeStream.Length -lt 64 -or $runtimeReader.ReadUInt16() -ne 0x5a4d) { throw 'The fixed WebView2 runtime is not a Windows executable.' }
            $runtimeStream.Position = 0x3c
            $peOffset = $runtimeReader.ReadUInt32()
            if ($peOffset + 6 -ge $runtimeStream.Length) { throw 'The fixed WebView2 runtime has an invalid PE header.' }
            $runtimeStream.Position = $peOffset
            if ($runtimeReader.ReadUInt32() -ne 0x4550 -or $runtimeReader.ReadUInt16() -ne 0x8664) {
                throw 'RoboMost Windows x64 needs the x64 WebView2 runtime.'
            }
        } finally { $runtimeStream.Dispose() }
        $runtimeDestination = Join-Path $stage 'web-runtime'
        New-Item -ItemType Directory -Path $runtimeDestination -Force | Out-Null
        Get-ChildItem -LiteralPath $WebRuntimeRoot -Force | ForEach-Object {
            Copy-Item -LiteralPath $_.FullName -Destination $runtimeDestination -Recurse -Force
        }
        # Our add-on keeps Microsoft's CAB contents under web-runtime, with
        # its download provenance and SDK notice alongside that folder.
        $runtimeNotices = @(Get-ChildItem -LiteralPath (Join-Path $runtimeSupplementRoot 'licenses') -File -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -like '*WebView2*' })
        if ($runtimeNotices.Count) {
            $runtimeLicenseDirectory = Join-Path $webLicenseDirectory 'runtime-add-on'
            New-Item -ItemType Directory -Path $runtimeLicenseDirectory -Force | Out-Null
            foreach ($notice in $runtimeNotices) { Copy-Item -LiteralPath $notice.FullName -Destination $runtimeLicenseDirectory -Force }
        }
        $runtimeReadme = Join-Path $runtimeSupplementRoot 'README-WEB-RUNTIME_RU.md'
        if (Test-Path $runtimeReadme -PathType Leaf) { Copy-Item -LiteralPath $runtimeReadme -Destination $stage -Force }
        $fixedRuntimeIncluded = $true
        Write-Host "Included offline WebView2 runtime: $WebRuntimeRoot"
    } else {
        Write-Host 'WebView2 Fixed Runtime is not bundled. Blocks use installed Evergreen WebView2, or the optional offline WebRuntime add-on.'
    }
    $toolsArguments=@{SourceRoot=$projectRoot;OutputRoot=$stage;SkipArchive=$true}
    if($ToolchainRoot){$toolsArguments.ToolchainRoot=$ToolchainRoot}
    if($CandidateOnly){$toolsArguments.CandidateOnly=$true}
    & (Join-Path $PSScriptRoot 'package-toolchains.ps1') @toolsArguments
    if (-not (Test-Path (Join-Path $stage 'toolchains\manifest.json'))) { throw 'The native compiler manifest was not created.' }
    $qtLicenseDirectory=Join-Path $stage 'licenses\qt'
    New-Item -ItemType Directory -Path $qtLicenseDirectory -Force | Out-Null
    foreach($pair in @(@('Qt-LGPL-3.0-only.txt','LGPL-3.0-only.txt'),@('COPYING3','GPL-3.0-only.txt'))){
        $destination=Join-Path $qtLicenseDirectory $pair[1]
        if(-not(Test-Path $destination)){Copy-Item -LiteralPath (Join-Path $stage ('toolchains\licenses\'+$pair[0])) -Destination $destination -Force}
    }
    if (-not $CandidateOnly) {
        $qtNames=@('QT_PLUGIN_PATH','QT_QPA_PLATFORM_PLUGIN_PATH','QT_QPA_PLATFORM');$previousQt=@{}
        foreach($name in $qtNames){$previousQt[$name]=[Environment]::GetEnvironmentVariable($name,'Process')}
        try {
            $env:QT_PLUGIN_PATH=$stage;$env:QT_QPA_PLATFORM_PLUGIN_PATH=Join-Path $stage 'platforms';$env:QT_QPA_PLATFORM='windows'
            $stdout=Join-Path $stage 'toolchains\validation\gui-startup.stdout.txt';$stderr=Join-Path $stage 'toolchains\validation\gui-startup.stderr.txt'
            $process=Start-Process -FilePath (Join-Path $stage 'RoboMost.exe') -ArgumentList '--version' -PassThru -RedirectStandardOutput $stdout -RedirectStandardError $stderr
            if(-not $process.WaitForExit(15000)){$process.Kill();throw 'The packaged Windows application did not pass its Qt startup check within 15 seconds.'}
            if($process.ExitCode -ne 0){throw "The packaged Windows application failed its Qt startup check. See $stderr"}
        } finally {foreach($name in $qtNames){[Environment]::SetEnvironmentVariable($name,$previousQt[$name],'Process')}}
    }
    # Distribution files are cloned into a fresh stage, never pruned in the
    # user's installation. Startup cleanup separately checks released hashes.
    $cleanupPolicy = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'distribution-files.json') -Raw | ConvertFrom-Json
    if ($cleanupPolicy.format -ne 'robomost-distribution-cleanup' -or $cleanupPolicy.schemaVersion -ne 1) { throw 'Unknown distribution cleanup policy.' }
    function Get-StagedPath([string]$Relative) {
        if (-not $Relative -or [IO.Path]::IsPathRooted($Relative) -or $Relative -match '(^|[\\/])\.{1,2}([\\/]|$)' -or $Relative.Contains(':')) { throw 'Unsafe distribution cleanup path.' }
        $resolved = [IO.Path]::GetFullPath((Join-Path $stage $Relative))
        if (-not $resolved.StartsWith($stage + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) { throw 'Distribution cleanup path escapes stage.' }
        $parent = Split-Path $resolved -Parent
        while ($parent -and $parent -ne $stage) {
            if ((Test-Path -LiteralPath $parent) -and ((Get-Item -LiteralPath $parent -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'A staged cleanup parent is a reparse point.' }
            $parent = Split-Path $parent -Parent
        }
        return $resolved
    }
    foreach ($relative in $cleanupPolicy.excludedFiles) {
        $candidate = Get-StagedPath $relative
        if (Test-Path -LiteralPath $candidate -PathType Leaf) {
            if ((Get-Item -LiteralPath $candidate -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'A staged cleanup file is a reparse point.' }
            Remove-Item -LiteralPath $candidate -Force
        }
    }
    foreach ($relative in $cleanupPolicy.excludedDirectories) {
        $candidate = Get-StagedPath $relative
        if (Test-Path -LiteralPath $candidate -PathType Container) {
            # These exact directories contain source-image fallbacks or
            # screenshots already embedded in the executable/current HTML.
            if ((Get-Item -LiteralPath $candidate -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'A staged cleanup directory is a reparse point.' }
            foreach ($child in (Get-ChildItem -LiteralPath $candidate -Recurse -Force)) {
                if ($child.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'A staged cleanup child is a reparse point.' }
            }
            Remove-Item -LiteralPath $candidate -Recurse -Force
        }
    }
    $records=New-Object 'Collections.Generic.List[object]'
    foreach($file in (Get-ChildItem -LiteralPath $stage -Recurse -File -Force | Sort-Object FullName)) {
        $relative=$file.FullName.Substring($stage.Length+1).Replace('\','/')
        [void]$records.Add([ordered]@{path=$relative;size=$file.Length;sha256=(Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()})
    }
    $distribution=[ordered]@{format='ev3-studio-distribution';schemaVersion=1;product='RoboMost';version=$packageVersion;platform='windows-x86_64';executable='RoboMost.exe';compatibilityExecutables=@();nativeWindowsValidated=(-not $CandidateOnly);guiStartupValidated=(-not $CandidateOnly);physicalEv3Tested=$false;webView2=[ordered]@{sdkVersion=$sdkSource.version;loader='WebView2Loader.dll';fixedRuntimeIncluded=$fixedRuntimeIncluded;runtimeMode=$(if($fixedRuntimeIncluded){'fixed'}else{'evergreen-or-addon'});runtimeNativeValidated=$false};files=$records.ToArray()}
    [IO.File]::WriteAllText((Join-Path $stage 'distribution-manifest.json'),($distribution|ConvertTo-Json -Depth 8),(New-Object Text.UTF8Encoding($false)))
    $backup=''
    if(Test-Path $OutputDirectory){$backup=$OutputDirectory+'.previous-'+[Guid]::NewGuid().ToString('N');Move-Item -LiteralPath $OutputDirectory -Destination $backup}
    try { Move-Item -LiteralPath $stage -Destination $OutputDirectory }
    catch { if($backup){Move-Item -LiteralPath $backup -Destination $OutputDirectory};throw }
    if($backup){Remove-Item -LiteralPath $backup -Recurse -Force}
    if (-not $SkipArchive) {
        $zip=$OutputDirectory.TrimEnd('\','/')+'.zip'
        if(Test-Path $zip){Remove-Item -LiteralPath $zip -Force}
        Compress-Archive -Path (Join-Path $OutputDirectory '*') -DestinationPath $zip -CompressionLevel Optimal
        Write-Host "Archive: $zip" -ForegroundColor Green
    }
    Write-Host "Application folder: $OutputDirectory" -ForegroundColor Green
    if($CandidateOnly){Write-Host 'Cross-built candidate: native Windows execution is checked automatically on first use; no successful Windows or brick execution is claimed here.'}
    else{Write-Host 'Windows package verified. Children and teachers do not need Visual Studio, WSL, CMake installation, or compiler path settings.'}
    if(-not $fixedRuntimeIncluded){Write-Host 'For offline blocks on a PC without Evergreen WebView2, extract the WebRuntime add-on beside RoboMost.exe; see WEB_RUNTIME_RU.md.'}
} finally {
    if(Test-Path $stage){Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue}
}
