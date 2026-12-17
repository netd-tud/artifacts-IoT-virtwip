# application name
APPLICATION = femto-container_benchmark

# default BOARD environment
BOARD ?= native

# This has to be the absolute path to the RIOT base directory:
RIOTBASE ?= $(CURDIR)/../RIOT

EXTERNAL_MODULE_DIRS += $(CURDIR)/../custom_modules
USEMODULE += metric_logging

# Comment this out to disable code in RIOT that does safety checking
# which is not needed in a production environment but helps in the
# development process:
DEVELHELP ?= 1

LOG_RUNTIME ?= ON

ifeq ($(LOG_MALLOC), ON)
USEMODULE += malloc_monitor
CFLAGS += -DLOG_MALLOC
endif

ifeq ($(LOG_INTERNALS), ON)
$(error Unimplemented!)
USEMODULE += stage_logger
CFLAGS += -DLOG_INTERNALS
endif

# LOG_MEMORY=ON prints stack;heap;riot_stack (see metric_logging.h)
ifeq ($(LOG_MEMORY), ON)
CFLAGS += -DLOG_MEMORY
# femto records the flow stack high-water mark (flow.stack_max)
CFLAGS += -DFEMTO_CONTAINER_STACK_USAGE
endif

ifeq ($(LOG_RUNTIME), ON)
CFLAGS += -DLOG_RUNTIME
endif

ifeq ($(LOG_TRACE), ON)
CFLAGS += -DLOG_TRACE
endif

USEMODULE += ztimer_usec
USEPKG += femto-container
USEPKG += mpaland-printf

BENCHMARK ?= crc_32
BENCHMARK_FILE = $(CURDIR)/ebpf/$(BENCHMARK).c
BENCHMARK_INCLUDES = $(CURDIR)/ebpf
ITERATIONS ?= 1

BLOBS += benchmark.bin
SCALE_FACTOR ?= 1

RIOT_STACK ?= 4096
STACK ?= 512
CALL_DEPTH ?= 8 # default eBPF call depth.

CFLAGS += -DTHREAD_STACKSIZE_MAIN=$(RIOT_STACK)
CFLAGS += -DFEMTO_CONTAINER_STACK_SIZE=$(STACK)
CFLAGS += -DFEMTO_CONTAINER_CALL_DEPTH=$(CALL_DEPTH)
CFLAGS += -DFEMTO_CONTAINER_ENABLE_ALU32
CFLAGS += -DBENCH_ITERATIONS=$(ITERATIONS)
CFLAGS += -DFEMTO_CONTAINER_USER_HELPER
# CFLAGS += -DDEBUG_ASSERT_VERBOSE

all: $(BLOBS)

# Always built from scratch: stale objects (e.g. from an older image format
# or helper header) are never reused.
EBPF_MAKE = $(MAKE) -C $(CURDIR)/ebpf EMBPF_SOURCES=$(BENCHMARK_FILE) \
            BENCHMARK_INCLUDES=$(BENCHMARK_INCLUDES) SCALE_FACTOR=$(SCALE_FACTOR)

.PHONY: benchmark.bin benchmark.o clean-ebpf
benchmark.bin: $(BENCHMARK_FILE)
	$(EBPF_MAKE) clean
	$(EBPF_MAKE) all
	cp $(CURDIR)/ebpf/$(BENCHMARK).bin $(CURDIR)/benchmark.bin
	$(EBPF_MAKE) clean

benchmark.o: $(BENCHMARK_FILE)
	$(EBPF_MAKE) clean
	$(EBPF_MAKE) all
	cp $(CURDIR)/ebpf/$(BENCHMARK).o $(CURDIR)/benchmark.o
	$(EBPF_MAKE) clean

clean-ebpf:
	$(MAKE) -C $(CURDIR)/ebpf clean SCALE_FACTOR=$(SCALE_FACTOR)

dump:
	$(MAKE) -C $(CURDIR)/ebpf dump DUMP_FILE=$(CURDIR)/benchmark

clean: clean-ebpf

include $(RIOTBASE)/Makefile.include

include ../Makefile.include
