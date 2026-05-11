#!/usr/bin/env python3
"""
Write a minimal MBR partition table to a raw disk image.
Usage: make_mbr.py <image> <part_start_lba> <part_size_sectors>

Writes a DOS MBR with one FAT16 primary partition.
"""
import sys, struct

def lba_to_chs(lba, heads=16, spt=63):
    """Convert LBA to CHS tuple (capped at max CHS values)."""
    c = lba // (heads * spt)
    h = (lba // spt) % heads
    s = (lba % spt) + 1
    c = min(c, 1023)
    h = min(h, 254)
    s = min(s, 63)
    return c, h, s

def pack_chs(c, h, s):
    return bytes([h, (s & 0x3F) | ((c >> 8) << 6), c & 0xFF])

img_path   = sys.argv[1]
part_start = int(sys.argv[2])
part_size  = int(sys.argv[3])

with open(img_path, 'r+b') as f:
    f.seek(0)
    mbr = bytearray(512)

    # Bootstrap code: just a far jump to 0x7C00+446 (standard GRUB will overwrite)
    mbr[0] = 0xEB  # jmp short
    mbr[1] = 0x3C  # +0x3C
    mbr[2] = 0x90  # nop
    # "LAGRANGE" OEM name at offset 3 (optional, informational)
    mbr[3:11] = b'LAGRANGE'

    # Partition table at offset 446
    # Entry 0: FAT16 partition, type 0x0E (FAT16 LBA)
    p = 446
    mbr[p]   = 0x80                              # bootable flag
    sc, sh, ss = lba_to_chs(part_start)
    mbr[p+1:p+4] = pack_chs(sc, sh, ss)         # CHS start
    mbr[p+4] = 0x0E                              # partition type: FAT16 LBA
    ec, eh, es = lba_to_chs(part_start + part_size - 1)
    mbr[p+5:p+8] = pack_chs(ec, eh, es)         # CHS end
    struct.pack_into('<I', mbr, p+8,  part_start) # LBA start
    struct.pack_into('<I', mbr, p+12, part_size)  # LBA size

    # MBR signature
    mbr[510] = 0x55
    mbr[511] = 0xAA

    f.seek(0)
    f.write(mbr)

print(f"MBR written: partition at LBA {part_start}, {part_size} sectors")
