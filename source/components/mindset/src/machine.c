// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      machine.c
//      Purpose :   The Mindset : the memory map, the 80186 (built here, with the memory
//                  inline), and running the CPUs a scanline at a time.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Memory (documents/hardware.md, "Memory Map") :
//
//          00000-3FFFF     RAM, 256K (the system unit's 32K and the expansion unit's)
//          80000-9FFFF     Cartridge slot 1 (cartridge.c) ; empty, reads FF
//          B8000-BFFFF     Video RAM, 32K
//          C0000-DFFFF     Cartridge slot 2 ; the same
//          F8000-FFFFF     The BIOS, 32K
//          anything else   Open bus : reads FF, writes are lost
//
//      It is reached through tables of 4K pages, one for reading and one for writing, so a
//      memory access is two array lookups (no tests) : unmapped pages read a page of FF and
//      write to a page that is never read, and the ROM's pages write there too.
//
//      Time : NTSC, 60 frames of 262 lines a second, 15,720 lines. Each line the 80186
//      (6MHz) runs 381.7 cycles, the supervisory 8042 (14.318MHz / 2, 15 clocks a machine
//      cycle) 30.4, and the keyboard's 8749 (6MHz / 15) 25.4 ; the fractions are carried in
//      thousandths. The 80186 runs first, then the MCS-48s catch up to the end of the line
//      (supervisor.c).
//      The 80186 is also stopped when one of its timers is due, so a timer interrupts on
//      time.
//
//      The display processor (video.c) draws each line as it is run, and sets the frame's
//      interrupts, INT1 and INT2.
//
// *******************************************************************************************
// *******************************************************************************************

#include "mindset_module_local.h"
#include "usb_keycodes.h"
#ifdef CPU_DEBUGGER
#include "cpu_debugger.h"
#endif

// *******************************************************************************************
//
//                                          Memory
//
// *******************************************************************************************

#define PAGE_SHIFT      (12)                                                        // 4K pages : 256 of them.
#define PAGE_SIZE       (1 << PAGE_SHIFT)
#define PAGE_COUNT      (0x100000 >> PAGE_SHIFT)

#define RAM_SIZE        (0x40000)                                                   // At 00000
#define VRAM_START      (0xB8000)
#define VRAM_SIZE       (0x8000)
#define ROM_START       (0xF8000)
#define ROM_SIZE        (0x8000)

static uint8_t *ram;                                                                // RAM_SIZE bytes
static uint8_t *vram;                                                               // VRAM_SIZE bytes
static uint8_t *rom;                                                                // The BIOS, ROM_SIZE bytes (a copy, in RAM)
static const uint8_t *bios;                                                         // and the BIOS itself.
static uint32_t biosSize;
static uint8_t *readPage[PAGE_COUNT];                                               // Where each page is read from,
static uint8_t *writePage[PAGE_COUNT];                                              // and written to.
static uint8_t *openBus;                                                            // A page of FF,
static uint8_t *sink;                                                               // and one that is written to, never read.

/**
 * @brief      Map a block of memory (whole pages) for reading, and writing if writable.
 *
 * @param[in]  start     Its first address
 * @param[in]  size      Its size
 * @param      memory    Where it is
 * @param[in]  writable  RAM (else ROM : writes are lost)
 */
static void _MCHMap(uint32_t start,uint32_t size,uint8_t *memory,bool writable) {
    for (uint32_t offset = 0;offset < size;offset += PAGE_SIZE) {
        int page = (start + offset) >> PAGE_SHIFT;
        readPage[page] = memory + offset;
        writePage[page] = writable ? memory + offset : sink;
    }
}

/**
 * @brief      Map a cartridge slot.
 *
 * @param[in]  start     The slot's first address
 * @param[in]  size      Its size
 * @param      memory    The cartridge (size bytes), or NULL for an empty slot
 * @param[in]  ramStart  Where in it there is RAM,
 * @param[in]  ramSize   and how much (whole pages)
 */
void MCHMapSlot(uint32_t start,uint32_t size,uint8_t *memory,uint32_t ramStart,uint32_t ramSize) {
    if (memory != NULL) {
        _MCHMap(start,size,memory,false);
        _MCHMap(start + ramStart,ramSize,memory + ramStart,true);
    } else {
        for (uint32_t a = start;a < start + size;a += PAGE_SIZE) {
            readPage[a >> PAGE_SHIFT] = openBus;writePage[a >> PAGE_SHIFT] = sink;
        }
    }
}

