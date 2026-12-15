#!/usr/bin/env python3
# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      makecart.py
#       Purpose :   Make a Mindset ROM cartridge (.rom) from a program.
#       Date :      15th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       makecart.py <program> <cartridge.rom> [--ram <K>] [--data <file>]
#
#       The program is plain 8086 code, assembled to start at offset 0008. The BIOS jumps to
#       it at 8000:0008 (slot 1) or C000:0008 (slot 2), so it should find its segment from
#       CS, and not have either address in it. The header goes in front (documents/hardware.md,
#       Cartridges) :
#
#           0   "AD"        2   Flags       4   Sizes, in 4K units      6   Where the RAM is
#
#       The BIOS adds up all the words of the first half (as much as the size says), and
#       won't start it if they don't come to 0 : the last word is made to do that.
#
#       --ram   gives it that much battery backed RAM as well (8 is a real one's), after the
#               ROM and in the same 64K. INT EEH, AH = 14H says where it is.
#       --data  puts a file in the second half, 64K on from the first (9000:0000 or
#               D000:0000). Not with --ram.
#
# *******************************************************************************************
# *******************************************************************************************

import argparse,sys

UNIT = 4096
HALF = 65536
ROM,RAM,EXECUTE,MASTER = 0x01,0x02,0x04,0x10                                    # The flags. (The BIOS starts those with
                                                                                # ROM and MASTER.)
def Units(size):
    return (size + UNIT - 1) // UNIT

def Main():
    parser = argparse.ArgumentParser(description = "Make a Mindset ROM cartridge from a program.")
    parser.add_argument("program")
    parser.add_argument("cartridge")
    parser.add_argument("--ram",type = int,default = 0,metavar = "K",help = "battery backed RAM as well (a multiple of 4)")
    parser.add_argument("--data",metavar = "FILE",help = "a file for the second 64K")
    args = parser.parse_args()
    program = open(args.program,"rb").read()
    data = open(args.data,"rb").read() if args.data else b""
    first,second,ram = Units(8 + len(program) + 2),Units(len(data)),args.ram * 1024 // UNIT
    if args.ram < 0 or args.ram % 4 != 0:
        return "The RAM is in 4K units"
    if ram and data:
        return "--ram and --data can't both be used"
    if (first + ram) * UNIT > HALF:
        return "Too large : the program (and RAM) must fit in 64K"
    if second * UNIT > HALF:
        return "Too large : the data must fit in 64K"
    flags = ROM | EXECUTE | MASTER | (RAM if ram else 0)
    sizes = first | ((ram or second) << 8)
    words = [0x4441,flags,sizes,first * UNIT if ram else 0]
    rom = bytearray(b"".join(w.to_bytes(2,"little") for w in words) + program)
    rom = rom.ljust(first * UNIT - 2,b"\xFF")
    total = sum(int.from_bytes(rom[i:i+2],"little") for i in range(0,len(rom),2))
    rom += (-total & 0xFFFF).to_bytes(2,"little")
    if data:
        rom = rom.ljust(HALF,b"\xFF") + data.ljust(second * UNIT,b"\xFF")
    open(args.cartridge,"wb").write(rom)
    print("{0} : {1}K of ROM{2}".format(args.cartridge,(first + second) * 4,", {0}K of RAM".format(ram * 4) if ram else ""))
    return 0

if __name__ == "__main__":
    sys.exit(Main())
