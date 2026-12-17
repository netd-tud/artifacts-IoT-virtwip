# name of your application
APPLICATION = wamr_benchmark

# Change this to your board if you want to build for a different board
BOARD ?= native

# This has to be the absolute path to the RIOT base directory:
RIOTBASE ?= $(CURDIR)/../RIOT

EXTERNAL_MODULE_DIRS += $(CURDIR)/../custom_modules
USEMODULE += metric_logging

USEPKG += mpaland-printf
USEPKG += wamr
USEMODULE += ztimer_usec

LOG_RUNTIME ?= ON

ifeq ($(LOG_MALLOC), ON)
USEMODULE += malloc_monitor
CFLAGS += -DLOG_MALLOC
endif

ifeq ($(LOG_INTERNALS), ON)
	USEMODULE += stage_logger
	CFLAGS += -DLOG_INTERNALS
endif

# LOG_MEMORY=ON prints stack;heap;riot_stack (see metric_logging.h)
ifeq ($(LOG_MEMORY), ON)
CFLAGS += -DLOG_MEMORY
endif
# WAMR records the interpreter stack high-water mark with memory profiling.
# Always passed: cmake keeps the last value in its cache.
export WAMR_CMAKE_FLAGS += -DWAMR_BUILD_MEMORY_PROFILING=$(if $(filter ON,$(LOG_MEMORY)),1,0)

ifeq ($(LOG_RUNTIME), ON)
	CFLAGS += -DLOG_RUNTIME
endif

# Select which benchmark to compile
BENCHMARK ?= tarfind
BENCHMARK_FILE = $(BENCHMARK).c

BLOBS += benchmark.wasm

# to enable: "DWASM_ENABLE_OPCODE_COUNTER=1"
# go there RIOT/build/pkg/wamr/core/config.h:295

# Comment this out to disable code in RIOT that does safety checking
# which is not needed in a production environment but helps in the
# development process:
DEVELHELP ?= 1
SCALE_FACTOR ?= 1
ITERATIONS ?= 1
HEAP ?= 16384
STACK ?= 8192
INTERPRETER ?= NORMAL

CFLAGS += -DBENCH_ITERATIONS=$(ITERATIONS)

# wamr defines a RIOT_STACK and its internal STACK. Also a heap but that is unused.
RIOT_STACK ?= 4096
STACK ?= 4096
# This is the minimum heap size
HEAP ?= 256

CFLAGS += -DTHREAD_STACKSIZE_MAIN=$(RIOT_STACK)
CFLAGS += -DWAMR_APP_HEAP_SIZE=$(HEAP)
CFLAGS += -DWAMR_APP_STACK_SIZE=$(STACK)

ifeq ($(INTERPRETER),FAST)
	export WAMR_CONFIG=$(realpath ./fast_interpreter_config.cmake)
else ifeq ($(INTERPRETER),NORMAL)
	export WAMR_CONFIG=$(realpath ./normal_interpreter_config.cmake)
else 
	$(error "Unknown INTERPRETER type: $(INTERPRETER). Use FAST or NORMAL.")
endif
# Change this to 0 show compiler invocation lines by default:
QUIET ?= 1

# RIOT_TERMINAL ?= miniterm
#
all: benchmark.wasm

.PHONY: .FORCE

benchmark.wasm: .FORCE
	make -C wasm HEAP=$(HEAP) STACK=$(STACK) SCALE_FACTOR=$(SCALE_FACTOR) BENCHMARK=$(BENCHMARK_FILE) benchmark.wasm
	mv wasm/benchmark.wasm .

include $(RIOTBASE)/Makefile.include

include ../Makefile.include
