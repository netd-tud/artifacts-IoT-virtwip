PKG_NAME=virtwip
PKG_URL=https://github.com/lwip-tcpip/lwip.git
# lwIP v2.2.1
PKG_VERSION=77dcd25a72509eb83f72b033d219b1d40cd8eb95
PKG_LICENSE=BSD-3-Clause

PKG_SOURCE_LOCAL = $(RIOTBASE)/../lwip

include $(RIOTBASE)/pkg/pkg.mk

# The lwIP configuration is not passed as -D flags: Makefile.include (parsed
# by the application build) generates virtwip_config.h from Makefile.conf,
# which include_shared/lwipopts.h includes on both sides.
VIRTWIP_CONFIG_DIR ?= $(BINDIR)/virtwip_config
VIRTWIP_CONFIG_H ?= $(VIRTWIP_CONFIG_DIR)/virtwip_config.h

# VIRTWIP_VM marks code compiled into the VM image (see lwipopts.h)
VIRTWIP_VM_FLAGS = -DVIRTWIP_VM=1

# Host and VM share structs containing enums: use the host's enum size. RIOT
# builds e.g. Cortex-M with -fshort-enums (enums as small as their values).
VIRTWIP_VM_FLAGS += $(filter -fshort-enums -fno-short-enums,$(CFLAGS))

# Same for the signedness of plain char: clang builds the VM IR for the build
# machine (signed char on x86), while e.g. arm-none-eabi-gcc makes char
# unsigned. Ask the host compiler, honouring explicit -f[no-][un]signed-char.
VIRTWIP_HOST_CHAR_UNSIGNED := $(shell $(CC) $(filter -f%signed-char,$(CFLAGS)) \
	-dM -E -x c /dev/null 2>/dev/null | grep -c __CHAR_UNSIGNED__)
ifeq (1,$(VIRTWIP_HOST_CHAR_UNSIGNED))
  VIRTWIP_VM_FLAGS += -funsigned-char
else
  VIRTWIP_VM_FLAGS += -fsigned-char
endif

VIRTWIP_INCLUDES ?= -I$(PKG_SOURCE_DIR)/src/include
VIRTWIP_INCLUDES += -I$(VIRTWIP_CONFIG_DIR)
VIRTWIP_INCLUDES += -I$(CURDIR)/include_vm
VIRTWIP_INCLUDES += -I$(CURDIR)/include_shared
VIRTWIP_INCLUDES += -I$(RIOTBASE)/pkg/femto-container/include_vm

