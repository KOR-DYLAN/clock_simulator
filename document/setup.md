# 환경 구성

## Linux (Debian, Ubuntu)

```sh
sudo apt install git build-essential cmake
```

필요할 때만 추가한다.

| 하려는 일 | 설치 |
|---|---|
| Windows x64 DLL | `sudo apt install gcc-mingw-w64-x86-64` |
| Linux x64 라이브러리 (ARM64 PC에서) | `sudo apt install gcc-x86-64-linux-gnu` |
| Linux ARM64 라이브러리 (x64 PC에서) | `sudo apt install gcc-aarch64-linux-gnu` |
| `make misra` | `sudo apt install cppcheck clang python3-yaml` |

## Windows

셋 중 하나를 고른다. 라이브러리만 만들면 **A**, 테스트까지 하려면 **B**가 간단하다.

**A. LLVM + Windows SDK** (`-Toolchain clang-sdk`): DLL만

```powershell
winget install LLVM.LLVM Kitware.CMake Ninja-build.Ninja Microsoft.WindowsSDK.10.0.26100
```

**B. MSYS2** (`-Toolchain mingw`): DLL, 도구, 테스트

```powershell
winget install MSYS2.MSYS2
```

PC에 맞는 MSYS2 셸을 열고 설치한다. 이 셸에서는 Linux와 같은 `make` 명령을 쓴다.

```sh
pacman -S make mingw-w64-ucrt-x86_64-{gcc,cmake,ninja}        # x64: UCRT64 셸
pacman -S make mingw-w64-clang-aarch64-{clang,cmake,ninja}    # ARM64: CLANGARM64 셸
```

MSYS2가 `C:\msys64`에 없으면 환경 변수 `MSYS2_ROOT`로 알려 준다. llvm-mingw(`winget install MartinStorsjo.LLVM-MinGW.UCRT`)가 `PATH`에 있으면 그것을 먼저 쓴다.

**C. Visual Studio** (`-Toolchain msvc`, LLVM도 있으면 기본값 `clang`): DLL, 도구

Visual Studio나 Build Tools에서 **C++를 사용한 데스크톱 개발** 워크로드를 고르고, ARM64용은 **MSVC ARM64 빌드 도구**도 추가한다. CMake와 Ninja가 필요하다.

```powershell
winget install Kitware.CMake Ninja-build.Ninja LLVM.LLVM
```

설치한 뒤에는 터미널을 새로 연다.

---

다음: [빌드](build.md)
