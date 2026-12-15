// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      cpu80186_peripherals.h
//      Purpose :   Intel 80186 CPU emulation : the peripherals on the chip (the peripheral
//                  control block, the interrupt controller, the three timers, the two DMA
//                  channels and the chip select registers).
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
//      Written from Intel's 80186 data sheet and the iAPX 186/188 User's Manual : no code
//      is taken from any other emulator.
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The peripherals are reached through the peripheral control block (PCB) : 256 bytes
//      of 16 bit registers, at FF00 in the I/O space after a reset, which the relocation
//      register (offset FE) can move anywhere in I/O or memory. The machine sees whether
//      an access is to the PCB (P186IsControlBlockPort), and passes it here.
//
//      Time : the machine calls P186Sync() with the CPU's cycle count (CPU86CyclesNow())
//      before each PCB access, and at least once a scanline. The timers count every 4
//      cycles. P186CyclesToEvent() says how long until a timer next interrupts (or requests
//      DMA), so the machine can stop the CPU then and the interrupt is on time.
//
//      Interrupts : the controller is in master mode (the only mode the Mindset uses). The
//      machine sets the four inputs (P186SetInput : INT0-INT3, high asserted) ; the
//      controller drives the CPU's INTR (CPU86SetINTR), and gives the type when the CPU
//      acknowledges (P186Acknowledge, from CPU86_INTA()).
//
//      DMA : the machine gives the bus (P186BUS : memory and I/O as the DMA channels reach
//      them) and the DRQ inputs (P186SetDMARequest).
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once
#include <stdint.h>
#include <stdbool.h>

//
//      The bus, as the DMA channels use it. The machine's functions, given to
//      P186Initialise() : memory is a 20 bit address, I/O a 16 bit port.
//
typedef struct _P186Bus {
    uint8_t (*readMemory)(uint32_t address);
    void (*writeMemory)(uint32_t address,uint8_t data);
    uint8_t (*readIO)(uint16_t port);
    void (*writeIO)(uint16_t port,uint8_t data);
    uint16_t (*readIO16)(uint16_t port);                                            // Word transfers to I/O.
    void (*writeIO16)(uint16_t port,uint16_t data);
} P186BUS;

//
//      The interrupt sources, in the order the controller ranks them when their priority
//      levels are the same (and the bits of the mask, in-service and request registers).
//
#define P186_SOURCE_TIMER   (0)                                                     // The three timers, together (bit 0)
#define P186_SOURCE_DMA0    (1)                                                     // DMA channel 0 (bit 2)
#define P186_SOURCE_DMA1    (2)                                                     // DMA channel 1 (bit 3)
#define P186_SOURCE_INT0    (3)                                                     // INT0-INT3 (bits 4-7)
#define P186_SOURCE_INT1    (4)
#define P186_SOURCE_INT2    (5)
#define P186_SOURCE_INT3    (6)
#define P186_SOURCES        (7)

typedef struct _P186Timer {
    uint16_t count;                                                                 // The count register
    uint16_t maxA,maxB;                                                             // Maximum counts A and B (B : timers 0, 1)
    uint16_t control;                                                               // Mode / control register
} P186TIMER;

typedef struct _P186DMA {
    uint32_t source,destination;                                                    // Pointers : 20 bits (16 for I/O)
    uint16_t count;                                                                 // Transfer count
    uint16_t control;                                                               // Control word
    bool request;                                                                   // Its DRQ input
} P186DMA;

typedef struct _P186State {
    //
    //      The control block.
    //
    uint16_t relocation;                                                            // Relocation register (FE)
    uint32_t base;                                                                  // Where the PCB is (I/O port, or address)
    bool inMemory;                                                                  // In memory rather than I/O.
    uint16_t chipSelect[5];                                                         // UMCS LMCS PACS MMCS MPCS (A0-A8) : kept,
                                                                                    // but the machine's map is fixed.
    //
    //      The interrupt controller.
    //
    uint16_t sourceControl[P186_SOURCES];                                           // Each source's control register (32-3E)
    uint16_t priorityMask;                                                          // 2A : levels above this are masked
    uint8_t inService;                                                              // 2C, by source bit
    uint8_t dmaRequest;                                                             // DMA channels' requests (bits 2, 3)
    uint8_t externalRequest;                                                        // INT0-3's edge latches (bits 4-7)
    bool input[4];                                                                  // INT0-3's levels
    uint16_t interruptStatus;                                                       // 30 : DHLT, and IRT2-0 (the timers' requests)
    //
    //      Timers and DMA.
    //
    P186TIMER timer[3];
    P186DMA dma[2];
    uint64_t lastSync;                                                              // The CPU cycle count when last synced,
    int residue;                                                                    // and cycles since the last timer count (0-3).
    bool inDMA;                                                                     // Running transfers (no re-entering).
} P186STATE;

extern P186STATE p186;

void P186Initialise(const P186BUS *bus);                                            // The DMA's bus (once).
void P186Reset(void);                                                               // As the chip resets.
uint16_t P186Read(uint16_t offset,uint64_t now);                                    // A PCB register, offset 00-FE (even)
void P186Write(uint16_t offset,uint16_t data,uint64_t now);
void P186Sync(uint64_t now);                                                        // Bring the timers (and DMA) up to now.
uint32_t P186CyclesToEvent(uint64_t now);                                           // Cycles to the next timer event.
void P186SetInput(int n,bool asserted);                                             // INT0-INT3 (high asserted).
void P186SetDMARequest(int channel,bool asserted);                                  // DRQ0, DRQ1.
uint8_t P186Acknowledge(void);                                                      // INTA : the type, and in service.

/**
 * @brief      Is this I/O port in the peripheral control block (when it is in I/O) ?
 */
static inline bool P186IsControlBlockPort(uint16_t port) {
    return !p186.inMemory && (port & 0xFF00) == p186.base;
}
