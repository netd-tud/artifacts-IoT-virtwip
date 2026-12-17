// SPDX-License-Identifier: (Apache-2.0 OR MIT)
// Copyright 2024 Szymon Kubica <szymo.kubica@gmail.com>
//      (ARM thumbv7em architecture 32bit encoding implementation)

use crate::thumb_16bit_encoding::Emittable;
use crate::thumbv7em::Condition;
use crate::{jit_thumbv7em::emit, JitMemory};

use crate::lib::*;

// This module contains the thumb2 opcodes and concrete instruction.
//
// A opcode contains only field whoes position and length is shared among
// multiple instructions. The opcodes are organized hierarchically.
// Static information like magic bits, that express which instruction is represented,
// are part of the type. Runtime information that is encoded in the opcode is
// passed via the constructor.
// This opcode hierarchy follows the arm manual. Each table starting from A5.3 is
// represented by an opcode.
//
// An encoding represents a group of instructions that share all fields.
// To create a concrete instruction a new instruction, create a new type alias
// that combines an encoding with an opcode.

/// An opcode that contains a register.
trait OpcodeOneReg {
    fn new(reg: u8) -> Self;
}

/// An opcode that contains two register
trait OpcodeTwoReg {
    fn new(reg1: u8, reg2: u8) -> Self;
}

/// An opcode that contains an immediate value.
trait OpcodeImm {
    fn new(imm: u8) -> Self;
}

/// An opcode that contains an immediate value and a register.
trait OpcodeOneRegImm {
    fn new(reg: u8, imm: u8) -> Self;
}

/// An opcode that contains no data generated at runtime.
trait OpcodeNoParam {
    fn new() -> Self;
}

/// This is the top level opcode. It is shared by all other opcodes.
/// Child opcodes fill in the generics accordingly.
/// Instruction is laid out as follows:
/// 111|--|-------|----|-|--------------|
/// ___ ^op1___^op2_____^op
#[derive(Debug, Clone, Copy)]
pub struct Thumb32Opcode<const OP1: u8, const OP2: u8, const OP: u8> {}

impl<const OP1: u8, const OP2: u8, const OP: u8> OpcodeNoParam for Thumb32Opcode<OP1, OP2, OP> {
    fn new() -> Self {
        Thumb32Opcode {}
    }
}

impl<const OP1: u8, const OP2: u8, const OP: u8> Into<u32> for Thumb32Opcode<OP1, OP2, OP> {
    fn into(self) -> u32 {
        // We turn the encoding into a mask that is compatible with the Little
        // Endian encoding used in the other implemntations of the Emittable trait.
        // The way it works is that the most significant word of the instruction
        // is written in the lower bits and the lowest 16 bits of the actual
        // encoding are written into the 16 most significant bits. That way,
        // the opcode can be 'encrusted' into the generated encoding by simply
        // using |= (as it already has the words reordered properly)
        let mut encoding = 0;
        // first encode the lower word
        encoding |= (OP as u32 & 0b1) << 15;
        encoding <<= 16; // We now shift the lower bits and write the higher bits
        encoding |= (OP2 as u32 & 0b1111111) << 4;
        encoding |= (OP1 as u32 & 0b11) << 11;
        encoding |= 0b111 << 13; // Indicates that we have a 32-bit instruction
        encoding
    }
}
 
/// Manual: A5.3.4 Branches and miscellaneous control
/// 111|10|-------|----||1|---|------------|
/// _______^op1____________^op2
#[derive(Debug, Clone, Copy)]
pub struct BranchAndMiscControllOpcode<const OP1: u8, const OP2: u8> {
    // op1: 10 op2: xxxx xxx op: 1
    class_opcode: Thumb32Opcode<0b10, 0b0000000, 0b1>,
}

impl<const OP1: u8, const OP2: u8> OpcodeNoParam for BranchAndMiscControllOpcode<OP1, OP2> {
    fn new() -> Self {
        BranchAndMiscControllOpcode { 
            class_opcode: Thumb32Opcode { },
        }
    }
}

impl<const OP1: u8, const OP2: u8> Into<u32> for BranchAndMiscControllOpcode<OP1, OP2>{
    fn into(self) -> u32 {
        let mut encoding = 0;
        // first encode the lower word
        encoding |= (OP2 as u32 & 0b111) << 12;
        encoding <<= 16;
        encoding |= (OP1 as u32 & 0b1111111) << 4;

        let class_opcode: u32 = self.class_opcode.into();
        encoding |= class_opcode;
        encoding
    }
}

/// Manual: A5.3.14 Multiply, and multiply accumulate
/// 111|1101|10|---|----||----|----|00|--|----|
/// ____________^op1______^Ra__________^op2
#[derive(Debug, Clone, Copy)]
pub struct MulAndAccSubOpcode<const OP1: u8, const OP2: u8> {
    // op1: 11 op2: 0110XXX op: X
    class_opcode: Thumb32Opcode<0b11, 0b0110000, 0b0>,
    ra: u8,
}

impl<const OP1: u8, const OP2: u8> OpcodeOneReg for MulAndAccSubOpcode<OP1, OP2> {
    fn new(ra: u8) -> Self {
        MulAndAccSubOpcode {
            class_opcode: Thumb32Opcode {},
            ra,
        }
    }
}

impl<const OP1: u8, const OP2: u8> Into<u32> for MulAndAccSubOpcode<OP1, OP2> {
    fn into(self) -> u32 {
        let mut encoding = 0;

        encoding |= (OP2 as u32 & 0b11) << 4;
        encoding |= 0b00 << 6;
        encoding |= (self.ra as u32 & 0b1111) << 12;

        encoding <<= 16;
        encoding |= (OP1 as u32 & 0b111) << 4;

        let class_opcode: u32 = self.class_opcode.into();
        encoding |= class_opcode;
        encoding
    }
}

/// Manual: A5.3.15 Long multiply, long multiply accumulate, and divide
/// 111|1101|11|---|----||--------|----|----|
/// ____________^op1_______________^op2
#[derive(Debug, Clone, Copy)]
pub struct LongMulAndDivOpcode<const OP1: u8, const OP2: u8> {
    // op1: 11 op2: 0111 xxx op: x
    class_opcode: Thumb32Opcode<0b11, 0b0111000, 0b0>,
}

