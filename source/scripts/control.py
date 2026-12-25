#!/usr/bin/env python3
# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      control.py
#       Purpose :   Control the Mindset emulator (on the board, or the runtime) from the PC.
#       Date :      25th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       It talks to the control part (components/control) over the board's USB-C port, or the
#       runtime's TCP port (make run ARGS=-control). The board's log is off while it does.
#
#       Files on the storage (SD card) can be listed, copied, renamed and deleted. Disk images and cartridges can
#       be put in, and the files on a DOS disk listed, copied on and off, and run (dosdisk.py). Text can be typed,
#       the mouse moved, the clock set, the machine reset, paused, and run for some frames, its registers and
#       memory read, and the display saved.
#
#       Run with no arguments, or -h, for the commands. Needs pyserial for the board.
#
# *******************************************************************************************
# *******************************************************************************************

import argparse,os,socket,struct,sys,time,zlib
import dosdisk

DEFAULT_PORT = "COM3" if os.name == "nt" else "/dev/ttyACM0"
RUNTIME_PORT = "tcp:localhost:6565"
CHUNK = 4096                                                                    # Bytes a command carries

DRIVES = 2
TYPING = 200                                                                    # Characters sent at once

class ControlError(Exception):
    pass

# *******************************************************************************************
#
#                               The link to the board or runtime
#
# *******************************************************************************************

class Link:
    def __init__(self,port,verbose = False):
        self.verbose = verbose
        self.buffer = b""
        if port.startswith("tcp:"):
            host,number = port[4:].rsplit(":",1)
            try:
                self.socket = socket.create_connection((host,int(number)),timeout = 5)
            except OSError as e:
                raise ControlError("Can't connect to {0} : is the runtime running with -control ? ({1})".format(port,e))
            self.socket.setsockopt(socket.IPPROTO_TCP,socket.TCP_NODELAY,1)
            self.serial = None
        else:
            try:
                import serial
            except ImportError:
                raise ControlError("pyserial is needed for the board : pip install pyserial")
            try:
                self.serial = serial.Serial(port,115200,timeout = 0.1)
            except serial.SerialException as e:
                raise ControlError("Can't open {0} ({1})".format(port,e))
            self.socket = None
        self._Start()

    def _Send(self,data):
        if self.socket is not None:
            self.socket.sendall(data)
        else:
            self.serial.write(data)

    def _Receive(self):
        if self.socket is not None:
            self.socket.settimeout(0.1)
            try:
                data = self.socket.recv(65536)
                if data == b"":
                    raise ControlError("The connection was closed")
                return data
            except socket.timeout:
                return b""
        return self.serial.read(max(1,self.serial.in_waiting))

    def _ReadLine(self,timeout):
        end = time.time() + timeout
        while b"\n" not in self.buffer:
            if time.time() > end:
                raise ControlError("No reply")
            self.buffer += self._Receive()
        line,self.buffer = self.buffer.split(b"\n",1)
        return line.decode("latin-1").strip()

    #
    #       Start : HELLO, until it is answered, skipping any log text before it.
    #
    def _Start(self):
        for attempt in range(5):
            self._Send(b"\nHELLO\n")
            end = time.time() + 2
            while time.time() < end:
                try:
                    line = self._ReadLine(end - time.time())
                except ControlError:
                    break
                if line.startswith("OK MINDSETCONTROL"):
                    time.sleep(0.05)                                            # Anything after it : discard.
                    self.buffer = b""
                    self._Receive()
                    return
        raise ControlError("The Mindset does not answer : is the emulator running ?")

    #
    #       Send a command, return the reply after OK (or raise its error).
    #
    def Command(self,*words,timeout = 10):
        text = " ".join(str(w) for w in words)
        if self.verbose:
            print(">",text[:100],file = sys.stderr)
        self._Send(text.encode("latin-1") + b"\n")
        reply = self._ReadLine(timeout)
        if self.verbose:
            print("<",reply[:100],file = sys.stderr)
        if reply.startswith("ERR"):
            raise ControlError("{0} : {1}".format(words[0],reply[4:]))
        if not reply.startswith("OK"):
            raise ControlError("{0} : strange reply {1}".format(words[0],reply[:40]))
        return reply[3:]

    def Close(self):
        try:
            self.Command("BYE",timeout = 2)
        except Exception:
            pass
        if self.socket is not None:
            self.socket.close()
        else:
            self.serial.close()

