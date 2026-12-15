#requires -Version 5
<#
.SYNOPSIS
    Builds the Windows 11 x64 client and produces the portable zip and, when
    Inno Setup 6 is available, the installer exe in dist/.

.DESCRIPTION
    Requires Qt 6.8+ built for MSVC 2022 x64 (LYRIC_QT_DIR), vcpkg with
    opencc/zlib/openssl installed for the x64-windows-static-md triplet
    (LYRIC_VCPKG_ROOT), and Visual Studio 2022 Build Tools with the Windows 11 SDK.
    Release builds use the static-md triplet so the packages need no third-party DLLs.
    The installer is compiled with ISCC.exe found via -InnoSetup, PATH or the
    standard Inno Setup 6 install locations. Use -RequireInstaller to fail when
    ISCC.exe is missing (used by the release workflow).

.EXAMPLE
    $env:LYRIC_QT_DIR = 'D:\Qt\6.8.3\msvc2022_64'
    $env:LYRIC_VCPKG_ROOT = 'D:\vcpkg'
    ./scripts/build-windows-package.ps1
#>
[CmdletBinding()]
param(
    [string]$Configuration = 'Release',
    [string]$QtDir = $env:LYRIC_QT_DIR,
    [string]$VcpkgRoot = $env:LYRIC_VCPKG_ROOT,
    [string]$BuildDir = '',
    [string]$InnoSetup = '',
    [switch]$SkipBuild,
    [switch]$NoZip,
    [switch]$RequireInstaller
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (-not $BuildDir) {
    $BuildDir = Join-Path $root "build-windows-$($Configuration.ToLowerInvariant())"
}
$triplet = 'x64-windows-static-md'

if (-not $QtDir) { throw 'Set LYRIC_QT_DIR or pass -QtDir to the Qt 6.8+ MSVC 2022 x64 installation.' }
if (-not (Test-Path (Join-Path $QtDir 'bin/windeployqt.exe'))) {
    throw "windeployqt.exe not found under $QtDir\bin."
}
if (-not $VcpkgRoot) {
    if (Test-Path 'D:\vcpkg\vcpkg.exe') { $VcpkgRoot = 'D:\vcpkg' }
    else { throw 'Set LYRIC_VCPKG_ROOT or pass -VcpkgRoot to the vcpkg checkout.' }
}
$toolchain = Join-Path $VcpkgRoot 'scripts/buildsystems/vcpkg.cmake'
if (-not (Test-Path $toolchain)) { throw "vcpkg toolchain not found: $toolchain" }

$cmakeSource = Get-Content (Join-Path $root 'CMakeLists.txt') -Raw
if ($cmakeSource -notmatch 'project\(LyricLinux VERSION ([0-9.]+)') {
    throw 'Could not read the project version from CMakeLists.txt.'
}
$version = $Matches[1]

if (-not $SkipBuild) {
    & cmake -S $root -B $BuildDir -G 'Visual Studio 17 2022' -A x64 `
        "-DCMAKE_PREFIX_PATH=$QtDir" `
        "-DCMAKE_TOOLCHAIN_FILE=$toolchain" `
        "-DVCPKG_TARGET_TRIPLET=$triplet" `
        '-DBUILD_TESTING=OFF' `
        '-DLYRIC_WITH_OPENCC=ON'
    if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }
    & cmake --build $BuildDir --config $Configuration --parallel
    if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
}

$exe = Join-Path $BuildDir "$Configuration/lyric-windows.exe"
if (-not (Test-Path $exe)) { throw "Built executable not found: $exe" }

$dist = Join-Path $root 'dist'
$stage = Join-Path $dist "lyric-windows-$version-win64"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Force -Path $stage | Out-Null
Copy-Item $exe (Join-Path $stage 'lyric-windows.exe')
foreach ($doc in @('README.md', 'README.zh-CN.md', 'LICENSE', 'THIRD_PARTY.md')) {
    Copy-Item (Join-Path $root $doc) $stage
}
Copy-Item (Join-Path $root 'src/providers/NOTICE.md') $stage
Copy-Item (Join-Path $root 'src/providers/LYRICIFY-LICENSE.txt') $stage

# OpenCC conversion data must sit next to the executable for packaged installs.
$openccData = Join-Path $VcpkgRoot "installed/$triplet/share/opencc"
if (Test-Path $openccData) {
    Copy-Item $openccData (Join-Path $stage 'opencc') -Recurse
} else {
    Write-Warning "OpenCC data not found at $openccData; Traditional/Simplified conversion will fall back to original text."
}

$licenses = Join-Path $stage 'licenses'
New-Item -ItemType Directory -Force -Path $licenses | Out-Null
Get-ChildItem (Join-Path $root 'licenses') -Filter '*.txt' | Copy-Item -Destination $licenses

$deployArgs = @('--qmldir', (Join-Path $root 'qml'), '--compiler-runtime')
if ($Configuration -eq 'Debug') { $deployArgs += '--debug' } else { $deployArgs += '--release' }
& (Join-Path $QtDir 'bin/windeployqt.exe') @deployArgs (Join-Path $stage 'lyric-windows.exe')
if ($LASTEXITCODE -ne 0) { throw 'windeployqt failed.' }

if (-not $NoZip) {
    $zip = Join-Path $dist "lyric-windows-$version-win64.zip"
    if (Test-Path $zip) { Remove-Item $zip -Force }
    Compress-Archive -Path $stage -DestinationPath $zip -CompressionLevel Optimal
    Write-Host "Package: $zip"
}

# Installer: compile the Inno Setup 6 script when ISCC.exe is available.
$iscc = $InnoSetup
if (-not $iscc) {
    $candidates = @()
    foreach ($edition in @('7', '6')) {
        $candidates += Join-Path ${env:ProgramFiles(x86)} "Inno Setup $edition\ISCC.exe"
        $candidates += Join-Path $env:ProgramFiles "Inno Setup $edition\ISCC.exe"
        $candidates += Join-Path $env:LOCALAPPDATA "Programs\Inno Setup $edition\ISCC.exe"
    }
    $iscc = $candidates | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
    if (-not $iscc) {
        $command = Get-Command ISCC.exe -ErrorAction SilentlyContinue
        if ($command) { $iscc = $command.Source }
    }
}
if ($iscc -and (Test-Path $iscc)) {
    $iss = Join-Path $root 'packaging/windows/lyric-windows.iss'
    & $iscc "/DAppVersion=$version" "/DStageDir=$stage" $iss
    if ($LASTEXITCODE -ne 0) { throw 'Inno Setup compilation failed.' }
    $installer = Join-Path $dist "lyric-windows-$version-setup.exe"
    if (-not (Test-Path $installer)) { throw "Installer not found: $installer" }
    Write-Host "Installer: $installer"
} elseif ($RequireInstaller) {
    throw 'ISCC.exe (Inno Setup 6) not found; pass -InnoSetup or install Inno Setup 6.'
} else {
    Write-Warning 'ISCC.exe (Inno Setup 6) not found; skipped the installer. Pass -InnoSetup to compile it.'
}
Write-Host "Portable tree: $stage"
