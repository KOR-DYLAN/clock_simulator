# 빌드

먼저 [환경을 구성](setup.md)합니다. 명령은 저장소 루트에서 실행합니다. `<칩>`은 `SAMA7G5`나 `STM32MP25`이고, 대소문자를 구분하지 않습니다.

| 만들 것 | Linux, MSYS2 셸 | Windows PowerShell |
|---|---|---|
| 공유 라이브러리 | `make lib` | `.\scripts\build-lib.ps1` |
| 도구 | `make TARGET=<칩>` | `.\scripts\build-lib.ps1 -Apps` |
| 테스트 | `make test TARGET=<칩>` | MSYS2 셸에서 |

## Linux

```sh
make lib                   # 모든 칩의 라이브러리: build/lib/dist/lib/*.so
make TARGET=<칩>           # 도구: build/<칩>/tools/<이름>/
make run TARGET=<칩> TOOL=ckc-clkcfg ARGS="--node <노드>,48MHz"
make test TARGET=<칩>      # 회귀 테스트 빌드와 실행
make help                  # 나머지 변수
```

다른 CPU나 Windows용 라이브러리:

```sh
scripts/build-lib.sh --windows        # x64 DLL: build/lib/windows/dist/lib
CMAKE_FLAGS="-DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=x86_64 \
  -DCMAKE_C_COMPILER=x86_64-linux-gnu-gcc" scripts/build-lib.sh      # ARM64 PC에서 x64
```

CPU를 바꿔 빌드할 때는 먼저 결과를 복사해 두고 `scripts/build-lib.sh --clean`을 실행합니다.

## Windows

일반 PowerShell에서 실행합니다. 컴파일러와 SDK는 스크립트가 찾습니다.

```powershell
.\scripts\build-lib.ps1                         # 모든 칩의 DLL: build\lib\dist\lib
.\scripts\build-lib.ps1 -Arch x64               # 다른 CPU: x64, arm64, x86
.\scripts\build-lib.ps1 -Targets <칩>           # 한 칩만
.\scripts\build-lib.ps1 -Apps                   # 도구도 함께: build\lib\dist\bin\<칩>
.\scripts\build-lib.ps1 -Toolchain clang-sdk    # 컴파일러 고르기
```

- **`build\lib\dist`에는 마지막 실행의 결과만 남습니다.** 여러 CPU용을 만들 때는 실행할 때마다 복사합니다.
- 스크립트 실행이 막히면 `powershell -ExecutionPolicy Bypass -File scripts\build-lib.ps1`로 실행합니다.
- 대상 CPU의 개발자 프롬프트에서 실행하면 그 환경을 그대로 씁니다.

### `-Toolchain`

| | `clang` (기본값) | `msvc` | `clang-sdk` | `mingw` |
|---|:-:|:-:|:-:|:-:|
| Visual Studio C++ 빌드 도구 | O | O | | |
| Windows SDK | O | O | O | |
| LLVM | O | | O | |
| MSYS2 또는 llvm-mingw | | | | O |
| CMake, Ninja | O | O | O | O |
| 만드는 것 | DLL, 도구 | DLL, 도구 | DLL만 | DLL, 도구 |
| `-Arch` | x64, arm64, x86 | x64, arm64, x86 | x64, arm64 | x64, arm64, x86 |

`clang-sdk`에는 Visual C++의 C 런타임이 없어 DLL에 필요한 만큼만 `clk_sim/winsdk/`가 대신합니다. 만들어진 DLL은 Windows에 들어 있는 UCRT와 `KERNEL32.dll`만 씁니다. `clk_sim/`이나 `host/`에서 새로운 C 함수를 쓰면 이 빌드에서만 선언이나 심볼이 없다는 오류가 날 수 있으며, 그때는 `clk_sim/winsdk/`에 추가합니다.

## 결과를 clockcfg에 넣기

[clockcfg](https://github.com/KOR-DYLAN/clockcfg) 저장소의 `prebuilt/lib/<OS>-<CPU>/`에 복사합니다. 명령은 그 저장소의 `document/guide/new-chip.md`에 있습니다.

## 디버깅용 빌드

공유 라이브러리에는 내부 함수 이름(심볼)을 남기지 않습니다. 필요하면 `BUILD_TYPE=Debug`(Linux)나 `-BuildType Debug`(Windows)로 빌드합니다.

## CMake를 직접 실행하기

`clang`과 `msvc`는 대상 아키텍처의 개발자 프롬프트에서 실행합니다.

```powershell
cmake -G Ninja -DCMAKE_C_COMPILER=clang -DCLOCK_TARGET=<칩> -S . -B build\<칩>    # MSVC는 clang 대신 cl
cmake --build build\<칩>
```

clang의 기본 타깃과 다른 아키텍처로 빌드하려면 `-DCMAKE_C_COMPILER_TARGET=x86_64-pc-windows-msvc`처럼 지정합니다.
`clang-cl.exe`는 지원하지 않습니다.

## CMake 옵션

| 옵션 | 기본값 | 의미 |
| --- | --- | --- |
| `CLOCK_TARGET` | 없음 | `drivers/ckc/` 아래 칩셋의 이름 (필수, 대소문자 구분 없음) |
| `CLOCK_SIMULATION` | ON | 레지스터를 RAM에 둠. OFF이면 실제 버스 주소를 사용 |
| `CLOCK_TOOLS` | ON | 도구 API와 `ckc-*` 도구 |
| `CLOCK_SHARED_LIB` | OFF | 공유 라이브러리 `clk_sim_<칩>` |
| `CLOCK_NODE_NAMES` | ON | 노드 이름을 이미지에 포함 (`CLOCK_TOOLS`에 필요) |
| `CLOCK_MMIO_READBACK` | OFF | 쓴 값을 다시 읽어 확인 |
| `CLOCK_TESTS` | OFF | `tests/`의 회귀 테스트 (`CLOCK_SIMULATION` 필요) |
| `CLOCK_SANITIZE_ADDRESS`, `CLOCK_STACK_USAGE` | OFF | ASan, 스택 사용량 출력(MSVC는 ASan만) |
