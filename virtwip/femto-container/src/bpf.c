/*
 * Copyright (C) 2020 Inria
 * Copyright (C) 2020 Koen Zandberg <koen@bergzand.net>
 *
 * This file is subject to the terms and conditions of the GNU Lesser
 * General Public License v2.1. See the file LICENSE in the top level
 * directory for more details.
 */

#include <stddef.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "assert.h"

#include "femtocontainer/femtocontainer.h"
#include "femtocontainer/instruction.h"
#include "femtocontainer/config.h"

extern int f12r_run(f12r_flow_t *flow, const void *ctx, int64_t *result,
                    const f12r_function_t *function);

static void _setup_mutable_regions(f12r_t *femtoc)
{
    /* We copy over the data from the .data segment and set the bss data to 0 */
    f12r_header_t *header = f12r_header(femtoc);
    if (femtoc->mutable_data_len == 0 || femtoc->mutable_data == NULL) {
        /* Allocate memory for the mutable data if no memory is provieded */
        femtoc->vm_flags |= FC_VM_DYNAMIC_ALLOC;
        femtoc->mutable_data_len = header->bss_len + header->data_len;
        /* malloc() may only give 8-byte alignment (newlib) */
        size_t alloc_len = femtoc->mutable_data_len +
                           (-femtoc->mutable_data_len % FC_IMAGE_ALIGNMENT);
        femtoc->mutable_data = aligned_alloc(FC_IMAGE_ALIGNMENT, alloc_len);
        assert(femtoc->mutable_data != NULL);
    }
    assert(femtoc->mutable_data_len >= header->bss_len + header->data_len);
    /* see FC_IMAGE_ALIGNMENT */
    assert(((uintptr_t)femtoc->mutable_data % FC_IMAGE_ALIGNMENT) == 0);
    memcpy(f12r_data(femtoc), (int8_t*)header + sizeof(f12r_header_t), header->data_len);
    memset(f12r_bss(femtoc), 0, header->bss_len);
}

static void *_get_reloc_section(uint8_t section_id, const f12r_t *femtoc)
{
    switch (section_id) {
        case 1:
            return f12r_data(femtoc);
        case 2:
            return f12r_bss(femtoc);
        case 3:
            return f12r_rodata(femtoc);
        default:
            return NULL;
    }
}

static int _execute(f12r_flow_t *flow, void *ctx, size_t ctx_len, int64_t *result,
                    const f12r_function_t *function)
{
    f12r_t *femtoc = flow->f12r;

    if (!(femtoc->vm_flags & FC_VM_PREFLIGHT_DONE)) {
        return FC_MISSING_PREFLIGHT;
    }
    if (irq_is_in() || !irq_is_enabled()) {
        return FC_IRQ_DISABLED;
    }
    /* NULL: f12r_execute() found no function of that name */
    if ((function == NULL) || (function < femtoc->function_info) ||
        (function >= femtoc->function_info + femtoc->function_num)) {
        return FC_ILLEGAL_ENTRY_POINT;
    }

    /* regions[FC_REGION_SCRATCH] is the caller's */
    flow->regions[FC_REGION_STACK] = (f12r_mem_region_t){
        .start = flow->stack,
        .len = flow->stack_size,
        .flag = FC_MEM_REGION_READ | FC_MEM_REGION_WRITE,
    };
    flow->regions[FC_REGION_RW] = femtoc->rw_region;
    flow->regions[FC_REGION_ARG] = (f12r_mem_region_t){
        .start = ctx,
        .len = ctx_len,
        .flag = FC_MEM_REGION_READ | FC_MEM_REGION_WRITE,
    };
    flow->regions[FC_REGION_RO] = femtoc->ro_region;

    mutex_lock(&femtoc->lock);
    assert(femtoc->vm_flags & FC_VM_SETUP_DONE);
    femtoc->active_flows++;
    mutex_unlock(&femtoc->lock);
    int res = f12r_run(flow, ctx, result, function);
    mutex_lock(&femtoc->lock);
    femtoc->active_flows--;
    mutex_unlock(&femtoc->lock);

    return res;
}

int f12r_execute_fn(f12r_flow_t *flow, void *ctx, size_t ctx_len, int64_t *result,
                    const f12r_function_t *function)
{
    int res = _execute(flow, ctx, ctx_len, result, function);

    /* The scratch region is only valid for this one execution */
    flow->regions[FC_REGION_SCRATCH] = (f12r_mem_region_t){ 0 };
    return res;
}

int f12r_execute(f12r_flow_t *flow, void *ctx, size_t ctx_len, int64_t *result, const char* function_name)
{
    return f12r_execute_fn(flow, ctx, ctx_len, result,
                           f12r_function_by_name(flow->f12r, function_name));
}

