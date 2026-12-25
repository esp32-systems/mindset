#!/usr/bin/env python3
# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      dosdisk.py
#       Purpose :   Files on and off DOS disk images (.imd, ImageDisk's, or plain .img), and
#                   new disks.
#       Date :      15th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       On its own, it works on image files on this computer :
#
#           dosdisk.py new <image>                  A new, empty 360K disk
#           dosdisk.py dir <image> [directory]      List it
#           dosdisk.py get <image> <file> [local]   Copy a file off it
#           dosdisk.py all <image> <directory>      Copy all of it into a directory (a hard disk's)
#           dosdisk.py put <image> <local> [file]   Copy a file on to it (replacing any)
#           dosdisk.py del <image> <file>           Delete a file
#
#       control.py uses it to do the same to disks on the emulator's storage.
#
#       The disks are MS-DOS 2's : 160K, 180K, 320K and 360K, 512 byte sectors. From the
#       start of the disk (in order of cylinder, then side, then sector) :
#
#           sector 0        The boot sector
#           then            The FAT (the file allocation table), twice : 12 bits a cluster,
#                           the next cluster of the file, FF8-FFF for the last, 0 if free
#           then            The main directory : 32 bytes a file
#           then            The clusters, from number 2 : 1 sector each, or 2
#
#       The kind of disk is the first byte of the FAT. (The boot sector says as well, but
#       not on every disk of the time.)
#
#       A disk with a protected track (Vyper's) keeps it : only the sectors DOS uses are
#       changed, and everything else in an .imd file is written back as it was.
#
# *******************************************************************************************
# *******************************************************************************************

import os,sys,time

SECTOR = 512                                                                    # Bytes
CYLINDERS = 40

class DiskError(Exception):
    pass

#
#       The kinds of disk, by the FAT's first byte : sides, sectors a track, sectors a FAT,
#       main directory entries, sectors a cluster.
#
KINDS = { 0xFE:(1,8,1,64,1), 0xFC:(1,9,2,64,1), 0xFF:(2,8,1,112,2), 0xFD:(2,9,2,112,2) }

# *******************************************************************************************
#
#                                   The image : its sectors
#
# *******************************************************************************************

