# 드라이버 사용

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

**PLL 재설정:** 칩셋에 따라 PLL을 재설정하는 동안 그 PLL에서 나오는 클럭이 끊깁니다. 이런 칩셋에서는
호출 전에 계속 동작해야 할 클럭을 다른 소스로 옮겨야 합니다. 자세한 조건은 칩셋의 `ckc_node.h`에 있습니다.

## 컴파일 정의

보드 빌드에 드라이버 소스를 직접 넣을 때 쓰는 정의입니다. CMake 빌드에서는 옵션이 대신 설정합니다.

| 정의 | 의미 |
| --- | --- |
| `CONFIG_NODE_NAMES` | 노드 이름과 `ckc_get_name()`, `rst_get_name()`을 포함. 구조체 배치가 달라지므로 모든 소스에 똑같이 정의해야 합니다. |
| `CONFIG_MMIO_ACCESSORS` | 레지스터 접근을 `ckc_mmio_bus_read32()`와 `ckc_mmio_bus_write32()`로 바꿔, 외부에서 구현한 함수를 씁니다. 시뮬레이션에서만 사용합니다. |
| `CONFIG_MMIO_READBACK` | 쓴 값을 다시 읽어 확인하고, 다르면 `-EIO` 반환 |
| `CONFIG_MMIO_FENCE` | 메모리 배리어로 쓸 함수의 이름. GNU 인라인 어셈블러가 없는 컴파일러에서 정의합니다. MSVC 빌드는 CMake가 설정합니다. |
| `CKC_DEFAULT_MMIO_PATH` | 레지스터를 보는 버스. 기본값은 칩셋의 `ckc_mmio_path.h`에 있음 |

## 드라이버 구조

드라이버는 공통 코드(`common/`)와 칩셋별 코드(`<칩셋>/`)로 나누고, 그 안을 다시 기능별로
나눕니다.

| `drivers/ckc/` 아래 | `common/` | `<칩셋>/` |
| --- | --- | --- |
| `include/` | | 노드 번호, 레지스터 블록 번호, 버스 뷰, PLL 설정 구조체 |
| `node/` | 노드 표 조회: 노드, 부모, 레지스터 주소 | 클럭 트리 전체를 담은 상수 표, 노드 종류 |
| `pll/` | PLL 함수 선언 | PLL 공통 순서, PLL 모델별 계산과 레지스터 사양 |
| `ctrl/` | 공개 API, 인자 검사, 잠금, 트리 탐색, 소스와 분주 선택, 주파수 한계 검사 | 소스 선택, 분주기, 게이트, 발진기의 레지스터 제어 |
| `mmio/` | 레지스터 접근, 필드 변경, 완료 대기 | 레지스터 오프셋, 블록 주소 |

`drivers/rst/`도 같은 구조이며 `pll/`이 없고, 제어 코드는 모두 공통이라 `ctrl/`은 `common/`에만 있습니다.

공통 제어 코드 `common/ctrl/ckc_target.c`는 칩셋이 구현한 `ckc_ctrl.h`, `ckc_osc.h`, `ckc_pll.h`의 함수로
레지스터를 다룹니다. 칩셋 디렉터리에 공통 파일과 이름이 같은 파일이 있으면 그 파일이 공통 파일을 대신합니다.
이 구조에 맞지 않는 칩셋은 `<칩셋>/ctrl/ckc_target.c`를 직접 두고 `ckc_target.h`를 구현하면 됩니다. CMake를
쓰지 않는 보드 빌드에서도 이때는 공통 파일을 빼야 합니다. `host/`에도 같은 규칙을 적용합니다.

칩셋마다 다른 PLL 설정은 `drivers/ckc/<칩셋>/include/ckc_pll_config.h`의 `union ckc_pll_config`에
정의합니다. 도구는 이 구조체를 직접 알지 못하며, `host/<칩셋>/ckc_tool_pll.c`의 필드 표를 통해 이름, 범위,
주파수 식을 읽습니다. JSON 설정의 `"pll"`에 쓰는 이름도 이 표의 필드 이름입니다.
