# Build, stage, zip and install ACNA PLAITBOX for Windows x64.
# Usage: powershell -ExecutionPolicy Bypass -File scripts\package.ps1
#        powershell -ExecutionPolicy Bypass -File scripts\package.ps1 -SkipBuild

param(
    [switch]$SkipBuild,
    [switch]$SkipTests
)

$ErrorActionPreference = 'Stop'
$root      = Split-Path -Parent $PSScriptRoot
$build     = Join-Path $root 'build'
$dist      = Join-Path $root 'dist'
$stage     = Join-Path $build 'package_release'
$version   = '0.6.0'
$product   = 'ACNA PLAITBOX'
$vst3Name  = 'ACNA PLAITBOX.vst3'

function Step($text) { Write-Host "`n== $text ==" -ForegroundColor Cyan }

if (-not $SkipBuild) {
    Step 'Configure'
    cmake -S $root -B $build -G "Visual Studio 17 2022" -A x64
    if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed' }

    Step 'Build Release'
    cmake --build $build --config Release --parallel 8
    if ($LASTEXITCODE -ne 0) { throw 'Build failed' }

    if (-not $SkipTests) {
        Step 'Tests'
        ctest --test-dir $build -C Release --output-on-failure
        if ($LASTEXITCODE -ne 0) { throw 'Tests failed' }
    }
}

$release    = Join-Path $build 'AcnaPlaitbox_artefacts\Release'
$standalone = Join-Path $release "Standalone\$product.exe"
$vst3       = Join-Path $release "VST3\$vst3Name"
if (-not (Test-Path $standalone)) { throw "Standalone not found: $standalone" }
if (-not (Test-Path $vst3))       { throw "VST3 bundle not found: $vst3" }

Step 'Stage package'
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force -Path $stage, (Join-Path $stage 'Documentation'), (Join-Path $stage 'VST3') | Out-Null
Copy-Item $standalone (Join-Path $stage "$product.exe")
Copy-Item -Recurse $vst3 (Join-Path $stage "VST3\$vst3Name")
Copy-Item (Join-Path $root 'README.md') (Join-Path $stage 'Documentation\README.md')
Copy-Item (Join-Path $root 'THIRD_PARTY_NOTICES.md') (Join-Path $stage 'Documentation\THIRD_PARTY_NOTICES.md')
Get-ChildItem (Join-Path $root 'docs') -File |
    Where-Object { $_.Extension -in '.md', '.docx' } |
    Copy-Item -Destination (Join-Path $stage 'Documentation')

$install = @"
$product $version - Windows x64
================================

Standalone
  Run "ACNA PLAITBOX.exe" from this folder. No installation is required.

VST3 plug-in
  Copy the "VST3\$vst3Name" folder to:
    C:\Program Files\Common Files\VST3\
  Then rescan plug-ins in your DAW.

Recommended
  Use the installer (ACNA_PLAITBOX_${version}_Setup.exe). It writes the VST3
  to the shared VST3 folder, creates shortcuts and registers an uninstaller.

Documentation
  See the Documentation folder for the user manual, README and third-party
  notices (Plaits DSP / stmlib, MIT).

(c) 2026 ACNA Audio. The installer is unsigned; Windows SmartScreen may warn.
"@
$install | Set-Content -LiteralPath (Join-Path $stage 'INSTALL.txt') -Encoding UTF8

Step 'Portable ZIP'
New-Item -ItemType Directory -Force -Path $dist | Out-Null
$zip = Join-Path $dist "ACNA_PLAITBOX_${version}_Windows_x64.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip -CompressionLevel Optimal
Write-Host "  $zip"

Step 'Installer'
cmake --build $build --config Release --target acna_installer_stage
if ($LASTEXITCODE -ne 0) { throw 'Installer staging failed' }
cpack --config (Join-Path $build 'CPackConfig.cmake') -C Release -G NSIS
if ($LASTEXITCODE -ne 0) { throw 'CPack/NSIS failed' }
$builtInstaller = Join-Path $build "ACNA-PLAITBOX-${version}-win64.exe"
if (-not (Test-Path $builtInstaller)) { throw "Installer not found: $builtInstaller" }
Copy-Item $builtInstaller (Join-Path $dist "ACNA_PLAITBOX_${version}_Setup.exe") -Force

Step 'Checksums'
Get-ChildItem $dist -File | Where-Object { $_.Extension -in '.exe', '.zip' } |
    ForEach-Object { "{0}  {1}" -f (Get-FileHash $_.FullName -Algorithm SHA256).Hash.ToLower(), $_.Name } |
    Set-Content -LiteralPath (Join-Path $dist 'SHA256SUMS.txt') -Encoding ASCII

Step 'Done'
Get-ChildItem $dist -File | Select-Object Name, @{n = 'MB'; e = { [math]::Round($_.Length / 1MB, 2) } } |
    Format-Table -AutoSize
