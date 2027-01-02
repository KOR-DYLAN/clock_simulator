# SPDX-License-Identifier: BSD-3-Clause
#
# The board needs include/ and drivers/ only. A driver is split into common/ and one directory per
# chipset, and both of them by topic: node, pll, ctrl and mmio. A file of the chipset takes the
# place of the file with the same name in common/. A family of chipsets may have a directory as well;
# its files come after those of the chipset and before common/ (see options.cmake).

# clock_add_driver(<name> <topic>...)
function(clock_add_driver name)
    set(_dirs)
    set(_include_dirs)
    foreach(_part ${CLOCK_TARGET_DIR} ${CLOCK_FAMILY_DIR} common)
        if(IS_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/${name}/${_part}/include)
            list(APPEND _include_dirs ${CMAKE_CURRENT_SOURCE_DIR}/${name}/${_part}/include)
        endif()
        foreach(_topic ${ARGN})
            set(_dir ${CMAKE_CURRENT_SOURCE_DIR}/${name}/${_part}/${_topic})
            if(IS_DIRECTORY ${_dir})
                list(APPEND _dirs ${_dir})
            endif()
        endforeach()
    endforeach()

    clock_glob_sources(_sources ${_dirs})
    if(CLOCK_SIMULATION)
        # host/ adds <name>_sim_mmio.c, which keeps the registers in RAM.
        list(FILTER _sources EXCLUDE REGEX "/${name}(_target)?_mmio\\.c$")
    endif()

    add_library(${name} STATIC ${_sources})
    target_include_directories(${name}
        PUBLIC ${PROJECT_SOURCE_DIR}/include ${_include_dirs}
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
