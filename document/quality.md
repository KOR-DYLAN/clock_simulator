# Test와 코드 규칙

```sh
make test TARGET=<chip>    # Regression Test
make misra                 # MISRA C 검사
```

## Test

`tests/<chip>/test_ckc.c`는 Driver를 RAM Register로 실행해 반환값과 Register 상태를 확인한다. Lock
함수가 Register를 바꿀 때마다 불리는 점을 이용해 전환 도중의 주파수도 확인한다.

Register가 쓴 값만 저장하는 RAM이면 상태 대기는 항상 바로 성공한다. 번호로 고르는 Register나 상태 Bit가
있는 Chipset은 `host/<chip>/ckc_sim_model.c`에 Register Model을 둘 수 있다. 이때는 Model이 보여 주는 상태로
대기의 성공 여부가 정해지고, Model은 Datasheet의 순서와 주파수 한계를 어긴 접근을 기록한다. Test는
`ckc_sim_take_fault()`로 그 기록을 확인한다. Model이 있는 Block에는 Register Dump 파일을 읽어들일 수
없다.

`tests/<chip>/test_ckc_tool.c`가 있으면 Tool API도 확인한다. `ckc-clkcfg`가 출력하는 Register
값을 power-on 상태의 Model에 다시 써서 같은 주파수가 나오는지 본다.

`tests/<chip>/test_ckc_timeout.c`는 `ckc_sim.h`의 Hook으로
원하는 대기를 Timeout으로 만들어 PLL Lock 실패와 BUSY 지속을 확인한다. `tests/test_ckc_poll.c`는 Board에서
쓰는 대기 함수를 따로 확인한다.

`tests/test_ckc_trace.c`는 모든 Clock과 Module에서 Trace를 확인한다. 모든 Register 접근이 실행되기 전에 출력되는지, Flag가
0이면 Trace가 없을 때와 접근 순서가 같은지 본다.

`tests/test_clk_sim.c`는 `clk_sim` Library가 알려 주는 제어 종류, 주파수 범위, Parameter가 실제로 설정할 수 있는 것과 같은지
모든 Node에서 확인한다.

`tests/test_summary_json.c`는 `ckc-summary`의 JSON 읽기와 주파수 String 해석을 확인한다.

`tests/test_rst.c`는 Reset과 Clock Mask의 공통 Test다. 모든 Reset과 Mask가 서로 영향을 주지 않는지 확인하고,
`tests/<chip>/test_rst_samples.h`에 적은 Node는 Register 위치와 Polarity까지 확인한다. Register Block을
추가하면 이 표에도 Node를 하나 이상 추가해야 한다. Clock Mask가 있는 Chipset은 `RST_HAS_CLOCKS`를 정의하고
`rst_clock_samples[]`에 같은 형식으로 적는다. Reset 해제에 시간이 걸리는 Node가 있는 Chipset은 같은
파일에 `RST_SLOW_SAMPLE`을 정의해 해제 대기의 Timeout도 확인한다.

## MISRA C

`drivers/`와 `drivers/`가 쓰는 `include/`는 MISRA C:2012에 개정 1~4를 더한 규칙을 따른다. 규칙마다 분류, 검사
방법, 예외를 `spec/misra/rules.yaml`에 적었다. 규칙 원문은 저작권이 있어 짧은 설명만 있다.

`make misra`는 Cppcheck(`misra.py` Addon)와 GCC, Clang의 경고를 규칙 번호로 모으고, Addon이 느슨하게 보는
규칙은 `scripts/misra.py`가 직접 검사한다. 예외에 없는 위반이 하나라도 있으면 실패한다.
`make misra ARGS="-v sama7g5"`는 한 Chip만 검사하면서 예외로 처리한 곳도 보여 준다. Cppcheck, GCC, PyYAML이
필요하고 Clang은 있으면 쓴다.

- `return`은 함수마다 하나이며 마지막에 둔다(15.5). 결과는 `ret` 같은 변수 하나에 담고, 검사는
  `if ... else if ... else`로 잇는다.
- Loop 하나에는 `break`와 `continue`를 합쳐 하나까지만 쓴다. `break`만 세는 15.4보다 엄격하다. `goto`는 쓰지
  않는다(15.1).
- 예외는 `deviations`에 규칙, 파일, 이유가 있다. Register 접근과 Barrier의 Assembler, Constant Table의 enum을
  1 Byte로 저장한 것 등이다.
- 무료 Tool이 판정하지 못하는 규칙은 `check: review`로 표시했다. 코드를 바꾸면 읽어서 확인해야 한다.

이 검사는 자체 점검이며 MISRA 준수 인증이 아니다.

## Coding Style

Linux Kernel Style을 따르되 들여쓰기는 공백 4칸, 줄 길이는 100자다. `.clang-format`에 설정이
있다. Node Table과 Register 정의는 열을 맞춰 두었으므로 일괄 Format에서 제외한다.
