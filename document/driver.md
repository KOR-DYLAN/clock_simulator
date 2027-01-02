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

**Reset과 Clock Mask:** `rst.h`의 Node는 Module 하나다. Software Reset은 `rst_set_state()`, Module로 들어가는 Bus
Clock을 막는 Mask는 `rst_set_clock()`으로 바꾼다. 둘 중 하나만 있는 Module도 있으며, 없는 쪽을 부르면 `-ENOENT`를
반환한다. 주파수를 바꾸거나 Peripheral Clock을 켜고 끄는 함수는 `ckc.h`에 있다.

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

## Compile Definition

Board Build에 Driver의 Source Code를 직접 넣을 때 쓰는 정의다. CMake Build에서는 Option이 대신 설정한다.

| 정의 | 의미 |
| --- | --- |
| `CONFIG_NODE_NAMES` | Node 이름과 `ckc_get_name()`, `rst_get_name()`을 포함. struct Layout이 달라지므로 모든 Source File에 똑같이 정의해야 한다. |
| `CONFIG_MMIO_ACCESSORS` | Register 접근을 `ckc_mmio_bus_read32()`와 `ckc_mmio_bus_write32()`로 바꿔, 외부에서 구현한 함수를 쓴다. Simulation에서만 사용한다. |
| `CONFIG_MMIO_READBACK` | 쓴 값을 다시 읽어 확인하고, 다르면 `-EIO` 반환 |
| `CONFIG_MMIO_FENCE` | Memory Barrier로 쓸 함수의 이름. GNU Inline Assembler가 없는 Compiler에서 정의한다. MSVC Build는 CMake가 설정한다. |
| `CKC_DEFAULT_MMIO_PATH` | Register를 보는 Bus. 기본값은 Chipset의 `ckc_mmio_path.h`에 있음 |

## Driver 구조

Driver는 공통 코드(`common/`)와 Chipset별 코드(`<chip>/`)로 나누고, 그 안을 다시 하드웨어 종류별로
나눈다. 없는 종류의 Directory는 만들지 않는다.

| `drivers/ckc/` 아래 | `common/` | `<chip>/` |
| --- | --- | --- |
| `include/` | | Node 번호, Register Block 번호, Bus View, PLL 설정 struct |
| `node/` | Node Table 조회: Node, Parent, Register 주소 | Clock Tree 전체를 담은 Constant Table, Node 종류 |
| `pll/` | PLL 함수 선언 | PLL 공통 순서, 계산과 Register 사양. PLL Model이 여러 개면 `pll/<model>/`로 나눈다 |
| `mux/`, `div/`, `gate/` | | Source 선택, Divider, gate를 따로 다루는 코드 |
| `clock/` | mux, Divider, gate가 합쳐진 Clock의 함수 선언, Source와 Divider 선택, 주파수 한계 검사 | 그런 Clock의 Register 제어와 변경 순서 |
| `osc/` | Oscillator 함수 선언 | Oscillator와 Clock Input |
| `reset/` | Reset과 Clock Mask의 제어 | 읽은 값이 쓴 값과 다른 Reset Register |
| `ctrl/` | 공개 API, Argument 검사, Lock, Tree 탐색, 주파수 요청 | |
| `mmio/` | Register 접근, Field 변경, 완료 대기 | Register Offset, Block 주소 |

Clock API의 파일은 `ckc_`, Reset API의 파일은 `rst_`로 시작한다. Reset의 제어 코드는 모두 `common/reset/`에 있고,
Chipset은 `include/rst_node.h`(Module 목록)와 `node/rst_target_node.c`(Module마다 Reset Bit와 Clock Mask Bit)만 둔다. Reset Register를 읽은 값이 쓴 값과 다른
Chipset만 `reset/rst_node_reg.c`를 따로 둔다.

공통 제어 코드 `common/ctrl/ckc_target.c`는 Chipset이 구현한 `ckc_ctrl.h`, `ckc_osc.h`, `ckc_pll.h`의 함수로
Register를 다룬다. Chipset Directory에 공통 파일과 이름이 같은 파일이 있으면 어느 Directory에 있든 그 파일이 공통 파일을 대신한다.
이 구조에 맞지 않는 Chipset은 `<chip>/ctrl/ckc_target.c`를 직접 두고 `ckc_target.h`를 구현하면 된다. CMake를
쓰지 않는 Board Build에서도 이때는 공통 파일을 빼야 한다. `host/`에도 같은 규칙을 적용한다.

Clock Controller가 비슷한 Chipset끼리는 코드를 함께 쓸 수 있다. 공유 코드를 `drivers/ckc/<family>/`에 같은 구조로 두고,
Chipset의 `drivers/ckc/<chip>/family` 파일에 그 Directory 이름을 적는다. 파일은 Chipset, family, 공통 순서로 찾으며
`host/<family>/`와 `tests/<family>/`에도 같은 규칙을 적용한다.

Chipset마다 다른 PLL 설정은 `drivers/ckc/<chip>/include/ckc_pll_config.h`의 `union ckc_pll_config`에
정의한다. Tool은 이 struct를 직접 알지 못하며, `host/<chip>/ckc_tool_pll.c`의 Field Table을 통해 이름, 범위,
주파수 Formula를 읽는다. JSON 설정의 `"pll"`에 쓰는 이름도 이 표의 Field 이름이다.