/**
 * @brief      Read memory as the 80186 sees it. No device is in memory, so reading has
 *             no side effects (the debugger and the disassembler use this).
 *
 * @param[in]  address  20 bit address
 */
uint8_t MCHPeek(uint32_t address) {
    address &= 0xFFFFF;
    return readPage[address >> PAGE_SHIFT][address & (PAGE_SIZE - 1)];
}

/**
 * @brief      Write memory as the 80186 would (ROM and unmapped space lose it). For the
 *             GCP, which works on all of memory, not only video RAM.
 *
 * @param[in]  address  20 bit address
 * @param[in]  data     The byte
 */
void MCHPoke(uint32_t address,uint8_t data) {
    address &= 0xFFFFF;
    writePage[address >> PAGE_SHIFT][address & (PAGE_SIZE - 1)] = data;
}

//
//      The 80186, built here : memory inline, I/O through io.c, the interrupt type from the
//      80186's own interrupt controller.
//
#define CPU86_READ8(a)      (readPage[((a) >> PAGE_SHIFT) & (PAGE_COUNT - 1)][(a) & (PAGE_SIZE - 1)])
#define CPU86_WRITE8(a,d)   { writePage[((a) >> PAGE_SHIFT) & (PAGE_COUNT - 1)][(a) & (PAGE_SIZE - 1)] = (d); }
#define CPU86_IN8(p)        IORead8(p)
#define CPU86_OUT8(p,d)     IOWrite8(p,d)
#define CPU86_IN16(p)       IORead16(p)
#define CPU86_OUT16(p,d)    IOWrite16(p,d)
#define CPU86_INTA()        P186Acknowledge()
#define CPU86_UNDEFINED(op) HRDTrap(op)                                             // The hard disk's, in the patched BIOS.
#include "cpu80186_execute.h"

/**
 * @brief      The 80186's cycles since the reset, exactly (also while it runs : for the
 *             timers, from I/O).
 */
uint64_t MCHCyclesNow(void) {
    return CPU86CyclesNow();
}

//
//      The bus the 80186's DMA channels use.
//
static uint8_t _MCHDMARead(uint32_t address) { return MCHPeek(address); }
static void _MCHDMAWrite(uint32_t address,uint8_t data) { CPU86_WRITE8(address,data); }
static const P186BUS dmaBus = {
    .readMemory = _MCHDMARead,.writeMemory = _MCHDMAWrite,
    .readIO = IORead8,.writeIO = IOWrite8,.readIO16 = IORead16,.writeIO16 = IOWrite16
};

//
//      DRQ1 and INT0 are each wired to two things, the FDC and the IBM trap : the 80186
//      sees either one's request.
//
static bool drq1[2],int0[3];

/**
 * @brief      The FDC or the trap asks for DMA channel 1, or stops asking.
 *
 * @param[in]  source  DRQ1_FDC or DRQ1_TRAP
 * @param[in]  on      Asking
 */
void MCHSetDRQ1(int source,bool on) {
    drq1[source] = on;
    P186SetDMARequest(1,drq1[DRQ1_FDC] || drq1[DRQ1_TRAP]);
}

/**
 * @brief      The FDC or the trap interrupts on INT0, or stops.
 *
 * @param[in]  source  INT0_FDC, INT0_TRAP or INT0_RS232
 * @param[in]  on      Interrupting
 */
void MCHSetINT0(int source,bool on) {
    int0[source] = on;
    P186SetInput(0,int0[INT0_FDC] || int0[INT0_TRAP] || int0[INT0_RS232]);
}

// *******************************************************************************************
//
//                                      The other CPUs
//
// *******************************************************************************************

#define LINES_PER_SECOND    (MCH_LINES_PER_FRAME * MCH_FRAMES_PER_SECOND)           // 15,720


static int64_t owed86;                                                              // Thousandths of a cycle, carried.
static int lineLeft;                                                                // 80186 cycles left in this line
static int scanline;                                                                // The line (0-261)
static uint32_t frameCount;                                                         // Frames since the reset
static uint32_t diskUntil;                                                          // A disk was used : busy until this frame

