# Build

먼저 [환경을 구성](setup.md)한다. 명령은 Repository Root에서 실행한다. `<chip>`은 `SAMA7G5`나 `STM32MP25`이고, 대소문자를 구분하지 않는다.

| 만들 것 | Linux, MSYS2 Shell | Windows PowerShell |
|---|---|---|
| Shared Library | `make lib` | `.\scripts\build-lib.ps1` |
| Tool | `make TARGET=<chip>` | `.\scripts\build-lib.ps1 -Apps` |
| Test | `make test TARGET=<chip>` | MSYS2 Shell에서 |

## Linux

```sh
make lib                   # 모든 Chip의 Library: build/lib/dist/lib/*.so
make TARGET=<chip>         # Tool: build/<chip>/tools/<name>/
make run TARGET=<chip> TOOL=ckc-clkcfg ARGS="--node <node>,48MHz"
make test TARGET=<chip>    # Regression Test Build와 실행
make help                  # 나머지 변수
```

다른 CPU나 Windows용 Library:

```sh
scripts/build-lib.sh --windows        # x64 DLL: build/lib/windows/dist/lib
CMAKE_FLAGS="-DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=x86_64 \
  -DCMAKE_C_COMPILER=x86_64-linux-gnu-gcc" scripts/build-lib.sh      # ARM64 PC에서 x64
```

CPU를 바꿔 Build할 때는 먼저 결과를 복사해 두고 `scripts/build-lib.sh --clean`을 실행한다.

## Windows

일반 PowerShell에서 실행한다. Compiler와 SDK는 Script가 찾는다.

```powershell
.\scripts\build-lib.ps1                         # 모든 Chip의 DLL: build\lib\dist\lib
.\scripts\build-lib.ps1 -Arch x64               # 다른 CPU: x64, arm64, x86
.\scripts\build-lib.ps1 -Targets <chip>         # 한 Chip만
.\scripts\build-lib.ps1 -Apps                   # Tool도 함께: build\lib\dist\bin\<chip>
.\scripts\build-lib.ps1 -Toolchain clang-sdk    # Compiler 고르기
```

- **`build\lib\dist`에는 마지막 실행의 결과만 남는다.** 여러 CPU용을 만들 때는 실행할 때마다 복사한다.
- Script 실행이 막히면 `powershell -ExecutionPolicy Bypass -File scripts\build-lib.ps1`로 실행한다.
- 대상 CPU의 Developer Command Prompt에서 실행하면 그 환경을 그대로 쓴다.

### `-Toolchain`

| | `clang` (기본값) | `msvc` | `clang-sdk` | `mingw` |
|---|:-:|:-:|:-:|:-:|
| Visual Studio C++ Build Tools | O | O | | |
| Windows SDK | O | O | O | |
| LLVM | O | | O | |
| MSYS2 또는 llvm-mingw | | | | O |
| CMake, Ninja | O | O | O | O |
| 만드는 것 | DLL, Tool | DLL, Tool | DLL만 | DLL, Tool |
| `-Arch` | x64, arm64, x86 | x64, arm64, x86 | x64, arm64 | x64, arm64, x86 |

`clang-sdk`에는 Visual C++의 C Runtime이 없어 DLL에 필요한 만큼만 `clk_sim/winsdk/`가 대신한다. 만들어진 DLL은 Windows에 들어 있는 UCRT와 `KERNEL32.dll`만 쓴다. `clk_sim/`이나 `host/`에서 새로운 C 함수를 쓰면 이 Build에서만 선언이나 Symbol이 없다는 오류가 날 수 있으며, 그때는 `clk_sim/winsdk/`에 추가한다.

## 결과를 clockcfg에 넣기

[clockcfg](https://github.com/KOR-DYLAN/clockcfg) Repository의 `prebuilt/lib/<OS>-<CPU>/`에 복사한다. 명령은 그 Repository의 `document/guide/new-chip.md`에 있다.

## Debugging용 Build

Shared Library에는 내부 함수 이름(Symbol)을 남기지 않는다. 필요하면 `BUILD_TYPE=Debug`(Linux)나 `-BuildType Debug`(Windows)로 Build한다.

## CMake를 직접 실행하기

`clang`과 `msvc`는 대상 Architecture의 Developer Command Prompt에서 실행한다.

```powershell
cmake -G Ninja -DCMAKE_C_COMPILER=clang -DCLOCK_TARGET=<chip> -S . -B build\<chip>    # MSVC는 clang 대신 cl
cmake --build build\<chip>
```

clang의 기본 Target과 다른 Architecture로 Build하려면 `-DCMAKE_C_COMPILER_TARGET=x86_64-pc-windows-msvc`처럼 지정한다.
`clang-cl.exe`는 지원하지 않는다.

## CMake Option

| Option | 기본값 | 의미 |
| --- | --- | --- |
| `CLOCK_TARGET` | 없음 | `drivers/ckc/` 아래 Chipset의 이름 (필수, 대소문자 구분 없음) |
| `CLOCK_SIMULATION` | ON | Register를 RAM에 둠. OFF이면 실제 Bus 주소를 사용 |
| `CLOCK_TOOLS` | ON | Tool API와 `ckc-*` Tool |
| `CLOCK_SHARED_LIB` | OFF | Shared Library `clk_sim_<chip>` |
| `CLOCK_NODE_NAMES` | ON | Node 이름을 Image에 포함 (`CLOCK_TOOLS`에 필요) |
| `CLOCK_MMIO_READBACK` | OFF | 쓴 값을 다시 읽어 확인 |
| `CLOCK_TRACE` | ON | 단계마다 출력하는 `ckc_set_trace_hook()`을 포함 |
| `CLOCK_TESTS` | OFF | `tests/`의 Regression Test (`CLOCK_SIMULATION` 필요) |
| `CLOCK_SANITIZE_ADDRESS`, `CLOCK_STACK_USAGE` | OFF | ASan, Stack 사용량 출력(MSVC는 ASan만) |
