# clock-simulator

Chip의 Clock과 Reset Driver, 그리고 같은 Driver를 PC에서 RAM Register로 실행하는 Simulation Library(`clk_sim`)와 Tool이다. Library는 [clockcfg](https://github.com/KOR-DYLAN/clockcfg)가 쓴다.

Driver는 C99와 표준 Header(`stdint.h`, `stdbool.h`, `stddef.h`, `errno.h`)만 사용하며 OS에 의존하지 않는다.

## 빠른 시작

[환경을 구성](document/setup.md)한 뒤 실행한다.

```sh
make test TARGET=STM32MP25    # Linux, MSYS2 Shell: Build와 Test
make lib                      # 모든 Chip의 Library: build/lib/dist/lib
```

```powershell
.\scripts\build-lib.ps1       # Windows PowerShell: 모든 Chip의 DLL. Visual Studio가 없으면 -Toolchain clang-sdk
```

## 문서

| 하려는 일 | 문서 |
|---|---|
| 필요한 것 설치 | [환경 구성](document/setup.md) |
| Library와 Tool Build, CMake Option | [Build](document/build.md) |
| 새 Chipset 추가 | [새 Chipset 추가](document/new-chip.md) |
| Board 코드에서 Driver 쓰기, Driver 구조 | [Driver](document/driver.md) |
| Test, MISRA C, Coding Style | [Test와 코드 규칙](document/quality.md) |

## 구조

| 경로 | 내용 | Board | PC |
| --- | --- | :-: | :-: |
| `include/` | Driver API: `ckc.h`, `rst.h` | O | O |
| `drivers/ckc/` | Clock, Reset Driver | O | O |
| `host/` | RAM Register, Tool API(`ckc_tool.h`) | | O |
| `clk_sim/` | 외부 프로그램용 Shared Library(C ABI, `clk_sim.h`) | | O |
| `tools/` | `ckc-clkcfg`, `ckc-summary`, `sample` | | O |
| `tests/` | Simulation에서 실행하는 Regression Test | | O |
| `spec/` | Datasheet에서 옮긴 Chipset별 Clock·Reset 정보와 MISRA C 규칙(YAML) | | |

Board Build에는 `include/`와 `drivers/`만 필요하다. PC에서만 쓰는 코드는 `drivers/`에 넣지 않는다.

## 지원 Chip

| Chip | Datasheet | 상태 |
| --- | --- | --- |
| SAMA7G5 | DS60001765A | Simulation에서만 확인했고 Board에서는 실행하지 않았다. |
| STM32MP25 (STM32MP23/25) | RM0457 Rev 5 | Simulation에서만 확인했고 Board에서는 실행하지 않았다. |

Datasheet의 설명이 서로 다른 곳과 Driver가 따른 값은 `spec/<chip>/*.yaml`의 `doubts`에 있다.

## Tool

```sh
ckc-clkcfg --path system --node <node>,125MHz   # 해당 주파수를 만드는 Register 값 출력
ckc-clkcfg --trace --node <node>,125MHz         # Driver가 접근하는 Register를 순서대로 출력
ckc-summary --data <config>.json                # 설정을 적용한 Clock Tree 출력
```

`ckc-clkcfg --help`는 Node 목록도 보여 준다. JSON 예제는 `tools/ckc-summary/examples/<chip>/`에 있고,
Build하면 프로그램 옆에 복사된다. 잘못된 JSON은 줄 번호와 함께 거부하고, Node나 Register 항목에 모르는
키가 있으면 경고를 출력한다.

## License

BSD 3-Clause License를 따른다. 전문은 [LICENSE](LICENSE)에 있다.
