/*
 * Copyright (C) 2021 Inria
 * Copyright (C) 2021 Koen Zandberg <koen@bergzand.net>
 *
 * This file is subject to the terms and conditions of the GNU Lesser
 * General Public License v2.1. See the file LICENSE in the top level
 * directory for more details.
 */

#include <string.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>

#include "femtocontainer/femtocontainer.h"
#include "femtocontainer/instruction.h"
#include "femtocontainer/config.h"

static bool _f12r_check_call(uint32_t num)
{
    switch(num) {
        default:
            return f12r_get_external_call(num) ? true : false;
    }
}

/* 64-bit immediate loads take two instruction slots: the plain eBPF one
 * (0x18) and femto's section-relative variants (data, rodata, bss) */
static bool _is_lddw(uint8_t opcode)
{
    return (opcode == 0x18) || (opcode == 0xB8) || (opcode == 0xB0) ||
           (opcode == 0xA8);
}

/* Length of a relocation section (1: .data, 2: .bss, 3: .rodata), or -1 */
static int64_t _section_len(const f12r_header_t *header, uint8_t section)
{
    switch (section) {
        case 1:
            return header->data_len;
        case 2:
            return header->bss_len;
        case 3:
            return header->rodata_len;
        default:
            return -1;
    }
}

/* The image's sections, function table and relocations lie within the image,
 * each function starts inside .text and has a NUL-terminated name inside
 * .rodata, and each relocation patches an 8-byte slot inside .data/.bss with
 * an address inside one of the sections. Must pass before f12r_setup(), which
 * copies .data and applies the relocations. */
static int _check_layout(const f12r_t *femtoc)
{
    if ((femtoc->application_len < sizeof(f12r_header_t)) ||
        ((uintptr_t)femtoc->application % FC_IMAGE_ALIGNMENT)) {
        /* see FC_IMAGE_ALIGNMENT */
        return FC_ILLEGAL_IMAGE;
    }

    const f12r_header_t *header = f12r_header(femtoc);
    uint64_t total = sizeof(f12r_header_t)
                     + (uint64_t)header->data_len
                     + header->rodata_len
                     + header->text_len
                     + (uint64_t)header->function_count * sizeof(f12r_function_t)
                     + (uint64_t)header->relocation_count * sizeof(f12r_relocation_t);
    if (total > femtoc->application_len) {
        return FC_ILLEGAL_IMAGE;
    }

    const char *rodata = f12r_rodata(femtoc);
    const f12r_function_t *function = f12r_functions(femtoc);
    for (uint16_t i = 0; i < header->function_count; i++, function++) {
        if ((function->text_offset % sizeof(bpf_instruction_t)) ||
            (function->text_offset >= header->text_len) ||
            (function->name_offset >= header->rodata_len) ||
            !memchr(rodata + function->name_offset, '\0',
                    header->rodata_len - function->name_offset)) {
            return FC_ILLEGAL_IMAGE;
        }
    }

    const f12r_relocation_t *rel = f12r_relocations(femtoc);
    for (uint16_t i = 0; i < header->relocation_count; i++, rel++) {
        /* only .data and .bss are writable: .rodata may live in flash */
        if ((rel->change_section != 1) && (rel->change_section != 2)) {
            return FC_ILLEGAL_IMAGE;
        }
        int64_t change_len = _section_len(header, rel->change_section);
        int64_t target_len = _section_len(header, rel->target_section);
        if ((rel->change_offset < 0) || (rel->change_offset % 8) ||
            ((int64_t)rel->change_offset + 8 > change_len) ||
            (target_len < 0) || (rel->target_offset < 0) ||
            ((int64_t)rel->target_offset > target_len)) {
            return FC_ILLEGAL_IMAGE;
        }
    }
    return FC_OK;
}

/* A jump or call may only land on the start of an instruction inside .text:
 * not past either end and not on the second slot of a 64-bit load (whose
 * opcode is 0, which is no valid instruction on its own). */
static bool _valid_target(const bpf_instruction_t *start, size_t num,
                          const bpf_instruction_t *from, int32_t delta)
{
    /* computed as an index: an out-of-range pointer would be undefined */
    int64_t target = (int64_t)(from - start) + delta + 1;
    return (target >= 0) && (target < (int64_t)num) &&
           (start[target].opcode != 0);
}