impl<const OP1: u8, const OP2: u8> OpcodeNoParam for LongMulAndDivOpcode<OP1, OP2> {
    fn new() -> Self {
        LongMulAndDivOpcode { class_opcode: Thumb32Opcode {  } }
    }
}

impl<const OP1: u8, const OP2: u8> Into<u32> for LongMulAndDivOpcode<OP1, OP2> {
    fn into(self) -> u32 {
        let mut encoding = 0;

        encoding |= (OP2 as u32 & 0b1111) << 4;

        encoding <<= 16;
        encoding |= (OP1 as u32 & 0b111) << 4;

        let class_opcode: u32 = self.class_opcode.into();
        encoding |= class_opcode;
        encoding
    }
}

/// Manual: A5.3.12 Data processing (register)
/// 111|1101|0|----|----||1111|----|----|----
/// ___________^op1_^Rn_____________^op2
#[derive(Debug, Clone, Copy)]
pub struct DataProcessingRegOpcode<const OP1: u8, const OP2: u8> {
    // op1: 11 op2: 010x xxx op: x
    class_opcode: Thumb32Opcode<0b11, 0b0100000, 0b0>,
    rn: u8,
}

impl<const OP1: u8, const OP2: u8> OpcodeOneReg for DataProcessingRegOpcode<OP1, OP2> {
    fn new(rn: u8) -> Self {
        DataProcessingRegOpcode {
            class_opcode: Thumb32Opcode {},
            rn,
        }
    }
}

impl<const OP1: u8, const OP2: u8> Into<u32> for DataProcessingRegOpcode<OP1, OP2> {
    fn into(self) -> u32 {
        let mut encoding = 0;

        encoding |= (OP2 as u32 & 0b1111) << 4;
        encoding |= 0b1111 << 12;

        encoding <<= 16;
        encoding |= self.rn as u32 & 0b1111;
        encoding |= (OP1 as u32 & 0b1111) << 4;

        let class_opcode: u32 = self.class_opcode.into();
        encoding |= class_opcode;
        encoding

    }
}

/// This opcode is used by the data processing instructions that work on
/// three registers and optionally shift one of the registers by an immediate
/// Manual: A5.3.11 Data processing (shifted register)
/// 111|0101|----|S|----||----|----|--------|
/// _________^op----^Rn________^Rd
#[derive(Debug, Clone, Copy)]
pub struct DataProcessingShiftedRegOpcode<const OP: u8, const S: bool> {
    // op1: 01 op2: 01xx xxx op: x
    class_opcode: Thumb32Opcode<0b01, 0b0100000, 0b0>,
    rn: u8,
    rd: u8,
}

impl<const OP: u8, const S: bool> OpcodeTwoReg for DataProcessingShiftedRegOpcode<OP, S> {
    fn new(rn: u8, rd: u8) -> Self {
        DataProcessingShiftedRegOpcode {
            class_opcode: Thumb32Opcode{},
            rn,
            rd,
        }
    }
}

impl<const OP: u8, const S: bool> Into<u32> for DataProcessingShiftedRegOpcode<OP, S> {
    fn into(self) -> u32 {
        let mut encoding = 0;

        encoding |= (self.rd as u32 & 0b1111) << 8;
        encoding <<= 16;

        encoding |= self.rn as u32 & 0b1111;
        encoding |= (S as u32 & 0b1) << 4;
        encoding |= (OP as u32 & 0b1111) << 5;


        let class_opcode: u32 = self.class_opcode.into();
        encoding |= class_opcode;
        encoding
    }
}

/// This encoding is used to move a register into another and optionally shift
/// it by an immediate.
/// Manual: A5.3.11 Data processing (shifted register) (continued)
/// 111|01010010|-|1111||-|---|----|--|--|----|
/// _______________________^imm3_imm2^_^type
#[derive(Debug, Clone, Copy)]
pub struct MoveRegAndImmShiftsOpcode<const ST: u8> {
    // op: 0010 rn: 1111 rd: xxxx (Table A5-22)
    class_opcode: DataProcessingShiftedRegOpcode<0b0010, false>,
    imm5: u8,
}

impl<const ST: u8> OpcodeOneRegImm for MoveRegAndImmShiftsOpcode<ST> {
    fn new(rd: u8, imm5: u8) -> Self {
        assert!(imm5 < (1 << 5));
        MoveRegAndImmShiftsOpcode {
            // rn must be 0b1111
            class_opcode: DataProcessingShiftedRegOpcode::new(0b1111, rd),
            imm5,
        }
    }
}

impl<const ST: u8> Into<u32> for MoveRegAndImmShiftsOpcode<ST> {
    fn into(self) -> u32 {
        let mut encoding = 0;
        let imm2 = (self.imm5 & 0b11) as u32;
        let imm3 = ((self.imm5 >> 2) & 0b111) as u32;

        // Little Endian => lower word => shift => higher word
        encoding |= (ST as u32 & 0b11) << 4;
        encoding |= imm2 << 6;
        encoding |= imm3 << 12;
        encoding <<= 16;
        
        let class_opcode: u32 = self.class_opcode.into();
        encoding |= class_opcode;
        encoding
    }
}

/// Manual: A5.3.3 Data processing (plain binary immediate)
/// 111|10|-|1|-----|----||0|---------------|
/// _________op^____^rn
#[derive(Debug, Clone, Copy)]
pub struct DataProcessingBinImmOpcode<const OP: u8> {
    // op1: 10 op2: x1xx xxx op: 0
    class_opcode: Thumb32Opcode<0b10, 0b0100000, 0b0>,
    rn: u8,
}

impl<const OP: u8> OpcodeOneReg for DataProcessingBinImmOpcode<OP> {
    fn new(rn: u8) -> Self {
        DataProcessingBinImmOpcode {
            class_opcode: Thumb32Opcode {},
            rn
        }
    }
}