void f12r_setup(f12r_t *femtoc)
{
    _setup_mutable_regions(femtoc);

    femtoc->function_info = f12r_functions(femtoc);
    femtoc->function_num = f12r_header(femtoc)->function_count;

    femtoc->rw_region.start = femtoc->mutable_data;
    femtoc->rw_region.len = femtoc->mutable_data_len;
    femtoc->rw_region.flag = (FC_MEM_REGION_READ | FC_MEM_REGION_WRITE);

    femtoc->ro_region.start = f12r_rodata(femtoc);
    femtoc->ro_region.len = f12r_header(femtoc)->rodata_len;
    femtoc->ro_region.flag = FC_MEM_REGION_READ;

    f12r_apply_relocation(femtoc);

    femtoc->vm_flags |= FC_VM_SETUP_DONE;
}

void f12r_apply_relocation(f12r_t *femtoc)
{
    const f12r_relocation_t *rel = f12r_relocations(femtoc);
    for (uint32_t i = 0; i < f12r_header(femtoc)->relocation_count; i++, rel++) {
        uint8_t *change = (uint8_t *)_get_reloc_section(rel->change_section, femtoc);
        uint8_t *target = (uint8_t *)_get_reloc_section(rel->target_section, femtoc);
        assert(rel->change_offset % 8 == 0);
        /* offsets are in bytes */
        change += rel->change_offset;
        target += rel->target_offset;
        /* Load-time debug output, disabled:
        printf("\tRelocation %lu: *(%p) = %p\n", (unsigned long)i,
               (void *)change, (void *)target);
        */
        /* VM pointers are 64 bit: store the full host address, zero-extended
         * on 32-bit hosts. Writing only the lower 32 bits truncated addresses
         * above 4 GiB on 64-bit hosts. */
        uint64_t value = (uint64_t)(uintptr_t)target;
        memcpy(change, &value, sizeof(value));
    }
}

int f12r_destroy(f12r_t *femtoc) {
    mutex_lock(&femtoc->lock);
    if (femtoc->active_flows > 0) {
        mutex_unlock(&femtoc->lock);
        return -1;
    }
    femtoc->vm_flags &= ~FC_VM_SETUP_DONE;
    if (femtoc->vm_flags & FC_VM_DYNAMIC_ALLOC) {
        free(femtoc->mutable_data);
    }
    mutex_unlock(&femtoc->lock);
    return 0;
}

void fc_print_status(int code)
{
#ifdef FEMTO_CONTAINER_PRETTY_ERROR
    switch (code) {
        case FC_OK:
            puts("Femto-Container: OK");
            break;
        case FC_ILLEGAL_INSTRUCTION:
            puts("Femto-Container error: illegal instruction");
            break;
        case FC_ILLEGAL_MEM:
            puts("Femto-Container error: illegal memory access");
            break;
        case FC_ILLEGAL_JUMP:
            puts("Femto-Container error: illegal jump");
            break;
        case FC_ILLEGAL_CALL:
            puts("Femto-Container error: illegal call");
            break;
        case FC_ILLEGAL_LEN:
            puts("Femto-Container error: illegal length");
            break;
        case FC_ILLEGAL_REGISTER:
            puts("Femto-Container error: illegal register");
            break;
        case FC_NO_RETURN:
            puts("Femto-Container error: no return from program");
            break;
        case FC_OUT_OF_BRANCHES:
            puts("Femto-Container error: out of branches");
            break;
        case FC_ILLEGAL_DIV:
            puts("Femto-Container error: illegal division");
            break;
        case FC_CALL_DEPTH_LIMIT:
            puts("Femto-Container error: reached max call depth");
            break;
        case FC_OUT_OF_STACK:
            puts("Femto-Container error: out of stack");
            break;
        case FC_MISSING_PREFLIGHT:
            puts("Femto-Container error: no preflight validation performed");
            break;
        case FC_ILLEGAL_ENTRY_POINT:
            puts("Femto-Container error: the entry function passed to f12r_run does not exist in the eBPF program");
            break;
        case FC_ABORT:
            puts("Femto-Container error: The eBPF program aborted");
            break;
        case FC_IRQ_DISABLED:
            puts("Femto-Container error: Called execute form an ISR or with IRQ disabled");
            break;
        case FC_ILLEGAL_IMAGE:
            puts("Femto-Container error: wrong magic or unsupported image version");
            break;
        default:
            printf("Femto-Container: unknown status code %d\n", code);
            break;
    }
#else
    printf("Femto-Container exited with status code %d\n", code);
#endif // FEMTO_CONTAINER_PRETTY_ERROR
}