int f12r_verify_preflight(f12r_t *femtoc)
{
    int res = _check_layout(femtoc);
    if (res != FC_OK) {
        goto exit;
    }

    if ((memcmp(&f12r_header(femtoc)->magic, FC_IMAGE_MAGIC, 4) != 0) ||
        (f12r_header(femtoc)->version != FC_IMAGE_VERSION)) {
        res = FC_ILLEGAL_IMAGE;
        goto exit;
    }

    const f12r_header_t *header = f12r_header(femtoc);
    const f12r_function_t *functions = f12r_functions(femtoc);
    const bpf_instruction_t *application = f12r_text(femtoc);
    size_t length = f12r_text_len(femtoc);

    if ((length == 0) || (length & 0x7)) {
        res = FC_ILLEGAL_LEN;
        goto exit;
    }

    const size_t num = length / sizeof(bpf_instruction_t);
    const bpf_instruction_t *end = application + num;

    for (const bpf_instruction_t *i = application; i < end; i++) {
        /* Check if register values are valid */
        if (i->dst >= 11 || i->src >= 11) {
            res = FC_ILLEGAL_REGISTER;
            goto exit;
        }

        /* Opcode 0 only appears as the second slot of a 64-bit load */
        if (i->opcode == 0) {
            res = FC_ILLEGAL_INSTRUCTION;
            goto exit;
        }

        /* Double length instruction: the second slot carries only the upper
         * 32 bits of the immediate */
        if (_is_lddw(i->opcode)) {
            const bpf_instruction_t *next = i + 1;
            if ((next >= end) || (next->opcode != 0) || next->dst ||
                next->src || next->offset) {
                res = FC_ILLEGAL_INSTRUCTION;
                goto exit;
            }
            i++;
            continue;
        }

        /* Only instruction-specific checks here */
        if (i->opcode == (BPF_INSTRUCTION_BRANCH_CALL | BPF_INSTRUCTION_CLS_BRANCH)) {
            /* CALL instruction */
            if (i->src == 0 && !_f12r_check_call(i->immediate)) {
                /* SRC == 0 => call helper */
                res = FC_ILLEGAL_CALL;
                goto exit;
            } else if (i->src == 1) {
                /* SRC == 1 => eBPF-to-eBPF call; Uses the immediate for the jump.
                 * Execution continues at i + immediate + 1 (the regular PC
                 * increase follows the jump), so that has to be in bounds. */
                if (!_valid_target(application, num, i, i->immediate)) {
                    res = FC_ILLEGAL_JUMP;
                    goto exit;
                }
                /* The offset field holds the callee's function table index
                 * (gen_embpf): the interpreter takes the callee's stack size
                 * from that entry without a search, so it has to be the
                 * function starting at the call target. */
                uint16_t index = (uint16_t)i->offset;
                int64_t target = (int64_t)(i - application) + i->immediate + 1;
                if ((index >= header->function_count) ||
                    (functions[index].text_offset !=
                     (uint64_t)target * sizeof(bpf_instruction_t))) {
                    res = FC_ILLEGAL_CALL;
                    goto exit;
                }
            }
        } else if ((((i->opcode & BPF_INSTRUCTION_CLS_MASK) == BPF_INSTRUCTION_CLS_BRANCH) &&
                    (i->opcode != (BPF_INSTRUCTION_BRANCH_EXIT | BPF_INSTRUCTION_CLS_BRANCH))) ||
                   ((i->opcode & BPF_INSTRUCTION_CLS_MASK) == BPF_INSTRUCTION_CLS_BRANCH32)) {
            /* Jumps, 64 and 32 bit (exit is in the branch class too, but
             * does not jump) */
            /* Execution continues at i + offset + 1 (the regular PC increase
             * follows the jump), so that has to be in bounds. */
            if (!_valid_target(application, num, i, i->offset)) {
                res = FC_ILLEGAL_JUMP;
                goto exit;
            }
        }
    }

    /* Execution must not run off the end of .text: the last instruction has
     * to be an exit or an unconditional jump */
    const bpf_instruction_t *last = end - 1;
    if ((last->opcode != (BPF_INSTRUCTION_BRANCH_EXIT | BPF_INSTRUCTION_CLS_BRANCH)) &&
        (last->opcode != (BPF_INSTRUCTION_BRANCH_JA | BPF_INSTRUCTION_CLS_BRANCH))) {
        res = FC_NO_RETURN;
        goto exit;
    }

    femtoc->vm_flags |= FC_VM_PREFLIGHT_DONE;
exit:
    if (res != FC_OK) {
        fc_print_status(res);
    }
    return res;
}
