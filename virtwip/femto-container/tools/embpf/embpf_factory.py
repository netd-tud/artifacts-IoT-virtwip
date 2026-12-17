import logging
import struct

from elftools.elf.elffile import ELFFile
from elftools.elf.relocation import RelocationSection
from elftools.elf.sections import SymbolTableSection

from typing import Dict, List, Type, IO, Tuple, Optional, Set
from abc import ABC, abstractmethod

from embpf.embpf import EmBPFBinary, EmBPFHeader, Symbol
from embpf.instruction import (Instruction, LDDWInstruction, LDDWDInstruction,
                               LDDWRInstruction, LDDWBInstruction,
                               CallInstruction)
from embpf.relocation import CustomRelocation, CustomSection


class EmBPFFactory(ABC):
    """Builds an :class:`EmBPFBinary` from an input stream."""

    @classmethod
    @abstractmethod
    def create(cls, stream: IO[bytes]) -> EmBPFBinary:
        ...


class EmBPFBinarySrcFactory(EmBPFFactory):
    """Reads an already-prepared EmBPF binary."""

    @classmethod
    def create(cls, stream: IO[bytes]) -> EmBPFBinary:
        return EmBPFBinary.from_bytes(stream.read())


# ---------------------------------------------------------------------------
# ELF -> EmBPF
#
# The compiler leaves holes where addresses of globals and functions go, plus
# a note: "at byte X in .text, fill in the address of symbol Y". That note is
# a relocation, normally resolved by a loader.
#
# Most of them we resolve here. We cannot write absolute addresses, so we
# rewrite the load into a section-relative one:
#
#     ld_imm64 r1, <hole>   ->   lddw_r r1, 0x40      ("rodata base + 0x40")
#
# Two types matter:
#   R_BPF_64_64 -> ld_imm64 loading a global. Becomes lddw_{r,d,b}.
#   R_BPF_64_32 -> call to a local function. Its immediate is an instruction
#                  index, so we only recompute the index.
#
# Holes inside .data sit in the data itself, not in an instruction. We cannot
# rewrite those, so we emit a CustomRelocation and let the loader patch the
# writable image at load time. The same hole in .rodata is refused: that
# section may live in flash, so the loader cannot write to it.
# ---------------------------------------------------------------------------


