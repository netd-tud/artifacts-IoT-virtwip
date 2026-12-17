# application name
APPLICATION = femto_example

# default BOARD environment
BOARD ?= native

# This has to be the absolute path to the RIOT base directory:
RIOTBASE ?= $(CURDIR)/../../../../

# Comment this out to disable code in RIOT that does safety checking
# which is not needed in a production environment but helps in the
# development process:
DEVELHELP ?= 1

ifeq ($(PROGRAM), )
$(error Specify a program to run!)
endif

USEMODULE += ztimer_usec
USEMODULE += ztimer_msec
USEPKG += femto-container
USEPKG += mpaland-printf

PROGRAM_FILE = $(CURDIR)/programs/$(PROGRAM).c
PROGRAM_INCLUDES = $(CURDIR)/programs
ITERATIONS ?= 1

BLOBS += program.bin

RIOT_STACK ?= 9192
STACK ?= 1024
CALL_DEPTH ?= 8 # default eBPF call depth.

CFLAGS += -DTHREAD_STACKSIZE_MAIN=$(RIOT_STACK)
CFLAGS += -DFEMTO_CONTAINER_STACK_SIZE=$(STACK)
CFLAGS += -DFEMTO_CONTAINER_CALL_DEPTH=$(CALL_DEPTH)
CFLAGS += -DFEMTO_CONTAINER_ENABLE_ALU32
CFLAGS += -DFEMTO_CONTAINER_USER_HELPER
CFLAGS += -DDEBUG_ASSERT_VERBOSE
CFLAGS += -DFEMTO_CONTAINER_PRETTY_ERROR

all: $(BLOBS)

# The image has to be built by the generator of the femto-container package,
# so prepare the package first.
EMBPF_GENEMBPF = $(PKGDIRBASE)/femto-container/tools/gen_embpf.py

.PHONY: program.bin clean-ebpf dump
program.bin: $(PROGRAM_FILE) pkg-prepare
	$(MAKE) -C $(CURDIR)/programs all EMBPF_SOURCES=$(PROGRAM_FILE) \
	        EMBPF_INCLUDES=$(PROGRAM_INCLUDES) EMBPF_GENEMBPF=$(EMBPF_GENEMBPF)
	cp $(CURDIR)/programs/$(PROGRAM).bin $(CURDIR)/program.bin
	rm -f $(CURDIR)/programs/*.bin $(CURDIR)/programs/*.o $(CURDIR)/programs/*.ll

clean-ebpf:
	$(MAKE) -C $(CURDIR)/programs clean EMBPF_GENEMBPF=$(EMBPF_GENEMBPF)
	rm -f $(CURDIR)/program.bin

dump:
	$(MAKE) -C $(CURDIR)/programs dump DUMP_FILE=$(CURDIR)/program \
	        EMBPF_GENEMBPF=$(EMBPF_GENEMBPF)

clean: clean-ebpf

include $(RIOTBASE)/Makefile.include
