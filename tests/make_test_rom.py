"""Create original ARM homebrew testing RGB565, combinations and SRAM.

No proprietary BIOS/header logo bytes are included. gpSP accepts this header.
Blue idle, green A/B, cyan direction, yellow direction plus A/B.
"""
from pathlib import Path
import struct

def make_rom(tone=False):
    words, labels, fixups, literals = [], {}, [], []
    def emit(x): words.append(x)
    def label(name): labels[name] = len(words) * 4
    def ldr(reg, value):
        literals.append((len(words), reg, value)); emit(0)
    def branch(name, cond=14):
        fixups.append((len(words), name, cond)); emit(0)
    ldr(0, 0x04000000); ldr(1, 0x403); emit(0xe1c010b0)  # mode 3, BG2
    ldr(0, 0x06000000); emit(0xe3a0101f); ldr(2, 240 * 160)
    label('fill'); emit(0xe0c010b2); emit(0xe2522001); branch('fill', 1)
    # Exercise ARM -> Thumb -> ARM and invalidation of recompiled IWRAM.
    # Overwrite the same two Thumb instructions and store their second result.
    ldr(4, 0x03000100); emit(0xe2845001)  # r5 = r4 | Thumb
    for value in (0x59,0x5a):
        ldr(2, 0x47702100 | value)  # movs r1,#value ; bx lr
        emit(0xe5842000)  # str r2,[r4]
        emit(0xe1a0e00f); emit(0xe12fff15)  # mov lr,pc ; bx r5
    ldr(0, 0x0e000000); emit(0xe5c01000)  # SRAM[0] = 5A
    if tone:
        # GBA PSG channel 1: continuous 1024 Hz, 50% duty, both speakers.
        for address, value in [(0x04000084, 0x80), (0x04000080, 0x1177),
                               (0x04000082, 2), (0x04000060, 0),
                               (0x04000062, 0xf080), (0x04000064, 0x8780)]:
            ldr(0, address); ldr(1, value); emit(0xe1c010b0)
    ldr(0, 0x04000130); ldr(3, 0x06000000)
    label('loop'); emit(0xe1d020b0); emit(0xe1e02002)  # invert active-low KEYINPUT
    emit(0xe31200f0); branch('direction',1)
    emit(0xe3120003)
    ldr(1, 0x7c00); branch('put', 0)
    ldr(1, 0x03e0); branch('put')
    label('direction'); emit(0xe3120003)
    ldr(1, 0x7fe0); branch('put', 0)
    ldr(1, 0x03ff)
    label('put')
    emit(0xe1a04003); emit(0xe3a05030)   # r4=VRAM start, 48 lines
    label('row'); emit(0xe3a06040)       # 64 pixels
    label('pixel'); emit(0xe0c410b2); emit(0xe2566001); branch('pixel',1)
    emit(0xe2844e16)                     # stride remainder = 352 bytes
    emit(0xe2555001); branch('row',1); branch('loop')
    for i, reg, value in literals:
        offset = len(words) * 4 - (i * 4 + 8)
        words[i] = 0xe59f0000 | reg << 12 | offset
        words.append(value)
    for i, target, cond in fixups:
        delta = (labels[target] - (i * 4 + 8)) // 4
        words[i] = cond << 28 | 0x0a000000 | (delta & 0xffffff)
    rom = bytearray(32768)
    struct.pack_into('<I', rom, 0, 0xea00002e)  # branch to 0xc0
    rom[0xa0:0xac] = b'H3TEST      '
    rom[0xac:0xb0] = b'H3TE'; rom[0xb0:0xb2] = b'00'; rom[0xb2] = 0x96
    rom[0xbd] = (-sum(rom[0xa0:0xbd]) - 0x19) & 255
    rom[0xc0:0xc0 + len(words) * 4] = struct.pack('<' + 'I' * len(words), *words)
    rom[0x400:0x40b] = b'SRAM_V113\0\0'
    return bytes(rom)

if __name__ == '__main__':
    p = Path(__file__).resolve().parents[1] / 'dist/GBA/H3TEST.gba'
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_bytes(make_rom()); print(p)
