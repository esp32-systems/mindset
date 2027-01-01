#!/usr/bin/env python3
# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      machine.py
#       Purpose :   What belongs to the Mindset in control.py.
#       Date :      27th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       control.py is the same in every emulator. The settings, and what they do, are at its start.
#
# *******************************************************************************************
# *******************************************************************************************

import os,time,dosdisk
from control import *

NAME = "the Mindset"
GREETING = "MINDSETCONTROL"
ROMS = "mindset"
HAS = "sound regs type menu"
FRAME_RATE = 60
REGISTERS = "AX BX CX DX SI DI BP SP CS DS ES SS IP FLAGS".split()
FLAGS = ("FLAGS","----ODITSZ-A-P-C")
ADDRESS_DIGITS = 5
DRIVES = { "0":"0","1":"1" }
START_DIRECTORY = "/software/mindset"
TYPING = None

ALIASES.update({ "mount":"disk","disks":"disk","umount":"eject","unmount":"eject","carts":"cart" }) # Old words for them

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
        for drive in range(len(DRIVES)):                                             # in again, so it is read anew.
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
        for drive in range(len(DRIVES)):                                             # (In a drive : put in again, which first
            if self.Same(self.Disk(drive),image):                               # writes back what DOS has changed.)
                self.link.Command("MOUNT",drive,Name(image))
        return dosdisk.DosDisk(self.storage.ReadAll(image))

    def SaveDisk(self,image,disk):                                              # and back
        drives = [d for d in range(len(DRIVES)) if self.Same(self.Disk(d),image)]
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

RUN_DISK = "run.imd"                                                            # What dosrun makes

def InDrive(link,drive,name = None):
    if name is not None:
        if TakenOut(name): link.Command("UNMOUNT",drive)
        else: link.Command("MOUNT",drive,Name(name),timeout = 60)
    return Text(link.Command("DISK",drive))

@Command("hard","the hard disks, which are directories")
def Hard(link,storage,words,args):
    for n in range(int(link.Command("HARD"),16)):
        print("{0} : /hd{1}".format("CDEF"[n],n))

@Command("cart [slot] [name | -]","what is in the two slots, or change it (its RAM is saved)","media",(0,2))
def Cart(link,storage,words,args):
    if words and words[0] not in ("1","2"): words = [ "1" ] + words
    if len(words) > 1:
        if TakenOut(words[1]): link.Command("UNCART",int(words[0]) - 1)
        else: link.Command("CART",int(words[0]) - 1,Name(words[1]))
    for slot in [ int(words[0]) ] if words else (1,2):
        ShowIn(slot,Text(link.Command("INSLOT",slot - 1)))

@Command("mouse <across> <down> [buttons]","move the mouse, with buttons down (1 left, 2 right)","input",(2,3))
def Mouse(link,storage,words,args):
    held = int(words[2]) if len(words) > 2 else 0
    link.Command("MOUSE","{0:X}".format(int(words[0]) & 0xFFFF),"{0:X}".format(int(words[1]) & 0xFFFF),"{0:X}".format((held & 1) | ((held & 2) << 1)))

def TypeBytes(text):                                                            # (The emulator knows \\n and the others.)
    return text.encode("latin-1")

def WaitTyped(link,timeout = 60):
    end = time.time() + timeout
    while link.Command("STATUS").split()[3] == "1":
        if time.time() > end: raise ControlError("Typing took too long")
        time.sleep(0.05)

@Command("new <image>","make a new, empty DOS disk (360K)","files",words = (1,1))
def NewCommand(link,storage,words,args):
    c = Controller(link)
    if storage.Exists(words[0]):
        raise ControlError("{0} is there already".format(words[0]))
    c.SaveDisk(words[0],dosdisk.DosDisk.New(words[0].lower().endswith(".img")))

@Command("dir <disk> [dir]","list the files on a DOS disk : <disk> is an image on the storage, or 0 or 1 for the one in that drive","files",words = (1,2))
def DirCommand(link,storage,words,args):
    c = Controller(link)
    dosdisk.Show(c.LoadDisk(c.Image(words[0])),words[1] if len(words) > 1 else "")

@Command("dget <disk> <file> [local]","copy a file off a DOS disk","files",words = (2,3))
def DgetCommand(link,storage,words,args):
    c = Controller(link)
    local = words[2] if len(words) > 2 else os.path.basename(words[1].replace("\\","/"))
    data = c.LoadDisk(c.Image(words[0])).Get(words[1])
    open(local,"wb").write(data)
    print("{0} : {1} bytes".format(local,len(data)))

@Command("dall <disk> [dir]","copy all of a DOS disk into a directory of the storage (hd0, drive C, if not given). Then reset, for DOS to see it.","files",words = (1,2))
def DallCommand(link,storage,words,args):
    c = Controller(link)
    top = (words[1] if len(words) > 1 else "hd0" if link.serial is None else "software/mindset/hd0").rstrip("/")
    for name,data in c.LoadDisk(c.Image(words[0])).All():
        storage.MakePath(top + "/" + name)
        if data is not None:
            storage.WriteAll(top + "/" + name,data)
            print(top + "/" + name)
        elif not storage.Exists(top + "/" + name):
            storage.MakeDirectory(top + "/" + name)

@Command("dput <disk> <local> [file]","copy a file on to a DOS disk (replacing any)","files",words = (2,3))
def DputCommand(link,storage,words,args):
    c = Controller(link)
    data = open(words[1],"rb").read()
    image = c.Image(words[0])
    disk = c.LoadDisk(image)
    disk.Put(words[2] if len(words) > 2 else os.path.basename(words[1]),data)
    c.SaveDisk(image,disk)

@Command("drm <disk> <file>","delete a file from a DOS disk","files",words = (2,2))
def DrmCommand(link,storage,words,args):
    c = Controller(link)
    image = c.Image(words[0])
    disk = c.LoadDisk(image)
    disk.Delete(words[1])
    c.SaveDisk(image,disk)

@Command("dosrun <program> [files ...]","run a .COM, .EXE or .BAT from this computer : DOS must be waiting at its prompt. It goes on a new disk (run.imd), with any other files it needs, in drive 1, and B:<program> is typed",words = (1,MANY))
def DosrunCommand(link,storage,words,args):
    c = Controller(link)
    name,extension = os.path.splitext(os.path.basename(words[0]))
    if extension.lower() not in (".com",".exe",".bat"):
        raise ControlError("DOS runs .COM, .EXE and .BAT files")
    disk = dosdisk.DosDisk.New()
    for file in words:
        disk.Put(os.path.basename(file),open(file,"rb").read())
    link.Command("UNMOUNT",1)                                             # (What was in it is written back.)
    image = RUN_DISK if link.serial is None else "software/mindset/" + RUN_DISK    # (With the board's other disks.)
    c.SaveDisk(image,disk)
    link.Command("MOUNT",1,Name(image))
    c.Type("b:{0}\\n".format(name.lower()))

@Command("time [set]","show the emulator's clock, or set it (and the Mindset's) from this computer's",words = (0,1))
def TimeCommand(link,storage,words,args):
    if words and words[0].lower() != "set":
        raise ControlError("usage : time [set]")
    reply = link.Command(*(["TIME","{0:X}".format(int(time.time()))] if words else ["TIME"])).split()
    print("{0}-{1}-{2} {3}:{4}:{5}".format(*reply) if len(reply) == 6 else "The time isn't known")
