// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      machine.h
//      Purpose :   The Mindset : the machine around the CPUs (memory, I/O, timing).
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The application gives the ROMs (MCHInitialise), resets (MCHReset), then calls
//      MCHRunFrame() sixty times a second. Everything runs a scanline at a time : the 80186,
//      the supervisory 8042 and the keyboard's 8749, each at its own clock (see machine.c).
//
//      With CPU_DEBUGGER, MCHRunFrame() goes through the 80186 debugger (F10 stops it).
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef struct _MachineROMs {
    const uint8_t *bios;uint32_t biosSize;                                          // The 80186's BIOS (32K, at F8000)
    const uint8_t *supervisor;uint32_t supervisorSize;                              // The supervisory 8042's (2K)
    const uint8_t *keyboard;uint32_t keyboardSize;                                  // The keyboard 8749's (2K)
    const uint8_t *sound;                                                           // The sound 8042's (2K : its tables)
} MCHROMS;

#define MCH_CPU_HZ          (6000000)                                               // The 80186's clock
#define MCH_FRAMES_PER_SECOND (60)                                                  // NTSC
#define MCH_LINES_PER_FRAME (262)
#define MCH_CYCLES_PER_FRAME (MCH_CPU_HZ / MCH_FRAMES_PER_SECOND)                   // 100,000

void MCHInitialise(const MCHROMS *roms);                                            // Once : the memory, the ROMs.
void SUPUseROMs(bool on);                                                           // Run the supervisory and keyboard processors'
                                                                                    // ROMs (before the reset), or do as they do.
void MCHReset(void);                                                                // As the reset button.
void MCHRunFrame(void);                                                             // A 60th of a second.
int MCHRun(int cycles);                                                             // 80186 cycles, the rest in step ;
                                                                                    // stops early at a breakpoint.
int MCHStep(void);                                                                  // One 80186 instruction, the same.
uint8_t MCHPeek(uint32_t address);                                                  // Memory, as the 80186 sees it.
void MCHPoke(uint32_t address,uint8_t data);                                        // (Writes to ROM are lost.)
uint64_t MCHCyclesNow(void);                                                        // 80186 cycles since the reset.
uint32_t MCHFrameCount(void);                                                       // Frames since the reset.
bool MCHDiskBusy(void);                                                             // A disk used just now : run flat out.
int MCHScanline(void);                                                              // The line being run (0-261).

void MCHSetReplay(const char *file);                                                // -replay : MAME's IN values.
bool DSKInsert(int drive,const char *name);                                         // A disk image, from the storage.
void DSKEject(int drive);                                                           // (Written back if changed.)
void DSKUpdate(void);                                                               // Once a frame : save written disks.
void DSKFlush(void);                                                                // Save them all, now.
const char *DSKName(int drive);                                                     // The image in a drive ("" : none).
#define CAR_SLOTS   (2)
bool CARInsert(int slot,const char *name);                                          // A cartridge (.rom, .ram), from the storage.
void CAREject(int slot);                                                            // (Its RAM saved if changed.)
void CARUpdate(void);                                                               // Once a frame : save changed RAM.
void CARFlush(void);                                                                // Save it all, now.
const char *CARName(int slot);                                                      // What is in a slot ("" : nothing).
int CARKind(const char *name);                                                      // By its name : 1 .rom, 2 .ram, 0 neither.
int HRDCount(void);                                                                 // Hard disks : /hd0 on, of the storage.
void HRDUpdate(void);                                                               // Once a frame : save what DOS wrote.
void HRDFlush(void);                                                                // Save it all, now.
void MCHTypeText(const char *text,int delaySeconds);                                // Type, after that much machine time.
bool MCHIsTyping(void);                                                             // Still typing ?
void MCHRecordSound(const char *file);                                              // All the sound in a WAV file (PC only).
void MCHLoadSettings(const char *file);                                             // The config file (settings.c), and the clock.
void MCHMoveMouse(int32_t dx,int32_t dy,uint8_t buttons);                           // As if the mouse had (bit 0 left, 2 right).
bool MENUUpdate(void);                                                              // The menu (F12) : true while open.
bool MENUOwnsF12(void);                                                             // F12 is the menu's (not ALT-F12).
void MCHLogIOSummary(void);                                                         // Log the I/O since the last call.
