# 새 Chipset 추가

`mychip`을 추가할 Chip 이름(소문자)으로 바꿔 실행한다. Linux나 MSYS2 Shell 기준이다.

## 1. 비슷한 Chip을 복사

Build는 Directory를 보고 Chip을 찾으므로 **등록할 곳이 없다**. 복사한 직후에도 Build와 Test가 통과하니, 여기서 시작해 하나씩 바꾼다.

```sh
from=sama7g5    # 작은 Chip. Bus와 Clock이 많은 Chip은 stm32mp25
new=mychip
for d in drivers/ckc host tests tools/ckc-summary/examples; do
    cp -r $d/$from $d/$new
done
make test TARGET=$new
```

## 2. Datasheet 정리 (선택)

`spec/<chip>/`의 `clock.yaml`, `registers.yaml`, `reset.yaml`에 Clock Tree, Register, Reset과 Clock Mask를 옮긴다. Build에는 쓰이지 않지만 Driver를 검토할 때 기준이 된다. Datasheet가 모호한 곳은 `doubts`에 적는다.

## 3. Clock: `drivers/ckc/<chip>/`

이 순서로 고친다.

| 순서 | 파일 | 넣을 것 |
|:-:|---|---|
| 1 | `include/ckc_sfr_block.h` | Register Block 목록 (Reset의 Block 포함) |
| 2 | `include/ckc_mmio_path.h` | Block의 Base Address |
| 3 | `mmio/ckc_target_offset.h` | Register Offset |
| 4 | `include/ckc_node.h` | Node(Clock) 목록 |
| 5 | `node/ckc_target_types.h` | Node 종류 |
| 6 | `node/ckc_target_node.c` | Clock Tree: Node마다 이름(소문자), Parent, Register |
| 7 | `include/ckc_pll_config.h` | PLL 설정 struct |
| 8 | `pll/ckc_target_pll_spec.h`, `ckc_target_pll.c` | PLL 범위, 계산, 설정 순서 (`ckc_pll.h` 구현) |
| 9 | `osc/ckc_target_osc.c` | Oscillator (`ckc_osc.h` 구현) |
| 10 | `clock/ckc_target_ctrl.c` | mux, Divider, gate (`ckc_ctrl.h` 구현) |

자동 Gating, Clock Monitor, Warm Reset은 지원할 때만 만든다. 없으면 `common/`의 기본 구현이 `-EOPNOTSUPP`를 반환한다.

쓰기 보호가 걸린 Register Block이 있으면 `mmio/ckc_access.c`에 `ckc_access_open()`을 구현한다. Driver는 Block의
Register를 바꾸기 전에 이 함수를 부른다. 없으면 만들지 않는다.

주파수 탐색, Argument 검사, Lock은 `common/`이 하므로 만들지 않는다. 구조에 맞지 않는 Chip은 [공통 파일을 대신](driver.md#driver-구조)할 수 있다.

## 4. Reset: `drivers/ckc/<chip>/`

| 파일 | 넣을 것 |
|---|---|
| `include/rst_node.h` | Module 목록 |
| `node/rst_target_node.c` | Module마다 Reset과 Clock Mask의 Register, Bit, Polarity |

Reset과 Clock Mask가 모두 있는 Module은 `RST_DECLARE_MODULE`, 하나만 있으면 `RST_DECLARE_NODE`(Reset)나
`RST_DECLARE_CLOCK_NODE`(Mask)로 적는다. 여러 Module의 Clock Mask Bit를 모은 Register만 여기에 넣고, Source 선택이나
Divider가 함께 있는 Clock은 Clock Tree에 둔다.

## 5. PC용 코드: `host/<chip>/`

| 파일 | 넣을 것 |
|---|---|
| `ckc_host_target.h` | Block의 크기와 이름, Node 종류의 분류 |
| `ckc_tool_pll.c` | PLL Field의 이름과 범위, 주파수 Formula, 안정화 시간 |
| `ckc_sim_model.c` | 쓴 값만 저장하지 않는 Register의 동작 (상태 Bit, 번호로 고르는 Register). 없으면 이 파일과 `CKC_HOST_REGISTER_MODEL` 정의를 뺀다 |
| `ckc_tool_setup.c` | 원하는 주파수를 만드는 순서 |
| `ckc_target_dump.c` | Register 쓰기 목록 출력 |
| `ckc_tool_summary.c` | Clock Tree 출력 |

PLL 안정화 시간은 `lock_us`나 `lock_cycles`에 넣는다. 비워 두면 Library가 1000 us로 알려 준다.

## 6. Test: `tests/<chip>/`

| 파일 | 확인하는 것 |
|---|---|
| `test_ckc.c` | 주파수, mux, Divider, gate, 전환 도중의 주파수 |
| `test_ckc_timeout.c` | PLL Lock 실패, BUSY 지속 |
| `test_ckc_tool.c` (선택) | 출력한 Register 값으로 같은 주파수가 나오는지 |
| `test_rst_samples.h` | Reset과 Clock Mask의 위치와 Polarity. Register Block마다 하나 이상 |

`tools/ckc-summary/examples/<chip>/`의 JSON도 새 Chip의 Node 이름으로 바꾼다.

## 7. 확인

```sh
make test TARGET=mychip
make misra ARGS="mychip"
make run TARGET=mychip TOOL=ckc-clkcfg ARGS="--node <node>,48MHz"
grep -rniE "sama7g5|stm32mp" drivers/ckc/mychip host/mychip tests/mychip    # 복사한 Chip의 흔적: 없어야 함
make lib
```

마지막으로 README의 [지원 Chip](../README.md#지원-chip)에 추가하고 Commit한다.

## 8. clockcfg에서 쓰기

[clockcfg](https://github.com/KOR-DYLAN/clockcfg) Repository의 `document/guide/new-chip.md`를 3번(Library Build와 복사)부터 따라 한다.
