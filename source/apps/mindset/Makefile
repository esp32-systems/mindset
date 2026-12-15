# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      Makefile
#       Purpose :   The Mindset emulator : build it for the board or the PC
#       Date :      15th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       make compile / upload / serial / all     for the board (see environment/board.make)
#       make emulator / run                      for the PC (see environment/emulator.make)
#
include ../../environment/system.make
APPNAME = mindset
#
#       The BIOS is built in, as a C array (biosRom) made from documents/roms/bios-1.7.rom
#       (the two 16K EPROMs, U60 and U59, combined : see documents/hardware.md).
#
ROMSOURCE = $(CURDIR)/bios_rom.c
RUNDEPS = $(ROMSOURCE)
include $(BUILDENVDIR)board.make

$(ROMSOURCE): $(ROOTDIR)../documents/roms/bios-1.7.rom $(ROOTDIR)scripts/bin2c.py
	$(PYTHON) $(ROOTDIR)scripts/bin2c.py $< $@ biosRom

prepare: $(ROMSOURCE)
