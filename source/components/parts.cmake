# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      parts.cmake
#       Purpose :   What the library is made of, on the board and on the PC.
#       Date :      11th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       Each part is a directory here, or in source/shared : systems or parts. They are in the order that their
#       include files are looked for. source/shared/environment/parts.cmake uses this.
#
set(LIBRARY_PARTS common display usb hid keyboard sound storage roms clock cpu80186 mcs48 mindset control)
set(LIBRARY_DEBUGGER cpu80186/debugger)
#
#       What the PC has of these (the rest is the board's hardware)
#
set(LIBRARY_RUNTIME_clock "")
