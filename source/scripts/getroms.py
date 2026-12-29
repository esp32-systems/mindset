# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      getroms.py
#       Purpose :   Finds the Mindset's ROM among your files, whatever they are called.
#       Date :      25th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       python3 getroms.py <directory or .zip> [...]
#
#       They can't be downloaded from anywhere that is known to be allowed to give them away, so this looks through
#       what you have, and in zip files, for the right ones, by their SHA-256. They are put in build/roms/mindset with
#       their right names, where the PC's emulator looks as well as in /systems/roms/mindset on its storage. "control.py roms"
#       sends them from there to the SD card. See documents/roms.md.
#
import hashlib,os,sys,zipfile

TARGET = os.path.join(os.path.dirname(os.path.abspath(__file__)),"../../build/roms/mindset")
ROMS = {                                                                        # Bytes, and SHA-256
    "bios-1.7.rom":(32768,"13780a05f34c4c1052f8cf13621796707b63df6c95389b7a149d0e4898d63b9f"),
    "keyboard-8749-3.0.rom":(2048,"a64e3886ef1cb7c3341b932aa2b5483399052ff9c5fce7e5cf5d29fd3a5c9584"),
    "sound-8042.rom":(2048,"44800ab098a5295a64da4b349ca2e9a272983d414c0694e1f1e27294b9468c2f"),
    "supervisor-8042.rom":(2048,"aff044f884bf5899284723516549e7ec8b460f06c930dca84f20e586e24052c4"),
}

def Files(source):                                                              # (where, size, a function to read it) of each
    if os.path.isfile(source): paths = [source]
    else: paths = [os.path.join(base,name) for base,_,names in os.walk(source) for name in sorted(names)]
    for path in paths:
        if path.lower().endswith(".zip") and zipfile.is_zipfile(path):
            with zipfile.ZipFile(path) as z:
                for info in z.infolist(): yield path + " : " + info.filename,info.file_size,lambda: z.read(info)
        else: yield path,os.path.getsize(path),lambda: open(path,"rb").read()

def Main(sources):
    wanted = { (size,sha):name for name,(size,sha) in ROMS.items() }
    sizes = { size for size,_ in ROMS.values() }
    found = set()
    for source in sources:
        for where,size,read in Files(source):
            if size not in sizes: continue
            data = read()
            key = (size,hashlib.sha256(data).hexdigest())
            name = wanted.get(key)
            if name is None or name in found: continue
            os.makedirs(TARGET,exist_ok = True)
            with open(os.path.join(TARGET,name),"wb") as f: f.write(data)
            found.add(name);print("{0} : {1}".format(name,where))
    missing = [name for name in ROMS if name not in found]
    if missing: sys.exit("Not found : " + ", ".join(missing))
    print("They are in {0}".format(os.path.normpath(TARGET)))

if __name__ == "__main__":
    if len(sys.argv) < 2: sys.exit("usage : getroms.py <directory or .zip> [...]")
    Main(sys.argv[1:])
