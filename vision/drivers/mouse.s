# *******************************************************************************************
# *******************************************************************************************
#
#      Name :      mouse.s
#      Purpose :   MOUSE.COM : a mouse driver (INT 33H) for the Mindset, so that VisiOn, set
#                  to use a mouse driver, has the Mindset's own mouse.
#      Date :      15th December 2026
#      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#      VisiOn's own mouse code (in VISION.EXE) has four kinds of mouse. Three are serial mice
#      on COM1 or COM2, by interrupts : the Mindset has no serial port without a module, and
#      no IRQ4. The fourth asks a mouse driver, by INT 33H, and only two of its calls :
#
#          AX = 0      Reset. AX = FFFF back if there is a driver (and BX the buttons, 2).
#          AX = 3      BX the buttons (bit 0 left, bit 1 right), CX the X (0-639), DX the Y
#                      (0-199). VisiOn takes the movement from how these change.
#
#      This is that driver. It stays in memory (a TSR), and asks the Mindset's BIOS for the
#      mouse : INT EEH, AH = 1FH, which gives the movement of each connector since it was
#      last asked (BX and CX for the left one, A ; DX and SI for the right one, B), and the
#      buttons (bits 4 and 5 of AL for A, of AH for B, low when pressed).
#
#      Which connector : only one is used, as the other can't just be added in. A connector
#      with nothing on it, or a joystick, reads as FF in both bytes (its switches, all open,
#      in every half), and the BIOS adds that up as a movement of -1, -1 each time the
#      keyboard sends the mice (whenever the mouse moves) : so the pointer would drift up
#      and to the left. A joystick's X and Y are always the same byte (its switches in each),
#      so the first connector whose X and Y differ is a mouse, and from then on that one is
#      used ; until then nothing moves. "MOUSE A" or "MOUSE B" chooses one instead.
#
#      "MOUSE H" is for VisiOn in 640 x 400 (vision/tools/install.py --hires) : the position
#      goes down to 399 rather than 199. (Letters may be put together : "MOUSE BH".) (The
#      emulator's mouse is B, the right, as the Service Manual's diagnostics want it.)
#
#      The other calls a program might make are answered as simply as they can be : 1 and 2
#      (show and hide the pointer : VisiOn draws its own) do nothing ; 4 sets the position ;
#      7 and 8 set the range of X and Y. The rest do nothing.
#
#      It uses only what a real Mindset has (its BIOS), so it runs on one.
#
#      Built with GNU as and ld (the Makefile) : 8086 instructions only, as a .COM file.
#
# *******************************************************************************************
# *******************************************************************************************

        .code16
        .arch   i8086
        .intel_syntax noprefix

        .text
        .org    0                                   # (Linked at 100H : a .COM file.)

        .globl  start
start:
        jmp     install

# *******************************************************************************************
#
#                              What stays in memory
#
# *******************************************************************************************

signature:
        .ascii  "MINDMOUS"                          # To know it is already there (install).

mouseX: .word   320                                 # The position,
mouseY: .word   100
minX:   .word   0                                   # and where it can be.
maxX:   .word   639
minY:   .word   0
maxY:   .word   199
buttons:
        .word   0                                   # Bit 0 left, bit 1 right : as last read.
connector:
        .byte   0                                   # 0 not known yet, 1 A, 2 B.
bottom: .word   199                                 # The lowest line : 199, or 399 for "H".

# -------------------------------------------------------------------------------------------
#
#      INT 33H : the mouse driver's calls (AX, the function).
#
# -------------------------------------------------------------------------------------------

handler:
        cmp     ax, 0
        je      fnReset
        cmp     ax, 3
        je      fnRead
        cmp     ax, 4
        je      fnSetPosition
        cmp     ax, 7
        je      fnRangeX
        cmp     ax, 8
        je      fnRangeY
        iret                                        # (1, 2 and the rest : nothing.)

#
#      0 : reset. The position to the middle, the movement so far thrown away.
#
fnReset:
        push    ax
        push    cx
        push    dx
        push    si
        call    readBIOS                            # (What has built up, forgotten.)
        mov     word ptr cs:[minX], 0
        mov     word ptr cs:[maxX], 639
        mov     word ptr cs:[minY], 0
        mov     ax, cs:[bottom]
        mov     cs:[maxY], ax
        shr     ax, 1
        mov     word ptr cs:[mouseX], 320
        mov     cs:[mouseY], ax
        pop     si
        pop     dx
        pop     cx
        pop     ax
        mov     ax, 0xFFFF                          # There is a driver,
        mov     bx, 2                               # and the mouse has 2 buttons.
        iret

#
#      3 : the buttons and the position.
#
fnRead:
        push    ax
        push    si
        call    readBIOS
        pop     si
        pop     ax
        mov     bx, cs:[buttons]
        mov     cx, cs:[mouseX]
        mov     dx, cs:[mouseY]
        iret

#
#      4 : put the pointer at CX, DX.
#
fnSetPosition:
        mov     cs:[mouseX], cx
        mov     cs:[mouseY], dx
        call    clamp
        iret

