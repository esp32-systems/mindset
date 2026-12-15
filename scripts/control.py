#!/usr/bin/env python3
# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      control.py
#       Purpose :   Control the Mindset emulator (on the board, or the runtime) from the PC.
#       Date :      15th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk)
#
# *******************************************************************************************
# *******************************************************************************************
#
#       From the c65-emulator's control.py, for the Mindset.
#
#       It talks to the control part (library/control) over the board's USB-C port, or the
#       runtime's TCP port (build/mindset -control). The board's log is off while it does.
#
#       Files on the storage (the SD card ; the -storage directory in the runtime) can be
#       listed, copied, renamed and deleted. Disk images can be put in a drive and taken
#       out, and files copied on and off them (dosdisk.py). A program can be put on a disk
#       and run. Text can be typed, the display saved, and the 80186's registers and memory
#       read and changed.
#
#       Run with no arguments, or -h, for the commands. Needs pyserial for the board.
#
# *******************************************************************************************
# *******************************************************************************************

import argparse,os,socket,sys,time
import dosdisk

DEFAULT_PORT = "COM3" if os.name == "nt" else "/dev/ttyACM0"
RUNTIME_PORT = "tcp:localhost:6565"
CHUNK = 4096                                                                    # Bytes a command carries
DRIVES = 2
RUN_DISK = "run.imd"                                                            # The disk "run" makes, for drive 1 (B:)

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

    #
    #       A line of the reply (the log's lines may come before it).
    #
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
#                                       The Mindset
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
        while self.link.Command("STATUS").split()[1] == "1":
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

def Main():
    parser = argparse.ArgumentParser(description = "Control the Mindset emulator, on the board or in the runtime.",
        formatter_class = argparse.RawDescriptionHelpFormatter,
        epilog = """commands:
  ls [dir]                      list the storage (SD card)
  get <file> [local]            copy a file from the storage
  put <local> [file]            copy a file to the storage (making its directories)
  rm <file>                     delete a file, or an empty directory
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
  run <program> [files ...]     run a .COM, .EXE or .BAT from this computer : DOS must be
                                waiting at its prompt. It goes on a new disk (run.imd), with
                                any other files it needs, in drive 1, and B:<program> is typed

  cart <slot> <file>            put a cartridge in slot 1 or 2 : a .rom, or a .ram (which is
                                made, new, if it isn't there). Then reset, to start it.
  uncart <slot>                 take it out (its RAM is saved)
  carts                         show what is in each slot

  type <text>                   type text : \\n is RETURN, \\c ALT-SYS CONFIG, \\r ALT-RESET,
                                \\p a second's pause
  shot [local]                  the display, as a PPM file (default shot.ppm)
  regs                          show the 80186's registers
  peek <address> [count]        show memory (20 bit addresses), as the 80186 sees it
  poke <address> <byte> ...     change memory (RAM only)
  reset                         reset the Mindset (the disks stay in)
  pause / resume                stop and start the Mindset
  mouse <dx> <dy> [l][r]        move the mouse (decimal, right and down), and hold its left
                                and right buttons down (until the next mouse command)
  time [set]                    show the emulator's clock, or set it (and the Mindset's) from
                                this computer's

numbers are hex ($ or 0x may go before them, # for decimal).""")
    parser.add_argument("--port",help = "the board's port (default {0}), or tcp:host:port".format(DEFAULT_PORT))
    parser.add_argument("-r","--runtime",action = "store_true",help = "the runtime, at " + RUNTIME_PORT)
    parser.add_argument("-v","--verbose",action = "store_true",help = "show the commands sent")
    parser.add_argument("command",nargs = argparse.REMAINDER)
    args = parser.parse_args()
    if not args.command:
        parser.print_help()
        return 0
    port = args.port or (RUNTIME_PORT if args.runtime else DEFAULT_PORT)
    try:
        link = Link(port,args.verbose)
        try:
            Run(Controller(link),args.command)
        finally:
            link.Close()
    except (ControlError,dosdisk.DiskError,OSError) as e:
        print(e,file = sys.stderr)
        return 1
    return 0

def Need(words,low,high,usage):
    if not low <= len(words) <= high:
        raise ControlError("usage : " + usage)

