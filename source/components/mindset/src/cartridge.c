// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      cartridge.c
//      Purpose :   The two cartridge slots : ROM, RAM, and ROM with RAM
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Slot 1 is at 80000-9FFFF and slot 2 at C0000-DFFFF, 128K each. What is plugged in is
//      a file on the storage, its kind given by its name :
//
//          .rom        ROM, up to 128K.
//          .ram        Battery backed RAM, 8K when new (up to 128K). If there is no such
//                      file, it is a new cartridge, and the file is made.
//
//      A ROM cartridge can have RAM as well. Its header (the ID 4441h, then words for the
//      flags, the sizes in 4K units, and the RAM's offset : documents/hardware.md) says so
//      with both of the flags' bits 0 and 1 set ; the RAM is then kept in a file of the same
//      name, but .ram.
//
//      The 80186 writes straight to the memory (machine.c's pages), so nothing here sees it
//      happen. Once a second the RAM is compared with what is in the file, and if it has
//      changed, and is no longer changing, it is saved. It is saved at once when the
//      cartridge is taken out, or the emulator closes.
//
//      The emulator allows a cartridge to be changed while the Mindset runs, which its
//      manual doesn't. The BIOS only looks for a program in one when it starts, so a reset
//      is needed to run it.
//
// *******************************************************************************************
// *******************************************************************************************

#include <strings.h>
#include "mindset_module_local.h"
#include "storage_module.h"

#define SLOT_SIZE       (0x20000)                                                   // 128K
#define UNIT            (0x1000)                                                    // Sizes are in 4K units.
#define NEW_RAM         (0x2000)                                                    // A new RAM cartridge : 8K.
#define CHECK_FRAMES    (60)                                                        // How often the RAM is looked at.

#define HEADER_ID       (0x4441)                                                    // "AD", the first word
#define FLAG_ROM        (0x01)                                                      // The second word's bits
#define FLAG_RAM        (0x02)

typedef struct _Cartridge {
    char name[FS_MAXFILENAMESIZE + 1];                                              // Its file ("" : the slot is empty),
    char ramName[FS_MAXFILENAMESIZE + 1];                                           // and the RAM's.
    uint8_t *memory;                                                                // SLOT_SIZE bytes, as the slot shows.
    uint32_t ramStart,ramSize;                                                      // Where in it the RAM is (size 0 : none).
    uint8_t *saved;                                                                 // The RAM, as it is in the file,
    uint8_t *last;                                                                  // and as it was when last looked at.
} CARTRIDGE;

static CARTRIDGE slots[CAR_SLOTS];
static const uint32_t slotAddress[CAR_SLOTS] = { 0x80000,0xC0000 };

static uint8_t ioBuffer[4096];                                                      // Files go through this, in internal RAM
                                                                                    // (as disk.c, for the SD card's DMA).
static uint32_t frames;                                                             // Since the RAM was last looked at.

// *******************************************************************************************
//
//                                              Files
//
// *******************************************************************************************

/**
 * @brief      Read a file into memory.
 *
 * @param[in]  name   The file
 * @param      data   Where to
 * @param[in]  limit  Its largest size
 *
 * @return     Its size, -1 if it can't be opened, -2 if it is too large.
 */
static int32_t _CARRead(const char *name,uint8_t *data,uint32_t limit) {
    int32_t h = FSOpen((char *)name);
    if (h < 0) return -1;
    uint32_t length = 0;
    int32_t got;
    while ((got = FSRead(h,ioBuffer,sizeof(ioBuffer))) > 0) {
        if (length + (uint32_t)got > limit) { FSClose(h);return -2; }
        memcpy(data + length,ioBuffer,(size_t)got);
        length += (uint32_t)got;
    }
    FSClose(h);
    return (int32_t)length;
}

/**
 * @brief      Save a cartridge's RAM, if it isn't as it is in its file. The file is written
 *             over, not made again, so it is always there.
 */
static void _CARSave(CARTRIDGE *c) {
    if (c->ramSize == 0 || memcmp(c->memory + c->ramStart,c->saved,c->ramSize) == 0) return;
    memcpy(c->saved,c->memory + c->ramStart,c->ramSize);                            // (Once, even if it can't be written.)
    int32_t h = FSOpen(c->ramName);
    if (h < 0) {                                                                    // A new one.
        FSCreate(c->ramName);
        h = FSOpen(c->ramName);
    }
    bool ok = h >= 0;
    for (uint32_t i = 0;i < c->ramSize && ok;i += sizeof(ioBuffer)) {
        memcpy(ioBuffer,c->saved + i,sizeof(ioBuffer));                             // (Sizes are all whole 4Ks.)
        ok = FSWrite(h,ioBuffer,sizeof(ioBuffer)) == (int32_t)sizeof(ioBuffer);
    }
    if (h >= 0 && FSClose(h) < 0) ok = false;
    LOG(ok ? "Cartridge : %s saved" : "Cartridge : can't write %s",c->ramName);
}

// *******************************************************************************************
//
//                                      In and out
//
// *******************************************************************************************

/**
 * @brief      Is a file a cartridge's, by its name ?
 *
 * @return     '.rom' : 1, '.ram' : 2, neither : 0
 */
int CARKind(const char *name) {
    size_t n = strlen(name);
    if (n <= 4) return 0;
    return strcasecmp(name + n - 4,".rom") == 0 ? 1 : (strcasecmp(name + n - 4,".ram") == 0 ? 2 : 0);
}

