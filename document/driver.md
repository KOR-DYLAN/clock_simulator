# Driver 사용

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

함수는 성공하면 0, 실패하면 음수 errno를 반환한다. 코드별 의미는 `ckc.h`와 `rst.h`의 첫 Comment에
있다.

Clock 함수는 `ckc.h`, Reset 함수는 `rst.h`에 있다. Node와 API만 나뉘어 있고 Driver는 하나이므로, Register Block
목록, Bus View, Lock을 함께 쓴다.

**Reset과 Clock Mask:** `rst.h`의 Node는 Module 하나다. `rst_set_state()`는 Module을 멈춰 Reset에 두거나 동작시킨다.
이때 그 Module만 쓰는 Clock Mask와, Driver가 아는 Peripheral Clock과 Reset도 Datasheet의 순서대로 함께 바꾼다. 나머지
Clock은 호출하는 쪽이 `ckc_set_enable()`로 켠다. Port와 주파수는 Module이 Reset에 있을 때 설정한다.

```c
rst_set_state(node_id, true);      /* Reset에 둔다 */
ckc_set_rate(clock_id, rate, 0U);
rst_set_state(node_id, false);     /* Clock을 켜고 Reset을 푼다 */
```

Chipset에 따라 Sub-system 전체가 Node 하나인 것도 있다. 이런 Node도 `rst_set_state()`로 멈추고 시작하며, Datasheet가
정한 순서는 Driver가 지킨다. 호출하기 전에 할 일은 Chipset의 `rst_node.h`에 있다.

설정을 유지한 채 Clock만 막으려면 `rst_set_clock()`을 쓴다. Reset이나 Mask 중 하나만 있는 Module도 있으며, 없는 쪽을
부르면 `-ENOENT`를 반환한다.

**Warm Reset:** Application Processor와 따로 동작하는 Processor가 있는 Chipset에서는 그 Processor가
`rst_run_warm_reset()`으로 Application Processor를 Reset한다. 지원하지 않는 Chipset은 `-EOPNOTSUPP`를 반환한다.

**Lock:** 여러 Task, Interrupt 또는 Core에서 Driver를 호출하면 `ckc_set_lock_ops()`로 Lock 함수를 등록한다.
Reset에도 같은 Lock이 쓰인다.

```c
static const struct ckc_lock_ops lock_ops = {
    .lock = board_clk_lock,
    .unlock = board_clk_unlock,
};

ckc_set_lock_ops(&lock_ops);
```

Lock은 Register의 read-modify-write 한 번(또는 외부 입력 주파수의 64-bit 접근 한 번)만 감싸며, 중첩되거나
Delay, PLL Lock 대기를 포함하지 않는다. 여러 Core에서 호출하면 Interrupt를 막는 Spinlock이 필요하다.
여러 단계로 된 동작(예: 같은 PLL의 주파수 변경)을 동시에 부르는 것까지 막지는 않으므로, 같은 Node는 한
곳에서만 제어해야 한다.

**PLL 재설정:** Chipset에 따라 PLL을 재설정하는 동안 그 PLL에서 나오는 Clock이 끊긴다. 이런 Chipset에서는
호출 전에 계속 동작해야 할 Clock을 다른 Source로 옮겨야 한다. 자세한 조건은 Chipset의 `ckc_node.h`에 있다.

**Duty가 50 %여야 하는 Clock:** 대부분의 Divider는 짝수로 나눌 때만 Duty가 50 %다. 이런 Clock은
`ckc_set_rate()`의 Flag에 `CKC_RATE_F_EVEN_DIV`를 더한다. 홀수로 나누는 설정을 빼고 찾으므로 주파수가 더 낮아질 수
있다. Driver는 이 Flag를 기억하지 않는다. `ckc_set_parent()`, `ckc_mux_set_value()`, `ckc_div_set_value()`로 바꾼 뒤에는
호출하는 쪽이 확인한다.

```c
ckc_set_rate(clock_id, rate, CKC_RATE_F_AUTO | CKC_RATE_F_EVEN_DIV);
```

**쓰기 보호:** Chipset에 따라 쓰기 보호가 걸린 Register Block이 있다. Driver가 바꾸기 전에 열고, 연 채로 둔다. 다른
Processor가 가진 Block이거나 보호가 열리지 않으면 아무것도 바꾸지 않고 `-EACCES`를 반환한다. 누가 Block을 갖는지는
호출하는 쪽이 먼저 정한다.

