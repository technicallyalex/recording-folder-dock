param([switch]$Test, [switch]$Screenshots)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path $PSScriptRoot -Parent
$cmake = Get-Command cmake -ErrorAction SilentlyContinue
if ($cmake) {
    $cmake = $cmake.Source
} else {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (!(Test-Path -LiteralPath $vswhere)) { throw 'Install Visual Studio 2022 C++ Build Tools and CMake.' }
    $vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $cmake = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
    if (!(Test-Path -LiteralPath $cmake)) { throw 'Install the C++ CMake tools component in Visual Studio.' }
}
# Some launchers expose both Path and PATH; MSBuild rejects that environment.
$buildSearchPath = $env:Path
Remove-Item Env:PATH -ErrorAction SilentlyContinue
Remove-Item Env:Path -ErrorAction SilentlyContinue
$env:Path = $buildSearchPath
Push-Location $projectRoot
try {
    $spec = Get-Content buildspec.json -Raw | ConvertFrom-Json
    $version = $spec.version
    $buildDir = "build_x64_v$version"
    $package = Join-Path $projectRoot "dist\recording-folder-dock-$version-windows-x64"
    if (Test-Path -LiteralPath "$package.zip") { throw "Package already exists: $package.zip. Bump the version to create a new release." }
    $testing = if ($Test) { 'ON' } else { 'OFF' }
    $capture = if ($Screenshots) { 'ON' } else { 'OFF' }
    & $cmake --preset windows-x64 -B $buildDir "-DBUILD_TESTING=$testing" "-DBUILD_SCREENSHOTS=$capture"
    if ($LASTEXITCODE) { throw 'Configuration failed.' }
    & $cmake --build $buildDir --config RelWithDebInfo
    if ($LASTEXITCODE) { throw 'Build failed.' }
    if ($Test -or $Screenshots) {
        $obsBin = Join-Path $projectRoot ".deps\obs-studio-$($spec.dependencies.'obs-studio'.version)\build_x64\rundir\Release\bin\64bit"
        $qtRoot = Join-Path $projectRoot ".deps\obs-deps-qt6-$($spec.dependencies.qt6.version)-x64"
        $depsBin = Join-Path $projectRoot ".deps\obs-deps-$($spec.dependencies.prebuilt.version)-x64\bin"
        $env:Path = "$obsBin;$qtRoot\bin;$depsBin;$env:Path"
        $previousQtPlugins = $env:QT_PLUGIN_PATH
        $env:QT_PLUGIN_PATH = Join-Path $qtRoot 'plugins'
        try {
            if ($Test) {
                & (Join-Path (Split-Path $cmake) 'ctest.exe') --test-dir $buildDir -C RelWithDebInfo --output-on-failure
                if ($LASTEXITCODE) { throw 'Tests failed.' }
            }
            if ($Screenshots) {
                & "$buildDir\RelWithDebInfo\folder-dock-screenshots.exe" -platform minimal:enable_fonts (Join-Path $projectRoot 'media')
                if ($LASTEXITCODE) { throw 'Screenshot capture failed.' }
            }
        } finally {
            $env:QT_PLUGIN_PATH = $previousQtPlugins
        }
    }
    & $cmake --install $buildDir --config RelWithDebInfo --prefix $package
    if ($LASTEXITCODE) { throw 'Packaging failed.' }
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'install-windows.ps1') -Destination $package
    Copy-Item -LiteralPath (Join-Path $projectRoot 'LICENSE') -Destination $package
    @'
Recording Folder Dock for Windows x64

1. Close OBS and extract this ZIP.
2. Run install-windows.ps1 in an Administrator PowerShell.
   For a custom OBS installation, pass -ObsPath "D:\OBS".
   For portable OBS, pass -Portable -ObsPath "D:\OBS".
3. Start OBS and enable Docks > Recording Folder.

Requires 64-bit OBS 33 or newer. The DLL belongs directly inside
recording-folder-dock, next to data and rfd-filesystem-helper.exe (not bin\64bit).
Keep these files together. The installer backs up
previous files and removes this plugin's legacy copies.

Manual install: copy recording-folder-dock into C:\ProgramData\obs-studio\plugins\.
Portable: copy it into <OBS root>\plugins\ instead. Remove old copies of
this plugin from bin\64bit or obs-plugins\64bit after backing them up.
Use plugin v1.4.0 with OBS 31.1-32.

Help: https://github.com/technicallyalex/recording-folder-dock
'@ | Set-Content -LiteralPath (Join-Path $package 'INSTALL.txt')
    Get-ChildItem -LiteralPath $package -Recurse -Filter *.pdb | Remove-Item
    Compress-Archive -Path "$package\*" -DestinationPath "$package.zip"
    Write-Host "Package ready: $package.zip"
} finally {
    $env:Path = $buildSearchPath
    Pop-Location
}
