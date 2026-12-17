# Femto-Container best practices

This is a rough collection of best practices and gotchas when dealing with
Femto-Containers.

## Sharing Structs

When sharing data structs between Femto-Containers, make sure to always use
fixed width data types (`uint8_t` to `uint64_t` and their signed counterparts).
The architecture of the host system can be different enough that the width of a
word is different than what is used by the compiler inside the virtual machine.
The size of an `int` data type can thus be different on the host system and the
virtual machine.

## Sharing Memory

Host memory can be shared directly with one execution through the flow's
scratch region (`flow->regions[FC_REGION_SCRATCH]`, see
[virtual_machine.md](virtual_machine.md#memory)) or the context passed to
`f12r_execute()`. This is the fastest way to get data inside the container.
Memory the virtual machine should keep across executions belongs in its own
`.data`/`.bss`. Helpers must check every pointer the virtual machine passes
with `f12r_check_access()` before they use it.