//
//      A disk counts as busy for this long after it was last used (half a second of the
//      Mindset's time) : the gaps between DOS's commands to the 8272, while it works out
//      what to read next, are much shorter, so a whole load is run flat out.
//
#define DISK_BUSY_FRAMES    (MCH_FRAMES_PER_SECOND / 2)

/**
 * @brief      A CPU's cycles for the next scanline, the fraction carried.
 *
 * @param      owed  Thousandths of a cycle owed to it
 * @param[in]  hz    Its cycles a second
 *
 * @return     Whole cycles.
 */
static inline int _MCHLineCycles(int64_t *owed,int64_t hz) {
    *owed += hz * 1000 / LINES_PER_SECOND;
    int run = (int)(*owed / 1000);
    *owed -= (int64_t)run * 1000;
    return run;
}

/**
 * @brief      The end of a scanline : the MCS-48s run to it, the 80186's timers catch up,
 *             and the next line starts (and every 262, the next frame).
 */
static void _MCHEndOfLine(void) {
    SUPRunLine();
    FDCEndOfLine();                                                                 // Seeks and commands, by the line.
    RS2EndOfLine();
    P186Sync(CPU86CyclesNow());
    int line = scanline;
    if (++scanline == MCH_LINES_PER_FRAME) {
        scanline = 0;
        frameCount++;
        #ifdef CPU_DEBUGGER
        DBGNewFrame();
        #endif
    }
    VIDEndOfLine(line,scanline);                                                    // Drawn ; INT1, INT2 for the next.
    lineLeft += _MCHLineCycles(&owed86,MCH_CPU_HZ);
}

// *******************************************************************************************
//
//                                          Running
//
// *******************************************************************************************

/**
 * @brief      Run the machine for a number of 80186 cycles. The 80186 is run to the end of
 *             each line, or to the next timer event or the end of a GCP transfer if that is
 *             sooner.
 *
 * @param[in]  cycles  80186 cycles
 *
 * @return     The cycles run : fewer if the 80186 stopped at a breakpoint
 *             (cpu86.breakHit).
 */
int MCHRun(int cycles) {
    int done = 0;
    while (done < cycles) {
        uint32_t toEvent = P186CyclesToEvent(CPU86CyclesNow());
        int slice = lineLeft;
        uint32_t toDone = GCPCyclesToDone(CPU86CyclesNow());                        // The GCP's, if it is sooner.
        if (toEvent < (uint32_t)slice) slice = (toEvent > 0) ? (int)toEvent : 1;
        if (toDone < (uint32_t)slice) slice = (toDone > 0) ? (int)toDone : 1;
        int ran = CPU86Execute(slice);                                              // (Starting the GCP ends this early.)
        lineLeft -= ran;
        done += ran;
        if (toEvent <= (uint32_t)ran) P186Sync(CPU86CyclesNow());                   // A timer's due : now.
        GCPSync(CPU86CyclesNow());
        if (lineLeft <= 0) _MCHEndOfLine();
        if (cpu86.breakHit) break;
    }
    return done;
}

/**
 * @brief      Run one 80186 instruction (or take one interrupt), the rest of the machine
 *             kept in step.
 *
 * @return     Cycles.
 */
int MCHStep(void) {
    int ran = CPU86Execute(1);
    lineLeft -= ran;
    P186Sync(CPU86CyclesNow());
    GCPSync(CPU86CyclesNow());
    if (lineLeft <= 0) _MCHEndOfLine();
    return ran;
}

// *******************************************************************************************
//
//              Typing : keys pressed in the matrix, as if on the keyboard
//
// *******************************************************************************************

#define TYPE_FRAMES     (6)                                                         // Frames a key is down, then up.

static const char *typing = NULL;                                                   // What is left to type,
static uint32_t typeFrame;                                                          // and the frame to type the next at.

/**
 * @brief      Type text on the Mindset's keyboard (for running headless, and checking the
 *             keyboard), starting after some seconds of machine time. Letters, digits,
 *             space and the unshifted punctuation of a US keyboard ; \n (the two
 *             characters, as a command line gives them) or a newline is RETURN.
 *
 * @param[in]  text          The text (kept : it must last)
 * @param[in]  delaySeconds  When to start
 */
void MCHTypeText(const char *text,int delaySeconds) {
    typing = text;
    typeFrame = frameCount + (uint32_t)delaySeconds * MCH_FRAMES_PER_SECOND;
}

