# name of your application
APPLICATION = micro-bpf_benchmark

# TODO: Fix bug in docker image
# BOARD_BLACKLIST := native32 native64 native

# The name of crate (as per Cargo.toml package name, but with '-' replaced with '_')
#
# The presence of this triggers building Rust code contained in this
# application in addition to any C code.
APPLICATION_RUST_MODULE = micro_bpf

# If no BOARD is found in the environment, use this default:
BOARD ?= native

# This has to be the absolute path to the RIOT base directory:
RIOTBASE ?= $(CURDIR)/../RIOT

# Basic networking, and gcoap
USEMODULE += ztimer
USEMODULE += ztimer_usec

USEMODULE += random
USEMODULE += memarray

USEPKG += mpaland-printf

SCALE_FACTOR ?= 1
LOG_RUNTIME ?= ON

ifeq ($(LOG_MALLOC), ON)
USEMODULE += malloc_monitor
CARGO_OPTIONS += --features log_malloc
endif

ifeq ($(LOG_INTERNALS), ON)
$(error Unimplemented!)
USEMODULE += stage_logger
endif

# LOG_MEMORY=ON prints stack;heap;riot_stack (see metric_logging.h)
ifeq ($(LOG_MEMORY), ON)
EXTERNAL_MODULE_DIRS += $(CURDIR)/../custom_modules
USEMODULE += metric_logging
CFLAGS += -DLOG_MEMORY
CARGO_OPTIONS += --features log_memory
endif

ifeq ($(LOG_RUNTIME), ON)
CARGO_OPTIONS += --features log_runtime
endif

FEATURES_REQUIRED += rust_target

BENCHMARK ?= crc_32
BENCHMARK_FILE = $(CURDIR)/ebpf/$(BENCHMARK).c
ITERATIONS ?= 5
ENABLE_JIT ?= 0
export ITERATIONS

# eBPF stack in bytes, shared by all frames, allocated on the heap for every
# execution (default: rbpf's 12 frames of 512 bytes)
STACK ?= 6144
export STACK

# Comment this out to disable code in RIOT that does safety checking
# which is not needed in a production environment but helps in the
# development process:
DEVELHELP ?= 1

CARGO_OPTIONS += $(if $(filter 1, $(ENABLE_JIT)), --features jit)

BINARY_FILE = $(if $(filter 1, $(ENABLE_JIT)), benchmark.o, benchmark.bin)

# The JIT executes code from RAM
ifeq ($(ENABLE_JIT), 1)
DISABLE_MODULE += mpu_stack_guard
FEATURES_BLACKLIST += cortexm_mpu
endif

all: $(BINARY_FILE)

CARGO_PROFILE = release

# Always built from scratch: stale IR and objects are never reused.
EBPF_MAKE = $(MAKE) -C $(CURDIR)/ebpf EMBPF_SOURCES=$(BENCHMARK_FILE) \
            HEAP_SIZE=$(HEAP_SIZE) SCALE_FACTOR=$(SCALE_FACTOR)

.PHONY: benchmark.o benchmark.bin

benchmark.bin: $(BENCHMARK_FILE)
	$(EBPF_MAKE) clean
	$(EBPF_MAKE) all
	cp $(CURDIR)/ebpf/$(BENCHMARK).bin $(CURDIR)/benchmark.bin
	cp $(CURDIR)/ebpf/$(BENCHMARK).o $(CURDIR)/benchmark.o
	$(EBPF_MAKE) clean

benchmark.o: $(BENCHMARK_FILE)
	$(EBPF_MAKE) clean
	$(EBPF_MAKE) all
	cp $(CURDIR)/ebpf/$(BENCHMARK).o $(CURDIR)/benchmark.o
	$(EBPF_MAKE) clean

dump: benchmark.bin
	$(MAKE) -C $(CURDIR)/ebpf dump

# Change this to 0 show compiler invocation lines by default:
QUIET ?= 1

# stack of the main thread, the interpreter runs on it (eBPF stack: STACK)
RIOT_STACK ?= 4096

CFLAGS += -DTHREAD_STACKSIZE_MAIN=$(RIOT_STACK)

include $(RIOTBASE)/Makefile.include
include ../Makefile.include
