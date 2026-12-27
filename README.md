# clock-simulator

클록 드라이버(`ckc`)와 리셋 드라이버(`rst`), 그리고 같은 드라이버를 PC에서 RAM 레지스터로 실행하는
시뮬레이션 라이브러리와 도구입니다. 지원 칩은
`drivers/ckc/` 아래의 칩셋 디렉터리로 정해집니다.

드라이버는 C99와 표준 헤더(`stdint.h`, `stdbool.h`, `stddef.h`, `errno.h`)만 사용하며 OS에 의존하지
않습니다.

## 구성

| 경로 | 내용 | 보드 | PC |
| --- | --- | :-: | :-: |
| `include/` | 드라이버 API: `ckc.h`, `rst.h` | O | O |
| `drivers/ckc/`, `drivers/rst/` | 클록, 리셋 드라이버 | O | O |
| `host/` | RAM 레지스터, 도구 API(`ckc_tool.h`) | | O |
| `clk_sim/` | 외부 프로그램용 공유 라이브러리(C ABI, `clk_sim.h`) | | O |
| `tools/` | `ckc-clkcfg`, `ckc-summary`, `sample` | | O |
| `tests/` | 시뮬레이션에서 실행하는 회귀 테스트 | | O |
| `spec/` | 데이터 시트에서 옮긴 칩셋별 클록·리셋 정보와 MISRA C 규칙(YAML) | | |

보드 빌드에는 `include/`와 `drivers/`만 필요합니다. PC에서만 쓰는 코드는 `drivers/`에 넣지 않습니다.

### 드라이버 구조

드라이버는 공통 코드(`common/`)와 칩셋별 코드(`<칩셋>/`)로 나누고, 그 안을 다시 기능별로
나눕니다.

| `drivers/ckc/` 아래 | `common/` | `<칩셋>/` |
| --- | --- | --- |
| `include/` | | 노드 번호, 레지스터 블록 번호, 버스 뷰, PLL 설정 구조체 |
| `node/` | 노드 표 조회: 노드, 부모, 레지스터 주소 | 클록 트리 전체를 담은 상수 표, 노드 종류 |
| `pll/` | PLL 함수 선언 | PLL 공통 순서, PLL 모델별 계산과 레지스터 사양 |
| `ctrl/` | 공개 API, 인자 검사, 잠금, 트리 탐색, 소스와 분주 선택, 주파수 한계 검사 | 소스 선택, 분주기, 게이트, 발진기의 레지스터 제어 |
| `mmio/` | 레지스터 접근, 필드 변경, 완료 대기 | 레지스터 오프셋, 블록 주소 |

`drivers/rst/`도 같은 구조이며 `pll/`이 없고, 제어 코드는 모두 공통이라 `ctrl/`은 `common/`에만 있습니다.

공통 제어 코드 `common/ctrl/ckc_target.c`는 칩셋이 구현한 `ckc_ctrl.h`, `ckc_osc.h`, `ckc_pll.h`의 함수로
레지스터를 다룹니다. 칩셋 디렉터리에 공통 파일과 이름이 같은 파일이 있으면 그 파일이 공통 파일을 대신합니다.
이 구조에 맞지 않는 칩셋은 `<칩셋>/ctrl/ckc_target.c`를 직접 두고 `ckc_target.h`를 구현하면 됩니다. CMake를
쓰지 않는 보드 빌드에서도 이때는 공통 파일을 빼야 합니다. `host/`에도 같은 규칙을 적용합니다.

칩셋을 추가할 때는 다음 디렉터리를 소문자 이름으로 만듭니다. 빌드는 이 디렉터리를 보고 칩셋을
찾으며, `CLOCK_TARGET`에는 그 이름을 대소문자 구분 없이 씁니다.

```
drivers/ckc/<칩셋>  drivers/rst/<칩셋>  host/<칩셋>  tools/ckc-summary/examples/<칩셋>
tests/<칩셋>
```

칩셋마다 다른 PLL 설정은 `drivers/ckc/<칩셋>/include/ckc_pll_config.h`의 `union ckc_pll_config`에
정의합니다. 도구는 이 구조체를 직접 알지 못하며, `host/<칩셋>/ckc_tool_pll.c`의 필드 표를 통해 이름, 범위,
주파수 식을 읽습니다. JSON 설정의 `"pll"`에 쓰는 이름도 이 표의 필드 이름입니다.

### 지원 칩

| 칩 | 데이터 시트 | 상태 |
| --- | --- | --- |
| SAMA7G5 | DS60001765A | 시뮬레이션에서만 확인했고 보드에서는 실행하지 않았습니다. |
| STM32MP25 (STM32MP23/25) | RM0457 Rev 5 | 시뮬레이션에서만 확인했고 보드에서는 실행하지 않았습니다. |

