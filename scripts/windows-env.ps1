# SPDX-License-Identifier: BSD-3-Clause
#
# Find the build tools on Windows. Dot-sourced by build-lib.ps1; defines functions only.
#
# Nothing has to be in PATH: Visual Studio is found with vswhere, LLVM, CMake and Ninja in PATH, in
# their usual directories, in Visual Studio or in MSYS2. MSYS2 is found in its usual directories or
# with the environment variable MSYS2_ROOT.

# Architecture of the machine, also from an emulated PowerShell: x64, arm64 or x86
function Get-HostArch {
    $key = "HKLM:\SYSTEM\CurrentControlSet\Control\Session Manager\Environment"
    switch ((Get-ItemProperty $key).PROCESSOR_ARCHITECTURE) {
        "AMD64" { "x64" }
        "ARM64" { "arm64" }
        default { "x86" }
    }
}

# First of: the program in PATH, then the paths given (wildcards allowed). $null if there is none.
function Find-Program([string]$Name, [string[]]$Paths) {
    $cmd = Get-Command $Name -CommandType Application -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if ($cmd) { return $cmd.Source }
    foreach ($path in $Paths) {
        $file = Get-Item $path -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($file) { return $file.FullName }
    }
    return $null
}

# Installation paths of Visual Studio and the Build Tools, the newest first
function Get-VsInstallPath {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        & $vswhere -products * -sort -utf8 -property installationPath
    }
}

# Argument of vcvarsall.bat for an installation that can build for $Arch, or $null.
# An installation may lack the libraries of an architecture, and clang takes any installation: that
# is why the environment is set for clang, too.
function Get-VcVarsArg([string]$VsPath, [string]$HostArch, [string]$Arch) {
    $versionFile = Join-Path $VsPath "VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt"
    if (-not (Test-Path $versionFile)) { return $null }
    $version = (Get-Content $versionFile -TotalCount 1).Trim()
    $tools = Join-Path $VsPath "VC\Tools\MSVC\$version"
    if (-not (Test-Path "$tools\lib\$Arch\msvcrt.lib")) { return $null }

    # ARM64 runs the x64 tools as well.
    $hosts = @($HostArch)
    if ($HostArch -eq "arm64") { $hosts += "x64" }
    $names = @{ x64 = "amd64"; arm64 = "arm64"; x86 = "x86" }
    foreach ($h in $hosts) {
        if (Test-Path "$tools\bin\Host$h\$Arch\cl.exe") {
            if ($h -eq $Arch) { return $names[$h] }
            return "$($names[$h])_$($names[$Arch])"
        }
    }
    return $null
}

