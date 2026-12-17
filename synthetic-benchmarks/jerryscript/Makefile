# application name
APPLICATION = jerryscript_benchmark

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

PROFILE ?= es5.1 # need for the Math module
ERROR_MESSAGES ?= ON
DUMP_BYTECODE ?= OFF

# Jerryscript defines a RIOT_STACK, its own STACK and a HEAP
RIOT_STACK ?= 4096
STACK ?= 5 #KiB
# This is the minimum heap size
HEAP ?= 100 #KiB

CFLAGS += -DTHREAD_STACKSIZE_MAIN=$(RIOT_STACK)
export JERRY_HEAP = $(HEAP)
export JERRY_STACK = $(STACK)

export JERRY_PROFILE = $(PROFILE)
export JERRY_ERROR_MESSAGES = $(ERROR_MESSAGES)
export JERRY_PARSER_DUMP_BYTE_CODE = $(DUMP_BYTECODE)

LOG_RUNTIME ?= ON

ifeq ($(LOG_MALLOC), ON)
USEMODULE += malloc_monitor
CFLAGS += -DLOG_MALLOC
endif

ifeq ($(LOG_INTERNALS), ON)
USEMODULE += stage_logger
CFLAGS += -DLOG_INTERNALS
endif

# LOG_MEMORY=ON prints stack;heap;riot_stack (see metric_logging.h), stack
# and heap in KiB like STACK and HEAP. The heap is the peak of live data: the
# GC runs before every allocation (slow). The stack is the most the engine's
# stack limit check saw.
ifeq ($(LOG_MEMORY), ON)
CFLAGS += -DLOG_MEMORY
export JERRY_MEM_STATS = ON
export JERRY_MEM_GC_BEFORE_EACH_ALLOC = ON
LINKFLAGS += -Wl,--wrap=ecma_get_current_stack_usage
ifeq ($(strip $(STACK)),0)
  $(error "LOG_MEMORY needs a stack limit: STACK must not be 0")
endif
endif

ifeq ($(LOG_RUNTIME), ON)
CFLAGS += -DLOG_RUNTIME
endif

ifeq ($(DUMP_BYTECODE),ON)
CFLAGS += -DDUMP_BYTECODE
endif

# Add the package for Jerryscript
USEPKG += jerryscript
USEPKG += mpaland-printf

# Include ztimer for time measurements
USEMODULE += ztimer_usec
USEMODULE += libc_gettimeofday
# generate .js.h header files of .js files
BENCHMARK ?= tarfind
BENCHMARK_FILE = benchmarks/$(BENCHMARK).js

SCALE_FACTOR ?= 1
ITERATIONS ?= 1

CFLAGS += -DBENCH_ITERATIONS=$(ITERATIONS)

BLOBS += benchmark.js

all: check_config benchmark.js

.PHONY: .FORCE

benchmark.js: .FORCE
	cp $(BENCHMARK_FILE) benchmark.js
	sed -i "s/SCALE_FACTOR = .*/SCALE_FACTOR = $(SCALE_FACTOR);/" benchmark.js
	grep "SCALE_FACTOR =" benchmark.js || true

# rebuild jerryscript if config does not match
check_config: .FORCE
	CONFIG_NAME=.jerry_config_$(BOARD); \
	if [ ! -f $$CONFIG_NAME ] || [ "$$(cat $$CONFIG_NAME)" != "$(HEAP);$(STACK);$(PROFILE);$(ERROR_MESSAGES);$(DUMP_BYTECODE);$(LOG_MEMORY)" ]; then \
		echo "$(HEAP);$(STACK);$(PROFILE);$(ERROR_MESSAGES);$(DUMP_BYTECODE);$(LOG_MEMORY)" > $$CONFIG_NAME; \
		$(MAKE) clean; \
	fi
	@echo "Using JerryScript config: $(HEAP)KiB heap, $(STACK)KiB stack, profile=$(PROFILE), error_messages=$(ERROR_MESSAGES), dump_bytecode=$(DUMP_BYTECODE)"

callgrind: all-valgrind
	valgrind --tool=callgrind $(ELFFILE)

flamegraph: all
	/usr/lib/linux-tools-6.8.0-79/perf record -g -- $(ELFFILE)
	stackcollapse-perf.pl out.perf > out.folded
	flamegraph.pl out.folded > benchmark.svg
	google-chrome benchmark.svg

include $(RIOTBASE)/Makefile.include

include ../Makefile.include
