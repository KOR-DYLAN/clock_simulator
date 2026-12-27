# SPDX-License-Identifier: BSD-3-Clause
#
# Build the DLLs of clk_sim/ on Windows with LLVM (clang) and the Windows SDK.
#
# Needs in PATH: cmake, ninja, clang (not clang-cl). clang finds the Windows SDK and the MSVC
# libraries of an installed Visual Studio (Build Tools) by itself.
#
# Usage:
#   .\scripts\build-lib.ps1
#   .\scripts\build-lib.ps1 -Targets @("<CHIP>")      # default: every chip in drivers\ckc
#   .\scripts\build-lib.ps1 -BuildType Debug
#   .\scripts\build-lib.ps1 -Apps               # also ckc-clkcfg, ckc-summary and sample, into dist\bin\<target>
#   .\scripts\build-lib.ps1 -Clean

[CmdletBinding()]
param(
    [string[]]$Targets = @(),
    [string]$BuildType = "MinSizeRel",
    [string]$Generator = "Ninja",
    [string]$CCompiler = "clang",
    [string[]]$CMakeFlags = @(),
    [switch]$Apps,
    [switch]$Clean
)

$ErrorActionPreference = "Stop"

$RootDir = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$Build   = Join-Path $RootDir "build\lib"
$Dist    = Join-Path $Build "dist"

if ($Targets.Count -eq 0) {
    $Targets = @(Get-ChildItem -Directory (Join-Path $RootDir "drivers\ckc") |
        Where-Object { Test-Path (Join-Path $_.FullName "include") } |
        ForEach-Object { $_.Name.ToUpperInvariant() })
}

if ($Clean) {
    if (Test-Path $Build) {
        Remove-Item -Recurse -Force $Build
    }
    exit 0
}

# A Visual Studio generator would ignore CMAKE_C_COMPILER and use cl.exe.
$tools = @("cmake", $CCompiler)
if ($Generator -like "Ninja*") { $tools += "ninja" }
foreach ($tool in $tools) {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
        throw "$tool not found in PATH"
    }
}

if (Test-Path $Dist) {
    Remove-Item -Recurse -Force $Dist
}
New-Item -ItemType Directory -Force -Path (Join-Path $Dist "include") | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $Dist "lib") | Out-Null
Copy-Item (Join-Path $RootDir "clk_sim\include\clk_sim.h") (Join-Path $Dist "include\")

foreach ($t in $Targets) {
    $l = $t.ToLowerInvariant()
    $tBuild = Join-Path $Build $t

    $cfgArgs = @("-G", $Generator, "-DCMAKE_C_COMPILER=$CCompiler")
    if ($CMakeFlags.Count -gt 0) {
        $cfgArgs += $CMakeFlags
    }
    $cfgArgs += @(
        "-DCLOCK_TARGET=$t",
        "-DCLOCK_SHARED_LIB=ON",
        "-DCMAKE_BUILD_TYPE=$BuildType",
        "-S", $RootDir,
        "-B", $tBuild
    )

    & cmake @cfgArgs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    $buildTarget = if ($Apps) { "all" } else { "clk_sim_$l" }
    & cmake --build $tBuild --target $buildTarget --config $BuildType --parallel
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    if ($Apps) {
        $bin = Join-Path $Dist "bin\$t"
        New-Item -ItemType Directory -Force -Path $bin | Out-Null
        foreach ($app in @("ckc-clkcfg", "ckc-summary", "sample")) {
            Copy-Item (Join-Path $tBuild "tools\$app\$app.exe") $bin
        }
    }

    $libOut = Join-Path $tBuild "lib"
    $dllCandidates = @(
        (Join-Path $libOut "clk_sim_$l.dll"),
        (Join-Path $libOut "libclk_sim_$l.dll"),
        (Join-Path $libOut "$BuildType\clk_sim_$l.dll")
    )
    $dll = $dllCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $dll) {
        throw "Built DLL not found for target $t under $libOut"
    }
    Copy-Item $dll (Join-Path $Dist "lib\")

    $impCandidates = @(
        (Join-Path $libOut "clk_sim_$l.lib"),
        (Join-Path $libOut "libclk_sim_$l.dll.a"),
        (Join-Path $libOut "$BuildType\clk_sim_$l.lib")
    )
    $imp = $impCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
    if ($imp) {
        Copy-Item $imp (Join-Path $Dist "lib\")
    }
}

Get-ChildItem (Join-Path $Dist "include"), (Join-Path $Dist "lib")