VIRTWIP_CONTRIB_SRC ?= $(wildcard $(RIOTPKG)/virtwip/contrib_vm/*.c)
VIRTWIP_CONTRIB_SRC += $(wildcard $(RIOTPKG)/virtwip/contrib_vm/icd/*.c)

VIRTWIP_CONTRIB_OBJS := $(subst $(RIOTPKG)/virtwip/contrib_vm, $(PKG_BUILD_DIR), $(VIRTWIP_CONTRIB_SRC))
VIRTWIP_CONTRIB_OBJS := $(VIRTWIP_CONTRIB_OBJS:.c=.ll)

ifneq (,$(filter virtwip_api, $(USEMODULE)))
  VIRTWIP_PKG_SRC += $(wildcard $(PKG_SOURCE_DIR)/src/api/*.c)
endif
ifneq (,$(filter virtwip_core, $(USEMODULE)))
  VIRTWIP_PKG_SRC += $(wildcard $(PKG_SOURCE_DIR)/src/core/*.c)
endif
ifneq (,$(filter virtwip_ipv4, $(USEMODULE)))
  VIRTWIP_PKG_SRC += $(wildcard $(PKG_SOURCE_DIR)/src/core/ipv4/*.c)
endif
ifneq (,$(filter virtwip_ipv6, $(USEMODULE)))
  VIRTWIP_PKG_SRC += $(wildcard $(PKG_SOURCE_DIR)/src/core/ipv6/*.c)
endif
ifneq (,$(filter virtwip_netif, $(USEMODULE)))
  VIRTWIP_PKG_SRC += $(wildcard $(PKG_SOURCE_DIR)/src/netif/*.c)
endif

# slipif requires an sio_* port implementation which does not exist for
# RIOT (SLIP goes through the netdev glue instead): exclude it and guard
# the ICD dispatch cases with VIRTWIP_ENABLE_SLIPIF.
VIRTWIP_PKG_SRC := $(filter-out $(PKG_SOURCE_DIR)/src/netif/slipif.c,$(VIRTWIP_PKG_SRC))

# lwIP's ZEP netif (zepif) is not used (RIOT has socket_zep as netdev) and
# sets a VM function as linkoutput, which only holds host functions here:
# exclude it and guard its ICD dispatch cases with VIRTWIP_ENABLE_ZEPIF.
VIRTWIP_PKG_SRC := $(filter-out $(PKG_SOURCE_DIR)/src/netif/zepif.c,$(VIRTWIP_PKG_SRC))

VIRTWIP_PKG_OBJS := $(subst $(PKG_SOURCE_DIR), $(PKG_BUILD_DIR), $(VIRTWIP_PKG_SRC))
VIRTWIP_PKG_OBJS := $(VIRTWIP_PKG_OBJS:.c=.ll)

EMBPF_GENEMBPF=$(PKGDIRBASE)/femto-container/tools/gen_embpf.py

# Optimization of the VM code (clang). A change needs a clean build: the
# .ll files do not depend on it.
VIRTWIP_VM_OPT ?= -Os

CLANG ?= clang
LLC ?= llc
LLVM_LINK ?= llvm-link-21
OPT ?= opt
XXD ?= xxd

# The VM functions the host finds by name, kept when the image is pruned (see
# lwip.o) and the only ones whose names the image keeps (see lwip.bin): the
# entry points (VIRTWIP_ENTRIES in include/virtwip_entries.h) and
# these. tcpip_thread: sys_thread_new hands the host the name of the thread
# function. __bpf_trap: llc emits calls to it, after the pruning.
VIRTWIP_VM_EXPORTS_EXTRA = tcpip_thread __bpf_trap

.SECONDEXPANSION:

# A failed recipe must not leave a partial target (e.g. virtwip_image.h)
# that looks up to date to the next build
.DELETE_ON_ERROR:

.PHONY: all

# The image as C array for the host build (contrib/vm.c). femto reads .text,
# .rodata and the function table in place, so the array must be aligned to
# FC_IMAGE_ALIGNMENT (16); RIOT's BLOBS mechanism (xxd -i) gives no alignment
# guarantee.
VIRTWIP_IMAGE_DIR ?= $(BINDIR)/virtwip_image

all: $(VIRTWIP_IMAGE_DIR)/virtwip_image.h

# VIRTWIP_VM_MEM_SIZE (.data + .bss of the image, from gen_embpf mem-size)
# sizes the static buffer contrib/vm.c hands to femto, so the VM's memory is
# a symbol in the firmware instead of a malloc().
$(VIRTWIP_IMAGE_DIR)/virtwip_image.h: $(PKG_BUILD_DIR)/lwip.bin | $$(@D)/
	cd $(PKG_BUILD_DIR) && { $(XXD) -i lwip.bin | sed \
		-e 's/^unsigned char /const unsigned char __attribute__((aligned(16))) /' \
		-e 's/^unsigned int /const unsigned int /'; \
		sizes=$$($(EMBPF_GENEMBPF) mem-size lwip.bin) && set -- $$sizes && \
		printf '#define VIRTWIP_VM_MEM_SIZE (%uU) /* .data %u + .bss %u */\n' "$$1" "$$2" "$$3"; \
		} > $@

%/:
	@mkdir -p $@

dump: $(PKG_BUILD_DIR)/lwip.bin
	$(EMBPF_GENEMBPF) -d dump $@

# Also rebuilt when the generator changes: femto rejects an image of another
# format version (FC_IMAGE_VERSION). --names: the image keeps only the names
# the host looks up (exports.txt), the other functions get an empty name.
$(PKG_BUILD_DIR)/lwip.bin: $(PKG_BUILD_DIR)/lwip.o $(PKG_BUILD_DIR)/exports.txt \
                           $(EMBPF_GENEMBPF) \
                           $(wildcard $(dir $(EMBPF_GENEMBPF))embpf/*.py)
	$(EMBPF_GENEMBPF) -d generate --names $(PKG_BUILD_DIR)/exports.txt $< $@

# The names of exports.txt, one per line: the entry points, expanded by the
# preprocessor from VIRTWIP_ENTRIES, and VIRTWIP_VM_EXPORTS_EXTRA. No entry
# point found is an error: an empty list would prune the whole image.
$(PKG_BUILD_DIR)/exports.txt: $(RIOTPKG)/virtwip/include/virtwip_entries.h | $$(@D)/
	entries=$$(printf '#include "virtwip_entries.h"\nVIRTWIP_ENTRIES(VIRTWIP_KEEP)\n' | \
		$(CLANG) -E -P -x c -I$(dir $<) \
			'-DVIRTWIP_KEEP(id, name)=VIRTWIP_KEPT_ ## name' - | \
		grep -o 'VIRTWIP_KEPT_[A-Za-z0-9_]*' | sed 's/^VIRTWIP_KEPT_//') && \
	if [ -z "$$entries" ]; then \
		echo "$<: no entry points in VIRTWIP_ENTRIES" >&2; exit 1; \
	fi && \
	printf '%s\n' $$entries $(VIRTWIP_VM_EXPORTS_EXTRA) > $@

# llvm-link joins the .ll files of all sources; opt then makes every function
# not in exports.txt internal and removes those no kept function reaches
# (dead code: the firmware's --gc-sections cannot look into the image array).
# -mcpu=v3 (ALU32 + JMP32). Do not use -mcpu=v2 -mattr=+alu32: LLVM 21 then
# zero-extends 32-bit values (w2 = w0) and compares them against
# sign-extended 64-bit immediates (if r2 == -1), which is never true.
$(PKG_BUILD_DIR)/lwip.o: $(VIRTWIP_PKG_OBJS) $(VIRTWIP_CONTRIB_OBJS) \
                         $(PKG_BUILD_DIR)/exports.txt
	$(LLVM_LINK) $(filter %.ll,$^) -o $(PKG_BUILD_DIR)/combined.ll
	$(OPT) $(PKG_BUILD_DIR)/combined.ll -passes=internalize,globaldce \
		-internalize-public-api-file=$(PKG_BUILD_DIR)/exports.txt \
		-o $(PKG_BUILD_DIR)/pruned.bc
	$(LLC) $(PKG_BUILD_DIR)/pruned.bc -march=bpf -mcpu=v3 -mattr=+alu32 \
		-filetype=obj -stack-size-section -o $@

$(PKG_BUILD_DIR)/%.ll: $(PKG_SOURCE_DIR)/%.c $(VIRTWIP_CONFIG_H) | $$(@D)/
	$(CLANG) -nostdinc -isystem `$(CLANG) -print-file-name=include` \
		-Wno-unused-value -Wno-pointer-sign -g3\
		-Wno-compare-distinct-pointer-types \
		-Wno-gnu-variable-sized-type-not-at-end \
		-Wno-address-of-packed-member -Wno-tautological-compare \
		-Wno-unknown-warning-option -fstack-size-section \
		-fno-builtin \
		$(VIRTWIP_VM_FLAGS) \
		$(VIRTWIP_INCLUDES) \
		$(VIRTWIP_VM_OPT) -emit-llvm -c $< -o $@

$(PKG_BUILD_DIR)/%.ll: $(RIOTPKG)/virtwip/contrib_vm/%.c $(VIRTWIP_CONFIG_H) | $$(@D)/
	$(CLANG) -nostdinc -isystem `$(CLANG) -print-file-name=include` \
		-Wno-unused-value -Wno-pointer-sign -g3\
		-Wno-compare-distinct-pointer-types \
		-Wno-gnu-variable-sized-type-not-at-end \
		-Wno-address-of-packed-member -Wno-tautological-compare \
		-Wno-unknown-warning-option -fstack-size-section \
		-fno-builtin \
		$(VIRTWIP_VM_FLAGS) \
		$(VIRTWIP_INCLUDES) \
		$(VIRTWIP_VM_OPT) -emit-llvm -c $< -o $@