impl<const OP: u8> Into<u32> for DataProcessingBinImmOpcode<OP> {
    fn into(self) -> u32 {
        let mut encoding = 0;

        // Because of the endianness of the machine (we are in Little Endian)
        // we need to encode the two words in reverse order.

        // We first write the lower word
        encoding <<= 16;
        // We then write the higher word
        encoding |= self.rn as u32 & 0b1111;
        encoding |= (OP as u32 & 0b11111) << 4;

        let opcode_encoding: u32 = self.class_opcode.into();
        encoding |= opcode_encoding;
        encoding
    }
}

/// Manual: A5.3.10 Store single data item
/// 111|1100|0|---|0|----||----|-------|------|
/// ________op1^________________^op2
#[derive(Debug, Clone, Copy)]
pub struct StoreSingleDataItemOpcode<const OP1: u8, const OP2: u8> {
    // op1: 11 op2: 000x xx0 op: x
    class_opcode: Thumb32Opcode<0b11, 0b0000000, 0b0>
}

impl<const OP1: u8, const OP2: u8> OpcodeNoParam for StoreSingleDataItemOpcode<OP1, OP2> {
    fn new() -> Self {
        StoreSingleDataItemOpcode {
            class_opcode: Thumb32Opcode {},
        }
    }
}

impl<const OP1: u8, const OP2: u8> Into<u32> for StoreSingleDataItemOpcode<OP1, OP2> {
    fn into(self) -> u32 {
        let mut encoding = 0;

        // Because of the endianness of the machine (we are in Little Endian)
        // we need to encode the two words in reverse order.

        // We first write the lower word
        encoding |= (OP2 as u32 & 0b111111) << 6;
        encoding <<= 16;
        // We then write the higher word
        encoding |= (OP1 as u32 & 0b111) << 5;

        // Now we get the encoded opcode and stamp it on top of the instruction
        let opcode_encoding: u32 = self.class_opcode.into();
        encoding |= opcode_encoding;
        encoding
    }
}

/// This opcode represents three opcodes in the manual:
/// A5.3.9 Load byte, memory hints
/// A5.3.8 Load halfword, unallocated memory hints
/// A5.3.7 Load word
/// They only differ in bits 6:5 in the higher word marked `XX`.
/// 111|1100|--|XX|1|----||----|-------|------|
/// ______op1^_______^rn___^rt__^op2
#[derive(Debug, Clone, Copy)]
pub struct LoadAndMemHintsOpcode<C: Into<u32> + OpcodeNoParam, const OP1: u8, const OP2: u8> {
    class_opcode: C,
    rn: u8,
    rt: u8,
}

impl<C: Into<u32> + OpcodeNoParam, const OP1: u8, const OP2: u8> OpcodeTwoReg for LoadAndMemHintsOpcode<C, OP1, OP2> {
    fn new(rn: u8, rt: u8) -> Self {
        LoadAndMemHintsOpcode {
            class_opcode: C::new(),
            rn,
            rt
        }
    }
}

impl<C: Into<u32> + OpcodeNoParam, const OP1: u8, const OP2: u8> Into<u32> for LoadAndMemHintsOpcode<C, OP1, OP2> {
    fn into(self) -> u32 {
        let mut encoding = 0;

        // Because of the endianness of the machine (we are in Little Endian)
        // we need to encode the two words in reverse order.

        // We first write the lower word
        encoding |= (OP2 as u32 & 0b111111) << 6;
        encoding |= (self.rt as u32 & 0b1111) << 12;
        encoding <<= 16;
        // We then write the higher word
        encoding |= self.rn as u32 & 0b1111;
        encoding |= (OP1 as u32 & 0b11) << 7;

        // Now we get the encoded opcode and stamp it on top of the instruction
        let opcode_encoding: u32 = self.class_opcode.into();
        encoding |= opcode_encoding;
        encoding
    }
}

/// A5.3.9 Load byte, memory hints
/// 111|1100|--|00|1|----||----|-------|------|
/// ______op1^_______^rn___^rt__^op2
// op1: 11 op2: 00xx 001 op: X
type LoadByteMemHintsOpcodeClasss = Thumb32Opcode<0b11, 0b0000001, 0b0>;

/// A5.3.8 Load halfword, unallocated memory hints
/// 111|1100|--|01|1|----||----|-------|------|
/// ______op1^_______^rn___^rt__^op2
// op1: 11 op2: 00xx 011 op: x
type LoadHwUnallocMemHintsOpcodeClass = Thumb32Opcode<0b11, 0b0000011, 0b0>;

/// A5.3.9 Load byte, memory hints
/// 111|1100|--|10|1|----||----|-------|------|
/// ______op1^_______^rn___^rt__^op2
/// In the manual the rt register is not part of the opcode.
/// But all instructions in the table place it at that position, so i put it in
/// the opcode.
// op1: 11 op2: 00xx 101 op: x
type LoadWordOpcodeClass = Thumb32Opcode<0b11, 0b0000101, 0b0>;

/// Manual: A5.3.5 Load/Store multiple
/// 111|1100|--|0|W|L|----||-----------------|
/// ______op1^________^rn
#[derive(Debug, Clone, Copy)]
pub struct LoadStoreMultipleOpcode<const OP: u8, const W: bool, const L: bool> {
    // op1: 01 op2: 00xx 0xx op: x
    class_opcode: Thumb32Opcode<0b01, 0b0000000, 0b0>,
    rn: u8,
}

impl<const OP: u8, const W: bool, const L: bool> OpcodeOneReg for LoadStoreMultipleOpcode<OP, W, L> {
    fn new(rn: u8) -> Self {
        LoadStoreMultipleOpcode {
            class_opcode: Thumb32Opcode {},
            rn,
        }
    }
}

impl<const OP: u8, const W: bool, const L: bool> Into<u32> for LoadStoreMultipleOpcode<OP, W, L> {
    fn into(self) -> u32 {
        let mut encoding = 0;

        // Because of the endianness of the machine (we are in Little Endian)
        // we need to encode the two words in reverse order.

        // We first write the lower word
        encoding <<= 16;
        // We then write the higher word
        encoding |= self.rn as u32 & 0b1111;
        encoding |= (L as u32) << 4;
        encoding |= (W as u32) << 5;
        encoding |= (OP as u32 & 0b11) << 7;

        // Now we get the encoded opcode and stamp it on top of the instruction
        let opcode_encoding: u32 = self.class_opcode.into();
        encoding |= opcode_encoding;
        encoding
    }
}

