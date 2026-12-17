# Femto-Container Virtual Machine

The Femto-Container virtual machine internals are based on the eBPF and the same
ISA is implemented. This way existing work with compilers and toolchains can be
reused.

## eBPF

The eBPF virtual machine is a simple register based virtual machine. The
specification only includes the instruction set and the registers, no
additional hardware peripherals (including an interrupt controller) are
simulated.

The eBPF speification has ten 64 bit registers and supports arbitrary load and
store. All instructions operate on the register set. All jump instructions
are arbitrary, they jump to an PC relative offset contained within the
instruction.
For an overview of the instructions see the [IO Visor documentation]

The eBPF specification includes one special call instruction. This instruction
is used to call system calls from within the virtual machine. In the
Femto-Container virtual machine it is used to call implementation specific calls
provided by the host system.

## Memory

Femto-Containers shares the memory map of the host system, no address
translation is done. To still provide isolation, every load and store is
checked against the memory regions of the executing flow (an allowlist): the
access must lie completely inside one region that has the required read or
write right, otherwise the execution ends with an error.

A flow has a fixed array of five regions, `f12r_flow_t::regions`, checked in
this order:

| Index | Region | Rights |
|---|---|---|
| `FC_REGION_STACK` | the flow's stack | read/write |
| `FC_REGION_RW` | the container's `.data` and `.bss` | read/write |
| `FC_REGION_RO` | the container's `.rodata` | read |
| `FC_REGION_ARG` | the context passed to `f12r_execute()` | read/write |
| `FC_REGION_SCRATCH` | optional extra memory for one execution | set by the caller |

`f12r_execute()` fills all of them except the scratch region. The scratch
region gives a single execution access to more host memory, e.g. a buffer the
VM copies a packet from; only this flow can access it, and it is cleared when
`f12r_execute()` returns:

```C
/* Assumes a flow `flow` of a set up container */
flow->regions[FC_REGION_SCRATCH] = (f12r_mem_region_t){
    .start = buf, .len = buf_len, .flag = FC_MEM_REGION_READ,
};
f12r_execute(flow, &ctx, sizeof(ctx), &result, "copy_in");
```

A helper that dereferences a pointer the VM passed must check it first, with
the same check the interpreter applies:

```C
if (!f12r_check_access(flow, ptr, len, FC_MEM_REGION_WRITE)) {
    /* reject: the VM may not write there */
}
```

There is no memory shared with every flow besides the container's own
sections.

## Function calls

eBPF-to-eBPF calls go through the image's function table: the generator
(`tools/gen_embpf.py`) stores the callee's index in the call instruction's
offset field (image format version 2), and the preflight check rejects an
index that is out of range or does not name the function at the call target.
`f12r_execute()` looks the entry function up by name; to call a function
often, resolve it once with `f12r_function_by_name()` and run it with
`f12r_execute_fn()`.

A flow may limit the number of taken branches per execution
(`f12r_flow_t::branch_limit`, 0: unlimited); exceeding it ends the execution
with `FC_OUT_OF_BRANCHES`.

## Pointers

Internally the Femto-Container virtual machine is a 64 bit architecture,
identical to eBPF. This poses a problem when sharing structs containing pointers
from non 64 bit architectures: Within the virtual machine a pointer is 64 bit
wide, outside the virtual machine it can be between 16 and 64 bit wide. Sharing
structs between the host and the virtual machine with pointers in them can cause
the issue that the host and the virtual machine disagree about the size of the
struct.

To ensure that pointers always occupy at least 64 bit an union between a 64 bit
integer and the required pointer is used.

## Statistics

Built with `FEMTO_CONTAINER_STATS`, an execution adds the instructions it ran
and its time in the interpreter (without the helpers it called) to the
`f12r_stats_t` that `f12r_flow_t::stats` points to (NULL: none). The user
implements the clock, `uint32_t f12r_stats_clock(void)`. Without the flag
nothing of this is compiled in.

Built with `FEMTO_CONTAINER_STACK_USAGE`, the interpreter records in
`f12r_flow_t::stack_max` the most stack an execution of the flow used: the
stack frames of the deepest chain of eBPF-to-eBPF calls, as the stack check
counts them. It only raises the value; the user reads and clears it. The
smallest `stack_size` that runs the same executions is this value. Without
the flag nothing of this is compiled in.

[IO Visor documentation](https://github.com/iovisor/bpf-docs/blob/master/eBPF.md)
