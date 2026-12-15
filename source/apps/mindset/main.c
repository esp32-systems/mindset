// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      main.c
//      Purpose :   The Mindset emulator. For now (stage 1 of documents/plan.md) it runs the
//                  BIOS on the 80186 core with just enough of a machine for the CPU to run :
//                  RAM, video RAM and the ROM at their addresses, and I/O that is logged and
//                  reads FF. It traces the BIOS's first instructions with the disassembler,
//                  then runs flat out and logs how fast the CPU runs, and where it is, each
//                  second. The machine proper (stage 3) replaces this.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#include "mindset.h"
#include "cpu80186.h"
#include "mcs48.h"
#include "listing.h"

extern const uint8_t biosRom[];                                                     // bios_rom.c, made from
extern const uint32_t biosRom_size;                                                 // documents/roms/bios-1.7.rom.
extern const uint8_t supervisorRom[],keyboardRom[];                                 // The supervisory 8042's and the
extern const uint32_t supervisorRom_size,keyboardRom_size;                          // keyboard 8749's.

// *******************************************************************************************
//
//                                      The memory map
//
// *******************************************************************************************

#define RAM_SIZE        (0x40000)                                                   // 256K of RAM at 00000-3FFFF : the system
                                                                                    // unit's 32K and the expansion unit's.
#define VRAM_START      (0xB8000)                                                   // 32K of video RAM at B8000-BFFFF.
#define VRAM_SIZE       (0x8000)
#define ROM_START       (0xF8000)                                                   // The 32K BIOS at F8000-FFFFF.

static uint8_t *ram;                                                                // RAM_SIZE bytes
static uint8_t *vram;                                                               // VRAM_SIZE bytes

#define SKELETON_COLOUR (0x000060)                                                  // The screen, dark blue, till the display
                                                                                    // processor is written (stage 5).
#define TRACE_COUNT     (40)                                                        // Instructions traced at the start.
#define IO_LOG_COUNT    (64)                                                        // I/O accesses logged, at most.
//
//      Stage 2's speed check : the three CPUs run together, a scanline at a time, as the
//      machine will run them. NTSC at 60Hz is 262 lines a frame, 15,720 a second. In each,
//      the 80186 (6MHz) runs 381.7 cycles, the supervisory 8042 (7.16MHz / 15 a machine
//      cycle) 30.4, and the keyboard 8749 (6MHz / 15) 25.4. The fractions are kept in
//      thousandths of a cycle, carried from line to line, so over a second each runs at its
//      own speed. The two MCS-48s have nothing connected yet : they just run their ROMs.
//
#define LINES_PER_SECOND    (262 * 60)                                              // NTSC
#define CPU86_HZ            (6000000)                                               // The 80186
#define SUPERVISOR_HZ       (14318180 / 2 / 15)                                     // The 8042 : machine cycles a second
#define KEYBOARD_HZ         (6000000 / 15)                                          // The 8749
#define LINES_PER_UPDATE    (262)                                                   // COMUpdate() once a frame

static MCS48STATE supervisor;                                                       // The supervisory 8042 (UPI-41)
static MCS48STATE keyboard;                                                         // The keyboard's 8749 (8048 family)

/**
 * @brief      Run one CPU for a scanline : its cycles a line, with the fraction carried.
 *
 * @param      owed  Thousandths of a cycle owed to it (or run ahead of it, when negative)
 * @param[in]  hz    Its cycles a second
 *
 * @return     The whole cycles to run now (the remainder stays owed).
 */
static inline int LineCycles(int64_t *owed,int64_t hz) {
    *owed += hz * 1000 / LINES_PER_SECOND;
    int run = (int)(*owed / 1000);
    *owed -= (int64_t)run * 1000;
    return run;
}

static int ioLogged = 0;                                                            // I/O accesses logged so far.

/**
 * @brief      Read memory, as the CPU sees it. Anything not RAM, video RAM or ROM reads FF
 *             (an open bus).
 *
 * @param[in]  address  The 20 bit address
 *
 * @return     The byte there.
 */
