<#
.SYNOPSIS
    nBundle-Audio — Windows Full Suite Build & Install Script (all 34 plugins: VST3 + optional CLAP).
.DESCRIPTION
    Configures and builds every nBundle-Audio plugin in Release (or Debug) mode using CMake + Visual Studio
    (or Ninja/MSVC), reuses a single local JUCE checkout across all plugins, and installs built .vst3
    (and optional .clap) bundles into the standard Windows plugin folders.
.EXAMPLE
    .\scripts\build_install_windows.ps1
    .\scripts\build_install_windows.ps1 -Only nEQ,nComp,nMBComp
    .\scripts\build_install_windows.ps1 -SystemWide -Jobs 8
    .\scripts\build_install_windows.ps1 -NoInstall -JuceDir C:\dev\JUCE
#>

[CmdletBinding()]
param(
    [switch]$SystemWide,
    [switch]$NoInstall,
    [ValidateSet("Release", "Debug")]
    [string]$BuildType = "Release",
    [int]$Jobs = [Environment]::ProcessorCount,
    [string]$JuceDir = $env:JUCE_SRC_DIR,
    [string[]]$Only = @()
)

$ErrorActionPreference = "Stop"

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$RootDir   = (Resolve-Path (Join-Path $ScriptDir "..")).Path

# Auto-discover cached JUCE checkout
if ([string]::IsNullOrWhiteSpace($JuceDir)) {
    $Candidates = @(
        (Join-Path $RootDir "nPhase\build-win\_deps\juce-src"),
        (Join-Path $RootDir "nPhase\build\_deps\juce-src"),
        (Join-Path $RootDir "nSynth\JUCE\build\_deps\juce-src"),
        (Join-Path $RootDir ".juce-cache")
    )
    foreach ($c in $Candidates) {
        if (Test-Path (Join-Path $c "CMakeLists.txt")) {
            $JuceDir = $c
            break
        }
    }
}

# Standard Windows VST3 / CLAP installation directories
if ($SystemWide) {
    $Vst3Dst = Join-Path $env:CommonProgramFiles "VST3"
    $ClapDst = Join-Path $env:CommonProgramFiles "CLAP"
} else {
    $Vst3Dst = Join-Path $env:LOCALAPPDATA "Programs\Common\VST3"
    $ClapDst = Join-Path $env:LOCALAPPDATA "Programs\Common\CLAP"
}

# Discover all plugins
$Plugins = @()
Get-ChildItem -Path $RootDir -Directory -Filter "n*" | Sort-Object Name | ForEach-Object {
    $name = $_.Name
    $hasRoot = Test-Path (Join-Path $_.FullName "CMakeLists.txt")
    $hasJuce = Test-Path (Join-Path $_.FullName "JUCE\CMakeLists.txt")
    if ($hasRoot -or $hasJuce) {
        if ($Only.Count -eq 0 -or ($Only -contains $name)) {
            $Plugins += $name
        }
    }
}

if ($Plugins.Count -eq 0) {
    Write-Error "No matching plugins found in $RootDir."
    exit 1
}

Write-Host "============================================================" -ForegroundColor Cyan
Write-Host " nBundle-Audio Windows Build & Install" -ForegroundColor Cyan
Write-Host " Plugins:      $($Plugins.Count)"
Write-Host " Build type:   $BuildType (jobs: $Jobs)"
Write-Host " JUCE cache:   $(if ($JuceDir) { $JuceDir } else { '<will fetch once>' })"
if (-not $NoInstall) {
    Write-Host " Install VST3: $Vst3Dst"
    Write-Host " Install CLAP: $ClapDst (if built)"
}
Write-Host "============================================================" -ForegroundColor Cyan

if (-not $NoInstall) {
    New-Item -ItemType Directory -Force -Path $Vst3Dst | Out-Null
}

function Copy-PluginBundle {
    param([string]$SourcePath, [string]$DestDir)
    New-Item -ItemType Directory -Force -Path $DestDir | Out-Null
    $baseName = Split-Path -Leaf $SourcePath
    $target   = Join-Path $DestDir $baseName
    if (Test-Path $target) {
        Remove-Item -Recurse -Force $target
    }
    Copy-Item -Recurse -Force $SourcePath $target
}

$BuiltCount = 0
$Failed = @()

foreach ($name in $Plugins) {
    $rootCm = Join-Path $RootDir "$name\CMakeLists.txt"
    $srcDir = if (Test-Path $rootCm) { Join-Path $RootDir $name } else { Join-Path $RootDir "$name\JUCE" }
    $buildDir = Join-Path $srcDir "build-win"

    Write-Host ""
    Write-Host ">>> [$name] Configuring & building..." -ForegroundColor Yellow

    $cmakeArgs = @("-S", $srcDir, "-B", $buildDir)
    if ($JuceDir -and (Test-Path (Join-Path $JuceDir "CMakeLists.txt"))) {
        $cmakeArgs += "-DFETCHCONTENT_SOURCE_DIR_JUCE=$JuceDir"
    }

    & cmake @cmakeArgs
    if ($LASTEXITCODE -ne 0) {
        Write-Warning "!!! [$name] CMake configure FAILED"
        $Failed += $name
        continue
    }

    if ([string]::IsNullOrWhiteSpace($JuceDir)) {
        $fetched = Join-Path $buildDir "_deps\juce-src"
        if (Test-Path (Join-Path $fetched "CMakeLists.txt")) {
            $JuceDir = $fetched
        }
    }

    & cmake --build $buildDir --config $BuildType --parallel $Jobs
    if ($LASTEXITCODE -ne 0) {
        Write-Warning "!!! [$name] Build FAILED"
        $Failed += $name
        continue
    }

    if (-not $NoInstall) {
        $vst3Bundles = Get-ChildItem -Path $buildDir -Recurse -Filter "*.vst3" -ErrorAction SilentlyContinue |
            Where-Object { $_.FullName -match "_artefacts[\\/]$BuildType[\\/]VST3[\\/][^\\/]+\.vst3$" }
        foreach ($b in $vst3Bundles) {
            Copy-PluginBundle -SourcePath $b.FullName -DestDir $Vst3Dst
            Write-Host "    Installed VST3: $($b.Name)" -ForegroundColor Green
        }

        $clapBundles = Get-ChildItem -Path $buildDir -Recurse -Filter "*.clap" -ErrorAction SilentlyContinue |
            Where-Object { $_.FullName -match "_artefacts[\\/]$BuildType[\\/]CLAP[\\/][^\\/]+\.clap$" }
        foreach ($c in $clapBundles) {
            Copy-PluginBundle -SourcePath $c.FullName -DestDir $ClapDst
            Write-Host "    Installed CLAP: $($c.Name)" -ForegroundColor Green
        }
    }

    $BuiltCount++
}

Write-Host ""
Write-Host "============================================================" -ForegroundColor Cyan
Write-Host " Windows Summary: $BuiltCount/$($Plugins.Count) built"
if ($Failed.Count -gt 0) {
    Write-Host " Failures: $($Failed -join ', ')" -ForegroundColor Red
    exit 1
}
Write-Host " All plugins succeeded!" -ForegroundColor Green
Write-Host "============================================================" -ForegroundColor Cyan
