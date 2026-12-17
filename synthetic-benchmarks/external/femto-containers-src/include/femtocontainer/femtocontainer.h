/*
 * Copyright (C) 2021 Inria
 * Copyright (C) 2021 Koen Zandberg <koen@bergzand.net>
 *
 * This file is subject to the terms and conditions of the GNU Lesser
 * General Public License v2.1. See the file LICENSE in the top level
 * directory for more details.
 */

#ifndef FEMTOCONTAINER_H
#define FEMTOCONTAINER_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#include "mutex.h"
#include "irq.h"

#include "femtocontainer/instruction.h"
#include "femtocontainer/config.h"

#ifdef __cplusplus
extern "C" {
#endif
#define FC_STACK_SIZE  512

#define RBPF_MAGIC_NO 0x6d425046 /**< Magic header number: "mBPF" */
/** The image starts with these 4 bytes (gen_embpf), compare with memcmp():
 * RBPF_MAGIC_NO spells them big-endian and does not match a little-endian
 * uint32_t read of the header */
#define FC_IMAGE_MAGIC      "mBPF"

/** Image format version, written by gen_embpf (EmBPFHeader.VERSION).
 * 1: 32-bit name/text offsets in the function table
 * 2: an eBPF-to-eBPF call carries the callee's function table index in its
 *    offset field (unsigned), see f12r_verify_preflight() */
#define FC_IMAGE_VERSION    (2)

/** Alignment of the image and of the .data/.bss buffer (mutable_data).
 * gen_embpf starts every section on a multiple of it (SECTION_ALIGNMENT),
 * and compiled code relies on its objects' alignment, so both must be
 * aligned to it: an image or buffer that is only 8-byte aligned can shift
 * 16-byte aligned objects by 8 bytes. */
#define FC_IMAGE_ALIGNMENT  (16)

typedef struct __attribute__((packed)) {
    uint32_t magic;            /**< Magic number */
    uint32_t version;          /**< Image format version, see FC_IMAGE_VERSION */
    uint32_t flags;
    uint32_t data_len;         /**< Length of the data section */
    uint32_t bss_len;          /**< Lenght of the bss section */
    uint32_t rodata_len;       /**< Length of the rodata section */
    uint32_t text_len;         /**< Length of the text section */
    uint16_t function_count;   /**< Number of functions available */
    uint16_t relocation_count; /**< Number of relocations that need to be applied */
} f12r_header_t;

typedef struct __attribute__((packed)) {
    uint32_t name_offset; /**< Offset in the rodata for the name */
    uint16_t flags;       /**< Flags for this function */
    uint32_t text_offset; /**< Location in the text section where the function starts */
    uint16_t stack_size;  /**< Maximum stack size needed for this function */
} f12r_function_t;

typedef struct __attribute__((packed)) {
    uint8_t change_section;
    int32_t change_offset;
    uint8_t target_section;
    int32_t target_offset;
} f12r_relocation_t;

enum {
    FC_OK = 0,
    FC_ILLEGAL_INSTRUCTION = -1,
    FC_ILLEGAL_MEM         = -2,
    FC_ILLEGAL_JUMP        = -3,
    FC_ILLEGAL_CALL        = -4,
    FC_ILLEGAL_LEN         = -5,
    FC_ILLEGAL_REGISTER    = -6,
    FC_ILLEGAL_ENTRY_POINT = -7,
    FC_ILLEGAL_DIV         = -8,
    FC_OUT_OF_STACK        = -9,
    FC_OUT_OF_BRANCHES     = -10,
    FC_CALL_DEPTH_LIMIT    = -11,
    FC_NO_RETURN           = -12,
    FC_MISSING_PREFLIGHT   = -13,
    FC_ABORT               = -14,
    FC_IRQ_DISABLED        = -15,
    FC_ILLEGAL_IMAGE       = -16, /**< wrong magic or unsupported image version */
};

/* Container flags (f12r_t::vm_flags) */
enum {
    FC_VM_SETUP_DONE       = 0x01,
    FC_VM_PREFLIGHT_DONE   = 0x02,
    FC_VM_DYNAMIC_ALLOC    = 0x04,
};

/* Flow flags (f12r_flow_t::flow_flags). Kept disjoint from the container
 * flags above, so testing one against the wrong field never matches. */
enum {
    FC_FLOW_ABORT            = 0x10,
    FC_FLOW_CONFIG_NO_RETURN = 0x20,
};

#define FC_MEM_REGION_READ     0x01
#define FC_MEM_REGION_WRITE    0x02
#define FC_MEM_REGION_EXEC     0x04

/**
 * @brief Femto-Container memory region
 */
typedef struct {
    const uint8_t *start;
    size_t len;             /**< 0: unused */
    uint8_t flag;           /**< FC_MEM_REGION_* rights */
} f12r_mem_region_t;

/**
 * @brief Index into f12r_flow_t::regions, in the order loads and stores are
 *        checked: most accesses hit the stack or .data/.bss
 */
enum {
    FC_REGION_STACK,        /**< the flow's stack */
    FC_REGION_RW,           /**< .data/.bss (f12r_t::rw_region) */
    FC_REGION_RO,           /**< .rodata (f12r_t::ro_region) */
    FC_REGION_ARG,          /**< the context passed to f12r_execute() */
    FC_REGION_SCRATCH,      /**< optional, set by the caller, see f12r_flow_t */
    FC_REGION_NUMOF,
};

typedef struct {
    const bpf_instruction_t *ret;
    /* eBPF functions use and don't restore r6-r9, this means they are
     * treated as caller-saved but the documentation says they are callee-saved
     * TODO look if others have reported this. Maybe I am missunderstanding this
     * and ensuring that the registers are restored (e.g. being calee saved)
     * is the responsibility of the interpreter.
     * We also use this to restore the stack pointer (r[10]) */
    uint64_t caller_saved_regs[5];
} f12r_stack_frame_t;

#ifdef FEMTO_CONTAINER_STATS
/**
 * @brief   Interpreter counters (FEMTO_CONTAINER_STATS), see f12r_flow_t::stats
 */
typedef struct {
    uint64_t instructions;  /**< executed */
    uint64_t time;          /**< in the interpreter, without the helpers, in
                                 f12r_stats_clock() ticks */
} f12r_stats_t;

/**
 * @brief   Clock for f12r_stats_t::time, implemented by the user
 */
uint32_t f12r_stats_clock(void);
#endif

typedef struct {
    f12r_mem_region_t rw_region;
    f12r_mem_region_t ro_region;
    const uint8_t *application;     /**< Application bytecode */
    size_t application_len;         /**< Application length */
    const f12r_function_t *function_info; /**< Function information */
    size_t function_num;            /**< Number of function info structs */
    uint8_t *mutable_data;          /**< Mutable regions data */
    size_t mutable_data_len;        /**< Mutable regions length */
    uint16_t vm_flags;              /**< Container flags (FC_VM_*) */
    uint16_t active_flows;          /**< Number of active flows */
    mutex_t lock;                   /**< Lock to guard the active flows */
} f12r_t;

typedef struct {
    f12r_t *f12r;
    /** Memory the flow's code may access, indexed by FC_REGION_*. Filled by
     * f12r_execute(), except regions[FC_REGION_SCRATCH]: optional extra memory
     * for a single execution, set by the caller before f12r_execute(), only
     * accessible by this flow, cleared when f12r_execute() returns. */
    f12r_mem_region_t regions[FC_REGION_NUMOF];
    uint32_t branch_limit;  /**< Maximum number of taken branches per
                                 execution, 0 = unlimited. Set by the caller
                                 before f12r_execute(); exceeding it ends the
                                 execution with FC_OUT_OF_BRANCHES */
    uint8_t *stack;    /**< VM stack, must be a multiple of 8 bytes and aligned */
    size_t stack_size; /**< VM stack size in bytes */
    uint8_t flow_flags;     /**< Flow flags (FC_FLOW_*) */
    f12r_stack_frame_t stack_frames[FEMTO_CONTAINER_CALL_DEPTH];
    uint16_t stack_frame_index;
#ifdef FEMTO_CONTAINER_STATS
    /** Counters the executions of this flow add to, set by the caller (NULL:
     * none). Updated before every helper call and at the end, so the counts
     * of an execution that never returns (a thread's loop) stay current. */
    f12r_stats_t *stats;
#endif
#ifdef FEMTO_CONTAINER_STACK_USAGE
    /** Most stack the executions of this flow used, in bytes: the stack
     * frames of the deepest call chain (the interpreter's stack check counts
     * the same). Only raised by the interpreter, never reset; the caller
     * reads and clears it. A flow needs at least this as stack_size. */
    uint32_t stack_max;
#endif
} f12r_flow_t;

typedef uint32_t (*f12r_call_t)(f12r_flow_t *fcf, uint64_t *regs);

/* Resolves helper calls by ID. Declared here and not in config.h, which is
 * included before f12r_call_t is defined. */
#ifndef FEMTO_CONTAINER_EXTERNAL_CALLS
static inline f12r_call_t f12r_get_external_call(uint32_t num)
{
    (void)num;
    return NULL;
}
#else
f12r_call_t f12r_get_external_call(uint32_t num);
#endif

void f12r_setup(f12r_t *femtoc);

void f12r_apply_relocation(f12r_t *femtoc);

int f12r_verify_preflight(f12r_t *femtoc);

int f12r_destroy(f12r_t *femtoc);

/* Execute the provided flow with the given context (can be NULL)
 * The stack is flow local and not accessible to the other flows.
 * Looks the function up by name (a linear search): to call a function
 * often, resolve it once with f12r_function_by_name() and use
 * f12r_execute_fn(). */
int f12r_execute(f12r_flow_t *flow, void *ctx, size_t ctx_size, int64_t *result, const char* function_name);

/* Like f12r_execute(), for a function of the flow's container resolved with
 * f12r_function_by_name(). Returns FC_ILLEGAL_ENTRY_POINT if @p function is
 * not an entry of its function table. */
int f12r_execute_fn(f12r_flow_t *flow, void *ctx, size_t ctx_size, int64_t *result,
                    const f12r_function_t *function);

/**
 * @brief   Check whether @p flow may access [@p addr, @p addr + @p len)
 *
 * The same check the interpreter applies to the VM's own loads and stores.
 * Helpers use it before they dereference a pointer the VM passed.
 *
 * @param[in] flow  the flow the helper runs for
 * @param[in] addr  start of the range
 * @param[in] len   length of the range in bytes
 * @param[in] type  FC_MEM_REGION_READ and/or FC_MEM_REGION_WRITE
 *
 * @return  true if the whole range lies in one region with all @p type rights
 */
bool f12r_check_access(const f12r_flow_t *flow, const void *addr, size_t len,
                       uint8_t type);

static inline f12r_header_t *f12r_header(const f12r_t *femtoc)
{
    return (f12r_header_t*)femtoc->application;
}

static inline void *f12r_rodata(const f12r_t *femtoc)
{
    f12r_header_t *header = f12r_header(femtoc);
    return (uint8_t*)header + sizeof(f12r_header_t) + header->data_len;
}

static inline void *f12r_data(const f12r_t *femtoc)
{
    return (uint8_t*)femtoc->mutable_data;
}

static inline void *f12r_bss(const f12r_t *femtoc)
{
    f12r_header_t *header = f12r_header(femtoc);
    return (uint8_t*)femtoc->mutable_data + header->data_len;
}

static inline void *f12r_text(const f12r_t *femtoc)
{
    f12r_header_t *header = f12r_header(femtoc);
    return (uint8_t*)header + sizeof(f12r_header_t) + header->data_len + header->rodata_len;
}

static inline size_t f12r_text_len(const f12r_t *femtoc)
{
    f12r_header_t *header = f12r_header(femtoc);
    return header->text_len;
}

static inline const f12r_function_t *f12r_functions(const f12r_t *femtoc)
{
    f12r_header_t *header = f12r_header(femtoc);
    return (f12r_function_t *)(
        (uint8_t *)header
        + sizeof(f12r_header_t)
        + header->data_len
        + header->rodata_len
        + header->text_len
    );
}

static inline const f12r_relocation_t *f12r_relocations(const f12r_t *femtoc)
{
    f12r_header_t *header = f12r_header(femtoc);
    return (f12r_relocation_t *)(
        (uint8_t *)header
        + sizeof(f12r_header_t)
        + header->data_len
        + header->rodata_len
        + header->text_len
        + (header->function_count * sizeof(f12r_function_t))
    );
}

static inline const f12r_function_t *f12r_function_by_name(const f12r_t *femtoc, const char *name)
{
    const f12r_function_t * curr_fi = femtoc->function_info;
    for (size_t i = 0; i < femtoc->function_num; i++, curr_fi++) {
        /* The function names are appended to the rodata section */
        const char *curr_name = (const char *)((uint8_t *)f12r_rodata(femtoc) + curr_fi->name_offset);
        if (strcmp(name, curr_name) == 0) {
            return curr_fi;
        }
    }
    return NULL;
}

void fc_print_status(int code);

#ifdef __cplusplus
}
#endif
#endif /* FEMTOCONTAINER_H */
