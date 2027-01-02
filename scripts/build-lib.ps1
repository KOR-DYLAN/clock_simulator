# SPDX-License-Identifier: BSD-3-Clause
#
# Build the DLLs of clk_sim/ on Windows, with LLVM (clang), MSVC (cl) or MinGW-w64.
#
# Needs CMake, Ninja, Visual Studio or its Build Tools (C++ tools and Windows SDK) and, for clang,
# LLVM. They need not be in PATH; see windows-env.ps1. Two toolchains need no Visual Studio:
#   clang-sdk   LLVM and the Windows SDK; builds the DLLs but no programs, for x64 and arm64
#   mingw       GCC or clang of MSYS2 or llvm-mingw, and no Windows SDK either
#
# Usage:
#   .\scripts\build-lib.ps1                     # clang, for the architecture of this PC
#   .\scripts\build-lib.ps1 -Toolchain msvc     # cl.exe
#   .\scripts\build-lib.ps1 -Toolchain clang-sdk    # clang without Visual Studio
#   .\scripts\build-lib.ps1 -Toolchain mingw    # MinGW-w64
#   .\scripts\build-lib.ps1 -Arch x64           # x64, arm64 or x86
#   .\scripts\build-lib.ps1 -Targets @("<CHIP>")      # default: every chip in drivers\ckc
#   .\scripts\build-lib.ps1 -BuildType Debug
#   .\scripts\build-lib.ps1 -Apps               # also ckc-clkcfg, ckc-summary and sample, into dist\bin\<target>
#   .\scripts\build-lib.ps1 -Clean
#
# build\lib\dist holds the result of the last run only.

[CmdletBinding()]
param(
    [ValidateSet("clang", "msvc", "clang-sdk", "mingw")]
    [string]$Toolchain = "clang",
    [ValidateSet("", "x64", "arm64", "x86")]
    [string]$Arch = "",
    [string[]]$Targets = @(),
    [string]$BuildType = "MinSizeRel",
    [string]$Generator = "Ninja",
    [string]$CCompiler = "",        # path of another clang.exe, cl.exe or gcc.exe
    [string[]]$CMakeFlags = @(),
    [switch]$Apps,
    [switch]$Clean
)

$ErrorActionPreference = "Stop"

$RootDir = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$Build   = Join-Path $RootDir "build\lib"
$Dist    = Join-Path $Build "dist"

. (Join-Path $PSScriptRoot "windows-env.ps1")

if ($Targets.Count -eq 0) {
    $Targets = @(Get-ChildItem -Directory (Join-Path $RootDir "drivers\ckc") |
        Where-Object { Test-Path (Join-Path $_.FullName "include\ckc_node.h") } |
        ForEach-Object { $_.Name.ToUpperInvariant() })
}

if ($Clean) {
    if (Test-Path $Build) {
        Remove-Item -Recurse -Force $Build
    }
    exit 0
}

# A Visual Studio generator would ignore CMAKE_C_COMPILER and the environment set here.
if ($Generator -like "Visual Studio*") {
    throw "Use a Ninja generator: -Toolchain has no effect on $Generator"
}
if (-not $Arch) { $Arch = Get-HostArch }
if ($Toolchain -eq "clang-sdk") {
    if ($Apps) { throw "-Apps needs a C runtime: use -Toolchain mingw, clang or msvc" }
    if ($Arch -eq "x86") { throw "-Toolchain clang-sdk builds for x64 and arm64 only" }
}

