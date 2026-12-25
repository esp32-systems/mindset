#!/usr/bin/env python3
# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      install.py
#       Purpose :   Put VisiOn, set up for the Mindset, in a directory that is a hard disk
#                   (hd0 in the emulator's storage, or the board's SD card).
#       Date :      15th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       install.py <hard disk directory> [--from <visionzip.zip or a directory>] [--at] [--hires]
#
#       This takes the installed program (disks/vision in this repository, unless --from
#       says otherwise : ToastyTech's installed, unprotected copy, VISION.EXE, VISIONAT.EXE and
#       the directory VISI_ON, as it was) and puts it on the hard disk with :
#
#       -   VISION.EXE set to use a mouse driver (INT 33H). VisiOn has four kinds of mouse,
#           a word at offset 6 of its program (file offset 206H) choosing : 0 none, 1 and 2
#           serial mice on COM1 or COM2 (the next word), and 3 a mouse driver. The Mindset
#           has no serial port, so 3.
#       -   MOUSE.COM (vision/drivers/mouse.s, built by make) : that driver, for the
#           Mindset's own mouse.
#       -   VON.BAT, which starts the two : type VON at the C> prompt. (Not VISION.BAT :
#           DOS would run VISION.EXE first.)
#
#       --hires changes VisiOn to use the Mindset's 640 x 400 mode, rather than the CGA's
#       640 x 200 : VISION.EXE and VISI_ON\SEG00000.VOS are changed (tools/hires.py says how),
#       and VON.BAT loads the driver as MOUSE H, for 400 lines.
#
#       --at takes VISIONAT.EXE (the one changed to run on an AT) in place of VISION.EXE.
#       The Mindset's 80186 is nearer an XT, so the plain one is the default.
#
#       Nothing already on the hard disk is changed but these files.
#
# *******************************************************************************************
# *******************************************************************************************

import os,sys,shutil,zipfile,struct,argparse
import hires

MOUSE_TYPE_OFFSET = 0x206                                                           # The word that says which mouse.
MOUSE_DRIVER = 3                                                                    # INT 33H.
HERE = os.path.dirname(os.path.abspath(__file__))
DRIVER = os.path.join(HERE,"..","build","MOUSE.COM")
SOURCE = os.path.join(HERE,"..","..","..","disks","vision")                        # The owner's copy (not committed).

def readFiles(source):
    """The files of the installed VisiOn, from the zip or a directory : { name : bytes }, the
    names as DOS has them (upper case, \\ between directories as /)."""
    files = {}
    if zipfile.is_zipfile(source):
        with zipfile.ZipFile(source) as z:
            for info in z.infolist():
                if not info.is_dir(): files[info.filename.upper()] = z.read(info)
    else:
        for root,dirs,names in os.walk(source):
            for n in names:
                path = os.path.join(root,n)
                files[os.path.relpath(path,source).replace(os.sep,"/").upper()] = open(path,"rb").read()
    return files

def setMouse(program):
    """VISION.EXE, set to use a mouse driver. It must be the program we know : an EXE, with
    one of the four mouse types where it should be."""
    if program[:2] != b"MZ": raise ValueError("VISION.EXE isn't an EXE file")
    kind = struct.unpack_from("<H",program,MOUSE_TYPE_OFFSET)[0]
    if kind > 3: raise ValueError("VISION.EXE isn't the one known (mouse type %d)" % kind)
    program = bytearray(program)
    struct.pack_into("<H",program,MOUSE_TYPE_OFFSET,MOUSE_DRIVER)
    return bytes(program)

def main():
    parser = argparse.ArgumentParser(description = "Put VisiOn, set up for the Mindset, on a hard disk.")
    parser.add_argument("disk",help = "the hard disk's directory (such as storage/hd0)")
    parser.add_argument("--from",dest = "source",default = SOURCE,help = "visionzip.zip, or a directory with its files (disks/vision)")
    parser.add_argument("--at",action = "store_true",help = "use VISIONAT.EXE")
    parser.add_argument("--hires",action = "store_true",help = "640 x 400, not 640 x 200")
    args = parser.parse_args()

    if not os.path.isfile(DRIVER):
        sys.exit("No MOUSE.COM : run make in the vision directory first")
    files = readFiles(args.source)
    program = files.get("VISIONAT.EXE" if args.at else "VISION.EXE")
    if program is None:
        sys.exit("No VISION.EXE in " + args.source)
    try:
        if args.hires:                                                              # (The keys come from the
            files["VISI_ON/SEG00000.VOS"] = hires.patchOS(files["VISI_ON/SEG00000.VOS"],program)
            program = hires.patchProgram(program)                                   # unchanged program.)
        program = setMouse(program)
    except (ValueError,KeyError) as e:
        sys.exit("Can't change it : " + str(e))

    os.makedirs(os.path.join(args.disk,"VISI_ON"),exist_ok = True)
    count = 0
    for name,data in files.items():                                                 # VisiOn's own files.
        if name.startswith("VISI_ON/"):
            open(os.path.join(args.disk,"VISI_ON",name[8:]),"wb").write(data)
            count += 1
    open(os.path.join(args.disk,"VISION.EXE"),"wb").write(program)
    shutil.copyfile(DRIVER,os.path.join(args.disk,"MOUSE.COM"))
    open(os.path.join(args.disk,"VON.BAT"),"wb").write(b"MOUSE H\r\nVISION\r\n" if args.hires else b"MOUSE\r\nVISION\r\n")
    print("VisiOn put in %s : VISION.EXE (a mouse driver%s), MOUSE.COM, VON.BAT and %d files in VISI_ON." %
          (args.disk,", 640 x 400" if args.hires else "",count))
    print("Type VON at the C> prompt.")

if __name__ == "__main__":
    main()
