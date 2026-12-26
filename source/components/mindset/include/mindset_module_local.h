// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      mindset_module_local.h
//      Purpose :   The Mindset : what the machine's files share.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once
#include "common_module.h"
#include "cpu80186.h"
#include "cpu80186_peripherals.h"
#include "mcs48.h"
#include "mindset_module.h"

//
//      I/O (io.c) : the 80186's IN and OUT, as bytes and words. The Mindset's devices sit
//      on the low byte of a 16 bit bus ; the PCB has 16 bit registers.
//
uint8_t IORead8(uint16_t port);
void IOWrite8(uint16_t port,uint8_t data);
uint16_t IORead16(uint16_t port);
void IOWrite16(uint16_t port,uint16_t data);
void IOReset(void);

//
//      The supervisory 8042 and the keyboard's 8749 (supervisor.c).
//
void SUPWriteP2(uint8_t data);                                                      // For supervisor_function.c : the 8042's P2,
uint8_t SUPReadP1(void);                                                            // what its P1's pins are,
uint16_t SUPRowColumns(int row);                                                    // and a row of keys (9 bits, low for down).
void SFNReset(void);                                                                // The two by function (supervisor_function.c).
void SFNRunLine(void);
uint8_t SFNHostRead(int a0);
void SFNHostWrite(int a0,uint8_t data);
uint8_t *SFNRAM(void);                                                              // The 8042's RAM, for the settings.
void SUPInitialise(const MCHROMS *roms);                                            // Their ROMs and pins. Once.
void SUPReset(void);
void SUPRunLine(void);                                                              // Both, for a scanline.
void SUPUpdateKeys(void);                                                           // The PC's keyboard into the matrix.
uint8_t SUPHostRead(uint16_t port);                                                 // The 80186 at 8280-8283.
void SUPHostWrite(uint16_t port,uint8_t data);
bool SUPModuleIDMode(void);                                                         // The bays show their IDs.
void SUPTypeKey(uint8_t key,uint8_t modifier);                                      // Hold a key down (0 none), with a
                                                                                    // modifier key (SHIFT, ALT ; 0 none).
void SUPSetGCPInterrupt(bool on);                                                   // The GCP's, on INT3 and P1 bit 7.

//
//      Memory as the 80186 sees it (machine.c), for the GCP.
//

//
//      The graphics coprocessor (gcp.c).
//
void GCPReset(void);
void GCPWrite(uint16_t port,uint8_t data);                                          // 8300 : start, 8340 : clear the interrupt.
uint32_t GCPCyclesToDone(uint64_t now);                                             // 80186 cycles to the end of the transfer.
void GCPSync(uint64_t now);                                                         // End it, if it is time.
uint8_t GCPRead(uint16_t port);                                                     // (Reads nothing : FF.)

//
//      The floppy controller (fdc.c) and the disks (disk.c).
//
void FDCReset(void);
void FDCEndOfLine(void);                                                            // Seeks, commands waiting.
uint8_t FDCRead(uint16_t port);                                                     // 8050-8063.
void FDCWrite(uint16_t port,uint8_t data);
bool FDCInterrupt(void);                                                            // Its latch (INT0 ; the 8042's T1).

//
//      The IBM trap (trap.c) : ports 0000-7FFF, and its 8040 (DMA) and 8048.
//
void TRPReset(void);
void TRPWrite(uint16_t port,uint16_t data);
uint16_t TRPRead(uint16_t port);
uint16_t TRPPortRead(uint16_t port);
void TRPPortWrite(uint16_t port,uint16_t data);

//
//      The mouse and the joysticks (controllers.c), in the keyboard's connectors.
//
void CONReset(void);
void CONUpdate(void);                                                               // Read the real ones : once a frame.
void CONSelect(uint8_t was,uint8_t now);                                            // The keyboard's 8749 has changed its P2,
uint8_t CONRead(uint8_t p2);                                                        // and reads its bus.

