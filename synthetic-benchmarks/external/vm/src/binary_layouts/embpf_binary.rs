use core::ffi::CStr;

use alloc::collections::VecDeque;

use crate::{binary_layouts::StackSizeProvider, lib::*};
use log::debug;

use crate::ebpf::{self, InsnLike};

use super::{Binary, CallRetInstructionHandler, SectionAccessor, LddwdrInstructionHandler};

/// Header at the start of an emBPF image, identical to femto's
/// `f12r_header_t` (femtocontainer.h, `FC_IMAGE_VERSION` 2): packed, 32 bytes.
#[derive(Copy, Clone, Debug)]
#[repr(C, packed)]
pub(crate) struct EmBPFHeader {
    /// Magic number, the bytes "mBPF" ([`EMBPF_MAGIC`])
    pub magic: [u8; 4],
    /// Image format version ([`EMBPF_VERSION`])
    pub version: u32,
    pub flags: u32,
    /// Length of the data section
    pub data_len: u32,
    /// Length of the bss section
    pub bss_len: u32,
    /// Length of the rodata section
    pub rodata_len: u32,
    /// Length of the text section
    pub text_len: u32,
    /// Number of entries in the function table
    pub function_count: u16,
    /// Number of femto data relocations after the function table
    pub relocation_count: u16,
}

// Same sizes as femto's packed structs
const _: () = assert!(core::mem::size_of::<EmBPFHeader>() == 32);
const _: () = assert!(core::mem::size_of::<EmBPFFunctionInfo>() == 12);

/// `FC_IMAGE_MAGIC`
pub(crate) const EMBPF_MAGIC: [u8; 4] = *b"mBPF";
/// `FC_IMAGE_VERSION`: 32-bit offsets in the function table (1), callee's
/// function table index in a call's offset field (2; unused here, calls are
/// resolved through their immediate)
pub(crate) const EMBPF_VERSION: u32 = 2;

impl core::fmt::Display for EmBPFHeader {
    fn fmt(&self, f: &mut core::fmt::Formatter<'_>) -> core::fmt::Result {
        let h = *self;
        write!(
            f,
            "Magic: {:?}, Version: {}, Flags: {:#x}, Data Length: {:#x}, Bss Length {:#x}, Rodata Length: {:#x}, Text Length: {:#x}, Functions: {}, Relocations: {}",
            h.magic, { h.version }, { h.flags }, { h.data_len }, { h.bss_len }, { h.rodata_len }, { h.text_len }, { h.function_count }, { h.relocation_count }
        )
    }
}

/// Function table entry, identical to femto's `f12r_function_t`: packed,
/// 12 bytes.
#[derive(Copy, Clone, Debug)]
#[repr(C, packed)]
struct EmBPFFunctionInfo {
    /// Offset of the name (NUL terminated) in .rodata
    name_offset: u32,
    flags: u16,
    /// Start of the function in .text, in bytes
    text_offset: u32,
    /// Stack the function needs
    stack_size: u16,
}

/// Reads and checks the header of an emBPF image: magic, version, no femto
/// data relocations (micro-bpf does not apply them) and section lengths that
/// fit the image.
pub(crate) fn parse_header(prog: &[u8]) -> Result<EmBPFHeader, &'static str> {
    let header_size = core::mem::size_of::<EmBPFHeader>();
    if prog.len() < header_size {
        return Err("emBPF image shorter than its header");
    }
    // packed struct: alignment 1, any address is fine
    let header = unsafe { core::ptr::read_unaligned(prog.as_ptr() as *const EmBPFHeader) };
    if header.magic != EMBPF_MAGIC {
        return Err("emBPF image has a wrong magic number (expected \"mBPF\")");
    }
    if header.version != EMBPF_VERSION {
        return Err("emBPF image has an unsupported version (expected FC_IMAGE_VERSION 2)");
    }
    if header.relocation_count != 0 {
        return Err("emBPF image has data relocations, which micro-bpf does not support");
    }
    let end = header_size as u64
        + header.data_len as u64
        + header.rodata_len as u64
        + header.text_len as u64
        + header.function_count as u64 * core::mem::size_of::<EmBPFFunctionInfo>() as u64;
    if (prog.len() as u64) < end {
        return Err("emBPF image shorter than its header says");
    }
    Ok(header)
}

/// Allows for parsing out the headers of the eBPF binaries that follow the
/// Femto-Containers custom binary layout. This layout consists of a header [`FcBytecodeHeader`]
/// containing information about the sections and their lengths present in the
/// binary, followed by the bytes of the sections without any relocation information.
pub struct EmBPFBinary<'a> {
    mutable_data: Vec<u8>,
    text_offset: (usize, usize),
    rodata_offset: (usize, usize),
    data_offset: (usize, usize),
    bss_offset: (usize, usize),
    prog_len: usize,
    stack_frames: VecDeque<(usize, [u64; 5])>,
    function_info: &'a[EmBPFFunctionInfo],
}