데이터 시트의 설명이 서로 다른 곳과 드라이버가 따른 값은 `spec/<칩셋>/*.yaml`의 `doubts`에 있습니다.

## 드라이버 사용

```c
#include "ckc.h"

int ret;

ckc_init();
ckc_set_delay_us_hook(board_udelay);

ret = ckc_set_rate(node, 100000000, 0);
if (ret) {
    return ret;
}
```

함수는 성공하면 0, 실패하면 음수 errno를 반환합니다. 코드별 의미는 `ckc.h`와 `rst.h`의 첫 주석에
있습니다.

**잠금:** 여러 태스크, 인터럽트 또는 코어에서 드라이버를 호출하면 `ckc_set_lock_ops()`와
`rst_set_lock_ops()`로 잠금 함수를 등록합니다.

```c
static const struct ckc_lock_ops lock_ops = {
    .lock = board_clk_lock,
    .unlock = board_clk_unlock,
};

ckc_set_lock_ops(&lock_ops);
```

잠금은 레지스터의 읽기-수정-쓰기 한 번(또는 외부 입력 주파수의 64비트 접근 한 번)만 감싸며, 중첩되거나
지연, PLL 잠금 대기를 포함하지 않습니다. 여러 코어에서 호출하면 인터럽트를 막는 스핀락이 필요합니다.
STM32MP25처럼 클럭과 리셋 비트가 같은 레지스터에 있는 칩셋에서는 두 드라이버에 같은 잠금을 등록해야 합니다.
여러 단계로 된 동작(예: 같은 PLL의 주파수 변경)을 동시에 부르는 것까지 막지는 않으므로, 같은 노드는 한
곳에서만 제어해야 합니다.

**PLL 재설정:** 칩셋에 따라 PLL을 재설정하는 동안 그 PLL에서 나오는 클록이 끊깁니다. 이런 칩셋에서는
호출 전에 계속 동작해야 할 클록을 다른 소스로 옮겨야 합니다. 자세한 조건은 칩셋의 `ckc_node.h`에 있습니다.

### 컴파일 정의

보드 빌드에 드라이버 소스를 직접 넣을 때 쓰는 정의입니다. CMake 빌드에서는 옵션이 대신 설정합니다.

| 정의 | 의미 |
| --- | --- |
| `CONFIG_NODE_NAMES` | 노드 이름과 `ckc_get_name()`, `rst_get_name()`을 포함. 구조체 배치가 달라지므로 모든 소스에 똑같이 정의해야 합니다. |
| `CONFIG_MMIO_ACCESSORS` | 레지스터 접근을 `ckc_mmio_bus_read32()`와 `ckc_mmio_bus_write32()`로 바꿔, 외부에서 구현한 함수를 씁니다. 시뮬레이션에서만 사용합니다. |
| `CONFIG_MMIO_READBACK` | 쓴 값을 다시 읽어 확인하고, 다르면 `-EIO` 반환 |
| `CONFIG_MMIO_FENCE` | 메모리 배리어로 쓸 함수의 이름. GNU 인라인 어셈블러가 없는 컴파일러에서 정의합니다. MSVC 빌드는 CMake가 설정합니다. |
| `CKC_DEFAULT_MMIO_PATH` | 레지스터를 보는 버스. 기본값은 칩셋의 `ckc_mmio_path.h`에 있음 |

## 빌드

### Linux

```sh
make TARGET=<칩>           # 도구: build/<칩>/tools/<이름>/
make run TARGET=<칩> TOOL=ckc-clkcfg ARGS="--node <노드>,48MHz"
make test TARGET=<칩>      # 회귀 테스트 빌드와 실행
make misra                 # drivers/의 MISRA C 검사
make lib                   # 모든 칩의 공유 라이브러리: build/lib/dist
```

공유 라이브러리에는 내부 함수 이름(심볼)을 남기지 않습니다. 디버깅할 때는 `BUILD_TYPE=Debug`나 `RelWithDebInfo`로 빌드합니다.

`make help`가 나머지 변수를 보여 줍니다.

### Windows: LLVM(clang), MSVC 또는 MinGW-w64

`scripts\build-lib.ps1`의 `-Toolchain`으로 고릅니다.

| | `clang` (기본값) | `msvc` | `clang-sdk` | `mingw` |
| --- | :-: | :-: | :-: | :-: |
| Visual Studio 또는 Build Tools의 C++ 빌드 도구(대상 아키텍처용) | O | O | | |
| Windows SDK | O | O | O | |
| CMake, Ninja | O | O | O | O |
| LLVM | O | | O | |
| MSYS2 또는 llvm-mingw | | | | O |
| 만드는 것 | DLL, 도구 | DLL, 도구 | DLL만 | DLL, 도구 |
| `-Arch` | x64, arm64, x86 | x64, arm64, x86 | x64, arm64 | x64, arm64, x86 |