# Set the environment of a "Developer Command Prompt" for $Arch in this process.
function Import-VcEnvironment([string]$Arch) {
    # Already in such a prompt: keep the user's choice of the tools and the SDK.
    if ($env:VSCMD_ARG_TGT_ARCH -eq $Arch -and $env:VCToolsInstallDir -and
        (Test-Path (Join-Path $env:VCToolsInstallDir "lib\$Arch\msvcrt.lib"))) {
        Write-Host "Visual C++: $env:VCToolsInstallDir (current environment)"
        return
    }

    $hostArch = Get-HostArch
    # vcvarsall.bat looks for vswhere.exe in PATH.
    $env:PATH += ";${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer"
    foreach ($vs in @(Get-VsInstallPath)) {
        $vcArg = Get-VcVarsArg $vs $hostArch $Arch
        if (-not $vcArg) { continue }

        $bat = Join-Path $vs "VC\Auxiliary\Build\vcvarsall.bat"
        $lines = & $env:ComSpec /s /c "`"$bat`" $vcArg >nul && set"
        if ($LASTEXITCODE -ne 0) { throw "$bat $vcArg failed" }
        foreach ($line in $lines) {
            # An empty value would delete the variable.
            if ($line -match '^([^=]+)=(.+)$') {
                [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2])
            }
        }
        if (-not $env:WindowsSdkDir) { throw "Windows SDK not found; add it with the Visual Studio Installer" }
        Write-Host "Visual C++: $env:VCToolsInstallDir"
        Write-Host "Windows SDK: $env:WindowsSdkDir$env:WindowsSDKLibVersion"
        return
    }
    throw ("No Visual Studio or Build Tools with the C++ tools for $Arch. Add 'MSVC C++ $Arch build tools' " +
        "and a Windows SDK with the Visual Studio Installer, or build without Visual Studio: " +
        "-Toolchain clang-sdk or mingw.")
}

# The newest Windows SDK with the libraries of $Arch: its directory and version. Needs no Visual Studio.
function Get-WindowsSdk([string]$Arch) {
    foreach ($key in @("HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows Kits\Installed Roots",
                       "HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots")) {
        $root = (Get-ItemProperty $key -ErrorAction SilentlyContinue).KitsRoot10
        if (-not $root) { continue }
        $version = Get-ChildItem -Directory (Join-Path $root "Lib") -ErrorAction SilentlyContinue |
            Where-Object {
                $_.Name -match '^\d+(\.\d+){3}$' -and
                (Test-Path "$($_.FullName)\ucrt\$Arch\ucrt.lib") -and
                (Test-Path "$($_.FullName)\um\$Arch\kernel32.lib") -and
                (Test-Path "$root\Include\$($_.Name)\ucrt\stdio.h") -and
                (Test-Path "$root\Include\$($_.Name)\um\windows.h")
            } | Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
        if ($version) {
            return @{ Dir = $root.TrimEnd("\").Replace("\", "/"); Version = $version.Name }
        }
    }
    throw "No Windows SDK for $Arch found; install it (desktop C++ headers and libraries)"
}

# Path of a program in one of the Visual Studio installations, as patterns for Find-Program
function Get-VsProgramPath([string]$RelativePath) {
    Get-VsInstallPath | ForEach-Object { Join-Path $_ $RelativePath }
}

# Programs of an MSYS2 environment, as patterns for Find-Program
function Get-Msys2ProgramPath([string[]]$Environments, [string]$Name) {
    foreach ($root in @($env:MSYS2_ROOT, "$env:SystemDrive\msys64", "$env:SystemDrive\tools\msys64")) {
        if (-not $root) { continue }
        foreach ($environment in $Environments) { "$root\$environment\bin\$Name" }
    }
}

# MinGW-w64 with GCC or clang, of MSYS2 or llvm-mingw: the paths of the C and the resource compiler
function Find-MinGw([string]$Arch) {
    $cpu = @{ x64 = "x86_64"; arm64 = "aarch64"; x86 = "i686" }[$Arch]
    $environments = @{ x64 = @("ucrt64", "clang64", "mingw64"); arm64 = @("clangarm64"); x86 = @("mingw32") }[$Arch]
    foreach ($name in @("gcc", "clang")) {
        $cc = Find-Program "$cpu-w64-mingw32-$name.exe" @(Get-Msys2ProgramPath $environments "$cpu-w64-mingw32-$name.exe")
        if (-not $cc) { continue }
        $bin = Split-Path $cc
        $rc = Find-Program "$bin\$cpu-w64-mingw32-windres.exe" @("$bin\windres.exe")
        return @{ CC = $cc; RC = $rc; Bin = $bin }
    }
    $package = @{ x64 = "ucrt-x86_64-gcc"; arm64 = "clang-aarch64-clang"; x86 = "i686-gcc" }[$Arch]
    throw ("No MinGW-w64 for $Arch found. In MSYS2: pacman -S mingw-w64-$package " +
        "(set MSYS2_ROOT if it is not in C:\msys64), or winget install MartinStorsjo.LLVM-MinGW.UCRT")
}

function Find-CMake {
    Find-Program "cmake.exe" (@("$env:ProgramFiles\CMake\bin\cmake.exe") +
        @(Get-VsProgramPath "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe") +
        @(Get-Msys2ProgramPath @("clangarm64", "ucrt64", "clang64", "mingw64") "cmake.exe"))
}

function Find-Ninja {
    Find-Program "ninja.exe" (
        @(Get-VsProgramPath "Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe") +
        @(Get-Msys2ProgramPath @("clangarm64", "ucrt64", "clang64", "mingw64") "ninja.exe"))
}

function Find-Clang {
    Find-Program "clang.exe" (@("$env:ProgramFiles\LLVM\bin\clang.exe") +
        @(Get-VsProgramPath "VC\Tools\Llvm\$(Get-HostArch)\bin\clang.exe") +
        @(Get-VsProgramPath "VC\Tools\Llvm\bin\clang.exe"))
}