static inline uint8_t MemRead(uint32_t address) {
    if (address < RAM_SIZE) return ram[address];
    if (address >= ROM_START) return biosRom[address - ROM_START];
    if (address >= VRAM_START && address < VRAM_START + VRAM_SIZE) return vram[address - VRAM_START];
    return 0xFF;
}

/**
 * @brief      Write memory. Only RAM and video RAM can be written.
 *
 * @param[in]  address  The 20 bit address
 * @param[in]  data     The byte
 */
static inline void MemWrite(uint32_t address,uint8_t data) {
    if (address < RAM_SIZE) {
        ram[address] = data;
    } else if (address >= VRAM_START && address < VRAM_START + VRAM_SIZE) {
        vram[address - VRAM_START] = data;
    }
}

/**
 * @brief      Read an I/O port : nothing is there yet, so FF, and the read is logged.
 *
 * @param[in]  port  The port
 *
 * @return     FF
 */
static FILE *replayFile = NULL;                                                     // -replay : the values MAME's IN read.
static int replayHigh = -1;                                                         // A word's high byte, for the second read
                                                                                    // of IN AX (the core reads a byte at a time).

/**
 * @brief      -replay : the next value MAME read, for an IN, from the file made by
 *             scripts/tracecompare.py (lines of "port size value", in hex). A word is given
 *             a byte at a time, as the core reads it : the low byte, then the high.
 *
 * @param[in]  port  The port read (checked against MAME's)
 *
 * @return     The byte, or -1 when the file has run out.
 */
static int ReplayRead(uint16_t port) {
    if (replayHigh >= 0) {                                                          // The second half of a word.
        int high = replayHigh;
        replayHigh = -1;
        return high;
    }
    unsigned filePort,size,value;
    if (fscanf(replayFile,"%x %u %x",&filePort,&size,&value) != 3) {                // Run out : no more replaying.
        fclose(replayFile);replayFile = NULL;
        printf("Replay : no more values\n");
        return -1;
    }
    if (filePort != port) printf("Replay : MAME read port %04X, this reads %04X\n",filePort,port);
    if (size == 16) replayHigh = (value >> 8) & 0xFF;
    return value & 0xFF;
}

static uint8_t IORead(uint16_t port) {
    if (replayFile != NULL) {                                                       // -replay : MAME's value.
        int value = ReplayRead(port);
        if (value >= 0) return (uint8_t)value;
    }
    if (ioLogged < IO_LOG_COUNT) {
        ioLogged++;
        LOG("IN  %04X (at %04X:%04X)",port,cpu86.seg[CPU86_CS],cpu86.ip);
    }
    return 0xFF;
}

/**
 * @brief      Write an I/O port : nothing is there yet, so it is only logged.
 *
 * @param[in]  port  The port
 * @param[in]  data  The byte
 */
static void IOWrite(uint16_t port,uint8_t data) {
    if (ioLogged < IO_LOG_COUNT) {
        ioLogged++;
        LOG("OUT %04X,%02X (at %04X:%04X)",port,data,cpu86.seg[CPU86_CS],cpu86.ip);
    }
}

//
//      The CPU, with these as its memory and I/O. Nothing raises INTR yet, so the
//      acknowledge is never asked for : FF if it were.
//
#define CPU86_READ8(a)      MemRead(a)
#define CPU86_WRITE8(a,d)   MemWrite(a,d)
#define CPU86_IN8(p)        IORead(p)
#define CPU86_OUT8(p,d)     IOWrite(p,d)
#define CPU86_INTA()        (0xFF)
#include "cpu80186_execute.h"

// *******************************************************************************************
//
//                                      Running it
//
// *******************************************************************************************

/**
 * @brief      Read a byte for the disassembler : memory as the CPU sees it.
 */
static uint8_t PeekByte(uint32_t address) {
    return MemRead(address);
}

/**
 * @brief      Log the registers and the instruction at CS:IP, then run that instruction.
 */
