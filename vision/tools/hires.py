# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      hires.py
#       Purpose :   Change VisiOn to use the Mindset's 640 x 400 mode, rather than the CGA's
#                   640 x 200 (install.py --hires).
#       Date :      15th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       How VisiOn draws (VISION.EXE, file offsets ; it is loaded as one piece, at 6E80H
#       further on in memory than the file, under DOS 2.11 with MOUSE.COM)
#       ------------------------------------------------------------------------------------
#
#       All of VisiOn's drawing is in VISION.EXE (VisiHost), none in the .VOS files. There is
#       one general bit blitter, with a raster operation for each row (8700-883B, 8E45-8F10),
#       and a few routines that know the CGA's layout by heart.
#
#       Every bitmap, the screen too, is kept as two halves : the even rows, and the odd ones
#       at a "bank" offset. A bitmap's descriptor holds +4 its memory (0 for the screen, which
#       is B800:0000), +6 its width, +8 its height, +A the bank (2000H for the CGA), and +C to
#       +12 a rectangle to clip to. The blitter's set up (8460) works out the bytes in a row
#       from the width ; its loop (8E13) adds the bank on an odd row, and the row bytes after
#       each odd one. So row y is at (y / 2) * row bytes + (y odd) * bank.
#
#       The Mindset's 640 x 400 x 1 mode (INT EFH AH=00H, mode 6) has its rows one after
#       another, 80 bytes each, and the bytes of a row in the same order as the CGA's. That
#       is the same sum with row bytes 160 and bank 80 : (y / 2) * 160 + (y odd) * 80 = y * 80.
#       So the general blitter needs only the screen's descriptor changed, and its row bytes
#       doubled (memory bitmaps stay as they are). The rest is the places where 80, 2000H,
#       200 or 199 is written in :
#
#           7ADD        the mode : INT 10H AH=0 AL=6 (the CGA's 640 x 200) becomes INT EFH,
#                       which takes the same AH and AL for the Mindset's mode 6. Leaving
#                       VisiOn (7AF0) goes back by INT 10H, as before.
#           7547, 75A6  the two screen descriptors : height, bank and clipping height.
#           8460        a bitmap's row bytes : doubled if it is the screen (+4 is 0), in 14
#                       bytes of padding at 8D92 (there is no room in place).
#           8C38, 8D08, 8D60    saving and restoring what is under a menu : its own sums.
#           8D0         clearing a row of text (the start up screen) : 25 rows of 16 lines,
#                       so that all 400 lines are cleared.
#           7920-7960, 8B48, F460   the screen's height, given or used. (Not 767E and 76A4 :
#                       the start up picture, 640 x 200 from its file, drawn at the top.)
#           A100, A6E0  the mouse position's limits.
#           A2DF-A4B9   the pointer : where it is, saving what is under it, drawing it and
#                       putting back. Its save and restore loops copy 3 bytes of a row and
#                       then step 4DH (80 - 3) in each bank : 9DH doesn't fit in the signed
#                       byte, but with the rows one after another each row is just 80 on, so
#                       the loops step 4DH from row to row, with no second pointer.
#
#       And in the OS (VISI_ON\SEG00000.VOS), which keeps its own idea of the screen :
#
#           2456        the Services application's screen rectangle, 0, 0, 640, 200.
#           E31, 23686  where the command bar goes : y 189 (and 640 wide, 11 high), as data
#                       and in code.
#
#       The .VOS files are encrypted, simply : VISION.EXE (D390) XORs the first and third
#       words of every 8 bytes, from the start of each piece it loads, with two keys made
#       from two words of its header (file offsets 20CH and 20EH : each negated, then the
#       low bytes swapped). SEG00000.VOS is decrypted, changed and encrypted again.
#
#       What isn't changed : the fonts and pictures are VisiOn's own, made for 200 lines, so
#       text is half as tall as it was (and very clear), and pictures (Word's logo) are
#       squashed. On a real Mindset the 400 line mode is interlaced, and flickers.
#
# *******************************************************************************************
# *******************************************************************************************

import struct