#[derive(Debug, Clone, Copy)]
pub enum ImmShiftType {
    LSL_MOV = 0b00,
    LSR = 0b01,
    ASR = 0b10,
    // If the shift is a rotate right
    // or a rotate right extended depends on the immediate value
    RRX_ROR = 0b11,
}

pub struct DataProcessingRegEncoding<T: Into<u32> + Copy + OpcodeOneReg> {
    opcode: T,
    rm: u8,
    rd: u8,
}

impl<T: Into<u32> + Copy + OpcodeOneReg> DataProcessingRegEncoding<T> {
    pub fn new(rm: u8, rn: u8, rd: u8) -> Self {
        DataProcessingRegEncoding {
            opcode: T::new(rn),
            rm,
            rd,
        }
    }
}

impl<T: Into<u32> + Copy + OpcodeOneReg> Emittable for DataProcessingRegEncoding<T> {
    fn emit(&self, mem: &mut JitMemory) -> Result<(), Error> {
        let mut encoding = 0;

        // Little Endian: first lower then higher
        encoding |= self.rm as u32 & 0b1111;
        encoding |= (self.rd as u32 & 0b1111) << 8;
        encoding <<= 16;

        let opcode_encoding: u32 = self.opcode.into();
        encoding |= opcode_encoding;
        emit::<u32>(mem, encoding);
        Ok(())
    }
}

type LSLRegOpcode = DataProcessingRegOpcode<0b0000, 0b0000>;
type LSRRegOpcode = DataProcessingRegOpcode<0b0010, 0b0000>;
type ASRRegOpcode = DataProcessingRegOpcode<0b0100, 0b0000>;
type RORRegOpcode = DataProcessingRegOpcode<0b0110, 0b0000>;

pub type LSLRegIns = DataProcessingRegEncoding<LSLRegOpcode>;
pub type LSRRegIns = DataProcessingRegEncoding<LSRRegOpcode>;
pub type ASRRegIns = DataProcessingRegEncoding<ASRRegOpcode>;
pub type RORRegIns = DataProcessingRegEncoding<RORRegOpcode>;

pub struct DataProcessingShiftedRegEncoding<T: Into<u32> + Copy + OpcodeTwoReg> {
    opcode: T,
    rm: u8,
    imm5: u8,
    s_type: ImmShiftType,
}

impl<T: Into<u32> + Copy + OpcodeTwoReg> DataProcessingShiftedRegEncoding<T> {
    pub fn new(rm: u8, rn: u8, rd: u8, imm5: u8, s_type: ImmShiftType) -> Self {
        assert!(imm5 < (1 << 5));
        DataProcessingShiftedRegEncoding { 
            opcode: T::new(rn, rd),
            rm,
            imm5,
            s_type
        }
    }
}

impl<T: Into<u32> + Copy + OpcodeTwoReg> Emittable for DataProcessingShiftedRegEncoding<T> {
    fn emit(&self, mem: &mut JitMemory) -> Result<(), Error> {
        let mut encoding = 0;
        // We first break up the immediate into its parts
        let imm3 = (self.imm5 >> 2 & 0b111) as u32;
        let imm2 = (self.imm5 & 0b11) as u32;

        // Because of the endianness of the machine (we are in Little Endian)
        // we need to encode the two words in reverse order.

        // We first write the lower word
        encoding |= self.rm as u32 & 0b1111;
        encoding |= (self.s_type as u32 & 0b11) << 4;
        encoding |= imm2 << 6;
        encoding |= imm3 << 12;
        encoding <<= 16;

        // Now we get the encoded opcode and stamp it on top of the instruction
        let opcode_encoding: u32 = self.opcode.into();
        encoding |= opcode_encoding;
        emit::<u32>(mem, encoding);
        Ok(())
    }
}

type ANDRegImmShiftOpcode = DataProcessingShiftedRegOpcode<0b0000, false>;
type BICRegImmShiftOpcode = DataProcessingShiftedRegOpcode<0b0001, false>;
type ORRRegImmShiftOpcode = DataProcessingShiftedRegOpcode<0b0010, false>;
type ORNRegImmShiftOpcode = DataProcessingShiftedRegOpcode<0b0011, false>;
type EORRegImmShiftOpcode = DataProcessingShiftedRegOpcode<0b0100, false>;
type ADDRegImmShiftOpcode = DataProcessingShiftedRegOpcode<0b1000, false>;
type ADCRegImmShiftOpcode = DataProcessingShiftedRegOpcode<0b1010, false>;
type SBCRegImmShiftOpcode = DataProcessingShiftedRegOpcode<0b1011, false>;
type SUBRegImmShiftOpcode = DataProcessingShiftedRegOpcode<0b1101, false>;
type RSBRegImmShiftOpcode = DataProcessingShiftedRegOpcode<0b1110, false>;

pub type ANDRegImmShiftIns = DataProcessingShiftedRegEncoding<ANDRegImmShiftOpcode>;
pub type BICRegImmShiftIns = DataProcessingShiftedRegEncoding<BICRegImmShiftOpcode>;
pub type ORRRegImmShiftIns = DataProcessingShiftedRegEncoding<ORRRegImmShiftOpcode>;
pub type ORNRegImmShiftIns = DataProcessingShiftedRegEncoding<ORNRegImmShiftOpcode>;
pub type EORRegImmShiftIns = DataProcessingShiftedRegEncoding<EORRegImmShiftOpcode>;
pub type ADDRegImmShiftIns = DataProcessingShiftedRegEncoding<ADDRegImmShiftOpcode>;
pub type ADCRegImmShiftIns = DataProcessingShiftedRegEncoding<ADCRegImmShiftOpcode>;
pub type SBCRegImmShiftIns = DataProcessingShiftedRegEncoding<SBCRegImmShiftOpcode>;
pub type SUBRegImmShiftIns = DataProcessingShiftedRegEncoding<SUBRegImmShiftOpcode>;
pub type RSBRegImmShiftIns = DataProcessingShiftedRegEncoding<RSBRegImmShiftOpcode>;

