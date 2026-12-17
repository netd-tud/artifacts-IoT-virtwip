import struct
import logging
from dataclasses import dataclass
from enum import IntEnum, verify, UNIQUE
from typing import List, Dict, Any, ClassVar

@verify(UNIQUE)
class CustomSection(IntEnum):
    DATA = 1
    BSS = 2
    RODATA = 3

@dataclass
class CustomRelocation:
    change_section: CustomSection
    change_offset: int
    target_section: CustomSection
    target_offset: int

    FMT = "<BiBi"

    @classmethod
    def from_bytes(cls, binary: bytes):
        attr = struct.unpack_from(cls.FMT, binary)
        return cls(
                CustomSection(attr[0]),
                attr[1],
                CustomSection(attr[2]),
                attr[3]
                )

    def to_bytes(self) -> bytes:
        return struct.pack(
                self.FMT,
                self.change_section,
                self.change_offset,
                self.target_section,
                self.target_offset
                )

    def __str__(self) -> str:
        return f"*(.{self.change_section.name.lower()} + {self.change_offset}) = &(.{self.target_section.name.lower()} + {self.target_offset})"

    @classmethod
    def b_size(cls) -> int:
        return struct.calcsize(cls.FMT)

