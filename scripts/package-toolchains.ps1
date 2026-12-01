[CmdletBinding()]
param(
    [string]$SourceRoot,
    [string]$OutputRoot,
    [string]$ToolchainRoot,
    [switch]$CandidateOnly,
    [switch]$SkipArchive
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if (-not $SourceRoot) { $SourceRoot = Split-Path $PSScriptRoot -Parent }
$SourceRoot = [IO.Path]::GetFullPath($SourceRoot)
if (-not $OutputRoot) { $OutputRoot = Join-Path $SourceRoot 'dist\EV3Studio-toolchains-win64' }
$OutputRoot = [IO.Path]::GetFullPath($OutputRoot)
if (-not $ToolchainRoot) {
    foreach ($candidate in @($SourceRoot, (Join-Path $SourceRoot 'bundled-tools'),
        (Join-Path (Split-Path $SourceRoot -Parent) 'build_tools\native-windows\stage'))) {
        if (Test-Path (Join-Path $candidate 'toolchains\desktop\bin\g++.exe') -PathType Leaf) { $ToolchainRoot = $candidate; break }
    }
}
if (-not $ToolchainRoot) { throw 'The complete native Windows tools are missing. Extract the EV3 Studio tools add-on beside this project, then run this command again. No WSL or Visual Studio installation is needed on the destination computer.' }
$ToolchainRoot = [IO.Path]::GetFullPath($ToolchainRoot)
$onWindows = [Environment]::OSVersion.Platform -eq [PlatformID]::Win32NT
if (-not $CandidateOnly -and -not $onWindows) { throw 'Native verification must run on Windows. Use -CandidateOnly for an explicitly unverified cross-built candidate; the application will verify its native compiler automatically on first use.' }

function Relative-Path([string]$Path, [string]$Root) {
    $prefix = $Root.TrimEnd('\','/') + [IO.Path]::DirectorySeparatorChar
    if (-not $Path.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)) { throw "File is outside bundle: $Path" }
    return $Path.Substring($prefix.Length).Replace('\','/')
}
function Copy-Tree([string]$From, [string]$To) {
    if (-not (Test-Path -LiteralPath $From -PathType Container)) { throw "Missing tools folder: $From" }
    if ([IO.Path]::GetFullPath($From).TrimEnd('\','/') -eq [IO.Path]::GetFullPath($To).TrimEnd('\','/')) { return }
    New-Item -ItemType Directory -Path $To -Force | Out-Null
    Get-ChildItem -LiteralPath $From -Force | ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $To -Recurse -Force }
}
function Read-Pe([string]$Path) {
    $stream = [IO.File]::OpenRead($Path)
    try {
        $reader = New-Object IO.BinaryReader($stream)
        if ($reader.ReadUInt16() -ne 0x5a4d) { throw "Not a Windows executable: $Path" }
        $stream.Position = 0x3c; $pe = $reader.ReadUInt32()
        if ($pe -gt 1048576 -or $pe + 24 -ge $stream.Length) { throw "Invalid PE header: $Path" }
        $stream.Position = $pe
        if ($reader.ReadUInt32() -ne 0x4550) { throw "Invalid PE signature: $Path" }
        $machine = $reader.ReadUInt16(); $count = $reader.ReadUInt16()
        $stream.Position = $pe + 20; $optionalSize = $reader.ReadUInt16()
        $optional = $pe + 24; $stream.Position = $optional; $magic = $reader.ReadUInt16()
        if ($magic -eq 0x10b) { $directories = $optional + 96 }
        elseif ($magic -eq 0x20b) { $directories = $optional + 112 }
        else { throw "Unsupported PE format: $Path" }
        $sections = @()
        for ($i = 0; $i -lt $count; $i++) {
            $stream.Position = $optional + $optionalSize + 40 * $i + 8
            $virtualSize = $reader.ReadUInt32(); $address = $reader.ReadUInt32()
            $rawSize = $reader.ReadUInt32(); $raw = $reader.ReadUInt32()
            $sections += [PSCustomObject]@{ Address=$address; Size=[Math]::Max($virtualSize,$rawSize); Raw=$raw }
        }
        $rvaOffset = { param([uint32]$Rva)
            foreach ($section in $sections) { if ($Rva -ge $section.Address -and $Rva -lt $section.Address + $section.Size) { return [long]$section.Raw + $Rva - $section.Address } }
            throw "Invalid PE address in $Path"
        }
        $stream.Position = $directories + 8; $importsRva = $reader.ReadUInt32()
        $imports = @()
        if ($importsRva) {
            $descriptor = & $rvaOffset $importsRva
            for ($i = 0; $i -lt 1024; $i++) {
                $stream.Position = $descriptor + $i * 20
                $values = @($reader.ReadUInt32(),$reader.ReadUInt32(),$reader.ReadUInt32(),$reader.ReadUInt32(),$reader.ReadUInt32())
                if (($values | Measure-Object -Sum).Sum -eq 0) { break }
                $stream.Position = & $rvaOffset $values[3]
                $name = New-Object Text.StringBuilder
                for ($j = 0; $j -lt 512; $j++) { $b=$reader.ReadByte(); if ($b -eq 0) { break }; [void]$name.Append([char]$b) }
                $imports += $name.ToString()
            }
        }
        return [PSCustomObject]@{ Machine=$machine; Imports=$imports }
    } finally { $stream.Dispose() }
}
function Check-PeTree([string]$Root, [int]$Machine) {
    $binaries = @(Get-ChildItem -LiteralPath $Root -Recurse -File | Where-Object { $_.Extension -in @('.exe','.dll') })
    if (-not $binaries.Count) { throw "No Windows programs in $Root" }
    $dlls = @{}
    foreach ($file in $binaries) { if ($file.Extension -eq '.dll') { $dlls[$file.Name.ToLowerInvariant()] = $file.FullName } }
    $system = @('kernel32.dll','kernelbase.dll','user32.dll','msvcrt.dll','ucrtbase.dll','ntdll.dll','advapi32.dll',
        'shell32.dll','shlwapi.dll','ws2_32.dll','winmm.dll','ole32.dll','oleaut32.dll','gdi32.dll','comdlg32.dll',
        'comctl32.dll','imm32.dll','winspool.drv','bcrypt.dll','crypt32.dll','ncrypt.dll','secur32.dll','wintrust.dll',
        'userenv.dll','iphlpapi.dll','psapi.dll','dbghelp.dll','version.dll','setupapi.dll','netapi32.dll','normaliz.dll',
        'dwmapi.dll','dnsapi.dll','wtsapi32.dll','rpcrt4.dll','imagehlp.dll','hid.dll','powrprof.dll','synchronization.dll')
    foreach ($file in $binaries) {
        $pe = Read-Pe $file.FullName
        if ($pe.Machine -ne $Machine) { throw "Wrong Windows architecture in $($file.FullName): $($pe.Machine), expected $Machine" }
        foreach ($import in $pe.Imports) {
            $name=$import.ToLowerInvariant()
            if ($name -match '^(api-ms-win-|ext-ms-win-)' -or $system -contains $name) { continue }
            if (-not $dlls.ContainsKey($name)) { throw "Missing native DLL $import required by $($file.FullName)" }
        }
    }
    return @($binaries | ForEach-Object { Relative-Path $_.FullName $OutputRoot })
}
function Invoke-Checked([string]$Program,[string[]]$Arguments,[string]$Log) {
    $old = $ErrorActionPreference; $ErrorActionPreference='Continue'
    try { $text = (& $Program @Arguments 2>&1 | Out-String); $code=$LASTEXITCODE }
    finally { $ErrorActionPreference=$old }
    [IO.File]::AppendAllText($Log, ($Program + ' ' + ($Arguments -join ' ') + "`n" + $text + "`n"), (New-Object Text.UTF8Encoding($false)))
    if ($code -ne 0) { throw "Native tools verification failed ($code): $Program`n$text`nLog: $Log" }
    return $text
}
function Check-ArmElf([string]$Path) {
    $bytes=[IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -lt 52 -or $bytes[0] -ne 127 -or $bytes[1] -ne 69 -or $bytes[2] -ne 76 -or $bytes[3] -ne 70 -or $bytes[4] -ne 1 -or $bytes[5] -ne 1 -or [BitConverter]::ToUInt16($bytes,18) -ne 40) { throw 'ARM test did not produce a little-endian ELF32 ARM program.' }
    $flags=[BitConverter]::ToUInt32($bytes,36)
    if (($flags -shr 24) -ne 5 -or ($flags -band 0x200) -eq 0 -or ($flags -band 0x400) -ne 0) { throw 'ARM test has an incompatible EABI/floating-point ABI.' }
    $offset=[BitConverter]::ToUInt32($bytes,28); $size=[BitConverter]::ToUInt16($bytes,42); $count=[BitConverter]::ToUInt16($bytes,44)
    for ($i=0;$i -lt $count;$i++) { if ([BitConverter]::ToUInt32($bytes,$offset+$i*$size) -eq 3) { throw 'ARM program is dynamically linked; static linking is required.' } }
}

New-Item -ItemType Directory -Path $OutputRoot -Force | Out-Null
Remove-Item -LiteralPath (Join-Path $OutputRoot 'toolchains\manifest.json') -Force -ErrorAction SilentlyContinue
foreach ($relative in @('toolchains\desktop','toolchains\ev3','tools\cmake','tools\ninja')) { Copy-Tree (Join-Path $ToolchainRoot $relative) (Join-Path $OutputRoot $relative) }
Get-ChildItem -LiteralPath (Join-Path $ToolchainRoot 'toolchains') -File | Where-Object { $_.Name -ne 'manifest.json' } | ForEach-Object {
    $destination=Join-Path $OutputRoot ('toolchains\'+$_.Name)
    if($_.FullName -ne $destination){Copy-Item -LiteralPath $_.FullName -Destination $destination -Force}
}
$licenses = Join-Path $ToolchainRoot 'toolchains\licenses'
if (-not (Test-Path $licenses -PathType Container) -or -not @(Get-ChildItem $licenses -Recurse -File).Count) { throw 'The native tools license/source notices are missing. Refusing to package an incomplete compiler distribution.' }
Copy-Tree $licenses (Join-Path $OutputRoot 'toolchains\licenses')
$desktopRequired = @(Check-PeTree (Join-Path $OutputRoot 'toolchains\desktop') 0x8664)
$ev3Required = @(Check-PeTree (Join-Path $OutputRoot 'toolchains\ev3') 0x14c)
$toolsRequired = @(Check-PeTree (Join-Path $OutputRoot 'tools') 0x8664)
$desktop='toolchains/desktop/bin/g++.exe'; $arm='toolchains/ev3/bin/arm-c4ev3-linux-gnueabi-g++.exe'; $armC='toolchains/ev3/bin/arm-c4ev3-linux-gnueabi-gcc.exe'
$cmake='tools/cmake/bin/cmake.exe'; $ninja='tools/ninja/ninja.exe'
foreach ($path in @($desktop,$arm,$armC,$cmake,$ninja)) { if (-not (Test-Path (Join-Path $OutputRoot $path) -PathType Leaf)) { throw "Required tool is missing: $path" } }
$validation=[ordered]@{
    desktop=[ordered]@{status='candidate';runner='structural';peClosure=$true;cpp17=$false;runtimeSmoke=$false}
    ev3=[ordered]@{status='candidate';runner='structural';peClosure=$true;cpp17=$false;sdkStaticLink=$false;elf32Arm=$false;softFloat=$false;physical=$false}
    tools=[ordered]@{status='candidate';runner='structural';peClosure=$true;cmakeConfigure=$false;ninjaBuild=$false}
}
if (-not $CandidateOnly) {
    $runtime=Join-Path $SourceRoot 'runtime'
    if (-not (Test-Path (Join-Path $runtime 'brick\CMakeLists.txt'))) { throw 'The full EV3 Studio runtime sources are needed for native verification.' }
    $work=Join-Path $OutputRoot 'toolchains\validation'
    New-Item -ItemType Directory -Path $work -Force | Out-Null
    $log=Join-Path $work 'native-windows.log'; [IO.File]::WriteAllText($log,'',(New-Object Text.UTF8Encoding($false)))
    $utf8=New-Object Text.UTF8Encoding($false)
    $ports=Join-Path $work 'studio_ports.h'
    [IO.File]::WriteAllText($ports,"#pragma once`n#include `"ev3.h`"`ninline constexpr MotorPort Drive=B;`ninline constexpr SensorPort Eye=S1;`n",$utf8)
    $extra=Join-Path $work 'helper.cpp'; [IO.File]::WriteAllText($extra,"int Helper() { return int(Drive)+int(Eye)+40; }`n",$utf8)
    $sample=Join-Path $work 'desktop.cpp'
    [IO.File]::WriteAllText($sample,"#include `"ev3.h`"`n#include <tuple>`nint Helper(); int ev3_user_main() { auto [a,b]=std::make_tuple(20,22); SharedValue<int> value{0}; auto t=StartTask([&]{value.Set(Helper());}); WaitTask(t); if(value.Get()!=a+b) return 1; Print(`"EV3STUDIO_CPP17_OK`"); return 0; }`n",$utf8)
    $previousPath=$env:PATH
    $isolatedNames=@('GCC_EXEC_PREFIX','COMPILER_PATH','LIBRARY_PATH','CPATH','C_INCLUDE_PATH','CPLUS_INCLUDE_PATH','EV3STUDIO_PORT','EV3STUDIO_TOKEN','EV3STUDIO_ROBOT')
    $previousEnvironment=@{}
    foreach($name in $isolatedNames){$previousEnvironment[$name]=[Environment]::GetEnvironmentVariable($name,'Process');[Environment]::SetEnvironmentVariable($name,$null,'Process')}
    try {
        $env:PATH=(Join-Path $OutputRoot 'toolchains\desktop\bin')+';'+$previousPath
        $desktopArgs=@('-std=c++17','-O0','-pthread','-static','-static-libgcc','-static-libstdc++','-I',$runtime,'-include',$ports,$sample,$extra)
        foreach ($name in @('runtime.cpp','launcher.cpp','screen.cpp','screen_api.cpp','extra_api.cpp','device_config.cpp','sensor_api.cpp')) { $file=Join-Path $runtime $name; if(Test-Path $file){$desktopArgs+=$file} }
        $desktopExe=Join-Path $work 'desktop-check.exe'; $desktopArgs+=@('-o',$desktopExe,'-lws2_32')
        Invoke-Checked (Join-Path $OutputRoot $desktop) $desktopArgs $log | Out-Null
        $desktopOutput=Invoke-Checked $desktopExe @() $log
        if ($desktopOutput -notmatch 'EV3STUDIO_CPP17_OK') { throw 'The native desktop runtime did not pass its C++17/task execution test.' }
        $armSource=Join-Path $work 'arm.cpp'
        [IO.File]::WriteAllText($armSource,"int Helper(); int main() { SetMotorSpeed(Drive,Helper()); auto color=GetColorHSV(Eye); Print(color.hue); StopAllMotors(); return 0; }`n",$utf8)
        $wrapper=Join-Path $work 'arm-wrapper.cpp'
        [IO.File]::WriteAllText($wrapper,"#include `"studio_ports.h`"`n#define main ev3_user_main`n"+[IO.File]::ReadAllText($armSource)+"`n#undef main`n",$utf8)
        $armBuild=Join-Path $work 'arm-build'
        $env:PATH=(Join-Path $OutputRoot 'toolchains\ev3\bin')+';'+(Join-Path $OutputRoot 'tools\cmake\bin')+';'+(Join-Path $OutputRoot 'tools\ninja')+';'+$previousPath
        $configure=@('-S',(Join-Path $runtime 'brick'),'-B',$armBuild,'-G','Ninja',('-DCMAKE_MAKE_PROGRAM='+(Join-Path $OutputRoot $ninja)),('-DCMAKE_C_COMPILER='+(Join-Path $OutputRoot $armC)),('-DCMAKE_CXX_COMPILER='+(Join-Path $OutputRoot $arm)),('-DSTUDENT_SOURCE='+$armSource),('-DSTUDENT_WRAPPER='+$wrapper),('-DSTUDENT_CONFIG_HEADER='+$ports),('-DSTUDENT_EXTRA_SOURCES='+$extra),'-DCMAKE_C_FLAGS=-mcpu=arm926ej-s -mfloat-abi=soft','-DCMAKE_CXX_FLAGS=-mcpu=arm926ej-s -mfloat-abi=soft','-DCMAKE_BUILD_TYPE=Release','-DEV3STUDIO_STATIC=ON')
        Invoke-Checked (Join-Path $OutputRoot $cmake) $configure $log | Out-Null
        Invoke-Checked (Join-Path $OutputRoot $cmake) @('--build',$armBuild,'--parallel','2') $log | Out-Null
        $elf=Join-Path $armBuild 'program.elf'; Check-ArmElf $elf
        Copy-Item -LiteralPath $elf -Destination (Join-Path $work 'arm-check.elf') -Force
        Remove-Item -LiteralPath $armBuild -Recurse -Force
        $validation.desktop=[ordered]@{status='passed';runner='windows';peClosure=$true;cpp17=$true;runtimeSmoke=$true;staticLink=$true;parallelTasks=$true}
        $validation.ev3=[ordered]@{status='passed';runner='windows';peClosure=$true;cpp17=$true;sdkStaticLink=$true;elf32Arm=$true;softFloat=$true;physical=$false}
        $validation.tools=[ordered]@{status='passed';runner='windows';peClosure=$true;cmakeConfigure=$true;ninjaBuild=$true}
    } finally { $env:PATH=$previousPath; foreach($name in $isolatedNames){[Environment]::SetEnvironmentVariable($name,$previousEnvironment[$name],'Process')} }
}
$files=New-Object 'Collections.Generic.List[object]'
foreach ($root in @((Join-Path $OutputRoot 'toolchains'),(Join-Path $OutputRoot 'tools'))) {
    foreach ($file in (Get-ChildItem -LiteralPath $root -Recurse -File -Force | Sort-Object FullName)) {
        $relative=Relative-Path $file.FullName $OutputRoot
        if ($relative -eq 'toolchains/manifest.json') { continue }
        [void]$files.Add([ordered]@{path=$relative;size=$file.Length;sha256=(Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()})
    }
}
$manifest=[ordered]@{format='ev3-studio-toolchains';schemaVersion=1;bundleVersion='0.4.0';host='windows-x86_64';createdAt=[DateTime]::UtcNow.ToString('o');
    desktop=[ordered]@{compiler=$desktop;hostArchitecture='x86_64';target='x86_64-w64-mingw32';required=$desktopRequired};
    ev3=[ordered]@{compiler=$arm;cCompiler=$armC;hostArchitecture='i686';target='arm-linux-gnueabi';flags=@('-mcpu=arm926ej-s','-mfloat-abi=soft');required=$ev3Required};
    tools=[ordered]@{cmake=$cmake;ninja=$ninja;required=$toolsRequired};validation=$validation;files=$files.ToArray();
    licenses=@(Get-ChildItem (Join-Path $OutputRoot 'toolchains\licenses') -Recurse -File | ForEach-Object { Relative-Path $_.FullName $OutputRoot })}
[IO.File]::WriteAllText((Join-Path $OutputRoot 'toolchains\manifest.json'),($manifest|ConvertTo-Json -Depth 12),(New-Object Text.UTF8Encoding($false)))
if (-not $SkipArchive) {
    $zip=$OutputRoot.TrimEnd('\','/')+'.zip'
    if(Test-Path $zip){Remove-Item -LiteralPath $zip -Force}
    Compress-Archive -Path @((Join-Path $OutputRoot 'toolchains'),(Join-Path $OutputRoot 'tools')) -DestinationPath $zip -CompressionLevel Optimal
    Write-Host "Tools archive: $zip"
}
if ($CandidateOnly) { Write-Host 'Structural candidate prepared. Native Windows execution is not claimed; EV3 Studio performs its local first-use compiler check automatically.' }
else { Write-Host 'Native Windows compiler bundle verified. It is ready for offline application packaging; physical EV3 execution is not claimed.' }
