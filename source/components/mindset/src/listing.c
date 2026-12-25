// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      listing.c
//      Purpose :   -listing <directory> (the PC only) : write disassemblies of the four
//                  ROMs, made by the emulator's own disassemblers, to read and comment.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Each is a straight disassembly from the first byte to the last : tables and text in
//      the ROMs come out as instructions too, which reading them sorts out. Each line is
//      the address, the bytes and the instruction.
//
// *******************************************************************************************
// *******************************************************************************************

#include "common_module.h"
#include "cpu80186.h"
#include "mcs48.h"
#include "mindset_module.h"

#ifdef RUNTIME

static const MCHROMS *roms;                                                         // Those being listed

/**
 * @brief      Read a BIOS byte for the 80186 disassembler : the BIOS is at F8000-FFFFF, and
 *             anything else reads FF.
 */
static uint8_t _ListBiosRead(uint32_t address) {
    return (address >= 0xF8000) ? roms->bios[address - 0xF8000] : 0xFF;
}

/**
 * @brief      Open a listing, and write its heading.
 *
 * @param[in]  directory  Where it goes
 * @param[in]  name       Its file name
 * @param[in]  title      What it is
 *
 * @return     The file, or NULL if it can't be made.
 */
static FILE *_ListOpen(const char *directory,const char *name,const char *title) {
    char path[512];
    snprintf(path,sizeof(path),"%s/%s",directory,name);
    FILE *f = fopen(path,"w");
    if (f == NULL) {
        printf("Can't write %s\n",path);
        return NULL;
    }
    fprintf(f,"; %s\n",title);
    fprintf(f,"; Made by build/mindset -listing (the emulator's disassembler) : a straight disassembly,\n");
    fprintf(f,"; so tables and text in the ROM show as instructions too.\n;\n");
    printf("Writing %s\n",path);
    return f;
}

/**
 * @brief      The BIOS : F800:0000 to F800:7FFF.
 */
static void _ListBios(const char *directory) {
    FILE *f = _ListOpen(directory,"bios-1.7.lst","Mindset BIOS 1.7 (80186), F8000-FFFFF (bios-1.7.rom)");
    if (f == NULL) return;
    uint32_t offset = 0;
    while (offset < roms->biosSize) {
        char text[64],bytes[32] = "";
        int length = CPU86Disassemble(0xF800,(uint16_t)offset,_ListBiosRead,text);
        if (offset + length > roms->biosSize) length = roms->biosSize - offset;         // (The last may run off the end.)
        for (int i = 0;i < length && i < 8;i++) sprintf(bytes + i * 3,"%02X ",roms->bios[offset + i]);
        fprintf(f,"F800:%04X  %-24s %s\n",(unsigned)offset,bytes,text);
        offset += length;
    }
    fclose(f);
}

/**
 * @brief      An MCS-48 ROM : 000 to its end.
 *
 * @param[in]  directory  Where it goes
 * @param[in]  name       The file name
 * @param[in]  title      What it is
 * @param[in]  rom        The ROM,
 * @param[in]  size       its size,
 * @param[in]  kind       and the chip's kind (MCS48_8048 or MCS48_UPI41).
 */
static void _ListMCS48(const char *directory,const char *name,const char *title,const uint8_t *rom,uint32_t size,int kind) {
    FILE *f = _ListOpen(directory,name,title);
    if (f == NULL) return;
    uint32_t address = 0;
    while (address < size) {
        char text[32];
        int length = MCS48Disassemble(rom,(uint16_t)size,(uint16_t)address,kind,text);
        if (length == 2) {
            fprintf(f,"%03X  %02X %02X   %s\n",(unsigned)address,rom[address],rom[(address + 1) % size],text);
        } else {
            fprintf(f,"%03X  %02X      %s\n",(unsigned)address,rom[address],text);
        }
        address += length;
    }
    fclose(f);
}

/**
 * @brief      Write all four listings.
 *
 * @param[in]  r          The ROMs
 * @param[in]  directory  The directory they go in (which must exist)
 */
void MCHWriteListings(const MCHROMS *r,const char *directory) {
    roms = r;
    _ListBios(directory);
    _ListMCS48(directory,"supervisor-8042.lst","Mindset supervisory processor, 8042 (UPI-41), U17 253002-001 (supervisor-8042.rom)",
               roms->supervisor,roms->supervisorSize,MCS48_UPI41);
    _ListMCS48(directory,"keyboard-8749-3.0.lst","Mindset keyboard processor, 8749, version 3.0 (keyboard-8749-3.0.rom)",
               roms->keyboard,roms->keyboardSize,MCS48_8048);
    _ListMCS48(directory,"sound-8042.lst","Mindset sound processor, 8042 (UPI-41), U16 253006-001 (sound-8042.rom)",
               roms->sound,0x0800,MCS48_UPI41);
}

#endif