// This encoding is used for ADD; ADR; SUB with an binary immediate
pub struct DataProcessingBinImmEncoding<T: Into<u32> + Copy + OpcodeOneReg> {
    opcode: T,
    rd: u8,
    imm12: u16,
}

impl<T: Into<u32> + Copy + OpcodeOneReg> DataProcessingBinImmEncoding<T> {
    pub fn new(rn: u8, rd: u8, imm12: u16) -> Self {
        // The DataProcessingBinImmOpcode is also used by additional instructions
        // which don't have an encoding yet. (SSAT, SBFX, BFI, BFC, USAT, UBFX)
        // This check is just for safety reasons. If the op start with 1 the instruction
        // is not supported by this encoding.
        assert!(imm12 < (1 << 12), "Immediate too large!");
        DataProcessingBinImmEncoding {
            opcode: T::new(rn),
            rd,
            imm12
        }
    }
}

impl<T: Into<u32> + Copy + OpcodeOneReg> Emittable for DataProcessingBinImmEncoding<T> {
    fn emit(&self, mem: &mut JitMemory) -> Result<(), Error> {
        let mut encoding = 0;
        let imm8 = (self.imm12 & 0b11111111) as u32;
        let imm3 = (self.imm12 >> 8 & 0b111) as u32;
        let imm1 = (self.imm12 >> 11 & 0b1) as u32;

        // Because of the endianness of the machine (we are in Little Endian)
        // we need to encode the two words in reverse order.

        // We first write the lower word
        encoding |= imm8;
        encoding |= (self.rd as u32 & 0b1111) << 8;
        encoding |= imm3 << 12;
        encoding <<= 16;
        // We then write the higher word
        encoding |= imm1 << 10;
        // Now we get the encoded opcode and stamp it on top of the instruction
        let opcode_encoding: u32 = self.opcode.into();
        encoding |= opcode_encoding;
        emit::<u32>(mem, encoding);
        Ok(())
    }
}

type ADDImmOpcode = DataProcessingBinImmOpcode<0b00000>;
type SUBImmOpcode = DataProcessingBinImmOpcode<0b01010>;
pub type ADDImmIns = DataProcessingBinImmEncoding<ADDImmOpcode>;
pub type SUBImmIns = DataProcessingBinImmEncoding<SUBImmOpcode>;

// This encoding is used for ADD; ADR; SUB with an binary immediate
pub struct DataProcessingBinImm16Encoding<T: Into<u32> + Copy + OpcodeOneReg> {
    opcode: T,
    rd: u8,
    imm12: u16,
}

impl<T: Into<u32> + Copy + OpcodeOneReg> DataProcessingBinImm16Encoding<T> {
    pub fn new(rd: u8, imm16: u16) -> Self {
        // The DataProcessingBinImmOpcode is also used by additional instructions
        // which don't have an encoding yet. (SSAT, SBFX, BFI, BFC, USAT, UBFX)
        // This check is just for safety reasons. If the op start with 1 the instruction
        // is not supported by this encoding.
        let imm12 = imm16 & 0xFFF as u16;
        let imm4 = (imm16 >> 12) as u8;
        DataProcessingBinImm16Encoding {
            // The encoding contains a register (rn) but the instruction just places imm4 there.
            opcode: T::new(imm4),
            rd,
            imm12
        }
    }
}

impl<T: Into<u32> + Copy + OpcodeOneReg> Emittable for DataProcessingBinImm16Encoding<T> {
    fn emit(&self, mem: &mut JitMemory) -> Result<(), Error> {
        let mut encoding = 0;
        let imm8 = (self.imm12 & 0b11111111) as u32;
        let imm3 = (self.imm12 >> 8 & 0b111) as u32;
        let imm1 = (self.imm12 >> 11 & 0b1) as u32;

        // Because of the endianness of the machine (we are in Little Endian)
        // we need to encode the two words in reverse order.

        // We first write the lower word
        encoding |= imm8;
        encoding |= (self.rd as u32 & 0b1111) << 8;
        encoding |= imm3 << 12;
        encoding <<= 16;
        // We then write the higher word
        encoding |= imm1 << 10;
        // Now we get the encoded opcode and stamp it on top of the instruction
        let opcode_encoding: u32 = self.opcode.into();
        encoding |= opcode_encoding;
        emit::<u32>(mem, encoding);
        Ok(())
    }
}

type MOVImmOpcode = DataProcessingBinImmOpcode<0b00100>;
type MOVTImmOpcode = DataProcessingBinImmOpcode<0b01100>;
pub type MOVImmIns = DataProcessingBinImm16Encoding<MOVImmOpcode>;
pub type MOVTImmIns = DataProcessingBinImm16Encoding<MOVTImmOpcode>;

pub struct MoveRegAndImmShiftsEncoding<T: Into<u32> + Copy + OpcodeOneRegImm> {
    opcode: T,
    rm: u8,
}

impl<T: Into<u32> + Copy + OpcodeOneRegImm> MoveRegAndImmShiftsEncoding<T> {
    pub fn new(rm: u8, rd: u8, imm5: u8) -> Self {
        MoveRegAndImmShiftsEncoding {
            opcode: T::new(rd, imm5),
            rm,
        }
    }
}

impl<T: Into<u32> + Copy + OpcodeOneRegImm> Emittable for MoveRegAndImmShiftsEncoding<T> {
    fn emit(&self, mem: &mut JitMemory) -> Result<(), Error> {
        let mut encoding = 0;

        // the MoveRegAndImmShiftsOpcode sets the imm5 and type
        // the DataProcessingShiftedRegOpcode set the rd
        encoding |= self.rm as u32 & 0b1111;
        encoding <<= 16;

        let opcode_encoding: u32 = self.opcode.into();
        encoding |= opcode_encoding;
        emit::<u32>(mem, encoding);
        Ok(())
    }
}