```powershell
.\scripts\build-lib.ps1                         # clang, 이 PC의 아키텍처. 모든 칩의 DLL: build\lib\dist\lib
.\scripts\build-lib.ps1 -Toolchain msvc         # cl.exe
.\scripts\build-lib.ps1 -Toolchain clang-sdk    # Visual Studio 없이
.\scripts\build-lib.ps1 -Toolchain mingw        # Visual Studio와 Windows SDK 없이
.\scripts\build-lib.ps1 -Arch x64               # 다른 아키텍처
.\scripts\build-lib.ps1 -Apps                   # 도구도 함께: build\lib\dist\bin\<칩>
```

일반 PowerShell에서 실행하면 됩니다. 스크립트가 Visual Studio, SDK, LLVM, CMake, Ninja를 찾아
(`scripts/windows-env.ps1`) 빌드하는 동안만 환경 변수를 설정합니다. 대상 아키텍처의 개발자 프롬프트에서
실행하면 그 환경을 그대로 씁니다. `build\lib\dist`에는 마지막 실행의 결과만 남습니다.

실행 정책 때문에 막히면 `powershell -ExecutionPolicy Bypass -File scripts\build-lib.ps1`로 실행합니다.

#### Visual Studio 없이 빌드하기: LLVM과 Windows SDK (`clang-sdk`)

```powershell
winget install LLVM.LLVM Kitware.CMake Ninja-build.Ninja Microsoft.WindowsSDK.10.0.26100
```

Windows SDK에는 C 라이브러리(UCRT)는 있지만 Visual C++에 딸린 C 런타임(`vcruntime.h`, `msvcrt.lib`)은 없습니다.
DLL에 필요한 만큼만 `clk_sim/winsdk/`가 대신합니다. 만들어진 DLL은 Windows에 들어 있는 UCRT와 `KERNEL32.dll`만
쓰므로 Visual C++ 재배포 패키지가 필요 없습니다. 프로그램의 시작 코드는 없어서 도구와 테스트는 만들 수 없습니다.

`clk_sim/`이나 `host/`에서 새로운 C 함수를 쓰면 이 빌드에서만 선언이나 심볼이 없다는 오류가 날 수 있습니다. 그때는
`clk_sim/winsdk/`에 추가합니다.

#### Visual Studio 없이 빌드하기: MinGW-w64 (`mingw`)

MSYS2의 GCC나 clang을 씁니다. MSYS2가 `C:\msys64`에 없으면 환경 변수 `MSYS2_ROOT`로 알려 줍니다.

```sh
pacman -S mingw-w64-ucrt-x86_64-{gcc,cmake,ninja}            # x64
pacman -S mingw-w64-clang-aarch64-{clang,cmake,ninja}        # arm64
```

llvm-mingw(`winget install MartinStorsjo.LLVM-MinGW.UCRT`)가 `PATH`에 있으면 그것을 먼저 씁니다. DLL과 도구는
컴파일러의 DLL 없이 실행됩니다.

MSYS2의 셸(UCRT64, CLANGARM64)에서는 Linux와 같은 명령을 쓸 수 있습니다. `make`가 필요합니다(`pacman -S make`).

```sh
make test TARGET=<칩>
make lib                   # 그 환경용 DLL: build/lib/dist
```

#### CMake를 직접 실행하기

`clang`과 `msvc`는 대상 아키텍처의 개발자 프롬프트에서 실행합니다.

```powershell
cmake -G Ninja -DCMAKE_C_COMPILER=clang -DCLOCK_TARGET=<칩> -S . -B build\<칩>    # MSVC는 clang 대신 cl
cmake --build build\<칩>
```

clang의 기본 타깃과 다른 아키텍처로 빌드하려면 `-DCMAKE_C_COMPILER_TARGET=x86_64-pc-windows-msvc`처럼 지정합니다.
`clang-cl.exe`는 지원하지 않습니다.

Linux에서 MinGW-w64로 DLL을 만들려면 `scripts/build-lib.sh --windows`를 실행합니다.

### CMake 옵션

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

## 도구

```sh
ckc-clkcfg --path system --node <노드>,125MHz   # 해당 주파수를 만드는 레지스터 값 출력
ckc-summary --data <설정>.json                    # 설정을 적용한 클록 트리 출력
```

