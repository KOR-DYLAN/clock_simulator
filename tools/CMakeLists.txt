# SPDX-License-Identifier: BSD-3-Clause

add_subdirectory(sample)

if(CLOCK_TOOLS)
    add_subdirectory(common)
    add_subdirectory(ckc-clkcfg)
    add_subdirectory(ckc-summary)
endif()