def Hex(data):
    return data.hex().upper() if len(data) > 0 else ""

def Name(name):
    return Hex(name.encode("latin-1"))

# *******************************************************************************************
#
#                                   Files on the storage
#
# *******************************************************************************************

class Storage:
    def __init__(self,link):
        self.link = link

    def List(self,directory = "/"):
        reply = self.link.Command("DIR",Name(directory) or "2F")
        entries = []
        for item in reply.split(",") if reply != "" else []:
            kind,size,name = item.split(":",2)
            name = bytes.fromhex(name).decode("latin-1")
            if name not in (".",".."):
                entries.append((name,kind == "D",int(size,16)))
        return sorted(entries,key = lambda e: (not e[1],e[0].lower()))

    def Read(self,name,offset,count):
        return bytes.fromhex(self.link.Command("READ",Name(name),"{0:X}".format(offset),"{0:X}".format(count)))

    def ReadAll(self,name,progress = None):
        data = b""
        while True:
            part = self.Read(name,len(data),CHUNK)
            data += part
            if progress:
                progress(len(data))
            if len(part) < CHUNK:
                return data

    def Write(self,name,offset,data):
        self.link.Command("WRITE",Name(name),"{0:X}".format(offset),Hex(data))

    def WriteAll(self,name,data,progress = None):
        self.link.Command("CREATE",Name(name))
        for offset in range(0,len(data),CHUNK):
            self.Write(name,offset,data[offset:offset+CHUNK])
            if progress:
                progress(offset + len(data[offset:offset+CHUNK]))

    def Delete(self,name):
        self.link.Command("DELETE",Name(name))

    def Rename(self,old,new):
        self.link.Command("RENAME",Name(old),Name(new))

    def MakeDirectory(self,name):
        self.link.Command("MKDIR",Name(name))

    def Exists(self,name):
        directory,_,leaf = name.rstrip("/").rpartition("/")
        return any(e[0] == leaf for e in self.List(directory or "/"))

    #
    #       Make each directory on the way to a file (a/b/c.imd : a, then a/b).
    #
    def MakePath(self,name):
        parts = name.strip("/").split("/")[:-1]
        for i in range(len(parts)):
            path = "/".join(parts[:i+1])
            if not self.Exists(path):
                self.MakeDirectory(path)

# *******************************************************************************************
#
#                                           Commands
#
# *******************************************************************************************

