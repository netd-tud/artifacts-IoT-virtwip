APPLICATION = micropython_benchmark

BOARD ?= native

RIOTBASE ?= $(CURDIR)/../RIOT

EXTERNAL_MODULE_DIRS += $(CURDIR)/../custom_modules
USEMODULE += metric_logging

# USEPKG += micropython-local
USEPKG += micropython
USEMODULE += ztimer_usec
USEPKG += mpaland-printf

LOG_RUNTIME ?= ON

ifeq ($(LOG_MALLOC), ON)
USEMODULE += malloc_monitor
CFLAGS += -DLOG_MALLOC
endif

ifeq ($(LOG_INTERNALS), ON)
USEMODULE += stage_logger
SRC += main.c micropython_stlg.c
CFLAGS += -DLOG_INTERNALS
endif

# LOG_MEMORY=ON prints stack;heap;riot_stack (see metric_logging.h). The GC
# collects after every 1 KiB allocated (LOG_MEMORY_GC_THRESHOLD in main.c), so
# the heap is the peak of live data, up to 1 KiB low. MicroPython runs on the
# RIOT stack: no stack of its own.
ifeq ($(LOG_MEMORY), ON)
CFLAGS += -DLOG_MEMORY
# the RIOT stack is measured with DEVELHELP's stack painting
DEVELHELP := 1
LINKFLAGS += -Wl,--wrap=gc_collect
endif

ifeq ($(LOG_RUNTIME), ON)
CFLAGS += -DLOG_RUNTIME
endif

BENCHMARK ?= tarfind
BENCHMARK_FILE = benchmarks/$(BENCHMARK).py
ITERATIONS ?= 1
SCALE_FACTOR ?= 1

BLOBS += benchmark.py

# micropython does not have its own stack but shares one with RIOT.
# It defines a heap.
RIOT_STACK ?= 9192
HEAP ?= 65536

CFLAGS += -DTHREAD_STACKSIZE_MAIN=$(RIOT_STACK)
MP_RIOT_HEAPSIZE = $(HEAP)

# MicroPython needs a larger stack
CFLAGS += -DBENCH_ITERATIONS=$(ITERATIONS)
CFLAGS += -DMICROPY_NLR_SETJMP=1
ifeq ($(BIGINT), ON)
CFLAGS += -DMICROPY_LONGINT_IMPL=MICROPY_LONGINT_IMPL_MPZ
endif

# use miniterm (instead of the default pyterm) in order to support control
# characters (CTRL-D ...)
# RIOT_TERMINAL ?= miniterm

all: benchmark.py

.PHONY: .FORCE

benchmark.py: .FORCE
	cp $(BENCHMARK_FILE) benchmark.py
	sed -i "s/SCALE_FACTOR = .*/SCALE_FACTOR = $(SCALE_FACTOR);/" benchmark.py
	@grep "SCALE_FACTOR =" benchmark.py

include $(RIOTBASE)/Makefile.include

include ../Makefile.include