def Run(c,words):
    command,words = words[0].lower(),words[1:]
    storage = c.storage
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
        Need(words,1,2,"put <local> [file]")
        data = open(words[0],"rb").read()
        name = words[1] if len(words) > 1 else os.path.basename(words[0])
        for drive in range(DRIVES):                                             # (Not written back over it.)
            if c.Same(c.Disk(drive),name):
                c.link.Command("UNMOUNT",drive)
        storage.MakePath(name)
        storage.WriteAll(name,data,Progress(name,len(data)))
        print("{0} : {1} bytes".format(name,len(data)))
    elif command == "rm":
        Need(words,1,1,"rm <file>")
        for drive in range(DRIVES):
            if c.Same(c.Disk(drive),words[0]):
                c.link.Command("UNMOUNT",drive)
        storage.Delete(words[0])
    elif command == "mv":
        Need(words,2,2,"mv <old> <new>")
        storage.Rename(words[0],words[1])
    elif command == "mkdir":
        Need(words,1,1,"mkdir <dir>")
        storage.MakeDirectory(words[0])
    elif command == "mount":
        Need(words,1,2,"mount [drive] <image>")
        drive = int(words[0]) if len(words) == 2 else 0
        c.link.Command("MOUNT",drive,Name(words[-1]))
    elif command in ("umount","unmount"):
        Need(words,0,1,"umount [drive]")
        c.link.Command("UNMOUNT",int(words[0]) if words else 0)
    elif command == "disks":
        for drive in range(DRIVES):
            print("Drive {0} : {1}".format(drive,c.Disk(drive) or "(empty)"))
        for n in range(int(c.link.Command("HARD"),16)):
            print("Hard disk {0} : /hd{1}".format("CDEF"[n],n))
    elif command in ("cart","uncart"):
        Need(words,*((2,2,"cart <slot> <file>") if command == "cart" else (1,1,"uncart <slot>")))
        if words[0] not in ("1","2"):
            raise ControlError("The slots are 1 and 2")
        c.link.Command(command.upper(),int(words[0]) - 1,*[Name(w) for w in words[1:]])
    elif command == "carts":
        for slot in range(2):
            name = bytes.fromhex(c.link.Command("INSLOT",slot)).decode("latin-1")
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
    elif command == "run":
        Need(words,1,999,"run <program> [files ...]")
        name,extension = os.path.splitext(os.path.basename(words[0]))
        if extension.lower() not in (".com",".exe",".bat"):
            raise ControlError("DOS runs .COM, .EXE and .BAT files")
        disk = dosdisk.DosDisk.New()
        for file in words:
            disk.Put(os.path.basename(file),open(file,"rb").read())
        c.link.Command("UNMOUNT",1)                                             # (What was in it is written back.)
        image = RUN_DISK if c.link.serial is None else "mindset/" + RUN_DISK    # (With the board's other disks.)
        c.SaveDisk(image,disk)
        c.link.Command("MOUNT",1,Name(image))
        c.Type("b:{0}\\n".format(name.lower()))
    elif command == "type":
        Need(words,1,999,"type <text>")
        c.Type(" ".join(words))
    elif command == "shot":
        Need(words,0,1,"shot [local]")
        local = words[0] if words else "shot.ppm"
        c.link.Command("SHOT",Name("shot.ppm"),timeout = 30)
        data = storage.ReadAll("shot.ppm",Progress(local,1280 * 720 * 3))
        storage.Delete("shot.ppm")
        open(local,"wb").write(data)
        print("{0} : {1} bytes".format(local,len(data)))
    elif command == "regs":
        Need(words,0,0,"regs")
        names = ["AX","BX","CX","DX","SI","DI","BP","SP","CS","DS","ES","SS","IP","FLAGS"]
        values = c.link.Command("REGS").split()
        print("  ".join("{0}={1}".format(n,v) for n,v in zip(names,values)))
    elif command == "peek":
        Need(words,1,2,"peek <address> [count]")
        address = Number(words[0])
        count = Number(words[1]) if len(words) > 1 else 0x40
        data = b""
        while len(data) < count:
            n = min(CHUNK,count - len(data))
            data += bytes.fromhex(c.link.Command("MEMREAD","{0:X}".format(address + len(data)),"{0:X}".format(n)))
        for i in range(0,len(data),16):
            row = data[i:i+16]
            text = "".join(chr(b) if 0x20 <= b < 0x7F else "." for b in row)
            print("{0:05X}  {1:<48} {2}".format(address + i," ".join("{0:02X}".format(b) for b in row),text))
    elif command == "poke":
        Need(words,2,999,"poke <address> <byte> ...")
        data = bytes(Number(w) & 0xFF for w in words[1:])
        c.link.Command("MEMWRITE","{0:X}".format(Number(words[0])),Hex(data))
    elif command == "reset":
        c.link.Command("RESET")
    elif command == "mouse":
        Need(words,2,3,"mouse <dx> <dy> [l][r]")
        held = words[2].lower() if len(words) > 2 else ""
        try:
            dx,dy = int(words[0]),int(words[1])
        except ValueError:
            raise ControlError("The distances are numbers")
        c.link.Command("MOUSE","{0:X}".format(dx & 0xFFFF),"{0:X}".format(dy & 0xFFFF),
                       "{0:X}".format((1 if "l" in held else 0) | (4 if "r" in held else 0)))
    elif command == "time":
        Need(words,0,1,"time [set]")
        if words and words[0].lower() != "set":
            raise ControlError("usage : time [set]")
        reply = c.link.Command(*(["TIME","{0:X}".format(int(time.time()))] if words else ["TIME"])).split()
        print("{0}-{1}-{2} {3}:{4}:{5}".format(*reply) if len(reply) == 6 else "The time isn't known")
    elif command == "pause":
        c.link.Command("PAUSE")
    elif command == "resume":
        c.link.Command("RESUME")
    else:
        raise ControlError("Unknown command {0} (-h for the commands)".format(command))

if __name__ == "__main__":
    sys.exit(Main())
