[CmdletBinding()]
param([string]$Distribution = '')
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

# WSL exec output is UTF-8; older WSL distro listings may contain UTF-16 NULs.
[Console]::OutputEncoding = New-Object Text.UTF8Encoding($false)
$wslCommand = Get-Command wsl.exe -ErrorAction SilentlyContinue
if (-not $wslCommand) {
    throw 'WSL is not installed. In administrator PowerShell run: wsl --install -d Ubuntu. Restart Windows if requested, open Ubuntu once and create a Linux user, then run this script again.'
}
$wslExecutable = $wslCommand.Source

function Invoke-WslQuery([string[]]$Arguments) {
    $previousPreference = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $text = (& $wslExecutable @Arguments 2>&1 | Out-String)
        $code = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $previousPreference
    }
    [PSCustomObject]@{ Code = $code; Text = $text.Replace([string][char]0, '').Trim([char]0xFEFF, [char]13, [char]10, [char]32) }
}

$listing = Invoke-WslQuery @('--list', '--quiet')
if ($listing.Code -ne 0) {
    throw "WSL cannot list distributions. In administrator PowerShell run: wsl --install -d Ubuntu. Restart Windows if requested, then open Ubuntu once. WSL reported: $($listing.Text)"
}
$installed = @($listing.Text -split "`r?`n" | ForEach-Object { $_.Trim() } | Where-Object { $_ })
$Distribution = $Distribution.Trim()
if (-not $Distribution) {
    $preferred = @($installed | Where-Object { $_ -eq 'Ubuntu' })
    if ($preferred.Count -eq 0) {
        $preferred = @($installed | Where-Object { $_ -match '^Ubuntu-' } | Sort-Object -Descending)
    }
    if ($preferred.Count -eq 0) {
        throw 'No Ubuntu distribution was found. In administrator PowerShell run: wsl --install -d Ubuntu. Open Ubuntu once and create a Linux user. For an existing Debian/Ubuntu distribution with another name, rerun with -Distribution <exact-name>. Use wsl --list --quiet to see its name.'
    }
    $Distribution = $preferred[0]
} else {
    $matching = @($installed | Where-Object { $_ -eq $Distribution })
    if ($matching.Count -eq 0) {
        throw "WSL distribution '$Distribution' is not installed. Use wsl --list --quiet to see installed names, or install Ubuntu with: wsl --install -d Ubuntu"
    }
    $Distribution = $matching[0]
}
$startup = Invoke-WslQuery @('--distribution', $Distribution, '--exec', '/bin/true')
if ($startup.Code -ne 0) {
    throw "Cannot start WSL distribution '$Distribution'. Open it from the Start menu (or run wsl -d $Distribution), finish creating the Linux user, then run this script again. WSL reported: $($startup.Text)"
}
Write-Host "Setting up the local EV3 ARM compiler in WSL: $Distribution"
Write-Host 'This installs build tools inside Linux. It does not change the EV3 firmware.'

$linuxScript = @'
set -euo pipefail
export LC_ALL=C
export DEBIAN_FRONTEND=noninteractive
if [ "$(uname -m)" != x86_64 ]; then
    echo 'This pinned EV3 toolchain requires an x86-64 WSL distribution.' >&2
    exit 1
fi
if ! command -v apt-get >/dev/null 2>&1; then
    echo 'Use an Ubuntu or Debian WSL distribution for this setup.' >&2
    exit 1
