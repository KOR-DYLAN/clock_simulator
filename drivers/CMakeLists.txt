# SPDX-License-Identifier: BSD-3-Clause
#
# The board needs include/ and drivers/ only. The driver is split into common/ and one directory per
# chipset, and both of them by topic: node, pll, ctrl and mmio. Files of the clock API start with
# ckc_, those of the reset API with rst_; the registers below them are shared. A file of the chipset
# takes the place of the file with the same name in common/. A family of chipsets may have a
# directory as well; its files come after those of the chipset and before common/ (see options.cmake).

set(_dirs)
set(_include_dirs)
foreach(_part ${CLOCK_TARGET_DIR} ${CLOCK_FAMILY_DIR} common)
    if(IS_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/ckc/${_part}/include)
        list(APPEND _include_dirs ${CMAKE_CURRENT_SOURCE_DIR}/ckc/${_part}/include)
    endif()
    foreach(_topic node pll ctrl mmio)
        set(_dir ${CMAKE_CURRENT_SOURCE_DIR}/ckc/${_part}/${_topic})
        if(IS_DIRECTORY ${_dir})
            list(APPEND _dirs ${_dir})
        endif()
    endforeach()
endforeach()

clock_glob_sources(_sources ${_dirs})
if(CLOCK_SIMULATION)
    # host/ adds ckc_sim_mmio.c, which keeps the registers in RAM.
    list(FILTER _sources EXCLUDE REGEX "/ckc(_target)?_mmio\\.c$")
endif()

add_library(ckc STATIC ${_sources})
target_include_directories(ckc
    PUBLIC ${PROJECT_SOURCE_DIR}/include ${_include_dirs}
    PRIVATE ${_dirs}
)
target_compile_definitions(ckc
    PUBLIC
        $<$<BOOL:${CLOCK_NODE_NAMES}>:CONFIG_NODE_NAMES>
        $<$<BOOL:${CLOCK_SIMULATION}>:CONFIG_MMIO_ACCESSORS>
    PRIVATE $<$<BOOL:${CLOCK_MMIO_READBACK}>:CONFIG_MMIO_READBACK>
)