**Trace:** `ckc_set_trace_hook()`에 문자열을 출력하는 함수를 등록하면, 어떤 설정을 요청했고 어떤 Register가 바뀌었으며 결과가
무엇인지 순서대로 출력한다. 잘못된 설정은 Chip을 Hang 상태로 만들 수 있으므로, 한 줄을 접근 전과 후로 나눠 출력한다.
마지막 줄이 `...`에서 끝나 있으면 그 접근에서 멈춘 것이다.

```c
static void board_trace(const char *text)
{
    uart_puts_polling(text);    /* 출력이 끝난 뒤에 돌아와야 한다 */
}

ckc_set_trace_hook(board_trace, CKC_TRACE_F_READBACK);
ckc_set_rate(node, 48000000, CKC_RATE_F_AUTO);
```

```text
ckc_set_rate(uart0, rate=48000000, flags=0x00000000)
  write 0x10000100: 0x00000001 -> 0x80000003 ... done, reads 0x80000003
  wait  0x10000100 & 0x40000000 == 0x00000000 ... done
ckc_set_rate: ok
  rate  48000000 Hz
```

| Flag | 추가되는 출력 |
| --- | --- |
| `0` | 없음. Register 접근은 Trace가 없을 때와 똑같다 |
| `CKC_TRACE_F_READ` | 읽는 Register도 모두 출력한다. 함수 이름만 나오고 멈추면 읽다가 멈춘 것이므로 이 Flag로 찾는다 |
| `CKC_TRACE_F_READBACK` | 쓴 Register를 다시 읽고, Clock 함수가 성공하면 주파수도 읽는다. 읽은 값이 다르면 `(differs)`를 붙인다 |

- 쓰기가 Bus Buffer에 남아 있으면 `done`이 나온 뒤 다음 접근에서 멈출 수 있다. `CKC_TRACE_F_READBACK`을 켜면 구분된다.
- Hook은 Lock을 잡은 상태에서도 불린다. Lock을 잡거나, Sleep하거나, Driver를 호출하면 안 된다. Buffer에 모았다가 나중에
  출력하는 함수는 Hang이 나면 내용을 잃는다.
- 상태를 읽기만 하는 함수는 출력하지 않는다. 출력하는 동안 각 단계가 느려진다.
- 여러 Core가 동시에 호출하면 줄이 섞인다.
- `CONFIG_TRACE` 없이 Build하면 코드가 남지 않는다.

**자동 Gating과 Clock Monitor:** Chipset에 따라 쓰지 않는 Clock을 Hardware가 멈추게 하거나(`ckc_set_auto_gate()`,
`ckc_qch_set_mode()`), Clock이 범위를 벗어나는지 Hardware가 감시하게 할 수 있다(`ckc_monitor_start()`). 번호는 Chipset의
`ckc_qch_id.h`와 `ckc_monitor_id.h`에 있다. 지원하지 않는 Chipset은 `-EOPNOTSUPP`를 반환한다.

## Compile Definition

Board Build에 Driver의 Source Code를 직접 넣을 때 쓰는 정의다. CMake Build에서는 Option이 대신 설정한다.

| 정의 | 의미 |
| --- | --- |
| `CONFIG_NODE_NAMES` | Node 이름과 `ckc_get_name()`, `rst_get_name()`을 포함. struct Layout이 달라지므로 모든 Source File에 똑같이 정의해야 한다. |
| `CONFIG_TRACE` | `ckc_set_trace_hook()`을 포함. 모든 Source File에 똑같이 정의해야 한다. |
| `CONFIG_TRACE_ADDR` | Trace에 출력할 주소로 바꾸는 함수의 이름. Register가 Datasheet의 주소에 있지 않은 Build에서만 쓴다. Simulation은 CMake가 설정한다. |
| `CONFIG_MMIO_ACCESSORS` | Register 접근을 `ckc_mmio_bus_read32()`와 `ckc_mmio_bus_write32()`로 바꿔, 외부에서 구현한 함수를 쓴다. Simulation에서만 사용한다. |
| `CONFIG_MMIO_READBACK` | 쓴 값을 다시 읽어 확인하고, 다르면 `-EIO` 반환 |
| `CONFIG_MMIO_FENCE` | Memory Barrier로 쓸 함수의 이름. GNU Inline Assembler가 없는 Compiler에서 정의한다. MSVC Build는 CMake가 설정한다. |
| `CKC_DEFAULT_MMIO_PATH` | Register를 보는 Bus. 기본값은 Chipset의 `ckc_mmio_path.h`에 있음 |

## Driver 구조

Driver는 세 부분이다.

