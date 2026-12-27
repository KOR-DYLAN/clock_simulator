# SPDX-License-Identifier: BSD-3-Clause

add_executable(ckc-clkcfg main.c clkcfg_print.c)
target_link_libraries(ckc-clkcfg PRIVATE ckc_app)
