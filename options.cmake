# SPDX-License-Identifier: BSD-3-Clause
#
# Build options, included before project().

# The chips are the directories of drivers/ckc/ with a node list, in upper case. The same directory
# name is used in drivers/rst/, host/, tests/ and tools/ckc-summary/examples/.
file(GLOB _dirs RELATIVE ${CMAKE_CURRENT_LIST_DIR}/drivers/ckc
    ${CMAKE_CURRENT_LIST_DIR}/drivers/ckc/*/include/ckc_node.h)
set(CLOCK_TARGETS)
foreach(_dir ${_dirs})
    get_filename_component(_dir ${_dir} DIRECTORY)
    get_filename_component(_dir ${_dir} DIRECTORY)
    string(TOUPPER ${_dir} _dir)
    list(APPEND CLOCK_TARGETS ${_dir})
endforeach()
if(NOT CLOCK_TARGETS)
    message(FATAL_ERROR "There is no chip in drivers/ckc/")
endif()

# No default: the chip must be selected with -DCLOCK_TARGET=<chip>.
set(CLOCK_TARGET "" CACHE STRING "Chip to build for")
set_property(CACHE CLOCK_TARGET PROPERTY STRINGS ${CLOCK_TARGETS})

string(TOUPPER "${CLOCK_TARGET}" CLOCK_TARGET)
if(NOT CLOCK_TARGET IN_LIST CLOCK_TARGETS)
    message(FATAL_ERROR "CLOCK_TARGET='${CLOCK_TARGET}' is invalid. Select one of: ${CLOCK_TARGETS}")
endif()
string(TOLOWER "${CLOCK_TARGET}" CLOCK_TARGET_DIR)

# A chip that shares code with others like it names their directory in drivers/ckc/<chip>/family.
# That directory comes between the one of the chip and common/, here and in host/ and tests/.
set(CLOCK_FAMILY_DIR)
if(EXISTS ${CMAKE_CURRENT_LIST_DIR}/drivers/ckc/${CLOCK_TARGET_DIR}/family)
    file(STRINGS ${CMAKE_CURRENT_LIST_DIR}/drivers/ckc/${CLOCK_TARGET_DIR}/family CLOCK_FAMILY_DIR)
endif()

option(CLOCK_SIMULATION       "Keep the registers in RAM instead of using the bus addresses" ON)
option(CLOCK_TOOLS            "Build the tool API and the programs in tools/"                ON)
option(CLOCK_SHARED_LIB       "Build the shared library in clk_sim/"                         OFF)
option(CLOCK_NODE_NAMES       "Keep the node names in the image"                             ON)
option(CLOCK_MMIO_READBACK    "Read every register back after a write"                       OFF)
option(CLOCK_TESTS            "Build the regression tests in tests/"                         OFF)
option(CLOCK_STACK_USAGE      "Compile with -fstack-usage (GCC)"                             OFF)
option(CLOCK_SANITIZE_ADDRESS "Compile with -fsanitize=address"                              OFF)

if(CLOCK_TOOLS AND NOT CLOCK_NODE_NAMES)
    message(FATAL_ERROR "CLOCK_TOOLS needs CLOCK_NODE_NAMES=ON")
endif()
if(CLOCK_TESTS AND NOT CLOCK_SIMULATION)
    message(FATAL_ERROR "CLOCK_TESTS needs CLOCK_SIMULATION=ON")
endif()
if(CLOCK_SHARED_LIB AND NOT (CLOCK_SIMULATION AND CLOCK_TOOLS))
    message(FATAL_ERROR "CLOCK_SHARED_LIB needs CLOCK_SIMULATION=ON and CLOCK_TOOLS=ON")
endif()
