#!/usr/bin/env python3
# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      runtests.py
#       Purpose :   Loads and runs each tape, and tries the menu and control.py.
#       Date :      25th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       python3 runtests.py [name ...]      all of them, or those named
#
#       programs    MS-DOS, Vyper, a CAD program, GW-BASIC and Lumena, each to a picture it should have
#       dos         files copied to and from a DOS disk, and DOS reading them ; a hard disk (/hd0)
#       serial      the RS-232 module : DOS's COM1, and GW-BASIC's, with this at the other end
#       control     control.py's commands, the menu, the debugger, and the settings
#
#       "make emulator" first. The disks are in disks/ (documents/roms.md) : copies are used. They run flat out, with no
#       window and no sound. A picture is known by its checksum : these are what the emulator before this one, of 15th
#       December 2026, drew, every pixel the same.
#

import os, shutil, socket, subprocess, sys, tempfile, time, zlib

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
PROGRAM = os.path.join(ROOT, "build", "mindset")
DISKS = os.path.join(ROOT, "disks")
QUIET = dict(os.environ, SDL_VIDEODRIVER = "dummy", SDL_AUDIODRIVER = "dummy")
PROGRAMS = [                                                                    # What, frames, its picture, its disks, what is typed
    ("MS-DOS 2.11, at its prompt", 2400, 0x085CEBDC, ["msdos-2.11.imd"], None),
    ("Vyper's title", 7200, 0x6E22FE72, ["vyper.imd"], None),
    ("The CAD program, asking for its data disk", 9000, 0xCA085D4D, ["cad-boot.imd"], None),
    ("GW-BASIC", 6600, 0x609CEE22, ["msdos-2.11.imd", "gw-basic.imd"], "b:\\nbasic\\n"),
    ("Lumena's title", 6600, 0x3E459034, ["msdos-2.11.imd", "lumena.imd"], "b:\\nlumena\\n"),
]
failed = 0

def Check(what, right, seen = ""):
    global failed
    print("{0:<62} : {1}".format(what, "right" if right else "WRONG " + str(seen)))
    failed += not right

def Programs():
    with tempfile.TemporaryDirectory() as tmp:
        running = []
        for n, (what, frames, wanted, disks, typed) in enumerate(PROGRAMS):     # All at once, each with its own storage
            storage = os.path.join(tmp, str(n))
            os.mkdir(storage)
            options = []
            for d, disk in enumerate(disks):
                shutil.copy(os.path.join(DISKS, disk), storage)
                options += ["-disk" + str(d), disk]
            if typed: options += ["-type", typed, "-typedelay", "40"]
            picture = os.path.join(tmp, str(n) + ".ppm")
            running.append((what, wanted, picture, subprocess.Popen([PROGRAM, "-storage", storage, "-headless", "-noconfig",
                            "-speed", "0", "-frames", str(frames), "-screenshot", picture, *options], env = QUIET,
                            stdout = subprocess.DEVNULL, stderr = subprocess.DEVNULL)))
        for what, wanted, picture, program in running:
            program.wait(timeout = 100)
            crc = zlib.crc32(open(picture, "rb").read()) if os.path.exists(picture) else 0
            Check(what, crc == wanted, "{0:08X}".format(crc))

def FreePort():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port

class Emulator:                                                                 # One running, and control.py
    def __init__(self, tmp, *options):
        self.port = str(FreePort())
        self.program = subprocess.Popen([PROGRAM, "-storage", tmp, "-headless", "-control", self.port, *options], env = QUIET,
                                        stdout = subprocess.DEVNULL, stderr = subprocess.DEVNULL)
        time.sleep(0.7)

    def Do(self, *words):
        r = subprocess.run([sys.executable, os.path.join(ROOT, "source/scripts/control.py"), "--port", "tcp:localhost:" + self.port,
                            *words], capture_output = True, text = True, timeout = 100)
        return r.stdout + r.stderr

    def Close(self):
        self.program.terminate()
        self.program.wait()

def Dos():
    with tempfile.TemporaryDirectory() as tmp, tempfile.TemporaryDirectory() as here:
        shutil.copy(os.path.join(DISKS, "msdos-2.11.imd"), tmp)
        os.mkdir(os.path.join(tmp, "hd0"))
        open(os.path.join(tmp, "hd0", "HELLO.TXT"), "w").write("Hello\r\n")
        mine = os.path.join(here, "mine.txt")
        open(mine, "w").write("Some text of mine\r\n")
        emulator = Emulator(tmp, "-noconfig", "-speed", "0", "-disk0", "msdos-2.11.imd")
        try:
            Do = emulator.Do
            Do("new", "test.imd")
            Do("mount", "1", "test.imd")
            Do("dput", "1", mine, "MINE.TXT")
            Check("dput, and dir", "MINE.TXT" in Do("dir", "1").upper(), Do("dir", "1"))
            Check("disks", "test.imd" in Do("disks") and "Hard disk C" in Do("disks"), Do("disks"))
            Do("run", "2400")
            Do("resume")
            Do("type", "copy b:mine.txt c:copied.txt\\n\\p\\p\\p\\pcopy c:hello.txt b:\\n\\p\\p\\p\\p")
            Do("run", "1200")
            copied = os.path.join(tmp, "hd0", "COPIED.TXT")
            names = os.listdir(os.path.join(tmp, "hd0"))
            Check("DOS copies from a floppy to the hard disk", any(n.upper() == "COPIED.TXT" for n in names) and
                  open(os.path.join(tmp, "hd0", [n for n in names if n.upper() == "COPIED.TXT"][0])).read() == "Some text of mine\n", names)
            Do("umount", "1")
            Do("dget", "test.imd", "HELLO.TXT", os.path.join(here, "back.txt"))
            back = os.path.join(here, "back.txt")
            Check("and from it, to a floppy", os.path.exists(back) and open(back).read() == "Hello\n", Do("dir", "test.imd"))
        finally:
            emulator.Close()