/**
 * @brief      Give a cartridge its RAM : from its file, or new (all 0).
 *
 * @param      c      The cartridge, with its memory, and ramName
 * @param[in]  start  Where the RAM is in it
 * @param[in]  size   Its size, or 0 for the file's
 *
 * @return     false if it can't be.
 */
static bool _CARAddRAM(CARTRIDGE *c,uint32_t start,uint32_t size) {
    int32_t length = _CARRead(c->ramName,c->memory + start,size != 0 ? size : SLOT_SIZE);
    bool isNew = length == -1;
    if (isNew) length = (int32_t)(size != 0 ? size : NEW_RAM);
    if (length <= 0 || length % UNIT != 0 || (size != 0 && (uint32_t)length != size)) {
        LOG("Cartridge : %s is the wrong size",c->ramName);
        return false;
    }
    if (isNew) memset(c->memory + start,0,(size_t)length);
    c->saved = malloc((size_t)length);c->last = malloc((size_t)length);
    if (c->saved == NULL || c->last == NULL) return false;
    c->ramStart = start;c->ramSize = (uint32_t)length;
    memcpy(c->saved,c->memory + start,c->ramSize);
    memcpy(c->last,c->saved,c->ramSize);
    if (isNew) {                                                                    // Make the file now : it is different
        c->saved[0] ^= 0xFF;                                                        // from what it has (nothing).
        _CARSave(c);
    }
    return true;
}

/**
 * @brief      Empty a slot's entry, and its part of the memory map.
 */
static void _CARClear(int slot) {
    CARTRIDGE *c = &slots[slot];
    MCHMapSlot(slotAddress[slot],SLOT_SIZE,NULL,0,0);                               // (Before the memory goes.)
    free(c->memory);free(c->saved);free(c->last);
    memset(c,0,sizeof(CARTRIDGE));
}

/**
 * @brief      Put a cartridge in a slot (the one there is taken out first).
 *
 * @param[in]  slot  0 or 1 (as the BIOS numbers them ; they are called 1 and 2)
 * @param[in]  name  Its file on the storage
 *
 * @return     true if it was read.
 */
bool CARInsert(int slot,const char *name) {
    int kind = CARKind(name);
    if (slot < 0 || slot >= CAR_SLOTS || kind == 0 || strlen(name) > FS_MAXFILENAMESIZE) return false;
    CAREject(slot);
    CARTRIDGE *c = &slots[slot];
    c->memory = malloc(SLOT_SIZE);
    if (c->memory == NULL) return false;
    memset(c->memory,0xFF,SLOT_SIZE);                                               // (What isn't there reads FF.)
    strcpy(c->name,name);strcpy(c->ramName,name);
    strcpy(c->ramName + strlen(name) - 4,".ram");
    bool ok;
    if (kind == 2) {
        ok = _CARAddRAM(c,0,0);
    } else {
        int32_t size = _CARRead(name,c->memory,SLOT_SIZE);
        ok = size > 0;
        if (!ok) LOG(size == -2 ? "Cartridge : %s is over 128K" : "Cartridge : can't read %s",name);
        uint16_t header[4];                                                         // ID, flags, sizes, the RAM's offset
        for (int i = 0;i < 4;i++) header[i] = (uint16_t)(c->memory[i * 2] | (c->memory[i * 2 + 1] << 8));
        if (ok && header[0] == HEADER_ID && (header[1] & (FLAG_ROM | FLAG_RAM)) == (FLAG_ROM | FLAG_RAM)) {
            uint32_t ramSize = (uint32_t)(header[2] >> 8) * UNIT;
            if (ramSize == 0 || header[3] % UNIT != 0 || header[3] + ramSize > SLOT_SIZE) {
                LOG("Cartridge : %s has RAM at %04X, %uK : can't be done",name,header[3],(unsigned)(ramSize / 1024));
            } else {
                ok = _CARAddRAM(c,header[3],ramSize);
            }
        }
    }
    if (!ok) {
        _CARClear(slot);
        return false;
    }
    MCHMapSlot(slotAddress[slot],SLOT_SIZE,c->memory,c->ramStart,c->ramSize);
    LOG("Cartridge : %s in slot %d (%uK of RAM)",name,slot + 1,(unsigned)(c->ramSize / 1024));
    return true;
}

/**
 * @brief      Take a slot's cartridge out (its RAM saved).
 */
void CAREject(int slot) {
    if (slot < 0 || slot >= CAR_SLOTS || slots[slot].name[0] == '\0') return;
    _CARSave(&slots[slot]);
    _CARClear(slot);
}

/**
 * @brief      The file of the cartridge in a slot ("" if there is none).
 */
const char *CARName(int slot) {
    return (slot >= 0 && slot < CAR_SLOTS) ? slots[slot].name : "";
}

/**
 * @brief      Once a frame : RAM that has changed, and has stopped changing, is saved.
 */
void CARUpdate(void) {
    if (++frames < CHECK_FRAMES) return;
    frames = 0;
    for (int i = 0;i < CAR_SLOTS;i++) {
        CARTRIDGE *c = &slots[i];
        if (c->ramSize == 0) continue;
        if (memcmp(c->memory + c->ramStart,c->last,c->ramSize) == 0) {
            _CARSave(c);                                                            // (Does nothing if it is as saved.)
        } else {
            memcpy(c->last,c->memory + c->ramStart,c->ramSize);
        }
    }
}

/**
 * @brief      Save all the RAM that has changed (when the emulator closes).
 */
void CARFlush(void) {
    for (int i = 0;i < CAR_SLOTS;i++) _CARSave(&slots[i]);
}
