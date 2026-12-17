# name of your application
APPLICATION = native_benchmark

# Change this to your board if you want to build for a different board
BOARD ?= native

# This has to be the absolute path to the RIOT base directory:
RIOTBASE ?= $(CURDIR)/../RIOT

EXTERNAL_MODULE_DIRS += $(CURDIR)/../custom_modules
USEMODULE += metric_logging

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
endif

ifeq ($(LOG_RUNTIME), ON)
	CFLAGS += -DLOG_RUNTIME
endif

USEMODULE += ztimer_usec
USEPKG += mpaland-printf

# Select which benchmark to compile
BENCHMARK ?= tarfind
BENCHMARK_FILE = $(BENCHMARK).c

# Include the selected benchmark source file
SRC += main.c benchmarks/$(BENCHMARK_FILE)

# Comment this out to disable code in RIOT that does safety checking
# which is not needed in a production environment but helps in the
# development process:
DEVELHELP ?= 1
ITERATIONS ?= 1
SCALE_FACTOR ?= 1

CFLAGS += -DCONFIG_MAIN_EXIT_ON_RETURN=1
CFLAGS += -DSCALE_FACTOR=$(SCALE_FACTOR)
CFLAGS += -DBENCH_ITERATIONS=$(ITERATIONS)

# native only defines a RIOT_STACK that is also used by the application
RIOT_STACK ?= 4096

CFLAGS += -DTHREAD_STACKSIZE_MAIN=$(RIOT_STACK)

WERROR ?= 0
# Change this to 0 show compiler invocation lines by default:
QUIET ?= 1

include $(RIOTBASE)/Makefile.include

include ../Makefile.include
