RIOTBASE ?= $(CURDIR)/../../../../..

# Set by the application Makefile to the generator of the femto-container
# package (the image format has to match the interpreter)
ifeq (,$(EMBPF_GENEMBPF))
  $(error "EMBPF_GENEMBPF not set!")
endif

EMBPF_SOURCES ?= $(wildcard $(CURDIR)/*.c)
EMBPF_BINS = $(EMBPF_SOURCES:.c=.bin)
EMBPF_OBJS = $(EMBPF_SOURCES:.c=.o)
EMBPF_LLS  = $(EMBPF_SOURCES:.c=.ll)

CLANG ?= clang
LLC ?= llc

EXTRA_CFLAGS ?= -Os
EXTRA_CFLAGS += -fno-builtin-memcpy -fno-builtin-memset

INC_FLAGS = -nostdinc -isystem $(shell $(CLANG) -print-file-name=include)
EMBPFINCLUDE += -I$(RIOTBASE)/pkg/femto-container/include_vm
ifneq (,$(EMBPF_INCLUDES))
  EMBPFINCLUDE += -I$(EMBPF_INCLUDES)
endif

# The image has to be rebuilt when the generator changes (image format).
EMBPF_GENEMBPF_DEPS = $(EMBPF_GENEMBPF) \
                      $(wildcard $(dir $(EMBPF_GENEMBPF))embpf/*.py)

.PHONY: all clean dump
.SECONDARY: $(EMBPF_LLS) $(EMBPF_OBJS)

all: $(EMBPF_BINS)

clean:
	rm -f $(EMBPF_LLS) $(EMBPF_OBJS) $(EMBPF_BINS)

$(EMBPF_LLS): %.ll: %.c
	$(CLANG) $(INC_FLAGS) $(EMBPFINCLUDE) \
	        -Wno-unused-value -Wno-pointer-sign \
	        -Wno-compare-distinct-pointer-types \
	        -Wno-gnu-variable-sized-type-not-at-end \
	        -Wno-address-of-packed-member -Wno-tautological-compare \
	        -Wno-unknown-warning-option \
	        --target=bpf -emit-llvm -S $(EXTRA_CFLAGS) $< -o $@

# -mcpu=v3 (ALU32 + JMP32). Do not use -mcpu=v2 -mattr=+alu32: LLVM 21
# miscompiles 32-bit compares with it. gen_embpf takes the per-function stack
# sizes from .stack_sizes.
$(EMBPF_OBJS): %.o: %.ll
	$(LLC) -march=bpf -mcpu=v3 -stack-size-section -filetype=obj $< -o $@

$(EMBPF_BINS): %.bin: %.o $(EMBPF_GENEMBPF_DEPS)
	$(EMBPF_GENEMBPF) generate $< $@

DUMP_FILE ?= ../program

dump:
	$(EMBPF_GENEMBPF) dump $(DUMP_FILE).bin
