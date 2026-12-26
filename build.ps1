# Configures and builds ChordScope with the CMake that ships inside Visual Studio.
# Usage:  .\build.ps1            (Release build of the VST3, standalone app and tests)
#         .\build.ps1 -Config Debug
#         .\build.ps1 -InstallDir D:\SomeFolder   (also copy the VST3 there)
# Cubase picks the plugin up through a folder link in C:\Program Files\Common Files\VST3
# that points at the Release build output, so a Release build needs no copy step.
# Close Cubase (or remove the plugin from the project) before rebuilding.
param([string]$Config = "Release", [string]$InstallDir = "")

$ErrorActionPreference = "Stop"
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -property installationPath
if (-not $vs) { throw "Visual Studio with the C++ workload was not found." }

$cmakeBin = Join-Path $vs "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin"
$cmake = Join-Path $cmakeBin "cmake.exe"
$ctest = Join-Path $cmakeBin "ctest.exe"

& $cmake -S $PSScriptRoot -B "$PSScriptRoot\build" -G "Visual Studio 17 2022" -A x64
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed." }

& $cmake --build "$PSScriptRoot\build" --config $Config --parallel
if ($LASTEXITCODE -ne 0) { throw "Build failed." }

& $ctest --test-dir "$PSScriptRoot\build" -C $Config --output-on-failure
if ($LASTEXITCODE -ne 0) { throw "Tests failed." }

$vst3 = "$PSScriptRoot\build\ChordScope_artefacts\$Config\VST3\ChordScope.vst3"

if ($InstallDir -and (Test-Path $InstallDir)) {
    # Replace the previous copy. This fails if a host such as Cubase has the plugin loaded.
    $target = Join-Path $InstallDir "ChordScope.vst3"
    if (Test-Path $target) { Remove-Item $target -Recurse -Force }
    Copy-Item $vst3 $target -Recurse
    Write-Host "Installed:  $target"
}

Write-Host ""
Write-Host "VST3:       $vst3"
Write-Host "Standalone: $PSScriptRoot\build\ChordScope_artefacts\$Config\Standalone\ChordScope.exe"