| `drivers/ckc/` 아래 | 내용 |
| --- | --- |
| `common/` | 하드웨어와 무관한 코드: 공개 API, Clock Tree 탐색, Table과 Register 접근 |
| `model/` | 여러 Chipset이 골라 쓰는 하드웨어 Module. `pll/<model>/`, `mux/`, `div/`처럼 종류별로 나눈다. 제어 순서와 계산만 있고 Register Offset과 Bit는 없다. 필요할 때만 만든다 |
| `<chip>/` | Chipset의 Table과 그 Chipset에서만 쓰는 제어 코드 |

`common/`은 기능별로 나눈다.

| `common/` 아래 | 내용 |
| --- | --- |
| `include/` | Q-channel과 Clock Monitor의 번호 목록. 없는 Chipset이 쓰는 빈 목록이며, 있는 Chipset은 `<chip>/include/`에 같은 이름의 파일을 둔다. CMake를 쓰지 않으면 Include Path에서 `<chip>/include/`보다 뒤에 둔다 |
| `core/` | 값을 바꾸는 공개 API(Trace와 쓰기 보호), PLL API, Lock, Delay, Reset과 Clock Mask |
| `composite/` | 값을 읽는 공개 API. Source 선택, Divider, Gate를 한 Node로 다루는 코드: Tree 탐색, Source와 Divider 선택, 주파수 한계 검사. Chipset이나 Module이 구현할 함수의 선언(`ckc_ctrl.h`, `ckc_osc.h`, `ckc_pll.h`) |
| `node/` | Node Table 조회: Node, Parent, Register 주소 |
| `mmio/` | Register 접근, Field 변경, 완료 대기, 쓰기 보호 열기(`ckc_access_open()`. 기본 구현은 아무것도 하지 않는다) |
| `trace/` | `ckc_set_trace_hook()`의 출력 |

`<chip>/`의 Directory는 다음과 같다. 없는 종류는 만들지 않는다.

| `<chip>/` 아래 | 내용 |
| --- | --- |
| `include/` | Node 번호, Register Block 번호, Bus View, PLL 설정 struct |
| `node/` | Clock Tree 전체와 Reset을 담은 Constant Table, Node 종류 |
| `mmio/` | Register Offset, Block 주소 |
| `pll/`, `clock/`, `osc/` | PLL, mux·Divider·gate, Oscillator의 Register 제어. Module을 쓰는 Chipset은 Register Bit 정의와 그것을 Module에 넘기는 Table만 둔다 |

Clock API의 파일은 `ckc_`, Reset API의 파일은 `rst_`로 시작한다. Reset의 제어 코드는 `common/core/`와
`common/composite/`에 있고, Chipset은 `include/rst_node.h`(Module 목록)와 `node/rst_target_node.c`(Module마다
Reset Bit와 Clock Mask Bit)만 둔다. Reset Register를 읽은 값이 쓴 값과 다른 Chipset만 `reset/rst_node_reg.c`를 따로 둔다.

공통 제어 코드 `common/composite/ckc_target.c`는 Chipset이 구현한 `ckc_ctrl.h`, `ckc_osc.h`, `ckc_pll.h`의 함수로
Register를 다룬다. Chipset Directory에 공통 파일과 이름이 같은 파일이 있으면 어느 Directory에 있든 그 파일이 공통 파일을 대신한다.
이 구조에 맞지 않는 Chipset은 `<chip>/composite/ckc_target.c`를 직접 두고 `ckc_target.h`와 값을 읽는 공개 API를 구현하면 된다. CMake를
쓰지 않는 Board Build에서도 이때는 공통 파일을 빼야 한다. `host/`에도 같은 규칙을 적용한다.

Module을 쓰는 Chipset은 `drivers/ckc/<chip>/models`에 `model/` 아래의 Directory 이름을 한 줄에 하나씩 적는다.
적힌 Directory만 Build에 들어간다. 같은 이름의 파일은 Chipset, Module, 공통 순서로 먼저 찾은 것을 쓴다. 이런 Chipset은
`host/model/`과 `tests/model/`의 파일도 함께 쓴다.

Chipset마다 다른 PLL 설정은 `drivers/ckc/<chip>/include/ckc_pll_config.h`의 `union ckc_pll_config`에
정의한다. Tool은 이 struct를 직접 알지 못하며, `host/<chip>/ckc_tool_pll.c`의 Field Table을 통해 이름, 범위,
주파수 Formula를 읽는다. JSON 설정의 `"pll"`에 쓰는 이름도 이 표의 Field 이름이다.
