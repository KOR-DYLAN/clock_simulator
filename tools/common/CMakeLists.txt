# SPDX-License-Identifier: BSD-3-Clause
#
# Helpers shared by the ckc-* tools: node and register block lookup, rate parsing.

add_library(ckc_app STATIC ckc_app.c)
target_include_directories(ckc_app PUBLIC .)
target_link_libraries(ckc_app PUBLIC ckc_tool)