/**
 * @brief      Is there text still to type ?
 */
bool MCHIsTyping(void) {
    return typing != NULL;
}

#define TYPE_SYS_CONFIG     ('\x01')                                                // Stands for SYS CONFIG in the text,
#define TYPE_ALT_RESET      ('\x02')                                                // and for ALT-RESET.

/**
 * @brief      The USB key for a character, and the key held with it (SHIFT, ALT, or 0).
 *
 * @return     The key, 0 if it can't be typed.
 */
static uint8_t _MCHKeyFor(char c,uint8_t *modifier) {
    static const char punctuation[] = " -=[]\\;',./`";
    static const uint8_t punctuationKeys[] = { KEY_SPACE,KEY_MINUS,KEY_EQUAL,KEY_LEFTBRACE,KEY_RIGHTBRACE,
                                              KEY_BACKSLASH,KEY_SEMICOLON,KEY_APOSTROPHE,KEY_COMMA,
                                              KEY_DOT,KEY_SLASH,KEY_GRAVE };
    *modifier = (c >= 'A' && c <= 'Z') ? KEY_LEFTSHIFT : 0;
    if (c >= 'a' && c <= 'z') return KEY_A + (c - 'a');
    if (c >= 'A' && c <= 'Z') return KEY_A + (c - 'A');
    if (c >= '1' && c <= '9') return KEY_1 + (c - '1');
    if (c == '0') return KEY_0;
    if (c == '\n') return KEY_ENTER;
    if (c == TYPE_SYS_CONFIG) { *modifier = KEY_LEFTALT;return KEY_F11; }           // (ALT-SYS CONFIG : SYS CONFIG is on F11.)
    if (c == TYPE_ALT_RESET) {                                                      // (RESET is on F12.)
        *modifier = KEY_LEFTALT;
        return KEY_F12;
    }
    for (int i = 0;punctuation[i] != '\0';i++) if (punctuation[i] == c) return punctuationKeys[i];
    static const char shifted[] = ")!@#$%^&*(_+{}|:\"<>?~";                          // The same keys, shifted : the
    static const char unshifted[] = "0123456789-=[]\\;',./`";                          // character each is on.
    for (int i = 0;shifted[i] != '\0';i++) {
        if (shifted[i] == c) {
            uint8_t key = _MCHKeyFor(unshifted[i],modifier);
            *modifier = KEY_LEFTSHIFT;
            return key;
        }
    }
    return 0;
}

/**
 * @brief      Once a frame : the next key down, or up.
 */
static void _MCHTypeUpdate(void) {
    if (typing == NULL || frameCount < typeFrame) return;
    static bool down = false;
    static uint8_t heldKey = 0,heldModifier = 0;                                    // A key waiting for its modifier.
    if (heldKey != 0) {                                                             // The modifier is down : now the key.
        SUPTypeKey(heldKey,heldModifier);
        heldKey = 0;
        down = true;
    } else if (down) {                                                                     // Up, and on to the next.
        SUPTypeKey(0,0);
        down = false;
        if (*typing == '\0') typing = NULL;
    } else if (*typing != '\0') {                                                   // The next down.
        char c = *typing++;
        if (c == '\\' && *typing == 'p') {                                             // \p : a second's pause.
            typing++;
            typeFrame = frameCount + MCH_FRAMES_PER_SECOND;
            return;
        }
        if (c == '\\' && *typing == 'n') { c = '\n';typing++; }                        // \n : RETURN
        if (c == '\\' && *typing == 'c') { c = TYPE_SYS_CONFIG;typing++; }            // \c : SYS CONFIG
        if (c == '\\' && *typing == 'r') { c = TYPE_ALT_RESET;typing++; }             // \r : ALT-RESET
        uint8_t modifier;
        uint8_t key = _MCHKeyFor(c,&modifier);
        if (key != 0 && modifier != 0) {                                            // SHIFT or ALT first, on its own
            SUPTypeKey(modifier,0);                                                 // (the BIOS sees it go down before
            heldKey = key;heldModifier = modifier;                                  // the key).
        } else if (key != 0) {
            SUPTypeKey(key,0);
            down = true;
        }
    } else {
        typing = NULL;
    }
    typeFrame = frameCount + TYPE_FRAMES;
}

/**
 * @brief      Run a 60th of a second : through the debugger, if there is one.
 */