def Progress(name,total):
    if total < CHUNK * 4 or not sys.stderr.isatty():
        return None
    def show(done):
        print("\r{0} : {1}%".format(name,done * 100 // max(1,total)),end = "",file = sys.stderr)
        if done >= total:
            print(file = sys.stderr)
    return show

class Controller:
    def __init__(self,link):
        self.link = link
        self.storage = Storage(link)

    def Disk(self,drive):                                                       # The image in a drive, or None
        reply = self.link.Command("DISK",drive)
        return bytes.fromhex(reply).decode("latin-1") if reply != "" else None

    def Same(self,a,b):
        return a is not None and a.strip("/").lower() == b.strip("/").lower()

    def Changed(self,image):                                                    # A disk image rewritten : put it
        for drive in range(DRIVES):                                             # in again, so it is read anew.
            if self.Same(self.Disk(drive),image):
                self.link.Command("MOUNT",drive,Name(image))

    def Image(self,name):                                                       # 0 or 1 : the disk in that drive
        if name not in ("0","1"):
            return name
        image = self.Disk(int(name))
        if image is None:
            raise ControlError("No disk in drive {0}".format(name))
        return image

    def LoadDisk(self,image):                                                   # A DOS disk image, from the storage
        for drive in range(DRIVES):                                             # (In a drive : put in again, which first
            if self.Same(self.Disk(drive),image):                               # writes back what DOS has changed.)
                self.link.Command("MOUNT",drive,Name(image))
        return dosdisk.DosDisk(self.storage.ReadAll(image))

    def SaveDisk(self,image,disk):                                              # and back
        drives = [d for d in range(DRIVES) if self.Same(self.Disk(d),image)]
        for drive in drives:                                                    # (Taken out meanwhile.)
            self.link.Command("UNMOUNT",drive)
        self.storage.MakePath(image)
        data = disk.Bytes()
        self.storage.WriteAll(image,data,Progress(image,len(data)))
        for drive in drives:
            self.link.Command("MOUNT",drive,Name(image))

    def Type(self,text,timeout = 60):
        data = text.encode("latin-1")
        for start in range(0,len(data),200):
            self.link.Command("TYPE",Hex(data[start:start+200]))
            self.WaitTyping(timeout)

    def WaitTyping(self,timeout = 60):
        end = time.time() + timeout
        while self.link.Command("STATUS").split()[3] == "1":
            if time.time() > end:
                raise ControlError("Typing took too long")
            time.sleep(0.05)

def Number(text):
    text = text.strip().lower()
    if text.startswith("$"):
        return int(text[1:],16)
    if text.startswith("0x"):
        return int(text[2:],16)
    if text.startswith("#"):
        return int(text[1:])
    return int(text,16)

def WaitFrames(link,timeout):                                                   # Until RUN's frames are done
    end = time.time() + timeout
    while int(link.Command("STATUS").split()[1],16) != 0:
        if time.time() > end:
            raise ControlError("The frames took too long")
        time.sleep(0.02)

#
#       Keys, by name, as their USB codes. SHIFT, CTRL, ALT and WIN are bits of a byte.
#
KEYS = { "return":0x28,"enter":0x28,"esc":0x29,"backspace":0x2A,"tab":0x2B,"space":0x2C,"-":0x2D,"=":0x2E,
         "[":0x2F,"]":0x30,"\\":0x31,";":0x33,"'":0x34,"`":0x35,",":0x36,".":0x37,"/":0x38,"caps":0x39,
         "print":0x46,"scroll":0x47,"pause":0x48,"insert":0x49,"home":0x4A,"pageup":0x4B,"delete":0x4C,
         "end":0x4D,"pagedown":0x4E,"right":0x4F,"left":0x50,"down":0x51,"up":0x52,"0":0x27 }
KEYS.update({ chr(97 + i):4 + i for i in range(26) })
KEYS.update({ chr(49 + i):0x1E + i for i in range(9) })
KEYS.update({ "f{0}".format(i + 1):0x3A + i for i in range(12) })
MODIFIERS = { "ctrl":0x01,"shift":0x02,"alt":0x04,"win":0x08,"rctrl":0x10,"rshift":0x20,"altgr":0x40 }

def PressKeys(link,text,seconds):                                               # Joined with +
    modifiers,codes = 0,[]
    for name in text.lower().split("+"):
        if name in MODIFIERS:
            modifiers |= MODIFIERS[name]
        elif name in KEYS:
            codes.append(KEYS[name])
        else:
            raise ControlError("No key {0} : {1}".format(name," ".join(list(MODIFIERS) + list(KEYS))))
    link.Command("KEYS","{0:X}".format(modifiers),*([Hex(bytes(codes))] if codes else []))
    time.sleep(seconds)
    link.Command("KEYS","0")

#
#       The display, as rows of red, green and blue bytes, and saved as a PNG.
#
def Picture(link):
    rows = []
    for y in range(720):
        reply = link.Command("LINE","{0:X}".format(y))
        if reply == "=":
            rows.append(rows[-1])
        else:
            rows.append(b"".join(bytes.fromhex(reply[i+3:i+9]) * int(reply[i:i+3],16) for i in range(0,len(reply),9)))
    return rows

def SavePNG(name,rows):
    def Chunk(kind,data):
        return struct.pack(">I",len(data)) + kind + data + struct.pack(">I",zlib.crc32(kind + data))
    with open(name,"wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + Chunk(b"IHDR",struct.pack(">IIBBBBB",len(rows[0]) // 3,len(rows),8,2,0,0,0)))
        f.write(Chunk(b"IDAT",zlib.compress(b"".join(b"\0" + r for r in rows))) + Chunk(b"IEND",b""))


def Stats(link):                                                                # us, the 80186's cycles, us busy, frames, memory
    return [int(v,16) for v in link.Command("STATS").split()]

def Tasks(link):                                                                # name : (core, us since the last time)
    reply = link.Command("TASKS")
    tasks = {}
    for item in reply.split(",") if reply != "" else []:
        name,core,us = item.split(":")
        tasks[name] = (int(core),int(us,16))
    return tasks

def Measure(link,seconds,speed,cores):
    old = int(link.Command("SPEED"),16)
    paused = link.Command("STATUS").split()[0] == "1"
    link.Command("RESUME")
    link.Command("SPEED","{0:X}".format(speed))
    try:
        time.sleep(1)                                                           # (Settle.)
        a = Stats(link);Tasks(link)
        time.sleep(seconds)
        b = Stats(link);tasks = Tasks(link)
    finally:
        link.Command("SPEED","{0:X}".format(old))
        if paused:
            link.Command("PAUSE")
    us,cycles,busy,frames = [b[i] - a[i] for i in range(4)]
    print("{0} for {1:.1f} seconds".format("Flat out" if speed == 0 else "{0} times real speed".format(speed),us / 1e6))
    print("  Frames          : {0:.1f} a second".format(frames * 1e6 / us))
    print("  80186           : {0:.2f}MHz (a real one : 6)".format(cycles / us))
    print("  The machine     : {0:.1f}% of core 0, and of the rest, control, USB and waiting".format(busy * 100 / us))
    print("  Memory free     : {0}K on the chip".format(b[4] // 1024))
    if not cores:
        return
    if not tasks:
        print("(The PC has no tasks.)")
    for core in (0,1,-1):
        for n in sorted((n for n in tasks if tasks[n][0] == core and tasks[n][1] * 1000 > us),key = lambda n: -tasks[n][1]):
            if n != "main":
                print("  {0:<15} : {1:<14} {2:5.1f}%".format("Core {0}".format(core) if core >= 0 else "Either core",
                      "idle" if n.startswith("IDLE") else n,tasks[n][1] * 100 / us))

def Main():
    parser = argparse.ArgumentParser(description = "Control the Mindset emulator, on the board or in the runtime.",
        formatter_class = argparse.RawDescriptionHelpFormatter,
        epilog = """commands:
  ls [dir]                      list the storage (SD card)
  get <file> [local]            copy a file from the storage
  put <local> [file]            copy a file to the storage (a name ending / : into
                                that directory, so put *.bin carts/ copies them all)
  rm <file> ...                 delete files, or empty directories
  mv <old> <new>                rename a file
  mkdir <dir>                   make a directory

  mount [drive] <image>         put a disk image (.imd, or a plain .img) in drive 0 or 1
                                (default 0)
  umount [drive]                take the disk out (written back first if it has changed)
  disks                         show what is in each drive, and the hard disks

  new <image>                   make a new, empty DOS disk (360K)
  dir <disk> [dir]              list the files on a DOS disk : <disk> is an image on the
                                storage, or 0 or 1 for the one in that drive
  dget <disk> <file> [local]    copy a file off a DOS disk
  dall <disk> [dir]             copy all of a DOS disk into a directory of the storage (hd0,
                                drive C, if not given). Then reset, for DOS to see it.
  dput <disk> <local> [file]    copy a file on to a DOS disk (replacing any)
  drm <disk> <file>             delete a file from a DOS disk
  dosrun <program> [files ...]  run a .COM, .EXE or .BAT from this computer : DOS must be
                                waiting at its prompt. It goes on a new disk (run.imd), with
                                any other files it needs, in drive 1, and B:<program> is typed

  cart <slot> <file>            put a cartridge in slot 1 or 2 : a .rom, or a .ram (which is
                                made, new, if it isn't there). Then reset, to start it.
  uncart <slot>                 take it out (its RAM is saved)
  carts                         show what is in each slot

  roms [local dir]              put the ROMs in /roms/mindset (from build/roms/mindset)
  type <text>                   type text : \\n is RETURN, \\c ALT-SYS CONFIG, \\r ALT-RESET, \\p a second's pause
  mouse <dx> <dy> [l][r]        move the mouse (decimal, right and down), and hold its left and right buttons down
                                (until the next mouse command)
  time [set]                    show the emulator's clock, or set it (and the Mindset's) from this computer's
  reset                         reset it (the disks stay in)
  pause / resume                stop and start it
  run <frames>                  run that many frames (60 a second), then pause
  status                        paused or not, and the frame count
  regs [reg=value ...]          show the 80186's registers, or change them
  peek <address> [count]        show memory (20 bit addresses), as the 80186 sees it
  poke <address> <byte> ...     change memory (RAM only)
  key <keys> ...                press keys, one after another. Those joined with + go
                                together (ctrl+f12) ; print is the menu's, scroll the debugger's
  menu                          what the menu shows, if it is open
  shot [local]                  save the display, as a PNG file (default shot.png), or a .ppm
  speed [n]                     show or set the speed : 1-16 times, 0 flat out
  bench [seconds]               run flat out for a time (default 10) : its speed
  cores [seconds] [speed]       what each core is doing
                                (default 10 seconds, real speed)

numbers are hex ($ or 0x may go before them, # for decimal).""")
    parser.add_argument("--port",help = "the board's port (default {0}), or tcp:host:port".format(DEFAULT_PORT))
    parser.add_argument("-r","--runtime",action = "store_true",help = "the runtime, at " + RUNTIME_PORT)
    parser.add_argument("-t","--timeout",type = float,default = 60,help = "seconds to wait for run's frames")
    parser.add_argument("-v","--verbose",action = "store_true",help = "show the commands sent")
    parser.add_argument("command",nargs = argparse.REMAINDER)
    args = parser.parse_args()
    if not args.command:
        parser.print_help()
        return 0
    port = args.port or (RUNTIME_PORT if args.runtime else DEFAULT_PORT)
    link = Link(port,args.verbose)
    try:
        controller = Controller(link)
        Run(link,controller,controller.storage,args.command,args)
    finally:
        link.Close()
    return 0

def Need(words,low,high,usage):
    if not low <= len(words) <= high:
        raise ControlError("usage : " + usage)

def Run(link,c,storage,words,args):
    command,words = words[0].lower(),words[1:]
    if command == "ls":
        Need(words,0,1,"ls [dir]")
        for name,isDirectory,size in storage.List(words[0] if words else "/"):
            print("{0:>10}  {1}".format("<DIR>" if isDirectory else size,name + ("/" if isDirectory else "")))
    elif command == "get":
        Need(words,1,2,"get <file> [local]")
        local = words[1] if len(words) > 1 else os.path.basename(words[0])
        data = storage.ReadAll(words[0])
        open(local,"wb").write(data)
        print("{0} : {1} bytes".format(local,len(data)))
    elif command == "put":
        Need(words,1,999,"put <local> ... [file or dir/]")
        target = words[-1] if len(words) > 1 else ""
        files = words[:-1] if len(words) > 1 else words
        if len(files) > 1 and not target.endswith("/"):
            raise ControlError("usage : put <local> ... <dir/> (several files go into a directory)")
        for local in files:
            data = open(local,"rb").read()
            name = target + os.path.basename(local) if target == "" or target.endswith("/") else target
            storage.WriteAll(name,data,Progress(name,len(data)))
            print("{0} : {1} bytes".format(name,len(data)))
    elif command == "rm":
        Need(words,1,999,"rm <file> ...")
        for name in words:
            storage.Delete(name)
    elif command == "mv":
        Need(words,2,2,"mv <old> <new>")
        storage.Rename(words[0],words[1])
    elif command == "mkdir":
        Need(words,1,1,"mkdir <dir>")
        storage.MakeDirectory(words[0])
    elif command == "mount":
        Need(words,1,2,"mount [drive] <image>")
        drive = int(words[0]) if len(words) == 2 else 0
        link.Command("MOUNT",drive,Name(words[-1]))
    elif command in ("umount","unmount"):
        Need(words,0,1,"umount [drive]")
        link.Command("UNMOUNT",int(words[0]) if words else 0)
    elif command == "disks":
        for drive in range(DRIVES):
            print("Drive {0} : {1}".format(drive,c.Disk(drive) or "(empty)"))
        for n in range(int(link.Command("HARD"),16)):
            print("Hard disk {0} : /hd{1}".format("CDEF"[n],n))
    elif command in ("cart","uncart"):
        Need(words,*((2,2,"cart <slot> <file>") if command == "cart" else (1,1,"uncart <slot>")))
        if words[0] not in ("1","2"):
            raise ControlError("The slots are 1 and 2")
        link.Command(command.upper(),int(words[0]) - 1,*[Name(w) for w in words[1:]])
    elif command == "carts":
        for slot in range(2):
            name = bytes.fromhex(link.Command("INSLOT",slot)).decode("latin-1")
            print("Slot {0} : {1}".format(slot + 1,name or "(empty)"))
    elif command == "new":
        Need(words,1,1,"new <image>")
        if storage.Exists(words[0]):
            raise ControlError("{0} is there already".format(words[0]))
        c.SaveDisk(words[0],dosdisk.DosDisk.New(words[0].lower().endswith(".img")))
    elif command == "dir":
        Need(words,1,2,"dir <disk> [dir]")
        dosdisk.Show(c.LoadDisk(c.Image(words[0])),words[1] if len(words) > 1 else "")
    elif command == "dget":
        Need(words,2,3,"dget <disk> <file> [local]")
        local = words[2] if len(words) > 2 else os.path.basename(words[1].replace("\\","/"))
        data = c.LoadDisk(c.Image(words[0])).Get(words[1])
        open(local,"wb").write(data)
        print("{0} : {1} bytes".format(local,len(data)))
    elif command == "dall":
        Need(words,1,2,"dall <disk> [dir]")
        top = (words[1] if len(words) > 1 else "hd0").rstrip("/")
        for name,data in c.LoadDisk(c.Image(words[0])).All():
            storage.MakePath(top + "/" + name)
            if data is not None:
                storage.WriteAll(top + "/" + name,data)
                print(top + "/" + name)
            elif not storage.Exists(top + "/" + name):
                storage.MakeDirectory(top + "/" + name)
    elif command == "dput":
        Need(words,2,3,"dput <disk> <local> [file]")
        data = open(words[1],"rb").read()
        image = c.Image(words[0])
        disk = c.LoadDisk(image)
        disk.Put(words[2] if len(words) > 2 else os.path.basename(words[1]),data)
        c.SaveDisk(image,disk)
    elif command == "drm":
        Need(words,2,2,"drm <disk> <file>")
        image = c.Image(words[0])
        disk = c.LoadDisk(image)
        disk.Delete(words[1])
        c.SaveDisk(image,disk)
    elif command == "dosrun":
        Need(words,1,999,"dosrun <program> [files ...]")
        name,extension = os.path.splitext(os.path.basename(words[0]))
        if extension.lower() not in (".com",".exe",".bat"):
            raise ControlError("DOS runs .COM, .EXE and .BAT files")
        disk = dosdisk.DosDisk.New()
        for file in words:
            disk.Put(os.path.basename(file),open(file,"rb").read())
        link.Command("UNMOUNT",1)                                             # (What was in it is written back.)
        image = RUN_DISK if link.serial is None else "mindset/" + RUN_DISK    # (With the board's other disks.)
        c.SaveDisk(image,disk)
        link.Command("MOUNT",1,Name(image))
        c.Type("b:{0}\\n".format(name.lower()))
    elif command == "mouse":
        Need(words,2,3,"mouse <dx> <dy> [l][r]")
        held = words[2].lower() if len(words) > 2 else ""
        try:
            dx,dy = int(words[0]),int(words[1])
        except ValueError:
            raise ControlError("The distances are numbers")
        link.Command("MOUSE","{0:X}".format(dx & 0xFFFF),"{0:X}".format(dy & 0xFFFF),
                       "{0:X}".format((1 if "l" in held else 0) | (4 if "r" in held else 0)))
    elif command == "time":
        Need(words,0,1,"time [set]")
        if words and words[0].lower() != "set":
            raise ControlError("usage : time [set]")
        reply = link.Command(*(["TIME","{0:X}".format(int(time.time()))] if words else ["TIME"])).split()
        print("{0}-{1}-{2} {3}:{4}:{5}".format(*reply) if len(reply) == 6 else "The time isn't known")
    elif command == "roms":
        Need(words,0,1,"roms [local dir]")
        source = words[0] if words else os.path.join(os.path.dirname(os.path.abspath(__file__)),"../../build/roms/mindset")
        if not os.path.isdir(source) or not os.listdir(source): raise ControlError("There are none in {0} : see documents/roms.md".format(source))
        for name in ("/roms","/roms/mindset"):
            if (name.split("/")[-1],True) not in [ (n,d) for n,d,_ in storage.List(name.rsplit("/",1)[0] or "/") ]: storage.MakeDirectory(name)
        for name in sorted(os.listdir(source)):
            data = open(os.path.join(source,name),"rb").read()
            storage.WriteAll("/roms/mindset/" + name,data,Progress(name,len(data)))
            print("/roms/mindset/{0} : {1} bytes".format(name,len(data)))
    elif command == "type":
        Need(words,1,999,"type <text>")
        c.Type(" ".join(words),args.timeout)
    elif command == "reset":
        link.Command("RESET")
    elif command == "pause":
        link.Command("PAUSE")
    elif command == "resume":
        link.Command("RESUME")
    elif command == "run":
        Need(words,1,1,"run <frames>")
        link.Command("RUN","{0:X}".format(Number(words[0])))
        WaitFrames(link,args.timeout)
    elif command == "status":
        status = link.Command("STATUS").split()
        print("{0}, frame {1}{2}{3}".format("paused" if status[0] == "1" else "running",int(status[2],16),
              ", {0} to run".format(int(status[1],16)) if int(status[1],16) else "",", using a disk" if status[4] == "1" else ""))
    elif command == "regs":
        names = "AX BX CX DX SI DI BP SP CS DS ES SS IP FLAGS".split()
        for setting in words:
            if "=" not in setting:
                raise ControlError("usage : regs [reg=value ...]")
            reg,value = setting.split("=",1)
            link.Command("SETREG",reg.upper(),"{0:X}".format(Number(value)))
        values = link.Command("REGS").split()
        for i in range(0,14,8):
            print("  ".join("{0}={1}".format(n,v) for n,v in zip(names[i:i+8],values[i:i+8])))
    elif command == "peek":
        Need(words,1,2,"peek <address> [count]")
        address = Number(words[0])
        count = Number(words[1]) if len(words) > 1 else 0x40
        data = b""
        while len(data) < count:
            n = min(CHUNK,count - len(data))
            data += bytes.fromhex(link.Command("PEEK","{0:X}".format(address + len(data)),"{0:X}".format(n)))
        for i in range(0,len(data),16):
            row = data[i:i+16]
            text = "".join(chr(b) if 0x20 <= b < 0x7F else "." for b in row)
            print("{0:05X}  {1:<48} {2}".format((address + i) & 0xFFFFF," ".join("{0:02X}".format(b) for b in row),text))
    elif command == "poke":
        Need(words,2,999,"poke <address> <byte> ...")
        data = bytes(Number(w) & 0xFF for w in words[1:])
        link.Command("POKE","{0:X}".format(Number(words[0])),Hex(data))
    elif command == "speed":
        Need(words,0,1,"speed [n]")
        reply = link.Command("SPEED",*(["{0:X}".format(int(words[0]))] if words else []))
        n = int(reply,16)
        print("flat out" if n == 0 else "{0} times".format(n))
    elif command == "bench":
        Need(words,0,1,"bench [seconds]")
        Measure(link,float(words[0]) if words else 10,0,False)
    elif command == "cores":
        Need(words,0,2,"cores [seconds] [speed]")
        Measure(link,float(words[0]) if words else 10,int(words[1]) if len(words) > 1 else 1,True)
    elif command == "key":
        Need(words,1,999,"key <keys> ...")
        for keys in words:
            PressKeys(link,keys,0.08)
            time.sleep(0.04)
    elif command == "menu":
        Need(words,0,0,"menu")
        reply = link.Command("MENU").split()
        text = bytes.fromhex(reply[1]).decode("latin-1") if reply else ""
        for row in range(0,len(text),40):
            print((">" if row // 40 == int(reply[0],16) else " ") + text[row:row+40].rstrip())
        if not reply:
            print("It is shut")
    elif command == "shot":
        Need(words,0,1,"shot [local]")
        local = words[0] if words else "shot.png"
        rows = Picture(link)
        if local.lower().endswith(".ppm"):
            open(local,"wb").write(b"P6\n1280 720\n255\n" + b"".join(rows))
        else:
            SavePNG(local,rows)
        print(local)
    else:
        raise ControlError("Unknown command {0} (-h for the commands)".format(command))

if __name__ == "__main__":
    try:
        sys.exit(Main())
    except ControlError as e:
        print("Error :",e,file = sys.stderr)
        sys.exit(1)
    except (FileNotFoundError,PermissionError) as e:
        print("Error :",e,file = sys.stderr)
        sys.exit(1)
