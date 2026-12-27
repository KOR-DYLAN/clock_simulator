# SPDX-License-Identifier: BSD-3-Clause
#
# The board needs include/ and drivers/ only. A driver is split into common/ and one directory per
# chipset, and both of them by topic: node, pll, ctrl and mmio.

# clock_add_driver(<name> <topic>...)
function(clock_add_driver name)
    set(_dirs)
    set(_globs)
    foreach(_topic ${ARGN})
        foreach(_part common ${CLOCK_TARGET_DIR})
            set(_dir ${CMAKE_CURRENT_SOURCE_DIR}/${name}/${_part}/${_topic})
            if(IS_DIRECTORY ${_dir})
                list(APPEND _dirs ${_dir})
                list(APPEND _globs ${_dir}/*.c)
            endif()
        endforeach()
    endforeach()

    file(GLOB _sources CONFIGURE_DEPENDS ${_globs})
    if(CLOCK_SIMULATION)
        # host/ adds <name>_sim_mmio.c, which keeps the registers in RAM.
        list(FILTER _sources EXCLUDE REGEX "/${name}(_target)?_mmio\\.c$")
    endif()

    add_library(${name} STATIC ${_sources})
    target_include_directories(${name}
        PUBLIC ${PROJECT_SOURCE_DIR}/include ${name}/${CLOCK_TARGET_DIR}/include
        PRIVATE ${_dirs}
    )
    target_compile_definitions(${name}
        PUBLIC
            $<$<BOOL:${CLOCK_NODE_NAMES}>:CONFIG_NODE_NAMES>
            $<$<BOOL:${CLOCK_SIMULATION}>:CONFIG_MMIO_ACCESSORS>
        PRIVATE $<$<BOOL:${CLOCK_MMIO_READBACK}>:CONFIG_MMIO_READBACK>
    )
endfunction()

clock_add_driver(ckc node pll ctrl mmio)
clock_add_driver(rst node ctrl mmio)