function Invoke-Build {
    if ($Toolchain -eq "clang-sdk") {
        $sdk = Get-WindowsSdk $Arch
        Write-Host "Windows SDK: $($sdk.Dir) $($sdk.Version)"
        # In a developer prompt the linker would also look here.
        $env:LIB = $null
    } elseif ($Toolchain -eq "mingw") {
        $mingw = Find-MinGw $Arch
        # The compiler of MSYS2 loads DLLs from there.
        $env:PATH = "$($mingw.Bin);$env:PATH"
    } else {
        Import-VcEnvironment $Arch
    }

    $cmake = Find-CMake
    if (-not $cmake) { throw "cmake not found" }

    $toolArgs = @("-G", $Generator)
    if ($Generator -like "Ninja*") {
        $ninja = Find-Ninja
        if (-not $ninja) { throw "ninja not found" }
        $toolArgs += "-DCMAKE_MAKE_PROGRAM=$ninja"
    }

    $cc = $CCompiler
    if ($Toolchain -eq "mingw") {
        if (-not $cc) { $cc = $mingw.CC }
        if ($mingw.RC) { $toolArgs += "-DCMAKE_RC_COMPILER=$($mingw.RC.Replace('\', '/'))" }
    } elseif ($Toolchain -ne "msvc") {
        if (-not $cc) { $cc = Find-Clang }
        if (-not $cc) { throw "clang not found; install LLVM (winget install LLVM.LLVM)" }
        $triple = @{ x64 = "x86_64"; arm64 = "aarch64"; x86 = "i686" }[$Arch] + "-pc-windows-msvc"
        if ($Toolchain -eq "clang-sdk") {
            $toolArgs += @(
                "-DCMAKE_TOOLCHAIN_FILE=$RootDir\cmake\windows-sdk.cmake",
                "-DWINSDK_DIR=$($sdk.Dir)",
                "-DWINSDK_VERSION=$($sdk.Version)",
                "-DWINSDK_ARCH=$Arch"
            )
        } else {
            $toolArgs += "-DCMAKE_C_COMPILER_TARGET=$triple"
        }
    } elseif (-not $cc) {
        $cc = (Get-Command cl.exe -CommandType Application | Select-Object -First 1).Source
    }
    $toolArgs += "-DCMAKE_C_COMPILER=$cc"
    Write-Host "Compiler: $cc ($Toolchain, $Arch)"

    if (Test-Path $Dist) {
        Remove-Item -Recurse -Force $Dist
    }
    New-Item -ItemType Directory -Force -Path (Join-Path $Dist "include") | Out-Null
    New-Item -ItemType Directory -Force -Path (Join-Path $Dist "lib") | Out-Null
    Copy-Item (Join-Path $RootDir "clk_sim\include\clk_sim.h") (Join-Path $Dist "include\")

    foreach ($t in $Targets) {
        $l = $t.ToLowerInvariant()
        # CMake cannot change the compiler of a build directory.
        $tBuild = Join-Path $Build "$Toolchain-$Arch\$t"

        $cfgArgs = $toolArgs + $CMakeFlags + @(
            "-DCLOCK_TARGET=$t",
            "-DCLOCK_SHARED_LIB=ON",
            "-DCMAKE_BUILD_TYPE=$BuildType",
            "-S", $RootDir,
            "-B", $tBuild
        )
        & $cmake @cfgArgs
        if ($LASTEXITCODE -ne 0) { throw "cmake failed to configure $t" }

        $buildTarget = if ($Apps) { "all" } else { "clk_sim_$l" }
        & $cmake --build $tBuild --target $buildTarget --config $BuildType --parallel
        if ($LASTEXITCODE -ne 0) { throw "Build of $t failed" }

        if ($Apps) {
            $bin = Join-Path $Dist "bin\$t"
            New-Item -ItemType Directory -Force -Path $bin | Out-Null
            foreach ($app in @("ckc-clkcfg", "ckc-summary", "sample")) {
                $exe = @("$app.exe", "$BuildType\$app.exe") |
                    ForEach-Object { Join-Path $tBuild "tools\$app\$_" } |
                    Where-Object { Test-Path $_ } | Select-Object -First 1
                if (-not $exe) { throw "$app.exe not found for target $t" }
                Copy-Item $exe $bin
            }
        }

        # Ninja Multi-Config adds a directory for the build type.
        $files = @("clk_sim_$l.dll")
        if ($Toolchain -ne "mingw") { $files += "clk_sim_$l.lib" }
        foreach ($file in $files) {
            $built = @($file, "$BuildType\$file") |
                ForEach-Object { Join-Path $tBuild "lib\$_" } |
                Where-Object { Test-Path $_ } | Select-Object -First 1
            if (-not $built) { throw "$file not found under $tBuild\lib" }
            Copy-Item $built (Join-Path $Dist "lib\")
        }
    }
}

# The script runs in the PowerShell of the user: put the environment back afterwards.
$savedEnv = [Environment]::GetEnvironmentVariables()
try {
    Invoke-Build
} finally {
    foreach ($name in @([Environment]::GetEnvironmentVariables().Keys)) {
        if (-not $savedEnv.Contains($name)) { [Environment]::SetEnvironmentVariable($name, $null) }
    }
    # Only what changed: writing an empty value would delete the variable.
    $newEnv = [Environment]::GetEnvironmentVariables()
    foreach ($name in @($savedEnv.Keys)) {
        if ($newEnv[$name] -cne $savedEnv[$name]) {
            [Environment]::SetEnvironmentVariable($name, $savedEnv[$name])
        }
    }
}

Get-ChildItem (Join-Path $Dist "include"), (Join-Path $Dist "lib")