void MCHRunFrame(void) {
    _MCHTypeUpdate();
    HRDUpdate();                                                                    // Files on the hard disks, the same.
    CARUpdate();                                                                    // Cartridge RAM, the same.
    DSKUpdate();                                                                    // Disks written : saved after a while.
    SUPUpdateKeys();                                                                // The keyboard, once a frame,
    CONUpdate();                                                                    // and the mouse and joysticks.
    if (SUPUpdateSettings()) MCHReset();                                            // The settings and the time.
    #ifdef CPU_DEBUGGER
    DBGExecute(MCH_CYCLES_PER_FRAME);
    #else
    MCHRun(MCH_CYCLES_PER_FRAME);
    #endif
    VIDWake();                                                                      // Lines still to be drawn.
    AUDEndOfFrame();                                                                // The frame's sound, to its queue.
}

uint32_t MCHFrameCount(void) { return frameCount; }

/**
 * @brief      A disk has been used (a command to the 8272, or the hard disk's trap) :
 *             MCHDiskBusy() is true for the next DISK_BUSY_FRAMES.
 */
void MCHDiskUsed(void) { diskUntil = frameCount + DISK_BUSY_FRAMES; }

/**
 * @return     true if a disk has been used in the last half second of the Mindset's time.
 *             main.c then runs flat out, not in real time : loading is slow on a Mindset
 *             (the 8272's seeks and the BIOS's and DOS's waits), and needs nothing in real
 *             time. The Mindset itself runs just the same, only sooner.
 */
bool MCHDiskBusy(void) { return frameCount < diskUntil; }
int MCHScanline(void) { return scanline; }

// *******************************************************************************************
//
//                                      Starting
//
// *******************************************************************************************

/**
 * @brief      Make the memory, copy the BIOS into RAM (quicker to read than flash, on the
 *             board), and map it all. Once.
 *
 * @param[in]  roms  The ROMs
 */
void MCHInitialise(const MCHROMS *roms) {
    ram = malloc(RAM_SIZE);vram = COMFastMemory(VRAM_SIZE);rom = COMFastMemory(ROM_SIZE);
    VIDInitialise();                                                                // (Its queue in the fast RAM too.)
    openBus = malloc(PAGE_SIZE);sink = malloc(PAGE_SIZE);
    if (ram == NULL || vram == NULL || rom == NULL || openBus == NULL || sink == NULL) ERROR("No memory for the Mindset");
    memset(ram,0,RAM_SIZE);memset(vram,0,VRAM_SIZE);
    memset(rom,0xFF,ROM_SIZE);
    CSPSetROM(roms->sound);                                                         // (For its tables.)
    AUDInitialise();
    bios = roms->bios;biosSize = roms->biosSize < ROM_SIZE ? roms->biosSize : ROM_SIZE;// (MCHReset copies it.)
    memset(openBus,0xFF,PAGE_SIZE);
    for (int p = 0;p < PAGE_COUNT;p++) { readPage[p] = openBus;writePage[p] = sink; }
    _MCHMap(0,RAM_SIZE,ram,true);
    _MCHMap(VRAM_START,VRAM_SIZE,vram,true);
    _MCHMap(ROM_START,ROM_SIZE,rom,false);

    SUPInitialise(roms);
    P186Initialise(&dmaBus);
}

/**
 * @brief      Reset everything (the RAM is kept, as it is on a real machine).
 */
void MCHReset(void) {
    memcpy(rom,bios,biosSize);                                                      // The BIOS as it was, then patched if
    HRDReset(rom);                                                                  // there are hard disks.
    CPU86Reset();
    P186Reset();
    SUPReset();
    IOReset();
    owed86 = 0;
    scanline = 0;frameCount = 0;diskUntil = 0;
    lineLeft = _MCHLineCycles(&owed86,MCH_CPU_HZ);
    VIDReset(vram);
    GCPReset();
    FDCReset();
    TRPReset();
    AUDReset();
    RS2Reset();
}

// *******************************************************************************************
//
//                                      The debugger's
//
// *******************************************************************************************

#ifdef CPU_DEBUGGER
int DBGMachineRun(int cycles) { return MCHRun(cycles); }
int DBGMachineStep(void) { return MCHStep(); }
void DBGMachineReset(void) { MCHReset(); }
uint8_t DBGMachinePeek(uint32_t address) { return MCHPeek(address); }
#endif