static void TraceOne(void) {
    char text[64];
    CPU86Disassemble(cpu86.seg[CPU86_CS],cpu86.ip,PeekByte,text);
    LOG("%04X:%04X  %-28s AX=%04X BX=%04X CX=%04X DX=%04X SP=%04X DS=%04X ES=%04X SS=%04X F=%04X",
        cpu86.seg[CPU86_CS],cpu86.ip,text,
        cpu86.r.w[CPU86_AX],cpu86.r.w[CPU86_BX],cpu86.r.w[CPU86_CX],cpu86.r.w[CPU86_DX],
        cpu86.r.w[CPU86_SP],cpu86.seg[CPU86_DS],cpu86.seg[CPU86_ES],cpu86.seg[CPU86_SS],cpu86.flags);
    CPU86Execute(1);                                                                // One instruction (at least 1 cycle).
}

/**
 * @brief      -trace <count> : the instruction count asked for, 0 if none (and always 0 on
 *             the board, which has no command line).
 */
static int TraceCount(void) {
    for (int i = 0;i + 1 < COMArgumentCount();i++) {
        if (strcmp(COMArgument(i),"-trace") == 0) return atoi(COMArgument(i + 1));
    }
    return 0;
}

/**
 * @brief      -replay <file> : open the file of MAME's I/O values, if asked for.
 */
static void OpenReplay(void) {
    for (int i = 0;i + 1 < COMArgumentCount();i++) {
        if (strcmp(COMArgument(i),"-replay") == 0) {
            replayFile = fopen(COMArgument(i + 1),"r");
            if (replayFile == NULL) printf("Can't open %s\n",COMArgument(i + 1));
        }
    }
}

/**
 * @brief      Print the registers and the instruction at CS:IP as MAME's debugger trace
 *             does (its "trace" command, with a tracelog of the registers before each
 *             instruction : see documents/plan.md, stage 1), then run that instruction.
 */
static void TraceMAME(void) {
    char text[64];
    CPU86Disassemble(cpu86.seg[CPU86_CS],cpu86.ip,PeekByte,text);
    printf("AX=%04X CX=%04X DX=%04X BX=%04X SP=%04X BP=%04X SI=%04X DI=%04X ES=%04X SS=%04X DS=%04X %05X: %s\n",
           cpu86.r.w[CPU86_AX],cpu86.r.w[CPU86_CX],cpu86.r.w[CPU86_DX],cpu86.r.w[CPU86_BX],
           cpu86.r.w[CPU86_SP],cpu86.r.w[CPU86_BP],cpu86.r.w[CPU86_SI],cpu86.r.w[CPU86_DI],
           cpu86.seg[CPU86_ES],cpu86.seg[CPU86_SS],cpu86.seg[CPU86_DS],
           (unsigned)CPU86Physical(cpu86.seg[CPU86_CS],cpu86.ip),text);
    CPU86Execute(1);
}

/**
 * @brief      The emulator's main program : on the board it is started by the common part
 *             (as MainApplication), on the PC by the runtime's main().
 *
 * @return     0 when the runtime is closed. Never returns on the board.
 */