class Image:
    #
    #       The tracks, in the file's order : [mode,cylinder,head,size code,sectors], a sector
    #       being [number,cylinder,head,record type,data]. The type is ImageDisk's : 0 not
    #       read, odd (1, 3 ...) data and even (2, 4 ...) one byte for all of it.
    #
    def __init__(self,data = None):
        self.tracks = []
        self.imageDisk = True
        self.header = "IMD 1.18: {0}\r\nMade by dosdisk.py\r\n".format(time.strftime("%d/%m/%Y %H:%M:%S")).encode()
        if data is not None:
            if data[:4] == b"IMD ":
                self._ReadImageDisk(data)
            else:
                self._ReadPlain(data)
        self._Index()

    def _Index(self):                                                           # Sectors by (cylinder,head,number)
        self.sectors = {}
        for mode,cylinder,head,code,sectors in self.tracks:
            for s in sectors:
                self.sectors.setdefault((cylinder,head,s[0]),s)

    def _ReadImageDisk(self,data):
        try:
            p = data.index(0x1A)                                                # The text ends with this.
            self.header = data[:p]
            p += 1
            while p < len(data):
                mode,cylinder,head,count,code = data[p:p+5]
                p += 5
                if code > 6:
                    raise DiskError("A track with sectors of different sizes isn't understood")
                numbers = data[p:p+count]
                p += count
                cylinders,heads = [cylinder] * count,[head & 1] * count
                if head & 0x80:                                                 # Each sector's ID has another cylinder,
                    cylinders = list(data[p:p+count])
                    p += count
                if head & 0x40:                                                 # or head, in it.
                    heads = list(data[p:p+count])
                    p += count
                sectors = []
                for i in range(count):
                    kind,size = data[p],128 << code
                    p += 1
                    if kind > 8:
                        raise DiskError("Not a good .imd file")
                    if kind == 0:
                        body = bytes(size)
                    elif kind & 1:
                        body = data[p:p+size]
                        p += size
                    else:
                        body = data[p:p+1] * size
                        p += 1
                    if len(body) != size:
                        raise DiskError("The .imd file is cut short")
                    sectors.append([numbers[i],cylinders[i],heads[i],kind,body])
                self.tracks.append([mode,cylinder,head & 1,code,sectors])
        except (IndexError,ValueError):
            raise DiskError("The .imd file is cut short")

    def _ReadPlain(self,data):
        shapes = { 160:(1,8), 180:(1,9), 320:(2,8), 360:(2,9) }
        if len(data) % 1024 != 0 or len(data) // 1024 not in shapes:
            raise DiskError("Not a disk image this knows (.imd, or a plain image of 160K, 180K, 320K or 360K)")
        self.imageDisk = False
        self._Make(*shapes[len(data) // 1024])
        for i,s in enumerate(s for t in self.tracks for s in t[4]):
            s[4] = data[i*SECTOR:(i+1)*SECTOR]

    def _Make(self,sides,count):                                                # Tracks of F6s, as a format leaves.
        for cylinder in range(CYLINDERS):
            for head in range(sides):
                self.tracks.append([5,cylinder,head,2,[[n + 1,cylinder,head,1,b"\xF6" * SECTOR] for n in range(count)]])

    def Bytes(self):                                                            # The file again
        if not self.imageDisk:
            return b"".join(s[4] for t in self.tracks for s in t[4])
        out = bytearray(self.header + b"\x1A")
        for mode,cylinder,head,code,sectors in self.tracks:
            flags = (0x80 if any(s[1] != cylinder for s in sectors) else 0) | (0x40 if any(s[2] != head for s in sectors) else 0)
            out += bytes([mode,cylinder,head | flags,len(sectors),code]) + bytes(s[0] for s in sectors)
            if flags & 0x80:
                out += bytes(s[1] for s in sectors)
            if flags & 0x40:
                out += bytes(s[2] for s in sectors)
            for number,c,h,kind,body in sectors:
                if kind == 0:
                    out.append(0)
                elif body == body[:1] * len(body):                              # All one byte : just that.
                    out += bytes([kind + (kind & 1),body[0]])
                else:
                    out += bytes([kind - 1 + (kind & 1)]) + body
        return bytes(out)

# *******************************************************************************************
#
#                                       DOS's files
#
# *******************************************************************************************

class DosDisk:
    def __init__(self,data):
        self.image = Image(data)
        first = self.image.sectors.get((0,0,2))                                 # The FAT's first sector
        kind = first[4][0] if first is not None and first[4][1:3] == b"\xFF\xFF" else 0
        if kind not in KINDS:
            raise DiskError("Not a DOS disk")
        self.sides,self.count,self.fatSectors,self.entries,self.clusterSectors = KINDS[kind]
        self.rootStart = 1 + self.fatSectors * 2
        self.dataStart = self.rootStart + self.entries * 32 // SECTOR
        self.clusters = (CYLINDERS * self.sides * self.count - self.dataStart) // self.clusterSectors
        self.fat = bytearray(b"".join(self._Read(1 + i) for i in range(self.fatSectors)))

    @staticmethod
    def New(plain = False):                                                     # An empty 360K disk
        image = Image()
        image.imageDisk = not plain
        image._Make(2,9)
        image._Index()
        #
        #       The boot sector : a jump over the disk's description (the BIOS parameter block),
        #       then a program that prints a message with INT 10h, and stops.
        #
        boot = bytearray(SECTOR)
        boot[0:3] = b"\xEB\x1C\x90"
        boot[3:11] = b"MINDSET "
        boot[11:30] = bytes([0,2, 2, 1,0, 2, 112,0, 0xD0,2, 0xFD, 2,0, 9,0, 2,0, 0,0])
        program = bytes([0xE8,0,0, 0x5E, 0x83,0xC6,0x13, 0x0E, 0x1F, 0xFC,      # CALL $+3 ; POP SI ; ADD SI,message ; DS = CS
                         0xAC, 0x0A,0xC0, 0x74,0xFE,                            # LODSB ; OR AL,AL ; JZ $ (the end)
                         0xB4,0x0E, 0xBB,7,0, 0xCD,0x10, 0xEB,0xF2])            # AH=0E, BX=7 : INT 10h, and the next
        program = program[:5] + bytes([0xC6,len(program) - 3]) + program[7:]
        message = b"Not a disk to start from\r\n\0"
        boot[30:30+len(program)+len(message)] = program + message
        boot[510:512] = b"\x55\xAA"
        image.sectors[(0,0,1)][4] = bytes(boot)
        for i in range(1,12):                                                   # The FATs and the directory, empty.
            image.sectors[(0,i // 9,i % 9 + 1)][4] = bytes(SECTOR) if i not in (1,3) else b"\xFD\xFF\xFF" + bytes(SECTOR - 3)
        return DosDisk(image.Bytes())

    def Bytes(self):
        return self.image.Bytes()

    #
    #       Sectors, by number from the start of the disk.
    #
    def _Sector(self,number):
        track,sector = divmod(number,self.count)
        s = self.image.sectors.get((track // self.sides,track % self.sides,sector + 1))
        if s is None or len(s[4]) != SECTOR:
            raise DiskError("Sector {0} isn't on the disk".format(number))
        return s

    def _Read(self,number):
        return self._Sector(number)[4]

    def _Write(self,number,data):
        s = self._Sector(number)
        s[4] = bytes(data)
        s[3] = max(1,s[3])                                                      # (It has data now, if it hadn't.)

    #
    #       The FAT : 12 bits each, two in three bytes.
    #
    def _Next(self,cluster):
        p = cluster * 3 // 2
        pair = self.fat[p] | (self.fat[p+1] << 8)
        return (pair >> 4) if cluster & 1 else (pair & 0xFFF)

    def _SetNext(self,cluster,value):
        p = cluster * 3 // 2
        pair = self.fat[p] | (self.fat[p+1] << 8)
        pair = (pair & 0x000F) | (value << 4) if cluster & 1 else (pair & 0xF000) | value
        self.fat[p],self.fat[p+1] = pair & 0xFF,pair >> 8

    def _SaveFat(self):
        for copy in range(2):
            for i in range(self.fatSectors):
                self._Write(1 + copy * self.fatSectors + i,self.fat[i*SECTOR:(i+1)*SECTOR])

    def _Chain(self,cluster):                                                   # A file's clusters
        chain = []
        while 2 <= cluster < self.clusters + 2:
            if len(chain) > self.clusters:
                raise DiskError("The disk's FAT goes round in a loop")
            chain.append(cluster)
            cluster = self._Next(cluster)
        return chain

    def _ClusterSectors(self,cluster):
        start = self.dataStart + (cluster - 2) * self.clusterSectors
        return list(range(start,start + self.clusterSectors))

    def Free(self):                                                             # Bytes free
        return sum(1 for c in range(2,self.clusters + 2) if self._Next(c) == 0) * self.clusterSectors * SECTOR

    #
    #       Directories : each is the list of sectors it is in, and an entry is (sector,
    #       offset in it, its 32 bytes).
    #
    def _Entries(self,sectors):
        for number in sectors:
            data = self._Read(number)
            for p in range(0,SECTOR,32):
                yield number,p,data[p:p+32]

    @staticmethod
    def _Packed(name):                                                          # "a.com" as "A       COM"
        base,_,extension = name.upper().partition(".")
        good = lambda t : all(0x20 < ord(c) < 0x7F and c not in '."/\\[]:|<>+=;,*?' for c in t)
        if not 1 <= len(base) <= 8 or len(extension) > 3 or not good(base) or not good(extension):
            raise DiskError("{0} isn't a DOS file name (up to 8 letters, a dot and up to 3)".format(name))
        return (base.ljust(8) + extension.ljust(3)).encode("ascii")

    def _Find(self,sectors,name):
        packed = self._Packed(name)
        for number,p,e in self._Entries(sectors):
            if e[0] == 0:                                                       # (None after this one.)
                break
            if e[:11] == packed and not e[11] & 0x08:                           # (08 : the disk's label.)
                return number,p,e
        return None

    def _Directory(self,path):                                                  # "", or "dir/dir" : its sectors
        sectors = list(range(self.rootStart,self.dataStart))
        for part in [x for x in path.replace("\\","/").split("/") if x != ""]:
            found = self._Find(sectors,part)
            if found is None or not found[2][11] & 0x10:
                raise DiskError("No directory {0} on the disk".format(path))
            sectors = [s for c in self._Chain(found[2][26] | (found[2][27] << 8)) for s in self._ClusterSectors(c)]
        return sectors

    def _Split(self,path):
        directory,_,name = path.replace("\\","/").rpartition("/")
        return self._Directory(directory),name

    #
    #       For those using it.
    #
    def List(self,path = ""):                                                   # [(name,is a directory,size,date and time)]
        out = []
        for number,p,e in self._Entries(self._Directory(path)):
            if e[0] == 0:
                break
            if e[0] == 0xE5 or e[11] & 0x08:                                    # Deleted, or the label.
                continue
            name,extension = e[:8].decode("cp437").rstrip(),e[8:11].decode("cp437").rstrip()
            t,d = e[22] | (e[23] << 8),e[24] | (e[25] << 8)
            when = "{0:04}-{1:02}-{2:02} {3:02}:{4:02}".format(1980 + (d >> 9),(d >> 5) & 15,d & 31,t >> 11,(t >> 5) & 63)
            out.append((name + ("." + extension if extension else ""),bool(e[11] & 0x10),int.from_bytes(e[28:32],"little"),when))
        return out

    def Get(self,path):
        sectors,name = self._Split(path)
        found = self._Find(sectors,name)
        if found is None or found[2][11] & 0x10:
            raise DiskError("No file {0} on the disk".format(path))
        e = found[2]
        data = b"".join(self._Read(s) for c in self._Chain(e[26] | (e[27] << 8)) for s in self._ClusterSectors(c))
        size = int.from_bytes(e[28:32],"little")
        if len(data) < size:
            raise DiskError("{0} is damaged : its clusters stop short".format(path))
        return data[:size]

    def All(self,path = ""):                                                    # [(name with its directories,data)],
        out = []                                                                # data None for a directory.
        for name,isDirectory,_,_ in self.List(path):
            if name in (".",".."):
                continue
            full = (path + "/" if path else "") + name.lower()
            out.append((full,None if isDirectory else self.Get(full)))
            if isDirectory:
                out += self.All(full)
        return out

    def Delete(self,path):
        sectors,name = self._Split(path)
        found = self._Find(sectors,name)
        if found is None or found[2][11] & 0x10:
            raise DiskError("No file {0} on the disk".format(path))
        number,p,e = found
        for c in self._Chain(e[26] | (e[27] << 8)):
            self._SetNext(c,0)
        self._SaveFat()
        data = bytearray(self._Read(number))
        data[p] = 0xE5
        self._Write(number,data)

    def Put(self,path,data):
        sectors,name = self._Split(path)
        packed = self._Packed(name)
        old = self._Find(sectors,name)
        if old is not None and old[2][11] & 0x11:
            raise DiskError("{0} is a directory, or read only".format(path))
        #
        #       Everything that can go wrong is looked at before anything is changed.
        #
        size = self.clusterSectors * SECTOR
        needed = (len(data) + size - 1) // size
        reusable = len(self._Chain(old[2][26] | (old[2][27] << 8))) if old is not None else 0
        if needed > self.Free() // size + reusable:
            raise DiskError("No room for {0} : {1} bytes free".format(name,self.Free()))
        if old is None and not any(e[0] in (0,0xE5) for number,p,e in self._Entries(sectors)):
            raise DiskError("The directory is full")
        if old is not None:
            self.Delete(path)
        slot = old or next(x for x in self._Entries(sectors) if x[2][0] in (0,0xE5))
        chain = [c for c in range(2,self.clusters + 2) if self._Next(c) == 0][:needed]
        for i,c in enumerate(chain):
            self._SetNext(c,chain[i+1] if i + 1 < needed else 0xFFF)
            for j,s in enumerate(self._ClusterSectors(c)):
                start = i * size + j * SECTOR
                self._Write(s,data[start:start+SECTOR].ljust(SECTOR,b"\0"))
        self._SaveFat()
        now = time.localtime()
        entry = bytearray(32)
        entry[0:11] = packed
        entry[11] = 0x20                                                        # (Archive : changed.)
        entry[22:24] = ((now.tm_hour << 11) | (now.tm_min << 5) | (now.tm_sec // 2)).to_bytes(2,"little")
        entry[24:26] = (((now.tm_year - 1980) << 9) | (now.tm_mon << 5) | now.tm_mday).to_bytes(2,"little")
        entry[26:28] = (chain[0] if chain else 0).to_bytes(2,"little")
        entry[28:32] = len(data).to_bytes(4,"little")
        sector = bytearray(self._Read(slot[0]))
        sector[slot[1]:slot[1]+32] = entry
        self._Write(slot[0],sector)

def Show(disk,directory = ""):                                                  # As DIR
    for name,isDirectory,size,when in disk.List(directory):
        print("{0:>8}  {1}  {2}".format("<DIR>" if isDirectory else size,when,name))
    print("{0:>8}  bytes free".format(disk.Free()))

# *******************************************************************************************
#
#                                       On its own
#
# *******************************************************************************************

def Main():
    usage = "usage : dosdisk.py new <image> | dir <image> [dir] | get <image> <file> [local] | all <image> <directory> | put <image> <local> [file] | del <image> <file>"
    words = sys.argv[1:]
    limits = { "new":(2,2),"dir":(2,3),"get":(3,4),"all":(3,3),"put":(3,4),"del":(3,3) }
    if len(words) == 0 or words[0] not in limits or not limits[words[0]][0] <= len(words) <= limits[words[0]][1]:
        print(usage,file = sys.stderr)
        return 1
    command,name = words[0],words[1]
    try:
        if command == "new":
            if os.path.exists(name):
                raise DiskError("{0} is there already".format(name))
            disk = DosDisk.New(name.lower().endswith(".img"))
        else:
            disk = DosDisk(open(name,"rb").read())
        if command == "dir":
            Show(disk,words[2] if len(words) > 2 else "")
        elif command == "get":
            data = disk.Get(words[2])
            open(words[3] if len(words) > 3 else os.path.basename(words[2].replace("\\","/")),"wb").write(data)
        elif command == "all":
            os.makedirs(words[2],exist_ok = True)
            for path,data in disk.All():
                if data is None:
                    os.makedirs(os.path.join(words[2],path),exist_ok = True)
                else:
                    open(os.path.join(words[2],path),"wb").write(data)
        elif command == "put":
            disk.Put(words[3] if len(words) > 3 else os.path.basename(words[2]),open(words[2],"rb").read())
        elif command == "del":
            disk.Delete(words[2])
        if command in ("new","put","del"):
            open(name,"wb").write(disk.Bytes())
    except (DiskError,OSError) as e:
        print("Error : {0}".format(e),file = sys.stderr)
        return 1
    return 0

if __name__ == "__main__":
    sys.exit(Main())