#
#      7 : X from CX to DX ; 8 : Y from CX to DX.
#
fnRangeX:
        mov     cs:[minX], cx
        mov     cs:[maxX], dx
        call    clamp
        iret

fnRangeY:
        mov     cs:[minY], cx
        mov     cs:[maxY], dx
        call    clamp
        iret

# -------------------------------------------------------------------------------------------
#
#      Ask the BIOS what the mouse has done, and add it to the position and the buttons.
#      (AX, BX, CX, DX and SI are changed.)
#
# -------------------------------------------------------------------------------------------

readBIOS:
        mov     ah, 0x1F
        int     0xEE                                # AL, AH buttons ; BX, CX and DX, SI moves.
        cmp     byte ptr cs:[connector], 0          # Not known yet : a connector whose X and
        jne     5f                                  # Y differ has a mouse on it.
        cmp     bx, cx
        je      3f
        mov     byte ptr cs:[connector], 1
        jmp     5f
3:      cmp     dx, si
        je      4f
        mov     byte ptr cs:[connector], 2
        jmp     5f
4:      and     al, ah                              # Still not known : no movement, and the
        jmp     7f                                  # buttons from either.

5:      cmp     byte ptr cs:[connector], 1          # A : BX, CX and AL.
        je      6f
        mov     bx, dx                              # B : DX, SI and AH.
        mov     cx, si
        mov     al, ah
6:      add     cs:[mouseX], bx
        add     cs:[mouseY], cx
        call    clamp
7:      not     al                                  # (Low when pressed : so a 1 is now down),
        mov     bx, 0                               # bit 4 the left button,
        test    al, 0x10
        jz      1f
        or      bx, 1
1:      test    al, 0x20                            # bit 5 the right.
        jz      2f
        or      bx, 2
2:      mov     cs:[buttons], bx
        ret

# -------------------------------------------------------------------------------------------
#
#      Keep the position in its range (signed : a move to the left of 0 is below it).
#
# -------------------------------------------------------------------------------------------

clamp:
        push    ax
        mov     ax, cs:[mouseX]
        cmp     ax, cs:[minX]
        jge     1f
        mov     ax, cs:[minX]
1:      cmp     ax, cs:[maxX]
        jle     2f
        mov     ax, cs:[maxX]
2:      mov     cs:[mouseX], ax
        mov     ax, cs:[mouseY]
        cmp     ax, cs:[minY]
        jge     3f
        mov     ax, cs:[minY]
3:      cmp     ax, cs:[maxY]
        jle     4f
        mov     ax, cs:[maxY]
4:      mov     cs:[mouseY], ax
        pop     ax
        ret

residentEnd:                                        # Everything after this is let go.

# *******************************************************************************************
#
#                              Installing it (not kept)
#
# *******************************************************************************************

install:
        push    cs
        pop     ds
        xor     ax, ax                              # Is the vector for INT EEH set (the
        mov     es, ax                              # Mindset's BIOS) ?
        mov     ax, es:[0xEE * 4]
        or      ax, es:[0xEE * 4 + 2]
        jnz     haveBIOS
        mov     dx, offset notMindset
        jmp     sayAndExit

haveBIOS:
        les     bx, es:[0x33 * 4]                   # Already there ? (Its signature, at the
        cmp     word ptr es:[bx - (handler - signature)], 0x494D # same place before the
        jne     notThere                            # handler : "MI" "ND".)
        cmp     word ptr es:[bx - (handler - signature) + 2], 0x444E
        jne     notThere
        mov     dx, offset already
        jmp     sayAndExit

notThere:
        mov     si, 0x81                            # The command line, to its end (0DH) : A
1:      lodsb                                       # or B chooses the connector, H the 400
        cmp     al, 0x0D                            # lines.
        je      4f
        and     al, 0xDF                            # (Upper case.)
        cmp     al, 'A'
        jne     2f
        mov     byte ptr [connector], 1
2:      cmp     al, 'B'
        jne     3f
        mov     byte ptr [connector], 2
3:      cmp     al, 'H'
        jne     1b
        mov     word ptr [bottom], 399
        mov     word ptr [maxY], 399
        mov     word ptr [mouseY], 200
        jmp     1b
4:      mov     ah, 0x1F                            # Forget the movement so far.
        int     0xEE
        mov     dx, offset handler                  # INT 33H is now this (DS = CS).
        mov     ax, 0x2533
        int     0x21
        mov     dx, offset installed
        mov     ah, 0x09
        int     0x21
        mov     dx, offset residentEnd + 15         # Keep the PSP and the driver (in
        mov     cl, 4                               # paragraphs), and end.
        shr     dx, cl
        mov     ax, 0x3100
        int     0x21

sayAndExit:
        mov     ah, 0x09
        int     0x21
        mov     ax, 0x4C01
        int     0x21

installed:
        .ascii  "Mindset mouse driver (INT 33H) installed\r\n$"
already:
        .ascii  "Mindset mouse driver already installed\r\n$"
notMindset:
        .ascii  "Not a Mindset : no INT EEH\r\n$"
