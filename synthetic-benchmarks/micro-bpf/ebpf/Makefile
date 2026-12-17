RIOTBASE ?= $(CURDIR)/../../RIOT
EMBPF_GENEMBPF ?= $(CURDIR)/../../external/femto-containers-src/tools/gen_embpf.py

HEAP_SIZE ?= 0

ifeq ($(SCALE_FACTOR), )
  $(error "SCALE_FACTOR not set!")
endif

# Same build as femto-container/ebpf/Makefile, so that both VMs run images
# from the same code generation.
EMBPF_SOURCES ?= $(wildcard $(CURDIR)/*.c)
EMBPF_BINS = $(EMBPF_SOURCES:.c=.bin)
EMBPF_OBJS = $(EMBPF_SOURCES:.c=.o)
EMBPF_LLS  = $(EMBPF_SOURCES:.c=.ll)

CLANG ?= clang
# the llc of the same LLVM as $(CLANG): it reads the IR clang emits
LLC ?= $(shell $(CLANG) -print-prog-name=llc)

# llc rejects BPF frames above the Linux kernel's 512 bytes; rbpf takes the
# frame sizes from the image, so only raise the check.
EMBPF_BPF_STACK_SIZE ?= 8192

EXTRA_CFLAGS ?= -Os
EXTRA_CFLAGS += -fno-builtin-memcpy -fno-builtin-memset \
                -DSCALE_FACTOR=$(SCALE_FACTOR) -DHEAP_SIZE=$(HEAP_SIZE)

INC_FLAGS = -nostdinc -isystem $(shell $(CLANG) -print-file-name=include)
# helpers.h and shared.h are next to the sources
EMBPFINCLUDE += -I$(CURDIR) -I$(RIOTBASE)/pkg/femto-container/include_vm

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

# -mcpu=v3 (ALU32 + JMP32). rbpf has no v4 instructions. gen_embpf takes the
# per-function stack sizes from .stack_sizes.
$(EMBPF_OBJS): %.o: %.ll
	$(LLC) -march=bpf -mcpu=v3 -bpf-stack-size=$(EMBPF_BPF_STACK_SIZE) \
	        -stack-size-section -filetype=obj $< -o $@

$(EMBPF_BINS): %.bin: %.o $(EMBPF_GENEMBPF_DEPS)
	$(EMBPF_GENEMBPF) generate $< $@

DUMP_FILE ?= ../benchmark

dump:
	$(EMBPF_GENEMBPF) dump $(DUMP_FILE).bin
