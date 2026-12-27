# clock-simulator

칩의 클럭 드라이버(`ckc`)와 리셋 드라이버(`rst`), 그리고 같은 드라이버를 PC에서 RAM 레지스터로 실행하는 시뮬레이션 라이브러리(`clk_sim`)와 도구입니다. 라이브러리는 [clockcfg](https://github.com/KOR-DYLAN/clockcfg)가 씁니다.

드라이버는 C99와 표준 헤더(`stdint.h`, `stdbool.h`, `stddef.h`, `errno.h`)만 사용하며 OS에 의존하지 않습니다.

## 빠른 시작

[환경을 구성](document/setup.md)한 뒤 실행합니다.

```sh
make test TARGET=STM32MP25    # Linux, MSYS2 셸: 빌드와 테스트
make lib                      # 모든 칩의 라이브러리: build/lib/dist/lib
```

```powershell
.\scripts\build-lib.ps1       # Windows PowerShell: 모든 칩의 DLL. Visual Studio가 없으면 -Toolchain clang-sdk
```

## 문서

| 하려는 일 | 문서 |
|---|---|
| 필요한 것 설치 | [환경 구성](document/setup.md) |
| 라이브러리와 도구 빌드, CMake 옵션 | [빌드](document/build.md) |
| 새 칩셋 추가 | [새 칩셋 추가](document/new-chip.md) |
| 보드 코드에서 드라이버 쓰기, 드라이버 구조 | [드라이버](document/driver.md) |
| 테스트, MISRA C, 코딩 스타일 | [테스트와 코드 규칙](document/quality.md) |

## 구조

| 경로 | 내용 | 보드 | PC |
| --- | --- | :-: | :-: |
| `include/` | 드라이버 API: `ckc.h`, `rst.h` | O | O |
| `drivers/ckc/`, `drivers/rst/` | 클럭, 리셋 드라이버 | O | O |
| `host/` | RAM 레지스터, 도구 API(`ckc_tool.h`) | | O |
| `clk_sim/` | 외부 프로그램용 공유 라이브러리(C ABI, `clk_sim.h`) | | O |
| `tools/` | `ckc-clkcfg`, `ckc-summary`, `sample` | | O |
| `tests/` | 시뮬레이션에서 실행하는 회귀 테스트 | | O |
| `spec/` | 데이터 시트에서 옮긴 칩셋별 클럭·리셋 정보와 MISRA C 규칙(YAML) | | |

보드 빌드에는 `include/`와 `drivers/`만 필요합니다. PC에서만 쓰는 코드는 `drivers/`에 넣지 않습니다.

## 지원 칩

| 칩 | 데이터 시트 | 상태 |
| --- | --- | --- |
| SAMA7G5 | DS60001765A | 시뮬레이션에서만 확인했고 보드에서는 실행하지 않았습니다. |
| STM32MP25 (STM32MP23/25) | RM0457 Rev 5 | 시뮬레이션에서만 확인했고 보드에서는 실행하지 않았습니다. |

데이터 시트의 설명이 서로 다른 곳과 드라이버가 따른 값은 `spec/<칩셋>/*.yaml`의 `doubts`에 있습니다.

## 도구

```sh
ckc-clkcfg --path system --node <노드>,125MHz   # 해당 주파수를 만드는 레지스터 값 출력
ckc-summary --data <설정>.json                    # 설정을 적용한 클럭 트리 출력
```

`ckc-clkcfg --help`는 노드 목록도 보여 줍니다. JSON 예제는 `tools/ckc-summary/examples/<칩셋>/`에 있고,
빌드하면 프로그램 옆에 복사됩니다. 잘못된 JSON은 줄 번호와 함께 거부하고, 노드나 레지스터 항목에 모르는
키가 있으면 경고를 출력합니다.

## 라이선스

BSD 3-Clause 라이선스를 따릅니다. 전문은 [LICENSE](LICENSE)에 있습니다.