type LSLImmOpcode = MoveRegAndImmShiftsOpcode<0b00>;
type LSRImmOpcode = MoveRegAndImmShiftsOpcode<0b01>;
type ASRImmOpcode = MoveRegAndImmShiftsOpcode<0b10>;
type RORImmOpcode = MoveRegAndImmShiftsOpcode<0b11>;

pub type LSLImmIns = MoveRegAndImmShiftsEncoding<LSLImmOpcode>;
pub type LSRImmIns = MoveRegAndImmShiftsEncoding<LSRImmOpcode>;
pub type ASRImmIns = MoveRegAndImmShiftsEncoding<ASRImmOpcode>;
pub type RORImmIns = MoveRegAndImmShiftsEncoding<RORImmOpcode>;

pub struct MulAccSubEncoding<T: Into<u32> + Copy + OpcodeOneReg> {
    opcode: T,
    rm: u8,
    rn: u8,
    rd: u8,
}

impl<T: Into<u32> + Copy + OpcodeOneReg> MulAccSubEncoding<T> {
    pub fn new(rm: u8, rn: u8, rd: u8, ra: u8) -> Self {
        MulAccSubEncoding {
            opcode: T::new(ra),
            rm,
            rn,
            rd,
        }
    }
}

impl<T: Into<u32> + Copy + OpcodeOneReg> Emittable for MulAccSubEncoding<T> {
    fn emit(&self, mem: &mut JitMemory) -> Result<(), Error> {
        let mut encoding = 0;

        // Because of the endianness of the machine (we are in Little Endian)
        // we need to encode the two words in reverse order.

        // We first write the lower word
        encoding |= self.rm as u32 & 0b1111;
        encoding |= (self.rd as u32 & 0b1111) << 8;
        encoding <<= 16;
        // We then write the higher word
        encoding |= self.rn as u32 & 0b1111;

        // Now we get the encoded opcode and stamp it on top of the instruction
        let opcode_encoding: u32 = self.opcode.into();
        encoding |= opcode_encoding;
        emit::<u32>(mem, encoding);
        Ok(())
    }
}

type MLAOpcode = MulAndAccSubOpcode<0b000, 0b00>;
type MLSOpcode = MulAndAccSubOpcode<0b000, 0b01>;

pub type MLAIns = MulAccSubEncoding<MLAOpcode>;
pub type MLSIns = MulAccSubEncoding<MLSOpcode>;

pub struct MulEncoding<T: Into<u32> + Copy + OpcodeOneReg> {
    opcode: T,
    rm: u8,
    rn: u8,
    rd: u8,
}

impl<T: Into<u32> + Copy + OpcodeOneReg> MulEncoding<T> {
    pub fn new(rm: u8, rn: u8, rd: u8) -> Self {
        MulEncoding {
            opcode: T::new(0b1111),
            rm,
            rn,
            rd,
        }
    }
}

impl<T: Into<u32> + Copy + OpcodeOneReg> Emittable for MulEncoding<T> {
    fn emit(&self, mem: &mut JitMemory) -> Result<(), Error> {
        let mut encoding = 0;

        // Because of the endianness of the machine (we are in Little Endian)
        // we need to encode the two words in reverse order.

        // We first write the lower word
        encoding |= self.rm as u32 & 0b1111;
        encoding |= (self.rd as u32 & 0b1111) << 8;
        encoding <<= 16;
        // We then write the higher word
        encoding |= self.rn as u32 & 0b1111;

        // Now we get the encoded opcode and stamp it on top of the instruction
        let opcode_encoding: u32 = self.opcode.into();
        encoding |= opcode_encoding;
        emit::<u32>(mem, encoding);
        Ok(())
    }
}

type MULOpcode = MulAndAccSubOpcode<0b000, 0b00>;

pub type MULIns = MulEncoding<MULOpcode>;

pub struct DivEncoding<T: Into<u32> + Copy + OpcodeNoParam> {
    opcode: T,
    rm: u8,
    rn: u8,
    rd: u8,
}

impl<T: Into<u32> + Copy + OpcodeNoParam> DivEncoding<T> {
    pub fn new(rm: u8, rn: u8, rd: u8) -> Self {
        // assert!(.op2 != 0, "The DivEncoding can not be used for long multiplications!");
        // Here we can not really check if opcode is valid et all. we want a LongMulAndDivOpcode or
        // a child.
        DivEncoding {
            opcode: T::new(),
            rm,
            rn,
            rd,
        }
    }
}

impl<T: Into<u32> + Copy + OpcodeNoParam> Emittable for DivEncoding<T> {
    fn emit(&self, mem: &mut JitMemory) -> Result<(), Error> {
        let mut encoding = 0;

        // Because of the endianness of the machine (we are in Little Endian)
        // we need to encode the two words in reverse order.

        // We first write the lower word
        encoding |= self.rm as u32 & 0b1111;
        encoding |= (self.rd as u32 & 0b1111) << 8;
        encoding |= 0b1111 << 12;
        encoding <<= 16;
        // We then write the higher word
        encoding |= self.rn as u32 & 0b1111;

        // Now we get the encoded opcode and stamp it on top of the instruction
        let opcode_encoding: u32 = self.opcode.into();
        encoding |= opcode_encoding;
        emit::<u32>(mem, encoding);
        Ok(())
    }
}

type SDIVOpcode = LongMulAndDivOpcode<0b000, 0b0000>;
type UDIVOpcode = LongMulAndDivOpcode<0b011, 0b1111>;

pub type SDIVIns = DivEncoding<SDIVOpcode>;
pub type UDIVIns = DivEncoding<UDIVOpcode>;

#[derive(Debug, Clone, Copy)]
pub struct LoadImm12Encoding<T: Into<u32> + Copy + OpcodeTwoReg> {
    opcode: T,
    imm12: u16,
}

impl<T: Into<u32> + Copy + OpcodeTwoReg> LoadImm12Encoding<T> {
    pub fn new(rn: u8, rt: u8, imm12: u16) -> Self {
        assert!(imm12 < (1 << 12));
        LoadImm12Encoding {
            opcode: T::new(rn, rt),
            imm12,
        }
    }
}

