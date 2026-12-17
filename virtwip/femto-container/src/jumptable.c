/*
 * Copyright (C) 2020 Inria
 * Copyright (C) 2020 Koen Zandberg <koen@bergzand.net>
 *
 * This file is subject to the terms and conditions of the GNU Lesser
 * General Public License v2.1. See the file LICENSE in the top level
 * directory for more details.
 */

#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include <stdbool.h>
#include <endian.h>
#include "ztimer.h"

#include "femtocontainer/femtocontainer.h"
#include "femtocontainer/instruction.h"
#include "femtocontainer/config.h"


#ifdef LOG_TRACE
static const f12r_function_t* function_stack[FEMTO_CONTAINER_CALL_DEPTH];
static uint16_t function_stack_index = 0;
#endif

typedef int dont_be_pedantic;

static void _print_inst_count(const f12r_t *femtoc, const bpf_instruction_t *instr)
{
    bpf_instruction_t *t = (bpf_instruction_t*) f12r_text(femtoc);
    printf("Failed at instruction %u\n", (unsigned int) (instr - t));
}

static int _save_stack_frame(f12r_flow_t *flow, const bpf_instruction_t *ret, uint64_t *regmap)
{
    if (flow->stack_frame_index + 1 >= FEMTO_CONTAINER_CALL_DEPTH) {
        return FC_CALL_DEPTH_LIMIT;
    }
    f12r_stack_frame_t *sf = &flow->stack_frames[flow->stack_frame_index++];
    /* return address */
    sf->ret = ret;
    /* saving the caller saved registers and the stack pointer */
    memcpy(sf->caller_saved_regs, &regmap[6], sizeof(uint64_t) * 5);
    return FC_OK;
}

static bool _restore_stack_frame(f12r_flow_t *flow, const bpf_instruction_t **ret, uint64_t *regmap)
{
    if (flow->stack_frame_index == 0) {
        return false;
    }
    f12r_stack_frame_t *sf = &flow->stack_frames[--flow->stack_frame_index];
    /* setting the instrcution pointer */
    *ret = sf->ret;
    /* restoring the saved registers and stack pointer */
    memcpy(&regmap[6], sf->caller_saved_regs, sizeof(uint64_t) * 5);
    return true;
}

/* [addr, addr + size) lies in the region, which grants all rights in type.
 * Unsigned: an address below start wraps to an offset larger than len, and
 * nothing is computed that could overflow (addr + size could). The address
 * test comes first: most checked regions are misses, and it rejects them. */
static inline __attribute__((always_inline))
bool _in_region(const f12r_mem_region_t *region, uintptr_t addr, size_t size,
                uint8_t type)
{
    uintptr_t offset = addr - (uintptr_t)region->start;

    return (offset < region->len) && (size <= region->len - offset) &&
           ((region->flag & type) == type);
}

static int _check_mem(const f12r_flow_t *flow, size_t size, uintptr_t addr, uint8_t type)
{
    /* Unrolled by hand: this runs for every load and store, and -Os keeps
     * a loop's counter and branch */
    const f12r_mem_region_t *r = flow->regions;

    static_assert(FC_REGION_NUMOF == 5, "update the checks below");
    return (_in_region(&r[0], addr, size, type) ||
            _in_region(&r[1], addr, size, type) ||
            _in_region(&r[2], addr, size, type) ||
            _in_region(&r[3], addr, size, type) ||
            _in_region(&r[4], addr, size, type)) ? 0 : -1;
}

/* VM addresses are 64 bit: on a 32-bit host, a cast would drop the upper half
 * and alias a valid address. Checked here, so _check_mem() takes a host
 * address (all arguments in registers). */
static inline int _check_load(f12r_flow_t *flow, uint8_t size, uint64_t addr)
{
    if (addr > UINTPTR_MAX) {
        return -1;
    }
    return _check_mem(flow, size, (uintptr_t)addr, FC_MEM_REGION_READ);
}

static inline int _check_store(f12r_flow_t *flow, uint8_t size, uint64_t addr)
{
    if (addr > UINTPTR_MAX) {
        return -1;
    }
    return _check_mem(flow, size, (uintptr_t)addr, FC_MEM_REGION_WRITE);
}