impl core::fmt::Display for EmBPFBinary<'_> {
    fn fmt(&self, f: &mut core::fmt::Formatter<'_>) -> core::fmt::Result {
        write!(
            f,
            "EmBPFBinary:
             Text Section: (offset (prog): {:#x}, len: {:#x})
             Data Section: (offset (mutable_data): {:#x}, len: {:#x})
             Rodata Section: (offset (prog): {:#x}, len: {:#x})
             Bss Section: (offset (mutable_data): {:#x}, len: {:#x})
             Program Length: {:#x}",
            self.text_offset.0,
            self.text_offset.1,
            self.data_offset.0,
            self.data_offset.1,
            self.rodata_offset.0,
            self.rodata_offset.1,
            self.bss_offset.0,
            self.bss_offset.1,
            self.prog_len
        )
    }
}

impl<'a> EmBPFBinary<'a> {
    pub fn new(prog: &'a[u8]) -> Result<Self, Error> {
        let header = parse_header(prog).map_err(|e| Error::new(ErrorKind::Other, e))?;
        let header_size = core::mem::size_of::<EmBPFHeader>();

        debug!("Bytecode Header: \n{}", header);

        // offsets into mutable_data
        let data_offset = 0;
        let bss_offset = header.data_len as usize;
        // offsets into prog
        let rodata_offset = header_size + header.data_len as usize;
        let text_offset = rodata_offset + header.rodata_len as usize;
        let function_info_offset = text_offset + header.text_len as usize;

        let mut mutable_data: Vec<u8> = prog[header_size..rodata_offset].to_vec();
        mutable_data.resize(mutable_data.len() + header.bss_len as usize, 0);

        // EmBPFFunctionInfo is packed (alignment 1), and parse_header checked
        // that the table lies within prog
        let function_info = unsafe {
            alloc::slice::from_raw_parts(
                prog[function_info_offset..].as_ptr() as *const EmBPFFunctionInfo,
                header.function_count as usize,
            )
        };

        let program = EmBPFBinary {
            rodata_offset: (rodata_offset, header.rodata_len as usize),
            text_offset: (text_offset, header.text_len as usize),
            data_offset: (data_offset, header.data_len as usize),
            bss_offset: (bss_offset, header.bss_len as usize),
            prog_len: header.text_len as usize,
            stack_frames: VecDeque::new(),
            mutable_data,
            function_info,
        };

        debug!(
            "Successufully parsed the EmBPFBinary: \n{}",
            program
        );

        Ok(program)
    }
}

impl StackSizeProvider for EmBPFBinary<'_> {
    fn stack_size_by_address(&mut self, insn_ptr: &usize) -> Result<u16, Error> {
        for fi in self.function_info {
            if { fi.text_offset } as usize == *insn_ptr {
                return Ok(fi.stack_size);
            }
        }
        return Err(Error::new(ErrorKind::Other, format!("Could not find a function at offset {}", insn_ptr)));
    }

    fn stack_size_by_name(&mut self, prog: &[u8], name: &str) -> Result<u16, Error> {
        for fi in self.function_info {
            let target_name = match CStr::from_bytes_until_nul(self.get_rodata_section(prog)?.get({ fi.name_offset } as usize..).unwrap_or(&[])) {
                Ok(t) => t,
                Err(_) => {
                    return Err(
                        Error::new(
                            ErrorKind::Other,
                            format!("Error parsing function name for name offset: {}!", { fi.name_offset }),
                            )
                        )
                }
            };
            if target_name.to_str().unwrap() == name {
                return Ok(fi.stack_size);
            }
        }
        return Err(Error::new(ErrorKind::Other, format!("Could not find a function with name {}", name)));
    }
}

impl SectionAccessor for EmBPFBinary<'_> {
    #[inline(always)]
    fn get_rodata_section<'a>(&self, program: &'a [u8]) -> Result<&'a [u8], Error> {
        Ok(&program[self.rodata_offset.0..(self.rodata_offset.0 + self.rodata_offset.1)])
    }
    #[inline(always)]
    fn get_text_section<'a>(&self, program: &'a [u8]) -> Result<&'a [u8], Error> {
        Ok(&program[self.text_offset.0..(self.text_offset.0 + self.text_offset.1)])
    }
    #[inline(always)]
    fn get_data_section<'a>(&'a self) -> Result<&'a [u8], Error> {
        Ok(&self.mutable_data[self.data_offset.0..(self.data_offset.0 + self.data_offset.1)])
    }
    #[inline(always)]
    fn get_bss_section<'a>(&'a self) -> Result<&'a [u8], Error> {
        Ok(&self.mutable_data[self.bss_offset.0..(self.bss_offset.0 + self.bss_offset.1)])
    }
}

