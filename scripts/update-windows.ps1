# SPDX-License-Identifier: GPL-2.0-or-later
param([int]$ObsProcessId, [string]$ObsExe, [string]$Reopen, [string]$Digest, [string]$Portable)
$ErrorActionPreference = 'Stop'
$stage = $PSScriptRoot
$log = Join-Path $stage 'update.log'
try {
    if ($Digest -notmatch '^[0-9a-f]{64}$' -or (Get-FileHash -LiteralPath (Join-Path $stage 'package')).Hash.ToLower() -ne $Digest) { throw 'Package checksum mismatch' }
    $process = Get-Process -Id $ObsProcessId -ErrorAction SilentlyContinue
    if ($process -and !$process.WaitForExit(180000)) { throw 'OBS did not close; update canceled' }
    if (Get-Process obs64 -ErrorAction SilentlyContinue) { throw 'Another OBS process is still running' }
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [IO.Compression.ZipFile]::OpenRead((Join-Path $stage 'package'))
    try {
        if ($archive.Entries.Count -gt 10000 -or ($archive.Entries | Measure-Object -Property Length -Sum).Sum -gt 524288000) { throw 'Archive is too large' }
        foreach ($entry in $archive.Entries) {
            $name = $entry.FullName.Replace('\','/')
            if ($name.StartsWith('/') -or $name.Contains(':') -or $name.Split('/') -contains '..' -or
                (($entry.ExternalAttributes -shr 16) -band 0xF000) -eq 0xA000) { throw 'Unsafe archive entry' }
        }
    } finally { $archive.Dispose() }
    $extract = Join-Path $stage 'extracted'
    [IO.Compression.ZipFile]::ExtractToDirectory((Join-Path $stage 'package'), $extract)
    $installers = @(Get-ChildItem -LiteralPath $extract -Filter install-windows.ps1 -Recurse)
    if ($installers.Count -ne 1) { throw 'Expected one installer' }
    $root = Split-Path (Split-Path (Split-Path $ObsExe -Parent) -Parent) -Parent
    # Elevate only the installer. This helper and reopened OBS keep their original token.
    $installerPath = $installers[0].FullName
    $arguments = '-NoProfile -ExecutionPolicy Bypass -File "' + $installerPath + '" -ObsPath "' + $root + '"'
    if ($Portable -eq '1' -or (Test-Path -LiteralPath (Join-Path $root 'portable_mode.txt'))) { $arguments += ' -Portable' }
    $result = Start-Process -FilePath "$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe" -ArgumentList $arguments -Verb RunAs -WindowStyle Hidden -Wait -PassThru
    if ($result.ExitCode -ne 0) { throw "Installer failed ($($result.ExitCode)). See installer/backup files in $stage" }
    'Update installed successfully' | Set-Content -LiteralPath $log
} catch {
    $_.Exception.Message | Set-Content -LiteralPath $log
    Add-Type -AssemblyName PresentationFramework
    [System.Windows.MessageBox]::Show("The plugin update did not finish. Your previous files were backed up if installation began.`nDetails: $log", 'Recording Folder Dock update') | Out-Null
} finally {
    if ($Reopen -eq '1' -and !(Get-Process obs64 -ErrorAction SilentlyContinue)) {
        $restartArguments = @()
        if ($Portable -eq '1') { $restartArguments += '--portable' }
        if ($restartArguments.Count) { Start-Process -FilePath $ObsExe -ArgumentList $restartArguments -WorkingDirectory (Split-Path $ObsExe -Parent) -WindowStyle Normal }
        else { Start-Process -FilePath $ObsExe -WorkingDirectory (Split-Path $ObsExe -Parent) -WindowStyle Normal }
    }
}
