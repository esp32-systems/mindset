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
#       The 80186 debugger (F10 ; -debug on the PC starts in it) : see
#       library/cpu80186/debugger/cpu_debugger.h.
#
CPU_DEBUGGER = 1
#
#       The ROMs are built in, as C arrays made from documents/roms by bin2c.py : the BIOS
#       (biosRom : the two 16K EPROMs, U60 and U59, combined, see documents/hardware.md),
#       the supervisory 8042's (supervisorRom), the keyboard 8749's (keyboardRom) and the
#       sound 8042's (soundRom : only disassembled, as the sound is emulated by function).
#
ROMDIR = $(ROOTDIR)../documents/roms
ROMSOURCES = $(CURDIR)/bios_rom.c $(CURDIR)/supervisor_rom.c $(CURDIR)/keyboard_rom.c $(CURDIR)/sound_rom.c
RUNDEPS = $(ROMSOURCES)
include $(BUILDENVDIR)board.make

$(CURDIR)/bios_rom.c: $(ROMDIR)/bios-1.7.rom $(ROOTDIR)scripts/bin2c.py
	$(PYTHON) $(ROOTDIR)scripts/bin2c.py $< $@ biosRom
$(CURDIR)/supervisor_rom.c: $(ROMDIR)/supervisor-8042.rom $(ROOTDIR)scripts/bin2c.py
	$(PYTHON) $(ROOTDIR)scripts/bin2c.py $< $@ supervisorRom
$(CURDIR)/keyboard_rom.c: $(ROMDIR)/keyboard-8749-3.0.rom $(ROOTDIR)scripts/bin2c.py
	$(PYTHON) $(ROOTDIR)scripts/bin2c.py $< $@ keyboardRom
$(CURDIR)/sound_rom.c: $(ROMDIR)/sound-8042.rom $(ROOTDIR)scripts/bin2c.py
	$(PYTHON) $(ROOTDIR)scripts/bin2c.py $< $@ soundRom

prepare: $(ROMSOURCES)