#
#       VISION.EXE : (file offset, what is there, what it becomes), all in hex. Each is
#       checked before it is changed, so a different VISION.EXE is refused.
#
PROGRAM_PATCHES = [
    (0x7AE1,"cd10","cdef"),                                                         # The mode : INT EFH, not INT 10H.

    (0x755A,"c74408c800","c744089001"),                                             # Screen descriptor 1 : height 400,
    (0x7562,"c7440a0020","c7440a5000"),                                             # bank 80,
    (0x7582,"c74412c800","c744129001"),                                             # clipped at 400.
    (0x75B9,"c74408c800","c744089001"),                                             # Screen descriptor 2, the same.
    (0x75C1,"c7440a0020","c7440a5000"),
    (0x75E1,"c74412c800","c744129001"),

    (0x846E,"d1e08b570ac3","e92109909090"),                                         # Row bytes : JMP 8D92, and there
    (0x8D92,"0000000000000000000000000000",                                         # SHL AX,1 / CMP [BX+4],0 / JNE +2 /
            "d1e0837f04007502d1e08b570ac3"),                                        # SHL AX,1 / MOV DX,[BX+A] / RET

    (0x8D74,"b85000","b8a000"),                                                     # Under a menu : (y / 2) * 160,
    (0x8D89,"b85000","b8a000"),                                                     # 160 - width to the next pair,
    (0x8C38,"81c60020","81c65000"),                                                 # and the odd rows 80 on, when
    (0x8D08,"81c70020","81c75000"),                                                 # saved and when put back.

    (0x08D6,"ba4001","ba0005"),                                                     # A row of text : 16 lines, 1280
    (0x08E6,"b94001","b98002"),                                                     # bytes on, cleared as two halves
    (0x08EF,"81c70020","81c78002"),                                                 # of 640 one after the other.

    (0x795E,"b8c800","b89001"),                                                     # The screen's height, when asked,
    (0x8B48,"b8c800","b89001"),                                                     # and where it is used.
    (0xF462,"c800","9001"),                                                         # (The size table : 640 x 200.)

    (0xA10E,"81fac800","81fa9001"),                                                 # The mouse : setting the position,
    (0xA6FC,"81fac800","81fa9001"),                                                 # and keeping it in 0-399.
    (0xA702,"bac700","ba8f01"),

    (0xA36A,"81fab800","81fa8001"),                                                 # The pointer : no lower than 384
    (0xA370,"bab800","ba8001"),                                                     # (it is 16 high),
    (0xA37A,"b85000","b8a000"),                                                     # its address : (y / 2) * 160, the
    (0xA383,"81c30020","81c35000"),                                                 # odd row 80 on,
    (0xA3A2,"a5a487dea5a487de83c64d83c34d","a5a483c64da5a483c64d90909090"),        # saving under it : 80 a row,
    (0xA2F3,"a5a487dfa5a487df83c74d83c34d","a5a483c74da5a483c74d90909090"),        # putting it back : 80 a row,
    (0xA454,"b85000","b8a000"),                                                     # drawing it : (y / 2) * 160, and
    (0xA472,"bb0020ba5000","bb5000baa000"),                                         # each row 80 on.
]

#
#       SEG00000.VOS, decrypted : the same.
#
OS_PATCHES = [
    (0x2456,"8002c800","80029001"),                                                 # Services : the screen, 640 x 400.
    (0x0E31,"bd0080020b00","850180020b00"),                                         # The command bar at 389, not 189,
    (0x23686,"c746fa8002c746f8bd00","c746fa8002c746f88501"),                       # as data and in code.
]

KEY_OFFSETS = (0x20C,0x20E)                                                         # VISION.EXE's words the keys are made from.

def _apply(data,patches,name):
    """Make the changes in a bytearray, checking each is what it should be first."""
    for at,old,new in patches:
        old,new = bytes.fromhex(old),bytes.fromhex(new)
        if data[at:at + len(old)] != old:
            raise ValueError("%s isn't the one known (at %X)" % (name,at))
        data[at:at + len(new)] = new

def keys(program):
    """The two keys the .VOS files are encrypted with, from VISION.EXE's header : each word
    negated, then their low bytes swapped (as VISION.EXE does at file 297-29B)."""
    a = (-struct.unpack_from("<H",program,KEY_OFFSETS[0])[0]) & 0xFFFF
    b = (-struct.unpack_from("<H",program,KEY_OFFSETS[1])[0]) & 0xFFFF
    return (a & 0xFF00) | (b & 0xFF),(b & 0xFF00) | (a & 0xFF)

def _crypt(data,key):
    """Encrypt or decrypt (it is the same) : the first and third words of each 8 bytes."""
    for i in range(0,len(data) - 7,8):
        for offset,k in ((0,key[0]),(4,key[1])):
            struct.pack_into("<H",data,i + offset,struct.unpack_from("<H",data,i + offset)[0] ^ k)

def patchProgram(program):
    """VISION.EXE, changed for 640 x 400."""
    data = bytearray(program)
    _apply(data,PROGRAM_PATCHES,"VISION.EXE")
    return bytes(data)

def patchOS(seg,program):
    """SEG00000.VOS, changed for 640 x 400 : decrypted with the keys from (the unchanged)
    VISION.EXE, changed, and encrypted again."""
    key = keys(program)
    data = bytearray(seg)
    _crypt(data,key)
    _apply(data,OS_PATCHES,"SEG00000.VOS")
    _crypt(data,key)
    return bytes(data)