def Control():
    with tempfile.TemporaryDirectory() as tmp:
        for name in ("msdos-2.11.imd", "vyper.imd"): shutil.copy(os.path.join(DISKS, name), tmp)
        emulator = Emulator(tmp)
        try:
            Do = emulator.Do
            Check("status", "running" in Do("status"), Do("status"))
            Do("poke", "20000", "12", "34")
            Check("poke, and peek", "12 34" in Do("peek", "20000", "2"), Do("peek", "20000", "2"))
            Do("pause")
            Do("regs", "bx=1234")
            Check("regs", "BX=1234" in Do("regs"), Do("regs"))
            Do("resume")
            Do("key", "print")
            menu = Do("menu")
            Check("Print Screen opens the menu", "Mindset" in menu and "Drive A" in menu, menu)
            Do("key", "down", "down", "return")                                 # Drive A : (empty), msdos-2.11.imd, vyper.imd
            menu = Do("menu")
            Check("It lists the disks", "msdos-2.11.imd" in menu and "vyper.imd" in menu, menu)
            Do("key", "down", "return")
            Check("One goes in, and the menu shuts", "msdos-2.11.imd" in Do("disks") and "shut" in Do("menu"), Do("disks") + Do("menu"))
            cfg = os.path.join(tmp, "mindset.cfg")
            text = open(cfg).read() if os.path.exists(cfg) else ""
            Check("The settings are kept", "msdos-2.11.imd" in text, text)
            Do("key", "ctrl+f12")
            Check("Ctrl-F12 is turbo", "flat out" in Do("speed"), Do("speed"))
            Do("key", "ctrl+f12")
            Do("key", "scroll")
            time.sleep(0.3)
            a = Do("status")
            time.sleep(0.5)
            Check("Scroll Lock stops it", a == Do("status"), a + Do("status"))
            Do("key", "f5")
            time.sleep(0.5)
            Check("and F5 runs it", a != Do("status"), a)
            Do("run", "50")
            Check("run", "paused" in Do("status"), Do("status"))
        finally:
            emulator.Close()
        emulator = Emulator(tmp)
        Check("The disk is there next time", "msdos-2.11.imd" in emulator.Do("disks"), emulator.Do("disks"))
        emulator.Close()

def Serial():
    with tempfile.TemporaryDirectory() as tmp:
        for name in ("msdos-2.11.imd", "gw-basic.imd"): shutil.copy(os.path.join(DISKS, name), tmp)
        emulator = Emulator(tmp, "-noconfig", "-uart", "-speed", "0", "-disk0", "msdos-2.11.imd", "-disk1", "gw-basic.imd")
        try:
            Do = emulator.Do
            wire = socket.create_connection(("127.0.0.1", 6511), timeout = 10)
            wire.settimeout(25)
            def Hear(end):                                                      # What comes, until that
                heard = b""
                try:
                    while not heard.endswith(end): heard += wire.recv(1)
                except (socket.timeout, OSError): pass
                return heard
            Do("run", "2400")
            Do("resume")
            Do("type", "echo Hello from DOS>com1\\n")
            heard = Hear(b"\r\n")
            Check("DOS sends to COM1", heard == b"Hello from DOS\r\n", heard)
            Do("type", "b:\\nbasic\\n\\p\\p\\p\\p\\p\\p\\p\\p")
            lines = ['10 OPEN "COM1:9600,N,8,1" AS #1', '20 PRINT #1,"READY"', '30 LINE INPUT #1,A$', '40 PRINT #1,"GOT ";A$',
                     '50 S=0:FOR I=1 TO 1000:S=S+ASC(INPUT$(1,#1)):NEXT', '60 PRINT #1,"SUM";S', '70 CLOSE:SYSTEM', 'RUN']
            for line in lines: Do("type", line.replace("\\", "\\\\") + "\\n")
            heard = Hear(b"READY\r")
            Check("GW-BASIC opens COM1, and sends", heard.endswith(b"READY\r"), heard)
            wire.sendall(b"Some words\r")
            heard = Hear(b"words\r")
            Check("and hears a line", b"GOT Some words" in heard, heard)
            data = bytes(65 + n * 7 % 26 for n in range(1000))                  # By interrupts, into its buffer of 256
            for n in range(0, 1000, 100): wire.sendall(data[n:n + 100]); time.sleep(0.2)
            heard = Hear(str(sum(data)).encode() + b" \r")
            Check("and a thousand bytes, all of them", str(sum(data)).encode() in heard, heard)
            wire.close()
        finally:
            emulator.Close()

TESTS = { "programs":Programs, "dos":Dos, "control":Control, "serial":Serial }

for name in sys.argv[1:] or TESTS:
    TESTS[name]()
print("{0} failed".format(failed))
sys.exit(1 if failed else 0)