class EmBPFELFSrcFactory(EmBPFFactory):
    TEXT = ".text"
    DATA = ".data"
    BSS = ".bss"
    RODATA = ".rodata"
    SYMBOLS = ".symtab"
    STACK_SIZES = ".stack_sizes"

    TEXT_RELOCATIONS = ".rel.text"

    # Sections we emit. Used as prefixes when matching subsections.
    MERGE_TARGETS: Tuple[str, ...] = (TEXT, RODATA, DATA)

    # Maps a merged section name to the loader's section id.
    CUSTOM_SECTIONS: Dict[str, CustomSection] = {
        DATA: CustomSection.DATA,
        BSS: CustomSection.BSS,
        RODATA: CustomSection.RODATA,
    }

    # https://docs.kernel.org/bpf/llvm_reloc.html
    RELOC_LDDW = "R_BPF_64_64"
    RELOC_CALL = "R_BPF_64_32"
    RELOC_ABS64 = "R_BPF_64_ABS64"
    BPF_RELOC_TYPE_NAMES: Dict[int, str] = {
        0: "R_BPF_NONE",
        1: "R_BPF_64_64",
        2: "R_BPF_64_ABS64",
        3: "R_BPF_64_ABS32",
        4: "R_BPF_64_NODYLD32",
        10: "R_BPF_64_32",
    }

    # Every section starts on a multiple of this, relative to the image and
    # (for .data and .bss) to the runtime's mutable buffer, both of which the
    # runtime keeps aligned to it (FC_IMAGE_ALIGNMENT). It must cover the
    # largest sh_addralign of any object: the compiler relies on it, e.g.
    # clang targeting x86-64 aligns global arrays to 16 and then folds
    # (addr + 7) & -8 into (addr + 7) & -16. With 8 a 16-byte object could
    # end up 8 bytes off, and such expressions silently point 8 bytes before it.
    SECTION_ALIGNMENT = 16
    # eBPF instruction size: .text is padded to whole instructions only
    INSTRUCTION_SIZE = 8

    @classmethod
    def create(cls, stream: IO[bytes],
               names: Optional[Set[str]] = None) -> EmBPFBinary:
        """``names``: the functions whose names the image keeps (the ones the
        host looks up by name); every other function gets an empty name.
        None keeps all names."""
        elf = ELFFile(stream)

        # 1. Merge subsections into one buffer per section.
        sections, bss_len, subsection_offsets = cls._merge_sections(elf)

        # 2. Collect functions. Appends names to .rodata, so the offsets
        #    from step 1 stay valid.
        functions = cls._collect_functions(elf, sections[cls.RODATA], names)

        # 3. Patch the relocated instructions in .text.
        cls._apply_text_relocations(elf, sections[cls.TEXT],
                                    subsection_offsets)

        # 4. Write the callee's function table index into every local call.
        cls._index_calls(sections[cls.TEXT], list(functions))

        # 5. Collect .data relocations for the loader, refuse .rodata ones.
        relocations = cls._handle_data_relocations(elf, subsection_offsets)
        cls._handle_rodata_relocations(elf, subsection_offsets)

        # 6. Pad every section so each one starts SECTION_ALIGNMENT aligned.
        bss_len = cls._align_sections(sections, bss_len)

        header = EmBPFHeader(
            magic=EmBPFHeader.get_magic(),
            version=EmBPFHeader.VERSION,
            flags=0,
            data_len=len(sections[cls.DATA]),
            bss_len=bss_len,
            rodata_len=len(sections[cls.RODATA]),
            text_len=len(sections[cls.TEXT]),
            functions_count=len(functions),
            relocations_count=len(relocations),
        )
        return EmBPFBinary(
            header=header,
            data=bytes(sections[cls.DATA]),
            rodata=bytes(sections[cls.RODATA]),
            text=bytes(sections[cls.TEXT]),
            function_symbols=list(functions.values()),
            relocations=relocations,
        )

    @classmethod
    def _symtab_for(cls, elf: ELFFile,
                    rel_section: RelocationSection) -> SymbolTableSection:
        """Returns the symbol table a relocation section indexes into."""
        symtab = elf.get_section(rel_section["sh_link"])
        assert symtab.name == cls.SYMBOLS, (
            f"{rel_section.name} links to {symtab.name!r}, "
            f"expected {cls.SYMBOLS!r}")
        return symtab

    @classmethod
    def _require_symtab(cls, elf: ELFFile) -> SymbolTableSection:
        """Returns the symbol table. Raises if the object has none."""
        symtab = elf.get_section_by_name(cls.SYMBOLS)
        if symtab is None:
            raise ValueError(f"Object file has no {cls.SYMBOLS} section.")
        return symtab

    @classmethod
    def _merge_sections(
        cls, elf: ELFFile
    ) -> Tuple[Dict[str, bytearray], int, Dict[str, int]]:
        """Merges subsections such as ``.rodata.str1.1`` into their parent.

        Symbol offsets are relative to their own subsection, so we record
        where each subsection landed. A symbol at ``.rodata.str1.1 + 12``,
        with that subsection merged at ``.rodata + 42``, ends up at
        ``.rodata + 54``.

        ``.bss`` is all zeroes, so we only track its length.

        Every subsection is placed at a multiple of its ``sh_addralign``
        (relative to the merged section, whose start the image keeps
        SECTION_ALIGNMENT aligned), so the objects in it stay aligned.
        """
        sections: Dict[str, bytearray] = {
            cls.TEXT: bytearray(),
            cls.RODATA: bytearray(),
            cls.DATA: bytearray(),
        }
        subsection_offsets: Dict[str, int] = {}
        bss_len = 0

        for section in elf.iter_sections():
            name = section.name

            align = max(1, section["sh_addralign"])
            emitted = name.startswith(cls.BSS) or any(
                name.startswith(t) for t in cls.MERGE_TARGETS)
            if emitted and align > cls.SECTION_ALIGNMENT:
                raise ValueError(
                    f"{name!r} needs {align}-byte alignment, the image only "
                    f"guarantees {cls.SECTION_ALIGNMENT} (SECTION_ALIGNMENT, "
                    "FC_IMAGE_ALIGNMENT).")

            if name.startswith(cls.BSS):
                bss_len += -bss_len % align
                subsection_offsets[name] = bss_len
                bss_len += section.data_size
                logging.debug(f"Reserved {section.data_size} B of .bss for "
                              f"{name!r} at +0x{subsection_offsets[name]:x}")
                continue

            target = next((t for t in cls.MERGE_TARGETS
                           if name.startswith(t)), None)
            if target is None:
                logging.debug(f"Skipping {name!r} (not emitted)")
                continue

            sections[target] += b"\x00" * (-len(sections[target]) % align)
            subsection_offsets[name] = len(sections[target])
            sections[target] += section.data()
            if name != target:
                logging.debug(f"Merged {name!r} into {target!r} at "
                              f"+0x{subsection_offsets[name]:x}")

        return sections, bss_len, subsection_offsets

    @classmethod
    def _collect_functions(cls, elf: ELFFile, rodata: bytearray,
                           names: Optional[Set[str]] = None
                           ) -> Dict[int, Symbol]:
        """Builds the function table, appending each name to ``rodata``.

        With ``names``, only those names are appended; the other functions
        share one empty name, which f12r_function_by_name never matches. The
        table keeps every function: calls find the callee's stack size in it.

        Returns a mapping from text offset to :class:`Symbol`.
        """
        symtab = cls._require_symtab(elf)
        stack_sizes = cls._read_stack_sizes(elf)
        functions: Dict[int, Symbol] = {}
        empty_name_offset: Optional[int] = None

        for symbol in symtab.iter_symbols():
            if symbol.entry.st_info.type != "STT_FUNC":
                continue

            text_offset = symbol.entry.st_value
            try:
                stack_size = stack_sizes[text_offset]
            except KeyError:
                raise ValueError(
                    f"No stack size for {symbol.name!r} at 0x{text_offset:x}. "
                    "Recompile with -fstack-size-section.") from None

            if names is None or symbol.name in names:
                name_offset = len(rodata)
                rodata += symbol.name.encode("utf-8") + b"\x00"
            else:
                if empty_name_offset is None:
                    empty_name_offset = len(rodata)
                    rodata += b"\x00"
                name_offset = empty_name_offset
            functions[text_offset] = Symbol(name_offset, 0, text_offset,
                                            stack_size)
            logging.debug(f"Function {symbol.name!r} at 0x{text_offset:x}, "
                          f"stack {stack_size} B, name at "
                          f"rodata+0x{name_offset:x}")

        return functions

    @staticmethod
    def _decode_uleb128(data: bytes, offset: int) -> Tuple[int, int]:
        """Decodes one LEB128 varint. Returns the value and the next offset."""
        result = 0
        shift = 0
        while True:
            byte = data[offset]
            offset += 1
            result |= (byte & 0x7F) << shift
            if not byte & 0x80:
                return result, offset
            shift += 7

    @classmethod
    def _read_stack_sizes(cls, elf: ELFFile) -> Dict[int, int]:
        """Parses ``.stack_sizes``: 8-byte address, then ULEB128 size.

        Returns a mapping from text offset to stack size in bytes.
        """
        section = elf.get_section_by_name(cls.STACK_SIZES)
        if section is None:
            raise ValueError(f"No {cls.STACK_SIZES} section: compile with "
                             "-fstack-size-section")

        data = section.data()
        sizes: Dict[int, int] = {}
        offset = 0
        while offset < len(data):
            (address,) = struct.unpack_from("<Q", data, offset)
            offset += 8
            sizes[address], offset = cls._decode_uleb128(data, offset)
        return sizes

    @classmethod
    def _apply_text_relocations(cls, elf: ELFFile, text: bytearray,
                                subsection_offsets: Dict[str, int]) -> None:
        """Patches every relocated instruction in ``text`` in place."""
        # Instructions are patched at their offset in .text, which is only
        # correct for .text itself; refuse instead of silently skipping the
        # relocations of merged .text.* sections (-ffunction-sections).
        for other in cls._relocation_sections(elf, cls.TEXT):
            target = elf.get_section(other["sh_info"]).name
            if target != cls.TEXT and other.num_relocations() > 0:
                raise ValueError(f"Relocations in {target!r} are not "
                                 "supported, only in .text (build without "
                                 "-ffunction-sections).")

        rel_section = elf.get_section_by_name(cls.TEXT_RELOCATIONS)
        if rel_section is None or rel_section.num_relocations() == 0:
            logging.debug("No text relocations")
            return

        symtab = cls._symtab_for(elf, rel_section)

        for relocation in rel_section.iter_relocations():
            entry = relocation.entry
            symbol = symtab.get_symbol(entry.r_info_sym)
            reloc_type = cls.BPF_RELOC_TYPE_NAMES.get(
                entry["r_info_type"], f"<unknown {entry['r_info_type']}>")

            # An undefined symbol is an unresolved extern. We are no linker.
            if symbol.entry.st_shndx == "SHN_UNDEF":
                raise ValueError(f"{reloc_type} against undefined symbol "
                                 f"{symbol.name!r}: externals unsupported.")

            if reloc_type == cls.RELOC_LDDW:
                cls._patch_lddw(elf, text, entry.r_offset, symbol,
                                subsection_offsets)
            elif reloc_type == cls.RELOC_CALL:
                cls._patch_call(text, entry.r_offset, symbol)
            else:
                raise ValueError(f"Unsupported relocation {reloc_type} against "
                                 f"{symbol.name!r} at 0x{entry.r_offset:x}")

    # 64-bit immediate loads take two slots: plain eBPF (0x18) and femto's
    # section-relative variants written by _patch_lddw
    LDDW_OPCODES = (0x18, 0xB8, 0xB0, 0xA8)
    CALL_OPCODE = 0x85

    @classmethod
    def _index_calls(cls, text: bytearray, function_offsets: List[int]) -> None:
        """Stores the callee's function table index in the 16-bit offset field
        of every eBPF-to-eBPF call (src register 1), which is unused by eBPF.

        The interpreter takes the callee's stack size from that entry without
        searching the table (FC_IMAGE_VERSION 2). ``function_offsets`` are the
        text offsets in function table order. Must run after
        _apply_text_relocations, which sets the call immediates.
        """
        index_of = {offset: index for index, offset in enumerate(function_offsets)}
        if len(function_offsets) > 0xFFFF:
            raise ValueError(f"{len(function_offsets)} functions, at most 65535 "
                             "fit the call offset field")
        location = 0
        while location + cls.INSTRUCTION_SIZE <= len(text):
            opcode = text[location]
            if opcode in cls.LDDW_OPCODES:
                location += 2 * cls.INSTRUCTION_SIZE
                continue
            if opcode == cls.CALL_OPCODE and (text[location + 1] >> 4) == 1:
                (imm,) = struct.unpack_from("<i", text, location + 4)
                target = location + (imm + 1) * cls.INSTRUCTION_SIZE
                if target not in index_of:
                    raise ValueError(f"Call at 0x{location:x} targets 0x{target:x}, "
                                     "which is no function start")
                struct.pack_into("<H", text, location + 2, index_of[target])
            location += cls.INSTRUCTION_SIZE

    @classmethod
    def _patch_lddw(cls, elf: ELFFile, text: bytearray, location: int, symbol,
                    subsection_offsets: Dict[str, int]) -> None:
        """Rewrites an ``ld_imm64`` into a section-relative load.

        The offset is ``st_value`` plus where the subsection landed during
        merging. A string at ``st_value`` 12 in a subsection merged at
        ``.rodata + 42`` becomes ``lddw_r r1, 0x36``.
        """
        section_name = elf.get_section(symbol.entry.st_shndx).name
        inst_type = cls._lddw_type_for_section(section_name)

        offset = symbol.entry.st_value + subsection_offsets[section_name]
        instruction: LDDWInstruction = inst_type.from_lddw_bytes(text[location:])
        instruction.relocate(offset)
        cls._write_instruction(text, location, instruction)

        logging.info(f"0x{location:x}: ld_imm64 -> {inst_type.__name__} "
                     f"+0x{offset:x} ({symbol.name})")

    @classmethod
    def _patch_call(cls, text: bytearray, location: int, symbol) -> None:
        """Rewrites a local ``call`` to a relative instruction index.

        The immediate counts instructions from the one after the call.
        Slots are 8 bytes, so a call at 0x10 targeting 0x30 gets 3.
        """
        target = symbol.entry.st_value
        delta_slots, remainder = divmod(target - location, 8)
        if remainder:
            raise ValueError(f"Call target 0x{target:x} not 8-byte aligned "
                             f"relative to call site 0x{location:x}")
        imm = delta_slots - 1

        instruction: CallInstruction = CallInstruction.from_bytes(
            text[location:], location)
        instruction.relocate(imm)
        cls._write_instruction(text, location, instruction)

        logging.info(f"0x{location:x}: call -> {symbol.name} (imm {imm})")

    @staticmethod
    def _write_instruction(text: bytearray, location: int,
                           instruction: Instruction) -> None:
        """Writes an instruction back into the text buffer."""
        text[location:location + instruction.b_size()] = instruction.bytes()

    @classmethod
    def _lddw_type_for_section(cls, section: str) -> Type[LDDWInstruction]:
        """Returns the load opcode for a target section."""
        # .rodata first: not a prefix of .data, but it documents the intent.
        if section.startswith(cls.RODATA):
            return LDDWRInstruction
        if section.startswith(cls.DATA):
            return LDDWDInstruction
        if section.startswith(cls.BSS):
            return LDDWBInstruction
        raise ValueError(f"Relocation targets unsupported section {section!r}")

    @classmethod
    def _relocation_sections(cls, elf: ELFFile,
                             parent: str) -> List[RelocationSection]:
        """Returns every relocation section whose target section was merged
        into ``parent``, e.g. ``.rel.data`` and ``.rel.data.rel.ro`` for
        ``.data``. Relocations of sections that are not emitted (debug info)
        are not returned."""
        result: List[RelocationSection] = []
        for section in elf.iter_sections():
            if not isinstance(section, RelocationSection):
                continue
            target = elf.get_section(section["sh_info"])
            if cls._merged_parent(target.name) == parent:
                result.append(section)
        return result

    @classmethod
    def _merged_parent(cls, section_name: str) -> Optional[str]:
        """Returns the section a subsection was merged into, or ``None``."""
        return next((t for t in (*cls.MERGE_TARGETS, cls.BSS)
                     if section_name.startswith(t)), None)

    @classmethod
    def _merged_offset(cls, section_name: str, offset: int,
                       subsection_offsets: Dict[str, int]) -> Tuple[str, int]:
        """Translates a subsection offset into merged coordinates.

        ``.rodata.str1.1 + 12``, merged at ``.rodata + 42``, becomes
        ``(".rodata", 54)``. Raises if the section was never merged.
        """
        parent = cls._merged_parent(section_name)
        if parent is None or section_name not in subsection_offsets:
            raise ValueError(f"Section {section_name!r} was not merged; "
                             "cannot express its offset.")
        return parent, offset + subsection_offsets[section_name]

    @classmethod
    def _custom_section(cls, section_name: str) -> CustomSection:
        """Maps a merged section name to the loader's section id."""
        try:
            return cls.CUSTOM_SECTIONS[section_name]
        except KeyError:
            raise ValueError(f"No loader section id for {section_name!r}; "
                             "only data, bss and rodata exist.") from None

    @classmethod
    def _resolve_target(cls, elf: ELFFile, symbol, entry, change_data: bytes,
                        subsection_offsets: Dict[str, int]) -> Tuple[str, int]:
        """Returns where the hole should point, in merged coordinates.

        ``SHT_REL`` has no explicit addend: it sits in the hole itself, for
        section symbols (the compiler often names the section instead of a
        symbol) as well as for named ones (``&ip_data.field`` is ``ip_data``
        plus the field offset). We read it back and add it.
        """
        section_name = elf.get_section(symbol.entry.st_shndx).name
        offset = symbol.entry.st_value

        addend = cls._read_addend(change_data, entry.r_offset)
        if addend is None:
            raise ValueError(f"Addend for relocation at "
                             f"0x{entry.r_offset:x} lies outside the "
                             "section.")
        offset += addend

        return cls._merged_offset(section_name, offset, subsection_offsets)

    @staticmethod
    def _read_addend(data: bytes, offset: int) -> Optional[int]:
        """Reads the 64-bit hole a ``SHT_REL`` entry points at.

        Returns ``None`` if the offset lies outside the section.
        """
        if offset + 8 > len(data):
            return None
        return struct.unpack_from("<Q", data, offset)[0]

    @classmethod
    def _handle_data_relocations(
            cls, elf: ELFFile,
            subsection_offsets: Dict[str, int]) -> List[CustomRelocation]:
        """Converts ``.data`` relocations into loader instructions.

        A hole in ``.data`` means an initialised global holds the address of
        another global, e.g. ``int *p = &x;``. The loader knows its own
        section bases, so it can fill that in. Returns one
        :class:`CustomRelocation` per hole.
        """
        relocations: List[CustomRelocation] = []
        # .rel.data plus the relocations of every subsection merged into
        # .data, e.g. .rel.data.rel.ro (const tables holding pointers).
        for rel_section in cls._relocation_sections(elf, cls.DATA):
            if rel_section.num_relocations() == 0:
                continue
            symtab = cls._symtab_for(elf, rel_section)
            change_section = elf.get_section(rel_section["sh_info"])
            change_data = change_section.data()

            for relocation in rel_section.iter_relocations():
                entry = relocation.entry
                symbol = symtab.get_symbol(entry.r_info_sym)
                reloc_type = cls.BPF_RELOC_TYPE_NAMES.get(
                    entry["r_info_type"], f"<unknown {entry['r_info_type']}>")

                if symbol.entry.st_shndx == "SHN_UNDEF":
                    raise ValueError(f"{reloc_type} against undefined symbol "
                                     f"{symbol.name!r}: externals unsupported.")

                # Anything narrower than a full address needs a width the loader
                # does not know about.
                if reloc_type != cls.RELOC_ABS64:
                    raise ValueError(f"Unsupported relocation {reloc_type} in "
                                     f"{change_section.name} at "
                                     f"0x{entry.r_offset:x}")

                change_name, change_offset = cls._merged_offset(
                    change_section.name, entry.r_offset, subsection_offsets)
                target_name, target_offset = cls._resolve_target(
                    elf, symbol, entry, change_data, subsection_offsets)

                custom = CustomRelocation(
                    change_section=cls._custom_section(change_name),
                    change_offset=change_offset,
                    target_section=cls._custom_section(target_name),
                    target_offset=target_offset,
                )
                logging.info(f"Data relocation: {custom}")
                relocations.append(custom)

        if not relocations:
            logging.debug("No data relocations")
        return relocations

    @classmethod
    def _handle_rodata_relocations(
            cls, elf: ELFFile, subsection_offsets: Dict[str, int]) -> None:
        """Rejects relocations in ``.rodata``, e.g. a table of string ptrs.

        ``.rodata`` may be mapped read-only, so the loader cannot patch it.
        Reports every hole, then raises.
        """
        descriptions: List[str] = []
        for rel_section in cls._relocation_sections(elf, cls.RODATA):
            if rel_section.num_relocations() == 0:
                continue
            symtab = cls._symtab_for(elf, rel_section)
            change_section = elf.get_section(rel_section["sh_info"])
            change_data = change_section.data()

            logging.critical(f"{rel_section.num_relocations()} unsupported "
                             f"relocation(s) in {change_section.name}:")

            for relocation in rel_section.iter_relocations():
                entry = relocation.entry
                symbol = symtab.get_symbol(entry.r_info_sym)
                reloc_type = cls.BPF_RELOC_TYPE_NAMES.get(
                    entry["r_info_type"], f"<unknown {entry['r_info_type']}>")

                change_name, change_offset = cls._merged_offset(
                    change_section.name, entry.r_offset, subsection_offsets)
                target_name, target_offset = cls._resolve_target(
                    elf, symbol, entry, change_data, subsection_offsets)

                line = (f"*(&<{change_name}> + {change_offset}) = "
                        f"(&<{target_name}> + {target_offset})")
                logging.critical(f"  [{reloc_type}] {line}")
                descriptions.append(line)

        if descriptions:
            raise ValueError("Relocations inside .rodata are not supported: "
                             "it may be read-only at run time. "
                             f"Needed: {'; '.join(descriptions)}.")

    @classmethod
    def _align_sections(cls, sections: Dict[str, bytearray],
                        bss_len: int) -> int:
        """Pads .data and .rodata to a multiple of ``SECTION_ALIGNMENT``.

        Sections are laid out header, data, rodata, text, functions,
        relocations. Padding .data and .rodata keeps .rodata and .text
        aligned, provided the header is itself a multiple of it. .bss follows
        .data in the runtime's mutable buffer, so the padding of .data aligns
        it as well. .text is only padded to whole instructions: what follows
        it (function table, relocations) are packed structs, and a zero
        padding instruction would be rejected by the verifier (opcode 0, not
        the last instruction an exit).
        """
        assert EmBPFHeader.b_size() % cls.SECTION_ALIGNMENT == 0, (
            f"Header is {EmBPFHeader.b_size()} B, not a multiple of "
            f"{cls.SECTION_ALIGNMENT}; sections cannot be aligned by padding "
            "alone.")

        for name, align in ((cls.DATA, cls.SECTION_ALIGNMENT),
                            (cls.RODATA, cls.SECTION_ALIGNMENT),
                            (cls.TEXT, cls.INSTRUCTION_SIZE)):
            padding = -len(sections[name]) % align
            if padding:
                sections[name] += b"\x00" * padding
                logging.debug(f"Padded {name!r} with {padding} B")

        # .bss is materialised by the runtime, so only its length matters.
        padded_bss = bss_len + (-bss_len % cls.SECTION_ALIGNMENT)
        if padded_bss != bss_len:
            logging.debug(f"Grew .bss from {bss_len} to {padded_bss} B")
        return padded_bss
