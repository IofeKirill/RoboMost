param(
    [Parameter(Mandatory)][ValidateSet('Prepare', 'BackupProjects', 'Finish')][string]$Mode,
    [Parameter(Mandatory)][string]$Directory,
    [Parameter(Mandatory)][int]$Selection,
    [string]$BackupDirectory,
    [string]$DiagnosticFile
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$check = 'Read component plan'
$component = ''
$relativeFile = ''
trap {
    $record = $_
    $message = "RoboMost $Mode | $check | module=$component | file=$relativeFile | line=$($record.InvocationInfo.ScriptLineNumber)" + [Environment]::NewLine + $record.Exception.Message
    [Console]::Error.WriteLine($message)
    if ($DiagnosticFile) {
        try { [IO.File]::WriteAllText($DiagnosticFile, $message, [Text.Encoding]::UTF8) } catch { }
    }
    exit 1
}

$plan = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'ComponentPlan.json') -Encoding UTF8 -Raw | ConvertFrom-Json
if (($Selection -band $plan.selectionMask) -ne $Selection) {
    throw "Unknown installation selection: $Selection"
}
$separator = [IO.Path]::DirectorySeparatorChar
$root = [IO.Path]::GetFullPath($Directory).TrimEnd($separator) + $separator
$checked = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
$parts = Join-Path $PSScriptRoot 'parts'

function Test-Selected([string]$Module) {
    if ($Module -eq 'core') { return $true }
    $required = [int]$plan.requires.$Module
    return ($Selection -band $plan.modules.$Module) -ne 0 -and ($Selection -band $required) -eq $required
}

function Get-Target([string]$Relative) {
    $path = [IO.Path]::GetFullPath((Join-Path $root $Relative))
    if (-not $path.StartsWith($root, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Invalid installation path: $Relative"
    }
    $ancestor = $path
    while ($ancestor.StartsWith($root, [StringComparison]::OrdinalIgnoreCase) -and $checked.Add($ancestor)) {
        if (Test-Path -LiteralPath $ancestor) {
            $item = Get-Item -LiteralPath $ancestor -Force
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
                throw "A file or subfolder is a symbolic link: $ancestor"
            }
        }
        $ancestor = [IO.Path]::GetDirectoryName($ancestor)
    }
    return $path
}