//
//      What is remembered while the machine is off (settings.c), in the 8042's RAM.
//
void SETRestore(uint8_t *ram);                                                      // The 8042 has reset : put it all back.
bool SETUpdate(uint8_t *ram);                                                       // Once a frame ; true : reset the machine.
bool SUPUpdateSettings(void);

//
//      The sound : the synthesiser itself (csp.c), and the two of them (the main board's and
//      the stereo module's) on the bus and playing (audio.c).
//
#define CSP_HZ      (800000)                                                        // Its cycles a second (12MHz / 15).

typedef struct _CSP {
    uint8_t ram[128];                                                               // The 8042's RAM : its registers.
    uint8_t address;                                                                // Where the next data byte goes.
    int mode;                                                                       // What it is doing (0 waiting, 1-4).
    uint8_t p1,p2;                                                                  // The DAC : the wave, the volume.
} CSP;

void CSPSetROM(const uint8_t *rom);
void CSPReset(CSP *c);
void CSPWrite(CSP *c,bool command,uint8_t data);
bool CSPIsIdle(CSP *c,int *level);
int CSPStep(CSP *c,int *level);

void AUDInitialise(void);
void AUDReset(void);
void AUDEndOfFrame(void);                                                           // Make the sound up to now.
uint8_t AUDRead(uint16_t port);                                                     // 82A0-82A3.
void AUDWrite(uint16_t port,uint8_t data);
uint8_t AUDModuleRead(uint16_t port);                                               // 8080-81FF, the module bays.
void AUDModuleWrite(uint16_t port,uint8_t data);

//
//      The RS-232 module (rs232.c), in the second bay.
//
void RS2Reset(void);
void RS2EndOfLine(void);                                                            // Bytes go, and come.
uint8_t RS2Read(uint16_t port);                                                     // 80C0-80FF.
void RS2Write(uint16_t port,uint8_t data);
uint8_t RS2ReadID(void);

//
//      DRQ1 and INT0, each shared by the FDC and the trap (and INT0 by the RS-232 module) (machine.c) : each asks for its
//      own, and the 80186 sees either.
//
#define DRQ1_FDC    (0)
#define DRQ1_TRAP   (1)
#define INT0_FDC    (0)
#define INT0_TRAP   (1)
#define INT0_RS232  (2)
void MCHSetDRQ1(int source,bool on);
void MCHDiskUsed(void);                                                             // A disk used : MCHDiskBusy() for a while.
void MCHSetINT0(int source,bool on);

void HRDReset(uint8_t *bios);                                                       // Find the hard disks, patch the BIOS.
int HRDTrap(uint8_t opcode);                                                        // The patch's trap (-1 : it isn't).

typedef struct _DskSector {                                                         // A sector : its ID and data.
    uint8_t c,h,r,n;
    uint16_t size;                                                                  // 128 << n
    uint8_t *data;
} DSKSECTOR;

DSKSECTOR *DSKTrack(int drive,int cylinder,int side,int *count);                    // A track's sectors, in order.
bool DSKPresent(int drive);
bool DSKDoubleSided(int drive);
void DSKWritten(int drive);                                                         // A sector was written : save soon.
void DSKFormat(int drive,int cylinder,int side,const uint8_t *ids,int count,uint8_t fill);

//
//      The display processor (video.c).
//
void VIDInitialise(void);                                                           // Its memory (before anything else's).
void VIDReset(uint8_t *videoRAM);                                                   // The registers, and the video RAM.
void VIDWake(void);                                                                 // Have the lines waiting drawn.
void MCHMapSlot(uint32_t start,uint32_t size,uint8_t *memory,                       // A cartridge slot : its memory (NULL :
                uint32_t ramStart,uint32_t ramSize);                                // empty), and which part can be written.
void VIDEndOfLine(int line,int next);                                               // Draw the line run ; INT1, INT2.
uint16_t VIDRead(uint16_t port);                                                    // 8320, 8322
void VIDWrite(uint16_t port,uint16_t data);
