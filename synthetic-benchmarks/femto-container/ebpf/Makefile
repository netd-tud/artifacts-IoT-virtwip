RIOTBASE ?= $(CURDIR)/../../RIOT
EMBPF_GENEMBPF ?= $(CURDIR)/../../external/femto-containers-src/tools/gen_embpf.py

HEAP_SIZE ?= 0

ifeq ($(SCALE_FACTOR), )
  $(error "SCALE_FACTOR not set!")
endif

EMBPF_SOURCES ?= $(wildcard $(CURDIR)/*.c)
EMBPF_BINS = $(EMBPF_SOURCES:.c=.bin)
EMBPF_OBJS = $(EMBPF_SOURCES:.c=.o)
EMBPF_LLS  = $(EMBPF_SOURCES:.c=.ll)

CLANG ?= clang
# the llc of the same LLVM as $(CLANG): it reads the IR clang emits
LLC ?= $(shell $(CLANG) -print-prog-name=llc)

# llc rejects BPF frames above the Linux kernel's 512 bytes. femto's limit is
# the flow stack (STACK), so only raise the check: with -mcpu=v3, e.g.
# nettle-sha256 needs a 512-byte frame.
EMBPF_BPF_STACK_SIZE ?= 8192

EXTRA_CFLAGS ?= -Os
EXTRA_CFLAGS += -fno-builtin-memcpy -fno-builtin-memset \
                -DSCALE_FACTOR=$(SCALE_FACTOR) -DHEAP_SIZE=$(HEAP_SIZE)

INC_FLAGS = -nostdinc -isystem $(shell $(CLANG) -print-file-name=include)
EMBPFINCLUDE += -I$(RIOTBASE)/pkg/femto-container/include_vm
ifneq (,$(BENCHMARK_INCLUDES))
  EMBPFINCLUDE += -I$(BENCHMARK_INCLUDES)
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
	$(LLC) -march=bpf -mcpu=v3 -bpf-stack-size=$(EMBPF_BPF_STACK_SIZE) \
	        -stack-size-section -filetype=obj $< -o $@

$(EMBPF_BINS): %.bin: %.o $(EMBPF_GENEMBPF_DEPS)
	$(EMBPF_GENEMBPF) generate $< $@

DUMP_FILE ?= ../benchmark

dump:
	$(EMBPF_GENEMBPF) dump $(DUMP_FILE).bin
