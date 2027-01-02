# SPDX-License-Identifier: BSD-3-Clause
#
# The board needs include/ and drivers/ only. The driver is split into common/ and one directory per
# chipset. Both of them have a directory for each kind of hardware (pll, mux, div, gate, clock, osc,
# reset), with one below it for a model that has files of its own, and node, ctrl and mmio for what
# all of them need. Every directory is found by itself. Files of the clock API start with ckc_, those
# of the reset API with rst_; the registers below them are shared. A file of the chipset takes the
# place of the file with the same name in common/, in whatever directory it is. A family of chipsets
# may have a directory as well; its files come after those of the chipset and before common/ (see
# options.cmake).

set(_dirs)
set(_include_dirs)
foreach(_part ${CLOCK_TARGET_DIR} ${CLOCK_FAMILY_DIR} common)
    if(IS_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/ckc/${_part}/include)
        list(APPEND _include_dirs ${CMAKE_CURRENT_SOURCE_DIR}/ckc/${_part}/include)
    endif()
    file(GLOB_RECURSE _found CONFIGURE_DEPENDS LIST_DIRECTORIES true
        ${CMAKE_CURRENT_SOURCE_DIR}/ckc/${_part}/*
    )
    foreach(_dir ${_found})
        if(IS_DIRECTORY ${_dir} AND NOT _dir IN_LIST _include_dirs)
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
