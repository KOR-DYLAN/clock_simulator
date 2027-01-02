# SPDX-License-Identifier: BSD-3-Clause

# The directories of drivers/ckc/ with a node list, in upper case
CHIPS       := $(shell ls drivers/ckc/*/include/ckc_node.h 2>/dev/null | cut -d/ -f3 | tr a-z A-Z)
TARGET      ?= $(firstword $(CHIPS))
override TARGET := $(shell echo $(TARGET) | tr a-z A-Z)
BUILD       ?= build/$(TARGET)
BUILD_TYPE  ?= MinSizeRel
TOOL        ?= sample
CMAKE       ?= cmake
CMAKE_FLAGS ?=
V           ?= 0

ifeq ($(V),1)
VERBOSE := --verbose
endif

all: build

help:
	@echo 'make [build]           build the drivers and tools for TARGET into BUILD'
	@echo 'make run TOOL=<name>   build, then run sample, ckc-clkcfg or ckc-summary (ARGS=...)'
	@echo 'make test              build and run the regression tests for TARGET'
	@echo 'make misra             check drivers/ against spec/misra/rules.yaml'
	@echo 'make lib               build the shared libraries of every chip into build/lib/dist'
	@echo 'make clean             remove build/'
	@echo ''
	@echo 'TARGET=<chip>  BUILD_TYPE=Debug|Release|RelWithDebInfo|MinSizeRel  V=1'
	@echo 'CMAKE_FLAGS=-D...      see options.cmake'
	@echo 'chips: $(CHIPS)  (default: $(TARGET))'

config:
	$(CMAKE) -S . -B $(BUILD) -DCLOCK_TARGET=$(TARGET) -DCMAKE_BUILD_TYPE=$(BUILD_TYPE) $(CMAKE_FLAGS)
	@mkdir -p build
	ln -sf $(abspath $(BUILD))/compile_commands.json build/compile_commands.json

build: config
	$(CMAKE) --build $(BUILD) --parallel $(VERBOSE)

run: build
	$(BUILD)/tools/$(TOOL)/$(TOOL) $(ARGS)

test:
	$(CMAKE) -S . -B build/test/$(TARGET) -DCLOCK_TARGET=$(TARGET) -DCMAKE_BUILD_TYPE=$(BUILD_TYPE) \
		-DCLOCK_TESTS=ON $(CMAKE_FLAGS)
	$(CMAKE) --build build/test/$(TARGET) --parallel $(VERBOSE)
	cd build/test/$(TARGET) && ctest --output-on-failure

misra:
	python3 scripts/misra.py $(ARGS)

lib:
	scripts/build-lib.sh --build-type $(BUILD_TYPE)

clean:
	rm -rf build

.PHONY: all help config build run test misra lib clean