bool f12r_check_access(const f12r_flow_t *flow, const void *addr, size_t len,
                       uint8_t type)
{
    return _check_mem(flow, len, (uintptr_t)addr, type) == 0;
}

#ifdef FEMTO_CONTAINER_STATS
/* Adds the instructions and the time since mark to the flow's counters */
static void _stats_add(f12r_flow_t *flow, uint32_t instructions, uint32_t mark)
{
    if (flow->stats) {
        flow->stats->instructions += instructions;
        flow->stats->time += f12r_stats_clock() - mark;
    }
}
#endif

#ifdef FEMTO_CONTAINER_STACK_USAGE
/* Raises the flow's stack high-water mark to the top of the current frame */
static inline void _stack_usage(f12r_flow_t *flow, uint64_t frame_top)
{
    uint32_t used = (uint32_t)((uintptr_t)frame_top - (uintptr_t)flow->stack);
    if (used > flow->stack_max) {
        flow->stack_max = used;
    }
}
#endif

static f12r_call_t _femtoc_get_call(uint32_t num)
{
    switch(num) {
        default:
            return f12r_get_external_call(num);
    }
}

/**
 * This is a set of macros to easily implement the similar eBPF instructions
 */

/* Macro for the destination, source and immediate value */
#define DST regmap[instr->dst] /* DST is the register targeted by the instruction */
#define SRC regmap[instr->src] /* SRC is the source register from the instruction */
#define IMM instr->immediate   /* And this one matches the immediate value in the instruction */

/* Two macros that jump to the start of the instruction pipeline. */
#define CONT       { goto select_instr; } /* Continue execution with the next one */
#define CONT_JUMP  { goto jump_instr; } /* Execute the jump and continue */

/* Check if we implement 32 bit instructions */
#if (FEMTO_CONTAINER_ENABLE_ALU32)

/* Generate the ALU instruction, based on the opcode name and the operation
 * itself. ALU(ADD, +) generates the 2 or 4 instructions implementing the add
 * instruction, using '+' in C. Generates both the DST += SRC and DST += IMM */
#define ALU(OPCODE, OP)         \
    ALU64_##OPCODE##_REG:         \
        DST = DST OP SRC;       \
        CONT;                   \
    ALU64_##OPCODE##_IMM:       \
        DST = DST OP IMM;       \
        CONT;                   \
    ALU32_##OPCODE##_REG:         \
        DST = (uint32_t) DST OP (uint32_t) SRC;   \
        CONT;                   \
    ALU32_##OPCODE##_IMM:           \
        DST = (uint32_t) DST OP (uint32_t) IMM;   \
        CONT;
#else
#define ALU(OPCODE, OP)         \
    ALU64_##OPCODE##_REG:         \
        DST = DST OP SRC;       \
        CONT;                   \
    ALU64_##OPCODE##_IMM:       \
        DST = DST OP IMM;       \
        CONT;
#endif

/* Shifts: the shift count is masked to the operand width (as in eBPF), a
 * count >= the width would be undefined behaviour in C. 32-bit results are
 * zero-extended into the 64-bit register. */
#if (FEMTO_CONTAINER_ENABLE_ALU32)
#define ALU_SHIFT(OPCODE, OP)   \
    ALU64_##OPCODE##_REG:         \
        DST = DST OP (SRC & 63);  \
        CONT;                   \
    ALU64_##OPCODE##_IMM:       \
        DST = DST OP (IMM & 63);  \
        CONT;                   \
    ALU32_##OPCODE##_REG:         \
        DST = (uint32_t)((uint32_t) DST OP (SRC & 31));   \
        CONT;                   \
    ALU32_##OPCODE##_IMM:           \
        DST = (uint32_t)((uint32_t) DST OP (IMM & 31));   \
        CONT;
#else
#define ALU_SHIFT(OPCODE, OP)   \
    ALU64_##OPCODE##_REG:         \
        DST = DST OP (SRC & 63);  \
        CONT;                   \
    ALU64_##OPCODE##_IMM:       \
        DST = DST OP (IMM & 63);  \
        CONT;
