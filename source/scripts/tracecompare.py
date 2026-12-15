# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      tracecompare.py
#       Purpose :   Compare the emulator's 80186 with MAME's, instruction by instruction.
#       Date :      15th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       MAME is used as a program, not its code : its debugger writes a trace of the BIOS
#       running, with the registers before each instruction, and this compares it with the
#       emulator's (build/mindset -trace <count>), which prints the same layout.
#
#       python3 tracecompare.py replay <MAME trace> <replay file>
#           Writes, for each IN / INS in MAME's trace, the port, the size and the value MAME
#           read (from the registers on the next line), one a line : "port size value" in
#           hex. build/mindset -replay <replay file> gives the CPU those values, in order,
#           so the two see the same I/O and should run the same instructions.
#
#       python3 tracecompare.py compare <MAME trace> <emulator trace>
#           Shows the first instruction where the two differ (address or registers), with
#           the few before it, or says they are the same.
#
#       Making MAME's trace (a debugger script of two lines, run with an offscreen display) :
#
#           trace mame.txt,maincpu,noloop,{tracelog "AX=%04X CX=%04X DX=%04X BX=%04X
#               SP=%04X BP=%04X SI=%04X DI=%04X ES=%04X SS=%04X DS=%04X ",ax,cx,dx,bx,sp,bp,
#               si,di,es,ss,ds}                                     (all one line)
#           go
#
#           QT_QPA_PLATFORM=offscreen mame mindset -debug -debugger qt -debugscript <script>
#               -video soft -window -sound none -nothrottle -seconds_to_run 1
#
#       MAME does not trace the first instruction (at FFFF0), so the emulator's trace is
#       lined up on MAME's first address.
#
import re,sys

#
#       A trace line : the registers, the 20 bit address, the instruction.
#
LINE = re.compile(r'(AX=([0-9A-F]{4}) CX=([0-9A-F]{4}) DX=([0-9A-F]{4}).*?DS=[0-9A-F]{4}) ([0-9A-F]{5}): +(.*)')

def load(name):
    """Read a trace : a list of (address, registers text, AX, DX, instruction, line).

    A REP string instruction is traced once for each step it takes before being
    interrupted : the emulator's -trace runs a step at a time, MAME's trace sometimes takes
    two at once. So a run of the same REP instruction is kept as its first line only (the
    registers as it starts), and the two are compared from where it ends."""
    out = []
    for text in open(name,errors = "replace"):
        m = LINE.match(text)
        if m:
            entry = (m.group(5),m.group(1),int(m.group(2),16),int(m.group(4),16),m.group(6).strip().lower(),text.rstrip())
            if out and entry[0] == out[-1][0] and entry[4].startswith("rep"):  # The same REP, carrying on :
                continue                                                         # only its first line is kept.
            if out and int(entry[0],16) == int(out[-1][0],16) + 1 and \
                    re.search(r'\b[cdes]s:',out[-1][4]) and entry[1] == out[-1][1]:
                continue                                                         # MAME traces a segment prefix
            out.append(entry)                                                    # on its own, then the instruction
                                                                                 # (a byte on) : one is kept.
    return out

def replay(mameName,replayName):
    """Write the values MAME's IN instructions read, in order."""
    trace = load(mameName)
    with open(replayName,"w") as f:
        for i in range(len(trace) - 1):
            instruction = trace[i][4]
            m = re.match(r'in +(al|ax),(dx|[0-9a-f]+h)',instruction)                   # IN AL/AX, port or DX
            if m is None:
                continue
            port = trace[i][3] if m.group(2) == "dx" else int(m.group(2)[:-1],16)
            after = trace[i + 1][2]                                                     # AX after it.
            if m.group(1) == "al":
                f.write("{0:04X} 8 {1:02X}\n".format(port,after & 0xFF))
            else:
                f.write("{0:04X} 16 {1:04X}\n".format(port,after))

def compare(mameName,oursName):
    """Show where the two traces first differ."""
    mame = load(mameName)
    ours = load(oursName)
    start = [i for i,o in enumerate(ours) if o[0] == mame[0][0]]
    if not start:
        print("The emulator's trace never reaches MAME's first address",mame[0][0])
        return
    ours = ours[start[0]:]
    for i,(a,b) in enumerate(zip(mame,ours)):
        if a[0] != b[0] or a[1] != b[1]:
            print("First difference at instruction",i)
            for j in range(max(0,i - 4),i + 2):
                print("  MAME",mame[j][5][:180])
                print("  OURS",ours[j][5][:180])
            return
    print("The same for",min(len(mame),len(ours)),"instructions")

if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "replay":
        replay(sys.argv[2],sys.argv[3])
    elif len(sys.argv) == 4 and sys.argv[1] == "compare":
        compare(sys.argv[2],sys.argv[3])
    else:
        print("python3 tracecompare.py replay <MAME trace> <replay file>")
        print("python3 tracecompare.py compare <MAME trace> <emulator trace>")