int MAINPROGRAM(void) {
    DSPInitialise();                                                                // The HDMI display (or window), all black.
    HIDInitialise();                                                                // The USB keyboard, mouse and gamepads.
    LOG("Mindset emulator : stage 2, the 80186 and the MCS-48s (%s)",COMPlatformName());
    DSPFillRect(0,0,DSP_WIDTH,DSP_HEIGHT,SKELETON_COLOUR);
    DSPFlush(0,DSP_HEIGHT);

    ram = malloc(RAM_SIZE);vram = malloc(VRAM_SIZE);                                // The machine's memory.
    if (ram == NULL || vram == NULL) ERROR("No memory for the RAM");
    memset(ram,0,RAM_SIZE);memset(vram,0,VRAM_SIZE);
    LOG("BIOS %u bytes",(unsigned)biosRom_size);

    #ifdef RUNTIME
    for (int i = 0;i + 1 < COMArgumentCount();i++) {                                // -listing <dir> : the disassemblies,
        if (strcmp(COMArgument(i),"-listing") == 0) {                               // and stop.
            ListingWrite(COMArgument(i + 1));
            return 0;
        }
    }
    #endif
    OpenReplay();                                                                   // -replay, if given.
    CPU86Reset();                                                                   // CS:IP = FFFF:0000
    int traceCount = TraceCount();
    if (traceCount > 0) {                                                           // -trace : MAME's layout, to compare.
        for (int i = 0;i < traceCount;i++) TraceMAME();
    } else {
        for (int i = 0;i < TRACE_COUNT;i++) TraceOne();                             // Else the first few, logged.
    }

    supervisor.kind = MCS48_UPI41;supervisor.name = "supervisor";                   // The two MCS-48s, with nothing
    supervisor.rom = supervisorRom;supervisor.romSize = supervisorRom_size;         // connected yet.
    keyboard.kind = MCS48_8048;keyboard.name = "keyboard";
    keyboard.rom = keyboardRom;keyboard.romSize = keyboardRom_size;
    MCS48Reset(&supervisor);MCS48Reset(&keyboard);

    //
    //      Then flat out, a scanline at a time, measured. Each second it logs how many
    //      seconds of the machine ran (as a multiple of real time : under 1 is too slow),
    //      the share of one core real time would take, each CPU's speed, and where the
    //      80186 is.
    //
    int64_t owed86 = 0,owedSupervisor = 0,owedKeyboard = 0;
    uint64_t lastTime = COMClockMicroseconds();
    uint64_t lines = 0,lastLines = 0;
    uint64_t last86 = cpu86.totalCycles,lastSupervisor = 0,lastKeyboard = 0;
    while (COMAppRunning()) {
        for (int i = 0;i < LINES_PER_UPDATE;i++) {                                  // A frame of scanlines.
            CPU86Execute(LineCycles(&owed86,CPU86_HZ));
            MCS48Execute(&supervisor,LineCycles(&owedSupervisor,SUPERVISOR_HZ));
            MCS48Execute(&keyboard,LineCycles(&owedKeyboard,KEYBOARD_HZ));
        }
        lines += LINES_PER_UPDATE;
        COMUpdate();                                                                // Keep USB (and the window) going.
        uint64_t now = COMClockMicroseconds();
        uint64_t elapsed = now - lastTime;
        if (elapsed >= 1000000) {
            uint64_t emulated = (lines - lastLines) * 1000000 / LINES_PER_SECOND;   // Machine time run, in microseconds.
            uint64_t ran86 = cpu86.totalCycles - last86;
            uint64_t ranSupervisor = supervisor.totalCycles - lastSupervisor;
            uint64_t ranKeyboard = keyboard.totalCycles - lastKeyboard;
            LOG("x%u.%02u real time, %u.%u%% of a core : 80186 %u.%02u MHz, 8042 %u.%02u MHz, 8749 %u.%02u MHz, at %04X:%04X%s",
                (unsigned)(emulated / elapsed),(unsigned)(emulated * 100 / elapsed % 100),
                (unsigned)(elapsed * 100 / (emulated ? emulated : 1)),
                (unsigned)(elapsed * 1000 / (emulated ? emulated : 1) % 10),
                (unsigned)(ran86 / elapsed),(unsigned)(ran86 * 100 / elapsed % 100),
                (unsigned)(ranSupervisor * 15 / elapsed),(unsigned)(ranSupervisor * 1500 / elapsed % 100),
                (unsigned)(ranKeyboard * 15 / elapsed),(unsigned)(ranKeyboard * 1500 / elapsed % 100),
                cpu86.seg[CPU86_CS],cpu86.ip,cpu86.halted ? " (halted)" : "");
            lastTime = now;lastLines = lines;
            last86 = cpu86.totalCycles;lastSupervisor = supervisor.totalCycles;lastKeyboard = keyboard.totalCycles;
        }
    }
    return 0;
}