#endif

/* Generate jump type instructions, similar to the ALU instructions */
/* JMP32 (BPF class 0x06): like COND_JMP, but compares only the lower 32 bits
 * of the operands (the immediate is used as 32-bit value). */
#define COND_JMP32(SIGN, OPCODE, CMP_OP)              \
    JMP32_##OPCODE##_REG:                  \
        jump_cond = (SIGN##nt32_t) DST CMP_OP (SIGN##nt32_t)SRC; \
        CONT_JUMP;                           \
    JMP32_##OPCODE##_IMM:                 \
        jump_cond = (SIGN##nt32_t) DST CMP_OP (SIGN##nt32_t)IMM; \
        CONT_JUMP;

#define COND_JMP(SIGN, OPCODE, CMP_OP)              \
    JMP_##OPCODE##_REG:                  \
        jump_cond = (SIGN##nt64_t) DST CMP_OP (SIGN##nt64_t)SRC; \
        CONT_JUMP;                           \
    JMP_##OPCODE##_IMM:                 \
        jump_cond = (SIGN##nt64_t) DST CMP_OP (SIGN##nt64_t)IMM; \
        CONT_JUMP;                           \

/* This generates values for the jumptable array. It combines the same opcode
 * name as used in the code generation macros and the numeric opcode value to
 * create a jumptable entry. Entries are generated for 64 and 32 bit types */
#if FEMTO_CONTAINER_ENABLE_ALU32
#define ALU_OPCODE_REG(OPCODE, VALUE) \
    [VALUE | 0x0C ] = &&ALU32_##OPCODE##_REG, \
    [VALUE | 0x0F ] = &&ALU64_##OPCODE##_REG

#define ALU_OPCODE_IMM(OPCODE, VALUE)   \
    [VALUE | 0x04 ] = &&ALU32_##OPCODE##_IMM, \
    [VALUE | 0x07 ] = &&ALU64_##OPCODE##_IMM
#else
#define ALU_OPCODE_REG(OPCODE, VALUE) \
    [VALUE | 0x0F ] = &&ALU64_##OPCODE##_REG

#define ALU_OPCODE_IMM(OPCODE, VALUE)   \
    [VALUE | 0x07 ] = &&ALU64_##OPCODE##_IMM
#endif

/* And this macro generates a register and immediate type jumptable entry based
 * on the above macros */
#define ALU_OPCODE(OPCODE, VALUE) \
    ALU_OPCODE_REG(OPCODE, VALUE), \
    ALU_OPCODE_IMM(OPCODE, VALUE)

#define ALU_BYTESWAP_OPCODE(TYPE, VALUE) \
    [VALUE | BPF_INSTRUCTION_CLS_ALU32 | BPF_INSTRUCTION_ALU_END] = && ALU32_BYTESWAP_HTO##TYPE

/* Jump-instruction specific jumptable generator, includes immediate and
 * register based code */
#define JMP_OPCODE(OPCODE, VALUE) \
    [VALUE | 0x05] = &&JMP_##OPCODE##_IMM, \
    [VALUE | 0x0D] = &&JMP_##OPCODE##_REG

/* And finaly this generates the opcode entries for memory instructions. It
 * generates the full set of size types supported by eBPF instructions */
#define JMP32_OPCODE(OPCODE, VALUE) \
    [VALUE | 0x06] = &&JMP32_##OPCODE##_IMM, \
    [VALUE | 0x0E] = &&JMP32_##OPCODE##_REG

#define MEM_OPCODE(OPCODE, VALUE) \
    [VALUE | 0x10] = &&MEM_##OPCODE##_BYTE, \
    [VALUE | 0x08] = &&MEM_##OPCODE##_HALF, \
    [VALUE | 0x00] = &&MEM_##OPCODE##_WORD, \
    [VALUE | 0x18] = &&MEM_##OPCODE##_LONG \

int f12r_run(f12r_flow_t *flow, const void *ctx, int64_t *result,
             const f12r_function_t *current_function)
{
    f12r_t *femtoc = flow->f12r;
    int res = FC_OK;

#ifdef LOG_TRACE
    bpf_instruction_t *first_instr = (bpf_instruction_t*) f12r_text(femtoc);
    printf("abs_insn;rel_insn;function\n");
#endif

    /* Per-execution branch budget, 0 = unlimited (see f12r_flow_t) */
    const bool branches_limited = (flow->branch_limit != 0) &&
                                  !(flow->flow_flags & FC_FLOW_CONFIG_NO_RETURN);
    uint32_t branches_remaining = flow->branch_limit;
    uint64_t regmap[11] = { 0 };
#ifdef FEMTO_CONTAINER_STATS
    uint32_t stats_instructions = 0;
    uint32_t stats_mark = f12r_stats_clock();
#endif
    regmap[1] = (uint64_t)(uintptr_t)ctx;
    regmap[10] = (uint64_t)(uintptr_t)(flow->stack + current_function->stack_size);

    const bpf_instruction_t *instr = (const bpf_instruction_t*)((uint8_t *)f12r_text(femtoc) + current_function->text_offset);
    bool jump_cond = false;

    /* The entry function's frame has to fit the flow's stack, like the frame
     * of every called function (see OPCODE_CALL) */
    if (current_function->stack_size > flow->stack_size) {
        res = FC_OUT_OF_STACK;
        goto exit;
    }
#ifdef FEMTO_CONTAINER_STACK_USAGE
    _stack_usage(flow, regmap[10]);
#endif

    /* Create an instruction jumptable with calculated addresses for the goto */
    static const void * const _jumptable[256] = {
        [0 ... 255] = &&invalid_instruction,
        ALU_OPCODE(ADD, 0x00),
        ALU_OPCODE(SUB, 0x10),
        ALU_OPCODE(MUL, 0x20),
        ALU_OPCODE(DIV, 0x30),
        ALU_OPCODE(OR,  0x40),
        ALU_OPCODE(AND, 0x50),
        ALU_OPCODE(LSH, 0x60),
        ALU_OPCODE(RSH, 0x70),
        /* ALU_OPCODE_REG(NEG, 0x80),
         * All alu operations have a source bit in the encodeding (0 = imm (K) or 1 = reg (X))
         * only neg does not use it and sets it to 0 even though it uses a reg not imm */
        [BPF_INSTRUCTION_ALU_NEG | BPF_INSTRUCTION_CLS_ALU32] = &&ALU32_NEG_REG,
        [BPF_INSTRUCTION_ALU_NEG | BPF_INSTRUCTION_CLS_ALU64] = &&ALU64_NEG_REG,
        ALU_OPCODE(MOD, 0x90),
        ALU_OPCODE(XOR, 0xa0),
        ALU_OPCODE(MOV, 0xb0),
        ALU_OPCODE(ARSH, 0xc0),

        /* Byteswap instructions */
        ALU_BYTESWAP_OPCODE(LE, 0x0),
        ALU_BYTESWAP_OPCODE(BE, 0x8),

        [0x05] = &&JUMP_ALWAYS,
        JMP_OPCODE(EQ, 0x10),
        JMP_OPCODE(GT, 0x20),
        JMP_OPCODE(GE, 0x30),
        JMP_OPCODE(SET, 0x40),
        JMP_OPCODE(NE, 0x50),
        JMP_OPCODE(SGT, 0x60),
        JMP_OPCODE(SGE, 0x70),
        JMP_OPCODE(LT, 0xA0),
        JMP_OPCODE(LE, 0xB0),
        JMP_OPCODE(SLT, 0xC0),
        JMP_OPCODE(SLE, 0xD0),

        JMP32_OPCODE(EQ, 0x10),
        JMP32_OPCODE(GT, 0x20),
        JMP32_OPCODE(GE, 0x30),
        JMP32_OPCODE(SET, 0x40),
        JMP32_OPCODE(NE, 0x50),
        JMP32_OPCODE(SGT, 0x60),
        JMP32_OPCODE(SGE, 0x70),
        JMP32_OPCODE(LT, 0xA0),
        JMP32_OPCODE(LE, 0xB0),
        JMP32_OPCODE(SLT, 0xC0),
        JMP32_OPCODE(SLE, 0xD0),

        [0x18] = &&MEM_LDDW_IMM,
        [0xB8] = &&MEM_LDDWD_IMM,
        [0xB0] = &&MEM_LDDWR_IMM,
        [0xA8] = &&MEM_LDDWB_IMM,

        MEM_OPCODE(STX, 0x63),
        MEM_OPCODE(ST,  0x62),
        MEM_OPCODE(LDX, 0x61),


        [0x85] = &&OPCODE_CALL,
        [0x95] = &&OPCODE_RETURN,
    };

    goto femtoc_start;

jump_instr:
    if (jump_cond) {
        instr += instr->offset;
        if (branches_limited && (branches_remaining-- == 0)) {
            res = FC_OUT_OF_BRANCHES;
            goto exit;
        }
    }

    /* Intentionally falls through to select_instr */
select_instr:
    instr++;
femtoc_start:
#ifdef LOG_TRACE
    printf(
        "%lu;%lu;%s\n",
        (long unsigned int) (instr - first_instr),
        (long unsigned int) (instr - first_instr) - (current_function->text_offset / sizeof(bpf_instruction_t)),
        (char *)(f12r_rodata(femtoc)) + current_function->name_offset
        );
#endif
#ifdef FEMTO_CONTAINER_STATS
    stats_instructions++;
#endif
    goto *_jumptable[instr->opcode];

/* Macros implementing the instruction code for the simple ALU based operations */
    ALU(ADD,  +)
    ALU(SUB,  -)
    ALU(AND,  &)
    ALU(OR,   |)
    ALU_SHIFT(LSH, <<)
    ALU_SHIFT(RSH, >>)
    ALU(XOR,  ^)
    ALU(MUL,  *)

ALU64_MOD_REG:
    if (SRC == 0) {
        res = FC_ILLEGAL_DIV;
        goto exit;
    }
    DST = DST % SRC;
    CONT;
ALU64_MOD_IMM:
    if (IMM == 0) {
        res = FC_ILLEGAL_DIV;
        goto exit;
    }
    DST = DST % IMM;
    CONT;
#if (FEMTO_CONTAINER_ENABLE_ALU32)
ALU32_MOD_REG:
    if (SRC == 0) {
        res = FC_ILLEGAL_DIV;
        goto exit;
    }
    DST = (uint32_t)DST % (uint32_t)SRC;
    CONT;
ALU32_MOD_IMM:
    if (IMM == 0) {
        res = FC_ILLEGAL_DIV;
        goto exit;
    }
    DST = (uint32_t)DST % (uint32_t)IMM;
    CONT;
#endif

ALU64_DIV_REG:
    if (SRC == 0) {
        res = FC_ILLEGAL_DIV;
        goto exit;
    }
    DST = DST / SRC;
    CONT;
ALU64_DIV_IMM:
    if (IMM == 0) {
        res = FC_ILLEGAL_DIV;
        goto exit;
    }
    DST = DST / IMM;
    CONT;
#if (FEMTO_CONTAINER_ENABLE_ALU32)
ALU32_DIV_REG:
    if (SRC == 0) {
        res = FC_ILLEGAL_DIV;
        goto exit;
    }
    DST = (uint32_t)DST / (uint32_t)SRC;
    CONT;
ALU32_DIV_IMM:
    if (IMM == 0) {
        res = FC_ILLEGAL_DIV;
        goto exit;
    }
    DST = (uint32_t)DST / (uint32_t)IMM;
    CONT;
#endif

ALU64_NEG_REG:
    DST = -DST;     /* unsigned negation: no overflow for INT64_MIN */
    CONT;

#if (FEMTO_CONTAINER_ENABLE_ALU32)
ALU32_NEG_REG:
    /* 32-bit result, zero-extended (not sign-extended) into the register */
    DST = (uint32_t)(-(uint32_t)DST);
    CONT;

    /* MOV */
ALU32_MOV_IMM:
    DST = (uint32_t)IMM;
    CONT;
ALU32_MOV_REG:
    DST = (uint32_t)SRC;
    CONT;
#endif
ALU64_MOV_IMM:
    DST = IMM;
    CONT;
ALU64_MOV_REG:
    DST = SRC;
    CONT;

    /* Arithmetic shift (sign-propagating, count masked like the other shifts) */
ALU64_ARSH_REG:
    DST = (uint64_t)((int64_t)DST >> (SRC & 63));
    CONT;
ALU64_ARSH_IMM:
    DST = (uint64_t)((int64_t)DST >> (IMM & 63));
    CONT;
#if (FEMTO_CONTAINER_ENABLE_ALU32)
ALU32_ARSH_REG:
    /* sign-propagating in the lower 32 bits, the result is zero-extended */
    DST = (uint32_t)((int32_t)DST >> (SRC & 31));
    CONT;
ALU32_ARSH_IMM:
    DST = (uint32_t)((int32_t)DST >> (IMM & 31));
    CONT;
#endif

ALU32_BYTESWAP_HTOLE:
    switch (instr->immediate) {
        case 16:
            DST = (uint64_t) htole16(DST);
            break;
        case 32:
            DST = (uint64_t) htole32(DST);
            break;
        case 64:
            DST = (uint64_t) htole64(DST);
            break;
        default:
            /* these are the only legal byteswaps */
            res = FC_ILLEGAL_INSTRUCTION;
            goto exit;
    }
    CONT;

ALU32_BYTESWAP_HTOBE:
    switch (instr->immediate) {
        case 16:
            DST = (uint64_t) htobe16(DST);
            break;
        case 32:
            DST = (uint64_t) htobe32(DST);
            break;
        case 64:
            DST = (uint64_t) htobe64(DST);
            break;
        default:
            /* these are the only legal byteswaps */
            res = FC_ILLEGAL_INSTRUCTION;
            goto exit;
    }
    CONT;

MEM_LDDW_IMM:
    DST = (uint64_t) (uint32_t) (instr->immediate);
    DST |= ((uint64_t) (uint32_t) ((instr+1)->immediate)) << 32;
    instr++;
    CONT;

MEM_LDDWD_IMM:
    DST = (intptr_t)f12r_data(femtoc);
    DST += (uint64_t)instr->immediate;
    DST += ((uint64_t)((instr+1)->immediate)) << 32;
    instr++;
    CONT;

MEM_LDDWR_IMM:
    DST = (intptr_t)f12r_rodata(femtoc);
    DST += (uint64_t)instr->immediate;
    DST += ((uint64_t)((instr+1)->immediate)) << 32;
    instr++;
    CONT;

MEM_LDDWB_IMM:
    DST = (intptr_t)f12r_bss(femtoc);
    DST += (uint64_t)instr->immediate;
    DST += ((uint64_t)((instr+1)->immediate)) << 32;
    instr++;
    CONT;


#define MEM(SIZEOP, SIZE)                     \
      MEM_STX_##SIZEOP:                       \
          if (_check_store(flow, sizeof(SIZE), DST + instr->offset) < 0) { \
              printf("Illegal access of %d bytes at 0x%lx\n", (int) sizeof(SIZE), (unsigned long)(DST + instr->offset)); \
              goto mem_error; \
          } \
          *(SIZE *)(uintptr_t)(DST + instr->offset) = SRC;   \
          CONT;                               \
      MEM_ST_##SIZEOP:                        \
          if (_check_store(flow, sizeof(SIZE), DST + instr->offset) < 0) { \
              printf("Illegal access of %d bytes at 0x%lx\n", (int) sizeof(SIZE), (unsigned long)(DST + instr->offset)); \
              goto mem_error; \
          } \
          *(SIZE *)(uintptr_t)(DST + instr->offset) = IMM;   \
          CONT;                               \
      MEM_LDX_##SIZEOP:                       \
          if (_check_load(flow, sizeof(SIZE), SRC + instr->offset) < 0) { \
              printf("Illegal access of %d bytes at 0x%lx\n", (int) sizeof(SIZE), (unsigned long)(SRC + instr->offset)); \
              goto mem_error; \
          } \
          DST = *(const SIZE *)(uintptr_t)(SRC + instr->offset);   \
          CONT;

      MEM(BYTE, uint8_t)
      MEM(HALF, uint16_t)
      MEM(WORD, uint32_t)
      MEM(LONG, uint64_t)
#undef LDST


JUMP_ALWAYS:
    jump_cond = 1;
    CONT_JUMP;
    COND_JMP(ui, EQ, ==)
    COND_JMP(ui, GT, >)
    COND_JMP(ui, GE, >=)
    COND_JMP(ui, LT, <)
    COND_JMP(ui, LE, <=)
    COND_JMP(ui, SET, &)
    COND_JMP(ui, NE, !=)
    COND_JMP(i, SGT, >)
    COND_JMP(i, SGE, >=)
    COND_JMP(i, SLT, <)
    COND_JMP(i, SLE, <=)

    COND_JMP32(ui, EQ, ==)
    COND_JMP32(ui, GT, >)
    COND_JMP32(ui, GE, >=)
    COND_JMP32(ui, LT, <)
    COND_JMP32(ui, LE, <=)
    COND_JMP32(ui, SET, &)
    COND_JMP32(ui, NE, !=)
    COND_JMP32(i, SGT, >)
    COND_JMP32(i, SGE, >=)
    COND_JMP32(i, SLT, <)
    COND_JMP32(i, SLE, <=)
OPCODE_CALL:
    switch (instr->src) {
        case 0:
            /* call by static ID */
            // printf("Calling helper with ID: %d\n", (int) instr->immediate);
            f12r_call_t call = _femtoc_get_call(instr->immediate);
            if (!call) {
                res = FC_ILLEGAL_CALL;
                goto exit;
            }
#ifdef FEMTO_CONTAINER_STATS
            /* the helper's time is not the interpreter's */
            _stats_add(flow, stats_instructions, stats_mark);
            stats_instructions = 0;
#endif
            regmap[0] = (*(call))(flow, regmap);
#ifdef FEMTO_CONTAINER_STATS
            stats_mark = f12r_stats_clock();
#endif
            if (flow->flow_flags & FC_FLOW_ABORT) {
                res = FC_ABORT;
                goto exit;
            }
            break;
        case 1:
            /* eBPF-to-eBPF call */
            /* This saved the instr and reg 6-10 (10 is the stack pointer) */
            res = _save_stack_frame(flow, instr, regmap);
            if (res) {
                /* Out of calls */
                goto exit;
            }
#ifdef LOG_TRACE
            function_stack[function_stack_index++] = current_function;
#endif
            /* The offset field holds the callee's function table index,
             * checked by f12r_verify_preflight() */
            current_function = &femtoc->function_info[(uint16_t)instr->offset];
            /* The actual jump (this is one infront of the target function
             * since we call CONT later which advances the instr pointer)
             */
            instr += instr->immediate;
            regmap[10] += current_function->stack_size;
            if ((intptr_t) regmap[10] > (intptr_t)(flow->stack + flow->stack_size)) {
                res = FC_OUT_OF_STACK;
                goto exit;
            }
#ifdef FEMTO_CONTAINER_STACK_USAGE
            _stack_usage(flow, regmap[10]);
#endif
            break;
        case 2:
            puts("Calling helpers based on their BTF ID is not supported");
            res = FC_ILLEGAL_CALL;
            goto exit;
        default:
            res = FC_ILLEGAL_CALL;
            goto exit;
    }
    CONT;
OPCODE_RETURN:
    bool suc = _restore_stack_frame(flow, &instr, regmap);
    if (!suc) {
      goto exit;
    }
#ifdef LOG_TRACE
    current_function = function_stack[--function_stack_index];
#endif
    CONT;

invalid_instruction:
    printf("Femto-Container: invalid instruction 0x%02x at offset %ld\n",
           instr->opcode,
           (long)((uintptr_t)instr - (uintptr_t)f12r_text(femtoc)));
    res = FC_ILLEGAL_INSTRUCTION;
    goto exit;

mem_error:
    res = FC_ILLEGAL_MEM;

exit:
#ifdef FEMTO_CONTAINER_STATS
    _stats_add(flow, stats_instructions, stats_mark);
#endif
    if (res != FC_OK) {
        fc_print_status(res);
        _print_inst_count(femtoc, instr);
    }
    *result = regmap[0];
    return res;
}