if ($Mode -eq 'Prepare') {
    $check = 'Read previous distribution-manifest.json'
    $old = @{}
    $ownership = Get-Target 'distribution-manifest.json'
    if ($plan.schema -eq 1 -and [IO.File]::Exists($ownership)) {
        $prior = ConvertFrom-Json -InputObject ([IO.File]::ReadAllText($ownership))
        if ($prior.version -match '^\d+\.\d+\.\d+$' -and [version]$prior.version -gt [version]$plan.version) {
            throw 'Cannot install an older version of RoboMost.'
        }
        foreach ($row in $prior.files) { $old[([string]$row.path).Replace('\','/') -replace '^(\./)+',''] = $row.sha256 }
    }
    $check = 'Verify destination files'
    foreach ($file in $plan.files) {
        $component = $file.module
        $relativeFile = $file.path
        if (Test-Selected $file.module) {
            $destination = Get-Target $file.path
            if ($plan.schema -eq 1 -and [IO.File]::Exists($destination)) {
                $present = (Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash
                $key = ([string]$file.path).Replace('\','/') -replace '^(\./)+',''
                if ($present -ine $file.sha256 -and $present -ine $old[$key]) {
                    $why = if (-not [IO.File]::Exists($ownership)) { 'distribution-manifest.json missing' } elseif (-not $old.ContainsKey($key)) { 'no record in previous manifest' } else { 'file differs from previous manifest' }
                    throw "A local file would be overwritten: $destination. $why. Local SHA256=$present. No changes were made to this file. Keep this installation and choose a new, empty installation folder."
                }
            }
        }
    }
    [void](Get-Target 'distribution-manifest.json')
    $relativeFile = ''
    $component = ''
    $check = 'Prepare optional packages'
    $packages = @($plan.packages.PSObject.Properties)
    if ($packages.Count) {
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        [void][IO.Directory]::CreateDirectory($parts)
        foreach ($entry in $packages) {
            if (-not (Test-Selected $entry.Name)) { continue }
            $component = $entry.Name
            $archive = Join-Path $parts ($entry.Name + '.zip')
            Write-Output "Downloading $($entry.Name)"
            Invoke-WebRequest -UseBasicParsing -TimeoutSec 600 -Uri $entry.Value.url -OutFile $archive
            if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ine $entry.Value.sha256) {
                throw "The $($entry.Name) component could not be verified."
            }
            [IO.Compression.ZipFile]::ExtractToDirectory($archive, (Join-Path $parts $entry.Name))
            Remove-Item -LiteralPath $archive
        }
    }
    exit 0
}

$check = 'Copy and verify selected components'
if ($Mode -eq 'BackupProjects') {
    if (-not $BackupDirectory) { throw 'Project backup directory is missing.' }
    $backupRoot = [IO.Path]::GetFullPath($BackupDirectory)
    if (($backupRoot.TrimEnd($separator) + $separator).StartsWith($root, [StringComparison]::OrdinalIgnoreCase)) {
        # Keep the backup out of the directory the old uninstaller will touch.
        $backupRoot = Join-Path ([IO.Path]::GetDirectoryName($root.TrimEnd($separator))) 'RoboMost Update backups'
    }
    $backup = Join-Path $backupRoot ((Get-Date -Format 'yyyy-MM-dd_HH-mm-ss') + '_' + [Guid]::NewGuid().ToString('N').Substring(0, 8))
    $oldManifest = Get-Content -LiteralPath (Get-Target 'distribution-manifest.json') -Encoding UTF8 -Raw | ConvertFrom-Json
    if (-not $oldManifest.files) { throw 'Previous distribution manifest does not list installed files.' }
    $editable = @('.robomost', '.ev3project', '.rmdiagram', '.rmtask', '.rmfield', '.rmrobot', '.rmsim', '.rmscene', '.rmcircuit', '.wbproj', '.cpp', '.cc', '.cxx', '.h', '.hpp', '.ino', '.nxc', '.py', '.xml')
    $filesToCheck = @{}
    foreach ($file in $oldManifest.files) {
        $filesToCheck[[string]$file.path] = $file.sha256
    }
    foreach ($file in $plan.files) {
        if (-not $filesToCheck.ContainsKey([string]$file.path)) {
            # The old uninstaller knows every component path, even when that component was not installed.
            $filesToCheck[[string]$file.path] = ''
        }
    }
    foreach ($relative in $filesToCheck.Keys) {
        $extension = [IO.Path]::GetExtension($relative)
        $example = $relative -match '^resources/(examples|projects|fields)/'
        $component = $relative -match '^(toolchains|runtime|tools|arduino-sdk|web-runtime)/'
        if (-not $example -and ($component -or $extension -notin $editable)) { continue }
        $path = Get-Target $relative
        if ([IO.File]::Exists($path) -and (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ine $filesToCheck[$relative]) {
            $destination = Join-Path $backup $relative
            [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($destination))
            [IO.File]::Copy($path, $destination, $false)
        }
    }
    if ([IO.Directory]::Exists($backup)) { Write-Output "Modified project files backed up to $backup" }
    exit 0
}

$manifestPath = Get-Target 'distribution-manifest.json'
$previous = @{}
if ([IO.File]::Exists($manifestPath)) {
    $raw = [IO.File]::ReadAllText($manifestPath)
    if ($raw.Length -ne 0) {
        try {
            $manifest = ConvertFrom-Json -InputObject $raw
            foreach ($record in $manifest.files) {
                $previous[$record.path] = $record.sha256
            }
        } catch {
            Write-Output 'Previous distribution manifest could not be read.'
        }
    }
}

$installed = [Collections.Generic.List[object]]::new()
$removeDirectories = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
foreach ($file in $plan.files) {
    $component = $file.module
    $relativeFile = $file.path
    if (Test-Selected $file.module) {
        $installed.Add($file)
        if ($null -ne $plan.packages.PSObject.Properties[$file.module]) {
            $source = Join-Path (Join-Path $parts $file.module) $file.path
            $destination = Get-Target $file.path
            [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($destination))
            [IO.File]::Copy($source, $destination, $true)
        }
    } elseif ($previous.ContainsKey($file.path)) {
        # Remove previously shipped files only when their contents still match.
        $path = Get-Target $file.path
        if ([IO.File]::Exists($path) -and (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ieq $previous[$file.path]) {
            [IO.File]::Delete($path)
            $parent = [IO.Path]::GetDirectoryName($path)
            while ($parent.StartsWith($root, [StringComparison]::OrdinalIgnoreCase)) {
                [void]$removeDirectories.Add($parent)
                $parent = [IO.Path]::GetDirectoryName($parent)
            }
        }
    }
}
foreach ($directoryPath in ($removeDirectories | Sort-Object Length -Descending)) {
    if ([IO.Directory]::Exists($directoryPath) -and -not ([IO.Directory]::EnumerateFileSystemEntries($directoryPath) | Select-Object -First 1)) {
        [IO.Directory]::Delete($directoryPath)
    }
}

$check = 'Write distribution-manifest.json'
$record = [ordered]@{
    schema = 1
    selectedMask = $Selection
    selectionMask = $plan.selectionMask
    modules = $plan.modules
    requires = $plan.requires
    version = $plan.version
    installerRevision = $plan.installerRevision
    platform = $plan.platform
    files = @($installed.ToArray())
}
$temporary = Join-Path $root ('.manifest-' + [Guid]::NewGuid() + '.tmp')
$backup = $temporary + '.old'
try {
    [IO.File]::WriteAllText($temporary, ($record | ConvertTo-Json -Depth 4 -Compress))
    if ([IO.File]::Exists($manifestPath)) {
        [IO.File]::Replace($temporary, $manifestPath, $backup)
    } else {
        [IO.File]::Move($temporary, $manifestPath)
    }
} finally {
    [IO.File]::Delete($temporary)
    [IO.File]::Delete($backup)
}