fi
install_root=/opt/ev3-studio-toolchain
work=$(mktemp -d /tmp/ev3-studio-toolchain.XXXXXX)
stage=''
backup=''
cleanup() {
    result=$?
    if [ -n "$stage" ] && [ -d "$stage" ]; then rm -rf -- "$stage"; fi
    rm -rf -- "$work"
    exit "$result"
}
trap cleanup EXIT
cat > "$work/check.cpp" <<'CPP'
#include <atomic>
#include <pthread.h>
#include <tuple>
std::atomic<double> value{0.0};
void *worker(void *) { value.store(3.5); return nullptr; }
int main() {
    auto pair = std::make_tuple(1, 2);
    auto [one, two] = pair;
    pthread_t thread;
    if (pthread_create(&thread, nullptr, worker, nullptr)) return 1;
    if (pthread_join(thread, nullptr)) return 2;
    return value.load() == 3.5 && one + two == 3 ? 0 : 3;
}
CPP
verify_toolchain() {
    root=$1
    prefix="$root/bin/arm-c4ev3-linux-uclibceabi-"
    [ -x "${prefix}gcc" ] && [ -x "${prefix}g++" ] && [ -x "${prefix}readelf" ] || return 1
    "${prefix}gcc" --version >/dev/null 2>&1 || return 1
    "${prefix}g++" --version >/dev/null 2>&1 || return 1
    [ "$("${prefix}g++" -dumpmachine)" = arm-c4ev3-linux-uclibceabi ] || return 1
    [ "$("${prefix}g++" -dumpfullversion -dumpversion)" = 8.2.1 ] || return 1
    "${prefix}g++" -std=c++17 -static -pthread "$work/check.cpp" -latomic -o "$work/check.elf" || return 1
    "${prefix}readelf" -h "$work/check.elf" > "$work/elf-header.txt" || return 1
    grep -q 'Class:.*ELF32' "$work/elf-header.txt" || return 1
    grep -q 'Machine:.*ARM' "$work/elf-header.txt" || return 1
    "${prefix}readelf" -l "$work/check.elf" > "$work/elf-segments.txt" || return 1
    if grep -q 'INTERP' "$work/elf-segments.txt"; then return 1; fi
}

# Reuse a complete installation without downloading the archive again.
compiler_ready=0
if verify_toolchain "$install_root"; then compiler_ready=1; fi
packages=''
for entry in cmake:cmake ninja:ninja-build; do
    tool=${entry%%:*}
    if [ ! -x "/usr/bin/$tool" ]; then packages="$packages ${entry#*:}"; fi
done
if [ "$compiler_ready" -eq 0 ]; then
    for entry in curl:curl xz:xz-utils; do
        tool=${entry%%:*}
        if ! command -v "$tool" >/dev/null 2>&1; then packages="$packages ${entry#*:}"; fi
    done
    if [ ! -f /etc/ssl/certs/ca-certificates.crt ]; then packages="$packages ca-certificates"; fi
fi
if [ -n "$packages" ]; then
    apt-get update
    # These fixed package names do not contain user-supplied shell text.
    apt-get install -y --no-install-recommends $packages
fi
if [ "$compiler_ready" -eq 0 ]; then
    archive="$work/toolchain.tar.xz"
    url=https://github.com/c4ev3/C4EV3.Toolchain/releases/download/C4EV3.Toolchain-2019.08.0/C4EV3.Toolchain-v2019.08.0-arm-c4ev3-linux-uclibceabi-gcc-8.2.1-uclibc-ng-1.0.31-binutils-2.31.1-kernel-2.6.33-rc4-sanitized_linux-amd64.tar.xz
    curl --fail --location --retry 3 --connect-timeout 30 "$url" -o "$archive"
    printf '%s  %s\n' 8514ad3a34db23f10c26570635b9b35828d71eb11d923103c418d5bc44c3ec3a "$archive" | sha256sum -c -
    stage=$(mktemp -d /opt/ev3-studio-toolchain.staging.XXXXXX)
    tar -xJf "$archive" -C "$stage" --strip-components=3
    chmod -R a+rX "$stage"
    if ! verify_toolchain "$stage"; then
        echo 'The downloaded compiler did not pass its C++17/static ARM link test. Existing installation was kept.' >&2
        exit 1
    fi
    printf '%s\n' "$url" > "$stage/TOOLCHAIN_SOURCE.txt"
    if [ -e "$install_root" ]; then
        backup=$(mktemp -d /opt/ev3-studio-toolchain.previous.XXXXXX)
        rmdir "$backup"
        mv -- "$install_root" "$backup"
    fi
    if ! mv -- "$stage" "$install_root"; then
        if [ -n "$backup" ]; then mv -- "$backup" "$install_root"; fi
        exit 1
    fi
    if ! verify_toolchain "$install_root"; then
        mv -- "$install_root" "$stage"
        if [ -n "$backup" ]; then mv -- "$backup" "$install_root"; fi
        echo 'The compiler failed verification at its final path. The previous installation was restored.' >&2
        exit 1
    fi
    stage=''
    if [ -n "$backup" ]; then rm -rf -- "$backup"; fi
else
    echo 'Reusing the existing verified EV3 ARM compiler.'
