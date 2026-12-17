//! This module defines the three different supported layouts of the eBPF
//! bytecode files that can be processed by the vm:
//! - only `.text` section - the VM only executes the instructions present
//!   directly in that section and cannot access `.data` or `.rodata` or call
//!   non-pc relative, non-inlined functions.
//! - using Femto-Containers header - the eBPF binary has the custom format first
//!   introduced by Femto-Containers (link
//!   here)[https://github.com/future-proof-iot/middleware2022-femtocontainers/tree/main]
//! - using a custom extended header containing function call relocations for
//!   non-inlined, non-pc-relative function calls and specifying allowed helper
//!   functions.
//! - using a raw ELF file and performing relocations before execution based
//!   on the relocation information specified in the binary.
//!
//! In order to avoid duplicating the interpreter to support all of these different
//! layouts, I introduced a new version of the interpreter which uses the
//! strategy pattern to change the behaviour of the interpreter based on the
//! binary layout that it is operating on. The two main things that need to change
//! are:
//! - accessing instructions from `.text` section. Different layouts have header
//!   sections that change the offset at which the first executable instruction is
//!   located in the loaded program buffer.
//! - handling funtion calls and load/store instruction is layout specific


use crate::ebpf::{self, InsnLike};
use alloc::collections::BTreeMap;
use crate::lib::*;

mod raw_elf_file_binary;
pub use self::raw_elf_file_binary::RawElfFileBinary;

mod femtocontainers_binary;
pub use self::femtocontainers_binary::{FemtoContainersBinary};

pub(crate) mod embpf_binary;
pub use self::embpf_binary::{EmBPFBinary};

mod common;
mod extended_header_binary;
pub use self::extended_header_binary::ExtendedHeaderBinary;

mod text_section_only_binary;

pub trait Binary: SectionAccessor + CallRetInstructionHandler + LddwdrInstructionHandler + StackSizeProvider {}

/// Implementations of this trait should provide access to the different sections
/// of the eBPF binary file. The idea is that the structs that we implement
/// for defining behaviour for different binary layouts listed above implement
/// and can be swapped in and out in the generic interpreter.
pub trait SectionAccessor {
    fn get_text_section<'a>(&self, program: &'a [u8]) -> Result<&'a [u8], Error>;
    fn get_data_section<'a>(&'a self) -> Result<&'a [u8], Error>;
    fn get_rodata_section<'a>(&self, program: &'a [u8]) -> Result<&'a [u8], Error>;
    fn get_bss_section<'a>(&'a self) -> Result<&'a [u8], Error> {
        Err(Error::new(ErrorKind::Other, format!("This VM does not support a bss section!")))
    }
}

/// Femto-Containers and my custom extended header layout contain custom instructions
/// (not present in the original eBPF ISA) which allow for executing load instructions
/// from the .data / .rodata sections by using an offset from the
/// start of the section as the immediate operand in the instruction.
///
/// Thanks to this architecture, there is no need for .data / .rodata relocation
/// resolution as the bytecode header contains all necessary infromation (header
/// length and lengths of the sections) so that we can perform a memory access
/// relative to the entire program buffer and read from .data / .rodata sections.
///
/// This trait needs to be implemented by all binary layouts that allow for handling
/// those kinds of special instructions and is used by the generic interpreter
/// to handle those. The default impelementation returns an error because by
/// default the binaries shouldn't contain those custom instructions.
pub trait LddwdrInstructionHandler {
    fn handle_lddwd_instruction(
        &self,
        _program: &[u8],
        _insn: &dyn InsnLike,
        _next_insn: &dyn InsnLike,
        _dst: usize,
        _insn_ptr: &mut usize,
        _reg: &mut [u64],
    ) -> Result<(), Error> {
        return Err(Error::new(
            ErrorKind::Other,
            "LDDWD instruction not supported in this binary layout",
        ));
    }
    fn handle_lddwr_instruction(
        &self,
        _program: &[u8],
        _insn: &dyn InsnLike,
        _next_insn: &dyn InsnLike,
        _dst: usize,
        _insn_ptr: &mut usize,
        _reg: &mut [u64],
    ) -> Result<(), Error> {
        return Err(Error::new(
            ErrorKind::Other,
            "LDDWR instruction not supported in this binary layout",
        ));
    }
    fn handle_lddwb_instruction(
        &self,
        _program: &[u8],
        _insn: &dyn InsnLike,
        _next_insn: &dyn InsnLike,
        _dst: usize,
        _insn_ptr: &mut usize,
        _reg: &mut [u64],
    ) -> Result<(), Error> {
        return Err(Error::new(
            ErrorKind::Other,
            "LDDWB instruction not supported in this binary layout",
        ));
    }
}

/// Different binary layouts deal differently with function calls. For instance,
/// the raw ELF file layout requires relocations to be performed before execution,
/// but then it does support non-inlined, non-pc-relative function calls.
/// The extended interpreter has a list of relocated calls and performs a lookup
/// there to see if the call relocation can be resolved. Femto-Containers layout
/// only supports helper function calls and pc-relative static function calls.
pub trait CallRetInstructionHandler {
    fn handle_call_instruction(
        &mut self,
        program: &[u8],
        insn_ptr: &mut usize,
        insn: &dyn InsnLike,
        reg: &mut [u64],
        helpers: &BTreeMap<u32, ebpf::Helper>,
        insn_ptr_step_size: usize,
    ) -> Result<(), Error>;
    fn handle_calles_instruction(
        &mut self,
        _program: &[u8],
        _insn_ptr: &mut usize,
        _insn: &dyn InsnLike,
        _reg: &mut [u64],
        _helpers: &BTreeMap<u32, ebpf::Helper>,
        _insn_ptr_step_size: usize,
    ) -> Result<(), Error> {
        return Err(Error::new(ErrorKind::Other, "CALL with an encoded stack not supported!"));
    }
    fn handle_ret_instruction(
        &mut self,
        _program: &[u8],
        _insn_ptr: &mut usize,
        _insn: &dyn InsnLike,
        _reg: &mut [u64],
        _helpers: &BTreeMap<u32, ebpf::Helper>,
        _insn_ptr_step_size: usize,
    ) -> Option<usize> {
        unimplemented!();
    }
}

pub trait StackSizeProvider {
    fn stack_size_by_address(&mut self, _insn_ptr: &usize) -> Result<u16, Error> {
        return Err(Error::new(ErrorKind::Other, "Determining the stack size not supported!"))
    }
    fn stack_size_by_name(&mut self, _prog: &[u8], _name: &str) -> Result<u16, Error> {
        return Err(Error::new(ErrorKind::Other, "Determining the stack size not supported!"))
    }
}