`ckc-clkcfg --help`는 노드 목록도 보여 줍니다. JSON 예제는 `tools/ckc-summary/examples/<칩셋>/`에 있고,
빌드하면 프로그램 옆에 복사됩니다. 잘못된 JSON은 줄 번호와 함께 거부하고, 노드나 레지스터 항목에 모르는
키가 있으면 경고를 출력합니다.

## 테스트

`tests/<칩셋>/test_ckc.c`는 드라이버를 RAM 레지스터로 실행해 반환값과 레지스터 상태를 확인합니다. 잠금
함수가 레지스터를 바꿀 때마다 불리는 점을 이용해 전환 도중의 주파수도 확인합니다.

레지스터가 쓴 값만 저장하는 RAM이면 상태 대기는 항상 바로 성공합니다. 번호로 고르는 레지스터나 상태 비트가
있는 칩셋은 `host/<칩셋>/ckc_sim_model.c`에 레지스터 모델을 둘 수 있습니다. 이때는 모델이 보여 주는 상태로
대기의 성공 여부가 정해지고, 모델은 데이터 시트의 순서와 주파수 한계를 어긴 접근을 기록합니다. 테스트는
`ckc_sim_take_fault()`로 그 기록을 확인합니다. 모델이 있는 블록에는 레지스터 덤프 파일을 읽어들일 수
없습니다.

`tests/<칩셋>/test_ckc_tool.c`가 있으면 도구 API도 확인합니다. `ckc-clkcfg`가 출력하는 레지스터
값을 전원을 켠 상태의 모델에 다시 써서 같은 주파수가 나오는지 봅니다.

`tests/<칩셋>/test_ckc_timeout.c`는 `ckc_sim.h`의 훅으로
원하는 대기를 시간 초과로 만들어 PLL 잠금 실패와 BUSY 지속을 확인합니다. `tests/test_ckc_poll.c`는 보드에서
쓰는 대기 함수를 따로 확인합니다.

`tests/test_summary_json.c`는 `ckc-summary`의 JSON 읽기와 주파수 문자열 해석을 확인합니다.

`tests/test_rst.c`는 리셋 드라이버의 공통 테스트입니다. 모든 노드가 서로 영향을 주지 않는지 확인하고,
`tests/<칩셋>/test_rst_samples.h`에 적은 노드는 레지스터 위치와 극성까지 확인합니다. 레지스터 블록을
추가하면 이 표에도 노드를 하나 이상 추가해야 합니다. 리셋 해제에 시간이 걸리는 노드가 있는 칩셋은 같은
파일에 `RST_SLOW_SAMPLE`을 정의해 해제 대기의 시간 초과도 확인합니다.

## MISRA C

`drivers/`와 `drivers/`가 쓰는 `include/`는 MISRA C:2012에 개정 1~4를 더한 규칙을 따릅니다. 규칙마다 분류, 검사
방법, 예외를 `spec/misra/rules.yaml`에 적었습니다. 규칙 원문은 저작권이 있어 짧은 설명만 있습니다.

`make misra`는 Cppcheck(`misra.py` 애드온)와 GCC, Clang의 경고를 규칙 번호로 모으고, 애드온이 느슨하게 보는
규칙은 `scripts/misra.py`가 직접 검사합니다. 예외에 없는 위반이 하나라도 있으면 실패합니다.
`make misra ARGS="-v sama7g5"`는 한 칩만 검사하면서 예외로 처리한 곳도 보여 줍니다. Cppcheck, GCC, PyYAML이
필요하고 Clang은 있으면 씁니다.

- `return`은 함수마다 하나이며 마지막에 둡니다(15.5). 결과는 `ret` 같은 변수 하나에 담고, 검사는
  `if ... else if ... else`로 잇습니다.
- 루프 하나에는 `break`와 `continue`를 합쳐 하나까지만 씁니다. `break`만 세는 15.4보다 엄격합니다. `goto`는 쓰지
  않습니다(15.1).
- 예외는 `deviations`에 규칙, 파일, 이유가 있습니다. 레지스터 접근과 배리어의 어셈블러, 상수 표의 열거형을
  1바이트로 저장한 것 등입니다.
- 무료 도구가 판정하지 못하는 규칙은 `check: review`로 표시했습니다. 코드를 바꾸면 읽어서 확인해야 합니다.

이 검사는 자체 점검이며 MISRA 준수 인증이 아닙니다.

## 코딩 스타일

리눅스 커널 스타일을 따르되 들여쓰기는 공백 4칸, 줄 길이는 100자입니다. `.clang-format`에 설정이
있습니다. 노드 표와 레지스터 정의는 열을 맞춰 두었으므로 일괄 포맷에서 제외합니다.

## 라이선스

BSD 3-Clause 라이선스를 따릅니다. 전문은 [LICENSE](LICENSE)에 있습니다.