fi
/usr/bin/cmake --version
/usr/bin/ninja --version
"$install_root/bin/arm-c4ev3-linux-uclibceabi-g++" --version
echo 'EV3 Studio toolchain verified: C++17, pthread/atomic, static ELF32 ARM. No program was run on a brick.'
'@
$temporary = Join-Path ([IO.Path]::GetTempPath()) ('ev3-studio-toolchain-' + [Guid]::NewGuid().ToString('N') + '.sh')
try {
    [IO.File]::WriteAllText($temporary, $linuxScript.Replace("`r`n", "`n") + "`n", (New-Object Text.UTF8Encoding($false)))
    $translation = Invoke-WslQuery @('--distribution', $Distribution, '--exec', 'wslpath', '-a', '-u', $temporary)
    if ($translation.Code -ne 0 -or -not $translation.Text.StartsWith('/')) {
        throw "WSL could not translate the temporary setup script path: $($translation.Text)"
    }
    & $wslExecutable --distribution $Distribution --user root --exec /bin/bash $translation.Text
    if ($LASTEXITCODE -ne 0) {
        throw 'ARM toolchain setup failed. The application settings were not changed. Read the Linux error above, then run this script again.'
    }
} finally {
    Remove-Item -LiteralPath $temporary -Force -ErrorAction SilentlyContinue
}

# Qt QSettings uses this per-user location; a Windows administrator is not needed.
$settings = 'HKCU:\Software\RoboStudio\EV3Studio\compiler'
function Get-CompilerSetting([string]$Name) {
    $entry = Get-ItemProperty -LiteralPath $settings -Name $Name -ErrorAction SilentlyContinue
    if ($entry) {
        $property = $entry.PSObject.Properties[$Name]
        if ($property) { return [string]$property.Value }
    }
    return ''
}
$previousArm = Get-CompilerSetting 'arm'
$previousC = Get-CompilerSetting 'armC'
$previousDistro = Get-CompilerSetting 'wslDistro'
$previousWsl = (Get-CompilerSetting 'armUseWsl') -match '^(1|true)$'
$preserveSelection = $false
if ($previousArm) {
    if (-not $previousC -and $previousArm -match 'g\+\+(?=\.exe$|$)') {
        $previousC = $previousArm -replace 'g\+\+(?=\.exe$|$)', 'gcc'
    }
    if ($previousWsl) {
        if (-not $previousDistro) { $previousDistro = 'Ubuntu' }
        if (($installed -contains $previousDistro) -and $previousArm.StartsWith('/') -and $previousC.StartsWith('/')) {
            $cppCheck = Invoke-WslQuery @('--distribution', $previousDistro, '--exec', $previousArm, '-dumpmachine')
            $cCheck = Invoke-WslQuery @('--distribution', $previousDistro, '--exec', $previousC, '--version')
            $preserveSelection = $cppCheck.Code -eq 0 -and $cppCheck.Text -match '^arm.*linux' -and $cCheck.Code -eq 0
        }
    } else {
        $preserveSelection = $previousC -and (Test-Path -LiteralPath $previousArm -PathType Leaf) -and (Test-Path -LiteralPath $previousC -PathType Leaf)
    }
}
if ($preserveSelection) {
    Write-Host ''
    Write-Host "Ready. The verified standard compiler is available in WSL '$Distribution'."
    Write-Host "Your existing compiler selection was kept: $previousArm"
    Write-Host 'Return to EV3 Studio and retry Build/Upload. Select the standard WSL compiler in Settings only if you want to switch.'
} else {
    New-Item -Path $settings -Force | Out-Null
    New-ItemProperty -Path $settings -Name armUseWsl -PropertyType DWord -Value 1 -Force | Out-Null
    New-ItemProperty -Path $settings -Name wslDistro -PropertyType String -Value $Distribution -Force | Out-Null
    New-ItemProperty -Path $settings -Name arm -PropertyType String -Value '/opt/ev3-studio-toolchain/bin/arm-c4ev3-linux-uclibceabi-g++' -Force | Out-Null
    New-ItemProperty -Path $settings -Name armC -PropertyType String -Value '/opt/ev3-studio-toolchain/bin/arm-c4ev3-linux-uclibceabi-gcc' -Force | Out-Null
    New-ItemProperty -Path $settings -Name wslCmake -PropertyType String -Value '/usr/bin/cmake' -Force | Out-Null
    New-ItemProperty -Path $settings -Name wslNinja -PropertyType String -Value '/usr/bin/ninja' -Force | Out-Null
    Write-Host ''
    Write-Host "Ready. EV3 compiler settings now use local WSL '$Distribution'."
    Write-Host 'Return to EV3 Studio and retry Build/Upload. If settings were already open, close and reopen that dialog.'
}
Write-Host 'Desktop application and 2D-model programs still use your Windows compiler.'
