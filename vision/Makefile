# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      Makefile
#       Purpose :   Build what VisiOn needs to run on the Mindset (stage 17 : see
#                   documents/plangui.md).
#       Date :      15th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       make            the drivers, in build/
#       make clean      remove build/
#
#       The drivers are 8086 code assembled with GNU as (.code16) and linked by ld into
#       .COM files : so nothing is needed but binutils.
#
BUILD = build

all: $(BUILD)/MOUSE.COM

$(BUILD)/MOUSE.COM: drivers/mouse.s
	mkdir -p $(BUILD)
	as --32 -o $(BUILD)/mouse.o $<
	ld -m elf_i386 -nostdlib -e start -Ttext=0x100 --oformat binary -o $@ $(BUILD)/mouse.o

clean:
	rm -rf $(BUILD)

.PHONY: all clean
