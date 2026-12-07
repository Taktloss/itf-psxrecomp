#!/usr/bin/env python3
"""Switch tables whose bound branch has a filled delay slot.

GCC (ITF 2 event modules, SLES-02448) emits::

    sltiu v0,v1,N ; beqz v0,default ; <unrelated insn> ;
    lui v0,hi ; addiu v0,v0,lo ; sll v1,v1,2 ; addu v1,v1,v0 ;
    lw v0,0(v1) ; nop ; jr v0

Before this form was accepted the whole table stayed unresolved and every case
label not otherwise rooted ran in the interpreter.  The delay instruction runs
on both paths, so it must stay harmless: no control flow and no write to the
index, the guard or the base registers.

Usage: test_overlay_jump_table_delay_slot.py
"""
import struct
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
import compile_overlays as CO  # noqa: E402

LOAD = 0x80100000
NOP = 0x00000000
JR_RA = 0x03E00008
FRAME = 0x27BDFFE0          # addiu sp,sp,-32
UNFRAME = 0x27BD0020        # addiu sp,sp,32
SW_RA = 0xAFBF0010          # sw ra,16(sp)
MOVE_S6_A3 = 0x00E0B021     # addu s6,a3,zero
MOVE_V1_A3 = 0x00E01821     # addu v1,a3,zero  (writes the index)
MOVE_V0_A3 = 0x00E01021     # addu v0,a3,zero  (writes guard and base)
J_SELF = 0x08000000 | ((LOAD + 0x200) >> 2) & 0x03FFFFFF
JR_PC = LOAD + 0x28
TABLE = LOAD + 0x300
CASES = [LOAD + 0x40, LOAD + 0x50, LOAD + 0x60]
DEFAULT = LOAD + 0x70


def build(delay_word):
    words = {
        LOAD + 0x00: FRAME,
        LOAD + 0x04: 0x2C620003,                              # sltiu v0,v1,3
        LOAD + 0x08: 0x10400000 | ((DEFAULT - (LOAD + 0x0C)) >> 2),  # beqz v0
        LOAD + 0x0C: delay_word,
        LOAD + 0x10: 0x3C028010,                              # lui v0,0x8010
        LOAD + 0x14: 0x24420300,                              # addiu v0,v0,0x300
        LOAD + 0x18: 0x00031880,                              # sll v1,v1,2
        LOAD + 0x1C: 0x00621821,                              # addu v1,v1,v0
        LOAD + 0x20: 0x8C620000,                              # lw v0,0(v1)
        LOAD + 0x24: NOP,
        JR_PC: 0x00400008,                                    # jr v0
        LOAD + 0x2C: NOP,
        DEFAULT: JR_RA, DEFAULT + 4: UNFRAME,
    }
    for index, case in enumerate(CASES):
        words[case] = 0x24420001                              # addiu v0,v0,1
        words[case + 4] = JR_RA
        words[case + 8] = UNFRAME
        words[TABLE + index * 4] = case
    data = bytearray(0x400)
    for addr, word in words.items():
        struct.pack_into('<I', data, addr - LOAD, word)
    return bytes(data)


def resolve(data):
    proofs = []
    targets = CO._find_jump_table_targets(data, LOAD, len(data), LOAD,
                                          LOAD + len(data), JR_PC, 2,
                                          None, proofs)
    return targets, proofs


class DelayFilledBoundTests(unittest.TestCase):
    def test_independent_store_in_delay_slot_resolves(self):
        targets, proofs = resolve(build(SW_RA))
        self.assertEqual(targets, set(CASES))
        self.assertEqual(proofs[0]['table_base'], TABLE)
        self.assertEqual(proofs[0]['count'], 3)

    def test_independent_move_in_delay_slot_resolves(self):
        targets, _ = resolve(build(MOVE_S6_A3))
        self.assertEqual(targets, set(CASES))

    def test_delay_slot_writing_index_is_rejected(self):
        targets, _ = resolve(build(MOVE_V1_A3))
        self.assertEqual(targets, set())

    def test_delay_slot_writing_guard_or_base_is_rejected(self):
        targets, _ = resolve(build(MOVE_V0_A3))
        self.assertEqual(targets, set())

    def test_control_flow_in_delay_slot_is_rejected(self):
        targets, _ = resolve(build(J_SELF))
        self.assertEqual(targets, set())

    def test_walk_turns_case_labels_into_table_targets(self):
        walk = CO._walk_overlay_function(build(SW_RA), LOAD, 0x400, LOAD,
                                         LOAD + 0x400,
                                         ((LOAD, LOAD + 0x400),), False)
        self.assertEqual(set(walk['jump_table_targets']), set(CASES))


if __name__ == '__main__':
    unittest.main()