impl<T: Into<u32> + Copy + OpcodeTwoReg> Emittable for LoadImm12Encoding<T> {
    fn emit(&self, mem: &mut JitMemory) -> Result<(), Error> {
        let mut encoding = 0;

        // Because of the endianness of the machine (we are in Little Endian)
        // we need to encode the two words in reverse order.

        // We first write the lower word
        encoding |= self.imm12 as u32 & 0xFFF; // 12 bit
        encoding <<= 16;
        // We then write the higher word

        // Now we get the encoded opcode and stamp it on top of the instruction
        let opcode_encoding: u32 = self.opcode.into();
        encoding |= opcode_encoding;
        emit::<u32>(mem, encoding);
        Ok(())
    }
}

#[derive(Debug, Clone, Copy)]
pub struct StoreImm12Encoding<T: Into<u32> + Copy + OpcodeNoParam> {
    opcode: T,
    rn: u8,
    rt: u8,
    imm12: u16,
}

impl<T: Into<u32> + Copy + OpcodeNoParam> StoreImm12Encoding<T> {
    pub fn new(rn: u8, rt: u8, imm12: u16) -> Self {
        assert!(imm12 < (1 << 12));
        StoreImm12Encoding {
            opcode: T::new(),
            rn,
            rt,
            imm12,
        }
    }
}

impl<T: Into<u32> + Copy + OpcodeNoParam> Emittable for StoreImm12Encoding<T> {
    fn emit(&self, mem: &mut JitMemory) -> Result<(), Error> {
        let mut encoding = 0;

        // Because of the endianness of the machine (we are in Little Endian)
        // we need to encode the two words in reverse order.

        // We first write the lower word
        encoding |= self.imm12 as u32 & 0xFFF; // 12 bit
        encoding |= (self.rt as u32 & 0b1111) << 12;
        encoding <<= 16;
        encoding |= self.rn as u32 & 0b1111;
        // We then write the higher word

        // Now we get the encoded opcode and stamp it on top of the instruction
        let opcode_encoding: u32 = self.opcode.into();
        encoding |= opcode_encoding;
        emit::<u32>(mem, encoding);
        Ok(())
    }
}

type LDRImm12Opcode = LoadAndMemHintsOpcode<LoadWordOpcodeClass, 0b01, 0b000000>;
type LDRHImm12Opcode = LoadAndMemHintsOpcode<LoadHwUnallocMemHintsOpcodeClass, 0b01, 0b000000>;
type LDRBImm12Opcode = LoadAndMemHintsOpcode<LoadByteMemHintsOpcodeClasss, 0b1, 0b000000>;

pub type LDRImm12Ins = LoadImm12Encoding<LDRImm12Opcode>;
pub type LDRHImm12Ins = LoadImm12Encoding<LDRHImm12Opcode>;
pub type LDRBImm12Ins = LoadImm12Encoding<LDRBImm12Opcode>;

type STRImm12Opcode = StoreSingleDataItemOpcode<0b110, 0b000000>;
type STRHImm12Opcode = StoreSingleDataItemOpcode<0b101, 0b000000>;
type STRBImm12Opcode = StoreSingleDataItemOpcode<0b100, 0b000000>;

pub type STRImm12Ins = StoreImm12Encoding<STRImm12Opcode>;
pub type STRHImm12Ins = StoreImm12Encoding<STRHImm12Opcode>;
pub type STRBImm12Ins = StoreImm12Encoding<STRBImm12Opcode>;

// this corresponds to the load imm T4 encoding
// P: use offset
// U: add (if 0 subtract instead)
// W: writeback
#[derive(Debug, Clone, Copy)]
pub struct LoadImm8Encoding<T: Into<u32> + Copy + OpcodeTwoReg, const P: bool, const U: bool, const W: bool> {
    opcode: T,
    imm8: u8,
}

impl<T: Into<u32> + Copy + OpcodeTwoReg, const P: bool, const U: bool, const W: bool> LoadImm8Encoding<T, P, U, W> {
    pub fn new(rn: u8, rt: u8, imm8: u8) -> Self {
        LoadImm8Encoding {
            opcode: T::new(rn, rt),
            imm8,
        }
    }
}

impl<T: Into<u32> + Copy + OpcodeTwoReg, const P: bool, const U: bool, const W: bool> Emittable for LoadImm8Encoding<T, P, U, W> {
    fn emit(&self, mem: &mut JitMemory) -> Result<(), Error> {
        let mut encoding = 0;

        // Because of the endianness of the machine (we are in Little Endian)
        // we need to encode the two words in reverse order.

        // We first write the lower word
        encoding |= self.imm8 as u32 & 0xFF; // 8 bit
        encoding |= (W as u32 & 0b1) << 8;
        encoding |= (U as u32 & 0b1) << 9;
        encoding |= (P as u32 & 0b1) << 10;
        encoding <<= 16;
        // We then write the higher word

        // Now we get the encoded opcode and stamp it on top of the instruction
        let opcode_encoding: u32 = self.opcode.into();
        encoding |= opcode_encoding;
        emit::<u32>(mem, encoding);
        Ok(())
    }
}

// this corresponds to the load imm T4 encoding
// P: use offset
// U: add (if 0 subtract instead)
// W: writeback
#[derive(Debug, Clone, Copy)]
pub struct StoreImm8Encoding<T: Into<u32> + Copy + OpcodeNoParam, const P: bool, const U: bool, const W: bool> {
    opcode: T,
    rn: u8,
    rt: u8,
    imm8: u8,
}

impl<T: Into<u32> + Copy + OpcodeNoParam, const P: bool, const U: bool, const W: bool> StoreImm8Encoding<T, P, U, W> {
    pub fn new(rn: u8, rt: u8, imm8: u8) -> Self {
        StoreImm8Encoding {
            opcode: T::new(),
            rn,
            rt,
            imm8,
        }
    }
}