impl CallRetInstructionHandler for EmBPFBinary<'_> {
    fn handle_call_instruction(
        &mut self,
        _program: &[u8],
        insn_ptr: &mut usize,
        insn: &dyn InsnLike,
        reg: &mut [u64],
        helpers: &alloc::collections::BTreeMap<u32, ebpf::Helper>,
        insn_ptr_step_size: usize,
    ) -> Result<(), Error> {
        match insn.src() {
            0 => {
                if let Some(function) = helpers.get(&(insn.imm() as u32)) {
                    reg[0] = function(reg[1], reg[2], reg[3], reg[4], reg[5]);
                } else {
                    Err(Error::new(
                        ErrorKind::Other,
                        format!(
                            "Error: unknown helper function (id: {:#x})",
                            insn.imm() as u32
                        ),
                    ))?;
                }
            }
            1 => {
                if self.stack_frames.len() >= ebpf::MAX_DEPTH {
                    return Err(Error::new(ErrorKind::Other, "Error: calldepth exeeded!"))
                }
                self.stack_frames.push_back((
                        *insn_ptr,
                        reg[6..=10].try_into().expect("Error saving registers")
                     ));
                *insn_ptr =
                    ((*insn_ptr as i32 + insn.imm() * insn_ptr_step_size as i32) as usize) as usize;
                let stack_size = self.stack_size_by_address(insn_ptr as &usize)?;
                reg[10] += stack_size as u64;
            }
            2 => {
                    Err(Error::new(
                        ErrorKind::Other,
                        "Error: calling helper function by their BTF ID is not supported!",
                    ))?;
            }
            _ => {
                Err(Error::new(
                    ErrorKind::Other,
                    format!(
                        "Error: invalid CALL src register value: (src: {})",
                        insn.src() as u32
                    ),
                ))?;
            }
        }
        Ok(())
    }
    fn handle_calles_instruction(
        &mut self,
        _program: &[u8],
        insn_ptr: &mut usize,
        insn: &dyn InsnLike,
        reg: &mut [u64],
        _helpers: &alloc::collections::BTreeMap<u32, ebpf::Helper>,
        insn_ptr_step_size: usize,
    ) -> Result<(), Error> {
        assert!(insn.src() == 1);
        if self.stack_frames.len() >= ebpf::MAX_DEPTH {
            return Err(Error::new(ErrorKind::Other, "Error: calldepth exeeded!"))
        }
        self.stack_frames.push_back((
                *insn_ptr,
                reg[6..=10].try_into().expect("Error saving registers")
             ));
        reg[10] += insn.off() as u64;
        *insn_ptr = ((*insn_ptr as i32 + insn.imm() * insn_ptr_step_size as i32) as usize) as usize;
        Ok(())
    }
    fn handle_ret_instruction(
        &mut self,
        _program: &[u8],
        _insn_ptr: &mut usize,
        _insn: &dyn InsnLike,
        reg: &mut [u64],
        _helpers: &BTreeMap<u32, ebpf::Helper>,
        _insn_ptr_step_size: usize,
    ) -> Option<usize> {
        if self.stack_frames.is_empty() {
            return None
        }
        match self.stack_frames.pop_back() {
            Some((i, regs)) => {
                reg[6..=10].copy_from_slice(&regs[..]);
                return Some(i);
            }
            None => return None,
        }
    }

}

impl LddwdrInstructionHandler for EmBPFBinary<'_> {
    #[inline(always)]
    fn handle_lddwd_instruction(
        &self,
        _program: &[u8],
        insn: &dyn InsnLike,
        next_insn: &dyn InsnLike,
        dst: usize,
        insn_ptr: &mut usize,
        reg: &mut [u64],
    ) -> Result<(), Error> {
        *insn_ptr += ebpf::INSN_SIZE;
        reg[dst] = self.mutable_data.as_ptr() as u64
            + self.data_offset.0 as u64
            + ((insn.imm() as u32) as u64)
            + ((next_insn.imm() as u64) << 32);

        Ok(())
    }

    #[inline(always)]
    fn handle_lddwr_instruction(
        &self,
        program: &[u8],
        insn: &dyn InsnLike,
        next_insn: &dyn InsnLike,
        dst: usize,
        insn_ptr: &mut usize,
        reg: &mut [u64],
    ) -> Result<(), Error> {
        *insn_ptr += ebpf::INSN_SIZE;
        reg[dst] = program.as_ptr() as u64
            + self.rodata_offset.0 as u64
            + ((insn.imm() as u32) as u64)
            + ((next_insn.imm() as u64) << 32);
        Ok(())
    }

    #[inline(always)]
    fn handle_lddwb_instruction(
        &self,
        _program: &[u8],
        insn: &dyn InsnLike,
        next_insn: &dyn InsnLike,
        dst: usize,
        insn_ptr: &mut usize,
        reg: &mut [u64],
    ) -> Result<(), Error> {
        *insn_ptr += ebpf::INSN_SIZE;
        reg[dst] = self.mutable_data.as_ptr() as u64
            + self.bss_offset.0 as u64
            + ((insn.imm() as u32) as u64)
            + ((next_insn.imm() as u64) << 32);
        Ok(())
    }
}

impl Binary for EmBPFBinary<'_>{}
