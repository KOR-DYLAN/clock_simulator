# 새 칩셋 추가

`mychip`을 추가할 칩 이름(소문자)으로 바꿔 실행합니다. Linux나 MSYS2 셸 기준입니다.

## 1. 비슷한 칩을 복사

빌드는 디렉터리를 보고 칩을 찾으므로 **등록할 곳이 없습니다**. 복사한 직후에도 빌드와 테스트가 통과하니, 여기서 시작해 하나씩 바꿉니다.

```sh
from=sama7g5    # 작은 칩. 버스와 클럭이 많은 칩은 stm32mp25
new=mychip
for d in drivers/ckc drivers/rst host tests tools/ckc-summary/examples; do
    cp -r $d/$from $d/$new
done
make test TARGET=$new
```

## 2. 데이터 시트 정리 (선택)

`spec/<칩>/`의 `clock.yaml`, `registers.yaml`, `reset.yaml`에 클럭 트리, 레지스터, 리셋을 옮깁니다. 빌드에는 쓰이지 않지만 드라이버를 검토할 때 기준이 됩니다. 데이터 시트가 모호한 곳은 `doubts`에 적습니다.

## 3. 클럭 드라이버: `drivers/ckc/<칩>/`

이 순서로 고칩니다.

| 순서 | 파일 | 넣을 것 |
|:-:|---|---|
| 1 | `include/ckc_sfr_block.h` | 레지스터 블록 목록 |
| 2 | `include/ckc_mmio_path.h` | 블록의 베이스 주소 |
| 3 | `mmio/ckc_target_offset.h` | 레지스터 오프셋 |
| 4 | `include/ckc_node.h` | 노드(클럭) 목록 |
| 5 | `node/ckc_target_types.h` | 노드 종류 |
| 6 | `node/ckc_target_node.c` | 클럭 트리: 노드마다 이름, 부모, 레지스터 |
| 7 | `include/ckc_pll_config.h` | PLL 설정 구조체 |
| 8 | `pll/ckc_target_pll_spec.h`, `ckc_target_pll.c` | PLL 범위, 계산, 설정 순서 (`ckc_pll.h` 구현) |
| 9 | `ctrl/ckc_target_osc.c` | 발진기 (`ckc_osc.h` 구현) |
| 10 | `ctrl/ckc_target_ctrl.c` | mux, 분주기, 게이트 (`ckc_ctrl.h` 구현) |

주파수 탐색, 인자 검사, 잠금은 `common/`이 하므로 만들지 않습니다. 구조에 맞지 않는 칩은 [공통 파일을 대신](driver.md#드라이버-구조)할 수 있습니다.

## 4. 리셋 드라이버: `drivers/rst/<칩>/`

| 파일 | 넣을 것 |
|---|---|
| `include/rst_node.h` | 리셋 목록 |
| `mmio/rst_sfr_block.h`, `rst_target_mmio.c` | 레지스터 블록과 주소 |
| `node/rst_target_node.c` | 리셋마다 레지스터, 비트, 극성 |

## 5. PC용 코드: `host/<칩>/`

| 파일 | 넣을 것 |
|---|---|
| `ckc_host_target.h`, `rst_host_target.h` | 블록의 크기와 이름, 노드 종류의 분류 |
| `ckc_tool_pll.c` | PLL 필드의 이름과 범위, 주파수 식, 안정화 시간 |
| `ckc_sim_model.c` | 쓴 값만 저장하지 않는 레지스터의 동작 (상태 비트, 번호로 고르는 레지스터). 없으면 이 파일과 `CKC_HOST_REGISTER_MODEL` 정의를 뺍니다 |
| `ckc_tool_setup.c` | 원하는 주파수를 만드는 순서 |
| `ckc_target_dump.c` | 레지스터 쓰기 목록 출력 |
| `ckc_tool_summary.c` | 클럭 트리 출력 |

PLL 안정화 시간은 `lock_us`나 `lock_cycles`에 넣습니다. 비워 두면 라이브러리가 1000 us로 알려 줍니다.

## 6. 테스트: `tests/<칩>/`

| 파일 | 확인하는 것 |
|---|---|
| `test_ckc.c` | 주파수, mux, 분주, 게이트, 전환 도중의 주파수 |
| `test_ckc_timeout.c` | PLL 잠금 실패, BUSY 지속 |
| `test_ckc_tool.c` (선택) | 출력한 레지스터 값으로 같은 주파수가 나오는지 |
| `test_rst_samples.h` | 리셋의 위치와 극성. 레지스터 블록마다 하나 이상 |

`tools/ckc-summary/examples/<칩>/`의 JSON도 새 칩의 노드 이름으로 바꿉니다.

## 7. 확인

```sh
make test TARGET=mychip
make misra ARGS="mychip"
make run TARGET=mychip TOOL=ckc-clkcfg ARGS="--node <노드>,48MHz"
grep -rniE "sama7g5|stm32mp" drivers/*/mychip host/mychip tests/mychip    # 복사한 칩의 흔적: 없어야 함
make lib
```

마지막으로 README의 [지원 칩](../README.md#지원-칩)에 추가하고 커밋합니다.

## 8. clockcfg에서 쓰기

[clockcfg](https://github.com/KOR-DYLAN/clockcfg) 저장소의 `document/guide/new-chip.md`를 3번(라이브러리 빌드와 복사)부터 따라 합니다.