impl<T: Into<u32> + Copy + OpcodeNoParam, const P: bool, const U: bool, const W: bool> Emittable for StoreImm8Encoding<T, P, U, W> {
    fn emit(&self, mem: &mut JitMemory) -> Result<(), Error> {
        let mut encoding = 0;

        // Because of the endianness of the machine (we are in Little Endian)
        // we need to encode the two words in reverse order.

        // We first write the lower word
        encoding |= self.imm8 as u32 & 0xFF; // 8 bit
        encoding |= (W as u32 & 0b1) << 8;
        encoding |= (U as u32 & 0b1) << 9;
        encoding |= (P as u32 & 0b1) << 10;
        encoding |= (self.rt as u32 & 0b1111) << 12;
        encoding <<= 16;
        encoding |= self.rn as u32 & 0b1111;
        // We then write the higher word

        // Now we get the encoded opcode and stamp it on top of the instruction
        let opcode_encoding: u32 = self.opcode.into();
        encoding |= opcode_encoding;
        emit::<u32>(mem, encoding);
        Ok(())
    }
}

type LDRImm8Opcode = LoadAndMemHintsOpcode<LoadWordOpcodeClass, 0b00, 0b110000>;
type LDRHImm8Opcode = LoadAndMemHintsOpcode<LoadHwUnallocMemHintsOpcodeClass, 0b00, 0b110000>;
type LDRBImm8Opcode = LoadAndMemHintsOpcode<LoadByteMemHintsOpcodeClasss, 0b00, 0b110000>;

// "LDR rt, [rn #-imm]"
pub type LDRImm8SubIns = LoadImm8Encoding<LDRImm8Opcode, true, false, false>;
pub type LDRHImm8SubIns = LoadImm8Encoding<LDRHImm8Opcode, true, false, false>;
pub type LDRBImm8SubIns = LoadImm8Encoding<LDRBImm8Opcode, true, false, false>;

type STRImm8Opcode = StoreSingleDataItemOpcode<0b010, 0b100000>;
type STRHImm8Opcode = StoreSingleDataItemOpcode<0b001, 0b100000>;
type STRBImm8Opcode = StoreSingleDataItemOpcode<0b000, 0b100000>;

pub type STRImm8SubIns = StoreImm8Encoding<STRImm8Opcode, true, false, false>;
pub type STRHImm8SubIns = StoreImm8Encoding<STRHImm8Opcode, true, false, false>;
pub type STRBImm8SubIns = StoreImm8Encoding<STRBImm8Opcode, true, false, false>;

pub struct PushPopMultipleRegsEncoding<T: Into<u32> + Copy + OpcodeOneReg> {
    opcode: T,
    regs: Vec<u8>,
}

impl<T: Into<u32> + Copy + OpcodeOneReg> PushPopMultipleRegsEncoding<T> {
    pub fn new(regs: Vec<u8>) -> Self {
        PushPopMultipleRegsEncoding {
            opcode: T::new(0b1101), // Rn is 0b1101 for push and pop.
            regs
        }
    }
}

impl<T: Into<u32> + Copy + OpcodeOneReg> Emittable for PushPopMultipleRegsEncoding<T> {
    fn emit(&self, mem: &mut JitMemory) -> Result<(), Error> {
        let mut encoding = 0;

        let regs_encoding = self.regs.iter().fold(0, |acc, &reg| {
            acc | (1 << reg)
        });

        // Because of the endianness of the machine (we are in Little Endian)
        // we need to encode the two words in reverse order.

        // We first write the lower word
        encoding |= regs_encoding as u32;
        encoding <<= 16;
        // We then write the higher word

        // Now we get the encoded opcode and stamp it on top of the instruction
        let opcode_encoding: u32 = self.opcode.into();
        encoding |= opcode_encoding;
        emit::<u32>(mem, encoding);
        Ok(())
    }
}

// TODO there is a dedicated push/pop one reg instruction that could be used insted.

type POPOpcode = LoadStoreMultipleOpcode<0b01, true, true>;
type PUSHOpcode = LoadStoreMultipleOpcode<0b10, true, false>;

pub type POPIns = PushPopMultipleRegsEncoding<POPOpcode>;
pub type PUSHIns = PushPopMultipleRegsEncoding<PUSHOpcode>;

pub struct ConditionalBranchEncoding<T: Into<u32> + Copy + OpcodeNoParam> {
    opcode: T,
    imm: i32,
    cond: Condition,
} 

impl<T: Into<u32> + Copy + OpcodeNoParam>  ConditionalBranchEncoding<T> {
    pub fn new(cond: Condition, imm: i32) -> Self {
        ConditionalBranchEncoding {
            opcode: T::new(),
            imm,
            cond,
        }
    }
}

impl<T: Into<u32> + Copy + OpcodeNoParam>  Emittable for ConditionalBranchEncoding<T> {
    fn emit(&self, mem: &mut JitMemory) -> Result<(), Error> {
        let mut encoding = 0;
        let imm: i32 = self.imm;

        let s: u8 = if imm < 0 {0b1} else {0b0};
        let i1: u8 = (imm >> 18 & 0b1) as u8;
        let i2: u8 = (imm >> 19 & 0b1) as u8;
        // let j1: u8 = (!(i1 ^ s)) as u8;
        // let j2: u8 = (!(i2 ^ s)) as u8;
        let imm11 = (imm >> 1 & 0b11111111111) as u32;
        let imm6 = (imm >> 12 & 0b111111) as u32;

        // little endian so we start with the lower byte
        encoding |= imm11;
        // encoding |= (j2 as u32 & 0b1) << 11;
        encoding |= (i2 as u32 & 0b1) << 11;
        // encoding |= (j1 as u32 & 0b1) << 13;
        encoding |= (i1 as u32 & 0b1) << 13;

        encoding <<= 16;
        encoding |= imm6;
        encoding |= (self.cond as u32 & 0b1111) << 6;
        encoding |= (s as u32 & 0b1) << 10;

        let opcode_encoding: u32 = self.opcode.into();
        encoding |= opcode_encoding;
        emit::<u32>(mem, encoding);
        Ok(())
    }
}

type ConditionalBranchOpcode = BranchAndMiscControllOpcode<0b000, 0b0000000>;

pub type ConditionalBranchIns = ConditionalBranchEncoding<ConditionalBranchOpcode>;
